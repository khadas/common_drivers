// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore gc02m1 Camera Sensor Driver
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

#define MIPI_FREQ_672M					672000000
#define PIXEL_RATE_WITH_672M			(MIPI_FREQ_672M / 10 * 2 * 1)

#define GC02M1_XVCLK_FREQ				24000000

#define GC02M1_SLAVE_ID					0x10
#define CHIP_ID							0x02e0
#define GC02M1_REG_CHIP_ID_H			0xf0
#define GC02M1_REG_CHIP_ID_L			0xf1

#define GC02M1_REG_PAGE_SELECT			0xfe

#define GC02M1_REG_CTRL_MODE			0x3e
#define GC02M1_MODE_SW_STANDBY			0x0
#define GC02M1_MODE_STREAMING			0x90

#define GC02M1_EXPOSURE_MIN				1
#define GC02M1_EXPOSURE_STEP			1
#define GC02M1_EXPOSURE_MAX				(0x04f4 - 16)
#define GC02M1_VTS_MAX					0x7fff

#define GC02M1_REG_EXP_H				0x03
#define GC02M1_REG_EXP_L				0x04

#define GC02M1_REG_AGAIN				0xb6
#define GC02M1_GAIN_MIN					0x00
#define GC02M1_GAIN_MAX					0xa
#define GC02M1_GAIN_STEP				1
#define GC02M1_GAIN_DEFAULT				0x00

#define GC02M1_FETCH_MSB_BYTE_EXP(VAL)	(((VAL) >> 8) & 0x3F)
#define GC02M1_FETCH_LSB_BYTE_EXP(VAL)	((VAL) & 0xFF)

#define GC02M1_REG_VTS_H				0x41
#define GC02M1_REG_VTS_L				0x42
/* ISP needs 0x30 blank lines to update registers. */
#define GC02M1_VBLANK_MIN				0x30

#define REG_NULL						0xFF

#define GC02M1_LANES					1

#define GC02M1_NAME						"gc02m1"

/* supported_modes_dphy[] indices (see aml_gc02m1.c) */
#define GC02M1_MODE_SCG_30FPS			0

struct gc02m1_regval {
	u8 addr;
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

struct gc02m1_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	const struct gc02m1_regval *reg_list;
	u32 data_size;
};

enum gc02m1_color_bar_mode {
	GC02M1_COLOR_BAR_MODE_NONE,
	GC02M1_COLOR_BAR_MODE_TYPE1,
	GC02M1_COLOR_BAR_MODE_TYPE2,
	GC02M1_COLOR_BAR_MODE_TYPE3,
	GC02M1_COLOR_BAR_MODE_TYPE4,
};

struct gc02m1 {
	struct device *dev;
	struct regmap *regmap;
	u8 nlanes;
	u8 cur_page;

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
	const struct gc02m1_mode *cur_mode;
	const struct gc02m1_mode *support_modes;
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

#define to_gc02m1(sd) container_of(sd, struct gc02m1, subdev)

/* Mode 0: SCG 1600x1200 30fps 1lane */
#include "gc02m1_scg_10bit_1600x1200_30fps_dphy_regs.h"

static const struct regmap_config gc02m1_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int gc02m1_init(struct i2c_client *client, void *sdrv);
extern int gc02m1_deinit(struct i2c_client *client);
extern int gc02m1_sensor_id(struct i2c_client *client);
extern int gc02m1_power_on(struct gc02m1 *sdrv);
extern int gc02m1_power_off(struct gc02m1 *sdrv);
extern int gc02m1_power_suspend(struct device *dev);
extern int gc02m1_power_resume(struct device *dev);
