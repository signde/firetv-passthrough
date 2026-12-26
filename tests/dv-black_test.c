// SPDX-License-Identifier: GPL-2.0-or-later
/* dv_black.h with the driver's curve layout: two 15-bit samples in each word. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
struct dm_lut_ipcore { u32 tm_lut_i[256], tm_lut_s[256], sm_lut_i[256], sm_lut_s[256], g_2_l[256]; };
struct dm_reg_ipcore3 { u32 before[9], rgb2yuv_off0, rgb2yuv_off1, rgb2yuv_off2, after[9]; };
#include "../src/dvblack/dv_black.h"

static u32 pair(u32 a, u32 b) { return b << 15 | a; }

int main(void)
{
	static struct dm_lut_ipcore video, menu, video0, menu0;
	static struct dv_black_own own;
	struct dm_reg_ipcore3 out = { .rgb2yuv_off0 = 7, .rgb2yuv_off1 = 0x800, .rgb2yuv_off2 = 0x800 }, out0;
	const struct dv_black_rules rules = { 3, 0x802, 0x800 };

	for (u32 i = 0; i < 256; i++) {
		video.tm_lut_i[i] = menu.tm_lut_i[i] = pair(i * 16, i * 16 + 8);
		video.tm_lut_s[i] = video.sm_lut_i[i] = video.sm_lut_s[i] = pair(4095 - i % 3, 4095 - i % 2);
		video.g_2_l[i] = menu.sm_lut_s[i] = pair(4095, 4095);
	}
	video.tm_lut_i[255] = pair(0x7ffe, 0x7fff);
	video0 = video, menu0 = menu, out0 = out;

	assert(dv_black_apply(&own, &video, &menu, &out, 1, &rules));
	/* Black stays black, everything else gets the amount, without running into the next sample. */
	assert(video.tm_lut_i[0] == pair(0, 11) && video.tm_lut_i[1] == pair(19, 27) && menu.tm_lut_i[0] == pair(0, 11));
	assert(video.tm_lut_i[255] == pair(0x7fff, 0x7fff));
	/* Only a factor of 4095 becomes 1.0. */
	assert(video.sm_lut_s[0] == pair(4096, 4096) && video.sm_lut_s[1] == pair(4094, 4094) &&
	       video.sm_lut_s[2] == pair(4093, 4096));
	assert(!memcmp(video.tm_lut_s, video.sm_lut_s, sizeof(video.tm_lut_s)) &&
	       !memcmp(video.sm_lut_i, video.sm_lut_s, sizeof(video.sm_lut_i)));
	assert(out.rgb2yuv_off1 == 0x802 && out.rgb2yuv_off2 == 0x800);
	/* Nothing else changes. */
	assert(!memcmp(video.g_2_l, video0.g_2_l, sizeof(video.g_2_l)) && !memcmp(menu.sm_lut_s, menu0.sm_lut_s, sizeof(menu.sm_lut_s)));
	assert(out.rgb2yuv_off0 == 7);

	/* The library finds its own values again, so a correction never lands on a corrected curve. */
	for (int frame = 0; frame < 3; frame++) {
		dv_black_restore(&own, &video, &menu, &out);
		assert(!memcmp(&video, &video0, sizeof(video)) && !memcmp(&menu, &menu0, sizeof(menu)) && !memcmp(&out, &out0, sizeof(out)));
		assert(dv_black_apply(&own, &video, &menu, &out, 1, &rules) && video.tm_lut_i[1] == pair(19, 27));
	}
	dv_black_restore(&own, &video, &menu, &out);
	dv_black_restore(&own, &video, &menu, &out);
	assert(!memcmp(&video, &video0, sizeof(video)));

	/* A menu curve the library says is not in use is left alone. Offsets it was not measured for: nothing is changed. */
	assert(dv_black_apply(&own, &video, &menu, &out, 0, &rules) && !memcmp(&menu, &menu0, sizeof(menu)));
	dv_black_restore(&own, &video, &menu, &out);
	out.rgb2yuv_off1 = 0;
	assert(!dv_black_apply(&own, &video, &menu, &out, 1, &rules) && !memcmp(&video, &video0, sizeof(video)));
	puts("PASS: Dolby Vision brightness correction keeps black, reaches its amounts once and gives everything back");
	return 0;
}
