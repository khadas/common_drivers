// SPDX-License-Identifier: GPL-2.0
/*
 * OmniVision OV13B10 CMOS Image Sensor — V4L2 subdev
 * Layout aligned with ov13855.c.
 * SDR table: ov13b10_10bit_4208x3120_30fps_dphy_regs.h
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

#define OV13B10_REG_STREAM		0x0100
#define OV13B10_REG_SW_RESET		0x0103
#define OV13B10_REG_CHIP_ID_H		0x300a
#define OV13B10_REG_CHIP_ID_M		0x300b
#define OV13B10_REG_CHIP_ID_L		0x300c

#define OV13B10_GAIN			0x3508
#define OV13B10_GAIN_L			0x3509
#define OV13B10_EXPOSURE		0x3501
#define OV13B10_EXPOSURE_L		0x3502

/*
 * 24-bit chip ID from 0x300a..c (MSB..LSB).
 * OV13B10 typical ID: 0x00d850 – confirm with your sensor's datasheet.
 */
#ifndef OV13B10_ID
#define OV13B10_ID			0x560d42
#endif

#ifndef OV13B10_SLAVE_ID
#define OV13B10_SLAVE_ID		0x0010
#endif

#define OV13B10_DEFAULT_LINK_FREQ	1080000000LL
#define OV13B10_VTS_DEF			3264	/* 0x0cc0, 4208x3120 30fps */

#define OV13B10_REG_VTS_H		0x380e
#define OV13B10_REG_VTS_L		0x380f
/* ISP needs 0x30 blank lines to update registers. */
#define OV13B10_VBLANK_MIN		0x30

/* OV13B10 full resolution: 4208 x 3120 (typical 13MP output) */
#define OV13B10_SENSOR_WIDTH		4208U
#define OV13B10_SENSOR_HEIGHT		3120U

struct ov13b10_regval {
	u16 reg;
	u8 val;
};

struct ov13b10_mode {
	u32 width;
	u32 height;
	u32 code;
	bool is_hdr;
	u32 pixel_rate;
	u32 link_freq_index;
	u32 hblank;
	const struct ov13b10_regval *data;
	u32 data_size;
};

struct ov13b10 {
	struct device *dev;
	struct clk *xclk;
	struct regmap *regmap;

	struct i2c_client *client;
	struct v4l2_subdev sd;
	struct v4l2_fwnode_endpoint ep;
	struct media_pad pad;
	struct v4l2_mbus_framefmt current_format;
	enum sensor_image_mode img_mode;
	const struct ov13b10_mode *current_mode;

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

struct ov13b10_pixfmt {
	u32 code;
	u32 min_width;
	u32 max_width;
	u32 min_height;
	u32 max_height;
};

static uint width = OV13B10_SENSOR_WIDTH;
static uint height = OV13B10_SENSOR_HEIGHT;

module_param(width, uint, 0444);
module_param(height, uint, 0444);

static struct ov13b10_pixfmt ov13b10_formats[] = {
	{ MEDIA_BUS_FMT_SBGGR10_1X10, 4208, 4208, 3120, 3120 },
	{ MEDIA_BUS_FMT_SBGGR10_1X10, 4208, 4208, 3120, 3120 },
};

static const struct regmap_config ov13b10_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

#include "ov13b10_10bit_4208x3120_30fps_dphy_regs.h"

static const s64 ov13b10_link_freq[] = {
	OV13B10_DEFAULT_LINK_FREQ,
};

/* HDR mode reuses the same init table until a separate HDR init is added */
static struct ov13b10_mode ov13b10_sdr_modes[] = {
	{
		.width = 4208,
		.height = 3120,
		.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		.is_hdr = false,
		.data = ov13b10_10bit_4208x3120_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(ov13b10_10bit_4208x3120_30fps_dphy_regs),
		.pixel_rate = 840000000,	/* adjust based on actual PLL config */
		.hblank = 1100,			/* adjust based on timing */
		.link_freq_index = 0,
	},
};

static struct ov13b10_mode ov13b10_hdr_modes[] = {
	{
		.width = 4208,
		.height = 3120,
		.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		.is_hdr = true,
		.data = ov13b10_10bit_4208x3120_30fps_dphy_regs,
		.data_size = ARRAY_SIZE(ov13b10_10bit_4208x3120_30fps_dphy_regs),
		.pixel_rate = 840000000,
		.hblank = 1100,
		.link_freq_index = 0,
	},
};

static inline struct ov13b10 *to_ov13b10(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct ov13b10, sd);
}

static inline int ov13b10_read_reg(struct ov13b10 *ov13b10, u16 addr, u8 *value)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(ov13b10->regmap, addr, &regval);
	if (ret) {
		dev_err(ov13b10->dev, "I2C read failed reg 0x%04x ret %d\n", addr, ret);
		return ret;
	}
	*value = regval & 0xff;
	return 0;
}

static int ov13b10_write_reg(struct ov13b10 *ov13b10, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(ov13b10->regmap, addr, value);
		if (!ret)
			break;
	}
	if (ret)
		dev_err(ov13b10->dev, "I2C write failed reg 0x%04x ret %d\n", addr, ret);
	return ret;
}

static int ov13b10_set_register_array(struct ov13b10 *ov13b10,
				      const struct ov13b10_regval *settings,
				      unsigned int num_settings)
{
	int ret;
	unsigned int i;

	for (i = 0; i < num_settings; i++, settings++) {
		ret = ov13b10_write_reg(ov13b10, settings->reg, settings->val);
		if (ret < 0)
			return ret;
		usleep_range(500, 1000);
	}
	return 0;
}

static int ov13b10_clamp_vblank(struct ov13b10 *ov13b10)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!ov13b10->current_mode)
		return 0;

	ret = ov13b10_read_reg(ov13b10, OV13B10_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = ov13b10_read_reg(ov13b10, OV13B10_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > ov13b10->current_mode->height) ?
		 vts - ov13b10->current_mode->height : 0;
	if (vblank >= OV13B10_VBLANK_MIN)
		return 0;

	min_vts = ov13b10->current_mode->height + OV13B10_VBLANK_MIN;
	ret = ov13b10_write_reg(ov13b10, OV13B10_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov13b10_write_reg(ov13b10, OV13B10_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(ov13b10->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV13B10_VBLANK_MIN, min_vts);
	return 0;
}

static const u16 again_table_1[16] = {
	0x0, 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70,
	0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0
};
static const u16 again_table_2[8] = {
	0x0, 0x20, 0x40, 0x60, 0x80, 0xA0, 0xC0, 0xE0
};
static const u16 again_table_3[4] = {
	0x0, 0x40, 0x80, 0xC0
};

static int ov13b10_set_gain(struct ov13b10 *ov13b10, u32 value)
{
	int ret;
	int i;
	u8 value_H = (value >> 8) & 0xff;
	u8 value_L = value & 0xff;

	if (value_H == 1) {
		for (i = 0; i < 15; i++) {
			if (value_L < ((again_table_1[i] + again_table_1[i + 1]) / 2)) {
				value_L = again_table_1[i];
				break;
			}
			if (value_L <= again_table_1[i + 1]) {
				value_L = again_table_1[i + 1];
				break;
			}
		}
		if (value_L > again_table_1[15])
			value_L = again_table_1[15];
	} else if (value_H > 1 && value_H < 4) {
		for (i = 0; i < 7; i++) {
			if (value_L < ((again_table_2[i] + again_table_2[i + 1]) / 2)) {
				value_L = again_table_2[i];
				break;
			}
			if (value_L <= again_table_2[i + 1]) {
				value_L = again_table_2[i + 1];
				break;
			}
		}
		if (value_L > again_table_2[7])
			value_L = again_table_2[7];
	} else if (value_H >= 4 && value_H < 8) {
		for (i = 0; i < 3; i++) {
			if (value_L < ((again_table_3[i] + again_table_3[i + 1]) / 2)) {
				value_L = again_table_3[i];
				break;
			}
			if (value_L <= again_table_3[i + 1]) {
				value_L = again_table_3[i + 1];
				break;
			}
		}
		if (value_L > again_table_3[3])
			value_L = again_table_3[3];
	} else if (value_H >= 8 && value_H <= 0x0F) {
		value_L = (value_L < (0x80 / 2)) ? 0 : 0x80;
	} else {
		dev_err(ov13b10->dev, "Wrong gain value 0x%x\n", value);
	}

	ret = ov13b10_write_reg(ov13b10, OV13B10_GAIN, value_H);
	if (ret)
		return ret;
	ret = ov13b10_write_reg(ov13b10, OV13B10_GAIN_L, value_L);
	if (!ret)
		ov13b10_clamp_vblank(ov13b10);
	return ret;
}

static int ov13b10_set_exposure(struct ov13b10 *ov13b10, u32 value)
{
	int ret;

	ret = ov13b10_write_reg(ov13b10, OV13B10_EXPOSURE, (value >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov13b10_write_reg(ov13b10, OV13B10_EXPOSURE_L, value & 0xff);
	if (!ret)
		ov13b10_clamp_vblank(ov13b10);
	return ret;
}

static int ov13b10_set_vts(struct ov13b10 *ov13b10, u32 value)
{
	int ret;
	u8 vts_h = (value >> 8) & 0x7f;
	u8 vts_l = value & 0xff;

	ret = ov13b10_write_reg(ov13b10, OV13B10_REG_VTS_H, vts_h);
	if (ret)
		return ret;
	return ov13b10_write_reg(ov13b10, OV13B10_REG_VTS_L, vts_l);
}

static int ov13b10_stop_streaming(struct ov13b10 *ov13b10)
{
	return ov13b10_write_reg(ov13b10, OV13B10_REG_STREAM, 0x00);
}

static int ov13b10_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov13b10 *ov13b10 = container_of(ctrl->handler, struct ov13b10, ctrls);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov13b10_set_gain(ov13b10, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = ov13b10_set_exposure(ov13b10, ctrl->val);
		break;
	case V4L2_CID_HBLANK:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		ov13b10->img_mode = ctrl->val;
		break;
	case V4L2_CID_HFLIP:
	case V4L2_CID_VFLIP:
		break;
	case V4L2_CID_AML_VTS:
		ret = ov13b10_set_vts(ov13b10, ctrl->val);
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static const struct v4l2_ctrl_ops ov13b10_ctrl_ops = {
	.s_ctrl = ov13b10_set_ctrl,
};

static int ov13b10_enum_mbus_code(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(ov13b10_formats))
		return -EINVAL;
	code->code = ov13b10_formats[code->index].code;
	return 0;
}

static int ov13b10_enum_frame_size(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(ov13b10_formats))
		return -EINVAL;

	ov13b10_formats[fse->index].min_width = width;
	ov13b10_formats[fse->index].min_height = height;
	ov13b10_formats[fse->index].max_width = width;
	ov13b10_formats[fse->index].max_height = height;

	fse->min_width = ov13b10_formats[fse->index].min_width;
	fse->min_height = ov13b10_formats[fse->index].min_height;
	fse->max_width = ov13b10_formats[fse->index].max_width;
	fse->max_height = ov13b10_formats[fse->index].max_height;
	return 0;
}

static int ov13b10_set_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *state,
			   struct v4l2_subdev_format *fmt)
{
	struct ov13b10 *ov13b10 = to_ov13b10(sd);
	const struct ov13b10_mode *mode;
	struct v4l2_mbus_framefmt *format;

	ov13b10_sdr_modes[0].width = width;
	ov13b10_sdr_modes[0].height = height;
	ov13b10_hdr_modes[0].width = width;
	ov13b10_hdr_modes[0].height = height;

	if (ov13b10->img_mode == SENSOR_IMAGE_SDR) {
		mode = v4l2_find_nearest_size(ov13b10_sdr_modes,
					      ARRAY_SIZE(ov13b10_sdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else if (ov13b10->img_mode == SENSOR_IMAGE_HDR_VC_INFO) {
		mode = v4l2_find_nearest_size(ov13b10_hdr_modes,
					      ARRAY_SIZE(ov13b10_hdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else {
		return -EINVAL;
	}

	fmt->format.width = ALIGN_DOWN(mode->width, 64);
	fmt->format.height = mode->height;
	fmt->format.code = mode->code;
	fmt->format.field = V4L2_FIELD_NONE;
	fmt->format.colorspace = V4L2_COLORSPACE_RAW;
	fmt->format.ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->format.quantization = V4L2_QUANTIZATION_FULL_RANGE;
	fmt->format.xfer_func = V4L2_XFER_FUNC_NONE;

	format = v4l2_subdev_state_get_format(state, 0);
	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		ov13b10->current_mode = mode;
		__v4l2_ctrl_s_ctrl(ov13b10->link_freq, mode->link_freq_index);
		__v4l2_ctrl_s_ctrl_int64(ov13b10->pixel_rate, mode->pixel_rate);
		__v4l2_ctrl_s_ctrl(ov13b10->hblank, mode->hblank);
	}
	*format = fmt->format;
	return 0;
}

static int ov13b10_get_selection(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_selection *sel)
{
	struct v4l2_mbus_framefmt *format;

	format = v4l2_subdev_state_get_format(state, 0);
	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
	case V4L2_SEL_TGT_NATIVE_SIZE:
	case V4L2_SEL_TGT_CROP_BOUNDS:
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

static int ov13b10_start_streaming(struct ov13b10 *ov13b10)
{
	int ret;

	ret = ov13b10_set_register_array(ov13b10, ov13b10->current_mode->data,
					 ov13b10->current_mode->data_size);
	if (ret < 0) {
		dev_err(ov13b10->dev, "Could not set mode registers\n");
		return ret;
	}
	usleep_range(1000, 2000);
	return ov13b10_write_reg(ov13b10, OV13B10_REG_STREAM, 0x01);
}

static int ov13b10_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov13b10 *ov13b10 = to_ov13b10(sd);
	int ret = 0;

	if (enable) {
		ret = pm_runtime_get_sync(ov13b10->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(ov13b10->dev);
			return ret;
		}
		ret = ov13b10_start_streaming(ov13b10);
		if (ret) {
			pm_runtime_put(ov13b10->dev);
			return ret;
		}
	} else {
		ov13b10_stop_streaming(ov13b10);
		pm_runtime_put(ov13b10->dev);
	}
	return ret;
}

static int ov13b10_power_on(struct ov13b10 *ov13b10)
{
	int ret;

	if (!ov13b10)
		return -ENODEV;

	ov13b10->xclk = devm_clk_get(ov13b10->dev, "xclk");
	if (IS_ERR_OR_NULL(ov13b10->xclk)) {
		dev_err(ov13b10->dev, "Failed to get xclk\n");
		return PTR_ERR(ov13b10->xclk);
	}

	ret = clk_prepare_enable(ov13b10->xclk);
	if (ret < 0) {
		dev_err(ov13b10->dev, "set xclk fail: %d\n", ret);
		return ret;
	}

	usleep_range(30000, 31000);

	if (ov13b10->rst_gpio)
		gpiod_set_value_cansleep(ov13b10->rst_gpio, 1);
	if (ov13b10->pwdn_gpio)
		gpiod_set_value_cansleep(ov13b10->pwdn_gpio, 1);

	dev_err(ov13b10->dev, "ov13b10 power on\n");

	return 0;
}

static void ov13b10_power_off(struct ov13b10 *ov13b10)
{
	if (!IS_ERR_OR_NULL(ov13b10->xclk)) {
		clk_disable_unprepare(ov13b10->xclk);
		devm_clk_put(ov13b10->dev, ov13b10->xclk);
		ov13b10->xclk = NULL;
	}
	dev_err(ov13b10->dev, "ov13b10 power off\n");
}

static struct ov13b10 *ov13b10_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_ov13b10(sd);

	return dev_get_drvdata(dev);
}

static int ov13b10_power_suspend(struct device *dev)
{
	struct ov13b10 *ov13b10 = ov13b10_get_from_dev(dev);

	if (!ov13b10)
		return 0;

	ov13b10_power_off(ov13b10);

	return 0;
}

static int ov13b10_power_resume(struct device *dev)
{
	struct ov13b10 *ov13b10 = ov13b10_get_from_dev(dev);

	if (!ov13b10)
		return -ENODEV;

	return ov13b10_power_on(ov13b10);
}

static const struct dev_pm_ops ov13b10_pm_ops = {
	SET_RUNTIME_PM_OPS(ov13b10_power_suspend, ov13b10_power_resume, NULL)
};

static int ov13b10_entity_init_state(struct v4l2_subdev *subdev, struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.width = OV13B10_SENSOR_WIDTH,
			.height = OV13B10_SENSOR_HEIGHT,
		},
	};

	return ov13b10_set_fmt(subdev, state, &fmt);
}

static const struct v4l2_subdev_video_ops ov13b10_video_ops = {
	.s_stream = ov13b10_set_stream,
};

static const struct v4l2_subdev_pad_ops ov13b10_pad_ops = {
	.enum_mbus_code = ov13b10_enum_mbus_code,
	.enum_frame_size = ov13b10_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = ov13b10_set_fmt,
	.get_selection = ov13b10_get_selection,
};

static const struct v4l2_subdev_ops ov13b10_subdev_ops = {
	.video = &ov13b10_video_ops,
	.pad = &ov13b10_pad_ops,
};

static const struct v4l2_subdev_internal_ops ov13b10_internal_ops = {
	.init_state = ov13b10_entity_init_state,
};

static const struct media_entity_operations ov13b10_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_ctrl_config ov13b10_image_mode_cfg = {
	.ops = &ov13b10_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "OV13B10 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config ov13b10_vts_cfg = {
	.ops = &ov13b10_ctrl_ops,
	.id = V4L2_CID_AML_VTS,
	.name = "sensor vts",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = 1,
	.max = 0xffff,
	.step = 1,
	.def = OV13B10_VTS_DEF,
};

static int ov13b10_ctrls_init(struct ov13b10 *ov13b10)
{
	int err;

	v4l2_ctrl_handler_init(&ov13b10->ctrls, 9);
	v4l2_ctrl_new_std(&ov13b10->ctrls, &ov13b10_ctrl_ops, V4L2_CID_GAIN, 0, 0xffff, 1, 0);
	v4l2_ctrl_new_std(&ov13b10->ctrls, &ov13b10_ctrl_ops, V4L2_CID_EXPOSURE, 0, 0xffff, 1, 0);
	ov13b10->link_freq = v4l2_ctrl_new_int_menu(&ov13b10->ctrls, &ov13b10_ctrl_ops,
						    V4L2_CID_LINK_FREQ,
						    ARRAY_SIZE(ov13b10_link_freq) - 1, 0,
						    ov13b10_link_freq);
	if (ov13b10->link_freq)
		ov13b10->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ov13b10->pixel_rate = v4l2_ctrl_new_std(&ov13b10->ctrls, &ov13b10_ctrl_ops,
						V4L2_CID_PIXEL_RATE, 1, INT_MAX, 1,
						ov13b10_sdr_modes[0].pixel_rate);
	ov13b10->hblank = v4l2_ctrl_new_std(&ov13b10->ctrls, &ov13b10_ctrl_ops,
					    V4L2_CID_HBLANK, 1, INT_MAX, 1,
					    ov13b10_sdr_modes[0].hblank);
	ov13b10->hflip = v4l2_ctrl_new_std(&ov13b10->ctrls, &ov13b10_ctrl_ops,
					   V4L2_CID_HFLIP, 0, 1, 1, 0);
	ov13b10->vflip = v4l2_ctrl_new_std(&ov13b10->ctrls, &ov13b10_ctrl_ops,
					   V4L2_CID_VFLIP, 0, 1, 1, 0);
	v4l2_ctrl_cluster(2, &ov13b10->hflip);
	v4l2_ctrl_new_custom(&ov13b10->ctrls, &ov13b10_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(&ov13b10->ctrls, &ov13b10_vts_cfg, NULL);
	ov13b10->sd.ctrl_handler = &ov13b10->ctrls;
	if (ov13b10->ctrls.error) {
		err = ov13b10->ctrls.error;
		return err;
	}
	return 0;
}

static int ov13b10_parse_mclk(struct ov13b10 *ov13b10)
{
	return 0;
}

static int ov13b10_parse_power(struct ov13b10 *ov13b10)
{
	dev_err(ov13b10->dev, "ov13b10_parse_power");
	ov13b10->pwdn_gpio = devm_gpiod_get_optional(ov13b10->dev, "pwdn", GPIOD_OUT_LOW);
	ov13b10->rst_gpio = devm_gpiod_get_optional(ov13b10->dev, "reset", GPIOD_OUT_LOW);

	gpiod_set_value_cansleep(ov13b10->rst_gpio, 1);
	gpiod_set_value_cansleep(ov13b10->pwdn_gpio, 1);
	return 0;
}

static int ov13b10_parse_endpoint(struct ov13b10 *ov13b10)
{
	int rtn = 0;
	struct fwnode_handle *endpoint;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(ov13b10->dev), NULL);
	if (!endpoint) {
		dev_err(ov13b10->dev, "Endpoint node not found\n");
		return -EINVAL;
	}

	rtn = v4l2_fwnode_endpoint_alloc_parse(endpoint, &ov13b10->ep);
	fwnode_handle_put(endpoint);
	if (rtn) {
		dev_err(ov13b10->dev, "Parsing endpoint node failed\n");
		rtn = -EINVAL;
		goto err_return;
	}

	if (!ov13b10->ep.nr_of_link_frequencies) {
		dev_err(ov13b10->dev, "link-frequency property not found in DT\n");
		rtn = -EINVAL;
		goto err_free;
	}
	dev_err(ov13b10->dev, "link frequency %llu\n", ov13b10->ep.link_frequencies[0]);

	/* Only CSI2 is supported for now */
	if (ov13b10->ep.bus_type != V4L2_MBUS_CSI2_DPHY) {
		dev_err(ov13b10->dev, "Unsupported bus type, should be CSI2\n");
		rtn = -EINVAL;
		goto err_free;
	}

	return rtn;

err_free:
	v4l2_fwnode_endpoint_free(&ov13b10->ep);
err_return:
	return rtn;
}

static int ov13b10_sensor_id(struct ov13b10 *ov13b10)
{
	int ret;
	u32 id = 0;
	u8 val;

	ret = ov13b10_read_reg(ov13b10, OV13B10_REG_CHIP_ID_H, &val);
	if (ret)
		return ret;
	id |= (u32)val << 16;
	printk("OV13B10_REG_CHIP_ID_H:%x \n",val);
	ret = ov13b10_read_reg(ov13b10, OV13B10_REG_CHIP_ID_M, &val);
	if (ret)
		return ret;
	id |= (u32)val << 8;
	printk("OV13B10_REG_CHIP_ID_M:%x \n",val);
	ret = ov13b10_read_reg(ov13b10, OV13B10_REG_CHIP_ID_L, &val);
	if (ret)
		return ret;
	printk("OV13B10_REG_CHIP_ID_L:%x \n",val);
	id |= val;

	printk("id:%x    \n",id);

	if (id != OV13B10_ID) {
		dev_err(ov13b10->dev,
			"Unsupported chip ID 0x%06x (expect 0x%06x)\n",
			id, OV13B10_ID);
		return -ENODEV;
	}

	dev_info(ov13b10->dev, "Detected OV13B10 chip ID 0x%06x\n", id);

	return 0;
}

static int ov13b10_register_subdev(struct ov13b10 *ov13b10)
{
	int ret;

	v4l2_i2c_subdev_init(&ov13b10->sd, ov13b10->client, &ov13b10_subdev_ops);
	ov13b10->sd.internal_ops = &ov13b10_internal_ops;
	ov13b10->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ov13b10->sd.dev = &ov13b10->client->dev;
	ov13b10->sd.entity.ops = &ov13b10_subdev_entity_ops;
	ov13b10->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ov13b10->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&ov13b10->sd.entity, 1, &ov13b10->pad);
	if (ret < 0)
		return ret;
	ret = v4l2_subdev_init_finalize(&ov13b10->sd);
	if (ret < 0) {
		media_entity_cleanup(&ov13b10->sd.entity);
		return ret;
	}
	ret = v4l2_async_register_subdev(&ov13b10->sd);
	if (ret < 0) {
		media_entity_cleanup(&ov13b10->sd.entity);
		return ret;
	}
	return 0;
}

static int ov13b10_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ov13b10 *ov13b10;
	int ret = -EINVAL;
//	int i = 0;

	dev_info(dev, "ov13b10_probe start\n");
	ov13b10 = devm_kzalloc(dev, sizeof(*ov13b10), GFP_KERNEL);
	if (!ov13b10)
		return -ENOMEM;
	ov13b10->dev = dev;
	ov13b10->client = client;
	dev_set_drvdata(dev, ov13b10);
	ov13b10->client->addr = 0x36;	/* adjust if different */
	ov13b10->img_mode = SENSOR_IMAGE_SDR;
	ov13b10->regmap = devm_regmap_init_i2c(client, &ov13b10_regmap_config);
	if (IS_ERR(ov13b10->regmap))
		return PTR_ERR(ov13b10->regmap);

	ret = ov13b10_parse_endpoint(ov13b10);
	if (ret) {
		dev_err(dev, "endpoint parse failed\n");
		return ret;
	}
	ov13b10->current_mode = &ov13b10_sdr_modes[0];
	ret = ov13b10_parse_mclk(ov13b10);
	if (ret)
		goto free_ep;
	ret = ov13b10_parse_power(ov13b10);
	if (ret)
		goto free_ep;
	ret = ov13b10_ctrls_init(ov13b10);
	if (ret)
		goto free_ctrls;

	ret = ov13b10_power_on(ov13b10);
	if (ret) {
		dev_err(dev, "Failed to power on for chip ID read: %d\n", ret);
		ov13b10_power_off(ov13b10);
		goto free_ctrls;
	}

//	for(i=0;i<10000;i++)
	{
		ret = ov13b10_sensor_id(ov13b10);
	}
	if (ret) {
		dev_err(ov13b10->dev, "Chip ID check failed: %d\n", ret);
		ov13b10_power_off(ov13b10);
		goto free_ctrls;
	}

	ov13b10_power_off(ov13b10);

	ret = ov13b10_register_subdev(ov13b10);
	if (ret)
		goto free_ctrls;

	pm_runtime_enable(dev);

	v4l2_fwnode_endpoint_free(&ov13b10->ep);

	ov13b10->dbg = aml_sensor_debugfs_create(
		(&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = ov13b10->regmap,
			.lock = NULL,
			.name_prefix = "ov13b10",
		}));

	dev_info(dev, "ov13b10_probe ok\n");

	return 0;

free_ctrls:
	v4l2_ctrl_handler_free(&ov13b10->ctrls);
free_ep:
	v4l2_fwnode_endpoint_free(&ov13b10->ep);
	return ret;
}

static void ov13b10_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov13b10 *ov13b10 = to_ov13b10(sd);

	aml_sensor_debugfs_remove(ov13b10->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);
	pm_runtime_disable(ov13b10->dev);
}

static const struct of_device_id ov13b10_of_match[] = {
	{ .compatible = "ovti,ov13b10" },
	{ .compatible = "omnivision,ov13b10" },
	{ .compatible = "ov,ov13b10" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov13b10_of_match);

static struct i2c_driver ov13b10_i2c_driver = {
	.probe = ov13b10_probe,
	.remove = ov13b10_remove,
	.driver = {
		.name = "ov13b10",
		.pm = &ov13b10_pm_ops,
		.of_match_table = of_match_ptr(ov13b10_of_match),
	},
};

module_i2c_driver(ov13b10_i2c_driver);

MODULE_DESCRIPTION("OmniVision OV13B10 sensor (V4L2, imx415-style)");
MODULE_LICENSE("GPL");