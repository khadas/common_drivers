// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sony imx585 Camera Sensor Driver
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

#define MIPI_FREQ_720M					720000000
#define MIPI_FREQ_1440M					1440000000

#define PIXEL_RATE_WITH_720M			(MIPI_FREQ_720M / 10 * 4 * 2)
#define PIXEL_RATE_WITH_1440M			(MIPI_FREQ_1440M / 10 * 4 * 2)

#define IMX585_XVCLK_FREQ				37125000

#define IMX585_REG_HOLD					0x3001
#define IMX585_HOLD_REG_APPLY			BIT(0)
#define IMX585_HOLD_REG_RELEASE			0x0

#define IMX585_SLAVE_ID					0x001a
#define CHIP_ID							0x0259
#define IMX585_REG_CHIP_ID_L			0x5A1D
#define IMX585_REG_CHIP_ID_H			0x5A1E

#define IMX585_REG_CTRL_MODE			0x3000
#define IMX585_MODE_SW_STANDBY			BIT(0)
#define IMX585_MODE_SW_OPERATING		0x0

#define IMX585_REG_STREAMING_CTRL_MODE	0x3002
#define IMX585_MODE_STREAMING			0x0
#define IMX585_MODE_STREAMING_DISABLE	BIT(0)

#define IMX585_EXPOSURE_MIN				2
#define IMX585_EXPOSURE_STEP			1
#define IMX585_VTS_MAX					0x7ffffa

#define IMX585_REG_EXP_L				0x3050
#define IMX585_REG_EXP_SHR1				0x3054

#define IMX585_REG_AGAIN_L				0x306C
#define IMX585_GAIN_MIN					0x0
#define IMX585_GAIN_MAX					0x7FF
#define IMX585_GAIN_STEP				1
#define IMX585_GAIN_DEFAULT				0x0

#define IMX585_FETCH_LSB_BYTE_EXP(VAL)	((VAL) & 0xFF)  /* 8 Bits */
#define IMX585_FETCH_MSB_BYTE_EXP(VAL)	(((VAL) >> 8) & 0xFF)   /* 8 Bits */

#define IMX585_FETCH_LSB_GAIN(VAL)		((VAL) & 0xFF)
#define IMX585_FETCH_MSB_GAIN(VAL)		(((VAL) >> 8) & 0xFF)

#define IMX585_REG_VTS					0x3028
/* ISP needs 0x30 blank lines to update registers. */
#define IMX585_VBLANK_MIN				0x30

#define REG_NULL						0xFFFF

#define IMX585_LANES					4

#define IMX585_NAME						"imx585"

struct imx585_regval {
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

struct imx585_mode {
	u32 bus_fmt;
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 mipi_freq_idx;
	u32 bpp;
	const struct imx585_regval *reg_list;
	u32 data_size;
};

enum imx585_color_bar_mode {
	IMX585_COLOR_BAR_MODE_NONE,
	IMX585_COLOR_BAR_MODE_TYPE1,
	IMX585_COLOR_BAR_MODE_TYPE2,
	IMX585_COLOR_BAR_MODE_TYPE3,
	IMX585_COLOR_BAR_MODE_TYPE4,
};

struct imx585 {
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
	const struct imx585_mode *cur_mode;
	u32         module_index;
	/** V4L2_CID_SENSOR_IMAGE_MODE: common sensor_image_mode enum from userspace. */
	enum sensor_image_mode img_mode;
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

#define to_imx585(sd) container_of(sd, struct imx585, subdev)

/* SDR 30fps / SDR 60fps / HDR(HCG) 30fps */
#include "imx585_scg_10bit_3840x2160_30fps_dphy_regs.h"
#include "imx585_scg_10bit_3840x2160_60fps_dphy_regs.h"
#include "imx585_hcg_10bit_3840x2160_30fps_dphy_regs.h"

static const struct regmap_config imx585_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

extern int imx585_init(struct i2c_client *client, void *sdrv);
extern int imx585_deinit(struct i2c_client *client);
extern int imx585_sensor_id(struct i2c_client *client);
extern int imx585_power_on(struct imx585 *sdrv);
extern int imx585_power_off(struct imx585 *sdrv);
