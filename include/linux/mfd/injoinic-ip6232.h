/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __LINUX_MFD_IP6232_H
#define __LINUX_MFD_IP6232_H

#include <linux/bits.h>
#include <linux/regmap.h>

struct regmap_irq_chip_data;

/*
 * IP6232 register map (bus is 8-bit, PAGE_SEL banks the map):
 *   low page  0x00~0xFF   (PAGE_SEL=0x00)
 *   high page 0x100~0x1FF (PAGE_SEL=0x0A)
 *
 * The MFD core exposes a FLAT logical address space that is identical to
 * the physical one: low-page registers keep their bus address (0x00~0xFF)
 * and high-page registers use 0x100 + (bus_addr & 0xFF), i.e. exactly the
 * datasheet addresses (LDO VSET bus 0x121 -> logical 0x121). The MFD
 * reg_read/reg_write callbacks keep the chip on PAGE1 by default and only
 * switch to PAGE2 around a high-page access (reg >= IP6232_HIGH_PAGE_BASE),
 * restoring PAGE1 right after. Sub-device drivers use the logical
 * addresses directly and never touch PAGE_SEL.
 */

#define IP6232_REG_PAGE_SEL		0xFF
#define IP6232_PAGE_LOW			0x00
#define IP6232_PAGE_HIGH		0x0A

/* Logical base of the high page (0x100 + offset) */
#define IP6232_HIGH_PAGE_BASE		0x100
/* Logical address limit (0x100 + 0xFF) */
#define IP6232_REG_MAX			0x1FF

/* ---- System / power-on-off (low page) ---- */
#define IP6232_REG_POFF			0x00	/* PWR_ON_OFF_CTL0 */
#define IP6232_POFF_MASK		BIT(1)	/* POFF_EN */
#define IP6232_RESTART_MASK		BIT(2)	/* RESTART, W1 auto-clear */

/* ---- System / power key time setting (low page) ---- */
#define IP6232_REG_PKEY			0x02	/* PWR_ON_OFF_CTL2 */
#define IP6232_ENLLP_MASK		BIT(0)	/* ENLLP */
#define IP6232_LLP_TO_DO_MASK		BIT(7)	/* LLP_TO_DO, 1:restart, 0:poweroff */

/* ---- PMU status / interrupts (low page) ---- */
#define IP6232_REG_WAKEUP_FLAG0		0x33
#define IP6232_REG_PMU_INT_MASK		0x34
#define IP6232_REG_INT_PENDING_FIRST	0x39
#define IP6232_REG_INT_PENDING_LAST	0x3D
#define IP6232_REG_PWRKEY_STATUS	0x3C	/* PWRKEY_FLAG (LDO_SCP_PENDING1 bit7) */
#define IP6232_REG_PWRONOFF_INT_PENDING	0x3D
#define IP6232_REG_PMU_CTL0		0x3E
#define IP6232_INT_FLAG_LP		BIT(0)	/* PWRKEY long press flag, W1C */
#define IP6232_INT_FLAG_IT		BIT(1)	/* PWRKEY short press flag, W1C */
#define IP6232_PWRKEY_INT_FLAGS		(IP6232_INT_FLAG_LP | IP6232_INT_FLAG_IT)
#define IP6232_PWRKEY_STATUS_MASK	BIT(7)	/* live key state, 1 = pressed */
#define IP6232_PWRKEY_WK_EN		(BIT(4) | BIT(5))	/* LP/IT S3 wake */

/* ---- BUCK ---- */
/* EN: id 0~7 -> 0x05 bit[id]; id 8~11 -> 0x06 bit[id-8] */
#define IP6232_REG_BUCK_EN(id)		(0x05 + ((id) >> 3))
#define IP6232_BUCK_EN_MASK(id)		BIT((id) & 7)
/* VSET: DCDC1@0x54 ... DCDC12@0x5F */
#define IP6232_REG_BUCK_VSET(id)	((id) + 0x54)

/* ---- LDO ---- */
#define IP6232_REG_LDO_EN(id)		(0x07 + ((id) >> 3))
#define IP6232_LDO_EN_MASK(id)		BIT((id) & 7)
/* VSET: logical high-page addresses, idx7/8 share 0x127 (bus 0x127).
 * Addressed per name (IP6232_VSET_REG_LDO_REGn, pasted by the regulator
 * table); LDO_IDX(id) maps the linear id onto the entries below.
 */
enum {
	IP6232_VSET_REG_LDO_REG1	= IP6232_HIGH_PAGE_BASE + 0x21,
	IP6232_VSET_REG_LDO_REG2	= IP6232_HIGH_PAGE_BASE + 0x22,
	IP6232_VSET_REG_LDO_REG3	= IP6232_HIGH_PAGE_BASE + 0x23,
	IP6232_VSET_REG_LDO_REG4	= IP6232_HIGH_PAGE_BASE + 0x24,
	IP6232_VSET_REG_LDO_REG5	= IP6232_HIGH_PAGE_BASE + 0x25,
	IP6232_VSET_REG_LDO_REG6	= IP6232_HIGH_PAGE_BASE + 0x26,
	IP6232_VSET_REG_LDO_REG7	= IP6232_HIGH_PAGE_BASE + 0x27,
	IP6232_VSET_REG_LDO_REG8	= IP6232_HIGH_PAGE_BASE + 0x27, /* 4bit, shares 0x127 */
	IP6232_VSET_REG_LDO_REG9	= IP6232_HIGH_PAGE_BASE + 0x28,
	IP6232_VSET_REG_LDO_REG10	= IP6232_HIGH_PAGE_BASE + 0x29,
	IP6232_VSET_REG_LDO_REG11	= IP6232_HIGH_PAGE_BASE + 0x2A,
};

/*
 * Logical IRQ numbers: one row per virtual IRQ in the MFD core's
 * ip6232_irq_map table, where each row is fully self-describing
 * (pending register W1C, mask register 1 = masked, bit in each).
 * The enum order is the regmap-irq hwirq key and the map table index;
 * do not reorder casually. Sub-devices consume the mapped virtual IRQs
 * through their MFD cell IRQ resources (platform_get_irq(), index ==
 * the resource position within the cell).
 */
enum ip6232_irq {
	/* power key: short (IT, 0x3D bit1) and long (LP, 0x3D bit0)
	 * press folded into one IRQ; userspace treats them the same,
	 * press duration is resolved by the PMIC LLP/poweroff logic
	 */
	IP6232_IRQ_PWRKEY,

	/* whole-chip over-temperature, TODO-REG */
	IP6232_IRQ_OT,

	/* VSYS (charger input) events, TODO-REG: bit layout */
	IP6232_IRQ_VSYS_PLUGIN,
	IP6232_IRQ_VSYS_PLUGOUT,
	IP6232_IRQ_VSYS_UV,
	IP6232_IRQ_VSYS_OV,

	/* per-channel BUCK undervoltage, TODO-REG: register/bit layout */
	IP6232_IRQ_DCDC1_UV,
	IP6232_IRQ_DCDC2_UV,
	IP6232_IRQ_DCDC3_UV,
	IP6232_IRQ_DCDC4_UV,
	IP6232_IRQ_DCDC5_UV,
	IP6232_IRQ_DCDC6_UV,
	IP6232_IRQ_DCDC7_UV,
	IP6232_IRQ_DCDC8_UV,
	IP6232_IRQ_DCDC9_UV,
	IP6232_IRQ_DCDC10_UV,
	IP6232_IRQ_DCDC11_UV,
	IP6232_IRQ_DCDC12_UV,

	/* per-channel LDO undervoltage, TODO-REG: register/bit layout */
	IP6232_IRQ_LDO1_UV,
	IP6232_IRQ_LDO2_UV,
	IP6232_IRQ_LDO3_UV,
	IP6232_IRQ_LDO4_UV,
	IP6232_IRQ_LDO5_UV,
	IP6232_IRQ_LDO6_UV,
	IP6232_IRQ_LDO7_UV,
	IP6232_IRQ_LDO8_UV,
	IP6232_IRQ_LDO9_UV,
	IP6232_IRQ_LDO10_UV,
	IP6232_IRQ_LDO11_UV,

	IP6232_IRQ_NUM,
};

/**
 * struct ip6232_irq_map - one row per virtual IRQ (enum ip6232_irq).
 * The single source of truth for the IRQ map, shared by the MFD core
 * and sub-device drivers.
 * @name:		log label
 * @pend_reg:		event latch register (W1C)
 * @mask_reg:		gate register (1 = masked)
 * @pend_bit:		event bit(s) in pend_reg
 * @mask_bit:		gate bit(s) in mask_reg, may differ from pend_bit
 */
struct ip6232_irq_map {
	const char *name;
	u8 pend_reg;
	u8 mask_reg;
	u8 pend_bit;
	u8 mask_bit;
};

extern const struct ip6232_irq_map ip6232_irq_map[IP6232_IRQ_NUM];

/**
 * struct ip6232_dev - MFD core device, shared by sub-device drivers
 * @dev:	parent device (the I2C client)
 * @regmap:	page-aware regmap (logical space 0x00~0xFF, 0x100~0x1FF)
 * @irq:	parent interrupt number (PMIC_INT), 0 if not wired
 */
struct ip6232_dev {
	struct device *dev;
	struct regmap *regmap;
	int irq;
	struct regmap_irq_chip_data *irq_data;
};

#endif /* __LINUX_MFD_IP6232_H */
