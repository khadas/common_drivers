// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */
#define DEBUG
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/property.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/usb/tcpci.h>
#include <linux/usb/tcpm.h>

#define HUSB311_VID 0x2E99
#define HUSB311_PID 0x0311
#define HUSB311_TCPC_POWER 0x90
#define HUSB311_TCPC_SOFTRESET 0xA0
#define HUSB311_TCPC_FILTER 0xA1
#define HUSB311_TCPC_TDRP 0xA2
#define HUSB311_TCPC_DCSRCDRP 0xA3

#define HUSB311C_START_REG 0x9F
#define HUSB311_VERSION_REG 0xCF

#define HUSB311_PM_DELAY_S (3 * HZ)
#define HUSB311_VBUS_GPIO_CTRL

/* HUSB311 lose rx events after disable osc if LPM is set.
 * Bug reported in dp altmode attention from dp sink.
 */
//#define HUSB311_LPM
//#define PD_ACTIVITY_TIMEOUT_MS				500

struct husb311_chip {
	struct tcpci_data data;
	struct tcpci *tcpci;
	struct device *dev;
	struct regulator *vbus;
#ifdef HUSB311_VBUS_GPIO_CTRL
	struct gpio_desc *vbus_gpio;
#endif
	struct delayed_work pm_work;
	bool vbus_on;
	bool charge_on;
	bool suspended;
	bool wakeup;
	bool irq_wake_enabled;
};

static int husb311_read8(struct husb311_chip *chip, unsigned int reg, u8 *val)
{
	return regmap_raw_read(chip->data.regmap, reg, val, sizeof(u8));
}

static int __maybe_unused husb311_read16(struct husb311_chip *chip, unsigned int reg, u16 *val)
{
	return regmap_raw_read(chip->data.regmap, reg, val, sizeof(u16));
}

static int husb311_write8(struct husb311_chip *chip, unsigned int reg, u8 val)
{
	return regmap_raw_write(chip->data.regmap, reg, &val, sizeof(u8));
}

static int __maybe_unused husb311_write16(struct husb311_chip *chip, unsigned int reg, u16 val)
{
	return regmap_raw_write(chip->data.regmap, reg, &val, sizeof(u16));
}

static const struct regmap_config husb311_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = 0xFF, /* 0x80 .. 0xFF are vendor defined */
};

static struct husb311_chip *tdata_to_husb311(struct tcpci_data *tdata)
{
	return container_of(tdata, struct husb311_chip, data);
}

static int husb311_disable_osc24m(struct husb311_chip *chip)
{
	int ret = 0;
	u8 pwr;

	/*
	 * Disable 24M oscillator to save power consumption, and it will be
	 * enabled automatically when INT occurs.
	 */
	ret = husb311_read8(chip, HUSB311_TCPC_POWER, &pwr);
	if (ret < 0)
		return ret;

	/*
	 * The checked husb311_read8() initializes pwr on success.
	 */
	/* coverity[uninit_use:SUPPRESS] */
	pwr &= ~BIT(0);
	ret = husb311_write8(chip, HUSB311_TCPC_POWER, pwr);
	if (ret < 0)
		return ret;

	return 0;
}

static void husb311_pm_work(struct work_struct *work)
{
	struct husb311_chip *chip =
		container_of(work, struct husb311_chip, pm_work.work);

	if (!chip->vbus_on && !chip->charge_on) {
		if (chip->suspended)
			return;

		if (!husb311_disable_osc24m(chip))
			chip->suspended = 1;
	} else {
		if (chip->suspended)
			chip->suspended = 0;
	}
}

static int husb311_sw_reset(struct husb311_chip *chip)
{
	/* soft reset */
	return husb311_write8(chip, HUSB311_TCPC_SOFTRESET, 0x01);
}

static int husb311_init(struct tcpci *tcpci, struct tcpci_data *tdata)
{
	int ret;
	u8 chip_version;
	struct husb311_chip *chip = tdata_to_husb311(tdata);

	/* tTCPCfilter : (26.7 * val) us */
	ret = husb311_write8(chip, HUSB311_TCPC_FILTER, 0x0F);
	/* tDRP : (51.2 + 6.4 * val) ms */
	ret |= husb311_write8(chip, HUSB311_TCPC_TDRP, 0x04);
	/* dcSRC.DRP : 33% */
	ret |= husb311_write16(chip, HUSB311_TCPC_DCSRCDRP, 330);

	if (ret < 0)
		dev_err(chip->dev, "fail to init registers(%d)\n", ret);

	ret = husb311_read8(chip, HUSB311_VERSION_REG, &chip_version);
	if (ret < 0) {
		dev_err(chip->dev, "read 0xCF fail(%d)\n", ret);
		return ret;
	}

	/*
	 * A successful regmap_raw_read() fills the output buffer;
	 * the read error is checked before this value is used.
	 */
	/* coverity[uninit_use:SUPPRESS] */
	if (chip_version & BIT(7)) {
		dev_dbg(chip->dev, "chip version = 0x%x, chip is HUSB311-BLA\n", chip_version);
	} else {
		dev_dbg(chip->dev, "chip version = 0x%x, chip is HUSB311C-ECC\n", chip_version);
		ret |= husb311_write8(chip, HUSB311C_START_REG, 0x80);
		if (ret < 0)
			dev_err(chip->dev, "fail to start HUSB311C-ECC(%d)\n", ret);
	}

	return ret;
}

static int husb311_set_vbus(struct tcpci *tcpci, struct tcpci_data *tdata,
							bool on, bool charge)
{
	struct husb311_chip *chip = tdata_to_husb311(tdata);
	int ret = 0;

	if (chip->vbus_on == on) {
		dev_dbg(chip->dev, "vbus is already %s", on ? "On" : "Off");
	} else {
#ifdef HUSB311_VBUS_GPIO_CTRL
		if (chip->vbus_gpio) {
			if (on)
				gpiod_set_value(chip->vbus_gpio, 1);
			else
				gpiod_set_value(chip->vbus_gpio, 0);
			goto vbus_set;
		}
#endif
		if (!chip->vbus) {
			ret = -ENODEV;
			goto done;
		}

		if (on)
			ret = regulator_enable(chip->vbus);
		else
			ret = regulator_disable(chip->vbus);
		if (ret < 0) {
			dev_err(chip->dev, "cannot %s vbus regulator, ret=%d",
				on ? "enable" : "disable", ret);
			goto done;
		}
#ifdef HUSB311_VBUS_GPIO_CTRL
vbus_set:
#endif
		chip->vbus_on = on;
		dev_dbg(chip->dev, "vbus := %s", on ? "On" : "Off");
	}

	if (chip->charge_on == charge)
		dev_dbg(chip->dev, "charge is already %s",
			charge ? "On" : "Off");
	else
		chip->charge_on = charge;

	queue_delayed_work(system_freezable_wq, &chip->pm_work, HUSB311_PM_DELAY_S);

done:
	return ret;
}

static irqreturn_t husb311_irq(int irq, void *dev_id)
{
	struct husb311_chip *chip = dev_id;
	enum typec_cc_status cc1, cc2;
	u8 reg, role_ctrl;
	u16 status;
	// add for resolve discard
	u8 tcpc_ctrl_reg;
	u8 role_ctrl_reg;
	u8 pwr_ctrl_reg;
	u8 msg_hdr_reg;
	u8 rx_ctrl_reg;
	u8 bmc_ctrl_reg;
	u16 alert_mask_reg;
	u8 fault_status_reg;
	int ret;

	/* Some dp sink monitor notify hpd attention every time suspending and block suspend,
	 * thus forming supend -> trigger abort ->suspend dead loop.
	 * Process pending alerts after resuming.
	 */
	//pm_wakeup_event(chip->dev, PD_ACTIVITY_TIMEOUT_MS);

	ret = husb311_read16(chip, TCPC_ALERT, &status);
	if (ret < 0)
		goto err;
	/*
	 * A successful regmap_raw_read() fills the output buffer;
	 * the read error is checked before this value is used.
	 */
	/* coverity[uninit_use_in_call:SUPPRESS] */
	dev_dbg(chip->dev, "ALERT 0x%04x", status);

	if (status & TCPC_ALERT_FAULT) {
		ret = husb311_read8(chip, TCPC_FAULT_STATUS, &fault_status_reg);
		if (ret < 0)
			goto err;
		/*
		 * A successful regmap_raw_read() fills the output buffer;
		 * the read error is checked before this value is used.
		 */
		/* coverity[uninit_use_in_call:SUPPRESS] */
		dev_err(chip->dev, "fault status 0x%02x", fault_status_reg);
		husb311_write8(chip, TCPC_FAULT_STATUS, fault_status_reg); // clear fault
		husb311_write8(chip, 0x11, 0x02);              // clear fault alert
	}

	ret = husb311_read16(chip, TCPC_ALERT, &status);
	if (ret < 0)
		goto err;
	/*
	 * A successful regmap_raw_read() fills the output buffer;
	 * the read error is checked before this value is used.
	 */
	/* coverity[uninit_use_in_call:SUPPRESS] */
	dev_dbg(chip->dev, "ALERT 0x%04x", status);

	/*
	 * If husb311 detects one of CC is Rp, let do clear the another CC
	 * status in anyway to dodge the non-standard cables that double Rp
	 * connected to VBUS which produced by Huawei and etc.
	 */
	if (status & TCPC_ALERT_CC_STATUS) {
		ret = husb311_read8(chip, TCPC_ROLE_CTRL, &role_ctrl);
		if (ret < 0)
			goto err;
		ret = husb311_read8(chip, TCPC_CC_STATUS, &reg);
		if (ret < 0)
			goto err;
		/*
		 * A successful regmap_raw_read() fills the output buffer;
		 * the read error is checked before this value is used.
		 */
		/* coverity[uninit_use:SUPPRESS] */
		cc1 = tcpci_to_typec_cc(FIELD_GET(TCPC_CC_STATUS_CC1, reg),
			reg & TCPC_CC_STATUS_TERM ||
			tcpc_presenting_rd(role_ctrl, CC1));
		/*
		 * A successful regmap_raw_read() fills the output buffer;
		 * the read error is checked before this value is used.
		 */
		/* coverity[uninit_use:SUPPRESS] */
		cc2 = tcpci_to_typec_cc(FIELD_GET(TCPC_CC_STATUS_CC2, reg),
			reg & TCPC_CC_STATUS_TERM ||
			tcpc_presenting_rd(role_ctrl, CC2));

		dev_dbg(chip->dev, "CC1 %u, CC2 %u", cc1, cc2);
		if (cc1 == TYPEC_CC_RP_DEF) {
			/*
			 * A successful regmap_raw_read() fills the output buffer;
			 * the read error is checked before this value is used.
			 */
			/* coverity[uninit_use:SUPPRESS] */
			role_ctrl |= FIELD_PREP(TCPC_ROLE_CTRL_CC2, TCPC_ROLE_CTRL_CC_OPEN);
			husb311_write8(chip, TCPC_ROLE_CTRL, role_ctrl);
		} else if (cc2 == TYPEC_CC_RP_DEF) {
			/*
			 * A successful regmap_raw_read() fills the output buffer;
			 * the read error is checked before this value is used.
			 */
			/* coverity[uninit_use:SUPPRESS] */
			role_ctrl |= FIELD_PREP(TCPC_ROLE_CTRL_CC1, TCPC_ROLE_CTRL_CC_OPEN);
			husb311_write8(chip, TCPC_ROLE_CTRL, role_ctrl);
		}
	}

	/* TCPCI Spec. Table 4-27 ResetTransmitBuffer */
	if (status & (TCPC_ALERT_TX_SUCCESS | TCPC_ALERT_TX_FAILED)) {
		husb311_write8(chip, TCPC_COMMAND, 0xdd);
	} else if (status & TCPC_ALERT_TX_DISCARDED) {
		dev_dbg(chip->dev, "%s -> Enter TCPC_ALERT_TX_DISCARDED.\n", __func__);
		/* Backup registers before reset */
		ret = husb311_read8(chip, 0x19, &tcpc_ctrl_reg);
		if (ret < 0)
			goto err;
		ret = husb311_read8(chip, 0x1A, &role_ctrl_reg);
		if (ret < 0)
			goto err;
		ret = husb311_read8(chip, 0x1C, &pwr_ctrl_reg);
		if (ret < 0)
			goto err;
		ret = husb311_read8(chip, 0x2E, &msg_hdr_reg);
		if (ret < 0)
			goto err;
		ret = husb311_read8(chip, 0x2F, &rx_ctrl_reg);
		if (ret < 0)
			goto err;
		ret = husb311_read8(chip, 0x90, &bmc_ctrl_reg);
		if (ret < 0)
			goto err;
		ret = husb311_read16(chip, 0x12, &alert_mask_reg);
		if (ret < 0)
			goto err;

		// After DISCARDED, protect and recovery
		husb311_write8(chip, TCPC_COMMAND, 0xEE);
		husb311_write8(chip, TCPC_COMMAND, 0xDD);

		ret = husb311_sw_reset(chip);
		if (ret < 0)
			goto err;
		usleep_range(1000, 2000);

		husb311_write8(chip, 0x19, tcpc_ctrl_reg);
		husb311_write8(chip, 0x1A, role_ctrl_reg);
		husb311_write8(chip, 0x1C, pwr_ctrl_reg);
		husb311_write8(chip, 0x2E, msg_hdr_reg);
		husb311_write8(chip, 0x2F, rx_ctrl_reg);
		husb311_write8(chip, 0x90, bmc_ctrl_reg);
		husb311_write16(chip, 0x12, alert_mask_reg);
	}

	return tcpci_irq(chip->tcpci);

err:
	dev_err_ratelimited(chip->dev, "failed to handle interrupt: %d\n", ret);
	return IRQ_HANDLED;
}

static int husb311_check_revision(struct i2c_client *i2c)
{
	int ret;

	ret = i2c_smbus_read_word_data(i2c, TCPC_VENDOR_ID);
	if (ret < 0) {
		dev_err(&i2c->dev, "fail to read Vendor id(%d)\n", ret);
		return ret;
	}

	if (ret != HUSB311_VID) {
		dev_err(&i2c->dev, "vid is not correct, 0x%04x\n", ret);
		return -ENODEV;
	}

	ret = i2c_smbus_read_word_data(i2c, TCPC_PRODUCT_ID);
	if (ret < 0) {
		dev_err(&i2c->dev, "fail to read Product id(%d)\n", ret);
		return ret;
	}

	if (ret != HUSB311_PID) {
		dev_err(&i2c->dev, "pid is not correct, 0x%04x\n", ret);
		return -ENODEV;
	}

	return 0;
}

static bool husb311_get_boot_contract(struct husb311_chip *chip, struct tcpm_boot_sink *boot)
{
	u32 fields[5];
	u16 mask, alert;
	u8 power, cc, ctrl, header, rx, role;
	unsigned int active_cc, unused_cc;

	if (device_property_count_u32(chip->dev, "u-boot,pd-sink-contract") != ARRAY_SIZE(fields) ||
	    device_property_read_u32_array(chip->dev, "u-boot,pd-sink-contract",
					   fields, ARRAY_SIZE(fields)))
		return false;
	if (fields[0] > TYPEC_POLARITY_CC2 || fields[1] > TYPEC_HOST ||
	    fields[2] < PD_REV20 || fields[2] > PD_REV30 ||
	    !fields[3] || !fields[4])
		return false;

	if (husb311_read16(chip, TCPC_ALERT_MASK, &mask) ||
	    husb311_read16(chip, TCPC_ALERT, &alert) ||
	    husb311_read8(chip, TCPC_POWER_STATUS, &power) ||
	    husb311_read8(chip, TCPC_ROLE_CTRL, &role) ||
	    husb311_read8(chip, TCPC_CC_STATUS, &cc) ||
	    husb311_read8(chip, TCPC_TCPC_CTRL, &ctrl) ||
	    husb311_read8(chip, TCPC_MSG_HDR_INFO, &header) ||
	    husb311_read8(chip, TCPC_RX_DETECT, &rx))
		return false;

	/* U-Boot polls with ALERT masked. Linux enables IRQs on takeover. */
	if (mask || (alert & (TCPC_ALERT_RX_HARD_RST | TCPC_ALERT_POWER_STATUS |
			      TCPC_ALERT_VBUS_DISCNCT | TCPC_ALERT_FAULT)) ||
	    !(power & TCPC_POWER_STATUS_VBUS_PRES) ||
	    (power & (TCPC_POWER_STATUS_UNINIT | TCPC_POWER_STATUS_SOURCING_VBUS)) ||
	    (role & TCPC_ROLE_CTRL_DRP) || (cc & TCPC_CC_STATUS_TOGGLING) ||
	    !(rx & TCPC_RX_DETECT_SOP) || (header & TCPC_MSG_HDR_INFO_PWR_ROLE) ||
	    !!(header & TCPC_MSG_HDR_INFO_DATA_ROLE) != fields[1] ||
	    !!(ctrl & TCPC_TCPC_CTRL_ORIENTATION) != fields[0])
		return false;

	active_cc = FIELD_GET(TCPC_CC_STATUS_CC1, cc);
	unused_cc = FIELD_GET(TCPC_CC_STATUS_CC2, cc);
	if (fields[0] == TYPEC_POLARITY_CC2)
		swap(active_cc, unused_cc);
	/* A retained attachment may already have opened the unused CC pin. */
	if (!active_cc || unused_cc ||
	    !(fields[0] == TYPEC_POLARITY_CC1 ? tcpc_presenting_rd(role, CC1) :
					       tcpc_presenting_rd(role, CC2)))
		return false;

	boot->polarity = fields[0];
	boot->data_role = fields[1];
	boot->pd_rev = fields[2];
	boot->mv = fields[3];
	boot->ma = fields[4];
	return true;
}

static int husb311_probe(struct i2c_client *client)
{
	int ret;
	struct husb311_chip *chip;
	struct tcpm_boot_sink boot;
	bool takeover;

	ret = husb311_check_revision(client);
	if (ret < 0) {
		dev_err(&client->dev, "check vid/pid fail(%d)\n", ret);
		return ret;
	}

	chip = devm_kzalloc(&client->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->data.regmap = devm_regmap_init_i2c(client,
		&husb311_regmap_config);
	if (IS_ERR(chip->data.regmap))
		return PTR_ERR(chip->data.regmap);

	chip->dev = &client->dev;
	i2c_set_clientdata(client, chip);

	INIT_DELAYED_WORK(&chip->pm_work, husb311_pm_work);

#ifdef HUSB311_VBUS_GPIO_CTRL
	chip->vbus_gpio = devm_gpiod_get_index(chip->dev, NULL, 0, GPIOD_OUT_LOW);
	if (IS_ERR(chip->vbus_gpio)) {
		dev_err(chip->dev, "no vbus gpio found\n");
		chip->vbus_gpio = NULL;
	}
#endif

	chip->vbus = devm_regulator_get_optional(chip->dev, "vbus");
	if (IS_ERR(chip->vbus)) {
		ret = PTR_ERR(chip->vbus);
		chip->vbus = NULL;
		if (ret != -ENODEV)
			return ret;
	}

	takeover = husb311_get_boot_contract(chip, &boot);
	if (!takeover) {
		ret = husb311_sw_reset(chip);
		if (ret < 0) {
			dev_err(chip->dev, "fail to soft reset, ret = %d\n", ret);
			return ret;
		}
	}

#ifdef HUSB311_VBUS_GPIO_CTRL
	if (chip->vbus_gpio || chip->vbus)
#else
	if (chip->vbus)
#endif
		chip->data.set_vbus = husb311_set_vbus;
	chip->data.init = husb311_init;
	chip->tcpci = tcpci_register_port_with_contract(chip->dev, &chip->data,
							takeover ? &boot : NULL);
	if (IS_ERR(chip->tcpci))
		return PTR_ERR(chip->tcpci);

	ret = devm_request_threaded_irq(chip->dev, client->irq, NULL,
			husb311_irq,
			IRQF_ONESHOT | IRQF_TRIGGER_LOW,
			client->name, chip);
	if (ret < 0) {
		/*
		 * tcpci_register_port() returns a valid pointer or ERR_PTR,
		 * and the error-pointer case was rejected above.
		 */
		/* coverity[dereference:SUPPRESS] */
		tcpci_unregister_port(chip->tcpci);
		return ret;
	}

	chip->wakeup = device_property_read_bool(chip->dev, "wakeup-source");
	device_init_wakeup(chip->dev, true);

	return 0;
}

static void husb311_remove(struct i2c_client *client)
{
	struct husb311_chip *chip = i2c_get_clientdata(client);

	device_init_wakeup(chip->dev, false);
	disable_irq(client->irq);
	tcpci_unregister_port(chip->tcpci);
	/* tcpci_unregister_port->tcpci_set_vbus queues pm_work again. */
	cancel_delayed_work_sync(&chip->pm_work);
}

static void husb311_shutdown(struct i2c_client *client)
{
	struct husb311_chip *chip = i2c_get_clientdata(client);

	disable_irq(client->irq);
	if (chip->vbus_on)
		husb311_set_vbus(chip->tcpci, &chip->data, false, false);
	/*
	 * Keep the sink connection until platform power-off. Unregistering
	 * the port disables sink VBUS and resets CC polarity, which can cut
	 * the board's input supply while other devices are still shutting down.
	 */
	cancel_delayed_work_sync(&chip->pm_work);
}

static int husb311_pm_suspend(struct device *dev)
{
	struct husb311_chip *chip = dev->driver_data;
	struct i2c_client *client = to_i2c_client(dev);
	int ret = 0;

	/* Wait for the threaded handler before changing controller state. */
	disable_irq(client->irq);

	if (device_may_wakeup(dev) && (!chip->vbus_on || chip->wakeup)) {
		ret = enable_irq_wake(client->irq);
		if (!ret)
			chip->irq_wake_enabled = true;
	}

#ifdef HUSB311_LPM
	/* husb311_pm_work is freezable, no racing. */
	if (!chip->suspended) {
		ret = husb311_disable_osc24m(chip);
		if (!ret)
			chip->suspended = true;
	}
#endif

	return ret;
}

static int husb311_pm_resume(struct device *dev)
{
	struct husb311_chip *chip = dev->driver_data;
	struct i2c_client *client = to_i2c_client(dev);
	int ret = 0;
	u8 filter = 0x0F;

	if (chip->irq_wake_enabled) {
		disable_irq_wake(client->irq);
		chip->irq_wake_enabled = false;
	}

	/*
	 * Pending CC/PD alerts belong to the IRQ handler. In particular, an
	 * RX alert may be a DP Attention message, not a lost connection. Reset
	 * only if the controller lost its configuration or cannot be read.
	 *
	 * The TCPC_FILTER we amended its value to 0x0F in husb311_init, so if
	 * husb311 powered off in suspend, the value would reset to default.
	 */
	ret = husb311_read8(chip, HUSB311_TCPC_FILTER, &filter);

	/*
	 * A successful regmap_raw_read() fills the output buffer;
	 * the read error is checked before this value is used.
	 */
	/* coverity[uninit_use:SUPPRESS] */
	if (ret < 0 || filter != 0x0F) {
		dev_dbg(chip->dev, "filter 0x%02x ret %d\n", filter, ret);
		ret = husb311_sw_reset(chip);
		if (ret < 0) {
			dev_err(chip->dev, "fail to soft reset, ret = %d\n", ret);
			goto enable_irq;
		}
		/* Delay for tcpc init, the i2c read will fail if not. */
		usleep_range(1000, 2000);
		tcpm_tcpc_reset(tcpci_get_tcpm_port(chip->tcpci));

		ret = husb311_read8(chip, HUSB311_TCPC_FILTER, &filter);
	}

enable_irq:
	/* Keep the IRQ balanced even if controller recovery fails. */
	enable_irq(client->irq);

	return ret;
}

static const struct i2c_device_id husb311_id[] = {
	{"husb311", 0},
	{}
};
MODULE_DEVICE_TABLE(i2c, husb311_id);

#ifdef CONFIG_OF
static const struct of_device_id husb311_of_match[] = {
	{.compatible = "hynetek,husb311"},
	{},
};
MODULE_DEVICE_TABLE(of, husb311_of_match);
#endif

static const struct dev_pm_ops husb311_pm_ops = {
	.suspend = husb311_pm_suspend,
	.resume = husb311_pm_resume,
};

static struct i2c_driver husb311_i2c_driver = {
	.driver = {
		.name = "husb311",
		.pm = &husb311_pm_ops,
		.of_match_table = of_match_ptr(husb311_of_match),
	},
	.probe = husb311_probe,
	.remove = husb311_remove,
	.shutdown = husb311_shutdown,
	.id_table = husb311_id,
};

int __init meson_typec_husb311_init(void)
{
	return i2c_add_driver(&husb311_i2c_driver);
}

void __exit meson_typec_husb311_exit(void)
{
	i2c_del_driver(&husb311_i2c_driver);
}

//module_i2c_driver(husb311_i2c_driver);

//MODULE_DESCRIPTION("Husb311 USB Type-C Port Controller Interface Driver");
//MODULE_LICENSE("GPL v2");
