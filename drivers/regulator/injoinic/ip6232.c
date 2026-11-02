// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/mfd/core.h>
#include <linux/mfd/injoinic-ip6232.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>

/*
 * Buck DVS wait (uV/us): core delay_us ~= |dV| / ramp_delay.
 * Rise-only sizing (DVFS: raise V before raise f). Buck1 HW rise
 * ~2.8..4.2 mV/us -> worst rise ~2.8 mV/us = 2800 uV/us. LDOs omit this.
 */
#define IP6232_RAMP_DELAY		2800

/*
 * Voltage linear ranges named by Vout window (mV), not rail index.
 * Companion *_nvolt (= max_sel + 1) used by IP6232_*_REG_DESC via
 * token paste: _ranges##_nvolt.
 */
static const struct linear_range ip6232_buck_562_1200[] = {
	REGULATOR_LINEAR_RANGE(562500, 0x0, 0x33, 12500), /* 0.5625~1.2V */
};

/*
 * DCDC3/4 are paralleled on some boards; the factory OTP may set
 * DCDC4 VSET to 0x3f (1.35V) even though datasheet recommends only
 * 0x0~0x33. The formula is linear over the full 6-bit field, so keep
 * reading/reporting the real boot state instead of failing
 * registration; the writable range is limited by DT min/max.
 */
static const struct linear_range ip6232_buck_562_1350[] = {
	REGULATOR_LINEAR_RANGE(562500, 0x0, 0x3f, 12500), /* 0.5625~1.35V */
};

/*
 * DCDC7: Vout = 0.45V + 12.5mV * code; vendor keeps the table from
 * code 0x04 (0.5V), recommended window 0x09~0x3c. Default voltage is
 * set by DCVSEL pin/OTP (e.g. floating -> 0.5V = code 0x04); read it
 * instead of failing registration. Writable range is limited by DT
 * min/max.
 */
static const struct linear_range ip6232_buck_450_1200[] = {
	REGULATOR_LINEAR_RANGE(500000, 0x4, 0x3c, 12500), /* 0.5~1.2V */
};

static const struct linear_range ip6232_buck_650_2100[] = {
	REGULATOR_LINEAR_RANGE(650000, 0x0, 0x74, 12500), /* 0.65~2.1V */
	REGULATOR_LINEAR_RANGE(2100000, 0x74, 0x7f, 0),   /* clamp 2.1V */
};

static const struct linear_range ip6232_buck_1500_3300[] = {
	REGULATOR_LINEAR_RANGE(1500000, 0x0, 0x48, 25000), /* 1.5~3.3V */
};

static const struct linear_range ip6232_ldo_550_1000[] = {
	REGULATOR_LINEAR_RANGE(550000, 0x0, 0x24, 12500), /* 0.55~1.0V */
};

static const struct linear_range ip6232_ldo_650_1800[] = {
	REGULATOR_LINEAR_RANGE(650000, 0x0, 0x2e, 25000), /* 0.65~1.8V */
};

static const struct linear_range ip6232_ldo_1625_2000[] = {
	REGULATOR_LINEAR_RANGE(1625000, 0x0, 0xf, 25000), /* 1.625~2.0V */
};

static const struct linear_range ip6232_ldo_1000_3300[] = {
	REGULATOR_LINEAR_RANGE(1000000, 0x0, 0x5c, 25000), /* 1.0~3.3V */
};

enum {
	ip6232_buck_562_1200_nvolt	= 0x33 + 1,
	ip6232_buck_562_1350_nvolt	= 0x3f + 1,
	ip6232_buck_450_1200_nvolt	= 0x3c + 1, /* from code 0x04 (0.5V), base 0.45V */
	ip6232_buck_650_2100_nvolt	= 0x7f + 1,
	ip6232_buck_1500_3300_nvolt	= 0x48 + 1,
	ip6232_ldo_550_1000_nvolt	= 0x24 + 1,
	ip6232_ldo_650_1800_nvolt	= 0x2e + 1,
	ip6232_ldo_1625_2000_nvolt	= 0xf + 1,
	ip6232_ldo_1000_3300_nvolt	= 0x5c + 1,
};

/* number of entries in each linear_range array (checkpatch-safe: token
 * paste in the desc macros instead of ARRAY_SIZE() on a macro argument)
 */
enum {
	ip6232_buck_562_1200_nrange	= 1,
	ip6232_buck_562_1350_nrange	= 1,
	ip6232_buck_450_1200_nrange	= 1,
	ip6232_buck_650_2100_nrange	= 2,
	ip6232_buck_1500_3300_nrange	= 1,
	ip6232_ldo_550_1000_nrange	= 1,
	ip6232_ldo_650_1800_nrange	= 1,
	ip6232_ldo_1625_2000_nrange	= 1,
	ip6232_ldo_1000_3300_nrange	= 1,
};

/*
 * Regulator IDs - DO NOT rename or reorder casually.
 *
 * Name: the suffix after IP6232_ID_ must match the regulator .name /
 * of_match string used in IP6232_*_REG_DESC(NAME, ...), because the
 * macros form IP6232_ID_##NAME via token paste. Value / order: numeric
 * ids index VSET and EN register helpers. Bucks stay 0..11 contiguous;
 * LDOs contiguous from LDO_REG1.
 */
enum ip6232_reg_id {
	IP6232_ID_BUCK_REG1,
	IP6232_ID_BUCK_REG2,
	IP6232_ID_BUCK_REG3,
	IP6232_ID_BUCK_REG4,
	IP6232_ID_BUCK_REG5,
	IP6232_ID_BUCK_REG6,
	IP6232_ID_BUCK_REG7,
	IP6232_ID_BUCK_REG8,
	IP6232_ID_BUCK_REG9,
	IP6232_ID_BUCK_REG10,
	IP6232_ID_BUCK_REG11,
	IP6232_ID_BUCK_REG12,
	IP6232_ID_LDO_REG1,
	IP6232_ID_LDO_REG2,
	IP6232_ID_LDO_REG3,
	IP6232_ID_LDO_REG4,
	IP6232_ID_LDO_REG5,
	IP6232_ID_LDO_REG6,
	IP6232_ID_LDO_REG7,
	IP6232_ID_LDO_REG8,
	IP6232_ID_LDO_REG9,
	IP6232_ID_LDO_REG10,
	IP6232_ID_LDO_REG11,
	IP6232_ID_MAX,
};

/*
 * LDO VSET uses logical high-page addresses (0x100 + bus offset, i.e. the
 * datasheet addresses); the MFD regmap callbacks switch PAGE_SEL around
 * each high-page access.
 */
#define IP6232_LDO_IDX(id)		((id) - IP6232_ID_LDO_REG1)

struct ip6232_regulator {
	struct regmap *regmap;
};

/*
 * Fault interrupts from the PMIC. Every virtual IRQ handed to this
 * cell is one event id (enum ip6232_irq); all IRQs share one handler
 * that receives the id as data. The cell resources start at
 * IP6232_IRQ_OT and run consecutively to the end of the enum, so
 * resource i carries event id IP6232_IRQ_OT + i. Events are reported
 * to the log for now; regulator_notifier_call_chain() wiring can be
 * added per id once a board needs the consumer notification.
 */
static struct platform_device *ip6232_reg_irq_pdev;

static irqreturn_t ip6232_reg_irq_handler(int irq, void *data)
{
	unsigned int id = (unsigned long)data;

	dev_info(&ip6232_reg_irq_pdev->dev, "regulator irq: event %u\n", id);

	return IRQ_HANDLED;
}

static int ip6232_regulator_request_irqs(struct platform_device *pdev)
{
	unsigned int id;
	int i, irq, ret;

	BUILD_BUG_ON(IP6232_IRQ_OT + 1 != IP6232_IRQ_VSYS_PLUGIN);
	BUILD_BUG_ON(IP6232_IRQ_VSYS_OV + 1 != IP6232_IRQ_DCDC1_UV);

	ip6232_reg_irq_pdev = pdev;

	for (i = 0; i < pdev->num_resources; i++) {
		irq = platform_get_irq_optional(pdev, i);
		if (irq < 0)
			continue; /* not wired on this board */

		id = IP6232_IRQ_OT + i;
		ret = devm_request_threaded_irq(&pdev->dev, irq, NULL,
						ip6232_reg_irq_handler,
						IRQF_ONESHOT,
						"ip6232-regulator",
						(void *)(unsigned long)id);
		if (ret) {
			dev_err(&pdev->dev, "failed to request IRQ %d: %d\n",
				irq, ret);
			return ret;
		}
	}

	return 0;
}

/*
 * High-page VSET regs are logical addresses >= 0x100; plain regmap
 * calls are page-safe (MFD core range support), no manual paging.
 */
static int ip6232_get_voltage_sel(struct regulator_dev *rdev)
{
	unsigned int val;
	int ret;

	ret = regmap_read(rdev_get_regmap(rdev), rdev->desc->vsel_reg, &val);
	if (ret)
		return ret;

	val &= rdev->desc->vsel_mask;
	val >>= ffs(rdev->desc->vsel_mask) - 1;

	return val;
}

static int ip6232_set_voltage_sel(struct regulator_dev *rdev,
				  unsigned int sel)
{
	sel <<= ffs(rdev->desc->vsel_mask) - 1;

	return regmap_update_bits(rdev_get_regmap(rdev),
				  rdev->desc->vsel_reg,
				  rdev->desc->vsel_mask, sel);
}

static const struct regulator_ops ip6232_ops = {
	.list_voltage		= regulator_list_voltage_linear_range,
	.map_voltage		= regulator_map_voltage_linear_range,
	.get_voltage_sel	= ip6232_get_voltage_sel,
	.set_voltage_sel	= ip6232_set_voltage_sel,
	.enable			= regulator_enable_regmap,
	.disable		= regulator_disable_regmap,
	.is_enabled		= regulator_is_enabled_regmap,
};

/*
 * BUCK/LDO desc: (_name, _ranges, _mask)
 * n_voltages / n_linear_ranges come from the _ranges##_nvolt /
 * _ranges##_nrange enums; id/vsel/enable from IP6232_ID_##_name.
 */
#define IP6232_BUCK_REG_DESC(_name, _ranges, _mask)			\
	{								\
		.name			= #_name,			\
		.of_match		= of_match_ptr(#_name),		\
		.regulators_node	= of_match_ptr("regulators"),	\
		.id			= IP6232_ID_##_name,		\
		.type			= REGULATOR_VOLTAGE,		\
		.ops			= &ip6232_ops,			\
		.n_voltages		= _ranges##_nvolt,		\
		.linear_ranges		= (_ranges),			\
		.n_linear_ranges	= _ranges##_nrange,		\
		.vsel_reg		= IP6232_REG_BUCK_VSET(IP6232_ID_##_name),\
		.vsel_mask		= (_mask),			\
		.enable_reg		= IP6232_REG_BUCK_EN(IP6232_ID_##_name),\
		.enable_mask		= IP6232_BUCK_EN_MASK(IP6232_ID_##_name),\
		.ramp_delay		= IP6232_RAMP_DELAY,		\
		.owner			= THIS_MODULE,			\
	}

#define IP6232_LDO_REG_DESC(_name, _ranges, _mask)			\
	{								\
		.name			= #_name,			\
		.of_match		= of_match_ptr(#_name),		\
		.regulators_node	= of_match_ptr("regulators"),	\
		.id			= IP6232_ID_##_name,		\
		.type			= REGULATOR_VOLTAGE,		\
		.ops			= &ip6232_ops,			\
		.n_voltages		= _ranges##_nvolt,		\
		.linear_ranges		= (_ranges),			\
		.n_linear_ranges	= _ranges##_nrange,		\
		.vsel_reg		= IP6232_VSET_REG_##_name,		\
		.vsel_mask		= (_mask),			\
		.enable_reg		= IP6232_REG_LDO_EN(IP6232_LDO_IDX(IP6232_ID_##_name)),\
		.enable_mask		= IP6232_LDO_EN_MASK(IP6232_LDO_IDX(IP6232_ID_##_name)),\
		.owner			= THIS_MODULE,			\
	}

static const struct regulator_desc ip6232_regulators[IP6232_ID_MAX] = {
	/* DCDC1~6: 0.5625~1.2V, 6-bit VSET */
	IP6232_BUCK_REG_DESC(BUCK_REG1, ip6232_buck_562_1200, GENMASK(5, 0)),
	IP6232_BUCK_REG_DESC(BUCK_REG2, ip6232_buck_562_1200, GENMASK(5, 0)),
	IP6232_BUCK_REG_DESC(BUCK_REG3, ip6232_buck_562_1200, GENMASK(5, 0)),
	IP6232_BUCK_REG_DESC(BUCK_REG4, ip6232_buck_562_1350, GENMASK(5, 0)),
	IP6232_BUCK_REG_DESC(BUCK_REG5, ip6232_buck_562_1200, GENMASK(5, 0)),
	IP6232_BUCK_REG_DESC(BUCK_REG6, ip6232_buck_562_1200, GENMASK(5, 0)),
	/* DCDC7: same Vout, code from 0x04, 7-bit VSET */
	IP6232_BUCK_REG_DESC(BUCK_REG7, ip6232_buck_450_1200, GENMASK(6, 0)),
	/* DCDC8: 0.5625~1.2V, 6-bit VSET */
	IP6232_BUCK_REG_DESC(BUCK_REG8, ip6232_buck_562_1200, GENMASK(5, 0)),
	/* DCDC9: 0.65~2.1V */
	IP6232_BUCK_REG_DESC(BUCK_REG9, ip6232_buck_650_2100, GENMASK(6, 0)),
	/* DCDC10: 0.5625~1.2V, 6-bit VSET */
	IP6232_BUCK_REG_DESC(BUCK_REG10, ip6232_buck_562_1200, GENMASK(5, 0)),
	/* DCDC11: 0.65~2.1V */
	IP6232_BUCK_REG_DESC(BUCK_REG11, ip6232_buck_650_2100, GENMASK(6, 0)),
	/* DCDC12: 1.5~3.3V */
	IP6232_BUCK_REG_DESC(BUCK_REG12, ip6232_buck_1500_3300, GENMASK(6, 0)),
	/* LDO1~4: 0.55~1.0V */
	IP6232_LDO_REG_DESC(LDO_REG1, ip6232_ldo_550_1000, GENMASK(5, 0)),
	IP6232_LDO_REG_DESC(LDO_REG2, ip6232_ldo_550_1000, GENMASK(5, 0)),
	IP6232_LDO_REG_DESC(LDO_REG3, ip6232_ldo_550_1000, GENMASK(5, 0)),
	IP6232_LDO_REG_DESC(LDO_REG4, ip6232_ldo_550_1000, GENMASK(5, 0)),
	/* LDO5~6: 0.65~1.8V */
	IP6232_LDO_REG_DESC(LDO_REG5, ip6232_ldo_650_1800, GENMASK(5, 0)),
	IP6232_LDO_REG_DESC(LDO_REG6, ip6232_ldo_650_1800, GENMASK(5, 0)),
	/* LDO7: 1.625~2.0V, low nibble @0x127 */
	IP6232_LDO_REG_DESC(LDO_REG7, ip6232_ldo_1625_2000, GENMASK(3, 0)),
	/* LDO8: 1.625~2.0V, high nibble @0x127 */
	IP6232_LDO_REG_DESC(LDO_REG8, ip6232_ldo_1625_2000, GENMASK(7, 4)),
	/* LDO9~11: 1.0~3.3V */
	IP6232_LDO_REG_DESC(LDO_REG9, ip6232_ldo_1000_3300, GENMASK(6, 0)),
	IP6232_LDO_REG_DESC(LDO_REG10, ip6232_ldo_1000_3300, GENMASK(6, 0)),
	IP6232_LDO_REG_DESC(LDO_REG11, ip6232_ldo_1000_3300, GENMASK(6, 0)),
};

static int ip6232_regulator_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct ip6232_dev *ip6232 = dev_get_drvdata(dev->parent);
	struct ip6232_regulator *regdata;
	struct regulator_config config = { };
	struct regulator_dev *rdev;
	int i;

	regdata = devm_kzalloc(dev, sizeof(*regdata), GFP_KERNEL);
	if (!regdata)
		return -ENOMEM;

	regdata->regmap = ip6232->regmap;
	platform_set_drvdata(pdev, regdata);

	config.dev = dev->parent;
	config.driver_data = regdata;
	config.regmap = ip6232->regmap;

	for (i = 0; i < ARRAY_SIZE(ip6232_regulators); i++) {
		rdev = devm_regulator_register(dev, &ip6232_regulators[i],
					       &config);
		if (IS_ERR(rdev)) {
			dev_err(dev, "failed to register %s\n",
				ip6232_regulators[i].name);
			return PTR_ERR(rdev);
		}
	}

	return ip6232_regulator_request_irqs(pdev);
}

static void ip6232_regulator_remove(struct platform_device *pdev)
{
	platform_set_drvdata(pdev, NULL);
}

static struct platform_driver ip6232_regulator_driver = {
	.driver = {
		.name = "ip6232-regulator",
	},
	.probe = ip6232_regulator_probe,
	.remove = ip6232_regulator_remove,
};

int __init ip6232_regulator_init(void)
{
	return platform_driver_register(&ip6232_regulator_driver);
}

void __exit ip6232_regulator_exit(void)
{
	platform_driver_unregister(&ip6232_regulator_driver);
}

MODULE_DESCRIPTION("Regulator driver for Injoinic IP6232 PMIC");
MODULE_AUTHOR("Amlogic");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:ip6232-regulator");
