/*
 * Copyright 2017 Sony Corporation
 */
/*
 *  NFC R/W  Setting of each board
 */

#ifndef _NFC_BOARD_DEVS_H_
#define _NFC_BOARD_DEVS_H_

#define CXDNFC_LEN (GPIO38  | 0x80000000)
#define CXDNFC_PON (GPIO200 | 0x80000000)
#define CXDNFC_IRQ (GPIO46  | 0x80000000)
#define CXDNFC_RST1 (GPIO123 | 0x80000000)
#define CXDNFC_RST2 (GPIO261 | 0x80000000)
#define CXDNFC_LDO29_EN (GPIO23  | 0x80000000)

#define CXDNFC_I2C_CH  2
#define CXDNFC_I2C_ADR 0x28

#endif
