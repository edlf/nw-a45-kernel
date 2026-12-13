/*
 * sony_lt3650.h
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

#ifndef __SONY_LT3650_H__
#define __SONY_LT3650_H__

struct sony_lt3650_platform_data {
	int           gpio_charge_port;
	unsigned long gpio_charge_pull;
	int           gpio_fault_port;
	unsigned long gpio_fault_pull;
	int           irq_charge_num;
	int           irq_fault_num;
	int           gauge_id;
	int           (*get_battery_voltage)(int id, int *microvolts);
	int           (*get_battery_capacity)(int id, int *percent);
	int           (*get_dc_connected)(void);
};

#endif
