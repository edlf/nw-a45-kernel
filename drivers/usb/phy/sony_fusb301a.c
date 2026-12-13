/*
 * sony_fusb301a.c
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

#include <linux/usb/sony_fusb301a.h>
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

#define FUSB301A_REG_DEVICE_ID 0x01
#define FUSB301A_REG_MODES     0x02
#define FUSB301A_REG_CONTROL   0x03
#define FUSB301A_REG_MANUAL    0x04
#define FUSB301A_REG_RESET     0x05
#define FUSB301A_REG_MASK      0x10
#define FUSB301A_REG_STATUS    0x11
#define FUSB301A_REG_TYPE      0x12
#define FUSB301A_REG_INTERRUPT 0x13

#define FUSB301A_MODE_MASK   0x3F
#define FUSB301A_MODE_DRP    0x10
#define FUSB301A_MODE_SINK   0x04
#define FUSB301A_MODE_SOURCE 0x01

#define FUSB301A_HOST_CUR_MASK   0x06
#define FUSB301A_HOST_CUR_LEGACY 0x02
#define FUSB301A_HOST_CUR_1500MA 0x04
#define FUSB301A_HOST_CUR_3000MA 0x06
#define FUSB301A_INT_MASK        0x01

#define FUSB301A_ORIENT_MASK      0x30
#define FUSB301A_ORIENT_FAULT     0x30
#define FUSB301A_ORIENT_CC2       0x20
#define FUSB301A_ORIENT_CC1       0x10
#define FUSB301A_ORIENT_NONE      0x00
#define FUSB301A_VBUS_OK          0x08
#define FUSB301A_BC_LVL_MASK      0x06
#define FUSB301A_BC_LVL_RA_NONE   0x00
#define FUSB301A_BC_LVL_RD_LEGACY 0x02
#define FUSB301A_BC_LVL_RD_1500MA 0x04
#define FUSB301A_BC_LVL_RD_3000MA 0x06
#define FUSB301A_ATTACH           0x01

#define FUSB301A_TYPE_MASK 0x1B
#define FUSB301A_SINK      0x10
#define FUSB301A_SOURCE    0x08
#define FUSB301A_DEBUGACC  0x02
#define FUSB301A_AUDIOACC  0x01

struct fusb301a_context {
	struct i2c_client *i2c;

	struct sony_fusb301a_platform_data *pdat;

	struct mutex mutex_reg;

	unsigned long gpio_xusbc_int;
	unsigned long gpio_usbc_id;

	unsigned int irq_xusbc_int;
	struct delayed_work work_xusbc_int;
};

static struct fusb301a_context *global_ctx;

bool sony_fusb301a_ok;
EXPORT_SYMBOL(sony_fusb301a_ok);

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

static int fusb301a_read_reg_core(
	struct fusb301a_context *ctx,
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

static int fusb301a_write_reg_core(
	struct fusb301a_context *ctx,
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

static int fusb301a_read_reg(
	struct fusb301a_context *ctx,
	uint8_t addr,
	uint8_t *value)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = fusb301a_read_reg_core(ctx, addr, value);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

static int fusb301a_write_reg(
	struct fusb301a_context *ctx,
	uint8_t addr,
	uint8_t value)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = fusb301a_write_reg_core(ctx, addr, value);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

static int fusb301a_modify_reg(
	struct fusb301a_context *ctx,
	uint8_t addr,
	uint8_t mask,
	uint8_t value)
{
	uint8_t tmp;
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = fusb301a_read_reg_core(ctx, addr, &tmp);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

	tmp = (tmp & ~mask) | (value & mask);

	rv = fusb301a_write_reg_core(ctx, addr, tmp);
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

static int fusb301a_issue_event(struct fusb301a_context *ctx, char *event)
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

static void fusb301a_show_interrupt(
	struct fusb301a_context *ctx,
	uint8_t interrupt)
{
	print_info(ctx, "interrupt(0x13) = %02X", interrupt);
	if (interrupt & 0x08)
		print_debug(ctx, "  I_ACC_CH");
	if (interrupt & 0x04)
		print_debug(ctx, "  I_BC_LVL");
	if (interrupt & 0x02)
		print_debug(ctx, "  I_DETACH");
	if (interrupt & 0x01)
		print_debug(ctx, "  I_ATTACH");
}

static void fusb301a_show_stat(
	struct fusb301a_context *ctx,
	uint8_t status,
	uint8_t type)
{
	print_debug(ctx, "status(0x11) = %02X", status);
	if ((status & 0x30) == 0x30)
		print_debug(ctx, "  ORIENT : falut");
	if ((status & 0x30) == 0x20)
		print_debug(ctx, "  ORIENT : CC = CC2");
	if ((status & 0x30) == 0x10)
		print_debug(ctx, "  ORIENT : CC = CC1");
	if ((status & 0x30) == 0x00)
		print_debug(ctx, "  ORIENT : none");
	if ((status & 0x08) == 0x08)
		print_debug(ctx, "  VBUS   : valid");
	if ((status & 0x08) == 0x00)
		print_debug(ctx, "  VBUS   : invalid");
	if ((status & 0x06) == 0x00)
		print_debug(ctx, "  CC     : Ra or unattached");
	if ((status & 0x06) == 0x02)
		print_debug(ctx, "  CC     : Rd normal current");
	if ((status & 0x06) == 0x04)
		print_debug(ctx, "  CC     : Rd 1.5A");
	if ((status & 0x06) == 0x06)
		print_debug(ctx, "  CC     : Rd 3A");
	if ((status & 0x01) == 0x01)
		print_debug(ctx, "  conn   : attached");
	if ((status & 0x01) == 0x00)
		print_debug(ctx, "  conn   : detached");

	print_debug(ctx, "type(0x12) = %02X", type);
	if (type & 0x10)
		print_debug(ctx, "  sink");
	if (type & 0x08)
		print_debug(ctx, "  source");
	if (type & 0x02)
		print_debug(ctx, "  debug");
	if (type & 0x01)
		print_debug(ctx, "  audio");
}

static int fusb301a_get_supported_modes(
	struct fusb301a_context *ctx,
	int *modes)
{
	uint8_t val;
	int rv;

	rv = fusb301a_read_reg(ctx, FUSB301A_REG_MODES, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	switch (val & FUSB301A_MODE_MASK) {

	case FUSB301A_MODE_DRP:
		*modes = SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP;
		break;

	case FUSB301A_MODE_SOURCE:
		*modes = SONY_USBC_SUPPORTED_MODES_DFP;
		break;

	case FUSB301A_MODE_SINK:
		*modes = SONY_USBC_SUPPORTED_MODES_UFP;
		break;

	default:
		print_error(ctx, "%02X are unknown modes.", val);
		return -ENXIO;
	}

	return 0;
}

static int fusb301a_set_supported_modes(
	struct fusb301a_context *ctx,
	int modes)
{
	uint8_t val;
	int rv;

	switch (modes) {

	case SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP:
		val = FUSB301A_MODE_DRP;
		break;

	case SONY_USBC_SUPPORTED_MODES_DFP:
		val = FUSB301A_MODE_SOURCE;
		break;

	case SONY_USBC_SUPPORTED_MODES_UFP:
		val = FUSB301A_MODE_SINK;
		break;

	default:
		print_error(ctx, "%d are invalid modes.", modes);
		return -EINVAL;
	}

	rv = fusb301a_write_reg(ctx, FUSB301A_REG_MODES, val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb301a_get_host_current(
	struct fusb301a_context *ctx,
	int *cur)
{
	uint8_t val;
	int rv;

	rv = fusb301a_read_reg(ctx, FUSB301A_REG_CONTROL, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	switch (val & FUSB301A_HOST_CUR_MASK) {

	case FUSB301A_HOST_CUR_LEGACY:
		*cur = SONY_USBC_HOST_CURRENT_LEGACY;
		break;

	case FUSB301A_HOST_CUR_1500MA:
		*cur = SONY_USBC_HOST_CURRENT_1500MA;
		break;

	case FUSB301A_HOST_CUR_3000MA:
		*cur = SONY_USBC_HOST_CURRENT_3000MA;
		break;

	default:
		print_error(ctx, "%02X is unknown current.", val);
		return -ENXIO;
	}

	return 0;
}

static int fusb301a_set_host_current(
	struct fusb301a_context *ctx,
	int cur)
{
	uint8_t val;
	int rv;

	switch (cur) {

	case SONY_USBC_HOST_CURRENT_LEGACY:
		val = FUSB301A_HOST_CUR_LEGACY;
		break;

	case SONY_USBC_HOST_CURRENT_1500MA:
		val = FUSB301A_HOST_CUR_1500MA;
		break;

	case SONY_USBC_HOST_CURRENT_3000MA:
		val = FUSB301A_HOST_CUR_3000MA;
		break;

	default:
		print_error(ctx, "%d is invalid current.", cur);
		return -EINVAL;
	}

	rv = fusb301a_modify_reg(
		ctx,
		FUSB301A_REG_CONTROL,
		FUSB301A_HOST_CUR_MASK,
		val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int fusb301a_get_target_type(
	struct fusb301a_context *ctx,
	int *type)
{
	uint8_t status0;
	uint8_t type0;
	int rv;

	rv = fusb301a_read_reg(ctx, FUSB301A_REG_STATUS, &status0);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = fusb301a_read_reg(ctx, FUSB301A_REG_TYPE, &type0);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	if (((status0 & FUSB301A_ORIENT_MASK) == FUSB301A_ORIENT_NONE)
	&&  ((status0 & FUSB301A_BC_LVL_MASK) == FUSB301A_BC_LVL_RA_NONE)
	&&  ((status0 & FUSB301A_ATTACH) == 0)
	&&  ((type0 & FUSB301A_TYPE_MASK) == 0)) {
		*type = SONY_USBC_TARGET_TYPE_NONE;
		print_info(ctx, "target = none");
		return 0;
	}

	if ((((status0 & FUSB301A_ORIENT_MASK) == FUSB301A_ORIENT_CC1)
	||   ((status0 & FUSB301A_ORIENT_MASK) == FUSB301A_ORIENT_CC2))
	&&  ((status0 & FUSB301A_BC_LVL_MASK) == FUSB301A_BC_LVL_RA_NONE)
	&&  ((status0 & FUSB301A_ATTACH) == FUSB301A_ATTACH)
	&&  ((type0   & FUSB301A_TYPE_MASK) == FUSB301A_SINK)) {
		*type = SONY_USBC_TARGET_TYPE_DEVICE;
		print_info(ctx, "target = device");
		return 0;
	}

	if ((((status0 & FUSB301A_ORIENT_MASK) == FUSB301A_ORIENT_CC1)
	||   ((status0 & FUSB301A_ORIENT_MASK) == FUSB301A_ORIENT_CC2))
	&&  ((status0 & FUSB301A_BC_LVL_MASK) != FUSB301A_BC_LVL_RA_NONE)
	&&  ((status0 & FUSB301A_ATTACH) == FUSB301A_ATTACH)
	&&  ((type0   & FUSB301A_TYPE_MASK) == FUSB301A_SOURCE)) {
		switch (status0 & FUSB301A_BC_LVL_MASK) {
		case FUSB301A_BC_LVL_RD_LEGACY:
			*type = SONY_USBC_TARGET_TYPE_HOST_LEGACY;
			print_info(ctx, "target = host (legacy)");
			break;
		case FUSB301A_BC_LVL_RD_1500MA:
			*type = SONY_USBC_TARGET_TYPE_HOST_1500MA;
			print_info(ctx, "target = host (1.5A)");
			break;
		case FUSB301A_BC_LVL_RD_3000MA:
			*type = SONY_USBC_TARGET_TYPE_HOST_3000MA;
			print_info(ctx, "target = host (3A)");
			break;
		}
		return 0;
	}

	*type = SONY_USBC_TARGET_TYPE_UNKNOWN;
	print_info(ctx, "target = unknown");
	fusb301a_show_stat(ctx, status0, type0);

	return 0;
}

/*
 ***********************
 * @ interrupt_routines
 ***********************
 */

static void fusb301a_xusbc_int_handler(void)
{
	schedule_delayed_work(
		&global_ctx->work_xusbc_int,
		msecs_to_jiffies(global_ctx->pdat->debounce_delay));
	return;
}

static void fusb301a_xusbc_int_worker(struct work_struct *work)
{
	struct fusb301a_context *ctx = container_of(
		work,
		struct fusb301a_context,
		work_xusbc_int.work);
	uint8_t interrupt;
	int rv;

	rv = fusb301a_read_reg(ctx, FUSB301A_REG_INTERRUPT, &interrupt);
	if (rv < 0) {
		back_trace(ctx);
		interrupt = 0xFF;
	}

	fusb301a_show_interrupt(ctx, interrupt);
	fusb301a_issue_event(ctx, "EVENT=USBC CHANGE");
	mt_eint_unmask(ctx->irq_xusbc_int);

	return;
}

/*
 ***************************
 * @ driver_access_routines
 ***************************
 */

int sony_fusb301a_get_target_type(int *type)
{
	int rv;

	if (global_ctx == NULL) {
		pr_err("%s(): the driver is not initialized.\n", __func__);
		return -ENXIO;
	}

	rv = fusb301a_get_target_type(global_ctx, type);
	if (rv < 0) {
		back_trace(global_ctx);
		return rv;
	}

	return 0;
}
EXPORT_SYMBOL(sony_fusb301a_get_target_type);

/*
 *************************
 * @ user_access_routines
 *************************
 */

static ssize_t fusb301a_supported_modes_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct fusb301a_context *ctx;
	ssize_t result = 0;
	int mode;
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = fusb301a_get_supported_modes(ctx, &mode);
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

static ssize_t fusb301a_supported_modes_store(
	struct device *dev,
	struct device_attribute *attr,
	const char *buf,
	size_t size)
{
	struct fusb301a_context *ctx;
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

	rv = fusb301a_set_supported_modes(ctx, n);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return result;
}

static DEVICE_ATTR(
	supported_modes,
	S_IWUSR | S_IRUGO,
	fusb301a_supported_modes_show,
	fusb301a_supported_modes_store);

static ssize_t fusb301a_host_current_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct fusb301a_context *ctx;
	ssize_t result = 0;
	int cur;
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = fusb301a_get_host_current(ctx, &cur);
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

static ssize_t fusb301a_host_current_store(
	struct device *dev,
	struct device_attribute *attr,
	const char *buf,
	size_t size)
{
	struct fusb301a_context *ctx;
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

	rv = fusb301a_set_host_current(ctx, n);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return result;
}

static DEVICE_ATTR(
	host_current,
	S_IWUSR | S_IRUGO,
	fusb301a_host_current_show,
	fusb301a_host_current_store);

static ssize_t fusb301a_target_type_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct fusb301a_context *ctx;
	ssize_t result = 0;
	int type;
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = fusb301a_get_target_type(ctx, &type);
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
	fusb301a_target_type_show,
	NULL);


static struct attribute *fusb301a_attributes[] = {
	&dev_attr_supported_modes.attr,
	&dev_attr_host_current.attr,
	&dev_attr_target_type.attr,
	NULL,
};

static const struct attribute_group fusb301a_attr_group = {
	.name = "parameters",
	.attrs = fusb301a_attributes,
};

#ifdef CONFIG_REGMON_DEBUG

static int fusb301a_regmon_write_reg(
	void *private_data,
	unsigned int address,
	unsigned int value
)
{
	struct fusb301a_context *ctx = private_data;
	int rv;

	rv = fusb301a_write_reg(ctx, (uint8_t)address, (uint8_t)value);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return rv;
}

static int fusb301a_regmon_read_reg(
	void *private_data,
	unsigned int address,
	unsigned int *value
)
{
	struct fusb301a_context *ctx = private_data;
	uint8_t val;
	int rv;

	rv = fusb301a_read_reg(ctx, (uint8_t)address, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	*value = (uint8_t)val;

	return rv;
}

static regmon_reg_info_t fusb301a_regmon_reg_info[] = {
	{ "DEVICE_ID", 0x01 },
	{ "MODES",     0x02 },
	{ "CONTROL",   0x03 },
	{ "MANUAL",    0x04 },
	{ "RESET",     0x05 },
	{ "MASK",      0x10 },
	{ "STATUS",    0x11 },
	{ "TYPE",      0x12 },
	{ "INTERRUPT", 0x13 },
};

static regmon_customer_info_t fusb301a_customer_info = {
	.name           = "fusb301a",
	.reg_info       = fusb301a_regmon_reg_info,
	.reg_info_count =
		sizeof(fusb301a_regmon_reg_info)/sizeof(regmon_reg_info_t),
	.write_reg      = fusb301a_regmon_write_reg,
	.read_reg       = fusb301a_regmon_read_reg,
	.private_data   = NULL,
};

#endif

/*
 *******************
 * @ entry_routines
 *******************
 */

static int fusb301a_probe(
	struct i2c_client *i2c,
	const struct i2c_device_id *id)
{
	struct fusb301a_context *ctx = NULL;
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

	/* check chip */
	rv = fusb301a_read_reg(ctx, FUSB301A_REG_DEVICE_ID, &value);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}
	print_info(ctx, "device ID = %02X", value);

	/* reset chip */
	rv = fusb301a_write_reg(ctx, FUSB301A_REG_RESET, 0x01);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* set default supported modes */
	rv = fusb301a_set_supported_modes(ctx, ctx->pdat->supported_modes);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* set default host current */
	rv = fusb301a_set_host_current(ctx, ctx->pdat->host_current);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* create sysfs */
	rv = sysfs_create_group(&i2c->dev.kobj, &fusb301a_attr_group);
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
	fusb301a_customer_info.private_data = ctx;
	regmon_add(&fusb301a_customer_info);
	#endif

	global_ctx = ctx;
	sony_fusb301a_ok = true;

	/* setup XUSBC_INT interrupt */
	INIT_DELAYED_WORK(&ctx->work_xusbc_int, fusb301a_xusbc_int_worker);
	ctx->irq_xusbc_int = (unsigned int)ctx->pdat->irq_xusbc_int_num,
	mt_eint_registration(
		ctx->irq_xusbc_int,
		ctx->pdat->irq_xusbc_int_type,
		fusb301a_xusbc_int_handler,
		0);
	rv = fusb301a_modify_reg(
		ctx,
		FUSB301A_REG_CONTROL,
		FUSB301A_INT_MASK,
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
	sony_fusb301a_ok = false;
	global_ctx = NULL;
	#ifdef CONFIG_REGMON_DEBUG
	regmon_del(&fusb301a_customer_info);
	#endif
	sysfs_remove_link(kernel_kobj, "sony_usbc");

error_sysfs:
	sysfs_remove_group(&i2c->dev.kobj, &fusb301a_attr_group);

error:
	return error;
}

static int fusb301a_remove(struct i2c_client *i2c)
{
	struct fusb301a_context *ctx;

	ctx = i2c_get_clientdata(i2c);

	/* unregister XUSBC_INT interrupt */
	mt_eint_mask(ctx->irq_xusbc_int);
	cancel_delayed_work_sync(&ctx->work_xusbc_int);
	mt_eint_registration(
		ctx->irq_xusbc_int,
		ctx->pdat->irq_xusbc_int_type,
		NULL,
		0);

	sony_fusb301a_ok = false;
	global_ctx = NULL;

	/* delete regmon */
	#ifdef CONFIG_REGMON_DEBUG
	regmon_del(&fusb301a_customer_info);
	#endif

	/* remove sysfs link */
	sysfs_remove_link(kernel_kobj, "sony_usbc");

	/* remove sysfs */
	sysfs_remove_group(&i2c->dev.kobj, &fusb301a_attr_group);

	return 0;
}

static struct i2c_device_id fusb301a_i2c_id[] = {
	{"fusb301a", 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, fusb301a_i2c_id);

static struct i2c_driver fusb301a_driver = {
	.driver = {
		.name = "fusb301a",
	},
	.probe = fusb301a_probe,
	.remove = fusb301a_remove,
	.id_table = fusb301a_i2c_id,
};

module_i2c_driver(fusb301a_driver);

MODULE_DESCRIPTION("FUSB301A driver");
MODULE_AUTHOR("SONY");
MODULE_LICENSE("GPL");
