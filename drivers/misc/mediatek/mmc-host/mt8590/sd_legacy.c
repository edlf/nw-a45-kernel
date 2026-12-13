/*
 * Copyright 2016,2017 Sony Corporation
 */
/*
* Copyright (C) 2011-2015 MediaTek Inc.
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
#include <generated/autoconf.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/init.h>
#include <linux/spinlock.h>
#include <linux/timer.h>
#include <linux/ioport.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/blkdev.h>
#include <linux/slab.h>
#include <linux/wakelock.h>
#include <linux/mmc/host.h>
#include <linux/mmc/card.h>
#include <linux/mmc/core.h>
#include <linux/mmc/mmc.h>
#include <linux/mmc/sd.h>
#include <linux/mmc/sdio.h>
#include <linux/dma-mapping.h>
#include <linux/irq.h>
#include <linux/kthread.h>
#include <linux/mm_types.h>
#include <linux/mm.h>
#include <linux/swap.h>
#include <linux/mman.h>
#include <linux/pagemap.h>
#include <linux/highmem.h>
#include <asm/page.h>

#include <mach/dma.h>
#include <mach/board.h>
#include <mach/devs.h>
#include <mach/mt_typedefs.h>
#include <mach/irqs.h>
#include <mach/mt_gpio.h>

#include <mach/pmic_mt6323_sw.h>
#include <mach/upmu_common_mt6323.h>

#include "mt_sd.h"
#ifdef MTK_DUALCARD_SUPPORT
#define CUST_EINT_MSDC2_INS_NUM 77
#define CUST_EINT_MSDC2_INS_DEBOUNCE_CN 1
#define CUST_EINT_MSDC2_INS_TYPE CUST_EINT_TRIGGER_HIGH
#define CUST_EINT_MSDC2_INS_DEBOUNCE_EN CUST_EINT_DEBOUNCE_ENABLE
#endif
#include "dbg.h"
#include <linux/mmc/sd_misc.h>

#define MET_USER_EVENT_SUPPORT
#include <linux/met_drv.h>

#include "msdc_debug.h"
#include <linux/mmc/sd_misc.h>
#include <linux/seq_file.h>
#include <linux/fs.h>
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
#include <linux/xlog.h>
#include <mach/mtk_thermal_monitor.h>
#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT

#include <linux/proc_fs.h>
#include "drivers/mmc/card/queue.h"
#include "partition_define.h"
#include <mach/emi_mpu.h>
#include <mach/memory.h>
#ifdef CONFIG_MTK_AEE_FEATURE
#include <linux/aee.h>
#endif

#ifdef CONFIG_MTK_HIBERNATION
#include "mach/mtk_hibernate_dpm.h"
#endif

#ifndef FPGA_PLATFORM
#include <mach/mt_pm_ldo.h>
#include <mach/mt_clkmgr.h>
//#include "mach/mt6575_clkmgr_internal.h"
#include <mach/eint.h>
#include <cust_eint.h>
#ifdef CUST_EINT_MC1_DET_NUM
#define CUST_EINT_MSDC1_INS_NUM           CUST_EINT_MC1_DET_NUM
#define CUST_EINT_MSDC1_INS_DEBOUNCE_CN   CUST_EINT_MC1_DET_DEBOUNCE_CN
#define CUST_EINT_MSDC1_INS_TYPE          CUST_EINT_MC1_DET_TYPE
#define CUST_EINT_MSDC1_INS_DEBOUNCE_EN   CUST_EINT_MC1_DET_DEBOUNCE_EN
#endif
//#include <cust_power.h>
//#define MSDC_POWER_MC1 MSDC_VMC //Don't define this in local code!!!!!!
//#define MSDC_POWER_MC2 MSDC_VGP6 //Don't define this in local code!!!!!!
#endif
//static struct workqueue_struct *workqueue;



#ifdef CONFIG_ARCH_MT8590_ICX
#ifdef CONFIG_ICX_USE_BID
#include <mach/icx_pm_helper.h>
#endif
#define CMD_BUSY_TMO    (HZ*2) 	/* 2secs for Generic R1b busy */
#define CMD_ERASE_TMO   (HZ*16) /* 16secs for CMD38(Erase) busy */
#endif /*CONFIG_ARCH_MT8590_ICX*/

#if defined(CONFIG_ENABLE_CARDDET)
#include <mach/icx_carddet.h>
#endif /*CONFIG_ENABLE_CARDDET*/

#include <mach/mt_storage_logger.h>
#include "partition_define.h"
#include <mach/mt_pm_ldo.h>

#define EXT_CSD_BOOT_SIZE_MULT           226 /* R */
#define EXT_CSD_RPMB_SIZE_MULT           168 /* R */
#define EXT_CSD_GP1_SIZE_MULT            143 /* R/W 3 bytes */
#define EXT_CSD_GP2_SIZE_MULT            146 /* R/W 3 bytes */
#define EXT_CSD_GP3_SIZE_MULT            149 /* R/W 3 bytes */
#define EXT_CSD_GP4_SIZE_MULT            152 /* R/W 3 bytes */
#define EXT_CSD_PART_CFG                 179 /* R/W/E & R/W/E_P */
#define CAPACITY_2G                      (2 * 1024 * 1024 * 1024ULL)

#ifdef CONFIG_MTK_EMMC_SUPPORT
u32 g_emmc_mode_switch = 0;
#define MTK_EMMC_ETT_TO_DRIVER  /* for eMMC off-line apply to driver */
#endif

unsigned long long msdc_print_start_time;
unsigned long long msdc_print_end_time;
unsigned int print_nums;

#define UNSTUFF_BITS(resp,start,size)          \
({                \
    const int __size = size;        \
    const u32 __mask = (__size < 32 ? 1 << __size : 0) - 1;  \
    const int __off = 3 - ((start) / 32);      \
    const int __shft = (start) & 31;      \
    u32 __res;            \
                  \
    __res = resp[__off] >> __shft;        \
    if (__size + __shft > 32)        \
        __res |= resp[__off-1] << ((32 - __shft) % 32);  \
    __res & __mask;            \
})

#ifdef MTK_EMMC_ETT_TO_DRIVER
#include "emmc_device_list.h"
static  u8   m_id = 0;           // Manufacturer ID
static char pro_name[8] = {0};  // Product name
#endif

#if (MSDC_DATA1_INT == 1)
static u16 u_sdio_irq_counter=0;
static u16 u_msdc_irq_counter=0;
static int int_sdio_irq_enable=0;
#endif

static DEFINE_SPINLOCK(SDIO_IRQ_lock);
struct msdc_host *ghost=NULL;
int src_clk_control=0;
struct mmc_blk_data {
    spinlock_t lock;
    struct gendisk *disk;
    struct mmc_queue queue;

    unsigned int usage;
    unsigned int read_only;
};

#if defined(FEATURE_MET_MMC_INDEX)
static unsigned int met_mmc_bdnum;
#endif

#define DRV_NAME                         "mtk-msdc"

#define MSDC_COOKIE_PIO		(1<<0)
#define MSDC_COOKIE_ASYNC	(1<<1)

#define msdc_use_async_way(x)	(x & MSDC_COOKIE_ASYNC)
#define msdc_async_use_dma(x)   ((x & MSDC_COOKIE_ASYNC) && (!(x & MSDC_COOKIE_PIO)))
#define msdc_async_use_pio(x)   ((x & MSDC_COOKIE_ASYNC) && ((x & MSDC_COOKIE_PIO))) //not used
#ifdef FPGA_PLATFORM
#define HOST_MAX_MCLK                    (12000000)
#else
#define HOST_MAX_MCLK       (200000000) //(104000000)
#endif
#define HOST_MIN_MCLK                    (260000)

#define HOST_MAX_BLKSZ                   (2048)

#define MSDC_OCR_AVAIL                   (MMC_VDD_28_29 | MMC_VDD_29_30 | MMC_VDD_30_31 | MMC_VDD_31_32 | MMC_VDD_32_33)
//#define MSDC_OCR_AVAIL                 (MMC_VDD_32_33 | MMC_VDD_33_34)

#define GPIO_PULL_DOWN                   (0)
#define GPIO_PULL_UP                     (1)

#define MSDC1_IRQ_SEL                    (1 << 9)
#define PDN_REG                          (0xF1000010)

#define DEFAULT_DEBOUNCE                 (8)       /* 8 cycles */
#define DEFAULT_DTOC                     (3)      /* data timeout counter. 65536x40(75/77) /1048576 * 3(83/85) sclk. */

#define CMD_TIMEOUT                      (HZ/10 * 5)   /* 100ms x5 */
#define DAT_TIMEOUT                      (HZ    * 5)   /* 1000ms x5 */
#if CONFIG_MSDC_GATE_CLOCK_TIMEOUT_MSECS
#define CLK_TIMEOUT                      msecs_to_jiffies(CONFIG_MSDC_GATE_CLOCK_TIMEOUT_MSECS)
#else
#define CLK_TIMEOUT                      (HZ/20)  /* 50ms    */
#endif
#define POLLING_BUSY                     (HZ     * 3)
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
    #ifdef MTK_SDIO30_DETECT_THERMAL
#define OT_PERIOD           (HZ    * 60)   /* 1000ms x60 */
#define OT_TEMPDIFF_BOUNDRY 10000          /* 10 degree */ /* trigger online tuning if temperature difference exceed this value */
    #endif
#define OT_TIMEOUT          (HZ/50)           /* 20ms */
#define OT_BLK_SIZE         0x100
#define OT_START_TUNEWND    3
#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT
#define MAX_DMA_CNT                      (64 * 1024 - 512)   /* a single transaction for WIFI may be 50K*/
#define MAX_DMA_CNT_SDIO    (0xFFFFFFFF - 255)   /* a single transaction for LTE may be 128K*/ /* Basic DMA use 32 bits to store transfer size */

#define MAX_HW_SGMTS                     (MAX_BD_NUM)
#define MAX_PHY_SGMTS                    (MAX_BD_NUM)
#define MAX_SGMT_SZ                      (MAX_DMA_CNT)
#define MAX_SGMT_SZ_SDIO    (MAX_DMA_CNT_SDIO)
#define MAX_REQ_SZ                       (512*1024)

#define CMD_TUNE_UHS_MAX_TIME            (2*32*8*8)
#define CMD_TUNE_HS_MAX_TIME             (2*32)

#define READ_TUNE_UHS_CLKMOD1_MAX_TIME   (2*32*32*8)
#define READ_TUNE_UHS_MAX_TIME           (2*32*32)
#define READ_TUNE_HS_MAX_TIME            (2*32)

#define WRITE_TUNE_HS_MAX_TIME           (2*32)
#define WRITE_TUNE_UHS_MAX_TIME          (2*32*8)

#ifdef MT_SD_DEBUG
static struct msdc_regs *msdc_reg[HOST_MAX_NUM];
#endif

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
static unsigned int msdc_online_tuning(struct msdc_host   *host, unsigned fn, unsigned addr);
#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT

#if defined(CONFIG_ENABLE_CARDDET)
static struct carddet_eint_ops *msdc1_carddet_ops = NULL;
static struct carddet_func_tbl *msdc_carddet_func = NULL;
#endif /*CONFIG_ENABLE_CARDDET*/

//#define MSDC_EMMC_USE_RST_N

//=================================

#define MSDC_LOWER_FREQ
#define MSDC_MAX_FREQ_DIV                (2)  /* 200 / (4 * 2) */
#define MSDC_MAX_TIMEOUT_RETRY           (3)
#define MSDC_MAX_TIMEOUT_RETRY_EMMC      (2)
#define MSDC_MAX_W_TIMEOUT_TUNE          (5)
#define MSDC_MAX_W_TIMEOUT_TUNE_EMMC     (64)
#define MSDC_MAX_R_TIMEOUT_TUNE          (3)
#define MSDC_MAX_POWER_CYCLE             (3)
#ifdef FPGA_PLATFORM
#define PWR_GPIO                         (0xF0001E84)
#define PWR_GPIO_EO                      (0xF0001E88)

//#define PWR_GPIO_L4_DIR                  (1 << 11)
//#define PWR_MASK_VOL_33_MASK             (~(1 << 10))
//#define PWR_MASK_EN_MASK                 (~(1 << 8))
//#define PWR_GPIO_L4_DIR_MASK             (~(1 << 11))

#define PWR_MASK_EN                      (0x1 << 8)
#define PWR_MASK_VOL_18                  (0x1 << 9)
#define PWR_MASK_VOL_33                  (0x1 << 10)
#define PWR_MASK_L4                      (0x1 << 11)
#define PWR_MSDC_DIR                     (PWR_MASK_EN | PWR_MASK_VOL_18 | PWR_MASK_VOL_33 | PWR_MASK_L4)

#define MSDC0_PWR_MASK_EN         (0x1 << 12)
#define MSDC0_PWR_MASK_VOL_18     (0x1 << 13)
#define MSDC0_PWR_MASK_VOL_33     (0x1 << 14)
#define MSDC0_PWR_MASK_L4         (0x1 << 15)
#define MSDC0_PWR_MSDC_DIR        (MSDC0_PWR_MASK_EN | MSDC0_PWR_MASK_VOL_18 | MSDC0_PWR_MASK_VOL_33 | MSDC0_PWR_MASK_L4)

static void msdc_clr_fpga_pwr(u32 bits)
{
    switch (bits){
        case MSDC0_PWR_MASK_EN:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    (MSDC0_PWR_MASK_EN),0);
			sdr_set_field(PWR_GPIO_EO, (MSDC0_PWR_MASK_EN),0);
            break;
        case MSDC0_PWR_MASK_VOL_18:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 0);
            sdr_set_field(PWR_GPIO_EO, (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 0);
            break;
        case MSDC0_PWR_MASK_VOL_33:
	        /* check for set before */
            sdr_set_field(PWR_GPIO,    (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 0);
            sdr_set_field(PWR_GPIO_EO, (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 0);
            break;
        case MSDC0_PWR_MASK_L4:
			/* check for set before */
            sdr_set_field(PWR_GPIO,    MSDC0_PWR_MASK_L4, 0);
            sdr_set_field(PWR_GPIO_EO, MSDC0_PWR_MASK_L4, 0);
            break;
        case PWR_MASK_EN:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    PWR_MASK_EN,0);
			sdr_set_field(PWR_GPIO_EO, PWR_MASK_EN,0);
            break;
        case PWR_MASK_VOL_18:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 0);
            sdr_set_field(PWR_GPIO_EO, (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 0);
            break;
        case PWR_MASK_VOL_33:
		    /* check for set before */
            sdr_set_field(PWR_GPIO,    (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 0);
            sdr_set_field(PWR_GPIO_EO, (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 0);
            break;
        case PWR_MASK_L4:
		    /* check for set before */
            sdr_set_field(PWR_GPIO,    PWR_MASK_L4, 0);
            sdr_set_field(PWR_GPIO_EO, PWR_MASK_L4, 0);
            break;
        default:
            break;
    }

}

static void msdc_set_fpga_pwr(u32 bits)
{
    switch (bits){
        case MSDC0_PWR_MASK_EN:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    MSDC0_PWR_MASK_EN,1);
		    sdr_set_field(PWR_GPIO_EO, MSDC0_PWR_MASK_EN,1);
            break;
        case MSDC0_PWR_MASK_VOL_18:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 1);
            sdr_set_field(PWR_GPIO_EO, (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 1);
            break;
        case MSDC0_PWR_MASK_VOL_33:
		    /* check for set before */
            sdr_set_field(PWR_GPIO,    (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 2);
            sdr_set_field(PWR_GPIO_EO, (MSDC0_PWR_MASK_VOL_18|MSDC0_PWR_MASK_VOL_33), 2);
            break;
        case MSDC0_PWR_MASK_L4:
		    /* check for set before */
            sdr_set_field(PWR_GPIO,    MSDC0_PWR_MASK_L4, 1);
            sdr_set_field(PWR_GPIO_EO, MSDC0_PWR_MASK_L4, 1);
            break;
        case PWR_MASK_EN:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    PWR_MASK_EN,1);
			sdr_set_field(PWR_GPIO_EO, PWR_MASK_EN,1);
            break;
        case PWR_MASK_VOL_18:
            /* check for set before */
            sdr_set_field(PWR_GPIO,    (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 1);
            sdr_set_field(PWR_GPIO_EO, (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 1);
            break;
        case PWR_MASK_VOL_33:
		    /* check for set before */
            sdr_set_field(PWR_GPIO,    (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 2);
            sdr_set_field(PWR_GPIO_EO, (PWR_MASK_VOL_18|PWR_MASK_VOL_33), 2);
            break;
        case PWR_MASK_L4:
		    /* check for set before */
            sdr_set_field(PWR_GPIO,    PWR_MASK_L4, 1);
            sdr_set_field(PWR_GPIO_EO, PWR_MASK_L4, 1);
            break;
        default:
            break;
    }
}

//#define MSDC0_ACTAS_SDCARD
void msdc_set_fpga_card_pwr(u32 id, int on)
{
	MSDC_ASSERT(id < HOST_MAX_NUM);

    if (on){
		switch(id){
			case 0:
#ifdef MSDC0_ACTAS_SDCARD
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_VOL_33);
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_L4);
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_EN);
				MSDC_TRC_PRINT(MSDC_HREG,"FPGA 3.3 Volt power on\n");
#else
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_VOL_18);
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_L4);
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_EN);
				MSDC_DBG_PRINT(MSDC_DEBUG,"FPGA 1.8 Volt power on\n");
#endif
				break;
			case 1:
			case 2:
				msdc_set_fpga_pwr(PWR_MASK_VOL_33);
				msdc_set_fpga_pwr(PWR_MASK_L4);
				msdc_set_fpga_pwr(PWR_MASK_EN);
				MSDC_DBG_PRINT(MSDC_DEBUG,"FPGA 3.3 Volt power on\n");
				break;
			case 3:
				msdc_set_fpga_pwr(PWR_MASK_VOL_18);
				msdc_set_fpga_pwr(PWR_MASK_L4);
				msdc_set_fpga_pwr(PWR_MASK_EN);
				MSDC_DBG_PRINT(MSDC_DEBUG,"FPGA 1.8 Volt power on\n");
				break;
			default:
				MSDC_DBG_PRINT(MSDC_DEBUG,"[%s:%s] power on, invalid\n", __FILE__, __func__);
				break;
		}
    } else {
		MSDC_DBG_PRINT(MSDC_DEBUG,"FPGA power off\n");
		switch(id){
			case 0:
				msdc_clr_fpga_pwr(MSDC0_PWR_MASK_EN);
				msdc_clr_fpga_pwr(MSDC0_PWR_MASK_VOL_18);
				msdc_clr_fpga_pwr(MSDC0_PWR_MASK_L4);
				break;
			case 1:
			case 2:
				msdc_clr_fpga_pwr(PWR_MASK_EN);
				msdc_clr_fpga_pwr(PWR_MASK_VOL_33);
				msdc_clr_fpga_pwr(PWR_MASK_L4);
				break;
			case 3:
				msdc_clr_fpga_pwr(PWR_MASK_EN);
				msdc_clr_fpga_pwr(PWR_MASK_VOL_18);
				msdc_clr_fpga_pwr(PWR_MASK_L4);
				break;
			default:
				MSDC_DBG_PRINT(MSDC_DEBUG,"[%s:%s] power off, invalid\n", __FILE__, __func__);
				break;
		}
    }
    mdelay(10);
}

bool hwPowerOn_fpga(int id)
{
	MSDC_ASSERT(id < HOST_MAX_NUM);

 	msdc_set_fpga_card_pwr(id, 1);

    return true;
}

/* FIX ME:
 * run SD on MSDC0, pwr default is 1.8v
 * if run SD on FPGA msdc1/2, should implement this function to switch voltage
 */
bool hwPowerSwitch_fpga(int id, int lowlevel)
{
	MSDC_ASSERT(id < HOST_MAX_NUM);

	switch(id){
		case 0:
            if(lowlevel){
				msdc_set_fpga_pwr(MSDC0_PWR_MASK_VOL_18);
            }
		    else{
			    msdc_set_fpga_pwr(MSDC0_PWR_MASK_VOL_33);
		    }
			msdc_set_fpga_pwr(MSDC0_PWR_MASK_L4);
			msdc_set_fpga_pwr(MSDC0_PWR_MASK_EN);
		break;
		case 1:
		case 2:
            if(lowlevel){
				msdc_set_fpga_pwr(PWR_MASK_VOL_18);
            }
		    else{
			    msdc_set_fpga_pwr(PWR_MASK_VOL_33);
		    }
			msdc_set_fpga_pwr(PWR_MASK_L4);
			msdc_set_fpga_pwr(PWR_MASK_EN);
			break;
		default:
			MSDC_DBG_PRINT(MSDC_DEBUG,"[%s:%s] power on, invalid parameter\n", __FILE__, __func__);
			break;
			}

    return true;
}


bool hwPowerDown_fpga(int id)
{
	MSDC_ASSERT(id < HOST_MAX_NUM);

	msdc_set_fpga_card_pwr(id, 0);

    return true;
}

#endif

//static int g_intsts[] = {0, 0, 0, 0};

struct msdc_host *mtk_msdc_host[HOST_MAX_NUM]   = {NULL, NULL, NULL, NULL};
int g_dma_debug[HOST_MAX_NUM]       = {0, 0, 0, 0};
u32 latest_int_status[HOST_MAX_NUM] = {0, 0, 0, 0};

transfer_mode msdc_latest_transfer_mode[HOST_MAX_NUM] = // 0 for PIO; 1 for DMA; 2 for nothing
{
   TRAN_MOD_NUM,
   TRAN_MOD_NUM,
   TRAN_MOD_NUM,
   TRAN_MOD_NUM,
};

operation_type msdc_latest_operation_type[HOST_MAX_NUM] = // 0 for read; 1 for write; 2 for nothing
{
   OPER_TYPE_NUM,
   OPER_TYPE_NUM,
   OPER_TYPE_NUM,
   OPER_TYPE_NUM,
};


struct dma_addr msdc_latest_dma_address[MAX_BD_PER_GPD];

static int msdc_rsp[] = {
    0,  /* RESP_NONE */
    1,  /* RESP_R1 */
    2,  /* RESP_R2 */
    3,  /* RESP_R3 */
    4,  /* RESP_R4 */
    1,  /* RESP_R5 */
    1,  /* RESP_R6 */
    1,  /* RESP_R7 */
    7,  /* RESP_R1b */
};

/* For Inhanced DMA */
#define msdc_init_gpd_ex(gpd,extlen,cmd,arg,blknum) \
    do { \
        ((gpd_t*)gpd)->extlen = extlen; \
        ((gpd_t*)gpd)->cmd    = cmd; \
        ((gpd_t*)gpd)->arg    = arg; \
        ((gpd_t*)gpd)->blknum = blknum; \
    }while(0)

#define msdc_init_bd(bd, blkpad, dwpad, dptr, dlen) \
    do { \
        MSDC_ASSERT(dlen < 0x10000); \
        ((bd_t*)bd)->blkpad = blkpad; \
        ((bd_t*)bd)->dwpad  = dwpad; \
        ((bd_t*)bd)->ptr    = (void*)dptr; \
        ((bd_t*)bd)->buflen = dlen; \
    }while(0)

#define msdc_txfifocnt()   ((sdr_read32(MSDC_FIFOCS) & MSDC_FIFOCS_TXCNT) >> 16)
#define msdc_rxfifocnt()   ((sdr_read32(MSDC_FIFOCS) & MSDC_FIFOCS_RXCNT) >> 0)
#define msdc_fifo_write32(v)   sdr_write32(MSDC_TXDATA, (v))
#define msdc_fifo_write8(v)    sdr_write8(MSDC_TXDATA, (v))
#define msdc_fifo_read32()   sdr_read32(MSDC_RXDATA)
#define msdc_fifo_read8()    sdr_read8(MSDC_RXDATA)

#define msdc_dma_on()        sdr_clr_bits(MSDC_CFG, MSDC_CFG_PIO)
#define msdc_dma_off()       sdr_set_bits(MSDC_CFG, MSDC_CFG_PIO)
#define msdc_dma_status()    ((sdr_read32(MSDC_CFG) & MSDC_CFG_PIO) >> 3)
/*
bit31~24: RDSEL (use 6bits)
bit23~20: TDSEL
bit19/18/17: IES/SMT/SR
bit16
bit10~8: PUPD/R1/R0
BIT2~0: E8/E4/E2
*/
u32 msdc_dump_padctl0(struct msdc_host *host)
{
	u32 reg = 0;
#ifndef FPGA_PLATFORM
	u32 id=host->id;
	u32 tmp = 0;
	u32 gpiobase = host->gpiobase;

	MSDC_ASSERT(id < HOST_MAX_NUM);

	switch(id){
		case 0:
			sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_RDSEL(MSDC0), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_TDSEL(MSDC0), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_IES(MSDC0), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_SMT(MSDC0), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_R0R1PUPD, tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_SR(MSDC0), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		case 1:
			sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_RDSEL(MSDC1), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_TDSEL(MSDC1), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_IES(MSDC1), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_SMT(MSDC1), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_R0R1PUPD, tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_SR(MSDC1), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		case 2:
			sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_RDSEL(MSDC2), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_TDSEL(MSDC2), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_IES(MSDC2), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_SMT(MSDC2), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_R0R1PUPD, tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_SR(MSDC2), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		case 3:
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_RDSEL(MSDC3), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_TDSEL(MSDC3), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_IES(MSDC3), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_SMT(MSDC3), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_R0R1PUPD, tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_SR(MSDC3), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		default:
			break;
	}
#endif /* FPGA_PLATFORM */
	return reg;
}
//EXPORT_SYMBOL(msdc_dump_padctl0);

u32 msdc_dump_padctl1(struct msdc_host *host)
{
		u32 reg = 0;
#ifndef FPGA_PLATFORM
		u32 id=host->id;
		u32 tmp = 0;
		u32 gpiobase = host->gpiobase;

		MSDC_ASSERT(id < HOST_MAX_NUM);
		switch(id){
			case 0:
				sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_RDSEL(MSDC0), tmp);
				reg |= tmp << 24;
				sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_TDSEL(MSDC0), tmp);
				reg |= tmp << 20;
				sdr_get_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_IES(MSDC0), tmp);
				reg |= tmp << 19;
				sdr_get_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_SMT(MSDC0), tmp);
				reg |= tmp << 18;
				sdr_get_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_R0R1PUPD, tmp);
				reg |= tmp << 15;
				sdr_get_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_SR(MSDC0), tmp);
				reg |= tmp << 8;
				sdr_get_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_E8E4E2, tmp);
				reg |= tmp << 0;
				break;
			case 1:
				sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_RDSEL(MSDC1), tmp);
				reg |= tmp << 24;
				sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_TDSEL(MSDC1), tmp);
				reg |= tmp << 20;
				sdr_get_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_IES(MSDC1), tmp);
				reg |= tmp << 19;
				sdr_get_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_SMT(MSDC1), tmp);
				reg |= tmp << 18;
				sdr_get_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_R0R1PUPD, tmp);
				reg |= tmp << 15;
				sdr_get_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_SR(MSDC1), tmp);
				reg |= tmp << 8;
				sdr_get_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_E8E4E2, tmp);
				reg |= tmp << 0;
				break;
			case 2:
				sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_RDSEL(MSDC2), tmp);
				reg |= tmp << 24;
				sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_TDSEL(MSDC2), tmp);
				reg |= tmp << 20;
				sdr_get_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_IES(MSDC2), tmp);
				reg |= tmp << 19;
				sdr_get_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_SMT(MSDC2), tmp);
				reg |= tmp << 18;
				sdr_get_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_R0R1PUPD, tmp);
				reg |= tmp << 15;
				sdr_get_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_SR(MSDC2), tmp);
				reg |= tmp << 8;
				sdr_get_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_E8E4E2, tmp);
				reg |= tmp << 0;
				break;
			case 3:
				sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_RDSEL(MSDC3), tmp);
				reg |= tmp << 24;
				sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_TDSEL(MSDC3), tmp);
				reg |= tmp << 20;
				sdr_get_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_IES(MSDC3), tmp);
				reg |= tmp << 19;
				sdr_get_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_SMT(MSDC3), tmp);
				reg |= tmp << 18;
				sdr_get_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_R0R1PUPD, tmp);
				reg |= tmp << 15;
				sdr_get_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_SR(MSDC3), tmp);
				reg |= tmp << 8;
				sdr_get_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_E8E4E2, tmp);
				reg |= tmp << 0;
				break;
			default:
				break;
		}
#endif /* FPGA_PLATFORM */
	return reg;
}
//EXPORT_SYMBOL(msdc_dump_padctl1);

u32 msdc_dump_padctl2(struct msdc_host *host)
{
	u32 reg = 0;
#ifndef FPGA_PLATFORM
	u32 id=host->id;
	u32 tmp = 0;
	u32 gpiobase = host->gpiobase;

	MSDC_ASSERT(id < HOST_MAX_NUM);
	switch(id){
		case 0:
			sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_RDSEL(MSDC0), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_TDSEL(MSDC0), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC0, 2), MSDC_DAT_IES(MSDC0), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0,DAT0), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_R0R1PUPD(DAT0), tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC0, 2), MSDC_DAT_SR(MSDC0), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC0, 2), BIT_MSDC_DAT_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		case 1:
			sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_RDSEL(MSDC1), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_TDSEL(MSDC1), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC1, 2), MSDC_DAT_IES(MSDC1), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1,DAT0), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_R0R1PUPD(DAT0), tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC1, 2), MSDC_DAT_SR(MSDC1), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC1, 2), BIT_MSDC_DAT_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		case 2:
			sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_RDSEL(MSDC2), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_TDSEL(MSDC2), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC2, 2), MSDC_DAT_IES(MSDC2), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2,DAT0), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_R0R1PUPD(DAT0), tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC2, 2), MSDC_DAT_SR(MSDC2), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC2, 2), BIT_MSDC_DAT_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		case 3:
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_RDSEL(MSDC3), tmp);
			reg |= tmp << 24;
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_TDSEL(MSDC3), tmp);
			reg |= tmp << 20;
			sdr_get_field(MSDC_CTRL(MSDC3, 2), MSDC_DAT_IES(MSDC3), tmp);
			reg |= tmp << 19;
			sdr_get_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3,DAT0), tmp);
			reg |= tmp << 18;
			sdr_get_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_R0R1PUPD(DAT0), tmp);
			reg |= tmp << 15;
			sdr_get_field(MSDC_CTRL(MSDC3, 2), MSDC_DAT_SR(MSDC3), tmp);
			reg |= tmp << 8;
			sdr_get_field(MSDC_CTRL(MSDC3, 2), BIT_MSDC_DAT_E8E4E2, tmp);
			reg |= tmp << 0;
			break;
		default:
			break;
	}
#endif /* FPGA_PLATFORM */

	return reg;

}
//EXPORT_SYMBOL(msdc_dump_padctl2);

void msdc_dump_register(struct msdc_host *host)
{
const u32 hclk[] =  { 26,273,182,78, 0 };
    u32 base = host->base;
	u32 hclksrc=MSDC_DONOTCARE_HCLK, clksrc;

#ifndef FPGA_PLATFORM
#ifdef ___MSDC_DEBUG___
		u32 gpiobase = host->gpiobase;
		u32 u4mode, u4rdsel,u4tdsel,u4smt, u4ies, u4sr, u4rx, u4tx;
#endif /* ___MSDC_DEBUG___*/
#endif /* FPGA_PLATFORM */
	MSDC_ASSERT(host);
    if ( host->id == 3) {
		sdr_get_field(TOPCKGEN_CTRL(CLKCFG6) ,MSDC_CKGENHCLK_SEL(MSDC3,CLKCFG6), hclksrc);

		sdr_get_field(TOPCKGEN_CTRL(CLKCFG14), MSDC_CKGEN_SEL(MSDC3,CLKCFG14), clksrc);
	}
	else if ( host->id == 2) {
	   sdr_get_field(TOPCKGEN_CTRL(CLKCFG3), MSDC_CKGEN_SEL(MSDC2,CLKCFG3), clksrc);
	}
	else if ( host->id == 1) {
	   sdr_get_field(TOPCKGEN_CTRL(CLKCFG3), MSDC_CKGEN_SEL(MSDC1,CLKCFG3), clksrc);
	}
	else {
	   sdr_get_field(TOPCKGEN_CTRL(CLKCFG2), MSDC_CKGEN_SEL(MSDC0,CLKCFG2), clksrc);
	}

    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] MSDCPLL_CON0(0x121) = 0x%x\n", host->id, APMIXEDSYS_CTRL(MSDCPLL_CON0),     sdr_read32(APMIXEDSYS_CTRL(MSDCPLL_CON0)));
    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] MSDCPLL_PWR_CON0    = 0x%x\n", host->id, APMIXEDSYS_CTRL(MSDCPLL_PWR_CON0), sdr_read32(APMIXEDSYS_CTRL(MSDCPLL_PWR_CON0)));

    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] TOPCKGEN_CLK_CFG2   = 0x%x\n", host->id, TOPCKGEN_CTRL(CLKCFG2),  sdr_read32(TOPCKGEN_CTRL(CLKCFG2)));
    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] TOPCKGEN_CLK_CFG3   = 0x%x\n", host->id, TOPCKGEN_CTRL(CLKCFG3),  sdr_read32(TOPCKGEN_CTRL(CLKCFG3)));
    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] TOPCKGEN_CLK_CFG6   = 0x%x\n", host->id, TOPCKGEN_CTRL(CLKCFG6),  sdr_read32(TOPCKGEN_CTRL(CLKCFG6)));
    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] TOPCKGEN_CLK_CFG14  = 0x%x\n", host->id, TOPCKGEN_CTRL(CLKCFG14), sdr_read32(TOPCKGEN_CTRL(CLKCFG14)));

    if(hclksrc==MSDC_DONOTCARE_HCLK) {
      MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] clksrc %uMHz:%u\n", host->id, host->hclk/1000000, clksrc);
    }
	else {
		MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] clksrc %uMHz:%u, hclksrc %uMHz:%u\n", host->id, host->hclk/1000000, clksrc, hclk[hclksrc], hclksrc);
	}

    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] PERI_GLOBALCON_PDN0_STA    = 0x%x\n", host->id, PERICFG_CTRL(PERI_GLOBALCON_PDN0_STA),    sdr_read32(PERICFG_CTRL(PERI_GLOBALCON_PDN0_STA)));
    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] PERI_GLOBALCON_PDN_MD1_STA = 0x%x\n", host->id, PERICFG_CTRL(PERI_GLOBALCON_PDN_MD1_STA), sdr_read32(PERICFG_CTRL(PERI_GLOBALCON_PDN_MD1_STA)));
    MSDC_TRC_PRINT(MSDC_INIT,"[SD%d] Reg[%x] PERI_GLOBALCON_PDN_MD2_STA = 0x%x\n", host->id, PERICFG_CTRL(PERI_GLOBALCON_PDN_MD2_STA), sdr_read32(PERICFG_CTRL(PERI_GLOBALCON_PDN_MD2_STA)));

    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 00] MSDC_CFG              = 0x%.8x\n", sdr_read32(MSDC_CFG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 04] MSDC_IOCON            = 0x%.8x\n", sdr_read32(MSDC_IOCON));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 08] MSDC_PS               = 0x%.8x\n", sdr_read32(MSDC_PS));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 0C] MSDC_INT              = 0x%.8x\n", sdr_read32(MSDC_INT));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 10] MSDC_INTEN            = 0x%.8x\n", sdr_read32(MSDC_INTEN));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 14] MSDC_FIFOCS           = 0x%.8x\n", sdr_read32(MSDC_FIFOCS));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 18] MSDC_TXDATA           = not read\n");
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 1C] MSDC_RXDATA           = not read\n");
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 30] SDC_CFG               = 0x%.8x\n", sdr_read32(SDC_CFG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 34] SDC_CMD               = 0x%.8x\n", sdr_read32(SDC_CMD));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 38] SDC_ARG               = 0x%.8x\n", sdr_read32(SDC_ARG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 3C] SDC_STS               = 0x%.8x\n", sdr_read32(SDC_STS));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 40] SDC_RESP0             = 0x%.8x\n", sdr_read32(SDC_RESP0));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 44] SDC_RESP1             = 0x%.8x\n", sdr_read32(SDC_RESP1));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 48] SDC_RESP2             = 0x%.8x\n", sdr_read32(SDC_RESP2));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 4C] SDC_RESP3             = 0x%.8x\n", sdr_read32(SDC_RESP3));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 50] SDC_BLK_NUM           = 0x%.8x\n", sdr_read32(SDC_BLK_NUM));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 54] SDC_VOL_CHG           = 0x%.8x\n", sdr_read32(SDC_VOL_CHG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 58] SDC_CSTS              = 0x%.8x\n", sdr_read32(SDC_CSTS));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 5C] SDC_CSTS_EN           = 0x%.8x\n", sdr_read32(SDC_CSTS_EN));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 60] SDC_DCRC_STS          = 0x%.8x\n", sdr_read32(SDC_DCRC_STS));

	if((host->id == 0)||(host->id == 3)){
       MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 70] EMMC_CFG0             = 0x%.8x\n", sdr_read32(EMMC_CFG0));
       MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 74] EMMC_CFG1             = 0x%.8x\n", sdr_read32(EMMC_CFG1));
       MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 78] EMMC_STS              = 0x%.8x\n", sdr_read32(EMMC_STS));
       MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 7C] EMMC_IOCON            = 0x%.8x\n", sdr_read32(EMMC_IOCON));
	}

    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 80] SDC_ACMD_RESP         = 0x%.8x\n", sdr_read32(SDC_ACMD_RESP));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 84] SDC_ACMD19_TRG        = 0x%.8x\n", sdr_read32(SDC_ACMD19_TRG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 88] SDC_ACMD19_STS        = 0x%.8x\n", sdr_read32(SDC_ACMD19_STS));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 8C]*MSDC_DMA_HIGH4BIT     = 0x%.8x\n", sdr_read32(MSDC_DMA_HIGH4BIT)); /* new register @mt8590 */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 90] MSDC_DMA_SA           = 0x%.8x\n", sdr_read32(MSDC_DMA_SA));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 94] MSDC_DMA_CA           = 0x%.8x\n", sdr_read32(MSDC_DMA_CA));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 98] MSDC_DMA_CTRL         = 0x%.8x\n", sdr_read32(MSDC_DMA_CTRL));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ 9C] MSDC_DMA_CFG          = 0x%.8x\n", sdr_read32(MSDC_DMA_CFG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ A0] MSDC_DBG_SEL          = 0x%.8x\n", sdr_read32(MSDC_DBG_SEL));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ A4] SW_DBG_OUT            = 0x%.8x\n", sdr_read32(MSDC_DBG_OUT));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ A8] MSDC_DMA_LEN          = 0x%.8x\n", sdr_read32(MSDC_DMA_LEN));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ B0] MSDC_PATCH_BIT0       = 0x%.8x\n", sdr_read32(MSDC_PATCH_BIT0));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ B4] MSDC_PATCH_BIT1       = 0x%.8x\n", sdr_read32(MSDC_PATCH_BIT1));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ B8]*MSDC_PATCH_BIT2       = 0x%.8x\n", sdr_read32(MSDC_PATCH_BIT2)); /* new register @mt8590 */


	/* Only for SD/SDIO Controller 6 registers below */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ C0]*DAT0_TUNE_CRC         = 0x%.8x\n", sdr_read32(DAT0_TUNE_CRC)); /* new register @mt8590 */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ C4]*DAT1_TUNE_CRC         = 0x%.8x\n", sdr_read32(DAT1_TUNE_CRC)); /* new register @mt8590 */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ C8]*DAT2_TUNE_CRC         = 0x%.8x\n", sdr_read32(DAT2_TUNE_CRC)); /* new register @mt8590 */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ CC]*DAT3_TUNE_CRC         = 0x%.8x\n", sdr_read32(DAT3_TUNE_CRC)); /* new register @mt8590 */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ D0]*CMD_TUNE_CRC          = 0x%.8x\n", sdr_read32(CMD_TUNE_CRC)); /* new register @mt8590 */
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ D4]*SDIO_TUNE_WIND        = 0x%.8x\n", sdr_read32(SDIO_TUNE_WIND)); /* new register @mt8590 */

    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ F0] MSDC_PAD_TUNE0	     = 0x%.8x\n", sdr_read32(MSDC_PAD_TUNE0));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ F4]*MSDC_PAD_TUNE1	     = 0x%.8x\n", sdr_read32(MSDC_PAD_TUNE1));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ F8] MSDC_DAT_RDDLY0	     = 0x%.8x\n", sdr_read32(MSDC_DAT_RDDLY0));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[ FC] MSDC_DAT_RDDLY1	     = 0x%.8x\n", sdr_read32(MSDC_DAT_RDDLY1));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[100]*MSDC_DAT_RDDLY2	     = 0x%.8x\n", sdr_read32(MSDC_DAT_RDDLY2));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[104]*MSDC_DAT_RDDLY3	     = 0x%.8x\n", sdr_read32(MSDC_DAT_RDDLY3));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[110] MSDC_HW_DBG	         = 0x%.8x\n", sdr_read32(MSDC_HW_DBG));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[114] MSDC_VERSION	         = 0x%.8x\n", sdr_read32(MSDC_VERSION));
    MSDC_TRC_PRINT(MSDC_INIT,"Reg[118] MSDC_ECO_VER  	     = 0x%.8x\n", sdr_read32(MSDC_ECO_VER));

    if(host->id == 3){
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[180] EMMC50_PAD_CTL0	     = 0x%.8x\n", sdr_read32(EMMC50_PAD_CTL0));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[184] EMMC50_PAD_DS_CTL0	 = 0x%.8x\n", sdr_read32(EMMC50_PAD_DS_CTL0));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[188] EMMC50_PAD_DS_TUNE	 = 0x%.8x\n", sdr_read32(EMMC50_PAD_DS_TUNE));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[18C] EMMC50_PAD_CMD_TUNE   = 0x%.8x\n", sdr_read32(EMMC50_PAD_CMD_TUNE));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[190] EMMC50_PAD_DAT01_TUNE = 0x%.8x\n", sdr_read32(EMMC50_PAD_DAT01_TUNE));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[194] EMMC50_PAD_DAT23_TUNE = 0x%.8x\n", sdr_read32(EMMC50_PAD_DAT23_TUNE));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[198] EMMC50_PAD_DAT45_TUNE = 0x%.8x\n", sdr_read32(EMMC50_PAD_DAT45_TUNE));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[19C] EMMC50_PAD_DAT67_TUNE = 0x%.8x\n", sdr_read32(EMMC50_PAD_DAT67_TUNE));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[204] EMMC51_CFG0	         = 0x%.8x\n", sdr_read32(EMMC51_CFG0));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[208] EMMC50_CFG0	         = 0x%.8x\n", sdr_read32(EMMC50_CFG0));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[20C] EMMC50_CFG1	         = 0x%.8x\n", sdr_read32(EMMC50_CFG1));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[21C] EMMC50_CFG2	         = 0x%.8x\n", sdr_read32(EMMC50_CFG2));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[220] EMMC50_CFG3	         = 0x%.8x\n", sdr_read32(EMMC50_CFG3));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[224] EMMC50_CFG4	         = 0x%.8x\n", sdr_read32(EMMC50_CFG4));
	    MSDC_TRC_PRINT(MSDC_INIT,"Reg[228] EMMC50_BLOCK_LENGTH   = 0x%.8x\n", sdr_read32(EMMC50_BLOCK_LENGTH));
    }

    /* dump gpio register */
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C10] MSDC0_CTRL0_CLK        = 0x%.8x", sdr_read32(0xF0005000 + 0xC00));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C20] MSDC0_CTRL1_CMD        = 0x%.8x", sdr_read32(0xF0005000 + 0xC10));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C30] MSDC0_CTRL2_DAT        = 0x%.8x", sdr_read32(0xF0005000 + 0xC20));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C40] MSDC0_CTRL3_PAD        = 0x%.8x", sdr_read32(0xF0005000 + 0xC30));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C50] MSDC1_CTRL0_CLK        = 0x%.8x", sdr_read32(0xF0005000 + 0xC40));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C60] MSDC1_CTRL1_CMD        = 0x%.8x", sdr_read32(0xF0005000 + 0xC50));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C70] MSDC1_CTRL2_DAT        = 0x%.8x", sdr_read32(0xF0005000 + 0xC60));
    MSDC_TRC_PRINT(MSDC_INIT,"Rg[C80] MSDC1_CTRL3_PAD        = 0x%.8x", sdr_read32(0xF0005000 + 0xC70));

#ifndef FPGA_PLATFORM
#ifdef ___MSDC_DEBUG___
		if(host->id == 0){
#ifdef CFG_DEV_MSDC0
			sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_RDSEL(MSDC0),	u4rdsel);
			sdr_get_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_TDSEL(MSDC0),	u4tdsel);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%u Pad RDSEL(%u) TDSEL(%u)\r\n", host->id, u4rdsel,u4tdsel);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CLK(MSDC0)), BIT_MODE_GPIOMASK(PIN4_CLK(MSDC0)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_SR(MSDC0),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_IES(MSDC0),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_SMT(MSDC0),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCLK :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)	\r\n",\
												host->id, PIN4_CLK(MSDC0), u4mode,u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CMD(MSDC0)), BIT_MODE_GPIOMASK(PIN4_CMD(MSDC0)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_SR(MSDC0),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_IES(MSDC0),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_SMT(MSDC0),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCMD :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
												host->id, PIN4_CMD(MSDC0), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(MSDC_CTRL(MSDC0, 2), MSDC_DAT_SR(MSDC0),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC0, 2), BIT_MSDC_DAT_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC0, 2), MSDC_DAT_IES(MSDC0),   u4ies);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT0)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT0)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0, DAT0),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT0_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT0:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT0), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT1)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT1)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0, DAT1),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT1_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT1:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT1), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT2)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT2)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0, DAT2),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT2_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT2:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT2), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT3)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0, DAT3),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT3_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT3:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT4)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT4)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0, DAT4),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT4_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT4:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT4), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT5)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT5)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0, DAT5),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT5_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT5:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT5), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT6)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT6)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0, DAT6),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT6_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT6:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT6), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC0,DAT7)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC0,DAT7)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0, DAT7),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT7_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT7:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC0, DAT7), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);
#endif
		}
		else if(host->id == 1){
#ifdef CFG_DEV_MSDC1
			sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_RDSEL(MSDC1),	u4rdsel);
			sdr_get_field(MSDC_CTRL(MSDC1, 5), MSDC_PAD_TDSEL(MSDC1),	u4tdsel);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%u Pad RDSEL(%u) TDSEL(%u) \r\n", host->id, u4rdsel,u4tdsel);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CLK(MSDC1)), BIT_MODE_GPIOMASK(PIN4_CLK(MSDC1)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_SR(MSDC1),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_IES(MSDC1),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_SMT(MSDC1),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCLK :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_CLK(MSDC1), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CMD(MSDC1)), BIT_MODE_GPIOMASK(PIN4_CMD(MSDC1)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_SR(MSDC1),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_IES(MSDC1),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_SMT(MSDC1),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCMD :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_CMD(MSDC1), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(MSDC_CTRL(MSDC1, 2), MSDC_DAT_SR(MSDC1),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC1, 2), BIT_MSDC_DAT_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC1, 2), MSDC_DAT_IES(MSDC1),   u4ies);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC1,DAT0)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC1,DAT0)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1, DAT0),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT0_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT0:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC1, DAT0), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC1,DAT1)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC1,DAT1)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1, DAT1),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT1_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT1:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC1, DAT1), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC1,DAT2)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC1,DAT2)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1, DAT2),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT2_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT2:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC1, DAT2), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC1,DAT3)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC1,DAT3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1, DAT3),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT3_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT3:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC1, DAT3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);
#endif
		}
		else if(host->id == 2){
#ifdef CFG_DEV_MSDC2
			sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_RDSEL(MSDC2),	u4rdsel);
			sdr_get_field(MSDC_CTRL(MSDC2, 5), MSDC_PAD_TDSEL(MSDC2),	u4tdsel);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%u Pad RDSEL(%u) TDSEL(%u) \r\n", host->id, u4rdsel,u4tdsel);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CLK(MSDC2)), BIT_MODE_GPIOMASK(PIN4_CLK(MSDC2)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_SR(MSDC2),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_IES(MSDC2),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_SMT(MSDC2),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCLK :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_CLK(MSDC2), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CMD(MSDC2)), BIT_MODE_GPIOMASK(PIN4_CMD(MSDC2)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_SR(MSDC2),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_IES(MSDC2),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_SMT(MSDC2),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCMD :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_CMD(MSDC2), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(MSDC_CTRL(MSDC2, 2), MSDC_DAT_SR(MSDC2),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC2, 2), BIT_MSDC_DAT_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC2, 2), MSDC_DAT_IES(MSDC2),   u4ies);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC2,DAT0)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC2,DAT0)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2, DAT0),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT0_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT0:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC2, DAT0), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC2,DAT1)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC2,DAT1)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2, DAT1),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT1_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT1:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC2, DAT1), u4mode,u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC2,DAT2)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC2,DAT2)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2, DAT2),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT2_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT2:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC2, DAT2), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC2,DAT3)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC2,DAT3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2, DAT3),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT3_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT3:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC2, DAT3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);
#endif
		}
        else if(host->id == 3){
#ifdef CFG_DEV_MSDC3
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_RDSEL(MSDC3),	u4rdsel);
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_PAD_TDSEL(MSDC3),	u4tdsel);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%u Pad RDSEL(%u) TDSEL(%u) \r\n", host->id, u4rdsel,u4tdsel);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CLK(MSDC3)), BIT_MODE_GPIOMASK(PIN4_CLK(MSDC3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_SR(MSDC3),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_IES(MSDC3),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_SMT(MSDC3),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCLK :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_CLK(MSDC3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_CMD(MSDC3)), BIT_MODE_GPIOMASK(PIN4_CMD(MSDC3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_SR(MSDC3),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_IES(MSDC3),   u4ies);
			sdr_get_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_SMT(MSDC3),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uCMD :GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_CMD(MSDC3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(MSDC_CTRL(MSDC3, 2), MSDC_DAT_SR(MSDC3),    u4sr);
			sdr_get_field(MSDC_CTRL(MSDC3, 2), BIT_MSDC_DAT_E8E4E2,   u4tx);
			sdr_get_field(MSDC_CTRL(MSDC3, 2), MSDC_DAT_IES(MSDC3),   u4ies);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT0)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT0)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3, DAT0),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT0_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT0:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT0), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT1)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT1)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3, DAT1),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT1_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT1:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT1), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT2)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT2)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3, DAT2),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT2_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT2:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT2), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT3)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3, DAT3),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT3_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT3:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT4)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT4)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3, DAT4),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT4_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT4:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT4), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT5)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT5)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3, DAT5),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT5_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT5:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT5), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT6)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT6)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3, DAT6),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT6_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT6:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT6), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DAT(MSDC3,DAT7)), BIT_MODE_GPIOMASK(PIN4_DAT(MSDC3,DAT7)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3, DAT7),u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT7_R0R1PUPD,u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDAT7:GPIO%03u:%u: SR(%u) TX(%u), IES(%u) SMT(%u) RX(%u)\r\n",\
											host->id, PIN4_DAT(MSDC3, DAT7), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);

			sdr_get_field(GPIO_MODE_PIN2REG(PIN4_DSL(MSDC3)), BIT_MODE_GPIOMASK(PIN4_DSL(MSDC3)), u4mode);
			sdr_get_field(MSDC_CTRL(MSDC3, 6), MSDC_DSL_SMT(MSDC3),   u4smt);
			sdr_get_field(MSDC_CTRL(MSDC3, 6), BIT_MSDC_DSL_R0R1PUPD, u4rx);
			MSDC_TRC_PRINT(MSDC_INIT,"MSDC%uDSL :GPIO%03u:%u: SMT(%u) RX(%u)\r\n",\
											host->id,PIN4_DSL(MSDC3), u4mode, u4sr, u4tx, u4ies, u4smt, u4rx);
#endif
		}
#endif /* ___MSDC_DEBUG___*/
#endif /* FPGA_PLATFORM */

}


#if 1
static void msdc_debug_reg(struct msdc_host *host)
{
    u32 base = host->base;
    u32 i;

    for (i=0; i < 26; i++) {
        sdr_write32(base + 0xA0, i);
        MSDC_TRC_PRINT(MSDC_HREG,"SW_DBG_SEL: write reg[%x] to 0x%x", base + 0xA0, i);
        MSDC_TRC_PRINT(MSDC_HREG,"SW_DBG_OUT: read  reg[%x] to 0x%x", base + 0xA4, sdr_read32(base + 0xA4));
    }

    sdr_write32(base + 0xA0, 0);
}
#endif

/*
 * for AHB read / write debug
 * return DMA status.
 */
int msdc_get_dma_status(u32 host_id)
{
   int result = -1;
   MSDC_ASSERT(host_id < HOST_MAX_NUM);

    if(msdc_latest_transfer_mode[host_id] == TRAN_MOD_DMA)
    {
        switch(msdc_latest_operation_type[host_id])
        {
            case OPER_TYPE_READ:
                result = 1; // DMA read
                break;
            case OPER_TYPE_WRITE:
                result = 2; // DMA write
                break;
            default:
                break;
        }
    }else if(msdc_latest_transfer_mode[host_id] == TRAN_MOD_PIO){
        result = 0; // PIO mode
    }

    return result;
}
EXPORT_SYMBOL(msdc_get_dma_status);

struct dma_addr* msdc_get_dma_address(u32 host_id)
{
   bd_t* bd;
   int i = 0;
   int mode = -1;
   struct msdc_host *host;
   u32 base;

   MSDC_ASSERT(host_id < HOST_MAX_NUM);
   MSDC_ASSERT(mtk_msdc_host[host_id]) ;


   host = mtk_msdc_host[host_id];
   base = host->base;
   //spin_lock(&host->lock);
	sdr_get_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_MODE, mode);
	if(mode == 1){
	   printk(KERN_CRIT "Desc.DMA\n");
	   bd = host->dma.bd;
	   i = 0;

	   while(i < MAX_BD_PER_GPD) {
	       msdc_latest_dma_address[i].start_address = (u32)bd[i].ptr;
	       msdc_latest_dma_address[i].size = bd[i].buflen;
	       msdc_latest_dma_address[i].end = bd[i].eol;

		   if (i>0) {
	          msdc_latest_dma_address[i-1].next = &msdc_latest_dma_address[i];
	       }

	       if(bd[i].eol){
	          break;
	       }

	       i++;
	   }
	}
	else if ( mode == 0) {
		printk(KERN_CRIT "Basic DMA\n");
		msdc_latest_dma_address[i].start_address = sdr_read32(MSDC_DMA_SA);
		msdc_latest_dma_address[i].size = sdr_read32(MSDC_DMA_LEN);
		msdc_latest_dma_address[i].end = 1;
	}

   //spin_unlock(&host->lock);

   return msdc_latest_dma_address;

}
EXPORT_SYMBOL(msdc_get_dma_address);

static void msdc_dump_clock_sts(struct msdc_host* host)
{
    //MSDC_TRC_PRINT(MSDC_HREG,"MSDC pll status: Reg[0xF00071C0] = 0x%.8x\r\n", sdr_read32(0xF00071C0));

#ifndef FPGA_PLATFORM
    //freq_meter(0xf, 0);
    //MSDC_TRC_PRINT(MSDC_HREG,"clock select reg[%x] = 0x%.8x",  MSDC_CLKSRC_REG, sdr_read32(MSDC_CLKSRC_REG));
    MSDC_TRC_PRINT(MSDC_HREG,"clock gate status reg[F0003018] = 0x%.8x", sdr_read32(0xF0003018));
    //MSDC_TRC_PRINT(MSDC_HREG,"clock mgr.clock_state[0] = 0x%x",clk_mgr.clock_state[0]);
#endif
}
static void msdc_dump_info(u32 id)
{
    struct msdc_host *host = mtk_msdc_host[id];
    u32 base;
    u32 temp;

    MSDC_ASSERT(id < HOST_MAX_NUM);
    host = mtk_msdc_host[id];
    MSDC_ASSERT(host);

    base = host->base;

    // 1: dump msdc hw register
    msdc_dump_register(host);
    MSDC_TRC_PRINT(MSDC_HREG,"latest_INT_status<0x%.8x>",latest_int_status[id]);
    // 2: check msdc clock gate and clock source
    msdc_dump_clock_sts(host);

	// 3: For designer
	msdc_debug_reg(host);

    // 4: check the register read_write
    temp = sdr_read32(base + 0xB0);
    MSDC_TRC_PRINT(MSDC_HREG,"patch reg[%x] = 0x%.8x", (base + 0xB0), temp);

    temp = (~temp);
    sdr_write32(base + 0xB0, temp);
    temp = sdr_read32(base + 0xB0);
    MSDC_TRC_PRINT(MSDC_HREG,"patch reg[%x] = 0x%.8x second time", (base + 0xB0), temp);

    temp = (~temp);
    sdr_write32(base + 0xB0, temp);
    temp = sdr_read32(base + 0xB0);
    MSDC_TRC_PRINT(MSDC_HREG,"patch reg[%x] = 0x%.8x Third time", (base + 0xB0), temp);

    //sd_debug_zone[id] = 0x3ff;
}

#define msdc_retry(expr, retry, cnt,id) \
    do { \
        int backup = cnt; \
        while (retry) { \
            if (!(expr)) break; \
            if (cnt-- == 0) { \
                retry--; mdelay(1); cnt = backup; \
            } \
        } \
        if (retry == 0) { \
          msdc_dump_info(id); \
        } \
        WARN_ON(retry == 0); \
    } while(0)

#define msdc_reset(id) \
    do { \
        int retry = 3, cnt = 1000; \
        sdr_set_bits(MSDC_CFG, MSDC_CFG_RST); \
        mb(); \
        msdc_retry(sdr_read32(MSDC_CFG) & MSDC_CFG_RST, retry, cnt,id); \
    } while(0)

#define msdc_clr_int() \
    do { \
        volatile u32 val = sdr_read32(MSDC_INT); \
        sdr_write32(MSDC_INT, val); \
    } while(0)

#define msdc_clr_fifo(id) \
    do { \
        int retry = 3, cnt = 1000; \
        sdr_set_bits(MSDC_FIFOCS, MSDC_FIFOCS_CLR); \
        msdc_retry(sdr_read32(MSDC_FIFOCS) & MSDC_FIFOCS_CLR, retry, cnt,id); \
    } while(0)

#define msdc_reset_hw(id) \
	do { \
		msdc_reset(id); \
		msdc_clr_fifo(id); \
		msdc_clr_int(); \
	} while(0)

static int msdc_clk_stable(struct msdc_host *host,u32 mode, u32 div, u32 hs400_src)
{
	u32 base = host->base;
	int loop = 10000; /* 1us * 10000 = 10ms */
	sdr_set_field(MSDC_CFG, MSDC_CFG_CKMOD_HS400 |MSDC_CFG_CKMOD|MSDC_CFG_CKDIV,
			(hs400_src << 14)|(mode << 12)|div);

	while(!(sdr_read32(MSDC_CFG) & MSDC_CFG_CKSTB) && loop-- > 0)
		udelay(1);

	if(loop >= 0) {
		/* ok stable */
		return 0;
	}
	else {
		/* error not stable */
		printk(KERN_ERR "msdc%d on clock failed\n",host->id);
		msdc_dump_info(host->id);
		return -EIO;
	}
}

#define msdc_irq_save(val) \
    do { \
        val = sdr_read32(MSDC_INTEN); \
        sdr_clr_bits(MSDC_INTEN, val); \
    } while(0)

#define msdc_irq_restore(val) \
    do { \
        sdr_set_bits(MSDC_INTEN, val); \
    } while(0)

/* clock source for host: global */
//static u32 hclks[] = {26000000, 197000000, 208000000, 0};
// 50M -> 26/4 = 6.25 MHz
#ifdef FPGA_PLATFORM
static u32 hclks[] = {12000001, 12000000, 12000000, 0};
#else
static u32 hclks[] = {200000000, 400000000, 800000000, 0};
static u32 hclks_msdc50[] = { 26000000, 400000000, 182000000, 136000000, 156000000, 200000000, 100000000, 50000000};
#endif
/* VMCH is for T-card main power.
 * VMC for T-card when no emmc, for eMMC when has emmc.
 * VGP for T-card when has emmc.
 */
u32 g_msdc0_io  = 0;
u32 g_msdc0_flash = 0;
u32 g_msdc1_io  = 0;
u32 g_msdc1_flash  = 0;
u32 g_msdc2_io = 0;
u32 g_msdc2_flash  = 0;
u32 g_msdc3_io  = 0;
u32 g_msdc3_flash  = 0;
u32 g_msdc4_io  = 0;
u32 g_msdc4_flash  = 0;

/* set start bit of data sampling */
void msdc_set_startbit(struct msdc_host *host, u8 start_bit)
{
    u32 base = host->base;

    /* set start bit */
    sdr_set_field(MSDC_CFG, MSDC_CFG_START_BIT, start_bit);
    //ERR_MSG("finished, start_bit=%d\n", start_bit);
}

/* set the edge of data sampling */
void msdc_set_smpl(struct msdc_host *host, u8 HS400, u8 mode, u8 type, u8* edge)
{
    u32 base = host->base;
    int i=0;

    switch(type)
    {
        case TYPE_CMD_RESP_EDGE:
            if(HS400){
                // eMMC5.0 only output resp at CLK pin, so no need to select DS pin
                sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_PADCMD_LATCHCK, 0); //latch cmd resp at CLK pin
                sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_CMDRSP_SEL, 0);//latch cmd resp at CLK pin
            }

            if(mode == MSDC_SMPL_RISING|| mode == MSDC_SMPL_FALLING){
#if 0
                if(HS400){
                    sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_CMDEDGE_SEL, mode);
                }else{
                    sdr_set_field(MSDC_IOCON, MSDC_IOCON_RSPL, mode);
                }
#else
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_RSPL, mode);
#endif
            }else {
                ERR_MSG("invalid resp parameter: HS400=%d, type=%d, mode=%d\n",HS400, type, mode);
            }
            break;
        case TYPE_WRITE_CRC_EDGE:
            if(HS400){
                sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_CFCSTS_SEL, 1);//latch write crc status at DS pin
            }else {
                sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_CFCSTS_SEL, 0);//latch write crc status at CLK pin
            }

            if(mode == MSDC_SMPL_RISING|| mode == MSDC_SMPL_FALLING){
                if(HS400){
                    sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_CRCSTS_EDGE, mode);
                }else{
                    sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_D_SMPL_SEL, 0);
                    sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_D_SMPL, mode);
                }
            }else if((mode == MSDC_SMPL_SEPERATE) && !HS400 && (edge != NULL)) {
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_D0SPL, edge[0]); //only dat0 is for write crc status.
            }else {
                ERR_MSG("invalid crc parameter: HS400=%d, type=%d, mode=%d\n", HS400, type, mode);
            }
            break;
        case TYPE_READ_DATA_EDGE:
            if(HS400){
                msdc_set_startbit(host, START_AT_RISING_AND_FALLING); //for HS400, start bit is output both on rising and falling edge
            }else {
                msdc_set_startbit(host, START_AT_RISING); //for the other mode, start bit is only output on rising edge. but DDR50 can try falling edge if error casued by pad delay
            }
            if(mode == MSDC_SMPL_RISING|| mode == MSDC_SMPL_FALLING){
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_R_D_SMPL_SEL, 0);
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_R_D_SMPL, mode);
            }else if((mode == MSDC_SMPL_SEPERATE) && (edge != NULL) && (sizeof(edge) == 8)) {
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_R_D_SMPL_SEL, 1);
                for(i=0; i<8; i++)
                {
                    sdr_set_field(MSDC_IOCON, (MSDC_IOCON_R_D0SPL << i), edge[i]);
                }
            }else {
                ERR_MSG("invalid read parameter: HS400=%d, type=%d, mode=%d\n", HS400, type, mode);
            }
            break;
        case TYPE_WRITE_DATA_EDGE:
            sdr_set_field(EMMC50_CFG0, MSDC_EMMC50_CFG_CFCSTS_SEL, 0);//latch write crc status at CLK pin

            if(mode == MSDC_SMPL_RISING|| mode == MSDC_SMPL_FALLING){
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_D_SMPL_SEL, 0);
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_D_SMPL, mode);
            }else if((mode == MSDC_SMPL_SEPERATE) && (edge != NULL) && (sizeof(edge) >= 4)) {
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_D_SMPL_SEL, 1);
                for(i=0; i<4; i++)
                {
                    sdr_set_field(MSDC_IOCON, (MSDC_IOCON_W_D0SPL << i), edge[i]);//dat0~4 is for SDIO card.
                }
            }else {
                ERR_MSG("invalid write parameter: HS400=%d, type=%d, mode=%d\n", HS400, type, mode);
            }
            break;
        default:
            ERR_MSG("invalid parameter: HS400=%d, type=%d, mode=%d\n", HS400, type, mode);
            break;
    }
    //ERR_MSG("finished, HS400=%d, type=%d, mode=%d\n", HS400, type, mode);

}

#if 0
static u32 msdc_ldo_power(u32 on, int powerId, int powerVolt, u32 *status){
	if (on) { // want to power on
			if (*status == 0) {  // can power on
				printk(KERN_ERR "msdc LDO<%d> power on<%d>\n", powerId, powerVolt);
				hwPowerOn_fpga(); //powerId, powerVolt, "msdc");
				*status = powerVolt;
			} else if (*status == powerVolt) {
				printk(KERN_ERR "LDO<%d><%d> power on again!\n", powerId, powerVolt);
			} else { // for sd3.0 later
				printk(KERN_ERR "LDO<%d> change<%d> to <%d>\n", powerId, *status, powerVolt);
				hwPowerDown_fpga(); //(powerId, "msdc");
				hwPowerOn_fpga(); //powerId, powerVolt, "msdc");
				*status = powerVolt;
			}
		} else {  // want to power off
			if (*status != 0) {  // has been powerred on
				printk(KERN_ERR "msdc LDO<%d> power off\n", powerId);
				hwPowerDown_fpga(); //powerId, "msdc");
				*status = 0;
			} else {
				printk(KERN_ERR "LDO<%d> not power on\n", powerId);
			}
		}

		return 0;

}
#endif

static u32 msdc_ldo_power(u32 on, MT65XX_POWER powerId, MT65XX_POWER_VOLTAGE powerVolt, u32 *status)
{
#ifndef FPGA_PLATFORM
    if (on) { // want to power on
        if (*status == 0) {  // can power on
            MSDC_TRC_PRINT(MSDC_CONFIG, "msdc LDO<%d> power on<%d>\n", powerId, powerVolt);
            hwPowerOn(powerId, powerVolt, "msdc");
            *status = powerVolt;
        }
		else if (*status == powerVolt){
            MSDC_ERR_PRINT(MSDC_WARN, "msdc LDO<%d><%d> power on again!\n", powerId, powerVolt);
        }
		else { // for sd3.0 later
            MSDC_TRC_PRINT(MSDC_CONFIG,"msdc LDO<%d> change<%d> to <%d>\n", powerId, *status, powerVolt);
            hwPowerDown(powerId, "msdc");
            hwPowerOn(powerId, powerVolt, "msdc");
            *status = powerVolt;
        }
    } else {  // want to power off
        if (*status != 0) {  // has been powerred on
            MSDC_ERR_PRINT(MSDC_WARN,"msdc LDO<%d> power off\n", powerId);
			return 0;
			//hwPowerDown(powerId, "msdc");
            //*status = 0;
        }
		else {
            MSDC_ERR_PRINT(MSDC_WARN,"LDO<%d> not power on\n", powerId);
        }
    }
#endif
    return 0;
}

void msdc_set_tune(struct msdc_host *host,u32 value)
{
}

u32 msdc_get_tune(struct msdc_host *host)
{
	return 0;
}

void msdc_set_sr(struct msdc_host *host,int clk,int cmd, int dat)
{
#ifndef FPGA_PLATFORM
		u32 id;
#endif
		u32 gpiobase;

		MSDC_ASSERT(host);
		MSDC_ASSERT(host->id < HOST_MAX_NUM);
		MSDC_ASSERT(host->gpiobase);

		gpiobase = host->gpiobase;

#ifndef FPGA_PLATFORM
		id=host->id;
		switch(id){
#ifdef CFG_DEV_MSDC0
			case 0:
				sdr_set_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_SR(MSDC0),	clk);
				sdr_set_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_SR(MSDC0),	cmd);
				sdr_set_field(MSDC_CTRL(MSDC0, 2), MSDC_DAT_SR(MSDC0),	dat);
				//sdr_set_field(MSDC_CTRL(MSDC0, 5), MSDC_RSTB_SR(MSDC0), rst);
				break;
#endif
#ifdef CFG_DEV_MSDC1
			case 1:
				sdr_set_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_SR(MSDC1),	clk);
				sdr_set_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_SR(MSDC1),	cmd);
				sdr_set_field(MSDC_CTRL(MSDC1, 2), MSDC_DAT_SR(MSDC1),	dat);
				break;
#endif
#ifdef CFG_DEV_MSDC2
			case 2:
				sdr_set_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_SR(MSDC2),	clk);
				sdr_set_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_SR(MSDC2),	cmd);
				sdr_set_field(MSDC_CTRL(MSDC2, 2), MSDC_DAT_SR(MSDC2),	dat);
				break;
#endif
#ifdef CFG_DEV_MSDC3
			case 3:
				sdr_set_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_SR(MSDC3),	clk);
				sdr_set_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_SR(MSDC3),	cmd);
				sdr_set_field(MSDC_CTRL(MSDC3, 2), MSDC_DAT_SR(MSDC3),	dat);
				//sdr_set_field(MSDC_CTRL(MSDC3, 5), MSDC_RSTB_SR(MSDC3), rst);
				//sdr_set_field(MSDC_CTRL(MSDC3, 5), MSDC_DSL_SR(MSDC3),  ds);
				break;
#endif
			default:
				break;
			}
#endif

}


void msdc_set_rdtdsel_dbg(struct msdc_host *host,bool rdsel,u32 value)
{
#ifndef FPGA_PLATFORM
			u32 id;
#endif
			u32 gpiobase;

			MSDC_ASSERT(host);
			MSDC_ASSERT(host->id < HOST_MAX_NUM);
			MSDC_ASSERT(host->gpiobase);

			gpiobase = host->gpiobase;
#ifndef FPGA_PLATFORM

			id=host->id;
	if ( rdsel ) {
		switch(id){
#ifdef CFG_DEV_MSDC0
			case 0: //always 1.8V
				sdr_set_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_RDSEL(MSDC0),value);
				break;
#endif
#ifdef CFG_DEV_MSDC1
			case 1:
				sdr_set_field(MSDC_CTRL(MSDC1,5), MSDC_PAD_RDSEL(MSDC1),value);
				break;
#endif
#ifdef CFG_DEV_MSDC2
			case 2:
				sdr_set_field(MSDC_CTRL(MSDC2,5), MSDC_PAD_RDSEL(MSDC2),value);
				break;
#endif
#ifdef CFG_DEV_MSDC3
			case 3: //always 1.8V
				sdr_set_field(MSDC_CTRL(MSDC3,6), MSDC_PAD_RDSEL(MSDC3),value);
				break;
#endif
			default:
				break;
			}
	}
	else {
		switch(id){
#ifdef CFG_DEV_MSDC0
			case 0: //always 1.8V
				sdr_set_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_TDSEL(MSDC0),value);
				break;
#endif
#ifdef CFG_DEV_MSDC1
			case 1:
				sdr_set_field(MSDC_CTRL(MSDC1,5), MSDC_PAD_TDSEL(MSDC1),value);
				break;
#endif
#ifdef CFG_DEV_MSDC2
			case 2:
				sdr_set_field(MSDC_CTRL(MSDC2,5), MSDC_PAD_TDSEL(MSDC2),value);
				break;
#endif
#ifdef CFG_DEV_MSDC3
			case 3: //always 1.8V
				sdr_set_field(MSDC_CTRL(MSDC3,6), MSDC_PAD_TDSEL(MSDC3),value);
				break;
#endif
			default:
				break;
				}
	}
#endif
}

void msdc_set_rdtdsel(struct msdc_host *host,bool sd_18)
{
#ifndef FPGA_PLATFORM
		u32 id;
#endif
		 u32 gpiobase;

		MSDC_ASSERT(host);
		MSDC_ASSERT(host->id < HOST_MAX_NUM);
		MSDC_ASSERT(host->gpiobase);

		gpiobase = host->gpiobase;
#ifndef FPGA_PLATFORM

		id=host->id;

		switch(id){
#ifdef CFG_DEV_MSDC0
			case 0: //always 1.8V
				sdr_set_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_TDSEL(MSDC0),0x0A);
				sdr_set_field(MSDC_CTRL(MSDC0, 6), MSDC_PAD_RDSEL(MSDC0),0);
				break;
#endif
#ifdef CFG_DEV_MSDC1
			case 1:
				if (sd_18){
					sdr_set_field(MSDC_CTRL(MSDC1,5), MSDC_PAD_TDSEL(MSDC1),0x0A);
					sdr_set_field(MSDC_CTRL(MSDC1,5), MSDC_PAD_RDSEL(MSDC1),0);
				}
				else{
					sdr_set_field(MSDC_CTRL(MSDC1,5), MSDC_PAD_TDSEL(MSDC1),0x0A);
					sdr_set_field(MSDC_CTRL(MSDC1,5), MSDC_PAD_RDSEL(MSDC1),0x0C);
				}
				break;
#endif
#ifdef CFG_DEV_MSDC2
			case 2:
				if (sd_18){
					sdr_set_field(MSDC_CTRL(MSDC2,5), MSDC_PAD_TDSEL(MSDC2),0x0A);
					sdr_set_field(MSDC_CTRL(MSDC2,5), MSDC_PAD_RDSEL(MSDC2),0x0);
				}
				else{
					sdr_set_field(MSDC_CTRL(MSDC2,5), MSDC_PAD_TDSEL(MSDC2),0x0);
					sdr_set_field(MSDC_CTRL(MSDC2,5), MSDC_PAD_RDSEL(MSDC2),0x0C);
				}
				break;
#endif
#ifdef CFG_DEV_MSDC3
			case 3: //always 1.8V
				sdr_set_field(MSDC_CTRL(MSDC3,6), MSDC_PAD_TDSEL(MSDC3),0x0A);
				sdr_set_field(MSDC_CTRL(MSDC3,6), MSDC_PAD_RDSEL(MSDC3),0x0);
				break;
#endif
			default:
				break;
		}
#endif

}

/* pull up means that host driver the line to HIGH
 * pull down means that host driver the line to LOW */
static void msdc_pin_set(struct msdc_host *host, MSDC_PIN_STATE mode)
{
#ifndef FPGA_PLATFORM
		u32 id;
#endif
		u32 gpiobase;
		MSDC_PIN_STATE ds_pull = MSDC_PST_PD_50KOHM;

#ifdef CONFIG_ICX_USE_BID
		if (icx_pm_helper_bid3 == ICX_BID3_BB)
			ds_pull = MSDC_PST_PD_10KOHM;
#endif

		MSDC_ASSERT(host);
		MSDC_ASSERT(host->id < HOST_MAX_NUM);
		MSDC_ASSERT(host->gpiobase);

		gpiobase = host->gpiobase;
		u32 base = host->base;
#ifndef FPGA_PLATFORM
	id=host->id;
	switch(id){
#ifdef CFG_DEV_MSDC0
		case 0:
            sdr_set_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_R0R1PUPD,  MSDC_PST_PD_50KOHM);
            sdr_set_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_R0R1PUPD,  mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT0_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT1_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT2_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 3), BIT_MSDC_DAT3_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT4_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT5_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT6_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC0, 4), BIT_MSDC_DAT7_R0R1PUPD, mode);
			break;
#endif
#ifdef CFG_DEV_MSDC1
		case 1:
            sdr_set_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_R0R1PUPD,  MSDC_PST_PD_50KOHM);
            sdr_set_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_R0R1PUPD,  mode);
            sdr_set_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT0_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT1_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT2_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC1, 3), BIT_MSDC_DAT3_R0R1PUPD, mode);
			break;
#endif
#ifdef CFG_DEV_MSDC2
		case 2:
            sdr_set_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_R0R1PUPD,  MSDC_PST_PD_50KOHM);
            sdr_set_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_R0R1PUPD,  mode);
            sdr_set_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT0_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT1_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT2_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC2, 3), BIT_MSDC_DAT3_R0R1PUPD, mode);
			break;
#endif
#ifdef CFG_DEV_MSDC3
        case 3:
            sdr_set_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_R0R1PUPD,  MSDC_PST_PD_50KOHM);
            sdr_set_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_R0R1PUPD,  mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT0_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT1_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT2_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 3), BIT_MSDC_DAT3_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT4_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT5_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT6_R0R1PUPD, mode);
            sdr_set_field(MSDC_CTRL(MSDC3, 4), BIT_MSDC_DAT7_R0R1PUPD, mode);
            //sdr_set_field(MSDC_CTRL(MSDC3, 5), BIT_MSDC_DSL_R0R1PUPD,  mode);
			sdr_set_field(EMMC50_PAD_DS_CTL0, MSDC_EMMC50_PAD_DS_CTL0_PUPD, mode);
			sdr_set_field(MSDC_CTRL(MSDC3, 7), BIT_MSDC_RCLK_R0R1PUPD, ds_pull);
			pr_debug("msdc%d: ds_pull=%d, MSDC3_CTRL7=0x%08x\n", id,
				ds_pull, sdr_read32(MSDC_CTRL(MSDC3, 7)));
            break;
#endif
         default:
			break;
		}
#endif
}

#if 0
static void msdc_pin_pud(struct msdc_host *host, int mode)
{
	switch(host->id){
		case 0:
            switch (mode) {
                case MSDC0_PULL_NONE:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0);
                    break;
                case MSDC0_PU_10K:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 1);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC0_CMD_PUPD_MASK, 0);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_1, MSDC0_DAT_PAD_PUPD_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, MSDC0_DAT_PAD_PUPD_MASK, 0);

					sdr_set_field(MSDC0_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
					sdr_set_field(MSDC0_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 1);
                    sdr_set_field(MSDC0_GPIO_CLK_BASE, GPIO_MSDC0_CLK_PUPD_MASK, 1);
                    break;
                case MSDC0_PU_50K:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC0_CMD_PUPD_MASK, 0);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, MSDC0_DAT_PAD_PUPD_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, MSDC0_DAT_PAD_PUPD_MASK, 0);
                    break;
                case MSDC0_PU_8K:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 1);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC0_CMD_PUPD_MASK, 0);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, MSDC0_DAT_PAD_PUPD_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, MSDC0_DAT_PAD_PUPD_MASK, 0);
                    break;
                case MSDC0_PD_10K:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 1);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC0_CMD_PUPD_MASK, 1);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_1, MSDC0_DAT_PAD_PUPD_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, MSDC0_DAT_PAD_PUPD_MASK, 0x1111);
                    break;
                case MSDC0_PD_50K:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC0_CMD_PUPD_MASK, 1);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, MSDC0_DAT_PAD_PUPD_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, MSDC0_DAT_PAD_PUPD_MASK, 0x1111);
                    break;
                case MSDC0_PD_8K:
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 1);
                    sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
					sdr_set_field(MSDC0_GPIO_CMD_BASE, GPIO_MSDC0_CMD_PUPD_MASK, 1);

					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R0_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_1, MSDC0_DAT_PAD_PUPD_MASK, 0x1111);
					sdr_set_field(MDSC0_DAT_PAD_2, MSDC0_DAT_PAD_PUPD_MASK, 0x1111);
                    break;
                default:
                    /* error mode! */
                    MSDC_ERR_PRINT(MSDC_ERROR,"\t[msdc_pin_pud] host0 mode error(%d)!\n", mode);
                    break;
            }
			break;
		case 1:
            if (MSDC1_PU_50K == mode){
					sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
                    sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
					sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC1_CMD_PUPD_MASK, 0);

					sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC1_DAT_PAD_1, MSDC1_DAT_PAD_PUPD_MASK, 0);

					sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
					sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 1);
                    sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC1_CLK_PUPD_MASK, 1);
            } else if (MSDC1_PD_50K == mode){
				sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
				sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
				sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC1_CMD_PUPD_MASK, 1);

				sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
				sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
				sdr_set_field(MDSC1_DAT_PAD_1, MSDC1_DAT_PAD_PUPD_MASK, 0x1111);

				sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
				sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 1);
				sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC1_CLK_PUPD_MASK, 1);

            } else if (MSDC1_PULL_NONE == mode){
				//set to H-Z
				sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
				sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);
				sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC1_CMD_PUPD_MASK, 0);

				sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
				sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
				sdr_set_field(MDSC1_DAT_PAD_1, MSDC1_DAT_PAD_PUPD_MASK, 0);

				sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
				sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 0);
				sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC1_CLK_PUPD_MASK, 0);

            } else {
                /* error mode! */
                MSDC_ERR_PRINT(MSDC_ERROR,"\t[msdc_pin_pud] host1 mode error(%d)!\n", mode);
            }
			break;
		case 2:
            if (MSDC2_PU_50K == mode){
					sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
                    sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
					sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC2_CMD_PUPD_MASK, 0);

					sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
					sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
					sdr_set_field(MDSC2_DAT_PAD_1, MSDC2_DAT_PAD_PUPD_MASK, 0);

					sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
					sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 1);
                    sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC2_CLK_PUPD_MASK, 1);

            } else if (MSDC2_PD_50K == mode){
				sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
				sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 1);
				sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC2_CMD_PUPD_MASK, 1);

				sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
				sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0x1111);
				sdr_set_field(MDSC2_DAT_PAD_1, MSDC2_DAT_PAD_PUPD_MASK, 0x1111);

				sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
				sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 1);
				sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC2_CLK_PUPD_MASK, 1);

            } else if (MSDC2_PULL_NONE == mode){
				//set to H-Z
				sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
				sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);
				sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC2_CMD_PUPD_MASK, 0);

				sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
				sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
				sdr_set_field(MDSC2_DAT_PAD_1, MSDC2_DAT_PAD_PUPD_MASK, 0);

				sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
				sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 0);
				sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC2_CLK_PUPD_MASK, 0);


            } else {
                /* error mode! */
                MSDC_ERR_PRINT(MSDC_ERROR,"\t[msdc_pin_pud] host2 mode error(%d)!\n", mode);
            }
			break;
		default:
			break;
		}
}

static void msdc_pin_pnul(struct msdc_host *host, int mode)
{
	switch(host->id){
		case 1:
			//set to H-Z
			sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
			sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);
			sdr_set_field(MSDC1_GPIO_CMD_BASE, GPIO_MSDC1_CMD_PUPD_MASK, 0);

			sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
			sdr_set_field(MDSC1_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
			sdr_set_field(MDSC1_DAT_PAD_1, MSDC1_DAT_PAD_PUPD_MASK, 0);

			sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
			sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 0);
			sdr_set_field(MSDC1_GPIO_CLK_BASE, GPIO_MSDC1_CLK_PUPD_MASK, 0);
			break;
		case 2:
			//set to H-Z
			sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R0_MASK, 0);
			sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC_CMD_R1_MASK, 0);
			sdr_set_field(MSDC2_GPIO_CMD_BASE, GPIO_MSDC2_CMD_PUPD_MASK, 0);

			sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R0_MASK, 0);
			sdr_set_field(MDSC2_DAT_PAD_1, GPIO_MSDC_DAT_R1_MASK, 0);
			sdr_set_field(MDSC2_DAT_PAD_1, MSDC2_DAT_PAD_PUPD_MASK, 0);

			sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R0_MASK, 0);
			sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC_CLK_R1_MASK, 0);
			sdr_set_field(MSDC2_GPIO_CLK_BASE, GPIO_MSDC2_CLK_PUPD_MASK, 0);
			break;
		default:
			break;
	}
}
#endif
void msdc_set_smt(struct msdc_host *host,int smt)
{
#ifndef FPGA_PLATFORM
		u32 id;
#endif
		 u32 gpiobase;

		MSDC_ASSERT(host);
		MSDC_ASSERT(host->id < HOST_MAX_NUM);
		MSDC_ASSERT(host->gpiobase);

		gpiobase = host->gpiobase;
		u32 base = host->base;
#ifndef FPGA_PLATFORM
		id=host->id;
		switch(id){
#ifdef CFG_DEV_MSDC0
			case 0:
				//sdr_set_field(MSDC_CTRL(MSDC0, 0), MSDC_CLK_SMT(MSDC0), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 1), MSDC_CMD_SMT(MSDC0), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0,DAT0), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0,DAT1), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0,DAT2), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 3), MSDC_DAT_SMT(MSDC0,DAT3), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0,DAT4), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0,DAT5), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0,DAT6), smt);
				sdr_set_field(MSDC_CTRL(MSDC0, 4), MSDC_DAT_SMT(MSDC0,DAT7), smt);
				break;
#endif
#ifdef CFG_DEV_MSDC1
			case 1:
				//sdr_set_field(MSDC_CTRL(MSDC1, 0), MSDC_CLK_SMT(MSDC1), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC1, 1), MSDC_CMD_SMT(MSDC1), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1,DAT0), smt);
				sdr_set_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1,DAT1), smt);
				sdr_set_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1,DAT2), smt);
				sdr_set_field(MSDC_CTRL(MSDC1, 3), MSDC_DAT_SMT(MSDC1,DAT3), smt);
				break;
#endif
#ifdef CFG_DEV_MSDC2
			case 2:
				//sdr_set_field(MSDC_CTRL(MSDC2, 0), MSDC_CLK_SMT(MSDC2), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC2, 1), MSDC_CMD_SMT(MSDC2), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2,DAT0), smt);
				sdr_set_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2,DAT1), smt);
				sdr_set_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2,DAT2), smt);
				sdr_set_field(MSDC_CTRL(MSDC2, 3), MSDC_DAT_SMT(MSDC2,DAT3), smt);
				break;
#endif
#ifdef CFG_DEV_MSDC3
			case 3:
				//sdr_set_field(MSDC_CTRL(MSDC3, 0), MSDC_CLK_SMT(MSDC3), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 1), MSDC_CMD_SMT(MSDC3), 	 smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3,DAT0), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3,DAT1), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3,DAT2), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 3), MSDC_DAT_SMT(MSDC3,DAT3), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3,DAT4), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3,DAT5), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3,DAT6), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 4), MSDC_DAT_SMT(MSDC3,DAT7), smt);
				sdr_set_field(MSDC_CTRL(MSDC3, 5), MSDC_DSL_SMT(MSDC3),   smt);
				sdr_set_field(EMMC50_PAD_DS_CTL0, MSDC_EMMC50_PAD_DS_CTL0_SMT, smt);
				break;
#endif
			default:
				break;
			}
#endif

}

/* host can modify from 0-7 */
void msdc_set_driving(struct msdc_host *host,struct msdc_hw *hw, int sd)
{
#ifndef FPGA_PLATFORM
		u32 id;
		u32 clkdrv, cmddrv, datdrv;
		 u32 gpiobase;
#endif

		MSDC_ASSERT(host);
		MSDC_ASSERT(host->id < MSDC_MAX_NUM);
		MSDC_ASSERT(hw);
		MSDC_ASSERT(host->gpiobase);

#ifndef FPGA_PLATFORM
		gpiobase = host->gpiobase;
		u32 base = host->base;
		id=host->id;

		if(host && hw){
            if(sd == 0)
            {
                clkdrv = hw->clk_drv;
                cmddrv = hw->cmd_drv;
                datdrv = hw->dat_drv;
            }
            else if(sd == 1)
            {
                clkdrv = hw->clk_drv_sd_18;
                cmddrv = hw->cmd_drv_sd_18;
                datdrv = hw->dat_drv_sd_18;
            }
            else if(sd == 2)
            {
                clkdrv = hw->clk_drv_sd_18_sdr50;
                cmddrv = hw->cmd_drv_sd_18_sdr50;
                datdrv = hw->dat_drv_sd_18_sdr50;
            }
            else if(sd == 3)
            {
                clkdrv = hw->clk_drv_sd_18_ddr50;
                cmddrv = hw->cmd_drv_sd_18_ddr50;
                datdrv = hw->dat_drv_sd_18_ddr50;
            }
			switch(host->id){
#ifdef CFG_DEV_MSDC0
				case 0:
					sdr_set_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
					sdr_set_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
					sdr_set_field(MSDC_CTRL(MSDC0, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
					break;
#endif
#ifdef CFG_DEV_MSDC1
				case 1:
					sdr_set_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
					sdr_set_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
					sdr_set_field(MSDC_CTRL(MSDC1, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
					break;
#endif
#ifdef CFG_DEV_MSDC2
				case 2:
					sdr_set_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
					sdr_set_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
					sdr_set_field(MSDC_CTRL(MSDC2, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
					break;
#endif
#ifdef CFG_DEV_MSDC3

				case 3:
					sdr_set_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
					sdr_set_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
					sdr_set_field(MSDC_CTRL(MSDC3, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
					sdr_set_field(EMMC50_PAD_DS_CTL0, MSDC_EMMC50_PAD_DS_CTL0_DRV, hw->ds_drv);
					//sdr_set_field(EMMC50_PAD_DS_CTL0, MSDC_EMMC50_PAD_DS_CTL0_DRV, hw->rst_drv);
					break;
#endif
				default:
					break;
				}
		}
#endif
}

void msdc_get_driving(struct msdc_host *host, struct msdc_ioctl *msdc_ctl)
{
#ifndef FPGA_PLATFORM
    u32 id;
	u32 clkdrv=0, cmddrv=0, datdrv=0, dsdrv = 0;
	 u32 gpiobase;
#endif

	MSDC_ASSERT(host);
	MSDC_ASSERT(host->id < MSDC_MAX_NUM);
	MSDC_ASSERT(msdc_ctl);
    MSDC_ASSERT(host->gpiobase);

#ifndef FPGA_PLATFORM
	u32 base = host->base;
    gpiobase = host->gpiobase;
#if defined(CONFIG_EMMC_50_FEATURE) && defined(CONFIG_MTK_EMMC_SUPPORT)
    msdc_ctl->rst_pu_driving = 0;
    msdc_ctl->ds_pu_driving  = 0;
#endif
	if(host && msdc_ctl){
		switch(id){
#ifdef CFG_DEV_MSDC0
			case 0:
	            sdr_get_field(MSDC_CTRL(MSDC0, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
	            sdr_get_field(MSDC_CTRL(MSDC0, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
	            sdr_get_field(MSDC_CTRL(MSDC0, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
				break;
#endif
#ifdef CFG_DEV_MSDC1
			case 1:
	            sdr_get_field(MSDC_CTRL(MSDC1, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
	            sdr_get_field(MSDC_CTRL(MSDC1, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
	            sdr_get_field(MSDC_CTRL(MSDC1, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
				break;
#endif
#ifdef CFG_DEV_MSDC2
			case 2:
	            sdr_get_field(MSDC_CTRL(MSDC2, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
	            sdr_get_field(MSDC_CTRL(MSDC2, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
	            sdr_get_field(MSDC_CTRL(MSDC2, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
				break;
#endif
#ifdef CFG_DEV_MSDC3
			case 3:
	            sdr_get_field(MSDC_CTRL(MSDC3, 0), BIT_MSDC_CLK_E8E4E2, clkdrv);
	            sdr_get_field(MSDC_CTRL(MSDC3, 1), BIT_MSDC_CMD_E8E4E2, cmddrv);
	            sdr_get_field(MSDC_CTRL(MSDC3, 2), BIT_MSDC_DAT_E8E4E2, datdrv);
				sdr_get_field(EMMC50_PAD_DS_CTL0, MSDC_EMMC50_PAD_DS_CTL0_DRV, dsdrv);
	            break;
#endif
			default:
				break;
		}

		msdc_ctl->clk_pu_driving = clkdrv;
		msdc_ctl->cmd_pu_driving = cmddrv;
		msdc_ctl->dat_pu_driving = datdrv;
#if defined(CONFIG_EMMC_50_FEATURE) && defined(CONFIG_MTK_EMMC_SUPPORT)
		msdc_ctl->ds_pu_driving = dsdrv;
#endif
	}
#endif
}
//EXPORT_SYMBOL(msdc_get_driving);


static void msdc_emmc_power(struct msdc_host *host,u32 on)
{
    unsigned long tmo = 0;
    u32 base = host->base;

    /* if MMC_CAP_WAIT_WHILE_BUSY not set, mmc core layer will loop for wait sa_timeout */
    if (host->mmc && host->mmc->card && (host->mmc->caps & MMC_CAP_WAIT_WHILE_BUSY) && (on == 0)){
        /* max timeout: 1000ms */
        if ((DIV_ROUND_UP(host->mmc->card->ext_csd.sa_timeout, 10000)) < 1000){
            if (100 == HZ){
                /* one tick equal to 10ms while (HZ == 100) */
                tmo = jiffies + DIV_ROUND_UP(host->mmc->card->ext_csd.sa_timeout, 100000);
            } else if (1000 == HZ) {
                /* one tick equal to 1ms while (HZ == 1000) */
                tmo = jiffies + DIV_ROUND_UP(host->mmc->card->ext_csd.sa_timeout, 10000);
            } else {
                tmo = jiffies + HZ;
            }
        } else {
            tmo = jiffies + HZ;
        }

        while ((sdr_read32(MSDC_PS) & 0x10000) != 0x10000) {
            if (time_after(jiffies, tmo)){
                MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u]Dat0 keep low before power off, sa_timeout = 0x%x\n", host->id, host->mmc->card->ext_csd.sa_timeout);
                break;
            }
        }
    }

	switch(host->id){
		case 0:
			msdc_set_smt(host,1);
#ifndef CONFIG_DONOT_CONTROL_VEMC3V3_ON_EMMC
#ifndef FPGA_PLATFORM
            //msdc_ldo_power(on, MT6323_POWER_LDO_VIO18, VOL_1800, &g_msdc0_io);

            /* ask for used MT6323** instead of MT65XX */
			//msdc_ldo_power(on, MT65XX_POWER_LDO_VEMC_3V3, VOL_3300, &g_msdc0_flash);
#ifdef MTK_PMIC_MT6397
			msdc_ldo_power(on, MT65XX_POWER_LDO_VEMC_3V3, VOL_3300, &g_msdc0_flash);
#else
			msdc_ldo_power(on, MT6323_POWER_LDO_VEMC_3V3, VOL_3300, &g_msdc0_flash);
#endif
            MSDC_TRC_PRINT(MSDC_CONFIG,"msdc_ldo_power(on, MT6323_POWER_LDO_VEMC_3V3,...) %u\n", g_msdc0_flash);
#endif
#endif
			break;
		case 3:
			msdc_set_smt(host,1);
#ifndef CONFIG_DONOT_CONTROL_VEMC3V3_ON_EMMC
#ifndef FPGA_PLATFORM
            //msdc_ldo_power(on, MT6323_POWER_LDO_VIO18, VOL_1800, &g_msdc0_io);

            /* ask for used MT6323** instead of MT65XX */
			//msdc_ldo_power(on, MT65XX_POWER_LDO_VEMC_3V3, VOL_3300, &g_msdc0_flash);
#ifdef MTK_PMIC_MT6397
			msdc_ldo_power(on, MT65XX_POWER_LDO_VEMC_3V3, VOL_3300, &g_msdc0_flash);
#else
			msdc_ldo_power(on, MT6323_POWER_LDO_VEMC_3V3, VOL_3300, &g_msdc0_flash);
#endif
            MSDC_TRC_PRINT(MSDC_CONFIG,"msdc_ldo_power(on, MT6323_POWER_LDO_VEMC_3V3,...) %u\n", g_msdc0_flash);
#endif
#endif
			break;

		default:
			break;
		}

}

static void msdc_sd_power(struct msdc_host *host,u32 on)
{

	switch(host->id){
		case 1:
			msdc_set_smt(host,1);
//			msdc_set_driving(host,host->hw,0);
			msdc_set_rdtdsel(host,0);
            MSDC_TRC_PRINT(MSDC_CONFIG,"[MSDC%u] fixed io 3.3V and flash 3.3V)\n", host->id);
#ifdef BENTEN_M1_SD_UHS1
#ifdef BENTEN_M1_SD_POWER_SWITCH_GPIO
			mt_set_gpio_out(host->hw->pow_pin, GPIO_OUT_ZERO);
#else
            msdc_ldo_power(on, MT6323_POWER_LDO_VMC, VOL_3300, &g_msdc1_io);
#endif
#endif

#ifdef BENTEN_M1_SD_POWER_SWITCH_GPIO
            if(on){
                mt_set_gpio_out(host->hw->pow_en, GPIO_OUT_ONE);
            } else {
                mt_set_gpio_out(host->hw->pow_en, GPIO_OUT_ZERO);
            }
#endif /*BENTEN_M1_SD_POWER_SWITCH_GPIO*/

#ifndef FPGA_PLATFORM
#if 0   // fixed 3.3Vs always.
			//msdc_set_enio18(host,0);
			//msdc_ldo_power(on, MT65XX_POWER_LDO_VMC1, VOL_3300, &g_msdc1_io);
			//msdc_set_enio18(host,0);
			//msdc_ldo_power(on, MT65XX_POWER_LDO_VMCH1, VOL_3300, &g_msdc1_flash);
#ifdef MTK_PMIC_MT6397
			msdc_ldo_power(on, MT65XX_POWER_LDO_VMC, VOL_3300, &g_msdc1_io);
			if (host->hw->flags & MSDC_SD_NEED_POWER) { //some board, like Yecon, need VMCH always power on, or cannot detect sd card
				msdc_ldo_power(1, MT65XX_POWER_LDO_VMCH, VOL_3300, &g_msdc1_flash);
			} else
			{
				msdc_ldo_power(on, MT65XX_POWER_LDO_VMCH, VOL_3300, &g_msdc1_flash);
			}
#else
			msdc_ldo_power(on, MT6323_POWER_LDO_VMC, VOL_3300, &g_msdc1_io);
			if (host->hw->flags & MSDC_SD_NEED_POWER) {
				msdc_ldo_power(1, MT6323_POWER_LDO_VMCH, VOL_3300, &g_msdc1_flash);
			} else
			{
				msdc_ldo_power(on, MT6323_POWER_LDO_VMCH, VOL_3300, &g_msdc1_flash);
			}
#endif
#endif
#endif
			break;
		case 2:
		#ifdef MTK_DUALCARD_SUPPORT
			msdc_set_smt(host,1);
			msdc_set_driving(host,host->hw,0);
			msdc_set_rdtdsel(host,0);
			mt_set_gpio_mode(PIN4MSDC0_DAT5|0x80000000,GPIO_MODE_GPIO);
			mt_set_gpio_dir(PIN4MSDC0_DAT5|0x80000000,GPIO_DIR_OUT);
			mt_set_gpio_out(PIN4MSDC0_DAT5|0x80000000,GPIO_OUT_ONE);
			mt_set_gpio_mode(PIN4MSDC0_DAT4|0x80000000,GPIO_MODE_GPIO);
			mt_set_gpio_dir(PIN4MSDC0_DAT4|0x80000000, GPIO_DIR_OUT);
			mt_set_gpio_out(PIN4MSDC0_DAT4|0x80000000, GPIO_OUT_ZERO);
#else
			/* Note that MSDC2 use the same power with MSDC1 on MT8127 */
			msdc_set_smt(host,1);
			msdc_set_driving(host,host->hw,1);
			msdc_set_rdtdsel(host,1);
            MSDC_TRC_PRINT(MSDC_CONFIG,"[MSDC%u] fixed io 3.3V and flash 3.3V)\n", host->id);

#ifndef FPGA_PLATFORM
			//msdc_set_enio18(host,0);
			msdc_ldo_power(on, MT6323_POWER_LDO_VMCH, VOL_3300, &g_msdc2_io);//If MSDC2 is defined for 2nd SD card host power and card power is the same one--VGP6
			//msdc_set_enio18(host,0);
			g_msdc2_flash = g_msdc2_io;
			//msdc_ldo_power(on, MT65XX_POWER_LDO_VGP6, VOL_3300, &g_msdc2_flash);//Only for SD2.0,customer need use external LDO to support SD3.0
#endif
#endif
			break;
		default:
			break;
		}
}

static int msdc_sd_power_switch(struct msdc_host *host,u32 on)
{
    int err = -EINVAL;
	switch(host->id){
		case 1:
#ifndef BENTEN_M1_SD_UHS1
            MSDC_TRC_PRINT(MSDC_CONFIG,"[MSDC%u] CANNOT switch to 1.8V since MSDC1 fixed io 3.3V and flash 3.3V)\n", host->id);
#else
#ifndef FPGA_PLATFORM

			//msdc_ldo_power(on, MT65XX_POWER_LDO_VMC1, VOL_1800, &g_msdc1_io);
#ifdef MTK_PMIC_MT6397
			msdc_ldo_power(on, MT65XX_POWER_LDO_VMC, VOL_1800, &g_msdc1_io);
#else
#ifdef BENTEN_M1_SD_POWER_SWITCH_GPIO
			if(on) {
				mt_set_gpio_out(host->hw->pow_pin, GPIO_OUT_ONE);
			}
			else {
				mt_set_gpio_out(host->hw->pow_pin, GPIO_OUT_ZERO);
			}
#else
			msdc_ldo_power(on, MT6323_POWER_LDO_VMC, VOL_1800, &g_msdc1_io);
#endif
#endif
#endif
          //msdc_set_enio18(host,1);
			msdc_set_smt(host,1);
			msdc_set_rdtdsel(host,1);
//			msdc_set_driving(host,host->hw,1);
#endif
			break;
		case 2:
		#ifdef MTK_DUALCARD_SUPPORT
                mt_set_gpio_mode(PIN4MSDC0_DAT4|0x80000000,GPIO_MODE_GPIO);
		mt_set_gpio_dir(PIN4MSDC0_DAT4|0x80000000,GPIO_DIR_OUT);
		mt_set_gpio_out(PIN4MSDC0_DAT4|0x80000000, GPIO_OUT_ONE);
		msdc_set_smt(host,1);
		msdc_set_rdtdsel(host,1);
		msdc_set_driving(host,host->hw,1);
#else
#if 10
            MSDC_TRC_PRINT(MSDC_CONFIG,"[MSDC%u] CANNOT switch to 1.8V since MSDC1 fixed io 3.3V and flash 3.3V)\n", host->id);
#else
#ifndef FPGA_PLATFORM
			msdc_ldo_power(on, MT6323_POWER_LDO_VMCH, VOL_3300, &g_msdc2_io);
			//msdc_set_enio18(host,1);
#endif
#endif
			msdc_set_smt(host,1);
			msdc_set_rdtdsel(host,1);
			msdc_set_driving(host,host->hw,1);
		#endif
			break;
		default:
			break;
	}

	return err;
}

static void msdc_sdio_power(struct msdc_host *host,u32 on)
{
	switch(host->id){
		case 2:
#ifndef FPGA_PLATFORM
#if (1 == MODIFY_FOR_MT6592)
            MSDC_TRC_PRINT(MSDC_CONFIG,"[MSDC%u] fixed io 1.8V and flash 1.8V)\n", host->id);
			msdc_set_smt(host,1);
			msdc_set_rdtdsel(host,1);
			msdc_set_driving(host,host->hw,1);
#else
			if(MSDC_VIO18_MC2 == host->power_domain) {
				if(on) {
					//msdc_ldo_power(on, MT65XX_POWER_LDO_VGP6, VOL_1800, &g_msdc2_io); // Bus & device keeps 1.8v
				} else {
					//msdc_ldo_power(on, MT6323_POWER_LDO_VMCH, VOL_3300, &g_msdc2_io); // Bus & device keeps 3.3v
				}

			} else if(MSDC_VIO28_MC2 == host->power_domain) {
				msdc_ldo_power(on, MT65XX_POWER_LDO_VIO28, VOL_2800, &g_msdc2_io); // Bus & device keeps 2.8v
			}
			g_msdc2_flash = g_msdc2_io;
#endif
#endif
			break;
		default:	// if host_id is 3, it uses default 1.8v setting, which always turns on
			break;
	}

}
static void msdc_sdio_power_switch(struct msdc_host *host,u32 on)
{
    MSDC_TRC_PRINT(MSDC_CONFIG, "When connect to MTK SDIO 3.0 Device, The CMD11 will be performed but no need to change voltage really. ");
}


#define sdc_is_busy()          (sdr_read32(SDC_STS) & SDC_STS_SDCBUSY)
#define sdc_is_cmd_busy()      (sdr_read32(SDC_STS) & SDC_STS_CMDBUSY)

#define sdc_send_cmd(cmd,arg) \
    do { \
        sdr_write32(SDC_ARG, (arg)); \
        mb(); \
        sdr_write32(SDC_CMD, (cmd)); \
    } while(0)

// can modify to read h/w register.
//#define is_card_present(h)   ((sdr_read32(MSDC_PS) & MSDC_PS_CDSTS) ? 0 : 1);
#define is_card_present(h)     (((struct msdc_host*)(h))->card_inserted)
#define is_card_sdio(h)        (((struct msdc_host*)(h))->hw->register_pm)

typedef enum{
    cmd_counter = 0,
    read_counter,
    write_counter,
    all_counter,
}TUNE_COUNTER;

static void msdc_reset_pwr_cycle_counter(struct msdc_host *host)
{
    host->power_cycle = 0;
    host->power_cycle_enable = 1;
}

static void msdc_reset_tmo_tune_counter(struct msdc_host *host,TUNE_COUNTER index)
{
    if(index >= 0 && index <= all_counter)
    {
        switch (index)
        {
            case cmd_counter:
                if(host->rwcmd_time_tune != 0)
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] TMO TUNE CMD Times(%d)", host->id, host->rwcmd_time_tune);
                host->rwcmd_time_tune = 0;
                break;
            case read_counter  :
                if(host->read_time_tune != 0)
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] TMO TUNE READ Times(%d)", host->id, host->read_time_tune);
                host->read_time_tune = 0;
                break;
            case write_counter :
                if(host->write_time_tune != 0)
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] TMO TUNE WRITE Times(%d)", host->id, host->write_time_tune);
                host->write_time_tune = 0;
                break;
            case all_counter   :
                if(host->rwcmd_time_tune != 0)
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] TMO TUNE CMD Times(%d)", host->id, host->rwcmd_time_tune);
                if(host->read_time_tune != 0)
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] TMO TUNE READ Times(%d)", host->id, host->read_time_tune);
                if(host->write_time_tune != 0)
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] TMO TUNE WRITE Times(%d)", host->id, host->write_time_tune);
                host->rwcmd_time_tune = 0;
                host->read_time_tune = 0;
                host->write_time_tune = 0;
                break;
            default :
                break;
        }
    }else{
        MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] ==> reset tmo counter index(%d) error!\n",host->id,index);
    }
}
static void msdc_reset_crc_tune_counter(struct msdc_host *host,TUNE_COUNTER index)
{
    u32 base = host->base;

    if(index >= 0 && index <= all_counter)
    {
        switch (index)
        {
            case cmd_counter:
                if(host->t_counter.time_cmd != 0){
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] CRC TUNE CMD Times(%d)", host->id, host->t_counter.time_cmd);
                    if(g_ett_tune){
                        g_ett_cmd_tune = host->t_counter.time_cmd;
                    }
				}
                host->t_counter.time_cmd = 0;
                break;
            case read_counter  :
                if(host->t_counter.time_read != 0){
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] CRC TUNE READ Times(%d)", host->id, host->t_counter.time_read);
                    if(g_ett_tune){
                        g_ett_read_tune = host->t_counter.time_read;
                    }
                }
                host->t_counter.time_read = 0;
                break;
            case write_counter :
                if(host->t_counter.time_write != 0){
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] CRC TUNE WRITE Times(%d)", host->id, host->t_counter.time_write);
                    if(g_ett_tune){
                        g_ett_write_tune = host->t_counter.time_write;
                    }
                }
                host->t_counter.time_write = 0;
                break;
            case all_counter   :
                if(host->t_counter.time_cmd != 0){
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] CRC TUNE CMD Times(%d)", host->id, host->t_counter.time_cmd);
                    if(g_ett_tune){
                        g_ett_cmd_tune = host->t_counter.time_cmd;
                    }
                }
                if(host->t_counter.time_read != 0){
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] CRC TUNE READ Times(%d)", host->id, host->t_counter.time_read);
                    if(g_ett_tune){
                        g_ett_read_tune = host->t_counter.time_read;
                    }
                }
                if(host->t_counter.time_write != 0){
                    MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] CRC TUNE WRITE Times(%d)", host->id, host->t_counter.time_write);
                    if(g_ett_tune){
                        g_ett_write_tune = host->t_counter.time_write;
                    }
                }
                host->t_counter.time_cmd = 0;
                host->t_counter.time_read = 0;
                host->t_counter.time_write = 0;
#ifdef CONFIG_EMMC_50_FEATURE
                if(host->t_counter.time_hs400 != 0){
                    if(g_reset_tune){
                        sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, 0x1c);
                        sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, 0xe);
                    }
#ifndef CONFIG_ICX_SILENT_LOG
                    ERR_MSG("TUNE HS400 Times(%d)", host->t_counter.time_hs400);
#else
                    pr_err("HS400_TUNE: time=%d\n", host->t_counter.time_hs400);
#endif
                    if(g_ett_tune){
                        g_ett_hs400_tune = host->t_counter.time_hs400;
                    }
                }
                host->t_counter.time_hs400 = 0;
#endif
                break;
            default :
                break;
        }
    }else{
        MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] ==> reset crc counter index(%d) error!\n",host->id,index);
    }
}

extern void mmc_remove_card(struct mmc_card *card);
static void msdc_set_bad_card_and_remove(struct msdc_host *host)
{
    int got_polarity = 0;
    unsigned long flags;

    if(host == NULL) {
        MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] WARN: host is NULL",host->id);
        return;
    }
    host->card_inserted = 0;

    if((host->mmc == NULL) || (host->mmc->card == NULL)) {
        MSDC_ERR_PRINT(MSDC_ERROR, "[MSDC%u] WARN: mmc or card is NULL",host->id);
        return;
    }

#ifdef CONFIG_ARCH_MT8590_ICX
	/*Error Case : Limit to DDR50*/
	if (host->sclk > 100000000) {
		spin_lock(&host->lock);
		host->hw->flags &= ~MSDC_UHS1;
		host->mmc->caps &= ~(MMC_CAP_UHS_SDR12 | MMC_CAP_UHS_SDR25 | MMC_CAP_UHS_SDR50 | MMC_CAP_UHS_SDR104);
		host->mmc->caps2 &= ~MMC_CAP2_HS200_1_8V_SDR;
		spin_unlock(&host->lock);
	}
#endif/*CONFIG_ARCH_MT8590_ICX*/

    if(host->mmc->card){
        spin_lock_irqsave(&host->remove_bad_card,flags);
        got_polarity = host->sd_cd_polarity;
        host->block_bad_card = 1;

        mmc_card_set_removed(host->mmc->card);
        spin_unlock_irqrestore(&host->remove_bad_card,flags);
        
#if defined(CONFIG_ENABLE_CARDDET)
        msdc_carddet_func->card_removed();
#endif /*CONFIG_ENABLE_CARDDET*/
        
        if(((host->hw->flags & MSDC_CD_PIN_EN) && (got_polarity ^ host->hw->cd_level)) || (!(host->hw->flags & MSDC_CD_PIN_EN)))
            tasklet_hi_schedule(&host->card_tasklet);
        else
            mmc_remove_card(host->mmc->card);

        MSDC_TRC_PRINT(MSDC_INFO, "[MSDC%u]Do remove the bad card, block_bad_card=%d, card_inserted=%d",host->id, host->block_bad_card, host->card_inserted);
    }
}

unsigned int msdc_do_command(struct msdc_host   *host,
                                      struct mmc_command *cmd,
                                      int                 tune,
                                      unsigned long       timeout);

static int msdc_tune_cmdrsp(struct msdc_host *host);
static int msdc_get_card_status(struct mmc_host *mmc, struct msdc_host *host, u32 *status);
static void msdc_clksrc_onoff(struct msdc_host *host, u32 on);

//host doesn't need the clock on
void msdc_gate_clock(struct msdc_host* host, int delay)
{
    unsigned long flags;

    spin_lock_irqsave(&host->clk_gate_lock, flags);
    if (host->clk_gate_count > 0) {
    	host->clk_gate_count--;
    }

    if (delay) {
       mod_timer(&host->timer, jiffies + CLK_TIMEOUT);
       //MSDC_DBG_PRINT(MSDC_CONFIG, "[%s]: msdc%d, clk_gate_count=%d, delay=%d\n", __func__, host->id, host->clk_gate_count, delay);
    }
    else if(host->clk_gate_count == 0) {
       del_timer(&host->timer);
       msdc_clksrc_onoff(host, 0);
       //MSDC_DBG_PRINT(MSDC_CONFIG, "[%s]: msdc%d, successfully gate clock, clk_gate_count=%d, delay=%d\n", __func__, host->id, host->clk_gate_count, delay);
    }
    else  {
       MSDC_ERR_PRINT(MSDC_ERROR,"[%s]: msdc%d, failed to gate clock, the clock is still needed by host, clk_gate_count=%d, delay=%d\n", __func__, host->id, host->clk_gate_count, delay);
    }
    spin_unlock_irqrestore(&host->clk_gate_lock, flags);
}

static void msdc_suspend_clock(struct msdc_host* host)
{
    unsigned long flags;

    spin_lock_irqsave(&host->clk_gate_lock, flags);
    if(host->clk_gate_count == 0) {
       del_timer(&host->timer);
       msdc_clksrc_onoff(host, 0);
       MSDC_DBG_PRINT(MSDC_CONFIG, "[%s]: msdc%d, successfully gate clock, clk_gate_count=%d\n", __func__, host->id, host->clk_gate_count);
    }
    else {
       MSDC_ERR_PRINT(MSDC_ERROR,"[%s]: msdc%d, the clock is still needed by host, clk_gate_count=%d\n", __func__, host->id, host->clk_gate_count);
    }
    spin_unlock_irqrestore(&host->clk_gate_lock, flags);
}

//host does need the clock on
void msdc_ungate_clock(struct msdc_host* host)
{
    unsigned long flags;
    spin_lock_irqsave(&host->clk_gate_lock, flags);
    host->clk_gate_count++;
    //MSDC_DBG_PRINT(MSDC_CONFIG, "[%s]: msdc%d, clk_gate_count=%d\n", __func__, host->id, host->clk_gate_count);

    if(host->clk_gate_count == 1) {
       msdc_clksrc_onoff(host, 1);
    }

    spin_unlock_irqrestore(&host->clk_gate_lock, flags);
}

// do we need sync object or not
void msdc_clk_status(int * status)
{
    int g_clk_gate = 0;
    int i=0;
    unsigned long flags;

    for(i=0; i<HOST_MAX_NUM; i++)
    {
       if(!mtk_msdc_host[i])
         continue;

       spin_lock_irqsave(&mtk_msdc_host[i]->clk_gate_lock, flags);
       if(mtk_msdc_host[i]->clk_gate_count > 0)
#ifndef FPGA_PLATFORM
         g_clk_gate |= 1 << ((i) + MT_CG_PERI_MSDC30_0);
#endif
       spin_unlock_irqrestore(&mtk_msdc_host[i]->clk_gate_lock, flags);
    }
    *status = g_clk_gate;
}

static void msdc_dump_card_status(struct msdc_host *host, u32 status)
{
    static char *state[] = {
        "Idle",			/* 0 */
        "Ready",		/* 1 */
        "Ident",		/* 2 */
        "Stby",			/* 3 */
        "Tran",			/* 4 */
        "Data",			/* 5 */
        "Rcv",			/* 6 */
        "Prg",			/* 7 */
        "Dis",			/* 8 */
        "Reserved",		/* 9 */
        "Reserved",		/* 10 */
        "Reserved",		/* 11 */
        "Reserved",		/* 12 */
        "Reserved",		/* 13 */
        "Reserved",		/* 14 */
        "I/O mode",		/* 15 */
    };
    if (status & R1_OUT_OF_RANGE)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Out of Range");
    if (status & R1_ADDRESS_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG, "[CARD_STATUS] Address Error");
    if (status & R1_BLOCK_LEN_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG, "[CARD_STATUS] Block Len Error");
    if (status & R1_ERASE_SEQ_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG, "[CARD_STATUS] Erase Seq Error");
    if (status & R1_ERASE_PARAM)
        MSDC_DBG_PRINT(MSDC_DREG, "[CARD_STATUS] Erase Param");
    if (status & R1_WP_VIOLATION)
        MSDC_DBG_PRINT(MSDC_DREG, "[CARD_STATUS] WP Violation");
    if (status & R1_CARD_IS_LOCKED)
        MSDC_DBG_PRINT(MSDC_DREG, "[CARD_STATUS] Card is Locked");
    if (status & R1_LOCK_UNLOCK_FAILED)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Lock/Unlock Failed");
    if (status & R1_COM_CRC_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Command CRC Error");
    if (status & R1_ILLEGAL_COMMAND)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Illegal Command");
    if (status & R1_CARD_ECC_FAILED)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Card ECC Failed");
    if (status & R1_CC_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] CC Error");
    if (status & R1_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Error");
    if (status & R1_UNDERRUN)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Underrun");
    if (status & R1_OVERRUN)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Overrun");
    if (status & R1_CID_CSD_OVERWRITE)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] CID/CSD Overwrite");
    if (status & R1_WP_ERASE_SKIP)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] WP Eraser Skip");
    if (status & R1_CARD_ECC_DISABLED)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Card ECC Disabled");
    if (status & R1_ERASE_RESET)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Erase Reset");
    if ((status & R1_READY_FOR_DATA) == 0)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Not Ready for Data");
    if (status & R1_SWITCH_ERROR)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] Switch error");
    if (status & R1_APP_CMD)
        MSDC_DBG_PRINT(MSDC_DREG,"[CARD_STATUS] App Command");

    MSDC_TRC_PRINT(MSDC_INFO,"[CARD_STATUS] '%s' State", state[R1_CURRENT_STATE(status)]);
}

static void msdc_set_timeout(struct msdc_host *host, u32 ns, u32 clks)
{
    u32 base = host->base;
    u32 timeout, clk_ns;
    u32 mode = 0;

    host->timeout_ns = ns;
    host->timeout_clks = clks;
    if(host->sclk == 0){
        timeout = 0;
    } else {
        clk_ns  = 1000000000UL / host->sclk;
        timeout = (ns + clk_ns - 1) / clk_ns + clks;
        timeout = (timeout + (1 << 20) - 1) >> 20; /* in 1048576 sclk cycle unit */
        sdr_get_field(MSDC_CFG, MSDC_CFG_CKMOD, mode);
        timeout = mode >= 2 ? timeout * 2 : timeout; //DDR mode will double the clk cycles for data timeout
        timeout = timeout > 1 ? timeout - 1 : 0;
        timeout = timeout > 255 ? 255 : timeout;
    }
    sdr_set_field(SDC_CFG, SDC_CFG_DTOC, timeout);

    MSDC_DBG_PRINT(MSDC_DEBUG, "msdc%d, Set read data timeout: %dns %dclks -> %d x 1048576  cycles, mode:%d, clk_freq=%dKHz\n",
        host->id, ns, clks, timeout + 1, mode, (host->sclk / 1000));
}

/* msdc_eirq_sdio() will be called when EIRQ(for WIFI) */
static void msdc_eirq_sdio(void *data)
{
    struct msdc_host *host = (struct msdc_host *)data;

	MSDC_DBG_PRINT(MSDC_IRQ, "SDIO EINT");

    mmc_signal_sdio_irq(host->mmc);
}

/* msdc_eirq_cd will not be used!  We not using EINT for card detection. */
static void msdc_eirq_cd(void *data)
{
    struct msdc_host *host = (struct msdc_host *)data;

    MSDC_DBG_PRINT(MSDC_IRQ,"CD EINT");

    tasklet_hi_schedule(&host->card_tasklet);
}

/* detect cd interrupt */

static void msdc_tasklet_card(unsigned long arg)
{
    struct msdc_host *host = (struct msdc_host *)arg;
    struct msdc_hw *hw = host->hw;
    //unsigned long flags;
    //u32 base = host->base;
    u32 inserted;
//    u32 status = 0;

    //spin_lock_irqsave(&host->lock, flags);
    //msdc_ungate_clock(host);

    if (hw->get_cd_status) { // NULL
        inserted = hw->get_cd_status();
    } else {
        //status = sdr_read32(MSDC_PS);
		if(hw->cd_level)
			inserted = (host->sd_cd_polarity == 0) ? 1 : 0;
		else
        	inserted = (host->sd_cd_polarity == 0) ? 0 : 1;
    }
	if(host->block_bad_card){
		inserted = 0;
		if(host->mmc->card)
			mmc_card_set_removed(host->mmc->card);
		MSDC_DBG_PRINT(MSDC_DEBUG,"remove bad SD card");
		}
	else
    	MSDC_DBG_PRINT(MSDC_DEBUG,"card found<%s>", inserted ? "inserted" : "removed");

    host->card_inserted = inserted;
    host->mmc->f_max = HOST_MAX_MCLK;
    host->hw->cmd_edge  = 0; // new card tuning from 0
    host->hw->rdata_edge = 0;
    host->hw->wdata_edge = 0;
	if(hw->flags & MSDC_UHS1){
		host->mmc->caps |= MMC_CAP_UHS_SDR12 | MMC_CAP_UHS_SDR25 |
				MMC_CAP_UHS_SDR50 | MMC_CAP_UHS_SDR104;// | MMC_CAP_SET_XPC_180;
		host->mmc->caps2 |= MMC_CAP2_HS200_1_8V_SDR;
		MSDC_TRC_PRINT(MSDC_INFO,"[MSDC%u] %s: Support UHS1",host->id, __func__);
	}
#ifdef CONFIG_EMMC_50_FEATURE
    if(hw->flags & MSDC_HS400){
        host->mmc->caps2 |= MMC_CAP2_HS400_1_8V_DDR;
    }
#endif
	if(hw->flags & MSDC_DDR)
		host->mmc->caps |= MMC_CAP_UHS_DDR50|MMC_CAP_1_8V_DDR;
	msdc_host_mode[host->id] = host->mmc->caps;
	msdc_host_mode2[host->id] = host->mmc->caps2;
	if((hw->flags & MSDC_CD_PIN_EN) && inserted){
		host->power_cycle = 0;
		host->power_cycle_enable = 1;
	}
    // [Fix me] if card remove during a request
    //msdc_gate_clock(host, 1);
    //spin_unlock_irqrestore(&host->lock, flags);
	MSDC_DBG_PRINT(MSDC_DEBUG,"host->suspend(%d)",host->suspend);
    if (!host->suspend && host->sd_cd_insert_work) {
        mmc_detect_change(host->mmc, msecs_to_jiffies(200));
    }
	MSDC_DBG_PRINT(MSDC_DEBUG,"insert_workqueue(%d)",host->sd_cd_insert_work);
}

#ifdef CONFIG_SDIOAUTOK_SUPPORT
extern void autok_claim_host(struct msdc_host *host);
extern void autok_release_host(struct msdc_host *host);
#endif  // CONFIG_SDIOAUTOK_SUPPORT

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT

#ifdef ONLINE_TUNING_DVTTEST
static int mt_msdc_online_tuning_test(struct msdc_host *host, u32 rawcmd, u32 rawarg, u8 rw);
#endif

static int ot_thread_func(void *data)
{
    struct ot_work_t *ot_work = (struct ot_work_t *)data;
    struct msdc_host *host = ot_work->host;
    int    chg_volt = host->ot_work.chg_volt;
    int err = 0;
#ifdef MTK_SDIO30_DETECT_THERMAL
    int cur_temperature = 0;
#endif // MTK_SDIO30_DETECT_THERMAL
#ifdef ONLINE_TUNING_DVTTEST
    static int dvt_tested = 0;
#endif

    if(atomic_read(&host->ot_work.ot_disable))
	{
		xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] online tuning is disabled\n", __func__);
		if(chg_volt)
		{
			host->ot_work.chg_volt = 0;
			atomic_set(&host->sdio_stopping, 0);
			complete(&host->ot_work.ot_complete);
			autok_release_host(host);
			return -1;
		}
        goto out;
	}

	if(atomic_read(&host->ot_work.autok_done) == 0)
	{
		xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] auto-K haven't done\n", __func__);
		if(chg_volt)
		{
			host->ot_work.chg_volt = 0;
			atomic_set(&host->sdio_stopping, 0);
			complete(&host->ot_work.ot_complete);
			autok_release_host(host);
			return -1;
		}
        goto out;
	}

    if(host->mmc->card == NULL)
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] sdio card is not ready\n", __func__);
		if(chg_volt)
		{
		    host->ot_work.chg_volt = 0;
			atomic_set(&host->sdio_stopping, 0);
			complete(&host->ot_work.ot_complete);
			autok_release_host(host);
		}
        return -1;
    }

    if(host->hw->host_function != MSDC_SDIO)
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] Non SDIO device enter msdc_online_tuning!!!! \n", __func__);
		if(chg_volt)
		{
		    host->ot_work.chg_volt = 0;
			atomic_set(&host->sdio_stopping, 0);
			complete(&host->ot_work.ot_complete);
			autok_release_host(host);
		}
        return -1;
    }

    if(host->suspend)
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] MSDC%d Suspended!!!! \n", __func__, host->id);
		if(chg_volt)
		{
			host->ot_work.chg_volt = 0;
			atomic_set(&host->sdio_stopping, 0);
			complete(&host->ot_work.ot_complete);
			autok_release_host(host);
			return -1;
		}
        goto out;
    }

#ifdef ONLINE_TUNING_DVTTEST
    if(dvt_tested == 0)
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] Start Online Tuning DVT test \n", __func__);
        mt_msdc_online_tuning_test(host, 0, 0, 0);
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] Finish Online Tuning DVT test \n", __func__);
        return 0;
    }
#else

  #ifdef MTK_SDIO30_DETECT_THERMAL
    if(chg_volt == 0)
    {
        if(host->pre_temper == -127000)
            host->pre_temper = mtk_thermal_get_temp(MTK_THERMAL_SENSOR_CPU);

        cur_temperature = mtk_thermal_get_temp(MTK_THERMAL_SENSOR_CPU);

        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] cur_temperature = %d, host->pre_temper = %d\n", __func__, cur_temperature, host->pre_temper);

        if((cur_temperature != -127000) && (host->pre_temper != -127000) && (abs(cur_temperature-host->pre_temper) > OT_TEMPDIFF_BOUNDRY)) {
            if((err = msdc_online_tuning(host, 1, 0x00B0)) != 0) {
                //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] msdc_online_tuning fail, err = %d\n", __func__, err);
            }
            host->pre_temper = cur_temperature;
        }
    }
    else
  #endif // MTK_SDIO30_DETECT_THERMAL
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] change volt\n", __func__);
        if((err = msdc_online_tuning(host, 1, 0x00B0)) != 0) {
            //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] msdc_online_tuning fail, err = %d\n", __func__, err);
        }
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] onine tuning done (change volt)\n", __func__);
        return 0;
    }
#endif

out:
#ifdef MTK_SDIO30_DETECT_THERMAL
    if(chg_volt == 0)
        mod_timer(&host->ot_timer, jiffies + OT_PERIOD);
#endif // #ifdef MTK_SDIO30_DETECT_THERMAL
    return 0;
}

static void start_online_tuning(unsigned long data)
{
    struct msdc_host *host = (struct msdc_host *)data;
    struct task_struct *task;

    task = kthread_run(&ot_thread_func,(void *)(&host->ot_work),"online tuning");
    if (IS_ERR(task)) {
        printk("[%s][SDIO_TEST_MODE] create thread fail, do online tuning directly\n", __func__);
        ot_thread_func((void *)(&host->ot_work));
    }
}

int ot_dev_wakeup(void *data)
{
    struct mmc_host *mmc = (struct mmc_host*)data;
    struct msdc_host *host = mmc_priv(mmc);

    if(atomic_read(&host->ot_work.need_ot))
    {
        printk("[%s][SDIO_TEST_MODE] start online tuning after MD wake up\n", __func__);
        atomic_set(&host->ot_work.need_ot, 0);
        autok_claim_host(host);
        host->ot_work.chg_volt = 1;
        init_completion(&host->ot_work.ot_complete);
        start_online_tuning((unsigned long)host);
        wait_for_completion_interruptible(&host->ot_work.ot_complete);
    }

    return 0;
}
EXPORT_SYMBOL(ot_dev_wakeup);

int ot_set_dev_sleep_sts(void *data, int is_sleep)
{
    struct mmc_host *mmc = (struct mmc_host*)data;
    struct msdc_host *host = mmc_priv(mmc);

    if(host == NULL)
        return -1;

    atomic_set(&host->ot_work.dev_sleep_sts, is_sleep);

    return 0;
}
EXPORT_SYMBOL(ot_set_dev_sleep_sts);

#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT

#if 0 //No need in MT6588 MSDC

static u8 clk_src_bit[4] = {
   0, 3, 5, 7
};
#endif

static void msdc_select_clksrc(struct msdc_host* host, int clksrc)
{
	u32 clk_src;
	int mux_id[] = {MT_MUX_MSDC30_0, MT_MUX_MSDC30_1, MT_MUX_MSDC30_2, MT_MUX_MSDC30_3};
	char name[20];
	u32 hclksrc = MSDC50_CLKSRC4HCLK_182MHZ;

	if(host->id == 3)
	{
		if ( host->mmc && host->mmc->card && mmc_card_hs400(host->mmc->card)) {
			/* after the card init flow, if the card support hs400 mode \
			 *  modify the mux channel of the msdc pll */
			clksrc = MSDC50_CLKSRC_400MHZ;
			host->hclk         = hclks_msdc50[clk_src];
			MSDC_TRC_PRINT(MSDC_INFO,"[info][%s] hs400 mode, change pll mux to 400Mhz\n", __func__);
		}
		else {
			host->hw->clk_src  = clk_src = clksrc;
			host->hclk         = hclks_msdc50[clksrc];
		}
		sprintf(name, "MSDC%d", host->id);
		clkmux_sel(mux_id[host->id], clksrc, name);
	}
	else
	{
		host->hclk = hclks[clksrc];
		host->hw->clk_src = clksrc;
		sprintf(name, "MSDC%d", host->id);
		clkmux_sel(mux_id[host->id], 1, name);
	}
}

void msdc_sdio_set_long_timing_delay_by_freq(struct msdc_host *host, u32 clock)
{
#ifdef CONFIG_SDIOAUTOK_SUPPORT
    u32 base = host->base;

    if(clock >= 200000000){
        sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->hw->wdatcrctactr_sdr200);
        sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->hw->cmdrtactr_sdr200);
        sdr_set_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL,  host->hw->intdatlatcksel_sdr200);
        host->saved_para.cmd_resp_ta_cntr = host->hw->cmdrtactr_sdr200;
        host->saved_para.wrdat_crc_ta_cntr = host->hw->wdatcrctactr_sdr200;
        host->saved_para.int_dat_latch_ck_sel = host->hw->intdatlatcksel_sdr200;
    } else {
        sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->hw->wdatcrctactr_sdr50);
        sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->hw->cmdrtactr_sdr50);
        sdr_set_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL,  host->hw->intdatlatcksel_sdr50);
        host->saved_para.cmd_resp_ta_cntr = host->hw->cmdrtactr_sdr50;
        host->saved_para.wrdat_crc_ta_cntr = host->hw->wdatcrctactr_sdr50;
        host->saved_para.int_dat_latch_ck_sel = host->hw->intdatlatcksel_sdr50;
    }
#else
    return;
#endif
}

volatile int sdio_autok_processed = 0;

static void msdc_set_mclk(struct msdc_host *host, int ddr, u32 hz)
{
    struct msdc_hw *hw = host->hw;
    u32 base = host->base;
    u32 mode;
    u32 flags;
    unsigned long flags_lock = 0;
    u32 div;
    u32 sclk;
    u32 hclk = host->hclk;
    u8  clksrc = hw->clk_src;
	u32 hs400_src = 0;

    if (!hz) { // set mmc system clock to 0
        MSDC_DBG_PRINT(MSDC_INFO,"msdc%d -> set mclk to 0",host->id);  // fix me: need to set to 0
        if (is_card_sdio(host) || (host->hw->flags & MSDC_SDIO_IRQ))
            host->saved_para.hz = hz;
        host->mclk = 0;
        msdc_reset_hw(host->id);
        return;
    }
    if(host->hw->host_function == MSDC_SDIO && hz >= 100*1000*1000 && sdio_autok_processed == 0)
    {
        hz = 50*1000*1000;
        msdc_sdio_set_long_timing_delay_by_freq(host, hz);
    }
#ifndef CONFIG_ICX_SILENT_LOG
    printk("[%s] hz = %d\n", __func__, hz);
#else
    pr_debug("[%s] hz = %d\n", __func__, hz);
#endif
    if ((host->hw->flags & MSDC_SDIO_IRQ) && (hz > 25000000)){
        hz= hz/2;
    }

    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    msdc_irq_save(flags);
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);

    if(ddr ==  MSDC_STATE_HS400){
        mode = 0x3; /* HS400 mode */
        if(clksrc == MSDC50_CLKSRC_400MHZ){
            hs400_src = 1;
            div =0;
            sclk = hclk/2;
        } else{
            hs400_src = 0;
            if (hz >= (hclk >> 2)) {
                div  = 0;         /* mean div = 1/4 */
                sclk = hclk >> 2; /* sclk = clk / 4 */
            } else {
                div  = (hclk + ((hz << 2) - 1)) / (hz << 2);
                sclk = (hclk >> 2) / div;
                div  = (div >> 1);
            }
        }
    }else if(ddr == MSDC_STATE_DDR){
        mode = 0x2; /* ddr mode and use divisor */
        if (hz >= (hclk >> 2)) {
            div  = 0;         /* mean div = 1/4 */
            sclk = hclk >> 2; /* sclk = clk / 4 */
        } else {
            div  = (hclk + ((hz << 2) - 1)) / (hz << 2);
            sclk = (hclk >> 2) / div;
            div  = (div >> 1);
        }
    } else if (hz >= hclk) {
#ifdef FPGA_PLATFORM
        mode = 0x0; //FPGA doesn't support no divisor
#else
        mode = 0x1; /* no divisor */
#endif
        div  = 0;
        sclk = hclk;
    } else {
        mode = 0x0; /* use divisor */
        if (hz >= (hclk >> 1)) {
            div  = 0;         /* mean div = 1/2 */
            sclk = hclk >> 1; /* sclk = clk / 2 */
        } else {
            div  = (hclk + ((hz << 2) - 1)) / (hz << 2);
            sclk = (hclk >> 2) / div;
        }
    }

    msdc_clk_stable(host,mode, div, hs400_src);

    host->sclk = sclk;
    host->mclk = hz;
	host->ddr = ddr;
#if 0
    if (host->sclk > 100000000) {
        sdr_clr_bits(MSDC_PATCH_BIT0, CKGEN_RX_SDClKO_SEL);
    } else {
        sdr_set_bits(MSDC_PATCH_BIT0, CKGEN_RX_SDClKO_SEL);
    }
#endif

    msdc_set_timeout(host, host->timeout_ns, host->timeout_clks); // need because clk changed.

    if(hz >= 25000000)
    	MSDC_DBG_PRINT(MSDC_INFO,"msdc%d -> !!! Set<%dKHz> Source<%dKHz> -> sclk<%dKHz> DDR<%d> mode<%d> div<%d>" ,
		                host->id, hz/1000, hclk/1000, sclk/1000, ddr, mode, div);
	else
		MSDC_DBG_PRINT(MSDC_INFO,"msdc%d -> !!! Set<%dKHz> Source<%dKHz> -> sclk<%dKHz> DDR<%d> mode<%d> div<%d>" ,
		                host->id, hz/1000, hclk/1000, sclk/1000, ddr, mode, div);
#ifndef CONFIG_ICX_SILENT_LOG
	printk("msdc%d -> !!! Set<%dKHz> Source<%dKHz> -> sclk<%dKHz> DDR<%d> mode<%d> div<%d> hs400_src<%d>\n" ,
		                host->id, hz/1000, hclk/1000, sclk/1000, ddr, mode, div, hs400_src);
#else
    printk("msdc%d: Set:%d Src:%d : sclk:%d <DR%d MD%d DV%d HS%d>\n" ,
                        host->id, hz/1000, hclk/1000, sclk/1000, ddr, mode, div, hs400_src);
#endif
	if (host->hw->flags & MSDC_SDIO_IRQ)
		spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    msdc_irq_restore(flags);
	if (host->hw->flags & MSDC_SDIO_IRQ)
		spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);
}

#ifdef CONFIG_ICX_MMC_EXTCSD_EXTENSION
extern int mmc_init_card_ext(struct mmc_host *host, u32 ocr, struct mmc_card *oldcard);

int msdc_reinit_emmc(struct mmc_host *mmc)
{
    struct msdc_host *host = mmc_priv(mmc);
    u32 base = host->base;
	int ret;

    host->power_cycle_enable = 1;
	spin_lock(&host->lock);
	msdc_reset_hw(host->id);
	msdc_ungate_clock(host);

    mmc->ios.clock     = HOST_MIN_MCLK;
    mmc->ios.bus_width = MMC_BUS_WIDTH_1;
    mmc->ios.timing    = MMC_TIMING_LEGACY;
    msdc_set_mclk(host, 0, HOST_MIN_MCLK);

#ifdef MSDC_EMMC_USE_RST_N
	sdr_set_field(MSDC_CFG, MSDC_CFG_CKPDN, 1); /* Clock On */
	sdr_set_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
	mdelay(1);
	sdr_clr_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
	mdelay(1);
	sdr_set_field(MSDC_CFG, MSDC_CFG_CKPDN, 0); /* Clock Off */
#endif /*MSDC_EMMC_USE_RST_N*/

	msdc_gate_clock(host, 1);
	spin_unlock(&host->lock);
	ret = mmc_init_card_ext(mmc, mmc->ocr, NULL);

    host->power_cycle_enable = 0;
	return ret;
}
EXPORT_SYMBOL(msdc_reinit_emmc);
#endif /*CONFIG_ICX_MMC_EXTCSD_EXTENSION*/

extern int mmc_sd_power_cycle(struct mmc_host *host, u32 ocr, struct mmc_card *card);
extern int mmc_emmc_power_cycle(struct mmc_host *host, u32 ocr,struct mmc_card *card);
static void msdc_save_emmc_setting(struct msdc_host *host);

/* 0 means pass */
static u32 msdc_power_tuning(struct msdc_host *host)
{
    struct mmc_host *mmc = host->mmc;
    struct mmc_card *card;
    struct mmc_request *mrq;
    u32 power_cycle = 0;
    int read_timeout_tune = 0;
    int write_timeout_tune = 0;
    u32 rwcmd_timeout_tune = 0;
    u32 read_timeout_tune_uhs104 = 0;
    u32 write_timeout_tune_uhs104 = 0;
    u32 sw_timeout = 0;
    u32 ret = 1;
    u32 host_err = 0;
    u32 base = host->base;
    if (!mmc) return 1;

    card = mmc->card;
    if (card == NULL) {
        MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] mmc->card is NULL", host->id);
        return 1;
    }

    // eMMC first
#ifdef CONFIG_MTK_EMMC_SUPPORT
    if (mmc_card_mmc(card) && (host->hw->host_function == MSDC_EMMC)) {
        /* Fixme: */

        host->power_cycle_enable = 1;
        
        // power cycle
        MSDC_DBG_PRINT(MSDC_DEBUG,"Power cycle start");

        msdc_save_emmc_setting(host);

        mmc->ios.clock     = HOST_MIN_MCLK;
        mmc->ios.bus_width = MMC_BUS_WIDTH_1;
        mmc->ios.timing    = MMC_TIMING_LEGACY;
        msdc_set_mclk(host, 0, HOST_MIN_MCLK);

#ifdef MSDC_EMMC_USE_RST_N
        sdr_set_field(MSDC_CFG, MSDC_CFG_CKPDN, 1); /* Clock On */
#ifdef CONFIG_MMC_MULTIPLE_CARDS_CMD_SWITCH

        // HGRM15BG-1741 H/W Reset
//        mt_set_gpio_out(GPIO22, GPIO_OUT_ZERO); /* emmc2 disable */
        mdelay(1);
        sdr_set_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
        mdelay(1);
        sdr_clr_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
        mdelay(1);

//        mt_set_gpio_out(GPIO22, GPIO_OUT_ONE);  /* emmc2_en */
        mdelay(1);
#else  /*CONFIG_MMC_MULTIPLE_CARDS_CMD_SWITCH*/
        sdr_set_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
        mdelay(1);
        sdr_clr_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
        mdelay(1);        
#endif /*CONFIG_MMC_MULTIPLE_CARDS_CMD_SWITCH*/
        sdr_set_field(MSDC_CFG, MSDC_CFG_CKPDN, 0); /* Clock Off */
        
#endif /*MSDC_EMMC_USE_RST_N*/

        // re-init the card!
        mrq = host->mrq;
        host->mrq = NULL;
        power_cycle = host->power_cycle;
        read_timeout_tune = host->read_time_tune;
        write_timeout_tune = host->write_time_tune;
        rwcmd_timeout_tune = host->rwcmd_time_tune;
        read_timeout_tune_uhs104 = host->read_timeout_uhs104;
        write_timeout_tune_uhs104 = host->write_timeout_uhs104;
        sw_timeout = host->sw_timeout;
        host_err = host->error;
        msdc_reset_hw(host->id);

        spin_unlock(&host->lock);
        ret = mmc_emmc_power_cycle(mmc, mmc->ocr, card);
        spin_lock(&host->lock);

        host->mrq = mrq;
        host->power_cycle = power_cycle;
        host->read_time_tune = read_timeout_tune;
        host->write_time_tune = write_timeout_tune;
        host->rwcmd_time_tune = rwcmd_timeout_tune;
        
        if(host->sclk > 100000000){
            host->write_timeout_uhs104 = write_timeout_tune_uhs104;
        }
        else{
            host->read_timeout_uhs104 = 0;
            host->write_timeout_uhs104 = 0;
        }
        
        host->sw_timeout = sw_timeout;
        host->error = host_err;
        
        if(!ret)
            host->power_cycle_enable = 0;
        
        MSDC_DBG_PRINT(MSDC_DEBUG,"Power cycle host->error(0x%x)",host->error);

        // Retry Endless in case eMMC
        (host->power_cycle)++;

        return ret;
    }
#endif

    if((host->sd_30_busy > 0) && (host->sd_30_busy <= MSDC_MAX_POWER_CYCLE)){
        host->power_cycle_enable = 1;
    }
    if (mmc_card_sd(card) && (host->hw->host_function == MSDC_SD)) {
        if((host->power_cycle < MSDC_MAX_POWER_CYCLE) && (host->power_cycle_enable))
        {
        // power cycle
        MSDC_DBG_PRINT(MSDC_DEBUG,"Power cycle start");
        spin_unlock(&host->lock);
#ifdef FPGA_PLATFORM
        hwPowerDown_fpga(host->id);
#else
	if(host->power_control)
        host->power_control(host,0);
	else
		MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] No power control callback. Please check host_function<0x%lx>",host->id,host->hw->host_function);
#endif
        mdelay(10);
#ifdef FPGA_PLATFORM
        hwPowerOn_fpga(host->id);
#else
	if(host->power_control)
        host->power_control(host,1);
	else
		MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] No power control callback. Please check host_function<0x%lx>",host->id,host->hw->host_function);
#endif


        spin_lock(&host->lock);
        sdr_get_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, host->hw->ddlsel);
		sdr_get_field(MSDC_IOCON, MSDC_IOCON_RSPL, host->hw->cmd_edge);	// save the para
		sdr_get_field(MSDC_IOCON, MSDC_IOCON_DSPL, host->hw->rdata_edge);
		sdr_get_field(MSDC_IOCON, MSDC_IOCON_W_DSPL, host->hw->wdata_edge);
		host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
		host->saved_para.ddly0 = sdr_read32(MSDC_DAT_RDDLY0);
		host->saved_para.ddly1 = sdr_read32(MSDC_DAT_RDDLY1);
		sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr);
		sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr);

#if OBSOLETE_IN_MT8590
         /* for write: 3T need wait before host check busy after crc status
                 * for write: host check timeout change to 16T */
        sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_1, host->saved_para.write_timeout_eco1);
        sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_2, host->saved_para.write_timeout_eco2);
#endif
        if((host->sclk > 100000000) && (host->power_cycle >= 1)) {
			mmc->caps &= ~MMC_CAP_UHS_SDR104;
			MSDC_TRC_PRINT(MSDC_INFO,"[MSDC%u] %s: unsupport UHS1(SDR104) since current sclk %uHz and power_cycle%u",host->id, __func__, host->sclk,host->power_cycle);
		}
		if(((host->sclk <= 100000000) && ((host->sclk > 50000000) || host->ddr)) && (host->power_cycle >= 1)){
#ifdef CONFIG_ARCH_MT8590_ICX
			mmc->caps &= ~(MMC_CAP_UHS_SDR12 | MMC_CAP_UHS_SDR25 | MMC_CAP_UHS_SDR50 | MMC_CAP_UHS_SDR104 | MMC_CAP_UHS_DDR50 | MMC_CAP_1_8V_DDR);
#else
			mmc->caps &= ~(MMC_CAP_UHS_SDR50 | MMC_CAP_UHS_SDR104 | MMC_CAP_UHS_DDR50);
#endif/*CONFIG_ARCH_MT8590_ICX*/
			MSDC_TRC_PRINT(MSDC_INFO,"[MSDC%u] %s: unsupport UHS1 since current sclk %uHz",host->id, __func__, host->sclk);
		}

		msdc_host_mode[host->id] = mmc->caps;
		msdc_host_mode2[host->id] = mmc->caps2;

        // clock should set to 260K
        mmc->ios.clock = HOST_MIN_MCLK;
        mmc->ios.bus_width = MMC_BUS_WIDTH_1;
        mmc->ios.timing = MMC_TIMING_LEGACY;
        
        msdc_set_mclk(host, 0, HOST_MIN_MCLK);

#ifdef CONFIG_ARCH_MT8590_ICX
        mmc->ios.signal_voltage = MMC_SIGNAL_VOLTAGE_330;
#endif/*CONFIG_ARCH_MT8590_ICX*/

        //zone_temp = sd_debug_zone[1];
        //sd_debug_zone[1] |= (DBG_EVT_NRW | DBG_EVT_RW);

        // re-init the card!
        mrq = host->mrq;
		host->mrq = NULL;
		power_cycle = host->power_cycle;
		host->power_cycle = MSDC_MAX_POWER_CYCLE;
		read_timeout_tune = host->read_time_tune;
		write_timeout_tune = host->write_time_tune;
		rwcmd_timeout_tune = host->rwcmd_time_tune;
		read_timeout_tune_uhs104 = host->read_timeout_uhs104;
		write_timeout_tune_uhs104 = host->write_timeout_uhs104;
		sw_timeout = host->sw_timeout;
		host_err = host->error;
        spin_unlock(&host->lock);
        
        ret = mmc_sd_power_cycle(mmc, mmc->ocr, card);
        spin_lock(&host->lock);
		host->mrq = mrq;
		host->power_cycle = power_cycle;
		host->read_time_tune = read_timeout_tune;
		host->write_time_tune = write_timeout_tune;
		host->rwcmd_time_tune = rwcmd_timeout_tune;
		if(host->sclk > 100000000){
			host->write_timeout_uhs104 = write_timeout_tune_uhs104;
		}
		else{
			host->read_timeout_uhs104 = 0;
			host->write_timeout_uhs104 = 0;
		}
        host->sw_timeout = sw_timeout;
		host->error = host_err;
		if(!ret)
			host->power_cycle_enable = 0;
		MSDC_DBG_PRINT(MSDC_DEBUG,"Power cycle host->error(0x%x)",host->error);
		(host->power_cycle)++;
        }else if (host->power_cycle == MSDC_MAX_POWER_CYCLE){
            MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] the %d time, exceed the max power cycle time %d, go to remove the bad card, power_cycle_enable=%d", host->id, host->power_cycle, MSDC_MAX_POWER_CYCLE, host->power_cycle_enable);

            spin_unlock(&host->lock);
            msdc_set_bad_card_and_remove(host);
            spin_lock(&host->lock);
        }
    }
    return ret;
}

static void msdc_send_stop(struct msdc_host *host)
{
    struct mmc_command stop = {0};
    struct mmc_request mrq = {0};
    u32 err = -1;

    stop.opcode = MMC_STOP_TRANSMISSION;
    stop.arg = 0;
    stop.flags = MMC_RSP_R1B | MMC_CMD_AC;

    mrq.cmd = &stop; stop.mrq = &mrq;
    stop.data = NULL;

    err = msdc_do_command(host, &stop, 0, CMD_TIMEOUT);
}

//#ifdef MTK_SD_REINIT_SUPPORT
extern void mmc_detach_bus(struct mmc_host *host);
extern void mmc_power_off(struct mmc_host *host);
#if 0
static void msdc_remove_card(struct work_struct *work)
{
	struct msdc_host *host = container_of(work, struct msdc_host, remove_card.work);

	MSDC_ASSERT(host);
	MSDC_ASSERT(host->mmc);
	MSDC_DBG_PRINT(MSDC_DEBUG,"Need remove card");
	if(host->mmc->card){
		if(mmc_card_present(host->mmc->card)){
			MSDC_DBG_PRINT(MSDC_DEBUG,"1.remove card");
			mmc_remove_card(host->mmc->card);
        } else{
			MSDC_DBG_PRINT(MSDC_DEBUG,"card was not present can not remove");
			host->block_bad_card = 0;
			host->card_inserted = 1;
			host->mmc->card->state &= ~MMC_CARD_REMOVED;
			return;
		}
		mmc_claim_host(host->mmc);
		MSDC_DBG_PRINT(MSDC_DEBUG,"2.detach bus");
		host->mmc->card = NULL;
		mmc_detach_bus(host->mmc);
		MSDC_DBG_PRINT(MSDC_DEBUG,"3.Power off");
		mmc_power_off(host->mmc);
		MSDC_DBG_PRINT(MSDC_DEBUG,"4.Gate clock");
		msdc_gate_clock(host,0);
		mmc_release_host(host->mmc);
	}
	MSDC_DBG_PRINT(MSDC_DEBUG,"Card removed");
}
#endif
int msdc_reinit(struct msdc_host *host)
{
    struct mmc_host *mmc;
    struct mmc_card *card;
	//struct mmc_request *mrq;
    int ret = -1;
	u32 err = 0;
	u32 status = 0;
	unsigned long tmo = 12;
	//u32 state = 0;
    MSDC_ASSERT(host);
    MSDC_ASSERT(host->mmc);
    MSDC_ASSERT(host->mmc->card);

	mmc  = host->mmc;
    card = mmc->card;

    if(host->block_bad_card) {
		MSDC_DBG_PRINT(MSDC_DEBUG,"Need block this bad SD card from re-initialization");
    }

    // eMMC first
#ifdef CONFIG_MTK_EMMC_SUPPORT
    if (host->hw->host_function == MSDC_EMMC) {
        /* Fixme: */
        return -1;
    }
#endif

    if ( host->hw->host_function == MSDC_SD) {
		 if ((!(host->hw->flags & MSDC_CD_PIN_EN)) && (host->block_bad_card == 0)){
		     // power cycle
		     MSDC_TRC_PRINT(MSDC_INFO,"SD card Re-Init!");
		     mmc_claim_host(host->mmc);
			 MSDC_TRC_PRINT(MSDC_INFO,"SD card Re-Init get host!");
			 spin_lock(&host->lock);
			 MSDC_TRC_PRINT(MSDC_INFO,"SD card Re-Init get lock!");
			 msdc_clksrc_onoff(host, 1);
			 if (host->app_cmd_arg) {
			while((err = msdc_get_card_status(mmc, host, &status))) {
				MSDC_TRC_PRINT(MSDC_INFO,"SD card Re-Init in get card status!err(%d)",err);
					if(err == (unsigned int)-EIO){
            			if (msdc_tune_cmdrsp(host)) {
		        		MSDC_TRC_PRINT(MSDC_INFO,"update cmd para failed");
                			break;
            			}
					}
					else
						break;
				}
		        if(err == 0){
					msdc_clksrc_onoff(host, 0);
					spin_unlock(&host->lock);
					mmc_release_host(host->mmc);
					MSDC_TRC_PRINT(MSDC_INFO,"SD Card is ready.");
					return 0;
				}
			}

			msdc_clksrc_onoff(host, 0);
		    MSDC_TRC_PRINT(MSDC_INFO,"Reinit start..");
		    mmc->ios.clock = HOST_MIN_MCLK;
		    mmc->ios.bus_width = MMC_BUS_WIDTH_1;
		    mmc->ios.timing = MMC_TIMING_LEGACY;
			host->card_inserted = 1;
			msdc_clksrc_onoff(host, 1);
		    msdc_set_mclk(host, 0, HOST_MIN_MCLK);
			msdc_clksrc_onoff(host, 0);
			spin_unlock(&host->lock);
			mmc_release_host(host->mmc);
			if (host->mmc->card) {
				mmc_remove_card(host->mmc->card);
				host->mmc->card = NULL;
				mmc_claim_host(host->mmc);
				mmc_detach_bus(host->mmc);
				mmc_release_host(host->mmc);
			}
			mmc_power_off(host->mmc);
			mmc_detect_change(host->mmc,0);
			while(tmo) {
				if (host->mmc->card && mmc_card_present(host->mmc->card)) {
					ret = 0;
					break;
				}
				msleep(50);
				tmo--;
			}

			MSDC_TRC_PRINT(MSDC_INFO,"Reinit %s", (ret == 0) ? "success" : "fail");

        }

		if((host->hw->flags & MSDC_CD_PIN_EN)
			&& (host->mmc->card)
			&& mmc_card_present(host->mmc->card)
			&& (!mmc_card_removed(host->mmc->card))
			&& (host->block_bad_card == 0)){

			ret = 0;
		}

	}

    return ret;
}
//#endif
/* Fix me. when need to abort */
static u32 msdc_abort_data(struct msdc_host *host)
{
    struct mmc_host *mmc = host->mmc;
    u32 base = host->base;
    u32 status = 0;
    u32 state = 0;
    u32 err = 0;
    unsigned long tmo = jiffies + POLLING_BUSY;

    while (state != 4) { // until status to "tran"
        msdc_reset_hw(host->id);
        while ((err = msdc_get_card_status(mmc, host, &status))) {
			MSDC_DBG_PRINT(MSDC_DEBUG,"CMD13 ERR<%d>",err);
            if (err != (unsigned int)-EIO) {
				return msdc_power_tuning(host);
            } else if (msdc_tune_cmdrsp(host)) {
                MSDC_DBG_PRINT(MSDC_DEBUG,"update cmd para failed");
                return 1;
            }
        }

        state = R1_CURRENT_STATE(status);
        MSDC_DBG_PRINT(MSDC_DEBUG,"check card state<%d>", state);
        if (state == 5 || state == 6) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"state<%d> need cmd12 to stop", state);
            msdc_send_stop(host); // don't tuning
        } else if (state == 7) {  // busy in programing
            MSDC_DBG_PRINT(MSDC_DEBUG,"state<%d> card is busy", state);
            spin_unlock(&host->lock);
            msleep(100);
            spin_lock(&host->lock);
        } else if (state != 4) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"state<%d> ??? ", state);
            return msdc_power_tuning(host);
        }

        if (time_after(jiffies, tmo)) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"abort timeout. Do power cycle");
			if(host->hw->host_function == MSDC_SD && (host->sclk >= 100000000 || host->ddr))
				host->sd_30_busy++;
			return msdc_power_tuning(host);
        }
    }

    msdc_reset_hw(host->id);
    return 0;
}
static u32 msdc_polling_idle(struct msdc_host *host)
{
    struct mmc_host *mmc = host->mmc;
    u32 status = 0;
    u32 state = 0;
    u32 err = 0;
    unsigned long tmo = jiffies + POLLING_BUSY;

    while (state != 4) { // until status to "tran"
        while ((err = msdc_get_card_status(mmc, host, &status))) {
			MSDC_DBG_PRINT(MSDC_DEBUG,"CMD13 ERR<%d>",err);
            if (err != (unsigned int)-EIO) {
				return msdc_power_tuning(host);
            }
			else if (msdc_tune_cmdrsp(host)) {
                MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] update cmd para failed", host->id);
                return 1;
            }
        }

        state = R1_CURRENT_STATE(status);
        //MSDC_ERR_PRINT(MSDC_ERROR,"check card state<%d>", state);
        if (state == 5 || state == 6) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"state<%d> need cmd12 to stop", state);
            msdc_send_stop(host); // don't tuning
        }
		else if (state == 7) {  // busy in programing
            MSDC_DBG_PRINT(MSDC_DEBUG,"state<%d> card is busy", state);
            spin_unlock(&host->lock);
            msleep(100);
            spin_lock(&host->lock);
        }
		else if (state != 4) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"state<%d> ??? ", state);
            return msdc_power_tuning(host);
        }

        if (time_after(jiffies, tmo)) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"abort timeout. Do power cycle");
			return msdc_power_tuning(host);
        }
    }
    return 0;
}



static void msdc_pin_config(struct msdc_host *host, int mode)
{
    struct msdc_hw *hw;

    MSDC_ASSERT(host);

	hw = host->hw;
    /* Config WP pin */
    if (hw->flags & MSDC_WP_PIN_EN) {
        if (hw->config_gpio_pin){
			/* NULL */
            hw->config_gpio_pin(MSDC_WP_PIN, (mode == MSDC_PIN_PULL_UP) ? GPIO_PULL_UP : GPIO_PULL_DOWN);
        }
    }

    switch (mode) {
        case MSDC_PIN_PULL_UP:
            msdc_pin_set(host, MSDC_PST_PU_10KOHM);
            break;
        case MSDC_PIN_PULL_DOWN:
            msdc_pin_set(host, MSDC_PST_PD_50KOHM);
            break;
        case MSDC_PIN_PULL_NONE:
        default:
            msdc_pin_set(host, MSDC_PST_PD_50KOHM);
            break;
    }

    MSDC_TRC_PRINT(MSDC_CONFIG, "Pins mode(%d), down(%d), up(%d)", mode, MSDC_PIN_PULL_DOWN, MSDC_PIN_PULL_UP);
}

static void msdc_pin_reset(struct msdc_host *host, int mode)
{
    struct msdc_hw *hw = (struct msdc_hw *)host->hw;
    u32 base = host->base;

    /* Config reset pin */
    if (hw->flags & MSDC_RST_PIN_EN) {
        if (hw->config_gpio_pin) {
			/* NULL */
            hw->config_gpio_pin(MSDC_RST_PIN, (mode == MSDC_PIN_PULL_UP) ? GPIO_PULL_UP : GPIO_PULL_DOWN);
        }

        if (mode == MSDC_PIN_PULL_UP) {
            sdr_clr_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
        }
		else {
            sdr_set_bits(EMMC_IOCON, EMMC_IOCON_BOOTRST);
        }
    }
}

static void msdc_set_power_mode(struct msdc_host *host, u8 mode)
{
    MSDC_DBG_PRINT(MSDC_DEBUG,"Set power mode(%d)", mode);
    if (host->power_mode == MMC_POWER_OFF && mode != MMC_POWER_OFF) {
        msdc_pin_reset (host, MSDC_PIN_PULL_UP);
        msdc_pin_config(host, MSDC_PIN_PULL_UP);

#ifdef FPGA_PLATFORM
		hwPowerOn_fpga(host->id);
#else
		if(host->power_control) {
			host->power_control(host,1);
		}
		else {
			MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] No power control callback. Please check host_function<0x%lx> and Power_domain<%d>",host->id,host->hw->host_function,host->power_domain);
		}
#endif

        mdelay(10);

    }
	else if (host->power_mode != MMC_POWER_OFF && mode == MMC_POWER_OFF) {
        if (is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ)) {
            msdc_pin_config(host, MSDC_PIN_PULL_UP);
        }
		else {
#ifdef FPGA_PLATFORM
			hwPowerDown_fpga(host->id);
#else
			if(host->power_control) {
				host->power_control(host,0);
			}
			else {
				MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] No power control callback. Please check host_function<0x%lx> and Power_domain<%d>",host->id,host->hw->host_function,host->power_domain);
			}
#endif
            msdc_pin_config(host, MSDC_PIN_PULL_DOWN);
        }

        mdelay(10);
        msdc_pin_reset (host, MSDC_PIN_PULL_DOWN);
	
    }

    host->power_mode = mode;
}

#ifdef MTK_EMMC_ETT_TO_DRIVER
static int msdc_ett_offline_to_driver(struct msdc_host *host)
{
    int ret = 1;  // 1 means failed
    int size = sizeof(g_mmcTable) / sizeof(mmcdev_info);
    int i, temp;
    u32 base = host->base;

    //printk(KERN_ERR "msdc_ett_offline_to_driver size<%d> \n", size);

    for (i = 0; i < size; i++) {
        //printk(KERN_ERR"msdc <%d> <%s> <%s>\n", i, g_mmcTable[i].pro_name, pro_name);

        if ((g_mmcTable[i].m_id == m_id) && (!strncmp(g_mmcTable[i].pro_name, pro_name, 6))) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"msdc ett index<%d>: <%d> <%d> <0x%x> <0x%x> <0x%x>\n", i,
                g_mmcTable[i].r_smpl, g_mmcTable[i].d_smpl,
                g_mmcTable[i].cmd_rxdly, g_mmcTable[i].rd_rxdly, g_mmcTable[i].wr_rxdly);

            // set to msdc0
            sdr_set_field(MSDC_IOCON, MSDC_IOCON_RSPL, g_mmcTable[i].r_smpl);
            sdr_set_field(MSDC_IOCON, MSDC_IOCON_DSPL, g_mmcTable[i].d_smpl);

            sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, g_mmcTable[i].cmd_rxdly);
            sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATRRDLY, g_mmcTable[i].rd_rxdly);
            sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, g_mmcTable[i].wr_rxdly);

            temp = g_mmcTable[i].rd_rxdly; temp &= 0x1F;
            sdr_write32(MSDC_DAT_RDDLY0, (temp<<0 | temp<<8 | temp<<16 | temp<<24));
            sdr_write32(MSDC_DAT_RDDLY1, (temp<<0 | temp<<8 | temp<<16 | temp<<24));

            ret = 0;
            break;
        }
    }

    //if (ret) printk(KERN_ERR "msdc failed to find\n");
    return ret;
}
#endif


extern int mmc_card_sleepawake(struct mmc_host *host, int sleep);
//extern int mmc_send_status(struct mmc_card *card, u32 *status);
extern int mmc_go_idle(struct mmc_host *host);
extern int mmc_send_op_cond(struct mmc_host *host, u32 ocr, u32 *rocr);
extern int mmc_all_send_cid(struct mmc_host *host, u32 *cid);
//extern int mmc_attach_mmc(struct mmc_host *host, u32 ocr);

typedef enum MMC_STATE_TAG
{
    MMC_IDLE_STATE,
    MMC_READ_STATE,
    MMC_IDENT_STATE,
    MMC_STBY_STATE,
    MMC_TRAN_STATE,
    MMC_DATA_STATE,
    MMC_RCV_STATE,
    MMC_PRG_STATE,
    MMC_DIS_STATE,
    MMC_BTST_STATE,
    MMC_SLP_STATE,
    MMC_RESERVED1_STATE,
    MMC_RESERVED2_STATE,
    MMC_RESERVED3_STATE,
    MMC_RESERVED4_STATE,
    MMC_RESERVED5_STATE,
}MMC_STATE_T;

typedef enum EMMC_CHIP_TAG{
    SAMSUNG_EMMC_CHIP = 0x15,
    SANDISK_EMMC_CHIP = 0x45,
    HYNIX_EMMC_CHIP   = 0x90,
} EMMC_VENDOR_T;
#if 0
#ifdef CONFIG_MTK_EMMC_SUPPORT
unsigned int sg_emmc_sleep = 0;
static void msdc_config_emmc_pad(int padEmmc)
{
    static int sg_gpio164_mode;
    static int sg_gpio165_mode;
    static int sg_gpio166_mode;
    static int sg_gpio168_mode;
    static int sg_gpio169_mode;
    static int sg_gpio170_mode;
    static int sg_gpio171_mode;
    static int sg_gpio173_mode;
    static int sg_gpio175_mode;

    if (padEmmc == 0){
        sg_gpio164_mode = mt_get_gpio_mode(GPIO164);
        sg_gpio165_mode = mt_get_gpio_mode(GPIO165);
        sg_gpio166_mode = mt_get_gpio_mode(GPIO166);
        sg_gpio168_mode = mt_get_gpio_mode(GPIO168);
        sg_gpio169_mode = mt_get_gpio_mode(GPIO169);
        sg_gpio170_mode = mt_get_gpio_mode(GPIO170);
        sg_gpio171_mode = mt_get_gpio_mode(GPIO171);
        sg_gpio173_mode = mt_get_gpio_mode(GPIO173);
        sg_gpio175_mode = mt_get_gpio_mode(GPIO175);

        mt_set_gpio_mode(GPIO164, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO165, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO166, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO168, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO169, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO170, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO171, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO173, GPIO_MODE_GPIO);
        mt_set_gpio_mode(GPIO175, GPIO_MODE_GPIO);

        mt_set_gpio_dir(GPIO164, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO165, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO166, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO168, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO169, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO170, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO171, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO173, GPIO_DIR_IN);
        mt_set_gpio_dir(GPIO175, GPIO_DIR_IN);

        mt_set_gpio_pull_enable(GPIO164, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO165, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO166, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO168, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO169, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO170, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO171, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO173, GPIO_PULL_DISABLE);
        mt_set_gpio_pull_enable(GPIO175, GPIO_PULL_DISABLE);
    } else {
        mt_set_gpio_mode(GPIO164, sg_gpio164_mode);
        mt_set_gpio_mode(GPIO165, sg_gpio165_mode);
        mt_set_gpio_mode(GPIO166, sg_gpio166_mode);
        mt_set_gpio_mode(GPIO168, sg_gpio168_mode);
        mt_set_gpio_mode(GPIO169, sg_gpio169_mode);
        mt_set_gpio_mode(GPIO170, sg_gpio170_mode);
        mt_set_gpio_mode(GPIO171, sg_gpio171_mode);
        mt_set_gpio_mode(GPIO173, sg_gpio173_mode);
        mt_set_gpio_mode(GPIO175, sg_gpio175_mode);
    }
}

static void msdc_sleep_enter(struct msdc_host *host)
{
    //u32 l_status = MMC_IDLE_STATE;
    //unsigned long tmo;
    struct mmc_host *mmc;
    struct mmc_card *card;

    MSDC_ASSERT(host->mmc);
    MSDC_ASSERT(host->mmc->card);

    mmc = host->mmc;
    card = host->mmc->card;

    /* check card type */
    if (MMC_TYPE_MMC != card->type) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"[EMMC] not a mmc card, pls check it before sleep\n");
        return ;
    }

    mmc_claim_host(mmc);
    mmc_go_idle(mmc); // Infinity: Ask eMMC into open-drain mode

    // add for hynix emcp chip
    if (host->mmc->card->cid.manfid == HYNIX_EMMC_CHIP){
            u32 l_ocr = mmc->ocr;
            u32 l_cid[4];
            u32 l_rocr;
            u32 l_ret;

            // clk freq down, 26kHz for emmc card init
            msdc_set_mclk(host, 0, 400000);

            //send CMD1, will loop for card's busy state
            l_ret = mmc_send_op_cond(mmc, l_ocr | (1 << 30), &l_rocr);
            if (l_ret != 0){
                MSDC_DBG_PRINT(MSDC_DEBUG,"send cmd1 error while emmc card enter low power state\n");   	/* won't happen. */
            }

            //send CMD2
            l_cid[0] = 0;
            l_cid[1] = 0;
            l_cid[2] = 0;
            l_cid[3] = 0;
            l_ret = mmc_all_send_cid(mmc, l_cid);
            if (l_ret != 0){
                MSDC_DBG_PRINT(MSDC_DEBUG,"send cmd2 error while emmc card enter low power state\n");   	/* won't happen. */
            }
        }
    }

    msdc_config_emmc_pad(0);

    mmc_release_host(mmc);
}

static void msdc_sleep_out(struct msdc_host *host)
{
    struct mmc_host *mmc;
    struct mmc_card *card;

	MSDC_ASSERT(host->mmc);
	MSDC_ASSERT(host->mmc->card);

    mmc = host->mmc;
    card = host->mmc->card;


    /* check card type */
    if (MMC_TYPE_MMC != card->type) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"[EMMC] not a mmc card, pls check it before sleep\n");
        return ;
    }

    mmc_claim_host(mmc);
    msdc_config_emmc_pad(1);
    mmc_release_host(mmc);
}

static void msdc_emmc_sleepawake(struct msdc_host *host, u32 awake)
{
    /* slot0 for emmc, sd/sdio do not support sleep state */
    if (host->id != EMMC_HOST_ID) {
        return;
    }

    /* for emmc card need to go sleep state, while suspend.
     * because we need emmc power always on to guarantee brom can
     * boot from emmc */
    if ((awake == 1) && (sg_emmc_sleep == 1)) {
        msdc_sleep_out(host);
        sg_emmc_sleep = 0;
    } else if((awake == 0) && (sg_emmc_sleep == 0)) {
        msdc_sleep_enter(host);
        sg_emmc_sleep = 1;
    }
}
#endif
#endif

static void msdc_clksrc_onoff(struct msdc_host *host, u32 on)
{
    u32 base = host->base;
    u32 div, mode, hs400_src;

    if (on) {
        if (0 == host->core_clkon) {
#ifndef FPGA_PLATFORM
			if (enable_clock(MT_CG_PERI_MSDC30_0 + host->id, "SD")) {
				printk(KERN_ERR "msdc%d on clock failed ===> retry once\n",host->id);
				disable_clock(MT_CG_PERI_MSDC30_0 + host->id, "SD");
				enable_clock(MT_CG_PERI_MSDC30_0 + host->id, "SD");
			}
#endif
            host->core_clkon = 1;
            udelay(10);

            sdr_set_field(MSDC_CFG, MSDC_CFG_MODE, MSDC_SDMMC);


            sdr_get_field(MSDC_CFG, MSDC_CFG_CKMOD, mode);
            sdr_get_field(MSDC_CFG, MSDC_CFG_CKDIV, div);
			sdr_get_field(MSDC_CFG, MSDC_CFG_CKMOD_HS400, hs400_src);
            msdc_clk_stable(host,mode, div, hs400_src);

            if (is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ)) {
                //mdelay(1000);  // wait for WIFI stable.
            }

            //MSDC_DBG_PRINT(MSDC_DEBUG,"3G pll = 0x%x when clk<on>", sdr_read32(0xF00071C0));
#ifndef FPGA_PLATFORM
            //freq_meter(0xf, 0);
#endif
        }
    }
	else {
		if (!((host->hw->flags & MSDC_SDIO_IRQ) && src_clk_control)) {
		        if (1 == host->core_clkon) {
		           sdr_set_field(MSDC_CFG, MSDC_CFG_MODE, MSDC_MS);
#ifndef FPGA_PLATFORM
				   disable_clock(MT_CG_PERI_MSDC30_0 + host->id, "SD");
#endif
		           host->core_clkon = 0;

		            //MSDC_DBG_PRINT(MSDC_DEBUG,"3G pll = 0x%x when clk<off>", sdr_read32(0xF00071C0));
#ifndef FPGA_PLATFORM
		            //freq_meter(0xf, 0);
#endif
		        }
		}
	}
}

/*
   register as callback function of WIFI(combo_sdio_register_pm) .
   can called by msdc_drv_suspend/resume too.
*/
static void msdc_save_emmc_setting(struct msdc_host *host)
{
	u32 base = host->base;
	host->saved_para.ddr = host->ddr;
	host->saved_para.hz = host->mclk;
	host->saved_para.sdc_cfg = sdr_read32(SDC_CFG);

    sdr_get_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, host->hw->ddlsel);
    //sdr_get_field(MSDC_IOCON, MSDC_IOCON_RDSPLSEL, host->hw->rdsplsel);
    //sdr_get_field(MSDC_IOCON, MSDC_IOCON_WDSPLSEL, host->hw->wdsplsel);

	sdr_get_field(MSDC_IOCON, MSDC_IOCON_RSPL, host->hw->cmd_edge); // save the para
	sdr_get_field(MSDC_IOCON, MSDC_IOCON_DSPL, host->hw->rdata_edge);
	sdr_get_field(MSDC_IOCON, MSDC_IOCON_W_DSPL, host->hw->wdata_edge);
	host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
	host->saved_para.ddly0 = sdr_read32(MSDC_DAT_RDDLY0);
	host->saved_para.ddly1 = sdr_read32(MSDC_DAT_RDDLY1);
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr);
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr);

#if OBSOLETE_IN_MT8590
	/* for write: 3T need wait before host check busy after crc status
	 * for write: host check timeout change to 16T */
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_1, host->saved_para.write_timeout_eco1);
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_2, host->saved_para.write_timeout_eco2);
#endif
#ifdef CONFIG_EMMC_50_FEATURE
    sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, host->saved_para.ds_dly1);
    sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, host->saved_para.ds_dly3);
#endif
}
static void msdc_restore_emmc_setting(struct msdc_host *host)
{
	u32 base = host->base;

	msdc_set_mclk(host,host->ddr,host->mclk);
	sdr_write32(SDC_CFG,host->saved_para.sdc_cfg);

    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, host->hw->ddlsel);
    //sdr_set_field(MSDC_IOCON, MSDC_IOCON_RDSPLSEL, host->hw->rdsplsel);
    //sdr_set_field(MSDC_IOCON, MSDC_IOCON_WDSPLSEL, host->hw->wdsplsel);

    sdr_set_field(MSDC_IOCON, MSDC_IOCON_RSPL, host->hw->cmd_edge);
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DSPL, host->hw->rdata_edge);
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_DSPL, host->hw->wdata_edge);
	sdr_write32(MSDC_PAD_TUNE,host->saved_para.pad_tune);
	sdr_write32(MSDC_DAT_RDDLY0,host->saved_para.ddly0);
	sdr_write32(MSDC_DAT_RDDLY1,host->saved_para.ddly1);
	sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr);
    sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr);

#if OBSOLETE_IN_MT8590
	/* for write: 3T need wait before host check busy after crc status
	 * for write: host check timeout change to 16T */
	sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_1, host->saved_para.write_timeout_eco1);
	sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_2, host->saved_para.write_timeout_eco2);
#endif
#ifdef CONFIG_EMMC_50_FEATURE
    sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, host->saved_para.ds_dly1);
    sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, host->saved_para.ds_dly3);
#endif
}


static void msdc_pm(pm_message_t state, void *data)
{
    struct msdc_host *host = (struct msdc_host *)data;

    int evt = state.event;
	u32 base = host->base;

    // Un-gate clock first when resume.

    msdc_ungate_clock(host);

    if (evt == PM_EVENT_SUSPEND || evt == PM_EVENT_USER_SUSPEND) {
        if (host->suspend) {
			/* already suspend */  /* default 0*/
            goto end;
        }

		/* for memory card. already power off by mmc */
        if (evt == PM_EVENT_SUSPEND && host->power_mode == MMC_POWER_OFF) {
            goto end;
        }

        host->suspend = 1;
        host->pm_state = state;  /* default PMSG_RESUME */
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
		atomic_set(&host->ot_work.autok_done, 0);
#endif

        MSDC_DBG_PRINT(MSDC_DEBUG,"msdc%d -> %s Suspend",host->id, evt == PM_EVENT_SUSPEND ? "PM" : "USR");
        if(host->hw->flags & MSDC_SYS_SUSPEND){ /* set for card */
//#ifdef CONFIG_MTK_EMMC_SUPPORT
            //msdc_emmc_sleepawake(host, 0);
//#endif
#ifdef CONFIG_MTK_EMMC_SUPPORT
			if (   host->hw->host_function == MSDC_EMMC
				&& host->mmc->card && mmc_card_mmc(host->mmc->card)) {

			    if (g_emmc_mode_switch == 0) {

                    host->mmc->pm_flags |= MMC_PM_KEEP_POWER;
                }
				else {
                    host->mmc->pm_flags &= (~MMC_PM_KEEP_POWER);
                }

            }
#else
			if (   host->hw->host_function == MSDC_EMMC
				&& host->mmc->card && mmc_card_mmc(host->mmc->card)) {

				host->mmc->pm_flags |= MMC_PM_KEEP_POWER;

			}
#endif
            mmc_suspend_host(host->mmc);

#ifdef CONFIG_MTK_EMMC_SUPPORT
			if (   (g_emmc_mode_switch == 0)
				&& (host->hw->host_function == MSDC_EMMC)
				&& (host->mmc->card && mmc_card_mmc(host->mmc->card))) {

				msdc_save_emmc_setting(host);
				host->power_control(host,0);
				msdc_pin_config(host, MSDC_PIN_PULL_DOWN);
				msdc_pin_reset (host, MSDC_PIN_PULL_DOWN);

			}
#else
			if (   (host->hw->host_function == MSDC_EMMC)
				&& (host->mmc->card && mmc_card_mmc(host->mmc->card))) {

				msdc_save_emmc_setting(host);
				host->power_control(host,0);
				msdc_pin_config(host, MSDC_PIN_PULL_DOWN);
				msdc_pin_reset (host, MSDC_PIN_PULL_DOWN);

			}
#endif
        }
		else {
            host->mmc->pm_flags |= MMC_PM_IGNORE_PM_NOTIFY;
			/* just for double confirm */
            mmc_remove_host(host->mmc);
        }
    }
	else if (evt == PM_EVENT_RESUME  || evt == PM_EVENT_USER_RESUME) {
        if (!host->suspend) {
            //MSDC_DBG_PRINT(MSDC_DEBUG,"warning: already resume");
            goto end;
        }

        /* No PM resume when USR suspend */
        if (evt == PM_EVENT_RESUME && host->pm_state.event == PM_EVENT_USER_SUSPEND) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"PM Resume when in USR Suspend");   	/* won't happen. */
            goto end;
        }

        host->suspend = 0;
        host->pm_state = state;

        MSDC_DBG_PRINT(MSDC_DEBUG,"msdc%d -> %s Resume",host->id,evt == PM_EVENT_RESUME ? "PM" : "USR");

        if(host->hw->flags & MSDC_SYS_SUSPEND) { /* will not set for WIFI */
//#ifdef CONFIG_MTK_EMMC_SUPPORT
            //msdc_emmc_sleepawake(host, 1);
//#endif

#ifdef CONFIG_MTK_EMMC_SUPPORT
            if(    (g_emmc_mode_switch == 0)
				&& (host->hw->host_function == MSDC_EMMC)
				&& (host->mmc->card && mmc_card_mmc(host->mmc->card))) {

                msdc_reset_hw(host->id);
                msdc_pin_reset (host, MSDC_PIN_PULL_UP);
                msdc_pin_config(host, MSDC_PIN_PULL_UP);
                host->power_control(host,1);
                mdelay(10);
                msdc_restore_emmc_setting(host);

            }
#else
            if(    (host->hw->host_function == MSDC_EMMC)
				&& (host->mmc->card && mmc_card_mmc(host->mmc->card))){
                msdc_reset_hw(host->id);
                msdc_pin_reset (host, MSDC_PIN_PULL_UP);
                msdc_pin_config(host, MSDC_PIN_PULL_UP);
                host->power_control(host,1);
                mdelay(10);
                msdc_restore_emmc_setting(host);
            }
#endif
            mmc_resume_host(host->mmc);
        }
		else {
            host->mmc->pm_flags |= MMC_PM_IGNORE_PM_NOTIFY;
            mmc_add_host(host->mmc);
        }
    }

end:

    // gate clock at the last step when suspend.
    if ((evt == PM_EVENT_SUSPEND) || (evt == PM_EVENT_USER_SUSPEND)) {
        msdc_gate_clock(host, 0);

    }
	else {
        msdc_gate_clock(host, 1);
    }

}
static u64 msdc_get_user_capacity(struct msdc_host *host)
{
	u64 device_capacity = 0;
    u32 device_legacy_capacity = 0;
	struct mmc_host* mmc = NULL;
	MSDC_ASSERT(host);
    MSDC_ASSERT(host->mmc);
    MSDC_ASSERT(host->mmc->card);
	mmc = host->mmc;

	if (mmc_card_mmc(mmc->card)) {

		if (mmc->card->csd.read_blkbits) {

			device_legacy_capacity = mmc->card->csd.capacity * (2 << (mmc->card->csd.read_blkbits - 1));

		}
		else {

			device_legacy_capacity = mmc->card->csd.capacity;
			MSDC_DBG_PRINT(MSDC_DEBUG,"XXX read_blkbits = 0 XXX");

		}

		device_capacity = (u64)(mmc->card->ext_csd.sectors)* 512 > device_legacy_capacity ? (u64)(mmc->card->ext_csd.sectors)* 512 : device_legacy_capacity;
	}
	else if (mmc_card_sd(mmc->card)) {

		device_capacity = (u64)(mmc->card->csd.capacity) << (mmc->card->csd.read_blkbits);

	}

	return device_capacity;
}

#ifdef CONFIG_MTK_EMMC_SUPPORT
u8 ext_csd[512];
int offset = 0;
char partition_access = 0;

static int msdc_get_data(u8* dst,struct mmc_data *data)
{
	int left;
	u8* ptr;
	struct scatterlist *sg = data->sg;
	int num = data->sg_len;
        while (num) {
			left = sg_dma_len(sg);
   			ptr = (u8*)sg_virt(sg);
			memcpy(dst,ptr,left);
            sg = sg_next(sg);
			dst+=left;
			num--;
        }
	return 0;
}

/* parse part_info struct, support otp & mtk reserve */
static struct excel_info* msdc_reserve_part_info(unsigned char* name)
{
    int i;

    /* find reserve partition */
    for (i = 0; i < PART_NUM; i++) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"name = %s\n", PartInfo[i].name);  //====================debug
        if (0 == strcmp(name, PartInfo[i].name)){
            MSDC_DBG_PRINT(MSDC_DEBUG,"size = %llu\n", PartInfo[i].size);//=======================debug
            return &PartInfo[i];
        }
    }

    return NULL;
}
static u32 msdc_get_other_capacity(void)
{
    u32 device_other_capacity = 0;
	device_other_capacity = ext_csd[EXT_CSD_BOOT_SIZE_MULT]* 128 * 1024
                + ext_csd[EXT_CSD_BOOT_SIZE_MULT] * 128 * 1024
                + ext_csd[EXT_CSD_RPMB_SIZE_MULT] * 128 * 1024
                + ext_csd[EXT_CSD_GP1_SIZE_MULT + 2] * 256 * 256
                + ext_csd[EXT_CSD_GP1_SIZE_MULT + 1] * 256
                + ext_csd[EXT_CSD_GP1_SIZE_MULT + 0]
                + ext_csd[EXT_CSD_GP2_SIZE_MULT + 2] * 256 * 256
                + ext_csd[EXT_CSD_GP2_SIZE_MULT + 1] * 256
                + ext_csd[EXT_CSD_GP2_SIZE_MULT + 0]
                + ext_csd[EXT_CSD_GP3_SIZE_MULT + 2] * 256 * 256
                + ext_csd[EXT_CSD_GP3_SIZE_MULT + 1] * 256
                + ext_csd[EXT_CSD_GP3_SIZE_MULT + 0]
                + ext_csd[EXT_CSD_GP4_SIZE_MULT + 2] * 256 * 256
                + ext_csd[EXT_CSD_GP4_SIZE_MULT + 1] * 256
                + ext_csd[EXT_CSD_GP4_SIZE_MULT + 0];
	return device_other_capacity;
}

int msdc_get_offset(void)
{
    u32 l_offset;

//    l_offset =  MBR_START_ADDRESS_BYTE - msdc_get_other_capacity();
	l_offset =	0;

    return (l_offset >> 9);
}
EXPORT_SYMBOL(msdc_get_offset);

int msdc_get_reserve(void)
{
    u32 l_offset;
    struct excel_info* lp_excel_info;
    u32 l_otp_reserve = 0;
    u32 l_mtk_reserve = 0;

    l_offset = msdc_get_offset(); //==========check me

    lp_excel_info = msdc_reserve_part_info("bmtpool");
    if (NULL == lp_excel_info) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"can't get otp info from part_info struct\n");
        return -1;
    }

    l_mtk_reserve = (unsigned int)(lp_excel_info->start_address & 0xFFFFUL) << 8; /* unit is 512B */

    MSDC_DBG_PRINT(MSDC_DEBUG,"mtk reserve: start address = %llu\n", lp_excel_info->start_address); //============================debug
#ifdef CONFIG_MTK_EMMC_SUPPORT_OTP
    lp_excel_info = msdc_reserve_part_info("otp");
    if (NULL == lp_excel_info) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"can't get otp info from part_info struct\n");
        return -1;
    }

    l_otp_reserve = (unsigned int)(lp_excel_info->start_address & 0xFFFFUL) << 8; /* unit is 512B */

MSDC_DBG_PRINT(MSDC_DEBUG,"otp reserve: start address = %llu\n", lp_excel_info->start_address);//========================debug
    l_otp_reserve -= l_mtk_reserve;  /* the size info stored with total reserved size */
#endif

    MSDC_DBG_PRINT(MSDC_DEBUG,"total reserve: l_otp_reserve = 0x%x blocks, l_mtk_reserve = 0x%x blocks, l_offset = 0x%x blocks\n",
             l_otp_reserve, l_mtk_reserve, l_offset);

    return (l_offset + l_otp_reserve + l_mtk_reserve);
}
EXPORT_SYMBOL(msdc_get_reserve);

#if 0
// Now this method is not need for MT8127 Combo-eMMC
static bool msdc_cal_offset(struct msdc_host *host)
{
/*	u64 device_capacity = 0;
	offset =  MBR_START_ADDRESS_BYTE - msdc_get_other_capacity();
	device_capacity = msdc_get_user_capacity(host);
	if(mmc_card_blockaddr(host->mmc->card))
			offset /= 512;
    MSDC_DBG_PRINT(MSDC_DEBUG,"Address offset in USER REGION(Capacity %lld MB) is 0x%x",device_capacity/(1024*1024),offset);
    if(offset < 0) {
          MSDC_DBG_PRINT(MSDC_DEBUG,"XXX Address offset error(%d),please check MBR start address!!",(int)offset);
          BUG();
    }
*/
	offset =  0;
	return true;
}
#endif
#endif

u64 msdc_get_capacity(int get_emmc_total)
{
   u64 user_size = 0;
   u32 other_size = 0;
   u64 total_size = 0;
   int index = 0;
	for(index = 0;index < HOST_MAX_NUM;++index){
		if((mtk_msdc_host[index] != NULL) && (mtk_msdc_host[index]->hw->boot)){
		  	user_size = msdc_get_user_capacity(mtk_msdc_host[index]);
			#ifdef CONFIG_MTK_EMMC_SUPPORT
			if(get_emmc_total){
		  		if(mmc_card_mmc(mtk_msdc_host[index]->mmc->card))
			  		other_size = msdc_get_other_capacity();
			}
			#endif
		  	break;
		}
	}
   total_size = user_size + (u64)other_size;
   return total_size/512;
}
EXPORT_SYMBOL(msdc_get_capacity);

/*--------------------------------------------------------------------------*/
/* mmc_host_ops members */
/*--------------------------------------------------------------------------*/
static unsigned int msdc_command_start(struct msdc_host   *host,
                                      struct mmc_command *cmd,
                                      int                 tune,   /* not used */
                                      unsigned long       timeout)
{
    u32 base = host->base;
    u32 opcode = cmd->opcode;
    u32 rawcmd;
    u32 rawarg;
    u32 resp;
    u32 wints_cmd = MSDC_INT_CMDRDY  | MSDC_INT_RSPCRCERR  | MSDC_INT_CMDTMO  |
                    MSDC_INT_ACMDRDY | MSDC_INT_ACMDCRCERR | MSDC_INT_ACMDTMO;
    unsigned long tmo;
    unsigned long flags_lock = 0;

    /* Protocol layer does not provide response type, but our hardware needs
     * to know exact type, not just size!
     */
    if (opcode == MMC_SEND_OP_COND || opcode == SD_APP_OP_COND){
        resp = RESP_R3;
    }else if (opcode == MMC_SET_RELATIVE_ADDR || opcode == SD_SEND_RELATIVE_ADDR){
        resp = (mmc_cmd_type(cmd) == MMC_CMD_BCR) ? RESP_R6 : RESP_R1;
    }else if (opcode == MMC_FAST_IO){
        resp = RESP_R4;
    }else if (opcode == MMC_GO_IRQ_STATE){
        resp = RESP_R5;
    }else if (opcode == MMC_SELECT_CARD) {
        resp = (cmd->arg != 0) ? RESP_R1B : RESP_NONE;
        host->app_cmd_arg = cmd->arg;
        MSDC_DBG_PRINT(MSDC_DEBUG,"msdc%d select card<0x%.8x>", host->id,cmd->arg);  // select and de-select
    } else if (opcode == SD_IO_RW_DIRECT || opcode == SD_IO_RW_EXTENDED){
        resp = RESP_R1; /* SDIO workaround. */
    }else if (opcode == SD_SEND_IF_COND && (mmc_cmd_type(cmd) == MMC_CMD_BCR)){
        resp = RESP_R1;
    }else {
        switch (mmc_resp_type(cmd)) {
        case MMC_RSP_R1:
            resp = RESP_R1;
            break;
        case MMC_RSP_R1B:
            resp = RESP_R1B;
            break;
        case MMC_RSP_R2:
            resp = RESP_R2;
            break;
        case MMC_RSP_R3:
            resp = RESP_R3;
            break;
        case MMC_RSP_NONE:
        default:
            resp = RESP_NONE;
            break;
        }
    }

    cmd->error = 0;
    /* rawcmd :
     * vol_swt << 30 | auto_cmd << 28 | blklen << 16 | go_irq << 15 |
     * stop << 14 | rw << 13 | dtype << 11 | rsptyp << 7 | brk << 6 | opcode
     */
    rawcmd = opcode | msdc_rsp[resp] << 7 | host->blksz << 16;

    if (opcode == MMC_READ_MULTIPLE_BLOCK) {
        rawcmd |= (2 << 11);
        if (host->autocmd & MSDC_AUTOCMD12)
            rawcmd |= (1 << 28);
#ifdef MTK_MSDC_USE_CMD23
        else if((host->autocmd & MSDC_AUTOCMD23))
            rawcmd |= (1 << 29);
#endif /* end of MTK_MSDC_USE_CMD23 */
    } else if (opcode == MMC_READ_SINGLE_BLOCK) {
        rawcmd |= (1 << 11);
    } else if (opcode == MMC_WRITE_MULTIPLE_BLOCK) {
        rawcmd |= ((2 << 11) | (1 << 13));
        if (host->autocmd & MSDC_AUTOCMD12)
            rawcmd |= (1 << 28);
#ifdef MTK_MSDC_USE_CMD23
        else if((host->autocmd & MSDC_AUTOCMD23))
            rawcmd |= (1 << 29);
#endif /* end of MTK_MSDC_USE_CMD23 */
    } else if (opcode == MMC_WRITE_BLOCK) {
        rawcmd |= ((1 << 11) | (1 << 13));
    } else if (opcode == SD_IO_RW_EXTENDED) {
        if (cmd->data->flags & MMC_DATA_WRITE)
            rawcmd |= (1 << 13);
        if (cmd->data->blocks > 1)
            rawcmd |= (2 << 11);
        else
            rawcmd |= (1 << 11);
    } else if (opcode == SD_IO_RW_DIRECT && cmd->flags == (unsigned int)-1) {
        rawcmd |= (1 << 14);
    } else if (opcode == SD_SWITCH_VOLTAGE) {
        rawcmd |= (1 << 30);
    } else if ((opcode == SD_APP_SEND_SCR) ||
        (opcode == SD_APP_SEND_NUM_WR_BLKS) ||
        (opcode == SD_SWITCH && (mmc_cmd_type(cmd) == MMC_CMD_ADTC)) ||
        (opcode == SD_APP_SD_STATUS && (mmc_cmd_type(cmd) == MMC_CMD_ADTC)) ||
#ifdef CONFIG_ICX_MMC_BAD_BLOCK
		(opcode == MMC_GEN_CMD &&
			(mmc_cmd_type(cmd) == MMC_CMD_ADTC)) ||
#endif /*CONFIG_ICX_MMC_BAD_BLOCK*/
        (opcode == MMC_SEND_EXT_CSD && (mmc_cmd_type(cmd) == MMC_CMD_ADTC))) {
        rawcmd |= (1 << 11);
    } else if (opcode == MMC_STOP_TRANSMISSION) {
        rawcmd |= (1 << 14);
        rawcmd &= ~(0x0FFF << 16);
    }

    MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%d><0x%.8x> Arg<0x%.8x>", opcode , rawcmd, cmd->arg);

    tmo = jiffies + timeout;


    if (opcode == MMC_SEND_STATUS) {
        for (;;) {
            if (!sdc_is_cmd_busy())
                break;

            if (time_after(jiffies, tmo)) {
                MSDC_DBG_PRINT(MSDC_DEBUG,"XXX cmd_busy timeout: before CMD<%d>", opcode);
                cmd->error = (unsigned int)-ETIMEDOUT;
                msdc_reset_hw(host->id);
                return cmd->error;  /* Fix me: error handling */
            }
        }
    } else {
#ifdef CONFIG_ARCH_MT8590_ICX
        while(sdc_is_cmd_busy() || sdc_is_busy()){
            if (time_after(jiffies, tmo)) {
                ERR_MSG("XXX cmd_busy / sdc_busy timeout: before CMD<%d> Resptype<%d>", opcode, resp);
                cmd->error = (unsigned int)-ETIMEDOUT;
                msdc_reset_hw(host->id);
                return cmd->error;  /* Fix me: error handling */
            }
        }
#else/*CONFIG_ARCH_MT8590_ICX*/
        for (;;) {
            if (!sdc_is_busy())
                break;
            if (time_after(jiffies, tmo)) {
                MSDC_DBG_PRINT(MSDC_DEBUG,"XXX sdc_busy timeout: before CMD<%d>", opcode);
                cmd->error = (unsigned int)-ETIMEDOUT;
                msdc_reset_hw(host->id);
                return cmd->error;
            }
        }
#endif/*CONFIG_ARCH_MT8590_ICX*/
    }

    //MSDC_ASSERT(!in_interrupt());
    host->cmd     = cmd;
    host->cmd_rsp = resp;

    /* use polling way */
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    sdr_clr_bits(MSDC_INTEN, wints_cmd);
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);
    if((opcode == SD_IO_SEND_OP_COND) && (is_card_sdio(host))) {
        cmd->arg |= R4_18V_PRESENT;
    }
    rawarg = cmd->arg;

    sdc_send_cmd(rawcmd, rawarg);

    //end:
    return 0;  // irq too fast, then cmd->error has value, and don't call msdc_command_resp, don't tune.
}

static unsigned int msdc_command_resp_polling(struct msdc_host   *host,
        struct mmc_command *cmd,
        int                 tune,
        unsigned long       timeout)
{
    u32 base = host->base;
    u32 intsts;
    u32 resp;
    //u32 status;
    unsigned long tmo;
    //struct mmc_data   *data = host->data;
    cmd->error = 0;
    u32 cmdsts = MSDC_INT_CMDRDY  | MSDC_INT_RSPCRCERR  | MSDC_INT_CMDTMO;

#ifdef MTK_MSDC_USE_CMD23
    struct mmc_command *sbc =  NULL;
    if (host->autocmd & MSDC_AUTOCMD23){
        if (host->data && host->data->mrq && host->data->mrq->sbc)
            sbc =  host->data->mrq->sbc;

        /* autocmd interupt disabled, used polling way */
        cmdsts |= MSDC_INT_ACMDCRCERR | MSDC_INT_ACMDTMO;
    }
#endif

    resp = host->cmd_rsp;

    /*polling*/
    tmo = jiffies + timeout;
    while (1){
        if (((intsts = sdr_read32(MSDC_INT)) & cmdsts) != 0){
            /* clear all int flag */
#ifdef MTK_MSDC_USE_CMD23
            // need clear autocmd23 comand ready interrupt
            intsts &= (cmdsts | MSDC_INT_ACMDRDY);
#else
            intsts &= cmdsts;
#endif
            sdr_write32(MSDC_INT, intsts);
            break;
        }

        if (time_after(jiffies, tmo)) {
            MSDC_DBG_PRINT(MSDC_INFO,"XXX CMD<%d> polling_for_completion timeout ARG<0x%.8x>", cmd->opcode, cmd->arg);
            cmd->error = (unsigned int)-ETIMEDOUT;
            host->sw_timeout++;
            msdc_dump_info(host->id);
#ifndef CONFIG_ARCH_MT8590_ICX
            msdc_reset_hw(host->id);
#endif/*CONFIG_ARCH_MT8590_ICX*/
            goto out;
        }
    }

    /* command interrupts */
    if (intsts & cmdsts) {
#ifdef MTK_MSDC_USE_CMD23
        if ((intsts & MSDC_INT_CMDRDY) || (intsts & MSDC_INT_ACMD19_DONE))
#else
        if ((intsts & MSDC_INT_CMDRDY) || (intsts & MSDC_INT_ACMDRDY) ||
            (intsts & MSDC_INT_ACMD19_DONE))
#endif
        {
            u32 *rsp = NULL;
            rsp = &cmd->resp[0];
            switch (host->cmd_rsp) {
                case RESP_NONE:
                    break;
                case RESP_R2:
                    *rsp++ = sdr_read32(SDC_RESP3); *rsp++ = sdr_read32(SDC_RESP2);
                    *rsp++ = sdr_read32(SDC_RESP1); *rsp++ = sdr_read32(SDC_RESP0);
                    break;
                default: /* Response types 1, 3, 4, 5, 6, 7(1b) */
                    *rsp = sdr_read32(SDC_RESP0);
                    break;
            }
#ifdef CONFIG_ARCH_MT8590_ICX
        } else if (intsts & MSDC_INT_RSPCRCERR) {
            cmd->error = (unsigned int)-EIO;
            MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] XXX CMD<%d> MSDC_INT_RSPCRCERR Arg<0x%.8x> CMDBSY<0x%08x> SDCBSY<0x%08x> RSP<0x%08x> ", 
                    host->id, cmd->opcode, cmd->arg, sdc_is_cmd_busy() , sdc_is_busy(), sdr_read32(SDC_RESP0));
        } else if (intsts & MSDC_INT_CMDTMO) {
            cmd->error = (unsigned int)-ETIMEDOUT;
            MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] XXX CMD<%d> MSDC_INT_CMDTMO Arg<0x%.8x> CMDBSY<0x%08x> SDCBSY<0x%08x>\n", 
                host->id, cmd->opcode, cmd->arg, sdc_is_cmd_busy() , sdc_is_busy());
        }
#else /*CONFIG_ARCH_MT8590_ICX*/
        } else if (intsts & MSDC_INT_RSPCRCERR) {
            cmd->error = (unsigned int)-EIO;
            MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] XXX CMD<%d> MSDC_INT_RSPCRCERR Arg<0x%.8x>", host->id, cmd->opcode, cmd->arg);
            msdc_reset_hw(host->id);
        } else if (intsts & MSDC_INT_CMDTMO) {
            cmd->error = (unsigned int)-ETIMEDOUT;
            MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] XXX CMD<%d> MSDC_INT_CMDTMO Arg<0x%.8x>", host->id, cmd->opcode, cmd->arg);
            msdc_reset_hw(host->id);
        }
#endif/*CONFIG_ARCH_MT8590_ICX*/

#ifdef MTK_MSDC_USE_CMD23
        if ((sbc != NULL) && (host->autocmd & MSDC_AUTOCMD23)) {
             if (intsts & MSDC_INT_ACMDRDY) {
                  u32 *arsp = &sbc->resp[0];
                  *arsp = sdr_read32(SDC_ACMD_RESP);
             } else if (intsts & MSDC_INT_ACMDCRCERR) {
                 MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] autocmd23 crc error\n", host->id);
                  sbc->error = (unsigned int)-EIO;
                  cmd->error = (unsigned int)-EIO; // record the error info in current cmd struct
                  //host->error |= REQ_CMD23_EIO;
#ifndef CONFIG_ARCH_MT8590_ICX
                  msdc_reset_hw(host->id);
#endif/*CONFIG_ARCH_MT8590_ICX*/
             } else if (intsts & MSDC_INT_ACMDTMO) {
                 MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] autocmd23 to error\n", host->id);
                  sbc->error =(unsigned int)-ETIMEDOUT;
                  cmd->error = (unsigned int)-ETIMEDOUT;  // record the error info in current cmd struct
                  //host->error |= REQ_CMD23_TMO;
#ifndef CONFIG_ARCH_MT8590_ICX
                  msdc_reset_hw(host->id);
#endif/*CONFIG_ARCH_MT8590_ICX*/
             }
        }
#endif /* end of MTK_MSDC_USE_CMD23 */
    }

#ifdef CONFIG_ARCH_MT8590_ICX
    if((host->cmd_rsp == RESP_R1B)
    && (cmd->error != 0 || cmd->opcode == MMC_STOP_TRANSMISSION)){
		if (cmd->opcode == MMC_ERASE) 		/* Erase */
	        tmo = jiffies + CMD_ERASE_TMO;
		else								/* Other Command */
	        tmo = jiffies + CMD_BUSY_TMO;
        while(sdc_is_cmd_busy() || sdc_is_busy()){
            if (time_after(jiffies, tmo)) {
                ERR_MSG("CMD<%d> Busy Timeout",  cmd->opcode);
                goto out;
            }
        }
    }
#endif /*CONFIG_ARCH_MT8590_ICX*/
out:

#ifdef CONFIG_ARCH_MT8590_ICX
    if(cmd->error != 0){
        printk(KERN_ERR "[MSDC%u] CMD<%d> Arg<0x%.8x> error<%d>\n", host->id, cmd->opcode, cmd->arg, cmd->error);
        msdc_reset_hw(host->id);
    }
#endif /*CONFIG_ARCH_MT8590_ICX*/
    host->cmd = NULL;

    return cmd->error;
}
#if 0
static unsigned int msdc_command_resp(struct msdc_host   *host,
                                      struct mmc_command *cmd,
                                      int                 tune,
                                      unsigned long       timeout)
{
    u32 base = host->base;
    u32 opcode = cmd->opcode;
    //u32 resp = host->cmd_rsp;
    //u32 tmo;
    //u32 intsts;

    spin_unlock(&host->lock);
    if(!wait_for_completion_timeout(&host->cmd_done, 10*timeout)){
        MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> wait_for_completion timeout ARG<0x%.8x>", opcode, cmd->arg);
        host->sw_timeout++;
        msdc_dump_info(host->id);
        cmd->error = (unsigned int)-ETIMEDOUT;
        msdc_reset_hw(host->id);
    }
    spin_lock(&host->lock);

    sdr_clr_bits(MSDC_INTEN, wints_cmd);
    host->cmd = NULL;
    /* if (resp == RESP_R1B) {
        while ((sdr_read32(MSDC_PS) & 0x10000) != 0x10000);
    } */

    return cmd->error;
}
#endif

unsigned int msdc_do_command(struct msdc_host   *host,
                                      struct mmc_command *cmd,
                                      int                 tune,
                                      unsigned long       timeout)
{
	if((cmd->opcode == MMC_GO_IDLE_STATE) && (host->hw->host_function == MSDC_SD)){
		mdelay(10);
	}

    if (msdc_command_start(host, cmd, tune, timeout)) {
        goto end;
    }

    if (msdc_command_resp_polling(host, cmd, tune, timeout)) {
        goto end;
    }
	
end:	
    MSDC_DBG_PRINT(MSDC_DEBUG,"        return<%d> resp<0x%.8x>", cmd->error, cmd->resp[0]); 
    return cmd->error;
}

/* The abort condition when PIO read/write
   tmo:
*/
static int msdc_pio_abort(struct msdc_host *host, struct mmc_data *data, unsigned long tmo)
{
    int  ret = 0;
    u32  base = host->base;

    if (atomic_read(&host->abort)) {
        ret = 1;
    }

    if (time_after(jiffies, tmo)) {
        data->error = (unsigned int)-ETIMEDOUT;
        MSDC_DBG_PRINT(MSDC_DEBUG,"XXX PIO Data Timeout: CMD<%d>", host->mrq->cmd->opcode);
        msdc_dump_info(host->id);
        ret = 1;
    }

    if(ret) {
        msdc_reset_hw(host->id);
        MSDC_DBG_PRINT(MSDC_DEBUG,"msdc pio find abort");
    }
    return ret;
}

/*
   Need to add a timeout, or WDT timeout, system reboot.
*/
// pio mode data read/write
int msdc_pio_read(struct msdc_host *host, struct mmc_data *data)
{
    struct scatterlist *sg = data->sg;
    u32  base = host->base;
    u32  num = data->sg_len;
    u32 *ptr;
    u8  *u8ptr;
    u32  left = 0;
    u32  count, size = 0;
    u32  wints = MSDC_INTEN_DATTMO | MSDC_INTEN_DATCRCERR | MSDC_INTEN_XFER_COMPL;
	u32  ints = 0;
	bool get_xfer_done = 0;
    unsigned long tmo = jiffies + DAT_TIMEOUT;
    struct page *hmpage=NULL;
    int i, subpage,totalpages=0;
    int flag=0;
    unsigned int kaddr[DIV_ROUND_UP(MAX_SGMT_SZ,PAGE_SIZE)];

    //sdr_clr_bits(MSDC_INTEN, wints);
    while (1) {
        if(!get_xfer_done){
            ints = sdr_read32(MSDC_INT);
            ints &= wints;
            sdr_write32(MSDC_INT,ints);
        }
        if(ints & MSDC_INT_DATTMO){
            data->error = (unsigned int)-ETIMEDOUT;
            msdc_reset_hw(host->id);
            break;
        } else if(ints & MSDC_INT_DATCRCERR){
            data->error = (unsigned int)-EIO;
            msdc_reset_hw(host->id);
            break;
        } else if(ints & MSDC_INT_XFER_COMPL){
            get_xfer_done = 1;
            if((num == 0) && (left == 0))
                break;
        }
        if(msdc_pio_abort(host, data, tmo))
                goto end;
        if((num == 0) && (left == 0))
            continue;
        left = sg_dma_len(sg);
        ptr = sg_virt(sg);
        flag = 0;

        if(ptr==NULL||(PageHighMem((struct page *)(sg->page_link & ~0x3))))
        {
            hmpage = (struct page *)(sg->page_link & ~0x3);
            totalpages = DIV_ROUND_UP((left+sg->offset), PAGE_SIZE);
            subpage = (left + sg->offset)%PAGE_SIZE;

            if(subpage!=0|| (sg->offset!=0))
                N_MSG(OPS, "msdc0: This read size or start not align %x,%x, hmpage %x",subpage,left,(unsigned int)hmpage);


            for(i=0;i< totalpages;i++)
            {
                kaddr[i] = (unsigned int)kmap(hmpage + i);
                if(i>0)
                {
                    if((kaddr[i]-kaddr[i-1])!=PAGE_SIZE)
                    {
                        //printk(KERN_ERR "msdc0: kmap not continous %x %x %x \n",left,kaddr[i],kaddr[i-1]);
                        flag =1;
                    }
                }
                if(!kaddr[i])
                    MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] msdc0:kmap failed %x", host->id,kaddr[i]);

            }


            ptr = sg_virt(sg);

            if(ptr==NULL)
                MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] sg_virt %x", host->id, ptr);


            if (flag==1)  // High memory and more than 1 va address va and  not continous
            {
                for(i=0;i<totalpages;i++)
                {
                    left = PAGE_SIZE;
                    ptr = (u32*)kaddr[i];

                    if(i==0)
                    {
                        left = PAGE_SIZE-sg->offset;
                        ptr = (u32*)(kaddr[i]+sg->offset);
                    }
                    if(subpage!=0&&(i==(totalpages-1)))
                    {
                        left = subpage;
                    }


                    while (left) {
                        if ((left >=  MSDC_FIFO_THD) && (msdc_rxfifocnt() >= MSDC_FIFO_THD)) {
                            count = MSDC_FIFO_THD >> 2;
                            do {
                                *ptr++ = msdc_fifo_read32();
                            } while (--count);
                            left -= MSDC_FIFO_THD;
                        } else if ((left < MSDC_FIFO_THD) && msdc_rxfifocnt() >= left) {
                            while (left > 3) {
                                *ptr++ = msdc_fifo_read32();
                                left -= 4;
                            }

                            u8ptr = (u8 *)ptr;
                            while(left) {
                                * u8ptr++ = msdc_fifo_read8();
                                left--;
                            }
                        }else {
                            ints = sdr_read32(MSDC_INT);

                            if ((ints & MSDC_INT_DATCRCERR) || (ints & MSDC_INT_DATTMO)) {
                                if (ints & MSDC_INT_DATCRCERR){
                                    MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT CRC error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                                    data->error = (unsigned int)-EIO;
                                }
                                if (ints & MSDC_INT_DATTMO){
                                    MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT TMO error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                                    data->error = (unsigned int)-ETIMEDOUT;
                                }
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
                                if ((!sdio_enable_tune) && ((host->hw->host_function != MSDC_SDIO)
									|| (atomic_read(&host->ot_work.autok_done) != 0)
									|| (host->mclk <= 50*1000*1000)))   // auto-K have done or finished
                                {
                                    msdc_dump_info(host->id);
                                }
#endif
                                sdr_write32(MSDC_INT, ints);
                                msdc_reset_hw(host->id);
                                goto end;
                            }
                        }

                        if (msdc_pio_abort(host, data, tmo)) {
                            goto end;
                        }
                    }
                }
            }

        }
         while (left) {
            if ((left >=  MSDC_FIFO_THD) && (msdc_rxfifocnt() >= MSDC_FIFO_THD)) {
                count = MSDC_FIFO_THD >> 2;
                do {
                    *ptr++ = msdc_fifo_read32();
                } while (--count);
                left -= MSDC_FIFO_THD;
            } else if ((left < MSDC_FIFO_THD) && msdc_rxfifocnt() >= left) {
                while (left > 3) {
                    *ptr++ = msdc_fifo_read32();
                    left -= 4;
                }

                u8ptr = (u8 *)ptr;
                while(left) {
                    * u8ptr++ = msdc_fifo_read8();
                    left--;
                }
            }else {
                ints = sdr_read32(MSDC_INT);

                if ((ints & MSDC_INT_DATCRCERR) || (ints & MSDC_INT_DATTMO)) {
                    if (ints & MSDC_INT_DATCRCERR){
                        MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT CRC error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                        data->error = (unsigned int)-EIO;
                   }
                   if (ints & MSDC_INT_DATTMO){
                        MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT TMO error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                        data->error = (unsigned int)-ETIMEDOUT;
                   }

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
                   if ((!sdio_enable_tune) && ((host->hw->host_function != MSDC_SDIO)
				   	    || (atomic_read(&host->ot_work.autok_done) != 0)
				   	    || (host->mclk <= 50*1000*1000)))   // auto-K have done or finished
                   {
                       msdc_dump_info(host->id);
                   }
#endif
                   sdr_write32(MSDC_INT, ints);
                   msdc_reset_hw(host->id);
                   goto end;
               }
            }

            if (msdc_pio_abort(host, data, tmo)) {
                goto end;
            }
        }
        if(hmpage !=NULL)
        {
            //printk(KERN_ERR "read msdc0:unmap %x\n", hmpage);
            for(i=0;i< totalpages;i++)
            kunmap(hmpage+i);

            hmpage = NULL;
        }
        size += sg_dma_len(sg);
        sg = sg_next(sg);
        num--;
    }
end:
    if(hmpage !=NULL)
    {
        for(i=0;i< totalpages;i++)
        kunmap(hmpage + i);
        //printk(KERN_ERR "msdc0 read unmap:\n");
    }
    data->bytes_xfered += size;
    MSDC_DBG_PRINT(MSDC_DEBUG,"        PIO Read<%d>bytes", size);

    //sdr_clr_bits(MSDC_INTEN, wints);
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
    if ((is_card_sdio(host)) && (atomic_read(&host->ot_work.autok_done) == 0))   // auto-K have not done or finished
        return data->error;
#endif

    if(data->error)
		MSDC_DBG_PRINT(MSDC_DEBUG,"read pio data->error<%d> left<%d> size<%d>", data->error, left, size);
    return data->error;
}

/* please make sure won't using PIO when size >= 512
   which means, memory card block read/write won't using pio
   then don't need to handle the CMD12 when data error.
*/
int msdc_pio_write(struct msdc_host* host, struct mmc_data *data)
{
    u32  base = host->base;
    struct scatterlist *sg = data->sg;
    u32  num = data->sg_len;
    u32 *ptr;
    u8  *u8ptr;
    u32  left;
    u32  count, size = 0;
    u32  wints = MSDC_INTEN_DATTMO | MSDC_INTEN_DATCRCERR | MSDC_INTEN_XFER_COMPL;
    bool get_xfer_done = 0;
    unsigned long tmo = jiffies + DAT_TIMEOUT;
    u32 ints = 0;
    struct page *hmpage = NULL;
    int i, totalpages=0;
    int flag,subpage=0;
    unsigned int kaddr[DIV_ROUND_UP(MAX_SGMT_SZ,PAGE_SIZE)];

    //sdr_clr_bits(MSDC_INTEN, wints);
    while (1) {
        if(!get_xfer_done){
            ints = sdr_read32(MSDC_INT);
            ints &= wints;
            sdr_write32(MSDC_INT,ints);
        }
        if(ints & MSDC_INT_DATTMO){
            data->error = (unsigned int)-ETIMEDOUT;
            msdc_reset_hw(host->id);
            break;
        }
        else if(ints & MSDC_INT_DATCRCERR){
            data->error = (unsigned int)-EIO;
            msdc_reset_hw(host->id);
            break;
        }
        else if(ints & MSDC_INT_XFER_COMPL){
            get_xfer_done = 1;
            if((num == 0) && (left == 0))
               break;
        }
        if(msdc_pio_abort(host, data, tmo))
            goto end;
        if((num == 0) && (left == 0))
            continue;
        left = sg_dma_len(sg);
        ptr = sg_virt(sg);

        flag = 0;
        // High memory must kmap, if already mapped, only add counter
        if(ptr==NULL||(PageHighMem((struct page *)(sg->page_link & ~0x3))))
        {
            hmpage = (struct page *)(sg->page_link & ~0x3);
            totalpages = DIV_ROUND_UP(left+sg->offset, PAGE_SIZE);
            subpage = (left+sg->offset)%PAGE_SIZE;


            if( (subpage!=0)|| (sg->offset!=0))
                N_MSG(OPS, "msdc0: This write size or start not align %d,%d, hmpage %x,sg offset %x\n",subpage,left,(unsigned int)hmpage,sg->offset);


            // Kmap all need pages,
            for(i=0;i< totalpages;i++)
            {
                kaddr[i] = (unsigned int)kmap(hmpage + i);
                if(i>0)
                {
                    if(kaddr[i]-kaddr[i-1]!=PAGE_SIZE)
                    {
                    //printk(KERN_ERR "msdc0:w kmap not continous %x ,%x, %x\n",left,kaddr[i],kaddr[i-1]);
                    flag =1;
                    }
                }
                if(!kaddr[i])
                    MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] kmap failed %x\n", host->id,kaddr[i]);
            }

            ptr = sg_virt(sg);

            if(ptr==NULL)
                MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] :write sg_virt %x\n",host->id, ptr);


            // High memory and more than 1 va address va may be not continous
            if (flag==1)
            {
                for(i=0;i< totalpages;i++)
                {

                    left = PAGE_SIZE;
                    ptr = (u32*)kaddr[i];

                    if(i==0)
                    {
                        left = PAGE_SIZE-sg->offset;
                        ptr = (u32*)(kaddr[i]+sg->offset);
                    }
                    if (subpage!=0 && (i==(totalpages-1)))
                    {
                        left = subpage;
                    }

                    while (left) {
                        if (left >= MSDC_FIFO_SZ && msdc_txfifocnt() == 0) {
                            count = MSDC_FIFO_SZ >> 2;
                            do {
                                msdc_fifo_write32(*ptr); ptr++;
                            } while (--count);
                            left -= MSDC_FIFO_SZ;
                        } else if (left < MSDC_FIFO_SZ && msdc_txfifocnt() == 0) {
                            while (left > 3) {
                                msdc_fifo_write32(*ptr); ptr++;
                                left -= 4;
                            }
                            u8ptr = (u8*)ptr;
                            while(left){
                                msdc_fifo_write8(*u8ptr);    u8ptr++;
                                left--;
                            }
                        } else {
                            ints = sdr_read32(MSDC_INT);

                            if ((ints & MSDC_INT_DATCRCERR) || (ints & MSDC_INT_DATTMO)) {
                                if (ints & MSDC_INT_DATCRCERR){
                                    MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT CRC error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                                    data->error = (unsigned int)-EIO;
                                }
                                if (ints & MSDC_INT_DATTMO){
                                    MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT TMO error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                                    data->error = (unsigned int)-ETIMEDOUT;
                                }

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
                                if ((!sdio_enable_tune) && ((host->hw->host_function != MSDC_SDIO)
									|| (atomic_read(&host->ot_work.autok_done) != 0)
									|| (host->mclk <= 50*1000*1000)))   // auto-K have done or finished
                                {
                                    msdc_dump_info(host->id);
                                }
#endif
                                sdr_write32(MSDC_INT, ints);
                                msdc_reset_hw(host->id);
                                goto end;
                            }
                        }

                        if (msdc_pio_abort(host, data, tmo)) {
                            goto end;
                        }
                    }
                }
            }
        }
        while (left) {
           if (left >= MSDC_FIFO_SZ && msdc_txfifocnt() == 0) {
               count = MSDC_FIFO_SZ >> 2;
               do {
                  msdc_fifo_write32(*ptr); ptr++;
               } while (--count);
               left -= MSDC_FIFO_SZ;
           } else if (left < MSDC_FIFO_SZ && msdc_txfifocnt() == 0) {
               while (left > 3) {
                   msdc_fifo_write32(*ptr); ptr++;
                   left -= 4;
               }

               u8ptr = (u8*)ptr;
               while(left){
                  msdc_fifo_write8(*u8ptr);  u8ptr++;
                  left--;
               }
           }else {
                ints = sdr_read32(MSDC_INT);

                if ((ints & MSDC_INT_DATCRCERR) || (ints & MSDC_INT_DATTMO)) {
                    if (ints & MSDC_INT_DATCRCERR){
                        MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT CRC error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                        data->error = (unsigned int)-EIO;
                   }
                   if (ints & MSDC_INT_DATTMO){
                        MSDC_TRC_PRINT(MSDC_INFO,"[msdc%d] DAT TMO error (0x%x), Left DAT: %d bytes\n",  host->id, ints, left);
                        data->error = (unsigned int)-ETIMEDOUT;
                   }

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
                   if ((!sdio_enable_tune) && ((host->hw->host_function != MSDC_SDIO)
				   	|| (atomic_read(&host->ot_work.autok_done) != 0)
				   	|| (host->mclk <= 50*1000*1000)))   // auto-K have done or finished
                   {
                       msdc_dump_info(host->id);
                   }
#endif
                   sdr_write32(MSDC_INT, ints);
                   msdc_reset_hw(host->id);
                   goto end;
               }
           }

           if (msdc_pio_abort(host, data, tmo)) {
               goto end;
           }
        }
        if(hmpage!=NULL)
        {
            for(i=0;i< totalpages;i++)
            kunmap(hmpage + i);

            hmpage = NULL;

        }
        size += sg_dma_len(sg);
        sg = sg_next(sg);
        num--;
    }
end:
    if(hmpage !=NULL)
    {
        for(i=0;i< totalpages;i++)
        kunmap(hmpage + i);
        printk(KERN_ERR "msdc0 write unmap 0x%x:\n",left);
    }
    data->bytes_xfered += size;
    N_MSG(FIO, "        PIO Write<%d>bytes", size);

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
    if ((is_card_sdio(host)) && (atomic_read(&host->ot_work.autok_done) == 0))   // auto-K have not done or finished
        return data->error;
#endif

    if(data->error) //MSDC_ERR_PRINT(MSDC_ERROR,"write pio data->error<%d>", data->error);
        MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] write pio data->error<%d> left<%d> size<%d>", host->id,data->error, left, size);

    //sdr_clr_bits(MSDC_INTEN, wints);
    return data->error;
}

#if 0
// DMA resume / start / stop
static void msdc_dma_resume(struct msdc_host *host)
{
    u32 base = host->base;

    sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_RESUME, 1);

    MSDC_DBG_PRINT(MSDC_DMA, "DMA resume");
}
#endif

static void msdc_dma_start(struct msdc_host *host)
{
    unsigned long flags_lock = 0;
    u32 base = host->base;
    u32 wints = MSDC_INTEN_XFER_COMPL | MSDC_INTEN_DATTMO | MSDC_INTEN_DATCRCERR ;

    /* handle autocmd12 error in msdc_irq */
    if(host->autocmd & MSDC_AUTOCMD12)
		wints |= MSDC_INT_ACMDCRCERR | MSDC_INT_ACMDTMO | MSDC_INT_ACMDRDY;
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    sdr_set_bits(MSDC_INTEN, wints);
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);
    mb();
    sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_START, 1);

    MSDC_DBG_PRINT(MSDC_DMA,"DMA start");
}


static void msdc_dma_stop(struct msdc_host *host)
{
    unsigned long     flags_lock = 0;
    u32 base = host->base;
    int retry = 500;
    int count = 1000;
    //u32 retries=500;
    u32 wints = MSDC_INTEN_XFER_COMPL | MSDC_INTEN_DATTMO | MSDC_INTEN_DATCRCERR ;
    /* handle autocmd12 error in msdc_irq */
    if(host->autocmd & MSDC_AUTOCMD12)
        wints |= MSDC_INT_ACMDCRCERR | MSDC_INT_ACMDTMO | MSDC_INT_ACMDRDY;
    MSDC_DBG_PRINT(MSDC_DMA,"DMA status: 0x%.8x",sdr_read32(MSDC_DMA_CFG));
    //while (sdr_read32(MSDC_DMA_CFG) & MSDC_DMA_CFG_STS);

    sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_STOP, 1);
    //while (sdr_read32(MSDC_DMA_CFG) & MSDC_DMA_CFG_STS);
    msdc_retry((sdr_read32(MSDC_DMA_CFG) & MSDC_DMA_CFG_STS),retry,count,host->id);
    if(retry == 0){
		MSDC_ERR_PRINT(MSDC_ERROR,"[MSDC%u] !!ASSERT!!", host->id);
    }
    mb();
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    sdr_clr_bits(MSDC_INTEN, wints); /* Not just xfer_comp */
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);
    MSDC_DBG_PRINT(MSDC_DMA,"DMA stop");
}

#if 0
/* dump a gpd list */
static void msdc_dma_dump(struct msdc_host *host, struct msdc_dma *dma)
{
    gpd_t *gpd = dma->gpd;
    bd_t   *bd = dma->bd;
    bd_t   *ptr;
    int i = 0;
    int p_to_v;

    if (dma->mode != MSDC_MODE_DMA_DESC) {
        return;
    }

    MSDC_DBG_PRINT(MSDC_DEBUG,"try to dump gpd and bd");

    /* dump gpd */
    MSDC_DBG_PRINT(MSDC_DEBUG,".gpd<0x%.8x> gpd_phy<0x%.8x>", (int)gpd, (int)dma->gpd_addr);
    MSDC_DBG_PRINT(MSDC_DEBUG,"...hwo   <%d>", gpd->hwo );
    MSDC_DBG_PRINT(MSDC_DEBUG,"...bdp   <%d>", gpd->bdp );
    MSDC_DBG_PRINT(MSDC_DEBUG,"...chksum<0x%.8x>", gpd->chksum );
    //MSDC_DBG_PRINT(MSDC_DEBUG,"...intr  <0x%.8x>", gpd->intr );
    MSDC_DBG_PRINT(MSDC_DEBUG,"...next  <0x%.8x>", (int)gpd->next );
    MSDC_DBG_PRINT(MSDC_DEBUG,"...ptr   <0x%.8x>", (int)gpd->ptr );
    MSDC_DBG_PRINT(MSDC_DEBUG,"...buflen<0x%.8x>", gpd->buflen );
    //MSDC_DBG_PRINT(MSDC_DEBUG,"...extlen<0x%.8x>", gpd->extlen );
    //MSDC_DBG_PRINT(MSDC_DEBUG,"...arg   <0x%.8x>", gpd->arg );
    //MSDC_DBG_PRINT(MSDC_DEBUG,"...blknum<0x%.8x>", gpd->blknum );
    //MSDC_DBG_PRINT(MSDC_DEBUG,"...cmd   <0x%.8x>", gpd->cmd );

    /* dump bd */
    MSDC_DBG_PRINT(MSDC_DEBUG,".bd<0x%.8x> bd_phy<0x%.8x> gpd_ptr<0x%.8x>", (int)bd, (int)dma->bd_addr, (int)gpd->ptr);
    ptr = bd;
    p_to_v = ((u32)bd - (u32)dma->bd_addr);
    while (1) {
        MSDC_DBG_PRINT(MSDC_DEBUG,".bd[%d]", i); i++;
        MSDC_DBG_PRINT(MSDC_DEBUG,"...eol   <%d>", ptr->eol );
        MSDC_DBG_PRINT(MSDC_DEBUG,"...chksum<0x%.8x>", ptr->chksum );
        //MSDC_DBG_PRINT(MSDC_DEBUG,"...blkpad<0x%.8x>", ptr->blkpad );
        //MSDC_DBG_PRINT(MSDC_DEBUG,"...dwpad <0x%.8x>", ptr->dwpad );
        MSDC_DBG_PRINT(MSDC_DEBUG,"...next  <0x%.8x>", (int)ptr->next );
        MSDC_DBG_PRINT(MSDC_DEBUG,"...ptr   <0x%.8x>", (int)ptr->ptr );
        MSDC_DBG_PRINT(MSDC_DEBUG,"...buflen<0x%.8x>", (int)ptr->buflen );

        if (ptr->eol == 1) {
            break;
        }

        /* find the next bd, virtual address of ptr->next */
        /* don't need to enable when use malloc */
        //MSDC_ASSERT( (ptr->next + p_to_v)==(ptr+1) );
        //MSDC_DBG_PRINT(MSDC_DEBUG,".next bd<0x%.8x><0x%.8x>", (ptr->next + p_to_v), (ptr+1));
        ptr++;
    }

    MSDC_DBG_PRINT(MSDC_DEBUG,"dump gpd and bd finished");
}
#endif

/* calc checksum */
static u8 msdc_dma_calcs(u8 *buf, u32 len)
{
    u32 i, sum = 0;
    for (i = 0; i < len; i++) {
        sum += buf[i];
    }
    return 0xFF - (u8)sum;
}

#ifdef MSDC_DMA_BOUNDARY_LIMITAION

#define MSDC_DMA_BOUNDARY_SIZE                       (2048)
#define MSDC_DMA_START_ADDRESS_ALIGNMENT             (0)
#define MSDC_DMA_NOT_EXCEED_BOUNDARY                 (0)
#define MSDC_DMA_ACROSS_BOUNDARY                     (1)

u32 msdc_dma_address_check(u32 start, u32 len)
{
    /* mask bit0-1 */
    start &= (~0x3);

    /* two type of violation 2k boundary will be checked */
    if (0 == start % 64)
        return MSDC_DMA_START_ADDRESS_ALIGNMENT;

    if (len > (MSDC_DMA_BOUNDARY_SIZE - (start & 0x7FF))){
        /* cross boundary */
        return MSDC_DMA_ACROSS_BOUNDARY;
    }

    return MSDC_DMA_NOT_EXCEED_BOUNDARY;
}
#endif

/* gpd bd setup + dma registers */
static int msdc_dma_config(struct msdc_host *host, struct msdc_dma *dma)
{
    u32 base = host->base;
    u32 sglen = dma->sglen;
    //u32 i, j, num, bdlen, arg, xfersz;
    u32 j, num, bdlen;
    u32 dma_address, dma_len;
    u8  blkpad, dwpad, chksum;
    struct scatterlist *sg = dma->sg;
    gpd_t *gpd;
    bd_t *bd;
#ifdef MSDC_DMA_BOUNDARY_LIMITAION
    u32 ret;
    u32 dma_address_tmp, dma_len_tmp;
#endif

    switch (dma->mode) {
    case MSDC_MODE_DMA_BASIC:
#if defined(FEATURE_MET_MMC_INDEX)
		met_mmc_bdnum = 1;
#endif

        MSDC_ASSERT(dma->xfersz < 65536);
        MSDC_ASSERT(dma->sglen == 1);
        dma_address = sg_dma_address(sg);
        dma_len = sg_dma_len(sg);
        sdr_write32(MSDC_DMA_SA, dma_address);

        sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_LASTBUF, 1);
        sdr_write32(MSDC_DMA_LEN, dma_len);
        sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_BRUSTSZ, dma->burstsz);
        sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_MODE, 0);

#ifdef CONFIG_EMMC_50_FEATURE
        sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_AXI_WRAP_CKEN, 1);
#endif


        break;
    case MSDC_MODE_DMA_DESC:
        blkpad = (dma->flags & DMA_FLAG_PAD_BLOCK) ? 1 : 0;
        dwpad  = (dma->flags & DMA_FLAG_PAD_DWORD) ? 1 : 0;
        chksum = (dma->flags & DMA_FLAG_EN_CHKSUM) ? 1 : 0;

        /* calculate the required number of gpd */
        num = (sglen + MAX_BD_PER_GPD - 1) / MAX_BD_PER_GPD;
        MSDC_ASSERT(num == 1);

        gpd = dma->gpd;
        bd  = dma->bd;
        bdlen = sglen;

#if defined(FEATURE_MET_MMC_INDEX)
	met_mmc_bdnum = bdlen;
#endif

        /* modify gpd*/
        //gpd->intr = 0;
        gpd->hwo = 1;  /* hw will clear it */
        gpd->bdp = 1;
        gpd->chksum = 0;  /* need to clear first. */
        gpd->chksum = (chksum ? msdc_dma_calcs((u8 *)gpd, 16) : 0);

        /* modify bd*/
        for (j = 0; j < bdlen; j++) {
#ifdef MSDC_DMA_VIOLATION_DEBUG
            if(g_dma_debug[host->id] && (msdc_latest_operation_type[host->id] == OPER_TYPE_READ)){
               MSDC_DBG_PRINT(MSDC_DEBUG,"[%s] msdc%d do write 0x10000\n", __func__, host->id);
               dma_address = 0x10000;
            }
			else{
               dma_address = sg_dma_address(sg);
            }
#else
            dma_address = sg_dma_address(sg);
#endif

            dma_len = sg_dma_len(sg);

#ifdef MSDC_DMA_BOUNDARY_LIMITAION
           /* just for MT6582 */
           ret =  msdc_dma_address_check(dma_address, dma_len);
           if (ret == MSDC_DMA_ACROSS_BOUNDARY){
               /* add debug info */
               MSDC_DBG_PRINT(MSDC_DMA,"across 2k boundary; start = 0x%x, len = %d\n", dma_address, dma_len);

               /* need spilt the BD to BD_1, BD_2,
                * rule: make sure the start address of BD_2 is 2K boundary */
               dma_len_tmp = MSDC_DMA_BOUNDARY_SIZE - (dma_address & 0x7FF);
               msdc_init_bd(&bd[j], blkpad, dwpad, dma_address, dma_len_tmp);

               MSDC_DBG_PRINT(MSDC_DMA,"BD_1: start = 0x%x, len = %d\n", dma_address, dma_len_tmp);

               bd[j].eol = 0;
               bd[j].chksum = 0; /* checksume need to clear first */
               bd[j].chksum = (chksum ? msdc_dma_calcs((u8 *)(&bd[j]), 16) : 0);

               j += 1;
               bdlen += 1;

               dma_address_tmp = dma_address + dma_len_tmp;
               dma_len_tmp = dma_len - dma_len_tmp;
               msdc_init_bd(&bd[j], blkpad, dwpad, dma_address_tmp, dma_len_tmp);

               MSDC_DBG_PRINT(MSDC_DMA,"BD_2: start = 0x%x, len = %d\n", dma_address_tmp, dma_len_tmp);

               if(j == bdlen - 1) {
                   bd[j].eol = 1;     	/* the last bd */
               } else {
                   bd[j].eol = 0;
               }
               bd[j].chksum = 0; /* checksume need to clear first */
               bd[j].chksum = (chksum ? msdc_dma_calcs((u8 *)(&bd[j]), 16) : 0);
           }
		   else {
               /* if no need change, take the old way */
               msdc_init_bd(&bd[j], blkpad, dwpad, dma_address, dma_len);

               if(j == bdlen - 1) {
                   bd[j].eol = 1;     	/* the last bd */
               }
			   else {
                   bd[j].eol = 0;
               }
               bd[j].chksum = 0; /* checksume need to clear first */
               bd[j].chksum = (chksum ? msdc_dma_calcs((u8 *)(&bd[j]), 16) : 0);
           }
#else
           msdc_init_bd(&bd[j], blkpad, dwpad, dma_address, dma_len);

           if(j == bdlen - 1) {
               bd[j].eol = 1;     	/* the last bd */
           }
		   else {
               bd[j].eol = 0;
           }
           bd[j].chksum = 0; /* checksume need to clear first */
           bd[j].chksum = (chksum ? msdc_dma_calcs((u8 *)(&bd[j]), 16) : 0);
#endif

            sg++;
        }
#ifdef MSDC_DMA_VIOLATION_DEBUG
        if(g_dma_debug[host->id] && (msdc_latest_operation_type[host->id] == OPER_TYPE_READ))
             g_dma_debug[host->id] = 0;
#endif

        dma->used_gpd += 2;
        dma->used_bd += bdlen;

        sdr_set_field(MSDC_DMA_CFG, MSDC_DMA_CFG_DECSEN, chksum);
        sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_BRUSTSZ, dma->burstsz);
        sdr_set_field(MSDC_DMA_CTRL, MSDC_DMA_CTRL_MODE, 1);

        sdr_write32(MSDC_DMA_SA, (u32)dma->gpd_addr);

#ifdef CONFIG_EMMC_50_FEATURE
		sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_AXI_WRAP_CKEN, 1);
#endif
        break;

    default:
        break;
    }

    MSDC_DBG_PRINT(MSDC_DMA,"DMA_CTRL = 0x%x", sdr_read32(MSDC_DMA_CTRL));
    MSDC_DBG_PRINT(MSDC_DMA,"DMA_CFG  = 0x%x", sdr_read32(MSDC_DMA_CFG));
    MSDC_DBG_PRINT(MSDC_DMA,"DMA_SA   = 0x%x", sdr_read32(MSDC_DMA_SA));

    return 0;
}

static void msdc_dma_setup(struct msdc_host *host, struct msdc_dma *dma,
    struct scatterlist *sg, unsigned int sglen)
{
#ifdef MSDC_DMA_BOUNDARY_LIMITAION
    u32 dma_address, dma_len, ret;
#endif
    u32 max_dma_len = 0;
    MSDC_ASSERT(sglen < MAX_BD_NUM); /* not support currently */

    dma->sg = sg;
    dma->flags = DMA_FLAG_EN_CHKSUM;
    //dma->flags = DMA_FLAG_NONE; /* CHECKME */
    dma->sglen = sglen;
    dma->xfersz = host->xfer_size;
    dma->burstsz = MSDC_BRUST_64B;

    if (host->hw->host_function == MSDC_SDIO)
    {
        max_dma_len = MAX_DMA_CNT_SDIO;
    }
    else
    {
        max_dma_len = MAX_DMA_CNT;
    }

    if (sglen == 1 && sg_dma_len(sg) <= max_dma_len){
#ifdef MSDC_DMA_BOUNDARY_LIMITAION
        dma_len = sg_dma_len(sg);
        dma_address = sg_dma_address(sg);

        ret = msdc_dma_address_check(dma_address, dma_len);
        if (ret == MSDC_DMA_ACROSS_BOUNDARY){
            dma->mode = MSDC_MODE_DMA_BASIC;
        } else
#endif
            dma->mode = MSDC_MODE_DMA_BASIC;
    } else {
        dma->mode = MSDC_MODE_DMA_DESC;
    }

    MSDC_DBG_PRINT(MSDC_DMA,"DMA mode<%d> sglen<%d> xfersz<%d>", dma->mode, dma->sglen, dma->xfersz);

    msdc_dma_config(host, dma);
}

/* set block number before send command */
static void msdc_set_blknum(struct msdc_host *host, u32 blknum)
{
    u32 base = host->base;

    sdr_write32(SDC_BLK_NUM, blknum);
}

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
/* get block number before send command */
static int msdc_get_blknum(struct msdc_host *host)
{
    u32 base = host->base;
    u32 blknum;

    blknum = sdr_read32(SDC_BLK_NUM);

    return blknum;
}
#endif    // MTK_SDIO30_ONLINE_TUNING_SUPPORT


#define REQ_CMD_EIO  (0x1 << 0)
#define REQ_CMD_TMO  (0x1 << 1)
#define REQ_DAT_ERR  (0x1 << 2)
#define REQ_STOP_EIO (0x1 << 3)
#define REQ_STOP_TMO (0x1 << 4)
#define REQ_CMD23_EIO (0x1 << 5)
#define REQ_CMD23_TMO (0x1 << 6)
static void msdc_restore_info(struct msdc_host *host)
{
    u32 base = host->base;
    unsigned long  flags_lock = 0;
    int retry = 3;
    mb();
    msdc_reset_hw(host->id);
    host->saved_para.msdc_cfg = host->saved_para.msdc_cfg & 0xFFFFFFDF; //force bit5(BV18SDT) to 0
    sdr_write32(MSDC_CFG,host->saved_para.msdc_cfg);

    while(retry--){
        msdc_set_mclk(host, host->saved_para.ddr, host->saved_para.hz);
        if((sdr_read32(MSDC_CFG)&0xFFFFFF9F) != (host->saved_para.msdc_cfg&0xFFFFFF9F)){
            MSDC_DBG_PRINT(MSDC_DEBUG,"msdc set_mclk is unstable (cur_cfg=%x, save_cfg=%x, cur_hz=%d, save_hz=%d).", sdr_read32(MSDC_CFG), host->saved_para.msdc_cfg, host->mclk, host->saved_para.hz);
        } else {
            break;
        }
    }

    sdr_set_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL,    host->saved_para.int_dat_latch_ck_sel); //for SDIO 3.0
    sdr_set_field(MSDC_PATCH_BIT0, MSDC_CKGEN_MSDC_DLY_SEL, host->saved_para.ckgen_msdc_dly_sel); //for SDIO 3.0
    sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr);//for SDIO 3.0
    sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr); //for SDIO 3.0
    sdr_write32(MSDC_DAT_RDDLY0,host->saved_para.ddly0);
    sdr_write32(MSDC_PAD_TUNE,host->saved_para.pad_tune);
    sdr_write32(SDC_CFG,host->saved_para.sdc_cfg);
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
	sdr_set_field(MSDC_INTEN, MSDC_INT_SDIOIRQ, host->saved_para.inten_sdio_irq); //get INTEN status for SDIO
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);

    sdr_write32(MSDC_IOCON,host->saved_para.iocon);
}

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT


static unsigned int ot_find_next_gear(u32 CRCResult, const u32 tune_wind_size, const u32 cur_gear, u32 *fTestedGear)
{
    int i;
	u32 new_gear = cur_gear;
	u32 test_gear_range = 0xFFFFFFFF >> (32 - (2 * tune_wind_size + 1));

    if(CRCResult & 0x1)	// lsb bit CRC pass, go to smaller gear
    {
        for(i = 1; i <= 2*tune_wind_size; i++)	// Scan from least gear to most gear
        {
            if(((CRCResult>>i)&1) == 0)
            {
                break;
            }
        }

        new_gear = (cur_gear + 32 - (2 * tune_wind_size + 1 - i)) & 0x1F;
    }
    else	// msb bit CRC pass or CRC fail on both side, go to bigger gear
    {
        for(i = 2*tune_wind_size; i >= 0; i--)	// Scan from most gear to least gear
        {
            if(((CRCResult>>i)&1) == 0)
            {
                break;
            }
        }

        new_gear = (cur_gear + i + 1) & 0x1F;
    }

    if(new_gear >= tune_wind_size)
        *fTestedGear |= (test_gear_range << (new_gear - tune_wind_size));
    else
        *fTestedGear |= (test_gear_range >> (tune_wind_size - new_gear));

	xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s], cur_gear = 0x%x, new_gear = 0x%x, tune_wind_size = 0x%x, CRCResult = 0x%x\n", __func__, cur_gear, new_gear, tune_wind_size, CRCResult);

    return new_gear;
}

//static int ot_do_command(struct msdc_host *host, struct mmc_command *cmd, u32 rawcmd, u32 rawarg, u32 *pintsts);

static int ot_recover_device(struct msdc_host *host, unsigned fn, unsigned addr)
{
#if 0
    u32 base = host->base;

    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "Enter [%s]\n", __func__);

    sdr_set_field(MSDC_CFG, MSDC_CFG_CKPDN, 1); // Clock is free running

    msleep(1);

    sdr_set_field(MSDC_CFG, MSDC_CFG_CKPDN, 0); // Clock is gated to 0 if no command or data is transmitted.
    msdc_reset_hw(host->id);
#endif
    return 0;
}

static int ot_command_resp_polling(struct msdc_host *host, struct mmc_command *cmd, int tune, unsigned long timeout, u32 *pintsts)
{
    u32 base = host->base;

    u32 intsts;
    u32 resp;
    unsigned long tmo;

    u32 acmd53done = MSDC_INT_ACMDTMO | MSDC_INT_DATTMO | MSDC_INT_ACMD53_DONE | MSDC_INT_RSPCRCERR;
    u32 cmdsts = MSDC_INT_CMDTMO | MSDC_INT_ACMDTMO | MSDC_INT_DATTMO | MSDC_INT_ACMD53_DONE | MSDC_INT_GEAR_OUT_BOUND | MSDC_INT_ACMDCRCERR | MSDC_INT_ACMD53_FAIL | MSDC_INT_CMDRDY | MSDC_INT_RSPCRCERR;
    u32 flagTmo = MSDC_INT_ACMDTMO | MSDC_INT_DATTMO;

    resp = host->cmd_rsp;

    /*polling*/
    tmo = jiffies + timeout;

    while (1){
        if (((intsts = sdr_read32(MSDC_INT)) & acmd53done) != 0){
            /* clear all int flag */
            intsts &= cmdsts;
            sdr_write32(MSDC_INT, intsts);
            break;
        }

        if (time_after(jiffies, tmo)) {
            cmd->error = (unsigned int)-ETIMEDOUT;
            host->sw_timeout++;
            xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] SW timeout, intsts = 0x%x\n", __func__, intsts);
            msdc_dump_info(host->id);
            msdc_reset_hw(host->id);
            goto out;
        }
    }

    /* command interrupts */
    if((intsts & MSDC_INT_ACMD53_DONE) || (intsts & flagTmo))
    {
        cmd->resp[0] = sdr_read32(DAT0_TUNE_CRC);
        cmd->resp[1] = sdr_read32(DAT1_TUNE_CRC);
        cmd->resp[2] = sdr_read32(DAT2_TUNE_CRC);
        cmd->resp[3] = sdr_read32(DAT3_TUNE_CRC);
    }

    /* timeout */
    if (intsts & flagTmo)
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "Device CMD/DAT timeout, MSDC_INT = 0x%x\n", intsts);
        cmd->error = (unsigned int)-ETIMEDOUT;
        msdc_reset_hw(host->id);
    }

out:
    *pintsts = intsts;

    return cmd->error;
}

static u32 wints_cmd_testmode = MSDC_INT_CMDRDY | MSDC_INT_RSPCRCERR | MSDC_INT_CMDTMO |
                       MSDC_INT_ACMDRDY | MSDC_INT_ACMDTMO |
                       MSDC_INT_DATTMO | MSDC_INT_GEAR_OUT_BOUND |
                       MSDC_INT_ACMD53_DONE | MSDC_INT_ACMDCRCERR | MSDC_INT_DATCRCERR | MSDC_INT_ACMD53_FAIL;

static int ot_do_command(struct msdc_host *host, struct mmc_command *cmd, u32 rawcmd, u32 rawarg, u32 *pintsts)
{
    u32 base = host->base;
//    struct mmc_command *cmd = host->cmd;

    unsigned long tmo;

    if(cmd == NULL) {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] cmd == NULL\n", __func__);
        return -1;
    }

    cmd->error = 0;

    tmo = jiffies + OT_TIMEOUT;
    while(sdc_is_cmd_busy() || sdc_is_busy())
    {
        if (time_after(jiffies, tmo)) {
            if(sdc_is_cmd_busy())
                xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "XXX sdc_cmd_busy timeout\n");
            else if(sdc_is_busy())
                xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "XXX sdc_busy timeout\n");
            cmd->error = (unsigned int)-ETIMEDOUT;
            msdc_reset_hw(host->id);
            return cmd->error;  /* Fix me: error handling */
        }
    }

    /* use polling way */
    sdr_clr_bits(MSDC_INTEN, wints_cmd_testmode);

    sdc_send_cmd(rawcmd, rawarg);
    if (ot_command_resp_polling(host, cmd, 0, OT_TIMEOUT, pintsts))
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "ot_command_resp_polling fail, err = %d, resp = 0x%.8x\n", cmd->error, cmd->resp[0]);
        return cmd->error;
    }

    return 0;
}

static unsigned int ot_init(struct msdc_host *host, struct ot_data *potData)
{
    u32 base = host->base;
    u32 rxdly0;
    //struct mmc_host *mmc = host->mmc;

    potData->retry = 0;

    /* reset dly pass */
    potData->cmddlypass = 0;
    potData->datrddlypass = 0;
    potData->dat0rddlypass = 0;
    potData->dat1rddlypass = 0;
    potData->dat2rddlypass = 0;
    potData->dat3rddlypass = 0;

    /* reset testedGear */
    potData->fCmdTestedGear = 0;
    potData->fDatTestedGear = 0;
    potData->fDat0TestedGear = 0;
    potData->fDat1TestedGear = 0;
    potData->fDat2TestedGear = 0;
    potData->fDat3TestedGear = 0;

    /* Get block number */
    potData->orig_blknum = msdc_get_blknum(host);

    /* Get PATCH_BIT0 value */
    potData->orig_patch_bit0 = sdr_read32(MSDC_PATCH_BIT0);

    /* Get MSDC_IOCON value */
    potData->orig_iocon = sdr_read32(MSDC_IOCON);

    /* Get DMA status */
    potData->orig_dma = msdc_dma_status();

    /* Get eco_ver */
    potData->eco_ver = sdr_read32(MSDC_ECO_VER);

    /* Get current Data Timeout Counter setting and set to 1048576*0x30 ticks */
    sdr_get_field(SDC_CFG, SDC_CFG_DTOC, potData->orig_dtoc);    // Get Data Timeout Counter
    sdr_set_field(SDC_CFG, SDC_CFG_DTOC, 0x10);

    /* Set block number to 1 */
    msdc_set_blknum(host, 1);

    /* Set online tuning interrupt behavior */
    sdr_set_field(MSDC_PATCH_BIT0, MSDC_MASK_ACMD53_CRC_ERR_INTR, 1);
    sdr_set_field(MSDC_PATCH_BIT0, MSDC_ACMD53_FAIL_ONE_SHOT, 1);

    /* Get current data line delay select */
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, potData->orig_ddlsel);    // Get cmd delay

    /* Set DAT line behavior */
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_RDSPLSEL, 1);
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_WDSPLSEL, 1);

    /* Set PIO mode */
    msdc_dma_off();

    /* Set gear window size */
    sdr_write32(SDIO_TUNE_WIND, potData->tune_wind_size);
    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "gear window size = %d\n", potData->tune_wind_size);

    /* Get current delay settings */
    sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, potData->orig_cmdrdly);    // Get cmd delay
    potData->cmdrdly = potData->orig_cmdrdly;
    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "cmd delay = 0x%x\n", potData->orig_cmdrdly);

    if(potData->orig_ddlsel == 0)
    {
        sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATRRDLY, potData->orig_paddatrddly);    // Get read delay
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "PAD DAT RD RXDLY = 0x%x\n", potData->orig_paddatrddly);
        potData->dat0rddly = potData->orig_paddatrddly;
        potData->dat1rddly = potData->orig_paddatrddly;
        potData->dat2rddly = potData->orig_paddatrddly;
        potData->dat3rddly = potData->orig_paddatrddly;
    }
    else
    {
        rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "DAT read delay line 0 = 0x%x\n", rxdly0);

        if (potData->eco_ver >= 4) {
            potData->orig_dat0rddly = (rxdly0 >> 24) & 0x1F;
            potData->orig_dat1rddly = (rxdly0 >> 16) & 0x1F;
            potData->orig_dat2rddly = (rxdly0 >>  8) & 0x1F;
            potData->orig_dat3rddly = (rxdly0 >>  0) & 0x1F;
        } else {
            potData->orig_dat0rddly = (rxdly0 >>  0) & 0x1F;
            potData->orig_dat1rddly = (rxdly0 >>  8) & 0x1F;
            potData->orig_dat2rddly = (rxdly0 >> 16) & 0x1F;
            potData->orig_dat3rddly = (rxdly0 >> 24) & 0x1F;
        }

        potData->dat0rddly = potData->orig_dat0rddly;
        potData->dat1rddly = potData->orig_dat1rddly;
        potData->dat2rddly = potData->orig_dat2rddly;
        potData->dat3rddly = potData->orig_dat3rddly;
    }

    /* Setup rawcmd */
    potData->rawcmd = 0;
    potData->rawcmd |= SD_IO_RW_EXTENDED;
    potData->rawcmd |= msdc_rsp[RESP_R1] << 7;
    potData->rawcmd |= 1 << 11;                        // Single block transmission
    potData->rawcmd |= host->blksz << 16;              // Block length
    potData->rawcmd |= 1 << 31;                        // Autocmd53

    /* Setup rawarg */
    potData->rawarg = 0;
    potData->rawarg |= potData->fn << 28;
    potData->rawarg |= potData->addr << 9;
    potData->rawarg |= 0x08000000;                    // Block mode
    potData->rawarg |= 0x00000001;                    // Single block

    return 0;
}

static unsigned int ot_deinit(struct msdc_host *host, struct ot_data otData)
{
    u32 base = host->base;

    /* Set orignal block number */
    msdc_set_blknum(host, otData.orig_blknum);

    /* Set original PATCH_BIT0 value */
    sdr_write32(MSDC_PATCH_BIT0, otData.orig_patch_bit0);

    /* Set original MSDC_IOCON value */
    sdr_write32(MSDC_IOCON, otData.orig_iocon);

    /* Set original DTOC */
    sdr_set_field(SDC_CFG, SDC_CFG_DTOC, otData.orig_dtoc);

    /* Set original DMA status */
    if(otData.orig_dma == DMA_ON)
        msdc_dma_on();
    else if(otData.orig_dma == DMA_OFF)
        msdc_dma_off();

    return 0;
}

static int ot_adjust_tunewnd(struct msdc_host *host, u32 *fTestedGear, u32 *tuneWnd, u32 *CRCPass)
{
    u32 base = host->base;

    if(*fTestedGear == 0xFFFFFFFF)
    {
        *fTestedGear = 0;

        return -1;
#if 0   // if tuneWnd == 3 cannot find suitable gear, let online tuning fail
        *tuneWnd = *tuneWnd - 1;

        /* Set gear window size */
        sdr_write32(SDIO_TUNE_WIND, *tuneWnd);
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s] gear window size = %d\n", __func__, *tuneWnd);

        if(*tuneWnd == 0)
            return -1;


        *CRCPass = 0xFFFFFFFF >> (32 - (2 * (*tuneWnd) + 1));
        //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "CRCPass = %d\n", *CRCPass);
#endif
    }

	return 0;
}

static int ot_process(struct msdc_host *host, struct ot_data *potData, u32 rawcmd, u32 rawarg, u32 CRCPass, bool rw)
{
    u32 base = host->base;
	u32 CRCStatus_CMD=0;
    u32 rxdly0;
    int reset;
    u32 intsts = 0;
	u32 ret = 0;

	struct mmc_command cmd;

#ifndef OT_ON
	return -1;
#endif

    if(rw == 0)	// Read
    {
        rawcmd &= ~(1 << 13);
        rawarg &= ~(1 << 31);
    }
    else	// Write
    {
        rawcmd |= 1 << 13;
        rawarg |= 1 << 31;
    }

    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "enter command start, rw = %d, rawcmd = 0x%x, rawarg = 0x%x\n", rw, rawcmd, rawarg);
    if (ot_do_command(host, &cmd, rawcmd, rawarg, &intsts) != 0) {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "command start fail, err = %d\n", cmd.error);
        ret = cmd.error;
#if 0
        if(ret == (unsigned int)-ETIMEDOUT)
        {
            int ret1 = 0;

            /* Get CMD CRC status */
            CRCStatus_CMD = sdr_read32(CMD_TUNE_CRC);

            if( (ret1 = ot_recover_device(host, potData->fn, potData->addr)) == 0)    // if ot_recover_device returns 0, means device recover success, continue online tuning
            {
                if((CRCStatus_CMD != CRCPass) && (potData->cmddlypass == 0))
                {
                    /* Reset delay gear */
                    potData->cmdrdly = ot_find_next_gear(CRCStatus_CMD, potData->tune_wind_size, potData->cmdrdly, &potData->fCmdTestedGear);
                    sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, potData->cmdrdly);    // Set cmd delay
                    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "(TMO) CRCStatus_CMD = 0x%x, next cmd delay = %d \n", CRCStatus_CMD, potData->cmdrdly);
                }

                reset = 0;

                if((cmd.resp[0] != CRCPass) && (potData->dat0rddlypass == 0))
                {
                    /* Reset delay gear */
                    if(potData->orig_ddlsel == 1)
                        potData->dat0rddly = ot_find_next_gear(cmd.resp[0], potData->tune_wind_size, potData->dat0rddly, &potData->fDat0TestedGear);
                    reset++;
                    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "(TMO) cmd.resp[0] = 0x%x, next dat0 delay = %d \n", cmd.resp[0], potData->dat0rddly);
                }

                if((cmd.resp[1] != CRCPass) && (potData->dat1rddlypass == 0))
                {
                    /* Reset delay gear */
                    if(potData->orig_ddlsel == 1)
                        potData->dat1rddly = ot_find_next_gear(cmd.resp[1], potData->tune_wind_size, potData->dat1rddly, &potData->fDat1TestedGear);
                    reset++;
                    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "(TMO) cmd.resp[1] = 0x%x, next dat1 delay = %d \n", cmd.resp[1], potData->dat1rddly);
                }

                if((cmd.resp[2] != CRCPass) && (potData->dat2rddlypass == 0))
                {
                    /* Reset delay gear */
                    if(potData->orig_ddlsel == 1)
                        potData->dat2rddly = ot_find_next_gear(cmd.resp[2], potData->tune_wind_size, potData->dat2rddly, &potData->fDat2TestedGear);
                    reset++;
                    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "(TMO) cmd.resp[2] = 0x%x, next dat2 delay = %d \n", cmd.resp[2], potData->dat2rddly);
                }

                if((cmd.resp[3] != CRCPass) && (potData->dat3rddlypass == 0))
                {
                    /* Reset delay gear */
                    if(potData->orig_ddlsel == 1)
                        potData->dat3rddly = ot_find_next_gear(cmd.resp[3], potData->tune_wind_size, potData->dat3rddly, &potData->fDat3TestedGear);
                    reset++;
                    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "(TMO) cmd.resp[3] = 0x%x, next dat3 delay = %d \n", cmd.resp[3], potData->dat3rddly);
                }

                if(reset) {
                    if(potData->orig_ddlsel == 0)
                    {
                        u32 crcsts = (cmd.resp[0] & cmd.resp[1] & cmd.resp[2] & cmd.resp[3]);
                        u32 datrddly = ot_find_next_gear(crcsts, potData->tune_wind_size, potData->dat0rddly, &potData->fDatTestedGear);
                        potData->dat0rddly = datrddly;
                        potData->dat1rddly = datrddly;
                        potData->dat2rddly = datrddly;
                        potData->dat3rddly = datrddly;
                    }
                    /* Reset delay gear */
                    if (potData->eco_ver >= 4) {
                        rxdly0 = (potData->dat0rddly << 24) | (potData->dat1rddly << 16) | (potData->dat2rddly << 8) | (potData->dat3rddly << 0);
                    } else {
                        rxdly0 = (potData->dat0rddly << 0) | (potData->dat1rddly << 8) | (potData->dat2rddly << 16) | (potData->dat3rddly << 24);
                    }
                    sdr_write32(MSDC_DAT_RDDLY0, rxdly0);
                }

                xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "goto _retry (TMO) \n");
                potData->retry = 1;
				return 0;
            }
        }
#endif
        return ret;
    }

    if((intsts & MSDC_INT_ACMD53_FAIL) == 0)    // All CRC Pass
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "CRC Pass, intsts = 0x%x, cmd.resp[0] = 0x%x\n", intsts, cmd.resp[0]);
        return 0;
    }

    /* Get CMD CRC status */
    CRCStatus_CMD = sdr_read32(CMD_TUNE_CRC);

    /* Check cmd gear */
    if(CRCStatus_CMD != CRCPass)
    {
        /* Reset delay gear */
        //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "cmdrdly = %d, CRCStatus_CMD = 0x%x, CRC Pass = 0x%x\n", cmdrdly, CRCStatus_CMD, CRCPass);

        potData->cmdrdly = ot_find_next_gear(CRCStatus_CMD, potData->tune_wind_size, potData->cmdrdly, &potData->fCmdTestedGear);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, potData->cmdrdly);    // Set cmd delay

        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "goto _retry (Cmd), cmd delay = %d \n", potData->cmdrdly);
        potData->retry = 1;
        return 0;
    }
    else
    {
        potData->cmddlypass = 1;
    }

    reset = 0;
    /* Check read gear */
    if(potData->orig_ddlsel == 0)
    {
        u32 crcsts = (cmd.resp[0] & cmd.resp[1] & cmd.resp[2] & cmd.resp[3]);
        if(crcsts != CRCPass)
        {
            u32 datrddly = ot_find_next_gear(crcsts, potData->tune_wind_size, potData->dat0rddly, &potData->fDatTestedGear);
            potData->dat0rddly = datrddly;
            potData->dat1rddly = datrddly;
            potData->dat2rddly = datrddly;
            potData->dat3rddly = datrddly;
            reset++;
        }
        else
        {
            potData->datrddlypass = 1;
        }
    }
    else
    {
        if(cmd.resp[0] != CRCPass)
        {
            //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "dat0 delay = %d, cmd.resp[0] = 0x%x, CRC Pass = 0x%x\n", dat0rddly, cmd.resp[0], CRCPass);
            potData->dat0rddly = ot_find_next_gear(cmd.resp[0], potData->tune_wind_size, potData->dat0rddly, &potData->fDat0TestedGear);
            reset++;
        }
        else
        {
            potData->dat0rddlypass = 1;
        }

        if(cmd.resp[1] != CRCPass)
        {
            //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "dat1 delay = %d, cmd.resp[1] = 0x%x, CRC Pass = 0x%x\n", dat1rddly, cmd.resp[1], CRCPass);
            potData->dat1rddly = ot_find_next_gear(cmd.resp[1], potData->tune_wind_size, potData->dat1rddly, &potData->fDat1TestedGear);
            reset++;
        }
        else
        {
            potData->dat1rddlypass = 1;
        }

        if(cmd.resp[2] != CRCPass)
        {
            //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "dat2 delay = %d, cmd.resp[2] = 0x%x, CRC Pass = 0x%x\n", dat2rddly, cmd.resp[2], CRCPass);
            potData->dat2rddly = ot_find_next_gear(cmd.resp[2], potData->tune_wind_size, potData->dat2rddly, &potData->fDat2TestedGear);
            reset++;
        }
        else
        {
            potData->dat2rddlypass = 1;
        }

        if(cmd.resp[3] != CRCPass)
        {
            //xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "dat3 delay = %d, cmd.resp[3] = 0x%x, CRC Pass = 0x%x\n", dat3rddly, cmd.resp[3], CRCPass);
            potData->dat3rddly = ot_find_next_gear(cmd.resp[3], potData->tune_wind_size, potData->dat3rddly, &potData->fDat3TestedGear);
            reset++;
        }
        else
        {
            potData->dat3rddlypass = 1;
        }
    }

    if(reset) {
        /* Reset delay gear */
        if (potData->eco_ver >= 4) {
            rxdly0 = (potData->dat0rddly << 24) | (potData->dat1rddly << 16) | (potData->dat2rddly << 8) | (potData->dat3rddly << 0);
        } else {
            rxdly0 = (potData->dat0rddly << 0) | (potData->dat1rddly << 8) | (potData->dat2rddly << 16) | (potData->dat3rddly << 24);
        }
        sdr_write32(MSDC_DAT_RDDLY0, rxdly0);

        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "goto _retry (Read) \n");
        potData->retry = 1;
        return 0;
    }

	return 0;
}


extern unsigned int autok_get_current_vcore_offset(void);
extern int msdc_autok_stg1_data_get(void **ppData, int *pLen);
extern int msdc_autok_apply_param(struct msdc_host *host, unsigned int vcore_uv);
/* cpufreq disabled by sdio autoK */
/* type 0 = autoK, it will change voltage, need to scaling down frequency. */
/* type 1 = online tuning, just need to stop dvfs. */
extern void mt_cpufreq_disable(unsigned int type, bool disabled);
static unsigned int msdc_online_tuning(struct msdc_host *host, unsigned fn, unsigned addr)
{
    u32 base = host->base;
    u32 rxdly0;
    u32 rawcmd;
    u32 rawarg;
    u32 tune_wind_size_cmd = OT_START_TUNEWND;
    u32 tune_wind_size_dat = OT_START_TUNEWND;
	u32 tune_wind_size_dat0 = OT_START_TUNEWND;
	u32 tune_wind_size_dat1 = OT_START_TUNEWND;
	u32 tune_wind_size_dat2 = OT_START_TUNEWND;
	u32 tune_wind_size_dat3 = OT_START_TUNEWND;
    u32 CRCPass = 0xFFFFFFFF >> (32 - (2 * OT_START_TUNEWND + 1));

    u32 vcore_uv = 0;
    int len = 0;
    int ret = 0;

    unsigned long tmo;

    struct mmc_host *mmc = host->mmc;
    struct ot_data otData;
//    struct mmc_command *orig_cmd = host->cmd;
//    struct mmc_command cmd;

    xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "Enter %s \n", __func__);

    /* ungate clock */
    msdc_ungate_clock(host);  // set sw flag

    /* Claim host */
#ifdef MTK_SDIO30_DETECT_THERMAL
    if(host->ot_work.chg_volt == 0)
    {
        autok_claim_host(host);
    }
#endif
    atomic_set(&host->ot_done, 0);
	mt_cpufreq_disable(1, true);
    vcore_uv = autok_get_current_vcore_offset();
    // read auto-K result from auto-K callback function
    //msdc_autok_stg1_data_get(&msdc_param, &len);
    // apply MSDC parameter for current vcore
    //if(len != 0)
    msdc_autok_apply_param(host, vcore_uv);

//    host->cmd = &cmd;
    host->blksz = OT_BLK_SIZE;

    otData.fn = fn;
    otData.addr = addr;
    otData.tune_wind_size = OT_START_TUNEWND;
    ot_init(host, &otData);
    rawcmd = otData.rawcmd;
    rawarg = otData.rawarg;

    /* Set timeout */
    tmo = jiffies + OT_TIMEOUT;

_retry:

    otData.retry = 0;

    if (time_after(jiffies, tmo))
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "online tuning timeout\n");

        ret = -1;

        goto out;
    }

    if(otData.cmddlypass == 0)
    {
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s]fCmdTestedGear = 0x%x\n", __func__, otData.fCmdTestedGear);
        ret = ot_adjust_tunewnd(host, &otData.fCmdTestedGear, &tune_wind_size_cmd, &CRCPass);
        otData.tune_wind_size = tune_wind_size_cmd;
        if(ret == -1)
            goto out;
    }
    else if(otData.orig_ddlsel == 0)
    {
        if(otData.datrddlypass == 0)
        {
            xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s]fDatTestedGear = 0x%x\n", __func__, otData.fDatTestedGear);
            ret = ot_adjust_tunewnd(host, &otData.fDatTestedGear, &tune_wind_size_dat, &CRCPass);
            otData.tune_wind_size = tune_wind_size_dat;
            if(ret == -1)
                goto out;
        }
    }
    else
    {
        if(otData.dat0rddlypass == 0)
        {
            xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s]fDat0TestedGear = 0x%x\n", __func__, otData.fDat0TestedGear);
            ret = ot_adjust_tunewnd(host, &otData.fDat0TestedGear, &tune_wind_size_dat0, &CRCPass);
            otData.tune_wind_size = tune_wind_size_dat0;
            if(ret == -1)
                goto out;
        }
        else if(otData.dat1rddlypass == 0)
        {
            xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s]fDat1TestedGear = 0x%x\n", __func__, otData.fDat1TestedGear);
            ret = ot_adjust_tunewnd(host, &otData.fDat1TestedGear, &tune_wind_size_dat1, &CRCPass);
            otData.tune_wind_size = tune_wind_size_dat1;
            if(ret == -1)
                goto out;
        }
        else if(otData.dat2rddlypass == 0)
        {
            xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s]fDat2TestedGear = 0x%x\n", __func__, otData.fDat2TestedGear);
            ret = ot_adjust_tunewnd(host, &otData.fDat2TestedGear, &tune_wind_size_dat2, &CRCPass);
            otData.tune_wind_size = tune_wind_size_dat2;
            if(ret == -1)
                goto out;
        }
        else if(otData.dat3rddlypass == 0)
        {
            xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "[%s]fDat3TestedGear = 0x%x\n", __func__, otData.fDat3TestedGear);
            ret = ot_adjust_tunewnd(host, &otData.fDat3TestedGear, &tune_wind_size_dat3, &CRCPass);
            otData.tune_wind_size = tune_wind_size_dat3;
            if(ret == -1)
                goto out;
        }
    }

    // Process read
    ret = ot_process(host, &otData, rawcmd, rawarg, CRCPass, 0);

    if(ret < 0)
        goto out;

    if(otData.retry == 1)
    {
        goto _retry;
    }

#if 0
    // Process write
    ret = ot_process(host, &otData, rawcmd, rawarg, CRCPass, 1);

    if(ret < 0)
        goto out;

    if(otData.retry == 1)
    {
        goto _retry;
    }
#endif

out:

    if(ret < 0)
    {
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, otData.orig_cmdrdly);    // Set orig cmd delay gear

        /* set orig dat delay gear */
        if (otData.eco_ver >= 4) {
            rxdly0 = (otData.orig_dat0rddly << 24) | (otData.orig_dat1rddly << 16) | (otData.orig_dat2rddly << 8) | (otData.orig_dat3rddly << 0);
        } else {
            rxdly0 = (otData.orig_dat0rddly << 0) | (otData.orig_dat1rddly << 8) | (otData.orig_dat2rddly << 16) | (otData.orig_dat3rddly << 24);
        }
        sdr_write32(MSDC_DAT_RDDLY0, rxdly0);

        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "ret = %d, vcore_uv = 0x%x, cmd delay = 0x%x\n", ret, vcore_uv, otData.orig_cmdrdly);
    }
    else if(otData.orig_ddlsel == 0)
    {
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATRRDLY, otData.dat0rddly);    // Set read delay
        xlog_printk(ANDROID_LOG_DEBUG, "SDIO_TEST_MODE", "ret = %d, dat delay = 0x%x \n", ret, otData.dat0rddly);
    }

    ot_deinit(host, otData);

    /* gate clock */
    msdc_gate_clock(host, 1); // clear flag.

//    host->cmd = orig_cmd;

    /* release host */
    host->ot_work.chg_volt = 0;
    atomic_set(&host->sdio_stopping, 0);
    complete(&host->ot_work.ot_complete);
    autok_release_host(host);

    atomic_set(&host->ot_done, 1);

	mt_cpufreq_disable(1, false);
    return ret;
}

#ifdef ONLINE_TUNING_DVTTEST
#include "mt_online_tuning_test.c"
#endif


#endif    // MTK_SDIO30_ONLINE_TUNING_SUPPORT

static int msdc_do_request(struct mmc_host*mmc, struct mmc_request*mrq)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_command *cmd;
    struct mmc_data *data = NULL;
    u32 l_autocmd23_is_set = 0;
#ifdef MTK_MSDC_USE_CMD23
    u32 l_card_no_cmd23 = 0;
#endif
    u32 base = host->base;
    //u32 intsts = 0;
	  unsigned int left=0;
    int dma = 0, read = 1, dir = DMA_FROM_DEVICE, send_type=0;
    u32 map_sg = 0;  /* Fix the bug of dma_map_sg and dma_unmap_sg not match issue */
    unsigned long pio_tmo;
#define SND_DAT 0
#define SND_CMD 1

    if (is_card_sdio(host) && host->sdio_suspend) {
        mrq->cmd->error = -EHOSTDOWN;
        goto done;
    }


    if (is_card_sdio(host) || (host->hw->flags & MSDC_SDIO_IRQ)) {
        mb();
        if (host->saved_para.hz)
        {
            if (host->saved_para.suspend_flag)
            {
	                MSDC_DBG_PRINT(MSDC_DEBUG,"msdc resume[s] cur_cfg=%x, save_cfg=%x, cur_hz=%d, save_hz=%d", sdr_read32(MSDC_CFG), host->saved_para.msdc_cfg, host->mclk, host->saved_para.hz);
                host->saved_para.suspend_flag = 0;
                msdc_restore_info(host);
            }
            else if ((host->saved_para.msdc_cfg !=0) &&
                ((sdr_read32(MSDC_CFG)&0xFFFFFF9F)!= (host->saved_para.msdc_cfg&0xFFFFFF9F)))
            {
	                MSDC_DBG_PRINT(MSDC_DEBUG,"msdc resume[ns] cur_cfg=%x, save_cfg=%x, cur_hz=%d, save_hz=%d", sdr_read32(MSDC_CFG), host->saved_para.msdc_cfg, host->mclk, host->saved_para.hz);
                msdc_restore_info(host);
            }
        }
    }
#if (MSDC_DATA1_INT == 1)
    if (host->hw->flags & MSDC_SDIO_IRQ)
    {
        //if((!u_sdio_irq_counter) && (!u_msdc_irq_counter))
        	//MSDC_DBG_PRINT(MSDC_DEBUG,"Ahsin u_sdio_irq_counter=%d, u_msdc_irq_counter=%d  int_sdio_irq_enable=%d SDC_CFG=%x MSDC_INTEN=%x MSDC_INT=%x MSDC_PATCH_BIT0=%x", u_sdio_irq_counter, u_msdc_irq_counter, int_sdio_irq_enable, sdr_read32(SDC_CFG),sdr_read32(MSDC_INTEN),sdr_read32(MSDC_INT),sdr_read32(MSDC_PATCH_BIT0));
        if ((u_sdio_irq_counter>0) && ((u_sdio_irq_counter%800)==0))
	        	MSDC_DBG_PRINT(MSDC_DEBUG,"Ahsin sdio_irq=%d, msdc_irq=%d  SDC_CFG=%x MSDC_INTEN=%x MSDC_INT=%x ", u_sdio_irq_counter, u_msdc_irq_counter, sdr_read32(SDC_CFG), sdr_read32(MSDC_INTEN), sdr_read32(MSDC_INT));
    }
#endif

    MSDC_ASSERT(mmc);
    MSDC_ASSERT(mrq);

    host->error = 0;
    atomic_set(&host->abort, 0);

    cmd  = mrq->cmd;
    data = mrq->cmd->data;

    /* check msdc is work ok. rule is RX/TX fifocnt must be zero after last request
     * if find abnormal, try to reset msdc first
     */
    if (msdc_txfifocnt() || msdc_rxfifocnt()) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"[SD%d] register abnormal,please check!\n",host->id);
        msdc_reset_hw(host->id);
    }

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
  #ifdef MTK_SDIO30_DETECT_THERMAL
    if(host->hw->host_function == MSDC_SDIO) {
        spin_lock_irqsave(&host->clk_gate_lock, flags);
        if(host->ot_period_check_start == 0) {
            mod_timer(&host->ot_timer, jiffies + OT_PERIOD);
            host->ot_period_check_start = 1;
        }
        spin_unlock_irqrestore(&host->clk_gate_lock, flags);
    }
  #endif // #ifdef MTK_SDIO30_DETECT_THERMAL
#endif    // MTK_SDIO30_ONLINE_TUNING_SUPPORT

    if (!data) {
        send_type=SND_CMD;

        if (msdc_do_command(host, cmd, 0, CMD_TIMEOUT) != 0) {
            goto done;
        }

#ifdef CONFIG_MTK_EMMC_SUPPORT
        if(host->hw->host_function == MSDC_EMMC &&
           host->hw->boot == MSDC_BOOT_EN &&
           cmd->opcode == MMC_SWITCH &&
           (((cmd->arg >> 16) & 0xFF) == EXT_CSD_PART_CFG)){
            partition_access = (char)((cmd->arg >> 8) & 0x07);
        }
#endif

#ifdef MTK_EMMC_ETT_TO_DRIVER
        if ((host->hw->host_function == MSDC_EMMC) && (cmd->opcode == MMC_ALL_SEND_CID)) {
            m_id           = UNSTUFF_BITS(cmd->resp, 120, 8);
            pro_name[0]    = UNSTUFF_BITS(cmd->resp,  96, 8);
            pro_name[1]    = UNSTUFF_BITS(cmd->resp,  88, 8);
            pro_name[2]    = UNSTUFF_BITS(cmd->resp,  80, 8);
            pro_name[3]    = UNSTUFF_BITS(cmd->resp,  72, 8);
            pro_name[4]    = UNSTUFF_BITS(cmd->resp,  64, 8);
            pro_name[5]    = UNSTUFF_BITS(cmd->resp,  56, 8);
            //pro_name[6]    = '\0';
        }
#endif

    } else {
        MSDC_ASSERT(data->blksz <= HOST_MAX_BLKSZ);
        send_type=SND_DAT;

        data->error = 0;
        read = data->flags & MMC_DATA_READ ? 1 : 0;
        msdc_latest_operation_type[host->id] = read ? OPER_TYPE_READ : OPER_TYPE_WRITE;
        host->data = data;
        host->xfer_size = data->blocks * data->blksz;
        host->blksz = data->blksz;

        /* deside the transfer mode */
        if (drv_mode[host->id] == MODE_PIO) {
            host->dma_xfer = dma = 0;
            msdc_latest_transfer_mode[host->id] = TRAN_MOD_PIO;
        } else if (drv_mode[host->id] == MODE_DMA) {
            host->dma_xfer = dma = 1;
            msdc_latest_transfer_mode[host->id] = TRAN_MOD_DMA;
        } else if (drv_mode[host->id] == MODE_SIZE_DEP) {
            host->dma_xfer = dma = ((host->xfer_size >= dma_size[host->id]) ? 1 : 0);
            msdc_latest_transfer_mode[host->id] = dma ? TRAN_MOD_DMA: TRAN_MOD_PIO;
        }

        if (read) {
            if ((host->timeout_ns != data->timeout_ns) ||
                (host->timeout_clks != data->timeout_clks)) {
                msdc_set_timeout(host, data->timeout_ns, data->timeout_clks);
            }
        }

        msdc_set_blknum(host, data->blocks);
        //msdc_clr_fifo();  /* no need */

#ifdef MTK_MSDC_USE_CMD23
        if (0 == (host->autocmd & MSDC_AUTOCMD23)){
            /* start the cmd23 first, mrq->sbc is NULL with single r/w */
            if (mrq->sbc){
                host->autocmd &= ~MSDC_AUTOCMD12;

                if(host->hw->host_function == MSDC_EMMC){
                    /* remove reliable bit & data tag bit */
                    mrq->sbc->arg &= ~(1 << 31);
                    mrq->sbc->arg &= ~(1 << 29);
                }

                if (msdc_command_start(host, mrq->sbc, 0, CMD_TIMEOUT) != 0)
                    goto done;

                /* then wait command done */
                if (msdc_command_resp_polling(host, mrq->sbc, 0, CMD_TIMEOUT) != 0) {
                    goto stop;
                }
            } else {
                /* some sd card may not support cmd23,
                 * some emmc card have problem with cmd23, so use cmd12 here */
                if(host->hw->host_function != MSDC_SDIO){
                    host->autocmd |= MSDC_AUTOCMD12;
                }
            }
        } else {
            /* enable auto cmd23 */
            if (mrq->sbc){
                host->autocmd &= ~MSDC_AUTOCMD12;
            } else {
                /* some sd card may not support cmd23,
                 * some emmc card have problem with cmd23, so use cmd12 here */
                if(host->hw->host_function != MSDC_SDIO){
                    host->autocmd &= ~MSDC_AUTOCMD23;
                    host->autocmd |= MSDC_AUTOCMD12;
                    l_card_no_cmd23 = 1;
                }
            }
        }
#endif /* end of MTK_MSDC_USE_CMD23 */

        if (dma) {
            msdc_dma_on();  /* enable DMA mode first!! */
            init_completion(&host->xfer_done);

#ifndef MTK_MSDC_USE_CMD23
            /* start the command first*/
            if(host->hw->host_function != MSDC_SDIO){
                host->autocmd |= MSDC_AUTOCMD12;
            }
#endif
            if (msdc_command_start(host, cmd, 0, CMD_TIMEOUT) != 0)
                goto done;

            dir = read ? DMA_FROM_DEVICE : DMA_TO_DEVICE;
            (void)dma_map_sg(mmc_dev(mmc), data->sg, data->sg_len, dir);
            map_sg = 1;

            /* then wait command done */
            if (msdc_command_resp_polling(host, cmd, 0, CMD_TIMEOUT) != 0){ //not tuning
                goto stop;
            }

            /* for read, the data coming too fast, then CRC error
               start DMA no business with CRC. */
            msdc_dma_setup(host, &host->dma, data->sg, data->sg_len);
            msdc_dma_start(host);

	          if (unlikely(dumpMSDC()))
		          AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"msdc_dma_start",host->xfer_size);
            spin_unlock(&host->lock);
            if(!wait_for_completion_timeout(&host->xfer_done, DAT_TIMEOUT)){
                MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> ARG<0x%x> wait xfer_done<%d> timeout!!", cmd->opcode, cmd->arg,data->blocks * data->blksz);
				host->sw_timeout++;
                if (unlikely(dumpMSDC()))
			            AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"msdc_dma ERR",host->xfer_size);
                msdc_dump_info(host->id);
                data->error = (unsigned int)-ETIMEDOUT;

                msdc_reset_hw(host->id);
            }
            spin_lock(&host->lock);
            msdc_dma_stop(host);
            if ((mrq->data && mrq->data->error) || ((host->autocmd & MSDC_AUTOCMD12) && mrq->stop && mrq->stop->error) ||
                (mrq->sbc && (mrq->sbc->error != 0) && (host->autocmd & MSDC_AUTOCMD23))){
				msdc_clr_fifo(host->id);
				msdc_clr_int();
			}

            if (unlikely(dumpMSDC()))
				 AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"msdc_dma_stop");
        } else {
            /* Turn off dma */
            if(is_card_sdio(host))
                msdc_dma_off();

            /* Firstly: send command */
            host->autocmd &= ~MSDC_AUTOCMD12;  /* need ask the designer, how about autocmd12 or autocmd23 with pio mode */

            l_autocmd23_is_set = 0;
            if (host->autocmd & MSDC_AUTOCMD23){
                l_autocmd23_is_set = 1;
                host->autocmd &= ~MSDC_AUTOCMD23;
            }

            host->dma_xfer = 0;
            if (msdc_do_command(host, cmd, 0, CMD_TIMEOUT) != 0) {
                goto stop;
            }

            /* Secondly: pio data phase */
            if (read) {
                if (msdc_pio_read(host, data)){
                    goto stop;      // need cmd12.
                }
            } else {
                if (msdc_pio_write(host, data)) {
                    goto stop;
                }
            }

            /* For write case: make sure contents in fifo flushed to device */
            if (!read) {
                pio_tmo = jiffies + DAT_TIMEOUT;
                while (1) {
                    left=msdc_txfifocnt();
                    if (left == 0) {
                        break;
                    }
                    if (msdc_pio_abort(host, data, pio_tmo)) {
                        break;
                        /* Fix me: what about if data error, when stop ? how to? */
                    }
                }
            } else {
                /* Fix me: read case: need to check CRC error */
            }

            /* For write case: SDCBUSY and Xfer_Comp will assert when DAT0 not busy.
               For read case : SDCBUSY and Xfer_Comp will assert when last byte read out from FIFO.
               */

            /* try not to wait xfer_comp interrupt.
               the next command will check SDC_BUSY.
               SDC_BUSY means xfer_comp assert
               */

        } // PIO mode

stop:
        /* pio mode will disable autocmd23 */
        if (l_autocmd23_is_set == 1){
            l_autocmd23_is_set = 0;
            host->autocmd |= MSDC_AUTOCMD23;
        }

#ifndef MTK_MSDC_USE_CMD23
        /* Last: stop transfer */
        if (data && data->stop){
            if(!((cmd->error == 0) && (data->error == 0) && (host->autocmd & MSDC_AUTOCMD12) &&
                        (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK))){
                if (msdc_do_command(host, data->stop, 0, CMD_TIMEOUT) != 0) {
                    goto done;
                }
            }
        }
#else
        if (host->hw->host_function == MSDC_EMMC){
            if (data && data->stop){
                /* multi r/w with no cmd23 and no autocmd12, need send cmd12 manual */
                /* if PIO mode and autocmd23 enable, cmd12 need send, because autocmd23 is disable under PIO */
                if ((((mrq->sbc == NULL) && !(host->autocmd & MSDC_AUTOCMD12)) ||
                    (!dma && mrq->sbc && (host->autocmd & MSDC_AUTOCMD23))) &&
                        (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK)){
                    if (msdc_do_command(host, data->stop, 0, CMD_TIMEOUT) != 0) {
                        goto done;
                    }
                }
            }

        } else {
            /* for non emmc card, use old flow */
            if (data && data->stop){
                if(!((cmd->error == 0) && (data->error == 0) && (host->autocmd & MSDC_AUTOCMD12) &&
                     (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK))){
                    if (msdc_do_command(host, data->stop, 0, CMD_TIMEOUT) != 0) {
                        goto done;
                    }
                }
            }
        }
#endif

    }

done:

#ifdef MTK_MSDC_USE_CMD23
    /* for msdc use cmd23, but card not supported(sbc is NULL), need enable autocmd23 for next request */
    if (1 == l_card_no_cmd23){
        if(host->hw->host_function != MSDC_SDIO){
            host->autocmd |= MSDC_AUTOCMD23;
            host->autocmd &= ~MSDC_AUTOCMD12;
            l_card_no_cmd23 = 0;
        }
    }
#endif

    if (data != NULL) {
        host->data = NULL;
        host->dma_xfer = 0;

#if 0   //read MBR
#ifdef CONFIG_MTK_EMMC_SUPPORT
        {
            char *ptr = sg_virt(data->sg);
            int i;
            if (cmd->arg == 0x0 && (cmd->opcode == MMC_READ_SINGLE_BLOCK || cmd->opcode == MMC_READ_MULTIPLE_BLOCK)){
                MSDC_DBG_PRINT(MSDC_DEBUG,"XXXX CMD<%d> ARG<%X> offset = <%d> data<%s %s> sg <%p> ptr <%p> blksz<%d> block<%d> error<%d>\n",cmd->opcode, cmd->arg, offset, (dma? "dma":"pio"),
                       (read ? "read ":"write"), data->sg, ptr, data->blksz, data->blocks, data->error);

                for(i = 0; i < 512; i ++){
                    if (i%32 == 0)
                       MSDC_RAW_PRINT(MSDC_DEBUG,"\n");
                       MSDC_RAW_PRINT(MSDC_DEBUG," %2x ", ptr[i]);
                }
            }
        }
#endif
#endif   //end read MBR
        if (dma != 0) {
            msdc_dma_off();
            host->dma.used_bd = 0;
            host->dma.used_gpd = 0;
            if (map_sg == 1) {
                /*if(data->error == 0){
                    int retry = 3;
                    int count = 1000;
                    msdc_retry(host->dma.gpd->hwo,retry,count,host->id);
                }*/
                dma_unmap_sg(mmc_dev(mmc), data->sg, data->sg_len, dir);
            }
        }
#ifdef CONFIG_MTK_EMMC_SUPPORT
        if(cmd->opcode == MMC_SEND_EXT_CSD){
            msdc_get_data(ext_csd,data);
        }
#endif
#ifdef CONFIG_ICX_MMC_BAD_BLOCK
		if (cmd->opcode == MMC_GEN_CMD && (cmd->arg & 0x01/* RD */))
			msdc_get_data(ext_csd, data);
#endif /*CONFIG_ICX_MMC_BAD_BLOCK*/
        host->blksz = 0;


        MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%d> data<%s %s> blksz<%d> block<%d> error<%d>",cmd->opcode, (dma? "dma":"pio"),
                (read ? "read ":"write") ,data->blksz, data->blocks, data->error);

        if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))){
            if ((cmd->opcode != 17)&&(cmd->opcode != 18)&&(cmd->opcode != 24)&&(cmd->opcode != 25)) {
                MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%3d> arg<0x%8x> Resp<0x%8x> data<%s> size<%d>", cmd->opcode, cmd->arg, cmd->resp[0],
                    (read ? "read ":"write") ,data->blksz * data->blocks);
            } else {
                MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%3d> arg<0x%8x> Resp<0x%8x> block<%d>", cmd->opcode,
                    cmd->arg, cmd->resp[0], data->blocks);
            }
        }
    } else {
        if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) {
            if (cmd->opcode != 13) { // by pass CMD13
                MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%3d> arg<0x%8x> resp<%8x %8x %8x %8x>", cmd->opcode, cmd->arg,
                    cmd->resp[0],cmd->resp[1], cmd->resp[2], cmd->resp[3]);
            }
        }
    }

    if (mrq->cmd->error == (unsigned int)-EIO) {
        host->error |= REQ_CMD_EIO;
        sdio_tune_flag |= 0x1;
        if (is_card_sdio(host))
            sdio_autok_processed = 0;

        if( mrq->cmd->opcode == SD_IO_RW_EXTENDED )
            sdio_tune_flag |= 0x1;
    }

	if (mrq->cmd->error == (unsigned int)-ETIMEDOUT) host->error |= REQ_CMD_TMO;
    if (mrq->data && mrq->data->error) {
        host->error |= REQ_DAT_ERR;

        sdio_tune_flag |= 0x10;
        if (is_card_sdio(host))
            sdio_autok_processed = 0;

	    if (mrq->data->flags & MMC_DATA_READ)
		   sdio_tune_flag |= 0x80;
         else
		   sdio_tune_flag |= 0x40;
    }

#ifdef MTK_MSDC_USE_CMD23
    if (mrq->sbc && (mrq->sbc->error == (unsigned int)-EIO)) host->error |= REQ_CMD_EIO;
    if (mrq->sbc && (mrq->sbc->error == (unsigned int)-ETIMEDOUT)) host->error |= REQ_CMD_TMO;
#endif

    if (mrq->stop && (mrq->stop->error == (unsigned int)-EIO)) host->error |= REQ_STOP_EIO;
	if (mrq->stop && (mrq->stop->error == (unsigned int)-ETIMEDOUT)) host->error |= REQ_STOP_TMO;
    //if (host->error) MSDC_DBG_PRINT(MSDC_DEBUG,"host->error<%d>", host->error);

    return host->error;
}
static int msdc_tune_rw_request(struct mmc_host*mmc, struct mmc_request*mrq)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_command *cmd;
    struct mmc_data *data;

#ifdef MTK_MSDC_USE_CMD23
    u32 l_autocmd23_is_set = 0;
#endif

    u32 base = host->base;
    //u32 intsts = 0;
	  //unsigned int left=0;
    int read = 1,dma = 1;//dir = DMA_FROM_DEVICE, send_type=0,
    //u32 map_sg = 0;  /* Fix the bug of dma_map_sg and dma_unmap_sg not match issue */
    //u32 bus_mode = 0;
    #define SND_DAT 0
    #define SND_CMD 1

    MSDC_ASSERT(mmc);
    MSDC_ASSERT(mrq);

    //host->error = 0;
    atomic_set(&host->abort, 0);

    cmd  = mrq->cmd;
    data = mrq->cmd->data;

    /* check msdc is work ok. rule is RX/TX fifocnt must be zero after last request
     * if find abnormal, try to reset msdc first
     */
    if (msdc_txfifocnt() || msdc_rxfifocnt()) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"[SD%d] register abnormal,please check!\n",host->id);
        msdc_reset_hw(host->id);
    }


        MSDC_ASSERT(data->blksz <= HOST_MAX_BLKSZ);
        //send_type=SND_DAT;

        data->error = 0;
        read = data->flags & MMC_DATA_READ ? 1 : 0;
        msdc_latest_operation_type[host->id] = read ? OPER_TYPE_READ : OPER_TYPE_WRITE;
        host->data = data;
        host->xfer_size = data->blocks * data->blksz;
        host->blksz = data->blksz;
		host->dma_xfer = 1;

        /* deside the transfer mode */
		/*
        if (drv_mode[host->id] == MODE_PIO) {
            host->dma_xfer = dma = 0;
            msdc_latest_transfer_mode[host->id] = TRAN_MOD_PIO;
        } else if (drv_mode[host->id] == MODE_DMA) {
            host->dma_xfer = dma = 1;
            msdc_latest_transfer_mode[host->id] = TRAN_MOD_DMA;
        } else if (drv_mode[host->id] == MODE_SIZE_DEP) {
            host->dma_xfer = dma = ((host->xfer_size >= dma_size[host->id]) ? 1 : 0);
            msdc_latest_transfer_mode[host->id] = dma ? TRAN_MOD_DMA: TRAN_MOD_PIO;
        }
		*/
        if (read) {
            if ((host->timeout_ns != data->timeout_ns) ||
                (host->timeout_clks != data->timeout_clks)) {
                msdc_set_timeout(host, data->timeout_ns, data->timeout_clks);
            }
        }

        msdc_set_blknum(host, data->blocks);
        //msdc_clr_fifo();  /* no need */
            msdc_dma_on();  /* enable DMA mode first!! */
            init_completion(&host->xfer_done);

            /* start the command first*/
#ifndef MTK_MSDC_USE_CMD23
    if(host->hw->host_function != MSDC_SDIO){
        host->autocmd |= MSDC_AUTOCMD12;
    }
#else
    if(host->hw->host_function != MSDC_SDIO){
        host->autocmd |= MSDC_AUTOCMD12;

        /* disable autocmd23 in error tuning flow */
        l_autocmd23_is_set = 0;
        if (host->autocmd & MSDC_AUTOCMD23){
            l_autocmd23_is_set = 1;
            host->autocmd &= ~MSDC_AUTOCMD23;
        }
    }
#endif

            if (msdc_command_start(host, cmd, 0, CMD_TIMEOUT) != 0)
                goto done;



            /* then wait command done */
            if (msdc_command_resp_polling(host, cmd, 0, CMD_TIMEOUT) != 0){ //not tuning
                goto stop;
            }

            /* for read, the data coming too fast, then CRC error
               start DMA no business with CRC. */
            msdc_dma_setup(host, &host->dma, data->sg, data->sg_len);
            msdc_dma_start(host);
			//MSDC_DBG_PRINT(MSDC_DEBUG,"1.Power cycle enable(%d)",host->power_cycle_enable);
#ifdef STO_LOG
	          if (unlikely(dumpMSDC()))
		          AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_tune_rw_request,"msdc_dma_start",host->xfer_size);
#endif
            spin_unlock(&host->lock);
            if(!wait_for_completion_timeout(&host->xfer_done, DAT_TIMEOUT)){
                MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> ARG<0x%x> wait xfer_done<%d> timeout!!", cmd->opcode, cmd->arg,data->blocks * data->blksz);
				host->sw_timeout++;
#ifdef STO_LOG
                if (unlikely(dumpMSDC()))
			            AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_tune_rw_request,"msdc_dma ERR",host->xfer_size);
#endif
                msdc_dump_info(host->id);
                data->error = (unsigned int)-ETIMEDOUT;

                msdc_reset_hw(host->id);
            }
            spin_lock(&host->lock);
			//MSDC_DBG_PRINT(MSDC_DEBUG,"2.Power cycle enable(%d)",host->power_cycle_enable);
            msdc_dma_stop(host);
    if ((mrq->data && mrq->data->error)||(host->autocmd & MSDC_AUTOCMD12 && mrq->stop && mrq->stop->error) ||
            (mrq->sbc && (mrq->sbc->error != 0) && (host->autocmd & MSDC_AUTOCMD23))){
				msdc_clr_fifo(host->id);
				msdc_clr_int();
			}
#ifdef STO_LOG
            if (unlikely(dumpMSDC()))
				      AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_tune_rw_request,"msdc_dma_stop");
#endif


stop:
        /* Last: stop transfer */

        if (data->stop){
			if(!((cmd->error == 0) && (data->error == 0) && (host->autocmd == MSDC_AUTOCMD12) && (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK))){
            	if (msdc_do_command(host, data->stop, 0, CMD_TIMEOUT) != 0) {
                	goto done;
            	}
			}
        }

done:
        host->data = NULL;
        host->dma_xfer = 0;
		msdc_dma_off();
        host->dma.used_bd  = 0;
        host->dma.used_gpd = 0;
        host->blksz = 0;


        MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%d> data<%s %s> blksz<%d> block<%d> error<%d>",cmd->opcode, (dma? "dma":"pio"),
                (read ? "read ":"write") ,data->blksz, data->blocks, data->error);

        if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) {
            if ((cmd->opcode != 17)&&(cmd->opcode != 18)&&(cmd->opcode != 24)&&(cmd->opcode != 25)) {
                MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%3d> arg<0x%8x> Resp<0x%8x> data<%s> size<%d>", cmd->opcode, cmd->arg, cmd->resp[0],
                    (read ? "read ":"write") ,data->blksz * data->blocks);
            } else {
                MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%3d> arg<0x%8x> Resp<0x%8x> block<%d>", cmd->opcode,
                    cmd->arg, cmd->resp[0], data->blocks);
            }
        }
    	else {
         if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) {
            if (cmd->opcode != 13) { // by pass CMD13
                MSDC_DBG_PRINT(MSDC_DEBUG,"CMD<%3d> arg<0x%8x> resp<%8x %8x %8x %8x>", cmd->opcode, cmd->arg,
                    cmd->resp[0],cmd->resp[1], cmd->resp[2], cmd->resp[3]);
            }
        }
    }
	host->error = 0;
    if (mrq->cmd->error == (unsigned int)-EIO) host->error |= REQ_CMD_EIO;
	if (mrq->cmd->error == (unsigned int)-ETIMEDOUT) host->error |= REQ_CMD_TMO;
    if (mrq->data && (mrq->data->error)) host->error |= REQ_DAT_ERR;
    if (mrq->stop && (mrq->stop->error == (unsigned int)-EIO)) host->error |= REQ_STOP_EIO;
	if (mrq->stop && (mrq->stop->error == (unsigned int)-ETIMEDOUT)) host->error |= REQ_STOP_TMO;

#ifdef MTK_MSDC_USE_CMD23
    if (l_autocmd23_is_set == 1){
        /* restore the value */
        host->autocmd |= MSDC_AUTOCMD23;
    }
#endif
    return host->error;
}

static void msdc_pre_req(struct mmc_host *mmc, struct mmc_request *mrq, bool is_first_req)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_data *data;
    struct mmc_command *cmd = mrq->cmd;
    int read = 1, dir = DMA_FROM_DEVICE;
	MSDC_ASSERT(cmd);
    data = mrq->data;
    if(data)
    data->host_cookie = MSDC_COOKIE_ASYNC;
    if(data && (cmd->opcode == MMC_READ_SINGLE_BLOCK || cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK)){
        host->xfer_size = data->blocks * data->blksz;
        read = data->flags & MMC_DATA_READ ? 1 : 0;
        if (drv_mode[host->id] == MODE_PIO) {
            data->host_cookie |= MSDC_COOKIE_PIO;
            msdc_latest_transfer_mode[host->id] = TRAN_MOD_PIO;
        } else if (drv_mode[host->id] == MODE_DMA) {

            msdc_latest_transfer_mode[host->id] = TRAN_MOD_DMA;
        } else if (drv_mode[host->id] == MODE_SIZE_DEP) {
        if(host->xfer_size < dma_size[host->id])
            {
                data->host_cookie |= MSDC_COOKIE_PIO;
                msdc_latest_transfer_mode[host->id] = TRAN_MOD_PIO;
            }
            else
            {
                msdc_latest_transfer_mode[host->id] = TRAN_MOD_DMA;
            }
        }
        if (msdc_async_use_dma(data->host_cookie)){
            dir = read ? DMA_FROM_DEVICE : DMA_TO_DEVICE;
            (void)dma_map_sg(mmc_dev(mmc), data->sg, data->sg_len, dir);
        }
	 	MSDC_DBG_PRINT(MSDC_STACK,"+CMD<%d> ARG<0x%x>data<%s %s> blksz<%d> block<%d> error<%d>",mrq->cmd->opcode,mrq->cmd->arg, (data->host_cookie ? "dma":"pio"),
                (read ? "read ":"write") ,data->blksz, data->blocks, data->error);
    }
    return;
}
static void msdc_dma_clear(struct msdc_host *host)
{
    u32 base = host->base;
    host->data = NULL;
    host->mrq = NULL;
    host->dma_xfer = 0;
    msdc_dma_off();
    host->dma.used_bd  = 0;
    host->dma.used_gpd = 0;
    host->blksz = 0;
}
static void msdc_post_req(struct mmc_host *mmc, struct mmc_request *mrq, int err)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_data *data;
    //struct mmc_command *cmd = mrq->cmd;
    int  read = 1, dir = DMA_FROM_DEVICE;
    data = mrq->data;
    if(data && (msdc_async_use_dma(data->host_cookie)))    {
        host->xfer_size = data->blocks * data->blksz;
        read = data->flags & MMC_DATA_READ ? 1 : 0;
        dir = read ? DMA_FROM_DEVICE : DMA_TO_DEVICE;
        dma_unmap_sg(mmc_dev(mmc), data->sg, data->sg_len, dir);
        data->host_cookie = 0;
		MSDC_DBG_PRINT(MSDC_STACK,"-CMD<%d> ARG<0x%x> blksz<%d> block<%d> error<%d>",mrq->cmd->opcode,mrq->cmd->arg,
                data->blksz, data->blocks, data->error);
    }
    data->host_cookie = 0;
    return;

}

#if defined(FEATURE_MET_MMC_INDEX)
extern void met_mmc_issue(struct mmc_host *host, struct mmc_request *req);
#endif
static int msdc_do_request_async(struct mmc_host*mmc, struct mmc_request*mrq)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_command *cmd;
    struct mmc_data *data;
    u32 base = host->base;

#ifdef MTK_MSDC_USE_CMD23
    u32 l_card_no_cmd23 = 0;
#endif

    //u32 intsts = 0;
    //unsigned int left=0;
    int dma = 0, read = 1;//, dir = DMA_FROM_DEVICE;
    //u32 map_sg = 0;  /* Fix the bug of dma_map_sg and dma_unmap_sg not match issue */
    //u32 bus_mode = 0;

    MSDC_ASSERT(mmc);
    MSDC_ASSERT(mrq);
    if (!is_card_present(host) || host->power_mode == MMC_POWER_OFF) {
        MSDC_DBG_PRINT(MSDC_STACK,"cmd<%d> arg<0x%x> card<%d> power<%d>", mrq->cmd->opcode,mrq->cmd->arg,is_card_present(host), host->power_mode);
        mrq->cmd->error = (unsigned int)-ENOMEDIUM;
    if(mrq->done)
        mrq->done(mrq);         // call done directly.
        return 0;
    }
    msdc_ungate_clock(host);
    host->tune = 0;

    host->error = 0;
    atomic_set(&host->abort, 0);
    spin_lock(&host->lock);
    cmd  = mrq->cmd;
    data = mrq->cmd->data;
    host->mrq = mrq;
    /* check msdc is work ok. rule is RX/TX fifocnt must be zero after last request
     * if find abnormal, try to reset msdc first
     */
    if (msdc_txfifocnt() || msdc_rxfifocnt()) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"[SD%d] register abnormal,please check!\n",host->id);
        msdc_reset_hw(host->id);
    }

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
  #ifdef MTK_SDIO30_DETECT_THERMAL
    if(host->hw->host_function == MSDC_SDIO) {
        spin_lock_irqsave(&host->clk_gate_lock, flags);
        if(host->ot_period_check_start == 0) {
            mod_timer(&host->ot_timer, jiffies + OT_PERIOD);
            host->ot_period_check_start = 1;
        }
        spin_unlock_irqrestore(&host->clk_gate_lock, flags);
    }
  #endif // #ifdef MTK_SDIO30_DETECT_THERMAL
#endif    // MTK_SDIO30_ONLINE_TUNING_SUPPORT

        MSDC_ASSERT(data->blksz <= HOST_MAX_BLKSZ);
    //send_type=SND_DAT;

    data->error = 0;
    read = data->flags & MMC_DATA_READ ? 1 : 0;
    msdc_latest_operation_type[host->id] = read ? OPER_TYPE_READ : OPER_TYPE_WRITE;
    host->data = data;
    host->xfer_size = data->blocks * data->blksz;
    host->blksz = data->blksz;
    host->dma_xfer = 1;
    /* deside the transfer mode */

    if (read) {
        if ((host->timeout_ns != data->timeout_ns) ||
            (host->timeout_clks != data->timeout_clks)) {
             msdc_set_timeout(host, data->timeout_ns, data->timeout_clks);
        }
    }

    msdc_set_blknum(host, data->blocks);
    //msdc_clr_fifo();  /* no need */
    msdc_dma_on();  /* enable DMA mode first!! */
    //init_completion(&host->xfer_done);

#ifdef MTK_MSDC_USE_CMD23
        // if tuning flow run here, no problem?? need check!!!!!!!
        if (0 == (host->autocmd & MSDC_AUTOCMD23)){
            /* start the cmd23 first*/
            if (mrq->sbc){
                host->autocmd &= ~MSDC_AUTOCMD12;

                if(host->hw->host_function == MSDC_EMMC){
                    /* remove reliable bit & data tag bit */
                    mrq->sbc->arg &= ~(1 << 31);
                    mrq->sbc->arg &= ~(1 << 29);
                }

                if (msdc_command_start(host, mrq->sbc, 0, CMD_TIMEOUT) != 0)
                    goto done;

                /* then wait command done */
                if (msdc_command_resp_polling(host, mrq->sbc, 0, CMD_TIMEOUT) != 0) {
                    goto stop;
                }
            } else {
                /* some sd card may not support cmd23,
                 * some emmc card have problem with cmd23, so use cmd12 here */
                if(host->hw->host_function != MSDC_SDIO){
                    host->autocmd |= MSDC_AUTOCMD12;
                }
            }
        } else {
            if (mrq->sbc){
                host->autocmd &= ~MSDC_AUTOCMD12;
            } else {
                /* some sd card may not support cmd23,
                 * some emmc card have problem with cmd23, so use cmd12 here */
                if(host->hw->host_function != MSDC_SDIO){
                    host->autocmd &= ~MSDC_AUTOCMD23;
                    host->autocmd |= MSDC_AUTOCMD12;
                    l_card_no_cmd23 = 1;
                }
            }
        }

#else
        /* start the command first*/
        if(host->hw->host_function != MSDC_SDIO){
            host->autocmd |= MSDC_AUTOCMD12;
        }
#endif /* end of MTK_MSDC_USE_CMD23 */
            if (msdc_command_start(host, cmd, 0, CMD_TIMEOUT) != 0)
                goto done;

            /* then wait command done */
            if (msdc_command_resp_polling(host, cmd, 0, CMD_TIMEOUT) != 0) { // not tuning.
                goto stop;
            }

            /* for read, the data coming too fast, then CRC error
               start DMA no business with CRC. */
            //init_completion(&host->xfer_done);
            msdc_dma_setup(host, &host->dma, data->sg, data->sg_len);
            msdc_dma_start(host);
			//MSDC_DBG_PRINT(MSDC_DEBUG,"0.Power cycle enable(%d)",host->power_cycle_enable);
            spin_unlock(&host->lock);

#if defined(FEATURE_MET_MMC_INDEX)
	met_mmc_issue(host->mmc, host->mrq);
#endif

#ifdef MTK_MSDC_USE_CMD23
    /* for msdc use cmd23, but card not supported(sbc is NULL), need enable autocmd23 for next request */
    if (1 == l_card_no_cmd23){
        if(host->hw->host_function != MSDC_SDIO){
            host->autocmd |= MSDC_AUTOCMD23;
            host->autocmd &= ~MSDC_AUTOCMD12;
            l_card_no_cmd23 = 0;
        }
    }
#endif
			return 0;


stop:
#ifndef MTK_MSDC_USE_CMD23
    /* Last: stop transfer */
    if (data && data->stop){
        if(!((cmd->error == 0) && (data->error == 0) && (host->autocmd & MSDC_AUTOCMD12) && (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK))){
            if (msdc_do_command(host, data->stop, 0, CMD_TIMEOUT) != 0) {
                goto done;
            }
        }
    }
#else

    if (host->hw->host_function == MSDC_EMMC) {
        /* error handle will do msdc_abort_data() */
        } else {
            if (data && data->stop){
                if(!((cmd->error == 0) && (data->error == 0) && (host->autocmd & MSDC_AUTOCMD12) &&
                     (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK))){
                    if (msdc_do_command(host, data->stop, 0, CMD_TIMEOUT) != 0) {
                        goto done;
                    }
                }
            }
        }
#endif

done:
#ifdef MTK_MSDC_USE_CMD23
    /* for msdc use cmd23, but card not supported(sbc is NULL), need enable autocmd23 for next request */
    if (1 == l_card_no_cmd23){
        if(host->hw->host_function != MSDC_SDIO){
            host->autocmd |= MSDC_AUTOCMD23;
            host->autocmd &= ~MSDC_AUTOCMD12;
            l_card_no_cmd23 = 0;
        }
    }
#endif

		msdc_dma_clear(host);

        MSDC_DBG_PRINT(MSDC_STACK,"CMD<%d> data<%s %s> blksz<%d> block<%d> error<%d>",cmd->opcode, (dma? "dma":"pio"),
                (read ? "read ":"write") ,data->blksz, data->blocks, data->error);

        if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) {
            if ((cmd->opcode != 17)&&(cmd->opcode != 18)&&(cmd->opcode != 24)&&(cmd->opcode != 25)) {
                MSDC_DBG_PRINT(MSDC_STACK,"CMD<%3d> arg<0x%8x> Resp<0x%8x> data<%s> size<%d>", cmd->opcode, cmd->arg, cmd->resp[0],
                    (read ? "read ":"write") ,data->blksz * data->blocks);
            } else {
                MSDC_DBG_PRINT(MSDC_STACK,"CMD<%3d> arg<0x%8x> Resp<0x%8x> block<%d>", cmd->opcode,
                    cmd->arg, cmd->resp[0], data->blocks);
            }
        }

#ifdef MTK_MSDC_USE_CMD23
    if (mrq->sbc && (mrq->sbc->error == (unsigned int)-EIO)) host->error |= REQ_CMD_EIO;
    if (mrq->sbc && (mrq->sbc->error == (unsigned int)-ETIMEDOUT)) host->error |= REQ_CMD_TMO;
#endif

    if (mrq->cmd->error == (unsigned int)-EIO) host->error |= REQ_CMD_EIO;
    if (mrq->cmd->error == (unsigned int)-ETIMEDOUT) host->error |= REQ_CMD_TMO;
    if (mrq->stop && (mrq->stop->error == (unsigned int)-EIO)) host->error |= REQ_STOP_EIO;
    if (mrq->stop && (mrq->stop->error == (unsigned int)-ETIMEDOUT)) host->error |= REQ_STOP_TMO;

    /* if cmd send error occur, dma not start yet, just call done here, msdc_tune_async_request() will apply  */
    if(mrq->done)
        mrq->done(mrq);

    msdc_gate_clock(host,1);
    spin_unlock(&host->lock);
    return host->error;
}

static int msdc_app_cmd(struct mmc_host *mmc, struct msdc_host *host)
{
    struct mmc_command cmd = {0};
    struct mmc_request mrq = {0};
    u32 err = -1;

    cmd.opcode = MMC_APP_CMD;
    cmd.arg = host->app_cmd_arg;  /* meet mmc->card is null when ACMD6 */
    cmd.flags = MMC_RSP_SPI_R1 | MMC_RSP_R1 | MMC_CMD_AC;

    mrq.cmd = &cmd; cmd.mrq = &mrq;
    cmd.data = NULL;

    err = msdc_do_command(host, &cmd, 0, CMD_TIMEOUT);
    return err;
}

static int msdc_lower_freq(struct msdc_host *host)
{
    u32 div, mode, hs400_src;
    u32 base = host->base;

    MSDC_DBG_PRINT(MSDC_DEBUG,"need to lower freq");
    msdc_reset_crc_tune_counter(host,all_counter);
    sdr_get_field(MSDC_CFG, MSDC_CFG_CKMOD, mode);
    sdr_get_field(MSDC_CFG, MSDC_CFG_CKDIV, div);
	sdr_get_field(MSDC_CFG, MSDC_CFG_CKMOD_HS400, hs400_src);

    if (div >= MSDC_MAX_FREQ_DIV) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"but, div<%d> power tuning", div);
        return msdc_power_tuning(host);
#ifdef CONFIG_EMMC_50_FEATURE
    } else if((mode == 3) && (host->id == 3)){ //when HS400 low freq, you cannot change to mode 2 (DDR mode), else read data will be latched by clk, but not ds pin when card speed mode is still HS400.
        if(hs400_src == 1){
            return 0;
#if 0
            hs400_src = 0; //change from 400Mhz to 800Mhz, because CCKDIV is invalid when 400Mhz clk src.
            msdc_clock_src[host->id] = MSDC_CLKSRC_800MHZ; //switch to 800Mhz
            host->hw->clk_src = msdc_clock_src[host->id];
            msdc_select_clksrc(host, host->hw->clk_src);
#endif
        }
        msdc_clk_stable(host,mode, div, hs400_src);
        host->sclk = hclks[host->hw->clk_src]/(2*4*(div+1));

        ERR_MSG("new div<%d>, mode<%d> new freq.<%dKHz>", div + 1, mode,host->sclk/1000);
        return 0;
#endif
    } else if(mode == 1){
        mode = 0;
        msdc_clk_stable(host,mode, div, hs400_src);
        host->sclk = (div == 0) ? hclks[host->hw->clk_src]/2 : hclks[host->hw->clk_src]/(4*div);

        MSDC_DBG_PRINT(MSDC_DEBUG,"new div<%d>, mode<%d> new freq.<%dKHz>", div, mode,host->sclk/1000);
        return 0;
    }
    else{
        msdc_clk_stable(host,mode, div + 1, hs400_src);
        host->sclk = (mode == 2) ? hclks[host->hw->clk_src]/(2*4*(div+1)) : hclks[host->hw->clk_src]/(4*(div+1));
        MSDC_DBG_PRINT(MSDC_DEBUG,"new div<%d>, mode<%d> new freq.<%dKHz>", div + 1, mode,host->sclk/1000);
        return 0;
    }
}

static int msdc_tune_cmdrsp(struct msdc_host *host)
{
    int result = 0;
    u32 base = host->base;
    u32 sel = 0;
    u32 cur_rsmpl = 0, orig_rsmpl;
    u32 cur_rrdly = 0, orig_rrdly;
    u32 cur_cntr  = 0,orig_cmdrtc;
    u32 cur_dl_cksel = 0, orig_dl_cksel;
    u32 clkmode;
    int hs400 = 0;

#ifdef CONFIG_ARCH_MT8590_ICX
    printk(KERN_WARNING "[MSDC%u] %s \n", host->id, __func__);
#endif /*CONFIG_ARCH_MT8590_ICX*/

    sdr_get_field(MSDC_IOCON, MSDC_IOCON_RSPL, orig_rsmpl);
    sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, orig_rrdly);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP, orig_cmdrtc);
    sdr_get_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL, orig_dl_cksel);
    sdr_get_field(MSDC_CFG,MSDC_CFG_CKMOD,clkmode);
    hs400 = (clkmode == 3) ? 1 : 0;
    if (unlikely(dumpMSDC()))
    {
	    AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"sd_tune_ori RSPL",orig_rsmpl);
	    AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"sd_tune_ori RRDLY",orig_rrdly);
    }
#if 1
    if (host->mclk >= 100000000){
        sel = 1;
        //sdr_set_field(MSDC_PATCH_BIT0, MSDC_CKGEN_RX_SDCLKO_SEL,0);
    }
    else {
        sdr_set_field(MSDC_PATCH_BIT1,MSDC_PATCH_BIT1_CMD_RSP,1);
        //sdr_set_field(MSDC_PATCH_BIT0, MSDC_CKGEN_RX_SDCLKO_SEL,1);
        sdr_set_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL,0);
    }

    cur_rsmpl = (orig_rsmpl + 1);
    msdc_set_smpl(host, hs400, cur_rsmpl % 2, TYPE_CMD_RESP_EDGE, NULL);
	if (host->mclk <= 400000){//In sd/emmc init flow, fix rising edge for latching cmd response
        msdc_set_smpl(host, hs400, 0, TYPE_CMD_RESP_EDGE, NULL);
			cur_rsmpl = 2;
		}
    if(cur_rsmpl >= 2){
        cur_rrdly = (orig_rrdly + 1);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, cur_rrdly % 32);
    }
    if(cur_rrdly >= 32){
        if(sel){
            cur_cntr = (orig_cmdrtc + 1) ;
            sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP, cur_cntr % 8);
        }
    }
    if(cur_cntr >= 8){
        if(sel){
            cur_dl_cksel = (orig_dl_cksel +1);
            sdr_set_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL, cur_dl_cksel % 8);
        }
    }
    ++(host->t_counter.time_cmd);
    if((sel && host->t_counter.time_cmd == CMD_TUNE_UHS_MAX_TIME)||(sel == 0 && host->t_counter.time_cmd == CMD_TUNE_HS_MAX_TIME)){
#ifdef MSDC_LOWER_FREQ
        result = msdc_lower_freq(host);
#else
        result = 1;
#endif
        host->t_counter.time_cmd = 0;
    }
#else
    if (orig_rsmpl == 0) {
        cur_rsmpl = 1;
        msdc_set_smpl(host, hs400, cur_rsmpl, TYPE_CMD_RESP_EDGE, NULL);
    } else {
        cur_rsmpl = 0;
        msdc_set_smpl(host, hs400, cur_rsmpl, TYPE_CMD_RESP_EDGE, NULL); // need second layer
        cur_rrdly = (orig_rrdly + 1);
        if (cur_rrdly >= 32) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"failed to update rrdly<%d>", cur_rrdly);
            sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, 0);
        #ifdef MSDC_LOWER_FREQ
            return (msdc_lower_freq(host));
        #else
            return 1;
        #endif
        }
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, cur_rrdly);
    }

#endif
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_RSPL, orig_rsmpl);
    sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, orig_rrdly);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP, orig_cmdrtc);
    sdr_get_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL, orig_dl_cksel);
    MSDC_DBG_PRINT(MSDC_DEBUG,"TUNE_CMD: rsmpl<%d> rrdly<%d> cmdrtc<%d> dl_cksel<%d> sfreq.<%d>", orig_rsmpl, orig_rrdly,orig_cmdrtc,orig_dl_cksel,host->sclk);
    if (unlikely(dumpMSDC()))
    {
		  AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"sd_tune_ok RSPL",orig_rsmpl);
		  AddStorageTrace(STORAGE_LOGGER_MSG_MSDC_DO,msdc_do_request,"sd_tune_ok RRDLY",orig_rrdly);
    }
    return result;
}

#ifdef CONFIG_EMMC_50_FEATURE
int hs400_restore_pad_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        mtk_msdc_host[3]->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
    }
    return 0;
}
int hs400_restore_pb1(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(!restore)
            sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_WRDAT_CRCS_TA_CNTR, 0x2);
        sdr_get_field((MSDC_PATCH_BIT1), MSDC_PB1_WRDAT_CRCS_TA_CNTR, mtk_msdc_host[3]->saved_para.wrdat_crc_ta_cntr);
    }
    return 0;
}
int hs400_restore_ddly0(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        mtk_msdc_host[3]->saved_para.ddly0 = sdr_read32(MSDC_DAT_RDDLY0);
    }
    return 0;
}
int hs400_restore_ddly1(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        mtk_msdc_host[3]->saved_para.ddly1 = sdr_read32(MSDC_DAT_RDDLY1);
    }
    return 0;
}

int hs400_restore_cmd_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(!restore){
            sdr_set_field(EMMC50_PAD_CMD_TUNE, MSDC_EMMC50_PAD_CMD_TUNE_TXDLY, 0x8);
        }
    }
    return 0;
}

int hs400_restore_dat01_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(0) { //(!restore){
            sdr_set_field(EMMC50_PAD_DAT01_TUNE, MSDC_EMMC50_PAD_DAT0_TXDLY, 0x4);
            sdr_set_field(EMMC50_PAD_DAT01_TUNE, MSDC_EMMC50_PAD_DAT1_TXDLY, 0x4);
        }
    }
    return 0;
}
int hs400_restore_dat23_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(0) { //(!restore){
            sdr_set_field(EMMC50_PAD_DAT23_TUNE, MSDC_EMMC50_PAD_DAT2_TXDLY, 0x4);
            sdr_set_field(EMMC50_PAD_DAT23_TUNE, MSDC_EMMC50_PAD_DAT3_TXDLY, 0x4);
        }
    }
    return 0;
}
int hs400_restore_dat45_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(0) { //(!restore){
            sdr_set_field(EMMC50_PAD_DAT45_TUNE, MSDC_EMMC50_PAD_DAT4_TXDLY, 0x4);
            sdr_set_field(EMMC50_PAD_DAT45_TUNE, MSDC_EMMC50_PAD_DAT5_TXDLY, 0x4);
        }
    }
    return 0;
}
int hs400_restore_dat67_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(0) { //(!restore){
            sdr_set_field(EMMC50_PAD_DAT67_TUNE, MSDC_EMMC50_PAD_DAT6_TXDLY, 0x4);
            sdr_set_field(EMMC50_PAD_DAT67_TUNE, MSDC_EMMC50_PAD_DAT7_TXDLY, 0x4);
        }
    }
    return 0;
}
int hs400_restore_ds_tune(int restore)
{
    u32 base = 0;

    if(mtk_msdc_host[3]){
        base = mtk_msdc_host[3]->base;
        if(0) { //(!restore){
            sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, 0x7);
            sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, 0x18);
        }
    }
    return 0;
}
/*
 *  2013-12-09
 *  different register settings between eMMC 4.5 backward speed mode and HS400 speed mode
 */
#define HS400_BACKUP_REG_NUM (12)
static struct msdc_reg_control hs400_backup_reg_list[HS400_BACKUP_REG_NUM] = {
	  /*   addr                                       mask       value    default     restore_func */
    {(MSDC_3_BASE + OFFSET_MSDC_PATCH_BIT0),        (MSDC_PB0_INT_DAT_LATCH_CK_SEL), 0x0, 0x0, NULL},
    {(MSDC_3_BASE + OFFSET_MSDC_PATCH_BIT1),        (MSDC_PB1_WRDAT_CRCS_TA_CNTR), 0x0, 0x0, hs400_restore_pb1}, // the defalut init value is 0x1, but HS400 need the value be 0x0
    {(MSDC_3_BASE + OFFSET_MSDC_IOCON),             (MSDC_IOCON_R_D_SMPL | MSDC_IOCON_DDLSEL | MSDC_IOCON_R_D_SMPL_SEL | MSDC_IOCON_R_D0SPL | MSDC_IOCON_W_D_SMPL_SEL | MSDC_IOCON_W_D_SMPL), 0x0, 0x0, NULL},
    {(MSDC_3_BASE + OFFSET_MSDC_PAD_TUNE),          (MSDC_PAD_TUNE_DATWRDLY | MSDC_PAD_TUNE_DATRRDLY), 0x0, 0x0, hs400_restore_pad_tune},
    {(MSDC_3_BASE + OFFSET_MSDC_DAT_RDDLY0),        (MSDC_DAT_RDDLY0_D3 | MSDC_DAT_RDDLY0_D2 | MSDC_DAT_RDDLY0_D1 | MSDC_DAT_RDDLY0_D0), 0x0, 0x0, hs400_restore_ddly0},
    {(MSDC_3_BASE + OFFSET_MSDC_DAT_RDDLY1),        (MSDC_DAT_RDDLY1_D7 | MSDC_DAT_RDDLY1_D6 | MSDC_DAT_RDDLY1_D5 | MSDC_DAT_RDDLY1_D4), 0x0, 0x0, hs400_restore_ddly1},
    {(MSDC_3_BASE + OFFSET_EMMC50_PAD_CMD_TUNE),    (MSDC_EMMC50_PAD_CMD_TUNE_TXDLY), 0x0, 0x00000200, hs400_restore_cmd_tune},
    {(MSDC_3_BASE + OFFSET_EMMC50_PAD_DS_TUNE),     (MSDC_EMMC50_PAD_DS_TUNE_DLY1 | MSDC_EMMC50_PAD_DS_TUNE_DLY3), 0x0, 0x0, hs400_restore_ds_tune},
    {(MSDC_3_BASE + OFFSET_EMMC50_PAD_DAT01_TUNE),  (MSDC_EMMC50_PAD_DAT0_TXDLY | MSDC_EMMC50_PAD_DAT1_TXDLY), 0x0, 0x01000100, hs400_restore_dat01_tune},
    {(MSDC_3_BASE + OFFSET_EMMC50_PAD_DAT23_TUNE),  (MSDC_EMMC50_PAD_DAT2_TXDLY | MSDC_EMMC50_PAD_DAT3_TXDLY), 0x0, 0x01000100, hs400_restore_dat23_tune},
    {(MSDC_3_BASE + OFFSET_EMMC50_PAD_DAT45_TUNE),  (MSDC_EMMC50_PAD_DAT4_TXDLY | MSDC_EMMC50_PAD_DAT5_TXDLY), 0x0, 0x01000100, hs400_restore_dat45_tune},
    {(MSDC_3_BASE + OFFSET_EMMC50_PAD_DAT67_TUNE),  (MSDC_EMMC50_PAD_DAT6_TXDLY | MSDC_EMMC50_PAD_DAT7_TXDLY), 0x0, 0x01000100, hs400_restore_dat67_tune},
};

/*
 *  2013-12-09
 *  when switch from eMMC 4.5 backward speed mode to HS400 speed mode
 *  do back up the eMMC 4.5 backward speed mode tunning result, and init them with defalut value for HS400 speed mode
 */
static void emmc_hs400_backup(void)
{
    int i = 0, err = 0;

    for(i = 0; i < HS400_BACKUP_REG_NUM; i++)
    {
        sdr_get_field(hs400_backup_reg_list[i].addr, hs400_backup_reg_list[i].mask,  hs400_backup_reg_list[i].value);
        if(hs400_backup_reg_list[i].restore_func){
            err = hs400_backup_reg_list[i].restore_func(0);
            if(err) {
                printk(KERN_ERR "[%s]: failed to restore reg[0x%x][0x%x], expected value[0x%x], actual value[0x%x] err=0x%x",
                        __func__, hs400_backup_reg_list[i].addr, hs400_backup_reg_list[i].mask, hs400_backup_reg_list[i].default_value, sdr_read32(hs400_backup_reg_list[i].addr), err);
            }
        }
    }

    return;
}
/*
 *  2013-12-09
 *  when switch from HS400 speed mode to eMMC 4.5 backward speed mode
 *  do restore the eMMC 4.5 backward speed mode tunning result
 */
static void emmc_hs400_restore(void)
{
    int i = 0, err = 0;

    for(i = 0; i < HS400_BACKUP_REG_NUM; i++)
    {
        sdr_set_field(hs400_backup_reg_list[i].addr, hs400_backup_reg_list[i].mask,  hs400_backup_reg_list[i].value);
        if(hs400_backup_reg_list[i].restore_func){
            err = hs400_backup_reg_list[i].restore_func(1);
            if(err) {
                printk(KERN_ERR "[%s]:failed to restore reg[0x%x][0x%x], expected value[0x%x], actual value[0x%x] err=0x%x",
                        __func__, hs400_backup_reg_list[i].addr, hs400_backup_reg_list[i].mask, hs400_backup_reg_list[i].value, sdr_read32(hs400_backup_reg_list[i].addr), err);
            }
        }
#ifndef CONFIG_ICX_SILENT_LOG
        printk("[%s]:i:%d, reg=0x%x, value=0x%x\n", __func__, i, hs400_backup_reg_list[i].addr, sdr_read32(hs400_backup_reg_list[i].addr));
#else
        pr_debug("[%s] i=%d, reg=0x%08x, value=0x%08x\n",
                __func__, i, hs400_backup_reg_list[i].addr,
                sdr_read32(hs400_backup_reg_list[i].addr));
#endif
    }

    return;
}

/*
 *  2013-12-09
 *  HS400 error tune flow of read/write data error
 *  HS400 error tune flow of cmd error is same as eMMC4.5 backward speed mode.
 */
int emmc_hs400_tune_rw(struct msdc_host *host)
{
    u32 base = host->base;
    int cur_ds_dly1 = 0, cur_ds_dly3 = 0, orig_ds_dly1 = 0, orig_ds_dly3 = 0;
    int err = 0;

    if((host->id != 3) || (host->ddr != MSDC_STATE_HS400)){
        return err;
    }

//    if(!host->error_tune_enable) {
//        return 1;
//    }

    sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, orig_ds_dly1);
    sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, orig_ds_dly3);

    if(g_ett_tune){
        cur_ds_dly3 = orig_ds_dly3 + 1;
        cur_ds_dly1 = orig_ds_dly1;
        if(cur_ds_dly3 >= 32)
        {
            cur_ds_dly3 = 0;
            cur_ds_dly1 = orig_ds_dly1 + 1;
            if(cur_ds_dly1 >= 32){
                cur_ds_dly1 = 0;
            }
        }
    }else {
        cur_ds_dly1 = orig_ds_dly1 - 1;
        cur_ds_dly3 = orig_ds_dly3;
        if(cur_ds_dly1 < 0)
        {
            cur_ds_dly1 = 17;
            cur_ds_dly3 = orig_ds_dly3 + 1;
            if(cur_ds_dly3 >= 32){
                cur_ds_dly3 = 0;
            }
        }
    }

    if(++host->t_counter.time_hs400 == (g_ett_tune ? (32 * 32) : MAX_HS400_TUNE_COUNT)) {
        ERR_MSG("Failed to update EMMC50_PAD_DS_TUNE_DLY, cur_ds_dly3=0x%x, cur_ds_dly1=0x%x", cur_ds_dly3, cur_ds_dly1);
#ifdef MSDC_LOWER_FREQ
        err = msdc_lower_freq(host);
#else
        err = 1;
#endif
        goto out;
    }else {
        sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, cur_ds_dly1);
        if(cur_ds_dly3 != orig_ds_dly3){
            sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, cur_ds_dly3);
        }
#ifndef CONFIG_ICX_SILENT_LOG
        INIT_MSG("HS400_TUNE: orig_ds_dly1<0x%x>, orig_ds_dly3<0x%x>, cur_ds_dly1<0x%x>, cur_ds_dly3<0x%x>",
                                orig_ds_dly1, orig_ds_dly3, cur_ds_dly1, cur_ds_dly3 );
#else
        pr_info("HS400_TUNE: dly1=0x%x->0x%x, dly3=0x%x->0x%x\n",
                orig_ds_dly1, cur_ds_dly1, orig_ds_dly3, cur_ds_dly3);
#endif
   }
out:
    return err;
}
#endif
static int msdc_tune_read(struct msdc_host *host)
{
    u32 base = host->base;
    u32 sel = 0;
    u32 ddr = 0, hs400 = 0;
    u32 dcrc;
    u32 clkmode = 0;
    u32 cur_rxdly0, cur_rxdly1;
    u32 cur_dsmpl = 0, orig_dsmpl;
    u32 cur_dsel = 0,orig_dsel;
    u32 cur_dl_cksel = 0,orig_dl_cksel;
    u32 cur_dat0 = 0, cur_dat1 = 0, cur_dat2 = 0, cur_dat3 = 0,
    cur_dat4 = 0, cur_dat5 = 0, cur_dat6 = 0, cur_dat7 = 0;
    u32 orig_dat0, orig_dat1, orig_dat2, orig_dat3, orig_dat4, orig_dat5, orig_dat6, orig_dat7;
    int result = 0;

#ifdef CONFIG_ARCH_MT8590_ICX
    printk(KERN_WARNING "[MSDC%u] %s \n", host->id, __func__);
#endif /*CONFIG_ARCH_MT8590_ICX*/

	#if 1
    if (host->mclk >= 100000000){
        sel = 1;}
    else{
        sdr_set_field(MSDC_PATCH_BIT0, MSDC_CKGEN_MSDC_DLY_SEL, 0);
    }
    sdr_get_field(MSDC_CFG,MSDC_CFG_CKMOD,clkmode);
    ddr = (clkmode == 2) ? 1 : 0;
    hs400 = (clkmode == 3) ? 1 : 0;

    sdr_get_field(MSDC_PATCH_BIT0, MSDC_CKGEN_MSDC_DLY_SEL, orig_dsel);
    sdr_get_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL, orig_dl_cksel);
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_DSPL, orig_dsmpl);

    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
    cur_dsmpl = (orig_dsmpl + 1) ;
    msdc_set_smpl(host, hs400, cur_dsmpl % 2, TYPE_READ_DATA_EDGE, NULL);

    if(cur_dsmpl >= 2){
        sdr_get_field(SDC_DCRC_STS, SDC_DCRC_STS_POS | SDC_DCRC_STS_NEG, dcrc);
        if (!ddr) dcrc &= ~SDC_DCRC_STS_NEG;
        cur_rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);
        cur_rxdly1 = sdr_read32(MSDC_DAT_RDDLY1);

            orig_dat0 = (cur_rxdly0 >> 24) & 0x1F;
            orig_dat1 = (cur_rxdly0 >> 16) & 0x1F;
            orig_dat2 = (cur_rxdly0 >>  8) & 0x1F;
            orig_dat3 = (cur_rxdly0 >>  0) & 0x1F;
            orig_dat4 = (cur_rxdly1 >> 24) & 0x1F;
            orig_dat5 = (cur_rxdly1 >> 16) & 0x1F;
            orig_dat6 = (cur_rxdly1 >>  8) & 0x1F;
            orig_dat7 = (cur_rxdly1 >>  0) & 0x1F;

        if (ddr) {
            cur_dat0 = (dcrc & (1 << 0) || dcrc & (1 <<  8)) ? (orig_dat0 + 1) : orig_dat0;
            cur_dat1 = (dcrc & (1 << 1) || dcrc & (1 <<  9)) ? (orig_dat1 + 1) : orig_dat1;
            cur_dat2 = (dcrc & (1 << 2) || dcrc & (1 << 10)) ? (orig_dat2 + 1) : orig_dat2;
            cur_dat3 = (dcrc & (1 << 3) || dcrc & (1 << 11)) ? (orig_dat3 + 1) : orig_dat3;
			cur_dat4 = (dcrc & (1 << 4) || dcrc & (1 << 12)) ? (orig_dat4 + 1) : orig_dat4;
            cur_dat5 = (dcrc & (1 << 5) || dcrc & (1 << 13)) ? (orig_dat5 + 1) : orig_dat5;
            cur_dat6 = (dcrc & (1 << 6) || dcrc & (1 << 14)) ? (orig_dat6 + 1) : orig_dat6;
            cur_dat7 = (dcrc & (1 << 7) || dcrc & (1 << 15)) ? (orig_dat7 + 1) : orig_dat7;
        } else {
            cur_dat0 = (dcrc & (1 << 0)) ? (orig_dat0 + 1) : orig_dat0;
            cur_dat1 = (dcrc & (1 << 1)) ? (orig_dat1 + 1) : orig_dat1;
            cur_dat2 = (dcrc & (1 << 2)) ? (orig_dat2 + 1) : orig_dat2;
            cur_dat3 = (dcrc & (1 << 3)) ? (orig_dat3 + 1) : orig_dat3;
			cur_dat4 = (dcrc & (1 << 4)) ? (orig_dat4 + 1) : orig_dat4;
        	cur_dat5 = (dcrc & (1 << 5)) ? (orig_dat5 + 1) : orig_dat5;
        	cur_dat6 = (dcrc & (1 << 6)) ? (orig_dat6 + 1) : orig_dat6;
        	cur_dat7 = (dcrc & (1 << 7)) ? (orig_dat7 + 1) : orig_dat7;
        }


            cur_rxdly0 = ((cur_dat0 & 0x1F) << 24) | ((cur_dat1 & 0x1F) << 16) |
            	         ((cur_dat2 & 0x1F) << 8)  | ((cur_dat3 & 0x1F) << 0);
            cur_rxdly1 = ((cur_dat4 & 0x1F) << 24) | ((cur_dat5 & 0x1F) << 16) |
            	         ((cur_dat6 & 0x1F) << 8)  | ((cur_dat7 & 0x1F) << 0);


        sdr_write32(MSDC_DAT_RDDLY0, cur_rxdly0);
        sdr_write32(MSDC_DAT_RDDLY1, cur_rxdly1);

		}
    if((cur_dat0 >= 32) || (cur_dat1 >= 32) || (cur_dat2 >= 32) || (cur_dat3 >= 32)||
        (cur_dat4 >= 32) || (cur_dat5 >= 32) || (cur_dat6 >= 32) || (cur_dat7 >= 32)){
        if(sel){
			sdr_write32(MSDC_DAT_RDDLY0, 0);
	        sdr_write32(MSDC_DAT_RDDLY1, 0);
            cur_dsel = (orig_dsel + 1) ;
            sdr_set_field(MSDC_PATCH_BIT0, MSDC_CKGEN_MSDC_DLY_SEL, cur_dsel % 32);
        }
    }
    if(cur_dsel >= 32 ){
        if(clkmode == 1 && sel){
            cur_dl_cksel = (orig_dl_cksel + 1);
            sdr_set_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL, cur_dl_cksel % 8);
        }
    }
    ++(host->t_counter.time_read);
    if((sel == 1 && clkmode == 1 && host->t_counter.time_read == READ_TUNE_UHS_CLKMOD1_MAX_TIME)||
        (sel == 1 && (clkmode == 0 ||clkmode == 2) && host->t_counter.time_read == READ_TUNE_UHS_MAX_TIME)||
        (sel == 0 && (clkmode == 0 ||clkmode == 2) && host->t_counter.time_read == READ_TUNE_HS_MAX_TIME)){
#ifdef MSDC_LOWER_FREQ
        result = msdc_lower_freq(host);
#else
        result = 1;
#endif
        host->t_counter.time_read = 0;
    }
#else
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);

    cur_rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);
    cur_rxdly1 = sdr_read32(MSDC_DAT_RDDLY1);
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_DSPL, orig_dsmpl);
    if (orig_dsmpl == 0) {
        cur_dsmpl = 1;
        msdc_set_smpl(host, hs400, cur_dsmpl, TYPE_READ_DATA_EDGE, NULL);
    } else {
        cur_dsmpl = 0;
        msdc_set_smpl(host, hs400, cur_dsmpl, TYPE_READ_DATA_EDGE, NULL); // need second layer

        sdr_get_field(SDC_DCRC_STS, SDC_DCRC_STS_POS | SDC_DCRC_STS_NEG, dcrc);
        if (!ddr) dcrc &= ~SDC_DCRC_STS_NEG;

        if (sdr_read32(MSDC_ECO_VER) >= 4) {
            orig_dat0 = (cur_rxdly0 >> 24) & 0x1F;
            orig_dat1 = (cur_rxdly0 >> 16) & 0x1F;
            orig_dat2 = (cur_rxdly0 >>  8) & 0x1F;
            orig_dat3 = (cur_rxdly0 >>  0) & 0x1F;
            orig_dat4 = (cur_rxdly1 >> 24) & 0x1F;
            orig_dat5 = (cur_rxdly1 >> 16) & 0x1F;
            orig_dat6 = (cur_rxdly1 >>  8) & 0x1F;
            orig_dat7 = (cur_rxdly1 >>  0) & 0x1F;
        } else {
            orig_dat0 = (cur_rxdly0 >>  0) & 0x1F;
            orig_dat1 = (cur_rxdly0 >>  8) & 0x1F;
            orig_dat2 = (cur_rxdly0 >> 16) & 0x1F;
            orig_dat3 = (cur_rxdly0 >> 24) & 0x1F;
            orig_dat4 = (cur_rxdly1 >>  0) & 0x1F;
            orig_dat5 = (cur_rxdly1 >>  8) & 0x1F;
            orig_dat6 = (cur_rxdly1 >> 16) & 0x1F;
            orig_dat7 = (cur_rxdly1 >> 24) & 0x1F;
        }

        if (ddr) {
            cur_dat0 = (dcrc & (1 << 0) || dcrc & (1 << 8))  ? (orig_dat0 + 1) : orig_dat0;
            cur_dat1 = (dcrc & (1 << 1) || dcrc & (1 << 9))  ? (orig_dat1 + 1) : orig_dat1;
            cur_dat2 = (dcrc & (1 << 2) || dcrc & (1 << 10)) ? (orig_dat2 + 1) : orig_dat2;
            cur_dat3 = (dcrc & (1 << 3) || dcrc & (1 << 11)) ? (orig_dat3 + 1) : orig_dat3;
        } else {
            cur_dat0 = (dcrc & (1 << 0)) ? (orig_dat0 + 1) : orig_dat0;
            cur_dat1 = (dcrc & (1 << 1)) ? (orig_dat1 + 1) : orig_dat1;
            cur_dat2 = (dcrc & (1 << 2)) ? (orig_dat2 + 1) : orig_dat2;
            cur_dat3 = (dcrc & (1 << 3)) ? (orig_dat3 + 1) : orig_dat3;
        }
        cur_dat4 = (dcrc & (1 << 4)) ? (orig_dat4 + 1) : orig_dat4;
        cur_dat5 = (dcrc & (1 << 5)) ? (orig_dat5 + 1) : orig_dat5;
        cur_dat6 = (dcrc & (1 << 6)) ? (orig_dat6 + 1) : orig_dat6;
        cur_dat7 = (dcrc & (1 << 7)) ? (orig_dat7 + 1) : orig_dat7;

        if (cur_dat0 >= 32 || cur_dat1 >= 32 || cur_dat2 >= 32 || cur_dat3 >= 32) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"failed to update <%xh><%xh><%xh><%xh>", cur_dat0, cur_dat1, cur_dat2, cur_dat3);
            sdr_write32(MSDC_DAT_RDDLY0, 0);
            sdr_write32(MSDC_DAT_RDDLY1, 0);

#ifdef MSDC_LOWER_FREQ
            return (msdc_lower_freq(host));
#else
            return 1;
#endif
        }

        if (cur_dat4 >= 32 || cur_dat5 >= 32 || cur_dat6 >= 32 || cur_dat7 >= 32) {
            MSDC_DBG_PRINT(MSDC_DEBUG,"failed to update <%xh><%xh><%xh><%xh>", cur_dat4, cur_dat5, cur_dat6, cur_dat7);
            sdr_write32(MSDC_DAT_RDDLY0, 0);
            sdr_write32(MSDC_DAT_RDDLY1, 0);

#ifdef MSDC_LOWER_FREQ
            return (msdc_lower_freq(host));
#else
            return 1;
#endif
        }

        cur_rxdly0 = (cur_dat0 << 24) | (cur_dat1 << 16) | (cur_dat2 << 8) | (cur_dat3 << 0);
        cur_rxdly1 = (cur_dat4 << 24) | (cur_dat5 << 16) | (cur_dat6 << 8) | (cur_dat7 << 0);

        sdr_write32(MSDC_DAT_RDDLY0, cur_rxdly0);
        sdr_write32(MSDC_DAT_RDDLY1, cur_rxdly1);
    }

#endif
    sdr_get_field(MSDC_PATCH_BIT0, MSDC_CKGEN_MSDC_DLY_SEL, orig_dsel);
    sdr_get_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL, orig_dl_cksel);
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_DSPL, orig_dsmpl);
    cur_rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);
    cur_rxdly1 = sdr_read32(MSDC_DAT_RDDLY1);
    MSDC_DBG_PRINT(MSDC_DEBUG,"TUNE_READ: dsmpl<%d> rxdly0<0x%x> rxdly1<0x%x> dsel<%d> dl_cksel<%d> sfreq.<%d>", orig_dsmpl, cur_rxdly0, cur_rxdly1,orig_dsel,orig_dl_cksel,host->sclk);

    return result;
}

static int msdc_tune_write(struct msdc_host *host)
{
    u32 base = host->base;

    //u32 cur_wrrdly = 0, orig_wrrdly;
    u32 cur_dsmpl = 0,  orig_dsmpl;
    u32 cur_rxdly0 = 0;
    u32 orig_dat0, orig_dat1, orig_dat2, orig_dat3;
    u32 cur_dat0 = 0,cur_dat1 = 0,cur_dat2 = 0,cur_dat3 = 0;
    u32 cur_d_cntr = 0 , orig_d_cntr;
    int result = 0;

    int sel = 0;
    int clkmode = 0;
    int hs400 = 0;

#ifdef CONFIG_ARCH_MT8590_ICX
    printk(KERN_WARNING "[MSDC%u] %s \n", host->id, __func__);
#endif /*CONFIG_ARCH_MT8590_ICX*/

#if 1
    if (host->mclk >= 100000000)
        sel = 1;
    else {
        sdr_set_field(MSDC_PATCH_BIT1,MSDC_PATCH_BIT1_WRDAT_CRCS,1);
    }
    sdr_get_field(MSDC_CFG,MSDC_CFG_CKMOD,clkmode);

    //sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, orig_wrrdly);
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_W_DSPL, orig_dsmpl);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, orig_d_cntr);

    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
    cur_dsmpl = (orig_dsmpl + 1);
    hs400 = (clkmode == 3) ? 1 : 0;
    msdc_set_smpl(host, hs400, cur_dsmpl % 2, TYPE_WRITE_CRC_EDGE, NULL);
	#if 0
    if(cur_dsmpl >= 2){
        cur_wrrdly = (orig_wrrdly+1);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, cur_wrrdly % 32);
    }
	#endif
    if(cur_dsmpl >= 2){
        cur_rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);

        	orig_dat0 = (cur_rxdly0 >> 24) & 0x1F;
       	 	orig_dat1 = (cur_rxdly0 >> 16) & 0x1F;
       	 	orig_dat2 = (cur_rxdly0 >>  8) & 0x1F;
        	orig_dat3 = (cur_rxdly0 >>  0) & 0x1F;

        cur_dat0 = (orig_dat0 + 1); /* only adjust bit-1 for crc */
        cur_dat1 = orig_dat1;
        cur_dat2 = orig_dat2;
        cur_dat3 = orig_dat3;

            cur_rxdly0 = ((cur_dat0 & 0x1F) << 24) | ((cur_dat1 & 0x1F) << 16) |
               	       ((cur_dat2 & 0x1F) << 8) | ((cur_dat3 & 0x1F) << 0);


        sdr_write32(MSDC_DAT_RDDLY0, cur_rxdly0);
    }
    if(cur_dat0 >= 32){
        if(sel){
            cur_d_cntr= (orig_d_cntr + 1 );
            sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, cur_d_cntr % 8);
        }
    }
    ++(host->t_counter.time_write);
    if((sel == 0 && host->t_counter.time_write == WRITE_TUNE_HS_MAX_TIME) || (sel && host->t_counter.time_write == WRITE_TUNE_UHS_MAX_TIME)){
#ifdef MSDC_LOWER_FREQ
        result = msdc_lower_freq(host);
#else
        result = 1;
#endif
        host->t_counter.time_write = 0;
    }

#else

    /* Tune Method 2. just DAT0 */
    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
    cur_rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);
    if (sdr_read32(MSDC_ECO_VER) >= 4) {
        orig_dat0 = (cur_rxdly0 >> 24) & 0x1F;
        orig_dat1 = (cur_rxdly0 >> 16) & 0x1F;
        orig_dat2 = (cur_rxdly0 >>  8) & 0x1F;
        orig_dat3 = (cur_rxdly0 >>  0) & 0x1F;
    } else {
        orig_dat0 = (cur_rxdly0 >>  0) & 0x1F;
        orig_dat1 = (cur_rxdly0 >>  8) & 0x1F;
        orig_dat2 = (cur_rxdly0 >> 16) & 0x1F;
        orig_dat3 = (cur_rxdly0 >> 24) & 0x1F;
    }

    sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, orig_wrrdly);
    cur_wrrdly = orig_wrrdly;
    sdr_get_field(MSDC_IOCON,    MSDC_IOCON_W_DSPL,        orig_dsmpl );
    if (orig_dsmpl == 0) {
        cur_dsmpl = 1;
        msdc_set_smpl(host, hs400, cur_dsmpl, TYPE_WRITE_CRC_EDGE, NULL);
    } else {
        cur_dsmpl = 0;
        sdr_set_field(MSDC_IOCON, MSDC_IOCON_W_DSPL, cur_dsmpl);  // need the second layer

        cur_wrrdly = (orig_wrrdly + 1);
        if (cur_wrrdly < 32) {
            sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, cur_wrrdly);
        } else {
            cur_wrrdly = 0;
            sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, cur_wrrdly);  // need third

            cur_dat0 = orig_dat0 + 1; /* only adjust bit-1 for crc */
            cur_dat1 = orig_dat1;
            cur_dat2 = orig_dat2;
            cur_dat3 = orig_dat3;

            if (cur_dat0 >= 32) {
                MSDC_DBG_PRINT(MSDC_DEBUG,"update failed <%xh>", cur_dat0);
                sdr_write32(MSDC_DAT_RDDLY0, 0);

                #ifdef MSDC_LOWER_FREQ
                    return (msdc_lower_freq(host));
                #else
                    return 1;
                #endif
            }

            cur_rxdly0 = (cur_dat0 << 24) | (cur_dat1 << 16) | (cur_dat2 << 8) | (cur_dat3 << 0);
            sdr_write32(MSDC_DAT_RDDLY0, cur_rxdly0);
        }

    }

#endif
    //sdr_get_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, orig_wrrdly);
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_W_DSPL, orig_dsmpl);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, orig_d_cntr);
    cur_rxdly0 = sdr_read32(MSDC_DAT_RDDLY0);
    MSDC_DBG_PRINT(MSDC_DEBUG,"TUNE_WRITE: dsmpl<%d> rxdly0<0x%x> d_cntr<%d> sfreq.<%d>", orig_dsmpl,cur_rxdly0,orig_d_cntr,host->sclk);

    return result;
}

static int msdc_get_card_status(struct mmc_host *mmc, struct msdc_host *host, u32 *status)
{
    struct mmc_command cmd;
    struct mmc_request mrq;
    u32 err;

    memset(&cmd, 0, sizeof(struct mmc_command));
    cmd.opcode = MMC_SEND_STATUS;    // CMD13
    cmd.arg = host->app_cmd_arg;
    cmd.flags = MMC_RSP_SPI_R2 | MMC_RSP_R1 | MMC_CMD_AC;

    memset(&mrq, 0, sizeof(struct mmc_request));
    mrq.cmd = &cmd; cmd.mrq = &mrq;
    cmd.data = NULL;

    err = msdc_do_command(host, &cmd, 0, CMD_TIMEOUT);  // tune until CMD13 pass.

    if (status) {
        *status = cmd.resp[0];
    }

    return err;
}

//#define TUNE_FLOW_TEST
#ifdef TUNE_FLOW_TEST
static void msdc_reset_para(struct msdc_host *host)
{
    u32 base = host->base;
    u32 dsmpl, rsmpl, clkmode;
    int hs400 = 0;

    // because we have a card, which must work at dsmpl<0> and rsmpl<0>

    sdr_get_field(MSDC_IOCON, MSDC_IOCON_DSPL, dsmpl);
    sdr_get_field(MSDC_IOCON, MSDC_IOCON_RSPL, rsmpl);
    sdr_get_field(MSDC_CFG,MSDC_CFG_CKMOD,clkmode);
    hs400 = (clkmode == 3) ? 1 : 0;

    if (dsmpl == 0) {
        msdc_set_smpl(host, hs400, 1, TYPE_READ_DATA_EDGE, NULL);
        MSDC_DBG_PRINT(MSDC_DEBUG,"set dspl<0>");
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, 0);
    }

    if (rsmpl == 0) {
        msdc_set_smpl(host, hs400, 1, TYPE_CMD_RESP_EDGE, NULL);
        MSDC_DBG_PRINT(MSDC_DEBUG,"set rspl<0>");
        sdr_write32(MSDC_DAT_RDDLY0, 0);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, 0);
    }
}
#endif

static void msdc_dump_trans_error(struct msdc_host   *host,
                                  struct mmc_command *cmd,
                                  struct mmc_data    *data,
                                  struct mmc_command *stop,
                                  struct mmc_command *sbc)
{
    //u32 base = host->base;

    if ((cmd->opcode == 52) && (cmd->arg == 0xc00)) return;
    if ((cmd->opcode == 52) && (cmd->arg == 0x80000c08)) return;

    if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) { // by pass the SDIO CMD TO for SD/eMMC
        if ((host->hw->host_function == MSDC_SD) && (cmd->opcode == 5)) return;
    }else {
        if (cmd->opcode == 8) return;
    }
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
    if ((is_card_sdio(host)) && (atomic_read(&host->ot_work.autok_done) == 0))   // auto-K have not done or finished
    {
        return;
    }
#endif

    MSDC_DBG_PRINT(MSDC_STACK,"XXX CMD<%d><0x%x> Error<%d> Resp<0x%x>", cmd->opcode, cmd->arg, cmd->error, cmd->resp[0]);

    if (data) {
        MSDC_DBG_PRINT(MSDC_STACK,"XXX DAT block<%d> Error<%d>", data->blocks, data->error);
    }

    if (stop) {
        MSDC_DBG_PRINT(MSDC_STACK,"XXX STOP<%d><0x%x> Error<%d> Resp<0x%x>", stop->opcode, stop->arg, stop->error, stop->resp[0]);
    }

    if (sbc) {
        MSDC_DBG_PRINT(MSDC_DEBUG,"XXX SBC<%d><0x%x> Error<%d> Resp<0x%x>", sbc->opcode, sbc->arg, sbc->error, sbc->resp[0]);
    }

#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
    if((host->hw->host_function == MSDC_SDIO) &&
        ((cmd->error == -EIO) || (data->error == -EIO)))
    {
        //u32 vcore_uv = autok_get_current_vcore_offset();
#ifdef MTK_SDIO30_DETECT_THERMAL
        int cur_temperature = 0;
        cur_temperature = mtk_thermal_get_temp(MTK_THERMAL_SENSOR_CPU);

        //MSDC_ERR_PRINT(MSDC_ERROR,"XXX Vcore<0x%x> CPU_Temperature<%d>", vcore_uv, cur_temperature);
        MSDC_ERR_PRINT(MSDC_ERROR,"XXX CPU_Temperature<%d>", cur_temperature);
#endif // MTK_SDIO30_DETECT_THERMAL
    }
#endif

    if((host->hw->host_function == MSDC_SD) &&
            (host->sclk > 100000000) &&
            (data) &&
            (data->error != (unsigned int)-ETIMEDOUT))
    {
        if((data->flags & MMC_DATA_WRITE) && (host->write_timeout_uhs104))
            host->write_timeout_uhs104 = 0;
        if((data->flags & MMC_DATA_READ) && (host->read_timeout_uhs104))
            host->read_timeout_uhs104 = 0;
    }

    if((host->hw->host_function == MSDC_EMMC) &&
            (data) &&
            (data->error != (unsigned int)-ETIMEDOUT))
    {
        if((data->flags & MMC_DATA_WRITE) && (host->write_timeout_emmc))
            host->write_timeout_emmc = 0;
        if((data->flags & MMC_DATA_READ) && (host->read_timeout_emmc))
            host->read_timeout_emmc = 0;
    }
}

#define MSDC_VERIFY_NEED_TUNE     (0)
#define MSDC_VERIFY_ERROR         (1)
#define MSDC_VERIFY_NEED_NOT_TUNE (2)

#define IS_IN_CMD_SET(cmd_num, set) ((0x1ULL << cmd_num) & (set))
#define CMD_SET_FOR_MMC_TUNE_CASE1 (0x00000000FB260140ULL)
#define CMD_SET_FOR_MMC_TUNE_CASE2 (0x0000000000000080ULL)
#define CMD_SET_FOR_MMC_TUNE_CASE3 (0x0000000000001000ULL)
#define CMD_SET_FOR_MMC_TUNE_CASE4 (0x0000000000000020ULL)
#define CMD_SET_FOR_SD_TUNE_CASE1  (0x000000007B060040ULL)
#define CMD_SET_FOR_APP_TUNE_CASE1 (0x0008000000402000ULL)

static u32 msdc_status_verify_case1(struct msdc_host *host, struct mmc_command *cmd)
{
    struct mmc_host *mmc = host->mmc;
    u32 status = 0;
    u32 state = 0;
    u32 err = 0;
    unsigned long tmo = jiffies + POLLING_BUSY;
    u32 base = host->base;

    while (state != 4) {    /* until status to "tran" */
        msdc_reset_hw(host->id);
        while ((err = msdc_get_card_status(mmc, host, &status))) {
            ERR_MSG("CMD13 ERR<%d>", err);
            if (err != (unsigned int)-EIO) {
                return msdc_power_tuning(host);
            } else if (msdc_tune_cmdrsp(host)) {
                ERR_MSG("update cmd para failed");
                return MSDC_VERIFY_ERROR;
            }
        }

        state = R1_CURRENT_STATE(status);
        ERR_MSG("check card state<%d>", state);
        if (state == 5 || state == 6) {
            ERR_MSG("state<%d> need cmd12 to stop", state);
            msdc_send_stop(host);   /* don't tuning */
            spin_unlock(&host->lock);
            msleep(100);
            spin_lock(&host->lock);
            msdc_send_stop(host);   /* don't tuning */
            spin_unlock(&host->lock);
            msleep(100);
            spin_lock(&host->lock);
            msdc_send_stop(host);   /* don't tuning */
        }else if (state == 7) { /* busy in programing */
            ERR_MSG("state<%d> card is busy", state);
            spin_unlock(&host->lock);
            msleep(100);
            spin_lock(&host->lock);
        }else if (state != 4) {
            ERR_MSG("state<%d> ??? ", state);
            return msdc_power_tuning(host);
        }

        if (time_after(jiffies, tmo)) {
            ERR_MSG("abort timeout. Do power cycle");
            if ((host->hw->host_function == MSDC_SD)
                && (host->sclk >= 100000000 || (host->ddr == MSDC_STATE_DDR)))
                host->sd_30_busy++;
            return msdc_power_tuning(host);
        }
    }

    msdc_reset_hw(host->id);
    return MSDC_VERIFY_NEED_TUNE;
}

static u32 msdc_status_verify_case2(struct msdc_host *host, struct mmc_command *cmd)
{
    struct mmc_host *mmc = host->mmc;
    u32 status = 0;
    u32 state = 0;
    u32 err = 0;/*0: can tune normaly; 1: err hapen; 2: tune pass;*/
    struct mmc_card *card = host->mmc->card;
    u32 base = host->base;

    while (1) {
        msdc_reset_hw(host->id);
        err = msdc_get_card_status(mmc, host, &status);
        if(!err){
            break;
        }else if (err != (unsigned int)-EIO) {
            ERR_MSG("CMD13 ERR<%d>", err);
            return msdc_power_tuning(host);
        }else if (msdc_tune_cmdrsp(host)) {
            ERR_MSG("update cmd para failed");
            return MSDC_VERIFY_ERROR;
        }
        ERR_MSG("CMD13 ERR<%d>", err);
    }
    state = R1_CURRENT_STATE(status);

    /*wether is right RCA*/
    if(cmd->arg == card->rca << 16){
        return (3 == state || 8 == state) ? MSDC_VERIFY_NEED_TUNE : MSDC_VERIFY_NEED_NOT_TUNE;
    }else{
        return (4 == state || 5 == state || 6 == state || 7 == state) ? MSDC_VERIFY_NEED_TUNE : MSDC_VERIFY_NEED_NOT_TUNE;
    }
}

static u32 msdc_status_verify_case3(struct msdc_host *host, struct mmc_command *cmd)
{
    struct mmc_host *mmc = host->mmc;
    u32 status = 0;
    u32 state = 0;
    u32 err = 0;/*0: can tune normaly; 1: tune pass;*/
    u32 base = host->base;

    while (1) {
        msdc_reset_hw(host->id);
        err = msdc_get_card_status(mmc, host, &status);
        if(!err){
            break;
        }else if (err != (unsigned int)-EIO) {
            ERR_MSG("CMD13 ERR<%d>", err);
            return msdc_power_tuning(host);
        }else if (msdc_tune_cmdrsp(host)) {
            ERR_MSG("update cmd para failed");
            return MSDC_VERIFY_ERROR;
        }
        ERR_MSG("CMD13 ERR<%d>", err);
    }
    state = R1_CURRENT_STATE(status);
    return (5 == state || 6 == state) ? MSDC_VERIFY_NEED_TUNE : MSDC_VERIFY_NEED_NOT_TUNE;
}

static u32 msdc_status_verify_case4(struct msdc_host *host, struct mmc_command *cmd)
{
    struct mmc_host *mmc = host->mmc;
    u32 status = 0;
    u32 state = 0;
    u32 err = 0;/*0: can tune normaly; 1: tune pass;*/
    u32 base = host->base;

    if(cmd->arg && (0x1UL << 15)){
        return MSDC_VERIFY_NEED_NOT_TUNE;
    }
    while (1) {
        msdc_reset_hw(host->id);
        err = msdc_get_card_status(mmc, host, &status);
        if(!err){
            break;
        }else if (err != (unsigned int)-EIO) {
            ERR_MSG("CMD13 ERR<%d>", err);
            break;
        }else if (msdc_tune_cmdrsp(host)) {
            ERR_MSG("update cmd para failed");
            return MSDC_VERIFY_ERROR;
        }
        ERR_MSG("CMD13 ERR<%d>", err);
    }
    state = R1_CURRENT_STATE(status);
    return 3 == state ? MSDC_VERIFY_NEED_NOT_TUNE : MSDC_VERIFY_NEED_TUNE;
}

static u32 msdc_status_verify(struct msdc_host *host, struct mmc_command *cmd){
    u32 base = host->base;

    if(!host->mmc || !host->mmc->card || !host->mmc->card->rca){ //card is not identify
        return MSDC_VERIFY_NEED_TUNE;
    }

    if(((host->hw->host_function == MSDC_EMMC) && IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_MMC_TUNE_CASE1))
        || ((host->hw->host_function == MSDC_SD) && IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_SD_TUNE_CASE1))
        || (host->app_cmd && IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_APP_TUNE_CASE1))){
        return msdc_status_verify_case1(host, cmd);
    }else if(IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_MMC_TUNE_CASE2)){
        return msdc_status_verify_case2(host, cmd);
    }else if(IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_MMC_TUNE_CASE3)){
        return msdc_status_verify_case3(host, cmd);
    }else if((host->hw->host_function == MSDC_EMMC) && IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_MMC_TUNE_CASE4)){
        return msdc_status_verify_case4(host, cmd);
#if 0
    }else if((host->hw->host_function == MSDC_EMMC) && IS_IN_CMD_SET(cmd->opcode, CMD_SET_FOR_MMC_TUNE_CASE5)){
        return msdc_status_verify_case5(host, cmd);
#endif
    }else{
        return MSDC_VERIFY_NEED_TUNE;
    }

}

/* ops.request */
static void msdc_ops_request_legacy(struct mmc_host *mmc, struct mmc_request *mrq)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_command *cmd;
    struct mmc_data *data;
    struct mmc_command *stop = NULL;
    struct mmc_command *sbc = NULL;
    /* === for sdio profile === */
    u32 old_H32 = 0, old_L32 = 0, new_H32 = 0, new_L32 = 0;
    u32 ticks = 0, opcode = 0, sizes = 0, bRx = 0;
    u32 status_verify = 0;

    msdc_reset_crc_tune_counter(host, all_counter);
    if (host->mrq) {
        ERR_MSG("XXX host->mrq<0x%p> cmd<%d>arg<0x%x>", host->mrq,
            host->mrq->cmd->opcode, host->mrq->cmd->arg);
        BUG();
    }

    if (!is_card_present(host) || host->power_mode == MMC_POWER_OFF) {
        ERR_MSG("cmd<%d> arg<0x%x> card<%d> power<%d>", mrq->cmd->opcode, mrq->cmd->arg,
            is_card_present(host), host->power_mode);
        mrq->cmd->error = (unsigned int)-ENOMEDIUM;

#if 1
        if (mrq->done)
            mrq->done(mrq); /* call done directly. */
#else
        mrq->cmd->retries = 0;  /* please don't retry. */
        mmc_request_done(mmc, mrq);
#endif

        return;
    }

    /* start to process */
    spin_lock(&host->lock);
    host->power_cycle_enable = 1;

    cmd = mrq->cmd;
    data = mrq->cmd->data;
    if (data)
        stop = data->stop;

#ifdef MTK_MSDC_USE_CMD23
    if (data)
        sbc = mrq->sbc;
#endif

    msdc_ungate_clock(host);  // set sw flag

    if (sdio_pro_enable) {  //=== for sdio profile ===
        if (mrq->cmd->opcode == 52 || mrq->cmd->opcode == 53) {
            //GPT_GetCounter64(&old_L32, &old_H32);
        }
    }

    host->mrq = mrq;

    while (msdc_do_request(mmc,mrq)) { // there is some error
        // becasue ISR executing time will be monitor, try to dump the info here.
        msdc_dump_trans_error(host, cmd, data, stop, sbc);

        if (is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ)) {
            goto out;  // sdio not tuning
        }

#ifdef MTK_MSDC_USE_CMD23
        if ((sbc != NULL) && (sbc->error == (unsigned int)-ETIMEDOUT)) {
            if (cmd->opcode == MMC_READ_MULTIPLE_BLOCK
                || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK) {
                /* not tuning, go out directly */
                pr_err("===[%s:%d]==cmd23 timeout==\n", __func__, __LINE__);
                goto out;
            }
        }
#endif

#ifdef MTK_MSDC_USE_CMD23
        /* cmd->error also set when autocmd23 crc error */
        if ((cmd->error == (unsigned int)-EIO)
            || (stop && (stop->error == (unsigned int)-EIO))
            || (sbc && (sbc->error == (unsigned int)-EIO))) {
#else
        if ((cmd->error == (unsigned int)-EIO)
            || (stop && (stop->error == (unsigned int)-EIO))) {
#endif
            if (msdc_tune_cmdrsp(host)) {
                ERR_MSG("failed to updata cmd para");
                goto out;
            }
        }

        if (data && (data->error == (unsigned int)-EIO)) {
#ifdef CONFIG_EMMC_50_FEATURE
            if ((host->id == 3) && (host->ddr == MSDC_STATE_HS400)) {
                if (emmc_hs400_tune_rw(host)) {
                    ERR_MSG("failed to updata write para");
                    goto out;
                }
            } else if (data->flags & MMC_DATA_READ) {   /* read */
                if (msdc_tune_read(host)) {
                    ERR_MSG("failed to updata read para");
                    goto out;
                }
            } else {
                if (msdc_tune_write(host)) {
                    ERR_MSG("failed to updata write para");
                    goto out;
                }
            }
#else
             if (data->flags & MMC_DATA_READ) {  /* read */
                if (msdc_tune_read(host)) {
                    ERR_MSG("failed to updata read para");
                    goto out;
                }
            } else {
                if (msdc_tune_write(host)) {
                    ERR_MSG("failed to updata write para");
                    goto out;
                }
            }
#endif
        }

#ifdef CONFIG_ARCH_MT8590_ICX
        /* CMD7 cannot re-send the same command */
        if (cmd->opcode == MMC_SELECT_CARD && cmd->error != 0) {
                    goto out;
        }
#endif/*CONFIG_ARCH_MT8590_ICX*/

        status_verify = msdc_status_verify(host, cmd);
        if(MSDC_VERIFY_ERROR == status_verify){
            ERR_MSG("status verify failed");
            /*data_abort = 1;*/
            if (host->hw->host_function == MSDC_SD) {
                goto out;
            }
        }else if(MSDC_VERIFY_NEED_NOT_TUNE == status_verify){
            /* clear the error condition. */
            ERR_MSG("need not error tune");
            cmd->error = 0;
            goto out;
        }

        /* CMD TO -> not tuning */
        if (cmd->error == (unsigned int)-ETIMEDOUT
                && cmd->opcode != MMC_READ_SINGLE_BLOCK
                && cmd->opcode != MMC_READ_MULTIPLE_BLOCK
                && cmd->opcode != MMC_WRITE_BLOCK
                && cmd->opcode != MMC_WRITE_MULTIPLE_BLOCK) {
                    goto out;
        }

        if (cmd->error == (unsigned int)-ENOMEDIUM) {
            goto out;
        }

        // [ALPS114710] Patch for data timeout issue.
        if (data && (data->error == (unsigned int)-ETIMEDOUT)) {
            if (data->flags & MMC_DATA_READ) {
                if (!(host->sw_timeout) &&
                    (host->hw->host_function == MSDC_SD) &&
                    (host->sclk > 100000000) &&
                    (host->read_timeout_uhs104 < MSDC_MAX_R_TIMEOUT_TUNE)) {
                    if (host->t_counter.time_read)
                        host->t_counter.time_read--;
                    host->read_timeout_uhs104++;
                    msdc_tune_read(host);
                } else if ((host->sw_timeout)
                       || (host->read_timeout_uhs104 >= MSDC_MAX_R_TIMEOUT_TUNE)
                       || (++(host->read_time_tune) > MSDC_MAX_TIMEOUT_RETRY)) {
                    ERR_MSG
                        ("msdc%d exceed max read timeout retry times(%d) or SW timeout(%d) or read timeout tuning times(%d),Power cycle",
                         host->id, host->read_time_tune, host->sw_timeout,
                         host->read_timeout_uhs104);
                    if (msdc_power_tuning(host))
                        goto out;
                }
            } else if (data->flags & MMC_DATA_WRITE) {
                if ((!(host->sw_timeout)) &&
                    (host->hw->host_function == MSDC_SD) &&
                    (host->sclk > 100000000) &&
                    (host->write_timeout_uhs104 < MSDC_MAX_W_TIMEOUT_TUNE)) {
                    if (host->t_counter.time_write)
                        host->t_counter.time_write--;
                    host->write_timeout_uhs104++;
                    msdc_tune_write(host);
                } else if (!(host->sw_timeout) &&
                       (host->hw->host_function == MSDC_EMMC) &&
                       (host->write_timeout_emmc < MSDC_MAX_W_TIMEOUT_TUNE_EMMC)) {
                    if (host->t_counter.time_write)
                        host->t_counter.time_write--;
                    host->write_timeout_emmc++;

#ifdef CONFIG_EMMC_50_FEATURE
                    if ((host->id == 3) && (host->ddr == MSDC_STATE_HS400)) {
                        emmc_hs400_tune_rw(host);
                    } else {
                        msdc_tune_write(host);
                    }
#else
                    msdc_tune_write(host);
#endif
                } else if ((host->hw->host_function == MSDC_SD) && ((host->sw_timeout)
                           || (host->write_timeout_uhs104 >= MSDC_MAX_W_TIMEOUT_TUNE)
                           || (++(host->write_time_tune) > MSDC_MAX_TIMEOUT_RETRY))) {
                    ERR_MSG
                        ("msdc%d exceed max write timeout retry times(%d) or SW timeout(%d) or write timeout tuning time(%d),Power cycle",
                         host->id, host->write_time_tune, host->sw_timeout,
                         host->write_timeout_uhs104);
                    if (!(host->sd_30_busy) && msdc_power_tuning(host))
                        goto out;
                } else if ((host->hw->host_function == MSDC_EMMC)
                       && ((host->sw_timeout)
                           || (++(host->write_time_tune) > MSDC_MAX_TIMEOUT_RETRY_EMMC))) {
                    ERR_MSG
                        ("msdc%d exceed max write timeout retry times(%d) or SW timeout(%d) or write timeout tuning time(%d),Power cycle",
                         host->id, host->write_time_tune, host->sw_timeout,
                         host->write_timeout_emmc);
                    host->write_timeout_emmc = 0;
                    if (msdc_power_tuning(host))
                        goto out;
                }
            }
        }

        /* clear the error condition. */
        cmd->error = 0;
        if (data)
            data->error = 0;
        if (stop)
            stop->error = 0;

       //       stop->error = 0;

#ifdef MTK_MSDC_USE_CMD23
        if (sbc)
            sbc->error = 0;
#endif

        /* check if an app commmand. */
        if (host->app_cmd) {
            while (msdc_app_cmd(host->mmc, host)) {
                if (msdc_tune_cmdrsp(host)) {
                    ERR_MSG("failed to updata cmd para for app");
                    goto out;
                }
            }
        }

        if (!is_card_present(host)) {
            goto out;
        }
    }


    if ((host->read_time_tune)
        && (cmd->opcode == MMC_READ_SINGLE_BLOCK || cmd->opcode == MMC_READ_MULTIPLE_BLOCK)) {
        host->read_time_tune = 0;
        ERR_MSG("Read recover");
        msdc_dump_trans_error(host, cmd, data, stop, sbc);
    }
    if ((host->write_time_tune)
        && (cmd->opcode == MMC_WRITE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK)) {
        host->write_time_tune = 0;
        ERR_MSG("Write recover");
        msdc_dump_trans_error(host, cmd, data, stop, sbc);
    }
    host->sw_timeout = 0;
//    if (host->hw->host_function == MSDC_SD)
//        host->continuous_fail_request_count = 0;

out:
    msdc_reset_crc_tune_counter(host, all_counter);

#ifdef TUNE_FLOW_TEST
    if (!is_card_sdio(host)) {
        msdc_reset_para(host);
    }
#endif

    /* ==== when request done, check if app_cmd ==== */
    if (mrq->cmd->opcode == MMC_APP_CMD) {
        host->app_cmd = 1;
        host->app_cmd_arg = mrq->cmd->arg;  /* save the RCA */
    } else {
        host->app_cmd = 0;
        /* host->app_cmd_arg = 0; */
    }

    host->mrq = NULL;

    /* === for sdio profile === */
    if (sdio_pro_enable) {
        if (mrq->cmd->opcode == 52 || mrq->cmd->opcode == 53) {
            /* GPT_GetCounter64(&new_L32, &new_H32); */
            ticks = msdc_time_calc(old_L32, old_H32, new_L32, new_H32);

            opcode = mrq->cmd->opcode;
            if (mrq->cmd->data) {
                sizes = mrq->cmd->data->blocks * mrq->cmd->data->blksz;
                bRx = mrq->cmd->data->flags & MMC_DATA_READ ? 1 : 0;
            } else {
                bRx = mrq->cmd->arg & 0x80000000 ? 1 : 0;
            }

            if (!mrq->cmd->error) {
                msdc_performance(opcode, sizes, bRx, ticks);
            }
        }
    }

    msdc_gate_clock(host, 1);   /* clear flag. */
    //msdc_gate_clock(host, 0);   /* clear flag. */
    spin_unlock(&host->lock);
sdio_error_out:
    mmc_request_done(mmc, mrq);

    return;
}

static void msdc_tune_async_request(struct mmc_host *mmc, struct mmc_request *mrq)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_command *cmd;
    struct mmc_data *data;
    struct mmc_command *stop = NULL;
    struct mmc_command *sbc = NULL;
	int data_abort = 0;
    //int got_polarity = 0;
    //unsigned long flags;
    //msdc_reset_crc_tune_counter(host,all_counter);
    if(host->mrq){
#ifdef CONFIG_MTK_AEE_FEATURE
        aee_kernel_warning("MSDC","MSDC request not clear.\n host attached<0x%.8x> current<0x%.8x>.\n",(int)host->mrq,(int)mrq);
#else
        WARN_ON(host->mrq);
#endif
        MSDC_ERR_PRINT(MSDC_ERROR,"XXX host->mrq<0x%.8x> cmd<%d>arg<0x%x>", (int)host->mrq,host->mrq->cmd->opcode,host->mrq->cmd->arg);
        if(host->mrq->data){
            MSDC_ERR_PRINT(MSDC_ERROR,"XXX request data size<%d>",host->mrq->data->blocks * host->mrq->data->blksz);
            MSDC_ERR_PRINT(MSDC_ERROR,"XXX request attach to host force data timeout and retry");
            host->mrq->data->error = (unsigned int)-ETIMEDOUT;
		}
		else{
            MSDC_ERR_PRINT(MSDC_ERROR,"XXX request attach to host force cmd timeout and retry");
            host->mrq->cmd->error = (unsigned int)-ETIMEDOUT;
        }
        MSDC_ERR_PRINT(MSDC_ERROR,"XXX current request <0x%.8x> cmd<%d>arg<0x%x>",(int)mrq,mrq->cmd->opcode,mrq->cmd->arg);
        if(mrq->data)
            MSDC_ERR_PRINT(MSDC_ERROR,"XXX current request data size<%d>",mrq->data->blocks * mrq->data->blksz);
    }

    if (!is_card_present(host) || host->power_mode == MMC_POWER_OFF) {
        MSDC_ERR_PRINT(MSDC_ERROR,"cmd<%d> arg<0x%x> card<%d> power<%d>", mrq->cmd->opcode,mrq->cmd->arg, is_card_present(host), host->power_mode);
        mrq->cmd->error = (unsigned int)-ENOMEDIUM;
        //mrq->done(mrq);         // call done directly.
        return;
    }

    cmd = mrq->cmd;
    data = mrq->cmd->data;
    if (msdc_async_use_pio(mrq->data->host_cookie)){
        return;
    }
    if (data) stop = data->stop;
#ifdef MTK_MSDC_USE_CMD23
    if (data) sbc = mrq->sbc;
#endif

#ifdef MTK_MSDC_USE_CMD23
    if(((sbc == NULL) || (sbc && sbc->error == 0)) && (cmd->error == 0) && (data && data->error == 0) && (!stop || stop->error == 0))
#else
    if((cmd->error == 0) && (data && data->error == 0) && (!stop || stop->error == 0))
#endif
    {
        if(cmd->opcode == MMC_READ_SINGLE_BLOCK || cmd->opcode == MMC_READ_MULTIPLE_BLOCK)
            host->read_time_tune = 0;
        if(cmd->opcode == MMC_WRITE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK)
            host->write_time_tune = 0;
        host->rwcmd_time_tune = 0;
        host->power_cycle_enable = 1;
        return;
    }
    /* start to process */
    spin_lock(&host->lock);

    /*if(host->error & REQ_CMD_EIO)
        cmd->error = (unsigned int)-EIO;
    else if(host->error & REQ_CMD_TMO)
        cmd->error = (unsigned int)-ETIMEDOUT;
    */

    msdc_ungate_clock(host);  // set sw flag
    host->tune = 1;
    host->mrq = mrq;
    do{
        msdc_dump_trans_error(host, cmd, data, stop, sbc);         // becasue ISR executing time will be monitor, try to dump the info here.
        /*if((host->t_counter.time_cmd % 16 == 15)
        || (host->t_counter.time_read % 16 == 15)
            || (host->t_counter.time_write % 16 == 15))
        {
            spin_unlock(&host->lock);
            msleep(150);
            MSDC_ERR_PRINT(MSDC_ERROR,"sleep 150ms here!");   //sleep in tuning flow, to avoid printk watchdong timeout
            spin_lock(&host->lock);
            goto out;
        }*/

#ifdef MTK_MSDC_USE_CMD23
        if ((sbc != NULL) && (sbc->error == (unsigned int)-ETIMEDOUT)) {
            if (cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK ){
                /* not tuning, go out directly */
                printk("===[%s:%d]==cmd23 timeout==\n", __func__, __LINE__);
                goto out;
            }
        }
#endif

#ifdef MTK_MSDC_USE_CMD23
        /* cmd->error also set when autocmd23 crc error */
        if ((cmd->error == (unsigned int)-EIO) || (stop && (stop->error == (unsigned int)-EIO)) ||
                (sbc && (sbc->error == (unsigned int)-EIO)))
#else
        if ((cmd->error == (unsigned int)-EIO) || (stop && (stop->error == (unsigned int)-EIO)))
#endif
        {
            if (msdc_tune_cmdrsp(host)){
                MSDC_ERR_PRINT(MSDC_ERROR,"failed to updata cmd para");
                goto out;
            }
        }

        if (data && (data->error == (unsigned int)-EIO)) {
#ifdef CONFIG_EMMC_50_FEATURE
            if((host->id == 3) && (host->ddr == MSDC_STATE_HS400)){
                if(emmc_hs400_tune_rw(host)){
                    ERR_MSG("failed to updata write para");
                    goto out;
                }
            }else if (data->flags & MMC_DATA_READ) {  // read
                if (msdc_tune_read(host)) {
                    ERR_MSG("failed to updata read para");
                    goto out;
                }
            } else {
                if (msdc_tune_write(host)) {
                    ERR_MSG("failed to updata write para");
                    goto out;
                }
            }
#else
            if (data->flags & MMC_DATA_READ) {  // read
                if (msdc_tune_read(host)) {
                    MSDC_ERR_PRINT(MSDC_ERROR,"failed to updata read para");
                    goto out;
                }
            } else {
                if (msdc_tune_write(host)) {
                    MSDC_ERR_PRINT(MSDC_ERROR,"failed to updata write para");
                    goto out;
                }
            }
#endif
        }

        // bring the card to "tran" state
        // tuning param done if cmd crc error
        if (data) {
            if (msdc_abort_data(host)) {
                MSDC_ERR_PRINT(MSDC_ERROR,"abort failed");
                data_abort = 1;
                if(host->hw->host_function == MSDC_SD){
                    if(host->card_inserted){
                        MSDC_ERR_PRINT(MSDC_ERROR,"go to remove the bad card");
                        spin_unlock(&host->lock);
                        msdc_set_bad_card_and_remove(host);
                        spin_lock(&host->lock);
                    }
                    goto out;
                }
            }
        }

        // CMD TO -> not tuning. cmd->error also set when autocmd23 TO error
        if (cmd->error == (unsigned int)-ETIMEDOUT) {
            if(cmd->opcode == MMC_READ_SINGLE_BLOCK || cmd->opcode == MMC_READ_MULTIPLE_BLOCK || cmd->opcode == MMC_WRITE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK ){
                if((host->sw_timeout) || (++(host->rwcmd_time_tune) > MSDC_MAX_TIMEOUT_RETRY)){
                    MSDC_ERR_PRINT(MSDC_ERROR,"msdc%d exceed max r/w cmd timeout tune times(%d) or SW timeout(%d),Power cycle\n",host->id,host->rwcmd_time_tune,host->sw_timeout);
                    if(msdc_power_tuning(host))
                        goto out;
                }
            }else {
                goto out;
            }
        }

        if ( cmd->error == (unsigned int)-ENOMEDIUM ) {
            goto out;
        }

        // [ALPS114710] Patch for data timeout issue.
        if (data && (data->error == (unsigned int)-ETIMEDOUT)) {
            if (data->flags & MMC_DATA_READ) {
                if( !(host->sw_timeout) &&
                        (host->hw->host_function == MSDC_SD) &&
                        (host->sclk > 100000000) &&
                        (host->read_timeout_uhs104 < MSDC_MAX_R_TIMEOUT_TUNE)){
                    if(host->t_counter.time_read)
                        host->t_counter.time_read--;
                    host->read_timeout_uhs104++;
                    msdc_tune_read(host);
                }
                else if((host->sw_timeout) || (host->read_timeout_uhs104 >= MSDC_MAX_R_TIMEOUT_TUNE) || (++(host->read_time_tune) > MSDC_MAX_TIMEOUT_RETRY)){
					MSDC_DBG_PRINT(MSDC_STACK,"msdc%d exceed max read timeout retry times(%d) or SW timeout(%d) or read timeout tuning times(%d),Power cycle\n",host->id,host->read_time_tune,host->sw_timeout,host->read_timeout_uhs104);
                    if(msdc_power_tuning(host))
                        goto out;
                }
            }
            else if(data->flags & MMC_DATA_WRITE){
                if( !(host->sw_timeout) &&
                        (host->hw->host_function == MSDC_SD) &&
                        (host->sclk > 100000000) &&
                        (host->write_timeout_uhs104 < MSDC_MAX_W_TIMEOUT_TUNE)){
                    if(host->t_counter.time_write)
                        host->t_counter.time_write--;
                    host->write_timeout_uhs104++;
                    msdc_tune_write(host);
                } else if ( !(host->sw_timeout) &&
                        (host->hw->host_function == MSDC_EMMC) &&
                        (host->write_timeout_emmc < MSDC_MAX_W_TIMEOUT_TUNE_EMMC)){
                    if(host->t_counter.time_write)
                        host->t_counter.time_write--;
                    host->write_timeout_emmc++;
#ifdef CONFIG_EMMC_50_FEATURE
                    if((host->id == 3) && (host->ddr == MSDC_STATE_HS400)){
                        emmc_hs400_tune_rw(host);
                    } else {
                        msdc_tune_write(host);
                    }
#else
                    msdc_tune_write(host);
#endif
                } else if((host->hw->host_function == MSDC_SD) && ((host->sw_timeout) || (host->write_timeout_uhs104 >= MSDC_MAX_W_TIMEOUT_TUNE) || (++(host->write_time_tune) > MSDC_MAX_TIMEOUT_RETRY))){
                    MSDC_DBG_PRINT(MSDC_STACK,"msdc%d exceed max write timeout retry times(%d) or SW timeout(%d) or write timeout tuning time(%d),Power cycle\n",host->id,host->write_time_tune,host->sw_timeout,host->write_timeout_uhs104);
                    if(!(host->sd_30_busy) && msdc_power_tuning(host))
                        goto out;
                } else if((host->hw->host_function == MSDC_EMMC) && ((host->sw_timeout) || (++(host->write_time_tune) > MSDC_MAX_TIMEOUT_RETRY_EMMC))){
                    MSDC_DBG_PRINT(MSDC_STACK,"msdc%d exceed max write timeout retry times(%d) or SW timeout(%d) or write timeout tuning time(%d),Power cycle\n",host->id,host->write_time_tune,host->sw_timeout,host->write_timeout_emmc);
                    host->write_timeout_emmc = 0;
                    if(msdc_power_tuning(host))
                        goto out;
                }
            }
        }

        // clear the error condition.
        cmd->error = 0;
        if (data) data->error = 0;
        if (stop) stop->error = 0;
#ifdef MTK_MSDC_USE_CMD23
        if (sbc) sbc->error = 0;
#endif

		host->sw_timeout = 0;
        if (!is_card_present(host)) {
            goto out;
        }
    }while(msdc_tune_rw_request(mmc,mrq));

	if(   (host->rwcmd_time_tune)
		&&(   cmd->opcode == MMC_READ_SINGLE_BLOCK
		   || cmd->opcode == MMC_READ_MULTIPLE_BLOCK
		   || cmd->opcode == MMC_WRITE_BLOCK
		   || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK)) {

        host->rwcmd_time_tune = 0;
		MSDC_DBG_PRINT(MSDC_TUNING,"RW cmd recover");
        msdc_dump_trans_error(host, cmd, data, stop, sbc);

	}

	if((host->read_time_tune)
		&& (cmd->opcode == MMC_READ_SINGLE_BLOCK || cmd->opcode == MMC_READ_MULTIPLE_BLOCK) ){

		host->read_time_tune = 0;
		MSDC_DBG_PRINT(MSDC_TUNING,"Read recover");
        msdc_dump_trans_error(host, cmd, data, stop, sbc);

	}
	if((host->write_time_tune)
		&& (cmd->opcode == MMC_WRITE_BLOCK || cmd->opcode == MMC_WRITE_MULTIPLE_BLOCK)) {

		host->write_time_tune = 0;
		MSDC_DBG_PRINT(MSDC_TUNING,"Write recover");
        msdc_dump_trans_error(host, cmd, data, stop, sbc);

	}
	host->power_cycle_enable = 1;
	host->sw_timeout = 0;

out:
	if(host->sclk <= 50000000 && (!host->ddr))
		host->sd_30_busy = 0;
    msdc_reset_crc_tune_counter(host,all_counter);
    host->mrq = NULL;
    msdc_gate_clock(host, 1); // clear flag.
    host->tune = 0;
    spin_unlock(&host->lock);

    //mmc_request_done(mmc, mrq);
   	return;
}
static void msdc_ops_request(struct mmc_host *mmc, struct mmc_request *mrq)
{
	 struct mmc_data *data;
	 int host_cookie = 0;
	 MSDC_ASSERT(mmc);
     MSDC_ASSERT(mrq);
    data = mrq->data;
    if (data){
        host_cookie = data->host_cookie;
    }
    //Asyn only support  DMA and asyc CMD flow
    if (msdc_async_use_dma(host_cookie))
    {
        msdc_do_request_async(mmc,mrq);
    }
    else
    {
        msdc_ops_request_legacy(mmc,mrq);
    }
    return;
}


/* called by ops.set_ios */
static void msdc_set_buswidth(struct msdc_host *host, u32 width)
{
    u32 base = host->base;
    u32 val = sdr_read32(SDC_CFG);

    val &= ~SDC_CFG_BUSWIDTH;

    switch (width) {
    default:
    case MMC_BUS_WIDTH_1:
        width = 1;
        val |= (MSDC_BUS_1BITS << 16);
        break;
    case MMC_BUS_WIDTH_4:
        val |= (MSDC_BUS_4BITS << 16);
        break;
    case MMC_BUS_WIDTH_8:
        val |= (MSDC_BUS_8BITS << 16);
        break;
    }

    sdr_write32(SDC_CFG, val);

    MSDC_TRC_PRINT(MSDC_INFO,"Bus Width = %d-bit", \
		(width == MMC_BUS_WIDTH_8) ? 8: (width == MMC_BUS_WIDTH_4) ? 4: 1);
}

static void msdc_apply_ett_settings (struct msdc_host *host, int mode) {
    unsigned int i = 0;
    unsigned int base = host->base;
    struct msdc_ett_settings *ett = NULL;

    if(host->hw->ett_count == 0){
        return;
    }

    for(i = 0; i < host->hw->ett_count; i++) {
        ett = (struct msdc_ett_settings *)((u32)host->hw->ett_settings + sizeof(struct msdc_ett_settings) * i);
        if(mode == ett->speed_mode){
            sdr_set_field((volatile u32*)(base + ett->reg_addr), ett->reg_offset, ett->value);
            //printk(KERN_ERR "[%s]: msdc%d, reg[0x%x], offset[0x%x], value[0x%x], readback[0x%x]\n", __func__, host->id, ett->reg_addr, ett->reg_offset, ett->value, sdr_read32((volatile u32*)(base + ett->reg_addr)));
        }
    }

    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PB1_CMD_RSP_TA_CNTR,    host->saved_para.cmd_resp_ta_cntr);
    host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
    host->saved_para.ddly0 = sdr_read32(MSDC_DAT_RDDLY0);
    host->saved_para.ddly1 = sdr_read32(MSDC_DAT_RDDLY1);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PB1_WRDAT_CRCS_TA_CNTR, host->saved_para.wrdat_crc_ta_cntr);
#ifdef CONFIG_EMMC_50_FEATURE
    if((host->id == 3) && (mode == MSDC_HS400_MODE)) {
        sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, host->saved_para.ds_dly1);
        sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, host->saved_para.ds_dly3);
    }
#endif
}


/* ops.set_ios */

static void msdc_ops_set_ios(struct mmc_host *mmc, struct mmc_ios *ios)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct msdc_hw *hw=host->hw;
    u32 base = host->base;
    u32 ddr = 0;
    u32 hs400 = 0, state = 0;

    //unsigned long flags;
    u32 cur_rxdly0, cur_rxdly1;

    static char *vdd[] = {
        "1.50v", "1.55v", "1.60v", "1.65v", "1.70v", "1.80v", "1.90v",
        "2.00v", "2.10v", "2.20v", "2.30v", "2.40v", "2.50v", "2.60v",
        "2.70v", "2.80v", "2.90v", "3.00v", "3.10v", "3.20v", "3.30v",
        "3.40v", "3.50v", "3.60v"
    };
    static char *power_mode[] = {
        "OFF", "UP", "ON"
    };
    static char *bus_mode[] = {
        "UNKNOWN", "OPENDRAIN", "PUSHPULL"
    };
    static char *timing[] = {
        "LEGACY", "MMC_HS", "SD_HS","UHS_SDR12","UHS_SDR25",
		"UHS_SDR50","UHS_SDR104","UHS_DDR50","MMC_HS200","MMC_HS400","UNKNOWN"
    };

    MSDC_DBG_PRINT(MSDC_INFO,"[MSDC%u] SET_IOS: CLK(%dkHz), BUS(%s), BW(%u), PWR(%s), VDD(%s), TIMING(%s)", host->id,
        ios->clock / 1000, bus_mode[ios->bus_mode],
        (ios->bus_width == MMC_BUS_WIDTH_8) ?8 : (ios->bus_width == MMC_BUS_WIDTH_4) ? 4 : 1,
        power_mode[ios->power_mode], vdd[ios->vdd], timing[ios->timing > 9 ? 10: ios->timing]);


    spin_lock(&host->lock);
#ifdef CONFIG_EMMC_50_FEATURE
    if (ios->timing == MMC_TIMING_MMC_HS400){
        hs400 = 1;
        ddr = MSDC_STATE_HS400;
	if (host->id == 3) {
	    msdc_clock_src[host->id]= MSDC50_CLKSRC_400MHZ;
	}
	else {
	    msdc_clock_src[host->id]= MSDC_CLKSRC_400MHZ;
	}
    }
    else {
        if(ios->timing == MMC_TIMING_UHS_DDR50){
            ddr = MSDC_STATE_DDR;
        } else if (ios->timing == MMC_TIMING_MMC_HS200) {
            ddr = MSDC_STATE_HS200;
        }else {
            ddr = MSDC_STATE_DEFAULT;
        }
	if (host->id == 3) {
	    msdc_clock_src[host->id]= MSDC50_CLKSRC_200MHZ;
	}
	else {
	    msdc_clock_src[host->id]= MSDC_CLKSRC_200MHZ;
	}
    }
#else
    if(ios->timing == MMC_TIMING_UHS_DDR50){
        ddr = MSDC_STATE_DDR;
    }else {
        ddr = MSDC_STATE_DEFAULT;
    }
#endif
    msdc_ungate_clock(host);

    msdc_set_buswidth(host, ios->bus_width);

	if(host->id == 1)	{
		if (ios->timing == MMC_TIMING_UHS_SDR50)
			msdc_set_driving(host,hw,2);
		else if (ios->timing == MMC_TIMING_UHS_DDR50)
			msdc_set_driving(host,hw,3);
		else if (ios->timing == MMC_TIMING_UHS_SDR104)
			msdc_set_driving(host,hw,1);
		else
			msdc_set_driving(host,hw,0);
		}
//	else
//		msdc_set_driving(host,hw,0);



    /* Power control ??? */
    switch (ios->power_mode) {
    case MMC_POWER_OFF:
    case MMC_POWER_UP:
#ifndef FPGA_PLATFORM
	if(host->id != 1)
		msdc_set_driving(host,hw,0);
#endif
		spin_unlock(&host->lock);
        msdc_set_power_mode(host, ios->power_mode);
		spin_lock(&host->lock);
        break;
    case MMC_POWER_ON:
        host->power_mode = MMC_POWER_ON;
        break;
    default:
        break;
    }
    if(msdc_host_mode[host->id] != mmc->caps || (msdc_host_mode2[host->id] != mmc->caps2)) {
        mmc->caps = msdc_host_mode[host->id];
        mmc->caps2 = msdc_host_mode2[host->id];
#ifdef CONFIG_MTK_EMMC_SUPPORT
        if (1 == g_emmc_mode_switch){
#ifdef CONFIG_EMMC_50_FEATURE
            if(!(mmc->caps2 & MMC_CAP2_HS200_1_8V_SDR) && !(mmc->caps2 & MMC_CAP2_HS400_1_8V_DDR)){
#else
            if(!(mmc->caps2 & MMC_CAP2_HS200_1_8V_SDR)){
#endif
                host->mmc->f_max = 50000000;
#ifdef CONFIG_EMMC_50_FEATURE
                if(mmc->card && mmc->card->ext_csd.hs_max_dtr  > 52000000){
#else
                if(mmc->card && mmc->card->ext_csd.hs_max_dtr == 200000000){
#endif
#ifdef CONFIG_EMMC_50_FEATURE
                    mmc->card->state &= ~ (MMC_STATE_HIGHSPEED_200 | MMC_STATE_HIGHSPEED_400);
#else
                    mmc->card->state &= ~MMC_STATE_HIGHSPEED_200;
#endif
                    if((mmc->card->ext_csd.raw_card_type & EXT_CSD_CARD_TYPE_MASK) & EXT_CSD_CARD_TYPE_DDR_1_8V )
                        mmc->card->ext_csd.card_type |= EXT_CSD_CARD_TYPE_DDR_1_8V;
                }
            } else {
                host->mmc->f_max = HOST_MAX_MCLK;
#ifdef CONFIG_EMMC_50_FEATURE
                if(mmc->card && mmc->card->ext_csd.hs_max_dtr  > 52000000){
#else
                if(mmc->card && mmc->card->ext_csd.hs_max_dtr  == 200000000){
#endif
                    mmc->card->ext_csd.card_type &= ~EXT_CSD_CARD_TYPE_DDR_1_8V;
                }
            }
            printk(KERN_ERR "[%s]: msdc%d, ext_csd.card_type=0x%x\n", __func__, host->id, mmc->card->ext_csd.card_type);
        }
#endif

        sdr_write32(MSDC_PAD_TUNE,   0x00000000);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, host->hw->datwrddly);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRRDLY, host->hw->cmdrrddly);
        sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, host->hw->cmdrddly);
        sdr_write32(MSDC_IOCON,      0x00000000);
#if 1
        sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
        cur_rxdly0 = ((host->hw->dat0rddly & 0x1F) << 24) | ((host->hw->dat1rddly & 0x1F) << 16) |
            ((host->hw->dat2rddly & 0x1F) << 8)  | ((host->hw->dat3rddly & 0x1F) << 0);
        cur_rxdly1 = ((host->hw->dat4rddly & 0x1F) << 24) | ((host->hw->dat5rddly & 0x1F) << 16) |
            ((host->hw->dat6rddly & 0x1F) << 8)  | ((host->hw->dat7rddly & 0x1F) << 0);
        sdr_write32(MSDC_DAT_RDDLY0, cur_rxdly0);
        sdr_write32(MSDC_DAT_RDDLY1, cur_rxdly1);
#else
        sdr_write32(MSDC_DAT_RDDLY0, 0x00000000);
        sdr_write32(MSDC_DAT_RDDLY1, 0x00000000);
#endif

#if OBSOLETE_IN_MT8590
        //sdr_write32(MSDC_PATCH_BIT0, 0x403C004F); /* bit0 modified: Rx Data Clock Source: 1 -> 2.0*/
        if ((host->hw->host_function == MSDC_EMMC) || (host->hw->host_function == MSDC_SD)){
            sdr_write32(MSDC_PATCH_BIT1, 0xFFFF00C9);
        } else {
            sdr_write32(MSDC_PATCH_BIT1, 0xFFFF0009);
        }
#endif
        //sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, 1);
        //sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    1);


        if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) {  /* internal clock: latch read data, not apply to sdio */
            //sdr_set_bits(MSDC_PATCH_BIT0, MSDC_PATCH_BIT_CKGEN_CK);
            host->hw->cmd_edge  = 0; // tuning from 0
            host->hw->rdata_edge = 0;
            host->hw->wdata_edge = 0;
        }else if (hw->flags & MSDC_INTERNAL_CLK) {
            //sdr_set_bits(MSDC_PATCH_BIT0, MSDC_PATCH_BIT_CKGEN_CK);
        }
    }
    if(msdc_clock_src[host->id] != hw->clk_src){
        hw->clk_src = msdc_clock_src[host->id];
        msdc_select_clksrc(host, hw->clk_src);
    }

    if (host->mclk != ios->clock || host->ddr != ddr) { /* not change when clock Freq. not changed ddr need set clock*/
        if(ios->clock >= 25000000) {
            if(ios->clock > 100000000){
            //    hw->clk_drv_sd_18 += 1;
                msdc_set_driving(host,hw,1);
           //     hw->clk_drv_sd_18 -= 1;
            }

            if( is_card_sdio(host) && sdio_enable_tune) {
                //Only Enable when ETT is running
                u32 cur_rxdly0;//,cur_rxdly1;

                sdio_tune_flag = 0;
                sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
                //Latch edge
                host->hw->cmd_edge = sdio_iocon_rspl;
                host->hw->rdata_edge = sdio_iocon_dspl;
                host->hw->wdata_edge = sdio_iocon_w_dspl;

                //CMD and DATA delay
                sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, sdio_pad_tune_rdly);
                sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRRDLY, sdio_pad_tune_rrdly);
                sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATWRDLY, sdio_pad_tune_wrdly);
                sdr_set_field(MSDC_PAD_TUNE,MSDC_PAD_TUNE_DATRRDLY, sdio_dat_rd_dly0_0);
                cur_rxdly0 = (sdio_dat_rd_dly0_0 << 24) | (sdio_dat_rd_dly0_1 << 16) |
                    (sdio_dat_rd_dly0_2 << 8) | (sdio_dat_rd_dly0_3 << 0);

                host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
                host->saved_para.ddly0 = cur_rxdly0;
            }

            //MSDC_DBG_PRINT(MSDC_DEBUG,"SD latch rdata<%d> wdatea<%d> cmd<%d>", hw->rdata_edge,hw->wdata_edge, hw->cmd_edge);
            sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, hw->ddlsel);
            msdc_set_smpl(host, hs400, hw->cmd_edge, TYPE_CMD_RESP_EDGE, NULL);
            msdc_set_smpl(host, hs400, hw->rdata_edge, TYPE_READ_DATA_EDGE, NULL);
            msdc_set_smpl(host, hs400, hw->wdata_edge, TYPE_WRITE_CRC_EDGE, NULL);
            if ((host->hw->host_function == MSDC_EMMC) || (host->hw->host_function == MSDC_SD)){
                sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_GET_BUSY_MARGIN, host->saved_para.write_timeout_eco1);
                sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_GET_BUSY_MARGIN, host->saved_para.write_timeout_eco2);
            }
#ifndef CONFIG_EMMC_50_FEATURE
            sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_CMD_RSP_TA_CNTR,    host->saved_para.cmd_resp_ta_cntr);
            sdr_write32(MSDC_PAD_TUNE,host->saved_para.pad_tune);
            sdr_write32(MSDC_DAT_RDDLY0,host->saved_para.ddly0);
            sdr_write32(MSDC_DAT_RDDLY1,host->saved_para.ddly1);
            sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr);
#else
            if(host->id != 3) {
                sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_CMD_RSP_TA_CNTR,    host->saved_para.cmd_resp_ta_cntr);
                sdr_write32(MSDC_PAD_TUNE,host->saved_para.pad_tune);
                sdr_write32(MSDC_DAT_RDDLY0,host->saved_para.ddly0);
                sdr_write32(MSDC_DAT_RDDLY1,host->saved_para.ddly1);
                sdr_set_field(MSDC_PATCH_BIT1, MSDC_PB1_WRDAT_CRCS_TA_CNTR, host->saved_para.wrdat_crc_ta_cntr);
                if((host->id == 1) || (host->id == 2)){
                    sdr_set_field(MSDC_PATCH_BIT1, (1 << 6),1);
                    sdr_set_field(MSDC_PATCH_BIT1, (1 << 7),1);
                }
            }
#endif
#ifdef MTK_EMMC_ETT_TO_DRIVER
            if (host->hw->host_function == MSDC_EMMC) {
                //MSDC_DBG_PRINT(MSDC_DEBUG,"m_id     <0x%x>", m_id);
                //MSDC_DBG_PRINT(MSDC_DEBUG,"pro_name <%s>",  pro_name);

                msdc_ett_offline_to_driver(host);
            }
#endif
        }

        if (ios->clock == 0) {
            // [MT6290 SDIO] Temp add !is_card_sdio to avoid edge setting in struct msdc_hw is overwrited.
            if(ios->power_mode == MMC_POWER_OFF && !is_card_sdio(host)){
                msdc_set_smpl(host, hs400, hw->cmd_edge, TYPE_CMD_RESP_EDGE, NULL);
                msdc_set_smpl(host, hs400, hw->rdata_edge, TYPE_READ_DATA_EDGE, NULL);
                msdc_set_smpl(host, hs400, hw->wdata_edge, TYPE_WRITE_CRC_EDGE, NULL);
                host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
                host->saved_para.ddly0 = sdr_read32(MSDC_DAT_RDDLY0);
                host->saved_para.ddly1 = sdr_read32(MSDC_DAT_RDDLY1);
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr);
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr);
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PB1_GET_BUSY_MARGIN, host->saved_para.write_timeout_eco1);
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PB1_GET_CRC_MARGIN, host->saved_para.write_timeout_eco2);
#ifdef CONFIG_EMMC_50_FEATURE
               if(host->id == 3 ){
                   sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, host->saved_para.ds_dly1);
                   sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, host->saved_para.ds_dly3);
               }
#endif
#if OBSOLETE_IN_MT8590

                /* for write: 3T need wait before host check busy after crc status
                 * for write: host check timeout change to 16T */
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_1, host->saved_para.write_timeout_eco1);
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_2, host->saved_para.write_timeout_eco2);
#endif
                //MSDC_DBG_PRINT(MSDC_DEBUG,"save latch rdata<%d> wdata<%d> cmd<%d>", hw->rdata_edge,hw->wdata_edge,hw->cmd_edge);
            }
			/* reset to default value */
           	sdr_write32(MSDC_IOCON,      0x00000000);
           	sdr_write32(MSDC_DAT_RDDLY0, 0x00000000);
           	sdr_write32(MSDC_DAT_RDDLY1, 0x00000000);
           	sdr_write32(MSDC_PAD_TUNE,   0x00000000);
			sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,1);
			sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS,1);

#if OBSOLETE_IN_MT8590
            if ((host->hw->host_function == MSDC_EMMC) || (host->hw->host_function == MSDC_SD)){
                sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_1, 1);
                sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_2, 1);
			}
#endif
        }
#ifdef CONFIG_EMMC_50_FEATURE
        if((host->id == 3) && (host->ddr != state)) {
            if (ddr == MSDC_STATE_HS400){//switch from eMMC 4.5 backward speed mode to HS400
                emmc_hs400_backup();
                msdc_apply_ett_settings(host, MSDC_HS400_MODE);
            }
            if (host->ddr == MSDC_STATE_HS400){//switch from HS400 to eMMC 4.5 backward speed mode
                emmc_hs400_restore();
            }
            if(ddr == MSDC_STATE_HS200){
                msdc_apply_ett_settings(host, MSDC_HS200_MODE);
            }
        }
#endif
        msdc_set_mclk(host, ddr, ios->clock);
    }

#if 0  // PM Resume -> set 0 -> 260KHz
    if (ios->clock == 0) { // only gate clock when set 0Hz
        msdc_gate_clock(host, 1);
    }
#endif
    msdc_gate_clock(host, 1);
    spin_unlock(&host->lock);
}

/* ops.get_ro */
static int msdc_ops_get_ro(struct mmc_host *mmc)
{
    struct msdc_host *host = mmc_priv(mmc);
    u32 base = host->base;
    unsigned long flags;
    int ro = 0;

    spin_lock_irqsave(&host->lock, flags);
    msdc_ungate_clock(host);
    if (host->hw->flags & MSDC_WP_PIN_EN) { /* set for card */
        ro = (sdr_read32(MSDC_PS) >> 31);
    }
    msdc_gate_clock(host, 1);
    spin_unlock_irqrestore(&host->lock, flags);
    return ro;
}

/* ops.get_cd */
static int msdc_ops_get_cd(struct mmc_host *mmc)
{
    struct msdc_host *host = mmc_priv(mmc);
    u32 base;
    unsigned long flags;
    //int present = 1;

    base = host->base;
    spin_lock_irqsave(&host->lock, flags);

    /* for sdio, depends on USER_RESUME */
    if (is_card_sdio(host)) {
        if (!(host->hw->flags & MSDC_SDIO_IRQ))
        {
	        host->card_inserted = (host->pm_state.event == PM_EVENT_USER_RESUME) ? 1 : 0;
	        //MSDC_DBG_PRINT(MSDC_DEBUG,"sdio ops_get_cd<%d>", host->card_inserted);
	        goto end;
      	}
    }

    /* for emmc, MSDC_REMOVABLE not set, always return 1 */
    if (!(host->hw->flags & MSDC_REMOVABLE)) {
        host->card_inserted = 1;
        goto end;
    }

    //msdc_ungate_clock(host);
	//#if 1
    if (host->hw->flags & MSDC_CD_PIN_EN) { /* for card, MSDC_CD_PIN_EN set*/
		if(host->hw->cd_level)
			host->card_inserted = (host->sd_cd_polarity == 0) ? 1 : 0;
		else
        	host->card_inserted = (host->sd_cd_polarity == 0) ? 0 : 1;
    } else {
        host->card_inserted = 1; /* TODO? Check DAT3 pins for card detection */
    }
	//#endif
	//host->card_inserted = 1;
	#if 0
    if (host->card_inserted == 0) {
        msdc_gate_clock(host, 0);
    }else {
        msdc_gate_clock(host, 1);
    }
    #endif
    if (host->hw->host_function == MSDC_SD && host->block_bad_card){
		host->card_inserted = 0;
    }
	MSDC_DBG_PRINT(MSDC_STACK,"Card insert<%d> Block bad card<%d>", host->card_inserted, host->block_bad_card);
end:
    spin_unlock_irqrestore(&host->lock, flags);
    return host->card_inserted;
}

/* ops.enable_sdio_irq */
static void msdc_ops_enable_sdio_irq(struct mmc_host *mmc, int enable)
{
    struct msdc_host *host = mmc_priv(mmc);
    struct msdc_hw *hw = host->hw;
    u32 base = host->base;
    u32 tmp;

    unsigned long     flags_lock = 0;
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);

    if (hw->flags & MSDC_EXT_SDIO_IRQ) {
		/* yes for sdio */
        if (enable) {
			/* combo_sdio_enable_eirq */
            hw->enable_sdio_eirq();
        } else {
			/* combo_sdio_disable_eirq */
			hw->disable_sdio_eirq();
        }
    }
	else {
        MSDC_DBG_PRINT(MSDC_DEBUG,"XXX ");  /* so never enter here */
#if (MSDC_DATA1_INT == 1)
    			if (host->hw->flags & MSDC_SDIO_IRQ){
    				int_sdio_irq_enable = enable;
		    		if (!u_sdio_irq_counter){
		        	MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 u_sdio_irq_counter=1 \n");
		        }

		        if (u_sdio_irq_counter < 0xFFFF) {
		        	u_sdio_irq_counter = u_sdio_irq_counter + 1;
		        }
				else {
		        	u_sdio_irq_counter = 1;
				}

		        if (u_sdio_irq_counter < 7) {
   	    				MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 sdio_irq enable: %d \n",int_sdio_irq_enable);
		        }

				//MSDC_DBG_PRINT(MSDC_STACK,"Ahsin int_sdio_irq_enable=%d  u_sdio_irq_counter=%d",int_sdio_irq_enable,u_sdio_irq_counter);
	        }
#endif
        tmp = sdr_read32(SDC_CFG);
        /* FIXME. Need to interrupt gap detection */
        if (enable) {
            tmp |= (SDC_CFG_SDIOIDE | SDC_CFG_SDIOINTWKUP);
#if (MSDC_DATA1_INT == 1)
	    sdr_set_bits(MSDC_INTEN, MSDC_INT_SDIOIRQ);
#endif
        }
		else {
            //tmp &= ~(SDC_CFG_SDIOIDE | SDC_CFG_SDIOINTWKUP);
#if (MSDC_DATA1_INT == 1)
	    sdr_clr_bits(MSDC_INTEN, MSDC_INT_SDIOIRQ);
#endif
        }
        sdr_write32(SDC_CFG, tmp);
    }
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);
}

static int msdc_ops_switch_volt(struct mmc_host *mmc, struct mmc_ios *ios)
{
    struct msdc_host *host = mmc_priv(mmc);
    u32 base = host->base;
    int err = 0;
    u32 timeout = 100;
    u32 retry = 10;
    u32 status;
    u32 sclk = host->sclk;
	u32 u4swvolt=0;
	msdc_ungate_clock(host);
    if((host->hw->host_function != MSDC_EMMC) && (ios->signal_voltage != MMC_SIGNAL_VOLTAGE_330)){
        /* make sure SDC is not busy (TBC) */
        //WAIT_COND(!SDC_IS_BUSY(), timeout, timeout);
        err = (unsigned int)-EIO;
	    msdc_retry(sdc_is_busy(), retry, timeout,host->id);
        if (timeout == 0 && retry == 0) {
            err = (unsigned int)-ETIMEDOUT;
            goto out;
        }

        /* pull up disabled in CMD and DAT[3:0] to allow card drives them to low */
        /* check if CMD/DATA lines both 0 */
        if ((sdr_read32(MSDC_PS) & ((1 << 24) | (0xF << 16))) == 0) {

            /* pull up disabled in CMD and DAT[3:0] */
			/* 23Jan2014 chaotian.jing, in my opinion, pull down is better than pull none*/
            msdc_pin_config(host, MSDC_PIN_PULL_NONE);

            /* change signal from 3.3v to 1.8v for FPGA this can not work*/
            if(ios->signal_voltage == MMC_SIGNAL_VOLTAGE_180){

#ifdef FPGA_PLATFORM
            hwPowerSwitch_fpga(host->id, 1);
#else
			if(host->power_switch)
               err = host->power_switch(host,1);
			else
				MSDC_ERR_PRINT(MSDC_ERROR,"No power switch callback. Please check host_function<0x%lx>",host->hw->host_function);
#endif
            }
            /* wait at least 5ms for 1.8v signal switching in card */
            mdelay(10);

            /* config clock to 10~12MHz mode for volt switch detection by host. */
			if(sclk > 65000000){
				/* config clock to 260KHz~65MHz mode for volt switch detection by host. */
				msdc_set_mclk(host, 0, HOST_MIN_MCLK);
			}

			 u4swvolt = host->sclk/1000;
			 sdr_set_field(SDC_VOL_CHG,SDC_VOL_CHG_VCHGCNT, u4swvolt);
			 MSDC_TRC_PRINT(MSDC_INFO,"[msdc_ops_switch_volt] sd%d sclk %u SDC_VOL_CHG=0x%x\n", host->id, host->sclk, u4swvolt);

            /* pull up enabled in CMD and DAT[3:0] */
            msdc_pin_config(host, MSDC_PIN_PULL_UP);
            mdelay(105);

            /* start to detect volt change by providing 1.8v signal to card */
            sdr_set_bits(MSDC_CFG, MSDC_CFG_BV18SDT);

            /* wait at max. 1ms */
            mdelay(1);
            //MSDC_DBG_PRINT(MSDC_DEBUG,"before read status\n");

            while ((status = sdr_read32(MSDC_CFG)) & MSDC_CFG_BV18SDT);

            if (status & MSDC_CFG_BV18PSS){
                err = 0;
            }
            else {
				 MSDC_ERR_PRINT(MSDC_ERROR,"msdc V1800 status (0x%x),err(%d)",status,err);
            }
            /* config clock back to init clk freq. */
		    if(sclk > 65000000){
               msdc_set_mclk(host, 0, sclk);
		    }

        }
    }
out:
    msdc_gate_clock(host, 0);
    return err;
}

/*                          mmc_pre_req()                                                                                     __mmc_start_req()
 *                              | |                                                                                                  | |
 * async way: mmc_start_req() ->  __mmc_start_req() -> mmc_start_request() -> request() -> mmc_wait_for_req_done() -> msdc_ops_stop()  -> mmc_post_req()
 * legacy way: mmc_wait_for_req() -> __mmc_start_req -> mmc_start_request() -> request()
 * msdc_send_stop() just for async way. for when to trigger stop cmd(arg=0):
 * 1 aysnc way but used pio mode will call msdc_ops_request_legacy(), and pio mode will disable autocmd12, so cmd12 will send in msdc_do_request()
 * 2 aysnc way with non-cmd23 mode: if host not used autocmd12, sw need send cmd12 after mrq->completion(polling under mmc_core.c) is done
 * 3 aysnc way with cmd23 mode: no need to send cmd12 here
 * sd card will not enable cmd23 */
static void msdc_ops_stop(struct mmc_host *mmc,struct mmc_request *mrq)
{
    //struct mmc_command stop = {0};
    //struct mmc_request mrq_stop = {0};
    struct msdc_host *host = mmc_priv(mmc);
    u32 err = -1;
    //u32 bus_mode = 0;
    //u32 base = host->base;
    if (msdc_async_use_pio(mrq->data->host_cookie))
    {
        return ;
    }
    if(host->hw->host_function != MSDC_SDIO){
        if(!mrq->stop)
            return;

        //sdr_get_field(SDC_CFG ,SDC_CFG_BUSWIDTH ,bus_mode);
#ifndef MTK_MSDC_USE_CMD23
        if((host->autocmd & MSDC_AUTOCMD12))
            return;
#else
        if (host->hw->host_function == MSDC_EMMC) {
            /* if transfer error occur, cmd12 will send under msdc_abort_data() */
            if (mrq->sbc)
                return;
        } else {
            if ((host->autocmd & MSDC_AUTOCMD12))
                return;
        }
#endif /* end of MTK_MSDC_USE_CMD23 */

		//	MSDC_DBG_PRINT(MSDC_STACK, "MSDC Stop for non-autocmd12 host->error(%d)host->autocmd(%d)",
        err = msdc_do_command(host, mrq->stop, 0, CMD_TIMEOUT);
        if(err){
            if (mrq->stop->error == (unsigned int)-EIO) host->error |= REQ_STOP_EIO;
            if (mrq->stop->error == (unsigned int)-ETIMEDOUT) host->error |= REQ_STOP_TMO;
        }
    }
}

extern u32 __mmc_sd_num_wr_blocks(struct mmc_card* card);
static bool msdc_check_written_data(struct mmc_host *mmc,struct mmc_request *mrq)
{
    u32 result = 0;
    struct msdc_host *host = mmc_priv(mmc);
    struct mmc_card *card;
    if (msdc_async_use_pio(mrq->data->host_cookie))
    {
        return 0;
    }
    if (!is_card_present(host) || host->power_mode == MMC_POWER_OFF) {
        MSDC_DBG_PRINT(MSDC_STACK,"cmd<%d> arg<0x%x> card<%d> power<%d>",
			mrq->cmd->opcode,mrq->cmd->arg,is_card_present(host), host->power_mode);
        mrq->cmd->error = (unsigned int)-ENOMEDIUM;
        return 0;
    }
    if(mmc->card)
        card = mmc->card;
    else
        return 0;
    if((host->hw->host_function == MSDC_SD)
        && (host->sclk > 100000000)
        && mmc_card_sd(card)
        && (mrq->data)
        && (mrq->data->flags & MMC_DATA_WRITE)
        && (host->error == 0)){
		msdc_ungate_clock(host);
        spin_lock(&host->lock);
        if(msdc_polling_idle(host)){
            spin_unlock(&host->lock);
			msdc_gate_clock(host, 1);
            return 0;
        }
        spin_unlock(&host->lock);
        result = __mmc_sd_num_wr_blocks(card);
        if((result != mrq->data->blocks) && (is_card_present(host)) && (host->power_mode == MMC_POWER_ON)){
            mrq->data->error = (unsigned int)-EIO;
            host->error |= REQ_DAT_ERR;
			MSDC_DBG_PRINT(MSDC_STACK,"written data<%d> blocks isn't equal to request data blocks<%d>",
																				result,mrq->data->blocks);
			msdc_gate_clock(host, 1);
			return 1;
        }
		msdc_gate_clock(host, 1);
    }
    return 0;
}

extern void init_tune_sdio(struct msdc_host *host);
int msdc_execute_tuning(struct mmc_host *mmc, u32 opcode){
    struct msdc_host *host = mmc_priv(mmc);
    if(host->hw->host_function == MSDC_SDIO){
        init_tune_sdio(host);
    }
    return 0;
}

static void msdc_dma_error_reset(struct mmc_host *mmc)
{
    struct msdc_host *host = mmc_priv(mmc);
    u32 base = host->base;
    struct mmc_data *data = host->data;
    if(data && host->dma_xfer && (msdc_async_use_dma(data->host_cookie)) && (host->tune == 0))
    {
        host->sw_timeout++;
        host->error |= REQ_DAT_ERR;
        msdc_dump_info(host->id);
        msdc_reset_hw(host->id);
        msdc_dma_stop(host);
        msdc_clr_fifo(host->id);
        msdc_clr_int();
        msdc_dma_clear(host);
        msdc_gate_clock(host, 1);
    }
}

static struct mmc_host_ops mt_msdc_ops = {
    .post_req                      = msdc_post_req,
    .pre_req                       = msdc_pre_req,
    .request                       = msdc_ops_request,
    .tuning                        = msdc_tune_async_request,
    .set_ios                       = msdc_ops_set_ios,
    .get_ro                        = msdc_ops_get_ro,
    .get_cd                        = msdc_ops_get_cd,
    .enable_sdio_irq               = msdc_ops_enable_sdio_irq,
    .start_signal_voltage_switch   = msdc_ops_switch_volt,
    .send_stop                     = msdc_ops_stop,
    .dma_error_reset               = msdc_dma_error_reset,
    .check_written_data            = msdc_check_written_data,
    .execute_tuning                = msdc_execute_tuning,
};

/*--------------------------------------------------------------------------*/
/* interrupt handler                 */
/*--------------------------------------------------------------------------*/
//static __tcmfunc irqreturn_t msdc_irq(int irq, void *dev_id)
#ifndef FPGA_PLATFORM
#ifdef CUST_EINT_MSDC1_INS_NUM
static void msdc1_eint_handler(void)
{
    struct msdc_host *host = mtk_msdc_host[1];
    int got_bad_card = 0;
    unsigned long flags;

    spin_lock_irqsave(&host->remove_bad_card,flags);
    if(host->hw->cd_level ^ host->sd_cd_polarity){
        got_bad_card = host->block_bad_card;
        host->card_inserted = 0;
        if(host->mmc && host->mmc->card)
            mmc_card_set_removed(host->mmc->card);
    }
    host->sd_cd_polarity = (~(host->sd_cd_polarity))&0x1;
    spin_unlock_irqrestore(&host->remove_bad_card,flags);
    host->block_bad_card = 0;

    if (0 == host->sd_cd_polarity){
            mt_eint_set_polarity(CUST_EINT_MSDC1_INS_NUM, MT_POLARITY_LOW);
    } else {
        mt_eint_set_polarity(CUST_EINT_MSDC1_INS_NUM, MT_POLARITY_HIGH);
    }

    //mt_eint_set_polarity(EINT_MSDC1_INS_NUM, host->sd_cd_polarity);
    if(got_bad_card == 0)
        tasklet_hi_schedule(&host->card_tasklet);
	MSDC_DBG_PRINT(MSDC_DEBUG,"SD card %s(%x:%x)",(host->hw->cd_level ^ host->sd_cd_polarity) ? "insert":"remove", host->hw->cd_level, host->sd_cd_polarity);
}
#endif

#ifdef CUST_EINT_MSDC2_INS_NUM
static void msdc2_eint_handler(void)
{
    struct msdc_host *host = mtk_msdc_host[2];
    int got_bad_card = 0;
    unsigned long flags;
    spin_lock_irqsave(&host->remove_bad_card,flags);
    if(host->hw->cd_level ^ host->sd_cd_polarity){
        got_bad_card = host->block_bad_card;
        host->card_inserted = 0;
        if(host->mmc && host->mmc->card)
            mmc_card_set_removed(host->mmc->card);
    }
    host->sd_cd_polarity = (~(host->sd_cd_polarity))&0x1;
    spin_unlock_irqrestore(&host->remove_bad_card,flags);
    host->block_bad_card = 0;

    if (0 == host->sd_cd_polarity){
        mt_eint_set_polarity(CUST_EINT_MSDC2_INS_NUM, MT_POLARITY_LOW);
    } else {
        mt_eint_set_polarity(CUST_EINT_MSDC2_INS_NUM, MT_POLARITY_HIGH);
    }


    //mt_eint_set_polarity(EINT_MSDC1_INS_NUM, host->sd_cd_polarity);
    if(got_bad_card == 0)
        tasklet_hi_schedule(&host->card_tasklet);
	MSDC_DBG_PRINT(MSDC_DEBUG,"SD2 card %s(%x:%x)",(host->hw->cd_level ^ host->sd_cd_polarity) ? "insert":"remove", host->hw->cd_level, host->sd_cd_polarity);
}
#endif
#endif

#if defined(FEATURE_MET_MMC_INDEX)
extern void met_mmc_dma_stop(struct mmc_host *host, u32 lba, unsigned int len, u32 opcode, unsigned int bd_num);
#endif

static irqreturn_t msdc_irq(int irq, void *dev_id)
{
    struct msdc_host  *host = (struct msdc_host *)dev_id;
    struct mmc_data   *data = host->data;
    struct mmc_command *cmd = host->cmd;
    struct mmc_command *stop = NULL;
    struct mmc_request *mrq = NULL;
    u32 base = host->base;
    u32 opcode = 0, arg = 0;
    u32 cmdsts = MSDC_INT_RSPCRCERR  | MSDC_INT_CMDTMO  | MSDC_INT_CMDRDY  |
                 MSDC_INT_ACMDCRCERR | MSDC_INT_ACMDTMO | MSDC_INT_ACMDRDY |
                 MSDC_INT_ACMD19_DONE;
    u32 datsts = MSDC_INT_DATCRCERR  |MSDC_INT_DATTMO;
    u32 intsts, inten;

    if(data != NULL && data->mrq != NULL && data->mrq->cmd != NULL){
	opcode = data->mrq->cmd->opcode;
	arg = data->mrq->cmd->arg;
    }
    if (0 == host->core_clkon) {
#ifndef FPGA_PLATFORM
		enable_clock(MT_CG_PERI_MSDC30_0 + host->id, "SD");
#endif
        host->core_clkon = 1;
        sdr_set_field(MSDC_CFG, MSDC_CFG_MODE, MSDC_SDMMC);
		intsts = sdr_read32(MSDC_INT);
		#if 0
        if (sdr_read32(MSDC_ECO_VER) >= 4) {
            sdr_set_field(MSDC_CFG, MSDC_CFG_MODE, MSDC_SDMMC);  /* E2 */
            intsts = sdr_read32(MSDC_INT);
            sdr_set_field(MSDC_CLKSRC_REG, MSDC1_IRQ_SEL, 0);
        } else {
            intsts = sdr_read32(MSDC_INT);
        }
		#endif
    } else {
        intsts = sdr_read32(MSDC_INT);
    }
    latest_int_status[host->id] = intsts;
    inten  = sdr_read32(MSDC_INTEN);
#if (MSDC_DATA1_INT == 1)
     if (host->hw->flags & MSDC_SDIO_IRQ)
     {
     		intsts &= inten;
     }
     else
#endif
     {
     		inten &= intsts;
		 }

    sdr_write32(MSDC_INT, intsts);  /* clear interrupts */

    /* MSG will cause fatal error */
    #if 0
    /* card change interrupt */
    if (intsts & MSDC_INT_CDSC){
        MSDC_DBG_PRINT(MSDC_DEBUG,"MSDC_INT_CDSC irq<0x%.8x>", intsts);
        tasklet_hi_schedule(&host->card_tasklet);
        /* tuning when plug card ? */
    }
    #endif
    /* sdio interrupt */
    if (intsts & MSDC_INT_SDIOIRQ){
        MSDC_DBG_PRINT(MSDC_DEBUG,"XXX MSDC_INT_SDIOIRQ");  /* seems not sdio irq */
#if (MSDC_DATA1_INT == 1)
        if (host->hw->flags & MSDC_SDIO_IRQ)
		{
			if (!u_msdc_irq_counter)
			{
				MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 u_msdc_irq_counter=1 \n");
			}
			if (u_msdc_irq_counter <0xFFFF)
				u_msdc_irq_counter = u_msdc_irq_counter + 1;
			else
				u_msdc_irq_counter = 1;

//			if (u_msdc_irq_counter < 3)
//			MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 u_msdc_irq_counter=%d SDC_CFG=%x MSDC_INTEN=%x MSDC_INT=%x \n",u_msdc_irq_counter,sdr_read32(SDC_CFG),sdr_read32(MSDC_INTEN),sdr_read32(MSDC_INT));
			//MSDC_DBG_PRINT(MSDC_DEBUG,"Ahsin u_msdc_irq_counter=%d SDC_CFG=%x MSDC_INTEN=%x MSDC_INT=%x MSDC_PATCH_BIT0=%x",u_msdc_irq_counter,sdr_read32(SDC_CFG),sdr_read32(MSDC_INTEN),sdr_read32(MSDC_INT),sdr_read32(MSDC_PATCH_BIT0));

	       mmc_signal_sdio_irq(host->mmc);
	   }
#endif
    }

    /* transfer complete interrupt */
    if (data != NULL) {
		stop = data->stop;
#if (MSDC_DATA1_INT == 1)
		if (host->hw->flags & MSDC_SDIO_IRQ)
    {
    		if (intsts & MSDC_INT_XFER_COMPL) {
            data->bytes_xfered = host->dma.xfersz;
			if((data->host_cookie) && (host->tune == 0)){
					msdc_dma_stop(host);
					mrq = host->mrq;
					msdc_dma_clear(host);
					if(mrq->done)
				 		mrq->done(mrq);
					msdc_gate_clock(host, 0);
					host->error &= ~REQ_DAT_ERR;
				 }
			else
				complete(&host->xfer_done);

#if defined(FEATURE_MET_MMC_INDEX)
		met_mmc_dma_stop(host->mmc, arg, data->blocks, opcode, met_mmc_bdnum);
#endif
        }
    }
    else
#endif
    {
        if (inten & MSDC_INT_XFER_COMPL) {
            data->bytes_xfered = host->dma.xfersz;
                if ((msdc_async_use_dma(data->host_cookie)) && (host->tune == 0)){
					msdc_dma_stop(host);
					mrq = host->mrq;
					msdc_dma_clear(host);
					if(mrq->done)
				 		mrq->done(mrq);
					msdc_gate_clock(host, 0);
					host->error &= ~REQ_DAT_ERR;
				 }
				else
					complete(&host->xfer_done);

#if defined(FEATURE_MET_MMC_INDEX)
				met_mmc_dma_stop(host->mmc, arg, data->blocks, opcode, met_mmc_bdnum);
#endif
    }
    }
        /* error handle with MSDC_INT_DATCRCERR, MSDC_INT_DATTMO*/
        if (intsts & datsts) {
            /* do basic reset, or stop command will sdc_busy */
            if (host->dma_xfer) {
                msdc_reset(host->id);
            }
            else {
                msdc_reset_hw(host->id);
            }
            atomic_set(&host->abort, 1);  /* For PIO mode exit */

            if (intsts & MSDC_INT_DATTMO){
               	data->error = (unsigned int)-ETIMEDOUT;
#ifdef CONFIG_ARCH_MT8590_ICX
                printk(KERN_WARNING "XXX CMD<%d> Arg<0x%.8x> MSDC_INT_DATTMO  \n", host->mrq->cmd->opcode, host->mrq->cmd->arg);
#else  /*CONFIG_ARCH_MT8590_ICX*/
               	MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> Arg<0x%.8x> MSDC_INT_DATTMO", host->mrq->cmd->opcode, host->mrq->cmd->arg);
#endif /*CONFIG_ARCH_MT8590_ICX*/
            }
            else if (intsts & MSDC_INT_DATCRCERR){
                data->error = (unsigned int)-EIO;
#ifdef CONFIG_ARCH_MT8590_ICX
                printk(KERN_WARNING "XXX CMD<%d> Arg<0x%.8x> MSDC_INT_DATCRCERR, SDC_DCRC_STS<0x%x> \n",
                        host->mrq->cmd->opcode, host->mrq->cmd->arg, sdr_read32(SDC_DCRC_STS));
#else  /*CONFIG_ARCH_MT8590_ICX*/
                MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> Arg<0x%.8x> MSDC_INT_DATCRCERR, SDC_DCRC_STS<0x%x>",
                        host->mrq->cmd->opcode, host->mrq->cmd->arg, sdr_read32(SDC_DCRC_STS));
#endif /*CONFIG_ARCH_MT8590_ICX*/
            }

            //if(sdr_read32(MSDC_INTEN) & MSDC_INT_XFER_COMPL) {
            if (host->dma_xfer) {
                 if ((msdc_async_use_dma(data->host_cookie)) && (host->tune == 0)){
						msdc_dma_stop(host);
						msdc_clr_fifo(host->id);
						msdc_clr_int();
						mrq = host->mrq;
						msdc_dma_clear(host);
						if(mrq->done)
				 			mrq->done(mrq);
						msdc_gate_clock(host, 0);
						host->error |= REQ_DAT_ERR;
					}
				else
					complete(&host->xfer_done);

#if defined(FEATURE_MET_MMC_INDEX)
		met_mmc_dma_stop(host->mmc, arg, data->blocks, opcode, met_mmc_bdnum);
#endif
            } /* PIO mode can't do complete, because not init */
        }
        if ((stop != NULL) && (host->autocmd & MSDC_AUTOCMD12) && (intsts & cmdsts)) {
        	if (intsts & MSDC_INT_ACMDRDY) {
            	u32 *arsp = &stop->resp[0];
            	*arsp = sdr_read32(SDC_ACMD_RESP);
            }
        	else if (intsts & MSDC_INT_ACMDCRCERR) {
					stop->error =(unsigned int)-EIO;
					host->error |= REQ_STOP_EIO;
        		    msdc_reset_hw(host->id);
            }
        	 else if (intsts & MSDC_INT_ACMDTMO) {
					stop->error =(unsigned int)-ETIMEDOUT;
					host->error |= REQ_STOP_TMO;
					msdc_reset_hw(host->id);
        	}
			if((intsts & MSDC_INT_ACMDCRCERR) || (intsts & MSDC_INT_ACMDTMO)){
				if (host->dma_xfer){
                     if ((msdc_async_use_dma(data->host_cookie)) && (host->tune == 0)){
						msdc_dma_stop(host);
						msdc_clr_fifo(host->id);
						msdc_clr_int();
						mrq = host->mrq;
						msdc_dma_clear(host);
						if(mrq->done)
				 			mrq->done(mrq);
						msdc_gate_clock(host, 0);
					}
					else
						complete(&host->xfer_done); //Autocmd12 issued but error occur, the data transfer done INT will not issue,so cmplete is need here

#if defined(FEATURE_MET_MMC_INDEX)
			met_mmc_dma_stop(host->mmc, arg, data->blocks, opcode, met_mmc_bdnum);
#endif
				}/* PIO mode can't do complete, because not init */
			}
    	}
    }
    /* command interrupts */
    if ((cmd != NULL) && (intsts & cmdsts)) {
        if (intsts & MSDC_INT_CMDRDY) {
            u32 *rsp = NULL;
			rsp = &cmd->resp[0];

            switch (host->cmd_rsp) {
            case RESP_NONE:
                break;
            case RESP_R2:
                *rsp++ = sdr_read32(SDC_RESP3); *rsp++ = sdr_read32(SDC_RESP2);
                *rsp++ = sdr_read32(SDC_RESP1); *rsp++ = sdr_read32(SDC_RESP0);
                break;
            default: /* Response types 1, 3, 4, 5, 6, 7(1b) */
                *rsp = sdr_read32(SDC_RESP0);
                break;
            }
        } else if (intsts & MSDC_INT_RSPCRCERR) {
        			cmd->error = (unsigned int)-EIO;
					MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> MSDC_INT_RSPCRCERR Arg<0x%.8x>",cmd->opcode, cmd->arg);
	            	msdc_reset_hw(host->id);
        	}
         else if (intsts & MSDC_INT_CMDTMO) {
            		cmd->error = (unsigned int)-ETIMEDOUT;
					MSDC_DBG_PRINT(MSDC_DEBUG,"XXX CMD<%d> MSDC_INT_CMDTMO Arg<0x%.8x>",cmd->opcode, cmd->arg);
    		        msdc_reset_hw(host->id);
        }
		if(intsts & (MSDC_INT_CMDRDY | MSDC_INT_RSPCRCERR | MSDC_INT_CMDTMO))
		{
        	complete(&host->cmd_done);
		}
    }

    if (host->error == 0){
        switch(host->cmd_rsp) {
        case RESP_R1:
        case RESP_R1B:
			if(host && cmd)
               msdc_dump_card_status(host, cmd->resp[0]);
            break;
#if 0
        case RESP_R3:
            //msdc_dump_ocr_reg(cmd->resp[0]);
            break;
        case RESP_R5:
            //msdc_dump_io_resp(cmd->resp[0]);
            break;
        case RESP_R6:
            //msdc_dump_rca_resp(cmd->resp[0]);
            break;
#endif
        }
    }

    /* mmc irq interrupts */
    if (intsts & MSDC_INT_MMCIRQ) {
        //MSDC_DBG_PRINT(MSDC_DEBUG,"msdc[%d] MMCIRQ: SDC_CSTS=0x%.8x\r\n", host->id, sdr_read32(SDC_CSTS));
    }
    latest_int_status[host->id] = 0;
    return IRQ_HANDLED;
}

/*--------------------------------------------------------------------------*/
/* platform_driver members                                                      */
/*--------------------------------------------------------------------------*/
/* called by msdc_drv_probe/remove */
static void msdc_enable_cd_irq(struct msdc_host *host, int enable)
{
	#ifndef FPGA_PLATFORM
//#ifdef CUST_EINT_MSDC1_INS_NUM
    struct msdc_hw *hw = host->hw;  // fixed build warning
//#endif

	u32 base = host->base;
    unsigned long     flags_lock = 0;
	sdr_clr_bits(MSDC_PS, MSDC_PS_CDEN);
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    sdr_clr_bits(MSDC_INTEN, MSDC_INTEN_CDSC);
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);

    sdr_clr_bits(SDC_CFG, SDC_CFG_INSWKUP);
#ifdef CUST_EINT_MSDC1_INS_NUM
    //struct msdc_hw *hw = host->hw;  // fixed build warning
	if(enable){
		#ifdef CUST_EINT_MSDC1_INS_NUM
		if(host->id == 1 && (MSDC_SD == hw->host_function) && (hw->flags & MSDC_CD_PIN_EN)){

			if(hw->cd_level)
				host->sd_cd_polarity = (~EINT_MSDC1_INS_POLARITY)&0x1;
			else
				host->sd_cd_polarity = EINT_MSDC1_INS_POLARITY;

            //mt_eint_set_sens(CUST_EINT_MSDC1_INS_NUM, EINT_MSDC1_INS_SENSITIVE);
            mt_eint_set_hw_debounce(CUST_EINT_MSDC1_INS_NUM, CUST_EINT_MSDC1_INS_DEBOUNCE_CN);

            if (0 == host->sd_cd_polarity){

                //mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_LOW, msdc1_eint_handler, CUST_EINT_MSDC1_INS_DEBOUNCE_CN);
#if !defined(CONFIG_ENABLE_CARDDET)
                mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_LOW, msdc1_eint_handler, 1);
#else /*CONFIG_ENABLE_CARDDET*/
                mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_LOW, msdc1_carddet_ops->notifier_call, 1);
                mt_eint_unmask(CUST_EINT_MSDC1_INS_NUM);
#endif /*CONFIG_ENABLE_CARDDET*/
            } else {
                //mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_HIGH, msdc1_eint_handler, CUST_EINT_MSDC1_INS_DEBOUNCE_CN);
#if !defined(CONFIG_ENABLE_CARDDET)
                mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_HIGH, msdc1_eint_handler, 1);
#else /*CONFIG_ENABLE_CARDDET*/
                mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_HIGH, msdc1_carddet_ops->notifier_call, 1);
                mt_eint_unmask(CUST_EINT_MSDC1_INS_NUM);
#endif /*CONFIG_ENABLE_CARDDET*/
            }

            //mt_eint_set_sens(EINT_MSDC1_INS_NUM,EINT_MSDC1_INS_SENSITIVE);
			//mt_eint_set_hw_debounce(EINT_MSDC1_INS_NUM,EINT_MSDC1_INS_DEBOUNCE_CN);
			//mt_eint_registration(EINT_MSDC1_INS_NUM, host->sd_cd_polarity,msdc1_eint_handler,1);
			//mt_eint_unmask(CUST_EINT_MSDC1_INS_NUM);

			MSDC_DBG_PRINT(MSDC_DEBUG,"SD1 card detection eint resigter.");
		#endif
		}
		if(host->id == 2 && (MSDC_SD == hw->host_function) && (hw->flags & MSDC_CD_PIN_EN)){
		    // sd2 need handle eint11
		    #ifdef CUST_EINT_MSDC2_INS_NUM
			if(hw->cd_level)
				host->sd_cd_polarity = (~EINT_MSDC2_INS_POLARITY)&0x1;
			else
				host->sd_cd_polarity = EINT_MSDC2_INS_POLARITY;
			mt_eint_set_hw_debounce(CUST_EINT_MSDC2_INS_NUM, CUST_EINT_MSDC2_INS_DEBOUNCE_CN);
			if (0 == host->sd_cd_polarity){
				mt_eint_registration(CUST_EINT_MSDC2_INS_NUM, CUST_EINTF_TRIGGER_LOW, msdc2_eint_handler, 1);
			} else {
				mt_eint_registration(CUST_EINT_MSDC2_INS_NUM, CUST_EINTF_TRIGGER_HIGH, msdc2_eint_handler, 1);
			}
			mt_eint_unmask(CUST_EINT_MSDC2_INS_NUM);
			MSDC_DBG_PRINT(MSDC_DEBUG,"SD2 card detection eint resigter.");
			#endif
		}
	}
#ifdef CONFIG_ARCH_MT8590_ICX
    else{
        if(host->id == 1){
            /* disable card detection for msdc1*/
            mt_eint_mask(CUST_EINT_MSDC1_INS_NUM);
            mt_eint_registration(CUST_EINT_MSDC1_INS_NUM, CUST_EINTF_TRIGGER_LOW, NULL, 0);
        }
        if(host->id == 2){
            /* disable card detection for msdc2*/
            #ifdef CUST_EINT_MSDC2_INS_NUM
            mt_eint_mask(CUST_EINT_MSDC2_INS_NUM);
            mt_eint_registration(CUST_EINT_MSDC2_INS_NUM, CUST_EINTF_TRIGGER_LOW, NULL, 0);
            #endif
        }
    }
#else /*CONFIG_ARCH_MT8590_ICX*/
	else{
		if(host->id == 1){
				//mt_eint_mask(EINT_MSDC1_INS_NUM);
				mt_eint_mask(CUST_EINT_MSDC1_INS_NUM);
			}
		if(host->id == 2){
		        // sd2 need handle eint11
		        #ifdef CUST_EINT_MSDC2_INS_NUM
			mt_eint_mask(CUST_EINT_MSDC2_INS_NUM);
			#endif
			}
		}
#endif /*CONFIG_ARCH_MT8590_ICX*/


#endif
	#else
    struct msdc_hw *hw = host->hw;
    u32 base = host->base;

    /* for sdio, not set */
    if ((hw->flags & MSDC_CD_PIN_EN) == 0) {
        /* Pull down card detection pin since it is not avaiable */
        /*
        if (hw->config_gpio_pin)
            hw->config_gpio_pin(MSDC_CD_PIN, GPIO_PULL_DOWN);
        */
        sdr_clr_bits(MSDC_PS, MSDC_PS_CDEN);
        sdr_clr_bits(MSDC_INTEN, MSDC_INTEN_CDSC);
        sdr_clr_bits(SDC_CFG, SDC_CFG_INSWKUP);
        return;
    }

    MSDC_DBG_PRINT(MSDC_DEBUG,"CD IRQ Eanable(%d)", enable);

    if (enable) {
        if (hw->enable_cd_eirq) { /* not set, never enter */
            hw->enable_cd_eirq();
        } else {
            /* card detection circuit relies on the core power so that the core power
             * shouldn't be turned off. Here adds a reference count to keep
             * the core power alive.
             */
            if (hw->config_gpio_pin) /* NULL */
                hw->config_gpio_pin(MSDC_CD_PIN, GPIO_PULL_UP);

            sdr_set_field(MSDC_PS, MSDC_PS_CDDEBOUNCE, DEFAULT_DEBOUNCE);
            sdr_set_bits(MSDC_PS, MSDC_PS_CDEN);
            sdr_set_bits(MSDC_INTEN, MSDC_INTEN_CDSC);
            sdr_set_bits(SDC_CFG, SDC_CFG_INSWKUP);  /* not in document! Fix me */
        }
    } else {
        if (hw->disable_cd_eirq) {
            hw->disable_cd_eirq();
        } else {

            if (hw->config_gpio_pin) /* NULL */
                hw->config_gpio_pin(MSDC_CD_PIN, GPIO_PULL_DOWN);

            sdr_clr_bits(SDC_CFG, SDC_CFG_INSWKUP);
            sdr_clr_bits(MSDC_PS, MSDC_PS_CDEN);
            sdr_clr_bits(MSDC_INTEN, MSDC_INTEN_CDSC);

            /* Here decreases a reference count to core power since card
             * detection circuit is shutdown.
             */
        }
    }
	#endif
}

/* called by msdc_drv_probe */

static void msdc_init_hw(struct msdc_host *host)
{
    u32 base = host->base;
    struct msdc_hw *hw = host->hw;
    u32 cur_rxdly0, cur_rxdly1;
    unsigned long flags_lock = 0;

#ifdef MT_SD_DEBUG
    msdc_reg[host->id] = (struct msdc_regs *)host->base;
#endif

    /* Power on */
    msdc_pin_reset(host, MSDC_PIN_PULL_UP);
    msdc_ungate_clock(host);
    /* Bug Fix: If clock is disabed, Version Register Can't be read. */
    msdc_select_clksrc(host, hw->clk_src);

    /* Configure to MMC/SD mode */
    sdr_set_field(MSDC_CFG, MSDC_CFG_MODE, MSDC_SDMMC);

    /* Reset */
    msdc_reset_hw(host->id);

    /* Disable card detection */
    sdr_clr_bits(MSDC_PS, MSDC_PS_CDEN);

    /* Disable and clear all interrupts */
    if(host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    sdr_clr_bits(MSDC_INTEN, sdr_read32(MSDC_INTEN));
    if(host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);

    sdr_write32(MSDC_INT, sdr_read32(MSDC_INT));

#if 1
	/* reset tuning parameter */
    sdr_write32(MSDC_PAD_TUNE,   0x00000000);

  	sdr_write32(MSDC_IOCON, 	 0x00000000);

    sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);
    	cur_rxdly0 = ((hw->dat0rddly & 0x1F) << 24) | ((hw->dat1rddly & 0x1F) << 16) |
           	         ((hw->dat2rddly & 0x1F) << 8)  | ((hw->dat3rddly & 0x1F) << 0);
        cur_rxdly1 = ((hw->dat4rddly & 0x1F) << 24) | ((hw->dat5rddly & 0x1F) << 16) |
          	         ((hw->dat6rddly & 0x1F) << 8)  | ((hw->dat7rddly & 0x1F) << 0);

    if (MSDC_EMMC == host->hw->host_function){
        //for write tuning, only tuning DAT0
        sdr_write32(MSDC_DAT_RDDLY0, cur_rxdly0);
    } else {
        sdr_write32(MSDC_DAT_RDDLY0, 0x00000000);
    }

    sdr_write32(MSDC_DAT_RDDLY1, 0x00000000);

#if OBSOLETE_IN_MT8590
    //sdr_write32(MSDC_PATCH_BIT0, 0x003C004F);
    if ((host->hw->host_function == MSDC_EMMC) || (host->hw->host_function == MSDC_SD)){
		sdr_write32(MSDC_PATCH_BIT1, 0xFFFF00C9);
    } else {
    	sdr_write32(MSDC_PATCH_BIT1, 0xFFFF0009);
    }
#endif

    //sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, 1);
    //sdr_set_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    1);
    //data delay settings should be set after enter high speed mode(now is at ios function >25MHz), detail information, please refer to P4 description
    host->saved_para.pad_tune = (((hw->cmdrrddly & 0x1F) << 22) | ((hw->cmdrddly & 0x1F) << 16) | ((hw->datwrddly & 0x1F) << 0));//sdr_read32(MSDC_PAD_TUNE);
	host->saved_para.ddly0 = cur_rxdly0; //sdr_read32(MSDC_DAT_RDDLY0);
	host->saved_para.ddly1 = cur_rxdly1; //sdr_read32(MSDC_DAT_RDDLY1);
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr);
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PB1_GET_BUSY_MARGIN, host->saved_para.write_timeout_eco1);
    sdr_get_field(MSDC_PATCH_BIT1, MSDC_PB1_GET_CRC_MARGIN, host->saved_para.write_timeout_eco2);
    if (is_card_sdio(host)) {
        msdc_sdio_set_long_timing_delay_by_freq(host, 50*1000*1000);
    }
#if OBSOLETE_IN_MT8590
	/* for write: 3T need wait before host check busy after crc status
	 * for write: host check timeout change to 16T */
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_1, host->saved_para.write_timeout_eco1);
	sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_ECO_2, host->saved_para.write_timeout_eco2);
#endif
#ifdef CONFIG_EMMC_50_FEATURE
    if(3 == host->id) {
        sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, host->saved_para.ds_dly1);
        sdr_get_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, host->saved_para.ds_dly3);
    }
#endif

    if (!(is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))) {  /* internal clock: latch read data, not apply to sdio */
        //sdr_set_bits(MSDC_PATCH_BIT0, MSDC_PATCH_BIT_CKGEN_CK);//No feedback clock only internal clock in MT6589/MT6585
        host->hw->cmd_edge  = 0; // tuning from 0
        host->hw->rdata_edge = 0;
        host->hw->wdata_edge = 0;
    }else if (hw->flags & MSDC_INTERNAL_CLK) {
        //sdr_set_bits(MSDC_PATCH_BIT0, MSDC_PATCH_BIT_CKGEN_CK);
    }
    //sdr_set_field(MSDC_IOCON, MSDC_IOCON_DDLSEL, 1);

#endif

    /* for safety, should clear SDC_CFG.SDIO_INT_DET_EN & set SDC_CFG.SDIO in
       pre-loader,uboot,kernel drivers. and SDC_CFG.SDIO_INT_DET_EN will be only
       set when kernel driver wants to use SDIO bus interrupt */
    /* Configure to enable SDIO mode. it's must otherwise sdio cmd5 failed */
    sdr_set_bits(SDC_CFG, SDC_CFG_SDIO);

    /* disable detect SDIO device interupt function */
    sdr_clr_bits(SDC_CFG, SDC_CFG_SDIOIDE);

    /* eneable SMT for glitch filter */
	msdc_set_smt(host,1);
    /* set clk, cmd, dat pad driving */
	msdc_set_driving(host,hw,0);

    MSDC_DBG_PRINT(MSDC_DEBUG,"msdc drving<clk %d,cmd %d,dat %d>",hw->clk_drv,hw->cmd_drv,hw->dat_drv);

    /* write crc timeout detection */
    sdr_set_field(MSDC_PATCH_BIT0, 1 << 30, 1);

    /* Configure to default data timeout */
    sdr_set_field(SDC_CFG, SDC_CFG_DTOC, DEFAULT_DTOC);

    msdc_set_buswidth(host, MMC_BUS_WIDTH_1);

#ifdef MSDC_USE_PATCH_BIT2_TURNING_WITH_ASYNC
	sdr_set_field(MSDC_PATCH_BIT2, MSDC_PB2_CFGCRCSTS,1);
	sdr_set_field(MSDC_PATCH_BIT2, MSDC_PB2_CFGRESP,0);
#else
	sdr_set_field(MSDC_PATCH_BIT2, MSDC_PB2_CFGCRCSTS,0);
	sdr_set_field(MSDC_PATCH_BIT2, MSDC_PB2_CFGRESP,1);
#endif

    msdc_gate_clock(host, 0);
    MSDC_DBG_PRINT(MSDC_DEBUG,"init hardware done!");
}

/* called by msdc_drv_remove */
static void msdc_deinit_hw(struct msdc_host *host)
{
    u32 base = host->base;
    unsigned long     flags_lock = 0;

    /* Disable and clear all interrupts */
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_lock_irqsave(&SDIO_IRQ_lock, flags_lock);
    sdr_clr_bits(MSDC_INTEN, sdr_read32(MSDC_INTEN));
    if (host->hw->flags & MSDC_SDIO_IRQ)
        spin_unlock_irqrestore(&SDIO_IRQ_lock, flags_lock);
    sdr_write32(MSDC_INT, sdr_read32(MSDC_INT));

    /* Disable card detection */
#if !defined(CONFIG_ENABLE_CARDDET)
    msdc_enable_cd_irq(host, 0);
#endif /*CONFIG_ENABLE_CARDDET*/
    msdc_set_power_mode(host, MMC_POWER_OFF);   /* make sure power down */
}

/* init gpd and bd list in msdc_drv_probe */
static void msdc_init_gpd_bd(struct msdc_host *host, struct msdc_dma *dma)
{
    gpd_t *gpd = dma->gpd;
    bd_t  *bd  = dma->bd;
    bd_t  *ptr, *prev;

    /* we just support one gpd */
    int bdlen = MAX_BD_PER_GPD;

    /* init the 2 gpd */
    memset(gpd, 0, sizeof(gpd_t) * 2);
    //gpd->next = (void *)virt_to_phys(gpd + 1); /* pointer to a null gpd, bug! kmalloc <-> virt_to_phys */
    //gpd->next = (dma->gpd_addr + 1);    /* bug */
    gpd->next = (void *)((u32)dma->gpd_addr + sizeof(gpd_t));

    //gpd->intr = 0;
    gpd->bdp  = 1;   /* hwo, cs, bd pointer */
    //gpd->ptr  = (void*)virt_to_phys(bd);
    gpd->ptr = (void *)dma->bd_addr; /* physical address */

    memset(bd, 0, sizeof(bd_t) * bdlen);
    ptr = bd + bdlen - 1;
    //ptr->eol  = 1;  /* 0 or 1 [Fix me]*/
    //ptr->next = 0;

    while (ptr != bd) {
        prev = ptr - 1;
        prev->next = (void *)(dma->bd_addr + sizeof(bd_t) *(ptr - bd));
        ptr = prev;
    }
}

static void msdc_init_dma_latest_address(void)
{
    struct dma_addr *ptr, *prev;
    int bdlen = MAX_BD_PER_GPD;

    memset(msdc_latest_dma_address, 0, sizeof(struct dma_addr) * bdlen);
    ptr = msdc_latest_dma_address + bdlen - 1;
    while(ptr != msdc_latest_dma_address){
       prev = ptr - 1;
       prev->next = (void *)(msdc_latest_dma_address + sizeof(struct dma_addr) * (ptr - msdc_latest_dma_address));
       ptr = prev;
    }

}
struct msdc_host *msdc_get_host(int host_function,bool boot,bool secondary)
{
	u32 host_index = 0;
	struct msdc_host *host = NULL;
	for(;host_index < HOST_MAX_NUM;++host_index){
		if(!mtk_msdc_host[host_index])
			continue;
		if((host_function == mtk_msdc_host[host_index]->hw->host_function)
			&& (boot == mtk_msdc_host[host_index]->hw->boot)){
			host = mtk_msdc_host[host_index];
			break;
		}
	}
	if(secondary && (host_function == MSDC_SD)){
		host = mtk_msdc_host[1];
	}

    MSDC_ASSERT(host);
	return host;
}
EXPORT_SYMBOL(msdc_get_host);

struct gendisk	* mmc_get_disk(struct mmc_card *card)
{
	struct mmc_blk_data *md;
	//struct gendisk *disk;

	MSDC_ASSERT(card);
	md = mmc_get_drvdata(card);
	MSDC_ASSERT(md);
	MSDC_ASSERT(md->disk);

	return md->disk;
}

#if defined(CONFIG_MTK_EMMC_SUPPORT) && defined(CONFIG_PROC_FS)

static struct proc_dir_entry *proc_emmc;

static inline int emmc_proc_info(struct seq_file *m, struct hd_struct *this)
{
	int i = 0;
    char *no_partition_name = "n/a";

    for (i = 0; i < PART_NUM; i++) {
		if (PartInfo[i].partition_idx != 0 && PartInfo[i].partition_idx == this->partno) {
			break;
	    }
    }

	return seq_printf(m, "emmc_p%d: %8.8x %8.8x \"%s\"\n", this->partno,
		       (unsigned int)this->start_sect,
		       (unsigned int)this->nr_sects, (i >= PART_NUM ? no_partition_name : PartInfo[i].name));
}

static int proc_emmc_show(struct seq_file *m, void *v)
{
	struct disk_part_iter piter;
	struct hd_struct *part;
	struct msdc_host *host;
	struct gendisk *disk;

	/* emmc always in slot0 */
	host = msdc_get_host(MSDC_EMMC,MSDC_BOOT_EN,0);
	MSDC_ASSERT(host);
	MSDC_ASSERT(host->mmc);
	MSDC_ASSERT(host->mmc->card);
	disk = mmc_get_disk(host->mmc->card);

	seq_printf(m, "partno:    start_sect   nr_sects  partition_name\n");
	disk_part_iter_init(&piter, disk, 0);
	while ((part = disk_part_iter_next(&piter))){
		emmc_proc_info(m, part);
	}
	disk_part_iter_exit(&piter);

	return 0;
}

static int proc_emmc_open(struct inode *inode, struct file *file)
{
	return single_open(file, proc_emmc_show, NULL);
}


static const struct file_operations proc_emmc_fops = {
	.open = proc_emmc_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

#endif /* CONFIG_MTK_EMMC_SUPPORT && CONFIG_PROC_FS */

/* This is called by run_timer_softirq */
static void msdc_timer_pm(unsigned long data)
{
    struct msdc_host *host = (struct msdc_host *)data;
    unsigned long flags;

    spin_lock_irqsave(&host->clk_gate_lock, flags);
    if (host->clk_gate_count == 0) {
        msdc_clksrc_onoff(host, 0);
        MSDC_DBG_PRINT(MSDC_DEBUG,"[%s]: msdc%d, time out, dsiable clock, clk_gate_count=%d\n", __func__, host->id, host->clk_gate_count);
    }
    spin_unlock_irqrestore(&host->clk_gate_lock, flags);
}

static u32 first_probe = 0;
#ifndef FPGA_PLATFORM
#if (1 == MODIFY_FOR_MT6592)
static void msdc_set_host_power_control(struct msdc_host *host)
{

	switch(host->id){
		case 0:
            if(MSDC_EMMC == host->hw->host_function){
            #ifdef MTK_MT8193_SUPPORT
                host->power_control = msdc_emmc_power_8193;
            #else
                host->power_control = msdc_emmc_power;
            #endif
            }
            else{
                MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
            }
            break;
        case 1:
            if(MSDC_SD == host->hw->host_function){
                host->power_control = msdc_sd_power;
                host->power_switch	= msdc_sd_power_switch;
            }
            else{
                MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
            }
            break;
        case 2:
        #ifdef MTK_DUALCARD_SUPPORT
	       if(MSDC_SD == host->hw->host_function){
			host->power_control = msdc_sd_power;
			host->power_switch	= msdc_sd_power_switch;
		} else {
			MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
		}
        #else
          if(MSDC_SDIO == host->hw->host_function){
                host->power_control = msdc_sdio_power;
          }else{
                MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
            }
        #endif
            break;
		case 3:
            if(MSDC_EMMC == host->hw->host_function){
            #ifdef MTK_MT8193_SUPPORT
                host->power_control = msdc_emmc_power_8193;
            #else
                host->power_control = msdc_emmc_power;
            #endif
            }
            else{
                MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
            }
            break;
        default:
            break;
    }
}
#else
static void msdc_set_host_power_control(struct msdc_host *host)
{

	switch(host->id){
		case 0:
			if(MSDC_EMMC == host->hw->host_function){
				#ifdef MTK_MT8193_SUPPORT
				host->power_control = msdc_emmc_power_8193;
				#else
				host->power_control = msdc_emmc_power;
				#endif
				}
			else{
					MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
				}
			break;
		case 1:
			if((MSDC_VMC == host->power_domain) && (MSDC_SD == host->hw->host_function )){
					host->power_control = msdc_sd_power;
					host->power_switch	= msdc_sd_power_switch;
				}
			else{
					MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error or power domain selection error. Please check host_function<0x%lx> and Power_domain<%d>",host->hw->host_function,host->power_domain);
				}
			break;
		case 2:
			if(( MSDC_VGP6 == host->power_domain) && (MSDC_SD == host->hw->host_function)){
					host->power_control = msdc_sd_power;
					//host->power_switch	= msdc_sd_power_switch; //CHECK ME
					//If MSDC2 was defined to support SD card, its default power domian only support SD2.0. External power for SD card flash is needed for SD3.0
				}
			else if((MSDC_VIO18_MC2 == host->power_domain ) && (MSDC_SDIO == host->hw->host_function)){
					//CHECK ME
					host->power_control = msdc_sdio_power;
				}
			else if((MSDC_VIO28_MC2 == host->power_domain ) && (MSDC_SDIO == host->hw->host_function)){
					//CHECK ME
					host->power_control = msdc_sdio_power;
				}
			else{
					MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error or power domain selection error. Please check host_function<0x%lx> and Power_domain<%d>",host->hw->host_function,host->power_domain);
				}
			break;
		case 3:
			if(MSDC_EMMC == host->hw->host_function){
				#ifdef MTK_MT8193_SUPPORT
				host->power_control = msdc_emmc_power_8193;
				#else
				host->power_control = msdc_emmc_power;
				#endif
				}
			else{
					MSDC_ERR_PRINT(MSDC_ERROR,"Host function defination error. Please check host_function<0x%lx>",host->hw->host_function);
				}
			break;
		default:
			break;
	}
}
#endif /* end of MODIFY_FOR_MT6592 */
#endif /* end of FPGA_PLATFORM */

void SRC_trigger_signal(int i_on)
{
    if ((ghost!= NULL) && (ghost->hw->flags & MSDC_SDIO_IRQ))
    {
			MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 SRC_trigger_signal %d \n",i_on);
        src_clk_control = i_on;
        if (src_clk_control)
        {
            msdc_clksrc_onoff(ghost, 1);
            mb();
            if(ghost->mmc->sdio_irq_thread &&  (atomic_read(&ghost->mmc->sdio_irq_thread_abort) == 0))      //if (ghost->mmc->sdio_irq_thread)
            {
                mmc_signal_sdio_irq(ghost->mmc);
                if (u_msdc_irq_counter<3)
 							MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 SRC_trigger_signal mmc_signal_sdio_irq \n");
            }
 				//MSDC_DBG_PRINT(MSDC_DEBUG,"msdc2 SRC_trigger_signal ghost->id=%d\n",ghost->id);
        }
    }

}
EXPORT_SYMBOL(SRC_trigger_signal);

#ifdef CONFIG_SDIOAUTOK_SUPPORT
/*************************************************************************
* FUNCTION
*  sdio_stop_transfer
*
* DESCRIPTION
*  This function for DVFS, stop SDIO transfer and wait for transfer complete
*
* PARAMETERS
*
* RETURN VALUES
*    0: transfer complete
*    <0: error code
*************************************************************************/

//static DEFINE_SPINLOCK(mt_sdio_stop_lock);
static int count = 0;

int sdio_stop_transfer(void)
{
    int hostidx = 0;
    struct msdc_host *host = NULL;
//    unsigned long flags;
    //printk("[%s] Enter\n", __func__);

    for(hostidx = 0; hostidx < HOST_MAX_NUM; hostidx++)
    {
        if(mtk_msdc_host[hostidx]==NULL)
        {
            printk("[%s] mtk_msdc_host[%d] = NULL\n", __func__, hostidx);
            continue;
        }
        host = mtk_msdc_host[hostidx];
        if(host->hw && is_card_sdio(host))
        {
            printk("[%s] msdc%d host = 0x%x\n", __func__, hostidx, (unsigned int)host);
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
            while(1)
            {
                if (atomic_read(&host->ot_done)) {
                    printk("[%s] msdc%d prev. online tuning done, host->ot_work.chg_volt = %d\n", __func__, host->id, host->ot_work.chg_volt);
                    break;
                }

                msleep(1);
            }
#endif  // MTK_SDIO30_ONLINE_TUNING_SUPPORT
            if(atomic_read(&host->sdio_stopping))
            {
                printk("[%s] msdc%d sdio stopping\n", __func__, host->id);
                wait_for_completion_interruptible(&host->ot_work.ot_complete);
                //return -1;
            }
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
			else if(atomic_read(&host->ot_done) == 0)
			{
				printk("[%s] msdc%d online tuning is working\n", __func__, host->id);
				wait_for_completion_interruptible(&host->ot_work.ot_complete);
				//return -1;
			}
#endif
            //else
            {
                atomic_set(&host->sdio_stopping, 1);
                autok_claim_host(host);
                count++;
            }
        }
    }

    //printk("[%s] Exit\n", __func__);

    return 0;
}
EXPORT_SYMBOL(sdio_stop_transfer);

/*************************************************************************
* FUNCTION
*  sdio_start_ot_transfer
*
* DESCRIPTION
*  This function for DVFS, start online tuning and start SDIO transfer
*
* PARAMETERS
*    voltage: The voltage that DVFS changes to
*
* RETURN VALUES
*    0: success
*    <0: error code
*************************************************************************/
extern unsigned int mt8590_vcore_tbl[];
extern unsigned int msdc_autok_get_vcore(unsigned int vcore_uv, unsigned int *pfIdentical);
int sdio_start_ot_transfer(void)
{
    int hostidx = 0;

	count--;
	if(count != 0)
		printk("[%s] sdio stop and start are not pairwise, count = %d\n", __func__, count);

    for(hostidx = 0; hostidx < HOST_MAX_NUM; hostidx++)
    {
        if(mtk_msdc_host[hostidx]==NULL)
        {
            printk("[%s] mtk_msdc_host[%d] = NULL\n", __func__, hostidx);
            continue;
        }
        if(is_card_sdio(mtk_msdc_host[hostidx]))
        {
            struct msdc_host *host = mtk_msdc_host[hostidx];
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
            u32 vcore_uv_off, vcore_sel, vcore_uv, fIdent = 0;
            static u32 prev_vcore_sel = 0;

            printk("[%s] msdc%d Check vcore\n", __func__, host->id);

            vcore_uv_off = autok_get_current_vcore_offset();
            vcore_uv = mt8590_vcore_tbl[vcore_uv_off];
            vcore_sel = msdc_autok_get_vcore(vcore_uv, &fIdent);
            if(vcore_sel == prev_vcore_sel) {
                printk("[%s] voltage doesn't change\n", __func__);
                atomic_set(&host->sdio_stopping, 0);
                complete(&host->ot_work.ot_complete);
                autok_release_host(host);
                continue;
            } else {
                prev_vcore_sel = vcore_sel;
    			host->ot_work.chg_volt = 1;
#ifdef OT_ON
    			if (atomic_read(&host->ot_work.dev_sleep_sts) == 0) {
    			    printk("[%s] start online tuning\n", __func__);
    			    init_completion(&host->ot_work.ot_complete);
    			    start_online_tuning((unsigned long)host);
    			} else {
    			    printk("[%s][SDIO_TEST_MODE] MD is sleeping, DO NOT do online tuning\n", __func__);
    			    host->ot_work.chg_volt = 0;
    			    atomic_set(&host->ot_work.need_ot, 1);
    			    atomic_set(&host->sdio_stopping, 0);
    			    complete(&host->ot_work.ot_complete);
                    autok_release_host(host);
    			}
#else
                init_completion(&host->ot_work.ot_complete);
                start_online_tuning((unsigned long)host);
#endif
    		}
#else
            atomic_set(&host->sdio_stopping, 0);
            complete(&host->ot_work.ot_complete);
            autok_release_host(host);
#endif  // MTK_SDIO30_ONLINE_TUNING_SUPPORT
        }
    }

    return 0;
}
EXPORT_SYMBOL(sdio_start_ot_transfer);

#endif  // CONFIG_SDIOAUTOK_SUPPORT

#ifdef CONFIG_MTK_HIBERNATION
extern unsigned int mt_eint_get_polarity(unsigned int eint_num);
int msdc_drv_pm_restore_noirq(struct device *device)
{
    struct platform_device *pdev = to_platform_device(device);
	struct mmc_host *mmc = NULL;
	struct msdc_host *host = NULL;
    u32 l_polarity = 0;
    MSDC_ASSERT(pdev);
	mmc = platform_get_drvdata(pdev);
    host = mmc_priv(mmc);
	if(host->hw->host_function == MSDC_SD){
		if((host->id == 1) && (host->hw->flags & MSDC_CD_PIN_EN)){

#ifdef CUST_EINT_MSDC1_INS_NUM
            l_polarity = mt_eint_get_polarity(CUST_EINT_MSDC1_INS_NUM);
#endif
            if (l_polarity == MT_POLARITY_LOW){
                host->sd_cd_polarity = 0;
            } else {
                host->sd_cd_polarity = 1;
            }

            if(!(host->hw->cd_level ^ host->sd_cd_polarity) && host->mmc->card){
				mmc_card_set_removed(host->mmc->card);
				host->card_inserted = 0;
			}

		}
		else if((host->id == 2) && (host->hw->flags & MSDC_CD_PIN_EN)){
		    // sdio need handle here
        }
		host->block_bad_card = 0;
	}
    return 0;
}
#endif

#define EFUSE_EMMC_MSDC3_DIS            (1ul << 11)
#define EFUSE_EMMC_MSDC0_DIS            (1ul << 12)
static int msdc_drv_probe(struct platform_device *pdev)
{
    struct mmc_host *mmc;
    struct resource *mem, *memfpga, *memefuse, *memgpio, *memckgen;
    struct msdc_host *host;
    struct msdc_hw *hw;
    u32  base,fpgabase,efusebase,gpiobase,ckgenbase;
    int ret, irq;
    struct irq_data l_irq_data;
	u32 efuse;

	MSDC_ASSERT(pdev);
	MSDC_TRC_PRINT(MSDC_INIT,"+msdc_drv_probe MSDC%u driver is probed currently\n",pdev->id);

	if (pdev->id == 0 || pdev->id == 3) {	
		memefuse  = platform_get_resource(pdev, IORESOURCE_MEM, 2);
		MSDC_ASSERT(memefuse);
	    if (memefuse != NULL) {
		    efusebase = IO_PHYS_TO_VIRT(memefuse->start);
			if (pdev->id == 0) {
			    sdr_get_field(efusebase,EFUSE_EMMC_MSDC0_DIS,efuse);
			    MSDC_TRC_PRINT(MSDC_INIT, "MSDC0 efuse(0x%x) current %s \n",efusebase, efuse ? "Disable" : "Enable");
			    if (efuse != 0 ) {
					return -ENODEV;
			    }
			}
			else {
				sdr_get_field(efusebase,EFUSE_EMMC_MSDC3_DIS,efuse);
				MSDC_TRC_PRINT(MSDC_INIT, "MSDC3 efuse(0x%x) current %s \n",efusebase, efuse ? "Disable" : "Enable");
				if (efuse != 0 ) {
					return -ENODEV;
				}
			}
	   }
	}

    if (first_probe == 0) {
        first_probe ++;

#ifndef FPGA_PLATFORM
        // work aqround here.
        switch(pdev->id){
			case 0:
#ifdef CFG_DEV_MSDC0
                 enable_clock(MT_CG_PERI_MSDC30_0, "SD");
                 disable_clock(MT_CG_PERI_MSDC30_0, "SD");
#endif
                 break;
		    case 1:
#ifdef CFG_DEV_MSDC1
                 enable_clock(MT_CG_PERI_MSDC30_1, "SD");
                 disable_clock(MT_CG_PERI_MSDC30_1, "SD");
#endif
                 break;
		    case 2:
#ifdef CFG_DEV_MSDC2
                 enable_clock(MT_CG_PERI_MSDC30_2, "SD");
                 disable_clock(MT_CG_PERI_MSDC30_2, "SD");
#endif
                 break;
		    case 3:
#ifdef CFG_DEV_MSDC3
				enable_clock(MT_CG_PERI_MSDC30_4, "SD");
				enable_clock(MT_CG_PERI_MSDC30_3, "SD");
				disable_clock(MT_CG_PERI_MSDC30_3, "SD");
#endif
	        break;
        	}
#endif

    }

/*
    if (pdev->id == 0) {
#ifndef FPGA_PLATFORM
        msdc_sd0_power(1, VOL_3300);
#else
        msdc_sd0_power(1, 3300);
#endif

    } else if (pdev->id == 1) {
#ifndef FPGA_PLATFORM
        msdc_sd1_power(1, VOL_3300);
#else
        msdc_sd1_power(1, 3300);
#endif
    }*/

    /* Allocate MMC host for this device */
    mmc = mmc_alloc_host(sizeof(struct msdc_host), &pdev->dev);
    MSDC_ASSERT(mmc);
    if (!mmc) return -ENOMEM;
	#if 0
	workqueue = alloc_ordered_workqueue("kmmrmcd", 0);
		if (!workqueue){
				mmc_remove_host(mmc);
				return -ENOMEM;
		}
	#endif
    hw   = (struct msdc_hw*)pdev->dev.platform_data;
	MSDC_ASSERT(hw);

	/* adjust hw parameters */
	if (hw->adjust_hw)
		hw->adjust_hw(pdev->id, hw, 0);

    mem  = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	MSDC_ASSERT(mem);
    irq  = platform_get_irq(pdev, 0);
	MSDC_ASSERT(irq);

    base = IO_PHYS_TO_VIRT(mem->start);
	MSDC_ASSERT(base);

    l_irq_data.irq = irq;
	MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u io:0x%x, irq: %u \n",pdev->id,base, irq);
    if (mem == NULL) {
        mmc_free_host(mmc);
        return -EBUSY;
    }

	if (pdev->id == 0 || pdev->id == 3) {
	    memfpga  = platform_get_resource(pdev, IORESOURCE_MEM, 1);
		MSDC_ASSERT(memfpga);
	    if (memfpga == NULL) {
	        mmc_free_host(mmc);
	        return -EBUSY;
	    }
	    fpgabase = IO_PHYS_TO_VIRT(memfpga->start);
		MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u fpga_gpio:0x%x \n",pdev->id,fpgabase);


	    memgpio  = platform_get_resource(pdev, IORESOURCE_MEM, 3);
		MSDC_ASSERT(memgpio);
	    if (memgpio == NULL) {
	        mmc_free_host(mmc);
	        return -EBUSY;
	    }
	    gpiobase = IO_PHYS_TO_VIRT(memgpio->start);
		MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u gpio:0x%x \n",pdev->id,gpiobase);

	    memckgen  = platform_get_resource(pdev, IORESOURCE_MEM, 4);
		MSDC_ASSERT(memckgen);
	    if (memckgen == NULL) {
	        mmc_free_host(mmc);
	        return -EBUSY;
	    }
	    ckgenbase = IO_PHYS_TO_VIRT(memckgen->start);
		MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u ckgenio:0x%x \n",pdev->id,ckgenbase);
	}
	else {
	    memfpga  = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	    if (memfpga == NULL) {
	        mmc_free_host(mmc);
	        return -EBUSY;
	    }
	    fpgabase = IO_PHYS_TO_VIRT(memfpga->start);
		MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u fpga_gpio:0x%x \n",pdev->id,fpgabase);

	    memgpio  = platform_get_resource(pdev, IORESOURCE_MEM, 2);
		MSDC_ASSERT(memgpio);
	    if (memgpio == NULL) {
	        mmc_free_host(mmc);
	        return -EBUSY;
	    }
	    gpiobase = IO_PHYS_TO_VIRT(memgpio->start);
		MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u gpio:0x%x \n",pdev->id,gpiobase);

	    memckgen  = platform_get_resource(pdev, IORESOURCE_MEM, 3);
		MSDC_ASSERT(memckgen);
	    if (memckgen == NULL) {
	        mmc_free_host(mmc);
	        return -EBUSY;
	    }
	    ckgenbase = IO_PHYS_TO_VIRT(memckgen->start);
		MSDC_TRC_PRINT(MSDC_INIT, "MSDC%u ckgenio:0x%x \n",pdev->id,ckgenbase);
	}

    /* Set host parameters to mmc */
#if defined(CONFIG_ENABLE_CARDDET)
    mmc->dev_id     = pdev->id;
#endif /*CONFIG_ENABLE_CARDDET*/
    mmc->ops        = &mt_msdc_ops;
    mmc->f_min      = HOST_MIN_MCLK;
    mmc->f_max      = HOST_MAX_MCLK;
    mmc->ocr_avail  = MSDC_OCR_AVAIL;
    
	//mmc->ocr_avail_sdio = mmc->ocr_avail_sdio | MMC_VDD_165_195;
    //mmc->ocr_avail_sdio = MMC_VDD_17_18 | MMC_VDD_18_19; // clayton: add for test
    /* For sd card: MSDC_SYS_SUSPEND | MSDC_WP_PIN_EN | MSDC_CD_PIN_EN | MSDC_REMOVABLE | MSDC_HIGHSPEED,
       For sdio   : MSDC_EXT_SDIO_IRQ | MSDC_HIGHSPEED */
    if (hw->flags & MSDC_HIGHSPEED) {
        mmc->caps   = MMC_CAP_MMC_HIGHSPEED | MMC_CAP_SD_HIGHSPEED;
    }
    if (hw->data_pins == 4) {
        mmc->caps  |= MMC_CAP_4_BIT_DATA;
    }
	else if (hw->data_pins == 8) {
        mmc->caps  |= MMC_CAP_8_BIT_DATA | MMC_CAP_4_BIT_DATA;
    }

    if ((hw->flags & MSDC_SDIO_IRQ) || (hw->flags & MSDC_EXT_SDIO_IRQ))
        mmc->caps |= MMC_CAP_SDIO_IRQ;  /* yes for sdio */

	if(hw->flags & MSDC_SDR50){
		mmc->caps |= MMC_CAP_UHS_SDR12 | MMC_CAP_UHS_SDR25 |
			MMC_CAP_UHS_SDR50;    // | MMC_CAP_SET_XPC_180;
			mmc->caps2 |= MMC_CAP2_HS200_1_8V_SDR;
			MSDC_TRC_PRINT(MSDC_INFO,"[MSDC%u] %s %d: Support SDR50",pdev->id, __func__, __LINE__);
	}

	if(hw->flags & MSDC_UHS1){
		mmc->caps |= MMC_CAP_UHS_SDR12 | MMC_CAP_UHS_SDR25 |
				MMC_CAP_UHS_SDR50 | MMC_CAP_UHS_SDR104;    // | MMC_CAP_SET_XPC_180;
		mmc->caps2 |= MMC_CAP2_HS200_1_8V_SDR;
		MSDC_TRC_PRINT(MSDC_INFO,"[MSDC%u] %s: Support UHS1",pdev->id, __func__);
	}
#ifdef CONFIG_EMMC_50_FEATURE
    if(hw->flags & MSDC_HS400){
        mmc->caps2 |= MMC_CAP2_HS400_1_8V_DDR;
    }
#endif

	if(hw->flags & MSDC_DDR)
				mmc->caps |= MMC_CAP_UHS_DDR50|MMC_CAP_1_8V_DDR;

	if(!(hw->flags & MSDC_REMOVABLE))
		mmc->caps |= MMC_CAP_NONREMOVABLE;

#ifdef MTK_MSDC_USE_CMD23
    if (hw->host_function == MSDC_EMMC){
        mmc->caps |= MMC_CAP_ERASE | MMC_CAP_WAIT_WHILE_BUSY | MMC_CAP_CMD23;
    } else {
        mmc->caps |= MMC_CAP_ERASE | MMC_CAP_WAIT_WHILE_BUSY;
    }
#else
    mmc->caps |= MMC_CAP_ERASE | MMC_CAP_WAIT_WHILE_BUSY;
#endif

    /* MMC core transfer sizes tunable parameters */
    //mmc->max_hw_segs   = MAX_HW_SGMTS;
    mmc->max_segs   = MAX_HW_SGMTS;
    //mmc->max_phys_segs = MAX_PHY_SGMTS;
    if(hw->host_function == MSDC_SDIO)
        mmc->max_seg_size  = MAX_SGMT_SZ_SDIO;
    else
    mmc->max_seg_size  = MAX_SGMT_SZ;
    mmc->max_blk_size  = HOST_MAX_BLKSZ;
#ifdef CONFIG_ICX_MMC_TEST
    mmc->max_req_size  = (4*1024*1024); 
#else
    mmc->max_req_size  = MAX_REQ_SZ; 
#endif
    mmc->max_blk_count = mmc->max_req_size;

    host = mmc_priv(mmc);
    host->hw        = hw;
    host->mmc       = mmc;
    host->id        = pdev->id;
    host->error     = 0;
    host->irq       = irq;
    host->base      = base;
    host->fpgagpiobase = fpgabase;
    host->gpiobase  = gpiobase;
    host->ckgenbase = ckgenbase;
	host->mclk      = 0;                   /* mclk: the request clock of mmc sub-system */
	if(host->id == 3)
		host->hclk  = hclks_msdc50[hw->clk_src];  /* emmc 5.0 hclk: clock of clock source to msdc controller */
	else
		host->hclk  = hclks[hw->clk_src];  /* emmc 4.5 hclk: clock of clock source to msdc controller */
    host->sclk      = 0;                   /* sclk: the really clock after divition */
    host->pm_state  = PMSG_RESUME;
    host->suspend   = 0;
    host->sdio_suspend   = 0;
    host->core_clkon = 0;
    host->card_clkon = 0;
    host->clk_gate_count = 0;
    host->core_power = 0;
    host->power_mode = MMC_POWER_OFF;
	host->power_control = NULL;
	host->power_switch	= NULL;
#ifdef BENTEN_M1_SD_POWER_SWITCH_GPIO
    if(pdev->id == 1){
#ifdef CFG_DEV_MSDC1
		/*msdc1 card power enable*/
		mt_set_gpio_mode(hw->pow_en, GPIO_MODE_GPIO);
		mt_set_gpio_dir(hw->pow_en, GPIO_DIR_OUT);
		mt_set_gpio_out(hw->pow_en, GPIO_OUT_ZERO);
		mmc->caps2 |= MMC_CAP2_NO_PRESCAN_POWERUP;
		
		/*msdc1 Volt Select*/
		mt_set_gpio_mode(hw->pow_pin, GPIO_MODE_GPIO);
		mt_set_gpio_dir(hw->pow_pin, GPIO_DIR_OUT);
		mt_set_gpio_out(hw->pow_pin, GPIO_OUT_ZERO);

		msdc_ldo_power(1, MT6323_POWER_LDO_VMC, VOL_3300, &g_msdc1_io);
#endif
	}
#endif
#ifndef FPGA_PLATFORM
    msdc_set_host_power_control(host);
	if((host->hw->host_function == MSDC_SD) && (host->hw->flags & MSDC_CD_PIN_EN)){
		msdc_sd_power(host,1); //work around : hot-plug project SD card LDO alway on if no SD card insert
		msdc_sd_power(host,0);
	}
#endif
	if(host->hw->host_function == MSDC_EMMC && !(host->hw->flags & MSDC_UHS1))
		host->mmc->f_max = 50000000;
    //host->card_inserted = hw->flags & MSDC_REMOVABLE ? 0 : 1;
    host->timeout_ns = 0;
    host->timeout_clks = DEFAULT_DTOC * 1048576;

#ifndef MTK_MSDC_USE_CMD23
    if(host->hw->host_function != MSDC_SDIO)
        host->autocmd |= MSDC_AUTOCMD12;
    else
        host->autocmd &= ~MSDC_AUTOCMD12;
#else
    if (host->hw->host_function == MSDC_EMMC){
        host->autocmd &= ~MSDC_AUTOCMD12;

#if (1 == MSDC_USE_AUTO_CMD23)
        host->autocmd |= MSDC_AUTOCMD23;
#endif

    } else if (host->hw->host_function == MSDC_SD){
        host->autocmd |= MSDC_AUTOCMD12;
    } else {
        host->autocmd &= ~MSDC_AUTOCMD12;
    }
#endif /* end of MTK_MSDC_USE_CMD23 */
    host->mrq = NULL;
    //init_MUTEX(&host->sem); /* we don't need to support multiple threads access */

    host->dma.used_gpd = 0;
    host->dma.used_bd = 0;

    /* using dma_alloc_coherent*/  /* todo: using 1, for all 4 slots */
    host->dma.gpd = dma_alloc_coherent(NULL, MAX_GPD_NUM * sizeof(gpd_t), &host->dma.gpd_addr, GFP_KERNEL);
	DMAGPDPTR_DBGCHK(host->dma.gpd,16);

    host->dma.bd =  dma_alloc_coherent(NULL, MAX_BD_NUM  * sizeof(bd_t),  &host->dma.bd_addr,  GFP_KERNEL);
	DMABDPTR_DBGCHK(host->dma.bd,16);
	MSDC_BUGON((!host->dma.gpd) || (!host->dma.bd));

    msdc_init_gpd_bd(host, &host->dma);
    msdc_clock_src[host->id] = hw->clk_src;
    msdc_host_mode[host->id] = mmc->caps;
	msdc_host_mode2[host->id] = mmc->caps2;
    /*for emmc*/
    mtk_msdc_host[pdev->id] = host;
	host->read_time_tune = 0;
    host->write_time_tune = 0;
	host->rwcmd_time_tune = 0;
	host->write_timeout_uhs104 = 0;
	host->write_timeout_emmc = 0;
	host->read_timeout_uhs104 = 0;
	host->read_timeout_emmc = 0;
	host->power_cycle = 0;
	host->power_cycle_enable = 1;
	host->sw_timeout = 0;
	host->tune = 0;
	host->ddr = 0;
	host->sd_cd_insert_work = 0;
	host->block_bad_card = 0;
	host->sd_30_busy = 0;
    msdc_reset_tmo_tune_counter(host, all_counter);
    msdc_reset_pwr_cycle_counter(host);
	if (is_card_sdio(host)|| (host->hw->flags & MSDC_SDIO_IRQ))
	{
			host->saved_para.suspend_flag = 0;
			host->saved_para.msdc_cfg = 0;
			host->saved_para.mode = 0;
			host->saved_para.div = 0;
			host->saved_para.sdc_cfg = 0;
			host->saved_para.iocon = 0;
			host->saved_para.ddr = 0;
			host->saved_para.hz = 0;
			host->saved_para.cmd_resp_ta_cntr = 0; //for SDIO 3.0
			host->saved_para.wrdat_crc_ta_cntr = 0; //for SDIO 3.0
			host->saved_para.int_dat_latch_ck_sel = 0; //for SDIO 3.0
			host->saved_para.ckgen_msdc_dly_sel = 0; //for SDIO 3.0
			host->saved_para.inten_sdio_irq = 0; //default disable
	}
    tasklet_init(&host->card_tasklet, msdc_tasklet_card, (ulong)host);
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
    atomic_set(&host->ot_done, 1);
	atomic_set(&host->sdio_stopping, 0);
    host->ot_work.host = host;
    host->ot_work.chg_volt = 0;
    atomic_set(&host->ot_work.ot_disable, 0);
	atomic_set(&host->ot_work.autok_done, 0);
	atomic_set(&host->ot_work.need_ot, 0);
	atomic_set(&host->ot_work.dev_sleep_sts, 1);
	init_completion(&host->ot_work.ot_complete);
  #ifdef MTK_SDIO30_DETECT_THERMAL
    host->pre_temper = -127000;
    host->ot_period_check_start = 0;
    init_timer(&host->ot_timer);
    host->ot_timer.function	= start_online_tuning;
    host->ot_timer.data		= (unsigned long)host;
  #endif // MTK_SDIO30_DETECT_THERMAL
#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT
	//INIT_DELAYED_WORK(&host->remove_card, msdc_remove_card);
    spin_lock_init(&host->lock);
    spin_lock_init(&host->clk_gate_lock);
    spin_lock_init(&host->remove_bad_card);
    /* init dynamtic timer */
    init_timer(&host->timer);
    //host->timer.expires = jiffies + HZ;
    host->timer.function = msdc_timer_pm;
    host->timer.data = (unsigned long)host;

    msdc_init_hw(host);

    //mt65xx_irq_set_sens(irq, MT65xx_EDGE_SENSITIVE);
    //mt65xx_irq_set_polarity(irq, MT65xx_POLARITY_LOW);
    ret = request_irq((unsigned int)irq, msdc_irq, IRQF_TRIGGER_LOW, DRV_NAME, host);
	MSDC_ASSERT(!ret);
    if (ret) goto release;
    //mt65xx_irq_unmask(&l_irq_data);
    //enable_irq(irq);

    if (hw->flags & MSDC_CD_PIN_EN) { /* not set for sdio */
        if (hw->request_cd_eirq) { /* not set for MT6589 */
            hw->request_cd_eirq(msdc_eirq_cd, (void*)host); /* msdc_eirq_cd will not be used! */
        }
    }

    if (hw->request_sdio_eirq) /* set to combo_sdio_request_eirq() for WIFI */
        hw->request_sdio_eirq(msdc_eirq_sdio, (void*)host); /* msdc_eirq_sdio() will be called when EIRQ */

    if (hw->register_pm) {/* yes for sdio */
        hw->register_pm(msdc_pm, (void*)host);  /* combo_sdio_register_pm() */
        if(hw->flags & MSDC_SYS_SUSPEND) { /* will not set for WIFI */
            MSDC_TRC_PRINT(MSDC_INFO,"MSDC_SYS_SUSPEND and register_pm both set");
        }
        mmc->pm_flags |= MMC_PM_IGNORE_PM_NOTIFY; /* pm not controlled by system but by client. */
    }

    platform_set_drvdata(pdev, mmc);

#ifdef CONFIG_MTK_HIBERNATION
	if(pdev->id == 1)
		register_swsusp_restore_noirq_func(ID_M_MSDC, msdc_drv_pm_restore_noirq, &(pdev->dev));
#endif

#if !defined(CONFIG_ENABLE_CARDDET)
    /* Config card detection pin and enable interrupts */
    if (hw->flags & MSDC_CD_PIN_EN) {  /* set for card */
        msdc_enable_cd_irq(host, 1);
    } else {
        msdc_enable_cd_irq(host, 0);
    }  
#endif /*CONFIG_ENABLE_CARDDET*/

#if defined(MTK_DUALCARD_SUPPORT) && defined(CONFIG_ENABLE_CARDDET)
    if(host->id == 2){
        /* Config card detection pin and enable interrupts */
        if (hw->flags & MSDC_CD_PIN_EN) {  /* set for card */
            msdc_enable_cd_irq(host, 1);
        } else {
            msdc_enable_cd_irq(host, 0);
        }  
    }
#endif /*MTK_DUALCARD_SUPPORT && CONFIG_ENABLE_CARDDET*/

    ret = mmc_add_host(mmc);
	MSDC_ASSERT(!ret);
    if (ret) goto free_irq;
		if(host->hw->flags & MSDC_SDIO_IRQ)
		{
			ghost = host;
			sdr_set_bits(SDC_CFG, SDC_CFG_SDIOIDE); //enable sdio detection
		}
 	//if (hw->flags & MSDC_CD_PIN_EN)
		host->sd_cd_insert_work = 1;

#ifdef DEBUG_TEST_FOR_SIGNAL
    /* use EINT1 for trigger signal */
    /* need to remove gpio warning log at
     * mediatek/kernel/include/mach/mt_gpio_core.h
     * mediatek/platform/{project}/kernel/drivers/gpio/mt_gpio_affix.c */
    mt_set_gpio_mode(1, GPIO_MODE_00);
    mt_set_gpio_dir(1, GPIO_DIR_OUT);
    mt_set_gpio_pull_enable(1, 1);

    mt_set_gpio_out(1, 0); //1-high, 0-low
#endif

	MSDC_TRC_PRINT(MSDC_INIT, "-msdc_drv_probe MSDC%u driver is probed currently\n",pdev->id);
    return 0;

free_irq:
    free_irq(irq, host);
release:
    platform_set_drvdata(pdev, NULL);
    msdc_deinit_hw(host);

#ifdef BENTEN_M1_SD_POWER_SWITCH_GPIO
    if(pdev->id == 1){
#ifdef CFG_DEV_MSDC1
    	msdc_ldo_power(0, MT6323_POWER_LDO_VMC, VOL_3300, &g_msdc1_io);
#endif
	}
#endif

    tasklet_kill(&host->card_tasklet);
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
  #ifdef MTK_SDIO30_DETECT_THERMAL
    del_timer(&host->ot_timer);
  #endif // MTK_SDIO30_DETECT_THERMAL
#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT
    if (mem)
        release_mem_region(mem->start, mem->end - mem->start + 1);

    mmc_free_host(mmc);
    mtk_msdc_host[pdev->id] = NULL;

    return ret;
}

/* 4 device share one driver, using "drvdata" to show difference */
static int msdc_drv_remove(struct platform_device *pdev)
{
    struct mmc_host *mmc;
    struct msdc_host *host;
    struct resource *mem;

    mmc  = platform_get_drvdata(pdev);
    MSDC_ASSERT(mmc);

    host = mmc_priv(mmc);
    MSDC_ASSERT(host);

    MSDC_TRC_PRINT(MSDC_INFO,"removed !!!");

    platform_set_drvdata(pdev, NULL);
    mmc_remove_host(host->mmc);
    msdc_deinit_hw(host);

    tasklet_kill(&host->card_tasklet);
#ifdef MTK_SDIO30_ONLINE_TUNING_SUPPORT
  #ifdef MTK_SDIO30_DETECT_THERMAL
    del_timer(&host->ot_timer);
  #endif // MTK_SDIO30_DETECT_THERMAL
#endif // MTK_SDIO30_ONLINE_TUNING_SUPPORT
    free_irq(host->irq, host);

    dma_free_coherent(NULL, MAX_GPD_NUM * sizeof(gpd_t), host->dma.gpd, host->dma.gpd_addr);
    dma_free_coherent(NULL, MAX_BD_NUM  * sizeof(bd_t),  host->dma.bd,  host->dma.bd_addr);

#ifndef CONFIG_ARCH_MT8590_ICX
    mmc_free_host(host->mmc);
    mtk_msdc_host[pdev->id] = NULL;
#endif /*CONFIG_ARCH_MT8590_ICX*/

    return 0;
}

static void msdc_drv_shutdown(struct platform_device *pdev)
{
#ifdef BENTEN_M1_SD_POWER_SWITCH_GPIO
    if(pdev->id == 1){
#ifdef CFG_DEV_MSDC1
    	msdc_ldo_power(0, MT6323_POWER_LDO_VMC, VOL_3300, &g_msdc1_io);
#endif
	}
    MSDC_TRC_PRINT(MSDC_INFO,"shutdown !!!");

    if (pdev->id != 3){
        msdc_drv_remove(pdev);
    }
#endif
}

static void msdc_save_reg(struct msdc_host *host)
{
	u32 base = host->base;
	msdc_ungate_clock(host);
	host->saved_para.msdc_cfg = sdr_read32(MSDC_CFG);
	host->saved_para.iocon = sdr_read32(MSDC_IOCON);
	host->saved_para.sdc_cfg = sdr_read32(SDC_CFG);
	host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE0);
	host->saved_para.patch_bit0 = sdr_read32(MSDC_PATCH_BIT0);
	host->saved_para.patch_bit1 = sdr_read32(MSDC_PATCH_BIT1);
	host->saved_para.patch_bit2 = sdr_read32(MSDC_PATCH_BIT2);
	host->saved_para.pad_ds_tune = sdr_read32(EMMC50_PAD_DS_TUNE);
	host->saved_para.emmc50_cfg0 = sdr_read32(EMMC50_CFG0);
	host->saved_para.dat_rddly0 = sdr_read32(MSDC_DAT_RDDLY0);
	host->saved_para.dat_rddly1 = sdr_read32(MSDC_DAT_RDDLY1);
	msdc_gate_clock(host, 0);
}

static void msdc_restore_reg(struct msdc_host *host)
{
	u32 base = host->base;
	msdc_ungate_clock(host);
	sdr_write32(MSDC_CFG,host->saved_para.msdc_cfg);
	sdr_write32(MSDC_IOCON,host->saved_para.iocon);
	sdr_write32(SDC_CFG,host->saved_para.sdc_cfg);
	sdr_write32(MSDC_PAD_TUNE0,host->saved_para.pad_tune);
	sdr_write32(MSDC_PATCH_BIT0,host->saved_para.patch_bit0);
	sdr_write32(MSDC_PATCH_BIT1,host->saved_para.patch_bit1);
	sdr_write32(MSDC_PATCH_BIT2,host->saved_para.patch_bit2);
	sdr_write32(EMMC50_PAD_DS_TUNE,host->saved_para.pad_ds_tune);
	sdr_write32(EMMC50_CFG0,host->saved_para.emmc50_cfg0);
	sdr_write32(MSDC_DAT_RDDLY0, host->saved_para.dat_rddly0);
	sdr_write32(MSDC_DAT_RDDLY1, host->saved_para.dat_rddly1);
	msdc_gate_clock(host, 0);
}

/* Fix me: Power Flow */
#ifdef CONFIG_PM
static int msdc_drv_suspend(struct platform_device *pdev, pm_message_t state)
{
    int ret = 0;
    struct mmc_host *mmc = platform_get_drvdata(pdev);
    struct msdc_host *host = mmc_priv(mmc);
    u32 base = host->base;
	if (host->id == 3)
		msdc_save_reg(host);

#ifdef CONFIG_KEEP_EXT_PMIC_EN_ON_AT_WARM_SLEEP
    upmu_set_strup_ext_pmic_en(1);
    pmic_hwrs_claim(CTRL_EXT_PMIC_EN);
#endif

    if (mmc && state.event == PM_EVENT_SUSPEND && (host->hw->flags & MSDC_SYS_SUSPEND)) { /* will set for card */
        msdc_pm(state, (void*)host);
    }

    // WIFI slot should be off when enter suspend
    if (mmc && state.event == PM_EVENT_SUSPEND && (!(host->hw->flags & MSDC_SYS_SUSPEND))) {
        msdc_suspend_clock(host);
        if(host->error == -EBUSY){
            ret = host->error;
            host->error = 0;
        }
    }

    if (is_card_sdio(host) || (host->hw->flags & MSDC_SDIO_IRQ))
    {
        if(host->clk_gate_count > 0){
            host->error = 0;
            return -EBUSY;
        }

        if (host->saved_para.suspend_flag==0)
        {
            host->saved_para.hz = host->mclk;
            if (host->saved_para.hz)
            {
                host->saved_para.suspend_flag = 1;
                mb();
                msdc_ungate_clock(host);
                sdr_get_field(MSDC_CFG, MSDC_CFG_CKMOD, host->saved_para.mode);
                sdr_get_field(MSDC_CFG, MSDC_CFG_CKDIV, host->saved_para.div);
                sdr_get_field(MSDC_PATCH_BIT0, MSDC_INT_DAT_LATCH_CK_SEL,  host->saved_para.int_dat_latch_ck_sel);  //for SDIO 3.0
                sdr_get_field(MSDC_PATCH_BIT0, MSDC_CKGEN_MSDC_DLY_SEL,    host->saved_para.ckgen_msdc_dly_sel); //for SDIO 3.0
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_CMD_RSP,    host->saved_para.cmd_resp_ta_cntr); //for SDIO 3.0
                sdr_get_field(MSDC_PATCH_BIT1, MSDC_PATCH_BIT1_WRDAT_CRCS, host->saved_para.wrdat_crc_ta_cntr); //for SDIO 3.0
                sdr_get_field(MSDC_INTEN, MSDC_INT_SDIOIRQ, host->saved_para.inten_sdio_irq); //get INTEN status for SDIO
                host->saved_para.msdc_cfg = sdr_read32(MSDC_CFG);
                host->saved_para.ddly0 = sdr_read32(MSDC_DAT_RDDLY0);
                host->saved_para.pad_tune = sdr_read32(MSDC_PAD_TUNE);
                host->saved_para.sdc_cfg = sdr_read32(SDC_CFG);
                host->saved_para.iocon = sdr_read32(MSDC_IOCON);
                host->saved_para.ddr = host->ddr;
                msdc_gate_clock(host, 0);
			  	}
            MSDC_DBG_PRINT(MSDC_DEBUG,"msdc suspend cur_cfg=%x, save_cfg=%x, cur_hz=%d, save_hz=%d", sdr_read32(MSDC_CFG), host->saved_para.msdc_cfg, host->mclk, host->saved_para.hz);
        }
    }
    return ret;
}

static int msdc_drv_resume(struct platform_device *pdev)
{
    int ret = 0;
    struct mmc_host *mmc = platform_get_drvdata(pdev);
    struct msdc_host *host = mmc_priv(mmc);
    struct pm_message state;

	if ( host->hw->flags & MSDC_SDIO_IRQ) {
		MSDC_DBG_PRINT(MSDC_DEBUG,"msdc msdc_drv_resume \n");
	}
    state.event = PM_EVENT_RESUME;
    if (mmc && (host->hw->flags & MSDC_SYS_SUSPEND)) {
		/* will set for card */
        msdc_pm(state, (void*)host);
    }
	if (host->id == 3)
		msdc_restore_reg(host);

    /* This mean WIFI not controller by PM */
    
#ifdef CONFIG_KEEP_EXT_PMIC_EN_ON_AT_WARM_SLEEP
    pmic_hwrs_release(CTRL_EXT_PMIC_EN);
    upmu_set_strup_ext_pmic_en(0);
#endif

    return ret;
}
#endif

static struct platform_driver mt_msdc_driver = {
    .probe   = msdc_drv_probe,
    .remove  = msdc_drv_remove,
    .shutdown= msdc_drv_shutdown,
#ifdef CONFIG_PM
    .suspend = msdc_drv_suspend,
    .resume  = msdc_drv_resume,
#endif
    .driver  = {
        .name  = DRV_NAME,
        .owner = THIS_MODULE,
    },
};

/*--------------------------------------------------------------------------*/
/* module init/exit                                                      */
/*--------------------------------------------------------------------------*/
static int __init mt_msdc_init(void)
{
    int ret;

    ret = platform_driver_register(&mt_msdc_driver);
    if (ret) {
        MSDC_ERR_PRINT(MSDC_ERROR,DRV_NAME ": Can't register driver");
        return ret;
    }

	#if defined(CONFIG_MTK_EMMC_SUPPORT) && defined(CONFIG_PROC_FS)
	if ((proc_emmc = proc_create( "emmc", 0, NULL, &proc_emmc_fops)))
		;
	#endif /* CONFIG_MTK_EMMC_SUPPORT && CONFIG_PROC_FS */

    MSDC_TRC_PRINT(MSDC_INIT,DRV_NAME ": MediaTek MSDC Driver\n");

    msdc_debug_proc_init();
    msdc_init_dma_latest_address();

/*set gpio for msdc2*/
#if defined(MTK_DUALCARD_SUPPORT) && defined(CONFIG_ARCH_MT8590_ICX)

    mt_set_gpio_mode(GPIO85, GPIO_MODE_01);
    mt_set_gpio_mode(GPIO86, GPIO_MODE_01);
    mt_set_gpio_mode(GPIO87, GPIO_MODE_01);
    mt_set_gpio_mode(GPIO88, GPIO_MODE_01);
    mt_set_gpio_mode(GPIO89, GPIO_MODE_01);
    mt_set_gpio_mode(GPIO90, GPIO_MODE_01);

    mt_set_gpio_dir(GPIO85, GPIO_DIR_IN);
    mt_set_gpio_dir(GPIO86, GPIO_DIR_IN);
    mt_set_gpio_dir(GPIO87, GPIO_DIR_IN);
    mt_set_gpio_dir(GPIO88, GPIO_DIR_IN);
    mt_set_gpio_dir(GPIO89, GPIO_DIR_IN);
    mt_set_gpio_dir(GPIO90, GPIO_DIR_IN);

    mt_set_gpio_pull_enable(GPIO85, GPIO_PULL_ENABLE);
    mt_set_gpio_pull_enable(GPIO86, GPIO_PULL_DISABLE);
    mt_set_gpio_pull_enable(GPIO87, GPIO_PULL_ENABLE);
    mt_set_gpio_pull_enable(GPIO88, GPIO_PULL_ENABLE);
    mt_set_gpio_pull_enable(GPIO89, GPIO_PULL_ENABLE);
    mt_set_gpio_pull_enable(GPIO90, GPIO_PULL_ENABLE);
    

#endif /*MTK_DUALCARD_SUPPORT && CONFIG_ENABLE_CARDDET*/
    return 0;
}

static void __exit mt_msdc_exit(void)
{
    platform_driver_unregister(&mt_msdc_driver);

#ifdef CONFIG_MTK_HIBERNATION
    unregister_swsusp_restore_noirq_func(ID_M_MSDC);
#endif
}

module_init(mt_msdc_init);
module_exit(mt_msdc_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MediaTek SD/MMC Card Driver");
#ifdef CONFIG_MTK_EMMC_SUPPORT
EXPORT_SYMBOL(ext_csd);
EXPORT_SYMBOL(g_emmc_mode_switch);
#endif
EXPORT_SYMBOL(mtk_msdc_host);

	
#if defined(CONFIG_ENABLE_CARDDET)
int msdc_eint_register(void *ops, bool enable)
{
#ifdef CFG_DEV_MSDC1
    struct msdc_host *host = mtk_msdc_host[1];

    if (ops == NULL){
        return -EINVAL;
    }

    msdc1_carddet_ops = (struct carddet_eint_ops *)ops;

    if (enable) {
        /*enable card detection*/
        if (host->hw->flags & MSDC_CD_PIN_EN) {  /* set for card */
            msdc_enable_cd_irq(host, 1);
        } else {
            msdc_enable_cd_irq(host, 0);
        }
    } else {
        /*disable card detection*/
        msdc_enable_cd_irq(host, 0);
    }

#endif/*CFG_DEV_MSDC1*/
    return 0;
}
EXPORT_SYMBOL(msdc_eint_register);

void msdc_set_carddet_func(void *func)
{

  MSDC_ASSERT(func);

  msdc_carddet_func = (struct carddet_func_tbl *)func;

}
EXPORT_SYMBOL(msdc_set_carddet_func);
#endif /*CONFIG_ENABLE_CARDDET*/

