// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2023 Amlogic, Inc. All rights reserved.
 */

#include "aml_ov5640.h"
#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"

#define OV5640_REG_CHIP_ID_H		0x300a
#define OV5640_REG_CHIP_ID_L		0x300b

/* supported link frequencies */
#define FREQ_INDEX_1080P	0
#define FREQ_INDEX_5MP		1

#define OV5640_REG_FORMAT_CONTROL00     0x4300

/* supported link frequencies */
static const s64 ov5640_link_freq_2lanes[] = {
	[FREQ_INDEX_1080P] = 672000000 / 2,
	[FREQ_INDEX_5MP] = 672000000 / 2,
};

static inline const s64 *ov5640_link_freqs_ptr(const struct ov5640 *ov5640)
{
	return ov5640_link_freq_2lanes;
}

static inline int ov5640_link_freqs_num(const struct ov5640 *ov5640)
{
	return ARRAY_SIZE(ov5640_link_freq_2lanes);
}

/* Mode configs */
static const struct ov5640_mode ov5640_modes_2lanes[] = {
	{
		.width = 1920,
		.height = 1080,
		.hmax  = 0x1130,
		.data = setting_1920_1080_2lane_672m_30fps,
		.data_size = ARRAY_SIZE(setting_1920_1080_2lane_672m_30fps),

		.link_freq_index = FREQ_INDEX_1080P,
	},
	{
		.width = 2592,
		.height = 1944,
		.hmax = 0x19c8,
		.data = setting_2592_1944_2lane_672m_15fps,
		.data_size = ARRAY_SIZE(setting_2592_1944_2lane_672m_15fps),

		.link_freq_index = FREQ_INDEX_5MP,
	},
};

static inline const struct ov5640_mode *ov5640_modes_ptr(const struct ov5640 *ov5640)
{
	return ov5640_modes_2lanes;
}

static inline int ov5640_modes_num(const struct ov5640 *ov5640)
{
	return ARRAY_SIZE(ov5640_modes_2lanes);
}

static inline struct ov5640 *to_ov5640(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct ov5640, sd);
}

static inline int ov5640_read_reg(struct ov5640 *ov5640, u16 addr, u8 *value)
{
	unsigned int regval = 0;
	int i, ret;

	ret = -EIO;
	for (i = 0; i < 3; ++i) {
		ret = regmap_read(ov5640->regmap, addr, &regval);
		if (!ret)
			break;
	}

	if (ret) {
		dev_err(ov5640->dev,
			"I2C read failed for addr: %x, ret %d\n", addr, ret);
		return ret;
	}

	*value = regval & 0xff;
	return 0;
}

static int ov5640_write_reg(struct ov5640 *ov5640, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(ov5640->regmap, addr, value);
		if (0 == ret) {
			break;
		}
	}

	if (ret)
		dev_err(ov5640->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int ov5640_set_register_array(struct ov5640 *ov5640,
				     const struct ov5640_regval *settings,
				     unsigned int num_settings)
{
	unsigned int i;
	int ret = 0;

	for (i = 0; i < num_settings; ++i, ++settings) {
		if (0xffff == settings->reg) {
			msleep(settings->val);
			continue;
		}
		ret = ov5640_write_reg(ov5640, settings->reg, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static int ov5640_write_buffered_reg(struct ov5640 *ov5640, u16 address_low,
				     u8 nr_regs, u32 value)
{
	unsigned int i;
	int ret;

	for (i = 0; i < nr_regs; i++) {
		ret = ov5640_write_reg(ov5640, address_low + i,
				       (u8)(value >> (i * 8)));
		if (ret) {
			dev_err(ov5640->dev, "Error writing buffered registers\n");
			return ret;
		}
	}

	return ret;
}

static int ov5640_clamp_vblank(struct ov5640 *ov5640)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!ov5640->current_mode)
		return 0;

	ret = ov5640_read_reg(ov5640, OV5640_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = ov5640_read_reg(ov5640, OV5640_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > ov5640->current_mode->height) ?
		 vts - ov5640->current_mode->height : 0;
	if (vblank >= OV5640_VBLANK_MIN)
		return 0;

	min_vts = ov5640->current_mode->height + OV5640_VBLANK_MIN;
	ret = ov5640_write_reg(ov5640, OV5640_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov5640_write_reg(ov5640, OV5640_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(ov5640->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV5640_VBLANK_MIN, min_vts);
	return 0;
}

static int ov5640_set_gain(struct ov5640 *ov5640, u32 value)
{
	int ret;

	ret = ov5640_write_buffered_reg(ov5640, OV5640_GAIN, 1, value);
	if (ret)
		dev_err(ov5640->dev, "Unable to write gain\n");
	else
		ov5640_clamp_vblank(ov5640);

	return ret;
}

static int ov5640_set_exposure(struct ov5640 *ov5640, u32 value)
{
	int ret;

	ret = ov5640_write_buffered_reg(ov5640, OV5640_EXPOSURE, 2, value);
	if (ret)
		dev_err(ov5640->dev, "Unable to write gain\n");
	else
		ov5640_clamp_vblank(ov5640);

	return ret;
}


/* Stop streaming */
static int ov5640_stop_streaming(struct ov5640 *ov5640)
{
	ov5640->enWDRMode = 0;

	ov5640_write_reg(ov5640, 0x300e, 0x41);
	ov5640_write_reg(ov5640, 0x3008, 0x42);
	return 0;
}

static int ov5640_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov5640 *ov5640 = container_of(ctrl->handler,
					     struct ov5640, ctrls);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov5640_set_gain(ov5640, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = ov5640_set_exposure(ov5640, ctrl->val);
		break;
	case V4L2_CID_SENSOR_DATA_LANES:
		break;
	case V4L2_CID_HBLANK:
		break;
	default:
		dev_err(ov5640->dev, "Error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static const struct v4l2_ctrl_ops ov5640_ctrl_ops = {
	.s_ctrl = ov5640_set_ctrl,
};
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov5640_enum_mbus_code(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#else
static int ov5640_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
#endif
{
	if (code->index >= ARRAY_SIZE(ov5640_formats))
		return -EINVAL;

	code->code = ov5640_formats[code->index].code;

	return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov5640_enum_frame_size(struct v4l2_subdev *sd,
			        struct v4l2_subdev_state *cfg,
			       struct v4l2_subdev_frame_size_enum *fse)
#else
static int ov5640_enum_frame_size(struct v4l2_subdev *sd,
			       struct v4l2_subdev_pad_config *cfg,
			       struct v4l2_subdev_frame_size_enum *fse)
#endif
{
	if (fse->index >= ARRAY_SIZE(ov5640_formats))
		return -EINVAL;

	fse->min_width = ov5640_formats[fse->index].min_width;
	fse->min_height = ov5640_formats[fse->index].min_height;;
	fse->max_width = ov5640_formats[fse->index].max_width;
	fse->max_height = ov5640_formats[fse->index].max_height;

	return 0;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov5640_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
#else
static int ov5640_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
#endif
{
	struct ov5640 *ov5640 = to_ov5640(sd);
	struct v4l2_mbus_framefmt *framefmt;

	mutex_lock(&ov5640->lock);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		framefmt = &cfg->pads[fmt->pad].format;
#else
		framefmt = v4l2_subdev_get_try_format(&ov5640->sd, cfg,
						      fmt->pad);
#endif
	} else
		framefmt = &ov5640->current_format;

	fmt->format = *framefmt;

	mutex_unlock(&ov5640->lock);

	return 0;
}


static inline u8 ov5640_get_link_freq_index(struct ov5640 *ov5640)
{
	return ov5640->current_mode->link_freq_index;
}

static s64 ov5640_get_link_freq(struct ov5640 *ov5640)
{
	u8 index = ov5640_get_link_freq_index(ov5640);

	return *(ov5640_link_freqs_ptr(ov5640) + index);
}

static u64 ov5640_calc_pixel_rate(struct ov5640 *ov5640)
{
	s64 link_freq = ov5640_get_link_freq(ov5640);
	u8 nlanes = ov5640->nlanes;
	u64 pixel_rate;

	/* pixel rate = link_freq * 2 * nr_of_lanes / bits_per_sample */
	pixel_rate = link_freq * 2 * nlanes;
	do_div(pixel_rate, ov5640->bpp);
	return pixel_rate;
}

#if 0
static int ov5640_set_framefmt(struct ov5640 *sensor,
			       struct v4l2_mbus_framefmt *format)
{
	int ret = 0;
	int retry = 0;

	u8 fmt = 0x33;

	switch (format->code) {
	case MEDIA_BUS_FMT_VYUY8_1X16:
	case MEDIA_BUS_FMT_VYUY8_2X8:
		/* YUV422, VYUY */
		fmt = 0x33;
		break;
	case MEDIA_BUS_FMT_UYVY8_1X16:
	case MEDIA_BUS_FMT_UYVY8_2X8:
		/* YUV422, UYVY */
		fmt = 0x32;
		break;
	case MEDIA_BUS_FMT_YVYU8_1X16:
	case MEDIA_BUS_FMT_YVYU8_2X8:
		/* YUV422, YVYU */
		fmt = 0x31;
		break;
	case MEDIA_BUS_FMT_YUYV8_1X16:
	case MEDIA_BUS_FMT_YUYV8_2X8:
		/* YUV422, YUYV */
		fmt = 0x30;
		break;
	default:
		pr_err("invalid fmt code %d\n", format->code);
		return -EINVAL;
	}

	/* FORMAT CONTROL00: YUV and RGB formatting */
	for (retry = 0; retry < 5; ++retry) {
		u8 reg_val = 0x0;
		pr_info("set frame fmt , no cache 0x%x", fmt);

		ret = ov5640_write_reg(sensor, OV5640_REG_FORMAT_CONTROL00, fmt);
		ov5640_read_reg(sensor, OV5640_REG_FORMAT_CONTROL00, &reg_val);
		if (reg_val == fmt)
			break;
		msleep(5);
		pr_err("retry %d, read reg 0x%x", retry, reg_val);
	}

	return ret;
}
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov5640_set_fmt(struct v4l2_subdev *sd,
			struct v4l2_subdev_state *cfg,
			struct v4l2_subdev_format *fmt)
#else
static int ov5640_set_fmt(struct v4l2_subdev *sd,
			struct v4l2_subdev_pad_config *cfg,
			struct v4l2_subdev_format *fmt)
#endif
{
	struct ov5640 *ov5640 = to_ov5640(sd);
	const struct ov5640_mode *mode = NULL;
	struct v4l2_mbus_framefmt *format;
	unsigned int i,ret;

	mutex_lock(&ov5640->lock);

	mode = v4l2_find_nearest_size(ov5640_modes_ptr(ov5640),
				 ov5640_modes_num(ov5640),
				width, height,
				fmt->format.width, fmt->format.height);

	if (NULL == mode) {
		dev_err(ov5640->dev, "can not find proper mode for w %d h %d\n", fmt->format.width, fmt->format.height);
		return -1;
	}

	fmt->format.width = mode->width;
	fmt->format.height = mode->height;

	for (i = 0; i < ARRAY_SIZE(ov5640_formats); i++) {
		if (ov5640_formats[i].code == fmt->format.code) {
			dev_info(ov5640->dev, "find proper format %d \n",i);
			break;
		}
	}

	if (i >= ARRAY_SIZE(ov5640_formats)) {
		i = 0;
		dev_err(ov5640->dev, "No format. reset i = 0 \n");
	}

	fmt->format.code = ov5640_formats[i].code;
	fmt->format.field = V4L2_FIELD_NONE;

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		dev_info(ov5640->dev, "try format \n");
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
		format = &cfg->pads[fmt->pad].format;
#else
		format = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
		mutex_unlock(&ov5640->lock);
		return 0;
	} else {
		dev_err(ov5640->dev, "set format, w %d, h %d, code 0x%x \n",
            fmt->format.width, fmt->format.height,
            fmt->format.code);
		format = &ov5640->current_format;
		ov5640->current_mode = mode;
		ov5640->bpp = ov5640_formats[i].bpp;
		ov5640->nlanes = 2;

		if (ov5640->link_freq)
			__v4l2_ctrl_s_ctrl(ov5640->link_freq, ov5640_get_link_freq_index(ov5640) );
		if (ov5640->pixel_rate)
			__v4l2_ctrl_s_ctrl_int64(ov5640->pixel_rate, ov5640_calc_pixel_rate(ov5640) );
		if (ov5640->data_lanes)
			__v4l2_ctrl_s_ctrl(ov5640->data_lanes, ov5640->nlanes);
	}

	*format = fmt->format;
	ov5640->status = 0;

	mutex_unlock(&ov5640->lock);

	/* Set init register settings */
	ret = ov5640_set_register_array(ov5640, ov5640->current_mode->data, ov5640->current_mode->data_size);
	if (ret < 0) {
		dev_err(ov5640->dev, "Could not set init registers\n");
		return ret;
	} else
		dev_err(ov5640->dev, "ov5640 linear mode init\n");

	//ov5640_set_framefmt(ov5640, format);

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
int ov5640_get_selection(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *cfg,
			     struct v4l2_subdev_selection *sel)
#else
int ov5640_get_selection(struct v4l2_subdev *sd,
			     struct v4l2_subdev_pad_config *cfg,
			     struct v4l2_subdev_selection *sel)
#endif
{
	int rtn = 0;
	struct ov5640 *ov5640 = to_ov5640(sd);
	const struct ov5640_mode *mode = ov5640->current_mode;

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
		dev_err(ov5640->dev, "Error support target: 0x%x\n", sel->target);
	break;
	}

	return rtn;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int ov5640_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_state *cfg)
#else
static int ov5640_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_pad_config *cfg)
#endif
{
    struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.width = 1920,
			.height = 1080,
			.code = MEDIA_BUS_FMT_UYVY8_2X8,
		},
	};

	ov5640_set_fmt(subdev, cfg, &fmt);

	return 0;
}

/* Start streaming */
static int ov5640_start_streaming(struct ov5640 *ov5640)
{
	/* Start streaming */
	ov5640_write_reg(ov5640, 0x300e, 0x45);
	ov5640_write_reg(ov5640, 0x3008, 0x02);
	return 0;
}

static int ov5640_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov5640 *ov5640 = to_ov5640(sd);
	int ret = 0;

	if (ov5640->status == enable)
		return ret;
	else
		ov5640->status = enable;

	if (enable) {
		ret = ov5640_start_streaming(ov5640);
		if (ret) {
			dev_err(ov5640->dev, "Start stream failed\n");
			goto unlock_and_return;
		}

		dev_info(ov5640->dev, "stream on\n");
	} else {
		ov5640_stop_streaming(ov5640);

		dev_info(ov5640->dev, "stream off\n");
	}

unlock_and_return:

	return ret;
}

static int ov5640_parse_mclk(struct ov5640 *ov5640)
{
	return 0;
}

static int ov5640_parse_power(struct ov5640 *ov5640)
{
	ov5640->rst_gpio = devm_gpiod_get_optional(ov5640->dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR_OR_NULL(ov5640->rst_gpio))
		dev_err(ov5640->dev, "Failed to get rst gpio\n");

	ov5640->pwdn_gpio = devm_gpiod_get_optional(ov5640->dev, "pwdn", GPIOD_OUT_HIGH);
	if (IS_ERR_OR_NULL(ov5640->pwdn_gpio))
		dev_err(ov5640->dev, "Failed to get pwdn gpio\n");

	return 0;
}

int ov5640_power_on(struct ov5640 *ov5640)
{
	int ret = 0;
	pr_err("ov5640 power on with gpio, enable clk\n");

	if (!IS_ERR_OR_NULL(ov5640->pwdn_gpio)) {
		gpiod_set_value_cansleep(ov5640->pwdn_gpio, 0);
		dev_info(ov5640->dev, "pwdn gpio set to 0\n");
	} else {
		dev_err(ov5640->dev, "Failed to set pwdn gpio\n");
	}

	// 10ms
	usleep_range(10000, 11000);

	if (!IS_ERR_OR_NULL(ov5640->rst_gpio)) {
		gpiod_set_value_cansleep(ov5640->rst_gpio, 1);
		dev_info(ov5640->dev, "rst gpio set to 1\n");
	} else {
		dev_err(ov5640->dev, "Failed to set rst gpio\n");
	}

	ov5640->xclk = devm_clk_get(ov5640->dev, "xclk");
	if (IS_ERR(ov5640->xclk)) {
		dev_err(ov5640->dev, "Could not get xclk");
		return PTR_ERR(ov5640->xclk);
	}

	ret = clk_prepare_enable(ov5640->xclk);
	if (ret < 0 )
		dev_err(ov5640->dev, "set xclk fail\n");

	// 30ms
	usleep_range(30000, 31000);

	return 0;
}

int ov5640_power_suspend(struct device *dev)
{
	return 0;
}

int ov5640_power_resume(struct device *dev)
{
	return 0;
}

static int ov5640_log_status(struct v4l2_subdev *sd)
{
	struct ov5640 *ov5640 = to_ov5640(sd);

	dev_info(ov5640->dev, "log status done\n");

	return 0;
}

int ov5640_sbdev_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh) {
	return 0;
}

int ov5640_sbdev_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh) {
	return 0;
}

static const struct dev_pm_ops ov5640_pm_ops = {
	SET_RUNTIME_PM_OPS(ov5640_power_suspend, ov5640_power_resume, NULL)
};

const struct v4l2_subdev_core_ops ov5640_core_ops = {
	.log_status = ov5640_log_status,
};

static const struct v4l2_subdev_video_ops ov5640_video_ops = {
	.s_stream = ov5640_set_stream,
};

static const struct v4l2_subdev_pad_ops ov5640_pad_ops = {
	.enum_mbus_code = ov5640_enum_mbus_code,
	.enum_frame_size = ov5640_enum_frame_size,

	.get_fmt = ov5640_get_fmt,
	.set_fmt = ov5640_set_fmt,

	.get_selection = ov5640_get_selection,
};

static struct v4l2_subdev_internal_ops ov5640_internal_ops = {
	.open = ov5640_sbdev_open,
	.close = ov5640_sbdev_close,
};

static const struct v4l2_subdev_ops ov5640_subdev_ops = {
	.core = &ov5640_core_ops,
	.video = &ov5640_video_ops,
	.pad = &ov5640_pad_ops,
};

static const struct media_entity_operations ov5640_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};
#if 0
static struct v4l2_ctrl_config wdr_cfg = {
	.ops = &ov5640_ctrl_ops,
	.id = V4L2_CID_AML_MODE,
	.name = "wdr mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 2,
	.step = 1,
	.def = 0,
};
#endif

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &ov5640_ctrl_ops,
	.id = V4L2_CID_SENSOR_DATA_LANES,
	.name = "sensor data lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = 2,
};

static const struct v4l2_ctrl_config ov5640_image_mode_cfg = {
	.ops = &ov5640_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "ov5640 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 0,
	.step = 1,
	.def = 0,
};

static int ov5640_ctrls_init(struct ov5640 *ov5640)
{
	int rtn = 0;

	v4l2_ctrl_handler_init(&ov5640->ctrls, 7);

	v4l2_ctrl_new_std(&ov5640->ctrls, &ov5640_ctrl_ops,
				V4L2_CID_GAIN, 0, 0xF0, 1, 0);

	v4l2_ctrl_new_std(&ov5640->ctrls, &ov5640_ctrl_ops,
				V4L2_CID_EXPOSURE, 0, 0xffff, 1, 0);

	ov5640->link_freq = v4l2_ctrl_new_int_menu(&ov5640->ctrls,
					       &ov5640_ctrl_ops,
					       V4L2_CID_LINK_FREQ,
					       ov5640_link_freqs_num(ov5640) - 1,
					       0, ov5640_link_freqs_ptr(ov5640) );

	if (ov5640->link_freq)
		ov5640->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	ov5640->data_lanes = v4l2_ctrl_new_custom(&ov5640->ctrls, &nlane_cfg, NULL);
	if (ov5640->data_lanes)
		ov5640->data_lanes->flags |= V4L2_CTRL_FLAG_READ_ONLY;
#if 0
	ov5640->pixel_rate = v4l2_ctrl_new_std(&ov5640->ctrls,
					       &ov5640_ctrl_ops,
					       V4L2_CID_PIXEL_RATE,
					       1, INT_MAX, 1,
					       ov5640_calc_pixel_rate(ov5640));

	ov5640->wdr = v4l2_ctrl_new_custom(&ov5640->ctrls, &wdr_cfg, NULL);
#endif
    ov5640->hflip = v4l2_ctrl_new_std(&ov5640->ctrls, &ov5640_ctrl_ops,
                V4L2_CID_HFLIP, 0, 1, 1, 0);
    ov5640->vflip = v4l2_ctrl_new_std(&ov5640->ctrls, &ov5640_ctrl_ops,
					  V4L2_CID_VFLIP, 0, 1, 1, 0);
    v4l2_ctrl_cluster(2, &ov5640->hflip);

    v4l2_ctrl_new_custom(&ov5640->ctrls, &ov5640_image_mode_cfg, NULL);

	ov5640->sd.ctrl_handler = &ov5640->ctrls;

	if (ov5640->ctrls.error) {
		dev_err(ov5640->dev, "Control initialization a error  %d\n",
			ov5640->ctrls.error);
		rtn = ov5640->ctrls.error;
	}

	return rtn;
}

static int ov5640_register_subdev(struct ov5640 *ov5640)
{
	int rtn = 0;

	v4l2_i2c_subdev_init(&ov5640->sd, ov5640->client, &ov5640_subdev_ops);

	ov5640->sd.internal_ops = &ov5640_internal_ops;

	ov5640->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;

	ov5640->sd.dev = &ov5640->client->dev;

	ov5640->sd.entity.ops = &ov5640_subdev_entity_ops;
	ov5640->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	ov5640->pad.flags = MEDIA_PAD_FL_SOURCE;

	rtn = media_entity_pads_init(&ov5640->sd.entity, 1, &ov5640->pad);
	if (rtn < 0) {
		dev_err(ov5640->dev, "Could not register media entity\n");
		goto err_return;
	}

	rtn = v4l2_async_register_subdev(&ov5640->sd);
	if (rtn < 0) {
		dev_err(ov5640->dev, "Could not register v4l2 device\n");
		goto err_return;
	}

err_return:
	return rtn;
}

int ov5640_init(struct i2c_client *client, void *sdrv)
{
	struct device *dev = &client->dev;
	struct ov5640 *ov5640;
	//struct amlsens *sensor = (struct amlsens *)sdrv;
	int ret = -EINVAL;

	ov5640 = devm_kzalloc(dev, sizeof(*ov5640), GFP_KERNEL);
	if (!ov5640)
		return -ENOMEM;

	ov5640->dev = dev;
	ov5640->client = client;
	ov5640->client->addr = OV5640_SLAVE_ID;
	//ov5640->gpio = &sensor->gpio;

	ov5640->regmap = devm_regmap_init_i2c(client, &ov5640_regmap_config);
	if (IS_ERR(ov5640->regmap)) {
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}

	dev_set_drvdata(dev, ov5640);

	if (of_property_read_u32(dev->of_node, "index", &ov5640->index)) {
		dev_err(dev, "Failed to read sensor index. default to 0\n");
		ov5640->index = 0;
	}

	mutex_init(&ov5640->lock);

	/* get system clock (xclk) */
	ret = ov5640_parse_mclk(ov5640);
	if (ret) {
		dev_err(ov5640->dev, "Error parse mclk\n");
		goto err_mutex;
	}

	ret = ov5640_parse_power(ov5640);
	if (ret) {
		dev_err(ov5640->dev, "Error parse power ctrls\n");
		goto err_mutex;
	}

	ret = ov5640_power_on(ov5640);
	if (ret < 0) {
		dev_err(ov5640->dev, "Could not power on the device\n");
		goto err_mutex;
	}

	ret = ov5640_sensor_id(client);
	if (ret) {
		dev_err(ov5640->dev, "Chip ID check failed: %d\n", ret);
		goto err_mutex;
	}

	/*
	 * Initialize the frame format. In particular, ov5640->current_mode
	 * and ov5640->bpp are set to defaults: ov5640_calc_pixel_rate() call
	 * below in ov5640_ctrls_init relies on these fields.
	 */
	ov5640_entity_init_cfg(&ov5640->sd, NULL);

	ret = ov5640_ctrls_init(ov5640);
	if (ret) {
		dev_err(ov5640->dev, "Error ctrls init\n");
		goto free_ctrl;
	}

	ret = ov5640_register_subdev(ov5640);
	if (ret) {
		dev_err(ov5640->dev, "Error register subdev\n");
		goto free_entity;
	}

	//ov5640_power_off(ov5640->dev, ov5640->gpio);

	ov5640->dbg = aml_sensor_debugfs_create(
		(&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = ov5640->regmap,
			.lock = &ov5640->lock,
			.name_prefix = "ov5640",
		}));

	dev_err(ov5640->dev, "probe ov5640 done. power on state\n");

	return 0;

free_entity:
	media_entity_cleanup(&ov5640->sd.entity);
free_ctrl:
	v4l2_ctrl_handler_free(&ov5640->ctrls);
	mutex_destroy(&ov5640->lock);

	return ret;

err_mutex:
	mutex_destroy(&ov5640->lock);
	return ret;
}

int ov5640_deinit(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov5640 *ov5640 = to_ov5640(sd);

	aml_sensor_debugfs_remove(ov5640->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	mutex_destroy(&ov5640->lock);

	//ov5640_power_off(ov5640->dev, ov5640->gpio);

	return 0;
}

int ov5640_sensor_id(struct i2c_client *client)
{
	struct ov5640 *ov5640 = dev_get_drvdata(&client->dev);
	int ret;
	u16 id;
	u8 val;

	if (!ov5640 || IS_ERR_OR_NULL(ov5640->regmap))
		return -ENODEV;

	ret = ov5640_read_reg(ov5640, OV5640_REG_CHIP_ID_H, &val);
	if (ret)
		return ret;
	id = (u16)val << 8;

	ret = ov5640_read_reg(ov5640, OV5640_REG_CHIP_ID_L, &val);
	if (ret)
		return ret;
	id |= val;

	if (id != OV5640_ID) {
		dev_err(ov5640->dev,
			"Unsupported chip ID 0x%04x (expect 0x%04x)\n",
			id, OV5640_ID);
		return -ENODEV;
	}

	dev_info(ov5640->dev, "Detected OV5640 chip ID 0x%04x\n", id);

	return 0;
}

static int ov5640_probe(struct i2c_client *client)
{
	return ov5640_init(client, NULL);
}

static void ov5640_remove(struct i2c_client *client)
{
	ov5640_deinit(client);
}

static const struct of_device_id ov5640_of_match[] = {
	{ .compatible = "ov,ov5640" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov5640_of_match);

static struct i2c_driver ov5640_i2c_driver = {
	.probe  = ov5640_probe,
	.remove = ov5640_remove,
	.driver = {
		.name  = "ov5640",
		.of_match_table = of_match_ptr(ov5640_of_match),
	},
};

module_i2c_driver(ov5640_i2c_driver);

MODULE_DESCRIPTION("OV5640 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");

