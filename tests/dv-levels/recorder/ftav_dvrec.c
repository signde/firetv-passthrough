// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle, for measuring only: keeps a copy of the Dolby Vision data of every picture, as the driver loads it into the chip's HDMI
 * output block (core 3), after any other helper has changed it. Changes nothing. Read /proc/ftav_dvrec, then take the module out.
 *
 * The driver fills one structure (new_m_dovi_setting) through the library's multi_control_path and loads it into the chip in
 * apply_stb_core_settings. The first call shows where the structure is, the second one when it is final.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/proc_fs.h>
#include <linux/vmalloc.h>
#include <linux/timekeeping.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#include "amdv.h"

#define WORDS 204	/* what the chip takes */
#define MAX_RECORDS 6000

struct record {
	u64 ns;
	u64 pts_us;		/* of the picture that is on its way */
	u32 number;		/* the driver's own picture count */
	u32 calls;		/* how often the same data was loaded again */
	u16 dst_format, low_latency;
	u32 words;
	u32 data[WORDS];
};

static uint limit = MAX_RECORDS;
module_param(limit, uint, 0400);
static uint count, library_calls, load_calls, full;
module_param(count, uint, 0400);
module_param(library_calls, uint, 0400);
module_param(load_calls, uint, 0400);
module_param(full, uint, 0400);

static struct record *rec;
static struct m_dovi_setting_s *setting;	/* the driver's own, never freed */
static u64 now_pts;
static u32 now_number;

static int before_frame(struct kprobe *p, struct pt_regs *r)
{
	const struct vframe_s *vf = (void *)r->regs[0];

	if (vf) {
		now_pts = vf->pts_us64;
		now_number = vf->omx_index;
	}
	return 0;
}

static int before_library(struct kprobe *p, struct pt_regs *r)
{
	struct m_dovi_setting_s *s = (void *)r->regs[0];

	/* The driver also calls it with an empty structure, to start the library again. */
	if (s && s->num_input >= 1 && s->vout_width) {
		WRITE_ONCE(setting, s);
		library_calls++;
	}
	return 0;
}

static int before_load(struct kprobe *p, struct pt_regs *r)
{
	const struct m_dovi_setting_s *s = READ_ONCE(setting);
	struct record *last, *n;
	u32 words;

	load_calls++;
	if (!s)
		return 0;
	words = min_t(u32, s->md_reg3.size, WORDS);
	last = count ? &rec[count - 1] : NULL;
	if (last && last->number == now_number && last->pts_us == now_pts && last->words == words &&
	    !memcmp(last->data, s->md_reg3.raw_metadata, words * 4)) {
		last->calls++;
		return 0;
	}
	if (count >= limit) {
		full++;
		return 0;
	}
	n = &rec[count];
	n->ns = ktime_get_mono_fast_ns();
	n->pts_us = now_pts;
	n->number = now_number;
	n->calls = 1;
	n->dst_format = s->dst_format;
	n->low_latency = s->use_ll_flag || s->dovi_ll_enable;
	n->words = words;
	memcpy(n->data, s->md_reg3.raw_metadata, words * 4);
	smp_wmb();	/* the count goes up when the record is complete */
	WRITE_ONCE(count, count + 1);
	return 0;
}

static ssize_t rec_read(struct file *f, char __user *to, size_t size, loff_t *pos)
{
	return simple_read_from_buffer(to, size, pos, rec, READ_ONCE(count) * sizeof(*rec));
}

static const struct file_operations fops = { .owner = THIS_MODULE, .read = rec_read };

static struct kprobe frame_probe = { .symbol_name = "amdv_control_path", .pre_handler = before_frame };
static struct kprobe library_probe = { .symbol_name = "dovi:multi_control_path", .pre_handler = before_library };
static struct kprobe load_probe = { .symbol_name = "apply_stb_core_settings", .pre_handler = before_load };
static struct kprobe *probes[] = { &frame_probe, &library_probe, &load_probe };

static int __init dvrec_init(void)
{
	/* The layout the library was built with, and where the PS7718 kernel keeps these fields. */
	BUILD_BUG_ON(sizeof(struct m_dovi_setting_s) != 0x4f58);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, md_reg3) != 0x44b0);
	BUILD_BUG_ON(offsetof(struct m_dovi_setting_s, dovi_ll_enable) != 0x4cdc);
	BUILD_BUG_ON(offsetof(struct vframe_s, axis) != 1352);
	BUILD_BUG_ON(sizeof(struct record) != 848);
	if (!kallsyms_lookup_name("dovi:multi_control_path"))
		return -ENODEV;
	limit = clamp_t(uint, limit, 1, MAX_RECORDS);
	rec = vzalloc(array_size(limit, sizeof(*rec)));
	if (!rec)
		return -ENOMEM;
	if (!proc_create("ftav_dvrec", 0400, NULL, &fops)) {
		vfree(rec);
		return -ENOMEM;
	}
	{
		int ret = register_kprobes(probes, ARRAY_SIZE(probes));

		if (ret) {
			remove_proc_entry("ftav_dvrec", NULL);
			vfree(rec);
			return ret;
		}
	}
	return 0;
}

static void __exit dvrec_exit(void)
{
	unregister_kprobes(probes, ARRAY_SIZE(probes));
	remove_proc_entry("ftav_dvrec", NULL);
	vfree(rec);
}
module_init(dvrec_init);
module_exit(dvrec_exit);
MODULE_LICENSE("GPL");
