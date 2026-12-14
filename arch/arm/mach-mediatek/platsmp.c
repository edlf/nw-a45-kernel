// SPDX-License-Identifier: GPL-2.0-only
/*
 * arch/arm/mach-mediatek/platsmp.c
 *
 * Copyright (c) 2014 Mediatek Inc.
 * Author: Shunli Wang <shunli.wang@mediatek.com>
 *         Yingjoe Chen <yingjoe.chen@mediatek.com>
 */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/memblock.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/string.h>
#include <linux/threads.h>
#include "mediatek.h"
#include <asm/cacheflush.h>
#include <asm/cp15.h>
#include <asm/smp_plat.h>

#define MTK_MAX_CPU		8
#define MTK_SMP_REG_SIZE	0x1000

struct mtk_smp_boot_info {
	unsigned long smp_base;
	unsigned int jump_reg;
	unsigned int core_keys[MTK_MAX_CPU - 1];
	unsigned int core_regs[MTK_MAX_CPU - 1];
};

static const struct mtk_smp_boot_info mtk_mt8135_tz_boot = {
	0x80002000, 0x3fc,
	{ 0x534c4131, 0x4c415332, 0x41534c33 },
	{ 0x3f8, 0x3f8, 0x3f8 },
};

static const struct mtk_smp_boot_info mtk_mt6572_boot = {
	0x10001400, 0x08,
	{ 0x534c4131 },
	{ 0x0c },
};

static const struct mtk_smp_boot_info mtk_mt6589_boot = {
	0x10002000, 0x34,
	{ 0x534c4131, 0x4c415332, 0x41534c33 },
	{ 0x38, 0x3c, 0x40 },
};

static const struct mtk_smp_boot_info mtk_mt7623_boot = {
	0x10202000, 0x34,
	{ 0x534c4131, 0x4c415332, 0x41534c33 },
	{ 0x38, 0x3c, 0x40 },
};

static const struct of_device_id mtk_tz_smp_boot_infos[] __initconst = {
	{ .compatible   = "mediatek,mt8135", .data = &mtk_mt8135_tz_boot },
	{ .compatible   = "mediatek,mt8127", .data = &mtk_mt8135_tz_boot },
	{ .compatible   = "mediatek,mt2701", .data = &mtk_mt8135_tz_boot },
	{ .compatible   = "mediatek,mt8590", .data = &mtk_mt8135_tz_boot },
	{},
};

static const struct of_device_id mtk_smp_boot_infos[] __initconst = {
	{ .compatible   = "mediatek,mt6572", .data = &mtk_mt6572_boot },
	{ .compatible   = "mediatek,mt6582", .data = &mtk_mt7623_boot },
	{ .compatible   = "mediatek,mt6589", .data = &mtk_mt6589_boot },
	{ .compatible   = "mediatek,mt7623", .data = &mtk_mt7623_boot },
	{ .compatible   = "mediatek,mt7629", .data = &mtk_mt7623_boot },
	{},
};

static void __iomem *mtk_smp_base;
static const struct mtk_smp_boot_info *mtk_smp_info;

#ifdef CONFIG_HOTPLUG_CPU
/*
 * CPU hotplug on MT2701/MT8590 behind the vendor's secure monitor: the
 * dying core parks itself in WFI with its caches flushed, and the boot
 * CPU then switches its power off through the SPM, as the vendor kernel
 * does (spm_mtcmos_ctrl_cpu1). Powered on again, the core starts in the
 * secure monitor, which releases it through the same mailbox as at boot.
 */
#define SPM_POWERON_CONFIG_SET	0x000
#define  SPM_REGWR_EN		(0xb16 << 16 | BIT(0))
#define SPM_FC_PWR_CON(cpu)	(0x218 + 4 * ((cpu) - 1))
#define  PWR_RST_B		BIT(0)
#define  PWR_ISO		BIT(1)
#define  PWR_ON			BIT(2)
#define  PWR_ON_S		BIT(3)
#define  PWR_CLK_DIS		BIT(4)
#define  SRAM_CKISO		BIT(5)
#define  SRAM_ISOINT_B		BIT(6)
#define SPM_CPU_FC_L1_PDN(cpu)	(0x264 + 8 * ((cpu) - 1))
#define  L1_PDN			BIT(0)
#define  L1_PDN_ACK		BIT(8)
#define SPM_PWR_STATUS		0x60c
#define SPM_PWR_STATUS_S	0x610
#define  PWR_STA_FC(cpu)	BIT(12 - (cpu))	/* CPU1: 11 ... CPU3: 9 */
#define SPM_SLEEP_TIMER_STA	0x720
#define  APMCU_SLEEP(cpu)	BIT(15 + (cpu))

#define MTK_SMP_JUMP_ALT	0x3f4	/* the vendor's NS_SLAVE_BOOT_ADDR */

static void __iomem *mtk_spm_base;
static DEFINE_SPINLOCK(mtk_spm_lock);

static void mtk_spm_rmw(unsigned int reg, u32 clr, u32 set)
{
	writel((readl(mtk_spm_base + reg) & ~clr) | set, mtk_spm_base + reg);
}

static bool mtk_cpu_powered(unsigned int cpu)
{
	return readl(mtk_spm_base + SPM_PWR_STATUS) & PWR_STA_FC(cpu) &&
	       readl(mtk_spm_base + SPM_PWR_STATUS_S) & PWR_STA_FC(cpu);
}

static int mtk_cpu_power(unsigned int cpu, bool on)
{
	unsigned int con = SPM_FC_PWR_CON(cpu), l1 = SPM_CPU_FC_L1_PDN(cpu);
	unsigned long flags;
	u32 val;
	int ret;

	spin_lock_irqsave(&mtk_spm_lock, flags);
	writel(SPM_REGWR_EN, mtk_spm_base + SPM_POWERON_CONFIG_SET);
	if (!on) {
		mtk_spm_rmw(con, 0, SRAM_CKISO);
		mtk_spm_rmw(con, SRAM_ISOINT_B, 0);
		mtk_spm_rmw(l1, 0, L1_PDN);
		ret = readl_poll_timeout_atomic(mtk_spm_base + l1, val,
						val & L1_PDN_ACK, 1, 1000);
		if (ret)
			goto out;
		mtk_spm_rmw(con, 0, PWR_ISO);
		mtk_spm_rmw(con, PWR_RST_B, PWR_CLK_DIS);
		mtk_spm_rmw(con, PWR_ON, 0);
		mtk_spm_rmw(con, PWR_ON_S, 0);
		ret = readx_poll_timeout_atomic(mtk_cpu_powered, cpu, val,
						!val, 1, 1000);
	} else {
		mtk_spm_rmw(con, 0, PWR_ON);
		udelay(1);
		mtk_spm_rmw(con, 0, PWR_ON_S);
		ret = readx_poll_timeout_atomic(mtk_cpu_powered, cpu, val,
						val, 1, 1000);
		if (ret)
			goto out;
		mtk_spm_rmw(con, PWR_CLK_DIS, 0);
		mtk_spm_rmw(l1, L1_PDN, 0);
		ret = readl_poll_timeout_atomic(mtk_spm_base + l1, val,
						!(val & L1_PDN_ACK), 1, 1000);
		if (ret)
			goto out;
		mtk_spm_rmw(con, 0, SRAM_ISOINT_B);
		mtk_spm_rmw(con, SRAM_CKISO, 0);
		mtk_spm_rmw(con, PWR_ISO, 0);
		mtk_spm_rmw(con, 0, PWR_RST_B);
	}
out:
	spin_unlock_irqrestore(&mtk_spm_lock, flags);
	return ret;
}

static bool mtk_cpu_can_disable(unsigned int cpu)
{
	return cpu != 0 && mtk_spm_base;
}

static void mtk_cpu_die(unsigned int cpu)
{
	/* out of coherency with clean caches; the boot CPU powers us off */
	v7_exit_coherency_flush(louis);
	for (;;)
		wfi();
}

static int mtk_cpu_kill(unsigned int cpu)
{
	u32 val;
	int ret;

	/* wait for the core to reach WFI in mtk_cpu_die() */
	ret = readl_poll_timeout(mtk_spm_base + SPM_SLEEP_TIMER_STA, val,
				 val & APMCU_SLEEP(cpu), 10, 100000);
	if (!ret)
		ret = mtk_cpu_power(cpu, false);
	if (ret) {
		pr_err("CPU%u: power off failed (%d)\n", cpu, ret);
		return 0;
	}

	return 1;
}

/*
 * The TEE sends a core it brings out of reset, CPU0 woken from a power-down
 * among them, to this address.
 */
void mtk_smp_set_resume_addr(phys_addr_t pa)
{
	if (mtk_smp_base)
		writel(pa, mtk_smp_base + MTK_SMP_JUMP_ALT);
}

/* where a core powered on only to be powered off again waits: WFI, for good */
static void __naked mtk_cpu_park(void)
{
	asm volatile("1:	dsb\n"
		     "	wfi\n"
		     "	b	1b");
}

/*
 * Power a core on and, once it waits in WFI, off again: the vendor's
 * workaround for Cortex-A7 erratum 802022, after the cluster was powered
 * down. The TEE is told to park the core; should it send it to the
 * mailbox instead, the mailbox leads to a WFI loop too.
 */
int mtk_cpu_power_cycle(unsigned int cpu)
{
	u32 val;
	int ret;

	if (!mtk_spm_base || mtk_cpu_powered(cpu))
		return -EBUSY;

	mtk_smp_set_resume_addr(__pa_symbol(mtk_cpu_park));
	ret = mtk_cpu_power(cpu, true);
	if (!ret)
		ret = readl_poll_timeout_atomic(mtk_spm_base + SPM_SLEEP_TIMER_STA,
						val, val & APMCU_SLEEP(cpu),
						10, 100000);
	/* off even if it never reached WFI: Linux does not know it */
	if (mtk_cpu_power(cpu, false) && !ret)
		ret = -EIO;
	return ret;
}

static int mtk_cpu_wake(unsigned int cpu)
{
	if (!mtk_spm_base || mtk_cpu_powered(cpu))
		return 0;

	writel_relaxed(__pa_symbol(secondary_startup_arm),
		       mtk_smp_base + MTK_SMP_JUMP_ALT);
	return mtk_cpu_power(cpu, true);
}

#define MTK_SPM_MAX_CPUS	4

static void __init mtk_hotplug_init(unsigned int ncpus)
{
	struct device_node *np;
	unsigned int cpu;

	if (ncpus > MTK_SPM_MAX_CPUS)
		return;
	np = of_find_compatible_node(NULL, NULL, "mediatek,mt8590-scpsys");
	if (!np)
		return;
	mtk_spm_base = of_iomap(np, 0);
	of_node_put(np);
	if (!mtk_spm_base)
		return;

	/*
	 * The cluster has power domains for four cores; switch off those of
	 * the cores this SoC does not use, as the vendor kernel does: they
	 * stay on otherwise, and the SPM will not sleep with them on.
	 */
	for (cpu = ncpus; cpu < MTK_SPM_MAX_CPUS; cpu++)
		if (mtk_cpu_powered(cpu) && mtk_cpu_power(cpu, false))
			pr_warn("CPU%u: cannot switch off the unused core\n", cpu);
}
#else
static inline int mtk_cpu_wake(unsigned int cpu) { return 0; }
static inline void mtk_hotplug_init(unsigned int max_cpus) { }
#endif

static int mtk_boot_secondary(unsigned int cpu, struct task_struct *idle)
{
	if (!mtk_smp_base)
		return -EINVAL;

	if (!mtk_smp_info->core_keys[cpu-1])
		return -EINVAL;

	if (mtk_cpu_wake(cpu))
		return -EIO;

	writel_relaxed(mtk_smp_info->core_keys[cpu-1],
		mtk_smp_base + mtk_smp_info->core_regs[cpu-1]);

	arch_send_wakeup_ipi_mask(cpumask_of(cpu));

	return 0;
}

static void __init __mtk_smp_prepare_cpus(unsigned int max_cpus, int trustzone)
{
	int i, num;
	const struct of_device_id *infos;

	if (trustzone) {
		num = ARRAY_SIZE(mtk_tz_smp_boot_infos);
		infos = mtk_tz_smp_boot_infos;
	} else {
		num = ARRAY_SIZE(mtk_smp_boot_infos);
		infos = mtk_smp_boot_infos;
	}

	/* Find smp boot info for this SoC */
	for (i = 0; i < num; i++) {
		if (of_machine_is_compatible(infos[i].compatible)) {
			mtk_smp_info = infos[i].data;
			break;
		}
	}

	if (!mtk_smp_info) {
		pr_err("%s: Device is not supported\n", __func__);
		return;
	}

	if (trustzone) {
		/* smp_base(trustzone-bootinfo) is reserved by device tree */
		mtk_smp_base = phys_to_virt(mtk_smp_info->smp_base);
	} else {
		mtk_smp_base = ioremap(mtk_smp_info->smp_base, MTK_SMP_REG_SIZE);
		if (!mtk_smp_base) {
			pr_err("%s: Can't remap %lx\n", __func__,
				mtk_smp_info->smp_base);
			return;
		}
	}

	/*
	 * write the address of slave startup address into the system-wide
	 * jump register
	 */
	writel_relaxed(__pa_symbol(secondary_startup_arm),
			mtk_smp_base + mtk_smp_info->jump_reg);
}

static void __init mtk_tz_smp_prepare_cpus(unsigned int max_cpus)
{
	__mtk_smp_prepare_cpus(max_cpus, 1);
	if (mtk_smp_info && of_machine_is_compatible("mediatek,mt8590"))
		mtk_hotplug_init(num_possible_cpus());
}

static void __init mtk_smp_prepare_cpus(unsigned int max_cpus)
{
	__mtk_smp_prepare_cpus(max_cpus, 0);
}

static const struct smp_operations mt81xx_tz_smp_ops __initconst = {
	.smp_prepare_cpus = mtk_tz_smp_prepare_cpus,
	.smp_boot_secondary = mtk_boot_secondary,
#ifdef CONFIG_HOTPLUG_CPU
	.cpu_can_disable = mtk_cpu_can_disable,
	.cpu_die = mtk_cpu_die,
	.cpu_kill = mtk_cpu_kill,
#endif
};
CPU_METHOD_OF_DECLARE(mt81xx_tz_smp, "mediatek,mt81xx-tz-smp", &mt81xx_tz_smp_ops);

static const struct smp_operations mt6589_smp_ops __initconst = {
	.smp_prepare_cpus = mtk_smp_prepare_cpus,
	.smp_boot_secondary = mtk_boot_secondary,
};
CPU_METHOD_OF_DECLARE(mt6589_smp, "mediatek,mt6589-smp", &mt6589_smp_ops);
