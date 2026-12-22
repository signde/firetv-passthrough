// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: send the film's own Dolby Vision levels to the TV, by p3i's rules
 * (dv_levels.h).
 *
 * Only for a Dolby Vision film played display-led (the TV does the tone mapping).
 * Everything else, and anything not understood, keeps the stock metadata.
 *
 * Level 5 says where the black bars are. Some TVs then blank the bars, with any
 * menu or subtitle on them. level5_osd sets it to 0 while there is something on the
 * menu layer. Fire OS draws subtitles there too, so unlike p3i this is one switch
 * for both. A zoomed picture has no bars where the film says: always 0.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/timekeeping.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#include "amdv.h"
#include "dv_levels.h"

static bool enabled = true;
module_param(enabled, bool, 0600);
MODULE_PARM_DESC(enabled, "Send the film's own levels");
static bool level5 = true;
module_param(level5, bool, 0600);
MODULE_PARM_DESC(level5, "Send the film's level 5 (0: zeros)");
static bool level5_osd = true;
module_param(level5_osd, bool, 0600);
MODULE_PARM_DESC(level5_osd, "Set level 5 to 0 while a menu or subtitle is on screen");
static bool level5_cropped = true;
module_param(level5_cropped, bool, 0600);
MODULE_PARM_DESC(level5_cropped, "Add the bars around cropped video to level 5");
static bool level6;
module_param(level6, bool, 0600);
MODULE_PARM_DESC(level6, "Send level 6 too");

static unsigned long done, bars_sent, zoomed, added_alone, kept_other, kept_stock, kept_film, kept_size;
module_param(done, ulong, 0400);
module_param(bars_sent, ulong, 0400);
module_param(zoomed, ulong, 0400);
module_param(added_alone, ulong, 0400);
module_param(kept_other, ulong, 0400);
module_param(kept_stock, ulong, 0400);
module_param(kept_film, ulong, 0400);
module_param(kept_size, ulong, 0400);

static u8 tmp[DV_MAX];
static DEFINE_RAW_SPINLOCK(tmp_lock);
static struct dv_watch watch;	/* under tmp_lock */
static int axis[4], crop[4];	/* of the frame on its way to the library */

static int before_frame(struct kprobe *kp, struct pt_regs *r)
{
	const struct vframe_s *vf = (void *)r->regs[0];

	if (vf) {
		memcpy(axis, vf->axis, sizeof(axis));
		memcpy(crop, vf->crop, sizeof(crop));
	} else {
		crop[0] = -1;	/* not known: does not fit */
	}
	return 0;
}

static int entry(struct kretprobe_instance *ri, struct pt_regs *r)
{
	*(struct m_dovi_setting_s **)ri->data = (void *)r->regs[0];
	return 0;
}

static int after_library(struct kretprobe_instance *ri, struct pt_regs *r)
{
	struct m_dovi_setting_s *s = *(struct m_dovi_setting_s **)ri->data;
	struct private_info_s *film;
	unsigned long flags;
	struct dv_rules rules = { 0 };

	if (!READ_ONCE(enabled) || (int)r->regs[0] < 0 || !s || s->num_input < 1)
		return 0;
	/* The library uses this video's metadata. The other one can be FEL's
	 * second layer. */
	if (s->pri_input < 0 || s->pri_input >= NUM_IPCORE1)
		goto other;
	film = &s->input[s->pri_input];
	if (!film->valid || film->src_format != FORMAT_DOVI || film->input_mode != IN_MODE_OTT ||
	    s->dst_format != FORMAT_DOVI || s->use_ll_flag || s->dovi_ll_enable ||
	    s->set_priority != V_PRIORITY)
		goto other;

	rules.level5 = READ_ONCE(level5);
	/* The driver passes 0 for both while the menu layer is off. */
	rules.hide = READ_ONCE(level5_osd) && (s->set_graphic_min_lum || s->set_graphic_max_lum);
	rules.cropped = READ_ONCE(level5_cropped);
	rules.fits = dv_fits(axis, crop, film->video_width, film->video_height);
	rules.level6 = READ_ONCE(level6);
	rules.w = film->video_width;
	rules.h = film->video_height;
	rules.out_w = s->vout_width;
	rules.out_h = s->vout_height;
	rules.ms = ktime_get_mono_fast_ns() / NSEC_PER_MSEC;

	raw_spin_lock_irqsave(&tmp_lock, flags);
	switch (dv_film_levels(s->md_reg3.raw_metadata, &s->md_reg3.size,
			       (u8 *)film->in_md, film->in_md_size, &rules, &watch, tmp)) {
	case DV_DONE:
		done++;
		bars_sent += rules.level5 && !rules.hide && rules.fits;
		zoomed += !rules.fits;
		added_alone = watch.replace;
		break;
	case DV_BAD_STOCK:
		kept_stock++;
		break;
	case DV_BAD_FILM:
		kept_film++;
		break;
	case DV_TOO_BIG:
		kept_size++;
		break;
	}
	raw_spin_unlock_irqrestore(&tmp_lock, flags);
	return 0;
other:
	kept_other++;
	return 0;
}

static struct kprobe frame_probe = {
	.symbol_name = "amdv_control_path", .pre_handler = before_frame,
};
static struct kretprobe library_probe = {
	.kp.symbol_name = "dovi:multi_control_path", .entry_handler = entry,
	.handler = after_library, .data_size = sizeof(void *), .maxactive = 4,
};

/* Start of the library's multi_control_path. Word 11 is the ftrace call. */
static bool verified(void)
{
	static const u32 expected[] = {
		0xf800865e, 0xa9ba7bfd, 0xa9016ffc, 0xa90267fa, 0xa9035ff8, 0xa90457f6, 0xa9054ff4,
		0x910003fd, 0xd10883ff, 0xaa0003f6, 0xd102a3b3, 0, 0xa93effbf, 0xa93dffbf };
	u32 words[ARRAY_SIZE(expected)];
	unsigned long base = kallsyms_lookup_name("dovi:multi_control_path");

	if (!base || probe_kernel_read(words, (void *)base, sizeof(words)))
		return false;
	words[11] = 0;
	return !memcmp(words, expected, sizeof(words));
}

static int __init dvlevels_init(void)
{
	int ret;

	/* The layout the library was built with (its own debug information). */
	BUILD_BUG_ON(sizeof(struct m_dovi_setting_s) != 0x4f58);
	BUILD_BUG_ON(sizeof(struct private_info_s) != 0x68);
	BUILD_BUG_ON(offsetof(struct vframe_s, axis) != 1352);	/* seen in the PS7718 kernel */
	BUILD_BUG_ON(offsetof(struct vframe_s, crop) != 1368);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, pri_input) != 0x8);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, dst_format) != 0x58);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, input) != 0x60);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, set_graphic_min_lum) != 0x198);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, md_reg3) != 0x44b0);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, dovi_ll_enable) != 0x4cdc);
	if (!verified())
		return -ENODEV;
	ret = register_kprobe(&frame_probe);
	if (ret)
		return ret;
	ret = register_kretprobe(&library_probe);
	if (ret)
		unregister_kprobe(&frame_probe);
	return ret;
}

static void __exit dvlevels_exit(void)
{
	unregister_kretprobe(&library_probe);
	unregister_kprobe(&frame_probe);
}
module_init(dvlevels_init);
module_exit(dvlevels_exit);
MODULE_LICENSE("GPL");
