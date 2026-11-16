// SPDX-License-Identifier: GPL-2.0
/*
 * Sony IMX415 CMOS Image Sensor Driver
 *
 * Copyright (C) 2019 FRAMOS GmbH.
 *
 * Copyright (C) 2019 Linaro Ltd.
 * Author: Manivannan Sadhasivam <manivannan.sadhasivam@linaro.org>
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <media/media-entity.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#include "../sensor-debugfs.h"
#include "../aml-sensor-ctrls.h"
#include "../i2c_api.h"

#include "imx415.h"
#include "imx415_3840_2160_sdr_60fps.h"
#include "imx415_3840_2160_sdr_30fps.h"
#include "imx415_3840_2160_hdr_30fps.h"

#define IMX415_STANDBY 0x3000

#define IMX415_DEFAULT_LINK_FREQ 720000000

#define IMX415_GAIN           0x3090
#define IMX415_EXPOSURE       0x3050
#define IMX415_REG_VMAX       0x3024
/* ISP needs 0x30 blank lines to update registers. */
#define IMX415_VBLANK_MIN     0x30
#define IMX415_EXPOSURE_SHR0  IMX415_EXPOSURE
#define IMX415_EXPOSURE_SHR1  0x3054
#define AML_LENS_I2C_ADDR		0x0c
/*
 * Model ID: MSB @ 0x30d9, LSB @ 0x30da. Override via ccflags if needed.
 * IMX415_SLAVE_ID: 8-bit I2C address (e.g. 0x1a); regmap uses client->addr.
 */
#ifndef IMX415_ID
#define IMX415_ID		0x0602
#endif
#ifndef IMX415_SLAVE_ID
#define IMX415_SLAVE_ID		0x001a
#endif

struct imx415_mode {
	u32 width;
	u32 height;
	u32 code;
	bool is_hdr;
	u32 pixel_rate;
	u32 link_freq_index;
	u32 hblank;

	const struct imx415_regval *data;
	u32 data_size;
	u32 fps;
};

struct imx415 {
	struct device *dev;
	struct clk *xclk;
	struct regmap *regmap;
	void __iomem *base;

	struct i2c_client *client;
	struct v4l2_subdev sd;
	struct v4l2_fwnode_endpoint ep;
	struct media_pad pad;
	struct v4l2_mbus_framefmt current_format;
	enum sensor_image_mode img_mode;
	const struct imx415_mode *current_mode;

	struct gpio_desc *rst_gpio;
	struct gpio_desc *pwdn_gpio;
	struct gpio_desc *power_gpio;

	struct aml_sensor_debugfs *dbg;
	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *link_freq;
	struct v4l2_ctrl *pixel_rate;
	struct v4l2_ctrl *hblank;
	struct {
		struct v4l2_ctrl *hflip;
		struct v4l2_ctrl *vflip;
	};
};

struct imx415_pixfmt {
	u32 code;
	u32 min_width;
	u32 max_width;
	u32 min_height;
	u32 max_height;
};

static uint width = 3840;
static uint height = 2160;

module_param(width, uint, S_IRUGO);
module_param(height, uint, S_IRUGO);

struct imx415_pixfmt imx415_formats[] = {
	{ MEDIA_BUS_FMT_SGBRG10_1X10, 3840, 3840, 2160, 2160 },
	{ MEDIA_BUS_FMT_SGBRG10_1X10, 3840, 3840, 2160, 2160 },
};

static const struct regmap_config imx415_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

/* supported link frequencies */
static const s64 imx415_link_freq[] = {
	IMX415_DEFAULT_LINK_FREQ, // bps is IMX415_DEFAULT_LINK_FREQ * 2
};

/* Mode configs */
static struct imx415_mode imx415_sdr_30fps_modes[] = {
	{
		.width = 3840,
		.height = 2160,
		.code = MEDIA_BUS_FMT_SGBRG10_1X10,
		.is_hdr = false,
		.data = imx415_3840_2160_sdr_30fps_settings,
		.data_size = ARRAY_SIZE(imx415_3840_2160_sdr_30fps_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
		.fps = 30,
	},
};

static struct imx415_mode imx415_sdr_60fps_modes[] = {
	{
		.width = 3840,
		.height = 2160,
		.code = MEDIA_BUS_FMT_SGBRG10_1X10,
		.is_hdr = false,
		.data = imx415_3840_2160_sdr_60fps_settings,
		.data_size = ARRAY_SIZE(imx415_3840_2160_sdr_60fps_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
		.fps = 60,
	}
};

static struct imx415_mode imx415_hdr_modes[] = {
	{
		.width = 3840,
		.height = 2160,
		.code = MEDIA_BUS_FMT_SGBRG10_1X10,
		.is_hdr = true,
		.data = imx415_3840_2160_hdr_30fps_settings,
		.data_size = ARRAY_SIZE(imx415_3840_2160_hdr_30fps_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
		.fps = 30,
	},
};

static inline struct imx415 *to_imx415(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct imx415, sd);
}

static inline int imx415_read_reg(struct imx415 *imx415, u16 addr, u8 *value)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(imx415->regmap, addr, &regval);
	if (ret) {
		dev_err(imx415->dev,
			"I2C read failed for addr: %x, ret %d\n", addr, ret);
		return ret;
	}

	*value = regval & 0xff;

	return 0;
}

static int imx415_write_reg(struct imx415 *imx415, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(imx415->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(imx415->dev,
			"I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int imx415_set_register_array(struct imx415 *imx415,
				     const struct imx415_regval *settings,
				     unsigned int num_settings)
{
	int ret;

	for (unsigned int i = 0; i < num_settings; ++i, ++settings) {
		ret = imx415_write_reg(imx415, settings->reg, settings->val);
		if (ret < 0)
			return ret;

		/* Settle time is 10ms for all registers */
		msleep(1);
	}

	return 0;
}

static int imx415_write_buffered_reg(struct imx415 *imx415, u16 address_low,
	u8 nr_regs, u32 value)
{
	unsigned int i;
	int ret;

	for (i = 0; i < nr_regs; i++) {
		ret = imx415_write_reg(imx415, address_low + i,
			(u8)(value >> (i * 8)));
		if (ret) {
			dev_err(imx415->dev, "Error writing buffered registers\n");
			return ret;
		}
	}

	return ret;
}

static int imx415_clamp_vblank(struct imx415 *imx415)
{
	u8 b0, b1, b2;
	u32 vmax, vblank, min_vmax;
	int ret;

	if (!imx415->current_mode)
		return 0;

	ret = imx415_read_reg(imx415, IMX415_REG_VMAX, &b0);
	if (ret)
		return ret;
	ret = imx415_read_reg(imx415, IMX415_REG_VMAX + 1, &b1);
	if (ret)
		return ret;
	ret = imx415_read_reg(imx415, IMX415_REG_VMAX + 2, &b2);
	if (ret)
		return ret;

	vmax = b0 | ((u32)b1 << 8) | (((u32)b2 & 0x0f) << 16);
	vblank = (vmax > imx415->current_mode->height) ?
		 vmax - imx415->current_mode->height : 0;
	if (vblank >= IMX415_VBLANK_MIN)
		return 0;

	min_vmax = imx415->current_mode->height + IMX415_VBLANK_MIN;
	ret = imx415_write_reg(imx415, IMX415_REG_VMAX, min_vmax & 0xff);
	if (ret)
		return ret;
	ret = imx415_write_reg(imx415, IMX415_REG_VMAX + 1, (min_vmax >> 8) & 0xff);
	if (ret)
		return ret;
	ret = imx415_write_reg(imx415, IMX415_REG_VMAX + 2, (min_vmax >> 16) & 0x0f);
	if (ret)
		return ret;

	dev_info(imx415->dev, "vblank 0x%x below min 0x%x, vmax clamped to 0x%x\n",
		 vblank, IMX415_VBLANK_MIN, min_vmax);
	return 0;
}

static int imx415_set_gain(struct imx415 *imx415, u32 value)
{
	int ret;
	//dev_info(imx415->dev, "imx415_set_gain = 0x%x \n", value);

	ret = imx415_write_buffered_reg(imx415, IMX415_GAIN, 1, value);
	if (ret)
		dev_err(imx415->dev, "Unable to write gain\n");
	else
		imx415_clamp_vblank(imx415);

	return ret;
}

static int imx415_set_exposure(struct imx415 *imx415, u32 value)
{
	int ret;
	int shr0_reg = value & 0xFFFF;
	int shr1_reg = (value >> 16) & 0xFFFF;

	ret = imx415_write_buffered_reg(imx415, IMX415_EXPOSURE, 2, shr0_reg);
	if (ret)
		dev_err(imx415->dev, "Unable to write exposure reg\n");

	if (imx415->img_mode != SENSOR_IMAGE_SDR) {
		ret = imx415_write_buffered_reg(imx415, IMX415_EXPOSURE_SHR1, 2, shr1_reg);
		//dev_info(imx415->dev,"expo 0x%x reg value: SHR0-F1-big 0x%x SHR1-f0-small 0x%x", value, shr0_reg , shr1_reg);
		if (ret)
			dev_err(imx415->dev, "Unable to write exposure SHR1 reg\n");
	}

	if (!ret)
		imx415_clamp_vblank(imx415);

	return ret;
}

/* Stop streaming */
static int imx415_stop_streaming(struct imx415 *imx415)
{
	int ret;

	ret = imx415_write_reg(imx415, IMX415_STANDBY, 0x01);
	if (ret < 0)
		return ret;

	return 0;
}

static int imx415_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx415 *imx415 = container_of(ctrl->handler,
					     struct imx415, ctrls);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = imx415_set_gain(imx415, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = imx415_set_exposure(imx415, ctrl->val);
		break;
	case V4L2_CID_HBLANK:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		imx415->img_mode = ctrl->val;
		break;
	case V4L2_CID_HFLIP:
	case V4L2_CID_VFLIP:
		break;
	default:
		dev_err(imx415->dev, "Error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static const struct v4l2_ctrl_ops imx415_ctrl_ops = {
	.s_ctrl = imx415_set_ctrl,
};

static int imx415_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(imx415_formats))
		return -EINVAL;

	code->code = imx415_formats[code->index].code;

	return 0;
}

static int imx415_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(imx415_formats))
		return -EINVAL;

	imx415_formats[fse->index].min_width = width;
	imx415_formats[fse->index].min_height = height;
	imx415_formats[fse->index].max_width = width;
	imx415_formats[fse->index].max_height = height;

	fse->min_width = imx415_formats[fse->index].min_width;
	fse->min_height = imx415_formats[fse->index].min_height;
	fse->max_width = imx415_formats[fse->index].max_width;
	fse->max_height = imx415_formats[fse->index].max_height;

	return 0;
}

static int imx415_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct imx415 *imx415 = to_imx415(sd);
	const struct imx415_mode *mode;
	struct v4l2_mbus_framefmt *format;

	if (imx415->img_mode == SENSOR_IMAGE_SDR) {
		mode = v4l2_find_nearest_size(imx415_sdr_30fps_modes,
					      ARRAY_SIZE(imx415_sdr_30fps_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else if (imx415->img_mode == SENSOR_IMAGE_HDR_VC_INFO) {
		mode = v4l2_find_nearest_size(imx415_hdr_modes,
					      ARRAY_SIZE(imx415_hdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else if (imx415->img_mode == SENSOR_IMAGE_SDR_60FPS) {
		mode = v4l2_find_nearest_size(imx415_sdr_60fps_modes,
					      ARRAY_SIZE(imx415_sdr_60fps_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else {
		dev_err(imx415->dev, "Invalid image mode: %u\n", imx415->img_mode);
		return -EINVAL;
	}

	fmt->format.width = mode->width;
	fmt->format.height = mode->height;

	fmt->format.code = mode->code;

	fmt->format.field = V4L2_FIELD_NONE;
	fmt->format.colorspace = V4L2_COLORSPACE_RAW;
	fmt->format.ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->format.quantization = V4L2_QUANTIZATION_FULL_RANGE;
	fmt->format.xfer_func = V4L2_XFER_FUNC_NONE;

	format = v4l2_subdev_state_get_format(state, 0);

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		imx415->current_mode = mode;

		__v4l2_ctrl_s_ctrl(imx415->link_freq, mode->link_freq_index);
		__v4l2_ctrl_s_ctrl_int64(imx415->pixel_rate, mode->pixel_rate);
		__v4l2_ctrl_s_ctrl(imx415->hblank, mode->hblank);
	}

	*format = fmt->format;

	return 0;
}

static int imx415_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	struct v4l2_mbus_framefmt *format = NULL;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP: {
		format = v4l2_subdev_state_get_format(state, 0);

		/*
		 * The sensor moves the readout by 1 pixel based on flips to
		 * keep the Bayer order the same.
		 */
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;

		return 0;
	}

	case V4L2_SEL_TGT_NATIVE_SIZE:
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;

		return 0;

	case V4L2_SEL_TGT_CROP_DEFAULT:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;

		return 0;

	default:
		return -EINVAL;
	}
}

static void imx415_soft_reset(struct imx415 *imx415)
{
	return;
}

/* Start streaming */
static int imx415_start_streaming(struct imx415 *imx415)
{
	int ret;

	imx415_soft_reset(imx415);

	/* Apply default values of current mode */
	ret = imx415_set_register_array(imx415, imx415->current_mode->data,
					imx415->current_mode->data_size);
	if (ret < 0) {
		dev_err(imx415->dev, "Could not set current mode\n");
		return ret;
	}

	msleep(1);

	ret = imx415_write_reg(imx415, IMX415_STANDBY, 0x00);
	if (ret < 0)
		return ret;

	dev_info(imx415->dev, "Config %s mode: 0x%x-%u-%u, fps %d\n",
		 imx415->current_mode->is_hdr ? "hdr" : "sdr",
		 imx415->current_mode->code, imx415->current_mode->width,
		 imx415->current_mode->height, imx415->current_mode->fps);

	return 0;
}

static int imx415_set_stream(struct v4l2_subdev *sd, int enable)
{
	int ret = 0;
	struct imx415 *imx415 = to_imx415(sd);

	if (enable) {
		ret = pm_runtime_get_sync(imx415->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(imx415->dev);
			goto unlock_and_return;
		}

		ret = imx415_start_streaming(imx415);
		if (ret) {
			dev_err(imx415->dev, "Start stream failed\n");
			pm_runtime_put(imx415->dev);
			goto unlock_and_return;
		}

		dev_info(imx415->dev, "stream on\n");
	} else {
		imx415_stop_streaming(imx415);
		pm_runtime_put(imx415->dev);

		dev_info(imx415->dev, "stream off\n");
	}

unlock_and_return:

	return ret;
}

static int imx415_power_on(struct imx415 *imx415)
{
	int ret;

	if (!imx415)
		return -ENODEV;

	if (imx415->rst_gpio)
		gpiod_set_value_cansleep(imx415->rst_gpio, 1);
	if (imx415->pwdn_gpio)
		gpiod_set_value_cansleep(imx415->pwdn_gpio, 1);

	imx415->xclk = devm_clk_get(imx415->dev, "xclk");

	if (IS_ERR_OR_NULL(imx415->xclk)) {
		dev_err(imx415->dev, "Could not get xclk");
		return PTR_ERR(imx415->xclk);
	}

	ret = clk_prepare_enable(imx415->xclk);
	if (ret) {
		dev_err(imx415->dev, "Failed to enable clock: %d\n", ret);
		return ret;
	}
	dev_err(imx415->dev, "imx415 power on\n");

	return 0;
}

static void imx415_power_off(struct imx415 *imx415)
{
	if (!imx415)
		return;

	if (imx415->rst_gpio)
		gpiod_set_value_cansleep(imx415->rst_gpio, 0);
	if (imx415->pwdn_gpio)
		gpiod_set_value_cansleep(imx415->pwdn_gpio, 0);

	if (!IS_ERR_OR_NULL(imx415->xclk)) {
		clk_disable_unprepare(imx415->xclk);
		devm_clk_put(imx415->dev, imx415->xclk);
		imx415->xclk = NULL;
	}
	dev_err(imx415->dev, "imx415 power off\n");
}

static struct imx415 *imx415_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_imx415(sd);

	return dev_get_drvdata(dev);
}

static int imx415_power_suspend(struct device *dev)
{
	struct imx415 *imx415 = imx415_get_from_dev(dev);

	if (!imx415)
		return 0;

	imx415_power_off(imx415);

	return 0;
}

static int imx415_power_resume(struct device *dev)
{
	struct imx415 *imx415 = imx415_get_from_dev(dev);

	if (!imx415)
		return -ENODEV;

	return imx415_power_on(imx415);
}

static const struct dev_pm_ops imx415_pm_ops = {
	SET_RUNTIME_PM_OPS(imx415_power_suspend, imx415_power_resume, NULL)
};

static int imx415_entity_init_state(struct v4l2_subdev *subdev,
				    struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.width = 3840,
			.height = 2160,
		},
	};

	imx415_set_fmt(subdev, state, &fmt);

	return 0;
}

static const struct v4l2_subdev_video_ops imx415_video_ops = {
	.s_stream = imx415_set_stream,
};

static const struct v4l2_subdev_pad_ops imx415_pad_ops = {
	.enum_mbus_code = imx415_enum_mbus_code,
	.enum_frame_size = imx415_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = imx415_set_fmt,
	.get_selection = imx415_get_selection,
};

static const struct v4l2_subdev_ops imx415_subdev_ops = {
	.video = &imx415_video_ops,
	.pad = &imx415_pad_ops,
};

static const struct v4l2_subdev_internal_ops imx415_internal_ops = {
	.init_state = imx415_entity_init_state,
};

static const struct media_entity_operations imx415_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_ctrl_config imx415_image_mode_cfg = {
	.ops = &imx415_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "IMX415 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static int imx415_ctrls_init(struct imx415 *imx415)
{
	int rtn = 0;

	v4l2_ctrl_handler_init(&imx415->ctrls, 6);

	v4l2_ctrl_new_std(&imx415->ctrls, &imx415_ctrl_ops,
				V4L2_CID_GAIN, 0, 0xF0, 1, 0);
	/* HDR packs (SHR1 << 16) | SHR0; keep within s32. */
	v4l2_ctrl_new_std(&imx415->ctrls, &imx415_ctrl_ops,
				V4L2_CID_EXPOSURE, 0, 0x7fffffff, 1, 0);

	imx415->link_freq = v4l2_ctrl_new_int_menu(&imx415->ctrls,
					       &imx415_ctrl_ops,
					       V4L2_CID_LINK_FREQ,
					       ARRAY_SIZE(imx415_link_freq) - 1,
					       0, imx415_link_freq);
	if (imx415->link_freq)
		imx415->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	imx415->pixel_rate = v4l2_ctrl_new_std(&imx415->ctrls, &imx415_ctrl_ops,
						V4L2_CID_PIXEL_RATE, 1,
						INT_MAX, 1,
						imx415_sdr_30fps_modes[0].pixel_rate);

	imx415->hblank = v4l2_ctrl_new_std(&imx415->ctrls, &imx415_ctrl_ops,
						V4L2_CID_HBLANK, 1,
						INT_MAX, 1,
						imx415_sdr_30fps_modes[0].hblank);

	imx415->hflip = v4l2_ctrl_new_std(&imx415->ctrls, &imx415_ctrl_ops,
					  V4L2_CID_HFLIP, 0, 1, 1, 0);
	imx415->vflip = v4l2_ctrl_new_std(&imx415->ctrls, &imx415_ctrl_ops,
					  V4L2_CID_VFLIP, 0, 1, 1, 0);
	v4l2_ctrl_cluster(2, &imx415->hflip);

	v4l2_ctrl_new_custom(&imx415->ctrls, &imx415_image_mode_cfg, NULL);

	imx415->sd.ctrl_handler = &imx415->ctrls;

	if (imx415->ctrls.error) {
		dev_err(imx415->dev, "Control initialization error %d\n",
			imx415->ctrls.error);
		rtn = imx415->ctrls.error;
	}

	return rtn;
}

static int imx415_parse_mclk(struct imx415 *imx415)
{
	return 0;
}

static int imx415_parse_power(struct imx415 *imx415)
{
	imx415->power_gpio = devm_gpiod_get_optional(imx415->dev, "pwr", GPIOD_OUT_LOW);

	imx415->pwdn_gpio = devm_gpiod_get_optional(imx415->dev, "pwdn", GPIOD_OUT_LOW);
	if (!imx415->pwdn_gpio)
		dev_err(imx415->dev, "Failed to get pwdn gpio\n");

	/* IMX415 reset pin is PIN21, defined as ircut for OS08A10. */
	imx415->rst_gpio = devm_gpiod_get_optional(imx415->dev,
						  "ircut", GPIOD_OUT_LOW);
	if (!imx415->rst_gpio)
		imx415->rst_gpio = devm_gpiod_get_optional(imx415->dev,
							  "reset", GPIOD_OUT_LOW);
	if (IS_ERR(imx415->rst_gpio))
		return dev_err_probe(imx415->dev, PTR_ERR(imx415->rst_gpio),
				     "Failed to get reset GPIO\n");
	if (!imx415->rst_gpio)
		dev_err(imx415->dev, "Failed to get reset gpio\n");

	return 0;
}

static int imx415_parse_endpoint(struct imx415 *imx415)
{
	int rtn = 0;
	struct fwnode_handle *endpoint;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(imx415->dev), NULL);
	if (!endpoint) {
		dev_err(imx415->dev, "Endpoint node not found\n");
		return -EINVAL;
	}

	rtn = v4l2_fwnode_endpoint_alloc_parse(endpoint, &imx415->ep);
	fwnode_handle_put(endpoint);
	if (rtn) {
		dev_err(imx415->dev, "Parsing endpoint node failed\n");
		rtn = -EINVAL;
		goto err_return;
	}

	if (!imx415->ep.nr_of_link_frequencies) {
		dev_err(imx415->dev, "link-frequency property not found in DT\n");
		rtn = -EINVAL;
		goto err_free;
	}

	/* Only CSI2 is supported for now */
	if (imx415->ep.bus_type != V4L2_MBUS_CSI2_DPHY) {
		dev_err(imx415->dev, "Unsupported bus type, should be CSI2\n");
		rtn = -EINVAL;
		goto err_free;
	}

	return rtn;

err_free:
	v4l2_fwnode_endpoint_free(&imx415->ep);
err_return:
	return rtn;
}

static int imx415_sensor_id(struct imx415 *imx415)
{
	int ret;
	u16 id;
	u8 val;

	ret = imx415_read_reg(imx415, 0x30d9, &val);
	if (ret)
		return ret;
	id = (u16)val << 8;

	ret = imx415_read_reg(imx415, 0x30da, &val);
	if (ret)
		return ret;
	id |= val;

	if (id != IMX415_ID) {
		dev_err(imx415->dev,
			"Unsupported chip ID 0x%04x (expect 0x%04x)\n",
			id, IMX415_ID);
		return -ENODEV;
	}

	dev_info(imx415->dev, "Detected IMX415 chip ID 0x%04x\n", id);

	return 0;
}

static int imx415_register_subdev(struct imx415 *imx415)
{
	int ret;

	v4l2_i2c_subdev_init(&imx415->sd, imx415->client, &imx415_subdev_ops);

	imx415->sd.internal_ops = &imx415_internal_ops;
	imx415->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	imx415->sd.dev = &imx415->client->dev;
	imx415->sd.entity.ops = &imx415_subdev_entity_ops;
	imx415->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	imx415->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&imx415->sd.entity, 1, &imx415->pad);
	if (ret < 0) {
		dev_err(imx415->dev, "Could not register media entity\n");
		return ret;
	}

	ret = v4l2_subdev_init_finalize(&imx415->sd);
	if (ret < 0) {
		dev_err(imx415->dev, "subdev initialization error %d\n", ret);
		return ret;
	}

	if (i2c_detect(imx415->client, AML_LENS_I2C_ADDR) == 0) {
		dev_info(imx415->dev, "lens present, register with lens-focus\n");
		ret = v4l2_async_register_subdev_sensor(&imx415->sd);
	} else {
		dev_info(imx415->dev, "no lens, register sensor only\n");
		ret = v4l2_async_register_subdev(&imx415->sd);
	}
	if (ret < 0) {
		dev_err(imx415->dev, "Could not register v4l2 device\n");
		return ret;
	}

	return 0;
}

static int imx415_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct imx415 *imx415;
	int ret = -EINVAL;

	dev_info(dev, "imx415_probe start\n");

	imx415 = devm_kzalloc(dev, sizeof(*imx415), GFP_KERNEL);
	if (!imx415)
		return -ENOMEM;

	imx415->dev = dev;
	imx415->client = client;
	dev_set_drvdata(dev, imx415);
	imx415->regmap = devm_regmap_init_i2c(client, &imx415_regmap_config);
	if (IS_ERR(imx415->regmap)) {
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}

	ret = imx415_parse_endpoint(imx415);
	if (ret) {
		dev_err(imx415->dev, "Error parse endpoint\n");
		goto return_err;
	}

	/* Set default mode to max resolution */
	imx415->current_mode = &imx415_sdr_30fps_modes[0];

	/* get system clock (xclk) */
	ret = imx415_parse_mclk(imx415);
	if (ret) {
		dev_err(imx415->dev, "Error parse mclk\n");
		goto free_err;
	}

	ret = imx415_parse_power(imx415);
	if (ret) {
		dev_err(imx415->dev, "Error parse power ctrls\n");
		goto free_err;
	}

	ret = imx415_ctrls_init(imx415);
	if (ret) {
		dev_err(imx415->dev, "Error ctrls init\n");
		goto free_ctrl;
	}

	ret = imx415_power_on(imx415);
	if (ret) {
		dev_err(dev, "Failed to power on for chip ID read: %d\n", ret);
		imx415_power_off(imx415);
		goto free_ctrl;
	}

	ret = imx415_sensor_id(imx415);
	if (ret) {
		dev_err(imx415->dev, "Chip ID check failed: %d\n", ret);
		imx415_power_off(imx415);
		goto free_ctrl;
	}

	imx415_power_off(imx415);

	ret = imx415_register_subdev(imx415);
	if (ret) {
		dev_err(imx415->dev, "Error register subdev\n");
		goto free_entity;
	}

	pm_runtime_enable(dev);

	v4l2_fwnode_endpoint_free(&imx415->ep);

	imx415->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = imx415->regmap,
			.lock = NULL,
			.name_prefix = "imx415",
		});

	dev_info(dev, "imx415_probe okk\n");

	return 0;

free_entity:
	media_entity_cleanup(&imx415->sd.entity);
free_ctrl:
	v4l2_ctrl_handler_free(&imx415->ctrls);
free_err:
	v4l2_fwnode_endpoint_free(&imx415->ep);
return_err:
	return ret;
}

static void imx415_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx415 *imx415 = to_imx415(sd);

	aml_sensor_debugfs_remove(imx415->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	pm_runtime_disable(imx415->dev);
}

static const struct of_device_id imx415_of_match[] = {
	{ .compatible = "sony,imx415" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, imx415_of_match);

static struct i2c_driver imx415_i2c_driver = {
	.probe  = imx415_probe,
	.remove = imx415_remove,
	.driver = {
		.name  = "imx415",
		.pm = &imx415_pm_ops,
		.of_match_table = of_match_ptr(imx415_of_match),
	},
};

module_i2c_driver(imx415_i2c_driver);

MODULE_DESCRIPTION("Sony IMX415 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");
