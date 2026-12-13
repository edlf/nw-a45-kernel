/*
 * Copyright 2016 Sony Corporation
 * File changed on 2016-01-20
 */
/*
* Copyright (C) 2011-2015 MediaTek Inc.
*
* This program is free software: you can redistribute it and/or modify it under the terms of the
* GNU General Public License version 2 as published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; 
* without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
* See the GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License along with this program.
* If not, see <http://www.gnu.org/licenses/>.
*/
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/init.h>
#include <linux/i2c.h>
#include <linux/delay.h>

#include <mach/mt_typedefs.h>
#include <mach/mt_gpio.h>
#include <mach/mt_pm_ldo.h>

static struct i2c_board_info __initdata mt_audio_i2c_devs_info[] = {
    {
        I2C_BOARD_INFO("pcm1795", (0x98>>1)),
    },
};


static int __init mt_audio_i2c_devs_init(void)
{
    printk("pcm1795 %s()\n", __func__);    
    int err;

    err = i2c_register_board_info(0, mt_audio_i2c_devs_info, ARRAY_SIZE(mt_audio_i2c_devs_info));//1->bx8590p1_emmc 0->bx8590m2_emmc

    if (err) {
        printk("%s() call i2c_register_board_info() fail:%d\n", __func__, err);
    }
    return 0;
}
arch_initcall(mt_audio_i2c_devs_init);
