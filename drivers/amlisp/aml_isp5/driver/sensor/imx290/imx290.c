// SPDX-License-Identifier: GPL-2.0
/*
 * Sony IMX290 CMOS Image Sensor Driver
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

#define IMX290_STANDBY 0x3000
#define IMX290_REGHOLD 0x3001
#define IMX290_XMSTA 0x3002
#define IMX290_GAIN 0x3014
#define IMX290_EXPOSURE 0x3020
#define IMX290_EXPOSURE_SHS2 0x3024

#define IMX290_DEFAULT_LINK_FREQ 222750000

/*
 * Model ID (16-bit): read MSB @ 0x348f then LSB @ 0x348e (IMX290 path), or
 * MSB @ 0x301e / LSB @ 0x301f (IMX307-compatible path). Override via Makefile
 * ccflags if your silicon reports different values.
 */
#ifndef IMX290_ID
#define IMX290_ID		0x0290
#endif
#ifndef IMX290_SUB_ID
#define IMX290_SUB_ID		0xb507
#endif

#define IMX290_PIXEL_ARRAY_WIDTH			1945
#define IMX290_PIXEL_ARRAY_HEIGHT			1097
#define IMX290_PIXEL_ARRAY_MARGIN_LEFT			12
#define IMX290_PIXEL_ARRAY_MARGIN_RIGHT			13
#define IMX290_PIXEL_ARRAY_MARGIN_TOP			8
#define IMX290_PIXEL_ARRAY_MARGIN_BOTTOM		9
#define IMX290_PIXEL_ARRAY_RECORDING_WIDTH		1920
#define IMX290_PIXEL_ARRAY_RECORDING_HEIGHT		1080
#define IMX290_REG_VMAX				0x3018
/* ISP needs 0x30 blank lines to update registers. */
#define IMX290_VBLANK_MIN			0x30

struct imx290_regval {
	u16 reg;
	u8 val;
};

struct imx290_mode {
	u32 width;
	u32 height;
	u32 code;
	bool is_hdr;
	u32 pixel_rate;
	u32 link_freq_index;
	u32 hblank;

	const struct imx290_regval *data;
	u32 data_size;
};

struct imx290 {
	struct device *dev;
	struct clk *xclk;
	struct clk *mclk_pll;
	struct clk *mclk_pre;
	struct regmap *regmap;
	void __iomem *base;

	struct i2c_client *client;
	struct v4l2_subdev sd;
	struct v4l2_fwnode_endpoint ep;
	struct media_pad pad;
	struct v4l2_mbus_framefmt current_format;
	enum sensor_image_mode img_mode;
	const struct imx290_mode *current_mode;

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

struct imx290_pixfmt {
	u32 code;
	u32 min_width;
	u32 max_width;
	u32 min_height;
	u32 max_height;
};

static uint width = 1920;
static uint height = 1080;

module_param(width, uint, S_IRUGO);
module_param(height, uint, S_IRUGO);

struct imx290_pixfmt imx290_formats[] = {
	{ MEDIA_BUS_FMT_SRGGB12_1X12, 1920, 1920, 1080, 1080 },
	{ MEDIA_BUS_FMT_SRGGB10_1X10, 1920, 1920, 1080, 1080 },
};

static const struct regmap_config imx290_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

static const struct imx290_regval imx290_1080p_sdr_settings[] = {
	{0x3000, 0x01},
	{0x3005, 0x01},
	{0x3007, 0x00},
	{0x3009, 0x12},
	{0x300a, 0xF0},
	{0x300B, 0x00},
	{0x300c, 0x00},
	{0x300F, 0x00},
	{0x3010, 0x21},
	{0x3012, 0x64},
	{0x3013, 0x00},
	{0x3014, 0x00},
	{0x3016, 0x09},
	{0x3018, 0x65},
	{0x3019, 0x04},
	{0x301a, 0x00},
	{0x301b, 0x00},
	{0x301c, 0x30},
	{0x301d, 0x11},
	{0x3020, 0xc2},
	{0x3021, 0x01},
	{0x3022, 0x00},
	{0x3024, 0x00},
	{0x3025, 0x00},
	{0x3026, 0x00},
	{0x3030, 0x00},
	{0x3031, 0x00},
	{0x3032, 0x00},
	{0x3045, 0x01},
	{0x3046, 0xe1},
	{0x304b, 0x00},
	{0x305C, 0x18},
	{0x305D, 0x03},
	{0x305E, 0x20},
	{0x305F, 0x01},
	{0x3070, 0x02},
	{0x3071, 0x11},
	{0x309B, 0x10},
	{0x309C, 0x22},
	{0x30A2, 0x02},
	{0x30A6, 0x20},
	{0x30A8, 0x20},
	{0x30AA, 0x20},
	{0x30AC, 0x20},
	{0x30B0, 0x43},
	{0x3106, 0x00},
	{0x3119, 0x9e},
	{0x311c, 0x1e},
	{0x311e, 0x08},
	{0x3128, 0x05},
	{0x3129, 0x00},
	{0x313D, 0x83},
	{0x3150, 0x03},
	{0x315E, 0x1A},
	{0x3164, 0x1A},
	{0x317C, 0x00},
	{0x317E, 0x00},
	{0x31EC, 0x0E},
	{0x32B8, 0x50},
	{0x32B9, 0x10},
	{0x32BA, 0x00},
	{0x32BB, 0x04},
	{0x32C8, 0x50},
	{0x32C9, 0x10},
	{0x32CA, 0x00},
	{0x32CB, 0x04},
	{0x332C, 0xD3},
	{0x332D, 0x10},
	{0x332E, 0x0D},
	{0x3358, 0x06},
	{0x3359, 0xE1},
	{0x335A, 0x11},
	{0x3360, 0x1E},
	{0x3361, 0x61},
	{0x3362, 0x10},
	{0x33B0, 0x50},
	{0x33B2, 0x1A},
	{0x33B3, 0x04},
	{0x3405, 0x20},
	{0x3407, 0x03},
	{0x3414, 0x0A},
	{0x3415, 0x01},
	{0x3418, 0x49},
	{0x3419, 0x04},
	{0x3441, 0x0C},
	{0x3442, 0x0C},
	{0x3443, 0x03},
	{0x3444, 0x20},
	{0x3445, 0x25},
	{0x3446, 0x47},
	{0x3447, 0x00},
	{0x3448, 0x1F},
	{0x3449, 0x00},
	{0x344A, 0x17},
	{0x344B, 0x00},
	{0x344C, 0x0F},
	{0x344D, 0x00},
	{0x344E, 0x17},
	{0x344F, 0x00},
	{0x3450, 0x47},
	{0x3451, 0x00},
	{0x3452, 0x0F},
	{0x3453, 0x00},
	{0x3454, 0x0F},
	{0x3455, 0x00},
	{0x3472, 0x9C},
	{0x3473, 0x07},
	{0x347B, 0x24},
	{0x3480, 0x49},
	{0x3002, 0x00},
	{0x3049, 0x0A},
};

static const struct imx290_regval imx290_1080p_hdr_settings[] = {
	{0x3000, 0x01}, // # standby
	{0x3005, 0x00}, //  12Bit, 0x00,10Bit;
	{0x3007, 0x40}, // VREVERSE & HREVERSE & WINMODE
	{0x3009, 0x11}, // FRSEL=30fps + HCG, same as MBP imx290_wdr_1080p30_2to1_init
	{0x300A, 0x3C}, // BLKLEVEL
	{0x300C, 0x11},
	{0x3011, 0x0A}, //  Change after reset;
	{0x3014, 0x02}, //  Gain
	{0x3018, 0xB8}, //  VMAX[7:0]
	{0x3019, 0x05}, //  VMAX[15:8]
	{0x301A, 0x00}, //  VMAX[16]
	{0x301C, 0xEC}, //  HMAX[7:0]	   0x14a0->25fps;
	{0x301D, 0x07}, //  HMAX[15:8]	   0x1130->30fps;
	{0x3020, 0x02}, //  SHS1
	{0x3021, 0x00},
	{0x3022, 0x00},
	{0x3024, 0x53}, //  SHS2
	{0x3025, 0x04},
	{0x3026, 0x00},
	{0x3030, 0xE1}, //  RHS1
	{0x3031, 0x00},
	{0x3032, 0x00},
	{0x303A, 0x08},
	{0x303C, 0x04}, //  WINPV
	{0x303D, 0x00},
	{0x303E, 0x41}, //  WINWV
	{0x303F, 0x04},
	{0x3045, 0x05}, //  DOLSCDEN & DOLSYDINFOEN & HINFOEN
	{0x3046, 0x00}, //  OPORTSE & ODBIT
	{0x304B, 0x0A}, //  XVSOUTSEL & XHSOUTSEL
	{0x305C, 0x18}, //  INCKSEL1,1080P,CSI-2,37.125MHz;74.25MHz->0x0C
	{0x305D, 0x03}, //  INCKSEL2,1080P,CSI-2,37.125MHz;74.25MHz->0x03
	{0x305E, 0x20}, //  INCKSEL3,1080P,CSI-2,37.125MHz;74.25MHz->0x10
	{0x305F, 0x01}, //  INCKSEL4,1080P,CSI-2,37.125MHz;74.25MHz->0x01
	{0x309E, 0x4A},
	{0x309F, 0x4A},
	{0x3106, 0x11},
	{0x311C, 0x0E},
	{0x3128, 0x04},
	{0x3129, 0x1D}, //  ADBIT1,12Bit;0x1D->10Bit;
	{0x313B, 0x41},
	{0x315E, 0x1A}, //  INCKSEL5,1080P,CSI-2,37.125MHz;74.25MHz->0x1B
	{0x3164, 0x1A}, //  INCKSEL6,1080P,CSI-2,37.125MHz;74.25MHz->0x1B
	{0x317C, 0x12}, //  ADBIT2,12Bit;0x12->10Bit;
	{0x31EC, 0x37}, //  ADBIT3,12Bit;0x37->10Bit;
	{0x3405, 0x10}, //  REPETITION
	{0x3407, 0x03},
	{0x3414, 0x00},
	{0x3415, 0x00},
	{0x3418, 0x7A}, //  Y_OUT_SIZE
	{0x3419, 0x09}, //  Y_OUT_SIZE
	{0x3441, 0x0A}, //  CSI_DT_FMT 10Bit
	{0x3442, 0x0A},
	{0x3443, 0x03}, //  CSI_LANE_MODE MIPI 4CH
	{0x3444, 0x20}, //  EXTCK_FREQ
	{0x3445, 0x25},
	{0x3446, 0x57},
	{0x3447, 0x00},
	{0x3448, 0x37},
	{0x3449, 0x00},
	{0x344A, 0x1F}, //  THSPREPARE
	{0x344B, 0x00},
	{0x344C, 0x1F},
	{0x344D, 0x00},
	{0x344E, 0x1F}, //  THSTRAIL
	{0x344F, 0x00},
	{0x3450, 0x77}, //  TCLKZERO
	{0x3451, 0x00},
	{0x3452, 0x1F}, //  TCLKPREPARE
	{0x3453, 0x00},
	{0x3454, 0x17}, //  TIPX
	{0x3455, 0x00},
	{0x3472, 0xA0}, //  X_OUT_SIZE
	{0x3473, 0x07},
	{0x347B, 0x23},
	{0x3480, 0x49}, //  INCKSEL7,1080P,CSI-2,37.125MHz;74.25MHz->0x92

	{0x3002, 0x00},
	{0x304b, 0x0a},
};

/* supported link frequencies */
static const s64 imx290_link_freq[] = {
	IMX290_DEFAULT_LINK_FREQ,
};

/* Mode configs */
static struct imx290_mode imx290_sdr_modes[] = {
	{
		.width = 1920,
		.height = 1080,
		.code = MEDIA_BUS_FMT_SRGGB12_1X12,
		.is_hdr = false,
		.data = imx290_1080p_sdr_settings,
		.data_size = ARRAY_SIZE(imx290_1080p_sdr_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
	},
};

static struct imx290_mode imx290_hdr_modes[] = {
	{
		.width = 1920,
		.height = 1080,
		.code = MEDIA_BUS_FMT_SRGGB10_1X10,
		.is_hdr = true,
		.data = imx290_1080p_hdr_settings,
		.data_size = ARRAY_SIZE(imx290_1080p_hdr_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
	},
};

static inline struct imx290 *to_imx290(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct imx290, sd);
}

static inline int imx290_read_reg(struct imx290 *imx290, u16 addr, u8 *value)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(imx290->regmap, addr, &regval);
	if (ret) {
		dev_err(imx290->dev,
			"I2C read failed for addr: %x, ret %d\n", addr, ret);
		return ret;
	}

	*value = regval & 0xff;

	return 0;
}

static int imx290_write_reg(struct imx290 *imx290, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(imx290->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(imx290->dev,
			"I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int imx290_set_register_array(struct imx290 *imx290,
				     const struct imx290_regval *settings,
				     unsigned int num_settings)
{
	int ret;

	for (unsigned int i = 0; i < num_settings; ++i, ++settings) {
		ret = imx290_write_reg(imx290, settings->reg, settings->val);
		if (ret < 0)
			return ret;

		/* Settle time is 10ms for all registers */
		msleep(1);
	}

	return 0;
}

static int imx290_write_buffered_reg(struct imx290 *imx290, u16 address_low,
				     u8 nr_regs, u32 value)
{
	int ret;

	ret = imx290_write_reg(imx290, IMX290_REGHOLD, 0x01);
	if (ret) {
		dev_err(imx290->dev, "Error setting hold register\n");
		return ret;
	}

	for (unsigned int i = 0; i < nr_regs; i++) {
		ret = imx290_write_reg(imx290, address_low + i,
				       (u8)(value >> (i * 8)));
		if (ret) {
			dev_err(imx290->dev, "Error writing buffered registers\n");
			return ret;
		}
	}

	ret = imx290_write_reg(imx290, IMX290_REGHOLD, 0x00);
	if (ret) {
		dev_err(imx290->dev, "Error setting hold register\n");
		return ret;
	}

	return ret;
}

static int imx290_clamp_vblank(struct imx290 *imx290)
{
	u8 b0, b1, b2;
	u32 vmax, vblank, min_vmax;
	int ret;

	if (!imx290->current_mode)
		return 0;

	ret = imx290_read_reg(imx290, IMX290_REG_VMAX, &b0);
	if (ret)
		return ret;
	ret = imx290_read_reg(imx290, IMX290_REG_VMAX + 1, &b1);
	if (ret)
		return ret;
	ret = imx290_read_reg(imx290, IMX290_REG_VMAX + 2, &b2);
	if (ret)
		return ret;

	vmax = b0 | ((u32)b1 << 8) | (((u32)b2 & 0x0f) << 16);
	vblank = (vmax > imx290->current_mode->height) ?
		 vmax - imx290->current_mode->height : 0;
	if (vblank >= IMX290_VBLANK_MIN)
		return 0;

	min_vmax = imx290->current_mode->height + IMX290_VBLANK_MIN;
	ret = imx290_write_reg(imx290, IMX290_REG_VMAX, min_vmax & 0xff);
	if (ret)
		return ret;
	ret = imx290_write_reg(imx290, IMX290_REG_VMAX + 1, (min_vmax >> 8) & 0xff);
	if (ret)
		return ret;
	ret = imx290_write_reg(imx290, IMX290_REG_VMAX + 2, (min_vmax >> 16) & 0x0f);
	if (ret)
		return ret;

	dev_info(imx290->dev, "vblank 0x%x below min 0x%x, vmax clamped to 0x%x\n",
		 vblank, IMX290_VBLANK_MIN, min_vmax);
	return 0;
}

static int imx290_set_gain(struct imx290 *imx290, u32 value)
{
	int ret;

	ret = imx290_write_buffered_reg(imx290, IMX290_GAIN, 1, value);
	if (ret)
		dev_err(imx290->dev, "Unable to write gain\n");
	else
		imx290_clamp_vblank(imx290);

	return ret;
}

static int imx290_set_exposure(struct imx290 *imx290, u32 value)
{
	int ret;
	u32 shs1 = value & 0xffff;
	u32 shs2 = (value >> 16) & 0xffff;

	ret = imx290_write_buffered_reg(imx290, IMX290_EXPOSURE, 2, shs1);
	if (ret) {
		dev_err(imx290->dev, "Unable to write exposure 0x%x, ret %d\n",
			shs1, ret);
		return ret;
	}

	if (imx290->img_mode != SENSOR_IMAGE_SDR) {
		ret = imx290_write_buffered_reg(imx290, IMX290_EXPOSURE_SHS2, 2, shs2);
		if (ret) {
			dev_err(imx290->dev, "Unable to write exposure SHS2 0x%x, ret %d\n",
				shs2, ret);
			return ret;
		}
	}

	imx290_clamp_vblank(imx290);
	return 0;
}


/* Stop streaming */
static int imx290_stop_streaming(struct imx290 *imx290)
{
	int ret;

	ret = imx290_write_reg(imx290, IMX290_STANDBY, 0x01);
	if (ret < 0)
		return ret;

	return 0;
}

static int imx290_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx290 *imx290 = container_of(ctrl->handler,
					     struct imx290, ctrls);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = imx290_set_gain(imx290, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = imx290_set_exposure(imx290, ctrl->val);
		break;
	case V4L2_CID_HBLANK:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		imx290->img_mode = ctrl->val;
		break;
	case V4L2_CID_SENSOR_FPS:
		// only support get fps now, todo: set fps
		break;
	case V4L2_CID_HFLIP:
	case V4L2_CID_VFLIP:
		break;
	default:
		dev_err(imx290->dev, "Error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static const struct v4l2_ctrl_ops imx290_ctrl_ops = {
	.s_ctrl = imx290_set_ctrl,
};

static int imx290_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(imx290_formats))
		return -EINVAL;

	code->code = imx290_formats[code->index].code;

	return 0;
}

static int imx290_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(imx290_formats))
		return -EINVAL;

	imx290_formats[fse->index].min_width = width;
	imx290_formats[fse->index].min_height = height;
	imx290_formats[fse->index].max_width = width;
	imx290_formats[fse->index].max_height = height;

	fse->min_width = imx290_formats[fse->index].min_width;
	fse->min_height = imx290_formats[fse->index].min_height;
	fse->max_width = imx290_formats[fse->index].max_width;
	fse->max_height = imx290_formats[fse->index].max_height;

	return 0;
}

static int imx290_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct imx290 *imx290 = to_imx290(sd);
	const struct imx290_mode *mode;
	struct v4l2_mbus_framefmt *format;

	imx290_sdr_modes[0].width = width;
	imx290_sdr_modes[0].height = height;
	imx290_hdr_modes[0].width = width;
	imx290_hdr_modes[0].height = height;

	if (imx290->img_mode == SENSOR_IMAGE_SDR) {
		mode = v4l2_find_nearest_size(imx290_sdr_modes,
					      ARRAY_SIZE(imx290_sdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else if (imx290->img_mode == SENSOR_IMAGE_HDR_LINE_INFO) {
		mode = v4l2_find_nearest_size(imx290_hdr_modes,
					      ARRAY_SIZE(imx290_hdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else {
		dev_err(imx290->dev, "Invalid image mode: %u\n", imx290->img_mode);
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
		imx290->current_mode = mode;

		__v4l2_ctrl_s_ctrl(imx290->link_freq, mode->link_freq_index);
		__v4l2_ctrl_s_ctrl_int64(imx290->pixel_rate, mode->pixel_rate);
		__v4l2_ctrl_s_ctrl(imx290->hblank, mode->hblank);
	}

	*format = fmt->format;

	return 0;
}

static int imx290_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	struct imx290 *imx290 = to_imx290(sd);
	struct v4l2_mbus_framefmt *format;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP: {
		format = v4l2_subdev_state_get_format(state, 0);

		/*
		 * The sensor moves the readout by 1 pixel based on flips to
		 * keep the Bayer order the same.
		 */
		sel->r.top = IMX290_PIXEL_ARRAY_MARGIN_TOP
			   + (height - format->height) / 2
			   + imx290->vflip->val;
		sel->r.left = IMX290_PIXEL_ARRAY_MARGIN_LEFT
			    + (width - format->width) / 2
			    + imx290->hflip->val;
		sel->r.width = format->width;
		sel->r.height = format->height;

		return 0;
	}

	case V4L2_SEL_TGT_NATIVE_SIZE:
	case V4L2_SEL_TGT_CROP_BOUNDS:
		sel->r.top = 0;
		sel->r.left = 0;
		sel->r.width = IMX290_PIXEL_ARRAY_WIDTH;
		sel->r.height = IMX290_PIXEL_ARRAY_HEIGHT;

		return 0;

	case V4L2_SEL_TGT_CROP_DEFAULT:
		sel->r.top = IMX290_PIXEL_ARRAY_MARGIN_TOP;
		sel->r.left = IMX290_PIXEL_ARRAY_MARGIN_LEFT;
		sel->r.width = width;
		sel->r.height = height;

		return 0;

	default:
		return -EINVAL;
	}
}

static void imx290_soft_reset(struct imx290 *imx290)
{
	imx290_write_reg(imx290, 0x3003, 0x01);
}

/* Start streaming */
static int imx290_start_streaming(struct imx290 *imx290)
{
	int ret;

	imx290_soft_reset(imx290);

	/* Apply default values of current mode */
	ret = imx290_set_register_array(imx290, imx290->current_mode->data,
					imx290->current_mode->data_size);
	if (ret < 0) {
		dev_err(imx290->dev, "Could not set current mode\n");
		return ret;
	}

	msleep(1);

	ret = imx290_write_reg(imx290, IMX290_STANDBY, 0x00);
	if (ret < 0)
		return ret;

	dev_info(imx290->dev, "Config %s mode: 0x%x-%u-%u\n",
		 imx290->current_mode->is_hdr ? "hdr" : "sdr",
		 imx290->current_mode->code, imx290->current_mode->width,
		 imx290->current_mode->height);

	return 0;
}

static int imx290_set_stream(struct v4l2_subdev *sd, int enable)
{
	int ret = 0;
	struct imx290 *imx290 = to_imx290(sd);

	if (enable) {
		ret = pm_runtime_get_sync(imx290->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(imx290->dev);
			goto unlock_and_return;
		}

		ret = imx290_start_streaming(imx290);
		if (ret) {
			dev_err(imx290->dev, "Start stream failed\n");
			pm_runtime_put(imx290->dev);
			goto unlock_and_return;
		}

		dev_info(imx290->dev, "stream on\n");
	} else {
		imx290_stop_streaming(imx290);
		pm_runtime_put(imx290->dev);

		dev_info(imx290->dev, "stream off\n");
	}

unlock_and_return:

	return ret;
}

static int imx290_power_on(struct imx290 *imx290)
{
	int ret;

	if (!imx290)
		return -ENODEV;

	if (imx290->rst_gpio)
		gpiod_set_value_cansleep(imx290->rst_gpio, 1);
	if (imx290->pwdn_gpio)
		gpiod_set_value_cansleep(imx290->pwdn_gpio, 1);

	imx290->xclk = devm_clk_get(imx290->dev, "xclk");
	if (IS_ERR_OR_NULL(imx290->xclk)) {
		dev_err(imx290->dev, "Could not get xclk\n");
		return PTR_ERR(imx290->xclk);
	}

	imx290->mclk_pll = devm_clk_get(imx290->dev, "mclk_pll");
	if (IS_ERR_OR_NULL(imx290->mclk_pll)) {
		dev_err(imx290->dev, "Could not get mclk_pll\n");
		return PTR_ERR(imx290->mclk_pll);
	}

	imx290->mclk_pre = devm_clk_get(imx290->dev, "mclk_pre");
	if (IS_ERR_OR_NULL(imx290->mclk_pre)) {
		dev_err(imx290->dev, "Could not get mclk_pre\n");
		return PTR_ERR(imx290->mclk_pre);
	}

	ret = clk_set_rate(imx290->mclk_pll, 2376000000);
	if (ret < 0)
		dev_err(imx290->dev, "set mclk_pll rate %ld, ret %d\n",
			2376000000L, ret);

	ret = clk_set_rate(imx290->mclk_pre, 74250000);
	if (ret < 0)
		dev_err(imx290->dev, "set mclk_pre rate %d, ret %d\n",
			74250000, ret);

	ret = clk_set_rate(imx290->xclk, 37125000);
	if (ret < 0)
		dev_err(imx290->dev, "set xclk rate %d, ret %d\n", 37125000, ret);

	ret = clk_prepare_enable(imx290->xclk);
	if (ret) {
		dev_err(imx290->dev, "Failed to enable clock: %d\n", ret);
		return ret;
	}

	dev_err(imx290->dev, "imx290 power on\n");

	return 0;
}

static void imx290_power_off(struct imx290 *imx290)
{
	if (!imx290)
		return;

	if (imx290->rst_gpio)
		gpiod_set_value_cansleep(imx290->rst_gpio, 0);
	if (imx290->pwdn_gpio)
		gpiod_set_value_cansleep(imx290->pwdn_gpio, 0);
	usleep_range(30000, 31000);

	if (!IS_ERR_OR_NULL(imx290->xclk))
		clk_disable_unprepare(imx290->xclk);

	if (!IS_ERR_OR_NULL(imx290->xclk)) {
		devm_clk_put(imx290->dev, imx290->xclk);
		imx290->xclk = NULL;
	}
	if (!IS_ERR_OR_NULL(imx290->mclk_pll)) {
		devm_clk_put(imx290->dev, imx290->mclk_pll);
		imx290->mclk_pll = NULL;
	}
	if (!IS_ERR_OR_NULL(imx290->mclk_pre)) {
		devm_clk_put(imx290->dev, imx290->mclk_pre);
		imx290->mclk_pre = NULL;
	}
	dev_err(imx290->dev, "imx290 power off\n");
}

static struct imx290 *imx290_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_imx290(sd);

	return dev_get_drvdata(dev);
}

static int imx290_power_suspend(struct device *dev)
{
	struct imx290 *imx290 = imx290_get_from_dev(dev);

	if (!imx290)
		return 0;

	imx290_power_off(imx290);

	return 0;
}

static int imx290_power_resume(struct device *dev)
{
	struct imx290 *imx290 = imx290_get_from_dev(dev);
	int ret;

	if (!imx290)
		return -ENODEV;

	ret = imx290_power_on(imx290);
	if (ret)
		return ret;

	return 0;
}

static const struct dev_pm_ops imx290_pm_ops = {
	SET_RUNTIME_PM_OPS(imx290_power_suspend, imx290_power_resume, NULL)
};

static int imx290_entity_init_state(struct v4l2_subdev *subdev,
				    struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.width = 1920,
			.height = 1080,
		},
	};

	imx290_set_fmt(subdev, state, &fmt);

	return 0;
}

static const struct v4l2_subdev_video_ops imx290_video_ops = {
	.s_stream = imx290_set_stream,
};

static const struct v4l2_subdev_pad_ops imx290_pad_ops = {
	.enum_mbus_code = imx290_enum_mbus_code,
	.enum_frame_size = imx290_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = imx290_set_fmt,
	.get_selection = imx290_get_selection,
};

static const struct v4l2_subdev_ops imx290_subdev_ops = {
	.video = &imx290_video_ops,
	.pad = &imx290_pad_ops,
};

static const struct v4l2_subdev_internal_ops imx290_internal_ops = {
	.init_state = imx290_entity_init_state,
};

static const struct media_entity_operations imx290_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_ctrl_config imx290_image_mode_cfg = {
	.ops = &imx290_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "IMX290 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static const struct v4l2_ctrl_config imx290_fps_cfg = {
	.ops = &imx290_ctrl_ops,
	.id = V4L2_CID_SENSOR_FPS,
	.name = "IMX290 fps",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 1,
	.max = INT_MAX,
	.step = 1,
	.def = 30,
};

static int imx290_ctrls_init(struct imx290 *imx290)
{
	int rtn = 0;

	v4l2_ctrl_handler_init(&imx290->ctrls, 9);

	v4l2_ctrl_new_std(&imx290->ctrls, &imx290_ctrl_ops,
				V4L2_CID_GAIN, 0, 0xF0, 1, 0);
	/* HDR packs (SHS2 << 16) | SHS1; keep within s32. */
	v4l2_ctrl_new_std(&imx290->ctrls, &imx290_ctrl_ops,
				V4L2_CID_EXPOSURE, 0, 0x7fffffff, 1, 0);

	imx290->link_freq = v4l2_ctrl_new_int_menu(&imx290->ctrls,
					       &imx290_ctrl_ops,
					       V4L2_CID_LINK_FREQ,
					       ARRAY_SIZE(imx290_link_freq) - 1,
					       0, imx290_link_freq);
	if (imx290->link_freq)
		imx290->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	imx290->pixel_rate = v4l2_ctrl_new_std(&imx290->ctrls, &imx290_ctrl_ops,
						V4L2_CID_PIXEL_RATE, 1,
						INT_MAX, 1,
						imx290_sdr_modes[0].pixel_rate);

	imx290->hblank = v4l2_ctrl_new_std(&imx290->ctrls, &imx290_ctrl_ops,
						V4L2_CID_HBLANK, 1,
						INT_MAX, 1,
						imx290_sdr_modes[0].hblank);

	imx290->hflip = v4l2_ctrl_new_std(&imx290->ctrls, &imx290_ctrl_ops,
					  V4L2_CID_HFLIP, 0, 1, 1, 0);
	imx290->vflip = v4l2_ctrl_new_std(&imx290->ctrls, &imx290_ctrl_ops,
					  V4L2_CID_VFLIP, 0, 1, 1, 0);
	v4l2_ctrl_cluster(2, &imx290->hflip);

	v4l2_ctrl_new_custom(&imx290->ctrls, &imx290_image_mode_cfg, NULL);
	v4l2_ctrl_new_custom(&imx290->ctrls, &imx290_fps_cfg, NULL);

	imx290->sd.ctrl_handler = &imx290->ctrls;

	if (imx290->ctrls.error) {
		dev_err(imx290->dev, "Control initialization error %d\n",
			imx290->ctrls.error);
		rtn = imx290->ctrls.error;
	}

	return rtn;
}

static int imx290_parse_mclk(struct imx290 *imx290)
{
	(void)imx290;
	return 0;
}

static int imx290_parse_power(struct imx290 *imx290)
{
	imx290->power_gpio = devm_gpiod_get_optional(imx290->dev, "pwr", GPIOD_OUT_LOW);

	imx290->pwdn_gpio = devm_gpiod_get_optional(imx290->dev, "pwdn", GPIOD_OUT_LOW);
	if (!imx290->pwdn_gpio)
		dev_err(imx290->dev, "Failed to get pwdn gpio\n");

	imx290->rst_gpio = devm_gpiod_get_optional(imx290->dev, "reset", GPIOD_OUT_LOW);
	if (!imx290->rst_gpio)
		dev_err(imx290->dev, "Failed to get reset gpio\n");

	return 0;
}

static int imx290_parse_endpoint(struct imx290 *imx290)
{
	int rtn = 0;
	struct fwnode_handle *endpoint;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(imx290->dev), NULL);
	if (!endpoint) {
		dev_err(imx290->dev, "Endpoint node not found\n");
		return -EINVAL;
	}

	rtn = v4l2_fwnode_endpoint_alloc_parse(endpoint, &imx290->ep);
	fwnode_handle_put(endpoint);
	if (rtn) {
		dev_err(imx290->dev, "Parsing endpoint node failed\n");
		rtn = -EINVAL;
		goto err_return;
	}

	if (!imx290->ep.nr_of_link_frequencies) {
		dev_err(imx290->dev, "link-frequency property not found in DT\n");
		rtn = -EINVAL;
		goto err_free;
	}

	if (imx290->ep.link_frequencies[0] != IMX290_DEFAULT_LINK_FREQ) {
		dev_err(imx290->dev, "Unsupported link frequency\n");
		rtn = -EINVAL;
		goto err_free;
	}

	/* Only CSI2 is supported for now */
	if (imx290->ep.bus_type != V4L2_MBUS_CSI2_DPHY) {
		dev_err(imx290->dev, "Unsupported bus type, should be CSI2\n");
		rtn = -EINVAL;
		goto err_free;
	}

	return rtn;

err_free:
	v4l2_fwnode_endpoint_free(&imx290->ep);
err_return:
	return rtn;
}

static int imx290_register_subdev(struct imx290 *imx290)
{
	int ret;

	v4l2_i2c_subdev_init(&imx290->sd, imx290->client, &imx290_subdev_ops);

	imx290->sd.internal_ops = &imx290_internal_ops;
	imx290->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	imx290->sd.dev = &imx290->client->dev;
	imx290->sd.entity.ops = &imx290_subdev_entity_ops;
	imx290->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	imx290->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&imx290->sd.entity, 1, &imx290->pad);
	if (ret < 0) {
		dev_err(imx290->dev, "Could not register media entity\n");
		return ret;
	}

	ret = v4l2_subdev_init_finalize(&imx290->sd);
	if (ret < 0) {
		dev_err(imx290->dev, "subdev initialization error %d\n", ret);
		return ret;
	}

	ret = v4l2_async_register_subdev(&imx290->sd);
	if (ret < 0) {
		dev_err(imx290->dev, "Could not register v4l2 device\n");
		return ret;
	}

	return 0;
}

static int imx290_sensor_id(struct imx290 *imx290)
{
	int ret;
	u16 id;
	u8 val;

	ret = imx290_read_reg(imx290, 0x348f, &val);
	if (ret)
		return ret;
	id = (u16)val << 8;

	ret = imx290_read_reg(imx290, 0x348e, &val);
	if (ret)
		return ret;
	id |= val;

	if (id == IMX290_ID) {
		dev_info(imx290->dev, "Detected chip ID 0x%04x (IMX290 path)\n", id);
		return 0;
	}

	ret = imx290_read_reg(imx290, 0x301e, &val);
	if (ret)
		return ret;
	id = (u16)val << 8;

	ret = imx290_read_reg(imx290, 0x301f, &val);
	if (ret)
		return ret;
	id |= val;

	if (id != IMX290_SUB_ID) {
		dev_err(imx290->dev,
			"Unsupported chip ID 0x%04x (expect 0x%04x or 0x%04x)\n",
			id, IMX290_ID, IMX290_SUB_ID);
		return -ENODEV;
	}

	dev_info(imx290->dev, "Detected chip ID 0x%04x (IMX307-compatible path)\n", id);

	return 0;
}

static int imx290_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct imx290 *imx290;
	int ret = -EINVAL;

	dev_info(dev, "imx290_probe start\n");

	imx290 = devm_kzalloc(dev, sizeof(*imx290), GFP_KERNEL);
	if (!imx290)
		return -ENOMEM;

	imx290->dev = dev;
	imx290->client = client;
	dev_set_drvdata(dev, imx290);

	imx290->regmap = devm_regmap_init_i2c(client, &imx290_regmap_config);
	if (IS_ERR(imx290->regmap)) {
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}

	ret = imx290_parse_endpoint(imx290);
	if (ret) {
		dev_err(imx290->dev, "Error parse endpoint\n");
		goto return_err;
	}

	/* Set default mode to max resolution */
	imx290->current_mode = &imx290_sdr_modes[0];

	/* get system clock (xclk) */
	ret = imx290_parse_mclk(imx290);
	if (ret) {
		dev_err(imx290->dev, "Error parse mclk\n");
		goto free_err;
	}

	ret = imx290_parse_power(imx290);
	if (ret) {
		dev_err(imx290->dev, "Error parse power ctrls\n");
		goto free_err;
	}

	ret = imx290_ctrls_init(imx290);
	if (ret) {
		dev_err(imx290->dev, "Error ctrls init\n");
		goto free_ctrl;
	}

	ret = imx290_power_on(imx290);
	if (ret) {
		dev_err(dev, "Failed to power on for chip ID read: %d\n", ret);
		goto free_ctrl;
	}

	ret = imx290_sensor_id(imx290);
	if (ret) {
		dev_err(imx290->dev, "Chip ID check failed: %d\n", ret);
		imx290_power_off(imx290);
		goto free_ctrl;
	}

	imx290_power_off(imx290);

	ret = imx290_register_subdev(imx290);
	if (ret) {
		dev_err(imx290->dev, "Error register subdev\n");
		goto free_entity;
	}

	pm_runtime_enable(dev);

	v4l2_fwnode_endpoint_free(&imx290->ep);

	imx290->dbg = aml_sensor_debugfs_create(
		&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = imx290->regmap,
			.lock = NULL,
			.name_prefix = "imx290",
		});

	dev_info(dev, "imx290_probe okk\n");

	return 0;

free_entity:
	media_entity_cleanup(&imx290->sd.entity);
free_ctrl:
	v4l2_ctrl_handler_free(&imx290->ctrls);
free_err:
	v4l2_fwnode_endpoint_free(&imx290->ep);
return_err:
	return ret;
}

static void imx290_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx290 *imx290 = to_imx290(sd);

	aml_sensor_debugfs_remove(imx290->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	pm_runtime_disable(imx290->dev);
}

static const struct of_device_id imx290_of_match[] = {
	{ .compatible = "sony,imx290" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, imx290_of_match);

static struct i2c_driver imx290_i2c_driver = {
	.probe  = imx290_probe,
	.remove = imx290_remove,
	.driver = {
		.name  = "imx290",
		.pm = &imx290_pm_ops,
		.of_match_table = of_match_ptr(imx290_of_match),
	},
};

module_i2c_driver(imx290_i2c_driver);

MODULE_DESCRIPTION("Sony IMX290 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");
