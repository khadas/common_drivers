/*
*
* SPDX-License-Identifier: GPL-2.0
*
* Copyright (C) 2020 Amlogic or its affiliates
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; version 2.
* This program is distributed in the hope that it will be useful, but
* WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
* or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
* for more details.
* You should have received a copy of the GNU General Public License along
* with this program; if not, write to the Free Software Foundation, Inc.,
* 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*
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

#include "aml_p1_misc.h"
#include "aml_p1_ov32b40.h"

static const struct ov32b40_pixfmt ov32b40_formats[] = {
	{MEDIA_BUS_FMT_SBGGR10_1X10, 640, 640, 480, 480},
};

static const struct regmap_config ov32b40_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

static const s64 ov32b40_link_freq[] = {
	OV32B40_DEFAULT_LINK_FREQ,
};

static const struct v4l2_ctrl_ops ov32b40_ctrl_ops = {
	.s_ctrl = ov32b40_set_ctrl,
};

static const struct v4l2_ctrl_config fps_cfg = {
	.ops = &ov32b40_ctrl_ops,
	.id = V4L2_CID_AML_USER_FPS,
	.name = "sensor ov32b40 fps",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 60,
	.step = 1,
	.def = 30,
};

static const struct v4l2_ctrl_config strobe_cfg = {
	.ops = &ov32b40_ctrl_ops,
	.id = V4L2_CID_AML_STROBE,
	.name = "sensor ov32b40 strobe",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 0,
};

static const struct v4l2_ctrl_config role_cfg = {
	.ops = &ov32b40_ctrl_ops,
	.id = V4L2_CID_AML_ROLE,
	.name = "sensor ov32b40 role",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 0,
};

static const struct ov32b40_mode ov32b40_modes[] = {
	{
		.width = 640,
		.height = 480,
		.data = ov32b40_640_480_10bits_852mbps_2lane_400fps_settings,
		.data_size = ARRAY_SIZE(ov32b40_640_480_10bits_852mbps_2lane_400fps_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
	},
};

static inline struct ov32b40 *to_ov32b40(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct ov32b40, sd);
}

static inline int ov32b40_read_reg(struct ov32b40 *ov32b40, u16 addr, u8 *value)
{
	unsigned int regval;
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_read(ov32b40->regmap, addr, &regval);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(ov32b40->dev, "I2C read failed for addr: %x, ret %d\n", addr, ret);

	*value = regval & 0xff;

	return 0;
}

static int ov32b40_write_reg(struct ov32b40 *ov32b40, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(ov32b40->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(ov32b40->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int ov32b40_get_id(struct ov32b40 *ov32b40)
{
	u32 id = 0;
	u8 val = 0;

	ov32b40_read_reg(ov32b40, 0x300a, &val);
	id |= (val << 16);

	ov32b40_read_reg(ov32b40, 0x300b, &val);
	id |= (val << 8);

	ov32b40_read_reg(ov32b40, 0x300c, &val);
	id |= val;

	if (id != OV32B40_ID) {
		dev_err(ov32b40->dev, "Failed to get ov32b40 id: 0x%x\n", id);
		return -EINVAL;
	}

	dev_info(ov32b40->dev, "success get id\n");

	return 0;
}

static int ov32b40_set_register_array(struct ov32b40 *ov32b40,
				     const struct ov32b40_regval *settings,
				     unsigned int num_settings)
{
	unsigned int i;
	int ret;

	for (i = 0; i < num_settings; ++i, ++settings) {
		ret = ov32b40_write_reg(ov32b40, settings->reg, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static int ov32b40_clamp_vblank(struct ov32b40 *ov32b40)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!ov32b40->current_mode)
		return 0;

	ret = ov32b40_read_reg(ov32b40, OV32B40_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = ov32b40_read_reg(ov32b40, OV32B40_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > ov32b40->current_mode->height) ?
		 vts - ov32b40->current_mode->height : 0;
	if (vblank >= OV32B40_VBLANK_MIN)
		return 0;

	min_vts = ov32b40->current_mode->height + OV32B40_VBLANK_MIN;
	ret = ov32b40_write_reg(ov32b40, OV32B40_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov32b40_write_reg(ov32b40, OV32B40_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(ov32b40->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV32B40_VBLANK_MIN, min_vts);
	return 0;
}

static int ov32b40_set_gain(struct ov32b40 *ov32b40, u32 value)
{
	(void)value;
	ov32b40_clamp_vblank(ov32b40);
	return 0;
}

static int ov32b40_set_exposure(struct ov32b40 *ov32b40, u32 value)
{
	(void)value;
	ov32b40_clamp_vblank(ov32b40);
	return 0;
}

/* Stop streaming */
static int ov32b40_stop_streaming(struct ov32b40 *ov32b40)
{
	int ret;

	ret = ov32b40_write_reg(ov32b40, OV32B40_STANDBY, 0x00);

	return ret;
}

static int ov32b40_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov32b40 *ov32b40 = container_of(ctrl->handler,
					     struct ov32b40, ctrls);
	int ret = 0;

	/* V4L2 controls values will be applied only when power is already up */
	if (!pm_runtime_get_if_in_use(ov32b40->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov32b40_set_gain(ov32b40, ctrl->val);
	break;
	case V4L2_CID_EXPOSURE:
		ret = ov32b40_set_exposure(ov32b40, ctrl->val);
	break;
	case V4L2_CID_HBLANK:
	break;
	case V4L2_CID_AML_USER_FPS:
	break;
	case V4L2_CID_AML_ROLE:
	break;
	case V4L2_CID_AML_STROBE:
	break;
	default:
		dev_err(ov32b40->dev, "Error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static int ov32b40_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(ov32b40_formats))
		return -EINVAL;

	code->code = ov32b40_formats[code->index].code;

	return 0;
}

static int ov32b40_enum_frame_size(struct v4l2_subdev *sd,
			       struct v4l2_subdev_pad_config *cfg,
			       struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(ov32b40_formats))
		return -EINVAL;

	fse->min_width = ov32b40_formats[fse->index].min_width;
	fse->min_height = ov32b40_formats[fse->index].min_height;
	fse->max_width = ov32b40_formats[fse->index].max_width;
	fse->max_height = ov32b40_formats[fse->index].max_height;

	return 0;
}

static int ov32b40_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct ov32b40 *ov32b40 = to_ov32b40(sd);
	struct v4l2_mbus_framefmt *framefmt;

	mutex_lock(&ov32b40->lock);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
		framefmt = v4l2_subdev_get_try_format(&ov32b40->sd, cfg,
						      fmt->pad);
	else
		framefmt = &ov32b40->current_format;

	fmt->format = *framefmt;

	mutex_unlock(&ov32b40->lock);

	return 0;
}

static int ov32b40_set_fmt(struct v4l2_subdev *sd,
			struct v4l2_subdev_pad_config *cfg,
			struct v4l2_subdev_format *fmt)
{
	struct ov32b40 *ov32b40 = to_ov32b40(sd);
	const struct ov32b40_mode *mode;
	struct v4l2_mbus_framefmt *format;
	unsigned int i;

	mutex_lock(&ov32b40->lock);

	mode = v4l2_find_nearest_size(ov32b40_modes,
				ARRAY_SIZE(ov32b40_modes),
				width, height,
				fmt->format.width, fmt->format.height);

	fmt->format.width = mode->width;
	fmt->format.height = mode->height;

	for (i = 0; i < ARRAY_SIZE(ov32b40_formats); i++)
		if (ov32b40_formats[i].code == fmt->format.code)
			break;

	if (i >= ARRAY_SIZE(ov32b40_formats))
		i = 0;

	fmt->format.code = ov32b40_formats[i].code;
	fmt->format.field = V4L2_FIELD_NONE;

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		format = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
	} else {
		format = &ov32b40->current_format;
		__v4l2_ctrl_s_ctrl(ov32b40->link_freq, mode->link_freq_index);
		__v4l2_ctrl_s_ctrl_int64(ov32b40->pixel_rate, mode->pixel_rate);
		__v4l2_ctrl_s_ctrl(ov32b40->hblank, mode->hblank);

		ov32b40->current_mode = mode;
	}

	*format = fmt->format;
	ov32b40->status = 0;

	mutex_unlock(&ov32b40->lock);

	return 0;
}

int ov32b40_get_selection(struct v4l2_subdev *sd,
			     struct v4l2_subdev_pad_config *cfg,
			     struct v4l2_subdev_selection *sel)
{
	int rtn = 0;
	struct ov32b40 *ov32b40 = to_ov32b40(sd);
	const struct ov32b40_mode *mode = ov32b40->current_mode;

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
		dev_err(ov32b40->dev, "Error support target: 0x%x\n", sel->target);
	break;
	}

	return rtn;
}

static int ov32b40_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_pad_config *cfg)
{
	struct v4l2_subdev_format fmt = { 0 };

	fmt.which = cfg ? V4L2_SUBDEV_FORMAT_TRY : V4L2_SUBDEV_FORMAT_ACTIVE;
	fmt.format.width = 640;
	fmt.format.height = 480;

	ov32b40_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static int ov32b40_write_current_format(struct ov32b40 *ov32b40,
				       struct v4l2_mbus_framefmt *format)
{
	switch (format->code) {
	case MEDIA_BUS_FMT_SBGGR10_1X10:
	break;
	default:
		dev_err(ov32b40->dev, "Unknown pixel format, 0x%x\n", format->code);
		return -EINVAL;
	}

	return 0;
}

/* Start streaming */
static int ov32b40_start_streaming(struct ov32b40 *ov32b40)
{
	int ret;

	/* Apply default values of current mode */
	ret = ov32b40_set_register_array(ov32b40, ov32b40->current_mode->data,
				ov32b40->current_mode->data_size);
	if (ret < 0) {
		dev_err(ov32b40->dev, "Could not set current mode\n");
		return ret;
	}

	/* Set current frame format */
	ret = ov32b40_write_current_format(ov32b40, &ov32b40->current_format);
	if (ret < 0) {
		dev_err(ov32b40->dev, "Could not set frame format\n");
		return ret;
	}

	/* Apply customized values from user */
	ret = v4l2_ctrl_handler_setup(ov32b40->sd.ctrl_handler);
	if (ret) {
		dev_err(ov32b40->dev, "Could not sync v4l2 controls\n");
		return ret;
	}

	msleep(2);

	/* Start streaming */
	return ov32b40_write_reg(ov32b40, OV32B40_STANDBY, 0x01);
}

static int ov32b40_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov32b40 *ov32b40 = to_ov32b40(sd);
	int ret = 0;

	if (ov32b40->status == enable)
		return ret;
	else
		ov32b40->status = enable;

	if (enable) {
		ret = ov32b40_start_streaming(ov32b40);
		if (ret) {
			dev_err(ov32b40->dev, "Start stream failed\n");
			goto unlock_and_return;
		}

		dev_info(ov32b40->dev, "stream on\n");
	} else {
		ov32b40_stop_streaming(ov32b40);

		dev_info(ov32b40->dev, "stream off\n");
	}

unlock_and_return:

	return ret;
}

static int ov32b40_power_on(struct ov32b40 *ov32b40)
{
	int ret;

	if (ov32b40->pwr_gpio) {
		ret = gpiod_direction_output(ov32b40->pwr_gpio, 1);
		if (ret) {
			dev_err(ov32b40->dev, "Failed to power on: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	ret = clk_prepare_enable(ov32b40->xclk);
	if (ret) {
		dev_err(ov32b40->dev, "Failed to enable clock\n");
		return ret;
	}

	udelay(500);

	if (ov32b40->reset_gpio) {
		ret = gpiod_direction_output(ov32b40->reset_gpio, 1);
		if (ret) {
			dev_err(ov32b40->dev, "Failed to set reset: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	if (ov32b40->pwdn_gpio) {
		ret = gpiod_direction_output(ov32b40->pwdn_gpio, 1);
		if (ret) {
			dev_err(ov32b40->dev, "Failed to set pwdn: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	return 0;
}

static int ov32b40_power_off(struct ov32b40 *ov32b40)
{

	int ret = 0;

	if (ov32b40->reset_gpio) {
		ret = gpiod_direction_output(ov32b40->reset_gpio, 0);
		if (ret) {
			dev_err(ov32b40->dev, "Failed to set reset: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	if (ov32b40->pwdn_gpio) {
		ret = gpiod_direction_output(ov32b40->pwdn_gpio, 0);
		if (ret) {
			dev_err(ov32b40->dev, "Failed to set pwdn: ret %d\n", ret);
			return ret;
		}
	}

	clk_disable_unprepare(ov32b40->xclk);

	if (ov32b40->pwr_gpio) {
		ret = gpiod_direction_output(ov32b40->pwr_gpio, 1);
		if (ret) {
			dev_err(ov32b40->dev, "Failed to power on: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	return 0;
}

static int ov32b40_power_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov32b40 *ov32b40 = to_ov32b40(sd);

	if (ov32b40->pwdn_gpio)
		gpiod_direction_output(ov32b40->pwdn_gpio, 0);

	clk_disable_unprepare(ov32b40->xclk);

	dev_info(dev, "suspend.\n");

	return 0;
}

static int ov32b40_power_resume(struct device *dev)
{
	int ret;

	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov32b40 *ov32b40 = to_ov32b40(sd);

	ret = clk_prepare_enable(ov32b40->xclk);
	if (ret) {
		dev_err(ov32b40->dev, "Failed to enable clock\n");
	}

	if (ov32b40->pwdn_gpio)
		gpiod_direction_output(ov32b40->pwdn_gpio, 1);

	dev_info(dev, "resume.\n");

	return ret;
}

static int ov32b40_log_status(struct v4l2_subdev *sd)
{
	struct ov32b40 *ov32b40 = to_ov32b40(sd);

	dev_info(ov32b40->dev, "log status done\n");

	return 0;
}

static const struct dev_pm_ops ov32b40_pm_ops = {
	.suspend = ov32b40_power_suspend,
	.resume = ov32b40_power_resume,
	.runtime_suspend = ov32b40_power_suspend,
	.runtime_resume = ov32b40_power_resume,
};

const struct v4l2_subdev_core_ops ov32b40_core_ops = {
	.log_status = ov32b40_log_status,
};

static const struct v4l2_subdev_video_ops ov32b40_video_ops = {
	.s_stream = ov32b40_set_stream,
};

static const struct v4l2_subdev_pad_ops ov32b40_pad_ops = {
	.init_cfg = ov32b40_entity_init_cfg,
	.enum_mbus_code = ov32b40_enum_mbus_code,
	.enum_frame_size = ov32b40_enum_frame_size,
	.get_selection = ov32b40_get_selection,
	.get_fmt = ov32b40_get_fmt,
	.set_fmt = ov32b40_set_fmt,
};

static const struct v4l2_subdev_ops ov32b40_subdev_ops = {
	.core = &ov32b40_core_ops,
	.video = &ov32b40_video_ops,
	.pad = &ov32b40_pad_ops,
};

static const struct media_entity_operations ov32b40_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static int ov32b40_ctrls_init(struct ov32b40 *ov32b40)
{
	int rtn = 0;

	v4l2_ctrl_handler_init(&ov32b40->ctrls, 8);

	v4l2_ctrl_new_std(&ov32b40->ctrls, &ov32b40_ctrl_ops,
				V4L2_CID_GAIN, 0, 0xF0, 1, 0);
	v4l2_ctrl_new_std(&ov32b40->ctrls, &ov32b40_ctrl_ops,
				V4L2_CID_EXPOSURE, 0, 0xffff0, 1, 0);

	ov32b40->link_freq = v4l2_ctrl_new_int_menu(&ov32b40->ctrls,
					       &ov32b40_ctrl_ops,
					       V4L2_CID_LINK_FREQ,
					       ARRAY_SIZE(ov32b40_link_freq) - 1,
					       0, ov32b40_link_freq);
	if (ov32b40->link_freq)
		ov32b40->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	ov32b40->pixel_rate = v4l2_ctrl_new_std(&ov32b40->ctrls, &ov32b40_ctrl_ops,
						V4L2_CID_PIXEL_RATE, 1,
						INT_MAX, 1,
						ov32b40_modes[0].pixel_rate);

	ov32b40->hblank = v4l2_ctrl_new_std(&ov32b40->ctrls, &ov32b40_ctrl_ops,
						V4L2_CID_HBLANK, 1,
						INT_MAX, 1,
						ov32b40_modes[0].hblank);

	ov32b40->strobe = v4l2_ctrl_new_custom(&ov32b40->ctrls, &strobe_cfg, NULL);
	ov32b40->fps = v4l2_ctrl_new_custom(&ov32b40->ctrls, &fps_cfg, NULL);
	ov32b40->role = v4l2_ctrl_new_custom(&ov32b40->ctrls, &role_cfg, NULL);

	ov32b40->sd.ctrl_handler = &ov32b40->ctrls;

	if (ov32b40->ctrls.error) {
		dev_err(ov32b40->dev, "Control initialization error %d\n",
			ov32b40->ctrls.error);
		rtn = ov32b40->ctrls.error;
	}

	return rtn;
}

static int ov32b40_parse_mclk(struct ov32b40 *ov32b40)
{
	int rtn = 0;
	u32 xclk_freq;

	ov32b40->xclk = devm_clk_get(ov32b40->dev, "mclk");
	if (IS_ERR(ov32b40->xclk)) {
		dev_err(ov32b40->dev, "Could not get xclk");
		rtn = PTR_ERR(ov32b40->xclk);
		goto err_return;
	}

	rtn = fwnode_property_read_u32(dev_fwnode(ov32b40->dev), "clock-frequency",
				       &xclk_freq);
	if (rtn) {
		dev_err(ov32b40->dev, "Could not get xclk frequency\n");
		goto err_return;
	}

	if (xclk_freq != OV32B40_MCLK) {
		dev_err(ov32b40->dev, "External clock frequency %u is not supported\n",
			xclk_freq);
		rtn = -EINVAL;
		goto err_return;
	}

	rtn = clk_set_rate(ov32b40->xclk, xclk_freq);
	if (rtn) {
		dev_err(ov32b40->dev, "Could not set xclk frequency\n");
		goto err_return;
	}

err_return:
	return rtn;
}

static int ov32b40_parse_power(struct ov32b40 *ov32b40)
{
	ov32b40->pwr_gpio = devm_gpiod_get_optional(ov32b40->dev, "pwr", GPIOD_OUT_LOW);
	ov32b40->pwdn_gpio = devm_gpiod_get_optional(ov32b40->dev, "pwdn", GPIOD_OUT_LOW);
	ov32b40->reset_gpio = devm_gpiod_get_optional(ov32b40->dev, "reset", GPIOD_OUT_LOW);

	return 0;
}

static int ov32b40_parse_endpoint(struct ov32b40 *ov32b40)
{
	int rtn = 0;
	struct fwnode_handle *endpoint;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(ov32b40->dev), NULL);
	if (!endpoint) {
		dev_err(ov32b40->dev, "Endpoint node not found\n");
		return -EINVAL;
	}

	rtn = v4l2_fwnode_endpoint_alloc_parse(endpoint, &ov32b40->ep);
	fwnode_handle_put(endpoint);
	if (rtn) {
		dev_err(ov32b40->dev, "Parsing endpoint node failed\n");
		rtn = -EINVAL;
		goto err_return;
	}

	if (!ov32b40->ep.nr_of_link_frequencies) {
		dev_err(ov32b40->dev, "link-frequency property not found in DT\n");
		rtn = -EINVAL;
		goto err_free;
	}

	if (ov32b40->ep.link_frequencies[0] != OV32B40_DEFAULT_LINK_FREQ) {
		dev_err(ov32b40->dev, "Unsupported link frequency\n");
		rtn = -EINVAL;
		goto err_free;
	}

	/* Only CSI2 is supported for now */
	if (ov32b40->ep.bus_type != V4L2_MBUS_CSI2_DPHY) {
		dev_err(ov32b40->dev, "Unsupported bus type, should be CSI2\n");
		rtn = -EINVAL;
		goto err_free;
	}

	return rtn;

err_free:
	v4l2_fwnode_endpoint_free(&ov32b40->ep);
err_return:
	return rtn;
}


static int ov32b40_register_subdev(struct ov32b40 *ov32b40)
{
	int rtn = 0;

	v4l2_i2c_subdev_init(&ov32b40->sd, ov32b40->client, &ov32b40_subdev_ops);

	ov32b40->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ov32b40->sd.dev = &ov32b40->client->dev;
	ov32b40->sd.entity.ops = &ov32b40_subdev_entity_ops;
	ov32b40->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	ov32b40->pad.flags = MEDIA_PAD_FL_SOURCE;
	rtn = media_entity_pads_init(&ov32b40->sd.entity, 1, &ov32b40->pad);
	if (rtn < 0) {
		dev_err(ov32b40->dev, "Could not register media entity\n");
		goto err_return;
	}

	rtn = v4l2_async_register_subdev(&ov32b40->sd);
	if (rtn < 0) {
		dev_err(ov32b40->dev, "Could not register v4l2 device\n");
		goto err_return;
	}

err_return:
	return rtn;
}

static int ov32b40_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ov32b40 *ov32b40;
	int ret = -EINVAL;

	ov32b40 = devm_kzalloc(dev, sizeof(*ov32b40), GFP_KERNEL);
	if (!ov32b40)
		return -ENOMEM;

	ov32b40->dev = dev;
	ov32b40->client = client;
	ov32b40->regmap = devm_regmap_init_i2c(client, &ov32b40_regmap_config);
	if (IS_ERR(ov32b40->regmap)) {
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}

	ret = ov32b40_parse_endpoint(ov32b40);
	if (ret) {
		dev_err(ov32b40->dev, "Error parse endpoint\n");
		goto return_err;
	}

	/* Set default mode to max resolution */
	ov32b40->current_mode = &ov32b40_modes[0];

	/* get system clock (xclk) */
	ret = ov32b40_parse_mclk(ov32b40);
	if (ret) {
		dev_err(ov32b40->dev, "Error parse mclk\n");
		goto free_err;
	}

	ret = ov32b40_parse_power(ov32b40);
	if (ret) {
		dev_err(ov32b40->dev, "Error parse power ctrls\n");
		goto free_err;
	}

	mutex_init(&ov32b40->lock);

	/* Power on the device to match runtime PM state below */
	ret = ov32b40_power_on(ov32b40);
	if (ret < 0) {
		dev_err(dev, "Could not power on the device\n");
		goto free_err;
	}

	ret = ov32b40_get_id(ov32b40);
	if (ret) {
		dev_err(dev, "Could not get id\n");
		ov32b40_power_off(ov32b40);
		goto free_err;
	}

	ret = ov32b40_ctrls_init(ov32b40);
	if (ret) {
		dev_err(ov32b40->dev, "Error ctrls init\n");
		goto free_ctrl;
	}

	ret = ov32b40_register_subdev(ov32b40);
	if (ret) {
		dev_err(ov32b40->dev, "Error register subdev\n");
		goto free_entity;
	}

	v4l2_fwnode_endpoint_free(&ov32b40->ep);

	return 0;

free_entity:
	media_entity_cleanup(&ov32b40->sd.entity);
free_ctrl:
	v4l2_ctrl_handler_free(&ov32b40->ctrls);
	mutex_destroy(&ov32b40->lock);
free_err:
	v4l2_fwnode_endpoint_free(&ov32b40->ep);
return_err:
	return ret;
}

static int ov32b40_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov32b40 *ov32b40 = to_ov32b40(sd);

	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	mutex_destroy(&ov32b40->lock);

	ov32b40_power_off(ov32b40);
	devm_clk_put(ov32b40->dev, ov32b40->xclk);
	if (ov32b40->pwdn_gpio)
		devm_gpiod_put(ov32b40->dev, ov32b40->pwdn_gpio);

	if (ov32b40->reset_gpio)
		devm_gpiod_put(ov32b40->dev, ov32b40->reset_gpio);

	if (ov32b40->pwr_gpio)
		devm_gpiod_put(ov32b40->dev, ov32b40->pwr_gpio);

	return 0;
}

static const struct of_device_id ov32b40_of_match[] = {
	{ .compatible = "omnivision, ov32b40" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov32b40_of_match);

static struct i2c_driver ov32b40_i2c_driver = {
	.probe_new  = ov32b40_probe,
	.remove = ov32b40_remove,
	.driver = {
		.name  = "ov32b40",
		.pm = &ov32b40_pm_ops,
		.of_match_table = of_match_ptr(ov32b40_of_match),
	},
};

module_i2c_driver(ov32b40_i2c_driver);

MODULE_DESCRIPTION("Omnivision OV32B40 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("GPL v2");
