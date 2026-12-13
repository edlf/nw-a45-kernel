/*
 * ak4497_dual.h
 *
 * AK4497 DUAL CODEC driver
 *
 * Copyright 2017, 2018 Sony Corporation
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License, version 2, as
 * published by the Free Software Foundation.
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 */

#ifndef _AK4497_HEADER_
#define _AK4497_HEADER_

#include <linux/i2c.h>
#include <sound/soc.h>

/* device name */
#define AK4497_DEVICE_NAME      "AK4497_DUAL"
#define AK4497_DEVICE_L_NAME    "CODEC_AK4497_DUAL_L"
#define AK4497_DEVICE_R_NAME    "CODEC_AK4497_DUAL_R"
#define AK4497_DAI_NAME         "DAI_AK4497_DUAL_DAC"

/* registers */
#define AK4497_REG_CONTROL1     0x00
#define AK4497_REG_CONTROL2     0x01
#define AK4497_REG_CONTROL3     0x02
#define AK4497_REG_LCH_ATT      0x03
#define AK4497_REG_RCH_ATT      0x04
#define AK4497_REG_CONTROL4     0x05
#define AK4497_REG_DSD1         0x06
#define AK4497_REG_CONTROL5     0x07
#define AK4497_REG_SOUND_CTRL   0x08
#define AK4497_REG_DSD2         0x09
#define AK4497_REG_CONTROL7     0x0A
#define AK4497_REG_CONTROL8     0x0B
#define AK4497_REG_DFS_READ     0x15
#define AK4497_REG_MAX          0x15
#define AK4497_NUM_REG          AK4497_REG_MAX + 1

#define AK4497_REG_CONTROL1_RSTN_MSK    0x01
#define AK4497_REG_CONTROL1_DIF012_MSK  0x0E
#define AK4497_REG_CONTROL1_AFSD_MSK    0x10
#define AK4497_REG_CONTROL1_ECS_MSK     0x20
#define AK4497_REG_CONTROL1_EXDF_MSK    0x40
#define AK4497_REG_CONTROL1_ACKS_MSK    0x80

#define AK4497_REG_CONTROL2_SMUTE_MSK   0x01
#define AK4497_REG_CONTROL2_DEM01_MSK   0x06
#define AK4497_REG_CONTROL2_DFS01_MSK   0x18
#define AK4497_REG_CONTROL2_SD_MSK      0x20
#define AK4497_REG_CONTROL2_DZFM_MSK    0x40
#define AK4497_REG_CONTROL2_DZFE_MSK    0x80

#define AK4497_REG_CONTROL3_SLOW_MSK    0x01
#define AK4497_REG_CONTROL3_SELLR_MSK   0x02
#define AK4497_REG_CONTROL3_DZFB_MSK    0x04
#define AK4497_REG_CONTROL3_MONO_MSK    0x08
#define AK4497_REG_CONTROL3_DCKB_MSK    0x10
#define AK4497_REG_CONTROL3_DCKS_MSK    0x20
#define AK4497_REG_CONTROL3_DP_MSK      0x80

#define AK4497_REG_LCH_ATT_MSK          0xFF
#define AK4497_REG_RCH_ATT_MSK          0xFF

#define AK4497_REG_CONTROL4_SSLOW_MSK   0x01
#define AK4497_REG_CONTROL4_DFS2_MSK    0x02
#define AK4497_REG_CONTROL4_INVR_MSK    0x40
#define AK4497_REG_CONTROL4_INVL_MSK    0x80

#define AK4497_REG_DSD1_DSDSEL0_MSK     0x01
#define AK4497_REG_DSD1_DSDD_MSK        0x02
#define AK4497_REG_DSD1_DMRE_MSK        0x08
#define AK4497_REG_DSD1_DMC_MSK         0x10
#define AK4497_REG_DSD1_DMR_MSK         0x20
#define AK4497_REG_DSD1_DML_MSK         0x40
#define AK4497_REG_DSD1_DDM_MSK         0x80

#define AK4497_REG_CONTROL5_SYNCE_MSK   0x01
#define AK4497_REG_CONTROL5_GC012_MSK   0x0E

#define AK4497_REG_SOUND_CTRL_SC012_MSK 0x07
#define AK4497_REG_SOUND_CTRL_HLOAD_MSK 0x08

#define AK4497_REG_DSD2_DSDSEL1_MSK     0x01
#define AK4497_REG_DSD2_DSDF_MSK        0x02
#define AK4497_REG_DSD2_DSDPATH_MSK     0x04

#define AK4497_REG_CONTROL7_PW_MSK      0x04
#define AK4497_REG_CONTROL7_SDS12_MSK   0x30
#define AK4497_REG_CONTROL7_TDM01_MSK   0xC0

#define AK4497_REG_CONTROL8_TEST_MSK    0x01
#define AK4497_REG_CONTROL8_DCHAIN_MSK  0x02
#define AK4497_REG_CONTROL8_SDS0_MSK    0x10
#define AK4497_REG_CONTROL8_ATS01_MSK   0xC0

#define AK4497_REG_DFS_READ_ADFS012_MSK 0x07

#define AK4497_R_REG_OFFSET     0x100
#define AK4497_R(x) (x + AK4497_R_REG_OFFSET)

/* struct */
struct ak4497_dual_platform_data {
	int port_xrst;
	unsigned int i2c_timing;
};

struct ak4497_ext_mute {
	int (*mute)(struct snd_soc_dai *);
	int (*unmute)(struct snd_soc_dai *);
};

void ak4497_ext_mute_register(struct ak4497_ext_mute *mute);

#endif
