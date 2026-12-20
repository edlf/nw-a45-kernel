// SPDX-License-Identifier: GPL-2.0
/*
 * Himax HX8379C based 480x800 MIPI DSI panel, as in the Sony NW-A40 series
 * Walkman. The init sequence and timings come from Sony's
 * hx8379c_dsi_xxx.c LCM driver.
 */

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <linux/reset.h>

#include <video/mipi_display.h>

#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_of.h>
#include <drm/drm_panel.h>
#include <drm/drm_probe_helper.h>

#define HX8379C_CMD_SETPOWER	0xb1
#define HX8379C_CMD_SETDISP	0xb2
#define HX8379C_CMD_SETCYC	0xb4
#define HX8379C_CMD_SETVCOM	0xb6
#define HX8379C_CMD_SETEXTC	0xb9
#define HX8379C_CMD_SETTCON	0xc7
#define HX8379C_CMD_SETPANEL	0xcc
#define HX8379C_CMD_SETOFFSET	0xd2
#define HX8379C_CMD_SETGIP0	0xd3
#define HX8379C_CMD_SETGIP1	0xd5
#define HX8379C_CMD_SETGIP2	0xd6
#define HX8379C_CMD_SETGAMMA	0xe0
#define HX8379C_CMD_SETCE	0xe4

struct hx8379c {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct gpio_desc *reset_gpio;
	/* or a reset controller: on the NW-A45 the line is an MMSYS bit */
	struct reset_control *reset;
	struct regulator_bulk_data supplies[2];
	/* not prepared since probe: the boot loader may have left it on */
	bool from_boot;
};

static inline struct hx8379c *panel_to_hx8379c(struct drm_panel *panel)
{
	return container_of(panel, struct hx8379c, panel);
}

/*
 * The vendor driver sends the multi-byte Himax commands as generic long
 * writes and the one-byte ones as DCS short writes; keep doing that.
 */
static void hx8379c_init_sequence(struct mipi_dsi_multi_context *dsi_ctx)
{
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETEXTC,
					 0xff, 0x83, 0x79);
	mipi_dsi_msleep(dsi_ctx, 10);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETPOWER,
					 0x44, 0x18, 0x18, 0x31, 0x51, 0x50,
					 0xd0, 0xd8, 0x58, 0x80, 0x38, 0x38,
					 0xf8, 0x33, 0x32, 0x22);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETDISP,
					 0x80, 0x3c, 0x0a, 0x03, 0x70, 0x50,
					 0x11, 0x42, 0x1d);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETCYC,
					 0x02, 0x7c, 0x02, 0x7c, 0x02, 0x7c,
					 0x22, 0x86, 0x23, 0x86);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETTCON,
					 0x00, 0x00, 0x00, 0xc0);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, HX8379C_CMD_SETPANEL, 0x02);
	mipi_dsi_dcs_write_seq_multi(dsi_ctx, HX8379C_CMD_SETOFFSET, 0x77);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETGIP0,
					 0x00, 0x07, 0x00, 0x00, 0x00, 0x08,
					 0x08, 0x32, 0x10, 0x01, 0x00, 0x01,
					 0x03, 0x72, 0x03, 0x72, 0x00, 0x08,
					 0x00, 0x08, 0x33, 0x33, 0x05, 0x05,
					 0x37, 0x05, 0x05, 0x37, 0x08, 0x00,
					 0x00, 0x00, 0x0a, 0x00, 0x01, 0x01,
					 0x0f);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETGIP1,
					 0x18, 0x18, 0x18, 0x18, 0x18, 0x18,
					 0x07, 0x06, 0x05, 0x04, 0x03, 0x02,
					 0x01, 0x00, 0x18, 0x18, 0x21, 0x20,
					 0x18, 0x18, 0x19, 0x19, 0x23, 0x22,
					 0x38, 0x38, 0x78, 0x78, 0x18, 0x18,
					 0x18, 0x18, 0x00, 0x00);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETGIP2,
					 0x18, 0x18, 0x18, 0x18, 0x18, 0x18,
					 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
					 0x06, 0x07, 0x18, 0x18, 0x22, 0x23,
					 0x19, 0x19, 0x18, 0x18, 0x20, 0x21,
					 0x38, 0x38, 0x38, 0x38, 0x18, 0x18,
					 0x18, 0x18);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETGAMMA,
					 0x00, 0x01, 0x04, 0x20, 0x24, 0x3f,
					 0x11, 0x33, 0x09, 0x0a, 0x0c, 0x17,
					 0x0f, 0x12, 0x15, 0x13, 0x14, 0x0a,
					 0x15, 0x16, 0x18, 0x00, 0x01, 0x04,
					 0x20, 0x24, 0x3f, 0x11, 0x33, 0x09,
					 0x0b, 0x0c, 0x17, 0x0e, 0x11, 0x14,
					 0x13, 0x14, 0x0a, 0x15, 0x16, 0x18);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETCE,
					 0x00, 0x01);
	mipi_dsi_generic_write_seq_multi(dsi_ctx, HX8379C_CMD_SETVCOM,
					 0x5e, 0x5e);
}

static int hx8379c_prepare(struct drm_panel *panel)
{
	struct hx8379c *ctx = panel_to_hx8379c(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	if (ret)
		return ret;

	/*
	 * After a reboot the panel has kept its power (only a power-on cuts
	 * it), and the boot loader has brought it up once more: a reset
	 * pulse on a running panel left its colours wrong until the first
	 * display off/on. Take it down first as unprepare() does -- display
	 * off, sleep in -- and hold the reset line low for a while, as it
	 * stays while the screen is off.
	 */
	if (ctx->from_boot) {
		ctx->from_boot = false;
		mipi_dsi_dcs_set_display_off_multi(&dsi_ctx);
		mipi_dsi_dcs_enter_sleep_mode_multi(&dsi_ctx);
		mipi_dsi_msleep(&dsi_ctx, 120);
		dsi_ctx.accum_err = 0;	/* a panel that was off does not answer */
		if (ctx->reset_gpio) {
			gpiod_set_value_cansleep(ctx->reset_gpio, 1);
			msleep(50);
		} else if (ctx->reset) {
			reset_control_assert(ctx->reset);
			msleep(50);
		}
	}

	if (ctx->reset_gpio) {
		gpiod_set_value_cansleep(ctx->reset_gpio, 0);
		msleep(20);
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		usleep_range(100, 200);
		gpiod_set_value_cansleep(ctx->reset_gpio, 0);
		msleep(20);
	} else if (ctx->reset) {
		/*
		 * Also what brings the panel back after its reset line lost its
		 * level: an MMSYS register goes back to 0 (in reset) whenever the
		 * display power domain is switched off.
		 */
		reset_control_deassert(ctx->reset);
		msleep(20);
		reset_control_assert(ctx->reset);
		usleep_range(100, 200);
		reset_control_deassert(ctx->reset);
		msleep(20);
	} else {
		/* no reset line: the bootloader may have left it running */
		mipi_dsi_dcs_soft_reset_multi(&dsi_ctx);
		mipi_dsi_msleep(&dsi_ctx, 120);
	}

	/* the vendor driver brings it up in LP mode, before video starts */
	hx8379c_init_sequence(&dsi_ctx);
	mipi_dsi_dcs_exit_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 120);
	mipi_dsi_dcs_set_display_on_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 10);

	if (dsi_ctx.accum_err) {
		gpiod_set_value_cansleep(ctx->reset_gpio, 1);
		reset_control_assert(ctx->reset);
		regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	}
	return dsi_ctx.accum_err;
}

static int hx8379c_unprepare(struct drm_panel *panel)
{
	struct hx8379c *ctx = panel_to_hx8379c(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	mipi_dsi_dcs_set_display_off_multi(&dsi_ctx);
	mipi_dsi_dcs_enter_sleep_mode_multi(&dsi_ctx);
	mipi_dsi_msleep(&dsi_ctx, 120);

	gpiod_set_value_cansleep(ctx->reset_gpio, 1);
	reset_control_assert(ctx->reset);
	regulator_bulk_disable(ARRAY_SIZE(ctx->supplies), ctx->supplies);
	return 0;
}

/* 587 x 817 total; the vendor ran the link at 374 Mb/s per lane (~65 Hz) */
static const struct drm_display_mode hx8379c_mode = {
	.clock		= 28774,
	.hdisplay	= 480,
	.hsync_start	= 480 + 35,
	.hsync_end	= 480 + 35 + 37,
	.htotal		= 480 + 35 + 37 + 35,
	.vdisplay	= 800,
	.vsync_start	= 800 + 5,
	.vsync_end	= 800 + 5 + 2,
	.vtotal		= 800 + 5 + 2 + 10,
	.width_mm	= 40,
	.height_mm	= 67,
	.type		= DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
};

static int hx8379c_get_modes(struct drm_panel *panel,
			     struct drm_connector *connector)
{
	return drm_connector_helper_get_modes_fixed(connector, &hx8379c_mode);
}

static const struct drm_panel_funcs hx8379c_funcs = {
	.prepare	= hx8379c_prepare,
	.unprepare	= hx8379c_unprepare,
	.get_modes	= hx8379c_get_modes,
};

static int hx8379c_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct hx8379c *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct hx8379c, panel, &hx8379c_funcs,
				   DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);

	ctx->supplies[0].supply = "vcc";
	ctx->supplies[1].supply = "iovcc";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ctx->supplies),
				      ctx->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to get supplies\n");

	/* keep the panel running until prepare() resets it */
	ctx->reset_gpio = devm_gpiod_get_optional(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(ctx->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(ctx->reset_gpio),
				     "Failed to get reset GPIO\n");
	/* getting it changes nothing: the panel keeps running until prepare() */
	ctx->reset = devm_reset_control_get_optional_exclusive(dev, NULL);
	if (IS_ERR(ctx->reset))
		return dev_err_probe(dev, PTR_ERR(ctx->reset),
				     "Failed to get reset control\n");

	ret = drm_panel_of_backlight(&ctx->panel);
	if (ret)
		return ret;

	ctx->panel.prepare_prev_first = true;
	ctx->from_boot = true;

	dsi->lanes = 2;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_LPM |
			  MIPI_DSI_CLOCK_NON_CONTINUOUS;

	drm_panel_add(&ctx->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret) {
		drm_panel_remove(&ctx->panel);
		return dev_err_probe(dev, ret, "Failed to attach to DSI host\n");
	}

	return 0;
}

static void hx8379c_remove(struct mipi_dsi_device *dsi)
{
	struct hx8379c *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id hx8379c_of_match[] = {
	{ .compatible = "sony,nw-a45-panel" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, hx8379c_of_match);

static struct mipi_dsi_driver hx8379c_driver = {
	.probe	= hx8379c_probe,
	.remove	= hx8379c_remove,
	.driver	= {
		.name		= "panel-himax-hx8379c",
		.of_match_table	= hx8379c_of_match,
	},
};
module_mipi_dsi_driver(hx8379c_driver);

MODULE_DESCRIPTION("Himax HX8379C 480x800 MIPI DSI panel driver");
MODULE_LICENSE("GPL");
