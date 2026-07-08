// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sony imx678 Camera Sensor Driver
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

#define MIPI_FREQ_891M					891000000
#define MIPI_FREQ_1440M					1440000000

#define PIXEL_RATE_WITH_891M			(MIPI_FREQ_891M / 10 * 4 * 2)
#define PIXEL_RATE_WITH_1440M			(MIPI_FREQ_1440M / 10 * 4 * 2)

#define IMX678_XVCLK_FREQ				37125000

#define IMX678_REG_HOLD					0x3001
#define IMX678_HOLD_REG_APPLY			BIT(0)
#define IMX678_HOLD_REG_RELEASE			0x0

#define IMX678_SLAVE_ID					0x001a
#define CHIP_ID							0x02a6
#define IMX678_REG_CHIP_ID_L			0x4d1c
#define IMX678_REG_CHIP_ID_H			0x4d1d

#define IMX678_REG_CTRL_MODE			0x3000
#define IMX678_MODE_SW_STANDBY			BIT(0)
#define IMX678_MODE_SW_OPERATING		0x0

#define IMX678_REG_STREAMING_CTRL_MODE	0x3002
#define IMX678_MODE_STREAMING			0x0
#define IMX678_MODE_STREAMING_DISABLE	BIT(0)

#define IMX678_EXPOSURE_MIN				1
#define IMX678_EXPOSURE_STEP			1
#define IMX678_VTS_MAX					0x7ffffa

#define IMX678_REG_EXP_L				0x3050

#define IMX678_REG_AGAIN_L				0x3070
#define IMX678_GAIN_MIN					0x0
#define IMX678_GAIN_MAX					0xffff
#define IMX678_GAIN_STEP				1
#define IMX678_GAIN_DEFAULT				0x0

#define IMX678_FETCH_LSB_BYTE_EXP(VAL)	((VAL) & 0xFF)  /* 8 Bits */
#define IMX678_FETCH_MSB_BYTE_EXP(VAL)	(((VAL) >> 8) & 0xFF)   /* 8 Bits */

#define IMX678_FETCH_LSB_GAIN(VAL)		((VAL) & 0xFF)
#define IMX678_FETCH_MSB_GAIN(VAL)		(((VAL) >> 8) & 0xFF)

#define IMX678_REG_VTS					0x3028
/* ISP needs 0x30 blank lines to update registers. */
#define IMX678_VBLANK_MIN				0x30

#define REG_NULL						0xFFFF

#define IMX678_LANES					4

#define IMX678_NAME						"imx678"

/* supported_modes_dphy[] indices (see aml_imx678.c) */
#define IMX678_MODE_SCG_30FPS    0
#define IMX678_MODE_SCG_60FPS    1
#define IMX678_MODE_HCG_30FPS    2

struct imx678_regval {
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

struct imx678_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	const struct imx678_regval *reg_list;
	u32 data_size;
};

enum imx678_color_bar_mode {
	IMX678_COLOR_BAR_MODE_NONE,
	IMX678_COLOR_BAR_MODE_TYPE1,
	IMX678_COLOR_BAR_MODE_TYPE2,
	IMX678_COLOR_BAR_MODE_TYPE3,
	IMX678_COLOR_BAR_MODE_TYPE4,
};

struct imx678 {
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
	const struct imx678_mode *cur_mode;
	const struct imx678_mode *support_modes;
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
};

#define to_imx678(sd) container_of(sd, struct imx678, subdev)

/* Mode 0: SCG 30fps; 1: SCG 60fps; 2: HCG 30fps */
#include "imx678_scg_10bit_3840x2160_60fps_dphy_regs.h"
#include "imx678_scg_10bit_3840x2160_30fps_dphy_regs.h"
#include "imx678_hcg_10bit_3840x2160_30fps_dphy_regs.h"

static const struct regmap_config imx678_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int imx678_init(struct i2c_client *client, void *sdrv);
extern int imx678_deinit(struct i2c_client *client);
extern int imx678_sensor_id(struct i2c_client *client);
extern int imx678_power_on(struct imx678 *sdrv);
extern int imx678_power_off(struct imx678 *sdrv);
extern int imx678_power_suspend(struct device *dev);
extern int imx678_power_resume(struct device *dev);
