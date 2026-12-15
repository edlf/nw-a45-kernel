// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sony CXD3778GF audio codec with S-Master headphone amplifier
 *
 * Register meanings and sequences are taken from Sony's driver in the
 * NW-A40 series kernel sources. Only PCM playback to the single-ended
 * headphone output is supported, with the codec as I2S clock master on
 * its SD1 input.
 *
 * The volume steps come from Sony's per-board table, a firmware file
 * (121 rows of 13 bytes, as Sony's userspace loads them): without it the
 * output stays muted. The file may also hold several named tables (gain
 * modes), selected with the "Headphone Gain Mode" control:
 *
 *	char magic[4] = "CXDV"; le32 version = 1, count (1..16), reserved = 0;
 *	then count times { char name[32] (NUL-terminated); u8 table[121][13] }
 *
 * The codec has a digital EQ in its playback path:
 * five biquads on both channels, run at four times the rate family's base
 * (176.4 kHz for 44.1/88.2/176.4 kHz streams, 192 kHz for 48/96/192 kHz),
 * whatever the stream's own rate. "DAC EQ Coefficients" sets them as 50
 * 64-bit integers: for the 44.1 kHz family then the 48 kHz family, five
 * biquads of { b0, b1, b2, a1, a2 }, normalised (a0 = 1), in Q3.37 (1.0 is
 * 1 << 37), for y = b0 x + b1 x1 + b2 x2 - a1 y1 - a2 y2. Unstable
 * sections are refused. The EQ does not limit: a boost can clip.
 */

#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/unaligned.h>
#include <sound/pcm_params.h>
#include <sound/soc.h>
#include <sound/tlv.h>

#define CXD_DEVICE_ID		0x00
#define CXD_REVISION_ID		0x01
#define CXD_SYSTEM		0x03
#define CXD_OSC_ON		0x04
#define CXD_OSC_SEL		0x05
#define CXD_OSC_EN		0x06
#define CXD_PLUG_DET		0x07
#define CXD_MICBIAS		0x08
#define CXD_TRIM0		0x09
#define CXD_TRIM1		0x0a
#define CXD_TRIM2		0x0b
#define CXD_BLK_FREQ0		0x10
#define CXD_BLK_FREQ1		0x11
#define CXD_BLK_ON0		0x12
#define CXD_CLK_EN0		0x14
#define CXD_CLK_EN1		0x15
#define CXD_CLK_EN2		0x16
#define CXD_CLK_HALT		0x17
#define CXD_SW_XRST0		0x18
#define CXD_SD_ENABLE		0x1a
#define CXD_SD1_MODE		0x1b
#define CXD_SD1_MASK		0x1c
#define CXD_SD1_MISC		0x1d
#define CXD_SD2_MODE		0x1e
#define CXD_CLK_OUTPUT		0x22
#define CXD_I2S_INT_EN		0x23
#define CXD_CODEC_DATA_SEL	0x24
#define CXD_PLAYVOL		0x25
#define CXD_AINVOL		0x27
#define CXD_SDIN1VOL		0x28
#define CXD_SDIN2VOL		0x29
#define CXD_SR_PLAY1		0x2a
#define CXD_SR_PLAY3		0x2c
#define CXD_SR_REC1		0x2d
#define CXD_CODEC_EN		0x30
#define CXD_MIC1_REG0		0x39
#define CXD_MIC1_REG1		0x3a
#define CXD_MIC2L_VOL		0x3b
#define CXD_MIC2R_VOL		0x3c
#define CXD_MIC2_REG0		0x3d
#define CXD_MIC2_REG1		0x3e
#define CXD_PHV_L		0x49
#define CXD_PHV_R		0x4b
#define CXD_PHV_CTRL0		0x4c
#define CXD_CPCTL1		0x51
#define CXD_CPCTL3		0x53
#define CXD_DITH_LEV1		0x54
#define CXD_DITH_LEV2		0x55
#define CXD_DITH		0x56
#define CXD_PGA2_VOLL		0x5b
#define CXD_PGA2_VOLR		0x5c
#define CXD_AIN_PREAMP		0x60
#define CXD_LINEOUT_VOL		0x62
#define CXD_DAMP_REF		0x63
#define CXD_DAMP_VOL_CTRL1	0x64
#define CXD_DAMP_VOL_CTRL2	0x65
#define CXD_DAMP_VOL_CTRL3	0x66
#define CXD_HPOUT2_CTRL1	0x67
#define CXD_HPOUT2_CTRL2	0x68
#define CXD_HPOUT2_CTRL3	0x69
#define CXD_HPOUT2_CTRL4	0x6a
#define CXD_MEM_CTRL		0x70
#define CXD_MEM_ADDR		0x71
#define CXD_MEM_WDAT		0x72
#define CXD_MEM_INIT		0x7c
#define CXD_DNC_INTP		0x81
#define CXD_NS_PMUTE		0xc2
#define CXD_NS_CTRL		0xc3
#define CXD_DITHER_CTRL1	0xc7
#define CXD_DITHER_CTRL2	0xc8
#define CXD_PWM_CTRL0		0xd2
#define CXD_PWM_CTRL1		0xd3
#define CXD_PAD_DRIVE0		0xe7
#define CXD_PAD_DRIVE1		0xe8

#define CXD_MUTE_CODE		0x33	/* of the digital volumes */

/* a row of Sony's volume table */
enum {
	ROW_LINEIN, ROW_SDIN1, ROW_SDIN2, ROW_PLAY, ROW_LINEOUT, ROW_HPOUT,
	ROW_HPOUT2_CTRL3 = 12, ROW_SIZE,
};
#define VOL_STEPS		121
#define VOL_DEFAULT		20
#define VOL_FW			"sony/cxd3778gf-hp-vol.bin"
#define VOL_TABLE_SIZE		(VOL_STEPS * ROW_SIZE)
#define VOL_MAX_MODES		16
#define VOL_NAME_LEN		32
#define VOL_HDR_SIZE		16

/* the codec EQ: per rate family, five biquads of five coefficients */
#define EQ_FAMILIES		2
#define EQ_BIQUADS		5
#define EQ_COEFS		5
#define EQ_VALUES		(EQ_FAMILIES * EQ_BIQUADS * EQ_COEFS)
#define EQ_ONE			(1LL << 37)	/* Q3.37 */
#define EQ_MAX			((1LL << 39) - 1)
#define EQ_RAM_SIZE		320	/* 64 words of 40 bits */
#define EQ_FAMILY_WORDS		32

/* How long the amplifier stays on after the last stream closes */
static unsigned int hp_off_delay_ms = 5000;
module_param(hp_off_delay_ms, uint, 0644);
MODULE_PARM_DESC(hp_off_delay_ms,
		 "ms the headphone amplifier stays on after playback stops");

struct cxd3778gf {
	struct device *dev;
	struct regmap *regmap;
	struct gpio_desc *vl_en;
	struct gpio_desc *avdd_en;
	struct gpio_desc *ldo_en;
	struct gpio_desc *reset;
	struct gpio_desc *mute;
	struct regulator_bulk_data supplies[2];
	u8 vol_table[VOL_STEPS][ROW_SIZE];
	/* gain modes: every table of the firmware file, and their names */
	u8 (*modes)[VOL_STEPS][ROW_SIZE];
	char mode_names[VOL_MAX_MODES][VOL_NAME_LEN];
	const char *mode_texts[VOL_MAX_MODES];
	int num_modes;
	int mode;
	struct mutex lock;	/* volume, mode and output power state */
	struct delayed_work hp_off_work;	/* the amplifier's delayed power-off */
	bool have_vol;
	bool lr_reverse;
	int volume;
	bool hp_on;
	bool streaming;	/* a playback stream is prepared */
	bool tuner_on;	/* the FM tuner's input (AIN2) plays */
	bool osc48;	/* the 48 kHz family oscillator runs */
	s64 eq[EQ_VALUES];	/* as the control holds them */
};

static const struct regmap_config cxd3778gf_regmap = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0xff,
	.cache_type = REGCACHE_NONE,
};

static int cxd_w(struct cxd3778gf *cxd, unsigned int reg, unsigned int val)
{
	return regmap_write(cxd->regmap, reg, val);
}

static int cxd_m(struct cxd3778gf *cxd, unsigned int reg, unsigned int val,
		 unsigned int mask)
{
	return regmap_update_bits(cxd->regmap, reg, mask, val);
}

/* Power up as Sony's driver does, with the headphone output muted */
static int cxd3778gf_power_on(struct cxd3778gf *cxd)
{
	int ret;

	gpiod_set_value_cansleep(cxd->mute, 1);
	gpiod_set_value_cansleep(cxd->vl_en, 1);
	gpiod_set_value_cansleep(cxd->avdd_en, 1);
	usleep_range(1000, 2000);

	ret = regulator_bulk_enable(ARRAY_SIZE(cxd->supplies), cxd->supplies);
	if (ret) {
		gpiod_set_value_cansleep(cxd->avdd_en, 0);
		return ret;
	}

	gpiod_set_value_cansleep(cxd->ldo_en, 1);
	usleep_range(10000, 11000);
	gpiod_set_value_cansleep(cxd->reset, 0);
	usleep_range(1000, 2000);

	return 0;
}

static void cxd3778gf_power_off(struct cxd3778gf *cxd)
{
	gpiod_set_value_cansleep(cxd->mute, 1);
	gpiod_set_value_cansleep(cxd->reset, 1);
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(cxd->ldo_en, 0);
	usleep_range(1000, 2000);
	regulator_bulk_disable(ARRAY_SIZE(cxd->supplies), cxd->supplies);
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(cxd->avdd_en, 0);
}

/* Sony's startup_chip() for its TYPE_A boards, at 44.1 kHz */
static void cxd3778gf_init_chip(struct cxd3778gf *cxd)
{
	cxd_w(cxd, CXD_TRIM0, 0x36);
	cxd_w(cxd, CXD_TRIM1, 0x07);
	cxd_w(cxd, CXD_TRIM2, 0x1f);
	cxd_m(cxd, CXD_BLK_ON0, 0x0f, 0x0f);
	cxd_m(cxd, CXD_SYSTEM, 0x03, 0x03);

	/* the 44.1 kHz family crystal oscillator */
	cxd_m(cxd, CXD_OSC_ON, 0x10, 0x10);
	cxd_m(cxd, CXD_OSC_SEL, 0x01, 0x11);
	usleep_range(1000, 2000);
	cxd_m(cxd, CXD_OSC_EN, 0x10, 0x10);
	cxd->osc48 = false;

	cxd_w(cxd, CXD_PAD_DRIVE1, 0x03);
	cxd_m(cxd, CXD_CLK_EN0, 0x17, 0x17);
	cxd_m(cxd, CXD_CLK_EN2, 0x40, 0x40);
	cxd_m(cxd, CXD_SD1_MISC, 0x00, 0xd1);	/* I2S */
	cxd_w(cxd, CXD_I2S_INT_EN, 0x03);
	cxd_m(cxd, CXD_SD_ENABLE, 0x00, 0x44);
	cxd_m(cxd, CXD_SD1_MODE, 0x0c, 0x0f);
	cxd_w(cxd, CXD_PAD_DRIVE0, 0x33);
	cxd_m(cxd, CXD_SD2_MODE, 0x58, 0x5f);
	cxd_m(cxd, CXD_DNC_INTP, 0x00, 0x01);
	cxd_m(cxd, CXD_CODEC_EN, 0x80, 0x80);
	cxd_m(cxd, CXD_MEM_INIT, 0x08, 0x08);
	usleep_range(1000, 2000);

	cxd_w(cxd, CXD_DITHER_CTRL1, 0x7f);
	cxd_w(cxd, CXD_DITHER_CTRL2, 0xb5);
	cxd_w(cxd, CXD_DITH_LEV1, 0xaa);
	cxd_w(cxd, CXD_DITH_LEV2, 0xaa);
	cxd_w(cxd, CXD_DITH, 0x03);
	cxd_m(cxd, CXD_MEM_INIT, 0x08, 0x08);
	cxd_m(cxd, CXD_SD_ENABLE, 0x05, 0x05);

	cxd_w(cxd, CXD_PHV_CTRL0, 0x80);	/* PHV changes at zero cross */
	cxd_w(cxd, CXD_SR_PLAY1, 0x1c);		/* soft ramps */
	cxd_w(cxd, CXD_SR_PLAY3, 0x01);
	cxd_w(cxd, CXD_SR_REC1, 0x10);
	cxd_w(cxd, CXD_BLK_FREQ0, 0x60);
	cxd_m(cxd, CXD_BLK_FREQ1, 0x50, 0xf0);
	cxd_w(cxd, CXD_MIC1_REG1, 0x01);
	cxd_w(cxd, CXD_PLUG_DET, 0x10);
	cxd_m(cxd, CXD_MIC1_REG0, 0x10, 0x10);
	cxd_m(cxd, CXD_MICBIAS, 0x00, 0x0f);
}

static void cxd3778gf_eq_flat(s64 *eq)
{
	int i;

	memset(eq, 0, EQ_VALUES * sizeof(*eq));
	for (i = 0; i < EQ_VALUES; i += EQ_COEFS)
		eq[i] = EQ_ONE;
}

/*
 * A biquad is stable when its poles lie inside the unit circle:
 * |a2| < 1 and |a1| < 1 + a2.
 */
static bool cxd3778gf_eq_valid(const s64 *eq)
{
	int i, j;

	for (i = 0; i < EQ_VALUES; i += EQ_COEFS) {
		s64 a1 = eq[i + 3], a2 = eq[i + 4];

		for (j = 0; j < EQ_COEFS; j++)
			if (eq[i + j] < -EQ_MAX - 1 || eq[i + j] > EQ_MAX)
				return false;
		if (a2 <= -EQ_ONE || a2 >= EQ_ONE)
			return false;
		if (abs(a1) >= EQ_ONE + a2)
			return false;
	}
	return true;
}

/*
 * The tone control RAM: 64 words of 40 bits, big endian, Q3.37. Words 0-24
 * serve the 44.1 kHz family and 32-56 the 48 kHz family, five words per
 * biquad, feedback terms negated; the rest stay zero. Sony's sequence:
 * EQ off, RAM writes in 8 bursts of 8 words, EQ on.
 */
static int cxd3778gf_load_tone(struct cxd3778gf *cxd)
{
	u8 ram[EQ_RAM_SIZE] = { };
	unsigned int val;
	int f, k, i, ret;

	for (f = 0; f < EQ_FAMILIES; f++) {
		for (k = 0; k < EQ_BIQUADS * EQ_COEFS; k++) {
			s64 v = cxd->eq[f * EQ_BIQUADS * EQ_COEFS + k];
			u8 *w = &ram[(f * EQ_FAMILY_WORDS + k) * 5];
			u64 u;

			if (k % EQ_COEFS >= 3)
				v = -v;
			u = (u64)v;
			for (i = 4; i >= 0; i--, u >>= 8)
				w[i] = u & 0xff;
		}
	}

	cxd_m(cxd, CXD_CODEC_EN, 0x00, 0x02);
	cxd_m(cxd, CXD_CLK_HALT, 0x00, 0x08);
	cxd_m(cxd, CXD_MEM_CTRL, 0x4c, 0xdf);
	for (i = 0; i < 8; i++) {
		cxd_w(cxd, CXD_MEM_ADDR, i * 8);
		ret = regmap_raw_write(cxd->regmap, CXD_MEM_WDAT,
				       &ram[i * 40], 40);
		if (ret)
			return ret;
	}
	cxd_m(cxd, CXD_MEM_CTRL, 0x0c, 0xdf);
	cxd_m(cxd, CXD_CLK_HALT, 0x08, 0x08);
	cxd_m(cxd, CXD_CODEC_EN, 0x02, 0x02);

	/* Sony's check that the burst writes did not upset the chip */
	ret = regmap_read(cxd->regmap, CXD_BLK_FREQ1, &val);
	if (ret)
		return ret;
	return (val & 0xf0) ? 0 : -EIO;
}

static void cxd3778gf_apply_volume(struct cxd3778gf *cxd)
{
	const u8 *row = cxd->vol_table[cxd->volume];

	cxd_w(cxd, CXD_SDIN1VOL, row[ROW_SDIN1]);
	cxd_w(cxd, CXD_SDIN2VOL, row[ROW_SDIN2]);
	cxd_w(cxd, CXD_PLAYVOL, row[ROW_PLAY]);
	cxd_w(cxd, CXD_PHV_L, row[ROW_HPOUT]);
	cxd_w(cxd, CXD_PHV_R, row[ROW_HPOUT]);
	cxd_m(cxd, CXD_HPOUT2_CTRL3, row[ROW_HPOUT2_CTRL3], 0x03);
	cxd_w(cxd, CXD_LINEOUT_VOL, row[ROW_LINEOUT]);
	cxd_w(cxd, CXD_AINVOL,
	      cxd->tuner_on ? row[ROW_LINEIN] : CXD_MUTE_CODE);
}

/* Sony's mute order: digital, then the amplifier, then the S-Master gain */
static void cxd3778gf_mute(struct cxd3778gf *cxd)
{
	cxd_w(cxd, CXD_PLAYVOL, CXD_MUTE_CODE);
	cxd_w(cxd, CXD_AINVOL, CXD_MUTE_CODE);
	gpiod_set_value_cansleep(cxd->mute, 1);
	msleep(30);
	cxd_w(cxd, CXD_PHV_L, 0);
	cxd_w(cxd, CXD_PHV_R, 0);
	msleep(20);
	cxd_w(cxd, CXD_LINEOUT_VOL, 0);
	cxd_m(cxd, CXD_NS_PMUTE, 0x80, 0x80);
}

static void cxd3778gf_unmute(struct cxd3778gf *cxd)
{
	const u8 *row = cxd->vol_table[cxd->volume];

	if (!cxd->have_vol)
		return;

	/*
	 * The S-Master gain (PHV) comes up from 0 here. At zero cross,
	 * each channel would wait for its own next crossing, and after the
	 * amplifier powers up (out of sleep, say) one side starts audibly
	 * late: let this step through at once, then go back to zero cross,
	 * which keeps later volume changes free of clicks.
	 */
	cxd_m(cxd, CXD_PHV_CTRL0, 0x00, 0x80);
	cxd_m(cxd, CXD_NS_PMUTE, 0x00, 0x80);
	cxd_w(cxd, CXD_LINEOUT_VOL, row[ROW_LINEOUT]);
	cxd_w(cxd, CXD_PHV_L, row[ROW_HPOUT]);
	cxd_w(cxd, CXD_PHV_R, row[ROW_HPOUT]);
	msleep(50);
	gpiod_set_value_cansleep(cxd->mute, 0);
	msleep(30);
	cxd3778gf_apply_volume(cxd);
	cxd_m(cxd, CXD_PHV_CTRL0, 0x80, 0x80);
}

/* the S-Master headphone amplifier: charge pump, reference, then driver */
static void cxd3778gf_hp_on(struct cxd3778gf *cxd)
{
	cxd_m(cxd, CXD_CLK_EN2, 0x20, 0x20);
	cxd_m(cxd, CXD_CLK_EN1, 0x62, 0x62);
	cxd_m(cxd, CXD_CLK_EN1, 0x08, 0x08);
	cxd_m(cxd, CXD_CPCTL1, 0x04, 0x0f);
	cxd_m(cxd, CXD_CPCTL1, 0x80, 0x80);
	msleep(30);
	cxd_m(cxd, CXD_CPCTL3, 0x00, 0x01);
	cxd_m(cxd, CXD_DAMP_REF, 0x03, 0x03);
	msleep(100);
	cxd_m(cxd, CXD_DAMP_REF, 0x00, 0x02);
	cxd_m(cxd, CXD_DAMP_VOL_CTRL1, 0x10, 0x10);

	cxd_m(cxd, CXD_DAMP_VOL_CTRL1, 0x03, 0x03);
	cxd_m(cxd, CXD_DAMP_VOL_CTRL2, 0x45, 0x45);
	cxd_m(cxd, CXD_DAMP_VOL_CTRL3, 0x03, 0x03);
	cxd_m(cxd, CXD_NS_PMUTE, 0x80, 0x80);
	cxd_m(cxd, CXD_HPOUT2_CTRL1, 0x03, 0x03);	/* LDO */
	usleep_range(5000, 6000);
	cxd_m(cxd, CXD_NS_PMUTE, 0x00, 0x80);
	cxd_m(cxd, CXD_HPOUT2_CTRL1, 0x0c, 0x0c);	/* driver */
	cxd_m(cxd, CXD_HPOUT2_CTRL2, 0x10, 0x10);
	cxd_m(cxd, CXD_HPOUT2_CTRL3, 0x01, 0x01);
	cxd_m(cxd, CXD_HPOUT2_CTRL4, 0x0f, 0x0f);
	cxd_m(cxd, CXD_PWM_CTRL0, 0x01, 0x83);
	cxd_m(cxd, CXD_NS_CTRL, 0x40, 0xe0);
	if (cxd->lr_reverse)
		cxd_m(cxd, CXD_PWM_CTRL1, 0x20, 0x20);
	usleep_range(10000, 11000);
	cxd->hp_on = true;
}

static void cxd3778gf_hp_off(struct cxd3778gf *cxd)
{
	cxd_m(cxd, CXD_PWM_CTRL1, 0x00, 0x20);
	cxd_m(cxd, CXD_PWM_CTRL0, 0x81, 0x83);
	cxd_m(cxd, CXD_HPOUT2_CTRL1, 0x00, 0x0c);
	cxd_m(cxd, CXD_NS_PMUTE, 0x80, 0x80);
	cxd_m(cxd, CXD_HPOUT2_CTRL1, 0x00, 0x03);
	cxd_m(cxd, CXD_DAMP_VOL_CTRL1, 0x00, 0x03);

	cxd_m(cxd, CXD_CPCTL3, 0x01, 0x01);
	msleep(30);
	cxd_m(cxd, CXD_CPCTL1, 0x00, 0x80);
	cxd_m(cxd, CXD_CLK_EN1, 0x00, 0x08);
	cxd->hp_on = false;
}

/*
 * Sony's switch_tuner(): the tuner's analog output on AIN2 (AINP2 x2,
 * PGA +3 dB) through ADC2 into the codec, which mixes it into the
 * output at the volume table's line-in level (AINVOL).
 */
static void cxd3778gf_tuner_path(struct cxd3778gf *cxd, bool on)
{
	if (on) {
		cxd_m(cxd, CXD_CLK_EN0, 0x08, 0x08);
		cxd_m(cxd, CXD_SD_ENABLE, 0xa0, 0xa0);
		cxd_m(cxd, CXD_CLK_EN1, 0x6a, 0x6a);
		cxd_m(cxd, CXD_AIN_PREAMP, 0x10, 0x1c);
		cxd_m(cxd, CXD_CODEC_DATA_SEL, 0x00, 0x04);
		cxd_w(cxd, CXD_MIC2L_VOL, 0x80);
		cxd_w(cxd, CXD_MIC2R_VOL, 0x80);
		cxd_w(cxd, CXD_PGA2_VOLL, 0x06);
		cxd_w(cxd, CXD_PGA2_VOLR, 0x06);
		cxd_m(cxd, CXD_MIC2_REG0, 0x00, 0x01);
		cxd_m(cxd, CXD_MIC2_REG1, 0x01, 0x03);
		cxd_m(cxd, CXD_CLK_EN0, 0x80, 0x80);
		cxd_m(cxd, CXD_BLK_ON0, 0xca, 0xca);
	} else {
		cxd_m(cxd, CXD_SD_ENABLE, 0x00, 0xa0);
		cxd_m(cxd, CXD_CLK_EN0, 0x00, 0x88);
		cxd_m(cxd, CXD_BLK_ON0, 0x00, 0xc0);
	}
}

/* Sony's change_external_osc(): move to the other crystal's family */
static void cxd3778gf_set_osc(struct cxd3778gf *cxd, bool osc48)
{
	unsigned int en0, en1, en2;
	u8 bit = osc48 ? 0x20 : 0x10, other = osc48 ? 0x10 : 0x20;

	if (cxd->osc48 == osc48)
		return;

	cxd_m(cxd, CXD_OSC_ON, bit, bit);
	cxd_m(cxd, CXD_OSC_EN, bit, bit);
	cxd_m(cxd, CXD_CODEC_EN, 0x00, 0x03);
	cxd_m(cxd, CXD_SD_ENABLE, 0x00, 0x44);
	cxd_w(cxd, CXD_PLAYVOL, CXD_MUTE_CODE);
	cxd_m(cxd, CXD_NS_PMUTE, 0x80, 0x80);
	usleep_range(5000, 6000);
	cxd_w(cxd, CXD_LINEOUT_VOL, 0);

	regmap_read(cxd->regmap, CXD_CLK_EN0, &en0);
	regmap_read(cxd->regmap, CXD_CLK_EN1, &en1);
	regmap_read(cxd->regmap, CXD_CLK_EN2, &en2);
	cxd_w(cxd, CXD_CLK_EN0, en0 & 0xc0);
	cxd_w(cxd, CXD_CLK_EN1, en1 & 0x0a);
	cxd_w(cxd, CXD_CLK_EN2, en2 & 0x20);
	cxd_m(cxd, CXD_SW_XRST0, 0x00, 0x03);

	cxd_m(cxd, CXD_OSC_SEL, osc48 ? 0x11 : 0x01, 0x11);
	cxd_m(cxd, CXD_OSC_EN, 0x00, other);
	cxd_m(cxd, CXD_OSC_ON, 0x00, other);

	cxd_m(cxd, CXD_SW_XRST0, 0x03, 0x03);
	cxd_w(cxd, CXD_CLK_EN0, en0);
	cxd_w(cxd, CXD_CLK_EN1, en1);
	cxd_w(cxd, CXD_CLK_EN2, en2);

	cxd_m(cxd, CXD_NS_PMUTE, 0x00, 0x80);
	usleep_range(5000, 6000);
	cxd_m(cxd, CXD_SD_ENABLE, 0x04, 0x04);
	cxd_m(cxd, CXD_CODEC_EN, 0x02, 0x03);
	cxd->osc48 = osc48;
}

static int cxd3778gf_hw_params(struct snd_pcm_substream *substream,
			       struct snd_pcm_hw_params *params,
			       struct snd_soc_dai *dai)
{
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(dai->component);
	unsigned int rate = params_rate(params), mode, mask;

	switch (params_width(params)) {
	case 16:
		mask = 0xf0;
		break;
	case 24:
		mask = 0xfc;
		break;
	case 32:
		mask = 0xff;
		break;
	default:
		return -EINVAL;
	}

	if (rate <= 48000)
		mode = 0;
	else if (rate <= 96000)
		mode = 1;
	else
		mode = 2;

	/*
	 * With the amplifier still on from the last stream, silence the
	 * digital path while it is reset; prepare restores the volume.
	 */
	mutex_lock(&cxd->lock);
	if (cxd->hp_on)
		cxd_w(cxd, CXD_PLAYVOL, CXD_MUTE_CODE);
	mutex_unlock(&cxd->lock);

	cxd3778gf_set_osc(cxd, rate % 8000 == 0);

	/* Sony's change_sample_rate() */
	cxd_m(cxd, CXD_SD_ENABLE, 0x00, 0x04);
	cxd_m(cxd, CXD_CLK_EN0, 0x00, 0x01);
	cxd_m(cxd, CXD_SW_XRST0, 0x00, 0x01);
	cxd_m(cxd, CXD_SD1_MODE, mode, 0x07);
	cxd_m(cxd, CXD_SW_XRST0, 0x01, 0x01);
	cxd_m(cxd, CXD_CLK_EN0, 0x01, 0x01);
	cxd_m(cxd, CXD_SD_ENABLE, 0x04, 0x04);

	cxd_w(cxd, CXD_SD1_MASK, mask);
	return 0;
}

static int cxd3778gf_prepare(struct snd_pcm_substream *substream,
			     struct snd_soc_dai *dai)
{
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(dai->component);

	/* BCK and LRCK out: the codec is the clock master */
	cxd_m(cxd, CXD_SD_ENABLE, 0x00, 0x01);
	cxd_m(cxd, CXD_CLK_OUTPUT, 0x11, 0x11);
	cxd_m(cxd, CXD_SD_ENABLE, 0x01, 0x01);

	mutex_lock(&cxd->lock);
	cancel_delayed_work(&cxd->hp_off_work);
	cxd->streaming = true;
	if (!cxd->hp_on) {
		cxd_w(cxd, CXD_SR_PLAY3, 0x7f);
		cxd3778gf_hp_on(cxd);
		cxd3778gf_unmute(cxd);
	} else if (cxd->have_vol) {
		/* on for the tuner: hw_params may have muted the stream */
		cxd3778gf_apply_volume(cxd);
	}
	mutex_unlock(&cxd->lock);
	return 0;
}

/* Mute and power the amplifier down, unless a stream or the tuner uses it */
static void cxd3778gf_hp_idle(struct cxd3778gf *cxd)
{
	lockdep_assert_held(&cxd->lock);
	if (cxd->hp_on && !cxd->streaming && !cxd->tuner_on) {
		cxd3778gf_mute(cxd);
		cxd3778gf_hp_off(cxd);
		cxd_w(cxd, CXD_SR_PLAY3, 0x01);
	}
}

static void cxd3778gf_hp_off_work(struct work_struct *work)
{
	struct cxd3778gf *cxd = container_of(to_delayed_work(work),
					     struct cxd3778gf, hp_off_work);

	mutex_lock(&cxd->lock);
	cxd3778gf_hp_idle(cxd);
	mutex_unlock(&cxd->lock);
}

static void cxd3778gf_shutdown(struct snd_pcm_substream *substream,
			       struct snd_soc_dai *dai)
{
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(dai->component);

	mutex_lock(&cxd->lock);
	cxd->streaming = false;
	/*
	 * A player closes the PCM between tracks: powering the amplifier
	 * down and up again each time is a mute, a pause and a ramp back in
	 * on every track change. Keep it on for a while instead, as ASoC's
	 * pmdown_time does for DAPM; the tuner keeps it on regardless.
	 */
	if (cxd->hp_on && !cxd->tuner_on)
		mod_delayed_work(system_wq, &cxd->hp_off_work,
				 msecs_to_jiffies(hp_off_delay_ms));
	mutex_unlock(&cxd->lock);
	cxd_m(cxd, CXD_CLK_OUTPUT, 0x00, 0x11);
}

static int cxd3778gf_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	if ((fmt & SND_SOC_DAIFMT_FORMAT_MASK) != SND_SOC_DAIFMT_I2S ||
	    (fmt & SND_SOC_DAIFMT_CLOCK_PROVIDER_MASK) != SND_SOC_DAIFMT_CBP_CFP)
		return -EINVAL;
	return 0;
}

static const struct snd_soc_dai_ops cxd3778gf_dai_ops = {
	.hw_params	= cxd3778gf_hw_params,
	.prepare	= cxd3778gf_prepare,
	.shutdown	= cxd3778gf_shutdown,
	.set_fmt	= cxd3778gf_set_fmt,
};

static struct snd_soc_dai_driver cxd3778gf_dai = {
	.name = "cxd3778gf-hifi",
	.playback = {
		.stream_name = "Playback",
		.channels_min = 2,
		.channels_max = 2,
		.rates = SNDRV_PCM_RATE_44100 | SNDRV_PCM_RATE_48000 |
			 SNDRV_PCM_RATE_88200 | SNDRV_PCM_RATE_96000 |
			 SNDRV_PCM_RATE_176400 | SNDRV_PCM_RATE_192000,
		.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S24_LE |
			   SNDRV_PCM_FMTBIT_S32_LE,
	},
	.ops = &cxd3778gf_dai_ops,
};

static int cxd3778gf_vol_info(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = VOL_STEPS - 1;
	return 0;
}

static int cxd3778gf_vol_get(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);

	ucontrol->value.integer.value[0] = cxd->volume;
	return 0;
}

static int cxd3778gf_vol_put(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);
	long v = ucontrol->value.integer.value[0];

	if (v < 0 || v >= VOL_STEPS)
		return -EINVAL;

	mutex_lock(&cxd->lock);
	if (v == cxd->volume) {
		mutex_unlock(&cxd->lock);
		return 0;
	}
	cxd->volume = v;
	if (cxd->hp_on && cxd->have_vol)
		cxd3778gf_apply_volume(cxd);
	mutex_unlock(&cxd->lock);
	return 1;
}

static int cxd3778gf_mode_info(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_info *uinfo)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);

	return snd_ctl_enum_info(uinfo, 1, cxd->num_modes, cxd->mode_texts);
}

static int cxd3778gf_mode_get(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);

	ucontrol->value.enumerated.item[0] = cxd->mode;
	return 0;
}

/*
 * A new table changes the amplifier gain at the same step: switch it
 * muted, as Sony's mute order runs, so the step in level does not click.
 */
static int cxd3778gf_mode_put(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);
	unsigned int m = ucontrol->value.enumerated.item[0];

	if (m >= cxd->num_modes)
		return -EINVAL;

	mutex_lock(&cxd->lock);
	if (m == cxd->mode) {
		mutex_unlock(&cxd->lock);
		return 0;
	}
	if (cxd->hp_on)
		cxd3778gf_mute(cxd);
	memcpy(cxd->vol_table, cxd->modes[m], VOL_TABLE_SIZE);
	cxd->mode = m;
	if (cxd->hp_on)
		cxd3778gf_unmute(cxd);
	mutex_unlock(&cxd->lock);
	return 1;
}

static int cxd3778gf_tuner_get(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);

	ucontrol->value.integer.value[0] = cxd->tuner_on;
	return 0;
}

/*
 * The FM tuner plays through the headphone output with no stream: turn
 * the amplifier on for it, and off with it when nothing else plays.
 */
static int cxd3778gf_tuner_put(struct snd_kcontrol *kcontrol,
			       struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);
	bool on = ucontrol->value.integer.value[0];

	mutex_lock(&cxd->lock);
	if (on == cxd->tuner_on) {
		mutex_unlock(&cxd->lock);
		return 0;
	}
	if (on) {
		cxd3778gf_tuner_path(cxd, true);
		cxd->tuner_on = true;
		if (!cxd->hp_on) {
			cxd_w(cxd, CXD_SR_PLAY3, 0x7f);
			cxd3778gf_hp_on(cxd);
			cxd3778gf_unmute(cxd);
		} else if (cxd->have_vol) {
			cxd3778gf_apply_volume(cxd);
		}
	} else {
		cxd->tuner_on = false;
		cxd_w(cxd, CXD_AINVOL, CXD_MUTE_CODE);
		if (cxd->hp_on && !cxd->streaming) {
			cxd3778gf_mute(cxd);
			cxd3778gf_hp_off(cxd);
			cxd_w(cxd, CXD_SR_PLAY3, 0x01);
		}
		cxd3778gf_tuner_path(cxd, false);
	}
	mutex_unlock(&cxd->lock);
	return 1;
}

static int cxd3778gf_eq_info(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER64;
	uinfo->count = EQ_VALUES;
	uinfo->value.integer64.min = -EQ_MAX - 1;
	uinfo->value.integer64.max = EQ_MAX;
	return 0;
}

static int cxd3778gf_eq_get(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);
	int i;

	mutex_lock(&cxd->lock);
	for (i = 0; i < EQ_VALUES; i++)
		ucontrol->value.integer64.value[i] = cxd->eq[i];
	mutex_unlock(&cxd->lock);
	return 0;
}

/*
 * Reloading switches the EQ off for the write: silence the digital input
 * meanwhile, so the jump between filters does not click.
 */
static int cxd3778gf_eq_put(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *c = snd_kcontrol_chip(kcontrol);
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(c);
	s64 eq[EQ_VALUES], old[EQ_VALUES];
	int i, ret;

	for (i = 0; i < EQ_VALUES; i++)
		eq[i] = ucontrol->value.integer64.value[i];
	if (!cxd3778gf_eq_valid(eq))
		return -EINVAL;

	mutex_lock(&cxd->lock);
	if (!memcmp(eq, cxd->eq, sizeof(eq))) {
		mutex_unlock(&cxd->lock);
		return 0;
	}
	memcpy(old, cxd->eq, sizeof(old));
	memcpy(cxd->eq, eq, sizeof(eq));

	if (cxd->hp_on) {
		cxd_w(cxd, CXD_PLAYVOL, CXD_MUTE_CODE);
		cxd_w(cxd, CXD_AINVOL, CXD_MUTE_CODE);
		msleep(30);
	}
	ret = cxd3778gf_load_tone(cxd);
	if (ret) {
		memcpy(cxd->eq, old, sizeof(old));
		cxd3778gf_load_tone(cxd);
	}
	if (cxd->hp_on && cxd->have_vol)
		cxd3778gf_apply_volume(cxd);
	mutex_unlock(&cxd->lock);
	return ret ? ret : 1;
}

static const struct snd_kcontrol_new cxd3778gf_controls[] = {
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Headphone Playback Volume",
		.info = cxd3778gf_vol_info,
		.get = cxd3778gf_vol_get,
		.put = cxd3778gf_vol_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Headphone Gain Mode",
		.info = cxd3778gf_mode_info,
		.get = cxd3778gf_mode_get,
		.put = cxd3778gf_mode_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Tuner Playback Switch",
		.info = snd_ctl_boolean_mono_info,
		.get = cxd3778gf_tuner_get,
		.put = cxd3778gf_tuner_put,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "DAC EQ Coefficients",
		.info = cxd3778gf_eq_info,
		.get = cxd3778gf_eq_get,
		.put = cxd3778gf_eq_put,
	},
};

/*
 * The output stages are sequenced by the DAI ops (prepare/shutdown), so
 * DAPM only needs a complete path from the playback stream to an output
 * endpoint: without one it keeps the CPU side of the link (the AFE
 * interconnect) powered down and no data reaches SDIN1.
 */
static const struct snd_soc_dapm_widget cxd3778gf_widgets[] = {
	SND_SOC_DAPM_AIF_IN("SDIN1", "Playback", 0, SND_SOC_NOPM, 0, 0),
	SND_SOC_DAPM_OUTPUT("HPOUT"),
};

static const struct snd_soc_dapm_route cxd3778gf_routes[] = {
	{ "HPOUT", NULL, "SDIN1" },
};

/* A power-off still waiting is done before the system sleeps */
static int cxd3778gf_suspend(struct snd_soc_component *component)
{
	struct cxd3778gf *cxd = snd_soc_component_get_drvdata(component);

	if (cancel_delayed_work_sync(&cxd->hp_off_work)) {
		mutex_lock(&cxd->lock);
		cxd3778gf_hp_idle(cxd);
		mutex_unlock(&cxd->lock);
	}
	return 0;
}

static const struct snd_soc_component_driver cxd3778gf_component = {
	.suspend = cxd3778gf_suspend,
	.dapm_widgets = cxd3778gf_widgets,
	.num_dapm_widgets = ARRAY_SIZE(cxd3778gf_widgets),
	.dapm_routes = cxd3778gf_routes,
	.num_dapm_routes = ARRAY_SIZE(cxd3778gf_routes),
	.controls = cxd3778gf_controls,
	.num_controls = ARRAY_SIZE(cxd3778gf_controls),
	.endianness = 1,
};

/*
 * The volume tables: a bare table (one mode, "Default") or the CXDV
 * container. Anything else leaves the output muted.
 */
static int cxd3778gf_load_tables(struct cxd3778gf *cxd, const u8 *d,
				 size_t size)
{
	u32 version, count, reserved;
	int i;

	if (size == VOL_TABLE_SIZE) {
		cxd->modes = devm_kmemdup(cxd->dev, d, size, GFP_KERNEL);
		if (!cxd->modes)
			return -ENOMEM;
		strscpy(cxd->mode_names[0], "Default", VOL_NAME_LEN);
		cxd->num_modes = 1;
		goto done;
	}

	if (size < VOL_HDR_SIZE || memcmp(d, "CXDV", 4))
		return -EINVAL;
	version = get_unaligned_le32(d + 4);
	count = get_unaligned_le32(d + 8);
	reserved = get_unaligned_le32(d + 12);
	if (version != 1 || reserved || count < 1 || count > VOL_MAX_MODES ||
	    size != VOL_HDR_SIZE + count * (VOL_NAME_LEN + VOL_TABLE_SIZE))
		return -EINVAL;

	cxd->modes = devm_kcalloc(cxd->dev, count, VOL_TABLE_SIZE, GFP_KERNEL);
	if (!cxd->modes)
		return -ENOMEM;
	d += VOL_HDR_SIZE;
	for (i = 0; i < count; i++) {
		const u8 *name = d, *table = d + VOL_NAME_LEN;

		if (!memchr(name, 0, VOL_NAME_LEN) || !name[0])
			return -EINVAL;
		strscpy(cxd->mode_names[i], name, VOL_NAME_LEN);
		memcpy(cxd->modes[i], table, VOL_TABLE_SIZE);
		d += VOL_NAME_LEN + VOL_TABLE_SIZE;
	}
	cxd->num_modes = count;
done:
	for (i = 0; i < cxd->num_modes; i++)
		cxd->mode_texts[i] = cxd->mode_names[i];
	memcpy(cxd->vol_table, cxd->modes[0], VOL_TABLE_SIZE);
	cxd->mode = 0;
	return 0;
}

static void cxd3778gf_disable(void *data)
{
	struct cxd3778gf *cxd = data;

	cancel_delayed_work_sync(&cxd->hp_off_work);
	cxd3778gf_power_off(cxd);
}

static int cxd3778gf_i2c_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	const struct firmware *fw;
	struct cxd3778gf *cxd;
	unsigned int id, rev;
	int ret;

	cxd = devm_kzalloc(dev, sizeof(*cxd), GFP_KERNEL);
	if (!cxd)
		return -ENOMEM;
	cxd->dev = dev;
	cxd->volume = VOL_DEFAULT;
	cxd3778gf_eq_flat(cxd->eq);
	mutex_init(&cxd->lock);
	INIT_DELAYED_WORK(&cxd->hp_off_work, cxd3778gf_hp_off_work);
	/* until a table loads, the mode control offers one (muted) item */
	strscpy(cxd->mode_names[0], "Default", VOL_NAME_LEN);
	cxd->mode_texts[0] = cxd->mode_names[0];
	cxd->num_modes = 1;
	cxd->lr_reverse = of_property_read_bool(dev->of_node,
						"sony,lr-reverse");
	i2c_set_clientdata(client, cxd);

	cxd->regmap = devm_regmap_init_i2c(client, &cxd3778gf_regmap);
	if (IS_ERR(cxd->regmap))
		return PTR_ERR(cxd->regmap);

	/* the reset and mute GPIOs are active low: assert both at once */
	cxd->mute = devm_gpiod_get(dev, "mute", GPIOD_OUT_HIGH);
	if (IS_ERR(cxd->mute))
		return PTR_ERR(cxd->mute);
	cxd->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(cxd->reset))
		return PTR_ERR(cxd->reset);
	cxd->vl_en = devm_gpiod_get(dev, "vl-enable", GPIOD_OUT_LOW);
	if (IS_ERR(cxd->vl_en))
		return PTR_ERR(cxd->vl_en);
	cxd->avdd_en = devm_gpiod_get(dev, "avdd-enable", GPIOD_OUT_LOW);
	if (IS_ERR(cxd->avdd_en))
		return PTR_ERR(cxd->avdd_en);
	cxd->ldo_en = devm_gpiod_get(dev, "ldo-enable", GPIOD_OUT_LOW);
	if (IS_ERR(cxd->ldo_en))
		return PTR_ERR(cxd->ldo_en);

	cxd->supplies[0].supply = "vibr";
	cxd->supplies[1].supply = "vmch";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(cxd->supplies),
				      cxd->supplies);
	if (ret)
		return ret;

	ret = firmware_request_nowarn(&fw, VOL_FW, dev);
	if (!ret) {
		ret = cxd3778gf_load_tables(cxd, fw->data, fw->size);
		release_firmware(fw);
		if (ret == -ENOMEM)
			return ret;
		if (!ret) {
			cxd->have_vol = true;
		} else {
			strscpy(cxd->mode_names[0], "Default", VOL_NAME_LEN);
			cxd->num_modes = 1;
		}
	}
	if (!cxd->have_vol)
		dev_warn(dev, "no usable volume table %s: output stays muted\n",
			 VOL_FW);
	else
		dev_info(dev, "%d gain mode(s), default \"%s\"\n",
			 cxd->num_modes, cxd->mode_names[0]);

	ret = cxd3778gf_power_on(cxd);
	if (ret)
		return dev_err_probe(dev, ret, "power on\n");
	ret = devm_add_action_or_reset(dev, cxd3778gf_disable, cxd);
	if (ret)
		return ret;

	ret = regmap_read(cxd->regmap, CXD_DEVICE_ID, &id);
	if (!ret)
		ret = regmap_read(cxd->regmap, CXD_REVISION_ID, &rev);
	if (ret)
		return dev_err_probe(dev, ret, "no answer from the codec\n");
	if (id != 0x2b)
		return dev_err_probe(dev, -ENODEV, "device id 0x%02x\n", id);
	dev_info(dev, "revision 0x%02x\n", rev);

	cxd3778gf_init_chip(cxd);
	ret = cxd3778gf_load_tone(cxd);
	if (ret)
		return dev_err_probe(dev, ret, "tone RAM\n");

	return devm_snd_soc_register_component(dev, &cxd3778gf_component,
					       &cxd3778gf_dai, 1);
}

static const struct of_device_id cxd3778gf_of_match[] = {
	{ .compatible = "sony,cxd3778gf" },
	{ }
};
MODULE_DEVICE_TABLE(of, cxd3778gf_of_match);

static struct i2c_driver cxd3778gf_i2c_driver = {
	.driver = {
		.name = "cxd3778gf",
		.of_match_table = cxd3778gf_of_match,
	},
	.probe = cxd3778gf_i2c_probe,
};
module_i2c_driver(cxd3778gf_i2c_driver);

MODULE_DESCRIPTION("Sony CXD3778GF audio codec driver");
MODULE_FIRMWARE(VOL_FW);
MODULE_LICENSE("GPL");
