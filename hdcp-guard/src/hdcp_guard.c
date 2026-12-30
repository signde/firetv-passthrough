// SPDX-License-Identifier: GPL-2.0
/*
 * hdcp_guard: lift Fire OS's HDCP-failure blanking for unprotected video only,
 * and its muting of the sound along with it.
 *
 * HDCP, DRM, keys and the TEE are never touched, and neither is Fire OS's own
 * mute state. For every displayed frame vpp_blend_update() reads one mute flag;
 * a probe right after that read lets the frame through only if, at that moment:
 *   - HDCP failure is the only recorded reason for the mute,
 *   - user space recently saw an allowed app in front, and there were no
 *     secure-video users when it said so, and
 *   - the display's secure-output setting is off, no secure video has started,
 *     and both have been so for a while.
 * Otherwise, or if anything here stops working, the frame is blanked as usual.
 *
 * With the Dolby Vision engine on, Fire OS mutes through it, a frame or two late.
 * When a lift ends, a second probe sends that first frame down the kernel's own
 * immediate path (the display clip registers) instead; the engine then takes over.
 * The engine reopens those registers only if it recorded a mute of its own, which
 * it may have skipped, so after a first lift every such unmute opens both. Do not
 * unload while "state" says closed=1: the next unmute still needs that probe.
 *
 * Sound follows the picture. The HDMI driver keeps its own set of reasons to mute
 * the sound. Every 20 ms a worker reads the mute setting from the hardware. While a
 * lift is on and HDCP failure is the only reason, the worker unmutes; otherwise it
 * mutes again. The driver's own calls are never changed, so nothing but the worker
 * can unmute against the driver's wish, and disarming stops it. The worker stays off
 * the hardware while the driver sets up a new sound format in the same registers.
 */
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/amlogic/media/vpu_secure/vpu_secure.h>
#include <linux/jiffies.h>
#include <linux/kallsyms.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>

#define MUTE_PATH_HDCP	0x8000000	/* VIDEO_MUTE_PATH_1 in hdmitx21 */
#define AUDIO_PATH_HDCP	0x4000000	/* AUDIO_MUTE_PATH_2 in hdmitx21 */
#define AUDIO_POLL_MS	20
#define FRAME_MAX_MS	200		/* no frame for this long: "lifted" is out of date */
#define VIDEO_MUTE_ON_DV 2		/* video_sink's output_mute_status */
#define LEASE_MS	2500		/* how long one sighting of an allowed app counts */
#define HOLD_MIN_MS	5000		/* must stay above LEASE_MS, see seen_set() */
#define TVP_NODE	"/sys/class/codec_mm/tvp_enable"
#define TVP_IDLE	16		/* counting works (mode 1) and TVP is off */

/* Code this module relies on in kernel 5.4.125-ab35 (Fire OS PS7718). */
#define BLEND_LDR_OFF	0x78
#define BLEND_LDR_INSN	0x396b2129	/* ldrb w9, [x9, #2760] */
#define BLEND_CBZ_OFF	0x84
#define BLEND_CBZ_INSN	0x34000809	/* cbz w9, <not muted> */
#define BLEND_DV_BL_OFF	0x14c		/* bl is_amdv_on */
#define BLEND_DV_TBZ_OFF 0x150
#define BLEND_DV_TBZ_INSN 0x360008e0	/* tbz w0, #0, <immediate mute> */
#define BLEND_OPEN_OFF	0x18c
#define BLEND_OPEN_INSN	0x540039c0	/* b.eq <open the clip registers> */
#define BLEND_UPDATE_BL_OFF 0x8fc	/* bl amdv_set_toggle_flag */
#define TVP_LOCK_BL_OFF	0xa8		/* bl mutex_lock, in codec_mm_enable_tvp() */
#define TVP_LOCKED_OFF	0xac		/* the lock is held from here */
#define MASK_ADRP_OFF	0x28		/* adrp x8, <page> */
#define MASK_LDR_OFF	0x30
#define MASK_LDR_INSN	0xb944ad09	/* ldr w9, [x8, #1196] */
#define MASK_PAGE_OFF	1196
#define AMASK_LDR_INSN	0xb944a909	/* ldr w9, [x8, #1192], same place for sound */
#define AMASK_PAGE_OFF	1192
#define AMUTE_TST_OFF	0x18
#define AMUTE_TST_INSN	0x7200027f	/* tst w19, #1: 0 means mute */
#define AMUTE_BL_OFF	0x44		/* bl hdmitx21_set_reg_bits */
#define SETUP_START_OFF	0x50		/* in hdmitx_set_audmode(), before any register */
#define SETUP_START_INSN 0x52814580	/* mov w0, #0xa2c */
#define SETUP_BL_OFF	0x60		/* bl hdmitx21_set_reg_bits */
#define SETUP_END_OFF	0x2c		/* its only way out */
#define SETUP_END_INSN	0x2a1503e0	/* mov w0, w21: 1 after a setup, else 0 */

/* HDMI transmitter registers that audio_mute_op() sets */
#define AUD_EN		0x0a13		/* 0 or 3 */
#define AUDP_TXCTRL	0x0a2f
#define AUDP_MUTED	0x80
#define TPI_AUD_CONFIG	0x0a62
#define TPI_MUTED	0x10

static bool arm;
static bool arm_held;			/* armed, or blanking not yet confirmed after */
static unsigned int n_frame;

static unsigned int hold_ms = HOLD_MIN_MS;
module_param(hold_ms, uint, 0600);
MODULE_PARM_DESC(hold_ms, "time after the last protected activity before lifting");

static const u32 *mute_mask;		/* hdmitx21's set of mute reasons */
static const u32 *audio_mask;		/* the same for sound */
static void (*audio_set)(bool on);	/* the hardware only, no reasons */
static u32 (*hdmi_read)(unsigned int reg);
static bool audio_on;			/* sound is on despite the HDCP reason */
static unsigned long frame_at;		/* jiffies of the last displayed frame */
static bool (*secure_state)(enum module_port_e port);
static bool (*dolby_on)(void);
static void (*dolby_update)(int flag);
static bool was_lifted;			/* never cleared: enables kp_unmute() */
static bool clip_closed;		/* our direct mute still needs kp_unmute() */
static bool suspended;
static bool mute_now;			/* only used within one display interrupt */
static unsigned long last_prot;		/* jiffies of the last protected activity */
static s64 lease_until;			/* boot time in ms, so sleep counts */

/* Statistics only; never used for decisions. */
static bool lifted, would_lift, last_secure, last_dolby;
static int last_tvp = -1;
static unsigned int n_audio, n_prot, n_muted, n_lifted, n_lift, n_blank, n_direct, n_open;
static ktime_t prot_at;
static s64 blank_us = -1;

static unsigned long seen_missed;	/* only used by the display interrupt */

static void protected_event(void)
{
	WRITE_ONCE(last_prot, jiffies);
	n_prot++;
	if (READ_ONCE(lifted) && !READ_ONCE(prot_at))
		WRITE_ONCE(prot_at, ktime_get());
}

static int kp_tvp(struct kprobe *p, struct pt_regs *regs)
{
	protected_event();
	return 0;
}

/*
 * mediadrmserver is about to hand out an Android DRM object. DRM that decrypts in
 * software shows up nowhere else in the kernel. This runs before the app has the
 * object, and the hold outlasts any report made without knowing about it.
 */
static int kp_drm(struct kprobe *p, struct pt_regs *regs)
{
	if (!strcmp(current->group_leader->comm, "mediadrmserver"))
		protected_event();
	return 0;
}

/* The display driver mutes for suspend too, without recording a reason. */
static int kp_suspend(struct kprobe *p, struct pt_regs *regs)
{
	WRITE_ONCE(suspended, true);
	return 0;
}

static int kp_resume(struct kprobe *p, struct pt_regs *regs)
{
	WRITE_ONCE(last_prot, jiffies);
	smp_wmb();	/* pairs with frame_is_clear(): new hold before "awake" */
	WRITE_ONCE(suspended, false);
	return 0;
}

static s64 boot_ms(void)
{
	return ktime_to_ms(ktime_get_boottime());
}

static bool frame_is_clear(void)
{
	unsigned long now = jiffies;
	unsigned int hold = max_t(unsigned int, READ_ONCE(hold_ms), HOLD_MIN_MS);

	if (last_secure || READ_ONCE(suspended))
		return false;
	smp_rmb();
	return READ_ONCE(*mute_mask) == MUTE_PATH_HDCP &&
	       boot_ms() < READ_ONCE(lease_until) &&
	       time_after(now, READ_ONCE(last_prot) + msecs_to_jiffies(hold));
}

static struct kprobe kp_detect[] = {
	{ .symbol_name = "codec_mm_enable_tvp", .offset = TVP_LOCKED_OFF,
	  .pre_handler = kp_tvp },
	{ .symbol_name = "resman_tvp_acquire", .pre_handler = kp_tvp },
	{ .symbol_name = "binder_new_node", .pre_handler = kp_drm },
	{ .symbol_name = "video_early_suspend", .pre_handler = kp_suspend },
	{ .symbol_name = "video_late_resume", .pre_handler = kp_resume },
};
static struct kprobe *kp_detect_p[] = {
	&kp_detect[0], &kp_detect[1], &kp_detect[2], &kp_detect[3], &kp_detect[4]
};

/* A detection probe the kernel had to skip counts as protected activity. */
static bool detection_missed(void)
{
	unsigned long missed = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(kp_detect); i++)
		missed += READ_ONCE(kp_detect[i].nmissed);
	if (missed == seen_missed)
		return false;
	seen_missed = missed;
	return true;
}

/* Display interrupt, once per frame. w9 is the mute flag about to be tested. */
static int kp_blend(struct kprobe *p, struct pt_regs *regs)
{
	bool ok;

	/*
	 * The secure setting for this frame was made earlier in this interrupt.
	 * It covers video and graphics and stays set while either is secure.
	 */
	last_secure = secure_state(POST_BLEND_OUT);
	if (last_secure || detection_missed())
		protected_event();
	last_dolby = dolby_on();
	WRITE_ONCE(n_frame, n_frame + 1);
	WRITE_ONCE(frame_at, jiffies);
	mute_now = false;

	if (!(u32)regs->regs[9]) {
		would_lift = false;
		WRITE_ONCE(lifted, false);
		WRITE_ONCE(prot_at, 0);
		return 0;
	}
	n_muted++;
	ok = frame_is_clear();
	would_lift = ok;
	if (ok && READ_ONCE(arm)) {
		regs->regs[9] = 0;
		n_lifted++;
		if (!lifted) {
			WRITE_ONCE(lifted, true);
			was_lifted = true;
			n_lift++;
		}
	} else if (lifted) {
		ktime_t t = READ_ONCE(prot_at);

		mute_now = true;
		WRITE_ONCE(lifted, false);
		WRITE_ONCE(prot_at, 0);
		n_blank++;
		blank_us = t ? ktime_us_delta(ktime_get(), t) : -1;
	}
	return 0;
}

/* Muted frames only. w0 is "Dolby Vision engine on", about to be tested. */
static int kp_mute(struct kprobe *p, struct pt_regs *regs)
{
	if (mute_now && (regs->regs[0] & 1)) {
		regs->regs[0] = 0;
		WRITE_ONCE(clip_closed, true);
		n_direct++;
	}
	mute_now = false;
	return 0;
}

/*
 * Unmuted or lifted frames only: "eq" means the clip registers are to be opened.
 * w8 is how the last frame was muted; for 2 the kernel asks only the engine.
 */
static int kp_unmute(struct kprobe *p, struct pt_regs *regs)
{
	if (was_lifted && (u32)regs->regs[8] == VIDEO_MUTE_ON_DV) {
		dolby_update(2);	/* what the skipped branch does */
		regs->pstate |= PSR_Z_BIT;
		n_open++;
	}
	if ((u32)regs->regs[8])
		WRITE_ONCE(clip_closed, false);
	return 0;
}

#define KP_BLEND(off, fn) \
	{ .symbol_name = "vpp_blend_update", .offset = (off), .pre_handler = (fn) }
static struct kprobe kp_frame[] = {	/* the one that lifts comes last */
	KP_BLEND(BLEND_OPEN_OFF, kp_unmute),
	KP_BLEND(BLEND_DV_TBZ_OFF, kp_mute),
	KP_BLEND(BLEND_CBZ_OFF, kp_blend),
};
static struct kprobe *kp_frame_p[] = { &kp_frame[0], &kp_frame[1], &kp_frame[2] };

static bool audio_allowed(void)
{
	return READ_ONCE(arm) && READ_ONCE(lifted) && !READ_ONCE(suspended) &&
	       READ_ONCE(*audio_mask) == AUDIO_PATH_HDCP &&
	       time_before(jiffies, READ_ONCE(frame_at) + msecs_to_jiffies(FRAME_MAX_MS));
}

/* Whether the hardware is completely on, or completely muted. */
static bool audio_is(bool on)
{
	return hdmi_read(AUD_EN) == (on ? 3 : 0) &&
	       !(hdmi_read(AUDP_TXCTRL) & AUDP_MUTED) == on &&
	       !(hdmi_read(TPI_AUD_CONFIG) & TPI_MUTED) == on;
}

static int kp_setup_start(struct kprobe *p, struct pt_regs *regs);
static int kp_setup_end(struct kprobe *p, struct pt_regs *regs);
static struct kprobe kp_setup[] = {	/* check_kernel() fills in the address */
	{ .offset = SETUP_START_OFF, .pre_handler = kp_setup_start },
	{ .offset = SETUP_END_OFF, .pre_handler = kp_setup_end },
};
static struct kprobe *kp_setup_p[] = { &kp_setup[0], &kp_setup[1] };

static DEFINE_SPINLOCK(audio_lock);	/* the two below, and our register updates */
static struct task_struct *setup_by[8];	/* who is setting up a sound format now */
static bool setup_lost;			/* more than that: never touch the sound again */
static unsigned int n_setup;
static bool audio_ours;			/* our last change is not confirmed yet */
static s64 audio_us;			/* longest time spent with interrupts off */

static bool audio_in_setup(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(setup_by); i++)
		if (setup_by[i])
			return true;
	return setup_lost;
}

/* The entry holding this task, or a free one for NULL; NULL if there is none. */
static struct task_struct **setup_find(struct task_struct *who)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(setup_by); i++)
		if (setup_by[i] == who)
			return &setup_by[i];
	return NULL;
}

/*
 * The setup writes whole registers that also hold the mute bits, so an update of
 * ours must not overlap it. Setups can overlap each other. We could not mute during
 * one, so an unmute of ours ends here, before the first register write. The setup
 * ends by applying the driver's own mute setting.
 */
static int kp_setup_start(struct kprobe *p, struct pt_regs *regs)
{
	struct task_struct **by;
	unsigned long flags;

	spin_lock_irqsave(&audio_lock, flags);
	if (!audio_in_setup() && READ_ONCE(*audio_mask) && !audio_is(false))
		audio_set(false);
	by = setup_find(current) ?: setup_find(NULL);
	if (by)
		*by = current;
	else
		setup_lost = true;
	n_setup++;
	spin_unlock_irqrestore(&audio_lock, flags);
	return 0;
}

static int kp_setup_end(struct kprobe *p, struct pt_regs *regs)
{
	struct task_struct **by;
	unsigned long flags;

	if ((u32)regs->regs[21] != 1)	/* called without a format: did nothing */
		return 0;
	spin_lock_irqsave(&audio_lock, flags);
	by = setup_find(current);
	if (by)		/* else it began before the module was loaded */
		*by = NULL;
	spin_unlock_irqrestore(&audio_lock, flags);
	return 0;
}

/*
 * Make the hardware match: on for a lift or if the driver has no reason to mute,
 * otherwise muted. The driver stores its reasons before it touches the hardware, and
 * each register access takes the same lock. So if the driver gets in between our
 * writes, the next look at the reasons sees why, and the loop follows.
 * Returns false if the hardware is not confirmed yet; call again later.
 */
static bool audio_sync(void)
{
	bool lift = false, done = false;
	unsigned long flags;
	ktime_t t;
	int i;

	spin_lock_irqsave(&audio_lock, flags);
	t = ktime_get();
	for (i = 0; !audio_in_setup() && !done && i < 5; i++) {
		bool wanted = !READ_ONCE(*audio_mask);

		lift = audio_allowed();
		done = (wanted && !audio_ours) || audio_is(wanted || lift);
		if (done) {
			audio_ours = false;
		} else {
			audio_set(wanted || lift);
			audio_ours = true;
			n_audio += lift;
		}
	}
	/* A setup is short: Android's routing need not follow, unless the lift ended. */
	WRITE_ONCE(audio_on, audio_in_setup() ? audio_on && audio_allowed() : done && lift);
	audio_us = max(audio_us, ktime_us_delta(ktime_get(), t));
	spin_unlock_irqrestore(&audio_lock, flags);
	return done;
}
static struct workqueue_struct *audio_wq;
static void audio_work_fn(struct work_struct *work);
static DECLARE_DELAYED_WORK(audio_work, audio_work_fn);

static void audio_work_fn(struct work_struct *work)
{
	static bool asleep;	/* muted for suspend: leave the hardware alone */
	bool sleeping = READ_ONCE(suspended);

	if (!sleeping || !asleep)
		asleep = audio_sync() && sleeping;
	queue_delayed_work(audio_wq, &audio_work, msecs_to_jiffies(AUDIO_POLL_MS));
}

/* Only after "arm" is cleared. Returns false if the mute could not be confirmed. */
static bool audio_stop(void)
{
	int i;

	cancel_delayed_work_sync(&audio_work);
	for (i = 0; i < 50; i++) {
		if (audio_sync())
			return true;
		msleep(20);
	}
	return false;
}

/* 0 if secure video memory is unused, positive if used, negative if unknown. */
static int tvp_users(void)
{
	struct file *f = filp_open(TVP_NODE, O_RDONLY, 0);
	loff_t pos = 0;
	char buf[256];
	ssize_t n;
	int flag, v;

	if (IS_ERR(f))
		return PTR_ERR(f);
	n = kernel_read(f, buf, sizeof(buf) - 1, &pos);
	filp_close(f, NULL);
	if (n <= 0)
		return n ? n : -EIO;
	buf[n] = 0;
	if (sscanf(buf, "tvp_flag=%d tvp ref count=%d", &flag, &v) != 2 || v < 0)
		return -EIO;
	if (!v && flag != TVP_IDLE)
		return -EBUSY;
	return v;
}

/*
 * Arming pins the module. Disarming stops the worker and mutes the sound, ends any
 * lift through the immediate path and unpins only once the display code has run on:
 * a third frame starting means the first one decided after the change has been fully
 * handled. On a timeout new lifts are off but the module stays loaded; write 0 again to
 * retry.
 */
static int arm_set(const char *val, const struct kernel_param *kp)
{
	unsigned int first, on;
	int i, ret = kstrtouint(val, 10, &on);

	if (ret)
		return ret;
	if (on > 1)
		return -EINVAL;
	if (on) {
		/* Not at load time: a module that fails to load must not be pinned. */
		if (THIS_MODULE->state != MODULE_STATE_LIVE)
			return -EPERM;
		if (!arm_held && !try_module_get(THIS_MODULE))
			return -ENODEV;
		arm_held = true;
		WRITE_ONCE(arm, true);
		queue_delayed_work(audio_wq, &audio_work, 0);
		return 0;
	}
	WRITE_ONCE(arm, false);
	if (!arm_held)
		return 0;
	smp_mb();
	if (!audio_stop())
		return -ETIMEDOUT;
	first = READ_ONCE(n_frame);
	for (i = 0; i < 50; i++) {
		msleep(20);
		if (READ_ONCE(n_frame) - first >= 3) {
			arm_held = false;
			module_put(THIS_MODULE);
			return 0;
		}
	}
	return -ETIMEDOUT;
}

static int arm_get(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE, "%d\n", READ_ONCE(arm));
}

static const struct kernel_param_ops arm_ops = { .set = arm_set, .get = arm_get };
module_param_cb(arm, &arm_ops, NULL, 0600);
MODULE_PARM_DESC(arm, "allow lifting the blanking; set to 0 before unloading");

/*
 * Takes the time the allowed app was seen, as /proc/uptime prints it but without
 * the dot (10 ms units), so a writer that was held up cannot extend anything.
 * 0 revokes.
 *
 * The secure-video users are read here because the writer, unlike a kernel worker,
 * is allowed to read them. Reading them takes the lock a new user is added under,
 * and a probe sits inside that lock. So this reading either includes the user or
 * ended before the probe, whose hold then outlasts this sighting.
 */
static int seen_set(const char *val, const struct kernel_param *kp)
{
	u64 seen;
	s64 at, now;
	int ret = kstrtou64(val, 10, &seen);

	if (ret)
		return ret;
	if (!seen) {
		WRITE_ONCE(lease_until, 0);
		return 0;
	}
	if (seen > S64_MAX / 10)
		return -EINVAL;
	at = (s64)seen * 10;
	now = boot_ms();
	if (at > now || now - at >= LEASE_MS)
		return -ESTALE;
	ret = tvp_users();
	last_tvp = ret;
	if (ret) {
		WRITE_ONCE(lease_until, 0);
		WRITE_ONCE(last_prot, jiffies);
		return ret < 0 ? ret : -EBUSY;
	}
	WRITE_ONCE(lease_until, at + LEASE_MS);
	return 0;
}

static const struct kernel_param_ops seen_ops = { .set = seen_set };
module_param_cb(seen, &seen_ops, NULL, 0200);
MODULE_PARM_DESC(seen, "uptime (10 ms units) when an allowed app was in front; 0 revokes");
static int state_get(char *buf, const struct kernel_param *kp)
{
	return scnprintf(buf, PAGE_SIZE,
		"arm=%d held=%d closed=%d audio=%d amask=%x aset=%u aus=%lld setups=%u frames=%u lifted=%d would=%d lease=%d tvp=%d secure=%d dolby=%d suspended=%d mask=%x idle_ms=%u prot=%u muted=%u shown=%u lifts=%u blanks=%u direct=%u open=%u blank_us=%lld missed=%lu/%lu\n",
		arm, arm_held, READ_ONCE(clip_closed), READ_ONCE(audio_on),
		audio_mask ? READ_ONCE(*audio_mask) : 0, n_audio, audio_us, n_setup,
		READ_ONCE(n_frame), lifted, would_lift,
		boot_ms() < READ_ONCE(lease_until), last_tvp,
		last_secure, last_dolby, READ_ONCE(suspended),
		mute_mask ? READ_ONCE(*mute_mask) : 0,
		jiffies_to_msecs(jiffies - READ_ONCE(last_prot)),
		n_prot, n_muted, n_lifted, n_lift, n_blank, n_direct, n_open, blank_us,
		seen_missed,
		kp_frame[0].nmissed + kp_frame[1].nmissed + kp_frame[2].nmissed);
}

static const struct kernel_param_ops state_ops = { .get = state_get };
module_param_cb(state, &state_ops, NULL, 0400);

static u32 insn_at(unsigned long fn, unsigned int off)
{
	return le32_to_cpu(*(const __le32 *)(fn + off));
}

static bool __init calls(unsigned long fn, unsigned int off, unsigned long to)
{
	return insn_at(fn, off) ==
	       (0x94000000 | (((to - (fn + off)) >> 2) & 0x3ffffff));
}

/* The variable at <off> in the page that the "adrp x8" at <at> refers to. */
static const u32 * __init page_var(unsigned long at, unsigned int off)
{
	u32 adrp = insn_at(at, 0);
	s64 page = sign_extend64((((adrp >> 5) & 0x7ffff) << 2) |
				 ((adrp >> 29) & 3), 20);

	if ((adrp & 0x9f00001f) != 0x90000008)
		return NULL;
	return (const u32 *)((at & ~0xfffUL) + page * 4096 + off);
}

/* Refuse to load unless the running kernel has the exact code we rely on. */
static int __init check_kernel(void)
{
	unsigned long blend = kallsyms_lookup_name("vpp_blend_update");
	unsigned long mute = kallsyms_lookup_name("hdmitx21_video_mute_op");
	unsigned long tvp = kallsyms_lookup_name("codec_mm_enable_tvp");
	/* Two functions have this name; the checks below tell them apart. */
	unsigned long sound = kallsyms_lookup_name("audio_mute_op");
	unsigned long setup = kallsyms_lookup_name("hdmitx_set_audmode");
	unsigned long bits = kallsyms_lookup_name("hdmitx21_set_reg_bits");
	unsigned long reason = kallsyms_lookup_name("hdmitx21_audio_mute_op");

	audio_set = (void *)sound;
	hdmi_read = (void *)kallsyms_lookup_name("hdmitx21_rd_reg");
	secure_state = (void *)kallsyms_lookup_name("get_secure_state");
	dolby_on = (void *)kallsyms_lookup_name("is_amdv_on");
	dolby_update = (void *)kallsyms_lookup_name("amdv_set_toggle_flag");
	if (!blend || !mute || !tvp || !sound || !setup || !bits || !reason || !hdmi_read ||
	    !secure_state || !dolby_on || !dolby_update)
		return -ENOENT;
	mute_mask = page_var(mute + MASK_ADRP_OFF, MASK_PAGE_OFF);
	audio_mask = page_var(reason + MASK_ADRP_OFF, AMASK_PAGE_OFF);
	kp_setup[0].addr = kp_setup[1].addr = (kprobe_opcode_t *)setup;
	if (insn_at(blend, BLEND_LDR_OFF) != BLEND_LDR_INSN ||
	    insn_at(blend, BLEND_CBZ_OFF) != BLEND_CBZ_INSN ||
	    !calls(blend, BLEND_DV_BL_OFF, (unsigned long)dolby_on) ||
	    !calls(blend, BLEND_UPDATE_BL_OFF, (unsigned long)dolby_update) ||
	    insn_at(blend, BLEND_DV_TBZ_OFF) != BLEND_DV_TBZ_INSN ||
	    insn_at(blend, BLEND_OPEN_OFF) != BLEND_OPEN_INSN ||
	    !calls(tvp, TVP_LOCK_BL_OFF, kallsyms_lookup_name("mutex_lock")) ||
	    insn_at(mute, MASK_LDR_OFF) != MASK_LDR_INSN ||
	    insn_at(reason, MASK_LDR_OFF) != AMASK_LDR_INSN ||
	    insn_at(sound, AMUTE_TST_OFF) != AMUTE_TST_INSN ||
	    !calls(sound, AMUTE_BL_OFF, bits) ||
	    insn_at(setup, SETUP_START_OFF) != SETUP_START_INSN ||
	    !calls(setup, SETUP_BL_OFF, bits) ||
	    insn_at(setup, SETUP_END_OFF) != SETUP_END_INSN || !mute_mask || !audio_mask) {
		pr_err("hdcp_guard: unknown kernel code, not loading\n");
		return -EOPNOTSUPP;
	}
	return 0;
}

static int __init hdcp_guard_init(void)
{
	int ret = check_kernel();

	if (ret)
		return ret;

	/* Check now that the secure-video users can be read at all. */
	last_tvp = tvp_users();
	if (last_tvp < 0)
		return last_tvp;
	audio_wq = alloc_workqueue("hdcp_guard", WQ_FREEZABLE, 1);
	if (!audio_wq)
		return -ENOMEM;
	last_prot = jiffies;	/* start as if protected video just ended */
	/* Detection first, so no frame is judged without it. */
	ret = register_kprobes(kp_detect_p, ARRAY_SIZE(kp_detect_p));
	if (ret)
		goto err_wq;
	ret = register_kprobes(kp_setup_p, ARRAY_SIZE(kp_setup_p));
	if (ret)
		goto err_detect;
	ret = register_kprobes(kp_frame_p, ARRAY_SIZE(kp_frame_p));
	if (ret)
		goto err_setup;
	pr_info("hdcp_guard: loaded, observing\n");
	return 0;

err_setup:
	unregister_kprobes(kp_setup_p, ARRAY_SIZE(kp_setup_p));
err_detect:
	unregister_kprobes(kp_detect_p, ARRAY_SIZE(kp_detect_p));
err_wq:
	destroy_workqueue(audio_wq);
	return ret;
}

static void __exit hdcp_guard_exit(void)
{
	/* arm_set() has seen the blanking return, or nothing was ever lifted. */
	unregister_kprobes(kp_frame_p, ARRAY_SIZE(kp_frame_p));
	unregister_kprobes(kp_setup_p, ARRAY_SIZE(kp_setup_p));
	unregister_kprobes(kp_detect_p, ARRAY_SIZE(kp_detect_p));
	destroy_workqueue(audio_wq);	/* arm_set() has stopped the work */
	pr_info("hdcp_guard: unloaded\n");
}

module_init(hdcp_guard_init);
module_exit(hdcp_guard_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Limit Fire OS HDCP-failure blanking to protected video");