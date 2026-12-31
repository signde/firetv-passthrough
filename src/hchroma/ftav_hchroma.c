// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: put the color of compressed video in the right place sideways.
 *
 * 4:2:0 video has one color sample for two pixels. It belongs to the left one; the pixel to its right lies halfway to the
 * next sample. The formatter in front of the TV layer can blend the two samples for that pixel, or repeat the left one,
 * which moves the color half a pixel to the right.
 *
 * For uncompressed pictures, and on its second layer, the driver repeats only while Dolby Vision is on. For compressed
 * pictures on the TV layer it always repeats. The helper makes that the same: it takes the repeat bit out of the value the
 * driver is about to write, unless Dolby Vision is on. p3i's CoreELEC does this too.
 *
 * The driver writes the value when a video starts or changes size. Changing "enabled" therefore affects the next video.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>

#define FORMATTER 0x484b		/* VD1_AFBC_VD_CFMT_CTRL */
#define REPEAT (1 << 28)
#define TWO_TO_ONE (1 << 21)		/* one color sample for two pixels */
#define ON (1 << 20)

static bool enabled = true;
module_param(enabled, bool, 0600);
MODULE_PARM_DESC(enabled, "Blend the color of compressed video sideways, from the next video on");
static unsigned long blended, dolby;
module_param(blended, ulong, 0400);	/* times the bit was taken out */
module_param(dolby, ulong, 0400);	/* times it stayed, for Dolby Vision */

/* In vd1_set_dcu(), right before the driver calls its write function: x0 has the register, x1 the value. */
static int before_write(struct kprobe *kp, struct pt_regs *r)
{
	const u32 repeats = REPEAT | TWO_TO_ONE | ON;

	if (!enabled || (u32)r->regs[0] != FORMATTER || ((u32)r->regs[1] & repeats) != repeats)
		return 0;
	if (is_amdv_on()) {
		dolby++;
	} else {
		r->regs[1] &= ~(u64)REPEAT;
		blended++;
	}
	return 0;
}

static struct kprobe probe = { .symbol_name = "vd1_set_dcu", .offset = 0x504, .pre_handler = before_write };

/* The driver's code as it was when this was written: the two values it writes, and the call. */
static const struct { u32 offset, words[5]; } code[] = {
	{ 0x494, { 0x52818229, 0x5280022a, 0x7200001f, 0x72a20629, 0x72a2070a } },
	{ 0x4fc, { 0xb9402f80, 0x2a1403e1, 0x9b092368, 0xf9410108, 0xd63f0100 } },
};

static bool __init known_code(void)
{
	unsigned long base = kallsyms_lookup_name("vd1_set_dcu");
	u32 words[ARRAY_SIZE(code[0].words)];
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(code); i++) {
		if (!base || probe_kernel_read(words, (void *)(base + code[i].offset), sizeof(words)) ||
		    memcmp(words, code[i].words, sizeof(words)))
			return false;
	}
	return true;
}

static int __init hchroma_init(void)
{
	if (!known_code()) {
		pr_warn("ftav_hchroma: the video driver is not the known one\n");
		return -ENODEV;
	}
	return register_kprobe(&probe);
}

static void __exit hchroma_exit(void)
{
	unregister_kprobe(&probe);
}
module_init(hchroma_init);
module_exit(hchroma_exit);
MODULE_LICENSE("GPL");
