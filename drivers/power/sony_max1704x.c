/*
 * sony_max1704x.c
 *
 * Copyright 2017,2018 Sony Corporation.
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
#include <mach/battery_meter_hal.h>

#ifdef CONFIG_REGMON_DEBUG
#include <mach/regmon.h>
#endif

#include <linux/power/sony_max1704x.h>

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

#define TRY(_f) \
do { \
	rv = (_f); \
	if (rv < 0) { \
		back_trace(ctx); \
		goto fin; \
	} \
} while (0)

#define MT_GPIO_ENCODE(_pin) ((_pin) | 0x80000000)

#define MAX1704X_REG_VCELL   0x02
#define MAX1704X_REG_SOC     0x04
#define MAX1704X_REG_MODE    0x06
#define MAX1704X_REG_VERSION 0x08
#define MAX1704X_REG_HIBRT   0x0A
#define MAX1704X_REG_CONFIG  0x0C
#define MAX1704X_REG_OCV     0x0E
#define MAX1704X_REG_VALRT   0x14
#define MAX1704X_REG_CRATE   0x16
#define MAX1704X_REG_VRESET  0x18
#define MAX1704X_REG_STATUS  0x1A
#define MAX1704X_REG_LOCK    0x3E
#define MAX1704X_REG_TABLE   0x40
#define MAX1704X_REG_RCOMP   0x80
#define MAX1704X_REG_CMD     0xFE

#define MAX1704X_MODE_ENSLEEP 0x2000

#define MAX1704X_HIBRT_DISABLE 0x0000
#define MAX1704X_HIBRT_DEFAULT 0x8030
#define MAX1704X_HIBRT_ALWAYS  0xFFFF

#define MAX1704X_CONFIG_ALRT  0x0020
#define MAX1704X_CONFIG_SLEEP 0x0080
#define MAX1704X_CONFIG_RCOMP 0xFF00

#define MAX1704X_LOCK_ENABLE  0x0000
#define MAX1704X_LOCK_DISABLE 0x4A57

#define MAX1704X_LOCK_TRY_COUNT 3000
#define MAX1704X_LOAD_TRY_COUNT 10

#define MAX1704X_VCELL_RATE 78125ll /* 78125nV / 1digit */
#define MAX1704X_SOC_RATE     256   /* 1/256%  / 1digit */

#define MAX1704X_ID_MAX_NUM 3
#define MAX1704X_VOLTAGE_MAX 8200000
#define MAX1704X_CAPACITY_MAX 100

struct max1704x_context {
	struct i2c_client *i2c;

	struct sony_max1704x_platform_data *pdat;

	struct mutex mutex_reg;

	unsigned long gpio_alert;
	unsigned long gpio_ds_power;
	unsigned int irq_alert;
	struct delayed_work work_alert;

	bool state_adjust;
	struct delayed_work work_adjust;

	struct delayed_work work_keep_voltage;
	spinlock_t lock_keep_voltage;

	int keep_state_flag;
	int keep_voltage_data;
	int keep_capacity_data;

	#ifdef CONFIG_REGMON_DEBUG
	char regmon_name[32];
	regmon_customer_info_t regmon_info;
	#endif
};

static struct max1704x_context *global_ctx[3];

/*
 ********************
 * @ register_access
 ********************
 */

static uint8_t write_buf[256];

static int max1704x_read_buf_core(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint8_t size,
	void *buf)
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
	msg[1].len = size;
	msg[1].buf = buf;
	msg[1].timing = ctx->pdat->i2c_speed;
	if (size <= 8)
		msg[1].ext_flag = 0;
	else
		msg[1].ext_flag = I2C_DMA_FLAG;

	rv = i2c_transfer(ctx->i2c->adapter, msg, 2);
	if (rv < 0) {
		lib_failure(ctx, "i2c_transfer(read):", rv);
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int max1704x_write_buf_core(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint8_t size,
	const void *buf)
{
	struct i2c_msg msg;
	int rv;

	write_buf[0] = addr;
	memcpy(write_buf+1, buf, size);
	msg.addr = ctx->i2c->addr;
	msg.flags = 0;
	msg.len = size + 1;
	msg.buf = write_buf;
	msg.timing = ctx->pdat->i2c_speed;
	if (size <= 7)
		msg.ext_flag = 0;
	else
		msg.ext_flag = I2C_DMA_FLAG;

	rv = i2c_transfer(ctx->i2c->adapter, &msg, 1);
	if (rv < 0) {
		lib_failure(ctx, "i2c_transfer(write):", rv);
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static int max1704x_read_reg(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint16_t *value)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = max1704x_read_buf_core(ctx, addr, 2, value);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

	*value = ((*value << 8) & 0xFF00) | ((*value >> 8) & 0x00FF);
fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

static int max1704x_write_reg(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint16_t value)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	value = ((value << 8) & 0xFF00) | ((value >> 8) & 0x00FF);

	rv = max1704x_write_buf_core(ctx, addr, 2, &value);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

static int max1704x_modify_reg(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint16_t mask,
	uint16_t value)
{
	uint16_t tmp;
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = max1704x_read_buf_core(ctx, addr, 2, &tmp);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

	tmp = ((tmp << 8) & 0xFF00) | ((tmp >> 8) & 0x00FF);

	tmp = (tmp & ~mask) | (value & mask);

	tmp = ((tmp << 8) & 0xFF00) | ((tmp >> 8) & 0x00FF);

	rv = max1704x_write_buf_core(ctx, addr, 2, &tmp);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

#ifdef USE_MAX1704X_READ_BUF

static int max1704x_read_buf(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint8_t size,
	void *buf)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = max1704x_read_buf_core(ctx, addr, size, buf);
	if (rv < 0) {
		back_trace(ctx);
		goto fin;
	}

fin:
	mutex_unlock(&ctx->mutex_reg);
	return rv;
}

#endif

static int max1704x_write_buf(
	struct max1704x_context *ctx,
	uint8_t addr,
	uint8_t size,
	const void *buf)
{
	int rv = 0;

	mutex_lock(&ctx->mutex_reg);

	rv = max1704x_write_buf_core(ctx, addr, size, buf);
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

static int max1704x_unlock_model_access(
	struct max1704x_context *ctx,
	u_int16_t *ocv)
{
	int rv = 0;
	uint16_t val;
	int n;

	for (n = 0; n < MAX1704X_LOCK_TRY_COUNT; n++) {

		/* unlock model access */
		TRY(max1704x_write_reg(
			ctx,
			MAX1704X_REG_LOCK,
			MAX1704X_LOCK_DISABLE));

		/* verify model access unlocked */
		TRY(max1704x_read_reg(ctx, MAX1704X_REG_OCV, &val));
		if (val != 0xFFFF)
			break;
	}
	if (n == MAX1704X_LOCK_TRY_COUNT) {
		print_error(ctx, "can not unlock model access.");
		rv = -EIO;
		goto fin;
	}

	if (ocv)
		*ocv = val;

fin:
	return rv;
}

static int max1704x_lock_model_access(
	struct max1704x_context *ctx)
{
	int rv = 0;

	/* lock model access */
	TRY(max1704x_write_reg(
		ctx,
		MAX1704X_REG_LOCK,
		MAX1704X_LOCK_ENABLE));

	/* wait chip ready (150ms-600ms) */
	msleep(160);

fin:
	return rv;
}

static int max1704x_load_model_data(
	struct max1704x_context *ctx)
{
	int rv = 0;
	uint16_t val;
	uint16_t ocv;
	int n;

	if (ctx->pdat->model_data == NULL
	||  ctx->pdat->rcomp_data == NULL)
		return 0;

	for (n = 0; n < MAX1704X_LOAD_TRY_COUNT; n++) {

		/* unlock model acess */
		TRY(max1704x_unlock_model_access(ctx, &ocv));

		/* load model data */
		TRY(max1704x_write_buf(
			ctx,
			MAX1704X_REG_TABLE,
			MAX1704X_MODEL_DATA_SIZE,
			ctx->pdat->model_data));

		/* load rcomp data */
		TRY(max1704x_write_buf(
			ctx,
			MAX1704X_REG_RCOMP,
			MAX1704X_RCOMP_DATA_SIZE,
			ctx->pdat->rcomp_data));

		/* write OCV test value */
		TRY(max1704x_write_reg(
			ctx,
			MAX1704X_REG_OCV,
			ctx->pdat->ocv_test));

		/* disable hibernate */
		TRY(max1704x_write_reg(
			ctx,
			MAX1704X_REG_HIBRT,
			MAX1704X_HIBRT_DISABLE));

		/* lock model access */
		TRY(max1704x_lock_model_access(ctx));

		/* read SOC and compare to expected result */
		TRY(max1704x_read_reg(ctx, MAX1704X_REG_SOC, &val));
		val = (val >> 8) & 0xFF;

		if (val >= ctx->pdat->check_min
		&&  val <= ctx->pdat->check_max)
			break;
	}
	if (n == MAX1704X_LOAD_TRY_COUNT) {
		print_error(ctx, "can not load model data.");
		rv = -EIO;
		goto fin;
	}

	/* unlock model acess */
	TRY(max1704x_unlock_model_access(ctx, NULL));

	/* setup RCOMP */
	TRY(max1704x_modify_reg(
		ctx,
		MAX1704X_REG_CONFIG,
		MAX1704X_CONFIG_RCOMP | MAX1704X_CONFIG_ALRT,
		(ctx->pdat->rcomp_ini << 8) | MAX1704X_CONFIG_ALRT));

	/* setup OCV */
	TRY(max1704x_write_reg(
		ctx,
		MAX1704X_REG_OCV,
		ocv));

	/* restore hibernate */
	TRY(max1704x_write_reg(
		ctx,
		MAX1704X_REG_HIBRT,
		MAX1704X_HIBRT_DEFAULT));

	/* lock model access */
	TRY(max1704x_lock_model_access(ctx));

	print_info(ctx, "complete to load model data.");

fin:
	return rv;
}

static int max1704x_initialize_chip(
	struct max1704x_context *ctx)
{
	int rv = 0;

	/* load model data */
	TRY(max1704x_load_model_data(ctx));

	/* wakeup */
	TRY(max1704x_modify_reg(
		ctx,
		MAX1704X_REG_CONFIG,
		MAX1704X_CONFIG_SLEEP,
		0x0000));

	/* disable sleep mode */
	TRY(max1704x_modify_reg(
		ctx,
		MAX1704X_REG_MODE,
		MAX1704X_MODE_ENSLEEP,
		0x0000));

fin:
	return rv;
}

static int max1704x_get_battery_voltage(
	struct max1704x_context *ctx,
	int *microvolts)
{
	uint16_t vcell;
	uint64_t tmp;
	int rv;
	int keep_state_flag;
	unsigned long flags;

	spin_lock_irqsave(&(ctx->lock_keep_voltage), flags);
	keep_state_flag = ctx->keep_state_flag;
	spin_unlock_irqrestore(&(ctx->lock_keep_voltage), flags);

	if (keep_state_flag == 0) {
		rv = max1704x_read_reg(ctx, MAX1704X_REG_VCELL, &vcell);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}

		tmp = MAX1704X_VCELL_RATE * vcell;
		do_div(tmp , 1000);
		*microvolts = (int)tmp;
		*microvolts = *microvolts * ctx->pdat->vcell_rate;

		ctx->keep_voltage_data = *microvolts;
	} else {
		*microvolts = ctx->keep_voltage_data;
	}

	return 0;
}

static int max1704x_get_battery_capacity_core(
	struct max1704x_context *ctx,
	int *percent)
{
	uint16_t soc;
	int rv;
	int keep_state_flag;
	unsigned long flags;

	spin_lock_irqsave(&(ctx->lock_keep_voltage), flags);
	keep_state_flag = ctx->keep_state_flag;
	spin_unlock_irqrestore(&(ctx->lock_keep_voltage), flags);

	if (keep_state_flag == 0) {
		rv = max1704x_read_reg(ctx, MAX1704X_REG_SOC, &soc);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}

		*percent = (int)(soc / MAX1704X_SOC_RATE);
		ctx->keep_capacity_data = *percent;
	} else {
		*percent = ctx->keep_capacity_data;
	}

	return 0;
}

static int max1704x_calc_battery_capcity(
	struct max1704x_context *ctx,
	int microvolts,
	int *percent)
{
	struct sony_max1704x_capacity_info *table;
	int count;
	int tmp;
	int n;

	table = ctx->pdat->capacity_table;
	count = ctx->pdat->capacity_table_count;

	if (table == NULL) {
		print_error(ctx, "no battery table.");
		return -ENOENT;
	}

	if (microvolts >= table[count - 1].voltage) {
		*percent = table[count - 1].capacity;
		return 0;
	}

	for (n = count - 2; n >= 0; n--) {
		if (microvolts >= table[n].voltage) {
			tmp = table[n + 1].voltage - microvolts;
			tmp = tmp * (table[n + 1].capacity - table[n].capacity);
			do_div(tmp, (table[n + 1].voltage - table[n].voltage));
			*percent = table[n + 1].capacity - tmp;
			return 0;
		}
	}

	*percent = table[0].capacity;

	return 0;
}

static int max1704x_get_battery_capacity(
	struct max1704x_context *ctx,
	int *percent)
{
	int uv;
	int rv;

	if (ctx->pdat->capacity_table == NULL) {
		rv = max1704x_get_battery_capacity_core(ctx, percent);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}
	} else {
		rv = max1704x_get_battery_voltage(ctx, &uv);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}
		rv = max1704x_calc_battery_capcity(ctx, uv, percent);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}
	}

	return 0;
}

static void max1704x_get_keep_data(struct max1704x_context *ctx)
{
	int rv;

	rv = max1704x_get_battery_voltage(ctx, &ctx->keep_voltage_data);
	if (rv < 0)
		back_trace(ctx);

	rv = max1704x_get_battery_capacity(ctx, &ctx->keep_capacity_data);
	if (rv < 0)
		back_trace(ctx);
	return;
}

static int max1704x_vcell_check_low_limit(
	struct max1704x_context *ctx)
{
	int uv;
	int rv;

	rv = max1704x_get_battery_voltage(ctx, &uv);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	if (uv <= ctx->pdat->vcell_low_limit) {
		pr_debug("%s: vcell value is low\n", __func__);
		return 1;
	}

	return 0;
}

/*
 ***********************
 * @ interrupt_routines
 ***********************
 */

static void max1704x_alert_handler_core(int id)
{
	schedule_delayed_work(
		&global_ctx[id]->work_alert,
		msecs_to_jiffies(50));
	return;
}

static void max1704x_alert_handler_0(void)
{
	max1704x_alert_handler_core(0);
}

static void max1704x_alert_handler_1(void)
{
	max1704x_alert_handler_core(1);
}

static void max1704x_alert_handler_2(void)
{
	max1704x_alert_handler_core(2);
}

void (*max1704x_alert_handler[3])(void) = {
	&max1704x_alert_handler_0,
	&max1704x_alert_handler_1,
	&max1704x_alert_handler_2,
};

static void max1704x_alert_worker(struct work_struct *work)
{
	struct max1704x_context *ctx = container_of(
		work,
		struct max1704x_context,
		work_alert.work);
	uint16_t config;
	uint16_t status;
	int rv;

	rv = max1704x_read_reg(ctx, MAX1704X_REG_CONFIG, &config);
	if (rv < 0) {
		back_trace(ctx);
		return;
	}

	rv = max1704x_read_reg(ctx, MAX1704X_REG_STATUS, &status);
	if (rv < 0) {
		back_trace(ctx);
		return;
	}

	print_debug(
		ctx,
		"alert: config=%04X, status=%04X",
		config,
		status);

	/* clear alert */
	rv = max1704x_write_reg(
		ctx,
		MAX1704X_REG_CONFIG,
		config & ~MAX1704X_CONFIG_ALRT);

	mt_eint_unmask(ctx->irq_alert);

	return;
}

static void max1704x_keep_voltage_worker(struct work_struct *work)
{
	struct max1704x_context *ctx = container_of(
		work,
		struct max1704x_context,
		work_keep_voltage.work);
	unsigned long flags;

	spin_lock_irqsave(&(ctx->lock_keep_voltage), flags);
	ctx->keep_state_flag = 0;
	spin_unlock_irqrestore(&(ctx->lock_keep_voltage), flags);
	return;
}

void sony_max1704x_change_dc_state(void)
{
	unsigned long flags;
	int id;

	for (id = 0; id < MAX1704X_ID_MAX_NUM; id++) {
		if (global_ctx[id]->pdat->keep_voltage_en == 1) {
			cancel_delayed_work(&global_ctx[id]->work_keep_voltage);
			spin_lock_irqsave(
				&(global_ctx[id]->lock_keep_voltage),
				flags);
			global_ctx[id]->keep_state_flag = 1;
			spin_unlock_irqrestore(
				&(global_ctx[id]->lock_keep_voltage),
				flags);
			schedule_delayed_work(
				&global_ctx[id]->work_keep_voltage,
				msecs_to_jiffies(10000));
		}
	}

	return;
}

/*
 *************************
 * @ temp_adjust_routines
 *************************
 */

static int max1704x_get_temperature(
	struct max1704x_context *ctx,
	int *mv,
	float *degc)
{
	int n;

	if (ctx->pdat->thermal_channel == 0
	||  ctx->pdat->thermal_samples == 0) {
		print_error(ctx, "no thermal channel or samples\n");
		return -ENODEV;
	}

	*mv = PMIC_IMM_GetOneChannelValue_wo_wake_lock(
		ctx->pdat->thermal_channel,
		ctx->pdat->thermal_samples,
		1,
		NULL);
	if (*mv < 0) {
		lib_failure(ctx, "PMIC_IMM_GetOneChannelValue...():", *mv);
		back_trace(ctx);
		return *mv;
	}

	if (ctx->pdat->thermal_table == NULL) {
		print_error(ctx, "no thermal table.");
		return -ENOENT;
	}

	for (n = 0; n < ctx->pdat->thermal_table_count - 1; n++) {
		if (*mv > ctx->pdat->thermal_table[n].voltage)
			break;
	}

	*degc = ctx->pdat->thermal_table[n].temperature;

	return 0;
}

static uint16_t max1704x_calc_rcomp(
	struct max1704x_context *ctx,
	float temp)
{
	float coef;
	float diff;
	int rcomp;

	if (temp > 20.0)
		coef = ctx->pdat->temp_co_up;
	else
		coef = ctx->pdat->temp_co_down;

	diff = coef * (temp - 20.0);

	rcomp = (int)ctx->pdat->rcomp_ini + (int)diff;

	print_debug(
		ctx,
		"coef(x100)=%d, diff(x100)=%d, rcomp_ini=%u, rcomp=%d",
		(int)(coef * 100),
		(int)(diff * 100),
		ctx->pdat->rcomp_ini,
		rcomp);

	if (rcomp < 0)
		rcomp = 0;

	if (rcomp > 255)
		rcomp = 255;

	return (uint16_t)rcomp;
}

static void max1704x_adjust_worker(struct work_struct *work)
{
	struct max1704x_context *ctx = container_of(
		work,
		struct max1704x_context,
		work_adjust.work);
	int mv;
	float temp;
	uint16_t rcomp;
	int rv;

	rv = max1704x_get_temperature(ctx, &mv, &temp);
	if (rv < 0) {
		back_trace(ctx);
	} else {
		print_debug(
			ctx,
			"thermal: %d [mV], %d[degCx100]",
			mv,
			(int)(temp * 100));
		rcomp = max1704x_calc_rcomp(ctx, temp);
		rv = max1704x_modify_reg(
			ctx,
			MAX1704X_REG_CONFIG,
			MAX1704X_CONFIG_RCOMP | MAX1704X_CONFIG_ALRT,
			(rcomp << 8) | MAX1704X_CONFIG_ALRT);
		if (rv < 0)
			back_trace(ctx);
	}

	if (ctx->state_adjust) {
		schedule_delayed_work(
			&ctx->work_adjust,
			msecs_to_jiffies(ctx->pdat->adjust_interval * 1000));
	}
}

/*
 ***************************
 * @ driver_access_routines
 ***************************
 */

int sony_max1704x_get_battery_voltage(int id, int *microvolts)
{
	int rv;

	if (global_ctx[id] == NULL) {
		pr_err("%s(): the driver is not initialized.\n", __func__);
		return -ENXIO;
	}

	rv = max1704x_get_battery_voltage(global_ctx[id], microvolts);
	if (rv < 0) {
		back_trace(global_ctx[id]);
		return rv;
	}

	return 0;
}
EXPORT_SYMBOL(sony_max1704x_get_battery_voltage);

int sony_max1704x_get_battery_capacity(int id, int *percent)
{
	int rv;

	if (global_ctx[id] == NULL) {
		pr_err("%s(): the driver is not initialized.\n", __func__);
		return -ENXIO;
	}

	rv = max1704x_vcell_check_low_limit(global_ctx[id]);
	if (rv < 0) {
		return rv;
	} else if (rv > 0) {
		*percent = 0;
		return 0;
	}

	rv = max1704x_get_battery_capacity(global_ctx[id], percent);
	if (rv < 0) {
		back_trace(global_ctx[id]);
		return rv;
	}

	return 0;
}
EXPORT_SYMBOL(sony_max1704x_get_battery_capacity);

/*
 *************************
 * @ user_access_routines
 *************************
 */

static ssize_t max1704x_status_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct max1704x_context *ctx;
	ssize_t result = 0;
	int voltage;
	int capacity;
	uint16_t config;
	uint16_t crate;
	uint16_t status;
	int mv;
	float temp;
	char tmp[64] = "";
	int rv;

	ctx = dev_get_drvdata(dev);

	rv = max1704x_get_battery_voltage(ctx, &voltage);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = max1704x_get_battery_capacity(ctx, &capacity);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = max1704x_read_reg(ctx, MAX1704X_REG_CONFIG, &config);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = max1704x_read_reg(ctx, MAX1704X_REG_CRATE, &crate);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	rv = max1704x_read_reg(ctx, MAX1704X_REG_STATUS, &status);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	if (ctx->pdat->thermal_channel != 0
	&&  ctx->pdat->thermal_samples != 0
	&&  ctx->pdat->thermal_table != NULL) {
		rv = max1704x_get_temperature(ctx, &mv, &temp);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}

		snprintf(
			tmp,
			64,
			"thermistor  = %d [mV]\n"
			"temperature = %d [degCx100]\n",
			mv,
			(int)(temp * 100));
	}

	result = snprintf(
		buf,
		PAGE_SIZE,
		"voltage     = %d [uV]\n"
		"capacity    = %d [%%]\n"
		"CONFIG      = %04X\n"
		"CRATE       = %04X\n"
		"STATUS      = %04X\n"
		"%s",
		voltage,
		capacity,
		config,
		crate,
		status,
		tmp);

	return result;
}

static DEVICE_ATTR(
	status,
	S_IRUGO,
	max1704x_status_show,
	NULL);

static struct attribute *max1704x_attributes[] = {
	&dev_attr_status.attr,
	NULL,
};

static const struct attribute_group max1704x_attr_group = {
	.name = "max1704x",
	.attrs = max1704x_attributes,
};

#ifdef CONFIG_REGMON_DEBUG

static int max1704x_regmon_write_reg(
	void *private_data,
	unsigned int address,
	unsigned int value
)
{
	struct max1704x_context *ctx = private_data;
	int rv;

	rv = max1704x_write_reg(ctx, (uint8_t)address, (uint16_t)value);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	return rv;
}

static int max1704x_regmon_read_reg(
	void *private_data,
	unsigned int address,
	unsigned int *value
)
{
	struct max1704x_context *ctx = private_data;
	uint16_t val;
	int rv;

	rv = max1704x_read_reg(ctx, (uint8_t)address, &val);
	if (rv < 0) {
		back_trace(ctx);
		return rv;
	}

	*value = (unsigned int)val;

	return rv;
}

static regmon_reg_info_t max1704x_regmon_reg_info[] = {
	{ "VCELL",   0x02 },
	{ "SOC",     0x04 },
	{ "MODE",    0x06 },
	{ "VERSION", 0x08 },
	{ "HIBRT",   0x0A },
	{ "CONFIG",  0x0C },
	{ "VALRT",   0x14 },
	{ "CRATE",   0x16 },
	{ "VRESET",  0x18 },
	{ "STATUS",  0x1A },
	{ "TABLE",   0x40 },
	{ "CMD",     0xFE },
};

#endif

/*
 ******************************
 * @ power_management_routines
 ******************************
 */

static void max1704x_ds_xstat_pw_on_off(
	struct max1704x_context *ctx,
	int power_state)
{
	int rv;

	if (power_state == GPIO_OUT_ZERO) {
		rv = mt_set_gpio_out(ctx->gpio_ds_power, GPIO_OUT_ZERO);
		if (rv < 0)
			back_trace(ctx);
	} else if (power_state == GPIO_OUT_ONE) {
		rv = mt_set_gpio_out(ctx->gpio_ds_power, GPIO_OUT_ONE);
		if (rv < 0)
			back_trace(ctx);
	}

	return;
}

static int max1704x_pm_suspend(struct device *dev)
{
	struct max1704x_context *ctx;
	unsigned long flags;

	ctx = dev_get_drvdata(dev);

	print_debug(ctx, "suspend");

	if (ctx->pdat->keep_voltage_en == 1) {
		cancel_delayed_work(&ctx->work_keep_voltage);
		spin_lock_irqsave(&(ctx->lock_keep_voltage), flags);
		ctx->keep_state_flag = 1;
		spin_unlock_irqrestore(&(ctx->lock_keep_voltage), flags);
	}

	if (ctx->gpio_ds_power != GPIO_UNSUPPORTED)
		max1704x_ds_xstat_pw_on_off(ctx, GPIO_OUT_ZERO);

	if (ctx->pdat->adjust_interval > 0) {
		ctx->state_adjust = false;
		cancel_delayed_work_sync(&ctx->work_adjust);
	}

	return 0;
}

static int max1704x_pm_resume(struct device *dev)
{
	struct max1704x_context *ctx;

	ctx = dev_get_drvdata(dev);

	print_debug(ctx, "resume");

	if (ctx->gpio_ds_power != GPIO_UNSUPPORTED)
		max1704x_ds_xstat_pw_on_off(ctx, GPIO_OUT_ONE);

	if (ctx->pdat->keep_voltage_en == 1)
		schedule_delayed_work(
			&ctx->work_keep_voltage,
			msecs_to_jiffies(10000));

	if (ctx->pdat->adjust_interval > 0) {
		ctx->state_adjust = true;
		schedule_delayed_work(
			&ctx->work_adjust,
			msecs_to_jiffies(ctx->pdat->adjust_interval * 1000));
	}

	return 0;
}

static int max1704x_pm_poweroff(struct device *dev)
{
	struct max1704x_context *ctx;
	ctx = dev_get_drvdata(dev);

	print_info(ctx, "poweroff");

	if (ctx->pdat->adjust_interval > 0) {
		ctx->state_adjust = false;
		cancel_delayed_work_sync(&ctx->work_adjust);
	}

	if (ctx->pdat->keep_voltage_en == 1)
		cancel_delayed_work(&ctx->work_keep_voltage);

	return 0;
}

static const struct dev_pm_ops max1704x_pm_ops = {
	.suspend  = max1704x_pm_suspend,
	.resume   = max1704x_pm_resume,
	.poweroff = max1704x_pm_poweroff,
};

/*
 *******************
 * @ entry_routines
 *******************
 */

static int max1704x_probe(
	struct i2c_client *i2c,
	const struct i2c_device_id *id)
{
	struct max1704x_context *ctx = NULL;
	int error = 0;
	uint16_t value;
	int rv;
	unsigned long flags;

	ctx = devm_kzalloc(&i2c->dev, sizeof(*ctx), GFP_KERNEL);
	if (ctx == NULL) {
		error = -ENOMEM;
		goto error;
	}

	ctx->i2c = i2c;
	i2c_set_clientdata(i2c, ctx);
	ctx->pdat = dev_get_platdata(&i2c->dev);

	if (ctx->pdat->id < 0 || ctx->pdat->id > 2) {
		pr_err("%s(): %d is invalid ID,\n", __func__, ctx->pdat->id);
		return -ENODEV;
	}

	mutex_init(&ctx->mutex_reg);
	spin_lock_init(&ctx->lock_keep_voltage);

	/* setup GPIO ALERT */
	ctx->gpio_alert = MT_GPIO_ENCODE(ctx->pdat->gpio_alert_port);
	mt_set_gpio_dir(ctx->gpio_alert, GPIO_DIR_IN);
	mt_set_gpio_mode(ctx->gpio_alert, GPIO_MODE_00);
	mt_set_gpio_pull_select(ctx->gpio_alert, GPIO_PULL_UP);
	mt_set_gpio_pull_enable(ctx->gpio_alert, ctx->pdat->gpio_alert_pull);

	/* setup DS_POWER */
	if (ctx->pdat->gpio_ds_power_en != GPIO_UNSUPPORTED) {
		ctx->gpio_ds_power = MT_GPIO_ENCODE(ctx->pdat->gpio_ds_power_en);
		mt_set_gpio_dir(ctx->gpio_ds_power, GPIO_DIR_OUT);
		mt_set_gpio_mode(ctx->gpio_ds_power, GPIO_MODE_00);
		mt_set_gpio_pull_select(ctx->gpio_ds_power, GPIO_PULL_DOWN);
		mt_set_gpio_pull_enable(ctx->gpio_ds_power, GPIO_PULL_DISABLE);

		rv = mt_set_gpio_out(ctx->gpio_ds_power, GPIO_OUT_ONE);
		if (rv < 0) {
			back_trace(ctx);
			error = rv;
			goto error;
		}
	} else {
		ctx->gpio_ds_power = GPIO_UNSUPPORTED;
	}
	ctx->keep_state_flag = 0;

	/* check chip */
	rv = max1704x_read_reg(ctx, MAX1704X_REG_VERSION, &value);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}
	print_info(ctx, "version = %04X", value);

	/* initialize chip */
	rv = max1704x_initialize_chip(ctx);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* init adjust work */
	if (ctx->pdat->adjust_interval > 0) {
		INIT_DELAYED_WORK(&ctx->work_adjust, max1704x_adjust_worker);
		ctx->state_adjust = true;
		schedule_delayed_work(
			&ctx->work_adjust,
			msecs_to_jiffies(ctx->pdat->adjust_interval * 1000));
	}

	/* create sysfs */
	rv = sysfs_create_group(&i2c->dev.kobj, &max1704x_attr_group);
	if (rv < 0) {
		lib_failure(ctx, "sysfs_create_group():", rv);
		back_trace(ctx);
		error = rv;
		goto error_adj;
	}

	/* register regmon */
	#ifdef CONFIG_REGMON_DEBUG
	snprintf(ctx->regmon_name, 32, "max1704x_%d", ctx->pdat->id);
	ctx->regmon_info.name = ctx->regmon_name;
	ctx->regmon_info.reg_info = max1704x_regmon_reg_info;
	ctx->regmon_info.reg_info_count =
		sizeof(max1704x_regmon_reg_info)/sizeof(regmon_reg_info_t);
	ctx->regmon_info.write_reg = max1704x_regmon_write_reg;
	ctx->regmon_info.read_reg = max1704x_regmon_read_reg;
	ctx->regmon_info.private_data = ctx;
	regmon_add(&ctx->regmon_info);
	#endif

	global_ctx[ctx->pdat->id] = ctx;

	/* setup alert interrupt */
	INIT_DELAYED_WORK(&ctx->work_alert, max1704x_alert_worker);
	ctx->irq_alert = (unsigned int)ctx->pdat->irq_alert_num,
	mt_eint_registration(
		ctx->irq_alert,
		EINTF_TRIGGER_FALLING,
		max1704x_alert_handler[ctx->pdat->id],
		0);

	if (ctx->pdat->keep_voltage_en == 1) {
		INIT_DELAYED_WORK(&ctx->work_keep_voltage,
				max1704x_keep_voltage_worker);
		ctx->keep_voltage_data = MAX1704X_VOLTAGE_MAX;
		ctx->keep_capacity_data = MAX1704X_CAPACITY_MAX;
		ctx->keep_state_flag = 1;
		schedule_delayed_work(
			&ctx->work_keep_voltage,
			msecs_to_jiffies(10000));
	}

	return 0;

error_adj:
	if (ctx->pdat->adjust_interval > 0) {
		ctx->state_adjust = false;
		cancel_delayed_work_sync(&ctx->work_adjust);
	}

error:
	return error;
}

static int max1704x_remove(struct i2c_client *i2c)
{
	struct max1704x_context *ctx;

	ctx = i2c_get_clientdata(i2c);

	/* unregister IRQ XUSBC_INT */
	mt_eint_mask(ctx->irq_alert);
	cancel_delayed_work_sync(&ctx->work_alert);
	mt_eint_registration(
		ctx->irq_alert,
		EINTF_TRIGGER_FALLING,
		NULL,
		0);
	if (ctx->pdat->keep_voltage_en == 1)
		cancel_delayed_work(&ctx->work_keep_voltage);

	global_ctx[ctx->pdat->id] = NULL;

	/* delete regmon */
	#ifdef CONFIG_REGMON_DEBUG
	regmon_del(&ctx->regmon_info);
	#endif

	/* remove sysfs */
	sysfs_remove_group(&i2c->dev.kobj, &max1704x_attr_group);

	/* cancel temp adjust */
	if (ctx->pdat->adjust_interval > 0) {
		ctx->state_adjust = false;
		cancel_delayed_work_sync(&ctx->work_adjust);
	}

	return 0;
}

static struct i2c_device_id max1704x_i2c_id[] = {
	{"max1704x", 0},
	{}
};

MODULE_DEVICE_TABLE(i2c, max1704x_i2c_id);

static struct i2c_driver max1704x_driver = {
	.driver = {
		.name = "max1704x",
		.pm   = &max1704x_pm_ops,
	},
	.probe = max1704x_probe,
	.remove = max1704x_remove,
	.id_table = max1704x_i2c_id,
};

module_i2c_driver(max1704x_driver);

MODULE_DESCRIPTION("MAX1704X driver");
MODULE_AUTHOR("SONY");
MODULE_LICENSE("GPL");
