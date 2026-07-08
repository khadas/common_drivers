// SPDX-License-Identifier: GPL-2.0-only
/*
 * Shared procfs focus control for aml_isp5 lens drivers.
 */
#include <linux/array_size.h>
#include <linux/bits.h>
#include <linux/clk.h>
#include <linux/container_of.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/mod_devicetable.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/types.h>
#include <linux/units.h>
#include <linux/regmap.h>

#include <media/v4l2-ctrls.h>
#include <media/v4l2-event.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#include "../lens-debugfs.h"

#define V4L2_CID_AML_BASE            (V4L2_CID_BASE + 0x1000)
#define V4L2_CID_AML_LENS_MOVING     (V4L2_CID_AML_BASE + 0x006)

/* gt97xx chip info register and name */
#define GT97XX_IC_INFO_REG 0x00
#define GT9768_ID 0xE9
#define GT9769_ID 0xFE
#define GT97XX_NAME "gt97xx"

/*
 * Power control register 0x02
 * Bit[0] PD: 0 normal, 1 power down
 */
#define GT97XX_PD_CONTROL_REG 0x02
#define GT97XX_PD_MODE_OFF 0x00
#define GT97XX_PD_MODE_EN BIT(0)

/*
 * Driving Mode register 0x06 (Table 7-5)
 * Bit[7] SDC_EN: 0 Direct, 1 SDC
 * Bit[3:0] SDC_MODE
 *   0000 SDC_A, 0100 SDC_B, 1000 SDC_C, 0011 SSDC; others -> Direct
 */
#define GT97XX_DRIVING_MODE_REG 0x06
#define GT97XX_SDC_EN BIT(7)
#define GT97XX_SDC_MODE_MASK 0x0F
#define GT97XX_SDC_MODE_A 0x0
#define GT97XX_SDC_MODE_B 0x4
#define GT97XX_SDC_MODE_C 0x8
#define GT97XX_SDC_MODE_SSDC 0x3

/* Settling time: 0x07 PRESC, 0x08 SDCT
 * tVIB = (3.81ms + SDCT * 0.03ms) * PRESC_scaler
 * PRESC: 00->1, 01->2, 10->4, 11->8
 */
#define GT97XX_PRESC_REG 0x07
#define GT97XX_SDCT_REG 0x08
#define GT97XX_PRESC_MASK 0x03
#define GT97XX_SDCT_MASK 0x7F

/*
 * Compile-time drive config (change these macros as needed).
 * DRIVE_MODE: DIRECT / SDC_A / SDC_B / SDC_C / SSDC
 * PRESC: 0..3 -> scaler 1/2/4/8
 * SDCT: 0..127
 * tVIB = (3.81ms + SDCT * 0.03ms) * scaler
 */
#define GT97XX_DRIVE_DIRECT    0
#define GT97XX_DRIVE_SDC_A    1
#define GT97XX_DRIVE_SDC_B    2
#define GT97XX_DRIVE_SDC_C    3
#define GT97XX_DRIVE_SSDC    4

#define GT97XX_CFG_DRIVE_MODE    GT97XX_DRIVE_SDC_A
#define GT97XX_CFG_PRESC    3
#define GT97XX_CFG_SDCT        0

#if (GT97XX_CFG_DRIVE_MODE == GT97XX_DRIVE_SDC_A)
#define GT97XX_CFG_DRIVING_REGVAL    (GT97XX_SDC_EN | GT97XX_SDC_MODE_A)
#elif (GT97XX_CFG_DRIVE_MODE == GT97XX_DRIVE_SDC_B)
#define GT97XX_CFG_DRIVING_REGVAL    (GT97XX_SDC_EN | GT97XX_SDC_MODE_B)
#elif (GT97XX_CFG_DRIVE_MODE == GT97XX_DRIVE_SDC_C)
#define GT97XX_CFG_DRIVING_REGVAL    (GT97XX_SDC_EN | GT97XX_SDC_MODE_C)
#elif (GT97XX_CFG_DRIVE_MODE == GT97XX_DRIVE_SSDC)
#define GT97XX_CFG_DRIVING_REGVAL    (GT97XX_SDC_EN | GT97XX_SDC_MODE_SSDC)
#else
#define GT97XX_CFG_DRIVING_REGVAL    0x00
#endif

#define GT97XX_CFG_PRESC_REGVAL    ((GT97XX_CFG_PRESC) & GT97XX_PRESC_MASK)
#define GT97XX_CFG_SDCT_REGVAL    ((GT97XX_CFG_SDCT) & GT97XX_SDCT_MASK)

/*
 * DAC is a 10bit address to control the VCM position.
 * DAC_MSB: D[9:8] (ADD: 0x03)
 * DAC_LSB: D[7:0] (ADD: 0x04)
 */
#define GT97XX_DAC_ADDR_REG 0x03

#define GT97XX_MAX_FOCUS_POS (BIT(10) - 1)

/* Status RO: bit0 BUSY — 1 ringing operating, 0 ringing ended */
#define GT97XX_STATUS_REG 0x05
#define GT97XX_STATUS_BUSY BIT(0)

#define GT97XX_SLEEP_US (1 * USEC_PER_MSEC)

enum vcm_giantec_reg_desc {
    GT_IC_INFO_REG,
    GT_PD_CONTROL_REG,
    GT_DAC_ADDR_REG,
    GT_STATUS_REG,
    GT_DRIVING_MODE_REG,
    GT_PRESC_REG,
    GT_SDCT_REG,
    GT_MAX_REG
};

struct vcm_giantec_of_data {
    unsigned int id;
    unsigned int regs[GT_MAX_REG];
};

static const char *const gt97xx_supply_names[] = {
    "vin",
    "vdd",
};

static bool gt97xx_volatile_reg(struct device *dev, unsigned int reg)
{
    /* 0x05 BUSY changes in HW; must not be served from regmap cache. */
    return reg == GT97XX_STATUS_REG;
}

static const struct regmap_config gt97xx_regmap_config = {
    .reg_bits = 8,
    .val_bits = 8,
    .cache_type = REGCACHE_RBTREE,
    .volatile_reg = gt97xx_volatile_reg,
};

/* gt97xx device structure */
struct gt97xx {
    struct v4l2_subdev sd;

    struct regulator_bulk_data supplies[ARRAY_SIZE(gt97xx_supply_names)];

    struct v4l2_ctrl_handler ctrls;
    struct v4l2_ctrl *focus;
    struct v4l2_ctrl *moving;

    struct regmap *regmap;

    const struct vcm_giantec_of_data *chip;

    struct aml_lens_debugfs *dbg;
};

static inline struct gt97xx *sd_to_gt97xx(struct v4l2_subdev *subdev)
{
    return container_of(subdev, struct gt97xx, sd);
}

struct regval_list {
    u8 reg_num;
    u8 value;
};

static int gt97xx_set_dac(struct gt97xx *gt97xx, u16 val)
{
    int ret;
    u8 dac_addr = gt97xx->chip->regs[GT_DAC_ADDR_REG];

    ret = regmap_write(gt97xx->regmap, dac_addr, (val >> 8) & 0x03);
    if (ret < 0)
        return ret;

    return regmap_write(gt97xx->regmap, dac_addr + 1, val & 0xFF);
}

static int gt97xx_clear_powerdown(struct gt97xx *gt97xx)
{
    return regmap_write(gt97xx->regmap,
                gt97xx->chip->regs[GT_PD_CONTROL_REG],
                GT97XX_PD_MODE_OFF);
}

static int gt97xx_apply_driving_mode(struct gt97xx *gt97xx)
{
    int ret;

    ret = gt97xx_clear_powerdown(gt97xx);
    if (ret < 0)
        return ret;

    ret = regmap_write(gt97xx->regmap,
               gt97xx->chip->regs[GT_DRIVING_MODE_REG],
               GT97XX_CFG_DRIVING_REGVAL);
    if (ret < 0)
        return ret;

    ret = regmap_write(gt97xx->regmap,
               gt97xx->chip->regs[GT_PRESC_REG],
               GT97XX_CFG_PRESC_REGVAL);
    if (ret < 0)
        return ret;

    return regmap_write(gt97xx->regmap,
                gt97xx->chip->regs[GT_SDCT_REG],
                GT97XX_CFG_SDCT_REGVAL);
}

static int gt97xx_set_focus_pos(struct gt97xx *gt97xx, u16 target)
{
    int ret;

    ret = gt97xx_apply_driving_mode(gt97xx);
    if (ret < 0)
        return ret;

    /* Direct or SDC: one DAC write; SDC curve is handled by chip */
    return gt97xx_set_dac(gt97xx, target);
}

static int gt97xx_get_pos(struct gt97xx *gt97xx, u16 *val)
{
    int ret;
    u8 dac_addr = gt97xx->chip->regs[GT_DAC_ADDR_REG];
    unsigned int msb, lsb;
    ret = regmap_read(gt97xx->regmap, dac_addr, &msb);
    if (ret < 0) {
        pr_err("gt97xx_get_pos: failed to read msb");
        return -1;
    }
    ret = regmap_read(gt97xx->regmap, dac_addr + 1, &lsb);
    if (ret < 0) {
        pr_err("gt97xx_get_pos: failed to read lsb");
        return -1;
    }
    *val = ((msb & 0x03) << 8) | (lsb & 0xFF);
    pr_info("gt97xx_get_pos: %d", *val);
    return 0;
}

static int gt97xx_identify_module(struct gt97xx *gt97xx)
{
    int ret;
    unsigned int ic_id;
    struct i2c_client *client = v4l2_get_subdevdata(&gt97xx->sd);

    ret = regmap_read(gt97xx->regmap, gt97xx->chip->regs[GT_IC_INFO_REG], &ic_id);
    if (ret < 0)
        return ret;

    if (ic_id != gt97xx->chip->id) {
        dev_err(&client->dev, "chip id mismatch: 0x%x!=0x%x",
            gt97xx->chip->id, ic_id);
        return -1;
    }

    return 0;
}

static int gt97xx_init(struct gt97xx *gt97xx)
{
    int ret;
    u16 target = gt97xx->focus->val;

    ret = gt97xx_identify_module(gt97xx);
    if (ret < 0)
        return ret;

    ret = gt97xx_apply_driving_mode(gt97xx);
    if (ret < 0)
        return ret;

    fsleep(GT97XX_SLEEP_US);

    return gt97xx_set_dac(gt97xx, target);
}

static int gt97xx_release(struct gt97xx *gt97xx)
{
    /* Keep last focus position; do not ramp DAC back to 0 on close/suspend. */
    return 0;
}

static int gt97xx_power_on(struct device *dev)
{
    struct v4l2_subdev *sd = dev_get_drvdata(dev);
    struct gt97xx *gt97xx = sd_to_gt97xx(sd);
    int ret;

    ret = regulator_bulk_enable(ARRAY_SIZE(gt97xx_supply_names),
                    gt97xx->supplies);
    if (ret < 0)
        dev_err(dev, "failed to enable regulators\n");

    return ret;
}

static int gt97xx_power_off(struct device *dev)
{
    struct v4l2_subdev *sd = dev_get_drvdata(dev);
    struct gt97xx *gt97xx = sd_to_gt97xx(sd);
    int ret;

    ret = regulator_bulk_disable(ARRAY_SIZE(gt97xx_supply_names),
                     gt97xx->supplies);
    if (ret < 0)
        dev_err(dev, "failed to disable regulators\n");

    return ret;
}

static int gt97xx_runtime_suspend(struct device *dev)
{
    struct v4l2_subdev *sd = dev_get_drvdata(dev);
    struct gt97xx *gt97xx = sd_to_gt97xx(sd);

    gt97xx_release(gt97xx);
    gt97xx_power_off(dev);

    return 0;
}

static int gt97xx_runtime_resume(struct device *dev)
{
    struct v4l2_subdev *sd = dev_get_drvdata(dev);
    struct gt97xx *gt97xx = sd_to_gt97xx(sd);
    int ret;

    ret = gt97xx_power_on(dev);
    if (ret < 0) {
        dev_err(dev, "failed to power_on\n");
        return ret;
    }

    /* Need waited before sending I2C commands after power-up */
    fsleep(GT97XX_SLEEP_US);

    ret = gt97xx_init(gt97xx);
    if (ret < 0)
        goto disable_power;

    return 0;

disable_power:
    gt97xx_power_off(dev);

    return ret;
}

static int gt97xx_set_ctrl(struct v4l2_ctrl *ctrl)
{
    struct gt97xx *gt97xx =
        container_of(ctrl->handler, struct gt97xx, ctrls);

    if (ctrl->id != V4L2_CID_FOCUS_ABSOLUTE)
        return -EINVAL;

    return gt97xx_set_focus_pos(gt97xx, ctrl->val);
}

static int gt97xx_get_moving_status(struct gt97xx *gt97xx)
{
    int ret;
    unsigned int status;

    ret = regmap_read(gt97xx->regmap, gt97xx->chip->regs[GT_STATUS_REG], &status);
    if (ret < 0)
        return ret;

    /* Status 0x05 D0 BUSY: 1=ringing operating, 0=ended */
    return (status & GT97XX_STATUS_BUSY) ? 1 : 0;
}

static int gt97xx_get_ctrl(struct v4l2_ctrl *ctrl)
{
    struct gt97xx *gt97xx =
        container_of(ctrl->handler, struct gt97xx, ctrls);
    u16 pos;
    int moving;

    if (ctrl->id == V4L2_CID_AML_LENS_MOVING) {
        moving = gt97xx_get_moving_status(gt97xx);
        if (moving < 0)
            return moving;
        ctrl->val = moving;
        return 0;
    }

    if (ctrl->id != V4L2_CID_FOCUS_ABSOLUTE)
        return -EINVAL;

    if (gt97xx_get_pos(gt97xx, &pos) < 0)
        return -EIO;

    ctrl->val = pos;
    return 0;
}

static const struct v4l2_ctrl_ops gt97xx_ctrl_ops = {
    .s_ctrl = gt97xx_set_ctrl,
    .g_volatile_ctrl = gt97xx_get_ctrl,
};

static const struct v4l2_ctrl_config gt97xx_focus_ctrl_cfg = {
    .ops = &gt97xx_ctrl_ops,
    .id = V4L2_CID_FOCUS_ABSOLUTE,
    .name = "focus_absolute",
    .type = V4L2_CTRL_TYPE_INTEGER,
    /*
     * VOLATILE: GET reads live DAC via g_volatile_ctrl.
     * EXECUTE_ON_WRITE: SET must call s_ctrl (VOLATILE alone skips it).
     */
    .flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
    .min = 0,
    .max = GT97XX_MAX_FOCUS_POS,
    .step = 1,
    .def = 1,
};

static const struct v4l2_ctrl_config gt97xx_moving_ctrl_cfg = {
    .ops = &gt97xx_ctrl_ops,
    .id = V4L2_CID_AML_LENS_MOVING,
    .flags = V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_READ_ONLY,
    .name = "lens is moving",
    .type = V4L2_CTRL_TYPE_INTEGER,
    .min = 0,
    .max = 1,
    .step = 1,
    .def = 0,
};

static int gt97xx_open(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
    return pm_runtime_resume_and_get(sd->dev);
}

static int gt97xx_close(struct v4l2_subdev *sd, struct v4l2_subdev_fh *fh)
{
    return pm_runtime_put(sd->dev);
}

static const struct v4l2_subdev_internal_ops gt97xx_int_ops = {
    .open = gt97xx_open,
    .close = gt97xx_close,
};

static const struct v4l2_subdev_core_ops gt97xx_core_ops = {
    .subscribe_event = v4l2_ctrl_subdev_subscribe_event,
    .unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_ops gt97xx_ops = {
    .core = &gt97xx_core_ops,
};

static int gt97xx_init_controls(struct gt97xx *gt97xx)
{
    struct v4l2_ctrl_handler *hdl = &gt97xx->ctrls;

    v4l2_ctrl_handler_init(hdl, 2);

    gt97xx->focus = v4l2_ctrl_new_custom(hdl, &gt97xx_focus_ctrl_cfg, NULL);
    gt97xx->moving = v4l2_ctrl_new_custom(hdl, &gt97xx_moving_ctrl_cfg, NULL);

    if (hdl->error)
        return hdl->error;

    gt97xx->sd.ctrl_handler = hdl;

    return 0;
}

static int gt97xx_probe(struct i2c_client *client)
{
    struct device *dev = &client->dev;
    struct gt97xx *gt97xx;
    unsigned int i;
    int ret;

    gt97xx = devm_kzalloc(dev, sizeof(*gt97xx), GFP_KERNEL);
    if (!gt97xx)
        return -ENOMEM;

    gt97xx->regmap = devm_regmap_init_i2c(client, &gt97xx_regmap_config);
    if (IS_ERR(gt97xx->regmap))
        return dev_err_probe(dev, PTR_ERR(gt97xx->regmap),
                     "failed to init Regmap\n");

    /* Initialize subdev */
    v4l2_i2c_subdev_init(&gt97xx->sd, client, &gt97xx_ops);

    gt97xx->chip = device_get_match_data(dev);

    for (i = 0; i < ARRAY_SIZE(gt97xx_supply_names); i++)
        gt97xx->supplies[i].supply = gt97xx_supply_names[i];

    ret = devm_regulator_bulk_get(dev, ARRAY_SIZE(gt97xx_supply_names),
                      gt97xx->supplies);
    if (ret < 0)
        return dev_err_probe(dev, ret,
                     "failed to get regulators\n");

    /* Initialize controls */
    ret = gt97xx_init_controls(gt97xx);
    if (ret)
        goto err_free_handler;

    /* Initialize subdev */
    gt97xx->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
    gt97xx->sd.internal_ops = &gt97xx_int_ops;
    gt97xx->sd.entity.function = MEDIA_ENT_F_LENS;
    // sprintf(gt97xx->sd.name, "c4-lens");
    // strcpy(gt97xx->sd.entity.name, GT97XX_NAME);

    ret = media_entity_pads_init(&gt97xx->sd.entity, 0, NULL);
    if (ret < 0)
        goto err_free_handler;

    /* Power on and initialize hardware */
    ret = gt97xx_runtime_resume(dev);
    if (ret < 0) {
        dev_err_probe(dev, ret, "failed to power on\n");
        goto err_clean_entity;
    }

    pm_runtime_set_active(dev);
    pm_runtime_enable(dev);
    pm_runtime_set_autosuspend_delay(dev, 1000);
    pm_runtime_use_autosuspend(dev);
    pm_runtime_idle(dev);

    ret = v4l2_async_register_subdev(&gt97xx->sd);
    if (ret < 0) {
        dev_err_probe(dev, ret, "failed to register V4L2 subdev\n");
        goto err_power_off;
    }

    gt97xx->dbg = aml_lens_debugfs_create(
        &(struct aml_lens_debugfs_cfg){
            .dev = dev,
            .focus = gt97xx->focus,
            .max_focus = GT97XX_MAX_FOCUS_POS,
            .name_prefix = GT97XX_NAME,
        });

    return 0;

err_power_off:
    pm_runtime_disable(dev);
err_clean_entity:
    media_entity_cleanup(&gt97xx->sd.entity);
err_free_handler:
    v4l2_ctrl_handler_free(&gt97xx->ctrls);

    return ret;
}

static void gt97xx_remove(struct i2c_client *client)
{
    struct v4l2_subdev *sd = i2c_get_clientdata(client);
    struct gt97xx *gt97xx = sd_to_gt97xx(sd);

    aml_lens_debugfs_remove(gt97xx->dbg);
    v4l2_async_unregister_subdev(&gt97xx->sd);
    v4l2_ctrl_handler_free(&gt97xx->ctrls);
    media_entity_cleanup(&gt97xx->sd.entity);
    pm_runtime_disable(&client->dev);
    if (!pm_runtime_status_suspended(&client->dev))
        gt97xx_runtime_suspend(&client->dev);
    pm_runtime_set_suspended(&client->dev);
}

static DEFINE_RUNTIME_DEV_PM_OPS(gt97xx_pm_ops,
                 gt97xx_runtime_suspend,
                 gt97xx_runtime_resume,
                 NULL);

static const struct vcm_giantec_of_data gt9768_data = {
    .id = GT9768_ID,
    .regs[GT_IC_INFO_REG] = GT97XX_IC_INFO_REG,
    .regs[GT_PD_CONTROL_REG] = GT97XX_PD_CONTROL_REG,
    .regs[GT_DAC_ADDR_REG] = GT97XX_DAC_ADDR_REG,
    .regs[GT_STATUS_REG] = GT97XX_STATUS_REG,
    .regs[GT_DRIVING_MODE_REG] = GT97XX_DRIVING_MODE_REG,
    .regs[GT_PRESC_REG] = GT97XX_PRESC_REG,
    .regs[GT_SDCT_REG] = GT97XX_SDCT_REG,
};

static const struct vcm_giantec_of_data gt9769_data = {
    .id = GT9769_ID,
    .regs[GT_IC_INFO_REG] = GT97XX_IC_INFO_REG,
    .regs[GT_PD_CONTROL_REG] = GT97XX_PD_CONTROL_REG,
    .regs[GT_DAC_ADDR_REG] = GT97XX_DAC_ADDR_REG,
    .regs[GT_STATUS_REG] = GT97XX_STATUS_REG,
    .regs[GT_DRIVING_MODE_REG] = GT97XX_DRIVING_MODE_REG,
    .regs[GT_PRESC_REG] = GT97XX_PRESC_REG,
    .regs[GT_SDCT_REG] = GT97XX_SDCT_REG,
};

static const struct of_device_id gt97xx_of_table[] = {
    { .compatible = "giantec,gt9768", .data = &gt9768_data },
    { .compatible = "giantec,gt9769", .data = &gt9769_data },
    {}
};
MODULE_DEVICE_TABLE(of, gt97xx_of_table);

static struct i2c_driver gt97xx_i2c_driver = {
    .driver = {
        .name = GT97XX_NAME,
        .pm = pm_ptr(&gt97xx_pm_ops),
        .of_match_table = gt97xx_of_table,
    },
    .probe = gt97xx_probe,
    .remove = gt97xx_remove,
};
module_i2c_driver(gt97xx_i2c_driver);

MODULE_AUTHOR("Yang Chen <yang.chen@amlogic.com>");
MODULE_DESCRIPTION("GT97xx VCM driver");
MODULE_LICENSE("GPL");