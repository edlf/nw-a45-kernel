/*
 * Copyright (C) 2017 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#ifndef _MSDC_TUNE_H_
#define _MSDC_TUNE_H_

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/completion.h>
#include <linux/scatterlist.h>
#include <linux/mmc/card.h>
#include <linux/mmc/core.h>
#include <linux/mmc/host.h>
#include <linux/mmc/mmc.h>
#include <linux/mmc/sd.h>
#include <linux/mmc/sdio.h>
#include "mt_sd.h"

typedef enum {
	TUNE_CMD = 0,
	TUNE_DATA,
} TUNE_TYPE;

/**********************************************************
* Function Declaration                                    *
**********************************************************/
extern unsigned int find_best_dly_point(u64 rise_window);
extern void msdc_adjust_paddly(struct msdc_host *host, unsigned int value, TUNE_TYPE type);

#endif  /* _MSDC_TUNE_H_ */

