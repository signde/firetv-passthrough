/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Put the film's own Dolby Vision levels back into the display-led metadata.
 *
 * The Dolby library writes new metadata for the converted picture and keeps only
 * some of the film's levels. This keeps its first part, which describes the
 * converted picture, and replaces the levels with the film's.
 *
 * The rules are those of source_meta_copy() in p3i's CoreELEC driver
 * (pannal/linux-amlogic, amdolby_vision.c, at 1cca666f08):
 * - Level 5 (where the black bars are) is the film's, or zeros. A film without one
 *   gets zeros. Its offsets are scaled to the output size. The bars around cropped
 *   video are added.
 * - Level 8 trims of another length than the first are left out: they made some TVs
 *   go black.
 * - Level 6 is left out, unless asked for.
 * - Level 5 is zeros while a menu or a subtitle is on screen, one option for each. The
 *   player says so, as Kodi does with dolby_vision_xbmc_osd and dolby_vision_subtitles.
 *
 * No kernel calls in here: the PC test builds the same file.
 */
#ifndef FTAV_DV_LEVELS_H
#define FTAV_DV_LEVELS_H

#define DV_BASE 70		/* bytes before the level count */
#define DV_MAX 509		/* what the library itself allows: 128 words */
#define DV_WORDS 128

enum dv_result {
	DV_DONE = 0,
	DV_BAD_STOCK,		/* library output not understood */
	DV_BAD_FILM,		/* film metadata not understood */
	DV_TOO_BIG,		/* would not fit, stock output kept */
};

/* Next block at *pos: 4 bytes length (big endian), 1 byte level, payload. */
static inline int dv_block(const unsigned char *b, int size, int *pos, int *level, int *len)
{
	const unsigned char *p = b + *pos;

	if (size - *pos < 5 || p[0] || p[1])
		return 0;
	*len = p[2] << 8 | p[3];
	*level = p[4];
	if (*len > size - *pos - 5)
		return 0;
	*pos += 5 + *len;
	return 1;
}

/* What apps say is on screen. */
#define DV_MENU 1
#define DV_SUBTITLE 2
#define DV_REPORTS 4		/* at least one app says anything */

/* One app changes what it says. count: how many apps say each of the three. Returns
 * what holds for all apps together. */
static inline int dv_report(unsigned int *count, int before, int now)
{
	int i, all = 0;

	for (i = 0; i < 3; i++) {
		count[i] += (now >> i & 1) - (before >> i & 1);
		all |= (count[i] != 0) << i;
	}
	return all;
}

/* Zeros for level 5 now? menu, subtitle: the options. layer: the menu layer is on. An
 * app that says nothing may show either whenever the layer is on. Most apps keep it on
 * for the whole film, also with nothing on it. */
static inline int dv_hide(int menu, int subtitle, int layer, int shown)
{
	if (!(shown & DV_REPORTS))
		return layer && (menu || subtitle);
	return (menu && (shown & DV_MENU)) || (subtitle && (shown & DV_SUBTITLE));
}

/* What to do with the levels that are not simply copied. */
struct dv_rules {
	int level5;		/* 1 = the film's level 5 */
	int hide;		/* 1 = zeros now, for a menu or subtitle */
	int cropped;		/* 1 = add the bars around cropped video */
	int fits;		/* 0 = zoomed: zeros, the bars are elsewhere */
	int level6;		/* 1 = send level 6 too */
	unsigned int w, h;	/* film */
	unsigned int out_w, out_h;
	unsigned long long ms;	/* now */
};

/* Cropped video: the bars the player adds are not in the picture, so the film's
 * level 5 leaves them out, and a trim could make them grey. Kodi in p3i's build adds
 * them (AMLUtils.cpp, "Auto Level 5 for cropped video"). But the level 5 of some
 * cropped files was made for the uncropped film. Then the added bars alone are right.
 * This watches for that, like p3i: every half second in the first minute. */
struct dv_watch {
	unsigned int w, h;
	unsigned long long frame_ms, sample_ms;
	int polls, agree;
	int replace;		/* 1 = the added bars alone */
};

/* Bars needed to reach 16:9, in film lines and columns. At most one is not 0. */
static inline void dv_added_bars(const struct dv_rules *r, int *tb, int *lr)
{
	int w = r->w, h = r->h, ref_h, ref_w;

	*tb = *lr = 0;
	if (!r->cropped || !w || !h || r->w > 16384 || r->h > 16384)
		return;
	ref_h = w * 9 / 16;
	ref_w = h * 16 / 9;
	if (ref_h > h)
		*tb = (ref_h - h) / 2;
	if (ref_w > w)
		*lr = (ref_w - w) / 2;
	if (*tb <= 20 && *lr <= 20)
		*tb = *lr = 0;
}

static inline int dv_max(int a, int b)
{
	return a > b ? a : b;
}

static inline int dv_near(int a, int b, int tolerance)
{
	return a - b <= tolerance && b - a <= tolerance;
}

/* p3i: a bar on one side only. */
static inline int dv_one_sided(int a, int b, int size)
{
	int larger = dv_max(a, b), smaller = a + b - larger;

	return larger > dv_max(4, size * 2 / 100) && smaller <= dv_max(4, larger / 10);
}

/* Can the film's level 5 be about bars inside this cropped picture? 0 = yes,
 * 1 = doubtful, 2 = no. l5: left, right, top, bottom, or 0. */
static inline int dv_doubt(const int *l5, int w, int h, int tb, int lr)
{
	static const int common[] = { 1333, 1370, 1667, 1778, 1850, 1896, 2000, 2200, 2350,
				      2390, 2400, 2550, 2760 };
	int aw, ah, shape, coded, usual = 0;
	unsigned int i;

	if (!l5 || !(l5[0] | l5[1] | l5[2] | l5[3]))
		return 0;
	aw = w - l5[0] - l5[1];
	ah = h - l5[2] - l5[3];
	if (aw <= 0 || ah <= 0)
		return 2;
	shape = aw * 1000 / ah;
	coded = w * 1000 / h;
	if ((coded <= 2900 && shape > 2900) || (coded >= 1200 && shape < 1200))
		return 2;
	for (i = 0; i < sizeof(common) / sizeof(common[0]); i++)
		usual |= (coded > common[i] ? coded - common[i] : common[i] - coded) * 100 <= common[i];
	if (usual && tb && !lr && !l5[2] && !l5[3] && dv_one_sided(l5[0], l5[1], w))
		return 1;
	if (usual && lr && !tb && !l5[0] && !l5[1] && dv_one_sided(l5[2], l5[3], h))
		return 1;
	if (tb && dv_near(l5[2], tb, dv_max(4, tb * 2 / 100)) && dv_near(l5[3], tb, dv_max(4, tb * 2 / 100)))
		return 1;
	return lr && dv_near(l5[0], lr, dv_max(4, lr * 2 / 100)) &&
		dv_near(l5[1], lr, dv_max(4, lr * 2 / 100));
}

/* Called once per frame of cropped video. Unlike Kodi this does not see a film start.
 * So after a break without frames it starts again, but keeps its answer until a frame
 * speaks against it: a paused film must not get double bars for the next seconds. */
static inline void dv_watch_frame(struct dv_watch *s, const struct dv_rules *r, const int *l5, int tb, int lr)
{
	int doubt = dv_doubt(l5, r->w, r->h, tb, lr);

	if (s->w != r->w || s->h != r->h) {
		s->w = r->w;
		s->h = r->h;
		s->replace = 0;
		s->polls = s->agree = 0;
		s->sample_ms = r->ms;
	} else if (r->ms - s->frame_ms > 2000) {
		s->polls = s->agree = 0;
		s->sample_ms = r->ms;
		if (!doubt)
			s->replace = 0;
	}
	s->frame_ms = r->ms;
	if (s->replace || s->polls >= 120 || r->ms - s->sample_ms < 500)
		return;
	s->sample_ms = r->ms;
	s->polls++;
	s->agree = doubt ? s->agree + 1 : 0;
	if (doubt && s->agree >= (doubt == 2 ? 2 : 6))
		s->replace = 1;
}

/* Is all of the picture on the screen, in its own shape, as large as fits? axis: left,
 * top, right, bottom on the screen, all 0 if not set. crop: top, left, bottom, right.
 * The last two can be a few lines or columns that the decoder adds. */
static inline int dv_fits(const int *axis, const int *crop, int w, int h)
{
	int pw = axis[2] + 1 - axis[0], ph = axis[3] + 1 - axis[1];
	int sw = axis[0] + axis[2] + 1, sh = axis[1] + axis[3] + 1;	/* if centred */

	if (crop[0] || crop[1] || crop[2] < 0 || crop[2] >= 64 || crop[3] < 0 || crop[3] >= 64)
		return 0;
	if (!(axis[0] | axis[1] | axis[2] | axis[3]))
		return 1;
	if (axis[0] < 0 || axis[1] < 0 || pw <= 0 || ph <= 0 || sw < 1900 || sw > 16384 ||
	    sh > 16384 || w <= 0 || h <= 0 || w > 16384 || h > 16384)
		return 0;
	return (axis[0] <= 2 || axis[1] <= 2) &&
		dv_near(sw * 9, sh * 16, sh * 16 / 50) && dv_near(pw * h, ph * w, ph * w / 50);
}

/* Level 5: the film's bars and the added ones, in output pixels. */
static inline int dv_put_bars(unsigned char *to, const int *film, const struct dv_rules *r,
			      int tb, int lr, int replace)
{
	unsigned int i, v, from, out;
	int hide = !r->fits || r->hide;	/* the added bars too */

	for (i = 0; i < 13; i++)
		to[i] = i == 3 ? 8 : i == 4 ? 5 : 0;
	if (hide)
		return 13;
	/* The side that fills the screen gives the scale. */
	if (r->out_w * r->h <= r->out_h * r->w) {
		from = r->w;
		out = r->out_w;
	} else {
		from = r->h;
		out = r->out_h;
	}
	for (i = 0; i < 4; i++) {
		v = i < 2 ? lr : tb;
		if (film && r->level5 && !(replace && (tb || lr)))
			v += film[i];
		if (v > 0xffff)
			v = 0xffff;
		if (from && out && from < 0xffff && out < 0xffff)
			v = (v * out + from / 2) / from;
		if (v > 0xffff)
			v = 0xffff;
		to[5 + 2 * i] = v >> 8;
		to[6 + 2 * i] = v;
	}
	return 13;
}

/* raw/words: the register words the library filled. film: the parsed metadata of
 * the frame. tmp: DV_MAX bytes. On any doubt raw and words are left exactly as the
 * library wrote them. */
static inline enum dv_result dv_film_levels(unsigned int *raw, unsigned int *words,
		const unsigned char *film, int film_size, const struct dv_rules *r,
		struct dv_watch *watch, unsigned char *tmp)
{
	int size = raw[0] >> 8, pos, start, level, len, i, j, n = 0, out = DV_BASE + 1;
	int l1 = 0, l1_len = 0, same = 0, bars = 0, len8 = -1, l5[4], tb, lr;

	if (size < DV_BASE + 1 || size > DV_MAX || *words != 1 + (unsigned int)(size + 2) / 4)
		return DV_BAD_STOCK;
	if (!film || film_size < DV_BASE + 1 || film_size > 4096)
		return DV_BAD_FILM;

	tmp[0] = raw[0];
	for (i = 1; i < size; i++)
		tmp[i] = raw[1 + (i - 1) / 4] >> (i - 1) % 4 * 8;
	for (i = 0, pos = DV_BASE + 1; i < tmp[DV_BASE]; i++) {
		if (!dv_block(tmp, size, &pos, &level, &len))
			return DV_BAD_STOCK;
		if (level == 1) {
			l1 = pos - len;
			l1_len = len;
		}
	}
	if (pos != size)
		return DV_BAD_STOCK;
	for (i = 0, pos = DV_BASE + 1; i < film[DV_BASE]; i++) {
		if (!dv_block(film, film_size, &pos, &level, &len) || (level == 5 && len < 8))
			return DV_BAD_FILM;
		if (level == 5) {
			bars = 1;
			for (j = 0; j < 4; j++)
				l5[j] = film[pos - len + 2 * j] << 8 | film[pos - len + 2 * j + 1];
		}
		if (level == 1 && l1 && len == l1_len) {
			for (j = 0; j < len && film[pos - len + j] == tmp[l1 + j]; j++)
				;
			same |= j == len;
		}
	}
	/* The library passes level 1 on unchanged. So this also proves that the
	 * two belong to the same frame of the same film. */
	if (pos != film_size || !same)
		return DV_BAD_FILM;

	dv_added_bars(r, &tb, &lr);
	if (tb || lr)
		dv_watch_frame(watch, r, bars ? l5 : 0, tb, lr);
	for (i = 0, pos = DV_BASE + 1; i < film[DV_BASE]; i++) {
		start = pos;
		dv_block(film, film_size, &pos, &level, &len);
		if (level > 5 && !bars) {
			if (out + 13 > DV_MAX)
				return DV_TOO_BIG;
			out += dv_put_bars(tmp + out, 0, r, tb, lr, watch->replace);
			bars = 1;
			n++;
		}
		if (!level || (level == 6 && !r->level6))
			continue;
		if (level == 8) {
			if (len8 < 0)
				len8 = len;
			if (len != len8)
				continue;
		}
		/* room for this one, and for level 5 if the film has none */
		if (out + 5 + len + (bars ? 0 : 13) > DV_MAX || n > 253)
			return DV_TOO_BIG;
		if (level == 5) {
			out += dv_put_bars(tmp + out, l5, r, tb, lr, watch->replace);
		} else {
			for (j = 0; j < 5 + len; j++)
				tmp[out + j] = film[start + j];
			out += 5 + len;
		}
		n++;
	}
	if (!bars) {
		out += dv_put_bars(tmp + out, 0, r, tb, lr, watch->replace);
		n++;
	}
	tmp[DV_BASE] = n;

	raw[0] = out << 8 | tmp[0];
	for (i = 1; i < DV_WORDS; i++)
		raw[i] = 0;
	for (i = 1; i < out; i++)
		raw[1 + (i - 1) / 4] |= (unsigned int)tmp[i] << (i - 1) % 4 * 8;
	*words = 1 + (out + 2) / 4;
	return DV_DONE;
}
#endif
