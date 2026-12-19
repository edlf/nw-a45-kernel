/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __SOC_MEDIATEK_MT8590_PM_H
#define __SOC_MEDIATEK_MT8590_PM_H

#include <linux/types.h>

/*
 * The CM4's low-power playback tells the SoC power code when it plays
 * (ops set) and when it stops (NULL). Both ops are called with interrupts
 * off: can_sleep() says whether the CM4 has enough of the stream in hand
 * for the A7s to go off, set_mode() tells it that they go (low_power) and
 * that they are back. debug() fills four words for the long-sleep record:
 * the CM4's DRAM wait retries (wake, sleep), the wait it is in, its mode.
 */
struct mt8590_lp_ops {
	bool (*can_sleep)(void *data);
	void (*set_mode)(void *data, bool low_power);
	void (*debug)(void *data, u32 *out);
};

#if IS_ENABLED(CONFIG_ARCH_MEDIATEK) && IS_ENABLED(CONFIG_ARM) && \
	IS_ENABLED(CONFIG_SUSPEND)
void mt8590_pm_set_lp(const struct mt8590_lp_ops *ops, void *data);
#else
static inline void mt8590_pm_set_lp(const struct mt8590_lp_ops *ops,
				    void *data)
{
}
#endif

#endif
