// SPDX-License-Identifier: GPL-2.0
/*
 * maxim max96712 quad GMSL2 deserializer driver
 */
#ifdef pr_fmt
#undef pr_fmt
#endif
#define pr_fmt(fmt) "[max96712]:%s:%d: " fmt, __func__, __LINE__

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of_graph.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/version.h>

#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>
#include <linux/of_gpio.h>

#include "../i2c_api.h"

#include "serializer.h"
#include "max96712.h"
#include "max96712_gmsl.h"
#include "../aml-sensor-ctrls.h"

// #include "max96712_avm_drv.h"

#define MAX_SENSOR_NUM 4

enum max96712_link
{
    LINK_A = 0,
    LINK_B,
    LINK_C,
    LINK_D
};

enum max96712_video_pipe
{
    VIDEO_PIPE_0 = 0,
    VIDEO_PIPE_1,
    VIDEO_PIPE_2,
    VIDEO_PIPE_3
};

struct max96712_regval
{
    u16 reg;
    u8 val;
};

struct max96712_mode
{
    u32 width;
    u32 height;

    const struct max96712_regval *data;
    u32 data_size;
};

struct max96712_drv
{
    int index;
    struct i2c_client *client;
    struct v4l2_subdev sd;
    struct media_pad pads[1];

    struct v4l2_ctrl_handler ctrl_handler;

    struct v4l2_ctrl *link_freq;
    struct v4l2_ctrl *test_pattern;
    struct v4l2_ctrl *data_lanes;
    struct
    {
        struct v4l2_ctrl *hflip;
        struct v4l2_ctrl *vflip;
    };

    u8 nlanes;
    enum max96712_pattern pattern;

    struct v4l2_mbus_framefmt current_format;
    struct max96712_mode *current_mode;
    struct gpio_desc *rst_gpio;
    struct mutex lock;
    struct aml_sensor_debugfs *dbg;
    int frame_sync_fps;

    u32 sensor_type;
    u32 ser_type;
    u8 ser_connect_map;
    u8 aggregation_enable;
    u32 deskew_enable;
    struct max96712_dev des_dev;
    struct serializer_dev ser_devs[MAX_SENSOR_NUM];
};

struct max96712_pixfmt
{
    u32 code;
    u32 min_width;
    u32 max_width;
    u32 min_height;
    u32 max_height;
    u8 bpp;
};

static struct max96712_pixfmt max96712_formats[] = {
    {MEDIA_BUS_FMT_UYVY8_2X8, 1920, 1920, 1536, 1536, 16}};

static const s64 max96712_link_freq[] = {
    MAX96712_DPLL_FREQ * 1000000 / 2,
};

static const struct max96712_regval max96712_default_settings[] = {};

/* Mode configs */
static struct max96712_mode max96712_max96705_modes[] = {
    {
        .width = 1280,
        .height = 800,

        .data = max96712_default_settings,
        .data_size = ARRAY_SIZE(max96712_default_settings),
    },
    {
        .width = 1280,
        .height = 800 * 4,

        .data = max96712_default_settings,
        .data_size = ARRAY_SIZE(max96712_default_settings),
    },
    {
        .width = 1280 * 4,
        .height = 800,

        .data = max96712_default_settings,
        .data_size = ARRAY_SIZE(max96712_default_settings),
    }
};

static struct max96712_mode max96712_max96717_modes[] = {
    {
        .width = 1920,
        .height = 1536,
        .data = max96712_default_settings,
        .data_size = ARRAY_SIZE(max96712_default_settings),
    }
};

static struct max96712_mode max96712_max96717_freerun_1920x1080_modes[] = {
    {
        .width = 1920,
        .height = 1080,
        .data = max96712_default_settings,
        .data_size = ARRAY_SIZE(max96712_default_settings),
    }
};

static inline struct max96712_drv *to_max96712(struct v4l2_subdev *sd)
{
    return container_of(sd, struct max96712_drv, sd);
}

int max96712_deserializer_init(struct max96712_drv *max96712)
{
    enum gmsl_type ser_gmsl_type = max96712->ser_type == SERIALIZER_TYPE_MAX96705 ? GMSL_1_TYPE : GMSL_2_TYPE;
    int fps = max96712->ser_type == SERIALIZER_TYPE_MAX96705 ? 25 : 30;

    // reset deserializer
    max96712_reset(&max96712->des_dev); // delay is done inside.

    // optional step 2.5  - for 1.2V vdd.
    max96712_enable_vdd_ldo_regulator(&max96712->des_dev);

    max96712_rlms_init(&max96712->des_dev);

    max96712_cmu_init(&max96712->des_dev);

    max96712_set_video_en(&max96712->des_dev, max96712->ser_connect_map);

    max96712_set_link_rate(&max96712->des_dev);

    max96712_set_coax(&max96712->des_dev);

    // disable mipi
    max96712_mipi_enable(&max96712->des_dev, false);

    max96712_gmsl_disable_link(&max96712->des_dev, ser_gmsl_type);

    if (max96712->ser_type == SERIALIZER_TYPE_MAX96705)
    {
        max96712_gmsl_1_set_him_mode(&max96712->des_dev, 1);
        max96712_gmsl_1_set_hs_de_mode(&max96712->des_dev, 0);
        max96712_gmsl_1_set_dbl_hven_mode(&max96712->des_dev, 1);
        max96712_yuv_mux_mode(&max96712->des_dev);
    }

    //max96712_link_oneshot_reset(&max96712->des_dev);

    max96712_enable_video_pipe(&max96712->des_dev, max96712->ser_connect_map);

    max96712_link_software_override(&max96712->des_dev);

    if (0 == max96712->aggregation_enable)
    {
        dev_info(&max96712->client->dev, "pipe-2-controller setting");
        max96712_video_pipe_2_mipi_controller(&max96712->des_dev, max96712->ser_connect_map, false);
    }

    max96712_mipi_configure(&max96712->des_dev, MIPI_MODE_2x4LANES);

    if (max96712->sensor_type == SENSOR_TYPE_AVM)
    {
        max96712_framesync_init(&max96712->des_dev, ser_gmsl_type, fps);
    } else {
        dev_info(&max96712->client->dev, "not using framesync");
    }

    if (max96712->aggregation_enable)
    {
        dev_info(&max96712->client->dev, "using aggregation, one super frame");
        max96712_aggregation_init(&max96712->des_dev, 0x0F);
    } else {
        dev_info(&max96712->client->dev, "not using aggregation");
    }
    max96712_set_deskew(&max96712->des_dev, max96712->deskew_enable);
    return 0;
}

int max96712_cfg_des_serializer(struct max96712_drv *max96712)
{
    int ret = 0;
    struct device *dev = &max96712->client->dev;
    int link_idx = 0;
    enum gmsl_type ser_gmsl_type = max96712->ser_type == SERIALIZER_TYPE_MAX96705 ? GMSL_1_TYPE : GMSL_2_TYPE;
    int connected_sensor_count = 0;

    ret = max96712_deserializer_init(max96712);
    if (ret)
    {
        dev_err(dev, "Failed to init des dev. ret = %d\n", ret);
        return ret;
    }

    // ============= serializer hw related init each link ===============
    for (link_idx = LINK_A; link_idx <= LINK_D; ++link_idx)
    {
        if (0 == max96712_gmsl_link_enable_and_lock(&max96712->des_dev, ser_gmsl_type, link_idx))
        {
            ret = 0;
            if (max96712->sensor_type == SENSOR_TYPE_AVM)
            {
                ret = serializer_init(&max96712->ser_devs[link_idx], link_idx);
            }
            if (ret)
            {
                dev_err(dev, "Failed to init ser dev. ret = %d\n", ret);
            }
            else
            {
                connected_sensor_count++;
            }
        }
    }

    if (max96712->ser_type == SERIALIZER_TYPE_MAX96705)
    {
        dev_info(dev, "set cross vs");
        max96712_set_cross_vs(&max96712->des_dev);
    }

    // enable all links and oneshot reset.
    max96712_gmsl_enable_link(&max96712->des_dev, ser_gmsl_type, max96712->ser_connect_map);
    max96712_link_oneshot_reset(&max96712->des_dev);

    dev_info(dev, "connected %d sensors\n", connected_sensor_count);

    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int max96712_enum_mbus_code(struct v4l2_subdev *sd,
                                   struct v4l2_subdev_state *cfg,
                                   struct v4l2_subdev_mbus_code_enum *code)
#else
static int max96712_enum_mbus_code(struct v4l2_subdev *sd,
                                   struct v4l2_subdev_pad_config *cfg,
                                   struct v4l2_subdev_mbus_code_enum *code)
#endif
{
    if (code->pad != 0)
        return -EINVAL;
    if (code->index >= ARRAY_SIZE(max96712_formats))
        return -EINVAL;

    code->code = max96712_formats[code->index].code;
    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int max96712_enum_frame_size(struct v4l2_subdev *sd,
                                    struct v4l2_subdev_state *cfg,
                                    struct v4l2_subdev_frame_size_enum *fse)
#else
static int max96712_enum_frame_size(struct v4l2_subdev *sd,
                                    struct v4l2_subdev_pad_config *cfg,
                                    struct v4l2_subdev_frame_size_enum *fse)
#endif
{
    if (fse->index >= ARRAY_SIZE(max96712_formats))
        return -EINVAL;

    fse->min_width = max96712_formats[fse->index].min_width;
    fse->min_height = max96712_formats[fse->index].min_height;

    fse->max_width = max96712_formats[fse->index].max_width;
    fse->max_height = max96712_formats[fse->index].max_height;

    return 0;
}

static int max96712_s_stream(struct v4l2_subdev *sd, int enable)
{
    int ret = 0;
    struct max96712_drv *max96712 = to_max96712(sd);

    if (enable)
    {
        ret = pm_runtime_get_sync(&max96712->client->dev);
        if (ret < 0)
        {
            dev_err(&max96712->client->dev, "pm_runtime_get_sync failed, ret = %d\n", ret);
            goto err_return;
        }

        ret = max96712_cfg_des_serializer(max96712);
        if (ret)
        {
            dev_err(&max96712->client->dev, "Failed to cfg des serializer. ret = %d\n", ret);
            goto err_return;
        }
        max96712_mipi_enable(&max96712->des_dev, true);
    }
    else
    {
        max96712_mipi_enable(&max96712->des_dev, false);
        pm_runtime_put(&max96712->client->dev);
    }

err_return:
    return ret;
}

static const struct v4l2_subdev_video_ops max96712_video_ops = {
    .s_stream = max96712_s_stream,
};

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int max96712_get_pad_format(struct v4l2_subdev *sd,
                                   struct v4l2_subdev_state *cfg,
                                   struct v4l2_subdev_format *format)
#else
static int max96712_get_pad_format(struct v4l2_subdev *sd,
                                   struct v4l2_subdev_pad_config *cfg,
                                   struct v4l2_subdev_format *format)
#endif
{
    struct max96712_drv *max96712 = to_max96712(sd);
    struct v4l2_mbus_framefmt *fmt;

    if (format->pad != 0)
        return -EINVAL;

    if (format->which == V4L2_SUBDEV_FORMAT_TRY)
    {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        fmt = &cfg->pads[format->pad].format;
#else
        fmt = v4l2_subdev_get_try_format(&max96712->sd, cfg,
                                         format->pad);
#endif
    }
    else
        fmt = &max96712->current_format;

    format->format = *fmt;
    return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0))
static int max96712_set_pad_format(struct v4l2_subdev *sd,
                                   struct v4l2_subdev_state *cfg,
                                   struct v4l2_subdev_format *fmt)
#else
static int max96712_set_pad_format(struct v4l2_subdev *sd,
                                   struct v4l2_subdev_pad_config *cfg,
                                   struct v4l2_subdev_format *fmt)
#endif
{
    struct max96712_drv *max96712 = to_max96712(sd);

    struct max96712_mode *mode;

    struct v4l2_mbus_framefmt *format;

    unsigned int i;

    dev_info(&max96712->client->dev, "%s  w %d, h %d code 0x%x in\n",
             __func__, fmt->format.width, fmt->format.height, fmt->format.code);

    mutex_lock(&max96712->lock);

    if (max96712->ser_type == SERIALIZER_TYPE_MAX96705)
    {
        mode = v4l2_find_nearest_size(max96712_max96705_modes,
                                      ARRAY_SIZE(max96712_max96705_modes),
                                      width, height,
                                      fmt->format.width, fmt->format.height);
    }
    else
    {
        if (max96712->sensor_type == SENSOR_TYPE_AVM)
            mode = &max96712_max96717_modes[0];
        else
            mode = &max96712_max96717_freerun_1920x1080_modes[0];
    }

    fmt->format.width = mode->width;
    fmt->format.height = mode->height;

    for (i = 0; i < ARRAY_SIZE(max96712_formats); i++)
    {
        if (max96712_formats[i].code == fmt->format.code)
        {
            dev_err(&max96712->client->dev, "find matched format 0x%x, idx %d \n", fmt->format.code, i);
            break;
        }
    }

    if (i >= ARRAY_SIZE(max96712_formats))
    {
        i = 0;
        dev_err(&max96712->client->dev, "No format. reset i = 0\n");
    }

    fmt->format.code = max96712_formats[i].code;

    fmt->format.field = V4L2_FIELD_NONE;

    if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
    {
        dev_err(&max96712->client->dev, " try format\n");
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
        format = &cfg->pads[fmt->pad].format;
#else
        format = v4l2_subdev_get_try_format(sd, cfg, fmt->pad);
#endif
    }
    else
    {
        dev_err(&max96712->client->dev, "set format, w %d, h %d, code 0x%x\n",
                fmt->format.width, fmt->format.height,
                fmt->format.code);
        format = &max96712->current_format;
        max96712->current_mode = mode;
    }

    *format = fmt->format;
    mutex_unlock(&max96712->lock);

    return 0;
}

static int max96712_get_selection(struct v4l2_subdev *sd,
                                  struct v4l2_subdev_state *state,
                                  struct v4l2_subdev_selection *sel)
{
    int rtn = 0;
    struct max96712_drv *max96712 = to_max96712(sd);

    switch (sel->target)
    {
    case V4L2_SEL_TGT_CROP:
    {
        sel->r.top = 0;
        sel->r.left = 0;
        sel->r.width = max96712->current_mode->width;
        sel->r.height = max96712->current_mode->height;

        break;
    }
    case V4L2_SEL_TGT_CROP_DEFAULT:
        sel->r.top = 0;
        sel->r.left = 0;
        sel->r.width = max96712->current_mode->width;
        sel->r.height = max96712->current_mode->height;

        break;

    default:
        rtn = -EINVAL;
        dev_err(&max96712->client->dev, "Error support target: 0x%x\n", sel->target);
        break;
    }
    return rtn;
}

static int max96712_entity_init_state(struct v4l2_subdev *subdev,
                                      struct v4l2_subdev_state *state)
{
    struct max96712_drv *max96712 = to_max96712(subdev);

    struct v4l2_subdev_format fmt = {
        .which = V4L2_SUBDEV_FORMAT_TRY,
        .format = {
            .width = 1280,
            .height = 800,
        },
    };

    if (max96712->ser_type == SERIALIZER_TYPE_MAX96705)
    {
        fmt.format.width = 1280;
        fmt.format.height = 800;
    }
    else
    {
        if (max96712->sensor_type == SENSOR_TYPE_AVM)
        {
            fmt.format.width = 1920;
            fmt.format.height = 1536;
        }
        else
        {
            fmt.format.width = 1920;
            fmt.format.height = 1080;
        }
    }

    max96712_set_pad_format(subdev, state, &fmt);

    return 0;
}

static const struct v4l2_subdev_pad_ops max96712_pad_ops = {

    .enum_mbus_code = max96712_enum_mbus_code,
    .enum_frame_size = max96712_enum_frame_size,

    .get_fmt = max96712_get_pad_format,
    .set_fmt = max96712_set_pad_format,

    .get_selection = max96712_get_selection,
};

static const struct v4l2_subdev_ops max96712_subdev_ops = {
    .video = &max96712_video_ops,
    .pad = &max96712_pad_ops,
};

static const struct v4l2_subdev_internal_ops max96712_internal_ops = {
    .init_state = max96712_entity_init_state,
};

static const struct media_entity_operations max96712_subdev_entity_ops = {
    .link_validate = v4l2_subdev_link_validate,
};

static const char *const max96712_test_pattern[] = {
    "Checkerboard",
    "Gradient",
};

static int max96712_s_ctrl(struct v4l2_ctrl *ctrl)
{
    struct max96712_drv *max96712 =
        container_of(ctrl->handler, struct max96712_drv, ctrl_handler);

    switch (ctrl->id)
    {
    case V4L2_CID_TEST_PATTERN:
        max96712->pattern = ctrl->val ? MAX96712_PATTERN_GRADIENT : MAX96712_PATTERN_CHECKERBOARD;
        break;
    case V4L2_CID_SENSOR_SERIALIZER_MAP:
        max96712->ser_connect_map = ctrl->val;
        dev_info(&max96712->client->dev, "ser_connect_map = %d\n", max96712->ser_connect_map);
        break;
    }
    return 0;
}

static const struct v4l2_ctrl_ops max96712_ctrl_ops = {
    .s_ctrl = max96712_s_ctrl,
};

static const struct v4l2_ctrl_config max96712_image_mode_cfg = {
    .ops = &max96712_ctrl_ops,
    .id = V4L2_CID_SENSOR_IMAGE_MODE,
    .name = "MAX96712 image mode",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .min = 0,
    .max = 0,
    .step = 1,
    .def = 0,
};

static const struct v4l2_ctrl_config max96712_serializer_map_cfg = {
    .ops = &max96712_ctrl_ops,
    .id = V4L2_CID_SENSOR_SERIALIZER_MAP,
    .name = "MAX96712 serializer map",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = 1,
    .max = 0xF,
    .step = 1,
    .def = 1,
};

static int max96712_v4l2_init_ctrl(struct max96712_drv *max96712)
{
    v4l2_ctrl_handler_init(&max96712->ctrl_handler, 5);

    max96712->link_freq = v4l2_ctrl_new_int_menu(&max96712->ctrl_handler,
                                                 NULL,
                                                 V4L2_CID_LINK_FREQ,
                                                 ARRAY_SIZE(max96712_link_freq) - 1,
                                                 0, max96712_link_freq);

    if (max96712->link_freq)
        max96712->link_freq->flags |= V4L2_CTRL_FLAG_READ_ONLY;

    max96712->hflip = v4l2_ctrl_new_std(&max96712->ctrl_handler, &max96712_ctrl_ops,
                                        V4L2_CID_HFLIP, 0, 1, 1, 0);
    max96712->vflip = v4l2_ctrl_new_std(&max96712->ctrl_handler, &max96712_ctrl_ops,
                                        V4L2_CID_VFLIP, 0, 1, 1, 0);
    v4l2_ctrl_cluster(2, &max96712->hflip);

    v4l2_ctrl_new_custom(&max96712->ctrl_handler, &max96712_image_mode_cfg, NULL);
    v4l2_ctrl_new_custom(&max96712->ctrl_handler, &max96712_serializer_map_cfg, NULL);

    max96712->sd.ctrl_handler = &max96712->ctrl_handler;
    return max96712->ctrl_handler.error;
}

static int max96712_v4l2_register(struct max96712_drv *max96712)
{

    int ret;

    v4l2_i2c_subdev_init(&max96712->sd, max96712->client, &max96712_subdev_ops);

    max96712->sd.internal_ops = &max96712_internal_ops;
    max96712->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
    max96712->sd.dev = &max96712->client->dev;

    max96712->sd.entity.ops = &max96712_subdev_entity_ops;
    max96712->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;

    max96712->pads[0].flags = MEDIA_PAD_FL_SOURCE;

    ret = media_entity_pads_init(&max96712->sd.entity, 1, max96712->pads);
    if (ret < 0)
    {
        dev_err(&max96712->client->dev, "Could not register media entity\n");
        goto error;
    }

    ret = v4l2_subdev_init_finalize(&max96712->sd);
    if (ret < 0)
    {
        dev_err(&max96712->client->dev, "subdev initialization error %d\n", ret);
        goto error;
    }

    v4l2_set_subdevdata(&max96712->sd, max96712);

    ret = v4l2_async_register_subdev(&max96712->sd);
    if (ret < 0)
    {
        dev_err(&max96712->client->dev, "Unable to register subdevice\n");
        goto error;
    }

    return 0;
error:
    v4l2_ctrl_handler_free(&max96712->ctrl_handler);

    return ret;
}

int max96712_avm_sensor_id(struct i2c_client *client)
{
    if (max96722_detect(client))
    {
        dev_info(&client->dev, "found connected max96722\n");
        return 0;
    }

    if (max96712_detect(client))
    {
        dev_info(&client->dev, "found connected max96712\n");
        return 0;
    }

    dev_err(&client->dev, "no max96712 or max96722 connected\n");

    return -1;
}

static int max96712_power_on(struct max96712_drv *max96712)
{
    int ret;

    if (!max96712)
        return -ENODEV;

    if (max96712->rst_gpio)
        gpiod_set_value_cansleep(max96712->rst_gpio, 1);

    usleep_range(100000, 101000);

    dev_info(&max96712->client->dev, "max96712 power on\n");

    return 0;
}

static void max96712_power_off(struct max96712_drv *max96712)
{
    if (!max96712)
        return;

    if (max96712->rst_gpio)
        gpiod_set_value_cansleep(max96712->rst_gpio, 0);

    dev_info(&max96712->client->dev, "max96712 power off\n");
}

static struct max96712_drv *max96712_get_from_dev(struct device *dev)
{
    struct i2c_client *client = to_i2c_client(dev);
    struct v4l2_subdev *sd = i2c_get_clientdata(client);

    if (sd)
        return to_max96712(sd);

    return dev_get_drvdata(dev);
}

int max96712_avm_suspend(struct device *dev)
{
    struct max96712_drv *max96712 = max96712_get_from_dev(dev);

    if (!max96712)
    {
        dev_err(dev, "max96712 suspend - invalid max96712 object\n");
        return 0;
    }

    max96712_power_off(max96712);
    return 0;
}

int max96712_avm_resume(struct device *dev)
{
    struct max96712_drv *max96712 = max96712_get_from_dev(dev);

    if (!max96712)
    {
        dev_err(dev, "max96712 resume - invalid max96712 object\n");
        return 0;
    }

    max96712_power_on(max96712);
    return 0;
}

static const struct dev_pm_ops max96712_pm_ops = {
    SYSTEM_SLEEP_PM_OPS(max96712_avm_suspend, max96712_avm_resume)
    SET_RUNTIME_PM_OPS(max96712_avm_suspend, max96712_avm_resume, NULL)
};

static int max96712_parse_serializer(struct max96712_drv *max96712)
{
    struct device *dev = &max96712->client->dev;
    u32 tmp_dts_val = 0;

    if (of_property_read_u32(dev->of_node, "index", &max96712->index))
    {
        dev_err(dev, "Failed to read sensor index. default to 0\n");
        max96712->index = 0;
    }
    if (of_property_read_u32(dev->of_node, "deskew", &max96712->deskew_enable))
    {
        dev_err(dev, "Failed to read deskew enable. default to 1\n");
        max96712->deskew_enable = 1;
    }
    dev_info(dev, "deskew enable is %d\n", max96712->deskew_enable);
    if (of_property_read_u32(dev->of_node, "ser_type", &max96712->ser_type))
    {
        dev_err(dev, "Failed to read serializer type. default to 96717\n");
        max96712->ser_type = SERIALIZER_TYPE_MAX96717;
    }
    dev_info(dev, "serializer type is %d\n", max96712->ser_type);

    if (of_property_read_u32(dev->of_node, "sensor_type", &max96712->sensor_type))
    {
        dev_err(dev, "Failed to read sensor type. default to %d\n", SENSOR_TYPE_DMS);
        max96712->sensor_type = SENSOR_TYPE_DMS;
    }
    dev_info(dev, "sensor type is %d\n", max96712->sensor_type);

    if (max96712->sensor_type == SENSOR_TYPE_AVM)
    {
        max96712->ser_connect_map = 0x0f;
    }
    else
    {
        max96712->ser_connect_map = 0x03;
    }
    dev_info(dev, "sensor connect map is 0x%02x\n", max96712->ser_connect_map);

    max96712->aggregation_enable = 0;
    if (of_property_read_u32(dev->of_node, "aggregation_enable", &tmp_dts_val))
    {
        dev_err(dev, "Failed to read aggregation enable. default to 0\n");
        max96712->aggregation_enable = 0;
    }
    else
    {
        max96712->aggregation_enable = tmp_dts_val & 0x01;
    }
    dev_info(dev, "aggregation enable is %d\n", max96712->aggregation_enable);

    return 0;
}

static int max96712_parse_power(struct max96712_drv *max96712)
{
    max96712->rst_gpio = devm_gpiod_get_optional(&max96712->client->dev, "reset", GPIOD_OUT_HIGH);
    return 0;
}

int max96712_probe(struct i2c_client *client)
{
    struct device *dev = &client->dev;
    struct max96712_drv *max96712;

    int ret = -EINVAL;
    int link_idx = 0;

    max96712 = devm_kzalloc(dev, sizeof(struct max96712_drv), GFP_KERNEL);
    if (!max96712)
    {
        dev_err(dev, "Failed to alloc max96712_drv\n");
        return -ENOMEM;
    }

    max96712->nlanes = 4;
    max96712->client = client;
    dev_set_drvdata(dev, max96712);

    mutex_init(&max96712->lock);

    max96712_parse_serializer(max96712);

    max96712_parse_power(max96712);

    // ======= set i2c client to deserializer and serizlizer ====
    max96712_set_i2c_client(&max96712->des_dev, client);

    ret = max96712_init_regmap(client, &max96712->des_dev);
    if (ret)
    {
        dev_err(dev, "Failed to init regmap. ret = %d\n", ret);
        return ret;
    }

    for (link_idx = 0; link_idx <= LINK_D; ++link_idx)
    {
        max96712->ser_devs[link_idx].index = link_idx;
        max96712->ser_devs[link_idx].client = client;
        max96712->ser_devs[link_idx].type = max96712->ser_type;
    }

    // ========== deserializer hw related init ====================

    ret = max96712_power_on(max96712);
    if (ret)
    {
        dev_err(dev, "Failed to power on for chip ID read: %d\n", ret);
        max96712_power_off(max96712);
        goto free_max96712;
    }

    ret = max96712_avm_sensor_id(max96712->client);
    if (ret)
    {
        dev_err(dev, "Chip ID check failed: %d\n", ret);
        max96712_power_off(max96712);
        goto free_max96712;
    }

    max96712_power_off(max96712);

    // ==========  v4l2 related init ====================

    ret = max96712_v4l2_init_ctrl(max96712);
    if (ret)
    {
        dev_err(dev, "init ctrl error, continue....");
    }

    ret = max96712_v4l2_register(max96712);
    if (ret)
    {
        dev_err(dev, "v4l2 register error, continue");
        goto free_ctrl;
    }

    pm_runtime_enable(dev);

    dev_info(dev, "max96712 probe ok\n");

    return 0;
free_ctrl:
    v4l2_ctrl_handler_free(&max96712->ctrl_handler);
free_max96712:
    devm_kfree(dev, max96712);
    return ret;
}

static void max96712_remove(struct i2c_client *client)
{
    struct v4l2_subdev *sd = i2c_get_clientdata(client);
    struct max96712_drv *max96712 = to_max96712(sd);
    struct device *dev = &client->dev;

    v4l2_async_unregister_subdev(sd);
    media_entity_cleanup(&sd->entity);
    v4l2_ctrl_handler_free(sd->ctrl_handler);

    mutex_destroy(&max96712->lock);
    devm_kfree(dev, max96712);
}

static const struct of_device_id max96712_of_match[] = {
    {.compatible = "max,max96712"},
    {/* sentinel */}};

MODULE_DEVICE_TABLE(of, max96712_of_match);

static struct i2c_driver max96712_i2c_driver = {
    .probe = max96712_probe,
    .remove = max96712_remove,
    .driver = {
        .name = "max96712",
        .pm = &max96712_pm_ops,
        .of_match_table = of_match_ptr(max96712_of_match),
    },
};

module_i2c_driver(max96712_i2c_driver);

MODULE_DESCRIPTION("max96712 Driver");
MODULE_AUTHOR("zhiwei.zhang <zhiwei.zhang@amlogic.com>");
MODULE_LICENSE("Dual BSD/GPL");
