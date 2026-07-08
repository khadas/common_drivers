// SPDX-License-Identifier: GPL-2.0-only
/*
 * SmartSens SC835HAI Camera Sensor Driver
 *
 * Copyright (C) 2026 Amlogic, Inc. All rights reserved.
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

/* V4L2 link_freq stores MIPI bitrate/2. SDR 2-lane ~709 Mbps; WDR 4-lane ~456 Mbps. */
#define SC835_LINK_FREQ_LINEAR 354375000LL
#define SC835_LINK_FREQ_WDR    227812500LL

#define PIXEL_RATE_WITH_864M   (864000000 / 10 * 4 * 2)

#define SC835_XVCLK_FREQ      24000000

#define SC835_SLAVE_ID        0x30
#define CHIP_ID                0xc170
#define SC835_REG_CHIP_ID     0x3107

#define SC835_REG_CTRL_MODE       0x0100
#define SC835_MODE_SW_STANDBY     0x0
#define SC835_MODE_STREAMING      BIT(0)

#define SC835_EXPOSURE_MIN        4
#define SC835_EXPOSURE_STEP       1
#define SC835_VTS_MAX             0xfffff

#define SC835_REG_EXPOSURE_H       0x3e00
#define SC835_REG_EXPOSURE_M       0x3e01
#define SC835_REG_EXPOSURE_L       0x3e02
#define SC835_REG_EXPOSURE_S_H     0x3e22
#define SC835_REG_EXPOSURE_S_M     0x3e04
#define SC835_REG_EXPOSURE_S_L     0x3e05

#define SC835_REG_AGAIN_H          0x3e08
#define SC835_REG_AGAIN_L          0x3e09
#define SC835_REG_AGAIN_S_H        0x3e12
#define SC835_REG_AGAIN_S_L        0x3e13
#define SC835_GAIN_MIN             0x0020
#define SC835_GAIN_MAX             0x8f3f
#define SC835_GAIN_STEP            1
#define SC835_GAIN_DEFAULT         0x0020


#define SC835_REG_GROUP_HOLD      0x3812
#define SC835_GROUP_HOLD_START    0x00
#define SC835_GROUP_HOLD_END      0x30
#define SC835_GROUP_HOLD_FRAME    0x3802

#define SC835_REG_TEST_PATTERN    0x4501

#define SC835_REG_VTS_H           0x320e
#define SC835_REG_VTS_L           0x320f
/* ISP needs 0x30 blank lines to update registers. */
#define SC835_VBLANK_MIN          0x30

#define SC835_FLIP_MIRROR_REG     0x3221

#define SC835_FETCH_EXP_H(VAL)     (((VAL) >> 12) & 0xF)
#define SC835_FETCH_EXP_M(VAL)     (((VAL) >> 4) & 0xFF)
#define SC835_FETCH_EXP_L(VAL)     (((VAL) & 0xF) << 4)

#define SC835_FETCH_AGAIN_H(VAL)   (((VAL) >> 8) & 0x03)
#define SC835_FETCH_AGAIN_L(VAL)   ((VAL) & 0xFF)

#define SC835_FETCH_MIRROR(VAL, ENABLE)    (ENABLE ? VAL | 0x06 : VAL & 0xf9)
#define SC835_FETCH_FLIP(VAL, ENABLE)      (ENABLE ? VAL | 0x60 : VAL & 0x9f)

#define REG_DELAY                  0xFFFE
#define REG_NULL                   0xFFFF

#define SC835_REG_VALUE_08BIT      1
#define SC835_REG_VALUE_16BIT      2
#define SC835_REG_VALUE_24BIT      3

#define SC835_LANES                 4

#define SC835_NAME                 "sc835"

/* supported_modes_dphy[] indices (see aml_sc835.c) */
#define SC835_MODE_LINEAR_30FPS    0
#define SC835_MODE_WDR_20FPS       1

struct sc835_regval {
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

struct sc835_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	u32 lanes;
	const struct sc835_regval *reg_list;
	u32 data_size;
};

enum sc835_color_bar_mode {
	SC835_COLOR_BAR_MODE_NONE,
	SC835_COLOR_BAR_MODE_TYPE1,
	SC835_COLOR_BAR_MODE_TYPE2,
	SC835_COLOR_BAR_MODE_TYPE3,
	SC835_COLOR_BAR_MODE_TYPE4,
};

struct sc835 {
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
	const struct sc835_mode *cur_mode;
	const struct sc835_mode *support_modes;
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

#define to_sc835(sd) container_of(sd, struct sc835, subdev)

/* Mode 0: 3840x2160 linear 30fps 2lane; mode 1: 3840x2160 2to1 WDR 20fps 4lane */
#include "sc835_3840x2160_30fps_2lane_10bit_sdr_dphy_regs.h"
#include "sc835_3840x2160_20fps_4lane_10bit_wdr_dphy_regs.h"

static const struct regmap_config sc835_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int sc835_init(struct i2c_client *client, void *sdrv);
extern int sc835_deinit(struct i2c_client *client);
extern int sc835_sensor_id(struct i2c_client *client);
extern int sc835_power_on(struct sc835 *sdrv);
extern int sc835_power_off(struct sc835 *sdrv);
extern int sc835_power_suspend(struct device *dev);
extern int sc835_power_resume(struct device *dev);
