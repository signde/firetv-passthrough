// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: send the film's own Dolby Vision levels to the display, by p3i's rules
 * (dv_levels.h).
 *
 * Only for a Dolby Vision film played display-led (the display does the tone mapping).
 * Everything else, and anything not understood, keeps the stock metadata.
 *
 * Level 5 says where the black bars are. Some displays then blank the bars, with any
 * menu or subtitle on them. level5_osd and level5_subt set it to 0 while there is one.
 * The player reports that through /dev/ftav_dvlevels (docs/DV-LEVELS-INTERFACE.md): an
 * app's window keeps the menu layer on during the whole film, so the layer says
 * nothing. A zoomed picture has no bars where the film says: always 0.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>
#include <linux/timekeeping.h>
#include <asm/debug-monitors.h>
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
MODULE_PARM_DESC(level5_osd, "Set level 5 to 0 while a menu is on screen");
static bool level5_subt = true;
module_param(level5_subt, bool, 0600);
MODULE_PARM_DESC(level5_subt, "Set level 5 to 0 while a subtitle is on screen");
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
static unsigned long rebuilt;
module_param(rebuilt, ulong, 0400);
static unsigned int shown;	/* DV_MENU, DV_SUBTITLE, DV_REPORTS */
module_param(shown, uint, 0400);

static DEFINE_MUTEX(report_lock);
static unsigned int apps[3];	/* under report_lock */
static bool dv_film;		/* the last picture was one this helper is for */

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
	int tb, lr;

	if ((int)r->regs[0] < 0 || !s || s->num_input < 1)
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
	WRITE_ONCE(dv_film, true);
	if (!READ_ONCE(enabled))
		return 0;

	rules.level5 = READ_ONCE(level5);
	/* The driver passes 0 for both while the menu layer is off. */
	rules.hide = dv_hide(READ_ONCE(level5_osd), READ_ONCE(level5_subt),
			     s->set_graphic_min_lum || s->set_graphic_max_lum, READ_ONCE(shown));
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
		dv_added_bars(&rules, &tb, &lr);
		bars_sent += (rules.level5 || tb || lr) && !rules.hide && rules.fits;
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
	WRITE_ONCE(dv_film, false);
	if (READ_ONCE(enabled))
		kept_other++;
	return 0;
}

/* The driver asks this at every refresh of the screen, also while the film is paused.
 * "Changed" makes it send the metadata of the present picture again. p3i's driver has
 * its own question in the same place (is_l5_gate_changed). While switched off all
 * reports and options look the same, so only the switch itself counts. */
static int after_policy(struct kretprobe_instance *ri, struct pt_regs *r)
{
	static unsigned int last;
	unsigned int now = !READ_ONCE(enabled) ? 0 : 1 | READ_ONCE(level5) << 1 | READ_ONCE(level5_osd) << 2 |
		READ_ONCE(level5_subt) << 3 | READ_ONCE(level5_cropped) << 4 |
		READ_ONCE(level6) << 5 | READ_ONCE(shown) << 6;

	if (now == last)
		return 0;
	last = now;
	if (READ_ONCE(dv_film)) {
		r->regs[0] |= 1;
		rebuilt++;
	}
	return 0;
}

static void report(struct file *file, unsigned long now)
{
	mutex_lock(&report_lock);
	WRITE_ONCE(shown, dv_report(apps, (unsigned long)file->private_data, now));
	file->private_data = (void *)now;
	mutex_unlock(&report_lock);
}

static int report_open(struct inode *inode, struct file *file)
{
	file->private_data = NULL;	/* misc_open leaves its own pointer here */
	return nonseekable_open(inode, file);
}

static ssize_t report_write(struct file *file, const char __user *buf, size_t size, loff_t *pos)
{
	u8 request[2];

	if (size != sizeof(request))
		return -EINVAL;
	if (copy_from_user(request, buf, size))
		return -EFAULT;
	if (request[0] != 1 || request[1] & ~(DV_MENU | DV_SUBTITLE))
		return -EINVAL;
	report(file, request[1] | DV_REPORTS);
	return size;
}

/* Also when Android ends the app. */
static int report_release(struct inode *inode, struct file *file)
{
	report(file, 0);
	return 0;
}

static const struct file_operations ops = {
	.owner = THIS_MODULE, .open = report_open, .write = report_write, .release = report_release,
};
static struct miscdevice device = {
	.minor = MISC_DYNAMIC_MINOR, .name = "ftav_dvlevels", .fops = &ops, .mode = 0600,
};

static struct kprobe frame_probe = {
	.symbol_name = "amdv_control_path", .pre_handler = before_frame,
};
static struct kretprobe library_probe = {
	.kp.symbol_name = "dovi:multi_control_path", .entry_handler = entry,
	.handler = after_library, .data_size = sizeof(void *), .maxactive = 4,
};
static struct kretprobe policy_probe = {
	.kp.symbol_name = "is_policy_changed", .handler = after_policy, .maxactive = 4,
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
	if (words[0] == BRK64_OPCODE_KPROBES)	/* another helper is attached already */
		words[0] = expected[0];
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
		goto frame;
	ret = register_kretprobe(&policy_probe);
	if (ret)
		goto library;
	ret = misc_register(&device);
	if (!ret)
		return 0;
	unregister_kretprobe(&policy_probe);
library:
	unregister_kretprobe(&library_probe);
frame:
	unregister_kprobe(&frame_probe);
	return ret;
}

static void __exit dvlevels_exit(void)
{
	misc_deregister(&device);
	unregister_kretprobe(&policy_probe);
	unregister_kretprobe(&library_probe);
	unregister_kprobe(&frame_probe);
}
module_init(dvlevels_init);
module_exit(dvlevels_exit);
MODULE_LICENSE("GPL");
