/* Copyright (C) 2017 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include <linux/module.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/ioctl.h>
#include <linux/signal.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/time.h>
#include <linux/delay.h>
#include <asm/bitops.h>
#include "mt8590-audacc.h"

#define AUDACC_CMD_ACC_TRIGGER			_IOW(0, 0, int)
#define AUDACC_CMD_GET_CURRENT_ACC 		_IOR(0, 1, int)
#define AUDACC_CMD_SET_BLOCK_ACC_WRITE 		_IOW(0, 2, int)

#define ACCRANGE      0xFFFFFF
#define ACC_INVALID   -1

volatile long block_event = 0;
volatile long block_acc_write_flag = 0;

DECLARE_WAIT_QUEUE_HEAD(audacc_blockacc);

volatile enum audio_irq_id ref_acc_irq_id = IRQ_NUM;
volatile enum audio_irq_id block_write_acc_irq_id = IRQ_NUM;

struct audacc_private {
	enum afe_sampling_rate fs;
};

volatile struct audacc_private *audacc_priv = NULL;

static inline u32 acc_distance(u32 first, u32 second, u32 range)
{
	if (second < first)
		return first - second;
	else
		return range + first - second;
}

static int audacc_open(struct inode *node, struct file *filp)
{
	struct audacc_private *priv;
	pr_debug("%s()\n", __func__);
	if (audacc_priv) {
		pr_err("%s() error: audacc is running\n", __func__);
		goto error;
	}
	priv = kzalloc(sizeof(struct audacc_private), GFP_KERNEL);
	if (!priv) {
		pr_err("%s() error: kzalloc audacc_private failed\n", __func__);
		goto alloc_priv_error;
	}
	audacc_priv = priv;
	filp->private_data = priv;
	a1sys_start(AUD1PLL, NULL, 1);
	enable_pll(AUD2PLL, "AUDIO");
	enable_clock(MT_CG_AUDIO_A2SYS, "AUDIO");
	return 0;

alloc_priv_error:
error:
	return -EPERM;
}

static int audacc_release(struct inode *node, struct file *filp)
{
	struct audrtc_private *priv = filp->private_data;
	if (!priv)
		return -ENOMEM;
	pr_debug("%s()\n", __func__);
	audio_irq_enable(ref_acc_irq_id, 0);
	asys_irq_release(ref_acc_irq_id);
	ref_acc_irq_id = IRQ_NUM;
	audio_irq_enable(block_write_acc_irq_id, 0);
	asys_irq_release(block_write_acc_irq_id);
	block_write_acc_irq_id = IRQ_NUM;
	audacc_priv = NULL;
	kzfree(priv);
	filp->private_data = NULL;
	disable_clock(MT_CG_AUDIO_A2SYS, "AUDIO");
	disable_pll(AUD2PLL, "AUDIO");
	a1sys_start(AUD1PLL, NULL, 0);
	return 0;
}

static long audacc_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	struct audacc_private *priv = filp->private_data;
	pr_debug("%s() cmd=0x%08x, arg=0x%lx\n", __func__, cmd, arg);
	switch (cmd) {
	case AUDACC_CMD_ACC_TRIGGER:
		if (arg) {
			struct audio_irq_config config = {
				.mode = fs_enum(arg),
				.init_val = ACCRANGE
			};
			if (IRQ_NUM == ref_acc_irq_id)
				ref_acc_irq_id = asys_irq_acquire();
			audio_irq_configurate(ref_acc_irq_id, &config);
			if (audio_irq_enable(ref_acc_irq_id, 1) != 0) {
				asys_irq_release(ref_acc_irq_id);
				ref_acc_irq_id = IRQ_NUM;
				return -EINVAL;
			}
			priv->fs = config.mode;
		} else {
			audio_irq_enable(ref_acc_irq_id, 0);
			asys_irq_release(ref_acc_irq_id);
			ref_acc_irq_id = IRQ_NUM;
			audio_irq_enable(ref_acc_irq_id, 0);
			asys_irq_release(ref_acc_irq_id);
			ref_acc_irq_id = IRQ_NUM;
		}
		break;
	case AUDACC_CMD_GET_CURRENT_ACC: {
		unsigned long ret;
		u32 cur_acc;
		if (!arg)
			return -EFAULT;
		cur_acc = audio_irq_cnt_mon(ref_acc_irq_id);
		ret = copy_to_user((void __user *)(arg), (void *)(&cur_acc), sizeof(u32));
		if (ret != 0)
			return -EFAULT;
		}
		break;
	case AUDACC_CMD_SET_BLOCK_ACC_WRITE: {
		u32 cur_acc;
		block_acc_write_flag = 1;
		block_event = 0;
		if (ref_acc_irq_id == IRQ_NUM) {
			pr_err("%s() error: AUDACC_CMD_SET_BLOCK_ACC_WRITE, acc is not running\n", __func__);
			return -EPERM;
		}
		if (arg > ACCRANGE || arg < 0x1) {
			pr_err("%s() error: AUDACC_CMD_SET_BLOCK_ACC_WRITE, bad acc value: 0x%08lx\n", __func__, arg);
			return -EINVAL;
		}
		if (block_write_acc_irq_id != IRQ_NUM) {
			pr_err("%s() error: AUDACC_CMD_SET_BLOCK_ACC_WRITE, block write acc is running, can't set new target acc\n", __func__);
			return -EBUSY;
		}

		block_write_acc_irq_id = asys_irq_acquire();
		if (block_write_acc_irq_id == IRQ_NUM) {
			pr_err("%s() error: AUDACC_CMD_SET_BLOCK_ACC_WRITE, no more asys irq\n", __func__);
			return -EINVAL;
		}

		/******** must be fast enough (start) ********/
		cur_acc = audio_irq_cnt_mon(ref_acc_irq_id);
		if (cur_acc == 0) {
			asys_irq_release(block_write_acc_irq_id);
			block_write_acc_irq_id = IRQ_NUM;
			pr_err("%s() error: AUDACC_CMD_SET_BLOCK_ACC_WRITE, acc mon is busy\n", __func__);
			return -EINVAL;
		}
		{
			struct audio_irq_config config = {
				.mode = priv->fs,
				.init_val = acc_distance(cur_acc, arg, 0xffffff)
			};
			audio_irq_configurate(block_write_acc_irq_id, &config);
			if (audio_irq_enable(block_write_acc_irq_id, 1) != 0) {
				asys_irq_release(block_write_acc_irq_id);
				block_write_acc_irq_id = IRQ_NUM;
				return -EINVAL;
			}
		}
		/******** must be fast enough (end) ********/
		wait_event_interruptible(audacc_blockacc, (block_event != 0));/*ture:no wait, false :wait*/
		block_acc_write_flag = 0;
		break;
	}
	default:
		pr_err("%s() error: unknown audacc cmd 0x%08x\n", __func__, cmd);
		return -EINVAL;
	}
	return 0;
}

static const struct file_operations audacc_fops = {
	.owner = THIS_MODULE,
	.open = audacc_open,
	.release = audacc_release,
	.unlocked_ioctl = audacc_ioctl,
	.write = NULL,
	.read = NULL,
	.flush = NULL,
	.fasync = NULL,
	.mmap = NULL
};

static struct miscdevice audacc_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "audacc",
	.fops = &audacc_fops,
};

static int audacc_mod_init(void)
{
	int ret;
	pr_debug("%s()\n", __func__);
	ret = misc_register(&audacc_device);
	if (ret) {
		pr_err("%s() error: misc_register audacc failed %d\n", __func__, ret);
		return ret;
	}
	init_waitqueue_head(&audacc_blockacc);
	return 0;
}

static void audacc_mod_exit(void)
{
	int ret;
	pr_debug("%s()\n", __func__);
	ret = misc_deregister(&audacc_device);
	if (ret)
		pr_err("%s() error: misc_deregister audacc failed %d\n", __func__, ret);
}
module_init(audacc_mod_init);
module_exit(audacc_mod_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("audacc driver");
