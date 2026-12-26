// SPDX-License-Identifier: GPL-2.0-or-later
/* Gazelle, for measuring only: keep the loopback capture (vdin1) from converting HDR10, HDR10+ and HLG to SDR.
 *
 * vdin_set_hdr() ends in hdr_func(VDIN1_HDR, mode, ...), with mode 2 (HDR to SDR), 0x10 (HLG to SDR) or 9 (leave as is, for SDR).
 * This makes the mode 9 every time. The picture on the display is not touched. capture.sh loads it and takes it out again.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kprobes.h>
#include <linux/kallsyms.h>
#include <linux/uaccess.h>
#include <linux/string.h>

#define LEAVE_AS_IS 9

static uint kept;	/* how often a conversion was stopped */
module_param(kept, uint, 0400);

static int before_call(struct kprobe *p, struct pt_regs *r)
{
	if ((u32)r->regs[1] != LEAVE_AS_IS)
		kept++;
	r->regs[1] = LEAVE_AS_IS;
	return 0;
}

/* where the three modes come together, two instructions before the call */
static struct kprobe probe = {
	.symbol_name = "vdin_set_hdr", .offset = 0xe8, .pre_handler = before_call,
};

static int __init vdinraw_init(void)
{
	/* mov w0, #5 / mov w1, mode / b, three times; mov x3, xzr; mov w4, wzr */
	static const u32 expected[] = { 0x528000a0, 0x52800041, 0x14000006, 0x528000a0, 0x52800121, 0x14000003,
					0x528000a0, 0x52800201, 0xaa1f03e3, 0x2a1f03e4 };
	u32 words[ARRAY_SIZE(expected)];
	unsigned long base = kallsyms_lookup_name("vdin_set_hdr");

	if (!base || probe_kernel_read(words, (void *)(base + 0xc8), sizeof(words)) || memcmp(words, expected, sizeof(words)))
		return -ENODEV;
	return register_kprobe(&probe);
}

static void __exit vdinraw_exit(void)
{
	unregister_kprobe(&probe);
}
module_init(vdinraw_init);
module_exit(vdinraw_exit);
MODULE_LICENSE("GPL");
