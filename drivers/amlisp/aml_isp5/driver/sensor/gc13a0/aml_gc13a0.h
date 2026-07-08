// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore gc13a0 Camera Sensor Driver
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

#define MIPI_FREQ_1209M					1209600000
#define PIXEL_RATE_WITH_1209M			(MIPI_FREQ_1209M / 10 * 2 * 2)

#define GC13A0_XVCLK_FREQ				24000000

/* 7-bit I2C slave address */
#define GC13A0_SLAVE_ID					0x39
#define CHIP_ID							0x13a0
#define GC13A0_REG_CHIP_ID_H			0x03f0
#define GC13A0_REG_CHIP_ID_L			0x03f1

#define GC13A0_REG_CTRL_MODE			0x0100
#define GC13A0_MODE_SW_STANDBY			0x0
#define GC13A0_MODE_STREAMING			BIT(0)

#define GC13A0_EXPOSURE_MIN				1
#define GC13A0_EXPOSURE_STEP			1
#define GC13A0_EXPOSURE_MAX				(0x0ca0 - 16)
#define GC13A0_VTS_MAX					0x7ffffa

#define GC13A0_REG_EXP_H				0x0202
#define GC13A0_REG_EXP_L				0x0203

#define GC13A0_REG_AGAIN_H				0x0204
#define GC13A0_REG_AGAIN_L				0x0205
#define GC13A0_GAIN_MIN					0x0400
#define GC13A0_GAIN_MAX					0x4000
#define GC13A0_GAIN_STEP				1
#define GC13A0_GAIN_DEFAULT				0x0400

#define GC13A0_FETCH_MSB_BYTE_EXP(VAL)	(((VAL) >> 8) & 0xFF)
#define GC13A0_FETCH_LSB_BYTE_EXP(VAL)	((VAL) & 0xFF)

#define GC13A0_FETCH_LSB_GAIN(VAL)		((VAL) & 0xFF)
#define GC13A0_FETCH_MSB_GAIN(VAL)		(((VAL) >> 8) & 0xFF)

#define GC13A0_REG_VTS					0x0340
#define GC13A0_REG_VTS_L				0x0341
/* ISP needs 0x30 blank lines to update registers. */
#define GC13A0_VBLANK_MIN				0x30

#define REG_NULL						0xFFFF

#define GC13A0_LANES					4

#define GC13A0_NAME						"gc13a0"

/* supported_modes_dphy[] indices (see aml_gc13a0.c) */
#define GC13A0_MODE_SCG_30FPS			0

struct gc13a0_regval {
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

struct gc13a0_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	const struct gc13a0_regval *reg_list;
	u32 data_size;
};

enum gc13a0_color_bar_mode {
	GC13A0_COLOR_BAR_MODE_NONE,
	GC13A0_COLOR_BAR_MODE_TYPE1,
	GC13A0_COLOR_BAR_MODE_TYPE2,
	GC13A0_COLOR_BAR_MODE_TYPE3,
	GC13A0_COLOR_BAR_MODE_TYPE4,
};

struct gc13a0 {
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
	const struct gc13a0_mode *cur_mode;
	const struct gc13a0_mode *support_modes;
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

#define to_gc13a0(sd) container_of(sd, struct gc13a0, subdev)

/* Mode 0: SCG 4208x3120 30fps 4lane */
#include "gc13a0_scg_10bit_4208x3120_30fps_dphy_regs.h"

static const struct regmap_config gc13a0_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int gc13a0_init(struct i2c_client *client, void *sdrv);
extern int gc13a0_deinit(struct i2c_client *client);
extern int gc13a0_sensor_id(struct i2c_client *client);
extern int gc13a0_power_on(struct gc13a0 *sdrv);
extern int gc13a0_power_off(struct gc13a0 *sdrv);
extern int gc13a0_power_suspend(struct device *dev);
extern int gc13a0_power_resume(struct device *dev);

