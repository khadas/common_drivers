// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/platform_device.h>
#include <linux/of_platform.h>
#include <linux/regmap.h>

struct amlogic_saradc_common_priv {
	struct clk *clk_core;
	void __iomem *base;
	struct regmap *regmap;
	u32 *shadow;
	int shadow_size;
};

static const struct of_device_id amlogic_saradc_common_of_match[] = {
	{ .compatible = "amlogic,saradc-common", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, amlogic_saradc_common_of_match);

static const struct regmap_config amlogic_saradc_common_regmap_config = {
	.reg_bits = 32,
	.val_bits = 32,
	.reg_stride = 4,
#if IS_ENABLED(CONFIG_PREEMPT_RT)
	.fast_io = true,
	.use_raw_spinlock = true,
#endif
};

static int amlogic_saradc_common_probe(struct platform_device *pdev)
{
	struct amlogic_saradc_common_priv *priv;
	struct device *dev = &pdev->dev;
	struct resource *res;
	resource_size_t res_size;
	int ret;

	/* Allocate memory */
	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	dev_set_drvdata(dev, priv);

	priv->base = devm_platform_get_and_ioremap_resource(pdev, 0, &res);
	if (IS_ERR(priv->base))
		return PTR_ERR(priv->base);

	res_size = resource_size(res);
	dev_dbg(&pdev->dev, "resource size: %d\n", (int)res_size);

	priv->shadow = devm_kzalloc(dev, res_size, GFP_KERNEL);
	if (!priv->shadow)
		return -ENOMEM;
	priv->shadow_size = (int)res_size;

	priv->regmap = devm_regmap_init_mmio(dev, priv->base,
					     &amlogic_saradc_common_regmap_config);
	if (IS_ERR(priv->regmap))
		return PTR_ERR(priv->regmap);

	/* The following call can make the child nodes correctly match */
	ret =  devm_of_platform_populate(dev);
	if (ret)
		return ret;

	priv->clk_core = devm_clk_get(dev, "core");
	if (IS_ERR_OR_NULL(priv->clk_core))
		priv->clk_core = NULL;
	else
		clk_prepare_enable(priv->clk_core);

	return 0;
}

static int __maybe_unused amlogic_saradc_common_resume(struct device *dev)
{
	struct amlogic_saradc_common_priv *priv = dev_get_drvdata(dev);
	int index;

	if (!priv->shadow)
		return -EINVAL;

	if (priv->clk_core)
		clk_prepare_enable(priv->clk_core);

	for (index = 0; index < priv->shadow_size; index += 4)
		regmap_write(priv->regmap, index, priv->shadow[index >> 2]);

	dev_dbg(dev, "restore register completed\n");

	return 0;
}

static int __maybe_unused amlogic_saradc_common_suspend(struct device *dev)
{
	struct amlogic_saradc_common_priv *priv = dev_get_drvdata(dev);
	int index;

	if (!priv->shadow)
		return -EINVAL;

	for (index = 0; index < priv->shadow_size; index += 4)
		regmap_read(priv->regmap, index, &priv->shadow[index >> 2]);

	if (priv->clk_core)
		clk_disable_unprepare(priv->clk_core);

	dev_dbg(dev, "save register completed\n");

	return 0;
}

static void amlogic_saradc_common_remove(struct platform_device *pdev)
{
	struct amlogic_saradc_common_priv *priv = dev_get_drvdata(&pdev->dev);

	if (priv->clk_core)
		clk_disable_unprepare(priv->clk_core);
}

static const struct dev_pm_ops amlogic_saradc_common_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(amlogic_saradc_common_suspend, amlogic_saradc_common_resume)
};

static struct platform_driver amlogic_saradc_common_driver = {
	.probe		= amlogic_saradc_common_probe,
	.remove		= amlogic_saradc_common_remove,
	.driver		= {
		.name	= "amlogic-saradc-common",
		.pm = &amlogic_saradc_common_pm_ops,
		.of_match_table = amlogic_saradc_common_of_match,
	},
};

int __init amlogic_saradc_common_driver_init(void)
{
	return platform_driver_register(&amlogic_saradc_common_driver);
}

void __exit amlogic_saradc_common_driver_exit(void)
{
	platform_driver_unregister(&amlogic_saradc_common_driver);
}

MODULE_AUTHOR("Huqiang Qin <huqiang.qin@amlogic.com>");
MODULE_DESCRIPTION("Amlogic SAR ADC common driver");
MODULE_LICENSE("GPL v2");
