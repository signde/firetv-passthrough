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
 *
 * Every update of the HDR data ends in update(), up to 100 times a second. It reads the registers and writes only what the
 * driver has reset. The helper looks at its own bits of a register and leaves the others as they are. If one of its own is
 * neither the driver's value nor the helper's, it steps back.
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
#define FMT_OURS (FMT_OUT | FMT_H | ROUND)
#define DITHER (1 << 4)		/* VPU_HDMI_DITH_CNTL */
/* the HDMI core, as config_hdmi21_tx() writes them */
#define MASK_OURS 0x3f		/* VP_INPUT_MASK: 2 bits for each component */
#define MASK_8BIT 0x2a		/* the low 4 bits off */
#define MAP_OURS (0x7 << 6)	/* VP_OUTPUT_MAPPING: what goes out as Cb */
#define MAP_444 (1 << 6)
#define MAP_422 (4 << 6)

static struct hdmitx_dev *(*get_dev)(void);
static enum hdmi_tf_type (*hdr_state)(void);
static enum hdmi_tf_type (*dv_state)(void);
static void (*avi_config)(enum avi_component_conf conf, u8 val);
static int (*packet_read)(u16 type, u8 *packet);
static u32 (*vpu_read)(u32 addr);
static void (*vpu_write)(u32 addr, u32 val);
static u32 (*core_read)(u32 addr);
static void (*core_write)(u32 addr, u32 val);

static DEFINE_RAW_SPINLOCK(lock);
static bool enabled = true, active, hooked;
module_param(active, bool, 0400);
static int dv_starting, mode_changing;	/* calls of the driver in progress */
static u32 set_fmt;			/* what the helper wrote to its bits */
static uint chroma;
module_param(chroma, uint, 0600);
MODULE_PARM_DESC(chroma, "4:2:2 colour sample: 0 = of the pixel it belongs to (default), 2 = average with the next one");
static uint switched, unknown, leftover, seen_fmt, seen_dither, seen_mask, seen_map;
module_param(switched, uint, 0400);	/* to 12 bits */
module_param(unknown, uint, 0400);	/* left alone: the registers were not as expected */
module_param(leftover, uint, 0400);	/* the driver would have seen Dolby Vision where there was none */
module_param(seen_fmt, uint, 0400);
module_param(seen_dither, uint, 0400);
module_param(seen_mask, uint, 0400);
module_param(seen_map, uint, 0400);

/* Whether a Dolby Vision packet with a signal is being sent. The driver uses one of two places for it. */
static bool dolby_signal(void)
{
	static const u16 types[] = { HDMI_INFOFRAME_TYPE_VENDOR, HDMI_INFOFRAME_TYPE_VENDOR2 };
	u8 p[32];	/* header, checksum, data */
	size_t i;

	for (i = 0; i < ARRAY_SIZE(types); i++) {
		if (packet_read(types[i], p) <= 0 || p[0] != 0x81)
			continue;
		switch (p[4] | p[5] << 8 | p[6] << 16) {
		case DOVI_IEEEOUI:
			if (p[2] == 0x1b && (p[7] & 2))
				return true;
			break;
		case HDMI_IEEE_OUI:	/* older displays: it only has this length with a signal */
			if (p[2] == 0x18)
				return true;
		}
	}
	return false;
}

/* When Dolby Vision ends, the driver leaves its packet on, with the signal bit off. It looks at that packet and the
 * colour format only, so with our 4:2:2 it would see low-latency Dolby Vision. A real one can only be on while the helper
 * is active if it started during a mode change. */
static bool only_leftover(enum hdmi_tf_type dv)
{
	return READ_ONCE(active) && dv == HDMI_DV_VSIF_LL && !dolby_signal();
}

static bool wanted(const struct hdmitx_dev *hdev)
{
	const struct hdmi_format_para *para = hdev->para;
	enum hdmi_tf_type hdr, dv;

	if (!enabled || dv_starting || !para || para->cs != HDMI_COLORSPACE_YUV444 || para->cd != COLORDEPTH_24B ||
	    !(hdev->rxcap.native_Mode & (1 << 4)))	/* the display takes 4:2:2 */
		return false;
	if (hdev->hdr_transfer_feature == T_BT709)	/* SDR was asked for: the driver ends the packet later */
		return false;
	hdr = hdr_state();	/* from the packet that is being sent */
	if (hdr != HDMI_HDR_SMPTE_2084 && hdr != HDMI_HDR_HLG)
		return false;
	dv = dv_state();
	return !(dv & HDMI_DV_TYPE) || only_leftover(dv);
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

/* The helper's bits of the format: as the helper set them, or as the driver did */
static bool known_fmt(u32 fmt)
{
	fmt &= FMT_OURS;
	return fmt == set_fmt || fmt == (seen_fmt & FMT_OURS);
}

/* Gives back what is still the helper's. If Dolby Vision has started in the meantime, the colour format in the AVI infoframe
 * and the dithering are already set for it. Lock held. */
static void to_444(const struct hdmitx_dev *hdev)
{
	u32 fmt, dither, mask, map;
	bool dolby;

	if (!active)
		return;
	active = false;
	fmt = vpu_read(VPU_HDMI_FMT_CTRL);
	if (!known_fmt(fmt))	/* the driver has set another format, all of it */
		return;
	dolby = dolby_signal();
	if (!dolby && hdev->infoframes.avi.avi.colorspace == HDMI_COLORSPACE_YUV422)
		avi_config(CONF_AVI_CS, HDMI_COLORSPACE_YUV444);
	map = read_map();
	if ((map & MAP_OURS) == MAP_422)
		write_map((map & ~MAP_OURS) | MAP_444);
	mask = core_read(VP_INPUT_MASK_IVCTX);
	if (!(mask & MASK_OURS))
		core_write(VP_INPUT_MASK_IVCTX, mask | MASK_8BIT);
	dither = vpu_read(VPU_HDMI_DITH_CNTL);
	if (!(dither & ROUND))
		vpu_write(VPU_HDMI_DITH_CNTL, dither | ROUND | (dolby ? 0 : seen_dither & DITHER));
	if ((fmt & FMT_OURS) == set_fmt)
		vpu_write(VPU_HDMI_FMT_CTRL, (fmt & ~FMT_OURS) | (seen_fmt & FMT_OURS));
}

/* Lock held. */
static void to_422(const struct hdmitx_dev *hdev)
{
	u32 fmt = vpu_read(VPU_HDMI_FMT_CTRL), dither = vpu_read(VPU_HDMI_DITH_CNTL);
	u32 mask = core_read(VP_INPUT_MASK_IVCTX), map = read_map();
	int cs = hdev->infoframes.avi.avi.colorspace;

	if (!active) {
		seen_fmt = fmt;
		seen_dither = dither;
		seen_mask = mask;
		seen_map = map;
		if ((fmt & FMT_OUT) || !(fmt & ROUND) || !(dither & ROUND) || (mask & MASK_OURS) != MASK_8BIT ||
		    (map & MAP_OURS) != MAP_444 || cs != HDMI_COLORSPACE_YUV444) {
			unknown++;
			return;
		}
		switched++;
		active = true;
	} else if (!known_fmt(fmt) || ((mask & MASK_OURS) && (mask & MASK_OURS) != MASK_8BIT) ||
		   ((map & MAP_OURS) != MAP_422 && (map & MAP_OURS) != MAP_444) ||
		   (cs != HDMI_COLORSPACE_YUV422 && cs != HDMI_COLORSPACE_YUV444)) {
		unknown++;
		to_444(hdev);
		return;
	}
	seen_dither |= dither & DITHER;	/* the driver may turn it on later */
	set_fmt = 1 | min(chroma, 2U) << 2;
	if ((fmt & FMT_OURS) != set_fmt)
		vpu_write(VPU_HDMI_FMT_CTRL, (fmt & ~FMT_OURS) | set_fmt);
	if (dither & (ROUND | DITHER))
		vpu_write(VPU_HDMI_DITH_CNTL, dither & ~(ROUND | DITHER));
	if (mask & MASK_OURS)
		core_write(VP_INPUT_MASK_IVCTX, mask & ~MASK_OURS);
	if ((map & MAP_OURS) != MAP_422)
		write_map((map & ~MAP_OURS) | MAP_422);
	if (cs != HDMI_COLORSPACE_YUV422)
		avi_config(CONF_AVI_CS, HDMI_COLORSPACE_YUV422);
}

static void update(void)
{
	struct hdmitx_dev *hdev = get_dev();
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	if (hdev && !mode_changing) {	/* its end comes back here */
		if (wanted(hdev))
			to_422(hdev);
		else
			to_444(hdev);
	}
	raw_spin_unlock_irqrestore(&lock, flags);
}

/* The driver has sent a new HDR packet. Without output there is nothing to do: a mode change follows. */
static int after(struct kretprobe_instance *ri, struct pt_regs *r)
{
	struct hdmitx_dev *hdev = get_dev();

	if (hdev && hdev->ready)
		update();
	return 0;
}

/* A Dolby Vision signal is about to start: its data only survives in the 4:4:4 format. Nothing may change that until the
 * driver has set all of it. */
static int before_vsif(struct kretprobe_instance *ri, struct pt_regs *r)
{
	enum eotf_type type = (enum eotf_type)r->regs[0];
	bool *dv = (bool *)ri->data;
	struct hdmitx_dev *hdev = get_dev();
	unsigned long flags;

	*dv = type == EOTF_T_DOLBYVISION || type == EOTF_T_LL_MODE || type == EOTF_T_DV_AHEAD;
	if (*dv) {
		raw_spin_lock_irqsave(&lock, flags);
		dv_starting++;
		if (hdev && hdev->ready && !mode_changing)
			to_444(hdev);
		raw_spin_unlock_irqrestore(&lock, flags);
	}
	return 0;
}

static int after_vsif(struct kretprobe_instance *ri, struct pt_regs *r)
{
	unsigned long flags;

	if (*(bool *)ri->data) {
		raw_spin_lock_irqsave(&lock, flags);
		dv_starting--;
		raw_spin_unlock_irqrestore(&lock, flags);
	}
	return after(ri, r);
}

/* A mode change writes all of it again, for the format Fire OS chose. The output may be off here: touch nothing. */
static int before_mode(struct kretprobe_instance *ri, struct pt_regs *r)
{
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	mode_changing++;
	raw_spin_unlock_irqrestore(&lock, flags);
	return 0;
}

/* If it failed, the driver gave up before it wrote anything: the registers are still as the helper left them. Whatever came
 * in the meantime is handled now. The driver itself uses the HDMI core right after this, so it can be reached. */
static int after_mode(struct kretprobe_instance *ri, struct pt_regs *r)
{
	bool done = (int)regs_return_value(r) >= 0;
	unsigned long flags;

	raw_spin_lock_irqsave(&lock, flags);
	mode_changing--;
	if (done)
		active = false;
	raw_spin_unlock_irqrestore(&lock, flags);
	update();
	return 0;
}

/* The driver asks whether Dolby Vision is on. It would end it with the next HDR data and set its own format. */
static int after_dv_state(struct kretprobe_instance *ri, struct pt_regs *r)
{
	if (only_leftover((enum hdmi_tf_type)regs_return_value(r))) {
		r->regs[0] = HDMI_NONE;
		leftover++;
	}
	return 0;
}

static struct kretprobe hdr_probe = { .handler = after, .maxactive = 4 };
static struct kretprobe vsif_probe = {
	.entry_handler = before_vsif, .handler = after_vsif, .data_size = sizeof(bool), .maxactive = 4,
};
static struct kretprobe mode_probe = { .entry_handler = before_mode, .handler = after_mode, .maxactive = 4 };
static struct kretprobe dv_probe = { .handler = after_dv_state, .maxactive = 8 };
static struct kretprobe *probes[] = { &hdr_probe, &vsif_probe, &mode_probe, &dv_probe };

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
	enum hdmi_colorspace avi;

	if (!strnstr(hdev->fmt_attr, "bit", sizeof(hdev->fmt_attr)))
		return false;
	if (probe_kernel_read(&avi, &hdev->infoframes.avi.avi.colorspace, sizeof(avi)) || (unsigned int)avi > HDMI_COLORSPACE_YUV420)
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
	dv_state = (void *)kallsyms_lookup_name("hdmitx21_get_cur_dv_st");
	avi_config = (void *)kallsyms_lookup_name("hdmi_avi_infoframe_config");
	packet_read = (void *)kallsyms_lookup_name("hdmitx_infoframe_rawget");
	vpu_read = (void *)kallsyms_lookup_name("hd21_read_reg");
	vpu_write = (void *)kallsyms_lookup_name("hd21_write_reg");
	core_read = (void *)kallsyms_lookup_name("hdmitx21_rd_reg");
	core_write = (void *)kallsyms_lookup_name("hdmitx21_wr_reg");
	each_symbol = (void *)kallsyms_lookup_name("kallsyms_on_each_symbol");
	mode_probe.kp.addr = (void *)kallsyms_lookup_name("hdmitx21_set_display");
	dv_probe.kp.addr = (void *)dv_state;
	if (!get_dev || !hdr_state || !dv_state || !avi_config || !packet_read || !vpu_read || !vpu_write || !core_read ||
	    !core_write || !each_symbol || !mode_probe.kp.addr) {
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
	dv_starting = mode_changing = 0;	/* a call in progress no longer comes back here */
	if (get_dev()->ready)
		update();
}
module_init(hdr10_init);
module_exit(hdr10_exit);
MODULE_LICENSE("GPL");
