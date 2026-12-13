/*
 * Copyright 2018 Sony Corporation
 */
/* Copyright (C) 2015-2017 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */
#include <linux/delay.h>
/*#include <mach/mt_gpio.h>*/
#include "mt8590-afe.h"
#include "mt8590-afe-reg.h"
#include "mt8590-dai.h"
#include "mt8590-private.h"

static int keep_clock_info(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = I2S_ALL_CLOCK_ON;
	return 0;
}

static int keep_clock_get(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	struct icx_private *priv =
		snd_soc_card_get_drvdata(snd_kcontrol_chip(kcontrol));

	if (!priv)
		return -EINVAL;

	ucontrol->value.integer.value[0] = priv->keep_clock_status;

	return 0;
}

static int keep_clock_put(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	int clock_value = ucontrol->value.integer.value[0];
	struct icx_private *priv =
	snd_soc_card_get_drvdata(snd_kcontrol_chip(kcontrol));

	if (!priv)
		return -EINVAL;

	keep_clock_control(clock_value);

	priv->keep_clock_status = clock_value;

	return 0;
}

static const struct snd_kcontrol_new icx_controls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Keep clock status",
		.info = keep_clock_info,
		.get = keep_clock_get,
		.put = keep_clock_put
	},
};
