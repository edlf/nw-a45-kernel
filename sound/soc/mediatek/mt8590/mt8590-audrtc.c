/*
 * Copyright 2016,2017 Sony Corporation
 */
/* Copyright (c) 2011-2013, The Linux Foundation. All rights reserved.
 * Copyright (C) 2015-2017 MediaTek Inc.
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
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/time.h>
#include <cust_eint.h>
#include <mach/eint.h>
#include <mach/mt_gpio.h>
#include <asm/bitops.h>
#include "mt8590-afe.h"
#include "mt8590-audrtc.h"
#include "mt8590-memif.h"
#include <asm/div64.h>

#if SUPPORT_TARGET_SYSCLK
#include <linux/slab.h>
#include <mach/mt_gpt.h>
#define AUDRTC_CMD_SET_TARGET_SYSCLK _IOW(0, 16, int)
#define AUDRTC_CMD_CANCEL_TARGET_SYSCLK _IOW(0, 17, int)
#define AUDRTC_GPT_ID GPT2
static unsigned long long target_sysclk_value = 0ull;
static unsigned long long target_sysclk_current = 0ull;
s32 target_sysclk_running = 0;
#endif
#define FIQ_TEST 1

#define SUPPORT_GET_SCHED_CLOCK
/*#define PACKETBUFSIZE 100*/
#define ACCRANGE      0xFFFFFF


#ifdef CUST_EINT_WIFI_6625_TSF_NUM
#undef CUST_EINT_WIFI_6625_TSF_NUM
#endif
#define CUST_EINT_WIFI_6625_TSF_NUM	(3)

#ifdef CUST_EINT_WIFI_6630_TSF_NUM
#undef CUST_EINT_WIFI_6630_TSF_NUM
#endif
#define CUST_EINT_WIFI_6630_TSF_NUM	(0)

#define AUDRTC_CMD_ACC_TRIGGER			_IOW(0, 0, int)
#define AUDRTC_CMD_SET_TARGET_ACC		_IOW(0, 1, int)
#define AUDRTC_CMD_GET_PACKET			_IOR(0, 2, int)
#define AUDRTC_CMD_GET_TARGET_ACC_STATUS	_IOR(0, 3, int)
#ifdef SUPPORT_GET_SCHED_CLOCK
#define AUDRTC_CMD_GET_SCHED_CLOCK		_IOR(0, 4, int)
#endif
#define AUDRTC_CMD_SET_MODE			_IOW(0, 5, int)
#define AUDRTC_CMD_CANCEL_TARGET_ACC    	_IOW(0, 6, int)

#if NEW_ACC
/*New ACC Feature interface*/
#define AUDRTC_CMD_SET_TARGET_ACC_DISTANCE 	_IOW(0, 7, int)
#define AUDRTC_CMD_GET_CURRENT_ACC 		_IOR(0, 8, int)
#define AUDRTC_CMD_SET_I2SPORT_EFFECT_ACC 	_IOW(0, 9, int)

#define ACC_INVALID   -1

s32 sync_error_curacc = ACC_INVALID;
s32 sync_error_targetacc = ACC_INVALID;

/*i2s_no set vaule need follow enum afe_mem_interface*/
/*eg,DL1:set 0x1,DL2:set 0x2....DL6:set 0x20*/
u32 i2s_no = 0;
#endif



static DEFINE_MUTEX(packet_lock);

struct audrtc_packet {
	u32 acc; /* target_acc_result(8bit) << 24 | acc(24bit) */
	u32 clk_info_0;/*bt:current_bt_clk,wlan:tsf LSB32bit */
	u32 clk_info_1;/*bt:intrasolt_offset,wlan:tsf MSB32bit*/
	u32 btwlanflag;/*bt:!0, wlan:0*/
	u32 tv_sec;
	u32 tv_usec;
#if NEW_ACC
	s32 sync_error; /*asys interrupt latency*/
#endif
#if SUPPORT_TARGET_SYSCLK
	s32 sync_error_sysclk; /*gpt interrupt latency*/
#endif
};

#ifdef SUPPORT_GET_SCHED_CLOCK
struct audrtc_timeval {
	u32 tv_sec;
	u32 tv_usec;
};
#endif

#define AUDRTC_SYSTIME_RECV_TSF_INT	0

#if !FIQ_TEST
static DECLARE_WAIT_QUEUE_HEAD(audrtc_wq);
#endif

struct audrtc_private {
	enum afe_sampling_rate fs;
	u32 acc_int;
	struct timeval tv_int;
	struct audrtc_packet packet;
	struct fasync_struct *fasync_queue;
	unsigned long long systime[3];  /* system time when TSF isr is triggered */
	volatile long event;
#if NEW_ACC
	s32 sync_error; /*asys interrupt latency*/
#endif

};

volatile struct audrtc_private *audrtc_priv;

#define BIT_AUDRTC_MSG_QUIT		(24)		// Modified 0 -> 24 at 20160419 by Sony
#define AUDRTC_MSG_QUIT			(0x1 << BIT_AUDRTC_MSG_QUIT)
#define BIT_AUDRTC_MSG_NOTIFY		(25)	// Modified 0 -> 25 at 20160419 by Sony
#define AUDRTC_MSG_NOTIFY		(0x1 << BIT_AUDRTC_MSG_NOTIFY)
#define BIT_AUDRTC_MSG_NOTIFY_6630	(26)	// Modified 0 -> 26 at 20160419 by Sony
#define AUDRTC_MSG_NOTIFY_6630		(0x1 << BIT_AUDRTC_MSG_NOTIFY_6630)

typedef int (*pf_get_latched_tsf)(unsigned int *ptr);

static pf_get_latched_tsf pf_get_TSF_media_sync;
static pf_get_latched_tsf pf_get_BTCLK_media_sync;

void register_get_TSF_for_media_synchronization_handler(pf_get_latched_tsf handler)
{
	pr_debug("%s()n", __func__);
	pf_get_TSF_media_sync = handler;
}
void register_get_BTCLK_for_media_synchronization_handler(pf_get_latched_tsf handler)
{
	pr_debug("%s()n", __func__);
	pf_get_BTCLK_media_sync = handler;
}
EXPORT_SYMBOL(register_get_TSF_for_media_synchronization_handler);
EXPORT_SYMBOL(register_get_BTCLK_for_media_synchronization_handler);

static pf_get_latched_tsf pf_get_6630_TSF_media_sync;

void register_get_6630_TSF_for_media_synchronization_handler(pf_get_latched_tsf handler)
{
	pr_debug("%s()n", __func__);
	pf_get_6630_TSF_media_sync = handler;
}
EXPORT_SYMBOL(register_get_6630_TSF_for_media_synchronization_handler);

enum audio_irq_id rtc_aud_irq_id = IRQ_NUM;

volatile int target_acc_result = TARGET_ACC_IDLE;
volatile enum audio_irq_id target_acc_irq_id = IRQ_NUM;

static volatile int rtcthreadrun = 0;

/*volatile struct audrtc_packet packetbuf[PACKETBUFSIZE];
unsigned int bufRdx = 0;*/

/*bt just use 6625 new path . wlan both 6625 and 6630*/
volatile static int btwlan = 0; /*0:wlan,1:bt */



static inline u32 acc_distance(u32 first, u32 second, u32 range)
{
	if (second < first)
		return first - second;
	else
		return range + first - second;
}

static int audrtc_thread(void *data)
{

	struct audrtc_private *priv = data;

	rtcthreadrun = 1;

	if (btwlan) { /*bt*/
		for (;;) {
#if FIQ_TEST
			while (priv->event == 0)
				msleep(10);
#else
			wait_event_interruptible(audrtc_wq, (priv->event != 0));
#endif
			/*while (bufRdx != (priv->event & 0xff)) *//*buffer has data,	send it all*/
			if (test_and_clear_bit(BIT_AUDRTC_MSG_NOTIFY, &priv->event)) {
				unsigned int tsf_info[8] = {0};
				if (pf_get_BTCLK_media_sync)   // Restored for bt mode at 20160419 by Sony
					pf_get_BTCLK_media_sync(tsf_info);
				else
					pr_err("%s() BTCLK func handler is not registered\n", __func__);
				mutex_lock(&packet_lock);
				priv->packet.acc = priv->acc_int & 0x00ffffff;/*packetbuf[bufRdx].acc & 0x00ffffff;*/
				priv->packet.acc |= target_acc_result << TARGET_ACC_RESULT_OFFSET;
				if (sync_error_curacc == ACC_INVALID || sync_error_curacc == 0)
					priv->packet.sync_error = ACC_INVALID;
				else {
					priv->packet.sync_error = acc_distance(sync_error_targetacc, sync_error_curacc, ACCRANGE);
				}

				priv->packet.btwlanflag = tsf_info[5];/*packetbuf[bufRdx].btwlanflag;*/
				priv->packet.clk_info_0 = tsf_info[2];/*packetbuf[bufRdx].clk_info_0;*/
				priv->packet.clk_info_1 = tsf_info[3];/*packetbuf[bufRdx].clk_info_1;*/
				priv->packet.tv_sec = priv->tv_int.tv_sec;/*packetbuf[bufRdx].tv_sec;*/
				priv->packet.tv_usec = priv->tv_int.tv_usec;/*packetbuf[bufRdx].tv_usec;*/
				mutex_unlock(&packet_lock);
				sync_error_curacc = ACC_INVALID;
				target_acc_result = TARGET_ACC_IDLE;
				pr_debug("%s() notify acc=0x%08x, clk_info_0=0x%08x, clk_info_1=0x%08x, btwlanflag=0x%08x\n",
					 __func__,
					 priv->packet.acc, priv->packet.clk_info_0, priv->packet.clk_info_1, priv->packet.btwlanflag);
				if (priv->fasync_queue)
					kill_fasync(&priv->fasync_queue, SIGIO, POLL_OUT);
				test_and_clear_bit(BIT_AUDRTC_MSG_NOTIFY, &priv->event);

				/*	bufRdx++;
					if (bufRdx == PACKETBUFSIZE)
						bufRdx = 0;*/

			}
			if (test_and_clear_bit(BIT_AUDRTC_MSG_QUIT, &priv->event)) { // Added at 20160419 by Sony
				pr_debug("%s() receive event: BIT_AUDRTC_MSG_QUIT\n", __func__);
				break;
			}

		}

	} else { /*wlan*/
		for (;;) {
#if FIQ_TEST
			while (priv->event == 0 &&
			       !(target_acc_result & TARGET_ACC_COMES))
				msleep(10);
			if (target_acc_result & TARGET_ACC_COMES) {
				mutex_lock(&packet_lock);
				priv->packet.acc &= 0x00ffffff;
				priv->packet.acc |= target_acc_result << TARGET_ACC_RESULT_OFFSET;
				if (sync_error_curacc == ACC_INVALID || sync_error_curacc == 0)
					priv->packet.sync_error = ACC_INVALID;
				else {
					priv->packet.sync_error = acc_distance(sync_error_targetacc, sync_error_curacc, ACCRANGE);
				}
#if SUPPORT_TARGET_SYSCLK
				if (target_sysclk_current > target_sysclk_value
			  	    && (target_sysclk_current - target_sysclk_value) < 0x0000000080000000) {
					priv->packet.sync_error_sysclk = (s32)(target_sysclk_current - target_sysclk_value);
				} else {
					priv->packet.sync_error_sysclk = ACC_INVALID;
				}
#endif
				mutex_unlock(&packet_lock);
				pr_notice("%s() TargetAcc Result store %d\n", __func__, target_acc_result);
				sync_error_curacc = ACC_INVALID;
				target_acc_result = TARGET_ACC_IDLE;
				if (priv->fasync_queue)
					kill_fasync(&priv->fasync_queue, SIGIO, POLL_OUT);
			}
#else
			wait_event_interruptible(audrtc_wq, (priv->event != 0));
#endif
			if (test_and_clear_bit(BIT_AUDRTC_MSG_QUIT, &priv->event)) {
				pr_debug("%s() receive event: BIT_AUDRTC_MSG_QUIT\n", __func__);
				break;
			}
			if (test_and_clear_bit(BIT_AUDRTC_MSG_NOTIFY, &priv->event)) {

				unsigned int tsf_info[8] = {0};
				pr_debug("%s() receive event: BIT_AUDRTC_MSG_NOTIFY\n", __func__);
				if (pf_get_TSF_media_sync)
					pf_get_TSF_media_sync(tsf_info);
				else
					pr_err("%s() TSF func handler is not registered\n", __func__);

				mutex_lock(&packet_lock);
				priv->packet.tv_sec = priv->tv_int.tv_sec;
				priv->packet.tv_usec = priv->tv_int.tv_usec;
				priv->packet.acc &= 0xff000000;
				priv->packet.acc |= (priv->acc_int & 0x00ffffff);
				priv->packet.clk_info_0 = tsf_info[2] /* (((u64)tsf_info[3]) << 32) | ((u64)tsf_info[2]) */;
				priv->packet.clk_info_1 = tsf_info[3];
				priv->packet.btwlanflag = tsf_info[5];
				mutex_unlock(&packet_lock);
				pr_debug("%s() notify acc=0x%08x, clk_info_0=0x%08x, clk_info_1=0x%08x, btwlanflag=0x%08x\n",
					 __func__,
					 priv->packet.acc, priv->packet.clk_info_0, priv->packet.clk_info_1, priv->packet.btwlanflag);
				if (priv->fasync_queue)
					kill_fasync(&priv->fasync_queue, SIGIO, POLL_OUT);

				test_and_clear_bit(BIT_AUDRTC_MSG_NOTIFY, &priv->event);

			}
			if (test_and_clear_bit(BIT_AUDRTC_MSG_NOTIFY_6630, &priv->event)) {
				unsigned int tsf_info[8] = {0};
				pr_debug("%s() receive event: BIT_AUDRTC_MSG_NOTIFY_6630\n", __func__);
				if (pf_get_6630_TSF_media_sync)
					pf_get_6630_TSF_media_sync(&tsf_info);
				else
					pr_err("%s() 6630 TSF func handler is not registered\n", __func__);
				mutex_lock(&packet_lock);
				priv->packet.tv_sec = priv->tv_int.tv_sec;
				priv->packet.tv_usec = priv->tv_int.tv_usec;
				priv->packet.acc &= 0xff000000;
				priv->packet.acc |= (priv->acc_int & 0x00ffffff);
				priv->packet.clk_info_0 = tsf_info[2];
				mutex_unlock(&packet_lock);
				pr_debug("%s() notify 6630 acc=0x%08x,clk_info_0=0x%08x\n", __func__, priv->packet.acc,
					 priv->packet.clk_info_0);
				if (priv->fasync_queue)
					kill_fasync(&priv->fasync_queue, SIGIO, POLL_OUT);

				test_and_clear_bit(BIT_AUDRTC_MSG_NOTIFY_6630, &priv->event);
			}
		}
	}
	rtcthreadrun = 0;
	return 0;
}

#if FIQ_TEST
static void audrtc_fiq_isr(void *arg, void *regs, void *svc_sp)
{
	unsigned long long t, sec, usec, res;
	/*unsigned int tsf_info[8] = {0};*/

	if (!audrtc_priv) {
		mt_eint_unmask(CUST_EINT_WIFI_6625_TSF_NUM);
		return;
	}

	t = sched_clock(); /*ns*/
	res = do_div(t, 1000000000);
	sec = t;
	do_div(res, 1000);
	usec = res;
#if 0 /*bt not use buffer , and fiq can not use call back function(ALPS03045357)*/
	if (btwlan) { /*bt*/
		if (pf_get_BTCLK_media_sync)   // Restored for bt mode at 20160419 by Sony
			pf_get_BTCLK_media_sync(tsf_info);

		packetbuf[audrtc_priv->event].acc = audio_irq_cnt_mon(rtc_aud_irq_id);
		packetbuf[audrtc_priv->event].tv_sec = sec;
		packetbuf[audrtc_priv->event].tv_usec = usec;
		packetbuf[audrtc_priv->event].clk_info_0 = tsf_info[2];
		packetbuf[audrtc_priv->event].clk_info_1 = tsf_info[3];
		packetbuf[audrtc_priv->event].btwlanflag = tsf_info[5];
		audrtc_priv->event++;
		if (PACKETBUFSIZE == audrtc_priv->event)
			audrtc_priv->event = 0;
	} else { //wlan
		audrtc_priv->acc_int = audio_irq_cnt_mon(rtc_aud_irq_id);
		audrtc_priv->tv_int.tv_sec = sec;
		audrtc_priv->tv_int.tv_usec = usec;
		audrtc_priv->event |= AUDRTC_MSG_NOTIFY;
	}
#else
	audrtc_priv->acc_int = audio_irq_cnt_mon(rtc_aud_irq_id);
	audrtc_priv->tv_int.tv_sec = sec;
	audrtc_priv->tv_int.tv_usec = usec;
	audrtc_priv->event |= AUDRTC_MSG_NOTIFY;
#endif

	mt_eint_unmask(CUST_EINT_WIFI_6625_TSF_NUM);
}
static void audrtc_fiq_isr_6630(void *arg, void *regs, void *svc_sp)
{
	unsigned long long t, sec, usec, res;
	if (!audrtc_priv) {
		mt_eint_unmask(CUST_EINT_WIFI_6630_TSF_NUM);
		return;
	}
	audrtc_priv->acc_int = audio_irq_cnt_mon(rtc_aud_irq_id);
	t = sched_clock();
	res = do_div(t, 1000000000);
	sec = t;
	do_div(res, 1000);
	usec = res;
	audrtc_priv->tv_int.tv_sec = sec;
	audrtc_priv->tv_int.tv_usec = usec;
	audrtc_priv->event |= AUDRTC_MSG_NOTIFY_6630;
	mt_eint_unmask(CUST_EINT_WIFI_6630_TSF_NUM);
}
#else
static void audrtc_irq_isr(void)
{
	unsigned long long t;
	if (!audrtc_priv) {
		pr_warn("%s() audrtc is not running\n", __func__);
		return;
	}
	t = sched_clock();
	do_gettimeofday(&audrtc_priv->tv_int);
	audrtc_priv->acc_int = audio_irq_cnt_mon(rtc_aud_irq_id);
	audrtc_priv->event |= AUDRTC_MSG_NOTIFY;
	wake_up_interruptible(&audrtc_wq);
	audrtc_priv->systime[AUDRTC_SYSTIME_RECV_TSF_INT] = t;
}
static void audrtc_irq_isr_6630(void)
{
	unsigned long long t;
	if (!audrtc_priv) {
		pr_warn("%s() audrtc is not running\n", __func__);
		return;
	}
	t = sched_clock();
	do_gettimeofday(&audrtc_priv->tv_int);
	audrtc_priv->acc_int = audio_irq_cnt_mon(rtc_aud_irq_id);
	audrtc_priv->event |= AUDRTC_MSG_NOTIFY_6630;
	wake_up_interruptible(&audrtc_wq);
	audrtc_priv->systime[AUDRTC_SYSTIME_RECV_TSF_INT] = t;
}
#endif

static int audrtc_fasync(int fd, struct file *filp, int on)
{
	struct audrtc_private *priv = filp->private_data;
	if (!priv)
		return -EFAULT;
	pr_debug("%s()\n", __func__);
	return fasync_helper(fd, filp, on, &priv->fasync_queue);
}


static int audrtc_open(struct inode *node, struct file *filp)
{
	struct task_struct *t;
	struct audrtc_private *priv;
	int timeout = 5000;/*5s quit*/
	pr_debug("%s()\n", __func__);
	if (audrtc_priv) {
		pr_err("%s() error: audrtc is running\n", __func__);
		goto error;
	}
	priv = kzalloc(sizeof(struct audrtc_private), GFP_KERNEL);
	if (!priv) {
		pr_err("%s() error: kzalloc audrtc_private failed\n", __func__);
		goto alloc_priv_error;
	}
	t = kthread_run(audrtc_thread, priv, "audrtc_thread");
	if (IS_ERR(t)) {
		pr_err("%s() error: kthread_run return 0x%p\n", __func__, t);
		goto create_thread_error;
	}
	while (!rtcthreadrun && (--timeout != 0))
		msleep(1);

	if (timeout == 0) {
		pr_err("%s() error: rtcthreadrun can not run\n", __func__);
		goto create_thread_error;
	}
	/*	bufRdx = 0; // Added at 20160419 by Sony*/
#if NEW_ACC
	sync_error_targetacc = ACC_INVALID;
	sync_error_curacc = ACC_INVALID;
#endif
	filp->private_data = priv;
	audrtc_priv = priv;
	target_acc_result = TARGET_ACC_IDLE;
#if SUPPORT_TARGET_SYSCLK
	target_sysclk_running = 0;
	target_sysclk_value = 0ull;
	target_sysclk_current = 0ull;
#endif
	a1sys_start(AUD1PLL, NULL, 1);
	enable_pll(AUD2PLL, "AUDIO");
	enable_clock(MT_CG_AUDIO_A2SYS, "AUDIO");
	return 0;
create_thread_error:
	kzfree(priv);
alloc_priv_error:
error:
	return -EPERM;
}

static int audrtc_release(struct inode *node, struct file *filp)
{
	struct audrtc_private *priv = filp->private_data;
	pr_debug("%s()\n", __func__);
	if (!priv)
		return -ENOMEM;
	audio_irq_enable(rtc_aud_irq_id, 0);
	asys_irq_release(rtc_aud_irq_id);
	rtc_aud_irq_id = IRQ_NUM;
	unsigned long flags;
	spin_lock_irqsave(&sync_trigger_delay_lock, flags);
	audio_irq_enable(target_acc_irq_id, 0);
	asys_irq_release(target_acc_irq_id);
	target_acc_irq_id = IRQ_NUM;
	spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
	/* Changed to use AUDRTC_MSG_QUIT for BT and WLAN at 20160419 by Sony
	if(btwlan)
		priv->event = 0;
	else */
	priv->event |= AUDRTC_MSG_QUIT;
#if !FIQ_TEST
	wake_up_interruptible(&audrtc_wq);
#endif
	audrtc_fasync(-1, filp, 0);
	while (rtcthreadrun)
		msleep(2);
	audrtc_priv = NULL;
	kzfree(priv);
	filp->private_data = NULL;

	disable_clock(MT_CG_AUDIO_A2SYS, "AUDIO");
	disable_pll(AUD2PLL, "AUDIO");
	a1sys_start(AUD1PLL, NULL, 0);
	return 0;
}

#if SUPPORT_TARGET_SYSCLK
static void audrtc_target_sysclk_isr(unsigned long data) {
	 unsigned int idx;
	unsigned long flags;
	spin_lock_irqsave(&sync_trigger_delay_lock, flags);

	for (idx = 0; idx < total_playback_num; idx++) {
		afe_memif_enable(rtc_multi[idx].memiftargetacc, 1);
		audio_irq_enable(rtc_multi[idx].targetaccirqid, 1);
	}
	target_sysclk_current = sched_clock();
	if (total_playback_num > 0) {
		target_acc_result = TARGET_ACC_COMES | TARGET_ACC_OK;
		pr_notice("%s() TargetAccHasCome:Success!!!!\n", __func__);
	} else {
		target_acc_result = TARGET_ACC_COMES | TARGET_ACC_FAILED;
		pr_notice("%s() TargetAccHasCome:Fail!!!!\n", __func__);
	}
	total_playback_num = 0;
	free_gpt(AUDRTC_GPT_ID);
	target_sysclk_running = 0;

	spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
}
#endif
static long audrtc_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	unsigned long flags;
	struct audrtc_private *priv = filp->private_data;
	pr_debug("%s() cmd=0x%08x, arg=0x%lx\n", __func__, cmd, arg);
	if (!priv)
		return -ENOMEM;
	switch (cmd) {
	case AUDRTC_CMD_ACC_TRIGGER:
		if (arg) {
			struct audio_irq_config config = {
				.mode = fs_enum(arg),
				.init_val = ACCRANGE
			};
			if (IRQ_NUM == rtc_aud_irq_id)
				rtc_aud_irq_id = asys_irq_acquire();
			audio_irq_configurate(rtc_aud_irq_id, &config);
			if (audio_irq_enable(rtc_aud_irq_id, 1) != 0) {
				asys_irq_release(rtc_aud_irq_id);
				rtc_aud_irq_id = IRQ_NUM;
				return -EINVAL;
			}
			priv->fs = config.mode;
		} else {
			audio_irq_enable(rtc_aud_irq_id, 0);
			asys_irq_release(rtc_aud_irq_id);
			rtc_aud_irq_id = IRQ_NUM;
			spin_lock_irqsave(&sync_trigger_delay_lock, flags);
			audio_irq_enable(target_acc_irq_id, 0);
			asys_irq_release(target_acc_irq_id);
			target_acc_irq_id = IRQ_NUM;
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
		}
		break;
	case AUDRTC_CMD_GET_PACKET: {
		unsigned long ret;
		struct audrtc_packet tmppacket;
		if (!arg)
			return -EFAULT;

		spin_lock_irqsave(&packet_get, flags);
		memcpy(&tmppacket, &priv->packet, sizeof(struct audrtc_packet));
		priv->packet.acc &= 0x00ffffff;
		priv->packet.sync_error = ACC_INVALID;
#if SUPPORT_TARGET_SYSCLK
		priv->packet.sync_error_sysclk = ACC_INVALID;
#endif
		spin_unlock_irqrestore(&packet_get, flags);

		ret = copy_to_user((void __user *)(arg), (void *)(&tmppacket), sizeof(struct audrtc_packet));
		if (ret != 0)
			return -EFAULT;
		break;
	}
	case AUDRTC_CMD_SET_TARGET_ACC: {
		u32 cur_acc;
		if (rtc_aud_irq_id == IRQ_NUM) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, acc is not running\n", __func__);
			return -EPERM;
		}
		if (arg > 0xffffff || arg < 0x1) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, bad acc value: 0x%08lx\n", __func__, arg);
			return -EINVAL;
		}
		if (target_acc_result != TARGET_ACC_IDLE) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, target acc result is not notified\n", __func__);
			return -EBUSY;
		}
		if (priv->packet.acc & 0xff000000) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, target acc result is not got by app\n", __func__);
			return -EBUSY;
		}

		spin_lock_irqsave(&sync_trigger_delay_lock, flags);
		if (target_acc_irq_id != IRQ_NUM) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, target acc is running, can't set new target acc\n", __func__);
			return -EBUSY;
		}

		target_acc_irq_id = asys_irq_acquire();
		if (target_acc_irq_id == IRQ_NUM) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, no more asys irq\n", __func__);
			return -EINVAL;
		}

#if NEW_ACC
		sync_error_targetacc = arg;
#endif
		/******** must be fast enough (start) ********/
		cur_acc = audio_irq_cnt_mon(rtc_aud_irq_id);
		if (cur_acc == 0) {
			asys_irq_release(target_acc_irq_id);
			target_acc_irq_id = IRQ_NUM;
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC, acc mon busy\n", __func__);
			return -EINVAL;
		}
		{
			struct audio_irq_config config = {
				.mode = priv->fs,
				.init_val = acc_distance(cur_acc, arg, 0xffffff)
			};
			audio_irq_configurate(target_acc_irq_id, &config);
			if (audio_irq_enable(target_acc_irq_id, 1) != 0) {
				asys_irq_release(target_acc_irq_id);
				target_acc_irq_id = IRQ_NUM;
				spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
				return -EINVAL;
			}
		}
		/******** must be fast enough (end) ********/
		spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
		break;
	}
	case AUDRTC_CMD_GET_TARGET_ACC_STATUS: {
		int status;
		if (!arg)
			return -EFAULT;
		spin_lock_irqsave(&sync_trigger_delay_lock, flags);
		status = (target_acc_irq_id == IRQ_NUM) ? 0 : 1;
#if SUPPORT_TARGET_SYSCLK
		if (target_sysclk_running)
		  status = 2;
#endif
		spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
		if (copy_to_user((void __user *)(arg), (void *)(&status), sizeof(status)) != 0)
			return -EFAULT;
		break;
	}
#ifdef SUPPORT_GET_SCHED_CLOCK
	case AUDRTC_CMD_GET_SCHED_CLOCK: {
		unsigned long ret;
		unsigned long long t, sec, usec, res;
		struct audrtc_timeval tv;
		if (!arg)
			return -EFAULT;
		t = sched_clock();
		res = do_div(t, 1000000000);
		sec = t;
		do_div(res, 1000);
		usec = res;
		tv.tv_sec = (u32)sec;
		tv.tv_usec = (u32)usec;
		ret = copy_to_user((void __user *)(arg), (void *)(&tv), sizeof(tv));
		if (ret != 0)
			return -EFAULT;
		break;
	}
#endif
#ifdef AUDRTC_CMD_SET_MODE
	case AUDRTC_CMD_SET_MODE:
		btwlan = arg;
		pr_notice("%s() AUDRTC_CMD_SET_MODE, btwlan=%d\n", __func__, btwlan);
		break;
#endif
	case AUDRTC_CMD_CANCEL_TARGET_ACC: {
		spin_lock_irqsave(&sync_trigger_delay_lock, flags);
		int idx;
		for (idx = 0; idx < total_playback_num; idx++) {
			afe_memif_enable(rtc_multi[idx].memiftargetacc, 1);
			audio_irq_enable(rtc_multi[idx].targetaccirqid, 1);
		}
		total_playback_num = 0;
		audio_irq_enable(target_acc_irq_id, 0);
		asys_irq_release(target_acc_irq_id);
		target_acc_irq_id = IRQ_NUM; /* let trigger go */
		spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
		pr_notice("%s() AUDRTC_CMD_CANCEL_TARGET_ACC\n", __func__);
		break;
	}

#if NEW_ACC
	case AUDRTC_CMD_SET_TARGET_ACC_DISTANCE: {
		u32 cur_acc;
		if (rtc_aud_irq_id == IRQ_NUM) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC_DISTANCE, acc is not running\n", __func__);
			return -EPERM;
		}
		spin_lock_irqsave(&sync_trigger_delay_lock, flags);
		if (target_acc_irq_id != IRQ_NUM) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC_DISTANCE, target acc is running, can't set new target acc\n", __func__);
			return -EBUSY;
		}
		target_acc_irq_id = asys_irq_acquire();
		if (target_acc_irq_id == IRQ_NUM) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_ACC_DISTANCE, no more asys irq\n", __func__);
			return -EINVAL;
		}

		/******** must be fast enough (start) ********/
		struct audio_irq_config config = {
			.mode = priv->fs,
			.init_val = arg
		};
		pr_notice("%s() AUDRTC_CMD_SET_TARGET_ACC_DISTANCE, fs=%d, acc_distance=0x%08x\n", __func__, config.mode,
			  config.init_val);
		audio_irq_configurate(target_acc_irq_id, &config);
		if (audio_irq_enable(target_acc_irq_id, 1) != 0) {
			asys_irq_release(target_acc_irq_id);
			target_acc_irq_id = IRQ_NUM;
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			return -EINVAL;
		}
		/******** must be fast enough (end) ********/
		spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
		break;
	}
	case AUDRTC_CMD_GET_CURRENT_ACC: {
		unsigned long ret;
		u32 cur_acc;
		if (!arg)
			return -EFAULT;
		mutex_lock(&packet_lock);
		cur_acc = audio_irq_cnt_mon(rtc_aud_irq_id);
		ret = copy_to_user((void __user *)(arg), (void *)(&cur_acc), sizeof(u32));
		mutex_unlock(&packet_lock);
		if (ret != 0)
			return -EFAULT;
		break;
	}

	case AUDRTC_CMD_SET_I2SPORT_EFFECT_ACC: {
		pr_debug("%s() AUDRTC_CMD_SET_I2SPORT_EFFECT_ACC,arg =0x%08x\n", __func__, arg);
		i2s_no = arg;
		break;
	}
#endif
#if SUPPORT_TARGET_SYSCLK
	case AUDRTC_CMD_SET_TARGET_SYSCLK: {
		if (!arg) {
			pr_err("TargetSysClk : Argument error\n");
			return -EFAULT;
		}
		if (rtc_aud_irq_id == IRQ_NUM) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_SYSCLK, acc is not running\n", __func__);
			return -EPERM;
		}
		if (target_acc_result != TARGET_ACC_IDLE) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_SYSCLK, target acc result is not notified\n", __func__);
			return -EBUSY;
		}
		if (priv->packet.acc & 0xff000000) {
			pr_err("%s() error: AUDRTC_CMD_SET_TARGET_SYSCLK, target acc result is not got by app\n", __func__);
			return -EBUSY;
		}
		spin_lock_irqsave(&sync_trigger_delay_lock, flags);
		if (target_sysclk_running) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("TargetSysClk : Already running\n");
			return -EFAULT;
		}
		struct audrtc_timeval target_time;
		copy_from_user(&target_time, arg, sizeof(target_time));
		unsigned long long tgt =
			((unsigned long long) target_time.tv_sec) * 1000 * 1000 * 1000 + target_time.tv_usec * 1000;
		/// sec of target_time is u32, but sched_clock is u64 nsec
		/// delta_t need case of sec of target_time overflow
		unsigned long long t, sec, usec, res;
		struct audrtc_timeval tv;
		t = sched_clock(); /*ns*/
		res = do_div(t, 1000000000);
		sec = t;
		do_div(res, 1000);
		usec = res;
		tv.tv_sec = (u32)sec;
		tv.tv_usec = (u32)usec;
		t = (unsigned long long)tv.tv_sec * 1000 * 1000 * 1000 + tv.tv_usec * 1000;
		if (t > tgt) {
			tgt += 0x0000000100000000 * 1000 * 1000 * 1000;
		}
		unsigned long long delta_t = tgt - t;
		if (delta_t > 0x000000ffffffffff) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("TargetSysClk is too long: tgt=%llu now=%llu \n", tgt, t);
			return -EFAULT;
		}
		unsigned long long delta_cyc;
		gpt_ns_to_cyc(delta_t,&delta_cyc);
		target_sysclk_running = 1;
		target_sysclk_value = tgt;
		target_sysclk_current = 0;
		if (request_gpt(AUDRTC_GPT_ID,
				GPT_ONE_SHOT,
				GPT_CLK_SRC_SYS,
				GPT_CLK_DIV_1,
				(unsigned int)delta_cyc,
				audrtc_target_sysclk_isr,
				GPT_ISR) == 0) {
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("request_gpt SUCCESS: cyc=%u\n", (unsigned int)delta_cyc);
		} else {
			target_sysclk_running = 0;
			spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
			pr_err("request_gpt ERROR\n");
			return -EFAULT;
		}
		break;
	}
	case AUDRTC_CMD_CANCEL_TARGET_SYSCLK: {
		spin_lock_irqsave(&sync_trigger_delay_lock, flags);
		int idx;
		for (idx = 0; idx < total_playback_num; idx++) {
			afe_memif_enable(rtc_multi[idx].memiftargetacc, 1);
			audio_irq_enable(rtc_multi[idx].targetaccirqid, 1);
		}
		total_playback_num = 0;
		if (target_sysclk_running) {
			free_gpt(AUDRTC_GPT_ID);
			target_sysclk_running = 0;
		}
		spin_unlock_irqrestore(&sync_trigger_delay_lock, flags);
		pr_notice("%s() AUDRTC_CMD_CANCEL_TARGET_SYSCLK\n", __func__);
		break;
	}
#endif
	default:
		pr_err("%s() error: unknown audrtc cmd 0x%08x\n", __func__, cmd);
		return -EINVAL;
	}
	return 0;
}

static const struct file_operations audrtc_fops = {
	.owner = THIS_MODULE,
	.open = audrtc_open,
	.release = audrtc_release,
	.unlocked_ioctl = audrtc_ioctl,
	.write = NULL,
	.read = NULL,
	.flush = NULL,
	.fasync = audrtc_fasync,
	.mmap = NULL
};

static struct miscdevice audrtc_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "audrtc",
	.fops = &audrtc_fops,
};

static int audrtc_mod_init(void)
{
	int ret;
	pr_debug("%s()\n", __func__);
	ret = misc_register(&audrtc_device);
	if (ret) {
		pr_err("%s() error: misc_register audrtc failed %d\n", __func__, ret);
		return ret;
	}
#if FIQ_TEST
	pr_debug("%s() reg FIQ\n", __func__);
	mt_deint_registration(CUST_EINT_WIFI_6625_TSF_NUM, EINTF_TRIGGER_RISING, audrtc_fiq_isr);
#else
	init_waitqueue_head(&audrtc_wq);
	pr_debug("%s() reg IRQ\n", __func__);
	mt_eint_registration(CUST_EINT_WIFI_6625_TSF_NUM, EINTF_TRIGGER_RISING, audrtc_irq_isr, 1);
#endif

#if FIQ_TEST
	pr_debug("%s() reg 6630 FIQ\n", __func__);
	mt_deint_registration(CUST_EINT_WIFI_6630_TSF_NUM, EINTF_TRIGGER_RISING, audrtc_fiq_isr_6630);
#else
	init_waitqueue_head(&audrtc_wq);
	pr_debug("%s() reg 6630 IRQ\n", __func__);
	mt_eint_registration(CUST_EINT_WIFI_6630_TSF_NUM, EINTF_TRIGGER_RISING, audrtc_irq_isr_6630, 1);
#endif
#if SUPPORT_TARGET_SYSCLK
	target_sysclk_value = 0ull;
	target_sysclk_current = 0ull;
#endif
	return 0;
}

static void audrtc_mod_exit(void)
{
	int ret;
	pr_debug("%s()\n", __func__);
	ret = misc_deregister(&audrtc_device);
	if (ret)
		pr_err("%s() error: misc_deregister audrtc failed %d\n", __func__, ret);
}
module_init(audrtc_mod_init);
module_exit(audrtc_mod_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("audrtc driver");
