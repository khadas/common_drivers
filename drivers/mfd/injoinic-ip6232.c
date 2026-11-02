// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/err.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/mfd/core.h>
#include <linux/mfd/injoinic-ip6232.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/regmap.h>
#include <linux/slab.h>

/*
 * IP6232 page handling. The bus is 8-bit; PAGE_SEL (0xFF) banks the
 * map into PAGE1 (low, 0x00~0xFE, PAGE_SEL=0x00) and PAGE2 (high,
 * 0x100~0x1FF, PAGE_SEL=0x0A). Only the LDO VSET registers live on
 * PAGE2; everything else (BUCK VSET/EN, LDO EN, ...) is on PAGE1, and
 * the BUCK/DVFS path is the hot path.
 *
 * We keep the chip on PAGE1 by default and only bounce to PAGE2 around
 * a high-page access (switch -> access -> switch back), so the frequent
 * low-page accesses issue no PAGE_SEL write at all.
 *
 * This is done with custom reg_read/reg_write callbacks (bus == NULL)
 * rather than regmap range support: the range path writes the selector
 * through an internal read-modify-write that skips the write when the
 * value read back equals the new selector. Reading 0xFF on this part
 * always returns 0, so the low-page selector (0x00) would be skipped and
 * the chip left on PAGE2, corrupting following low-page reads. Doing the
 * switch in the callbacks (which run under the regmap lock, so the
 * switch and the access are atomic) avoids that entirely.
 *
 * The flat logical map is identical to the physical one: low page =
 * bus addr (0x00~0xFF), high page = IP6232_HIGH_PAGE_BASE (0x100) +
 * page offset (LDO VSET bus 0x124 -> logical 0x124).
 */
static int ip6232_reg_write(void *context, unsigned int reg, unsigned int val)
{
	struct i2c_client *client = context;
	int ret;

	if (reg >= IP6232_HIGH_PAGE_BASE) {
		ret = i2c_smbus_write_byte_data(client, IP6232_REG_PAGE_SEL,
						IP6232_PAGE_HIGH);
		if (ret < 0)
			return ret;

		ret = i2c_smbus_write_byte_data(client,
					(reg - IP6232_HIGH_PAGE_BASE) & 0xFF,
					val);
		i2c_smbus_write_byte_data(client, IP6232_REG_PAGE_SEL,
					  IP6232_PAGE_LOW);
		return ret;
	}

	return i2c_smbus_write_byte_data(client, reg & 0xFF, val);
}

static int ip6232_reg_read(void *context, unsigned int reg, unsigned int *val)
{
	struct i2c_client *client = context;
	int ret;

	if (reg >= IP6232_HIGH_PAGE_BASE) {
		ret = i2c_smbus_write_byte_data(client, IP6232_REG_PAGE_SEL,
						IP6232_PAGE_HIGH);
		if (ret < 0)
			return ret;

		ret = i2c_smbus_read_byte_data(client,
					(reg - IP6232_HIGH_PAGE_BASE) & 0xFF);
		i2c_smbus_write_byte_data(client, IP6232_REG_PAGE_SEL,
					  IP6232_PAGE_LOW);
	} else {
		ret = i2c_smbus_read_byte_data(client, reg & 0xFF);
	}

	if (ret < 0)
		return ret;

	*val = ret;
	return 0;
}

static const struct regmap_config ip6232_regmap_config = {
	.name		= "ip6232",
	.reg_bits	= 8,
	.val_bits	= 8,
	.max_register	= IP6232_REG_MAX,
	.reg_read	= ip6232_reg_read,
	.reg_write	= ip6232_reg_write,
	.cache_type	= REGCACHE_NONE,
};

/*
 * Interrupt controller. The PMIC ORs every interrupt source onto the
 * single open-drain INT line. ip6232_irq_map (declared in the MFD
 * header, shared with sub-device drivers) is the single source of
 * truth: one row per virtual IRQ (enum ip6232_irq) with its pending
 * register (W1C), mask register (1 = masked) and the event bit(s) in
 * each. pend_bit and mask_bit are tracked independently: the pending
 * and mask register layouts are not assumed to match. Several rows may
 * share one register (e.g. the 12 BUCK channels in two status
 * registers), which is why the bits field exists per row. Layout is
 * per the IP6232 datasheet V1.10 sections 9.2.29~9.2.38.
 *
 * regmap-irq keys each IRQ on its enum value (hwirq = table index,
 * reg_offset = same index); get_irq_reg() resolves the status/ack
 * register and handle_mask_sync() writes the mask register, both by
 * table lookup. regmap-irq owns the parent INT IRQ and dispatches one
 * virtual IRQ per row to the sub-device drivers.
 */
const struct ip6232_irq_map ip6232_irq_map[IP6232_IRQ_NUM] = {
	/* power key: short (IT, bit1) and long (LP, bit0) press folded
	 * into one IRQ; the live key state (0x3C bit7) tells press from
	 * release, press duration is handled by the PMIC LLP logic.
	 * pend covers both flags; mask keeps the same pair.
	 */
	[IP6232_IRQ_PWRKEY] = {
		.name		= "pwrkey",
		.pend_reg	= 0x3D,		/* PWRONOFF_INT_PENDING */
		.mask_reg	= 0x34,		/* PMU_INT_MASK */
		.pend_bit	= BIT(0) | BIT(1),	/* LP | IT */
		.mask_bit	= BIT(0) | BIT(1),
	},

	/*
	 * Whole-chip over-temperature (0x3D bit3, mask 0x34 bit3).
	 */
	[IP6232_IRQ_OT] = {
		.name		= "ot",
		.pend_reg	= 0x3D,
		.mask_reg	= 0x34,
		.pend_bit	= BIT(2) | BIT(3),
		.mask_bit	= BIT(2) | BIT(3),
	},

	/*
	 * VSYS (charger input) events: pending in 0x3D, mask in 0x34;
	 * the pending and mask banks are wired per-event, not per-bank.
	 */
	[IP6232_IRQ_VSYS_PLUGIN] = {
		.name		= "vsys-plugin",
		.pend_reg	= 0x3D,
		.mask_reg	= 0x34,
		.pend_bit	= BIT(7),
		.mask_bit	= BIT(7),
	},
	[IP6232_IRQ_VSYS_PLUGOUT] = {
		.name		= "vsys-plugout",
		.pend_reg	= 0x3D,
		.mask_reg	= 0x34,
		.pend_bit	= BIT(6),
		.mask_bit	= BIT(6),
	},
	[IP6232_IRQ_VSYS_UV] = {
		.name		= "vsys-uv",
		.pend_reg	= 0x3D,
		.mask_reg	= 0x34,
		.pend_bit	= BIT(5),
		.mask_bit	= BIT(5),
	},
	[IP6232_IRQ_VSYS_OV] = {
		.name		= "vsys-ov",
		.pend_reg	= 0x3D,
		.mask_reg	= 0x34,
		.pend_bit	= BIT(4),
		.mask_bit	= BIT(4),
	},

	/*
	 * Per-channel BUCK undervoltage: pending DC1~8 in 0x39,
	 * DC9~12 in 0x3A; masks mirror the same layout (0x35/0x36).
	 */
	[IP6232_IRQ_DCDC1_UV] = {
		.name		= "dcdc1-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(0),
		.mask_bit	= BIT(0),
	},
	[IP6232_IRQ_DCDC2_UV] = {
		.name		= "dcdc2-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(1),
		.mask_bit	= BIT(1),
	},
	[IP6232_IRQ_DCDC3_UV] = {
		.name		= "dcdc3-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(2),
		.mask_bit	= BIT(2),
	},
	[IP6232_IRQ_DCDC4_UV] = {
		.name		= "dcdc4-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(3),
		.mask_bit	= BIT(3),
	},
	[IP6232_IRQ_DCDC5_UV] = {
		.name		= "dcdc5-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(4),
		.mask_bit	= BIT(4),
	},
	[IP6232_IRQ_DCDC6_UV] = {
		.name		= "dcdc6-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(5),
		.mask_bit	= BIT(5),
	},
	[IP6232_IRQ_DCDC7_UV] = {
		.name		= "dcdc7-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(6),
		.mask_bit	= BIT(6),
	},
	[IP6232_IRQ_DCDC8_UV] = {
		.name		= "dcdc8-uv",
		.pend_reg	= 0x39,
		.mask_reg	= 0x35,
		.pend_bit	= BIT(7),
		.mask_bit	= BIT(7),
	},
	[IP6232_IRQ_DCDC9_UV] = {
		.name		= "dcdc9-uv",
		.pend_reg	= 0x3A,
		.mask_reg	= 0x36,
		.pend_bit	= BIT(0),
		.mask_bit	= BIT(0),
	},
	[IP6232_IRQ_DCDC10_UV] = {
		.name		= "dcdc10-uv",
		.pend_reg	= 0x3A,
		.mask_reg	= 0x36,
		.pend_bit	= BIT(1),
		.mask_bit	= BIT(1),
	},
	[IP6232_IRQ_DCDC11_UV] = {
		.name		= "dcdc11-uv",
		.pend_reg	= 0x3A,
		.mask_reg	= 0x36,
		.pend_bit	= BIT(2),
		.mask_bit	= BIT(2),
	},
	[IP6232_IRQ_DCDC12_UV] = {
		.name		= "dcdc12-uv",
		.pend_reg	= 0x3A,
		.mask_reg	= 0x36,
		.pend_bit	= BIT(3),
		.mask_bit	= BIT(3),
	},

	/*
	 * Per-channel LDO undervoltage (SCP): pending LDO1~8 in 0x3B,
	 * LDO9~11 in 0x3C; masks mirror the same layout (0x37/0x38).
	 */
	[IP6232_IRQ_LDO1_UV] = {
		.name		= "ldo1-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(0),
		.mask_bit	= BIT(0),
	},
	[IP6232_IRQ_LDO2_UV] = {
		.name		= "ldo2-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(1),
		.mask_bit	= BIT(1),
	},
	[IP6232_IRQ_LDO3_UV] = {
		.name		= "ldo3-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(2),
		.mask_bit	= BIT(2),
	},
	[IP6232_IRQ_LDO4_UV] = {
		.name		= "ldo4-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(3),
		.mask_bit	= BIT(3),
	},
	[IP6232_IRQ_LDO5_UV] = {
		.name		= "ldo5-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(4),
		.mask_bit	= BIT(4),
	},
	[IP6232_IRQ_LDO6_UV] = {
		.name		= "ldo6-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(5),
		.mask_bit	= BIT(5),
	},
	[IP6232_IRQ_LDO7_UV] = {
		.name		= "ldo7-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(6),
		.mask_bit	= BIT(6),
	},
	[IP6232_IRQ_LDO8_UV] = {
		.name		= "ldo8-uv",
		.pend_reg	= 0x3B,
		.mask_reg	= 0x37,
		.pend_bit	= BIT(7),
		.mask_bit	= BIT(7),
	},
	[IP6232_IRQ_LDO9_UV] = {
		.name		= "ldo9-uv",
		.pend_reg	= 0x3C,
		.mask_reg	= 0x38,
		.pend_bit	= BIT(0),
		.mask_bit	= BIT(0),
	},
	[IP6232_IRQ_LDO10_UV] = {
		.name		= "ldo10-uv",
		.pend_reg	= 0x3C,
		.mask_reg	= 0x38,
		.pend_bit	= BIT(1),
		.mask_bit	= BIT(1),
	},
	[IP6232_IRQ_LDO11_UV] = {
		.name		= "ldo11-uv",
		.pend_reg	= 0x3C,
		.mask_reg	= 0x38,
		.pend_bit	= BIT(2),
		.mask_bit	= BIT(2),
	},
};

/*
 * Dump every mapped pending register on INT: rows can share a
 * register, so collect the unique set first.
 */
static int ip6232_irq_pre_irq(void *irq_drv_data)
{
	struct regmap *regmap = irq_drv_data;
	unsigned int reg, val;
	int ret, reg_err = 0;

	/* dump every pending bank once, before the ack wipes them */
	for (reg = IP6232_REG_INT_PENDING_FIRST;
	     reg <= IP6232_REG_INT_PENDING_LAST; reg++) {
		ret = regmap_read(regmap, reg, &val);
		if (ret < 0) {
			reg_err = reg_err ?: ret;
			continue;
		}
		if (val)
			dev_info(regmap_get_device(regmap),
				 "int pending 0x%02x = 0x%02x\n", reg, val);
	}

	return reg_err;
}

/*
 * IRQ register banks. A regmap-irq reg_offset is a register window:
 * all IRQs of one window share one status_buf/mask_buf slot, and the
 * pending and mask banks pair up 1:1 on the IP6232 (datasheet
 * 9.2.29~9.2.38). index is the window number, not the event id.
 */
static const struct ip6232_irq_bank {
	u8 pend_reg;
	u8 mask_reg;
} ip6232_irq_banks[] = {
	{ 0x3D, 0x34 },	/* PMU: pwrkey, OT, VSYS */
	{ 0x39, 0x35 },	/* DCDC1~8 UVP */
	{ 0x3A, 0x36 },	/* DCDC9~12 UVP */
	{ 0x3B, 0x37 },	/* LDO1~8 SCP */
	{ 0x3C, 0x38 },	/* LDO9~11 SCP (bit7 = live PWRKEY state) */
};

#define IP6232_BANK_PMU		0
#define IP6232_BANK_DCDC0	1
#define IP6232_BANK_DCDC1	2
#define IP6232_BANK_LDO0	3
#define IP6232_BANK_LDO1	4

static unsigned int ip6232_get_irq_reg(struct regmap_irq_chip_data *data,
				       unsigned int base, int index)
{
	/*
	 * Both status and ack resolve to the pending register of the
	 * indexed window. Mask registers are handled by
	 * handle_mask_sync().
	 */
	return ip6232_irq_banks[index].pend_reg;
}

static int ip6232_irq_mask_sync(int index, unsigned int mask_buf_def,
				unsigned int mask_buf, void *irq_drv_data)
{
	struct regmap *regmap = irq_drv_data;
	u8 reg = ip6232_irq_banks[index].mask_reg;

	/*
	 * regmap-irq mask_buf: 1 = masked (irq disabled). IP6232 mask
	 * registers are also 1 = masked, so the window's mask_buf maps
	 * 1:1 onto the gate register. mask_buf_def carries the OR of
	 * every IRQ bit in the window, keeping the write confined to
	 * implemented bits (the reserved bits stay untouched).
	 */
	if (!mask_buf_def)
		return 0;

	return regmap_update_bits(regmap, reg, mask_buf_def,
				  mask_buf & mask_buf_def);
}

/*
 * regmap-irq view of the map: one entry per event, keyed on the enum
 * id. reg_offset selects the register window (ip6232_irq_banks[]) and
 * .mask is the event bit in that window; the core ANDs the window
 * status with it for dispatch and ORs it into the window mask_buf.
 */
static const struct regmap_irq ip6232_regmap_irqs[IP6232_IRQ_NUM] = {
	[IP6232_IRQ_PWRKEY] = {
		.reg_offset = IP6232_BANK_PMU,
		.mask = ip6232_irq_map[IP6232_IRQ_PWRKEY].pend_bit,
	},
	[IP6232_IRQ_OT] = {
		.reg_offset = IP6232_BANK_PMU,
		.mask = ip6232_irq_map[IP6232_IRQ_OT].pend_bit,
	},
	[IP6232_IRQ_VSYS_PLUGIN] = {
		.reg_offset = IP6232_BANK_PMU,
		.mask = ip6232_irq_map[IP6232_IRQ_VSYS_PLUGIN].pend_bit,
	},
	[IP6232_IRQ_VSYS_PLUGOUT] = {
		.reg_offset = IP6232_BANK_PMU,
		.mask = ip6232_irq_map[IP6232_IRQ_VSYS_PLUGOUT].pend_bit,
	},
	[IP6232_IRQ_VSYS_UV] = {
		.reg_offset = IP6232_BANK_PMU,
		.mask = ip6232_irq_map[IP6232_IRQ_VSYS_UV].pend_bit,
	},
	[IP6232_IRQ_VSYS_OV] = {
		.reg_offset = IP6232_BANK_PMU,
		.mask = ip6232_irq_map[IP6232_IRQ_VSYS_OV].pend_bit,
	},
	[IP6232_IRQ_DCDC1_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC1_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC2_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC2_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC3_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC3_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC4_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC4_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC5_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC5_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC6_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC6_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC7_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC7_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC8_UV] = {
		.reg_offset = IP6232_BANK_DCDC0,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC8_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC9_UV] = {
		.reg_offset = IP6232_BANK_DCDC1,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC9_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC10_UV] = {
		.reg_offset = IP6232_BANK_DCDC1,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC10_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC11_UV] = {
		.reg_offset = IP6232_BANK_DCDC1,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC11_UV].pend_bit,
	},
	[IP6232_IRQ_DCDC12_UV] = {
		.reg_offset = IP6232_BANK_DCDC1,
		.mask = ip6232_irq_map[IP6232_IRQ_DCDC12_UV].pend_bit,
	},
	[IP6232_IRQ_LDO1_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO1_UV].pend_bit,
	},
	[IP6232_IRQ_LDO2_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO2_UV].pend_bit,
	},
	[IP6232_IRQ_LDO3_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO3_UV].pend_bit,
	},
	[IP6232_IRQ_LDO4_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO4_UV].pend_bit,
	},
	[IP6232_IRQ_LDO5_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO5_UV].pend_bit,
	},
	[IP6232_IRQ_LDO6_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO6_UV].pend_bit,
	},
	[IP6232_IRQ_LDO7_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO7_UV].pend_bit,
	},
	[IP6232_IRQ_LDO8_UV] = {
		.reg_offset = IP6232_BANK_LDO0,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO8_UV].pend_bit,
	},
	[IP6232_IRQ_LDO9_UV] = {
		.reg_offset = IP6232_BANK_LDO1,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO9_UV].pend_bit,
	},
	[IP6232_IRQ_LDO10_UV] = {
		.reg_offset = IP6232_BANK_LDO1,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO10_UV].pend_bit,
	},
	[IP6232_IRQ_LDO11_UV] = {
		.reg_offset = IP6232_BANK_LDO1,
		.mask = ip6232_irq_map[IP6232_IRQ_LDO11_UV].pend_bit,
	},
};

/*
 * status_base/ack_base are dummies: every status/ack access goes
 * through get_irq_reg(), which returns the window's pending register;
 * masks go through handle_mask_sync(), which writes the window's mask
 * register.
 */
static struct regmap_irq_chip ip6232_irq_chip = {
	.name		= "ip6232",
	.status_base	= 0x3D,
	.ack_base	= 0x3D,
	.use_ack	= 1,
	.init_ack_masked = true,
	.num_regs	= ARRAY_SIZE(ip6232_irq_banks),
	.irqs		= ip6232_regmap_irqs,
	.num_irqs	= ARRAY_SIZE(ip6232_regmap_irqs),
	.handle_pre_irq	= ip6232_irq_pre_irq,
	.handle_mask_sync = ip6232_irq_mask_sync,
	.get_irq_reg	= ip6232_get_irq_reg,
};

/* MFD cells. The regulators cell carries no of_compatible so it
 * inherits the parent node and keeps the existing "regulators"
 * subnode layout (regulator_of_get_top_dev_node resolves against
 * the PMIC node). The pwrkey cell is gated on its subnode presence.
 * IRQ resources hold regmap-irq hwirqs (enum ip6232_irq).
 * mfd_add_devices() maps them when the irq domain is passed in.
 */
static struct mfd_cell ip6232_mfd_cells[] = {
	{
		.name = "ip6232-regulator",
	},
	{
		.name = "ip6232-pwrkey",
		.of_compatible = "injoinic,ip6232-pwrkey",
	},
};

static const struct resource ip6232_pwrkey_res_tmpl[] = {
	DEFINE_RES_IRQ(IP6232_IRQ_PWRKEY),
};

static const struct resource ip6232_regulator_res_tmpl[] = {
	/*
	 * Starts at IP6232_IRQ_OT and runs to the end of the enum in
	 * order, so a cell resource index i maps to event id
	 * IP6232_IRQ_OT + i (see the regulator driver).
	 */
	DEFINE_RES_IRQ(IP6232_IRQ_OT),
	DEFINE_RES_IRQ(IP6232_IRQ_VSYS_PLUGIN),
	DEFINE_RES_IRQ(IP6232_IRQ_VSYS_PLUGOUT),
	DEFINE_RES_IRQ(IP6232_IRQ_VSYS_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_VSYS_OV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC1_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC2_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC3_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC4_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC5_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC6_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC7_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC8_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC9_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC10_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC11_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_DCDC12_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO1_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO2_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO3_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO4_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO5_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO6_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO7_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO8_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO9_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO10_UV),
	DEFINE_RES_IRQ(IP6232_IRQ_LDO11_UV),
};

static int ip6232_i2c_probe(struct i2c_client *client)
{
	struct ip6232_dev *ip6232;
	int ret;

	ip6232 = devm_kzalloc(&client->dev, sizeof(*ip6232), GFP_KERNEL);
	if (!ip6232)
		return -ENOMEM;

	ip6232->dev = &client->dev;
	ip6232->irq = client->irq;

	/* Start on PAGE1 so the low-page (hot) path needs no switch. */
	ret = i2c_smbus_write_byte_data(client, IP6232_REG_PAGE_SEL,
					IP6232_PAGE_LOW);
	if (ret < 0) {
		dev_err(&client->dev, "failed to set PAGE1: %d\n", ret);
		return ret;
	}

	ip6232->regmap = devm_regmap_init(&client->dev, NULL, client,
					  &ip6232_regmap_config);
	if (IS_ERR(ip6232->regmap)) {
		ret = PTR_ERR(ip6232->regmap);
		dev_err(&client->dev, "failed to init regmap: %d\n", ret);
		return ret;
	}

	i2c_set_clientdata(client, ip6232);

	/* regmap-irq owns the parent INT: dump, mask sync and W1C ack are
	 * handled here; sub-devices request the mapped virtual IRQs.
	 * Boards without the PMIC_INT wiring skip it entirely and the
	 * sub-device drivers fall back to polling.
	 */
	if (client->irq > 0) {
		ip6232_irq_chip.irq_drv_data = ip6232->regmap;
		ret = devm_regmap_add_irq_chip(&client->dev, ip6232->regmap,
					       client->irq, IRQF_ONESHOT, 0,
					       &ip6232_irq_chip,
					       &ip6232->irq_data);
		if (ret) {
			dev_err(&client->dev, "failed to add IRQ chip: %d\n",
				ret);
			return ret;
		}

		/* hwirq in the resource; mfd_add_devices() maps it. */
		ip6232_mfd_cells[0].resources = ip6232_regulator_res_tmpl;
		ip6232_mfd_cells[0].num_resources =
			ARRAY_SIZE(ip6232_regulator_res_tmpl);
		ip6232_mfd_cells[1].resources = ip6232_pwrkey_res_tmpl;
		ip6232_mfd_cells[1].num_resources =
			ARRAY_SIZE(ip6232_pwrkey_res_tmpl);
	}

	ret = devm_mfd_add_devices(&client->dev, PLATFORM_DEVID_NONE,
				   ip6232_mfd_cells,
				   ARRAY_SIZE(ip6232_mfd_cells),
				   NULL, 0,
				   ip6232->irq_data ?
				   regmap_irq_get_domain(ip6232->irq_data) :
				   NULL);
	if (ret) {
		dev_err(&client->dev, "failed to add MFD cells: %d\n", ret);
		return ret;
	}

	return 0;
}

static const struct of_device_id ip6232_of_match[] = {
	{ .compatible = "injoinic,ip6232" },
	{ }
};
MODULE_DEVICE_TABLE(of, ip6232_of_match);

static const struct i2c_device_id ip6232_i2c_ids[] = {
	{ "ip6232" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, ip6232_i2c_ids);

static struct i2c_driver ip6232_mfd_driver = {
	.driver = {
		.name = "ip6232",
		.of_match_table = ip6232_of_match,
	},
	.probe = ip6232_i2c_probe,
	.id_table = ip6232_i2c_ids,
};

int __init ip6232_mfd_init(void)
{
	return i2c_add_driver(&ip6232_mfd_driver);
}

void __exit ip6232_mfd_exit(void)
{
	i2c_del_driver(&ip6232_mfd_driver);
}

MODULE_DESCRIPTION("MFD core driver for Injoinic IP6232 PMIC");
MODULE_AUTHOR("Amlogic");
MODULE_LICENSE("GPL v2");
