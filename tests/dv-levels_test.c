/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Checks src/dvlevels/dv_levels.h with made-up metadata: which levels are sent, level 5 for menus, zoomed, scaled and
 * cropped video, the size limits, and that anything not understood keeps the library's output. Then damaged input. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/dvlevels/dv_levels.h"

#define RAW 512

static unsigned char film[4096], tmp[DV_MAX];
static unsigned int raw[RAW], keep[RAW], words, keep_words;
static int size, failed;
static struct dv_watch watch;

static void check(int ok, const char *what)
{
	if (!ok)
		printf("FAIL: %s\n", what);
	failed |= !ok;
}

/* the film's metadata: DV_BASE bytes, the number of levels, the levels */
static void film_start(void)
{
	memset(film, 0, sizeof(film));
	size = DV_BASE + 1;
}

static void add(int level, int len, int fill)
{
	unsigned char *p = film + size;

	p[0] = p[1] = 0;
	p[2] = len >> 8;
	p[3] = len;
	p[4] = level;
	memset(p + 5, fill, len);
	size += 5 + len;
	film[DV_BASE]++;
}

static void add_bars(int left, int right, int top, int bottom)
{
	int v[4] = { left, right, top, bottom };

	add(5, 8, 0);
	for (int i = 0; i < 4; i++) {
		film[size - 8 + 2 * i] = v[i] >> 8;
		film[size - 7 + 2 * i] = v[i];
	}
}

/* what the library writes: its own first part, level 1 and, for a CM4.0 film, level 254 */
static void library(int cm4)
{
	static const unsigned char l1[] = { 0, 0, 0, 6, 1, 1, 1, 1, 1, 1, 1 }, l254[] = { 0, 0, 0, 2, 254, 0, 2 };
	unsigned char out[DV_BASE + 1 + sizeof(l1) + sizeof(l254)] = { 7 };
	int n = DV_BASE + 1, i;

	for (i = 1; i < DV_BASE; i++)
		out[i] = i;
	out[DV_BASE] = 1 + cm4;
	memcpy(out + n, l1, sizeof(l1));
	n += sizeof(l1);
	if (cm4) {
		memcpy(out + n, l254, sizeof(l254));
		n += sizeof(l254);
	}
	memset(raw, 0, sizeof(raw));
	raw[0] = n << 8 | out[0];
	for (i = 1; i < n; i++)
		raw[1 + (i - 1) / 4] |= (unsigned int)out[i] << (i - 1) % 4 * 8;
	words = 1 + (n + 2) / 4;
}

static enum dv_result send(const struct dv_rules *r)
{
	memcpy(keep, raw, sizeof(raw));
	keep_words = words;
	return dv_film_levels(raw, &words, film, size, r, &watch, tmp);
}

static int kept(void)
{
	return !memcmp(raw, keep, sizeof(raw)) && words == keep_words;
}

/* the levels as they are in the registers, such as "1 5 8 8 254" */
static unsigned char sent[4 * RAW];
static const char *levels(void)
{
	static char text[1024];
	int n = raw[0] >> 8, pos = DV_BASE + 1, level, len, at = 0;

	sent[0] = raw[0];
	for (int i = 1; i < n; i++)
		sent[i] = raw[1 + (i - 1) / 4] >> (i - 1) % 4 * 8;
	*text = 0;
	for (int i = 0; i < sent[DV_BASE]; i++) {
		if (!dv_block(sent, n, &pos, &level, &len))
			return "damaged";
		at += snprintf(text + at, sizeof(text) - at, at ? " %d" : "%d", level);
	}
	return pos == n && words == 1 + (unsigned int)(n + 2) / 4 ? text : "damaged";
}

static const unsigned char *payload(int want)
{
	int pos = DV_BASE + 1, level, len;

	levels();
	for (int i = 0; i < sent[DV_BASE]; i++)
		if (dv_block(sent, raw[0] >> 8, &pos, &level, &len) && level == want)
			return sent + pos - len;
	return NULL;
}

static int bars_are(int left, int right, int top, int bottom)
{
	const unsigned char *p = payload(5);
	int v[4] = { left, right, top, bottom };

	for (int i = 0; p && i < 4; i++)
		if ((p[2 * i] << 8 | p[2 * i + 1]) != v[i])
			p = NULL;
	return p != NULL;
}

static const struct dv_rules uhd = { .level5 = 1, .cropped = 1, .fits = 1, .w = 3840, .h = 2160, .out_w = 3840, .out_h = 2160 };

static void test_levels(void)
{
	struct dv_rules r = uhd;

	/* a CM4.0 film with everything: only level 6, and trims of another length than the first, are left out */
	film_start();
	add(1, 6, 1); add(2, 11, 2); add(4, 3, 4); add_bars(0, 0, 276, 276); add(6, 8, 6);
	add(8, 10, 1); add(8, 13, 2); add(8, 10, 3); add(9, 1, 9); add(10, 5, 10); add(11, 4, 11); add(254, 2, 254);
	library(1);
	check(send(&r) == DV_DONE && !strcmp(levels(), "1 2 4 5 8 8 9 10 11 254") && bars_are(0, 0, 276, 276), "the film's levels are sent");
	check(payload(2)[0] == 2 && payload(2)[10] == 2 && payload(11)[3] == 11, "their values are the film's");
	levels();
	check(sent[0] == 7 && sent[1] == 1 && sent[DV_BASE - 1] == DV_BASE - 1, "the library's own first part stays");
	r.level6 = 1;
	library(1);
	check(send(&r) == DV_DONE && !strcmp(levels(), "1 2 4 5 6 8 8 9 10 11 254"), "level 6 is sent when asked for");
	r = uhd;

	/* level 5 */
	r.level5 = 0;
	library(1);
	check(send(&r) == DV_DONE && bars_are(0, 0, 0, 0), "level 5 off: zeros");
	r = uhd;
	r.hide = 1;
	library(1);
	check(send(&r) == DV_DONE && bars_are(0, 0, 0, 0), "a menu or subtitle on screen: zeros");
	r = uhd;
	r.fits = 0;
	library(1);
	check(send(&r) == DV_DONE && bars_are(0, 0, 0, 0), "zoomed: zeros");
	r = uhd;
	film_start();
	add(1, 6, 1); add_bars(0, 0, 138, 138);
	r.w = 1920;
	r.h = 1080;
	library(0);
	check(send(&r) == DV_DONE && bars_are(0, 0, 276, 276), "a 1080p film on 2160p: 138 lines become 276");
	film_start();
	add(1, 6, 1); add_bars(0xffff, 0, 0, 0);
	library(0);
	check(send(&r) == DV_DONE && bars_are(0xffff, 0, 0, 0), "scaling stops at 65535");
	r = uhd;
	film_start();
	add(1, 6, 1); add(8, 10, 1); add(254, 2, 2);
	library(1);
	check(send(&r) == DV_DONE && !strcmp(levels(), "1 5 8 254") && bars_are(0, 0, 0, 0), "a film without level 5 gets zeros, in order");
	film_start();
	add(1, 6, 1); add(2, 11, 1);
	library(0);
	check(send(&r) == DV_DONE && !strcmp(levels(), "1 2 5"), "also at the end");

	/* cropped video: the player adds 280 lines above and below */
	film_start();
	add(1, 6, 1); add_bars(0, 0, 0, 0);
	r.h = 1600;
	memset(&watch, 0, sizeof(watch));
	library(0);
	check(send(&r) == DV_DONE && bars_are(0, 0, 280, 280), "cropped video: the added bars");
	r.level5 = 0;
	library(0);
	check(send(&r) == DV_DONE && bars_are(0, 0, 280, 280), "also with level 5 off");
	r.hide = 1;
	library(0);
	check(send(&r) == DV_DONE && bars_are(0, 0, 0, 0), "a menu or subtitle clears the added bars, also with level 5 off");
	r.level5 = 1;
	library(0);
	check(send(&r) == DV_DONE && bars_are(0, 0, 0, 0), "and with level 5 on");
	r.hide = r.level5 = 0;
	r.cropped = 0;
	library(0);
	check(send(&r) == DV_DONE && bars_are(0, 0, 0, 0), "cropped video, option off");
}

static void test_limits(void)
{
	film_start();
	add(1, 6, 1); add_bars(0, 0, 0, 0);
	while (size + 5 + 25 <= DV_MAX)
		add(8, 25, 9);
	add(254, DV_MAX - size - 5, 2);
	library(1);
	check(send(&uhd) == DV_DONE && raw[0] >> 8 == DV_MAX && words == DV_WORDS, "as much as fits is sent");
	add(254, 1, 1);
	library(1);
	check(send(&uhd) == DV_TOO_BIG && kept(), "more keeps the library's output");
	film_start();
	add(1, 6, 1);
	while (size + 5 + 25 <= DV_MAX - 12)
		add(8, 25, 9);
	add(254, DV_MAX - 5 - size, 1);
	library(1);
	check(send(&uhd) == DV_TOO_BIG && kept(), "no room for the added level 5 keeps it too");
	film_start();
	add(1, 6, 1); add(5, 7, 0);
	library(0);
	check(send(&uhd) == DV_BAD_FILM && kept(), "a short level 5 keeps it");
	film_start();
	add(1, 6, 2);
	library(1);
	check(send(&uhd) == DV_BAD_FILM && kept(), "metadata of another frame keeps it");
	film_start();
	library(1);
	check(send(&uhd) == DV_BAD_FILM && kept(), "a film without level 1 keeps it");
	film_start();
	add(1, 6, 1);
	library(1);
	words++;
	check(send(&uhd) == DV_BAD_STOCK && kept(), "library output of another size than it says keeps it");
}

/* When does it decide that the film's level 5 already counts the added bars? 24 frames a second. */
static int first, when;
static void run(struct dv_watch *s, struct dv_rules *r, const int *l5, int from, int to)
{
	for (when = -1, first = from; first < to; first++) {
		r->ms = 5000 + first * 1000ull / 24;
		dv_watch_frame(s, r, l5, 68, 0);
		if (s->replace && when < 0)
			when = first;
	}
}

static void test_cropped(void)
{
	static const int same[4] = { 0, 0, 68, 68 }, impossible[4] = { 0, 0, 400, 400 }, fine[4] = { 0 };
	struct dv_rules r = uhd;
	struct dv_watch s = { 0 };

	r.h = 2024;
	run(&s, &r, same, 0, 240);
	check(when >= 72 && when <= 75, "the same bars twice: decided after 3 seconds");
	run(&s, &r, same, 14640, 14664);
	check(when == 14640, "paused for 10 minutes: still decided on the first frame");
	run(&s, &r, fine, 40000, 40001);
	check(!s.replace, "another film after a break starts again");
	memset(&s, 0, sizeof(s));
	run(&s, &r, impossible, 0, 240);
	check(when >= 24 && when <= 26, "impossible bars: decided after 1 second");
	memset(&s, 0, sizeof(s));
	run(&s, &r, same, 0, 60);
	run(&s, &r, fine, 60, 80);
	run(&s, &r, same, 80, 140);
	check(!s.replace, "a plausible frame starts the count again");
	memset(&s, 0, sizeof(s));
	run(&s, &r, fine, 0, 24 * 61);
	run(&s, &r, same, 24 * 61, 24 * 90);
	check(!s.replace, "nothing is decided after the first minute");
	memset(&s, 0, sizeof(s));
	run(&s, &r, same, 0, 240);
	r.h = 2028;
	run(&s, &r, same, 240, 241);
	check(!s.replace, "a film of another size starts again");
}

static void test_position(void)
{
	static const struct { const char *name; int axis[4], crop[4], w, h, fits; } t[] = {
		{ "2160p, whole screen", { 0, 0, 3839, 2159 }, { 0 }, 3840, 2160, 1 },
		{ "position not set", { 0 }, { 0 }, 3840, 2160, 1 },
		{ "3840x1600, centred", { 0, 280, 3839, 1879 }, { 0 }, 3840, 1600, 1 },
		{ "4:3, centred", { 480, 0, 3359, 2159 }, { 0 }, 2880, 2160, 1 },
		{ "1080p on 2160p", { 0, 0, 3839, 2159 }, { 0 }, 1920, 1080, 1 },
		{ "1080p with 8 extra lines", { 0, 0, 1919, 1079 }, { 0, 0, 8, 0 }, 1920, 1080, 1 },
		{ "3840x1600, zoomed to fill", { 0, 0, 3839, 2159 }, { 0, 498, 0, 498 }, 3840, 1600, 0 },
		{ "3840x1600, stretched", { 0, 0, 3839, 2159 }, { 0 }, 3840, 1600, 0 },
		{ "small window", { 2800, 100, 3759, 639 }, { 0 }, 3840, 2160, 0 },
		{ "larger than the screen", { -480, -270, 4319, 2429 }, { 0 }, 3840, 2160, 0 },
		{ "not known", { 0 }, { -1 }, 3840, 2160, 0 },
	};

	for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
		check(dv_fits(t[i].axis, t[i].crop, t[i].w, t[i].h) == t[i].fits, t[i].name);
}

/* What players report, and what that means for level 5. */
static void test_reports(void)
{
	unsigned int apps[3] = { 0 };
	int menu, subtitle, shown, all, i;

	/* Nobody reports: zeros while the menu layer is on and an option asks for it. */
	for (menu = 0; menu < 2; menu++)
		for (subtitle = 0; subtitle < 2; subtitle++) {
			check(dv_hide(menu, subtitle, 1, 0) == (menu || subtitle), "no report, layer on");
			check(!dv_hide(menu, subtitle, 0, 0), "no report, layer off");
			for (shown = 0; shown < 4; shown++)	/* the layer no longer counts */
				for (i = 0; i < 2; i++)
					check(dv_hide(menu, subtitle, i, shown | DV_REPORTS) ==
					      ((menu && shown & 1) || (subtitle && shown & 2)), "report");
		}
	/* A film: nothing, controls, a subtitle under them, controls gone, subtitle gone. */
	for (i = 0, shown = 0; i < 5; i++) {
		static const int film[] = { 4, 4 | 1, 4 | 3, 4 | 2, 4 };

		all = dv_report(apps, shown, film[i]);
		shown = film[i];
		check(all == film[i], "one app");
	}
	check(dv_report(apps, 4, 0) == 0 && !apps[0] && !apps[1] && !apps[2], "app closed");
	/* Two apps: one that shows something is enough, and only the last one ends the reports. */
	dv_report(apps, 0, 4);
	check(dv_report(apps, 0, 4 | 2) == (4 | 2), "second app shows a subtitle");
	check(dv_report(apps, 4, 4 | 2) == (4 | 2), "both do");
	check(dv_report(apps, 4 | 2, 4) == (4 | 2), "one of them stops");
	check(dv_report(apps, 4 | 2, 0) == 4, "the other one is closed while it shows one");
	check(dv_report(apps, 4, 0) == 0, "both closed");
	check(dv_report(apps, 0, 0) == 0 && !apps[2], "opened and closed without a word");
}

static unsigned int seed = 5;
static unsigned int r32(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	return seed ^= seed << 5;
}

/* Damaged input: never outside its buffers (AddressSanitizer), and every refusal leaves the library's output alone. */
static void test_damaged(void)
{
	long results[4] = { 0 };

	for (int i = 0; i < 300000; i++) {
		struct dv_rules r = { r32() & 1, r32() & 1, r32() & 1, r32() % 4 > 0, r32() & 1, r32() % 8 ? 3840 : r32(),
			r32() % 8 ? 1600 : r32(), r32() % 8 ? 3840 : r32(), r32() % 8 ? 2160 : r32(), i * 300ull };
		int n, axis[4], crop[4];
		unsigned char *copy, *out = malloc(DV_MAX);
		enum dv_result result;

		film_start();
		add(1, 6, 1);
		for (n = r32() % 12; n--;)
			add(r32() % 12, r32() % 30, r32());
		n = r32() % 4 ? size : (int)(r32() % (size + 1));
		copy = malloc(n ? n : 1);
		memcpy(copy, film, n);
		for (int k = r32() % 4; n > DV_BASE && k--;)
			copy[r32() % 4 ? DV_BASE + r32() % (n - DV_BASE) : r32() % n] = r32() % 2 ? r32() : r32() % 8;
		library(r32() & 1);
		if (!(r32() % 4))
			raw[r32() % 32] ^= 1u << r32() % 32;
		if (!(r32() % 16))
			words = r32() % 600;
		memcpy(keep, raw, sizeof(raw));
		keep_words = words;
		result = dv_film_levels(raw, &words, copy, n, &r, &watch, out);
		results[result]++;
		if (result != DV_DONE ? !kept() : !strcmp(levels(), "damaged") || raw[0] >> 8 > DV_MAX || words > DV_WORDS ||
		    memcmp(raw + DV_WORDS, keep + DV_WORDS, sizeof(raw) - 4 * DV_WORDS)) {
			check(0, "damaged input");
			i = 300000;
		}
		for (int k = 0; k < 4; k++) {
			axis[k] = r32() % 9 ? (int)(r32() % 5000) - 100 : (int)r32();
			crop[k] = r32() % 4 ? 0 : (int)r32() >> r32() % 31;
		}
		dv_fits(axis, crop, r32() % 9 ? (int)(r32() % 5000) : (int)r32(), r32() % 9 ? (int)(r32() % 5000) : (int)r32());
		free(copy);
		free(out);
	}
	check(results[DV_DONE] > 10000 && results[DV_BAD_STOCK] > 10000 && results[DV_BAD_FILM] > 10000, "damaged input reaches every answer");
}

int main(void)
{
	test_levels();
	test_limits();
	test_cropped();
	test_position();
	test_reports();
	test_damaged();
	if (!failed)
		puts("PASS: the film's levels are sent by the rules; anything not understood keeps Fire OS's output");
	return failed;
}
