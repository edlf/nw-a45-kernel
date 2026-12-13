/*
 * ICX MAX1704X device.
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
#include <mach/icx_pm_helper.h>

#include <linux/power/sony_max1704x.h>

static const struct sony_max1704x_thermal_info
		sony_max1704x_thermal_info_0[] = {
	{ -20.0f, 1169 },
	{ -19.5f, 1166 },
	{ -19.0f, 1162 },
	{ -18.5f, 1158 },
	{ -18.0f, 1154 },
	{ -17.5f, 1150 },
	{ -17.0f, 1146 },
	{ -16.5f, 1141 },
	{ -16.0f, 1137 },
	{ -15.5f, 1133 },
	{ -15.0f, 1128 },
	{ -14.5f, 1124 },
	{ -14.0f, 1119 },
	{ -13.5f, 1114 },
	{ -13.0f, 1109 },
	{ -12.5f, 1104 },
	{ -12.0f, 1099 },
	{ -11.5f, 1094 },
	{ -11.0f, 1089 },
	{ -10.5f, 1084 },
	{ -10.0f, 1078 },
	{  -9.5f, 1073 },
	{  -9.0f, 1067 },
	{  -8.5f, 1062 },
	{  -8.0f, 1056 },
	{  -7.5f, 1050 },
	{  -7.0f, 1044 },
	{  -6.5f, 1038 },
	{  -6.0f, 1032 },
	{  -5.5f, 1026 },
	{  -5.0f, 1020 },
	{  -4.5f, 1014 },
	{  -4.0f, 1007 },
	{  -3.5f, 1001 },
	{  -3.0f,  995 },
	{  -2.5f,  988 },
	{  -2.0f,  981 },
	{  -1.5f,  975 },
	{  -1.0f,  968 },
	{  -0.5f,  961 },
	{   0.0f,  954 },
	{   0.5f,  947 },
	{   1.0f,  940 },
	{   1.5f,  933 },
	{   2.0f,  925 },
	{   2.5f,  918 },
	{   3.0f,  911 },
	{   3.5f,  903 },
	{   4.0f,  896 },
	{   4.5f,  888 },
	{   5.0f,  881 },
	{   5.5f,  873 },
	{   6.0f,  866 },
	{   6.5f,  858 },
	{   7.0f,  850 },
	{   7.5f,  842 },
	{   8.0f,  835 },
	{   8.5f,  827 },
	{   9.0f,  819 },
	{   9.5f,  811 },
	{  10.0f,  803 },
	{  10.5f,  795 },
	{  11.0f,  787 },
	{  11.5f,  779 },
	{  12.0f,  771 },
	{  12.5f,  763 },
	{  13.0f,  755 },
	{  13.5f,  747 },
	{  14.0f,  739 },
	{  14.5f,  731 },
	{  15.0f,  723 },
	{  15.5f,  715 },
	{  16.0f,  707 },
	{  16.5f,  699 },
	{  17.0f,  691 },
	{  17.5f,  683 },
	{  18.0f,  675 },
	{  18.5f,  667 },
	{  19.0f,  659 },
	{  19.5f,  651 },
	{  20.0f,  643 },
	{  20.5f,  635 },
	{  21.0f,  627 },
	{  21.5f,  619 },
	{  22.0f,  612 },
	{  22.5f,  604 },
	{  23.0f,  596 },
	{  23.5f,  588 },
	{  24.0f,  581 },
	{  24.5f,  573 },
	{  25.0f,  566 },
	{  25.5f,  558 },
	{  26.0f,  551 },
	{  26.5f,  543 },
	{  27.0f,  536 },
	{  27.5f,  528 },
	{  28.0f,  521 },
	{  28.5f,  514 },
	{  29.0f,  507 },
	{  29.5f,  500 },
	{  30.0f,  493 },
	{  30.5f,  486 },
	{  31.0f,  479 },
	{  31.5f,  472 },
	{  32.0f,  465 },
	{  32.5f,  458 },
	{  33.0f,  451 },
	{  33.5f,  445 },
	{  34.0f,  438 },
	{  34.5f,  432 },
	{  35.0f,  425 },
	{  35.5f,  419 },
	{  36.0f,  413 },
	{  36.5f,  406 },
	{  37.0f,  400 },
	{  37.5f,  394 },
	{  38.0f,  388 },
	{  38.5f,  382 },
	{  39.0f,  376 },
	{  39.5f,  371 },
	{  40.0f,  365 },
	{  40.5f,  359 },
	{  41.0f,  354 },
	{  41.5f,  348 },
	{  42.0f,  343 },
	{  42.5f,  337 },
	{  43.0f,  332 },
	{  43.5f,  327 },
	{  44.0f,  321 },
	{  44.5f,  316 },
	{  45.0f,  311 },
	{  45.5f,  306 },
	{  46.0f,  301 },
	{  46.5f,  297 },
	{  47.0f,  292 },
	{  47.5f,  287 },
	{  48.0f,  282 },
	{  48.5f,  278 },
	{  49.0f,  273 },
	{  49.5f,  269 },
	{  50.0f,  265 },
	{  50.5f,  260 },
	{  51.0f,  256 },
	{  51.5f,  252 },
	{  52.0f,  248 },
	{  52.5f,  244 },
	{  53.0f,  240 },
	{  53.5f,  236 },
	{  54.0f,  232 },
	{  54.5f,  228 },
	{  55.0f,  224 },
	{  55.5f,  221 },
	{  56.0f,  217 },
	{  56.5f,  213 },
	{  57.0f,  210 },
	{  57.5f,  206 },
	{  58.0f,  203 },
	{  58.5f,  200 },
	{  59.0f,  196 },
	{  59.5f,  193 },
	{  60.0f,  190 },
	{  60.5f,  187 },
	{  61.0f,  184 },
	{  61.5f,  181 },
	{  62.0f,  178 },
	{  62.5f,  175 },
	{  63.0f,  172 },
	{  63.5f,  169 },
	{  64.0f,  166 },
	{  64.5f,  163 },
	{  65.0f,  161 },
	{  65.5f,  158 },
	{  66.0f,  155 },
	{  66.5f,  153 },
	{  67.0f,  150 },
	{  67.5f,  148 },
	{  68.0f,  145 },
	{  68.5f,  143 },
	{  69.0f,  141 },
	{  69.5f,  138 },
	{  70.0f,  136 },
};

/* for 2CELL plus */
static const unsigned char sony_max1704x_model_data_0[] = {
	0x9D, 0x80, 0xA5, 0xB0, 0xAB, 0xA0, 0xAE, 0x40,
	0xB0, 0xF0, 0xB2, 0xE0, 0xB4, 0xD0, 0xB6, 0xB0,
	0xB8, 0x80, 0xBA, 0x60, 0xBE, 0xC0, 0xC0, 0xD0,
	0xC2, 0xB0, 0xC4, 0xB0, 0xC6, 0xA0, 0xCA, 0xD0,
	0x02, 0xA0, 0x08, 0xD0, 0x07, 0xB0, 0x0F, 0x90,
	0x13, 0x40, 0x13, 0x90, 0x12, 0xB0, 0x0D, 0xB0,
	0x0B, 0x90, 0x09, 0x40, 0x0D, 0x60, 0x0F, 0x60,
	0x0B, 0xB0, 0x0B, 0xF0, 0x08, 0xC0, 0x08, 0xC0,
};

static const unsigned char sony_max1704x_rcomp_data_0[] = {
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
};

static struct sony_max1704x_platform_data sony_max1704x_platform_data_0 = {
	.id                   = MAX1704X_ID_ANALOG_PLUS,
	.i2c_speed            = 375,
	.gpio_alert_port      = 199,
	.gpio_alert_pull      = GPIO_PULL_ENABLE,
	.irq_alert_num        = 111,
	.vcell_rate           = 2,
	.vcell_low_limit      = 6000000, /* uV */
	.gpio_ds_power_en     = GPIO_UNSUPPORTED,
	.keep_voltage_en      = 0, /* 0:disable 1:enable */
	/* temp adjsut */
	.adjust_interval      = 60, /* sec */
	.thermal_channel      = 5,
	.thermal_samples      = 4,
	.thermal_table        = sony_max1704x_thermal_info_0, /* use same */
	.thermal_table_count  = ARRAY_SIZE(sony_max1704x_thermal_info_0),
	.rcomp_ini            = 48,
	.temp_co_up           = -0.5625,
	.temp_co_down         = -0.625,
	/* model data */
	.model_data           = sony_max1704x_model_data_0,
	.rcomp_data           = sony_max1704x_rcomp_data_0,
	.ocv_test             = 54480,
	.check_min            = 139,
	.check_max            = 141,
	/* capacity table */
	.capacity_table       = NULL, /* use chip feature */
	.capacity_table_count = 0,
};
static struct i2c_board_info i2c_sony_max1704x_dev_info_0 __initdata = {
	I2C_BOARD_INFO("max1704x", 0x36 /* I2C address */),
	.platform_data = &sony_max1704x_platform_data_0,
};

/* for 2CELL minus */
static struct sony_max1704x_capacity_info sony_max1704x_capacity_info_1[] = {
	{  0, 6000000},
	{  2, 6370000},
	{  4, 6540000},
	{ 10, 6680000},
	{ 20, 6900000},
	{ 60, 7330000},
	{100, 7800000},
};
static struct sony_max1704x_platform_data sony_max1704x_platform_data_1 = {
	.id                   = MAX1704X_ID_ANALOG_MINUS,
	.i2c_speed            = 375,
	.gpio_alert_port      = 9,
	.gpio_alert_pull      = GPIO_PULL_ENABLE,
	.irq_alert_num        = 157,
	.vcell_rate           = 2,
	.vcell_low_limit      = 0, /* uV */
	.gpio_ds_power_en     = 118,
	.keep_voltage_en      = 1, /* 0:disable 1:enable */
	/* temp adjust */
	.adjust_interval      = 0, /* disable thermal adjustment */
	.thermal_channel      = 0,
	.thermal_samples      = 0,
	.thermal_table        = NULL,
	.thermal_table_count  = 0,
	.rcomp_ini            = 0x00,
	.temp_co_up           = 0,
	.temp_co_down         = 0,
	/* model data */
	.model_data           = NULL, /* not use model data */
	.rcomp_data           = NULL,
	.ocv_test             = 0x0000,
	.check_min            = 0x00,
	.check_max            = 0x00,
	/* capacity table */
	.capacity_table       = sony_max1704x_capacity_info_1,
	.capacity_table_count = ARRAY_SIZE(sony_max1704x_capacity_info_1),
};
static struct i2c_board_info i2c_sony_max1704x_dev_info_1 __initdata = {
	I2C_BOARD_INFO("max1704x", 0x36 /* I2C address */),
	.platform_data = &sony_max1704x_platform_data_1,
};

/* for 1CELL */
static const unsigned char sony_max1704x_model_data_2[] = {
	0x85, 0x00, 0xB0, 0x30,	0xB7, 0xC0, 0xB9, 0x50,
	0xBA, 0xE0, 0xBB, 0xF0, 0xBC, 0xF0, 0xBD, 0xF0,
	0xBF, 0x10, 0xC0, 0x50, 0xC2, 0xD0, 0xC5, 0x50,
	0xC7, 0xF0, 0xCA, 0xA0, 0xCF, 0x30, 0xD1, 0xE0,
	0x00, 0x20, 0x03, 0x90, 0x0F, 0xD0, 0x0F, 0xD0,
	0x15, 0xE0, 0x18, 0x30, 0x24, 0x00, 0x18, 0x40,
	0x17, 0x20, 0x0C, 0xD0, 0x0C, 0x10, 0x0C, 0x10,
	0x0B, 0x10, 0x09, 0x40, 0x05, 0xE0, 0x05, 0xE0,
};
static const unsigned char sony_max1704x_rcomp_data_2[] = {
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
	0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00,
};
static struct sony_max1704x_platform_data sony_max1704x_platform_data_2 = {
	.id                   = MAX1704X_ID_DIGITAL,
	.i2c_speed            = 375,
	.gpio_alert_port      = 103,
	.gpio_alert_pull      = GPIO_PULL_ENABLE,
	.irq_alert_num        = 76,
	.vcell_rate           = 1,
	.vcell_low_limit      = 3350000, /* uV */
	.gpio_ds_power_en     = GPIO_UNSUPPORTED,
	.keep_voltage_en      = 0, /* 0:disable 1:enable */
	/* temp adjust */
	.adjust_interval      = 60, /* sec */
	.thermal_channel      = 5,
	.thermal_samples      = 4,
	.thermal_table        = sony_max1704x_thermal_info_0, /* use same */
	.thermal_table_count  = ARRAY_SIZE(sony_max1704x_thermal_info_0),
	.rcomp_ini            = 77,
	.temp_co_up           = -0.125,
	.temp_co_down         = -6.125,
	/* model data */
	.model_data           = sony_max1704x_model_data_2,
	.rcomp_data           = sony_max1704x_rcomp_data_2,
	.ocv_test             = 56288,
	.check_min            = 114,
	.check_max            = 116,
	/* capacity table */
	.capacity_table       = NULL, /* use chip feature */
	.capacity_table_count = 0,
};
static struct i2c_board_info i2c_sony_max1704x_dev_info_2 __initdata = {
	I2C_BOARD_INFO("max1704x", 0x36 /* I2C address */),
	.platform_data = &sony_max1704x_platform_data_2,
};

static int __init icx_max1704x_init(void)
{
	int ret;
	int ch_p = 0;
	int ch_m = 1;

	if (icx_pm_helper_bid3 == ICX_BID3_BB) {
		ch_p = 1;
		ch_m = 0;
	}

	ret = i2c_register_board_info(ch_p, &i2c_sony_max1704x_dev_info_0, 1);
	if (ret != 0) {
		pr_err(
			"%s: Fail to register device. name=max1704x(0), ret=%d\n",
			__func__,
			ret);
	}

	ret = i2c_register_board_info(ch_m, &i2c_sony_max1704x_dev_info_1, 1);
	if (ret != 0) {
		pr_err(
			"%s: Fail to register device. name=max1704x(1), ret=%d\n",
			__func__,
			ret);
	}

	ret = i2c_register_board_info(2, &i2c_sony_max1704x_dev_info_2, 1);
	if (ret != 0) {
		pr_err(
			"%s: Fail to register device. name=max1704x(2), ret=%d\n",
			__func__,
			ret);
	}

	return 0;
}

arch_initcall(icx_max1704x_init);

