// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sony imx585 Camera Sensor Driver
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

#include "aml_imx585.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

static const struct imx585_mode imx585_sdr_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SRGGB10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		/* HMAX 0x044c, VMAX 0x08ca, MIPI 720Mbps/lane */
		.hts_def = 0x044c,
		.vts_def = 0x08ca,
		.exp_def = 0x0008,
		.mipi_freq_idx = 0,
		.bpp = 10,
		.reg_list = imx585_scg_10bit_3840x2160_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(imx585_scg_10bit_3840x2160_30fps_dphy_regs),
	},
};

static const struct imx585_mode imx585_sdr_60fps_modes[] = {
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
		.exp_def = 0x0008,
		.mipi_freq_idx = 1,
		.bpp = 10,
		.reg_list = imx585_scg_10bit_3840x2160_60fps_dphy_regs,
		.data_size = ARRAY_SIZE(imx585_scg_10bit_3840x2160_60fps_dphy_regs),
	},
};

static const struct imx585_mode imx585_hdr_modes[] = {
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
		/* Packed SHR1/SHR0 defaults matching the DOL2 register table. */
		.exp_def = (0x000a << 16) | 0x01c4,
		.mipi_freq_idx = 1,
		.bpp = 10,
		.reg_list = imx585_hcg_10bit_3840x2160_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(imx585_hcg_10bit_3840x2160_30fps_dphy_regs),
	},
};

static const s64 link_freq_items[] = {
	MIPI_FREQ_720M / 2,
	MIPI_FREQ_1440M / 2,
};

/* --hdr 1 (VC) / --hdr 2 (Line) both select HCG DOL2 table; VCMODE in regs is VC(1). */
static int imx585_modes_from_img_mode(enum sensor_image_mode img_mode,
				      const struct imx585_mode **modes,
				      unsigned int *num_modes)
{
	if (img_mode == SENSOR_IMAGE_SDR) {
		*modes = imx585_sdr_modes;
		*num_modes = ARRAY_SIZE(imx585_sdr_modes);
	} else if (img_mode == SENSOR_IMAGE_SDR_60FPS) {
		*modes = imx585_sdr_60fps_modes;
		*num_modes = ARRAY_SIZE(imx585_sdr_60fps_modes);
	} else if (img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
		   img_mode == SENSOR_IMAGE_HDR_LINE_INFO) {
		*modes = imx585_hdr_modes;
		*num_modes = ARRAY_SIZE(imx585_hdr_modes);
	} else {
		return -EINVAL;
	}
	return 0;
}

static int imx585_write_reg(struct imx585 *imx585, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(imx585->regmap, addr, value);
		if (0 == ret) {
			break;
		}
	}

	if (ret)
		dev_err(imx585->dev, "i2c write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int imx585_set_register_array(struct imx585 *imx585,
					 const struct imx585_regval *settings,
					 unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		if (settings->addr == 0xffff) {
			msleep(settings->val);
			continue;
		}
		ret = imx585_write_reg(imx585, settings->addr, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static inline int imx585_read_reg(struct imx585 *imx585, u16 addr, u8 *value)
{
	unsigned int regval;

	int i, ret;

	for ( i = 0; i < 3; ++i ) {
		ret = regmap_read(imx585->regmap, addr, &regval);
		if ( 0 == ret ) {
			break;
		}
	}

	if (ret)
		dev_err(imx585->dev, "i2c read with i2c transfer failed for addr: %x, ret %d\n", addr, ret);

	*value = regval & 0xff;
	return 0;
}

static void imx585_color_bar_mode(struct imx585 *imx585, u8 mode)
{
	switch (mode) {
		case IMX585_COLOR_BAR_MODE_TYPE1:
			break;
		case IMX585_COLOR_BAR_MODE_TYPE2:
			break;
		case IMX585_COLOR_BAR_MODE_TYPE3:
			break;
		case IMX585_COLOR_BAR_MODE_TYPE4:
			break;
		default:
			break;
	}

	dev_info(imx585->dev, "starting sensor test pattern\n");
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx585_set_fmt(struct v4l2_subdev *sd,
						  struct v4l2_subdev_state *cfg,
						  struct v4l2_subdev_format *fmt)
#else
static int imx585_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct imx585 *imx585 = to_imx585(sd);
	const struct imx585_mode *mode;
	struct v4l2_mbus_framefmt *format = NULL;
	s64 h_blank, vblank_def;
	u64 pixel_rate = 0;
	u32 lane_num = imx585->bus_cfg.bus.mipi_csi2.num_data_lanes;

	mutex_lock(&imx585->mutex);

	{
		const struct imx585_mode *modes;
		unsigned int num_modes;

		if (imx585_modes_from_img_mode(imx585->img_mode, &modes, &num_modes)) {
			dev_err(imx585->dev, "Invalid image mode: %u\n", imx585->img_mode);
			mutex_unlock(&imx585->mutex);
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
		const struct imx585_mode *prev_mode = imx585->cur_mode;

		format = &imx585->current_format;
		imx585->cur_mode = mode;
		if (prev_mode != mode) {
			s64 exposure_max;

			/* HDR: (SHR1 << 16) | SHR0, need s32-wide max; SDR: VTS limit */
			if (imx585->img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
			    imx585->img_mode == SENSOR_IMAGE_HDR_LINE_INFO)
				exposure_max = 0x7fffffff;
			else
				exposure_max = (s64)mode->vts_def - 8;

			__v4l2_ctrl_modify_range(imx585->exposure, IMX585_EXPOSURE_MIN,
						 exposure_max, IMX585_EXPOSURE_STEP,
						 mode->exp_def);
			__v4l2_ctrl_s_ctrl(imx585->exposure, mode->exp_def);
		}
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(imx585->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(imx585->vblank, vblank_def,
					 IMX585_VTS_MAX - mode->height,
					 1, vblank_def);
		__v4l2_ctrl_s_ctrl(imx585->vblank, vblank_def);
		pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;
		__v4l2_ctrl_s_ctrl_int64(imx585->pixel_rate,
					 pixel_rate);
		__v4l2_ctrl_s_ctrl(imx585->link_freq,
				   mode->mipi_freq_idx);
		__v4l2_ctrl_s_ctrl(imx585->data_lanes, imx585->nlanes);
		dev_info(imx585->dev,
			 "which=%u img_mode=%u %ux%u exp_def=0x%x mipi_freq_idx=%d\n",
			 fmt->which, imx585->img_mode,
			 mode->width, mode->height, mode->exp_def, mode->mipi_freq_idx);
	}
	*format = fmt->format;
	mutex_unlock(&imx585->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx585_get_fmt(struct v4l2_subdev *sd,
						  struct v4l2_subdev_state *cfg,
						  struct v4l2_subdev_format *fmt)
#else
static int imx585_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct imx585 *imx585 = to_imx585(sd);

	struct v4l2_mbus_framefmt *framefmt;
	mutex_lock(&imx585->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		framefmt = &cfg->pads[fmt->pad].format;
#else
		framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
	} else {
		framefmt = &imx585->current_format;
	}
	fmt->format = *framefmt;
	mutex_unlock(&imx585->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx585_enum_mbus_code(struct v4l2_subdev *sd,
								 struct v4l2_subdev_state *cfg,
								 struct v4l2_subdev_mbus_code_enum *code)
#else
static int imx585_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	struct imx585 *imx585 = to_imx585(sd);

	if (code->index != 0)
		return -EINVAL;
	code->code = imx585->cur_mode->bus_fmt;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx585_enum_frame_sizes(struct v4l2_subdev *sd,
								  struct v4l2_subdev_state *cfg,
								  struct v4l2_subdev_frame_size_enum *fse)
#else
static int imx585_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config  *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	struct imx585 *imx585 = to_imx585(sd);
	const struct imx585_mode *modes;
	unsigned int num_modes;

	if (imx585_modes_from_img_mode(imx585->img_mode, &modes, &num_modes))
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
static int imx585_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct imx585 *imx585 = to_imx585(sd);
	const struct imx585_mode *mode = imx585->cur_mode;

	fi->interval = mode->max_fps;

	return 0;
}
#endif

static int imx585_set_gain(struct imx585 *imx585, u32 value);
static int imx585_set_exposure(struct imx585 *imx585, u32 value);

static int imx585_start_stream(struct imx585 *imx585)
{
	int ret = 0;
	u8 wdmode = 0, vcmode = 0, shr0_l = 0, shr0_h = 0, shr1_l = 0, shr1_h = 0;

	ret = imx585_set_register_array(imx585, imx585->cur_mode->reg_list, imx585->cur_mode->data_size);
	if (ret < 0) {
		dev_err(imx585->dev, "could not set initial setting\n");
		return ret;
	}

	/* Apply controls cached while the sensor was powered down. */
	ret = imx585_set_gain(imx585, imx585->anal_gain->cur.val);
	if (ret)
		return ret;

	ret = imx585_set_exposure(imx585, imx585->exposure->cur.val);
	if (ret)
		return ret;

	if (imx585->color_bar_mode != IMX585_COLOR_BAR_MODE_NONE) {
		imx585_color_bar_mode(imx585, imx585->color_bar_mode);
	}

	ret = imx585_write_reg(imx585, IMX585_REG_CTRL_MODE, IMX585_MODE_SW_OPERATING);
	if (ret)
		return ret;

	ret = imx585_write_reg(imx585, IMX585_REG_STREAMING_CTRL_MODE, IMX585_MODE_STREAMING);
	if (ret)
		return ret;

	return 0;
}

static int imx585_stop_stream(struct imx585 *imx585)
{
	int ret;

	ret = imx585_write_reg(imx585, IMX585_REG_CTRL_MODE, IMX585_MODE_SW_STANDBY);
	if (ret)
		return ret;

	return imx585_write_reg(imx585, IMX585_REG_STREAMING_CTRL_MODE,
				IMX585_MODE_STREAMING_DISABLE);
}

static int imx585_s_stream(struct v4l2_subdev *sd, int on)
{
	struct imx585 *imx585 = to_imx585(sd);
	int ret = 0;

	mutex_lock(&imx585->mutex);
	on = !!on;
	if (on == imx585->streaming)
		goto unlock_and_return;

	if (on) {
		ret = pm_runtime_get_sync(imx585->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(imx585->dev);
			goto unlock_and_return;
		}

		ret = imx585_start_stream(imx585);
		if (ret) {
			dev_err(imx585->dev, "start stream failed\n");
			pm_runtime_put(imx585->dev);
			goto unlock_and_return;
		}

		dev_info(imx585->dev, "stream on\n");
	} else {
		imx585_stop_stream(imx585);
		pm_runtime_put(imx585->dev);

		dev_info(imx585->dev, "stream off\n");
	}

	imx585->streaming = on;

unlock_and_return:
	mutex_unlock(&imx585->mutex);

	return ret;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 imx585_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, IMX585_XVCLK_FREQ / 1000 / 1000);
}

int imx585_power_on(struct imx585 *imx585)
{
	int ret = 0;
	u32 delay_us;

	if (!IS_ERR_OR_NULL(imx585->rst_gpio)) {
		gpiod_set_value_cansleep(imx585->rst_gpio, 1);
		dev_err(imx585->dev, "reset gpio high\n");
	} else {
		dev_err(imx585->dev, "invalid reset gpio\n");
	}
	if (!IS_ERR_OR_NULL(imx585->pwdn_gpio)) {
		gpiod_set_value_cansleep(imx585->pwdn_gpio, 1);
		dev_err(imx585->dev, "pwdn gpio high\n");
	} else {
		dev_err(imx585->dev, "invalid pwdn gpio\n");
	}
	usleep_range(5000, 5500);

	imx585->xclk = devm_clk_get(imx585->dev, "xclk");
	if (IS_ERR_OR_NULL(imx585->xclk)) {
		dev_err(imx585->dev, "could not get xclk\n");
		return PTR_ERR(imx585->xclk);
	}

	imx585->mclk_pll = devm_clk_get(imx585->dev, "mclk_pll");
	if (IS_ERR_OR_NULL(imx585->mclk_pll)) {
		dev_err(imx585->dev, "could not get mclk_pll\n");
		return PTR_ERR(imx585->mclk_pll);
	}

	imx585->mclk_pre = devm_clk_get(imx585->dev, "mclk_pre");
	if (IS_ERR_OR_NULL(imx585->mclk_pre)) {
		dev_err(imx585->dev, "could not get mclk_pre\n");
		return PTR_ERR(imx585->mclk_pre);
	}

	ret = clk_set_rate(imx585->mclk_pll, 2376000000);
	if (ret < 0)
		dev_err(imx585->dev, "set mclk_pll rate %ld, ret %d\n",
			2376000000L, ret);

	ret = clk_set_rate(imx585->mclk_pre, 74250000);
	if (ret < 0)
		dev_err(imx585->dev, "set mclk_pre rate %d, ret %d\n",
			74250000, ret);

	ret = clk_set_rate(imx585->xclk, IMX585_XVCLK_FREQ);
	if (ret < 0)
		dev_err(imx585->dev, "set xclk rate %d, ret %d\n",
			IMX585_XVCLK_FREQ, ret);

	ret = clk_prepare_enable(imx585->xclk);
	if (ret) {
		dev_err(imx585->dev, "failed to enable clock: %d\n", ret);
		return ret;
	}

	/* 8192 cycles prior to first SCCB transaction */
	delay_us = imx585_cal_delay(8192);
	usleep_range(delay_us, delay_us * 2);

	return ret;
}

int imx585_power_off(struct imx585 *imx585)
{
	if (!IS_ERR_OR_NULL(imx585->rst_gpio)) {
		gpiod_set_value_cansleep(imx585->rst_gpio, 0);
		dev_err(imx585->dev, "reset gpio low\n");
	} else {
		dev_err(imx585->dev, "invalid reset gpio\n");
	}
	if (!IS_ERR_OR_NULL(imx585->pwdn_gpio)) {
		gpiod_set_value_cansleep(imx585->pwdn_gpio, 0);
		dev_err(imx585->dev, "pwdn gpio low\n");
	} else {
		dev_err(imx585->dev, "invalid pwdn gpio\n");
	}
	if (!IS_ERR_OR_NULL(imx585->xclk))
		clk_disable_unprepare(imx585->xclk);

	if (!IS_ERR_OR_NULL(imx585->xclk)) {
		devm_clk_put(imx585->dev, imx585->xclk);
		imx585->xclk = NULL;
	}
	if (!IS_ERR_OR_NULL(imx585->mclk_pll)) {
		devm_clk_put(imx585->dev, imx585->mclk_pll);
		imx585->mclk_pll = NULL;
	}
	if (!IS_ERR_OR_NULL(imx585->mclk_pre)) {
		devm_clk_put(imx585->dev, imx585->mclk_pre);
		imx585->mclk_pre = NULL;
	}
	return 0;
}

static struct imx585 *imx585_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_imx585(sd);

	return dev_get_drvdata(dev);
}

static int imx585_power_resume(struct device *dev)
{
	struct imx585 *imx585 = imx585_get_from_dev(dev);

	if (!imx585)
		return -ENODEV;

	return imx585_power_on(imx585);
}

static int imx585_power_suspend(struct device *dev)
{
	struct imx585 *imx585 = imx585_get_from_dev(dev);

	if (!imx585)
		return -ENODEV;

	imx585_power_off(imx585);

	return 0;
}

static const struct dev_pm_ops imx585_pm_ops = {
	SET_RUNTIME_PM_OPS(imx585_power_suspend, imx585_power_resume, NULL)
};

static int imx585_log_status(struct v4l2_subdev *sd)
{
	struct imx585 *imx585 = to_imx585(sd);

	dev_info(imx585->dev, "log status done\n");

	return 0;
}

static int imx585_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct imx585 *imx585 = to_imx585(sd);
	struct v4l2_mbus_framefmt *try_fmt = NULL;
	const struct imx585_mode *def_mode = &imx585_sdr_modes[0];

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	try_fmt = &fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
	try_fmt = &fh->state->pads[0].try_fmt;
#else
	try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif
	mutex_lock(&imx585->mutex);
	/* Initialize try_fmt */
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = def_mode->bus_fmt;
	try_fmt->field = V4L2_FIELD_NONE;

	mutex_unlock(&imx585->mutex);
	return 0;
}

static int imx585_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct imx585 *imx585 = to_imx585(sd);

	return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx585_enum_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_interval_enum *fie)
#else
static int imx585_enum_frame_interval(struct v4l2_subdev *sd,
					   struct v4l2_subdev_pad_config  *sd_pad,
					   struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
	struct imx585 *imx585 = to_imx585(sd);
	const struct imx585_mode *modes;
	unsigned int num_modes;

	if (imx585_modes_from_img_mode(imx585->img_mode, &modes, &num_modes))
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
int imx585_get_selection(struct v4l2_subdev *sd,
						 struct v4l2_subdev_state *cfg,
						 struct v4l2_subdev_selection *sel)
#else
int imx585_get_selection(struct v4l2_subdev *sd,
						 struct v4l2_subdev_pad_config *cfg,
						 struct v4l2_subdev_selection *sel)
#endif
{
	int rtn = 0;
	struct imx585 *imx585 = to_imx585(sd);
	const struct imx585_mode *mode = imx585->cur_mode;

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
		dev_err(imx585->dev, "error support target: 0x%x\n", sel->target);
		break;
	}

	return rtn;
}


#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int imx585_entity_init_cfg(struct v4l2_subdev *subdev,
								  struct v4l2_subdev_state *cfg)
#else
static int imx585_entity_init_cfg(struct v4l2_subdev *subdev,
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

	imx585_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static const struct v4l2_subdev_internal_ops imx585_internal_ops = {
	.open = imx585_open,
	.close = imx585_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	.init_state = imx585_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops imx585_core_ops = {
	.log_status = imx585_log_status,
};

static const struct v4l2_subdev_video_ops imx585_video_ops = {
	.s_stream = imx585_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
	.g_frame_interval = imx585_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops imx585_pad_ops = {
	.enum_mbus_code = imx585_enum_mbus_code,
	.enum_frame_size = imx585_enum_frame_sizes,
	.enum_frame_interval = imx585_enum_frame_interval,
	.get_selection = imx585_get_selection,
	.get_fmt = imx585_get_fmt,
	.set_fmt = imx585_set_fmt,
};

static const struct v4l2_subdev_ops imx585_subdev_ops = {
	.core   = &imx585_core_ops,
	.video  = &imx585_video_ops,
	.pad    = &imx585_pad_ops,
};

static int imx585_clamp_vblank(struct imx585 *imx585)
{
	u8 b0, b1, b2;
	u32 vmax, vblank, min_vmax;
	int ret;

	if (!imx585->cur_mode)
		return 0;

	ret = imx585_read_reg(imx585, IMX585_REG_VTS, &b0);
	if (ret)
		return ret;
	ret = imx585_read_reg(imx585, IMX585_REG_VTS + 1, &b1);
	if (ret)
		return ret;
	ret = imx585_read_reg(imx585, IMX585_REG_VTS + 2, &b2);
	if (ret)
		return ret;

	vmax = b0 | ((u32)b1 << 8) | (((u32)b2 & 0x0f) << 16);
	vblank = (vmax > imx585->cur_mode->height) ?
		 vmax - imx585->cur_mode->height : 0;
	if (vblank >= IMX585_VBLANK_MIN)
		return 0;

	min_vmax = imx585->cur_mode->height + IMX585_VBLANK_MIN;
	ret = imx585_write_reg(imx585, IMX585_REG_VTS, min_vmax & 0xff);
	if (ret)
		return ret;
	ret = imx585_write_reg(imx585, IMX585_REG_VTS + 1, (min_vmax >> 8) & 0xff);
	if (ret)
		return ret;
	ret = imx585_write_reg(imx585, IMX585_REG_VTS + 2, (min_vmax >> 16) & 0x0f);
	if (ret)
		return ret;

	dev_info(imx585->dev, "vblank 0x%x below min 0x%x, vmax clamped to 0x%x\n",
		 vblank, IMX585_VBLANK_MIN, min_vmax);
	return 0;
}

static int imx585_set_gain(struct imx585 *imx585, u32 value)
{
	int ret;

//	dev_info(imx585->dev, "new analog gain 0x%x\n", value);

	ret = imx585_write_reg(imx585, IMX585_REG_HOLD, IMX585_HOLD_REG_APPLY);
	if (ret)
		dev_err(imx585->dev, "unable to set hold for gain\n");

	ret = imx585_write_reg(imx585, IMX585_REG_AGAIN_L, IMX585_FETCH_LSB_GAIN(value));
	if (ret)
		dev_err(imx585->dev, "unable to write LSB gain\n");

	ret = imx585_write_reg(imx585, IMX585_REG_AGAIN_L + 1, IMX585_FETCH_MSB_GAIN(value));
	if (ret)
		dev_err(imx585->dev, "unable to write MSB gain\n");

	ret = imx585_write_reg(imx585, IMX585_REG_HOLD, IMX585_HOLD_REG_RELEASE);
	if (ret)
		dev_err(imx585->dev, "unable to clear hold for gain\n");
	else
		imx585_clamp_vblank(imx585);

	return ret;
}

static int imx585_set_exposure(struct imx585 *imx585, u32 value)
{
	int ret;
	u32 shr0_reg = value & 0xFFFF;
	u32 shr1_reg = (value >> 16) & 0xFFFF;
	bool hdr = (imx585->img_mode == SENSOR_IMAGE_HDR_VC_INFO ||
		    imx585->img_mode == SENSOR_IMAGE_HDR_LINE_INFO);

	/* SHR0: hold -> write -> release */
	ret = imx585_write_reg(imx585, IMX585_REG_HOLD, IMX585_HOLD_REG_APPLY);
	if (ret)
		dev_err(imx585->dev, "unable to set hold for SHR0\n");

	ret = imx585_write_reg(imx585, IMX585_REG_EXP_L,
			       IMX585_FETCH_LSB_BYTE_EXP(shr0_reg));
	if (ret)
		dev_err(imx585->dev, "unable to write LSB exposure\n");

	ret = imx585_write_reg(imx585, IMX585_REG_EXP_L + 1,
			       IMX585_FETCH_MSB_BYTE_EXP(shr0_reg));
	if (ret)
		dev_err(imx585->dev, "unable to write MSB exposure\n");

	ret = imx585_write_reg(imx585, IMX585_REG_HOLD, IMX585_HOLD_REG_RELEASE);
	if (ret)
		dev_err(imx585->dev, "unable to clear hold for SHR0\n");

	if (hdr) {
		/* SHR1: hold again -> write -> release */
		ret = imx585_write_reg(imx585, IMX585_REG_HOLD,
				       IMX585_HOLD_REG_APPLY);
		if (ret)
			dev_err(imx585->dev, "unable to set hold for SHR1\n");

		ret = imx585_write_reg(imx585, IMX585_REG_EXP_SHR1,
				       IMX585_FETCH_LSB_BYTE_EXP(shr1_reg));
		if (ret)
			dev_err(imx585->dev, "unable to write LSB exposure SHR1\n");

		ret = imx585_write_reg(imx585, IMX585_REG_EXP_SHR1 + 1,
				       IMX585_FETCH_MSB_BYTE_EXP(shr1_reg));
		if (ret)
			dev_err(imx585->dev, "unable to write MSB exposure SHR1\n");

		ret = imx585_write_reg(imx585, IMX585_REG_HOLD,
				       IMX585_HOLD_REG_RELEASE);
		if (ret)
			dev_err(imx585->dev, "unable to clear hold for SHR1\n");
	}

	if (!ret)
		imx585_clamp_vblank(imx585);
	return ret;
}

static int imx585_parse_mclk(struct imx585 *imx585)
{
	(void)imx585;
	return 0;
}

static int imx585_parse_power(struct imx585 *imx585)
{
	dev_err(imx585->dev, "imx585_parse_power");

	imx585->pwdn_gpio = devm_gpiod_get_optional(imx585->dev, "pwdn", GPIOD_OUT_LOW);
	imx585->rst_gpio = devm_gpiod_get_optional(imx585->dev, "reset", GPIOD_OUT_LOW);

	return 0;
}

static int imx585_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx585 *imx585 =
		container_of(ctrl->handler, struct imx585, ctrl_handler);
	bool hw_ctrl = ctrl->id == V4L2_CID_GAIN ||
		       ctrl->id == V4L2_CID_EXPOSURE;
	int ret = 0;

	/* Software mode controls must remain usable while powered down. */
	if (hw_ctrl) {
		ret = pm_runtime_get_if_in_use(imx585->dev);
		if (ret <= 0)
			return ret;
	}

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = imx585_set_gain(imx585, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = imx585_set_exposure(imx585, ctrl->val);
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
			imx585->img_mode = (enum sensor_image_mode)ctrl->val;
			dev_info(imx585->dev, "image_mode %u\n", imx585->img_mode);
		}
		break;
	case V4L2_CID_SENSOR_COLOR_BAR_MODE:
		imx585->color_bar_mode = ctrl->val;
		break;
	case V4L2_CID_AML_MODE:
		break;
	default:
		dev_err(imx585->dev, "error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	if (hw_ctrl)
		pm_runtime_put(imx585->dev);

	return ret;

}


static const struct v4l2_ctrl_ops imx585_ctrl_ops = {
	.s_ctrl = imx585_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &imx585_ctrl_ops,
	.id = V4L2_CID_AML_CSI_LANES,
	.name = "sensor lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = 4,
};

static const struct v4l2_ctrl_config imx585_image_mode_cfg = {
	.ops = &imx585_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "IMX585 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config imx585_color_bar_mode_cfg = {
	.ops = &imx585_ctrl_ops,
	.id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
	.name = "IMX585 color bar mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = IMX585_COLOR_BAR_MODE_NONE,
	.max = IMX585_COLOR_BAR_MODE_TYPE4,
	.step = 1,
	.def = IMX585_COLOR_BAR_MODE_NONE,
};

static int imx585_initialize_controls(struct imx585 *imx585)
{
	const struct imx585_mode *mode;
	struct v4l2_ctrl_handler *handler;
	s64 exposure_max, vblank_def;
	u32 h_blank;
	int ret;
	u64 dst_pixel_rate = 0;
	u32 lane_num = imx585->bus_cfg.bus.mipi_csi2.num_data_lanes;

	handler = &imx585->ctrl_handler;
	mode = imx585->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 9);
	if (ret)
		return ret;
	handler->lock = &imx585->mutex;

	imx585->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
			V4L2_CID_LINK_FREQ,
			ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

	dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] / mode->bpp * 2 * lane_num;

	imx585->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
			V4L2_CID_PIXEL_RATE,
			0, PIXEL_RATE_WITH_1440M,
			1, dst_pixel_rate);

	__v4l2_ctrl_s_ctrl(imx585->link_freq,
			   mode->mipi_freq_idx);

	h_blank = mode->hts_def - mode->width;
	imx585->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
				h_blank, h_blank, 1, h_blank);

	if (imx585->hblank)
		imx585->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	imx585->vblank = v4l2_ctrl_new_std(handler, &imx585_ctrl_ops,
				V4L2_CID_VBLANK, vblank_def,
				IMX585_VTS_MAX - mode->height,
				1, vblank_def);

	/* Default SDR range; HDR widens to 0x7fffffff in set_fmt. */
	exposure_max = mode->vts_def - 8;

	imx585->exposure = v4l2_ctrl_new_std(handler, &imx585_ctrl_ops,
				V4L2_CID_EXPOSURE, IMX585_EXPOSURE_MIN,
				exposure_max, IMX585_EXPOSURE_STEP,
				mode->exp_def);

	imx585->anal_gain = v4l2_ctrl_new_std(handler, &imx585_ctrl_ops,
				V4L2_CID_GAIN, IMX585_GAIN_MIN,
				IMX585_GAIN_MAX, IMX585_GAIN_STEP,
				IMX585_GAIN_DEFAULT);

	imx585->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
	if (imx585->data_lanes)
		imx585->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_custom(handler, &imx585_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(handler, &imx585_color_bar_mode_cfg, NULL);

	if (handler->error) {
		ret = handler->error;
		dev_err(imx585->dev,
			"failed to init controls(%d)\n", ret);
		goto err_free_handler;
	}

	imx585->subdev.ctrl_handler = handler;

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(handler);

	return ret;
}

int imx585_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_write_a16d8(client, IMX585_SLAVE_ID, IMX585_REG_CTRL_MODE,
			      IMX585_MODE_SW_OPERATING);
	if (ret) {
		dev_err(&client->dev, "failed to clear standby before id check\n");
		return ret;
	}
	usleep_range(30000, 31000);

	ret = i2c_read_a16d8(client, IMX585_SLAVE_ID, IMX585_REG_CHIP_ID_H, &val);
	id |= (val << 8);
	val = 0;
	ret = i2c_read_a16d8(client, IMX585_SLAVE_ID, IMX585_REG_CHIP_ID_L, &val);
	id |= val;

	if (id != CHIP_ID) {
		dev_err(&client->dev, "unexpected 0x%04x sensor id(0x%04x), ret(%d)\n", CHIP_ID, id, ret);
		return -ENODEV;
	}

	ret = i2c_write_a16d8(client, IMX585_SLAVE_ID, IMX585_REG_CTRL_MODE,
			      IMX585_MODE_SW_STANDBY);
	if (ret) {
		dev_err(&client->dev, "failed to set standby after id check\n");
		return ret;
	}

	dev_err(&client->dev, "detected 0x%04x sensor\n", CHIP_ID);

	return 0;
}

int imx585_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct imx585 *imx585;
	struct v4l2_subdev *sd;
	int ret;

	imx585 = devm_kzalloc(dev, sizeof(*imx585), GFP_KERNEL);
	if (!imx585)
		return -ENOMEM;

	imx585->client = client;
	dev_set_drvdata(dev, imx585);
	imx585->client->addr = IMX585_SLAVE_ID;
	imx585->sdrv = sdrv;
	imx585->dev = dev;
	imx585->regmap = devm_regmap_init_i2c(client, &imx585_regmap_config);
	if (IS_ERR(imx585->regmap)) {
		dev_err(imx585->dev, "unable to initialize regmap \n");
		return -ENODEV;
	}

	imx585->img_mode = SENSOR_IMAGE_SDR;
	imx585->cur_mode = &imx585_sdr_modes[0];
	imx585->nlanes = 4;

	mutex_init(&imx585->mutex);

	sd = &imx585->subdev;
	v4l2_i2c_subdev_init(sd, client, &imx585_subdev_ops);
	ret = imx585_initialize_controls(imx585);
	if (ret)
		goto err_destroy_mutex;

	ret = imx585_parse_mclk(imx585);
	if (ret) {
		dev_err(imx585->dev, "failed to parse mclk\n");
		goto err_free_handler;
	}

	ret = imx585_parse_power(imx585);
	if (ret) {
		dev_err(imx585->dev, "failed to parse power\n");
		goto err_free_handler;
	}

	ret = imx585_power_on(imx585);
	if (ret) {
		dev_err(imx585->dev, "power on failed for chip id: %d\n", ret);
		imx585_power_off(imx585);
		goto err_free_handler;
	}

	ret = imx585_sensor_id(client);
	imx585_power_off(imx585);

	if (ret) {
		dev_err(imx585->dev, "chip id check failed: %d\n", ret);
		goto err_free_handler;
	}

	/* Initialize subdev */
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->dev = imx585->dev;
	sd->internal_ops = &imx585_internal_ops;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	imx585->pad.flags = MEDIA_PAD_FL_SOURCE;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ret = media_entity_pads_init(&sd->entity, 1, &imx585->pad);
	if (ret < 0)
		goto err_free_handler;

	ret = v4l2_async_register_subdev(sd);
	if (ret) {
		dev_err(dev, "v4l2 async register subdev failed\n");
		goto err_clean_entity;
	}

	imx585->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = imx585->regmap,
			.lock = &imx585->mutex,
			.name_prefix = "imx585",
		});

	pm_runtime_enable(dev);

	dev_info(imx585->dev, "probe done\n");

	return 0;

err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_free_handler:
	v4l2_ctrl_handler_free(&imx585->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&imx585->mutex);

	return ret;
}

int imx585_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx585 *imx585 = to_imx585(sd);

	aml_sensor_debugfs_remove(imx585->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&imx585->ctrl_handler);

	mutex_destroy(&imx585->mutex);

	pm_runtime_disable(imx585->dev);

	return 0;
}

static int imx585_probe(struct i2c_client *client)
{
	return imx585_init(client, NULL);
}

static void imx585_remove(struct i2c_client *client)
{
	imx585_deinit(client);
}

static const struct of_device_id imx585_of_match[] = {
	{ .compatible = "sony,imx585" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, imx585_of_match);

static struct i2c_driver imx585_i2c_driver = {
	.probe  = imx585_probe,
	.remove = imx585_remove,
	.driver = {
		.name  = "imx585",
		.pm = &imx585_pm_ops,
		.of_match_table = of_match_ptr(imx585_of_match),
	},
};

module_i2c_driver(imx585_i2c_driver);

MODULE_DESCRIPTION("iMX585 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");
