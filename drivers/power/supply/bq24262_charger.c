// SPDX-License-Identifier: GPL-2.0-only
/*
 * TI BQ24262 single-cell Li-ion charger, as used in the Sony NW-A45
 *
 * The chip charges on its own; the host sets the limits and must apply
 * them again whenever the chip has reset itself (it does when it loses
 * input power). This driver does that, stops charging when the battery is
 * too hot or cold (NTC read through an ADC) or has charged for too long,
 * and reports the charger and the battery. Battery voltage comes from an
 * ADC, the charge limits and the capacity table from monitored-battery.
 *
 * A charge limit (charge_control_end_threshold, 50-100 %) lowers the charge
 * voltage to the battery's resting voltage at that capacity: the chip then
 * charges up to it, terminates and recharges on its own, with no cycling.
 *
 * There is no gauge or current sense: capacity comes from the voltage alone,
 * which sags under load (some 40 mV with both cores busy, which the flat
 * middle of the table reads as 15 % or more). So capacity is worked out at
 * each poll from the highest voltage of the last minute (the least loaded),
 * and on battery it only goes down; on the charger it only goes up, at most
 * 1 % a minute, as the charge current lifts the voltage too.
 */

#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/iio/consumer.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>

#define BQ24262_STATUS			0x00
#define  BQ24262_STAT			GENMASK(5, 4)
#define  BQ24262_STAT_READY		0
#define  BQ24262_STAT_CHARGING		1
#define  BQ24262_STAT_DONE		2
#define  BQ24262_STAT_FAULT		3
#define  BQ24262_FAULT			GENMASK(2, 0)
#define BQ24262_CONTROL			0x01
#define  BQ24262_RESET			BIT(7)	/* reads back as 1 */
#define  BQ24262_IN_LIMIT		GENMASK(6, 4)
#define  BQ24262_IN_LIMIT_500MA		2
#define  BQ24262_EN_STAT		BIT(3)
#define  BQ24262_TE			BIT(2)
#define  BQ24262_CE_N			BIT(1)
#define BQ24262_VBAT			0x02
#define  BQ24262_VBREG			GENMASK(7, 2)
#define BQ24262_VENDOR			0x03
#define BQ24262_CURRENT			0x04
#define  BQ24262_ICHRG			GENMASK(7, 3)
#define  BQ24262_ITERM			GENMASK(2, 0)
#define BQ24262_VINDPM			0x05
#define  BQ24262_VINDPM_PCT		GENMASK(2, 0)	/* 2 % steps over 4.2 V */
#define BQ24262_SAFETY			0x06
#define  BQ24262_TMR			GENMASK(6, 5)	/* fast charge safety timer */
#define  BQ24262_TMR_9H			2
#define  BQ24262_TMR_OFF		3
#define  BQ24262_TS_EN			BIT(3)
#define  BQ24262_TS_FAULT		GENMASK(2, 1)
#define  BQ24262_TS_FAULT_HOT_COLD	1

#define BQ24262_POLL			(10 * HZ)
#define BQ24262_VBAT_SAMPLES		4
#define BQ24262_VBAT_WINDOW		6	/* polls: one minute */
/* the voltage a light load takes off the battery, as Sony's driver allowed */
#define BQ24262_LOAD_DROP_UV		20000
#define BQ24262_CAP_RISE_TIME		(60 * HZ)
#define BQ24262_CHARGE_TIME_MAX		(9 * 3600 * HZ)

/*
 * Input DPM: 4.2 V at a low battery, 4.536 V from 3.9 V up, with hysteresis
 * (Sony's values)
 */
#define BQ24262_VINDPM_LO_UV		3750000
#define BQ24262_VINDPM_HI_UV		3900000
#define BQ24262_VINDPM_HI		4	/* +8 % */

/*
 * The NTC divider on the NW-A45, in mV at the ADC: lower is hotter. Stop
 * charging above 45 °C or below -5 °C, resume below 42 °C or above -2 °C.
 */
#define BQ24262_NTC_HOT_MV		311
#define BQ24262_NTC_WARM_MV		342
#define BQ24262_NTC_COOL_MV		981
#define BQ24262_NTC_COLD_MV		1020

enum bq24262_temp { BQ24262_TEMP_OK, BQ24262_TEMP_HOT, BQ24262_TEMP_COLD };

struct bq24262 {
	struct device *dev;
	struct regmap *regmap;
	struct power_supply *charger;
	struct power_supply *battery;
	struct power_supply_battery_info *info;
	struct iio_channel *vbat_chan;
	struct iio_channel *ntc_chan;
	struct gpio_desc *vbus_gpio;
	struct gpio_desc *dc_gpio;
	struct delayed_work work;
	struct mutex lock;

	/* register values this driver programs */
	u8 current_reg;
	u8 vbat_reg;
	u8 vindpm;
	int end_threshold;	/* %, 100 = no limit */

	/* state, under lock */
	bool online;
	int stat;
	int fault;
	int vbat_uv;
	enum bq24262_temp temp;
	bool timed_out;
	unsigned long charge_start;	/* jiffies, 0 when not charging */
	bool inhibit;
	bool user_inhibit;	/* charge_behaviour = inhibit-charge */
	int capacity;		/* %, -1 before the first reading */
	unsigned long cap_rise;	/* jiffies of the last rise */
	int vwin[BQ24262_VBAT_WINDOW];
	unsigned int vwin_len, vwin_pos;
};

static bool bq24262_input_present(struct bq24262 *bq)
{
	bool present = false;

	if (bq->vbus_gpio)
		present |= gpiod_get_value_cansleep(bq->vbus_gpio) > 0;
	if (bq->dc_gpio)
		present |= gpiod_get_value_cansleep(bq->dc_gpio) > 0;
	if (!bq->vbus_gpio && !bq->dc_gpio)
		present = bq->stat != BQ24262_STAT_READY;

	return present;
}

static int bq24262_read_vbat(struct bq24262 *bq)
{
	int i, mv, ret, sum = 0;

	for (i = 0; i < BQ24262_VBAT_SAMPLES; i++) {
		ret = iio_read_channel_processed(bq->vbat_chan, &mv);
		if (ret < 0)
			return ret;
		sum += mv;
	}
	bq->vbat_uv = sum * 1000 / BQ24262_VBAT_SAMPLES;

	return 0;
}

static void bq24262_update_temp(struct bq24262 *bq)
{
	int mv;

	if (!bq->ntc_chan || iio_read_channel_processed(bq->ntc_chan, &mv) < 0)
		return;

	switch (bq->temp) {
	case BQ24262_TEMP_OK:
		if (mv <= BQ24262_NTC_HOT_MV)
			bq->temp = BQ24262_TEMP_HOT;
		else if (mv >= BQ24262_NTC_COLD_MV)
			bq->temp = BQ24262_TEMP_COLD;
		break;
	case BQ24262_TEMP_HOT:
		if (mv > BQ24262_NTC_WARM_MV)
			bq->temp = BQ24262_TEMP_OK;
		break;
	case BQ24262_TEMP_COLD:
		if (mv < BQ24262_NTC_COOL_MV)
			bq->temp = BQ24262_TEMP_OK;
		break;
	}
}

static u8 bq24262_control(struct bq24262 *bq)
{
	/* never set RESET, which reads back as 1 */
	return FIELD_PREP(BQ24262_IN_LIMIT, BQ24262_IN_LIMIT_500MA) |
	       BQ24262_EN_STAT | BQ24262_TE |
	       (bq->inhibit ? BQ24262_CE_N : 0);
}

static int bq24262_configure(struct bq24262 *bq)
{
	int ret;

	ret = regmap_write(bq->regmap, BQ24262_CURRENT, bq->current_reg);
	if (!ret)
		ret = regmap_write(bq->regmap, BQ24262_VBAT, bq->vbat_reg);
	if (!ret)
		ret = regmap_update_bits(bq->regmap, BQ24262_VINDPM,
					 BQ24262_VINDPM_PCT, bq->vindpm);
	if (!ret)
		ret = regmap_update_bits(bq->regmap, BQ24262_SAFETY,
					 BQ24262_TMR | BQ24262_TS_EN,
					 FIELD_PREP(BQ24262_TMR, BQ24262_TMR_9H) |
					 BQ24262_TS_EN);
	if (!ret)
		ret = regmap_write(bq->regmap, BQ24262_CONTROL,
				   bq24262_control(bq));
	if (ret)
		dev_err(bq->dev, "configuration failed: %d\n", ret);

	return ret;
}

/* The chip forgets its settings when it loses input power */
static bool bq24262_needs_config(struct bq24262 *bq)
{
	unsigned int cur, vbat, ctrl;

	if (regmap_read(bq->regmap, BQ24262_CURRENT, &cur) ||
	    regmap_read(bq->regmap, BQ24262_VBAT, &vbat) ||
	    regmap_read(bq->regmap, BQ24262_CONTROL, &ctrl))
		return true;

	return cur != bq->current_reg || vbat != bq->vbat_reg ||
	       (ctrl & ~BQ24262_RESET) != bq24262_control(bq);
}

static int bq24262_ocv_capacity(struct bq24262 *bq, int uv)
{
	int cap;

	cap = power_supply_batinfo_ocv2cap(bq->info, uv, 20);
	if (cap < 0)
		return cap;

	/* 100 % only once the charger says so */
	return min(cap, 99);
}

/* Called at each poll with a fresh bq->vbat_uv, under lock */
static void bq24262_update_capacity(struct bq24262 *bq)
{
	int i, uv = 0, cap;

	bq->vwin[bq->vwin_pos] = bq->vbat_uv;
	bq->vwin_pos = (bq->vwin_pos + 1) % BQ24262_VBAT_WINDOW;
	if (bq->vwin_len < BQ24262_VBAT_WINDOW)
		bq->vwin_len++;
	for (i = 0; i < bq->vwin_len; i++)
		uv = max(uv, bq->vwin[i]);

	if (bq->online && bq->stat == BQ24262_STAT_DONE &&
	    bq->end_threshold >= 100) {
		bq->capacity = 100;
		return;
	}

	if (!bq->online)
		uv += BQ24262_LOAD_DROP_UV;
	cap = bq24262_ocv_capacity(bq, uv);
	if (cap < 0)
		return;

	if (bq->capacity < 0) {
		bq->capacity = cap;
	} else if (!bq->online) {
		/* on battery: down only */
		bq->capacity = min(bq->capacity, cap);
	} else if (cap > bq->capacity) {
		/* charging also lifts the voltage: rise slowly */
		if (time_after_eq(jiffies, bq->cap_rise + BQ24262_CAP_RISE_TIME)) {
			bq->capacity++;
			bq->cap_rise = jiffies;
		}
	} else if (bq->stat != BQ24262_STAT_CHARGING) {
		/* on the charger, not charging: the battery rests */
		bq->capacity = cap;
	}
}

static void bq24262_update(struct bq24262 *bq)
{
	unsigned int status;
	bool changed = false, inhibit, online;
	int stat, fault;
	u8 vindpm;

	mutex_lock(&bq->lock);

	if (regmap_read(bq->regmap, BQ24262_STATUS, &status)) {
		mutex_unlock(&bq->lock);
		return;
	}
	stat = FIELD_GET(BQ24262_STAT, status);
	fault = FIELD_GET(BQ24262_FAULT, status);
	changed |= stat != bq->stat || fault != bq->fault;
	bq->stat = stat;
	bq->fault = fault;

	online = bq24262_input_present(bq);
	changed |= online != bq->online;
	bq->online = online;

	if (!bq24262_read_vbat(bq)) {
		int old = bq->capacity;

		bq24262_update_capacity(bq);
		changed |= old != bq->capacity;
	}
	bq24262_update_temp(bq);

	/* charge time limit: restarts when the input is plugged in again */
	if (!online) {
		bq->charge_start = 0;
		bq->timed_out = false;
	} else if (stat == BQ24262_STAT_CHARGING) {
		if (!bq->charge_start)
			bq->charge_start = jiffies ?: 1;
		else if (time_after(jiffies, bq->charge_start +
				    BQ24262_CHARGE_TIME_MAX) && !bq->timed_out) {
			dev_warn(bq->dev, "charging for 9 h, stopping\n");
			bq->timed_out = true;
		}
	} else if (!bq->timed_out) {
		bq->charge_start = 0;
	}

	vindpm = bq->vindpm;
	if (bq->vbat_uv >= BQ24262_VINDPM_HI_UV)
		vindpm = BQ24262_VINDPM_HI;
	else if (bq->vbat_uv < BQ24262_VINDPM_LO_UV)
		vindpm = 0;

	inhibit = bq->timed_out || bq->temp != BQ24262_TEMP_OK ||
		  bq->user_inhibit;
	if (inhibit != bq->inhibit)
		dev_info(bq->dev, "charging %s\n",
			 inhibit ? "stopped" : "allowed");
	changed |= inhibit != bq->inhibit;
	bq->inhibit = inhibit;

	if (vindpm != bq->vindpm || bq24262_needs_config(bq)) {
		bq->vindpm = vindpm;
		bq24262_configure(bq);
	}

	mutex_unlock(&bq->lock);

	if (changed) {
		power_supply_changed(bq->charger);
		power_supply_changed(bq->battery);
	}
}

static void bq24262_work(struct work_struct *work)
{
	struct bq24262 *bq = container_of(work, struct bq24262, work.work);

	bq24262_update(bq);
	schedule_delayed_work(&bq->work, BQ24262_POLL);
}

static irqreturn_t bq24262_irq(int irq, void *data)
{
	struct bq24262 *bq = data;

	mod_delayed_work(system_wq, &bq->work, msecs_to_jiffies(100));

	return IRQ_HANDLED;
}

static int bq24262_status(struct bq24262 *bq)
{
	if (!bq->online)
		return POWER_SUPPLY_STATUS_DISCHARGING;
	/* held off (CE): the chip's status catches up a poll later */
	if (bq->inhibit)
		return POWER_SUPPLY_STATUS_NOT_CHARGING;
	switch (bq->stat) {
	case BQ24262_STAT_CHARGING:
		return POWER_SUPPLY_STATUS_CHARGING;
	case BQ24262_STAT_DONE:
		/* held at the charge limit, as laptops report it */
		if (bq->end_threshold < 100)
			return POWER_SUPPLY_STATUS_NOT_CHARGING;
		return POWER_SUPPLY_STATUS_FULL;
	default:
		return POWER_SUPPLY_STATUS_NOT_CHARGING;
	}
}

static int bq24262_health(struct bq24262 *bq)
{
	if (bq->temp == BQ24262_TEMP_HOT)
		return POWER_SUPPLY_HEALTH_OVERHEAT;
	if (bq->temp == BQ24262_TEMP_COLD)
		return POWER_SUPPLY_HEALTH_COLD;
	if (bq->timed_out)
		return POWER_SUPPLY_HEALTH_SAFETY_TIMER_EXPIRE;
	if (bq->stat == BQ24262_STAT_FAULT) {
		switch (bq->fault) {
		case 1:
		case 6:
			return POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		case 3:
		case 4:
			return POWER_SUPPLY_HEALTH_OVERHEAT;
		case 5:
			return POWER_SUPPLY_HEALTH_SAFETY_TIMER_EXPIRE;
		case 7:
			return POWER_SUPPLY_HEALTH_DEAD;
		}
	}

	return POWER_SUPPLY_HEALTH_GOOD;
}

static const enum power_supply_property bq24262_charger_props[] = {
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_MODEL_NAME,
};

static int bq24262_charger_get(struct power_supply *psy,
			       enum power_supply_property psp,
			       union power_supply_propval *val)
{
	struct bq24262 *bq = power_supply_get_drvdata(psy);

	mutex_lock(&bq->lock);
	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = bq->online;
		break;
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = bq24262_status(bq);
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = bq24262_health(bq);
		break;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		val->intval = 500000;
		break;
	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = "Texas Instruments";
		break;
	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = "BQ24262";
		break;
	default:
		mutex_unlock(&bq->lock);
		return -EINVAL;
	}
	mutex_unlock(&bq->lock);

	return 0;
}

static const enum power_supply_property bq24262_battery_props[] = {
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
	POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD,
	POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR,
};

static int bq24262_battery_get(struct power_supply *psy,
			       enum power_supply_property psp,
			       union power_supply_propval *val)
{
	struct bq24262 *bq = power_supply_get_drvdata(psy);
	int ret = 0;

	mutex_lock(&bq->lock);
	switch (psp) {
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = !(bq->stat == BQ24262_STAT_FAULT && bq->fault == 7);
		break;
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = bq24262_status(bq);
		break;
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = bq24262_health(bq);
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		ret = bq24262_read_vbat(bq);
		val->intval = bq->vbat_uv;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		if (bq->capacity < 0)
			ret = -ENODATA;
		val->intval = bq->capacity;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		val->intval = bq->info->constant_charge_current_max_ua;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		val->intval = 3500000 + 20000 *
			      FIELD_GET(BQ24262_VBREG, bq->vbat_reg);
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		val->intval = bq->end_threshold;
		break;
	case POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR:
		val->intval = bq->user_inhibit ?
			POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE :
			POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		val->intval = bq->info->charge_term_current_ua;
		break;
	default:
		ret = -EINVAL;
	}
	mutex_unlock(&bq->lock);

	return ret;
}

/*
 * The charge voltage for a capacity: the full charge voltage at 100 %,
 * else the resting voltage from the capacity table, rounded down to the
 * chip's 20 mV steps.
 */
static int bq24262_vreg_for(struct bq24262 *bq, int capacity)
{
	const struct power_supply_battery_ocv_table *t;
	int vmax = bq->info->constant_charge_voltage_max_uv;
	int i, len, uv = -EINVAL;

	if (capacity >= 100)
		return vmax;

	t = power_supply_find_ocv2cap_table(bq->info, 20, &len);
	if (!t || len < 2)
		return -EINVAL;
	/* the table runs from high voltage (and capacity) to low */
	for (i = 1; i < len; i++) {
		if (t[i].capacity <= capacity && t[i - 1].capacity > capacity) {
			uv = t[i].ocv + (t[i - 1].ocv - t[i].ocv) *
			     (capacity - t[i].capacity) /
			     (t[i - 1].capacity - t[i].capacity);
			break;
		}
	}
	if (uv < 0)
		return uv;

	uv = clamp(uv, 3500000, vmax);
	return 3500000 + (uv - 3500000) / 20000 * 20000;
}

static int bq24262_set_limit(struct bq24262 *bq, int capacity)
{
	int vreg;

	if (capacity < 50 || capacity > 100)
		return -EINVAL;
	vreg = bq24262_vreg_for(bq, capacity);
	if (vreg < 0)
		return vreg;

	mutex_lock(&bq->lock);
	bq->end_threshold = capacity;
	bq->vbat_reg = FIELD_PREP(BQ24262_VBREG, (vreg - 3500000) / 20000);
	mutex_unlock(&bq->lock);
	dev_info(bq->dev, "charge limit %d %% (%d mV)\n", capacity,
		 vreg / 1000);

	/* the update finds the chip's setting stale and programs it */
	mod_delayed_work(system_wq, &bq->work, 0);

	return 0;
}

static int bq24262_battery_set(struct power_supply *psy,
			       enum power_supply_property psp,
			       const union power_supply_propval *val)
{
	struct bq24262 *bq = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		return bq24262_set_limit(bq, val->intval);
	case POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR:
		/*
		 * Inhibit holds the charge off (CE) while the input keeps
		 * supplying the system: for a USB DAC that should not draw
		 * charge current off the cable it plays from.
		 */
		if (val->intval != POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO &&
		    val->intval != POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE)
			return -EINVAL;
		mutex_lock(&bq->lock);
		bq->user_inhibit = val->intval ==
			POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE;
		mutex_unlock(&bq->lock);
		mod_delayed_work(system_wq, &bq->work, 0);
		return 0;
	default:
		return -EINVAL;
	}
}

static int bq24262_battery_writeable(struct power_supply *psy,
				     enum power_supply_property psp)
{
	return psp == POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD ||
	       psp == POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR;
}

static const struct power_supply_desc bq24262_charger_desc = {
	.name = "bq24262-charger",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = bq24262_charger_props,
	.num_properties = ARRAY_SIZE(bq24262_charger_props),
	.get_property = bq24262_charger_get,
};

static const struct power_supply_desc bq24262_battery_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = bq24262_battery_props,
	.num_properties = ARRAY_SIZE(bq24262_battery_props),
	.get_property = bq24262_battery_get,
	.set_property = bq24262_battery_set,
	.property_is_writeable = bq24262_battery_writeable,
	.charge_behaviours = BIT(POWER_SUPPLY_CHARGE_BEHAVIOUR_AUTO) |
			     BIT(POWER_SUPPLY_CHARGE_BEHAVIOUR_INHIBIT_CHARGE),
};

/* Register values for the battery's limits, rounded down to safe steps */
static int bq24262_limits(struct bq24262 *bq)
{
	struct power_supply_battery_info *info = bq->info;
	int ichg = info->constant_charge_current_max_ua;
	int iterm = info->charge_term_current_ua;
	int vreg = info->constant_charge_voltage_max_uv;

	if (ichg < 500000 || iterm < 50000 || vreg < 3500000 || vreg > 4440000)
		return dev_err_probe(bq->dev, -EINVAL,
				     "battery limits missing or out of range\n");

	bq->current_reg = FIELD_PREP(BQ24262_ICHRG,
				     min((ichg - 500000) / 100000, 31)) |
			  FIELD_PREP(BQ24262_ITERM,
				     min((iterm - 50000) / 50000, 7));
	bq->vbat_reg = FIELD_PREP(BQ24262_VBREG, (vreg - 3500000) / 20000);
	bq->end_threshold = 100;

	return 0;
}

static const struct regmap_config bq24262_regmap = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = BQ24262_SAFETY,
};

static int bq24262_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct power_supply_config cfg = {};
	struct bq24262 *bq;
	unsigned int vendor;
	int ret;

	bq = devm_kzalloc(dev, sizeof(*bq), GFP_KERNEL);
	if (!bq)
		return -ENOMEM;
	bq->dev = dev;
	mutex_init(&bq->lock);
	INIT_DELAYED_WORK(&bq->work, bq24262_work);
	i2c_set_clientdata(client, bq);

	bq->regmap = devm_regmap_init_i2c(client, &bq24262_regmap);
	if (IS_ERR(bq->regmap))
		return PTR_ERR(bq->regmap);
	ret = regmap_read(bq->regmap, BQ24262_VENDOR, &vendor);
	if (ret)
		return dev_err_probe(dev, ret, "no charger found\n");

	bq->vbat_chan = devm_iio_channel_get(dev, "vbat");
	if (IS_ERR(bq->vbat_chan))
		return dev_err_probe(dev, PTR_ERR(bq->vbat_chan),
				     "no battery voltage channel\n");
	bq->ntc_chan = devm_iio_channel_get(dev, "ntc");
	if (IS_ERR(bq->ntc_chan)) {
		if (PTR_ERR(bq->ntc_chan) != -ENODEV)
			return dev_err_probe(dev, PTR_ERR(bq->ntc_chan),
					     "no NTC channel\n");
		bq->ntc_chan = NULL;
	}

	/* inputs only: never drive the board's power-control lines */
	bq->vbus_gpio = devm_gpiod_get_optional(dev, "vbus-detect", GPIOD_IN);
	if (IS_ERR(bq->vbus_gpio))
		return PTR_ERR(bq->vbus_gpio);
	bq->dc_gpio = devm_gpiod_get_optional(dev, "dc-detect", GPIOD_IN);
	if (IS_ERR(bq->dc_gpio))
		return PTR_ERR(bq->dc_gpio);

	cfg.drv_data = bq;
	cfg.fwnode = dev_fwnode(dev);
	bq->charger = devm_power_supply_register(dev, &bq24262_charger_desc, &cfg);
	if (IS_ERR(bq->charger))
		return PTR_ERR(bq->charger);

	ret = power_supply_get_battery_info(bq->charger, &bq->info);
	if (ret)
		return dev_err_probe(dev, ret, "no monitored-battery\n");
	ret = bq24262_limits(bq);
	if (ret)
		return ret;

	bq->battery = devm_power_supply_register(dev, &bq24262_battery_desc, &cfg);
	if (IS_ERR(bq->battery))
		return PTR_ERR(bq->battery);

	bq->stat = -1;
	bq->capacity = -1;
	bq->cap_rise = jiffies - BQ24262_CAP_RISE_TIME;
	bq24262_read_vbat(bq);
	bq->vindpm = bq->vbat_uv >= BQ24262_VINDPM_HI_UV ? BQ24262_VINDPM_HI : 0;
	bq24262_update_temp(bq);
	bq->inhibit = bq->temp != BQ24262_TEMP_OK;
	ret = bq24262_configure(bq);
	if (ret)
		return ret;

	if (client->irq > 0) {
		ret = devm_request_threaded_irq(dev, client->irq, NULL,
						bq24262_irq, IRQF_ONESHOT,
						"bq24262", bq);
		if (ret)
			return ret;
	}
	if (bq->vbus_gpio) {
		ret = devm_request_threaded_irq(dev, gpiod_to_irq(bq->vbus_gpio),
						NULL, bq24262_irq,
						IRQF_ONESHOT |
						IRQF_TRIGGER_RISING |
						IRQF_TRIGGER_FALLING,
						"bq24262-vbus", bq);
		if (ret)
			dev_warn(dev, "no VBUS interrupt (%d), polling\n", ret);
		else
			device_init_wakeup(dev, true);
	}

	dev_info(dev, "vendor 0x%02x, charging up to %u mA, %u mV\n", vendor,
		 bq->info->constant_charge_current_max_ua / 1000,
		 bq->info->constant_charge_voltage_max_uv / 1000);
	bq24262_update(bq);
	schedule_delayed_work(&bq->work, BQ24262_POLL);

	return 0;
}

static void bq24262_remove(struct i2c_client *client)
{
	struct bq24262 *bq = i2c_get_clientdata(client);

	cancel_delayed_work_sync(&bq->work);
}

/*
 * Off with a charger attached (mt6323-poweroff waits for the cable to go),
 * nobody polls the chip. With a charge limit set, turn off termination and
 * the safety timer: the chip holds the battery at the limit voltage, below
 * full, and supplies the system from the input (seen for 85 min). Without
 * a limit that would hold the cell at its maximum voltage for as long as
 * the cable stays in, so then the chip keeps terminating and recharging,
 * with its 9 h timer. Its own NTC check (TS_EN) stays on; it reverts to
 * its defaults when the input goes, and probe programs it again.
 */
static void bq24262_shutdown(struct i2c_client *client)
{
	struct bq24262 *bq = i2c_get_clientdata(client);
	bool hold;
	u8 ctrl;

	cancel_delayed_work_sync(&bq->work);
	mutex_lock(&bq->lock);
	hold = bq->end_threshold < 100;
	ctrl = bq24262_control(bq);
	if (hold)
		ctrl &= ~BQ24262_TE;
	/* a USB DAC's hold-off does not outlive the system */
	if (bq->user_inhibit && !bq->timed_out && bq->temp == BQ24262_TEMP_OK)
		ctrl &= ~BQ24262_CE_N;
	if (regmap_update_bits(bq->regmap, BQ24262_SAFETY, BQ24262_TMR,
			       FIELD_PREP(BQ24262_TMR, hold ? BQ24262_TMR_OFF :
						       BQ24262_TMR_9H)) ||
	    regmap_write(bq->regmap, BQ24262_CONTROL, ctrl))
		dev_err(bq->dev, "could not set up charging while off\n");
	mutex_unlock(&bq->lock);
}

static int bq24262_suspend(struct device *dev)
{
	struct bq24262 *bq = dev_get_drvdata(dev);

	cancel_delayed_work_sync(&bq->work);
	if (bq->vbus_gpio && device_may_wakeup(dev))
		enable_irq_wake(gpiod_to_irq(bq->vbus_gpio));

	return 0;
}

static int bq24262_resume(struct device *dev)
{
	struct bq24262 *bq = dev_get_drvdata(dev);

	if (bq->vbus_gpio && device_may_wakeup(dev))
		disable_irq_wake(gpiod_to_irq(bq->vbus_gpio));
	/* the minute before sleep is stale: start again from the rested battery */
	mutex_lock(&bq->lock);
	bq->vwin_len = 0;
	mutex_unlock(&bq->lock);
	schedule_delayed_work(&bq->work, 0);

	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(bq24262_pm, bq24262_suspend, bq24262_resume);

static const struct of_device_id bq24262_of_match[] = {
	{ .compatible = "ti,bq24262" },
	{ }
};
MODULE_DEVICE_TABLE(of, bq24262_of_match);

static const struct i2c_device_id bq24262_id[] = {
	{ "bq24262" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, bq24262_id);

static struct i2c_driver bq24262_driver = {
	.driver = {
		.name = "bq24262-charger",
		.of_match_table = bq24262_of_match,
		.pm = pm_sleep_ptr(&bq24262_pm),
	},
	.probe = bq24262_probe,
	.remove = bq24262_remove,
	.shutdown = bq24262_shutdown,
	.id_table = bq24262_id,
};
module_i2c_driver(bq24262_driver);

MODULE_DESCRIPTION("TI BQ24262 battery charger driver");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("IIO_CONSUMER");
