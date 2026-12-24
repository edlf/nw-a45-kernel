// SPDX-License-Identifier: GPL-2.0
/*
 * Power off through MediaTek PMIC
 *
 * Copyright (C) 2018 MediaTek Inc.
 *
 * Author: Sean Wang <sean.wang@mediatek.com>
 *
 */

#include <clocksource/arm_arch_timer.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/nmi.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/mfd/mt6323/registers.h>
#include <linux/mfd/mt6397/core.h>
#include <linux/mfd/mt6397/rtc.h>
#include <linux/reboot.h>

struct mt6323_pwrc {
	struct device *dev;
	struct regmap *regmap;
	struct gpio_desc *hold_gpio;
	bool hold_released;
	u32 base;
};

/* PWRKEY_DEB in CHRSTATUS: 1 while the power key is released */
#define MT6323_PWRKEY_RELEASED		BIT(1)
/* RGS_CHRDET in CHR_CON0: a charger is attached */
#define MT6323_CHRDET			BIT(5)

static bool mt6323_reg_bit(struct mt6323_pwrc *pwrc, unsigned int reg,
			   unsigned int bit)
{
	unsigned int val;

	return !regmap_read(pwrc->regmap, reg, &val) && (val & bit);
}

/*
 * Boards with an external power controller (the Sony NW-A45's CMIC) hold
 * a "system ready" line while running. Releasing it asks the controller to
 * press the PMIC's power key for about 2 s; power down through the RTC only
 * once the key is released, or the PMIC starts again.
 */
static void mt6323_release_power_hold(struct mt6323_pwrc *pwrc)
{
	unsigned int val;
	int ms;

	gpiod_direction_output(pwrc->hold_gpio, 0);
	mdelay(1000);
	for (ms = 1000; ms < 3500; ms += 10) {
		if (!regmap_read(pwrc->regmap, MT6323_CHRSTATUS, &val) &&
		    (val & MT6323_PWRKEY_RELEASED))
			return;
		mdelay(10);
	}
	dev_warn(pwrc->dev, "power key still pressed\n");
}

/* PWRBB low: the PMIC powers down, unless a charger keeps it up */
static void mt6323_bbpu_power_down(struct mt6323_pwrc *pwrc)
{
	unsigned int val;
	int ret;

	regmap_write(pwrc->regmap, pwrc->base + RTC_BBPU, RTC_BBPU_KEY);
	regmap_write(pwrc->regmap, pwrc->base + RTC_WRTGR_MT6323, 1);

	ret = regmap_read_poll_timeout_atomic(pwrc->regmap,
					pwrc->base + RTC_BBPU, val,
					!(val & RTC_BBPU_CBUSY),
					MTK_RTC_POLL_DELAY_US,
					MTK_RTC_POLL_TIMEOUT);
	if (ret)
		dev_err(pwrc->dev, "failed to write BBPU: %d\n", ret);
}

/*
 * Wait with interrupts off, but with the CPU idle: the ARM timer's event
 * stream ends a WFE every 100 us without an interrupt, so the counter can
 * be checked. Busy waiting otherwise.
 */
static void mt6323_idle_ms(unsigned int ms)
{
#ifdef CONFIG_ARM_ARCH_TIMER_EVTSTREAM
	if (arch_timer_evtstrm_available()) {
		u64 end = arch_timer_read_counter() +
			  div_u64((u64)arch_timer_get_rate() * ms, MSEC_PER_SEC);

		while (arch_timer_read_counter() < end)
			wfe();
		return;
	}
#endif
	mdelay(ms);
}

/*
 * With a charger attached the PMIC stays up (the vendor kernel restarts
 * into its power-off charging mode here). Stay down instead, the charger
 * charging on its own, until the cable goes, when the power-down above
 * completes, or the power key is pressed, when the device starts again.
 * The watchdog was stopped for the power-off; the lockup detector, which
 * would take the other, stopped, CPU for locked up, is stopped here.
 */
static void mt6323_wait_charger(struct mt6323_pwrc *pwrc)
{
	unsigned int held = 0;

	lockup_detector_soft_poweroff();
	dev_info(pwrc->dev, "charger attached: off until it is removed or the power key is pressed\n");
	for (;;) {
		if (!mt6323_reg_bit(pwrc, MT6323_CHR_CON0, MT6323_CHRDET)) {
			if (pwrc->hold_gpio && !pwrc->hold_released) {
				pwrc->hold_released = true;
				mt6323_release_power_hold(pwrc);
			}
			mt6323_bbpu_power_down(pwrc);
			mt6323_idle_ms(1000);
			if (!mt6323_reg_bit(pwrc, MT6323_CHR_CON0,
					    MT6323_CHRDET))
				return;
			continue;	/* back again */
		}
		if (!mt6323_reg_bit(pwrc, MT6323_CHRSTATUS,
				    MT6323_PWRKEY_RELEASED))
			held += 20;
		else
			held = 0;
		/* the PMIC debounces the key: a short tap is enough */
		if (held >= 60) {
			dev_info(pwrc->dev, "power key: starting again\n");
			do_kernel_restart(NULL);
			return;
		}
		mt6323_idle_ms(20);
	}
}

static int mt6323_do_pwroff(struct sys_off_data *data)
{
	struct mt6323_pwrc *pwrc = data->cb_data;

	/*
	 * The CMIC stops the charger some 45 min after the system ready line
	 * drops (measured: then the off system runs the battery down). With
	 * a charger attached, keep the line up and wait; release it once the
	 * cable goes, before the power-down.
	 */
	if (pwrc->hold_gpio &&
	    mt6323_reg_bit(pwrc, MT6323_CHR_CON0, MT6323_CHRDET)) {
		mt6323_wait_charger(pwrc);
		mdelay(1000);
		WARN_ONCE(1, "Unable to power off system\n");
		return NOTIFY_DONE;
	}

	if (pwrc->hold_gpio) {
		pwrc->hold_released = true;
		mt6323_release_power_hold(pwrc);
	}

	mt6323_bbpu_power_down(pwrc);

	/* Wait some time until system down */
	mdelay(1000);

	if (mt6323_reg_bit(pwrc, MT6323_CHR_CON0, MT6323_CHRDET)) {
		mt6323_wait_charger(pwrc);
		mdelay(1000);
	}

	WARN_ONCE(1, "Unable to power off system\n");

	return NOTIFY_DONE;
}

static int mt6323_pwrc_probe(struct platform_device *pdev)
{
	struct mt6397_chip *mt6397_chip = dev_get_drvdata(pdev->dev.parent);
	struct mt6323_pwrc *pwrc;
	struct resource *res;
	int ret;

	pwrc = devm_kzalloc(&pdev->dev, sizeof(*pwrc), GFP_KERNEL);
	if (!pwrc)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -EINVAL;

	pwrc->base = res->start;
	pwrc->regmap = mt6397_chip->regmap;
	pwrc->dev = &pdev->dev;

	/* as the boot loader left it: only released at power-off */
	pwrc->hold_gpio = devm_gpiod_get_optional(&pdev->dev, "power-hold",
						  GPIOD_ASIS);
	if (IS_ERR(pwrc->hold_gpio))
		return dev_err_probe(&pdev->dev, PTR_ERR(pwrc->hold_gpio),
				     "failed to get power-hold GPIO\n");

	ret = devm_register_sys_off_handler(pwrc->dev,
					    SYS_OFF_MODE_POWER_OFF,
					    SYS_OFF_PRIO_DEFAULT,
					    mt6323_do_pwroff,
					    pwrc);
	if (ret)
		return dev_err_probe(pwrc->dev, ret, "failed to register power-off handler\n");

	return 0;
}

static const struct of_device_id mt6323_pwrc_dt_match[] = {
	{ .compatible = "mediatek,mt6323-pwrc" },
	{},
};
MODULE_DEVICE_TABLE(of, mt6323_pwrc_dt_match);

static struct platform_driver mt6323_pwrc_driver = {
	.probe          = mt6323_pwrc_probe,
	.driver         = {
		.name   = "mt6323-pwrc",
		.of_match_table = mt6323_pwrc_dt_match,
	},
};

module_platform_driver(mt6323_pwrc_driver);

MODULE_DESCRIPTION("Poweroff driver for MT6323 PMIC");
MODULE_AUTHOR("Sean Wang <sean.wang@mediatek.com>");
