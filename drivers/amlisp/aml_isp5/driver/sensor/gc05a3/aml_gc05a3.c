// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore gc05a3 Camera Sensor Driver
 *
 * Copyright (C) 2021 Intel Corporation
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/align.h>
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

#include "aml_gc05a3.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

static u32 gc05a3_mode_idx_from_img_mode(enum sensor_image_mode img_mode)
{
	switch (img_mode) {
	case SENSOR_IMAGE_HDR_VC_INFO:
	case SENSOR_IMAGE_HDR_LINE_INFO:
	case SENSOR_IMAGE_1C_MAX:
	case SENSOR_IMAGE_HCG:
	case SENSOR_IMAGE_FULL:
	case SENSOR_IMAGE_SDR:
	default:
		return GC05A3_MODE_SCG_30FPS;
	}
}

static void gc05a3_apply_img_mode(struct gc05a3 *gc05a3)
{
	u32 idx = gc05a3_mode_idx_from_img_mode(gc05a3->img_mode);

	if (idx >= gc05a3->cfg_num)
		idx = GC05A3_MODE_SCG_30FPS;
	gc05a3->img_mode_idx = idx;
}

static const struct gc05a3_mode supported_modes_dphy[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SGRBG10_1X10,
		.width = 2592,
		.height = 1944,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		.hts_def = 0x06e8,
		.vts_def = 0x07f0,
		.exp_def = 0x0732,
		.mipi_freq_idx = 0,
		.bpp = 10,
		.reg_list = gc05a3_scg_10bit_2592x1944_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(gc05a3_scg_10bit_2592x1944_30fps_dphy_regs),
	},
};

static const s64 link_freq_items[] = {
	MIPI_FREQ_864M / 2,
};

static int gc05a3_write_reg(struct gc05a3 *gc05a3, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(gc05a3->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(gc05a3->dev, "i2c write failed for addr: %x, ret %d\n",
			addr, ret);

	return ret;
}

static int gc05a3_set_register_array(struct gc05a3 *gc05a3,
				     const struct gc05a3_regval *settings,
				     unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		if (settings->addr == REG_NULL) {
			msleep(settings->val);
			continue;
		}
		ret = gc05a3_write_reg(gc05a3, settings->addr, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static inline int gc05a3_read_reg(struct gc05a3 *gc05a3, u16 addr, u8 *value)
{
	unsigned int regval;
	int i, ret;

	for (i = 0; i < 3; ++i) {
		ret = regmap_read(gc05a3->regmap, addr, &regval);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(gc05a3->dev, "i2c read failed for addr: %x, ret %d\n",
			addr, ret);

	*value = regval & 0xff;
	return ret;
}

static void gc05a3_color_bar_mode(struct gc05a3 *gc05a3, u8 mode)
{
	switch (mode) {
	case GC05A3_COLOR_BAR_MODE_TYPE1:
	case GC05A3_COLOR_BAR_MODE_TYPE2:
	case GC05A3_COLOR_BAR_MODE_TYPE3:
	case GC05A3_COLOR_BAR_MODE_TYPE4:
	default:
		break;
	}

	dev_info(gc05a3->dev, "starting sensor test pattern\n");
}

static int gc05a3_get_reso_dist(const struct gc05a3_mode *mode,
				struct v4l2_mbus_framefmt *framefmt)
{
	return abs(mode->width - framefmt->width) +
	       abs(mode->height - framefmt->height);
}

static const struct gc05a3_mode *
gc05a3_find_best_fit(struct gc05a3 *gc05a3, struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *framefmt = &fmt->format;
	int dist;
	int cur_best_fit = 0;
	int cur_best_fit_dist = -1;
	unsigned int i;

	if (gc05a3->img_mode_idx < gc05a3->cfg_num) {
		const struct gc05a3_mode *want =
			&gc05a3->support_modes[gc05a3->img_mode_idx];

		dev_info(gc05a3->dev,
			 "find_best_fit: prefer img_mode_idx=%u want=%ux%u code=0x%x req=%ux%u code=0x%x\n",
			 gc05a3->img_mode_idx, want->width, want->height,
			 want->bus_fmt, framefmt->width, framefmt->height,
			 framefmt->code);
		if (want->bus_fmt == framefmt->code &&
		    gc05a3_get_reso_dist(want, framefmt) == 0) {
			dev_info(gc05a3->dev,
				 "find_best_fit: matched preferred mode idx=%u\n",
				 gc05a3->img_mode_idx);
			return want;
		}
	}

	for (i = 0; i < gc05a3->cfg_num; i++) {
		dist = gc05a3_get_reso_dist(&gc05a3->support_modes[i], framefmt);
		if ((cur_best_fit_dist == -1 || dist < cur_best_fit_dist) &&
		    (gc05a3->support_modes[i].bus_fmt == framefmt->code)) {
			cur_best_fit_dist = dist;
			cur_best_fit = i;
		}
	}

	return &gc05a3->support_modes[cur_best_fit];
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc05a3_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int gc05a3_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);
	const struct gc05a3_mode *mode;
	struct v4l2_mbus_framefmt *format = NULL;
	s64 h_blank, vblank_def;
	u64 pixel_rate;
	u32 lane_num = gc05a3->nlanes ? gc05a3->nlanes : GC05A3_LANES;

	mutex_lock(&gc05a3->mutex);

	mode = gc05a3_find_best_fit(gc05a3, fmt);
	fmt->format.code = mode->bus_fmt;
	/* Keep width if 64-aligned, otherwise round down to 64. */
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
		const struct gc05a3_mode *prev_mode = gc05a3->cur_mode;

		format = &gc05a3->current_format;
		gc05a3->cur_mode = mode;
		if (prev_mode != mode) {
			s64 exposure_max = min_t(s64, mode->vts_def,
						 GC05A3_EXPOSURE_MAX);

			__v4l2_ctrl_modify_range(gc05a3->exposure,
						 GC05A3_EXPOSURE_MIN,
						 exposure_max,
						 GC05A3_EXPOSURE_STEP,
						 mode->exp_def);
			__v4l2_ctrl_s_ctrl(gc05a3->exposure, mode->exp_def);
		}
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(gc05a3->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(gc05a3->vblank, vblank_def,
					 GC05A3_VTS_MAX - mode->height,
					 1, vblank_def);
		__v4l2_ctrl_s_ctrl(gc05a3->vblank, vblank_def);
		pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] /
			     mode->bpp * 2 * lane_num;
		__v4l2_ctrl_s_ctrl_int64(gc05a3->pixel_rate, pixel_rate);
		__v4l2_ctrl_s_ctrl(gc05a3->link_freq, mode->mipi_freq_idx);
		if (gc05a3->data_lanes)
			__v4l2_ctrl_s_ctrl(gc05a3->data_lanes, gc05a3->nlanes);
	}
	*format = fmt->format;

	mutex_unlock(&gc05a3->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc05a3_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int gc05a3_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);
	struct v4l2_mbus_framefmt *framefmt;

	mutex_lock(&gc05a3->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		framefmt = &cfg->pads[fmt->pad].format;
#else
		framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
	} else {
		framefmt = &gc05a3->current_format;
	}
	fmt->format = *framefmt;
	mutex_unlock(&gc05a3->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc05a3_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#else
static int gc05a3_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	if (code->index != 0)
		return -EINVAL;
	code->code = gc05a3->cur_mode->bus_fmt;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc05a3_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#else
static int gc05a3_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	if (fse->index >= gc05a3->cfg_num)
		return -EINVAL;
	if (fse->code != gc05a3->support_modes[fse->index].bus_fmt)
		return -EINVAL;

	fse->min_width = gc05a3->support_modes[fse->index].width;
	fse->max_width = gc05a3->support_modes[fse->index].width;
	fse->min_height = gc05a3->support_modes[fse->index].height;
	fse->max_height = gc05a3->support_modes[fse->index].height;

	return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int gc05a3_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	fi->interval = gc05a3->cur_mode->max_fps;

	return 0;
}
#endif

static int gc05a3_start_stream(struct gc05a3 *gc05a3)
{
	int ret;

	ret = gc05a3_set_register_array(gc05a3, gc05a3->cur_mode->reg_list,
					gc05a3->cur_mode->data_size);
	if (ret < 0) {
		dev_err(gc05a3->dev, "could not set initial setting\n");
		return ret;
	}

	if (gc05a3->color_bar_mode != GC05A3_COLOR_BAR_MODE_NONE)
		gc05a3_color_bar_mode(gc05a3, gc05a3->color_bar_mode);

	return gc05a3_write_reg(gc05a3, GC05A3_REG_CTRL_MODE,
				GC05A3_MODE_STREAMING);
}

static int gc05a3_stop_stream(struct gc05a3 *gc05a3)
{
	return gc05a3_write_reg(gc05a3, GC05A3_REG_CTRL_MODE,
				GC05A3_MODE_SW_STANDBY);
}

static int gc05a3_s_stream(struct v4l2_subdev *sd, int on)
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);
	int ret = 0;

	mutex_lock(&gc05a3->mutex);
	on = !!on;
	if (on == gc05a3->streaming)
		goto unlock_and_return;

	if (on) {
		ret = gc05a3_start_stream(gc05a3);
		if (ret)
			goto unlock_and_return;
	} else {
		gc05a3_stop_stream(gc05a3);
	}

	gc05a3->streaming = on;

unlock_and_return:
	mutex_unlock(&gc05a3->mutex);
	return ret;
}

static int gc05a3_clamp_vblank(struct gc05a3 *gc05a3)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!gc05a3->cur_mode)
		return 0;

	ret = gc05a3_read_reg(gc05a3, GC05A3_REG_VTS, &msb);
	if (ret)
		return ret;
	ret = gc05a3_read_reg(gc05a3, GC05A3_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > gc05a3->cur_mode->height) ?
		 vts - gc05a3->cur_mode->height : 0;
	if (vblank >= GC05A3_VBLANK_MIN)
		return 0;

	min_vts = gc05a3->cur_mode->height + GC05A3_VBLANK_MIN;
	ret = gc05a3_write_reg(gc05a3, GC05A3_REG_VTS, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = gc05a3_write_reg(gc05a3, GC05A3_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(gc05a3->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, GC05A3_VBLANK_MIN, min_vts);
	return 0;
}

static int gc05a3_set_gain(struct gc05a3 *gc05a3, u32 value)
{
	int ret;

	ret = gc05a3_write_reg(gc05a3, GC05A3_REG_AGAIN_H,
			       GC05A3_FETCH_MSB_GAIN(value));
	if (ret)
		return ret;

	ret = gc05a3_write_reg(gc05a3, GC05A3_REG_AGAIN_L,
			       GC05A3_FETCH_LSB_GAIN(value));
	if (!ret)
		gc05a3_clamp_vblank(gc05a3);
	return ret;
}

static int gc05a3_set_exposure(struct gc05a3 *gc05a3, u32 value)
{
	int ret;

	ret = gc05a3_write_reg(gc05a3, GC05A3_REG_EXP_H,
			       GC05A3_FETCH_MSB_BYTE_EXP(value));
	if (ret)
		return ret;

	ret = gc05a3_write_reg(gc05a3, GC05A3_REG_EXP_L,
			       GC05A3_FETCH_LSB_BYTE_EXP(value));
	if (!ret)
		gc05a3_clamp_vblank(gc05a3);
	return ret;
}

static int gc05a3_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc05a3 *gc05a3 =
		container_of(ctrl->handler, struct gc05a3, ctrl_handler);

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		return gc05a3_set_gain(gc05a3, ctrl->val);
	case V4L2_CID_EXPOSURE:
		return gc05a3_set_exposure(gc05a3, ctrl->val);
	case V4L2_CID_SENSOR_DATA_LANES:
	case V4L2_CID_HBLANK:
	case V4L2_CID_VBLANK:
	case V4L2_CID_AML_MODE:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		if (ctrl->val < 0 ||
		    (unsigned int)ctrl->val >= SENSOR_IMAGE_MODE_MAX)
			return -EINVAL;
		gc05a3->img_mode = (enum sensor_image_mode)ctrl->val;
		gc05a3_apply_img_mode(gc05a3);
		break;
	case V4L2_CID_SENSOR_COLOR_BAR_MODE:
		gc05a3->color_bar_mode = ctrl->val;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const struct v4l2_ctrl_ops gc05a3_ctrl_ops = {
	.s_ctrl = gc05a3_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &gc05a3_ctrl_ops,
	.id = V4L2_CID_SENSOR_DATA_LANES,
	.name = "sensor data lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = GC05A3_LANES,
};

static const struct v4l2_ctrl_config gc05a3_image_mode_cfg = {
	.ops = &gc05a3_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "GC05A3 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config gc05a3_color_bar_mode_cfg = {
	.ops = &gc05a3_ctrl_ops,
	.id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
	.name = "GC05A3 color bar mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = GC05A3_COLOR_BAR_MODE_NONE,
	.max = GC05A3_COLOR_BAR_MODE_TYPE4,
	.step = 1,
	.def = GC05A3_COLOR_BAR_MODE_NONE,
};

static int gc05a3_initialize_controls(struct gc05a3 *gc05a3)
{
	const struct gc05a3_mode *mode;
	struct v4l2_ctrl_handler *handler;
	s64 vblank_def;
	u32 h_blank;
	u64 dst_pixel_rate;
	u32 lane_num = gc05a3->nlanes ? gc05a3->nlanes : GC05A3_LANES;
	int ret;

	handler = &gc05a3->ctrl_handler;
	mode = gc05a3->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 9);
	if (ret)
		return ret;
	handler->lock = &gc05a3->mutex;

	gc05a3->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
			V4L2_CID_LINK_FREQ,
			ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

	dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] /
			 mode->bpp * 2 * lane_num;

	gc05a3->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
			V4L2_CID_PIXEL_RATE,
			0, PIXEL_RATE_WITH_864M,
			1, dst_pixel_rate);

	__v4l2_ctrl_s_ctrl(gc05a3->link_freq, mode->mipi_freq_idx);

	h_blank = mode->hts_def - mode->width;
	gc05a3->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
			h_blank, h_blank, 1, h_blank);
	if (gc05a3->hblank)
		gc05a3->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	gc05a3->vblank = v4l2_ctrl_new_std(handler, &gc05a3_ctrl_ops,
			V4L2_CID_VBLANK, vblank_def,
			GC05A3_VTS_MAX - mode->height,
			1, vblank_def);

	gc05a3->exposure = v4l2_ctrl_new_std(handler, &gc05a3_ctrl_ops,
			V4L2_CID_EXPOSURE, GC05A3_EXPOSURE_MIN,
			GC05A3_EXPOSURE_MAX, GC05A3_EXPOSURE_STEP,
			mode->exp_def);

	gc05a3->anal_gain = v4l2_ctrl_new_std(handler, &gc05a3_ctrl_ops,
			V4L2_CID_GAIN, GC05A3_GAIN_MIN,
			GC05A3_GAIN_MAX, GC05A3_GAIN_STEP,
			GC05A3_GAIN_DEFAULT);

	gc05a3->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
	if (gc05a3->data_lanes) {
		gc05a3->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;
		__v4l2_ctrl_s_ctrl(gc05a3->data_lanes, lane_num);
	}

	v4l2_ctrl_new_custom(handler, &gc05a3_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(handler, &gc05a3_color_bar_mode_cfg, NULL);

	if (handler->error) {
		ret = handler->error;
		v4l2_ctrl_handler_free(handler);
		return ret;
	}

	gc05a3->subdev.ctrl_handler = handler;

	return 0;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 gc05a3_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, GC05A3_XVCLK_FREQ / 1000 / 1000);
}

int gc05a3_power_on(struct gc05a3 *gc05a3)
{
	int ret;
	u32 delay_us;

	if (!IS_ERR_OR_NULL(gc05a3->rst_gpio))
		gpiod_set_value_cansleep(gc05a3->rst_gpio, 1);

	gc05a3->xclk = devm_clk_get(gc05a3->dev, "xclk");
	if (IS_ERR_OR_NULL(gc05a3->xclk)) {
		dev_err(gc05a3->dev, "could not get xclk\n");
		return PTR_ERR(gc05a3->xclk);
	}

	ret = clk_set_rate(gc05a3->xclk, GC05A3_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(gc05a3->dev, "set xclk rate failed: %d\n", ret);
		return ret;
	}

	ret = clk_prepare_enable(gc05a3->xclk);
	if (ret) {
		dev_err(gc05a3->dev, "failed to enable clock: %d\n", ret);
		return ret;
	}

	usleep_range(50, 100);

	if (!IS_ERR_OR_NULL(gc05a3->pwdn_gpio))
		gpiod_set_value_cansleep(gc05a3->pwdn_gpio, 1);

	delay_us = gc05a3_cal_delay(1500);
	usleep_range(delay_us, delay_us * 2);

	dev_info(gc05a3->dev, "gc05a3 power on done\n");

	return 0;
}

int gc05a3_power_off(struct gc05a3 *gc05a3)
{
	if (!IS_ERR_OR_NULL(gc05a3->rst_gpio))
		gpiod_set_value_cansleep(gc05a3->rst_gpio, 0);

	if (!IS_ERR_OR_NULL(gc05a3->pwdn_gpio))
		gpiod_set_value_cansleep(gc05a3->pwdn_gpio, 0);

	if (!IS_ERR_OR_NULL(gc05a3->xclk)) {
		clk_disable_unprepare(gc05a3->xclk);
		devm_clk_put(gc05a3->dev, gc05a3->xclk);
		gc05a3->xclk = NULL;
	}

	return 0;
}

static struct gc05a3 *gc05a3_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_gc05a3(sd);

	return dev_get_drvdata(dev);
}

int gc05a3_power_resume(struct device *dev)
{
	struct gc05a3 *gc05a3 = gc05a3_get_from_dev(dev);

	if (!gc05a3)
		return 0;

	return gc05a3_power_on(gc05a3);
}

int gc05a3_power_suspend(struct device *dev)
{
	struct gc05a3 *gc05a3 = gc05a3_get_from_dev(dev);

	if (!gc05a3)
		return 0;

	return gc05a3_power_off(gc05a3);
}

static int gc05a3_log_status(struct v4l2_subdev *sd)
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	dev_info(gc05a3->dev, "log status done\n");

	return 0;
}

static int gc05a3_parse_power(struct gc05a3 *gc05a3)
{
	gc05a3->pwdn_gpio = devm_gpiod_get_optional(gc05a3->dev, "pwdn",
						    GPIOD_OUT_LOW);
	gc05a3->rst_gpio = devm_gpiod_get_optional(gc05a3->dev, "reset",
						   GPIOD_OUT_LOW);

	return 0;
}

static int gc05a3_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);
	struct v4l2_mbus_framefmt *try_fmt = NULL;
	const struct gc05a3_mode *def_mode = &gc05a3->support_modes[0];

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	try_fmt = &fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
	try_fmt = &fh->state->pads[0].try_fmt;
#else
	try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif

	gc05a3_power_on(gc05a3);
	mutex_lock(&gc05a3->mutex);
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = def_mode->bus_fmt;
	try_fmt->field = V4L2_FIELD_NONE;
	mutex_unlock(&gc05a3->mutex);

	return 0;
}

static int gc05a3_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	gc05a3_stop_stream(gc05a3);
	gc05a3_power_off(gc05a3);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc05a3_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval_enum *fie)
#else
static int gc05a3_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_pad_config *sd_pad,
				      struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	if (fie->index >= gc05a3->cfg_num)
		return -EINVAL;

	fie->code = gc05a3->support_modes[fie->index].bus_fmt;
	fie->width = gc05a3->support_modes[fie->index].width;
	fie->height = gc05a3->support_modes[fie->index].height;
	fie->interval = gc05a3->support_modes[fie->index].max_fps;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int gc05a3_get_selection(struct v4l2_subdev *sd,
			 struct v4l2_subdev_state *cfg,
			 struct v4l2_subdev_selection *sel)
#else
int gc05a3_get_selection(struct v4l2_subdev *sd,
			 struct v4l2_subdev_pad_config *cfg,
			 struct v4l2_subdev_selection *sel)
#endif
{
	struct gc05a3 *gc05a3 = to_gc05a3(sd);
	struct v4l2_mbus_framefmt *format;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP:
		format = &gc05a3->current_format;
		sel->r.left = 0;
		sel->r.top = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc05a3_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_state *cfg)
#else
static int gc05a3_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_pad_config *cfg)
#endif
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.field = V4L2_FIELD_NONE,
			.code = MEDIA_BUS_FMT_SGRBG10_1X10,
			.width = 2592,
			.height = 1944,
		},
	};

	gc05a3_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static const struct v4l2_subdev_internal_ops gc05a3_internal_ops = {
	.open = gc05a3_open,
	.close = gc05a3_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	.init_state = gc05a3_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops gc05a3_core_ops = {
	.log_status = gc05a3_log_status,
};

static const struct v4l2_subdev_video_ops gc05a3_video_ops = {
	.s_stream = gc05a3_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
	.g_frame_interval = gc05a3_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops gc05a3_pad_ops = {
	.enum_mbus_code = gc05a3_enum_mbus_code,
	.enum_frame_size = gc05a3_enum_frame_sizes,
	.enum_frame_interval = gc05a3_enum_frame_interval,
	.get_selection = gc05a3_get_selection,
	.get_fmt = gc05a3_get_fmt,
	.set_fmt = gc05a3_set_fmt,
};

static const struct v4l2_subdev_ops gc05a3_subdev_ops = {
	.core = &gc05a3_core_ops,
	.video = &gc05a3_video_ops,
	.pad = &gc05a3_pad_ops,
};

int gc05a3_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_read_a16d8(client, GC05A3_SLAVE_ID, GC05A3_REG_CHIP_ID_H, &val);
	if (ret)
		return ret;
	id |= (val << 8);

	ret = i2c_read_a16d8(client, GC05A3_SLAVE_ID, GC05A3_REG_CHIP_ID_L, &val);
	if (ret)
		return ret;
	id |= val;

	if (id != CHIP_ID) {
		dev_err(&client->dev, "unexpected 0x%04x sensor id(0x%04x)\n",
			CHIP_ID, id);
		return -ENODEV;
	}

	dev_info(&client->dev, "detected 0x%04x sensor\n", CHIP_ID);

	return 0;
}

int gc05a3_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct gc05a3 *gc05a3;
	struct v4l2_subdev *sd;
	int ret;

	gc05a3 = devm_kzalloc(dev, sizeof(*gc05a3), GFP_KERNEL);
	if (!gc05a3)
		return -ENOMEM;

	gc05a3->client = client;
	gc05a3->client->addr = GC05A3_SLAVE_ID;
	gc05a3->dev = dev;
	gc05a3->sdrv = sdrv;
	dev_set_drvdata(dev, gc05a3);

	gc05a3->regmap = devm_regmap_init_i2c(client, &gc05a3_regmap_config);
	if (IS_ERR(gc05a3->regmap)) {
		dev_err(dev, "unable to initialize regmap\n");
		return PTR_ERR(gc05a3->regmap);
	}

	gc05a3->support_modes = supported_modes_dphy;
	gc05a3->cfg_num = ARRAY_SIZE(supported_modes_dphy);
	gc05a3->img_mode = SENSOR_IMAGE_SDR;
	gc05a3_apply_img_mode(gc05a3);
	gc05a3->cur_mode = &gc05a3->support_modes[gc05a3->img_mode_idx];
	/* Sensor mode is 2-lane; DT endpoint may list 4 PHY lanes for shared CSI. */
	gc05a3->nlanes = GC05A3_LANES;
	gc05a3->bus_cfg.bus_type = V4L2_MBUS_CSI2_DPHY;
	gc05a3->bus_cfg.bus.mipi_csi2.num_data_lanes = GC05A3_LANES;

	mutex_init(&gc05a3->mutex);

	sd = &gc05a3->subdev;
	v4l2_i2c_subdev_init(sd, client, &gc05a3_subdev_ops);
	ret = gc05a3_initialize_controls(gc05a3);
	if (ret)
		goto err_destroy_mutex;

	ret = gc05a3_parse_power(gc05a3);
	if (ret)
		goto err_free_handler;

	ret = gc05a3_power_on(gc05a3);
	if (ret) {
		gc05a3_power_off(gc05a3);
		goto err_free_handler;
	}

	ret = gc05a3_sensor_id(client);
	gc05a3_power_off(gc05a3);
	if (ret)
		goto err_free_handler;

	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->dev = gc05a3->dev;
	sd->internal_ops = &gc05a3_internal_ops;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	gc05a3->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, 1, &gc05a3->pad);
	if (ret < 0)
		goto err_free_handler;

	ret = v4l2_async_register_subdev(sd);
	if (ret)
		goto err_clean_entity;

	gc05a3->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg) {
			.dev = dev,
			.regmap = gc05a3->regmap,
			.lock = &gc05a3->mutex,
			.name_prefix = "gc05a3",
		});

	return 0;

err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_free_handler:
	v4l2_ctrl_handler_free(&gc05a3->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&gc05a3->mutex);
	return ret;
}

int gc05a3_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc05a3 *gc05a3 = to_gc05a3(sd);

	aml_sensor_debugfs_remove(gc05a3->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&gc05a3->ctrl_handler);
	gc05a3_power_off(gc05a3);
	mutex_destroy(&gc05a3->mutex);
	return 0;
}

static int gc05a3_probe(struct i2c_client *client)
{
	return gc05a3_init(client, NULL);
}

static void gc05a3_remove(struct i2c_client *client)
{
	gc05a3_deinit(client);
}

static const struct of_device_id gc05a3_of_match[] = {
	{ .compatible = "galaxycore,gc05a3" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gc05a3_of_match);

static struct i2c_driver gc05a3_i2c_driver = {
	.probe = gc05a3_probe,
	.remove = gc05a3_remove,
	.driver = {
		.name = GC05A3_NAME,
		.of_match_table = of_match_ptr(gc05a3_of_match),
	},
};

module_i2c_driver(gc05a3_i2c_driver);

MODULE_DESCRIPTION("GC05A3 CMOS Image Sensor Driver");
MODULE_AUTHOR("Cursor");
MODULE_LICENSE("Dual BSD/GPL");
