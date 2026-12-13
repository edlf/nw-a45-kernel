/*
 * Copyright 2017 Sony Corporation
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#ifndef ICX_SIRCS_KEY_TABLE_H
#define ICX_SIRCS_KEY_TABLE_H

#include <mtk_ir_cus_sirc.h>

enum {
	CUSTOMER_12BIT_0 = 0x10,
	CUSTOMER_15BIT_0 = 0x90,
	CUSTOMER_20BIT_0 = 0x0410,
	CUSTOMER_20BIT_1 = 0x073a,
	CUSTOMER_20BIT_2 = 0x0c10,
};

static const struct rc_map_table mtk_sirc_table[] = {
	{SIRC_KEY_CODE(SIRC_LENGTH_20, CUSTOMER_20BIT_1, 0x7C), KEY_ENTER},
	{SIRC_KEY_CODE(SIRC_LENGTH_12, CUSTOMER_12BIT_0, 0x15), KEY_POWER},
	{SIRC_KEY_CODE(SIRC_LENGTH_20, CUSTOMER_20BIT_1, 0x78), KEY_UP},
	{SIRC_KEY_CODE(SIRC_LENGTH_20, CUSTOMER_20BIT_1, 0x79), KEY_DOWN},
	{SIRC_KEY_CODE(SIRC_LENGTH_20, CUSTOMER_20BIT_1, 0x7A), KEY_LEFT},
	{SIRC_KEY_CODE(SIRC_LENGTH_20, CUSTOMER_20BIT_1, 0x7B), KEY_RIGHT},
	{SIRC_KEY_CODE(SIRC_LENGTH_20, CUSTOMER_20BIT_1, 0x7D), KEY_BACK},
};

#endif /* ICX_SIRCS_KEY_TABLE_H */

