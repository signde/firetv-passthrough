// SPDX-License-Identifier: GPL-2.0-or-later
/* Runs the real helper (src/dvblack/ftav_dvblack.c, without its #include lines) between a small model of the Dolby
 * library and one of the driver. Built by tests/dv-black.sh. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
typedef unsigned int uint;
typedef unsigned long ulong;
#define __init
#define __exit
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, v) ((x) = (v))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))
#define BUILD_BUG_ON(x)
#define module_param(a, b, c)
#define MODULE_PARM_DESC(a, b)
#define MODULE_LICENSE(a)
#define module_init(f) static int (*load)(void) = f;
#define module_exit(f) static void (*unload)(void) = f;
#define min(a, b) ((a) < (b) ? (a) : (b))
#define clamp(v, low, high) ((v) < (low) ? (low) : (v) > (high) ? (high) : (v))
#define ENODEV 19
#define BRK64_OPCODE_KPROBES 0xd4200080
#define DEFINE_RAW_SPINLOCK(x) int x
#define raw_spin_lock_irqsave(l, f) ((void)(l), (f) = 0)
#define raw_spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))

struct pt_regs { unsigned long regs[31]; };
struct kprobe { const char *symbol_name; };
struct kretprobe_instance { void *data; };
struct kretprobe {
	struct kprobe kp;
	int (*entry_handler)(struct kretprobe_instance *, struct pt_regs *), (*handler)(struct kretprobe_instance *, struct pt_regs *);
	size_t data_size;
	int maxactive;
};

enum { FORMAT_DOVI = 0, FORMAT_HDR10 = 1, IN_MODE_OTT = 0, V_PRIORITY = 0, NUM_IPCORE1 = 2, NUM_IPCORE2 = 1 };
struct dm_lut_ipcore { u32 tm_lut_i[256], tm_lut_s[256], sm_lut_i[256], sm_lut_s[256], g_2_l[256]; };
struct dm_reg_ipcore3 { u32 before[24], rgb2yuv_off1, rgb2yuv_off2; };
struct private_info_s { int valid, src_format, input_mode; };
struct m_dovi_setting_s {
	int num_input, pri_input, dst_format, use_ll_flag, dovi_ll_enable, set_priority;
	struct private_info_s input[NUM_IPCORE1 + NUM_IPCORE2];
	struct { struct dm_lut_ipcore dm_lut; } core1[NUM_IPCORE1];
	struct dm_reg_ipcore3 dm_reg3;
	struct dm_lut_ipcore dm_lut2;
};

static int probes;
static int register_kretprobe(struct kretprobe *p) { (void)p; probes++; return 0; }
static void unregister_kretprobe(struct kretprobe *p) { (void)p; probes--; }
static unsigned long kallsyms_lookup_name(const char *n) { (void)n; return 1; }
static const u32 start_of_library[] = {
	0xf800865e, 0xa9ba7bfd, 0xa9016ffc, 0xa90267fa, 0xa9035ff8, 0xa90457f6, 0xa9054ff4,
	0x910003fd, 0xd10883ff, 0xaa0003f6, 0xd102a3b3, 0, 0xa93effbf, 0xa93dffbf };
static long probe_kernel_read(void *to, const void *from, size_t n) { (void)from; memcpy(to, start_of_library, n); return 0; }

#include "../src/dvblack/dv_black.h"
#include "helper.inc"

static int failed;
static void check(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL: %s\n", what);
		failed = 1;
	}
}

static void fill(u32 *lut, u32 v)
{
	for (int i = 0; i < 256; i++)
		lut[i] = v << 15 | v;
}

static struct m_dovi_setting_s s;	/* what the driver hands to the library, frame after frame */
static struct dm_lut_ipcore in_use;	/* the menu curve the driver loaded last */
static bool driver_const;
static u32 found_menu, found_video;	/* what the library finds of its own work when it runs */
static int returned;

/* One frame. menu, video: the value the library puts in every sample of that curve, 0 to leave the curve as it is. */
static void frame(u32 menu, u32 video, int flag)
{
	void *data = 0;
	struct kretprobe_instance ri = { &data };
	struct pt_regs r = { { (unsigned long)&s } };

	library_probe.entry_handler(&ri, &r);
	found_menu = s.dm_lut2.tm_lut_i[7] & 0x7fff;
	found_video = s.core1[0].dm_lut.tm_lut_i[7] & 0x7fff;
	if (menu)
		fill(s.dm_lut2.tm_lut_i, menu);
	for (int i = 0; video && i < NUM_IPCORE1; i++)
		fill(s.core1[i].dm_lut.tm_lut_i, video + i * 1000);
	r.regs[0] = (unsigned long)(long)flag;
	library_probe.handler(&ri, &r);
	returned = (int)r.regs[0];
	if (returned < 0)
		return;
	if (returned & CONST_TC2)
		driver_const = true;
	else if (returned & CHANGE_TC2)
		driver_const = false;
	if (driver_const)
		s.dm_lut2 = in_use;
	in_use = s.dm_lut2;
}

static u32 at(const struct dm_lut_ipcore *l) { return l->tm_lut_i[7] & 0x7fff; }

/* A display-led Dolby Vision film on the first input. */
static void start(void)
{
	if (probes)
		unload();
	memset(&s, 0, sizeof(s));
	memset(&in_use, 0, sizeof(in_use));
	memset(&own, 0, sizeof(own));
	s.num_input = 3;
	s.input[0].valid = s.input[2].valid = 1;
	s.dm_reg3.rgb2yuv_off1 = s.dm_reg3.rgb2yuv_off2 = 0x800;
	seen = 0;
	enabled = true;
	active = menu_const = driver_const = false;
	kept_other = done = 0;
	check(!load() && probes == 1, "the helper loads");
	frame(100, 500, CHANGE_TC | CHANGE_TC2);
	check(at(&s.core1[0].dm_lut) == 503 && at(&s.dm_lut2) == 103 && s.dm_reg3.rgb2yuv_off1 == 0x802, "a film is corrected");
}

int main(void)
{
	static struct m_dovi_setting_s before;

	/* A film: corrected once, however long it plays, and the library finds its own curves. */
	start();
	for (int i = 0; i < 1000; i++) {
		frame(0, 0, 0);
		check(found_menu == 100 && found_video == 500, "the library finds its own curves");
		check(at(&s.core1[0].dm_lut) == 503 && at(&s.dm_lut2) == 103, "the correction doesn't add up");
		check(returned == 0, "nothing is loaded again without need");
	}
	/* The menu layer stands still: the driver keeps the curve it has, and the library still finds its own. */
	for (int i = 0; i < 3; i++) {
		frame(0, 0, CONST_TC2);
		check(at(&in_use) == 103, "the menu keeps its corrected curve");
	}
	check(found_menu == 100, "the library finds its own menu curve after the driver put its last one there");
	frame(120, 0, CHANGE_TC2);
	check(at(&in_use) == 123, "a new menu curve is corrected");

	/* The menu curve changes while nothing is corrected, and stands still when the correction comes back. */
	for (int how = 0; how < 4; how++) {
		static const char *const what[] = {
			"menu curve from before the option was off", "menu curve from before player-led output",
			"menu curve from before another format", "menu curve from before the library failed" };
		start();
		if (how == 0)
			enabled = false;
		if (how == 1)
			s.dovi_ll_enable = 1;
		if (how == 2)
			s.input[0].src_format = FORMAT_HDR10;
		frame(200, 0, how == 3 ? -1 : CHANGE_TC2);
		check(at(&s.dm_lut2) == 200, "not corrected meanwhile");
		enabled = true;
		s.dovi_ll_enable = 0;
		s.input[0].src_format = FORMAT_DOVI;
		frame(0, 0, CONST_TC2);
		check(at(&s.core1[0].dm_lut) == 503, "the film is corrected again");
		frame(0, 0, CONST_TC2);
		check(found_menu == 200, what[how]);
	}

	/* Two videos: the driver gives each its own curves, so nothing is corrected, whichever is Dolby Vision. */
	for (int pri = 0; pri < 2; pri++) {
		start();
		s.pri_input = pri;
		s.input[0].valid = s.input[1].valid = 1;
		s.input[!pri].src_format = FORMAT_HDR10;
		kept_other = 0;
		frame(100, 500, CHANGE_TC2);
		check(returned & CHANGE_TC, "the driver is told to load the library's curves");
		before = s;
		frame(0, 0, 0);
		check(!memcmp(&s, &before, sizeof(s)) && at(&s.core1[0].dm_lut) == 500 && at(&s.core1[1].dm_lut) == 1500 &&
		      at(&s.dm_lut2) == 100 && s.dm_reg3.rgb2yuv_off1 == 0x800, "two videos are left alone");
		check(!active && kept_other == 2, "two videos are counted as not corrected");
		/* One is closed: the driver uses the first curves for the other, whichever it is. */
		s.input[!pri].valid = 0;
		frame(0, 0, 0);
		check(active && at(&s.core1[0].dm_lut) == 503 && at(&s.core1[1].dm_lut) == 1500, "the film left is corrected");
	}

	/* The option off, or the helper gone: everything as the library made it. */
	start();
	enabled = false;
	frame(0, 0, 0);
	check((returned & CHANGE_TC) && at(&s.core1[0].dm_lut) == 500 && at(&s.dm_lut2) == 100, "the option takes the correction away");
	start();
	unload();
	check(!probes && at(&s.core1[0].dm_lut) == 500 && at(&s.dm_lut2) == 100 && s.dm_reg3.rgb2yuv_off1 == 0x800,
	      "unloading gives the curves back");
	if (!failed)
		puts("PASS: the brightness helper keeps the library's own curves apart and leaves two videos alone");
	return failed;
}
