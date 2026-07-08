// SPDX-License-Identifier: GPL-2.0-only
/*
 * SmartSens SC835HAI Camera Sensor Driver
 *
 * Copyright (C) 2026 Amlogic, Inc. All rights reserved.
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

#include "aml_sc835.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"


static u32 sc835_mode_idx_from_img_mode(enum sensor_image_mode img_mode)
{
    if (img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
        img_mode == SENSOR_IMAGE_HDR_LINE_INFO)
        return SC835_MODE_WDR_20FPS;
    return SC835_MODE_LINEAR_30FPS;
}

static void sc835_apply_img_mode(struct sc835 *sc835)
{
    u32 idx = sc835_mode_idx_from_img_mode(sc835->img_mode);

    if (idx >= sc835->cfg_num)
        idx = SC835_MODE_LINEAR_30FPS;
    sc835->img_mode_idx = idx;
    sc835->nlanes = sc835->support_modes[idx].lanes;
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

static const struct sc835_mode supported_modes_dphy[] = {
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 3840,
        .height = 2160,
        .max_fps = {
            .numerator = 10000,
            .denominator = 300000,
        },
        .hts_def = 0x0834,
        .vts_def = 0x08ca,
        .exp_def = 0x1187,
        .mipi_freq_idx = 0,
        .bpp = 10,
        .lanes = 2,
        .reg_list = sc835_3840x2160_30fps_2lane_10bit_sdr_dphy_regs,
        .data_size = ARRAY_SIZE(sc835_3840x2160_30fps_2lane_10bit_sdr_dphy_regs),
    },
    {
        .bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
        .width = 3840,
        .height = 2160,
        .max_fps = {
            .numerator = 10000,
            .denominator = 200000,
        },
        .hts_def = 0x07e9,
        .vts_def = 0x1194,
        .exp_def = 0x20d0,
        .mipi_freq_idx = 1,
        .bpp = 10,
        .lanes = 4,
        .reg_list = sc835_3840x2160_20fps_4lane_10bit_wdr_dphy_regs,
        .data_size = ARRAY_SIZE(sc835_3840x2160_20fps_4lane_10bit_wdr_dphy_regs),
    },
};

static const s64 link_freq_items[] = {
    SC835_LINK_FREQ_LINEAR,
    SC835_LINK_FREQ_WDR,
};

static int sc835_write_reg(struct sc835 *sc835, u16 addr, u8 value)
{
    int i, ret;

    for (i = 0; i < 3; i++) {
        ret = regmap_write(sc835->regmap, addr, value);
        if (0 == ret) {
            break;
        }
    }

    if (ret)
        dev_err(sc835->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

    return ret;
}


static int sc835_set_register_array(struct sc835 *sc835,
                     const struct sc835_regval *settings,
                     unsigned int num_settings)
{
    unsigned int i;
    int ret = 0;

    for (i = 0; i < num_settings; ++i, ++settings) {
        if (settings->addr == 0xffff) {
            msleep(settings->val);
            continue;
        }
        ret = sc835_write_reg(sc835, settings->addr, settings->val);
        if (ret < 0)
            return ret;
    }

    return 0;
}

static inline int sc835_read_reg(struct sc835 *sc835, u16 addr, u8 *value)
{
    unsigned int regval;

    int i, ret;

    for ( i = 0; i < 3; ++i ) {
        ret = regmap_read(sc835->regmap, addr, &regval);
        if ( 0 == ret ) {
            break;
        }
    }

    if (ret)
        dev_err(sc835->dev, "I2C read with i2c transfer failed for addr: %x, ret %d\n", addr, ret);

    *value = regval & 0xff;
    return 0;
}

static void sc835_color_bar_mode(struct sc835 *sc835, u8 mode)
{
    dev_info(sc835->dev, "color bar mode has not been implemented\n");
}

static int sc835_get_reso_dist(const struct sc835_mode *mode,
                struct v4l2_mbus_framefmt *framefmt)
{
    return abs(mode->width - framefmt->width) +
           abs(mode->height - framefmt->height);
}

static const struct sc835_mode *
sc835_find_best_fit(struct sc835 *sc835, struct v4l2_subdev_format *fmt)
{
    struct v4l2_mbus_framefmt *framefmt = &fmt->format;
    int dist;
    int cur_best_fit = 0;
    int cur_best_fit_dist = -1;
    unsigned int i;

    pr_err("sc835_find_best_fit: img_mode_idx(%d), cfg_num(%d)", sc835->img_mode_idx, sc835->cfg_num);
    if (sc835->img_mode_idx < sc835->cfg_num) {
        const struct sc835_mode *want = &sc835->support_modes[sc835->img_mode_idx];

        if (want->bus_fmt == framefmt->code &&
            sc835_get_reso_dist(want, framefmt) == 0) {
            dev_info(sc835->dev,
                 "%s: img_mode_idx(%u) exact match %ux%u mipi_freq_idx(%d)\n",
                 __func__, sc835->img_mode_idx,
                 want->width, want->height, want->mipi_freq_idx);
            return want;
        }
    }

    for (i = 0; i < sc835->cfg_num; i++) {
        dist = sc835_get_reso_dist(&sc835->support_modes[i], framefmt);
        if ((cur_best_fit_dist == -1 || dist < cur_best_fit_dist) &&
            (sc835->support_modes[i].bus_fmt == framefmt->code)) {
            cur_best_fit_dist = dist;
            cur_best_fit = i;
        }
    }
    dev_info(sc835->dev, "%s: cur_best_fit(%d)",
         __func__, cur_best_fit);
    return &sc835->support_modes[cur_best_fit];
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc835_set_fmt(struct v4l2_subdev *sd,
                          struct v4l2_subdev_state *cfg,
                          struct v4l2_subdev_format *fmt)
#else
static int sc835_set_fmt(struct v4l2_subdev *sd,
              struct v4l2_subdev_pad_config *cfg,
              struct v4l2_subdev_format *fmt)
#endif
{
    int ret;
    struct sc835 *sc835 = to_sc835(sd);
    const struct sc835_mode *mode;
    struct v4l2_mbus_framefmt *format = NULL;
    s64 h_blank, vblank_def;
    u64 pixel_rate = 0;
    u32 lane_num;
    mutex_lock(&sc835->mutex);

    mode = sc835_find_best_fit(sc835, fmt);
    lane_num = mode->lanes;
    if (!lane_num)
        lane_num = sc835->nlanes;
    dev_info(sc835->dev, "%s: lane_num(%d)", __func__, lane_num);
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
        const struct sc835_mode *prev_mode = sc835->cur_mode;
        pr_info("%s: prev_mode(%p), mode(%p)", __func__, prev_mode, mode);
        format = &sc835->current_format;
        sc835->cur_mode = mode;
        if (prev_mode != mode) {
            bool wdr = mode == &sc835->support_modes[SC835_MODE_WDR_20FPS];
            /*
             * Exposure is in half-lines (max ~2*VTS). WDR also packs
             * (short << 16) | long. Keep the full 24-bit range and do
             * not s_ctrl(exp_def) in WDR (that would zero the short frame).
             */
            s64 exposure_max = 0x00ffffff;

            pr_info("%s: exposure_max(%lld)", __func__, exposure_max);
            __v4l2_ctrl_modify_range(sc835->exposure, SC835_EXPOSURE_MIN,
                         exposure_max, SC835_EXPOSURE_STEP,
                         mode->exp_def);
            if (!wdr)
                __v4l2_ctrl_s_ctrl(sc835->exposure, mode->exp_def);
        }
        pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;
        pr_info("%s: pixel_rate(%lld)", __func__, pixel_rate);
        __v4l2_ctrl_s_ctrl_int64(sc835->pixel_rate,
                     pixel_rate);
        __v4l2_ctrl_s_ctrl(sc835->link_freq,
                   mode->mipi_freq_idx);
        pr_info("%s: mode->mipi_freq_idx(%d)", __func__, mode->mipi_freq_idx);
        sc835->nlanes = lane_num;
        if (sc835->data_lanes)
            __v4l2_ctrl_s_ctrl(sc835->data_lanes, lane_num);
        pr_info("%s: sc835->nlanes(%d)", __func__, sc835->nlanes);
    }
    *format = fmt->format;

    dev_info(sc835->dev, "%s: mode->mipi_freq_idx(%d)",
         __func__, mode->mipi_freq_idx);

    mutex_unlock(&sc835->mutex);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc835_get_fmt(struct v4l2_subdev *sd,
                          struct v4l2_subdev_state *cfg,
                          struct v4l2_subdev_format *fmt)
#else
static int sc835_get_fmt(struct v4l2_subdev *sd,
              struct v4l2_subdev_pad_config *cfg,
              struct v4l2_subdev_format *fmt)
#endif
{
    struct sc835 *sc835 = to_sc835(sd);

    struct v4l2_mbus_framefmt *framefmt;
    mutex_lock(&sc835->mutex);
    if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        framefmt = &cfg->pads[fmt->pad].format;
#else
        framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
    } else {
        framefmt = &sc835->current_format;
    }
    fmt->format = *framefmt;
    mutex_unlock(&sc835->mutex);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc835_enum_mbus_code(struct v4l2_subdev *sd,
                                 struct v4l2_subdev_state *cfg,
                                 struct v4l2_subdev_mbus_code_enum *code)
#else
static int sc835_enum_mbus_code(struct v4l2_subdev *sd,
                 struct v4l2_subdev_pad_config *cfg,
                 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
    struct sc835 *sc835 = to_sc835(sd);

    if (code->index != 0)
        return -EINVAL;
    code->code = sc835->cur_mode->bus_fmt;

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc835_enum_frame_sizes(struct v4l2_subdev *sd,
                                  struct v4l2_subdev_state *cfg,
                                  struct v4l2_subdev_frame_size_enum *fse)
#else
static int sc835_enum_frame_sizes(struct v4l2_subdev *sd,
                   struct v4l2_subdev_pad_config  *cfg,
                   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
    struct sc835 *sc835 = to_sc835(sd);

    if (fse->index >= sc835->cfg_num)
        return -EINVAL;

    if (fse->code != sc835->support_modes[fse->index].bus_fmt)
        return -EINVAL;

    fse->min_width  = sc835->support_modes[fse->index].width;
    fse->max_width  = sc835->support_modes[fse->index].width;
    fse->max_height = sc835->support_modes[fse->index].height;
    fse->min_height = sc835->support_modes[fse->index].height;

    return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int sc835_g_frame_interval(struct v4l2_subdev *sd,
                   struct v4l2_subdev_frame_interval *fi)
{
    struct sc835 *sc835 = to_sc835(sd);
    const struct sc835_mode *mode = sc835->cur_mode;

    fi->interval = mode->max_fps;

    return 0;
}
#endif

static int sc835_start_stream(struct sc835 *sc835)
{
    int ret = 0;

    dev_info(sc835->dev, "start_stream mode_idx %u lanes %u\n",
         sc835->img_mode_idx, sc835->nlanes);
    ret = sc835_set_register_array(sc835, sc835->cur_mode->reg_list, sc835->cur_mode->data_size);
    if (ret < 0) {
        pr_err( "Could not set initial setting\n");
        return ret;
    }
    if (sc835->color_bar_mode != SC835_COLOR_BAR_MODE_NONE) {
        sc835_color_bar_mode(sc835, sc835->color_bar_mode);
    }
    return sc835_write_reg(sc835, SC835_REG_CTRL_MODE, SC835_MODE_STREAMING);
}

static int sc835_stop_stream(struct sc835 *sc835)
{
    int ret;

    ret = sc835_write_reg(sc835, SC835_REG_CTRL_MODE, SC835_MODE_SW_STANDBY);
    if (ret)
        return ret;
    /* MBP standby also pulses soft reset; 0x0100=0 alone does not stop the stream. */
    return sc835_write_reg(sc835, 0x0103, 0x01);
}

static int sc835_s_stream(struct v4l2_subdev *sd, int on)
{
    struct sc835 *sc835 = to_sc835(sd);
    int ret = 0;

    mutex_lock(&sc835->mutex);
    on = !!on;
    if (on == sc835->streaming)
        goto unlock_and_return;

    if (on) {
        ret = sc835_start_stream(sc835);
        if (ret) {
            pr_err("start stream failed\n");
            goto unlock_and_return;
        }
    } else {
        sc835_stop_stream(sc835);
    }

    sc835->streaming = on;

unlock_and_return:
    mutex_unlock(&sc835->mutex);

    return ret;
}

int sc835_power_on(struct sc835 *sc835)
{
    if (sc835->power_on_flag) {
        pr_err("sc835_power_on: already powered on\n");
        return 0;
    }
    sc835->power_on_flag = 1;
    int ret = 0;
    sc835->xclk = devm_clk_get(sc835->dev, "xclk");
    if (IS_ERR_OR_NULL(sc835->xclk)) {
        dev_err(sc835->dev, "could not get xclk\n");
        return PTR_ERR(sc835->xclk);
    }
    ret = clk_set_rate(sc835->xclk, SC835_XVCLK_FREQ);
    if (ret < 0)
        dev_err(sc835->dev, "set xclk rate %d, ret %d\n",
            SC835_XVCLK_FREQ, ret);
    ret = clk_prepare_enable(sc835->xclk);
    if (ret) {
        dev_err(sc835->dev, "failed to enable clock: %d\n", ret);
        return ret;
    }

    usleep_range(5000, 5500);

    if (!IS_ERR_OR_NULL(sc835->rst_gpio)) {
        gpiod_set_value_cansleep(sc835->rst_gpio, 0);
        dev_err(sc835->dev, "reset gpio low\n");
    } else {
        dev_err(sc835->dev, "invalid reset gpio\n");
    }

    usleep_range(5000, 5500);

    if (!IS_ERR_OR_NULL(sc835->rst_gpio)) {
        gpiod_set_value_cansleep(sc835->rst_gpio, 1);
        dev_err(sc835->dev, "reset gpio high\n");
    } else {
        dev_err(sc835->dev, "invalid reset gpio\n");
    }
    if (!IS_ERR_OR_NULL(sc835->pwdn_gpio)) {
        gpiod_set_value_cansleep(sc835->pwdn_gpio, 1);
        dev_err(sc835->dev, "pwdn gpio high\n");
    } else {
		dev_err(sc835->dev, "invalid pwdn gpio\n");
	}

	/* 8192 cycles is ~0.3ms at 24MHz; 0x3107 still reads 0 then. */
	msleep(20);

	return ret;
}

int sc835_power_off(struct sc835 *sc835)
{
    if (!sc835->power_on_flag) {
        pr_err("sc835_power_off: already powered off\n");
        return 0;
    }
    sc835->power_on_flag = 0;
    if (!IS_ERR_OR_NULL(sc835->rst_gpio)) {
        gpiod_set_value_cansleep(sc835->rst_gpio, 0);
        dev_err(sc835->dev, "reset gpio low\n");
    } else {
        dev_err(sc835->dev, "invalid reset gpio\n");
    }
    if (!IS_ERR_OR_NULL(sc835->pwdn_gpio)) {
            gpiod_set_value_cansleep(sc835->pwdn_gpio, 0);
            dev_err(sc835->dev, "power gpio low\n");
        } else {
            dev_err(sc835->dev, "invalid power gpio\n");
    }
    if (!IS_ERR_OR_NULL(sc835->xclk)) {
        clk_disable_unprepare(sc835->xclk);
        devm_clk_put(sc835->dev, sc835->xclk);
        sc835->xclk = NULL;
    }
    return 0;
}

static struct sc835 *sc835_get_from_dev(struct device *dev)
{
    struct i2c_client *client = to_i2c_client(dev);
    struct v4l2_subdev *sd = i2c_get_clientdata(client);

    if (sd)
        return to_sc835(sd);

    return dev_get_drvdata(dev);
}

int sc835_power_resume(struct device *dev)
{
    struct sc835 *sc835 = sc835_get_from_dev(dev);

    if (!sc835)
        return 0;

    return sc835_power_on(sc835);
}

int sc835_power_suspend(struct device *dev)
{
    struct sc835 *sc835 = sc835_get_from_dev(dev);

    if (!sc835)
        return 0;

    return sc835_power_off(sc835);

}

static int sc835_log_status(struct v4l2_subdev *sd)
{
    struct sc835 *sc835 = to_sc835(sd);

    dev_info(sc835->dev, "log status done\n");

    return 0;
}

static int sc835_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
    struct sc835 *sc835 = to_sc835(sd);
    struct v4l2_mbus_framefmt *try_fmt = NULL;
    pr_info("%s ++\n", __func__);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        try_fmt = & fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
        try_fmt = & fh->state->pads[0].try_fmt;
#else
        try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif
    const struct sc835_mode *def_mode = &sc835->support_modes[0];
    sc835_power_on(sc835);
    mutex_lock(&sc835->mutex);
    /* Initialize try_fmt */
    try_fmt->width = def_mode->width;
    try_fmt->height = def_mode->height;
    try_fmt->code = def_mode->bus_fmt;
    try_fmt->field = V4L2_FIELD_NONE;

    mutex_unlock(&sc835->mutex);
    pr_info("%s --\n", __func__);
    return 0;
}

static int sc835_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh) {
    struct sc835 *sc835 = to_sc835(sd);
    pr_info("%s ++\n", __func__);
    sc835_stop_stream(sc835);
    sc835_power_off(sc835);
    pr_info("%s --\n", __func__);
    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc835_enum_frame_interval(struct v4l2_subdev *sd,
                   struct v4l2_subdev_state *state,
                   struct v4l2_subdev_frame_interval_enum *fie)
#else
static int sc835_enum_frame_interval(struct v4l2_subdev *sd,
                       struct v4l2_subdev_pad_config  *sd_pad,
                       struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
    struct sc835 *sc835 = to_sc835(sd);

    if (fie->index >= sc835->cfg_num)
        return -EINVAL;

    fie->code = sc835 ->support_modes[fie->index].bus_fmt;
    fie->width = sc835->support_modes[fie->index].width;
    fie->height = sc835->support_modes[fie->index].height;
    fie->interval = sc835->support_modes[fie->index].max_fps;
    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int sc835_get_selection(struct v4l2_subdev *sd,
                         struct v4l2_subdev_state *cfg,
                         struct v4l2_subdev_selection *sel)
#else
int sc835_get_selection(struct v4l2_subdev *sd,
                         struct v4l2_subdev_pad_config *cfg,
                         struct v4l2_subdev_selection *sel)
#endif
{
    int rtn = 0;
    struct sc835 *sc835 = to_sc835(sd);
    const struct sc835_mode *mode = sc835->cur_mode;
    struct v4l2_mbus_framefmt *format;

    switch (sel->target) {
    case V4L2_SEL_TGT_CROP_DEFAULT:
    case V4L2_SEL_TGT_CROP:
        format = &sc835->current_format;
        sel->r.left = 0;
        sel->r.top = 0;
        sel->r.width = format->width;
        sel->r.height = format->height;
        break;
    default:
        rtn = -EINVAL;
        dev_err(sc835->dev, "Error support target: 0x%x\n", sel->target);
        break;
    }

    return rtn;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int sc835_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_state *cfg)
#else
static int sc835_entity_init_cfg(struct v4l2_subdev *subdev,
                                  struct v4l2_subdev_pad_config *cfg)
#endif
{
    struct v4l2_subdev_format fmt = {
        .which = V4L2_SUBDEV_FORMAT_TRY,
        .format = {
            .field = V4L2_FIELD_NONE,
            .code = MEDIA_BUS_FMT_SBGGR10_1X10,
            .width = 3200,
            .height = 1800,
        },
    };

    sc835_set_fmt(subdev, cfg, &fmt);

    return 0;
}

static const struct v4l2_subdev_internal_ops sc835_internal_ops = {
    .open = sc835_open,
    .close = sc835_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
    .init_state = sc835_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops sc835_core_ops = {
    .log_status = sc835_log_status,
};

static const struct v4l2_subdev_video_ops sc835_video_ops = {
    .s_stream = sc835_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
    .g_frame_interval = sc835_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops sc835_pad_ops = {
    .enum_mbus_code = sc835_enum_mbus_code,
    .enum_frame_size = sc835_enum_frame_sizes,
    .enum_frame_interval = sc835_enum_frame_interval,
    .get_selection = sc835_get_selection,
    .get_fmt = sc835_get_fmt,
    .set_fmt = sc835_set_fmt,
};

static const struct v4l2_subdev_ops sc835_subdev_ops = {
    .core   = &sc835_core_ops,
    .video  = &sc835_video_ops,
    .pad    = &sc835_pad_ops,
};

static int sc835_write_exposure_regs(struct sc835 *sc835, u32 lines,
                                      u16 reg_h, u16 reg_m, u16 reg_l)
{
    int ret;

    ret = sc835_write_reg(sc835, reg_l, (lines & 0x0f) << 4);
    if (ret)
        return ret;
    ret = sc835_write_reg(sc835, reg_m, (lines >> 4) & 0xff);
    if (ret)
        return ret;
    return sc835_write_reg(sc835, reg_h, (lines >> 12) & 0x0f);
}

static int sc835_clamp_vblank(struct sc835 *sc835)
{
    u8 msb, lsb;
    u32 vts, vblank, min_vts;
    int ret;

    if (!sc835->cur_mode)
        return 0;

    ret = sc835_read_reg(sc835, SC835_REG_VTS_H, &msb);
    if (ret)
        return ret;
    ret = sc835_read_reg(sc835, SC835_REG_VTS_L, &lsb);
    if (ret)
        return ret;

    vts = ((u32)msb << 8) | lsb;
    vblank = (vts > sc835->cur_mode->height) ?
         vts - sc835->cur_mode->height : 0;
    if (vblank >= SC835_VBLANK_MIN)
        return 0;

    min_vts = sc835->cur_mode->height + SC835_VBLANK_MIN;
    ret = sc835_write_reg(sc835, SC835_REG_VTS_H, (min_vts >> 8) & 0xff);
    if (ret)
        return ret;
    ret = sc835_write_reg(sc835, SC835_REG_VTS_L, min_vts & 0xff);
    if (ret)
        return ret;

    dev_info(sc835->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
         vblank, SC835_VBLANK_MIN, min_vts);
    return 0;
}

/* value is the 16-bit again word from the HAL lookup (MBP g_au16AgainTable). */
static int sc835_set_gain(struct sc835 *sc835, u32 value)
{
    int ret;
    bool wdr = sc835->img_mode_idx == SC835_MODE_WDR_20FPS;

    ret = sc835_write_reg(sc835, SC835_REG_AGAIN_H, (value >> 8) & 0xff);
    if (ret)
        return ret;
    ret = sc835_write_reg(sc835, SC835_REG_AGAIN_L, value & 0xff);
    if (ret)
        return ret;
    if (!wdr) {
        sc835_clamp_vblank(sc835);
        return 0;
    }

    ret = sc835_write_reg(sc835, SC835_REG_AGAIN_S_H, (value >> 8) & 0xff);
    if (ret)
        return ret;
    ret = sc835_write_reg(sc835, SC835_REG_AGAIN_S_L, value & 0xff);
    if (!ret)
        sc835_clamp_vblank(sc835);
    return ret;
}

/*
 * Linear: value is the exposure line count.
 * WDR: low 16 bits are long lines, high 16 bits are short lines (same packing as imx415).
 */
static int sc835_set_exposure(struct sc835 *sc835, u32 value)
{
    int ret;
    u32 long_lines = value & 0xffff;
    u32 short_lines = (value >> 16) & 0xffff;
    bool wdr = sc835->img_mode_idx == SC835_MODE_WDR_20FPS;

    ret = sc835_write_exposure_regs(sc835, long_lines,
                        SC835_REG_EXPOSURE_H,
                        SC835_REG_EXPOSURE_M,
                        SC835_REG_EXPOSURE_L);
    if (ret || !wdr) {
        if (!ret)
            sc835_clamp_vblank(sc835);
        return ret;
    }

    ret = sc835_write_exposure_regs(sc835, short_lines,
                         SC835_REG_EXPOSURE_S_H,
                         SC835_REG_EXPOSURE_S_M,
                         SC835_REG_EXPOSURE_S_L);
    if (!ret)
        sc835_clamp_vblank(sc835);
    return ret;
}

static int sc835_parse_mclk(struct sc835 *sc835)
{
    (void)sc835;
    return 0;
}

static int sc835_parse_power(struct sc835 *sc835)
{
    dev_err(sc835->dev, "sc835_parse_power");

    sc835->pwdn_gpio = devm_gpiod_get_optional(sc835->dev, "pwdn", GPIOD_OUT_LOW);
    sc835->rst_gpio = devm_gpiod_get_optional(sc835->dev, "reset", GPIOD_OUT_LOW);

    return 0;
}

static int sc835_set_ctrl(struct v4l2_ctrl *ctrl)
{
    struct sc835 *sc835 =
        container_of(ctrl->handler, struct sc835, ctrl_handler);

    int ret = 0;

    switch (ctrl->id) {
    case V4L2_CID_GAIN:
        ret = sc835_set_gain(sc835, ctrl->val);
        break;
    case V4L2_CID_EXPOSURE:
        ret = sc835_set_exposure(sc835, ctrl->val);
        break;
    case V4L2_CID_AML_CSI_LANES:
    case V4L2_CID_SENSOR_DATA_LANES:
        break;
    case V4L2_CID_HBLANK:
        break;
    case V4L2_CID_VBLANK:
        break;
    case V4L2_CID_AML_VTS: {
        u32 vts = ctrl->val;

        if (sc835->cur_mode) {
            u32 min_vts = sc835->cur_mode->height + SC835_VBLANK_MIN;

            if (vts < min_vts) {
                dev_info(sc835->dev,
                     "vts 0x%x below min 0x%x, clamped\n",
                     vts, min_vts);
                vts = min_vts;
            }
        }
        ret = sc835_write_reg(sc835, SC835_REG_VTS_H, (vts >> 8) & 0xff);
        if (!ret)
            ret = sc835_write_reg(sc835, SC835_REG_VTS_L, vts & 0xff);
        break;
    }
    case V4L2_CID_SENSOR_IMAGE_MODE:
        if (ctrl->val < 0 ||
            (unsigned int)ctrl->val >= SENSOR_IMAGE_MODE_MAX) {
            ret = -EINVAL;
        } else {
            sc835->img_mode = (enum sensor_image_mode)ctrl->val;
            sc835_apply_img_mode(sc835);
            sc835->cur_mode = &sc835->support_modes[sc835->img_mode_idx];
            if (sc835->link_freq)
                __v4l2_ctrl_s_ctrl(sc835->link_freq,
                           sc835->cur_mode->mipi_freq_idx);
            if (sc835->data_lanes)
                __v4l2_ctrl_s_ctrl(sc835->data_lanes, sc835->nlanes);
            dev_info(sc835->dev,
                 "IMAGE_MODE %u -> supported_modes[%u] lanes %u\n",
                 sc835->img_mode, sc835->img_mode_idx, sc835->nlanes);
        }
        break;
    case V4L2_CID_SENSOR_COLOR_BAR_MODE:
        sc835->color_bar_mode = ctrl->val;
        break;
    case V4L2_CID_AML_MODE:
        break;
    default:
        dev_err(sc835->dev, "Error ctrl->id %u, flag 0x%lx\n",
            ctrl->id, ctrl->flags);
        ret = -EINVAL;
        break;
    }

    return ret;

}

static const struct v4l2_ctrl_ops sc835_ctrl_ops = {
    .s_ctrl = sc835_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
    .ops = &sc835_ctrl_ops,
    .id = V4L2_CID_SENSOR_DATA_LANES,
    .name = "sensor lanes",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_VOLATILE,
    .min = 1,
    .max = 4,
    .step = 1,
    .def = 2,
};

static const struct v4l2_ctrl_config sc835_image_mode_cfg = {
    .ops = &sc835_ctrl_ops,
    .id = V4L2_CID_SENSOR_IMAGE_MODE,
    .name = "SC835 image mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = SENSOR_IMAGE_SDR,
    .max = SENSOR_IMAGE_MODE_MAX - 1,
    .step = 1,
    .def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config sc835_vts_cfg = {
    .ops = &sc835_ctrl_ops,
    .id = V4L2_CID_AML_VTS,
    .name = "SC835 vts",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = 1,
    .max = SC835_VTS_MAX,
    .step = 1,
    .def = 0x0753,
};

static const struct v4l2_ctrl_config sc835_color_bar_mode_cfg = {
    .ops = &sc835_ctrl_ops,
    .id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
    .name = "SC835 color bar mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = SC835_COLOR_BAR_MODE_NONE,
    .max = SC835_COLOR_BAR_MODE_TYPE4,
    .step = 1,
    .def = SC835_COLOR_BAR_MODE_NONE,
};

static int sc835_initialize_controls(struct sc835 *sc835)
{
    const struct sc835_mode *mode;
    struct v4l2_ctrl_handler *handler;
    int ret;
    u64 dst_pixel_rate = 0;
    u32 lane_num = sc835->nlanes;

    if (!lane_num && sc835->cur_mode)
        lane_num = sc835->cur_mode->lanes;
    if (!lane_num)
        lane_num = SC835_LANES;

    handler = &sc835->ctrl_handler;
    mode = sc835->cur_mode;
    ret = v4l2_ctrl_handler_init(handler, 9);
    if (ret)
        return ret;
    handler->lock = &sc835->mutex;

    sc835->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
            V4L2_CID_LINK_FREQ,
            ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

    dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;

    sc835->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
            V4L2_CID_PIXEL_RATE,
            0, PIXEL_RATE_WITH_864M,
            1, dst_pixel_rate);

    __v4l2_ctrl_s_ctrl(sc835->link_freq,
               mode->mipi_freq_idx);

    sc835->exposure = v4l2_ctrl_new_std(handler, &sc835_ctrl_ops,
                V4L2_CID_EXPOSURE, SC835_EXPOSURE_MIN,
                0x00ffffff, SC835_EXPOSURE_STEP,
                mode->exp_def);

    sc835->anal_gain = v4l2_ctrl_new_std(handler, &sc835_ctrl_ops,
                V4L2_CID_GAIN, SC835_GAIN_MIN,
                SC835_GAIN_MAX, SC835_GAIN_STEP,
                SC835_GAIN_DEFAULT);

    sc835->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
    if (sc835->data_lanes) {
        sc835->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;
        __v4l2_ctrl_s_ctrl(sc835->data_lanes, lane_num);
    }

    v4l2_ctrl_new_custom(handler, &sc835_image_mode_cfg, NULL);
    v4l2_ctrl_new_custom(handler, &sc835_color_bar_mode_cfg, NULL);
    v4l2_ctrl_new_custom(handler, &sc835_vts_cfg, NULL);

    if (handler->error) {
        ret = handler->error;
        dev_err(sc835->dev,
            "Failed to init controls(%d)\n", ret);
        goto err_free_handler;
    }

    sc835->subdev.ctrl_handler = handler;

    return 0;

err_free_handler:
    v4l2_ctrl_handler_free(handler);

    return ret;
}

int sc835_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret = -ENODEV;
	int i;

	for (i = 0; i < 5; i++) {
		id = 0;
		val = 0;
		ret = i2c_read_a16d8(client, SC835_SLAVE_ID, SC835_REG_CHIP_ID, &val);
		if (ret)
			goto retry;
		id |= (val << 8);
		val = 0;
		ret = i2c_read_a16d8(client, SC835_SLAVE_ID, SC835_REG_CHIP_ID + 1, &val);
		if (ret)
			goto retry;
		id |= val;
		if (id == CHIP_ID)
			break;
retry:
		msleep(10);
	}

	if (id != CHIP_ID) {
		dev_err(&client->dev, "Unexpected SC835 sensor id(%06x), expected(%06x), ret(%d)\n", id, CHIP_ID, ret);
		return -ENODEV;
	}

	dev_err(&client->dev, "Detected SC835 sensor %06x, expected %06x\n", id, CHIP_ID);

	return 0;
}

int sc835_init(struct i2c_client *client, void *sdrv)
{
    struct device *dev = &client->dev;
    struct sc835 *sc835;
    struct v4l2_subdev *sd;
    int ret;

    sc835 = devm_kzalloc(dev, sizeof(*sc835), GFP_KERNEL);
    if (!sc835)
        return -ENOMEM;

    sc835->client = client;
    dev_set_drvdata(dev, sc835);
    sc835->client->addr = SC835_SLAVE_ID;
    //sc835->gpio = &sdrv->gpio;
    sc835->sdrv = sdrv;
    sc835->dev = dev;
    sc835->regmap = devm_regmap_init_i2c(client, &sc835_regmap_config);
    if (IS_ERR(sc835->regmap)) {
        dev_err(sc835->dev, "Unable to initialize regmap \n");
        return -ENODEV;
    }

    sc835->support_modes = supported_modes_dphy;
    sc835->cfg_num = ARRAY_SIZE(supported_modes_dphy);
    sc835->img_mode = SENSOR_IMAGE_SDR;
    sc835_apply_img_mode(sc835);

    sc835->cur_mode = &sc835->support_modes[sc835->img_mode_idx];
    sc835->nlanes = sc835->cur_mode->lanes;

    mutex_init(&sc835->mutex);

    sd = &sc835->subdev;
    v4l2_i2c_subdev_init(sd, client, &sc835_subdev_ops);
    ret = sc835_initialize_controls(sc835);
    if (ret)
        goto err_destroy_mutex;

    ret = sc835_parse_mclk(sc835);
    if (ret) {
        dev_err(sc835->dev, "Failed to parse mclk\n");
        goto err_free_handler;
    }

    ret = sc835_parse_power(sc835);
    if (ret) {
        dev_err(sc835->dev, "Failed to parse power\n");
        goto err_free_handler;
    }

    ret = sc835_power_on(sc835);
    if (ret) {
        dev_err(sc835->dev, "Power on failed for chip id: %d\n", ret);
        sc835_power_off(sc835);
        goto err_free_handler;
    }

    ret = sc835_sensor_id(client);
    sc835_power_off(sc835);

    if (ret) {
        dev_err(sc835->dev, "Chip id check failed: %d\n", ret);
        goto err_free_handler;
    }

    /* Initialize subdev */
    sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
    sd->dev = sc835->dev;
    sd->internal_ops = &sc835_internal_ops;
    sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

    sc835->pad.flags = MEDIA_PAD_FL_SOURCE;
    sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
    ret = media_entity_pads_init(&sd->entity, 1, &sc835->pad);
    if (ret < 0)
        goto err_free_handler;

    ret = v4l2_async_register_subdev(sd);
    if (ret) {
        dev_err(dev, "v4l2 async register subdev failed\n");
        goto err_clean_entity;
    }

    sc835->dbg = aml_sensor_debugfs_create(
        &(struct aml_sensor_debugfs_cfg){
            .dev = dev,
            .regmap = sc835->regmap,
            .lock = &sc835->mutex,
            .name_prefix = "sc835",
        });

    return 0;

err_clean_entity:
    media_entity_cleanup(&sd->entity);
err_free_handler:
    v4l2_ctrl_handler_free(&sc835->ctrl_handler);
err_destroy_mutex:
    mutex_destroy(&sc835->mutex);

    return ret;
}

int sc835_deinit(struct i2c_client *client)
{
    struct v4l2_subdev *sd = i2c_get_clientdata(client);
    struct sc835 *sc835 = to_sc835(sd);

    aml_sensor_debugfs_remove(sc835->dbg);
    v4l2_async_unregister_subdev(sd);
    media_entity_cleanup(&sd->entity);
    v4l2_ctrl_handler_free(&sc835->ctrl_handler);
    sc835_power_off(sc835);
    mutex_destroy(&sc835->mutex);
    return 0;
}

static int sc835_probe(struct i2c_client *client)
{
	int ret;

	ret = sc835_init(client, NULL);
	if (ret) {
		dev_err(&client->dev, "sc835 probe failed: %d\n", ret);
		return ret;
	}

	dev_info(&client->dev, "sc835 probe success, addr=0x%02x\n",
		 client->addr);
	return 0;
}

static void sc835_remove(struct i2c_client *client)
{
	sc835_deinit(client);
}

static const struct of_device_id sc835_of_match[] = {
	{ .compatible = "smartsens,sc835"},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, sc835_of_match);

static struct i2c_driver sc835_i2c_driver = {
	.probe  = sc835_probe,
	.remove = sc835_remove,
	.driver = {
		.name  = "sc835",
		.of_match_table = of_match_ptr(sc835_of_match),
	},
};

module_i2c_driver(sc835_i2c_driver);

MODULE_DESCRIPTION("SC835 CMOS Image Sensor Driver");
MODULE_AUTHOR("yang.chen <yang.chen@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");