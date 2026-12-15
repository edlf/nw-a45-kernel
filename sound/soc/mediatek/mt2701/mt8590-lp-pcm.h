/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _MT8590_LP_PCM_H_
#define _MT8590_LP_PCM_H_

#include <linux/types.h>

struct mtk_base_afe;
struct platform_driver;

extern struct platform_driver mt8590_lp_pcm_driver;

int mt8590_lp_probe(struct mtk_base_afe *afe);
u32 mt8590_lp_asys_irqs(struct mtk_base_afe *afe);
bool mt8590_lp_busy(struct mtk_base_afe *afe);
void mt8590_lp_suspend(struct mtk_base_afe *afe);
void mt8590_lp_resume(struct mtk_base_afe *afe);

#endif
