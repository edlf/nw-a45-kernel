/*
 * sony_usbc.h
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

#ifndef __SONY_USBC_H__
#define __SONY_USBC_H__

#ifdef CONFIG_SONY_FUSB301A
#include <linux/usb/sony_fusb301a.h>
#endif
#ifdef CONFIG_SONY_FUSB303D
#include <linux/usb/sony_fusb303d.h>
#endif

#define SONY_USBC_SYSFS_SUPPORTED_MODES \
	"/sys/kernel/sony_usbc/interface/supported_modes"

#define SONY_USBC_SUPPORTED_MODES_DFP_AND_UFP 0
#define SONY_USBC_SUPPORTED_MODES_DFP         1
#define SONY_USBC_SUPPORTED_MODES_UFP         2
#define SONY_USBC_SUPPORTED_MODES_DRP_DFP     3
#define SONY_USBC_SUPPORTED_MODES_DRP_UFP     4

static const char * const sony_usbc_supported_modes_text[] = {
	"ufp dfp",
	"dfp",
	"ufp",
	"drp-dfp",
	"drp-ufp",
};

#define SONY_USBC_SYSFS_HOST_CURRENT \
	"/sys/kernel/sony_usbc/interface/host_current"

#define SONY_USBC_HOST_CURRENT_LEGACY 0
#define SONY_USBC_HOST_CURRENT_1500MA 1
#define SONY_USBC_HOST_CURRENT_3000MA 2

static const char * const sony_usbc_host_current_text[] = {
	"legacy",
	"1.5A",
	"3A",
};

#define SONY_USBC_SYSFS_TARGET_TYPE \
	"/sys/kernel/sony_usbc/interface/target_type"

#define SONY_USBC_TARGET_TYPE_NONE        0
#define SONY_USBC_TARGET_TYPE_DEVICE      1
#define SONY_USBC_TARGET_TYPE_HOST_LEGACY 2
#define SONY_USBC_TARGET_TYPE_HOST_1500MA 3
#define SONY_USBC_TARGET_TYPE_HOST_3000MA 4
#define SONY_USBC_TARGET_TYPE_UNKNOWN     5

static const char * const sony_usbc_target_type_text[] = {
	"none",
	"device",
	"host(legacy)",
	"host(1.5A)",
	"host(3A)",
	"unknown",
};

static inline int sony_usbc_get_target_type(int *type)
{
	#ifdef CONFIG_SONY_FUSB301A
	if (sony_fusb301a_ok)
		return sony_fusb301a_get_target_type(type);
	#endif
	#ifdef CONFIG_SONY_FUSB303D
	if (sony_fusb303d_ok)
		return sony_fusb303d_get_target_type(type);
	#endif
	pr_err("sony_usbc_get_target_typec(): no device.\n");
	return -ENODEV;
}

#endif
