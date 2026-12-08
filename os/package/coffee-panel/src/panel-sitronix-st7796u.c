// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sitronix ST7796U panel of the Mahlkönig E64 WS grinder: 320 x 480,
 * pixels from the STM32MP151A's LTDC over a 16-bit parallel RGB bus,
 * commands over a bit-banged SPI bus in 9-bit words, the first bit of
 * each word saying command (0) or parameter (1), as no D/C line is wired.
 *
 * Modelled on Linux's panel-sitronix-st7789v.c. Every value comes from
 * the vendor's own driver in the grinder's stock kernel 5.10.116, read
 * from its decompiled text and its disassembly; the function and the
 * address it was read at are named beside each value.
 */

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/media-bus-format.h>
#include <linux/module.h>
#include <linux/regulator/consumer.h>
#include <linux/spi/spi.h>

#include <video/mipi_display.h>

#include <drm/drm_connector.h>
#include <drm/drm_device.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

/* Commands of the ST7796 beyond the DCS set. */
#define ST7796_INVCTR	0xb4	/* display inversion control */
#define ST7796_DFC	0xb6	/* display function control */
#define ST7796_EM	0xb7	/* entry mode set */
#define ST7796_PWR1	0xc0	/* power control 1 */
#define ST7796_PWR2	0xc1	/* power control 2 */
#define ST7796_PWR3	0xc2	/* power control 3 */
#define ST7796_VCMPCTL	0xc5	/* VCOM control */
#define ST7796_PGC	0xe0	/* positive gamma control */
#define ST7796_NGC	0xe1	/* negative gamma control */
#define ST7796_DOCA	0xe8	/* display output control adjust */
#define ST7796_CSCON	0xf0	/* command set control */

#define ST7796_PREFIX_COMMAND	0
#define ST7796_PREFIX_DATA	1

struct st7796u {
	struct drm_panel panel;
	struct spi_device *spi;
	struct gpio_desc *reset;
	struct regulator *power;
};

static inline struct st7796u *panel_to_st7796u(struct drm_panel *panel)
{
	return container_of(panel, struct st7796u, panel);
}

/*
 * One 9-bit word per transfer, the prefix bit above the byte, as the
 * vendor's st7796u_spi_write @ c05725bc sends it (len 2, bits_per_word 9).
 */
static int st7796u_spi_write(struct st7796u *ctx, unsigned int prefix, u8 byte)
{
	u16 txbuf = ((prefix & 1) << 8) | byte;
	struct spi_transfer xfer = {
		.tx_buf = &txbuf,
		.len = sizeof(txbuf),
	};

	return spi_sync_transfer(ctx->spi, &xfer, 1);
}

static int st7796u_command(struct st7796u *ctx, u8 cmd, const u8 *params,
			   size_t len)
{
	size_t i;
	int ret;

	ret = st7796u_spi_write(ctx, ST7796_PREFIX_COMMAND, cmd);
	for (i = 0; !ret && i < len; i++)
		ret = st7796u_spi_write(ctx, ST7796_PREFIX_DATA, params[i]);

	return ret;
}

#define st7796u_cmd(ctx, cmd, ...) ({					\
	static const u8 p_[] = { __VA_ARGS__ };				\
	st7796u_command(ctx, cmd, p_, sizeof(p_));			\
})

/*
 * The mode of default_mode @ c0a5fff0 in the vendor's kernel (the
 * drm_display_mode beside st7796u_drm_funcs @ c0a60060): 13 MHz,
 * 458 x 496 in all, about 57 Hz. Its flags are 0, so HSYNC and VSYNC are
 * active low on the LTDC.
 */
static const struct drm_display_mode st7796u_mode = {
	.clock = 13000,
	.hdisplay = 320,
	.hsync_start = 320 + 50,
	.hsync_end = 320 + 50 + 50,
	.htotal = 320 + 50 + 50 + 38,
	.vdisplay = 480,
	.vsync_start = 480 + 4,
	.vsync_end = 480 + 4 + 4,
	.vtotal = 480 + 4 + 4 + 8,
	.flags = 0,
};

/* st7796u_get_modes @ c05724d4: the bus format and flags it sets. */
static const u32 st7796u_bus_format = MEDIA_BUS_FMT_RGB565_1X16;

static int st7796u_get_modes(struct drm_panel *panel,
			     struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &st7796u_mode);
	if (!mode) {
		dev_err(panel->dev, "failed to add mode %ux%u@%u\n",
			st7796u_mode.hdisplay, st7796u_mode.vdisplay,
			drm_mode_vrefresh(&st7796u_mode));
		return -ENOMEM;
	}

	drm_mode_set_name(mode);
	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	drm_mode_probed_add(connector, mode);

	/* st7796u_get_modes @ c05724d4: 41 mm, 31 mm, 6 bits, DE high. */
	connector->display_info.width_mm = 41;
	connector->display_info.height_mm = 31;
	connector->display_info.bpc = 6;
	connector->display_info.bus_flags = DRM_BUS_FLAG_DE_HIGH;
	drm_display_info_set_bus_formats(&connector->display_info,
					 &st7796u_bus_format, 1);

	return 1;
}

/*
 * st7796u_prepare @ c05727b8: power, reset, sleep out, then the
 * initialisation, every command and parameter in the vendor's order.
 */
static int st7796u_init(struct st7796u *ctx)
{
	int ret;

	ret = st7796u_cmd(ctx, MIPI_DCS_EXIT_SLEEP_MODE);
	if (ret)
		return ret;
	msleep(120);

#define CMD(...) do {						\
		ret = st7796u_cmd(ctx, __VA_ARGS__);		\
		if (ret)					\
			return ret;				\
	} while (0)

	/* Unlock the extended command set: part 1, part 2. */
	CMD(ST7796_CSCON, 0xc3);
	CMD(ST7796_CSCON, 0x96);
	/* Memory access: MX, BGR. */
	CMD(MIPI_DCS_SET_ADDRESS_MODE, 0x48);
	/* 16 bits a pixel on the RGB and on the command interface. */
	CMD(MIPI_DCS_SET_PIXEL_FORMAT, 0x55);
	/* 1-dot inversion. */
	CMD(ST7796_INVCTR, 0x01);
	/* Display function control; 0x3b: (0x3b + 1) * 8 = 480 lines. */
	CMD(ST7796_DFC, 0x20, 0x02, 0x3b);
	CMD(ST7796_EM, 0xc6);
	CMD(ST7796_PWR1, 0x80, 0x64);
	CMD(ST7796_PWR2, 0x13);
	CMD(ST7796_PWR3, 0xa7);
	CMD(ST7796_VCMPCTL, 0x08);
	CMD(ST7796_DOCA, 0x40, 0x8a, 0x00, 0x00, 0x29, 0x19, 0xa5, 0x33);
	CMD(ST7796_PGC, 0xf0, 0x06, 0x0b, 0x07, 0x06, 0x05, 0x2e,
	    0x33, 0x47, 0x3a, 0x17, 0x16, 0x2e, 0x31);
	CMD(ST7796_NGC, 0xf0, 0x09, 0x0d, 0x09, 0x08, 0x23, 0x2e,
	    0x33, 0x46, 0x38, 0x13, 0x13, 0x2c, 0x32);
	/* Lock the extended command set again: part 1, part 2. */
	CMD(ST7796_CSCON, 0x3c);
	CMD(ST7796_CSCON, 0x69);
	/* Tearing effect line on, V-blank only. */
	CMD(MIPI_DCS_SET_TEAR_ON, 0x00);
	CMD(MIPI_DCS_ENTER_INVERT_MODE);
	/* The vendor's prepare ends with display on, before enable sends it again. */
	CMD(MIPI_DCS_SET_DISPLAY_ON);

#undef CMD

	return 0;
}

static int st7796u_prepare(struct drm_panel *panel)
{
	struct st7796u *ctx = panel_to_st7796u(panel);
	int ret;

	ret = regulator_enable(ctx->power);
	if (ret)
		return ret;

	/*
	 * st7796u_prepare @ c05727b8: the line high for 30 ms, low for
	 * 30 ms, high, then 120 ms. The reset is active low, so here the
	 * logical value 1 is the panel held in reset.
	 */
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(30);
	gpiod_set_value_cansleep(ctx->reset, 1);
	msleep(30);
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(120);

	ret = st7796u_init(ctx);
	if (ret) {
		dev_err(panel->dev, "initialisation failed: %d\n", ret);
		regulator_disable(ctx->power);
	}

	return ret;
}

/* st7796u_enable @ c05726cc: display on. */
static int st7796u_enable(struct drm_panel *panel)
{
	return st7796u_cmd(panel_to_st7796u(panel), MIPI_DCS_SET_DISPLAY_ON);
}

/* st7796u_disable @ c05726b4: display off. */
static int st7796u_disable(struct drm_panel *panel)
{
	return st7796u_cmd(panel_to_st7796u(panel), MIPI_DCS_SET_DISPLAY_OFF);
}

/* st7796u_unprepare @ c057267c: sleep in, then the power off. */
static int st7796u_unprepare(struct drm_panel *panel)
{
	struct st7796u *ctx = panel_to_st7796u(panel);
	int ret;

	ret = st7796u_cmd(ctx, MIPI_DCS_ENTER_SLEEP_MODE);
	if (ret)
		dev_warn(panel->dev, "sleep in failed: %d\n", ret);

	regulator_disable(ctx->power);

	return 0;
}

static const struct drm_panel_funcs st7796u_funcs = {
	.disable = st7796u_disable,
	.enable = st7796u_enable,
	.get_modes = st7796u_get_modes,
	.prepare = st7796u_prepare,
	.unprepare = st7796u_unprepare,
};

/* st7796u_probe @ c05726d8: a DPI connector, "power", "reset", a backlight. */
static int st7796u_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct st7796u *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(dev, struct st7796u, panel, &st7796u_funcs,
				   DRM_MODE_CONNECTOR_DPI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);

	spi_set_drvdata(spi, ctx);
	ctx->spi = spi;

	spi->bits_per_word = 9;
	ret = spi_setup(spi);
	if (ret < 0)
		return dev_err_probe(dev, ret, "failed to set up the SPI bus\n");

	ctx->power = devm_regulator_get(dev, "power");
	if (IS_ERR(ctx->power))
		return dev_err_probe(dev, PTR_ERR(ctx->power),
				     "failed to get the power supply\n");

	/* Out of reset at probe, as the vendor's GPIOD_OUT_HIGH on an active-high line. */
	ctx->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_LOW);
	if (IS_ERR(ctx->reset))
		return dev_err_probe(dev, PTR_ERR(ctx->reset),
				     "failed to get the reset line\n");

	ret = drm_panel_of_backlight(&ctx->panel);
	if (ret)
		return dev_err_probe(dev, ret, "failed to get the backlight\n");

	drm_panel_add(&ctx->panel);

	return 0;
}

static void st7796u_remove(struct spi_device *spi)
{
	struct st7796u *ctx = spi_get_drvdata(spi);

	drm_panel_remove(&ctx->panel);
}

static const struct spi_device_id st7796u_spi_id[] = {
	{ "st7796u" },
	{ }
};
MODULE_DEVICE_TABLE(spi, st7796u_spi_id);

/* st7796u_of_match @ c0a60078. */
static const struct of_device_id st7796u_of_match[] = {
	{ .compatible = "sitronix,st7796u" },
	{ }
};
MODULE_DEVICE_TABLE(of, st7796u_of_match);

static struct spi_driver st7796u_driver = {
	.probe = st7796u_probe,
	.remove = st7796u_remove,
	.id_table = st7796u_spi_id,
	.driver = {
		.name = "panel-sitronix-st7796u",
		.of_match_table = st7796u_of_match,
	},
};
module_spi_driver(st7796u_driver);

MODULE_DESCRIPTION("Sitronix ST7796U panel of the Mahlkoenig E64 WS");
MODULE_LICENSE("GPL");
