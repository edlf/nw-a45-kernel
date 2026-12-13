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

#ifndef _MT8590_AUDACC_H_
#define _MT8590_AUDACC_H_

#include "mt8590-afe.h"

extern volatile enum audio_irq_id block_write_acc_irq_id;
extern wait_queue_head_t audacc_blockacc;
extern volatile long block_event;
extern volatile long block_acc_write_flag;

#endif

