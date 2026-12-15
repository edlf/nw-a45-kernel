// SPDX-License-Identifier: GPL-2.0
/*
 * MT8590 low-power playback: the SoC's Cortex-M4 (CM4) plays a ring in DRAM.
 *
 * The CM4 firmware is put in its code SRAM by the boot loader (the "cm4"
 * partition on the Sony NW-A40/A50 Walkman). Given a ring in DRAM, it copies
 * it chunk by chunk into the AFE's internal SRAM and runs the DL1 memory
 * interface from there, with an ASYS IRQ of its own. Everything after DL1 --
 * the interconnect, the I2S, the codec -- stays with the usual back end, so
 * this is a front end like DL1, routed the same way.
 *
 * What it is for: with a deep enough ring the Cortex-A7 cores can be
 * powered off for seconds at a time while the CM4 keeps the music going
 * (MediaTek's "ultra deep idle"); this file only does the playback.
 *
 * The protocol is Sony's mt8590-lp-audio (MediaTek, GPL), the layout is the
 * one their firmware was built for (CONFIG_MTK_CM4_USE_HIGH_FREQ_ASRC=y,
 * CONFIG_MTK_CM4_WAIT_SPM_FEATURE=n).
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/math64.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/slab.h>
#include <linux/soc/mediatek/mt8590-pm.h>
#include <linux/vmalloc.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>

#include "mt2701-afe-common.h"
#include "mt2701-reg.h"
#include "mt8590-lp-pcm.h"

/* CMSYS */
#define CMSYS_REG00		0x00	/* bit 0: CPU out of reset */
#define CMSYS_REG02		0x08	/* bit 0: CPU clock */
#define CMSYS_SOFT_IRQ		0x10	/* bit 2: 0 raises soft0 at the CM4, it sets it back */
#define CMSYS_SOFT0		BIT(2)

#define CM4_CODE_SIZE		0x30000
#define AFE_SRAM_SIZE		0x20000

/* struct lp_info, in the shared ("bitstream") SRAM */
#define LP_CMD			0x00
#define LP_MODE_REGION		0x04	/* turn, interested[2] */
#define LP_MODE			0x10
#define LP_BUF_BASE		0x14
#define LP_BUF_SIZE		0x18
#define LP_BUF_HW_POINTER	0x1c
#define LP_BUF_APPL_OFS		0x20
#define LP_BUF_APPL_AT_END	0x24
#define LP_BUF_APPL_REGION	0x28	/* turn, interested[2] */
#define LP_RATE			0x34
#define LP_CHANNELS		0x38
#define LP_BITWIDTH		0x3c
#define LP_I2S_ID		0x40
#define LP_CM4_STATE		0x44
#define LP_DRAINING		0x48
#define LP_IRQ_ID		0x4c
#define LP_SLAVE_CLOCK		0x50
#define LP_UNIVPLL_KEEP		0x54
#define LP_INFO_SIZE		0x58

#define LP_MODE_NORMAL		0
#define LP_MODE_LOWPOWER	1

#define LP_CMD_NONE		0
#define LP_CMD_PLAYBACK_START	1
#define LP_CMD_PLAYBACK_STOP	2

#define LP_CPU_AP		0
#define LP_CPU_CM4		1

/*
 * The ASYS IRQ the CM4 runs DL1 on, and its number in the firmware's
 * numbering (8 AFE IRQs first). This driver's memifs use ASYS IRQ1-3.
 */
#define LP_ASYS_IRQ		3	/* ASYS_IRQ4 */
#define LP_FW_IRQ_ID		(8 + LP_ASYS_IRQ)

/* the AFE IRQ1 counter: a tick every period, to move the pointer on */
#define AFE_IRQ_MCU_CON		0x03a0
#define AFE_IRQ_MCU_STATUS	0x03a4
#define AFE_IRQ_MCU_CLR		0x03a8
#define AFE_IRQ_MCU_CNT1	0x03ac
#define AFE_IRQ1_ON		BIT(0)
#define AFE_IRQ1_FS		GENMASK(7, 4)

#define LP_BUFFER_BYTES		(2 * 1024 * 1024)

struct mt8590_lp {
	struct mtk_base_afe *afe;
	void __iomem *cmsys;
	void __iomem *code;
	void __iomem *info;
	void __iomem *sram;
	void *code_backup;
	struct clk *cm4_ck;
	struct clk *apdma_ck;
	struct clk *intbus_ck, *clk26m, *intbus_parent;
	u32 asm_con1, top_con3;
	struct snd_pcm_substream *substream;
	struct platform_device *pdev;	/* the component's device */
	spinlock_t lock;
	u32 base;
	u32 hw_offset;
	bool running;
	/* how far the CM4 has copied into the AFE SRAM since the start */
	u32 buf_bytes, copy_last;
	u64 copy_total;
};

static u32 lp_rd(struct mt8590_lp *lp, u32 ofs)
{
	return readl(lp->info + ofs);
}

static void lp_wr(struct mt8590_lp *lp, u32 ofs, u32 val)
{
	writel(val, lp->info + ofs);
}

/* Peterson's lock, as the firmware takes it: "turn == me" means I wait */
static void lp_enter_region(struct mt8590_lp *lp, u32 region)
{
	u32 v;

	lp_wr(lp, region + 4 + 4 * LP_CPU_AP, 1);
	lp_wr(lp, region, LP_CPU_AP);
	if (readl_poll_timeout_atomic(lp->info + region, v,
				      v != LP_CPU_AP ||
				      !lp_rd(lp, region + 4 + 4 * LP_CPU_CM4),
				      1, 10000))
		dev_warn_ratelimited(lp->afe->dev, "CM4 holds the region\n");
}

static void lp_leave_region(struct mt8590_lp *lp, u32 region)
{
	lp_wr(lp, region + 4 + 4 * LP_CPU_AP, 0);
}

/* the vendor's lp_switch_mode(): the A7s are going off, or are back */
static void mt8590_lp_set_mode(void *data, bool low_power)
{
	struct mt8590_lp *lp = data;

	lp_enter_region(lp, LP_MODE_REGION);
	lp_wr(lp, LP_MODE, low_power ? LP_MODE_LOWPOWER : LP_MODE_NORMAL);
	lp_leave_region(lp, LP_MODE_REGION);
}

static int lp_cmd(struct mt8590_lp *lp, u32 cmd)
{
	u32 v;
	int ret;

	ret = readl_poll_timeout_atomic(lp->info + LP_CMD, v,
			v == LP_CMD_NONE &&
			(readl(lp->cmsys + CMSYS_SOFT_IRQ) & CMSYS_SOFT0),
			10, 100000);
	if (ret) {
		dev_err(lp->afe->dev, "CM4 not ready for command %u\n", cmd);
		return ret;
	}
	lp_wr(lp, LP_CMD, cmd);
	writel(readl(lp->cmsys + CMSYS_SOFT_IRQ) & ~CMSYS_SOFT0,
	       lp->cmsys + CMSYS_SOFT_IRQ);
	ret = readl_poll_timeout_atomic(lp->info + LP_CMD, v,
					v == LP_CMD_NONE, 10, 100000);
	if (ret)
		dev_err(lp->afe->dev, "CM4 did not take command %u\n", cmd);
	return ret;
}

static void lp_cm4_start(struct mt8590_lp *lp)
{
	writel(readl(lp->cmsys + CMSYS_REG00) & ~BIT(0), lp->cmsys + CMSYS_REG00);
	writel(readl(lp->cmsys + CMSYS_REG02) & ~BIT(0), lp->cmsys + CMSYS_REG02);
	writel(readl(lp->cmsys + CMSYS_REG02) | BIT(0), lp->cmsys + CMSYS_REG02);
	writel(readl(lp->cmsys + CMSYS_REG00) | BIT(0), lp->cmsys + CMSYS_REG00);
}

static void lp_cm4_stop(struct mt8590_lp *lp)
{
	writel(readl(lp->cmsys + CMSYS_REG00) & ~BIT(0), lp->cmsys + CMSYS_REG00);
	writel(readl(lp->cmsys + CMSYS_REG02) & ~BIT(0), lp->cmsys + CMSYS_REG02);
}

u32 mt8590_lp_asys_irqs(struct mtk_base_afe *afe)
{
	struct mt2701_afe_private *priv = afe->platform_priv;

	return priv->lp && priv->lp->substream ? BIT(LP_ASYS_IRQ) : 0;
}

bool mt8590_lp_busy(struct mtk_base_afe *afe)
{
	struct mt2701_afe_private *priv = afe->platform_priv;

	return priv->lp && priv->lp->substream;
}

/* DL1's end, where the CM4 plays from: the AFE SRAM */
#define LP_AFE_DL1_END		0x1248

/* with lp->lock: count what the CM4 copied since the last look */
static void lp_track_copy(struct mt8590_lp *lp, u32 offset)
{
	if (offset >= lp->buf_bytes)
		return;
	lp->copy_total += offset >= lp->copy_last ?
			  offset - lp->copy_last :
			  offset + lp->buf_bytes - lp->copy_last;
	lp->copy_last = offset;
}

static irqreturn_t mt8590_lp_afe_isr(int irq, void *dev)
{
	struct mt8590_lp *lp = dev;
	struct snd_pcm_substream *substream = NULL;
	u32 status, offset;

	regmap_read(lp->afe->regmap, AFE_IRQ_MCU_STATUS, &status);
	if (!(status & AFE_IRQ1_ON))
		return IRQ_NONE;
	/* only IRQ1: whatever else is there is the CM4's */
	regmap_write(lp->afe->regmap, AFE_IRQ_MCU_CLR, AFE_IRQ1_ON);

	spin_lock(&lp->lock);
	if (lp->running) {
		offset = lp_rd(lp, LP_BUF_HW_POINTER) - lp->base;
		lp_track_copy(lp, offset);
		if (offset != lp->hw_offset) {
			lp->hw_offset = offset;
			substream = lp->substream;
		}
		lp_wr(lp, LP_DRAINING,
		      substream && substream->runtime->state ==
				SNDRV_PCM_STATE_DRAINING);
	}
	spin_unlock(&lp->lock);

	if (substream)
		snd_pcm_period_elapsed(substream);
	return IRQ_HANDLED;
}

static const struct snd_pcm_hardware mt8590_lp_hardware = {
	.info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID,
	.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S32_LE,
	.rates = SNDRV_PCM_RATE_8000_192000,
	.rate_min = 8000,
	.rate_max = 192000,
	.channels_min = 1,
	.channels_max = 2,
	.period_bytes_min = 3072,
	/* the AFE IRQ1 counter is 18 bits of frames */
	.period_bytes_max = 256 * 1024,
	.periods_min = 2,
	.periods_max = 1024,
	.buffer_bytes_max = LP_BUFFER_BYTES,
};

static struct mt8590_lp *lp_of(struct snd_soc_component *component)
{
	struct mtk_base_afe *afe = snd_soc_component_get_drvdata(component);
	struct mt2701_afe_private *priv = afe->platform_priv;

	return priv->lp;
}

static int mt8590_lp_open(struct snd_soc_component *component,
			  struct snd_pcm_substream *substream)
{
	struct mt8590_lp *lp = lp_of(component);
	struct mtk_base_afe *afe = lp->afe;
	struct snd_pcm_substream *dl1 = afe->memif[MT2701_MEMIF_DL1].substream;
	int ret;

	/* DL1's memif keeps its last substream: open means it has a runtime */
	if (lp->substream || (dl1 && dl1->runtime))
		return -EBUSY;

	ret = pm_runtime_resume_and_get(afe->dev);
	if (ret)
		return ret;
	ret = clk_prepare_enable(lp->apdma_ck);
	if (ret) {
		pm_runtime_put(afe->dev);
		return ret;
	}

	snd_soc_set_runtime_hwparams(substream, &mt8590_lp_hardware);
	ret = snd_pcm_hw_constraint_integer(substream->runtime,
					    SNDRV_PCM_HW_PARAM_PERIODS);
	if (ret < 0) {
		clk_disable_unprepare(lp->apdma_ck);
		pm_runtime_put(afe->dev);
		return ret;
	}

	/*
	 * As the vendor's afe_power_mode(LOW_POWER_MODE) and its
	 * afe_i2s_out_asrc_clock_sel(I2S1, A1SYS): the main and universal
	 * PLLs stop while the A7s are off, so the AFE's bus goes on the
	 * crystal and I2S-out 1's ASRC on the audio PLL's A1SYS
	 */
	lp->intbus_parent = clk_get_parent(lp->intbus_ck);
	ret = clk_set_parent(lp->intbus_ck, lp->clk26m);
	if (ret)
		dev_warn(afe->dev, "AFE bus not on the crystal: %d\n", ret);
	regmap_read(afe->regmap, PWR1_ASM_CON1, &lp->asm_con1);
	regmap_read(afe->regmap, AUDIO_TOP_CON3, &lp->top_con3);
	regmap_update_bits(afe->regmap, AUDIO_TOP_CON3, BIT(21) | BIT(20), BIT(20));
	regmap_update_bits(afe->regmap, PWR1_ASM_CON1, 0x3 << 6, 0);

	lp->substream = substream;
	return 0;
}

static int mt8590_lp_close(struct snd_soc_component *component,
			   struct snd_pcm_substream *substream)
{
	struct mt8590_lp *lp = lp_of(component);

	struct mtk_base_afe *afe = lp->afe;

	regmap_update_bits(afe->regmap, PWR1_ASM_CON1, 0x3 << 6,
			   lp->asm_con1 & (0x3 << 6));
	regmap_update_bits(afe->regmap, AUDIO_TOP_CON3, BIT(21) | BIT(20),
			   lp->top_con3 & (BIT(21) | BIT(20)));
	if (lp->intbus_parent)
		clk_set_parent(lp->intbus_ck, lp->intbus_parent);

	lp->substream = NULL;
	clk_disable_unprepare(lp->apdma_ck);
	pm_runtime_put(lp->afe->dev);
	return 0;
}

static int mt8590_lp_hw_params(struct snd_soc_component *component,
			       struct snd_pcm_substream *substream,
			       struct snd_pcm_hw_params *params)
{
	struct mt8590_lp *lp = lp_of(component);

	/* the CM4 plays out of here: no stale noise at the start */
	memset_io(lp->sram, 0, AFE_SRAM_SIZE);
	return 0;
}

static int mt8590_lp_irq_fs(unsigned int rate)
{
	switch (rate) {
	case 8000: return 0x0;
	case 11025: return 0x9;
	case 12000: return 0x1;
	case 16000: return 0x2;
	case 22050: return 0xb;
	case 24000: return 0x3;
	case 32000: return 0x4;
	case 44100: return 0xd;
	case 48000: return 0x5;
	case 88200: return 0xe;
	case 96000: return 0x6;
	case 176400: return 0xf;
	case 192000: return 0x7;
	default: return -EINVAL;
	}
}

static int mt8590_lp_prepare(struct snd_soc_component *component,
			     struct snd_pcm_substream *substream)
{
	struct mt8590_lp *lp = lp_of(component);
	struct snd_pcm_runtime *runtime = substream->runtime;
	int fs = mt8590_lp_irq_fs(runtime->rate);
	u32 ofs;

	if (fs < 0)
		return fs;

	for (ofs = 0; ofs < LP_INFO_SIZE; ofs += 4)
		lp_wr(lp, ofs, 0);
	lp->base = runtime->dma_addr;
	lp->hw_offset = 0;
	lp->buf_bytes = frames_to_bytes(runtime, runtime->buffer_size);
	lp_wr(lp, LP_BUF_BASE, runtime->dma_addr);
	lp_wr(lp, LP_BUF_HW_POINTER, runtime->dma_addr);
	lp_wr(lp, LP_BUF_SIZE, frames_to_bytes(runtime, runtime->buffer_size));
	lp_wr(lp, LP_RATE, runtime->rate);
	lp_wr(lp, LP_CHANNELS, runtime->channels);
	lp_wr(lp, LP_BITWIDTH, snd_pcm_format_width(runtime->format));
	lp_wr(lp, LP_I2S_ID, 0);
	lp_wr(lp, LP_IRQ_ID, LP_FW_IRQ_ID);
	/* the codec is the I2S clock master: DL1 follows the I2S */
	lp_wr(lp, LP_SLAVE_CLOCK, 1);
	lp_wr(lp, LP_UNIVPLL_KEEP, 0);

	regmap_update_bits(lp->afe->regmap, AFE_IRQ_MCU_CON, AFE_IRQ1_FS,
			   fs << 4);
	regmap_write(lp->afe->regmap, AFE_IRQ_MCU_CNT1, runtime->period_size);
	return 0;
}

static int mt8590_lp_trigger(struct snd_soc_component *component,
			     struct snd_pcm_substream *substream, int cmd)
{
	struct mt8590_lp *lp = lp_of(component);
	struct snd_pcm_runtime *runtime = substream->runtime;
	unsigned long flags;
	int ret;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
		/* what the CM4 has played is silence again */
		runtime->silence_threshold = 0;
		runtime->silence_size = runtime->boundary;
		regmap_update_bits(lp->afe->regmap, AFE_IRQ_MCU_CON,
				   AFE_IRQ1_ON, AFE_IRQ1_ON);
		ret = lp_cmd(lp, LP_CMD_PLAYBACK_START);
		if (ret) {
			regmap_update_bits(lp->afe->regmap, AFE_IRQ_MCU_CON,
					   AFE_IRQ1_ON, 0);
			return ret;
		}
		spin_lock_irqsave(&lp->lock, flags);
		lp->copy_total = 0;
		lp->copy_last = 0;
		lp->running = true;
		spin_unlock_irqrestore(&lp->lock, flags);
		/* from now on the A7s may go off while it plays */
		mt8590_pm_set_lp(true, mt8590_lp_set_mode, lp);
		return 0;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		mt8590_pm_set_lp(false, NULL, NULL);
		spin_lock_irqsave(&lp->lock, flags);
		lp->running = false;
		spin_unlock_irqrestore(&lp->lock, flags);
		ret = lp_cmd(lp, LP_CMD_PLAYBACK_STOP);
		regmap_update_bits(lp->afe->regmap, AFE_IRQ_MCU_CON,
				   AFE_IRQ1_ON, 0);
		regmap_write(lp->afe->regmap, AFE_IRQ_MCU_CLR, AFE_IRQ1_ON);
		return ret;
	default:
		return -EINVAL;
	}
}

static snd_pcm_uframes_t mt8590_lp_pointer(struct snd_soc_component *component,
					   struct snd_pcm_substream *substream)
{
	struct mt8590_lp *lp = lp_of(component);
	struct snd_pcm_runtime *runtime = substream->runtime;
	snd_pcm_uframes_t frames;

	unsigned long flags;
	u32 offset;

	offset = lp_rd(lp, LP_BUF_HW_POINTER) - lp->base;
	spin_lock_irqsave(&lp->lock, flags);
	if (lp->running)
		lp_track_copy(lp, offset);
	spin_unlock_irqrestore(&lp->lock, flags);

	frames = bytes_to_frames(runtime, offset);
	return frames < runtime->buffer_size ? frames : 0;
}

/*
 * The pointer is where the CM4 has copied to, and it copies into the AFE
 * SRAM up to some 0.7 s ahead of what DL1 plays. Report that as the delay,
 * so that what snd_pcm_delay() says is what is still to be heard. (The
 * pointer itself stays at the copy: a rewind below it would leave the CM4
 * behind the application.) The CM4 writes the SRAM as a ring from its
 * start, so its write position is the total copied, modulo the ring.
 */
static snd_pcm_sframes_t mt8590_lp_delay(struct snd_soc_component *component,
					 struct snd_pcm_substream *substream)
{
	struct mt8590_lp *lp = lp_of(component);
	struct regmap *regmap = lp->afe->regmap;
	unsigned long flags;
	u32 base, end, cur, len, wr;
	bool running;
	u64 total;

	spin_lock_irqsave(&lp->lock, flags);
	running = lp->running;
	total = lp->copy_total;
	spin_unlock_irqrestore(&lp->lock, flags);
	if (!running)
		return 0;

	regmap_read(regmap, AFE_DL1_BASE, &base);
	regmap_read(regmap, LP_AFE_DL1_END, &end);
	regmap_read(regmap, AFE_DL1_CUR, &cur);
	if (end <= base || cur < base || cur > end)
		return 0;
	len = end - base + 1;
	div_u64_rem(total, len, &wr);
	return bytes_to_frames(substream->runtime,
			       (wr + len - (cur - base)) % len);
}

static int mt8590_lp_ack(struct snd_soc_component *component,
			 struct snd_pcm_substream *substream)
{
	struct mt8590_lp *lp = lp_of(component);
	struct snd_pcm_runtime *runtime = substream->runtime;
	snd_pcm_uframes_t appl = runtime->control->appl_ptr;
	u32 ofs = frames_to_bytes(runtime, appl % runtime->buffer_size);

	lp_enter_region(lp, LP_BUF_APPL_REGION);
	lp_wr(lp, LP_BUF_APPL_OFS, ofs);
	/* at offset 0, the buffer's start and its end look the same */
	if (!ofs)
		lp_wr(lp, LP_BUF_APPL_AT_END, appl != runtime->hw_ptr_base);
	lp_leave_region(lp, LP_BUF_APPL_REGION);
	return 0;
}

static int mt8590_lp_construct(struct snd_soc_component *component,
			       struct snd_soc_pcm_runtime *rtd)
{
	struct mt8590_lp *lp = lp_of(component);

	snd_pcm_set_managed_buffer_all(rtd->pcm, SNDRV_DMA_TYPE_DEV,
				       lp->afe->dev, LP_BUFFER_BYTES,
				       LP_BUFFER_BYTES);
	return 0;
}

static const struct snd_soc_component_driver mt8590_lp_component = {
	.name = "mt8590-lp-pcm",
	.open = mt8590_lp_open,
	.close = mt8590_lp_close,
	.hw_params = mt8590_lp_hw_params,
	.prepare = mt8590_lp_prepare,
	.trigger = mt8590_lp_trigger,
	.pointer = mt8590_lp_pointer,
	.delay = mt8590_lp_delay,
	.ack = mt8590_lp_ack,
	.pcm_new = mt8590_lp_construct,
};

static struct snd_soc_dai_driver mt8590_lp_dai = {
	.name = "LP",
	.playback = {
		.stream_name = "LP",
		.channels_min = 1,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_8000_192000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S32_LE,
	},
};

static void mt8590_lp_unregister_pdev(void *pdev)
{
	platform_device_unregister(pdev);
}

int mt8590_lp_probe(struct mtk_base_afe *afe)
{
	struct mt2701_afe_private *priv = afe->platform_priv;
	struct device *dev = afe->dev;
	struct device_node *np;
	struct mt8590_lp *lp;
	struct clk *clk26m;
	int irq, ret;

	np = of_parse_phandle(dev->of_node, "mediatek,cm4", 0);
	if (!np)
		return 0;
	if (!of_device_is_available(np)) {
		of_node_put(np);
		return 0;
	}

	lp = devm_kzalloc(dev, sizeof(*lp), GFP_KERNEL);
	if (!lp) {
		ret = -ENOMEM;
		goto out_put;
	}
	lp->afe = afe;
	spin_lock_init(&lp->lock);

	lp->cmsys = devm_of_iomap(dev, np, 0, NULL);
	lp->code = devm_of_iomap(dev, np, 1, NULL);
	lp->info = devm_of_iomap(dev, np, 2, NULL);
	lp->sram = devm_of_iomap(dev, np, 3, NULL);
	if (IS_ERR(lp->cmsys) || IS_ERR(lp->code) || IS_ERR(lp->info) ||
	    IS_ERR(lp->sram)) {
		ret = -ENOMEM;
		goto out_put;
	}

	lp->cm4_ck = devm_get_clk_from_child(dev, np, "cm4");
	clk26m = devm_get_clk_from_child(dev, np, "26m");
	lp->apdma_ck = devm_get_clk_from_child(dev, np, "apdma");
	lp->intbus_ck = devm_get_clk_from_child(dev, np, "intbus");
	lp->clk26m = clk26m;
	if (IS_ERR(lp->cm4_ck) || IS_ERR(clk26m) || IS_ERR(lp->apdma_ck) ||
	    IS_ERR(lp->intbus_ck)) {
		ret = dev_err_probe(dev, -EPROBE_DEFER, "CM4 clocks\n");
		goto out_put;
	}

	lp->code_backup = devm_kmalloc(dev, CM4_CODE_SIZE, GFP_KERNEL);
	if (!lp->code_backup) {
		ret = -ENOMEM;
		goto out_put;
	}

	/*
	 * The CM4 runs from the crystal, as MediaTek's driver has it: in deep
	 * idle the PLLs go. Its code SRAM is only readable with this clock on.
	 */
	ret = clk_set_parent(lp->cm4_ck, clk26m);
	if (!ret)
		ret = clk_prepare_enable(lp->cm4_ck);
	if (ret) {
		dev_err(dev, "CM4 clock: %d\n", ret);
		goto out_put;
	}

	/* the boot loader's copy of the firmware, for after a suspend */
	memcpy_fromio(lp->code_backup, lp->code, CM4_CODE_SIZE);
	if (readl(lp->code) != 0x20015000)
		dev_warn(dev, "CM4 firmware stack pointer is %#x\n",
			 readl(lp->code));
	lp_cm4_start(lp);

	irq = platform_get_irq_byname(to_platform_device(dev), "afe");
	if (irq < 0) {
		ret = irq;
		goto out_stop;
	}
	ret = devm_request_irq(dev, irq, mt8590_lp_afe_isr, IRQF_SHARED,
			       "mt8590-lp", lp);
	if (ret)
		goto out_stop;

	/*
	 * A device of its own, without a DT node and without a parent (ASoC
	 * falls back to the parent's node): it gives a link every component
	 * of its platform's node, and on the AFE's this one would join DL1's
	 * link and the I2S back end too. The LP link has no platform and
	 * finds it through its DAI.
	 */
	priv->lp = lp;
	lp->pdev = platform_device_register_data(NULL, "mt8590-lp-pcm",
						 PLATFORM_DEVID_NONE,
						 &afe, sizeof(afe));
	if (IS_ERR(lp->pdev)) {
		priv->lp = NULL;
		ret = PTR_ERR(lp->pdev);
		goto out_stop;
	}
	ret = devm_add_action_or_reset(dev, mt8590_lp_unregister_pdev,
				       lp->pdev);
	if (ret) {
		priv->lp = NULL;
		goto out_stop;
	}

	dev_info(dev, "CM4 low-power playback ready\n");
	of_node_put(np);
	return 0;

out_stop:
	lp_cm4_stop(lp);
	clk_disable_unprepare(lp->cm4_ck);
out_put:
	of_node_put(np);
	return ret;
}

static int mt8590_lp_pcm_probe(struct platform_device *pdev)
{
	struct mtk_base_afe **afe = dev_get_platdata(&pdev->dev);

	if (!afe || !*afe)
		return -ENODEV;
	/* the component ops find the AFE, and the CM4 state, from here */
	platform_set_drvdata(pdev, *afe);
	return devm_snd_soc_register_component(&pdev->dev,
					       &mt8590_lp_component,
					       &mt8590_lp_dai, 1);
}

struct platform_driver mt8590_lp_pcm_driver = {
	.driver = {
		.name = "mt8590-lp-pcm",
	},
	.probe = mt8590_lp_pcm_probe,
};

/* the CM4 code SRAM does not keep its contents through a suspend */
void mt8590_lp_suspend(struct mtk_base_afe *afe)
{
	struct mt2701_afe_private *priv = afe->platform_priv;

	if (priv->lp)
		lp_cm4_stop(priv->lp);
}

void mt8590_lp_resume(struct mtk_base_afe *afe)
{
	struct mt2701_afe_private *priv = afe->platform_priv;
	struct mt8590_lp *lp = priv->lp;

	if (!lp)
		return;
	memcpy_toio(lp->code, lp->code_backup, CM4_CODE_SIZE);
	lp_cm4_start(lp);
}
