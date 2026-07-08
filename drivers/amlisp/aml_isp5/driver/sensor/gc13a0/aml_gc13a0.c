// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore gc13a0 Camera Sensor Driver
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

#include "aml_gc13a0.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

static u32 gc13a0_mode_idx_from_img_mode(enum sensor_image_mode img_mode)
{
	switch (img_mode) {
	case SENSOR_IMAGE_HDR_VC_INFO:
	case SENSOR_IMAGE_HDR_LINE_INFO:
	case SENSOR_IMAGE_1C_MAX:
	case SENSOR_IMAGE_HCG:
	case SENSOR_IMAGE_FULL:
	case SENSOR_IMAGE_SDR:
	default:
		return GC13A0_MODE_SCG_30FPS;
	}
}

static void gc13a0_apply_img_mode(struct gc13a0 *gc13a0)
{
	u32 idx = gc13a0_mode_idx_from_img_mode(gc13a0->img_mode);

	if (idx >= gc13a0->cfg_num)
		idx = GC13A0_MODE_SCG_30FPS;
	gc13a0->img_mode_idx = idx;
}

static const struct gc13a0_mode supported_modes_dphy[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SGRBG10_1X10,
		.width = 4208,
		.height = 3120,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		.hts_def = 0x079e,
		.vts_def = 0x0ca0,
		.exp_def = 0x0b64,
		.mipi_freq_idx = 0,
		.bpp = 10,
		.reg_list = gc13a0_scg_10bit_4208x3120_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(gc13a0_scg_10bit_4208x3120_30fps_dphy_regs),
	},
};

static const s64 link_freq_items[] = {
	MIPI_FREQ_1209M / 2,
};

static int gc13a0_write_reg(struct gc13a0 *gc13a0, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(gc13a0->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(gc13a0->dev, "i2c write failed for addr: %x, ret %d\n",
			addr, ret);

	return ret;
}

static int gc13a0_set_register_array(struct gc13a0 *gc13a0,
				     const struct gc13a0_regval *settings,
				     unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		if (settings->addr == REG_NULL) {
			msleep(settings->val);
			continue;
		}
		ret = gc13a0_write_reg(gc13a0, settings->addr, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static inline int gc13a0_read_reg(struct gc13a0 *gc13a0, u16 addr, u8 *value)
{
	unsigned int regval;
	int i, ret;

	for (i = 0; i < 3; ++i) {
		ret = regmap_read(gc13a0->regmap, addr, &regval);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(gc13a0->dev, "i2c read failed for addr: %x, ret %d\n",
			addr, ret);

	*value = regval & 0xff;
	return ret;
}

static void gc13a0_color_bar_mode(struct gc13a0 *gc13a0, u8 mode)
{
	switch (mode) {
	case GC13A0_COLOR_BAR_MODE_TYPE1:
	case GC13A0_COLOR_BAR_MODE_TYPE2:
	case GC13A0_COLOR_BAR_MODE_TYPE3:
	case GC13A0_COLOR_BAR_MODE_TYPE4:
	default:
		break;
	}

	dev_info(gc13a0->dev, "starting sensor test pattern\n");
}

static int gc13a0_get_reso_dist(const struct gc13a0_mode *mode,
				struct v4l2_mbus_framefmt *framefmt)
{
	return abs(mode->width - framefmt->width) +
	       abs(mode->height - framefmt->height);
}

static const struct gc13a0_mode *
gc13a0_find_best_fit(struct gc13a0 *gc13a0, struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *framefmt = &fmt->format;
	int dist;
	int cur_best_fit = 0;
	int cur_best_fit_dist = -1;
	unsigned int i;

	if (gc13a0->img_mode_idx < gc13a0->cfg_num) {
		const struct gc13a0_mode *want =
			&gc13a0->support_modes[gc13a0->img_mode_idx];

		if (want->bus_fmt == framefmt->code &&
		    gc13a0_get_reso_dist(want, framefmt) == 0)
			return want;
	}

	for (i = 0; i < gc13a0->cfg_num; i++) {
		dist = gc13a0_get_reso_dist(&gc13a0->support_modes[i], framefmt);
		if ((cur_best_fit_dist == -1 || dist < cur_best_fit_dist) &&
		    (gc13a0->support_modes[i].bus_fmt == framefmt->code)) {
			cur_best_fit_dist = dist;
			cur_best_fit = i;
		}
	}

	return &gc13a0->support_modes[cur_best_fit];
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc13a0_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int gc13a0_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);
	const struct gc13a0_mode *mode;
	struct v4l2_mbus_framefmt *format = NULL;
	s64 h_blank, vblank_def;
	u64 pixel_rate;
	u32 lane_num = gc13a0->nlanes ? gc13a0->nlanes : GC13A0_LANES;

	mutex_lock(&gc13a0->mutex);

	mode = gc13a0_find_best_fit(gc13a0, fmt);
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
		const struct gc13a0_mode *prev_mode = gc13a0->cur_mode;

		format = &gc13a0->current_format;
		gc13a0->cur_mode = mode;
		if (prev_mode != mode) {
			s64 exposure_max = min_t(s64, mode->vts_def,
						 GC13A0_EXPOSURE_MAX);

			__v4l2_ctrl_modify_range(gc13a0->exposure,
						 GC13A0_EXPOSURE_MIN,
						 exposure_max,
						 GC13A0_EXPOSURE_STEP,
						 mode->exp_def);
			__v4l2_ctrl_s_ctrl(gc13a0->exposure, mode->exp_def);
		}
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(gc13a0->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(gc13a0->vblank, vblank_def,
					 GC13A0_VTS_MAX - mode->height,
					 1, vblank_def);
		__v4l2_ctrl_s_ctrl(gc13a0->vblank, vblank_def);
		pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] /
			     mode->bpp * 2 * lane_num;
		__v4l2_ctrl_s_ctrl_int64(gc13a0->pixel_rate, pixel_rate);
		__v4l2_ctrl_s_ctrl(gc13a0->link_freq, mode->mipi_freq_idx);
		if (gc13a0->data_lanes)
			__v4l2_ctrl_s_ctrl(gc13a0->data_lanes, gc13a0->nlanes);
	}
	*format = fmt->format;

	mutex_unlock(&gc13a0->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc13a0_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int gc13a0_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);
	struct v4l2_mbus_framefmt *framefmt;

	mutex_lock(&gc13a0->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		framefmt = &cfg->pads[fmt->pad].format;
#else
		framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
	} else {
		framefmt = &gc13a0->current_format;
	}
	fmt->format = *framefmt;
	mutex_unlock(&gc13a0->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc13a0_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#else
static int gc13a0_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	if (code->index != 0)
		return -EINVAL;
	code->code = gc13a0->cur_mode->bus_fmt;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc13a0_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#else
static int gc13a0_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	if (fse->index >= gc13a0->cfg_num)
		return -EINVAL;
	if (fse->code != gc13a0->support_modes[fse->index].bus_fmt)
		return -EINVAL;

	fse->min_width = gc13a0->support_modes[fse->index].width;
	fse->max_width = gc13a0->support_modes[fse->index].width;
	fse->min_height = gc13a0->support_modes[fse->index].height;
	fse->max_height = gc13a0->support_modes[fse->index].height;

	return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int gc13a0_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	fi->interval = gc13a0->cur_mode->max_fps;

	return 0;
}
#endif

static int gc13a0_start_stream(struct gc13a0 *gc13a0)
{
	int ret;

	ret = gc13a0_set_register_array(gc13a0, gc13a0->cur_mode->reg_list,
					gc13a0->cur_mode->data_size);
	if (ret < 0) {
		dev_err(gc13a0->dev, "could not set initial setting\n");
		return ret;
	}

	if (gc13a0->color_bar_mode != GC13A0_COLOR_BAR_MODE_NONE)
		gc13a0_color_bar_mode(gc13a0, gc13a0->color_bar_mode);

	return gc13a0_write_reg(gc13a0, GC13A0_REG_CTRL_MODE,
				GC13A0_MODE_STREAMING);
}

static int gc13a0_stop_stream(struct gc13a0 *gc13a0)
{
	return gc13a0_write_reg(gc13a0, GC13A0_REG_CTRL_MODE,
				GC13A0_MODE_SW_STANDBY);
}

static int gc13a0_s_stream(struct v4l2_subdev *sd, int on)
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);
	int ret = 0;

	mutex_lock(&gc13a0->mutex);
	on = !!on;
	if (on == gc13a0->streaming)
		goto unlock_and_return;

	if (on) {
		ret = gc13a0_start_stream(gc13a0);
		if (ret)
			goto unlock_and_return;
	} else {
		gc13a0_stop_stream(gc13a0);
	}

	gc13a0->streaming = on;

unlock_and_return:
	mutex_unlock(&gc13a0->mutex);
	return ret;
}

static int gc13a0_clamp_vblank(struct gc13a0 *gc13a0)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!gc13a0->cur_mode)
		return 0;

	ret = gc13a0_read_reg(gc13a0, GC13A0_REG_VTS, &msb);
	if (ret)
		return ret;
	ret = gc13a0_read_reg(gc13a0, GC13A0_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > gc13a0->cur_mode->height) ?
		 vts - gc13a0->cur_mode->height : 0;
	if (vblank >= GC13A0_VBLANK_MIN)
		return 0;

	min_vts = gc13a0->cur_mode->height + GC13A0_VBLANK_MIN;
	ret = gc13a0_write_reg(gc13a0, GC13A0_REG_VTS, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = gc13a0_write_reg(gc13a0, GC13A0_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(gc13a0->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, GC13A0_VBLANK_MIN, min_vts);
	return 0;
}

static int gc13a0_set_gain(struct gc13a0 *gc13a0, u32 value)
{
	int ret;

	ret = gc13a0_write_reg(gc13a0, GC13A0_REG_AGAIN_H,
			       GC13A0_FETCH_MSB_GAIN(value));
	if (ret)
		return ret;

	ret = gc13a0_write_reg(gc13a0, GC13A0_REG_AGAIN_L,
			       GC13A0_FETCH_LSB_GAIN(value));
	if (!ret)
		gc13a0_clamp_vblank(gc13a0);
	return ret;
}

static int gc13a0_set_exposure(struct gc13a0 *gc13a0, u32 value)
{
	int ret;

	ret = gc13a0_write_reg(gc13a0, GC13A0_REG_EXP_H,
			       GC13A0_FETCH_MSB_BYTE_EXP(value));
	if (ret)
		return ret;

	ret = gc13a0_write_reg(gc13a0, GC13A0_REG_EXP_L,
			       GC13A0_FETCH_LSB_BYTE_EXP(value));
	if (!ret)
		gc13a0_clamp_vblank(gc13a0);
	return ret;
}

static int gc13a0_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc13a0 *gc13a0 =
		container_of(ctrl->handler, struct gc13a0, ctrl_handler);

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		return gc13a0_set_gain(gc13a0, ctrl->val);
	case V4L2_CID_EXPOSURE:
		return gc13a0_set_exposure(gc13a0, ctrl->val);
	case V4L2_CID_SENSOR_DATA_LANES:
	case V4L2_CID_HBLANK:
	case V4L2_CID_VBLANK:
	case V4L2_CID_AML_MODE:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		if (ctrl->val < 0 ||
		    (unsigned int)ctrl->val >= SENSOR_IMAGE_MODE_MAX)
			return -EINVAL;
		gc13a0->img_mode = (enum sensor_image_mode)ctrl->val;
		gc13a0_apply_img_mode(gc13a0);
		break;
	case V4L2_CID_SENSOR_COLOR_BAR_MODE:
		gc13a0->color_bar_mode = ctrl->val;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const struct v4l2_ctrl_ops gc13a0_ctrl_ops = {
	.s_ctrl = gc13a0_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &gc13a0_ctrl_ops,
	.id = V4L2_CID_SENSOR_DATA_LANES,
	.name = "sensor data lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = GC13A0_LANES,
};

static const struct v4l2_ctrl_config gc13a0_image_mode_cfg = {
	.ops = &gc13a0_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "GC13A0 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config gc13a0_color_bar_mode_cfg = {
	.ops = &gc13a0_ctrl_ops,
	.id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
	.name = "GC13A0 color bar mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = GC13A0_COLOR_BAR_MODE_NONE,
	.max = GC13A0_COLOR_BAR_MODE_TYPE4,
	.step = 1,
	.def = GC13A0_COLOR_BAR_MODE_NONE,
};

static int gc13a0_initialize_controls(struct gc13a0 *gc13a0)
{
	const struct gc13a0_mode *mode;
	struct v4l2_ctrl_handler *handler;
	s64 vblank_def;
	u32 h_blank;
	u64 dst_pixel_rate;
	u32 lane_num = gc13a0->nlanes ? gc13a0->nlanes : GC13A0_LANES;
	int ret;

	handler = &gc13a0->ctrl_handler;
	mode = gc13a0->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 9);
	if (ret)
		return ret;
	handler->lock = &gc13a0->mutex;

	gc13a0->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
			V4L2_CID_LINK_FREQ,
			ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

	dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] /
			 mode->bpp * 2 * lane_num;

	gc13a0->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
			V4L2_CID_PIXEL_RATE,
			0, PIXEL_RATE_WITH_1209M,
			1, dst_pixel_rate);

	__v4l2_ctrl_s_ctrl(gc13a0->link_freq, mode->mipi_freq_idx);

	h_blank = mode->hts_def - mode->width;
	gc13a0->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
			h_blank, h_blank, 1, h_blank);
	if (gc13a0->hblank)
		gc13a0->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	gc13a0->vblank = v4l2_ctrl_new_std(handler, &gc13a0_ctrl_ops,
			V4L2_CID_VBLANK, vblank_def,
			GC13A0_VTS_MAX - mode->height,
			1, vblank_def);

	gc13a0->exposure = v4l2_ctrl_new_std(handler, &gc13a0_ctrl_ops,
			V4L2_CID_EXPOSURE, GC13A0_EXPOSURE_MIN,
			GC13A0_EXPOSURE_MAX, GC13A0_EXPOSURE_STEP,
			mode->exp_def);

	gc13a0->anal_gain = v4l2_ctrl_new_std(handler, &gc13a0_ctrl_ops,
			V4L2_CID_GAIN, GC13A0_GAIN_MIN,
			GC13A0_GAIN_MAX, GC13A0_GAIN_STEP,
			GC13A0_GAIN_DEFAULT);

	gc13a0->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
	if (gc13a0->data_lanes) {
		gc13a0->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;
		__v4l2_ctrl_s_ctrl(gc13a0->data_lanes, lane_num);
	}

	v4l2_ctrl_new_custom(handler, &gc13a0_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(handler, &gc13a0_color_bar_mode_cfg, NULL);

	if (handler->error) {
		ret = handler->error;
		v4l2_ctrl_handler_free(handler);
		return ret;
	}

	gc13a0->subdev.ctrl_handler = handler;

	return 0;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 gc13a0_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, GC13A0_XVCLK_FREQ / 1000 / 1000);
}

int gc13a0_power_on(struct gc13a0 *gc13a0)
{
	int ret;
	u32 delay_us;

	if (!IS_ERR_OR_NULL(gc13a0->rst_gpio))
		gpiod_set_value_cansleep(gc13a0->rst_gpio, 1);

	gc13a0->xclk = devm_clk_get(gc13a0->dev, "xclk");
	if (IS_ERR_OR_NULL(gc13a0->xclk)) {
		dev_err(gc13a0->dev, "could not get xclk\n");
		return PTR_ERR(gc13a0->xclk);
	}

	ret = clk_set_rate(gc13a0->xclk, GC13A0_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(gc13a0->dev, "set xclk rate failed: %d\n", ret);
		return ret;
	}

	ret = clk_prepare_enable(gc13a0->xclk);
	if (ret) {
		dev_err(gc13a0->dev, "failed to enable clock: %d\n", ret);
		return ret;
	}

	usleep_range(50, 100);

	if (!IS_ERR_OR_NULL(gc13a0->pwdn_gpio))
		gpiod_set_value_cansleep(gc13a0->pwdn_gpio, 1);

	delay_us = gc13a0_cal_delay(1500);
	usleep_range(delay_us, delay_us * 2);

	dev_info(gc13a0->dev, "gc13a0 power on done\n");

	return 0;
}

int gc13a0_power_off(struct gc13a0 *gc13a0)
{
	if (!IS_ERR_OR_NULL(gc13a0->rst_gpio))
		gpiod_set_value_cansleep(gc13a0->rst_gpio, 0);

	if (!IS_ERR_OR_NULL(gc13a0->pwdn_gpio))
		gpiod_set_value_cansleep(gc13a0->pwdn_gpio, 0);

	if (!IS_ERR_OR_NULL(gc13a0->xclk)) {
		clk_disable_unprepare(gc13a0->xclk);
		devm_clk_put(gc13a0->dev, gc13a0->xclk);
		gc13a0->xclk = NULL;
	}

	return 0;
}

static struct gc13a0 *gc13a0_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_gc13a0(sd);

	return dev_get_drvdata(dev);
}

int gc13a0_power_resume(struct device *dev)
{
	struct gc13a0 *gc13a0 = gc13a0_get_from_dev(dev);

	if (!gc13a0)
		return 0;

	return gc13a0_power_on(gc13a0);
}

int gc13a0_power_suspend(struct device *dev)
{
	struct gc13a0 *gc13a0 = gc13a0_get_from_dev(dev);

	if (!gc13a0)
		return 0;

	return gc13a0_power_off(gc13a0);
}

static int gc13a0_log_status(struct v4l2_subdev *sd)
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	dev_info(gc13a0->dev, "log status done\n");

	return 0;
}

static int gc13a0_parse_power(struct gc13a0 *gc13a0)
{
	gc13a0->pwdn_gpio = devm_gpiod_get_optional(gc13a0->dev, "pwdn",
						    GPIOD_OUT_LOW);
	gc13a0->rst_gpio = devm_gpiod_get_optional(gc13a0->dev, "reset",
						   GPIOD_OUT_LOW);

	return 0;
}

static int gc13a0_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);
	struct v4l2_mbus_framefmt *try_fmt = NULL;
	const struct gc13a0_mode *def_mode = &gc13a0->support_modes[0];

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	try_fmt = &fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
	try_fmt = &fh->state->pads[0].try_fmt;
#else
	try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif

	gc13a0_power_on(gc13a0);
	mutex_lock(&gc13a0->mutex);
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = def_mode->bus_fmt;
	try_fmt->field = V4L2_FIELD_NONE;
	mutex_unlock(&gc13a0->mutex);

	return 0;
}

static int gc13a0_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	gc13a0_stop_stream(gc13a0);
	gc13a0_power_off(gc13a0);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc13a0_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval_enum *fie)
#else
static int gc13a0_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_pad_config *sd_pad,
				      struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	if (fie->index >= gc13a0->cfg_num)
		return -EINVAL;

	fie->code = gc13a0->support_modes[fie->index].bus_fmt;
	fie->width = gc13a0->support_modes[fie->index].width;
	fie->height = gc13a0->support_modes[fie->index].height;
	fie->interval = gc13a0->support_modes[fie->index].max_fps;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int gc13a0_get_selection(struct v4l2_subdev *sd,
			 struct v4l2_subdev_state *cfg,
			 struct v4l2_subdev_selection *sel)
#else
int gc13a0_get_selection(struct v4l2_subdev *sd,
			 struct v4l2_subdev_pad_config *cfg,
			 struct v4l2_subdev_selection *sel)
#endif
{
	struct gc13a0 *gc13a0 = to_gc13a0(sd);
	struct v4l2_mbus_framefmt *format;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP:
		format = &gc13a0->current_format;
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
static int gc13a0_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_state *cfg)
#else
static int gc13a0_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_pad_config *cfg)
#endif
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.field = V4L2_FIELD_NONE,
			.code = MEDIA_BUS_FMT_SGRBG10_1X10,
			.width = 4208,
			.height = 3120,
		},
	};

	gc13a0_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static const struct v4l2_subdev_internal_ops gc13a0_internal_ops = {
	.open = gc13a0_open,
	.close = gc13a0_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	.init_state = gc13a0_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops gc13a0_core_ops = {
	.log_status = gc13a0_log_status,
};

static const struct v4l2_subdev_video_ops gc13a0_video_ops = {
	.s_stream = gc13a0_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
	.g_frame_interval = gc13a0_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops gc13a0_pad_ops = {
	.enum_mbus_code = gc13a0_enum_mbus_code,
	.enum_frame_size = gc13a0_enum_frame_sizes,
	.enum_frame_interval = gc13a0_enum_frame_interval,
	.get_selection = gc13a0_get_selection,
	.get_fmt = gc13a0_get_fmt,
	.set_fmt = gc13a0_set_fmt,
};

static const struct v4l2_subdev_ops gc13a0_subdev_ops = {
	.core = &gc13a0_core_ops,
	.video = &gc13a0_video_ops,
	.pad = &gc13a0_pad_ops,
};

int gc13a0_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_read_a16d8(client, GC13A0_SLAVE_ID, GC13A0_REG_CHIP_ID_H, &val);
	if (ret)
		return ret;
	id |= (val << 8);

	ret = i2c_read_a16d8(client, GC13A0_SLAVE_ID, GC13A0_REG_CHIP_ID_L, &val);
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

int gc13a0_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct gc13a0 *gc13a0;
	struct v4l2_subdev *sd;
	int ret;

	gc13a0 = devm_kzalloc(dev, sizeof(*gc13a0), GFP_KERNEL);
	if (!gc13a0)
		return -ENOMEM;

	gc13a0->client = client;
	gc13a0->client->addr = GC13A0_SLAVE_ID;
	gc13a0->dev = dev;
	gc13a0->sdrv = sdrv;
	dev_set_drvdata(dev, gc13a0);

	gc13a0->regmap = devm_regmap_init_i2c(client, &gc13a0_regmap_config);
	if (IS_ERR(gc13a0->regmap)) {
		dev_err(dev, "unable to initialize regmap\n");
		return PTR_ERR(gc13a0->regmap);
	}

	gc13a0->support_modes = supported_modes_dphy;
	gc13a0->cfg_num = ARRAY_SIZE(supported_modes_dphy);
	gc13a0->img_mode = SENSOR_IMAGE_SDR;
	gc13a0_apply_img_mode(gc13a0);
	gc13a0->cur_mode = &gc13a0->support_modes[gc13a0->img_mode_idx];
	/* Sensor mode is 4-lane; DT endpoint may list 4 PHY lanes for shared CSI. */
	gc13a0->nlanes = GC13A0_LANES;
	gc13a0->bus_cfg.bus_type = V4L2_MBUS_CSI2_DPHY;
	gc13a0->bus_cfg.bus.mipi_csi2.num_data_lanes = GC13A0_LANES;

	mutex_init(&gc13a0->mutex);

	sd = &gc13a0->subdev;
	v4l2_i2c_subdev_init(sd, client, &gc13a0_subdev_ops);
	ret = gc13a0_initialize_controls(gc13a0);
	if (ret)
		goto err_destroy_mutex;

	ret = gc13a0_parse_power(gc13a0);
	if (ret)
		goto err_free_handler;

	ret = gc13a0_power_on(gc13a0);
	if (ret) {
		gc13a0_power_off(gc13a0);
		goto err_free_handler;
	}

	ret = gc13a0_sensor_id(client);
	gc13a0_power_off(gc13a0);
	if (ret)
		goto err_free_handler;

	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->dev = gc13a0->dev;
	sd->internal_ops = &gc13a0_internal_ops;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	gc13a0->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, 1, &gc13a0->pad);
	if (ret < 0)
		goto err_free_handler;

	ret = v4l2_async_register_subdev(sd);
	if (ret)
		goto err_clean_entity;

	gc13a0->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg) {
			.dev = dev,
			.regmap = gc13a0->regmap,
			.lock = &gc13a0->mutex,
			.name_prefix = "gc13a0",
		});

	return 0;

err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_free_handler:
	v4l2_ctrl_handler_free(&gc13a0->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&gc13a0->mutex);
	return ret;
}

int gc13a0_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc13a0 *gc13a0 = to_gc13a0(sd);

	aml_sensor_debugfs_remove(gc13a0->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&gc13a0->ctrl_handler);
	gc13a0_power_off(gc13a0);
	mutex_destroy(&gc13a0->mutex);
	return 0;
}

static int gc13a0_probe(struct i2c_client *client)
{
	return gc13a0_init(client, NULL);
}

static void gc13a0_remove(struct i2c_client *client)
{
	gc13a0_deinit(client);
}

static const struct of_device_id gc13a0_of_match[] = {
	{ .compatible = "galaxycore,gc13a0" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gc13a0_of_match);

static struct i2c_driver gc13a0_i2c_driver = {
	.probe = gc13a0_probe,
	.remove = gc13a0_remove,
	.driver = {
		.name = GC13A0_NAME,
		.of_match_table = of_match_ptr(gc13a0_of_match),
	},
};

module_i2c_driver(gc13a0_i2c_driver);

MODULE_DESCRIPTION("GC13A0 CMOS Image Sensor Driver");
MODULE_AUTHOR("Cursor");
MODULE_LICENSE("Dual BSD/GPL");
