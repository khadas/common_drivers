// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/printk.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include "ddr_bandwidth.h"
#include <linux/io.h>
#include <linux/slab.h>

/* SC2 dts add offset (0xc0 << 2) */
#define DMC_CMD_FILTER_CTRL3		((0x0042  << 2))

#define DMC_CHAN_STS_OFFSET		((0x0036  << 2))
#define DMC_CHAN_STS_OFFSET_SC2		((0x003c  << 2))  /* SAME C2 */

static unsigned int ots_regs_offset[] __initdata = {
	(0x81 << 2), (0x85 << 2), (0x89 << 2), (0x8d << 2),
	(0x91 << 2), (0x95 << 2), (0x99 << 2), (0x9d << 2),
	(0xa1 << 2), (0xa5 << 2), (0xa9 << 2), (0xad << 2),
	(0xb1 << 2), (0xb5 << 2), (0xb9 << 2), (0xbd << 2),
	(0x61 << 2), (0x65 << 2), (0x69 << 2), (0x6d << 2),
	(0x71 << 2), (0x75 << 2), (0x79 << 2), (0x7d << 2),
};

static unsigned int ots_levels[] __initdata = {
	0x02010201, 0x04020402, 0x06040604, 0x08050805,
	0x0C080C08, 0x120C120C, 0x18131813, 0x1C161C16,
	0x20192019, 0x241C241C, 0x28202820, 0x2C232C23,
	0x30263026, 0x34293429, 0x382C382C, 0x3C2F3C2F
};

static void g12_dmc_port_config(struct ddr_bandwidth *db, int channel, int map_id)
{
	unsigned int val;
	unsigned int rp[MAX_CHANNEL] = {DMC_MON_G12_CTRL1, DMC_MON_G12_CTRL3,
					DMC_MON_G12_CTRL5, DMC_MON_G12_CTRL7};
	unsigned int rs[MAX_CHANNEL] = {DMC_MON_G12_CTRL2, DMC_MON_G12_CTRL4,
					DMC_MON_G12_CTRL6, DMC_MON_G12_CTRL8};
	int port, sub;

	/* clear all port mask */
	if (map_id < 0) {
		writel(0, db->ddr_reg[0] + rp[channel]);
		writel(0, db->ddr_reg[0] + rs[channel]);
		return;
	}

	port = db->port_map_table[map_id].port_id;
	sub = db->port_map_table[map_id].sub_id;

	if (sub < 0) {
		val = readl(db->ddr_reg[0] + rp[channel]);
		val |=  (1 << port);
		writel(val, db->ddr_reg[0] + rp[channel]);
		val = 0xffff;
		writel(val, db->ddr_reg[0] + rs[channel]);
	} else {
		val = (0x1 << port);	/* select major port */
		writel(val, db->ddr_reg[0] + rp[channel]);
		val = readl(db->ddr_reg[0] + rs[channel]);
		val |= (1 << sub);
		writel(val, db->ddr_reg[0] + rs[channel]);
	}
}

static unsigned long g12_get_dmc_freq_quick(struct ddr_bandwidth *db)
{
	unsigned int val;
	unsigned int n, m, od1;
	unsigned int od_div = 0xfff;
	unsigned long freq = 0;

	if (db->cpu_type == DMC_TYPE_C2) {
		if (db->freq_reg) {
			freq = readl(db->freq_reg);
			freq = freq * 1000000;
		}
		return freq / 2;
	}

	val = readl(db->pll_reg);
	val = val & 0xfffff;
	switch ((val >> 16) & 7) {
	case 0:
		od_div = 2;
		break;

	case 1:
		od_div = 3;
		break;

	case 2:
		od_div = 4;
		break;

	case 3:
		od_div = 6;
		break;

	case 4:
		od_div = 8;
		break;

	default:
		break;
	}

	m = val & 0x1ff;
	n = ((val >> 10) & 0x1f);
	od1 = (((val >> 19) & 0x1)) == 1 ? 2 : 1;
	freq = DEFAULT_XTAL_FREQ / 1000;	/* avoid overflow */
	if (n)
		freq = ((((freq * m) / n) >> od1) / od_div) * 1000;

	db->dmc_freq = freq;
	db->ddr_freq = freq * 2;

	return freq;
}

static void g12_dmc_bandwidth_enable(struct ddr_bandwidth *db)
{
	unsigned int val;

	/* enable all channel */
	val =  (db->mode ? BIT(31) : 0) |	/* enable bit */
	       (0x01 << 20) |	/* use timer  */
	       (0x0f <<  0);

	val |= (readl(db->ddr_reg[0] + DMC_MON_G12_CTRL0) & ~BIT(31));
	writel(val, db->ddr_reg[0] + DMC_MON_G12_CTRL0);
}

static void g12_dmc_bandwidth_init(struct ddr_bandwidth *db)
{
	unsigned int i;

	/* set timer trigger clock_cnt */
	writel(db->clock_count, db->ddr_reg[0] + DMC_MON_G12_TIMER);
	g12_dmc_bandwidth_enable(db);

	for (i = 0; i < db->channels; i++) {
		if (!ddr_get_ch_set_num(i))
			g12_dmc_port_config(db, i, -1);
	}
}

static void g12_read_grant(struct ddr_bandwidth *db, struct ddr_grant *dg,
			   struct ddr_grant *dg_perf)
{
	unsigned int reg, i;

	/*
	 * get total bytes by each channel, each cycle 16 bytes;
	 */
	dg->all_grant = readl(db->ddr_reg[0] + DMC_MON_G12_ALL_GRANT_CNT);
	dg->all_req   = readl(db->ddr_reg[0] + DMC_MON_G12_ALL_REQ_CNT);
	dg->all_grant *= 16;
	dg->all_req   *= 16;
	for (i = 0; i < db->channels; i++) {
		reg = DMC_MON_G12_ONE_GRANT_CNT + (i << 2);
		dg->channel_grant[i] = readl(db->ddr_reg[0] + reg) * 16;
	}
}

static int g12_handle_irq(struct ddr_bandwidth *db, struct ddr_grant *dg)
{
	unsigned int val;
	int ret = -1;

	val = readl(db->ddr_reg[0] + DMC_MON_G12_CTRL0);
	if (val & DMC_QOS_IRQ) {
		g12_read_grant(db, dg, NULL);
		/* clear irq flags */
		g12_dmc_bandwidth_enable(db);

		ret = 0;
	}
	return ret;
}

#if DDR_BANDWIDTH_DEBUG
static int g12_dump_reg(struct ddr_bandwidth *db, char *buf)
{
	int s = 0, i;
	unsigned int r;

	for (i = 0; i < 9; i++) {
		r  = readl(db->ddr_reg[0] + (DMC_MON_G12_CTRL0 + (i << 2)));
		s += sprintf(buf + s, "DMC_MON_CTRL%d:        %08x\n", i, r);
	}
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_ALL_REQ_CNT);
	s += sprintf(buf + s, "DMC_MON_ALL_REQ_CNT:  %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_ALL_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_ALL_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_ONE_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_ONE_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_SEC_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_SEC_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_THD_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_THD_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_FOR_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_FOR_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_G12_TIMER);
	s += sprintf(buf + s, "DMC_MON_TIMER:        %08x\n", r);

	return s;
}
#endif

static int __init outstanding_init(struct ddr_bandwidth *db)
{
	int i;
	size_t count;

	if (db->cpu_type == DMC_TYPE_C1 || db->cpu_type == DMC_TYPE_C2) {
		pr_info("soc not support outstanding\n");
		return 0;
	}

	db->bus_num = ARRAY_SIZE(ots_regs_offset);
	db->ost.levels.count = ARRAY_SIZE(ots_levels);

	count = db->ost.levels.count * sizeof(unsigned int);
	count += db->bus_num * sizeof(struct outstanding_reg);
	db->ost.levels.value = kzalloc(count, GFP_KERNEL);
	if (!db->ost.levels.value) {
		kfree(db->ost.levels.value);
		db->bus_num = 0;
		db->ost.levels.count = 0;
		return -ENOMEM;
	}
	db->ost.regs = (struct outstanding_reg *)(db->ost.levels.value + db->ost.levels.count);

	for (i = 0; i < db->ost.levels.count; i++)
		db->ost.levels.value[i] = ots_levels[i];

	for (i = 0; i < db->bus_num; i++) {
		db->ost.regs[i].offset = ots_regs_offset[i];
		db->ost.regs[i].def_val = readl(db->ddr_reg[0] + db->ost.regs[i].offset);
		if (db->ost.levels.cur_level >= 0 && db->ost.levels.count) {
			writel(db->ost.levels.value[db->ost.levels.cur_level],
				db->ddr_reg[0] + db->ost.regs[i].offset);
		}
	}

	return 0;
}

static int outstanding_set(struct ddr_bandwidth *db, int bus, int value)
{
	unsigned int off;

	if (bus > db->bus_num)
		return -1;

	if (!db->ost.regs)
		return -1;

	if (db->cpu_type == DMC_TYPE_SC2)
		off = db->ost.regs[bus].offset - (0x30 << 2);
	else
		off = db->ost.regs[bus].offset;

	if (value == -1)
		writel(db->ost.regs[bus].def_val, db->ddr_reg[0] + off);
	else
		writel(value, db->ddr_reg[0] + off);

	return 0;
}

static int outstanding_get(struct ddr_bandwidth *db, int bus)
{
	unsigned int off;

	if (bus > db->bus_num)
		return -1;

	if (!db->ost.regs)
		return -1;

	if (db->cpu_type == DMC_TYPE_SC2)
		off = db->ost.regs[bus].offset - (0x30 << 2);
	else
		off = db->ost.regs[bus].offset;

	return readl(db->ddr_reg[0] + off);
}

static int outstanding_handle(struct ddr_bandwidth *db, int bus,
					int value, enum outstanding_type type)
{
	int ret = 0;

	switch (type) {
	case OUTSTANDING_SET:
		ret = outstanding_set(db, bus, value);
		break;
	case OUTSTANDING_GET:
		ret = outstanding_get(db, bus);
		break;
	default:
		break;
	}
	return ret;
}

static int dmc_buf_level_handle(struct ddr_bandwidth *db, u32 *val,
				enum property_type type, int rw)
{
	unsigned int offset = DMC_CMD_FILTER_CTRL3;

	if (db->cpu_type == DMC_TYPE_SC2)
		offset -= 0xc0;

	switch (type) {
	case WBUF_EMPTY:
		all_dmc_reg_field_access(db, val, rw, offset, 31, 1);
		break;
	case WBUF_H:
		all_dmc_reg_field_access(db, val, rw, offset, 26, 5);
		break;
	case WBUF_M:
		all_dmc_reg_field_access(db, val, rw, offset, 21, 5);
		break;
	case WBUF_L:
		all_dmc_reg_field_access(db, val, rw, offset, 16, 5);
		break;
	case RBUF_H:
		all_dmc_reg_field_access(db, val, rw, offset, 10, 5);
		break;
	case RBUF_M:
		all_dmc_reg_field_access(db, val, rw, offset, 5, 5);
		break;
	case RBUF_L:
		all_dmc_reg_field_access(db, val, rw, offset, 0, 5);
		break;
	default:
		break;
	}

	return 0;
}

static int property_access(struct ddr_bandwidth *db, u64 *val,
			   enum property_type type, int rw)
{
	if (type >= WBUF_EMPTY && type <= RBUF_L)
		return dmc_buf_level_handle(db, (u32 *)val, type, rw);

	return -1;
}

#define AM_REGISTER_COUNT		((4 << 2))
#define SIDE_BAND_REG			((2 << 2))
#define SIDE_BAND_BLOCK_ENABLE		31
#define BUS_COUNT			24
static int side_band(struct ddr_bandwidth *db, unsigned char dmc, unsigned char bus)
{
	int i;
	u32 val;
	unsigned int reg;

	if (db->cpu_type == DMC_TYPE_SC2)
		reg = (0x30 << 2) + AM_REGISTER_COUNT * (bus - 16) + SIDE_BAND_REG;
	else
		reg = DMC_AM0_CHAN_CTRL + AM_REGISTER_COUNT * (bus - 16) + SIDE_BAND_REG;

	if (db->dmc_bus[dmc].bus[bus].side_band.flags) {
		u32 val0 = 0;

		for (i = 0, val = 0; i < db->dmc_bus[dmc].bus[bus].side_band.block_num; i++)
			val |= 1 << db->dmc_bus[dmc].bus[bus].side_band.block_bus[i];

		if (db->dmc_bus[dmc].bus[bus].side_band.rw & 1)
			all_dmc_reg_field_access(db, &val, WRITE, reg, 0, BUS_COUNT);
		else
			all_dmc_reg_field_access(db, &val0, WRITE, reg, 0, BUS_COUNT);
		if (db->dmc_bus[dmc].bus[bus].side_band.rw & 2)
			all_dmc_reg_field_access(db, &val, WRITE, reg + 4, 0, BUS_COUNT);
		else
			all_dmc_reg_field_access(db, &val0, WRITE, reg + 4, 0, BUS_COUNT);

		val = 1;
		all_dmc_reg_field_access(db, &val, WRITE, reg, SIDE_BAND_BLOCK_ENABLE, 1);
	} else {
		val = 0;
		all_dmc_reg_field_access(db, &val, WRITE, reg, SIDE_BAND_BLOCK_ENABLE, 1);
		all_dmc_reg_field_access(db, &val, WRITE, reg, 0, BUS_COUNT);
		all_dmc_reg_field_access(db, &val, WRITE, reg + 4, 0, BUS_COUNT);
	}

	return 0;
}

static int __init g12_axi_sts_init(struct ddr_bandwidth *db)
{
	if (db->cpu_type == DMC_TYPE_C2)
		return ddr_axi_sts_alloc(db, DMC_CHAN_STS_OFFSET_SC2, NULL, 0);
	else if (db->cpu_type == DMC_TYPE_SC2)
		return ddr_axi_sts_alloc(db, DMC_CHAN_STS_OFFSET_SC2 - 0xc0, NULL, 0);
	else
		return ddr_axi_sts_alloc(db, DMC_CHAN_STS_OFFSET, NULL, 0);
}

struct ddr_bandwidth_ops g12_ddr_bw_ops = {
	.init             = g12_dmc_bandwidth_init,
	.config_port      = g12_dmc_port_config,
	.get_freq         = g12_get_dmc_freq_quick,
	.handle_irq       = g12_handle_irq,
	.read_grant       = g12_read_grant,
	.bandwidth_enable = g12_dmc_bandwidth_enable,
	.outstanding_init = outstanding_init,
	.outstanding      = outstanding_handle,
#if DDR_BANDWIDTH_DEBUG
	.dump_reg         = g12_dump_reg,
#endif
	.property_access  = property_access,
	.side_band	  = side_band,
	.axi_sts_init     = g12_axi_sts_init,
};
