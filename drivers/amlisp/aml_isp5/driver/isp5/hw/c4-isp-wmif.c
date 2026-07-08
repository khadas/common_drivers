// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

#define C4_ISP_IDWMIF_PLANE_REG(reg, id) ((reg) + (id) * 0x80)

void c4_isp_scwmif_cfg_buff(struct c4_isp_capture *cap)
{
	dma_addr_t y_dma_addr;
	dma_addr_t uv_dma_addr;
	u32 reg_idwmif_baddr_plane0;
	u32 reg_idwmif_baddr_plane1;

	if (cap->id == C4_ISP_CAP_DEV_0) {
		reg_idwmif_baddr_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_0, 0);
		reg_idwmif_baddr_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_0, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_1) {
		reg_idwmif_baddr_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_1, 0);
		reg_idwmif_baddr_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_1, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_2) {
		reg_idwmif_baddr_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_2, 0);
		reg_idwmif_baddr_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_2, 1);
	} else {
		reg_idwmif_baddr_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_3, 0);
		reg_idwmif_baddr_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_BADDR_3, 1);
	}

	if (cap->buff) {
		y_dma_addr = cap->buff->dma_addr[C4_ISP_PLANE_Y];
		uv_dma_addr = cap->buff->dma_addr[C4_ISP_PLANE_UV];
	} else {
		y_dma_addr = cap->dummy_buff.dma_addr;
		uv_dma_addr = cap->dummy_buff.dma_addr;
	}

	c4_isp_base_write(cap->isp, reg_idwmif_baddr_plane0,
			  IDWMIF_BADDR_0_BADDR(y_dma_addr));
	c4_isp_base_write(cap->isp, reg_idwmif_baddr_plane1,
			  IDWMIF_BADDR_0_BADDR(uv_dma_addr));
}

void c4_isp_scwmif_cfg_format(struct c4_isp_capture *cap)
{
	struct v4l2_pix_format_mplane *pix_mp = &cap->format.pix_mp;
	const struct c4_isp_cap_format_info *info = cap->format.info;
	u32 reg_idwmif_cfg_plane0;
	u32 reg_idwmif_cfg_plane1;
	u32 reg_idwmif_len_size_plane0;
	u32 reg_idwmif_len_size_plane1;
	u32 stride;

	if (cap->id == C4_ISP_CAP_DEV_0) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 1);
		reg_idwmif_len_size_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_0, 0);
		reg_idwmif_len_size_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_0, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_1) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 1);
		reg_idwmif_len_size_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_1, 0);
		reg_idwmif_len_size_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_1, 1);
	} else  if (cap->id == C4_ISP_CAP_DEV_2) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 1);
		reg_idwmif_len_size_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_2, 0);
		reg_idwmif_len_size_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_2, 1);
	} else {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 1);
		reg_idwmif_len_size_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_3, 0);
		reg_idwmif_len_size_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_LEN_SIZE_3, 1);
	}

	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_PACK_MODE_MASK, info->plane0_pack);
	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_PACK_MODE_MASK, info->plane1_pack);

	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_BITS_MODE_MASK, info->plane0_bits);
	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_BITS_MODE_MASK, info->plane1_bits);

	stride = ALIGN(pix_mp->width, C4_ISP_WMIF_STRIDE_ALIGN_BYTES) /
			C4_ISP_WMIF_STRIDE_ALIGN_DIV;

	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_STRIDE_MASK, IDWMIF_CFG_0_STRIDE(stride));

	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_STRIDE_MASK, IDWMIF_CFG_0_STRIDE(stride));

	if (pix_mp->pixelformat == V4L2_PIX_FMT_NV21 ||
		pix_mp->pixelformat == V4L2_PIX_FMT_NV21M) {
		c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane1,
					IDWMIF_CFG_0_UV_SWAP_MASK, IDWMIF_CFG_0_UV_SWAP_EN);
	}

	c4_isp_base_write(cap->isp, reg_idwmif_len_size_plane0,
			  IDWMIF_LEN_SIZE_0_LEN_SIZE(1) |
			  IDWMIF_LEN_SIZE_0_HSIZE(0) |
			  IDWMIF_LEN_SIZE_0_CNT_NUM(8));

	c4_isp_base_write(cap->isp, reg_idwmif_len_size_plane1,
			  IDWMIF_LEN_SIZE_0_LEN_SIZE(1) |
			  IDWMIF_LEN_SIZE_0_HSIZE(0) |
			  IDWMIF_LEN_SIZE_0_CNT_NUM(4));
}

void c4_isp_scwmif_cfg_loop(struct c4_isp_capture *cap, u32 buf_vsize)
{
	u32 reg_idwmif_ddr_loop_plane0;
	u32 reg_idwmif_ddr_loop_plane1;
	u32 loop_en;

	if (cap->isp->hwlk.hwlk1_en)
		loop_en = IDWMIF_DDR_LOOP_0_LOOP_EN;
	else
		loop_en = IDWMIF_DDR_LOOP_0_LOOP_DIS;

	if (cap->id == C4_ISP_CAP_DEV_0) {
		reg_idwmif_ddr_loop_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_0, 0);
		reg_idwmif_ddr_loop_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_0, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_1) {
		reg_idwmif_ddr_loop_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_1, 0);
		reg_idwmif_ddr_loop_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_1, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_2) {
		reg_idwmif_ddr_loop_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_2, 0);
		reg_idwmif_ddr_loop_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_2, 1);
	} else {
		reg_idwmif_ddr_loop_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_3, 0);
		reg_idwmif_ddr_loop_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_DDR_LOOP_3, 1);
	}

	c4_isp_base_write(cap->isp, reg_idwmif_ddr_loop_plane0,
			  IDWMIF_DDR_LOOP_0_DDR_MAXIMUM(buf_vsize) | loop_en);
	c4_isp_base_write(cap->isp, reg_idwmif_ddr_loop_plane1,
			  IDWMIF_DDR_LOOP_0_DDR_MAXIMUM(buf_vsize / 2) | loop_en);
}

void c4_isp_scwmif_enable(struct c4_isp_capture *cap, bool hw_update)
{
	u32 reg_idwmif_cfg_plane0;
	u32 reg_idwmif_cfg_plane1;

	if (cap->id == C4_ISP_CAP_DEV_0) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_1) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_2) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 1);
	} else {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 1);
	}

	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_EN);
	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_EN);

	if (hw_update) {
		c4_isp_base_hw_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_EN);
		c4_isp_base_hw_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_EN);
	}
}

void c4_isp_scwmif_disable(struct c4_isp_capture *cap, bool hw_update)
{
	u32 reg_idwmif_cfg_plane0;
	u32 reg_idwmif_cfg_plane1;

	if (cap->id == C4_ISP_CAP_DEV_0) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_1) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 1);
	} else if (cap->id == C4_ISP_CAP_DEV_2) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 1);
	} else {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 0);
		reg_idwmif_cfg_plane1 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 1);
	}

	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_DIS);
	c4_isp_base_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_DIS);

	if (hw_update) {
		c4_isp_base_hw_update_bits(cap->isp, reg_idwmif_cfg_plane0,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_DIS);
		c4_isp_base_hw_update_bits(cap->isp, reg_idwmif_cfg_plane1,
				IDWMIF_CFG_0_EN_MASK, IDWMIF_CFG_0_DIS);
	}
}

u32 c4_isp_scwmif_hw_enable_bit(struct c4_isp_capture *cap)
{
	u32 reg_idwmif_cfg_plane0;
	u32 cfg_reg_val = 0x0;

	if (cap->id == C4_ISP_CAP_DEV_0) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_0, 0);
	} else if (cap->id == C4_ISP_CAP_DEV_1) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_1, 0);
	} else if (cap->id == C4_ISP_CAP_DEV_2) {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_2, 0);
	} else {
		reg_idwmif_cfg_plane0 = C4_ISP_IDWMIF_PLANE_REG(IDWMIF_CFG_3, 0);
	}
	cfg_reg_val = c4_isp_base_hw_read(cap->isp, reg_idwmif_cfg_plane0);

	return cfg_reg_val & IDWMIF_CFG_0_EN_MASK;
}
