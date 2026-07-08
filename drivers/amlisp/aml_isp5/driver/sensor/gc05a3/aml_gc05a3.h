// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore gc05a3 Camera Sensor Driver
 *
 * Copyright (C) 2021 Intel Corporation
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#include <linux/kernel.h>
#include <linux/uaccess.h>

#include "../aml-sensor-ctrls.h"

#define MIPI_FREQ_864M					864000000
#define PIXEL_RATE_WITH_864M			(MIPI_FREQ_864M / 10 * 2 * 2)

#define GC05A3_XVCLK_FREQ				24000000

#define GC05A3_SLAVE_ID					0x37
#define CHIP_ID							0x05a3
#define GC05A3_REG_CHIP_ID_H			0x03f0
#define GC05A3_REG_CHIP_ID_L			0x03f1

#define GC05A3_REG_CTRL_MODE			0x0100
#define GC05A3_MODE_SW_STANDBY			0x0
#define GC05A3_MODE_STREAMING			BIT(0)

#define GC05A3_EXPOSURE_MIN				1
#define GC05A3_EXPOSURE_STEP			1
#define GC05A3_EXPOSURE_MAX				(0x07f0 - 16)
#define GC05A3_VTS_MAX					0x7ffffa

#define GC05A3_REG_EXP_H				0x0202
#define GC05A3_REG_EXP_L				0x0203

#define GC05A3_REG_AGAIN_H				0x0204
#define GC05A3_REG_AGAIN_L				0x0205
#define GC05A3_GAIN_MIN					0x0400
#define GC05A3_GAIN_MAX					0x4000
#define GC05A3_GAIN_STEP				1
#define GC05A3_GAIN_DEFAULT				0x0400

#define GC05A3_FETCH_MSB_BYTE_EXP(VAL)	(((VAL) >> 8) & 0x7F)
#define GC05A3_FETCH_LSB_BYTE_EXP(VAL)	((VAL) & 0xFF)

#define GC05A3_FETCH_LSB_GAIN(VAL)		((VAL) & 0xFF)
#define GC05A3_FETCH_MSB_GAIN(VAL)		(((VAL) >> 8) & 0xFF)

#define GC05A3_REG_VTS					0x0340
#define GC05A3_REG_VTS_L				0x0341
/* ISP needs 0x30 blank lines to update registers. */
#define GC05A3_VBLANK_MIN				0x30

#define REG_NULL						0xFFFF

#define GC05A3_LANES					2

#define GC05A3_NAME						"gc05a3"

/* supported_modes_dphy[] indices (see aml_gc05a3.c) */
#define GC05A3_MODE_SCG_30FPS			0

struct gc05a3_regval {
	u16 addr;
	u8 val;
};

struct other_data {
	u32 width;
	u32 height;
	u32 bus_fmt;
	u32 data_type;
	u32 data_bit;
};

struct aml_sensor_debugfs;

struct gc05a3_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	const struct gc05a3_regval *reg_list;
	u32 data_size;
};

enum gc05a3_color_bar_mode {
	GC05A3_COLOR_BAR_MODE_NONE,
	GC05A3_COLOR_BAR_MODE_TYPE1,
	GC05A3_COLOR_BAR_MODE_TYPE2,
	GC05A3_COLOR_BAR_MODE_TYPE3,
	GC05A3_COLOR_BAR_MODE_TYPE4,
};

struct gc05a3 {
	struct device *dev;
	struct regmap *regmap;
	u8 nlanes;

	struct i2c_client *client;
	struct v4l2_subdev subdev;
	struct media_pad pad;
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *anal_gain;
	struct v4l2_ctrl *hblank;
	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *data_lanes;
	struct mutex mutex;
	bool streaming;
	bool power_on;
	struct v4l2_mbus_framefmt current_format;
	const struct gc05a3_mode *cur_mode;
	const struct gc05a3_mode *support_modes;
	u32 cfg_num;
	u32 module_index;
	enum sensor_image_mode img_mode;
	u32 img_mode_idx;
	struct v4l2_fwnode_endpoint bus_cfg;

	void *sdrv;

	struct clk *xclk;
	struct gpio_desc *pwdn_gpio;
	struct gpio_desc *rst_gpio;

	struct aml_sensor_debugfs *dbg;
	u8 color_bar_mode;
};

#define to_gc05a3(sd) container_of(sd, struct gc05a3, subdev)

/* Mode 0: SCG 2592x1944 30fps 2lane */
#include "gc05a3_scg_10bit_2592x1944_30fps_dphy_regs.h"

static const struct regmap_config gc05a3_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int gc05a3_init(struct i2c_client *client, void *sdrv);
extern int gc05a3_deinit(struct i2c_client *client);
extern int gc05a3_sensor_id(struct i2c_client *client);
extern int gc05a3_power_on(struct gc05a3 *sdrv);
extern int gc05a3_power_off(struct gc05a3 *sdrv);
extern int gc05a3_power_suspend(struct device *dev);
extern int gc05a3_power_resume(struct device *dev);
