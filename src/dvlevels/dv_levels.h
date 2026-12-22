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
 *   gets zeros. Its offsets are scaled to the output size.
 * - Level 8 trims of another length than the first are left out: they made some TVs
 *   go black.
 * - Level 6 is left out, unless asked for.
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

/* What to do with the levels that are not simply copied. */
struct dv_rules {
	int bars;		/* level 5: 1 = the film's, 0 = zeros */
	int level6;		/* 1 = send level 6 too */
	unsigned int film_height, out_height;	/* same shape of picture */
};

static inline int dv_put_bars(unsigned char *to, const unsigned char *film, const struct dv_rules *r)
{
	unsigned int i, v;

	for (i = 0; i < 13; i++)
		to[i] = i == 3 ? 8 : i == 4 ? 5 : 0;
	for (i = 0; film && r->bars && r->film_height && i < 8; i += 2) {
		v = film[i] << 8 | film[i + 1];
		v = (v * r->out_height + r->film_height / 2) / r->film_height;
		if (v > 0xffff)
			v = 0xffff;
		to[5 + i] = v >> 8;
		to[6 + i] = v;
	}
	return 13;
}

/* raw/words: the register words the library filled. film: the parsed metadata of
 * the frame. tmp: DV_MAX bytes. On any doubt raw and words are left exactly as the
 * library wrote them. */
static inline enum dv_result dv_film_levels(unsigned int *raw, unsigned int *words,
		const unsigned char *film, int film_size, const struct dv_rules *r, unsigned char *tmp)
{
	int size = raw[0] >> 8, pos, start, level, len, i, j, n = 0, out = DV_BASE + 1;
	int l1 = 0, l1_len = 0, same = 0, bars = 0, len8 = -1;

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
		bars |= level == 5;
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

	for (i = 0, pos = DV_BASE + 1; i < film[DV_BASE]; i++) {
		start = pos;
		dv_block(film, film_size, &pos, &level, &len);
		if (level > 5 && !bars) {
			if (out + 13 > DV_MAX)
				return DV_TOO_BIG;
			out += dv_put_bars(tmp + out, 0, r);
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
			out += dv_put_bars(tmp + out, film + start + 5, r);
		} else {
			for (j = 0; j < 5 + len; j++)
				tmp[out + j] = film[start + j];
			out += 5 + len;
		}
		n++;
	}
	if (!bars) {
		out += dv_put_bars(tmp + out, 0, r);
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
