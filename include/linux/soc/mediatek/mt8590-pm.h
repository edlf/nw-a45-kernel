/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __SOC_MEDIATEK_MT8590_PM_H
#define __SOC_MEDIATEK_MT8590_PM_H

#include <linux/types.h>

/*
 * The CM4's low-power playback tells the SoC power code when it plays, and
 * how to tell the CM4 that the A7s are going off (low_power) and back.
 * set_mode is called with interrupts off.
 */
#if IS_ENABLED(CONFIG_ARCH_MEDIATEK) && IS_ENABLED(CONFIG_ARM) && \
	IS_ENABLED(CONFIG_SUSPEND)
void mt8590_pm_set_lp(bool playing,
		      void (*set_mode)(void *data, bool low_power), void *data);
#else
static inline void mt8590_pm_set_lp(bool playing,
				    void (*set_mode)(void *data, bool low_power),
				    void *data)
{
}
#endif

#endif
