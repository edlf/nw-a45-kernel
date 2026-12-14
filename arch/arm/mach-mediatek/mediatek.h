/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __MACH_MEDIATEK_H
#define __MACH_MEDIATEK_H

#include <linux/types.h>

void mtk_smp_set_resume_addr(phys_addr_t pa);
int mtk_cpu_power_cycle(unsigned int cpu);
void mt8590_pm_set_tee(int (*dormant)(int mode), int (*errata_wake)(int on));

#endif
