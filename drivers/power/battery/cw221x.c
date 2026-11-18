// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2026 Amlogic, Inc. All rights reserved.
 * Copyright (c) 2026 Cellwise Incorporated.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/workqueue.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/time.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/version.h>
#include <linux/sizes.h>
#include <linux/thermal.h>

#define CW_PROPERTIES		"cw221X-bat"
/*
 * CW_STATUS and CW_EXTERNAL_CHANGED are provided via Kconfig:
 *   CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
 *   CONFIG_AMLOGIC_BATTERY_CW221X_EXTERNAL_CHANGED
 */

#define REG_CHIP_ID             0x00
#define REG_VCELL_H             0x02
#define REG_VCELL_L             0x03
#define REG_SOC_INT             0x04
#define REG_SOC_DECIMAL         0x05
#define REG_TEMP                0x06
#define REG_MODE_CONFIG         0x08
#define REG_GPIO_CONFIG         0x0A
#define REG_SOC_ALERT           0x0B
#define REG_TEMP_MAX            0x0C
#define REG_TEMP_MIN            0x0D
#define REG_CURRENT_H           0x0E
#define REG_CURRENT_L           0x0F
#define REG_T_HOST_H            0xA0
#define REG_T_HOST_L            0xA1
#define REG_USER_CONF           0xA2
#define REG_CYCLE_H             0xA4
#define REG_CYCLE_L             0xA5
#define REG_SOH                 0xA6
#define REG_IC_STATE            0xA7
#define REG_FW_VERSION          0xAB
#define REG_BAT_PROFILE         0x10

#define CONFIG_MODE_RESTART     0x30
#define CONFIG_MODE_ACTIVE      0x00
#define CONFIG_MODE_SLEEP       0xF0
#define CONFIG_UPDATE_FLG       0x80
#define IC_VCHIP_ID             0xA0
#define IC_READY_MARK           0x0C

#define GPIO_ENABLE_MIN_TEMP    0
#define GPIO_ENABLE_MAX_TEMP    0
#define GPIO_ENABLE_SOC_CHANGE  0
#define GPIO_SOC_IRQ_VALUE      0x0    /* 0x7F */
#define DEFINED_MAX_TEMP        45
#define DEFINED_MIN_TEMP        0

/* health thresholds, unit: 0.1 degree Celsius */
#define CW_HEALTH_OVERHEAT      600
#define CW_HEALTH_HOT           500
#define CW_HEALTH_WARM          450
#define CW_HEALTH_COOL          100
#define CW_HEALTH_COLD          0

#define SIZE_OF_PROFILE         80
#define USER_RSENSE             10000  /* 10 mohm rsense * 1000  for convenience calculation */

#ifndef CONFIG_AMLOGIC_BATTERY_CW221X_EXTERNAL_CHANGED
#define queue_delayed_work_time  20000	//ms
#endif
#define queue_start_work_time    50	//ms

#define CW_SLEEP_20MS           20
#define CW_SLEEP_10MS           10
#define CW_UI_FULL              100
#define COMPLEMENT_CODE_U16     0x8000
#define CW_SLEEP_100MS          100
#define CW_SLEEP_200MS          200
#define CW_SLEEP_COUNTS         50
#define CW_TRUE                 1
#define CW_RETRY_COUNT          3
#define CW_VOL_UNIT             1000
#define CW_CUR_UNIT             1000
#define CW_LOW_VOLTAGE_REF      2500
#define CW_LOW_VOLTAGE          3000
#define CW_LOW_VOLTAGE_STEP     10

#define CW221X_NOT_ACTIVE          1
#define CW221X_PROFILE_NOT_READY   2
#define CW221X_PROFILE_NEED_UPDATE 3

#define CW2215_MARK             0x80
#define CW2217_MARK             0x40
#define CW2218_MARK             0x00

#define CW221X_WRITE_TEMP       0

#define CWFG_LOG		"[BATTERY] "

static int dbg_enable;
module_param_named(battery_dbg_level, dbg_enable, int, 0644);
#define CW_PRINTK(fmt, args...) \
	do { \
		if (dbg_enable) { \
			pr_info("[BATTERY]: " fmt, ##args); \
		} \
	} while (0)

static const unsigned char default_config_profile_info[SIZE_OF_PROFILE] = {
	0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0xD5, 0xC3, 0xC1, 0xBE, 0xA9, 0x9E, 0xE2, 0xD3,
	0xD0, 0xC1, 0xA4, 0x86, 0x6F, 0x53, 0x47, 0x3E,
	0x34, 0x2D, 0x26, 0x75, 0x6D, 0xD3, 0x07, 0xFF,
	0xD3, 0x6B, 0x4D, 0x88, 0xBD, 0xD7, 0xCB, 0xAF,
	0xB4, 0xC6, 0xCD, 0xCF, 0xCC, 0xBF, 0xAA, 0xA4,
	0xA9, 0xB5, 0xC0, 0xC7, 0xD4, 0xD4, 0xC7, 0x71,
	0x20, 0x00, 0xAB, 0x10, 0x00, 0xB0, 0x4E, 0x00,
	0x00, 0x00, 0x64, 0xE5, 0xD3, 0x39, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xB1,
};

struct cw_battery {
	struct i2c_client *client;

	struct workqueue_struct *cwfg_workqueue;
	struct delayed_work battery_delay_work;
	bool work_inited;
	bool suspended;
	spinlock_t suspend_lock; //suspend state lock
	struct power_supply *cw_bat;
	struct thermal_zone_device *tzd;
#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
	struct notifier_block psy_nb;
	bool psy_nb_registered;
#endif
	unsigned char config_profile_info[SIZE_OF_PROFILE];

	int  chip_id;
	int  voltage;
	int  ic_soc_h;
	int  ic_soc_l;
	int  ui_soc;
	int  temp;
	long cw_current;
	int  cycle;
	int  soh;
	int  fw_version;
	u32  charge_full_uah;
	u32  energy_full_uwh;
};

static const struct i2c_device_id cw221X_id_table[] = {
	{ "cw221x", 0 },
	{ }
};

/**********************************************************
 *
 *	[I2C Function For Read/Write]
 *
 *********************************************************/

/* CW221X iic read function */
static int cw_read(struct i2c_client *client, unsigned char reg, unsigned char buf[])
{
	int ret;
	unsigned char buf1 = 0, buf2 = 0;

	ret = i2c_smbus_read_i2c_block_data(client, reg, 1, &buf1);
	if (ret < 0)
		CW_PRINTK("cw r IIC error %d\n", ret);

	udelay(4);
	ret = i2c_smbus_read_i2c_block_data(client, reg, 1, &buf2);
	if (ret < 0)
		CW_PRINTK("cw r IIC error2 %d\n", ret);

	if (buf1 != buf2) {
		udelay(4);
		ret = i2c_smbus_read_i2c_block_data(client, reg, 1, &buf2);
		if (ret < 0)
			CW_PRINTK("cw r IIC error3 %d\n", ret);
	}
	buf[0] = buf2;
	return ret;
}

/* CW221X iic write function */
static int cw_write(struct i2c_client *client, unsigned char reg, unsigned char const buf[])
{
	int ret;

	ret = i2c_smbus_write_byte_data(client, reg, buf[0]);
	if (ret < 0)
		pr_err(CWFG_LOG "cw w IIC error %d\n", ret);

	return ret;
}

/* CW221X iic read word function */
static int cw_read_word(struct i2c_client *client, unsigned char reg, unsigned char buf[])
{
	int ret;
	unsigned char reg_val[2] = { 0, 0 };
	unsigned int temp_val_buff;
	unsigned int temp_val_second;

	ret = i2c_smbus_read_i2c_block_data(client, reg, 2, reg_val);
	if (ret < 0)
		CW_PRINTK("IIC error1 %d\n", ret);
	temp_val_buff = (reg_val[0] << 8) + reg_val[1];

	udelay(4);
	ret = i2c_smbus_read_i2c_block_data(client, reg, 2, reg_val);
	if (ret < 0)
		CW_PRINTK("IIC error2 %d\n", ret);
	temp_val_second = (reg_val[0] << 8) + reg_val[1];

	if (temp_val_buff != temp_val_second) {
		udelay(4);
		ret = i2c_smbus_read_i2c_block_data(client, reg, 2, reg_val);
		if (ret < 0)
			pr_err(CWFG_LOG "IIC cw r word error3 %d\n", ret);
	}

	buf[0] = reg_val[0];
	buf[1] = reg_val[1];

	return ret;
}

/**********************************************************
 *
 *	 [Internal Function]
 *
 *********************************************************/

#if CW221X_WRITE_TEMP
static int cw221x_write_temperature(struct i2c_client *client, int temperature)
{
	int ret;
	unsigned char A0_value;
	unsigned char A1_value;

	if (temperature < -40 || temperature > 87)
		return -1; //write error temperature
	A0_value = (temperature + 40) * 2;
	ret = cw_read(cw_bat->client, REG_T_HOST_L, &A1_value);
	if (ret < 0)
		return ret;
	A1_value = ~A1_value;

	ret = cw_write(cw_bat->client, REG_T_HOST_H, &A0_value);
	if (ret < 0)
		return ret;
	ret = cw_write(cw_bat->client, REG_T_HOST_L, &A1_value);
	if (ret < 0)
		return ret;
	return 0;
}
#endif

/* CW221X iic write profile function */
static int cw_write_profile(struct i2c_client *client, unsigned char const buf[])
{
	int ret;
	int i;

	for (i = 0; i < SIZE_OF_PROFILE; i++) {
		ret = cw_write(client, REG_BAT_PROFILE + i, &buf[i]);
		if (ret < 0) {
			pr_err(CWFG_LOG "cw w p IIC error %d\n", ret);
			return ret;
		}
	}

	return ret;
}

/*
 * CW221X Active function
 * The CONFIG register is used for the host MCU to configure the fuel gauge IC.
 * The default value is 0xF0, SLEEP and RESTART bits are set. To power up the IC,
 * the host MCU needs to write 0x30 to exit shutdown mode, and then write 0x00
 * to restart the gauge to enter active mode. To reset the IC, the host MCU needs
 * to write 0xF0, 0x30 and 0x00 in sequence to this register to complete the restart procedure.
 * The CW221X will reload relevant parameters and settings and restart SOC calculation.
 * Note that the SOC may be a different value after reset operation since
 * it is a brand-new calculation based on the latest battery status.
 * CONFIG [3:0] is reserved. Don't do any operation with it.
 */
static int cw221X_active(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val = CONFIG_MODE_RESTART;

	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_20MS);  /* Here delay must >= 20 ms */

	reg_val = CONFIG_MODE_ACTIVE;
	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_10MS);

	return 0;
}

/*
 * CW221X Sleep function
 * The CONFIG register is used for the host MCU to configure the fuel gauge IC.
 * The default value is 0xF0, SLEEP and RESTART bits are set. To power up the IC,
 * the host MCU needs to write 0x30 to exit shutdown mode, and then write 0x00
 * to restart the gauge to enter active mode. To reset the IC, the host MCU needs
 * to write 0xF0, 0x30 and 0x00 in sequence to this register to complete the restart procedure.
 * The CW221X will reload relevant parameters and settings and restart SOC calculation.
 * Note that the SOC may be a different value after reset operation since
 * it is a brand-new calculation based on the latest battery status.
 * CONFIG [3:0] is reserved. Don't do any operation with it.
 */
static int cw221X_sleep(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val = CONFIG_MODE_RESTART;

	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_20MS);  /* Here delay must >= 20 ms */

	reg_val = CONFIG_MODE_SLEEP;
	ret = cw_write(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	msleep(CW_SLEEP_10MS);

	return 0;
}

/*
 * The 0x00 register is an UNSIGNED 8bit read-only register.Its value is fixed to 0xA0 in shutdown
 * mode and active mode.
 */
static int cw_get_chip_id(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int chip_id;

	ret = cw_read(cw_bat->client, REG_CHIP_ID, &reg_val);
	if (ret < 0)
		return ret;

	chip_id = reg_val;  /* This value must be 0xA0! */
	cw_bat->chip_id = chip_id;

	return 0;
}

/*
 * The VCELL register(0x02 0x03) is an UNSIGNED 14bit read-only register that
 * updates the battery voltage continuously.
 * Battery voltage is measured between the VCELL pin and VSS pin,
 * which is the ground reference. A 14bit
 * sigma-delta A/D converter is used and the voltage resolution is 312.5uV. (0.3125mV is *5/16)
 */
static int cw_get_voltage(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[2] = {0, 0};
	unsigned int voltage;

	ret = cw_read_word(cw_bat->client, REG_VCELL_H, reg_val);
	if (ret < 0)
		return ret;
	voltage = (reg_val[0] << 8) + reg_val[1];
	voltage = voltage  * 5 / 16;
	cw_bat->voltage = voltage;

	return 0;
}

/*
 * The SOC register(0x04 0x05) is an UNSIGNED 16bit read-only register that
 * indicates the SOC of the battery. The SOC shows in % format, which means
 * how much percent of the battery's total available capacity is
 * remaining in the battery now. The SOC can intrinsically adjust itself to
 * cater to the change of battery status, including load, temperature and aging etc.
 * The high byte(0x04) contains the SOC in 1% unit which can be directly used if this resolution
 * is good enough for the application. The low byte(0x05) provides more accurate
 * fractional part of the SOC and its LSB is (1/256) %.
 */
static int cw_get_capacity(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[2] = { 0, 0 };
	int ui_100 = CW_UI_FULL;
	int soc_h;
	int soc_l;
	int ui_soc;
	//int remainder;

	ret = cw_read_word(cw_bat->client, REG_SOC_INT, reg_val);
	if (ret < 0)
		return ret;
	soc_h = reg_val[0];
	soc_l = reg_val[1];
	ui_soc = ((soc_h * 256 + soc_l) * 100) / (ui_100 * 256);
	//remainder = (((soc_h * 256 + soc_l) * 100 * 100) / (ui_100 * 256)) % 100;
	if (ui_soc > 100) {
		pr_warn(CWFG_LOG "UI_SOC = %d larger 100!\n", ui_soc);
		ui_soc = 100;
	} else if (ui_soc < 0) {
		pr_warn(CWFG_LOG "UI_SOC = %d, to 0.\n", ui_soc);
		ui_soc = 0;
	}
	cw_bat->ic_soc_h = soc_h;
	cw_bat->ic_soc_l = soc_l;
	cw_bat->ui_soc = ui_soc;

	return 0;
}

/*
 * The TEMP register is an UNSIGNED 8bit read only register.
 * It reports the real-time battery temperature
 * measured at TS pin. The scope is from -40 to 87.5 degrees Celsius,
 * LSB is 0.5 degree Celsius. TEMP(C) = - 40 + Value(0x06 Reg) / 2
 */
static int cw_get_temp(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int temp;

	ret = cw_read(cw_bat->client, REG_TEMP, &reg_val);
	if (ret < 0)
		return ret;

	temp = (int)reg_val * 10 / 2 - 400;
	cw_bat->temp = temp;

	return 0;
}

static int cw_get_temp_mc(struct thermal_zone_device *tzd, int *temp)
{
	struct cw_battery *cw_bat = thermal_zone_device_priv(tzd);
	int ret;
	unsigned char reg_val;

	ret = cw_read(cw_bat->client, REG_TEMP, &reg_val);
	if (ret < 0)
		return ret;

	/* TEMP(C) = -40 + Value / 2, LSB is 0.5 degree Celsius */
	*temp = (int)reg_val * 500 - 40000;
	cw_bat->temp = (int)reg_val * 10 / 2 - 400;

	return 0;
}

static const struct thermal_zone_device_ops cw_thermal_ops = {
	.get_temp = cw_get_temp_mc,
};

/* get complement code function, unsigned short must be U16 */
static long get_complement_code(unsigned short raw_code)
{
	long complement_code;
	int dir;

	if (0 != (raw_code & COMPLEMENT_CODE_U16)) {
		dir = -1;
		raw_code =  (0xFFFF - raw_code) + 1;
	} else {
		dir = 1;
	}
	complement_code = (long)raw_code * dir;

	return complement_code;
}

/*
 * CURRENT is a SIGNED 16bit register(0x0E 0x0F) that reports current A/D converter
 * result of the voltage across the current sense resistor, 10mohm typical.
 * The result is stored as a two's complement value to show positive
 * and negative current. Voltages outside the minimum and maximum register values are
 * reported as the minimum or maximum value.
 * The register value should be divided by the sense resistance to convert to amperes.
 * The value of the
 * sense resistor determines the resolution and the full-scale range of the current readings.
 * The LSB of 0x0F
 * is (52.4/32768)uV for CW2215 and CW2217. The LSB of 0x0F is (125/32768)uV for CW2218.
 * The default value is 0x0000, stands for 0mA. 0x7FFF stands
 * for the maximum charging current and 0x8001 stands for the maximum discharging current.
 */
static int cw_get_current(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[2] = {0, 0};
	long long cw_current; /* use long long type to guarantee 8 bytes space*/
	unsigned short current_reg;  /* unsigned short must u16 */

	ret = cw_read_word(cw_bat->client, REG_CURRENT_H, reg_val);
	if (ret < 0)
		return ret;

	current_reg = (reg_val[0] << 8) + reg_val[1];
	cw_current = get_complement_code(current_reg);
	if (((cw_bat->fw_version & CW2215_MARK) != 0) ||
		((cw_bat->fw_version & CW2217_MARK) != 0)) {
		cw_current = cw_current * 1600 / USER_RSENSE;
	} else if (((cw_bat->fw_version) != 0) && ((cw_bat->fw_version & 0xC0) == CW2218_MARK)) {
		cw_current = cw_current * 3815 / USER_RSENSE;
	} else {
		cw_current = 0;
		pr_err(CWFG_LOG "error! cw221x firmware read error!\n");
	}
	cw_bat->cw_current = cw_current;

	return 0;
}

/*
 * CYCLECNT is an UNSIGNED 16bit register(0xA4 0xA5) that counts cycle life of the battery.
 * The LSB of 0xA5 stands for 1/16 cycle. This register will be clear after enters shutdown mode
 */
static int cw_get_cycle_count(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val[2] = {0, 0};
	int cycle;

	ret = cw_read_word(cw_bat->client, REG_CYCLE_H, reg_val);
	if (ret < 0)
		return ret;

	cycle = (reg_val[0] << 8) + reg_val[1];
	cw_bat->cycle = cycle / 16;

	return 0;
}

/*
 * SOH (State of Health) is an UNSIGNED 8bit register(0xA6)
 * that represents the level of battery aging by tracking
 * battery internal impedance increment. When the device enters active mode,
 * this register refresh to 0x64 by default. Its range is 0x00 to 0x64,
 * indicating 0 to 100%. This register will be clear after enters shutdown mode.
 */
static int cw_get_soh(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int soh;

	ret = cw_read(cw_bat->client, REG_SOH, &reg_val);
	if (ret < 0)
		return ret;

	/* 0 means "no SOH"/cleared after shutdown: keep full design capacity */
	if (reg_val == 0) {
		cw_bat->soh = 0;
		return 0;
	}

	soh = reg_val + 5;

	if (soh >= 100)
		soh = 100;

	cw_bat->soh = soh;

	return 0;
}

/*
 * FW_VERSION register reports the firmware (FW) running in the chip.
 * It is fixed to 0x00 when the chip is in shutdown mode. When in active mode,
 * Bit [7:6] = '01' stand for the CW2217, Bit [7:6] = '00' stand for
 * the CW2218 and Bit [7:6] = '10' stand for CW2215.
 * Bit[5:0] stand for the FW version running in the chip.
 * Note that the FW version is subject to update and
 * contact sales office for confirmation when necessary.
 */
static int cw_get_fw_version(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int fw_version;

	ret = cw_read(cw_bat->client, REG_FW_VERSION, &reg_val);
	if (ret < 0)
		return ret;

	fw_version = reg_val;
	cw_bat->fw_version = fw_version;

	return 0;
}

/********************power_supply start*************************************************/

#ifdef CW_PROPERTIES
static int cw_battery_set_property(struct power_supply *psy,
				enum power_supply_property psp,
				const union power_supply_propval *val)
{
	int ret = 0;
	struct cw_battery *cw_bat;

	cw_bat = power_supply_get_drvdata(psy);

	switch (psp) {
	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_EXTERNAL_CHANGED
static void cw_battery_external_power_changed(struct power_supply *psy)
{
	struct cw_battery *cw_bat = power_supply_get_drvdata(psy);
	bool suspended;

	if (!cw_bat)
		return;

	spin_lock(&cw_bat->suspend_lock);
	suspended = cw_bat->suspended;
	spin_unlock(&cw_bat->suspend_lock);

	/* refresh gauge as soon as the charger state changes */
	if (cw_bat->cwfg_workqueue && cw_bat->work_inited && !suspended)
		mod_delayed_work(cw_bat->cwfg_workqueue,
				 &cw_bat->battery_delay_work, 0);
}
#endif

static int cw_battery_get_health(struct cw_battery *cw_bat)
{
	if (cw_bat->voltage <= 0)
		return POWER_SUPPLY_HEALTH_NO_BATTERY;

	if (cw_bat->temp >= CW_HEALTH_OVERHEAT)
		return POWER_SUPPLY_HEALTH_OVERHEAT;
	if (cw_bat->temp >= CW_HEALTH_HOT)
		return POWER_SUPPLY_HEALTH_HOT;
	if (cw_bat->temp >= CW_HEALTH_WARM)
		return POWER_SUPPLY_HEALTH_WARM;
	if (cw_bat->temp <= CW_HEALTH_COLD)
		return POWER_SUPPLY_HEALTH_COLD;
	if (cw_bat->temp <= CW_HEALTH_COOL)
		return POWER_SUPPLY_HEALTH_COOL;

	return POWER_SUPPLY_HEALTH_GOOD;
}

#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
static int cw_battery_get_status(struct cw_battery *cw_bat)
{
	union power_supply_propval val = { 0 };
	struct power_supply *chg_psy;
	bool chg_online = false;
	int chg_status = POWER_SUPPLY_STATUS_UNKNOWN;
	int ret;

	if (cw_bat->voltage <= 0)
		return POWER_SUPPLY_STATUS_UNKNOWN;

	chg_psy = power_supply_get_by_name("charger");
	if (chg_psy) {
		ret = power_supply_get_property(chg_psy,
						POWER_SUPPLY_PROP_ONLINE, &val);
		if (!ret)
			chg_online = !!val.intval;

		ret = power_supply_get_property(chg_psy,
						POWER_SUPPLY_PROP_STATUS, &val);
		if (!ret)
			chg_status = val.intval;

		power_supply_put(chg_psy);
	}

	if (!chg_online) {
		if (cw_bat->ui_soc >= 100)
			return POWER_SUPPLY_STATUS_FULL;
		return POWER_SUPPLY_STATUS_DISCHARGING;
	}

	/* follow the charger's real-time charge state to avoid gauge
	 * current lag (charging current is not sampled immediately)
	 */
	switch (chg_status) {
	case POWER_SUPPLY_STATUS_CHARGING:
	case POWER_SUPPLY_STATUS_FULL:
		return chg_status;
	case POWER_SUPPLY_STATUS_NOT_CHARGING:
		if (cw_bat->ui_soc >= 100)
			return POWER_SUPPLY_STATUS_FULL;
		return POWER_SUPPLY_STATUS_NOT_CHARGING;
	default:
		break;
	}

	if (cw_bat->cw_current > 0)
		return POWER_SUPPLY_STATUS_CHARGING;
	if (cw_bat->ui_soc >= 100)
		return POWER_SUPPLY_STATUS_FULL;

	return POWER_SUPPLY_STATUS_NOT_CHARGING;
}
#endif

static int cw_battery_get_property(struct power_supply *psy,
				enum power_supply_property psp,
				union power_supply_propval *val)
{
	int ret = 0;
	struct cw_battery *cw_bat = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
		val->intval = cw_bat->cycle;
		break;
	case POWER_SUPPLY_PROP_CAPACITY:
		val->intval = cw_bat->ui_soc;
		break;
#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
	case POWER_SUPPLY_PROP_STATUS:
		val->intval = cw_battery_get_status(cw_bat);
		break;
#endif
	case POWER_SUPPLY_PROP_HEALTH:
		val->intval = cw_battery_get_health(cw_bat);
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = cw_bat->voltage <= 0 ? 0 : 1;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		val->intval = cw_bat->voltage * CW_VOL_UNIT;
		break;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		val->intval = cw_bat->cw_current * CW_CUR_UNIT;
		break;
	case POWER_SUPPLY_PROP_TECHNOLOGY:
		val->intval = POWER_SUPPLY_TECHNOLOGY_LION;
		break;
	case POWER_SUPPLY_PROP_TEMP:
		val->intval = cw_bat->temp;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
		val->intval = cw_bat->charge_full_uah;
		break;
	case POWER_SUPPLY_PROP_CHARGE_FULL: //healthd: fc
		if (cw_bat->soh > 0 && cw_bat->soh < 100)
			val->intval = (u32)((u64)cw_bat->charge_full_uah *
					    cw_bat->soh / 100);
		else
			val->intval = cw_bat->charge_full_uah;
		break;
	case POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN:
		val->intval = cw_bat->energy_full_uwh;
		break;
	case POWER_SUPPLY_PROP_ENERGY_FULL:
		if (cw_bat->soh > 0 && cw_bat->soh < 100)
			val->intval = (u32)((u64)cw_bat->energy_full_uwh *
					    cw_bat->soh / 100);
		else
			val->intval = cw_bat->energy_full_uwh;
		break;
	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

static enum power_supply_property cw_battery_properties[] = {
	POWER_SUPPLY_PROP_CYCLE_COUNT,
#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
	POWER_SUPPLY_PROP_STATUS,
#endif
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_ENERGY_FULL_DESIGN,
	POWER_SUPPLY_PROP_ENERGY_FULL,
};
#endif

/********************power_supplyt end*************************************************/

/********************cw_bat_work start*************************************************/

static int cw_update_data(struct cw_battery *cw_bat)
{
	int ret;

	ret = cw_get_voltage(cw_bat);
	if (ret)
		return ret;
	ret = cw_get_current(cw_bat);
	if (ret)
		return ret;
	ret = cw_get_capacity(cw_bat);
	if (ret)
		return ret;
	ret = cw_get_temp(cw_bat);
	if (ret)
		return ret;
	ret = cw_get_cycle_count(cw_bat);
	if (ret)
		return ret;
	ret = cw_get_soh(cw_bat);
	if (ret)
		return ret;

	CW_PRINTK("cw_bat_work: vol = %d cur = %ld cap = %d temp = %d cycle = %d soh = %d\n",
		cw_bat->voltage, cw_bat->cw_current, cw_bat->ui_soc, cw_bat->temp,
		cw_bat->cycle, cw_bat->soh);

	return 0;
}

static void cw_bat_work(struct work_struct *work)
{
	struct delayed_work *delay_work;
	struct cw_battery *cw_bat;
	int ret;

	delay_work = container_of(work, struct delayed_work, work);
	cw_bat = container_of(delay_work, struct cw_battery, battery_delay_work);

	ret = cw_update_data(cw_bat);
	if (ret < 0)
		CW_PRINTK("iic read error when update data\n");

#ifdef CW_PROPERTIES
	power_supply_changed(cw_bat->cw_bat);
#endif

#ifndef CONFIG_AMLOGIC_BATTERY_CW221X_EXTERNAL_CHANGED
	{
		bool suspended;

		spin_lock(&cw_bat->suspend_lock);
		suspended = cw_bat->suspended;
		spin_unlock(&cw_bat->suspend_lock);

		if (!suspended)
			queue_delayed_work(cw_bat->cwfg_workqueue,
				&cw_bat->battery_delay_work,
				msecs_to_jiffies(queue_delayed_work_time)
				);
	}
#endif
}

/********************cw_bat_work end*************************************************/

/********************parse dts and hw init start*************************************************/

static int cw_init_data(struct cw_battery *cw_bat)
{
	int ret = 0;

	ret = cw_get_fw_version(cw_bat);
	if (ret != 0)
		return ret;

	ret += cw_get_chip_id(cw_bat);
	ret += cw_get_voltage(cw_bat);
	ret += cw_get_current(cw_bat);
	ret += cw_get_capacity(cw_bat);
	ret += cw_get_temp(cw_bat);
	ret += cw_get_cycle_count(cw_bat);
	ret += cw_get_soh(cw_bat);

	pr_info(CWFG_LOG "%s:chip_id=%d vol=%d cur=%ld cap=%d temp=%d fw=%d cycle=%d soh=%d.\n",
		cw221X_id_table[0].name, cw_bat->chip_id, cw_bat->voltage, cw_bat->cw_current,
		cw_bat->ui_soc, cw_bat->temp, cw_bat->fw_version, cw_bat->cycle, cw_bat->soh);

	return ret;
}

static void cw221X_parse_dt(struct cw_battery *cw_bat)
{
	struct device *dev = &cw_bat->client->dev;
	struct device_node *node = dev->of_node;
	struct property *prop;
	unsigned char profile_u8[SIZE_OF_PROFILE];
	u32 profile_u32[SIZE_OF_PROFILE];
	int length;
	int ret;
	int i;

	memcpy(cw_bat->config_profile_info, default_config_profile_info, SIZE_OF_PROFILE);

	cw_bat->charge_full_uah = 5000000;	/* 5000mAh */
	cw_bat->energy_full_uwh = 18500000;	/* 18.5Wh */
	if (!node)
		return;

	ret = device_property_read_u32(dev, "charge-full-design-microamp-hours",
				       &cw_bat->charge_full_uah);
	if (ret || !cw_bat->charge_full_uah) {
		cw_bat->charge_full_uah = 5000000;
		dev_warn(dev, CWFG_LOG "invalid charge-full-design, using default\n");
	}

	ret = device_property_read_u32(dev, "energy-full-design-microwatt-hours",
				       &cw_bat->energy_full_uwh);
	if (ret || !cw_bat->energy_full_uwh) {
		cw_bat->energy_full_uwh = 18500000;
		dev_warn(dev, CWFG_LOG "invalid energy-full-design, using default\n");
	}

	prop = of_find_property(node, "cellwise,battery-profile", &length);
	if (!prop || length <= 0)
		return;

	if (length == SIZE_OF_PROFILE) {
		ret = of_property_read_u8_array(node, "cellwise,battery-profile",
						profile_u8, SIZE_OF_PROFILE);
		if (ret)
			goto err;
		memcpy(cw_bat->config_profile_info, profile_u8, SIZE_OF_PROFILE);
	} else if (length == SIZE_OF_PROFILE * sizeof(u32)) {
		ret = of_property_read_u32_array(node, "cellwise,battery-profile",
						 profile_u32, SIZE_OF_PROFILE);
		if (ret)
			goto err;
		for (i = 0; i < SIZE_OF_PROFILE; i++)
			cw_bat->config_profile_info[i] = (unsigned char)profile_u32[i];
	} else {
		dev_warn(dev, CWFG_LOG "invalid battery profile length %d, use default\n",
			 length);
		return;
	}

	pr_info(CWFG_LOG "use battery profile from dts\n");
	return;

err:
	dev_warn(dev, "failed to read battery profile: %d, use default\n", ret);
}

/*CW221X update profile function, Often called during initialization*/
static int cw_config_start_ic(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int count = 0;

	ret = cw221X_sleep(cw_bat);
	if (ret < 0)
		return ret;

	/* update new battery info */
	ret = cw_write_profile(cw_bat->client, cw_bat->config_profile_info);
	if (ret < 0)
		return ret;

	/* set UPDATE_FLAG AND SOC INTTERRUP VALUE*/
	reg_val = CONFIG_UPDATE_FLG | GPIO_SOC_IRQ_VALUE;
	ret = cw_write(cw_bat->client, REG_SOC_ALERT, &reg_val);
	if (ret < 0)
		return ret;

	/*close all interruptes*/
	reg_val = 0;
	ret = cw_write(cw_bat->client, REG_GPIO_CONFIG, &reg_val);
	if (ret < 0)
		return ret;

	ret = cw221X_active(cw_bat);
	if (ret < 0)
		return ret;

	while (CW_TRUE) {
		msleep(CW_SLEEP_100MS);
		cw_read(cw_bat->client, REG_IC_STATE, &reg_val);
		if (IC_READY_MARK == (reg_val & IC_READY_MARK))
			break;
		count++;
		if (count >= CW_SLEEP_COUNTS) {
			pr_info(CWFG_LOG "count:%d\n", count);
			cw221X_sleep(cw_bat);
			return -1;
		}
	}

	return 0;
}

/*
 * Get the cw221X running state
 * Determine whether the profile needs to be updated
 */
static int cw221X_get_state(struct cw_battery *cw_bat)
{
	int ret;
	unsigned char reg_val;
	int i;
	int reg_profile;

	ret = cw_read(cw_bat->client, REG_MODE_CONFIG, &reg_val);
	if (ret < 0)
		return ret;
	if (reg_val != CONFIG_MODE_ACTIVE)
		return CW221X_NOT_ACTIVE;

	ret = cw_read(cw_bat->client, REG_SOC_ALERT, &reg_val);
	if (ret < 0)
		return ret;
	if (0x00 == (reg_val & CONFIG_UPDATE_FLG))
		return CW221X_PROFILE_NOT_READY;

	for (i = 0; i < SIZE_OF_PROFILE; i++) {
		ret = cw_read(cw_bat->client, (REG_BAT_PROFILE + i), &reg_val);
		if (ret < 0)
			return ret;
		reg_profile = REG_BAT_PROFILE + i;
		//pr_info(CWFG_LOG "0x%2x = 0x%2x\n", reg_profile, reg_val);
		if (cw_bat->config_profile_info[i] != reg_val)
			break;
	}
	if (i != SIZE_OF_PROFILE)
		return CW221X_PROFILE_NEED_UPDATE;

	return 0;
}

/*CW221X init function, Often called during initialization*/
static int cw_init(struct cw_battery *cw_bat)
{
	int ret;

	ret = cw_get_chip_id(cw_bat);
	if (ret < 0) {
		pr_err(CWFG_LOG "iic read write error1");
		return ret;
	}
	if (cw_bat->chip_id != IC_VCHIP_ID) {
		pr_err(CWFG_LOG "not cw221X\n");
		return -1;
	}

	ret = cw221X_get_state(cw_bat);
	if (ret < 0) {
		pr_err(CWFG_LOG "iic read write error2");
		return ret;
	}

	if (ret != 0) {
		ret = cw_config_start_ic(cw_bat);
		if (ret < 0)
			return ret;
	}

	return 0;
}

/********************parse dts and hw init end*************************************************/

#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
static int cw_battery_psy_notifier_call(struct notifier_block *nb,
					unsigned long event, void *data)
{
	struct cw_battery *cw_bat = container_of(nb, struct cw_battery, psy_nb);
	struct power_supply *psy = data;
	bool suspended;

	if (event != PSY_EVENT_PROP_CHANGED || !psy || !psy->desc) {
		CW_PRINTK("[notify] event:%lu! psy! desc! error, Notify done.\n", event);
		return NOTIFY_OK;
	}

	if (strcmp(psy->desc->name, "charger")) { //only deal with charger changed
		CW_PRINTK("[notify] from:%s! do nothing, Notify done.\n", psy->desc->name);
		return NOTIFY_OK;
	}

	spin_lock(&cw_bat->suspend_lock);
	suspended = cw_bat->suspended;
	spin_unlock(&cw_bat->suspend_lock);

	/* refresh gauge data and report status as soon as charger changes */
	if (cw_bat->cwfg_workqueue && cw_bat->work_inited && !suspended)
		mod_delayed_work(cw_bat->cwfg_workqueue, &cw_bat->battery_delay_work, 0);

	CW_PRINTK("[notify] run battery_delay_work! Notify done.\n");
	return NOTIFY_OK;
}
#endif

static int cw221X_probe(struct i2c_client *client)
{
	int ret;
	int loop = 0;
	struct cw_battery *cw_bat;
#ifdef CW_PROPERTIES
	struct power_supply_desc *psy_desc;
	struct power_supply_config psy_cfg = {0};
#endif

	cw_bat = devm_kzalloc(&client->dev, sizeof(*cw_bat), GFP_KERNEL);
	if (!cw_bat)
		return -ENOMEM;

	i2c_set_clientdata(client, cw_bat);
	cw_bat->client = client;
	spin_lock_init(&cw_bat->suspend_lock);

	cw221X_parse_dt(cw_bat);

	ret = cw_init(cw_bat);
	while ((loop++ < CW_RETRY_COUNT) && (ret != 0)) {
		msleep(CW_SLEEP_200MS);
		ret = cw_init(cw_bat);
	}
	if (ret) {
		pr_err(CWFG_LOG "%s : cw221X init fail!\n", __func__);
		return ret;
	}

	ret = cw_init_data(cw_bat);
	if (ret) {
		pr_err(CWFG_LOG "%s : cw221X init data fail!\n", __func__);
		return ret;
	}

#ifdef CW_PROPERTIES
	psy_desc = devm_kzalloc(&client->dev, sizeof(*psy_desc), GFP_KERNEL);
	if (!psy_desc)
		return -ENOMEM;
	psy_cfg.drv_data = cw_bat;
	psy_desc->name = "battery";
	psy_desc->type = POWER_SUPPLY_TYPE_BATTERY;
	psy_desc->properties = cw_battery_properties;
	psy_desc->num_properties = ARRAY_SIZE(cw_battery_properties);
	psy_desc->get_property = cw_battery_get_property;
	psy_desc->set_property = cw_battery_set_property;
	/* keep the OF thermal zone registered below, avoid a duplicate one */
	psy_desc->no_thermal = true;
#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_EXTERNAL_CHANGED
	//prop changed by charger supplied_to battery external_power_changed;
	psy_desc->external_power_changed = cw_battery_external_power_changed;
#endif
	cw_bat->cw_bat = power_supply_register(&client->dev, psy_desc, &psy_cfg);
	if (IS_ERR(cw_bat->cw_bat)) {
		ret = PTR_ERR(cw_bat->cw_bat);
		pr_err(CWFG_LOG "failed to register battery: %d\n", ret);
		return ret;
	}
#endif

	cw_bat->tzd = devm_thermal_of_zone_register(&client->dev, 0, cw_bat,
						    &cw_thermal_ops);
	if (IS_ERR(cw_bat->tzd)) {
		dev_dbg(&client->dev, "[thermal] zone not registered: %ld\n",
			PTR_ERR(cw_bat->tzd));
		cw_bat->tzd = NULL;
	}

	cw_bat->cwfg_workqueue = create_singlethread_workqueue("cwfg_gauge");
	if (!cw_bat->cwfg_workqueue) {
		dev_err(&client->dev, "failed to create cwfg workqueue\n");
		power_supply_unregister(cw_bat->cw_bat);
		return -ENOMEM;
	}
	INIT_DELAYED_WORK(&cw_bat->battery_delay_work, cw_bat_work);
	cw_bat->work_inited = true;
	queue_delayed_work(cw_bat->cwfg_workqueue,
		&cw_bat->battery_delay_work,
		msecs_to_jiffies(queue_start_work_time));

#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
	cw_bat->psy_nb.notifier_call = cw_battery_psy_notifier_call;
	if (power_supply_reg_notifier(&cw_bat->psy_nb))
		dev_warn(&client->dev, "failed to register psy notifier\n");
	else
		cw_bat->psy_nb_registered = true;
#endif

	return 0;
}

static void cw221X_remove(struct i2c_client *client)
{
	struct cw_battery *cw_bat = i2c_get_clientdata(client);

#ifdef CONFIG_AMLOGIC_BATTERY_CW221X_STATUS
	if (cw_bat->psy_nb_registered)
		power_supply_unreg_notifier(&cw_bat->psy_nb);
#endif
	if (cw_bat->cwfg_workqueue) {
		cancel_delayed_work_sync(&cw_bat->battery_delay_work);
		destroy_workqueue(cw_bat->cwfg_workqueue);
		cw_bat->cwfg_workqueue = NULL;
	}
	if (cw_bat->cw_bat) {
		power_supply_unregister(cw_bat->cw_bat);
		cw_bat->cw_bat = NULL;
	}
}

#ifdef CONFIG_PM
static int cw_bat_suspend(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct cw_battery *cw_bat = i2c_get_clientdata(client);

	spin_lock(&cw_bat->suspend_lock);
	cw_bat->suspended = true;
	spin_unlock(&cw_bat->suspend_lock);

	cancel_delayed_work_sync(&cw_bat->battery_delay_work);
	return 0;
}

static int cw_bat_resume(struct device *dev)
{
	struct i2c_client *client = to_i2c_client(dev);
	struct cw_battery *cw_bat = i2c_get_clientdata(client);

	spin_lock(&cw_bat->suspend_lock);
	cw_bat->suspended = false;
	spin_unlock(&cw_bat->suspend_lock);

	if (cw_bat->cwfg_workqueue && cw_bat->work_inited)
		queue_delayed_work(cw_bat->cwfg_workqueue,
			&cw_bat->battery_delay_work,
			msecs_to_jiffies(20));

	return 0;
}

static const struct dev_pm_ops cw_bat_pm_ops = {
	.suspend  = cw_bat_suspend,
	.resume   = cw_bat_resume,
};
#endif

static const struct of_device_id cw221X_match_table[] = {
	{ .compatible = "cellwise,cw221x", },
	{ },
};

static struct i2c_driver cw221X_driver = {
	.driver   = {
		.name = "cw221x-battery",
#ifdef CONFIG_PM
		.pm = &cw_bat_pm_ops,
#endif
		.owner = THIS_MODULE,
		.of_match_table = cw221X_match_table,
	},
	.probe = cw221X_probe,
	.remove = cw221X_remove,
	.id_table = cw221X_id_table,
};

int __init cw221x_battery_init(void)
{
	return i2c_add_driver(&cw221X_driver);
}

void __exit cw221x_battery_exit(void)
{
	i2c_del_driver(&cw221X_driver);
}

MODULE_AUTHOR("Cellwise FAE");
MODULE_DESCRIPTION("CW221X FGADC Device Driver V0.1");
MODULE_LICENSE("GPL");
