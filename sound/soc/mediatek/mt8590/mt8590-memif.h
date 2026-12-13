/* Copyright (C) 2015-2017 MediaTek Inc.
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

#ifndef _MT8590_MEMIF_H_
#define _MT8590_MEMIF_H_

struct rtc_multi_i2s_playback {
    enum afe_mem_interface memiftargetacc;
    enum audio_irq_id targetaccirqid;
};

extern struct rtc_multi_i2s_playback rtc_multi[];
extern int total_playback_num;

#endif // _MT8590_MEMIF_H_
