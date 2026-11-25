// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/arm-smccc.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_hw.h>
#include "dptx20_platform_reg.h"
#include "dptx_log.h"
#include "dptx_hw.h"
#include "dptx20_reg.h"
#include "dptx_hw_opcode.h"
#include "dptx_hdcp_hw.h"

/* dptx core register read/write */
int dptx20_reg_write(struct dptx_hw_common *tx_comm, u32 io_type, u32 offset, u32 value)
{
	struct arm_smccc_res res;
	unsigned long flags;

	if (!tx_comm || !tx_comm->hw_base.regs_region[DPTX_COR_REG_IDX].p)
		return -1;

	if (io_type != CORE_LEVEL) {
		DPTX_ERROR("%s check reg 0x%x\n", __func__, offset);
		return -1;
	}
	spin_lock_irqsave(&tx_comm->reg_spinlock, flags);
	DPTX_DEBUG_REG("%s offset = 0x%x, value = 0x%x\n", __func__, offset, value);
	if (offset >= DP_CP2TX_CTRL_0_IVCTX && offset <= DP_HDCP2X_DEBUG_STAT16_IVCTX)
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_REG_WRITE,
			(unsigned long)offset, value & 0xFF, 8, 0, 0, 0, &res);
	else
		writel(value, tx_comm->hw_base.regs_region[DPTX_COR_REG_IDX].p + offset);

	spin_unlock_irqrestore(&tx_comm->reg_spinlock, flags);
	return 0;
}

u32 dptx20_reg_read(struct dptx_hw_common *tx_comm, u32 io_type, u32 offset)
{
	u32 data;
	struct arm_smccc_res res = {0};
	unsigned long flags;

	if (!tx_comm || !tx_comm->hw_base.regs_region[DPTX_COR_REG_IDX].p)
		return 0;

	if (io_type != CORE_LEVEL) {
		DPTX_ERROR("%s check reg 0x%x\n", __func__, offset);
		return 0;
	}
	spin_lock_irqsave(&tx_comm->reg_spinlock, flags);
	if (offset >= DP_CP2TX_CTRL_0_IVCTX && offset <= DP_HDCP2X_DEBUG_STAT16_IVCTX) {
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_REG_READ,
			(unsigned long)offset, 8, 0, 0, 0, 0, &res);
		data = (u32)((res.a0) & 0xffffffff);
	} else {
		data = readl(tx_comm->hw_base.regs_region[DPTX_COR_REG_IDX].p + offset);
	}
	DPTX_DEBUG_REG("%s offset = 0x%x, value = 0x%x\n", __func__, offset, data);

	spin_unlock_irqrestore(&tx_comm->reg_spinlock, flags);
	return data;
}

void dptx20_seq_rd_reg(struct dptx_hw_common *tx_comm, u32 io_type, u32 offset, u8 *buf, u16 cnt)
{
	int i = 0;

	while (cnt--) {
		buf[i] = dptx20_reg_read(tx_comm, io_type, offset + i);
		i++;
	}
}

void dptx20_set_reg_bits(struct dptx_hw_common *tx_comm, u32 io_type,
	u32 addr, u32 value, u32 offset, u32 len)
{
	u32 data32 = 0;

	data32 = dptx20_reg_read(tx_comm, io_type, addr);
	data32 &= ~(((1 << len) - 1) << offset);
	data32 |= (value & ((1 << len) - 1)) << offset;
	dptx20_reg_write(tx_comm, io_type, addr, data32);
}

static inline void __iomem *get_reg_addr(struct dptx_hw_common *tx_comm, u32 idx)
{
	if (!tx_comm)
		return NULL;

	if (idx >= REG_IDX_MAX)
		return NULL;
	return tx_comm->hw_base.regs_region[idx].p;
}

static u32 get_enc_paddr(struct dptx_hw_common *tx_comm, u32 addr)
{
	unsigned int idx = addr >> BASE_REG_OFFSET;
	unsigned int offset = (addr & 0xffff) >> 2;

	if (!tx_comm)
		return 0;

	if (tx_comm->chip_type == MESON_DP_CHIP_ID_A9) {
		if (tx_comm->enc_idx == 1 && idx == VPUCTRL_REG_IDX) {
			if (offset >= 0x1b00 && offset < 0x1d00)
				return addr + (0x600 << 2);
		}
	}
	return addr;
}

/* platform register read/write */
u32 dptx20_rd_plt_reg(struct dptx_hw_common *tx_comm, u32 vaddr)
{
	u32 val = 0;
	void __iomem *reg;
	u32 paddr;

	if (!tx_comm)
		return 0;

	paddr = get_enc_paddr(tx_comm, vaddr);
	reg = get_reg_addr(tx_comm, paddr >> BASE_REG_OFFSET) +
		(paddr & ((1 << BASE_REG_OFFSET) - 1));
	WARN_ON(!reg);
	DPTX_DEBUG_REG("Rd32[0x%08x] 0x%08x\n", vaddr, val);

	return readl(reg);
}

void dptx20_wr_plt_reg(struct dptx_hw_common *tx_comm, u32 vaddr, u32 val)
{
	void __iomem *reg;
	u32 paddr;

	if (!tx_comm)
		return;

	paddr = get_enc_paddr(tx_comm, vaddr);
	reg = get_reg_addr(tx_comm, paddr >> BASE_REG_OFFSET) +
		(paddr & ((1 << BASE_REG_OFFSET) - 1));
	WARN_ON(!reg);
	writel(val, reg);
	DPTX_DEBUG_REG("Wr32[0x%08x] 0x%08x\n", vaddr, val);
}

void dptx20_set_plt_reg_bits(struct dptx_hw_common *tx_comm,
	u32 addr, u32 value, u32 offset, u32 len)
{
	u32 data32 = 0;

	data32 = dptx20_rd_plt_reg(tx_comm, addr);
	data32 &= ~(((1 << len) - 1) << offset);
	data32 |= (value & ((1 << len) - 1)) << offset;
	dptx20_wr_plt_reg(tx_comm, addr, data32);
}

