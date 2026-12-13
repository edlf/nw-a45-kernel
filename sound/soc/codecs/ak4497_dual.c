/*
 * ak4497_dual.c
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

#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/workqueue.h>

#include <mach/mt_gpio.h>

#include <sound/soc.h>

#include <sound/ak4497_dual.h>

/* #define TRACE_PRINT_ON */
#define TRACE_TAG "####### "

/* trace print macro */
#ifdef TRACE_PRINT_ON
	#define print_trace(fmt, args...) pr_info(TRACE_TAG "" fmt, ##args)
#else
	#define print_trace(fmt, args...) pr_debug(TRACE_TAG "" fmt, ##args)
#endif

#define AK4497_RSTN_RST		true
#define AK4497_RSTN_UNRST	false

#define ICX_AULOS_UNMUTE_PERIOD_MS  5

struct ak4497_driver_data {
	struct i2c_client *client; /* used as main client of this codec */
	struct i2c_client *client_l;
	struct i2c_client *client_r;

	int port_xrst_l;
	int port_xrst_r;
	unsigned int power;

	struct mutex mutex;
	unsigned int format;

	struct workqueue_struct *ak4497_wq;
	struct delayed_work trigger_work;
	struct snd_soc_codec *codec;
	struct snd_soc_dai *dai;
};

static struct ak4497_driver_data *ak4497_driver_data;

static struct ak4497_ext_mute *ak4497_ext_mute;

static const u8 ak4497_reg_default[] = {
	/* Left codec */
	0x0C, 0x22, 0x08, 0xff, 0xff, 0x00, 0x00, 0x01,
	0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	/* Right codec */
	0x0C, 0x22, 0x0a, 0xff, 0xff, 0x00, 0x00, 0x01,
	0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static int ak4497_register_read(struct i2c_client *client,
				const char addrress,
				unsigned char *value)
{
	struct ak4497_dual_platform_data *pdata = client->dev.platform_data;
	struct i2c_msg msg[2];
	int rv = 0;

	msg[0].addr = client->addr;
	msg[0].flags = 0;
	msg[0].len = 1;
	msg[0].buf = &addrress;
	msg[0].ext_flag	= 0;
	msg[0].timing = pdata->i2c_timing;
	msg[1].addr = client->addr;
	msg[1].flags = I2C_M_RD;
	msg[1].len = 1;
	msg[1].buf = value;
	msg[1].ext_flag = I2C_DMA_FLAG;
	msg[1].timing = pdata->i2c_timing;

	rv = i2c_transfer(client->adapter, msg, 2);
	if (rv < 0) {
		dev_err(&client->dev, "%s() failed, rv = %d\n",
			__func__, rv);
		return rv;
	}

	return 0;
}

static int ak4497_register_write(struct i2c_client *client,
				 const char addrress,
				 const char value)
{
	struct ak4497_dual_platform_data *pdata = client->dev.platform_data;
	struct i2c_msg msg;
	unsigned char data[2];
	int rv = 0;

	data[0] = addrress;
	data[1] = value;

	msg.addr = client->addr;
	msg.flags = 0;
	msg.len = 2;
	msg.buf = &data;
	msg.ext_flag = 0;
	msg.timing = pdata->i2c_timing;

	rv = i2c_transfer(client->adapter, &msg, 1);
	if (rv < 0) {
		dev_err(&client->dev, "%s() failed, rv = %d\n",
			__func__, rv);
		return rv;
	}

	return 0;
}

static void ak4497_cache_sync(struct snd_soc_codec *codec)
{
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	u8 *cache = codec->reg_cache;
	int i;

	print_trace("%s()\n", __func__);

	for (i = 0; i <= AK4497_REG_MAX; i++) {
		ak4497_register_write(ddata->client_l, i, cache[i]);
		ak4497_register_write(ddata->client_r, i,
				      cache[i + AK4497_NUM_REG]);
	}

	return;
}

static unsigned int ak4497_read_reg_cache(struct snd_soc_codec *codec,
				  unsigned int reg)
{
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	u8 *cache = codec->reg_cache;
	unsigned int ret;

	print_trace("%s()\n", __func__);

	if (reg >= AK4497_R_REG_OFFSET)
		reg = reg % AK4497_R_REG_OFFSET + AK4497_NUM_REG;

	ret = cache[reg];

	return ret;
}

static void ak4497_write_reg_cache(struct snd_soc_codec *codec,
				   unsigned int reg, unsigned int value)
{
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	u8 *cache = codec->reg_cache;

	print_trace("%s()\n", __func__);

	if (reg >= AK4497_R_REG_OFFSET)
		reg = reg % AK4497_R_REG_OFFSET + AK4497_NUM_REG;

	cache[reg] = (u8)value;

	return;
}

static int dac_xrst(struct snd_soc_dapm_widget *w,
		  struct snd_kcontrol *kcontrol, int event)
{
	struct snd_soc_codec *codec = w->codec;
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	unsigned int reg;

	print_trace("%s() event = %d\n", __func__, event);

	mutex_lock(&ddata->mutex);

	switch (event) {
	case SND_SOC_DAPM_PRE_PMU:
		mt_set_gpio_out(ddata->port_xrst_l, GPIO_OUT_ONE);
		mt_set_gpio_out(ddata->port_xrst_r, GPIO_OUT_ONE);
		usleep_range(2000, 2200);
		reg = ak4497_read_reg_cache(codec,
					AK4497_REG_CONTROL2);
		ak4497_write_reg_cache(codec, AK4497_REG_CONTROL2,
			(reg | AK4497_REG_CONTROL2_SMUTE_MSK));
		reg = ak4497_read_reg_cache(codec,
					AK4497_R(AK4497_REG_CONTROL2));
		ak4497_write_reg_cache(codec, AK4497_R(AK4497_REG_CONTROL2),
			(reg | AK4497_REG_CONTROL2_SMUTE_MSK));
		ak4497_cache_sync(codec);
		ddata->power = 1;
		break;
	case SND_SOC_DAPM_POST_PMD:
		mt_set_gpio_out(ddata->port_xrst_l, GPIO_OUT_ZERO);
		mt_set_gpio_out(ddata->port_xrst_r, GPIO_OUT_ZERO);
		ddata->power = 0;
		break;
	default:
		break;
	}

	mutex_unlock(&ddata->mutex);

	return 0;
}

static const struct snd_kcontrol_new dac_rst_ctl =
	SOC_DAPM_PIN_SWITCH("PDN");

static const struct snd_soc_dapm_widget ak4497_dapm_widgets[] = {
	SND_SOC_DAPM_SWITCH_E("DAC Power", SND_SOC_NOPM, 0, 0,
			      &dac_rst_ctl, dac_xrst,
			      SND_SOC_DAPM_PRE_PMU | SND_SOC_DAPM_POST_PMD),
	SND_SOC_DAPM_DAC("Left DAC", "Playback", SND_SOC_NOPM, 0, 0),
	SND_SOC_DAPM_DAC("Right DAC", "Playback", SND_SOC_NOPM, 0, 0),
	SND_SOC_DAPM_OUTPUT("LOUT"),
	SND_SOC_DAPM_OUTPUT("ROUT"),
	SND_SOC_DAPM_INPUT("PCMINL"),
	SND_SOC_DAPM_INPUT("PCMINR"),
	SND_SOC_DAPM_INPUT("DSDINL"),
	SND_SOC_DAPM_INPUT("DSDINR"),
};

static const struct snd_soc_dapm_route ak4497_audio_map[] = {
	{"LOUT", NULL, "Left DAC"},
	{"ROUT", NULL, "Right DAC"},
	{"Left DAC", NULL, "PCMINL"},
	{"Right DAC", NULL,"PCMINR"},
	{"Left DAC", NULL, "DSDINL"},
	{"Right DAC", NULL,"DSDINR"},
};

static int init_gpio_config(const struct device *dev)
{
	struct ak4497_dual_platform_data *platform_data = NULL;
	int rv;

	platform_data = dev_get_platdata(dev);
	if (platform_data == NULL) {
		dev_err(dev, "%s() No platform data\n", __func__);
		return -ENODEV;
	}

	rv = mt_set_gpio_mode(platform_data->port_xrst, 0);
	if (rv) {
		dev_err(dev, "%s() Failed to set reset pin %d to GPIO mode with rv %d\n",
			__func__, platform_data->port_xrst, rv);
		return rv;
	}
	rv = mt_set_gpio_dir(platform_data->port_xrst, 1);
	if (rv) {
		dev_err(dev, "%s() Failed to set reset pin %d to output with rv %d\n",
			__func__, platform_data->port_xrst, rv);
		return rv;
	}

	rv = mt_set_gpio_out(platform_data->port_xrst, 0);
	if (rv) {
		dev_err(dev, "%s() Failed to set reset pin %d to low with rv %d\n",
			__func__, platform_data->port_xrst, rv);
		return rv;
	}

	return 0;
}

static struct i2c_client *ak4497_select_client(struct ak4497_driver_data *ddata,
					       unsigned int reg)
{
	struct i2c_client *client = ddata->client;

	if (reg < AK4497_R_REG_OFFSET) {
		dev_dbg(&client->dev, "%s: AK4497 for Lch selected\n",
							     __func__);
		return ddata->client_l;
	} else {
		dev_dbg(&client->dev, "%s: AK4497 for Rch selected\n",
							     __func__);
		return ddata->client_r;
	}

}

static unsigned int ak4497_codec_read(struct snd_soc_codec *codec,
				      unsigned int reg)
{
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	struct i2c_client *client;
	unsigned int address;
	unsigned char buf;
	unsigned int ret;

	dev_dbg(codec->dev, "%s: reg 0x%02x\n", __func__, reg);

	mutex_lock(&ddata->mutex);

	if (!ddata->power) {
		ret = ak4497_read_reg_cache(codec, reg);
		dev_dbg(codec->dev, "%s: cache value = %02x\n", __func__, ret);
		mutex_unlock(&ddata->mutex);
		return ret;
	}

	client = ak4497_select_client(ddata, reg);
	address = reg % AK4497_R_REG_OFFSET;
	ak4497_register_read(client, (const char)address, &buf);

	mutex_unlock(&ddata->mutex);

	return buf;
}

static int ak4497_codec_write(struct snd_soc_codec *codec,
			      unsigned int reg, unsigned int value)
{
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	struct i2c_client *client;
	unsigned int address;
	unsigned int ret = 0;

	dev_dbg(codec->dev, "%s: reg 0x%02x, value 0x%02x\n",
					__func__, reg, value);

	mutex_lock(&ddata->mutex);

	ak4497_write_reg_cache(codec, reg, value);

	if (ddata->power) {
		client = ak4497_select_client(ddata, reg);
		address = reg % AK4497_R_REG_OFFSET;
		ret = ak4497_register_write(client, (const char)address,
					    (const char)value);
	}

	mutex_unlock(&ddata->mutex);

	return ret;
}

static void ak4497_timing_reset(struct snd_soc_codec *codec, bool enable)
{
	u8 en;

	print_trace("%s()\n", __func__);

	en = (enable) ? 0 : 1;
	snd_soc_update_bits(codec, AK4497_REG_CONTROL1,
				AK4497_REG_CONTROL1_RSTN_MSK, en);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL1),
				AK4497_REG_CONTROL1_RSTN_MSK, en);

	usleep_range(200, 300);	/* need to wait 4/32000Hz = 0.125us */

	return;
}

static int ak4497_dai_startup(struct snd_pcm_substream *substream,
			      struct snd_soc_dai       *dai)
{
	print_trace("%s(%d)\n", __func__, substream->stream);

	return 0;
}

static void ak4497_dai_shutdown(struct snd_pcm_substream *substream,
				struct snd_soc_dai       *dai)
{
	print_trace("%s(%d)\n", __func__, substream->stream);

	return;
}

static int ak4497_dai_set_fmt(struct snd_soc_dai *dai,
			      unsigned int        format)
{
	struct snd_soc_codec *codec = dai->codec;
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);

	print_trace("%s(%08X)\n", __func__, format);

	ak4497_timing_reset(codec, AK4497_RSTN_RST);
	switch (format & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:	/* PCM */
		ddata->format = SND_SOC_DAIFMT_I2S;
		snd_soc_update_bits(codec, AK4497_REG_CONTROL3,
				AK4497_REG_CONTROL3_DP_MSK, 0 << 7);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL3),
				AK4497_REG_CONTROL3_DP_MSK, 0 << 7);
		break;
	case SND_SOC_DAIFMT_PDM:	/* DSD */
#ifdef CONFIG_SND_SOC_ICX_AULOS
	case SND_SOC_DAIFMT_PCM2DSD:	/* PCM to DSD */
#endif
		ddata->format = format & SND_SOC_DAIFMT_FORMAT_MASK;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static void ak4497_set_dfs_regs(struct snd_soc_codec *codec,
				u8 dfs01, u8 dfs2)
{
	print_trace("%s()\n", __func__);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
			AK4497_REG_CONTROL2_DFS01_MSK, dfs01 << 3);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
			AK4497_REG_CONTROL2_DFS01_MSK, dfs01 << 3);
	snd_soc_update_bits(codec, AK4497_REG_CONTROL4,
			AK4497_REG_CONTROL4_DFS2_MSK, dfs2 << 1);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL4),
			AK4497_REG_CONTROL4_DFS2_MSK, dfs2 << 1);
	return;
}

static int ak4497_dai_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params,
				struct snd_soc_dai       *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);
	int rate = params_rate(params);
	u8 dfs01 = 0;
	u8 dfs2 = 0;
	u8 dsdsel0 = 0;
	u8 dsdsel1 = 0;
	u8 ats01 = 0;

	print_trace("%s() rate = %d\n", __func__, rate);

	if (ddata->format == SND_SOC_DAIFMT_I2S) {
		switch (rate) {
		case 32000:
		case 44100:
		case 48000:
			dfs01 = 0;
			dfs2 = 0;
			ats01 = 2;
			break;
		case 88200:
		case 96000:
			dfs01 = 1;
			dfs2 = 0;
			ats01 = 2;
			break;
		case 176400:
		case 192000:
			dfs01 = 2;
			dfs2 = 0;
			ats01 = 1;
			break;
		case 352800:
		case 384000:
			dfs01 = 0;
			dfs2 = 1;
			ats01 = 0;
			break;
		default:
			return -EINVAL;
		}
		snd_soc_update_bits(codec, AK4497_REG_CONTROL8,
				AK4497_REG_CONTROL8_ATS01_MSK, ats01 << 6);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL8),
				AK4497_REG_CONTROL8_ATS01_MSK, ats01 << 6);
		ak4497_set_dfs_regs(codec, dfs01, dfs2);
		ak4497_timing_reset(codec, AK4497_RSTN_UNRST);
	} else if (ddata->format == SND_SOC_DAIFMT_PDM) {
		dfs01 = 0;
		dfs2 = 0;
		switch (rate) {
		case 88200:	/* DSD 2.8MHz */
			dsdsel0 = 0;
			dsdsel1 = 0;
			break;
		case 176400:	/* DSD 5.6MHz */
			dsdsel0 = 1;
			dsdsel1 = 0;
			break;
		case 352800:	/* DSD 11.2MHz */
			dsdsel0 = 0;
			dsdsel1 = 1;
			break;
		default:
			return -EINVAL;
		}
		snd_soc_update_bits(codec, AK4497_REG_DSD1,
				AK4497_REG_DSD1_DSDSEL0_MSK, dsdsel0 << 0);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_DSD1),
				AK4497_REG_DSD1_DSDSEL0_MSK, dsdsel0 << 0);
		snd_soc_update_bits(codec, AK4497_REG_DSD2,
				AK4497_REG_DSD2_DSDSEL1_MSK, dsdsel1 << 0);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_DSD2),
				AK4497_REG_DSD2_DSDSEL1_MSK, dsdsel1 << 0);
		ak4497_set_dfs_regs(codec, dfs01, dfs2);
               /* Skip codec unreset until DSD playback start */
#ifdef CONFIG_SND_SOC_ICX_AULOS
	} else if (ddata->format == SND_SOC_DAIFMT_PCM2DSD) {
		dfs01 = 0;
		dfs2 = 0;
		switch (rate) {
		case 352800:
		case 384000:	/* PCM 8fs to DSD 5.6MHz */
			dsdsel0 = 1;
			dsdsel1 = 0;
			break;
		default:
			return -EINVAL;
		}
		snd_soc_update_bits(codec, AK4497_REG_DSD1,
				AK4497_REG_DSD1_DSDSEL0_MSK, dsdsel0 << 0);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_DSD1),
				AK4497_REG_DSD1_DSDSEL0_MSK, dsdsel0 << 0);
		snd_soc_update_bits(codec, AK4497_REG_DSD2,
				AK4497_REG_DSD2_DSDSEL1_MSK, dsdsel1 << 0);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_DSD2),
				AK4497_REG_DSD2_DSDSEL1_MSK, dsdsel1 << 0);
		ak4497_set_dfs_regs(codec, dfs01, dfs2);
               /* Skip codec unreset until DSD playback start */
#endif
	} else {
		return -EINVAL;
	}

	return 0;
}

static int ak4497_dai_prepare(struct snd_pcm_substream *substream,
			      struct snd_soc_dai       *dai)
{
	print_trace("%s()\n", __func__);

	return 0;
}

static int ak4497_dai_hw_free(struct snd_pcm_substream *substream,
			      struct snd_soc_dai       *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);

	print_trace("%s()\n", __func__);

	switch (ddata->format & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_PDM:	/* DSD */
#ifdef CONFIG_SND_SOC_ICX_AULOS
	case SND_SOC_DAIFMT_PCM2DSD:	/* PCM to DSD */
#endif
		ak4497_timing_reset(codec, AK4497_RSTN_RST);
		snd_soc_update_bits(codec, AK4497_REG_CONTROL3,
				AK4497_REG_CONTROL3_DP_MSK, 0 << 7);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL3),
				AK4497_REG_CONTROL3_DP_MSK, 0 << 7);
		ak4497_timing_reset(codec, AK4497_RSTN_UNRST);
		break;
	}
	return 0;
}

void ak4497_ext_mute_register(struct ak4497_ext_mute *mute)
{
	print_trace("%s()\n", __func__);

	ak4497_ext_mute = mute;
}

static int ak4497_dai_mute(struct snd_soc_dai *dai,
			   int                 mute)
{
	struct snd_soc_codec *codec = dai->codec;
	u8 reg;
	u8 dfs01;
	u8 dfs2;

	print_trace("%s(%d)\n", __func__, mute);

	if (mute == 0) {
		/* unmute */
		snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
				AK4497_REG_CONTROL2_SMUTE_MSK, 0);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
				AK4497_REG_CONTROL2_SMUTE_MSK, 0);
	} else {
		/* mute */
		snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
				AK4497_REG_CONTROL2_SMUTE_MSK, 1);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
				AK4497_REG_CONTROL2_SMUTE_MSK, 1);
	}

	reg = ak4497_read_reg_cache(codec, AK4497_REG_CONTROL2);
	dfs01 = (reg & AK4497_REG_CONTROL2_DFS01_MSK) >> 3;
	reg = ak4497_read_reg_cache(codec, AK4497_REG_CONTROL4);
	dfs2 = (reg & AK4497_REG_CONTROL4_DFS2_MSK) >> 1;

	/*
	 * Sleep transition time hard-coded for all ATS Mode.
	 */
	usleep_range(12000, 13000);

	return 0;
}

static void trigger_work_func(struct work_struct *work)
{
	struct ak4497_driver_data *ddata = container_of(work,
							struct ak4497_driver_data,
							trigger_work);
	struct snd_soc_codec *codec = ddata->codec;

	print_trace("%s()\n", __func__);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL3,
			AK4497_REG_CONTROL3_DP_MSK, 1 << 7);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL3),
			AK4497_REG_CONTROL3_DP_MSK, 1 << 7);
	ak4497_timing_reset(codec, AK4497_RSTN_UNRST);
	if (ak4497_ext_mute->unmute)
		ak4497_ext_mute->unmute(ddata->dai);

	return;
}

static int ak4497_dai_trigger(struct snd_pcm_substream *substream, int cmd,
			      struct snd_soc_dai       *dai)
{
	struct snd_soc_codec *codec = dai->codec;
	struct ak4497_driver_data *ddata = dev_get_drvdata(codec->dev);

	print_trace("%s(%d)\n", __func__, cmd);

	ddata->dai = dai;

	switch (ddata->format & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_PDM:	/* DSD */
#ifdef CONFIG_SND_SOC_ICX_AULOS
	case SND_SOC_DAIFMT_PCM2DSD:	/* PCM to DSD */
#endif
		if (cmd == SNDRV_PCM_TRIGGER_START) {
			queue_delayed_work(ak4497_driver_data->ak4497_wq,
				&ak4497_driver_data->trigger_work,
				msecs_to_jiffies(ICX_AULOS_UNMUTE_PERIOD_MS));
		}
		break;
	default:
		break;
	}
	return 0;
}

static int ak4497_codec_probe(struct snd_soc_codec *codec)
{
	struct ak4497_driver_data *driver_data = NULL;
	int rv;

	print_trace("%s()\n", __func__);

	driver_data = dev_get_drvdata(codec->dev);
	if (driver_data == NULL) {
		dev_err(codec->dev, "%s() No driver data\n", __func__);
		return -ENODEV;
	}

	rv = init_gpio_config(&driver_data->client_l->dev);
	if (!rv)
		rv = init_gpio_config(&driver_data->client_r->dev);
	if (rv) {
		dev_err(codec->dev, "%s() GPIO init failed with rv %d\n",
			__func__, rv);
		/* analog_todo: error process */
		return rv;
	}

	driver_data->codec = codec;
	driver_data->ak4497_wq = create_singlethread_workqueue("ak4497_wq");
	INIT_DELAYED_WORK(&driver_data->trigger_work, trigger_work_func);

	return 0;
}

static int ak4497_codec_remove(struct snd_soc_codec *codec)
{
	struct ak4497_driver_data *driver_data = NULL;

	print_trace("%s()\n", __func__);

	driver_data = dev_get_drvdata(codec->dev);
	cancel_delayed_work_sync(&driver_data->trigger_work);
	destroy_workqueue(driver_data->ak4497_wq);

	return 0;
}

/* codec driver */
static struct snd_soc_codec_driver ak4497_codec_driver = {
	.probe   = ak4497_codec_probe,
	.remove  = ak4497_codec_remove,
	.read    = ak4497_codec_read,
	.write   = ak4497_codec_write,
	.reg_cache_size = ARRAY_SIZE(ak4497_reg_default),
	.reg_word_size = sizeof(u8),
	.reg_cache_default = ak4497_reg_default,
	.reg_cache_step = 1,
	.dapm_widgets = ak4497_dapm_widgets,
	.num_dapm_widgets = ARRAY_SIZE(ak4497_dapm_widgets),
	.dapm_routes = ak4497_audio_map,
	.num_dapm_routes = ARRAY_SIZE(ak4497_audio_map),
};

/* dai */
static struct snd_soc_dai_ops ak4497_dai_ops = {
	.startup      = ak4497_dai_startup,
	.shutdown     = ak4497_dai_shutdown,
	.set_fmt      = ak4497_dai_set_fmt,
	.hw_params    = ak4497_dai_hw_params,
	.prepare      = ak4497_dai_prepare,
	.hw_free      = ak4497_dai_hw_free,
	.digital_mute = ak4497_dai_mute,
	.trigger      = ak4497_dai_trigger,
};

static struct snd_soc_dai_driver ak4497_dai_driver[] = {
	{
		.name            = AK4497_DAI_NAME,
		.playback        = {
			.stream_name  = "Playback",
			.channels_min = 2,
			.channels_max = 2,
			.rates        = 0
				      | SNDRV_PCM_RATE_5512
				      | SNDRV_PCM_RATE_11025
				      | SNDRV_PCM_RATE_22050
				      | SNDRV_PCM_RATE_44100
				      | SNDRV_PCM_RATE_88200
				      | SNDRV_PCM_RATE_176400
				      | SNDRV_PCM_RATE_352800
				      | SNDRV_PCM_RATE_8000
				      | SNDRV_PCM_RATE_16000
				      | SNDRV_PCM_RATE_32000
				      | SNDRV_PCM_RATE_48000
				      | SNDRV_PCM_RATE_64000
				      | SNDRV_PCM_RATE_96000
				      | SNDRV_PCM_RATE_192000
				      | SNDRV_PCM_RATE_384000
				      | 0,
			.formats      = 0
				      | SNDRV_PCM_FMTBIT_S16_LE
				      | SNDRV_PCM_FMTBIT_S24_LE
				      | SNDRV_PCM_FMTBIT_S32_LE
				      | SNDRV_PCM_FMTBIT_DSD_U8
				      | SNDRV_PCM_FMTBIT_DSD_U16_LE
				      | 0,
		},
		.ops = &ak4497_dai_ops,
		.symmetric_rates = 1,
	},
};

static int ak4497_i2c_suspend(struct device *device)
{
	print_trace("%s()\n", __func__);

	/* analog_todo */

	return 0;
}

static int ak4497_i2c_resume(struct device *device)
{
	print_trace("%s()\n", __func__);

	/* analog_todo */

	return 0;
}

static int ak4497_i2c_probe(struct i2c_client *client,
			    const struct i2c_device_id *identify)
{
	struct ak4497_driver_data *driver_data = NULL;
	struct ak4497_dual_platform_data *pdata = client->dev.platform_data;
	int rv;

	print_trace("%s()\n", __func__);

	if (!ak4497_driver_data) {
		driver_data = devm_kzalloc(&client->dev,
					   sizeof(struct ak4497_driver_data),
					   GFP_KERNEL);
		if (!driver_data)
			return -ENOMEM;

		ak4497_driver_data = driver_data;
	} else {
		driver_data = ak4497_driver_data;
	}

	dev_set_drvdata(&client->dev, driver_data);

	if (!strncmp(client->name, AK4497_DEVICE_L_NAME,
				  sizeof(client->name))) {
		driver_data->port_xrst_l = pdata->port_xrst;
		driver_data->client_l = client;
	} else {
		driver_data->port_xrst_r = pdata->port_xrst;
		driver_data->client_r = client;
	}

	if (driver_data->client_l && driver_data->client_r) {
		if (driver_data->client_l->addr < driver_data->client_r->addr)
			driver_data->client = driver_data->client_l;
		else
			driver_data->client = driver_data->client_r;

		mutex_init(&driver_data->mutex);

		rv = snd_soc_register_codec(
			&driver_data->client->dev,
			&ak4497_codec_driver,
			ak4497_dai_driver,
			ARRAY_SIZE(ak4497_dai_driver));
		if (rv < 0) {
			dev_err(&driver_data->client->dev,
				"%s() called snd_soc_register_codec(): code %d error occurred.\n",
				__func__, rv);
			return rv;
		}
	}

	return 0;
}

static int ak4497_i2c_remove(struct i2c_client *client)
{
	struct ak4497_driver_data *driver_data;

	print_trace("%s()\n", __func__);

	driver_data = dev_get_drvdata(&client->dev);

	if (driver_data->client_l && driver_data->client_r)
		snd_soc_unregister_codec(&driver_data->client->dev);

	if (!strncmp(client->name, AK4497_DEVICE_L_NAME, sizeof(client->name)))
		driver_data->client_l = NULL;
	else
		driver_data->client_r = NULL;

	return 0;
}

static void ak4497_i2c_poweroff(struct i2c_client *client)
{
	print_trace("%s()\n", __func__);

	/* analog_todo */

	return;
}

/* i2c driver */
static const struct i2c_device_id ak4497_id[] = {
	{AK4497_DEVICE_L_NAME, 0},
	{AK4497_DEVICE_R_NAME, 0},
	{}
};

static const struct dev_pm_ops ak4497_pm_ops = {
	.suspend  = ak4497_i2c_suspend,
	.resume   = ak4497_i2c_resume,
};

static struct i2c_driver ak4497_i2c_driver = {
	.driver = {
		.name  = AK4497_DEVICE_NAME,
		.owner = THIS_MODULE,
		.pm    = &ak4497_pm_ops,
	},
	.id_table = ak4497_id,
	.probe    = ak4497_i2c_probe,
	.remove   = ak4497_i2c_remove,
	.shutdown = ak4497_i2c_poweroff,
};

static int __init ak4497_init(void)
{
	int rv;

	print_trace("%s()\n", __func__);

	rv = i2c_add_driver(&ak4497_i2c_driver);
	if (rv != 0) {
		pr_err("%s() called i2c_add_driver() code %d error occurred\n",
			__func__, rv);
		return rv;
	}

	return 0;
}

static void __exit ak4497_exit(void)
{
	print_trace("%s()\n", __func__);

	i2c_del_driver(&ak4497_i2c_driver);

	return;
}

late_initcall(ak4497_init);
module_exit(ak4497_exit);

MODULE_AUTHOR("Sony Corporation");
MODULE_DESCRIPTION("AK4497 DUAL CODEC driver");
MODULE_LICENSE("GPL");
