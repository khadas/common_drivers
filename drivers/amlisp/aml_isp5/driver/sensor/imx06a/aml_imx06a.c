// SPDX-License-Identifier: GPL-2.0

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

#include "aml_imx06a.h"

#define IMX06A_STANDBY  0x0100
#define IMX06A_ID       0xa18a

#define IMX06A_GROUP_HOLD_REG 0x0104

#define IMX06A_AGAIN_REG_HIGH 0x0204
#define IMX06A_AGAIN_REG_LOW  0x0205

#define IMX06A_EXP_REG_HIGH 0x0202
#define IMX06A_EXP_REG_LOW  0x0203

static const struct regmap_config imx06a_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

/* supported link frequencies, 2000M bps / 2 */
static const s64 imx06a_link_freq[] = {
	2000000000 / 2,
};

struct imx06a_pixfmt imx06a_formats[] = {
	{ MEDIA_BUS_FMT_SRGGB10_1X10, 2048, 2048, 1536, 1536 },
	{ MEDIA_BUS_FMT_SRGGB12_1X12, 8192, 8192, 6144, 6144 },
};

/* Mode configs */
static struct imx06a_mode imx06a_image_modes[] = {
	[IMX06A_MODE_SCG_BINNING] = {
		.width = 2048,
		.height = 1536,
		.code = MEDIA_BUS_FMT_SRGGB10_1X10,
		.is_hdr = false,
		.max_fps = {.numerator = 1, .denominator = 30},
		.reg_list = imx06a_2048x1536_binning_raw10_setting,
		.reg_list_len = ARRAY_SIZE(imx06a_2048x1536_binning_raw10_setting),
	},
	[IMX06A_MODE_1C_MAX] = {
		.width = 8192,
		.height = 6144,
		.code = MEDIA_BUS_FMT_SRGGB12_1X12,
		.is_hdr = false,
		.max_fps = {.numerator = 1, .denominator = 12},
		.reg_list = imx06a_8192x6144_full_raw12_setting,
		.reg_list_len = ARRAY_SIZE(imx06a_8192x6144_full_raw12_setting),
	},
};

static inline struct imx06a *to_imx06a(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct imx06a, subdev);
}

static struct imx06a *imx06a_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_imx06a(sd);

	return dev_get_drvdata(dev);
}

static inline int imx06a_img_mode_to_idx(enum sensor_image_mode mode)
{
	int mode_idx = IMX06A_MODE_SCG_BINNING;
	switch (mode)
	{
	case SENSOR_IMAGE_1C_MAX:
		mode_idx = IMX06A_MODE_1C_MAX;
		break;
	default:
		mode_idx = IMX06A_MODE_SCG_BINNING;
		break;
	}
	return mode_idx;
}

static inline int imx06a_read_reg(struct imx06a *imx06a, u16 addr, u8 *value)
{
	unsigned int regval;
	int i, ret;

	for (i = 0; i < 3; i++)
	{
		ret = regmap_read(imx06a->regmap, addr, &regval);
		if (!ret)
			break;
		else
			msleep(10);
	}

	if (ret)
	{
		dev_err(imx06a->dev,
				"I2C read failed for addr: %x, ret %d\n", addr, ret);
		return ret;
	}

	*value = regval & 0xff;

	return 0;
}

static int imx06a_write_reg(struct imx06a *imx06a, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++)
	{
		ret = regmap_write(imx06a->regmap, addr, value);
		if (!ret)
			break;
		else
			msleep(10);
	}

	if (ret)
		dev_err(imx06a->dev,
				"I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int imx06a_set_register_array(struct imx06a *imx06a,
									 const struct imx06a_regval *settings,
									 unsigned int num_settings)
{
	int ret;

	for (unsigned int i = 0; i < num_settings; ++i, ++settings)
	{
		ret = imx06a_write_reg(imx06a, settings->addr, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

// MSB at low address
// LSB at high address
static int imx06a_write_buffered_reg(struct imx06a *imx06a, u16 address_low,
									 u8 nr_regs, u32 value)
{
	unsigned int i;
	int ret;

	for (i = 0; i < nr_regs; i++)
	{
		ret = imx06a_write_reg(imx06a, address_low + i,
							   (u8)(value >> (nr_regs - 1 - i) * 8));
		if (ret)
		{
			dev_err(imx06a->dev, "Error writing buffered registers\n");
			return ret;
		}
	}

	return ret;
}

static int imx06a_clamp_vblank(struct imx06a *imx06a)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!imx06a->cur_mode)
		return 0;

	ret = imx06a_read_reg(imx06a, IMX06A_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = imx06a_read_reg(imx06a, IMX06A_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > imx06a->cur_mode->height) ?
		 vts - imx06a->cur_mode->height : 0;
	if (vblank >= IMX06A_VBLANK_MIN)
		return 0;

	min_vts = imx06a->cur_mode->height + IMX06A_VBLANK_MIN;
	ret = imx06a_write_reg(imx06a, IMX06A_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = imx06a_write_reg(imx06a, IMX06A_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(imx06a->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, IMX06A_VBLANK_MIN, min_vts);
	return 0;
}

static int imx06a_set_gain(struct imx06a *imx06a, u32 value)
{
	int ret = 0;
	ret = imx06a_write_reg(imx06a, IMX06A_GROUP_HOLD_REG, 0x01);
	if (ret) {
		dev_warn(imx06a->dev, "Unable to set group hold\n");
	}

	ret = imx06a_write_buffered_reg(imx06a, IMX06A_AGAIN_REG_HIGH, 2, value & 0xffff);
	if (ret) {
		dev_err(imx06a->dev, "Unable to write gain\n");
	}

	ret = imx06a_write_reg(imx06a, IMX06A_GROUP_HOLD_REG, 0x00);
	if (ret) {
		dev_warn(imx06a->dev, "Unable to set group hold\n");
	} else {
		imx06a_clamp_vblank(imx06a);
	}
	return ret;
}

static int imx06a_set_exposure(struct imx06a *imx06a, u32 value)
{
	int ret = 0;
	ret = imx06a_write_reg(imx06a, IMX06A_GROUP_HOLD_REG, 0x01);
	if (ret) {
		dev_warn(imx06a->dev, "Unable to set group hold\n");
	}

	ret = imx06a_write_buffered_reg(imx06a, IMX06A_EXP_REG_HIGH, 2, value & 0xffff);
	if (ret) {
		dev_err(imx06a->dev, "Unable to write exposure\n");
	}

	ret = imx06a_write_reg(imx06a, IMX06A_GROUP_HOLD_REG, 0x00);
	if (ret) {
		dev_warn(imx06a->dev, "Unable to set group hold\n");
	} else {
		imx06a_clamp_vblank(imx06a);
	}

	return ret;
}

/* Start streaming */
static int imx06a_start_streaming(struct imx06a *imx06a)
{
	int ret;
	/* Apply default values of current mode */
	ret = imx06a_set_register_array(imx06a, imx06a->cur_mode->reg_list,
									imx06a->cur_mode->reg_list_len);
	if (ret < 0)
	{
		dev_err(imx06a->dev, "Could not set current mode\n");
		return ret;
	}

	msleep(1);

	ret = imx06a_write_reg(imx06a, IMX06A_STANDBY, 0x01);
	if (ret < 0)
		return ret;

	dev_info(imx06a->dev, "Config %s mode: 0x%x-%u-%u\n",
			 imx06a->cur_mode->is_hdr ? "hdr" : "sdr",
			 imx06a->cur_mode->code, imx06a->cur_mode->width,
			 imx06a->cur_mode->height);

	return 0;
}

/* Stop streaming */
static int imx06a_stop_streaming(struct imx06a *imx06a)
{
	int ret;
	ret = imx06a_write_reg(imx06a, IMX06A_STANDBY, 0x00);
	if (ret < 0)
		return ret;

	return 0;
}

// v4l2 sensor subdev functions

// begin video ops
static int imx06a_set_stream(struct v4l2_subdev *sd, int enable)
{
	int ret = 0;
	struct imx06a *imx06a = to_imx06a(sd);

	if (enable)
	{
		ret = pm_runtime_get_sync(imx06a->dev);
		if (ret < 0)
		{
			pm_runtime_put_noidle(imx06a->dev);
			goto unlock_and_return;
		}

		ret = imx06a_start_streaming(imx06a);
		if (ret)
		{
			dev_err(imx06a->dev, "Start stream failed\n");
			pm_runtime_put(imx06a->dev);
			goto unlock_and_return;
		}

		dev_info(imx06a->dev, "stream on\n");
	}
	else
	{
		imx06a_stop_streaming(imx06a);
		pm_runtime_put(imx06a->dev);

		dev_info(imx06a->dev, "stream off\n");
	}

unlock_and_return:

	return ret;
}

static const struct v4l2_subdev_video_ops imx06a_video_ops = {
	.s_stream = imx06a_set_stream,
};

// begin ctrl functions
static int imx06a_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx06a *imx06a = container_of(ctrl->handler,
										 struct imx06a, ctrl_handler);
	int ret = 0;

	switch (ctrl->id)
	{
	case V4L2_CID_GAIN:
		ret = imx06a_set_gain(imx06a, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = imx06a_set_exposure(imx06a, ctrl->val);
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		if (ctrl->val < 0 ||
			(unsigned int)ctrl->val >= SENSOR_IMAGE_MODE_MAX)
		{
			ret = -EINVAL;
			dev_err(imx06a->dev, "Invalid image mode %d\n", ctrl->val);
		}
		else
		{
			imx06a->img_mode = ctrl->val;
			imx06a->img_mode_idx = imx06a_img_mode_to_idx(imx06a->img_mode);
			dev_info(imx06a->dev,
					 "IMAGE_MODE %u -> mode idx  %u\n",
					 imx06a->img_mode, imx06a->img_mode_idx);
		}
		break;
	default:
		dev_err(imx06a->dev, "Error ctrl->id %u, flag 0x%lx\n",
				ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static const struct v4l2_ctrl_ops imx06a_ctrl_ops = {
	.s_ctrl = imx06a_set_ctrl,
};

static const struct v4l2_ctrl_config imx06a_image_mode_cfg = {
	.ops = &imx06a_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "imx06a image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static struct v4l2_ctrl_config nlane_cfg = {
	.ops = &imx06a_ctrl_ops,
	.id = V4L2_CID_SENSOR_DATA_LANES,
	.name = "sensor data lanes",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE,
	.min = 1,
	.max = 4,
	.step = 1,
	.def = 4,
};

// begin v4l2_subdev_pad_ops
static int imx06a_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(imx06a_formats))
		return -EINVAL;

	code->code = imx06a_formats[code->index].code;

	return 0;
}

static int imx06a_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(imx06a_formats))
		return -EINVAL;

	fse->min_width = imx06a_formats[fse->index].min_width;
	fse->min_height = imx06a_formats[fse->index].min_height;
	fse->max_width = imx06a_formats[fse->index].max_width;
	fse->max_height = imx06a_formats[fse->index].max_height;

	return 0;
}

static int imx06a_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct imx06a *imx06a = to_imx06a(sd);
	const struct imx06a_mode *mode;
	struct v4l2_mbus_framefmt *format;

	mode = &imx06a_image_modes[imx06a->img_mode_idx];

	if (!mode) {
		dev_err(imx06a->dev, "Invalid frame size: %u-%u\n",
				fmt->format.width, fmt->format.height);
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
	*format = fmt->format;

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		imx06a->cur_mode = mode;
	}
	dev_info(imx06a->dev, "set fmt (%s), %ux%u, code 0x%x\n", fmt->which? "active" : "try", mode->width, mode->height, mode->code);
	return 0;
}

static int imx06a_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	struct v4l2_mbus_framefmt *format = v4l2_subdev_state_get_format(state, 0);;
	int ret = 0;
	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;
		break;
	case V4L2_SEL_TGT_NATIVE_SIZE:
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;
		break;
	case V4L2_SEL_TGT_CROP_DEFAULT:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = format->width;
		sel->r.height = format->height;
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static const struct v4l2_subdev_pad_ops imx06a_pad_ops = {
	.enum_mbus_code = imx06a_enum_mbus_code,
	.enum_frame_size = imx06a_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = imx06a_set_fmt,
	.get_selection = imx06a_get_selection,
};

static const struct v4l2_subdev_ops imx06a_subdev_ops = {
	.video = &imx06a_video_ops,
	.pad = &imx06a_pad_ops,
};

static int imx06a_entity_init_state(struct v4l2_subdev *subdev,
				    struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.width = 2048,
			.height = 1536,
		},
	};

	imx06a_set_fmt(subdev, state, &fmt);

	return 0;
}

static const struct v4l2_subdev_internal_ops imx06a_internal_ops = {
	.init_state = imx06a_entity_init_state,
};

static const struct media_entity_operations imx06a_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

// ============= driver probe & initialization functions =============

static int imx06a_ctrls_init(struct imx06a *imx06a)
{
	int rtn = 0;

	v4l2_ctrl_handler_init(&imx06a->ctrl_handler, 6);

	v4l2_ctrl_new_std(&imx06a->ctrl_handler, &imx06a_ctrl_ops,
				V4L2_CID_GAIN, 0, 0xffff, 1, 0);
	v4l2_ctrl_new_std(&imx06a->ctrl_handler, &imx06a_ctrl_ops,
				V4L2_CID_EXPOSURE, 0, 0x7fffffff, 1, 0);

	imx06a->link_freq = v4l2_ctrl_new_int_menu(&imx06a->ctrl_handler,
					       &imx06a_ctrl_ops,
					       V4L2_CID_LINK_FREQ,
					       ARRAY_SIZE(imx06a_link_freq) - 1,
					       0, imx06a_link_freq);
	if (imx06a->link_freq)
		imx06a->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_custom(&imx06a->ctrl_handler, &imx06a_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(&imx06a->ctrl_handler, &nlane_cfg, NULL);

	imx06a->subdev.ctrl_handler = &imx06a->ctrl_handler;

	if (imx06a->ctrl_handler.error) {
		dev_err(imx06a->dev, "Control initialization error %d\n",
			imx06a->ctrl_handler.error);
		rtn = imx06a->ctrl_handler.error;
	}

	return rtn;
}

static int imx06a_power_on(struct imx06a *imx06a)
{
	int ret;

	if (!imx06a)
		return -ENODEV;

	if (imx06a->rst_gpio)
		gpiod_set_value_cansleep(imx06a->rst_gpio, 1);
	if (imx06a->pwdn_gpio)
		gpiod_set_value_cansleep(imx06a->pwdn_gpio, 1);

	imx06a->xclk = devm_clk_get(imx06a->dev, "xclk");
	if (IS_ERR_OR_NULL(imx06a->xclk))
	{
		dev_err(imx06a->dev, "Could not get xclk");
		return PTR_ERR(imx06a->xclk);
	}

	ret = clk_prepare_enable(imx06a->xclk);
	if (ret)
	{
		dev_err(imx06a->dev, "Failed to enable clock: %d\n", ret);
		return ret;
	}

	dev_info(imx06a->dev, "imx06a power on\n");

	return 0;
}

static void imx06a_power_off(struct imx06a *imx06a)
{
	if (!imx06a)
		return;

	if (imx06a->rst_gpio)
		gpiod_set_value_cansleep(imx06a->rst_gpio, 0);
	if (imx06a->pwdn_gpio)
		gpiod_set_value_cansleep(imx06a->pwdn_gpio, 0);
	usleep_range(30000, 31000);

	if (!IS_ERR_OR_NULL(imx06a->xclk))
	{
		clk_disable_unprepare(imx06a->xclk);
		devm_clk_put(imx06a->dev, imx06a->xclk);
		imx06a->xclk = NULL;
	}

	dev_err(imx06a->dev, "imx06a power off\n");
}

static int imx06a_power_suspend(struct device *dev)
{
	struct imx06a *imx06a = imx06a_get_from_dev(dev);

	if (!imx06a)
		return 0;

	imx06a_power_off(imx06a);

	return 0;
}

static int imx06a_power_resume(struct device *dev)
{
	struct imx06a *imx06a = imx06a_get_from_dev(dev);
	int ret;

	if (!imx06a)
		return -ENODEV;

	ret = imx06a_power_on(imx06a);
	if (ret)
		return ret;

	return 0;
}

static int imx06a_parse_power(struct imx06a *imx06a)
{
	imx06a->pwdn_gpio = devm_gpiod_get_optional(imx06a->dev, "pwdn", GPIOD_OUT_LOW);
	if (!imx06a->pwdn_gpio)
		dev_err(imx06a->dev, "Failed to get pwdn gpio\n");

	imx06a->rst_gpio = devm_gpiod_get_optional(imx06a->dev, "reset", GPIOD_OUT_LOW);
	if (!imx06a->rst_gpio)
		dev_err(imx06a->dev, "Failed to get reset gpio\n");

	return 0;
}

static int imx06a_register_subdev(struct imx06a *imx06a)
{
	int ret = 0;

	v4l2_i2c_subdev_init(&imx06a->subdev, imx06a->client, &imx06a_subdev_ops);

	imx06a->subdev.internal_ops = &imx06a_internal_ops;
	imx06a->subdev.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	imx06a->subdev.dev = &imx06a->client->dev;
	imx06a->subdev.entity.ops = &imx06a_subdev_entity_ops;
	imx06a->subdev.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	imx06a->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&imx06a->subdev.entity, 1, &imx06a->pad);
	if (ret < 0)
	{
		dev_err(imx06a->dev, "media entity pads init error %d\n", ret);
		return ret;
	}

	ret = v4l2_subdev_init_finalize(&imx06a->subdev);
	if (ret < 0)
	{
		dev_err(imx06a->dev, "subdev initialization error %d\n", ret);
		goto free_entity;
	}

	ret = v4l2_async_register_subdev(&imx06a->subdev);
	if (ret < 0)
	{
		dev_err(imx06a->dev, "v4l2 async register subdev error %d\n", ret);
		goto free_subdev;
	}
	dev_info(imx06a->dev, "imx06a register subdev okk\n");
	return 0;
free_subdev:
	v4l2_subdev_cleanup(&imx06a->subdev);
free_entity:
	media_entity_cleanup(&imx06a->subdev.entity);
	return ret;
}

static int imx06a_sensor_id(struct imx06a *imx06a)
{
	int ret;
	u16 id;
	u8 val;

	ret = imx06a_read_reg(imx06a, 0x0016, &val);
	if (ret)
		return ret;
	id = (u16)val << 8;

	ret = imx06a_read_reg(imx06a, 0x0017, &val);
	if (ret)
		return ret;
	id |= val;

	if (id != IMX06A_ID)
	{
		dev_err(imx06a->dev,
				"Unsupported chip ID 0x%04x (expect 0x%04x)\n",
				id, IMX06A_ID);
		return -ENODEV;
	}

	dev_info(imx06a->dev, "Detected IMX06A chip ID 0x%04x\n", id);

	return 0;
}

static int imx06a_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct imx06a *imx06a;
	int ret = -EINVAL;

	dev_info(dev, "imx06a_probe start\n");

	imx06a = devm_kzalloc(dev, sizeof(*imx06a), GFP_KERNEL);
	if (!imx06a)
		return -ENOMEM;

	imx06a->dev = dev;
	imx06a->client = client;
	dev_set_drvdata(dev, imx06a);

	imx06a->regmap = devm_regmap_init_i2c(client, &imx06a_regmap_config);
	if (IS_ERR(imx06a->regmap))
	{
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}

	/* Set default mode to max resolution */
	imx06a->img_mode_idx = IMX06A_MODE_SCG_BINNING;
	imx06a->img_mode = SENSOR_IMAGE_SDR;
	imx06a->cur_mode = &imx06a_image_modes[IMX06A_MODE_SCG_BINNING];

	ret = imx06a_parse_power(imx06a);
	if (ret)
	{
		dev_err(imx06a->dev, "Error parse power ctrls error %d\n", ret);
		goto return_err;
	}

	ret = imx06a_ctrls_init(imx06a);
	if (ret)
	{
		dev_err(imx06a->dev, "Error ctrls init error %d\n", ret);
		goto return_err;
	}

	ret = imx06a_power_on(imx06a);
	if (ret)
	{
		dev_err(dev, "Failed to power on for chip ID read: %d\n", ret);
		goto free_ctrl;
	}

	ret = imx06a_sensor_id(imx06a);
	if (ret)
	{
		dev_err(imx06a->dev, "Chip ID check failed: %d\n", ret);
		imx06a_power_off(imx06a);
		goto free_ctrl;
	}

	imx06a_power_off(imx06a);

	ret = imx06a_register_subdev(imx06a);
	if (ret)
	{
		dev_err(imx06a->dev, "Error register subdev error %d\n", ret);
		goto free_ctrl;
	}

	pm_runtime_enable(dev);

	imx06a->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = imx06a->regmap,
			.lock = NULL,
			.name_prefix = "imx06a",
		});

	dev_info(dev, "imx06a_probe okk\n");

	return 0;


free_ctrl:
	v4l2_ctrl_handler_free(&imx06a->ctrl_handler);
return_err:
	return ret;
}

static void imx06a_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx06a *imx06a = to_imx06a(sd);

	aml_sensor_debugfs_remove(imx06a->dbg);
	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	pm_runtime_disable(imx06a->dev);
}

static const struct dev_pm_ops imx06a_pm_ops = {
	SET_RUNTIME_PM_OPS(imx06a_power_suspend, imx06a_power_resume, NULL)};

static const struct of_device_id imx06a_of_match[] = {
	{.compatible = "sony,imx06a"},
	{/* sentinel */}};
MODULE_DEVICE_TABLE(of, imx06a_of_match);

static struct i2c_driver imx06a_i2c_driver = {
	.probe = imx06a_probe,
	.remove = imx06a_remove,
	.driver = {
		.name = "imx06a",
		.pm = &imx06a_pm_ops,
		.of_match_table = of_match_ptr(imx06a_of_match),
	},
};

module_i2c_driver(imx06a_i2c_driver);

MODULE_DESCRIPTION("Sony IMX06A CMOS Image Sensor Driver");
MODULE_AUTHOR("zhiwei.zhang <zhiwei.zhang@amlogic.com>");
MODULE_LICENSE("GPL");
