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
#include "aml_p1_ov20381.h"

static const struct ov20381_pixfmt ov20381_formats[] = {
	{MEDIA_BUS_FMT_SRGGB10_1X10, 2592, 2592, 1944, 1944},
};

static const struct regmap_config ov20381_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
	.cache_type = REGCACHE_RBTREE,
};

static const s64 ov20381_link_freq[] = {
	OV20381_DEFAULT_LINK_FREQ,
};

static const struct v4l2_ctrl_ops ov20381_ctrl_ops = {
	.s_ctrl = ov20381_set_ctrl,
};

static const struct v4l2_ctrl_config fps_cfg = {
	.ops = &ov20381_ctrl_ops,
	.id = V4L2_CID_AML_USER_FPS,
	.name = "sensor ov20381 fps",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 60,
	.step = 1,
	.def = 30,
};

static const struct v4l2_ctrl_config strobe_cfg = {
	.ops = &ov20381_ctrl_ops,
	.id = V4L2_CID_AML_STROBE,
	.name = "sensor ov20381 strobe",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 0,
};

static const struct v4l2_ctrl_config role_cfg = {
	.ops = &ov20381_ctrl_ops,
	.id = V4L2_CID_AML_ROLE,
	.name = "sensor ov20381 role",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 0,
};

static const struct ov20381_mode ov20381_modes[] = {
	{
		.width = 2592,
		.height = 1944,
		.data = ov20381_2592_1944_10bits_960mbps_4lane_30fps_settings,
		.data_size = ARRAY_SIZE(ov20381_2592_1944_10bits_960mbps_4lane_30fps_settings),
		.pixel_rate = 1955555,
		.hblank = 280,
		.link_freq_index = 0,
	},
};

static inline struct ov20381 *to_ov20381(struct v4l2_subdev *_sd)
{
	return container_of(_sd, struct ov20381, sd);
}

static inline int ov20381_read_reg(struct ov20381 *ov20381, u16 addr, u8 *value)
{
	unsigned int regval;
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_read(ov20381->regmap, addr, &regval);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(ov20381->dev, "I2C read failed for addr: %x, ret %d\n", addr, ret);

	*value = regval & 0xff;

	return 0;
}

static int ov20381_write_reg(struct ov20381 *ov20381, u16 addr, u8 value)
{
	int i, ret;

	for (i = 0; i < 3; i++) {
		ret = regmap_write(ov20381->regmap, addr, value);
		if (!ret)
			break;
	}

	if (ret)
		dev_err(ov20381->dev, "I2C write failed for addr: %x, ret %d\n", addr, ret);

	return ret;
}

static int ov20381_get_id(struct ov20381 *ov20381)
{
	u32 id = 0;
	u8 val = 0;

	ov20381_read_reg(ov20381, 0x300a, &val);
	id |= (val << 16);

	ov20381_read_reg(ov20381, 0x300b, &val);
	id |= (val << 8);

	ov20381_read_reg(ov20381, 0x300c, &val);
	id |= val;

	if (id != OV20381_ID) {
		dev_err(ov20381->dev, "Failed to get ov20381 id: 0x%x\n", id);
		return -EINVAL;
	}

	dev_info(ov20381->dev, "success get id\n");

	return 0;
}

static int ov20381_set_register_array(struct ov20381 *ov20381,
				     const struct ov20381_regval *settings,
				     unsigned int num_settings)
{
	unsigned int i;
	int ret;

	for (i = 0; i < num_settings; ++i, ++settings) {
		ret = ov20381_write_reg(ov20381, settings->reg, settings->val);
		if (ret < 0)
			return ret;
	}

	return 0;
}

static int ov20381_set_fps(struct ov20381 *ov20381, u32 value)
{
	switch (value) {
	case 30:
		ov20381_write_reg(ov20381, 0x380e, 0x08);
		ov20381_write_reg(ov20381, 0x380f, 0x22);
	break;
	case 60:
		ov20381_write_reg(ov20381, 0x380e, 0x04);
		ov20381_write_reg(ov20381, 0x380f, 0x10);
	break;
	default:
		dev_err(ov20381->dev, "Error input fps\n");
		return -EINVAL;
	}

	return 0;
}

static int ov20381_clamp_vblank(struct ov20381 *ov20381)
{
	u8 msb, lsb;
	u32 vts, vblank, min_vts;
	int ret;

	if (!ov20381->current_mode)
		return 0;

	ret = ov20381_read_reg(ov20381, OV20381_REG_VTS_H, &msb);
	if (ret)
		return ret;
	ret = ov20381_read_reg(ov20381, OV20381_REG_VTS_L, &lsb);
	if (ret)
		return ret;

	vts = ((u32)msb << 8) | lsb;
	vblank = (vts > ov20381->current_mode->height) ?
		 vts - ov20381->current_mode->height : 0;
	if (vblank >= OV20381_VBLANK_MIN)
		return 0;

	min_vts = ov20381->current_mode->height + OV20381_VBLANK_MIN;
	ret = ov20381_write_reg(ov20381, OV20381_REG_VTS_H, (min_vts >> 8) & 0xff);
	if (ret)
		return ret;
	ret = ov20381_write_reg(ov20381, OV20381_REG_VTS_L, min_vts & 0xff);
	if (ret)
		return ret;

	dev_info(ov20381->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV20381_VBLANK_MIN, min_vts);
	return 0;
}

static int ov20381_set_gain(struct ov20381 *ov20381, u32 value)
{
	u8 hgain = (value >> 8) & 0x1f;
	u8 lgain = value & 0xff;

	ov20381_write_reg(ov20381, 0x3508, hgain);
	ov20381_write_reg(ov20381, 0x3509, lgain);

	ov20381_write_reg(ov20381, 0x350c, hgain);
	ov20381_write_reg(ov20381, 0x350d, lgain);
	ov20381_clamp_vblank(ov20381);

	return 0;
}

static int ov20381_set_exposure(struct ov20381 *ov20381, u32 value)
{
	u8 hexp, mexp, lexp;

	hexp = (value >> 16) & 0xf;
	mexp = (value >> 8) & 0xff;
	lexp = value & 0xff;

	ov20381_write_reg(ov20381, 0x3500, hexp);
	ov20381_write_reg(ov20381, 0x3501, mexp);
	ov20381_write_reg(ov20381, 0x3502, lexp);
	ov20381_clamp_vblank(ov20381);

	return 0;
}

/* Stop streaming */
static int ov20381_stop_streaming(struct ov20381 *ov20381)
{
	int ret;

	ret = ov20381_write_reg(ov20381, OV20381_STANDBY, 0x00);

	return ret;
}

static int ov20381_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov20381 *ov20381 = container_of(ctrl->handler,
					     struct ov20381, ctrls);
	int ret = 0;

	/* V4L2 controls values will be applied only when power is already up */
	if (!pm_runtime_get_if_in_use(ov20381->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov20381_set_gain(ov20381, ctrl->val);
	break;
	case V4L2_CID_EXPOSURE:
		ret = ov20381_set_exposure(ov20381, ctrl->val);
	break;
	case V4L2_CID_HBLANK:
	break;
	case V4L2_CID_AML_USER_FPS:
		ret = ov20381_set_fps(ov20381, ctrl->val);
	break;
	case V4L2_CID_AML_ROLE:
	break;
	case V4L2_CID_AML_STROBE:
	break;
	default:
		dev_err(ov20381->dev, "Error ctrl->id %u, flag 0x%lx\n",
			ctrl->id, ctrl->flags);
		ret = -EINVAL;
	break;
	}

	return ret;
}

static int ov20381_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_pad_config *cfg,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index >= ARRAY_SIZE(ov20381_formats))
		return -EINVAL;

	code->code = ov20381_formats[code->index].code;

	return 0;
}

static int ov20381_enum_frame_size(struct v4l2_subdev *sd,
			       struct v4l2_subdev_pad_config *cfg,
			       struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(ov20381_formats))
		return -EINVAL;

	fse->min_width = ov20381_formats[fse->index].min_width;
	fse->min_height = ov20381_formats[fse->index].min_height;
	fse->max_width = ov20381_formats[fse->index].max_width;
	fse->max_height = ov20381_formats[fse->index].max_height;

	return 0;
}

static int ov20381_get_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_pad_config *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct ov20381 *ov20381 = to_ov20381(sd);
	struct v4l2_mbus_framefmt *framefmt;

	mutex_lock(&ov20381->lock);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
		framefmt = v4l2_subdev_get_try_format(&ov20381->sd, cfg,
						      fmt->pad);
	else
		framefmt = &ov20381->current_format;

	fmt->format = *framefmt;

	mutex_unlock(&ov20381->lock);

	return 0;
}

static int ov20381_set_fmt(struct v4l2_subdev *sd,
			struct v4l2_subdev_pad_config *cfg,
			struct v4l2_subdev_format *fmt)
{
	struct ov20381 *ov20381 = to_ov20381(sd);
	const struct ov20381_mode *mode;
	struct v4l2_mbus_framefmt *format;
	unsigned int i;

	mutex_lock(&ov20381->lock);

	mode = v4l2_find_nearest_size(ov20381_modes,
				ARRAY_SIZE(ov20381_modes),
				width, height,
				fmt->format.width, fmt->format.height);

	fmt->format.width = mode->width;
	fmt->format.height = mode->height;

	for (i = 0; i < ARRAY_SIZE(ov20381_formats); i++)
		if (ov20381_formats[i].code == fmt->format.code)
			break;

	if (i >= ARRAY_SIZE(ov20381_formats))
		i = 0;

	fmt->format.code = ov20381_formats[i].code;
	fmt->format.field = V4L2_FIELD_NONE;

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY) {
		format = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
	} else {
		format = &ov20381->current_format;
		__v4l2_ctrl_s_ctrl(ov20381->link_freq, mode->link_freq_index);
		__v4l2_ctrl_s_ctrl_int64(ov20381->pixel_rate, mode->pixel_rate);
		__v4l2_ctrl_s_ctrl(ov20381->hblank, mode->hblank);

		ov20381->current_mode = mode;
	}

	*format = fmt->format;
	ov20381->status = 0;

	mutex_unlock(&ov20381->lock);

	return 0;
}

int ov20381_get_selection(struct v4l2_subdev *sd,
			     struct v4l2_subdev_pad_config *cfg,
			     struct v4l2_subdev_selection *sel)
{
	int rtn = 0;
	struct ov20381 *ov20381 = to_ov20381(sd);
	const struct ov20381_mode *mode = ov20381->current_mode;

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
		dev_err(ov20381->dev, "Error support target: 0x%x\n", sel->target);
	break;
	}

	return rtn;
}

static int ov20381_entity_init_cfg(struct v4l2_subdev *subdev,
				  struct v4l2_subdev_pad_config *cfg)
{
	struct v4l2_subdev_format fmt = { 0 };

	fmt.which = cfg ? V4L2_SUBDEV_FORMAT_TRY : V4L2_SUBDEV_FORMAT_ACTIVE;
	fmt.format.width = 2592;
	fmt.format.height = 1944;

	ov20381_set_fmt(subdev, cfg, &fmt);

	return 0;
}

static int ov20381_write_current_format(struct ov20381 *ov20381,
				       struct v4l2_mbus_framefmt *format)
{
	switch (format->code) {
	case MEDIA_BUS_FMT_SRGGB10_1X10:
	break;
	default:
		dev_err(ov20381->dev, "Unknown pixel format\n");
		return -EINVAL;
	}

	return 0;
}

/* Start streaming */
static int ov20381_start_streaming(struct ov20381 *ov20381)
{
	int ret;

	/* Apply default values of current mode */
	ret = ov20381_set_register_array(ov20381, ov20381->current_mode->data,
				ov20381->current_mode->data_size);
	if (ret < 0) {
		dev_err(ov20381->dev, "Could not set current mode\n");
		return ret;
	}

	/* Set current frame format */
	ret = ov20381_write_current_format(ov20381, &ov20381->current_format);
	if (ret < 0) {
		dev_err(ov20381->dev, "Could not set frame format\n");
		return ret;
	}

	/* Apply customized values from user */
	ret = v4l2_ctrl_handler_setup(ov20381->sd.ctrl_handler);
	if (ret) {
		dev_err(ov20381->dev, "Could not sync v4l2 controls\n");
		return ret;
	}

	msleep(2);

	/* Start streaming */
	return ov20381_write_reg(ov20381, OV20381_STANDBY, 0x01);
}

static int ov20381_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov20381 *ov20381 = to_ov20381(sd);
	int ret = 0;

	if (ov20381->status == enable)
		return ret;
	else
		ov20381->status = enable;

	if (enable) {
		ret = ov20381_start_streaming(ov20381);
		if (ret) {
			dev_err(ov20381->dev, "Start stream failed\n");
			goto unlock_and_return;
		}

		dev_info(ov20381->dev, "stream on\n");
	} else {
		ov20381_stop_streaming(ov20381);

		dev_info(ov20381->dev, "stream off\n");
	}

unlock_and_return:

	return ret;
}

static int ov20381_power_on(struct ov20381 *ov20381)
{
	int ret;

	if (ov20381->pwr_gpio) {
		ret = gpiod_direction_output(ov20381->pwr_gpio, 1);
		if (ret) {
			dev_err(ov20381->dev, "Failed to power on: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	ret = clk_prepare_enable(ov20381->xclk);
	if (ret) {
		dev_err(ov20381->dev, "Failed to enable clock\n");
		return ret;
	}

	udelay(500);

	if (ov20381->reset_gpio) {
		ret = gpiod_direction_output(ov20381->reset_gpio, 1);
		if (ret) {
			dev_err(ov20381->dev, "Failed to set reset: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	if (ov20381->pwdn_gpio) {
		ret = gpiod_direction_output(ov20381->pwdn_gpio, 1);
		if (ret) {
			dev_err(ov20381->dev, "Failed to set pwdn: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	return 0;
}

static int ov20381_power_off(struct ov20381 *ov20381)
{

	int ret = 0;

	if (ov20381->reset_gpio) {
		ret = gpiod_direction_output(ov20381->reset_gpio, 0);
		if (ret) {
			dev_err(ov20381->dev, "Failed to set reset: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	if (ov20381->pwdn_gpio) {
		ret = gpiod_direction_output(ov20381->pwdn_gpio, 0);
		if (ret) {
			dev_err(ov20381->dev, "Failed to set pwdn: ret %d\n", ret);
			return ret;
		}
	}

	clk_disable_unprepare(ov20381->xclk);

	if (ov20381->pwr_gpio) {
		ret = gpiod_direction_output(ov20381->pwr_gpio, 1);
		if (ret) {
			dev_err(ov20381->dev, "Failed to power on: ret %d\n", ret);
			return ret;
		}

		udelay(1000);
	}

	return 0;
}

static int ov20381_power_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov20381 *ov20381 = to_ov20381(sd);

	if (ov20381->pwdn_gpio)
		gpiod_direction_output(ov20381->pwdn_gpio, 0);

	clk_disable_unprepare(ov20381->xclk);

	dev_info(dev, "suspend.\n");

	return 0;
}

static int ov20381_power_resume(struct device *dev)
{
	int ret;

	struct i2c_client *client = to_i2c_client(dev);
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov20381 *ov20381 = to_ov20381(sd);

	ret = clk_prepare_enable(ov20381->xclk);
	if (ret) {
		dev_err(ov20381->dev, "Failed to enable clock\n");
	}

	if (ov20381->pwdn_gpio)
		gpiod_direction_output(ov20381->pwdn_gpio, 1);

	dev_info(dev, "resume.\n");

	return ret;
}

static int ov20381_log_status(struct v4l2_subdev *sd)
{
	struct ov20381 *ov20381 = to_ov20381(sd);

	dev_info(ov20381->dev, "log status done\n");

	return 0;
}

static const struct dev_pm_ops ov20381_pm_ops = {
	.suspend = ov20381_power_suspend,
	.resume = ov20381_power_resume,
	.runtime_suspend = ov20381_power_suspend,
	.runtime_resume = ov20381_power_resume,
};

const struct v4l2_subdev_core_ops ov20381_core_ops = {
	.log_status = ov20381_log_status,
};

static const struct v4l2_subdev_video_ops ov20381_video_ops = {
	.s_stream = ov20381_set_stream,
};

static const struct v4l2_subdev_pad_ops ov20381_pad_ops = {
	.init_cfg = ov20381_entity_init_cfg,
	.enum_mbus_code = ov20381_enum_mbus_code,
	.enum_frame_size = ov20381_enum_frame_size,
	.get_selection = ov20381_get_selection,
	.get_fmt = ov20381_get_fmt,
	.set_fmt = ov20381_set_fmt,
};

static const struct v4l2_subdev_ops ov20381_subdev_ops = {
	.core = &ov20381_core_ops,
	.video = &ov20381_video_ops,
	.pad = &ov20381_pad_ops,
};

static const struct media_entity_operations ov20381_subdev_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static int ov20381_ctrls_init(struct ov20381 *ov20381)
{
	int rtn = 0;

	v4l2_ctrl_handler_init(&ov20381->ctrls, 8);

	v4l2_ctrl_new_std(&ov20381->ctrls, &ov20381_ctrl_ops,
				V4L2_CID_GAIN, 0, 0x1fff, 1, 0);
	v4l2_ctrl_new_std(&ov20381->ctrls, &ov20381_ctrl_ops,
				V4L2_CID_EXPOSURE, 0, 0xffff0, 1, 0);

	ov20381->link_freq = v4l2_ctrl_new_int_menu(&ov20381->ctrls,
					       &ov20381_ctrl_ops,
					       V4L2_CID_LINK_FREQ,
					       ARRAY_SIZE(ov20381_link_freq) - 1,
					       0, ov20381_link_freq);
	if (ov20381->link_freq)
		ov20381->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	ov20381->pixel_rate = v4l2_ctrl_new_std(&ov20381->ctrls, &ov20381_ctrl_ops,
						V4L2_CID_PIXEL_RATE, 1,
						INT_MAX, 1,
						ov20381_modes[0].pixel_rate);

	ov20381->hblank = v4l2_ctrl_new_std(&ov20381->ctrls, &ov20381_ctrl_ops,
						V4L2_CID_HBLANK, 1,
						INT_MAX, 1,
						ov20381_modes[0].hblank);

	ov20381->strobe = v4l2_ctrl_new_custom(&ov20381->ctrls, &strobe_cfg, NULL);
	ov20381->fps = v4l2_ctrl_new_custom(&ov20381->ctrls, &fps_cfg, NULL);
	ov20381->role = v4l2_ctrl_new_custom(&ov20381->ctrls, &role_cfg, NULL);

	ov20381->sd.ctrl_handler = &ov20381->ctrls;

	if (ov20381->ctrls.error) {
		dev_err(ov20381->dev, "Control initialization error %d\n",
			ov20381->ctrls.error);
		rtn = ov20381->ctrls.error;
	}

	return rtn;
}

static int ov20381_parse_mclk(struct ov20381 *ov20381)
{
	int rtn = 0;
	u32 xclk_freq;

	ov20381->xclk = devm_clk_get(ov20381->dev, "mclk");
	if (IS_ERR(ov20381->xclk)) {
		dev_err(ov20381->dev, "Could not get xclk");
		rtn = PTR_ERR(ov20381->xclk);
		goto err_return;
	}

	rtn = fwnode_property_read_u32(dev_fwnode(ov20381->dev), "clock-frequency",
				       &xclk_freq);
	if (rtn) {
		dev_err(ov20381->dev, "Could not get xclk frequency\n");
		goto err_return;
	}

	if (xclk_freq != OV20381_MCLK) {
		dev_err(ov20381->dev, "External clock frequency %u is not supported\n",
			xclk_freq);
		rtn = -EINVAL;
		goto err_return;
	}

	rtn = clk_set_rate(ov20381->xclk, xclk_freq);
	if (rtn) {
		dev_err(ov20381->dev, "Could not set xclk frequency\n");
		goto err_return;
	}

err_return:
	return rtn;
}

static int ov20381_parse_power(struct ov20381 *ov20381)
{
	ov20381->pwr_gpio = devm_gpiod_get_optional(ov20381->dev, "pwr", GPIOD_OUT_LOW);
	ov20381->pwdn_gpio = devm_gpiod_get_optional(ov20381->dev, "pwdn", GPIOD_OUT_LOW);
	ov20381->reset_gpio = devm_gpiod_get_optional(ov20381->dev, "reset", GPIOD_OUT_LOW);

	return 0;
}

static int ov20381_parse_endpoint(struct ov20381 *ov20381)
{
	int rtn = 0;
	struct fwnode_handle *endpoint;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(ov20381->dev), NULL);
	if (!endpoint) {
		dev_err(ov20381->dev, "Endpoint node not found\n");
		return -EINVAL;
	}

	rtn = v4l2_fwnode_endpoint_alloc_parse(endpoint, &ov20381->ep);
	fwnode_handle_put(endpoint);
	if (rtn) {
		dev_err(ov20381->dev, "Parsing endpoint node failed\n");
		rtn = -EINVAL;
		goto err_return;
	}

	if (!ov20381->ep.nr_of_link_frequencies) {
		dev_err(ov20381->dev, "link-frequency property not found in DT\n");
		rtn = -EINVAL;
		goto err_free;
	}

	if (ov20381->ep.link_frequencies[0] != OV20381_DEFAULT_LINK_FREQ) {
		dev_err(ov20381->dev, "Unsupported link frequency\n");
		rtn = -EINVAL;
		goto err_free;
	}

	/* Only CSI2 is supported for now */
	if (ov20381->ep.bus_type != V4L2_MBUS_CSI2_DPHY) {
		dev_err(ov20381->dev, "Unsupported bus type, should be CSI2\n");
		rtn = -EINVAL;
		goto err_free;
	}

	return rtn;

err_free:
	v4l2_fwnode_endpoint_free(&ov20381->ep);
err_return:
	return rtn;
}


static int ov20381_register_subdev(struct ov20381 *ov20381)
{
	int rtn = 0;

	v4l2_i2c_subdev_init(&ov20381->sd, ov20381->client, &ov20381_subdev_ops);

	ov20381->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	ov20381->sd.dev = &ov20381->client->dev;
	ov20381->sd.entity.ops = &ov20381_subdev_entity_ops;
	ov20381->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

	ov20381->pad.flags = MEDIA_PAD_FL_SOURCE;
	rtn = media_entity_pads_init(&ov20381->sd.entity, 1, &ov20381->pad);
	if (rtn < 0) {
		dev_err(ov20381->dev, "Could not register media entity\n");
		goto err_return;
	}

	rtn = v4l2_async_register_subdev(&ov20381->sd);
	if (rtn < 0) {
		dev_err(ov20381->dev, "Could not register v4l2 device\n");
		goto err_return;
	}

err_return:
	return rtn;
}

static int ov20381_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct ov20381 *ov20381;
	int ret = -EINVAL;

	ov20381 = devm_kzalloc(dev, sizeof(*ov20381), GFP_KERNEL);
	if (!ov20381)
		return -ENOMEM;

	ov20381->dev = dev;
	ov20381->client = client;
	ov20381->regmap = devm_regmap_init_i2c(client, &ov20381_regmap_config);
	if (IS_ERR(ov20381->regmap)) {
		dev_err(dev, "Unable to initialize I2C\n");
		return -ENODEV;
	}

	ret = ov20381_parse_endpoint(ov20381);
	if (ret) {
		dev_err(ov20381->dev, "Error parse endpoint\n");
		goto return_err;
	}

	/* Set default mode to max resolution */
	ov20381->current_mode = &ov20381_modes[0];

	/* get system clock (xclk) */
	ret = ov20381_parse_mclk(ov20381);
	if (ret) {
		dev_err(ov20381->dev, "Error parse mclk\n");
		goto free_err;
	}

	ret = ov20381_parse_power(ov20381);
	if (ret) {
		dev_err(ov20381->dev, "Error parse power ctrls\n");
		goto free_err;
	}

	mutex_init(&ov20381->lock);

	/* Power on the device to match runtime PM state below */
	ret = ov20381_power_on(ov20381);
	if (ret < 0) {
		dev_err(dev, "Could not power on the device\n");
		goto free_err;
	}

	ret = ov20381_get_id(ov20381);
	if (ret) {
		dev_err(dev, "Could not get id\n");
		ov20381_power_off(ov20381);
		goto free_err;
	}

	ret = ov20381_ctrls_init(ov20381);
	if (ret) {
		dev_err(ov20381->dev, "Error ctrls init\n");
		goto free_ctrl;
	}

	ret = ov20381_register_subdev(ov20381);
	if (ret) {
		dev_err(ov20381->dev, "Error register subdev\n");
		goto free_entity;
	}

	v4l2_fwnode_endpoint_free(&ov20381->ep);

	return 0;

free_entity:
	media_entity_cleanup(&ov20381->sd.entity);
free_ctrl:
	v4l2_ctrl_handler_free(&ov20381->ctrls);
	mutex_destroy(&ov20381->lock);
free_err:
	v4l2_fwnode_endpoint_free(&ov20381->ep);
return_err:
	return ret;
}

static int ov20381_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov20381 *ov20381 = to_ov20381(sd);

	v4l2_async_unregister_subdev(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(sd->ctrl_handler);

	mutex_destroy(&ov20381->lock);

	ov20381_power_off(ov20381);
	devm_clk_put(ov20381->dev, ov20381->xclk);
	if (ov20381->pwr_gpio)
		devm_gpiod_put(ov20381->dev, ov20381->pwr_gpio);

	if (ov20381->pwdn_gpio)
		devm_gpiod_put(ov20381->dev, ov20381->pwdn_gpio);

	if (ov20381->reset_gpio)
		devm_gpiod_put(ov20381->dev, ov20381->reset_gpio);

	return 0;
}

static const struct of_device_id ov20381_of_match[] = {
	{ .compatible = "omnivision, ov20381" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, ov20381_of_match);

static struct i2c_driver ov20381_i2c_driver = {
	.probe_new  = ov20381_probe,
	.remove = ov20381_remove,
	.driver = {
		.name  = "ov20381",
		.pm = &ov20381_pm_ops,
		.of_match_table = of_match_ptr(ov20381_of_match),
	},
};

module_i2c_driver(ov20381_i2c_driver);

MODULE_DESCRIPTION("Omnivision OV20381 CMOS Image Sensor Driver");
MODULE_AUTHOR("keke.li");
MODULE_AUTHOR("keke.li <keke.li@amlogic.com>");
MODULE_LICENSE("GPL v2");
