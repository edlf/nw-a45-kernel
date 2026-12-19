// SPDX-License-Identifier: GPL-2.0-only
/*
 * Suspend to RAM on the MediaTek MT8590 (as in the Sony NW-A45).
 *
 * The SPM (system power manager) runs a small firmware (PCM code) that
 * gates the 26 MHz clock and puts DRAM into self-refresh while the CPU
 * waits in WFI, and brings them back on a wakeup event. The sequence and
 * the firmware are those of the vendor kernel (mt_spm_sleep.c,
 * spm_go_to_sleep() with the CPU kept powered); only CPU0 may be online.
 */
#include <linux/context_tracking.h>
#include <linux/cpu_pm.h>
#include <linux/cpuidle.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/moduleparam.h>
#include <linux/nmi.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/sched_clock.h>
#include <linux/soc/mediatek/mt8590-pm.h>
#include <linux/suspend.h>
#include <clocksource/arm_arch_timer.h>
#include <asm/arch_timer.h>
#include <asm/barrier.h>
#include <asm/cacheflush.h>
#include <asm/cpuidle.h>
#include <asm/cp15.h>
#include <asm/suspend.h>

#include "mediatek.h"

#define SPM_POWERON_CONFIG_SET		0x000
#define SPM_POWER_ON_VAL0		0x010
#define SPM_POWER_ON_VAL1		0x014
#define  R7_UART_CLK_OFF_REQ		BIT(0)
#define SPM_CLK_SETTLE			0x100
#define SPM_PCM_CON0			0x310
#define  CON0_PCM_KICK			BIT(0)
#define  CON0_IM_KICK			BIT(1)
#define  CON0_IM_SLEEP_DVS		BIT(3)
#define  CON0_PCM_SW_RESET		BIT(15)
#define SPM_PCM_CON1			0x314
#define  CON1_IM_SLAVE			BIT(0)
#define  CON1_MIF_APBEN			BIT(3)
#define  CON1_PCM_TIMER_EN		BIT(5)
#define  CON1_IM_NONRP_EN		BIT(6)
#define  CON1_PCM_WDT_EN		BIT(8)
#define  CON1_PCM_WDT_WAKE_MODE		BIT(9)
#define  CON1_SPM_SRAM_SLP_B		BIT(10)
#define  CON1_SPM_SRAM_ISO_B		BIT(11)
#define  SPM_KEY			(0xb16 << 16)
#define SPM_PCM_IM_PTR			0x318
#define SPM_PCM_IM_LEN			0x31c
#define SPM_PCM_REG_DATA_INI		0x320
#define SPM_PCM_EVENT_VECTOR(n)		((n) < 4 ? 0x340 + 4 * (n) : 0x3c0 + 4 * (n))
#define SPM_PCM_MAS_PAUSE_MASK		0x354
#define SPM_PCM_PWR_IO_EN		0x358
#define  PCM_PWRIO_EN_R0		BIT(0)
#define  PCM_PWRIO_EN_R7		BIT(7)
#define  PCM_RF_SYNC_R0			BIT(16)
#define  PCM_RF_SYNC_R7			BIT(23)
#define SPM_PCM_TIMER_VAL		0x35c
#define SPM_PCM_REG9_DATA		0x3a4
#define SPM_PCM_REG13_DATA		0x3b4
#define  R13_UART_CLK_OFF_ACK		BIT(20)
#define SPM_PCM_EVENT_REG_STA		0x3c0
#define SPM_PCM_SW_INT_CLEAR		0x3e4
#define  PCM_SW_INT_ALL			GENMASK(3, 0)
#define SPM_CLK_CON			0x400
#define  CC_LOCK_INFRA_DCM		BIT(5)
#define  CC_SRCLKENA_MASK		BIT(6)
#define  CC_CXO32K_RM_EN_MD		BIT(9)
#define  CC_DISABLE_DORM_PWR		BIT(14)
#define  CC_DISABLE_INFRA_PWR		BIT(15)
#define SPM_APMCU_PWRCTL		0x600
#define SPM_AP_STANBY_CON		0x608
#define SPM_PWR_STATUS			0x60c
#define SPM_PWR_STATUS_S		0x610
#define  PWR_STA_CPU123			GENMASK(11, 9)
#define SPM_SLEEP_WAKEUP_EVENT_MASK	0x810
#define SPM_SLEEP_CPU_WAKEUP_EVENT	0x814
#define SPM_SLEEP_ISR_MASK		0x900
#define SPM_SLEEP_ISR_STATUS		0x904
#define  ISR_TWAM			BIT(2)
#define  ISR_PCM_RETURN			BIT(3)
#define  ISR_PCM_IRQ0			BIT(8)
#define  ISRM_PCM_IRQ_AUX		GENMASK(11, 9)
#define  ISRM_ALL_EXC_TWAM		(GENMASK(11, 8) | ISR_PCM_RETURN)
#define SPM_SLEEP_ISR_RAW_STA		0x910
#define SPM_PCM_SRC_REQ			0xb04
#define SPM_CORE_WFI_SEL(n)		(0xf00 + 4 * (n))

#define WAKE_SRC_KP			BIT(2)
#define WAKE_SRC_EINT			BIT(5)
#define WAKE_SRC_CONN_WDT		BIT(6)
#define WAKE_SRC_IRRX			BIT(8)
#define WAKE_SRC_CONN			BIT(10)
#define WAKE_SRC_USB_CD			BIT(14)
#define WAKE_SRC_USB_PDN		BIT(16)
#define WAKE_SRC_THERM			BIT(21)
#define WAKE_SRC_CM4SYS			BIT(23)
#define WAKE_SRC_SYSPWREQ		BIT(24)
/*
 * Ultra deep idle: the CM4 plays and wakes the A7s when its ring runs low.
 * No timer and no audio interrupt: kernel timers wait for that wake.
 */
#define WAKE_SRC_ULTRA_DP		(WAKE_SRC_CM4SYS | WAKE_SRC_KP |	\
					 WAKE_SRC_EINT | WAKE_SRC_CONN_WDT |	\
					 WAKE_SRC_IRRX | WAKE_SRC_CONN |	\
					 WAKE_SRC_USB_CD | WAKE_SRC_USB_PDN |	\
					 WAKE_SRC_THERM | WAKE_SRC_SYSPWREQ)
#define WAKE_SRC_SUSPEND		(WAKE_SRC_KP | WAKE_SRC_EINT |		\
					 WAKE_SRC_CONN_WDT | WAKE_SRC_CONN |	\
					 WAKE_SRC_USB_CD | WAKE_SRC_THERM |	\
					 WAKE_SRC_SYSPWREQ)

#define SPM_SYSCLK_SETTLE		128	/* 32 kHz cycles: 3.9 ms */
#define PCM_TIMER_MAX			(0xffffffff - 30 * 32768)

#define EVENT_VEC(event, resume, imme, pc) \
	((event) | (resume) << 5 | (imme) << 6 | (pc) << 16)

/* the vendor's pcm_suspend (v34rc10), which the SPM fetches from DRAM */
static const u32 pcm_suspend[] __aligned(4) = {
	0x19c0001f, 0x001c4bd7, 0x1800001f, 0x17cf0f3f, 0x1b80001f, 0x20000000,
	0x1800001f, 0x17cf0f16, 0x19c0001f, 0x001c4be7, 0xd8000306, 0x17c07c1f,
	0x18c0001f, 0x10006234, 0xc0c01360, 0x1200041f, 0x18c0001f, 0x10006240,
	0xe0e00f16, 0xe0e00f1e, 0xe0e00f0e, 0xe0e00f0f, 0xd0000320, 0x17c07c1f,
	0xe0e0000d, 0x1b00001f, 0x7fffd7ff, 0xf0000000, 0x17c07c1f, 0x1b00001f,
	0x3fffc7ff, 0x1b80001f, 0x20000004, 0xd80007ac, 0x17c07c1f, 0xd8000606,
	0x17c07c1f, 0x18c0001f, 0x10006240, 0xe0e00f0f, 0xe0e00f1e, 0xe0e00f12,
	0x18c0001f, 0x10006234, 0xc0c01540, 0x17c07c1f, 0xd0000660, 0x17c07c1f,
	0x18c0001f, 0x10006240, 0xe0e0000f, 0x1b00001f, 0x3fffcfff, 0x19c0001f,
	0x001c6bd7, 0x1800001f, 0x17cf0f3f, 0x1800001f, 0x17ff0f3f, 0x19c0001f,
	0x001823d7, 0xf0000000, 0x17c07c1f, 0x18c0001f, 0x10006294, 0xc0c01600,
	0x17c07c1f, 0x1800001f, 0x07cf0f1e, 0x1b80001f, 0x20000a50, 0x1800001f,
	0x07ce0f1e, 0x1b80001f, 0x20000300, 0x1800001f, 0x078e0f1e, 0x1b80001f,
	0x20000300, 0x1800001f, 0x038e0f1e, 0x1b80001f, 0x20000300, 0x1800001f,
	0x038e0e1e, 0x1800001f, 0x038e0e12, 0x1b80001f, 0x200000ed, 0x18c0001f,
	0x10006240, 0xe0e00f0d, 0x1b80001f, 0x2000000e, 0x19c0001f, 0x000c4ba7,
	0x19c0001f, 0x000c4ba5, 0xe8208000, 0x10006354, 0xfffffa43, 0x19c0001f,
	0x000d4ba5, 0x1b00001f, 0xbfffc7ff, 0xf0000000, 0x17c07c1f, 0x1b80001f,
	0x20000fdf, 0x8880000d, 0x00000024, 0x1b00001f, 0xbfffc7ff, 0xd8001322,
	0x17c07c1f, 0x1b00001f, 0x3fffc7ff, 0x1b80001f, 0x20000004, 0xd800132c,
	0x17c07c1f, 0xe8208000, 0x10006354, 0xffffffff, 0x19c0001f, 0x001c4be5,
	0x1880001f, 0x10006320, 0xc0c018c0, 0xe080000f, 0xd8001323, 0x17c07c1f,
	0xe080001f, 0xc0c019e0, 0x17c07c1f, 0x18c0001f, 0x10006294, 0xe0f07ff0,
	0xe0e00ff0, 0xe0e000f0, 0xe8208000, 0x10006294, 0x000f00f0, 0x1800001f,
	0x038e0e16, 0x1800001f, 0x038e0f16, 0x1800001f, 0x07ce0f16, 0x1800001f,
	0x17cf0f16, 0x1b00001f, 0x7fffd7ff, 0xf0000000, 0x17c07c1f, 0xe0e00f16,
	0x1380201f, 0xe0e00f1e, 0x1380201f, 0xe0e00f0e, 0x1b80001f, 0x20000100,
	0xe0e00f0f, 0xe0e00f0d, 0xe0e00e0d, 0xe0e00c0d, 0xe0e0080d, 0xe0e0000d,
	0xf0000000, 0x17c07c1f, 0xe0e00f0d, 0xe0e00f0f, 0xe0e00f1e, 0xe0e00f12,
	0xf0000000, 0x17c07c1f, 0xe8208000, 0x10006294, 0x000e00f0, 0xe8208000,
	0x10006294, 0x000c00f0, 0xe8208000, 0x10006294, 0x000800f0, 0xe8208000,
	0x10006294, 0x000000f0, 0xe0e008f0, 0xe0e00cf0, 0xe0e00ef0, 0xe0e00ff0,
	0x1b80001f, 0x20000100, 0xe0f07ff0, 0xe0f07f00, 0xf0000000, 0x17c07c1f,
	0xa1d08407, 0x1b80001f, 0x200000ed, 0x80eab401, 0x1a00001f, 0x10006814,
	0xe2000003, 0xf0000000, 0x17c07c1f, 0x18c0001f, 0x80000000, 0x1a10001f,
	0x10002058, 0x1a80001f, 0x10002058, 0xa2000c08, 0xe2800008, 0x1a10001f,
	0x1000206c, 0x1a80001f, 0x1000206c, 0xa2000c08, 0xe2800008, 0x1a10001f,
	0x10002080, 0x1a80001f, 0x10002080, 0xa2000c08, 0xe2800008, 0xf0000000,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x1840001f, 0x00000001,
	0xa1d48407, 0x1990001f, 0x10006400, 0x1a40001f, 0x11008000, 0x1b00001f,
	0x3fffc7ff, 0x1b80001f, 0xd00f0000, 0x8880000c, 0x3fffc7ff, 0xd8003fc2,
	0x1140041f, 0xe8208000, 0x10006354, 0xfffffa43, 0xc0c03b80, 0x81471801,
	0xd80025c5, 0x17c07c1f, 0x89c00007, 0xffffefff, 0x18c0001f, 0x10006200,
	0xc0c03cc0, 0x12807c1f, 0xe8208000, 0x1000625c, 0x00000001, 0x1b80001f,
	0x20000080, 0xc0c03cc0, 0x1280041f, 0x18c0001f, 0x10006208, 0xc0c03cc0,
	0x12807c1f, 0xe8208000, 0x10006244, 0x00000001, 0x1b80001f, 0x20000080,
	0xc0c03cc0, 0x1280041f, 0xc0c03c20, 0x81879801, 0x1b00001f, 0xffffdfff,
	0x1b80001f, 0x90010000, 0x8880000c, 0x3fffc7ff, 0xd8003a62, 0x17c07c1f,
	0x8880000c, 0x40000800, 0xd8002602, 0x17c07c1f, 0x19c0001f, 0x00044b25,
	0x1880001f, 0x10006320, 0xe8208000, 0x10006354, 0xffffffff, 0xc0c018c0,
	0xe080000f, 0xd8002603, 0x17c07c1f, 0xe8208000, 0x10006310, 0x0b1600f8,
	0xe080001f, 0x19c0001f, 0x001c4be7, 0x1b80001f, 0x20000030, 0xc0c019e0,
	0x17c07c1f, 0xd8002b26, 0x17c07c1f, 0x18c0001f, 0x10006240, 0xc0c01540,
	0x17c07c1f, 0xd0002b80, 0x17c07c1f, 0x18c0001f, 0x10006240, 0xe0e0000f,
	0x18c0001f, 0x10006294, 0xe0f07ff0, 0xe0e00ff0, 0xe0e000f0, 0xe8208000,
	0x10006294, 0x000f00f0, 0x1800001f, 0x00000036, 0x1800001f, 0x00000f36,
	0x1800001f, 0x07c00f36, 0x1800001f, 0x17cf0f36, 0xd8002e46, 0x17c07c1f,
	0x18c0001f, 0x10006234, 0xc0c01540, 0x17c07c1f, 0x19c0001f, 0x001c6bd7,
	0x1800001f, 0x17cf0f3f, 0x1800001f, 0x17ff0f3f, 0x19c0001f, 0x001823d7,
	0x1b00001f, 0x3fffcfff, 0x1b80001f, 0x90100000, 0x80c00400, 0xd80030a3,
	0x80980400, 0xd8003402, 0x17c07c1f, 0xd8203882, 0x17c07c1f, 0x19c0001f,
	0x001c4bd7, 0x1800001f, 0x17cf0f3f, 0x1b80001f, 0x20000000, 0x1800001f,
	0x17cf0f16, 0x19c0001f, 0x001c4be7, 0xd80032a6, 0x17c07c1f, 0x18c0001f,
	0x10006234, 0xc0c01360, 0x1200041f, 0xd80033e6, 0x17c07c1f, 0x18c0001f,
	0x10006240, 0xe0e00f16, 0xe0e00f1e, 0xe0e00f0e, 0xe0e00f0f, 0xd0003400,
	0x17c07c1f, 0xe0e0000d, 0x18c0001f, 0x10006294, 0xc0c01600, 0x17c07c1f,
	0x19c0001f, 0x001c4ba7, 0x1800001f, 0x07cf0f16, 0x1b80001f, 0x20000a50,
	0x1800001f, 0x07c00f16, 0x1b80001f, 0x20000300, 0x1800001f, 0x04000f16,
	0x1b80001f, 0x20000300, 0x1800001f, 0x00000f16, 0x1b80001f, 0x20000300,
	0x1800001f, 0x00000016, 0x10007c1f, 0x1b80001f, 0x2000049c, 0x1b80001f,
	0x200000ed, 0x18c0001f, 0x10006240, 0xe0e00f0d, 0x1b80001f, 0x2000000e,
	0xd0003a20, 0x17c07c1f, 0x1800001f, 0x03800e12, 0x1b80001f, 0x20000300,
	0x1800001f, 0x00000e12, 0x1b80001f, 0x20000300, 0x1800001f, 0x00000012,
	0x10007c1f, 0x1b80001f, 0x2000079e, 0x19c0001f, 0x00054b25, 0xe8208000,
	0x10006354, 0xfffffa43, 0x19c0001f, 0x00014b25, 0x19c0001f, 0x00014a25,
	0xd0003fc0, 0x17c07c1f, 0xa1d10407, 0x1b80001f, 0x20000020, 0xf0000000,
	0x17c07c1f, 0xa1d40407, 0x1391841f, 0xa1d90407, 0xf0000000, 0x17c07c1f,
	0xd8003d4a, 0x17c07c1f, 0xe2e0006d, 0xe2e0002d, 0xd8203dea, 0x17c07c1f,
	0xe2e0002f, 0xe2e0003e, 0xe2e00032, 0xf0000000, 0x17c07c1f, 0xd0003fc0,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0xd8004345, 0x17c07c1f, 0x18c0001f, 0x10006208,
	0x1212841f, 0xc0c04860, 0x12807c1f, 0xe8208000, 0x10006244, 0x00000000,
	0x1b80001f, 0x20000080, 0xc0c04860, 0x1280041f, 0x18c0001f, 0x10006200,
	0x1212841f, 0xc0c04860, 0x12807c1f, 0xe8208000, 0x1000625c, 0x00000000,
	0x1b80001f, 0x20000080, 0xc0c04860, 0x1280041f, 0x19c0001f, 0x00415820,
	0x1ac0001f, 0x55aa55aa, 0x10007c1f, 0x80cab001, 0x808cb401, 0x80800c02,
	0xd82044a2, 0x17c07c1f, 0xa1d78407, 0x1240301f, 0xe8208000, 0x100063e0,
	0x00000001, 0x1b00001f, 0x00202000, 0x1b80001f, 0x80001000, 0x8880000c,
	0x00200000, 0xd80046c2, 0x17c07c1f, 0xe8208000, 0x100063e0, 0x00000002,
	0x1b80001f, 0x00001000, 0x809c840d, 0xd8204522, 0x17c07c1f, 0xa1d78407,
	0x1890001f, 0x10006014, 0x18c0001f, 0x10006014, 0xa0978402, 0xe0c00002,
	0x1b80001f, 0x00001000, 0xf0000000, 0xd800496a, 0x17c07c1f, 0xe2e00036,
	0x1380201f, 0xe2e0003e, 0x1380201f, 0xe2e0002e, 0x1380201f, 0xd8204a6a,
	0x17c07c1f, 0xe2e0006e, 0xe2e0004e, 0xe2e0004c, 0x1b80001f, 0x20000020,
	0xe2e0004d, 0xf0000000, 0x17c07c1f,
};

static const u32 pcm_suspend_vec[] = {
	EVENT_VEC(11, 1, 0, 0),		/* 26M wake */
	EVENT_VEC(12, 1, 0, 29),	/* 26M sleep */
	EVENT_VEC(30, 1, 0, 63),	/* APSRC wake */
	EVENT_VEC(31, 1, 0, 107),	/* APSRC sleep */
};

/*
 * The vendor's pcm_ultra_dpidle (pcm_deepidle_MT8590_2016_07_04_v6, the
 * same in the NW-A40 and NW-A50 kernels): deep idle with the A7 cluster
 * off, Vproc at 1.05 V and the CM4 told (its IRQ 12) on entry.
 */
static const u32 pcm_ultra_dpidle[] __aligned(4) = {
	0x1b00001f, 0x7fffe7ff, 0xf0000000, 0x17c07c1f, 0x1b00001f, 0x7fffe7ff,
	0xf0000000, 0x17c07c1f, 0xc0c01a80, 0x17c07c1f, 0xc0c01760, 0x10c0041f,
	0x1800001f, 0x17cf0f16, 0x18d0001f, 0x1000660c, 0x80c10c01, 0xd8000323,
	0x17c07c1f, 0x1940001f, 0x10006240, 0xe1600f16, 0xe1600f1e, 0xe1600f0e,
	0xe1600f0f, 0x19c0001f, 0x001c4ba6, 0x1b80001f, 0x20000030, 0x1800001f,
	0x07cf0f16, 0x1b80001f, 0x20000a50, 0x1800001f, 0x07ce0f16, 0x1b80001f,
	0x20000300, 0x1800001f, 0x078e0f16, 0x1b80001f, 0x20000300, 0x1800001f,
	0x038e0f16, 0x1b80001f, 0x20000300, 0x1800001f, 0x038e0e16, 0x1800001f,
	0x038e0e12, 0x1b80001f, 0x200000ed, 0x18c0001f, 0x100040e4, 0x1910001f,
	0x100040e4, 0xa1158404, 0xe0c00004, 0x1b80001f, 0x2000000a, 0x81358404,
	0xe0c00004, 0x1940001f, 0x10006240, 0xe1600f0d, 0x1b80001f, 0x2000000e,
	0x19c0001f, 0x000c4ba6, 0x19c0001f, 0x000c4ba4, 0xa1110404, 0xe0c00004,
	0x1b80001f, 0x20000020, 0x81310404, 0xe0c00004, 0xe8208000, 0x10006354,
	0xfffffa43, 0x19c0001f, 0x000d4ba4, 0xc0c019e0, 0x17c07c1f, 0x1b00001f,
	0xbfffe7ff, 0xf0000000, 0x17c07c1f, 0x1b80001f, 0x20000fdf, 0x1890001f,
	0x10006b04, 0x80800402, 0xd8001262, 0x17c07c1f, 0x8880000d, 0x00000024,
	0x1b00001f, 0xbfffe7ff, 0xd8001262, 0x17c07c1f, 0x1b00001f, 0x3fffe7ff,
	0x1b80001f, 0x20000004, 0xd800126c, 0x17c07c1f, 0xc0c01a80, 0x17c07c1f,
	0xe8208000, 0x10006354, 0xfffffbff, 0x19c0001f, 0x001c4be4, 0x1880001f,
	0x10006320, 0xc0c01640, 0xe080000f, 0xd8001263, 0x17c07c1f, 0xe080001f,
	0x1a10001f, 0x10002080, 0x1a80001f, 0x10002080, 0xa2000c08, 0xe2800008,
	0x1800001f, 0x038e0e16, 0x1800001f, 0x038e0f16, 0x1800001f, 0x07ce0f16,
	0x1800001f, 0x17cf0f16, 0x18c0001f, 0x10006240, 0xe0e00f0f, 0xe0e00f1e,
	0xe0e00f12, 0xc0c01760, 0x10c07c1f, 0x1800001f, 0x17cf0f36, 0xc0c019e0,
	0x17c07c1f, 0x1b00001f, 0x7fffe7ff, 0xf0000000, 0x17c07c1f, 0xd80013aa,
	0x17c07c1f, 0xe2e00036, 0x1380201f, 0xe2e0003e, 0x1380201f, 0xe2e0002e,
	0x1380201f, 0xd82014aa, 0x17c07c1f, 0xe2e0006e, 0xe2e0004e, 0xe2e0004c,
	0x1b80001f, 0x20000020, 0xe2e0004d, 0xf0000000, 0x17c07c1f, 0xd800156a,
	0x17c07c1f, 0xe2e0006d, 0xe2e0002d, 0xd820160a, 0x17c07c1f, 0xe2e0002f,
	0xe2e0003e, 0xe2e00032, 0xf0000000, 0x17c07c1f, 0xa1d08407, 0x1b80001f,
	0x200000ed, 0x80eab401, 0x1a00001f, 0x10006814, 0xe2000003, 0xf0000000,
	0x17c07c1f, 0x1a00001f, 0x10006604, 0xd80018e3, 0x17c07c1f, 0xe2200004,
	0x1b80001f, 0x2000009e, 0xe2200006, 0x1b80001f, 0x2000009e, 0xd82019a3,
	0x17c07c1f, 0xe2200005, 0x1b80001f, 0x2000009e, 0xe2200007, 0x1b80001f,
	0x2000009e, 0xf0000000, 0x17c07c1f, 0xe8208000, 0x11018030, 0x00000000,
	0xf0000000, 0x17c07c1f, 0xe8208000, 0x11018030, 0x00000001, 0xf0000000,
	0x17c07c1f, 0x18c0001f, 0x80000000, 0x1a10001f, 0x10002058, 0x1a80001f,
	0x10002058, 0xa2000c08, 0xe2800008, 0x1a10001f, 0x1000206c, 0x1a80001f,
	0x1000206c, 0xa2000c08, 0xe2800008, 0xf0000000, 0x17c07c1f, 0xa1d40407,
	0x1391841f, 0xa1d90407, 0xf0000000, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f,
	0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x17c07c1f, 0x1840001f, 0x00000001,
	0xa1d48407, 0xc0c019e0, 0x17c07c1f, 0x1b00001f, 0x3fffe7ff, 0x1b80001f,
	0xd00f0000, 0x8880000c, 0x3fffe7ff, 0xd8003a82, 0x1140041f, 0xe8208000,
	0x10006354, 0xfffffa43, 0xa1d10407, 0x1b80001f, 0x20000080, 0x1950001f,
	0x10006400, 0x80d70405, 0xd8002603, 0x17c07c1f, 0x89c00007, 0xffffeffe,
	0x18c0001f, 0x10006200, 0xc0c014e0, 0x12807c1f, 0xe8208000, 0x1000625c,
	0x00000001, 0x1b80001f, 0x20000080, 0xc0c014e0, 0x1280041f, 0x18c0001f,
	0x10006208, 0xc0c014e0, 0x12807c1f, 0xe8208000, 0x10006248, 0x00000000,
	0x1b80001f, 0x20000080, 0xc0c014e0, 0x1280041f, 0xc0c01d20, 0x17c07c1f,
	0x1b00001f, 0xffffffff, 0x1b80001f, 0xd0010000, 0x8880000c, 0x3fffe7ff,
	0xd8003682, 0x17c07c1f, 0x8880000c, 0x40000000, 0xd8002642, 0x17c07c1f,
	0xe8208000, 0x10006354, 0xfffffbff, 0xe8208000, 0x10006310, 0x0b1600f8,
	0x19c0001f, 0x000d4ba4, 0x1b80001f, 0x20000030, 0xc0c01a80, 0x17c07c1f,
	0xc0c01b20, 0x17c07c1f, 0x1800001f, 0x00000012, 0x1800001f, 0x00000e12,
	0x1800001f, 0x03800e12, 0x1800001f, 0x038e0e12, 0xc0c019e0, 0x17c07c1f,
	0x1900001f, 0x10006b04, 0x1950001f, 0x10006b04, 0xa1400405, 0xe1000005,
	0xe8208000, 0x100063e0, 0x00000008, 0x1b00001f, 0xbfffe7ff, 0x1b80001f,
	0x90100000, 0x17c07c1f, 0x17c07c1f, 0xc0c01a80, 0x17c07c1f, 0x80881c01,
	0xd80034a2, 0x17c07c1f, 0xc0c01760, 0x10c0041f, 0x18c0001f, 0x10006240,
	0xe0e00f16, 0xe0e00f1e, 0xe0e00f0e, 0xe0e00f0f, 0x1800001f, 0x07cf0f16,
	0x1b80001f, 0x20000a50, 0x1800001f, 0x07c00f16, 0x1b80001f, 0x20000300,
	0x1800001f, 0x04000f16, 0x1b80001f, 0x20000300, 0x1800001f, 0x00000f16,
	0x1b80001f, 0x20000300, 0x1800001f, 0x00000016, 0x10007c1f, 0x1b80001f,
	0x2000049c, 0x18c0001f, 0x100040e4, 0x1910001f, 0x100040e4, 0xa1158404,
	0xe0c00004, 0x1b80001f, 0x2000000a, 0x81358404, 0xe0c00004, 0x1940001f,
	0x10006240, 0xe1600f0d, 0x1b80001f, 0x2000000e, 0x19c0001f, 0x00044b24,
	0x1b80001f, 0x200000ed, 0xa1110404, 0xe0c00004, 0x1b80001f, 0x20000020,
	0x81310404, 0xe0c00004, 0xe8208000, 0x10006354, 0xfffffa43, 0xd8203682,
	0x17c07c1f, 0x1800001f, 0x03800e12, 0x1b80001f, 0x20000300, 0x1800001f,
	0x00000e12, 0x1b80001f, 0x20000300, 0x1800001f, 0x00000012, 0x10007c1f,
	0x1b80001f, 0x2000079e, 0x19c0001f, 0x00054b24, 0x19c0001f, 0x00014b24,
	0x19c0001f, 0x00014a24, 0x1950001f, 0x10006400, 0x80d70405, 0xd8003a83,
	0x17c07c1f, 0x18c0001f, 0x10006208, 0x1212841f, 0xc0c012a0, 0x12807c1f,
	0xe8208000, 0x10006248, 0x00000001, 0x1b80001f, 0x20000080, 0xc0c012a0,
	0x1280041f, 0x18c0001f, 0x10006200, 0xc0c012a0, 0x12807c1f, 0xe8208000,
	0x1000625c, 0x00000000, 0x1b80001f, 0x20000080, 0xc0c012a0, 0x1280041f,
	0x19c0001f, 0x00015820, 0x1ac0001f, 0x55aa55aa, 0x10007c1f, 0xc0c019e0,
	0x17c07c1f, 0x80cab001, 0x808cb401, 0x80800c02, 0xd8203c22, 0x17c07c1f,
	0xa1d78407, 0x1240301f, 0xe8208000, 0x100063e0, 0x00000001, 0x1b00001f,
	0x00202000, 0x1b80001f, 0x80001000, 0x8880000c, 0x00200000, 0xd8003e42,
	0x17c07c1f, 0xe8208000, 0x100063e0, 0x00000002, 0x1b80001f, 0x00001000,
	0x809c840d, 0xd8203ca2, 0x17c07c1f, 0xa1d78407, 0x1890001f, 0x10006014,
	0x18c0001f, 0x10006014, 0xa0978402, 0xe0c00002, 0x1b80001f, 0x00001000,
	0xf0000000,
};

static const u32 pcm_ultra_dpidle_vec[] = {
	EVENT_VEC(11, 1, 0, 0),		/* 26M wake */
	EVENT_VEC(12, 1, 0, 4),		/* 26M sleep */
	EVENT_VEC(30, 1, 0, 8),		/* APSRC wake */
	EVENT_VEC(31, 1, 0, 87),	/* APSRC sleep */
};

/* TOPRGU, to reset the board if a test sleep never comes back */
#define TOPRGU_BASE		0x10007000
#define WDT_MODE		0x00
#define WDT_LENGTH		0x04
#define WDT_RESTART		0x08
#define WDT_GUARD_MODE		0x22000011	/* key, enable, reset */
#define WDT_GUARD_LENGTH	0x0000f008	/* about 30 s */
#define WDT_RESTART_KEY		0x1971

/*
 * The vendor's spm_lp_setting_before/after(WARM_SLEEP): switch off clock
 * muxes nothing uses while asleep, and UNIVPLL. Each entry is a clock
 * config word (0x90 ... 0xf0, set at +4, clear at +8) and its gate bits.
 */
#define TOPCKGEN_BASE		0x10000000
#define APMIXED_BASE		0x10209000
#define UNIVPLL_CON0		0x220
#define  UNIVPLL_EN		BIT(0)
#define  UNIVPLL_OUT_EN		BIT(24)
#define UNIVPLL_PWR_CON0	0x22c
#define  PLL_PWR_ON		BIT(0)
#define  PLL_ISO_EN		BIT(1)

static const struct {
	u16 cfg;
	u32 gates;
} sleep_mux_gates[] = {
	{ 0x90, BIT(31) },
	{ 0xa0, BIT(31) },			/* emmc_hclk */
	{ 0xb0, BIT(7) },			/* flash */
	{ 0xc0, BIT(7) | BIT(15) | BIT(23) | BIT(31) },	/* hdmirx, intdir, asm */
	{ 0xd0, BIT(15) | BIT(31) },		/* ethif */
	{ 0xe0, BIT(23) },			/* cmsys */
	{ 0xf0, BIT(15) | BIT(23) },		/* 8bdac, aud2dvd */
};

static void __iomem *spm, *wdt, *topck, *apmixed, *cmsys, *gicd;

#define CLK_CFG_0		0x040
#define  CLK_AXI_SEL		GENMASK(2, 0)
#define  CLK_AXI_SEL_SYSPLL1_D2	1
#define CLK_CFG_14		0x0e0
#define  CLK_CMSYS_SEL		GENMASK(19, 16)
#define CLK_SCP_CFG_1		0x204
#define CMSYS_BASE		0x11018000
#define GICD_BASE		0x10211000
#define  GICD_TYPER		0x004
#define  GICD_ISENABLER(n)	(0x100 + 4 * (n))
#define  GICD_ICENABLER(n)	(0x180 + 4 * (n))
#define  GICD_SPI_WORDS		8	/* 256 SPIs */
#define SPM_GIC_IRQ		(32 + 117)
#define  CMSYS_DPIDLE_FLAG	0x30
/*
 * The vendor's dpidle_condition_mask: clocks that must all be gated (their
 * PDN status bits set), USB, BTIF and the card controllers among them
 */
#define PERI_PDN0_STA		0x018
#define  PERI0_ULP_OFF		0x47f5effd
#define  PERI0_USB0		BIT(10)
#define PERI_PDN1_STA		0x01c
#define  PERI1_ULP_OFF		0x00000ffc
#define INFRA_PDN_STA		0x048
#define  INFRA_ULP_OFF		0x0100e090
#define PWR_STA_CONN		BIT(1)
#define PWR_STA_DISP		BIT(3)

/*
 * DCM: the hardware's own clock gating and slowing of idle buses, as the
 * vendor's mt_dcm_init() sets it up at boot (CPU, infra and peripheral
 * parts; the boot loader leaves most of it off). The infra and peripheral
 * settings survive suspend; the CPU bus one does not when CPU0 powers down.
 */
#define INFRACFG_AO_BASE	0x10001000
#define  TOP_CKDIV1		0x008
#define  TOP_DCMCTL		0x010
#define  TOP_DCMDBC		0x014
#define  INFRA_DCMCTL		0x050
#define  INFRA_DCMDBC		0x054
#define  INFRA_DCMFSEL		0x058
#define PERICFG_BASE		0x10003000
#define  PERI_DCMCTL		0x050
#define  PERI_DCMDBC		0x054
#define  PERI_DCMFSEL		0x058
#define MCUSYS_CFG_BASE		0x10200000
#define  CA7_MISC_CONFIG	0x005c
#define  MCU_BIU_CON		0x8000

static bool dcm = true;
module_param(dcm, bool, 0444);

static void __iomem *infracfg, *pericfg, *mcusys;

static void dcm_rmw(void __iomem *reg, u32 clr, u32 set)
{
	writel((readl(reg) & ~clr) | set, reg);
}

static void mt8590_dcm_cpu(void)
{
	dcm_rmw(mcusys + MCU_BIU_CON, 0, BIT(12));
	dcm_rmw(mcusys + CA7_MISC_CONFIG, 0, BIT(9));
}

static void mt8590_dcm_init(void)
{
	mt8590_dcm_cpu();

	dcm_rmw(infracfg + TOP_CKDIV1, 0x1f, 0);		/* bus at 1/1 */
	dcm_rmw(infracfg + TOP_DCMCTL, 0, 0x7);
	dcm_rmw(infracfg + TOP_DCMDBC, 0, 0x1);
	dcm_rmw(infracfg + INFRA_DCMCTL, 0, 0x303);
	dcm_rmw(infracfg + INFRA_DCMDBC, 0x7f, 0x300);
	writel(0xfff0f0f8, infracfg + INFRA_DCMFSEL);

	dcm_rmw(pericfg + PERI_DCMCTL, 0x1f00, 0xf3);
	dcm_rmw(pericfg + PERI_DCMDBC, 0x7f, BIT(7));
	dcm_rmw(pericfg + PERI_DCMFSEL, 0x1f0f07, 0);
}

/*
 * Slow idle, as the vendor's mt_idle.c: with one CPU online its WFI runs
 * with bus DCM on, which lets the bus clock drop while nothing uses it.
 * With both CPUs up it is a plain WFI (the vendor only allows it with one).
 */
#define DCM_CFG			0x004	/* in TOPCKGEN */
#define  DCM_CFG_BUS_DCM	BIT(7)
#define  DCM_CFG_FSEL		0xf

static int mt8590_slow_idle_enter(struct cpuidle_device *dev,
				  struct cpuidle_driver *drv, int index)
{
	if (num_online_cpus() > 1) {
		cpu_do_idle();
		return 0;
	}

	writel(DCM_CFG_BUS_DCM | DCM_CFG_FSEL, topck + DCM_CFG);
	cpu_do_idle();
	writel(readl(topck + DCM_CFG) & ~DCM_CFG_BUS_DCM, topck + DCM_CFG);

	return index;
}

static int mt8590_ulp_idle_enter(struct cpuidle_device *dev,
				 struct cpuidle_driver *drv, int index);

static struct cpuidle_driver mt8590_idle_driver = {
	.name = "mt8590_idle",
	.owner = THIS_MODULE,
	.states = {
		ARM_CPUIDLE_WFI_STATE,
		{
			.enter = mt8590_slow_idle_enter,
			.exit_latency = 10,
			.target_residency = 100,
			.name = "slidle",
			.desc = "WFI with bus DCM",
		},
		{
			.enter = mt8590_ulp_idle_enter,
			.exit_latency = 5000,
			.target_residency = 20000,
			/* RCU is switched off in here, around the power-down */
			.flags = CPUIDLE_FLAG_TIMER_STOP | CPUIDLE_FLAG_RCU_IDLE,
			.name = "ulpidle",
			.desc = "CPU off while the CM4 plays",
		},
	},
	.state_count = 3,
};
static u32 mux_cfg[ARRAY_SIZE(sleep_mux_gates)];
static bool univpll_was_on;

/* for tests and comparison: the vendor's clock and PLL switch-off */
static bool lp_setting = true;
module_param(lp_setting, bool, 0644);

static void lp_setting_before(void)
{
	u32 con0;
	int i;

	if (!lp_setting || !topck || !apmixed)
		return;

	for (i = 0; i < ARRAY_SIZE(sleep_mux_gates); i++) {
		mux_cfg[i] = readl(topck + sleep_mux_gates[i].cfg);
		writel(sleep_mux_gates[i].gates,
		       topck + sleep_mux_gates[i].cfg + 4);
	}

	con0 = readl(apmixed + UNIVPLL_CON0);
	univpll_was_on = con0 & UNIVPLL_EN;
	if (univpll_was_on) {
		writel(con0 & ~UNIVPLL_OUT_EN, apmixed + UNIVPLL_CON0);
		writel(con0 & ~(UNIVPLL_OUT_EN | UNIVPLL_EN),
		       apmixed + UNIVPLL_CON0);
		writel(readl(apmixed + UNIVPLL_PWR_CON0) | PLL_ISO_EN,
		       apmixed + UNIVPLL_PWR_CON0);
		writel(readl(apmixed + UNIVPLL_PWR_CON0) & ~PLL_PWR_ON,
		       apmixed + UNIVPLL_PWR_CON0);
	}
}

static void lp_setting_after(void)
{
	int i;

	if (!lp_setting || !topck || !apmixed)
		return;

	if (univpll_was_on) {
		writel(readl(apmixed + UNIVPLL_PWR_CON0) | PLL_PWR_ON,
		       apmixed + UNIVPLL_PWR_CON0);
		udelay(1);
		writel(readl(apmixed + UNIVPLL_PWR_CON0) & ~PLL_ISO_EN,
		       apmixed + UNIVPLL_PWR_CON0);
		writel(readl(apmixed + UNIVPLL_CON0) | UNIVPLL_EN,
		       apmixed + UNIVPLL_CON0);
		udelay(20);
		writel(readl(apmixed + UNIVPLL_CON0) | UNIVPLL_OUT_EN,
		       apmixed + UNIVPLL_CON0);
	}

	/* ungate only what was running before */
	for (i = ARRAY_SIZE(sleep_mux_gates) - 1; i >= 0; i--)
		writel(sleep_mux_gates[i].gates & ~mux_cfg[i],
		       topck + sleep_mux_gates[i].cfg + 8);
}
static DEFINE_SPINLOCK(spm_lock);

/* for tests: wake by the SPM's own timer after this many seconds */
static unsigned int wake_secs;
module_param(wake_secs, uint, 0644);

/*
 * Let the watchdog reset the board if a deep idle never ends (30 s): the
 * hangs so far left nothing behind. Deep idle only: a suspend may last.
 */
static bool wdt_guard = true;
module_param(wdt_guard, bool, 0644);

/*
 * Let the SPM power the CPU cluster down in sleep (the vendor's cpu_pdn),
 * once the TEE client (mtee.c) is loaded: it supplies the last step, in
 * which the TEE saves its own state and executes the WFI. CPU0 then wakes
 * from reset, and the TEE brings it up and sends it to the mailbox
 * address, cpu_resume.
 *
 * Through the TEE the connectivity subsystem's wake fires at once, WiFi
 * up or down, so it is left out of the wake sources for these sleeps.
 */
#define MT8590_SHUTDOWN_MODE	3	/* the vendor's SHUTDOWN_MODE */

static bool cpu_pdn = true;
module_param(cpu_pdn, bool, 0644);

/*
 * Let the SPM power INFRA and the DDR PHY down too, with the CPU (the
 * vendor's infra_pdn, on in the stock A45 firmware). What sits on INFRA
 * loses its registers: its drivers set them up again on resume.
 */
static bool infra_pdn = true;
module_param(infra_pdn, bool, 0644);

/* debug: go through the TEE, but keep the CPU powered (suspend, deep idle) */
static bool pdn_keep_power;
module_param(pdn_keep_power, bool, 0644);

static int (*cpu_dormant)(int mode);
static int (*cpu_errata_wake)(int on);

/* the TEE client (mtee.c) hands in its calls once the TEE is up */
void mt8590_pm_set_tee(int (*dormant)(int mode), int (*errata_wake)(int on))
{
	WRITE_ONCE(cpu_errata_wake, errata_wake);
	WRITE_ONCE(cpu_dormant, dormant);
}
EXPORT_SYMBOL_GPL(mt8590_pm_set_tee);

/*
 * After a cluster power-down, power the other core on and off once, as the
 * vendor's cpu_check_dormant_abort() does for Cortex-A7 erratum 802022,
 * with the TEE told to park it; without it CPU1 locks up later on.
 */
static int mt8590_errata_802022(void)
{
	int (*errata_wake)(int on) = READ_ONCE(cpu_errata_wake);
	int ret;

	if (errata_wake)
		errata_wake(1);
	ret = mtk_cpu_power_cycle(1);
	if (errata_wake)
		errata_wake(0);
	return ret;
}

static u32 spm_r(unsigned int reg)
{
	return readl(spm + reg);
}

#define MT8590_DORMANT_MODE	2
static int pdn_mode = MT8590_SHUTDOWN_MODE;
static int pdn_tee_ret;

/*
 * Debug: breadcrumbs through deep idle, for after a hang. They go in the
 * last 256 bytes of the on-chip SRAM the crash log (ramoops) has, which a
 * watchdog reset keeps (bootargs give ramoops the rest); mt8590_pm_init()
 * prints what the last boot left.
 */
#define ULP_CRUMBS_BASE		0x0010f700
#define ULP_CRUMBS_MAGIC	0x554c5043	/* "ULPC" */

enum {
	CRUMB_DONE,		/* out of deep idle, or never in */
	CRUMB_IN,		/* past the checks, GIC masked */
	CRUMB_SPM,		/* SPM programmed and kicked */
	CRUMB_CM4_TOLD,		/* LP_MODE told to the CM4 */
	CRUMB_SUSPEND,		/* watchdog set, into cpu_suspend */
	CRUMB_BACK,		/* out of cpu_suspend */
	CRUMB_CM4_BACK,		/* LP_MODE back to normal */
	CRUMB_RESTORED,		/* SPM and clocks back */
	/* inside mt8590_cpu_pdn_finish(), between SUSPEND and BACK */
	CRUMB_TEE = 10,		/* caches flushed, into the TEE's dormant call */
	CRUMB_TEE_RET,		/* the TEE returned (tee_ret) */
	CRUMB_WAIT,		/* out of coherency, waiting in WFI (loops) */
	CRUMB_WAIT_DONE,	/* the SPM was done without powering us down */
};

struct ulp_crumbs {
	u32 magic;
	u32 step;
	u32 entries;		/* deep idles begun */
	u32 src_req;		/* at entry */
	u32 cm4[4];		/* mt8590_lp_ops.debug at entry */
	u32 cntpct;		/* low word at entry */
	u32 exit_pwr;		/* PWR_STATUS out of cpu_suspend */
	u32 exit_wake;		/* REG9 then */
	u32 tee_ret;		/* the TEE's dormant call's return */
	u32 loops;		/* WFI wake-ups in the wait */
	u32 wait_pwr;		/* PWR_STATUS at the last of them */
	u32 wait_reg13;		/* PCM_REG13 then: the SPM's state */
};

static struct ulp_crumbs __iomem *crumbs;

static void crumb(u32 step)
{
	if (crumbs)
		writel(step, &crumbs->step);
}

static int mt8590_cpu_pdn_finish(unsigned long arg)
{
	int (*dormant)(int mode) = (void *)arg;
	bool ulp;

	mtk_smp_set_resume_addr(__pa_symbol(cpu_resume_arm));
	/*
	 * As the vendor's cpu_power_down(): stop allocating in the data
	 * cache and flush it, but stay in coherency (ACTLR.SMP is shared
	 * with the TEE, whose locks need it); the TEE takes it from here.
	 */
	set_cr(get_cr() & ~CR_C);
	isb();
	flush_cache_all();
	asm volatile("clrex");
	/* the crumbs below are for deep idle (dormant) only, not suspend */
	ulp = crumbs && pdn_mode == MT8590_DORMANT_MODE;
	if (ulp)
		crumb(CRUMB_TEE);
	pdn_tee_ret = dormant(pdn_mode);
	if (ulp) {
		writel(pdn_tee_ret, &crumbs->tee_ret);
		crumb(CRUMB_TEE_RET);
	}

	/*
	 * The TEE has saved its state and returns: the SPM powers the CPU
	 * down once it sits in WFI, and it then comes back through
	 * cpu_resume. Wait there until it does, or until the SPM is done
	 * without it (an early wake), not to be powered down later in the
	 * middle of the clean-up, then to resume into a stale context.
	 */
	if (!pdn_tee_ret) {
		u64 end = __arch_counter_get_cntpct() +
			  5ULL * arch_timer_get_rate();

		u32 actlr;

		/*
		 * Out of coherency, as the vendor's switch_to_amp(): the
		 * power controller takes a Cortex-A7 down only then
		 */
		asm volatile("mrc p15, 0, %0, c1, c0, 1" : "=r" (actlr));
		asm volatile("mcr p15, 0, %0, c1, c0, 1" : : "r" (actlr & ~BIT(6)));
		isb();
		if (ulp)
			crumb(CRUMB_WAIT);
		while (!(spm_r(SPM_SLEEP_ISR_RAW_STA) | spm_r(SPM_SLEEP_ISR_STATUS)) &&
		       __arch_counter_get_cntpct() < end) {
			if (ulp) {
				writel(readl(&crumbs->loops) + 1, &crumbs->loops);
				writel(spm_r(SPM_PWR_STATUS), &crumbs->wait_pwr);
				writel(spm_r(SPM_PCM_REG13_DATA), &crumbs->wait_reg13);
			}
			dsb();
			wfi();
		}
		if (ulp)
			crumb(CRUMB_WAIT_DONE);
		asm volatile("mcr p15, 0, %0, c1, c0, 1" : : "r" (actlr));
		isb();
	}

	/* the SPM woke us before the power went, so carry on */
	set_cr(get_cr() | CR_C);
	isb();
	return 1;
}

static void spm_w(unsigned int reg, u32 val)
{
	writel(val, spm + reg);
}

static void spm_init(void)
{
	spm_w(SPM_POWERON_CONFIG_SET, SPM_KEY | BIT(0));
	spm_w(SPM_POWER_ON_VAL0, 0);
	spm_w(SPM_POWER_ON_VAL1, 0x00015820);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_PCM_CON0, SPM_KEY | CON0_PCM_SW_RESET);
	spm_w(SPM_PCM_CON0, SPM_KEY);
	spm_w(SPM_PCM_CON0, SPM_KEY | CON0_IM_SLEEP_DVS);
	spm_w(SPM_PCM_CON1, SPM_KEY | CON1_SPM_SRAM_ISO_B |
	      CON1_SPM_SRAM_SLP_B | CON1_IM_NONRP_EN | CON1_MIF_APBEN);
	spm_w(SPM_PCM_IM_PTR, 0);
	spm_w(SPM_PCM_IM_LEN, 0);
	spm_w(SPM_CLK_CON, CC_CXO32K_RM_EN_MD);
	spm_w(SPM_PCM_SRC_REQ, BIT(1));
	spm_w(SPM_SLEEP_WAKEUP_EVENT_MASK, 0xffffffff);
	spm_w(SPM_SLEEP_ISR_MASK, ISRM_ALL_EXC_TWAM | ISR_TWAM);
	spm_w(SPM_SLEEP_ISR_STATUS, ISR_PCM_RETURN | ISR_TWAM);
	spm_w(SPM_PCM_SW_INT_CLEAR, PCM_SW_INT_ALL);
}

static irqreturn_t spm_irq(int irq, void *data)
{
	u32 isr;

	spin_lock(&spm_lock);
	isr = spm_r(SPM_SLEEP_ISR_STATUS);
	spm_w(SPM_SLEEP_ISR_MASK, spm_r(SPM_SLEEP_ISR_MASK) | ISRM_ALL_EXC_TWAM);
	spm_w(SPM_SLEEP_ISR_STATUS, isr);
	spm_w(SPM_PCM_SW_INT_CLEAR, BIT(0));
	spin_unlock(&spm_lock);

	return IRQ_HANDLED;
}

static int spm_uart_to_sleep(void)
{
	u32 val1 = spm_r(SPM_POWER_ON_VAL1);
	int i;

	spm_w(SPM_POWER_ON_VAL1, val1 | R7_UART_CLK_OFF_REQ);
	for (i = 0; i < 10; i++) {
		if (spm_r(SPM_PCM_REG13_DATA) & R13_UART_CLK_OFF_ACK)
			return 0;
		udelay(10);
	}
	spm_w(SPM_POWER_ON_VAL1, val1);

	return -EBUSY;
}

static u32 wdt_mode, wdt_length;

/*
 * The watchdog counts on the 32 kHz clock through the sleep, and the
 * kernel, which feeds it when it runs from boot (mtk-wdt leaves it on in
 * suspend unless userspace opened it), cannot: stop it for the sleep, as
 * the vendor kernel does, or arm it as a guard for tests.
 */
static void wdt_sleep(bool guard)
{
	if (!wdt)
		return;
	wdt_mode = readl(wdt + WDT_MODE);
	wdt_length = readl(wdt + WDT_LENGTH);
	writel(WDT_RESTART_KEY, wdt + WDT_RESTART);
	if (guard) {
		writel(WDT_GUARD_LENGTH, wdt + WDT_LENGTH);
		writel(WDT_RESTART_KEY, wdt + WDT_RESTART);
		writel(WDT_GUARD_MODE, wdt + WDT_MODE);
	} else {
		writel(0x22000000 | (wdt_mode & 0xfffffe), wdt + WDT_MODE);
	}
}

static void wdt_wake(void)
{
	if (!wdt)
		return;
	writel((wdt_length & ~0x1f) | 0x08, wdt + WDT_LENGTH);	/* key */
	writel(WDT_RESTART_KEY, wdt + WDT_RESTART);
	writel(0x22000000 | (wdt_mode & 0xffffff), wdt + WDT_MODE);
	writel(WDT_RESTART_KEY, wdt + WDT_RESTART);
}

static int mt8590_pm_enter(suspend_state_t state)
{
	u32 con0, con1, clk, r12, raw, cpu_wake, event, debug;
	unsigned long flags;
	int (*dormant)(int mode);
	bool uart_ack, pdn = false;
	int i, ret = 0, pdn_ret = 0, errata_ret = 0;

	/* the SPM sleeps only with CPU1 switched off (CPU hotplug) */
	if ((spm_r(SPM_PWR_STATUS) | spm_r(SPM_PWR_STATUS_S)) & PWR_STA_CPU123) {
		pr_err("mt8590-pm: CPU1 still powered\n");
		return -EBUSY;
	}

	dormant = READ_ONCE(cpu_dormant);
	if (cpu_pdn && dormant && !cpu_pm_enter()) {
		if (!cpu_cluster_pm_enter())
			pdn = true;
		else
			cpu_pm_exit();
	}

	spin_lock_irqsave(&spm_lock, flags);
	spm_w(SPM_CLK_SETTLE, SPM_SYSCLK_SETTLE);

	/* reset the PCM and let it fetch the suspend firmware */
	spm_w(SPM_PCM_CON0, SPM_KEY | CON0_PCM_SW_RESET);
	spm_w(SPM_PCM_CON0, SPM_KEY);
	spm_w(SPM_PCM_CON0, SPM_KEY | CON0_IM_SLEEP_DVS);
	con1 = spm_r(SPM_PCM_CON1) & (CON1_PCM_WDT_WAKE_MODE | CON1_PCM_WDT_EN);
	spm_w(SPM_PCM_CON1, con1 | SPM_KEY | CON1_SPM_SRAM_ISO_B |
	      CON1_SPM_SRAM_SLP_B | CON1_IM_NONRP_EN | CON1_MIF_APBEN);
	spm_w(SPM_PCM_IM_PTR, __pa_symbol(pcm_suspend));
	spm_w(SPM_PCM_IM_LEN, ARRAY_SIZE(pcm_suspend) - 1);
	con0 = spm_r(SPM_PCM_CON0) & ~(CON0_IM_KICK | CON0_PCM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY | CON0_IM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY);

	/*
	 * The UART does not acknowledge the clock-off request under the
	 * mainline 8250 driver; nothing uses it during the sleep (the
	 * player has no serial port), so sleep without it.
	 */
	uart_ack = !spm_uart_to_sleep();

	/* r0 and r7 start as POWER_ON_VAL0/1 */
	spm_w(SPM_PCM_REG_DATA_INI, spm_r(SPM_POWER_ON_VAL0));
	spm_w(SPM_PCM_PWR_IO_EN, PCM_RF_SYNC_R0);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_PCM_REG_DATA_INI, spm_r(SPM_POWER_ON_VAL1));
	spm_w(SPM_PCM_PWR_IO_EN, PCM_RF_SYNC_R7);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_PCM_REG_DATA_INI, 0);

	for (i = 0; i < ARRAY_SIZE(pcm_suspend_vec); i++)
		spm_w(SPM_PCM_EVENT_VECTOR(i), pcm_suspend_vec[i]);
	for (; i < 8; i++)
		spm_w(SPM_PCM_EVENT_VECTOR(i), 0);

	spm_w(SPM_APMCU_PWRCTL, 0);
	spm_w(SPM_AP_STANBY_CON, 0x2 << 19 | BIT(4));	/* CONN, reduce AND */
	for (i = 0; i < 4; i++)
		spm_w(SPM_CORE_WFI_SEL(i), 1);

	/* wakeup events, and the SPM timer for tests */
	if (wake_secs) {
		spm_w(SPM_PCM_TIMER_VAL, wake_secs * 32768);
		spm_w(SPM_PCM_CON1, spm_r(SPM_PCM_CON1) | SPM_KEY |
		      CON1_PCM_TIMER_EN);
	} else {
		spm_w(SPM_PCM_TIMER_VAL, PCM_TIMER_MAX);
		spm_w(SPM_PCM_CON1, (spm_r(SPM_PCM_CON1) | SPM_KEY) &
		      ~CON1_PCM_TIMER_EN);
	}
	spm_w(SPM_SLEEP_WAKEUP_EVENT_MASK,
	      ~(WAKE_SRC_SUSPEND & ~(pdn ? WAKE_SRC_CONN : 0)));
	spm_w(SPM_SLEEP_ISR_MASK,
	      (spm_r(SPM_SLEEP_ISR_MASK) & ISR_TWAM) | ISRM_PCM_IRQ_AUX);

	lp_setting_before();

	/* keep INFRA/DDRPHY (unless infra_pdn) and the CPU (unless pdn) powered */
	clk = spm_r(SPM_CLK_CON) & ~(CC_DISABLE_DORM_PWR | CC_DISABLE_INFRA_PWR);
	if (!pdn || pdn_keep_power)
		clk |= CC_DISABLE_DORM_PWR;
	if (!(pdn && infra_pdn))
		clk |= CC_DISABLE_INFRA_PWR;
	spm_w(SPM_CLK_CON, clk | CC_LOCK_INFRA_DCM);
	spm_w(SPM_PCM_MAS_PAUSE_MASK, 0xffffffff);
	spm_w(SPM_PCM_PWR_IO_EN, PCM_PWRIO_EN_R0 | PCM_PWRIO_EN_R7);
	spm_w(SPM_CLK_CON, spm_r(SPM_CLK_CON) | CC_SRCLKENA_MASK);

	/* run the firmware, and wait in WFI for it to wake us */
	con0 = spm_r(SPM_PCM_CON0) & ~(CON0_IM_KICK | CON0_PCM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY | CON0_PCM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY);

	wdt_sleep(false);
	dsb();
	if (pdn) {
		pdn_ret = cpu_suspend((unsigned long)dormant,
				      mt8590_cpu_pdn_finish);
		if (!pdn_ret)
			errata_ret = mt8590_errata_802022();
	} else {
		wfi();
	}
	wdt_wake();

	debug = spm_r(SPM_PCM_REG_DATA_INI);
	r12 = spm_r(SPM_PCM_REG9_DATA);
	raw = spm_r(SPM_SLEEP_ISR_RAW_STA);
	cpu_wake = spm_r(SPM_SLEEP_CPU_WAKEUP_EVENT);
	event = spm_r(SPM_PCM_EVENT_REG_STA);

	/* clean up as the vendor's spm_clean_after_wakeup() */
	spm_w(SPM_POWER_ON_VAL1, spm_r(SPM_POWER_ON_VAL1) & ~R7_UART_CLK_OFF_REQ);
	spm_w(SPM_CLK_CON, spm_r(SPM_CLK_CON) & ~CC_SRCLKENA_MASK);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_CLK_CON, spm_r(SPM_CLK_CON) & ~CC_LOCK_INFRA_DCM);
	spm_w(SPM_PCM_CON1, SPM_KEY | (spm_r(SPM_PCM_CON1) & ~CON1_PCM_TIMER_EN));
	spm_w(SPM_SLEEP_CPU_WAKEUP_EVENT, 0);
	spm_w(SPM_SLEEP_WAKEUP_EVENT_MASK, ~WAKE_SRC_THERM);
	spm_w(SPM_SLEEP_ISR_MASK, spm_r(SPM_SLEEP_ISR_MASK) | ISRM_ALL_EXC_TWAM);
	spm_w(SPM_SLEEP_ISR_STATUS, ISR_PCM_RETURN);
	spm_w(SPM_PCM_SW_INT_CLEAR, BIT(0));
	lp_setting_after();
	if (dcm)
		mt8590_dcm_cpu();
	spin_unlock_irqrestore(&spm_lock, flags);

	if (pdn) {
		cpu_cluster_pm_exit();
		cpu_pm_exit();
	}

	if (!ret)
		pr_info("mt8590-pm: woke: events 0x%x%s, cpu %u, raw 0x%x, pcm 0x%x%s%s%s%s\n",
			r12, r12 & BIT(0) ? " (timer)" : "", cpu_wake, raw,
			event, debug ? ", PCM assert" : "",
			uart_ack ? "" : ", no UART ack",
			!pdn ? "" : pdn_ret ? ", CPU stayed on" : ", CPU was off",
			errata_ret ? ", erratum 802022 workaround failed" : "");

	return ret;
}

/*
 * Ultra deep idle (the vendor's spm_go_to_dpidle(mode 1)): while the CM4
 * plays (mt8590-lp-pcm), the A7 cluster powers off and the SPM wakes it
 * for the CM4, a key, USB or the thermal sensor. Off by default for now.
 */
static bool ulp;
module_param(ulp, bool, 0644);
/* why the last attempt was refused: the ULP_NO_* bits */
static unsigned int ulp_why;
module_param(ulp_why, uint, 0444);
#define ULP_NO_CPU		BIT(0)
#define ULP_NO_CONN		BIT(1)
#define ULP_NO_DISP		BIT(2)
#define ULP_NO_PERI0		BIT(3)
#define ULP_NO_PERI1		BIT(4)
#define ULP_NO_INFRA		BIT(5)
#define ULP_NO_DATA		BIT(6)

/*
 * For tests, with the cable out: the USB glue keeps its clocks on without
 * a cable, and nothing touches it while the A7s are off.
 */
static bool ulp_skip_usb;
module_param(ulp_skip_usb, bool, 0644);
static unsigned int ulp_entries, ulp_blocked, ulp_cpu_off, ulp_irq_pending;
module_param(ulp_irq_pending, uint, 0444);
module_param(ulp_entries, uint, 0444);
module_param(ulp_blocked, uint, 0444);
module_param(ulp_cpu_off, uint, 0444);
static u32 ulp_last_wake;
module_param(ulp_last_wake, uint, 0444);
/* deep idle entries with the CM4 holding the DDR on (SRC_REQ[0]) */
static unsigned int ulp_cm4_ddr;
module_param(ulp_cm4_ddr, uint, 0444);
/* refused: the CM4 had too little of the stream to wake the A7s for more */
static unsigned int ulp_low;
module_param(ulp_low, uint, 0444);
/* exits that found the CM4's flag still up (the SPM did not lower it) */
static unsigned int ulp_flag_left;
module_param(ulp_flag_left, uint, 0444);
/*
 * Debug: deep idles that lasted over 2 s (the CM4 calls for more several
 * times a second), and what the first of them looked like on the way out:
 * ms asleep, SRC_REQ at entry, then at the exit SRC_REQ, PWR_STATUS,
 * PWR_STATUS_S, PCM r13, event status, PCM debug, wake events, CM4 flag,
 * then the CM4's DRAM wait retries (wake, sleep), the wait it is in and
 * its mode (see mt8590_lp_ops.debug).
 */
static unsigned int ulp_long_n;
module_param(ulp_long_n, uint, 0444);
static unsigned int ulp_long[14];
static unsigned int ulp_long_cnt = ARRAY_SIZE(ulp_long);
module_param_array(ulp_long, uint, &ulp_long_cnt, 0444);

/*
 * Debug: the time spent in deep idle by the GPT (the clocksource) and by
 * the arch counter (sched_clock, see mt8590_sched_clock_init()), in ns.
 * They match if the arch counter runs on while the 26 MHz clock is off.
 */
static unsigned long long ulp_gpt_ns, ulp_cnt_ns;
module_param(ulp_gpt_ns, ullong, 0444);
module_param(ulp_cnt_ns, ullong, 0444);

/* the vendor's DORMANT_MODE: the L2 keeps its power in deep idle */

static struct {
	bool playing;
	const struct mt8590_lp_ops *ops;
	void *data;
} lp_audio;

void mt8590_pm_set_lp(const struct mt8590_lp_ops *ops, void *data)
{
	unsigned long flags;

	spin_lock_irqsave(&spm_lock, flags);
	lp_audio.ops = ops;
	lp_audio.data = data;
	lp_audio.playing = ops;
	spin_unlock_irqrestore(&spm_lock, flags);
}
EXPORT_SYMBOL_GPL(mt8590_pm_set_lp);

/*
 * As the vendor's dpidle_can_enter(): one CPU, the connectivity and display
 * domains off, and the bus masters gated. The CM4 switches UNIVPLL and the
 * bus down to the crystal in there, under anything still running on them.
 */
/*
 * An interrupt pending at this CPU (ISR.I/F) ends its WFI at once, the SGIs
 * among them unmaskable, and the SPM never sees it settle: then don't go
 */
static bool mt8590_irq_pending(void)
{
	u32 isr;

	asm volatile("mrc p15, 0, %0, c12, c1, 0" : "=r" (isr));
	if (isr & (BIT(7) | BIT(6))) {
		ulp_irq_pending++;
		return true;
	}
	return false;
}

static bool mt8590_ulp_can_enter(void)
{
	u32 pwr, why = 0;

	if (!ulp || !READ_ONCE(lp_audio.playing) || !READ_ONCE(cpu_dormant) ||
	    !cmsys || !pericfg || !infracfg || !gicd)
		return false;

	pwr = spm_r(SPM_PWR_STATUS) | spm_r(SPM_PWR_STATUS_S);
	if (num_online_cpus() > 1 || (pwr & PWR_STA_CPU123))
		why |= ULP_NO_CPU;
	if (pwr & PWR_STA_CONN)
		why |= ULP_NO_CONN;
	if (pwr & PWR_STA_DISP)
		why |= ULP_NO_DISP;
	if (~readl(pericfg + PERI_PDN0_STA) & PERI0_ULP_OFF &
	    ~(ulp_skip_usb ? PERI0_USB0 : 0))
		why |= ULP_NO_PERI0;
	if (~readl(pericfg + PERI_PDN1_STA) & PERI1_ULP_OFF)
		why |= ULP_NO_PERI1;
	if (~readl(infracfg + INFRA_PDN_STA) & INFRA_ULP_OFF)
		why |= ULP_NO_INFRA;

	ulp_why = why;
	return !why;
}

/*
 * As the vendor's mt_irq_mask_all(): only the SPM's interrupt may end the
 * WFI. Another one would end it while the SPM goes on with the sleep (Vproc
 * down, the bus on the crystal) under a running CPU, which then hangs.
 */
static u32 gic_enabled[GICD_SPI_WORDS + 1];

static void mt8590_ulp_mask_gic(void)
{
	unsigned int i, words;

	words = min_t(unsigned int, readl(gicd + GICD_TYPER) & 0x1f,
		      GICD_SPI_WORDS);
	/* word 0, this CPU's own, too: its timer is still armed */
	for (i = 0; i <= words; i++) {
		gic_enabled[i] = readl(gicd + GICD_ISENABLER(i));
		writel(~0, gicd + GICD_ICENABLER(i));
	}
	writel(BIT(SPM_GIC_IRQ % 32), gicd + GICD_ISENABLER(SPM_GIC_IRQ / 32));
}

static void mt8590_ulp_unmask_gic(void)
{
	unsigned int i, words;

	words = min_t(unsigned int, readl(gicd + GICD_TYPER) & 0x1f,
		      GICD_SPI_WORDS);
	for (i = 0; i <= words; i++) {
		writel(~gic_enabled[i], gicd + GICD_ICENABLER(i));
		writel(gic_enabled[i], gicd + GICD_ISENABLER(i));
	}
}

static void mt8590_ulp_restore_clocks(void)
{
	/* what the CM4 may have switched while the A7s were off */
	if (!(readl(apmixed + UNIVPLL_CON0) & UNIVPLL_EN)) {
		writel(readl(apmixed + UNIVPLL_PWR_CON0) | PLL_PWR_ON,
		       apmixed + UNIVPLL_PWR_CON0);
		udelay(1);
		writel(readl(apmixed + UNIVPLL_PWR_CON0) & ~PLL_ISO_EN,
		       apmixed + UNIVPLL_PWR_CON0);
		writel(readl(apmixed + UNIVPLL_CON0) | UNIVPLL_EN,
		       apmixed + UNIVPLL_CON0);
		udelay(20);
		writel(readl(apmixed + UNIVPLL_CON0) | UNIVPLL_OUT_EN,
		       apmixed + UNIVPLL_CON0);
	}
	if ((readl(topck + CLK_CFG_0) & CLK_AXI_SEL) != CLK_AXI_SEL_SYSPLL1_D2)
		writel((readl(topck + CLK_CFG_0) & ~CLK_AXI_SEL) |
		       CLK_AXI_SEL_SYSPLL1_D2, topck + CLK_CFG_0);
	if (!(readl(topck + CLK_SCP_CFG_1) & BIT(0)))
		writel(readl(topck + CLK_SCP_CFG_1) | BIT(0),
		       topck + CLK_SCP_CFG_1);
	/* the CM4 runs from the crystal */
	if (readl(topck + CLK_CFG_14) & CLK_CMSYS_SEL)
		writel(readl(topck + CLK_CFG_14) & ~CLK_CMSYS_SEL,
		       topck + CLK_CFG_14);
}

static void __init mt8590_crumbs_init(void)
{
	u32 v[sizeof(struct ulp_crumbs) / 4];
	int i;

	crumbs = ioremap(ULP_CRUMBS_BASE, sizeof(*crumbs));
	if (!crumbs)
		return;
	for (i = 0; i < ARRAY_SIZE(v); i++)
		v[i] = readl((u32 __iomem *)crumbs + i);
	if (v[0] == ULP_CRUMBS_MAGIC)
		pr_info("mt8590-pm: last boot's deep idle: step %u of entry %u, src_req %#x, cm4 %u/%u/%u/%u, cntpct %#x, exit pwr %#x wake %#x\n",
			v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9],
			v[10]);
	if (v[0] == ULP_CRUMBS_MAGIC)
		pr_info("mt8590-pm: last boot's deep idle: tee_ret %d, wait loops %u, pwr %#x, reg13 %#x\n",
			v[11], v[12], v[13], v[14]);
	for (i = 0; i < ARRAY_SIZE(v); i++)
		writel(0, (u32 __iomem *)crumbs + i);
	writel(ULP_CRUMBS_MAGIC, &crumbs->magic);
}

/* called with interrupts off, CPU0 the only one online */
static bool mt8590_ultra_dpidle(void)
{
	int (*dormant)(int mode) = READ_ONCE(cpu_dormant);
	u32 con0, con1, clk, src_req;
	u64 t0, c0;
	bool off;
	int i, ret;

	if (mt8590_irq_pending())
		return false;
	if (cpu_pm_enter())
		return false;
	if (cpu_cluster_pm_enter()) {
		cpu_pm_exit();
		return false;
	}

	spin_lock(&spm_lock);
	/* nothing may print from here on: printk raises a self-IPI */
	if (!lp_audio.playing || mt8590_irq_pending()) {
		spin_unlock(&spm_lock);
		cpu_cluster_pm_exit();
		cpu_pm_exit();
		return false;
	}
	/*
	 * The CM4 wakes the A7s only while it sees the stream run low, and it
	 * cannot see it run out: with its copy at the application's pointer
	 * it takes the ring for full and plays it again, without end. So go
	 * only with enough in the ring for it to call before that.
	 */
	if (!lp_audio.ops->can_sleep(lp_audio.data)) {
		ulp_why |= ULP_NO_DATA;
		ulp_low++;
		spin_unlock(&spm_lock);
		cpu_cluster_pm_exit();
		cpu_pm_exit();
		return false;
	}

	mt8590_ulp_mask_gic();
	if (crumbs) {
		u32 cm4[4] = { };

		writel(readl(&crumbs->entries) + 1, &crumbs->entries);
		if (lp_audio.ops->debug)
			lp_audio.ops->debug(lp_audio.data, cm4);
		for (i = 0; i < 4; i++)
			writel(cm4[i], &crumbs->cm4[i]);
		writel(lower_32_bits(__arch_counter_get_cntpct()),
		       &crumbs->cntpct);
		crumb(CRUMB_IN);
	}
	/*
	 * SRC_REQ[0] is the CM4's: set while it copies the stream from DRAM
	 * with the A7s down, it keeps the DDR on (the vendor's microcode notes
	 * "ddrphy mtcmos can be off/on by src_req[0]"). The vendor cleared the
	 * whole register here; with the CM4 still copying from an earlier
	 * sleep that took its DDR away mid-copy and stalled it until the A7s
	 * woke, but with the CM4 stalled nothing woke them: the stream looped
	 * its last buffer until a key was pressed. Clear our bits only, with
	 * the CM4 kept off the bus by its flag: its register accessors wait
	 * while CMSYS+0x30 is set.
	 */
	writel(1, cmsys + CMSYS_DPIDLE_FLAG);
	udelay(2);
	src_req = spm_r(SPM_PCM_SRC_REQ);
	if (crumbs)
		writel(src_req, &crumbs->src_req);
	if (src_req & BIT(0))
		ulp_cm4_ddr++;
	spm_w(SPM_PCM_SRC_REQ, src_req & BIT(0));
	spm_w(SPM_CLK_SETTLE, SPM_SYSCLK_SETTLE);
	spm_w(SPM_PCM_CON0, SPM_KEY | CON0_PCM_SW_RESET);
	spm_w(SPM_PCM_CON0, SPM_KEY);
	spm_w(SPM_PCM_CON0, SPM_KEY | CON0_IM_SLEEP_DVS);
	con1 = spm_r(SPM_PCM_CON1) & (CON1_PCM_WDT_WAKE_MODE | CON1_PCM_WDT_EN);
	spm_w(SPM_PCM_CON1, con1 | SPM_KEY | CON1_SPM_SRAM_ISO_B |
	      CON1_SPM_SRAM_SLP_B | CON1_IM_NONRP_EN | CON1_MIF_APBEN);
	/* the CM4 is told through CMSYS_DPIDLE_FLAG, set above, that the A7s go */
	spm_w(SPM_PCM_IM_PTR, __pa_symbol(pcm_ultra_dpidle));
	spm_w(SPM_PCM_IM_LEN, ARRAY_SIZE(pcm_ultra_dpidle) - 1);
	con0 = spm_r(SPM_PCM_CON0) & ~(CON0_IM_KICK | CON0_PCM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY | CON0_IM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY);

	spm_uart_to_sleep();

	spm_w(SPM_PCM_REG_DATA_INI, spm_r(SPM_POWER_ON_VAL0));
	spm_w(SPM_PCM_PWR_IO_EN, PCM_RF_SYNC_R0);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_PCM_REG_DATA_INI, spm_r(SPM_POWER_ON_VAL1));
	spm_w(SPM_PCM_PWR_IO_EN, PCM_RF_SYNC_R7);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_PCM_REG_DATA_INI, 0);

	for (i = 0; i < ARRAY_SIZE(pcm_ultra_dpidle_vec); i++)
		spm_w(SPM_PCM_EVENT_VECTOR(i), pcm_ultra_dpidle_vec[i]);
	for (; i < 8; i++)
		spm_w(SPM_PCM_EVENT_VECTOR(i), 0);

	/* deep idle level 1 (AXI on 26 MHz) */
	spm_w(SPM_APMCU_PWRCTL, BIT(7));
	spm_w(SPM_AP_STANBY_CON, 0x2 << 19 | BIT(4));	/* CONN, reduce AND */
	for (i = 0; i < 4; i++)
		spm_w(SPM_CORE_WFI_SEL(i), 1);

	spm_w(SPM_PCM_TIMER_VAL, PCM_TIMER_MAX);
	spm_w(SPM_PCM_CON1, (spm_r(SPM_PCM_CON1) | SPM_KEY) &
	      ~CON1_PCM_TIMER_EN);
	/* through the TEE the CONN wake fires at once, as in suspend */
	spm_w(SPM_SLEEP_WAKEUP_EVENT_MASK, ~(WAKE_SRC_ULTRA_DP & ~WAKE_SRC_CONN));
	spm_w(SPM_SLEEP_ISR_MASK,
	      (spm_r(SPM_SLEEP_ISR_MASK) & ISR_TWAM) | ISRM_PCM_IRQ_AUX);

	/* CPU powered down (unless pdn_keep_power), INFRA/DDRPHY kept */
	clk = spm_r(SPM_CLK_CON) & ~(CC_DISABLE_DORM_PWR | CC_DISABLE_INFRA_PWR);
	if (pdn_keep_power)
		clk |= CC_DISABLE_DORM_PWR;
	spm_w(SPM_CLK_CON, clk | CC_DISABLE_INFRA_PWR | CC_LOCK_INFRA_DCM);
	spm_w(SPM_PCM_MAS_PAUSE_MASK, 0xffffffff);
	spm_w(SPM_PCM_PWR_IO_EN, PCM_PWRIO_EN_R0 | PCM_PWRIO_EN_R7);
	spm_w(SPM_CLK_CON, spm_r(SPM_CLK_CON) | CC_SRCLKENA_MASK);
	con0 = spm_r(SPM_PCM_CON0) & ~(CON0_IM_KICK | CON0_PCM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY | CON0_PCM_KICK);
	spm_w(SPM_PCM_CON0, con0 | SPM_KEY);
	crumb(CRUMB_SPM);

	lp_audio.ops->set_mode(lp_audio.data, true);
	crumb(CRUMB_CM4_TOLD);

	wdt_sleep(wdt_guard);
	crumb(CRUMB_SUSPEND);
	dsb();
	t0 = ktime_get_mono_fast_ns();
	c0 = __arch_counter_get_cntpct();
	ct_cpuidle_enter();
	pdn_mode = MT8590_DORMANT_MODE;
	ret = cpu_suspend((unsigned long)dormant, mt8590_cpu_pdn_finish);
	pdn_mode = MT8590_SHUTDOWN_MODE;
	off = !ret;
	if (off)
		mt8590_errata_802022();
	ct_cpuidle_exit();
	if (crumbs) {
		writel(spm_r(SPM_PWR_STATUS), &crumbs->exit_pwr);
		writel(spm_r(SPM_PCM_REG9_DATA), &crumbs->exit_wake);
		crumb(CRUMB_BACK);
	}
	wdt_wake();

	/*
	 * No timer can wake the A7s in here, the watchdog's neither: a deep
	 * idle the CM4 or a key ends only after a long while is not a lockup.
	 */
	touch_softlockup_watchdog();

	t0 = ktime_get_mono_fast_ns() - t0;
	ulp_gpt_ns += t0;
	ulp_cnt_ns += div_u64((__arch_counter_get_cntpct() - c0) * 1000,
			      arch_timer_get_rate() / 1000000);
	t0 = div_u64(t0, NSEC_PER_MSEC);
	if (t0 > 2000 && !ulp_long_n++) {
		ulp_long[0] = t0;
		ulp_long[1] = src_req;
		ulp_long[2] = spm_r(SPM_PCM_SRC_REQ);
		ulp_long[3] = spm_r(SPM_PWR_STATUS);
		ulp_long[4] = spm_r(SPM_PWR_STATUS_S);
		ulp_long[5] = spm_r(SPM_PCM_REG13_DATA);
		ulp_long[6] = spm_r(SPM_PCM_EVENT_REG_STA);
		ulp_long[7] = spm_r(SPM_PCM_REG_DATA_INI);
		ulp_long[8] = spm_r(SPM_PCM_REG9_DATA);
		ulp_long[9] = readl(cmsys + CMSYS_DPIDLE_FLAG);
		if (lp_audio.ops->debug)
			lp_audio.ops->debug(lp_audio.data, &ulp_long[10]);
	}

	/*
	 * The microcode raises CMSYS_DPIDLE_FLAG on its way down and lowers
	 * it on its way back up, but not on every path: woken early (a key
	 * pressed as the A7s went) it can leave it up. The CM4 then waits in
	 * every register access, its copy stops and the AFE plays its SRAM
	 * over and over, until a later deep idle goes all the way through.
	 * The SPM is done by now (cpu_suspend waits for it), so lower it.
	 */
	if (readl(cmsys + CMSYS_DPIDLE_FLAG)) {
		ulp_flag_left++;
		writel(0, cmsys + CMSYS_DPIDLE_FLAG);
	}

	lp_audio.ops->set_mode(lp_audio.data, false);
	crumb(CRUMB_CM4_BACK);

	ulp_last_wake = spm_r(SPM_PCM_REG9_DATA);
	/* the cable is back: USB is in use again */
	if (ulp_last_wake & (WAKE_SRC_USB_CD | WAKE_SRC_USB_PDN))
		ulp_skip_usb = false;

	spm_w(SPM_POWER_ON_VAL1, spm_r(SPM_POWER_ON_VAL1) & ~R7_UART_CLK_OFF_REQ);
	spm_w(SPM_CLK_CON, spm_r(SPM_CLK_CON) & ~CC_SRCLKENA_MASK);
	spm_w(SPM_PCM_PWR_IO_EN, 0);
	spm_w(SPM_CLK_CON, spm_r(SPM_CLK_CON) & ~CC_LOCK_INFRA_DCM);
	spm_w(SPM_PCM_CON1, SPM_KEY | (spm_r(SPM_PCM_CON1) & ~CON1_PCM_TIMER_EN));
	spm_w(SPM_SLEEP_CPU_WAKEUP_EVENT, 0);
	spm_w(SPM_SLEEP_WAKEUP_EVENT_MASK, ~WAKE_SRC_THERM);
	spm_w(SPM_SLEEP_ISR_MASK, spm_r(SPM_SLEEP_ISR_MASK) | ISRM_ALL_EXC_TWAM);
	spm_w(SPM_SLEEP_ISR_STATUS, ISR_PCM_RETURN);
	spm_w(SPM_PCM_SW_INT_CLEAR, BIT(0));
	/* ours back; SRC_REQ[0] stays as the CM4 has it now */
	spm_w(SPM_PCM_SRC_REQ, (spm_r(SPM_PCM_SRC_REQ) & BIT(0)) |
	      (src_req & ~BIT(0)));
	mt8590_ulp_restore_clocks();
	if (dcm)
		mt8590_dcm_cpu();
	mt8590_ulp_unmask_gic();
	crumb(CRUMB_RESTORED);
	spin_unlock(&spm_lock);

	cpu_cluster_pm_exit();
	cpu_pm_exit();
	crumb(CRUMB_DONE);

	ulp_entries++;
	if (off)
		ulp_cpu_off++;
	return true;
}

static int mt8590_ulp_idle_enter(struct cpuidle_device *dev,
				 struct cpuidle_driver *drv, int index)
{
	if (mt8590_ulp_can_enter() && mt8590_ultra_dpidle())
		return index;

	if (ulp && READ_ONCE(lp_audio.playing))
		ulp_blocked++;
	/* the next state down; this state keeps RCU going itself */
	ct_cpuidle_enter();
	index = mt8590_slow_idle_enter(dev, drv, index - 1);
	ct_cpuidle_exit();
	return index;
}

static const struct platform_suspend_ops mt8590_pm_ops = {
	.valid = suspend_valid_only_mem,
	.enter = mt8590_pm_enter,
};

static u64 notrace mt8590_read_cntpct(void)
{
	return __arch_counter_get_cntpct();
}

/*
 * The clocksource is the GPT (bootargs: CPU1's virtual counter is offset
 * from CPU0's), and so was sched_clock, but its 32 bits wrap after 330 s
 * at 13 MHz: sched_clock keeps up by a timer every 165 s, and no timer
 * wakes the A7s from deep idle. One that the CM4 ended only after minutes
 * (a key did) sent sched_clock back by 100 s and the soft lockup check
 * panicked. The physical arch counter is common to the CPUs and 56 bits
 * wide: use that.
 */
static void __init mt8590_sched_clock_init(void)
{
	unsigned long rate = arch_timer_get_rate();

	if (rate)
		sched_clock_register(mt8590_read_cntpct, 56, rate);
}

static int __init mt8590_pm_init(void)
{
	struct device_node *np;
	int irq, ret;

	np = of_find_compatible_node(NULL, NULL, "mediatek,mt8590-spm");
	if (!np)
		return 0;
	spm = of_iomap(np, 0);
	irq = irq_of_parse_and_map(np, 0);
	of_node_put(np);
	if (!spm || !irq) {
		pr_err("mt8590-pm: no SPM registers or interrupt\n");
		return -ENODEV;
	}
	mt8590_sched_clock_init();
	mt8590_crumbs_init();

	wdt = ioremap(TOPRGU_BASE, 0x100);
	topck = ioremap(TOPCKGEN_BASE, 0x300);
	cmsys = ioremap(CMSYS_BASE, 0x100);
	gicd = ioremap(GICD_BASE, 0x1000);
	apmixed = ioremap(APMIXED_BASE, 0x400);
	infracfg = ioremap(INFRACFG_AO_BASE, 0x100);
	pericfg = ioremap(PERICFG_BASE, 0x100);
	mcusys = ioremap(MCUSYS_CFG_BASE, 0x9000);
	if (dcm && infracfg && pericfg && mcusys) {
		mt8590_dcm_init();
		pr_info("mt8590-pm: DCM on\n");
		if (IS_ENABLED(CONFIG_CPU_IDLE) && topck &&
		    cpuidle_register(&mt8590_idle_driver, NULL))
			pr_warn("mt8590-pm: no slow idle\n");
	}
	spm_init();
	ret = request_irq(irq, spm_irq, IRQF_NO_SUSPEND, "mt8590-spm", NULL);
	if (ret)
		return ret;

	suspend_set_ops(&mt8590_pm_ops);
	pr_info("mt8590-pm: suspend to RAM through the SPM\n");

	return 0;
}
late_initcall(mt8590_pm_init);
