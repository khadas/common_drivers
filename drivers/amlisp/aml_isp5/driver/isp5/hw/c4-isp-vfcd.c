// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

#define C4_ISP_VFCD_REG(reg, id)	(id * 0x400 + reg)

static void c4_isp_vfcd_cfg_top(struct c4_isp_device *isp,
				struct c4_isp_vfcd_params *vfcd)
{
	u32 body0_ram_ofst = isp->fpga_env ? 128 : 64;
	u32 lbuf_depth = isp->fpga_env ? 128 : 64;
	u32 tfmt_ram_ofst0;
	u32 tfmt_ram_ofst1;
	u32 tfmt_ram_ofst2;

	/* Select AFRC core */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_AFBC_VD_SEL_MASK,
				VFCD_TOP_CTRL0_AFBC_VD_SEL_AFRC);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_FRM_START_SEL_MASK,
				VFCD_TOP_CTRL0_FRM_START_SEL_FRM_START_IN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_HOLD_LINE_NUM_MASK,
				VFCD_TOP_CTRL0_HOLD_LINE_NUM(4));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_SLC_NUM_MASK,
				VFCD_TOP_CTRL0_SLC_NUM(1));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_ADDR_REG_MODE_MASK,
				vfcd->addr_reg_mode);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_SIZE_REG_MODE_MASK,
				vfcd->size_reg_mode);

	/* Enable VFCD */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_VFCD_EN_MASK,
				VFCD_TOP_CTRL2_VFCD_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_YC_CTRL_SEP_MASK,
				VFCD_TOP_CTRL2_YC_CTRL_SEP_DIS);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFRC1_PARAM, vfcd->id),
				VFCD_AFRC1_PARAM_HEAD_RAM_OFST_MASK,
				VFCD_AFRC1_PARAM_HEAD_RAM_OFST(vfcd->head_ram_ofst));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFRC1_PARAM, vfcd->id),
				VFCD_AFRC1_PARAM_HEAD_RAM_OFST_1_MASK,
				VFCD_AFRC1_PARAM_HEAD_RAM_OFST_1(vfcd->head_ram_ofst1));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_BODY0_RAM_OFST_MASK,
				VFCD_TOP_CTRL2_BODY0_RAM_OFST(body0_ram_ofst));

	tfmt_ram_ofst0 = (vfcd->tile_max_hsize * vfcd->blk_line_num + 63) / 32;
	tfmt_ram_ofst1 = tfmt_ram_ofst0 + tfmt_ram_ofst0;
	tfmt_ram_ofst2 = tfmt_ram_ofst1;
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_CONV_BUF_LENS, vfcd->id),
			  VFCD_CONV_BUF_LENS_RAM_OFST0(tfmt_ram_ofst0) |
			  VFCD_CONV_BUF_LENS_RAM_OFST1(tfmt_ram_ofst1));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_LBUF_DEPTH, vfcd->id),
			  VFCD_AFBC_LBUF_DEPTH_LBUF_DEPTH(lbuf_depth) |
			  VFCD_AFBC_LBUF_DEPTH_RAM_OFST2(tfmt_ram_ofst2));

	if (!isp->fpga_env)
		c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_HEAD_AXI_CTRL, vfcd->id),
				  VFCD_AFRC_HEAD_AXI_CTRL_LBUF_DEPTH(16) |
				  VFCD_AFRC_HEAD_AXI_CTRL_BURST_LEN(2) |
				  VFCD_AFRC_HEAD_AXI_CTRL_DDR_BLK_NUM(4) |
				  VFCD_AFRC_HEAD_AXI_CTRL_CMD_BLK_NUM(5));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL4, vfcd->id),
				VFCD_TOP_CTRL4_TILE_ENABLE_MASK,
				VFCD_TOP_CTRL4_TILE_ENABLE);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_LUMA_TILE_MAX_HSIZE, vfcd->id),
				VFCD_LUMA_TILE_MAX_HSIZE_PLANE0_MASK,
				VFCD_LUMA_TILE_MAX_HSIZE_PLANE0(vfcd->tile_max_hsize));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_CHRM_TILE_MAX_HSIZE, vfcd->id),
				VFCD_CHRM_TILE_MAX_HSIZE_PLANE1_MASK,
				VFCD_CHRM_TILE_MAX_HSIZE_PLANE1(vfcd->tile_max_hsize));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_COMPBITS_Y_MASK,
				vfcd->compbits_y);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_COMPBITS_U_MASK,
				vfcd->compbits_u);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_COMPBITS_V_MASK,
				vfcd->compbits_v);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_FRM_PIC_SIZE, vfcd->id),
			  VFCD_FRM_PIC_SIZE_VSIZE_IN(vfcd->vsize) |
			  VFCD_FRM_PIC_SIZE_HSIZE_IN(vfcd->hsize));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_LUMA_PIC_XPOS, vfcd->id),
			  VFCD_LUMA_PIC_XPOS_XBGN(0) |
			  VFCD_LUMA_PIC_XPOS_XEND(319));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_LUMA_PIC_YPOS, vfcd->id),
			  VFCD_LUMA_PIC_YPOS_YBGN(0) |
			  VFCD_LUMA_PIC_YPOS_YEND(239));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_CHRM_PIC_XPOS, vfcd->id),
			  VFCD_CHRM_PIC_XPOS_XBGN(0) |
			  VFCD_CHRM_PIC_XPOS_XEND(319 >> 1));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_CHRM_PIC_YPOS, vfcd->id),
			  VFCD_CHRM_PIC_YPOS_YBGN(0) |
			  VFCD_CHRM_PIC_YPOS_YEND(239 >> 1));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_SLC1_LUMA_PIC_XPOS, vfcd->id),
			  VFCD_SLC1_LUMA_PIC_XPOS_XBGN(0) |
			  VFCD_SLC1_LUMA_PIC_XPOS_XEND(319));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_SLC1_CHRM_PIC_XPOS, vfcd->id),
			  VFCD_SLC1_CHRM_PIC_XPOS_XBGN(0) |
			  VFCD_SLC1_CHRM_PIC_XPOS_XEND(319 >> 1));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_SLC2_LUMA_PIC_XPOS, vfcd->id),
			  VFCD_SLC2_LUMA_PIC_XPOS_XBGN(0) |
			  VFCD_SLC2_LUMA_PIC_XPOS_XEND(319));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_SLC2_CHRM_PIC_XPOS, vfcd->id),
			  VFCD_SLC2_CHRM_PIC_XPOS_XBGN(0) |
			  VFCD_SLC2_CHRM_PIC_XPOS_XEND(319 >> 1));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_SLC3_LUMA_PIC_XPOS, vfcd->id),
			  VFCD_SLC3_LUMA_PIC_XPOS_XBGN(0) |
			  VFCD_SLC3_LUMA_PIC_XPOS_XEND(319));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_SLC3_CHRM_PIC_XPOS, vfcd->id),
			  VFCD_SLC3_CHRM_PIC_XPOS_XBGN(0) |
			  VFCD_SLC3_CHRM_PIC_XPOS_XEND(319 >> 1));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFRC0_PARAM, vfcd->id),
				VFCD_AFRC0_PARAM_PACK_MODE_MASK,
				vfcd->pack_mode);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_MODE, vfcd->id),
			  VFCD_AFBC_MODE_HORZ_SKIP_UV_Y0Y1 |
			  VFCD_AFBC_MODE_VERT_SKIP_UV_Y0Y1 |
			  VFCD_AFBC_MODE_HORZ_SKIP_Y_Y0Y1 |
			  VFCD_AFBC_MODE_VERT_SKIP_Y_Y0Y1 |
			  VFCD_AFBC_MODE_BURST_LEN_BURST8 |
			  VFCD_AFBC_MODE_MIF_URGENT_3 |
			  VFCD_AFBC_MODE_REV_MODE_0 |
			  VFCD_AFBC_MODE_BLK_MEM_MODE_DIS |
			  VFCD_AFBC_MODE_DDR_SZ_MODE_UNFIXED |
			  VFCD_AFBC_MODE_EMIT_MODE_64DW);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_CONV_CTRL, vfcd->id),
			  VFCD_AFBC_CONV_CTRL_LBUF_LEN(0) |
			  vfcd->fmt_mode |
			  VFCD_AFBC_CONV_CTRL_DEF_COLOR_Y(0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_ENABLE, vfcd->id),
				VFCD_AFBC_ENABLE_ADDR_LINK_EN_MASK,
				VFCD_AFBC_ENABLE_ADDR_LINK_LINK8);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_ENABLE, vfcd->id),
				VFCD_AFBC_ENABLE_HEAD_COMB_EN_MASK,
				VFCD_AFBC_ENABLE_HEAD_COMB_X4);
}

static void c4_isp_vfcd_cfg_afrcd(struct c4_isp_device *isp,
				  struct c4_isp_vfcd_params *vfcd)
{
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_MMU_BADDR0, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_MMU_BADDR1, vfcd->id), 0);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_MMU_CTRL, vfcd->id),
			  VFCD_MMU_CTRL_MODE_DIS |
			  VFCD_MMU_CTRL_PG_MODE_DIS |
			  VFCD_MMU_CTRL_PRE_NUM(4));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFRC0_PARAM, vfcd->id),
				VFCD_AFRC0_PARAM_BLOCK_MODE_MASK,
				vfcd->afrc_block_mode);

	/* AFRC RAW enable */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_MIF1_URGENT, vfcd->id),
				VFCD_MIF1_URGENT_AFRC_RAW_EN_MASK,
				vfcd->raw_en);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_MIF1_URGENT, vfcd->id),
				VFCD_MIF1_URGENT_LOOP_DDR_EN_MASK,
				VFCD_MIF1_URGENT_LOOP_DDR_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_MIF1_URGENT, vfcd->id),
				VFCD_MIF1_URGENT_BAYER_PLANE_SEL_MASK,
				vfcd->bayer_plane_sel);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_CTRL0, vfcd->id),
			  vfcd->luma_pixel_format |
			  VFCD_AFRC_CTRL0_DICT_DIS |
			  VFCD_AFRC_CTRL0_HEADER_MODE_DIS |
			  VFCD_AFRC_CTRL0_RAW_MODE_EN |
			  vfcd->luma_last_extend_en |
			  vfcd->luma_target_sep_en |
			  VFCD_AFRC_CTRL0_MAX_AC_DEPTH(vfcd->luma_max_ac_depth) |
			  vfcd->luma_diff_chn_en |
			  vfcd->luma_input_bayer_mode |
			  VFCD_AFRC_CTRL0_CU1_BITS(vfcd->chrm_cu_bits));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC0_CTRL, vfcd->id),
			  VFCD_AFRC0_CTRL_HEADER_DIS |
			  vfcd->afrc0_raw_mode |
			  VFCD_AFRC0_CTRL_IS_RGBA_DIS |
			  VFCD_AFRC0_CTRL_CU_BITS(vfcd->luma_cu_bits) |
			  VFCD_AFRC0_CTRL_FETCH_MODE_0 |
			  VFCD_AFRC0_CTRL_PIX_TYPE(0) |
			  VFCD_AFRC0_CTRL_PIX_BITS(vfcd->info->bpp) |
			  VFCD_AFRC0_CTRL_PARIAL_DECODE_0 |
			  vfcd->info->vfcd_grgb_comb_en0 |
			  VFCD_AFRC0_CTRL_BODY_ALG_MODE(0));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_HEAD_BADDR, vfcd->id),
			  VFCD_AFBC_HEAD_BADDR_ADDR(vfcd->luma_head_base_addr));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_BODY_BADDR, vfcd->id),
			  VFCD_AFBC_BODY_BADDR_ADDR(vfcd->luma_body_base_addr));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC0_RAW_CSC_CTRL, vfcd->id),
			  vfcd->afrc0_raw_csc_en |
			  VFCD_AFRC0_RAW_CSC_CTRL_CSC_COLOR_COR(0) |
			  VFCD_AFRC0_RAW_CSC_CTRL_X_OFST(vfcd->info->xofst) |
			  VFCD_AFRC0_RAW_CSC_CTRL_Y_OFST(vfcd->info->yofst) |
			  VFCD_AFRC0_RAW_CSC_CTRL_CSC_TH(1024));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_RAW_PHS_0, vfcd->id),
			  0x0869a208);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_RAW_PHS_1, vfcd->id),
			  0x69a2);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC0_RAW_CSC_RATIO, vfcd->id),
			  192);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC1_RAW_CSC_RATIO, vfcd->id),
			  192);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_CTRL1, vfcd->id),
			  vfcd->chrm_pixel_format |
			  VFCD_AFRC_CTRL1_DICT_DIS |
			  VFCD_AFRC_CTRL1_HEADER_MODE_DIS |
			  VFCD_AFRC_CTRL1_RAW_MODE_EN |
			  vfcd->chrm_last_extend_en |
			  vfcd->chrm_target_sep_en |
			  VFCD_AFRC_CTRL1_MAX_AC_DEPTH(vfcd->chrm_max_ac_depth) |
			  vfcd->chrm_diff_chn_en |
			  vfcd->chrm_input_bayer_mode |
			  VFCD_AFRC_CTRL1_CU1_BITS(vfcd->chrm_cu_bits));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC1_CTRL, vfcd->id),
			  VFCD_AFRC1_CTRL_HEADER_DIS |
			  vfcd->afrc1_raw_mode |
			  VFCD_AFRC1_CTRL_IS_RGBA_DIS |
			  VFCD_AFRC1_CTRL_CU_BITS(vfcd->chrm_cu_bits) |
			  VFCD_AFRC1_CTRL_FETCH_MODE_0 |
			  VFCD_AFRC1_CTRL_PIX_TYPE(0) |
			  VFCD_AFRC1_CTRL_PIX_BITS(vfcd->info->bpp) |
			  VFCD_AFRC1_CTRL_PARIAL_DECODE_0 |
			  vfcd->info->vfcd_grgb_comb_en1 |
			  VFCD_AFRC1_CTRL_BODY_ALG_MODE(0));

	if (vfcd->id == C4_ISP_VFCD_2)
		c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_H, vfcd->id),
					VFCD_AFBC_VD_CFMT_H_UV_SWAP_MASK, VFCD_AFBC_VD_CFMT_H_UV_SWAP_EN);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_CHRM_HEAD_BADDR, vfcd->id),
			  VFCD_AFRC_CHRM_HEAD_BADDR_ADDR(vfcd->chrm_head_base_addr));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_CHRM_BODY_BADDR, vfcd->id),
			  VFCD_AFRC_CHRM_BODY_BADDR_ADDR(vfcd->chrm_body_base_addr));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC1_RAW_CSC_CTRL, vfcd->id),
			  vfcd->afrc1_raw_csc_en |
			  VFCD_AFRC1_RAW_CSC_CTRL_CSC_COLOR_COR(0) |
			  VFCD_AFRC1_RAW_CSC_CTRL_X_OFST(vfcd->info->xofst) |
			  VFCD_AFRC1_RAW_CSC_CTRL_Y_OFST(vfcd->info->yofst) |
			  VFCD_AFRC1_RAW_CSC_CTRL_CSC_TH(1024));
}

static void c4_isp_vfcd_cfg_fmtup(struct c4_isp_device *isp,
				  struct c4_isp_vfcd_params *vfcd)
{
	u32 fmt_size_h = 320;
	u32 fmt_size_v = 240;
	u32 cvfmt_h = fmt_size_v >> (vfcd->vt_yc_ratio - 1);
	u32 cvfmt_w = fmt_size_h >> (vfcd->hz_yc_ratio - 1);
	u32 chfmt_w = cvfmt_w;

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_CTRL, vfcd->id),
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE_STEP(8) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_INI_PHASE(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_SKIP_LINE_NUM(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_RPT_LINE0_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE0_NRPT_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_RPT_LAST_DIS_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE0_ALWAYS_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_YC_RATIO_2V1 |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_RPT_P0_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_INI_PHASE(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_RPT_PIX_EN);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_W, vfcd->id),
			  VFCD_AFBC_VD_CFMT_W_CHFMT_W(chfmt_w) |
			  VFCD_AFBC_VD_CFMT_W_CVFMT_W(cvfmt_w));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_H, vfcd->id),
				VFCD_AFBC_VD_CFMT_H_CFMT_H_MASK,
				VFCD_AFBC_VD_CFMT_H_CFMT_H(cvfmt_h));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_LUMA_WIN_H, vfcd->id),
			  VFCD_POST_LUMA_WIN_H_XEND(319) |
			  VFCD_POST_LUMA_WIN_H_XBGN(0));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_LUMA_WIN_V, vfcd->id),
			  VFCD_POST_LUMA_WIN_V_YEND(239) |
			  VFCD_POST_LUMA_WIN_V_YBGN(0));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_CHRM_WIN_H, vfcd->id),
			  VFCD_POST_CHRM_WIN_H_XEND(319 >> 1) |
			  VFCD_POST_CHRM_WIN_H_XBGN(0));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_CHRM_WIN_V, vfcd->id),
			  VFCD_POST_CHRM_WIN_V_YEND(239 >> 1) |
			  VFCD_POST_CHRM_WIN_V_YBGN(0));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_LUMA_PAD_SIZE, vfcd->id),
			  VFCD_LUMA_PAD_SIZE_LUMA_HSIZE(320) |
			  VFCD_LUMA_PAD_SIZE_LUMA_VSIZE(240) |
			  VFCD_LUMA_PAD_SIZE_PAD_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_LUMA_PAD_OFST, vfcd->id),
			  VFCD_LUMA_PAD_OFST_LUMA_HOFST(0) |
			  VFCD_LUMA_PAD_OFST_LUMA_VOFST(0));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_CHRM_PAD_SIZE, vfcd->id),
			  VFCD_CHRM_PAD_SIZE_CHRM_HSIZE(160) |
			  VFCD_CHRM_PAD_SIZE_CHRM_VSIZE(240));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_CHRM_PAD_OFST, vfcd->id),
			  VFCD_CHRM_PAD_OFST_CHRM_HOFST(0) |
			  VFCD_CHRM_PAD_OFST_CHRM_VOFST(0));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_LUMA_SIZE, vfcd->id),
			  VFCD_POST_LUMA_SIZE_HSIZE(fmt_size_h) |
			  VFCD_POST_LUMA_SIZE_VSIZE(fmt_size_v));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_PAD_DUMY_DATA, vfcd->id),
			  vfcd->pad_dumy_data);
}

static void c4_isp_vfcd_cfg_chnl_ldf_decomp(struct c4_isp_device *isp,
					    struct c4_isp_vfcd_params *vfcd)
{
	u8 block_vsft_y;
	u8 block_vsft_c;
	u32 loop_en;

	if (vfcd->afrc_block_mode == VFCD_AFRC0_PARAM_BLOCK_MODE_4X16)
		block_vsft_y = 2;
	else
		block_vsft_y = 1;

	block_vsft_c = block_vsft_y >> 1;

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_LOOP_DDR_CTRL0, vfcd->id),
				VFCD_LOOP_DDR_CTRL0_LOOP_DDR_SIZE_MASK,
				VFCD_LOOP_DDR_CTRL0_LOOP_DDR_SIZE(vfcd->rd_ldf_vsize >> block_vsft_y));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_LOOP_DDR_CTRL1, vfcd->id),
				VFCD_LOOP_DDR_CTRL1_LOOP_DDR_SIZE_MASK,
				VFCD_LOOP_DDR_CTRL1_LOOP_DDR_SIZE(vfcd->rd_ldf_vsize >> block_vsft_c));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_MIF1_URGENT, vfcd->id),
				VFCD_MIF1_URGENT_LOOP_VOFST_SEL_MASK,
				vfcd->rd_loop_vofst);

	loop_en = vfcd->rd_ldf_en ? VFCD_MIF1_URGENT_LOOP_DDR_EN :
				    VFCD_MIF1_URGENT_LOOP_DDR_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_MIF1_URGENT, vfcd->id),
				VFCD_MIF1_URGENT_LOOP_DDR_EN_MASK, loop_en);
}

static void c4_isp_vfcd_cfg_rmif_ldf_orig(struct c4_isp_device *isp,
					  struct c4_isp_vfcd_params *vfcd)
{
	u32 low_latency_en = vfcd->rd_ldf_en ? RMIF_LATENCY_LOW_LATENCY_EN :
					       RMIF_LATENCY_LOW_LATENCY_DIS;

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_LATENCY, vfcd->id),
				RMIF_LATENCY_LUMA_DDR_MAXIMUM_MASK,
				RMIF_LATENCY_LUMA_DDR_MAXIMUM(vfcd->rd_ldf_vsize));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_LATENCY, vfcd->id),
				RMIF_LATENCY_LOW_LATENCY_MODE_MASK,
				RMIF_LATENCY_LOW_LATENCY_MODE(0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_LATENCY_C, vfcd->id),
				RMIF_LATENCY_C_CHRM_DDR_MAXIMUM_MASK,
				RMIF_LATENCY_C_CHRM_DDR_MAXIMUM(vfcd->rd_ldf_vsize >> 1));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_LATENCY, vfcd->id),
				RMIF_LATENCY_LOW_LATENCY_EN_MASK, low_latency_en);
}

void c4_isp_vfcd_cfg_raw_decomp(struct c4_isp_device *isp,
				struct c4_isp_vfcd_params *vfcd)
{
	const struct c4_isp_core_format_info *info = vfcd->info;

	vfcd->fmt_mode = VFCD_AFBC_CONV_CTRL_FMT_MODE_YUV422;
	vfcd->raw_en = VFCD_MIF1_URGENT_AFRC_RAW_EN;
	vfcd->bayer_plane_sel = VFCD_MIF1_URGENT_BAYER_PLANE_SEL_FROM_Y;
	vfcd->luma_cu_bits = (vfcd->luma_comp_target - 16) / 4;
	vfcd->chrm_cu_bits = (vfcd->chrm_comp_target - 16) / 4;
	vfcd->luma_input_bayer_mode = VFCD_AFRC_CTRL0_BAYER_MODE_2X2;
	vfcd->chrm_input_bayer_mode = VFCD_AFRC_CTRL1_BAYER_MODE_2X2;
	vfcd->luma_diff_chn_en = VFCD_AFRC_CTRL0_IS_DIFF_CHN_DIS;
	vfcd->chrm_diff_chn_en = VFCD_AFRC_CTRL1_IS_DIFF_CHN_DIS;
	vfcd->luma_target_sep_en = (vfcd->luma_comp_target != vfcd->chrm_comp_target) ?
				  VFCD_AFRC_CTRL0_TARGET_SEP_EN :
				  VFCD_AFRC_CTRL0_TARGET_SEP_DIS;
	vfcd->chrm_target_sep_en = (vfcd->luma_comp_target != vfcd->chrm_comp_target) ?
				  VFCD_AFRC_CTRL1_TARGET_SEP_EN :
				  VFCD_AFRC_CTRL1_TARGET_SEP_DIS;
	vfcd->luma_pixel_format = VFCD_AFRC_CTRL0_CORE_FMT_BAYER_2PLANE;
	vfcd->chrm_pixel_format = VFCD_AFRC_CTRL1_CORE_FMT_BAYER_2PLANE;
	vfcd->afrc0_raw_mode = VFCD_AFRC0_CTRL_RAW_MODE_RB_1BLK;
	vfcd->afrc1_raw_mode = VFCD_AFRC1_CTRL_RAW_MODE_RB_1BLK;
	vfcd->vt_yc_ratio = 1;
	vfcd->hz_yc_ratio = 2;
	vfcd->addr_reg_mode = VFCD_TOP_CTRL0_ADDR_REG_MODE_PORT_INPUT;
	vfcd->size_reg_mode = VFCD_TOP_CTRL0_SIZE_REG_MODE_INNER_REG;
	vfcd->pack_mode = VFCD_AFRC0_PARAM_PACK_MODE_DIS;

	vfcd->afrc_block_mode = VFCD_AFRC0_PARAM_BLOCK_MODE_4X16;

	if (info->bpp == 8) {
		vfcd->compbits_y = VFCD_TOP_CTRL2_COMPBITS_Y_8BITS;
		vfcd->compbits_u = VFCD_TOP_CTRL2_COMPBITS_U_8BITS;
		vfcd->compbits_v = VFCD_TOP_CTRL2_COMPBITS_V_8BITS;

		vfcd->luma_max_ac_depth = 9;
		vfcd->chrm_max_ac_depth = 9;
		vfcd->luma_last_extend_en = VFCD_AFRC_CTRL0_LAST_EXTEND_DIS;
		vfcd->chrm_last_extend_en = VFCD_AFRC_CTRL1_LAST_EXTEND_DIS;
	} else if (info->bpp == 10) {
		vfcd->compbits_y = VFCD_TOP_CTRL2_COMPBITS_Y_10BITS;
		vfcd->compbits_u = VFCD_TOP_CTRL2_COMPBITS_U_10BITS;
		vfcd->compbits_v = VFCD_TOP_CTRL2_COMPBITS_V_10BITS;

		vfcd->luma_max_ac_depth = 9;
		vfcd->chrm_max_ac_depth = 9;
		vfcd->luma_last_extend_en = VFCD_AFRC_CTRL0_LAST_EXTEND_DIS;
		vfcd->chrm_last_extend_en = VFCD_AFRC_CTRL1_LAST_EXTEND_DIS;
	} else if (info->bpp == 12) {
		vfcd->compbits_y = VFCD_TOP_CTRL2_COMPBITS_Y_12BITS;
		vfcd->compbits_u = VFCD_TOP_CTRL2_COMPBITS_U_12BITS;
		vfcd->compbits_v = VFCD_TOP_CTRL2_COMPBITS_V_12BITS;

		vfcd->luma_max_ac_depth = 12;
		vfcd->chrm_max_ac_depth = 12;
		vfcd->luma_last_extend_en = VFCD_AFRC_CTRL0_LAST_EXTEND_EN;
		vfcd->chrm_last_extend_en = VFCD_AFRC_CTRL1_LAST_EXTEND_EN;
	}

	c4_isp_vfcd_cfg_top(isp, vfcd);
	c4_isp_vfcd_cfg_afrcd(isp, vfcd);
	c4_isp_vfcd_cfg_fmtup(isp, vfcd);

	c4_isp_vfcd_cfg_chnl_ldf_decomp(isp, vfcd);
}

void c4_isp_vfcd_cfg_yuv420_decomp(struct c4_isp_device *isp,
				   struct c4_isp_vfcd_params *vfcd)
{
	const struct c4_isp_core_format_info *info = vfcd->info;

	vfcd->fmt_mode = VFCD_AFBC_CONV_CTRL_FMT_MODE_YUV420;
	vfcd->raw_en = VFCD_MIF1_URGENT_AFRC_RAW_DIS;
	vfcd->afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_DIS;
	vfcd->afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_DIS;
	vfcd->bayer_plane_sel = VFCD_MIF1_URGENT_BAYER_PLANE_SEL_FROM_YUV;
	vfcd->luma_cu_bits = (vfcd->luma_comp_target - 16) / 4;
	vfcd->chrm_cu_bits = (vfcd->chrm_comp_target - 16) / 4;
	vfcd->luma_input_bayer_mode = VFCD_AFRC_CTRL0_BAYER_MODE_MONO;
	vfcd->chrm_input_bayer_mode = VFCD_AFRC_CTRL1_BAYER_MODE_MONO;
	vfcd->luma_diff_chn_en = VFCD_AFRC_CTRL0_IS_DIFF_CHN_DIS;
	vfcd->chrm_diff_chn_en = VFCD_AFRC_CTRL1_IS_DIFF_CHN_DIS;
	vfcd->luma_target_sep_en = VFCD_AFRC_CTRL0_TARGET_SEP_DIS;
	vfcd->chrm_target_sep_en = VFCD_AFRC_CTRL1_TARGET_SEP_DIS;
	vfcd->luma_pixel_format = VFCD_AFRC_CTRL0_CORE_FMT_Y_UV;
	vfcd->chrm_pixel_format = VFCD_AFRC_CTRL1_CORE_FMT_Y_UV;
	vfcd->afrc0_raw_mode = VFCD_AFRC0_CTRL_RAW_MODE_RGR_1BLK;
	vfcd->afrc1_raw_mode = VFCD_AFRC1_CTRL_RAW_MODE_RGR_1BLK;
	vfcd->vt_yc_ratio = 2;
	vfcd->hz_yc_ratio = 2;

	if (vfcd->id == C4_ISP_VFCD_3) {
		vfcd->bayer_plane_sel = VFCD_MIF1_URGENT_BAYER_PLANE_SEL_FROM_C;
		vfcd->addr_reg_mode = VFCD_TOP_CTRL0_ADDR_REG_MODE_INNER_REG;
		vfcd->size_reg_mode = VFCD_TOP_CTRL0_SIZE_REG_MODE_INNER_REG;
		vfcd->pack_mode = VFCD_AFRC0_PARAM_PACK_MODE_EN;
	} else {
		vfcd->bayer_plane_sel = VFCD_MIF1_URGENT_BAYER_PLANE_SEL_FROM_YUV;
		vfcd->addr_reg_mode = VFCD_TOP_CTRL0_ADDR_REG_MODE_PORT_INPUT;
		vfcd->size_reg_mode = VFCD_TOP_CTRL0_SIZE_REG_MODE_INNER_REG;
		vfcd->pack_mode = VFCD_AFRC0_PARAM_PACK_MODE_DIS;
	}

	if (info->bpp == 8) {
		vfcd->compbits_y = VFCD_TOP_CTRL2_COMPBITS_Y_8BITS;
		vfcd->compbits_u = VFCD_TOP_CTRL2_COMPBITS_U_8BITS;
		vfcd->compbits_v = VFCD_TOP_CTRL2_COMPBITS_V_8BITS;

		vfcd->luma_max_ac_depth = 9;
		vfcd->chrm_max_ac_depth = 9;
		vfcd->luma_last_extend_en = VFCD_AFRC_CTRL0_LAST_EXTEND_DIS;
		vfcd->chrm_last_extend_en = VFCD_AFRC_CTRL1_LAST_EXTEND_DIS;
	} else if (info->bpp == 10) {
		vfcd->compbits_y = VFCD_TOP_CTRL2_COMPBITS_Y_10BITS;
		vfcd->compbits_u = VFCD_TOP_CTRL2_COMPBITS_U_10BITS;
		vfcd->compbits_v = VFCD_TOP_CTRL2_COMPBITS_V_10BITS;

		vfcd->luma_max_ac_depth = 9;
		vfcd->chrm_max_ac_depth = 9;
		vfcd->luma_last_extend_en = VFCD_AFRC_CTRL0_LAST_EXTEND_DIS;
		vfcd->chrm_last_extend_en = VFCD_AFRC_CTRL1_LAST_EXTEND_DIS;
	} else if (info->bpp == 12) {
		vfcd->compbits_y = VFCD_TOP_CTRL2_COMPBITS_Y_12BITS;
		vfcd->compbits_u = VFCD_TOP_CTRL2_COMPBITS_U_12BITS;
		vfcd->compbits_v = VFCD_TOP_CTRL2_COMPBITS_V_12BITS;

		vfcd->luma_max_ac_depth = 12;
		vfcd->chrm_max_ac_depth = 12;
		vfcd->luma_last_extend_en = VFCD_AFRC_CTRL0_LAST_EXTEND_EN;
		vfcd->chrm_last_extend_en = VFCD_AFRC_CTRL1_LAST_EXTEND_EN;
	}

	c4_isp_vfcd_cfg_top(isp, vfcd);
	c4_isp_vfcd_cfg_afrcd(isp, vfcd);
	c4_isp_vfcd_cfg_fmtup(isp, vfcd);
}

void c4_isp_vfcd_cfg_raw_rmif(struct c4_isp_device *isp,
			      struct c4_isp_vfcd_params *vfcd)
{
	u32 body0_ram_ofst = isp->fpga_env ? 128 : 64;
	u32 body1_ram_ofst = isp->fpga_env ? 256 : 128;
	u32 luma_fifo_size = isp->fpga_env ? 128 : 64;
	u32 chrm_fifo_size = isp->fpga_env ? 128 : 64;
	u32 stride = DIV_ROUND_UP(vfcd->hsize * vfcd->info->bpp, 512) * 4;
	u32 top_bits_mode = vfcd->info->bpp == 10 ? RMIF_TOP_CTRL_BITS_MODE_10IN10 :
			    vfcd->info->bpp == 12 ? RMIF_TOP_CTRL_BITS_MODE_10IN12 :
						    RMIF_TOP_CTRL_BITS_MODE_8;
	u8 mif0_bits_mode = vfcd->info->bpp == 10 ? 10 :
			    vfcd->info->bpp == 12 ? 9 : 1;
	u32 mif0_pack_mode = vfcd->info->bpp == 10 ? RMIF_MIF0_CTRL5_PACK_MODE_1X :
			     vfcd->info->bpp == 12 ? RMIF_MIF0_CTRL5_PACK_MODE_1X :
						     RMIF_MIF0_CTRL5_PACK_MODE_2X;

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_WIND_MODE_MASK,
				RMIF_MIF0_CTRL1_WIND_MODE_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_BADDR_MODE_MASK,
				RMIF_MIF0_CTRL1_BADDR_MODE_EN);

	/* Select rmif as input port */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_AFBC_VD_SEL_MASK,
				VFCD_TOP_CTRL0_AFBC_VD_SEL_RDMIF);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_AFBC_GCLK_CTRL_MASK,
				VFCD_TOP_CTRL0_AFBC_GCLK_CTRL(0x2a));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_BODY0_RAM_OFST_MASK,
				VFCD_TOP_CTRL2_BODY0_RAM_OFST(body0_ram_ofst));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_BODY1_RAM_OFST_MASK,
				VFCD_TOP_CTRL2_BODY1_RAM_OFST(body1_ram_ofst));

	/* VFCD enable */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_VFCD_EN_MASK,
				VFCD_TOP_CTRL2_VFCD_EN);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_CONV_CTRL, vfcd->id),
				VFCD_AFBC_CONV_CTRL_FMT_MODE_MASK,
				VFCD_AFBC_CONV_CTRL_FMT_MODE_RAW);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_LUMA_ONLY_MASK,
				RMIF_TOP_CTRL_LUMA_ONLY_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_LATENCY_MODE_MASK,
				RMIF_TOP_CTRL_LATENCY_MODE_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_X_REV_MASK,
				RMIF_TOP_CTRL_X_REV_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_Y_REV_MASK,
				RMIF_TOP_CTRL_Y_REV_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_PLANE_MODE_MASK,
				RMIF_TOP_CTRL_PLANE_MODE_1PLANE);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_FMT_MODE_MASK,
				RMIF_TOP_CTRL_FMT_MODE_444);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_BITS_MODE_MASK,
				top_bits_mode);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_FIFO_SIZE, vfcd->id),
			  RMIF_FIFO_SIZE_LUMA(luma_fifo_size) |
			  RMIF_FIFO_SIZE_CHRM(chrm_fifo_size));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_MIF0_EN_MASK,
				RMIF_MIF0_CTRL1_MIF0_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_MIF0_BURST_LEN_MASK,
				RMIF_MIF0_CTRL1_MIF0_BURST_LEN_BURST8);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL2, vfcd->id),
				RMIF_MIF0_CTRL2_BUBBLE_MASK,
				RMIF_MIF0_CTRL2_BUBBLE(0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL3, vfcd->id),
				RMIF_MIF0_CTRL3_MIF0_F0_STRIDE_MASK,
				RMIF_MIF0_CTRL3_MIF0_F0_STRIDE(stride));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL5, vfcd->id),
				RMIF_MIF0_CTRL5_PACK_MODE_MASK,
				mif0_pack_mode);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL5, vfcd->id),
				RMIF_MIF0_CTRL5_BITS_MODE_MASK,
				RMIF_MIF0_CTRL5_BITS_MODE(mif0_bits_mode));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL4, vfcd->id),
			 RMIF_MIF0_CTRL4_BADDR(vfcd->luma_body_base_addr));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SCOPE_X, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SCOPE_Y, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC1_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC1_YSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC2_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC2_YSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC3_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC3_YSIZE, vfcd->id), 0);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_LUMA_SIZE, vfcd->id),
			  VFCD_POST_LUMA_SIZE_HSIZE(vfcd->hsize) |
			  VFCD_POST_LUMA_SIZE_VSIZE(vfcd->vsize));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_CTRL, vfcd->id),
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_RPT_PIX_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_INI_PHASE(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_RPT_P0_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_YC_RATIO_1V1 |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE0_ALWAYS_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_RPT_LAST_DIS_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE0_NRPT_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_RPT_LINE0_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_SKIP_LINE_NUM(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_INI_PHASE(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE_STEP(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_W, vfcd->id),
			  VFCD_AFBC_VD_CFMT_W_CVFMT_W(vfcd->hsize) |
			  VFCD_AFBC_VD_CFMT_W_CHFMT_W(vfcd->hsize));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_H, vfcd->id),
				VFCD_AFBC_VD_CFMT_H_CFMT_H_MASK,
				VFCD_AFBC_VD_CFMT_H_CFMT_H(0));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_H, vfcd->id),
				VFCD_AFBC_VD_CFMT_H_UV_SWAP_MASK,
				VFCD_AFBC_VD_CFMT_H_UV_SWAP_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_PAD_DUMY_DATA, vfcd->id),
			  VFCD_PAD_DUMY_DATA_CHRM_DATA(2048) |
			  VFCD_PAD_DUMY_DATA_LUMA_DATA(0));

	c4_isp_vfcd_cfg_rmif_ldf_orig(isp, vfcd);
}

void c4_isp_vfcd_cfg_nv12_rmif(struct c4_isp_device *isp,
			       struct c4_isp_vfcd_params *vfcd)
{
	u32 body0_ram_ofst = isp->fpga_env ? 128 : 64;
	u32 body1_ram_ofst = isp->fpga_env ? 256 : 128;
	u32 luma_fifo_size = isp->fpga_env ? 128 : 64;
	u32 chrm_fifo_size = isp->fpga_env ? 128 : 64;
	u32 stride = DIV_ROUND_UP(vfcd->hsize * vfcd->info->bpp, 512) * 4;
	u32 top_bits_mode = vfcd->info->bpp == 10 ? RMIF_TOP_CTRL_BITS_MODE_10IN10 :
			    vfcd->info->bpp == 12 ? RMIF_TOP_CTRL_BITS_MODE_10IN12 :
						    RMIF_TOP_CTRL_BITS_MODE_8;
	u8 mif0_bits_mode = vfcd->info->bpp == 10 ? 10 :
			    vfcd->info->bpp == 12 ? 9 : 1;
	u32 mif0_pack_mode = vfcd->info->bpp == 10 ? RMIF_MIF0_CTRL5_PACK_MODE_1X :
			     vfcd->info->bpp == 12 ? RMIF_MIF0_CTRL5_PACK_MODE_1X :
						     RMIF_MIF0_CTRL5_PACK_MODE_2X;
	u8 mif1_bits_mode = vfcd->info->bpp == 10 ? 10 :
			    vfcd->info->bpp == 12 ? 9 : 2;
	u32 mif1_pack_mode = vfcd->info->bpp == 10 ? RMIF_MIF1_CTRL5_PACK_MODE_1X :
			     vfcd->info->bpp == 12 ? RMIF_MIF1_CTRL5_PACK_MODE_2X :
						     RMIF_MIF1_CTRL5_PACK_MODE_2X;

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_WIND_MODE_MASK,
				RMIF_MIF0_CTRL1_WIND_MODE_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_BADDR_MODE_MASK,
				RMIF_MIF0_CTRL1_BADDR_MODE_EN);

	/* Select rmif as input port */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_AFBC_VD_SEL_MASK,
				VFCD_TOP_CTRL0_AFBC_VD_SEL_RDMIF);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL0, vfcd->id),
				VFCD_TOP_CTRL0_AFBC_GCLK_CTRL_MASK,
				VFCD_TOP_CTRL0_AFBC_GCLK_CTRL(0x2a));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_BODY0_RAM_OFST_MASK,
				VFCD_TOP_CTRL2_BODY0_RAM_OFST(body0_ram_ofst));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_BODY1_RAM_OFST_MASK,
				VFCD_TOP_CTRL2_BODY1_RAM_OFST(body1_ram_ofst));

	/* VFCD enable */
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_TOP_CTRL2, vfcd->id),
				VFCD_TOP_CTRL2_VFCD_EN_MASK,
				VFCD_TOP_CTRL2_VFCD_EN);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_CONV_CTRL, vfcd->id),
				VFCD_AFBC_CONV_CTRL_FMT_MODE_MASK,
				VFCD_AFBC_CONV_CTRL_FMT_MODE_YUV420);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_LUMA_ONLY_MASK,
				RMIF_TOP_CTRL_LUMA_ONLY_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_LATENCY_MODE_MASK,
				RMIF_TOP_CTRL_LATENCY_MODE_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_X_REV_MASK,
				RMIF_TOP_CTRL_X_REV_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_Y_REV_MASK,
				RMIF_TOP_CTRL_Y_REV_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_PLANE_MODE_MASK,
				RMIF_TOP_CTRL_PLANE_MODE_2PLANE);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_FMT_MODE_MASK,
				RMIF_TOP_CTRL_FMT_MODE_420);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_TOP_CTRL, vfcd->id),
				RMIF_TOP_CTRL_BITS_MODE_MASK,
				top_bits_mode);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_FIFO_SIZE, vfcd->id),
			  RMIF_FIFO_SIZE_LUMA(luma_fifo_size) |
			  RMIF_FIFO_SIZE_CHRM(chrm_fifo_size));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_MIF0_EN_MASK,
				RMIF_MIF0_CTRL1_MIF0_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL1, vfcd->id),
				RMIF_MIF0_CTRL1_MIF0_BURST_LEN_MASK,
				RMIF_MIF0_CTRL1_MIF0_BURST_LEN_BURST8);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL2, vfcd->id),
				RMIF_MIF0_CTRL2_BUBBLE_MASK,
				RMIF_MIF0_CTRL2_BUBBLE(0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL3, vfcd->id),
				RMIF_MIF0_CTRL3_MIF0_F0_STRIDE_MASK,
				RMIF_MIF0_CTRL3_MIF0_F0_STRIDE(stride));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL5, vfcd->id),
				RMIF_MIF0_CTRL5_PACK_MODE_MASK,
				mif0_pack_mode);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL5, vfcd->id),
				RMIF_MIF0_CTRL5_BITS_MODE_MASK,
				RMIF_MIF0_CTRL5_BITS_MODE(mif0_bits_mode));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL4, vfcd->id),
			 RMIF_MIF0_CTRL4_BADDR(vfcd->luma_body_base_addr));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SCOPE_X, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SCOPE_Y, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC1_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC1_YSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC2_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC2_YSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC3_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_LUMA_SLC3_YSIZE, vfcd->id), 0);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL1, vfcd->id),
				RMIF_MIF1_CTRL1_MIF1_EN_MASK,
				RMIF_MIF1_CTRL1_MIF1_EN);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL1, vfcd->id),
				RMIF_MIF1_CTRL1_BURST_LEN_MASK,
				RMIF_MIF1_CTRL1_BURST_LEN_BURST8);

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL3, vfcd->id),
				RMIF_MIF1_CTRL3_MIF0_F0_STRIDE_MASK,
				RMIF_MIF1_CTRL3_MIF0_F0_STRIDE(stride));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL5, vfcd->id),
				RMIF_MIF1_CTRL5_PACK_MODE_MASK,
				mif1_pack_mode);
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL5, vfcd->id),
				RMIF_MIF1_CTRL5_BITS_MODE_MASK,
				RMIF_MIF1_CTRL5_BITS_MODE(mif1_bits_mode));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL4, vfcd->id),
			  RMIF_MIF1_CTRL4_BADDR(vfcd->chrm_body_base_addr));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SCOPE_X, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SCOPE_Y, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SLC1_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SLC1_YSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SLC2_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SLC2_YSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SLC3_XSIZE, vfcd->id), 0);
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_CHRM_SLC3_YSIZE, vfcd->id), 0);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_POST_LUMA_SIZE, vfcd->id),
			  VFCD_POST_LUMA_SIZE_HSIZE(vfcd->hsize) |
			  VFCD_POST_LUMA_SIZE_VSIZE(vfcd->vsize));

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_CTRL, vfcd->id),
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_RPT_PIX_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_INI_PHASE(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_RPT_P0_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_YC_RATIO_1V1 |
			  VFCD_AFBC_VD_CFMT_CTRL_CHFMT_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE0_ALWAYS_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_RPT_LAST_DIS_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE0_NRPT_EN |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_RPT_LINE0_DIS |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_SKIP_LINE_NUM(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_INI_PHASE(0) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_PHASE_STEP(16) |
			  VFCD_AFBC_VD_CFMT_CTRL_CVFMT_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_W, vfcd->id),
			  VFCD_AFBC_VD_CFMT_W_CVFMT_W(vfcd->hsize) |
			  VFCD_AFBC_VD_CFMT_W_CHFMT_W(vfcd->hsize));

	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_H, vfcd->id),
				VFCD_AFBC_VD_CFMT_H_CFMT_H_MASK,
				VFCD_AFBC_VD_CFMT_H_CFMT_H(vfcd->vsize));
	c4_isp_base_update_bits(isp, C4_ISP_VFCD_REG(VFCD_AFBC_VD_CFMT_H, vfcd->id),
				VFCD_AFBC_VD_CFMT_H_UV_SWAP_MASK,
				VFCD_AFBC_VD_CFMT_H_UV_SWAP_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_PAD_DUMY_DATA, vfcd->id),
			  VFCD_PAD_DUMY_DATA_CHRM_DATA(2048) |
			  VFCD_PAD_DUMY_DATA_LUMA_DATA(0));

	c4_isp_vfcd_cfg_rmif_ldf_orig(isp, vfcd);
}

void c4_isp_vfcd_cfg_chnl_buff(struct c4_isp_device *isp, struct c4_isp_vfcd_params *vfcd)
{
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFBC_BODY_BADDR, vfcd->id),
			  VFCD_AFBC_BODY_BADDR_ADDR(vfcd->luma_body_base_addr));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(VFCD_AFRC_CHRM_BODY_BADDR, vfcd->id),
			  VFCD_AFBC_BODY_BADDR_ADDR(vfcd->chrm_body_base_addr));
}

void c4_isp_vfcd_cfg_rmif_buff(struct c4_isp_device *isp, struct c4_isp_vfcd_params *vfcd)
{
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_MIF0_CTRL4, vfcd->id),
			  RMIF_MIF0_CTRL4_BADDR(vfcd->luma_body_base_addr));
	c4_isp_base_write(isp, C4_ISP_VFCD_REG(RMIF_MIF1_CTRL4, vfcd->id),
			  RMIF_MIF0_CTRL4_BADDR(vfcd->chrm_body_base_addr));
}
