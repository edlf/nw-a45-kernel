/*
 * ak4951.h
 *
 * AK4951 CODEC driver header
 *
 * Copyright (c) 2016,2017 Sony Corporation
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

#ifndef _AK4951_HEADER_
#define _AK4951_HEADER_

#include <linux/i2c.h>

#define AK4951_DEVICE_NAME "ak4951"
#define AK4951_CODEC_NAME AK4951_DEVICE_NAME ".1-0012"
#define AK4951_DAI_NAME "ak4951-i2s"
#define AK4951_STREAM_CAPTURE_NAME "ak4951-i2s-capture"

#define AK4951_REG_PM1		0x00
#define AK4951_REG_PM2		0x01
#define AK4951_REG_SIG_SEL1	0x02
#define AK4951_REG_SIG_SEL2	0x03
#define AK4951_REG_SIG_SEL3	0x04
#define AK4951_REG_MODE_CTRL1	0x05
#define AK4951_REG_MODE_CTRL2	0x06
#define AK4951_REG_MODE_CTRL3	0x07
#define AK4951_REG_DMIC		0x08
#define AK4951_REG_TIMER	0x09
#define AK4951_REG_ALC_TIMER	0x0a
#define AK4951_REG_ALC_CTRL1	0x0b
#define AK4951_REG_ALC_CTRL2	0x0c
#define AK4951_REG_L_IVOL	0x0d
#define AK4951_REG_R_IVOL	0x0e
#define AK4951_REG_ALC_VOL	0x0f
#define AK4951_REG_R_MIC_GAIN	0x11
#define AK4951_REG_BEEP_CTRL	0x12
#define AK4951_REG_L_DVOL_CTRL	0x13
#define AK4951_REG_R_DVOL_CTRL	0x14
#define AK4951_REG_EQ_GAIN	0x15
#define AK4951_REG_EQ_GAIN2	0x16
#define AK4951_REG_EQ_GAIN3	0x17
#define AK4951_REG_EQ_GAIN4	0x18
#define AK4951_REG_EQ_GAIN5	0x19
#define AK4951_REG_AHPF_CTRL	0x1a
#define AK4951_REG_DFIL_SEL1	0x1b
#define AK4951_REG_DFIL_SEL2	0x1c
#define AK4951_REG_DFIL_MODE	0x1d
#define AK4951_REG_HPF2_C0	0x1e
#define AK4951_REG_HPF2_C1	0x1f
#define AK4951_REG_HPF2_C2	0x20
#define AK4951_REG_HPF2_C3	0x21
#define AK4951_REG_LPF_C0	0x22
#define AK4951_REG_LPF_C1	0x23
#define AK4951_REG_LPF_C2	0x24
#define AK4951_REG_LPF_C3	0x25
#define AK4951_REG_FIL3_C0	0x26
#define AK4951_REG_FIL3_C1	0x27
#define AK4951_REG_FIL3_C2	0x28
#define AK4951_REG_FIL3_C3	0x29
#define AK4951_REG_EQ_C0	0x2a
#define AK4951_REG_EQ_C1	0x2b
#define AK4951_REG_EQ_C2	0x2c
#define AK4951_REG_EQ_C3	0x2d
#define AK4951_REG_EQ_C4	0x2e
#define AK4951_REG_EQ_C5	0x2f
#define AK4951_REG_DFIL_SEL3	0x30
#define AK4951_REG_DEV_INFO	0x31
#define AK4951_REG_E1_C0	0x32
#define AK4951_REG_E1_C1	0x33
#define AK4951_REG_E1_C2	0x34
#define AK4951_REG_E1_C3	0x35
#define AK4951_REG_E1_C4	0x36
#define AK4951_REG_E1_C5	0x37
#define AK4951_REG_E2_C0	0x38
#define AK4951_REG_E2_C1	0x39
#define AK4951_REG_E2_C2	0x3a
#define AK4951_REG_E2_C3	0x3b
#define AK4951_REG_E2_C4	0x3c
#define AK4951_REG_E2_C5	0x3d
#define AK4951_REG_E3_C0	0x3e
#define AK4951_REG_E3_C1	0x3f
#define AK4951_REG_E3_C2	0x40
#define AK4951_REG_E3_C3	0x41
#define AK4951_REG_E3_C4	0x42
#define AK4951_REG_E3_C5	0x43
#define AK4951_REG_E4_C0	0x44
#define AK4951_REG_E4_C1	0x45
#define AK4951_REG_E4_C2	0x46
#define AK4951_REG_E4_C3	0x47
#define AK4951_REG_E4_C4	0x48
#define AK4951_REG_E4_C5	0x49
#define AK4951_REG_E5_C0	0x4a
#define AK4951_REG_E5_C1	0x4b
#define AK4951_REG_E5_C2	0x4c
#define AK4951_REG_E5_C3	0x4d
#define AK4951_REG_E5_C4	0x4e
#define AK4951_REG_E5_C5	0x4f

struct ak4951_platform_data {
	int port_rst;
};

struct ak4951_driver_data {
	struct i2c_client *i2c_client;
};

#endif
