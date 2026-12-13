/*
 * sony_max1704x.h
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

#ifndef __SONY_MAX1704X_H__
#define __SONY_MAX1704X_H__

#define MAX1704X_MODEL_DATA_SIZE 64
#define MAX1704X_RCOMP_DATA_SIZE 32

struct sony_max1704x_thermal_info {
	float temperature; /* degree */
	int   voltage;     /* millivolts */
};

struct sony_max1704x_capacity_info {
	int capacity; /* percent */
	int voltage;  /* microvolts */
};

struct sony_max1704x_platform_data {
	int           id;
	unsigned int  i2c_speed;
	int           gpio_alert_port;
	unsigned long gpio_alert_pull;
	int           irq_alert_num;
	int           vcell_rate;
	int           vcell_low_limit;
	int           gpio_ds_power_en;
	int           keep_voltage_en;
	/* temp adjust */
	unsigned short                           rcomp_ini;
	float                                    temp_co_up;
	float                                    temp_co_down;
	int                                      adjust_interval;
	int                                      thermal_channel;
	int                                      thermal_samples;
	const struct sony_max1704x_thermal_info *thermal_table;
	int                                      thermal_table_count;
	/* model data */
	const unsigned char *model_data;
	const unsigned char *rcomp_data;
	unsigned short       ocv_test;
	unsigned short       check_min;
	unsigned short       check_max;
	/* capacity table */
	struct sony_max1704x_capacity_info *capacity_table;
	int                                 capacity_table_count;
};

#define MAX1704X_ID_ANALOG_PLUS  0
#define MAX1704X_ID_ANALOG_MINUS 1
#define MAX1704X_ID_DIGITAL      2

int sony_max1704x_get_battery_voltage(int id, int *microvolts);
int sony_max1704x_get_battery_capacity(int id, int *percent);
void sony_max1704x_change_dc_state(void);

#endif
