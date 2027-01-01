// SPDX-License-Identifier: GPL-2.0-or-later
/* The DVD color helper's code (helper.inc, without its includes) with a model of the video driver: its registers, its
 * contrast setting, and the call it makes for every refresh of the display.
 *
 * usage: test [NAME...]     without a name: all */
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
#define __init
#define __exit
#define module_param(name, type, mode)
#define MODULE_PARM_DESC(name, text)
#define MODULE_LICENSE(text)
#define module_init(fn)
#define module_exit(fn)
#define pr_warn(...) ((void)0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BUILD_BUG_ON(condition) ((void)0)		/* the kernel build checks the driver's structures */
#define extern static					/* the register functions are the model's */

struct pt_regs { u64 regs[31], sp; };
struct kprobe {
	const char *symbol_name;
	unsigned int offset;
	int (*pre_handler)(struct kprobe *kp, struct pt_regs *r);
};
static struct kprobe *attached;
static int attach_error;
static int register_kprobe(struct kprobe *p)
{
	assert(!attached && !strcmp(p->symbol_name, "amvecm_on_vs") && !p->offset);
	if (!attach_error)
		attached = p;
	return attach_error;
}
static void unregister_kprobe(struct kprobe *p) { assert(p == attached); attached = NULL; }

#define VIDTYPE_COMPRESS 0x100000
#define VIDTYPE_RGB_444 0x20000000
enum vframe_source_type_e { VFRAME_SOURCE_TYPE_OTHERS, VFRAME_SOURCE_TYPE_TUNER, VFRAME_SOURCE_TYPE_HDMI = 4 };
struct vframe_s { u32 type, width, height, compWidth, compHeight, signal_type; enum vframe_source_type_e source_type; };
struct vinfo_s { u32 height; };

/* The registers, with what is queued. Only the matrix may be written, and only the matrix and the HDR block read. */
static u32 vpu[0x4000];
static int writes, reads;
static u32 VSYNC_RD_MPEG_REG(u32 adr)
{
	assert(adr == 0x3800 || (adr >= 0x3290 && adr <= 0x329d));
	reads++;
	return vpu[adr];
}
static int VSYNC_WR_MPEG_REG(u32 adr, u32 val)
{
	assert(adr >= 0x3290 && adr <= 0x329d);
	writes++;
	vpu[adr] = val;
	return 0;
}
static struct vinfo_s output;
static bool no_output, dolby_vision;
static struct vinfo_s *get_current_vinfo(void) { return no_output ? NULL : &output; }
static bool is_amdv_on(void) { return dolby_vision; }

/* The function's code, only where the helper looks. Written out here on its own, from the disassembled kernel. */
static u32 driver[0x100 / 4];
static bool driver_missing;
static void reset_driver(void)
{
	memset(driver, 0, sizeof(driver));
	driver[0x44 / 4] = 0x2a0203f6;	/* mov  w22, w2: the flags */
	driver[0x48 / 4] = 0xaa0103f9;	/* mov  x25, x1: the new picture */
	driver[0x4c / 4] = 0xaa0003f3;	/* mov  x19, x0: the picture shown */
	driver[0x50 / 4] = 0xf81f83a8;	/* stur x8, [x29, #-8] */
	driver[0x60 / 4] = 0x34000fe8;	/* cbz  w8, +0x1fc */
	driver[0x64 / 4] = 0xb9406bba;	/* ldr  w26, [x29, #104]: the layer, from the stack */
	driver[0x68 / 4] = 0x3400023a;	/* cbz  w26, +0x44 */
	driver[0x6c / 4] = 0xf9000bf8;	/* str  x24, [sp, #16] */
	driver[0x80 / 4] = 0x121f02d5;	/* and  w21, w22, #2: only a check */
	driver[0x84 / 4] = 0xb94073b4;	/* ldr  w20, [x29, #112]: the output, from the stack */
	driver[0x88 / 4] = 0x340004b5;	/* cbz  w21, +0x94 */
	driver[0x8c / 4] = 0xaa1903e0;	/* mov  x0, x25 */
	driver_missing = false;
}
static unsigned long kallsyms_lookup_name(const char *name)
{
	assert(!strcmp(name, "amvecm_on_vs"));
	return driver_missing ? 0 : (unsigned long)driver;
}
static long probe_kernel_read(void *to, const void *from, size_t n)
{
	assert((const char *)from >= (const char *)driver && (const char *)from + n <= (const char *)driver + sizeof(driver));
	memcpy(to, from, n);
	return 0;
}
static const struct vframe_s *on_screen;
static void refresh_display(const struct vframe_s *shown, const struct vframe_s *new_picture);
static void msleep(unsigned int ms) { for (; ms >= 16; ms -= 16) refresh_display(on_screen, NULL); }

#include "helper.inc"
#undef extern

static void call(const struct vframe_s *shown, const struct vframe_s *new_picture, u32 flags, u32 layer, u32 vpp)
{
	/* The upper halves of what the driver passes as 32 bits are not defined. */
	u64 stack[4] = { 1080, 0xdead00000000 | layer, 0xbeef00000000 | vpp, ~0ull };
	struct pt_regs r = { .sp = (u64)stack };

	r.regs[0] = (u64)shown;
	r.regs[1] = (u64)new_picture;
	r.regs[2] = 0xffff00000000 | flags;
	if (attached)
		assert(attached->pre_handler(attached, &r) == 0);
}
static void refresh_display(const struct vframe_s *shown, const struct vframe_s *new_picture)
{
	on_screen = new_picture ? new_picture : shown;
	call(shown, new_picture, 0, 0, 0);
}
static void show(const struct vframe_s *vf) { refresh_display(vf, vf); }

/* vpp_contrast_adj_by_uv() */
static void set_contrast(u32 u, u32 v)
{
	const u32 m[] = { 0x04000000, 0, u << 16, 0, v };

	memcpy(vpu + 0x3290, m, sizeof(m));
	vpu[0x3298] &= ~0xe0u;
	vpu[0x3299] = 0x00400200;
	vpu[0x329a] = 0x200;
	vpu[0x329b] = 0x0fc00e00;
	vpu[0x329c] = 0xe00;
	vpu[0x329d] |= 1;
}
/* What the chip does with a picture's values: Y, Cb, Cr with 10 bits. */
static void through(const double in[3], double out[3])
{
	double pre[3], post[3];
	int i;

	if (!(vpu[0x329d] & 1)) {
		memcpy(out, in, 3 * sizeof(double));
		return;
	}
#define S13(v) ((double)((int)((v) << 19) >> 19) / 1024)
#define S12(v) ((double)((int)((v) << 20) >> 20))
	const double m[3][3] = {
		{ S13(vpu[0x3290] >> 16), S13(vpu[0x3290]), S13(vpu[0x3291] >> 16) },
		{ S13(vpu[0x3291]), S13(vpu[0x3292] >> 16), S13(vpu[0x3292]) },
		{ S13(vpu[0x3293] >> 16), S13(vpu[0x3293]), S13(vpu[0x3294]) } };

	pre[0] = S12(vpu[0x329b] >> 16); pre[1] = S12(vpu[0x329b]); pre[2] = S12(vpu[0x329c]);
	post[0] = S12(vpu[0x3299] >> 16); post[1] = S12(vpu[0x3299]); post[2] = S12(vpu[0x329a]);
	for (i = 0; i < 3; i++)
		out[i] = m[i][0] * (in[0] + pre[0]) + m[i][1] * (in[1] + pre[1]) + m[i][2] * (in[2] + pre[2]) + post[i];
}
static void encode(const double rgb[3], double kr, double kb, double out[3])
{
	double y = kr * rgb[0] + (1 - kr - kb) * rgb[1] + kb * rgb[2];

	out[0] = 64 + 876 * y;
	out[1] = 512 + 896 * (rgb[2] - y) / (2 * (1 - kb));
	out[2] = 512 + 896 * (rgb[0] - y) / (2 * (1 - kr));
}
/* The largest distance, over many colors, between what goes out and BT.709 with the contrast setting's scale on top */
static double distance(double u, double v)
{
	double worst = 0;
	int n, i;

	for (n = 0; n < 11 * 11 * 11; n++) {
		const double rgb[3] = { n % 11 / 10., n / 11 % 11 / 10., n / 121 / 10. };
		double sd[3], hd[3], got[3];

		encode(rgb, .299, .114, sd);
		encode(rgb, .2126, .0722, hd);
		hd[1] = 512 + u * (hd[1] - 512);
		hd[2] = 512 + v * (hd[2] - 512);
		through(sd, got);
		for (i = 0; i < 3; i++)
			worst = fmax(worst, fabs(got[i] - hd[i]));
	}
	return worst;
}
static bool converts(void) { return active && distance(1, 1) < 0.6; }

#define LABEL(primaries, transfer, matrix) (1u << 29 | 5u << 26 | 1u << 24 | (primaries) << 16 | (transfer) << 8 | (matrix))
#define FULL (1u << 25)
static const struct vframe_s dvd = { .width = 720, .height = 480, .signal_type = LABEL(6, 6, 6) };
static const struct vframe_s film = { .width = 1920, .height = 1080, .signal_type = LABEL(1, 1, 1) };

static void start(void)
{
	memset(vpu, 0, sizeof(vpu));
	reset_driver();
	output.height = 1080;
	no_output = dolby_vision = false;
	enabled = true;
	active = false;
	converted = kept_out = 0;
	memset(ours, 0, sizeof(ours));
	memset(before, 0, sizeof(before));
	on_screen = NULL;
	attach_error = 0;
	assert(!dvdcolor_init() && attached);
	writes = reads = 0;
}
static void stop(void) { if (attached) dvdcolor_exit(); assert(!attached); }

static void colors(void)
{
	start();
	assert(distance(1, 1) > 80);			/* what Fire OS does */
	show(&dvd);
	assert(converts());
	for (double y = 64; y <= 940; y += 4) {		/* grey stays grey */
		const double grey[3] = { y, 512, 512 };
		double got[3];

		through(grey, got);
		assert(got[0] == y && got[1] == 512 && got[2] == 512);
	}
	stop();
}

static void videos(void)
{
	static const struct { const char *name; struct vframe_s vf; bool sd; } list[] = {
		{ "NTSC DVD", { .width = 720, .height = 480, .signal_type = LABEL(6, 6, 6) }, true },
		{ "PAL DVD", { .width = 720, .height = 576, .signal_type = LABEL(5, 6, 5) }, true },
		{ "PAL DVD, BT.470 transfer", { .width = 720, .height = 576, .signal_type = LABEL(5, 5, 5) }, true },
		{ "FCC", { .width = 720, .height = 480, .signal_type = LABEL(4, 4, 4) }, true },
		{ "DVD without a label", { .width = 720, .height = 480 }, true },
		{ "DVD with a label that says unknown", { .width = 720, .height = 480, .signal_type = LABEL(2, 2, 2) }, true },
		{ "DVD with a label only for the range", { .width = 720, .height = 480, .signal_type = 1u << 29 | 5u << 26 }, true },
		{ "color values the label calls not set", { .width = 720, .height = 480, .signal_type = LABEL(1, 1, 1) & ~(1u << 24) }, true },
		{ "square pixels, no label", { .width = 1024, .height = 576 }, true },
		{ "compressed picture", { .type = VIDTYPE_COMPRESS, .width = 360, .height = 240, .compWidth = 720, .compHeight = 480 }, true },
		{ "compressed HD picture, shown smaller", { .type = VIDTYPE_COMPRESS, .width = 480, .height = 270, .compWidth = 1920, .compHeight = 1080 }, false },
		{ "compressed 720p picture, shown smaller", { .type = VIDTYPE_COMPRESS, .width = 640, .height = 267, .compWidth = 1280, .compHeight = 534 }, false },
		{ "HD with a BT.601 label", { .width = 1920, .height = 1080, .signal_type = LABEL(6, 6, 6) }, true },
		{ "SD with a BT.709 label", { .width = 720, .height = 480, .signal_type = LABEL(1, 1, 1) }, false },
		{ "HD film", { .width = 1920, .height = 1080, .signal_type = LABEL(1, 1, 1) }, false },
		{ "HD without a label", { .width = 1920, .height = 1080 }, false },
		{ "wide 720p without a label", { .width = 1280, .height = 534 }, false },
		{ "narrow 720p without a label", { .width = 960, .height = 720 }, false },
		{ "between SD and 720p without a label", { .width = 960, .height = 640 }, false },
		{ "HDR10", { .width = 3840, .height = 2160, .signal_type = LABEL(9, 16, 9) }, false },
		{ "HDR10 in SD size", { .width = 720, .height = 480, .signal_type = LABEL(9, 16, 9) }, false },
		{ "PQ with a BT.601 matrix", { .width = 720, .height = 480, .signal_type = LABEL(9, 16, 6) }, false },
		{ "HLG with an unknown matrix", { .width = 720, .height = 480, .signal_type = LABEL(9, 18, 2) }, false },
		{ "HDR10+ as the driver marks it", { .width = 720, .height = 480, .signal_type = LABEL(9, 0x30, 2) }, false },
		{ "BT.2020 SDR", { .width = 720, .height = 480, .signal_type = LABEL(9, 14, 9) }, false },
		{ "SMPTE 240M", { .width = 720, .height = 480, .signal_type = LABEL(7, 7, 7) }, false },
		{ "full range", { .width = 720, .height = 480, .signal_type = LABEL(6, 6, 6) | FULL }, false },
		{ "HDMI input", { .width = 720, .height = 480, .source_type = VFRAME_SOURCE_TYPE_HDMI }, false },
		{ "TV tuner", { .width = 720, .height = 480, .source_type = VFRAME_SOURCE_TYPE_TUNER }, false },
		{ "RGB picture", { .type = VIDTYPE_RGB_444, .width = 720, .height = 480 }, false },
		{ "no size yet", { .signal_type = LABEL(6, 6, 6) }, false },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(list); i++) {
		start();
		show(&list[i].vf);
		if (converts() != list[i].sd || (list[i].sd ? converted != 1 : writes || reads)) {
			printf("FAIL %s: %s\n", list[i].name, active ? "converted" : "left alone");
			exit(1);
		}
		stop();
	}
}

static void outputs(void)
{
	static const struct { u32 height; bool hd; } list[] = { { 480, false }, { 576, false }, { 720, true }, { 1080, true }, { 2160, true } };
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(list); i++) {
		start();
		output.height = list[i].height;
		show(&dvd);
		assert(converts() == list[i].hd);
		stop();
	}
	/* The output changes while a DVD plays: at 480p the display converts. */
	start();
	show(&dvd);
	assert(converts());
	output.height = 480;
	refresh_display(&dvd, NULL);
	assert(!active && !vpu[0x329d]);
	output.height = 1080;
	refresh_display(&dvd, NULL);
	assert(converts());
	no_output = true;
	refresh_display(&dvd, NULL);
	assert(!active && !vpu[0x329d]);
	stop();
}

static void other_pictures(void)
{
	u32 clean[0x4000];

	start();
	vpu[0x3298] = 0x23;				/* a scale left behind, and bits that are not the matrix's own */
	vpu[0x329d] = 0x10;
	memcpy(clean, vpu, sizeof(clean));
	show(&dvd);
	assert(converts() && vpu[0x3298] == 3 && vpu[0x329d] == 0x11);
	show(&film);					/* the next video */
	assert(!active && !memcmp(vpu, clean, sizeof(clean)));
	show(&dvd);
	assert(converts());
	refresh_display(NULL, NULL);			/* the end */
	assert(!active && !memcmp(vpu, clean, sizeof(clean)));
	show(&dvd);
	dolby_vision = true;				/* Dolby Vision starts */
	refresh_display(&dvd, NULL);
	assert(!active && !memcmp(vpu, clean, sizeof(clean)));
	stop();
}

static void hdr_output(void)
{
	u32 set[0x4000];
	int i, n;

	/* Fire OS set to "Always HDR": the HDR block converts SDR, and what comes after it is no BT.709 picture. */
	start();
	vpu[0x3800] = 1 << 13;
	show(&dvd);
	show(&dvd);
	assert(!active && !writes);
	vpu[0x3800] = 0;				/* back to SDR, or the block was still on from the film before */
	refresh_display(&dvd, NULL);
	assert(converts());
	vpu[0x3800] = 1 << 13;
	show(&dvd);
	assert(!active && !vpu[0x329d]);
	stop();

	/* The same while the video is paused, both ways: no new picture comes, only refreshes. */
	start();
	set_contrast(800, 800);
	memcpy(set, vpu, sizeof(set));
	show(&dvd);
	assert(active);
	for (i = 0; i < 3; i++) {
		vpu[0x3800] = 1 << 13;
		refresh_display(&dvd, NULL);
		vpu[0x3800] = 0;
		assert(!active && !memcmp(vpu, set, sizeof(set)));
		vpu[0x3800] = 1 << 13;
		writes = 0;
		for (n = 0; n < 120; n++)
			refresh_display(&dvd, NULL);
		assert(!active && !writes);
		vpu[0x3800] = 0;
		refresh_display(&dvd, NULL);
		assert(active && distance(800 / 1024., 800 / 1024.) < 0.8);
	}
	stop();
}

static void other_calls(void)
{
	start();
	call(&dvd, &dvd, 2, 0, 0);			/* the driver only checks what would change */
	call(&dvd, &dvd, 0, 1, 0);			/* the second video layer */
	call(&dvd, &dvd, 0, 0, 1);			/* another output */
	assert(!active && !writes && !reads);
	show(&dvd);
	assert(converts());
	writes = 0;
	call(&film, &film, 2, 0, 0);
	call(&film, &film, 0, 1, 0);
	call(NULL, NULL, 0, 2, 0);
	call(NULL, NULL, 0, 0, 2);
	assert(converts() && !writes);
	stop();
}

static void at_rest(void)
{
	int i;

	start();
	show(&dvd);
	assert(writes == 11);
	writes = reads = 0;
	for (i = 0; i < 1000; i++)			/* the same picture again: only a look at the HDR block */
		refresh_display(&dvd, NULL);
	assert(!writes && reads == 1000);
	reads = 0;
	for (i = 0; i < 1000; i++)
		show(&dvd);
	assert(!writes && reads == 1000 * 12 && converted == 1);
	show(&film);
	writes = reads = 0;
	for (i = 0; i < 1000; i++)			/* other video costs nothing */
		show(&film);
	assert(!writes && !reads);
	stop();
}

static void contrast(void)
{
	u32 set[0x4000];

	start();
	set_contrast(800, 800);				/* before the video */
	memcpy(set, vpu, sizeof(set));
	show(&dvd);
	assert(active && distance(800 / 1024., 800 / 1024.) < 0.8);
	show(&film);
	assert(!active && !memcmp(vpu, set, sizeof(set)));
	show(&dvd);
	set_contrast(1200, 1376);			/* and during it */
	memcpy(set, vpu, sizeof(set));
	refresh_display(&dvd, NULL);
	show(&dvd);
	assert(active && distance(1200 / 1024., 1376 / 1024.) < 0.9);
	refresh_display(NULL, NULL);
	assert(!memcmp(vpu, set, sizeof(set)));
	set_contrast(1535, 2047);			/* the largest */
	show(&dvd);
	assert(active && distance(1535 / 1024., 2047 / 1024.) < 1.2);
	set_contrast(1024, 1024);			/* changed in the very refresh that ends the video: the driver's stays */
	memcpy(set, vpu, sizeof(set));
	show(&film);
	assert(!active && !memcmp(vpu, set, sizeof(set)));
	stop();
}

static void unknown_matrix(void)
{
	static const struct { u32 reg, value; } list[] = {
		{ 0x3290, 0x04001f8a }, { 0x3290, 0x03ff0000 }, { 0x3291, 0x1f2c0000 }, { 0x3291, 1 }, { 0x3292, 0x04000001 }, { 0x3293, 1 },
		{ 0x3294, 0x1c00 }, { 0x3292, 0x1c000000 },
		/* scales the contrast setting can't have: just above, where the result no longer fits, and the largest */
		{ 0x3292, 1536 << 16 }, { 0x3294, 2048 }, { 0x3292, 4023 << 16 }, { 0x3294, 3995 },
		{ 0x3292, 4095 << 16 }, { 0x3294, 4095 },
		{ 0x3298, 0x20 }, { 0x3299, 0x00000200 }, { 0x329a, 0 }, { 0x329b, 0x00000e00 }, { 0x329c, 0 } };
	u32 set[0x4000];
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(list); i++) {
		start();
		set_contrast(1024, 1024);
		vpu[list[i].reg] = list[i].value;
		memcpy(set, vpu, sizeof(set));
		show(&dvd);
		show(&dvd);
		show(&film);
		assert(!active && !writes && kept_out == 2 && !memcmp(vpu, set, sizeof(set)));
		stop();
		start();				/* the same, while a DVD plays */
		show(&dvd);
		set_contrast(1024, 1024);
		vpu[list[i].reg] = list[i].value;
		memcpy(set, vpu, sizeof(set));
		show(&dvd);
		show(&film);
		assert(!active && kept_out == 1 && !memcmp(vpu, set, sizeof(set)));
		stop();
	}
}

static void sleep_and_switch(void)
{
	start();
	show(&dvd);
	memset(vpu + 0x3290, 0, 14 * sizeof(u32));	/* the chip was off in between */
	show(&dvd);
	assert(converts() && converted == 2);
	enabled = false;				/* the switch, with the video paused */
	refresh_display(&dvd, NULL);
	assert(!active && !vpu[0x329d]);
	refresh_display(&dvd, NULL);
	enabled = true;
	refresh_display(&dvd, NULL);
	assert(converts());
	dvdcolor_exit();				/* unloading takes it out */
	assert(!active && !attached && !vpu[0x329d]);
}

static void random_order(void)
{
	static const struct vframe_s unlabelled = { .width = 720, .height = 576 }, hdr = { .width = 720, .height = 480, .signal_type = LABEL(9, 16, 9) };
	const struct vframe_s *pictures[] = { &dvd, &film, &unlabelled, &hdr, NULL };
	const struct vframe_s *shown = NULL;
	u32 u = 0, v = 0, seed = 1;
	int i;
#define PICK(n) ((seed = seed * 1103515245 + 12345) >> 16) % (n)

	start();
	for (i = 0; i < 300000; i++) {
		bool sd, new_picture = PICK(3);

		if (new_picture)
			shown = pictures[PICK(5)];
		if (!(PICK(9)))
			enabled = PICK(3);
		if (!(PICK(9)))
			output.height = PICK(3) ? 1080 : 480;
		if (!(PICK(9)))
			dolby_vision = !(PICK(4));
		if (!(PICK(9)))
			vpu[0x3800] = PICK(4) ? 0 : 1 << 13;
		if (!(PICK(9))) {
			u = 512 + PICK(1024);
			v = 512 + PICK(1024);
			set_contrast(u, v);
			new_picture = shown;		/* seen with the next picture at the latest */
		}
		refresh_display(shown, new_picture ? shown : NULL);
		sd = (shown == &dvd || shown == &unlabelled) && enabled && output.height == 1080 && !dolby_vision && !vpu[0x3800];
		assert(active == sd);
		if (sd) {
			assert(distance(u ? u / 1024. : 1, v ? v / 1024. : 1) < 1.2);
		} else {
			assert(vpu[0x329d] == !!u && (!u || (vpu[0x3290] == 0x04000000 && vpu[0x3292] == u << 16 && vpu[0x3294] == v)));
		}
	}
	stop();
}

static void other_driver(void)
{
	unsigned int i;

	start();
	stop();
	for (i = 0; i < ARRAY_SIZE(driver); i++) {
		if (!driver[i])
			continue;
		driver[i] ^= 1;
		assert(dvdcolor_init() == -ENODEV && !attached);
		driver[i] ^= 1;
	}
	driver_missing = true;
	assert(dvdcolor_init() == -ENODEV && !attached);
	driver_missing = false;
	attach_error = -EINVAL;
	assert(dvdcolor_init() == -EINVAL && !attached);
}

int main(int argc, char **argv)
{
	static const struct { const char *name; void (*run)(void); } tests[] = {
		{ "colors", colors }, { "videos", videos }, { "outputs", outputs }, { "other_pictures", other_pictures },
		{ "hdr_output", hdr_output }, { "other_calls", other_calls }, { "at_rest", at_rest }, { "contrast", contrast },
		{ "unknown_matrix", unknown_matrix }, { "sleep_and_switch", sleep_and_switch }, { "random_order", random_order },
		{ "other_driver", other_driver },
	};
	unsigned int i;
	int a;

	for (i = 0; i < ARRAY_SIZE(tests); i++) {
		for (a = 1; a < argc && strcmp(argv[a], tests[i].name); a++)
			;
		if (argc > 1 && a == argc)
			continue;
		tests[i].run();
		printf("ok %s\n", tests[i].name);
	}
	return 0;
}
