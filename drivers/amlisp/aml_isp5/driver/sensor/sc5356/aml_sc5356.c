// SPDX-License-Identifier: GPL-2.0-only
/*
 * OmniVision sc5356 Camera Sensor Driver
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

#include "aml_sc5356.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"


static u32 sc5356_mode_idx_from_img_mode(enum sensor_image_mode img_mode)
{
    return SC5356_MODE_SCG_30FPS;
}

static void sc5356_apply_img_mode(struct sc5356 *sc5356)
{
    u32 idx = sc5356_mode_idx_from_img_mode(sc5356->img_mode);

    if (idx >= sc5356->cfg_num)
        idx = SC5356_MODE_SCG_30FPS;
    sc5356->img_mode_idx = idx;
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

static const struct sc5356_mode supported_modes_dphy[] = {
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 2592,
        .height = 1944,
        .max_fps = {
            .numerator = 10000,
            .denominator = 300000,
        },
        .hts_def = 0x05dc * 2,
        .vts_def = 0x07d0,
        .exp_def = 0x0080 * 4,
        .mipi_freq_idx = 0,
        .bpp = 10,
        .reg_list = sc5356_2592x1944_30fps_2lane_10bit_sdr_dphy_regs,
        .data_size = ARRAY_SIZE(sc5356_2592x1944_30fps_2lane_10bit_sdr_dphy_regs),
    },
};

static const s64 link_freq_items[] = {
    MIPI_FREQ_800M / 2,
};

static int sc5356_write_reg(struct sc5356 *sc5356, u16 addr, u8 value)
{
    int i, ret;

    for (i = 0; i < 3; i++) {
        ret = regmap_write(sc5356->regmap, addr, value);
        if (0 == ret) {
            break;
        }
    }

    if (ret)
        dev_err(sc5356->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

    return ret;
}


static int sc5356_set_register_array(struct sc5356 *sc5356,
                     const struct sc5356_regval *settings,
                     unsigned int num_settings)
{
    unsigned int i;
    int ret = 0;

    for (i = 0; i < num_settings; ++i, ++settings) {
        if (settings->addr == 0xffff) {
            msleep(settings->val);
            continue;
        }
        ret = sc5356_write_reg(sc5356, settings->addr, settings->val);
        if (ret < 0)
            return ret;
    }

    return 0;
}

static inline int sc5356_read_reg(struct sc5356 *sc5356, u16 addr, u8 *value)
{
    unsigned int regval;

    int i, ret;

    for ( i = 0; i < 3; ++i ) {
        ret = regmap_read(sc5356->regmap, addr, &regval);
        if ( 0 == ret ) {
            break;
        }
    }

    if (ret)
        dev_err(sc5356->dev, "I2C read with i2c transfer failed for addr: %x, ret %d\n", addr, ret);

    *value = regval & 0xff;
    return 0;
}

static void sc5356_color_bar_mode(struct sc5356 *sc5356, u8 mode)
{
    dev_info(sc5356->dev, "color bar mode has not been implemented\n");
}

static int sc5356_get_reso_dist(const struct sc5356_mode *mode,
                struct v4l2_mbus_framefmt *framefmt)
{
    return abs(mode->width - framefmt->width) +
           abs(mode->height - framefmt->height);
}

static const struct sc5356_mode *
sc5356_find_best_fit(struct sc5356 *sc5356, struct v4l2_subdev_format *fmt)
{
    struct v4l2_mbus_framefmt *framefmt = &fmt->format;
    int dist;
    int cur_best_fit = 0;
    int cur_best_fit_dist = -1;
    unsigned int i;

    pr_err("sc5356_find_best_fit: img_mode_idx(%d), cfg_num(%d)", sc5356->img_mode_idx, sc5356->cfg_num);
    if (sc5356->img_mode_idx < sc5356->cfg_num) {
        const struct sc5356_mode *want = &sc5356->support_modes[sc5356->img_mode_idx];

        if (want->bus_fmt == framefmt->code &&
            sc5356_get_reso_dist(want, framefmt) == 0) {
            dev_info(sc5356->dev,
                 "%s: img_mode_idx(%u) exact match %ux%u mipi_freq_idx(%d)\n",
                 __func__, sc5356->img_mode_idx,
                 want->width, want->height, want->mipi_freq_idx);
            return want;
        }
    }

    for (i = 0; i < sc5356->cfg_num; i++) {
        dist = sc5356_get_reso_dist(&sc5356->support_modes[i], framefmt);
        if ((cur_best_fit_dist == -1 || dist < cur_best_fit_dist) &&
            (sc5356->support_modes[i].bus_fmt == framefmt->code)) {
            cur_best_fit_dist = dist;
            cur_best_fit = i;
        }
    }
    dev_info(sc5356->dev, "%s: cur_best_fit(%d)",
         __func__, cur_best_fit);
    return &sc5356->support_modes[cur_best_fit];
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc5356_set_fmt(struct v4l2_subdev *sd,
                          struct v4l2_subdev_state *cfg,
                          struct v4l2_subdev_format *fmt)
#else
static int sc5356_set_fmt(struct v4l2_subdev *sd,
              struct v4l2_subdev_pad_config *cfg,
              struct v4l2_subdev_format *fmt)
#endif
{
    int ret;
    struct sc5356 *sc5356 = to_sc5356(sd);
    const struct sc5356_mode *mode;
    struct v4l2_mbus_framefmt *format = NULL;
    s64 h_blank, vblank_def;
    u64 pixel_rate = 0;
    u32 lane_num = sc5356->bus_cfg.bus.mipi_csi2.num_data_lanes;
    dev_info(sc5356->dev, "%s: lane_num(%d)", __func__, lane_num);
    mutex_lock(&sc5356->mutex);

    mode = sc5356_find_best_fit(sc5356, fmt);
    fmt->format.code = mode->bus_fmt;
    fmt->format.width = ALIGN_DOWN(mode->width, 64);
    fmt->format.height = mode->height;
    fmt->format.field = V4L2_FIELD_NONE;
    if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        format = &cfg->pads[fmt->pad].format;
#else
        format = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
    } else {
        const struct sc5356_mode *prev_mode = sc5356->cur_mode;
        pr_info("%s: prev_mode(%p), mode(%p)", __func__, prev_mode, mode);
        format = &sc5356->current_format;
        sc5356->cur_mode = mode;
        if (prev_mode != mode) {
            s64 exposure_max = (s64)mode->vts_def - 9;
            pr_info("%s: exposure_max(%lld)", __func__, exposure_max);
            __v4l2_ctrl_modify_range(sc5356->exposure, SC5356_EXPOSURE_MIN,
                         exposure_max, SC5356_EXPOSURE_STEP,
                         mode->exp_def);
            __v4l2_ctrl_s_ctrl(sc5356->exposure, mode->exp_def);
        }
        pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;
        pr_info("%s: pixel_rate(%lld)", __func__, pixel_rate);
        __v4l2_ctrl_s_ctrl_int64(sc5356->pixel_rate,
                     pixel_rate);
        __v4l2_ctrl_s_ctrl(sc5356->link_freq,
                   mode->mipi_freq_idx);
        pr_info("%s: mode->mipi_freq_idx(%d)", __func__, mode->mipi_freq_idx);
        __v4l2_ctrl_s_ctrl(sc5356->data_lanes, sc5356->nlanes);
        pr_info("%s: sc5356->nlanes(%d)", __func__, sc5356->nlanes);
    }
    *format = fmt->format;

    dev_info(sc5356->dev, "%s: mode->mipi_freq_idx(%d)",
         __func__, mode->mipi_freq_idx);

    mutex_unlock(&sc5356->mutex);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc5356_get_fmt(struct v4l2_subdev *sd,
                          struct v4l2_subdev_state *cfg,
                          struct v4l2_subdev_format *fmt)
#else
static int sc5356_get_fmt(struct v4l2_subdev *sd,
              struct v4l2_subdev_pad_config *cfg,
              struct v4l2_subdev_format *fmt)
#endif
{
    struct sc5356 *sc5356 = to_sc5356(sd);

    struct v4l2_mbus_framefmt *framefmt;
    mutex_lock(&sc5356->mutex);
    if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        framefmt = &cfg->pads[fmt->pad].format;
#else
        framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
    } else {
        framefmt = &sc5356->current_format;
    }
    fmt->format = *framefmt;
    mutex_unlock(&sc5356->mutex);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc5356_enum_mbus_code(struct v4l2_subdev *sd,
                                 struct v4l2_subdev_state *cfg,
                                 struct v4l2_subdev_mbus_code_enum *code)
#else
static int sc5356_enum_mbus_code(struct v4l2_subdev *sd,
                 struct v4l2_subdev_pad_config *cfg,
                 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
    struct sc5356 *sc5356 = to_sc5356(sd);

    if (code->index != 0)
        return -EINVAL;
    code->code = sc5356->cur_mode->bus_fmt;

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc5356_enum_frame_sizes(struct v4l2_subdev *sd,
                                  struct v4l2_subdev_state *cfg,
                                  struct v4l2_subdev_frame_size_enum *fse)
#else
static int sc5356_enum_frame_sizes(struct v4l2_subdev *sd,
                   struct v4l2_subdev_pad_config  *cfg,
                   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
    struct sc5356 *sc5356 = to_sc5356(sd);

    if (fse->index >= sc5356->cfg_num)
        return -EINVAL;

    if (fse->code != sc5356->support_modes[fse->index].bus_fmt)
        return -EINVAL;

    fse->min_width  = sc5356->support_modes[fse->index].width;
    fse->max_width  = sc5356->support_modes[fse->index].width;
    fse->max_height = sc5356->support_modes[fse->index].height;
    fse->min_height = sc5356->support_modes[fse->index].height;

    return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int sc5356_g_frame_interval(struct v4l2_subdev *sd,
                   struct v4l2_subdev_frame_interval *fi)
{
    struct sc5356 *sc5356 = to_sc5356(sd);
    const struct sc5356_mode *mode = sc5356->cur_mode;

    fi->interval = mode->max_fps;

    return 0;
}
#endif

static int sc5356_start_stream(struct sc5356 *sc5356)
{
    int ret = 0;
    ret = sc5356_set_register_array(sc5356, sc5356->cur_mode->reg_list, sc5356->cur_mode->data_size);
    if (ret < 0) {
        pr_err( "Could not set initial setting\n");
        return ret;
    }
    if (sc5356->color_bar_mode != SC5356_COLOR_BAR_MODE_NONE) {
        sc5356_color_bar_mode(sc5356, sc5356->color_bar_mode);
    }
    return sc5356_write_reg(sc5356, SC5356_REG_CTRL_MODE, SC5356_MODE_STREAMING);
}

static int sc5356_stop_stream(struct sc5356 *sc5356)
{
    return sc5356_write_reg(sc5356, SC5356_REG_CTRL_MODE, SC5356_MODE_SW_STANDBY);
}

static int sc5356_s_stream(struct v4l2_subdev *sd, int on)
{
    struct sc5356 *sc5356 = to_sc5356(sd);
    int ret = 0;

    mutex_lock(&sc5356->mutex);
    on = !!on;
    if (on == sc5356->streaming)
        goto unlock_and_return;

    if (on) {
        ret = sc5356_start_stream(sc5356);
        if (ret) {
            pr_err("start stream failed\n");
            goto unlock_and_return;
        }
    } else {
        sc5356_stop_stream(sc5356);
    }

    sc5356->streaming = on;

unlock_and_return:
    mutex_unlock(&sc5356->mutex);

    return ret;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 sc5356_cal_delay(u32 cycles)
{
    return DIV_ROUND_UP(cycles, SC5356_XVCLK_FREQ / 1000 / 1000);
}

int sc5356_power_on(struct sc5356 *sc5356)
{
    if (sc5356->power_on_flag) {
        pr_err("sc5356_power_on: already powered on\n");
        return 0;
    }
    sc5356->power_on_flag = 1;
    int ret = 0;
    u32 delay_us = 0;
    sc5356->xclk = devm_clk_get(sc5356->dev, "xclk");
    if (IS_ERR_OR_NULL(sc5356->xclk)) {
        dev_err(sc5356->dev, "could not get xclk\n");
        return PTR_ERR(sc5356->xclk);
    }
    ret = clk_set_rate(sc5356->xclk, SC5356_XVCLK_FREQ);
    if (ret < 0)
        dev_err(sc5356->dev, "set xclk rate %d, ret %d\n",
            SC5356_XVCLK_FREQ, ret);
    ret = clk_prepare_enable(sc5356->xclk);
    if (ret) {
        dev_err(sc5356->dev, "failed to enable clock: %d\n", ret);
        return ret;
    }

    usleep_range(5000, 5500);

    if (!IS_ERR_OR_NULL(sc5356->rst_gpio)) {
        gpiod_set_value_cansleep(sc5356->rst_gpio, 0);
        dev_err(sc5356->dev, "reset gpio low\n");
    } else {
        dev_err(sc5356->dev, "invalid reset gpio\n");
    }

    usleep_range(5000, 5500);

    if (!IS_ERR_OR_NULL(sc5356->rst_gpio)) {
        gpiod_set_value_cansleep(sc5356->rst_gpio, 1);
        dev_err(sc5356->dev, "reset gpio high\n");
    } else {
        dev_err(sc5356->dev, "invalid reset gpio\n");
    }
    if (!IS_ERR_OR_NULL(sc5356->pwdn_gpio)) {
        gpiod_set_value_cansleep(sc5356->pwdn_gpio, 1);
        dev_err(sc5356->dev, "pwdn gpio high\n");
    } else {
		dev_err(sc5356->dev, "invalid pwdn gpio\n");
	}

	/* 8192 cycles prior to first SCCB transaction */
	delay_us = sc5356_cal_delay(8192);
	usleep_range(delay_us, delay_us * 2);

	return ret;
}

int sc5356_power_off(struct sc5356 *sc5356)
{
    if (!sc5356->power_on_flag) {
        pr_err("sc5356_power_off: already powered off\n");
        return 0;
    }
    sc5356->power_on_flag = 0;
    if (!IS_ERR_OR_NULL(sc5356->rst_gpio)) {
        gpiod_set_value_cansleep(sc5356->rst_gpio, 0);
        dev_err(sc5356->dev, "reset gpio low\n");
    } else {
        dev_err(sc5356->dev, "invalid reset gpio\n");
    }
    if (!IS_ERR_OR_NULL(sc5356->pwdn_gpio)) {
            gpiod_set_value_cansleep(sc5356->pwdn_gpio, 0);
            dev_err(sc5356->dev, "power gpio low\n");
        } else {
            dev_err(sc5356->dev, "invalid power gpio\n");
    }
    if (!IS_ERR_OR_NULL(sc5356->xclk)) {
        clk_disable_unprepare(sc5356->xclk);
        devm_clk_put(sc5356->dev, sc5356->xclk);
        sc5356->xclk = NULL;
    }
    return 0;
}

static struct sc5356 *sc5356_get_from_dev(struct device *dev)
{
    struct i2c_client *client = to_i2c_client(dev);
    struct v4l2_subdev *sd = i2c_get_clientdata(client);

    if (sd)
        return to_sc5356(sd);

    return dev_get_drvdata(dev);
}

int sc5356_power_resume(struct device *dev)
{
    struct sc5356 *sc5356 = sc5356_get_from_dev(dev);

    if (!sc5356)
        return 0;

    return sc5356_power_on(sc5356);
}

int sc5356_power_suspend(struct device *dev)
{
    struct sc5356 *sc5356 = sc5356_get_from_dev(dev);

    if (!sc5356)
        return 0;

    return sc5356_power_off(sc5356);

}

static int sc5356_log_status(struct v4l2_subdev *sd)
{
    struct sc5356 *sc5356 = to_sc5356(sd);

    dev_info(sc5356->dev, "log status done\n");

    return 0;
}

static int sc5356_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
    struct sc5356 *sc5356 = to_sc5356(sd);
    struct v4l2_mbus_framefmt *try_fmt = NULL;
    pr_info("%s ++\n", __func__);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        try_fmt = & fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
        try_fmt = & fh->state->pads[0].try_fmt;
#else
        try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif
    const struct sc5356_mode *def_mode = &sc5356->support_modes[0];
    sc5356_power_on(sc5356);
    mutex_lock(&sc5356->mutex);
    /* Initialize try_fmt */
    try_fmt->width = def_mode->width;
    try_fmt->height = def_mode->height;
    try_fmt->code = def_mode->bus_fmt;
    try_fmt->field = V4L2_FIELD_NONE;

    mutex_unlock(&sc5356->mutex);
    pr_info("%s --\n", __func__);
    return 0;
}

static int sc5356_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh) {
    struct sc5356 *sc5356 = to_sc5356(sd);
    pr_info("%s ++\n", __func__);
    sc5356_stop_stream(sc5356);
    sc5356_power_off(sc5356);
    pr_info("%s --\n", __func__);
    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc5356_enum_frame_interval(struct v4l2_subdev *sd,
                   struct v4l2_subdev_state *state,
                   struct v4l2_subdev_frame_interval_enum *fie)
#else
static int sc5356_enum_frame_interval(struct v4l2_subdev *sd,
                       struct v4l2_subdev_pad_config  *sd_pad,
                       struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
    struct sc5356 *sc5356 = to_sc5356(sd);

    if (fie->index >= sc5356->cfg_num)
        return -EINVAL;

    fie->code = sc5356 ->support_modes[fie->index].bus_fmt;
    fie->width = sc5356->support_modes[fie->index].width;
    fie->height = sc5356->support_modes[fie->index].height;
    fie->interval = sc5356->support_modes[fie->index].max_fps;
    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int sc5356_get_selection(struct v4l2_subdev *sd,
                         struct v4l2_subdev_state *cfg,
                         struct v4l2_subdev_selection *sel)
#else
int sc5356_get_selection(struct v4l2_subdev *sd,
                         struct v4l2_subdev_pad_config *cfg,
                         struct v4l2_subdev_selection *sel)
#endif
{
    int rtn = 0;
    struct sc5356 *sc5356 = to_sc5356(sd);
    const struct sc5356_mode *mode = sc5356->cur_mode;
    struct v4l2_mbus_framefmt *format;

    switch (sel->target) {
    case V4L2_SEL_TGT_CROP_DEFAULT:
    case V4L2_SEL_TGT_CROP:
        format = &sc5356->current_format;
        sel->r.left = 0;
        sel->r.top = 0;
        sel->r.width = format->width;
        sel->r.height = format->height;
        break;
    default:
        rtn = -EINVAL;
        dev_err(sc5356->dev, "Error support target: 0x%x\n", sel->target);
        break;
    }

    return rtn;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc5356_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_state *cfg)
#else
static int sc5356_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_pad_config *cfg)
#endif
{
    struct v4l2_subdev_format fmt = {
        .which = V4L2_SUBDEV_FORMAT_TRY,
        .format = {
            .field = V4L2_FIELD_NONE,
            .code = MEDIA_BUS_FMT_SBGGR10_1X10,
            .width = 2592,
            .height = 1944,
        },
    };

    sc5356_set_fmt(subdev, cfg, &fmt);

    return 0;
}

static const struct v4l2_subdev_internal_ops sc5356_internal_ops = {
    .open = sc5356_open,
    .close = sc5356_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
    .init_state = sc5356_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops sc5356_core_ops = {
    .log_status = sc5356_log_status,
};

static const struct v4l2_subdev_video_ops sc5356_video_ops = {
    .s_stream = sc5356_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
    .g_frame_interval = sc5356_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops sc5356_pad_ops = {
    .enum_mbus_code = sc5356_enum_mbus_code,
    .enum_frame_size = sc5356_enum_frame_sizes,
    .enum_frame_interval = sc5356_enum_frame_interval,
    .get_selection = sc5356_get_selection,
    .get_fmt = sc5356_get_fmt,
    .set_fmt = sc5356_set_fmt,
};

static const struct v4l2_subdev_ops sc5356_subdev_ops = {
    .core   = &sc5356_core_ops,
    .video  = &sc5356_video_ops,
    .pad    = &sc5356_pad_ops,
};

static uint16_t again_index[SC5356_AGAIN_NUM] =
{
    1024, 2048, 4096, 8192, 16384, 32768
};

static uint16_t again_table[SC5356_AGAIN_NUM] =
{
    0x00, 0x08, 0x09, 0x0B, 0x0F, 0x1F
};

static uint16_t dgain_index[SC5356_DGAIN_NUM] =
{
    1024,
    1056,
    1089,
    1120,
    1152,
    1184,
    1217,
    1248,
    1280,
    1312,
    1345,
    1376,
    1408,
    1440,
    1473,
    1504,
    1536,
    1568,
	1601,
    1632,
    1664,
    1696,
    1729,
    1760,
    1792,
    1824,
    1857,
    1888,
    1920,
    1952,
    1985,
    2016,
    2048,
    2113,
    2176,
    2241,
    2304,
    2369,
    2432,
    2497,
    2560,
    2625,
    2688,
    2753,
    2816,
    2881,
    2944,
    3008,
    3072,
    3137,
    3200,
    3265,
    3328,
    3393,
    3456,
    3521,
    3584,
    3649,
    3712,
    3777,
    3840,
    3905,
    3968,
    4033,
};

static uint16_t dgain_table[SC5356_DGAIN_NUM] =
{
    0x0080,
    0x0084,
    0x0088,
    0x008c,
    0x0090,
    0x0094,
    0x0098,
    0x009c,
    0x00a0,
    0x00a4,
    0x00a8,
    0x00ac,
    0x00b0,
    0x00b4,
    0x00b8,
    0x00bc,
    0x00c0,
    0x00c4,
    0x00c8,
    0x00cc,
    0x00d0,
    0x00d4,
    0x00d8,
    0x00dc,
    0x00e0,
    0x00e4,
    0x00e8,
    0x00ec,
    0x00f0,
    0x00f4,
    0x00f8,
    0x00fc,
    0x0180,
    0x0184,
    0x0188,
    0x018c,
    0x0190,
    0x0194,
    0x0198,
    0x019c,
    0x01a0,
    0x01a4,
    0x01a8,
    0x01ac,
    0x01b0,
    0x01b4,
    0x01b8,
    0x01bc,
    0x01c0,
    0x01c4,
    0x01c8,
    0x01cc,
    0x01d0,
    0x01d4,
    0x01d8,
    0x01dc,
    0x01e0,
    0x01e4,
    0x01e8,
    0x01ec,
    0x01f0,
    0x01f4,
    0x01f8,
    0x01fc,
};

static int sc5356_clamp_vblank(struct sc5356 *sc5356)
{
    u8 msb, lsb;
    u32 vts, vblank, min_vts;
    int ret;

    if (!sc5356->cur_mode)
        return 0;

    ret = sc5356_read_reg(sc5356, SC5356_REG_VTS_H, &msb);
    if (ret)
        return ret;
    ret = sc5356_read_reg(sc5356, SC5356_REG_VTS_L, &lsb);
    if (ret)
        return ret;

    vts = ((u32)msb << 8) | lsb;
    vblank = (vts > sc5356->cur_mode->height) ?
         vts - sc5356->cur_mode->height : 0;
    if (vblank >= SC5356_VBLANK_MIN)
        return 0;

    min_vts = sc5356->cur_mode->height + SC5356_VBLANK_MIN;
    ret = sc5356_write_reg(sc5356, SC5356_REG_VTS_H, (min_vts >> 8) & 0xff);
    if (ret)
        return ret;
    ret = sc5356_write_reg(sc5356, SC5356_REG_VTS_L, min_vts & 0xff);
    if (ret)
        return ret;

    dev_info(sc5356->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
         vblank, SC5356_VBLANK_MIN, min_vts);
    return 0;
}

static int sc5356_set_gain(struct sc5356 *sc5356, u32 value) {
    int ret = 0;
    u8 again_reg = 0;
    u8 dgain_reg = dgain_table[0];
    int i, j;
    u32 dgain;
    //dev_err(sc5356->dev, "get again %d \n", value);

    if (value >= again_index[SC5356_AGAIN_NUM - 1]) {
        again_reg = again_table[SC5356_AGAIN_NUM - 1];
        dgain_reg = dgain_table[0];
    } else {
        for (i = 1; i < SC5356_AGAIN_NUM; i++) {
            if (value < again_index[i]) {
                again_reg = again_table[i-1];
                    for (j = 1; j < SC5356_DGAIN_NUM; j++) {
                        dgain = value * 1024 / again_index[i-1];
                        //dev_err(sc5356->dev, "again_index %d, dgain %d, line %d \n", again_index[i-1], dgain, __LINE__);
                        if (dgain < dgain_index[j]) {
                            dgain_reg = dgain_table[j - 1];
                            break;
                        }
                }
                break;
            }
        }
    }

    ret = sc5356_write_reg(sc5356, SC5356_REG_ANA_GAIN, again_reg);
    if (ret) {
        dev_err(sc5356->dev, "write again register fail, line %d\n", __LINE__);
        goto ERR;
    }

    /*dev_err(sc5356->dev, "write dgain register 0x%x, fine register 0x%x, line %d\n", (dgain_reg & 0xff00),
        (dgain_reg & 0xff), __LINE__);*/

    ret = sc5356_write_reg(sc5356, SC5356_REG_DIG_GAIN, (dgain_reg & 0xff00));
    if (ret) {
        dev_err(sc5356->dev, "write dgain register fail, line %d\n", __LINE__);
        goto ERR;
    }

    ret = sc5356_write_reg(sc5356, SC5356_REG_DIG_FINE_GAIN, (dgain_reg & 0xff));
    if (ret) {
        dev_err(sc5356->dev, "write dgain fine register fail, line %d\n", __LINE__);
        goto ERR;
    }

ERR:
    if (!ret)
        sc5356_clamp_vblank(sc5356);
    return ret;
}

static int sc5356_set_exposure(struct sc5356 *sc5356, u32 value)
{
    int ret = 0;
    u32 reg_val = 0;
    u8 value_l = 0;
    u8 value_h = 0;
    u8 value_m = 0;

    ret = sc5356_write_reg(sc5356, SC5356_REG_GROUP_HOLD, 0x00);
    if (ret) {
        dev_err(sc5356->dev, "write group hold register fail, line %d\n", __LINE__);
        goto ERR;
    }

    value_l = ((value & 0x0f) << 4);
    //dev_err(sc5356->dev, "write reg val 0x%x, line %d \n", reg_val, __LINE__);
    ret = sc5356_write_reg(sc5356, SC5356_REG_EXPOSURE_L, value_l);
    if (ret) {
        dev_err(sc5356->dev, "write exposure register fail, line %d\n", __LINE__);
        goto ERR;
    }

    value_m = ((value >> 4) & 0xff);
    //dev_err(sc5356->dev, "write reg val 0x%x, line %d \n", reg_val, __LINE__);
    ret = sc5356_write_reg(sc5356, (SC5356_REG_EXPOSURE_M), value_m);
    if (ret) {
        dev_err(sc5356->dev, "write exposure register fail, line %d\n", __LINE__);
        goto ERR;
    }

    value_h = ((value >> 12) & 0xff);
    //dev_err(sc5356->dev, "write reg val 0x%x, line %d \n", reg_val, __LINE__);
    ret = sc5356_write_reg(sc5356, (SC5356_REG_EXPOSURE_H), value_h);
    if (ret) {
        dev_err(sc5356->dev, "write exposure register fail, line %d\n", __LINE__);
        goto ERR;
    }

    ret = sc5356_write_reg(sc5356, SC5356_GROUP_HOLD_FRAME, 0x00);
    if (ret) {
        dev_err(sc5356->dev, "write group hold frame register fail, line %d\n", __LINE__);
        goto ERR;
    }

    ret = sc5356_write_reg(sc5356, SC5356_REG_GROUP_HOLD, 0x30);
    if (ret) {
        dev_err(sc5356->dev, "write group hold register fail, line %d\n", __LINE__);
        goto ERR;
    }

ERR:
    if (!ret)
        sc5356_clamp_vblank(sc5356);
    return ret;
}

static int sc5356_parse_mclk(struct sc5356 *sc5356)
{
    (void)sc5356;
    return 0;
}

static int sc5356_parse_power(struct sc5356 *sc5356)
{
    dev_err(sc5356->dev, "sc5356_parse_power");

    sc5356->pwdn_gpio = devm_gpiod_get_optional(sc5356->dev, "pwdn", GPIOD_OUT_LOW);
    sc5356->rst_gpio = devm_gpiod_get_optional(sc5356->dev, "reset", GPIOD_OUT_LOW);

    return 0;
}

static int sc5356_set_ctrl(struct v4l2_ctrl *ctrl)
{
    struct sc5356 *sc5356 =
        container_of(ctrl->handler, struct sc5356, ctrl_handler);

    int ret = 0;

    switch (ctrl->id) {
    case V4L2_CID_GAIN:
        ret = sc5356_set_gain(sc5356, ctrl->val);
        break;
    case V4L2_CID_EXPOSURE:
        ret = sc5356_set_exposure(sc5356, ctrl->val);
        break;
    case V4L2_CID_AML_CSI_LANES:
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
            sc5356->img_mode = (enum sensor_image_mode)ctrl->val;
            sc5356_apply_img_mode(sc5356);
            dev_info(sc5356->dev,
                 "IMAGE_MODE %u -> supported_modes[%u]\n",
                 sc5356->img_mode, sc5356->img_mode_idx);
        }
        break;
    case V4L2_CID_SENSOR_COLOR_BAR_MODE:
        sc5356->color_bar_mode = ctrl->val;
        break;
    case V4L2_CID_AML_MODE:
        break;
    default:
        dev_err(sc5356->dev, "Error ctrl->id %u, flag 0x%lx\n",
            ctrl->id, ctrl->flags);
        ret = -EINVAL;
        break;
    }

    return ret;

}

static const struct v4l2_ctrl_ops sc5356_ctrl_ops = {
    .s_ctrl = sc5356_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
    .ops = &sc5356_ctrl_ops,
    .id = V4L2_CID_SENSOR_DATA_LANES,
    .name = "sensor lanes",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_VOLATILE,
    .min = 1,
    .max = 2,
    .step = 1,
    .def = 2,
};

static const struct v4l2_ctrl_config sc5356_image_mode_cfg = {
    .ops = &sc5356_ctrl_ops,
    .id = V4L2_CID_SENSOR_IMAGE_MODE,
    .name = "SC5356 image mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = SENSOR_IMAGE_SDR,
    .max = SENSOR_IMAGE_MODE_MAX - 1,
    .step = 1,
    .def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config sc5356_color_bar_mode_cfg = {
    .ops = &sc5356_ctrl_ops,
    .id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
    .name = "SC5356 color bar mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = SC5356_COLOR_BAR_MODE_NONE,
    .max = SC5356_COLOR_BAR_MODE_TYPE4,
    .step = 1,
    .def = SC5356_COLOR_BAR_MODE_NONE,
};

static int sc5356_initialize_controls(struct sc5356 *sc5356)
{
    const struct sc5356_mode *mode;
    struct v4l2_ctrl_handler *handler;
    int ret;
    u64 dst_pixel_rate = 0;
    u32 lane_num = sc5356->bus_cfg.bus.mipi_csi2.num_data_lanes;

    handler = &sc5356->ctrl_handler;
    mode = sc5356->cur_mode;
    ret = v4l2_ctrl_handler_init(handler, 8);
    if (ret)
        return ret;
    handler->lock = &sc5356->mutex;

    sc5356->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
            V4L2_CID_LINK_FREQ,
            ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

    dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;

    sc5356->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
            V4L2_CID_PIXEL_RATE,
            0, PIXEL_RATE_WITH_800M,
            1, dst_pixel_rate);

    __v4l2_ctrl_s_ctrl(sc5356->link_freq,
               mode->mipi_freq_idx);

    sc5356->exposure = v4l2_ctrl_new_std(handler, &sc5356_ctrl_ops,
                V4L2_CID_EXPOSURE, SC5356_EXPOSURE_MIN,
                3991, SC5356_EXPOSURE_STEP,
                mode->exp_def);

    sc5356->anal_gain = v4l2_ctrl_new_std(handler, &sc5356_ctrl_ops,
                V4L2_CID_GAIN, SC5356_GAIN_MIN,
                SC5356_GAIN_MAX, SC5356_GAIN_STEP,
                SC5356_GAIN_DEFAULT);

    sc5356->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
    if (sc5356->data_lanes)
        sc5356->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;

    v4l2_ctrl_new_custom(handler, &sc5356_image_mode_cfg, NULL);
    v4l2_ctrl_new_custom(handler, &sc5356_color_bar_mode_cfg, NULL);

    if (handler->error) {
        ret = handler->error;
        dev_err(sc5356->dev,
            "Failed to init controls(%d)\n", ret);
        goto err_free_handler;
    }

    sc5356->subdev.ctrl_handler = handler;

    return 0;

err_free_handler:
    v4l2_ctrl_handler_free(handler);

    return ret;
}

int sc5356_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_read_a16d8(client, SC5356_SLAVE_ID, SC5356_REG_CHIP_ID, &val);
	id |= (val << 8);
	val = 0;
	ret = i2c_read_a16d8(client, SC5356_SLAVE_ID, SC5356_REG_CHIP_ID + 1, &val);
	id |= val;

	if (id != CHIP_ID) {
		dev_err(&client->dev, "Unexpected SC5356 sensor id(%06x), expected(%06x), ret(%d)\n", id, CHIP_ID, ret);
		return -ENODEV;
	}

	dev_err(&client->dev, "Detected SC5356 sensor %06x, expected %06x\n", id, CHIP_ID);

	return 0;
}

int sc5356_init(struct i2c_client *client, void *sdrv)
{
    struct device *dev = &client->dev;
    struct sc5356 *sc5356;
    struct v4l2_subdev *sd;
    int ret;

    sc5356 = devm_kzalloc(dev, sizeof(*sc5356), GFP_KERNEL);
    if (!sc5356)
        return -ENOMEM;

    sc5356->client = client;
    dev_set_drvdata(dev, sc5356);
    sc5356->client->addr = SC5356_SLAVE_ID;
    //sc5356->gpio = &sdrv->gpio;
    sc5356->sdrv = sdrv;
    sc5356->dev = dev;
    sc5356->regmap = devm_regmap_init_i2c(client, &sc5356_regmap_config);
    if (IS_ERR(sc5356->regmap)) {
        dev_err(sc5356->dev, "Unable to initialize regmap \n");
        return -ENODEV;
    }

    sc5356->support_modes = supported_modes_dphy;
    sc5356->cfg_num = ARRAY_SIZE(supported_modes_dphy);
    sc5356->img_mode = SENSOR_IMAGE_SDR;
    sc5356_apply_img_mode(sc5356);

    sc5356->cur_mode = &sc5356->support_modes[sc5356->img_mode_idx];
    sc5356->nlanes = 2;

    mutex_init(&sc5356->mutex);

    sd = &sc5356->subdev;
    v4l2_i2c_subdev_init(sd, client, &sc5356_subdev_ops);
    ret = sc5356_initialize_controls(sc5356);
    if (ret)
        goto err_destroy_mutex;

    ret = sc5356_parse_mclk(sc5356);
    if (ret) {
        dev_err(sc5356->dev, "Failed to parse mclk\n");
        goto err_free_handler;
    }

    ret = sc5356_parse_power(sc5356);
    if (ret) {
        dev_err(sc5356->dev, "Failed to parse power\n");
        goto err_free_handler;
    }

    ret = sc5356_power_on(sc5356);
    if (ret) {
        dev_err(sc5356->dev, "Power on failed for chip id: %d\n", ret);
        sc5356_power_off(sc5356);
        goto err_free_handler;
    }

    ret = sc5356_sensor_id(client);
    sc5356_power_off(sc5356);

    if (ret) {
        dev_err(sc5356->dev, "Chip id check failed: %d\n", ret);
        goto err_free_handler;
    }

    /* Initialize subdev */
    sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
    sd->dev = sc5356->dev;
    sd->internal_ops = &sc5356_internal_ops;
    sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

    sc5356->pad.flags = MEDIA_PAD_FL_SOURCE;
    sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
    ret = media_entity_pads_init(&sd->entity, 1, &sc5356->pad);
    if (ret < 0)
        goto err_free_handler;

    ret = v4l2_async_register_subdev(sd);
    if (ret) {
        dev_err(dev, "v4l2 async register subdev failed\n");
        goto err_clean_entity;
    }

    sc5356->dbg = aml_sensor_debugfs_create(
        &(struct aml_sensor_debugfs_cfg){
            .dev = dev,
            .regmap = sc5356->regmap,
            .lock = &sc5356->mutex,
            .name_prefix = "sc5356",
        });

    return 0;

err_clean_entity:
    media_entity_cleanup(&sd->entity);
err_free_handler:
    v4l2_ctrl_handler_free(&sc5356->ctrl_handler);
err_destroy_mutex:
    mutex_destroy(&sc5356->mutex);

    return ret;
}

int sc5356_deinit(struct i2c_client *client)
{
    struct v4l2_subdev *sd = i2c_get_clientdata(client);
    struct sc5356 *sc5356 = to_sc5356(sd);

    aml_sensor_debugfs_remove(sc5356->dbg);
    v4l2_async_unregister_subdev(sd);
    media_entity_cleanup(&sd->entity);
    v4l2_ctrl_handler_free(&sc5356->ctrl_handler);
    sc5356_power_off(sc5356);
    mutex_destroy(&sc5356->mutex);
    return 0;
}

static int sc5356_probe(struct i2c_client *client)
{
	return sc5356_init(client, NULL);
}

static void sc5356_remove(struct i2c_client *client)
{
	sc5356_deinit(client);
}

static const struct of_device_id sc5356_of_match[] = {
	{ .compatible = "smartsens,sc5356"},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, sc5356_of_match);

static struct i2c_driver sc5356_i2c_driver = {
	.probe  = sc5356_probe,
	.remove = sc5356_remove,
	.driver = {
		.name  = "sc5356",
		.of_match_table = of_match_ptr(sc5356_of_match),
	},
};

module_i2c_driver(sc5356_i2c_driver);

MODULE_DESCRIPTION("SC5356 CMOS Image Sensor Driver");
MODULE_AUTHOR("yang.chen <yang.chen@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");