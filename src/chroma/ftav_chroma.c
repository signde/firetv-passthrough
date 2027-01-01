// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle vertical 4:2:0 siting. Driver observations and patterns by en6ads.
 * Phase mapping follows v-lix / pannal linux-amlogic #39 and SamuriHL.
 * A player owns the request for the lifetime of its open file description.
 * No writes to dim_cfg or hardware registers from userspace.
 * FILTER keeps one bit of a picture table switched off during a session, in the driver's own picture interrupt.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>
#include <linux/ratelimit.h>
#include <linux/fs.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/amvecm/cm.h>

#define SIT 1
#define SKIP 2
#define EL 4
#define FILTER 16	/* PS7718 only */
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

/* Fire OS switches on the sharpening block's debanding filter for 4K, for color only. It pulls small differences in color
 * toward the neighboring pixels, film grain included. Fire OS hands the driver a table of register values when the video
 * format changes; the driver writes it in its picture interrupt.
 *
 * Both probes run in that interrupt, so they never overlap, and the video hardware is on when they touch the register.
 *
 * filter_owed: Fire OS wants the bit on and the helper took it out. Only the next picture can give it back, and that may
 * come much later, for another player's video. Until then the two probes stay, also after the session has ended, and the
 * module can't be unloaded.
 * filter_lock: a probe's decision and its write are one step. Starting or ending a session waits for it. */
#define DB_FLT_CTRL 0x5077
#define DB_COLOR (1 << 5)
/* Looked up, not linked: the helper also has to load on firmware without them. */
static u32 (*vpp_read)(u32 reg);
static int (*vpp_write)(u32 reg, u32 value);
static DEFINE_SPINLOCK(filter_lock);
static bool filter_owed;	/* under filter_lock */
static bool filter_armed;	/* under lock: the two probes are in */
static unsigned long filter_hits;
module_param(filter_hits, ulong, 0400);

static void retire_filter(struct work_struct *work);
static DECLARE_WORK(filter_work, retire_filter);

static bool filter_asked(void)
{
	union { u64 word; struct request q; } s = { .word = READ_ONCE(session) };

	return s.q.flags & FILTER;
}

static bool filter_off(void)
{
	return filter_asked() && (READ_ONCE(options) & FILTER);
}

/* With filter_lock held: if nothing is left to do for the probes they can go, but not from within one. */
static void filter_settled(void)
{
	if (!filter_owed && !filter_asked())
		schedule_work(&filter_work);
}

/* The driver is about to write a table. Take the bit out of the driver's copy of it. */
static int before_table(struct kprobe *kp, struct pt_regs *r)
{
	struct am_regs_s *table = (void *)r->regs[20];
	unsigned long irq;
	unsigned int i;
	bool off;

	spin_lock_irqsave(&filter_lock, irq);
	off = filter_off();
	for (i = 0; i < table->length && i < am_reg_size; i++) {
		struct am_reg_s *reg = &table->am_reg[i];

		if (reg->type != REG_TYPE_VCBUS || reg->addr != DB_FLT_CTRL || !(reg->mask & DB_COLOR))
			continue;
		filter_owed = off && (reg->val & DB_COLOR);
		if (filter_owed) {
			reg->val &= ~DB_COLOR;
			filter_hits++;
		}
	}
	filter_settled();
	spin_unlock_irqrestore(&filter_lock, irq);
	return 0;
}

/* Once per picture, before any table: for a video that starts without a new table, and to give the bit back. A table in
 * the same interrupt comes after this, so Fire OS's newer value wins. */
static int before_picture(struct kprobe *kp, struct pt_regs *r)
{
	unsigned long irq;
	bool off;
	u32 value;

	spin_lock_irqsave(&filter_lock, irq);
	off = filter_off();
	if (off != filter_owed) {
		value = vpp_read(DB_FLT_CTRL);
		if (!off) {
			vpp_write(DB_FLT_CTRL, value | DB_COLOR);
			filter_owed = false;
		} else if (value & DB_COLOR) {
			vpp_write(DB_FLT_CTRL, value & ~DB_COLOR);
			filter_owed = true;
			filter_hits++;
		}
	}
	filter_settled();
	spin_unlock_irqrestore(&filter_lock, irq);
	return 0;
}

/* After this no probe is still working for the session before. */
static void set_session(u64 word)
{
	unsigned long irq;

	spin_lock_irqsave(&filter_lock, irq);
	WRITE_ONCE(session, word);
	spin_unlock_irqrestore(&filter_lock, irq);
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
	{ { .symbol_name = "am_set_regmap", .offset = 0x48, .pre_handler = before_table },
	  { 0xf00045b6, 0x2a1f03f5, 0x9139a2d6, 0xb0007857, 0x14000008 }, 0x30, 0xaa0003f4 },
	/* No argument here: the check is its call of am_set_regmap(). */
	{ { .symbol_name = "cm_latch_process", .offset = 0x34, .pre_handler = before_picture },
	  { 0xd0007bd4, 0xb9404e88, 0xd0007b16, 0x36000128, 0xd0007b00 }, 0x48, 0x97fff9a1 },
};
static struct kprobe *probes[ARRAY_SIZE(sites)], *filter_probes[2];
static unsigned int count;

static bool is_filter(const struct kprobe *probe)
{
	return probe->pre_handler == before_table || probe->pre_handler == before_picture;
}

static bool verified(const struct site *site)
{
	unsigned long base = kallsyms_lookup_name(site->probe.symbol_name);
	u32 words[5], save;

	if (is_filter(&site->probe) && !(vpp_read && vpp_write))
		return false;
	return base && !probe_kernel_read(&save, (void *)(base + site->save_offset), sizeof(save)) &&
		save == site->save_vf &&
		!probe_kernel_read(words, (void *)(base + site->probe.offset - 4), sizeof(words)) &&
		!memcmp(words, site->guard, sizeof(words));
}

/* register_kprobe resolves symbol_name into addr in place. */
static struct kprobe *fresh(struct kprobe *probe)
{
	probe->addr = NULL;
	probe->flags = 0;	/* unregister leaves KPROBE_FLAG_DISABLED set */
	return probe;
}

/* With lock held. They may still be in from an earlier session: then what that one owes carries over. */
static int arm_filter(void)
{
	unsigned int i, n = 0;
	int ret;

	if (filter_armed)
		return 0;
	for (i = 0; i < ARRAY_SIZE(sites); i++) {
		if (!is_filter(&sites[i].probe))
			continue;
		if (!verified(&sites[i]))
			return -ENODEV;
		filter_probes[n++] = fresh(&sites[i].probe);
	}
	ret = register_kprobes(filter_probes, n);
	if (ret)
		return ret;
	__module_get(THIS_MODULE);	/* the caller's open file holds the module as well */
	filter_armed = true;
	return 0;
}

/* With lock held: remove the filter's probes, unless a session wants them or the bit is still owed. Without a session
 * filter_owed can only go from true to false. */
static void disarm_filter(void)
{
	if (!filter_armed || filter_asked() || READ_ONCE(filter_owed))
		return;
	unregister_kprobes(filter_probes, ARRAY_SIZE(filter_probes));
	filter_armed = false;
	module_put(THIS_MODULE);
}

static void retire_filter(struct work_struct *work)
{
	mutex_lock(&lock);
	disarm_filter();
	mutex_unlock(&lock);
}

static ssize_t request_write(struct file *file, const char __user *buf, size_t size, loff_t *pos)
{
	union { u64 word; struct request q; } s;
	int ret = 0;
	unsigned int i;
	bool filter;
	u32 w, h;

	if (size != sizeof(s.q))
		return -EINVAL;
	if (copy_from_user(&s.q, buf, size))
		return -EFAULT;
	w = le16_to_cpu(s.q.width);
	h = le16_to_cpu(s.q.height);
	if (s.q.version != 1 || s.q.reserved || (s.q.flags & ~(SKIP | EL | FILTER)) ||
	    (s.q.loc > 5 && s.q.loc != 255) || w > 4096 || h < 240 || h > 2160 ||
	    (w < 3200 && !is_hd(&s.q)) ||
	    (w | h) & 1 || ((s.q.flags & EL) && (s.q.flags & SKIP)))
		return -EINVAL;
	/* 1080p can only skip the deinterlacer, and only with vertically centered
	 * color: that is where the video layer puts it. The deinterlacer's own
	 * place is the one for top. */
	if (is_hd(&s.q) && (s.q.flags != SKIP || (s.q.loc > 1 && s.q.loc != 255)))
		return -EINVAL;
	if (!((options & skip_option(&s.q)) && (s.q.flags & SKIP)) && !(options & s.q.flags & FILTER) &&
	    !((options & SIT) && s.q.loc >= 2 && s.q.loc <= 5))
		return -EOPNOTSUPP;
	mutex_lock(&lock);
	filter = options & s.q.flags & FILTER;
	if (owner) {
		ret = -EBUSY;
	} else if (!__ratelimit(&starts)) {
		ret = -EAGAIN;
	} else {
		count = 0;
		for (i = 0; i < ARRAY_SIZE(sites); i++) {
			struct kprobe *probe = &sites[i].probe;
			if (probe->pre_handler == before_di) {
				if (!(options & skip_option(&s.q)) || !(s.q.flags & SKIP))
					continue;
			} else if (is_filter(probe)) {
				continue;	/* arm_filter() */
			} else if (!(options & SIT) || s.q.loc < 2 || s.q.loc > 5 ||
				   (probe->offset == 0x4c0 && !(s.q.flags & EL))) {
				continue;
			}
			if (!verified(&sites[i])) {
				ret = -ENODEV;
				goto out;
			}
			probes[count++] = fresh(probe);
		}
		ret = filter ? arm_filter() : count ? 0 : -EOPNOTSUPP;
		if (!ret && count)
			ret = register_kprobes(probes, count);
		if (!ret) {
			owner = file;
			set_session(s.word);
		} else {
			disarm_filter();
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
		set_session(0);
		if (count)
			unregister_kprobes(probes, count);
		owner = NULL;
		disarm_filter();	/* or the next picture does, once it has given the bit back */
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
	vpp_read = (void *)kallsyms_lookup_name("VSYNC_RD_MPEG_REG");
	vpp_write = (void *)kallsyms_lookup_name("VSYNC_WR_MPEG_REG");
	for (i = 0; i < ARRAY_SIZE(sites); i++) {
		if (is_filter(&sites[i].probe)) {
			/* Known on PS7718 only. The other options work without it. */
			if ((options & FILTER) && !verified(&sites[i])) {
				pr_warn("ftav_chroma: unknown picture table code, the color noise filter stays\n");
				options &= ~FILTER;
				if (!options)
					return -ENODEV;
			}
		} else if (!verified(&sites[i])) {
			return -ENODEV;
		}
	}
	return misc_register(&device);
}
static void __exit chroma_exit(void)
{
	misc_deregister(&device);
	cancel_work_sync(&filter_work);	/* no probe is left that could start it again */
}
module_init(chroma_init);
module_exit(chroma_exit);
MODULE_LICENSE("GPL");
