// SPDX-License-Identifier: GPL-2.0
/*
 * An I2C driver for the PCF85063 RTC
 * Copyright 2014 Rose Technology
 *
 * Author: Søren Andersen <san@rosetechnology.dk>
 * Maintainers: http://www.nslu2-linux.org/
 *
 * Copyright (C) 2019 Micro Crystal AG
 * Author: Alexandre Belloni <alexandre.belloni@bootlin.com>
 */
#include <linux/clk-provider.h>
#include <linux/i2c.h>
#include <linux/bcd.h>
#include <linux/rtc.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pm_wakeirq.h>
#include <linux/regmap.h>

/*
 * Information for this driver was pulled from the following datasheets.
 *
 *  https://www.nxp.com/docs/en/data-sheet/PCF85063A.pdf
 *  https://www.nxp.com/docs/en/data-sheet/PCF85063TP.pdf
 *
 *  PCF85063A -- Rev. 7 — 30 March 2018
 *  PCF85063TP -- Rev. 4 — 6 May 2015
 *
 *  https://www.microcrystal.com/fileadmin/Media/Products/RTC/App.Manual/RV-8263-C7_App-Manual.pdf
 *  RV8263 -- Rev. 1.0 — January 2019
 */

#define amlogic_pcf85063_REG_CTRL1		0x00 /* status */
#define amlogic_pcf85063_REG_CTRL1_CAP_SEL	BIT(0)
#define amlogic_pcf85063_REG_CTRL1_STOP		BIT(5)
#define amlogic_pcf85063_REG_CTRL1_EXT_TEST	BIT(7)
#define amlogic_pcf85063_REG_CTRL1_SWR		0x58

#define amlogic_pcf85063_REG_CTRL2		0x01
#define amlogic_pcf85063_CTRL2_AF		BIT(6)
#define amlogic_pcf85063_CTRL2_AIE		BIT(7)

#define amlogic_pcf85063_REG_OFFSET		0x02
#define amlogic_pcf85063_OFFSET_SIGN_BIT	6	/* 2's complement sign bit */
#define amlogic_pcf85063_OFFSET_MODE		BIT(7)
#define amlogic_pcf85063_OFFSET_STEP0		4340
#define amlogic_pcf85063_OFFSET_STEP1		4069

#define amlogic_pcf85063_REG_CLKO_F_MASK	0x07 /* frequency mask */
#define amlogic_pcf85063_REG_CLKO_F_32768HZ	0x00
#define amlogic_pcf85063_REG_CLKO_F_OFF		0x07

#define amlogic_pcf85063_REG_RAM		0x03

#define amlogic_pcf85063_REG_SC			0x04 /* datetime */
#define amlogic_pcf85063_REG_SC_OS		0x80

#define amlogic_pcf85063_REG_ALM_S		0x0b
#define amlogic_pcf85063_AEN			BIT(7)

struct amlogic_pcf85063_config {
	struct regmap_config regmap;
	unsigned has_alarms:1;
	unsigned force_cap_7000:1;
};

struct amlogic_pcf85063 {
	struct rtc_device	*rtc;
	struct regmap		*regmap;
#ifdef CONFIG_COMMON_CLK
	struct clk_hw		clkout_hw;
#endif
};

static int amlogic_pcf85063_rtc_read_time(struct device *dev, struct rtc_time *tm)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	int rc;
	u8 regs[7];

	/*
	 * while reading, the time/date registers are blocked and not updated
	 * anymore until the access is finished. To not lose a second
	 * event, the access must be finished within one second. So, read all
	 * time/date registers in one turn.
	 */
	rc = regmap_bulk_read(pcf85063->regmap, amlogic_pcf85063_REG_SC, regs,
			      sizeof(regs));
	if (rc)
		return rc;

	/* if the clock has lost its power it makes no sense to use its time */
	if (regs[0] & amlogic_pcf85063_REG_SC_OS) {
		dev_warn(&pcf85063->rtc->dev, "Power loss detected, invalid time\n");
		return -EINVAL;
	}

	tm->tm_sec = bcd2bin(regs[0] & 0x7F);
	tm->tm_min = bcd2bin(regs[1] & 0x7F);
	tm->tm_hour = bcd2bin(regs[2] & 0x3F); /* rtc hr 0-23 */
	tm->tm_mday = bcd2bin(regs[3] & 0x3F);
	tm->tm_wday = regs[4] & 0x07;
	tm->tm_mon = bcd2bin(regs[5] & 0x1F) - 1; /* rtc mn 1-12 */
	tm->tm_year = bcd2bin(regs[6]);
	tm->tm_year += 100;

	return 0;
}

static int amlogic_pcf85063_rtc_set_time(struct device *dev, struct rtc_time *tm)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	int rc;
	u8 regs[7];

	/*
	 * to accurately set the time, reset the divider chain and keep it in
	 * reset state until all time/date registers are written
	 */
	rc = regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL1,
				amlogic_pcf85063_REG_CTRL1_EXT_TEST |
				amlogic_pcf85063_REG_CTRL1_STOP,
				amlogic_pcf85063_REG_CTRL1_STOP);
	if (rc)
		return rc;

	/* hours, minutes and seconds */
	regs[0] = bin2bcd(tm->tm_sec) & 0x7F; /* clear OS flag */

	regs[1] = bin2bcd(tm->tm_min);
	regs[2] = bin2bcd(tm->tm_hour);

	/* Day of month, 1 - 31 */
	regs[3] = bin2bcd(tm->tm_mday);

	/* Day, 0 - 6 */
	regs[4] = tm->tm_wday & 0x07;

	/* month, 1 - 12 */
	regs[5] = bin2bcd(tm->tm_mon + 1);

	/* year and century */
	regs[6] = bin2bcd(tm->tm_year - 100);

	/* write all registers at once */
	rc = regmap_bulk_write(pcf85063->regmap, amlogic_pcf85063_REG_SC,
			       regs, sizeof(regs));
	if (rc)
		return rc;

	/*
	 * Write the control register as a separate action since the size of
	 * the register space is different between the PCF85063TP and
	 * PCF85063A devices.  The rollover point can not be used.
	 */
	return regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL1,
				  amlogic_pcf85063_REG_CTRL1_STOP, 0);
}

static int amlogic_pcf85063_rtc_read_alarm(struct device *dev, struct rtc_wkalrm *alrm)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	u8 buf[4];
	unsigned int val;
	int ret;

	ret = regmap_bulk_read(pcf85063->regmap, amlogic_pcf85063_REG_ALM_S,
			       buf, sizeof(buf));
	if (ret)
		return ret;

	alrm->time.tm_sec = bcd2bin(buf[0] & 0x7f);
	alrm->time.tm_min = bcd2bin(buf[1] & 0x7f);
	alrm->time.tm_hour = bcd2bin(buf[2] & 0x3f);
	alrm->time.tm_mday = bcd2bin(buf[3] & 0x3f);

	ret = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2, &val);
	if (ret)
		return ret;

	alrm->enabled =  !!(val & amlogic_pcf85063_CTRL2_AIE);

	return 0;
}

static int amlogic_pcf85063_rtc_set_alarm(struct device *dev, struct rtc_wkalrm *alrm)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	u8 buf[5];
	int ret;

	buf[0] = bin2bcd(alrm->time.tm_sec);
	buf[1] = bin2bcd(alrm->time.tm_min);
	buf[2] = bin2bcd(alrm->time.tm_hour);
	buf[3] = bin2bcd(alrm->time.tm_mday);
	buf[4] = amlogic_pcf85063_AEN; /* Do not match on week day */

	ret = regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2,
				 amlogic_pcf85063_CTRL2_AIE | amlogic_pcf85063_CTRL2_AF, 0);
	if (ret)
		return ret;

	ret = regmap_bulk_write(pcf85063->regmap, amlogic_pcf85063_REG_ALM_S,
				buf, sizeof(buf));
	if (ret)
		return ret;

	return regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2,
				  amlogic_pcf85063_CTRL2_AIE | amlogic_pcf85063_CTRL2_AF,
				  alrm->enabled ? amlogic_pcf85063_CTRL2_AIE | amlogic_pcf85063_CTRL2_AF : amlogic_pcf85063_CTRL2_AF);
}

static int amlogic_pcf85063_rtc_alarm_irq_enable(struct device *dev,
					 unsigned int enabled)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);

	return regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2,
				  amlogic_pcf85063_CTRL2_AIE,
				  enabled ? amlogic_pcf85063_CTRL2_AIE : 0);
}

static irqreturn_t amlogic_pcf85063_rtc_handle_irq(int irq, void *dev_id)
{
	struct amlogic_pcf85063 *pcf85063 = dev_id;
	unsigned int val;
	int err;

	err = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2, &val);
	if (err)
		return IRQ_NONE;

	if (val & amlogic_pcf85063_CTRL2_AF) {
		rtc_update_irq(pcf85063->rtc, 1, RTC_IRQF | RTC_AF);
		regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2,
				   amlogic_pcf85063_CTRL2_AIE | amlogic_pcf85063_CTRL2_AF,
				   0);
		return IRQ_HANDLED;
	}

	return IRQ_NONE;
}

static int amlogic_pcf85063_read_offset(struct device *dev, long *offset)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	long val;
	u32 reg;
	int ret;

	ret = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_OFFSET, &reg);
	if (ret < 0)
		return ret;

	val = sign_extend32(reg & ~amlogic_pcf85063_OFFSET_MODE,
			    amlogic_pcf85063_OFFSET_SIGN_BIT);

	if (reg & amlogic_pcf85063_OFFSET_MODE)
		*offset = val * amlogic_pcf85063_OFFSET_STEP1;
	else
		*offset = val * amlogic_pcf85063_OFFSET_STEP0;

	return 0;
}

static int amlogic_pcf85063_set_offset(struct device *dev, long offset)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	s8 mode0, mode1, reg;
	unsigned int error0, error1;

	if (offset > amlogic_pcf85063_OFFSET_STEP0 * 63)
		return -ERANGE;
	if (offset < amlogic_pcf85063_OFFSET_STEP0 * -64)
		return -ERANGE;

	mode0 = DIV_ROUND_CLOSEST(offset, amlogic_pcf85063_OFFSET_STEP0);
	mode1 = DIV_ROUND_CLOSEST(offset, amlogic_pcf85063_OFFSET_STEP1);

	error0 = abs(offset - (mode0 * amlogic_pcf85063_OFFSET_STEP0));
	error1 = abs(offset - (mode1 * amlogic_pcf85063_OFFSET_STEP1));
	if (mode1 > 63 || mode1 < -64 || error0 < error1)
		reg = mode0 & ~amlogic_pcf85063_OFFSET_MODE;
	else
		reg = mode1 | amlogic_pcf85063_OFFSET_MODE;

	return regmap_write(pcf85063->regmap, amlogic_pcf85063_REG_OFFSET, reg);
}

static int amlogic_pcf85063_ioctl(struct device *dev, unsigned int cmd,
			  unsigned long arg)
{
	struct amlogic_pcf85063 *pcf85063 = dev_get_drvdata(dev);
	int status, ret = 0;

	switch (cmd) {
	case RTC_VL_READ:
		ret = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_SC, &status);
		if (ret < 0)
			return ret;

		status = (status & amlogic_pcf85063_REG_SC_OS) ? RTC_VL_DATA_INVALID : 0;

		return put_user(status, (unsigned int __user *)arg);

	default:
		return -ENOIOCTLCMD;
	}
}

static const struct rtc_class_ops amlogic_pcf85063_rtc_ops = {
	.read_time	= amlogic_pcf85063_rtc_read_time,
	.set_time	= amlogic_pcf85063_rtc_set_time,
	.read_offset	= amlogic_pcf85063_read_offset,
	.set_offset	= amlogic_pcf85063_set_offset,
	.read_alarm	= amlogic_pcf85063_rtc_read_alarm,
	.set_alarm	= amlogic_pcf85063_rtc_set_alarm,
	.alarm_irq_enable = amlogic_pcf85063_rtc_alarm_irq_enable,
	.ioctl		= amlogic_pcf85063_ioctl,
};

/*
 * Vendor "bootalarm" sysfs attribute, protocol-compatible with the private
 * hymn8563 attribute consumed by the SchPwrOnOff app
 * (/sys/class/rtc/rtcN/bootalarm).
 *
 * The app writes an absolute time in seconds, prefixed by one character:
 *   '+'<sec> : arm a power-on alarm at <sec>
 *   '-'<sec> : disarm the alarm
 *   '='<sec> : stop/clear the alarm
 *
 * The INT pin of the PCF85063A is wired to the power management chip, so a
 * fired alarm powers the board on without any SoC-side IRQ.
 */
static ssize_t amlogic_pcf85063_bootalarm_show(struct device *dev,
					       struct device_attribute *attr,
					       char *buf)
{
	/*
	 * The attribute lives on the rtc device, whose parent is the i2c
	 * client; the driver callbacks expect the client device.
	 */
	struct device *rtcdev = dev->parent;
	struct rtc_wkalrm alm;
	unsigned long alarm;
	ssize_t retval;

	retval = amlogic_pcf85063_rtc_read_alarm(rtcdev, &alm);
	if (retval == 0 && alm.enabled) {
		rtc_tm_to_time(&alm.time, &alarm);
		retval = sprintf(buf, "%lu\n", alarm);
	}

	return retval;
}

static ssize_t amlogic_pcf85063_bootalarm_store(struct device *dev,
						struct device_attribute *attr,
						const char *buf, size_t n)
{
	struct device *rtcdev = dev->parent;
	struct rtc_wkalrm alm;
	unsigned long alarm;
	char *buf_ptr = (char *)buf;
	ssize_t retval;

	memset(&alm, 0, sizeof(alm));

	retval = amlogic_pcf85063_rtc_read_time(rtcdev, &alm.time);
	if (retval < 0)
		return retval;

	if (*buf_ptr == '+')
		alm.enabled = 1;
	else if (*buf_ptr == '-')
		alm.enabled = 0;
	else if (*buf_ptr == '=')
		amlogic_pcf85063_rtc_alarm_irq_enable(rtcdev, 0);

	buf_ptr++;
	if (kstrtoul(buf_ptr, 10, &alarm))
		return -EINVAL;

	rtc_time_to_tm(alarm, &alm.time);
	retval = amlogic_pcf85063_rtc_set_alarm(rtcdev, &alm);

	return (retval < 0) ? retval : n;
}

static DEVICE_ATTR(bootalarm, 0664,
		   amlogic_pcf85063_bootalarm_show,
		   amlogic_pcf85063_bootalarm_store);

static void amlogic_pcf85063_bootalarm_remove(void *data)
{
	struct rtc_device *rtc = data;

	device_remove_file(&rtc->dev, &dev_attr_bootalarm);
}

static int amlogic_pcf85063_sysfs_add_bootalarm(struct i2c_client *client,
						struct rtc_device *rtc)
{
	int err;

	err = device_create_file(&rtc->dev, &dev_attr_bootalarm);
	if (err) {
		dev_err(&client->dev, "failed to create bootalarm attribute\n");
		return err;
	}

	return devm_add_action_or_reset(&client->dev,
					amlogic_pcf85063_bootalarm_remove, rtc);
}

static int amlogic_pcf85063_nvmem_read(void *priv, unsigned int offset,
			       void *val, size_t bytes)
{
	unsigned int tmp;
	int ret;

	ret = regmap_read(priv, amlogic_pcf85063_REG_RAM, &tmp);
	if (ret < 0)
		return ret;

	*(u8 *)val = tmp;

	return 0;
}

static int amlogic_pcf85063_nvmem_write(void *priv, unsigned int offset,
				void *val, size_t bytes)
{
	return regmap_write(priv, amlogic_pcf85063_REG_RAM, *(u8 *)val);
}

static int amlogic_pcf85063_load_capacitance(struct amlogic_pcf85063 *pcf85063,
				     const struct device_node *np,
				     unsigned int force_cap)
{
	u32 load = 7000;
	u8 reg = 0;

	if (force_cap)
		load = force_cap;
	else
		of_property_read_u32(np, "quartz-load-femtofarads", &load);

	switch (load) {
	default:
		dev_warn(&pcf85063->rtc->dev, "Unknown quartz-load-femtofarads value: %d. Assuming 7000",
			 load);
		fallthrough;
	case 7000:
		break;
	case 12500:
		reg = amlogic_pcf85063_REG_CTRL1_CAP_SEL;
		break;
	}

	return regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL1,
				  amlogic_pcf85063_REG_CTRL1_CAP_SEL, reg);
}

#ifdef CONFIG_COMMON_CLK
/*
 * Handling of the clkout
 */

#define amlogic_clkout_hw_to_pcf85063(_hw) container_of(_hw, struct amlogic_pcf85063, clkout_hw)

static int amlogic_clkout_rates[] = {
	32768,
	16384,
	8192,
	4096,
	2048,
	1024,
	1,
	0
};

static unsigned long amlogic_pcf85063_clkout_recalc_rate(struct clk_hw *hw,
						 unsigned long parent_rate)
{
	struct amlogic_pcf85063 *pcf85063 = amlogic_clkout_hw_to_pcf85063(hw);
	unsigned int buf;
	int ret = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2, &buf);

	if (ret < 0)
		return 0;

	buf &= amlogic_pcf85063_REG_CLKO_F_MASK;
	return amlogic_clkout_rates[buf];
}

static long amlogic_pcf85063_clkout_round_rate(struct clk_hw *hw, unsigned long rate,
				       unsigned long *prate)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(amlogic_clkout_rates); i++)
		if (amlogic_clkout_rates[i] <= rate)
			return amlogic_clkout_rates[i];

	return amlogic_clkout_rates[0];
}

static int amlogic_pcf85063_clkout_set_rate(struct clk_hw *hw, unsigned long rate,
				    unsigned long parent_rate)
{
	struct amlogic_pcf85063 *pcf85063 = amlogic_clkout_hw_to_pcf85063(hw);
	int i;

	for (i = 0; i < ARRAY_SIZE(amlogic_clkout_rates); i++)
		if (amlogic_clkout_rates[i] == rate)
			return regmap_update_bits(pcf85063->regmap,
				amlogic_pcf85063_REG_CTRL2,
				amlogic_pcf85063_REG_CLKO_F_MASK, i);

	return -EINVAL;
}

static int amlogic_pcf85063_clkout_control(struct clk_hw *hw, bool enable)
{
	struct amlogic_pcf85063 *pcf85063 = amlogic_clkout_hw_to_pcf85063(hw);
	unsigned int buf;
	int ret;

	ret = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2, &buf);
	if (ret < 0)
		return ret;
	buf &= amlogic_pcf85063_REG_CLKO_F_MASK;

	if (enable) {
		if (buf == amlogic_pcf85063_REG_CLKO_F_OFF)
			buf = amlogic_pcf85063_REG_CLKO_F_32768HZ;
		else
			return 0;
	} else {
		if (buf != amlogic_pcf85063_REG_CLKO_F_OFF)
			buf = amlogic_pcf85063_REG_CLKO_F_OFF;
		else
			return 0;
	}

	return regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2,
					amlogic_pcf85063_REG_CLKO_F_MASK, buf);
}

static int amlogic_pcf85063_clkout_prepare(struct clk_hw *hw)
{
	return amlogic_pcf85063_clkout_control(hw, 1);
}

static void amlogic_pcf85063_clkout_unprepare(struct clk_hw *hw)
{
	amlogic_pcf85063_clkout_control(hw, 0);
}

static int amlogic_pcf85063_clkout_is_prepared(struct clk_hw *hw)
{
	struct amlogic_pcf85063 *pcf85063 = amlogic_clkout_hw_to_pcf85063(hw);
	unsigned int buf;
	int ret = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2, &buf);

	if (ret < 0)
		return 0;

	return (buf & amlogic_pcf85063_REG_CLKO_F_MASK) != amlogic_pcf85063_REG_CLKO_F_OFF;
}

static const struct clk_ops amlogic_pcf85063_clkout_ops = {
	.prepare = amlogic_pcf85063_clkout_prepare,
	.unprepare = amlogic_pcf85063_clkout_unprepare,
	.is_prepared = amlogic_pcf85063_clkout_is_prepared,
	.recalc_rate = amlogic_pcf85063_clkout_recalc_rate,
	.round_rate = amlogic_pcf85063_clkout_round_rate,
	.set_rate = amlogic_pcf85063_clkout_set_rate,
};

static struct clk *amlogic_pcf85063_clkout_register_clk(struct amlogic_pcf85063 *pcf85063)
{
	struct clk *clk;
	struct clk_init_data init;
	struct device_node *node = pcf85063->rtc->dev.parent->of_node;
	struct device_node *fixed_clock;

	fixed_clock = of_get_child_by_name(node, "clock");
	if (fixed_clock) {
		/*
		 * skip registering square wave clock when a fixed
		 * clock has been registered. The fixed clock is
		 * registered automatically when being referenced.
		 */
		of_node_put(fixed_clock);
		return NULL;
	}

	init.name = "amlogic-pcf85063-clkout";
	init.ops = &amlogic_pcf85063_clkout_ops;
	init.flags = 0;
	init.parent_names = NULL;
	init.num_parents = 0;
	pcf85063->clkout_hw.init = &init;

	/* optional override of the clockname */
	of_property_read_string(node, "clock-output-names", &init.name);

	/* register the clock */
	clk = devm_clk_register(&pcf85063->rtc->dev, &pcf85063->clkout_hw);

	if (!IS_ERR(clk))
		of_clk_add_provider(node, of_clk_src_simple_get, clk);

	return clk;
}
#endif

static const struct amlogic_pcf85063_config amlogic_config_pcf85063 = {
	.regmap = {
		.reg_bits = 8,
		.val_bits = 8,
		.max_register = 0x0a,
	},
};

static const struct amlogic_pcf85063_config amlogic_config_pcf85063tp = {
	.regmap = {
		.reg_bits = 8,
		.val_bits = 8,
		.max_register = 0x0a,
	},
};

static const struct amlogic_pcf85063_config amlogic_config_pcf85063a = {
	.regmap = {
		.reg_bits = 8,
		.val_bits = 8,
		.max_register = 0x11,
	},
	.has_alarms = 1,
};

static const struct amlogic_pcf85063_config amlogic_config_rv8263 = {
	.regmap = {
		.reg_bits = 8,
		.val_bits = 8,
		.max_register = 0x11,
	},
	.has_alarms = 1,
	.force_cap_7000 = 1,
};

static int amlogic_pcf85063_probe(struct i2c_client *client)
{
	struct amlogic_pcf85063 *pcf85063;
	unsigned int tmp;
	int err;
	const struct amlogic_pcf85063_config *config;
	struct nvmem_config nvmem_cfg = {
		.name = "amlogic_pcf85063_nvram",
		.reg_read = amlogic_pcf85063_nvmem_read,
		.reg_write = amlogic_pcf85063_nvmem_write,
		.type = NVMEM_TYPE_BATTERY_BACKED,
		.size = 1,
	};

	dev_dbg(&client->dev, "%s\n", __func__);

	pcf85063 = devm_kzalloc(&client->dev, sizeof(struct amlogic_pcf85063),
				GFP_KERNEL);
	if (!pcf85063)
		return -ENOMEM;

	config = i2c_get_match_data(client);
	if (!config)
		return -ENODEV;

	pcf85063->regmap = devm_regmap_init_i2c(client, &config->regmap);
	if (IS_ERR(pcf85063->regmap))
		return PTR_ERR(pcf85063->regmap);

	i2c_set_clientdata(client, pcf85063);

	err = regmap_read(pcf85063->regmap, amlogic_pcf85063_REG_SC, &tmp);
	if (err) {
		dev_err(&client->dev, "RTC chip is not present\n");
		return err;
	}

	pcf85063->rtc = devm_rtc_allocate_device(&client->dev);
	if (IS_ERR(pcf85063->rtc))
		return PTR_ERR(pcf85063->rtc);

	/*
	 * If a Power loss is detected, SW reset the device.
	 * From PCF85063A datasheet:
	 * There is a low probability that some devices will have corruption
	 * of the registers after the automatic power-on reset...
	 */
	if (tmp & amlogic_pcf85063_REG_SC_OS) {
		dev_warn(&client->dev,
			 "POR issue detected, sending a SW reset\n");
		err = regmap_write(pcf85063->regmap, amlogic_pcf85063_REG_CTRL1,
				   amlogic_pcf85063_REG_CTRL1_SWR);
		if (err < 0)
			dev_warn(&client->dev,
				 "SW reset failed, trying to continue\n");
	}

	err = amlogic_pcf85063_load_capacitance(pcf85063, client->dev.of_node,
					config->force_cap_7000 ? 7000 : 0);
	if (err < 0)
		dev_warn(&client->dev, "failed to set xtal load capacitance: %d",
			 err);

	pcf85063->rtc->ops = &amlogic_pcf85063_rtc_ops;
	pcf85063->rtc->range_min = RTC_TIMESTAMP_BEGIN_2000;
	pcf85063->rtc->range_max = RTC_TIMESTAMP_END_2099;
	set_bit(RTC_FEATURE_ALARM_RES_2S, pcf85063->rtc->features);
	clear_bit(RTC_FEATURE_UPDATE_INTERRUPT, pcf85063->rtc->features);
	clear_bit(RTC_FEATURE_ALARM, pcf85063->rtc->features);

	if (config->has_alarms && client->irq > 0) {
		unsigned long irqflags = IRQF_TRIGGER_LOW;

		if (dev_fwnode(&client->dev))
			irqflags = 0;

		err = devm_request_threaded_irq(&client->dev, client->irq,
						NULL, amlogic_pcf85063_rtc_handle_irq,
						irqflags | IRQF_ONESHOT,
						"amlogic-pcf85063", pcf85063);
		if (err) {
			dev_warn(&pcf85063->rtc->dev,
				 "unable to request IRQ, alarms disabled\n");
		} else {
			set_bit(RTC_FEATURE_ALARM, pcf85063->rtc->features);
			device_init_wakeup(&client->dev, true);
			err = dev_pm_set_wake_irq(&client->dev, client->irq);
			if (err)
				dev_err(&pcf85063->rtc->dev,
					"failed to enable irq wake\n");
		}
	}

	nvmem_cfg.priv = pcf85063->regmap;
	devm_rtc_nvmem_register(pcf85063->rtc, &nvmem_cfg);

#ifdef CONFIG_COMMON_CLK
	/* register clk in common clk framework */
	amlogic_pcf85063_clkout_register_clk(pcf85063);
#endif
	//printk("hlm test, %s %d\n", __FUNCTION__, __LINE__);

	err = devm_rtc_register_device(pcf85063->rtc);
	if (err)
		return err;

	/*
	 * Expose the vendor bootalarm attribute regardless of whether an IRQ
	 * is available: it drives the RTC alarm registers directly so the
	 * PCF85063A can power the board on through the PMIC.
	 */
	amlogic_pcf85063_sysfs_add_bootalarm(client, pcf85063->rtc);

	return 0;
}

static const struct i2c_device_id amlogic_pcf85063_ids[] = {
	{ "pca85073a", .driver_data = (kernel_ulong_t)&amlogic_config_pcf85063a },
	{ "pcf85063", .driver_data = (kernel_ulong_t)&amlogic_config_pcf85063 },
	{ "pcf85063tp", .driver_data = (kernel_ulong_t)&amlogic_config_pcf85063tp },
	{ "pcf85063a", .driver_data = (kernel_ulong_t)&amlogic_config_pcf85063a },
	{ "rv8263", .driver_data = (kernel_ulong_t)&amlogic_config_rv8263 },
	{}
};
MODULE_DEVICE_TABLE(i2c, amlogic_pcf85063_ids);

#ifdef CONFIG_OF
static const struct of_device_id amlogic_pcf85063_of_match[] = {
	{ .compatible = "nxp,pca85073a", .data = &amlogic_config_pcf85063a },
	{ .compatible = "nxp,pcf85063", .data = &amlogic_config_pcf85063 },
	{ .compatible = "nxp,pcf85063tp", .data = &amlogic_config_pcf85063tp },
	{ .compatible = "nxp,pcf85063a", .data = &amlogic_config_pcf85063a },
	{ .compatible = "microcrystal,rv8263", .data = &amlogic_config_rv8263 },
	{}
};
MODULE_DEVICE_TABLE(of, amlogic_pcf85063_of_match);
#endif

/*
 * Turn off the CLKOUT (square wave) output before the system powers off.
 *
 * The clk framework is not guaranteed to unprepare the clkout clock during
 * shutdown, so force the divider/frequency field to the OFF value regardless
 * of the clock's prepare state. Otherwise the 32.768 kHz signal keeps being
 * driven out of the CLKOUT pin while the board is powered down.
 */
static void amlogic_pcf85063_shutdown(struct i2c_client *client)
{
	struct amlogic_pcf85063 *pcf85063 = i2c_get_clientdata(client);

	dev_dbg(&client->dev, "%s\n", __func__);

	regmap_update_bits(pcf85063->regmap, amlogic_pcf85063_REG_CTRL2,
			   amlogic_pcf85063_REG_CLKO_F_MASK,
			   amlogic_pcf85063_REG_CLKO_F_OFF);
}

static struct i2c_driver amlogic_pcf85063_driver = {
	.driver		= {
		.name	= "amlogic-rtc-pcf85063",
		.of_match_table = of_match_ptr(amlogic_pcf85063_of_match),
	},
	.probe		= amlogic_pcf85063_probe,
	.shutdown	= amlogic_pcf85063_shutdown,
	.id_table	= amlogic_pcf85063_ids,
};

//module_i2c_driver(amlogic_pcf85063_driver);

int __init amlogic_pcf85063_init(void)
{
	return i2c_add_driver(&amlogic_pcf85063_driver);
}

void __exit amlogic_pcf85063_exit(void)
{
	i2c_del_driver(&amlogic_pcf85063_driver);
}
MODULE_AUTHOR("Søren Andersen <san@rosetechnology.dk>");
MODULE_DESCRIPTION("PCF85063 RTC driver");
MODULE_LICENSE("GPL");
