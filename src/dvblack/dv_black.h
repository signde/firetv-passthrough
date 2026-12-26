/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Correction for the display-led Dolby Vision output being a few steps of 4096 too dark and slightly off in colour.
 *
 * The chip cuts results off where it should round them, and the Dolby library gives some curve factors as 4095 where
 * 1.0 is 4096. Found and measured by v-lix on S922X (pannal/linux-amlogic#43). The same steps are taken here,
 * with amounts measured on this chip:
 *   - curve factors of 4095 become 4096
 *   - a small amount is added to every non-zero sample of the brightness curves (video and menu layer)
 *   - the colour offsets of the last stage are moved (here only the first)
 *
 * The library leaves out what did not change since the last frame, so it has to find its own values again before it runs:
 * dv_black_restore() before, dv_black_apply() after.
 */
#ifndef DV_BLACK_H
#define DV_BLACK_H

#define DV_BLACK_LUT (64 * 4)

struct dv_black_rules {
	unsigned int luma;	/* added to the brightness curves */
	unsigned int off1, off2;	/* colour offsets, 0x800 is the library's own */
};

struct dv_black_own {
	int have;		/* video, set while the corrected values are in place */
	int have2;		/* menu curve too */
	u32 tm_s[DV_BLACK_LUT], sm_i[DV_BLACK_LUT], sm_s[DV_BLACK_LUT], tm_i[DV_BLACK_LUT], menu[DV_BLACK_LUT];
	u32 off1, off2;
};

/* two 15-bit samples per word */
static inline u32 dv_black_add(u32 w, unsigned int n)
{
	u32 a = w & 0x7fff, b = (w >> 15) & 0x7fff;

	if (a)
		a = a + n > 0x7fff ? 0x7fff : a + n;
	if (b)
		b = b + n > 0x7fff ? 0x7fff : b + n;
	return (w & 0xc0000000) | b << 15 | a;
}

static inline u32 dv_black_one(u32 w)
{
	if ((w & 0x7fff) == 4095)
		w++;
	if (((w >> 15) & 0x7fff) == 4095)
		w += 1 << 15;
	return w;
}

static inline void dv_black_restore(struct dv_black_own *o, struct dm_lut_ipcore *video, struct dm_lut_ipcore *menu,
				    struct dm_reg_ipcore3 *out)
{
	if (!o->have)
		return;
	memcpy(video->tm_lut_i, o->tm_i, sizeof(o->tm_i));
	memcpy(video->tm_lut_s, o->tm_s, sizeof(o->tm_s));
	memcpy(video->sm_lut_i, o->sm_i, sizeof(o->sm_i));
	memcpy(video->sm_lut_s, o->sm_s, sizeof(o->sm_s));
	if (o->have2)
		memcpy(menu->tm_lut_i, o->menu, sizeof(o->menu));
	out->rgb2yuv_off1 = o->off1;
	out->rgb2yuv_off2 = o->off2;
	o->have = 0;
}

/* menu_valid: the library's menu curve can be used (it is not while it says the menu layer is constant; the driver then
 * takes the last one it used, which is the corrected one).
 * Returns 0 and changes nothing if the colour offsets are not the ones the correction was measured from. */
static inline int dv_black_apply(struct dv_black_own *o, struct dm_lut_ipcore *video, struct dm_lut_ipcore *menu,
				  struct dm_reg_ipcore3 *out, int menu_valid, const struct dv_black_rules *r)
{
	int i;

	if (out->rgb2yuv_off1 != 0x800 || out->rgb2yuv_off2 != 0x800)
		return 0;
	memcpy(o->tm_i, video->tm_lut_i, sizeof(o->tm_i));
	memcpy(o->tm_s, video->tm_lut_s, sizeof(o->tm_s));
	memcpy(o->sm_i, video->sm_lut_i, sizeof(o->sm_i));
	memcpy(o->sm_s, video->sm_lut_s, sizeof(o->sm_s));
	if (menu_valid) {
		memcpy(o->menu, menu->tm_lut_i, sizeof(o->menu));
		o->have2 = 1;
	}
	o->off1 = out->rgb2yuv_off1;
	o->off2 = out->rgb2yuv_off2;
	o->have = 1;
	for (i = 0; i < DV_BLACK_LUT; i++) {
		video->tm_lut_i[i] = dv_black_add(o->tm_i[i], r->luma);
		video->tm_lut_s[i] = dv_black_one(o->tm_s[i]);
		video->sm_lut_i[i] = dv_black_one(o->sm_i[i]);
		video->sm_lut_s[i] = dv_black_one(o->sm_s[i]);
		if (menu_valid)
			menu->tm_lut_i[i] = dv_black_add(o->menu[i], r->luma);
	}
	out->rgb2yuv_off1 = r->off1;
	out->rgb2yuv_off2 = r->off2;
	return 1;
}
#endif
