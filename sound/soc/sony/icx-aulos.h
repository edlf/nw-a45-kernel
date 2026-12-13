/*
 * icx-aulos.h
 *
 * Sony ASoC machine driver for aulos audio board
 *
 * Copyright 2017,2018 Sony Corporation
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

#ifndef _ICX_AULOS_HEADER_
#define _ICX_AULOS_HEADER_

/* GPIO */
#define APWR_EN             GPIO102
#define APWR_EN2            GPIO241
#define APWR_XPG            GPIO119
#define CLKGEN_XRST         GPIO55
#define OSC_FS441_EN        GPIO117
#define OSC_FS48_EN         GPIO51
#define DA_HP_XDET          GPIO53
#define HP_BTL_DET          GPIO42
#define HP_SE_MUTE_ON       GPIO7
#define HP_SE_MUTE_OFF      GPIO240
#define HP_BTL_MUTE_ON      GPIO50
#define HP_BTL_MUTE_OFF     GPIO56
#define GAIN_LEVEL          GPIO120
#define VOL_XDET            GPIO242
#define DA_SHUNT_MUTE_ON    GPIO125
#define HPAMP_ERR_XDET      GPIO52

#define I2S0_DATA_OUT       GPIO49
#define I2S0_DATA_IN        GPIO72
#define I2S0_DATA_BCK       GPIO74
#define I2S0_DATA_LRCK      GPIO73
#define I2S1_DATA_OUT       GPIO33
#define I2S1_DATA_IN        GPIO34
#define I2S1_DATA_BCK       GPIO35
#define I2S1_DATA_LRCK      GPIO36
#define AUD_EXT_CK1         GPIO208

/* EINT */
#define EINT_DA_HP_XDET     35
#define EINT_HP_BTL_DET     24
#define EINT_VOL_XDET       128
#define EINT_APWR_XPG       92
#define EINT_HPAMP_ERR_XDET 34

extern int icx_aulos_force_stop(void);
#if defined(CONFIG_SND_SOC_ICX_AULOS)
extern int icx_aulos_mute_on_trigger(void);
#else
static inline int icx_aulos_mute_on_trigger(void)
{
	return 0;
}
#endif

#endif
