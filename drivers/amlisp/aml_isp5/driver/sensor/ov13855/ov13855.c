// SPDX-License-Identifier: GPL-2.0
/*
 * OmniVision OV13855 CMOS Image Sensor — V4L2 subdev
 * (Layout aligned with imx415.c; register table from amlogic aml_ov13855.h)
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

#define OV13855_REG_STREAM		0x0100
#define OV13855_REG_SW_RESET		0x0103
#define OV13855_REG_CHIP_ID_H		0x300a
#define OV13855_REG_CHIP_ID_M		0x300b
#define OV13855_REG_CHIP_ID_L		0x300c

/*
 * 24-bit chip ID from 0x300a..c (MSB..LSB). Override via ccflags if needed.
 * OV13855_SLAVE_ID: documented 8-bit I2C address; regmap uses client->addr (probe may override).
 */
#ifndef OV13855_ID
#define OV13855_ID			0x00d855
#endif
#ifndef OV13855_SLAVE_ID
#define OV13855_SLAVE_ID		0x0010
#endif

#define OV13855_REG_VTS_H		0x380e
#define OV13855_REG_VTS_L		0x380f
/* ISP needs 0x30 blank lines to update registers. */
#define OV13855_VBLANK_MIN		0x30

#define OV13855_DEFAULT_LINK_FREQ	1080000000LL

#define OV13855_SENSOR_WIDTH		4224U
#define OV13855_SENSOR_HEIGHT		3136U

#define AML_LENS_I2C_ADDR		0x0c

struct ov13855_regval {
	u16 reg;
	u8 val;
};

struct ov13855_mode {
	u32 width;
	u32 height;
	u32 code;
	bool is_hdr;
	u32 pixel_rate;
	u32 link_freq_index;
	u32 hblank;
	const struct ov13855_regval *data;
	u32 data_size;
};

struct ov13855 {
	struct device *dev;
	struct clk *xclk;
	struct regmap *regmap;

	struct i2c_client *client;
	struct v4l2_subdev sd;
	struct v4l2_fwnode_endpoint ep;
	struct media_pad pad;
	struct v4l2_mbus_framefmt current_format;
	enum sensor_image_mode img_mode;
	const struct ov13855_mode *current_mode;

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

struct ov13855_pixfmt {
	u32 code;
	u32 min_width;
	u32 max_width;
	u32 min_height;
	u32 max_height;
};

static uint width = OV13855_SENSOR_WIDTH;
static uint height = OV13855_SENSOR_HEIGHT;

module_param(width, uint, 0444);
module_param(height, uint, 0444);

static struct ov13855_pixfmt ov13855_formats[] = {
	{ MEDIA_BUS_FMT_SBGGR10_1X10, 4224, 4224, 3136, 3136 },
	{ MEDIA_BUS_FMT_SBGGR10_1X10, 4224, 4224, 3136, 3136 },
};

static const struct regmap_config ov13855_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

static const struct ov13855_regval ov13855_4224_3136_regs[] = {
	{0x0103, 0x01},
	{0x0300, 0x02},
	{0x0301, 0x00},
	{0x0302, 0x5a},
	{0x0303, 0x00},
	{0x0304, 0x00},
	{0x0305, 0x01},
	{0x030b, 0x06},
	{0x030c, 0x02},
	{0x030d, 0x88},
	{0x0312, 0x11},
	{0x3022, 0x01},
	{0x3012, 0x40},
	{0x3013, 0x72},
	{0x3016, 0x72},
	{0x301b, 0xF0},
	{0x301f, 0xd0},
	{0x3106, 0x15},
	{0x3107, 0x23},
	{0x3500, 0x00},
	{0x3501, 0x80},
	{0x3502, 0x00},
	{0x3508, 0x02},
	{0x3509, 0x00},
	{0x350a, 0x00},
	{0x350e, 0x00},
	{0x3510, 0x00},
	{0x3511, 0x02},
	{0x3512, 0x00},
	{0x3600, 0x2b},
	{0x3601, 0x52},
	{0x3602, 0x60},
	{0x3612, 0x05},
	{0x3613, 0xa4},
	{0x3620, 0x80},
	{0x3621, 0x10},
	{0x3622, 0x30},
	{0x3624, 0x1c},
	{0x3640, 0x10},
	{0x3641, 0x70},
	{0x3660, 0x04},
	{0x3661, 0x80},
	{0x3662, 0x12},
	{0x3664, 0x73},
	{0x3665, 0xa7},
	{0x366e, 0xff},
	{0x366f, 0xf4},
	{0x3674, 0x00},
	{0x3679, 0x0c},
	{0x367f, 0x01},
	{0x3680, 0x0c},
	{0x3681, 0x50},
	{0x3682, 0x50},
	{0x3683, 0xa9},
	{0x3684, 0xa9},
	{0x3706, 0x40},
	{0x3709, 0x5f},
	{0x3714, 0x24},
	{0x371a, 0x3e},
	{0x3737, 0x04},
	{0x3738, 0xcc},
	{0x3739, 0x12},
	{0x373d, 0x26},
	{0x3764, 0x20},
	{0x3765, 0x20},
	{0x37a1, 0x36},
	{0x37a8, 0x3b},
	{0x37ab, 0x31},
	{0x37c2, 0x04},
	{0x37c3, 0xf1},
	{0x37c5, 0x00},
	{0x37d8, 0x03},
	{0x37d9, 0x0c},
	{0x37da, 0xc2},
	{0x37dc, 0x02},
	{0x37e0, 0x00},
	{0x37e1, 0x0a},
	{0x37e2, 0x14},
	{0x37e3, 0x04},
	{0x37e4, 0x2A},
	{0x37e5, 0x03},
	{0x37e6, 0x04},
	{0x3800, 0x00},
	{0x3801, 0x00},
	{0x3802, 0x00},
	{0x3803, 0x08},
	{0x3804, 0x10},
	{0x3805, 0x9f},
	{0x3806, 0x0c},
	{0x3807, 0x57},
	{0x3808, 0x10},
	{0x3809, 0x80},
	{0x380a, 0x0c},
	{0x380b, 0x40},
	{0x380c, 0x04},
	{0x380d, 0x62},
	{0x380e, 0x0c},
	{0x380f, 0xa0},
	{0x3811, 0x10},
	{0x3813, 0x08},
	{0x3814, 0x01},
	{0x3815, 0x01},
	{0x3816, 0x01},
	{0x3817, 0x01},
	{0x3820, 0xa8},
	{0x3821, 0x00},
	{0x3822, 0xd2},
	{0x3823, 0x18},
	{0x3826, 0x11},
	{0x3827, 0x1c},
	{0x3829, 0x03},
	{0x3832, 0x00},
	{0x3c80, 0x00},
	{0x3c87, 0x01},
	{0x3c8c, 0x19},
	{0x3c8d, 0x1c},
	{0x3c90, 0x00},
	{0x3c91, 0x00},
	{0x3c92, 0x00},
	{0x3c93, 0x00},
	{0x3c94, 0x40},
	{0x3c95, 0x54},
	{0x3c96, 0x34},
	{0x3c97, 0x04},
	{0x3c98, 0x00},
	{0x3d8c, 0x73},
	{0x3d8d, 0xc0},
	{0x3f00, 0x0b},
	{0x3f03, 0x00},
	{0x4001, 0xe0},
	{0x4008, 0x00},
	{0x4009, 0x0f},
	{0x4011, 0xf0},
	{0x4017, 0x08},
	{0x4050, 0x04},
	{0x4051, 0x0b},
	{0x4052, 0x00},
	{0x4053, 0x80},
	{0x4054, 0x00},
	{0x4055, 0x80},
	{0x4056, 0x00},
	{0x4057, 0x80},
	{0x4058, 0x00},
	{0x4059, 0x80},
	{0x405e, 0x00},
	{0x4500, 0x07},
	{0x4503, 0x00},
	{0x450a, 0x04},
	{0x4800, 0x60},
	{0x4809, 0x04},
	{0x480c, 0x12},
	{0x481f, 0x30},
	{0x4833, 0x10},
	{0x4837, 0x0e},
	{0x4902, 0x01},
	{0x4d00, 0x03},
	{0x4d01, 0xc9},
	{0x4d02, 0xbc},
	{0x4d03, 0xd7},
	{0x4d04, 0xf0},
	{0x4d05, 0xa2},
	{0x5000, 0xfd},
	{0x5001, 0x0d},
	{0x5040, 0x39},
	{0x5041, 0x10},
	{0x5042, 0x10},
	{0x5043, 0x84},
	{0x5044, 0x62},
	{0x5180, 0x00},
	{0x5181, 0x10},
	{0x5182, 0x02},
	{0x5183, 0x0f},
	{0x5200, 0x1b},
	{0x520b, 0x07},
	{0x520c, 0x0f},
	{0x5300, 0x04},
	{0x5301, 0x0C},
	{0x5302, 0x0C},
	{0x5303, 0x0f},
	{0x5304, 0x00},
	{0x5305, 0x70},
	{0x5306, 0x00},
	{0x5307, 0x80},
	{0x5308, 0x00},
	{0x5309, 0xa5},
	{0x530a, 0x00},
	{0x530b, 0xd3},
	{0x530c, 0x00},
	{0x530d, 0xf0},
	{0x530e, 0x01},
	{0x530f, 0x10},
	{0x5310, 0x01},
	{0x5311, 0x20},
	{0x5312, 0x01},
	{0x5313, 0x20},
	{0x5314, 0x01},
	{0x5315, 0x20},
	{0x5316, 0x08},
	{0x5317, 0x08},
	{0x5318, 0x10},
	{0x5319, 0x88},
	{0x531a, 0x88},
	{0x531b, 0xa9},
	{0x531c, 0xaa},
	{0x531d, 0x0a},
	{0x5405, 0x02},
	{0x5406, 0x67},
	{0x5407, 0x01},
	{0x5408, 0x4a},
};

static const s64 ov13855_link_freq[] = {
	OV13855_DEFAULT_LINK_FREQ,
};

/* HDR mode reuses the same init table until a separate HDR init is added */
static struct ov13855_mode ov13855_sdr_modes[] = {
	{
		.width = 4224,
		.height = 3136,
		.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		.is_hdr = false,
		.data = ov13855_4224_3136_regs,
		.data_size = ARRAY_SIZE(ov13855_4224_3136_regs),
		.pixel_rate = 864000000,
		.hblank = 1122,
		.link_freq_index = 0,
	},
};

static struct ov13855_mode ov13855_hdr_modes[] = {
	{
		.width = 4224,
		.height = 3136,
		.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		.is_hdr = true,
		.data = ov13855_4224_3136_regs,
		.data_size = ARRAY_SIZE(ov13855_4224_3136_regs),
		.pixel_rate = 864000000,
		.hblank = 1122,
		.link_freq_index = 0,
	},
};

static inline struct ov13855 *to_ov13855(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct ov13855, sd);
}
static inline int ov13855_read_reg(struct ov13855 *ov13855, u16 addr, u8 *value)
{
	unsigned int regval;
	int ret;

	ret = regmap_read(ov13855->regmap, addr, &regval);
	if (ret) {
		dev_err(ov13855->dev, "I2C read failed reg 0x%04x ret %d\n", addr, ret);
		return ret;
	}
	*value = regval & 0xff;
	return 0;
}

static int ov13855_write_reg(struct ov13855 *ov13855, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(ov13855->regmap, addr, value);
		if (!ret)
			break;
	}
	if (ret)
		dev_err(ov13855->dev, "I2C write failed reg 0x%04x ret %d\n", addr, ret);
	return ret;
}

static int ov13855_set_register_array(struct ov13855 *ov13855,
				      const struct ov13855_regval *settings,
				      unsigned int num_settings)
{
	int ret;
	unsigned int i;

	for (i = 0; i < num_settings; i++, settings++) {
		ret = ov13855_write_reg(ov13855, settings->reg, settings->val);
		if (ret < 0)
			return ret;
		usleep_range(500, 1000);
	}
	return 0;
}

static int ov13855_clamp_vblank(struct ov13855 *ov13855)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!ov13855->current_mode)
		return 0;

	ret = ov13855_read_reg(ov13855, OV13855_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = ov13855_read_reg(ov13855, OV13855_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > ov13855->current_mode->height) ?
		 vts - ov13855->current_mode->height : 0;
	if (vblank >= OV13855_VBLANK_MIN)
		return 0;

	min_vts = ov13855->current_mode->height + OV13855_VBLANK_MIN;
	ret = ov13855_write_reg(ov13855, OV13855_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov13855_write_reg(ov13855, OV13855_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(ov13855->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV13855_VBLANK_MIN, min_vts);
	return 0;
}

static int ov13855_set_gain(struct ov13855 *ov13855, u32 value)
{
	int ret;

	ret = ov13855_write_reg(ov13855, 0x3508, (value >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov13855_write_reg(ov13855, 0x3509, value & 0xff);
	if (!ret)
		ov13855_clamp_vblank(ov13855);
	return ret;
}

static int ov13855_set_exposure(struct ov13855 *ov13855, u32 value)
{
	int ret;
	u8 h = (value >> 4) & 0xff;
	u8 l = (value << 4) & 0xf0;

	ret = ov13855_write_reg(ov13855, 0x3501, h);
	if (ret)
		return ret;
	ret = ov13855_write_reg(ov13855, 0x3502, l);
	if (!ret)
		ov13855_clamp_vblank(ov13855);
	return ret;
}

static int ov13855_stop_streaming(struct ov13855 *ov13855)
{
	return ov13855_write_reg(ov13855, OV13855_REG_STREAM, 0x00);
}

static int ov13855_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov13855 *ov13855 = container_of(ctrl->handler, struct ov13855, ctrls);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov13855_set_gain(ov13855, ctrl->val);
		break;
	case V4L2_CID_EXPOSURE:
		ret = ov13855_set_exposure(ov13855, ctrl->val);
		break;
	case V4L2_CID_HBLANK:
		break;
	case V4L2_CID_SENSOR_IMAGE_MODE:
		ov13855->img_mode = ctrl->val;
		break;
	case V4L2_CID_HFLIP:
	case V4L2_CID_VFLIP:
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static const struct v4l2_ctrl_ops ov13855_ctrl_ops = {
	.s_ctrl = ov13855_set_ctrl,
};

static int ov13855_enum_mbus_code(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(ov13855_formats))
		return -EINVAL;
	code->code = ov13855_formats[code->index].code;
	return 0;
}

static int ov13855_enum_frame_size(struct v4l2_subdev *sd,
				   struct v4l2_subdev_state *state,
				   struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(ov13855_formats))
		return -EINVAL;

	ov13855_formats[fse->index].min_width = width;
	ov13855_formats[fse->index].min_height = height;
	ov13855_formats[fse->index].max_width = width;
	ov13855_formats[fse->index].max_height = height;

	fse->min_width = ov13855_formats[fse->index].min_width;
	fse->min_height = ov13855_formats[fse->index].min_height;
	fse->max_width = ov13855_formats[fse->index].max_width;
	fse->max_height = ov13855_formats[fse->index].max_height;
	return 0;
}

static int ov13855_set_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *state,
			   struct v4l2_subdev_format *fmt)
{
	struct ov13855 *ov13855 = to_ov13855(sd);
	const struct ov13855_mode *mode;
	struct v4l2_mbus_framefmt *format;

	ov13855_sdr_modes[0].width = width;
	ov13855_sdr_modes[0].height = height;
	ov13855_hdr_modes[0].width = width;
	ov13855_hdr_modes[0].height = height;

	if (ov13855->img_mode == SENSOR_IMAGE_SDR) {
		mode = v4l2_find_nearest_size(ov13855_sdr_modes,
					      ARRAY_SIZE(ov13855_sdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else if (ov13855->img_mode == SENSOR_IMAGE_HDR_VC_INFO) {
		mode = v4l2_find_nearest_size(ov13855_hdr_modes,
					      ARRAY_SIZE(ov13855_hdr_modes), width, height,
					      fmt->format.width, fmt->format.height);
	} else {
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
		ov13855->current_mode = mode;
		__v4l2_ctrl_s_ctrl(ov13855->link_freq, mode->link_freq_index);
		__v4l2_ctrl_s_ctrl_int64(ov13855->pixel_rate, mode->pixel_rate);
		__v4l2_ctrl_s_ctrl(ov13855->hblank, mode->hblank);
	}
	*format = fmt->format;
	return 0;
}

static int ov13855_get_selection(struct v4l2_subdev *sd,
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

static int ov13855_start_streaming(struct ov13855 *ov13855)
{
	int ret;

	ret = ov13855_set_register_array(ov13855, ov13855->current_mode->data,
					 ov13855->current_mode->data_size);
	if (ret < 0) {
		dev_err(ov13855->dev, "Could not set mode registers\n");
		return ret;
	}
	usleep_range(1000, 2000);
	return ov13855_write_reg(ov13855, OV13855_REG_STREAM, 0x01);
}

static int ov13855_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov13855 *ov13855 = to_ov13855(sd);
	int ret = 0;

	if (enable) {
		ret = pm_runtime_get_sync(ov13855->dev);
		if (ret < 0) {
			pm_runtime_put_noidle(ov13855->dev);
			return ret;
		}
		ret = ov13855_start_streaming(ov13855);
		if (ret) {
			pm_runtime_put(ov13855->dev);
			return ret;
		}
	} else {
		ov13855_stop_streaming(ov13855);
		pm_runtime_put(ov13855->dev);
	}
	return ret;
}

static int ov13855_power_on(struct ov13855 *ov13855)
{
	int ret;

	if (!ov13855)
		return -ENODEV;

	ov13855->xclk = devm_clk_get(ov13855->dev, "xclk");
	if (IS_ERR_OR_NULL(ov13855->xclk)) {
		dev_err(ov13855->dev, "Failed to get xclk\n");
		return PTR_ERR(ov13855->xclk);
	}

	ret = clk_prepare_enable(ov13855->xclk);
	if (ret < 0) {
		dev_err(ov13855->dev, "set xclk fail: %d\n", ret);
		return ret;
	}

	usleep_range(30000, 31000);

	if (ov13855->rst_gpio)
		gpiod_set_value_cansleep(ov13855->rst_gpio, 1);
	if (ov13855->pwdn_gpio)
		gpiod_set_value_cansleep(ov13855->pwdn_gpio, 1);

	dev_err(ov13855->dev, "ov13855 power on\n");

	return 0;
}

static void ov13855_power_off(struct ov13855 *ov13855)
{
#if 0
	if (!ov13855)
		return;

	if (ov13855->rst_gpio)
		gpiod_set_value_cansleep(ov13855->rst_gpio, 0);
	if (ov13855->pwdn_gpio)
		gpiod_set_value_cansleep(ov13855->pwdn_gpio, 0);

	usleep_range(30000, 31000);

	clk_disable_unprepare(ov13855->xclk);
#endif
	if (!IS_ERR_OR_NULL(ov13855->xclk)) {
		clk_disable_unprepare(ov13855->xclk);
		devm_clk_put(ov13855->dev, ov13855->xclk);
		ov13855->xclk = NULL;
	}
	dev_err(ov13855->dev, "ov13855 power off\n");
}

static struct ov13855 *ov13855_get_from_dev(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);

	if (sd)
		return to_ov13855(sd);

	return dev_get_drvdata(dev);
}

static int ov13855_power_suspend(struct device *dev)
{
	struct ov13855 *ov13855 = ov13855_get_from_dev(dev);

	if (!ov13855)
		return 0;

	ov13855_power_off(ov13855);

	return 0;
}

static int ov13855_power_resume(struct device *dev)
{
	struct ov13855 *ov13855 = ov13855_get_from_dev(dev);

	if (!ov13855)
		return -ENODEV;

	return ov13855_power_on(ov13855);
}

static const struct dev_pm_ops ov13855_pm_ops = {
	SET_RUNTIME_PM_OPS(ov13855_power_suspend, ov13855_power_resume, NULL)
};

static int ov13855_entity_init_state(struct v4l2_subdev *subdev, struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = {
			.width = OV13855_SENSOR_WIDTH,
			.height = OV13855_SENSOR_HEIGHT,
		},
	};

	return ov13855_set_fmt(subdev, state, &fmt);
}

static const struct v4l2_subdev_video_ops ov13855_video_ops = {
	.s_stream = ov13855_set_stream,
};

static const struct v4l2_subdev_pad_ops ov13855_pad_ops = {
	.enum_mbus_code = ov13855_enum_mbus_code,
	.enum_frame_size = ov13855_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = ov13855_set_fmt,
	.get_selection = ov13855_get_selection,
};

static const struct v4l2_subdev_ops ov13855_subdev_ops = {
	.video = &ov13855_video_ops,
	.pad = &ov13855_pad_ops,
};

static const struct v4l2_subdev_internal_ops ov13855_internal_ops = {
	.init_state = ov13855_entity_init_state,
};

static const struct media_entity_operations ov13855_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_ctrl_config ov13855_image_mode_cfg = {
	.ops = &ov13855_ctrl_ops,
	.id = V4L2_CID_SENSOR_IMAGE_MODE,
	.name = "OV13855 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = SENSOR_IMAGE_SDR,
	.max = SENSOR_IMAGE_MODE_MAX - 1,
	.step = 1,
	.def = SENSOR_IMAGE_SDR,
};

static int ov13855_ctrls_init(struct ov13855 *ov13855)
{
	int err;

	v4l2_ctrl_handler_init(&ov13855->ctrls, 8);
	v4l2_ctrl_new_std(&ov13855->ctrls, &ov13855_ctrl_ops, V4L2_CID_GAIN, 0, 0xffff, 1, 0);
	v4l2_ctrl_new_std(&ov13855->ctrls, &ov13855_ctrl_ops, V4L2_CID_EXPOSURE, 0, 0xffff, 1, 0);
	ov13855->link_freq = v4l2_ctrl_new_int_menu(&ov13855->ctrls, &ov13855_ctrl_ops,
						   V4L2_CID_LINK_FREQ,
						   ARRAY_SIZE(ov13855_link_freq) - 1, 0,
						   ov13855_link_freq);
	if (ov13855->link_freq)
		ov13855->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ov13855->pixel_rate = v4l2_ctrl_new_std(&ov13855->ctrls, &ov13855_ctrl_ops,
					       V4L2_CID_PIXEL_RATE, 1, INT_MAX, 1,
					       ov13855_sdr_modes[0].pixel_rate);
	ov13855->hblank = v4l2_ctrl_new_std(&ov13855->ctrls, &ov13855_ctrl_ops,
					   V4L2_CID_HBLANK, 1, INT_MAX, 1,
					   ov13855_sdr_modes[0].hblank);
	ov13855->hflip = v4l2_ctrl_new_std(&ov13855->ctrls, &ov13855_ctrl_ops,
					   V4L2_CID_HFLIP, 0, 1, 1, 0);
	ov13855->vflip = v4l2_ctrl_new_std(&ov13855->ctrls, &ov13855_ctrl_ops,
					   V4L2_CID_VFLIP, 0, 1, 1, 0);
	v4l2_ctrl_cluster(2, &ov13855->hflip);
	v4l2_ctrl_new_custom(&ov13855->ctrls, &ov13855_image_mode_cfg, NULL);
	ov13855->sd.ctrl_handler = &ov13855->ctrls;
	if (ov13855->ctrls.error) {
		err = ov13855->ctrls.error;
		return err;
	}
	return 0;
}

static int ov13855_parse_mclk(struct ov13855 *ov13855)
{
	return 0;
}

static int ov13855_parse_power(struct ov13855 *ov13855)
{
	dev_err(ov13855->dev, "ov13855_parse_power");
	//ov13855->power_gpio = devm_gpiod_get_optional(ov13855->dev, "pwr", GPIOD_OUT_LOW);
	ov13855->pwdn_gpio = devm_gpiod_get_optional(ov13855->dev, "pwdn", GPIOD_OUT_LOW);
	ov13855->rst_gpio = devm_gpiod_get_optional(ov13855->dev, "reset", GPIOD_OUT_LOW);

	gpiod_set_value_cansleep(ov13855->rst_gpio, 1);
	gpiod_set_value_cansleep(ov13855->pwdn_gpio, 1);
	return 0;
}

static int ov13855_parse_endpoint(struct ov13855 *ov13855)
{
	int rtn = 0;
	struct fwnode_handle *endpoint;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(ov13855->dev), NULL);
	if (!endpoint) {
		dev_err(ov13855->dev, "Endpoint node not found\n");
		return -EINVAL;
	}

	rtn = v4l2_fwnode_endpoint_alloc_parse(endpoint, &ov13855->ep);
	fwnode_handle_put(endpoint);
	if (rtn) {
		dev_err(ov13855->dev, "Parsing endpoint node failed\n");
		rtn = -EINVAL;
		goto err_return;
	}

	if (!ov13855->ep.nr_of_link_frequencies) {
		dev_err(ov13855->dev, "link-frequency property not found in DT\n");
		rtn = -EINVAL;
		goto err_free;
	}
	dev_err(ov13855->dev, "link frequency %llu\n", ov13855->ep.link_frequencies[0]);

	/* Only CSI2 is supported for now */
	if (ov13855->ep.bus_type != V4L2_MBUS_CSI2_DPHY) {
		dev_err(ov13855->dev, "Unsupported bus type, should be CSI2\n");
		rtn = -EINVAL;
		goto err_free;
	}

	return rtn;

err_free:
	v4l2_fwnode_endpoint_free(&ov13855->ep);
err_return:
	return rtn;
}

static int ov13855_sensor_id(struct ov13855 *ov13855)
{
	int ret;
	u32 id = 0;
	u8 val;

	ret = ov13855_read_reg(ov13855, OV13855_REG_CHIP_ID_H, &val);
	if (ret)
		return ret;
	id |= (u32)val << 16;

	ret = ov13855_read_reg(ov13855, OV13855_REG_CHIP_ID_M, &val);
	if (ret)
		return ret;
	id |= (u32)val << 8;

	ret = ov13855_read_reg(ov13855, OV13855_REG_CHIP_ID_L, &val);
	if (ret)
		return ret;
	id |= val;

	if (id != OV13855_ID) {
		dev_err(ov13855->dev,
			"Unsupported chip ID 0x%06x (expect 0x%06x)\n",
			id, OV13855_ID);
		return -ENODEV;
	}

	dev_info(ov13855->dev, "Detected OV13855 chip ID 0x%06x\n", id);

	return 0;
}

static int ov13855_register_subdev(struct ov13855 *ov13855)
{
	int ret;

	v4l2_i2c_subdev_init(&ov13855->sd, ov13855->client, &ov13855_subdev_ops);
	ov13855->sd.internal_ops = &ov13855_internal_ops;
	ov13855->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ov13855->sd.dev = &ov13855->client->dev;
	ov13855->sd.entity.ops = &ov13855_subdev_entity_ops;
	ov13855->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	ov13855->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&ov13855->sd.entity, 1, &ov13855->pad);
	if (ret < 0)
		return ret;
	ret = v4l2_subdev_init_finalize(&ov13855->sd);
	if (ret < 0) {
		media_entity_cleanup(&ov13855->sd.entity);
		return ret;
	}
	if (i2c_detect(ov13855->client, AML_LENS_I2C_ADDR) == 0) {
		dev_info(ov13855->dev, "lens present, register with lens-focus\n");
		ret = v4l2_async_register_subdev_sensor(&ov13855->sd);
	} else {
		dev_info(ov13855->dev, "no lens, register sensor only\n");
		ret = v4l2_async_register_subdev(&ov13855->sd);
	}
	if (ret < 0) {
		media_entity_cleanup(&ov13855->sd.entity);
		return ret;
	}
	return 0;
}

static int ov13855_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ov13855 *ov13855;
	int ret = -EINVAL;

	dev_info(dev, "ov13855_probe start\n");
	ov13855 = devm_kzalloc(dev, sizeof(*ov13855), GFP_KERNEL);
	if (!ov13855)
		return -ENOMEM;
	ov13855->dev = dev;
	ov13855->client = client;
	dev_set_drvdata(dev, ov13855);
	ov13855->client->addr = 0x36;
	ov13855->img_mode = SENSOR_IMAGE_SDR;
	ov13855->regmap = devm_regmap_init_i2c(client, &ov13855_regmap_config);
	if (IS_ERR(ov13855->regmap))
		return PTR_ERR(ov13855->regmap);

	ret = ov13855_parse_endpoint(ov13855);
	if (ret) {
		dev_err(dev, "endpoint parse failed\n");
		return ret;
	}
	ov13855->current_mode = &ov13855_sdr_modes[0];
	ret = ov13855_parse_mclk(ov13855);
	if (ret)
		goto free_ep;
	ret = ov13855_parse_power(ov13855);
	if (ret)
		goto free_ep;
	ret = ov13855_ctrls_init(ov13855);
	if (ret)
		goto free_ctrls;

	ret = ov13855_power_on(ov13855);
	if (ret) {
		dev_err(dev, "Failed to power on for chip ID read: %d\n", ret);
		ov13855_power_off(ov13855);
		goto free_ctrls;
	}

	ret = ov13855_sensor_id(ov13855);
	if (ret) {
		dev_err(ov13855->dev, "Chip ID check failed: %d\n", ret);
		ov13855_power_off(ov13855);
		goto free_ctrls;
	}

	ov13855_power_off(ov13855);

	ret = ov13855_register_subdev(ov13855);
	if (ret)
		goto free_ctrls;

	pm_runtime_enable(dev);

	v4l2_fwnode_endpoint_free(&ov13855->ep);

	ov13855->dbg = aml_sensor_debugfs_create(
		(&(struct aml_sensor_debugfs_cfg){
			.dev = dev,
			.regmap = ov13855->regmap,
			.lock = NULL,
			.name_prefix = "ov13855",
		}));

	dev_info(dev, "ov13855_probe ok \n");

	return 0;

free_ctrls:
	v4l2_ctrl_handler_free(&ov13855->ctrls);
free_ep:
	v4l2_fwnode_endpoint_free(&ov13855->ep);
	return ret;
}

static void ov13855_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov13855 *ov13855 = to_ov13855(sd);

	aml_sensor_debugfs_remove(ov13855->dbg);
	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);
	pm_runtime_disable(ov13855->dev);
}

static const struct of_device_id ov13855_of_match[] = {
	{ .compatible = "ovti,ov13855" },
	{ .compatible = "omnivision,ov13855" },
	{ .compatible = "ov,ov13855" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov13855_of_match);

static struct i2c_driver ov13855_i2c_driver = {
	.probe = ov13855_probe,
	.remove = ov13855_remove,
	.driver = {
		.name = "ov13855",
		.pm = &ov13855_pm_ops,
		.of_match_table = of_match_ptr(ov13855_of_match),
	},
};

module_i2c_driver(ov13855_i2c_driver);

MODULE_DESCRIPTION("OmniVision OV13855 sensor (V4L2, imx415-style)");
MODULE_LICENSE("GPL");
