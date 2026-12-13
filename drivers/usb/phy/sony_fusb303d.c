/*
 * sony_fusb303d.c
 *
 * Copyright 2017 Sony Corporation.
 * Author: Sony Corporation.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/err.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/spinlock.h>
#include <linux/semaphore.h>
#include <linux/suspend.h>
#include <linux/i2c.h>
#include <mach/mt_gpio.h>
#include <mach/eint.h>

#ifdef CONFIG_REGMON_DEBUG
#include <mach/regmon.h>
#endif

#include <linux/usb/sony_fusb303d.h>
#include <linux/usb/sony_usbc.h>

/*
 ***********************
 * @ global_definitions
 ***********************
 */

#define print_debug(ctx, fmt, args ...) \
	dev_dbg(&ctx->i2c->dev, fmt "\n", ##args)

#define print_info(ctx, fmt, args ...) \
	dev_info(&ctx->i2c->dev, fmt "\n", ##args)

#define print_warning(ctx, fmt, args ...) \
	dev_warn(&ctx->i2c->dev, fmt "\n", ##args)

#define print_error(ctx, fmt, args ...) \
	dev_err(&ctx->i2c->dev, "%s(): " fmt "\n", __func__, ##args)

#define lib_failure(ctx, name, err) \
	dev_err(&ctx->i2c->dev, "%s error %d occurred.\n", name, err)

#define back_trace(ctx) \
	dev_err(&ctx->i2c->dev, "%s(): [%d]\n", __func__, __LINE__)

#define MT_GPIO_ENCODE(_pin) ((_pin) | 0x80000000)

#define FUSB303D_REG_DEVICE_ID   0x01
#define FUSB303D_REG_DEVICE_TYPE 0x02
#define FUSB303D_REG_PORTROLE    0x03
#define FUSB303D_REG_CONTROL     0x04
#define FUSB303D_REG_CONTROL1    0x05
#define FUSB303D_REG_MANUAL      0x09
#define FUSB303D_REG_RESET       0x0A
#define FUSB303D_REG_MASK        0x0E
#define FUSB303D_REG_MASK1       0x0F
#define FUSB303D_REG_STATUS      0x11
#define FUSB303D_REG_STATUS1     0x12
#define FUSB303D_REG_TYPE        0x13
#define FUSB303D_REG_INTERRUPT   0x14
#define FUSB303D_REG_INTERRUPT1  0x15

/* portrole register */
#define FUSB303D_ORIENTDEB   0x40
#define FUSB303D_TRY_MASK    0x30
#define FUSB303D_TRY_DISABLE 0x30
#define FUSB303D_TRY_SRC     0x20
#define FUSB303D_TRY_SNK     0x10
#define FUSB303D_TRY_NORMAL  0x00
#define FUSB303D_AUDIOACC    0x08
#define FUSB303D_MODE_MASK   0x3f
#define FUSB303D_MODE_DRP    0x04
#define FUSB303D_MODE_SNK    0x02
#define FUSB303D_MODE_SRC    0x01
#define FUSB303D_MODE_DRP_SNK    0x14
#define FUSB303D_MODE_DRP_SRC    0x24

/* control register */
#define FUSB303D_T_DRP_MASK      0xC0
#define FUSB303D_T_DRP_90MS      0xC0
#define FUSB303D_T_DRP_80MS      0x80
#define FUSB303D_T_DRP_70MS      0x40
#define FUSB303D_T_DRP_60MS      0x00
#define FUSB303D_DRPTOGGLE_MASK  0x30
#define FUSB303D_DRPTOGGLE_30P   0x30
#define FUSB303D_DRPTOGGLE_40P   0x20
#define FUSB303D_DRPTOGGLE_50P   0x10
#define FUSB303D_DRPTOGGLE_60P   0x00
#define FUSB303D_DCABLE_EN       0x08
#define FUSB303D_HOST_CUR_MASK   0x06
#define FUSB303D_HOST_CUR_3000MA 0x06
#define FUSB303D_HOST_CUR_1500MA 0x04
#define FUSB303D_HOST_CUR_LEGACY 0x02
#define FUSB303D_INT_MASK        0x01

/* control1 register */
#define FUSB303D_REMEDY_EN        0x80
#define FUSB303D_AUTO_SNK_TH_MASK 0x60
#define FUSB303D_AUTO_SNK_TH_3V3  0x60
#define FUSB303D_AUTO_SNK_TH_3V2  0x40
#define FUSB303D_AUTO_SNK_TH_3V1  0x20
#define FUSB303D_AUTO_SNK_TH_3V0  0x00
#define FUSB303D_AUTO_SNK_EN      0x10
#define FUSB303D_ENABLE           0x08
#define FUSB303D_RCCDEB_MASK      0x07
#define FUSB303D_RCCDEB_180MS     0x06
#define FUSB303D_RCCDEB_170MS     0x05
#define FUSB303D_RCCDEB_160MS     0x04
#define FUSB303D_RCCDEB_150MS     0x03
#define FUSB303D_RCCDEB_140MS     0x02
#define FUSB303D_RCCDEB_130MS     0x01
#define FUSB303D_RCCDEB_120MS     0x00

/* mask register */
#define FUSB303D_M_ORIENT   0x40
#define FUSB303D_M_FAULT    0x20
#define FUSB303D_M_VBUS_CHG 0x10
#define FUSB303D_M_AUTOSNK  0x08
#define FUSB303D_M_BC_LVL   0x04
#define FUSB303D_M_DETACH   0x02
#define FUSB303D_M_ATTACH   0x01

/* status register */
#define FUSB303D_AUTOSNK          0x80
#define FUSB303D_VSAFE0V          0x40
#define FUSB303D_ORIENT_MASK      0x30
#define FUSB303D_ORIENT_FAULT     0x30
#define FUSB303D_ORIENT_CC2       0x20
#define FUSB303D_ORIENT_CC1       0x10
#define FUSB303D_ORIENT_NONE      0x00
#define FUSB303D_VBUS_OK          0x08
#define FUSB303D_BC_LVL_MASK      0x06
#define FUSB303D_BC_LVL_RD_3000MA 0x06
#define FUSB303D_BC_LVL_RD_1500MA 0x04
#define FUSB303D_BC_LVL_RD_LEGACY 0x02
#define FUSB303D_BC_LVL_RA_NONE   0x00
#define FUSB303D_ATTACH           0x01

/* status1 register */
#define FUSB303D_FAULT  0x02
#define FUSB303D_REMEDY 0x01

/* type register */
/* swap source and sink */
#define FUSB303D_TYPE_MASK   0x7B
#define FUSB303D_DEBUGSNK    0x40
#define FUSB303D_DEBUGSRC    0x20
#define FUSB303D_SOURCE      0x10
#define FUSB303D_SINK        0x08
#define FUSB303D_ACTIVECABLE 0x04
#define FUSB303D_AUDIOVBUS   0x02
#define FUSB303D_AUDIO       0x01

/* interrupt register */
#define FUSB303D_I_ORIENT   0x40
#define FUSB303D_I_FAULT    0x20
#define FUSB303D_I_VBUS_CHG 0x10
#define FUSB303D_I_AUTOSNK  0x08
#define FUSB303D_I_BC_LVL   0x04
#define FUSB303D_I_DETACH   0x02
#define FUSB303D_I_ATTACH   0x01

/* interrupt1 register */
#define FUSB303D_I_REM_VBOFF 0x40
#define FUSB303D_I_REM_VBON  0x20
#define FUSB303D_I_REM_FAIL  0x08
#define FUSB303D_I_FRC_FAIL  0x04
#define FUSB303D_I_FRC_SUCC  0x02
#define FUSB303D_I_REMEDY    0x01

struct fusb303d_context {
	struct i2c_client *i2c;

	struct sony_fusb303d_platform_data *pdat;

	struct mutex mutex_reg;

	unsigned long gpio_xusbc_int;
	unsigned long gpio_usbc_id;
	unsigned long gpio_xusbc_en;

	unsigned int irq_xusbc_int;
	struct delayed_work work_xusbc_int;
};

static struct fusb303d_context *global_ctx;

bool sony_fusb303d_ok;
EXPORT_SYMBOL(sony_fusb303d_ok);

/*
 *******************
 * @ basic_routines
 *******************
 */

static int strlen2(const char *str)
{
	int len = 0;

	while (1) {
		if (*(str + len) < 0x20
		||  *(str + len) > 0x7E)
			break;
		len++;
	}

	return len;
}

static int comp_str(const char *str1, const char *str2)
{
	int len1;
	int len2;
	int n;

	len1 = strlen2(str1);
	len2 = strlen2(str2);

	if (len1 != len2)
		return 1;

	for (n = 0; n < len1; n++) {
		if (*(str1 + n) != *(str2 + n))
			return 1;
	}

	return 0;
}

/*
 ********************
 * @ register_access
 ********************
 */

static int fusb303d_read_reg_core(
	struct fusb303d_context *ctx,
	uint8_t addr,
	uint8_t *value)
{
	struct i2c_msg msg[2];
	int rv;

	msg[0].addr = ctx->i2c->addr;
	msg[0].flags = 0;
	msg[0].len = 1;
	msg[0].buf = &addr;
	msg[0].timing = ctx->pdat->i2c_speed;
	msg[0].ext_flag = 0;

	msg[1].addr = ctx->i2c->addr;
	msg[1].flags = I2C_M_RD;
	msg[1].len = 1;
	msg[1].buf = value;
	msg[1].timing = ctx->pdat->i2c_speed;
	msg[1].ext_flag = 0;

	rv = i2c_transfer(ctx->i2c->adapter, msg, 2);
	if (rv < 0) {
		lib_failure(ctx, "i2c_transfer(read):", rv);
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb303d_write_reg_core(
	struct fusb303d_context *ctx,
	uint8_t addr,
	uint8_t value)
{
	struct i2c_msg msg;
	uint8_t buf[2] = { 0 };
	int rv;

	buf[0] = addr;
	buf[1] = value;
	msg.addr = ctx->i2c->addr;
	msg.flags = 0;
	msg.len = 2;
	msg.buf = buf;
	msg.timing = ctx->pdat->i2c_speed;
	msg.ext_flag = 0;

	rv = i2c_transfer(ctx->i2c->adapter, &msg, 1);
	if (rv < 0) {
		lib_failure(ctx, "i2c_transfer(write):", rv);
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb303d_read_reg(
	struct fusb303d_context *ctx,
	uint8_t addr,
	uint8_t *value)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = fusb303d_read_reg_core(ctx, addr, value);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

static int fusb303d_write_reg(
	struct fusb303d_context *ctx,
	uint8_t addr,
	uint8_t value)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = fusb303d_write_reg_core(ctx, addr, value);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

static int fusb303d_modify_reg(
	struct fusb303d_context *ctx,
	uint8_t addr,
	uint8_t mask,
	uint8_t value)
{
	uint8_t tmp;
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = fusb303d_read_reg_core(ctx, addr, &tmp);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

	tmp = (tmp & ~mask) | (value & mask);

	rv = fusb303d_write_reg_core(ctx, addr, tmp);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

/*
 ***********************
 * @ monotonic_routines
 ***********************
 */

static int fusb303d_issue_event(struct fusb303d_context *ctx, char *event)
{
	char *envp[2];
	int rv;

	envp[0] = event;
	envp[1] = NULL;

	rv = kobject_uevent_env(&ctx->i2c->dev.kobj, KOBJ_CHANGE, envp);
	if (rv < 0) {
		lib_failure(ctx, "kobject_uevent_env()", rv);
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static void fusb303d_show_interrupt(
	struct fusb303d_context *ctx,
	uint8_t interrupt0,
	uint8_t interrupt1)
{
	print_info(ctx, "interrupt0(0x14) = %02X", interrupt0);
	if (interrupt0 & FUSB303D_I_ORIENT)
		print_debug(ctx, "  I_ORIENT");
	if (interrupt0 & FUSB303D_I_FAULT)
		print_debug(ctx, "  I_FAULT");
	if (interrupt0 & FUSB303D_I_VBUS_CHG)
		print_debug(ctx, "  I_VBUS_CHG");
	if (interrupt0 & FUSB303D_I_AUTOSNK)
		print_debug(ctx, "  I_AUTOSNK");
	if (interrupt0 & FUSB303D_I_BC_LVL)
		print_debug(ctx, "  I_BC_LVL");
	if (interrupt0 & FUSB303D_I_DETACH)
		print_debug(ctx, "  I_DETACH");
	if (interrupt0 & FUSB303D_I_ATTACH)
		print_debug(ctx, "  I_ATATCH");

	print_info(ctx, "interrupt1(0x15) = %02X", interrupt1);
	if (interrupt1 & FUSB303D_I_REM_VBOFF)
		print_debug(ctx, "  I_REM_VBOFF");
	if (interrupt1 & FUSB303D_I_REM_VBON)
		print_debug(ctx, "  I_REM_VBON");
	if (interrupt1 & FUSB303D_I_REM_FAIL)
		print_debug(ctx, "  I_REM_FAIL");
	if (interrupt1 & FUSB303D_I_FRC_FAIL)
		print_debug(ctx, "  I_FRC_FAIL");
	if (interrupt1 & FUSB303D_I_FRC_SUCC)
		print_debug(ctx, "  I_FRC_SUCC");
	if (interrupt1 & FUSB303D_I_REMEDY)
		print_debug(ctx, "  I_REMEDY");
}

static void fusb303d_show_stat(
	struct fusb303d_context *ctx,
	uint8_t status0,
	uint8_t status1,
	uint8_t type)
{
	print_debug(ctx, "status(0x11) = %02X", status0);
	if ((status0 & FUSB303D_AUTOSNK) == FUSB303D_AUTOSNK)
		print_debug(ctx, "  AUTOSNK : on");
	if ((status0 & FUSB303D_AUTOSNK) == 0x00)
		print_debug(ctx, "  AUTOSNK : off");
	if ((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_FAULT)
		print_debug(ctx, "  ORIENT  : fault");
	if ((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_CC2)
		print_debug(ctx, "  ORIENT  : CC = CC2");
	if ((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_CC1)
		print_debug(ctx, "  ORIENT  : CC = CC1");
	if ((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_NONE)
		print_debug(ctx, "  ORIENT  : none");
	if ((status0 & FUSB303D_VBUS_OK) == FUSB303D_VBUS_OK)
		print_debug(ctx, "  VBUS    : valid");
	if ((status0 & FUSB303D_VBUS_OK) == 0x00)
		print_debug(ctx, "  VBUS    : invalid");
	if ((status0 & FUSB303D_BC_LVL_MASK) == FUSB303D_BC_LVL_RD_3000MA)
		print_debug(ctx, "  BC lvl  : Rd 3A");
	if ((status0 & FUSB303D_BC_LVL_MASK) == FUSB303D_BC_LVL_RD_1500MA)
		print_debug(ctx, "  BC lvl  : Rd 1.5A");
	if ((status0 & FUSB303D_BC_LVL_MASK) == FUSB303D_BC_LVL_RD_LEGACY)
		print_debug(ctx, "  BC lvl  : Rd normal current");
	if ((status0 & FUSB303D_BC_LVL_MASK) == FUSB303D_BC_LVL_RA_NONE)
		print_debug(ctx, "  BC lvl  : Ra or unattached");
	if ((status0 & FUSB303D_ATTACH) == FUSB303D_ATTACH)
		print_debug(ctx, "  target  : attached");
	if ((status0 & FUSB303D_ATTACH) == 0x00)
		print_debug(ctx, "  target  : detached");

	print_debug(ctx, "status1(0x12) = %02X", status1);
	if ((status1 & FUSB303D_FAULT) == FUSB303D_FAULT)
		print_debug(ctx, "  SNK vRD : invalid");
	if ((status1 & FUSB303D_FAULT) == 0x00)
		print_debug(ctx, "  SNK vRD : valid");
	if ((status1 & FUSB303D_REMEDY) == FUSB303D_REMEDY)
		print_debug(ctx, "  REMEDY  : active");
	if ((status1 & FUSB303D_REMEDY) == 0x00)
		print_debug(ctx, "  REMEDY  : inactive");

	print_debug(ctx, "type(0x13) = %02X", type);
	if (type & FUSB303D_DEBUGSRC)
		print_debug(ctx, "  source debug accessory");
	if (type & FUSB303D_DEBUGSNK)
		print_debug(ctx, "  sink debug accessory");
	if (type & FUSB303D_SINK)
		print_debug(ctx, "  sink");
	if (type & FUSB303D_SOURCE)
		print_debug(ctx, "  source");
	if (type & FUSB303D_ACTIVECABLE)
		print_debug(ctx, "  active cable");
	if (type & FUSB303D_AUDIOVBUS)
		print_debug(ctx, "  audio accessory with VBUS");
	if (type & FUSB303D_AUDIO)
		print_debug(ctx, "  audio accessory");
}

static int fusb303d_initialize_chip(
	struct fusb303d_context *ctx)
{
	int rv;

	/* setup mask register */
	rv = fusb303d_modify_reg(
		ctx,
		FUSB303D_REG_MASK,
		FUSB303D_M_VBUS_CHG,
		FUSB303D_M_VBUS_CHG);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	/* setup control register */
	rv = fusb303d_modify_reg(
		ctx,
		FUSB303D_REG_CONTROL,
		FUSB303D_DCABLE_EN,
		0);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	/* setup control1 register */
	rv = fusb303d_modify_reg(
		ctx,
		FUSB303D_REG_CONTROL1,
		FUSB303D_REMEDY_EN | FUSB303D_AUTO_SNK_EN | FUSB303D_ENABLE,
		FUSB303D_ENABLE);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb303d_get_supported_modes(
	struct fusb303d_context *ctx,
	int *modes)
{
	uint8_t val;
	int rv;

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_PORTROLE, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	switch (val & FUSB303D_MODE_MASK) {

	case FUSB303D_MODE_DRP:
		*modes = SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP;
		break;
	case FUSB303D_MODE_SNK:
		*modes = SONY_USBC_SUPPORTED_MODES_UFP;
		break;
	case FUSB303D_MODE_SRC:
		*modes = SONY_USBC_SUPPORTED_MODES_DFP;
		break;
	case FUSB303D_MODE_DRP_SNK:
		*modes = SONY_USBC_SUPPORTED_MODES_DRP_UFP;
		break;
	case FUSB303D_MODE_DRP_SRC:
		*modes = SONY_USBC_SUPPORTED_MODES_DRP_DFP;
		break;
	default:
		print_error(ctx, "%02X are unknown mode.", val);
		return -ENXIO;
	}

	return 0;
}

static int fusb303d_set_supported_modes(
	struct fusb303d_context *ctx,
	int modes)
{
	uint8_t val;
	int rv;

	switch (modes) {

	case SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP:
		val = FUSB303D_MODE_DRP;
		break;

	case SONY_USBC_SUPPORTED_MODES_UFP:
		val = FUSB303D_MODE_SNK;
		break;

	case SONY_USBC_SUPPORTED_MODES_DFP:
		val = FUSB303D_MODE_SRC;
		break;

	case SONY_USBC_SUPPORTED_MODES_DRP_UFP:
		val = FUSB303D_MODE_DRP_SNK;
		break;

	case SONY_USBC_SUPPORTED_MODES_DRP_DFP:
		val = FUSB303D_MODE_DRP_SRC;
		break;

	default:
		print_error(ctx, "%d are invalid modes.", modes);
		return -EINVAL;
	}

	rv = fusb303d_modify_reg(
		ctx,
		FUSB303D_REG_PORTROLE,
		FUSB303D_MODE_MASK,
		val
		);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb303d_get_host_current(
	struct fusb303d_context *ctx,
	int *cur)
{
	uint8_t val;
	int rv;

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_CONTROL, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	switch (val & FUSB303D_HOST_CUR_MASK) {

	case FUSB303D_HOST_CUR_LEGACY:
		*cur = SONY_USBC_HOST_CURRENT_LEGACY;
		break;

	case FUSB303D_HOST_CUR_1500MA:
		*cur = SONY_USBC_HOST_CURRENT_1500MA;
		break;

	case FUSB303D_HOST_CUR_3000MA:
		*cur = SONY_USBC_HOST_CURRENT_3000MA;
		break;

	default:
		print_error(ctx, "%02X is unknown current.", val);
		return -ENXIO;
	}

	return 0;
}

static int fusb303d_set_host_current(
	struct fusb303d_context *ctx,
	int cur)
{
	uint8_t val;
	int rv;

	switch (cur) {

	case SONY_USBC_HOST_CURRENT_LEGACY:
		val = FUSB303D_HOST_CUR_LEGACY;
		break;

	case SONY_USBC_HOST_CURRENT_1500MA:
		val = FUSB303D_HOST_CUR_1500MA;
		break;

	case SONY_USBC_HOST_CURRENT_3000MA:
		val = FUSB303D_HOST_CUR_3000MA;
		break;

	default:
		print_error(ctx, "%d is invalid current.", cur);
		return -EINVAL;
	}

	rv = fusb303d_modify_reg(
		ctx,
		FUSB303D_REG_CONTROL,
		FUSB303D_HOST_CUR_MASK,
		val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb303d_get_target_type(
	struct fusb303d_context *ctx,
	int *type)
{
	uint8_t status0;
	uint8_t status1;
	uint8_t type0;
	int rv;

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_STATUS, &status0);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_STATUS1, &status1);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_TYPE, &type0);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	if (((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_NONE)
	&&  ((status0 & FUSB303D_BC_LVL_MASK) == FUSB303D_BC_LVL_RA_NONE)
	&&  ((status0 & FUSB303D_ATTACH) == 0)
	&&  (type0 == 0)) {
		*type = SONY_USBC_TARGET_TYPE_NONE;
		print_info(ctx, "target = none");
		return 0;
	}

	if ((((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_CC1)
	||   ((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_CC2))
	&&  ((status0 & FUSB303D_BC_LVL_MASK) == FUSB303D_BC_LVL_RA_NONE)
	&&  ((status0 & FUSB303D_ATTACH) == FUSB303D_ATTACH)
	&&  ((type0 & FUSB303D_TYPE_MASK) == FUSB303D_SINK)) {
		*type = SONY_USBC_TARGET_TYPE_DEVICE;
		print_info(ctx, "target = device");
		return 0;
	}

	if ((((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_CC1)
	||   ((status0 & FUSB303D_ORIENT_MASK) == FUSB303D_ORIENT_CC2))
	&&  ((status0 & FUSB303D_BC_LVL_MASK) != FUSB303D_BC_LVL_RA_NONE)
	&&  ((status0 & FUSB303D_ATTACH) == FUSB303D_ATTACH)
	&&  ((type0 & FUSB303D_TYPE_MASK) == FUSB303D_SOURCE)) {
		switch (status0 & FUSB303D_BC_LVL_MASK) {
		case FUSB303D_BC_LVL_RD_LEGACY:
			*type = SONY_USBC_TARGET_TYPE_HOST_LEGACY;
			print_info(ctx, "target = host (legacy)");
			break;
		case FUSB303D_BC_LVL_RD_1500MA:
			*type = SONY_USBC_TARGET_TYPE_HOST_1500MA;
			print_info(ctx, "target = host (1.5A)");
			break;
		case FUSB303D_BC_LVL_RD_3000MA:
			*type = SONY_USBC_TARGET_TYPE_HOST_3000MA;
			print_info(ctx, "target = host (3A)");
			break;
		}
		return 0;
	}

	*type = SONY_USBC_TARGET_TYPE_UNKNOWN;
	print_info(ctx, "target = unknown");
	fusb303d_show_stat(ctx, status0, status1, type0);

	return 0;
}

/*
 ***********************
 * @ interrupt_routines
 ***********************
 */

static void fusb303d_xusbc_int_handler(void)
{
	schedule_delayed_work(
		&global_ctx->work_xusbc_int,
		msecs_to_jiffies(global_ctx->pdat->debounce_delay));
	return;
}

static void fusb303d_xusbc_int_worker(struct work_struct *work)
{
	struct fusb303d_context *ctx = container_of(
		work,
		struct fusb303d_context,
		work_xusbc_int.work);
	uint8_t interrupt0;
	uint8_t interrupt1;
	int rv;

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_INTERRUPT, &interrupt0);
	if (rv < 0) {
		back_trace(ctx);
		interrupt0 = 0xFF;
	}
	rv = fusb303d_write_reg(ctx, FUSB303D_REG_INTERRUPT, interrupt0);
	if (rv < 0)
		back_trace(ctx);

	rv = fusb303d_read_reg(ctx, FUSB303D_REG_INTERRUPT1, &interrupt1);
	if (rv < 0) {
		back_trace(ctx);
		interrupt1 = 0xFF;
	}
	rv = fusb303d_write_reg(ctx, FUSB303D_REG_INTERRUPT1, interrupt1);
	if (rv < 0)
		back_trace(ctx);

	fusb303d_show_interrupt(ctx, interrupt0, interrupt1);
	fusb303d_issue_event(ctx, "EVENT=USBC CHANGE");
	mt_eint_unmask(ctx->irq_xusbc_int);

	return;
}

/*
 ***************************
 * @ driver_access_routines
 ***************************
 */

int sony_fusb303d_get_target_type(int *type)
{
	int rv;

	if (global_ctx == NULL) {
		pr_err("%s(): the driver is not initialized.\n", __func__);
		return -ENXIO;
	}

	rv = fusb303d_get_target_type(global_ctx, type);
	if (rv < 0) {
		back_trace(global_ctx);
		return rv;
	}

	return 0;
}
EXPORT_SYMBOL(sony_fusb303d_get_target_type);

/*
 *************************
 * @ user_access_routines
 *************************
 */

static ssize_t fusb303d_supported_modes_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct fusb303d_context *ctx;
	ssize_t result = 0;
	int mode;
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = fusb303d_get_supported_modes(ctx, &mode);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	result = snprintf(
		buf,
		PAGE_SIZE,
		"%s\n",
		sony_usbc_supported_modes_text[mode]);

	return result;
}

static ssize_t fusb303d_supported_modes_store(
	struct device *dev,
	struct device_attribute *attr,
	const char *buf,
	size_t size)
{
	struct fusb303d_context *ctx;
	ssize_t result;
	int rv;
	int n;

	/* force cast */
	result = (ssize_t)size;

	ctx = dev_get_drvdata(dev);

	for (n = 0; n < ARRAY_SIZE(sony_usbc_supported_modes_text); n++) {
		if (comp_str(buf, sony_usbc_supported_modes_text[n]) == 0)
			break;
	}
	if (n == ARRAY_SIZE(sony_usbc_supported_modes_text)) {
		print_error(ctx, "%s is invalid parameter.", buf);
		return -EINVAL;
	}

	print_info(
		ctx,
		"supported modes = %s",
		sony_usbc_supported_modes_text[n]);

	rv = fusb303d_set_supported_modes(ctx, n);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return result;
}

static DEVICE_ATTR(
	supported_modes,
	S_IWUSR | S_IRUGO,
	fusb303d_supported_modes_show,
	fusb303d_supported_modes_store);

static ssize_t fusb303d_host_current_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct fusb303d_context *ctx;
	ssize_t result = 0;
	int cur;
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = fusb303d_get_host_current(ctx, &cur);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	result = snprintf(
		buf,
		PAGE_SIZE,
		"%s\n",
		sony_usbc_host_current_text[cur]);

	return result;
}

static ssize_t fusb303d_host_current_store(
	struct device *dev,
	struct device_attribute *attr,
	const char *buf,
	size_t size)
{
	struct fusb303d_context *ctx;
	ssize_t result;
	int rv;
	int n;

	/* force cast */
	result = (ssize_t)size;

	ctx = dev_get_drvdata(dev);

	for (n = 0; n < ARRAY_SIZE(sony_usbc_host_current_text); n++) {
		if (comp_str(buf, sony_usbc_host_current_text[n]) == 0)
			break;
	}
	if (n == ARRAY_SIZE(sony_usbc_host_current_text)) {
		print_error(ctx, "%s is invalid parameter.", buf);
		return -EINVAL;
	}

	print_info(
		ctx,
		"host current = %s",
		sony_usbc_host_current_text[n]);

	rv = fusb303d_set_host_current(ctx, n);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return result;
}

static DEVICE_ATTR(
	host_current,
	S_IWUSR | S_IRUGO,
	fusb303d_host_current_show,
	fusb303d_host_current_store);

static ssize_t fusb303d_target_type_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct fusb303d_context *ctx;
	ssize_t result = 0;
	int type;
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = fusb303d_get_target_type(ctx, &type);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	result = snprintf(
		buf,
		PAGE_SIZE,
		"%s\n",
		sony_usbc_target_type_text[type]);

	return result;
}

static DEVICE_ATTR(
	target_type,
	S_IWUSR | S_IRUGO,
	fusb303d_target_type_show,
	NULL);


static struct attribute *fusb303d_attributes[] = {
	&dev_attr_supported_modes.attr,
	&dev_attr_host_current.attr,
	&dev_attr_target_type.attr,
	NULL,
};

static const struct attribute_group fusb303d_attr_group = {
	.name = "parameters",
	.attrs = fusb303d_attributes,
};

#ifdef CONFIG_REGMON_DEBUG

static int fusb303d_regmon_write_reg(
	void *private_data,
	unsigned int address,
	unsigned int value
)
{
	struct fusb303d_context *ctx = private_data;
	int rv;

	rv = fusb303d_write_reg(ctx, (uint8_t)address, (uint8_t)value);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return rv;
}

static int fusb303d_regmon_read_reg(
	void *private_data,
	unsigned int address,
	unsigned int *value
)
{
	struct fusb303d_context *ctx = private_data;
	uint8_t val;
	int rv;

	rv = fusb303d_read_reg(ctx, (uint8_t)address, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	*value = (uint8_t)val;

	return rv;
}

static regmon_reg_info_t fusb303d_regmon_reg_info[] = {
	{ "DEVICE_ID",   0x01 },
	{ "DEVICE_TYPE", 0x02 },
	{ "PORTROLE",    0x03 },
	{ "CONTROL",     0x04 },
	{ "CONTROL1",    0x05 },
	{ "MANUAL",      0x09 },
	{ "RESET",       0x0A },
	{ "MASK",        0x0E },
	{ "MASK1",       0x0F },
	{ "STATUS",      0x11 },
	{ "STATUS1",     0x12 },
	{ "TYPE",        0x13 },
	{ "INTERRUPT",   0x14 },
	{ "INTERRUPT1",  0x15 },
};

static regmon_customer_info_t fusb303d_customer_info = {
	.name           = "fusb303d",
	.reg_info       = fusb303d_regmon_reg_info,
	.reg_info_count =
		sizeof(fusb303d_regmon_reg_info)/sizeof(regmon_reg_info_t),
	.write_reg      = fusb303d_regmon_write_reg,
	.read_reg       = fusb303d_regmon_read_reg,
	.private_data   = NULL,
};

#endif

/*
 *******************
 * @ entry_routines
 *******************
 */

static int fusb303d_probe(
	struct i2c_client *i2c,
	const struct i2c_device_id *id)
{
	struct fusb303d_context *ctx = NULL;
	int error = 0;
	uint8_t value;
	int rv;

	ctx = devm_kzalloc(&i2c->dev, sizeof(*ctx), GFP_KERNEL);
	if (ctx == NULL) {
		error = -ENOMEM;
		goto error;
	}

	ctx->i2c = i2c;
	i2c_set_clientdata(i2c, ctx);
	ctx->pdat = dev_get_platdata(&i2c->dev);

	mutex_init(&ctx->mutex_reg);

	/* setup XUSBC_INT GPIO */
	ctx->gpio_xusbc_int
		= MT_GPIO_ENCODE(ctx->pdat->gpio_xusbc_int_port);
	mt_set_gpio_dir(
		ctx->gpio_xusbc_int,
		GPIO_DIR_IN);
	mt_set_gpio_mode(
		ctx->gpio_xusbc_int,
		GPIO_MODE_00);
	mt_set_gpio_pull_select(
		ctx->gpio_xusbc_int,
		GPIO_PULL_UP);
	mt_set_gpio_pull_enable(
		ctx->gpio_xusbc_int,
		ctx->pdat->gpio_xusbc_int_pull);

	/* setup USBC_ID GPIO */
	ctx->gpio_usbc_id
		= MT_GPIO_ENCODE(ctx->pdat->gpio_usbc_id_port);
	mt_set_gpio_dir(
		ctx->gpio_usbc_id,
		GPIO_DIR_IN);
	mt_set_gpio_mode(
		ctx->gpio_usbc_id,
		GPIO_MODE_00);
	mt_set_gpio_pull_select(
		ctx->gpio_usbc_id,
		GPIO_PULL_UP);
	mt_set_gpio_pull_enable(
		ctx->gpio_usbc_id,
		ctx->pdat->gpio_usbc_id_pull);

	/* setup XUSBC_EN GPIO */
	ctx->gpio_xusbc_en
		= MT_GPIO_ENCODE(ctx->pdat->gpio_xusbc_en_port);
	mt_set_gpio_dir(
		ctx->gpio_xusbc_en,
		GPIO_DIR_OUT);
	mt_set_gpio_mode(
		ctx->gpio_xusbc_en,
		GPIO_MODE_00);
	mt_set_gpio_pull_select(
		ctx->gpio_xusbc_en,
		GPIO_PULL_DOWN);
	mt_set_gpio_pull_enable(
		ctx->gpio_xusbc_en,
		GPIO_PULL_DISABLE);

	/* reset chip */
	rv = mt_set_gpio_out(ctx->gpio_xusbc_en, GPIO_OUT_ONE);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}
	msleep(20);
	rv = mt_set_gpio_out(ctx->gpio_xusbc_en, GPIO_OUT_ZERO);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}
	msleep(100);

	/* check chip */
	rv = fusb303d_read_reg(ctx, FUSB303D_REG_DEVICE_ID, &value);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}
	print_info(ctx, "device ID = %02X", value);

	/* initialize chip */
	rv = fusb303d_initialize_chip(ctx);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* set default supported modes */
	rv = fusb303d_set_supported_modes(ctx, ctx->pdat->supported_modes);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* set default host current */
	rv = fusb303d_set_host_current(ctx, ctx->pdat->host_current);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* create sysfs */
	rv = sysfs_create_group(&i2c->dev.kobj, &fusb303d_attr_group);
	if (rv < 0) {
		lib_failure(ctx, "sysfs_create_group():", rv);
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* create sysfs link */
	rv = sysfs_create_link(kernel_kobj, &i2c->dev.kobj, "sony_usbc");
	if (rv < 0) {
		lib_failure(ctx, "sysfs_create_link():", rv);
		back_trace(ctx);
		error = rv;
		goto error_sysfs;
	}

	/* register regmon */
	#ifdef CONFIG_REGMON_DEBUG
	fusb303d_customer_info.private_data = ctx;
	regmon_add(&fusb303d_customer_info);
	#endif

	global_ctx = ctx;
	sony_fusb303d_ok = true;

	/* setup XUSBC_INT interrupt */
	INIT_DELAYED_WORK(&ctx->work_xusbc_int, fusb303d_xusbc_int_worker);
	ctx->irq_xusbc_int = (unsigned int)ctx->pdat->irq_xusbc_int_num,
	mt_eint_registration(
		ctx->irq_xusbc_int,
		ctx->pdat->irq_xusbc_int_type,
		fusb303d_xusbc_int_handler,
		0);
	rv = fusb303d_modify_reg(
		ctx,
		FUSB303D_REG_CONTROL,
		FUSB303D_INT_MASK,
		0x00);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error_eint;
	}

	return 0;

error_eint:
	mt_eint_mask(ctx->irq_xusbc_int);
	cancel_delayed_work_sync(&ctx->work_xusbc_int);
	mt_eint_registration(
		ctx->irq_xusbc_int,
		ctx->pdat->irq_xusbc_int_type,
		NULL,
		0);
	sony_fusb303d_ok = false;
	global_ctx = NULL;
	#ifdef CONFIG_REGMON_DEBUG
	regmon_del(&fusb303d_customer_info);
	#endif
	sysfs_remove_link(kernel_kobj, "sony_usbc");

error_sysfs:
	sysfs_remove_group(&i2c->dev.kobj, &fusb303d_attr_group);

error:
	return error;
}

static int fusb303d_remove(struct i2c_client *i2c)
{
	struct fusb303d_context *ctx;

	ctx = i2c_get_clientdata(i2c);

	/* unregister XUSBC_INT interrupt */
	mt_eint_mask(ctx->irq_xusbc_int);
	cancel_delayed_work_sync(&ctx->work_xusbc_int);
	mt_eint_registration(
		ctx->irq_xusbc_int,
		ctx->pdat->irq_xusbc_int_type,
		NULL,
		0);

	sony_fusb303d_ok = false;
	global_ctx = NULL;

	/* delete regmon */
	#ifdef CONFIG_REGMON_DEBUG
	regmon_del(&fusb303d_customer_info);
	#endif

	/* remove sysfs link */
	sysfs_remove_link(kernel_kobj, "sony_usbc");

	/* remove sysfs */
	sysfs_remove_group(&i2c->dev.kobj, &fusb303d_attr_group);

	return 0;
}

static struct i2c_device_id fusb303d_i2c_id[] = {
	{"fusb303d", 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, fusb303d_i2c_id);

static struct i2c_driver fusb303d_driver = {
	.driver = {
		.name = "fusb303d",
	},
	.probe = fusb303d_probe,
	.remove = fusb303d_remove,
	.id_table = fusb303d_i2c_id,
};

module_i2c_driver(fusb303d_driver);

MODULE_DESCRIPTION("FUSB303D driver");
MODULE_AUTHOR("SONY");
MODULE_LICENSE("GPL");
