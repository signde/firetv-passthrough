// SPDX-License-Identifier: GPL-2.0-or-later
/* The helper's code (helper.inc, without its includes) with a model of the HDMI driver: the registers and packets it
 * writes, its "ready" flag, and the functions the helper attaches to.
 *
 * usage: test [NAME...]     without a name: all */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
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
#define READ_ONCE(x) (x)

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

struct kretprobe_instance { char data[16]; };
struct kretprobe {
	struct { void *addr; } kp;
	int (*handler)(struct kretprobe_instance *ri, struct pt_regs *r);
	int (*entry_handler)(struct kretprobe_instance *ri, struct pt_regs *r);
	int maxactive;
	size_t data_size;
};
static struct kretprobe **attached;
static int attached_n;
static int register_kretprobes(struct kretprobe **p, int n)
{
	for (int i = 0; i < n; i++)
		assert(p[i]->kp.addr && p[i]->data_size <= sizeof(((struct kretprobe_instance *)0)->data));
	attached = p;
	attached_n = n;
	return 0;
}
static void unregister_kretprobes(struct kretprobe **p, int n) { attached = NULL; }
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
enum hdmi_tf_type { HDMI_NONE, HDMI_HDR_SMPTE_2084 = 0x11, HDMI_HDR_HLG, HDMI_HDR_SDR = 0x14,
	HDMI_DV_TYPE = 0x20, HDMI_DV_VSIF_STD, HDMI_DV_VSIF_LL };
enum eotf_type { EOTF_T_NULL, EOTF_T_DOLBYVISION, EOTF_T_HDR10, EOTF_T_SDR, EOTF_T_LL_MODE, EOTF_T_DV_AHEAD };
enum avi_component_conf { CONF_AVI_CS };
enum { HDMI_INFOFRAME_TYPE_VENDOR = 0x81, HDMI_INFOFRAME_TYPE_VENDOR2 = 0x181 };
#define HDMI_IEEE_OUI 0x000c03
#define DOVI_IEEEOUI 0x00d046
enum { T_BT709 = 1, T_SMPTE_ST_2084 = 0x10, T_HLG = 0x12 };
struct hdmi_format_para { int cd, cs; };
struct hdmitx_dev {
	struct hdmi_format_para *para;
	struct { u8 native_Mode; bool ifdb_present; } rxcap;
	int ready;
	u32 hdr_transfer_feature;
	char fmt_attr[16];
	struct { struct { struct { enum hdmi_colorspace colorspace; } avi; } avi; } infoframes;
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
#define avi_cs dev.infoframes.avi.avi.colorspace
static int hdr_packet;
/* Dolby Vision's packet: none, one with a signal, or what the driver leaves on afterwards (the signal bit off) */
static enum { NO_PACKET, DOLBY, LEFTOVER } packet;
static enum hdmi_colorspace dolby_cs;	/* what the driver put into the AVI infoframe for the signal */
static bool old_kind;	/* the packet of older displays: another code and length, no signal bit */
static bool stays;	/* the leftover packet cannot be taken away, as signde saw it with F1 TV */
static bool power;	/* registers can be reached */
static bool dither_on;	/* as the driver last set it */
static u32 other_vpu[2], other_map, other_mask;	/* bits that are neither the format's nor the helper's, changed by someone else */
static int writes, avi_calls;	/* by the helper */
static int taken_for_dolby;	/* how often the driver took an HDR signal for Dolby Vision and reset its format */

__attribute__((aligned(16))) static struct hdmitx_dev *m_dev(void) { return &dev; }
__attribute__((aligned(16))) static enum hdmi_tf_type m_hdr(void) { assert(power); return hdr_packet; }
__attribute__((aligned(16))) static enum hdmi_tf_type m_dv_st(void)
{
	assert(power);
	if (packet == NO_PACKET)
		return HDMI_NONE;
	return avi_cs == HDMI_COLORSPACE_YUV422 ? HDMI_DV_VSIF_LL : avi_cs == HDMI_COLORSPACE_RGB ? HDMI_DV_VSIF_STD : HDMI_NONE;
}
__attribute__((aligned(16))) static int m_packet(u16 type, u8 *p)
{
	assert(power);
	if (packet == NO_PACKET || type != (dev.rxcap.ifdb_present ? HDMI_INFOFRAME_TYPE_VENDOR : HDMI_INFOFRAME_TYPE_VENDOR2))
		return 0;
	memset(p, 0, 31);
	memcpy(p, old_kind ? (u8[]){ 0x81, 1, 0x18, 0, 0x03, 0x0c } : (u8[]){ 0x81, 1, 0x1b, 0, 0x46, 0xd0 }, 6);
	p[7] = old_kind ? 0 : 1 | (packet == DOLBY) << 1 | 1 << 5;
	return 31;
}
__attribute__((aligned(16))) static bool m_dv(void) { return m_dv_st() & HDMI_DV_TYPE; }
__attribute__((aligned(16))) static void m_avi(enum avi_component_conf c, u8 v) { assert(power); avi_cs = v; avi_calls++; }
__attribute__((aligned(16))) static u32 m_vr(u32 a) { assert(power); return vpu[a]; }
__attribute__((aligned(16))) static void m_vw(u32 a, u32 v) { assert(power); vpu[a] = v; writes++; }
__attribute__((aligned(16))) static u32 m_cr(u32 a) { assert(power); return core[a]; }
__attribute__((aligned(16))) static void m_cw(u32 a, u32 v) { assert(power && v < 256); core[a] = v; writes++; }
static u32 old_drm[0x600 / 4], new_drm[0x600 / 4], old_vsif[0x600 / 4], new_vsif[0x600 / 4], set_display[4];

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
		{ "hdmitx21_get_cur_dv_st", m_dv_st }, { "hdmi_avi_infoframe_config", m_avi }, { "hd21_read_reg", m_vr },
		{ "hdmitx_infoframe_rawget", m_packet },
		{ "hd21_write_reg", m_vw }, { "hdmitx21_rd_reg", m_cr }, { "hdmitx21_wr_reg", m_cw },
		{ "kallsyms_on_each_symbol", m_each }, { "hdmitx21_set_display", set_display } };
	for (size_t i = 0; i < ARRAY_SIZE(all); i++)
		if (!strcmp(name, all[i].name) && strcmp(name, missing))
			return (unsigned long)all[i].fn;
	return 0;
}

static void code_with_call(u32 *code, int at, void *fn)
{
	long d = ((long)fn - (long)(code + at)) / 4;

	assert(d >= -(1L << 25) && d < 1L << 25);
	code[at] = 0x94000000 | (d & 0x3ffffff);
}

/* one call of a function of the driver, from its entry to its return */
struct call { struct kretprobe *p; struct kretprobe_instance ri; };
static struct call enter(const void *fn, unsigned long arg)
{
	struct call c = { NULL, { { 0 } } };
	struct pt_regs r = { { arg } };

	for (int i = 0; attached && i < attached_n; i++)
		if (attached[i]->kp.addr == fn)
			c.p = attached[i];
	if (c.p && c.p->entry_handler && c.p->entry_handler(&c.ri, &r))
		c.p = NULL;
	return c;
}
static unsigned long leave(struct call *c, unsigned long ret)
{
	struct pt_regs r = { { ret } };

	if (c->p && attached)
		c->p->handler(&c->ri, &r);
	return r.regs[0];
}

/* the driver's own question; every function of the kernel that wants to know asks this one */
static bool driver_dv_en(void)
{
	struct call c = enter(m_dv_st, 0);

	return leave(&c, m_dv_st()) & HDMI_DV_TYPE;
}

/* the driver's functions, without entry and return */
static void dither_config(void)
{
	dither_on = chosen.cd == COLORDEPTH_24B && !driver_dv_en();
	vpu[1] = (vpu[1] & ~(1 << 4)) | dither_on << 4;
}

/* what it writes for a format in hdmitx_set_dispmode(), config_hdmi21_tx() and construct_avi_packet() */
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

static void mode_body(void)
{
	packet = NO_PACKET;
	other_vpu[0] = other_vpu[1] = other_map = other_mask = 0;
	format(chosen.cs, chosen.cd);
	dither_config();
}

/* hdmitx_set_drm_pkt(): ends Dolby Vision if it is on. For SDR it only notes it; a work item takes the packet away. */
static void hdr_body(int type)
{
	bool sdr = type == HDMI_HDR_SDR;

	if (driver_dv_en()) {
		taken_for_dolby += packet == LEFTOVER;
		avi_cs = chosen.cs;
		if (packet != LEFTOVER || !stays)
			packet = NO_PACKET;
	}
	dev.hdr_transfer_feature = sdr ? T_BT709 : type == HDMI_HDR_HLG ? T_HLG : T_SMPTE_ST_2084;
	if (!sdr)
		hdr_packet = type;
}

static void hdr_work(void)
{
	if (dev.hdr_transfer_feature == T_BT709)
		hdr_packet = HDMI_HDR_SDR;
}

/* hdmitx_set_vsif_pkt(): starts Dolby Vision, or leaves an empty packet of it. Without output it does nothing. */
static void vsif_body(enum eotf_type type)
{
	if (!dev.ready)
		return;
	if (hdr_packet == HDMI_HDR_SMPTE_2084 || hdr_packet == HDMI_HDR_HLG)
		dev.hdr_transfer_feature = T_BT709;
	if (type == EOTF_T_DOLBYVISION || type == EOTF_T_LL_MODE) {
		packet = DOLBY;
		hdr_packet = HDMI_NONE;
		avi_cs = dolby_cs = type == EOTF_T_LL_MODE ? HDMI_COLORSPACE_YUV422 : HDMI_COLORSPACE_RGB;
	} else {
		packet = old_kind ? NO_PACKET : LEFTOVER;
		avi_cs = chosen.cs;
	}
	dither_config();
}

/* Dolby Vision's data needs every bit of the 8-bit 4:4:4 format as the driver set it. */
static bool ready_for_dolby(void)
{
	return !(vpu[0] & 3) && (vpu[0] & vpu[1] & 1 << 10) && (core[VP_INPUT_MASK_IVCTX] & 0x3f) == 0x2a &&
	       (core[VP_OUTPUT_MAPPING_IVCTX] & 0xc0) == 0x40 && !(core[VP_OUTPUT_MAPPING_IVCTX + 1] & 1);
}

/* and with both */
static void hdr(int type)
{
	struct call c = enter(new_drm, 0);

	hdr_body(type);
	leave(&c, 0);
}

static void vsif(enum eotf_type type)
{
	struct call c = enter(new_vsif, type);

	assert(type != EOTF_T_DOLBYVISION || mode_changing || ready_for_dolby());
	vsif_body(type);
	leave(&c, 0);
}

static void mode_set(void)
{
	struct call c;

	dev.ready = 0;
	power = false;
	c = enter(set_display, 0);
	power = true;
	mode_body();
	leave(&c, 0);
	dev.ready = 1;
}

/* without a format it gives up before it writes anything */
static void mode_fails(void)
{
	struct call c;

	dev.ready = 0;
	c = enter(set_display, 0);
	leave(&c, -1);
	dev.ready = 1;
}

static void expect(int cs, int cd, bool ours, int line)
{
	u32 v[2];
	u8 c[3] = { core[VP_INPUT_MASK_IVCTX], core[VP_OUTPUT_MAPPING_IVCTX], core[VP_OUTPUT_MAPPING_IVCTX + 1] };
	int a = avi_cs, want = cs;

	memcpy(v, vpu, sizeof(v));
	format(cs, cd);
	if (packet == DOLBY)
		want = dolby_cs;
	if (!ours)
		vpu[1] |= dither_on << 4;
	else
		vpu[0] = (vpu[0] & ~(3 << 2)) | chroma << 2;
	for (int i = 0; i < 2; i++)
		vpu[i] ^= other_vpu[i];
	core[VP_INPUT_MASK_IVCTX] ^= other_mask;
	core[VP_OUTPUT_MAPPING_IVCTX] ^= other_map & 0xff;
	core[VP_OUTPUT_MAPPING_IVCTX + 1] ^= other_map >> 8;
	if (memcmp(v, vpu, sizeof(v)) || c[0] != core[VP_INPUT_MASK_IVCTX] || c[1] != core[VP_OUTPUT_MAPPING_IVCTX] ||
	    c[2] != core[VP_OUTPUT_MAPPING_IVCTX + 1] || a != want) {
		fprintf(stderr, "line %d: fmt %x/%x dither %x/%x mask %x map %x%02x avi %d/%d\n", line, v[0], vpu[0], v[1], vpu[1], c[0],
			c[2], c[1], a, want);
		exit(1);
	}
	avi_cs = a;
}
#define FULL() expect(HDMI_COLORSPACE_YUV422, COLORDEPTH_36B, true, __LINE__)
#define OWN() expect(chosen.cs, chosen.cd, false, __LINE__)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: not so: %s\n", __LINE__, #x); exit(1); } } while (0)

static void start(void)
{
	if (attached)
		hdr10_exit();
	chosen.cd = COLORDEPTH_24B;
	chosen.cs = HDMI_COLORSPACE_YUV444;
	dev.rxcap.native_Mode = 0x30;
	dev.hdr_transfer_feature = T_BT709;
	hdr_packet = HDMI_NONE;
	stays = old_kind = false;
	power = true;
	dev.ready = 1;
	mode_body();
	enabled = true;
	switched = unknown = 0;
	CHECK(!hdr10_init() && attached);
	OWN();
}

/* A driver without one of the functions, or with another layout, is refused. Loaded with the display off. */
static void test_loading(void)
{
	static const char *const needed[] = { "get_hdmitx21_device", "hdmitx21_get_cur_hdr_st", "hdmitx21_get_cur_dv_st",
		"hdmi_avi_infoframe_config", "hd21_read_reg", "hd21_write_reg", "hdmitx21_rd_reg", "hdmitx21_wr_reg",
		"kallsyms_on_each_symbol", "hdmitx21_set_display", "hdmitx_infoframe_rawget" };

	for (size_t i = 0; i < ARRAY_SIZE(needed); i++) {
		missing = needed[i];
		CHECK(hdr10_init() == -ENODEV && !attached);
	}
	missing = "";
	strcpy(dev.fmt_attr, "\x7f");
	CHECK(hdr10_init() == -ENODEV && !attached);
	strcpy(dev.fmt_attr, "444,8bit");
	chosen.cs = 0x11a0;
	CHECK(hdr10_init() == -ENODEV && !attached);
	chosen.cs = HDMI_COLORSPACE_YUV444;
	avi_cs = 0x7a11;
	CHECK(hdr10_init() == -ENODEV && !attached);
	avi_cs = 0;

	/* no format yet, no register can be reached; then the display comes on */
	dev.ready = 0;
	chosen.cd = chosen.cs = 0;
	CHECK(!hdr10_init() && attached);
	hdr10_exit();
	enabled = true;
	CHECK(!hdr10_init());
	chosen.cd = COLORDEPTH_24B;
	chosen.cs = HDMI_COLORSPACE_YUV444;
	hdr_packet = HDMI_HDR_SMPTE_2084;
	dev.hdr_transfer_feature = T_SMPTE_ST_2084;
	mode_set(); FULL();
	hdr(HDMI_HDR_SDR); OWN();
	hdr_work(); OWN();

	start();
	CHECK(hdr_probe.kp.addr == new_drm && vsif_probe.kp.addr == new_vsif);	/* not the older chips' ones */

	/* unloaded during HDR10, and loaded during HDR10 */
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	hdr10_exit(); OWN();
	enabled = true;
	CHECK(!hdr10_init()); FULL();
}

/* HDR10 and HLG get their bits, everything else stays as Fire OS set it. */
static void test_formats(void)
{
	start();
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	hdr(HDMI_HDR_SDR); OWN();
	mode_set(); OWN();	/* before the packet has ended */
	hdr_work(); OWN();
	hdr(HDMI_HDR_HLG); FULL();
	hdr(HDMI_NONE); OWN();
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	hdr(HDMI_HDR_HLG); FULL();
	vsif(EOTF_T_SDR); OWN();	/* the driver ends HDR here */
	CHECK(switched == 3 && !unknown);

	/* a mode change during HDR10, with the registers out of reach at first, then to other formats */
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	mode_set(); FULL();
	dev.ready = 0; power = false;
	struct call c = enter(new_drm, 0); leave(&c, 0);	/* unplugged: nothing is touched */
	mode_set(); FULL();
	chosen.cd = COLORDEPTH_36B; mode_set(); OWN();
	hdr(HDMI_HDR_SMPTE_2084); OWN();
	chosen.cs = HDMI_COLORSPACE_YUV422; mode_set(); OWN();
	chosen.cs = HDMI_COLORSPACE_RGB; chosen.cd = COLORDEPTH_24B; mode_set(); OWN();
	chosen.cs = HDMI_COLORSPACE_YUV444; mode_set(); FULL();

	/* the switch, live */
	set_enabled("0", NULL); OWN();
	hdr(HDMI_HDR_SMPTE_2084); OWN();
	set_enabled("1", NULL); FULL();

	/* a display without 4:2:2 */
	hdr(HDMI_HDR_SDR);
	dev.rxcap.native_Mode = 0x20; hdr(HDMI_HDR_SMPTE_2084); OWN();
}

/* Dolby Vision to HLG or HDR10 and back. The packet Dolby Vision leaves behind must not be taken for a signal: not by
 * the helper, and not by the driver, which would reset the format with every update of the HDR data. */
static void test_after_dolby(void)
{
	for (int k = 0; k < 400; k++) {
		int type = k & 1 ? HDMI_HDR_HLG : HDMI_HDR_SMPTE_2084;

		if (!(k % 100)) {
			start();
			stays = k >= 200;
			taken_for_dolby = 0;
		}
		vsif(k & 2 ? EOTF_T_LL_MODE : EOTF_T_DOLBYVISION); OWN();
		CHECK(driver_dv_en());	/* a real signal is still seen */
		vsif(EOTF_T_SDR); OWN();
		for (int i = 0; i < 50; i++) {
			hdr(type); FULL();
			CHECK(!driver_dv_en() && !taken_for_dolby);
		}
	}
	vsif(EOTF_T_DOLBYVISION); OWN();
	hdr(HDMI_HDR_SMPTE_2084); FULL();	/* the driver ends Dolby Vision itself */
}

/* A mode change that fails leaves the registers as they were, so the helper still has to give them back. */
static void test_failed_mode(void)
{
	start();
	hdr(HDMI_HDR_HLG); FULL();
	mode_fails(); FULL();
	set_enabled("0", NULL); OWN();
	set_enabled("1", NULL); FULL();
	mode_fails();
	hdr(HDMI_HDR_HLG); FULL();
	hdr(HDMI_HDR_SDR); OWN();
	mode_fails(); OWN();
	hdr(HDMI_HDR_HLG); FULL();
	mode_fails();
	vsif(EOTF_T_DOLBYVISION); OWN();
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	mode_fails();
	hdr10_exit(); OWN();
}

/* What arrives during a mode change is handled when that has failed. Dolby Vision may even have started then: its colour
 * format in the AVI infoframe can be the same as the helper's, and it must not be taken for a packet left behind. */
static void test_failed_mode_events(void)
{
	for (int k = 0; k < 8; k++) {
		bool running = k & 1;	/* the driver lets Dolby Vision through: it has not said that the output is off */
		enum eotf_type dolby = k & 2 ? EOTF_T_LL_MODE : EOTF_T_DOLBYVISION;
		struct call c, d;
#define CHANGE() do { hdr(HDMI_HDR_HLG); FULL(); dev.ready = running; c = enter(set_display, 0); } while (0)
#define FAILS() do { leave(&c, -1); dev.ready = 1; } while (0)

		start();
		old_kind = k & 4;
		dev.rxcap.ifdb_present = k & 1;

		CHANGE(); set_enabled("0", NULL); FULL(); FAILS(); OWN();
		CHECK(!active);
		set_enabled("1", NULL); FULL();
		CHANGE(); set_enabled("0", NULL); set_enabled("1", NULL); FAILS(); FULL();
		CHANGE(); hdr(HDMI_HDR_SDR); FAILS(); OWN();
		CHANGE(); hdr(HDMI_HDR_SMPTE_2084); FAILS(); FULL();

		CHANGE(); vsif(dolby); FAILS();
		if (running) {
			OWN();
			CHECK(!active && driver_dv_en() && avi_cs == dolby_cs);
			hdr(HDMI_HDR_SMPTE_2084); FULL();	/* the driver ends it */
			CHECK(packet == NO_PACKET);
		} else {
			FULL();	/* the driver has ignored it */
		}

		/* Dolby Vision has come and gone again */
		CHANGE(); vsif(dolby); CHECK(driver_dv_en() == running);
		vsif(EOTF_T_SDR); hdr(HDMI_HDR_HLG); FAILS(); FULL();
		CHECK(!driver_dv_en());
		CHANGE(); vsif(dolby); hdr(HDMI_HDR_HLG); FAILS(); FULL();
		CHECK(!driver_dv_en());

		/* it starts before the failure and has set its format after it, and the other way round */
		CHANGE(); d = enter(new_vsif, dolby); FAILS();
		CHECK(ready_for_dolby());
		vsif_body(dolby); leave(&d, 0); OWN();
		CHECK(driver_dv_en() && avi_cs == dolby_cs);
		hdr(HDMI_HDR_HLG); FULL();
		CHANGE(); d = enter(new_vsif, dolby); vsif_body(dolby); FAILS();
		CHECK(ready_for_dolby() && driver_dv_en() == running);
		leave(&d, 0);
		if (running) OWN(); else FULL();

		if (running) {	/* unloaded in between */
			CHANGE(); hdr10_exit(); OWN();
			FAILS(); OWN();
		}
		dev.rxcap.ifdb_present = false;
	}
}

/* Other calls that arrive while the driver starts Dolby Vision or changes the mode */
static void test_overlap(void)
{
	struct call c, d;

	/* HDR data between the entry of the function that starts Dolby Vision and what it writes */
	start();
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	c = enter(new_vsif, EOTF_T_DOLBYVISION);
	hdr(HDMI_HDR_SMPTE_2084);
	CHECK(ready_for_dolby());
	vsif_body(EOTF_T_DOLBYVISION);
	leave(&c, 0); OWN();
	CHECK(avi_cs == HDMI_COLORSPACE_RGB && driver_dv_en());

	/* after it has written: the driver ends Dolby Vision again */
	vsif(EOTF_T_SDR);
	c = enter(new_vsif, EOTF_T_DOLBYVISION);
	vsif_body(EOTF_T_DOLBYVISION);
	hdr(HDMI_HDR_HLG); OWN();
	leave(&c, 0); FULL();

	/* two at once, and the switch in between */
	c = enter(new_vsif, EOTF_T_LL_MODE);
	d = enter(new_vsif, EOTF_T_LL_MODE);
	vsif_body(EOTF_T_LL_MODE);
	leave(&c, 0);
	set_enabled("0", NULL);
	set_enabled("1", NULL);
	CHECK(ready_for_dolby());
	vsif_body(EOTF_T_LL_MODE);
	leave(&d, 0); OWN();
	CHECK(avi_cs == HDMI_COLORSPACE_YUV422 && driver_dv_en());

	/* a mode change: nothing is touched until it has ended, whatever arrives */
	hdr(HDMI_HDR_HLG); FULL();
	c = enter(set_display, 0);
	power = false;
	d = enter(new_drm, 0); leave(&d, 0);
	set_enabled("0", NULL);
	set_enabled("1", NULL);
	d = enter(new_vsif, EOTF_T_DOLBYVISION); leave(&d, 0);
	power = true;
	mode_body();
	leave(&c, 0); FULL();
}

/* The same HDR data again and again, about 100 times a second in F1 TV: nothing to write. */
static void test_repeats(void)
{
	start();
	hdr(HDMI_HDR_HLG); FULL();
	writes = avi_calls = 0;
	for (int i = 0; i < 10000; i++)
		hdr(HDMI_HDR_HLG);
	FULL();
	CHECK(!writes && !avi_calls);

	/* what the driver resets is corrected, and only that */
	vpu[1] |= 1 << 4;
	hdr(HDMI_HDR_HLG); FULL();
	CHECK(writes == 1 && !avi_calls);
	avi_cs = HDMI_COLORSPACE_YUV444;
	hdr(HDMI_HDR_HLG); FULL();
	CHECK(writes == 1 && avi_calls == 1);
	hdr(HDMI_HDR_SDR); OWN();
	writes = avi_calls = 0;
	for (int i = 0; i < 100; i++)
		hdr(HDMI_HDR_SDR);
	CHECK(!writes && !avi_calls);
}

/* Registers that are not as the driver or the helper writes them are left alone, before and while it is active. */
static void test_unknown(void)
{
	start();
	core[VP_INPUT_MASK_IVCTX] = 0x15;
	hdr(HDMI_HDR_SMPTE_2084);
	CHECK(unknown == 1 && core[VP_INPUT_MASK_IVCTX] == 0x15 && !(vpu[0] & 3) && avi_cs == HDMI_COLORSPACE_YUV444);
	core[VP_INPUT_MASK_IVCTX] = 0x2a;
	hdr(HDMI_HDR_SMPTE_2084); FULL();

	core[VP_INPUT_MASK_IVCTX] = 0x15;	/* now while it is active */
	hdr(HDMI_HDR_SMPTE_2084);
	CHECK(unknown == 2 && core[VP_INPUT_MASK_IVCTX] == 0x15);
	core[VP_INPUT_MASK_IVCTX] = 0x2a; OWN();	/* everything else is the driver's again */
	hdr(HDMI_HDR_SMPTE_2084); FULL();
	core[VP_OUTPUT_MAPPING_IVCTX] = 0xb7;
	hdr(HDMI_HDR_SMPTE_2084);
	CHECK(unknown == 3 && core[VP_OUTPUT_MAPPING_IVCTX] == 0xb7);
	core[VP_OUTPUT_MAPPING_IVCTX] = 0x40;
	core[VP_OUTPUT_MAPPING_IVCTX + 1] = 4; OWN();
	hdr(HDMI_HDR_SMPTE_2084); FULL();

	/* The driver has set another format without the helper seeing it: nothing of the old one comes back. */
	for (int cs = HDMI_COLORSPACE_RGB; cs <= HDMI_COLORSPACE_YUV444; cs++) {
		start();
		hdr(HDMI_HDR_SMPTE_2084); FULL();
		chosen.cs = cs;
		chosen.cd = COLORDEPTH_36B;
		mode_body(); OWN();
		writes = avi_calls = 0;
		if (cs)
			set_enabled("0", NULL);
		else
			hdr(HDMI_HDR_SMPTE_2084);
		OWN();
		CHECK(!writes && !avi_calls);
	}
}

/* Someone else changes other bits of the same registers. They stay as they are; the helper goes on and gives back its own. */
static void other_bits(u32 fmt, u32 dith, u32 map, u32 mask)
{
	vpu[0] ^= fmt; other_vpu[0] ^= fmt;
	vpu[1] ^= dith; other_vpu[1] ^= dith;
	core[VP_OUTPUT_MAPPING_IVCTX] ^= map & 0xff; core[VP_OUTPUT_MAPPING_IVCTX + 1] ^= map >> 8; other_map ^= map;
	core[VP_INPUT_MASK_IVCTX] ^= mask; other_mask ^= mask;
}

static void test_other_bits(void)
{
	for (int bit = 0; bit < 32; bit++) {
		u32 b = 1U << bit;

		for (int k = 0; k < 4; k++) {
			u32 fmt = k == 0 ? b & ~0x40fU : 0, dith = k == 1 ? b & ~0x410U : 0;
			u32 map = k == 2 ? b & 0xfe3f : 0, mask = k == 3 ? b & 0xc0 : 0;

			if (!(fmt | dith | map | mask))
				continue;
			start();
			hdr(HDMI_HDR_HLG); FULL();
			other_bits(fmt, dith, map, mask); FULL();
			hdr(HDMI_HDR_HLG); FULL();
			vpu[0] = (vpu[0] & ~0x40fU) | 0x408;	/* and the driver resets the helper's */
			hdr(HDMI_HDR_HLG); FULL();
			CHECK(active && !unknown);
			set_enabled("0", NULL); OWN();
			CHECK(!active);

			/* the change comes just before it is switched off, and is taken back while it is off */
			start();
			hdr(HDMI_HDR_HLG); FULL();
			other_bits(fmt, dith, map, mask);
			set_enabled("0", NULL); OWN();
			other_bits(fmt, dith, map, mask); OWN();
			set_enabled("1", NULL); FULL();
			other_bits(fmt, dith, map, mask);
			vsif(EOTF_T_DOLBYVISION); OWN();
			CHECK(!unknown);
		}
	}
	/* the helper's own bits: not its value and not the driver's, so somebody else has taken over the format */
	start();
	hdr(HDMI_HDR_HLG); FULL();
	vpu[0] = (vpu[0] & ~3U) | 2;
	writes = avi_calls = 0;
	hdr(HDMI_HDR_HLG);
	CHECK(unknown == 1 && !active && !writes && !avi_calls);
}

/* Everything in any order: after each step the format is the right one. */
static void test_random(void)
{
	unsigned int seed = 14;
	struct call open[2] = { { 0 } };
	int which = 0;	/* a call in progress: 1 Dolby Vision, before it writes, 2 after, 3 a mode change, 4 one that will fail */
	bool came = false;	/* Dolby Vision started during a mode change, while the helper was active */

	start();
	for (int i = 0; i < 300000; i++) {
		int op = rand_r(&seed) % 15;

		if (which && op > 8) {
			if (which == 1) {
				CHECK(ready_for_dolby());
				vsif_body(EOTF_T_DOLBYVISION);
			}
			if (which == 3)
				mode_body();
			leave(&open[0], which == 4 ? -1 : 0);
			dev.ready = 1;
			which = 0;
		} else if (op < 3) {
			hdr((int[]){ HDMI_HDR_SMPTE_2084, HDMI_HDR_HLG, HDMI_HDR_SDR }[op]);
		} else if (op == 3) {
			hdr_work();
		} else if (op == 4) {
			set_enabled(i & 1 ? "0" : "1", NULL);
		} else if (op == 5) {
			stays = i & 1;
		} else if (op == 6) {
			u32 b = 1U << rand_r(&seed) % 32;

			other_bits(b & 0x3f0ffbf0, rand_r(&seed) & 0x3ffbec, rand_r(&seed) & 0x3f, rand_r(&seed) & 0xc0);
		} else if (which == 1 || which == 2) {
			continue;
		} else if (op < 9) {
			vsif((enum eotf_type[]){ EOTF_T_DOLBYVISION, EOTF_T_LL_MODE, EOTF_T_SDR }[rand_r(&seed) % 3]);
		} else if (op == 9) {
			mode_set();
		} else if (op == 10) {
			mode_fails();
		} else {
			which = op - 10;
			if (which > 2)
				dev.ready = rand_r(&seed) & 1;
			open[0] = enter(which > 2 ? set_display : new_vsif, EOTF_T_DOLBYVISION);
			if (which == 2)
				vsif_body(EOTF_T_DOLBYVISION);
		}
		if (which == 1)
			continue;
		CHECK(driver_dv_en() == (packet == DOLBY));
		came |= which > 2 && active && packet == DOLBY;
		if (which)
			continue;
		/* If HDR data ended that again, the driver leaves dithering off. The helper gives back what it was before: on, as the
		 * driver has it without Dolby Vision. */
		if (came && !active && packet != DOLBY)
			dither_on = vpu[1] >> 4 & 1;
		came &= active;
		if (enabled && packet != DOLBY && dev.hdr_transfer_feature != T_BT709 &&
		    (hdr_packet == HDMI_HDR_SMPTE_2084 || hdr_packet == HDMI_HDR_HLG))
			FULL();
		else
			OWN();
	}
	CHECK(!unknown && switched > 1000);
}

int main(int argc, char **argv)
{
	static const struct { const char *name; void (*run)(void); } tests[] = {
		{ "loading", test_loading }, { "formats", test_formats }, { "after-dolby", test_after_dolby },
		{ "failed-mode", test_failed_mode }, { "failed-mode-events", test_failed_mode_events }, { "overlap", test_overlap },
		{ "repeats", test_repeats }, { "unknown", test_unknown }, { "other-bits", test_other_bits }, { "random", test_random } };

	param_target = &enabled;
	dev.para = &chosen;
	code_with_call(old_drm, 40, m_vr);
	code_with_call(new_drm, 300, m_avi);
	code_with_call(old_vsif, 9, m_cw);
	code_with_call(new_vsif, 77, m_avi);
	for (size_t i = 0; i < ARRAY_SIZE(tests); i++) {
		bool chosen_test = argc < 2;

		for (int k = 1; k < argc; k++)
			chosen_test |= !strcmp(argv[k], tests[i].name);
		if (chosen_test)
			tests[i].run();
	}
	puts("PASS: HDR10 and HLG at 12 bits; Dolby Vision, SDR, mode changes and unknown settings keep Fire OS's format");
	return 0;
}
