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
static struct kprobe *attached[3];
static int attached_n;
static int register_kprobes(struct kprobe **p, int n)
{
	assert(!attached_n && n > 0 && n <= 3);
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
static u32 driver[3][0x140];
static unsigned long kallsyms_lookup_name(const char *name)
{
	return (unsigned long)driver[!strcmp(name, "vd1_set_dcu") ? 0 : !strcmp(name, "vdx_set_dcu") ? 1 : 2];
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

int main(void)
{
	static const struct { int w, h; bool ok; } sizes[] = {
		{ 1920, 1080, 1 }, { 1920, 1088, 1 }, { 1920, 800, 1 }, { 1440, 1080, 1 }, { 1916, 1036, 1 }, { 960, 1080, 1 },
		{ 1280, 720, 0 }, { 1280, 534, 0 }, { 720, 576, 0 }, { 1920, 238, 0 }, { 1920, 1090, 0 }, { 1922, 1080, 0 },
		{ 1919, 1080, 0 }, { 2560, 1440, 0 }, { 3198, 1600, 0 }, { 0, 1080, 0 },
	};
	unsigned int i, o;

	for (i = 0; i < 3; i++) {
		memcpy((char *)driver[i] + sites[i].probe.offset - 4, sites[i].guard, sizeof(sites[i].guard));
		memcpy((char *)driver[i] + sites[i].save_offset, &sites[i].save_vf, 4);
	}
	assert(!start());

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
	puts("PASS: the chroma helper takes 1080p only for progressive, uncompressed frames, and leaves 4K as it was");
	return 0;
}
