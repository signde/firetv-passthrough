// SPDX-License-Identifier: GPL-2.0-or-later
/* The AV1 helper's code (helper.inc, without its includes) with a model of the decoder driver: what it knows about a video,
 * and the function it reads Fire OS's request with.
 *
 * usage: test [NAME...]     without a name: all */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef unsigned int uint;
#define __init
#define __exit
#define module_param(name, type, mode)
#define MODULE_PARM_DESC(name, text)
#define MODULE_LICENSE(text)
#define module_init(fn)
#define module_exit(fn)
#define pr_warn(...) ((void)0)

struct pt_regs { unsigned long regs[31]; };
#define regs_return_value(r) ((r)->regs[0])
struct kretprobe_instance { char data[32]; };
struct kretprobe {
	struct { const char *symbol_name; } kp;
	int (*handler)(struct kretprobe_instance *ri, struct pt_regs *r);
	int (*entry_handler)(struct kretprobe_instance *ri, struct pt_regs *r);
	int maxactive;
	size_t data_size;
};
static struct kretprobe *attached;
static int attach_error;
static int register_kretprobe(struct kretprobe *p)
{
	/* A name without the driver's would also find a function of the same name elsewhere. */
	assert(!strcmp(p->kp.symbol_name, "decoder_common:get_config_int"));
	assert(p->data_size <= sizeof(((struct kretprobe_instance *)0)->data) && p->maxactive >= 2);
	if (!attach_error)
		attached = p;
	return attach_error;
}
static void unregister_kretprobe(struct kretprobe *p) { assert(p == attached); attached = NULL; }

static const char *hole, *hole_end;	/* memory that can't be read */
static long probe_kernel_read(void *to, const void *from, size_t n)
{
	const char *p = from;

	if ((uintptr_t)p < 4096 || (hole && p < hole_end && p + n > hole))
		return -EFAULT;
	memcpy(to, from, n);
	return 0;
}

#include "helper.inc"

/* The positions, written out here on their own. */
struct video {
	u32 magic;
	char a[0x158 - 4];
	int format;
	char b[0x10da8 - 0x158 - 4];
	int path;
	char c[5];
	char config[4096];
	char d[64];
};
_Static_assert(offsetof(struct video, config) == 0x10db1, "layout");

static const char keys[][64] = {
	"av1_double_write_mode", "hevc_double_write_mode", "vp9_double_write_mode", "av1_buf_width", "av1_double_write_mode2",
	"double_write_mode",
};

/* As seen on a Cube in /sys/class/vfm/map: "vdec.av1.00 dimulti.1 v4lvideo.0" and "vdec.av1.00 ionvideo" */
enum { WINDOW = 0, TV = 9 };

static struct video *video(int path, int mode)
{
	struct video *v = calloc(1, sizeof(*v));

	v->magic = 0x43454456;
	v->format = 16;
	v->path = path;
	sprintf(v->config, "av1_buf_width:256;av1_buf_height:1088;av1_double_write_mode:%d;hevc_double_write_mode:256;"
		"vp9_double_write_mode:256;av1_double_write_mode2:256;av1_max_pic_w:1920;no_head:0;", mode);
	return v;
}

/* The driver's function */
static int get_config_int(const char *config, const char *key, int *val)
{
	const char *s;

	*val = 0;
	if (!config || !key)
		return -1;
	s = strstr(config, key);
	if (!s)
		return -4;
	if (s > config && s[-1] != ';')
		return -2;
	s += strlen(key);
	if (*s != ':' || !s[1])
		return -3;
	return sscanf(s + 1, "%d", val) == 1 ? 0 : -4;
}

struct call { struct kretprobe_instance ri; const char *config, *key; int *val, ret; bool probed; };
static void enter(struct call *c)
{
	struct pt_regs r = { .regs = { (unsigned long)c->config, (unsigned long)c->key, (unsigned long)c->val } };

	memset(&c->ri, 0x5a, sizeof(c->ri));
	c->probed = attached && !attached->entry_handler(&c->ri, &r);
	c->ret = get_config_int(c->config, c->key, c->val);
}
static int leave(struct call *c)
{
	struct pt_regs r;

	memset(&r, 0xa5, sizeof(r));		/* the arguments are gone by now */
	r.regs[0] = (unsigned int)c->ret;	/* an int: the upper half isn't sign-extended */
	if (c->probed)
		assert(!attached->handler(&c->ri, &r));
	assert((int)r.regs[0] == c->ret);	/* the driver's answer stays */
	return *c->val;
}
static int ask(struct video *v, const char *key)
{
	int val = 77;
	struct call c = { .config = v->config, .key = key, .val = &val };

	enter(&c);
	return leave(&c);
}
static void counted(uint c, uint l, uint u) { assert(changed == c && left == l && unknown == u); }

static void test_tv_layer(void)
{
	assert(ask(video(TV, 256), keys[0]) == 3);
	counted(1, 0, 0);
}

static void test_app_windows_and_other_paths(void)
{
	uint n = 0;

	for (int path = 0; path <= 15; path++) {
		if (path == TV)
			continue;
		assert(ask(video(path, 256), keys[0]) == 256);
		counted(0, ++n, 0);
	}
	assert(n == 15);
}

static void test_other_requests(void)
{
	static const int modes[] = { 0, 1, 2, 3, 4, 0x10, 0x21, 0x200, 0x300, -256 };

	for (size_t i = 0; i < sizeof(modes) / sizeof(*modes); i++)
		assert(ask(video(TV, modes[i]), keys[0]) == modes[i]);
	for (size_t i = 1; i < sizeof(keys) / sizeof(*keys) - 1; i++)
		assert(ask(video(TV, 256), keys[i]) == 256);
	assert(ask(video(TV, 256), keys[5]) == 0);	/* the driver finds no such entry */
	assert(ask(video(TV, 256), NULL) == 0);
	counted(0, 0, 0);
}

static void test_failed_request(void)
{
	struct video *v = video(TV, 256);
	int val;
	struct call c = { .config = v->config, .key = keys[0], .val = &val };

	enter(&c);
	c.ret = -3;		/* whatever is in the variable then is not Fire OS's request */
	assert(leave(&c) == 256);
	counted(0, 0, 0);
}

static void test_off(void)
{
	enabled = false;
	assert(ask(video(TV, 256), keys[0]) == 256);
	enabled = true;
	assert(ask(video(TV, 256), keys[0]) == 3);
	counted(1, 0, 0);
}

static void test_unknown_structure(void)
{
	struct video *v = video(TV, 256);

	v->magic ^= 1;
	assert(ask(v, keys[0]) == 256);
	v = video(TV, 256);
	v->format = 11;
	assert(ask(v, keys[0]) == 256);
	assert(ask(video(16, 256), keys[0]) == 256);
	assert(ask(video(-1, 256), keys[0]) == 256);
	counted(0, 0, 4);
	for (int i = 0; i < 3; i++) {
		v = video(TV, 256);
		hole = (char *)v + (int[]){ 0, 0x158, 0x10da8 }[i];
		hole_end = hole + 4;
		assert(ask(v, keys[0]) == 256);
		counted(0, 0, 5 + i);
	}
}

static void test_two_at_once(void)
{
	int a, b;
	struct call full = { .config = video(TV, 256)->config, .key = keys[0], .val = &a };
	struct call window = { .config = video(WINDOW, 256)->config, .key = keys[0], .val = &b };

	enter(&full);
	enter(&window);
	assert(leave(&full) == 3 && leave(&window) == 256);
	counted(1, 1, 0);
}

static void test_load_and_unload(void)
{
	av1_exit();
	assert(!attached && ask(video(TV, 256), keys[0]) == 256);
	attach_error = -ENOENT;
	assert(av1_init() == -ENOENT && !attached);
	attach_error = 0;
	assert(!av1_init() && ask(video(TV, 256), keys[0]) == 3);
}

static const struct { const char *name; void (*run)(void); } tests[] = {
	{ "tv_layer", test_tv_layer },
	{ "app_windows_and_other_paths", test_app_windows_and_other_paths },
	{ "other_requests", test_other_requests },
	{ "failed_request", test_failed_request },
	{ "off", test_off },
	{ "unknown_structure", test_unknown_structure },
	{ "two_at_once", test_two_at_once },
	{ "load_and_unload", test_load_and_unload },
};

int main(int argc, char **argv)
{
	int ran = 0;

	for (size_t i = 0; i < sizeof(tests) / sizeof(*tests); i++) {
		bool wanted = argc < 2;

		for (int n = 1; n < argc; n++)
			wanted |= !strcmp(argv[n], tests[i].name);
		if (!wanted)
			continue;
		enabled = true;
		changed = left = unknown = 0;
		hole = NULL;
		assert(!av1_init());
		tests[i].run();
		av1_exit();
		ran++;
		printf("ok %s\n", tests[i].name);
	}
	return !ran;
}
