/*
 * ICX USB type-C driver.
 *
 * Copyright 2017, 2018 Sony Corporation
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
#include <linux/i2c.h>

#include <mach/mt_gpio.h>
#include <mach/eint.h>

#ifdef CONFIG_SONY_FUSB301A
#include <linux/usb/sony_fusb301a.h>
#endif
#ifdef CONFIG_SONY_FUSB303D
#include <linux/usb/sony_fusb303d.h>
#endif
#include <linux/usb/sony_usbc.h>

#ifdef CONFIG_SONY_FUSB301A
static struct sony_fusb301a_platform_data sony_fusb301a_platform_data = {
	.i2c_speed           = 375,
	.gpio_xusbc_int_port = 104,
	.gpio_xusbc_int_pull = GPIO_PULL_ENABLE,
	.gpio_usbc_id_port   = 236,
	.gpio_usbc_id_pull   = GPIO_PULL_ENABLE,
	.irq_xusbc_int_num   = 77,
	.irq_xusbc_int_type  = EINTF_TRIGGER_LOW,
	.supported_modes     = SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP,
	.host_current        = SONY_USBC_HOST_CURRENT_LEGACY,
	.debounce_delay      = 5,
};
#endif

#ifdef CONFIG_SONY_FUSB303D
static struct sony_fusb303d_platform_data sony_fusb303d_platform_data = {
	.i2c_speed           = 375,
	.gpio_xusbc_int_port = 104,
	.gpio_xusbc_int_pull = GPIO_PULL_ENABLE,
	.gpio_usbc_id_port   = 236,
	.gpio_usbc_id_pull   = GPIO_PULL_ENABLE,
	.gpio_xusbc_en_port  = 124,
	.irq_xusbc_int_num   = 77,
	.irq_xusbc_int_type  = EINTF_TRIGGER_LOW,
	.supported_modes     = SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP,
	.host_current        = SONY_USBC_HOST_CURRENT_LEGACY,
	.debounce_delay      = 5,
};
#endif

static struct i2c_board_info i2c_icx_usbc_devs_info[] __initdata = {
	#ifdef CONFIG_SONY_FUSB301A
	{
		I2C_BOARD_INFO("fusb301a", 0x21 /* I2C address */),
		.platform_data = &sony_fusb301a_platform_data,
	},
	#endif
	#ifdef CONFIG_SONY_FUSB303D
	{
		I2C_BOARD_INFO("fusb303d", 0x31 /* I2C address */),
		.platform_data = &sony_fusb303d_platform_data,
	},
	#endif
};

static int __init icx_usbc_init(void)
{
	int rv;

	rv = i2c_register_board_info(
		1, /* I2C bus number */
		i2c_icx_usbc_devs_info,
		ARRAY_SIZE(i2c_icx_usbc_devs_info));

	if (rv < 0) {
		pr_err("i2c_register_board_info(): error %d occurred.\n", rv);
		pr_err("%s(): [%d]\n", __func__, __LINE__);
		return rv;
	}

	return 0;
}

arch_initcall(icx_usbc_init);

