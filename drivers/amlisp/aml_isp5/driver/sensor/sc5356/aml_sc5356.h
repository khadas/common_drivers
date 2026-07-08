// SPDX-License-Identifier: GPL-2.0-only
/*
* OmniVision ov51a40 Camera Sensor Driver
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

#define MIPI_FREQ_800M         800000000 //TODO

#define PIXEL_RATE_WITH_800M   (MIPI_FREQ_800M / 10 * 4 * 2)

#define SC5356_XVCLK_FREQ      24000000

#define SC5356_SLAVE_ID        0x10
#define CHIP_ID                0xee4b
#define SC5356_REG_CHIP_ID     0x3107

#define SC5356_REG_CTRL_MODE       0x0100
#define SC5356_MODE_SW_STANDBY     0x0
#define SC5356_MODE_STREAMING      BIT(0)

#define SC5356_EXPOSURE_MIN        4
#define SC5356_EXPOSURE_STEP       1
#define SC5356_VTS_MAX             0xfffff

#define SC5356_REG_EXPOSURE_H       0x3e00
#define SC5356_REG_EXPOSURE_M       0x3e01
#define SC5356_REG_EXPOSURE_L       0x3e02

#define SC5356_REG_DIG_GAIN         0x3e06
#define SC5356_REG_DIG_FINE_GAIN    0x3e07
#define SC5356_REG_ANA_GAIN         0x3e09
#define SC5356_GAIN_MIN             0x10
#define SC5356_GAIN_MAX             0xffff    //32*15*32
#define SC5356_GAIN_STEP           1
#define SC5356_GAIN_DEFAULT        0x120


#define SC5356_REG_GROUP_HOLD      0x3812
#define SC5356_GROUP_HOLD_START    0x00
#define SC5356_GROUP_HOLD_END      0x30
#define SC5356_GROUP_HOLD_FRAME    0x3802

#define SC5356_REG_TEST_PATTERN    0x4501

#define SC5356_REG_VTS_H           0x320e
#define SC5356_REG_VTS_L           0x320f
/* ISP needs 0x30 blank lines to update registers. */
#define SC5356_VBLANK_MIN          0x30

#define SC5356_FLIP_MIRROR_REG     0x3221

#define SC5356_FETCH_EXP_H(VAL)     (((VAL) >> 12) & 0xF)
#define SC5356_FETCH_EXP_M(VAL)     (((VAL) >> 4) & 0xFF)
#define SC5356_FETCH_EXP_L(VAL)     (((VAL) & 0xF) << 4)

#define SC5356_FETCH_AGAIN_H(VAL)   (((VAL) >> 8) & 0x03)
#define SC5356_FETCH_AGAIN_L(VAL)   ((VAL) & 0xFF)

#define SC5356_FETCH_MIRROR(VAL, ENABLE)    (ENABLE ? VAL | 0x06 : VAL & 0xf9)
#define SC5356_FETCH_FLIP(VAL, ENABLE)      (ENABLE ? VAL | 0x60 : VAL & 0x9f)

#define REG_DELAY                  0xFFFE
#define REG_NULL                   0xFFFF

#define SC5356_REG_VALUE_08BIT      1
#define SC5356_REG_VALUE_16BIT      2
#define SC5356_REG_VALUE_24BIT      3

#define SC5356_LANES                 2
#define SC5356_AGAIN_NUM             6
#define SC5356_DGAIN_NUM             64

#define SC5356_NAME                 "sc5356"

/* supported_modes_dphy[] indices (see aml_sc5356.c) */
#define SC5356_MODE_SCG_30FPS       0

struct sc5356_regval {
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

struct sc5356_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	const struct sc5356_regval *reg_list;
	u32 data_size;
};

enum sc5356_color_bar_mode {
	SC5356_COLOR_BAR_MODE_NONE,
	SC5356_COLOR_BAR_MODE_TYPE1,
	SC5356_COLOR_BAR_MODE_TYPE2,
	SC5356_COLOR_BAR_MODE_TYPE3,
	SC5356_COLOR_BAR_MODE_TYPE4,
};

struct sc5356 {
	struct device *dev;
	struct regmap *regmap;
	u8 nlanes;

	struct i2c_client *client;
	struct v4l2_subdev  subdev;
	struct media_pad    pad;
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl    *exposure;
	struct v4l2_ctrl    *anal_gain;
	struct v4l2_ctrl    *hblank;
	struct v4l2_ctrl    *vblank;
	struct v4l2_ctrl    *pixel_rate;
	struct v4l2_ctrl    *link_freq;
	struct v4l2_ctrl    *data_lanes;
	struct mutex        mutex;
	bool            streaming;
	bool            power_on;
	struct v4l2_mbus_framefmt current_format;
	const struct sc5356_mode *cur_mode;
	const struct sc5356_mode *support_modes;
	u32         cfg_num;
	u32         module_index;
	/** V4L2_CID_SENSOR_IMAGE_MODE: common sensor_image_mode enum from userspace. */
	enum sensor_image_mode img_mode;
	/** Index into support_modes[]; derived from img_mode by driver mapping. */
	u32         img_mode_idx;
	struct v4l2_fwnode_endpoint bus_cfg;

	//struct sensor_gpio *gpio;
	void *sdrv;

	struct clk *xclk;
	struct clk *mclk_pll;
	struct clk *mclk_pre;
	struct gpio_desc *pwdn_gpio;
	struct gpio_desc *rst_gpio;

	struct aml_sensor_debugfs *dbg;
	u8 color_bar_mode;
	u8 power_on_flag;
};

#define to_sc5356(sd) container_of(sd, struct sc5356, subdev)

/* Mode 0: SCG 30fps; 1: SCG 60fps; 2: HCG 30fps */
#include "sc5356_2592x1944_30fps_2lane_10bit_sdr_dphy_regs.h"

static const struct regmap_config sc5356_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int sc5356_init(struct i2c_client *client, void *sdrv);
extern int sc5356_deinit(struct i2c_client *client);
extern int sc5356_sensor_id(struct i2c_client *client);
extern int sc5356_power_on(struct sc5356 *sdrv);
extern int sc5356_power_off(struct sc5356 *sdrv);
extern int sc5356_power_suspend(struct device *dev);
extern int sc5356_power_resume(struct device *dev);
