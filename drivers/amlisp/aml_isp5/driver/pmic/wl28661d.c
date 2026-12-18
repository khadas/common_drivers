// SPDX-License-Identifier: GPL-2.0-only
/*
 * Willsemi WL28661D 4-LDO camera PMIC
 *
 * Two shared rails for dual-camera:
 *   dvdd: LDO1+LDO2 paralleled, 1.2V (0x03/0x04 = 0x64)
 *   avdd: LDO3+LDO4 paralleled, 2.8V (0x05/0x06 = 0x80)
 * Enable 0x0E: never turn only one half of a paralleled pair.
 */

#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>

#define WL28661D_REG_CHIP_REV		0x00
#define WL28661D_CHIP_ID		0x33
#define WL28661D_REG_LDO1		0x03
#define WL28661D_REG_LDO2		0x04
#define WL28661D_REG_LDO3		0x05
#define WL28661D_REG_LDO4		0x06
#define WL28661D_REG_DVDD_OC		0x08
#define WL28661D_REG_AVDD_OC		0x09
#define WL28661D_REG_ENABLE		0x0E

#define WL28661D_DVDD_CODE		0x64
#define WL28661D_AVDD_CODE		0x80
#define WL28661D_OC_LIMIT_MODE		0x49

#define WL28661D_EN_DVDD		(BIT(0) | BIT(1))
#define WL28661D_EN_AVDD		(BIT(2) | BIT(3))

enum {
	WL28661D_DVDD = 0,
	WL28661D_AVDD,
	WL28661D_MAX_REGULATOR,
};

struct wl28661d {
	struct device *dev;
	struct regmap *regmap;
	struct mutex lock;
	struct regulator_dev *rdev[WL28661D_MAX_REGULATOR];
	u8 enable_cache;
};

static const struct regmap_config wl28661d_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0x0F,
};

static int wl28661d_update_enable(struct wl28661d *chip, u8 mask, bool on)
{
	unsigned int val;
	int ret;

	lockdep_assert_held(&chip->lock);

	val = chip->enable_cache;
	if (on)
		val |= mask;
	else
		val &= ~mask;

	ret = regmap_write(chip->regmap, WL28661D_REG_ENABLE, val);
	if (ret)
		return ret;

	chip->enable_cache = val;
	return 0;
}

static int wl28661d_dvdd_enable(struct regulator_dev *rdev)
{
	struct wl28661d *chip = rdev_get_drvdata(rdev);
	int ret;

	mutex_lock(&chip->lock);
	ret = regmap_write(chip->regmap, WL28661D_REG_LDO1, WL28661D_DVDD_CODE);
	if (ret)
		goto out;
	ret = regmap_write(chip->regmap, WL28661D_REG_LDO2, WL28661D_DVDD_CODE);
	if (ret)
		goto out;
	ret = wl28661d_update_enable(chip, WL28661D_EN_DVDD, true);
out:
	mutex_unlock(&chip->lock);
	return ret;
}

static int wl28661d_dvdd_disable(struct regulator_dev *rdev)
{
	struct wl28661d *chip = rdev_get_drvdata(rdev);
	int ret;

	mutex_lock(&chip->lock);
	ret = wl28661d_update_enable(chip, WL28661D_EN_DVDD, false);
	mutex_unlock(&chip->lock);
	return ret;
}

static int wl28661d_avdd_enable(struct regulator_dev *rdev)
{
	struct wl28661d *chip = rdev_get_drvdata(rdev);
	int ret;

	mutex_lock(&chip->lock);
	ret = regmap_write(chip->regmap, WL28661D_REG_LDO3, WL28661D_AVDD_CODE);
	if (ret)
		goto out;
	ret = regmap_write(chip->regmap, WL28661D_REG_LDO4, WL28661D_AVDD_CODE);
	if (ret)
		goto out;
	ret = wl28661d_update_enable(chip, WL28661D_EN_AVDD, true);
out:
	mutex_unlock(&chip->lock);
	return ret;
}

static int wl28661d_avdd_disable(struct regulator_dev *rdev)
{
	struct wl28661d *chip = rdev_get_drvdata(rdev);
	int ret;

	mutex_lock(&chip->lock);
	ret = wl28661d_update_enable(chip, WL28661D_EN_AVDD, false);
	mutex_unlock(&chip->lock);
	return ret;
}

static int wl28661d_is_enabled(struct regulator_dev *rdev)
{
	struct wl28661d *chip = rdev_get_drvdata(rdev);
	u8 mask = (rdev_get_id(rdev) == WL28661D_DVDD) ?
		  WL28661D_EN_DVDD : WL28661D_EN_AVDD;
	int enabled;

	mutex_lock(&chip->lock);
	enabled = (chip->enable_cache & mask) == mask;
	mutex_unlock(&chip->lock);
	return enabled;
}

static int wl28661d_get_voltage(struct regulator_dev *rdev)
{
	if (rdev_get_id(rdev) == WL28661D_DVDD)
		return 1200000;
	return 2800000;
}

static const struct regulator_ops wl28661d_dvdd_ops = {
	.enable = wl28661d_dvdd_enable,
	.disable = wl28661d_dvdd_disable,
	.is_enabled = wl28661d_is_enabled,
	.get_voltage = wl28661d_get_voltage,
};

static const struct regulator_ops wl28661d_avdd_ops = {
	.enable = wl28661d_avdd_enable,
	.disable = wl28661d_avdd_disable,
	.is_enabled = wl28661d_is_enabled,
	.get_voltage = wl28661d_get_voltage,
};

static const struct regulator_desc wl28661d_desc[] = {
	{
		.name = "wl28661d_dvdd",
		.of_match = of_match_ptr("dvdd"),
		.id = WL28661D_DVDD,
		.ops = &wl28661d_dvdd_ops,
		.type = REGULATOR_VOLTAGE,
		.owner = THIS_MODULE,
		.n_voltages = 1,
		.fixed_uV = 1200000,
		.enable_time = 2000,
	},
	{
		.name = "wl28661d_avdd",
		.of_match = of_match_ptr("avdd"),
		.id = WL28661D_AVDD,
		.ops = &wl28661d_avdd_ops,
		.type = REGULATOR_VOLTAGE,
		.owner = THIS_MODULE,
		.n_voltages = 1,
		.fixed_uV = 2800000,
		.enable_time = 2000,
	},
};

static int wl28661d_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct wl28661d *chip;
	struct regulator_config config = { };
	unsigned int chip_id = 0;
	int i, ret;

	chip = devm_kzalloc(dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = dev;
	mutex_init(&chip->lock);
	i2c_set_clientdata(client, chip);

	chip->regmap = devm_regmap_init_i2c(client, &wl28661d_regmap_config);
	if (IS_ERR(chip->regmap))
		return PTR_ERR(chip->regmap);

	ret = regmap_read(chip->regmap, WL28661D_REG_CHIP_REV, &chip_id);
	if (ret) {
		dev_err(dev, "failed to read chip id: %d\n", ret);
		return ret;
	}
	if (chip_id != WL28661D_CHIP_ID) {
		dev_err(dev, "unexpected chip id 0x%02x (want 0x%02x)\n",
			chip_id, WL28661D_CHIP_ID);
		return -ENODEV;
	}

	ret = regmap_write(chip->regmap, WL28661D_REG_DVDD_OC,
			   WL28661D_OC_LIMIT_MODE);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to set DVDD overcurrent mode\n");

	ret = regmap_write(chip->regmap, WL28661D_REG_AVDD_OC,
			   WL28661D_OC_LIMIT_MODE);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to set AVDD overcurrent mode\n");

	ret = regmap_write(chip->regmap, WL28661D_REG_ENABLE, 0);
	if (ret)
		return dev_err_probe(dev, ret, "Failed to disable LDOs\n");

	config.dev = dev;
	config.driver_data = chip;

	for (i = 0; i < WL28661D_MAX_REGULATOR; i++) {
		chip->rdev[i] = devm_regulator_register(dev, &wl28661d_desc[i],
							&config);
		if (IS_ERR(chip->rdev[i])) {
			ret = PTR_ERR(chip->rdev[i]);
			dev_err(dev, "register regulator %s failed: %d\n",
				wl28661d_desc[i].name, ret);
			return ret;
		}
	}

	dev_info(dev, "WL28661D probe ok, id=0x%02x\n", chip_id);
	return 0;
}

static const struct of_device_id wl28661d_of_match[] = {
	{ .compatible = "willsemi,wl28661d" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, wl28661d_of_match);

static struct i2c_driver wl28661d_i2c_driver = {
	.probe = wl28661d_probe,
	.driver = {
		.name = "wl28661d",
		.of_match_table = of_match_ptr(wl28661d_of_match),
	},
};

module_i2c_driver(wl28661d_i2c_driver);

MODULE_DESCRIPTION("Willsemi WL28661D camera PMIC regulator");
MODULE_LICENSE("GPL");
