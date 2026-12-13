/*
 * sony_lt3650.c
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
#include <mach/mt_gpio.h>
#include <mach/eint.h>
#include <linux/power_supply.h>

#ifdef CONFIG_ICX_USE_BID
#include <mach/icx_pm_helper.h>
#endif

#include <linux/power/sony_lt3650.h>

/*
 ***********************
 * @ global_definitions
 ***********************
 */

#define print_debug(ctx, fmt, args ...) \
	dev_dbg(&ctx->pdev->dev, fmt "\n", ##args)

#define print_info(ctx, fmt, args ...) \
	dev_info(&ctx->pdev->dev, fmt "\n", ##args)

#define print_warning(ctx, fmt, args ...) \
	dev_warn(&ctx->pdev->dev, fmt "\n", ##args)

#define print_error(ctx, fmt, args ...) \
	dev_err(&ctx->pdev->dev, "%s(): " fmt "\n", __func__, ##args)

#define lib_failure(ctx, name, err) \
	dev_err(&ctx->pdev->dev, "%s error %d occurred.\n", name, err)

#define back_trace(ctx) \
	dev_err(&ctx->pdev->dev, "%s(): %s[%d]\n", __func__, __FILE__, __LINE__)

#define MT_GPIO_ENCODE(_pin) ((_pin) | 0x80000000)

#define LT3650_STATUS_DISCHARGE 0
#define LT3650_STATUS_CHARGING  1
#define LT3650_STATUS_TIMEOUT   2
#define LT3650_STATUS_TEMP_ERR  3

#define LT3650_CAPACITY_FULL 100
#define LT3650_CAPACITY_UNDER_FULL 99

#define LT3650_CAPACITY_MONITORING_PERIOD (30 * 1000) /* 30s */

static const char * const lt3650_status_text[] = {
	"discharging",
	"charging",
	"timeout",
	"temp error",
};

struct lt3650_context {

	struct platform_device *pdev;
	struct sony_lt3650_platform_data *pdat;

	spinlock_t spin_lock;
	struct mutex mutex_lock;

	unsigned long gpio_charge;
	unsigned long gpio_fault;

	unsigned int irq_charge;
	unsigned int irq_fault;

	int temp_error_count;
	int capacity_by_work;

	bool full_charged;

	struct delayed_work work_state_change;
	struct delayed_work work_capacity_check;

	char ps_name[32];
	struct power_supply psinfo;
};

static struct lt3650_context *global_ctx[2];

/*
 ***********************
 * @ monotonic_routines
 ***********************
 */

static int lt3650_get_status(struct lt3650_context *ctx)
{
	int status = 0;
	int xchg;
	int xflt;

	xflt = mt_get_gpio_in(ctx->gpio_fault);
	xchg = mt_get_gpio_in(ctx->gpio_charge);

	if (!xflt && !xchg) {
		status = LT3650_STATUS_TEMP_ERR;
		if (ctx->pdat->get_dc_connected) {
			if (ctx->pdat->get_dc_connected() == 0) {
				print_info(
					ctx,
					"CHARGER(%d) temp error(DCin isn't plugged)",
					ctx->pdev->id);
				status = LT3650_STATUS_DISCHARGE;
			}
		}
	}
	if (!xflt && xchg)
		status = LT3650_STATUS_TIMEOUT;
	if (xflt && !xchg)
		status = LT3650_STATUS_CHARGING;
	if (xflt && xchg)
		status = LT3650_STATUS_DISCHARGE;

	return status;
}

static void lt3650_revise_full_charge(
	struct lt3650_context *ctx,
	int *tmp)
{
	int rv;

	rv = lt3650_get_status(ctx);
	if (rv == LT3650_STATUS_DISCHARGE) {
		if (ctx->pdat->get_dc_connected) {
			if (ctx->pdat->get_dc_connected() == 0) {
				if (ctx->full_charged)
					*tmp = LT3650_CAPACITY_FULL;
				else
					*tmp = LT3650_CAPACITY_UNDER_FULL;
			} else {
				*tmp = LT3650_CAPACITY_FULL;
				ctx->full_charged = true;
			}
		} else {
			*tmp = LT3650_CAPACITY_FULL;
			ctx->full_charged = true;
		}
	} else if (rv == LT3650_STATUS_CHARGING) {
		*tmp = LT3650_CAPACITY_UNDER_FULL;
		ctx->full_charged = false;
	}

	return;
}

static int lt3650_get_capacity(
	struct lt3650_context *ctx,
	int *capacity)
{
	int tmp = -1;
	int rv = 0;

	if (ctx->pdat->get_battery_capacity != NULL) {
		rv = ctx->pdat->get_battery_capacity(
			ctx->pdat->gauge_id,
			&tmp);
		if (rv < 0) {
			back_trace(ctx);
			tmp = 0;
		} else {
			if (tmp >= LT3650_CAPACITY_FULL)
				lt3650_revise_full_charge(ctx, &tmp);
		}
	}

	*capacity = tmp;

	return rv;
}

/*
 ***********************
 * @ interrupt_routines
 ***********************
 */

static void lt3650_charge_handler_core(int id)
{
	unsigned int pol;
	unsigned long flags;

	cancel_delayed_work(&global_ctx[id]->work_state_change);

	spin_lock_irqsave(&global_ctx[id]->spin_lock, flags);
	global_ctx[id]->temp_error_count = 0;
	spin_unlock_irqrestore(&global_ctx[id]->spin_lock, flags);

	schedule_delayed_work(
		&global_ctx[id]->work_state_change,
		msecs_to_jiffies(50));

	/* set polarity */
	if (mt_get_gpio_in(global_ctx[id]->gpio_charge))
		pol = MT_EINT_POL_NEG;
	else
		pol = MT_EINT_POL_POS;
	mt_eint_set_sens(global_ctx[id]->irq_charge, MT_LEVEL_SENSITIVE);
	mt_eint_set_polarity(global_ctx[id]->irq_charge, pol);
	/* mt_eint_unmask(global_ctx[id]->irq_charge); */

	return;
}

static void lt3650_charge_handler_0(void)
{
	lt3650_charge_handler_core(0);
}

static void lt3650_charge_handler_1(void)
{
	lt3650_charge_handler_core(1);
}

void (*lt3650_charge_handler[2])(void) = {
	&lt3650_charge_handler_0,
	&lt3650_charge_handler_1,
};

static void lt3650_fault_handler_core(int id)
{
	unsigned int pol;
	unsigned long flags;

	cancel_delayed_work(&global_ctx[id]->work_state_change);

	spin_lock_irqsave(&global_ctx[id]->spin_lock, flags);
	global_ctx[id]->temp_error_count = 0;
	spin_unlock_irqrestore(&global_ctx[id]->spin_lock, flags);

	schedule_delayed_work(
		&global_ctx[id]->work_state_change,
		msecs_to_jiffies(50));

	/* set polarity */
	if (mt_get_gpio_in(global_ctx[id]->gpio_fault))
		pol = MT_EINT_POL_NEG;
	else
		pol = MT_EINT_POL_POS;
	mt_eint_set_sens(global_ctx[id]->irq_fault, MT_LEVEL_SENSITIVE);
	mt_eint_set_polarity(global_ctx[id]->irq_fault, pol);
	/* mt_eint_unmask(global_ctx[id]->irq_fault); */

	return;
}

static void lt3650_fault_handler_0(void)
{
	lt3650_fault_handler_core(0);
}

static void lt3650_fault_handler_1(void)
{
	lt3650_fault_handler_core(1);
}

void (*lt3650_fault_handler[2])(void) = {
	&lt3650_fault_handler_0,
	&lt3650_fault_handler_1,
};

static void lt3650_state_change_worker(struct work_struct *work)
{
	struct lt3650_context *ctx = container_of(
		work,
		struct lt3650_context,
		work_state_change.work);
	int stat;
	unsigned long flags;

	stat = lt3650_get_status(ctx);

	#ifdef CONFIG_ICX_USE_BID
	if (icx_pm_helper_bid3 == ICX_BID3_BB) {
		print_debug(
			ctx,
			"CHARGER(%d) %s",
			ctx->pdev->id,
			lt3650_status_text[stat]);
	} else {
		print_info(
			ctx,
			"CHARGER(%d) %s",
			ctx->pdev->id,
			lt3650_status_text[stat]);
	}
	#else
		print_info(
			ctx,
			"CHARGER(%d) %s",
			ctx->pdev->id,
			lt3650_status_text[stat]);
	#endif

	if (stat == LT3650_STATUS_TEMP_ERR) {
		spin_lock_irqsave(&ctx->spin_lock, flags);

		if (ctx->temp_error_count < 2) {
			ctx->temp_error_count++;

			schedule_delayed_work(
				&ctx->work_state_change,
				msecs_to_jiffies(5000));
		} else {
			ctx->capacity_by_work = -1;
			power_supply_changed(&ctx->psinfo);
		}

		spin_unlock_irqrestore(&ctx->spin_lock, flags);
	} else {
		ctx->capacity_by_work = -1;
		power_supply_changed(&ctx->psinfo);
	}

	return;
}

static void lt3650_capacity_check_worker(struct work_struct *work)
{
	struct lt3650_context *ctx = container_of(
		work,
		struct lt3650_context,
		work_capacity_check.work);
	int capacity;
	int rv;

	mutex_lock(&ctx->mutex_lock);

	rv = lt3650_get_capacity(ctx, &capacity);

	if (capacity >= 0) {
		if (rv == 0) {
			if ((ctx->capacity_by_work < 0) ||
			    (ctx->capacity_by_work != capacity)) {
				ctx->capacity_by_work = capacity;
				power_supply_changed(&ctx->psinfo);
			}
		} else {
			ctx->capacity_by_work = -1;
			power_supply_changed(&ctx->psinfo);
		}

		schedule_delayed_work(
			&ctx->work_capacity_check,
			msecs_to_jiffies(LT3650_CAPACITY_MONITORING_PERIOD));
	}

	mutex_unlock(&ctx->mutex_lock);

	return;
}

/*
 *************************
 * @ user_access_routines
 *************************
 */

static ssize_t lt3650_status_show(
	struct device *dev,
	struct device_attribute *attr,
	char *buf)
{
	struct lt3650_context *ctx;
	ssize_t result = 0;
	int stat;
	int voltage = -1;
	int capacity = -1;
	int rv;

	ctx = dev_get_drvdata(dev);

	stat = lt3650_get_status(ctx);

	if (ctx->pdat->get_battery_voltage != NULL) {
		rv = ctx->pdat->get_battery_voltage(
			ctx->pdat->gauge_id,
			&voltage);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}
	}

	if (ctx->pdat->get_battery_capacity != NULL) {
		rv = ctx->pdat->get_battery_capacity(
			ctx->pdat->gauge_id,
			&capacity);
		if (rv < 0) {
			back_trace(ctx);
			return rv;
		}
	}

	result = snprintf(
		buf,
		PAGE_SIZE,
		"status   = %s\n"
		"voltage  = %d [uV]\n"
		"capacity = %d [%%]\n",
		lt3650_status_text[stat],
		voltage,
		capacity);

	return result;
}

static DEVICE_ATTR(
	status,
	S_IRUGO,
	lt3650_status_show,
	NULL);

static struct attribute *lt3650_attributes[] = {
	&dev_attr_status.attr,
	NULL,
};

static const struct attribute_group lt3650_attr_group = {
	.attrs = lt3650_attributes,
};

/*
 **************************
 * @ power_supply_routines
 **************************
 */

static enum power_supply_property lt3650_battery_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CAPACITY,
};

static int lt3650_battery_get_property(
	struct power_supply *ps,
	enum power_supply_property prop,
	union power_supply_propval *val)
{
	struct lt3650_context *ctx;
	int tmp;
	int rv;

	ctx = container_of(ps, struct lt3650_context, psinfo);

	switch (prop) {

	case POWER_SUPPLY_PROP_STATUS:
		rv = lt3650_get_status(ctx);
		switch (rv) {
		case LT3650_STATUS_TEMP_ERR:
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
			break;
		case LT3650_STATUS_TIMEOUT:
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
			break;
		case LT3650_STATUS_CHARGING:
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
			break;
		case LT3650_STATUS_DISCHARGE:
			/* use NOT_CHARGING instead of DISCHARGING
			   to fit BQ24262 driver */
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
			break;
		default:
			val->intval = POWER_SUPPLY_STATUS_UNKNOWN;
			break;
		}
		break;

	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		if (ctx->pdat->get_battery_voltage != NULL) {
			rv = ctx->pdat->get_battery_voltage(
				ctx->pdat->gauge_id,
				&tmp);
			if (rv < 0) {
				back_trace(ctx);
				return rv;
			}
			val->intval = tmp;
		} else {
			val->intval = -1;
		}
		break;

	case POWER_SUPPLY_PROP_CAPACITY:
		mutex_lock(&ctx->mutex_lock);

		if (ctx->capacity_by_work >= 0) {
			val->intval = ctx->capacity_by_work;
		} else { 
			rv = lt3650_get_capacity(ctx, &tmp);
			if (rv < 0) {
				mutex_unlock(&ctx->mutex_lock);
				return rv;
			} else if (tmp >= 0) {
				val->intval = tmp;
			} else {
				val->intval = -1;
			}
		}

		mutex_unlock(&ctx->mutex_lock);
		break;

	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = 1;
		break;

	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = 1;
		break;

	case POWER_SUPPLY_PROP_HEALTH:
		rv = lt3650_get_status(ctx);
		switch (rv) {
		case LT3650_STATUS_TEMP_ERR:
			val->intval = POWER_SUPPLY_HEALTH_OVERHEAT;
			break;
		case LT3650_STATUS_TIMEOUT:
			val->intval
				= POWER_SUPPLY_HEALTH_SAFETY_TIMER_EXPIRE;
			break;
		case LT3650_STATUS_CHARGING:
			val->intval = POWER_SUPPLY_HEALTH_GOOD;
			break;
		case LT3650_STATUS_DISCHARGE:
			val->intval = POWER_SUPPLY_HEALTH_GOOD;
			break;
		default:
			val->intval = POWER_SUPPLY_HEALTH_UNKNOWN;
			break;
		}
		break;

	default:
		print_error(
			ctx,
			"%d is unsupported property",
			prop);
		return -EINVAL;
	}

	return 0;
}

static int lt3650_register_power_supply(
	struct lt3650_context *ctx)
{
	int rv;

	snprintf(ctx->ps_name, 32, "battery-a%d", ctx->pdev->id);

	ctx->psinfo.name                   = ctx->ps_name;
	ctx->psinfo.supplied_to            = NULL;
	ctx->psinfo.num_supplicants        = 0;
	ctx->psinfo.type                   = POWER_SUPPLY_TYPE_BATTERY;
	ctx->psinfo.properties             = lt3650_battery_props;
	ctx->psinfo.num_properties         = ARRAY_SIZE(lt3650_battery_props);
	ctx->psinfo.get_property           = lt3650_battery_get_property;
	ctx->psinfo.external_power_changed = NULL;

	rv = power_supply_register(&ctx->pdev->dev, &ctx->psinfo);
	if (rv < 0) {
		lib_failure(ctx, "power_supply_register():", rv);
		back_trace(ctx);
		return rv;
	}

	return 0;
}

static void lt3650_unregister_power_supply(
	struct lt3650_context *ctx)
{
	power_supply_unregister(&ctx->psinfo);

	return;
}

static int lt3650_pm_suspend(struct device *dev)
{
	struct lt3650_context *ctx = dev_get_drvdata(dev);
	unsigned long flags;

	print_debug(ctx, "suspend");

	cancel_delayed_work(&ctx->work_capacity_check);
	cancel_delayed_work(&ctx->work_state_change);

	spin_lock_irqsave(&ctx->spin_lock, flags);
	ctx->temp_error_count = 0;
	spin_unlock_irqrestore(&ctx->spin_lock, flags);

	return 0;
}

static int lt3650_pm_resume(struct device *dev)
{
	struct lt3650_context *ctx = dev_get_drvdata(dev);

	print_debug(ctx, "resume");

	ctx->capacity_by_work = -1;
	schedule_delayed_work(
		&ctx->work_capacity_check,
		msecs_to_jiffies(50));

	return 0;
}

static int lt3650_pm_poweroff(struct device *dev)
{
	struct lt3650_context *ctx = dev_get_drvdata(dev);

	print_debug(ctx, "poweroff");

	cancel_delayed_work(&ctx->work_capacity_check);

	return 0;
}

static const struct dev_pm_ops lt3650_pm_ops = {
	.suspend  = lt3650_pm_suspend,
	.resume   = lt3650_pm_resume,
	.poweroff = lt3650_pm_poweroff,
};

/*
 *******************
 * @ entry_routines
 *******************
 */

static int lt3650_probe(struct platform_device *pdev)
{
	struct lt3650_context *ctx = NULL;
	int error = 0;
	unsigned int trig;
	int rv;

	if (pdev->id < 0 || pdev->id > 1) {
		pr_err("%s(): %d is invalid ID,\n", __func__, pdev->id);
		return -ENODEV;
	}

	ctx = devm_kzalloc(&pdev->dev, sizeof(*ctx), GFP_KERNEL);
	if (ctx == NULL) {
		error = -ENOMEM;
		goto error;
	}

	dev_set_drvdata(&pdev->dev, ctx);
	ctx->pdev = pdev;
	ctx->pdat = dev_get_platdata(&pdev->dev);

	print_info(ctx, "ID = %d", ctx->pdev->id);

	spin_lock_init(&ctx->spin_lock);
	mutex_init(&ctx->mutex_lock);

	/* setup GPIO CHARGE */
	ctx->gpio_charge = MT_GPIO_ENCODE(ctx->pdat->gpio_charge_port);
	mt_set_gpio_dir(ctx->gpio_charge, GPIO_DIR_IN);
	mt_set_gpio_mode(ctx->gpio_charge, GPIO_MODE_00);
	mt_set_gpio_pull_select(ctx->gpio_charge, GPIO_PULL_UP);
	mt_set_gpio_pull_enable(ctx->gpio_charge, ctx->pdat->gpio_charge_pull);

	/* setup GPIO FALUT */
	ctx->gpio_fault = MT_GPIO_ENCODE(ctx->pdat->gpio_fault_port);
	mt_set_gpio_dir(ctx->gpio_fault, GPIO_DIR_IN);
	mt_set_gpio_mode(ctx->gpio_fault, GPIO_MODE_00);
	mt_set_gpio_pull_select(ctx->gpio_fault, GPIO_PULL_UP);
	mt_set_gpio_pull_enable(ctx->gpio_fault, ctx->pdat->gpio_fault_pull);

	/* initialize context data */
	ctx->capacity_by_work = -1;

	/* register power supply */
	rv = lt3650_register_power_supply(ctx);
	if (rv < 0) {
		back_trace(ctx);
		error = rv;
		goto error;
	}

	/* create sysfs */
	rv = sysfs_create_group(&ctx->pdev->dev.kobj, &lt3650_attr_group);
	if (rv < 0) {
		lib_failure(ctx, "sysfs_create_group():", rv);
		back_trace(ctx);
		error = rv;
		goto error_ps;
	}

	/* init work */
	INIT_DELAYED_WORK(
		&ctx->work_state_change,
		lt3650_state_change_worker);

	INIT_DELAYED_WORK(
		&ctx->work_capacity_check,
		lt3650_capacity_check_worker);

	global_ctx[pdev->id] = ctx;

	/* setup charge interrupt */
	ctx->irq_charge = (unsigned int)ctx->pdat->irq_charge_num;
	if (mt_get_gpio_in(ctx->gpio_charge))
		trig = EINTF_TRIGGER_LOW;
	else
		trig = EINTF_TRIGGER_HIGH;
	mt_eint_registration(
		ctx->irq_charge,
		trig,
		lt3650_charge_handler[pdev->id],
		1);

	/* setup fault interrupt */
	ctx->irq_fault = (unsigned int)ctx->pdat->irq_fault_num;
	if (mt_get_gpio_in(ctx->gpio_fault))
		trig = EINTF_TRIGGER_LOW;
	else
		trig = EINTF_TRIGGER_HIGH;
	mt_eint_registration(
		ctx->irq_fault,
		trig,
		lt3650_fault_handler[pdev->id],
		1);

	/* start monitoring battery status */
	schedule_delayed_work(
		&ctx->work_capacity_check,
		msecs_to_jiffies(50));

	return 0;

error_ps:
	/* unregister power supply */
	lt3650_unregister_power_supply(ctx);

error:

	return error;
}

static int lt3650_remove(struct platform_device *pdev)
{
	struct lt3650_context *ctx = NULL;

	ctx = dev_get_drvdata(&pdev->dev);
	if (ctx == NULL)
		return 0;

	mt_eint_mask(ctx->irq_fault);
	mt_eint_mask(ctx->irq_charge);
	cancel_delayed_work_sync(&ctx->work_state_change);
	cancel_delayed_work_sync(&ctx->work_capacity_check);

	/* unregister fault interrupt */
	mt_eint_registration(
		ctx->irq_fault,
		EINTF_TRIGGER_FALLING,
		NULL,
		0);

	/* unregister charge interrupt */
	mt_eint_registration(
		ctx->irq_charge,
		EINTF_TRIGGER_FALLING,
		NULL,
		0);

	global_ctx[pdev->id] = NULL;

	/* remove sysfs */
	sysfs_remove_group(&ctx->pdev->dev.kobj, &lt3650_attr_group);

	/* unregister power supply */
	lt3650_unregister_power_supply(ctx);

	dev_set_drvdata(&pdev->dev, NULL);

	return 0;
}

static struct platform_driver lt3650_driver = {
	.probe    = lt3650_probe,
	.remove   = lt3650_remove,
	.driver   = {
		.name = "sony_lt3650",
		.pm   = &lt3650_pm_ops,
	},
};

static int __init lt3650_init(void)
{
	int rv;

	rv = platform_driver_register(&lt3650_driver);
	if (rv < 0) {
		pr_err("platform_driver_register(): error %d occurred.\n", rv);
		pr_err("%s(): %s[%d]\n", __func__, __FILE__, __LINE__);
		return rv;
	}

	return 0;
}

static void __exit lt3650_exit(void)
{
	platform_driver_unregister(&lt3650_driver);

	return;
}

late_initcall(lt3650_init);
module_exit(lt3650_exit);

MODULE_DESCRIPTION("LT3650 driver");
MODULE_AUTHOR("SONY");
MODULE_LICENSE("GPL");
