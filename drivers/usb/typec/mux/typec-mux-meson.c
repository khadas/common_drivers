// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#define DEBUG
#include <linux/kernel.h>
#include <linux/export.h>
#include <linux/notifier.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/usb/typec.h>
#include <linux/usb/typec_dp.h>
#include <linux/usb/typec_mux.h>
#include <linux/amlogic/typec_mux_meson.h>

/* MUX control register */
#define MESON_REG_MUX		0x00
#define MESON_POLARITY_INVERTED		BIT(6)
#define MESON_UDP_SEL_MASK		GENMASK(8, 7)
#define MESON_USB		0x1
#define MESON_DP		0x2
#define MESON_DP_USB		0x3
/* USBCDP PLL control. */
#define MESON_USBCDP_ALT_MUX_MASK		GENMASK(5, 0)
#define MESON_USBCDP_ALT_POLARITY_NORMAL		0x20
#define MESON_USBCDP_ALT_POLARITY_INVERTED		0x10
#define MESON_USBCDP_ALT_POLARITY_DP4		0x38

struct typec_mux_meson_state {
	enum typec_orientation orient;
	unsigned long typec_pins_state;
	struct typec_displayport_data dp_state_data;
};

struct typec_mux_meson {
	struct device *dev;
	struct regmap *regmap;
	struct typec_switch_dev *sw;
	struct typec_mux_dev *mux;
	struct typec_mux_meson_state state;
	/* Serialize orientation and mode changes, including notifications. */
	struct mutex lock;
};

static BLOCKING_NOTIFIER_HEAD(typec_mux_meson_notifier_list);

/**
 * typec_mux_meson_register_notify - register a notifier callback whenever a
 * typec_mux_meson change happens.
 * @nb: pointer to the notifier block for the callback events.
 *
 * These changes are typec devices being added or removed.
 */
void typec_mux_meson_register_notify(struct notifier_block *nb)
{
	blocking_notifier_chain_register(&typec_mux_meson_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(typec_mux_meson_register_notify);

/**
 * typec_mux_meson_unregister_notify - unregister a notifier callback
 * @nb: pointer to the notifier block for the callback events.
 *
 * typec_mux_meson_register_notify() must have been previously called
 * for this function to work properly.
 */
void typec_mux_meson_unregister_notify(struct notifier_block *nb)
{
	blocking_notifier_chain_unregister(&typec_mux_meson_notifier_list, nb);
}
EXPORT_SYMBOL_GPL(typec_mux_meson_unregister_notify);

static inline void typec_mux_meson_notify_orient(struct typec_mux_meson *cmux_meson)
{
	dev_dbg(cmux_meson->dev, "%s %d\n", __func__, cmux_meson->state.orient);

	blocking_notifier_call_chain(&typec_mux_meson_notifier_list, TYPEC_MESON_ORIENT,
			&cmux_meson->state.orient);
}

static inline void typec_mux_meson_notify_pin_state(struct typec_mux_meson *cmux_meson)
{
	dev_dbg(cmux_meson->dev, "%s %lu\n", __func__, cmux_meson->state.typec_pins_state);

	blocking_notifier_call_chain(&typec_mux_meson_notifier_list, TYPEC_MESON_PIN_STATE,
			&cmux_meson->state.typec_pins_state);
}

static inline void typec_mux_meson_notify_dp_state_data(struct typec_mux_meson *cmux_meson)
{
	dev_dbg(cmux_meson->dev, "%s status %x conf %x\n", __func__,
		cmux_meson->state.dp_state_data.status,
		cmux_meson->state.dp_state_data.conf);

	blocking_notifier_call_chain(&typec_mux_meson_notifier_list, TYPEC_MESON_DP_STATE_DATA,
			&cmux_meson->state.dp_state_data);
}

static int typec_mux_meson_notify_pipe_clk_hold(struct typec_mux_meson *cmux_meson, bool on)
{
	int ret;

	dev_dbg(cmux_meson->dev, "%s %d\n", __func__, on);

	ret = blocking_notifier_call_chain(&typec_mux_meson_notifier_list,
					  TYPEC_MESON_PIPE_CLK_HOLD, &on);
	return notifier_to_errno(ret);
}

static int typec_meson_switch_set(struct typec_switch_dev *sw, enum typec_orientation orientation)
{
	struct typec_mux_meson *cmux_meson = typec_switch_get_drvdata(sw);
	unsigned int val;
	int ret;

	dev_dbg(cmux_meson->dev, "%s %d\n", __func__, orientation);

	switch (orientation) {
	case TYPEC_ORIENTATION_NORMAL:
		val = MESON_USBCDP_ALT_POLARITY_NORMAL;
		break;
	case TYPEC_ORIENTATION_REVERSE:
		val = MESON_POLARITY_INVERTED;
		break;
	case TYPEC_ORIENTATION_NONE:
		val = 0;
		break;
	default:
		return -EINVAL;
	}

	mutex_lock(&cmux_meson->lock);
	ret = regmap_update_bits(cmux_meson->regmap, MESON_REG_MUX,
				MESON_POLARITY_INVERTED, val);
	if (ret)
		goto out;

	cmux_meson->state.orient = orientation;
	typec_mux_meson_notify_orient(cmux_meson);

out:
	mutex_unlock(&cmux_meson->lock);
	return ret;
}

static int typec_meson_mux_set(struct typec_mux_dev *mux, struct typec_mux_state *state)
{
	struct typec_mux_meson *cmux_meson = typec_mux_get_drvdata(mux);
	unsigned int val, lanes;
	unsigned int mask = MESON_UDP_SEL_MASK | MESON_USBCDP_ALT_MUX_MASK;
	int ret = 0;
	bool need_release = false;

	dev_dbg(cmux_meson->dev, "%s mode %lu data %d\n", __func__, state->mode,
		state->data ? true : false);

	if (state->mode >= TYPEC_STATE_MODAL && (!state->alt ||
	    state->alt->svid != USB_TYPEC_DP_SID))
		return -EINVAL;

	switch (state->mode) {
	case TYPEC_STATE_USB:
		val = FIELD_PREP(MESON_UDP_SEL_MASK, MESON_USB);
		break;
	case TYPEC_DP_STATE_C:
	case TYPEC_DP_STATE_E:
		val = FIELD_PREP(MESON_UDP_SEL_MASK, MESON_DP);
		break;
	case TYPEC_DP_STATE_D:
		val = FIELD_PREP(MESON_UDP_SEL_MASK, MESON_DP_USB);
		break;
	case TYPEC_STATE_SAFE:
	default:
		val = 0;
		break;
	}

	mutex_lock(&cmux_meson->lock);
	if (val == FIELD_PREP(MESON_UDP_SEL_MASK, MESON_DP))
		lanes = MESON_USBCDP_ALT_POLARITY_DP4;
	else if (cmux_meson->state.orient == TYPEC_ORIENTATION_REVERSE)
		lanes = MESON_USBCDP_ALT_POLARITY_INVERTED;
	else if (cmux_meson->state.orient == TYPEC_ORIENTATION_NORMAL)
		lanes = MESON_USBCDP_ALT_POLARITY_NORMAL;
	else
		lanes = 0;

	val |= lanes;

	/* 1. Switching from USB3 to non-USB may loss pipe clk during switching.
	 * DP negotiation also enters SAFE without an orientation change.
	 * 2.TYPEC_MESON_PIPE_CLK_HOLD should hold phy lock, preventing
	 * phy init during mux_set which may loss pipe clk:
	 * - Type-C controller reset during resuming, setting mux to SAFE.
	 * - MUX HOLD tells the PHY to selects the fallback pipe clock.
	 * - DWC3 reinitializes the PHY before the mux write. It sees old D
	 *   typec_pins_state and selects the USB3 PHY clock.
	 * - The mux switches to SAFE while DWC3 is still clocked from the USB3 PHY.
	 */
	if (cmux_meson->state.orient != TYPEC_ORIENTATION_NONE &&
	    state->mode != TYPEC_STATE_USB && state->mode != TYPEC_DP_STATE_D &&
	    (cmux_meson->state.typec_pins_state == TYPEC_STATE_USB ||
	     cmux_meson->state.typec_pins_state == TYPEC_DP_STATE_D)) {
		ret = typec_mux_meson_notify_pipe_clk_hold(cmux_meson, true);
		if (ret)
			goto out;
		need_release = true;
	}

	ret = regmap_update_bits(cmux_meson->regmap, MESON_REG_MUX, mask, val);
	if (ret)
		goto release;

	cmux_meson->state.typec_pins_state = state->mode;
	typec_mux_meson_notify_pin_state(cmux_meson);

	if (state->alt && state->alt->svid == USB_TYPEC_DP_SID) {
		struct typec_displayport_data *dp_sdata = state->data;

		if (dp_sdata) {
			memcpy(&cmux_meson->state.dp_state_data, dp_sdata, sizeof(*dp_sdata));
			typec_mux_meson_notify_dp_state_data(cmux_meson);
		}
	}

release:
	if (need_release)
		typec_mux_meson_notify_pipe_clk_hold(cmux_meson, false);
out:
	mutex_unlock(&cmux_meson->lock);
	return ret;
}

static ssize_t orient_show(struct device *dev,
				struct device_attribute *attr,
				char *buf)
{
	struct typec_mux_meson *cmux_meson = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%d\n", cmux_meson->state.orient);
}

static ssize_t orient_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct typec_mux_meson *cmux_meson = dev_get_drvdata(dev);
	u8 orientation;
	int ret;

	if (kstrtou8(buf, 0, &orientation) != 0)
		return -EINVAL;

	ret = typec_meson_switch_set(cmux_meson->sw, (enum typec_orientation)orientation);

	return ret ? 0 : count;
}

DEVICE_ATTR_RW(orient);

static ssize_t mode_show(struct device *dev,
				struct device_attribute *attr,
				char *buf)
{
	struct typec_mux_meson *cmux_meson = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%lu\n", cmux_meson->state.typec_pins_state);
}

static ssize_t mode_store(struct device *dev,
				struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct typec_mux_meson *cmux_meson = dev_get_drvdata(dev);
	unsigned long mode;
	struct typec_mux_state state = { };
	int ret;

	if (kstrtoul(buf, 0, &mode) != 0)
		return -EINVAL;

	state.mode = mode;

	ret = typec_meson_mux_set(cmux_meson->mux, &state);

	return ret ? 0 : count;
}

DEVICE_ATTR_RW(mode);

static const struct regmap_config typec_mux_meson_regmap = {
	.reg_bits = 8,
	.val_bits = 32,
	.reg_stride = 4,
	.max_register = 0x1,
};

static int typec_mux_meson_probe(struct platform_device *pdev)
{
	struct typec_switch_desc sw_desc = { };
	struct typec_mux_desc mux_desc = { };
	struct device *dev = &pdev->dev;
	struct typec_mux_meson *cmux_meson;
	void __iomem *base;
	int ret;

	cmux_meson = devm_kzalloc(dev, sizeof(*cmux_meson), GFP_KERNEL);
	if (!cmux_meson)
		return -ENOMEM;

	cmux_meson->dev = dev;
	mutex_init(&cmux_meson->lock);

	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);

	cmux_meson->regmap = devm_regmap_init_mmio(cmux_meson->dev,
					base,
					&typec_mux_meson_regmap);
	if (IS_ERR(cmux_meson->regmap))
		return dev_err_probe(dev, PTR_ERR(cmux_meson->regmap),
				     "Failed to init regmap\n");

	/* Initialize as USB mode with default (non-inverted) polarity */
	ret = regmap_write(cmux_meson->regmap, MESON_REG_MUX, MESON_USB);
	if (ret)
		return dev_err_probe(dev, ret, "Cannot set mode to USB\n");

	sw_desc.drvdata = cmux_meson;
	sw_desc.fwnode = dev_fwnode(dev);
	sw_desc.set = typec_meson_switch_set;

	cmux_meson->sw = typec_switch_register(dev, &sw_desc);
	if (IS_ERR(cmux_meson->sw))
		return dev_err_probe(dev, PTR_ERR(cmux_meson->sw),
				     "failed to register typec switch\n");

	mux_desc.drvdata = cmux_meson;
	mux_desc.fwnode = dev_fwnode(dev);
	mux_desc.set = typec_meson_mux_set;

	cmux_meson->mux = typec_mux_register(dev, &mux_desc);
	if (IS_ERR(cmux_meson->mux)) {
		typec_switch_unregister(cmux_meson->sw);
		return dev_err_probe(dev, PTR_ERR(cmux_meson->mux),
				     "failed to register typec mux\n");
	}

	platform_set_drvdata(pdev, cmux_meson);

	ret = device_create_file(&pdev->dev, &dev_attr_orient);
	if (ret)
		return dev_err_probe(dev, ret, "Cannot create dev_attr\n");
	ret = device_create_file(&pdev->dev, &dev_attr_mode);
	if (ret)
		return dev_err_probe(dev, ret, "Cannot create dev_attr\n");
	return 0;
}

static void typec_mux_meson_remove(struct platform_device *pdev)
{
	struct typec_mux_meson *cmux_meson = platform_get_drvdata(pdev);

	device_remove_file(&pdev->dev, &dev_attr_mode);
	device_remove_file(&pdev->dev, &dev_attr_orient);
	typec_mux_unregister(cmux_meson->mux);
	typec_switch_unregister(cmux_meson->sw);
}

#ifdef CONFIG_OF
static const struct of_device_id of_typec_mux_meson_match[] = {
	{
		.compatible = "amlogic,typec-mux-meson"
	},
	{
		.compatible = "amlogic, typec-mux-meson"
	},
	{ },
};
MODULE_DEVICE_TABLE(of, of_typec_mux_meson_match);
#endif

static struct platform_driver typec_mux_meson_driver = {
	.probe		= typec_mux_meson_probe,
	.remove		= typec_mux_meson_remove,
	.driver		= {
		.name	= "typec-mux-meson",
		.of_match_table	= of_match_ptr(of_typec_mux_meson_match),
	},
};

int __init typec_mux_meson_init(void)
{
	return platform_driver_register(&typec_mux_meson_driver);
}

void __exit typec_mux_meson_exit(void)
{
	platform_driver_unregister(&typec_mux_meson_driver);
}

module_platform_driver(typec_mux_meson_driver);

MODULE_AUTHOR("Amlogic");
MODULE_DESCRIPTION("Meson Type-C USB alternate mode mux driver");
MODULE_LICENSE("GPL");
