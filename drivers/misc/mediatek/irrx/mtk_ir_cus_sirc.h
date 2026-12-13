/*
* Copyright (C) 2011-2015 MediaTek Inc.
* Copyright 2016,2017 Sony Corporation
*
* This program is free software: you can redistribute it and/or modify it under the terms of the
* GNU General Public License version 2 as published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; 
* without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
* See the GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License along with this program.
* If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef __MTK_IR_CUS_SIRC_DEFINE_H__
#define __MTK_IR_CUS_SIRC_DEFINE_H__

#include "mtk_ir_cus_define.h"
#define SIRC_KEY_CODE(LENGTH,CUSTOM,DATA) (((LENGTH<<24)&0xff000000) | ((CUSTOM<<8)&0xffff00) | ((DATA)&0xff))
//bit32-bit24:sirc length;  bit23-bit8:custom code; bit8-bit0:keydata

#ifdef MTK_LK_IRRX_SUPPORT // platform/mt8127/lk/rule.mk
#include <platform/mtk_ir_lk_core.h>
#else
#include <media/rc-map.h>
#endif

#define SIRC_LENGTH_12 (0x0c)//12
#define SIRC_LENGTH_15 (0x0f)//15
#define SIRC_LENGTH_20 (0x14)//20
#define MTK_IR_MOUSE_SIRC_SWITCH_CODE 0x68
#define MTK_IR_SIRC_KEYPRESS_TIMEOUT 100
#define SIRCS_FILE_NAME "sircs_key"

#ifdef MTK_LK_IRRX_SUPPORT
// this table is using in lk,  for lk boot_menu select
static struct mtk_ir_lk_msg mtk_sirc_lk_table[] = {
	{0x78, KEY_UP},	
	{0x79, KEY_DOWN},	
	{0x7c, KEY_ENTER},	
};

#else
//this table is used in factory mode, for factory_mode menu select
static struct rc_map_table mtk_sirc_factory_table[] = {
};

#endif /* MTK_LK_IRRX_SUPPORT */

#endif /* __MTK_IR_CUS_SIRC_DEFINE_H__ */

