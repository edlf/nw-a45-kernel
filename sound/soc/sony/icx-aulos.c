/*
 * icx-aulos.c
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

#include <linux/module.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/switch.h>
#include <sound/soc.h>

#include <sound/ak4497_dual.h>

#include <mach/mt_gpio.h>
#include <mach/eint.h>
#include <mach/mt_clkmgr.h>
#include <mach/mt_pm_ldo.h>
#include <mach/icx_pm_helper.h>

#include "mt_auxadc.h"
#include "../mediatek/mt8590/mt8590-afe-reg.h"
#include "../mediatek/mt8590/mt8590-afe.h"
#include "../mediatek/mt8590/mt8590-dai.h"
#include "../../../arch/arm/mach-mt8590/include/mach/mt_idle.h"

#ifdef CONFIG_REGMON_DEBUG
#include <mach/regmon.h>
#include "../mediatek/mt8590/mt8590-afe-regmon.h"
#endif

#include "icx-aulos.h"

/* #define TRACE_PRINT_ON */
#define TRACE_TAG "####### "

/* trace print macro */
#ifdef TRACE_PRINT_ON
	#define print_trace(fmt, args...) pr_info(TRACE_TAG "" fmt, ##args)
#else
	#define print_trace(fmt, args...) pr_debug(TRACE_TAG "" fmt, ##args)
#endif

#define ICX_AULOS_GPIO_MODE_I2S      1
#define ICX_AULOS_GPIO_MODE_GPIO     0

#define ICX_AULOS_FS44100       0
#define ICX_AULOS_FS48000       1
#define ICX_AULOS_FS192000      2

#define ICX_AULOS_JACK_SE_INSERTED      0x00000001
#define ICX_AULOS_JACK_BTL_INSERTED     0x00000002
#define ICX_AULOS_JACK_MAX              0x00000003

#define ICX_AULOS_VOLUME_ZERO           0x00000000
#define ICX_AULOS_VOLUME_OTHER          0x00000001

#define ICX_AULOS_MUTE_ON       1
#define ICX_AULOS_MUTE_OFF      0

#define ICX_AULOS_GAIN_HIGH     1
#define ICX_AULOS_GAIN_NORMAL   0

#define ICX_AULOS_POWER_ON      true
#define ICX_AULOS_POWER_OFF     false

#define ICX_AULOS_STATE_NORMAL  0
#define ICX_AULOS_STATE_OC      1

#define ICX_AULOS_POWER_DELAY   100 /* 100ms             */
#define ICX_AULOS_POWER_RETRY   100 /* 10s = 100ms * 100 */

#define ICX_AULOS_OUT_SE  0
#define ICX_AULOS_OUT_BTL 1

#define ICX_AULOS_JACK_DEBOUNCE_MS      256
#define ICX_AULOS_VOLUME_DEBOUNCE_MS    256

#define ICX_AULOS_FILTER_NUM    6

static const unsigned int icx_aulos_filter_table[ICX_AULOS_FILTER_NUM] = {
	0x00, /* Sharp roll-off             */
	0x01, /* Slow roll-off              */
	0x02, /* Short delay sharp roll-off */
	0x03, /* Short delay slow roll-off  */
	0x04, /* Super Slow roll Off        */
	0x06, /* Low dispersion Shot delay  */
};

#define ICX_AULOS_OC_MONITORING_OFF             0
#define ICX_AULOS_OC_MONITORING_ON              1
#define ICX_AULOS_OC_MONITORING_FORCE_STOP      2

#define ICX_AULOS_OC_PERIOD_APWR_XPG            1000  /* 1s */
#define ICX_AULOS_OC_COUNT_APWR_XPG             5
#define ICX_AULOS_OC_PERIOD_HPAMP_ERR_XDET      20    /* 20ms */
#define ICX_AULOS_OC_COUNT_HPAMP_ERR_XDET       1

#define ICX_AULOS_THERMAL_NORMAL        0
#define ICX_AULOS_THERMAL_WARNING       1
#define ICX_AULOS_THERMAL_DANGER        2

#define ICX_AULOS_THERMAL_THRESHOLD     1464 /* 85 degree Celsius */
#define ICX_AULOS_THERMAL_ADC_CH_L      2
#define ICX_AULOS_THERMAL_ADC_CH_R      3
#define ICX_AULOS_THERMAL_REPORT_PERIOD 5000 /* 5s */
#define ICX_AULOS_THERMAL_COUNT         2 /* 3(0-2) times */

#define ICX_AULOS_MUTE_ON_PERIOD        70

struct icx_aulos_data {
	struct device *dev;

	unsigned int power;
	unsigned int is_suspend;
	unsigned int hmute_se;
	unsigned int hmute_btl;
	unsigned int gain;
	unsigned int hpamp;
	unsigned int filter;
	unsigned int overcurrent_period;
	unsigned int overcurrent_count_limit;
	unsigned int overcurrent_count;
	unsigned int thermal_count;
	unsigned int thermal_threshold;
	unsigned int dsdmute;
	unsigned int xpg_wait_ms;

	bool xpg_extra_wait;

	int          gpio_hpamp_err_det;
	int          irq_hpamp_err_det;
	unsigned int irq_hpamp_err_det_sens;
	unsigned int irq_hpamp_err_det_trig;
	int          hpamp_err_det;

	struct mutex pwr_mutex;
	struct mutex suspend_mutex;
	struct mutex hmute_mutex;
	struct mutex hpamp_mutex;
	struct mutex filter_mutex;
	struct mutex smute_mutex;
	spinlock_t overcurrent_lock;

	struct workqueue_struct *icx_aulos_wq;
	struct work_struct       jack_work;
	struct work_struct       volume_work;
	struct delayed_work      overcurrent_work;
	struct delayed_work      thermal_report_work;
	struct delayed_work      mute_on_work;

	struct switch_dev jack_switch_dev;
	struct switch_dev volume_switch_dev;
	struct switch_dev overcurrent_switch_dev;
	struct switch_dev thermal_switch_dev;

	struct snd_soc_codec *codec;
	struct snd_soc_dai *dai;
};

/* only used in irq handler */
static struct icx_aulos_data *icx_aulos_drvdata;

static void icx_aulos_set_overcurrent_monitoring(struct icx_aulos_data *aulos,
								    int onoff)
{
	switch (onoff) {
	case ICX_AULOS_OC_MONITORING_OFF:
		mt_eint_mask(aulos->irq_hpamp_err_det);
		cancel_delayed_work(&aulos->overcurrent_work);
		break;

	case ICX_AULOS_OC_MONITORING_ON:
		if (aulos->gpio_hpamp_err_det == APWR_XPG)
			mt_eint_set_polarity(aulos->irq_hpamp_err_det,
					     MT_EINT_POL_POS);

		mt_eint_ack(aulos->irq_hpamp_err_det);
		mt_eint_unmask(aulos->irq_hpamp_err_det);
		break;

	case ICX_AULOS_OC_MONITORING_FORCE_STOP:
		if (aulos->gpio_hpamp_err_det == APWR_XPG) {
			mt_eint_mask(aulos->irq_hpamp_err_det);
			cancel_delayed_work(&aulos->overcurrent_work);

			mt_eint_set_polarity(aulos->irq_hpamp_err_det,
					     MT_EINT_POL_NEG);

			mt_eint_ack(aulos->irq_hpamp_err_det);
			mt_eint_unmask(aulos->irq_hpamp_err_det);
		}
		break;

	default:
		break;
	}
}

static int icx_aulos_get_thermal_raw(struct icx_aulos_data *aulos,
					     int *ad_l, int *ad_r)
{
	int data[4] = {0, 0, 0, 0};
	int rv;

	rv = IMM_GetOneChannelValue(ICX_AULOS_THERMAL_ADC_CH_L, data, ad_l);
	if (rv) {
		dev_err(aulos->dev,
			"%s() err=%d: failed to get temperature of AMP_L\n",
			__func__, rv);
		return rv;
	}

	rv = IMM_GetOneChannelValue(ICX_AULOS_THERMAL_ADC_CH_R, data, ad_r);
	if (rv) {
		dev_err(aulos->dev,
			"%s() err=%d: failed to get temperature of AMP_R\n",
			__func__, rv);
		return rv;
	}

	return 0;
}

static int icx_aulos_get_thermal_report(struct icx_aulos_data *aulos)
{
	int therm_l, therm_r;
	int rv = ICX_AULOS_THERMAL_NORMAL;

	rv = icx_aulos_get_thermal_raw(aulos, &therm_l, &therm_r);
	if (rv) {
		dev_err(aulos->dev,
			"%s() err=%d: failed to get temperature\n",
			__func__, rv);
		return ICX_AULOS_THERMAL_DANGER;
	}

	if ((therm_l < aulos->thermal_threshold) ||
	    (therm_r < aulos->thermal_threshold)) {
		dev_err(aulos->dev,
			"%s() thr=%d:L=%d,R=%d\n",
			__func__, aulos->thermal_threshold, therm_l, therm_r);
		rv = ICX_AULOS_THERMAL_DANGER;
	}

	return rv;
}

static int icx_aulos_switch_dev_register(struct icx_aulos_data *aulos)
{
	int rv;

	aulos->jack_switch_dev.name = "aulos_jack";
	rv = switch_dev_register(&aulos->jack_switch_dev);
	if (rv)
		return rv;

	aulos->volume_switch_dev.name = "aulos_volume",
	rv = switch_dev_register(&aulos->volume_switch_dev);
	if (rv)
		return rv;

	aulos->overcurrent_switch_dev.name = "aulos_overcurrent",
	rv = switch_dev_register(&aulos->overcurrent_switch_dev);
	if (rv)
		return rv;

	aulos->thermal_switch_dev.name = "aulos_thermal",
	rv = switch_dev_register(&aulos->thermal_switch_dev);
	if (rv)
		return rv;

	return 0;
}

static void icx_aulos_switch_dev_unregister(struct icx_aulos_data *aulos)
{
	if (dev_get_drvdata(aulos->jack_switch_dev.dev) != NULL)
		switch_dev_unregister(&aulos->jack_switch_dev);

	if (dev_get_drvdata(aulos->volume_switch_dev.dev) != NULL)
		switch_dev_unregister(&aulos->volume_switch_dev);

	if (dev_get_drvdata(aulos->overcurrent_switch_dev.dev) != NULL)
		switch_dev_unregister(&aulos->overcurrent_switch_dev);

	if (dev_get_drvdata(aulos->thermal_switch_dev.dev) != NULL)
		switch_dev_unregister(&aulos->thermal_switch_dev);
}

static void jack_work_func(struct work_struct *work)
{
	struct icx_aulos_data *aulos = container_of(
		work, struct icx_aulos_data, jack_work);
	int state = 0;

	if (!mt_get_gpio_in(DA_HP_XDET))
		state = ICX_AULOS_JACK_SE_INSERTED;

	if (mt_get_gpio_in(HP_BTL_DET))
		state |= ICX_AULOS_JACK_BTL_INSERTED;

	switch_set_state(&aulos->jack_switch_dev, state);

	print_trace("%s() jack:0x%08x\n", __func__, state);
}

static void volume_work_func(struct work_struct *work)
{
	struct icx_aulos_data *aulos = container_of(
		work, struct icx_aulos_data, volume_work);
	int state = ICX_AULOS_VOLUME_ZERO;

	if (mt_get_gpio_in(VOL_XDET))
		state = ICX_AULOS_VOLUME_OTHER;

	switch_set_state(&aulos->volume_switch_dev, state);

	print_trace("%s() volume:0x%08x\n", __func__, state);
}

static void overcurrent_work_func(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct icx_aulos_data *aulos = container_of(
		dwork, struct icx_aulos_data, overcurrent_work);
	int err_det = aulos->hpamp_err_det;
	unsigned int overcurrent_count;
	unsigned long flags;

	spin_lock_irqsave(&aulos->overcurrent_lock, flags);
	mutex_lock(&aulos->pwr_mutex);

	if (aulos->power &&
	   (mt_get_gpio_in(aulos->gpio_hpamp_err_det) == err_det)) {
		if (aulos->overcurrent_count < aulos->overcurrent_count_limit)
			aulos->overcurrent_count++;
	} else {
		aulos->overcurrent_count = 0;
	}
	overcurrent_count = aulos->overcurrent_count;

	mutex_unlock(&aulos->pwr_mutex);
	spin_unlock_irqrestore(&aulos->overcurrent_lock, flags);

	if (overcurrent_count >= aulos->overcurrent_count_limit) {
		dev_err(aulos->dev, "%s() overcurrent occured\n", __func__);

		switch_set_state(&aulos->overcurrent_switch_dev,
				 ICX_AULOS_STATE_OC);
	} else if (overcurrent_count == 0) {
		dev_err(aulos->dev, "%s() overcurrent solved\n", __func__);

		switch_set_state(&aulos->overcurrent_switch_dev,
				 ICX_AULOS_STATE_NORMAL);
	} else {
		dev_err(aulos->dev, "%s(): overcurrent is detected(%d)\n",
			__func__, overcurrent_count);

		queue_delayed_work(aulos->icx_aulos_wq,
				   &aulos->overcurrent_work,
				   msecs_to_jiffies(aulos->overcurrent_period));
	}

	return;
}

static void thermal_report_work_func(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct icx_aulos_data *aulos = container_of(
		dwork, struct icx_aulos_data, thermal_report_work);
	int report = 0;

	report = icx_aulos_get_thermal_report(aulos);

	mutex_lock(&aulos->suspend_mutex);

	if (!aulos->is_suspend) {
		if (report == ICX_AULOS_THERMAL_DANGER) {
			if (aulos->thermal_count < ICX_AULOS_THERMAL_COUNT) {
				aulos->thermal_count++;

				dev_err(aulos->dev,
					"%s() overheat is detected(%d)\n",
					__func__, aulos->thermal_count);
			} else {
				dev_err(aulos->dev,
					"%s() overheat occured\n", __func__);

				switch_set_state(&aulos->thermal_switch_dev,
						 report);
			}

		} else {
			if (aulos->thermal_count)
				dev_err(aulos->dev,
					"%s() overheat solved(status=%d)\n",
					__func__, report);

			switch_set_state(&aulos->thermal_switch_dev, report);
			aulos->thermal_count = 0;
		}

		queue_delayed_work(
			aulos->icx_aulos_wq,
			&aulos->thermal_report_work,
			msecs_to_jiffies(ICX_AULOS_THERMAL_REPORT_PERIOD));
	}

	mutex_unlock(&aulos->suspend_mutex);

	return;
}

static void eint_registration(int gpio, int irq, void (EINT_FUNC_PTR)(void))
{
	int flag;

	if (mt_get_gpio_in(gpio))
		flag = EINTF_TRIGGER_LOW;
	else
		flag = EINTF_TRIGGER_HIGH;

	mt_eint_registration(irq, flag, EINT_FUNC_PTR, 1);
}

static void eint_set_polarity(int gpio, int irq)
{
	if (mt_get_gpio_in(gpio))
		mt_eint_set_polarity(irq, MT_POLARITY_LOW);
	else
		mt_eint_set_polarity(irq, MT_POLARITY_HIGH);
}

static void jack_se_irq_handler(void)
{
	struct icx_aulos_data *aulos = icx_aulos_drvdata;

	print_trace("%s()\n", __func__);

	eint_set_polarity(DA_HP_XDET, EINT_DA_HP_XDET);

	queue_work(aulos->icx_aulos_wq, &aulos->jack_work);
}

static void jack_btl_irq_handler(void)
{
	struct icx_aulos_data *aulos = icx_aulos_drvdata;

	print_trace("%s()\n", __func__);

	eint_set_polarity(HP_BTL_DET, EINT_HP_BTL_DET);

	queue_work(aulos->icx_aulos_wq, &aulos->jack_work);
}

int icx_aulos_mute_on_trigger(void)
{
	print_trace("%s()\n", __func__);

	queue_delayed_work(icx_aulos_drvdata->icx_aulos_wq,
			&icx_aulos_drvdata->mute_on_work,
			msecs_to_jiffies(ICX_AULOS_MUTE_ON_PERIOD));

	return 0;
}
EXPORT_SYMBOL(icx_aulos_mute_on_trigger);

static void volume_irq_handler(void)
{
	struct icx_aulos_data *aulos = icx_aulos_drvdata;

	print_trace("%s()\n", __func__);

	eint_set_polarity(VOL_XDET, EINT_VOL_XDET);

	queue_work(aulos->icx_aulos_wq, &aulos->volume_work);
}

static void hpamp_err_det_irq_handler(void)
{
	struct icx_aulos_data *aulos = icx_aulos_drvdata;
	unsigned int pol;
	unsigned long flags;

	print_trace("%s()\n", __func__);

	if (aulos->gpio_hpamp_err_det == APWR_XPG) {
		pol = mt_eint_get_polarity(aulos->irq_hpamp_err_det);
		if (pol == MT_EINT_POL_NEG) {
			mt_eint_set_polarity(aulos->irq_hpamp_err_det,
					     MT_EINT_POL_POS);
			return;
		}
	}

	cancel_delayed_work(&aulos->overcurrent_work);

	spin_lock_irqsave(&aulos->overcurrent_lock, flags);
	aulos->overcurrent_count = 0;
	spin_unlock_irqrestore(&aulos->overcurrent_lock, flags);

	queue_delayed_work(aulos->icx_aulos_wq,
			   &aulos->overcurrent_work,
			   msecs_to_jiffies(aulos->overcurrent_period));
}

static int icx_aulos_irq_register(struct icx_aulos_data *aulos)
{
	print_trace("%s()\n", __func__);

	/* SE */
	mt_eint_set_sens(EINT_DA_HP_XDET, MT_LEVEL_SENSITIVE);
	mt_eint_set_hw_debounce(EINT_DA_HP_XDET, ICX_AULOS_JACK_DEBOUNCE_MS);
	eint_registration(DA_HP_XDET, EINT_DA_HP_XDET, jack_se_irq_handler);

	/* BTL */
	mt_eint_set_sens(EINT_HP_BTL_DET, MT_LEVEL_SENSITIVE);
	mt_eint_set_hw_debounce(EINT_HP_BTL_DET, ICX_AULOS_JACK_DEBOUNCE_MS);
	eint_registration(HP_BTL_DET, EINT_HP_BTL_DET, jack_btl_irq_handler);

	/* volume 0 */
	mt_eint_set_sens(EINT_VOL_XDET, MT_LEVEL_SENSITIVE);
	mt_eint_set_hw_debounce(EINT_VOL_XDET, ICX_AULOS_VOLUME_DEBOUNCE_MS);
	eint_registration(VOL_XDET, EINT_VOL_XDET, volume_irq_handler);

	/* over current */
	mt_eint_set_sens(aulos->irq_hpamp_err_det,
			 aulos->irq_hpamp_err_det_sens);
	mt_eint_set_hw_debounce(aulos->irq_hpamp_err_det,
				ICX_AULOS_VOLUME_DEBOUNCE_MS);
	mt_eint_registration(aulos->irq_hpamp_err_det,
			     aulos->irq_hpamp_err_det_trig,
			     hpamp_err_det_irq_handler,
			     1);
	icx_aulos_set_overcurrent_monitoring(aulos,
					     ICX_AULOS_OC_MONITORING_OFF);

	return 0;
}

static void icx_aulos_irq_unregister(struct icx_aulos_data *aulos)
{
	print_trace("%s()\n", __func__);

	mt_eint_registration(aulos->irq_hpamp_err_det,
			     EINTF_TRIGGER_LOW, NULL, 0);
	mt_eint_registration(EINT_VOL_XDET, EINTF_TRIGGER_LOW, NULL, 0);
	mt_eint_registration(EINT_DA_HP_XDET, EINTF_TRIGGER_LOW, NULL, 0);
	mt_eint_registration(EINT_HP_BTL_DET, EINTF_TRIGGER_LOW, NULL, 0);
}

static int icx_aulos_set_i2s_pin(unsigned int mode)
{
	print_trace("%s(%d)\n", __func__, mode);

	if (ICX_AULOS_GPIO_MODE_I2S == mode) {
		mt_set_gpio_mode(I2S0_DATA_OUT, GPIO_MODE_01);
		mt_set_gpio_mode(I2S0_DATA_IN, GPIO_MODE_01);
		mt_set_gpio_mode(I2S0_DATA_BCK, GPIO_MODE_01);
		mt_set_gpio_mode(I2S1_DATA_OUT, GPIO_MODE_01);
		mt_set_gpio_mode(I2S1_DATA_BCK, GPIO_MODE_01);
		mt_set_gpio_mode(I2S1_DATA_LRCK, GPIO_MODE_01);
	} else if (ICX_AULOS_GPIO_MODE_GPIO == mode) {
		mt_set_gpio_mode(I2S0_DATA_OUT, GPIO_MODE_00);
		mt_set_gpio_dir(I2S0_DATA_OUT, GPIO_DIR_OUT);
		mt_set_gpio_out(I2S0_DATA_OUT, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(I2S0_DATA_OUT, GPIO_PULL_DISABLE);
		mt_set_gpio_pull_select(I2S0_DATA_OUT, GPIO_PULL_DOWN);

		mt_set_gpio_mode(I2S0_DATA_IN, GPIO_MODE_00);
		mt_set_gpio_dir(I2S0_DATA_IN, GPIO_DIR_OUT);
		mt_set_gpio_out(I2S0_DATA_IN, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(I2S0_DATA_IN, GPIO_PULL_DISABLE);
		mt_set_gpio_pull_select(I2S0_DATA_IN, GPIO_PULL_DOWN);

		mt_set_gpio_mode(I2S0_DATA_BCK, GPIO_MODE_00);
		mt_set_gpio_dir(I2S0_DATA_BCK, GPIO_DIR_OUT);
		mt_set_gpio_out(I2S0_DATA_BCK, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(I2S0_DATA_BCK, GPIO_PULL_DISABLE);
		mt_set_gpio_pull_select(I2S0_DATA_BCK, GPIO_PULL_DOWN);

		mt_set_gpio_mode(I2S1_DATA_OUT, GPIO_MODE_00);
		mt_set_gpio_dir(I2S1_DATA_OUT, GPIO_DIR_OUT);
		mt_set_gpio_out(I2S1_DATA_OUT, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(I2S1_DATA_OUT, GPIO_PULL_DISABLE);
		mt_set_gpio_pull_select(I2S1_DATA_OUT, GPIO_PULL_DOWN);

		mt_set_gpio_mode(I2S1_DATA_BCK, GPIO_MODE_00);
		mt_set_gpio_dir(I2S1_DATA_BCK, GPIO_DIR_OUT);
		mt_set_gpio_out(I2S1_DATA_BCK, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(I2S1_DATA_BCK, GPIO_PULL_DISABLE);
		mt_set_gpio_pull_select(I2S1_DATA_BCK, GPIO_PULL_DOWN);

		mt_set_gpio_mode(I2S1_DATA_LRCK, GPIO_MODE_00);
		mt_set_gpio_dir(I2S1_DATA_LRCK, GPIO_DIR_OUT);
		mt_set_gpio_out(I2S1_DATA_LRCK, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(I2S1_DATA_LRCK, GPIO_PULL_DISABLE);
		mt_set_gpio_pull_select(I2S1_DATA_LRCK, GPIO_PULL_DOWN);
	}

	return 0;
}

static int icx_aulos_hw_init(struct icx_aulos_data *aulos)
{
	print_trace("%s()\n", __func__);

	icx_aulos_set_i2s_pin(ICX_AULOS_GPIO_MODE_GPIO);

	mt_set_gpio_mode(AUD_EXT_CK1, GPIO_MODE_01);

	mt_set_gpio_dir(APWR_EN, GPIO_DIR_OUT);
	mt_set_gpio_out(APWR_EN, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(APWR_EN, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(APWR_EN, GPIO_PULL_DOWN);

	mt_set_gpio_dir(APWR_EN2, GPIO_DIR_OUT);
	mt_set_gpio_out(APWR_EN2, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(APWR_EN2, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(APWR_EN2, GPIO_PULL_DOWN);

	mt_set_gpio_dir(APWR_XPG, GPIO_DIR_IN);
	mt_set_gpio_out(APWR_XPG, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(APWR_XPG, GPIO_PULL_ENABLE);
	mt_set_gpio_pull_select(APWR_XPG, GPIO_PULL_UP);

	mt_set_gpio_dir(CLKGEN_XRST, GPIO_DIR_OUT);
	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(CLKGEN_XRST, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(CLKGEN_XRST, GPIO_PULL_DOWN);

	mt_set_gpio_dir(OSC_FS441_EN, GPIO_DIR_OUT);
	mt_set_gpio_out(OSC_FS441_EN, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(OSC_FS441_EN, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(OSC_FS441_EN, GPIO_PULL_DOWN);

	mt_set_gpio_dir(OSC_FS48_EN, GPIO_DIR_OUT);
	mt_set_gpio_out(OSC_FS48_EN, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(OSC_FS48_EN, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(OSC_FS48_EN, GPIO_PULL_DOWN);

	mt_set_gpio_dir(DA_HP_XDET, GPIO_DIR_IN);
	mt_set_gpio_out(DA_HP_XDET, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(DA_HP_XDET, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(DA_HP_XDET, GPIO_PULL_DOWN);

	mt_set_gpio_dir(HP_BTL_DET, GPIO_DIR_IN);
	mt_set_gpio_out(HP_BTL_DET, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(HP_BTL_DET, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(HP_BTL_DET, GPIO_PULL_DOWN);

	mt_set_gpio_dir(HP_SE_MUTE_ON, GPIO_DIR_OUT);
	mt_set_gpio_out(HP_SE_MUTE_ON, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(HP_SE_MUTE_ON, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(HP_SE_MUTE_ON, GPIO_PULL_DOWN);

	mt_set_gpio_dir(HP_SE_MUTE_OFF, GPIO_DIR_OUT);
	mt_set_gpio_out(HP_SE_MUTE_OFF, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(HP_SE_MUTE_OFF, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(HP_SE_MUTE_OFF, GPIO_PULL_DOWN);

	mt_set_gpio_dir(HP_BTL_MUTE_ON, GPIO_DIR_OUT);
	mt_set_gpio_out(HP_BTL_MUTE_ON, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(HP_BTL_MUTE_ON, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(HP_BTL_MUTE_ON, GPIO_PULL_DOWN);

	mt_set_gpio_dir(HP_BTL_MUTE_OFF, GPIO_DIR_OUT);
	mt_set_gpio_out(HP_BTL_MUTE_OFF, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(HP_BTL_MUTE_OFF, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(HP_BTL_MUTE_OFF, GPIO_PULL_DOWN);

	mt_set_gpio_dir(GAIN_LEVEL, GPIO_DIR_OUT);
	mt_set_gpio_out(GAIN_LEVEL, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(GAIN_LEVEL, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(GAIN_LEVEL, GPIO_PULL_DOWN);

	mt_set_gpio_dir(VOL_XDET, GPIO_DIR_IN);
	mt_set_gpio_out(VOL_XDET, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(VOL_XDET, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(VOL_XDET, GPIO_PULL_DOWN);

	mt_set_gpio_dir(DA_SHUNT_MUTE_ON, GPIO_DIR_OUT);
	mt_set_gpio_out(DA_SHUNT_MUTE_ON, GPIO_OUT_ZERO);
	mt_set_gpio_pull_enable(DA_SHUNT_MUTE_ON, GPIO_PULL_DISABLE);
	mt_set_gpio_pull_select(DA_SHUNT_MUTE_ON, GPIO_PULL_DOWN);

	if (aulos->gpio_hpamp_err_det != APWR_XPG) {
		mt_set_gpio_dir(aulos->gpio_hpamp_err_det, GPIO_DIR_IN);
		mt_set_gpio_out(aulos->gpio_hpamp_err_det, GPIO_OUT_ZERO);
		mt_set_gpio_pull_enable(aulos->gpio_hpamp_err_det,
					GPIO_PULL_ENABLE);
		mt_set_gpio_pull_select(aulos->gpio_hpamp_err_det,
					GPIO_PULL_UP);
	}

	return 0;
}

static int icx_aulos_put_hmute_se_set(struct icx_aulos_data *aulos, unsigned int mute)
{
	int pin = mute ? HP_SE_MUTE_ON : HP_SE_MUTE_OFF;;

	print_trace("%s(%d)\n", __func__, mute);

	mutex_lock(&aulos->hmute_mutex);
	mt_set_gpio_out(pin, GPIO_OUT_ONE);
	usleep_range(15000, 16000);
	mt_set_gpio_out(pin, GPIO_OUT_ZERO);

	aulos->hmute_se = mute;
	mutex_unlock(&aulos->hmute_mutex);

	return 0;
}

static int icx_aulos_put_hmute_btl_set(struct icx_aulos_data *aulos, unsigned int mute)
{
	int pin = mute ? HP_BTL_MUTE_ON : HP_BTL_MUTE_OFF;;

	print_trace("%s(%d)\n", __func__, mute);

	mutex_lock(&aulos->hmute_mutex);
	mt_set_gpio_out(pin, GPIO_OUT_ONE);
	usleep_range(15000, 16000);
	mt_set_gpio_out(pin, GPIO_OUT_ZERO);

	aulos->hmute_btl = mute;
	mutex_unlock(&aulos->hmute_mutex);

	return 0;
}

int icx_aulos_force_stop(void)
{
	struct icx_aulos_data *aulos = icx_aulos_drvdata;

	mutex_lock(&aulos->pwr_mutex);

	if (aulos->power)
		icx_aulos_set_overcurrent_monitoring(aulos,
			ICX_AULOS_OC_MONITORING_FORCE_STOP);

	mutex_unlock(&aulos->pwr_mutex);

	icx_aulos_put_hmute_se_set(aulos, ICX_AULOS_MUTE_ON);
	icx_aulos_put_hmute_btl_set(aulos, ICX_AULOS_MUTE_ON);

	icx_aulos_set_i2s_pin(ICX_AULOS_GPIO_MODE_GPIO);

	return 0;
}
EXPORT_SYMBOL(icx_aulos_force_stop);

static int icx_aulos_dsdmute_on(struct snd_soc_dai *dai)
{
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->smute_mutex);

	afe_msk_write(DSD_ENC_CON0, 1, 0x00000001);
	aulos->dsdmute = ICX_AULOS_MUTE_ON;

	mutex_unlock(&aulos->smute_mutex);

	return 0;
}

static int icx_aulos_dsdmute_off(struct snd_soc_dai *dai)
{
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->smute_mutex);

	afe_msk_write(DSD_ENC_CON0, 0, 0x00000001);
	aulos->dsdmute = ICX_AULOS_MUTE_OFF;

	mutex_unlock(&aulos->smute_mutex);

	return 0;
}

static void mute_on_work_func(struct work_struct *work)
{
	struct icx_aulos_data *aulos = container_of(
		work, struct icx_aulos_data, mute_on_work);

	print_trace("%s()\n", __func__);

	icx_aulos_dsdmute_on(aulos->dai);
}

static void icx_aulos_set_mclk(unsigned int mclk_div, unsigned int fs)
{
	unsigned int mclk_reg = 0;
	unsigned int mclk_msk = AUD_A2SYS_K1_MASK | AUD_A1SYS_K1_MASK;

	if (ICX_AULOS_FS192000 == fs) {
		/* Since only fs=192kHz has noise at CLK_AUDDIV_0[23:16]=0x01, */
		/* CLK_AUDDIV_0[23:16] is change to 0x00. */
		mclk_reg = (mclk_div << 24) | (0 << 16);
	} else {
		mclk_reg = (mclk_div << 24) | (mclk_div << 16);
	}

	if ((afe_read(CLK_AUDDIV_3) & 0x00000021) != 0x00000021 ||
	    (afe_read(CLK_AUDDIV_0) & 0x03030000) != mclk_reg) {
		/* a1sys is on, a2sys is off */
		afe_msk_write(ASYS_TOP_CON, 0x01, A1SYS_TIMING_ON_MASK);
		usleep_range(1000, 1200);
		/* a2sys clock_off is enable */
		afe_msk_write(CLK_AUDDIV_3, 0x1 << 22, 0x1 << 22);
		udelay(1);
		/* a1sys select internal APLL1 */
		afe_msk_write(CLK_AUDDIV_3, 0x1 << 0, AUD_MUX1_CLK_MASK);
		/* a2sys select ext_clk1 */
		afe_msk_write(CLK_AUDDIV_3, 0x4 << 3, AUD_MUX2_CLK_MASK);
		/* clock divide */
		afe_msk_write(CLK_AUDDIV_0, mclk_reg, mclk_msk);
		/* a2sys clock_off is disable */
		afe_msk_write(CLK_AUDDIV_3, 0x0 << 22, 0x1 << 22);
		/* a1sys is on, a2sys is on */
		afe_msk_write(ASYS_TOP_CON,
			      A1SYS_TIMING_ON,
			      A1SYS_TIMING_ON_MASK);
		usleep_range(1000, 1200);
	}

	if (ICX_AULOS_FS44100 == fs) {
		mt_set_gpio_out(OSC_FS48_EN, GPIO_OUT_ZERO);
		usleep_range(1000, 1200);
		mt_set_gpio_out(OSC_FS441_EN, GPIO_OUT_ONE);
	} else {
		mt_set_gpio_out(OSC_FS441_EN, GPIO_OUT_ZERO);
		usleep_range(1000, 1200);
		mt_set_gpio_out(OSC_FS48_EN, GPIO_OUT_ONE);
	}

	return;
}

static int icx_aulos_wait_xpg(int onoff)
{
	int i;
	int rv = 0;

	for (i = 0; i < ICX_AULOS_POWER_RETRY; i++) {
		if (mt_get_gpio_in(APWR_XPG) == onoff)
			break;

		msleep(ICX_AULOS_POWER_DELAY);
	}

	if (i >= ICX_AULOS_POWER_RETRY)
		rv = -EAGAIN;

	return rv;
}

static int icx_aulos_power_on(struct snd_soc_dai *dai)
{
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	struct snd_soc_codec *codec = dai->codec;
	int rv = 0;

	print_trace("%s() power=%d\n", __func__, GPIO_OUT_ONE);

	mutex_lock(&aulos->pwr_mutex);

	if (aulos->power) {
		dev_dbg(codec->dev, "%s already on, skip\n", __func__);
		goto out;
	}

	if (!hwPowerOn(MT6323_POWER_LDO_VMCH, VOL_3300, "VMCH"))
		dev_err(codec->dev, "%s Failed to power on MT6323_POWER_LDO_VMCH on\n",
			__func__);

	icx_aulos_put_hmute_btl_set(aulos, ICX_AULOS_MUTE_ON);
	icx_aulos_put_hmute_se_set(aulos, ICX_AULOS_MUTE_ON);

	mt_set_gpio_out(APWR_EN, GPIO_OUT_ONE);
	mt_set_gpio_out(APWR_EN2, GPIO_OUT_ONE);

	rv = icx_aulos_wait_xpg(GPIO_OUT_ZERO);
	if (rv < 0) {
		dev_err(codec->dev, "%s xpg does not respond\n", __func__);

		/* Disable APWR pin for safe */
		mt_set_gpio_out(APWR_EN, GPIO_OUT_ZERO);
		mt_set_gpio_out(APWR_EN2, GPIO_OUT_ZERO);

		goto out;
	}

	if (aulos->xpg_extra_wait) {
		dev_info(codec->dev, "%s xpg extra wait %d ms\n",
				    __func__, aulos->xpg_wait_ms);
		msleep(aulos->xpg_wait_ms);
	}
	msleep(3300);

	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ONE);

	icx_aulos_dsdmute_on(dai);

	usleep_range(1000, 1100);
	snd_soc_dapm_force_enable_pin(&codec->dapm, "DAC Power");
	snd_soc_dapm_sync(&codec->dapm);

	aulos->power = 1;

	icx_aulos_set_i2s_pin(ICX_AULOS_GPIO_MODE_I2S);

	icx_aulos_set_overcurrent_monitoring(aulos,
			ICX_AULOS_OC_MONITORING_ON);
out:
	mutex_unlock(&aulos->pwr_mutex);

	return rv;
}

static int icx_aulos_power_off(struct snd_soc_dai *dai)
{
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	struct snd_soc_codec *codec = dai->codec;
	int rv = 0;

	print_trace("%s() power=%d\n", __func__, GPIO_OUT_ZERO);

	mutex_lock(&aulos->pwr_mutex);

	if (!aulos->power) {
		dev_dbg(codec->dev, "%s already off, skip\n", __func__);
		goto out;
	}

	icx_aulos_set_i2s_pin(ICX_AULOS_GPIO_MODE_GPIO);
	usleep_range(1000, 1100);

	icx_aulos_set_overcurrent_monitoring(aulos,
		       ICX_AULOS_OC_MONITORING_OFF);

	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ONE);
	mt_set_gpio_out(OSC_FS441_EN, GPIO_OUT_ZERO);
	mt_set_gpio_out(OSC_FS48_EN, GPIO_OUT_ZERO);
	usleep_range(10000, 11000);
	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ZERO);

	snd_soc_dapm_disable_pin(&codec->dapm, "DAC Power");
	snd_soc_dapm_sync(&codec->dapm);

	mt_set_gpio_out(APWR_EN, GPIO_OUT_ZERO);
	mt_set_gpio_out(APWR_EN2, GPIO_OUT_ZERO);

	msleep(200);
	rv = icx_aulos_wait_xpg(GPIO_OUT_ONE);
	if (rv < 0) {
		dev_err(codec->dev, "%s xpg does not respond\n", __func__);
		goto out;
	}

	if (aulos->xpg_extra_wait) {
		dev_info(codec->dev, "%s xpg extra wait 1000 ms\n", __func__);
		msleep(1000);
	}

	if (!hwPowerDown(MT6323_POWER_LDO_VMCH, "VMCH"))
		dev_err(codec->dev, "%s Failed to power down MT6323_POWER_LDO_VMCH\n",
			__func__);

	aulos->power = 0;

out:
	mutex_unlock(&aulos->pwr_mutex);

	return rv;
}

static int icx_aulos_set_gain(struct snd_soc_dai *dai, unsigned int gain)
{
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	struct snd_soc_codec *codec = dai->codec;
	int rv = 0;

	print_trace("%s() gain=%d\n", __func__, gain);

	mutex_lock(&aulos->pwr_mutex);

	if (aulos->power) {
		icx_aulos_set_overcurrent_monitoring(aulos,
			       ICX_AULOS_OC_MONITORING_OFF);

		snd_soc_dapm_disable_pin(&codec->dapm, "DAC Power");
		snd_soc_dapm_sync(&codec->dapm);

		mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ONE);
		mt_set_gpio_out(OSC_FS441_EN, GPIO_OUT_ZERO);
		mt_set_gpio_out(OSC_FS48_EN, GPIO_OUT_ZERO);
		usleep_range(10000, 11000);
		mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ZERO);

		if (gain == ICX_AULOS_GAIN_HIGH)
			mt_set_gpio_out(GAIN_LEVEL, GPIO_OUT_ONE);
		else
			mt_set_gpio_out(GAIN_LEVEL, GPIO_OUT_ZERO);
		msleep(150);

		rv = icx_aulos_wait_xpg(GPIO_OUT_ZERO);
		if (rv < 0) {
			dev_err(codec->dev, "%s xpg does not respond\n",
					     __func__);

			/* Disable APWR pin for safe */
			mt_set_gpio_out(APWR_EN, GPIO_OUT_ZERO);
			mt_set_gpio_out(APWR_EN2, GPIO_OUT_ZERO);

			goto out;
		}

		if (aulos->xpg_extra_wait) {
			dev_info(codec->dev, "%s xpg extra wait %d ms\n",
					    __func__, aulos->xpg_wait_ms);
			msleep(aulos->xpg_wait_ms);
		}
		msleep(3300);

		mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ONE);

		usleep_range(1000, 1100);
		snd_soc_dapm_force_enable_pin(&codec->dapm, "DAC Power");
		snd_soc_dapm_sync(&codec->dapm);

		icx_aulos_set_overcurrent_monitoring(aulos,
			        ICX_AULOS_OC_MONITORING_ON);
	} else {
		if (gain == ICX_AULOS_GAIN_HIGH)
			mt_set_gpio_out(GAIN_LEVEL, GPIO_OUT_ONE);
		else
			mt_set_gpio_out(GAIN_LEVEL, GPIO_OUT_ZERO);
	}

	aulos->gain = gain;

out:
	mutex_unlock(&aulos->pwr_mutex);

	return rv;
}

static void icx_aulos_output_setting(struct snd_soc_dai *dai,
					    unsigned int out)
{
	struct snd_soc_codec *codec = dai->codec;
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s() out=%d\n", __func__, out);

	mutex_lock(&aulos->hpamp_mutex);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL4,
			    AK4497_REG_CONTROL4_INVL_MSK, 0 << 7);
	snd_soc_update_bits(codec, AK4497_REG_CONTROL4,
			    AK4497_REG_CONTROL4_INVR_MSK, 1 << 6);

	if (ICX_AULOS_OUT_SE == out) {
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL4),
				    AK4497_REG_CONTROL4_INVL_MSK, 1 << 7);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL4),
				    AK4497_REG_CONTROL4_INVR_MSK, 0 << 6);
	} else if (ICX_AULOS_OUT_BTL == out) {
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL4),
				    AK4497_REG_CONTROL4_INVL_MSK, 0 << 7);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL4),
				    AK4497_REG_CONTROL4_INVR_MSK, 1 << 6);
	}

	aulos->hpamp = out;

	mutex_unlock(&aulos->hpamp_mutex);

	return;
}

static void icx_aulos_set_filter(struct snd_soc_dai *dai,
				    unsigned int filter)
{
	struct snd_soc_codec *codec = dai->codec;
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	unsigned int value = icx_aulos_filter_table[filter];

	print_trace("%s() value=0x%02x\n", __func__, value);

	mutex_lock(&aulos->filter_mutex);

	/* mute on may be necessary */

	/* set filter */
	snd_soc_update_bits(codec, AK4497_REG_CONTROL3,
			    AK4497_REG_CONTROL3_SLOW_MSK, value << 0);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL3),
			    AK4497_REG_CONTROL3_SLOW_MSK, value << 0);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
			    AK4497_REG_CONTROL2_SD_MSK, value << 4);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
			    AK4497_REG_CONTROL2_SD_MSK, value << 4);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL4,
			    AK4497_REG_CONTROL4_SSLOW_MSK, value >> 2);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL4),
			    AK4497_REG_CONTROL4_SSLOW_MSK, value >> 2);

	aulos->filter = filter;

	/* mute off may be necessary */

	mutex_unlock(&aulos->filter_mutex);

	return;
}

static void icx_aulos_set_extclk_to_a2sys(void)
{
	/* a2sys suppors both 44.1k and 48k domain */
	extclk_set.extclk_en = 1;
	extclk_set.clk_mux = 1;
}

static ssize_t pseudo_overcurrent_store(struct device *dev,
			     struct device_attribute *attr,
			      const char *buf, size_t size)
{
	struct snd_soc_card *card = dev_get_drvdata(dev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	long onoff;

	if (!buf)
		return -EINVAL;

	if (kstrtol(buf, 0, &onoff))
		return -EINVAL;

	print_trace("%s(%ld)\n", __func__, onoff);

	if (onoff) {
		if (aulos->gpio_hpamp_err_det == HPAMP_ERR_XDET) {
			mt_set_gpio_pull_select(aulos->gpio_hpamp_err_det,
						GPIO_PULL_DOWN);
		} else {
			mt_set_gpio_out(APWR_EN, GPIO_OUT_ZERO);
			mt_set_gpio_out(APWR_EN2, GPIO_OUT_ZERO);
		}
	} else {
		if (aulos->gpio_hpamp_err_det == HPAMP_ERR_XDET) {
			mt_set_gpio_pull_select(aulos->gpio_hpamp_err_det,
						GPIO_PULL_UP);
		} else {
			if (aulos->power) {
				mt_set_gpio_out(APWR_EN, GPIO_OUT_ONE);
				mt_set_gpio_out(APWR_EN2, GPIO_OUT_ONE);
			}
		}

		switch_set_state(&aulos->overcurrent_switch_dev, onoff);
	}

	return size;
}

static ssize_t thermal_threshold_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct snd_soc_card *card = dev_get_drvdata(dev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	if (!buf)
		return -EINVAL;

	print_trace("%s\n", __func__);

	return snprintf(buf, PAGE_SIZE, "%d\n", aulos->thermal_threshold);
}

static ssize_t thermal_threshold_store(struct device *dev,
			    struct device_attribute *attr,
			     const char *buf, size_t size)
{
	struct snd_soc_card *card = dev_get_drvdata(dev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	long threshold;

	if (!buf)
		return -EINVAL;

	if (kstrtol(buf, 0, &threshold))
		return -EINVAL;

	print_trace("%s(%ld)\n", __func__, threshold);

	if (threshold >= 0) {
		aulos->thermal_threshold = threshold;
	} else {
		aulos->thermal_threshold = ICX_AULOS_THERMAL_THRESHOLD;
		switch_set_state(&aulos->thermal_switch_dev,
				   ICX_AULOS_THERMAL_NORMAL);
	}

	return size;
}

static ssize_t thermal_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct snd_soc_card *card = dev_get_drvdata(dev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	int therm_l, therm_r;
	int rv;
	ssize_t result = 0;

	if (!buf)
		return -EINVAL;

	print_trace("%s\n", __func__);

	rv = icx_aulos_get_thermal_raw(aulos, &therm_l, &therm_r);
	if (rv) {
		dev_err(dev,
			"%s() err=%d: failed to get temperature\n",
			__func__, rv);
		return rv;
	}

	result = snprintf(buf, PAGE_SIZE,
			  "AMP L: %d\n"
			  "AMP R: %d\n",
			  therm_l, therm_r);

	return result;
}

static DEVICE_ATTR(pseudo_overcurrent, 0200, NULL, pseudo_overcurrent_store);
static DEVICE_ATTR(thermal_threshold, 0600, thermal_threshold_show,
					   thermal_threshold_store);
static DEVICE_ATTR(thermal, 0400, thermal_show, NULL);

static const struct attribute *icx_aulos_attrs[] = {
	&dev_attr_pseudo_overcurrent.attr,
	&dev_attr_thermal_threshold.attr,
	&dev_attr_thermal.attr,
	NULL,
};

static const struct attribute_group icx_aulos_attr_group = {
	.name = "debug",
	.attrs = (struct attribute **)icx_aulos_attrs,
};

#ifdef CONFIG_REGMON_DEBUG
static regmon_reg_info_t icx_aulos_ak4497_dual_reg[] = {
	/* 0x00 - 0x15 for Lch */
	{"Control_1_L", AK4497_REG_CONTROL1},
	{"Control_2_L", AK4497_REG_CONTROL2},
	{"Control_3_L", AK4497_REG_CONTROL3},
	{"Lch_ATT_L", AK4497_REG_LCH_ATT},
	{"Rch_ATT_L", AK4497_REG_RCH_ATT},
	{"Control4_L", AK4497_REG_CONTROL4},
	{"DSD1_L", AK4497_REG_DSD1},
	{"Control5_L", AK4497_REG_CONTROL5},
	{"Sound_Control_L", AK4497_REG_SOUND_CTRL},
	{"DSD2_L", AK4497_REG_DSD2},
	{"Control7_L", AK4497_REG_CONTROL7},
	{"Control8_L", AK4497_REG_CONTROL8},
	{"DFS_read_L", AK4497_REG_DFS_READ},

	/* 0x100 - 0x115 for Rch */
	{"Control_1_R", AK4497_R(AK4497_REG_CONTROL1)},
	{"Control_2_R", AK4497_R(AK4497_REG_CONTROL2)},
	{"Control_3_R", AK4497_R(AK4497_REG_CONTROL3)},
	{"Lch_ATT_R", AK4497_R(AK4497_REG_LCH_ATT)},
	{"Rch_ATT_R", AK4497_R(AK4497_REG_RCH_ATT)},
	{"Control4_R", AK4497_R(AK4497_REG_CONTROL4)},
	{"DSD1_R", AK4497_R(AK4497_REG_DSD1)},
	{"Control5_R", AK4497_R(AK4497_REG_CONTROL5)},
	{"Sound_Control_R", AK4497_R(AK4497_REG_SOUND_CTRL)},
	{"DSD2_R", AK4497_R(AK4497_REG_DSD2)},
	{"Control7_R", AK4497_R(AK4497_REG_CONTROL7)},
	{"Control8_R", AK4497_R(AK4497_REG_CONTROL8)},
	{"DFS_read_R", AK4497_R(AK4497_REG_DFS_READ)},
};

static int icx_aulos_ak4497_write(void *private_data, unsigned int address,
							unsigned int value)
{
	struct snd_soc_codec *codec = private_data;

	snd_soc_write(codec, address, value);

	return 0;
}

static int icx_aulos_ak4497_read(void *private_data, unsigned int address,
						      unsigned int *value)
{
	struct snd_soc_codec *codec = private_data;

	*value = snd_soc_read(codec, address);

	return 0;
}

static regmon_customer_info_t icx_aulos_customer_info = {
	.name = "ak4497",
	.reg_info = icx_aulos_ak4497_dual_reg,
	.reg_info_count = sizeof(icx_aulos_ak4497_dual_reg) /
			  sizeof(regmon_reg_info_t),
	.write_reg = icx_aulos_ak4497_write,
	.read_reg = icx_aulos_ak4497_read,
};
#endif

static int icx_aulos_get_gain(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->pwr_mutex);
	ucontrol->value.integer.value[0] = aulos->gain;
	mutex_unlock(&aulos->pwr_mutex);

	return 0;
}

static int icx_aulos_put_gain(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	int value = ucontrol->value.integer.value[0];
	unsigned int gain = ICX_AULOS_GAIN_NORMAL;
	int rv;

	print_trace("%s()\n", __func__);

	if (value)
		gain = ICX_AULOS_GAIN_HIGH;

	rv = icx_aulos_set_gain(dai, gain);

	return rv;
}

static int icx_aulos_get_hmute_se(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s(%d)\n", __func__, aulos->hmute_se);

	mutex_lock(&aulos->hmute_mutex);
	ucontrol->value.integer.value[0] = aulos->hmute_se;
	mutex_unlock(&aulos->hmute_mutex);

	return 0;
}

static int icx_aulos_put_hmute_se(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	int value = ucontrol->value.integer.value[0];

	print_trace("%s(%d)\n", __func__, value);

	if (value)
		icx_aulos_put_hmute_se_set(aulos, ICX_AULOS_MUTE_ON);
	else
		icx_aulos_put_hmute_se_set(aulos, ICX_AULOS_MUTE_OFF);

	return 0;
}

static int icx_aulos_get_hmute_btl(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s(%d)\n", __func__, aulos->hmute_btl);

	mutex_lock(&aulos->hmute_mutex);
	ucontrol->value.integer.value[0] = aulos->hmute_btl;
	mutex_unlock(&aulos->hmute_mutex);

	return 0;
}

static int icx_aulos_put_hmute_btl(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	int value = ucontrol->value.integer.value[0];

	print_trace("%s(%d)\n", __func__, value);

	if (value)
		icx_aulos_put_hmute_btl_set(aulos, ICX_AULOS_MUTE_ON);
	else
		icx_aulos_put_hmute_btl_set(aulos, ICX_AULOS_MUTE_OFF);

	return 0;
}

static int icx_aulos_get_dmute(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_codec *codec = dai->codec;
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->smute_mutex);
	ucontrol->value.integer.value[0] =
				snd_soc_read(codec, AK4497_REG_CONTROL2)
				& AK4497_REG_CONTROL2_SMUTE_MSK;
	mutex_unlock(&aulos->smute_mutex);

	return 0;
}

static int icx_aulos_put_dmute(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_codec *codec = dai->codec;
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	int value = ucontrol->value.integer.value[0];

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->smute_mutex);

	if (value) {
		snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
				AK4497_REG_CONTROL2_SMUTE_MSK, 1);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
				AK4497_REG_CONTROL2_SMUTE_MSK, 1);
	} else {
		snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
				AK4497_REG_CONTROL2_SMUTE_MSK, 0);
		snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
				AK4497_REG_CONTROL2_SMUTE_MSK, 0);
	}

	mutex_unlock(&aulos->smute_mutex);

	return 0;
}

static int icx_aulos_get_dsdmute(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->smute_mutex);
	ucontrol->value.integer.value[0] = aulos->dsdmute;
	mutex_unlock(&aulos->smute_mutex);

	return 0;
}

static int icx_aulos_put_dsdmute(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	int value = ucontrol->value.integer.value[0];

	print_trace("%s()\n", __func__);

	if (value)
		icx_aulos_dsdmute_on(dai);
	else
		icx_aulos_dsdmute_off(dai);

	return 0;
}

static int icx_aulos_get_xpg_assure_time(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->pwr_mutex);
	ucontrol->value.integer.value[0] = aulos->xpg_wait_ms;
	mutex_unlock(&aulos->pwr_mutex);

	return 0;
}

static int icx_aulos_put_xpg_assure_time(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	int value = ucontrol->value.integer.value[0];

	print_trace("%s(), value = %d\n", __func__, value);

	mutex_lock(&aulos->pwr_mutex);
	aulos->xpg_wait_ms = value;
	mutex_unlock(&aulos->pwr_mutex);

	return 0;
}

static int icx_aulos_get_power(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->pwr_mutex);
	ucontrol->value.integer.value[0] = aulos->power;
	mutex_unlock(&aulos->pwr_mutex);

	return 0;
}

static int icx_aulos_put_power(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	int value = ucontrol->value.integer.value[0];
	int rv;

	print_trace("%s()\n", __func__);

	if (value)
		rv = icx_aulos_power_on(dai);
	else
		rv = icx_aulos_power_off(dai);

	return rv;
}

static int icx_aulos_get_jack(struct snd_kcontrol *kcontrol,
		      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	ucontrol->value.integer.value[0] =
			switch_get_state(&aulos->jack_switch_dev);

	return 0;
}

static int icx_aulos_get_timed_dmute(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	print_trace("%s()\n", __func__);

	return 0;
}

static int icx_aulos_put_timed_dmute(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	print_trace("%s()\n", __func__);

	return 0;
}

static int icx_aulos_get_timed_dsdmute(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	print_trace("%s()\n", __func__);

	return 0;
}

static int icx_aulos_put_timed_dsdmute(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	print_trace("%s()\n", __func__);

	return 0;
}

static int icx_aulos_get_hpamp(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->hpamp_mutex);
	ucontrol->value.integer.value[0] = aulos->hpamp;
	mutex_unlock(&aulos->hpamp_mutex);

	return 0;
}

static int icx_aulos_put_hpamp(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	int value = ucontrol->value.integer.value[0];

	print_trace("%s()\n", __func__);

	icx_aulos_output_setting(dai, value);

	return 0;
}

static int icx_aulos_get_volume0(struct snd_kcontrol *kcontrol,
			   struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	ucontrol->value.integer.value[0] =
			switch_get_state(&aulos->volume_switch_dev);

	return 0;
}

static int icx_aulos_get_overcurrent(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	ucontrol->value.integer.value[0] =
			switch_get_state(&aulos->overcurrent_switch_dev);

	return 0;
}

static int icx_aulos_get_thermal(struct snd_kcontrol *kcontrol,
			   struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	ucontrol->value.integer.value[0] =
			icx_aulos_get_thermal_report(aulos);

	return 0;
}

static int icx_aulos_get_filter(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	struct snd_soc_card *card = dai->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->filter_mutex);
	ucontrol->value.integer.value[0] = aulos->filter;
	mutex_unlock(&aulos->filter_mutex);

	return 0;
}

static int icx_aulos_put_filter(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_dai *dai = snd_kcontrol_chip(kcontrol);
	int filter = ucontrol->value.integer.value[0];

	print_trace("%s() filter=%d\n", __func__, filter);

	icx_aulos_set_filter(dai, filter);

	return 0;
}

static int icx_aulos_put_dummy(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	print_trace("%s()\n", __func__);

	return 0;
}

static const char *gain_function[] = {"normal", "high"};
static const char *hpamp_function[] = {"se", "btl"};
static const char *volume0_function[] = {"zero", "other"};
static const char *overc_function[] = {"normal", "abnormal"};
static const char *thermal_function[] = {"normal", "warning", "danger"};
static const char *filter_function[] = {
	"filter0",
	"filter1",
	"filter2",
	"filter3",
	"filter4",
	"filter5",
};

static const struct soc_enum icx_aulos_enum[] = {
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(gain_function), gain_function),
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(hpamp_function), hpamp_function),
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(volume0_function), volume0_function),
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(overc_function), overc_function),
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(thermal_function), thermal_function),
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(filter_function), filter_function),
};

static const struct snd_kcontrol_new icx_aulos_controls[] = {
	SOC_ENUM_EXT("Aulos gain mode", icx_aulos_enum[0],
		     icx_aulos_get_gain, icx_aulos_put_gain),
	SOC_SINGLE_BOOL_EXT("Aulos hw mute se", 0,
			    icx_aulos_get_hmute_se, icx_aulos_put_hmute_se),
	SOC_SINGLE_BOOL_EXT("Aulos hw mute btl", 0,
			    icx_aulos_get_hmute_btl, icx_aulos_put_hmute_btl),
	SOC_SINGLE_BOOL_EXT("Aulos digital mute", 0,
			    icx_aulos_get_dmute, icx_aulos_put_dmute),
	SOC_SINGLE_BOOL_EXT("Aulos dsd mute", 0,
			    icx_aulos_get_dsdmute, icx_aulos_put_dsdmute),
	SOC_SINGLE_EXT("Aulos power good assure time", 0, 0, 20000, 0,
		       icx_aulos_get_xpg_assure_time,
		       icx_aulos_put_xpg_assure_time),
	SOC_SINGLE_BOOL_EXT("Aulos power", 0,
			    icx_aulos_get_power, icx_aulos_put_power),
	SOC_SINGLE_EXT("Aulos jack status", 0, 0, ICX_AULOS_JACK_MAX, 0,
		       icx_aulos_get_jack, icx_aulos_put_dummy),
	SOC_SINGLE_EXT("Aulos digital timed mute", 0, 0, 10000, 0,
		       icx_aulos_get_timed_dmute, icx_aulos_put_timed_dmute),
	SOC_SINGLE_EXT("Aulos dsd timed mute", 0, 0, 10000, 0,
		       icx_aulos_get_timed_dsdmute,
		       icx_aulos_put_timed_dsdmute),
	SOC_ENUM_EXT("Aulos headphone amp", icx_aulos_enum[1],
		     icx_aulos_get_hpamp, icx_aulos_put_hpamp),
	SOC_ENUM_EXT("Aulos volume0", icx_aulos_enum[2],
		     icx_aulos_get_volume0, icx_aulos_put_dummy),
	SOC_ENUM_EXT("Aulos overcurrent", icx_aulos_enum[3],
		     icx_aulos_get_overcurrent, icx_aulos_put_dummy),
	SOC_ENUM_EXT("Aulos thermal report", icx_aulos_enum[4],
		     icx_aulos_get_thermal, icx_aulos_put_dummy),
	SOC_ENUM_EXT("Aulos filter", icx_aulos_enum[5],
		     icx_aulos_get_filter, icx_aulos_put_filter),
};

static const struct snd_soc_dapm_widget icx_aulos_widgets[] = {
	SND_SOC_DAPM_HP("SE Headphone", NULL),
	SND_SOC_DAPM_HP("BTL Headphone", NULL),
};

static const struct snd_soc_dapm_route audio_map[] = {
	{"SE Headphone", NULL, "LOUT"},
	{"SE Headphone", NULL, "ROUT"},
	{"BTL Headphone", NULL, "LOUT"},
	{"BTL Headphone", NULL, "ROUT"},
};

static int icx_aulos_ak4497_reg_init(struct snd_soc_codec *codec)
{
	print_trace("%s()\n", __func__);

	/* TODO Implement as pdata after adding dapm widget*/
	snd_soc_update_bits(codec, AK4497_REG_CONTROL1,
				AK4497_REG_CONTROL1_DIF012_MSK, 7 << 1);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL1),
				AK4497_REG_CONTROL1_DIF012_MSK, 7 << 1);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL2,
				AK4497_REG_CONTROL2_SD_MSK, 0 << 5);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL2),
				AK4497_REG_CONTROL2_SD_MSK, 0 << 5);

	snd_soc_update_bits(codec, AK4497_REG_DSD1,
				AK4497_REG_DSD1_DSDD_MSK, 1 << 1);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_DSD1),
				AK4497_REG_DSD1_DSDD_MSK, 1 << 1);

	snd_soc_update_bits(codec, AK4497_REG_CONTROL8,
				AK4497_REG_CONTROL8_ATS01_MSK, 3 << 6);
	snd_soc_update_bits(codec, AK4497_R(AK4497_REG_CONTROL8),
				AK4497_REG_CONTROL8_ATS01_MSK, 3 << 6);

	return 0;
}

static struct ak4497_ext_mute icx_aulos_fader_mute = {
	.mute = icx_aulos_dsdmute_on,
	.unmute = icx_aulos_dsdmute_off
};

/* DAI links */
static int icx_aulos_ak4497_init(struct snd_soc_pcm_runtime *rtd)
{
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	struct snd_soc_codec *codec = rtd->codec;
	struct snd_soc_dapm_context *dapm = &codec->dapm;
	struct snd_soc_card *card = codec->card;
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
#ifdef CONFIG_REGMON_DEBUG
	regmon_customer_info_t *info = &icx_aulos_customer_info;
#endif

	print_trace("%s()\n", __func__);

#ifdef CONFIG_REGMON_DEBUG
	info->private_data = codec;
	regmon_add(info);
#endif
	aulos->codec = codec;
	aulos->dai = codec_dai;

	snd_soc_add_dai_controls(codec_dai, icx_aulos_controls,
				 ARRAY_SIZE(icx_aulos_controls));
	snd_soc_dapm_new_controls(dapm, icx_aulos_widgets,
				  ARRAY_SIZE(icx_aulos_widgets));
	snd_soc_dapm_add_routes(dapm, audio_map, ARRAY_SIZE(audio_map));

	snd_soc_dapm_ignore_suspend(dapm, "DAC Power");
	snd_soc_dapm_sync(dapm);

	icx_aulos_hw_init(aulos);
	icx_aulos_irq_register(aulos);
	icx_aulos_set_gain(codec_dai, ICX_AULOS_GAIN_NORMAL);

	ak4497_ext_mute_register(&icx_aulos_fader_mute);

	/* Once turn on LDO to control HW MUTE. */
	if (!hwPowerOn(MT6323_POWER_LDO_VMCH, VOL_3300, "VMCH"))
		dev_err(codec->dev, "%s Failed to power on MT6323_POWER_LDO_VMCH on\n",
			__func__);

	icx_aulos_put_hmute_btl_set(aulos, ICX_AULOS_MUTE_ON);
	icx_aulos_put_hmute_se_set(aulos, ICX_AULOS_MUTE_ON);

	/* Set LDO for HW MUTE as initial state. */
	if (!hwPowerDown(MT6323_POWER_LDO_VMCH, "VMCH"))
		dev_err(codec->dev, "%s Failed to power down MT6323_POWER_LDO_VMCH\n",
			__func__);

	/* to update switch state */
	queue_work(aulos->icx_aulos_wq, &aulos->jack_work);
	queue_work(aulos->icx_aulos_wq, &aulos->volume_work);
	switch_set_state(&aulos->overcurrent_switch_dev,
			 ICX_AULOS_STATE_NORMAL);

	icx_aulos_ak4497_reg_init(codec);

	/* Set SE out setting as initial state. */
	icx_aulos_output_setting(codec_dai, ICX_AULOS_OUT_SE);
	/* Set filter0 as initial state. */
	icx_aulos_set_filter(codec_dai, 0);

	icx_aulos_set_extclk_to_a2sys();

	/* start thermal monitoring */
	queue_delayed_work(aulos->icx_aulos_wq,
			   &aulos->thermal_report_work,
			   msecs_to_jiffies(ICX_AULOS_THERMAL_REPORT_PERIOD));

	return 0;
}

static int icx_aulos_afe_clk_set(struct snd_soc_codec *codec,
		unsigned int rate, unsigned int mclk_div)
{
	print_trace("%s() rate = %d, div = %x\n", __func__, rate, mclk_div);

	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ONE);
	switch (rate) {
	case 44100:
	case 88200:
	case 176400:
	case 352800:
		icx_aulos_set_mclk(mclk_div, ICX_AULOS_FS44100);
		break;
	case 32000:
	case 48000:
	case 96000:
	case 384000:
		icx_aulos_set_mclk(mclk_div, ICX_AULOS_FS48000);
		break;
	case 192000:
		icx_aulos_set_mclk(mclk_div, ICX_AULOS_FS192000);
		break;
	default:
		return -EINVAL;
	}
	usleep_range(10000, 11000);
	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ZERO);
	usleep_range(8000, 8500);

	return 0;
}

static int icx_aulos_pcm_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;
	struct snd_soc_dai *cpu_dai = rtd->cpu_dai;

	/* codec slave, mt8590 master */
	unsigned int fmt = SND_SOC_DAIFMT_I2S
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_CONT;
	unsigned int mclk_rate;
	unsigned int rate = params_rate(params); /* data rate */
	unsigned int div_mclk_to_bck = rate > 192000 ? 2 : 4;
	unsigned int div_bck_to_lrck = 64;

	print_trace("%s() rate = %d\n", __func__, rate);

	mclk_rate = rate * div_bck_to_lrck * div_mclk_to_bck;
	/* codec slave */
	snd_soc_dai_set_fmt(codec_dai, fmt);
	/* mt8590 mclk */
	snd_soc_dai_set_sysclk(cpu_dai, 0, mclk_rate, SND_SOC_CLOCK_OUT);
	/* mt8590 bck */
	snd_soc_dai_set_clkdiv(cpu_dai, DIV_ID_MCLK_TO_BCK, div_mclk_to_bck);
	/* mt8590 lrck */
	snd_soc_dai_set_clkdiv(cpu_dai, DIV_ID_BCK_TO_LRCK, div_bck_to_lrck);
	/* mt8590 master */
	snd_soc_dai_set_fmt(cpu_dai, fmt);

	icx_aulos_afe_clk_set(codec_dai->codec, rate, 0x00000001);

	return 0;
}

static int icx_aulos_dsdenc_hw_params(struct snd_pcm_substream *substream,
			struct snd_pcm_hw_params *params
)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;

	/* codec slave, mt8590 master */
	unsigned int fmt = SND_SOC_DAIFMT_PDM
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_CONT;
	unsigned int rate = params_rate(params);
	unsigned int enc_con0 = 0;
	unsigned int mclk_div = 0;

	print_trace("%s() rate = %d\n", __func__, rate);

	switch (rate) {
	case 88200:
		enc_con0 = 0x30A08;
		mclk_div = 3;
		break;
	case 176400:
		enc_con0 = 0x30A00;
		mclk_div = 1;
		break;
	case 352800:
		enc_con0 = 0x30A00;
		mclk_div = 0;
		break;
	default:
		return -EINVAL;
	}

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		snd_soc_dai_set_fmt(codec_dai, fmt);

	icx_aulos_afe_clk_set(codec_dai->codec, rate, mclk_div);

	if (!(afe_read(PWR2_TOP_CON)&PDN_DSD_ENC_MASK)) {
		afe_msk_write(DSD_ENC_CON0, enc_con0, 0x0007FF0A);
		afe_dsdenc_enable(1);
	}

	return 0;
}

static int icx_aulos_pcmdsd_hw_params(struct snd_pcm_substream *substream,
			struct snd_pcm_hw_params *params
)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *codec_dai = rtd->codec_dai;

	/* codec slave, mt8590 master */
	unsigned int fmt = SND_SOC_DAIFMT_PCM2DSD
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_CONT;
	unsigned int rate = params_rate(params);
	unsigned int enc_con0 = 0;
	unsigned int mclk_div = 1;

	print_trace("%s() rate = %d\n", __func__, rate);

	switch (rate) {
	case 352800:
	case 384000:
		enc_con0 = 0x20000;
		break;
	default:
		return -EINVAL;
	}

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		snd_soc_dai_set_fmt(codec_dai, fmt);

	icx_aulos_afe_clk_set(codec_dai->codec, rate, mclk_div);

	if (!(afe_read(PWR2_TOP_CON)&PDN_DSD_ENC_MASK)) {
		afe_msk_write(DSD_ENC_CON0, enc_con0, 0x0007FF0A);
		afe_dsdenc_enable(1);
	}

	return 0;
}

static int icx_aulos_shutdown(struct snd_pcm_substream *substream)
{
	print_trace("%s()\n", __func__);

	mt_set_gpio_out(CLKGEN_XRST, GPIO_OUT_ONE);

	return 0;
}

static struct snd_soc_ops icx_aulos_pcm_ops = {
	.hw_params = icx_aulos_pcm_hw_params,
	.shutdown  = icx_aulos_shutdown
};

static struct snd_soc_ops icx_aulos_dsdenc_ops = {
	.hw_params = icx_aulos_dsdenc_hw_params,
	.shutdown  = icx_aulos_shutdown
};

static struct snd_soc_ops icx_aulos_pcmdsd_ops = {
	.hw_params = icx_aulos_pcmdsd_hw_params,
	.shutdown  = icx_aulos_shutdown
};

static struct snd_soc_dai_link icx_aulos_dai_links[] = {
	{
		.name = "ICX_AULOS_PCM",
		.stream_name = "icx-aulos-pcm-out",
		.cpu_dai_name = "mt8590-i2s2",
		.platform_name = "mt8590-audio",
		.codec_name = AK4497_DEVICE_NAME".0-0010",
		.codec_dai_name = AK4497_DAI_NAME,
		.dai_fmt = SND_SOC_DAIFMT_I2S
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_NB_NF,
		.init = icx_aulos_ak4497_init,
		.ops = &icx_aulos_pcm_ops,
	},
	{
		.name = "ICX_AULOS_DSD_ENC",
		.stream_name = "icx-aulos-dsd-enc",
		.cpu_dai_name = "mt8590-dsdenc",
		.platform_name = "mt8590-audio",
		.codec_name = AK4497_DEVICE_NAME".0-0010",
		.codec_dai_name = AK4497_DAI_NAME,
		.dai_fmt = SND_SOC_DAIFMT_PDM
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_GATED,
		.ops = &icx_aulos_dsdenc_ops,
	},
	{
		.name = "ICX_AULOS_ULP",
		.stream_name = "icx-aulos-low-power-out",
		.cpu_dai_name = "mt8590-i2s2",
		.platform_name = "mt8590-lp-audio",
		.codec_name = AK4497_DEVICE_NAME".0-0010",
		.codec_dai_name = AK4497_DAI_NAME,
		.dai_fmt = SND_SOC_DAIFMT_I2S
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_GATED,
		.ops = &icx_aulos_pcm_ops,
	},
	{
		.name = "ICX_AULOS_PCM_DSD",
		.stream_name = "icx-aulos-pcm-dsd",
		.cpu_dai_name = "mt8590-dsdenc",
		.platform_name = "mt8590-audio",
		.codec_name = AK4497_DEVICE_NAME".0-0010",
		.codec_dai_name = AK4497_DAI_NAME,
		.dai_fmt = SND_SOC_DAIFMT_PCM2DSD
			 | SND_SOC_DAIFMT_CBS_CFS
			 | SND_SOC_DAIFMT_GATED,
		.ops = &icx_aulos_pcmdsd_ops,
	},
};

static struct snd_soc_card icx_aulos_soc_card = {
	.name = "icx_aulos-soc-card",
	.dai_link = icx_aulos_dai_links,
	.num_links = ARRAY_SIZE(icx_aulos_dai_links),
};

/* platform driver */
static int icx_aulos_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &icx_aulos_soc_card;
	struct icx_aulos_data *aulos;
	int rv;

	print_trace("%s()\n", __func__);

	aulos = devm_kzalloc(&pdev->dev, sizeof(struct icx_aulos_data),
			     GFP_KERNEL);
	if (!aulos)
		return -ENOMEM;

	aulos->icx_aulos_wq = create_singlethread_workqueue("icx_aulos_wq");
	if (!aulos->icx_aulos_wq) {
		dev_err(&pdev->dev, "%s(): failed to create wq.\n", __func__);
		return -ENOMEM;
	}

	INIT_WORK(&aulos->jack_work, jack_work_func);
	INIT_WORK(&aulos->volume_work, volume_work_func);
	INIT_DELAYED_WORK(&aulos->overcurrent_work,
			     overcurrent_work_func);
	INIT_DELAYED_WORK(&aulos->thermal_report_work,
			     thermal_report_work_func);
	INIT_DELAYED_WORK(&aulos->mute_on_work, mute_on_work_func);

	aulos->thermal_threshold = ICX_AULOS_THERMAL_THRESHOLD;

	rv = icx_aulos_switch_dev_register(aulos);
	if (rv) {
		dev_err(&pdev->dev, "%s(): failed to register switch_dev:%d\n",
			__func__, rv);
		icx_aulos_switch_dev_unregister(aulos);
		destroy_workqueue(aulos->icx_aulos_wq);
		return rv;
	}

#ifdef CONFIG_REGMON_DEBUG
	afe_regmon_initialize();
#endif
	enable_dpidle_by_bit(MT_CG_AUDIO_I2SO2);
	disable_dpidle_by_bit(MT_CG_AUDIO_I2SO1);

	mutex_init(&aulos->pwr_mutex);
	mutex_init(&aulos->suspend_mutex);
	mutex_init(&aulos->hmute_mutex);
	mutex_init(&aulos->hpamp_mutex);
	mutex_init(&aulos->filter_mutex);
	mutex_init(&aulos->smute_mutex);
	spin_lock_init(&aulos->overcurrent_lock);
	snd_soc_card_set_drvdata(card, aulos);
	card->dev = &pdev->dev;
	aulos->dev = &pdev->dev;

	if (ICX_BID_A == icx_pm_helper_bid3 ||
	    ICX_BID_B == icx_pm_helper_bid3 ||
	    ICX_BID_E == icx_pm_helper_bid3) {
		aulos->xpg_extra_wait = true;
		aulos->gpio_hpamp_err_det = APWR_XPG;
	} else if (ICX_BID_C == icx_pm_helper_bid3) {
		aulos->xpg_extra_wait = false;
		aulos->gpio_hpamp_err_det = APWR_XPG;
	} else {
		aulos->xpg_extra_wait = false;
		aulos->gpio_hpamp_err_det = HPAMP_ERR_XDET;
	}

	if (aulos->gpio_hpamp_err_det == APWR_XPG) {
		aulos->overcurrent_period = ICX_AULOS_OC_PERIOD_APWR_XPG;
		aulos->overcurrent_count_limit =
			ICX_AULOS_OC_COUNT_APWR_XPG;

		aulos->irq_hpamp_err_det = EINT_APWR_XPG;
		aulos->irq_hpamp_err_det_sens = MT_EDGE_SENSITIVE;
		aulos->irq_hpamp_err_det_trig = EINTF_TRIGGER_RISING;
		aulos->hpamp_err_det = GPIO_IN_ONE;
	} else {
		aulos->overcurrent_period = ICX_AULOS_OC_PERIOD_HPAMP_ERR_XDET;
		aulos->overcurrent_count_limit
			= ICX_AULOS_OC_COUNT_HPAMP_ERR_XDET;

		aulos->irq_hpamp_err_det = EINT_HPAMP_ERR_XDET;
		aulos->irq_hpamp_err_det_sens = MT_LEVEL_SENSITIVE;
		aulos->irq_hpamp_err_det_trig = EINTF_TRIGGER_LOW;
		aulos->hpamp_err_det = GPIO_IN_ZERO;
	}

	icx_aulos_drvdata = aulos;

	rv = sysfs_create_group(&pdev->dev.kobj, &icx_aulos_attr_group);
	if (rv) {
		dev_err(&pdev->dev,
			"%s(): unable to create additional controls\n",
			__func__);
		icx_aulos_switch_dev_unregister(aulos);
		destroy_workqueue(aulos->icx_aulos_wq);
		return rv;
	}

	return snd_soc_register_card(card);
}

static int icx_aulos_remove(struct platform_device *pdev)
{
	struct snd_soc_card *card = platform_get_drvdata(pdev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	sysfs_remove_group(&pdev->dev.kobj, &icx_aulos_attr_group);

#ifdef CONFIG_REGMON_DEBUG
	afe_regmon_finalize();
#endif
	disable_dpidle_by_bit(MT_CG_AUDIO_I2SO2);
	enable_dpidle_by_bit(MT_CG_AUDIO_I2SO1);

	icx_aulos_irq_unregister(aulos);
	icx_aulos_switch_dev_unregister(aulos);

	cancel_delayed_work_sync(&aulos->thermal_report_work);
	cancel_delayed_work_sync(&aulos->overcurrent_work);
	cancel_work_sync(&aulos->volume_work);
	cancel_work_sync(&aulos->jack_work);
	destroy_workqueue(aulos->icx_aulos_wq);
	cancel_delayed_work_sync(&aulos->mute_on_work);

	return snd_soc_unregister_card(card);
}

static int icx_aulos_pm_suspend(struct device *dev)
{
	struct snd_soc_card *card = dev_get_drvdata(dev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);
	unsigned long flags;

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->suspend_mutex);
	aulos->is_suspend = 1;
	aulos->thermal_count = 0;
	mutex_unlock(&aulos->suspend_mutex);

	cancel_delayed_work(&aulos->thermal_report_work);

	icx_aulos_set_overcurrent_monitoring(aulos,
					     ICX_AULOS_OC_MONITORING_OFF);

	spin_lock_irqsave(&aulos->overcurrent_lock, flags);
	aulos->overcurrent_count = 0;
	spin_unlock_irqrestore(&aulos->overcurrent_lock, flags);

	return 0;
}

static int icx_aulos_pm_resume(struct device *dev)
{
	struct snd_soc_card *card = dev_get_drvdata(dev);
	struct icx_aulos_data *aulos = snd_soc_card_get_drvdata(card);

	print_trace("%s()\n", __func__);

	mutex_lock(&aulos->suspend_mutex);
	aulos->is_suspend = 0;
	mutex_unlock(&aulos->suspend_mutex);

	queue_delayed_work(aulos->icx_aulos_wq,
			   &aulos->thermal_report_work,
			   msecs_to_jiffies(ICX_AULOS_THERMAL_REPORT_PERIOD));

	return 0;
}

static const struct dev_pm_ops icx_aulos_pm_ops = {
	.suspend = icx_aulos_pm_suspend,
	.resume = icx_aulos_pm_resume,
};

static struct platform_driver icx_aulos_driver = {
	.driver = {
		.name = "icx-aulos",
		.owner = THIS_MODULE,
		.pm = &icx_aulos_pm_ops,
	},
	.probe = icx_aulos_probe,
	.remove = icx_aulos_remove
};

static int __init icx_aulos_init(void)
{
	int rv;

	print_trace("%s()\n", __func__);

	rv = platform_driver_register(&icx_aulos_driver);
	if (rv != 0) {
		pr_err(KERN_ERR "%s(): code %d error occurred.\n",
		       __func__,
		       rv);

		return rv;
	}

	return 0;
}

late_initcall(icx_aulos_init);

/* Module information */
MODULE_AUTHOR("Sony Corporation");
MODULE_DESCRIPTION("icx aulos machine driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("icx aulos soc card");
