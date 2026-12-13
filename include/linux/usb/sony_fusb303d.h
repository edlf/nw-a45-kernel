/*
 * sony_fusb303d.h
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

#ifndef __SONY_FUSB303D_H__
#define __SONY_FUSB303D_H__

struct sony_fusb303d_platform_data {
	unsigned int  i2c_speed;
	int           gpio_xusbc_int_port;
	unsigned long gpio_xusbc_int_pull;
	int           gpio_usbc_id_port;
	unsigned long gpio_usbc_id_pull;
	int           gpio_xusbc_en_port;
	int           irq_xusbc_int_num;
	unsigned int  irq_xusbc_int_type;
	int           supported_modes;
	int           host_current;
	int           debounce_delay;
};

extern bool sony_fusb303d_ok;

int sony_fusb303d_get_target_type(int *type);

#endif
