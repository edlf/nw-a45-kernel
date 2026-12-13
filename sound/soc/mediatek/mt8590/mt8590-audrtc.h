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

#ifndef _MT8590_AUDRTC_H_
#define _MT8590_AUDRTC_H_

#include "mt8590-afe.h"

#define NEW_ACC 1
// #define SUPPORT_TARGET_SYSCLK 1

#define TARGET_ACC_RESULT_OFFSET (24)

enum target_acc_result_e {
    TARGET_ACC_IDLE   = 0,
    TARGET_ACC_COMES  = 1,
    TARGET_ACC_OK     = 2,
    TARGET_ACC_FAILED = 0x80
};

extern volatile int target_acc_result;
extern volatile enum audio_irq_id target_acc_irq_id;

#if NEW_ACC
extern u32 i2s_no;
extern s32 sync_error_curacc;
extern enum audio_irq_id rtc_aud_irq_id;
#endif

#if SUPPORT_TARGET_SYSCLK
extern s32 target_sysclk_running;  /// 0:not running, 1:running
#endif
static DEFINE_SPINLOCK(sync_trigger_delay_lock);
static DEFINE_SPINLOCK(packet_get);

#endif

