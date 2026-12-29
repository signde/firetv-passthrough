/* Runs the real helper (src/dvlevels/ftav_dvlevels.c, without its #include lines) against a small model of the
 * driver: players that report menus and subtitles, and a paused film. Built by tests/dv-levels.sh. */
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/dvlevels/dv_levels.h"

typedef uint8_t u8;
typedef uint32_t u32;
typedef long long loff_t;
#define __user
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
#define THIS_MODULE 0
#define MISC_DYNAMIC_MINOR 255
#define BRK64_OPCODE_KPROBES 0xd4200080
#define NSEC_PER_MSEC 1000000
#define DEFINE_RAW_SPINLOCK(x) int x
#define DEFINE_MUTEX(x) int x
#define raw_spin_lock_irqsave(l, f) ((void)(l), (f) = 0)
#define raw_spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define mutex_lock(l) ((void)++*(l))
#define mutex_unlock(l) ((void)--*(l))

struct pt_regs { unsigned long regs[31]; };
struct kprobe { const char *symbol_name; int (*pre_handler)(struct kprobe *, struct pt_regs *); };
struct kretprobe_instance { void *data; };
struct kretprobe {
	struct kprobe kp;
	int (*entry_handler)(struct kretprobe_instance *, struct pt_regs *), (*handler)(struct kretprobe_instance *, struct pt_regs *);
	size_t data_size;
	int maxactive;
};
struct inode { int none; };
struct file { void *private_data; };
struct file_operations {
	void *owner;
	int (*open)(struct inode *, struct file *);
	ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
	int (*release)(struct inode *, struct file *);
};
struct miscdevice { int minor; const char *name; const struct file_operations *fops; int mode; };

enum { FORMAT_DOVI = 0, IN_MODE_OTT = 0, V_PRIORITY = 0, NUM_IPCORE1 = 2 };
struct vframe_s { int axis[4], crop[4]; };
struct private_info_s { int valid, src_format, input_mode, video_width, video_height, in_md_size; char *in_md; };
struct m_dovi_setting_s {
	int num_input, pri_input, dst_format, use_ll_flag, dovi_ll_enable, set_priority;
	int set_graphic_min_lum, set_graphic_max_lum, vout_width, vout_height;
	struct private_info_s input[NUM_IPCORE1];
	struct { u32 size, raw_metadata[DV_WORDS + 1]; } md_reg3;
};

static int probes, fail_at, missing;
static struct miscdevice *node;
static int step(void) { return ++probes == fail_at ? -EINVAL : 0; }
static int register_kprobe(struct kprobe *p) { (void)p; return step(); }
static int register_kretprobe(struct kretprobe *p) { (void)p; return step(); }
static void unregister_kprobe(struct kprobe *p) { (void)p; probes--; }
static void unregister_kretprobe(struct kretprobe *p) { (void)p; probes--; }
static int misc_register(struct miscdevice *d) { int r = step(); if (!r) node = d; return r; }
static void misc_deregister(struct miscdevice *d) { (void)d; probes--; node = 0; }
static unsigned long long now_ns = 1;
static unsigned long long ktime_get_mono_fast_ns(void) { return now_ns; }
static unsigned long kallsyms_lookup_name(const char *n) { (void)n; return !missing; }
static int nonseekable_open(struct inode *i, struct file *f) { (void)i; (void)f; return 0; }
static size_t copy_from_user(void *to, const void *from, size_t n) { if (!from) return n; memcpy(to, from, n); return 0; }
static const u32 start_of_library[] = {
	0xf800865e, 0xa9ba7bfd, 0xa9016ffc, 0xa90267fa, 0xa9035ff8, 0xa90457f6, 0xa9054ff4,
	0x910003fd, 0xd10883ff, 0xaa0003f6, 0xd102a3b3, 0, 0xa93effbf, 0xa93dffbf };
static long probe_kernel_read(void *to, const void *from, size_t n) { (void)from; memcpy(to, start_of_library, n); return 0; }

#include "helper.inc"

static int failed;
static void check(int ok, const char *what)
{
	if (!ok) {
		printf("FAIL: %s\n", what);
		failed = 1;
	}
}

/* A film with level 1 and level 5 (276 lines above and below), as the library passes it on without level 5. */
static struct m_dovi_setting_s dv;
static u8 film[DV_MAX];
static int paused_policy, height = 2160;
static void library(int in_mode)
{
	struct kretprobe_instance ri;
	struct pt_regs r = { { 0 } };
	struct m_dovi_setting_s *arg;
	u8 out[DV_BASE + 1 + 11] = { 0 };
	unsigned int i, n = sizeof(out);

	memset(film, 0, sizeof(film));
	film[DV_BASE] = 2;
	memcpy(film + DV_BASE + 1, "\0\0\0\6\1\1\2\3\4\5\6" "\0\0\0\10\5\0\0\0\0\1\24\1\24", 24);
	out[DV_BASE] = 1;
	memcpy(out + DV_BASE + 1, film + DV_BASE + 1, 11);
	memset(&dv.md_reg3, 0, sizeof(dv.md_reg3));
	dv.md_reg3.raw_metadata[0] = n << 8 | out[0];
	for (i = 1; i < n; i++)
		dv.md_reg3.raw_metadata[1 + (i - 1) / 4] |= (u32)out[i] << (i - 1) % 4 * 8;
	dv.md_reg3.size = 1 + (n + 2) / 4;
	dv.num_input = 1;
	dv.set_graphic_max_lum = 300;	/* the app's window is there all the time */
	dv.vout_width = 3840;
	dv.vout_height = 2160;
	dv.input[0] = (struct private_info_s){ .valid = 1, .input_mode = in_mode, .video_width = 3840, .video_height = height,
					       .in_md_size = DV_BASE + 1 + 24, .in_md = (char *)film };
	ri.data = &arg;
	r.regs[0] = (unsigned long)&dv;
	entry(&ri, &r);
	r.regs[0] = 0;
	after_library(&ri, &r);
}

/* 1 = level 5 goes out with the film's bars, 2 = with those added around 3840x1600 alone, 0 = zeros, -1 = no level 5 */
static int bars(void)
{
	u8 b[DV_MAX];
	unsigned int i, n = dv.md_reg3.raw_metadata[0] >> 8;

	for (i = 1; i < n; i++)
		b[i] = dv.md_reg3.raw_metadata[1 + (i - 1) / 4] >> (i - 1) % 4 * 8;
	for (i = DV_BASE + 1; i + 5 <= n; i += 5 + b[i + 3])
		if (b[i + 4] == 5)
			return !memcmp(b + i + 5, "\0\0\0\0\1\24\1\24", 8) ? 1 : !memcmp(b + i + 5, "\0\0\0\0\1\30\1\30", 8) ? 2 : !memcmp(b + i + 5, "\0\0\0\0\0\0\0\0", 8) ? 0 : -2;
	return -1;
}

/* The film is paused: no new picture, only the driver's question at the next refresh. */
static int refresh(void)
{
	struct kretprobe_instance ri;
	struct pt_regs r = { { paused_policy } };

	after_policy(&ri, &r);
	if (r.regs[0])
		library(0);
	return r.regs[0];
}

static struct file open_app(void)
{
	struct file f = { (void *)0x1234 };	/* what misc_open leaves there */

	node->fops->open(0, &f);
	return f;
}
static int say(struct file *f, int what)
{
	u8 b[2] = { 1, what };

	return node->fops->write(f, (char *)b, 2, 0) == 2;
}

int main(void)
{
	struct file player, other;
	unsigned long before;
	int i;

	for (i = 1; i <= 4; i++) {
		probes = 0;
		fail_at = i;
		check(load() < 0, "a failed step stops the load");
		check(probes == 1 && !node, "and takes back the steps before it");	/* the failed one itself was counted */
	}
	probes = fail_at = 0;
	missing = 1;
	check(load() == -ENODEV && !probes, "unknown library");
	missing = 0;
	check(!load() && node && node->mode == 0600 && !strcmp(node->name, "ftav_dvlevels"), "load");

	library(0);
	refresh();
	check(bars() == 0, "nobody reports: zeros");
	player = open_app();
	check(shown == 0, "opened, nothing said yet");
	check(!refresh(), "and nothing sent again");
	check(say(&player, 0) && refresh() && bars() == 1, "nothing on screen: the bars");
	check(!refresh(), "sent again once only");
	check(say(&player, 0) && !refresh(), "the same report changes nothing");

	/* paused: controls, then a subtitle under them, then neither */
	check(say(&player, 1) && refresh() && bars() == 0, "controls");
	check(say(&player, 3) && refresh() && bars() == 0, "controls and a subtitle");
	check(say(&player, 2) && refresh() && bars() == 0, "a subtitle");
	level5_subt = false;
	check(refresh() && bars() == 1, "a subtitle, but its option is off");
	check(say(&player, 1) && refresh() && bars() == 0, "controls with the subtitle option off");
	level5_osd = false;
	check(refresh() && bars() == 1, "both options off");
	level5_osd = level5_subt = true;
	refresh();
	enabled = false;
	check(refresh() && bars() == -1, "main switch off while paused: Fire OS's output");
	enabled = true;
	check(refresh() && bars() == 0, "and on again");
	level5 = false;
	check(say(&player, 0) && refresh() && bars() == 0, "level 5 off");
	level5 = true;
	check(refresh() && bars() == 1, "level 5 on");

	/* switched off, reports and options are not worth sending anything again */
	enabled = false;
	check(refresh() && !refresh(), "main switch off: sent again once");
	before = rebuilt;
	for (i = 0; i < 100; i++) {
		say(&player, i & 1 ? 0 : 2);
		check(!refresh(), "a report while switched off");
	}
	level5_subt = false;
	check(!refresh(), "an option changed while switched off");
	level5_subt = true;
	check(rebuilt == before, "nothing sent again while switched off");
	check(say(&player, 2) && !refresh(), "a subtitle while switched off");
	enabled = true;
	check(refresh() && bars() == 0 && !refresh(), "on again: once, with the subtitle seen meanwhile");
	check(say(&player, 0) && refresh() && bars() == 1, "and reports count again");

	/* cropped video with level 5 off: menus and subtitles clear the added bars too */
	level5 = false;
	height = 1600;
	before = bars_sent;
	check(refresh() && bars() == 2 && bars_sent == before + 1, "cropped video: the added bars alone");
	check(say(&player, 2) && refresh() && bars() == 0, "a subtitle on cropped video");
	check(say(&player, 1) && refresh() && bars() == 0, "controls on cropped video");
	check(bars_sent == before + 1, "zeros are not counted as bars");
	level5_osd = false;
	check(refresh() && bars() == 2, "controls, but their option is off");
	level5_osd = true;
	level5_cropped = false;
	check(say(&player, 0) && refresh() && bars() == 0 && bars_sent == before + 2, "both sources of level 5 off");
	level5 = level5_cropped = true;
	height = 2160;
	check(refresh() && bars() == 1, "back to the film's own");

	/* wrong requests change nothing */
	for (i = 0; i < 65536; i++) {
		u8 b[2] = { i, i >> 8 };

		if (b[0] == 1 && b[1] < 4)
			continue;
		if (node->fops->write(&player, (char *)b, 2, 0) != -EINVAL)
			check(0, "wrong request taken");
	}
	check(node->fops->write(&player, "\1", 1, 0) == -EINVAL && node->fops->write(&player, "\1\1\1", 3, 0) == -EINVAL, "wrong size");
	check(node->fops->write(&player, 0, 2, 0) == -EFAULT, "bad address");
	check(shown == DV_REPORTS, "still the last good report");

	/* the driver's own answer stays */
	paused_policy = 1;
	check(refresh() == 1, "the driver's own change");
	paused_policy = 0;

	/* a second app, then the player is killed while a subtitle shows */
	other = open_app();
	check(say(&player, 2) && refresh() && bars() == 0, "subtitle");
	node->fops->release(0, &other);
	check(shown == (DV_REPORTS | DV_SUBTITLE), "an app that said nothing leaves nothing behind");
	node->fops->release(0, &player);
	check(shown == 0 && refresh() && bars() == 0, "player gone: zeros again");

	/* anything but a film for this helper is not touched */
	library(1);
	check(bars() == -1, "not display-led film metadata");
	player = open_app();
	say(&player, 0);
	check(!refresh(), "no film: the driver is not asked to send anything");
	node->fops->release(0, &player);
	check(!report_lock, "lock");
	unload();
	check(!probes && !node, "unload");
	(void)before_frame;
	if (!failed)
		puts("PASS: players' reports clear level 5, also while paused, and end with the player");
	return failed;
}
