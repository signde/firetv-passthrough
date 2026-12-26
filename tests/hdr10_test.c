// SPDX-License-Identifier: GPL-2.0-or-later
/* The helper's code (helper.inc, without its includes) with a model of the HDMI driver: the registers it writes, its
 * "ready" flag, and the functions the helper attaches to. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t s32;
typedef unsigned int uint;
#define __init
#define __exit
#define module_param(name, type, mode)
#define module_param_cb(name, ops, arg, mode)
#define MODULE_PARM_DESC(name, text)
#define MODULE_LICENSE(text)
#define module_init(fn)
#define module_exit(fn)
#define pr_warn(...) ((void)0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))

struct module;
struct pt_regs { unsigned long regs[31]; };
#define regs_return_value(r) ((r)->regs[0])
struct kernel_param;
struct kernel_param_ops {
	int (*set)(const char *val, const struct kernel_param *kp);
	int (*get)(char *buffer, const struct kernel_param *kp);
};
static bool *param_target;
static int param_set_bool(const char *val, const struct kernel_param *kp)
{
	*param_target = *val == '1';
	return 0;
}
static int param_get_bool(char *buffer, const struct kernel_param *kp) { return 0; }

static int locked;
#define DEFINE_RAW_SPINLOCK(name) int name
#define raw_spin_lock_irqsave(l, flags) do { (void)(l); (flags) = 0; assert(!locked++); } while (0)
#define raw_spin_unlock_irqrestore(l, flags) do { (void)(l); (void)(flags); assert(locked-- == 1); } while (0)

struct kretprobe_instance { int unused; };
struct kretprobe {
	struct { void *addr; } kp;
	int (*handler)(struct kretprobe_instance *ri, struct pt_regs *r);
	int (*entry_handler)(struct kretprobe_instance *ri, struct pt_regs *r);
	int maxactive;
};
static bool attached;
static int register_kretprobes(struct kretprobe **p, int n) { attached = true; return 0; }
static void unregister_kretprobes(struct kretprobe **p, int n) { attached = false; }
static long probe_kernel_read(void *to, const void *from, size_t n) { memcpy(to, from, n); return 0; }
static char *strnstr(const char *s, const char *find, size_t n)
{
	for (; n >= strlen(find) && *s; s++, n--)
		if (!strncmp(s, find, strlen(find)))
			return (char *)s;
	return NULL;
}
static unsigned long kallsyms_lookup_name(const char *name);

/* the driver's names and values */
enum hdmi_colorspace { HDMI_COLORSPACE_RGB, HDMI_COLORSPACE_YUV422, HDMI_COLORSPACE_YUV444, HDMI_COLORSPACE_YUV420 };
enum { COLORDEPTH_24B = 4, COLORDEPTH_36B = 6, COLORDEPTH_48B };
enum hdmi_tf_type { HDMI_NONE, HDMI_HDR_SMPTE_2084 = 0x11, HDMI_HDR_HLG, HDMI_HDR_SDR = 0x14 };
enum eotf_type { EOTF_T_NULL, EOTF_T_DOLBYVISION, EOTF_T_HDR10, EOTF_T_SDR, EOTF_T_LL_MODE, EOTF_T_DV_AHEAD };
enum avi_component_conf { CONF_AVI_CS };
enum { T_BT709 = 1, T_SMPTE_ST_2084 = 0x10, T_HLG = 0x12 };
struct hdmi_format_para { int cd, cs; };
struct hdmitx_dev {
	struct hdmi_format_para *para;
	struct { u8 native_Mode; } rxcap;
	int ready;
	u32 hdr_transfer_feature;
	char fmt_attr[16];
};
#define VPU_HDMI_FMT_CTRL 0
#define VPU_HDMI_DITH_CNTL 1
#define VP_INPUT_MASK_IVCTX 0xb18
#define VP_OUTPUT_MAPPING_IVCTX 0xb44

#include "helper.inc"

/* the model */
static struct hdmi_format_para chosen = { COLORDEPTH_24B, HDMI_COLORSPACE_YUV444 };
static struct hdmitx_dev dev = { .rxcap = { 0x30 }, .fmt_attr = "444,8bit" };
static u32 vpu[2];
static u8 core[0x1000];
static int avi_cs, hdr_packet;
static bool dolby, power;	/* power: registers can be reached */

__attribute__((aligned(16))) static struct hdmitx_dev *m_dev(void) { return &dev; }
__attribute__((aligned(16))) static enum hdmi_tf_type m_hdr(void) { assert(power); return hdr_packet; }
__attribute__((aligned(16))) static bool m_dv(void) { return dolby; }
__attribute__((aligned(16))) static void m_avi(enum avi_component_conf c, u8 v) { assert(power); avi_cs = v; }
__attribute__((aligned(16))) static u32 m_vr(u32 a) { assert(power); return vpu[a]; }
__attribute__((aligned(16))) static void m_vw(u32 a, u32 v) { assert(power); vpu[a] = v; }
__attribute__((aligned(16))) static u32 m_cr(u32 a) { assert(power); return core[a]; }
__attribute__((aligned(16))) static void m_cw(u32 a, u32 v) { assert(power && v < 256); core[a] = v; }
static u32 old_drm[0x600 / 4], new_drm[0x600 / 4], old_vsif[0x600 / 4], new_vsif[0x600 / 4];

__attribute__((aligned(16))) static int m_each(int (*fn)(void *, const char *, struct module *, unsigned long), void *data)
{
	static const struct { const char *name; u32 *code; } all[] = {
		{ "hdmitx_set_emp_pkt", new_drm }, { "hdmitx_set_drm_pkt", old_drm }, { "hdmitx_set_drm_pkt", new_drm },
		{ "hdmitx_set_vsif_pkt", old_vsif }, { "hdmitx_set_vsif_pkt", new_vsif } };
	for (size_t i = 0; i < ARRAY_SIZE(all); i++) {
		int ret = fn(data, all[i].name, NULL, (unsigned long)all[i].code);
		if (ret)
			return ret;
	}
	return 0;
}

static const char *missing = "";
static unsigned long kallsyms_lookup_name(const char *name)
{
	static const struct { const char *name; void *fn; } all[] = {
		{ "get_hdmitx21_device", m_dev }, { "hdmitx21_get_cur_hdr_st", m_hdr }, { "hdmitx21_dv_en", m_dv },
		{ "hdmi_avi_infoframe_config", m_avi }, { "hd21_read_reg", m_vr }, { "hd21_write_reg", m_vw },
		{ "hdmitx21_rd_reg", m_cr }, { "hdmitx21_wr_reg", m_cw }, { "kallsyms_on_each_symbol", m_each },
		{ "hdmitx21_set_display", new_drm } };
	for (size_t i = 0; i < ARRAY_SIZE(all); i++)
		if (!strcmp(name, all[i].name) && strcmp(name, missing))
			return (unsigned long)all[i].fn;
	return 0;
}

static void call(u32 *code, int at, void *fn)
{
	long d = ((long)fn - (long)(code + at)) / 4;

	assert(d >= -(1L << 25) && d < 1L << 25);
	code[at] = 0x94000000 | (d & 0x3ffffff);
}

static struct kretprobe_instance ri;
static struct pt_regs regs;
static int enter(struct kretprobe *p, unsigned long arg)
{
	regs.regs[0] = arg;
	return attached && p->entry_handler ? p->entry_handler(&ri, &regs) : 0;
}
static void leave(struct kretprobe *p, unsigned long ret)
{
	regs.regs[0] = ret;
	if (attached)
		p->handler(&ri, &regs);
}

static void dither_config(void)
{
	vpu[1] = chosen.cd == COLORDEPTH_24B && !dolby ? vpu[1] | 1 << 4 : vpu[1] & ~(1 << 4);
}

/* what the driver writes for a format in hdmitx_set_dispmode(), config_hdmi21_tx() and construct_avi_packet() */
static void format(int cs, int cd)
{
	u32 map = cs == HDMI_COLORSPACE_YUV422 ? 2 << 9 | 4 << 6 : 2 << 9 | 1 << 6;

	vpu[0] = (cs == HDMI_COLORSPACE_YUV422) | 2 << 2 | (cd == COLORDEPTH_24B) << 10 | 2 << 22;
	vpu[1] = (cd == COLORDEPTH_24B) << 10;
	core[VP_INPUT_MASK_IVCTX] = (6 - cd) * 0x15;
	core[VP_OUTPUT_MAPPING_IVCTX] = map & 0xff;
	core[VP_OUTPUT_MAPPING_IVCTX + 1] = map >> 8;
	avi_cs = cs;
}

static void mode_set(void)
{
	dev.ready = 0;
	power = false;
	enter(&mode_probe, 0);
	power = true;
	format(chosen.cs, chosen.cd);
	dither_config();
	leave(&mode_probe, 0);
	dev.ready = 1;
}

/* For SDR the driver only notes it. A work item sends the packet without HDR afterwards. */
static void hdr(int type)
{
	bool sdr = type == HDMI_HDR_SDR;

	enter(&hdr_probe, 0);
	dev.hdr_transfer_feature = sdr ? T_BT709 : type == HDMI_HDR_HLG ? T_HLG : T_SMPTE_ST_2084;
	if (!sdr)
		hdr_packet = type;
	leave(&hdr_probe, 0);
}

static void hdr_work(void)
{
	if (dev.hdr_transfer_feature == T_BT709)
		hdr_packet = HDMI_HDR_SDR;
}

static void vsif(enum eotf_type type)
{
	enter(&vsif_probe, type);
	if (type == EOTF_T_DOLBYVISION) {
		/* Dolby Vision's data needs every bit of the 8-bit 4:4:4 format as the driver set it. */
		assert(!(vpu[0] & 3) && core[VP_INPUT_MASK_IVCTX] == 0x2a && core[VP_OUTPUT_MAPPING_IVCTX] == 0x40 &&
		       core[VP_OUTPUT_MAPPING_IVCTX + 1] == 4);
		dolby = true;
		hdr_packet = HDMI_NONE;
		dev.hdr_transfer_feature = T_BT709;
		avi_cs = HDMI_COLORSPACE_RGB;
	} else if (dolby) {
		dolby = false;
		avi_cs = chosen.cs;
	}
	dither_config();
	leave(&vsif_probe, 0);
}

static void expect(int cs, int cd, bool ours, int line)
{
	u32 v[2];
	u8 c[3] = { core[VP_INPUT_MASK_IVCTX], core[VP_OUTPUT_MAPPING_IVCTX], core[VP_OUTPUT_MAPPING_IVCTX + 1] };
	int a = avi_cs, keep = chosen.cd;

	memcpy(v, vpu, sizeof(v));
	format(cs, cd);
	chosen.cd = cd;
	dither_config();
	chosen.cd = keep;
	if (ours)
		vpu[0] = (vpu[0] & ~(3 << 2)) | chroma << 2;
	if (memcmp(v, vpu, sizeof(v)) || c[0] != core[VP_INPUT_MASK_IVCTX] || c[1] != core[VP_OUTPUT_MAPPING_IVCTX] ||
	    c[2] != core[VP_OUTPUT_MAPPING_IVCTX + 1] || (!dolby && a != avi_cs)) {
		fprintf(stderr, "line %d: fmt %x/%x dither %x/%x mask %x map %x%02x avi %d\n", line, v[0], vpu[0], v[1], vpu[1], c[0],
		       c[2], c[1], a);
		assert(0);
	}
	avi_cs = a;
}
#define FULL() expect(HDMI_COLORSPACE_YUV422, COLORDEPTH_36B, true, __LINE__)
#define OWN() expect(chosen.cs, chosen.cd, false, __LINE__)

int main(void)
{
	param_target = &enabled;
	dev.para = &chosen;
	call(old_drm, 40, m_vr);
	call(new_drm, 300, m_avi);
	call(old_vsif, 9, m_cw);
	call(new_vsif, 77, m_avi);

	/* A driver without one of the functions, or with another layout: refused. */
	missing = "hdmitx21_dv_en";
	assert(hdr10_init() == -ENODEV && !attached);
	missing = "";
	strcpy(dev.fmt_attr, "\x7f");
	assert(hdr10_init() == -ENODEV && !attached);
	strcpy(dev.fmt_attr, "444,8bit");
	chosen.cs = 0x11a0;
	assert(hdr10_init() == -ENODEV && !attached);

	/* Loaded with the display off: no format yet, no register can be reached. Then the display comes on. */
	chosen.cd = chosen.cs = 0;
	assert(!hdr10_init() && attached);
	hdr10_exit();
	enabled = true;
	assert(!hdr10_init());
	chosen.cd = COLORDEPTH_24B, chosen.cs = HDMI_COLORSPACE_YUV444;
	hdr_packet = HDMI_HDR_SMPTE_2084;
	dev.hdr_transfer_feature = T_SMPTE_ST_2084;
	mode_set(); FULL();
	hdr(HDMI_HDR_SDR); OWN();
	hdr_work(); OWN();
	hdr10_exit();
	enabled = true;
	switched = 0;
	assert(!hdr10_init() && attached);
	assert(hdr_probe.kp.addr == new_drm && vsif_probe.kp.addr == new_vsif);	/* not the older chips' ones */
	OWN();

	/* HDR10 and HLG get their bits, SDR stays as Fire OS set it. */
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	vsif(EOTF_T_HDR10); FULL();	/* the driver turns dithering on again here */
	hdr(HDMI_HDR_SDR); OWN();
	mode_set(); OWN();	/* before the packet has ended */
	hdr_work(); OWN();
	hdr(HDMI_HDR_HLG); FULL();
	hdr(HDMI_NONE); OWN();
	hdr_packet = HDMI_HDR_SDR; leave(&hdr_probe, 0); OWN();	/* BT.2020 without PQ or HLG */
	assert(switched == 2 && !unknown);

	/* HDR10 to Dolby Vision and back. vsif() checks the format Dolby Vision starts with. */
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	vsif(EOTF_T_DOLBYVISION); OWN();
	hdr(HDMI_HDR_SMPTE_2084); OWN();	/* still Dolby Vision */
	vsif(EOTF_T_SDR); hdr(HDMI_HDR_SMPTE_2084); FULL();

	/* A mode change during HDR10, with the registers out of reach at first. Then to another format. */
	mode_set(); FULL();
	dev.ready = 0; power = false;
	enter(&hdr_probe, 0); leave(&hdr_probe, 0);	/* unplugged: nothing is touched */
	mode_set(); FULL();
	chosen.cd = COLORDEPTH_36B; mode_set(); OWN();
	hdr(HDMI_HDR_SMPTE_2084); OWN();
	chosen.cs = HDMI_COLORSPACE_YUV422; mode_set(); OWN();
	chosen.cs = HDMI_COLORSPACE_RGB; chosen.cd = COLORDEPTH_24B; mode_set(); OWN();
	chosen.cs = HDMI_COLORSPACE_YUV444; mode_set(); FULL();

	/* The switch, live. */
	set_enabled("0", NULL); OWN();
	hdr(HDMI_HDR_SMPTE_2084); OWN();
	set_enabled("1", NULL); FULL();

	/* A display without 4:2:2, and registers that are not as this driver writes them: left alone. */
	hdr(HDMI_HDR_SDR);
	dev.rxcap.native_Mode = 0x20; hdr(HDMI_HDR_SMPTE_2084); OWN();
	dev.rxcap.native_Mode = 0x30;
	core[VP_INPUT_MASK_IVCTX] = 0x15; hdr(HDMI_HDR_SMPTE_2084);
	assert(unknown == 1 && core[VP_INPUT_MASK_IVCTX] == 0x15 && !(vpu[0] & 3) && avi_cs == HDMI_COLORSPACE_YUV444);
	core[VP_INPUT_MASK_IVCTX] = 0x2a; hdr(HDMI_HDR_SMPTE_2084); FULL();

	/* Unloaded during HDR10, and loaded during HDR10. */
	hdr10_exit(); OWN();
	enabled = true;
	assert(!hdr10_init()); FULL();
	puts("PASS: HDR10 and HLG at 12 bits; Dolby Vision, SDR, mode changes and unknown settings keep Fire OS's format");
	return 0;
}
