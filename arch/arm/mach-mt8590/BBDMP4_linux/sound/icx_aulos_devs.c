/*
 * Audio driver for ICX Aulos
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
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/init.h>
#include <linux/i2c.h>

#include <sound/ak4497_dual.h>

/***********/
/*@ macros */
/***********/

/* #define TRACE_PRINT_ON */
#define TRACE_TAG "####### "

/* trace print macro */
#ifdef TRACE_PRINT_ON
	#define print_trace(fmt, args...) pr_info(TRACE_TAG "" fmt, ##args)
#else
	#define print_trace(fmt, args...) pr_debug(TRACE_TAG "" fmt, ##args)
#endif

static struct ak4497_dual_platform_data ak4497_l_platform_data = {
	.port_xrst = 19,
	.i2c_timing = 375,
};

static struct ak4497_dual_platform_data ak4497_r_platform_data = {
	.port_xrst = 201,
	.i2c_timing = 375,
};

static struct i2c_board_info icx_aulos_devs_info[] __initdata = {
	{
		I2C_BOARD_INFO(AK4497_DEVICE_L_NAME, 0x10),
		.platform_data = &ak4497_l_platform_data,
	},
	{
		I2C_BOARD_INFO(AK4497_DEVICE_R_NAME, 0x11),
		.platform_data = &ak4497_r_platform_data,
	},
};

static int __init icx_aulos_devs_init(void)
{
	int err;

	print_trace("%s()\n", __func__);

	err = i2c_register_board_info(
		0,
		icx_aulos_devs_info,
		ARRAY_SIZE(icx_aulos_devs_info));
	if (err)
		pr_err("%s() call icx i2c_register_board_info() fail:%d\n",
		       __func__, err);

	return 0;
}

arch_initcall(icx_aulos_devs_init);
