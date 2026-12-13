// SPDX-License-Identifier: GPL-2.0
/*
 * MT2701 (MT8590) with the Sony CXD3778GF codec, as on the Sony NW-A40
 * series Walkman: the codec is the I2S clock master of I2S0.
 */

#include <linux/module.h>
#include <linux/slab.h>
#include <sound/soc.h>

#include "mt2701-afe-common.h"

SND_SOC_DAILINK_DEFS(playback,
	DAILINK_COMP_ARRAY(COMP_CPU("PCMO0")),
	DAILINK_COMP_ARRAY(COMP_DUMMY()),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

SND_SOC_DAILINK_DEFS(codec,
	DAILINK_COMP_ARRAY(COMP_CPU("I2S0")),
	DAILINK_COMP_ARRAY(COMP_CODEC(NULL, "cxd3778gf-hifi")),
	DAILINK_COMP_ARRAY(COMP_EMPTY()));

static struct snd_soc_dai_link mt2701_cxd3778gf_dai_links[] = {
	/* FE */
	{
		.name = "cxd3778gf-playback",
		.stream_name = "cxd3778gf-playback",
		.trigger = { SND_SOC_DPCM_TRIGGER_POST,
			     SND_SOC_DPCM_TRIGGER_POST },
		.dynamic = 1,
		.playback_only = 1,
		SND_SOC_DAILINK_REG(playback),
	},
	/* BE */
	{
		.name = "cxd3778gf-codec",
		.no_pcm = 1,
		.playback_only = 1,
		.dai_fmt = SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
			   SND_SOC_DAIFMT_CBP_CFP,
		SND_SOC_DAILINK_REG(codec),
	},
};

/*
 * The only output is the codec on I2S0: connect the DL1 front end (I12/I13)
 * to the I2S0 back end (O15/O16) so playback works without a UCM profile.
 */
static const char * const mt2701_cxd3778gf_default_on[] = {
	"O15 I12 Switch",
	"O16 I13 Switch",
};

static void mt2701_cxd3778gf_fixup_controls(struct snd_soc_card *card)
{
	struct snd_ctl_elem_value *val;
	struct snd_kcontrol *kctl;
	int i;

	val = kzalloc_obj(*val);
	if (!val)
		return;

	for (i = 0; i < ARRAY_SIZE(mt2701_cxd3778gf_default_on); i++) {
		kctl = snd_soc_card_get_kcontrol(card,
						 mt2701_cxd3778gf_default_on[i]);
		if (!kctl) {
			dev_warn(card->dev, "no control '%s'\n",
				 mt2701_cxd3778gf_default_on[i]);
			continue;
		}
		memset(val, 0, sizeof(*val));
		val->value.integer.value[0] = 1;
		kctl->put(kctl, val);
	}

	kfree(val);
}

static struct snd_soc_card mt2701_cxd3778gf_card = {
	.name = "nw-a45",
	.owner = THIS_MODULE,
	.fixup_controls = mt2701_cxd3778gf_fixup_controls,
	.dai_link = mt2701_cxd3778gf_dai_links,
	.num_links = ARRAY_SIZE(mt2701_cxd3778gf_dai_links),
};

static int mt2701_cxd3778gf_machine_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &mt2701_cxd3778gf_card;
	struct device *dev = &pdev->dev;
	struct device_node *platform_node, *codec_node;
	struct snd_soc_dai_link *dai_link;
	int ret, i;

	platform_node = of_parse_phandle(dev->of_node, "mediatek,platform", 0);
	if (!platform_node)
		return dev_err_probe(dev, -EINVAL, "no mediatek,platform\n");

	codec_node = of_parse_phandle(dev->of_node, "mediatek,audio-codec", 0);
	if (!codec_node) {
		of_node_put(platform_node);
		return dev_err_probe(dev, -EINVAL, "no mediatek,audio-codec\n");
	}

	/*
	 * A front end's codec is COMP_DUMMY(), an empty array: only touch the
	 * components a link has
	 */
	for_each_card_prelinks(card, i, dai_link) {
		if (dai_link->num_platforms && !dai_link->platforms->name)
			dai_link->platforms->of_node = platform_node;
		if (dai_link->num_codecs && !dai_link->codecs->name)
			dai_link->codecs->of_node = codec_node;
	}

	card->dev = dev;
	ret = devm_snd_soc_register_card(dev, card);
	if (ret)
		dev_err_probe(dev, ret, "register card\n");

	of_node_put(codec_node);
	of_node_put(platform_node);
	return ret;
}

static const struct of_device_id mt2701_cxd3778gf_machine_dt_match[] = {
	{ .compatible = "mediatek,mt2701-cxd3778gf-machine" },
	{ }
};
MODULE_DEVICE_TABLE(of, mt2701_cxd3778gf_machine_dt_match);

static struct platform_driver mt2701_cxd3778gf_machine = {
	.driver = {
		.name = "mt2701-cxd3778gf",
		.of_match_table = mt2701_cxd3778gf_machine_dt_match,
	},
	.probe = mt2701_cxd3778gf_machine_probe,
};
module_platform_driver(mt2701_cxd3778gf_machine);

MODULE_DESCRIPTION("MT2701 CXD3778GF ALSA SoC machine driver");
MODULE_LICENSE("GPL");
