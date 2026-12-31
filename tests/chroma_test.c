// SPDX-License-Identifier: GPL-2.0-or-later
/* The chroma helper's code (helper.inc, without its includes) with stand-ins for the kernel: which requests it takes,
 * what it attaches to for them, and which frames skip the deinterlacer.
 *
 * usage: test */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint16_t __le16;
typedef uint32_t u32;
typedef unsigned long long u64;	/* as in the kernel */
#define __init
#define __exit
#define __user
#define le16_to_cpu(x) (x)
#define module_param(name, type, mode)
#define module_init(fn) static int (*const start)(void) __attribute__((unused)) = fn
#define module_exit(fn) static void (*const stop)(void) __attribute__((unused)) = fn
#define MODULE_LICENSE(text)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define READ_ONCE(x) (x)
#define WRITE_ONCE(x, value) ((x) = (value))
#define BUILD_BUG_ON(x) ((void)0)
#define HZ 250
#define DEFINE_MUTEX(name) int name
#define mutex_lock(l) assert(!(*(l))++)
#define mutex_unlock(l) assert((*(l))-- == 1)
#define DEFINE_RATELIMIT_STATE(name, interval, burst) int name = burst
#define __ratelimit(state) (*(state) > 0)

/* the driver's values */
#define VIDTYPE_INTERLACE_TOP 0x1
#define VIDTYPE_INTERLACE_BOTTOM 0x3
#define VIDTYPE_TYPEMASK 0x7
#define VIDTYPE_MVC 0x10
#define VIDTYPE_SEC_MD 0x40
#define VIDTYPE_VIU_422 0x800
#define VIDTYPE_VIU_FIELD 0x1000
#define VIDTYPE_VIU_444 0x4000
#define VIDTYPE_VIU_NV21 0x8000
#define VIDTYPE_PRE_INTERLACE 0x40000
#define VIDTYPE_COMPRESS 0x100000
#define VIDTYPE_SCATTER 0x400000
#define VIDTYPE_RGB_444 0x20000000
#define VIDTYPE_V4L_EOS 0x80000000
#define VFRAME_FLAG_VIDEO_DRM 0x4000
#define VFRAME_FLAG_VIDEO_SECURE 0x20000
struct vframe_s { u32 type, flag, width, height, compWidth, compHeight, bitdepth; };

struct file { int unused; };
struct inode;
struct module;
struct pt_regs { unsigned long long regs[31]; };
struct kprobe {
	const char *symbol_name;
	void *addr;
	unsigned int offset, flags;
	int (*pre_handler)(struct kprobe *kp, struct pt_regs *r);
};
static struct kprobe *attached[5];
static int attached_n;
static int register_kprobes(struct kprobe **p, int n)
{
	assert(!attached_n && n > 0 && n <= 5);
	memcpy(attached, p, n * sizeof(*p));
	attached_n = n;
	return 0;
}
static void unregister_kprobes(struct kprobe **p, int n)
{
	(void)p;
	assert(n == attached_n);
	attached_n = 0;
}
struct file_operations {
	struct module *owner;
	ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
	int (*release)(struct inode *, struct file *);
};
struct miscdevice { int minor; const char *name; const struct file_operations *fops; int mode; };
#define THIS_MODULE NULL
#define MISC_DYNAMIC_MINOR 255
static int misc_register(struct miscdevice *d) { (void)d; return 0; }
static void misc_deregister(struct miscdevice *d) { (void)d; }
static int copy_from_user(void *to, const void *from, size_t n) { memcpy(to, from, n); return 0; }
static long probe_kernel_read(void *to, const void *from, size_t n) { memcpy(to, from, n); return 0; }
static u32 driver[5][0x140];
static unsigned long register_code(const char *name);
static unsigned long kallsyms_lookup_name(const char *name)
{
	static const char *const names[] = { "vd1_set_dcu", "vdx_set_dcu", "dim_polic_is_bypass", "am_set_regmap", "cm_latch_process" };
	int i;

	if (!strncmp(name, "VSYNC_", 6))
		return register_code(name);
	for (i = 0; strcmp(name, names[i]); i++)
		assert(i < 4);
	return (unsigned long)driver[i];
}
#define pr_warn(text) ((void)0)

/* the picture tables and the register the filter is in */
enum { REG_TYPE_VCBUS = 10, REG_TYPE_OFFSET_VCBUS };
#define am_reg_size 900
struct am_reg_s { unsigned int type, addr, mask, val; };
struct am_regs_s { unsigned int length; struct am_reg_s am_reg[am_reg_size]; };
static u32 filter;
static int filter_writes, naps;
static bool in_picture, pictures_run = true;
static u32 VSYNC_RD_MPEG_REG(u32 adr) { assert(in_picture && adr == 0x5077); return filter; }
static int VSYNC_WR_MPEG_REG(u32 adr, u32 val) { assert(in_picture && adr == 0x5077); filter = val; filter_writes++; return 0; }
static bool has_registers = true;
static unsigned long register_code(const char *name)
{
	return !has_registers ? 0 : !strcmp(name, "VSYNC_RD_MPEG_REG") ? (uintptr_t)VSYNC_RD_MPEG_REG : (uintptr_t)VSYNC_WR_MPEG_REG;
}
static void picture(struct am_regs_s *table);
static void msleep(int ms) { naps++; assert(ms <= 20 && naps <= 100); if (pictures_run) picture(NULL); }

#include "helper.inc"

#define NONE 255
static struct file player, other;

static int ask(struct file *who, int loc, int flags, int w, int h)
{
	struct request q = { 1, loc, flags, 0, w, h };
	ssize_t got = ops.write(who, (const char *)&q, sizeof(q), NULL);

	assert(got == sizeof(q) || (got < 0 && !(who == &player && session)));
	return got < 0 ? got : 0;
}
static void done(void)
{
	ops.release(NULL, &player);
	assert(!session && !attached_n);
}
/* Does this frame skip the deinterlacer? */
static bool skips(u32 type, u32 flag, u32 w, u32 h)
{
	struct vframe_s vf = { .type = type, .flag = flag };
	struct pt_regs r = { .regs = { [9] = 0x40 } };
	unsigned long before = bypass_hits;

	if (type & VIDTYPE_COMPRESS) {
		vf.compWidth = w, vf.compHeight = h;
		vf.width = w / 2, vf.height = h / 2;
	} else {
		vf.width = w, vf.height = h;
	}
	r.regs[20] = (uintptr_t)&vf;
	assert(!before_di(NULL, &r));
	assert(r.regs[9] == 0x40 || r.regs[9] == 0x41);
	assert(bypass_hits - before == (r.regs[9] & 1));
	return r.regs[9] & 1;
}
#define H264 (VIDTYPE_VIU_NV21 | VIDTYPE_VIU_FIELD)
#define PACKED (VIDTYPE_COMPRESS | VIDTYPE_SCATTER | VIDTYPE_VIU_FIELD)

/* The driver's picture interrupt, with the table Fire OS has handed over, if any. */
static bool probed(int (*handler)(struct kprobe *, struct pt_regs *), struct pt_regs *r)
{
	int i;

	for (i = 0; i < attached_n; i++)
		if (attached[i]->pre_handler == handler)
			return !handler(attached[i], r);
	return false;
}
static void picture(struct am_regs_s *table)
{
	struct pt_regs r = { .regs = { 0 } };
	unsigned int i;

	in_picture = true;
	probed(before_picture, &r);
	if (table) {
		r.regs[20] = (uintptr_t)table;
		probed(before_table, &r);
		for (i = 0; i < table->length; i++)
			if (table->am_reg[i].type == REG_TYPE_VCBUS && table->am_reg[i].addr == 0x5077)
				filter = (filter & ~table->am_reg[i].mask) | (table->am_reg[i].val & table->am_reg[i].mask);
	}
	in_picture = false;
}
/* As in pq.db: the register's value sits among many others, with this mask. */
static void load(u32 value)
{
	static struct am_regs_s table;
	int i;

	table.length = 213;
	for (i = 0; i < 213; i++)
		table.am_reg[i] = (struct am_reg_s){ REG_TYPE_VCBUS, 0x5000 + i, 0xffffffff, 0x20 };
	table.am_reg[0x77].mask = 0x7feeeff;
	table.am_reg[0x77].val = value;
	picture(&table);
	for (i = 0; i < 213; i++)
		assert(i == 0x77 || table.am_reg[i].val == 0x20);	/* nothing else changes */
}
#define UHD_TABLE 0x29
#define HD_TABLE 0x09

static void test_filter(void)
{
	struct am_regs_s odd = { .length = 3, .am_reg = { { REG_TYPE_OFFSET_VCBUS, 0x5077, ~0u, 0x20 },
		{ REG_TYPE_VCBUS, 0x5077, 0xf, 0x20 }, { REG_TYPE_VCBUS, 0x5078, ~0u, 0x20 } } };
	struct pt_regs r = { .regs = { [20] = (uintptr_t)&odd } };
	unsigned int i;

	/* Not without its option, not without being asked, not for 1080p. The other options don't change. */
	options = SIT | SKIP | SKIP_HD;
	assert(ask(&player, NONE, FILTER, 3840, 2160) == -EOPNOTSUPP);
	assert(!ask(&player, 2, SKIP | FILTER, 3840, 2160));
	assert(attached_n == 2), filter = HD_TABLE, load(UHD_TABLE), picture(NULL);
	assert(filter == UHD_TABLE), done();
	options = FILTER;
	assert(ask(&player, 2, SKIP, 3840, 2160) == -EOPNOTSUPP);
	assert(ask(&player, NONE, SKIP | FILTER, 1920, 1080) == -EINVAL);
	assert(ask(&player, NONE, FILTER, 1920, 1080) == -EINVAL);
	assert(ask(&player, NONE, 8, 3840, 2160) == -EINVAL && ask(&player, NONE, 32 | FILTER, 3840, 2160) == -EINVAL);

	/* Any color position, HDR10 or Dolby Vision, alone and with the others. */
	for (i = 0; i <= 6; i++)
		assert(!ask(&player, i == 6 ? NONE : (int)i, FILTER, 3840, 2160)), assert(attached_n == 2), done();
	options = SIT | SKIP | SKIP_HD | FILTER;
	assert(!ask(&player, 2, SKIP | FILTER, 3840, 2160)), assert(attached_n == 4), done();
	assert(!ask(&player, 2, EL | FILTER, 3840, 2160)), assert(attached_n == 4), done();
	options = FILTER;

	/* A film: Fire OS loads the 4K table after the start, and its table for menus after the end. */
	filter = HD_TABLE, filter_writes = naps = 0;
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	picture(NULL), assert(filter == HD_TABLE);
	load(UHD_TABLE), assert(filter == HD_TABLE && filter_hits);
	for (i = 0; i < 100; i++)
		picture(NULL);
	assert(filter == HD_TABLE && !filter_writes);
	done(), assert(filter == UHD_TABLE && filter_writes == 1 && naps == 1);
	picture(NULL), load(HD_TABLE), assert(filter == HD_TABLE);

	/* The table for menus comes before the end: nothing to give back. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	load(UHD_TABLE), load(HD_TABLE), assert(filter == HD_TABLE);
	filter_writes = naps = 0, done(), assert(filter == HD_TABLE && !filter_writes && !naps);

	/* A second film without a new table, and one that ends with the 4K table still in place. */
	load(UHD_TABLE), assert(filter == UHD_TABLE);
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	picture(NULL), assert(filter == HD_TABLE);
	picture(NULL), assert(filter == HD_TABLE && filter_writes == 1);
	load(UHD_TABLE), assert(filter == HD_TABLE);	/* the same table again */
	done(), assert(filter == UHD_TABLE);

	/* Other bits that a table changes stay as the table has them. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	load(0x2b), assert(filter == 0x0b);
	done(), assert(filter == 0x2b);

	/* Switched off in the driver while a film runs: given back at the next picture. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	picture(NULL), assert(filter == 0x0b);
	options = SKIP, picture(NULL), assert(filter == 0x2b);
	load(UHD_TABLE), assert(filter == UHD_TABLE), done();
	options = FILTER;

	/* No pictures at the end, the Cube may be asleep: the register is left alone, and the wait is short. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	picture(NULL), assert(filter == HD_TABLE);
	pictures_run = false, naps = 0, done(), assert(filter == HD_TABLE && naps == 20);
	pictures_run = true;
	assert(!ask(&player, NONE, FILTER, 3840, 2160)), picture(NULL);
	filter_writes = 0, done(), assert(filter == HD_TABLE && !filter_writes);	/* and nothing is owed from the last film */

	/* Entries that only look like it, and a broken length. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	before_table(NULL, &r);
	assert(odd.am_reg[0].val == 0x20 && odd.am_reg[1].val == 0x20 && odd.am_reg[2].val == 0x20);
	odd.length = ~0u, before_table(NULL, &r);
	done();
}

int main(void)
{
	static const struct { int w, h; bool ok; } sizes[] = {
		{ 1920, 1080, 1 }, { 1920, 1088, 1 }, { 1920, 800, 1 }, { 1440, 1080, 1 }, { 1916, 1036, 1 }, { 960, 1080, 1 },
		{ 1280, 720, 0 }, { 1280, 534, 0 }, { 720, 576, 0 }, { 1920, 238, 0 }, { 1920, 1090, 0 }, { 1922, 1080, 0 },
		{ 1919, 1080, 0 }, { 2560, 1440, 0 }, { 3198, 1600, 0 }, { 0, 1080, 0 },
	};
	unsigned int i, o;

	for (i = 0; i < ARRAY_SIZE(sites); i++) {
		memcpy((char *)driver[i] + sites[i].probe.offset - 4, sites[i].guard, sizeof(sites[i].guard));
		memcpy((char *)driver[i] + sites[i].save_offset, &sites[i].save_vf, 4);
	}
	options = SKIP;
	assert(!start());
	/* Another firmware: without the filter's code the other options still work, and nothing is left if it was alone. */
	for (i = 3; i < 5; i++) {
		driver[i][sites[i].probe.offset / 4] ^= 1;
		options = SIT | FILTER, assert(!start() && options == SIT);
		options = FILTER, assert(start() == -ENODEV);
		options = SKIP, assert(!start() && options == SKIP);
		driver[i][sites[i].probe.offset / 4] ^= 1;
	}
	has_registers = false, options = SKIP | FILTER, assert(!start() && options == SKIP);
	options = SKIP | FILTER, assert(ask(&player, 2, SKIP | FILTER, 3840, 2160) == -ENODEV && !attached_n);
	has_registers = true, assert(!start() && options == (SKIP | FILTER));
	driver[0][sites[0].probe.offset / 4] ^= 1;
	assert(start() == -ENODEV);
	driver[0][sites[0].probe.offset / 4] ^= 1;

	/* Each option allows its own size, whatever else is on. */
	for (o = 0; o < 16; o++) {
		if (o & 4)
			continue;
		options = o;
		assert(ask(&player, NONE, SKIP, 1920, 1080) == (o & 8 ? 0 : -EOPNOTSUPP));
		if (o & 8) {
			assert(attached_n == 1 && attached[0]->pre_handler == before_di);	/* and never the color position */
			assert(skips(H264, 0, 1920, 1080));
			assert(ask(&other, NONE, SKIP, 1920, 1080) == -EBUSY);
			options = o & ~8;	/* switched off in the driver while a film runs */
			assert(!skips(H264, 0, 1920, 1080));
			options = o;
			done();
		}
		assert(ask(&player, 2, SKIP, 3840, 2160) == (o & 3 ? 0 : -EOPNOTSUPP));
		if (o & 3) {
			assert(attached_n == (int)(o & 1) + !!(o & 2));
			assert(skips(PACKED, 0, 3840, 2160) == !!(o & 2));
			assert(!skips(H264, 0, 1920, 1080));
			done();
		}
	}

	options = SIT | SKIP | SKIP_HD;
	for (i = 0; i < ARRAY_SIZE(sizes); i++) {
		int got = ask(&player, 0, SKIP, sizes[i].w, sizes[i].h);

		if (got != (sizes[i].ok ? 0 : -EINVAL)) {
			printf("%dx%d: %d\n", sizes[i].w, sizes[i].h, got);
			return 1;
		}
		if (!got) {
			assert(skips(H264, 0, sizes[i].w, sizes[i].h));
			assert(!skips(H264, 0, sizes[i].w, sizes[i].h - 2));	/* another video */
			done();
		}
	}

	/* Only with vertically centered color, and nothing but the skip. */
	for (i = 0; i <= 6; i++)
		assert(ask(&player, i, SKIP, 1920, 1080) == (i > 1 ? -EINVAL : 0)), done();
	assert(ask(&player, 2, 0, 1920, 1080) == -EINVAL);
	assert(ask(&player, NONE, 0, 1920, 1080) == -EINVAL);
	assert(ask(&player, 2, EL, 1920, 1080) == -EINVAL);
	assert(ask(&player, 0, EL | SKIP, 1920, 1080) == -EINVAL);

	/* What has to keep the deinterlacer, or is not the player's video. */
	assert(!ask(&player, NONE, SKIP, 1920, 1080));
	assert(!skips(H264 | VIDTYPE_INTERLACE_TOP, 0, 1920, 1080));
	assert(!skips(H264 | VIDTYPE_INTERLACE_BOTTOM, 0, 1920, 1080));
	assert(!skips(H264 | VIDTYPE_PRE_INTERLACE, 0, 1920, 1080));
	assert(!skips(H264 | VIDTYPE_MVC, 0, 1920, 1080));
	assert(!skips(PACKED, 0, 1920, 1080));	/* HEVC, VP9, AV1 */
	assert(!skips(H264, VFRAME_FLAG_VIDEO_DRM, 1920, 1080));
	assert(!skips(H264, VFRAME_FLAG_VIDEO_SECURE, 1920, 1080));
	assert(!skips(H264, 0, 1280, 720));
	assert(skips(H264, 0, 1920, 1080));
	done();

	/* A half-size second layer of a 4K film is compressed 1080p: still accepted. */
	assert(!ask(&player, 2, EL, 3840, 2160));
	{
		struct vframe_s vf = { .type = PACKED, .compWidth = 1920, .compHeight = 1080 };
		struct request q = { 1, 2, EL, 0, 3840, 2160 };
		bool half;

		assert(match(&vf, &q, true, &half) && half);
	}
	done();
	test_filter();
	puts("PASS: the color noise filter is off for the player's 4K video only, and comes back after it");
	puts("PASS: the chroma helper takes 1080p only for progressive, uncompressed frames, and leaves 4K as it was");
	return 0;
}
