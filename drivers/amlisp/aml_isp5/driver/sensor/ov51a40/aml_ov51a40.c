// SPDX-License-Identifier: GPL-2.0-only
/*
 * OmniVision ov51a40 Camera Sensor Driver
 *
 * Copyright (C) 2021 Intel Corporation
 */


#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/version.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <media/media-entity.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#include "../i2c_api.h"

#include "aml_ov51a40.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

static u32 ov51a40_mode_idx_from_img_mode(enum sensor_image_mode img_mode)
{
    switch (img_mode) {
    case SENSOR_IMAGE_HDR_VC_INFO:
    case SENSOR_IMAGE_HDR_LINE_INFO:
        return OV51A40_MODE_STGHDR_SCG;
    case SENSOR_IMAGE_1C_MAX:
        return OV51A40_MODE_1C_MAX;
    case SENSOR_IMAGE_HCG:
        return OV51A40_MODE_HCG;
    case SENSOR_IMAGE_FULL:
        return OV51A40_MODE_8192_BINNING;
    case SENSOR_IMAGE_SDR:
    default:
        return OV51A40_MODE_SCG_BINNING;
    }
}

static void ov51a40_apply_img_mode(struct ov51a40 *ov51a40)
{
    u32 idx = ov51a40_mode_idx_from_img_mode(ov51a40->img_mode);

    if (idx >= ov51a40->cfg_num)
        idx = OV51A40_MODE_SCG_BINNING;
    ov51a40->img_mode_idx = idx;
}

/*
 * The width and height must be configured to be
 * the same as the current output resolution of the sensor.
 * The input width of the isp needs to be 16 aligned.
 * The input height of the isp needs to be 8 aligned.
 * If the width or height does not meet the alignment rules,
 * you can configure the cropping parameters with the following function to
 * crop out the appropriate resolution.
 * struct v4l2_subdev_pad_ops {
 *  .get_selection
 * }
 */
static const struct ov51a40_mode supported_modes_dphy[] = {
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 4096,
        .height = 3072,
        .max_fps = {
            .numerator = 10000,
            .denominator = 300000,
        },
        .hts_def = 0x023c,
        .vts_def = 3146, // vblank / 2 + 3142
        .exp_def = 0x0304,
        .mipi_freq_idx = 0,
        .bpp = 10,
        .reg_list = ov51a40_scg_10bit_4096x3072_dphy_regs,
        .data_size = ARRAY_SIZE(ov51a40_scg_10bit_4096x3072_dphy_regs),
    },
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 4096,
        .height = 3072,
        .max_fps = {
            .numerator = 10000,
            .denominator = 300000,
        },
        /* hts/vts from OV51A_4096x3072_30fp_1C_max .txt (MIPI 1488Mbps/lane) */
        .hts_def = 0x0230,
        .vts_def = 0x0c8a,
        .exp_def = 0x0304,
        .mipi_freq_idx = 0,
        .bpp = 10,
        .reg_list = ov51a40_4096x3072_30fps_1c_max_dphy_regs,
        .data_size = ARRAY_SIZE(ov51a40_4096x3072_30fps_1c_max_dphy_regs),
    },
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 4608,
        .height = 3492,
        .max_fps = {
            .numerator = 10000,
            .denominator = 240000,
        },
        /* HTS/VTS from OV51A40_4656x3492_1C_2160Mbps_24fps txt (346 x 3630) */
        .hts_def = 0x015a,
        .vts_def = 0x0e2e,
        .exp_def = 0x0a04,
        .mipi_freq_idx = 1,
        .bpp = 10,
        .reg_list = ov51a40_4656x3492_24fps_1c_hcg_dphy_regs,
        .data_size = ARRAY_SIZE(ov51a40_4656x3492_24fps_1c_hcg_dphy_regs),
    },
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 8192,
        .height = 6144,
        /* ~12 fps — timing/vts/hts/exp from vendor 8192 table (d134e17d.diff) */
        .max_fps = {
            .numerator = 10000,
            .denominator = 120000,
        },
        .hts_def = 0x023c,
        .vts_def = 3146,
        .exp_def = 0x0304,
        .mipi_freq_idx = 1,
        .bpp = 10,
        .reg_list = ov51a40_scg_10bit_8192x6144_dphy_regs,
        .data_size = ARRAY_SIZE(ov51a40_scg_10bit_8192x6144_dphy_regs),
    },
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 4096,
        .height = 3072,
        /* OV51A40 4096x3072 4C1 STGHDR SCG 30fps, MIPI 2160Mbps/lane (HTS 320 x VTS 3146) */
        .max_fps = {
            .numerator = 10000,
            .denominator = 300000,
        },
        .hts_def = 0x0140,
        .vts_def = 3146,
        .exp_def = 0x0304,
        .mipi_freq_idx = 1,
        .bpp = 10,
        .reg_list = ov51a40_4096x3072_30fps_4c1_stghdr_scg_dphy_regs,
        .data_size = ARRAY_SIZE(ov51a40_4096x3072_30fps_4c1_stghdr_scg_dphy_regs),
    },
};

static const s64 link_freq_items[] = {
    MIPI_FREQ_1488M / 2,
    MIPI_FREQ_2160M / 2,
};

static int ov51a40_write_reg(struct ov51a40 *ov51a40, u16 addr, u8 value)
{
    int i, ret;

    for (i = 0; i < 3; i++) {
        ret = regmap_write(ov51a40->regmap, addr, value);
        if (0 == ret) {
            break;
        }
    }

    if (ret)
        dev_err(ov51a40->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

    return ret;
}

static int ov51a40_set_register_array(struct ov51a40 *ov51a40,
                     const struct ov51a40_regval *settings,
                     unsigned int num_settings)
{
    unsigned int i;
    int ret = 0;

    for (i = 0; i < num_settings; ++i, ++settings) {
        if (settings->addr == 0xffff) {
            msleep(settings->val);
            continue;
        }
        ret = ov51a40_write_reg(ov51a40, settings->addr, settings->val);
        if (ret < 0)
            return ret;
    }

    return 0;
}

static inline int ov51a40_read_reg(struct ov51a40 *ov51a40, u16 addr, u8 *value)
{
    unsigned int regval;

    int i, ret;

    for ( i = 0; i < 3; ++i ) {
        ret = regmap_read(ov51a40->regmap, addr, &regval);
        if ( 0 == ret ) {
            break;
        }
    }

    if (ret)
        dev_err(ov51a40->dev, "I2C read with i2c transfer failed for addr: %x, ret %d\n", addr, ret);

    *value = regval & 0xff;
    return 0;
}

static void ov51a40_color_bar_mode(struct ov51a40 *ov51a40, u8 mode)
{
    switch (mode) {
        case OV51A40_COLOR_BAR_MODE_TYPE1:
            ov51a40_write_reg(ov51a40, 0x5001, 0xAD);
            ov51a40_write_reg(ov51a40, 0x5100, 0x02);
            ov51a40_write_reg(ov51a40, 0x5101, 0x01);
            ov51a40_write_reg(ov51a40, 0x5400, 0x02);
            ov51a40_write_reg(ov51a40, 0x5401, 0x01);
            break;
        case OV51A40_COLOR_BAR_MODE_TYPE2:
            break;
        case OV51A40_COLOR_BAR_MODE_TYPE3:
            break;
        case OV51A40_COLOR_BAR_MODE_TYPE4:
            break;
        default:
            break;
    }

    dev_info(ov51a40->dev, "starting sensor test pattern\n");
}

static int ov51a40_get_reso_dist(const struct ov51a40_mode *mode,
                struct v4l2_mbus_framefmt *framefmt)
{
    return abs(mode->width - framefmt->width) +
           abs(mode->height - framefmt->height);
}

static const struct ov51a40_mode *
ov51a40_find_best_fit(struct ov51a40 *ov51a40, struct v4l2_subdev_format *fmt)
{
    struct v4l2_mbus_framefmt *framefmt = &fmt->format;
    int dist;
    int cur_best_fit = 0;
    int cur_best_fit_dist = -1;
    unsigned int i;

    if (ov51a40->img_mode_idx < ov51a40->cfg_num) {
        const struct ov51a40_mode *want = &ov51a40->support_modes[ov51a40->img_mode_idx];

        if (want->bus_fmt == framefmt->code &&
            ov51a40_get_reso_dist(want, framefmt) == 0) {
            dev_info(ov51a40->dev,
                 "%s: img_mode_idx(%u) exact match %ux%u mipi_freq_idx(%d)\n",
                 __func__, ov51a40->img_mode_idx,
                 want->width, want->height, want->mipi_freq_idx);
            return want;
        }
    }

    for (i = 0; i < ov51a40->cfg_num; i++) {
        dist = ov51a40_get_reso_dist(&ov51a40->support_modes[i], framefmt);
        if ((cur_best_fit_dist == -1 || dist < cur_best_fit_dist) &&
            (ov51a40->support_modes[i].bus_fmt == framefmt->code)) {
            cur_best_fit_dist = dist;
            cur_best_fit = i;
        }
    }
    dev_info(ov51a40->dev, "%s: cur_best_fit(%d)",
         __func__, cur_best_fit);
    return &ov51a40->support_modes[cur_best_fit];
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov51a40_set_fmt(struct v4l2_subdev *sd,
                          struct v4l2_subdev_state *cfg,
                          struct v4l2_subdev_format *fmt)
#else
static int ov51a40_set_fmt(struct v4l2_subdev *sd,
              struct v4l2_subdev_pad_config *cfg,
              struct v4l2_subdev_format *fmt)
#endif
{
    int ret;
    struct ov51a40 *ov51a40 = to_ov51a40(sd);
    const struct ov51a40_mode *mode;
    struct v4l2_mbus_framefmt *format = NULL;
    s64 h_blank, vblank_def;
    u64 pixel_rate = 0;
    u32 lane_num = ov51a40->bus_cfg.bus.mipi_csi2.num_data_lanes;

    mutex_lock(&ov51a40->mutex);

    mode = ov51a40_find_best_fit(ov51a40, fmt);
    fmt->format.code = mode->bus_fmt;
    fmt->format.width = mode->width;
    fmt->format.height = mode->height;
    fmt->format.field = V4L2_FIELD_NONE;
    if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        format = &cfg->pads[fmt->pad].format;
#else
        format = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
    } else {
        const struct ov51a40_mode *prev_mode = ov51a40->cur_mode;

        format = &ov51a40->current_format;
        ov51a40->cur_mode = mode;
        if (prev_mode != mode) {
            s64 exposure_max = (s64)mode->vts_def - 25;

            __v4l2_ctrl_modify_range(ov51a40->exposure, OV51A40_EXPOSURE_MIN,
                         exposure_max, OV51A40_EXPOSURE_STEP,
                         mode->exp_def);
            __v4l2_ctrl_s_ctrl(ov51a40->exposure, mode->exp_def);
        }
        h_blank = mode->hts_def - mode->width;
        __v4l2_ctrl_modify_range(ov51a40->hblank, h_blank,
                     h_blank, 1, h_blank);
        vblank_def = OV51A40_VBLANK_MIN;
        __v4l2_ctrl_modify_range(ov51a40->vblank, vblank_def,
                     OV51A40_VTS_MAX - mode->height,
                     1, vblank_def);
        __v4l2_ctrl_s_ctrl(ov51a40->vblank, vblank_def);
        pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;
        __v4l2_ctrl_s_ctrl_int64(ov51a40->pixel_rate,
                     pixel_rate);
        __v4l2_ctrl_s_ctrl(ov51a40->link_freq,
                   mode->mipi_freq_idx);
        __v4l2_ctrl_s_ctrl(ov51a40->data_lanes, ov51a40->nlanes);
    }
    *format = fmt->format;

    dev_info(ov51a40->dev, "%s: mode->mipi_freq_idx(%d)",
         __func__, mode->mipi_freq_idx);

    mutex_unlock(&ov51a40->mutex);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov51a40_get_fmt(struct v4l2_subdev *sd,
                          struct v4l2_subdev_state *cfg,
                          struct v4l2_subdev_format *fmt)
#else
static int ov51a40_get_fmt(struct v4l2_subdev *sd,
              struct v4l2_subdev_pad_config *cfg,
              struct v4l2_subdev_format *fmt)
#endif
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);

    struct v4l2_mbus_framefmt *framefmt;
    mutex_lock(&ov51a40->mutex);
    if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        framefmt = &cfg->pads[fmt->pad].format;
#else
        framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
    } else {
        framefmt = &ov51a40->current_format;
    }
    fmt->format = *framefmt;
    mutex_unlock(&ov51a40->mutex);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov51a40_enum_mbus_code(struct v4l2_subdev *sd,
                                 struct v4l2_subdev_state *cfg,
                                 struct v4l2_subdev_mbus_code_enum *code)
#else
static int ov51a40_enum_mbus_code(struct v4l2_subdev *sd,
                 struct v4l2_subdev_pad_config *cfg,
                 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);

    if (code->index != 0)
        return -EINVAL;
    code->code = ov51a40->cur_mode->bus_fmt;

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov51a40_enum_frame_sizes(struct v4l2_subdev *sd,
                                  struct v4l2_subdev_state *cfg,
                                  struct v4l2_subdev_frame_size_enum *fse)
#else
static int ov51a40_enum_frame_sizes(struct v4l2_subdev *sd,
                   struct v4l2_subdev_pad_config  *cfg,
                   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);

    if (fse->index >= ov51a40->cfg_num)
        return -EINVAL;

    if (fse->code != ov51a40->support_modes[fse->index].bus_fmt)
        return -EINVAL;

    fse->min_width  = ov51a40->support_modes[fse->index].width;
    fse->max_width  = ov51a40->support_modes[fse->index].width;
    fse->max_height = ov51a40->support_modes[fse->index].height;
    fse->min_height = ov51a40->support_modes[fse->index].height;

    return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int ov51a40_g_frame_interval(struct v4l2_subdev *sd,
                   struct v4l2_subdev_frame_interval *fi)
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);
    const struct ov51a40_mode *mode = ov51a40->cur_mode;

    fi->interval = mode->max_fps;

    return 0;
}
#endif

static int ov51a40_start_stream(struct ov51a40 *ov51a40)
{
    int ret = 0;
    ret = ov51a40_set_register_array(ov51a40, ov51a40->cur_mode->reg_list, ov51a40->cur_mode->data_size);
    if (ret < 0) {
        pr_err( "Could not set initial setting\n");
        return ret;
    }
    if (ov51a40->color_bar_mode != OV51A40_COLOR_BAR_MODE_NONE) {
        ov51a40_color_bar_mode(ov51a40, ov51a40->color_bar_mode);
    }
    return ov51a40_write_reg(ov51a40, OV51A40_REG_CTRL_MODE, OV51A40_MODE_STREAMING);
}

static int ov51a40_stop_stream(struct ov51a40 *ov51a40)
{
    return ov51a40_write_reg(ov51a40, OV51A40_REG_CTRL_MODE, OV51A40_MODE_SW_STANDBY);
}


static int ov51a40_s_stream(struct v4l2_subdev *sd, int on)
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);
    int ret = 0;

    mutex_lock(&ov51a40->mutex);
    on = !!on;
    if (on == ov51a40->streaming)
        goto unlock_and_return;

    if (on) {
        ret = ov51a40_start_stream(ov51a40);
        if (ret) {
            pr_err("start stream failed\n");
            goto unlock_and_return;
        }
    } else {
        ov51a40_stop_stream(ov51a40);
    }

    ov51a40->streaming = on;

unlock_and_return:
    mutex_unlock(&ov51a40->mutex);

    return ret;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 ov51a40_cal_delay(u32 cycles)
{
    return DIV_ROUND_UP(cycles, OV51A40_XVCLK_FREQ / 1000 / 1000);
}

int ov51a40_power_on(struct ov51a40 *ov51a40)
{
    int ret = 0;
    u32 delay_us;

    if (!IS_ERR_OR_NULL(ov51a40->rst_gpio)) {
        gpiod_set_value_cansleep(ov51a40->rst_gpio, 1);
        dev_err(ov51a40->dev, "reset gpio high\n");
    } else {
        dev_err(ov51a40->dev, "invalid reset gpio\n");
    }
    if (!IS_ERR_OR_NULL(ov51a40->pwdn_gpio)) {
            gpiod_set_value_cansleep(ov51a40->pwdn_gpio, 1);
            dev_err(ov51a40->dev, "pwdn gpio high\n");
        } else {
            dev_err(ov51a40->dev, "invalid pwdn gpio\n");
    }
    usleep_range(5000, 5500);

    ov51a40->xclk = devm_clk_get(ov51a40->dev, "xclk");
    if (IS_ERR_OR_NULL(ov51a40->xclk)) {
        ret = PTR_ERR(ov51a40->xclk);
        dev_err(ov51a40->dev, "Failed to get xclk (%d)\n", ret);
        return ret;
    }

    ret = clk_set_rate(ov51a40->xclk, OV51A40_XVCLK_FREQ);
    if (ret < 0) {
        dev_err(ov51a40->dev, "set xclk rate %d, ret %d\n",
            OV51A40_XVCLK_FREQ, ret);
        return ret;
    }
	ret = clk_prepare_enable(ov51a40->xclk);
	if (ret < 0 )
		dev_err(ov51a40->dev, "set xclk fail\n");

    /* 8192 cycles prior to first SCCB transaction */
    delay_us = ov51a40_cal_delay(8192);
    usleep_range(delay_us, delay_us * 2);

    return ret;
}

int ov51a40_power_off(struct ov51a40 *ov51a40)
{
    if (!IS_ERR_OR_NULL(ov51a40->rst_gpio)) {
        gpiod_set_value_cansleep(ov51a40->rst_gpio, 0);
        dev_err(ov51a40->dev, "reset gpio low\n");
    } else {
        dev_err(ov51a40->dev, "invalid reset gpio\n");
    }
    if (!IS_ERR_OR_NULL(ov51a40->pwdn_gpio)) {
            gpiod_set_value_cansleep(ov51a40->pwdn_gpio, 0);
            dev_err(ov51a40->dev, "power gpio low\n");
        } else {
            dev_err(ov51a40->dev, "invalid power gpio\n");
    }
    if (!IS_ERR_OR_NULL(ov51a40->xclk)) {
        clk_disable_unprepare(ov51a40->xclk);
        devm_clk_put(ov51a40->dev, ov51a40->xclk);
        ov51a40->xclk = NULL;
    }
    return 0;
}

static struct ov51a40 *ov51a40_get_from_dev(struct device *dev)
{
    struct i2c_client *client = to_i2c_client(dev);
    struct v4l2_subdev *sd = i2c_get_clientdata(client);

    if (sd)
        return to_ov51a40(sd);

    return dev_get_drvdata(dev);
}

int ov51a40_power_resume(struct device *dev)
{
    struct ov51a40 *ov51a40 = ov51a40_get_from_dev(dev);

    if (!ov51a40)
        return 0;

    return ov51a40_power_on(ov51a40);
}

int ov51a40_power_suspend(struct device *dev)
{
    struct ov51a40 *ov51a40 = ov51a40_get_from_dev(dev);

    if (!ov51a40)
        return 0;

    return ov51a40_power_off(ov51a40);

}

static int ov51a40_log_status(struct v4l2_subdev *sd)
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);

    dev_info(ov51a40->dev, "log status done\n");

    return 0;
}

static int ov51a40_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);
    struct v4l2_mbus_framefmt *try_fmt = NULL;
    pr_info("%s ++\n", __func__);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        try_fmt = & fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
        try_fmt = & fh->state->pads[0].try_fmt;
#else
        try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif
    const struct ov51a40_mode *def_mode = &ov51a40->support_modes[0];
    ov51a40_power_on(ov51a40);
    mutex_lock(&ov51a40->mutex);
    /* Initialize try_fmt */
    try_fmt->width = def_mode->width;
    try_fmt->height = def_mode->height;
    try_fmt->code = def_mode->bus_fmt;
    try_fmt->field = V4L2_FIELD_NONE;

    mutex_unlock(&ov51a40->mutex);
    pr_info("%s --\n", __func__);
    return 0;
}

static int ov51a40_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh) {
    struct ov51a40 *ov51a40 = to_ov51a40(sd);
    pr_info("%s ++\n", __func__);
    ov51a40_stop_stream(ov51a40);
    ov51a40_power_off(ov51a40);
    pr_info("%s --\n", __func__);
    return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov51a40_enum_frame_interval(struct v4l2_subdev *sd,
                   struct v4l2_subdev_state *state,
                   struct v4l2_subdev_frame_interval_enum *fie)
#else
static int ov51a40_enum_frame_interval(struct v4l2_subdev *sd,
                       struct v4l2_subdev_pad_config  *sd_pad,
                       struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
    struct ov51a40 *ov51a40 = to_ov51a40(sd);

    if (fie->index >= ov51a40->cfg_num)
        return -EINVAL;

    fie->code = ov51a40->support_modes[fie->index].bus_fmt;
    fie->width = ov51a40->support_modes[fie->index].width;
    fie->height = ov51a40->support_modes[fie->index].height;
    fie->interval = ov51a40->support_modes[fie->index].max_fps;
    return 0;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int ov51a40_get_selection(struct v4l2_subdev *sd,
                         struct v4l2_subdev_state *cfg,
                         struct v4l2_subdev_selection *sel)
#else
int ov51a40_get_selection(struct v4l2_subdev *sd,
                         struct v4l2_subdev_pad_config *cfg,
                         struct v4l2_subdev_selection *sel)
#endif
{
    int rtn = 0;
    struct ov51a40 *ov51a40 = to_ov51a40(sd);
    const struct ov51a40_mode *mode = ov51a40->cur_mode;

    switch (sel->target) {
    case V4L2_SEL_TGT_CROP_DEFAULT:
        sel->r.left = 0;
        sel->r.top = 0;
        sel->r.width = mode->width;
        sel->r.height = mode->height;
        break;
    case V4L2_SEL_TGT_CROP:
        sel->r.left = 0;
        sel->r.top = 0;
        sel->r.width = mode->width;
        sel->r.height = mode->height;
        break;
    default:
        rtn = -EINVAL;
        dev_err(ov51a40->dev, "Error support target: 0x%x\n", sel->target);
        break;
    }

    return rtn;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov51a40_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_state *cfg)
#else
static int ov51a40_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_pad_config *cfg)
#endif
{
    struct v4l2_subdev_format fmt = {
        .which = V4L2_SUBDEV_FORMAT_TRY,
        .format = {
            .field = V4L2_FIELD_NONE,
            .code = MEDIA_BUS_FMT_SBGGR10_1X10,
            .width = 4096,
            .height = 3072,
        },
    };

    ov51a40_set_fmt(subdev, cfg, &fmt);

    return 0;
}

static const struct v4l2_subdev_internal_ops ov51a40_internal_ops = {
    .open = ov51a40_open,
    .close = ov51a40_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
    .init_state = ov51a40_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops ov51a40_core_ops = {
    .log_status = ov51a40_log_status,
};

static const struct v4l2_subdev_video_ops ov51a40_video_ops = {
    .s_stream = ov51a40_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
    .g_frame_interval = ov51a40_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops ov51a40_pad_ops = {
    .enum_mbus_code = ov51a40_enum_mbus_code,
    .enum_frame_size = ov51a40_enum_frame_sizes,
    .enum_frame_interval = ov51a40_enum_frame_interval,
    .get_selection = ov51a40_get_selection,
    .get_fmt = ov51a40_get_fmt,
    .set_fmt = ov51a40_set_fmt,
};

static const struct v4l2_subdev_ops ov51a40_subdev_ops = {
    .core   = &ov51a40_core_ops,
    .video  = &ov51a40_video_ops,
    .pad    = &ov51a40_pad_ops,
};

static int ov51a40_clamp_vblank(struct ov51a40 *ov51a40)
{
    u8 msb, ssb, lsb;
    u32 vblank;
    int ret;

    ret = ov51a40_read_reg(ov51a40, OV51A40_VBLANK_MSB, &msb);
    if (ret)
        return ret;

    ret = ov51a40_read_reg(ov51a40, OV51A40_VBLANK_SSB, &ssb);
    if (ret)
        return ret;

    ret = ov51a40_read_reg(ov51a40, OV51A40_VBLANK_LSB, &lsb);
    if (ret)
        return ret;

    vblank = ((u32)msb << 16) | ((u32)ssb << 8) | lsb;
    if (vblank >= OV51A40_VBLANK_MIN)
        return 0;

    ret = ov51a40_write_reg(ov51a40, OV51A40_VBLANK_MSB,
                (u8)(OV51A40_VBLANK_MIN >> 16));
    if (ret)
        return ret;

    ret = ov51a40_write_reg(ov51a40, OV51A40_VBLANK_SSB,
                (u8)(OV51A40_VBLANK_MIN >> 8));
    if (ret)
        return ret;

    ret = ov51a40_write_reg(ov51a40, OV51A40_VBLANK_LSB,
                (u8)(OV51A40_VBLANK_MIN & 0xff));
    if (ret)
        return ret;

    dev_info(ov51a40->dev, "vblank 0x%x below min 0x%x, clamped\n",
         vblank, OV51A40_VBLANK_MIN);

    return 0;
}

static int ov51a40_set_gain(struct ov51a40 *ov51a40, u32 value)
{
    int ret;
    u8 r_val;
    pr_info("new analog gain 0x%x\n", value);

    ret = ov51a40_write_reg(ov51a40, OV51A40_REG_AGAIN_L, OV51A40_FETCH_LSB_GAIN(value));
    if (ret)
        dev_err(ov51a40->dev, "Unable to write LSB gain\n");

    ret = ov51a40_read_reg(ov51a40, OV51A40_REG_AGAIN_L + 1, &r_val);
    if (ret)
        dev_err(ov51a40->dev, "Unable to read MSB gain\n");

    r_val &= ~0x03;
    ret = ov51a40_write_reg(ov51a40, OV51A40_REG_AGAIN_L + 1, (r_val |= OV51A40_FETCH_MSB_GAIN(value)));
    if (ret)
        dev_err(ov51a40->dev, "Unable to write MSB gain\n");

    ov51a40_clamp_vblank(ov51a40);

    ret = ov51a40_write_reg(ov51a40, OV51A40_EXP_GAIN_TRIGGER, 0x01);
    if (ret)
        dev_err(ov51a40->dev, "Unable to trigger gain\n");

    return ret;
}

static int ov51a40_set_exposure(struct ov51a40 *ov51a40, u32 value)
{
    int ret;
    pr_info("new exp 0x%x\n", value);

    ret = ov51a40_write_reg(ov51a40, OV51A40_REG_EXP_H, OV51A40_FETCH_MSB_BYTE_EXP(value));
    if (ret)
        dev_err(ov51a40->dev, "Unable to write MSB exposure\n");

    ret = ov51a40_write_reg(ov51a40, OV51A40_REG_EXP_H + 1, OV51A40_FETCH_SSB_BYTE_EXP(value));
    if (ret)
        dev_err(ov51a40->dev, "Unable to write SSB exposure\n");

    ret = ov51a40_write_reg(ov51a40, OV51A40_REG_EXP_H + 2, OV51A40_FETCH_LSB_BYTE_EXP(value));
    if (ret)
        dev_err(ov51a40->dev, "Unable to write LSB exposure\n");

    ov51a40_clamp_vblank(ov51a40);

    ret = ov51a40_write_reg(ov51a40, OV51A40_EXP_GAIN_TRIGGER, 0x01);
    if (ret)
        dev_err(ov51a40->dev, "Unable to trigger exposure\n");

    return ret;
}

static int ov51a40_parse_mclk(struct ov51a40 *ov51a40)
{
	(void)ov51a40;
	return 0;
}

static int ov51a40_parse_power(struct ov51a40 *ov51a40)
{
	dev_err(ov51a40->dev, "ov51a40_parse_power");

	ov51a40->pwdn_gpio = devm_gpiod_get_optional(ov51a40->dev, "pwdn", GPIOD_OUT_LOW);
	ov51a40->rst_gpio = devm_gpiod_get_optional(ov51a40->dev, "reset", GPIOD_OUT_LOW);

	return 0;
}

static int ov51a40_set_ctrl(struct v4l2_ctrl *ctrl)
{
    struct ov51a40 *ov51a40 =
        container_of(ctrl->handler, struct ov51a40, ctrl_handler);

    int ret = 0;

    switch (ctrl->id) {
    case V4L2_CID_GAIN:
        ret = ov51a40_set_gain(ov51a40, ctrl->val);
        break;
    case V4L2_CID_EXPOSURE:
        ret = ov51a40_set_exposure(ov51a40, ctrl->val);
        break;
    case V4L2_CID_SENSOR_DATA_LANES:
        break;
    case V4L2_CID_HBLANK:
        break;
    case V4L2_CID_VBLANK:
        break;
    case V4L2_CID_SENSOR_IMAGE_MODE:
        if (ctrl->val < 0 ||
            (unsigned int)ctrl->val >= SENSOR_IMAGE_MODE_MAX) {
            ret = -EINVAL;
        } else {
            ov51a40->img_mode = (enum sensor_image_mode)ctrl->val;
            ov51a40_apply_img_mode(ov51a40);
            dev_info(ov51a40->dev,
                 "IMAGE_MODE %u -> supported_modes[%u]\n",
                 ov51a40->img_mode, ov51a40->img_mode_idx);
        }
        break;
    case V4L2_CID_SENSOR_COLOR_BAR_MODE:
        ov51a40->color_bar_mode = ctrl->val;
        break;
    case V4L2_CID_AML_MODE:
        break;
    default:
        dev_err(ov51a40->dev, "Error ctrl->id %u, flag 0x%lx\n",
            ctrl->id, ctrl->flags);
        ret = -EINVAL;
        break;
    }

    return ret;

}


static const struct v4l2_ctrl_ops ov51a40_ctrl_ops = {
    .s_ctrl = ov51a40_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
    .ops = &ov51a40_ctrl_ops,
    .id = V4L2_CID_SENSOR_DATA_LANES,
    .name = "sensor data lanes",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_VOLATILE,
    .min = 1,
    .max = 4,
    .step = 1,
    .def = 4,
};

static const struct v4l2_ctrl_config ov51a40_image_mode_cfg = {
    .ops = &ov51a40_ctrl_ops,
    .id = V4L2_CID_SENSOR_IMAGE_MODE,
    .name = "OV51A40 image mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = SENSOR_IMAGE_SDR,
    .max = SENSOR_IMAGE_MODE_MAX - 1,
    .step = 1,
    .def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config ov51a40_color_bar_mode_cfg = {
    .ops = &ov51a40_ctrl_ops,
    .id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
    .name = "OV51A40 color bar mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = OV51A40_COLOR_BAR_MODE_NONE,
    .max = OV51A40_COLOR_BAR_MODE_TYPE4,
    .step = 1,
    .def = OV51A40_COLOR_BAR_MODE_NONE,
};

static int ov51a40_initialize_controls(struct ov51a40 *ov51a40)
{
    const struct ov51a40_mode *mode;
    struct v4l2_ctrl_handler *handler;
    s64 exposure_max, vblank_def;
    u32 h_blank;
    int ret;
    u64 dst_pixel_rate = 0;
    u32 lane_num = ov51a40->bus_cfg.bus.mipi_csi2.num_data_lanes;

    handler = &ov51a40->ctrl_handler;
    mode = ov51a40->cur_mode;
    ret = v4l2_ctrl_handler_init(handler, 9);
    if (ret)
        return ret;
    handler->lock = &ov51a40->mutex;

    ov51a40->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
            V4L2_CID_LINK_FREQ,
            ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

    dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;

    ov51a40->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
            V4L2_CID_PIXEL_RATE,
            0, PIXEL_RATE_WITH_2160M,
            1, dst_pixel_rate);

    __v4l2_ctrl_s_ctrl(ov51a40->link_freq,
               mode->mipi_freq_idx);

    h_blank = mode->hts_def - mode->width;
    ov51a40->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
                h_blank, h_blank, 1, h_blank);

    if (ov51a40->hblank)
        ov51a40->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

    vblank_def = OV51A40_VBLANK_MIN;
    ov51a40->vblank = v4l2_ctrl_new_std(handler, &ov51a40_ctrl_ops,
                V4L2_CID_VBLANK, vblank_def,
                OV51A40_VTS_MAX - mode->height,
                1, vblank_def);

    exposure_max = mode->vts_def - 25;

    ov51a40->exposure = v4l2_ctrl_new_std(handler, &ov51a40_ctrl_ops,
                V4L2_CID_EXPOSURE, OV51A40_EXPOSURE_MIN,
                0x7ffffff, OV51A40_EXPOSURE_STEP,
                mode->exp_def);

    ov51a40->anal_gain = v4l2_ctrl_new_std(handler, &ov51a40_ctrl_ops,
                V4L2_CID_GAIN, OV51A40_GAIN_MIN,
                OV51A40_GAIN_MAX, OV51A40_GAIN_STEP,
                OV51A40_GAIN_DEFAULT);

    ov51a40->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
    if (ov51a40->data_lanes)
        ov51a40->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;

    v4l2_ctrl_new_custom(handler, &ov51a40_image_mode_cfg, NULL);
    v4l2_ctrl_new_custom(handler, &ov51a40_color_bar_mode_cfg, NULL);

    if (handler->error) {
        ret = handler->error;
        dev_err(ov51a40->dev,
            "Failed to init controls(%d)\n", ret);
        goto err_free_handler;
    }

    ov51a40->subdev.ctrl_handler = handler;

    return 0;

err_free_handler:
    v4l2_ctrl_handler_free(handler);

    return ret;
}

int ov51a40_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_write_a16d8(client, OV51A40_SLAVE_ID, OV51A40_SOFTWARE_RESET_REG, 0x01);

	ret = i2c_read_a16d8(client, OV51A40_SLAVE_ID, OV51A40_REG_CHIP_ID, &val);
	id |= (val << 16);
	val = 0;
	ret = i2c_read_a16d8(client, OV51A40_SLAVE_ID, OV51A40_REG_CHIP_ID + 1, &val);
	id |= (val << 8);
	val = 0;
	ret = i2c_read_a16d8(client, OV51A40_SLAVE_ID, OV51A40_REG_CHIP_ID + 2, &val);
	id |= val;

	if (id != CHIP_ID) {
		dev_err(&client->dev, "Unexpected OV%06x sensor id(%06x), ret(%d)\n", CHIP_ID, id, ret);
		return -ENODEV;
	}

	dev_err(&client->dev, "Detected OV%06x sensor\n", CHIP_ID);

	return 0;
}

int ov51a40_init(struct i2c_client *client, void *sdrv)
{
    struct device *dev = &client->dev;
    struct ov51a40 *ov51a40;
    struct v4l2_subdev *sd;
    int ret;

    ov51a40 = devm_kzalloc(dev, sizeof(*ov51a40), GFP_KERNEL);
    if (!ov51a40)
        return -ENOMEM;

    ov51a40->client = client;
    dev_set_drvdata(dev, ov51a40);
    ov51a40->client->addr = OV51A40_SLAVE_ID;
    //ov51a40->gpio = &sdrv->gpio;
    ov51a40->sdrv = sdrv;
    ov51a40->dev = dev;
    ov51a40->regmap = devm_regmap_init_i2c(client, &ov51a40_regmap_config);
    if (IS_ERR(ov51a40->regmap)) {
        dev_err(ov51a40->dev, "Unable to initialize regmap \n");
        return -ENODEV;
    }

    ov51a40->support_modes = supported_modes_dphy;
    ov51a40->cfg_num = ARRAY_SIZE(supported_modes_dphy);
    ov51a40->img_mode = SENSOR_IMAGE_SDR;
    ov51a40_apply_img_mode(ov51a40);

    ov51a40->cur_mode = &ov51a40->support_modes[ov51a40->img_mode_idx];
    ov51a40->nlanes = 4;

    mutex_init(&ov51a40->mutex);

    sd = &ov51a40->subdev;
    v4l2_i2c_subdev_init(sd, client, &ov51a40_subdev_ops);
    ret = ov51a40_initialize_controls(ov51a40);
    if (ret)
        goto err_destroy_mutex;

    ret = ov51a40_parse_mclk(ov51a40);
    if (ret) {
        dev_err(ov51a40->dev, "Failed to parse mclk\n");
        goto err_free_handler;
    }

    ret = ov51a40_parse_power(ov51a40);
    if (ret) {
        dev_err(ov51a40->dev, "Failed to parse power\n");
        goto err_free_handler;
    }

    ret = ov51a40_power_on(ov51a40);
    if (ret) {
        dev_err(ov51a40->dev, "Power on failed for chip id: %d\n", ret);
        ov51a40_power_off(ov51a40);
        goto err_free_handler;
    }

    ret = ov51a40_sensor_id(client);
    ov51a40_power_off(ov51a40);

    if (ret) {
        dev_err(ov51a40->dev, "Chip id check failed: %d\n", ret);
        goto err_free_handler;
    }

    /* Initialize subdev */
    sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
    sd->dev = ov51a40->dev;
    sd->internal_ops = &ov51a40_internal_ops;
    sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

    ov51a40->pad.flags = MEDIA_PAD_FL_SOURCE;
    sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
    ret = media_entity_pads_init(&sd->entity, 1, &ov51a40->pad);
    if (ret < 0)
        goto err_free_handler;

    ret = v4l2_async_register_subdev(sd);
    if (ret) {
        dev_err(dev, "v4l2 async register subdev failed\n");
        goto err_clean_entity;
    }

    ov51a40->dbg = aml_sensor_debugfs_create(
        &(struct aml_sensor_debugfs_cfg){
            .dev = dev,
            .regmap = ov51a40->regmap,
            .lock = &ov51a40->mutex,
            .name_prefix = "ov51a40",
        });

    return 0;

err_clean_entity:
    media_entity_cleanup(&sd->entity);
err_free_handler:
    v4l2_ctrl_handler_free(&ov51a40->ctrl_handler);
err_destroy_mutex:
    mutex_destroy(&ov51a40->mutex);

    return ret;
}

int ov51a40_deinit(struct i2c_client *client)
{
    struct v4l2_subdev *sd = i2c_get_clientdata(client);
    struct ov51a40 *ov51a40 = to_ov51a40(sd);

    aml_sensor_debugfs_remove(ov51a40->dbg);
    v4l2_async_unregister_subdev(sd);
    media_entity_cleanup(&sd->entity);
    v4l2_ctrl_handler_free(&ov51a40->ctrl_handler);
    ov51a40_power_off(ov51a40);
    mutex_destroy(&ov51a40->mutex);
    return 0;
}

static int ov51a40_probe(struct i2c_client *client)
{
	return ov51a40_init(client, NULL);
}

static void ov51a40_remove(struct i2c_client *client)
{
	ov51a40_deinit(client);
}

static const struct of_device_id ov51a40_of_match[] = {
	{ .compatible = "ovti,ov51a40" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov51a40_of_match);

static struct i2c_driver ov51a40_i2c_driver = {
	.probe  = ov51a40_probe,
	.remove = ov51a40_remove,
	.driver = {
		.name  = "ov51a40",
		.of_match_table = of_match_ptr(ov51a40_of_match),
	},
};

module_i2c_driver(ov51a40_i2c_driver);

MODULE_DESCRIPTION("OV51A40 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");



