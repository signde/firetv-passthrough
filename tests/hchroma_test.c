// SPDX-License-Identifier: GPL-2.0-or-later
/* The horizontal chroma helper's code (helper.inc, without its includes) with a model of the video driver: the machine code
 * around the write, and the registers at that moment.
 *
 * usage: test [NAME...]     without a name: all */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

struct pt_regs { u64 regs[31]; };
struct kprobe {
	const char *symbol_name;
	unsigned int offset;
	int (*pre_handler)(struct kprobe *kp, struct pt_regs *r);
};
static struct kprobe *attached;
static int attach_error;
static int register_kprobe(struct kprobe *p)
{
	assert(!attached);
	if (!attach_error)
		attached = p;
	return attach_error;
}
static void unregister_kprobe(struct kprobe *p) { assert(p == attached); attached = NULL; }

/* The function's code, only where the helper looks. Written out here on its own, from the disassembled kernel. */
static u32 driver[0x600 / 4];
static bool driver_missing;
static void reset_driver(void)
{
	memset(driver, 0, sizeof(driver));
	driver[0x494 / 4] = 0x52818229;	/* mov  w9, #0xc11 */
	driver[0x498 / 4] = 0x5280022a;	/* mov  w10, #0x11 */
	driver[0x49c / 4] = 0x7200001f;	/* tst  w0, #1 */
	driver[0x4a0 / 4] = 0x72a20629;	/* movk w9, #0x1031, lsl #16 */
	driver[0x4a4 / 4] = 0x72a2070a;	/* movk w10, #0x1038, lsl #16 */
	driver[0x4fc / 4] = 0xb9402f80;	/* ldr  w0, [x28, #44] */
	driver[0x500 / 4] = 0x2a1403e1;	/* mov  w1, w20 */
	driver[0x504 / 4] = 0x9b092368;	/* madd x8, x27, x9, x8 */
	driver[0x508 / 4] = 0xf9410108;	/* ldr  x8, [x8, #512] */
	driver[0x50c / 4] = 0xd63f0100;	/* blr  x8 */
	driver_missing = false;
}
static unsigned long kallsyms_lookup_name(const char *name)
{
	assert(!strcmp(name, "vd1_set_dcu"));
	return driver_missing ? 0 : (unsigned long)driver;
}
static long probe_kernel_read(void *to, const void *from, size_t n)
{
	assert((const char *)from >= (const char *)driver && (const char *)from + n <= (const char *)driver + sizeof(driver));
	memcpy(to, from, n);
	return 0;
}
static bool dolby_vision;
static bool is_amdv_on(void) { return dolby_vision; }

#include "helper.inc"

/* What the driver writes to the register, when it wanted to write value. Nothing else may change. */
static u32 written(u32 address, u32 value)
{
	struct pt_regs r, was;

	/* Between the two moves and the call, or the helper sees or changes the wrong registers. */
	assert(attached && !strcmp(attached->symbol_name, "vd1_set_dcu") && attached->offset > 0x500 && attached->offset <= 0x50c);
	memset(&r, 0xa5, sizeof(r));
	r.regs[0] = address;
	r.regs[1] = value;
	r.regs[20] = value;
	was = r;
	assert(!attached->pre_handler(attached, &r));
	was.regs[1] = r.regs[1];
	assert(!memcmp(&r, &was, sizeof(r)) && !(r.regs[1] >> 32));
	return r.regs[1];
}

static void test_blends(void)
{
	assert(written(0x484b, 0x10310c11) == 0x00310c11);
	assert(written(0x484b, 0x10310c10) == 0x00310c10);	/* 4:2:2 */
	assert(blended == 2 && dolby == 0);
}

/* The chroma helper has set the vertical position a moment before. That stays. */
static void test_vertical_position_stays(void)
{
	static const u32 values[] = { 0x10300011, 0x10310811, 0x10310e11, 0x10310a11 };

	for (size_t i = 0; i < ARRAY_SIZE(values); i++)
		assert(written(0x484b, values[i]) == values[i] - 0x10000000);
}

static void test_dolby_vision_stays(void)
{
	dolby_vision = true;
	assert(written(0x484b, 0x10310c11) == 0x10310c11);
	assert(written(0x484b, 0x10380011) == 0x10380011);
	assert(blended == 0 && dolby == 2);
	dolby_vision = false;
	assert(written(0x484b, 0x10310c11) == 0x00310c11);
}

static void test_other_values_stay(void)
{
	assert(written(0x484b, 0x10010c10) == 0x10010c10);	/* 4:4:4: the formatter is off */
	assert(written(0x484b, 0x10210c11) == 0x10210c11);
	assert(written(0x484b, 0x10110c11) == 0x10110c11);
	assert(written(0x484b, 0x00310c11) == 0x00310c11);
	assert(written(0x48cb, 0x10310c11) == 0x10310c11);	/* the second layer */
	assert(blended == 0 && dolby == 0);
}

static void test_off(void)
{
	enabled = false;
	assert(written(0x484b, 0x10310c11) == 0x10310c11);
	enabled = true;
	assert(written(0x484b, 0x10310c11) == 0x00310c11);
}

static void test_unknown_driver(void)
{
	static const u32 looked_at[] = { 0x494, 0x498, 0x49c, 0x4a0, 0x4a4, 0x4fc, 0x500, 0x504, 0x508, 0x50c };

	hchroma_exit();
	for (size_t i = 0; i < ARRAY_SIZE(looked_at); i++) {
		reset_driver();
		driver[looked_at[i] / 4] ^= 1;
		assert(hchroma_init() == -ENODEV && !attached);
	}
	reset_driver();
	driver_missing = true;
	assert(hchroma_init() == -ENODEV && !attached);
	reset_driver();
	attach_error = -EINVAL;
	assert(hchroma_init() == -EINVAL && !attached);
	attach_error = 0;
	assert(!hchroma_init());
}

static const struct { const char *name; void (*run)(void); } tests[] = {
	{ "blends", test_blends },
	{ "vertical_position_stays", test_vertical_position_stays },
	{ "dolby_vision_stays", test_dolby_vision_stays },
	{ "other_values_stay", test_other_values_stay },
	{ "off", test_off },
	{ "unknown_driver", test_unknown_driver },
};

int main(int argc, char **argv)
{
	int ran = 0;

	for (size_t i = 0; i < ARRAY_SIZE(tests); i++) {
		bool wanted = argc < 2;

		for (int n = 1; n < argc; n++)
			wanted |= !strcmp(argv[n], tests[i].name);
		if (!wanted)
			continue;
		enabled = true;
		dolby_vision = false;
		blended = dolby = 0;
		reset_driver();
		assert(!hchroma_init());
		tests[i].run();
		hchroma_exit();
		ran++;
		printf("ok %s\n", tests[i].name);
	}
	return !ran;
}
