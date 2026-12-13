/*
 * Copyright 2016,2017 Sony Corporation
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

#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/spinlock.h>
#include <sound/soc.h>
#include "mt8590-dai.h"
#include "mt8590-dai-private.h"
#include "mt8590-i2s.c"
#include "mt8590-dmic.c"
#include "mt8590-btpcm.c"
#include "mt8590-mrg.c"
#include "mt8590-dsdenc.c"

static struct snd_soc_component_driver mt8590_soc_component_driver = {
	.name = "mt8590-dai"
};

static struct snd_soc_dai_driver mt8590_soc_dai_drivers[] = {
	{
		.name = "mt8590-i2s1",
		.id = MT8590_DAI_I2S1_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-out1",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		},
		.capture = {
			.stream_name = "mt8590-i2s-in1",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		}
	},
	{
		.name = "mt8590-i2s2",
		.id = MT8590_DAI_I2S2_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-out2",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		},
		.capture = {
			.stream_name = "mt8590-i2s-in2",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		}
	},
	{
		.name = "mt8590-i2s3",
		.id = MT8590_DAI_I2S3_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-out3",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		},
		.capture = {
			.stream_name = "mt8590-i2s-in3",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		}
	},
	{
		.name = "mt8590-i2s4",
		.id = MT8590_DAI_I2S4_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-out4",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		},
		.capture = {
			.stream_name = "mt8590-i2s-in4",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		}
	},
	{
		.name = "mt8590-i2s5",
		.id = MT8590_DAI_I2S5_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-out5",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		},
		.capture = {
			.stream_name = "mt8590-i2s-in5",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		}
	},
	{
		.name = "mt8590-i2s6",
		.id = MT8590_DAI_I2S6_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-out6",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		},
		.capture = {
			.stream_name = "mt8590-i2s-in6",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE
				| SNDRV_PCM_FMTBIT_DSD_U8
				| SNDRV_PCM_FMTBIT_DSD_U16_LE)
		}
	},
	{
		.name = "mt8590-immsnd",
		.id = MT8590_DAI_IMMSND_ID,
		.playback = {
			.stream_name = "mt8590-immsnd-out",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				  | SNDRV_PCM_FMTBIT_S32_LE)
		}
	},
	{
		.name = "mt8590-i2sm",
		.id = MT8590_DAI_I2SM_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.playback = {
			.stream_name = "mt8590-i2s-outm",
			.channels_min = 1,
#ifdef CONFIG_SND_SOC_ICX_AUDIO_SOUNDBAR
			.channels_max = 10,
#else
			.channels_max = 4,
#endif
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
	},
	{
		.name = "mt8590-btpcm",
		.id = MT8590_DAI_BTPCM_ID,
		.ops = &mt8590_btpcm_ops,
		.playback = {
			.stream_name = "mt8590-btpcm-out",
			.channels_min = 1,
			.channels_max = 1,
			.rates = SNDRV_PCM_RATE_8000 | SNDRV_PCM_RATE_16000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
		.capture = {
			.stream_name = "mt8590-btpcm-in",
			.channels_min = 1,
			.channels_max = 1,
			.rates = SNDRV_PCM_RATE_8000 | SNDRV_PCM_RATE_16000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		}
	},
	{
		   .name =  "mt8590-hdmi-pcm-out",
		   .id = MT8590_DAI_HDMI_OUT_I2S_ID,
		   .ops = NULL,
		   .playback = {
			   .stream_name = "hdmi-pcm-out",
			   .channels_min = 1,
			   .channels_max = 8,
			   .rates = SNDRV_PCM_RATE_8000_384000,
			   .formats = (SNDRV_PCM_FMTBIT_S16_LE
				|SNDRV_PCM_FMTBIT_DSD_U8
				|SNDRV_PCM_FMTBIT_S24_LE
				|SNDRV_PCM_FMTBIT_S32_LE)
		 },
	},
	{
		   .name =  "mt8590-hdmi-rawpcm-out",
		   .id = MT8590_DAI_HDMI_OUT_IEC_ID,
		   .ops =  NULL,
		   .playback = {
			   .stream_name = "hdmi-rawpcm-out",
			   .channels_min = 1,
			   .channels_max = 8,
			   .rates = SNDRV_PCM_RATE_8000_768000,
			   .formats = (SNDRV_PCM_FMTBIT_S16_LE
				|SNDRV_PCM_FMTBIT_S24_LE
				|SNDRV_PCM_FMTBIT_S32_LE)

		   },
	},
	{
		.name = "mt8590-spdif-out",
		.id = MT8590_DAI_SPDIF_OUT_ID,
		.ops = NULL,
		.playback = {
			.stream_name = "mt8590-spdif-out",
			.channels_min = 1,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_192000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				|SNDRV_PCM_FMTBIT_S24_LE
				|SNDRV_PCM_FMTBIT_S32_LE)
		},
	},
	{
		.name = "mt8590-multi-in",
		.id = MT8590_DAI_MULTI_IN_ID,
		.ops = NULL,
		.capture = {
			.stream_name = "mt8590-multi-in",
			.channels_min = 1,
			.channels_max = 8,
			.rates = SNDRV_PCM_RATE_32000
				| SNDRV_PCM_RATE_44100
				| SNDRV_PCM_RATE_48000
				| SNDRV_PCM_RATE_88200
				| SNDRV_PCM_RATE_96000
				| SNDRV_PCM_RATE_176400
				| SNDRV_PCM_RATE_192000,

			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S24_3LE
				| SNDRV_PCM_FMTBIT_DSD_U8)
		},
	},
	{
		.name = "mt8590-dsdenc",
		.id = MT8590_DAI_DSDENC_ID,
		.ops = &mt8590_dsdenc_ops,
		.playback = {
			.stream_name = "mt8590-dsdenc",
			.channels_min = 2,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_DSD_U8
			| SNDRV_PCM_FMTBIT_S32_LE)

		},
	},
	{
		.name = "mt8590-dsdenc-record",
		.id = MT8590_DAI_DSDENC_RECORD_ID,
		.ops = NULL,
		.capture = {
			.stream_name = "mt8590-dsdenc-record",
			.channels_min = 2,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = SNDRV_PCM_FMTBIT_S32_LE
		},
	},
	{
		.name = "mt8590-mrgbt",
		.id = MT8590_DAI_MRGIF_BT_ID,
		.ops = &mt8590_btmrg_ops,
		.playback = {
			.stream_name = "mt8590-mrgbt-out",
			.channels_min = 1,
			.channels_max = 1,
			.rates = (SNDRV_PCM_RATE_8000
				| SNDRV_PCM_RATE_16000),
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
		.capture = {
			.stream_name = "mt8590-mrgbt-in",
			.channels_min = 1,
			.channels_max = 1,
			.rates = (SNDRV_PCM_RATE_8000
				| SNDRV_PCM_RATE_16000),
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
	},

	{
		.name = "mt8590-mrgi2s",
		.id = MT8590_DAI_MRGIF_I2S_ID,
		.ops = &mt8590_i2smrg_ops,
		.playback = {
			.stream_name = "mt8590-mrgi2s-out",
			.channels_min = 1,
			.channels_max = 2,
			.rates = (SNDRV_PCM_RATE_32000
				| SNDRV_PCM_RATE_44100
				|SNDRV_PCM_RATE_48000),
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
		.capture = {
			.stream_name = "mt8590-mrgi2s-in",
			.channels_min = 1,
			.channels_max = 2,
			.rates = (SNDRV_PCM_RATE_32000
				| SNDRV_PCM_RATE_44100
				|SNDRV_PCM_RATE_48000),
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
	},
	{
		.name = "mt8590-dmic1",
		.id = MT8590_DAI_DMIC1_ID,
		.probe = mt8590_dmic_probe,
		.ops = &mt8590_dmic_ops,
		.capture = {
			.stream_name = "mt8590-dmic-in1",
			.channels_min = 2,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000
				| SNDRV_PCM_RATE_16000
				| SNDRV_PCM_RATE_32000
				| SNDRV_PCM_RATE_44100
				| SNDRV_PCM_RATE_48000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
	},
	{
		.name = "mt8590-dmic2",
		.id = MT8590_DAI_DMIC2_ID,
		.probe = mt8590_dmic_probe,
		.ops = &mt8590_dmic_ops,
		.capture = {
			.stream_name = "mt8590-dmic-in2",
			.channels_min = 2,
			.channels_max = 2,
			.rates = SNDRV_PCM_RATE_8000
				| SNDRV_PCM_RATE_16000
				| SNDRV_PCM_RATE_32000
				| SNDRV_PCM_RATE_44100
				| SNDRV_PCM_RATE_48000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		},
	},
	{
		.name = "mt8590-i2smx",
		.id = MT8590_DAI_I2SMX_ID,
		.probe = mt8590_i2s_probe,
		.ops = &mt8590_i2s_ops,
		.capture = {
			.stream_name = "mt8590-i2s-inmx",
			.channels_min = 1,
			.channels_max = 10,
			.rates = SNDRV_PCM_RATE_8000_384000,
			.formats = (SNDRV_PCM_FMTBIT_S16_LE
				| SNDRV_PCM_FMTBIT_S32_LE)
		}
	}
	/* add other dai here */
};

static int mt8590_dai_probe(struct platform_device *pdev)
{
	struct mt_dai_private *priv;

	pr_debug("%s()\n", __func__);
	priv = devm_kzalloc(&pdev->dev, sizeof(struct mt_dai_private), GFP_KERNEL);
	if (!priv) {
		dev_err(&pdev->dev, "%s() can't allocate memory\n", __func__);
		return -ENOMEM;
	}
	dev_set_drvdata(&pdev->dev, priv);
	return snd_soc_register_component(&pdev->dev
					 , &mt8590_soc_component_driver
					 , mt8590_soc_dai_drivers
					 , ARRAY_SIZE(mt8590_soc_dai_drivers));
}

static int mt8590_dai_remove(struct platform_device *pdev)
{
	struct mt_dai_private *priv;
	pr_debug("%s()\n", __func__);
	priv = dev_get_drvdata(&pdev->dev);
	devm_kfree(&pdev->dev, priv);
	snd_soc_unregister_component(&pdev->dev);
	return 0;
}

static struct platform_driver mt8590_dai = {
	.driver = {
	.name = "mt8590-dai",
	.owner = THIS_MODULE,
	},
	.probe = mt8590_dai_probe,
	.remove = mt8590_dai_remove
};

module_platform_driver(mt8590_dai);

MODULE_DESCRIPTION("mt8590 dai driver");
MODULE_LICENSE("GPL");
