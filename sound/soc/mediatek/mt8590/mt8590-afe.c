/*
 * Copyright 2016, 2017, 2018 Sony Corporation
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

#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <mach/mt_clkmgr.h>
#include <mach/mt_gpio.h>
#include "mt8590-afe.h"
#include "mt8590-afe-reg.h"
#include <linux/spinlock.h>
#include <asm/bitops.h>

static inline void afe_set_bit(u32 addr, int bit)
{
#if 0
	enum afe_mem_asrc_id id;
	u32 val = (0x1 << bit);
	u32 msk = (0x1 << bit);
	for (id = MEM_ASRC_1; id < MEM_ASRC_NUM; ++id) {
		if (addr == REG_ASRC_GEN_CONF + id * 0x100) {
			printk("%s() raise bit 24 of REG_ASRC_GEN_CONF + %d * 0x100\n", __func__, id);
			val |= (0x1 << 24);
			msk |= (0x1 << 24);
			break;
		}
	}
	afe_msk_write(addr, val, msk);
#else
	afe_msk_write(addr, 0x1 << bit, 0x1 << bit);
#endif
}

static inline void afe_clear_bit(u32 addr, int bit)
{
	afe_msk_write(addr, 0x0, 0x1 << bit);
}

static inline void afe_write_bits(u32 addr, u32 value, int bits, int len)
{
	u32 u4TargetBitField = ((0x1 << len) - 1) << bits;
	u32 u4TargetValue = (value << bits) & u4TargetBitField;
	u32 u4CurrValue;
	u4CurrValue = afe_read(addr);
	afe_write(addr, ((u4CurrValue & (~u4TargetBitField)) | u4TargetValue));
}

static inline u32 afe_read_bits(u32 addr, int bits, int len)
{
	u32 u4TargetBitField = ((0x1 << len) - 1) << bits;
	u32 u4CurrValue = afe_read(addr);
	return (u4CurrValue & u4TargetBitField) >> bits;
}

enum afe_sampling_rate afe_ext_dir_remapping_fs(u32 clk_value, u32 fs)
{
	extdir_clkinfo.clk_value = clk_value;
	enum afe_sampling_rate fs_mode, real_mode;

	switch (fs) {
	case 8000:
		fs_mode = FS_8000HZ;
		break;
	case 12000:
		fs_mode = FS_12000HZ;
		break;
	case 16000:
		fs_mode = FS_16000HZ;
		break;
	case 24000:
		fs_mode = FS_24000HZ;
		break;
	case 32000:
		fs_mode = FS_32000HZ;
		break;
	case 48000:
		fs_mode = FS_48000HZ;
		break;
	case 96000:
		fs_mode = FS_96000HZ;
		break;
	case 192000:
		fs_mode = FS_192000HZ;
		break;
	/*case 384000:
		fs_mode = FS_384000HZ;
		break;
		*/
	case 7350:
		fs_mode = FS_7350HZ;
		break;
	case 11025:
		fs_mode = FS_11025HZ;
		break;
	case 14700:
		fs_mode = FS_14700HZ;
		break;
	case 22050:
		fs_mode = FS_22050HZ;
		break;
	case 29400:
		fs_mode = FS_29400HZ;
		break;
	case 44100:
		fs_mode = FS_44100HZ;
		break;
	case 88200:
		fs_mode = FS_88200HZ;
		break;
	case 176400:
		fs_mode = FS_176400HZ;
		break;
	/*case 352800:
		fs_mode = FS_352800HZ;
		break;
		*/
	default:
		pr_err("%s() err FS vaule = %d\n", __func__, fs);
		return -EINVAL;
	}

	if (1 == extdir_clkinfo.clk_value) {
		if (fs_mode == FS_32000HZ)
			real_mode = FS_96000HZ;
	}
	if ((2 == extdir_clkinfo.clk_value) || (3 == extdir_clkinfo.clk_value)) {
		switch (fs_mode) {
		case FS_8000HZ:
			real_mode = FS_16000HZ;
			break;
		case FS_16000HZ:
			real_mode = FS_32000HZ;
			break;
		case FS_24000HZ:
			real_mode = FS_48000HZ;
			break;
		case FS_48000HZ:
			real_mode = FS_96000HZ;
			break;
		case FS_96000HZ:
			real_mode = FS_192000HZ;
			break;
		case FS_192000HZ:
			real_mode = FS_384000HZ;
			break;
		case FS_7350HZ:
			real_mode = FS_14700HZ;
			break;
		case FS_11025HZ:
			real_mode = FS_22050HZ;
			break;
		case FS_14700HZ:
			real_mode = FS_29400HZ;
			break;
		case FS_22050HZ:
			real_mode = FS_44100HZ;
			break;
		case FS_44100HZ:
			real_mode = FS_88200HZ;
			break;
		case FS_88200HZ:
			real_mode = FS_176400HZ;
			break;
		case FS_176400HZ:
			real_mode = FS_352800HZ;
			break;
		default:
			pr_err("%s() err fs_mode = %d\n", __func__, fs_mode);
			return -EINVAL;
		}
	}
	pr_debug("%s() real_mode = 0x%x\n", __func__, real_mode);
	return real_mode;
}

void afe_i2s_out_asrc_clock_sel(enum afe_i2s_out_id id, enum afe_i2s_asrc_clock_source source)
{

#ifdef CONFIG_MTK_CM4_USE_HIGH_FREQ_ASRC
	static DEFINE_SPINLOCK(asrc_clock_lock);
	unsigned long flags;
	spin_lock_irqsave(&asrc_clock_lock, flags);
#endif

	switch (id) {
	case AFE_I2S_OUT_1:
		switch (source) {
		case CLK_ASM_HIGH:
			/* i2s-out1 asrc clock is from asm_ck(high) */
			afe_msk_write(PWR1_ASM_CON1, 0x2 << 6, 0x3 << 6);
			break;
		case CLK_ASM_MID:
			/* i2s-out1 asrc clock is from asm_ck(mid) */
			afe_msk_write(PWR1_ASM_CON1, 0x1 << 6, 0x3 << 6);
			break;
		case CLK_ASM_LOW:
			/* i2s-out1 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR1_ASM_CON1, 0x0 << 6, 0x3 << 6);
			/* asm_ck(low) is from ckgen */
			/* it affects both i2s-out1 and i2s-out2 */
			afe_msk_write(AUDIO_TOP_CON3, 0x0 << 20, 0x1 << 20);
			break;
		case CLK_A1SYS:
			/* i2s-out1 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR1_ASM_CON1, 0x0 << 6, 0x3 << 6);
			/* asm_ck(low) is from a1sys */
			/* it affects both i2s-out1 and i2s-out2 */
			afe_msk_write(AUDIO_TOP_CON3,
				      (0x0 << 21) | (0x1 << 20),
				      (0x1 << 21) | (0x1 << 20));
			break;
		case CLK_A2SYS:
			/* i2s-out1 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR1_ASM_CON1, 0x0 << 6, 0x3 << 6);
			/* asm_ck(low) is from a2sys */
			/* it affects both i2s-out1 and i2s-out2 */
			afe_msk_write(AUDIO_TOP_CON3,
				      (0x1 << 21) | (0x1 << 20),
				      (0x1 << 21) | (0x1 << 20));
			break;
		default:
			break;
		}
		break;
	case AFE_I2S_OUT_2:
		switch (source) {
		case CLK_ASM_HIGH:
			/* i2s-out2 asrc clock is from asm_ck(high) */
			afe_msk_write(PWR1_ASM_CON1, 0x2 << 9, 0x3 << 9);
			break;
		case CLK_ASM_MID:
			/* i2s-out2 asrc clock is from asm_ck(mid) */
			afe_msk_write(PWR1_ASM_CON1, 0x1 << 9, 0x3 << 9);
			break;
		case CLK_ASM_LOW:
			/* i2s-out2 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR1_ASM_CON1, 0x0 << 9, 0x3 << 9);
			/* asm_ck(low) is from ckgen */
			/* it affects both i2s-out1 and i2s-out2 */
			afe_msk_write(AUDIO_TOP_CON3, 0x0 << 20, 0x1 << 20);
			break;
		case CLK_A1SYS:
			/* i2s-out2 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR1_ASM_CON1, 0x0 << 9, 0x3 << 9);
			/* asm_ck(low) is from a1sys */
			/* it affects both i2s-out1 and i2s-out2 */
			afe_msk_write(AUDIO_TOP_CON3,
				      (0x0 << 21) | (0x1 << 20),
				      (0x1 << 21) | (0x1 << 20));
			break;
		case CLK_A2SYS:
			/* i2s-out2 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR1_ASM_CON1, 0x0 << 9, 0x3 << 9);
			/* asm_ck(low) is from a2sys */
			/* it affects both i2s-out1 and i2s-out2 */
			afe_msk_write(AUDIO_TOP_CON3,
				      (0x1 << 21) | (0x1 << 20),
				      (0x1 << 21) | (0x1 << 20));
			break;
		default:
			break;
		}
		break;
	case AFE_I2S_OUT_3:
		switch (source) {
		case CLK_ASM_HIGH:
			/* i2s-out3 asrc clock is from asm_ck(high) */
			afe_msk_write(PWR2_ASM_CON1, 0x2 << 12, 0x3 << 12);
			break;
		case CLK_ASM_MID:
			/* i2s-out3 asrc clock is from asm_ck(mid) */
			afe_msk_write(PWR2_ASM_CON1, 0x1 << 12, 0x3 << 12);
			break;
		case CLK_ASM_LOW:
			/* i2s-out3 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR2_ASM_CON1, 0x0 << 12, 0x3 << 12);
			break;
		case CLK_A1SYS:
			pr_err("%s() error: i2s-out3 asrc clock can't select CLK_A1SYS\n", __func__);
			break;
		case CLK_A2SYS:
			pr_err("%s() error: i2s-out3 asrc clock can't select CLK_A2SYS\n", __func__);
			break;
		default:
			break;
		}
		break;
	case AFE_I2S_OUT_4:
		switch (source) {
		case CLK_ASM_HIGH:
			/* i2s-out4 asrc clock is from asm_ck(high) */
			afe_msk_write(PWR2_ASM_CON1, 0x2 << 15, 0x3 << 15);
			break;
		case CLK_ASM_MID:
			/* i2s-out4 asrc clock is from asm_ck(mid) */
			afe_msk_write(PWR2_ASM_CON1, 0x1 << 15, 0x3 << 15);
			break;
		case CLK_ASM_LOW:
			/* i2s-out4 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR2_ASM_CON1, 0x0 << 15, 0x3 << 15);
			break;
		case CLK_A1SYS:
			pr_err("%s() error: i2s-out4 asrc clock can't select CLK_A1SYS\n", __func__);
			break;
		case CLK_A2SYS:
			pr_err("%s() error: i2s-out4 asrc clock can't select CLK_A2SYS\n", __func__);
			break;
		default:
			break;
		}
		break;
	case AFE_I2S_OUT_5:
		switch (source) {
		case CLK_ASM_HIGH:
			/* i2s-out5 asrc clock is from asm_ck(high) */
			afe_msk_write(PWR2_ASM_CON1, 0x2 << 18, 0x3 << 18);
			break;
		case CLK_ASM_MID:
			/* i2s-out5 asrc clock is from asm_ck(mid) */
			afe_msk_write(PWR2_ASM_CON1, 0x1 << 18, 0x3 << 18);
			break;
		case CLK_ASM_LOW:
			/* i2s-out5 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR2_ASM_CON1, 0x0 << 18, 0x3 << 18);
			break;
		case CLK_A1SYS:
			pr_err("%s() error: i2s-out5 asrc clock can't select CLK_A1SYS\n", __func__);
			break;
		case CLK_A2SYS:
			pr_err("%s() error: i2s-out5 asrc clock can't select CLK_A2SYS\n", __func__);
			break;
		default:
			break;
		}
		break;
	case AFE_I2S_OUT_6:
		switch (source) {
		case CLK_ASM_HIGH:
			/* i2s-out6 asrc clock is from asm_ck(high) */
			afe_msk_write(PWR2_ASM_CON1, 0x2 << 21, 0x3 << 21);
			break;
		case CLK_ASM_MID:
			/* i2s-out6 asrc clock is from asm_ck(mid) */
			afe_msk_write(PWR2_ASM_CON1, 0x1 << 21, 0x3 << 21);
			break;
		case CLK_ASM_LOW:
			/* i2s-out6 asrc clock is from asm_ck(low) */
			afe_msk_write(PWR2_ASM_CON1, 0x0 << 21, 0x3 << 21);
			break;
		case CLK_A1SYS:
			pr_err("%s() error: i2s-out6 asrc clock can't select CLK_A1SYS\n", __func__);
			break;
		case CLK_A2SYS:
			pr_err("%s() error: i2s-out6 asrc clock can't select CLK_A2SYS\n", __func__);
			break;
		default:
			break;
		}
		break;
	}
#ifdef CONFIG_MTK_CM4_USE_HIGH_FREQ_ASRC
	spin_unlock_irqrestore(&asrc_clock_lock, flags);
#endif
}

void afe_enable(int en)
{
	int i;
	enum cg_clk_id clks[] = {
		MT_CG_INFRA_AUDIO,
		MT_CG_AUDIO_AFE_CONN,
	};
#ifdef SND_SOC_MTK_I2SOUT_KEEPCLK
	enum cg_clk_id clks1[] = {
		MT_CG_AUDIO_AFE,
		MT_CG_AUDIO_A1SYS,
		MT_CG_AUDIO_A2SYS
	};
#endif
	if (en) {
		afe_msk_write(CLK_AUDDIV_3, 0x3f << 23, 0x3f << 23); /* disable mclks of i2s1~6 by default */
		for (i = 0; i < ARRAY_SIZE(clks); ++i)
			enable_clock(clks[i], "AUDIO");
		afe_msk_write(AUDIO_TOP_CON5, PDN_MEMIF_MOD, PDN_MEMIF_MOD);
		afe_msk_write(ASYS_TOP_CON, A1SYS_TIMING_ON, A1SYS_TIMING_ON_MASK);
		/* i2s-out1/2/3/4/5/6 don't select sine-wave gen as source */
		afe_msk_write(AFE_SGEN_CON0, (0x1F << 27), (0x1F << 27));
		/* 0:26M, 1:APLL1(98.304M), 2:APLL2(90.3168M), 3:HADDS, 4:EXT1, 5:EXT2 */
		afe_msk_write(CLK_AUDDIV_3, AUD_MUX1_CLK_SEL_APLL1, AUD_MUX1_CLK_MASK);	/* 48K domain */
		afe_msk_write(CLK_AUDDIV_3, AUD_MUX2_CLK_SEL_APLL2, AUD_MUX2_CLK_MASK);	/* 44.1K domain */
		/* afe_msk_write(CLK_AUDDIV_3, 0x3<<6, AUD_HADDS_CLK_MASK); */	/* Hadds */
		afe_msk_write(CLK_AUDDIV_0, 0x1 << 16, AUD_A1SYS_K1_MASK);	/* APLL1 DIV Fix:APLL1/2 */
		afe_msk_write(CLK_AUDDIV_0, 0x1 << 24, AUD_A2SYS_K1_MASK);	/* APLL2 DIV Fix:APLL2/2 */
		/* APLL1 CK ENABLE  current apll1 & apll2 all use bit21, ECO will modify apll2 to bit22 */
		afe_msk_write(CLK_AUDDIV_3, AUD_A1SYS_K1_ON, AUD_A1SYS_K1_ON_MASK);
		afe_write(PWR1_ASM_CON1, 0x492);	/* i2s asrc clk is from asm_ck(high) 208M */
		afe_write(PWR2_ASM_CON1, 0x492492);	/* i2s asrc clk is from asm_ck(high) 208M */
#if defined(CONFIG_SND_SOC_ICX_AUDIO_MOBILE_NEXT) \
|| defined(CONFIG_SND_SOC_ICX_AULOS)
		/* boost i2s0   mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
                afe_write(0x10005F80, 0x0000);
                /* boost i2s1/2 mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
                afe_write(0x10005F70, 0x0040);
#else

#ifdef CONFIG_RICHO_RICOH5B
		/* boost i2s0   mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005F80, 0x0000);
		/* boost i2s1/2 mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005F70, 0x0044);
#else
		/* boost i2s0   mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005F80, /*0x0040*/0x40);
		/* boost i2s1/2 mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005F70, 0x0044);
#endif

#endif
		/* boost i2s3/4 mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005FE0, /*0x4400*/0x4400);
		/* boost i2s5   mclk,bck,lrck's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005F60, /*0x0004*/0x4);
		/* boost            spdif out's driving to 0(4mA),2(8mA),4(12mA),6(16mA) */
		afe_write(0x10005Fd0, /*0x0004*/0x4);
		/* for i2s-out multi-ch */
		afe_msk_write(ASYS_I2SO1_CON, 0x0 << LAT_DATA_EN_POS, 0x1 << LAT_DATA_EN_POS);
		afe_msk_write(ASYS_I2SO2_CON, 0x0 << LAT_DATA_EN_POS, 0x1 << LAT_DATA_EN_POS);
		afe_msk_write(PWR2_TOP_CON, 0x0,
			      (0x1 << LAT_DATA_EN_I2SO3_POS)
			      | (0x1 << LAT_DATA_EN_I2SO4_POS)
			      | (0x1 << LAT_DATA_EN_I2SO5_POS)
			      | (0x1 << LAT_DATA_EN_I2SO6_POS));
		/* for hdmi-tx */
		afe_msk_write(AUDIO_TOP_CON0, APB3_SEL, APB3_SEL | APB_R2T | APB_W2T);	/* set bus */
		afe_msk_write(AFE_DAC_CON0, AFE_ON, AFE_ON_MASK);
		/* afe_hwgain_init(AFE_HWGAIN_1); */
#ifdef SND_SOC_MTK_I2SOUT_KEEPCLK
		{
			pr_debug("Set clock keep\n");
			enable_pll(AUD1PLL, "AUDIO");
			enable_pll(AUD2PLL, "AUDIO");
			for (i = 0; i < ARRAY_SIZE(clks1); ++i)
				enable_clock(clks1[i], "AUDIO");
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
			for (i = 0; i < AFE_I2S_OUT_NUM; ++i) {
#ifdef CONFIG_SND_SOC_ICX_AUDIO_SOUNDBAR
				if (i < AFE_I2S_OUT_5)
					i2s_config.slave = 0;
				else
					i2s_config.slave = 1;
#endif
				afe_i2s_out_configurate(AFE_I2S_OUT_1 + i, &i2s_config);
				afe_i2s_power_on_mclk(AFE_I2S_OUT_1 + i, 1);
				afe_i2s_out_enable(AFE_I2S_OUT_1 + i, 1);
			}
		}
#endif
	} else {
#ifdef SND_SOC_MTK_I2SOUT_KEEPCLK
		{
			pr_debug("Stop clock keep\n");
			for (i = 0; i < AFE_I2S_OUT_NUM; ++i) {
				afe_i2s_out_enable(AFE_I2S_OUT_1 + i, 0);
				afe_i2s_power_on_mclk(AFE_I2S_OUT_1 + i, 0);
			}
			for (i = 0; i < ARRAY_SIZE(clks1); ++i)
				disable_clock(clks1[i], "AUDIO");
			disable_pll(AUD1PLL, "AUDIO");
			disable_pll(AUD2PLL, "AUDIO");
		}
#else
		keep_clock_control(0x00); /* I2S keep clock flag reset */
#endif
		afe_msk_write(AFE_DAC_CON0, AFE_OFF, AFE_ON_MASK);
		for (i = ARRAY_SIZE(clks) - 1; i >= 0; --i)
			disable_clock(clks[i], "AUDIO");
	}
}

void afe_power_mode(enum power_mode mode)
{
	u32 val = (mode == LOW_POWER_MODE)
		  ? CLK_AUD_INTBUS_SEL_CLK26M : CLK_AUD_INTBUS_SEL_SYSPLL1D4;

	afe_msk_write(CLK_CFG_3, val, CLK_AUD_INTBUS_SEL_MASK);
}

static void trigger_cm4_soft0_irq(void)
{
	/* trigger soft0_irq_b to CM4 */
	afe_msk_write(CMSYS_BASE + 0x10, 0x0 << 2, 0x1 << 2);
}

static int is_cm4_soft0_irq_cleared(void)
{
	return (afe_read(CMSYS_BASE + 0x10) & (0x1 << 2)) >> 2;
}

unsigned char *afe_sram_virt(void)
{
	return (unsigned char *)IO_PHYS_TO_VIRT(AFE_INTERNAL_SRAM_PHYS_BASE);
}

u32 afe_sram_phys(void)
{
	return AFE_INTERNAL_SRAM_PHYS_BASE;
}

size_t afe_sram_size(void)
{
	return AFE_INTERNAL_SRAM_SIZE;
}

void afe_spdif_out2_source_sel(enum spdif_out2_source s)
{
	switch (s) {
	case SPDIF_OUT2_SOURCE_IEC2:
		afe_msk_write(AFE_SPDIFIN_CFG1, (0x0 << 11), (0x1 << 11));
		break;
	case SPDIF_OUT2_SOURCE_OPTICAL_IN:
		afe_msk_write(AFE_SPDIFIN_BR, (0x1 << 25), (0x1 << 25));
		afe_msk_write(AFE_SPDIFIN_CFG1, (0x1 << 11), (0x1 << 11));
		break;
	case SPDIF_OUT2_SOURCE_COAXIAL_IN:
		afe_msk_write(AFE_SPDIFIN_BR, (0x0 << 25), (0x1 << 25));
		afe_msk_write(AFE_SPDIFIN_CFG1, (0x1 << 11), (0x1 << 11));
		break;
	default:
		break;
	}
}

/******************** interconnection ********************/

int itrcon_connect(enum itrcon_in in, enum itrcon_out out, int connect)
{
	u32 addr;
	unsigned int bit_pos;
	connect = !!connect;
	if (out > O33) {
		pr_err("%s() error: bad output port %d\n", __func__, out);
		return -EINVAL;
	}
	if (in <= I31) {
		addr = AFE_CONN0 + out * 4;
		bit_pos = in;
	} else if (I32 <= in && in <= I36) {
		/* AFE_CONN35: O04 O03 O02 O01 O00
		   AFE_CONN36: O09 O08 O07 O06 O05
		   ...
		   AFE_CONN41:     O33 O32 O31 O30 */
		addr = AFE_CONN35 + (out / 5) * 4;
		bit_pos = (out % 5) * 6 + (in - I32);
	} else {
		pr_err("%s() error: bad input port %d\n", __func__, in);
		return -EINVAL;
	}
	pr_debug("%s() %s I_%d -> O_%d\n", __func__, connect ? "connect" : "disconnect", in, out);
	afe_msk_write(addr, connect << bit_pos, 0x1 << bit_pos);
	return 0;
}

void itrcon_disconnectall(void)
{
	u32 addr;
	pr_debug("%s()\n", __func__);
	for (addr = AFE_CONN0; addr <= AFE_CONN33; addr += 4)
		afe_write(addr, 0x0);
	for (addr = AFE_CONN35; addr <= AFE_CONN40; addr += 4)
		/* clear BIT29 ~ BIT0 */
		afe_msk_write(addr, 0x0, 0x3fffffff);
	/* clear BIT23 ~ BIT0 */
	afe_msk_write(AFE_CONN41, 0x0, 0xffffff);
}

int itrcon_rightshift1bit(enum itrcon_out out, int shift)
{
	u32 addr;
	unsigned int bit_pos;
	shift = !!shift;
	pr_debug("%s() %s right shift 1 bit for O_%d\n", __func__, shift ? "enable" : "disable",
		 out);
	if (out <= O31) {
		addr = AFE_CONN34;
		bit_pos = out;
	} else if (O32 <= out && out <= O33) {
		addr = AFE_CONN41;
		bit_pos = out - O32 + 24;
	} else {
		pr_err("%s() bad output port: %d\n", __func__, out);
		return -EINVAL;
	}
	afe_msk_write(addr, shift << bit_pos, 0x1 << bit_pos);
	return 0;
}

void itrcon_noshiftall(void)
{
	pr_debug("%s()\n", __func__);
	afe_write(AFE_CONN34, 0x0);
	/* clear BIT25 BIT24 */
	afe_msk_write(AFE_CONN41, 0x0, 0x3000000);
}

int a1sys_start(int working_pll, itrcon_action itrcon, int start)
{
	static DEFINE_SPINLOCK(a1sys_started_lock);
	static int a1sys_started;

	unsigned long flags;
	spin_lock_irqsave(&a1sys_started_lock, flags);
	if (start) {
		if (a1sys_started == 0) {
			if (working_pll != NR_PLLS)
				enable_pll(working_pll, "AUDIO");
			enable_clock(MT_CG_AUDIO_A1SYS, "AUDIO");
			udelay(200);
			enable_clock(MT_CG_AUDIO_AFE, "AUDIO");
		}
		if (itrcon)
			itrcon(1);
		++a1sys_started;
	} else {
		if (itrcon)
			itrcon(0);
		if (a1sys_started > 0) {
			if (--a1sys_started == 0) {
				if (itrcon)
					udelay(200);
				disable_clock(MT_CG_AUDIO_AFE, "AUDIO");
				disable_clock(MT_CG_AUDIO_A1SYS, "AUDIO");
				if (working_pll != NR_PLLS)
					disable_pll(working_pll, "AUDIO");
			}
		}
	}
	spin_unlock_irqrestore(&a1sys_started_lock, flags);
	return 0;
}


/******************** memory interface ********************/

int afe_memif_enable(enum afe_mem_interface memif, int en)
{
	u32 val, msk;
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	en = !!en;
	val = (en << memif);
	msk = (0x1 << memif);
	if (memif == AFE_MEM_NONE || memif == AFE_MEM_RESERVED) {
		pr_err("%s() invalid memif\n", __func__);
		return -EINVAL;
	}
	if (memif == AFE_MEM_DLMCH) {	/* jiechao.wei said if you want to use DLMCH, DL1 should be enabled too */
		val |= (en << AFE_MEM_DL1);
		msk |= (0x1 << AFE_MEM_DL1);
	}
	spin_lock_irqsave(&lock,flags);
	afe_msk_write(AFE_DAC_CON0, val, msk);
	spin_unlock_irqrestore(&lock,flags);
	if (AFE_MEM_ULMCH == memif)
		afe_multilinein_enable(en);
	return 0;
}

/* for i2s multi channel in */
int afe_memifs_enable(enum afe_mem_interface *memifs, size_t num, int en)
{
	int i;
	u32 val = 0, msk = 0;
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	en = !!en;
	if (num <= 0)
		return 0;
	for (i = 0; i < num; ++i) {
		enum afe_mem_interface memif = memifs[i];
		if (memif == AFE_MEM_NONE || memif == AFE_MEM_RESERVED) {
			pr_err("%s() invalid memif\n", __func__);
			return -EINVAL;
		}
		val |= (en << memif);
		msk |= (0x1 << memif);
	}
	spin_lock_irqsave(&lock,flags);
	afe_msk_write(AFE_DAC_CON0, val, msk);
	spin_unlock_irqrestore(&lock,flags);
	return 0;
}

int afe_memif_configurate(enum afe_mem_interface memif,  struct afe_memif_config *config)
{
	u32 base, end;
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	static const char *name[AFE_MEM_NUM] = {
		"AFE_MEM_NONE"		/* 0 */
		, "AFE_MEM_DL1"		/* 1 */
		, "AFE_MEM_DL2"		/* 2 */
		, "AFE_MEM_DL3"		/* 3 */
		, "AFE_MEM_DL4"		/* 4 */
		, "AFE_MEM_DL5"		/* 5 */
		, "AFE_MEM_DL6"		/* 6 */
		, "AFE_MEM_DLMCH"	/* 7 */
		, "AFE_MEM_ARB1"	/* 8 */
		, "AFE_MEM_DSDR"	/* 9 */
		, "AFE_MEM_UL1"		/* 10 */
		, "AFE_MEM_UL2"		/* 11 */
		, "AFE_MEM_UL3"		/* 12 */
		, "AFE_MEM_UL4"		/* 13 */
		, "AFE_MEM_UL5"		/* 14 */
		, "AFE_MEM_UL6"		/* 15 */
		, "AFE_MEM_ULMCH"	/* 16 */
		, "AFE_MEM_DAI"		/* 17 */
		, "AFE_MEM_MOD_PCM"	/* 18 */
		, "reserved"		/* 19 */
		, "AFE_MEM_AWB"		/* 20 */
		, "AFE_MEM_AWB2"	/* 21 */
		, "AFE_MEM_DSDW"	/* 22 */
		, "AFE_MEM_DUMMY_ULM"	/* 23 */
	};
	if (config == NULL)
		return -ENOMEM;
	base = config->buffer.base;
	end = base + config->buffer.size - 1;
	if (memif > AFE_MEM_DSDW || memif == AFE_MEM_NONE || memif == AFE_MEM_RESERVED) {
		pr_err("%s() invalid memif %d\n", __func__, memif);
		return -EINVAL;
	}
	pr_debug("%s() memif=%s, base=0x%x, size=0x%x, fs=%u\n", __func__, name[memif], base,
		 config->buffer.size, (memif == AFE_MEM_DAI || memif == AFE_MEM_MOD_PCM)
		 ? (config->daimod_fs + 1) * 8000 : fs_integer(config->fs));
	if (config->buffer.size == 0 || (base & 0xF) != 0x0 || (end & 0xF) != 0xF) {
		pr_err("%s() invalid buffer: base=0x%08x, end=0x%08x\n", __func__, base, end);
		return -EINVAL;
	}
	spin_lock_irqsave(&lock,flags);
	switch (memif) {
	case AFE_MEM_DL1:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_PAIR_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DL1_HD_AUDIO_ON, DL1_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DL1_HD_AUDIO_OFF, DL1_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON1, (config->fs << 0), DL1_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 24) | (config->channel << 16),
			      DL1_MSB_OR_LSB_FIRST_MASK | DL1_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 0), DL1_DSD_WIDTH_MASK);
		afe_write(AFE_DL1_BASE, base);
		afe_write(AFE_DL1_END, end);
		break;
	case AFE_MEM_DL2:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_PAIR_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DL2_HD_AUDIO_ON, DL2_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DL2_HD_AUDIO_OFF, DL2_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON1, (config->fs << 5), DL2_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 25) | (config->channel << 17),
			      DL2_MSB_OR_LSB_FIRST_MASK | DL2_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 2), DL2_DSD_WIDTH_MASK);
		afe_write(AFE_DL2_BASE, base);
		afe_write(AFE_DL2_END, end);
		break;
	case AFE_MEM_DL3:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_PAIR_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DL3_HD_AUDIO_ON, DL3_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DL3_HD_AUDIO_OFF, DL3_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON1, (config->fs << 10), DL3_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 26) | (config->channel << 18),
			      DL3_MSB_OR_LSB_FIRST_MASK | DL3_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 4), DL3_DSD_WIDTH_MASK);
		afe_write(AFE_DL3_BASE, base);
		afe_write(AFE_DL3_END, end);
		break;
	case AFE_MEM_DL4:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_PAIR_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DL4_HD_AUDIO_ON, DL4_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DL4_HD_AUDIO_OFF, DL4_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON1, (config->fs << 15), DL4_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 27) | (config->channel << 19),
			      DL4_MSB_OR_LSB_FIRST_MASK | DL4_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 6), DL4_DSD_WIDTH_MASK);
		afe_write(AFE_DL4_BASE, base);
		afe_write(AFE_DL4_END, end);
		break;
	case AFE_MEM_DL5:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_PAIR_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DL5_HD_AUDIO_ON, DL5_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DL5_HD_AUDIO_OFF, DL5_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON1, (config->fs << 20), DL5_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 28) | (config->channel << 20),
			      DL5_MSB_OR_LSB_FIRST_MASK | DL5_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 8), DL5_DSD_WIDTH_MASK);
		afe_write(AFE_DL5_BASE, base);
		afe_write(AFE_DL5_END, end);
		break;
	case AFE_MEM_DL6:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_PAIR_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DL6_HD_AUDIO_ON, DL6_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DL6_HD_AUDIO_OFF, DL6_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON1, (config->fs << 25), DL6_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 29) | (config->channel << 21),
			      DL6_MSB_OR_LSB_FIRST_MASK | DL6_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 10), DL6_DSD_WIDTH_MASK);
		afe_write(AFE_DL6_BASE, base);
		afe_write(AFE_DL6_END, end);
		break;
	case AFE_MEM_DLMCH:
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_OUT_SEL_FULL_INTERLEAVE,
			      DLMCH_OUT_SEL_MASK);
		/* jiechao.wei solves zero data problem */
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, DLMCH_PBUF_SIZE_32BYTES, DLMCH_PBUF_SIZE_MASK);
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, (config->hd_audio << 28), DLMCH_BIT_WIDTH_MASK);
		/* jiechao.wei said DLMCH uses DL1's mode */
		afe_msk_write(AFE_DAC_CON1, (config->fs << 0), DL1_MODE_MASK);
		afe_msk_write(AFE_MEMIF_PBUF_SIZE, (config->dlmch_ch_num << 24), DLMCH_CH_NUM_MASK);
		afe_write(AFE_DLMCH_BASE, base);
		afe_write(AFE_DLMCH_END, end);
		break;
	case AFE_MEM_ARB1:
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, ARB1_HD_AUDIO_ON, ARB1_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, ARB1_HD_AUDIO_OFF, ARB1_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->fs << 10), ARB1_MODE_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->channel << 22), ARB1_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 12), ARB1_DSD_WIDTH_MASK);
		afe_write(AFE_ARB1_BASE, base);
		afe_write(AFE_ARB1_END, end);
		break;
	case AFE_MEM_DSDR:
		if (config->hd_audio)
			afe_msk_write(AFE_MEMIF_HD_CON0, DSDR_HD_AUDIO_ON, DSDR_HD_AUDIO_MASK);
		else
			afe_msk_write(AFE_MEMIF_HD_CON0, DSDR_HD_AUDIO_OFF, DSDR_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 30) | (config->channel << 23),
			      DSDR_MSB_OR_LSB_FIRST_MASK | DSDR_DATA_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 14), DSDR_DSD_WIDTH_MASK);
		afe_write(AFE_DSDR_BASE, base);
		afe_write(AFE_DSDR_END, end);
		break;
	case AFE_MEM_UL1:
		afe_msk_write(AFE_DAC_CON2, (config->fs << 0), VUL_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 24) | (config->channel << 0),
			      VUL_MSB_OR_LSB_FIRST_MASK | VUL_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 1), VUL_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 0), VUL_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 16), VUL_DSD_WIDTH_MASK);
		afe_write(AFE_VUL_BASE, base);
		afe_write(AFE_VUL_END, end);
		break;
	case AFE_MEM_UL2:
		afe_msk_write(AFE_DAC_CON2, (config->fs << 5), UL2_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 25) | (config->channel << 2),
			      UL2_MSB_OR_LSB_FIRST_MASK | UL2_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 3), UL2_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 2), UL2_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 18), UL2_DSD_WIDTH_MASK);
		afe_write(AFE_UL2_BASE, base);
		afe_write(AFE_UL2_END, end);
		break;
	case AFE_MEM_UL3:
		afe_msk_write(AFE_DAC_CON2, (config->fs << 10), UL3_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 26) | (config->channel << 4),
			      UL3_MSB_OR_LSB_FIRST_MASK | UL3_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 5), UL3_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 4), UL3_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 20), UL3_DSD_WIDTH_MASK);
		afe_write(AFE_UL3_BASE, base);
		afe_write(AFE_UL3_END, end);
		break;
	case AFE_MEM_UL4:
		afe_msk_write(AFE_DAC_CON2, (config->fs << 15), UL4_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 27) | (config->channel << 6),
			      UL4_MSB_OR_LSB_FIRST_MASK | UL4_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 7), UL4_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 6), UL4_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 22), UL4_DSD_WIDTH_MASK);
		afe_write(AFE_UL4_BASE, base);
		afe_write(AFE_UL4_END, end);
		break;
	case AFE_MEM_UL5:
		afe_msk_write(AFE_DAC_CON2, (config->fs << 20), UL5_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 28) | (config->channel << 8),
			      UL5_MSB_OR_LSB_FIRST_MASK | UL5_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 9), UL5_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 8), UL5_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 24), UL5_DSD_WIDTH_MASK);
		afe_write(AFE_UL5_BASE, base);
		afe_write(AFE_UL5_END, end);
		break;
	case AFE_MEM_UL6:
		afe_msk_write(AFE_DAC_CON2, (config->fs << 25), UL6_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 29) | (config->channel << 10),
			      UL6_MSB_OR_LSB_FIRST_MASK | UL6_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 11), UL6_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 10), UL6_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 26), UL6_DSD_WIDTH_MASK);
		afe_write(AFE_UL6_BASE, base);
		afe_write(AFE_UL6_END, end);
		break;
	case AFE_MEM_ULMCH:
		afe_msk_write(AFE_DAC_CON4, (config->channel << 12), ULMCH_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 13), ULMCH_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 12), ULMCH_HD_AUDIO_MASK);
		afe_write(AFE_ULMCH_BASE, base);
		afe_write(AFE_ULMCH_END, end);
		break;
	case AFE_MEM_AWB:
		afe_msk_write(AFE_DAC_CON3, (config->fs << 0), AWB_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 30) | (config->channel << 16),
			      AWB_MSB_OR_LSB_FIRST_MASK | AWB_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 17), AWB_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 14), AWB_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 28), AWB_DSD_WIDTH_MASK);
		afe_write(AFE_AWB_BASE, base);
		afe_write(AFE_AWB_END, end);
		break;
	case AFE_MEM_AWB2:
		afe_msk_write(AFE_DAC_CON3, (config->fs << 5), AWB2_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->first_bit << 31) | (config->channel << 18),
			      AWB2_MSB_OR_LSB_FIRST_MASK | AWB2_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 19), AWB2_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 16), AWB2_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON5, (config->dsd_width << 30), AWB2_DSD_WIDTH_MASK);
		afe_write(AFE_AWB2_BASE, base);
		afe_write(AFE_AWB2_END, end);
		break;
	case AFE_MEM_DAI:
		afe_msk_write(AFE_DAC_CON2, (config->daimod_fs << 30), DAI_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->dup_write << 14), DAI_DUP_WR_MASK);
		afe_write(AFE_DAI_BASE, base);
		afe_write(AFE_DAI_END, end);
		break;
	case AFE_MEM_MOD_PCM:
		afe_msk_write(AFE_DAC_CON2, (config->daimod_fs << 31), MOD_PCM_MODE_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->dup_write << 15), MOD_PCM_DUP_WR_MASK);
		afe_write(AFE_MOD_PCM_BASE, base);
		afe_write(AFE_MOD_PCM_END, end);
		break;
	case AFE_MEM_DSDW:
		afe_msk_write(AFE_DAC_CON3, (config->first_bit << 31), DSDW_MSB_OR_LSB_FIRST_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->channel << 20), DSDW_DATA_MASK);
		if (config->channel == MONO)
			afe_msk_write(AFE_DAC_CON4, (config->mono_sel << 21), DSDW_R_MONO_MASK);
		afe_msk_write(AFE_MEMIF_HD_CON1, (config->hd_audio << 18), DSDW_HD_AUDIO_MASK);
		afe_msk_write(AFE_DAC_CON4, (config->dsd_width << 22), DSDW_DSD_WIDTH_MASK);
		afe_write(AFE_DSDW_BASE, base);
		afe_write(AFE_DSDW_END, end);
		break;
	default:
		spin_unlock_irqrestore(&lock,flags);
		pr_err("%s() error: wrong memif %d\n", __func__, memif);
		return -EINVAL;
	}
	spin_unlock_irqrestore(&lock,flags);
	return 0;
}

int afe_memif_pointer(enum afe_mem_interface memif, u32 *cur_ptr)
{
	static const u32 regs[] = {
		0,		/* AFE_MEM_NONE    =  0, */
		AFE_DL1_CUR,	/* AFE_MEM_DL1     =  1, */
		AFE_DL2_CUR,	/* AFE_MEM_DL2     =  2, */
		AFE_DL3_CUR,	/* AFE_MEM_DL3     =  3, */
		AFE_DL4_CUR,	/* AFE_MEM_DL4     =  4, */
		AFE_DL5_CUR,	/* AFE_MEM_DL5     =  5, */
		AFE_DL6_CUR,	/* AFE_MEM_DL6     =  6, */
		AFE_DLMCH_CUR,	/* AFE_MEM_DLMCH   =  7, */
		AFE_ARB1_CUR,	/* AFE_MEM_ARB1    =  8, */
		AFE_DSDR_CUR,	/* AFE_MEM_DSDR    =  9, */
		AFE_VUL_CUR,	/* AFE_MEM_UL1     = 10, */
		AFE_UL2_CUR,	/* AFE_MEM_UL2     = 11, */
		AFE_UL3_CUR,	/* AFE_MEM_UL3     = 12, */
		AFE_UL4_CUR,	/* AFE_MEM_UL4     = 13, */
		AFE_UL5_CUR,	/* AFE_MEM_UL5     = 14, */
		AFE_UL6_CUR,	/* AFE_MEM_UL6     = 15, */
		AFE_ULMCH_CUR,	/* AFE_MEM_ULMCH   = 16, */
		AFE_DAI_CUR,	/* AFE_MEM_DAI     = 17, */
		AFE_MOD_PCM_CUR,/* AFE_MEM_MOD_PCM = 18, */
		0,		/* AFE_MEM_RESERVED= 19, */
		AFE_AWB_CUR,	/* AFE_MEM_AWB     = 20, */
		AFE_AWB2_CUR,	/* AFE_MEM_AWB2    = 21, */
		AFE_DSDW_CUR,	/* AFE_MEM_DSDW    = 22  */
		AFE_VUL_CUR,	/* AFE_MEM_DUMMY_ULM = 23, */
	};
	if (memif >= AFE_MEM_NUM) {
		pr_err("%s() error: invalid memif %u\n", __func__, memif);
		return -EINVAL;
	}

	if (regs[memif] == 0) {
		pr_err("%s() error: out of range memif %u\n", __func__, memif);
		return -EINVAL;
	}

	if (cur_ptr == NULL)
		return -ENOMEM;
	*cur_ptr = afe_read(regs[memif]);
	return 0;
}

int afe_memif_base(enum afe_mem_interface memif, u32 *base)
{
	static const u32 regs[] = {
		0,		/* AFE_MEM_NONE    =  0, */
		AFE_DL1_BASE,	/* AFE_MEM_DL1     =  1, */
		AFE_DL2_BASE,	/* AFE_MEM_DL2     =  2, */
		AFE_DL3_BASE,	/* AFE_MEM_DL3     =  3, */
		AFE_DL4_BASE,	/* AFE_MEM_DL4     =  4, */
		AFE_DL5_BASE,	/* AFE_MEM_DL5     =  5, */
		AFE_DL6_BASE,	/* AFE_MEM_DL6     =  6, */
		AFE_DLMCH_BASE,	/* AFE_MEM_DLMCH   =  7, */
		AFE_ARB1_BASE,	/* AFE_MEM_ARB1    =  8, */
		AFE_DSDR_BASE,	/* AFE_MEM_DSDR    =  9, */
		AFE_VUL_BASE,	/* AFE_MEM_UL1     = 10, */
		AFE_UL2_BASE,	/* AFE_MEM_UL2     = 11, */
		AFE_UL3_BASE,	/* AFE_MEM_UL3     = 12, */
		AFE_UL4_BASE,	/* AFE_MEM_UL4     = 13, */
		AFE_UL5_BASE,	/* AFE_MEM_UL5     = 14, */
		AFE_UL6_BASE,	/* AFE_MEM_UL6     = 15, */
		AFE_ULMCH_BASE,	/* AFE_MEM_ULMCH   = 16, */
		AFE_DAI_BASE,	/* AFE_MEM_DAI     = 17, */
		AFE_MOD_PCM_BASE,/*AFE_MEM_MOD_PCM = 18, */
		0,		/* AFE_MEM_RESERVED= 19, */
		AFE_AWB_BASE,	/* AFE_MEM_AWB     = 20, */
		AFE_AWB2_BASE,	/* AFE_MEM_AWB2    = 21, */
		AFE_DSDW_BASE,	/* AFE_MEM_DSDW    = 22 */
		AFE_VUL_BASE,   /* AFE_MEM_DUMMY_ULM = 23, */
	};
	if (memif >= AFE_MEM_NUM) {
		pr_err("%s() error: invalid memif %u\n", __func__, memif);
		return -EINVAL;
	}

	if (regs[memif] == 0) {
		pr_err("%s() error: out of range memif %u\n", __func__, memif);
		return -EINVAL;
	}

	if (base == NULL)
		return -ENOMEM;
	*base = afe_read(regs[memif]);
	return 0;
}


/******************** irq ********************/

u32 afe_irq_status(void)
{
	return afe_read(AFE_IRQ_STATUS);

}

void afe_irq_clear(u32 status)
{
	/*afe_msk_write(AFE_IRQ_CLR, status, IRQ_CLR_ALL);*/
	afe_write(AFE_IRQ_CLR, status);
}

u32 asys_irq_status(void)
{
	return afe_read(ASYS_IRQ_STATUS);
}

void asys_irq_clear(u32 status)
{
	/*afe_msk_write(ASYS_IRQ_CLR, status, ASYS_IRQ_CLR_ALL);*/
	afe_write(ASYS_IRQ_CLR, status);
}

int audio_irq_configurate(enum audio_irq_id id,  struct audio_irq_config *config)
{
	u32 afe_fs_mode;
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	switch (config->mode) {
	case FS_8000HZ:
		afe_fs_mode = 0;
		break;
	case FS_12000HZ:
		afe_fs_mode = 1;
		break;
	case FS_16000HZ:
		afe_fs_mode = 2;
		break;
	case FS_24000HZ:
		afe_fs_mode = 3;
		break;
	case FS_32000HZ:
		afe_fs_mode = 4;
		break;
	case FS_48000HZ:
		afe_fs_mode = 5;
		break;
	case FS_96000HZ:
		afe_fs_mode = 6;
		break;
	case FS_192000HZ:
	case FS_384000HZ:
		afe_fs_mode = 7;
		break;
	case FS_11025HZ:
		afe_fs_mode = 9;
		break;
	case FS_22050HZ:
		afe_fs_mode = 0xb;
		break;
	case FS_44100HZ:
		afe_fs_mode = 0xd;
		break;
	case FS_88200HZ:
		afe_fs_mode = 0xe;
		break;
	case FS_176400HZ:
	case FS_352800HZ:
		afe_fs_mode = 0xf;
		break;
	default:
		afe_fs_mode = 5;
		break;
	}

	/*When I2S slave mode. needn't set IRQ FS mode*/
	if (extdir_clkinfo.extdir_en && (1 == extdir_clkinfo.clk_mux || 2 == extdir_clkinfo.clk_mux)
			&& (config->mode < FS_I2S1 || config->mode > FS_I2S6)) {
		config->mode = afe_ext_dir_remapping_fs(extdir_clkinfo.clk_value, extdir_clkinfo.fs);
		config->mode |= (1 << 4); /*select a2sys when Ext_DIR ,44k/48K domain depend on the Ext_CLK*/
	}

	if (extclk_set.extclk_en && (config->mode < FS_I2S1 || config->mode > FS_I2S6))
		config->mode |= (1 << 4); /*select a2sys ,44k/48K domain depend on the Ext_CLK*/

	if ((afe_read(CLK_AUDDIV_3) & AUD_MUX2_CLK_MASK) == AUD_MUX2_CLK_SEL_HADDS2) {
		pr_debug("%s() Hdmirx clk sync:memif sel hadds2 clk CLK_AUDDIV_3[0x%x]\n", __func__,
			(afe_read(CLK_AUDDIV_3) & AUD_MUX2_CLK_MASK));
		config->mode |= (1 << 4); /*select a2sys domain when HDMI TX use HADDS2*/
	}

	pr_debug("%s() id=%d, mode=%u, init_val=%u\n", __func__, id, config->mode, config->init_val);

	spin_lock_irqsave(&lock,flags);
	if (id >= IRQ_ASYS_IRQ1 && id <= IRQ_ASYS_IRQ16) {
		u32 addrCON;
		addrCON = ASYS_IRQ1_CON + (id - IRQ_ASYS_IRQ1) * 4;
		afe_msk_write(addrCON, (config->mode << 24) | (config->init_val << 0)
			      , (0x1f << 24) | (0xffffff << 0));
	}
	/* hdmi-i2s-hdmi-tx irq counter */
	else if (id == IRQ_AFE_HDMI)
		afe_msk_write(AFE_IRQ_CNT5, config->init_val << 0, 0xffffffff);
	else if (id == IRQ_AFE_IRQ1) {
		afe_msk_write(AFE_IRQ_CON, afe_fs_mode << 4, IRQ1_FS_MASK);
		afe_msk_write(AFE_IRQ_CNT1, config->init_val, IRQ_CNT1_MASK);
	} else if (id == IRQ_AFE_IRQ2) {
		afe_msk_write(AFE_IRQ_CON, afe_fs_mode << 8, IRQ2_FS_MASK);
		afe_msk_write(AFE_IRQ_CNT2, config->init_val, IRQ_CNT2_MASK);
	}
	spin_unlock_irqrestore(&lock,flags);
	return 0;
}

int audio_irq_enable(enum audio_irq_id id, int en)
{
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	en = !!en;
	pr_debug("%s() %s for id=%d\n", __func__, en ? "enable" : "disable", id);
	spin_lock_irqsave(&lock,flags);
	if (id >= IRQ_ASYS_IRQ1 && id <= IRQ_ASYS_IRQ16) {
		u32 addrCON;
		addrCON = ASYS_IRQ1_CON + (id - IRQ_ASYS_IRQ1) * 4;
		afe_msk_write(addrCON, en << 31, 0x1 << 31);
	} else if (id == IRQ_AFE_SPDIF2)
		afe_msk_write(AFE_IRQ_CON, (en << 3), IRQ4_ON);
	/* hdmi-i2s-hdmi-tx */
	else if (id == IRQ_AFE_HDMI)
		afe_msk_write(AFE_IRQ_CON, (en << 12), IRQ5_ON);
	/* hdmi-iec-hdmi-tx */
	else if (id == IRQ_AFE_SPDIF)
		afe_msk_write(AFE_IRQ_CON, (en << 13), IRQ6_ON);
	else if (id == IRQ_AFE_IRQ1)
		afe_msk_write(AFE_IRQ_CON, (en << 0), IRQ1_ON);
	else if (id == IRQ_AFE_IRQ2)
		afe_msk_write(AFE_IRQ_CON, (en << 1), IRQ2_ON);
	else if (id == IRQ_AFE_MULTIIN)
		afe_msk_write(AFE_IRQ_CON, (en << 2), IRQ_MULTI_ON);
	else {
		spin_unlock_irqrestore(&lock,flags);
		pr_warn("%s() %s for id=%d has not been implemented\n",
			__func__, en ? "enable" : "disable", id);
		return -EINVAL;
	}
	spin_unlock_irqrestore(&lock,flags);
	return 0;
}

#define ASYS_MON_LOCK_BIT (1)
static volatile long asys_mon_lock = 0;
static u32 audio_irq_cnt_mon_asys(enum audio_irq_id id)
{
	u32 asys_irq_mon_sel = (id - IRQ_ASYS_IRQ1) << 0;
	if (test_and_set_bit(ASYS_MON_LOCK_BIT, &asys_mon_lock) == 0) {
		smp_mb();
		while (1) {
			afe_msk_write(ASYS_IRQ_CONFIG, asys_irq_mon_sel, ASYS_IRQ_MON_SEL_MASK);
			u32 tmp1, tmp2;
			/*
			 * hailang.deng said the monitor value should be read twice,
			 * it is valid only if they are equal
			 */
			tmp1 = afe_read(ASYS_IRQ_MON2) & IRQ_CNT_STATUS_MASK;
			tmp2 = afe_read(ASYS_IRQ_MON2) & IRQ_CNT_STATUS_MASK;
			if (tmp1 == tmp2) {
				smp_mb();
				if (test_and_clear_bit(ASYS_MON_LOCK_BIT, &asys_mon_lock) == 1) {
					return tmp1;
				} else {
					return 0;
				}
			}
		}
	}
	return 0;
}

/*
 * audio_irq_cnt_mon()
 * Return value: 0            - invalid
 *               1 ~ init_val - how many samples remained before triggering interrupt
 */
u32 audio_irq_cnt_mon(enum audio_irq_id id)
{
	u32 addr = 0, mask;
	if (id >= IRQ_ASYS_IRQ1 && id <= IRQ_ASYS_IRQ16) {
		return audio_irq_cnt_mon_asys(id);
	} else if (id >= IRQ_AFE_IRQ1 && id <= IRQ_AFE_IRQ2) {
		addr = AFE_IRQ1_MCU_CNT_MON + (id - IRQ_AFE_IRQ1) * 4;
		mask = AFE_IRQ_MCU_CNT_MON_MASK;
	}
	if (addr) {
		while (1) {
			u32 tmp1, tmp2;
			/*
			 * hailang.deng said the monitor value should be read twice,
			 * it is valid only if they are equal
			 */
			tmp1 = afe_read(addr) & mask;
			tmp2 = afe_read(addr) & mask;
			if (tmp1 == tmp2)
				return tmp1;
		}
	} else
		return 0;
}

static DEFINE_SPINLOCK(asys_irqs_using_lock);
#define ASYS_IRQ_NUM (16)
static int asys_irqs_using[ASYS_IRQ_NUM];

enum audio_irq_id asys_irq_acquire(void)
{
	int i;
	unsigned long flags;
	spin_lock_irqsave(&asys_irqs_using_lock, flags);
	for (i = 0; i < ASYS_IRQ_NUM; ++i) {
		if (!asys_irqs_using[i]) {
			asys_irqs_using[i] = 1;
			spin_unlock_irqrestore(&asys_irqs_using_lock, flags);
			pr_debug("%s() %d is acquired\n", __func__, i);
			return IRQ_ASYS_IRQ1 + i;
		}
	}
	spin_unlock_irqrestore(&asys_irqs_using_lock, flags);
	pr_debug("%s() nothing is acquired\n", __func__);
	return IRQ_NUM;
}

void asys_irq_release(enum audio_irq_id id)
{
	unsigned long flags;
	if (id >= IRQ_ASYS_IRQ1 && id < IRQ_ASYS_IRQ1 + ASYS_IRQ_NUM) {
		int i = id - IRQ_ASYS_IRQ1;
		spin_lock_irqsave(&asys_irqs_using_lock, flags);
		asys_irqs_using[i] = 0;
		spin_unlock_irqrestore(&asys_irqs_using_lock, flags);
		pr_debug("%s() %d is released\n", __func__, i);
	}
}


/******************** i2s ********************/
static DEFINE_SPINLOCK(mclk_lock);

int afe_i2s_power_on_mclk(int id, int on)
{
	static int status[6];
	unsigned long mclk_flags;
	u32 val, msk;

	if (id < 0 || id > 5) {
		pr_err("%s() error: i2s id %d\n", __func__, id);
		return -EINVAL;
	}

	val = (!on) << (23 + id);
	msk = 0x1 << (23 + id);

	spin_lock_irqsave(&mclk_lock, mclk_flags);
	if (on) {
		if (status[id] == 0)
			afe_msk_write(CLK_AUDDIV_3, val, msk);
		++status[id];
	} else {
		if (status[id] > 0 && --status[id] == 0)
			afe_msk_write(CLK_AUDDIV_3, val, msk);
	}
	spin_unlock_irqrestore(&mclk_lock, mclk_flags);
	return 0;
}

static void afe_i2s_mclk_configurate(int id, int mclk)
{
	u32 addr, pos;
	int div;
	u32 domain_pos;
	int domain;
	unsigned long mclk_flags;
	switch (id) {
	case 0:
		addr = CLK_AUDDIV_1;
		pos = 0;
		domain_pos = 15;
		break;
	case 1:
		addr = CLK_AUDDIV_1;
		pos = 8;
		domain_pos = 16;
		break;
	case 2:
		addr = CLK_AUDDIV_1;
		pos = 16;
		domain_pos = 17;
		break;
	case 3:
		addr = CLK_AUDDIV_1;
		pos = 24;
		domain_pos = 18;
		break;
	case 4:
		addr = CLK_AUDDIV_2;
		pos = 0;
		domain_pos = 19;
		break;
	case 5:
		addr = CLK_AUDDIV_2;
		pos = 8;
		domain_pos = 20;
		break;
	default:
		return;
	}
	if (mclk <= 0) {
		pr_err("%s() error: i2s id %d, bad mclk %d\n", __func__, id, mclk);
		return;
	}
	if ((98304000 % mclk) == 0) {
		div = 98304000 / mclk;
		domain = 0;
	} else if ((90316800 % mclk) == 0) {
		div = 90316800 / mclk;
		domain = 1;
	} else {
		div = 1;
		domain = 0;
		pr_err("%s() error: i2s id %d, bad mclk %d\n", __func__, id, mclk);
		return;
	}
	/*this modification for a2sys support 44/48 domain ext clk source 16M/22M/24M*/
	if (extdir_clkinfo.extdir_en && (1 == extdir_clkinfo.clk_mux || 2 == extdir_clkinfo.clk_mux)) {
		pr_err("%s() domain change to APLL2.... 48K/44K using same APLL\n", __func__);
		domain = 1;
		if(2 == extdir_clkinfo.clk_value || 3 == extdir_clkinfo.clk_value)
			div = div / 4;
		else
			div = 1;
	}
	if ((afe_read(CLK_AUDDIV_3) & AUD_MUX2_CLK_MASK) == AUD_MUX2_CLK_SEL_HADDS2) {
		pr_err("%s() hdmi rx clock sync :domain change to hadds2pll\n", __func__);
		domain = 1;
	}
	spin_lock_irqsave(&mclk_lock, mclk_flags);
	afe_msk_write(addr, (div - 1) << pos, 0xff << pos);
	afe_msk_write(CLK_AUDDIV_3, domain << domain_pos, 0x1 << domain_pos);
	spin_unlock_irqrestore(&mclk_lock, mclk_flags);
}

int afe_i2s_in_configurate(enum afe_i2s_in_id id, const struct afe_i2s_in_config *config)
{
	u32 addr;
	u32 val, msk;
	enum afe_sampling_rate mode;
	if (id >= AFE_I2S_IN_NUM)
		return -EINVAL;
	if (!config->slave)
		afe_i2s_mclk_configurate(id, config->mclk);
	/* hailang.deng said if slave mode,
	   fs should be set to one of 48k domain fs */
	mode = config->slave ? FS_8000HZ : config->mode;
	addr = ASYS_I2SIN1_CON + id * 4;
	val = (config->fpga_test_loop3 << 23)
	      | (config->fpga_test_loop << 21)
	      | (config->fpga_test_loop2 << 20)
	      | (config->use_asrc << 19)
	      | (config->dsd_mode << 18)
	      | (mode << 8)
	      | (config->slave << 2)
	      | (0x1 << 31)	/* enable phase-shift fix */
	      ;
	if (config->dsd_mode)
		val |= (0x0 << 1);	/* must be 32cycle */
	/* I2S,LJ,RJ are none of business */
	else {
		switch (config->fmt) {
		case FMT_32CYCLE_16BIT_I2S:
			val |= ((0x0 << 1)	/* 32cycle */
				| (0x1 << 3) /* I2S */);
			break;
		case FMT_32CYCLE_16BIT_LJ:
			val |= ((0x0 << 1)	/* 32cycle */
				| (0x0 << 3) | (0x0 << 14)	/* LJ */
				| (0x1 << 5) /* LR Invert */);
			break;
		case FMT_64CYCLE_16BIT_I2S:
		case FMT_64CYCLE_32BIT_I2S:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x1 << 3) /* I2S */);
			break;
		case FMT_64CYCLE_16BIT_LJ:
		case FMT_64CYCLE_32BIT_LJ:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x0 << 3) | (0x0 << 14)	/* LJ */
				| (0x1 << 5) /* LR Invert */);
			break;
		case FMT_64CYCLE_16BIT_RJ:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x0 << 3) | (0x1 << 14)	/* RJ */
				| (0x1 << 5)	/* LR Invert */
				| (0 << 13) /* 16bit */);
			break;
		case FMT_64CYCLE_24BIT_RJ:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x0 << 3) | (0x1 << 14)	/* RJ */
				| (0x1 << 5)	/* LR Invert */
				| (1 << 13) /* 24bit */);
			break;
		default:
			break;
		}
	}
	msk = (0x1 << 23)	/* fpga_test_loop3 */
	      | (0x1 << 21)	/* fpga_test_loop */
	      | (0x1 << 20)	/* fpga_test_loop2 */
	      | (0x1 << 19)	/* use_asrc */
	      | (0x1 << 18)	/* dsdMode */
	      | (0x1 << 13)	/* RJ 16bit/24bit */
	      | (0x1F << 8)	/* mode */
	      | (0x1 << 2)	/* slave */
	      | (0x1 << 1)	/* cycle */
	      | (0x1 << 3) | (0x1 << 14)/* fmt */
	      | (0x1 << 5)	/* LR Invert */
	      | (0x1 << 31);	/* phase-shift fix */
	afe_msk_write(addr, val, msk);
	return 0;
}

int afe_i2s_in_enable(enum afe_i2s_in_id id, int en)
{
	static const enum cg_clk_id clks[AFE_I2S_IN_NUM] = {
		MT_CG_AUDIO_I2SIN1,
		MT_CG_AUDIO_I2SIN2,
		MT_CG_AUDIO_I2SIN3,
		MT_CG_AUDIO_I2SIN4,
		MT_CG_AUDIO_I2SIN5,
		MT_CG_AUDIO_I2SIN6,
	};
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	static int status[AFE_I2S_IN_NUM];
	u32 addr;

	if (id >= AFE_I2S_IN_NUM)
		return -EINVAL;
	en = !!en;
	addr = ASYS_I2SIN1_CON + id * 4;
	spin_lock_irqsave(&lock, flags);
	if (en) {
		if (status[id] == 0) {
			enable_clock(clks[id], "AUDIO");
			afe_msk_write(addr, (0x1 << 30), (0x1 << 30));
			udelay(1);
			afe_msk_write(addr, (0x0 << 30), (0x1 << 30));
			udelay(1);
			afe_msk_write(addr, (0x1 << 0), (0x1 << 0));
		}
		++status[id];
	} else {
		if (status[id] > 0 && --status[id] == 0) {
			afe_msk_write(addr, (0x0 << 0), (0x1 << 0));
			disable_clock(clks[id], "AUDIO");
		}
	}
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

int afe_i2s_out_configurate(enum afe_i2s_out_id id, const struct afe_i2s_out_config *config)
{
	u32 addr;
	u32 val, msk;
	enum afe_sampling_rate mode;
	enum afe_i2s_out_dsd_use dsd_use;
	unsigned long mclk_flags;

	if (id >= AFE_I2S_OUT_NUM)
		return -EINVAL;
	/* hailang.deng said if slave mode,
	   fs should be set to one of 48k domain fs */
	mode = config->slave ? FS_8000HZ : config->mode;

	if (extdir_clkinfo.extdir_en && (1 == extdir_clkinfo.clk_mux || 2 == extdir_clkinfo.clk_mux)) {
		pr_err("%s()EXT_DIR mode=0x%x\n", __func__, mode);
	}
#if 0
	if (extdir_clkinfo.extdir_en) {
		mode = afe_ext_dir_remapping_fs(extdir_clkinfo.clk_value, extdir_clkinfo.fs);
		pr_err("%s()mode=0x%08x\n", __func__, mode);
	}
#endif
	/* zhifei.shen said only and must latch data while i2s out without asrc mode
       it will bypass asrc after setup */
	if (config->use_asrc) {
		afe_i2s_out_latch_data_control(id, 0);
	} else {
		afe_i2s_out_latch_data_control(id, 1);
	}
	addr = ASYS_I2SO1_CON + id * 4;
	val = (0x1 << 31)
	      | (config->fpga_test_loop << 21)
	      | (config->data_from_sine << 20)
	      | (config->use_asrc << 19)
	      | (config->dsd_mode << 18)
	      | (0x0 /*config->couple_mode */  << 17)
	      | (config->one_heart_mode << 16)
	      | (mode << 8)
	      | (config->slave << 2);
	if (config->dsd_mode) {
		dsd_use = config->dsd_use;
		val |= (0x0 << 1);	/* must be 32cycle */
		/* I2S,LJ,RJ are none of business */
	} else {
		dsd_use = I2S_OUT_DSD_USE_NORMAL;
		switch (config->fmt) {
		case FMT_32CYCLE_16BIT_I2S:
			val |= ((0x0 << 1)	/* 32cycle */
				| (0x1 << 3) /* I2S */);
			break;
		case FMT_32CYCLE_16BIT_LJ:
			val |= ((0x0 << 1)	/* 32cycle */
				| (0x0 << 3) | (0x0 << 14)	/* LJ */
				| (0x1 << 5) /* LR Invert */);
			break;
		case FMT_64CYCLE_16BIT_I2S:
		case FMT_64CYCLE_32BIT_I2S:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x1 << 3) /* I2S */);
			break;
		case FMT_64CYCLE_16BIT_LJ:
		case FMT_64CYCLE_32BIT_LJ:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x0 << 3) | (0x0 << 14)	/* LJ */
				| (0x1 << 5) /* LR Invert */);
			break;
		case FMT_64CYCLE_16BIT_RJ:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x0 << 3) | (0x1 << 14)	/* RJ */
				| (0x1 << 5)	/* LR Invert */
				| (0 << 13) /* 16bit */);
			break;
		case FMT_64CYCLE_24BIT_RJ:
			val |= ((0x1 << 1)	/* 64cycle */
				| (0x0 << 3) | (0x1 << 14)	/* RJ */
				| (0x1 << 5)	/* LR Invert */
				| (1 << 13) /* 24bit */);
			break;
		default:
			break;
		}
	}
	msk = (0x1 << 31) /* debug mode for channel shift */
	      | (0x1 << 21)	/* fpga_test_loop */
	      | (0x1 << 20)	/* data_from_sine */
	      | (0x1 << 19)	/* use_asrc */
	      | (0x1 << 18)	/* dsd_mode */
	      | (0x1 << 17)	/* couple_mode */
	      | (0x1 << 16)	/* one_heart_mode */
	      | (0x1F << 8)	/* mode */
	      | (0x1 << 5)	/* LR Invert */
	      | (0x1 << 2)	/* slave */
	      | (0x1 << 13)	/* RJ 16bit/24bit */
	      | (0x1 << 1)	/* cycle */
	      | (0x1 << 3) | (0x1 << 14);/* fmt */

	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	spin_lock_irqsave(&lock, flags);
	u32 old_config = (afe_read(addr) & msk) & (~0x1);
	u32 old_en = (afe_read(addr) & 0x1);
	static const enum cg_clk_id clks[AFE_I2S_OUT_NUM] = {
		MT_CG_AUDIO_I2SO1,
		MT_CG_AUDIO_I2SO2,
		MT_CG_AUDIO_I2SO3,
		MT_CG_AUDIO_I2SO4,
		MT_CG_AUDIO_I2SO5,
		MT_CG_AUDIO_I2SO6,
	};
	if ((old_config != val) && old_en) {
		afe_msk_write(addr, (0x0 << 0), (0x1 << 0));
		disable_clock(clks[id], "AUDIO");
		afe_power_on_sample_asrc_tx((enum afe_sample_asrc_tx_id)id, 0);
		/* power off mclk */
		spin_lock_irqsave(&mclk_lock, mclk_flags);
		afe_msk_write(CLK_AUDDIV_3, 0x1 << (23 + id), 0x1 << (23 + id));
		spin_unlock_irqrestore(&mclk_lock, mclk_flags);
	}
	if (!config->slave)
		afe_i2s_mclk_configurate(id, config->mclk);

	afe_msk_write(addr, val, msk);
	if (config->dsd_mode) {
		if (id == AFE_I2S_OUT_1) {
			afe_msk_write(ASYS_TOP_CON, dsd_use << 3, I2S1_DSD_USE_MASK);
			/* hailang.deng said
			 * if bypass fader, bck needs invert
			 * if use fader, bck doesn't need invert
			 */
			afe_msk_write(DSD1_FADER_CON0, (0x1 << 15) | (0x1 << 14) | (0x0 << 10)
				      , (0x1 << 15) | (0x1 << 14) | (0x1 << 10));
		} else if (id == AFE_I2S_OUT_2) {
			afe_msk_write(ASYS_TOP_CON, dsd_use << 4, I2S2_DSD_USE_MASK);
			/* hailang.deng said
			 * if bypass fader, bck needs invert
			 * if use fader, bck doesn't need invert
			 */
			afe_msk_write(DSD2_FADER_CON0, (0x1 << 15) | (0x1 << 14) | (0x0 << 10)
				      , (0x1 << 15) | (0x1 << 14) | (0x1 << 10));
		}
	} else {
		if (id == AFE_I2S_OUT_1)
			afe_msk_write(ASYS_TOP_CON, I2S1_DSD_USE_NORMAL, I2S1_DSD_USE_MASK);
		else if (id == AFE_I2S_OUT_2)
			afe_msk_write(ASYS_TOP_CON, I2S2_DSD_USE_NORMAL, I2S2_DSD_USE_MASK);
	}
	if ((old_config != val) && old_en) {
		/* power on mclk */
		spin_lock_irqsave(&mclk_lock, mclk_flags);
		afe_msk_write(CLK_AUDDIV_3, 0x0 << (23 + id), 0x1 << (23 + id));
		spin_unlock_irqrestore(&mclk_lock, mclk_flags);

		afe_power_on_sample_asrc_tx((enum afe_sample_asrc_tx_id)id, 1);
		enable_clock(clks[id], "AUDIO");
		afe_msk_write(addr, (0x1 << 30), (0x1 << 30));
		udelay(1);
		afe_msk_write(addr, (0x0 << 30), (0x1 << 30));
		udelay(1);
		afe_msk_write(addr, (0x1 << 0), (0x1 << 0));
	}
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

int afe_i2s_out_latch_data_control(enum afe_i2s_out_id id, int en)
{
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	spin_lock_irqsave(&lock, flags);
	if (en) {
		switch (id) {
		case AFE_I2S_OUT_6:
			afe_msk_write(PWR2_TOP_CON,
				      0x1 << LAT_DATA_EN_I2SO6_POS,
				      0x1 << LAT_DATA_EN_I2SO6_POS);
			break;
		case AFE_I2S_OUT_5:
			afe_msk_write(PWR2_TOP_CON,
				      0x1 << LAT_DATA_EN_I2SO5_POS,
				      0x1 << LAT_DATA_EN_I2SO5_POS);
			break;
		case AFE_I2S_OUT_4:
			afe_msk_write(PWR2_TOP_CON,
				      0x1 << LAT_DATA_EN_I2SO4_POS,
				      0x1 << LAT_DATA_EN_I2SO4_POS);
			break;
		case AFE_I2S_OUT_3:
			afe_msk_write(PWR2_TOP_CON,
				      0x1 << LAT_DATA_EN_I2SO3_POS,
				      0x1 << LAT_DATA_EN_I2SO3_POS);
			break;
		case AFE_I2S_OUT_2:
			afe_msk_write(ASYS_I2SO2_CON,
				      0x1 << LAT_DATA_EN_POS,
				      0x1 << LAT_DATA_EN_POS);
			break;
		case AFE_I2S_OUT_1:
		default:
			afe_msk_write(ASYS_I2SO1_CON,
				      0x1 << LAT_DATA_EN_POS,
				      0x1 << LAT_DATA_EN_POS);
			break;
		}
	} else {
		switch (id) {
		case AFE_I2S_OUT_6:
			afe_msk_write(PWR2_TOP_CON,
				      0x0 << LAT_DATA_EN_I2SO6_POS,
				      0x1 << LAT_DATA_EN_I2SO6_POS);
			break;
		case AFE_I2S_OUT_5:
			afe_msk_write(PWR2_TOP_CON,
				      0x0 << LAT_DATA_EN_I2SO5_POS,
				      0x1 << LAT_DATA_EN_I2SO5_POS);
			break;
		case AFE_I2S_OUT_4:
			afe_msk_write(PWR2_TOP_CON,
				      0x0 << LAT_DATA_EN_I2SO4_POS,
				      0x1 << LAT_DATA_EN_I2SO4_POS);
			break;
		case AFE_I2S_OUT_3:
			afe_msk_write(PWR2_TOP_CON,
				      0x0 << LAT_DATA_EN_I2SO3_POS,
				      0x1 << LAT_DATA_EN_I2SO3_POS);
			break;
		case AFE_I2S_OUT_2:
			afe_msk_write(ASYS_I2SO2_CON,
				      0x0 << LAT_DATA_EN_POS,
				      0x1 << LAT_DATA_EN_POS);
			break;
		case AFE_I2S_OUT_1:
		default:
			afe_msk_write(ASYS_I2SO1_CON,
				      0x0 << LAT_DATA_EN_POS,
				      0x1 << LAT_DATA_EN_POS);
			break;
		}
	}
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

int afe_i2s_out_enable(enum afe_i2s_out_id id, int en)
{
	static const enum cg_clk_id clks[AFE_I2S_OUT_NUM] = {
		MT_CG_AUDIO_I2SO1,
		MT_CG_AUDIO_I2SO2,
		MT_CG_AUDIO_I2SO3,
		MT_CG_AUDIO_I2SO4,
		MT_CG_AUDIO_I2SO5,
		MT_CG_AUDIO_I2SO6,
	};
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	static int status[AFE_I2S_OUT_NUM];
	u32 addr;
	if (id >= AFE_I2S_OUT_NUM)
		return -EINVAL;
	en = !!en;
	addr = ASYS_I2SO1_CON + id * 4;
	spin_lock_irqsave(&lock, flags);
	if (en) {
		/* asrc power is always needed */
		if (status[id] == 0) {
			afe_power_on_sample_asrc_tx((enum afe_sample_asrc_tx_id)id, 1);
			enable_clock(clks[id], "AUDIO");
			afe_msk_write(addr, (0x1 << 30), (0x1 << 30));
			udelay(1);
			afe_msk_write(addr, (0x0 << 30), (0x1 << 30));
			udelay(1);
			afe_msk_write(addr, (0x1 << 0), (0x1 << 0));
		}
		++status[id];
	} else {
		if (status[id] > 0 && --status[id] == 0) {
			afe_msk_write(addr, (0x0 << 0), (0x1 << 0));
			disable_clock(clks[id], "AUDIO");
			afe_power_on_sample_asrc_tx((enum afe_sample_asrc_tx_id)id, 0);
		}
	}
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

int afe_i2s_out_slave_pcm_configurate(enum afe_i2s_out_id id, enum afe_i2s_format fmt, int use_asrc)
{
	/* configurate i2s-in first, and then i2s-out */
	{
		u32 in_addr = ASYS_I2SIN1_CON + (enum afe_i2s_in_id)id*4;
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = afe_read_bits(in_addr, 19, 1),
			.dsd_mode = 0,
			.slave = 1,	/* must be slave */
			.fmt = fmt,
			.mclk = 0,
		};
		afe_i2s_in_configurate((enum afe_i2s_in_id)id, &config);
	}
	{
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = use_asrc,
			.dsd_mode = 0,
			.dsd_use = I2S_OUT_DSD_USE_NORMAL,
			.one_heart_mode = 0,
			.slave = 1,	/* slave */
			.fmt = fmt,
			.mclk = 0,
		};
		afe_i2s_out_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_out_slave_pcm_enable(enum afe_i2s_out_id id, int en)
{
	return afe_i2s_out_enable(id, en);
}

int afe_i2s_out_master_dsd_configurate(enum afe_i2s_out_id id, enum afe_sampling_rate fs, int mclk,
				       enum afe_i2s_out_dsd_use dsd_use)
{
	switch (id) {
	case AFE_I2S_OUT_1:
		afe_msk_write(ASMO_TIMING_CON1, (fs << 0), ASMO1_MODE_MASK);
		break;
	case AFE_I2S_OUT_2:
		afe_msk_write(ASMO_TIMING_CON1, (fs << 5), ASMO2_MODE_MASK);
		break;
	default:
		pr_err("%s() error: i2s-out id %d doesn't support DSD\n", __func__, id);
		return -EINVAL;
	}
	/* configurate i2s-in first, and then i2s-out */
	{
		u32 in_addr = ASYS_I2SIN1_CON + (enum afe_i2s_in_id)id*4;
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = afe_read_bits(in_addr, 19, 1),
			.dsd_mode = 0,	/* must be none-DSD */
			.slave = 0,
			.fmt = FMT_32CYCLE_16BIT_I2S,
			.mclk = mclk,
			.mode = fs
		};
		afe_i2s_in_configurate((enum afe_i2s_in_id)id, &config);
	}
	{
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = 0,
			.dsd_mode = 1,	/* DSD */
			.dsd_use = dsd_use,
			.one_heart_mode = 0,
			.slave = 0,	/* master */
			/* .fmt = ,  -> no need in DSD mode */
			.mclk = mclk,
			.mode = fs
		};
		afe_i2s_out_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_out_master_dsd_enable(enum afe_i2s_out_id id, int en)
{
	return afe_i2s_out_enable(id, en);
}

int afe_i2s_out_slave_dsd_configurate(enum afe_i2s_out_id id)
{
	/* configurate i2s-in first, and then i2s-out */
	{
		u32 in_addr = ASYS_I2SIN1_CON + (enum afe_i2s_in_id)id*4;
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = afe_read_bits(in_addr, 19, 1),
			.dsd_mode = 1,
			.slave = 1,
			/* .fmt = FMT_32CYCLE_16BIT_I2S, */
			/* .mclk = mclk, */
			/* .mode = fs */
		};
		afe_i2s_in_configurate((enum afe_i2s_in_id)id, &config);
	}
	{
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = 0,
			.dsd_mode = 1,	/* DSD */
			.dsd_use = I2S_OUT_DSD_USE_NORMAL,
			.one_heart_mode = 0,
			.slave = 1,
			/* .fmt = ,  -> no need in DSD mode */
			/* .mclk = mclk, */
			/* .mode = fs */
		};
		afe_i2s_out_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_out_slave_dsd_enable(enum afe_i2s_out_id id, int en)
{
	return afe_i2s_out_enable(id, en);
}

int afe_i2s_in_master_pcm_configurate(enum afe_i2s_in_id id, enum afe_i2s_format fmt, int mclk,
				      enum afe_sampling_rate fs, int use_asrc)
{
	/* configurate i2s-out first, and then i2s-in */
	{
		u32 out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)id*4;
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = afe_read_bits(out_addr, 19, 1),
			.dsd_mode = 0,
			.dsd_use = I2S_OUT_DSD_USE_NORMAL,
			.one_heart_mode = 0,
			.slave = 0,
			.fmt = fmt,
			.mclk = mclk,
			.mode = fs
		};
		afe_i2s_out_configurate((enum afe_i2s_out_id)id, &config);
	}
	{
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = use_asrc,
			.dsd_mode = 0,
			.slave = 0,
			.fmt = fmt,
			.mclk = mclk,
			.mode = fs
		};
		afe_i2s_in_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_in_master_pcm_enable(enum afe_i2s_in_id id, int en)
{
	afe_i2s_in_enable(id, en);
	afe_i2s_out_enable((enum afe_i2s_out_id)id, en);
	return 0;
}

int afe_i2s_in_master_dsd_configurate(enum afe_i2s_in_id id, enum afe_sampling_rate fs, int mclk)
{
	switch (id) {
	case AFE_I2S_IN_1:
		afe_msk_write(ASMI_TIMING_CON1, (fs << 0), ASMI1_MODE_MASK);
		break;
	case AFE_I2S_IN_2:
		afe_msk_write(ASMI_TIMING_CON1, (fs << 5), ASMI2_MODE_MASK);
		break;
	default:
		pr_err("%s() error: i2s-in id %d doesn't support DSD\n", __func__, id);
		return -EINVAL;
	}
	/* configurate i2s-out first, and then i2s-in */
	{
		u32 out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)id*4;
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = afe_read_bits(out_addr, 19, 1),
			.dsd_mode = 0,	/* must be none-DSD */
			.dsd_use = I2S_OUT_DSD_USE_NORMAL,
			.one_heart_mode = 0,
			.slave = 0,
			.fmt = FMT_32CYCLE_16BIT_I2S,
			.mclk = mclk,
			.mode = fs
		};
		afe_i2s_out_configurate((enum afe_i2s_out_id)id, &config);
	}
	{
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = 0,
			.dsd_mode = 1,	/* DSD */
			.slave = 0,	/* master */
			/* .fmt = ,  -> no need in DSD mode */
			.mclk = mclk,
			.mode = fs
		};
		afe_i2s_in_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_in_master_dsd_enable(enum afe_i2s_in_id id, int en)
{
	afe_i2s_in_enable(id, en);
	afe_i2s_out_enable((enum afe_i2s_out_id)id, en);
	return 0;
}

int afe_i2s_in_slave_dsd_configurate(enum afe_i2s_in_id id)
{
	/* configurate i2s-out first, and then i2s-in */
	{
		u32 out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)id*4;
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = afe_read_bits(out_addr, 19, 1),
			.dsd_mode = 0,	/* none-DSD */
			.dsd_use = I2S_OUT_DSD_USE_NORMAL,
			.one_heart_mode = 0,
			.slave = 1,
			/* .fmt = ,  -> no need in DSD mode */
			/* .mclk = mclk, */
			/* .mode = fs */
		};
		afe_i2s_out_configurate((enum afe_i2s_out_id)id, &config);
	}
	{
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = 0,
			.dsd_mode = 1,	/* DSD */
			.slave = 1,
			/* .fmt = FMT_32CYCLE_16BIT_I2S, */
			/* .mclk = mclk, */
			/* .mode = fs */
		};
		afe_i2s_in_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_in_slave_dsd_enable(enum afe_i2s_in_id id, int en)
{
	return afe_i2s_in_enable(id, en);
}

int afe_i2s_in_slave_pcm_configurate(enum afe_i2s_in_id id, enum afe_i2s_format fmt, int use_asrc)
{
	/* configurate i2s-out first, and then i2s-in */
	{
		u32 out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)id*4;
		struct afe_i2s_out_config config = {
			.fpga_test_loop = 0,
			.data_from_sine = 0,
			.use_asrc = afe_read_bits(out_addr, 19 ,1),
			.dsd_mode = 0,
			.dsd_use = I2S_OUT_DSD_USE_NORMAL,
			.one_heart_mode = 0,
			.slave = 1,
			.fmt = fmt,
			.mclk = 0,
			/* .mode = fs */
		};
		afe_i2s_out_configurate((enum afe_i2s_out_id)id, &config);
	}
	{
		struct afe_i2s_in_config config = {
			.fpga_test_loop3 = 0,
			.fpga_test_loop = 0,
			.fpga_test_loop2 = 0,
			.use_asrc = use_asrc,
			.dsd_mode = 0,
			.slave = 1,
			.fmt = fmt,
			.mclk = 0,
			/* .mode = fs */
		};
		afe_i2s_in_configurate(id, &config);
	}
	return 0;
}

int afe_i2s_in_slave_pcm_enable(enum afe_i2s_in_id id, int en)
{
	/* Slave mode, set out power on */
	static const enum cg_clk_id clks[AFE_I2S_OUT_NUM] = {
		MT_CG_AUDIO_I2SO1,
		MT_CG_AUDIO_I2SO2,
		MT_CG_AUDIO_I2SO3,
		MT_CG_AUDIO_I2SO4,
		MT_CG_AUDIO_I2SO5,
		MT_CG_AUDIO_I2SO6,
	};
	if (en)
		enable_clock(clks[id], "AUDIO");
	else
		disable_clock(clks[id], "AUDIO");

	afe_i2s_in_enable(id, en);
	return 0;
}

/**************i2s multi channel X********************/
static int i2sinmx_slave_clock_sel(int num, int on)
{
	int slave_sel;
	if (on) {
		switch (num) {
		case 5:
			slave_sel = 0xf;
			break;
		case 4:
			slave_sel = 0x7;
			break;
		case 3:
			slave_sel = 0x3;
			break;
		case 2:
			slave_sel = 0x1;
			break;
		case 1:
		default:
			slave_sel = 0;
			break;
		}
	} else
		slave_sel = 0;
	afe_msk_write(AUDIO_TOP_CON3, slave_sel << I2SINMX_SLAVE_CLKSEL_POS, I2SINMX_SLAVE_CLKSEL_MSK);
	return 0;
}

static int inmx_master_enable(int i2s_num, int en)
{
	/* Master mode, If data from ADC, should enable out */
	int tmp_id;
	en = !!en;
	for (tmp_id = i2s_num - 1; tmp_id >= 0 ; --tmp_id) {
		afe_i2s_power_on_mclk((enum afe_i2s_in_id)tmp_id, en);
		afe_i2s_out_enable((enum afe_i2s_out_id)tmp_id, en);
		afe_i2s_in_enable((enum afe_i2s_in_id)tmp_id, en);
	}
	return 0;
}

static int inmx_slave_enable(int i2s_num, int en)
{
	/* Slave mode, set out1 power on */
	int tmp_id;
	en = !!en;

	i2sinmx_slave_clock_sel(i2s_num, en);
	if (en)
		enable_clock(MT_CG_AUDIO_I2SO1, "AUDIO");
	else
		disable_clock(MT_CG_AUDIO_I2SO1, "AUDIO");
	for (tmp_id = i2s_num - 1; tmp_id >= 0 ; --tmp_id)
		afe_i2s_in_enable((enum afe_i2s_in_id)tmp_id, en);
	return 0;
}

int afe_i2s_inmx_pcm_configurate(int i2s_num,	enum afe_i2s_format fmt,
				 int mclk, enum afe_sampling_rate fs, int slave)
{
	enum afe_i2s_in_id tmp_id;
	struct afe_i2s_out_config i2s_out_config = {
		.fpga_test_loop = 0,
		.data_from_sine = 0,
		.use_asrc = 0,
		.dsd_mode = 0,
		.dsd_use = 0,
		.one_heart_mode = 0,
		.slave = slave,
		.fmt = fmt,
		.mclk = mclk,
		.mode = fs
	};
	struct afe_i2s_in_config i2s_in_config = {
		.fpga_test_loop3 = 0,
		.fpga_test_loop = 0,
		.fpga_test_loop2 = 0,
		.use_asrc = 0,
		.dsd_mode = 0,
		.slave = slave,
		.fmt = fmt,
		.mclk = mclk,
		.mode = fs
	};

	for (tmp_id = AFE_I2S_IN_1; tmp_id < AFE_I2S_IN_1 + i2s_num; ++tmp_id) {
		afe_i2s_out_configurate((enum afe_i2s_out_id)tmp_id, &i2s_out_config);
		afe_i2s_in_configurate(tmp_id, &i2s_in_config);
	}
	return 0;
}

int afe_i2s_inmx_pcm_enable(int i2s_num, int en, int slave)
{
	enum afe_i2s_in_id tmp_id;
	for (tmp_id = AFE_I2S_IN_1; tmp_id < AFE_I2S_IN_1 + i2s_num; ++tmp_id) {
		/* set i2s and UL sync to i2s1 and UL1 in multi channel mode */
		u32 addr = ASYS_I2SIN1_CON + tmp_id * 4;
		if (tmp_id > AFE_I2S_IN_1)
			afe_msk_write(addr, (en << 24) | (en << 28), (0x1 << 24) | 0x1 << 28);
	}
	if (slave)
		inmx_slave_enable(i2s_num, en);
	else
		inmx_master_enable(i2s_num, en);
	return 0;
}
/******************** multilinein ********************/

void afe_multilinein_configurate(const struct afe_multilinein_config *config)
{
	u32 val1, msk1;
	u32 val0, msk0;
	val1 = MULTI_SYNC_ENABLE
	       /*| MULTI_INV_BCK */
	       /*| (0x1 << 21) */   /* dsd 8 bit mode ? ? ? */
	       | (config->dsd_mode << 20)
	       | (0x0 << 19)    /* always cmpt_mode */
	       /* if 2ch, use none-hbr_mode */
	       /* if 8ch, use hbr_mode */
	       | ((config->ch_num != AFE_MULTILINEIN_2CH ? 0x1 : 0x0) << 18)
	       | (config->ch_num << 0);
	val0 = (config->intr_period << 4);
	switch (config->fmt) {
	case FMT_32CYCLE_16BIT_I2S:
		val1 |= (AINACK_CFG_LRCK_SEL_16 | AINACK_CFG_BITNUM_16 | AINACK_CFG_CLK_I2S);
		val0 |= DATA_16BIT;
		break;
	case FMT_32CYCLE_16BIT_LJ:
		val1 |= (AINACK_CFG_LRCK_SEL_16
			 | AINACK_CFG_BITNUM_16 | AINACK_CFG_CLK_LJ | AINACK_CFG_INV_LRCK);
		val0 |= DATA_16BIT;
		break;
	case FMT_64CYCLE_16BIT_I2S:
		val1 |= (AINACK_CFG_LRCK_SEL_32 | AINACK_CFG_BITNUM_16 | AINACK_CFG_CLK_I2S);
		val0 |= DATA_16BIT;
		break;
	case FMT_64CYCLE_32BIT_I2S:
		val1 |= (AINACK_CFG_LRCK_SEL_32 | AINACK_CFG_BITNUM_24 | AINACK_CFG_CLK_I2S);
		val0 |= DATA_24BIT;
		break;
	case FMT_64CYCLE_16BIT_LJ:
		val1 |= (AINACK_CFG_LRCK_SEL_32
			 | AINACK_CFG_BITNUM_16 | AINACK_CFG_CLK_LJ | AINACK_CFG_INV_LRCK);
		val0 |= DATA_16BIT;
		break;
	case FMT_64CYCLE_32BIT_LJ:
		val1 |= (AINACK_CFG_LRCK_SEL_32
			 | AINACK_CFG_BITNUM_24 | AINACK_CFG_CLK_LJ | AINACK_CFG_INV_LRCK);
		val0 |= DATA_24BIT;
		break;
	case FMT_64CYCLE_16BIT_RJ:
		val1 |= (AINACK_CFG_LRCK_SEL_32
			 | AINACK_CFG_BITNUM_16 | AINACK_CFG_CLK_RJ | AINACK_CFG_INV_LRCK);
		val0 |= DATA_16BIT;
		break;
	case FMT_64CYCLE_24BIT_RJ:
		val1 |= (AINACK_CFG_LRCK_SEL_32
			 | AINACK_CFG_BITNUM_24 | AINACK_CFG_CLK_RJ | AINACK_CFG_INV_LRCK);
		val0 |= DATA_24BIT;
		break;
	default:
		break;
	}
	if (is_hd_audio(config->fmt)) {
		/* 24bit case endian */
		if (config->endian == AFE_MULTILINEIN_LITTILE_ENDIAN) {
			val1 |= (0x1 << 22);
			val0 |= DATA_16BIT_NON_SWAP;
		} else {
			val1 |= (0x0 << 22);
			val0 |= DATA_16BIT_NON_SWAP;
		}
	} else {
		/* 16bit case endian */
		if (config->endian == AFE_MULTILINEIN_LITTILE_ENDIAN) {
			val1 |= (0x0 << 22);
			val0 |= DATA_16BIT_SWAP;
		} else {
			val1 |= (0x0 << 22);
			val0 |= DATA_16BIT_NON_SWAP;
		}
	}
	if (config->dsd_mode) {
		if (config->dsdWidth == DSD_WIDTH_32BIT) { /*24bit*/
			val1 |= (0x0 << 21); /* 24bit*/
		} else {
			val1 |= (0x1 << 21); /*8bit*/
		}
	}
	if (config->mss == AFE_MULTILINE_FROM_RX) {
		val0 |= CLK_SEL_HDMI_RX;
		val0 |= SDATA_SEL_HDMI_RX;
	} else {
		val0 |= CLK_SEL_8CH_I2S;
		val0 |= SDATA_SEL_8CH_I2S;
	}
	msk1 = AINACK_MULTI_SYNC_MASK
	       | MULTI_DSD_MODE_MASK /*dsd 8bit or 24bit*/
	       /*| (0x1 << 21) */   /* dsd 8 bit mode ? ? ? */
	       | MULTI_INV_BCK
	       | AINACK_CFG_IN_MODE
	       | MULTI_24BIT_SWAP_MASK
	       | MULTI_NONE_COMPACT_MASK
	       | AINACK_HBRMOD_MASK
	       | AINACK_CFG_LRCK_MASK
	       | AINACK_CFG_INV_LRCK
	       | AINACK_CFG_CLK_MASK
	       | AINACK_CFG_BITNUM_MASK
	       | AINACK_CFG_CH_NUM_MASK;
	msk0 = INTR_PERIOD_MASK
	       | DATA_16BIT_SWAP_MASK
	       | DATA_BIT_MASK
	       | CLK_SEL_MASK
	       | SDATA_SEL_MASK;
	afe_msk_write(AFE_MPHONE_MULTI_CON1, val1, msk1);
	afe_msk_write(AFE_MPHONE_MULTI_CON0, val0, msk0);
	afe_msk_write(AFE_MPHONE_MULTI_CON0,
		      (0x0 << 14) | (0x1 << 17) | (0x2 << 20) | (0x3 << 23) | (0x4 << 26) | (0x5 << 29),
		      (0x7 << 14) | (0x7 << 17) | (0x7 << 20) | (0x7 << 23) | (0x7 << 26) | (0x7 << 29));
}

void afe_multilinein_enable(int en)
{
	en = !!en;
	if (en) {
		enable_clock(MT_CG_AUDIO_HDMIRX, "AUDIO");
		afe_msk_write(AFE_MPHONE_MULTI_CON0, 1 << 0, HW_EN_MASK);
	} else {
		afe_msk_write(AFE_MPHONE_MULTI_CON0, 0 << 0, HW_EN_MASK);
		disable_clock(MT_CG_AUDIO_HDMIRX, "AUDIO");
	}
}

int afe_asmi_timing_set(enum afe_i2s_in_id id, enum afe_sampling_rate rate)
{
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	u32 addr = ASMI_TIMING_CON1;
	u32 val = (rate << (id * 5));
	u32 msk = (0x1F << (id * 5));
	spin_lock_irqsave(&lock,flags);
	afe_msk_write(addr, val, msk);
	spin_unlock_irqrestore(&lock,flags);
	return 0;
}

int afe_asmo_timing_set(enum afe_i2s_out_id id, enum afe_sampling_rate rate)
{
	static DEFINE_SPINLOCK(write_lock);
	unsigned long flags;
	u32 addr = ASMO_TIMING_CON1;
	u32 val = (rate << (id * 5));
	u32 msk = (0x1F << (id * 5));
	spin_lock_irqsave(&write_lock,flags);
	afe_msk_write(addr, val, msk);
	spin_unlock_irqrestore(&write_lock,flags);
	return 0;
}

int keep_clock_control(int clock_value)
{
	int i, j;
	static int previous_clock[AFE_I2S_OUT_NUM] = {0};
	int clock[AFE_I2S_OUT_NUM] = {0};
	u32 out_addr;
	static DEFINE_SPINLOCK(lock);
	unsigned long flags;

	enum cg_clk_id clks1[] = {
		MT_CG_AUDIO_AFE,
		MT_CG_AUDIO_A1SYS,
		MT_CG_AUDIO_A2SYS
	};

	if (clock_value < 0 || clock_value > I2S_ALL_CLOCK_ON) {
		pr_warn("%s() warning: invalid value\n",
			__func__);
		return -EINVAL;
	}

	if (!(afe_read(AFE_DAC_CON0) & AFE_ON_MASK)) {
		pr_err("%s() cannot i2s clock control due to afe off\n",
			__func__);
		return -EPERM;
	}

#ifdef SND_SOC_MTK_I2SOUT_KEEPCLK
	pr_err("%s() cannot i2s clock control due to I2SOUT_KEEPCLK enable\n",
			 __func__);
	return -EINVAL;
#endif

	spin_lock_irqsave(&lock, flags);

	for (i = 0; i < AFE_I2S_OUT_NUM; i++) {
		out_addr = ASYS_I2SO1_CON + (enum afe_i2s_out_id)i * 4;
		clock[i] = (clock_value & (1 << i)) >> i;
		if (clock[i] == 1 && previous_clock[i] == 0) {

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
				.mclk = 48000 * MCLK_512FS,
#else
				.mclk = 48000 * MCLK_256FS,
#endif
				.mode = FS_48000HZ,
			};

			if (!(afe_read(out_addr) & (1 << 2))) { /*master mode*/
				enable_pll(AUD1PLL, "AUDIO");
				enable_pll(AUD2PLL, "AUDIO");
				for (j = 0; j < ARRAY_SIZE(clks1); ++j)
					enable_clock(clks1[j], "AUDIO");
				afe_i2s_out_configurate(AFE_I2S_OUT_1 + i,
								&i2s_config);
				afe_i2s_power_on_mclk(AFE_I2S_OUT_1 + i,
								CLOCK_ON);
				afe_i2s_out_enable(AFE_I2S_OUT_1 + i,
								CLOCK_ON);
			}
		}

		if (clock[i] == 0 && previous_clock[i] == 1) {
			if (!(afe_read(out_addr) & (1 << 2))) { /*master mode*/
				afe_i2s_out_enable(AFE_I2S_OUT_1 + i,
							CLOCK_OFF);
				afe_i2s_power_on_mclk(AFE_I2S_OUT_1 + i,
							CLOCK_OFF);
				for (j = 0; j < ARRAY_SIZE(clks1); ++j)
					disable_clock(clks1[j], "AUDIO");
				disable_pll(AUD1PLL, "AUDIO");
				disable_pll(AUD2PLL, "AUDIO");
			}
		}

		previous_clock[i] = clock[i];
	}

	spin_unlock_irqrestore(&lock, flags);

	return 0;
}

/******************** sample-based asrc ********************/

int afe_power_on_sample_asrc_rx(enum afe_sample_asrc_rx_id id, int on)
{
	static const enum cg_clk_id clks[SAMPLE_ASRC_IN_NUM] = {
		MT_CG_AUDIO_ASRCI1,
		MT_CG_AUDIO_ASRCI2,
		MT_CG_AUDIO_ASRCI3,
		MT_CG_AUDIO_ASRCI4,
		MT_CG_AUDIO_ASRCI5,
		MT_CG_AUDIO_ASRCI6,
		MT_CG_AUDIO_ASRC11,
	};
	if (id >= SAMPLE_ASRC_IN_NUM)
		return -EINVAL;
	if (on)
		enable_clock(clks[id], "AUDIO");
	else
		disable_clock(clks[id], "AUDIO");
	return 0;
}

int afe_power_on_sample_asrc_tx(enum afe_sample_asrc_tx_id id, int on)
{
	static const enum cg_clk_id clks[SAMPLE_ASRC_OUT_NUM] = {
		MT_CG_AUDIO_ASRCO1,
		MT_CG_AUDIO_ASRCO2,
		MT_CG_AUDIO_ASRCO3,
		MT_CG_AUDIO_ASRCO4,
		MT_CG_AUDIO_ASRCO5,
		MT_CG_AUDIO_ASRCO6,
		MT_CG_AUDIO_ASRC12,
	};
	if (id >= SAMPLE_ASRC_OUT_NUM)
		return -EINVAL;
	if (on)
		enable_clock(clks[id], "AUDIO");
	else
		disable_clock(clks[id], "AUDIO");
	return 0;
}

static inline u32 AutoRstThLo(enum afe_sampling_rate fs, int clk45m)
{
	switch (fs) {
	case FS_8000HZ:
		return clk45m ? 0x053000 : 0x05a000;
	case FS_12000HZ:
		return clk45m ? 0x038000 : 0x03c000;
	case FS_16000HZ:
		return clk45m ? 0x02a000 : 0x02d000;
	case FS_24000HZ:
		return clk45m ? 0x01c000 : 0x01e000;
	case FS_32000HZ:
		return clk45m ? 0x015000 : 0x016000;
	case FS_48000HZ:
		return clk45m ? 0x00dc00 : 0x00f000;
	case FS_96000HZ:
		return clk45m ? 0x006e00 : 0x007800;
	case FS_192000HZ:
		return clk45m ? 0x003700 : 0x003c00;
	case FS_384000HZ:
		return clk45m ? 0x001c00 : 0x001e00;
	case FS_7350HZ:
		return clk45m ? 0x05A000 : 0x066000;
	case FS_11025HZ:
		return clk45m ? 0x03c000 : 0x042000;
	case FS_14700HZ:
		return clk45m ? 0x02D000 : 0x033000;
	case FS_22050HZ:
		return clk45m ? 0x01e000 : 0x021000;
	case FS_29400HZ:
		return clk45m ? 0x016800 : 0x019800;
	case FS_44100HZ:
		return clk45m ? 0x00f000 : 0x011000;
	case FS_88200HZ:
		return clk45m ? 0x007800 : 0x008300;
	case FS_176400HZ:
		return clk45m ? 0x003c00 : 0x004100;
	case FS_352800HZ:
		return clk45m ? 0x001e00 : 0x002100;
	default:
		return 0x0;
	}
}

static inline u32 AutoRstThHi(enum afe_sampling_rate fs, int clk45m)
{
	switch (fs) {
	case FS_8000HZ:
		return clk45m ? 0x05d000 : 0x066000;
	case FS_12000HZ:
		return clk45m ? 0x03e000 : 0x044000;
	case FS_16000HZ:
		return clk45m ? 0x02e000 : 0x033000;
	case FS_24000HZ:
		return clk45m ? 0x01f000 : 0x022000;
	case FS_32000HZ:
		return clk45m ? 0x017000 : 0x01a000;
	case FS_48000HZ:
		return clk45m ? 0x00fa00 : 0x011000;
	case FS_96000HZ:
		return clk45m ? 0x007c00 : 0x008800;
	case FS_192000HZ:
		return clk45m ? 0x003e00 : 0x004400;
	case FS_384000HZ:
		return clk45m ? 0x001f00 : 0x002200;
	case FS_7350HZ:
		return clk45m ? 0x066000 : 0x06F000;
	case FS_11025HZ:
		return clk45m ? 0x044000 : 0x04a000;
	case FS_14700HZ:
		return clk45m ? 0x033000 : 0x037800;
	case FS_22050HZ:
		return clk45m ? 0x022000 : 0x025000;
	case FS_29400HZ:
		return clk45m ? 0x019800 : 0x01BC00;
	case FS_44100HZ:
		return clk45m ? 0x011000 : 0x012800;
	case FS_88200HZ:
		return clk45m ? 0x008800 : 0x009400;
	case FS_176400HZ:
		return clk45m ? 0x004400 : 0x004a00;
	case FS_352800HZ:
		return clk45m ? 0x002200 : 0x002500;
	default:
		return 0x0;
	}
}

static inline u32 FrequencyPalette(enum afe_sampling_rate fs)
{
	switch (fs) {
	case FS_8000HZ:
		return 0x050000;
	case FS_12000HZ:
		return 0x078000;
	case FS_16000HZ:
		return 0x0A0000;
	case FS_24000HZ:
		return 0x0F0000;
	case FS_32000HZ:
		return 0x140000;
	case FS_48000HZ:
		return 0x1E0000;
	case FS_96000HZ:
		return 0x3C0000;
	case FS_192000HZ:
		return 0x780000;
	case FS_384000HZ:
		return 0xF00000;
	case FS_7350HZ:
		return 0x049800;
	case FS_11025HZ:
		return 0x06E400;
	case FS_14700HZ:
		return 0x093000;
	case FS_22050HZ:
		return 0x0DC800;
	case FS_29400HZ:
		return 0x126000;
	case FS_44100HZ:
		return 0x1B9000;
	case FS_88200HZ:
		return 0x372000;
	case FS_176400HZ:
		return 0x6E4000;
	case FS_352800HZ:
		return 0xDC8000;
	default:
		return 0x0;
	}
}

static u32 PeriodPalette(enum afe_sampling_rate fs, int clk45m)
{
	switch (fs) {
	case FS_8000HZ:
		return clk45m ? 0x058332 : 0x060000;
	case FS_12000HZ:
		return clk45m ? 0x03accc : 0x040000;
	case FS_16000HZ:
		return clk45m ? 0x02c199 : 0x030000;
	case FS_24000HZ:
		return clk45m ? 0x01d666 : 0x020000;
	case FS_32000HZ:
		return clk45m ? 0x0160cc : 0x018000;
	case FS_48000HZ:
		return clk45m ? 0x00eb33 : 0x010000;
	case FS_96000HZ:
		return clk45m ? 0x007599 : 0x008000;
	case FS_192000HZ:
		return clk45m ? 0x003acd : 0x004000;
	case FS_384000HZ:
		return clk45m ? 0x001d66 : 0x002000;
	case FS_7350HZ:
		return clk45m ? 0x060000 : 0x0687D8;
	case FS_11025HZ:
		return clk45m ? 0x040000 : 0x045A90;
	case FS_14700HZ:
		return clk45m ? 0x030000 : 0x0343EC;
	case FS_22050HZ:
		return clk45m ? 0x020000 : 0x022D48;
	case FS_29400HZ:
		return clk45m ? 0x018000 : 0x01A1F6;
	case FS_44100HZ:
		return clk45m ? 0x010000 : 0x0116A4;
	case FS_88200HZ:
		return clk45m ? 0x008000 : 0x008B52;
	case FS_176400HZ:
		return clk45m ? 0x004000 : 0x0045A9;
	case FS_352800HZ:
		return clk45m ? 0x002000 : 0x0022D4;	/* ??? */
	default:
		return 0x0;
	}
}

#define TBL_SZ_MEMASRC_IIR_COEF (48)

const UINT32 IIR_COEF_384_TO_352_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x10bea3af,
	0x2007e9be,
	0x10bea3af,
	0xe2821372,
	0xf0848d58,
	0x00000003,
	0x08f9d435,
	0x113d1a1f,
	0x08f9d435,
	0xe31a73c5,
	0xf1030af1,
	0x00000003,
	0x09dd37b9,
	0x13106967,
	0x09dd37b9,
	0xe41398e1,
	0xf1c98ae5,
	0x00000003,
	0x0b55c74b,
	0x16182d46,
	0x0b55c74b,
	0xe5bce8cb,
	0xf316f594,
	0x00000003,
	0x0e02cb05,
	0x1b950f07,
	0x0e02cb05,
	0xf44d829a,
	0xfaa9876b,
	0x00000004,
	0x13e0e18e,
	0x277f6d77,
	0x13e0e18e,
	0xf695efae,
	0xfc700da4,
	0x00000004,
	0x0db3df0d,
	0x1b6240b3,
	0x0db3df0d,
	0xf201ce8e,
	0xfca24567,
	0x00000003,
	0x06b31e0f,
	0x0cca96d1,
	0x06b31e0f,
	0xc43a9021,
	0xe051c370,
	0x00000002
};

const UINT32 IIR_COEF_256_TO_192_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0fb4f789,
	0x16831d49,
	0x0fb4f789,
	0xec63cb23,
	0xf1025dc6,
	0x00000003,
	0x10256e8c,
	0x17cb5b70,
	0x10256e8c,
	0xdb0da404,
	0xe3e56cb9,
	0x00000002,
	0x10a3a951,
	0x19a4f492,
	0x10a3a951,
	0xdec04eef,
	0xe6b4d187,
	0x00000002,
	0x115a7cce,
	0x1c774a7e,
	0x115a7cce,
	0xe496031f,
	0xeb007ddb,
	0x00000002,
	0x12a5e622,
	0x20f60a94,
	0x12a5e622,
	0xf69583cf,
	0xf89f8101,
	0x00000003,
	0x162876cf,
	0x2a14a205,
	0x162876cf,
	0xfbe56b7a,
	0xfc78ac3f,
	0x00000003,
	0x1a68cc91,
	0x347d6697,
	0x1a68cc91,
	0x001e0b80,
	0xff8651b5,
	0x00000003,
	0x01eabb21,
	0x02b63145,
	0x01eabb21,
	0xd767ed3c,
	0xe0a0ac2a,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_256_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0db45c84,
	0x1113e68a,
	0x0db45c84,
	0xdf58fbd3,
	0xe0e51ba2,
	0x00000002,
	0x0e0c4d8f,
	0x11eaf5ef,
	0x0e0c4d8f,
	0xe11e9264,
	0xe2da4b80,
	0x00000002,
	0x0cf2558c,
	0x1154c11a,
	0x0cf2558c,
	0xe41c6288,
	0xe570c517,
	0x00000002,
	0x0b5132d7,
	0x10545ecd,
	0x0b5132d7,
	0xe8e2e944,
	0xe92f8dc6,
	0x00000002,
	0x1234ffbb,
	0x1cfba5c7,
	0x1234ffbb,
	0xf00653e0,
	0xee9406e3,
	0x00000002,
	0x0cfd073a,
	0x170277ad,
	0x0cfd073a,
	0xf96e16e7,
	0xf59562f9,
	0x00000002,
	0x08506c2b,
	0x1011cd72,
	0x08506c2b,
	0x164a9eae,
	0xe4203311,
	0xffffffff,
	0x00000000,
	0x3d58af1e,
	0x3d58af1e,
	0x001bee13,
	0x00000000,
	0x00000007
};

const UINT32 IIR_COEF_384_TO_256_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0eca2fa9,
	0x0f2b0cd3,
	0x0eca2fa9,
	0xf50313ef,
	0xf15857a7,
	0x00000003,
	0x0ee239a9,
	0x1045115c,
	0x0ee239a9,
	0xec9f2976,
	0xe5090807,
	0x00000002,
	0x0ec57a45,
	0x11d000f7,
	0x0ec57a45,
	0xf0bb67bb,
	0xe84c86de,
	0x00000002,
	0x0e85ba7e,
	0x13ee7e9a,
	0x0e85ba7e,
	0xf6c74ebb,
	0xecdba82c,
	0x00000002,
	0x1cba1ac9,
	0x2da90ada,
	0x1cba1ac9,
	0xfecba589,
	0xf2c756e1,
	0x00000002,
	0x0f79dec4,
	0x1c27f5e0,
	0x0f79dec4,
	0x03c44399,
	0xfc96c6aa,
	0x00000003,
	0x1104a702,
	0x21a72c89,
	0x1104a702,
	0x1b6a6fb8,
	0xfb5ee0f2,
	0x00000001,
	0x0622fc30,
	0x061a0c67,
	0x0622fc30,
	0xe88911f2,
	0xe0da327a,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_192_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x1c012b9a,
	0x09302bd9,
	0x1c012b9a,
	0x0056c6d0,
	0xe2b7f35c,
	0x00000002,
	0x1b60cee5,
	0x0b59639b,
	0x1b60cee5,
	0x045dc965,
	0xca2264a0,
	0x00000001,
	0x19ec96ad,
	0x0eb20aa9,
	0x19ec96ad,
	0x0a6789cd,
	0xd08944ba,
	0x00000001,
	0x17c243aa,
	0x1347e7fc,
	0x17c243aa,
	0x131e03a8,
	0xd9241dd4,
	0x00000001,
	0x1563b168,
	0x1904032f,
	0x1563b168,
	0x0f0d206b,
	0xf1d7f8e1,
	0x00000002,
	0x14cd0206,
	0x2169e2af,
	0x14cd0206,
	0x14a5d991,
	0xf7279caf,
	0x00000002,
	0x0aac4c7f,
	0x14cb084b,
	0x0aac4c7f,
	0x30bc41c6,
	0xf5565720,
	0x00000001,
	0x0cea20d5,
	0x03bc5f00,
	0x0cea20d5,
	0xfeec800a,
	0xc1b99664,
	0x00000001
};

const UINT32 IIR_COEF_384_TO_192_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x1bd356f3,
	0x012e014f,
	0x1bd356f3,
	0x081be0a6,
	0xe28e2407,
	0x00000002,
	0x0d7d8ee8,
	0x01b9274d,
	0x0d7d8ee8,
	0x09857a7b,
	0xe4cae309,
	0x00000002,
	0x0c999cbe,
	0x038e89c5,
	0x0c999cbe,
	0x0beae5bc,
	0xe7ded2a4,
	0x00000002,
	0x0b4b6e2c,
	0x061cd206,
	0x0b4b6e2c,
	0x0f6a2551,
	0xec069422,
	0x00000002,
	0x13ad5974,
	0x129397e7,
	0x13ad5974,
	0x13d3c166,
	0xf11cacb8,
	0x00000002,
	0x126195d4,
	0x1b259a6c,
	0x126195d4,
	0x184cdd94,
	0xf634a151,
	0x00000002,
	0x092aa1ea,
	0x11add077,
	0x092aa1ea,
	0x3682199e,
	0xf31b28fc,
	0x00000001,
	0x0e09b91b,
	0x0010b76f,
	0x0e09b91b,
	0x0f0e2575,
	0xc19d364a,
	0x00000001
};

const UINT32 IIR_COEF_384_TO_176_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x1b4feb25,
	0xfa1874df,
	0x1b4feb25,
	0x0fc84364,
	0xe27e7427,
	0x00000002,
	0x0d22ad1f,
	0xfe465ea8,
	0x0d22ad1f,
	0x10d89ab2,
	0xe4aa760e,
	0x00000002,
	0x0c17b497,
	0x004c9a14,
	0x0c17b497,
	0x12ba36ef,
	0xe7a11513,
	0x00000002,
	0x0a968b87,
	0x031b65c2,
	0x0a968b87,
	0x157c39d1,
	0xeb9561ce,
	0x00000002,
	0x11cea26a,
	0x0d025bcc,
	0x11cea26a,
	0x18ef4a32,
	0xf05a2342,
	0x00000002,
	0x0fe5d188,
	0x156af55c,
	0x0fe5d188,
	0x1c6234df,
	0xf50cd288,
	0x00000002,
	0x07a1ea25,
	0x0e900dd7,
	0x07a1ea25,
	0x3d441ae6,
	0xf0314c15,
	0x00000001,
	0x0dd3517a,
	0xfc7f1621,
	0x0dd3517a,
	0x1ee4972a,
	0xc193ad77,
	0x00000001
};

const UINT32 IIR_COEF_256_TO_96_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0d30af37,
	0xf6548228,
	0x0d30af37,
	0x0f308c12,
	0xf120ffe0,
	0x00000003,
	0x0c82068b,
	0xf7c57153,
	0x0c82068b,
	0x1ebc9dae,
	0xe435db20,
	0x00000002,
	0x0b35fa21,
	0xfa39e3ee,
	0x0b35fa21,
	0x1f91a8df,
	0xe6d7becd,
	0x00000002,
	0x09608dde,
	0xfd9d0d6e,
	0x09608dde,
	0x20dc8a9f,
	0xea4bffce,
	0x00000002,
	0x0ea4ce17,
	0x03218ed8,
	0x0ea4ce17,
	0x227cae87,
	0xee601d49,
	0x00000002,
	0x0bbe2317,
	0x0b9bf6be,
	0x0bbe2317,
	0x2417cbd1,
	0xf24dcf66,
	0x00000002,
	0x0a2a2300,
	0x12bbc661,
	0x0a2a2300,
	0x25203286,
	0xf4ce1b34,
	0x00000002,
	0x01acc68b,
	0xfeb7baa5,
	0x01acc68b,
	0x1e81f017,
	0xe0b6d333,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_128_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c4deacd,
	0xf5b3be35,
	0x0c4deacd,
	0x20349d1f,
	0xe0b9a80d,
	0x00000002,
	0x0c5dbbaa,
	0xf6157998,
	0x0c5dbbaa,
	0x200c143d,
	0xe25209ea,
	0x00000002,
	0x0a9de1bd,
	0xf85ee460,
	0x0a9de1bd,
	0x206099de,
	0xe46a166c,
	0x00000002,
	0x081f9a34,
	0xfb7ffe47,
	0x081f9a34,
	0x212dd0f7,
	0xe753c9ab,
	0x00000002,
	0x0a6f9ddb,
	0xfd863e9e,
	0x0a6f9ddb,
	0x226bd8a2,
	0xeb2ead0b,
	0x00000002,
	0x05497d0e,
	0x01ebd7f0,
	0x05497d0e,
	0x23eba2f6,
	0xef958aff,
	0x00000002,
	0x008e7c5f,
	0x00be6aad,
	0x008e7c5f,
	0x4a74b30a,
	0xe6b0319a,
	0x00000001,
	0x00000000,
	0x38f3c5aa,
	0x38f3c5aa,
	0x012e1306,
	0x00000000,
	0x00000006
};

const UINT32 IIR_COEF_384_TO_128_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0cf188aa,
	0xf37845cc,
	0x0cf188aa,
	0x126b5cbc,
	0xf10e5785,
	0x00000003,
	0x0c32c481,
	0xf503c49b,
	0x0c32c481,
	0x24e5a686,
	0xe3edcb35,
	0x00000002,
	0x0accda0f,
	0xf7ad602d,
	0x0accda0f,
	0x2547ad4f,
	0xe65c4390,
	0x00000002,
	0x08d6d7fb,
	0xfb56b002,
	0x08d6d7fb,
	0x25f3f39f,
	0xe9860165,
	0x00000002,
	0x0d4b1ceb,
	0xff189a5d,
	0x0d4b1ceb,
	0x26d3a3a5,
	0xed391db5,
	0x00000002,
	0x0a060fcf,
	0x07a2d23a,
	0x0a060fcf,
	0x27b2168e,
	0xf0c10173,
	0x00000002,
	0x040b6e8c,
	0x0742638c,
	0x040b6e8c,
	0x5082165c,
	0xe5f8f032,
	0x00000001,
	0x067a1ae1,
	0xf98acf04,
	0x067a1ae1,
	0x2526b255,
	0xe0ab23e6,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_96_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0ba3aaf1,
	0xf0c12941,
	0x0ba3aaf1,
	0x2d8fe4ae,
	0xe097f1ad,
	0x00000002,
	0x0be92064,
	0xf0b1f1a9,
	0x0be92064,
	0x2d119d04,
	0xe1e5fe1b,
	0x00000002,
	0x0a1220de,
	0xf3a9aff8,
	0x0a1220de,
	0x2ccb18cb,
	0xe39903cf,
	0x00000002,
	0x07794a30,
	0xf7c2c155,
	0x07794a30,
	0x2ca647c8,
	0xe5ef0ccd,
	0x00000002,
	0x0910b1c4,
	0xf84c9886,
	0x0910b1c4,
	0x2c963877,
	0xe8fbcb7a,
	0x00000002,
	0x041d6154,
	0xfec82c8a,
	0x041d6154,
	0x2c926893,
	0xec6aa839,
	0x00000002,
	0x005b2676,
	0x0050bb1f,
	0x005b2676,
	0x5927e9f4,
	0xde9fd5bc,
	0x00000001,
	0x00000000,
	0x2b1e5dc1,
	0x2b1e5dc1,
	0x0164aa09,
	0x00000000,
	0x00000006
};

const UINT32 IIR_COEF_384_TO_96_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0d77a21b,
	0xed2db5e3,
	0x0d77a21b,
	0x17920d6c,
	0xf0bdbf5e,
	0x00000003,
	0x0cb4f735,
	0xeebee838,
	0x0cb4f735,
	0x2ec05e0a,
	0xe2d78d9e,
	0x00000002,
	0x0b3e3da9,
	0xf1a1d18a,
	0x0b3e3da9,
	0x2e5b1c07,
	0xe4c6e3bc,
	0x00000002,
	0x0917bb10,
	0xf5d8865b,
	0x0917bb10,
	0x2de5bc58,
	0xe7734d7d,
	0x00000002,
	0x0d106aac,
	0xf5f24510,
	0x0d106aac,
	0x2d5f54a8,
	0xeac22dc3,
	0x00000002,
	0x08ae9036,
	0x00567c60,
	0x08ae9036,
	0x2cdd0261,
	0xee12296e,
	0x00000002,
	0x01693346,
	0x023a95f0,
	0x01693346,
	0x2c88e8b3,
	0xf03c60df,
	0x00000002,
	0x088f5459,
	0xf3e518a1,
	0x088f5459,
	0x2f9dd666,
	0xe075d307,
	0x00000002
};

const UINT32 IIR_COEF_384_TO_88_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c95e01f,
	0xed56f8fc,
	0x0c95e01f,
	0x191b8467,
	0xf0c99b0e,
	0x00000003,
	0x0bbee41a,
	0xef0e8160,
	0x0bbee41a,
	0x31c02b41,
	0xe2ef4cd9,
	0x00000002,
	0x0a2d258f,
	0xf2225b96,
	0x0a2d258f,
	0x314c8bd2,
	0xe4c10e08,
	0x00000002,
	0x07f9e42a,
	0xf668315f,
	0x07f9e42a,
	0x30cf47d4,
	0xe71e3418,
	0x00000002,
	0x0afd6fa9,
	0xf68f867d,
	0x0afd6fa9,
	0x3049674d,
	0xe9e0cf4b,
	0x00000002,
	0x06ebc830,
	0xffaa9acd,
	0x06ebc830,
	0x2fcee1bf,
	0xec81ee52,
	0x00000002,
	0x010de038,
	0x01a27806,
	0x010de038,
	0x2f82d453,
	0xee2ade9b,
	0x00000002,
	0x064f0462,
	0xf68a0d30,
	0x064f0462,
	0x32c81742,
	0xe07f3a37,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_64_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x05c89f29,
	0xf6443184,
	0x05c89f29,
	0x1bbe0f00,
	0xf034bf19,
	0x00000003,
	0x05e47be3,
	0xf6284bfe,
	0x05e47be3,
	0x1b73d610,
	0xf0a9a268,
	0x00000003,
	0x09eb6c29,
	0xefbc8df5,
	0x09eb6c29,
	0x365264ff,
	0xe286ce76,
	0x00000002,
	0x0741f28e,
	0xf492d155,
	0x0741f28e,
	0x35a08621,
	0xe4320cfe,
	0x00000002,
	0x087cdc22,
	0xf3daa1c7,
	0x087cdc22,
	0x34c55ef0,
	0xe6664705,
	0x00000002,
	0x038022af,
	0xfc43da62,
	0x038022af,
	0x33d2b188,
	0xe8e92eb8,
	0x00000002,
	0x001de8ed,
	0x0001bd74,
	0x001de8ed,
	0x33061aa8,
	0xeb0d6ae7,
	0x00000002,
	0x00000000,
	0x3abd8743,
	0x3abd8743,
	0x032b3f7f,
	0x00000000,
	0x00000005
};

const UINT32 IIR_COEF_384_TO_64_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c74e201,
	0xea8fc4a3,
	0x0c74e201,
	0x1c266e59,
	0xf097754e,
	0x00000003,
	0x05cc5c5a,
	0xf627df5c,
	0x05cc5c5a,
	0x1bddd6ec,
	0xf11b03e0,
	0x00000003,
	0x09f8ad46,
	0xef8a3ec0,
	0x09f8ad46,
	0x37110c42,
	0xe397cc41,
	0x00000002,
	0x07acf7a1,
	0xf413554d,
	0x07acf7a1,
	0x364035f4,
	0xe5663474,
	0x00000002,
	0x0a1e26f2,
	0xf28ccab3,
	0x0a1e26f2,
	0x3551aa01,
	0xe786123d,
	0x00000002,
	0x05a602d8,
	0xfc0a5679,
	0x05a602d8,
	0x346f8e1a,
	0xe9902338,
	0x00000002,
	0x00a324d3,
	0x00c37100,
	0x00a324d3,
	0x33e0af9f,
	0xeadbbb0e,
	0x00000002,
	0x063d2b3a,
	0xf5339f06,
	0x063d2b3a,
	0x38dbecfc,
	0xe05f49e8,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_48_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x05be8a21,
	0xf589fb98,
	0x05be8a21,
	0x1d8de063,
	0xf026c3d8,
	0x00000003,
	0x05ee4f4f,
	0xf53df2e5,
	0x05ee4f4f,
	0x1d4d87e2,
	0xf07d5518,
	0x00000003,
	0x0a015402,
	0xee079bc7,
	0x0a015402,
	0x3a0a0c2b,
	0xe1e16c40,
	0x00000002,
	0x07512c6a,
	0xf322f651,
	0x07512c6a,
	0x394e82c2,
	0xe326def2,
	0x00000002,
	0x087a5316,
	0xf1d3ba1f,
	0x087a5316,
	0x385bbd4a,
	0xe4dbe26b,
	0x00000002,
	0x035bd161,
	0xfb2b7588,
	0x035bd161,
	0x37464782,
	0xe6d6a034,
	0x00000002,
	0x00186dd8,
	0xfff28830,
	0x00186dd8,
	0x365746b9,
	0xe88d9a4a,
	0x00000002,
	0x00000000,
	0x2cd02ed1,
	0x2cd02ed1,
	0x035f6308,
	0x00000000,
	0x00000005

};

const UINT32 IIR_COEF_384_TO_48_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c68c88c,
	0xe9266466,
	0x0c68c88c,
	0x1db3d4c3,
	0xf0739c07,
	0x00000003,
	0x05c69407,
	0xf571a70a,
	0x05c69407,
	0x1d6f1d3b,
	0xf0d89718,
	0x00000003,
	0x09e8d133,
	0xee2a68df,
	0x09e8d133,
	0x3a32d61b,
	0xe2c2246a,
	0x00000002,
	0x079233b7,
	0xf2d17252,
	0x079233b7,
	0x3959a2c3,
	0xe4295381,
	0x00000002,
	0x09c2822e,
	0xf0613d7b,
	0x09c2822e,
	0x385c3c48,
	0xe5d3476b,
	0x00000002,
	0x050e0b2c,
	0xfa200d5d,
	0x050e0b2c,
	0x37688f21,
	0xe76fc030,
	0x00000002,
	0x006ddb6e,
	0x00523f01,
	0x006ddb6e,
	0x36cd234d,
	0xe8779510,
	0x00000002,
	0x0635039f,
	0xf488f773,
	0x0635039f,
	0x3be42508,
	0xe0488e99,
	0x00000002
};

const UINT32 IIR_COEF_384_TO_44_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c670696,
	0xe8dc1ef2,
	0x0c670696,
	0x1e05c266,
	0xf06a9f0d,
	0x00000003,
	0x05c60160,
	0xf54b9f4a,
	0x05c60160,
	0x1dc3811d,
	0xf0c7e4db,
	0x00000003,
	0x09e74455,
	0xeddfc92a,
	0x09e74455,
	0x3adfddda,
	0xe28c4ae3,
	0x00000002,
	0x078ea9ae,
	0xf28c3ba7,
	0x078ea9ae,
	0x3a0a98e8,
	0xe3d93541,
	0x00000002,
	0x09b32647,
	0xefe954c5,
	0x09b32647,
	0x3910a244,
	0xe564f781,
	0x00000002,
	0x04f0e9e4,
	0xf9b7e8d5,
	0x04f0e9e4,
	0x381f6928,
	0xe6e5316c,
	0x00000002,
	0x006303ee,
	0x003ae836,
	0x006303ee,
	0x37852c0e,
	0xe7db78c1,
	0x00000002,
	0x06337ac0,
	0xf46665c5,
	0x06337ac0,
	0x3c818406,
	0xe042df81,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_32_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x07d25973,
	0xf0fd68ae,
	0x07d25973,
	0x3dd9d640,
	0xe02aaf11,
	0x00000002,
	0x05a0521d,
	0xf5390cc4,
	0x05a0521d,
	0x1ec7dff7,
	0xf044be0d,
	0x00000003,
	0x04a961e1,
	0xf71c730b,
	0x04a961e1,
	0x1e9edeee,
	0xf082b378,
	0x00000003,
	0x06974728,
	0xf38e3bf1,
	0x06974728,
	0x3cd69b60,
	0xe1afd01c,
	0x00000002,
	0x072d4553,
	0xf2c1e0e2,
	0x072d4553,
	0x3c54fdc3,
	0xe28e96b6,
	0x00000002,
	0x02802de3,
	0xfbb07dd5,
	0x02802de3,
	0x3bc4f40f,
	0xe38a3256,
	0x00000002,
	0x000ce31b,
	0xfff0d7a8,
	0x000ce31b,
	0x3b4bbb40,
	0xe45f55d6,
	0x00000002,
	0x00000000,
	0x1ea1b887,
	0x1ea1b887,
	0x03b1b27d,
	0x00000000,
	0x00000005
};

const UINT32 IIR_COEF_384_TO_32_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c5074a7,
	0xe83ee090,
	0x0c5074a7,
	0x1edf8fe7,
	0xf04ec5d0,
	0x00000003,
	0x05bbb01f,
	0xf4fa20a7,
	0x05bbb01f,
	0x1ea87e16,
	0xf093b881,
	0x00000003,
	0x04e8e57f,
	0xf69fc31d,
	0x04e8e57f,
	0x1e614210,
	0xf0f1139e,
	0x00000003,
	0x07756686,
	0xf1f67c0b,
	0x07756686,
	0x3c0a3b55,
	0xe2d8c5a6,
	0x00000002,
	0x097212e8,
	0xeede0608,
	0x097212e8,
	0x3b305555,
	0xe3ff02e3,
	0x00000002,
	0x0495d6c0,
	0xf8bf1399,
	0x0495d6c0,
	0x3a5c93a1,
	0xe51e0d14,
	0x00000002,
	0x00458b2d,
	0xfffdc761,
	0x00458b2d,
	0x39d4793b,
	0xe5d6d407,
	0x00000002,
	0x0609587b,
	0xf456ed0f,
	0x0609587b,
	0x3e1d20e1,
	0xe0315c96,
	0x00000002
};

const UINT32 IIR_COEF_352_TO_24_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x062002ee,
	0xf4075ac9,
	0x062002ee,
	0x1f577599,
	0xf0166280,
	0x00000003,
	0x05cdb68c,
	0xf4ab2e81,
	0x05cdb68c,
	0x1f2a7a17,
	0xf0484eb7,
	0x00000003,
	0x04e3078b,
	0xf67b954a,
	0x04e3078b,
	0x1ef25b71,
	0xf08a5bcf,
	0x00000003,
	0x071fc81e,
	0xf23391f6,
	0x071fc81e,
	0x3d4bc51b,
	0xe1cdf67e,
	0x00000002,
	0x08359c1c,
	0xf04d3910,
	0x08359c1c,
	0x3c80bf1e,
	0xe2c6cf99,
	0x00000002,
	0x0331888d,
	0xfa1ebde6,
	0x0331888d,
	0x3b94c153,
	0xe3e96fad,
	0x00000002,
	0x00143063,
	0xffe1d1af,
	0x00143063,
	0x3ac672e3,
	0xe4e7f96f,
	0x00000002,
	0x00000000,
	0x2d7cf831,
	0x2d7cf831,
	0x074e3a4f,
	0x00000000,
	0x00000004,
};

const UINT32 IIR_COEF_384_TO_24_NEW[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0c513993,
	0xe7dbde26,
	0x0c513993,
	0x1f4e3b98,
	0xf03b6bee,
	0x00000003,
	0x05bd9980,
	0xf4c4fb19,
	0x05bd9980,
	0x1f21aa2b,
	0xf06fa0e5,
	0x00000003,
	0x04eb9c21,
	0xf6692328,
	0x04eb9c21,
	0x1ee6fb2f,
	0xf0b6982c,
	0x00000003,
	0x07795c9e,
	0xf18d56cf,
	0x07795c9e,
	0x3d345c1a,
	0xe229a2a1,
	0x00000002,
	0x096d3d11,
	0xee265518,
	0x096d3d11,
	0x3c7d096a,
	0xe30bee74,
	0x00000002,
	0x0478f0db,
	0xf8270d5a,
	0x0478f0db,
	0x3bc96998,
	0xe3ea3cf8,
	0x00000002,
	0x0037d4b8,
	0xffdedcf0,
	0x0037d4b8,
	0x3b553ec9,
	0xe47a2910,
	0x00000002,
	0x0607e296,
	0xf42bc1d7,
	0x0607e296,
	0x3ee67cb9,
	0xe0252e31,
	0x00000002
};

const UINT32 IIR_COEF_384_TO_352[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0303b6d0,
	0x05cdf456,
	0x0303b6d0,
	0xc416d6b5,
	0xe0363059,
	0x00000002,
	0x07cc27b7,
	0x0f0ba03c,
	0x07cc27b7,
	0xe25f513e,
	0xf058cf70,
	0x00000003,
	0x07aa57c1,
	0x0eda62f1,
	0x07aa57c1,
	0xe2f03496,
	0xf0b1a683,
	0x00000003,
	0x076f8c07,
	0x0e7fe0ff,
	0x076f8c07,
	0xe3f982eb,
	0xf1488afb,
	0x00000003,
	0x0e01e7ef,
	0x1b8868ec,
	0x0e01e7ef,
	0xe607f80e,
	0xf26bcf29,
	0x00000003,
	0x0c3237da,
	0x182c4952,
	0x0c3237da,
	0xea8a804f,
	0xf4e4c6ab,
	0x00000003,
	0x1082b5c7,
	0x20f0495b,
	0x1082b5c7,
	0xe93bbad7,
	0xf4ce9040,
	0x00000002,
	0x00000000,
	0x2b58b702,
	0x2b58b702,
	0xfff6882b,
	0x00000000,
	0x00000007
};

const UINT32 IIR_COEF_256_TO_192[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02c5a70f,
	0x03eb90a0,
	0x02c5a70f,
	0xdc8ebb5e,
	0xe08256c1,
	0x00000002,
	0x0df345b2,
	0x141cbadb,
	0x0df345b2,
	0xde56eee1,
	0xe1a284a2,
	0x00000002,
	0x0d03b121,
	0x138292e8,
	0x0d03b121,
	0xe1c608f0,
	0xe3260cbe,
	0x00000002,
	0x0b8948fb,
	0x1254a1d4,
	0x0b8948fb,
	0xe7c0c6a5,
	0xe570d1c6,
	0x00000002,
	0x12a7cba4,
	0x1fe15ef0,
	0x12a7cba4,
	0xf1bd349d,
	0xe911d52a,
	0x00000002,
	0x0c882b79,
	0x1718bc3a,
	0x0c882b79,
	0x013ec33c,
	0xee982998,
	0x00000002,
	0x0b5bd89b,
	0x163580e0,
	0x0b5bd89b,
	0x2873f220,
	0xea9edbcb,
	0x00000001,
	0x00000000,
	0x2c155c70,
	0x2c155c70,
	0x00f204d6,
	0x00000000,
	0x00000006
};

const UINT32 IIR_COEF_352_TO_256[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02b9c432,
	0x038d00b6,
	0x02b9c432,
	0xe15c8a85,
	0xe0898362,
	0x00000002,
	0x0da7c09d,
	0x12390f60,
	0x0da7c09d,
	0xe3369d52,
	0xe1b8417b,
	0x00000002,
	0x0ca047cb,
	0x11b06e35,
	0x0ca047cb,
	0xe6d2ee1d,
	0xe34b164a,
	0x00000002,
	0x0b06ae31,
	0x109ad63c,
	0x0b06ae31,
	0xed0d2221,
	0xe5a278a0,
	0x00000002,
	0x116c5a39,
	0x1cb58b13,
	0x116c5a39,
	0xf7341949,
	0xe93da732,
	0x00000002,
	0x0b5486de,
	0x147ddf59,
	0x0b5486de,
	0x0657d3a0,
	0xee813f4a,
	0x00000002,
	0x09e7f722,
	0x13449867,
	0x09e7f722,
	0x2fcbde4b,
	0xe91f9b09,
	0x00000001,
	0x00000000,
	0x28cd51d5,
	0x28cd51d5,
	0x01061d85,
	0x00000000,
	0x00000006
};

const UINT32 IIR_COEF_384_TO_256[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0539819f,
	0x054951e5,
	0x0539819f,
	0xda57122a,
	0xc12ba871,
	0x00000001,
	0x0cf35b0b,
	0x0da330e8,
	0x0cf35b0b,
	0xef0f9d73,
	0xe1dc9491,
	0x00000002,
	0x0bb8d79a,
	0x0d5e3977,
	0x0bb8d79a,
	0xf2db2d6f,
	0xe385013c,
	0x00000002,
	0x09e15952,
	0x0ca91405,
	0x09e15952,
	0xf9444c2e,
	0xe5e42680,
	0x00000002,
	0x0ecd2494,
	0x15e07e27,
	0x0ecd2494,
	0x03307784,
	0xe954c12e,
	0x00000002,
	0x08f68ac2,
	0x0f542aa7,
	0x08f68ac2,
	0x10cf62d9,
	0xedef5cfc,
	0x00000002,
	0x074829ae,
	0x0df259cb,
	0x074829ae,
	0x3e16cf8a,
	0xe566834f,
	0x00000001,
	0x00000000,
	0x2263d8b7,
	0x2263d8b7,
	0x012d626d,
	0x00000000,
	0x00000006
};

const UINT32 IIR_COEF_352_TO_192[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x04bd6a83,
	0x015bba25,
	0x04bd6a83,
	0x0d7cdab3,
	0xc137e9aa,
	0x00000001,
	0x0b80613f,
	0x03ed2155,
	0x0b80613f,
	0x0839ad63,
	0xe1ea8af7,
	0x00000002,
	0x09f38e84,
	0x049744b0,
	0x09f38e84,
	0x0b793c54,
	0xe38a003b,
	0x00000002,
	0x0f90a19e,
	0x0a5f3f69,
	0x0f90a19e,
	0x21996102,
	0xcb6599b5,
	0x00000001,
	0x0a71465a,
	0x0a3901b2,
	0x0a71465a,
	0x185f028c,
	0xe8856f0e,
	0x00000002,
	0x057f4d69,
	0x07aa76ed,
	0x057f4d69,
	0x2185beab,
	0xebd12f96,
	0x00000002,
	0x01f3ece3,
	0x0389a7a8,
	0x01f3ece3,
	0x29ccd8d7,
	0xeec1a5bb,
	0x00000002,
	0x00000000,
	0x30ea5629,
	0x30ea5629,
	0x02d46d34,
	0x00000000,
	0x00000005
};

const UINT32 IIR_COEF_384_TO_192[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x04ec93a4,
	0x000a1bf6,
	0x04ec93a4,
	0x1a59368b,
	0xc11e7000,
	0x00000001,
	0x0b9bf8b5,
	0x00b44721,
	0x0b9bf8b5,
	0x0e62af3f,
	0xe1c4dfac,
	0x00000002,
	0x09fe478b,
	0x01c85505,
	0x09fe478b,
	0x112b48ef,
	0xe34aeed8,
	0x00000002,
	0x07b86f3c,
	0x02fd7211,
	0x07b86f3c,
	0x15cb1caf,
	0xe558423d,
	0x00000002,
	0x0a1e67fb,
	0x0754a987,
	0x0a1e67fb,
	0x1c63a076,
	0xe80ae60d,
	0x00000002,
	0x0522203a,
	0x0635518b,
	0x0522203a,
	0x245624f0,
	0xeb304910,
	0x00000002,
	0x01bfb83a,
	0x030c2050,
	0x01bfb83a,
	0x2b7a0a3d,
	0xedfa64fe,
	0x00000002,
	0x00000000,
	0x2c9308ca,
	0x2c9308ca,
	0x02e75633,
	0x00000000,
	0x00000005
};


const UINT32 IIR_COEF_384_TO_176[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x04c0f379,
	0xfedb44d2,
	0x04c0f379,
	0x298f4134,
	0xc1174e69,
	0x00000001,
	0x0b2dc719,
	0xfde5dcb2,
	0x0b2dc719,
	0x15c4fe25,
	0xe1b82c15,
	0x00000002,
	0x097dabd2,
	0xff571c5d,
	0x097dabd2,
	0x182d7cb1,
	0xe32d9b4e,
	0x00000002,
	0x072993e5,
	0x01099884,
	0x072993e5,
	0x1c2c2780,
	0xe51a57e5,
	0x00000002,
	0x090f2fa1,
	0x048cdc85,
	0x090f2fa1,
	0x21c3b5c2,
	0xe7910e77,
	0x00000002,
	0x04619e1a,
	0x0491e3db,
	0x04619e1a,
	0x28513621,
	0xea59a9d0,
	0x00000002,
	0x016b9a38,
	0x0261dc20,
	0x016b9a38,
	0x2e08c9d1,
	0xecbe259f,
	0x00000002,
	0x00000000,
	0x27d8fdc3,
	0x27d8fdc3,
	0x03060265,
	0x00000000,
	0x00000005
};

const UINT32 IIR_COEF_256_TO_96[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02545a7f,
	0xfe3ea711,
	0x02545a7f,
	0x2238ae5c,
	0xe07931d4,
	0x00000002,
	0x0ac115ca,
	0xf860f5e9,
	0x0ac115ca,
	0x22bbb3c8,
	0xe17e093d,
	0x00000002,
	0x08f408eb,
	0xfa958f42,
	0x08f408eb,
	0x244477a8,
	0xe2c04629,
	0x00000002,
	0x0682ca04,
	0xfd584bf8,
	0x0682ca04,
	0x26e0e9c4,
	0xe463563b,
	0x00000002,
	0x07baafe9,
	0xff9d399b,
	0x07baafe9,
	0x2a7e74b7,
	0xe66ef1dd,
	0x00000002,
	0x0362b43a,
	0x01f07186,
	0x0362b43a,
	0x2e9e4f86,
	0xe8abd681,
	0x00000002,
	0x00f873cc,
	0x016b4c05,
	0x00f873cc,
	0x321b967a,
	0xea8835e8,
	0x00000002,
	0x00000000,
	0x1f82bf79,
	0x1f82bf79,
	0x03381d0d,
	0x00000000,
	0x00000005
};

const UINT32 IIR_COEF_352_TO_128[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02449fa8,
	0xfe2712a2,
	0x02449fa8,
	0x24311459,
	0xe0787f65,
	0x00000002,
	0x0a84fc5d,
	0xf7e60ffe,
	0x0a84fc5d,
	0x24a509fa,
	0xe17ae496,
	0x00000002,
	0x08b52aad,
	0xfa3093f6,
	0x08b52aad,
	0x2612ff28,
	0xe2b72e39,
	0x00000002,
	0x064680dc,
	0xfd0ab6a4,
	0x064680dc,
	0x2882e116,
	0xe44dae31,
	0x00000002,
	0x075b08c6,
	0xff2a08c3,
	0x075b08c6,
	0x2bdcc672,
	0xe6431f3f,
	0x00000002,
	0x032b3b9b,
	0x01a2f50e,
	0x032b3b9b,
	0x2fa5cc8a,
	0xe860c732,
	0x00000002,
	0x00e4486e,
	0x01476fb8,
	0x00e4486e,
	0x32d1c2b2,
	0xea1e3cba,
	0x00000002,
	0x00000000,
	0x3c8f8f79,
	0x3c8f8f79,
	0x0682ad88,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_384_TO_128[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02894a52,
	0xfd770f7a,
	0x02894a52,
	0x27008598,
	0xe06656ba,
	0x00000002,
	0x0b4d22b9,
	0xf51b5d44,
	0x0b4d22b9,
	0x274e7f44,
	0xe1463b51,
	0x00000002,
	0x0976ef3e,
	0xf7ac51fb,
	0x0976ef3e,
	0x28672e65,
	0xe26470ac,
	0x00000002,
	0x06e6a0fe,
	0xfb12646f,
	0x06e6a0fe,
	0x2a5a082f,
	0xe3e6aafa,
	0x00000002,
	0x081c5ea5,
	0xfcccf1de,
	0x081c5ea5,
	0x2d20d986,
	0xe5d97751,
	0x00000002,
	0x036a7c7a,
	0x00c2723e,
	0x036a7c7a,
	0x305e8d68,
	0xe80a0765,
	0x00000002,
	0x00e763b5,
	0x0123b6ba,
	0x00e763b5,
	0x332864f5,
	0xe9e51ce6,
	0x00000002,
	0x00000000,
	0x38c17ba1,
	0x38c17ba1,
	0x068927ea,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_352_TO_96[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0217fde7,
	0xfd41917c,
	0x0217fde7,
	0x30c91f13,
	0xe060d9b0,
	0x00000002,
	0x09b6b0aa,
	0xf39321ee,
	0x09b6b0aa,
	0x30cfc632,
	0xe12f3348,
	0x00000002,
	0x07d62437,
	0xf68e9f4a,
	0x07d62437,
	0x3163f76d,
	0xe2263924,
	0x00000002,
	0x05647e38,
	0xfa4bf362,
	0x05647e38,
	0x327c9f18,
	0xe3598145,
	0x00000002,
	0x05d9333f,
	0xfb86a733,
	0x05d9333f,
	0x3400e913,
	0xe4c6093b,
	0x00000002,
	0x02366680,
	0xffa5d34a,
	0x02366680,
	0x35ada3bf,
	0xe63fbbf7,
	0x00000002,
	0x0082c4df,
	0x0084bd96,
	0x0082c4df,
	0x370ab423,
	0xe76b048a,
	0x00000002,
	0x00000000,
	0x2b47dcde,
	0x2b47dcde,
	0x06f26612,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_384_TO_96[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x023fb27b,
	0xfcd2f985,
	0x023fb27b,
	0x326cca6b,
	0xe056495c,
	0x00000002,
	0x0a37a3a1,
	0xf1d5e48b,
	0x0a37a3a1,
	0x3265763d,
	0xe110322b,
	0x00000002,
	0x084e4d06,
	0xf4ffdd82,
	0x084e4d06,
	0x32d2c1e7,
	0xe1f44efd,
	0x00000002,
	0x05c29422,
	0xf91777ea,
	0x05c29422,
	0x33ae7ff0,
	0xe3183fb3,
	0x00000002,
	0x064224ff,
	0xfa1849cc,
	0x064224ff,
	0x34e75649,
	0xe47c15ec,
	0x00000002,
	0x0253663f,
	0xff1b8654,
	0x0253663f,
	0x36483578,
	0xe5f577b6,
	0x00000002,
	0x00816bda,
	0x006b4ca3,
	0x00816bda,
	0x376c1778,
	0xe725c430,
	0x00000002,
	0x00000000,
	0x28b0e793,
	0x28b0e793,
	0x06fbe6c3,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_384_TO_88[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02a62553,
	0xfc064b8f,
	0x02a62553,
	0x334dac81,
	0xe046a1ac,
	0x00000002,
	0x0b7129c3,
	0xef0c6c3b,
	0x0b7129c3,
	0x333f4ca6,
	0xe0e333d7,
	0x00000002,
	0x0988a73e,
	0xf251f92c,
	0x0988a73e,
	0x338970d0,
	0xe1afffe0,
	0x00000002,
	0x06d3ff07,
	0xf6dd0d45,
	0x06d3ff07,
	0x342bbad5,
	0xe2ca2e85,
	0x00000002,
	0x07a6625e,
	0xf756da5d,
	0x07a6625e,
	0x3520a02f,
	0xe43bc0b9,
	0x00000002,
	0x02dcefe5,
	0xfe24470b,
	0x02dcefe5,
	0x364422e9,
	0xe5ddb642,
	0x00000002,
	0x0095d0b1,
	0x00542b8f,
	0x0095d0b1,
	0x374028ca,
	0xe7400a46,
	0x00000002,
	0x00000000,
	0x27338238,
	0x27338238,
	0x06f4c3b3,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_256_TO_48[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02b72fb4,
	0xfb7c5152,
	0x02b72fb4,
	0x374ab8ef,
	0xe039095c,
	0x00000002,
	0x05ca62de,
	0xf673171b,
	0x05ca62de,
	0x1b94186a,
	0xf05c2de7,
	0x00000003,
	0x09a9656a,
	0xf05ffe29,
	0x09a9656a,
	0x37394e81,
	0xe1611f87,
	0x00000002,
	0x06e86c29,
	0xf54bf713,
	0x06e86c29,
	0x37797f41,
	0xe24ce1f6,
	0x00000002,
	0x07a6b7c2,
	0xf5491ea7,
	0x07a6b7c2,
	0x37e40444,
	0xe3856d91,
	0x00000002,
	0x02bf8a3e,
	0xfd2f5fa6,
	0x02bf8a3e,
	0x38673190,
	0xe4ea5a4d,
	0x00000002,
	0x007e1bd5,
	0x000e76ca,
	0x007e1bd5,
	0x38da5414,
	0xe61afd77,
	0x00000002,
	0x00000000,
	0x2038247b,
	0x2038247b,
	0x07212644,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_352_TO_64[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02a6b37b,
	0xfb888156,
	0x02a6b37b,
	0x37f859ff,
	0xe0386456,
	0x00000002,
	0x05b20926,
	0xf679dff1,
	0x05b20926,
	0x1be93c6e,
	0xf05adf16,
	0x00000003,
	0x09753fb7,
	0xf07a0567,
	0x09753fb7,
	0x37dcb603,
	0xe15a4054,
	0x00000002,
	0x06b68dd9,
	0xf56b6f20,
	0x06b68dd9,
	0x3811806b,
	0xe23d69ee,
	0x00000002,
	0x075ca584,
	0xf5743cd8,
	0x075ca584,
	0x386b6017,
	0xe367180a,
	0x00000002,
	0x029bfc8d,
	0xfd367105,
	0x029bfc8d,
	0x38da2ce4,
	0xe4b768fc,
	0x00000002,
	0x007521f2,
	0x0006baaa,
	0x007521f2,
	0x393b06d9,
	0xe5d3fa99,
	0x00000002,
	0x00000000,
	0x1ee87e92,
	0x1ee87e92,
	0x072c4a47,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_384_TO_64[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x029d40ba,
	0xfb79d6e0,
	0x029d40ba,
	0x392d8096,
	0xe034dd0f,
	0x00000002,
	0x05a2a7fa,
	0xf64f6c2e,
	0x05a2a7fa,
	0x1c817399,
	0xf0551425,
	0x00000003,
	0x0953d637,
	0xf036ffec,
	0x0953d637,
	0x38ff5268,
	0xe14354e5,
	0x00000002,
	0x06952665,
	0xf53ce19a,
	0x06952665,
	0x391c1353,
	0xe2158fe4,
	0x00000002,
	0x072672d6,
	0xf538294e,
	0x072672d6,
	0x39539b19,
	0xe32755ee,
	0x00000002,
	0x027d1bb9,
	0xfd10e42d,
	0x027d1bb9,
	0x399a1610,
	0xe45ace52,
	0x00000002,
	0x006a8eb3,
	0xfff50a50,
	0x006a8eb3,
	0x39d826e9,
	0xe55db161,
	0x00000002,
	0x00000000,
	0x1c6ede8b,
	0x1c6ede8b,
	0x073e2bc6,
	0x00000000,
	0x00000004
};

const UINT32 IIR_COEF_352_TO_48[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02f3c075,
	0xfaa0f2bb,
	0x02f3c075,
	0x3b1e2ce5,
	0xe0266497,
	0x00000002,
	0x061654a7,
	0xf4f6e06e,
	0x061654a7,
	0x1d7a0223,
	0xf03eea63,
	0x00000003,
	0x0525c445,
	0xf6c06638,
	0x0525c445,
	0x1d6cc79b,
	0xf07b5ae0,
	0x00000003,
	0x077bc6f3,
	0xf2d1482b,
	0x077bc6f3,
	0x3ac6a73a,
	0xe1a7aca5,
	0x00000002,
	0x0861aac3,
	0xf1e8c6c3,
	0x0861aac3,
	0x3ab6aa60,
	0xe29d3957,
	0x00000002,
	0x02f20c88,
	0xfbb246f6,
	0x02f20c88,
	0x3aa813c9,
	0xe3c18c32,
	0x00000002,
	0x0072d6df,
	0xffba3768,
	0x0072d6df,
	0x3a9ca779,
	0xe4c37362,
	0x00000002,
	0x00000000,
	0x2ffa2764,
	0x2ffa2764,
	0x0ea60a6b,
	0x00000000,
	0x00000003
};

const UINT32 IIR_COEF_384_TO_48[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x02d975a0,
	0xfabc9d25,
	0x02d975a0,
	0x3bece279,
	0xe024cd2f,
	0x00000002,
	0x05f3612a,
	0xf50b0a4f,
	0x05f3612a,
	0x1de062d7,
	0xf03c03e5,
	0x00000003,
	0x04ff0085,
	0xf6df7cf4,
	0x04ff0085,
	0x1dd063ae,
	0xf074a058,
	0x00000003,
	0x072ec2f0,
	0xf31a41fd,
	0x072ec2f0,
	0x3b84724d,
	0xe18bfdf7,
	0x00000002,
	0x07ec0168,
	0xf2572ea5,
	0x07ec0168,
	0x3b67118c,
	0xe269bd00,
	0x00000002,
	0x02ba0b16,
	0xfbd5e151,
	0x02ba0b16,
	0x3b48b8a8,
	0xe36d4fda,
	0x00000002,
	0x00662a40,
	0xffb4d0a9,
	0x00662a40,
	0x3b2fa355,
	0xe44f3782,
	0x00000002,
	0x00000000,
	0x2bc64b7d,
	0x2bc64b7d,
	0x0ec96668,
	0x00000000,
	0x00000003
};

const UINT32 IIR_COEF_384_TO_44[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x03039659,
	0xfa5c23d4,
	0x03039659,
	0x3c785635,
	0xe01fb163,
	0x00000002,
	0x0628eac7,
	0xf4805b4c,
	0x0628eac7,
	0x1e27797e,
	0xf03424d0,
	0x00000003,
	0x053a5bfc,
	0xf64cf807,
	0x053a5bfc,
	0x1e15b5a9,
	0xf066ea58,
	0x00000003,
	0x07a260b2,
	0xf206beb1,
	0x07a260b2,
	0x3c048d2d,
	0xe16472aa,
	0x00000002,
	0x0892f686,
	0xf0ccdf29,
	0x0892f686,
	0x3bd501d2,
	0xe23831f8,
	0x00000002,
	0x02fd4044,
	0xfb2f4ecd,
	0x02fd4044,
	0x3b9ec25d,
	0xe3376e4d,
	0x00000002,
	0x006d4eef,
	0xff9b0b4d,
	0x006d4eef,
	0x3b6f651a,
	0xe41af1bb,
	0x00000002,
	0x00000000,
	0x28bbbe8a,
	0x28bbbe8a,
	0x0ed6fd4e,
	0x00000000,
	0x00000003
};

const UINT32 IIR_COEF_352_TO_32[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x0314039e,
	0xfa16c22d,
	0x0314039e,
	0x3dc6a869,
	0xe0185784,
	0x00000002,
	0x063c1999,
	0xf40b68ae,
	0x063c1999,
	0x1ed08ff8,
	0xf0283846,
	0x00000003,
	0x0550267e,
	0xf5d9545e,
	0x0550267e,
	0x1ebccb61,
	0xf04ff1ec,
	0x00000003,
	0x07cc8c28,
	0xf137f60c,
	0x07cc8c28,
	0x3d467c42,
	0xe1176705,
	0x00000002,
	0x08cb7062,
	0xefa566fe,
	0x08cb7062,
	0x3d01dd91,
	0xe1c1daac,
	0x00000002,
	0x030c40f1,
	0xfaa57571,
	0x030c40f1,
	0x3cafcf6a,
	0xe2923943,
	0x00000002,
	0x00685a9f,
	0xff7ab6e7,
	0x00685a9f,
	0x3c665fb6,
	0xe34e3424,
	0x00000002,
	0x00000000,
	0x2046052b,
	0x2046052b,
	0x0f11f8dd,
	0x00000000,
	0x00000003
};

const UINT32 IIR_COEF_384_TO_32[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x032f10f1,
	0xf9d95961,
	0x032f10f1,
	0x3e1158bc,
	0xe01583e6,
	0x00000002,
	0x065bac8d,
	0xf3bb21b9,
	0x065bac8d,
	0x1ef747e9,
	0xf023c270,
	0x00000003,
	0x0574b803,
	0xf580c27d,
	0x0574b803,
	0x1ee3c915,
	0xf047d1e6,
	0x00000003,
	0x08179a23,
	0xf0885da5,
	0x08179a23,
	0x3d927e61,
	0xe0fe5dc7,
	0x00000002,
	0x093e2f0c,
	0xee9b6c3c,
	0x093e2f0c,
	0x3d48a322,
	0xe19f928b,
	0x00000002,
	0x033d2e85,
	0xfa2f0f19,
	0x033d2e85,
	0x3cedff76,
	0xe2689466,
	0x00000002,
	0x006ded19,
	0xff67ddb5,
	0x006ded19,
	0x3c9b5197,
	0xe320f682,
	0x00000002,
	0x00000000,
	0x1e1581e2,
	0x1e1581e2,
	0x0f1e283c,
	0x00000000,
	0x00000003
};

const UINT32 IIR_COEF_352_TO_24[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x035e047f,
	0xf96b61f8,
	0x035e047f,
	0x3ea9e77e,
	0xe0103d3f,
	0x00000002,
	0x068ecd54,
	0xf331816d,
	0x068ecd54,
	0x1f468083,
	0xf01b4754,
	0x00000003,
	0x05b1d20a,
	0xf4e638ca,
	0x05b1d20a,
	0x1f347549,
	0xf037d0fd,
	0x00000003,
	0x0899975f,
	0xef4dc655,
	0x0899975f,
	0x3e339e50,
	0xe0ca7788,
	0x00000002,
	0x0506416b,
	0xf657152f,
	0x0506416b,
	0x1ef29626,
	0xf0a9d1d5,
	0x00000003,
	0x0397fd6f,
	0xf94a745b,
	0x0397fd6f,
	0x3d80a443,
	0xe204ec85,
	0x00000002,
	0x007807fd,
	0xff417ee3,
	0x007807fd,
	0x3d21cefe,
	0xe2aca225,
	0x00000002,
	0x00000000,
	0x1902d021,
	0x1902d021,
	0x0f3e4f5a,
	0x00000000,
	0x00000003
};

const UINT32 IIR_COEF_384_TO_24[TBL_SZ_MEMASRC_IIR_COEF] = {
	0x038fcda4,
	0xf9036a1f,
	0x038fcda4,
	0x3eda69b0,
	0xe00d87a5,
	0x00000002,
	0x06bff5be,
	0xf2c44847,
	0x06bff5be,
	0x1f609be0,
	0xf016fc9b,
	0x00000003,
	0x05eecea4,
	0xf46276e0,
	0x05eecea4,
	0x1f4fdbce,
	0xf02ffbe3,
	0x00000003,
	0x0490e7d9,
	0xf716aef0,
	0x0490e7d9,
	0x1f35bb3e,
	0xf059477f,
	0x00000003,
	0x05790864,
	0xf56662d5,
	0x05790864,
	0x1f0d7f0d,
	0xf09a0d56,
	0x00000003,
	0x0405a7b9,
	0xf863223b,
	0x0405a7b9,
	0x3dafa23c,
	0xe1e1ec18,
	0x00000002,
	0x0087c12c,
	0xff1dcc3e,
	0x0087c12c,
	0x3d46e81a,
	0xe28bc951,
	0x00000002,
	0x00000000,
	0x2e64814a,
	0x2e64814a,
	0x1e8c999c,
	0x00000000,
	0x00000002
};

static u32 freq_new_index[25] = {
	0, 1, 2, 3, 4, 5, 6, 7,
	8, 99, 99, 99, 99, 99, 99, 99,
	9, 10, 11, 12, 13, 14, 15, 16,
	17
};

static const u32 *iir_coef_tbl_list[23] = {
	IIR_COEF_384_TO_352_NEW,	/* 0 */
	IIR_COEF_256_TO_192_NEW,	/* 1 */
	IIR_COEF_352_TO_256_NEW,	/* 2 */
	IIR_COEF_384_TO_256_NEW,	/* 3 */
	IIR_COEF_352_TO_192_NEW,	/* 4 */
	IIR_COEF_384_TO_192_NEW,	/* 5 */
	IIR_COEF_384_TO_176_NEW,	/* 6 */
	IIR_COEF_256_TO_96_NEW,	/* 7 */
	IIR_COEF_352_TO_128_NEW,	/* 8 */
	IIR_COEF_384_TO_128_NEW,	/* 9 */
	IIR_COEF_352_TO_96_NEW,	/* 10 */
	IIR_COEF_384_TO_96_NEW,	/* 11 */
	IIR_COEF_384_TO_88_NEW,	/* 12 */
	IIR_COEF_256_TO_48,	/* 13 */
	IIR_COEF_352_TO_64_NEW,	/* 14 */
	IIR_COEF_384_TO_64_NEW,	/* 15 */
	IIR_COEF_352_TO_48_NEW,	/* 16 */
	IIR_COEF_384_TO_48_NEW,	/* 17 */
	IIR_COEF_384_TO_44_NEW,	/* 18 */
	IIR_COEF_352_TO_32_NEW,	/* 19 */
	IIR_COEF_384_TO_32_NEW,	/* 20 */
	IIR_COEF_352_TO_24_NEW,	/* 21 */
	IIR_COEF_384_TO_24_NEW	/* 22 */
};

#define RATIOVER 23
#define INV_COEF 24
#define NO_NEED 25

static u32 iir_coef_tbl_matrix[18][18] = {
	{
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 0,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		3, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, INV_COEF, 0,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		5, 1, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 6, INV_COEF, 0,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		9, 5, 3, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, INV_COEF, 6, INV_COEF, 0,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		11, 7, 5, 1, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 12, INV_COEF, 6, INV_COEF, 0,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		15, 11, 9, 5, 3, NO_NEED, NO_NEED, NO_NEED, NO_NEED, INV_COEF, 12, INV_COEF, 6, INV_COEF,
		0, NO_NEED, NO_NEED, NO_NEED
	},
	{
		20, 17, 15, 11, 9, 5, NO_NEED, NO_NEED, NO_NEED, INV_COEF, 18, INV_COEF, 12, INV_COEF, 6,
		0, NO_NEED, NO_NEED
	},
	{
		RATIOVER, 22, 20, 17, 15, 11, 5, NO_NEED, NO_NEED, RATIOVER, RATIOVER, INV_COEF, 18,
		INV_COEF, 12, 6, 0, NO_NEED
	},
	{
		RATIOVER, RATIOVER, RATIOVER, 22, 20, 17, 11, 5, NO_NEED, RATIOVER, RATIOVER, RATIOVER,
		RATIOVER, INV_COEF, 18, 12, 6, 0
	},
	{
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		2, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 3, NO_NEED,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		4, INV_COEF, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 5, 1, NO_NEED,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		8, 4, 2, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 9, 5, 3, NO_NEED, NO_NEED,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		10, INV_COEF, 4, INV_COEF, NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 11, 7, 5, 1,
		NO_NEED, NO_NEED, NO_NEED, NO_NEED, NO_NEED
	},
	{
		14, 10, 8, 4, 2, NO_NEED, NO_NEED, NO_NEED, NO_NEED, 15, 11, 9, 5, 3, NO_NEED, NO_NEED,
		NO_NEED, NO_NEED
	},
	{
		19, 16, 14, 10, 8, 4, NO_NEED, NO_NEED, NO_NEED, 20, 17, 15, 11, 9, 5, NO_NEED, NO_NEED,
		NO_NEED
	},
	{
		RATIOVER, 21, 19, 16, 14, 10, 4, NO_NEED, NO_NEED, RATIOVER, 22, 20, 17, 15, 11, 5,
		NO_NEED, NO_NEED
	},
	{
		RATIOVER, RATIOVER, RATIOVER, 21, 19, 16, 10, 4, NO_NEED, RATIOVER, RATIOVER, RATIOVER, 22,
		20, 17, 11, 5, NO_NEED
	}
};

static const u32 *get_iir_coef(enum afe_sampling_rate input_fs, enum afe_sampling_rate output_fs)
{
	const u32 *coef = NULL;
	u32 i = freq_new_index[input_fs];
	u32 j = freq_new_index[output_fs];
	if ((17 < i) || (17 < j)) {
		pr_debug
		("%s() error: freq_new_index[] invalid, Input[0x%x] = %d, Output[0x%x] = %d\n",
		 __func__, input_fs, freq_new_index[input_fs], output_fs,
		 freq_new_index[output_fs]);
	}
	if (25 < iir_coef_tbl_matrix[i][j]) {
		pr_debug
		("%s() error: iir_coef_tbl_matrix invalid, Input[0x%x] = %d, Output[0x%x] = %d\n",
		 __func__, input_fs, fs_integer(input_fs), output_fs, fs_integer(output_fs));
	} else if (RATIOVER == iir_coef_tbl_matrix[i][j]) {
		pr_debug
		("%s() warning: Up-sampling ratio exceeds the 16, Input[0x%x] = %d, Output[0x%x] = %d\n",
		 __func__, input_fs, fs_integer(input_fs), output_fs, fs_integer(output_fs));
	} else if (INV_COEF == iir_coef_tbl_matrix[i][j]) {
		pr_debug
		("%s() warning: Up-sampling ratio is rare, need gen coeff, Input[0x%x] = %d, Output[0x%x] = %d\n",
		 __func__, input_fs, fs_integer(input_fs), output_fs, fs_integer(output_fs));
	} else if (NO_NEED == iir_coef_tbl_matrix[i][j])
		coef = NULL;
	else {
		coef = iir_coef_tbl_list[iir_coef_tbl_matrix[i][j]];
	}
	return coef;
}

int afe_sample_asrc_tx_configurate(enum afe_sample_asrc_tx_id id,
				   const struct afe_sample_asrc_config *config)
{
	u32 addrCON0, addrCON1, addrCON4, addrCON6, addrCON7, addrCON10, addrCON11, addrCON13,
	    addrCON14;
	u32 val, msk;
	const u32 *coef;
	switch (id) {
	case SAMPLE_ASRC_O1:
		addrCON0 = AFE_ASRCO1_NEW_CON0;
		addrCON1 = AFE_ASRCO1_NEW_CON1;
		addrCON4 = AFE_ASRCO1_NEW_CON4;
		addrCON6 = AFE_ASRCO1_NEW_CON6;
		addrCON7 = AFE_ASRCO1_NEW_CON7;
		addrCON10 = AFE_ASRCO1_NEW_CON10;
		addrCON11 = AFE_ASRCO1_NEW_CON11;
		addrCON13 = AFE_ASRCO1_NEW_CON13;
		addrCON14 = AFE_ASRCO1_NEW_CON14;
		break;
	case SAMPLE_ASRC_O2:
		addrCON0 = AFE_ASRCO2_NEW_CON0;
		addrCON1 = AFE_ASRCO2_NEW_CON1;
		addrCON4 = AFE_ASRCO2_NEW_CON4;
		addrCON6 = AFE_ASRCO2_NEW_CON6;
		addrCON7 = AFE_ASRCO2_NEW_CON7;
		addrCON10 = AFE_ASRCO2_NEW_CON10;
		addrCON11 = AFE_ASRCO2_NEW_CON11;
		addrCON13 = AFE_ASRCO2_NEW_CON13;
		addrCON14 = AFE_ASRCO2_NEW_CON14;
		break;
	case SAMPLE_ASRC_O3:
		addrCON0 = AFE_ASRCO3_NEW_CON0;
		addrCON1 = AFE_ASRCO3_NEW_CON1;
		addrCON4 = AFE_ASRCO3_NEW_CON4;
		addrCON6 = AFE_ASRCO3_NEW_CON6;
		addrCON7 = AFE_ASRCO3_NEW_CON7;
		addrCON10 = AFE_ASRCO3_NEW_CON10;
		addrCON11 = AFE_ASRCO3_NEW_CON11;
		addrCON13 = AFE_ASRCO3_NEW_CON13;
		addrCON14 = AFE_ASRCO3_NEW_CON14;
		break;
	case SAMPLE_ASRC_O4:
		addrCON0 = AFE_ASRCO4_NEW_CON0;
		addrCON1 = AFE_ASRCO4_NEW_CON1;
		addrCON4 = AFE_ASRCO4_NEW_CON4;
		addrCON6 = AFE_ASRCO4_NEW_CON6;
		addrCON7 = AFE_ASRCO4_NEW_CON7;
		addrCON10 = AFE_ASRCO4_NEW_CON10;
		addrCON11 = AFE_ASRCO4_NEW_CON11;
		addrCON13 = AFE_ASRCO4_NEW_CON13;
		addrCON14 = AFE_ASRCO4_NEW_CON14;
		break;
	case SAMPLE_ASRC_O5:
		addrCON0 = AFE_ASRCO5_NEW_CON0;
		addrCON1 = AFE_ASRCO5_NEW_CON1;
		addrCON4 = AFE_ASRCO5_NEW_CON4;
		addrCON6 = AFE_ASRCO5_NEW_CON6;
		addrCON7 = AFE_ASRCO5_NEW_CON7;
		addrCON10 = AFE_ASRCO5_NEW_CON10;
		addrCON11 = AFE_ASRCO5_NEW_CON11;
		addrCON13 = AFE_ASRCO5_NEW_CON13;
		addrCON14 = AFE_ASRCO5_NEW_CON14;
		break;
	case SAMPLE_ASRC_O6:
		addrCON0 = AFE_ASRCO6_NEW_CON0;
		addrCON1 = AFE_ASRCO6_NEW_CON1;
		addrCON4 = AFE_ASRCO6_NEW_CON4;
		addrCON6 = AFE_ASRCO6_NEW_CON6;
		addrCON7 = AFE_ASRCO6_NEW_CON7;
		addrCON10 = AFE_ASRCO6_NEW_CON10;
		addrCON11 = AFE_ASRCO6_NEW_CON11;
		addrCON13 = AFE_ASRCO6_NEW_CON13;
		addrCON14 = AFE_ASRCO6_NEW_CON14;
		break;
	case SAMPLE_ASRC_PCM_OUT:
		addrCON0 = AFE_ASRCPCMO_NEW_CON0;
		addrCON1 = AFE_ASRCPCMO_NEW_CON1;
		addrCON4 = AFE_ASRCPCMO_NEW_CON4;
		addrCON6 = AFE_ASRCPCMO_NEW_CON6;
		addrCON7 = AFE_ASRCPCMO_NEW_CON7;
		addrCON10 = AFE_ASRCPCMO_NEW_CON10;
		addrCON11 = AFE_ASRCPCMO_NEW_CON11;
		addrCON13 = AFE_ASRCPCMO_NEW_CON13;
		addrCON14 = AFE_ASRCPCMO_NEW_CON14;
		break;
	default:
		pr_err("error: invalid afe_sample_asrc_tx_id\n");
		return -EINVAL;
	}
	/* CON0 setting */
	val = (config->o16bit << 19)
	      | (config->mono << 16)
	      | (0x0 << 14)
	      | (0x3 << 12);
	msk = O16BIT_MASK | IS_MONO_MASK | (0x3 << 14)
	      | (0x3 << 12);
	afe_msk_write(addrCON0, val, msk);
	coef = get_iir_coef(config->input_fs, config->output_fs);
	pr_err("%s() input_fs = %d, output_fs = %d\n ", __func__, config->input_fs, config->output_fs);
	if (coef) {
		size_t i;
		u32 iir_stage;
		afe_msk_write(addrCON0, 0x1 << 1, 0x1 << 1);	/* CPU control IIR coeff SRAM */
		afe_write(addrCON11, 0x0);	/* set to 0, IIR coeff SRAM addr */
		for (i = 0; i < TBL_SZ_MEMASRC_IIR_COEF; ++i)
			afe_write(addrCON10, coef[i]);
		afe_msk_write(addrCON0, 0x0 << 1, 0x1 << 1);	/* disable IIR coeff SRAM access */
		//iir_stage = (coef == IIR_COEF_384_TO_352) ? IIR_STAGE_7 : IIR_STAGE_8;
		afe_msk_write(addrCON0, CLR_IIR_HISTORY | IIR_EN | IIR_STAGE_8,
			      CLR_IIR_HISTORY_MASK | IIR_EN_MASK | IIR_STAGE_MASK);
	} else {
		afe_msk_write(addrCON0, IIR_DIS, IIR_EN_MASK);
	}

	int clk45m = ((config->input_fs & 0x10) && 0x1);
	pr_debug("%s() clk45m = %d\n ", __func__, clk45m);
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	spin_lock_irqsave(&lock, flags);
	switch (id) {
	case SAMPLE_ASRC_O1:
		afe_msk_write(PWR1_ASM_CON1, clk45m << 8, I2S_OUT1_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_O2:
		afe_msk_write(PWR1_ASM_CON1, clk45m << 11, I2S_OUT2_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_O3:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 14, I2S_OUT3_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_O4:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 17, I2S_OUT4_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_O5:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 20, I2S_OUT5_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_O6:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 23, I2S_OUT6_ASRC_CALI_CK_SEL_MASK);
		break;
	default:
		break;
	}
	spin_unlock_irqrestore(&lock, flags);

	/* CON1 setting (input period) */
	val = PeriodPalette(config->input_fs, clk45m);
	afe_msk_write(addrCON1, val, 0x00FFFFFF);
	/* CON4 setting (output period) (controled by HW if tracking) */
	val = PeriodPalette(config->output_fs, clk45m);
	afe_msk_write(addrCON4, val, 0x00FFFFFF);
	/* CON13 setting */
	val = AutoRstThHi(config->output_fs, clk45m);
	afe_write(addrCON13, val);
	/* CON14 setting */
	val = AutoRstThLo(config->output_fs, clk45m);
	afe_write(addrCON14, val);
	/* CON7 setting */
	val = clk45m ? 0x3720 : 0x3C00;
	afe_write(addrCON7, val);

	if (config->tracking && config->slave) {
		/* CON6 setting */
		afe_write(addrCON6, 0x003F8886);
		/* firstly CALI_EN, then AUTO_TUNE_FREQ2 */
		afe_msk_write(addrCON6, 0x1 << 0, 0x1 << 0);
		afe_msk_write(addrCON6, 0x1 << 3 | 0x1 << 12, 0x1 << 3 | 0x1 << 12);
	} else if (config->tracking && !config->slave) {
		/* CON6 setting */
		afe_write(addrCON6, 0x003F8986);
		/* firstly CALI_EN, then AUTO_TUNE_FREQ2 */
		afe_msk_write(addrCON6, 0x1 << 0, 0x1 << 0);
		afe_msk_write(addrCON6, 0x1 << 3 | 0x1 << 12, 0x1 << 3 | 0x1 << 12);
	} else {
		/* CON6 setting */
		afe_write(addrCON6, 0x0);
	}
	return 0;
}

int afe_sample_asrc_tx_enable(enum afe_sample_asrc_tx_id id, int en)
{
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	static int status[SAMPLE_ASRC_OUT_NUM];
	u32 addrCON0;
	static u32 addrCON0s[] = {
		AFE_ASRCO1_NEW_CON0, AFE_ASRCO2_NEW_CON0, AFE_ASRCO3_NEW_CON0, AFE_ASRCO4_NEW_CON0,
		AFE_ASRCO5_NEW_CON0, AFE_ASRCO6_NEW_CON0, AFE_ASRCPCMO_NEW_CON0
	};
	if (id >= SAMPLE_ASRC_OUT_NUM)
		return -EINVAL;
	addrCON0 = addrCON0s[id];
	spin_lock_irqsave(&lock, flags);
	if (en) {
		if (status[id] == 0) {
			afe_msk_write(addrCON0, (0x1 << 4), (0x1 << 4));	/* clear */
			afe_msk_write(addrCON0, (0x1 << 4) | (0x1 << 0), (0x1 << 4) | ASM_ON_MASK);	/* clear and ON */
		}
		++status[id];
	} else {
		if (status[id] > 0 && --status[id] == 0) {
			afe_msk_write(addrCON0, (0x0 << 0), ASM_ON_MASK);	/* OFF */
		}
	}
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

int afe_sample_asrc_rx_configurate(enum afe_sample_asrc_rx_id id,
				   const struct afe_sample_asrc_config *config)
{
	u32 addrCON0, addrCON2, addrCON3, addrCON6, addrCON7, addrCON10, addrCON11, addrCON13,
	    addrCON14;
	u32 val, msk;
	const u32 *coef;
	switch (id) {
	case SAMPLE_ASRC_I1:
		addrCON0 = AFE_ASRC_NEW_CON0;
		addrCON2 = AFE_ASRC_NEW_CON2;
		addrCON3 = AFE_ASRC_NEW_CON3;
		addrCON6 = AFE_ASRC_NEW_CON6;
		addrCON7 = AFE_ASRC_NEW_CON7;
		addrCON10 = AFE_ASRC_NEW_CON10;
		addrCON11 = AFE_ASRC_NEW_CON11;
		addrCON13 = AFE_ASRC_NEW_CON13;
		addrCON14 = AFE_ASRC_NEW_CON14;
		break;
	case SAMPLE_ASRC_I2:
		addrCON0 = AFE_ASRCI2_NEW_CON0;
		addrCON2 = AFE_ASRCI2_NEW_CON2;
		addrCON3 = AFE_ASRCI2_NEW_CON3;
		addrCON6 = AFE_ASRCI2_NEW_CON6;
		addrCON7 = AFE_ASRCI2_NEW_CON7;
		addrCON10 = AFE_ASRCI2_NEW_CON10;
		addrCON11 = AFE_ASRCI2_NEW_CON11;
		addrCON13 = AFE_ASRCI2_NEW_CON13;
		addrCON14 = AFE_ASRCI2_NEW_CON14;
		break;
	case SAMPLE_ASRC_I3:
		addrCON0 = AFE_ASRCI3_NEW_CON0;
		addrCON2 = AFE_ASRCI3_NEW_CON2;
		addrCON3 = AFE_ASRCI3_NEW_CON3;
		addrCON6 = AFE_ASRCI3_NEW_CON6;
		addrCON7 = AFE_ASRCI3_NEW_CON7;
		addrCON10 = AFE_ASRCI3_NEW_CON10;
		addrCON11 = AFE_ASRCI3_NEW_CON11;
		addrCON13 = AFE_ASRCI3_NEW_CON13;
		addrCON14 = AFE_ASRCI3_NEW_CON14;
		break;
	case SAMPLE_ASRC_I4:
		addrCON0 = AFE_ASRCI4_NEW_CON0;
		addrCON2 = AFE_ASRCI4_NEW_CON2;
		addrCON3 = AFE_ASRCI4_NEW_CON3;
		addrCON6 = AFE_ASRCI4_NEW_CON6;
		addrCON7 = AFE_ASRCI4_NEW_CON7;
		addrCON10 = AFE_ASRCI4_NEW_CON10;
		addrCON11 = AFE_ASRCI4_NEW_CON11;
		addrCON13 = AFE_ASRCI4_NEW_CON13;
		addrCON14 = AFE_ASRCI4_NEW_CON14;
		break;
	case SAMPLE_ASRC_I5:
		addrCON0 = AFE_ASRCI5_NEW_CON0;
		addrCON2 = AFE_ASRCI5_NEW_CON2;
		addrCON3 = AFE_ASRCI5_NEW_CON3;
		addrCON6 = AFE_ASRCI5_NEW_CON6;
		addrCON7 = AFE_ASRCI5_NEW_CON7;
		addrCON10 = AFE_ASRCI5_NEW_CON10;
		addrCON11 = AFE_ASRCI5_NEW_CON11;
		addrCON13 = AFE_ASRCI5_NEW_CON13;
		addrCON14 = AFE_ASRCI5_NEW_CON14;
		break;
	case SAMPLE_ASRC_I6:
		addrCON0 = AFE_ASRCI6_NEW_CON0;
		addrCON2 = AFE_ASRCI6_NEW_CON2;
		addrCON3 = AFE_ASRCI6_NEW_CON3;
		addrCON6 = AFE_ASRCI6_NEW_CON6;
		addrCON7 = AFE_ASRCI6_NEW_CON7;
		addrCON10 = AFE_ASRCI6_NEW_CON10;
		addrCON11 = AFE_ASRCI6_NEW_CON11;
		addrCON13 = AFE_ASRCI6_NEW_CON13;
		addrCON14 = AFE_ASRCI6_NEW_CON14;
		break;
	case SAMPLE_ASRC_PCM_IN:
		addrCON0 = AFE_ASRCPCMI_NEW_CON0;
		addrCON2 = AFE_ASRCPCMI_NEW_CON2;
		addrCON3 = AFE_ASRCPCMI_NEW_CON3;
		addrCON6 = AFE_ASRCPCMI_NEW_CON6;
		addrCON7 = AFE_ASRCPCMI_NEW_CON7;
		addrCON10 = AFE_ASRCPCMI_NEW_CON10;
		addrCON11 = AFE_ASRCPCMI_NEW_CON11;
		addrCON13 = AFE_ASRCPCMI_NEW_CON13;
		addrCON14 = AFE_ASRCPCMI_NEW_CON14;
		break;
	default:
		pr_err("error: invalid SAMPLE_ASRC_RX_ID\n");
		return -EINVAL;
	}
	/* CON0 setting */
	val = (config->o16bit << 19)
	      | (config->mono << 16)
	      | (0x1 << 14)
	      | (0x2 << 12);
	msk = O16BIT_MASK | IS_MONO_MASK | (0x3 << 14)
	      | (0x3 << 12);
	afe_msk_write(addrCON0, val, msk);
	coef = get_iir_coef(config->input_fs, config->output_fs);
	if (coef) {
		size_t i;
		u32 iir_stage;
		afe_msk_write(addrCON0, 0x1 << 1, 0x1 << 1);	/* CPU control IIR coeff SRAM */
		afe_write(addrCON11, 0x0);	/* set to 0, IIR coeff SRAM addr */
		for (i = 0; i < TBL_SZ_MEMASRC_IIR_COEF; ++i)
			afe_write(addrCON10, coef[i]);
		afe_msk_write(addrCON0, 0x0 << 1, 0x1 << 1);	/* disable IIR coeff SRAM access */
		//		iir_stage = (coef == IIR_COEF_384_TO_352) ? IIR_STAGE_7 : IIR_STAGE_8;
		afe_msk_write(addrCON0, CLR_IIR_HISTORY | IIR_EN | IIR_STAGE_8,
			      CLR_IIR_HISTORY_MASK | IIR_EN_MASK | IIR_STAGE_MASK);
	} else {
		afe_msk_write(addrCON0, IIR_DIS, IIR_EN_MASK);
	}

	int clk45m = ((config->output_fs & 0x10) && 0x1);
	pr_debug("%s() clk45m = %d\n ", __func__, clk45m);
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	spin_lock_irqsave(&lock, flags);
	switch (id) {
	case SAMPLE_ASRC_I1:
		afe_msk_write(PWR1_ASM_CON1, clk45m << 2, I2S_IN1_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_I2:
		afe_msk_write(PWR1_ASM_CON1, clk45m << 5, I2S_IN2_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_I3:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 2, I2S_IN3_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_I4:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 5, I2S_IN4_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_I5:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 8, I2S_IN5_ASRC_CALI_CK_SEL_MASK);
		break;
	case SAMPLE_ASRC_I6:
		afe_msk_write(PWR2_ASM_CON1, clk45m << 11, I2S_IN6_ASRC_CALI_CK_SEL_MASK);
		break;
	default:
		break;
	}
	spin_unlock_irqrestore(&lock, flags);
	/* CON3 setting (input fs) (controled by HW if tracking) */
	val = FrequencyPalette(config->input_fs);
	afe_msk_write(addrCON3, val, 0x00FFFFFF);
	/* CON2 setting (output fs) (fixed) */
	val = FrequencyPalette(config->output_fs);
	afe_msk_write(addrCON2, val, 0x00FFFFFF);
	/* CON13 setting */
	val = AutoRstThHi(config->input_fs, clk45m);
	afe_write(addrCON13, val);
	/* CON14 setting */
	val = AutoRstThLo(config->input_fs, clk45m);
	afe_write(addrCON14, val);
	/* CON7 setting */
	val = clk45m ? 0x3720 : 0x3C00;
	afe_write(addrCON7, val);

	if (config->tracking && config->slave) {
		/* CON6 setting */
		afe_write(addrCON6, 0x003F8886);
		/* firstly CALI_EN, then AUTO_TUNE_FREQ2 */
		afe_msk_write(addrCON6, 0x1 << 0, 0x1 << 0);
		afe_msk_write(addrCON6, 0x1 << 3 | 0x1 << 12, 0x1 << 3 | 0x1 << 12);
	} else if (config->tracking && !config->slave) {
		/* CON6 setting */
		afe_write(addrCON6, 0x003F8986);
		/* firstly CALI_EN, then AUTO_TUNE_FREQ2 */
		afe_msk_write(addrCON6, 0x1 << 0, 0x1 << 0);
		afe_msk_write(addrCON6, 0x1 << 3 | 0x1 << 12, 0x1 << 3 | 0x1 << 12);
	} else {
		/* CON6 setting */
		afe_write(addrCON6, 0x0);
	}
	return 0;
}

int afe_sample_asrc_rx_enable(enum afe_sample_asrc_rx_id id, int en)
{
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	static int status[SAMPLE_ASRC_IN_NUM];
	u32 addrCON0;
	static u32 addrCON0s[] = {
		AFE_ASRC_NEW_CON0, AFE_ASRCI2_NEW_CON0, AFE_ASRCI3_NEW_CON0, AFE_ASRCI4_NEW_CON0,
		AFE_ASRCI5_NEW_CON0, AFE_ASRCI6_NEW_CON0, AFE_ASRCPCMI_NEW_CON0
	};
	if (id >= SAMPLE_ASRC_IN_NUM)
		return -EINVAL;
	addrCON0 = addrCON0s[id];
	spin_lock_irqsave(&lock, flags);
	if (en) {
		if (status[id] == 0) {
			afe_msk_write(addrCON0, (0x1 << 4), (0x1 << 4));	/* clear */
			afe_msk_write(addrCON0, (0x1 << 4) | (0x1 << 0), (0x1 << 4) | ASM_ON_MASK);	/* clear and ON */
		}
		++status[id];
	} else {
		if (status[id] > 0 && --status[id] == 0) {
			afe_msk_write(addrCON0, (0x0 << 0), ASM_ON_MASK);	/* OFF */
		}
	}
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}


/******************** dsdenc ********************/

int afe_power_on_dsdenc(int on)
{
	const int off = !on;
	afe_msk_write(PWR2_TOP_CON, off << PDN_DSD_ENC_POS, PDN_DSD_ENC_MASK);
	return 0;
}

#define DSD_44K_DOMAIN 1
int afe_dsdenc_configurate(enum afe_dsdenc_mode mode)
{
	switch (mode) {
	case DSD128_TO_DSD128:
		afe_write(DSD_ENC_CON1, 0x8000);
		afe_write(DSD_ENC_CON2, 0x0);
#if DSD_44K_DOMAIN
		afe_write(DSD_ENC_CON0, 0x30A00);
#else
		afe_write(DSD_ENC_CON0, 0x10a00);
#endif
		break;
	case DSD128_TO_DSD128_LONGEST:
		afe_write(DSD_ENC_CON1, 0x1000);
		afe_write(DSD_ENC_CON2, 0x4000);
#if DSD_44K_DOMAIN
		afe_write(DSD_ENC_CON0, 0x30A00);
#else
		afe_write(DSD_ENC_CON0, 0x10a00);
#endif
		break;
	case DSD64_TO_DSD128:
		afe_write(DSD_ENC_CON1, 0x8000);
		afe_write(DSD_ENC_CON2, 0x0);
#if DSD_44K_DOMAIN
		afe_write(DSD_ENC_CON0, 0x30800);
#else
		afe_write(DSD_ENC_CON0, 0x10800);
#endif
		break;
	case DSD64_TO_DSD64:
		afe_write(DSD_ENC_CON1, 0x0);
		afe_write(DSD_ENC_CON2, 0x8000);
#if DSD_44K_DOMAIN
		afe_write(DSD_ENC_CON0, 0x70A0C);
#else
		afe_write(DSD_ENC_CON0, 0x50a0c);
#endif
		break;
	case PCM8_TO_DSD128:
		afe_write(DSD_ENC_CON1, 0x8000);
		afe_write(DSD_ENC_CON2, 0x0);
#if DSD_44K_DOMAIN
		afe_write(DSD_ENC_CON0, 0x20000);
#else
		afe_write(DSD_ENC_CON0, 0x0);
#endif
		break;
	case PCM8_TO_DSD64:
		afe_write(DSD_ENC_CON1, 0x0);
		afe_write(DSD_ENC_CON2, 0x8000);
#if DSD_44K_DOMAIN
		afe_write(DSD_ENC_CON0, 0x6000C);
#else
		afe_write(DSD_ENC_CON0, 0x4000c);
#endif
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

int afe_dsdenc_enable(int en)
{
	en = !!en;
	afe_msk_write(DSD_ENC_CON0, en << 31, 0x1 << 31);
	return 0;
}


/******************** merge interface ********************/

int afe_daibt_configurate(struct afe_daibt_config *config)
{
	u32 val, msk;
	val = (config->daibt_c << C_POS)
	      | (config->daibt_ready << DATA_RDY_POS)
	      | (config->daibt_mode << DAIBT_MODE_POS)
	      | (config->afe_daibt_input << USE_MRGIF_INPUT_POS);
	msk = C_MASK | DATA_RDY_MASK | DAIBT_MODE_MASK | USE_MRGIF_INPUT_MASK;
	afe_msk_write(AFE_DAIBT_CON0, val, msk);
	afe_write(AFE_BT_SECURITY0, 0x235000);
	afe_write(AFE_BT_SECURITY1, 0x5);
	return 0;
}

int afe_daibt_set_output_fs(enum afe_daibt_output_fs outputfs)
{
	if ((DAIBT_OUTPUT_FS_8K != outputfs) && (DAIBT_OUTPUT_FS_16K != outputfs))
		return -EINVAL;
	afe_msk_write(AFE_DAIBT_CON0, outputfs << DAIBT_MODE_POS, DAIBT_MODE_MASK);
	return 0;
}

void afe_daibt_set_enable(int en)
{
	en = !!en;
	afe_msk_write(AFE_DAIBT_CON0, en << DAIBT_ON_POS, DAIBT_ON_MASK);
}

void afe_merge_set_sync_dly(uint mrgsyncdly)
{
	mrgsyncdly &= 0xF;
	afe_msk_write(AFE_MRGIF_CON, mrgsyncdly << MRG_SYNC_DLY_POS, MRG_SYNC_DLY_MASK);
}

void afe_merge_set_clk_edge_dly(uint clkedgedly)
{
	clkedgedly &= 0x3;
	afe_msk_write(AFE_MRGIF_CON, clkedgedly << MRG_CLK_EDGE_DLY_POS, MRG_CLK_EDGE_DLY_MASK);
}

void afe_merge_set_clk_dly(uint clkdly)
{
	clkdly &= 0x3;
	afe_msk_write(AFE_MRGIF_CON, clkdly << MRG_CLK_DLY_POS, MRG_CLK_DLY_MASK);
}

void afe_merge_i2s_set_mode(enum afe_mrg_i2s_mode i2smode)
{
	afe_msk_write(AFE_MRGIF_CON, i2smode << MRGIF_I2S_MODE_POS, MRGIF_I2S_MODE_MASK);
}

void afe_merge_i2s_enable(int on)
{
	on = !!on;
	afe_msk_write(AFE_MRGIF_CON, on << MRGIF_I2S_EN_POS, MRGIF_I2S_EN_MASK);
}

void afe_merge_i2s_clk_invert(int on)
{
	/* 0:invert,1:non-invert */
	on = !!on;
	afe_msk_write(AFE_MRGIF_CON, on << MRG_CLK_NO_INV_POS, MRG_CLK_NO_INV_MASK);
}

void afe_merge_set_enable(int on)
{
	on = !!on;
	afe_msk_write(AFE_MRGIF_CON, (on << MRGIF_EN_POS), MRGIF_EN_MASK);
}

void afe_i26_pcm_rx_sel_pcmrx(int on)
{
	on = !!on;
	afe_msk_write(AFE_CONN35, on << 31, I26_PCM_RX_SEL_MASK);
}

void afe_o31_pcm_tx_sel_pcmtx(int on)
{
	on = !!on;
	afe_msk_write(AFE_CONN35, on << 30, O31_PCM_TX_SEL_MASK);
}

/******************** pcm interface ********************/

int afe_power_on_btpcm(int on)
{
	const int off = !on;
	afe_msk_write(AUDIO_TOP_CON4, off << 24, PDN_PCMIF);
	return 0;
}

int afe_power_on_mrg(int on)
{
	const int off = !on;
	afe_msk_write(AUDIO_TOP_CON4, off << 25, PDN_MRGIF);
	return 0;
}

int afe_power_on_intdir(int on)
{
	const int off = !on;
	afe_msk_write(AUDIO_TOP_CON4, off << 20, PND_INTDIR);
	return 0;
}

int afe_btpcm_configurate(const struct afe_btpcm_config *config)
{
	u32 val, msk;
	val = (config->fmt << PCM_FMT_POS)
	      | (config->mode << PCM_MODE_POS)
	      | (config->slave << PCM_SLAVE_POS)
	      | (0x0 << BYP_ASRC_POS)
	      | (0x1 << SYNC_TYPE_POS)
	      | (0x1F << SYNC_LENGTH_POS)
	      | (config->extloopback << EXT_MODEM_POS)
	      | (config->wlen << PCM_WLEN_POS);
	msk = PCM_FMT_MASK
	      | PCM_MODE_MASK
	      | PCM_SLAVE_MASK
	      | BYP_ASRC_MASK | SYNC_TYPE_MASK | SYNC_LENGTH_MASK | EXT_MODEM_MASK | PCM_WLEN_MASK;
	afe_msk_write(PCM_INTF_CON1, val, msk);
	return 0;
}

int afe_btpcm_enable(int en)
{
	en = !!en;
	afe_msk_write(PCM_INTF_CON1, en << PCM_EN_POS, PCM_EN_MASK);
	return 0;
}


/******************** dmic ********************/

int afe_power_on_dmic(enum afe_dmic_id id, int on)
{
	const int off = !on;
	pr_debug("%s() for dmic%d\n", __func__, (id + 1));
	afe_msk_write(PWR2_TOP_CON, off << (PDN_DMIC1_POS + id), (PDN_DMIC1_MASK << id));
	return 0;
}

int afe_dmic_configurate(enum afe_dmic_id id, const struct afe_dmic_config *config)
{
	u32 addr;
	u32 val, msk;
	enum afe_sampling_rate mode;
	if (id >= AFE_DMIC_NUM)
		return -EINVAL;
	mode = config->voice_mode;
	addr = DMIC_TOP_CON - (id * 0x150);
	val = (1 << DMIC_TIMING_ON_POS)
	      | (config->iir_on << DMIC_IIR_ON_POS)
	      | (config->iir_mode << DMIC_IIR_MODE_POS);
	switch (mode) {
	case FS_8000HZ:
		break;
	case FS_16000HZ:
		val |= (1 << DMIC_VOICE_MODE_POS);
		break;
	case FS_32000HZ:
		val |= (2 << DMIC_VOICE_MODE_POS);
		break;
	case FS_48000HZ:
		val |= (3 << DMIC_VOICE_MODE_POS);
		break;
	case FS_44100HZ:
		val |= ((3 << DMIC_VOICE_MODE_POS) | (1 << DMIC_DMSEL_POS));
		break;
	default:
		return -EINVAL;
	}
	msk = DMIC_TIMING_ON_MASK
	      | DMIC_IIR_ON_MASK | DMIC_IIR_MODE_MASK | DMIC_VOICE_MODE_MASK | DMIC_DMSEL_MASK;
	afe_msk_write(addr, val, msk);
	return 0;
}

int afe_dmic_enable(enum afe_dmic_id id, int en)
{
	pr_debug("%s() for dmic%d\n", __func__, (id + 1));
	en = !!en;
	afe_msk_write(DMIC_TOP_CON - (id * 0x150), en << DMIC_CIC_ON_POS, 0x1 << DMIC_CIC_ON_POS);
	pr_debug("%s() reg value after: 0x%08x\n", __func__, afe_read(DMIC_TOP_CON - (id * 0x150)));
	return 0;
}


/********************* memory asrc *********************/

int afe_power_on_mem_asrc(enum afe_mem_asrc_id id, int on)
{
	int pos;
	unsigned long flags;
	static DEFINE_SPINLOCK(lock);
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return -EINVAL;
	}
	spin_lock_irqsave(&lock,flags);
	if (on) {
		/* afe_msk_write(0x100000d0, 0x3 << 0, 0x3 << 0);  test */
#if 0
		/* asrc_ck select asm_h_ck(208M) */
		afe_msk_write(CLK_CFG_0, 0x5 << 0, 0x7 << 0);
#else
		/* asrc_ck select asm_h_ck(270M) */
#endif
		pos = id * 3;
		afe_msk_write(PWR2_ASM_CON2, 0x2 << pos, 0x3 << pos);

		pos = PDN_MEM_ASRC1_POS + id;
		afe_clear_bit(PWR2_TOP_CON, pos);
		afe_clear_bit(PWR2_TOP_CON, 16);
		/* force reset */
		pos = MEM_ASRC_1_RESET_POS + id;
		afe_set_bit(PWR2_ASM_CON2, pos);
		afe_clear_bit(PWR2_ASM_CON2, pos);
	} else {
		pos = PDN_MEM_ASRC1_POS + id;
		afe_set_bit(PWR2_TOP_CON, pos);
	}
	spin_unlock_irqrestore(&lock,flags);
	return 0;
}

static const unsigned int asrc_irq[MEM_ASRC_NUM] = {
	165, 166, 167, 200, 201
};

int afe_mem_asrc_register_irq(enum afe_mem_asrc_id id, irq_handler_t isr, const char *name, void *dev)
{
	int ret;
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid id %u\n", __func__, id);
		return -EINVAL;
	}
	ret = request_irq(asrc_irq[id], isr, IRQF_TRIGGER_LOW, name, dev);
	if (ret)
		pr_err("%s() can't register ISR for mem asrc[%u] (ret=%i)\n", __func__, id, ret);
	return ret;
}

int afe_mem_asrc_unregister_irq(enum afe_mem_asrc_id id, void *dev)
{
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid id %u\n", __func__, id);
		return -EINVAL;
	}
	free_irq(asrc_irq[id], dev);
	return 0;
}

u32 afe_mem_asrc_irq_status(enum afe_mem_asrc_id id)
{
	u32 addr = REG_ASRC_IFR + id * 0x100;
	return afe_read(addr);
}

void afe_mem_asrc_irq_clear(enum afe_mem_asrc_id id, u32 status)
{
	u32 addr = REG_ASRC_IFR + id * 0x100;
	afe_write(addr, status);
}

int afe_mem_asrc_irq_enable(enum afe_mem_asrc_id id, u32 interrupts, int en)
{
	/*
	 * This spinlock can prevent race condition
	 * when enabling(disabling) of IBUF_EMPTY_INT and enabling(disabling) of OBUF_OV_INT
	 * are in two different threads.
	 */
	static DEFINE_SPINLOCK(lock);
	unsigned long flags;

	u32 addr = REG_ASRC_IER + id * 0x100;
	u32 val = en ? interrupts : 0;

	spin_lock_irqsave(&lock, flags);
	afe_msk_write(addr, val, interrupts);
	spin_unlock_irqrestore(&lock, flags);

	return 0;
}

int afe_mem_asrc_irq_is_enabled(enum afe_mem_asrc_id id, u32 interrupt)
{
	u32 addr = REG_ASRC_IER + id * 0x100;
	return (afe_read(addr) & interrupt) ? 1 : 0;
}

static enum afe_sampling_rate freq_to_fs(u32 freq)
{
	if (freq < (0x049800 + 0x050000) / 2)
		return FS_7350HZ;	/* 0x049800 */
	else if (freq < (0x050000 + 0x06E400) / 2)
		return FS_8000HZ;	/* 0x050000 */
	else if (freq < (0x06E400 + 0x078000) / 2)
		return FS_11025HZ;	/* 0x06E400 */
	else if (freq < (0x078000 + 0x093000) / 2)
		return FS_12000HZ;	/* 0x078000 */
	else if (freq < (0x093000 + 0x0A0000) / 2)
		return FS_14700HZ;	/* 0x093000 */
	else if (freq < (0x0A0000 + 0x0DC800) / 2)
		return FS_16000HZ;	/* 0x0A0000 */
	else if (freq < (0x0DC800 + 0x0F0000) / 2)
		return FS_22050HZ;	/* 0x0DC800 */
	else if (freq < (0x0F0000 + 0x126000) / 2)
		return FS_24000HZ;	/* 0x0F0000 */
	else if (freq < (0x126000 + 0x140000) / 2)
		return FS_29400HZ;	/* 0x126000 */
	else if (freq < (0x140000 + 0x1B9000) / 2)
		return FS_32000HZ;	/* 0x140000 */
	else if (freq < (0x1B9000 + 0x1E0000) / 2)
		return FS_44100HZ;	/* 0x1B9000 */
	else if (freq < (0x1E0000 + 0x372000) / 2)
		return FS_48000HZ;	/* 0x1E0000 */
	else if (freq < (0x372000 + 0x3C0000) / 2)
		return FS_88200HZ;	/* 0x372000 */
	else if (freq < (0x3C0000 + 0x6E4000) / 2)
		return FS_96000HZ;	/* 0x3C0000 */
	else if (freq < (0x6E4000 + 0x780000) / 2)
		return FS_176400HZ;	/* 0x6E4000 */
	else if (freq < (0x780000 + 0xDC8000) / 2)
		return FS_192000HZ;	/* 0x780000 */
	else if (freq < (0xDC8000 + 0xF00000) / 2)
		return FS_352800HZ;	/* 0xDC8000 */
	else
		return FS_384000HZ;	/* 0xF00000 */
}

int afe_mem_asrc_configurate(enum afe_mem_asrc_id id, const struct afe_mem_asrc_config *config)
{
	u32 addr_offset;
	const u32 *coef;
	enum afe_sampling_rate input_fs, output_fs;
	if (!config) {
		pr_err("%s() error: invalid config parameter\n", __func__);
		return -EINVAL;
	}
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return -EINVAL;
	}
	if (config->input_buffer.base & 0xF) {
		pr_err("%s() error: input_buffer.base(0x%08x) is not 16 byte align\n",
		       __func__, config->input_buffer.base);
		return -EINVAL;
	}
	if (config->input_buffer.size & 0xF) {
		pr_err("%s() error: input_buffer.size(0x%08x) is not 16 byte align\n",
		       __func__, config->input_buffer.base);
		return -EINVAL;
	}
	if (config->input_buffer.size < 64 || config->input_buffer.size > 0xffff0) {
		pr_err("%s() error: input_buffer.size(0x%08x) is too small or too large\n",
		       __func__, config->input_buffer.size);
		return -EINVAL;
	}
	if (config->output_buffer.base & 0xF) {
		pr_err("%s() error: output_buffer.base(0x%08x) is not 16 byte align\n",
		       __func__, config->output_buffer.base);
		return -EINVAL;
	}
	if (config->output_buffer.size & 0xF) {
		pr_err("%s() error: output_buffer.size(0x%08x) is not 16 byte align\n",
		       __func__, config->output_buffer.base);
		return -EINVAL;
	}
	if (config->output_buffer.size < 64 || config->output_buffer.size > 0xffff0) {
		pr_err("%s() error: output_buffer.size(0x%08x) is too small or too large\n",
		       __func__, config->output_buffer.size);
		return -EINVAL;
	}
	input_fs = freq_to_fs(config->input_buffer.freq);
	output_fs = freq_to_fs(config->output_buffer.freq);
	pr_debug("%s() config->input_buffer.freq=0x%08x(%u)\n", __func__, config->input_buffer.freq, input_fs);
	pr_debug("%s() config->output_buffer.freq=0x%08x(%u)\n", __func__, config->output_buffer.freq, output_fs);
	addr_offset = id * 0x100;
	/* check whether mem-asrc is running */
	if (afe_read_bits(REG_ASRC_GEN_CONF + addr_offset, POS_ASRC_BUSY, 1) == 1) {
		pr_err("%s() error: asrc[%d] is running\n", __func__, id);
		return -EBUSY;
	}
	/* when there is only 1 block data left in the input buffer, issue interrupt */
	/* times of 512bit. */
	afe_write_bits(REG_ASRC_IBUF_INTR_CNT0 + addr_offset, 0xFF, POS_CH01_IBUF_INTR_CNT, 8);
	/* when there is only 1 block space in the output buffer, issue interrupt */
	/* times of 512bit. 0xFF means if more than 16kB, send interrupt */
	afe_write_bits(REG_ASRC_OBUF_INTR_CNT0 + addr_offset, 0xFF, POS_CH01_OBUF_INTR_CNT, 8);
	/* enable interrupt */
	afe_mem_asrc_irq_enable(id,
				IBUF_EMPTY_INT
#if IBUF_AMOUNT_NOTIFY
				| IBUF_AMOUNT_INT
#endif
				| OBUF_OV_INT
#if OBUF_AMOUNT_NOTIFY
				| OBUF_AMOUNT_INT
#endif
				, 1);
	/* clear all interrupt flag */
	afe_mem_asrc_irq_clear(id, IBUF_EMPTY_INT | OBUF_OV_INT | IBUF_AMOUNT_INT | OBUF_AMOUNT_INT);
	/* iir coeffient setting for down-sample */
	coef = get_iir_coef(input_fs, output_fs);
	if (coef) {
		int i;
		/* turn on IIR coef setting path */
		afe_set_bit(REG_ASRC_GEN_CONF + addr_offset, POS_DSP_CTRL_COEFF_SRAM);
		/* Load Coef */
		afe_write_bits(REG_ASRC_IIR_CRAM_ADDR + addr_offset, 0, POS_ASRC_IIR_CRAM_ADDR, 32);
		for (i = 0; i < TBL_SZ_MEMASRC_IIR_COEF; ++i)
			afe_write(REG_ASRC_IIR_CRAM_DATA + addr_offset, coef[i]);
		afe_write_bits(REG_ASRC_IIR_CRAM_ADDR + addr_offset, 0, POS_ASRC_IIR_CRAM_ADDR, 32);
		/* turn off IIR coe setting path */
		afe_clear_bit(REG_ASRC_GEN_CONF + addr_offset, POS_DSP_CTRL_COEFF_SRAM);
		afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 7, POS_IIR_STAGE, 3);	/* set IIR_stage-1 */
		afe_set_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_IIR_EN);
		afe_set_bit(REG_ASRC_GEN_CONF + addr_offset, POS_CH_CLEAR);
		afe_set_bit(REG_ASRC_GEN_CONF + addr_offset, POS_CH_EN);
	} else
		afe_clear_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_IIR_EN);
	pr_debug("%s() config->input_buffer.base=0x%08x\n", __func__, config->input_buffer.base);
	pr_debug("%s() config->input_buffer.size=0x%08x\n", __func__, config->input_buffer.size);
	/* set input buffer's base and size */
	afe_write(REG_ASRC_IBUF_SADR + addr_offset, config->input_buffer.base);
	afe_write_bits(REG_ASRC_IBUF_SIZE + addr_offset, config->input_buffer.size,
		       POS_CH_IBUF_SIZE, 20);
	pr_debug("%s() config->output_buffer.base=0x%08x\n", __func__, config->output_buffer.base);
	pr_debug("%s() config->output_buffer.size=0x%08x\n", __func__, config->output_buffer.size);
	/* set input buffer's rp and wp */
	afe_write(REG_ASRC_CH01_IBUF_RDPNT + addr_offset, config->input_buffer.base);
#if IBUF_AMOUNT_NOTIFY
	afe_write(REG_ASRC_CH01_IBUF_WRPNT + addr_offset, config->input_buffer.base + config->input_buffer.size - 16);
#else
	afe_write(REG_ASRC_CH01_IBUF_WRPNT + addr_offset, config->input_buffer.base);
#endif
	/* set output buffer's base and size */
	afe_write(REG_ASRC_OBUF_SADR + addr_offset, config->output_buffer.base);
	afe_write_bits(REG_ASRC_OBUF_SIZE + addr_offset, config->output_buffer.size,
		       POS_CH_OBUF_SIZE, 20);
	/* set output buffer's rp and wp */
	afe_write(REG_ASRC_CH01_OBUF_WRPNT + addr_offset, config->output_buffer.base);
	afe_write(REG_ASRC_CH01_OBUF_RDPNT + addr_offset,
		  config->output_buffer.base + config->output_buffer.size - 16);
	if (16 == config->input_buffer.bitwidth)
		afe_set_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_IBIT_WIDTH);	/* 16bit */
	else
		afe_clear_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_IBIT_WIDTH);/* 32bit */
	if (16 == config->output_buffer.bitwidth)
		afe_set_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_OBIT_WIDTH);	/* 16bit */
	else
		afe_clear_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_OBIT_WIDTH);/* 32bit */
	if (config->stereo)
		afe_clear_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_MONO);
	else
		afe_set_bit(REG_ASRC_CH01_CNFG + addr_offset, POS_MONO);
	afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 0x8, POS_CLAC_AMOUNT, 8);
	{
		u32 o_fs = fs_integer(output_fs);
		u32 i_fs = fs_integer(input_fs);
		u32 val = o_fs / i_fs + ((o_fs % i_fs) ? 1 : 0);
		pr_debug("%s() i_fs=%u, o_fs=%u, val=%u\n", __func__, i_fs, o_fs, val);
		afe_write_bits(REG_ASRC_MAX_OUT_PER_IN0 + addr_offset, /*val*/0, POS_CH01_MAX_OUT_PER_IN0, 4);
	}
	if (config->tracking_mode != MEM_ASRC_NO_TRACKING) {
#if 0				/* internal test only */
		u32 u4I2sTestFs =
			(MEM_ASRC_TRACKING_TX ==
			 config->tracking_mode) ? config->input_buffer.fs : config->output_buffer.fs;
		/* Check Freq Cali status */
		if (0 !=
		    afe_read_bits(REG_ASRC_FREQ_CALI_CTRL + addr_offset, POS_FREQ_CALC_BUSY, 1))
			pr_debug("[vAudMemAsrcConfig] Warning! Freq Calibration is busy!\n");
		if (0 != afe_read_bits(REG_ASRC_FREQ_CALI_CTRL + addr_offset, POS_CALI_EN, 1)) {
			pr_debug
			("[vAudMemAsrcConfig] Warning! Freq Calibration is already enabled!\n");
		}
		pr_debug("[vAudMemAsrcConfig] Tracing mode: %s!\n",
			 (MEM_ASRC_TRACKING_TX ==
			  config->tracking_mode) ? "Tracing Tx" : "Tracing Rx");
		/* select i2sin1 slave lrck */
		afe_write_bits(MASM_TRAC_CON1, 1, (POS_MASRC1_CALC_LRCK_SEL + 3 * id), 3);
		/* freq_mode = (denominator/period_mode)*0x800000 */
		afe_write(REG_ASRC_FREQ_CALI_CYC + addr_offset, 0x3F00);
		afe_write(REG_ASRC_CALI_DENOMINATOR + addr_offset, 0x3c00);
		afe_write(REG_ASRC_FREQ_CALI_CTRL + addr_offset, 0x18D00);
		if (MEM_ASRC_TRACKING_TX == config->tracking_mode) {
			afe_clear_bit(REG_ASRC_FREQ_CALI_CTRL + addr_offset, 9);	/* Tx ->Period Mode Bit9 = 0 */
			afe_write_bits(REG_ASRC_FREQUENCY_0 + addr_offset,
				       g_u4PeriodModeVal_Dm48[config->input_buffer.fs], 0, 24);
			afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 2, POS_IFS, 2);
			afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 0, POS_OFS, 2);
		} else {
			afe_set_bit(REG_ASRC_FREQ_CALI_CTRL + addr_offset, 9);	/* Rx -> FreqMode   Bit9 = 1 */
			afe_write_bits(REG_ASRC_FREQUENCY_0 + addr_offset,
				       freq_mode_val[config->output_buffer.fs], 0, 24);
			afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 2, POS_IFS, 2);
			afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 0, POS_OFS, 2);
		}
#else
		pr_err("%s() error: don't support tracking mode\n", __func__);
		return -EINVAL;
#endif
	} else {
		afe_write_bits(REG_ASRC_FREQUENCY_0 + addr_offset, config->input_buffer.freq, 0, 24);
		afe_write_bits(REG_ASRC_FREQUENCY_1 + addr_offset, config->output_buffer.freq, 0, 24);
		afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 0, POS_IFS, 2);
		afe_write_bits(REG_ASRC_CH01_CNFG + addr_offset, 1, POS_OFS, 2);
	}
	return 0;
}

#if 0
static void afe_mem_asrc_dump_registers(enum afe_mem_asrc_id id)
{
	u32 addr_offset = id * 0x100;
	pr_debug("PWR2_TOP_CON           [0x%08x]=0x%08x\n"
		 "PWR2_ASM_CON2          [0x%08x]=0x%08x\n"
		 "REG_ASRC_GEN_CONF      [0x%08x]=0x%08x\n"
		 "REG_ASRC_IBUF_INTR_CNT0[0x%08x]=0x%08x\n"
		 "REG_ASRC_OBUF_INTR_CNT0[0x%08x]=0x%08x\n"
		 "REG_ASRC_CH01_CNFG     [0x%08x]=0x%08x\n"
		 "REG_ASRC_IBUF_SADR     [0x%08x]=0x%08x\n"
		 "REG_ASRC_IBUF_SIZE     [0x%08x]=0x%08x\n"
		 "REG_ASRC_OBUF_SADR     [0x%08x]=0x%08x\n"
		 "REG_ASRC_OBUF_SIZE     [0x%08x]=0x%08x\n"
		 "REG_ASRC_FREQUENCY_0   [0x%08x]=0x%08x\n"
		 "REG_ASRC_FREQUENCY_1   [0x%08x]=0x%08x\n"
		 "REG_ASRC_FREQUENCY_2   [0x%08x]=0x%08x\n"
		 "REG_ASRC_FREQUENCY_3   [0x%08x]=0x%08x\n", PWR2_TOP_CON, afe_read(PWR2_TOP_CON)
		 , PWR2_ASM_CON2, afe_read(PWR2_ASM_CON2)
		 , REG_ASRC_GEN_CONF + addr_offset, afe_read(REG_ASRC_GEN_CONF + addr_offset)
		 , REG_ASRC_IBUF_INTR_CNT0 + addr_offset,
		 afe_read(REG_ASRC_IBUF_INTR_CNT0 + addr_offset)
		 , REG_ASRC_OBUF_INTR_CNT0 + addr_offset,
		 afe_read(REG_ASRC_OBUF_INTR_CNT0 + addr_offset)
		 , REG_ASRC_CH01_CNFG + addr_offset, afe_read(REG_ASRC_CH01_CNFG + addr_offset)
		 , REG_ASRC_IBUF_SADR + addr_offset, afe_read(REG_ASRC_IBUF_SADR + addr_offset)
		 , REG_ASRC_IBUF_SIZE + addr_offset, afe_read(REG_ASRC_IBUF_SIZE + addr_offset)
		 , REG_ASRC_OBUF_SADR + addr_offset, afe_read(REG_ASRC_OBUF_SADR + addr_offset)
		 , REG_ASRC_OBUF_SIZE + addr_offset, afe_read(REG_ASRC_OBUF_SIZE + addr_offset)
		 , REG_ASRC_FREQUENCY_0 + addr_offset, afe_read(REG_ASRC_FREQUENCY_0 + addr_offset)
		 , REG_ASRC_FREQUENCY_1 + addr_offset, afe_read(REG_ASRC_FREQUENCY_1 + addr_offset)
		 , REG_ASRC_FREQUENCY_2 + addr_offset, afe_read(REG_ASRC_FREQUENCY_2 + addr_offset)
		 , REG_ASRC_FREQUENCY_3 + addr_offset, afe_read(REG_ASRC_FREQUENCY_3 + addr_offset)
		);
}
#endif

int afe_mem_asrc_enable(enum afe_mem_asrc_id id, int en)
{
	u32 addr;
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid id %u\n", __func__, id);
		return -EINVAL;
	}
	addr = REG_ASRC_GEN_CONF + id * 0x100;
	if (en) {
		afe_set_bit(addr, POS_CH_CLEAR);
		afe_set_bit(addr, POS_CH_EN);
		afe_set_bit(addr, POS_ASRC_EN);
#if 0
		afe_mem_asrc_dump_registers(id);
#endif
	} else {
		afe_clear_bit(addr, POS_CH_EN);
		afe_clear_bit(addr, POS_ASRC_EN);
	}
	return 0;
}

u32 afe_mem_asrc_get_ibuf_rp(enum afe_mem_asrc_id id)
{
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return 0;
	}
	return afe_read(REG_ASRC_CH01_IBUF_RDPNT + id * 0x100) & (~(u32) 0xF);
}

u32 afe_mem_asrc_get_ibuf_wp(enum afe_mem_asrc_id id)
{
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return 0;
	}
	return afe_read(REG_ASRC_CH01_IBUF_WRPNT + id * 0x100) & (~(u32) 0xF);
}

int afe_mem_asrc_set_ibuf_wp(enum afe_mem_asrc_id id, u32 p)
{
	u32 addr_offset;
	u32 base;
	u32 size;
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return -EINVAL;
	}
	addr_offset = id * 0x100;
	base = afe_read(REG_ASRC_IBUF_SADR + addr_offset);
	size = afe_read(REG_ASRC_IBUF_SIZE + addr_offset);
	if (unlikely(p < base || p >= (base + size))) {
		pr_err("%s() error: can't update input buffer's wp:0x%08x (base:0x%08x, size:0x%08x)\n",
		       __func__, p, base, size);
		return -EINVAL;
	}
	afe_write(REG_ASRC_CH01_IBUF_WRPNT + addr_offset, p);
	return 0;
}

u32 afe_mem_asrc_get_obuf_rp(enum afe_mem_asrc_id id)
{
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return 0;
	}
	return afe_read(REG_ASRC_CH01_OBUF_RDPNT + id * 0x100) & (~(u32) 0xF);
}

u32 afe_mem_asrc_get_obuf_wp(enum afe_mem_asrc_id id)
{
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return 0;
	}
	return afe_read(REG_ASRC_CH01_OBUF_WRPNT + id * 0x100) & (~(u32) 0xF);
}

int afe_mem_asrc_set_obuf_rp(enum afe_mem_asrc_id id, u32 p)
{
	u32 addr_offset;
	u32 base;
	u32 size;
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return -EINVAL;
	}
	addr_offset = id * 0x100;
	base = afe_read(REG_ASRC_OBUF_SADR + addr_offset);
	size = afe_read(REG_ASRC_OBUF_SIZE + addr_offset);
	if (unlikely(p < base || p >= (base + size))) {
		pr_err("%s() error: can't update output buffer's rp:0x%08x (base:0x%08x, size:0x%08x)\n",
		       __func__, p, base, size);
		return -EINVAL;
	}
	afe_write(REG_ASRC_CH01_OBUF_RDPNT + addr_offset, p);
	return 0;
}

int afe_mem_asrc_set_ibuf_freq(enum afe_mem_asrc_id id, u32 freq)
{
	u32 addr = REG_ASRC_FREQUENCY_0 + id * 0x100;
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return 0;
	}
	afe_write_bits(addr, freq, 0, 24);
	return 0;
}

int afe_mem_asrc_set_obuf_freq(enum afe_mem_asrc_id id, u32 freq)
{
	u32 addr = REG_ASRC_FREQUENCY_1 + id * 0x100;
	if (unlikely(id >= MEM_ASRC_NUM)) {
		pr_err("%s() error: invalid asrc[%d]\n", __func__, id);
		return 0;
	}
	afe_write_bits(addr, freq, 0, 24);
	return 0;
}


/********************* hw gain *********************/

int afe_hwgain_init(enum afe_hwgain_id id)
{
	afe_msk_write(AFE_GAIN1_CON1 + id * 0x18, 0x80000, MASK_GAIN_TARGET);	/* 0db */
	afe_msk_write(AFE_GAIN1_CON0 + id * 0x18, 0x5 << POS_GAIN_MODE, MASK_GAIN_MODE);
	afe_msk_write(AFE_GAIN1_CON0 + id * 0x18, 1 << POS_GAIN_ON, MASK_GAIN_ON);
	return 0;
}
int afe_hwgain_gainmode_set(enum afe_hwgain_id id, enum afe_sampling_rate fs)
{
	afe_msk_write(AFE_GAIN1_CON0 + id * 0x18, fs << POS_GAIN_MODE, MASK_GAIN_MODE);
	return 0;
}

void afe_hwgain_set(enum afe_hwgain_id id, struct afe_hw_gain_config *hgcfg)
{
	u32  hgupstep, hgdownstep;
	switch (hgcfg->hgstepdb) {
	case AFE_STEP_DB_1_8:	/* 0.125db */
		hgupstep = 0x81de6;
		hgdownstep = 0x7e2f3;
		break;
	case AFE_STEP_DB_1_4:	/* 0.25db */
		hgupstep = 0x83bcd;
		hgdownstep = 0x7c5e5;
		break;
	case AFE_STEP_DB_1_2:	/* 0.5db */
		hgupstep = 0x8779a;
		hgdownstep = 0x78bca;
		break;
	default:
		break;
	}
	afe_msk_write(AFE_GAIN1_CON0 + id * 0x18,
		      hgcfg->hwgainsteplen << POS_GAIN_SAMPLE_PER_STEP, MASK_GAIN_SAMPLE_PER_STEP);
	afe_msk_write(AFE_GAIN1_CON1 + id * 0x18, hgcfg->hwtargetgain, MASK_GAIN_TARGET);
	afe_msk_write(AFE_GAIN1_CON2 + id * 0x18, hgdownstep, MASK_DOWN_STEP);
	afe_msk_write(AFE_GAIN1_CON3 + id * 0x18, hgupstep, MASK_UP_STEP);
	pr_debug("%s() AFE_GAIN1_CON0 + %d * 0x18:0x%x\n", __func__, id, afe_read(AFE_GAIN1_CON0 + id * 0x18));
	pr_debug("%s() AFE_GAIN1_CON1 + %d * 0x18:0x%x\n", __func__, id, afe_read(AFE_GAIN1_CON1 + id * 0x18));
	pr_debug("%s() AFE_GAIN1_CON2 + %d * 0x18:0x%x\n", __func__, id, afe_read(AFE_GAIN1_CON2 + id * 0x18));
	pr_debug("%s() AFE_GAIN1_CON3 + %d * 0x18:0x%x\n", __func__, id, afe_read(AFE_GAIN1_CON3 + id * 0x18));
}

/*
    hgctl0:
      bit0:hwgainID 0:AFE_HWGAIN_1 ,1:AFE_HWGAIN_2
      bit1:hwgain: enable/disable
      bit2~bit9:hwgainsample per step (0~255)
      bit10~bit11:hwgainsetpdb:0:.125db,1:0.25db,2:0.5db

     hgctl1:
      hwgain :0x0[-inf.dB]~0x80000[0dB]
*/
int afe_hwgain_configurate(u32 hgctl0, u32 hgctl1)
{
	struct afe_hw_gain_config hwcfg;
	enum afe_hwgain_id id = hgctl0 & 0x1;	/* 0:hwgain1,1:hwgain2 */
	hwcfg.hwgainsteplen = (hgctl0 & 0x3fc) >> 2;	/* bit[9~2] */
	hwcfg.hgstepdb = (hgctl0 & 0xc00) >> 10;	/* bit[11~10] */
	hwcfg.hwtargetgain = hgctl1 & 0xfffff;	/* hwgain */
	if ((id >= AFE_HWGAIN_NUM) || (hwcfg.hgstepdb == 3)) {
		pr_err("%s() please check your hwgainid or stepdb setting\n", __func__);
		return -EINVAL;
	}
	if (hwcfg.hwtargetgain > 0x80000)
		hwcfg.hwtargetgain = 0x80000;
	afe_hwgain_set(id, &hwcfg);
	return 0;
}

int afe_hwgain_enable(enum afe_hwgain_id id, int en)
{
	en = !!en;
	afe_msk_write(AFE_GAIN1_CON0 + id * 0x18, (en << POS_GAIN_ON), MASK_GAIN_ON);
	return 0;
}


/**************** ultra low-power ****************/
#ifdef CONFIG_MTK_CM4_USE_HIGH_FREQ_ASRC
int lp_configurate(volatile struct lp_info *lp, u32 base, u32 size,
	unsigned int rate, unsigned int channels, unsigned int bitwidth,
	int i2s_id, enum audio_irq_id irq_id, int slave_clock,
	unsigned int univpll_keep)
#else
int lp_configurate(volatile struct lp_info *lp, u32 base, u32 size,
	unsigned int rate, unsigned int channels, unsigned int bitwidth,
	int i2s_id, enum audio_irq_id irq_id, int slave_clock)
#endif
{
	memset((void *)lp, 0x00, sizeof(struct lp_info));
	lp->m.mode = LP_MODE_NORMAL;
	lp->buf.base = lp->buf.hw_pointer = base;
	lp->buf.size = size;
	lp->rate = rate;
	lp->channels = channels;
	lp->bitwidth = bitwidth;
	lp->i2s_id = i2s_id;
	lp->irq_id = irq_id;
	lp->use_i2s_slave_clock = slave_clock;
#ifdef CONFIG_MTK_CM4_USE_HIGH_FREQ_ASRC
	lp->univpll_keep = univpll_keep;
#endif
	return 0;
}

u32 lp_hw_offset(volatile struct lp_info *lp)
{
	return lp->buf.hw_pointer - lp->buf.base;
}

int lp_cmd_excute(volatile struct lp_info *lp, unsigned int cmd)
{
	/* lp hardware is busy */ /* todo: add timeout */
#ifdef CONFIG_ARCH_MT8590_ICX
	int loop = 100;
	while((lp->cmd != LP_CMD_NONE || !is_cm4_soft0_irq_cleared()) && (--loop > 0))
		mdelay(1);
	WARN(!loop, "CM4 not ready?");
#else
	while (lp->cmd != LP_CMD_NONE || !is_cm4_soft0_irq_cleared());
#endif
	/* send interrupt to cm4 */
	lp->cmd = cmd;
	trigger_cm4_soft0_irq();
	/* wait cmd processing done */
#ifdef CONFIG_ARCH_MT8590_ICX
	loop = 100;
	while((lp->cmd != LP_CMD_NONE) && (--loop > 0))
		mdelay(1);
	WARN(!loop, "CM4 not respond?");
#else
	while (lp->cmd != LP_CMD_NONE);
#endif
	return 0;
}


/**************** spdif receiver ****************/

#define ISPDIF_FS_SUPPORT_RANGE 9

static volatile struct afe_dir_info spdifrx_state;
static bool spdifrx_inited = FALSE;

static u32 spdifrx_fscnt[16][9] = {
	/*32k       44.1k        48k             64k             88.2k      96k          128k       176k         192k*/
	{6750 , 4898 , 4500 , 3375 , 2455 , 2250 , 1688 , 1227 , 1125 }, /* 1 subframe*/
	{13500 , 9796 , 9000 , 6750 , 4909 , 4500 , 3375 , 2455 , 2250 }, /* 2 subframe*/
	{27000 , 19592 , 18000 , 13500 , 9818 , 9000 , 6750 , 4909 , 4500 }, /* 4 subframe*/
	{54000 , 39184 , 36000 , 27000 , 19636 , 18000 , 13500 , 9818 , 9000 }, /* 8 subframe*/
	{108000 , 78367 , 72000 , 54000 , 39273 , 36000 , 27000 , 19636 , 18000 }, /* 16 subframe*/
	{216000 , 156735 , 144000 , 108000 , 78546 , 72000 , 54000 , 39273 , 36000 }, /* 32 subframe*/
	{432000 , 313469 , 288000 , 216000 , 157091 , 144000 , 108000 , 78546 , 72000 }, /* 64 subframe*/
	{864000 , 626939 , 576000 , 432000 , 314182 , 288000 , 216000 , 157091 , 144000 }, /* 128 subframe*/
	{1728027 , 1253897 , 1152018 , 864014 , 626949 , 576008 , 432000 , 313469 , 288000 }, /*256 subframe*/
	{3456000 , 2507755 , 2304000 , 1728000 , 1256727 , 1152000 , 864000 , 628364 , 576000 }, /* 512 subframe*/
	{6912000 , 5015510 , 4608000 , 3456000 , 2513455 , 2304000 , 1728000 , 1256727 , 1152000 }, /* 1024 subframe*/
	{13824000 , 10031020 , 9216000 , 6912000 , 5026909 , 4608000 , 3456000 , 2513455 , 2304000 }, /* 2048 subframe*/
	/* 4096 subframe*/
	{27648000 , 20062041 , 18432000 , 13824000 , 10053818 , 9216000 , 6912000 , 5026909 , 4608000 },
	/* 8192 subframe*/
	{55296000 , 40124082 , 36864000 , 27648000 , 20107636 , 18432000 , 13824000 , 10053818 , 9216000 },
	/* 16384 subframe*/
	{110592000 , 80248163 , 73728000 , 55296000 , 40215272 , 36864000 , 27648000 , 20107636 , 18432000},
	/* 32768 subframe*/
	{221184000 , 160496327 , 147456000 , 110592000 , 80430546 , 73728000 , 55296000 , 40215273 , 36864000}
};

static u32 spdifrx_fsoft[16][9]  = {
	/*32k       44.1k        48k            64k         88.2k       96k         128k        176k        192k*/
	{78, 78, 78, 78, 78, 78, 78, 78, 78 }, /* 1 subframe*/
	{156, 156, 156, 156, 156, 156, 156, 156, 156 }, /* 2 subframe*/
	{312, 312, 312, 312, 312, 312, 312, 312, 312 }, /* 4 subframe*/
	{625, 625, 625, 625, 625, 625, 625, 625, 625 }, /* 8 subframe*/
	{1250, 1250, 1250, 1250, 1250, 1250, 1250, 1250, 1250 }, /* 16 subframe*/
	{2500, 2500, 2500, 2500, 2500, 2500, 2500, 2500, 2500 }, /*32 subframe*/
	{5000, 5000, 5000, 5000, 5000, 5000, 5000, 5000, 5000 }, /* 64 subframe*/
	{10000, 10000, 10000, 10000, 10000, 10000, 10000, 10000, 10000 }, /* 128 subframe*/
	{200000, 45000, 45000, 27000, 20000, 18000, 14000, 10000, 9000 }, /* 256 subframe*/
	{60000, 45000, 45000, 20000, 20000, 20000, 20000, 20000, 20000 }, /* 512 subframe*/
	{80000, 80000, 80000, 80000, 80000, 80000, 80000, 80000, 80000 }, /* 1024 subframe*/
	{160000, 160000, 160000, 160000, 160000, 160000, 160000, 160000, 160000 }, /* 2048 subframe*/
	{320000, 320000, 320000, 320000, 320000, 320000, 320000, 320000, 320000 }, /* 4096 subframe*/
	{640000, 640000, 640000, 640000, 640000, 640000, 640000, 640000, 640000 }, /* 8192 subframe*/
	{1280000, 1280000, 1280000, 1280000, 1280000, 1280000, 1280000, 1280000, 1280000 }, /* 16384 subframe*/
	{2560000, 2560000, 2560000, 2560000, 2560000, 2560000, 2560000, 2560000, 2560000 }  /* 32768 subframe*/
};

UINT32 _u4LRCKCmp432M[9] = {
	/*32k   44.1k    48k     64k   88.2k    96k      128k   176.4k    192k*/
	/*203,   147,   135,   102,   73,      68,    51,      37,         34   432M*3%*fs/2*/
	176,   98,   90,   68,   49,      46,    34,      20,         23  /* 432M*3%*fs/3 ,32k : 136+40 176.4k(25-5)*/
	/*102,   74,   68,   51,   37,      34,    26,      18,         17  // 432M*3%*fs/4 */
};

UINT32 _u4LRCKCmp594M[9] = {
	/*32k   44.1k    48k     64k   88.2k    96k      128k   176.4k    192k */
	279,    203,    186,     140,   102,    93,      70,   51,       47
};

const volatile struct afe_dir_info *afe_spdifrx_state(void)
{
	return &spdifrx_state;
}

static void spdifrx_select_port(enum afe_spdifrx_port port)
{
	if (port == SPDIFRX_PORT_OPT) {
		afe_msk_write(AFE_SPDIFIN_INT_EXT, MULTI_INPUT_SEL_ARC, MULTI_INPUT_SEL_MASK);
		afe_write(AFE_SPDIFIN_CFG1,
			  afe_read(AFE_SPDIFIN_CFG1) & (AFE_SPDIFIN_REAL_OPTICAL) & (AFE_SPDIFIN_SWITCH_REAL_OPTICAL));
	} else if (port == SPDIFRX_PORT_ARC) {
		afe_msk_write(AFE_SPDIFIN_INT_EXT, MULTI_INPUT_SEL_OPT, MULTI_INPUT_SEL_MASK);
		afe_msk_write(AFE_SPDIFIN_BR, 0, AFE_SPDIFIN_ARC_FROM_OPTICAL);
	}

	afe_write(AFE_SPDIFIN_CFG1, afe_read(AFE_SPDIFIN_CFG1) | AFE_SPDIFIN_SEL_SPDIFIN_EN |
		  AFE_SPDIFIN_SEL_SPDIFIN_CLK_EN | AFE_SPDIFIN_FIFOSTARTPOINT_5);
}

static void spdifrx_clear_vucp(void)
{
	memset(spdifrx_state.c_bit, 0xff, sizeof(spdifrx_state.c_bit));
	memset(spdifrx_state.u_bit, 0xff, sizeof(spdifrx_state.u_bit));
}

static u32 spdifrx_fs_interpreter(u32 fsval)
{
	u8 period, cnt;
	u32 fs = SPDIFIN_OUT_RANGE;
	u32 rangeplus, rangeminus;
	period = (afe_read(AFE_SPDIFIN_BR)&AFE_SPDIFIN_BR_SUBFRAME_MASK) >> 8;
	for (cnt = 0; cnt < ISPDIF_FS_SUPPORT_RANGE; cnt++) {
		rangeplus = (spdifrx_fscnt[period][cnt] + spdifrx_fsoft[period][cnt]);
		rangeminus = (spdifrx_fscnt[period][cnt] - spdifrx_fsoft[period][cnt]);
		rangeplus = (rangeplus * 624) / 432;
		rangeminus = (rangeminus * 624) / 432;
		if ((fsval > rangeminus) && (fsval < rangeplus)) {
			fs = cnt + SPDIFIN_32K; /*from 32k~192k*/
			break;
		} else
			fs = SPDIFIN_OUT_RANGE;
	}
	if (fs == SPDIFIN_OUT_RANGE)
		pr_err("%s()FS Out of Detected Range!\n", __func__);
	return fs;
}

static void (*spdifrx_callback)(void);

void afe_spdifrx_isr(void)
{
	u32 regval1, regval2, regval3, regval4, fsval, fsvalold, chsintflag;
	int i, j;
	bool err;
	regval1 = afe_read(AFE_SPDIFIN_DEBUG3);
	regval2 = afe_read(AFE_SPDIFIN_INT_EXT2);
	regval3 = afe_read(AFE_SPDIFIN_DEBUG1);
	regval4 = afe_read(AFE_SPDIFIN_CFG1);
	chsintflag = afe_read(AFE_SPDIFIN_DEBUG2);
	err = (regval1 & SPDIFIN_ALL_ERR_ERR_STS) ||
	      (regval2 & SPDIFIN_LRCK_CHG_INT_STS) || (regval3 & SPDIFIN_DATA_LATCH_ERR);

	if (err) {
		if (spdifrx_state.rate > 0) {
			pr_debug("%s Spdif Rx unlock!\n", __func__);
			if (regval1 & SPDIFIN_ALL_ERR_ERR_STS)
				pr_debug("%s Error is 0x%x\n", __func__, regval1 & SPDIFIN_ALL_ERR_ERR_STS);
			if (regval2 & SPDIFIN_LRCK_CHG_INT_STS)
				pr_debug("%s LRCK Change\n", __func__);
			if (regval3 & SPDIFIN_DATA_LATCH_ERR)
				pr_debug("%s Data Latch error!\n", __func__);
			spdifrx_state.rate = 0;
			spdifrx_clear_vucp();
			if (spdifrx_callback)
				spdifrx_callback();
		}
		/*Disable SpdifRx interrupt disable*/
		afe_msk_write(AFE_SPDIFIN_CFG0, SPDIFIN_INT_DIS | SPDIFIN_DIS, SPDIFIN_INT_EN_MASK | SPDIFIN_EN_MASK);
		/*disable auto lock for tune apll*/
		afe_msk_write(AFE_SPDIFIN_CLK_CFG, SPDIFIN_LOCKED_FLAG,
			      SPDIFIN_AUTOLOCK_EN_MASK | SPDIFIN_APLL_393_MASK | SPDIFIN_LOCKED_FLAG);
		/*Clear interrupt bits*/
		afe_msk_write(AFE_SPDIFIN_EC, SPDIFIN_INT_CLEAR_ALL, SPDIFIN_INT_ERR_CLEAR_MASK);
		/*Disable TimeOut Interrupt*/
		afe_msk_write(AFE_SPDIFIN_CFG1, 0, SPDIFIN_TIMEOUT_INT_EN);
	} else {
		/*Enable Timeout Interrupt*/
		afe_msk_write(AFE_SPDIFIN_CFG1, SPDIFIN_TIMEOUT_INT_EN, SPDIFIN_TIMEOUT_INT_EN);
		/*Set SpdifRx auto lock cfg*/
		afe_msk_write(AFE_SPDIFIN_CLK_CFG, 1,
			      SPDIFIN_AUTOLOCK_EN_MASK | SPDIFIN_LOCKED_FLAG); /*enable auto lock for tune apll*/
		fsval = afe_read(AFE_SPDIFIN_BR_DBG1);
		fsval = spdifrx_fs_interpreter(fsval);
		if (fsval != SPDIFIN_OUT_RANGE) {
			/*	if (spdifrx_state.rate == 0) {*/
			/*pr_err("%s Spdif Rx Lock!\n", __func__);*/
			/*Disable Spdif Sginal dected function*/
			/*remove the edge int , fix alps0261822*/
			/*afe_write(AFE_SPDIFIN_INT_EXT,
				(afe_read(AFE_SPDIFIN_INT_EXT) & (~MULTI_INPUT_DETECT_SEL_MASK)));*/
			afe_write(AFE_SPDIFIN_INT_EXT2, (afe_read(AFE_SPDIFIN_INT_EXT2) & (~SPDIFIN_LRCK_CHG_INT_EN) &
							 (~SPDIFIN_LRC_MASK)) | SPDIFIN_LRCK_CHG_INT_EN | _u4LRCKCmp594M[fsval - SPDIFIN_32K]);
			fsvalold = spdifrx_state.rate;
			spdifrx_state.rate = fsval;
			pr_debug("%s spdifrx_state.rate =0x%x.\n", __func__, spdifrx_state.rate);
			if ((spdifrx_callback) && (fsvalold != fsval))
				spdifrx_callback();
			/*}*/
		}
		if (((chsintflag & SPDIFIN_CHANNEL_STATUS_INT_FLAG) != 0) &&
		    ((regval4 & SPDIFIN_CHSTS_COLLECTION_EN) != 0) && (fsval != SPDIFIN_OUT_RANGE)) {
			for (i = 0; i < 6; i++) {
				u32 temp = afe_read(AFE_SPDIFIN_CHSTS1 + i * 0x4);
				if (temp != spdifrx_state.c_bit[i]) {
					spdifrx_state.c_bit[i] =  temp;
					if (spdifrx_callback)
						spdifrx_callback();
				}
			}
			for (i = 0; i < 2; i++) {
				for (j = 0; j < 6; j++) {
					u32 temp  = afe_read(AFE_SPDIFIN_USERCODE_1 + (i * 6 + j) * 0x4);
					if (temp != spdifrx_state.u_bit[i][j]) {
						spdifrx_state.u_bit[i][j] = temp;
						if (spdifrx_callback)
							spdifrx_callback();
					}
				}
			}
		}
		/*Clear interrupt bits*/
		afe_msk_write(AFE_SPDIFIN_EC, SPDIFIN_INT_CLEAR_ALL, SPDIFIN_INT_ERR_CLEAR_MASK);
	}
	if (err) {
		/*Enable SpdifRx interrupt disable*/
		afe_msk_write(AFE_SPDIFIN_CFG0, SPDIFIN_INT_EN | SPDIFIN_EN, SPDIFIN_INT_EN_MASK | SPDIFIN_EN_MASK);
	}
}

static void spdifrx_irq_enable(int en)
{
	if (en) {
		afe_msk_write(AFE_SPDIFIN_CFG1,
			      SPDIFIN_ALL_ERR_INT_EN | SEL_BCK_SPDIFIN |
			      AFE_SPDIFIN_SEL_SPDIFIN_EN | AFE_SPDIFIN_SEL_SPDIFIN_CLK_EN,
			      SPDIFIN_INT_ERR_EN_MASK | SEL_BCK_SPDIFIN |
			      AFE_SPDIFIN_SEL_SPDIFIN_EN | AFE_SPDIFIN_SEL_SPDIFIN_CLK_EN);
		afe_msk_write(AFE_SPDIFIN_INT_EXT, SPDIFIN_DATALATCH_ERR_EN, SPDIFIN_DATALATCH_ERR_EN_MASK);
		afe_msk_write(AFE_SPDIFIN_INT_EXT2, SPDIFIN_LRCK_CHG_INT_EN, SPDIFIN_LRCK_CHG_INT_MASK);
		afe_msk_write(AFE_SPDIFIN_CFG0,
			      SPDIFIN_EN | SPDIFIN_INT_EN | SPDIFIN_FLIP_EN | 4 << 8 |
			      SPDIFIN_DE_SEL_DECNT | 0xED << 16,
			      SPDIFIN_EN_MASK | SPDIFIN_INT_EN_MASK | SPDIFIN_FLIP_EN_MASK |
			      SPDIFIN_DE_CNT_MASK | SPDIFIN_DE_SEL_MASK | MAX_LEN_NUM_MASK);
	} else {
		afe_msk_write(AFE_SPDIFIN_CFG0, SPDIFIN_DIS | SPDIFRX_INT_DIS | AFE_SPDIFIN_SEL_SPDIFIN_DIS | SPDIFIN_FLIP_DIS,
			      SPDIFIN_EN | SPDIFRX_INT_EN | AFE_SPDIFIN_SEL_SPDIFIN_EN | SPDIFIN_FLIP_EN);
		afe_msk_write(AFE_SPDIFIN_CFG1,
			      SPDIFIN_ALL_ERR_INT_DIS | ~SEL_BCK_SPDIFIN |
			      AFE_SPDIFIN_SEL_SPDIFIN_DIS | AFE_SPDIFIN_SEL_SPDIFIN_CLK_DIS,
			      SPDIFIN_INT_ERR_EN_MASK | SEL_BCK_SPDIFIN |
			      AFE_SPDIFIN_SEL_SPDIFIN_EN | AFE_SPDIFIN_SEL_SPDIFIN_CLK_EN);
		afe_msk_write(AFE_SPDIFIN_INT_EXT, SPDIFIN_DATALATCH_ERR_DIS, SPDIFIN_DATALATCH_ERR_EN_MASK);
		afe_msk_write(AFE_SPDIFIN_INT_EXT2, SPDIFIN_LRCK_CHG_INT_DIS, SPDIFIN_LRCK_CHG_INT_MASK);
	}
}

static void spdifrx_init(enum afe_spdifrx_port port)
{
	if (spdifrx_inited) {
		pr_err("%s() Dir has already inited.\n", __func__);
		return;
	}
	spdifrx_clear_vucp();
	spdifrx_state.rate = 0;
	/*Set spdifin clk cfg*/
	afe_msk_write(CLK_INTDIR_SEL, UNIVPLL_D2, CLK_INTDIR_SEL_MASK);/*624M*/
	afe_write(AFE_SPDIFIN_FREQ_INF, 0x877986);
	afe_write(AFE_SPDIFIN_FREQ_INF_2, 0x6596ED);
	afe_write(AFE_SPDIFIN_FREQ_INF_3, 0x5A4);
	/*Bitclk recovery enable and lowbound*/
	afe_msk_write(AFE_SPDIFIN_BR,
		      1 | AFE_SPDIFIN_BR_FS_256 | AFE_SPDIFIN_BR_SUBFRAME_256 | AFE_SPDIFIN_BR_TUNE_MODE1 | 0x19 << 12,
		      AFE_SPDIFIN_BRE_MASK | AFE_SPDIFIN_BR_FS_MASK | AFE_SPDIFIN_BR_SUBFRAME_MASK |
		      AFE_SPDIFIN_BR_TUNE_MODE_MASK | AFE_SPDIFIN_BR_LOWBOUND_MASK);
	/*afe_msk_write(AFE_SPDIFIN_INT_EXT2, 0x10E | SPDIFIN_594MODE_EN, SPDIFIN_LRC_MASK | SPDIFIN_594MODE_EN); *//*10E: 432M mode 186:624M Mode*/
	afe_write(AFE_SPDIFIN_INT_EXT2, (afe_read(AFE_SPDIFIN_INT_EXT2) & (~SPDIFIN_LRCK_CHG_INT_EN) &
					 (~SPDIFIN_LRC_MASK)) | SPDIFIN_LRCK_CHG_INT_EN | SPDIFIN_LRC_COMPARE_594M);
	afe_write(AFE_SPDIFIN_INT_EXT2, (afe_read(AFE_SPDIFIN_INT_EXT2) & (~SPDIFIN_MODE_CLK_MASK)) | SPDIFIN_594MODE_EN);


	/*HW tune PLL*/
	afe_msk_write(AFE_SPDIFIN_CLK_CFG, SPDIFIN_REF_CALI_RATIO_NOM_624M | SPDIFIN_REF_CALI_RATIO_DENOM_624M ,
		      SPDIFIN_REF_CALI_RATIO_NOM | SPDIFIN_REF_CALI_RATIO_DENOM); /*624M*/
	/*Enable autolock*/
	afe_msk_write(AFE_SPDIFIN_CLK_CFG, SPDIFIN_AUTOLOCK_EN, SPDIFIN_AUTOLOCK_EN_MASK);
#if 0 /* BENTENSOFT-853 HGRM15BG-945 */
	/*Enable Multi-input detect enable*/
	/*remove the edge int , fix alps0261822*/
	/*afe_msk_write(AFE_SPDIFIN_INT_EXT,
		      MULTI_INPUT_DETECT_SEL_ARC | MULTI_INPUT_DETECT_SEL_OPT,
		      MULTI_INPUT_DETECT_SEL_MASK);*/
#endif
	afe_power_on_intdir(1);
	spdifrx_select_port(port);
	spdifrx_irq_enable(1);
	spdifrx_inited = 1;
}

static void spdifrx_uninit(void)
{
	if (!spdifrx_inited) {
		pr_err("%s() Dir has already uninited.\n", __func__);
		return;
	}
	afe_msk_write(AFE_SPDIFIN_CLK_CFG,
		      (SPDIFIN_AUTOLOCK_DIS | 0 | SPDIFIN_LOCKED_FLAG),
		      (SPDIFIN_AUTOLOCK_EN_MASK | SPDIFIN_APLL_393_MASK | SPDIFIN_LOCKED_FLAG));
	spdifrx_irq_enable(0);
	afe_power_on_intdir(0);
	spdifrx_inited = 0;
}
/*board:spdif_in0(201):arc
             spdif_in1(202):opt*/
void afe_spdifrx_start(enum afe_spdifrx_port port, void (*callback)(void))
{
	switch (port) {
	case SPDIFRX_PORT_OPT:
		mt_set_gpio_mode(GPIO202, GPIO_MODE_01); /* spdif in1*/
		mt_set_gpio_mode(GPIO201, GPIO_MODE_00); /* spdif in0*/
		break;
	case SPDIFRX_PORT_ARC:
		mt_set_gpio_mode(GPIO201, GPIO_MODE_01); /* spdif in0*/
		mt_set_gpio_mode(GPIO202, GPIO_MODE_00); /* spdif in1*/
		break;
	default:
		pr_err("%s() invalid port: %d\n", __func__, port);
		return;
	}
	/*enable_clock(MT_CG_AUDIO_INTDIR, "AUDIO");*/
	spdifrx_callback = callback;
	spdifrx_init(port);
}

void afe_spdifrx_stop(void)
{
	spdifrx_uninit();
	spdifrx_callback = NULL;
	/*disable_clock(MT_CG_AUDIO_INTDIR, "AUDIO");*/
}

