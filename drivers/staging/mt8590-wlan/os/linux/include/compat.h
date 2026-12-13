/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the vendor driver expected from its 3.10/backports-3.17 kernel,
 * in terms of the kernel it runs on now.
 */
#ifndef _MT8590_WLAN_COMPAT_H
#define _MT8590_WLAN_COMPAT_H

#include <linux/version.h>
#include <net/cfg80211.h>
#include <linux/soc/mediatek/mt8590-consys.h>
#include <linux/firmware.h>

/* the platform device, for the firmware loader and DMA */
extern struct device *wlan_mt8590_dev;

#define IEEE80211_BAND_2GHZ	NL80211_BAND_2GHZ
#define IEEE80211_BAND_5GHZ	NL80211_BAND_5GHZ
#define IEEE80211_NUM_BANDS	NUM_NL80211_BANDS

static inline void wlan_cfg80211_scan_done(struct cfg80211_scan_request *req,
					   bool aborted)
{
	struct cfg80211_scan_info info = { .aborted = aborted };

	cfg80211_scan_done(req, &info);
}

/* the CONSYS window in DRAM, which the firmware shares with this driver */
#define gConEmiPhyBase		mtk_consys_emi_base()

#endif
