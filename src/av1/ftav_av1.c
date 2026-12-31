// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: show 1080p AV1 with all 10 bits.
 *
 * The decoder stores each picture compressed, with all its bits. The TV layer can show that one, and does at 4K: Fire OS
 * asks the driver for it plus a small uncompressed copy (mode 3). At 1080p Fire OS asks for a full-size uncompressed copy
 * (mode 0x100) and shows that. The copy has only 8 bits.
 *
 * With the helper, the driver reads mode 3 where Fire OS asked for 0x100, if the video goes to the TV layer. Video that an
 * app draws into its own window needs the full-size copy, because the GPU can't read the compressed picture. Fire OS's
 * decoder library tells the driver which it is before the video starts, by the path the pictures take: 9 for the TV layer
 * (it asks for mode 3 there itself when the video is protected), 0 for an app's window. A video that moves from one to the
 * other gets a new decoder, so the choice is made again.
 *
 * The driver reads the mode once, when a video starts. Changing "enabled" therefore affects the next video, never the one
 * that plays.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#define KEY "av1_double_write_mode"
#define FULL_COPY 0x100
#define COMPRESSED 3

/* The decoder driver's struct vdec_s, from the debug data in its .ko files */
#define VDEC_MAGIC 0x43454456		/* "VDEC" */
#define VDEC_FORMAT 0x158
#define VDEC_PATH 0x10da8		/* frame_base_video_path: where the pictures go */
#define VDEC_CONFIG 0x10db1		/* what Fire OS asks for, as text */
#define FORMAT_AV1 16
#define PATH_TV 9			/* DI_V4LVIDEO: deinterlacer, v4lvideo, video composer, TV layer */
#define PATH_LAST 15

struct request {
	unsigned long config;
	int *mode;
};

static bool enabled = true;
module_param(enabled, bool, 0600);
MODULE_PARM_DESC(enabled, "Show 1080p AV1 with all 10 bits, from the next video on");
/* Decoder starts since the helper was loaded. A player can cause several for one video. */
static uint changed, left, unknown;
module_param(changed, uint, 0400);	/* shown with all their bits */
module_param(left, uint, 0400);		/* not on the TV layer */
module_param(unknown, uint, 0400);	/* the driver's structure was not as expected: left alone */

static int before(struct kretprobe_instance *ri, struct pt_regs *r)
{
	struct request *req = (struct request *)ri->data;
	char key[sizeof(KEY)];

	if (!enabled || probe_kernel_read(key, (void *)r->regs[1], sizeof(key)) || memcmp(key, KEY, sizeof(key)))
		return 1;	/* not interested in the result */
	req->config = r->regs[0];
	req->mode = (int *)r->regs[2];
	return 0;
}

static int after(struct kretprobe_instance *ri, struct pt_regs *r)
{
	const struct request *req = (struct request *)ri->data;
	unsigned long vdec = req->config - VDEC_CONFIG;
	u32 magic, format, path;

	/* The function returns 0 when it has found the value, and has just written it. */
	if ((int)regs_return_value(r) || *req->mode != FULL_COPY)
		return 0;
	if (probe_kernel_read(&magic, (void *)vdec, sizeof(magic)) || magic != VDEC_MAGIC ||
	    probe_kernel_read(&format, (void *)(vdec + VDEC_FORMAT), sizeof(format)) || format != FORMAT_AV1 ||
	    probe_kernel_read(&path, (void *)(vdec + VDEC_PATH), sizeof(path)) || path > PATH_LAST) {
		unknown++;
	} else if (path == PATH_TV) {
		*req->mode = COMPRESSED;
		changed++;
	} else {
		left++;
	}
	return 0;
}

static struct kretprobe probe = {
	.kp.symbol_name = "decoder_common:get_config_int",
	.entry_handler = before, .handler = after, .data_size = sizeof(struct request), .maxactive = 8,
};

static int __init av1_init(void)
{
	int ret = register_kretprobe(&probe);

	if (ret)
		pr_warn("ftav_av1: can't attach to the decoder driver (%d)\n", ret);
	return ret;
}

static void __exit av1_exit(void)
{
	unregister_kretprobe(&probe);
}
module_init(av1_init);
module_exit(av1_exit);
MODULE_LICENSE("GPL");
