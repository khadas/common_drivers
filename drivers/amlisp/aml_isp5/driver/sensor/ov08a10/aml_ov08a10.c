// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
* Copyright (c) 2023 Amlogic, Inc. All rights reserved.
*/
#include "../i2c_api.h"
#include "aml_ov08a10.h"
#include "../aml-sensor-ctrls.h"
#include "../sensor-debugfs.h"

#define AML_SENSOR_NAME  "ov08a10-%u"
#define WDR_MODE_NONE 0

static struct ov08a10_mode ov08a10_sdr_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		.hts_def = 2072,
		.vts_def = 2314,
		.exp_def = 0x08e5,
		.link_freq_index = 0,
		.bpp = 10,
		.reg_list = ov08a10_scg_10bit_3840x2160_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(ov08a10_scg_10bit_3840x2160_30fps_dphy_regs),
	},
};

static struct ov08a10_mode ov08a10_sdr_60fps_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 600000,
		},
		.hts_def = 1036,
		.vts_def = 2314,
		.exp_def = 0x08e5,
		.link_freq_index = 1,
		.bpp = 10,
		.reg_list = ov08a10_scg_10bit_3840x2160_60fps_dphy_regs,
		.data_size = ARRAY_SIZE(ov08a10_scg_10bit_3840x2160_60fps_dphy_regs),
	},
};

static struct ov08a10_mode ov08a10_hdr_modes[] = {
	{
		.bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 300000,
		},
		.hts_def = 1036,
		.vts_def = 2314,
		.exp_def = 0x08e5,
		.link_freq_index = 1,
		.bpp = 10,
		.reg_list = ov08a10_hcg_10bit_3840x2160_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(ov08a10_hcg_10bit_3840x2160_30fps_dphy_regs),
	},
	{
		.bus_fmt = MEDIA_BUS_FMT_SBGGR10_1X10,
		.width = 3840,
		.height = 2160,
		.max_fps = {
			.numerator = 10000,
			.denominator = 150000,
		},
		.hts_def = 2000,
		.vts_def = 2250,
		.exp_def = 0x06e5,
		.link_freq_index = 0,
		.bpp = 10,
		.reg_list = ov08a10_hcg_10bit_3840x2160_15fps_dphy_regs,
		.data_size = ARRAY_SIZE(ov08a10_hcg_10bit_3840x2160_15fps_dphy_regs),
	},
};

static const s64 link_freq_items[] = {
	MIPI_FREQ_848M / 2,
	MIPI_FREQ_1440M / 2,
};

static inline struct ov08a10 *to_ov08a10(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct ov08a10, sd);
}

static u64 ov08a10_calc_pixel_rate(struct ov08a10 *ov08a10)
{
	const struct ov08a10_mode *mode = ov08a10->current_mode ?
					  ov08a10->current_mode : &ov08a10_sdr_modes[0];
	u32 nlanes = ov08a10->nlanes ? ov08a10->nlanes : 4;

	return (u64)link_freq_items[mode->link_freq_index] / mode->bpp * 2 * nlanes;
}

static inline int ov08a10_read_reg(struct ov08a10 *ov08a10, u16 addr, u8 *value)
{
	unsigned int regval;

	int i, ret;

	for (i = 0; i < 3; ++i) {
		ret = regmap_read(ov08a10->regmap, addr, &regval);
		if (0 == ret ) {
			break;
		}
	}

	if (ret)
		dev_err(ov08a10->dev, "I2C read with i2c transfer failed for addr: %x, ret %d\n", addr, ret);

	*value = regval & 0xff;
	return 0;
}

static int ov08a10_write_reg(struct ov08a10 *ov08a10, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(ov08a10->regmap, addr, value);
		if (0 == ret) {
			break;
		}
	}

	if (ret)
		dev_err(ov08a10->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int ov08a10_set_register_array(struct ov08a10 *ov08a10,
					 const struct ov08a10_regval *settings,
					 unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		ret = ov08a10_write_reg(ov08a10, settings->reg, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static int ov08a10_clamp_vblank(struct ov08a10 *ov08a10)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!ov08a10->current_mode)
		return 0;

	ret = ov08a10_read_reg(ov08a10, OV08A10_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = ov08a10_read_reg(ov08a10, OV08A10_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > ov08a10->current_mode->height) ?
		 vts - ov08a10->current_mode->height : 0;
	if (vblank >= OV08A10_VBLANK_MIN)
		return 0;

	min_vts = ov08a10->current_mode->height + OV08A10_VBLANK_MIN;
	ret = ov08a10_write_reg(ov08a10, OV08A10_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov08a10_write_reg(ov08a10, OV08A10_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(ov08a10->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV08A10_VBLANK_MIN, min_vts);
	return 0;
}

static int ov08a10_set_gain(struct ov08a10 *ov08a10, u32 value)
{
	int ret;
	u8 reg_h = 0;

	ret = ov08a10_read_reg(ov08a10, OV08A10_REG_AGAIN_L, &reg_h);
	if (ret)
		dev_err(ov08a10->dev, "Unable to read gain_H\n");

	reg_h = (reg_h & ~0x3F) | OV08A10_FETCH_AGAIN_H(value);
	ret = ov08a10_write_reg(ov08a10, OV08A10_REG_AGAIN_L, reg_h);
	if (ret)
		dev_err(ov08a10->dev, "Unable to write gain_H\n");
	ret = ov08a10_write_reg(ov08a10, OV08A10_REG_AGAIN_L + 1,
				OV08A10_FETCH_AGAIN_L(value));
	if (ret)
		dev_err(ov08a10->dev, "Unable to write gain_L\n");
	else
		ov08a10_clamp_vblank(ov08a10);

	return ret;
}

static int ov08a10_set_exposure(struct ov08a10 *ov08a10, u32 value)
{
	int ret;

	ret = ov08a10_write_reg(ov08a10, OV08A10_REG_EXPOSURE_L,
				OV08A10_FETCH_EXP_H(value));
	if (ret)
		dev_err(ov08a10->dev, "Unable to write exposure_H\n");
	ret = ov08a10_write_reg(ov08a10, OV08A10_REG_EXPOSURE_L + 1,
				OV08A10_FETCH_EXP_L(value));
	if (ret)
		dev_err(ov08a10->dev, "Unable to write exposure_L\n");
	else
		ov08a10_clamp_vblank(ov08a10);

	return ret;
}

static int ov08a10_set_vts(struct ov08a10 *ov08a10, u32 value)
{
	u32 vts = 0;
	u8 vts_h, vts_l;
	int ret = 0;

	//dev_err(ov08a10->dev, "get vts 0x%x, dec: %d\n", value, value);

	vts = value;
	vts_h = (vts >> 8) & 0xff;
	vts_l = vts & 0xff;

	ret = ov08a10_write_reg(ov08a10, 0x380e, vts_h);
	if (ret) {
		dev_err(ov08a10->dev, "Error setting vts register, line %d\n", __LINE__);
		goto ERR;
	}

	ret = ov08a10_write_reg(ov08a10, 0x380f, vts_l);
	if (ret) {
		dev_err(ov08a10->dev, "Error setting vts register, line %d\n", __LINE__);
		goto ERR;
	}

ERR:
	return ret;
}

static int ov08a10_set_ircut(struct ov08a10 *ov08a10, u32 value)
{
	gpiod_set_value_cansleep(ov08a10->ircut_gpio, !value);

	return 0;
}

/* Stop streaming */
static int ov08a10_stop_streaming(struct ov08a10 *ov08a10)
{
	return ov08a10_write_reg(ov08a10, 0x0100, 0x00);
}

static int ov08a10_parse_mclk(struct ov08a10 *ov08a10)
{
	(void)ov08a10;
	return 0;
}

static int ov08a10_parse_power(struct ov08a10 *ov08a10)
{
	dev_err(ov08a10->dev, "ov08a10_parse_power");

	ov08a10->pwdn_gpio = devm_gpiod_get_optional(ov08a10->dev, "pwdn", GPIOD_OUT_LOW);
	ov08a10->rst_gpio = devm_gpiod_get_optional(ov08a10->dev, "reset", GPIOD_OUT_LOW);
	ov08a10->ircut_gpio = devm_gpiod_get_optional(ov08a10->dev,
						   "ircut", GPIOD_OUT_HIGH);
	if (IS_ERR(ov08a10->ircut_gpio))
		return dev_err_probe(ov08a10->dev, PTR_ERR(ov08a10->ircut_gpio),
				     "Failed to get ircut GPIO\n");

	return 0;
}


static int ov08a10_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov08a10 *ov08a10 = container_of(ctrl->handler,
						 struct ov08a10, ctrls);
	bool hw_ctrl = ctrl->id == V4L2_CID_GAIN ||
		       ctrl->id == V4L2_CID_EXPOSURE;
	int ret = 0;

	/* Cache hardware controls until streaming powers the sensor on. */
	if (hw_ctrl) {
		ret = pm_runtime_get_if_in_use(ov08a10->dev);
		if (ret <= 0)
			return ret;
	}

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov08a10_set_gain(ov08a10, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = ov08a10_set_exposure(ov08a10, ctrl->val);
		break;
	case V4L2_CID_HBLANK:
		break;
	case V4L2_CID_SENSOR_DATA_LANES:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		ov08a10->img_mode = ctrl->val;
		break;
	case V4L2_CID_SENSOR_COLOR_BAR_MODE:
		ov08a10->color_bar_mode = ctrl->val;
		break;
	case V4L2_CID_AML_VTS:
		//ret = ov08a10_set_vts(ov08a10, ctrl->val);
		break;
	case V4L2_CID_AML_IRCUT:
		ret = ov08a10_set_ircut(ov08a10, ctrl->val);
		break;
	default:
		dev_err(ov08a10->dev, "Error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	if (hw_ctrl)
		pm_runtime_put(ov08a10->dev);

	return ret;
}

static const struct v4l2_ctrl_ops ov08a10_ctrl_ops = {
	.s_ctrl = ov08a10_set_ctrl,
};
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov08a10_enum_mbus_code(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#else
static int ov08a10_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	if (code->index >= ARRAY_SIZE(ov08a10_formats))
		return -EINVAL;

	code->code = ov08a10_formats[code->index].code;

	return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov08a10_enum_frame_size(struct v4l2_subdev *sd,
					struct v4l2_subdev_state *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#else
static int ov08a10_enum_frame_size(struct v4l2_subdev *sd,
				   struct v4l2_subdev_pad_config *cfg,
				   struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	if (fse->index >= ARRAY_SIZE(ov08a10_formats))
		return -EINVAL;

	fse->min_width = ov08a10_formats[fse->index].min_width;
	fse->min_height = ov08a10_formats[fse->index].min_height;;
	fse->max_width = ov08a10_formats[fse->index].max_width;
	fse->max_height = ov08a10_formats[fse->index].max_height;

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov08a10_enum_frame_interval(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_interval_enum *fie)
#else
static int ov08a10_enum_frame_interval(struct v4l2_subdev *sd,
					   struct v4l2_subdev_pad_config *sd_pad,
					   struct v4l2_subdev_frame_interval_enum *fie)
#endif
{
	struct ov08a10 *ov08a10 = to_ov08a10(sd);
	const struct ov08a10_mode *modes;
	unsigned int num_modes;

	if (ov08a10->img_mode == SENSOR_IMAGE_SDR) {
		modes = ov08a10_sdr_modes;
		num_modes = ARRAY_SIZE(ov08a10_sdr_modes);
	} else if (ov08a10->img_mode == SENSOR_IMAGE_HDR_VC_INFO) {
		modes = ov08a10_hdr_modes;
		num_modes = ARRAY_SIZE(ov08a10_hdr_modes);
	} else if (ov08a10->img_mode == SENSOR_IMAGE_SDR_60FPS) {
		modes = ov08a10_sdr_60fps_modes;
		num_modes = ARRAY_SIZE(ov08a10_sdr_60fps_modes);
	} else {
		return -EINVAL;
	}

	if (fie->index >= num_modes)
		return -EINVAL;

	fie->code = modes[fie->index].bus_fmt;
	fie->width = modes[fie->index].width;
	fie->height = modes[fie->index].height;
	fie->interval = modes[fie->index].max_fps;

	return 0;
}

static void ov08a10_color_bar_mode(struct ov08a10 *ov08a10, u8 mode)
{
	switch (mode) {
	case OV08A10_COLOR_BAR_MODE_TYPE1:
		ov08a10_write_reg(ov08a10, 0x5081, 0x90);
		break;
	case OV08A10_COLOR_BAR_MODE_TYPE2:
		ov08a10_write_reg(ov08a10, 0x5081, 0x94);
		break;
	case OV08A10_COLOR_BAR_MODE_TYPE3:
		ov08a10_write_reg(ov08a10, 0x5081, 0x98);
		break;
	case OV08A10_COLOR_BAR_MODE_TYPE4:
		ov08a10_write_reg(ov08a10, 0x5081, 0x9c);
		break;
	default:
		dev_err(ov08a10->dev, "Invalid color bar mode %d\n", mode);
		break;
	}
	dev_info(ov08a10->dev, "***********starting color bar mode %d******", mode);
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov08a10_set_fmt(struct v4l2_subdev *sd,
			struct v4l2_subdev_state *cfg,
			struct v4l2_subdev_format *fmt)
#else
static int ov08a10_set_fmt(struct v4l2_subdev *sd,
			struct v4l2_subdev_pad_config *cfg,
			struct v4l2_subdev_format *fmt)
#endif
{
	struct ov08a10 *ov08a10 = to_ov08a10(sd);
	const struct ov08a10_mode *mode;
	struct v4l2_mbus_framefmt *format;

	if (ov08a10->img_mode == SENSOR_IMAGE_SDR) {
		mode = v4l2_find_nearest_size(ov08a10_sdr_modes,
						  ARRAY_SIZE(ov08a10_sdr_modes),
						  width, height,
						  fmt->format.width, fmt->format.height);
	} else if (ov08a10->img_mode == SENSOR_IMAGE_HDR_VC_INFO) {
		mode = v4l2_find_nearest_size(ov08a10_hdr_modes,
						  ARRAY_SIZE(ov08a10_hdr_modes),
						  width, height,
						  fmt->format.width, fmt->format.height);
	} else if (ov08a10->img_mode == SENSOR_IMAGE_SDR_60FPS) {
		mode = v4l2_find_nearest_size(ov08a10_sdr_60fps_modes,
						  ARRAY_SIZE(ov08a10_sdr_60fps_modes),
						  width, height,
						  fmt->format.width, fmt->format.height);
	} else {
		dev_err(ov08a10->dev, "Invalid image mode: %u\n", ov08a10->img_mode);
		return -EINVAL;
	}

	fmt->format.width = mode->width;
	fmt->format.height = mode->height;
	fmt->format.code = mode->bus_fmt;
	fmt->format.field = V4L2_FIELD_NONE;
	fmt->format.colorspace = V4L2_COLORSPACE_RAW;
	fmt->format.ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->format.quantization = V4L2_QUANTIZATION_FULL_RANGE;
	fmt->format.xfer_func = V4L2_XFER_FUNC_NONE;

	format = v4l2_subdev_state_get_format(cfg, 0);

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		const struct ov08a10_mode *prev_mode = ov08a10->current_mode;

		ov08a10->current_mode = mode;
		ov08a10->bpp = mode->bpp;
		ov08a10->nlanes = 4;

		if (prev_mode != mode && ov08a10->exposure) {
			s64 exposure_max = (s64)mode->vts_def - 3;

			__v4l2_ctrl_modify_range(ov08a10->exposure,
						 OV08A10_EXPOSURE_MIN,
						 exposure_max,
						 OV08A10_EXPOSURE_STEP,
						 mode->exp_def);
			__v4l2_ctrl_s_ctrl(ov08a10->exposure, mode->exp_def);
		}

		if (ov08a10->link_freq)
			__v4l2_ctrl_s_ctrl(ov08a10->link_freq, mode->link_freq_index);
		if (ov08a10->pixel_rate)
			__v4l2_ctrl_s_ctrl_int64(ov08a10->pixel_rate,
						 ov08a10_calc_pixel_rate(ov08a10));
		if (ov08a10->data_lanes)
			__v4l2_ctrl_s_ctrl(ov08a10->data_lanes, ov08a10->nlanes);
	}

	*format = fmt->format;

	return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int ov08a10_get_selection(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *cfg,
				 struct v4l2_subdev_selection *sel)
#else
int ov08a10_get_selection(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_selection *sel)
#endif
{
	int rtn = 0;
	struct ov08a10 *ov08a10 = to_ov08a10(sd);
	const struct ov08a10_mode *mode = ov08a10->current_mode;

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
		dev_err(ov08a10->dev, "Error support target: 0x%x\n", sel->target);
	break;
	}

	return rtn;
}

/* Start streaming */
static int ov08a10_start_streaming(struct ov08a10 *ov08a10)
{
	int ret;

	if (!ov08a10->current_mode) {
		dev_err(ov08a10->dev, "No current mode set\n");
		return -EINVAL;
	}

	ret = ov08a10_set_register_array(ov08a10,
					 ov08a10->current_mode->reg_list,
					 ov08a10->current_mode->data_size);
	if (ret < 0) {
		dev_err(ov08a10->dev, "Could not set current mode registers\n");
		return ret;
	}

	if (ov08a10->color_bar_mode != OV08A10_COLOR_BAR_MODE_NONE)
		ov08a10_color_bar_mode(ov08a10, ov08a10->color_bar_mode);

	/* The mode table overwrites gain and exposure; restore cached values. */
	ret = ov08a10_set_gain(ov08a10, ov08a10->gain->val);
	if (ret)
		return ret;
	ret = ov08a10_set_exposure(ov08a10, ov08a10->exposure->val);
	if (ret)
		return ret;

	/* Start streaming */
	ret = ov08a10_write_reg(ov08a10, 0x0100, 0x01);
	if (ret < 0)
		return ret;

	dev_info(ov08a10->dev, "Config mode: %ux%u lanes %u\n",
		 ov08a10->current_mode->width, ov08a10->current_mode->height,
		 ov08a10->nlanes);

	return 0;
}

static int ov08a10_set_stream(struct v4l2_subdev *sd, int enable)
{
	int ret = 0;
	struct ov08a10 *ov08a10 = to_ov08a10(sd);

	mutex_lock(&ov08a10->lock);

	if (enable) {
		ret = pm_runtime_get_sync(ov08a10->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(ov08a10->dev);
			goto unlock_and_return;
		}

		ret = ov08a10_start_streaming(ov08a10);
		if (ret) {
			dev_err(ov08a10->dev, "Start stream failed\n");
			pm_runtime_put(ov08a10->dev);
			goto unlock_and_return;
		}

		dev_info(ov08a10->dev, "stream on\n");
	} else {
		ov08a10_stop_streaming(ov08a10);
		pm_runtime_put(ov08a10->dev);

		dev_info(ov08a10->dev, "stream off\n");
	}

unlock_and_return:
	mutex_unlock(&ov08a10->lock);

	return ret;
}

/* Calculate the delay in us by clock rate and clock cycles */
static inline u32 ov08a10_cal_delay(u32 cycles)
{
	return DIV_ROUND_UP(cycles, OV08A10_XVCLK_FREQ / 1000 / 1000);
}

int ov08a10_power_on(struct ov08a10 *ov08a10)
{
	int ret = 0;
	u32 delay_us;

	if (!IS_ERR_OR_NULL(ov08a10->rst_gpio)) {
		gpiod_set_value_cansleep(ov08a10->rst_gpio, 1);
		dev_err(ov08a10->dev, "reset gpio high\n");
	} else {
		dev_err(ov08a10->dev, "invalid reset gpio\n");
	}
	if (!IS_ERR_OR_NULL(ov08a10->pwdn_gpio)) {
			gpiod_set_value_cansleep(ov08a10->pwdn_gpio, 1);
			dev_err(ov08a10->dev, "pwdn gpio high\n");
		} else {
			dev_err(ov08a10->dev, "invalid pwdn gpio\n");
	}
	usleep_range(5000, 5500);

	ov08a10->xclk = devm_clk_get(ov08a10->dev, "xclk");
	if (IS_ERR_OR_NULL(ov08a10->xclk)) {
		ret = PTR_ERR(ov08a10->xclk);
		dev_err(ov08a10->dev, "Failed to get xclk (%d)\n", ret);
		return ret;
	}

	ret = clk_set_rate(ov08a10->xclk, OV08A10_XVCLK_FREQ);
	if (ret < 0) {
		dev_err(ov08a10->dev, "set xclk rate %d, ret %d\n",
			OV08A10_XVCLK_FREQ, ret);
		return ret;
	}
	ret = clk_prepare_enable(ov08a10->xclk);
	if (ret < 0 )
		dev_err(ov08a10->dev, "set xclk fail\n");

	/* 8192 cycles prior to first SCCB transaction */
	delay_us = ov08a10_cal_delay(8192);
	usleep_range(delay_us, delay_us * 2);

	return ret;
}

int ov08a10_power_off(struct ov08a10 *ov08a10)
{
	if (!IS_ERR_OR_NULL(ov08a10->rst_gpio)) {
		gpiod_set_value_cansleep(ov08a10->rst_gpio, 0);
		dev_err(ov08a10->dev, "reset gpio low\n");
	} else {
		dev_err(ov08a10->dev, "invalid reset gpio\n");
	}
	if (!IS_ERR_OR_NULL(ov08a10->pwdn_gpio)) {
			gpiod_set_value_cansleep(ov08a10->pwdn_gpio, 0);
			dev_err(ov08a10->dev, "power gpio low\n");
		} else {
			dev_err(ov08a10->dev, "invalid power gpio\n");
	}
	if (!IS_ERR_OR_NULL(ov08a10->xclk)) {
		clk_disable_unprepare(ov08a10->xclk);
		devm_clk_put(ov08a10->dev, ov08a10->xclk);
		ov08a10->xclk = NULL;
	}
	return 0;
}

static struct ov08a10 *ov08a10_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_ov08a10(sd);

	return dev_get_drvdata(dev);
}

static int ov08a10_power_resume(struct device *dev)
{
	struct ov08a10 *ov08a10 = ov08a10_get_from_dev(dev);

	if (!ov08a10)
		return -ENODEV;

	return ov08a10_power_on(ov08a10);
}

static int ov08a10_power_suspend(struct device *dev)
{
	struct ov08a10 *ov08a10 = ov08a10_get_from_dev(dev);

	if (!ov08a10)
		return -ENODEV;

	ov08a10_power_off(ov08a10);

	return 0;
}

static int ov08a10_log_status(struct v4l2_subdev *sd)
{
	struct ov08a10 *ov08a10 = to_ov08a10(sd);

	dev_info(ov08a10->dev, "log status done\n");

	return 0;
}

static const struct dev_pm_ops ov08a10_pm_ops = {
	SET_RUNTIME_PM_OPS(ov08a10_power_suspend, ov08a10_power_resume, NULL)
};

const struct v4l2_subdev_core_ops ov08a10_core_ops = {
	.log_status = ov08a10_log_status,
};

static const struct v4l2_subdev_video_ops ov08a10_video_ops = {
	.s_stream = ov08a10_set_stream,
};

static const struct v4l2_subdev_pad_ops ov08a10_pad_ops = {
	.enum_mbus_code = ov08a10_enum_mbus_code,
	.enum_frame_size = ov08a10_enum_frame_size,
	.enum_frame_interval = ov08a10_enum_frame_interval,
	.get_selection = ov08a10_get_selection,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = ov08a10_set_fmt,
};

static const struct v4l2_subdev_ops ov08a10_subdev_ops = {
	.core = &ov08a10_core_ops,
	.video = &ov08a10_video_ops,
	.pad = &ov08a10_pad_ops,
};

static const struct media_entity_operations ov08a10_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_ctrl_config ov08a10_image_mode_cfg = {
	.ops = &ov08a10_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "OV08A10 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config ov08a10_color_bar_mode_cfg = {
	.ops = &ov08a10_ctrl_ops,
	.id = V4L2_CID_SENSOR_COLOR_BAR_MODE,
	.name = "OV08A10 color bar mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = OV08A10_COLOR_BAR_MODE_NONE,
	.max = OV08A10_COLOR_BAR_MODE_TYPE4,
	.step = 1,
	.def = OV08A10_COLOR_BAR_MODE_NONE,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &ov08a10_ctrl_ops,
	.id = V4L2_CID_SENSOR_DATA_LANES,
	.name = "sensor data lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = 4,
};

static struct v4l2_ctrl_config vts_cfg = {
	.ops = &ov08a10_ctrl_ops,
	.id = V4L2_CID_AML_VTS,
	.name = "sensor vts",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = 1,
	.max = 0xffff,
	.step = 1,
	.def = 2314, //sensor vmax register[0x380e-0x380f]
};



static const struct v4l2_ctrl_config ov08a10_ircut_cfg = {
	.ops = &ov08a10_ctrl_ops,
	.id = V4L2_CID_AML_IRCUT,
	.name = "sensor ir cut set",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 0,
};

static int ov08a10_initialize_controls(struct ov08a10 *ov08a10)
{
	int rtn = 0;
	const struct ov08a10_mode *mode = ov08a10->current_mode;

	v4l2_ctrl_handler_init(&ov08a10->ctrls, 9);
	ov08a10->ctrls.lock = &ov08a10->lock;
	ov08a10->gain = v4l2_ctrl_new_std(&ov08a10->ctrls, &ov08a10_ctrl_ops,
				V4L2_CID_GAIN, OV08A10_GAIN_MIN, OV08A10_GAIN_MAX,
				OV08A10_GAIN_STEP, OV08A10_GAIN_DEFAULT);
	ov08a10->exposure = v4l2_ctrl_new_std(&ov08a10->ctrls, &ov08a10_ctrl_ops,
				V4L2_CID_EXPOSURE, OV08A10_EXPOSURE_MIN, 0xffff,
				OV08A10_EXPOSURE_STEP, mode->exp_def);

	ov08a10->link_freq = v4l2_ctrl_new_int_menu(&ov08a10->ctrls,
						   NULL,
						   V4L2_CID_LINK_FREQ,
						   ARRAY_SIZE(link_freq_items) - 1,
						   0, link_freq_items);
	if (ov08a10->link_freq)
		ov08a10->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	ov08a10->pixel_rate = v4l2_ctrl_new_std(&ov08a10->ctrls,
						   NULL,
						   V4L2_CID_PIXEL_RATE,
						   1, INT_MAX, 1,
						   ov08a10_calc_pixel_rate(ov08a10));
	ov08a10->data_lanes = v4l2_ctrl_new_custom(&ov08a10->ctrls, &nlane_cfg, NULL);
	if (ov08a10->data_lanes)
		ov08a10->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	v4l2_ctrl_new_custom(&ov08a10->ctrls, &vts_cfg, NULL);
	v4l2_ctrl_new_custom(&ov08a10->ctrls, &ov08a10_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(&ov08a10->ctrls, &ov08a10_color_bar_mode_cfg, NULL);
	if (ov08a10->ircut_gpio)
		v4l2_ctrl_new_custom(&ov08a10->ctrls, &ov08a10_ircut_cfg, NULL);
	ov08a10->sd.ctrl_handler = &ov08a10->ctrls;
	if (ov08a10->ctrls.error) {
		dev_err(ov08a10->dev, "Control initialization a error  %d\n",
			ov08a10->ctrls.error);
		rtn = ov08a10->ctrls.error;
	}
	return rtn;
}

static int ov08a10_register_subdev(struct ov08a10 *ov08a10)
{
	int ret = 0;

	v4l2_i2c_subdev_init(&ov08a10->sd, ov08a10->client, &ov08a10_subdev_ops);

	ov08a10->sd.state_lock = &ov08a10->lock;
	ov08a10->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ov08a10->sd.dev = &ov08a10->client->dev;
	ov08a10->sd.entity.ops = &ov08a10_subdev_entity_ops;
	ov08a10->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ov08a10->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&ov08a10->sd.entity, 1, &ov08a10->pad);
	if (ret < 0)
		return ret;
	ret = v4l2_subdev_init_finalize(&ov08a10->sd);
	if (ret < 0) {
		media_entity_cleanup(&ov08a10->sd.entity);
		return ret;
	}
	ret = v4l2_async_register_subdev(&ov08a10->sd);
	if (ret < 0) {
		media_entity_cleanup(&ov08a10->sd.entity);
		return ret;
	}
	return ret;
}

int ov08a10_sensor_id(struct i2c_client *client)
{
	u32 id = 0;
	u8 val = 0;
	int rtn = -EINVAL;

	i2c_read_a16d8(client, OV08A10_SLAVE_ID, 0x300a, &val);
	id |= (val << 16);
	i2c_read_a16d8(client, OV08A10_SLAVE_ID, 0x300b, &val);
	id |= (val << 8);
	i2c_read_a16d8(client, OV08A10_SLAVE_ID, 0x300c, &val);
	id |= val;

	if (id != OV08A10_ID) {
		dev_info(&client->dev, "Failed to get ov08a10 id: 0x%x\n", id);
		return rtn;
	} else {
		dev_err(&client->dev, "success get ov08a10 id 0x%x", id);
	}

	return 0;
}

int ov08a10_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct ov08a10 *ov08a10;
	int ret = -EINVAL;

	ov08a10 = devm_kzalloc(dev, sizeof(*ov08a10), GFP_KERNEL);
	if (!ov08a10)
		return -ENOMEM;

	dev_err(dev, "ov08a10 init %d\n", __LINE__);

	ov08a10->dev = dev;
	ov08a10->client = client;
	dev_set_drvdata(dev, ov08a10);
	ov08a10->client->addr = OV08A10_SLAVE_ID;
	// ov08a10->gpio = &sensor->gpio;
	ov08a10->sdrv = sdrv;
	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	ov08a10->regmap = devm_regmap_init_i2c(client, &ov08a10_regmap_config);
	if (IS_ERR(ov08a10->regmap)) {
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}
	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	if (of_property_read_u32(dev->of_node, "index", &ov08a10->index)) {
		dev_err(dev, "Failed to read sensor index. default to 0\n");
		ov08a10->index = 0;
	}

	mutex_init(&ov08a10->lock);

	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	ret = ov08a10_parse_power(ov08a10);
	if (ret) {
		dev_err(ov08a10->dev, "Failed to parse power\n");
		goto err_free_handler;
	}
	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	/* Power on the device to match runtime PM state below */
	ret = ov08a10_power_on(ov08a10);
	if (ret < 0) {
		dev_err(dev, "Could not power on the device\n");
		return -ENODEV;
	}
	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	/* Set default mode to max resolution */
	ov08a10->current_mode = &ov08a10_sdr_modes[0];
	ov08a10->bpp = ov08a10->current_mode->bpp;
	ret = ov08a10_initialize_controls(ov08a10);
	if (ret)
		goto err_destroy_mutex;
	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	ret = ov08a10_parse_mclk(ov08a10);
	if (ret) {
		dev_err(ov08a10->dev, "Failed to parse mclk\n");
		goto err_free_handler;
	}

	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	ret = ov08a10_sensor_id(client);
	ov08a10_power_off(ov08a10);
	if (ret) {
		dev_err(ov08a10->dev, "Chip ID check failed: %d\n", ret);
		goto err_free_handler;
	}
	dev_err(dev, "ov08a10 init %d\n", __LINE__);
	ov08a10_register_subdev(ov08a10);
	dev_err(dev, "ov08a10 init %d\n", __LINE__);

	pm_runtime_enable(dev);

	ov08a10->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = ov08a10->regmap,
			.lock = NULL,
			.name_prefix = "ov08a10",
		});

	dev_info(ov08a10->dev, "probe done \n");

	return 0;

err_free_handler:
	v4l2_ctrl_handler_free(&ov08a10->ctrls);
err_destroy_mutex:
	mutex_destroy(&ov08a10->lock);

	return ret;
}

int ov08a10_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov08a10 *ov08a10 = to_ov08a10(sd);

	aml_sensor_debugfs_remove(ov08a10->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	mutex_destroy(&ov08a10->lock);

	pm_runtime_disable(ov08a10->dev);

	return 0;
}

static int ov08a10_probe(struct i2c_client *client)
{
	return ov08a10_init(client, NULL);
}

static void ov08a10_remove(struct i2c_client *client)
{
	ov08a10_deinit(client);
}

static const struct of_device_id ov08a10_of_match[] = {
	{ .compatible = "ovti,ov08a10" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov08a10_of_match);

static struct i2c_driver ov08a10_i2c_driver = {
	.probe  = ov08a10_probe,
	.remove = ov08a10_remove,
	.driver = {
		.name  = "ov08a10",
		.pm = &ov08a10_pm_ops,
		.of_match_table = of_match_ptr(ov08a10_of_match),
	},
};

module_i2c_driver(ov08a10_i2c_driver);

MODULE_DESCRIPTION("OV08A10 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");
