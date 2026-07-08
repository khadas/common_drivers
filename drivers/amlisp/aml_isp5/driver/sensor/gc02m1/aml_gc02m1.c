// SPDX-License-Identifier: GPL-2.0-only
/*
 * GalaxyCore gc02m1 Camera Sensor Driver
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

#include "aml_gc02m1.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

static u32 gc02m1_mode_idx_from_img_mode(enum sensor_image_mode img_mode)
{
	switch (img_mode) {
	case SENSOR_IMAGE_HDR_VC_INFO:
	case SENSOR_IMAGE_HDR_LINE_INFO:
	case SENSOR_IMAGE_1C_MAX:
	case SENSOR_IMAGE_HCG:
	case SENSOR_IMAGE_FULL:
	case SENSOR_IMAGE_SDR:
	default:
		return GC02M1_MODE_SCG_30FPS;
	}
}

static void gc02m1_apply_img_mode(struct gc02m1 *gc02m1)
{
	u32 idx = gc02m1_mode_idx_from_img_mode(gc02m1->img_mode);

	if (idx >= gc02m1->cfg_num)
		idx = GC02M1_MODE_SCG_30FPS;
	gc02m1->img_mode_idx = idx;
}

static const struct gc02m1_mode supported_modes_dphy[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SRGGB10_1X10,
		.width = 1600,
		.height = 1200,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		.hts_def = 0x0448 * 2,
		.vts_def = 0x04f4,
		.exp_def = 0x047d,
		.mipi_freq_idx = 0,
		.bpp = 10,
		.reg_list = gc02m1_scg_10bit_1600x1200_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(gc02m1_scg_10bit_1600x1200_30fps_dphy_regs),
	},
};

static const s64 link_freq_items[] = {
	MIPI_FREQ_672M / 2,
};

static int gc02m1_write_reg(struct gc02m1 *gc02m1, u8 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(gc02m1->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret) {
		dev_err(gc02m1->dev, "i2c write failed for addr: %x, ret %d\n",
			addr, ret);
		return ret;
	}

	if (addr == GC02M1_REG_PAGE_SELECT)
		gc02m1->cur_page = value;

	return 0;
}

static int gc02m1_select_page(struct gc02m1 *gc02m1, u8 page)
{
	if (gc02m1->cur_page == page)
		return 0;

	return gc02m1_write_reg(gc02m1, GC02M1_REG_PAGE_SELECT, page);
}

static int gc02m1_set_register_array(struct gc02m1 *gc02m1,
				     const struct gc02m1_regval *settings,
				     unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		if (settings->addr == REG_NULL) {
			msleep(settings->val);
			continue;
		}
		ret = gc02m1_write_reg(gc02m1, settings->addr, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static inline int gc02m1_read_reg(struct gc02m1 *gc02m1, u8 addr, u8 *value)
{
	unsigned int regval;
	int i, ret;

	for (i = 0; i < 3; ++i) {
		ret = regmap_read(gc02m1->regmap, addr, &regval);
		if (!ret)
			break;
	}

	if (ret) {
		dev_err(gc02m1->dev, "i2c read failed for addr: %x, ret %d\n",
			addr, ret);
		return ret;
	}

	*value = regval & 0xff;
	return 0;
}

static void gc02m1_color_bar_mode(struct gc02m1 *gc02m1, u8 mode)
{
	switch (mode) {
	case GC02M1_COLOR_BAR_MODE_TYPE1:
	case GC02M1_COLOR_BAR_MODE_TYPE2:
	case GC02M1_COLOR_BAR_MODE_TYPE3:
	case GC02M1_COLOR_BAR_MODE_TYPE4:
	default:
		break;
	}

	dev_info(gc02m1->dev, "starting sensor test pattern\n");
}

static int gc02m1_get_reso_dist(const struct gc02m1_mode *mode,
				struct v4l2_mbus_framefmt *framefmt)
{
	return abs(mode->width - framefmt->width) +
	       abs(mode->height - framefmt->height);
}

static const struct gc02m1_mode *
gc02m1_find_best_fit(struct gc02m1 *gc02m1, struct v4l2_subdev_format *fmt)
{
	struct v4l2_mbus_framefmt *framefmt = &fmt->format;
	int dist;
	int cur_best_fit = 0;
	int cur_best_fit_dist = -1;
	unsigned int i;

	if (gc02m1->img_mode_idx < gc02m1->cfg_num) {
		const struct gc02m1_mode *want =
			&gc02m1->support_modes[gc02m1->img_mode_idx];

		dev_info(gc02m1->dev,
			 "find_best_fit: prefer img_mode_idx=%u want=%ux%u code=0x%x req=%ux%u code=0x%x\n",
			 gc02m1->img_mode_idx, want->width, want->height,
			 want->bus_fmt, framefmt->width, framefmt->height,
			 framefmt->code);
		if (want->bus_fmt == framefmt->code &&
		    gc02m1_get_reso_dist(want, framefmt) == 0) {
			dev_info(gc02m1->dev,
				 "find_best_fit: matched preferred mode idx=%u\n",
				 gc02m1->img_mode_idx);
			return want;
		}
	}

	for (i = 0; i < gc02m1->cfg_num; i++) {
		dist = gc02m1_get_reso_dist(&gc02m1->support_modes[i], framefmt);
		if ((cur_best_fit_dist == -1 || dist < cur_best_fit_dist) &&
		    (gc02m1->support_modes[i].bus_fmt == framefmt->code)) {
			cur_best_fit_dist = dist;
			cur_best_fit = i;
		}
	}

	return &gc02m1->support_modes[cur_best_fit];
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc02m1_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int gc02m1_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);
	const struct gc02m1_mode *mode;
	struct v4l2_mbus_framefmt *format = NULL;
	s64 h_blank, vblank_def;
	u64 pixel_rate;
	u32 lane_num = gc02m1->nlanes ? gc02m1->nlanes : GC02M1_LANES;

	mutex_lock(&gc02m1->mutex);

	mode = gc02m1_find_best_fit(gc02m1, fmt);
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
		const struct gc02m1_mode *prev_mode = gc02m1->cur_mode;

		format = &gc02m1->current_format;
		gc02m1->cur_mode = mode;
		if (prev_mode != mode) {
			s64 exposure_max = min_t(s64, mode->vts_def - 16,
						 GC02M1_EXPOSURE_MAX);

			__v4l2_ctrl_modify_range(gc02m1->exposure,
						 GC02M1_EXPOSURE_MIN,
						 exposure_max,
						 GC02M1_EXPOSURE_STEP,
						 mode->exp_def);
			__v4l2_ctrl_s_ctrl(gc02m1->exposure, mode->exp_def);
		}
		h_blank = mode->hts_def - mode->width;
		__v4l2_ctrl_modify_range(gc02m1->hblank, h_blank,
					 h_blank, 1, h_blank);
		vblank_def = mode->vts_def - mode->height;
		__v4l2_ctrl_modify_range(gc02m1->vblank, vblank_def,
					 GC02M1_VTS_MAX - mode->height,
					 1, vblank_def);
		__v4l2_ctrl_s_ctrl(gc02m1->vblank, vblank_def);
		pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] /
			     mode->bpp * 2 * lane_num;
		__v4l2_ctrl_s_ctrl_int64(gc02m1->pixel_rate, pixel_rate);
		__v4l2_ctrl_s_ctrl(gc02m1->link_freq, mode->mipi_freq_idx);
		if (gc02m1->data_lanes)
			__v4l2_ctrl_s_ctrl(gc02m1->data_lanes, gc02m1->nlanes);
	}
	*format = fmt->format;

	mutex_unlock(&gc02m1->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc02m1_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int gc02m1_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);
	struct v4l2_mbus_framefmt *framefmt;

	mutex_lock(&gc02m1->mutex);
	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		framefmt = &cfg->pads[fmt->pad].format;
#else
		framefmt = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
	} else {
		framefmt = &gc02m1->current_format;
	}
	fmt->format = *framefmt;
	mutex_unlock(&gc02m1->mutex);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc02m1_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#else
static int gc02m1_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	if (code->index != 0)
		return -EINVAL;
	code->code = gc02m1->cur_mode->bus_fmt;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc02m1_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#else
static int gc02m1_enum_frame_sizes(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	if (fse->index >= gc02m1->cfg_num)
		return -EINVAL;
	if (fse->code != gc02m1->support_modes[fse->index].bus_fmt)
		return -EINVAL;

	fse->min_width = gc02m1->support_modes[fse->index].width;
	fse->max_width = gc02m1->support_modes[fse->index].width;
	fse->min_height = gc02m1->support_modes[fse->index].height;
	fse->max_height = gc02m1->support_modes[fse->index].height;

	return 0;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
static int gc02m1_g_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_frame_interval *fi)
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	fi->interval = gc02m1->cur_mode->max_fps;

	return 0;
}
#endif

static int gc02m1_start_stream(struct gc02m1 *gc02m1)
{
	int ret;

	ret = gc02m1_set_register_array(gc02m1, gc02m1->cur_mode->reg_list,
					gc02m1->cur_mode->data_size);
	if (ret < 0) {
		dev_err(gc02m1->dev, "could not set initial setting\n");
		return ret;
	}

	if (gc02m1->color_bar_mode != GC02M1_COLOR_BAR_MODE_NONE)
		gc02m1_color_bar_mode(gc02m1, gc02m1->color_bar_mode);

	ret = gc02m1_select_page(gc02m1, 0);
	if (ret)
		return ret;

	return gc02m1_write_reg(gc02m1, GC02M1_REG_CTRL_MODE,
				GC02M1_MODE_STREAMING);
}

static int gc02m1_stop_stream(struct gc02m1 *gc02m1)
{
	int ret;

	ret = gc02m1_select_page(gc02m1, 0);
	if (ret)
		return ret;

	return gc02m1_write_reg(gc02m1, GC02M1_REG_CTRL_MODE,
				GC02M1_MODE_SW_STANDBY);
}

static int gc02m1_s_stream(struct v4l2_subdev *sd, int on)
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);
	int ret = 0;

	mutex_lock(&gc02m1->mutex);
	on = !!on;
	if (on == gc02m1->streaming)
		goto unlock_and_return;

	if (on) {
		ret = gc02m1_start_stream(gc02m1);
		if (ret)
			goto unlock_and_return;
	} else {
		gc02m1_stop_stream(gc02m1);
	}

	gc02m1->streaming = on;

unlock_and_return:
	mutex_unlock(&gc02m1->mutex);
	return ret;
}

static int gc02m1_clamp_vblank(struct gc02m1 *gc02m1)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!gc02m1->cur_mode)
		return 0;

	ret = gc02m1_read_reg(gc02m1, GC02M1_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = gc02m1_read_reg(gc02m1, GC02M1_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > gc02m1->cur_mode->height) ?
		 vts - gc02m1->cur_mode->height : 0;
	if (vblank >= GC02M1_VBLANK_MIN)
		return 0;

	min_vts = gc02m1->cur_mode->height + GC02M1_VBLANK_MIN;
	ret = gc02m1_write_reg(gc02m1, GC02M1_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = gc02m1_write_reg(gc02m1, GC02M1_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(gc02m1->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, GC02M1_VBLANK_MIN, min_vts);
	return 0;
}

static int gc02m1_set_gain(struct gc02m1 *gc02m1, u32 value)
{
	int ret;

	ret = gc02m1_select_page(gc02m1, 0);
	if (ret)
		return ret;

	ret = gc02m1_write_reg(gc02m1, GC02M1_REG_AGAIN, value & 0xff);
	if (!ret)
		gc02m1_clamp_vblank(gc02m1);
	return ret;
}

static int gc02m1_set_exposure(struct gc02m1 *gc02m1, u32 value)
{
	int ret;

	ret = gc02m1_select_page(gc02m1, 0);
	if (ret)
		return ret;

	ret = gc02m1_write_reg(gc02m1, GC02M1_REG_EXP_H,
			       GC02M1_FETCH_MSB_BYTE_EXP(value));
	if (ret)
		return ret;

	ret = gc02m1_write_reg(gc02m1, GC02M1_REG_EXP_L,
			       GC02M1_FETCH_LSB_BYTE_EXP(value));
	if (!ret)
		gc02m1_clamp_vblank(gc02m1);
	return ret;
}

static int gc02m1_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc02m1 *gc02m1 =
		container_of(ctrl->handler, struct gc02m1, ctrl_handler);

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		return gc02m1_set_gain(gc02m1, ctrl->val);
	case V4L2_CID_EXPOSURE:
		return gc02m1_set_exposure(gc02m1, ctrl->val);
	case V4L2_CID_SENSOR_DATA_LANES:
	case V4L2_CID_HBLANK:
	case V4L2_CID_VBLANK:
	case V4L2_CID_AML_MODE:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		if (ctrl->val < 0 ||
		    (unsigned int)ctrl->val >= SENSOR_IMAGE_MODE_MAX)
			return -EINVAL;
		gc02m1->img_mode = (enum sensor_image_mode)ctrl->val;
		gc02m1_apply_img_mode(gc02m1);
		break;
	case V4L2_CID_SENSOR_COLOR_BAR_MODE:
		gc02m1->color_bar_mode = ctrl->val;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const struct v4l2_ctrl_ops gc02m1_ctrl_ops = {
	.s_ctrl = gc02m1_set_ctrl,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &gc02m1_ctrl_ops,
	.id = V4L2_CID_SENSOR_DATA_LANES,
	.name = "sensor data lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = GC02M1_LANES,
};

static const struct v4l2_ctrl_config gc02m1_image_mode_cfg = {
	.ops = &gc02m1_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "GC02M1 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config gc02m1_color_bar_mode_cfg = {
	.ops = &gc02m1_ctrl_ops,
	.id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
	.name = "GC02M1 color bar mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = GC02M1_COLOR_BAR_MODE_NONE,
	.max = GC02M1_COLOR_BAR_MODE_TYPE4,
	.step = 1,
	.def = GC02M1_COLOR_BAR_MODE_NONE,
};

static int gc02m1_initialize_controls(struct gc02m1 *gc02m1)
{
	const struct gc02m1_mode *mode;
	struct v4l2_ctrl_handler *handler;
	s64 vblank_def;
	u32 h_blank;
	u64 dst_pixel_rate;
	u32 lane_num = gc02m1->nlanes ? gc02m1->nlanes : GC02M1_LANES;
	int ret;

	handler = &gc02m1->ctrl_handler;
	mode = gc02m1->cur_mode;
	ret = v4l2_ctrl_handler_init(handler, 9);
	if (ret)
		return ret;
	handler->lock = &gc02m1->mutex;

	gc02m1->link_freq = v4l2_ctrl_new_int_menu(handler, NULL,
			V4L2_CID_LINK_FREQ,
			ARRAY_SIZE(link_freq_items) - 1, 0, link_freq_items);

	dst_pixel_rate = (u32)link_freq_items[mode->mipi_freq_idx] /
			 mode->bpp * 2 * lane_num;

	gc02m1->pixel_rate = v4l2_ctrl_new_std(handler, NULL,
			V4L2_CID_PIXEL_RATE,
			0, PIXEL_RATE_WITH_672M,
			1, dst_pixel_rate);

	__v4l2_ctrl_s_ctrl(gc02m1->link_freq, mode->mipi_freq_idx);

	h_blank = mode->hts_def - mode->width;
	gc02m1->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
			h_blank, h_blank, 1, h_blank);
	if (gc02m1->hblank)
		gc02m1->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	vblank_def = mode->vts_def - mode->height;
	gc02m1->vblank = v4l2_ctrl_new_std(handler, &gc02m1_ctrl_ops,
			V4L2_CID_VBLANK, vblank_def,
			GC02M1_VTS_MAX - mode->height,
			1, vblank_def);

	gc02m1->exposure = v4l2_ctrl_new_std(handler, &gc02m1_ctrl_ops,
			V4L2_CID_EXPOSURE, GC02M1_EXPOSURE_MIN,
			GC02M1_EXPOSURE_MAX, GC02M1_EXPOSURE_STEP,
			mode->exp_def);

	gc02m1->anal_gain = v4l2_ctrl_new_std(handler, &gc02m1_ctrl_ops,
			V4L2_CID_GAIN, GC02M1_GAIN_MIN,
			GC02M1_GAIN_MAX, GC02M1_GAIN_STEP,
			GC02M1_GAIN_DEFAULT);

	gc02m1->data_lanes = v4l2_ctrl_new_custom(handler, &nlane_cfg, NULL);
	if (gc02m1->data_lanes) {
		gc02m1->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;
		__v4l2_ctrl_s_ctrl(gc02m1->data_lanes, lane_num);
	}

	v4l2_ctrl_new_custom(handler, &gc02m1_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(handler, &gc02m1_color_bar_mode_cfg, NULL);

	if (handler->error) {
		ret = handler->error;
		v4l2_ctrl_handler_free(handler);
		return ret;
	}

	gc02m1->subdev.ctrl_handler = handler;

	return 0;
}

static inline u32 gc02m1_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, GC02M1_XVCLK_FREQ / 1000 / 1000);
}

int gc02m1_power_on(struct gc02m1 *gc02m1)
{
	int ret;
	u32 delay_us;

	if (!IS_ERR_OR_NULL(gc02m1->rst_gpio))
		gpiod_set_value_cansleep(gc02m1->rst_gpio, 1);

	gc02m1->xclk = devm_clk_get(gc02m1->dev, "xclk");
	if (IS_ERR_OR_NULL(gc02m1->xclk)) {
		dev_err(gc02m1->dev, "could not get xclk\n");
		return PTR_ERR(gc02m1->xclk);
	}

	ret = clk_set_rate(gc02m1->xclk, GC02M1_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(gc02m1->dev, "set xclk rate failed: %d\n", ret);
		return ret;
	}

	ret = clk_prepare_enable(gc02m1->xclk);
	if (ret) {
		dev_err(gc02m1->dev, "failed to enable clock: %d\n", ret);
		return ret;
	}

	usleep_range(50, 100);

	if (!IS_ERR_OR_NULL(gc02m1->pwdn_gpio))
		gpiod_set_value_cansleep(gc02m1->pwdn_gpio, 1);

	delay_us = gc02m1_cal_delay(1500);
	usleep_range(delay_us, delay_us * 2);

	dev_info(gc02m1->dev, "gc02m1 power on done\n");

	return 0;
}

int gc02m1_power_off(struct gc02m1 *gc02m1)
{
	if (!IS_ERR_OR_NULL(gc02m1->rst_gpio))
		gpiod_set_value_cansleep(gc02m1->rst_gpio, 0);

	if (!IS_ERR_OR_NULL(gc02m1->pwdn_gpio))
		gpiod_set_value_cansleep(gc02m1->pwdn_gpio, 0);

	if (!IS_ERR_OR_NULL(gc02m1->xclk)) {
		clk_disable_unprepare(gc02m1->xclk);
		devm_clk_put(gc02m1->dev, gc02m1->xclk);
		gc02m1->xclk = NULL;
	}

	return 0;
}

static struct gc02m1 *gc02m1_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_gc02m1(sd);

	return dev_get_drvdata(dev);
}

int gc02m1_power_resume(struct device *dev)
{
	struct gc02m1 *gc02m1 = gc02m1_get_from_dev(dev);

	if (!gc02m1)
		return 0;

	return gc02m1_power_on(gc02m1);
}

int gc02m1_power_suspend(struct device *dev)
{
	struct gc02m1 *gc02m1 = gc02m1_get_from_dev(dev);

	if (!gc02m1)
		return 0;

	return gc02m1_power_off(gc02m1);
}

static int gc02m1_log_status(struct v4l2_subdev *sd)
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	dev_info(gc02m1->dev, "log status done\n");

	return 0;
}

static int gc02m1_parse_power(struct gc02m1 *gc02m1)
{
	gc02m1->pwdn_gpio = devm_gpiod_get_optional(gc02m1->dev, "pwdn",
						    GPIOD_OUT_LOW);
	gc02m1->rst_gpio = devm_gpiod_get_optional(gc02m1->dev, "reset",
						   GPIOD_OUT_LOW);

	return 0;
}

static int gc02m1_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);
	struct v4l2_mbus_framefmt *try_fmt = NULL;
	const struct gc02m1_mode *def_mode = &gc02m1->support_modes[0];

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	try_fmt = &fh->state->pads[0].format;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0))
	try_fmt = &fh->state->pads[0].try_fmt;
#else
	try_fmt = v4l2_subdev_get_try_format(sd, fh->pad, 0);
#endif

	gc02m1_power_on(gc02m1);
	mutex_lock(&gc02m1->mutex);
	try_fmt->width = def_mode->width;
	try_fmt->height = def_mode->height;
	try_fmt->code = def_mode->bus_fmt;
	try_fmt->field = V4L2_FIELD_NONE;
	mutex_unlock(&gc02m1->mutex);

	return 0;
}

static int gc02m1_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	gc02m1_stop_stream(gc02m1);
	gc02m1_power_off(gc02m1);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int gc02m1_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval_enum *fie)
#else
static int gc02m1_enum_frame_interval(struct v4l2_subdev *sd,
				      struct v4l2_subdev_pad_config *sd_pad,
				      struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	if (fie->index >= gc02m1->cfg_num)
		return -EINVAL;

	fie->code = gc02m1->support_modes[fie->index].bus_fmt;
	fie->width = gc02m1->support_modes[fie->index].width;
	fie->height = gc02m1->support_modes[fie->index].height;
	fie->interval = gc02m1->support_modes[fie->index].max_fps;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int gc02m1_get_selection(struct v4l2_subdev *sd,
			 struct v4l2_subdev_state *cfg,
			 struct v4l2_subdev_selection *sel)
#else
int gc02m1_get_selection(struct v4l2_subdev *sd,
			 struct v4l2_subdev_pad_config *cfg,
			 struct v4l2_subdev_selection *sel)
#endif
{
	struct gc02m1 *gc02m1 = to_gc02m1(sd);
	struct v4l2_mbus_framefmt *format;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_DEFAULT:
	case V4L2_SEL_TGT_CROP:
		format = &gc02m1->current_format;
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
static int gc02m1_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_state *cfg)
#else
static int gc02m1_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_pad_config *cfg)
#endif
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.field = V4L2_FIELD_NONE,
			.code = MEDIA_BUS_FMT_SRGGB10_1X10,
			.width = 1600,
			.height = 1200,
		},
	};

	gc02m1_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static const struct v4l2_subdev_internal_ops gc02m1_internal_ops = {
	.open = gc02m1_open,
	.close = gc02m1_close,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
	.init_state = gc02m1_entity_init_cfg,
#endif
};

static const struct v4l2_subdev_core_ops gc02m1_core_ops = {
	.log_status = gc02m1_log_status,
};

static const struct v4l2_subdev_video_ops gc02m1_video_ops = {
	.s_stream = gc02m1_s_stream,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0))
	.g_frame_interval = gc02m1_g_frame_interval,
#endif
};

static const struct v4l2_subdev_pad_ops gc02m1_pad_ops = {
	.enum_mbus_code = gc02m1_enum_mbus_code,
	.enum_frame_size = gc02m1_enum_frame_sizes,
	.enum_frame_interval = gc02m1_enum_frame_interval,
	.get_selection = gc02m1_get_selection,
	.get_fmt = gc02m1_get_fmt,
	.set_fmt = gc02m1_set_fmt,
};

static const struct v4l2_subdev_ops gc02m1_subdev_ops = {
	.core = &gc02m1_core_ops,
	.video = &gc02m1_video_ops,
	.pad = &gc02m1_pad_ops,
};

int gc02m1_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int ret;

	ret = i2c_write_a8d8(client, GC02M1_SLAVE_ID, GC02M1_REG_PAGE_SELECT, 0);
	if (ret)
		return ret;

	ret = i2c_read_a8d8(client, GC02M1_SLAVE_ID, GC02M1_REG_CHIP_ID_H, &val);
	if (ret)
		return ret;
	id |= (val << 8);

	ret = i2c_read_a8d8(client, GC02M1_SLAVE_ID, GC02M1_REG_CHIP_ID_L, &val);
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

int gc02m1_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct gc02m1 *gc02m1;
	struct v4l2_subdev *sd;
	int ret;

	gc02m1 = devm_kzalloc(dev, sizeof(*gc02m1), GFP_KERNEL);
	if (!gc02m1)
		return -ENOMEM;

	gc02m1->client = client;
	gc02m1->client->addr = GC02M1_SLAVE_ID;
	gc02m1->dev = dev;
	gc02m1->sdrv = sdrv;
	dev_set_drvdata(dev, gc02m1);

	gc02m1->regmap = devm_regmap_init_i2c(client, &gc02m1_regmap_config);
	if (IS_ERR(gc02m1->regmap)) {
		dev_err(dev, "unable to initialize regmap\n");
		return PTR_ERR(gc02m1->regmap);
	}

	gc02m1->support_modes = supported_modes_dphy;
	gc02m1->cfg_num = ARRAY_SIZE(supported_modes_dphy);
	gc02m1->img_mode = SENSOR_IMAGE_SDR;
	gc02m1_apply_img_mode(gc02m1);
	gc02m1->cur_mode = &gc02m1->support_modes[gc02m1->img_mode_idx];
	gc02m1->nlanes = GC02M1_LANES;
	gc02m1->cur_page = 0xff;
	gc02m1->bus_cfg.bus_type = V4L2_MBUS_CSI2_DPHY;
	gc02m1->bus_cfg.bus.mipi_csi2.num_data_lanes = GC02M1_LANES;

	mutex_init(&gc02m1->mutex);

	sd = &gc02m1->subdev;
	v4l2_i2c_subdev_init(sd, client, &gc02m1_subdev_ops);
	ret = gc02m1_initialize_controls(gc02m1);
	if (ret)
		goto err_destroy_mutex;

	ret = gc02m1_parse_power(gc02m1);
	if (ret)
		goto err_free_handler;

	ret = gc02m1_power_on(gc02m1);
	if (ret) {
		gc02m1_power_off(gc02m1);
		goto err_free_handler;
	}

	ret = gc02m1_sensor_id(client);
	gc02m1_power_off(gc02m1);
	if (ret)
		goto err_free_handler;

	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->dev = gc02m1->dev;
	sd->internal_ops = &gc02m1_internal_ops;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	gc02m1->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, 1, &gc02m1->pad);
	if (ret < 0)
		goto err_free_handler;

	ret = v4l2_async_register_subdev(sd);
	if (ret)
		goto err_clean_entity;

	gc02m1->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg) {
			.dev = dev,
			.regmap = gc02m1->regmap,
			.lock = &gc02m1->mutex,
			.name_prefix = "gc02m1",
		});

	return 0;

err_clean_entity:
	media_entity_cleanup(&sd->entity);
err_free_handler:
	v4l2_ctrl_handler_free(&gc02m1->ctrl_handler);
err_destroy_mutex:
	mutex_destroy(&gc02m1->mutex);
	return ret;
}

int gc02m1_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc02m1 *gc02m1 = to_gc02m1(sd);

	aml_sensor_debugfs_remove(gc02m1->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&gc02m1->ctrl_handler);
	gc02m1_power_off(gc02m1);
	mutex_destroy(&gc02m1->mutex);
	return 0;
}

static int gc02m1_probe(struct i2c_client *client)
{
	return gc02m1_init(client, NULL);
}

static void gc02m1_remove(struct i2c_client *client)
{
	gc02m1_deinit(client);
}

static const struct of_device_id gc02m1_of_match[] = {
	{ .compatible = "galaxycore,gc02m1" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gc02m1_of_match);

static struct i2c_driver gc02m1_i2c_driver = {
	.probe = gc02m1_probe,
	.remove = gc02m1_remove,
	.driver = {
		.name = GC02M1_NAME,
		.of_match_table = of_match_ptr(gc02m1_of_match),
	},
};

module_i2c_driver(gc02m1_i2c_driver);

MODULE_DESCRIPTION("GC02M1 CMOS Image Sensor Driver");
MODULE_AUTHOR("Cursor");
MODULE_LICENSE("Dual BSD/GPL");
