// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2026 Amlogic, Inc. All rights reserved.
 * Copyright (C) 2024 SGMICRO Incorporated.
 */

#include <linux/module.h>
#include <linux/power_supply.h>
#include <linux/types.h>
#include <linux/minmax.h>
#include <linux/gpio/consumer.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/usb/phy.h>
#include <linux/phy/phy.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/of_regulator.h>
#include <linux/regulator/machine.h>
#include <generated/uapi/linux/version.h>
#include <linux/acpi.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/workqueue.h>
#include <linux/of_gpio.h>
#include <linux/thermal.h>
#include "sgm41542s.h"

/*
 * Feature switches are provided via Kconfig:
 *   CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
 *     keep the system awake while charging so it does not enter suspend
 *   CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
 *     use an RTC alarm during suspend charging to wake up periodically
 */

#define SGM_DRV_VERSION		"V1.2"
#define SGM_LOG		"[CHARGER] "

#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
#include <linux/rtc.h>
#define SGM_THERMAL_WAKEUP_SEC		60
#endif
#define SGM_THERMAL_STATE_MAX		3
#define SGM_THERMAL_CURR_2A		2000000
#define SGM_THERMAL_CURR_1A		1000000
#define SGM_THERMAL_LOW_TEMP_C		15
/* buck efficiency used to convert PD input power to battery charge current */
#define SGM_PD_CHRG_EFFICIENCY		90	/* percent */
#define SGM_NO_BATTERY_VBAT_uV		2400000

static int dbg_enable;
module_param_named(charger_dbg_level, dbg_enable, int, 0644);

#define SGM_INFO(fmt, args...) \
	do { \
		if (dbg_enable) { \
			pr_info("[CHARGER]: " fmt, ##args); \
		} \
	} while (0)

struct sgm41542s_device {
	struct i2c_client *client;
	struct device *dev;
	struct power_supply *charger;
	struct mutex lock;		//state lock
	struct mutex i2c_rw_lock;	//i2c read/write lock
	struct wakeup_source *charger_monitor_wakelock;
	struct wakeup_source *charger_detect_wakelock;
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	struct wakeup_source *usb_wakelock;
	bool usb_online;
	bool usb_wakelock_enabled;
	bool usb_wakelock_attr_created;
#endif
	char model_name[I2C_NAME_SIZE];
	struct sgm41542s_init_data init_data;
	struct sgm41542s_state state;
	struct regulator_dev *otg_rdev;
	struct notifier_block pm_nb;
	struct notifier_block psy_nb;
	const char *usb_psy_name;
	bool psy_nb_registered;
	bool pm_nb_registered;
	bool dev_node_created;
	bool intr_gpio_requested;
	bool recharge_attr_created;
	bool monitor_work_inited;
	bool irq_requested;
	bool irq_wake_enabled;
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
	struct rtc_device *rtc;
	bool rtc_alarm_armed;
	bool rtc_wakeup_enabled;
	bool rtc_wakeup_attr_created;
#endif
	bool pd_ibus_valid;
	u32 pd_ibus;
	bool pd_vbus_valid;
	u32 pd_vbus;
	bool charge_threshold_stop;
	bool no_battery;

	//bool sgm41542s_suspend_flag;
	bool watchdog_enable;
	int device_id;
	bool chg_en;
	//bool charge_done;
	bool safetytimer_en;
	enum power_supply_usb_type usb_type;

	struct workqueue_struct *sgm_monitor_wq;
	struct delayed_work feed_watchdog_work;
	struct delayed_work charger_monitor_work;
	struct delayed_work charger_detect_work;
	struct delayed_work hvdcp_work;
	struct delayed_work force_detect_work;

	int set_vbus;

	int force_detect_count;
	int qc2_en;
	int qc3_en;

	u32 intr_gpio;
	//u32 chg_stat_gpio;

	struct gpio_desc *led_r;
	struct gpio_desc *led_g;
	struct gpio_desc *led_b;
	struct gpio_desc *otg_boost_en;

	struct thermal_cooling_device *thermal_cdev;
	unsigned long thermal_state;
	bool thermal_enabled;
	bool low_temp_limited;
	struct power_supply *battery;
};

static struct sgm_vendor_info s_chg_vendor[MAX_PN_ID] = {
	[SGM41542S_PN_ID]  = { "sgm41542s", (BIT(6) | BIT(4))},
	[SGM41516S_PN_ID]  = { "sgm41516s", (BIT(6) | BIT(5))},

};

static const char *const sgm41542s_adc_name[ADC_MAX_NUM] = {
	"ADC_VBAT",
	"ADC_VSYS",
	"ADC_TS",
	"ADC_VBUS",
	"ADC_IBAT",
	"ADC_IBUS",
};

static const char *const sgm41542s_chrg_types[] = {
	"NOT_INPUT",
	"SDP",
	"CDP",
	"DCP",
	"reserved",
	"UNKNOWN",
	"NON_STANDARD",
	"OTG"
};

static const char *const sgm41542s_chrg_stat[] = {
	"Charge_Disable",
	"Pre_Charge",
	"Fast_Charging",
	"Charging_Terminated",
};

static const char *const sgm41542s_chrg_fault[] = {
	"Normal",
	"Input_Fault(VBUS_OVP or VBAT<VBUS<3.8V)",
	"Thermal_Shutdown",
	"Charge_Safety_Timer_Expired",
};

static const char *const sgm41542s_ntc_fault[] = {
	"normal",
	"reserved",
	"warm",
	"cool",
	"Reserved",
	"Cold",
	"Hot",
	"Reserved",
};

/* SGM41542S REG06 BOOST_LIM[5:4], uV */
__maybe_unused static const unsigned int SYS_MIN[] = {
	2600000, 2800000, 3000000, 3200000, 3400000, 3500000, 3600000, 3700000
};

static const unsigned int OTG_CURRENT_LIMIT[] = {
	500000, 1000000, 1200000, 1500000, 2000000, 2500000, 3000000, 3200000,
};

static const unsigned int OTG_VOLTAGE_STABLE[] = {
	4850000, 5000000, 5150000, 5300000, 5800000, 6400000, 6900000, 7500000,
};

__maybe_unused static const unsigned int IBATOCP_STABLE[] = {
	6000000, 8000000, 10000000, 12000000
};

/* recharge threshold offset below VREG, uV */
static const unsigned int RECHRG_STABLE[] = {
	100000, 200000, 300000, 600000
};

enum SGM41542S_VINDPM_OS {
	VINDPM_OS_3900mV,
	VINDPM_OS_5900mV,
	VINDPM_OS_7500mV,
	VINDPM_OS_10500mV,
};

/**********************************************************
 *
 *	[I2C Function For Read/Write sgm41542xx]
 *
 *********************************************************/

static int sgm41542xx_write_reg(struct sgm41542s_device *sgm, u8 reg, u8 val)
{
	s32 ret;

	ret = i2c_smbus_write_byte_data(sgm->client, reg, val);
	if (ret < 0) {
		pr_err(SGM_LOG "%s i2c write fail: can't write 0x%02X to reg 0x%02X: %d\n",
		__func__, val, reg, ret);
	return ret;
	}

	return 0;
}

static int sgm41542xx_read_reg(struct sgm41542s_device *sgm, u8 reg, int *data)
{
	s32 ret;

	ret = i2c_smbus_read_byte_data(sgm->client, reg);
	if (ret < 0) {
		pr_err(SGM_LOG "%s i2c read fail: can't read from reg 0x%02X\n", __func__, reg);
		return ret;
	}

	*data = (u8)ret;

	return 0;
}

static int sgm41542xx_update_bits(struct sgm41542s_device *sgm, u8 reg, u8 mask, u8 data)
{
	int ret;
	int tmp;

	mutex_lock(&sgm->i2c_rw_lock);
	ret = sgm41542xx_read_reg(sgm, reg, &tmp);
	if (ret) {
		pr_err(SGM_LOG "%s Failed: read1 reg=%02X, ret=%d\n", __func__, reg, ret);
		goto out;
	}

	tmp &= ~mask;
	tmp |= data & mask;

	ret = sgm41542xx_write_reg(sgm, reg, tmp);
	if (ret)
		pr_err(SGM_LOG "%s Failed: write reg=%02X, ret=%d\n", __func__, reg, ret);

out:
	mutex_unlock(&sgm->i2c_rw_lock);
	return ret;
}

/**********************************************************
 *
 *	 [Internal Function]
 *
 *********************************************************/

__maybe_unused static int sgm41542s_jeita_en(struct sgm41542s_device *sgm, bool en)
{
	int ret;

	if (sgm->device_id) {//sgm41516s
		if (en) {
			ret = sgm41542xx_update_bits(sgm,
					 SGM41542S_CHRG_CTRL_6,
					 SGM41542S_JEITA_SET,
					 0);
		} else {
			ret = sgm41542xx_update_bits(sgm,
					 SGM41542S_CHRG_CTRL_6,
					 SGM41542S_JEITA_SET,
					 1);
		}
	} else {//sgm41542s 0xd[0] JEITA_SET Enable (default)
		if (en) {
			ret = sgm41542xx_update_bits(sgm,
					 SGM41542S_CHRG_CTRL_6,
					 SGM41542S_JEITA_SET,
					 1);
		} else {
			ret = sgm41542xx_update_bits(sgm,
					 SGM41542S_CHRG_CTRL_6,
					 SGM41542S_JEITA_SET,
					 0);
		}
	}

	if (ret)
		dev_err(sgm->dev, SGM_LOG "SGM41542S_JEITA_SET failed!\n");

	return ret;
}

static int sgm41542s_bc12_auto_en(struct sgm41542s_device *sgm, bool en)
{
	int ret;

	if (en) {
		ret = sgm41542xx_update_bits(sgm,
			SGM41542S_CHRG_CTRL_10,
			SGM41542S_BC12,
			SGM41542S_BC12);
	} else {
		ret = sgm41542xx_update_bits(sgm,
			SGM41542S_CHRG_CTRL_10,
			SGM41542S_BC12,
			0);
	}

	if (ret)
		dev_err(sgm->dev, SGM_LOG "SGM41542S_BC12 failed!\n");

	return ret;
}

static int sgm41542s_get_vindpm_offset_os(struct sgm41542s_device *sgm)
{
	int ret;
	u32 reg_val;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CTRL_7, &reg_val);
	if (ret)
		return ret;

	reg_val = reg_val & SGM41542S_VINDPM_OS_MASK;

	return reg_val;
}

static int sgm41542s_set_vindpm_offset_os(struct sgm41542s_device *sgm,
					 enum SGM41542S_VINDPM_OS offset_os)
{
	int ret;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_7,
				 SGM41542S_VINDPM_OS_MASK,
				 offset_os);

	if (ret)
		dev_err(sgm->dev, SGM_LOG "set vindpm offset os error!\n");

	return ret;
}

static int sgm41542s_watchdog_timer_feed(struct sgm41542s_device *sgm)
{
	int ret;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_1,
				 SGM41542S_WD_RST,
				 SGM41542S_WD_RST);

	if (ret)
		pr_err(SGM_LOG "set watchdog timer reset error\n");

	SGM_INFO("%s ok\n", __func__);
	return ret;
}

static int sgm41542s_set_watchdog_timer(struct sgm41542s_device *sgm, u8 reg_val)
{
	int ret;

	/* reg_val is the raw WDT_TIMER[5:4] field: DISABLE/40S/80S/160S */
	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_2,
				 SGM41542S_WDT_TIMER_MASK,
				 reg_val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set wdt timer err i2c:%02x!\n",
			sgm->client->addr);
		return ret;
	}

	if (reg_val) {
		if (!sgm->watchdog_enable && sgm->sgm_monitor_wq)
			queue_delayed_work(sgm->sgm_monitor_wq,
					   &sgm->feed_watchdog_work,
					   msecs_to_jiffies(1000 * 5));
		sgm->watchdog_enable = true;
	} else {
		sgm->watchdog_enable = false;
		if (sgm->sgm_monitor_wq)
			cancel_delayed_work_sync(&sgm->feed_watchdog_work);
		sgm41542s_watchdog_timer_feed(sgm);
	}

	SGM_INFO("%s ok\n", __func__);
	return 0;
}

static int sgm41542s_enable_charger(struct sgm41542s_device *sgm)
{
	int ret;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_1,
				 SGM41542S_CHRG_EN,
				 SGM41542S_CHRG_EN);
	if (ret)
		dev_err(sgm->dev, SGM_LOG "enable charger error!\n");

	SGM_INFO("%s ok\n", __func__);
	return ret;
}

static int sgm41542s_disable_charger(struct sgm41542s_device *sgm)
{
	int ret;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_1,
				 SGM41542S_CHRG_EN,
				 0);
	if (ret)
		dev_err(sgm->dev, SGM_LOG "disable charger error!\n");

	return ret;
}

static int sgm41542s_set_ship_mode(struct sgm41542s_device *sgm, int value)
{
	u8 val = (value) ? BIT(5) : 0;

	return sgm41542xx_update_bits(sgm, SGM41542S_CHRG_CTRL_4, BIT(5), val);
}

static int sgm41542s_set_vac_ovp(struct sgm41542s_device *sgm)
{
	int reg_val;
	int ret;

	reg_val = 0xFF & SGM41542S_VAC_OVP_MASK;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_8,
				 SGM41542S_VAC_OVP_MASK,
				 reg_val);

	SGM_INFO("%s ret=%d\n", __func__, ret);
	if (ret)
		dev_err(sgm->dev, SGM_LOG "set vac ovp error!\n");

	return ret;
}

static int sgm41542s_set_recharge_volt(struct sgm41542s_device *sgm,
				       u32 recharge_volt)
{
	int reg_val;
	int ret;

	for (reg_val = 1; reg_val < 4 && recharge_volt >= RECHRG_STABLE[reg_val]; reg_val++)
		SGM_INFO("reg_val:%d recharge_volt:%u\n", reg_val, recharge_volt);

	reg_val--;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_9,
				 SGM41542S_VRECHARGE_MASK,
				 reg_val);

	if (ret)
		dev_err(sgm->dev, SGM_LOG "set recharger error!\n");

	SGM_INFO("%s ok.\n", __func__);
	//sgm->init_data.vrecharge = recharge_volt;
	return ret;
}

static int sgm41542s_set_otg_voltage(struct sgm41542s_device *sgm, u32 uv)
{
	int ret = 0;
	int reg_val;

	for (reg_val = 1; reg_val < 8 && uv >= OTG_VOLTAGE_STABLE[reg_val]; reg_val++)
		SGM_INFO("[set_otg_voltage] %d uv:%u\n", reg_val, uv);

	reg_val--;

	reg_val = reg_val << SGM41542S_BOOSTV_SHIFT;
	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_3,
				 SGM41542S_BOOSTV,
				 reg_val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set otg voltage error!\n");
		return ret;
	}

	return ret;
}

static int sgm41542s_set_otg_current(struct sgm41542s_device *sgm, u32 ua)
{
	int ret = 0;
	int reg_val = 0;

	for (reg_val = 1; reg_val < 8 && ua >= OTG_CURRENT_LIMIT[reg_val]; reg_val++)
		SGM_INFO("[set_otg_current] %d ua:%u\n", reg_val, ua);

	reg_val--;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_8,
				 SGM41542S_BOOST_LIM,
				 reg_val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set boost current limit error!\n");
		return ret;
	}
	return ret;
}

static int sgm41542s_set_otg_enable(struct sgm41542s_device *sgm, bool en)
{
	int ret = 0;
	int val;

	if (en)
		val = SGM41542S_OTG_EN;
	else
		val = 0;
	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_1,
				 SGM41542S_OTG_EN,
				 val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set OTG enable error!\n");
		return ret;
	}

	return 0;
}

static int sgm41542s_get_otg_enable(struct sgm41542s_device *sgm)
{
	int val = 0;
	int ret;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CTRL_1, &val);
	if (ret)
		return ret;

	return !!(val & SGM41542S_OTG_EN);
}

static int sgm41542s_set_input_volt_lim(struct sgm41542s_device *sgm,
				       u32 vindpm)
{
	enum SGM41542S_VINDPM_OS os_val;
	unsigned int offset;
	unsigned int reg_val;
	int ret;

	SGM_INFO("%s vindpm(vbus):%u uV\n", __func__, vindpm);
	if (vindpm < SGM41542S_VINDPM_V_MIN_uV ||
	    vindpm > SGM41542S_VINDPM_V_MAX_uV)
		return -EINVAL;

	if (vindpm < 5900000) {
		os_val = VINDPM_OS_3900mV;
		offset = 3900000;
	} else if (vindpm < 7500000) {
		os_val = VINDPM_OS_5900mV;
		offset = 5900000;
	} else if (vindpm < 10500000) {
		os_val = VINDPM_OS_7500mV;
		offset = 7500000;
	} else {
		os_val = VINDPM_OS_10500mV;
		offset = 10500000;
	}

	ret = sgm41542s_set_vindpm_offset_os(sgm, os_val);
	if (ret) {
		pr_err(SGM_LOG "set vin dpm error!\n");
		return ret;
	}

	/* 4-bit field: saturate instead of wrapping around (e.g. 5.5V -> 3.9V) */
	reg_val = (vindpm - offset) / SGM41542S_VINDPM_STEP_uV;
	if (reg_val > 0xF)
		reg_val = 0xF;

	ret = sgm41542xx_update_bits(sgm, SGM41542S_CHRG_CTRL_3,
				 SGM41542S_VINDPM_V_MASK, reg_val);
	if (ret) {
		pr_err(SGM_LOG "input voltage error!\n");
		return ret;
	}

	//sgm->init_data.vlim = vindpm;
	return 0;
}

static int sgm41542s_get_input_volt_lim(struct sgm41542s_device *sgm, u32 *uV)
{
	int ret;
	int offset;
	u32 vlim;
	int temp;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CTRL_3, &vlim);
	if (ret)
		return ret;

	temp = sgm41542s_get_vindpm_offset_os(sgm);
	if (temp == 0)
		offset = 3900000; //uv
	else if (temp == 1)
		offset = 5900000;
	else if (temp == 2)
		offset = 7500000;
	else if (temp == 3)
		offset = 10500000;
	else
		return temp;

	*uV = offset + (vlim & 0x0F) * SGM41542S_VINDPM_STEP_uV;

	//SGM_INFO("%s vindpm(vbus):%u uV\n", __func__, *uV);
	return 0;
}

static int sgm41542s_set_input_curr_lim(struct sgm41542s_device *sgm, u32 iindpm)
{
	int reg_val;
	int ret;

	SGM_INFO("%s iindpm(ibus):%u uA\n", __func__, iindpm);
	if (iindpm < SGM41542S_IINDPM_I_MIN_uA)
		iindpm =  SGM41542S_IINDPM_I_MIN_uA;
	else if (iindpm > SGM41542S_IINDPM_I_MAX_uA)
		iindpm =  SGM41542S_IINDPM_I_MAX_uA;

	reg_val = (iindpm - SGM41542S_IINDPM_I_MIN_uA) / SGM41542S_IINDPM_STEP_uA;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_INPUT_CURR_LIMIT,
				 SGM41542S_IINDPM_I_MASK,
				 reg_val);
	if (ret) {
		pr_err(SGM_LOG "set input current limit error!\n");
		return ret;
	}

	//sgm->init_data.ilim = iindpm;
	return 0;
}

static int sgm41542s_get_input_curr_lim(struct sgm41542s_device *sgm, u32 *iindpm)
{
	int ret;
	int val;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_INPUT_CURR_LIMIT, &val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "get input current limit error!\n");
		return ret;
	}
	*iindpm = (val & SGM41542S_IINDPM_I_MASK) * SGM41542S_IINDPM_STEP_uA +
		  SGM41542S_IINDPM_I_MIN_uA;

	//SGM_INFO("%s iindpm(ibus):%u uA\n", __func__, *iindpm);
	return ret;
}

static int sgm41542s_get_term_curr(struct sgm41542s_device *sgm, u32 *uA)
{
	int ret;
	int val;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_PRE_TERM, &val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "get input current limit error!\n");
		return ret;
	}
	*uA = (val & SGM41542S_TERMCHRG_CUR_MASK) * SGM41542S_TERMCHRG_CURR_STEP_uA +
	      SGM41542S_TERMCHRG_I_MIN_uA;

	return ret;
}

static int sgm41542s_set_term_curr(struct sgm41542s_device *sgm, u32 uA)
{
	int reg_val;
	int ret;

	SGM_INFO("%s: %u uA\n", __func__, uA);
	if (uA < SGM41542S_TERMCHRG_I_MIN_uA)
		uA = SGM41542S_TERMCHRG_I_MIN_uA;
	else if (uA > SGM41542S_TERMCHRG_I_MAX_uA)
		uA = SGM41542S_TERMCHRG_I_MAX_uA;

	reg_val = (uA - SGM41542S_TERMCHRG_I_MIN_uA) / SGM41542S_TERMCHRG_CURR_STEP_uA;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_PRE_TERM,
				 SGM41542S_TERMCHRG_CUR_MASK,
				 reg_val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set term current error!\n");
		return ret;
	}

	//sgm->init_data.iterm = uA;
	return 0;
}

static int sgm41542s_set_prechrg_curr(struct sgm41542s_device *sgm, u32 uA)
{
	int reg_val;
	int ret;

	SGM_INFO("%s: %u uA\n", __func__, uA);
	if (uA < SGM41542S_PRECHRG_I_MIN_uA)
		uA = SGM41542S_PRECHRG_I_MIN_uA;
	else if (uA > SGM41542S_PRECHRG_I_MAX_uA)
		uA = SGM41542S_PRECHRG_I_MAX_uA;

	reg_val = (uA - SGM41542S_PRECHRG_I_MIN_uA) / SGM41542S_PRECHRG_CURR_STEP_uA;

	reg_val = reg_val << 4;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_PRE_TERM,
				 SGM41542S_PRECHRG_CUR_MASK,
				 reg_val);
	if (ret)
		dev_err(sgm->dev, SGM_LOG "set precharge current error!\n");

	//sgm->init_data.iprechg = uA;
	return ret;
}

static int sgm41542s_get_chrg_curr(struct sgm41542s_device *sgm, u32 *uA)
{
	int ret;
	int reg_val;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CURR_LIMIT, &reg_val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "[%s] error!\n", __func__);
		return ret;
	}
	*uA = (reg_val & SGM41542S_ICHRG_CUR_MASK) * SGM41542S_ICHRG_I_STEP_uA +
		SGM41542S_ICHRG_I_MIN_uA;

	if (*uA > SGM41542S_ICHRG_I_MAX_uA)
		*uA = SGM41542S_ICHRG_I_MAX_uA;

	return 0;
}

static int sgm41542s_get_chrg_volt(struct sgm41542s_device *sgm, u32 *chrg_volt)
{
	int val;
	int ret;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_BAT_VOLT_LIMIT, &val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "[%s] error!\n", __func__);
		return ret;
	}
	*chrg_volt = ((val & SGM41542S_VREG_V_MASK) >> SGM41542S_VREG_V_SHIFT) *
			SGM41542S_VREG_V_STEP_uV + SGM41542S_VREG_V_MIN_uV;

	return 0;
}

static int sgm41542s_set_chrg_volt(struct sgm41542s_device *sgm, u32 chrg_volt)
{
	int reg_val;
	int ret;

	SGM_INFO("%s vchrg(vbat):%u uV\n", __func__, chrg_volt);
	if (chrg_volt < SGM41542S_VREG_V_MIN_uV)
		chrg_volt = SGM41542S_VREG_V_MIN_uV;
	else if (chrg_volt > SGM41542S_VREG_V_MAX_uV)
		chrg_volt = SGM41542S_VREG_V_MAX_uV;

	reg_val = (chrg_volt - SGM41542S_VREG_V_MIN_uV) / SGM41542S_VREG_V_STEP_uV;

	reg_val = reg_val << SGM41542S_VREG_V_SHIFT;
	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_BAT_VOLT_LIMIT,
				 SGM41542S_VREG_V_MASK,
				 reg_val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set charge voltage error!\n");
		return ret;
	}

	//sgm->init_data.vchrg = chrg_volt;
	return 0;
}

static int sgm41542s_set_chrg_curr(struct sgm41542s_device *sgm, u32 uA)
{
	int reg_val;
	int ret;

	SGM_INFO("%s ichrg(ibat):%d uA\n", __func__, uA);
	if (uA > SGM41542S_ICHRG_I_MAX_uA)
		uA = SGM41542S_ICHRG_I_MAX_uA;

	reg_val = uA / SGM41542S_ICHRG_I_STEP_uA;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CURR_LIMIT,
				 SGM41542S_ICHRG_CUR_MASK,
				 reg_val);
	if (ret) {
		pr_err(SGM_LOG "set ichrg current error! ret=%d\n", ret);
		return ret;
	}

	//sgm->init_data.ichrg = uA;
	return 0;
}

/*
 * Convert the negotiated PD input power (Vbus * Ibus) into the maximum
 * battery charge current with buck efficiency taken into account:
 *   Ibat = Vbus * Ibus * eff / Vbat
 * Vbus is in uV, Ibus in uA, Vbat in uV, so the result is in uA.
 * Falls back to the hardware limit when PD voltage/current is unknown.
 */
static u32 sgm41542s_pd_max_chrg_curr(struct sgm41542s_device *sgm)
{
	u32 vbat_mv = sgm->state.adc[ADC_VBAT] / 1000;
	u32 vbus_mv = sgm->pd_vbus / 1000;
	u32 ibus_ma = sgm->pd_ibus / 1000;
	u32 curr;

	if (!sgm->pd_vbus_valid || !sgm->pd_ibus_valid)
		return SGM41542S_ICHRG_I_MAX_uA;

	if (!vbat_mv)
		vbat_mv = sgm->init_data.vchrg / 1000;
	if (!vbat_mv)
		return SGM41542S_ICHRG_I_MAX_uA;

	curr = vbus_mv * ibus_ma / vbat_mv * SGM_PD_CHRG_EFFICIENCY / 100 * 1000;

	if (curr > SGM41542S_ICHRG_I_MAX_uA)
		curr = SGM41542S_ICHRG_I_MAX_uA;

	return curr;
}

static u32 sgm41542s_thermal_target_curr(struct sgm41542s_device *sgm)
{
	/* PD target is derived from negotiated power, else use configured base */
	u32 curr = sgm->pd_ibus_valid ? sgm41542s_pd_max_chrg_curr(sgm) :
					sgm->init_data.ichrg;

	switch (sgm->thermal_state) {
	case 0:
		break;
	case 1:
		curr = min_t(u32, curr, SGM_THERMAL_CURR_2A);
		break;
	case 2:
		curr = min_t(u32, curr, SGM_THERMAL_CURR_1A);
		break;
	default:
		curr = 0;
		break;
	}

	if (sgm->low_temp_limited)
		curr = min_t(u32, curr, SGM_THERMAL_CURR_1A);

	return curr;
}

static int sgm41542s_thermal_apply(struct sgm41542s_device *sgm)
{
	u32 curr;

	mutex_lock(&sgm->lock);
	curr = sgm41542s_thermal_target_curr(sgm);
	mutex_unlock(&sgm->lock);

	return sgm41542s_set_chrg_curr(sgm, curr);
}

static int sgm41542s_thermal_get_max_state(struct thermal_cooling_device *cdev,
					   unsigned long *state)
{
	*state = SGM_THERMAL_STATE_MAX;
	return 0;
}

static int sgm41542s_thermal_get_cur_state(struct thermal_cooling_device *cdev,
					   unsigned long *state)
{
	struct sgm41542s_device *sgm = cdev->devdata;

	mutex_lock(&sgm->lock);
	*state = sgm->thermal_state;
	mutex_unlock(&sgm->lock);

	return 0;
}

static int sgm41542s_thermal_set_cur_state(struct thermal_cooling_device *cdev,
					   unsigned long state)
{
	struct sgm41542s_device *sgm = cdev->devdata;

	if (state > SGM_THERMAL_STATE_MAX)
		state = SGM_THERMAL_STATE_MAX;

	mutex_lock(&sgm->lock);
	if (sgm->thermal_state == state) {
		mutex_unlock(&sgm->lock);
		return 0;
	}
	sgm->thermal_state = state;
	mutex_unlock(&sgm->lock);

	SGM_INFO("[thermal] set state %lu\n", state);

	return sgm41542s_thermal_apply(sgm);
}

static const struct thermal_cooling_device_ops sgm41542s_thermal_cooling_ops = {
	.get_max_state = sgm41542s_thermal_get_max_state,
	.get_cur_state = sgm41542s_thermal_get_cur_state,
	.set_cur_state = sgm41542s_thermal_set_cur_state,
};

static void sgm41542s_thermal_low_temp_check(struct sgm41542s_device *sgm)
{
	union power_supply_propval val = { 0 };
	bool limited;
	int ret;

	if (!sgm->thermal_enabled)
		return;

	if (!sgm->battery)
		sgm->battery = power_supply_get_by_name("battery");
	if (!sgm->battery)
		return;

	ret = power_supply_get_property(sgm->battery, POWER_SUPPLY_PROP_TEMP, &val);
	if (ret)
		return;

	limited = val.intval < SGM_THERMAL_LOW_TEMP_C * 10;

	mutex_lock(&sgm->lock);
	if (sgm->low_temp_limited == limited) {
		mutex_unlock(&sgm->lock);
		return;
	}
	sgm->low_temp_limited = limited;
	mutex_unlock(&sgm->lock);

	SGM_INFO("[thermal] battery temp %d, low temp limit %d\n", val.intval, limited);

	sgm41542s_thermal_apply(sgm);
}

static int sgm41542s_thermal_init(struct sgm41542s_device *sgm)
{
	if (!of_find_property(sgm->dev->of_node, "#cooling-cells", NULL))
		return 0;

	sgm->thermal_cdev = devm_thermal_of_cooling_device_register(sgm->dev,
					sgm->dev->of_node, "sgm41542s-charger",
					sgm, &sgm41542s_thermal_cooling_ops);
	if (IS_ERR(sgm->thermal_cdev)) {
		dev_dbg(sgm->dev, "[thermal] cooling device not registered: %ld\n",
			PTR_ERR(sgm->thermal_cdev));
		sgm->thermal_cdev = NULL;
		return 0;
	}

	sgm->thermal_enabled = true;

	return 0;
}

static int sgm41542s_force_dpdm(struct sgm41542s_device *sgm)
{
	int ret;

	ret = sgm41542xx_update_bits(sgm, SGM41542S_CHRG_CTRL_4, SGM41542S_IINDET_EN,
				     SGM41542S_IINDET_EN);
	if (ret < 0) {
		pr_err(SGM_LOG "update bit fail, ret = %d\n", ret);
		return ret;
	}

	SGM_INFO("[%s] successful\n", __func__);

	return ret;
}

__maybe_unused static bool sgm41542s_dpdm_detect_is_done(struct sgm41542s_device *sgm)
{
	int chrg_flag = 0, ret;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_FLAG, &chrg_flag);
	if (ret)
		dev_err(sgm->dev, SGM_LOG "Check DPDM detect error\n");

	return (chrg_flag & SGM41542S_INPUT_DET_DONE) ? true : false;
}

static int sgm41542s_adc_enable(struct sgm41542s_device *sgm, bool en)
{
	int ret;

	if (en) {
		ret = sgm41542xx_update_bits(sgm,
				SGM41542S_CHRG_CTRL_9,
				SGM41542S_CONV_START,
				SGM41542S_CONV_START);

		ret += sgm41542xx_update_bits(sgm,
				SGM41542S_CHRG_CTRL_9,
				SGM41542S_CONV_RATE,
				SGM41542S_CONV_RATE);
		if (ret)
			dev_err(sgm->dev, SGM_LOG "disable charger error!\n");
	} else {
		ret = sgm41542xx_update_bits(sgm,
				SGM41542S_CHRG_CTRL_9,
				SGM41542S_CONV_START,
				0);
		ret += sgm41542xx_update_bits(sgm,
				SGM41542S_CHRG_CTRL_9,
				SGM41542S_CONV_RATE,
				0);
		if (ret)
			dev_err(sgm->dev, SGM_LOG "disable charger error!\n");
	}

	sgm->chg_en = en;
	return 0;
}

static int sgm41542s_get_adc_data(struct sgm41542s_device *sgm,
				int channel, int *result)
{
	u32 val = 0, val1 = 0, val2 = 0;
	int ret;

	if (channel >= ADC_MAX_NUM)
		return -EINVAL;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_VBAT_ADC + channel, &val1);
	if (ret < 0) {
		pr_err(SGM_LOG "adc get fail ret:%d, val1:%u\n", ret, val1);
		return ret;
	}

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_VBAT_ADC + channel, &val2);
	if (ret < 0) {
		pr_err(SGM_LOG "adc get fail ret:%d, val2:%u\n", ret, val2);
		return ret;
	}

	if (val1 != val2) {
		SGM_INFO("adc get diff, channel:%d val1:%u val2:%u\n", channel, val1, val2);
		ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_VBAT_ADC + channel, &val2);
		if (ret < 0)
			return ret;
	}
	val = val2;

	switch (channel) {
	case ADC_VBAT:
	case ADC_VSYS:
		*result = val * 10980 + 2304000;
		break;
	case ADC_TS:
		*result = val * 543 + 21000;
		break;
	case ADC_VBUS:
		if (val == 0)
			*result = 0;
		else
			*result = val * 50000 + 2600000;
		break;
	case ADC_IBAT:
	case ADC_IBUS:
		*result = val * 25100;
		break;

	default:
		break;
	}

	//SGM_INFO("%s = %u->%d", sgm41542s_adc_name[channel], val, *result);
	return ret;
}

/********************** QC Interface hvdcp20 Start ***********************/

static int sgm41542s_set_dpdm(struct sgm41542s_device *sgm, uint8_t dp_val, uint8_t dm_val)
{
	u8 reg_val_dp = 0;
	u8 reg_val_dm = 0;

	int ret;

	reg_val_dp = (dp_val << SGM41542S_DP_VOLT_SHIFT) & SGM41542S_DP_VSEL_MASK;
	reg_val_dm = (dm_val << SGM41542S_DM_VOLT_SHIFT) & SGM41542S_DM_VSEL_MASK;

	ret = sgm41542xx_update_bits(sgm, SGM41542S_DPDM_CTRL_1,
					 SGM41542S_DP_VSEL_MASK, reg_val_dp);
	ret |= sgm41542xx_update_bits(sgm, SGM41542S_DPDM_CTRL_1,
					 SGM41542S_DM_VSEL_MASK, reg_val_dm);

	return ret;
}

static int sgm41542s_charging_set_hvdcp20(struct sgm41542s_device *sgm,
							 u32 vbus_target)
{
	int ret = 0;

	switch (vbus_target) {
	case QC_20_5000mV:
		SGM_INFO("Set vbus target 5v\n");
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_0P0);
		sgm41542s_set_input_volt_lim(sgm, 4500000);
		break;
	case QC_20_9000mV:
		SGM_INFO("Set vbus target 9v\n");
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_3P3, SGM_DP_DM_VOL_0P6);
		sgm41542s_set_input_volt_lim(sgm, 8000000);
		break;
	case QC_20_12000mV:
		SGM_INFO("Set vbus target 12v\n");
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_0P6);
		sgm41542s_set_input_volt_lim(sgm, 11000000);
		break;
	default:
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_HIZ, SGM_DP_DM_VOL_HIZ);
		sgm41542s_set_input_volt_lim(sgm, 4500000);
		break;
	}

	return (ret < 0) ? ret : 0;
}

int sgm41542s_charging_enable_hvdcp30(struct sgm41542s_device *sgm, bool enable)
{
	SGM_INFO("enable %d\n", enable);
	//enter continuous mode DP 0.6, DM 3.3
	if (enable)
		return sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_3P3);
	else
		return sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P0, SGM_DP_DM_VOL_0P0);
}

int sgm41542s_charging_set_hvdcp30(struct sgm41542s_device *sgm, bool increase)
{
	int ret = 0;

	SGM_INFO("increase %d\n", increase);
	if (increase) {
		//DP 3.3, DM 3.3
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_3P3, SGM_DP_DM_VOL_3P3);
		if (ret < 0)
			return ret;
		//TGLITCH CONT_CHANGE 100-200 us
		usleep_range(100, 200);
		//DP 0.6, DM 3.3
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_3P3);
		if (ret < 0)
			return ret;
		usleep_range(100, 200);
	} else {
		//DP 0.6, DM 3.3
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_0P6);
		if (ret < 0)
			return ret;

		usleep_range(100, 200);
		//DP 0.6, DM 3.3
		ret = sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_3P3);
		if (ret < 0)
			return ret;
		usleep_range(100, 200);
	}
	return 0;
}

/********************** QC Interface hvdcp20 End ***********************/

/********************* PE START ************************/

static int sgm41542s_send_ta_current_pattern(struct sgm41542s_device *sgm, bool is_increase)
{
	int val;
	int ret;

	if (is_increase)
		val = SGM41542S_EN_PUMPX | SGM41542S_PUMPX_UP;
	else
		val = SGM41542S_EN_PUMPX | SGM41542S_PUMPX_DN;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_6,
				 SGM41542S_PE_PUMPX_MASK,
				 val);
	if (ret) {
		pr_err(SGM_LOG "increase or reduce voltage fail\n");
		return ret;
	}
	return 0;
}

static int cptime[13][2];

static int dtime(int i)
{
	return 0;
}

#define PEOFFTIME 40
#define PEONTIME 90
static int sgm41542s_send_ta20_current_pattern(struct sgm41542s_device *sgm, u32 chr_vol)
{
	int value;
	int i, j = 0;
	int flag;

	sgm41542s_set_input_curr_lim(sgm, 4200000);
	sgm41542s_set_chrg_curr(sgm, 600000);

	usleep_range(1000, 1200);

	value = (chr_vol - 5500000) / 500000;
	sgm41542s_set_input_curr_lim(sgm, 100000);  // set ibus 100mA
	mdelay(70);

	//getboottime64(&ptime[j++]);
	j++;
	for (i = 4; i >= 0; i--) {
		flag = value & (1 << i);
		if (flag == 0) {
			sgm41542s_set_input_curr_lim(sgm, 700000); // ibus = 700mA

			mdelay(PEOFFTIME);

			//getboottime64(&ptime[j]);
			cptime[j][0] = PEOFFTIME;
			cptime[j][1] = dtime(j);
			if (cptime[j][1] < 30 || cptime[j][1] > 65) {
				SGM_INFO("set ta20 fail1: idx:%d target:%d actual:%d\n",
					i, PEOFFTIME, cptime[j][1]);
			}
			j++;
			sgm41542s_set_input_curr_lim(sgm, 0);
			mdelay(PEONTIME);
			//getboottime64(&ptime[j]);
			cptime[j][0] = PEONTIME;
			cptime[j][1] = dtime(j);
			if (cptime[j][1] < 90 || cptime[j][1] > 115) {
				SGM_INFO("set ta20 fail2: idx:%d target:%d actual:%d\n",
					i, PEOFFTIME, cptime[j][1]);
			}
			j++;
		} else {
			sgm41542s_set_input_curr_lim(sgm, 700000); // ibus = 700mA
			mdelay(PEONTIME);
			//getboottime64(&ptime[j]);
			cptime[j][0] = PEONTIME;
			cptime[j][1] = dtime(j);
			if (cptime[j][1] < 90 || cptime[j][1] > 115) {
				SGM_INFO("set ta20 fail3: idx:%d target:%d actual:%d\n",
					i, PEOFFTIME, cptime[j][1]);
			}
			j++;
			sgm41542s_set_input_curr_lim(sgm, 0);
			mdelay(PEOFFTIME);
			//getboottime64(&ptime[j]);
			cptime[j][0] = PEOFFTIME;
			cptime[j][1] = dtime(j);
			if (cptime[j][1] < 30 || cptime[j][1] > 65) {
				SGM_INFO("set ta20 fail4: idx:%d target:%d actual:%d\n",
					i, PEOFFTIME, cptime[j][1]);
			}
			j++;
		}
	}

	sgm41542s_set_input_curr_lim(sgm, 700000); // ibus = 700mA
	mdelay(160);
	//getboottime64(&ptime[j]);
	cptime[j][0] = 160;
	cptime[j][1] = dtime(j);
	if (cptime[j][1] < 150 || cptime[j][1] > 240) {
		SGM_INFO("set_ta20_current_pattern fail5: idx:%d target:%d actual:%d\n",
			i, PEOFFTIME, cptime[j][1]);
	}
	j++;
	sgm41542s_set_input_curr_lim(sgm, 0);
	mdelay(30);
	sgm41542s_set_input_curr_lim(sgm, 700000); // ibus = 700mA

	SGM_INFO("%d %d: %3d %3d %3d %3d %3d %3d %3d %3d %3d %3d %3d!!\n",
		chr_vol, value, cptime[1][0], cptime[2][0], cptime[3][0],
		cptime[4][0], cptime[5][0], cptime[6][0], cptime[7][0],
		cptime[8][0], cptime[9][0], cptime[10][0], cptime[11][0]);
	SGM_INFO("%3d %3d %3d %3d %3d %3d %3d %3d %3d %3d %3d!!\n",
		cptime[1][1], cptime[2][1], cptime[3][1], cptime[4][1],
		cptime[5][1], cptime[6][1], cptime[7][1], cptime[8][1],
		cptime[9][1], cptime[10][1], cptime[11][1]);
	mdelay(100);
	return 0;
}

static int sgm41542s_set_ta20_reset(struct sgm41542s_device *sgm)
{
	int curr;

	sgm41542s_get_input_curr_lim(sgm, &curr);

	sgm41542s_set_input_curr_lim(sgm, 100000);
	msleep(300);
	return sgm41542s_set_input_curr_lim(sgm, curr);
}

/********************* PE END ************************/

/********************creat devices note start*************************************************/

static ssize_t registers_show(struct device *dev,
			      struct device_attribute *attr,
			      char *buf)
{
	struct sgm41542s_device *sgm41542s = dev_get_drvdata(dev);
	u8 tmpbuf[30];
	int idx = 0;
	u8 addr;
	int val;
	int len;
	int ret;

	for (addr = 0x0; addr <= SGM41542S_DPDM_CTRL_2; addr++) {
		ret = sgm41542xx_read_reg(sgm41542s, addr, &val);
		if (ret == 0) {
			len = snprintf(tmpbuf, 30,
				       "Reg[%.2X] = 0x%.2x\n",
				       addr,
				       val);
			memcpy(&buf[idx], tmpbuf, len);
			idx += len;
		}
	}

	return idx;
}

static ssize_t registers_store(struct device *dev,
			       struct device_attribute *attr,
			       const char *buf, size_t count)
{
	struct sgm41542s_device *sgm41542s = dev_get_drvdata(dev);
	unsigned int reg;
	int ret;
	int val;

	ret = sscanf(buf, "%x %x", &reg, &val);
	if (ret == 2 && reg <= SGM41542S_DPDM_CTRL_2)
		sgm41542xx_write_reg(sgm41542s, (unsigned char)reg, val);

	return count;
}

static ssize_t sgmtest_show(struct device *dev,
			    struct device_attribute *attr,
			    char *buf)
{
	return 0;
}

static ssize_t sgmtest_store(struct device *dev,
			     struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct sgm41542s_device *sgm = dev_get_drvdata(dev);
	unsigned int type, vol;
	int ret;

	//EN_DPDM
	sgm41542xx_update_bits(sgm, SGM41542S_DPDM_CTRL_2,
					 SGM41542S_DPDM_EN, SGM41542S_DPDM_EN);

	ret = sscanf(buf, "%d %d", &type, &vol);
	if (ret == 2 && type == 1) { //QC2.0 test
		if (vol <= 0 || vol > 12) {
			sgm->qc2_en = 0;
			pr_err(SGM_LOG "Input qc2 voltage error.disable DPDM.\n");
			//disable DPDM
			sgm41542xx_update_bits(sgm, SGM41542S_DPDM_CTRL_2,
				 SGM41542S_DPDM_EN, 0);
			cancel_delayed_work(&sgm->hvdcp_work);
			return ret;
		}

		sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_HIZ);
		schedule_delayed_work(&sgm->hvdcp_work, msecs_to_jiffies(1500));
		if (vol == 5)
			sgm->set_vbus = QC_20_5000mV;
		else if (vol == 9)
			sgm->set_vbus = QC_20_9000mV;
		else if (vol == 12)
			sgm->set_vbus = QC_20_12000mV;
		sgm->qc2_en = 1;
	} else if (ret == 2 && type == 2) { //QC3.0 test
		if (vol > 0 && vol <= 3) {
			if (sgm->qc3_en == 0 && vol == 1) {
				sgm41542s_set_dpdm(sgm, SGM_DP_DM_VOL_0P6, SGM_DP_DM_VOL_HIZ);
				mdelay(1500);
				sgm41542s_charging_enable_hvdcp30(sgm, true);
				mdelay(1);
			}
			if (vol == 2)
				ret = sgm41542s_charging_set_hvdcp30(sgm, true); //increase 200mV
			else if (vol == 3)
				ret = sgm41542s_charging_set_hvdcp30(sgm, false);//decrease 200mV

			sgm->qc3_en = 1;
		} else {
			sgm->qc3_en = 0;
			pr_err(SGM_LOG "QC3.0 set vol error! disable DPDM.\n");
			//disable DPDM
			sgm41542xx_update_bits(sgm, SGM41542S_DPDM_CTRL_2,
				 SGM41542S_DPDM_EN, 0);
			return ret;
		}
	} else if (ret == 2 && type == 0) { //PE test
		if (vol == 1) {
			sgm41542s_send_ta_current_pattern(sgm, 1);  //PE1.0 increase
		} else if (vol == 2) {
			sgm41542s_send_ta_current_pattern(sgm, 0);  //PE1.0 decree
		} else if (vol == 3) {
			sgm41542s_send_ta20_current_pattern(sgm, 7500000);  //PE2.0
		} else {
			sgm41542s_set_ta20_reset(sgm); //PE reset
			pr_err(SGM_LOG "PE set vol error! reset tz20, disable DPDM.\n");
			//disable DPDM
			sgm41542xx_update_bits(sgm, SGM41542S_DPDM_CTRL_2,
				 SGM41542S_DPDM_EN, 0);
			return ret;
		}
	}
	return count;
}

static ssize_t otgen_show(struct device *dev,
					 struct device_attribute *attr,
					 char *buf)
{
	int val = 0;
	int ret = 0;
	struct sgm41542s_device *sgm = dev_get_drvdata(dev);

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CTRL_1, &val);
	if (ret) {
		pr_err(SGM_LOG "read SGM41542S_CHRG_CTRL_1 fail!\n");
		return ret;
	}

	if (val & SGM41542S_OTG_EN)
		SGM_INFO("OTG Enabled\n");
	else
		SGM_INFO("OTG Disabled\n");
	return 0;
}

static ssize_t otgen_store(struct device *dev,
					  struct device_attribute *attr,
					  const char *buf, size_t count)
{
	struct sgm41542s_device *sgm = dev_get_drvdata(dev);
	unsigned int en;
	int ret;

	ret = kstrtou32(buf, 10, &en);
	if (ret == 0 && en == 1) {
		sgm41542s_disable_charger(sgm);
		/* OTG setting 5V/1.2A */
		ret = sgm41542s_set_otg_voltage(sgm, 5000000);
		if (ret) {
			pr_err(SGM_LOG "set OTG voltage error!\n");
			return ret;
		}

		ret = sgm41542s_set_otg_current(sgm, 1200000);
		if (ret) {
			pr_err(SGM_LOG "set OTG current error!\n");
			return ret;
		}

		ret = sgm41542s_set_otg_enable(sgm, 1);
		if (ret) {
			pr_err(SGM_LOG "set OTG enable error!\n");
			return ret;
		}
	} else if (ret == 0 && en == 0) {
		ret = sgm41542s_set_otg_enable(sgm, 0);
		if (ret) {
			pr_err(SGM_LOG "set OTG disable error!\n");
			return ret;
		}
	} else if (ret == 0 && en == 2) {// test for iic
		schedule_delayed_work(&sgm->hvdcp_work, msecs_to_jiffies(1500));
	}
	return count;
}

static ssize_t ship_mode_show(struct device *dev,
	struct device_attribute *attr, char *buf)
{
	struct sgm41542s_device *sgm = dev_get_drvdata(dev);
	int ret = 0;
	int mode = 0;
	int reg_val;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CTRL_4, &reg_val);
	if (ret == 0) {
		mode = FIELD_GET(BIT(5), reg_val);

		ret = sprintf(buf, "ship_mode = %d\n", mode);
		SGM_INFO("ship mode:%d\n", mode);
	}

	return ret;
}

static ssize_t ship_mode_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	struct sgm41542s_device *sgm = dev_get_drvdata(dev);
	unsigned long val;
	int ret;

	if (kstrtoul(buf, 10, &val))
		return -EINVAL;

	ret = sgm41542s_set_ship_mode(sgm, val);
	if (ret) {
		dev_err(sgm->dev, "set ship mode error!\n");
		return ret;
	}

	return count;
}

#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
static void sgm41542s_update_usb_wakelock(struct sgm41542s_device *sgm,
					  bool online);

static ssize_t usb_wakelock_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);

	return sysfs_emit(buf, "%d\n", sgm->usb_wakelock_enabled ? 1 : 0);
}

static ssize_t usb_wakelock_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);
	int val, ret;

	ret = kstrtoint(buf, 10, &val);
	if (ret)
		return ret;
	if (val != 0 && val != 1)
		return -EINVAL;

	sgm->usb_wakelock_enabled = !!val;
	sgm41542s_update_usb_wakelock(sgm, sgm->state.vbus_gd);
	SGM_INFO("usb wakelock enabled:%d\n", sgm->usb_wakelock_enabled);

	return count;
}

static DEVICE_ATTR_RW(usb_wakelock);
#endif //SGM_USB_WAKELOCK

#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
static ssize_t rtc_wakeup_show(struct device *dev,
				 struct device_attribute *attr, char *buf)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);

	return sysfs_emit(buf, "%d\n", sgm->rtc_wakeup_enabled ? 1 : 0);
}

static ssize_t rtc_wakeup_store(struct device *dev,
				  struct device_attribute *attr,
				  const char *buf, size_t count)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);
	int val, ret;

	ret = kstrtoint(buf, 10, &val);
	if (ret)
		return ret;
	if (val != 0 && val != 1)
		return -EINVAL;

	sgm->rtc_wakeup_enabled = !!val;
	SGM_INFO("rtc_wakeup enabled:%d\n", sgm->rtc_wakeup_enabled);

	return count;
}

static DEVICE_ATTR_RW(rtc_wakeup);
#endif //SGM_RTC_WAKEUP

static ssize_t recharge_voltage_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);

	return sysfs_emit(buf, "%d\n", sgm->init_data.vrecharge);
}

static ssize_t recharge_voltage_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	struct power_supply *psy = dev_get_drvdata(dev);
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);
	u32 val;
	int i, ret;
	bool valid = false;

	ret = kstrtouint(buf, 10, &val);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(RECHRG_STABLE); i++) {
		if (val == RECHRG_STABLE[i]) {
			valid = true;
			break;
		}
	}
	if (!valid)
		return -EINVAL;

	ret = sgm41542s_set_recharge_volt(sgm, val);
	if (ret)
		return ret;

	sgm->init_data.vrecharge = val;

	return count;
}

static DEVICE_ATTR_RW(registers);
static DEVICE_ATTR_RW(sgmtest);
static DEVICE_ATTR_RW(otgen);
static DEVICE_ATTR_RW(ship_mode);
static DEVICE_ATTR_RW(recharge_voltage);

static void sgm41542s_create_device_node(struct device *dev)
{
	device_create_file(dev, &dev_attr_registers);
	device_create_file(dev, &dev_attr_sgmtest);
	device_create_file(dev, &dev_attr_otgen);
	device_create_file(dev, &dev_attr_ship_mode);
}

/********************create device nodes end*************************************************/

//static struct power_supply_desc sgm41542s_power_supply_desc;

__maybe_unused
static enum power_supply_type sgm41542s_usb_type_to_type(enum power_supply_usb_type usb_type)
{
	switch (usb_type) {
	case POWER_SUPPLY_USB_TYPE_SDP:
		return POWER_SUPPLY_TYPE_USB;
	case POWER_SUPPLY_USB_TYPE_CDP:
		return POWER_SUPPLY_TYPE_USB_CDP;
	case POWER_SUPPLY_USB_TYPE_DCP:
		return POWER_SUPPLY_TYPE_USB_DCP;
	default:
		return POWER_SUPPLY_TYPE_UNKNOWN;
	}
}

static void get_charger_type(struct sgm41542s_device *sgm)
{
	bool pd_valid;
	int curr_in_limit = 0;
	u32 base_ilim;

	mutex_lock(&sgm->lock);
	base_ilim = sgm->init_data.ilim;
	mutex_unlock(&sgm->lock);

	switch (sgm->state.vbus_type) {
	case SGM41542S_USB_SDP:
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_SDP;
		curr_in_limit = SGM41542S_USB_SDP_IBUS_uA;
		break;

	case SGM41542S_USB_CDP:
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_CDP;
		curr_in_limit = SGM41542S_USB_CDP_IBUS_uA;
		break;

	case SGM41542S_USB_DCP:
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_DCP;
		//curr_in_limit = SGM41542S_USB_DCP_IBUS_uA;
		curr_in_limit = base_ilim;
		break;

	case SGM41542S_UNKNOWN:
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_DCP;
		curr_in_limit = base_ilim;
		if (sgm->force_detect_count < 2) { // retry detect
			SGM_INFO("unknown type, force detect again\n");
			// start force dpdm after 100ms
			schedule_delayed_work(&sgm->force_detect_work, msecs_to_jiffies(100));
		}
		break;

	case SGM41542S_NON_STANDARD:
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_DCP;
		curr_in_limit = SGM41542S_NON_STANDARD_IBUS_uA;
		break;

	case SGM41542S_OTG_MODE:
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		curr_in_limit = 0;
		break;

	default: //NOT_INPUT, reserved
		sgm->usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		curr_in_limit = base_ilim;
		break;
	}

	mutex_lock(&sgm->lock);
	/* never exceed the user configured base input current limit */
	curr_in_limit = min_t(int, curr_in_limit, sgm->init_data.ilim);
	pd_valid = sgm->pd_ibus_valid;
	if (pd_valid)
		curr_in_limit = sgm->pd_ibus;
	sgm41542s_set_input_curr_lim(sgm, curr_in_limit);
	mutex_unlock(&sgm->lock);
	/* apply charge current based on base current + thermal limit */
	sgm41542s_thermal_apply(sgm);

	SGM_INFO("Update(vbus_type):%s, [pd_ibus_valid]:%d, curr_in_limit=%d\n",
		sgm41542s_chrg_types[sgm->state.vbus_type >> SGM41542S_VBUS_STAT_SHIFT],
		pd_valid, curr_in_limit);

	/* sysfs/uevent "type" reads desc->type, update it to match detection */
	//sgm41542s_power_supply_desc.type = sgm41542s_usb_type_to_type(sgm->usb_type);
}

static int sgm41542s_get_chrg_stat_1(struct sgm41542s_device *sgm,
			      struct sgm41542s_state *state)
{
	int ret;
	int chrg_stat_1;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_STAT_1, &chrg_stat_1);
	if (ret) {
		pr_err(SGM_LOG "read SGM41542S_CHRG_STAT_1 fail\n");
		return ret;
	}

	state->stat_1 = chrg_stat_1;
	state->vbus_type = (chrg_stat_1 & SGM41542S_VBUS_STAT_MASK);
	state->chrg_stat = (chrg_stat_1 & SGM41542S_CHG_STAT_MASK);
	state->pg_stat = !!(chrg_stat_1 & SGM41542S_PG_STAT);
	state->therm_stat = !!(chrg_stat_1 & SGM41542S_THERM_STAT);
	state->vsys_stat = !!(chrg_stat_1 & SGM41542S_VSYS_STAT);
	//if (state->chrg_stat == SGM41542S_TERM_CHRG)
	//	sgm->charge_done = true;
	//else
	//	sgm->charge_done = false;

	SGM_INFO("1 read STAT_1, stat_1:%x vbus_type:%s chrg_:%s pg_stat:%d therm_:%d vsys_:%d\n",
		state->stat_1,
		sgm41542s_chrg_types[state->vbus_type >> SGM41542S_VBUS_STAT_SHIFT],
		sgm41542s_chrg_stat[state->chrg_stat >> SGM41542S_CHG_STAT_SHIFT],
		state->pg_stat, state->therm_stat, state->vsys_stat);

	return ret;
}

static int sgm41542s_check_fault_status(struct sgm41542s_device *sgm,
			      struct sgm41542s_state *state)
{
	int ret;
	int fault;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_FAULT, &fault);
	if (ret) {
		pr_err(SGM_LOG "read SGM41542S_CHRG_FAULT fail\n");
		return ret;
	}

	state->fault_status = fault;
	state->wdt_fault = !!(fault & SGM41542S_WDT_FAULT_MASK);
	state->boost_fault = !!(fault & SGM41542S_BOOST_FAULT_MASK);
	state->bat_fault = !!(fault & SGM41542S_BAT_FAULT_MASK);
	state->chrg_fault = (fault & SGM41542S_CHRG_FAULT_MASK) >> SGM41542S_CHRG_FAULT_SHIFT;
	state->ntc_fault = (fault & SGM41542S_TEMP_MASK) >> SGM41542S_TEMP_SHIFT;

	SGM_INFO("2 read FAULT, status:%x wdt:%x boost:%x bat:%x chrg:%s ntc:%s\n",
		state->fault_status, state->wdt_fault, state->boost_fault,
		state->bat_fault, sgm41542s_chrg_fault[state->chrg_fault],
		sgm41542s_ntc_fault[state->ntc_fault]);

	return ret;
}

static int sgm41542s_get_chrg_stat_2(struct sgm41542s_device *sgm,
			      struct sgm41542s_state *state)
{
	int ret;
	int chrg_stat_2;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_STAT_2, &chrg_stat_2);
	if (ret) {
		pr_err(SGM_LOG "read SGM41542S_CHRG_STAT_2 fail\n");
		return ret;
	}

	state->stat_2 = chrg_stat_2;
	state->vbus_gd = !!(chrg_stat_2 & SGM41542S_VBUS_GD);
	state->vindpm_stat = !!(chrg_stat_2 & SGM41542S_VINDPM_STAT);
	state->iindpm_stat = !!(chrg_stat_2 & SGM41542S_IINDPM_STAT);
	state->cv_stat = !!(chrg_stat_2 & SGM41542S_CV_STAT);
	state->topoff_active = !!(chrg_stat_2 & SGM41542S_TOPOFF_ACTIVE);
	state->acov_stat = !!(chrg_stat_2 & SGM41542S_ACOV_STAT);
	state->vindpm_int_mask = !!(chrg_stat_2 & SGM41542S_VINDPM_INT_MASK);
	state->iindpm_int_mask = !!(chrg_stat_2 & SGM41542S_IINDPM_INT_MASK);

	SGM_INFO("3 read STAT_2:%x gd:%x vin:%x iin:%x cv:%x topoff:%x acov:%x vin:%x iin:%x\n",
		state->stat_2, state->vbus_gd, state->vindpm_stat,
		state->iindpm_stat, state->cv_stat, state->topoff_active, state->acov_stat,
		state->vindpm_int_mask, state->iindpm_int_mask);

	return ret;
}

static int sgm41542s_get_adc_data_all(struct sgm41542s_device *sgm,
			      struct sgm41542s_state *state)
{
	int ret = 0;
	int k;

	for (k = 0; k < ADC_MAX_NUM; k++) {
		ret = sgm41542s_get_adc_data(sgm, k, &state->adc[k]);
		if (ret)
			return ret;
	}

	SGM_INFO("4 read ADC_, VBUS:%d IBUS:%d VSYS:%d VBAT:%d IBAT:%d TS:%d\n",
		state->adc[ADC_VBUS], state->adc[ADC_IBUS], state->adc[ADC_VSYS],
		state->adc[ADC_VBAT], state->adc[ADC_IBAT], state->adc[ADC_TS]);

	return ret;
}

static int sgm41542s_get_state_all(struct sgm41542s_device *sgm,
			      struct sgm41542s_state *state)
{
	int ret = 0;

	ret = sgm41542s_get_chrg_stat_1(sgm, state);
	if (ret) {
		pr_err(SGM_LOG "read sgm41542s_get_chrg_stat_1 fail\n");
		return ret;
	}

	ret = sgm41542s_check_fault_status(sgm, state);
	if (ret) {
		pr_err(SGM_LOG "read sgm41542s_check_fault_status fail\n");
		return ret;
	}

	ret = sgm41542s_get_chrg_stat_2(sgm, state);
	if (ret) {
		pr_err(SGM_LOG "read sgm41542s_get_chrg_stat_2 fail\n");
		return ret;
	}

	ret = sgm41542s_get_adc_data_all(sgm, state);
	if (ret) {
		pr_err(SGM_LOG "read sgm41542s_get_adc_data_all fail\n");
		return ret;
	}

	return 0;
}

/********************power supply start*************************************************/

static int sgm41542s_property_is_writeable(struct power_supply *psy,
					  enum power_supply_property prop)
{
	switch (prop) {
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
	case POWER_SUPPLY_PROP_VOLTAGE_MIN: //same as INPUT_VOLTAGE_LIMIT
	case POWER_SUPPLY_PROP_CURRENT_MAX: //same as INPUT_CURRENT_LIMIT
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT: //same as MAX
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
	case POWER_SUPPLY_PROP_STATUS:
		return true;
	default:
		return false;
	}
}

static int sgm41542s_charger_set_property(struct power_supply *psy,
					 enum power_supply_property prop,
					 const union power_supply_propval *val)
{
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);
	int ret = -EINVAL;

	switch (prop) {
	case POWER_SUPPLY_PROP_STATUS:
		if (val->intval) {
			ret = sgm41542s_enable_charger(sgm);
			sgm41542s_set_watchdog_timer(sgm, SGM41542S_WDT_TIMER_40S);
		} else {
			sgm41542s_set_watchdog_timer(sgm, 0);
			ret = sgm41542s_disable_charger(sgm);
		}
		break;
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
	case POWER_SUPPLY_PROP_VOLTAGE_MIN: {
		u32 vlim;

		if (val->intval < 0)
			return -EINVAL;
		vlim = (u32)val->intval;
		if (vlim < SGM41542S_VINDPM_V_MIN_uV ||
		    vlim > SGM41542S_VINDPM_V_MAX_uV)
			return -EINVAL;

		/* apply and cache base voltage limit atomically */
		mutex_lock(&sgm->lock);
		ret = sgm41542s_set_input_volt_lim(sgm, vlim);
		if (!ret)
			sgm->init_data.vlim = vlim;
		mutex_unlock(&sgm->lock);
		break;
	}
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
	case POWER_SUPPLY_PROP_CURRENT_MAX: {
		u32 ilim;

		if (val->intval < 0)
			return -EINVAL;
		ilim = clamp_t(u32, (u32)val->intval,
			       SGM41542S_IINDPM_I_MIN_uA,
			       SGM41542S_IINDPM_I_MAX_uA);

		/* apply and cache base current limit atomically */
		mutex_lock(&sgm->lock);
		ret = sgm41542s_set_input_curr_lim(sgm, ilim);
		if (!ret)
			sgm->init_data.ilim = ilim;
		mutex_unlock(&sgm->lock);
		break;
	}
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT: {
		u32 ichrg;

		if (val->intval < 0)
			return -EINVAL;

		ichrg = (u32)val->intval;
		if (ichrg > SGM41542S_ICHRG_I_MAX_uA)
			ichrg = SGM41542S_ICHRG_I_MAX_uA;

		/* keep it as the base current for later thermal limiting */
		mutex_lock(&sgm->lock);
		sgm->init_data.ichrg = ichrg;
		mutex_unlock(&sgm->lock);

		ret = sgm41542s_thermal_apply(sgm);
		break;
	}
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		ret = sgm41542s_set_chrg_volt(sgm, (u32)val->intval);
		break;
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		ret = sgm41542s_set_term_curr(sgm, val->intval);
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
		if (val->intval < 0 || val->intval > 100)
			return -EINVAL;
		sgm->init_data.chg_start_threshold = val->intval;
		ret = 0;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		if (val->intval < 0 || val->intval > 100)
			return -EINVAL;
		sgm->init_data.chg_end_threshold = val->intval;
		ret = 0;
		break;
	default:
		return -EINVAL;
	}

	return ret;
}

static int sgm41542s_charger_get_property(struct power_supply *psy,
					 enum power_supply_property psp,
					 union power_supply_propval *val)
{
	struct sgm41542s_device *sgm = power_supply_get_drvdata(psy);
	int ret = 0;
	u32 value = 0;

	switch (psp) {
	case POWER_SUPPLY_PROP_STATUS:
		if (sgm->state.vbus_type == SGM41542S_NOT_INPUT ||
		    sgm->state.vbus_type == SGM41542S_OTG_MODE)
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;	//only battery
		else if (sgm->state.chrg_stat == SGM41542S_NOT_CHARGING)
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;	//only vbus(no bat)
		else if (sgm->state.chrg_stat == SGM41542S_TERM_CHRG)	//other: bat+vbus
			val->intval = POWER_SUPPLY_STATUS_FULL;
		else
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		switch (sgm->state.chrg_stat) {
		case SGM41542S_PRECHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
			break;
		case SGM41542S_FAST_CHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_FAST;
			break;
		case SGM41542S_TERM_CHRG:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_TRICKLE;
			break;
		case SGM41542S_NOT_CHARGING:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_NONE;
			break;
		default:
			val->intval = POWER_SUPPLY_CHARGE_TYPE_UNKNOWN;
		}
		break;

	case POWER_SUPPLY_PROP_MANUFACTURER:
		val->strval = SGM41542S_MANUFACTURER;
		break;

	case POWER_SUPPLY_PROP_MODEL_NAME:
		val->strval = s_chg_vendor[sgm->device_id].name;
		break;

	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = sgm->state.pg_stat;
		break;

	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = sgm->state.vbus_gd;
		break;

	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = sgm->usb_type;
		break;

	case POWER_SUPPLY_PROP_HEALTH:
		if (sgm->state.boost_fault) {
			val->intval = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
		} else {
			switch (sgm->state.ntc_fault) {
			case SGM41542S_NORMAL:
				val->intval = POWER_SUPPLY_HEALTH_GOOD;
				break;
			case SGM41542S_TS_WARM:
				val->intval = POWER_SUPPLY_HEALTH_WARM;
				break;
			case SGM41542S_TS_COOL:
				val->intval = POWER_SUPPLY_HEALTH_COOL;
				break;
			case SGM41542S_TS_COLD:
				val->intval = POWER_SUPPLY_HEALTH_COLD;
				break;
			case SGM41542S_TS_HOT:
				val->intval = POWER_SUPPLY_HEALTH_OVERHEAT;
				break;
			default:
				val->intval = POWER_SUPPLY_HEALTH_UNKNOWN;
				break;
			}
		}
		break;

	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		ret = sgm41542s_get_chrg_volt(sgm, &value);
		if (ret < 0)
			return ret;
		val->intval = value; //hw data, maybe wdt reset
		//val->intval = sgm->init_data.vchrg; //sw data
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		ret = sgm41542s_get_chrg_curr(sgm, &value);
		if (ret < 0)
			return ret;
		val->intval = value;
		//val->intval = sgm->init_data.ichrg;
		break;
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
	case POWER_SUPPLY_PROP_VOLTAGE_MIN:
		ret = sgm41542s_get_input_volt_lim(sgm, &value);
		if (ret < 0)
			return ret;
		val->intval = value;
		//val->intval = sgm->init_data.vlim;
		break;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		ret = sgm41542s_get_input_curr_lim(sgm, &value);
		if (ret < 0)
			return ret;
		val->intval = value;
		//val->intval = sgm->init_data.ilim;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		ret = sgm41542s_get_term_curr(sgm, &value);
		if (ret < 0)
			return ret;
		val->intval = value;
		//val->intval = sgm->init_data.iterm;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD:
		val->intval = sgm->init_data.chg_start_threshold;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD:
		val->intval = sgm->init_data.chg_end_threshold;
		break;

	//for test adc, use vreg without adc
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = sgm->state.adc[ADC_VBUS];
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = sgm->state.adc[ADC_IBUS];
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = sgm->state.adc[ADC_TS];
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_AVG:
		val->intval = sgm->state.adc[ADC_VBAT];
		break;
	case POWER_SUPPLY_PROP_CURRENT_AVG:
		val->intval = sgm->state.adc[ADC_IBAT];
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_OCV:
		val->intval = sgm->state.adc[ADC_VSYS];
		break;

	default:
		return -EINVAL;
	}

	return 0;
}

static enum power_supply_property sgm41542s_power_supply_props[] = {
	POWER_SUPPLY_PROP_MANUFACTURER,
	POWER_SUPPLY_PROP_MODEL_NAME,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_VOLTAGE_MIN,//same as INPUT_VOLTAGE_LIMIT
	POWER_SUPPLY_PROP_CURRENT_MAX,//same as INPUT_CURRENT_LIMIT
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT_MAX,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,//same as MAX
	POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_START_THRESHOLD,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_END_THRESHOLD,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,//ADC_VBUS
	POWER_SUPPLY_PROP_CURRENT_NOW,//ADC_IBUS
	//POWER_SUPPLY_PROP_TEMP,//ADC_TS(is uV)
	POWER_SUPPLY_PROP_VOLTAGE_AVG,//ADC_VBAT
	POWER_SUPPLY_PROP_CURRENT_AVG,//ADC_IBAT
	POWER_SUPPLY_PROP_VOLTAGE_OCV,//ADC_VSYS
	POWER_SUPPLY_PROP_PRESENT
};

static char *sgm41542s_charger_supplied_to[] = {
	"battery",
};

static struct power_supply_desc sgm41542s_power_supply_desc = {
	.name = "charger",
	.type = POWER_SUPPLY_TYPE_MAINS,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_SDP) |
		BIT(POWER_SUPPLY_USB_TYPE_CDP) |
		BIT(POWER_SUPPLY_USB_TYPE_DCP) |
		BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN),
	.properties = sgm41542s_power_supply_props,
	.num_properties = ARRAY_SIZE(sgm41542s_power_supply_props),
	.get_property = sgm41542s_charger_get_property,
	.set_property = sgm41542s_charger_set_property,
	.property_is_writeable = sgm41542s_property_is_writeable,
	/* keep the OF thermal zone registered below, avoid a duplicate one */
	.no_thermal = true,
};

static int sgm41542s_power_supply_init(struct sgm41542s_device *sgm,
				      struct device *dev)
{
	struct power_supply_config psy_cfg = { .drv_data = sgm,
					       .of_node = dev->of_node,};

	psy_cfg.supplied_to = sgm41542s_charger_supplied_to;
	psy_cfg.num_supplicants = ARRAY_SIZE(sgm41542s_charger_supplied_to);
	psy_cfg.of_node = dev->of_node;
	sgm->charger = power_supply_register(sgm->dev,
						  &sgm41542s_power_supply_desc,
						  &psy_cfg);
	if (IS_ERR(sgm->charger)) {
		pr_err(SGM_LOG "%s %ld\n", __func__, PTR_ERR(sgm->charger));
		return -EINVAL;
	}
	return 0;
}

static int sgm41542s_psy_notifier_call(struct notifier_block *nb,
				       unsigned long event, void *data)
{
	struct sgm41542s_device *sgm = container_of(nb, struct sgm41542s_device, psy_nb);
	struct power_supply *psy = data;
	union power_supply_propval val;
	u32 pd_ibus = 0, pd_vbus = 0, vlim = 0;
	bool ibus_valid = false, vbus_valid = false;
	int ret;

	if (event != PSY_EVENT_PROP_CHANGED || !psy || !psy->desc) {
		SGM_INFO("[notify] event:%lu! psy! desc! error, Notify done.\n", event);
		return NOTIFY_OK;
	}
	if (strcmp(psy->desc->name, sgm->usb_psy_name)) {//only deal with usb_psy_name changed
		SGM_INFO("[notify] from:%s! do nothing, Notify done.\n", psy->desc->name);
		return NOTIFY_OK;
	}
	ret = power_supply_get_property(psy, POWER_SUPPLY_PROP_ONLINE, &val);
	if (!ret && !val.intval) {
		/* restore base VINDPM/IINDPM atomically vs sysfs/monitor */
		mutex_lock(&sgm->lock);
		sgm->pd_ibus_valid = false;
		sgm->pd_vbus_valid = false;
		sgm41542s_set_input_volt_lim(sgm, sgm->init_data.vlim);
		sgm41542s_set_input_curr_lim(sgm, sgm->init_data.ilim);
		mutex_unlock(&sgm->lock);

		/* back to non-PD base charge current, keep thermal limit */
		sgm41542s_thermal_apply(sgm);
		SGM_INFO("[notify][pd] psy offline, restore default ibus/vbus. Notify done.\n");
		return NOTIFY_OK;
	}

	ret = power_supply_get_property(psy, POWER_SUPPLY_PROP_VOLTAGE_NOW, &val);
	if (!ret && val.intval > 0) {
		pd_vbus = val.intval;
		vbus_valid = true;
		if (pd_vbus > 1000000)
			vlim = pd_vbus - 1000000; //min vbus: vbus drop max 1V
	}

	ret = power_supply_get_property(psy, POWER_SUPPLY_PROP_CURRENT_MAX, &val);
	if (!ret && val.intval > 0) {
		pd_ibus = val.intval;
		ibus_valid = true;
	}

	/* apply PD VINDPM/IINDPM and flags atomically vs sysfs/monitor */
	mutex_lock(&sgm->lock);
	if (vbus_valid) {
		if (vlim >= SGM41542S_VINDPM_V_MIN_uV)
			sgm41542s_set_input_volt_lim(sgm, vlim);
		sgm->pd_vbus = pd_vbus;
		sgm->pd_vbus_valid = true;
	} else {
		sgm->pd_vbus_valid = false;
	}
	if (ibus_valid) {
		sgm41542s_set_input_curr_lim(sgm, pd_ibus);
		sgm->pd_ibus = pd_ibus;
		sgm->pd_ibus_valid = true;
	} else {
		sgm->pd_ibus_valid = false;
	}
	mutex_unlock(&sgm->lock);

	/* PD base current + thermal limit */
	sgm41542s_thermal_apply(sgm);

	SGM_INFO("[notify][pd] set ibus:%u uA vbus:%u uV. Notify done.\n", pd_ibus, pd_vbus);

	return NOTIFY_OK;
}

/********************power supply end*************************************************/

static int sgm41542s_dump_register(struct sgm41542s_device *sgm)
{
	unsigned char i = 0;
	unsigned int ret = 0;
	unsigned int sgm41542s_reg[SGM41542S_DPDM_CTRL_2 + 1] = { 0 };

	SGM_INFO("[sgm41542s dump_register]:\n");
	for (i = 0; i < SGM41542S_DPDM_CTRL_2; i += 4) {
		ret = sgm41542xx_read_reg(sgm, i, &sgm41542s_reg[i]);
		ret = sgm41542xx_read_reg(sgm, i + 1, &sgm41542s_reg[i + 1]);
		ret = sgm41542xx_read_reg(sgm, i + 2, &sgm41542s_reg[i + 2]);
		ret = sgm41542xx_read_reg(sgm, i + 3, &sgm41542s_reg[i + 3]);
		if (ret != 0) {
			pr_err(SGM_LOG "[sgm41542s] i2c transfor error\n");
			return 1;
		}
		SGM_INFO(" [0x%02x]=0x%02x [0x%02x]=0x%02x [0x%02x]=0x%02x [0x%02x]=0x%02x",
			i, sgm41542s_reg[i],
			i + 1, sgm41542s_reg[i + 1],
			i + 2, sgm41542s_reg[i + 2],
			i + 3, sgm41542s_reg[i + 3]);
	}
	// read the last one reg SGM41542S_DPDM_CTRL_2
	ret = sgm41542xx_read_reg(sgm, SGM41542S_DPDM_CTRL_2,
				 &sgm41542s_reg[SGM41542S_DPDM_CTRL_2]);
	if (ret != 0) {
		pr_err(SGM_LOG "[sgm41542s] i2c transfor error\n");
		return 1;
	}
	SGM_INFO(" [0x%02x]=0x%02x\n", SGM41542S_DPDM_CTRL_2, sgm41542s_reg[SGM41542S_DPDM_CTRL_2]);

	return 0;
}

/********************charge status led start*************************************************/

static int sgm41542s_led_init(struct sgm41542s_device *sgm)
{
	sgm->led_r = devm_gpiod_get_optional(sgm->dev, "led-red", GPIOD_OUT_LOW);
	if (IS_ERR(sgm->led_r)) {
		dev_err(sgm->dev, SGM_LOG "failed to get led-red gpio\n");
		return PTR_ERR(sgm->led_r);
	}

	sgm->led_g = devm_gpiod_get_optional(sgm->dev, "led-green", GPIOD_OUT_LOW);
	if (IS_ERR(sgm->led_g)) {
		dev_err(sgm->dev, SGM_LOG "failed to get led-green gpio\n");
		return PTR_ERR(sgm->led_g);
	}

	sgm->led_b = devm_gpiod_get_optional(sgm->dev, "led-blue", GPIOD_OUT_LOW);
	if (IS_ERR(sgm->led_b)) {
		dev_err(sgm->dev, SGM_LOG "failed to get led-blue gpio\n");
		return PTR_ERR(sgm->led_b);
	}

	gpiod_set_value(sgm->led_r, 0);
	gpiod_set_value(sgm->led_g, 0);
	gpiod_set_value(sgm->led_b, 0);

	return 0;
}

static void sgm41542s_update_led(struct sgm41542s_device *sgm,
				 struct sgm41542s_state *state)
{
	bool charging = false;
	bool full = false;

	if (state->vbus_gd) {
		if (state->chrg_stat == SGM41542S_PRECHRG ||
		    state->chrg_stat == SGM41542S_FAST_CHRG)
			charging = true;
		else if (state->chrg_stat == SGM41542S_TERM_CHRG)
			full = true;
	}

	if (charging) {
		gpiod_set_value(sgm->led_r, charging);
		gpiod_set_value(sgm->led_g, 0);
		gpiod_set_value(sgm->led_b, 0);
	} else if (full) {
		gpiod_set_value(sgm->led_r, 0);
		gpiod_set_value(sgm->led_g, full);
		gpiod_set_value(sgm->led_b, 0);
	} else {
		gpiod_set_value(sgm->led_r, 0);
		gpiod_set_value(sgm->led_g, 0);
		gpiod_set_value(sgm->led_b, 0);
	}
}

/********************charge status led end*************************************************/

/********************usb wakeup source start*************************************************/
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
static void sgm41542s_update_usb_wakelock(struct sgm41542s_device *sgm, bool online)
{
	bool want = online && sgm->usb_wakelock_enabled;

	if (want == sgm->usb_online)
		return;

	sgm->usb_online = want;
	if (want) {
		__pm_stay_awake(sgm->usb_wakelock);
		SGM_INFO("usb inserted, hold wakelock\n");
	} else {
		__pm_relax(sgm->usb_wakelock);
		SGM_INFO("usb removed, release wakelock\n");
	}
}
#endif
/********************usb wakeup source end*************************************************/

/********************otg boost enable start*************************************************/

static int sgm41542s_otg_boost_init(struct sgm41542s_device *sgm)
{
	sgm->otg_boost_en = devm_gpiod_get_optional(sgm->dev, "otg-boost-en",
						    GPIOD_OUT_HIGH);
	if (IS_ERR(sgm->otg_boost_en)) {
		dev_err(sgm->dev, SGM_LOG "[otg] failed to get otg-boost-en gpio\n");
		return PTR_ERR(sgm->otg_boost_en);
	}

	if (sgm->otg_boost_en) {
		gpiod_set_value(sgm->otg_boost_en, 1);
		SGM_INFO("[otg] boost enable gpio init high\n");
	}

	return 0;
}

/********************otg boost enable end*************************************************/

/********************work functions start*************************************************/

static void feed_watchdog_work_func(struct work_struct *work)
{
	struct sgm41542s_device *sgm = container_of(work, struct sgm41542s_device,
				       feed_watchdog_work.work);

	SGM_INFO("run [feed_watchdog_work func]\n");

	sgm41542s_watchdog_timer_feed(sgm);

	if (sgm->watchdog_enable)
		queue_delayed_work(sgm->sgm_monitor_wq,
				   &sgm->feed_watchdog_work,
				   msecs_to_jiffies(1000 * 5));
}

static void chg_type_hvdcp_work_func(struct work_struct *work)
{
	struct sgm41542s_device *sgm = container_of(work, struct sgm41542s_device,
							hvdcp_work.work);
	int ret;
	u32 reg_val;

	SGM_INFO("run [chg_type_hvdcp_work func]\n");

	ret = sgm41542xx_read_reg(sgm, 0x01, &reg_val);
	if (ret)
		return;
	SGM_INFO("HVDCP test:%x\n", reg_val);
	schedule_delayed_work(&sgm->hvdcp_work, msecs_to_jiffies(5000));
}

static bool sgm41542s_battery_present(struct sgm41542s_device *sgm)
{
	union power_supply_propval val = { 0 };
	int vbat = 0, ret;

	if (!sgm->battery)
		sgm->battery = power_supply_get_by_name("battery");

	if (sgm->battery) {
		ret = power_supply_get_property(sgm->battery,
						POWER_SUPPLY_PROP_PRESENT, &val);
		if (!ret)
			return !!val.intval;
	}

	ret = sgm41542s_get_adc_data(sgm, ADC_VBAT, &vbat);
	if (ret)
		return sgm->no_battery;

	return vbat >= SGM_NO_BATTERY_VBAT_uV;
}

static bool sgm41542s_charge_threshold_allowed(struct sgm41542s_device *sgm)
{
	union power_supply_propval val = { 0 };
	int cap, start, end, ret;

	start = sgm->init_data.chg_start_threshold;
	end = sgm->init_data.chg_end_threshold;

	if (start >= end || end > 100)
		return true;

	if (!sgm->battery)
		sgm->battery = power_supply_get_by_name("battery");
	if (!sgm->battery)
		return !sgm->charge_threshold_stop; // keep last hysteresis state on read failure;

	ret = power_supply_get_property(sgm->battery,
					POWER_SUPPLY_PROP_CAPACITY, &val);
	if (ret)
		return !sgm->charge_threshold_stop; // keep last hysteresis state on read failure;

	mutex_lock(&sgm->lock);
	cap = val.intval;
	if (cap > end)
		sgm->charge_threshold_stop = true;
	else if (cap < start)
		sgm->charge_threshold_stop = false;
	mutex_unlock(&sgm->lock);

	return !sgm->charge_threshold_stop;
}

static void charger_monitor_work_func(struct work_struct *work)
{
	struct sgm41542s_state state = { 0 };
	struct sgm41542s_device *sgm = container_of(work, struct sgm41542s_device,
				       charger_monitor_work.work);
	int ret, ret2, otg_en;

	__pm_stay_awake(sgm->charger_monitor_wakelock);

	SGM_INFO("run [charger_monitor_work func]\n");

	mutex_lock(&sgm->lock);
	ret = sgm41542s_get_chrg_stat_1(sgm, &state);//only usb pg_stat update
	if (!ret)
		sgm->state.pg_stat = state.pg_stat;
	ret2 = sgm41542s_get_chrg_stat_2(sgm, &state);//only usb vbus_gd update
	if (!ret2)
		sgm->state.vbus_gd = state.vbus_gd;
	mutex_unlock(&sgm->lock);

	/* a transient i2c error must not stop charging or report a fake state */
	if (ret || ret2) {
		dev_err_ratelimited(sgm->dev, SGM_LOG
			"M:read charger status failed(%d,%d), skip this round\n",
			ret, ret2);
		goto reschedule;
	}

	sgm->no_battery = !sgm41542s_battery_present(sgm);
	if (sgm->no_battery) {
		SGM_INFO("M:no battery, disable charge\n");
		sgm41542s_disable_charger(sgm);
		goto OUT;
	}

	if (!sgm->state.vbus_gd && !sgm->state.pg_stat) {
		/* str or poweroff and plug in usb need can charge default */
		//sgm41542s_disable_charger(sgm);
		SGM_INFO("M:Vbus not good attached and not pg, no disable charge\n");
		goto OUT;
	} else {
		otg_en = sgm41542s_get_otg_enable(sgm);
		if (otg_en < 0) {
			SGM_INFO("M:read OTG state failed(%d), skip charge control\n", otg_en);
		} else if (otg_en) {
			/* source/OTG role: keep the boost alive, do not charge */
			SGM_INFO("M:OTG enabled, skip charge control\n");
		} else if (sgm41542s_charge_threshold_allowed(sgm)) {
			//This bit(OTG_CONFIG) has priority over charge enable in the CHG_CONFIG.
			//sgm41542s_set_otg_enable(sgm, 0);
			sgm41542s_enable_charger(sgm);
		} else {
			sgm41542s_disable_charger(sgm);
			SGM_INFO("M:charge threshold control no allow, disable charge\n");
		}
	}

	if (!state.vbus_gd)
		SGM_INFO("M:Vbus not good attached\n");
	if (!state.pg_stat)
		SGM_INFO("M:Vbus not Power Good\n");

OUT:
	mutex_lock(&sgm->lock);
	ret = sgm41542s_get_state_all(sgm, &state);
	if (!ret)
		sgm->state = state;
	mutex_unlock(&sgm->lock);
	if (ret) {
		dev_err_ratelimited(sgm->dev, SGM_LOG
			"M:read full state failed(%d), skip update\n", ret);
		goto reschedule;
	}

	sgm41542s_update_led(sgm, &state);
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	sgm41542s_update_usb_wakelock(sgm, state.vbus_gd);
#endif
	get_charger_type(sgm);
	sgm41542s_thermal_low_temp_check(sgm);

	sgm41542s_dump_register(sgm);

	power_supply_changed(sgm->charger);//will update prop

reschedule:
	schedule_delayed_work(&sgm->charger_monitor_work, 20 * HZ);
	__pm_relax(sgm->charger_monitor_wakelock);
}

static irqreturn_t sgm41542s_irq_handler_thread(int irq, void *private)
{
	struct sgm41542s_device *sgm = private;
	unsigned long delay = msecs_to_jiffies(500);

	/*
	 * Hold the wakelock across the debounce delay so the delayed detect
	 * work actually runs instead of being deferred to the next resume.
	 * It is released at the end of charger_detect_work_func().
	 * Only take it when we actually queue the work, so a busy/running
	 * work (which already released its own wakeup) cannot leave the
	 * wakeup source stuck active.
	 */
	if (!work_busy(&sgm->charger_detect_work.work)) {
		if (sgm->charger_detect_wakelock &&
		    !sgm->charger_detect_wakelock->active)
			__pm_stay_awake(sgm->charger_detect_wakelock);
		SGM_INFO("[%s] to run charger_detect_work.HZ:%d,delay:%lu\n",
			 __func__, HZ, delay);
		schedule_delayed_work(&sgm->charger_detect_work, delay);
	} else {
		SGM_INFO("[%s] detect work is busy, skip\n", __func__);
	}

	return IRQ_HANDLED;
}

static void charger_detect_work_func(struct work_struct *work)
{
	bool prev_vbus_gd;
	int ret = 0, ret2, otg_en;
	struct sgm41542s_state state = { 0 };
	struct sgm41542s_device *sgm = container_of(work, struct sgm41542s_device,
				       charger_detect_work.work);

	SGM_INFO("run [charger_detect_work func]\n");

	if (!sgm) {
		pr_err(SGM_LOG "Cann't get sgm41542s_device\n");
		return;
	}

	if (sgm->charger_detect_wakelock &&
	    !sgm->charger_detect_wakelock->active)
		__pm_stay_awake(sgm->charger_detect_wakelock);

	prev_vbus_gd = sgm->state.vbus_gd;

	mutex_lock(&sgm->lock);
	ret = sgm41542s_get_chrg_stat_1(sgm, &state);//only usb pg_stat update
	if (!ret)
		sgm->state.pg_stat = state.pg_stat;
	ret2 = sgm41542s_get_chrg_stat_2(sgm, &state);//only usb vbus_gd update
	if (!ret2)
		sgm->state.vbus_gd = state.vbus_gd;
	mutex_unlock(&sgm->lock);

	/* a transient i2c error must not be treated as an unplug event */
	if (ret || ret2) {
		dev_err_ratelimited(sgm->dev, SGM_LOG
			"D:read charger status failed(%d,%d), skip this round\n",
			ret, ret2);
		goto out;
	}

	if (!prev_vbus_gd && sgm->state.vbus_gd) {
		SGM_INFO("adapter/usb inserted\n");
		sgm->force_detect_count = 0;
	} else if ((prev_vbus_gd && !sgm->state.vbus_gd)) {
		if (sgm->qc2_en) {
			ret = sgm41542s_charging_set_hvdcp20(sgm, QC_20_5000mV);
			if (ret < 0)
				pr_err(SGM_LOG "set qc to 5V failed while typec plug out!\n");
		}
		mutex_lock(&sgm->lock);
		sgm->pd_ibus_valid = false;
		sgm->pd_vbus_valid = false;
		mutex_unlock(&sgm->lock);
		sgm41542s_thermal_apply(sgm);
		sgm->force_detect_count = 0;
		SGM_INFO("adapter/usb removed\n");
	}

	sgm->no_battery = !sgm41542s_battery_present(sgm);
	otg_en = sgm41542s_get_otg_enable(sgm);
	if (!sgm->state.vbus_gd && !sgm->state.pg_stat) {
		/* str or poweroff and plug in usb need can charge default */
		//sgm41542s_disable_charger(sgm);
		SGM_INFO("D:Vbus not good attached and not pg, no disable charge\n");
	} else if (sgm->no_battery) {
		sgm41542s_disable_charger(sgm);
		SGM_INFO("D:no battery, disable charge\n");
	} else if (otg_en < 0) {
		SGM_INFO("D:read OTG state failed(%d), skip charge control\n", otg_en);
	} else if (otg_en) {
		/* source/OTG role: keep the boost alive, do not charge */
		SGM_INFO("D:OTG enabled, skip charge control\n");
	} else if (sgm41542s_charge_threshold_allowed(sgm)) {
		sgm41542s_enable_charger(sgm);
	} else {
		sgm41542s_disable_charger(sgm);
		SGM_INFO("D:charge threshold control no allow, disable charge.\n");
	}

	mutex_lock(&sgm->lock);
	ret = sgm41542s_get_state_all(sgm, &state);
	if (!ret)
		sgm->state = state;
	mutex_unlock(&sgm->lock);
	if (ret) {
		dev_err_ratelimited(sgm->dev, SGM_LOG
			"D:read full state failed(%d), skip update\n", ret);
		goto out;
	}

	sgm41542s_update_led(sgm, &state);
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	sgm41542s_update_usb_wakelock(sgm, state.vbus_gd);
#endif
	get_charger_type(sgm);

	power_supply_changed(sgm->charger);//will update prop

out:
	__pm_relax(sgm->charger_detect_wakelock);
}

static void force_detect_work_func(struct work_struct *work)
{
	int ret;
	struct sgm41542s_device *sgm = container_of(work, struct sgm41542s_device,
				       force_detect_work.work);

	SGM_INFO("run [force_detect_work func]\n");

	if (!sgm) {
		pr_err(SGM_LOG "Cann't get sgm41542s_device\n");
		return;
	}

	if (!sgm->state.vbus_gd) {
		pr_err(SGM_LOG "f:vbus not good\n");
		return;
	}
	ret = sgm41542s_force_dpdm(sgm);
	if (ret) {
		pr_err(SGM_LOG "force dpdm failed(%d)\n", ret);
		return;
	}

	sgm->force_detect_count++;

	//mdelay(500);

	if (sgm->force_detect_count >= 2) {
		SGM_INFO("stop the force_detect_work by timeout.\n");
		cancel_delayed_work(&sgm->force_detect_work);
	}
}

/********************work functions end*************************************************/

/********************parse dts and hw init start*************************************************/

static int sgm41542s_hw_init(struct sgm41542s_device *sgm)
{
	int chrg_stat, ret = 0;

	ret = sgm41542s_set_chrg_volt(sgm, sgm->init_data.vchrg);
	if (ret)
		goto err_out;
	ret = sgm41542s_set_recharge_volt(sgm, sgm->init_data.vrecharge);
	if (ret)
		goto err_out;
	ret = sgm41542s_set_input_volt_lim(sgm, sgm->init_data.vlim);
	if (ret)
		goto err_out;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_STAT_2, &chrg_stat);
	if (ret) {
		pr_err(SGM_LOG "read SGM41542S_CHRG_STAT fail\n");
		goto err_out;
	}

	ret = sgm41542s_set_input_curr_lim(sgm, sgm->init_data.ilim);
	if (ret)
		goto err_out;
	ret = sgm41542s_set_chrg_curr(sgm, sgm->init_data.ichrg);
	if (ret)
		goto err_out;

	ret = sgm41542s_set_prechrg_curr(sgm, sgm->init_data.iprechg);
	if (ret)
		goto err_out;
	ret = sgm41542s_set_term_curr(sgm, sgm->init_data.iterm);
	if (ret)
		goto err_out;

	ret = sgm41542s_set_watchdog_timer(sgm, 0);
	if (ret)
		goto err_out;

	if (sgm->device_id)//0x12[2] BC1.2 Enable (default)
		sgm41542s_bc12_auto_en(sgm, true);

	sgm41542s_adc_enable(sgm, true);

	/* keep charging disabled by default when booting without battery */
	msleep(50);
	sgm->no_battery = !sgm41542s_battery_present(sgm);
	if (sgm->no_battery) {
		sgm41542s_disable_charger(sgm);
		pr_info(SGM_LOG "no battery detected, disable charging\n");
	} else {
		sgm41542s_enable_charger(sgm);//same deal at uboot
	}
	ret = sgm41542s_set_vac_ovp(sgm);//default 14V(12v input)
	if (ret)
		goto err_out;

	sgm41542xx_update_bits(sgm,
			   SGM41542S_CHRG_STAT_2,
			   SGM41542S_IINDPM_INT_MASK | SGM41542S_VINDPM_INT_MASK,
			   SGM41542S_VINDPM_INT_MASK | SGM41542S_IINDPM_INT_MASK);

	pr_info(SGM_LOG	"%s:vlim:%dmV,ilim:%dmA,vchrg:%dmV,ichrg:%dmA,iprechg:%dmA,iterm:%dmA.\n",
		s_chg_vendor[sgm->device_id].name,
		sgm->init_data.vlim / 1000, sgm->init_data.ilim / 1000,
		sgm->init_data.vchrg / 1000, sgm->init_data.ichrg / 1000,
		sgm->init_data.iprechg / 1000, sgm->init_data.iterm / 1000);

	return 0;

err_out:
	pr_err(SGM_LOG "read SGM41542S_CHRG_reg fail%d\n", ret);
	return ret;
}

static int sgm41542s_parse_dt(struct sgm41542s_device *sgm)
{
	int ret;

	ret = device_property_read_string(sgm->dev, "usb-psy-name",
					  &sgm->usb_psy_name);
	if (ret)
		sgm->usb_psy_name = "tcpm-source-psy-0-004e";

	ret = device_property_read_u32(sgm->dev,
				       "input-voltage-limit-microvolt",
				       &sgm->init_data.vlim);
	if (ret)
		sgm->init_data.vlim = SGM41542S_VINDPM_DEF_uV;
	if (sgm->init_data.vlim > SGM41542S_VINDPM_V_MAX_uV ||
	    sgm->init_data.vlim < SGM41542S_VINDPM_V_MIN_uV)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "input-current-limit-microampere",
				       &sgm->init_data.ilim);
	if (ret)
		sgm->init_data.ilim = SGM41542S_IINDPM_DEF_uA;
	if (sgm->init_data.ilim > SGM41542S_IINDPM_I_MAX_uA ||
	    sgm->init_data.ilim < SGM41542S_IINDPM_I_MIN_uA)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "charge-voltage-limit-microvolt",
				       &sgm->init_data.vchrg);
	if (ret)
		sgm->init_data.vchrg = SGM41542S_VREG_V_DEF_uV;
	if (sgm->init_data.vchrg > SGM41542S_VREG_V_MAX_uV ||
	    sgm->init_data.vchrg < SGM41542S_VREG_V_MIN_uV)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "charge-current-limit-microampere",
				       &sgm->init_data.ichrg);
	if (ret)
		sgm->init_data.ichrg = SGM41542S_ICHRG_I_DEF_uA;
	if (sgm->init_data.ichrg > SGM41542S_ICHRG_I_MAX_uA ||
	    sgm->init_data.ichrg < SGM41542S_ICHRG_I_MIN_uA)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "precharge-current-limit-microampere",
				       &sgm->init_data.iprechg);
	if (ret)
		sgm->init_data.iprechg = SGM41542S_PRECHRG_I_DEF_uA;
	if (sgm->init_data.iprechg > SGM41542S_PRECHRG_I_MAX_uA ||
	    sgm->init_data.iprechg < SGM41542S_PRECHRG_I_MIN_uA)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "termination-current-limit-microampere",
				       &sgm->init_data.iterm);
	if (ret)
		sgm->init_data.iterm = SGM41542S_TERMCHRG_I_DEF_uA;
	if (sgm->init_data.iterm > SGM41542S_TERMCHRG_I_MAX_uA ||
	    sgm->init_data.iterm < SGM41542S_TERMCHRG_I_MIN_uA)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "recharge-voltage-threshold-microvolt",
				       &sgm->init_data.vrecharge);
	if (ret)
		sgm->init_data.vrecharge = SGM41542S_VRECHARGE_DEF_uV;
	if (sgm->init_data.vrecharge > SGM41542S_VRECHARGE_MAX_uV ||
	    sgm->init_data.vrecharge < SGM41542S_VRECHARGE_MIN_uV)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "charge-control-start-threshold",
				       &sgm->init_data.chg_start_threshold);
	if (ret)
		sgm->init_data.chg_start_threshold = 0;
	if (sgm->init_data.chg_start_threshold > 100)
		return -EINVAL;

	ret = device_property_read_u32(sgm->dev,
				       "charge-control-end-threshold",
				       &sgm->init_data.chg_end_threshold);
	if (ret)
		sgm->init_data.chg_end_threshold = 100;
	if (sgm->init_data.chg_end_threshold > 100)
		return -EINVAL;

	sgm->intr_gpio = of_get_named_gpio(sgm->dev->of_node, "sgm,intr_gpio", 0);
	if (sgm->intr_gpio < 0) {
		pr_err(SGM_LOG "no up, intr_gpio, ret:%d\n", sgm->intr_gpio);
		return -EINVAL;
	}

	ret = gpio_request(sgm->intr_gpio, "sgm41542s irq pin");
	if (ret) {
		dev_err(sgm->dev, SGM_LOG ":%d gpio request failed\n", sgm->intr_gpio);
		return ret;
	}
	sgm->intr_gpio_requested = true;

	gpio_direction_input(sgm->intr_gpio);

	return 0;
}

static int sgm41542s_enable_vbus(struct regulator_dev *rdev)
{
	struct sgm41542s_device *sgm = rdev_get_drvdata(rdev);
	int ret = 0;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_1,
				 SGM41542S_OTG_EN,
				 SGM41542S_OTG_EN);
	if (ret) {
		dev_err(sgm->dev, "[otg] set OTG enable error!\n");
		return ret;
	}

	SGM_INFO("[otg] %s ok\n", __func__);
	return ret;
}

static int sgm41542s_disable_vbus(struct regulator_dev *rdev)
{
	struct sgm41542s_device *sgm = rdev_get_drvdata(rdev);
	int ret = 0;

	ret = sgm41542xx_update_bits(sgm,
				 SGM41542S_CHRG_CTRL_1,
				 SGM41542S_OTG_EN,
				 0);
	if (ret) {
		dev_err(sgm->dev, "[otg] set OTG disable error!\n");
		return ret;
	}

	SGM_INFO("[otg] %s ok\n", __func__);
	return ret;
}

static int sgm41542s_is_enabled_vbus(struct regulator_dev *rdev)
{
	struct sgm41542s_device *sgm = rdev_get_drvdata(rdev);
	int temp = 0;
	int ret = 0;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_CHRG_CTRL_1, &temp);
	if (ret) {
		dev_err(sgm->dev, "[otg] get vbus status error!\n");
		return ret;
	}

	SGM_INFO("[otg] %s ok\n", __func__);
	return (temp & SGM41542S_OTG_EN) ? 1 : 0;
}

static const struct regulator_ops sgm41542s_vbus_ops = {
	.enable = sgm41542s_enable_vbus,
	.disable = sgm41542s_disable_vbus,
	.is_enabled = sgm41542s_is_enabled_vbus,
};

static struct regulator_desc sgm41542s_otg_rdesc = {
	.regulators_node = of_match_ptr("regulators"),
	.of_match = "otg-vbus-regulator",
	.name = "otg-vbus",
	.ops = &sgm41542s_vbus_ops,
	.owner = THIS_MODULE,
	.type = REGULATOR_VOLTAGE,
	.fixed_uV = 5000000,
	.n_voltages = 1,
};

static int sgm41542s_vbus_regulator_register(struct sgm41542s_device *sgm)
{
	struct regulator_config config = {};
	int ret = 0;
	struct device_node *np;

	np = of_get_child_by_name(sgm->dev->of_node, "regulators");
	if (!np) {
		dev_warn(sgm->dev, "[otg] cannot find regulators node\n");
		return -ENXIO;
	}

	/* otg regulator */
	config.dev = sgm->dev;
	config.driver_data = sgm;
	config.of_node = np;
	sgm->otg_rdev = devm_regulator_register(sgm->dev, &sgm41542s_otg_rdesc,
						&config);
	if (IS_ERR(sgm->otg_rdev)) {
		ret = PTR_ERR(sgm->otg_rdev);
		sgm->otg_rdev = NULL;
	}
	of_node_put(np);

	return ret;
}

#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
static struct rtc_device *sgm41542s_get_rtc(struct sgm41542s_device *sgm)
{
	if (sgm->rtc)
		return sgm->rtc;

	/* rtc may be probed after charger, open lazily */
	// CONFIG_RTC_HCTOSYS_DEVICE default is rtc0 at drivers/rtc/Kconfig
	sgm->rtc = rtc_class_open(CONFIG_RTC_HCTOSYS_DEVICE);
	if (!sgm->rtc)
		sgm->rtc = rtc_class_open("rtc1");
	if (sgm->rtc)
		dev_info(sgm->dev, SGM_LOG "[thermal] [rtc] wakeup using rtc:%s\n",
			 dev_name(&sgm->rtc->dev));
	else
		dev_warn_ratelimited(sgm->dev, SGM_LOG
			 "[thermal] [rtc] no rtc found, thermal wakeup disabled\n");

	return sgm->rtc;
}

static int sgm41542s_set_thermal_alarm(struct sgm41542s_device *sgm, bool enable)
{
	struct rtc_wkalrm alm = { 0 };
	struct rtc_time tm;
	time64_t t;
	int ret;
	//rtc_wakeup_enabled setting by system file node;
	bool en = enable && sgm->rtc_wakeup_enabled;

	if (!sgm41542s_get_rtc(sgm))
		return -ENODEV;

	ret = rtc_read_time(sgm->rtc, &tm);
	if (ret)
		return ret;

	if (en) {
		t = rtc_tm_to_time64(&tm) + SGM_THERMAL_WAKEUP_SEC;
		rtc_time64_to_tm(t, &tm);
	}
	/* rtc_set_alarm() validates alm.time, a zeroed time returns -EINVAL */
	alm.time = tm;
	alm.enabled = en ? 1 : 0;

	ret = rtc_set_alarm(sgm->rtc, &alm);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "[thermal] [rtc] set alarm(en:%d&%d) error:%d\n",
			enable, sgm->rtc_wakeup_enabled, ret);
		return ret;
	}
	sgm->rtc_alarm_armed = en;
	SGM_INFO("[thermal] [rtc] alarm(en:%d&%d) %s\n", enable, sgm->rtc_wakeup_enabled,
		 en ? "armed" : "disabled");

	return 0;
}
#endif //SGM_RTC_WAKEUP

static int sgm41542s_suspend_notifier(struct notifier_block *nb,
				      unsigned long event,
				      void *dummy)
{
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
	int ret = 0;
#endif
	struct sgm41542s_device *sgm = container_of(nb, struct sgm41542s_device, pm_nb);

	switch (event) {
	case PM_SUSPEND_PREPARE:
		//sgm->sgm41542s_suspend_flag = 1;
		cancel_delayed_work_sync(&sgm->charger_monitor_work);
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
		/* no charging wakelock, wake up every 60s to check thermal */
		if (sgm->state.vbus_gd && !sgm->no_battery)
			ret = sgm41542s_set_thermal_alarm(sgm, true);
		else
			ret = sgm41542s_set_thermal_alarm(sgm, false);
		if (ret)
			dev_warn(sgm->dev, SGM_LOG "rtc alarm failed(%d)\n", ret);
#endif
		return NOTIFY_OK;

	case PM_POST_SUSPEND:
		//sgm->sgm41542s_suspend_flag = 0;
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
		if (sgm->rtc_alarm_armed) {
			ret = sgm41542s_set_thermal_alarm(sgm, false);
			if (ret)
				dev_warn(sgm->dev, SGM_LOG "rtc alarm failed(%d)\n", ret);
		}
#endif
		schedule_delayed_work(&sgm->charger_monitor_work, 0);
		return NOTIFY_OK;

	default:
		return NOTIFY_DONE;
	}
}

static int sgm41542s_hw_chipid_detect(struct sgm41542s_device *sgm)
{
	int ret = 0;
	int val = 0;
	int index = 0;

	ret = sgm41542xx_read_reg(sgm, SGM41542S_PART_INFO, &val);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "[%s] read fail\n", __func__);
		return -ENODEV;
	}

	val = val & SGM41542S_PN_MASK;

	for (index = 0; index < MAX_PN_ID; index++) {
		if (s_chg_vendor[index].part_id == val &&
			strstr(s_chg_vendor[index].name, sgm->client->name)) {
			sgm->device_id = index;
			//pr_info(SGM_LOG "device name %s\n", s_chg_vendor[index].name);

			return 0;
		}
	}

	pr_err(SGM_LOG "[%s] don't found device, Reg[0x0B]=0x%x\n", __func__, val);
	return -ENODEV;
}

/********************parse dts and hw init end*************************************************/

static void sgm41542s_release_resources(struct sgm41542s_device *sgm)
{
	/* stop the irq first, otherwise it may requeue work after we cancel it */
	if (sgm->irq_requested) {
		disable_irq(sgm->client->irq);
		sgm->irq_requested = false;
	}

	if (sgm->pm_nb_registered) {
		unregister_pm_notifier(&sgm->pm_nb);
		sgm->pm_nb_registered = false;
	}

	if (sgm->sgm_monitor_wq) {
		cancel_delayed_work_sync(&sgm->force_detect_work);
		cancel_delayed_work_sync(&sgm->hvdcp_work);
		cancel_delayed_work_sync(&sgm->charger_detect_work);
		cancel_delayed_work_sync(&sgm->feed_watchdog_work);
		destroy_workqueue(sgm->sgm_monitor_wq);
		sgm->sgm_monitor_wq = NULL;
	}

	if (sgm->monitor_work_inited) {
		cancel_delayed_work_sync(&sgm->charger_monitor_work);
		sgm->monitor_work_inited = false;
	}

	if (sgm->psy_nb_registered) {
		power_supply_unreg_notifier(&sgm->psy_nb);
		sgm->psy_nb_registered = false;
	}

	if (sgm->recharge_attr_created && sgm->charger) {
		device_remove_file(&sgm->charger->dev, &dev_attr_recharge_voltage);
		sgm->recharge_attr_created = false;
	}
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	if (sgm->usb_wakelock_attr_created && sgm->charger) {
		device_remove_file(&sgm->charger->dev, &dev_attr_usb_wakelock);
		sgm->usb_wakelock_attr_created = false;
	}
#endif
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
	if (sgm->rtc_wakeup_attr_created && sgm->charger) {
		device_remove_file(&sgm->charger->dev, &dev_attr_rtc_wakeup);
		sgm->rtc_wakeup_attr_created = false;
	}
#endif
	if (sgm->dev_node_created) {
		device_remove_file(sgm->dev, &dev_attr_registers);
		device_remove_file(sgm->dev, &dev_attr_sgmtest);
		device_remove_file(sgm->dev, &dev_attr_otgen);
		device_remove_file(sgm->dev, &dev_attr_ship_mode);
		sgm->dev_node_created = false;
	}
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	if (sgm->usb_wakelock) {
		if (sgm->usb_online)
			__pm_relax(sgm->usb_wakelock);
		wakeup_source_unregister(sgm->usb_wakelock);
		sgm->usb_wakelock = NULL;
	}
#endif
	if (sgm->charger_monitor_wakelock) {
		wakeup_source_unregister(sgm->charger_monitor_wakelock);
		sgm->charger_monitor_wakelock = NULL;
	}
	if (sgm->charger_detect_wakelock) {
		wakeup_source_unregister(sgm->charger_detect_wakelock);
		sgm->charger_detect_wakelock = NULL;
	}

	if (sgm->irq_wake_enabled) {
		disable_irq_wake(sgm->client->irq);
		sgm->irq_wake_enabled = false;
	}
	if (sgm->intr_gpio_requested) {
		gpio_free(sgm->intr_gpio);
		sgm->intr_gpio_requested = false;
	}
	if (sgm->battery) {
		power_supply_put(sgm->battery);
		sgm->battery = NULL;
	}
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
	if (sgm->rtc_alarm_armed)
		sgm41542s_set_thermal_alarm(sgm, false);
	if (sgm->rtc) {
		rtc_class_close(sgm->rtc);
		sgm->rtc = NULL;
	}
#endif
	if (!IS_ERR_OR_NULL(sgm->charger)) {
		power_supply_unregister(sgm->charger);
		sgm->charger = NULL;
	}
	mutex_destroy(&sgm->lock);
	mutex_destroy(&sgm->i2c_rw_lock);
}

int sgm41542s_charger_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct sgm41542s_device *sgm;
	int ret;

	sgm = devm_kzalloc(dev, sizeof(*sgm), GFP_KERNEL);
	if (!sgm)
		return -ENOMEM;

	//client->addr = 0x6b;
	sgm->client = client;
	sgm->dev = dev;

	mutex_init(&sgm->lock);
	sgm->charger_monitor_wakelock = wakeup_source_register(sgm->dev,
								"sgm_chg_monitor_wakelock");
	if (!sgm->charger_monitor_wakelock)
		dev_warn(dev, SGM_LOG "failed to register charger monitor wakelock\n");
	sgm->charger_detect_wakelock = wakeup_source_register(sgm->dev,
							       "sgm_chg_detect_wakelock");
	if (!sgm->charger_detect_wakelock)
		dev_warn(dev, SGM_LOG "failed to register charger detect wakelock\n");
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	/* allow system suspend while charging, wake up by rtc alarm instead */
	sgm->usb_wakelock_enabled = false;
	sgm->usb_wakelock = wakeup_source_register(sgm->dev, "sgm_usb_wakelock");
	if (!sgm->usb_wakelock)
		dev_warn(dev, SGM_LOG "failed to register usb wakelock\n");
#endif
	i2c_set_clientdata(client, sgm);
#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
	/* ext_rtc is placed before charger in DT, should be ready now */
	sgm41542s_get_rtc(sgm);
#endif
	mutex_init(&sgm->i2c_rw_lock);
	ret = sgm41542s_parse_dt(sgm);
	if (ret) {
		dev_err(dev, SGM_LOG "Failed to read device tree properties%d\n", ret);
		goto error_out;
	}

	ret = sgm41542s_otg_boost_init(sgm);
	if (ret) {
		dev_err(dev, SGM_LOG "failed to init otg boost enable gpio\n");
		goto error_out;
	}

	ret = sgm41542s_hw_chipid_detect(sgm);
	if (ret) {
		dev_err(dev, SGM_LOG "failed to detect chipid\n");
		goto error_out;
	}
	device_init_wakeup(dev, 1);

	/* otg regulator */

	client->irq = gpio_to_irq(sgm->intr_gpio);

	if (client->irq > 0) {
		ret = devm_request_threaded_irq(dev, client->irq, NULL,
						sgm41542s_irq_handler_thread,
						IRQF_TRIGGER_FALLING |
						IRQF_ONESHOT,
						"sgm41542s-irq", sgm);
		if (ret) {
			dev_err(dev, SGM_LOG "failed to request irq\n");
			goto error_out;
		}
		sgm->irq_requested = true;
		enable_irq_wake(client->irq);
		sgm->irq_wake_enabled = true;
	}

	ret = sgm41542s_power_supply_init(sgm, dev);
	if (ret) {
		dev_err(dev, SGM_LOG "Failed to register power supply\n");
		goto error_out;
	}

	ret = sgm41542s_hw_init(sgm);
	if (ret) {
		dev_err(dev, SGM_LOG "Cannot initialize the chip.\n");
		goto error_out;
	}

	ret = device_create_file(&sgm->charger->dev, &dev_attr_recharge_voltage);
	if (ret)
		dev_warn(dev, SGM_LOG "failed to create recharge_voltage attr: %d\n", ret);
	else
		sgm->recharge_attr_created = true;

#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_USB_WAKELOCK
	ret = device_create_file(&sgm->charger->dev, &dev_attr_usb_wakelock);
	if (ret)
		dev_warn(dev, SGM_LOG "failed to create usb_wakelock attr: %d\n", ret);
	else
		sgm->usb_wakelock_attr_created = true;
#endif

#ifdef CONFIG_AMLOGIC_CHARGER_SGM41542S_RTC_WAKEUP
	ret = device_create_file(&sgm->charger->dev, &dev_attr_rtc_wakeup);
	if (ret)
		dev_warn(dev, SGM_LOG "failed to create rtc_wakeup attr: %d\n", ret);
	else
		sgm->rtc_wakeup_attr_created = true;
	sgm->rtc_wakeup_enabled = true;
#endif

	sgm->psy_nb.notifier_call = sgm41542s_psy_notifier_call;
	ret = power_supply_reg_notifier(&sgm->psy_nb);
	if (ret) {
		dev_warn(dev, SGM_LOG "[pd] failed to register psy notifier: %d\n", ret);
		sgm->psy_nb.notifier_call = NULL;
	} else {
		sgm->psy_nb_registered = true;
	}

	ret = sgm41542s_led_init(sgm);
	if (ret) {
		dev_err(dev, SGM_LOG "failed to init charge status led\n");
		goto error_out;
	}

	sgm41542s_thermal_init(sgm);

	/* OTG setting 5V/1.2A */
	ret = sgm41542s_set_otg_voltage(sgm, 5000000);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set OTG voltage error!\n");
		goto error_out;
	}

	ret = sgm41542s_set_otg_current(sgm, 1200000);
	if (ret) {
		dev_err(sgm->dev, SGM_LOG "set OTG current error!\n");
		goto error_out;
	}

	INIT_DELAYED_WORK(&sgm->charger_monitor_work, charger_monitor_work_func);
	sgm->monitor_work_inited = true;
	schedule_delayed_work(&sgm->charger_monitor_work, msecs_to_jiffies(5 * 1000));

	sgm->sgm_monitor_wq = alloc_ordered_workqueue("%s",
			WQ_MEM_RECLAIM | WQ_FREEZABLE, "sgm-monitor-wq");
	if (!sgm->sgm_monitor_wq) {
		dev_err(dev, SGM_LOG "failed to alloc monitor workqueue\n");
		ret = -ENOMEM;
		goto error_out;
	}
	INIT_DELAYED_WORK(&sgm->feed_watchdog_work, feed_watchdog_work_func);

	INIT_DELAYED_WORK(&sgm->charger_detect_work, charger_detect_work_func);
	INIT_DELAYED_WORK(&sgm->hvdcp_work, chg_type_hvdcp_work_func);
	INIT_DELAYED_WORK(&sgm->force_detect_work, force_detect_work_func);
	sgm41542s_create_device_node(sgm->dev);
	sgm->dev_node_created = true;
	ret = sgm41542s_vbus_regulator_register(sgm);
	if (ret) {
		dev_err(dev, SGM_LOG "failed to register vbus regulator\n");
		goto error_out;
	}

	/* register suspend handler only after all delayed works are initialized */
	sgm->pm_nb.notifier_call = sgm41542s_suspend_notifier;
	ret = register_pm_notifier(&sgm->pm_nb);
	if (ret)
		dev_warn(dev, SGM_LOG "failed to register pm notifier: %d\n", ret);
	else
		sgm->pm_nb_registered = true;

	return 0;

error_out:
	pr_err(SGM_LOG "failed to init %s\n", __func__);
	sgm41542s_release_resources(sgm);
	/* sgm is devm-allocated, let devres free it together with psy/irq/... */
	return ret;
}

static void sgm41542s_charger_remove(struct i2c_client *client)
{
	struct sgm41542s_device *sgm = i2c_get_clientdata(client);

	sgm41542s_release_resources(sgm);
}

static void sgm41542s_charger_shutdown(struct i2c_client *client)
{
	int ret = 0;
	struct sgm41542s_device *sgm = i2c_get_clientdata(client);

	ret = sgm41542s_disable_charger(sgm);
	if (ret)
		pr_err(SGM_LOG "Failed to disable charger, ret = %d\n", ret);
}

static const struct i2c_device_id sgm41542s_i2c_ids[] = {
	{ "sgm41542s", 0 },
	{ "sgm41516s", 1 },
	{},
};
MODULE_DEVICE_TABLE(i2c, sgm41542s_i2c_ids);

static const struct of_device_id sgm41542s_of_match[] = {
	{ .compatible = "gmicro,sgm41542s", },
	{ .compatible = "gmicro,sgm41516s", },
	{ },
};
MODULE_DEVICE_TABLE(of, sgm41542s_of_match);

static struct i2c_driver sgm41542s_driver = {
	.driver = {
		.name = "sgm41542s-charger",
		.of_match_table = sgm41542s_of_match,
	},
	.probe = sgm41542s_charger_probe,
	.remove = sgm41542s_charger_remove,
	.shutdown = sgm41542s_charger_shutdown,
	.id_table = sgm41542s_i2c_ids,
};

int __init sgm41542s_charger_init(void)
{
	return i2c_add_driver(&(sgm41542s_driver));
}

void __exit sgm41542s_charger_exit(void)
{
	i2c_del_driver(&(sgm41542s_driver));
}

MODULE_AUTHOR("<hongqiang_qin@sg-micro.com>");
MODULE_DESCRIPTION("sgm41542s charger driver");
MODULE_LICENSE("GPL v2");
