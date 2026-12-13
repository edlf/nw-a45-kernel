/*
 * Copyright 2016, 2017 Sony Corporation
 * File changed on 2017-04-24
 */
/*
* Copyright (C) 2011-2015 MediaTek Inc.
*
* This program is free software: you can redistribute it and/or modify it under the terms of the
* GNU General Public License version 2 as published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; 
* without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
* See the GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License along with this program.
* If not, see <http://www.gnu.org/licenses/>.
*/
/*******************************************************************************
 *
 * Filename:
 * ---------
 * external_codec_driver.h
 *
 * Project:
 * --------
 *   MT6592_phone_v1
 *
 * Description:
 * ------------
 *   external codec control
 *
 * Author:
 * -------
 *   Stephen Chen
 *
 *
 *------------------------------------------------------------------------------
 * $Revision$
 * $Modtime:$
 * $Log:$
 * *
 *
 *******************************************************************************/
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/interrupt.h>
#include <linux/vmalloc.h>
#include <linux/wait.h>
#include <linux/spinlock.h>
#include <linux/semaphore.h>
#include <mach/mt_typedefs.h>

#ifndef _EXTERNAL_CODEC_DRIVER_H_
#define _EXTERNAL_CODEC_DRIVER_H_

/* CS4398 registers addresses */
#define CS4398_CHIPID   0x01    /* Chip ID */
#define CS4398_MODE 0x02    /* Mode Control */
#define CS4398_MIXING   0x03
#define CS4398_MUTE 0x04    /* Mute Control */
#define CS4398_VOLA 0x05    /* DAC Channel A Volume Control */
#define CS4398_VOLB 0x06    /* DAC Channel B Volume Control */
#define CS4398_RAMP 0x07
#define CS4398_MISC1    0x08
#define CS4398_MISC2    0x09

#define CS4398_FIRSTREG 0x01
#define CS4398_LASTREG  0x09
#define CS4398_NUMREGS  (CS4398_LASTREG - CS4398_FIRSTREG + 1)

typedef enum
{
    DIF_LEFT_JUSTIFIED,
    DIF_I2S,
    DIF_RIGHT_JUSTIFIED_16BIT,
    DIF_RIGHT_JUSTIFIED_24BIT,
    DIF_RIGHT_JUSTIFIED_20BIT,
    DIF_RIGHT_JUSTIFIED_18BIT,
    NUM_OF_DIF
} DIGITAL_INTERFACE_FORMAT;


enum ECODEC_CONTROL_SUBCOMMAND
{
    ECODEC_GETREGISTER_VALUE,
    ECODEC_SETREGISTER_VALUE,
};

enum AUDIO_ECODEC_CONTROL_COMMAND
{
    NUM_AUD_ECODEC_COMMAND,
};

typedef struct
{
    unsigned long int   command;
    unsigned long int   param1;
    unsigned long int   param2;
} ECODEC_Control;

void ExtCodec_Init(void);
void ExtCodec_PowerOn(void);
void ExtCodec_PowerOff(void);
bool ExtCodec_Register(void);
void ExtCodec_Mute(void);
void ExtCodec_SetGain(u8 leftright, u8 gain);
u8 ExtCodec_ReadReg(u8 addr);
void ExtCodec_DumpReg(void);
void ExtCodecDevice_Suspend(void);
void ExtCodecDevice_Resume(void);
void cust_extcodec_gpio_on(void);
void cust_extcodec_gpio_off(void);
void cust_extHPAmp_gpio_on(void);
void cust_extHPAmp_gpio_off(void);
void cust_extPLL_gpio_config(void);
#endif
