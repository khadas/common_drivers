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

#define MIPI_FREQ_1488M         1488000000
#define MIPI_FREQ_2160M         2160000000

#define PIXEL_RATE_WITH_1488M       (MIPI_FREQ_1488M / 10 * 4 * 2)
#define PIXEL_RATE_WITH_2160M       (MIPI_FREQ_2160M / 10 * 4 * 2)

#define OV51A40_XVCLK_FREQ      24000000

#define OV51A40_SLAVE_ID        0x36
#define CHIP_ID             0x565141
#define OV51A40_REG_CHIP_ID     0x300a

#define OV51A40_REG_CTRL_MODE       0x0100
#define OV51A40_MODE_SW_STANDBY     0x0
#define OV51A40_MODE_STREAMING      BIT(0)

#define OV51A40_EXPOSURE_MIN        4
#define OV51A40_EXPOSURE_STEP       1
#define OV51A40_VTS_MAX         0x7ffffa

#define OV51A40_REG_EXP_H       0x3802

#define OV51A40_REG_AGAIN_L 0x3824
#define OV51A40_GAIN_MIN        0x10
#define OV51A40_GAIN_MAX        0xffff
#define OV51A40_GAIN_STEP       1
#define OV51A40_GAIN_DEFAULT        0x10

#define OV51A40_VBLANK_MSB 0x3809
#define OV51A40_VBLANK_SSB 0x3805
#define OV51A40_VBLANK_LSB 0x3806

/* ISP needs 0x30 blank lines to update registers. */
#define OV51A40_VBLANK_MIN 0x30

#define OV51A40_EXP_GAIN_TRIGGER        0x3801

#define OV51A40_SOFTWARE_RESET_REG  0x0103

#define OV51A40_FETCH_MSB_BYTE_EXP(VAL) (((VAL) >> 16) & 0x7F)  /* 7 Bits */
#define OV51A40_FETCH_SSB_BYTE_EXP(VAL) (((VAL) >> 8) & 0xFF)   /* 8 Bits */
#define OV51A40_FETCH_LSB_BYTE_EXP(VAL) ((VAL) & 0xFF)  /* 8 Bits */

#define OV51A40_FETCH_LSB_GAIN(VAL) ((VAL) & 0xFF)
#define OV51A40_FETCH_MSB_GAIN(VAL) (((VAL) >> 8) & 0x03)

#define OV51A40_REG_VTS         0x380d

#define REG_NULL            0xFFFF

#define OV51A40_LANES           4

#define OV51A40_NAME            "ov51a40"

/* supported_modes_dphy[] indices (see aml_ov51a40.c) */
#define OV51A40_MODE_SCG_BINNING    0
#define OV51A40_MODE_1C_MAX         1
#define OV51A40_MODE_HCG            2
#define OV51A40_MODE_8192_BINNING   3
#define OV51A40_MODE_STGHDR_SCG     4

struct ov51a40_regval {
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

struct ov51a40_mode {
    u32 bus_fmt;
    u32 width;
    u32 height;
    struct v4l2_fract max_fps;
    u32 hts_def;
    u32 vts_def;
    u32 exp_def;
    u32 mipi_freq_idx;
    u32 bpp;
    const struct ov51a40_regval *reg_list;
    u32 data_size;
};

enum ov51a40_color_bar_mode {
    OV51A40_COLOR_BAR_MODE_NONE,
    OV51A40_COLOR_BAR_MODE_TYPE1,
    OV51A40_COLOR_BAR_MODE_TYPE2,
    OV51A40_COLOR_BAR_MODE_TYPE3,
    OV51A40_COLOR_BAR_MODE_TYPE4,
};

struct ov51a40 {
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
    const struct ov51a40_mode *cur_mode;
    const struct ov51a40_mode *support_modes;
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
    struct gpio_desc *pwdn_gpio;
    struct gpio_desc *rst_gpio;

    struct aml_sensor_debugfs *dbg;
    u8 color_bar_mode;
};

#define to_ov51a40(sd) container_of(sd, struct ov51a40, subdev)

/* Mode 0: binning SCG 1488M; 1: crop 1C max; 2: HCG 2160M; 3: 8192 binning; 4: STGHDR SCG 4C1 2160M */
#include "ov51a40_scg_10bit_4096x3072_dphy_regs.h" /* binning */
#include "ov51a40_4096x3072_30fps_1c_max_dphy_regs.h" /* crop */
#include "ov51a40_4656x3492_24fps_1c_hcg_dphy_regs.h"
#include "ov51a40_scg_10bit_8192x6144_dphy_regs.h"
#include "ov51a40_4096x3072_30fps_4c1_stghdr_scg_dphy_regs.h" /* STGHDR SCG 4C1 */

static const struct regmap_config ov51a40_regmap_config = {
    .reg_bits = 16,
    .val_bits = 8,
    .cache_type = REGCACHE_RBTREE,
};

extern int ov51a40_init(struct i2c_client *client, void *sdrv);
extern int ov51a40_deinit(struct i2c_client *client);
extern int ov51a40_sensor_id(struct i2c_client *client);
extern int ov51a40_power_on(struct ov51a40 *sdrv);
extern int ov51a40_power_off(struct ov51a40 *sdrv);
extern int ov51a40_power_suspend(struct device *dev);
extern int ov51a40_power_resume(struct device *dev);

