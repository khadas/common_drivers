// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sony imx678 Camera Sensor Driver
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

#include "aml_imx678.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

static const struct imx678_mode imx678_sdr_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SRGGB10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		/* HMAX 0x044c, VMAX 0x08ca, MIPI 891Mbps/lane */
		.hts_def = 0x044c,
		.vts_def = 0x08ca,
		.exp_def = 0x0003,
		.mipi_freq_idx = 0,
		.bpp = 10,
		.reg_list = imx678_scg_10bit_3840x2160_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(imx678_scg_10bit_3840x2160_30fps_dphy_regs),
	},
};

static const struct imx678_mode imx678_sdr_60fps_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SRGGB10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 600000,
		},
		/* HMAX 0x0226, VMAX 0x08ca, MIPI 1440Mbps/lane */
		.hts_def = 0x0226,
		.vts_def = 0x08ca,
		.exp_def = 0x0003,
		.mipi_freq_idx = 1,
		.bpp = 10,
		.reg_list = imx678_scg_10bit_3840x2160_60fps_dphy_regs,
		.data_size = ARRAY_SIZE(imx678_scg_10bit_3840x2160_60fps_dphy_regs),
	},
};

/* WDR/HDR: HCG DOL 2-frame, same approach as imx678 */
static const struct imx678_mode imx678_hdr_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SRGGB10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		/* HMAX 0x0226, VMAX 0x08ca, MIPI 1440Mbps/lane */
		.hts_def = 0x0226,
		.vts_def = 0x08ca,
		/* Packed SHR1:SHR0, matching the HDR register table. */
		.exp_def = (0x0005 << 16) | 0x04ec,
		.mipi_freq_idx = 1,
		.bpp = 10,
		.reg_list = imx678_hcg_10bit_3840x2160_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(imx678_hcg_10bit_3840x2160_30fps_dphy_regs),
	},
};

static const s64 link_freq_items[] = {
	MIPI_FREQ_891M / 2,
	MIPI_FREQ_1440M / 2,
};

/* --hdr 1 (VC) / --hdr 2 (Line) both select HCG DOL2 table; VCMODE in regs is VC(1). */
static int imx678_modes_from_img_mode(enum sensor_image_mode img_mode,
				      const struct imx678_mode **modes,
				      unsigned int *num_modes)
{
	if (img_mode == SENSOR_IMAGE_SDR) {
		*modes = imx678_sdr_modes;
		*num_modes = ARRAY_SIZE(imx678_sdr_modes);
	} else if (img_mode == SENSOR_IMAGE_SDR_60FPS) {
		*modes = imx678_sdr_60fps_modes;
		*num_modes = ARRAY_SIZE(imx678_sdr_60fps_modes);
	} else if (img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
		   img_mode == SENSOR_IMAGE_HDR_LINE_INFO) {
		*modes = imx678_hdr_modes;
		*num_modes = ARRAY_SIZE(imx678_hdr_modes);
	} else {
		return -EINVAL;
	}
	return 0;
}

static int imx678_write_reg(struct imx678 *imx678, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(imx678->regmap, addr, value);
		if (0 == ret) {
			break;
		}
	}

	if (ret)
		dev_err(imx678->dev, "i2c write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int imx678_set_register_array(struct imx678 *imx678,
					 const struct imx678_regval *settings,
					 unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		if (settings->addr == 0xffff) {
			msleep(settings->val);
			continue;
		}
		ret = imx678_write_reg(imx678, settings->addr, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static inline int imx678_read_reg(struct imx678 *imx678, u16 addr, u8 *value)
{
	unsigned int regval;

	int i, ret;

	for ( i = 0; i < 3; ++i ) {
		ret = regmap_read(imx678->regmap, addr, &regval);
		if ( 0 == ret ) {
			break;
		}
	}

	if (ret)
		dev_err(imx678->dev, "i2c read with i2c transfer failed for addr: %x, ret %d\n", addr, ret);

	*value = regval & 0xff;
	return 0;
}

static void imx678_color_bar_mode(struct imx678 *imx678, u8 mode)
{
	switch (mode) {
		case IMX678_COLOR_BAR_MODE_TYPE1:
			break;
		case IMX678_COLOR_BAR_MODE_TYPE2:
			break;
		case IMX678_COLOR_BAR_MODE_TYPE3:
			break;
		case IMX678_COLOR_BAR_MODE_TYPE4:
			break;
		default:
			break;
	}

	dev_info(imx678->dev, "starting sensor test pattern\n");
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx678_set_fmt(struct v4l2_subdev *sd,
						  struct v4l2_subdev_state *cfg,
						  struct v4l2_subdev_format *fmt)
#else
static int imx678_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct imx678 *imx678 = to_imx678(sd);
	const struct imx678_mode *mode;
	struct v4l2_mbus_framefmt *format = NULL;
	s64 h_blank, vblank_def;
	u64 pixel_rate = 0;
	u32 lane_num = imx678->bus_cfg.bus.mipi_csi2.num_data_lanes;

	mutex_lock(&imx678->mutex);

	{
		const struct imx678_mode *modes;
		unsigned int num_modes;

		if (imx678_modes_from_img_mode(imx678->img_mode, &modes, &num_modes)) {
			dev_err(imx678->dev, "Invalid image mode: %u\n", imx678->img_mode);
			mutex_unlock(&imx678->mutex);
			return -EINVAL;
		}
		mode = v4l2_find_nearest_size(modes, num_modes, width, height,
					      fmt->format.width, fmt->format.height);
	}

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
		const struct imx678_mode *prev_mode = imx678->cur_mode;

		format = &imx678->current_format;
		imx678->cur_mode = mode;
		if (prev_mode != mode) {
			s64 exposure_max;

			if (imx678->img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
			    imx678->img_mode == SENSOR_IMAGE_HDR_LINE_INFO)
				exposure_max = 0x7fffffff;
			else
			    exposure_max = (s64)mode->vts_def - 3;

			__v4l2_ctrl_modify_range(imx678->exposure, IMX678_EXPOSURE_MIN,
						 exposure_max, IMX678_EXPOSURE_STEP,
						 mode->exp_def);
			__v4l2_ctrl_s_ctrl(imx678->exposure, mode->exp_def);
		}
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(imx678->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(imx678->vblank, vblank_def,
					 IMX678_VTS_MAX - mode->height,
					 1, vblank_def);
		__v4l2_ctrl_s_ctrl(imx678->vblank, vblank_def);
		pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;
		__v4l2_ctrl_s_ctrl_int64(imx678->pixel_rate,
					 pixel_rate);
		__v4l2_ctrl_s_ctrl(imx678->link_freq,
				   mode->mipi_freq_idx);
		__v4l2_ctrl_s_ctrl(imx678->data_lanes, imx678->nlanes);
	}
	*format = fmt->format;

	dev_info(imx678->dev, "%s: mode->mipi_freq_idx(%d)",
		 __func__, mode->mipi_freq_idx);

	mutex_unlock(&imx678->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx678_get_fmt(struct v4l2_subdev *sd,
						  struct v4l2_subdev_state *cfg,
						  struct v4l2_subdev_format *fmt)
#else
static int imx678_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct imx678 *imx678 = to_imx678(sd);

	struct v4l2_mbus_framefmt *framefmt;
	mutex_lock(&imx678->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		framefmt = &cfg->pads[fmt->pad].format;
#else
		framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
	} else {
		framefmt = &imx678->current_format;
	}
	fmt->format = *framefmt;
	mutex_unlock(&imx678->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx678_enum_mbus_code(struct v4l2_subdev *sd,
								 struct v4l2_subdev_state *cfg,
								 struct v4l2_subdev_mbus_code_enum *code)
#else
static int imx678_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	struct imx678 *imx678 = to_imx678(sd);

	if (code->index != 0)
		return -EINVAL;
	code->code = imx678->cur_mode->bus_fmt;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx678_enum_frame_sizes(struct v4l2_subdev *sd,
								  struct v4l2_subdev_state *cfg,
								  struct v4l2_subdev_frame_size_enum *fse)
#else
static int imx678_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config  *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	struct imx678 *imx678 = to_imx678(sd);
	const struct imx678_mode *modes;
	unsigned int num_modes;

	if (imx678_modes_from_img_mode(imx678->img_mode, &modes, &num_modes))
		return -EINVAL;

	if (fse->index >= num_modes)
		return -EINVAL;

	if (fse->code != modes[fse->index].bus_fmt)
		return -EINVAL;

	fse->min_width  = modes[fse->index].width;
	fse->max_width  = modes[fse->index].width;
	fse->max_height = modes[fse->index].height;
	fse->min_height = modes[fse->index].height;

	return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int imx678_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct imx678 *imx678 = to_imx678(sd);
	const struct imx678_mode *mode = imx678->cur_mode;

	fi->interval = mode->max_fps;

	return 0;
}
#endif

static int imx678_set_gain(struct imx678 *imx678, u32 value);
static int imx678_set_exposure(struct imx678 *imx678, u32 value);

static int imx678_start_stream(struct imx678 *imx678)
{
	int ret = 0;

	ret = imx678_set_register_array(imx678, imx678->cur_mode->reg_list, imx678->cur_mode->data_size);
	if (ret < 0) {
		dev_err(imx678->dev, "could not set initial setting\n");
		return ret;
	}

	/* Apply controls cached while the sensor was powered down. */
	ret = imx678_set_gain(imx678, imx678->anal_gain->cur.val);
	if (ret)
		return ret;

	ret = imx678_set_exposure(imx678, imx678->exposure->cur.val);
	if (ret)
		return ret;

	if (imx678->color_bar_mode != IMX678_COLOR_BAR_MODE_NONE) {
		imx678_color_bar_mode(imx678, imx678->color_bar_mode);
	}

	ret = imx678_write_reg(imx678, IMX678_REG_CTRL_MODE, IMX678_MODE_SW_OPERATING);
	if (ret)
		return ret;

	ret = imx678_write_reg(imx678, IMX678_REG_STREAMING_CTRL_MODE, IMX678_MODE_STREAMING);
	if (ret)
		return ret;

	return 0;
}

static int imx678_stop_stream(struct imx678 *imx678)
{
	int ret;

	ret = imx678_write_reg(imx678, IMX678_REG_CTRL_MODE, IMX678_MODE_SW_STANDBY);
	if (ret)
		return ret;

	return imx678_write_reg(imx678, IMX678_REG_STREAMING_CTRL_MODE,
				IMX678_MODE_STREAMING_DISABLE);
}


static int imx678_s_stream(struct v4l2_subdev *sd, int on)
{
	struct imx678 *imx678 = to_imx678(sd);
	int ret = 0;

	mutex_lock(&imx678->mutex);
	on = !!on;
	if (on == imx678->streaming)
		goto unlock_and_return;

	if (on) {
		ret = pm_runtime_get_sync(imx678->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(imx678->dev);
			goto unlock_and_return;
		}
		ret = imx678_start_stream(imx678);
		if (ret) {
			dev_err(imx678->dev, "imx678_start_stream failed\n");
			pm_runtime_put(imx678->dev);
			goto unlock_and_return;
		}
		dev_info(imx678->dev, "stream on\n");
	} else {
		ret = imx678_stop_stream(imx678);
		pm_runtime_put(imx678->dev);
		dev_info(imx678->dev, "stream off\n");
	}

	imx678->streaming = on;

unlock_and_return:
	mutex_unlock(&imx678->mutex);

	return ret;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 imx678_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, IMX678_XVCLK_FREQ / 1000 / 1000);
}

int imx678_power_on(struct imx678 *imx678)
{
	int ret = 0;
	u32 delay_us;

	if (!IS_ERR_OR_NULL(imx678->rst_gpio)) {
		gpiod_set_value_cansleep(imx678->rst_gpio, 1);
		dev_err(imx678->dev, "reset gpio high\n");
	} else {
		dev_err(imx678->dev, "invalid reset gpio\n");
	}
	if (!IS_ERR_OR_NULL(imx678->pwdn_gpio)) {
		gpiod_set_value_cansleep(imx678->pwdn_gpio, 1);
		dev_err(imx678->dev, "pwdn gpio high\n");
	} else {
		dev_err(imx678->dev, "invalid pwdn gpio\n");
	}
	usleep_range(5000, 5500);

	imx678->xclk = devm_clk_get(imx678->dev, "xclk");
	if (IS_ERR_OR_NULL(imx678->xclk)) {
		dev_err(imx678->dev, "could not get xclk\n");
		return PTR_ERR(imx678->xclk);
	}

	imx678->mclk_pll = devm_clk_get(imx678->dev, "mclk_pll");
	if (IS_ERR_OR_NULL(imx678->mclk_pll)) {
		dev_err(imx678->dev, "could not get mclk_pll\n");
		return PTR_ERR(imx678->mclk_pll);
	}

	imx678->mclk_pre = devm_clk_get(imx678->dev, "mclk_pre");
	if (IS_ERR_OR_NULL(imx678->mclk_pre)) {
		dev_err(imx678->dev, "could not get mclk_pre\n");
		return PTR_ERR(imx678->mclk_pre);
	}

	ret = clk_set_rate(imx678->mclk_pll, 2376000000);
	if (ret < 0)
		dev_err(imx678->dev, "set mclk_pll rate %ld, ret %d\n",
			2376000000L, ret);

	ret = clk_set_rate(imx678->mclk_pre, 74250000);
	if (ret < 0)
		dev_err(imx678->dev, "set mclk_pre rate %d, ret %d\n",
			74250000, ret);

	ret = clk_set_rate(imx678->xclk, IMX678_XVCLK_FREQ);
	if (ret < 0)
		dev_err(imx678->dev, "set xclk rate %d, ret %d\n",
			IMX678_XVCLK_FREQ, ret);

	ret = clk_prepare_enable(imx678->xclk);
	if (ret) {
		dev_err(imx678->dev, "failed to enable clock: %d\n", ret);
		return ret;
	}

	/* 8192 cycles prior to first SCCB transaction */
	delay_us = imx678_cal_delay(8192);
	usleep_range(delay_us, delay_us * 2);

	return ret;
}

int imx678_power_off(struct imx678 *imx678)
{
	if (!IS_ERR_OR_NULL(imx678->rst_gpio)) {
		gpiod_set_value_cansleep(imx678->rst_gpio, 0);
		dev_err(imx678->dev, "reset gpio low\n");
	} else {
		dev_err(imx678->dev, "invalid reset gpio\n");
	}
	if (!IS_ERR_OR_NULL(imx678->pwdn_gpio)) {
		gpiod_set_value_cansleep(imx678->pwdn_gpio, 0);
		dev_err(imx678->dev, "pwdn gpio low\n");
	} else {
		dev_err(imx678->dev, "invalid pwdn gpio\n");
	}
	if (!IS_ERR_OR_NULL(imx678->xclk))
		clk_disable_unprepare(imx678->xclk);

	if (!IS_ERR_OR_NULL(imx678->xclk)) {
		devm_clk_put(imx678->dev, imx678->xclk);
		imx678->xclk = NULL;
	}
	if (!IS_ERR_OR_NULL(imx678->mclk_pll)) {
		devm_clk_put(imx678->dev, imx678->mclk_pll);
		imx678->mclk_pll = NULL;
	}
	if (!IS_ERR_OR_NULL(imx678->mclk_pre)) {
		devm_clk_put(imx678->dev, imx678->mclk_pre);
		imx678->mclk_pre = NULL;
	}
	return 0;
}

static struct imx678 *imx678_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_imx678(sd);

	return dev_get_drvdata(dev);
}

static int imx678_power_resume(struct device *dev)
{
	struct imx678 *imx678 = imx678_get_from_dev(dev);

	if (!imx678)
		return -ENODEV;

	return imx678_power_on(imx678);
}

static int imx678_power_suspend(struct device *dev)
{
	struct imx678 *imx678 = imx678_get_from_dev(dev);

	if (!imx678)
		return -ENODEV;

	imx678_power_off(imx678);
	return 0;
}

static const struct dev_pm_ops imx678_pm_ops = {
	SET_RUNTIME_PM_OPS(imx678_power_suspend, imx678_power_resume, NULL)
};
static int imx678_log_status(struct v4l2_subdev *sd)
{
	struct imx678 *imx678 = to_imx678(sd);

	dev_info(imx678->dev, "log status done\n");

	return 0;
}

static int imx678_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct imx678 *imx678 = to_imx678(sd);
	struct v4l2_mbus_framefmt *try_fmt = NULL;
	const struct imx678_mode *def_mode = &imx678_sdr_modes[0];
	dev_info(imx678->dev, "%s ++\n", __func__);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		try_fmt = & fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
		try_fmt = & fh->state->pads[0].try_fmt;
#else
		try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif
	mutex_lock(&imx678->mutex);
	/* Initialize try_fmt */
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = def_mode->bus_fmt;
	try_fmt->field = V4L2_FIELD_NONE;

	mutex_unlock(&imx678->mutex);
	dev_info(imx678->dev, "%s --\n", __func__);
	return 0;
}

static int imx678_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh) {
	struct imx678 *imx678 = to_imx678(sd);

	return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx678_enum_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_interval_enum *fie)
#else
static int imx678_enum_frame_interval(struct v4l2_subdev *sd,
					   struct v4l2_subdev_pad_config  *sd_pad,
					   struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
	struct imx678 *imx678 = to_imx678(sd);
	const struct imx678_mode *modes;
	unsigned int num_modes;

	if (imx678_modes_from_img_mode(imx678->img_mode, &modes, &num_modes))
		return -EINVAL;

	if (fie->index >= num_modes)
		return -EINVAL;

	fie->code = modes[fie->index].bus_fmt;
	fie->width = modes[fie->index].width;
	fie->height = modes[fie->index].height;
	fie->interval = modes[fie->index].max_fps;
	return 0;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int imx678_get_selection(struct v4l2_subdev *sd,
						 struct v4l2_subdev_state *cfg,
						 struct v4l2_subdev_selection *sel)
#else
int imx678_get_selection(struct v4l2_subdev *sd,
						 struct v4l2_subdev_pad_config *cfg,
						 struct v4l2_subdev_selection *sel)
#endif
{
	int rtn = 0;
	struct imx678 *imx678 = to_imx678(sd);
	const struct imx678_mode *mode = imx678->cur_mode;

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
		dev_err(imx678->dev, "error support target: 0x%x\n", sel->target);
		break;
	}

	return rtn;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx678_entity_init_cfg(struct v4l2_subdev *subdev,
								  struct v4l2_subdev_state *cfg)
#else
static int imx678_entity_init_cfg(struct v4l2_subdev *subdev,
								  struct v4l2_subdev_pad_config *cfg)
#endif
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.field = V4L2_FIELD_NONE,
			.code = MEDIA_BUS_FMT_SRGGB10_1X10,
			.width = 3840,
			.height = 2160,
		},
	};

	imx678_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static const struct v4l2_subdev_internal_ops imx678_internal_ops = {
	.open = imx678_open,
	.close = imx678_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	.init_state = imx678_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops imx678_core_ops = {
	.log_status = imx678_log_status,
};

static const struct v4l2_subdev_video_ops imx678_video_ops = {
	.s_stream = imx678_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
	.g_frame_interval = imx678_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops imx678_pad_ops = {
	.enum_mbus_code = imx678_enum_mbus_code,
	.enum_frame_size = imx678_enum_frame_sizes,
	.enum_frame_interval = imx678_enum_frame_interval,
	.get_selection = imx678_get_selection,
	.get_fmt = imx678_get_fmt,
	.set_fmt = imx678_set_fmt,
};

static const struct v4l2_subdev_ops imx678_subdev_ops = {
	.core   = &imx678_core_ops,
	.video  = &imx678_video_ops,
	.pad    = &imx678_pad_ops,
};

static int imx678_clamp_vblank(struct imx678 *imx678)
{
	u8 b0, b1, b2;
	u32 vmax, vblank, min_vmax;
	int ret;

	if (!imx678->cur_mode)
		return 0;

	ret = imx678_read_reg(imx678, IMX678_REG_VTS, &b0);
	if (ret)
		return ret;
	ret = imx678_read_reg(imx678, IMX678_REG_VTS + 1, &b1);
	if (ret)
		return ret;
	ret = imx678_read_reg(imx678, IMX678_REG_VTS + 2, &b2);
	if (ret)
		return ret;

	vmax = b0 | ((u32)b1 << 8) | (((u32)b2 & 0x0f) << 16);
	vblank = (vmax > imx678->cur_mode->height) ?
		 vmax - imx678->cur_mode->height : 0;
	if (vblank >= IMX678_VBLANK_MIN)
		return 0;

	min_vmax = imx678->cur_mode->height + IMX678_VBLANK_MIN;
	ret = imx678_write_reg(imx678, IMX678_REG_VTS, min_vmax & 0xff);
	if (ret)
		return ret;
	ret = imx678_write_reg(imx678, IMX678_REG_VTS + 1, (min_vmax >> 8) & 0xff);
	if (ret)
		return ret;
	ret = imx678_write_reg(imx678, IMX678_REG_VTS + 2, (min_vmax >> 16) & 0x0f);
	if (ret)
		return ret;

	dev_info(imx678->dev, "vblank 0x%x below min 0x%x, vmax clamped to 0x%x\n",
		 vblank, IMX678_VBLANK_MIN, min_vmax);
	return 0;
}

static int imx678_set_gain(struct imx678 *imx678, u32 value)
{
	int ret;

//	dev_info(imx678->dev, "new analog gain 0x%x\n", value);

	ret = imx678_write_reg(imx678, IMX678_REG_HOLD, IMX678_HOLD_REG_APPLY);
	if (ret)
		dev_err(imx678->dev, "unable to set hold for gain\n");

	ret = imx678_write_reg(imx678, IMX678_REG_AGAIN_L, IMX678_FETCH_LSB_GAIN(value));
	if (ret)
		dev_err(imx678->dev, "unable to write LSB gain\n");

	ret = imx678_write_reg(imx678, IMX678_REG_AGAIN_L + 1, IMX678_FETCH_MSB_GAIN(value));
	if (ret)
		dev_err(imx678->dev, "unable to write MSB gain\n");

	ret = imx678_write_reg(imx678, IMX678_REG_HOLD, IMX678_HOLD_REG_RELEASE);
	if (ret)
		dev_err(imx678->dev, "unable to clear hold for gain\n");
	else
		imx678_clamp_vblank(imx678);

	return ret;
}

static int imx678_set_exposure(struct imx678 *imx678, u32 value)
{
	int ret = 0;
	int shr0_reg = value & 0xFFFF;
	int shr1_reg = (value >> 16) & 0xFFFF;
	bool hdr = (imx678->img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
			imx678->img_mode == SENSOR_IMAGE_HDR_LINE_INFO);
//	dev_info(imx678->dev, "new exp 0x%x\n", value);

	ret = imx678_write_reg(imx678, IMX678_REG_HOLD, IMX678_HOLD_REG_APPLY);
	if (ret)
		dev_err(imx678->dev, "unable to set hold for exposure\n");

	ret = imx678_write_reg(imx678, IMX678_REG_EXP_L,
			IMX678_FETCH_LSB_BYTE_EXP(shr0_reg));
	if (ret)
		dev_err(imx678->dev, "unable to write LSB exposure\n");

	ret = imx678_write_reg(imx678, IMX678_REG_EXP_L + 1,
				IMX678_FETCH_MSB_BYTE_EXP(shr0_reg));
	if (ret)
		dev_err(imx678->dev, "unable to write MSB exposure\n");

	ret = imx678_write_reg(imx678, IMX678_REG_HOLD, IMX678_HOLD_REG_RELEASE);
	if (ret)
		dev_err(imx678->dev, "unable to clear hold for SHR0\n");

	if (hdr) {
		/* SHR1: hold again -> write -> release */
		ret = imx678_write_reg(imx678, IMX678_REG_HOLD,
						IMX678_HOLD_REG_APPLY);
		if (ret)
			dev_err(imx678->dev, "unable to set hold for SHR1\n");

		ret = imx678_write_reg(imx678, IMX678_REG_EXP_SHR1,
						IMX678_FETCH_LSB_BYTE_EXP(shr1_reg));
		if (ret)
			dev_err(imx678->dev, "unable to write LSB exposure SHR1\n");

		ret = imx678_write_reg(imx678, IMX678_REG_EXP_SHR1 + 1,
						IMX678_FETCH_MSB_BYTE_EXP(shr1_reg));
		if (ret)
			dev_err(imx678->dev, "unable to write MSB exposure SHR1\n");

		ret = imx678_write_reg(imx678, IMX678_REG_HOLD,
						IMX678_HOLD_REG_RELEASE);
		if (ret)
			dev_err(imx678->dev, "unable to clear hold for SHR1\n");
	}

	if (!ret)
		imx678_clamp_vblank(imx678);
	return ret;
}

static int imx678_parse_mclk(struct imx678 *imx678)
{
	(void)imx678;
	return 0;
}

static int imx678_parse_power(struct imx678 *imx678)
{
	dev_err(imx678->dev, "imx678_parse_power");

	imx678->pwdn_gpio = devm_gpiod_get_optional(imx678->dev, "pwdn", GPIOD_OUT_LOW);
	imx678->rst_gpio = devm_gpiod_get_optional(imx678->dev, "reset", GPIOD_OUT_LOW);

	return 0;
}

static int imx678_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx678 *imx678 =
		container_of(ctrl->handler, struct imx678, ctrl_handler);
	bool hw_ctrl = ctrl->id == V4L2_CID_GAIN ||
		       ctrl->id == V4L2_CID_EXPOSURE;
	int ret = 0;

	/* Software mode controls must remain usable while powered down. */
	if (hw_ctrl) {
		ret = pm_runtime_get_if_in_use(imx678->dev);
		if (ret <= 0)
			return ret;
	}

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = imx678_set_gain(imx678, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = imx678_set_exposure(imx678, ctrl->val);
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
			imx678->img_mode = (enum sensor_image_mode)ctrl->val;
			dev_info(imx678->dev, "image_mode %u\n", imx678->img_mode);
		}
		break;
	case V4L2_CID_SENSOR_COLOR_BAR_MODE:
		imx678->color_bar_mode = ctrl->val;
		break;
	case V4L2_CID_AML_MODE:
		break;
	default:
		dev_err(imx678->dev, "error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	if (hw_ctrl)
		pm_runtime_put(imx678->dev);

	return ret;

}


static const struct v4l2_ctrl_ops imx678_ctrl_ops = {
	.s_ctrl = imx678_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &imx678_ctrl_ops,
	.id = V4L2_CID_AML_CSI_LANES,
	.name = "sensor lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = 4,
};

static const struct v4l2_ctrl_config imx678_image_mode_cfg = {
	.ops = &imx678_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "IMX678 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config imx678_color_bar_mode_cfg = {
	.ops = &imx678_ctrl_ops,
	.id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
	.name = "IMX678 color bar mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = IMX678_COLOR_BAR_MODE_NONE,
	.max = IMX678_COLOR_BAR_MODE_TYPE4,
	.step = 1,
	.def = IMX678_COLOR_BAR_MODE_NONE,
};

static int imx678_initialize_controls(struct imx678 *imx678)
{
	const struct imx678_mode *mode;
	struct v4l2_ctrl_handler *handler;
	s64 exposure_max, vblank_def;
	u32 h_blank;
	int ret;
	u64 dst_pixel_rate = 0;
	u32 lane_num = imx678->bus_cfg.bus.mipi_csi2.num_data_lanes;

	handler = &imx678->ctrl_handler;
	mode = imx678->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 9);
	if (ret)
		return ret;
	handler->lock = &imx678->mutex;

	imx678->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
			V4L2_CID_LINK_FREQ,
			ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

	dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;

	imx678->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
			V4L2_CID_PIXEL_RATE,
			0, PIXEL_RATE_WITH_1440M,
			1, dst_pixel_rate);

	__v4l2_ctrl_s_ctrl(imx678->link_freq,
			   mode->mipi_freq_idx);

	h_blank = mode->hts_def - mode->width;
	imx678->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
				h_blank, h_blank, 1, h_blank);

	if (imx678->hblank)
		imx678->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	imx678->vblank = v4l2_ctrl_new_std(handler, &imx678_ctrl_ops,
				V4L2_CID_VBLANK, vblank_def,
				IMX678_VTS_MAX - mode->height,
				1, vblank_def);

	exposure_max = mode->vts_def - 3;

	imx678->exposure = v4l2_ctrl_new_std(handler, &imx678_ctrl_ops,
				V4L2_CID_EXPOSURE, IMX678_EXPOSURE_MIN,
				0xffff, IMX678_EXPOSURE_STEP,
				mode->exp_def);

	imx678->anal_gain = v4l2_ctrl_new_std(handler, &imx678_ctrl_ops,
				V4L2_CID_GAIN, IMX678_GAIN_MIN,
				IMX678_GAIN_MAX, IMX678_GAIN_STEP,
				IMX678_GAIN_DEFAULT);

	imx678->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
	if (imx678->data_lanes)
		imx678->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_custom(handler, &imx678_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(handler, &imx678_color_bar_mode_cfg, NULL);

	if (handler->error) {
		ret = handler->error;
		dev_err(imx678->dev,
			"failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	imx678->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;
}

int imx678_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_write_a16d8(client, IMX678_SLAVE_ID, IMX678_REG_CTRL_MODE,
			      IMX678_MODE_SW_OPERATING);
	if (ret) {
		dev_err(&client->dev, "failed to clear standby before id check\n");
		return ret;
	}
	usleep_range(30000, 31000);

	ret = i2c_read_a16d8(client, IMX678_SLAVE_ID, IMX678_REG_CHIP_ID_H, &val);
	id |= (val << 8);
	val = 0;
	ret = i2c_read_a16d8(client, IMX678_SLAVE_ID, IMX678_REG_CHIP_ID_L, &val);
	id |= val;

	if (id != CHIP_ID) {
		dev_err(&client->dev, "unexpected 0x%04x sensor id(0x%04x), ret(%d)\n", CHIP_ID, id, ret);
		return -ENODEV;
	}

	ret = i2c_write_a16d8(client, IMX678_SLAVE_ID, IMX678_REG_CTRL_MODE,
			      IMX678_MODE_SW_STANDBY);
	if (ret) {
		dev_err(&client->dev, "failed to set standby after id check\n");
		return ret;
	}

	dev_err(&client->dev, "detected 0x%04x sensor\n", CHIP_ID);

	return 0;
}

int imx678_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct imx678 *imx678;
	struct v4l2_subdev *sd;
	int ret;

	imx678 = devm_kzalloc(dev, sizeof(*imx678), GFP_KERNEL);
	if (!imx678)
		return -ENOMEM;

	imx678->client = client;
	dev_set_drvdata(dev, imx678);
	imx678->client->addr = IMX678_SLAVE_ID;
	imx678->sdrv = sdrv;
	imx678->dev = dev;
	imx678->regmap = devm_regmap_init_i2c(client, &imx678_regmap_config);
	if (IS_ERR(imx678->regmap)) {
		dev_err(imx678->dev, "unable to initialize regmap \n");
		return -ENODEV;
	}

	imx678->img_mode = SENSOR_IMAGE_SDR;
	imx678->cur_mode = &imx678_sdr_modes[0];
	imx678->nlanes = 4;

	mutex_init(&imx678->mutex);

	sd = &imx678->subdev;
	v4l2_i2c_subdev_init(sd, client, &imx678_subdev_ops);
	ret = imx678_initialize_controls(imx678);
	if (ret)
		goto err_destroy_mutex;

	ret = imx678_parse_mclk(imx678);
	if (ret) {
		dev_err(imx678->dev, "failed to parse mclk\n");
		goto err_free_handler;
	}

	ret = imx678_parse_power(imx678);
	if (ret) {
		dev_err(imx678->dev, "failed to parse power\n");
		goto err_free_handler;
	}

	ret = imx678_power_on(imx678);
	if (ret) {
		dev_err(imx678->dev, "power on failed for chip id: %d\n", ret);
		imx678_power_off(imx678);
		goto err_free_handler;
	}

	ret = imx678_sensor_id(client);
	imx678_power_off(imx678);

	if (ret) {
		dev_err(imx678->dev, "chip id check failed: %d\n", ret);
		goto err_free_handler;
	}

	/* Initialize subdev */
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->dev = imx678->dev;
	sd->internal_ops = &imx678_internal_ops;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	imx678->pad.flags = MEDIA_PAD_FL_SOURCE;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ret = media_entity_pads_init(&sd->entity, 1, &imx678->pad);
	if (ret < 0)
		goto err_free_handler;

	ret = v4l2_async_register_subdev(sd);
	if (ret) {
		dev_err(dev, "v4l2 async register subdev failed\n");
		goto err_clean_entity;
	}

	imx678->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = imx678->regmap,
			.lock = &imx678->mutex,
			.name_prefix = "imx678",
		});

	pm_runtime_enable(dev);
	dev_info(dev, "imx678 initialized\n");

	return 0;

err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_free_handler:
	v4l2_ctrl_handler_free(&imx678->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&imx678->mutex);

	return ret;
}

int imx678_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx678 *imx678 = to_imx678(sd);

	aml_sensor_debugfs_remove(imx678->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&imx678->ctrl_handler);

	mutex_destroy(&imx678->mutex);
	pm_runtime_disable(imx678->dev);
	return 0;
}

static int imx678_probe(struct i2c_client *client)
{
	return imx678_init(client, NULL);
}

static void imx678_remove(struct i2c_client *client)
{
	imx678_deinit(client);
}

static const struct of_device_id imx678_of_match[] = {
	{ .compatible = "sony,imx678" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, imx678_of_match);

static struct i2c_driver imx678_i2c_driver = {
	.probe  = imx678_probe,
	.remove = imx678_remove,
	.driver = {
		.name  = "imx678",
		.pm = &imx678_pm_ops,
		.of_match_table = of_match_ptr(imx678_of_match),
	},
};

module_i2c_driver(imx678_i2c_driver);

MODULE_DESCRIPTION("iMX678 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");
