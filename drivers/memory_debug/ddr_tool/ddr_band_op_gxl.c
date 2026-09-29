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

#define DMC_CMD_FILTER_CTRL3		((0x0042  << 2))

#define DMC_CHAN_STS_OFFSET		((0x0032  << 2))

static void gxl_dmc_port_config(struct ddr_bandwidth *db, int channel, int map_id)
{
	unsigned int val;
	unsigned int port_reg[MAX_CHANNEL] = {DMC_MON_CTRL1, DMC_MON_CTRL4,
					      DMC_MON_CTRL5, DMC_MON_CTRL6};
	int port, sub;

	/* clear all port mask */
	if (map_id < 0) {
		writel(0, db->ddr_reg[0] + port_reg[channel]);
		return;
	}

	port = db->port_map_table[map_id].port_id;
	sub = db->port_map_table[map_id].sub_id;

	val = readl(db->ddr_reg[0] + port_reg[channel]);
	if (sub < 0) {
		val |= ((1 << (port + 16)) | 0xffff);
	} else {
		val &= ~(0xffffffff);
		val |= (1 << (port + 16)) | (1 << sub);
	}
	writel(val, db->ddr_reg[0] + port_reg[channel]);
}

static unsigned long gxl_get_dmc_freq_quick(struct ddr_bandwidth *db)
{
	unsigned int val;
	unsigned int od, n, m, od1;
	unsigned long freq = 0;

	val  = readl(db->pll_reg);
	od   = (val >>  2) & 0x03;
	m    = (val >>  4) & 0x1ff;
	n    = (val >> 16) & 0x1f;
	od1  = (val >>  0) & 0x03;
	freq = DEFAULT_XTAL_FREQ / 1000;	/* avoid overflow */
	freq = ((freq * m / (n * (1 + od))) >> od1) * 1000;

	db->dmc_freq = freq;
	db->ddr_freq = freq * 2;

	return freq;
}

static void gxl_dmc_bandwidth_enable(struct ddr_bandwidth *db)
{
	unsigned int val;

	/* enable all channel */
	val =  (db->mode ? BIT(31) : 0) |	/* enable bit */
	       (0x01 << 20) |	/* use timer  */
	       (0x0f <<  0);

	val |= (readl(db->ddr_reg[0] + DMC_MON_CTRL2) & ~BIT(31));
	writel(val, db->ddr_reg[0] + DMC_MON_CTRL2);
}

static void gxl_dmc_bandwidth_init(struct ddr_bandwidth *db)
{
	unsigned int i;

	/* set timer trigger clock_cnt */
	writel(db->clock_count, db->ddr_reg[0] + DMC_MON_CTRL3);
	gxl_dmc_bandwidth_enable(db);

	for (i = 0; i < db->channels; i++) {
		if (!ddr_get_ch_set_num(i))
			gxl_dmc_port_config(db, i, -1);
	}
}

static void gxl_read_grant(struct ddr_bandwidth *db, struct ddr_grant *dg,
			   struct ddr_grant *dg_perf)
{
	unsigned int reg, i;

	dg->all_grant = readl(db->ddr_reg[0] + DMC_MON_ALL_GRANT_CNT) * 16;
	dg->all_req   = readl(db->ddr_reg[0] + DMC_MON_ALL_REQ_CNT) * 16;
	for (i = 0; i < db->channels; i++) {
		reg = DMC_MON_ONE_GRANT_CNT + (i << 2);
		dg->channel_grant[i] = readl(db->ddr_reg[0] + reg) * 16;
	}
}

static int gxl_handle_irq(struct ddr_bandwidth *db, struct ddr_grant *dg)
{
	unsigned int val;
	int ret = -1;

	val = readl(db->ddr_reg[0] + DMC_MON_CTRL2);
	if (val & DMC_QOS_IRQ) {
		gxl_read_grant(db, dg, NULL);
		/* clear irq flags */
		gxl_dmc_bandwidth_enable(db);
		ret = 0;
	}
	return ret;
}

#if DDR_BANDWIDTH_DEBUG
static int gxl_dump_reg(struct ddr_bandwidth *db, char *buf)
{
	int s = 0;
	unsigned int r;

	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL1);
	s += sprintf(buf + s, "DMC_MON_CTRL1:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL2);
	s += sprintf(buf + s, "DMC_MON_CTRL2:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL3);
	s += sprintf(buf + s, "DMC_MON_CTRL3:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL4);
	s += sprintf(buf + s, "DMC_MON_CTRL4:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL5);
	s += sprintf(buf + s, "DMC_MON_CTRL5:        %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_CTRL6);
	s += sprintf(buf + s, "DMC_MON_CTRL6:        %08x\n", r);

	r  = readl(db->ddr_reg[0] + DMC_MON_ALL_REQ_CNT);
	s += sprintf(buf + s, "DMC_MON_ALL_REQ_CNT:  %08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_ALL_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_ALL_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_ONE_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_ONE_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_SEC_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_SEC_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_THD_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_THD_GRANT_CNT:%08x\n", r);
	r  = readl(db->ddr_reg[0] + DMC_MON_FOR_GRANT_CNT);
	s += sprintf(buf + s, "DMC_MON_FOR_GRANT_CNT:%08x\n", r);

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

static int __init gxl_axi_sts_init(struct ddr_bandwidth *db)
{
	return ddr_axi_sts_alloc(db, DMC_CHAN_STS_OFFSET, NULL, 0);
}

struct ddr_bandwidth_ops gxl_ddr_bw_ops = {
	.init             = gxl_dmc_bandwidth_init,
	.config_port      = gxl_dmc_port_config,
	.get_freq         = gxl_get_dmc_freq_quick,
	.handle_irq       = gxl_handle_irq,
	.read_grant       = gxl_read_grant,
	.bandwidth_enable = gxl_dmc_bandwidth_enable,
#if DDR_BANDWIDTH_DEBUG
	.dump_reg         = gxl_dump_reg,
#endif
	.property_access  = property_access,
	.axi_sts_init     = gxl_axi_sts_init,
};
