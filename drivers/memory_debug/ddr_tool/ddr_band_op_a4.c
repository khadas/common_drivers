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

#define DMC_MON_CTRL0			((0x0010  << 2))
#define DMC_MON_TIMER			((0x0011  << 2))
#define DMC_MON_ALL_IDLE_CNT		((0x0012  << 2))
#define DMC_MON_ALL_BW			((0x0013  << 2))
#define DMC_MON_ALL16_BW		((0x0014  << 2))

#define DMC_MON0_CTRL			((0x0018  << 2))
#define DMC_MON0_CTRL1			((0x0019  << 2))
#define DMC_MON0_CTRL2			((0x001a  << 2))
#define DMC_MON0_BW			((0x001b  << 2))

#define DMC_MON1_CTRL			((0x001c  << 2))
#define DMC_MON1_CTRL1			((0x001d  << 2))
#define DMC_MON1_CTRL2			((0x001e  << 2))
#define DMC_MON1_BW			((0x001f  << 2))

#define DMC_MON2_CTRL			((0x0020  << 2))
#define DMC_MON2_CTRL1			((0x0021  << 2))
#define DMC_MON2_CTRL2			((0x0022  << 2))
#define DMC_MON2_BW			((0x0023  << 2))

#define DMC_MON3_CTRL			((0x0024  << 2))
#define DMC_MON3_CTRL1			((0x0025  << 2))
#define DMC_MON3_CTRL2			((0x0026  << 2))
#define DMC_MON3_BW			((0x0027  << 2))

#define DMC_MON4_CTRL			((0x0028  << 2))
#define DMC_MON4_CTRL1			((0x0029  << 2))
#define DMC_MON4_CTRL2			((0x002a  << 2))
#define DMC_MON4_BW			((0x002b  << 2))

#define DMC_MON5_CTRL			((0x002c  << 2))
#define DMC_MON5_CTRL1			((0x002d  << 2))
#define DMC_MON5_CTRL2			((0x002e  << 2))
#define DMC_MON5_BW			((0x002f  << 2))

#define DMC_MON6_CTRL			((0x0030  << 2))
#define DMC_MON6_CTRL1			((0x0031  << 2))
#define DMC_MON6_CTRL2			((0x0032  << 2))
#define DMC_MON6_BW			((0x0033  << 2))

#define DMC_MON7_CTRL			((0x0034  << 2))
#define DMC_MON7_CTRL1			((0x0035  << 2))
#define DMC_MON7_CTRL2			((0x0036  << 2))
#define DMC_MON7_BW			((0x0037  << 2))

#define DMC_CMD_FILTER_CTRL3		((0x0042  << 2))

#define DMC_CHAN_STS_OFFSET		((0x00bc  << 2))
static unsigned int axi_chan_sts_offset[] __initdata = {
	(0xa0 << 2), (0xa1 << 2), (0xa2 << 2), (0xa3 << 2),
	(0xa4 << 2), (0xa5 << 2), (0xa6 << 2), (0xa7 << 2)
};

static void a4_dmc_port_config(struct ddr_bandwidth *db, int channel, int map_id)
{
	unsigned int val;
	unsigned int off = 0;
	int port, sub;

	if (channel < 4)
		off = channel * 16 + DMC_MON0_CTRL;
	else
		off = (channel - 4) * 16 + DMC_MON4_CTRL;

	/* clear all port mask */
	if (map_id < 0) {
		writel(0, db->ddr_reg[0] + off + 4);	/* DMC_MON*_CTRL1 */
		writel(0, db->ddr_reg[0] + off + 8);	/* DMC_MON*_CTRL2 */
		return;
	}

	port = db->port_map_table[map_id].port_id;
	sub = db->port_map_table[map_id].sub_id;

	if (sub < 0) {
		val = readl(db->ddr_reg[0] + off + 4);
		val |=  (1 << port);
		writel(val, db->ddr_reg[0] + off + 4);	/* DMC_MON*_CTRL1 */
		val = 0xffff;
		writel(val, db->ddr_reg[0] + off + 8);	/* DMC_MON*_CTRL2 */
	} else {
		val = (0x1 << port);	/* select major port */
		writel(val, db->ddr_reg[0] + off + 4);
		val = readl(db->ddr_reg[0] + off + 8);
		val |= (1 << sub);
		writel(val, db->ddr_reg[0] + off + 8);
	}
}

static void a4_dmc_range_config(struct ddr_bandwidth *db, int channel,
				unsigned long start, unsigned long end)
{
	unsigned int val;
	unsigned int off = 0;

	if (channel < 4)
		off = channel * 16 + DMC_MON0_CTRL;
	else
		off = (channel - 4) * 16 + DMC_MON4_CTRL;

	val = (start >> 16) | (end & 0xffff0000);
	writel(val, db->ddr_reg[0] + off);			/* DMC_MON*_CTRL */
}

static unsigned long a4_get_dmc_freq_quick(struct ddr_bandwidth *db)
{
	db->ddr_freq = (readl(db->pll_reg) & 0xffff) * 1000000;
	db->dmc_freq = db->ddr_freq >> 1;

	return db->dmc_freq;
}

static void a4_dmc_bandwidth_enable(struct ddr_bandwidth *db)
{
	unsigned int val;

	/* enable all channel */
	val =  (db->mode ? BIT(31) : 0) |	/* enable bit */
	       (0x01 << 20) |	/* use timer  */
	       (0xff <<  0);

	val |= (readl(db->ddr_reg[0] + DMC_MON_CTRL0) & ~BIT(31));
	writel(val, db->ddr_reg[0] + DMC_MON_CTRL0);
}

static void a4_dmc_bandwidth_init(struct ddr_bandwidth *db)
{
	unsigned int i;
	/* set timer trigger clock_cnt */
	writel(db->clock_count, db->ddr_reg[0] + DMC_MON_TIMER);
	a4_dmc_bandwidth_enable(db);

	for (i = 0; i < db->channels; i++) {
		if (!ddr_get_ch_set_num(i))
			a4_dmc_port_config(db, i, -1);
		a4_dmc_range_config(db, i, 0, 0xffffffff);
		db->range[i].start = 0;
		db->range[i].end   = 0xffffffff;
	}
}

static void a4_read_grant(struct ddr_bandwidth *db, struct ddr_grant *dg,
			  struct ddr_grant *dg_perf)
{
	unsigned int i, off;

	/*
	 * get total bytes by each channel, each cycle 16 bytes;
	 */
	dg->all_grant    = readl(db->ddr_reg[0] + DMC_MON_ALL_BW);
	dg->all_grant16  = readl(db->ddr_reg[0] + DMC_MON_ALL16_BW);
	dg->all_grant   *= 16;
	dg->all_grant16 *= 16;
	for (i = 0; i < db->channels; i++) {
		if (i < 4)
			off = i * 16 + DMC_MON0_BW;
		else
			off = (i - 4) * 16 + DMC_MON4_BW;
		dg->channel_grant[i] = readl(db->ddr_reg[0] + off) * 16;
	}
}

static int a4_handle_irq(struct ddr_bandwidth *db, struct ddr_grant *dg)
{
	unsigned int val;
	int ret = -1;

	val = readl(db->ddr_reg[0] + DMC_MON_CTRL0);
	if (val & DMC_QOS_IRQ) {
		a4_read_grant(db, dg, NULL);
		/* clear irq flags */
		a4_dmc_bandwidth_enable(db);

		ret = 0;
	}
	return ret;
}

#if DDR_BANDWIDTH_DEBUG
static int a4_dump_reg(struct ddr_bandwidth *db, char *buf)
{
	int s = 0, i;
	unsigned int r, off;

	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL0);
	s += sprintf(buf + s, "DMC_MON_CTRL0:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_TIMER);
	s += sprintf(buf + s, "DMC_MON_TIMER:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_ALL_IDLE_CNT);
	s += sprintf(buf + s, "DMC_MON_ALL_IDLE_CNT: %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_ALL_BW);
	s += sprintf(buf + s, "DMC_MON_ALL_BW:       %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_ALL16_BW);
	s += sprintf(buf + s, "DMC_MON_ALL16_BW:     %08x\n", r);

	for (i = 0; i < 8; i++) {
		if (i < 4)
			off = i * 16 + DMC_MON0_CTRL;
		else
			off = (i - 4) * 16 + DMC_MON4_CTRL;

		r  = readl(db->ddr_reg[0] + off);
		s += sprintf(buf + s, "DMC_MON%d_CTRL:        %08x\n", i, r);
		r  = readl(db->ddr_reg[0] + off + 4);
		s += sprintf(buf + s, "DMC_MON%d_CTRL1:       %08x\n", i, r);
		r  = readl(db->ddr_reg[0] + off + 8);
		s += sprintf(buf + s, "DMC_MON%d_CTRL2:       %08x\n", i, r);
		r  = readl(db->ddr_reg[0] + off + 12);
		s += sprintf(buf + s, "DMC_MON%d_BW:          %08x\n", i, r);
	}
	return s;
}
#endif

static int dmc_buf_level_handle(struct ddr_bandwidth *db, u32 *val,
				enum property_type type, int rw)
{
	switch (type) {
	case WBUF_EMPTY:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 31, 1);
		break;
	case WBUF_H:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 26, 5);
		break;
	case WBUF_M:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 21, 5);
		break;
	case WBUF_L:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 16, 5);
		break;
	case RBUF_H:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 10, 5);
		break;
	case RBUF_M:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 5, 5);
		break;
	case RBUF_L:
		all_dmc_reg_field_access(db, val, rw, DMC_CMD_FILTER_CTRL3, 0, 5);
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

static int __init a4_axi_sts_init(struct ddr_bandwidth *db)
{
	return ddr_axi_sts_alloc(db, DMC_CHAN_STS_OFFSET,
				 axi_chan_sts_offset, ARRAY_SIZE(axi_chan_sts_offset));
}

struct ddr_bandwidth_ops a4_ddr_bw_ops = {
	.init             = a4_dmc_bandwidth_init,
	.config_port      = a4_dmc_port_config,
	.config_range     = a4_dmc_range_config,
	.get_freq         = a4_get_dmc_freq_quick,
	.handle_irq       = a4_handle_irq,
	.read_grant       = a4_read_grant,
	.bandwidth_enable = a4_dmc_bandwidth_enable,
#if DDR_BANDWIDTH_DEBUG
	.dump_reg         = a4_dump_reg,
#endif
	.property_access  = property_access,
	.axi_sts_init     = a4_axi_sts_init,
};
