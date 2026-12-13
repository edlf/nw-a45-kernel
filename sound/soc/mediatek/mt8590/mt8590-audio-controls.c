/*
 * Copyright 2017 Sony Corporation
 */
/* Copyright (c) 2011-2013, The Linux Foundation. All rights reserved.
 * Copyright (C) 2015-2017 MediaTek Inc.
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
#include <linux/delay.h>
#include "mt8590-afe-reg.h"
#include "mt8590-afe.h"
#include <mach/mt_clkmgr.h>

int spdif_chst_flag = 0;
int hdmi_chst_flag = 0;
static DEFINE_MUTEX(a2sys_clock_mutex);

static int disable_extclk_recovery = 0;
module_param(disable_extclk_recovery, int, S_IRUGO|S_IWUSR);

static int spdif_rx_info(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 2;
	return 0;
}

static int spdif_rx_get(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	const volatile struct afe_dir_info *state = afe_spdifrx_state();
	int rate;
	int i;
	switch (state->rate) {
	case 0x7:
		rate = 32000;
		break;
	case 0x8:
		rate = 44100;
		break;
	case 0x9:
		rate = 48000;
		break;
	case 0xb:
		rate = 88200;
		break;
	case 0xc:
		rate = 96000;
		break;
	case 0xe:
		rate = 176400;
		break;
	case 0xf:
		rate = 192000;
		break;
	default:
		rate = 0;
		break;
	}
	memcpy((void *)ucontrol->value.bytes.data, (void *)&rate, sizeof(rate));
	memcpy((void *)ucontrol->value.bytes.data + sizeof(rate),
	       (void *)state->u_bit, sizeof(state->u_bit));
	memcpy((void *)ucontrol->value.bytes.data + sizeof(rate) + sizeof(state->u_bit),
	       (void *)state->c_bit, sizeof(state->c_bit));
	pr_debug("%s() rate=0x%X\n", __func__, rate);
	for (i = 0; i < 4; i++)
		pr_debug("%s() ucontrol->value.bytes.data[%d]=0x%02X\n", __func__,
			 i, ucontrol->value.bytes.data[i]);
	for (i = 4; i < 48 + 4; i++)
		pr_debug("%s() ucontrol->value.bytes.data[%d]=0x%02X\n", __func__,
			 i, ucontrol->value.bytes.data[i]);
	for (i = 4 + 48; i < 76; i++)
		pr_debug("%s() ucontrol->value.bytes.data[%d]=0x%02X\n", __func__,
			 i, ucontrol->value.bytes.data[i]);
	return 0;
}

static struct snd_kcontrol *snd_ctl_find_name(struct snd_card *card,
		unsigned char *name)
{
	struct snd_kcontrol *kctl;
	if (snd_BUG_ON(!card || !name))
		return NULL;
	list_for_each_entry(kctl, &card->controls, list) {
		if (!strncmp(kctl->id.name, name, sizeof(kctl->id.name)))
			return kctl;
	}
	return NULL;
}

static void spdif_rx_ctl_notify(void)
{
	struct snd_card *card = snd_card_test;
	struct snd_kcontrol *kctl;
	kctl = snd_ctl_find_name(card, "SPDIF In");
	if (!kctl) {
		pr_err("%s() can not get name\n", __func__);
		return;
	}
	if (kctl->id.name == NULL) {
		pr_err("%s() can not get name\n", __func__);
		return;
	}
	snd_ctl_notify(card, SNDRV_CTL_EVENT_MASK_VALUE, &(kctl->id));
}

static int spdif_rx_put(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	/* 0:stop, 1:start opt, 2:start arc */
	enum afe_spdifrx_port port = (enum afe_spdifrx_port)ucontrol->value.integer.value[0];
	if (port != SPDIFRX_PORT_NONE
	    && port != SPDIFRX_PORT_OPT
	    && port != SPDIFRX_PORT_ARC)
		return -EINVAL;
	pr_debug("%s() port=%d\n", __func__, port);
	if (port == SPDIFRX_PORT_NONE) {
		afe_spdifrx_stop();
		disable_clock(MT_CG_AUDIO_A2SYS, "AUDIO");
		disable_pll(AUD2PLL, "AUDIO");
		a1sys_start(AUD1PLL, NULL, 0);
	} else {
		a1sys_start(AUD1PLL, NULL, 1);
		enable_pll(AUD2PLL, "AUDIO");
		enable_clock(MT_CG_AUDIO_A2SYS, "AUDIO");
		afe_spdifrx_start(port, spdif_rx_ctl_notify);
	}
	return 0;
}

#define DUMMY_SPK_VOL_MIN  0
#define DUMMY_SPK_VOL_MAX  100
#define DUMMY_SPK_VOL_NUM  101

volatile unsigned int g_dummy_spk_vol = DUMMY_SPK_VOL_MAX;

static int dummy_speaker_info_volume(struct snd_kcontrol *kctl, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = DUMMY_SPK_VOL_MIN;
	uinfo->value.integer.max = DUMMY_SPK_VOL_MAX;
	return 0;
}

static int dummy_speaker_get_volume(struct snd_kcontrol *kctl, struct snd_ctl_elem_value *ucontrol)
{
	ucontrol->value.integer.value[0] = g_dummy_spk_vol;
	pr_debug("dummy_speaker_get_volume() got vol: %d\n",
		 (unsigned int)(ucontrol->value.integer.value[0]));
	return 0;
}

static int dummy_speaker_put_volume(struct snd_kcontrol *kctl, struct snd_ctl_elem_value *ucontrol)
{
	if (DUMMY_SPK_VOL_MAX < (unsigned int)(ucontrol->value.integer.value[0])) {
		pr_debug("dummy_speaker_put_volume() get invalid vol: %d\n",
			 (unsigned int)(ucontrol->value.integer.value[0]));
		g_dummy_spk_vol = DUMMY_SPK_VOL_MAX;
	} else
		g_dummy_spk_vol = (unsigned int)(ucontrol->value.integer.value[0]);
	pr_debug("dummy_speaker_put_volume() set vol Indx: %d\n", g_dummy_spk_vol);
	return 0;
}

#define DUMMY_SPK_UNMUTE  0
#define DUMMY_SPK_MUTE    1
volatile unsigned int g_dummy_spk_muted = DUMMY_SPK_UNMUTE;

static int dummy_speaker_info_switch(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	if (NULL == uinfo) {
		pr_err("%s() receives invalid uinfo\n", __func__);
		return -1;
	}
	uinfo->type = SNDRV_CTL_ELEM_TYPE_BOOLEAN;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 1;
	return 0;
}

static int dummy_speaker_get_switch(struct snd_kcontrol *kcontrol,
				    struct snd_ctl_elem_value *ucontrol)
{
	if (NULL == ucontrol) {
		pr_err("%s() dummy_speaker_get_switch() receives invalid ucontrol\n", __func__);
		return -1;
	}
	ucontrol->value.integer.value[0] = g_dummy_spk_muted;
	pr_debug("Get ALSA switch value: %d\n", (unsigned int)g_dummy_spk_muted);
	return 0;
}

static int dummy_speaker_put_switch(struct snd_kcontrol *kcontrol,
				    struct snd_ctl_elem_value *ucontrol)
{
	switch (ucontrol->value.integer.value[0]) {
	case DUMMY_SPK_UNMUTE:
		pr_debug("dummy_speaker_put_switch() receives unmute cmd\n");
		g_dummy_spk_muted = ucontrol->value.integer.value[0];
		break;
	case DUMMY_SPK_MUTE:
		pr_debug("dummy_speaker_put_switch() receives mute cmd\n");
		g_dummy_spk_muted = ucontrol->value.integer.value[0];
		break;
	default:
		pr_warn("dummy_speaker_put_switch() receives invalid value: %d\n",
			(unsigned int)(ucontrol->value.integer.value[0]));
		break;
	}
	return 0;
}

struct spdif_info {
	spinlock_t reg_lock;
	unsigned int ch_status0;
	unsigned int ch_status1;
};

static struct spdif_info spdifinfo;

static int spdif_out_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_IEC958;
	uinfo->count = 5;
	return 0;
}
static int spdif_out_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	/*spin_lock_irq(&spdifinfo->reg_lock);*/
	ucontrol->value.iec958.status[0] = (spdifinfo.ch_status0 >> 0) & 0xff;
	ucontrol->value.iec958.status[1] = (spdifinfo.ch_status0 >> 8) & 0xff;
	ucontrol->value.iec958.status[2] = (spdifinfo.ch_status0 >> 16) & 0xff;
	ucontrol->value.iec958.status[3] = (spdifinfo.ch_status0 >> 24) & 0xff;
	ucontrol->value.iec958.status[4] = (spdifinfo.ch_status1 >> 0) & 0xff;
	ucontrol->value.iec958.status[5] = (spdifinfo.ch_status1 >> 8) & 0xff;
	ucontrol->value.iec958.status[6] = (spdifinfo.ch_status1 >> 16) & 0xff;
	ucontrol->value.iec958.status[7] = (spdifinfo.ch_status1 >> 24) & 0xff;
	pr_debug("%s() ch0=0x%x, ch1=0x%x\n", __func__, spdifinfo.ch_status0, spdifinfo.ch_status1);
	/*spin_unlock_irq(&spdifinfo->reg_lock);*/
	return 0;
}

static int spdif_out_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	unsigned int ch_status0_temp = 0;
	unsigned int ch_status1_temp = 0;
	int change = 0;
	spdif_chst_flag = 1;
	ch_status0_temp = ((u32)ucontrol->value.iec958.status[0] << 0) |
			  ((u32)ucontrol->value.iec958.status[1] << 8) |
			  ((u32)ucontrol->value.iec958.status[2] << 16) |
			  ((u32)ucontrol->value.iec958.status[3] << 24);
	ch_status1_temp = ((u32)ucontrol->value.iec958.status[4] << 0) |
			  ((u32)ucontrol->value.iec958.status[5] << 8) |
			  ((u32)ucontrol->value.iec958.status[6] << 16) |
			  ((u32)ucontrol->value.iec958.status[7] << 24);
	/*spin_lock_irq(&spdifinfo->reg_lock);*/
	change = ((spdifinfo.ch_status0 != ch_status0_temp) || (spdifinfo.ch_status1 != ch_status1_temp));
	spdifinfo.ch_status0 = ch_status0_temp;
	spdifinfo.ch_status1 = ch_status1_temp;
	pr_debug("%s() ch0=0x%x, ch1=0x%x, change=%d\n",
		 __func__, spdifinfo.ch_status0, spdifinfo.ch_status1, change);
	if (change) {
		afe_msk_write(AFE_IEC2_CHL_STAT0, spdifinfo.ch_status0, 0xffffffff);
		afe_msk_write(AFE_IEC2_CHR_STAT0, spdifinfo.ch_status0, 0xffffffff);
		afe_msk_write(AFE_IEC2_CHL_STAT1, spdifinfo.ch_status1, 0x0000ffff);
		afe_msk_write(AFE_IEC2_CHR_STAT1, spdifinfo.ch_status1, 0x0000ffff);
	} else
		pr_err("%s() spdif no change\n", __func__);
	/*spin_unlock_irq(&spdifinfo->reg_lock);*/
	return change;
}

struct hdmi_info {
	spinlock_t reg_lock;
	unsigned int ch_status0;
	unsigned int ch_status1;
};

static struct hdmi_info hdmiinfo;

static int hdmi_out_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_IEC958;
	uinfo->count = 5;
	return 0;
}
static int hdmi_out_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	/*spin_lock_irq(&spdifinfo->reg_lock);*/
	ucontrol->value.iec958.status[0] = (hdmiinfo.ch_status0 >> 0) & 0xff;
	ucontrol->value.iec958.status[1] = (hdmiinfo.ch_status0 >> 8) & 0xff;
	ucontrol->value.iec958.status[2] = (hdmiinfo.ch_status0 >> 16) & 0xff;
	ucontrol->value.iec958.status[3] = (hdmiinfo.ch_status0 >> 24) & 0xff;
	ucontrol->value.iec958.status[4] = (hdmiinfo.ch_status1 >> 0) & 0xff;
	ucontrol->value.iec958.status[5] = (hdmiinfo.ch_status1 >> 8) & 0xff;
	ucontrol->value.iec958.status[6] = (hdmiinfo.ch_status1 >> 16) & 0xff;
	ucontrol->value.iec958.status[7] = (hdmiinfo.ch_status1 >> 24) & 0xff;
	pr_debug("%s() ch0=0x%x, ch1=0x%x\n", __func__, hdmiinfo.ch_status0, hdmiinfo.ch_status1);
	/*spin_unlock_irq(&spdifinfo->reg_lock);*/
	return 0;
}

static int hdmi_out_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	unsigned int ch_status0_temp = 0;
	unsigned int ch_status1_temp = 0;
	int change = 0;
	hdmi_chst_flag = 1;
	ch_status0_temp = ((u32)ucontrol->value.iec958.status[0] << 0) |
			  ((u32)ucontrol->value.iec958.status[1] << 8) |
			  ((u32)ucontrol->value.iec958.status[2] << 16) |
			  ((u32)ucontrol->value.iec958.status[3] << 24);
	ch_status1_temp = ((u32)ucontrol->value.iec958.status[4] << 0) |
			  ((u32)ucontrol->value.iec958.status[5] << 8) |
			  ((u32)ucontrol->value.iec958.status[6] << 16) |
			  ((u32)ucontrol->value.iec958.status[7] << 24);
	/*spin_lock_irq(&spdifinfo->reg_lock);*/
	change = ((hdmiinfo.ch_status0 != ch_status0_temp) || (hdmiinfo.ch_status1 != ch_status1_temp));
	hdmiinfo.ch_status0 = ch_status0_temp;
	hdmiinfo.ch_status1 = ch_status1_temp;
	pr_debug("%s() ch0=0x%x, ch1=0x%x, change=%d\n",
		 __func__, hdmiinfo.ch_status0, hdmiinfo.ch_status1, change);
	if (change) {
		afe_msk_write(AFE_IEC_CHL_STAT0, hdmiinfo.ch_status0, 0xffffffff);
		afe_msk_write(AFE_IEC_CHR_STAT0, hdmiinfo.ch_status0, 0xffffffff);
		afe_msk_write(AFE_IEC_CHL_STAT1, hdmiinfo.ch_status1, 0x0000ffff);
		afe_msk_write(AFE_IEC_CHR_STAT1, hdmiinfo.ch_status1, 0x0000ffff);
	} else
		pr_err("%s() hdmi no change\n", __func__);
	/*spin_unlock_irq(&spdifinfo->reg_lock);*/
	return change;
}


struct hwgain_info {
	u32 hgctl_0;
	u32 hgctl_1;
};

struct hwgain_info hwgaininfo;

static int hwgain_control_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 2;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 0x80000;
	return 0;
}

static int hwgain_control_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	ucontrol->value.integer.value[0] = hwgaininfo.hgctl_0;
	ucontrol->value.integer.value[1] = hwgaininfo.hgctl_1;
	return 0;
}

/*
   hgctl0
     bit0: hwgainID 0:AFE_HWGAIN_1, 1:AFE_HWGAIN_2
     bit1: hwgain: enable/disable
     bit2~bit9: hwgainsample per step (0~255)
     bit10~bit11: hwgainsetpdb: 0:0.125dB, 1:0.25dB, 2:0.5dB

   hgctl1
     hwgain: 0x0[-inf.dB]~0x80000[0dB]
*/
static int hwgain_control_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	u32 hgctl_0 = ucontrol->value.integer.value[0];
	u32 hgctl_1 = ucontrol->value.integer.value[1];
	enum afe_hwgain_id hgid = hgctl_0 & 0x1;
	int hgenable = (hgctl_0 & 0x2) >> 1;
	afe_hwgain_configurate(hgctl_0, hgctl_1);
	afe_hwgain_enable(hgid, hgenable);
	hwgaininfo.hgctl_0 = hgctl_0;
	hwgaininfo.hgctl_1 = hgctl_1;
	return 0;
}

struct  i2soutm_data {
	u32 i2soutm_num;
	u32 i2s_id_for_arb;
};

struct  i2soutm_data mdata;

static int i2soutm_control_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 2;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 6;
	return 0;
}

static int i2soutm_control_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	i2soutm_get(&mdata.i2soutm_num, &mdata.i2s_id_for_arb);
	ucontrol->value.integer.value[0] = mdata.i2soutm_num;
	ucontrol->value.integer.value[1] = mdata.i2s_id_for_arb;
	pr_debug("%s() i2soutm_num : %d,  i2s_id_for_arb : %d\n", __func__, ucontrol->value.integer.value[0],
		 ucontrol->value.integer.value[1]);
	return 0;
}

static int i2soutm_control_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	mdata.i2soutm_num = ucontrol->value.integer.value[0];
	mdata.i2s_id_for_arb = ucontrol->value.integer.value[1];
	pr_debug("%s() i2soutm_num : %d,  i2s_id_for_arb : %d\n", __func__, mdata.i2soutm_num, mdata.i2s_id_for_arb);
	i2soutm_set(mdata.i2soutm_num, mdata.i2s_id_for_arb);
	return 0;
}

struct extdir_info extdir_clkinfo;


static int extdir_control_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 4;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 0x2EE00;
	return 0;
}

static int extdir_control_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	ucontrol->value.integer.value[0] = extdir_clkinfo.extdir_en;
	ucontrol->value.integer.value[1] = extdir_clkinfo.fs;
	ucontrol->value.integer.value[2] = extdir_clkinfo.clk_value;
	ucontrol->value.integer.value[3] = extdir_clkinfo.clk_mux;
	return 0;
}

/*extdir_en--->mux (ext_ck1 and ext_ck2)--->div(1)*/
/*1:16M,2:22M,3:24M*/
static int extdir_control_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	extdir_clkinfo.extdir_en  = ucontrol->value.integer.value[0];
	extdir_clkinfo.fs = ucontrol->value.integer.value[1];
	extdir_clkinfo.clk_value = ucontrol->value.integer.value[2];
	extdir_clkinfo.clk_mux = ucontrol->value.integer.value[3];

	pr_debug("%s() extdir_en = 0x%x,fs = %d,clk_value = 0x%x,clk_mux = 0x%x\n", __func__,
		 extdir_clkinfo.extdir_en, extdir_clkinfo.fs, extdir_clkinfo.clk_value, extdir_clkinfo.clk_mux);

	if (extdir_clkinfo.extdir_en){
		if ((extdir_clkinfo.clk_mux != 1) && (extdir_clkinfo.clk_mux != 2) && (extdir_clkinfo.clk_mux != 3)) {
			pr_err("%s()[ERROR] clk_mux(1:EXT_CK1,2:EXT_CK2,3:HADDS),extdir_clkinfo.clk_mux[%d]\n",
			       __func__, extdir_clkinfo.clk_mux);
			return 0;
		}
		if ((extdir_clkinfo.clk_value != 1) && (extdir_clkinfo.clk_value != 2) && (extdir_clkinfo.clk_value != 3)) {
			pr_err("%s() amixer set error clk_value(1[16.384];2[22.579];3[24.576]),extdir_clkinfo.clk_value[%d]\n",
			       __func__, extdir_clkinfo.clk_value);
			return 0;
		}
	}

#ifdef SND_SOC_MTK_I2SOUT_KEEPCLK
	int i;
	pr_debug("disable I2S clock keep\n");
	for (i = 0; i < AFE_I2S_OUT_NUM; ++i) {
		u32 out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)i * 4;
		if (!(afe_read(out_addr) & (1 << 2))) { /* master mode */
			afe_i2s_out_enable(AFE_I2S_OUT_1 + i, 0);
			afe_i2s_power_on_mclk(AFE_I2S_OUT_1 + i, 0);
		}
	}
#endif
	mutex_lock(&a2sys_clock_mutex);
	afe_msk_write(ASYS_TOP_CON, 0x01, A1SYS_TIMING_ON_MASK);

	if (extdir_clkinfo.extdir_en) {
		if (1 == extdir_clkinfo.clk_mux)
			afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_EXT_CK1, AUD_MUX2_CLK_MASK);	/* mux switch to ext_ck1 */
		if (2 == extdir_clkinfo.clk_mux)
			afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_EXT_CK2, AUD_MUX2_CLK_MASK);	/* mux switch to ext_ck2 */
		if (3 == extdir_clkinfo.clk_mux)
			afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_HADDS2, AUD_MUX2_CLK_MASK);	/*mux switch to HADDS2 */

		if(1 == extdir_clkinfo.clk_mux || 2 == extdir_clkinfo.clk_mux)
			afe_msk_write(CLK_AUDDIV_0, 0x0 << 24, AUD_A2SYS_K1_MASK);	/* A2SYS DIV Fix = 1:A2SYS for using ext clk  */
	} else {
		afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_APLL2, AUD_MUX2_CLK_MASK);	/* mux switch to apll2 */
		afe_msk_write(CLK_AUDDIV_0, 0x1 << 24, AUD_A2SYS_K1_MASK);	/* A2SYS DIV Fix = 2:A2SYS for using APLL2/2 */
	}

	usleep_range(1000, 1100);
	afe_msk_write(ASYS_TOP_CON, A1SYS_TIMING_ON, A1SYS_TIMING_ON_MASK);
	mutex_unlock(&a2sys_clock_mutex);
#ifdef SND_SOC_MTK_I2SOUT_KEEPCLK
	pr_debug("enable I2S clock keep\n");
	struct afe_i2s_out_config i2s_config = {
		.fpga_test_loop = 0,
		.data_from_sine = 0,
		.use_asrc = 0,
		.dsd_mode = 0,
		.dsd_use = 0,
		.couple_mode = 0,
		.one_heart_mode = 0,
		.slave = 0,
		.fmt = FMT_64CYCLE_32BIT_I2S,
#ifdef CONFIG_SND_SOC_ICX_AUDIO_SOUNDBAR
		.mclk = 48000 * 8 * 64, /* for mclk 24.57mHz */
		.mode = FS_48000HZ,
#else
		.mclk = 48000 * 4 *64,
		.mode = FS_48000HZ,
#endif
	};
	/*this modification for a2sys support 44/48 domain*/
	if (extdir_clkinfo.extdir_en) {
		i2s_config.mode = afe_ext_dir_remapping_fs(extdir_clkinfo.clk_value, extdir_clkinfo.fs);
		i2s_config.mode |= (1 << 4); /*select  A2SYS*/
		pr_debug("%s()Extdir clk sync select A2SYS,real mode[0x%x]\n", __func__,i2s_config.mode);
	}
	for (i = 0; i < AFE_I2S_OUT_NUM; ++i) {
		u32 out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)i * 4;
		if (!(afe_read(out_addr) & (1 << 2))) { /* master mode */
			afe_i2s_out_configurate(AFE_I2S_OUT_1 + i, &i2s_config);
			afe_i2s_power_on_mclk(AFE_I2S_OUT_1 + i, 1);
			afe_i2s_out_enable(AFE_I2S_OUT_1 + i, 1);
		}
	}
#endif

	return 0;
}

void extdir_clock_recovery(void)
{
	if (!disable_extclk_recovery) {
		mutex_lock(&a2sys_clock_mutex);
		if ((extdir_clkinfo.extdir_en)
		 && (extdir_clkinfo.clk_mux == 1
		  || extdir_clkinfo.clk_mux == 2)) {
			pr_debug("%s %d : A2SYS clock recovery\n",
						__func__, __LINE__);
			unsigned int a1sys_val;
			a1sys_val = afe_read(ASYS_TOP_CON)
				    & A1SYS_TIMING_ON_MASK;
			if (a1sys_val & 0x02) {	/* a2sys on */
				afe_msk_write(ASYS_TOP_CON,
						a1sys_val & 0x01,
						A1SYS_TIMING_ON_MASK);
				usleep_range(1000, 1100);
				afe_msk_write(ASYS_TOP_CON,
						a1sys_val,
						A1SYS_TIMING_ON_MASK);
			}
		}
		mutex_unlock(&a2sys_clock_mutex);
	}
}
EXPORT_SYMBOL(extdir_clock_recovery);

struct extclk_info extclk_set;

static int extclk_control_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 2;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 2;
	return 0;
}

static int extclk_control_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	ucontrol->value.integer.value[0] = extclk_set.extclk_en;
	ucontrol->value.integer.value[1] = extclk_set.clk_mux;
	return 0;
}

static int extclk_control_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	extclk_set.extclk_en = ucontrol->value.integer.value[0];
	extclk_set.clk_mux = ucontrol->value.integer.value[1];
	pr_debug("%s() extclk_en:%d,clk_mux:%d\n", __func__, extclk_set.extclk_en,extclk_set.clk_mux);
	if(extclk_set.extclk_en) {
		if(extclk_set.clk_mux != 1 && extclk_set.clk_mux != 2) {
			pr_err("%s()[ERROR] clk_mux(1:EXT_CK1,2:EXT_CK2),extclk_set.clk_mux[%d]\n",
							   __func__, extclk_set.clk_mux);
			return 0;
		}
	}

	if (extclk_set.extclk_en) {
		if (1 == extclk_set.clk_mux)
			afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_EXT_CK1, AUD_MUX2_CLK_MASK);	/* mux switch to ext_ck1 */
		if (2 == extclk_set.clk_mux)
			afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_EXT_CK2, AUD_MUX2_CLK_MASK);	/* mux switch to ext_ck2 */
	} else {
		afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_APLL2, AUD_MUX2_CLK_MASK);	/* mux switch to apll2 */
	}
	return 0;
}

u32 asrc_rate = 48000;

static int asrc_rate_control_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 192000;
	return 0;
}

static int asrc_rate_control_get(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	ucontrol->value.integer.value[0] = asrc_rate;
	return 0;
}

static int asrc_rate_control_put(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_value *ucontrol)
{
	asrc_rate = ucontrol->value.integer.value[0];
	pr_debug("%s() asrc fixed rate : %d\n", __func__, asrc_rate);
	return 0;
}

static const struct snd_kcontrol_new mt8590_soc_controls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "SPDIF In",
		.info = spdif_rx_info,
		.get = spdif_rx_get,
		.put = spdif_rx_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Master Volume",
		.index = 0,
		.info = dummy_speaker_info_volume,
		.get = dummy_speaker_get_volume,
		.put = dummy_speaker_put_volume,
		.private_value = 2
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Master Switch",
		.info = dummy_speaker_info_switch,
		.get = dummy_speaker_get_switch,
		.put = dummy_speaker_put_switch
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_PCM,
		.name = SNDRV_CTL_NAME_IEC958("spdif-set-chst ", PLAYBACK, DEFAULT),
		.info = spdif_out_info,
		.get = spdif_out_get,
		.put = spdif_out_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_PCM,
		.name = SNDRV_CTL_NAME_IEC958("hdmi-set-chst ", PLAYBACK, DEFAULT),
		.info = hdmi_out_info,
		.get = hdmi_out_get,
		.put = hdmi_out_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "HWGAIN",
		.info = hwgain_control_info,
		.get = hwgain_control_get,
		.put = hwgain_control_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Audio I2sout Mch Config",
		.info = i2soutm_control_info,
		.get = i2soutm_control_get,
		.put = i2soutm_control_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "EXTDIR_CLKSYNC",
		.info = extdir_control_info,
		.get = extdir_control_get,
		.put = extdir_control_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "SAMPLE_ASRC_RATE",
		.info = asrc_rate_control_info,
		.get = asrc_rate_control_get,
		.put = asrc_rate_control_put
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "EXTCLK_CLKSYNC",
		.info = extclk_control_info,
		.get = extclk_control_get,
		.put = extclk_control_put
	},
};

