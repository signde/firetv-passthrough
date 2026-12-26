// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: send HDR10 and HLG with 12 bits instead of 8.
 *
 * Fire OS chooses the HDMI format before it knows what plays. For a Dolby Vision display it takes the one Dolby Vision
 * needs, 4:4:4 with 8 bits, and keeps it for everything. The HDMI block then reduces HDR10's 10 bits to 8 and dithers.
 *
 * 4:2:2 with 12 bits runs at the same HDMI clock (4:2:2 has no deep colour mode), so the link itself, HDCP and the mode
 * stay as they are. Only what the driver sets for the format differs: the VPU's formatter, two registers of the HDMI
 * core and the AVI infoframe. That is switched while an HDR10 or HLG signal is on, and switched back before a Dolby
 * Vision signal starts, for SDR, and on a mode change. Films are 4:2:0, so 4:2:2 loses no colour detail.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/hdmi.h>
#include <linux/platform_device.h>
#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vout/hdmi_tx21/hdmi_info_global.h>
#include <linux/amlogic/media/vout/hdmi_tx21/hdmi_tx_module.h>
#include "hdmi_tx.h"
#include "hw/common.h"
#include "hw/register.h"
#include "hw/hdmi_tx_reg.h"

/* VPU_HDMI_FMT_CTRL */
#define FMT_OUT 0x3		/* 0 = as it comes (4:4:4), 1 = 4:2:2 */
#define FMT_H (0x3 << 2)	/* the 4:2:2 colour sample: 0 = pixel 0, 1 = pixel 1, 2 = their average */
#define ROUND (1 << 10)		/* round to 10 bits; also in VPU_HDMI_DITH_CNTL, to 8 bits */
#define DITHER (1 << 4)		/* VPU_HDMI_DITH_CNTL */
/* the HDMI core, as config_hdmi21_tx() writes them */
#define MASK_8BIT 0x2a		/* VP_INPUT_MASK: the low 4 bits off */
#define MAP_444 0x440		/* VP_OUTPUT_MAPPING */
#define MAP_422 0x500

static struct hdmitx_dev *(*get_dev)(void);
static enum hdmi_tf_type (*hdr_state)(void);
static bool (*dv_on)(void);
static void (*avi_config)(enum avi_component_conf conf, u8 val);
static u32 (*vpu_read)(u32 addr);
static void (*vpu_write)(u32 addr, u32 val);
static u32 (*core_read)(u32 addr);
static void (*core_write)(u32 addr, u32 val);

static DEFINE_RAW_SPINLOCK(lock);
static bool enabled = true, active, hooked;
module_param(active, bool, 0400);
static uint chroma;
module_param(chroma, uint, 0600);
MODULE_PARM_DESC(chroma, "4:2:2 colour sample: 0 = of the pixel it belongs to (default), 2 = average with the next one");
static uint switched, unknown, seen_fmt, seen_dither, seen_mask, seen_map;
module_param(switched, uint, 0400);	/* to 12 bits */
module_param(unknown, uint, 0400);	/* left alone: the registers were not as expected */
module_param(seen_fmt, uint, 0400);
module_param(seen_dither, uint, 0400);
module_param(seen_mask, uint, 0400);
module_param(seen_map, uint, 0400);

static bool wanted(const struct hdmitx_dev *hdev)
{
	const struct hdmi_format_para *para = hdev->para;
	enum hdmi_tf_type hdr;

	if (!enabled || !para || para->cs != HDMI_COLORSPACE_YUV444 || para->cd != COLORDEPTH_24B ||
	    !(hdev->rxcap.native_Mode & (1 << 4)))	/* the display takes 4:2:2 */
		return false;
	if (hdev->hdr_transfer_feature == T_BT709)	/* SDR was asked for: the driver ends the packet later */
		return false;
	hdr = hdr_state();	/* from the packet that is being sent */
	return (hdr == HDMI_HDR_SMPTE_2084 || hdr == HDMI_HDR_HLG) && !dv_on();
}

static u32 read_map(void)
{
	return core_read(VP_OUTPUT_MAPPING_IVCTX) | core_read(VP_OUTPUT_MAPPING_IVCTX + 1) << 8;
}

static void write_map(u32 map)
{
	core_write(VP_OUTPUT_MAPPING_IVCTX, map & 0xff);
	core_write(VP_OUTPUT_MAPPING_IVCTX + 1, map >> 8);
}

/* lock held */
static void to_422(void)
{
	u32 fmt = vpu_read(VPU_HDMI_FMT_CTRL), dither = vpu_read(VPU_HDMI_DITH_CNTL);

	if (!active) {
		seen_fmt = fmt;
		seen_dither = dither;
		seen_mask = core_read(VP_INPUT_MASK_IVCTX);
		seen_map = read_map();
		if ((fmt & FMT_OUT) || !(fmt & ROUND) || !(dither & ROUND) || seen_mask != MASK_8BIT ||
		    seen_map != MAP_444) {
			unknown++;
			return;
		}
		switched++;
	}
	active = true;
	vpu_write(VPU_HDMI_FMT_CTRL, (fmt & ~(FMT_OUT | FMT_H | ROUND)) | 1 | min(chroma, 2U) << 2);
	vpu_write(VPU_HDMI_DITH_CNTL, dither & ~(ROUND | DITHER));
	core_write(VP_INPUT_MASK_IVCTX, 0);
	write_map(MAP_422);
	avi_config(CONF_AVI_CS, HDMI_COLORSPACE_YUV422);
}

/* lock held */
static void to_444(void)
{
	if (!active)
		return;
	active = false;
	avi_config(CONF_AVI_CS, HDMI_COLORSPACE_YUV444);
	write_map(MAP_444);
	core_write(VP_INPUT_MASK_IVCTX, MASK_8BIT);
	vpu_write(VPU_HDMI_DITH_CNTL, seen_dither | DITHER);
	vpu_write(VPU_HDMI_FMT_CTRL, seen_fmt);
}

static void update(void)
{
	struct hdmitx_dev *hdev = get_dev();
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	if (hdev && wanted(hdev))
		to_422();
	else
		to_444();
	raw_spin_unlock_irqrestore(&lock, flags);
}

/* The driver has sent a new HDR packet or Dolby Vision data. Without output there is nothing to do: a mode change
 * follows. */
static int after(struct kretprobe_instance *ri, struct pt_regs *r)
{
	struct hdmitx_dev *hdev = get_dev();

	if (hdev && hdev->ready)
		update();
	return 0;
}

static int after_mode(struct kretprobe_instance *ri, struct pt_regs *r)
{
	if ((int)regs_return_value(r) >= 0)
		update();
	return 0;
}

/* A Dolby Vision signal is about to start: its data only survives in the 4:4:4 format. */
static int before_vsif(struct kretprobe_instance *ri, struct pt_regs *r)
{
	enum eotf_type type = (enum eotf_type)r->regs[0];
	unsigned long flags;

	if (type == EOTF_T_DOLBYVISION || type == EOTF_T_LL_MODE || type == EOTF_T_DV_AHEAD) {
		raw_spin_lock_irqsave(&lock, flags);
		to_444();
		raw_spin_unlock_irqrestore(&lock, flags);
	}
	return 0;
}

/* A mode change writes all of it again, for the format Fire OS chose. The output may be off here: write nothing. */
static int before_mode(struct kretprobe_instance *ri, struct pt_regs *r)
{
	active = false;
	return 0;
}

static struct kretprobe hdr_probe = { .handler = after, .maxactive = 4 };
static struct kretprobe vsif_probe = { .entry_handler = before_vsif, .handler = after, .maxactive = 4 };
static struct kretprobe mode_probe = { .entry_handler = before_mode, .handler = after_mode, .maxactive = 4 };
static struct kretprobe *probes[] = { &hdr_probe, &vsif_probe, &mode_probe };

static int set_enabled(const char *val, const struct kernel_param *kp)
{
	int ret = param_set_bool(val, kp);

	if (!ret && hooked && get_dev()->ready)
		update();
	return ret;
}
static const struct kernel_param_ops enabled_ops = { .set = set_enabled, .get = param_get_bool };
module_param_cb(enabled, &enabled_ops, &enabled, 0600);
MODULE_PARM_DESC(enabled, "Send HDR10 and HLG with 12 bits");

/* The kernel has two static functions of each name, one for each generation of HDMI block. The right one calls the
 * infoframe code of this block. */
struct search {
	const char *name;
	unsigned long calls, found;
};

static int (*each_symbol)(int (*fn)(void *data, const char *name, struct module *mod, unsigned long addr), void *data);

static int check_symbol(void *data, const char *name, struct module *mod, unsigned long addr)
{
	struct search *s = data;
	u32 word;
	int i;

	if (mod || strcmp(name, s->name))
		return 0;
	for (i = 0; i < 0x600 / 4; i++, addr += 4) {
		if (probe_kernel_read(&word, (void *)addr, sizeof(word)))
			return 0;
		if (word >> 26 == 0x25 && addr + ((s32)(word << 6) >> 4) == s->calls) {
			s->found = addr - i * 4;
			return 1;
		}
	}
	return 0;
}

static void *find(const char *name)
{
	struct search s = { .name = name, .calls = (unsigned long)avi_config };

	each_symbol(check_symbol, &s);
	return (void *)s.found;
}

/* The driver's structure as this was built: its format, as text and as numbers, has to make sense. */
static bool __init known_layout(const struct hdmitx_dev *hdev)
{
	typeof(hdev->para->cd) cd;
	typeof(hdev->para->cs) cs;

	if (!strnstr(hdev->fmt_attr, "bit", sizeof(hdev->fmt_attr)))
		return false;
	if (!hdev->para)	/* no mode set yet */
		return true;
	if (probe_kernel_read(&cd, &hdev->para->cd, sizeof(cd)) || probe_kernel_read(&cs, &hdev->para->cs, sizeof(cs)))
		return false;
	if (!cd && !cs)	/* the same: started with the display off */
		return true;
	if (cd >= COLORDEPTH_24B && cd <= COLORDEPTH_48B && cs <= HDMI_COLORSPACE_YUV420)
		return true;
	pr_warn("ftav_hdr10: format %d/%d\n", cd, cs);
	return false;
}

static int __init hdr10_init(void)
{
	struct hdmitx_dev *hdev;
	int ret;

	get_dev = (void *)kallsyms_lookup_name("get_hdmitx21_device");
	hdr_state = (void *)kallsyms_lookup_name("hdmitx21_get_cur_hdr_st");
	dv_on = (void *)kallsyms_lookup_name("hdmitx21_dv_en");
	avi_config = (void *)kallsyms_lookup_name("hdmi_avi_infoframe_config");
	vpu_read = (void *)kallsyms_lookup_name("hd21_read_reg");
	vpu_write = (void *)kallsyms_lookup_name("hd21_write_reg");
	core_read = (void *)kallsyms_lookup_name("hdmitx21_rd_reg");
	core_write = (void *)kallsyms_lookup_name("hdmitx21_wr_reg");
	each_symbol = (void *)kallsyms_lookup_name("kallsyms_on_each_symbol");
	mode_probe.kp.addr = (void *)kallsyms_lookup_name("hdmitx21_set_display");
	if (!get_dev || !hdr_state || !dv_on || !avi_config || !vpu_read || !vpu_write || !core_read || !core_write ||
	    !each_symbol || !mode_probe.kp.addr) {
		pr_warn("ftav_hdr10: a function of the HDMI driver is missing\n");
		return -ENODEV;
	}
	hdr_probe.kp.addr = find("hdmitx_set_drm_pkt");
	vsif_probe.kp.addr = find("hdmitx_set_vsif_pkt");
	if (!hdr_probe.kp.addr || !vsif_probe.kp.addr) {
		pr_warn("ftav_hdr10: the packet functions of the HDMI driver are not the known ones\n");
		return -ENODEV;
	}
	hdev = get_dev();
	if (!hdev || !known_layout(hdev)) {
		pr_warn("ftav_hdr10: the HDMI driver's structure is not the known one\n");
		return -ENODEV;
	}
	ret = register_kretprobes(probes, ARRAY_SIZE(probes));
	if (ret)
		return ret;
	hooked = true;
	if (hdev->ready)
		update();	/* something may be playing already */
	return 0;
}

static void __exit hdr10_exit(void)
{
	enabled = false;
	unregister_kretprobes(probes, ARRAY_SIZE(probes));
	if (get_dev()->ready)
		update();
}
module_init(hdr10_init);
module_exit(hdr10_exit);
MODULE_LICENSE("GPL");
