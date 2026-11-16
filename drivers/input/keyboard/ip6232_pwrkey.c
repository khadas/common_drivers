// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/devm-helpers.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/mfd/injoinic-ip6232.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/amlogic/pm.h>
#include <linux/pm_wakeirq.h>
#include <linux/workqueue.h>

/*
 * IP6232 PMIC power key driver, an MFD sub-device of the IP6232 core.
 *
 * The PMIC tracks the PWRON pin internally: PWRKEY_FLAG (reg 0x3C bit7)
 * mirrors the live key state, and the short/long press flags
 * (PWRONOFF_INT_PENDING, reg 0x3D bit1/bit0) assert the open-drain INT
 * pin when unmasked in PMU_INT_MASK (0x34 bit1/bit0). Short and long
 * press map to the same KEY_POWER event; press duration is handled by
 * the PMIC LLP/poweroff logic and by userspace, so the two flags are
 * folded into one virtual IRQ.
 *
 * The parent INT IRQ and its mask/pending banks are owned by the
 * regmap-irq chip in the MFD core; this driver only requests the
 * mapped pwrkey IRQ via its cell resource. With the PMIC_INT line
 * wired the key is IRQ-driven: the IRQ starts a poll of the live
 * status until the key is released, and the IRQ is marked wake
 * capable so a press wakes the system from suspend. Without an IRQ
 * the driver falls back to continuous polling of the status bit.
 */

#define IP6232_PWRKEY_POLL_MS	50

struct ip6232_pwrkey {
	struct device *dev;
	struct regmap *regmap;
	struct input_dev *input;
	struct delayed_work poll_work;
	int irq;
	bool pressed;
};

static int ip6232_pwrkey_get_pressed(struct ip6232_pwrkey *pwrkey, bool *pressed)
{
	unsigned int val = 0;
	int ret;

	ret = regmap_read(pwrkey->regmap, IP6232_REG_PWRKEY_STATUS, &val);
	if (ret)
		return ret;

	*pressed = !!(val & IP6232_PWRKEY_STATUS_MASK);
	return 0;
}

static void ip6232_pwrkey_report(struct ip6232_pwrkey *pwrkey, bool pressed)
{
	if (!pwrkey->input)
		return;

	dev_info(pwrkey->dev, "PWRKEY %s\n", pressed ? "down" : "up");
	input_report_key(pwrkey->input, KEY_POWER, pressed);
	input_sync(pwrkey->input);
}

static void ip6232_pwrkey_poll_work(struct work_struct *work)
{
	struct ip6232_pwrkey *pwrkey = container_of(work, struct ip6232_pwrkey,
						    poll_work.work);
	bool pressed, resched = false;
	unsigned int pend = 0;
	int ret;

	ret = ip6232_pwrkey_get_pressed(pwrkey, &pressed);
	if (ret) {
		dev_err(pwrkey->dev, "failed to read pwrkey status: %d\n", ret);
		resched = !pwrkey->irq;
		goto out;
	}

	if (!pwrkey->irq) {
		/* No PMIC_INT: report transitions from continuous polling. */
		if (pressed != pwrkey->pressed) {
			pwrkey->pressed = pressed;
			ip6232_pwrkey_report(pwrkey, pressed);
		}
		resched = true;
		goto out;
	}

	/* IRQ-driven: poll while the key stays down. */
	if (pressed) {
		if (!pwrkey->pressed) {
			pwrkey->pressed = true;
			ip6232_pwrkey_report(pwrkey, true);
		}
		resched = true;
		goto out;
	}

	/* Key is up: report release, then stop unless a new press is pending. */
	regmap_read(pwrkey->regmap, IP6232_REG_PWRONOFF_INT_PENDING, &pend);
	pend &= IP6232_PWRKEY_INT_FLAGS;

	if (pwrkey->pressed) {
		ip6232_pwrkey_report(pwrkey, false);
		pwrkey->pressed = false;
	} else if (pend) {
		/*
		 * Released before the poll ran: the flag says a press
		 * happened, so report a synthetic short press.
		 */
		ip6232_pwrkey_report(pwrkey, true);
		ip6232_pwrkey_report(pwrkey, false);
	}

	/* The flags are write-1-clear; clear what we consumed. */
	regmap_write(pwrkey->regmap, IP6232_REG_PWRONOFF_INT_PENDING, pend);

out:
	if (resched)
		schedule_delayed_work(&pwrkey->poll_work,
				      msecs_to_jiffies(IP6232_PWRKEY_POLL_MS));
}

static irqreturn_t ip6232_pwrkey_irq_handler(int irq, void *data)
{
	struct ip6232_pwrkey *pwrkey = data;

	dev_info(pwrkey->dev, "pwrkey irq fired\n");

	/*
	 * Leave the pending flags set (level INT) and clear them when the
	 * key is released, so a press held past TIME_LP keeps INT asserted.
	 */
	schedule_delayed_work(&pwrkey->poll_work, 0);

	return IRQ_HANDLED;
}

static int ip6232_pwrkey_suspend(struct device *dev)
{
	struct ip6232_pwrkey *pwrkey = dev_get_drvdata(dev);

	if (!pwrkey->irq)
		cancel_delayed_work_sync(&pwrkey->poll_work);

	return 0;
}

static int ip6232_pwrkey_resume(struct device *dev)
{
	struct ip6232_pwrkey *pwrkey = dev_get_drvdata(dev);

	if (!pwrkey->irq)
		schedule_delayed_work(&pwrkey->poll_work,
				      msecs_to_jiffies(IP6232_PWRKEY_POLL_MS));

	if (get_resume_method() == POWER_KEY_WAKEUP) {
		/*
		 * The press that woke the system was consumed by the PMIC
		 * wake logic, so replay one KEY_POWER click for Android.
		 */
		dev_info(dev, "PWRKEY wakeup\n");
		ip6232_pwrkey_report(pwrkey, true);
		ip6232_pwrkey_report(pwrkey, false);
	}

	return 0;
}

static const struct dev_pm_ops ip6232_pwrkey_pm_ops = {
	.suspend = ip6232_pwrkey_suspend,
	.resume = ip6232_pwrkey_resume,
};

static int ip6232_pwrkey_probe(struct platform_device *pdev)
{
	struct ip6232_dev *ip6232;
	struct ip6232_pwrkey *pwrkey;
	bool pressed;
	int ret;

	if (!pdev->dev.parent) {
		dev_err(&pdev->dev, "no parent device\n");
		return -ENODEV;
	}

	ip6232 = dev_get_drvdata(pdev->dev.parent);
	if (!ip6232 || !ip6232->regmap) {
		dev_err(&pdev->dev, "no parent IP6232 core data\n");
		return -EINVAL;
	}

	pwrkey = devm_kzalloc(&pdev->dev, sizeof(*pwrkey), GFP_KERNEL);
	if (!pwrkey)
		return -ENOMEM;

	pwrkey->dev = &pdev->dev;
	pwrkey->regmap = ip6232->regmap;

	pwrkey->input = devm_input_allocate_device(&pdev->dev);
	if (!pwrkey->input) {
		dev_err(&pdev->dev, "failed to allocate input device\n");
		return -ENOMEM;
	}

	pwrkey->input->name = "ip6232_pwrkey";
	pwrkey->input->phys = "ip6232-pwrkey/input0";
	pwrkey->input->dev.parent = &pdev->dev;
	pwrkey->input->id.bustype = BUS_HOST;
	input_set_capability(pwrkey->input, EV_KEY, KEY_POWER);

	/*
	 * Setting Long Press 8s LLP with poweroff function.
	 */
	regmap_update_bits(pwrkey->regmap, IP6232_REG_PKEY,
			   IP6232_ENLLP_MASK, IP6232_ENLLP_MASK);
	regmap_update_bits(pwrkey->regmap, IP6232_REG_PKEY,
			   IP6232_LLP_TO_DO_MASK, 0);

	/*
	 * The pwrkey interrupt mask bits are owned by the regmap-irq chip
	 * in the MFD core, which syncs 0x34 bit0/bit1 from the IRQ core;
	 * this driver does not touch them. Enable the short/long press
	 * S3 wake sources.
	 */
	regmap_update_bits(pwrkey->regmap, IP6232_REG_PMU_CTL0,
			   IP6232_PWRKEY_WK_EN, IP6232_PWRKEY_WK_EN);

	/* Clear stale pending flags (e.g. from the power-on press). */
	regmap_write(pwrkey->regmap, IP6232_REG_PWRONOFF_INT_PENDING,
		     IP6232_PWRKEY_INT_FLAGS);

	/*
	 * Seed the live state without reporting: the key may still be held
	 * from the power-on press, which must not produce a key event.
	 */
	ret = ip6232_pwrkey_get_pressed(pwrkey, &pressed);
	if (ret) {
		dev_err(&pdev->dev, "failed to read pwrkey status: %d\n", ret);
		return ret;
	}
	pwrkey->pressed = pressed;

	if (ip6232->irq > 0) {
		pwrkey->irq = platform_get_irq(pdev, 0);
		if (pwrkey->irq < 0) {
			dev_err(&pdev->dev, "no pwrkey IRQ: %d\n", pwrkey->irq);
			return pwrkey->irq;
		}

		ret = devm_request_threaded_irq(&pdev->dev, pwrkey->irq, NULL,
						ip6232_pwrkey_irq_handler,
						IRQF_ONESHOT,
						"ip6232-pwrkey", pwrkey);
		if (ret) {
			dev_err(&pdev->dev, "failed to request IRQ %d: %d\n",
				pwrkey->irq, ret);
			return ret;
		}

		device_init_wakeup(&pdev->dev, true);
		dev_pm_set_wake_irq(&pdev->dev, pwrkey->irq);
	}

	ret = devm_delayed_work_autocancel(&pdev->dev, &pwrkey->poll_work,
					   ip6232_pwrkey_poll_work);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, pwrkey);

	schedule_delayed_work(&pwrkey->poll_work, 0);

	ret = input_register_device(pwrkey->input);
	if (ret) {
		dev_err(&pdev->dev, "failed to register input device: %d\n", ret);
		return ret;
	}

	return 0;
}

static const struct of_device_id ip6232_pwrkey_of_match[] = {
	{ .compatible = "injoinic,ip6232-pwrkey" },
	{ }
};
MODULE_DEVICE_TABLE(of, ip6232_pwrkey_of_match);

static struct platform_driver ip6232_pwrkey_driver = {
	.probe = ip6232_pwrkey_probe,
	.driver = {
		.name = "ip6232-pwrkey",
		.of_match_table = ip6232_pwrkey_of_match,
		.pm = &ip6232_pwrkey_pm_ops,
	},
};

int __init ip6232_pwrkey_init(void)
{
	return platform_driver_register(&ip6232_pwrkey_driver);
}

void __exit ip6232_pwrkey_exit(void)
{
	platform_driver_unregister(&ip6232_pwrkey_driver);
}

MODULE_DESCRIPTION("Power key driver for Injoinic IP6232 PMIC");
MODULE_AUTHOR("Amlogic");
MODULE_LICENSE("GPL v2");
