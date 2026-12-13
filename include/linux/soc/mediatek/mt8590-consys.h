/* SPDX-License-Identifier: GPL-2.0 */
/*
 * MT8590 connectivity core (CONSYS): what its function drivers get from
 * the core driver (drivers/bluetooth/btmtkstp.c), which owns its power,
 * the STP link and the WMT control channel.
 */
#ifndef __SOC_MEDIATEK_MT8590_CONSYS_H
#define __SOC_MEDIATEK_MT8590_CONSYS_H

#include <linux/types.h>

/*
 * Power the WiFi function: CONSYS up (if Bluetooth has not already) and
 * the WiFi power amplifier supply. -EPROBE_DEFER until the core probed.
 */
int mtk_consys_wifi_power(bool on);

/* Physical base of the CONSYS window in DRAM (0 before the core probed). */
phys_addr_t mtk_consys_emi_base(void);

#endif
