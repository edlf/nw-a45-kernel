/*
 * mkl17z32vda4_fw.h
 *
 * Copyright 2016,2017 Sony Corporation
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License, version 2, as
 * published by the Free Software Foundation.
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 */

#ifndef _MKL17Z32VDA4_FW_HEADER_
#define _MKL17Z32VDA4_FW_HEADER_

#define MKL17Z32VDA4_FW_DEVICE_NAME "mkl17z32vda4_fw"

struct mkl17z32vda4_fw_platform_data {
	int (*hwinit)(void);
	void (*enter_boot_mode)(void);
	void (*exit_boot_mode)(void);
};

#endif
