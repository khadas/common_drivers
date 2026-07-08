// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include <linux/jiffies.h>
#include <linux/sched.h>

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

static void c4_isp_rdma_init(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, MIPI_DMA_CTL0,
				   MIPI_DMA_CTL0_SOFT_RST_MASK,
				   MIPI_DMA_CTL0_SOFT_RST_ACTIVE);
	c4_isp_base_hw_update_bits(isp, MIPI_DMA_CTL0,
				   MIPI_DMA_CTL0_SOFT_RST_MASK,
				   MIPI_DMA_CTL0_SOFT_RST_EXIT);

	c4_isp_base_hw_write(isp, MIPI_DMA_AXI_CTL,
			     MIPI_DMA_AXI_CTL_WR_BUSRT_INCR4 |
			     MIPI_DMA_AXI_CTL_AXI_ID(0) |
			     MIPI_DMA_AXI_CTL_AXI_AWUGT_EN);

	c4_isp_base_hw_update_bits(isp, MIPI_DMA_IRQ_MASK0,
				   MIPI_DMA_IRQ_MASK0_SRC_DONE_MASK,
				   MIPI_DMA_IRQ_MASK0_SRC_DONE(0x1));
}

static void c4_isp_rdma_start(struct c4_isp_device *isp,
			      struct c4_isp_data_buffer *buff, u16 cnt)
{
	/* Force to use ping */
	c4_isp_base_hw_write(isp, MIPI_DMA_SRC0_CTL,
			     MIPI_DMA_SRC0_CTL_EN |
			     MIPI_DMA_SRC0_CTL_PINGPONG_INIT_PING |
			     MIPI_DMA_SRC0_CTL_PINGPONG_FORCE_EN |
			     MIPI_DMA_SRC0_CTL_PINGPONG_FORCE_VAL_PING);

	/* Use src0 ping to write */
	c4_isp_base_hw_write(isp, MIPI_DMA_SRC0_PING_TASK0,
			     MIPI_DMA_SRC0_PING_TASK0_VALID |
			     MIPI_DMA_SRC0_PING_TASK0_TYPE_WRITE |
			     MIPI_DMA_SRC0_PING_TASK0_LEN(cnt * 2 - 1));

	/* Configure ping write ddr address */
	c4_isp_base_hw_write(isp, MIPI_DMA_SRC0_PING_CMD_ADDR0, buff->dma_addr);

	/* APB DMA enable */
	c4_isp_base_hw_update_bits(isp, MIPI_DMA_CTL0,
				   MIPI_DMA_CTL0_DMA_EN_MASK,
				   MIPI_DMA_CTL0_DMA_EN);
}

static void c4_isp_rdma_manual_trigger(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_RDMA_CTRL0,
				   MIPI_ISP_RDMA_CTRL0_START_SEL_MASK,
				   MIPI_ISP_RDMA_CTRL0_START_SEL(0x1));

	c4_isp_base_hw_update_bits(isp, MIPI_ISP_RDMA_CTRL0,
				   MIPI_ISP_RDMA_CTRL0_START_MASK,
				   MIPI_ISP_RDMA_CTRL0_START(0x1));
}

static void c4_isp_rdma_auto_trigger(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_RDMA_CTRL0,
				   MIPI_ISP_RDMA_CTRL0_START_SEL_MASK,
				   MIPI_ISP_RDMA_CTRL0_START_SEL(0x0));
}

static int c4_isp_rdma_check_done(struct c4_isp_device *isp)
{
	u32 delay = 100;
	u32 sum = 0;
	u32 val;
	int ret;

	while (1) {
		val = c4_isp_base_hw_read(isp, MIPI_DMA_PENDING0);
		if (val & MIPI_DMA_PENDING0_SRC0_DOME) {
			ret = 0;
			break;
		}

		udelay(delay);

		sum += delay;
		if (sum > 300*1000) {
			ret = -ETIME;
			dev_err(isp->dev, "APB DMA write timeout\n");
			break;
		}
	}

	c4_isp_base_hw_write(isp, MIPI_DMA_PENDING0, val);

	return ret;
}

static void c4_isp_rdma_ipp_init(struct c4_isp_device *isp)
{
	struct c4_ipp_rdma_info *ipp_rdma_info = isp->ipp_rdma_info;

	if (ipp_rdma_info->rdma_start_cnt)
		return;

	memset(ipp_rdma_info->rdma_init.vaddr, 0xff,
	       ipp_rdma_info->rdma_init.size);
	memset(ipp_rdma_info->rdma_cfg.vaddr, 0xff,
	       ipp_rdma_info->rdma_cfg.size);

	mutex_init(&ipp_rdma_info->rdma_mutex);
	mutex_init(&ipp_rdma_info->rdma_runtime_mutex);
	ipp_rdma_info->rdma_start_cnt = 0;
	ipp_rdma_info->rdma_init_cnt = 0;
	ipp_rdma_info->rdma_cfg_cnt = 0;

	dev_dbg(isp->dev, "IPP rdma init\n");
}

static void c4_isp_rdma_febe_init(struct c4_isp_device *isp)
{
	struct c4_isp_rdma_base_reg *rdma_orig = isp->febe_rdma_orig->vaddr;
	struct c4_isp_rdma_reg *rdma_fdn = isp->febe_rdma_fdn.vaddr;

	memset(isp->febe_rdma_fdn.vaddr, 0xff, isp->febe_rdma_fdn.size);
	for (unsigned int reg = 0; reg < C4_ISP_FEBE_RDMA_REG_MAX; reg++) {
		rdma_fdn[reg].addr = rdma_orig[reg].addr;
		rdma_fdn[reg].value = rdma_orig[reg].value;
	}

	memcpy(isp->febe_rdma_base.vaddr, isp->febe_rdma_orig->vaddr,
	       isp->febe_rdma_base.size);
	memset(isp->febe_rdma_init.vaddr, 0xff, isp->febe_rdma_init.size);
	memset(isp->febe_rdma_cfg.vaddr, 0xff, isp->febe_rdma_cfg.size);

	isp->febe_rdma_init_reg_cnt = 0;
	isp->febe_rdma_cfg_reg_cnt = 0;

	dev_dbg(isp->dev, "FEBE rdma init\n");
}

static void c4_isp_rdma_disp_init(struct c4_isp_device *isp)
{
	struct c4_isp_rdma_base_reg *rdma_orig = isp->disp_rdma_orig->vaddr;
	struct c4_isp_rdma_reg *rdma_base = isp->disp_rdma_base.vaddr;

	memset(isp->disp_rdma_base.vaddr, 0xff, isp->disp_rdma_base.size);
	for (unsigned int reg = 0; reg < C4_ISP_DISP_RDMA_REG_MAX; reg++) {
		rdma_base[reg].addr = rdma_orig[reg].addr;
		rdma_base[reg].value = rdma_orig[reg].value;
	}

	memset(isp->disp_rdma_init.vaddr, 0xff, isp->disp_rdma_init.size);

	isp->disp_rdma_init_reg_cnt = 0;

	dev_dbg(isp->dev, "DISP rdma init\n");
}

static void c4_isp_rdma_enable_cfg_opp(struct c4_isp_device *isp)
{
	bool enable;
	u32 val;

	if (!isp->rdma_en)
		return;

	if (isp->core.cfg_info.out_mode == C4_ISP_OUTPUT_OPP)
		enable = true;
	else
		enable = false;

	val = enable ? MIPI_ISP_CTRL4_AXI_SEL_SRC_OPP :
		       MIPI_ISP_CTRL4_AXI_SEL_SRC_VFCE3;
	c4_isp_base_update_bits(isp, MIPI_ISP_CTRL4,
				MIPI_ISP_CTRL4_AXI_SEL_SRC_MASK, val);

	val = enable ? ISP_OPP_APB_ARB_CTRL_DMA_WR_EN :
		       ISP_OPP_APB_ARB_CTRL_DMA_WR_DIS;
	c4_isp_disp_hw_update_bits(isp, ISP_OPP_APB_ARB_CTRL,
				   ISP_OPP_APB_ARB_CTRL_DMA_WR_MASK, val);
}

void c4_isp_rdma_init_config(struct c4_isp_device *isp)
{
	if (!isp->rdma_en)
		return;

	if (isp->rdma_inited_cnt) {
		isp->rdma_inited_cnt++;
		return;
	}

	c4_isp_rdma_ipp_init(isp);
	c4_isp_rdma_febe_init(isp);
	c4_isp_rdma_disp_init(isp);

	isp->ipp_rdma_work = false;
	isp->rdma_wr_phase = C4_ISP_RDMA_WR_INIT;
	isp->rdma_inited_cnt++;

	c4_isp_rdma_init(isp);
	c4_isp_rdma_enable_cfg_opp(isp);

	dev_info(isp->dev, "RDMA init over\n");
}

void c4_isp_rdma_deinit_config(struct c4_isp_device *isp)
{
	if (!isp->rdma_en)
		return;

	if (isp->rdma_inited_cnt)
		isp->rdma_inited_cnt--;
	else
		dev_info(isp->dev, "RDMA deinit over\n");
}

int c4_isp_rdma_manual_start(struct c4_isp_device *isp,
			     struct c4_isp_data_buffer *buff, u16 cnt)
{
	if (!isp->rdma_en || !cnt)
		return 0;

	c4_isp_rdma_start(isp, buff, cnt);
	c4_isp_rdma_manual_trigger(isp);

	return c4_isp_rdma_check_done(isp);
}

void c4_isp_rdma_auto_start(struct c4_isp_device *isp,
			   struct c4_isp_data_buffer *buff, u16 cnt)
{
	if (!isp->rdma_en || !cnt)
		return;

	c4_isp_rdma_start(isp, buff, cnt);
	c4_isp_rdma_auto_trigger(isp);
}

void c4_ipp_rdma_mutex_lock(struct c4_isp_device *isp, bool lock)
{
	if (isp->rdma_en && lock)
		mutex_lock(&isp->ipp_rdma_info->rdma_mutex);
	else if (isp->rdma_en && !lock)
		mutex_unlock(&isp->ipp_rdma_info->rdma_mutex);
	else
		return;
}

void c4_ipp_rdma_runtime_mutex_lock(struct c4_isp_device *isp, bool lock)
{
	if (isp->rdma_en && lock)
		mutex_lock(&isp->ipp_rdma_info->rdma_runtime_mutex);
	else if (isp->rdma_en && !lock)
		mutex_unlock(&isp->ipp_rdma_info->rdma_runtime_mutex);
	else
		return;
}

int c4_ipp_rdma_runtime_mutex_trylock_time(struct c4_isp_device *isp,
					   unsigned long timeout_ms)
{
	unsigned long end;

	if (!isp->rdma_en)
		return 1;

	end = jiffies + msecs_to_jiffies(timeout_ms);

	while (time_before(jiffies, end)) {
		if (mutex_trylock(&isp->ipp_rdma_info->rdma_runtime_mutex))
			return 1;

		if (signal_pending(current))
			return -EINTR;

		usleep_range(500, 1000);
	}

	return 0;
}

void c4_ipp_rdma_work_flag(struct c4_isp_device *isp, bool work)
{
	if (isp->rdma_en && work)
		isp->ipp_rdma_work = true;
	else if (isp->rdma_en && !work)
		isp->ipp_rdma_work = false;
	else
		return;
}

void c4_ipp_rdma_start_count(struct c4_isp_device *isp, bool inc)
{
	if (isp->rdma_en && inc)
		isp->ipp_rdma_info->rdma_start_cnt++;
	else if (isp->rdma_en && !inc)
		isp->ipp_rdma_info->rdma_start_cnt--;
	else
		return;
}
