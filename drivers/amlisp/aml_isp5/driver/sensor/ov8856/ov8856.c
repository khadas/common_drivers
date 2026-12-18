// SPDX-License-Identifier: GPL-2.0-only
/*
 * OmniVision OV8856 sensor driver.
 * Register controls based on the Linux OV8856 driver, copyright 2019 Intel.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>

#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fwnode.h>

#include "../aml-sensor-ctrls.h"
#include "../sensor-debugfs.h"
#include "ov8856_scg_10bit_3264x2448_30fps_dphy_regs.h"
#if 0
#include "ov8856_scg_10bit_1632x1224_30fps_dphy_regs.h"
#include "ov8856_scg_10bit_1920x1080_30fps_dphy_regs.h"
#endif

#define OV8856_REG_CHIP_ID		0x300a
#define OV8856_CHIP_ID			0x00885a
#define OV8856_REG_MODE_SELECT		0x0100
#define OV8856_REG_RESET		0x0103
#define OV8856_REG_EXPOSURE		0x3500
#define OV8856_REG_ANALOG_GAIN		0x3508
#define OV8856_REG_DIGITAL_GAIN		0x350a
#define OV8856_REG_VTS			0x380e
#define OV8856_REG_TEST_PATTERN		0x5e00

#define OV8856_XCLK_HZ			24000000
#define OV8856_NUM_LANES		4
#define OV8856_LINK_FREQ		360000000
#define OV8856_PIXEL_RATE		288000000
/* The HTS register counts at 144 MHz. Express line length in output pixels. */
#define OV8856_LINE_LENGTH		(1932 * 2)
#define OV8856_VTS_DEFAULT		2482
#define OV8856_VTS_MAX			0x7fff
/* ISP needs 0x30 blank lines to update registers. */
#define OV8856_VBLANK_MIN		0x30
#define OV8856_EXPOSURE_MIN		6
#define OV8856_EXPOSURE_MARGIN		6
#define OV8856_MBUS_CODE		MEDIA_BUS_FMT_SBGGR10_1X10

static const s64 ov8856_link_freq[] = { OV8856_LINK_FREQ };

static const struct ov8856_mode {
	u32 width;
	u32 height;
	u32 exposure;
	const struct reg_sequence *regs;
	unsigned int num_regs;
} ov8856_modes[] = {
	{ 3264, 2448, 0x9a2 },
#if 0
	{ 1632, 1224, 0x4ce, ov8856_scg_10bit_1632x1224_30fps_dphy_regs,
	  ARRAY_SIZE(ov8856_scg_10bit_1632x1224_30fps_dphy_regs) },
	{ 1920, 1080, 0x9a2, ov8856_scg_10bit_1920x1080_30fps_dphy_regs,
	  ARRAY_SIZE(ov8856_scg_10bit_1920x1080_30fps_dphy_regs) },
#endif
};

static const char * const ov8856_test_patterns[] = {
	"Disabled", "Standard Color Bar", "Top-Bottom Darker Color Bar",
	"Right-Left Darker Color Bar", "Bottom-Top Darker Color Bar",
};

struct ov8856 {
	struct device *dev;
	struct regmap *regmap;
	struct clk *xclk;
	struct gpio_desc *shutdown;
	struct gpio_desc *powerdown;
	struct regulator_bulk_data supplies[3];
	struct aml_sensor_debugfs *dbg;
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct v4l2_ctrl_handler ctrls;
	struct v4l2_ctrl *vblank;
	struct v4l2_ctrl *hblank;
	struct v4l2_ctrl *exposure;
	const struct ov8856_mode *mode;
	bool shutdown_release;
	bool streaming;
};

static inline struct ov8856 *to_ov8856(struct v4l2_subdev *sd)
{
	return container_of(sd, struct ov8856, sd);
}

static int ov8856_write16(struct ov8856 *ov8856, unsigned int reg, u16 value)
{
	__be16 data = cpu_to_be16(value);

	return regmap_bulk_write(ov8856->regmap, reg, &data, sizeof(data));
}

static int ov8856_read16(struct ov8856 *ov8856, unsigned int reg, u16 *value)
{
	__be16 data;
	int ret;

	ret = regmap_bulk_read(ov8856->regmap, reg, &data, sizeof(data));
	if (ret)
		return ret;
	*value = be16_to_cpu(data);
	return 0;
}

static u32 ov8856_vblank_def(const struct ov8856_mode *mode)
{
	u32 vblank = OV8856_VTS_DEFAULT - mode->height;

	if (vblank < OV8856_VBLANK_MIN)
		vblank = OV8856_VBLANK_MIN;
	return vblank;
}

static int ov8856_clamp_vblank(struct ov8856 *ov8856)
{
	u16 vts;
	u32 vblank, min_vts;
	int ret;

	if (!ov8856->mode)
		return 0;

	ret = ov8856_read16(ov8856, OV8856_REG_VTS, &vts);
	if (ret)
		return ret;

	vblank = (vts > ov8856->mode->height) ? vts - ov8856->mode->height : 0;
	if (vblank >= OV8856_VBLANK_MIN)
		return 0;

	min_vts = ov8856->mode->height + OV8856_VBLANK_MIN;
	ret = ov8856_write16(ov8856, OV8856_REG_VTS, min_vts);
	if (ret)
		return ret;

	dev_info(ov8856->dev, "vblank 0x%x below min 0x%x, vts clamped to 0x%x\n",
		 vblank, OV8856_VBLANK_MIN, min_vts);
	return 0;
}

static int ov8856_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct ov8856 *ov8856 = container_of(ctrl->handler, struct ov8856, ctrls);
	u32 vts = ov8856->mode->height + ov8856->vblank->val;
	u32 min_vts = ov8856->mode->height + OV8856_VBLANK_MIN;
	u8 exposure[] = { ctrl->val >> 12, ctrl->val >> 4, ctrl->val << 4 };
	int ret;

	if (vts < min_vts)
		vts = min_vts;

	if (ctrl->id == V4L2_CID_VBLANK) {
		u32 max = vts - OV8856_EXPOSURE_MARGIN;

		ret = __v4l2_ctrl_modify_range(ov8856->exposure, OV8856_EXPOSURE_MIN,
					       max, 1, min(max, ov8856->mode->exposure));
		if (ret)
			return ret;
	}

	if (!ov8856->streaming)
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_GAIN:
		ret = ov8856_write16(ov8856, OV8856_REG_ANALOG_GAIN, ctrl->val);
		if (!ret)
			ov8856_clamp_vblank(ov8856);
		return ret;
	case V4L2_CID_DIGITAL_GAIN:
		ret = ov8856_write16(ov8856, OV8856_REG_DIGITAL_GAIN, ctrl->val);
		if (!ret)
			ov8856_clamp_vblank(ov8856);
		return ret;
	case V4L2_CID_EXPOSURE:
		ret = regmap_bulk_write(ov8856->regmap, OV8856_REG_EXPOSURE,
					exposure, sizeof(exposure));
		if (!ret)
			ov8856_clamp_vblank(ov8856);
		return ret;
	case V4L2_CID_VBLANK:
		return ov8856_write16(ov8856, OV8856_REG_VTS, vts);
	case V4L2_CID_TEST_PATTERN:
		return regmap_write(ov8856->regmap, OV8856_REG_TEST_PATTERN,
				    ctrl->val ? BIT(7) | ((ctrl->val - 1) << 2) : 0);
	default:
		return -EINVAL;
	}
}

static const struct v4l2_ctrl_ops ov8856_ctrl_ops = {
	.s_ctrl = ov8856_set_ctrl,
};

static int ov8856_init_controls(struct ov8856 *ov8856)
{
	static const struct v4l2_ctrl_config lanes = {
		.id = V4L2_CID_SENSOR_DATA_LANES,
		.name = "Sensor Data Lanes",
		.type = V4L2_CTRL_TYPE_INTEGER,
		.flags = V4L2_CTRL_FLAG_READ_ONLY,
		.min = OV8856_NUM_LANES, .max = OV8856_NUM_LANES,
		.def = OV8856_NUM_LANES, .step = 1,
	};
	static const struct v4l2_ctrl_config image_mode = {
		.id = V4L2_CID_SENSOR_IMAGE_MODE,
		.name = "Sensor Image Mode",
		.type = V4L2_CTRL_TYPE_INTEGER,
		.min = SENSOR_IMAGE_SDR, .max = SENSOR_IMAGE_SDR,
		.def = SENSOR_IMAGE_SDR, .step = 1,
	};
	struct v4l2_ctrl_handler *hdl = &ov8856->ctrls;
	const struct ov8856_mode *mode = ov8856->mode;
	u32 vblank = ov8856_vblank_def(mode);
	u32 hblank = OV8856_LINE_LENGTH - mode->width;
	struct v4l2_ctrl *ctrl;
	int ret;

	ret = v4l2_ctrl_handler_init(hdl, 10);
	if (ret)
		return ret;

	ctrl = v4l2_ctrl_new_int_menu(hdl, NULL, V4L2_CID_LINK_FREQ, 0, 0, ov8856_link_freq);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_PIXEL_RATE, OV8856_PIXEL_RATE,
			  OV8856_PIXEL_RATE, 1, OV8856_PIXEL_RATE);
	ov8856->hblank = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_HBLANK, hblank, hblank, 1, hblank);
	if (ov8856->hblank)
		ov8856->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ov8856->vblank = v4l2_ctrl_new_std(hdl, &ov8856_ctrl_ops, V4L2_CID_VBLANK,
					  vblank, OV8856_VTS_MAX - mode->height, 1, vblank);
	ov8856->exposure = v4l2_ctrl_new_std(hdl, &ov8856_ctrl_ops, V4L2_CID_EXPOSURE,
					    OV8856_EXPOSURE_MIN,
					    mode->height + vblank - OV8856_EXPOSURE_MARGIN,
					    1, mode->exposure);
	v4l2_ctrl_new_std(hdl, &ov8856_ctrl_ops, V4L2_CID_GAIN, 128, 2047, 1, 128);
	v4l2_ctrl_new_std(hdl, &ov8856_ctrl_ops, V4L2_CID_DIGITAL_GAIN, 1024, 4095, 1, 1024);
	v4l2_ctrl_new_std_menu_items(hdl, &ov8856_ctrl_ops, V4L2_CID_TEST_PATTERN,
				    ARRAY_SIZE(ov8856_test_patterns) - 1, 0, 0,
				    ov8856_test_patterns);
	v4l2_ctrl_new_custom(hdl, &lanes, NULL);
	v4l2_ctrl_new_custom(hdl, &image_mode, NULL);
	ov8856->sd.ctrl_handler = hdl;

	return hdl->error;
}

static int ov8856_enum_mbus_code(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;
	code->code = OV8856_MBUS_CODE;
	return 0;
}

static int ov8856_enum_frame_size(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	const struct ov8856_mode *mode;

	if (fse->index >= ARRAY_SIZE(ov8856_modes) || fse->code != OV8856_MBUS_CODE)
		return -EINVAL;
	mode = &ov8856_modes[fse->index];
	fse->min_width = fse->max_width = mode->width;
	fse->min_height = fse->max_height = mode->height;
	return 0;
}

static int ov8856_set_fmt(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
			   struct v4l2_subdev_format *fmt)
{
	struct ov8856 *ov8856 = to_ov8856(sd);
	const struct ov8856_mode *mode;
	u32 hblank, vblank;

	mode = v4l2_find_nearest_size(ov8856_modes, ARRAY_SIZE(ov8856_modes), width, height,
				      fmt->format.width, fmt->format.height);
	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE && mode != ov8856->mode) {
		if (ov8856->streaming)
			return -EBUSY;

		ov8856->mode = mode;
		hblank = OV8856_LINE_LENGTH - mode->width;
		vblank = ov8856_vblank_def(mode);
		__v4l2_ctrl_modify_range(ov8856->hblank, hblank, hblank, 1, hblank);
		__v4l2_ctrl_modify_range(ov8856->vblank, vblank,
					 OV8856_VTS_MAX - mode->height, 1, vblank);
		__v4l2_ctrl_s_ctrl(ov8856->vblank, vblank);
		ov8856_set_ctrl(ov8856->vblank);
	}

	fmt->format = (struct v4l2_mbus_framefmt) {
		.width = mode->width,
		.height = mode->height,
		.code = OV8856_MBUS_CODE,
		.field = V4L2_FIELD_NONE,
		.colorspace = V4L2_COLORSPACE_RAW,
		.quantization = V4L2_QUANTIZATION_FULL_RANGE,
		.xfer_func = V4L2_XFER_FUNC_NONE,
	};
	*v4l2_subdev_state_get_format(state, fmt->pad) = fmt->format;
	return 0;
}

static int ov8856_init_state(struct v4l2_subdev *sd, struct v4l2_subdev_state *state)
{
	struct v4l2_subdev_format fmt = {
		.which = V4L2_SUBDEV_FORMAT_TRY,
		.format = { .width = ov8856_modes[0].width, .height = ov8856_modes[0].height },
	};

	return ov8856_set_fmt(sd, state, &fmt);
}

static int ov8856_get_selection(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				 struct v4l2_subdev_selection *sel)
{
	const struct v4l2_mbus_framefmt *fmt;

	if (sel->target != V4L2_SEL_TGT_CROP)
		return -EINVAL;

	/* ISP5 uses this rectangle to crop the sensor output. */
	fmt = v4l2_subdev_state_get_format(state, sel->pad);
	sel->r = (struct v4l2_rect) { .width = fmt->width, .height = fmt->height };
	return 0;
}

static int ov8856_get_frame_interval(struct v4l2_subdev *sd, struct v4l2_subdev_state *state,
				      struct v4l2_subdev_frame_interval *fi)
{
	struct ov8856 *ov8856 = to_ov8856(sd);

	if (fi->which != V4L2_SUBDEV_FORMAT_ACTIVE)
		return -EINVAL;
	fi->interval.numerator = OV8856_LINE_LENGTH * (ov8856->mode->height + ov8856->vblank->val);
	fi->interval.denominator = OV8856_PIXEL_RATE;
	return 0;
}

static int ov8856_start_streaming(struct ov8856 *ov8856)
{
	const struct ov8856_mode *mode = ov8856->mode;
	int ret;

	ret = regmap_write(ov8856->regmap, OV8856_REG_RESET, 1);
	if (ret)
		return ret;
	usleep_range(1000, 2000);

	ret = regmap_multi_reg_write(ov8856->regmap,
				     ov8856_scg_10bit_3264x2448_30fps_dphy_regs,
				     ARRAY_SIZE(ov8856_scg_10bit_3264x2448_30fps_dphy_regs));
	if (ret)
		return ret;
	if (mode->num_regs) {
		ret = regmap_multi_reg_write(ov8856->regmap, mode->regs, mode->num_regs);
		if (ret)
			return ret;
	}
	ret = __v4l2_ctrl_handler_setup(&ov8856->ctrls);
	if (ret)
		return ret;

	return regmap_write(ov8856->regmap, OV8856_REG_MODE_SELECT, 1);
}

static int ov8856_set_stream(struct v4l2_subdev *sd, int enable)
{
	struct ov8856 *ov8856 = to_ov8856(sd);
	int ret = 0;

	mutex_lock(ov8856->ctrls.lock);
	if (!!enable == ov8856->streaming)
		goto unlock;

	if (enable) {
		ret = pm_runtime_resume_and_get(ov8856->dev);
		if (ret)
			goto unlock;
		ov8856->streaming = true;
		ret = ov8856_start_streaming(ov8856);
		if (ret) {
			ov8856->streaming = false;
			pm_runtime_put_sync(ov8856->dev);
		}
	} else {
		if (regmap_write(ov8856->regmap, OV8856_REG_MODE_SELECT, 0))
			dev_warn(ov8856->dev, "Failed to enter standby\n");
		ov8856->streaming = false;
		pm_runtime_put_sync(ov8856->dev);
	}

unlock:
	mutex_unlock(ov8856->ctrls.lock);
	return ret;
}

static const struct v4l2_subdev_core_ops ov8856_core_ops = {
	.subscribe_event = v4l2_ctrl_subdev_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_video_ops ov8856_video_ops = {
	.s_stream = ov8856_set_stream,
};

static const struct v4l2_subdev_pad_ops ov8856_pad_ops = {
	.enum_mbus_code = ov8856_enum_mbus_code,
	.enum_frame_size = ov8856_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = ov8856_set_fmt,
	.get_selection = ov8856_get_selection,
	.get_frame_interval = ov8856_get_frame_interval,
};

static const struct v4l2_subdev_ops ov8856_subdev_ops = {
	.core = &ov8856_core_ops,
	.video = &ov8856_video_ops,
	.pad = &ov8856_pad_ops,
};

static const struct v4l2_subdev_internal_ops ov8856_internal_ops = {
	.init_state = ov8856_init_state,
};

static const struct media_entity_operations ov8856_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static int ov8856_power_on(struct device *dev)
{
	struct ov8856 *ov8856 = to_ov8856(dev_get_drvdata(dev));
	int ret;

	ret = regulator_bulk_enable(ARRAY_SIZE(ov8856->supplies), ov8856->supplies);
	if (ret)
		return ret;
	ret = clk_prepare_enable(ov8856->xclk);
	if (ret) {
		regulator_bulk_disable(ARRAY_SIZE(ov8856->supplies), ov8856->supplies);
		return ret;
	}
	gpiod_set_value_cansleep(ov8856->shutdown, ov8856->shutdown_release);
	gpiod_set_value_cansleep(ov8856->powerdown, 0);
	/* Wait at least 8192 XVCLK cycles after releasing the sensor. */
	usleep_range(1500, 2000);
	return 0;
}

static int ov8856_power_off(struct device *dev)
{
	struct ov8856 *ov8856 = to_ov8856(dev_get_drvdata(dev));

	gpiod_set_value_cansleep(ov8856->powerdown, 1);
	gpiod_set_value_cansleep(ov8856->shutdown, !ov8856->shutdown_release);
	clk_disable_unprepare(ov8856->xclk);
	regulator_bulk_disable(ARRAY_SIZE(ov8856->supplies), ov8856->supplies);
	return 0;
}

static int ov8856_parse_endpoint(struct device *dev)
{
	struct v4l2_fwnode_endpoint ep = { .bus_type = V4L2_MBUS_CSI2_DPHY };
	struct fwnode_handle *endpoint;
	int ret;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(dev), NULL);
	if (!endpoint)
		return -EINVAL;
	ret = v4l2_fwnode_endpoint_alloc_parse(endpoint, &ep);
	fwnode_handle_put(endpoint);
	if (ret)
		return ret;

	/* Lane count only. Link rate is reported by V4L2_CID_LINK_FREQ. */
	ret = ep.bus.mipi_csi2.num_data_lanes == OV8856_NUM_LANES ? 0 : -EINVAL;
	v4l2_fwnode_endpoint_free(&ep);
	return ret;
}

static const struct regmap_config ov8856_regmap_config = {
	.reg_bits = 16,
	.val_bits = 8,
};

static int ov8856_identify(struct ov8856 *ov8856, struct i2c_client *client, u16 addr)
{
	struct device *dev = ov8856->dev;
	struct i2c_client *reg_client = client;
	struct regmap *regmap;
	void *group;
	u8 data[3];
	u32 id;
	int ret;

	group = devres_open_group(dev, NULL, GFP_KERNEL);
	if (!group)
		return -ENOMEM;

	if (addr != client->addr) {
		reg_client = devm_i2c_new_dummy_device(dev, client->adapter, addr);
		if (IS_ERR(reg_client)) {
			ret = PTR_ERR(reg_client);
			goto release;
		}
	}

	regmap = devm_regmap_init_i2c(reg_client, &ov8856_regmap_config);
	if (IS_ERR(regmap)) {
		ret = PTR_ERR(regmap);
		goto release;
	}

	ret = regmap_bulk_read(regmap, OV8856_REG_CHIP_ID, data, sizeof(data));
	if (ret) {
		if (ret == -ENXIO || ret == -EREMOTEIO)
			ret = -ENODEV;
		goto release;
	}
	id = (data[0] << 16) | (data[1] << 8) | data[2];
	if (id != OV8856_CHIP_ID) {
		dev_dbg(dev, "Unexpected chip ID 0x%06x at I2C 0x%02x\n", id, addr);
		ret = -ENODEV;
		goto release;
	}

	ov8856->regmap = regmap;
	v4l2_i2c_subdev_set_name(&ov8856->sd, reg_client, "ov8856", NULL);
	devres_remove_group(dev, group);
	dev_info(dev, "Detected OV8856 chip ID 0x%06x at I2C 0x%02x\n", id, addr);
	return 0;

release:
	devres_release_group(dev, group);
	return ret;
}

static int ov8856_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	bool shared_node = of_device_is_compatible(dev->of_node, "amlogic, sensor-a9");
	struct ov8856 *ov8856;
	struct v4l2_subdev *sd;
	int ret;

	ret = ov8856_parse_endpoint(dev);
	if (ret)
		return dev_err_probe(dev, ret, "Expected four CSI-2 lanes\n");

	ov8856 = devm_kzalloc(dev, sizeof(*ov8856), GFP_KERNEL);
	if (!ov8856)
		return -ENOMEM;
	ov8856->dev = dev;
	ov8856->mode = &ov8856_modes[0];
	sd = &ov8856->sd;
	v4l2_i2c_subdev_init(sd, client, &ov8856_subdev_ops);
	sd->internal_ops = &ov8856_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;
	sd->entity.ops = &ov8856_entity_ops;

	ov8856->xclk = devm_clk_get(dev, shared_node ? "xclk" : NULL);
	if (IS_ERR(ov8856->xclk))
		return dev_err_probe(dev, PTR_ERR(ov8856->xclk), "Failed to get xclk\n");
	if (clk_get_rate(ov8856->xclk) != OV8856_XCLK_HZ)
		return dev_err_probe(dev, -EINVAL, "XCLK must run at 24 MHz\n");

	ov8856->supplies[0].supply = "dovdd";
	ov8856->supplies[1].supply = "avdd";
	ov8856->supplies[2].supply = "dvdd";
	ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(ov8856->supplies), ov8856->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to get sensor supplies\n");

	ov8856->powerdown = devm_gpiod_get_optional(dev, "powerdown", GPIOD_OUT_HIGH);
	if (IS_ERR(ov8856->powerdown))
		return dev_err_probe(dev, PTR_ERR(ov8856->powerdown),
				     "Failed to get powerdown GPIO\n");

	/* SDK shared nodes use logical high to release PWDN and RESET. */
	ov8856->shutdown_release = shared_node;
	if (shared_node && !ov8856->powerdown) {
		ov8856->shutdown = devm_gpiod_get(dev, "pwdn", GPIOD_OUT_LOW);
	} else if (shared_node) {
		/* The shared connector can reuse the IR cut line for reset. */
		ov8856->shutdown = devm_gpiod_get_optional(dev, "ircut",
							  GPIOD_OUT_LOW);
		if (!ov8856->shutdown)
			ov8856->shutdown = devm_gpiod_get_optional(dev, "reset",
								  GPIOD_OUT_LOW);
	} else {
		ov8856->shutdown = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	}
	if (IS_ERR(ov8856->shutdown))
		return dev_err_probe(dev, PTR_ERR(ov8856->shutdown),
				     "Failed to get shutdown GPIO\n");

	ret = ov8856_power_on(dev);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to power on sensor\n");

	/* SID selects the physical address independently of the shared node. */
	ret = ov8856_identify(ov8856, client, shared_node ? 0x36 : client->addr);
	if (shared_node && (ret == -ENODEV || ret == -EBUSY))
		ret = ov8856_identify(ov8856, client, 0x10);
	if (ret) {
		if (!shared_node || ret != -ENODEV)
			dev_err_probe(dev, ret, "Failed to identify OV8856\n");
		goto power_off;
	}

	ret = ov8856_init_controls(ov8856);
	if (ret)
		goto free_controls;
	ov8856->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, 1, &ov8856->pad);
	if (ret)
		goto free_controls;
	sd->state_lock = ov8856->ctrls.lock;
	ret = v4l2_subdev_init_finalize(sd);
	if (ret)
		goto cleanup_entity;

	ret = pm_runtime_set_active(dev);
	if (ret)
		goto cleanup_subdev;
	pm_runtime_enable(dev);
	ret = v4l2_async_register_subdev(sd);
	if (ret) {
		dev_err_probe(dev, ret, "Failed to register sensor subdevice\n");
		goto disable_pm;
	}
	pm_runtime_idle(dev);

	ov8856->dbg = aml_sensor_debugfs_create(&(struct aml_sensor_debugfs_cfg) {
		.dev = dev,
		.regmap = ov8856->regmap,
		.lock = ov8856->ctrls.lock,
		.name_prefix = "ov8856",
	});
	return 0;

disable_pm:
	pm_runtime_disable(dev);
	pm_runtime_set_suspended(dev);
cleanup_subdev:
	v4l2_subdev_cleanup(sd);
cleanup_entity:
	media_entity_cleanup(&sd->entity);
free_controls:
	v4l2_ctrl_handler_free(&ov8856->ctrls);
power_off:
	ov8856_power_off(dev);
	return ret;
}

static void ov8856_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct ov8856 *ov8856 = to_ov8856(sd);
	struct device *dev = ov8856->dev;

	aml_sensor_debugfs_remove(ov8856->dbg);
	v4l2_async_unregister_subdev(sd);
	ov8856_set_stream(sd, 0);
	pm_runtime_disable(dev);
	if (!pm_runtime_status_suspended(dev)) {
		ov8856_power_off(dev);
		pm_runtime_set_suspended(dev);
	}
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&ov8856->ctrls);
}

static const struct of_device_id ov8856_of_match[] = {
	{ .compatible = "ovti,ov8856" },
	{ }
};
MODULE_DEVICE_TABLE(of, ov8856_of_match);

static DEFINE_RUNTIME_DEV_PM_OPS(ov8856_pm_ops, ov8856_power_off, ov8856_power_on, NULL);

static struct i2c_driver ov8856_i2c_driver = {
	.driver = {
		.name = "aml-ov8856",
		.of_match_table = ov8856_of_match,
		.pm = pm_ptr(&ov8856_pm_ops),
	},
	.probe = ov8856_probe,
	.remove = ov8856_remove,
};
module_i2c_driver(ov8856_i2c_driver);

MODULE_DESCRIPTION("OmniVision OV8856 CMOS Image Sensor Driver");
MODULE_AUTHOR("Nick Xie <nick@khadas.com>");
MODULE_LICENSE("GPL");
