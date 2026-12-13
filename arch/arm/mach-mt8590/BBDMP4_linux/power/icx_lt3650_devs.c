/*
 * ICX LT3650 device.
 *
 * Copyright 2017 Sony Corporation
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>

#include <mach/mt_gpio.h>
#include <mach/eint.h>

#ifdef CONFIG_GAUGE_SONY_MAX1704X
#include <linux/power/sony_max1704x.h>
#endif
#ifdef CONFIG_CHARGER_BQ24262_WMPORT
#include <linux/power/bq24262_wmport.h>
#endif

#include <linux/power/sony_lt3650.h>

static struct sony_lt3650_platform_data sony_lt3650_platform_data_0 = {
	.gpio_charge_port     = 39,
	.gpio_charge_pull     = GPIO_PULL_ENABLE,
	.gpio_fault_port      = 48,
	.gpio_fault_pull      = GPIO_PULL_ENABLE,
	.irq_charge_num       = 21,
	.irq_fault_num        = 30,
	#ifdef CONFIG_GAUGE_SONY_MAX1704X
	.gauge_id             = MAX1704X_ID_ANALOG_PLUS,
	.get_battery_voltage  = &sony_max1704x_get_battery_voltage,
	.get_battery_capacity = &sony_max1704x_get_battery_capacity,
	#endif
	#ifdef CONFIG_CHARGER_BQ24262_WMPORT
	.get_dc_connected     = &bq24262_wmport_get_dc_connected,
	#endif
};
static struct platform_device sony_lt3650_platform_device_0 = {
	.name          = "sony_lt3650",
	.id            = 0,
	.dev           = {
		.platform_data = &sony_lt3650_platform_data_0,
	},
};

static struct sony_lt3650_platform_data sony_lt3650_platform_data_1 = {
	.gpio_charge_port     = 8,
	.gpio_charge_pull     = GPIO_PULL_ENABLE,
	.gpio_fault_port      = 209,
	.gpio_fault_pull      = GPIO_PULL_ENABLE,
	.irq_charge_num       = 156,
	.irq_fault_num        = 121,
	#ifdef CONFIG_GAUGE_SONY_MAX1704X
	.gauge_id             = MAX1704X_ID_ANALOG_MINUS,
	.get_battery_voltage  = &sony_max1704x_get_battery_voltage,
	.get_battery_capacity = &sony_max1704x_get_battery_capacity,
	#endif
	#ifdef CONFIG_CHARGER_BQ24262_WMPORT
	.get_dc_connected     = &bq24262_wmport_get_dc_connected,
	#endif
};
static struct platform_device sony_lt3650_platform_device_1 = {
	.name          = "sony_lt3650",
	.id            = 1,
	.dev           = {
		.platform_data = &sony_lt3650_platform_data_1,
	},
};

static int __init icx_lt3650_init(void)
{
	int ret;

	ret = platform_device_register(&sony_lt3650_platform_device_0);
	if (ret != 0) {
		pr_err(
			"%s: Fail to register device. name=lt3650(0), ret=%d\n",
			__func__,
			ret);
	}

	ret = platform_device_register(&sony_lt3650_platform_device_1);
	if (ret != 0) {
		pr_err(
			"%s: Fail to register device. name=lt3650(1), ret=%d\n",
			__func__,
			ret);
	}

	return 0;
}

arch_initcall(icx_lt3650_init);

