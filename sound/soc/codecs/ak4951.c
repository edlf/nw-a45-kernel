/*
 * ak4951.c
 *
 * AK4951 CODEC driver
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

#include <linux/module.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/device.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>

#include <mach/mt_gpio.h>

#include <sound/ak4951.h>

#define I2C_RETRY_MAX 2


static int i2c_write_byte(struct i2c_client *client, const char addr, const char dat)
{
	unsigned char buffer[2];
	int err = 0;

	/*
	 * To avoid changes made to init data by accident,
	 * msg is copied before passed to i2c_master_send
	 */
	buffer[0] = addr;
	buffer[1] = dat;
	err = i2c_master_send(client, buffer, 2);

	if (err < 0) {
		dev_err(&client->dev, "%s() i2c_write_bytes() I2C write 0x%X:%X failed with rv %d\n",
			__func__, buffer[0], buffer[1], err);
		return err;
	}

	/* mt_i2c_master_send() returns the number of sent bytes. Don't return the err derictly. */
	return 0;
}

static int shutdown_soc_hw(const struct device *dev)
{
	struct ak4951_platform_data *platform_data = NULL;
	int ret = 0;

	platform_data = dev_get_platdata(dev);
	if (platform_data == NULL) {
		dev_err(dev, "%s() No platform data\n", __func__);
		return -ENODEV;
	}

	ret = mt_set_gpio_out(platform_data->port_rst, 0);
	if (ret)
		dev_err(dev, "%s() Failed to set reset pin to 0 with rv %d\n", __func__, ret);

	return ret;
}

static int startup_soc_hw(const struct device *dev)
{
	struct ak4951_platform_data *platform_data = NULL;
	struct ak4951_driver_data *driver_data = NULL;
	int ret = 0;

	platform_data = dev_get_platdata(dev);
	if (platform_data == NULL) {
		dev_err(dev, "%s() No platform data\n", __func__);
		return -ENODEV;
	}
	driver_data = dev_get_drvdata(dev);
	if (driver_data == NULL) {
		dev_err(dev, "ak4951.c: ak4951_prepare() No driver data\n");
		return -ENODEV;
	}

	ret = mt_set_gpio_out(platform_data->port_rst, 0);
	if (ret) {
		dev_err(dev, "%s() Failed to set reset pin to 0 with rv %d\n", __func__, ret);
		return ret;
	}
	udelay(1);
	ret = mt_set_gpio_out(platform_data->port_rst, 1);
	if (ret)
		dev_err(dev, "%s() Failed to set reset pin to 1 with rv %d\n", __func__, ret);

	/*
	 * DUMMY Command
	 * AK4951 doesn't response to the first dummy command sent. The dead zone is 8SCL cycle.
	 * No need to retry when sending the dummy command.
	 */
	i2c_write_byte(driver_data->i2c_client, AK4951_REG_PM1, 0x00);

	return ret;
}

static int init_gpio_config(const struct device *dev)
{
	struct ak4951_platform_data *platform_data = NULL;
	int ret = 0;

	platform_data = dev_get_platdata(dev);
	if (platform_data == NULL) {
		dev_err(dev, "%s() No platform data\n", __func__);
		return -ENODEV;
	}

	ret = mt_set_gpio_mode(platform_data->port_rst, 0);
	if (ret) {
		dev_err(dev, "%s() Failed to set reset pin to GPIO mode with rv %d\n", __func__, ret);
		return ret;
	}
	ret = mt_set_gpio_dir(platform_data->port_rst, 1);
	if (ret)
		dev_err(dev, "%s() Failed to set reset pin to output with rv %d\n", __func__, ret);

	return ret;
}

static int ak4951_dai_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	dev_info(&dai->dev, "%s() cpu_dai id = %d, fmt = 0x%x, rate = %d\n",
		__func__, dai->id, fmt, dai->rate);

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_I2S:
		break;
	default:
		dev_err(dai->dev, "%s() unsupported format\n", __func__);
		return -EINVAL;
	}

	dev_dbg(dai->dev, "%s() set ak4951 format success\n", __func__);

	return 0;
}

static int ak4951_startup(struct snd_pcm_substream *stream, struct snd_soc_dai *dai)
{
	struct ak4951_driver_data *driver_data = NULL;
	int ret = 0;

	driver_data = dev_get_drvdata(dai->dev);
	if (driver_data == NULL) {
		dev_err(dai->dev, "%s() No driver data\n", __func__);
		return -ENODEV;
	}

	ret = startup_soc_hw(dai->dev);
	if (ret) {
		dev_err(dai->dev, "%s() Failed to start SoC hw with rv %d\n", __func__, ret);
		return ret;
	}

	/* CHECK HARDWARE */
	/* A dummy command is sent here to check if the i2c communication is available */
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_PM1, 0x00);
	if (ret) {
		dev_err(dai->dev, "%s() i2c communication check failed (%d)\n", __func__, ret);
		/* Shutdown the SoC to save power*/
		shutdown_soc_hw(dai->dev);
		return -ENODEV;
	}

	return ret;
}

static int ak4951_prepare(struct snd_pcm_substream *stream, struct snd_soc_dai *dai)
{
	struct ak4951_driver_data *driver_data = NULL;
	int ret = 0;

	/*
	 * DO NOT start recording in hw_params().
	 * MT8590 I2S driver will write a 0 data frame during the hw_params and the 0 data frame will be not
	 * be flushed out even if a delay is added here.
	 */
	driver_data = dev_get_drvdata(dai->dev);
	if (driver_data == NULL) {
		dev_err(dai->dev, "%s() No driver data\n", __func__);
		return -ENODEV;
	}

	/*
	 * CLOCK SETUP
	 * Ext Master mode MCKI Input: 512fs, Fs: 48kHz,
	 * Input clock: 24.576MHz,
	 * Audio interface: I2S Compatible
	 */
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_MODE_CTRL1, 0x7b);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_MODE_CTRL2, 0x8b);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_PM1, 0x40);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_PM2, 0x08);
	if (ret)
		goto prepare_err;

	usleep_range(2000, 2200);

	/*
	 * DMIC Recording
	 * ALC: Enabled, Extreme value=150Hz, Zero point=100Hz @ fs = 48kHz
	 * Input volume: +30.0dB,
	 * Auto HPF: on, Wind Noise Detection Sensitivity: 2.0
	 * Digital filter: off
	 * D Mic: two channels, 64fs Output, Lch data is latched on the DMCLK rising edge
	 */
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_TIMER, 0x00);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_ALC_TIMER, 0x6c);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_ALC_CTRL1, 0x2e);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_ALC_CTRL2, 0xe1);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_L_IVOL, 0xe1);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_R_IVOL, 0xe1);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_AHPF_CTRL, 0x2c);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_DFIL_SEL1, 0x00);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_DFIL_SEL2, 0x00);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_DFIL_SEL3, 0x00);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_DFIL_MODE, 0x03);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_PM1, 0xc0);
	if (ret)
		goto prepare_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_DMIC, 0x39);
	if (ret)
		goto prepare_err;

	/*
	 * prepare() is called after the hw_params() where i2s is switched from master mode
	 * to slave mode. A delay is added here to avoid reading in the 0 data caused by the
	 * mode switch. The max 0 data interval caused by the hardware is 22ms and the
	 * measured 0 data interval caused by the mode switch is 18.87ms. The delay is the
	 * larger one of the two.
	 */
	msleep(22);

	return ret;
prepare_err:
	dev_err(dai->dev, "%s() I2C failed when setting DMIC with rv %d\n", __func__, ret);
	return ret;
}

static int ak4951_hw_free(struct snd_pcm_substream *stream, struct snd_soc_dai *dai)
{
	struct ak4951_driver_data *driver_data = NULL;
	int ret = 0;

	dev_dbg(dai->dev, "%s() Freeing the SoC\n", __func__);

	driver_data = dev_get_drvdata(dai->dev);
	if (driver_data == NULL) {
		dev_err(dai->dev, "%s() No driver data\n", __func__);
		return -ENODEV;
	}

	/*
	 * IMPORTANT!
	 * If the ALSA calles hw_free() after called shutdown(), an error will be returned because the
	 * SoC can't respond to the I2C commands. Having trouble sending shutdown commands ma not always
	 * be an error.
	 */
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_DMIC, 0x00);
	if (ret)
		goto hw_free_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_PM1, 0x40);
	if (ret)
		goto hw_free_err;
	ret = i2c_write_byte(driver_data->i2c_client, AK4951_REG_ALC_CTRL1, 0x0d);
	if (ret)
		goto hw_free_err;

	return ret;
hw_free_err:
	dev_err(dai->dev, "%s() Sending I2C shutdown commands failed with rv %d\n", __func__, ret);
	return ret;
}

static void ak4951_shutdown(struct snd_pcm_substream *stream, struct snd_soc_dai *dai)
{
	int ret = 0;

	dev_dbg(dai->dev, "%s() Shutting down the SoC\n", __func__);

	ret = shutdown_soc_hw(dai->dev);
	if (ret)
		dev_err(dai->dev, "%s() SoC shutdown failed with rv %d\n", __func__, ret);

	return;
}

static int ak4951_probe(struct snd_soc_codec *codec)
{
	struct ak4951_driver_data *driver_data = NULL;
	struct ak4951_platform_data *platform_data = NULL;
	int ret = 0;

	driver_data = dev_get_drvdata(codec->dev);
	if (driver_data == NULL) {
		dev_err(codec->dev, "%s() No driver data\n", __func__);
		return -ENODEV;
	}
	platform_data = dev_get_platdata(codec->dev);
	if (platform_data == NULL) {
		dev_err(codec->dev, "%s() No platform data\n", __func__);
		return -ENODEV;
	}

	ret = init_gpio_config(codec->dev);
	if (ret) {
		dev_err(codec->dev, "%s() GPIO init failed on %d with rv %d\n", __func__, platform_data->port_rst, ret);
		return ret;
	}

	dev_dbg(codec->dev, "%s finished\n with rv %d\n", __func__, ret);
	return ret;

err_shutdown:
	shutdown_soc_hw(codec->dev);
	return ret;
}


static struct snd_soc_codec_driver ak4951_driver = {
	.probe = ak4951_probe,
};

static struct snd_soc_dai_ops ak4951_dai_ops = {
	.set_fmt = ak4951_dai_set_fmt,
	.startup = ak4951_startup,
	.hw_free = ak4951_hw_free,
	.shutdown = ak4951_shutdown,
	.prepare = ak4951_prepare,
};

static struct snd_soc_dai_driver ak4951_dai_driver = {
	.name = AK4951_DAI_NAME,
	.capture = {
		.stream_name = AK4951_STREAM_CAPTURE_NAME,
		.channels_min = 2,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_48000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE,
	},
	.ops = &ak4951_dai_ops,
};

static int ak4951_i2c_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	int ret;
	struct ak4951_driver_data *driver_data = NULL;

	driver_data = kzalloc(sizeof(struct ak4951_driver_data), GFP_KERNEL);
	if (!driver_data)
		return -ENOMEM;

	dev_set_drvdata(&client->dev, driver_data);
	driver_data->i2c_client = client;

	ret = snd_soc_register_codec(&client->dev, &ak4951_driver, &ak4951_dai_driver, 1);
	if (ret)
		goto err_soc;

	dev_dbg(&client->dev, "%s() called snd_soc_register_codec() return = %d\n", __func__, ret);

	return 0;
err_soc:
	kfree(driver_data);
	return ret;

}

static int ak4951_i2c_remove(struct i2c_client *client)
{
	struct ak4951_driver_data *driver_data;

	dev_dbg(&client->dev, "ak4951.c: ak4951_i2c_remove\n");

	driver_data = dev_get_drvdata(&client->dev);

	snd_soc_unregister_codec(&client->dev);

	kfree(driver_data);

	return 0;
}

static const struct i2c_device_id ak4951_i2c_id[] = {
	{AK4951_DEVICE_NAME, 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, ak4951_i2c_id);

static struct i2c_driver ak4951_i2c_driver = {
	.probe = ak4951_i2c_probe,
	.remove = ak4951_i2c_remove,

	.id_table = ak4951_i2c_id,
	.driver = {
		.name = AK4951_DEVICE_NAME,
		.owner = THIS_MODULE,
	},
};

module_i2c_driver(ak4951_i2c_driver);

MODULE_DESCRIPTION("ASoC AK4951EN codec driver");
MODULE_LICENSE("GPL");

