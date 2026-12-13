/*
 * Copyright 2017 Sony Corporation.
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
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA
 *
 */

#ifndef _ICX_NVP_WRAPPER_H_
#define _ICX_NVP_WRAPPER_H_

struct icx_nvp_func_table {
	int (*icx_nvp_write)(int zn, unsigned char *buf, int size);
	int (*icx_nvp_read)(int zn, unsigned char *buf, int size);
};

int register_icx_nvp_func(struct icx_nvp_func_table *regi_func);
int icx_nvp_write_data_wrapper(int zn, unsigned char *buf, int size);
int icx_nvp_read_data_wrapper(int zn, unsigned char *buf, int size);

#endif /* _ICX_NVP_WRAPPER_H_ */

