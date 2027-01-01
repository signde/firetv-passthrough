// SPDX-License-Identifier: GPL-2.0-or-later
/* The chroma helper's code (helper.inc, without its includes) with stand-ins for the kernel: which requests it takes,
 * what it attaches to for them, and which frames skip the deinterlacer.
 *
 * usage: test */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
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
static void step(void);	/* a point where another CPU can come in between */
#define READ_ONCE(x) ({ __typeof__(x) value_ = (x); step(); value_; })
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
static int attached_n, register_fails;	/* the how manieth call fails */
static _Thread_local bool in_probe;
static atomic_bool probe_runs, other_waits;
static int register_kprobes(struct kprobe **p, int n)
{
	int i, j;

	assert(!in_probe && n > 0 && attached_n + n <= 5);
	if (register_fails && !--register_fails)
		return -ENOMEM;
	for (i = 0; i < n; i++) {
		for (j = 0; j < attached_n; j++)
			assert(attached[j] != p[i]);
		assert(!p[i]->addr && !p[i]->flags);
		attached[attached_n++] = p[i];
	}
	return 0;
}
/* Waits for probes that still run, and can't be called from one. */
static void unregister_kprobes(struct kprobe **p, int n)
{
	int i, j;

	assert(!in_probe && n > 0);
	while (probe_runs) {
		other_waits = true;
		sched_yield();
	}
	for (i = 0; i < n; i++) {
		for (j = 0; j < attached_n && attached[j] != p[i]; j++)
			;
		assert(j < attached_n);
		attached[j] = attached[--attached_n];
		p[i]->flags = 1;
	}
}

/* A lock that a probe may take: held for a moment only, and not with the mutex or a wait inside. */
typedef pthread_mutex_t spinlock_t;
#define DEFINE_SPINLOCK(name) spinlock_t name = PTHREAD_MUTEX_INITIALIZER
static _Thread_local int spinning;
static void spin_lock(spinlock_t *l)
{
	assert(!spinning);
	while (pthread_mutex_trylock(l)) {
		other_waits = true;
		sched_yield();
	}
	spinning = 1;
}
static void spin_unlock(spinlock_t *l) { assert(spinning == 1); spinning = 0; pthread_mutex_unlock(l); }
#define spin_lock_irqsave(l, irq) ((irq) = 1, spin_lock(l))
#define spin_unlock_irqrestore(l, irq) ((void)(irq), spin_unlock(l))

/* Work runs a moment after the interrupt that has asked for it. */
struct work_struct { void (*run)(struct work_struct *); bool pending; };
#define DECLARE_WORK(name, fn) struct work_struct name = { .run = fn }
static struct work_struct *queued;
static void schedule_work(struct work_struct *w) { queued = w; w->pending = true; }
static void cancel_work_sync(struct work_struct *w) { assert(!in_probe); w->pending = false; }

static int module_refs;		/* without the open file's own */
#define __module_get(module) ((void)module_refs++)
#define module_put(module) assert(--module_refs >= 0)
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
static int filter_writes;
static bool in_picture;		/* otherwise the video hardware may be off */
static u32 VSYNC_RD_MPEG_REG(u32 adr)
{
	u32 value = filter;

	assert(in_picture && in_probe && adr == 0x5077);
	step();
	return value;
}
static int VSYNC_WR_MPEG_REG(u32 adr, u32 val)
{
	assert(in_picture && in_probe && adr == 0x5077);
	step();
	filter = val;
	filter_writes++;
	step();
	return 0;
}
static bool has_registers = true;
static unsigned long register_code(const char *name)
{
	return !has_registers ? 0 : !strcmp(name, "VSYNC_RD_MPEG_REG") ? (uintptr_t)VSYNC_RD_MPEG_REG : (uintptr_t)VSYNC_WR_MPEG_REG;
}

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
	/* Only the two probes that give the filter back may stay, and only until they have. */
	assert(!session && attached_n == (filter_owed ? 2 : 0) && module_refs == filter_owed);
}

/* Another CPU does something while a probe is at its nth step. It goes on once that is finished or waits for the probe. */
static void (*other_cpu)(void);
static int other_at, steps;
static pthread_t other_thread;
static atomic_bool other_runs, other_finished;
static void *other_main(void *unused)
{
	other_cpu();
	other_finished = true;
	return unused;
}
static void step(void)
{
	if (!in_probe || !other_at || ++steps != other_at)
		return;
	other_waits = other_finished = false;
	other_runs = true;
	assert(!pthread_create(&other_thread, NULL, other_main, NULL));
	while (!other_waits && !other_finished)
		sched_yield();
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
	int i, ret;

	for (i = 0; i < attached_n; i++) {
		if (attached[i]->pre_handler != handler)
			continue;
		in_probe = probe_runs = true;
		ret = handler(attached[i], r);
		in_probe = probe_runs = false;
		assert(!spinning);
		return !ret;
	}
	return false;
}
static void work(void)
{
	struct work_struct *w = queued;

	if (w && w->pending)
		w->pending = false, w->run(w);
}
static bool work_waits;
static void picture(struct am_regs_s *table)
{
	struct pt_regs r = { .regs = { 0 } };
	unsigned int i;

	steps = 0;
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
	if (other_runs)
		pthread_join(other_thread, NULL), other_runs = false;
	if (!work_waits)
		work();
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
/* Nothing of the helper is left in the driver, and it could be unloaded. */
static bool gone(void) { return !attached_n && !module_refs && !filter_owed; }

static void test_filter(void)
{
	struct am_regs_s odd = { .length = 3, .am_reg = { { REG_TYPE_OFFSET_VCBUS, 0x5077, ~0u, 0x20 },
		{ REG_TYPE_VCBUS, 0x5077, 0xf, 0x20 }, { REG_TYPE_VCBUS, 0x5078, ~0u, 0x20 } } };
	struct pt_regs r = { .regs = { [20] = (uintptr_t)&odd } };
	unsigned long hits;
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
	filter = HD_TABLE, filter_writes = 0;
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	picture(NULL), assert(filter == HD_TABLE);
	load(UHD_TABLE), assert(filter == HD_TABLE && filter_hits);
	for (i = 0; i < 100; i++)
		picture(NULL);
	assert(filter == HD_TABLE && !filter_writes);
	done(), picture(NULL), assert(filter == UHD_TABLE && filter_writes == 1 && gone());
	picture(NULL), load(HD_TABLE), assert(filter == HD_TABLE);

	/* The table for menus comes before the end: nothing to give back. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	load(UHD_TABLE), load(HD_TABLE), assert(filter == HD_TABLE);
	filter_writes = 0, done(), assert(gone()), picture(NULL), assert(filter == HD_TABLE && !filter_writes);

	/* A second film without a new table, and one that ends with the 4K table still in place. */
	load(UHD_TABLE), assert(filter == UHD_TABLE);
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	hits = filter_hits, picture(NULL), assert(filter == HD_TABLE && filter_hits == hits + 1);
	picture(NULL), assert(filter == HD_TABLE && filter_writes == 1 && filter_hits == hits + 1);
	load(UHD_TABLE), assert(filter == HD_TABLE && filter_hits == hits + 2);	/* the same table again */
	done(), picture(NULL), assert(filter == UHD_TABLE && gone());

	/* Other bits that a table changes stay as the table has them. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	load(0x2b), assert(filter == 0x0b);
	done(), picture(NULL), assert(filter == 0x2b && gone());

	/* Switched off in the driver while a film runs: given back at the next picture. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	picture(NULL), assert(filter == 0x0b);
	options = SKIP, picture(NULL), assert(filter == 0x2b);
	load(UHD_TABLE), assert(filter == UHD_TABLE && attached_n == 2);
	options = FILTER, picture(NULL), assert(filter == HD_TABLE);	/* and on again */
	options = SKIP, picture(NULL), done(), assert(filter == UHD_TABLE && gone());
	options = FILTER;

	/* Entries that only look like it, and a broken length. */
	assert(!ask(&player, NONE, FILTER, 3840, 2160));
	before_table(NULL, &r);
	assert(odd.am_reg[0].val == 0x20 && odd.am_reg[1].val == 0x20 && odd.am_reg[2].val == 0x20);
	odd.length = ~0u, before_table(NULL, &r);
	done();
}

static void film(int flags) { assert(!ask(&player, flags & FILTER ? NONE : 2, flags, 3840, 2160)); }
/* A film with the filter off has ended, and no picture has come since: the register is left alone, without waiting. */
static void ended(void)
{
	options = SIT | SKIP | FILTER;
	filter = UHD_TABLE;
	film(FILTER), picture(NULL), assert(filter == HD_TABLE);
	filter_writes = 0, done();
	assert(filter == HD_TABLE && !filter_writes && filter_owed && attached_n == 2 && module_refs == 1);
}

static void test_filter_later(void)
{
	int i;

	/* Another app's 4K video, much later, without a new table: its first picture gives the bit back. */
	ended();
	for (i = 0; i < 120; i++)
		picture(NULL), assert(filter == UHD_TABLE && filter_writes == 1 && gone());

	/* With a new table Fire OS's own value counts, whatever it is. */
	ended(), load(HD_TABLE), assert(filter == HD_TABLE && gone());
	ended(), load(UHD_TABLE), assert(filter == UHD_TABLE && gone());
	ended(), load(0x0b), picture(NULL), assert(filter == 0x0b && gone());

	/* The player comes back: it stays off, and the debt is the same one. */
	ended(), film(FILTER), assert(attached_n == 2 && module_refs == 1);
	picture(NULL), assert(filter == HD_TABLE && !filter_writes);
	done(), picture(NULL), assert(filter == UHD_TABLE && filter_writes == 1 && gone());

	/* A player that asks for something else gets its video with the filter, and keeps its own probes. */
	ended(), film(SKIP), assert(attached_n == 4);
	picture(NULL), assert(filter == UHD_TABLE && attached_n == 2 && !module_refs);
	picture(NULL), done(), assert(gone());

	/* The option is off by then. */
	ended(), options = SIT | SKIP, film(SKIP | FILTER), picture(NULL);
	assert(filter == UHD_TABLE), done(), assert(gone());

	/* A request that is refused or fails in between changes nothing. */
	ended(), starts = 0;
	assert(ask(&player, NONE, FILTER, 3840, 2160) == -EAGAIN);
	starts = 10, options = 0;
	assert(ask(&player, NONE, FILTER, 3840, 2160) == -EOPNOTSUPP);
	options = SIT | SKIP | FILTER, register_fails = 1;
	assert(ask(&player, 2, SKIP | FILTER, 3840, 2160) == -ENOMEM && filter_owed && attached_n == 2 && module_refs == 1);
	picture(NULL), assert(filter == UHD_TABLE && gone());
	for (i = 1; i <= 2; i++) {	/* without an older debt nothing stays */
		register_fails = i;
		assert(ask(&player, 2, SKIP | FILTER, 3840, 2160) == -ENOMEM && !session && gone());
	}
	assert(!register_fails), film(FILTER), done(), assert(gone());

	/* The next film starts before the probes are taken out: they stay for it. */
	ended(), work_waits = true, picture(NULL), assert(filter == UHD_TABLE && attached_n == 2);
	film(FILTER), work(), assert(attached_n == 2 && module_refs == 1);
	picture(NULL), assert(filter == HD_TABLE), done(), picture(NULL), work(), assert(filter == UHD_TABLE && gone());

	/* Unloaded with that work still waiting. */
	film(FILTER), picture(NULL), load(HD_TABLE), picture(NULL);
	queued->pending = true, done(), assert(gone());
	stop(), assert(!queued->pending), assert(!start());
	work_waits = false;
}

/* The player closes between the two probes in the last picture interrupt.
 * Fire OS supplies the final value, so cleanup must not need another picture. */
static void test_close_before_table(u32 value)
{
	struct am_regs_s table = { .length = 1, .am_reg = { { REG_TYPE_VCBUS, DB_FLT_CTRL, ~0u, value } } };
	struct pt_regs r = { .regs = { 0 } };

	options = FILTER;
	filter = UHD_TABLE;
	film(FILTER);
	in_picture = true;
	assert(probed(before_picture, &r) && filter_owed);
	done();
	r.regs[20] = (uintptr_t)&table;
	assert(probed(before_table, &r));
	filter = table.am_reg[0].val;
	in_picture = false;
	work();
	assert(filter == value && gone());
}

static void close_it(void) { ops.release(NULL, &player); }
static void open_it(void) { film(FILTER); }
static void open_other(void) { film(SKIP); }
/* A session ends or starts on another CPU while a probe is at work, at each of the probe's steps. */
static void test_filter_overlap(void)
{
	enum { PICTURE, SAME_TABLE, NEW_TABLE, CASES };
	int at, table, seen[CASES] = { 0 };

	options = SIT | SKIP | FILTER;
	for (table = 0; table < CASES; table++) {
		for (at = 1; at < 12; at++) {
			/* It ends while the first picture or the table switches the filter off. */
			filter = table == NEW_TABLE ? HD_TABLE : UHD_TABLE, film(FILTER);
			other_cpu = close_it, other_at = at;
			if (table)
				load(UHD_TABLE);
			else
				picture(NULL);
			seen[table] += steps >= at;
			other_at = 0;
			if (session)
				done();
			picture(NULL), assert(filter == UHD_TABLE && gone());

			/* It starts while an earlier one's debt is paid. */
			ended(), other_cpu = open_it, other_at = at;
			if (table)
				load(UHD_TABLE);
			else
				picture(NULL);
			other_at = 0;
			if (!session)
				open_it();
			picture(NULL), assert(filter == HD_TABLE && attached_n == 2);
			done(), picture(NULL), assert(filter == UHD_TABLE && gone());

			ended(), other_cpu = open_other, other_at = at;
			picture(NULL), other_at = 0;
			if (!session)
				open_other();
			picture(NULL), assert(filter == UHD_TABLE && attached_n == 2), done(), assert(gone());
		}
	}
	for (table = 0; table < CASES; table++)
		assert(seen[table] >= (table ? 5 : 4) && seen[table] < 11);	/* all steps were reached */
}

/* Anything in any order: after each picture the register is what Fire OS alone would have there, without the bit only
 * while a player that asked for it plays. */
static void test_filter_random(void)
{
	static const u32 tables[] = { UHD_TABLE, HD_TABLE, 0x2b, 0x0b };
	u32 alone = UHD_TABLE, seed = 1;
	int i, flags = 0, races = 0;
#define PICK(n) (((seed = seed * 1103515245 + 12345) >> 16) % (n))

	options = SIT | SKIP | FILTER;
	filter = alone;
	for (i = 0; i < 300000; i++) {
		work_waits = PICK(2);
		switch (PICK(8)) {
		case 0:
			if (session)
				done();
			break;
		case 1:
			if (!session) {
				flags = PICK(2) ? FILTER : PICK(2) ? SKIP : SKIP | FILTER;
				/* The filter alone, or together with probes that are removed first at the end. */
				if (flags != FILTER || PICK(2))
					assert(!ask(&player, 2, flags, 3840, 2160));
				else
					assert(ask(&player, NONE, flags, 3840, 2160) == (options & FILTER ? 0 : -EOPNOTSUPP));
			}
			break;
		case 2:
			options = SIT | SKIP | (PICK(3) ? FILTER : 0);
			break;
		case 3:
			work();
			break;
		default:
			if (session && !PICK(50))
				other_cpu = close_it, other_at = 1 + PICK(8), races++;
			if (PICK(3))
				picture(NULL);
			else
				load(alone = tables[PICK(4)]);
			if (!other_at)
				assert(filter == (session && (flags & options & FILTER) && attached_n >= 2 && filter_armed ?
						  alone & ~0x20 : alone));
			other_at = 0;
		}
		assert(!filter_owed || (filter_armed && module_refs == 1 && !(filter & 0x20) && (alone & 0x20)));
	}
	if (session)
		done();
	work_waits = false, picture(NULL), assert(filter == alone && gone() && races > 1000);
	options = FILTER;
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
	test_filter_later();
	test_close_before_table(UHD_TABLE);
	test_close_before_table(HD_TABLE);
	test_filter_overlap();
	test_filter_random();
	puts("PASS: the color noise filter is off for the player's 4K video only, and comes back after it");
	puts("PASS: it also comes back if no picture follows at the end, or if the session ends in the middle of a step");
	puts("PASS: the chroma helper takes 1080p only for progressive, uncompressed frames, and leaves 4K as it was");
	return 0;
}
