/*
 * Copyright 2017, 2018 Sony Corporation
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/init.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/nfc/cxd22xx.h>

#include <mach/mt_typedefs.h>
#include <mach/mt_gpio.h>
#include <mach/mt_pm_ldo.h>
#include <mach/mt_gpio_base.h>
#include <mach/icx_pm_helper.h>
#include <nfc_board_devs.h>
#include <cust_eint.h>

/* platform_data */
static struct cxd224x_platform_data cxd224x_pdata = {
	.irq_num    = CUST_EINT_IRQ_SONY_DMP_NFC_NUM,
	.irq_type   = CUST_EINT_IRQ_SONY_DMP_NFC_TYPE,
	.irq_gpio   = CXDNFC_IRQ,
	.wake_gpio  = CXDNFC_PON,
	.rst_gpio   = CXDNFC_RST2,
	.en_gpio    = CXDNFC_LEN,
	.vbat_gpio  = CXDNFC_LDO29_EN,
	.timing     = 375,
};

static struct i2c_board_info i2c_devs[] __initdata = {
	{
		I2C_BOARD_INFO("cxd224x-i2c", CXDNFC_I2C_ADR),
		.platform_data = &cxd224x_pdata,
		.irq = CUST_EINT_IRQ_SONY_DMP_NFC_NUM
	},
};

static int __init icx_nfc_i2c_devs_init(void)
{
	int err;

	pr_info("cxd224x %s()\n", __func__);

	if ((icx_pm_helper_bid3 == ICX_BID3_BB) ||
	    (icx_pm_helper_bid2 != ICX_BID2_1291))
		cxd224x_pdata.rst_gpio = CXDNFC_RST1;

	err = i2c_register_board_info(CXDNFC_I2C_CH,
				      i2c_devs,
				      ARRAY_SIZE(i2c_devs));
	if (err)
		pr_err("%s() call i2c_register_board_info() fail:%d\n",
			__func__,
			err);

	return 0;
}
arch_initcall(icx_nfc_i2c_devs_init);
