// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2023 Amlogic, Inc. All rights reserved.
 */
#include <linux/version.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <media/media-entity.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>
#include <linux/of_platform.h>
#include <linux/of_graph.h>

#include "../aml-sensor-ctrls.h"

#define OV08A10_XVCLK_FREQ			24000000
#define MIPI_FREQ_1440M				1440000000ULL
#define MIPI_FREQ_848M				848000000ULL

#define OV08A10_REG_AGAIN_L			0x3508
#define OV08A10_GAIN_MIN			128
#define OV08A10_GAIN_MAX			1984
#define OV08A10_GAIN_STEP			1
#define OV08A10_GAIN_DEFAULT		128
#define OV08A10_FETCH_AGAIN_H(val)	(((val) >> 8) & 0x3F)
#define OV08A10_FETCH_AGAIN_L(val)	((val) & 0xFF)
#define OV08A10_REG_EXPOSURE_L		0x3501
#define OV08A10_EXPOSURE_MIN		8
#define OV08A10_EXPOSURE_STEP		1
#define OV08A10_FETCH_EXP_H(val)	(((val) >> 8) & 0xFF)
#define OV08A10_FETCH_EXP_L(val)	((val) & 0xFF)
#define OV08A10_REG_VTS_H		0x380e
#define OV08A10_REG_VTS_L		0x380f
/* ISP needs 0x30 blank lines to update registers. */
#define OV08A10_VBLANK_MIN		0x30
#ifndef OV08A10_ID
#define OV08A10_ID					0x530841
#endif
#define OV08A10_SLAVE_ID			0x0036

struct ov08a10_regval {
	u16 reg;
	u8 val;
};

struct ov08a10_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 link_freq_index;
	u32 bpp;
	const struct ov08a10_regval *reg_list;
	u32 data_size;
};

enum ov08a10_color_bar_mode {
	OV08A10_COLOR_BAR_MODE_NONE,
	OV08A10_COLOR_BAR_MODE_TYPE1,
	OV08A10_COLOR_BAR_MODE_TYPE2,
	OV08A10_COLOR_BAR_MODE_TYPE3,
	OV08A10_COLOR_BAR_MODE_TYPE4,
};

struct aml_sensor_debugfs;

struct ov08a10 {
	int index;
	struct device *dev;
	struct clk *xclk;
	struct regmap *regmap;
	u8 nlanes;
	u8 bpp;
	enum sensor_image_mode img_mode;

	struct i2c_client *client;
	struct v4l2_subdev sd;
	struct v4l2_fwnode_endpoint ep;
	struct media_pad pad;
	struct v4l2_mbus_framefmt current_format;
	const struct ov08a10_mode *current_mode;

	// struct sensor_gpio *gpio;
	void *sdrv;

	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *gain;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *image_mode;
	struct v4l2_ctrl *data_lanes;

	int status;
	struct mutex lock;
	struct gpio_desc *pwdn_gpio;
	struct gpio_desc *rst_gpio;
	struct gpio_desc *ircut_gpio;
	u8 color_bar_mode;

	struct aml_sensor_debugfs *dbg;
};

struct ov08a10_pixfmt {
	u32 code;
	u32 min_width;
	u32 max_width;
	u32 min_height;
	u32 max_height;
	u8 bpp;
};

static const struct ov08a10_pixfmt ov08a10_formats[] = {
	{ MEDIA_BUS_FMT_SBGGR10_1X10, 720, 3840, 720, 2160, 10 },
};

static const struct regmap_config ov08a10_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_NONE,
};

#include "ov08a10_scg_10bit_3840x2160_60fps_dphy_regs.h"
#include "ov08a10_scg_10bit_3840x2160_30fps_dphy_regs.h"
#include "ov08a10_hcg_10bit_3840x2160_30fps_dphy_regs.h"
#include "ov08a10_hcg_10bit_3840x2160_15fps_dphy_regs.h"

extern int ov08a10_init(struct i2c_client *client, void *sdrv);
extern int ov08a10_deinit(struct i2c_client *client);
extern int ov08a10_sensor_id(struct i2c_client *client);
extern int ov08a10_power_on(struct ov08a10 *sdrv);
extern int ov08a10_power_off(struct ov08a10 *sdrv);
