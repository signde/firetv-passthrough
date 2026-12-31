// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle vertical 4:2:0 siting. Driver observations and patterns by en6ads.
 * Phase mapping follows v-lix / pannal linux-amlogic #39 and SamuriHL.
 * A player owns the request for the lifetime of its open file description.
 * No writes to dim_cfg or hardware registers from userspace.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>
#include <linux/ratelimit.h>
#include <linux/fs.h>
#include <linux/amlogic/media/vfm/vframe.h>

#define SIT 1
#define SKIP 2
#define EL 4
#define SKIP_HD 8 /* options only: allow SKIP for 1080p */
#define PHASE 0x10f00
#define EXCLUDED (VIDTYPE_TYPEMASK | VIDTYPE_MVC | VIDTYPE_VIU_422 | VIDTYPE_VIU_444 | \
		  VIDTYPE_RGB_444 | VIDTYPE_PRE_INTERLACE | VIDTYPE_SEC_MD | VIDTYPE_V4L_EOS)
struct request {
	u8 version, loc, flags, reserved;
	__le16 width, height;
};
static unsigned int options;
module_param(options, uint, 0600);
static DEFINE_MUTEX(lock);
static struct file *owner;
/* All players share one budget for installing probes. Invalid requests,
 * competing writes and session teardown never consume a start. */
static DEFINE_RATELIMIT_STATE(starts, 5 * HZ, 10);

static unsigned long vd1_hits, vd2_hits, bypass_hits;
module_param(vd1_hits, ulong, 0400);
module_param(vd2_hits, ulong, 0400);
module_param(bypass_hits, ulong, 0400);
static unsigned long long session;
module_param(session, ullong, 0400);

/* 1080p with its cropped and narrower sizes, but not 720p. */
static bool is_hd(const struct request *q)
{
	u32 w = le16_to_cpu(q->width), h = le16_to_cpu(q->height);

	return w > 0 && w <= 1920 && h <= 1088 && (w > 1280 || h > 720);
}

/* The option that has to be on before a player can skip the deinterlacer. */
static unsigned int skip_option(const struct request *q)
{
	return is_hd(q) ? SKIP_HD : SKIP;
}

static bool match(struct vframe_s *vf, struct request *q, bool el, bool *half)
{
	u32 type = READ_ONCE(vf->type), flag = READ_ONCE(vf->flag);
	u32 w = le16_to_cpu(q->width), h = le16_to_cpu(q->height);
	u32 x = type & VIDTYPE_COMPRESS ? vf->compWidth : vf->width;
	u32 y = type & VIDTYPE_COMPRESS ? vf->compHeight : vf->height;

	if ((type & EXCLUDED) || (flag & (VFRAME_FLAG_VIDEO_DRM | VFRAME_FLAG_VIDEO_SECURE)))
		return false;
	/* The deinterlacer is right for compressed 1080p (10-bit HEVC, VP9).
	 * Without it the video layer repeats the color sideways. */
	if ((type & VIDTYPE_COMPRESS) && is_hd(q))
		return false;
	*half = el && x * 2 == w && y * 2 == h;
	return *half || (x == w && y == h);
}

static int before_di(struct kprobe *kp, struct pt_regs *r)
{
	union { u64 word; struct request q; } s = { .word = READ_ONCE(session) };
	bool half;
	if (!(s.q.flags & SKIP) || !(READ_ONCE(options) & skip_option(&s.q)))
		return 0;
	/* dim_polic_is_bypass already established progressive input. Only
	 * change the local copy of bit 0 for this one decision (tbnz w9). */
	if (match((void *)r->regs[20], &s.q, false, &half)) {
		r->regs[9] |= 1;
		bypass_hits++;
	}
	return 0;
}

static int before_formatter(struct kprobe *kp, struct pt_regs *r)
{
	union { u64 word; struct request q; } s = { .word = READ_ONCE(session) };
	bool el = kp->offset == 0x4c0, half;
	u64 *value = &r->regs[el ? 1 : 20];
	struct vframe_s *vf = (void *)r->regs[el ? 23 : 22];

	if (!s.word || !(READ_ONCE(options) & SIT) || (el && !(s.q.flags & EL)))
		return 0;
	if (*value != 0x10310c11 || (el && r->regs[0] != 0x48cb) ||
	    !match(vf, &s.q, el, &half))
		return 0;
	if (s.q.loc == 2 || s.q.loc == 3)
		*value = (*value & ~PHASE) | (half ? 0x10e00 : 0);
	else if (s.q.loc == 4 || s.q.loc == 5)
		*value = (*value & ~PHASE) | (half ? 0x10a00 : 0x10800);
	else
		return 0;
	if (el)
		vd2_hits++;
	else
		vd1_hits++;
	return 0;
}

/* Also check the arguments saved by the prologue before following any
 * vframe pointer. No offsets or code bytes come from the caller. */
struct site {
	struct kprobe probe;
	u32 guard[5];
	u32 save_offset, save_vf;
};
static struct site sites[] = {
	{ { .symbol_name = "vd1_set_dcu", .offset = 0x4bc, .pre_handler = before_formatter },
	  { 0x12001c08, 0xf9400bf7, 0x7100b91f, 0x54000163, 0x340000ba }, 0x24, 0xaa0203f6 },
	{ { .symbol_name = "vdx_set_dcu", .offset = 0x4c0, .pre_handler = before_formatter },
	  { 0x2a1403e1, 0x9b092328, 0xf9410108, 0xd63f0100, 0xb94beb88 }, 0x24, 0xaa0203f7 },
	{ { .symbol_name = "dim_polic_is_bypass", .offset = 0x18c, .pre_handler = before_di },
	  { 0x39792129, 0x37000229, 0x37000248, 0x360ff6c8, 0xb94016c8 }, 0x20, 0xaa0103f4 },
};
static struct kprobe *probes[ARRAY_SIZE(sites)];
static unsigned int count;

static bool verified(const struct site *site)
{
	unsigned long base = kallsyms_lookup_name(site->probe.symbol_name);
	u32 words[5], save;

	return base && !probe_kernel_read(&save, (void *)(base + site->save_offset), sizeof(save)) &&
		save == site->save_vf &&
		!probe_kernel_read(words, (void *)(base + site->probe.offset - 4), sizeof(words)) &&
		!memcmp(words, site->guard, sizeof(words));
}

static ssize_t request_write(struct file *file, const char __user *buf, size_t size, loff_t *pos)
{
	union { u64 word; struct request q; } s;
	int ret = 0;
	unsigned int i;
	u32 w, h;

	if (size != sizeof(s.q))
		return -EINVAL;
	if (copy_from_user(&s.q, buf, size))
		return -EFAULT;
	w = le16_to_cpu(s.q.width);
	h = le16_to_cpu(s.q.height);
	if (s.q.version != 1 || s.q.reserved || (s.q.flags & ~(SKIP | EL)) ||
	    (s.q.loc > 5 && s.q.loc != 255) || w > 4096 || h < 240 || h > 2160 ||
	    (w < 3200 && !is_hd(&s.q)) ||
	    (w | h) & 1 || ((s.q.flags & EL) && (s.q.flags & SKIP)))
		return -EINVAL;
	/* 1080p can only skip the deinterlacer, and only with vertically centered
	 * color: that is where the video layer puts it. The deinterlacer's own
	 * place is the one for top. */
	if (is_hd(&s.q) && (s.q.flags != SKIP || (s.q.loc > 1 && s.q.loc != 255)))
		return -EINVAL;
	if (!((options & skip_option(&s.q)) && (s.q.flags & SKIP)) &&
	    !((options & SIT) && s.q.loc >= 2 && s.q.loc <= 5))
		return -EOPNOTSUPP;
	mutex_lock(&lock);
	if (owner) {
		ret = -EBUSY;
	} else if (!__ratelimit(&starts)) {
		ret = -EAGAIN;
	} else {
		/* register_kprobe resolves symbol_name into addr in place. */
		count = 0;
		for (i = 0; i < ARRAY_SIZE(sites); i++) {
			struct kprobe *probe = &sites[i].probe;
			if (probe->pre_handler == before_di) {
				if (!(options & skip_option(&s.q)) || !(s.q.flags & SKIP))
					continue;
			} else if (!(options & SIT) || s.q.loc < 2 || s.q.loc > 5 ||
				   (probe->offset == 0x4c0 && !(s.q.flags & EL))) {
				continue;
			}
			if (!verified(&sites[i])) {
				ret = -ENODEV;
				goto out;
			}
			probe->addr = NULL;
			probe->flags = 0; /* unregister leaves KPROBE_FLAG_DISABLED set */
			probes[count++] = probe;
		}
		ret = count ? register_kprobes(probes, count) : -EOPNOTSUPP;
		if (!ret) {
			owner = file;
			WRITE_ONCE(session, s.word);
		}
	}
out:
	mutex_unlock(&lock);
	return ret ? (ssize_t)ret : (ssize_t)size;
}

static int session_release(struct inode *inode, struct file *file)
{
	mutex_lock(&lock);
	if (owner == file) {
		WRITE_ONCE(session, 0);
		unregister_kprobes(probes, count);
		owner = NULL;
	}
	mutex_unlock(&lock);
	return 0;
}

static const struct file_operations ops = {
	.owner = THIS_MODULE, .write = request_write, .release = session_release,
};
static struct miscdevice device = {
	.minor = MISC_DYNAMIC_MINOR, .name = "ftav_chroma", .fops = &ops, .mode = 0600,
};
static int __init chroma_init(void)
{
	unsigned int i;
	BUILD_BUG_ON(sizeof(struct request) != 8);
	BUILD_BUG_ON(offsetof(struct vframe_s, type) != 12);
	BUILD_BUG_ON(offsetof(struct vframe_s, flag) != 0x50);
	BUILD_BUG_ON(offsetof(struct vframe_s, bitdepth) != 0x148);
	for (i = 0; i < ARRAY_SIZE(sites); i++) {
		if (!verified(&sites[i]))
			return -ENODEV;
	}
	return misc_register(&device);
}
static void __exit chroma_exit(void)
{
	misc_deregister(&device);
}
module_init(chroma_init);
module_exit(chroma_exit);
MODULE_LICENSE("GPL");
