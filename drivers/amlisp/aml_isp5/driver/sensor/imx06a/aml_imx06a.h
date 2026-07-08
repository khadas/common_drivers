// SPDX-License-Identifier: GPL-2.0-only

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

#define IMX06A_REG_VTS_H           0x0340
#define IMX06A_REG_VTS_L           0x0341
/* ISP needs 0x30 blank lines to update registers. */
#define IMX06A_VBLANK_MIN          0x30

#define IMX06A_MODE_SCG_BINNING    0
#define IMX06A_MODE_1C_MAX         1

struct imx06a_regval {
    u16 addr;
    u8 val;
};

struct imx06a_pixfmt {
	u32 code;
	u32 min_width;
	u32 max_width;
	u32 min_height;
	u32 max_height;
};

struct aml_sensor_debugfs;

struct imx06a_mode {
    u32 width;
    u32 height;
    u32 code;
    bool is_hdr;
    struct v4l2_fract max_fps;
    const struct imx06a_regval *reg_list;
    u32 reg_list_len;
};

struct imx06a {
    struct device *dev;
    struct regmap *regmap;
    struct i2c_client *client;
    struct v4l2_subdev  subdev;
    struct media_pad    pad;
    struct v4l2_ctrl_handler ctrl_handler;

    struct v4l2_ctrl    *link_freq;

    struct mutex        mutex;
    bool            streaming;
    bool            power_on;
    struct v4l2_mbus_framefmt current_format;
    const struct imx06a_mode *cur_mode;
    const struct imx06a_mode *support_modes;

    /** V4L2_CID_SENSOR_IMAGE_MODE: common sensor_image_mode enum from userspace. */
    enum sensor_image_mode img_mode;
    /** Index into support_modes[]; derived from img_mode by driver mapping. */
    u32         img_mode_idx;
    u8 nlanes;

    struct clk *xclk;
    struct gpio_desc *pwdn_gpio;
    struct gpio_desc *rst_gpio;
    struct aml_sensor_debugfs *dbg;
};

#include "imx06a-2048x1536-binning-raw10.h"
#include "imx06a-8192x6144-full-raw12.h"

