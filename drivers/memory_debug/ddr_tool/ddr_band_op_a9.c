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

#define DMC_MON_CTRL0			((0x0010 << 2))
#define DMC_MON_TIMER			((0x0011 << 2))
#define DMC_MON_ALL_IDLE_CNT		((0x0012 << 2))
#define DMC_MON_ALL_BW			((0x0013 << 2))
#define DMC_MON_ALL16_BW		((0x0014 << 2))

#define DMC_AXI0_READ_BW		((0x0020 << 2))
#define DMC_CMD_FILTER_CTRL3		((0x0053 << 2))

#define DDR_TYPE			((0x0305 << 2))

static unsigned int ots_regs_offset[] __initdata = {
	(0x81 << 2), (0x85 << 2), (0x89 << 2), (0x8d << 2),
	(0x91 << 2), (0x95 << 2), (0x99 << 2), (0x9d << 2),
	(0xa1 << 2), (0xa5 << 2), (0xa9 << 2), (0xad << 2),
	(0xb1 << 2), (0xb5 << 2), (0xb9 << 2), (0xbd << 2),
	(0x61 << 2), (0x65 << 2), (0x69 << 2), (0x6d << 2),
	(0x71 << 2), (0x75 << 2), (0x79 << 2), (0x7d << 2)
};

static unsigned int ots_levels[] __initdata = {
	0x02010201, 0x04020402, 0x06040604, 0x08050805,
	0x0C080C08, 0x120C120C, 0x18131813, 0x1C161C16,
	0x20192019, 0x241C241C, 0x28202820, 0x2C232C23,
	0x30263026, 0x34293429, 0x382C382C, 0x3C2F3C2F
};

static void chip_init(struct ddr_bandwidth *db)
{
#ifdef CONFIG_PREEMPT_RT
// DMC_CMD_FILTER_CTRL9
	writel(0x00003c3c,  db->ddr_reg[0] + (0x005c << 2));

// AXI0: CPU_IF0
	writel(0xc3ffc3f3,  db->ddr_reg[0] + (0x0080 << 2));
	writel(0x03023c2f,  db->ddr_reg[0] + (0x0081 << 2));
	writel(0xddcccccc,  db->ddr_reg[0] + (0x0082 << 2));
	writel(0xf000ffcf,  db->ddr_reg[0] + (0x0083 << 2));

// AXI1: CPU_IF1
	writel(0xc3ffc3f3,  db->ddr_reg[0] + (0x0084 << 2));
	writel(0x03023c2f,  db->ddr_reg[0] + (0x0085 << 2));
	writel(0xddcccccc,  db->ddr_reg[0] + (0x0086 << 2));
	writel(0xf000ffcf,  db->ddr_reg[0] + (0x0087 << 2));

// AXI2: VPU0
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x0088 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x0089 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x008a << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x008b << 2));

// AXI3: VPU1
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x008c << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x008d << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x008e << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x008f << 2));

// AXI4: NNA
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x0090 << 2));
	writel(0x0c080c08,  db->ddr_reg[0] + (0x0091 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x0092 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x0093 << 2));

// AXI5: DMC_TEST

// AXI6: HEVC_B
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x0098 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x0099 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x009a << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x009b << 2));

// AXI7: HEVC_F
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x009c << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x009d << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x009e << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x009f << 2));

// AXI8: MIPI
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00a0 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00a1 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00a2 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00a3 << 2));

// AXI9: VGE
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00a4 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00a5 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00a6 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00a7 << 2));

// AXI10: DEVICE
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00a8 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00a9 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00aa << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00ab << 2));

// AXI11: DEMUX
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00ac << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00ad << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00ae << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00af << 2));

// AXI12: GPU
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00b0 << 2));
	writel(0x0c080c08,  db->ddr_reg[0] + (0x00b1 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00b2 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00b3 << 2));

// AXI13: PP_DMC
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00b4 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00b5 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00b6 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00b7 << 2));

// AXI14: HC_VC
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00b8 << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00b9 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00ba << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00bb << 2));

// AXI15: ADH_MMC
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00bc << 2));
	writel(0x18131813,  db->ddr_reg[0] + (0x00bd << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x00be << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00bf << 2));
#else
// reserve buffer for vpu0/1
	writel(0x18e01111,  db->ddr_reg[0] + (0x005a << 2));

// AXI0: CPU_IF0
	writel(0xc3f003f3,  db->ddr_reg[0] + (0x0080 << 2));
	writel(0xb8234233,  db->ddr_reg[0] + (0x0082 << 2));
	writel(0x0000bb0f,  db->ddr_reg[0] + (0x0083 << 2));

// AXI1: CPU_IF1
	writel(0xc3f003f3,  db->ddr_reg[0] + (0x0084 << 2));
	writel(0xb8234233,  db->ddr_reg[0] + (0x0086 << 2));
	writel(0x0000bb0f,  db->ddr_reg[0] + (0x0087 << 2));

// AXI2: VPU0
	writel(0x3ffc3ff,  db->ddr_reg[0] + (0x0088 << 2));
	writel(0xf0,  db->ddr_reg[0] + (0x008b << 2));

// AXI3: VPU1
	writel(0x3ffc3ff,  db->ddr_reg[0] + (0x008c << 2));
	writel(0xf0,  db->ddr_reg[0] + (0x008f << 2));

// AXI4: NNA
	writel(0xcff0cff7,  db->ddr_reg[0] + (0x0090 << 2));
	writel(0x00000000,  db->ddr_reg[0] + (0x0093 << 2));

// AXI5: DMC_TEST

// AXI6: HEVC_B
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x0098 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x009b << 2));

// AXI7: HEVC_F
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x009c << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x009f << 2));

// AXI8: MIPI
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00a0 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00a3 << 2));

// AXI9: VGE
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00a4 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00a7 << 2));

// AXI10: DEVICE
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00a8 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00ab << 2));

// AXI11: DEMUX
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00ac << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00af << 2));

// AXI12: GPU
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00b0 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00b3 << 2));

// AXI13: PP_DMC
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00b4 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00b7 << 2));

// AXI14: HC_VC
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00b8 << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00bb << 2));

// AXI15: ADH_MMC
	writel(0xc3f003f7,  db->ddr_reg[0] + (0x00bc << 2));
	writel(0x0000bb00,  db->ddr_reg[0] + (0x00bf << 2));
#endif
}

static void a9_dmc_port_config(struct ddr_bandwidth *db, int channel, int map_id)
{
	unsigned int i, val;

	pr_info("A9 can not set port, default be set\n");

	/* a9 can not set port, default be set */
	for (i = 0; i < db->channels; i++) {
		ddr_set_map_select(i, -1);
		ddr_set_map_select(i, port_to_map_id(i, -1));
		db->range[i].start = 0;
		db->range[i].end   = DEFAULT_RANGE_LARGE_DDR;
	}

	val = readl(db->ddr_reg[0] + DMC_MON_CTRL0);
	val |= 0xffffff;
	writel(val,  db->ddr_reg[0] + DMC_MON_CTRL0);
}

static unsigned long a9_get_dmc_freq_quick(struct ddr_bandwidth *db)
{
	if ((readl(db->ddr_reg[0] + DDR_TYPE) & 0xff00) == 0x600) {
		db->ddr_type = LPDDR5;
		db->dmc_freq = (readl(db->pll_reg) & 0xffff) * 1000000;
		db->ddr_freq = db->dmc_freq;
	} else {
		db->ddr_freq = (readl(db->pll_reg) & 0xffff) * 1000000;
		db->dmc_freq = db->ddr_freq >> 2;
	}

	return db->dmc_freq;
}

static void a9_dmc_bandwidth_enable(struct ddr_bandwidth *db)
{
	unsigned int val;

	val = db->mode ? BIT(31) : 0;
	val |= (readl(db->ddr_reg[0] + DMC_MON_CTRL0) & ~BIT(31));
	writel(val, db->ddr_reg[0] + DMC_MON_CTRL0);
}

static void a9_dmc_bandwidth_init(struct ddr_bandwidth *db)
{
	/* set timer trigger clock_cnt */
	writel(db->clock_count, db->ddr_reg[0] + DMC_MON_TIMER);
	a9_dmc_bandwidth_enable(db);

	a9_dmc_port_config(db, -1, -1);
}

static void a9_read_grant(struct ddr_bandwidth *db, struct ddr_grant *dg,
			  struct ddr_grant *dg_perf)
{
	unsigned int i, off;

	/*
	 * get total bytes by each channel, each cycle 16 bytes;
	 */
	dg->all_grant   += readl(db->ddr_reg[0] + DMC_MON_ALL_BW);
	dg->all_grant16 += readl(db->ddr_reg[0] + DMC_MON_ALL16_BW);
	for (i = 0; i < db->channels; i++) {
		off = i * 8 + DMC_AXI0_READ_BW;
		dg->channel_grant[i] += readl(db->ddr_reg[0] + off);
		dg->channel_grant[i] += readl(db->ddr_reg[0] + off + 4);
	}

	/* each register */
	dg->all_grant   *= 16;
	dg->all_grant16 *= 16;
	for (i = 0; i < db->channels; i++)
		dg->channel_grant[i] *= 16;
}

static int a9_handle_irq(struct ddr_bandwidth *db, struct ddr_grant *dg)
{
	unsigned int val;
	int ret = -1;

	val = readl(db->ddr_reg[0] + DMC_MON_CTRL0);
	if (val & DMC_QOS_IRQ) {
		a9_read_grant(db, dg, NULL);
		/* clear irq flags */
		a9_dmc_bandwidth_enable(db);

		ret = 0;
	}
	return ret;
}

#if DDR_BANDWIDTH_DEBUG
static int a9_dump_reg(struct ddr_bandwidth *db, char *buf)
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

	for (i = 0; i < db->channels; i++) {
		off = i * 8 + DMC_AXI0_READ_BW;
		r  = readl(db->ddr_reg[0] + off);
		s += sprintf(buf + s, "DMC_AXI%d_READ_BW:          %08x\n", i, r);
		r  = readl(db->ddr_reg[0] + off + 4);
		s += sprintf(buf + s, "DMC_AXI%d_WRITE_BW:          %08x\n", i, r);
	}

	return s;
}
#endif

static int __init outstanding_init(struct ddr_bandwidth *db)
{
	int i;
	size_t count;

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
	if (bus > db->bus_num)
		return -1;

	if (!db->ost.regs)
		return -1;

	if (value == -1)
		writel(db->ost.regs[bus].def_val, db->ddr_reg[0] + db->ost.regs[bus].offset);
	else
		writel(value, db->ddr_reg[0] + db->ost.regs[bus].offset);

	return 0;
}

static int outstanding_get(struct ddr_bandwidth *db, int bus)
{
	if (bus > db->bus_num)
		return -1;

	if (!db->ost.regs)
		return -1;

	return readl(db->ddr_reg[0] + db->ost.regs[bus].offset);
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

#undef DMC_AXI0_CHAN_CTRL
#define DMC_AXI0_CHAN_CTRL		((0x0080  << 2))
#define AXI_REGISTER_COUNT		((4 << 2))
#define SIDE_BAND_REG			((2 << 2))
#define SIDE_BAND_BLOCK_RW_OFFSET	28
#define SIDE_BAND_BLOCK_OFFSET		8
#define BUS_COUNT			16
static int side_band(struct ddr_bandwidth *db, unsigned char dmc, unsigned char bus)
{
	int i;
	u32 val;
	unsigned int reg;

	reg = DMC_AXI0_CHAN_CTRL + AXI_REGISTER_COUNT * bus + SIDE_BAND_REG;
	if (db->dmc_bus[dmc].bus[bus].side_band.flags) {
		for (i = 0, val = 0; i < db->dmc_bus[dmc].bus[bus].side_band.block_num; i++)
			val |= 1 << db->dmc_bus[dmc].bus[bus].side_band.block_bus[i];

		all_dmc_reg_field_access(db, &val, WRITE, reg, SIDE_BAND_BLOCK_OFFSET, BUS_COUNT);
		val = db->dmc_bus[dmc].bus[bus].side_band.rw;
		all_dmc_reg_field_access(db, &val, WRITE, reg, SIDE_BAND_BLOCK_RW_OFFSET, 2);
	} else {
		val = 0;
		all_dmc_reg_field_access(db, &val, WRITE, reg, SIDE_BAND_BLOCK_RW_OFFSET, 2);
		all_dmc_reg_field_access(db, &val, WRITE, reg, SIDE_BAND_BLOCK_OFFSET, BUS_COUNT);
	}

	return 0;
}

static unsigned int vpu_venc_offset[] = {
	(0x1cea << 2), (0x22ea << 2)
};

static void vpu_status(struct ddr_bandwidth *db, int is_init)
{
	unsigned int i, venc, val;
	char label[] = "ddr_bw venc0";

#define VPU_REG_BASE		0xff500000
#define VPU_RGE_MAP_SIZE	0x40000

	if (is_init) {
		if (!db->vpu_base)
			db->vpu_base = ioremap(VPU_REG_BASE, VPU_RGE_MAP_SIZE);
	} else {
		if (!db->vpu_base) {
			pr_err("vpu_base is invalid\n");
			return;
		}

		for (i = 0; i < ARRAY_SIZE(vpu_venc_offset); i++) {
			label[11] = '0' + i;
			venc = readl_relaxed(db->vpu_base + vpu_venc_offset[i]);
			val = (venc >> 8) & 0xff;
			ATRACE_COUNTER(label, val);
		}
	}
}

#if IS_ENABLED(CONFIG_AMLOGIC_DDR_SSR)
#define DMC_DDR_PLL_CNTL2	(0xfe05a000 + (0x2 << 2))
#define DMC_DDR_PLL_CNTL3	(0xfe05a000 + (0x3 << 2))

static int ddr_ssr_enable_set(unsigned char value)
{
	unsigned int dmc_cnt3;

	dmc_cnt3 = ddr_ssr_access_sec(DMC_DDR_PLL_CNTL3, 0x0, DMC_READ);

	if (value) {
		dmc_cnt3 |= BIT(20);
		dmc_cnt3 |= BIT(21);
	} else {
		dmc_cnt3 &= ~BIT(20);
		dmc_cnt3 &= ~BIT(21);
	}

	ddr_ssr_access_sec(DMC_DDR_PLL_CNTL3, dmc_cnt3, DMC_WRITE);

	return 0;
}

static int ddr_ssr_enable_get(void)
{
	unsigned int dmc_cnt3;

	dmc_cnt3 = ddr_ssr_access_sec(DMC_DDR_PLL_CNTL3, 0x0, DMC_READ);

	if ((dmc_cnt3 & BIT(21)) && (dmc_cnt3 & BIT(20)))
		return 1;

	return 0;
}

static int ddr_ssr_fmod_set(unsigned char value)
{
	return 0;
}

static int ddr_ssr_fmod_get(void)
{
	return 0;
}

static int ddr_ssr_amplitude_set(unsigned char value)
{
	unsigned int dmc_cnt2, status;

	if (value < 1 || value > 10) {
		pr_err("amplitude set %d is invalid\n", value);
		return -EINVAL;
	}

	status = ddr_ssr_enable_get();
	if (status)
		ddr_ssr_enable_set(0);

	dmc_cnt2 = ddr_ssr_access_sec(DMC_DDR_PLL_CNTL2, 0x0, DMC_READ);

	if (is_sep_sel_default) {
		dmc_cnt2 &= ~(0xf << 16);
		dmc_cnt2 |= (0x2 << 16);
	}

	dmc_cnt2 &= ~(0xf << 4);
	dmc_cnt2 |= (value << 4);

	ddr_ssr_access_sec(DMC_DDR_PLL_CNTL2, dmc_cnt2, DMC_WRITE);

	if (status)
		ddr_ssr_enable_set(1);

	return 0;
}

static int ddr_ssr_amplitude_get(void)
{
	unsigned int dmc_cnt2, val;

	dmc_cnt2 = ddr_ssr_access_sec(DMC_DDR_PLL_CNTL2, 0x0, DMC_READ);

	val = dmc_cnt2 >> 4 & 0xf;

	return val;
}

static int ddr_ssr_dep_sel_set(unsigned char value)
{
	unsigned int dmc_cnt2, status;

	if (value < 1 || value > 12) {
		pr_err("dep_sel set %d is invalid\n", value);
		return -EINVAL;
	}

	status = ddr_ssr_enable_get();
	if (status)
		ddr_ssr_enable_set(0);

	dmc_cnt2 = ddr_ssr_access_sec(DMC_DDR_PLL_CNTL2, 0x0, DMC_READ);

	dmc_cnt2 &= ~(0xf << 16);
	dmc_cnt2 |= (value << 16);

	ddr_ssr_access_sec(DMC_DDR_PLL_CNTL2, dmc_cnt2, DMC_WRITE);

	if (status)
		ddr_ssr_enable_set(1);

	return 0;
}

static int ddr_ssr_dep_sel_get(void)
{
	unsigned int dmc_cnt2, val;

	dmc_cnt2 = ddr_ssr_access_sec(DMC_DDR_PLL_CNTL2, 0x0, DMC_READ);

	val = (dmc_cnt2 >> 16) & 0xf;

	return val;
}

static int ddr_ssr_control(unsigned char value, enum ddr_ssr_type type)
{
	int ret = 0;

	switch (type) {
	case ENABLE_SET:
		ret = ddr_ssr_enable_set(value);
		break;
	case FMOD_SET:
		ret = ddr_ssr_fmod_set(value);
		break;
	case AMPLITUDE_SET:
		ret = ddr_ssr_amplitude_set(value);
		break;
	case DEP_SEL_SET:
		ret = ddr_ssr_dep_sel_set(value);
		break;
	case ENABLE_GET:
		ret = ddr_ssr_enable_get();
		break;
	case FMOD_GET:
		ret = ddr_ssr_fmod_get();
		break;
	case AMPLITUDE_GET:
		ret = ddr_ssr_amplitude_get();
		break;
	case DEP_SEL_GET:
		ret = ddr_ssr_dep_sel_get();
		break;
	default:
		pr_err("invalid ssr handle\n");
		ret = -EINVAL;
		break;
	}

	return ret;
}
#endif

struct ddr_bandwidth_ops a9_ddr_bw_ops = {
	.chip_init	  = chip_init,
	.init             = a9_dmc_bandwidth_init,
	.config_port      = a9_dmc_port_config,
	.get_freq         = a9_get_dmc_freq_quick,
	.handle_irq       = a9_handle_irq,
	.read_grant       = a9_read_grant,
	.bandwidth_enable = a9_dmc_bandwidth_enable,
	.outstanding_init = outstanding_init,
	.outstanding      = outstanding_handle,
#if DDR_BANDWIDTH_DEBUG
	.dump_reg         = a9_dump_reg,
#endif
	.property_access  = property_access,
	.side_band	  = side_band,
	.vpu_status	  = vpu_status,
#if IS_ENABLED(CONFIG_AMLOGIC_DDR_SSR)
	.ddr_ssr_control  = ddr_ssr_control,
#endif
};
