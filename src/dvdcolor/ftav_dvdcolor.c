// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle: convert the color of DVDs and other SD video for an HD output.
 *
 * SD video stores its color with the BT.601 formula, HD video with BT.709. From 720 lines up Fire OS tells the display that
 * the signal is BT.709. Its video driver has the conversion, but applies it on older chips only. On this one the values
 * go out as they are, and the display shows reds and greens off.
 *
 * The chip has a color matrix in the video layer, before menus and subtitles are added. The helper puts the conversion in
 * there while the picture is BT.601 by its label, or has no label and SD size, and takes it out again for any other
 * picture. HDR, Dolby Vision, full range, other video inputs and outputs below 720 lines are left alone.
 *
 * The driver uses this matrix too, for the contrast setting, which scales the two color components. The helper keeps that
 * scale. If it finds anything else there, it stays out.
 *
 * amvecm_on_vs() runs for every refresh of the display, in the interrupt that also writes the picture's other registers.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/delay.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>

/* They read and write a register the way the driver does: with what is still queued for the next refresh. */
extern u32 VSYNC_RD_MPEG_REG(u32 adr);
extern int VSYNC_WR_MPEG_REG(u32 adr, u32 val);

#define CHECK_ONLY 0x2			/* CSC_FLAG_CHECK_OUTPUT: the driver only asks what would change */
#define HDR_CORE 0x3800			/* VD1_HDR2_CTRL */
#define HDR_CORE_ON (1 << 13)

/* The matrix of the video layer. 1.0 is 1024; numbers have 13 bits with a sign. */
enum { C00_01, C02_10, C11_12, C20_21, C22, CLIP, POST0_1, POST2, PRE0_1, PRE2, SWITCH, REGS };
static const u16 reg[REGS] = {
	0x3290, 0x3291, 0x3292, 0x3293, 0x3294,	/* VPP_VD1_MATRIX_COEF00_01 ... COEF22 */
	0x3298, 0x3299, 0x329a, 0x329b, 0x329c,	/* CLIP, OFFSET0_1, OFFSET2, PRE_OFFSET0_1, PRE_OFFSET2 */
	0x329d,					/* EN_CTRL */
};
#define SHIFT (0x7 << 5)		/* in CLIP: a smaller scale for the numbers */
#define PAIR(a, b) (((u32)(a) & 0x1fff) << 16 | ((u32)(b) & 0x1fff))
#define OFFSETS_OUT 0x00400200		/* 64, 512 */
#define OFFSETS_IN 0x0fc00e00		/* -64, -512 with 12 bits */

static bool enabled = true;
module_param(enabled, bool, 0600);
MODULE_PARM_DESC(enabled, "Convert BT.601 video for a BT.709 output");
static bool active;
module_param(active, bool, 0400);	/* the conversion is in */
static unsigned long converted, kept_out;
module_param(converted, ulong, 0400);	/* times it was put in */
module_param(kept_out, ulong, 0400);	/* refreshes without it because of an unknown matrix */

static u32 ours[REGS], before[REGS];

/* BT.601 by the label in the file. Without one: SD size, as players and displays decide it. */
static bool bt601(const struct vframe_s *vf)
{
	bool compressed = vf->type & VIDTYPE_COMPRESS;
	u32 width = compressed ? vf->compWidth : vf->width, height = compressed ? vf->compHeight : vf->height;
	u32 label = vf->signal_type, transfer = (label >> 8) & 0xff, matrix = label & 0xff;

	if (vf->source_type != VFRAME_SOURCE_TYPE_OTHERS || (vf->type & VIDTYPE_RGB_444) || !width || !height)
		return false;
	if (!(label & (1 << 29)))		/* no label of any kind */
		transfer = matrix = 2;
	else if (label & (1 << 25))		/* full range */
		return false;
	else if (!(label & (1 << 24)))		/* a label, but not for color */
		transfer = matrix = 2;
	if (transfer > 13)			/* BT.2020, PQ, HLG, and what the driver calls HDR10+ */
		return false;
	switch (matrix) {
	case 4: case 5: case 6:			/* FCC, PAL and NTSC: the same formula */
		return true;
	case 0: case 2: case 3:			/* unknown */
		return width < 1280 && height <= 576;
	}
	return false;
}

static bool hd_output(void)
{
	const struct vinfo_s *vinfo = get_current_vinfo();

	return vinfo && vinfo->height >= 720;
}

static void read_matrix(u32 *m)
{
	int i;

	for (i = 0; i < REGS; i++)
		m[i] = VSYNC_RD_MPEG_REG(reg[i]);
}

static void write_matrix(const u32 *m)
{
	int i;

	for (i = 0; i < REGS; i++)
		VSYNC_WR_MPEG_REG(reg[i], m[i]);
}

/* The largest scales vpp_vd_adj1_contrast() sets. The conversion on top of them stays within 13 bits. */
#define CONTRAST_U_MAX 1535
#define CONTRAST_V_MAX 2047

/* Only the contrast setting, as vpp_contrast_adj_by_uv() writes it: brightness 1.0, a scale for each color component. */
static bool only_contrast(const u32 *m)
{
	return m[C00_01] == PAIR(1024, 0) && !m[C02_10] && !(m[C11_12] & 0x1fff) && !m[C20_21] && !(m[CLIP] & SHIFT) &&
	       m[POST0_1] == OFFSETS_OUT && m[POST2] == 0x200 && m[PRE0_1] == OFFSETS_IN && m[PRE2] == 0xe00 &&
	       (m[C11_12] >> 16) <= CONTRAST_U_MAX && m[C22] <= CONTRAST_V_MAX;
}

static void put_in(void)
{
	u32 now[REGS], u = 1024, v = 1024;

	read_matrix(now);
	if (active && !memcmp(now, ours, sizeof(now)))
		return;
	if (now[SWITCH] & 1) {
		if (!only_contrast(now)) {
			active = false;
			kept_out++;
			return;
		}
		u = now[C11_12] >> 16;
		v = now[C22];
	}
	memcpy(before, now, sizeof(before));
	/* Y 1.0 -0.11555 -0.20794, U 0 1.01864 0.11462, V 0 0.07505 1.02533 */
	ours[C00_01] = PAIR(1024, -118);
	ours[C02_10] = PAIR(-213, 0);
	ours[C11_12] = PAIR((1043 * u + 512) >> 10, (117 * u + 512) >> 10);
	ours[C20_21] = PAIR(0, (77 * v + 512) >> 10);
	ours[C22] = (1050 * v + 512) >> 10;
	ours[CLIP] = now[CLIP] & ~SHIFT;
	ours[POST0_1] = OFFSETS_OUT;
	ours[POST2] = 0x200;
	ours[PRE0_1] = OFFSETS_IN;
	ours[PRE2] = 0xe00;
	ours[SWITCH] = now[SWITCH] | 1;
	write_matrix(ours);
	active = true;
	converted++;
}

static void take_out(void)
{
	u32 now[REGS];

	read_matrix(now);
	/* If the driver has written something of its own since, that stays. */
	if (!memcmp(now, ours, sizeof(now)))
		write_matrix(before);
	active = false;
}

static void refresh(const struct vframe_s *vf, bool new_picture)
{
	bool wanted = enabled && vf && bt601(vf) && hd_output() && !is_amdv_on();

	/* The HDR block comes first in the video layer. While it converts to an HDR output, this is no BT.709 picture.
	 * It can change while the video is paused, so look at every refresh. */
	if (wanted && (VSYNC_RD_MPEG_REG(HDR_CORE) & HDR_CORE_ON))
		wanted = false;
	/* A matrix that is in gets checked again with every new picture: the driver may have written to it. */
	if (wanted == active && !(active && new_picture))
		return;
	if (wanted)
		put_in();
	else
		take_out();
}

/* amvecm_on_vs(shown, new, flags, five sizes, height, layer, output): the last three are on the stack */
static int on_refresh(struct kprobe *kp, struct pt_regs *r)
{
	const struct vframe_s *new_picture = (void *)r->regs[1];
	const u64 *stack = (void *)r->sp;	/* height, layer, output */

	if ((r->regs[2] & CHECK_ONLY) || (u32)stack[1] || (u32)stack[2])
		return 0;
	refresh(new_picture ? new_picture : (void *)r->regs[0], new_picture);
	return 0;
}

static struct kprobe probe = { .symbol_name = "amvecm_on_vs", .pre_handler = on_refresh };

/* The driver's code as it was when this was written: where it takes its arguments from, and its tests of layer and flags. */
static const struct { u32 offset, words[4]; } code[] = {
	{ 0x44, { 0x2a0203f6, 0xaa0103f9, 0xaa0003f3, 0xf81f83a8 } },
	{ 0x60, { 0x34000fe8, 0xb9406bba, 0x3400023a, 0xf9000bf8 } },
	{ 0x80, { 0x121f02d5, 0xb94073b4, 0x340004b5, 0xaa1903e0 } },
};

static bool __init known_code(void)
{
	unsigned long base = kallsyms_lookup_name("amvecm_on_vs");
	u32 words[ARRAY_SIZE(code[0].words)];
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(code); i++) {
		if (!base || probe_kernel_read(words, (void *)(base + code[i].offset), sizeof(words)) ||
		    memcmp(words, code[i].words, sizeof(words)))
			return false;
	}
	return true;
}

static int __init dvdcolor_init(void)
{
	BUILD_BUG_ON(offsetof(struct vframe_s, type) != 0xc);
	BUILD_BUG_ON(offsetof(struct vframe_s, width) != 0x134);
	BUILD_BUG_ON(offsetof(struct vframe_s, compWidth) != 0x13c);
	BUILD_BUG_ON(offsetof(struct vframe_s, signal_type) != 0x14c);
	BUILD_BUG_ON(offsetof(struct vframe_s, source_type) != 0x158);
	BUILD_BUG_ON(offsetof(struct vinfo_s, height) != 0x34);
	if (!known_code()) {
		pr_warn("ftav_dvdcolor: the video driver is not the known one\n");
		return -ENODEV;
	}
	return register_kprobe(&probe);
}

static void __exit dvdcolor_exit(void)
{
	enabled = false;
	msleep(100);			/* the next refresh takes the conversion out */
	unregister_kprobe(&probe);
}
module_init(dvdcolor_init);
module_exit(dvdcolor_exit);
MODULE_LICENSE("GPL");
