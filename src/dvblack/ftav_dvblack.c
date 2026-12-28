// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: correct the brightness and colour steps of display-led Dolby Vision (dv_black.h).
 *
 * Only for a Dolby Vision film played display-led (the display does the tone mapping), the one case it was measured for.
 * The amounts were measured on this chip (T7) in front of the HDMI block, on 120 patches: they are not S922X's.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <asm/debug-monitors.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#include "amdv.h"
#include "dv_black.h"

static bool enabled = true;
module_param(enabled, bool, 0600);
MODULE_PARM_DESC(enabled, "Correct the output");
static uint luma = 3;
module_param(luma, uint, 0600);
MODULE_PARM_DESC(luma, "Steps of 4096 added to every brightness but black (at most 16)");
static uint off1 = 0x802;
module_param(off1, uint, 0600);
static uint off2 = 0x800;
module_param(off2, uint, 0600);
MODULE_PARM_DESC(off2, "Colour offsets of the last stage (0x7f0 to 0x810, the library's own is 0x800)");

static bool active;	/* the last frame was corrected */
static unsigned long done, kept_other, kept_offsets;
module_param(active, bool, 0400);
module_param(done, ulong, 0400);
module_param(kept_other, ulong, 0400);
module_param(kept_offsets, ulong, 0400);

/* amdv_hw.c */
#define CHANGE_TC 0x100		/* load the video curves */
#define CHANGE_TC2 0x200
#define CONST_TC2 0x200000	/* the menu curves are not valid until the next CHANGE_TC2 */

static struct dv_black_own own;
static struct dv_black_rules last;
static struct m_dovi_setting_s *seen;	/* own belongs to this one */
static bool menu_const;
static DEFINE_RAW_SPINLOCK(lock);

static int before_library(struct kretprobe_instance *ri, struct pt_regs *r)
{
	struct m_dovi_setting_s *s = (void *)r->regs[0];
	unsigned long flags;

	*(struct m_dovi_setting_s **)ri->data = s;
	raw_spin_lock_irqsave(&lock, flags);
	if (s && s == seen)
		dv_black_restore(&own, &s->core1[0].dm_lut, &s->dm_lut2, &s->dm_reg3);
	raw_spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static bool wanted(const struct m_dovi_setting_s *s)
{
	const struct private_info_s *film;

	if (s->pri_input < 0 || s->pri_input >= NUM_IPCORE1)
		return false;
	/* With two videos the driver gives each its own curves. For one it uses core1[0], whichever input that is. */
	if (s->input[0].valid && s->input[1].valid)
		return false;
	film = &s->input[s->pri_input];
	return film->valid && film->src_format == FORMAT_DOVI && film->input_mode == IN_MODE_OTT &&
	       s->dst_format == FORMAT_DOVI && !s->use_ll_flag && !s->dovi_ll_enable && s->set_priority == V_PRIORITY;
}

static int after_library(struct kretprobe_instance *ri, struct pt_regs *r)
{
	struct m_dovi_setting_s *s = *(struct m_dovi_setting_s **)ri->data;
	struct dv_black_rules now = { min(READ_ONCE(luma), 16U), clamp(READ_ONCE(off1), 0x7f0U, 0x810U),
				      clamp(READ_ONCE(off2), 0x7f0U, 0x810U) };
	int flag = (int)r->regs[0];
	unsigned long flags;
	bool on = false;

	/* The driver also calls it with an empty setting, to start the library afresh. */
	if (!s || s->num_input < 1)
		return 0;
	raw_spin_lock_irqsave(&lock, flags);
	if (flag >= 0) {
		if (flag & CONST_TC2)
			menu_const = true;
		else if (flag & CHANGE_TC2)
			menu_const = false;
	}
	if (READ_ONCE(enabled) && flag >= 0) {
		if (!wanted(s))
			kept_other++;
		else if (!dv_black_apply(&own, &s->core1[0].dm_lut, &s->dm_lut2, &s->dm_reg3, !menu_const, &now))
			kept_offsets++;
		else
			on = true;
	}
	if (on) {
		seen = s;
		done++;
	}
	/* The driver loads the video curves only when told they changed. */
	if (flag >= 0 && (on != active || (on && memcmp(&now, &last, sizeof(now)))))
		r->regs[0] = flag | CHANGE_TC;
	if (flag >= 0)
		active = on;
	last = now;
	raw_spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static struct kretprobe library_probe = {
	.kp.symbol_name = "dovi:multi_control_path", .entry_handler = before_library,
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
	if (words[0] == BRK64_OPCODE_KPROBES)	/* another helper is attached already */
		words[0] = expected[0];
	return !memcmp(words, expected, sizeof(words));
}

static int __init dvblack_init(void)
{
	/* The layout the library was built with (its own debug information). */
	BUILD_BUG_ON(sizeof(struct m_dovi_setting_s) != 0x4f58);
	BUILD_BUG_ON(sizeof(struct private_info_s) != 0x68);
	BUILD_BUG_ON(sizeof(struct dm_lut_ipcore) != 4 * 5 * 256);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, pri_input) != 0x8);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, dst_format) != 0x58);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, input) != 0x60);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, md_reg3) != 0x44b0);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, dovi_ll_enable) != 0x4cdc);
	if (!verified())
		return -ENODEV;
	return register_kretprobe(&library_probe);
}

/* Set enabled to 0 and let one frame pass first: the chip keeps the corrected curves until it is given new ones. */
static void __exit dvblack_exit(void)
{
	unsigned long flags;

	WRITE_ONCE(enabled, false);
	unregister_kretprobe(&library_probe);
	raw_spin_lock_irqsave(&lock, flags);
	if (seen)
		dv_black_restore(&own, &seen->core1[0].dm_lut, &seen->dm_lut2, &seen->dm_reg3);
	raw_spin_unlock_irqrestore(&lock, flags);
}
module_init(dvblack_init);
module_exit(dvblack_exit);
MODULE_LICENSE("GPL");
