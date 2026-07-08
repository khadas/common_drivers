// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

#define C4_ISP_VFCE(reg, id) ((reg) + (id) * 0x400)
#define C4_ISP_VFCE_WMIF(reg, vid, plane) (C4_ISP_VFCE(reg, vid) + (plane) * 0x40)

static void c4_isp_vfce_cfg_top(struct c4_isp_device *isp,
				struct c4_isp_vfce_params *vfce)
{
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_TOP0_CTRL_0, vfce->id),
			  VFCE_TOP0_CTRL_0_GCLK_CTRL_TOP_GATING |
			  VFCE_TOP0_CTRL_0_GCLK_CTRL_CORE_GATING |
			  VFCE_TOP0_CTRL_0_GCLK_CTRL_RAM_GATING);

	/* Select vfce mode */
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_TOP0_CTRL_1, vfce->id),
			  vfce->ram_offset_mode |
			  VFCE_TOP0_CTRL_1_MIF_MODE_VFCE |
			  VFCE_TOP0_CTRL_1_GCLK_CTRL_CHNL_GATING);

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_TOP0_CONV_BUF_OFST, vfce->id),
			  VFCE_TOP0_CONV_BUF_OFST_CBUF_0_OFFSET(0) |
			  VFCE_TOP0_CONV_BUF_OFST_CBUF_1_OFFSET(vfce->cbuf_offset));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_TOP0_DS_BUF_OFST, vfce->id),
			  VFCE_TOP0_DS_BUF_OFST_OFFSET(0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_TOP0_HEAD_BUF_OFST, vfce->id),
			  VFCE_TOP0_HEAD_BUF_OFST_0_OFFSET(vfce->head_buf_ofst0) |
			  VFCE_TOP0_HEAD_BUF_OFST_1_OFFSET(vfce->head_buf_ofst1));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_TOP0_BODY_BUF_OFST, vfce->id),
			  VFCE_TOP0_BODY_BUF_OFST_0_OFFSET(vfce->body_buf_ofst0) |
			  VFCE_TOP0_BODY_BUF_OFST_1_OFFSET(vfce->body_buf_ofst1));
}

static void c4_isp_vfce_cfg_afrce(struct c4_isp_device *isp,
				  struct c4_isp_vfce_params *vfce)
{
	const struct c4_isp_core_format_info *info = vfce->info;
	enum c4_isp_vfce_ids id = vfce->id;
	u8 last_th0 = 0;
	u8 last_th1 = 0;
	u8 ac_depth0 = 0;
	u8 ac_depth1 = 0;
	u32 last_extend_en0 = 0;
	u32 last_extend_en1 = 0;

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_PIXEL_TYPE, id),
			  info->pixel_type0 | info->pixel_type1);

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_PIXEL_DEPTH, id),
			  VFCE_AFRCE_CORE_PIXEL_DEPTH_0(info->bpp) |
			  VFCE_AFRCE_CORE_PIXEL_DEPTH_1(info->bpp));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_TARGET_SIZE, id),
			  VFCE_AFRCE_CORE_TARGET_SIZE_BYTE_0(vfce->target_byte0) |
			  VFCE_AFRCE_CORE_TARGET_SIZE_BYTE_1(vfce->target_byte1));

	if (info->bpp == 8 || info->bpp == 10) {
		last_th0 = 9;
		ac_depth0 = 9;
		last_th1 = 9;
		ac_depth1 = 9;
		last_extend_en0 = VFCE_AFRCE_CORE_HEADER_CTRL_EXTEND_EN_0_DIS;
		last_extend_en1 = VFCE_AFRCE_CORE_HEADER_CTRL_EXTEND_EN_1_DIS;
	} else if (info->bpp == 12) {
		last_th0 = 12;
		ac_depth0 = 12;
		last_th1 = 12;
		ac_depth1 = 12;
		last_extend_en0 = VFCE_AFRCE_CORE_HEADER_CTRL_EXTEND_EN_0_EN;
		last_extend_en1 = VFCE_AFRCE_CORE_HEADER_CTRL_EXTEND_EN_1_EN;
	}

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_LAST_MAX_AC, id),
			  VFCE_AFRCE_CORE_LAST_MAX_AC_DEPTH_1(ac_depth1) |
			  VFCE_AFRCE_CORE_LAST_MAX_AC_DEPTH_0(ac_depth0) |
			  VFCE_AFRCE_CORE_LAST_MAX_AC_LAST_TH_0(last_th0) |
			  VFCE_AFRCE_CORE_LAST_MAX_AC_LAST_TH_1(last_th1));

	/* NO_HEAD, only support fix compress */
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_HEADER_CTRL, id),
			  last_extend_en1 | last_extend_en0 |
			  VFCE_AFRCE_CORE_HEADER_CTRL_PACK_MODE_3_EN |
			  VFCE_AFRCE_CORE_HEADER_CTRL_PACK_MODE_2_EN |
			  VFCE_AFRCE_CORE_HEADER_CTRL_PACK_MODE_1_NO_HEAD |
			  VFCE_AFRCE_CORE_HEADER_CTRL_PACK_MODE_0_NO_HEAD |
			  VFCE_AFRCE_CORE_HEADER_CTRL_RAW_MODE_EN_3_EN |
			  VFCE_AFRCE_CORE_HEADER_CTRL_RAW_MODE_EN_2_EN |
			  VFCE_AFRCE_CORE_HEADER_CTRL_RAW_MODE_EN_1_EN |
			  VFCE_AFRCE_CORE_HEADER_CTRL_RAW_MODE_EN_0_EN);

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_PACK_MODE_MIN_BYTE, id),
			  VFCE_AFRCE_CORE_PACK_MODE_MIN_BYTE_0(4) |
			  VFCE_AFRCE_CORE_PACK_MODE_MIN_BYTE_1(4));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_DICT_ERROR_TH, id),
			  VFCE_AFRCE_CORE_DICT_ERROR_TH_1(25) |
			  VFCE_AFRCE_CORE_DICT_ERROR_TH_0(25));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_DICT_ENTER_TH, id),
			  VFCE_AFRCE_CORE_DICT_ENTER_TH_1(0) |
			  VFCE_AFRCE_CORE_DICT_ENTER_TH_0(0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_CORE_DICT_CTRL, id),
			  VFCE_AFRCE_CORE_DICT_CTRL_EN_1_DIS |
			  VFCE_AFRCE_CORE_DICT_CTRL_EN_0_DIS |
			  VFCE_AFRCE_CORE_DICT_CTRL_CONT_TH_1(1) |
			  VFCE_AFRCE_CORE_DICT_CTRL_CONT_TH_0(1));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_AFRCE_INPUT_CTRL, id),
			  vfce->block_mode |
			  VFCE_AFRCE_INPUT_CTRL_XOFST(info->bayer_x_ofst) |
			  VFCE_AFRCE_INPUT_CTRL_YOFST(info->bayer_y_ofst) |
			  vfce->bayer_mode |
			  vfce->pixel_format |
			  vfce->format_mode |
			  vfce->input_yuv_format |
			  VFCE_AFRCE_INPUT_CTRL_IS_RGBA_0_YUV_HEADER |
			  VFCE_AFRCE_INPUT_CTRL_IS_RGBA_1_YUV_HEADER |
			  VFCE_AFRCE_INPUT_CTRL_IS_DIFF_CHN_DIS_1V1 |
			  VFCE_AFRCE_INPUT_CTRL_RGB2YUV_DIS |
			  vfce->raw_data_mode |
			  vfce->raw_data_csc_en |
			  info->vfce_grgb_comb_en0 | info->vfce_grgb_comb_en1);
}

static void c4_isp_vfce_cfg_wmif(struct c4_isp_device *isp,
				 struct c4_isp_vfce_params *vfce)
{
	u32 plane0_depth = isp->fpga_env ? 64 : 32;
	u32 plane1_depth = isp->fpga_env ? 64 : 32;

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE0_MODE, vfce->id),
			  VFCE_MIF_PLANE0_MODE_BURST_MODE_BURST8 |
			  VFCE_MIF_PLANE0_MODE_STRIDE_MODE_DIS |
			  VFCE_MIF_PLANE0_MODE_MMU_MODE_DIS |
			  VFCE_MIF_PLANE0_MODE_MMU_PAGE_MODE_4K_PAGE |
			  VFCE_MIF_PLANE0_MODE_ALIGN_MODE_16BYTE_ALIGN |
			  VFCE_MIF_PLANE0_MODE_LOOP_MODE_DIS |
			  VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST |
			  VFCE_MIF_PLANE0_MODE_ARB_SE_RST_DIS |
			  VFCE_MIF_PLANE0_MODE_WEIGHT_CH0(8) |
			  VFCE_MIF_PLANE0_MODE_WEIGHT_CH1(4) |
			  VFCE_MIF_PLANE0_MODE_AWBLK_LAST0_DIS |
			  VFCE_MIF_PLANE0_MODE_AWBLK_LAST1_DIS |
			  VFCE_MIF_PLANE0_MODE_MIF_URGENT(3) |
			  VFCE_MIF_PLANE0_MODE_REV_MODE_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE0_SIZE, vfce->id),
			  VFCE_MIF_PLANE0_SIZE_BUFF_DEPTH(plane0_depth) |
			  VFCE_MIF_PLANE0_SIZE_UNCMP_SIZE(vfce->uncmp_size0) |
			  VFCE_MIF_PLANE0_SIZE_CMD_BLK_SIZE(3) |
			  VFCE_MIF_PLANE0_SIZE_DDR_BLK_SIZE(1));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE0_LINE, vfce->id),
			  VFCE_MIF_PLANE0_LINE_LINE_STRIDE(0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE1_MODE, vfce->id),
			  VFCE_MIF_PLANE1_MODE_BURST_MODE_BURST8 |
			  VFCE_MIF_PLANE1_MODE_STRIDE_MODE_DIS |
			  VFCE_MIF_PLANE1_MODE_MMU_MODE_DIS |
			  VFCE_MIF_PLANE1_MODE_MMU_PAGE_MODE_4K_PAGE |
			  VFCE_MIF_PLANE1_MODE_ALIGN_MODE_16BYTE_ALIGN |
			  VFCE_MIF_PLANE1_MODE_LOOP_MODE_DIS |
			  VFCE_MIF_PLANE1_MODE_LOOP_SYNC_FRM_VOFST |
			  VFCE_MIF_PLANE1_MODE_ARB_SE_RST_DIS |
			  VFCE_MIF_PLANE1_MODE_WEIGHT_CH0(8) |
			  VFCE_MIF_PLANE1_MODE_WEIGHT_CH1(4) |
			  VFCE_MIF_PLANE1_MODE_AWBLK_LAST0_DIS |
			  VFCE_MIF_PLANE1_MODE_AWBLK_LAST1_DIS |
			  VFCE_MIF_PLANE1_MODE_MIF_URGENT(3) |
			  VFCE_MIF_PLANE1_MODE_REV_MODE_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE1_SIZE, vfce->id),
			  VFCE_MIF_PLANE1_SIZE_BUFF_DEPTH(plane1_depth) |
			  VFCE_MIF_PLANE1_SIZE_UNCMP_SIZE(vfce->uncmp_size1) |
			  VFCE_MIF_PLANE1_SIZE_CMD_BLK_SIZE(3) |
			  VFCE_MIF_PLANE1_SIZE_DDR_BLK_SIZE(1));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE1_LINE, vfce->id),
			  VFCE_MIF_PLANE1_LINE_LINE_STRIDE(0));
}

static void c4_isp_vfce_cfg_chnl(struct c4_isp_device *isp,
				 struct c4_isp_vfce_params *vfce)
{
	u32 cmp_y_map = 0;
	u32 cmp_c_map = 0;

	if (vfce->info->bpp == 8) {
		cmp_y_map = VFCE_CHNL0_MODE_ENC_BITS_LUMA_8BITS;
		cmp_c_map = VFCE_CHNL0_MODE_ENC_BITS_CHRM_8BITS;
	} else if (vfce->info->bpp == 10) {
		cmp_y_map = VFCE_CHNL0_MODE_ENC_BITS_LUMA_10BITS;
		cmp_c_map = VFCE_CHNL0_MODE_ENC_BITS_CHRM_10BITS;
	} else if (vfce->info->bpp == 12) {
		cmp_y_map = VFCE_CHNL0_MODE_ENC_BITS_LUMA_12BITS;
		cmp_c_map = VFCE_CHNL0_MODE_ENC_BITS_CHRM_12BITS;
	}

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_MODE, vfce->id),
			  VFCE_CHNL0_MODE_FMT444_COMB_444_8BITS_COMB |
			  vfce->inp_format |
			  vfce->enc_format |
			  cmp_c_map | cmp_y_map |
			  VFCE_CHNL0_MODE_ENC_ALIGN_EN |
			  vfce->bayer_input_plane |
			  vfce->frame_ctrl_plane |
			  VFCE_CHNL0_MODE_CORE_SEL_AFRC |
			  VFCE_CHNL0_MODE_422TO420_MODE_0 |
			  VFCE_CHNL0_MODE_444TO422_MODE_0 |
			  VFCE_CHNL0_MODE_OVERLAP_CUT_DIS |
			  VFCE_CHNL0_MODE_DIN_CUT_EN |
			  VFCE_CHNL0_MODE_AFRC_HEAD_MODE_NO_HEAD |
			  vfce->uv_swap);

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_CTRL, vfce->id),
			  VFCE_CHNL0_CTRL_TRANS_CTRL_EN |
			  VFCE_CHNL0_CTRL_TRANS_THR_NUM(0x25) |
			  VFCE_CHNL0_CTRL_PIP_MODE_DIS |
			  VFCE_CHNL0_CTRL_PIP_INI_CTRL_0 |
			  vfce->yc_ctrl_unlink | vfce->yc_size_unlink |
			  vfce->yc_hsize_uncal | vfce->yc_vsize_uncal |
			  VFCE_CHNL0_CTRL_TOP_FORCE_EN(4));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_SLICE_CTRL, vfce->id),
			  VFCE_CHNL0_SLICE_CTRL_H_SLICE_MODE_DIS |
			  VFCE_CHNL0_SLICE_CTRL_V_SLICE_MODE_DIS |
			  VFCE_CHNL0_SLICE_CTRL_H_SLICE_NUM(4) |
			  VFCE_CHNL0_SLICE_CTRL_V_SLICE_NUM(1));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_SIZE_IN, vfce->id),
			  VFCE_CHNL0_SIZE_IN_VSIZE_BG(vfce->vsize) |
			  VFCE_CHNL0_SIZE_IN_HSIZE_BG(vfce->hsize));

	if (vfce->yc_size_unlink)
		c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_SIZE_IN, vfce->id),
				  VFCE_CHNL0_SIZE_IN_VSIZE_BG(vfce->vsize >> vfce->yc_vsize_sft) |
				  VFCE_CHNL0_SIZE_IN_HSIZE_BG(vfce->hsize >> vfce->yc_hsize_sft));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_PIXEL_IN_HOR_SCOPE, vfce->id),
			  VFCE_CHNL0_PIXEL_IN_HOR_SCOPE_ENC_BGN_H(0) |
			  VFCE_CHNL0_PIXEL_IN_HOR_SCOPE_ENC_END_H(0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_PIXEL_IN_VER_SCOPE, vfce->id),
			  VFCE_CHNL0_PIXEL_IN_VER_SCOPE_ENC_BGN_H(0) |
			  VFCE_CHNL0_PIXEL_IN_VER_SCOPE_ENC_END_H(0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_OVERLAP_HOR, vfce->id),
			  VFCE_CHNL0_OVERLAP_HOR_BGN_H(vfce->ovlp_win_h_bgn) |
			  VFCE_CHNL0_OVERLAP_HOR_END_H(vfce->ovlp_win_h_end));

	if (vfce->yc_size_unlink)
		c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_OVERLAP_HOR, vfce->id),
				  VFCE_CHNL0_OVERLAP_HOR_BGN_H(vfce->ovlp_win_h_bgn >> vfce->yc_hsize_sft) |
				  VFCE_CHNL0_OVERLAP_HOR_END_H(vfce->ovlp_win_h_end >> vfce->yc_hsize_sft));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_OVERLAP_VER, vfce->id),
			  VFCE_CHNL0_OVERLAP_VER_BGN_H(0) |
			  VFCE_CHNL0_OVERLAP_VER_END_H(0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_HEAD0_BADDR, vfce->id),
			  VFCE_CHNL0_HEAD0_BADDR_ADDR(vfce->head_addr_0));
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_HEAD1_BADDR, vfce->id),
			  VFCE_CHNL0_HEAD1_BADDR_ADDR(vfce->head_addr_1));
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_BODY0_BADDR, vfce->id),
			  VFCE_CHNL0_BODY0_BADDR_ADDR(vfce->body_addr_0));
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_BODY1_BADDR, vfce->id),
			  VFCE_CHNL0_BODY1_BADDR_ADDR(vfce->body_addr_1));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_ENABLE, vfce->id),
			  VFCE_CHNL0_ENABLE_CHNL_ENABLE);
}

static void c4_isp_vfce_cfg_chnl_ldf_comp(struct c4_isp_device *isp,
				   struct c4_isp_vfce_params *vfce)
{
	u8 block_vsft_y;
	u8 block_vsft_c;
	u32 plane_ldf_mode;

	if (vfce->block_mode == VFCE_AFRCE_INPUT_CTRL_BLOCK_MODE_32X2)
		block_vsft_y = 1;
	else
		block_vsft_y = 2;

	if (vfce->format_mode == VFCE_AFRCE_INPUT_CTRL_INPUT_FORMAT_MODE_BAYER)
		block_vsft_c = 2;
	else
		block_vsft_c = block_vsft_y + 1;

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE0_LOOP, vfce->id),
			  VFCE_MIF_PLANE0_LOOP_NUM(vfce->wr_ldf_vsize >> block_vsft_y) |
			  VFCE_MIF_PLANE0_LOOP_INI(0));
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_MIF_PLANE1_LOOP, vfce->id),
			  VFCE_MIF_PLANE1_LOOP_NUM(vfce->wr_ldf_vsize >> block_vsft_c) |
			  VFCE_MIF_PLANE1_LOOP_INI(0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCE(VFCE_MIF_PLANE0_MODE, vfce->id),
				VFCE_MIF_PLANE0_MODE_LOOP_SYNC_MASK,
				vfce->wr_loop_sync);
	c4_isp_base_update_bits(isp, C4_ISP_VFCE(VFCE_MIF_PLANE1_MODE, vfce->id),
				VFCE_MIF_PLANE1_MODE_LOOP_SYNC_MASK,
				vfce->wr_loop_sync);

	plane_ldf_mode = vfce->wr_ldf_en ? VFCE_MIF_PLANE0_MODE_LOOP_MODE_EN :
					   VFCE_MIF_PLANE0_MODE_LOOP_MODE_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_VFCE(VFCE_MIF_PLANE0_MODE, vfce->id),
				VFCE_MIF_PLANE0_MODE_LOOP_MODE_MASK,
				plane_ldf_mode);

	plane_ldf_mode = vfce->wr_ldf_en ? VFCE_MIF_PLANE1_MODE_LOOP_MODE_EN :
					   VFCE_MIF_PLANE1_MODE_LOOP_MODE_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_VFCE(VFCE_MIF_PLANE1_MODE, vfce->id),
				VFCE_MIF_PLANE1_MODE_LOOP_MODE_MASK,
				plane_ldf_mode);
}

static void c4_isp_vfce_cfg_wmif_ldf_orig(struct c4_isp_device *isp,
					  struct c4_isp_vfce_params *vfce,
					  enum c4_isp_planes plane)
{
	u32 ddr_loop_en = vfce->wr_ldf_en ? ISP_WMIF_CTRL8_DDR_LOOP_EN :
					    ISP_WMIF_CTRL8_DDR_LOOP_DIS;

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL8, vfce->id, plane),
				ISP_WMIF_CTRL8_DDR_MAXIMUM_MASK,
				ISP_WMIF_CTRL8_DDR_MAXIMUM(vfce->wr_ldf_vsize));

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL8, vfce->id, plane),
				ISP_WMIF_CTRL8_DDR_LOOP_MODE_MASK,
				ISP_WMIF_CTRL8_DDR_LOOP_MODE(0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL8, vfce->id, plane),
				ISP_WMIF_CTRL8_DDR_LOOP_EN_MASK, ddr_loop_en);
}

void c4_isp_vfce_cfg_raw_comp(struct c4_isp_device *isp,
			      struct c4_isp_vfce_params *vfce)
{
	vfce->inp_format = VFCE_CHNL0_MODE_INPUT_FORMAT_444;
	vfce->enc_format = VFCE_CHNL0_MODE_ENC_FORMAT_YUV444;
	vfce->block_mode = VFCE_AFRCE_INPUT_CTRL_BLOCK_MODE_0;
	vfce->bayer_mode = VFCE_AFRCE_INPUT_CTRL_BAYER_MODE_BAYER2X2;
	vfce->pixel_format = VFCE_AFRCE_INPUT_CTRL_PIXEL_FORMAT_BAYER_2PLANE;
	vfce->input_yuv_format = VFCE_AFRCE_INPUT_CTRL_INPUT_YUV_FORMAT_YUV444;
	vfce->format_mode = VFCE_AFRCE_INPUT_CTRL_INPUT_FORMAT_MODE_BAYER;
	vfce->raw_data_mode = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_MODE_RB_GG;
	vfce->uv_swap = VFCE_CHNL0_MODE_UV_SWAP_DIS;
	vfce->uncmp_size0 = (vfce->target_byte0 + vfce->target_byte1) / 2;
	vfce->uncmp_size1 = (vfce->target_byte0 + vfce->target_byte1) / 2;

	vfce->yc_ctrl_unlink = VFCE_CHNL0_CTRL_LINK_YC_CTRL_UNLINK;
	vfce->yc_size_unlink = VFCE_CHNL0_CTRL_LINK_YC_SIZE_UNLINK;
	vfce->yc_hsize_uncal = VFCE_CHNL0_CTRL_LINK_YC_HSIZE_CAL;
	vfce->yc_vsize_uncal = VFCE_CHNL0_CTRL_LINK_YC_VSIZE_CAL;
	vfce->yc_hsize_sft = 0;
	vfce->yc_vsize_sft = 0;
	vfce->cbuf_offset = 1024;

	vfce->ovlp_win_h_bgn = 2;
	vfce->ovlp_win_h_end = 2;

	c4_isp_vfce_cfg_top(isp, vfce);
	c4_isp_vfce_cfg_afrce(isp, vfce);
	c4_isp_vfce_cfg_wmif(isp, vfce);
	c4_isp_vfce_cfg_chnl(isp, vfce);

	c4_isp_vfce_cfg_chnl_ldf_comp(isp, vfce);
}

void c4_isp_vfce_cfg_yuv420_comp(struct c4_isp_device *isp,
				 struct c4_isp_vfce_params *vfce)
{
	vfce->inp_format = VFCE_CHNL0_MODE_INPUT_FORMAT_420;
	vfce->enc_format = VFCE_CHNL0_MODE_ENC_FORMAT_YUV420;
	vfce->bayer_mode = VFCE_AFRCE_INPUT_CTRL_BAYER_MODE_BAYER2X2;
	vfce->pixel_format = VFCE_AFRCE_INPUT_CTRL_PIXEL_FORMAT_Y_UV;
	vfce->input_yuv_format = VFCE_AFRCE_INPUT_CTRL_INPUT_YUV_FORMAT_YUV420;
	vfce->format_mode = VFCE_AFRCE_INPUT_CTRL_INPUT_FORMAT_MODE_YUV;
	vfce->raw_data_mode = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_MODE_RG_GB;
	vfce->raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_DIS;
	vfce->uv_swap = VFCE_CHNL0_MODE_UV_SWAP_EN;
	vfce->uncmp_size0 = vfce->target_byte0;
	vfce->uncmp_size1 = vfce->target_byte1;

	vfce->yc_ctrl_unlink = VFCE_CHNL0_CTRL_LINK_YC_CTRL_UNLINK;
	vfce->yc_size_unlink = VFCE_CHNL0_CTRL_LINK_YC_SIZE_UNLINK;
	vfce->yc_hsize_uncal = VFCE_CHNL0_CTRL_LINK_YC_HSIZE_UNCAL;
	vfce->yc_vsize_uncal = VFCE_CHNL0_CTRL_LINK_YC_VSIZE_UNCAL;
	vfce->yc_hsize_sft = 1;
	vfce->yc_vsize_sft = 1;
	vfce->cbuf_offset = 800;

	vfce->ovlp_win_h_bgn = 2;
	vfce->ovlp_win_h_end = 2;

	c4_isp_vfce_cfg_top(isp, vfce);
	c4_isp_vfce_cfg_afrce(isp, vfce);
	c4_isp_vfce_cfg_wmif(isp, vfce);
	c4_isp_vfce_cfg_chnl(isp, vfce);
}

/*
 * VFCE0 only supports plane_0, VFCE1 only supports plane_1,
 * VFCE2 supports plane_0 and plane_1, VFCE3 supports plane_0 and plane_1,
 * VFCE4 supports plane_0 and plane_1, but unsupports compress.
 */
void c4_isp_vfce_cfg_wmif_uncomp(struct c4_isp_device *isp,
				 struct c4_isp_vfce_params *vfce,
				 enum c4_isp_planes plane)
{
	u32 stride = ALIGN(vfce->hsize * vfce->info->bpp,
			   C4_ISP_WMIF_STRIDE_ALIGN_BYTES * BITS_PER_BYTE);
	u32 bits_mode = vfce->info->bpp == 8 ? ISP_WMIF_CTRL5_BITS_MODE_8BITS :
			vfce->info->bpp == 10 ? ISP_WMIF_CTRL5_BITS_MODE_10BITS :
			vfce->info->bpp == 12 ? ISP_WMIF_CTRL5_BITS_MODE_12BITS :
			vfce->info->bpp == 16 ? ISP_WMIF_CTRL5_BITS_MODE_16BITS :
						ISP_WMIF_CTRL5_BITS_MODE_4BITS;

	stride /= (C4_ISP_WMIF_STRIDE_ALIGN_DIV * BITS_PER_BYTE);
	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL3, vfce->id, plane),
				ISP_WMIF_CTRL3_STRIDE_MASK,
				ISP_WMIF_CTRL3_STRIDE(stride));

	c4_isp_base_write(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL4, vfce->id, plane),
			  ISP_WMIF_CTRL4_BADDR(vfce->body_addr_0));

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL5, vfce->id, plane),
				ISP_WMIF_CTRL5_BITS_MODE_MASK, bits_mode);

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL5, vfce->id, plane),
				ISP_WMIF_CTRL5_PACK_MODE_MASK,
				ISP_WMIF_CTRL5_PACK_MODE_1X);

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL1, vfce->id, plane),
				ISP_WMIF_CTRL1_BURST_LEN_MASK,
				ISP_WMIF_CTRL1_BURST_LEN_8_BYTES);
	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL1, vfce->id, plane),
				ISP_WMIF_CTRL1_SIZE_COMB_MODE_MASK,
				ISP_WMIF_CTRL1_SIZE_COMB_MODE_1X);

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL2, vfce->id, plane),
				ISP_WMIF_CTRL2_VMODE_EN_MASK,
				ISP_WMIF_CTRL2_VMODE_DIS);

	c4_isp_base_write(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_SCOPE_X, vfce->id, plane),
			  ISP_WMIF_SCOPE_X_START(0) |
			  ISP_WMIF_SCOPE_X_END(vfce->hsize - 1));
	c4_isp_base_write(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_SCOPE_Y, vfce->id, plane),
			  ISP_WMIF_SCOPE_Y_START(0) |
			  ISP_WMIF_SCOPE_Y_END(vfce->vsize - 1));

	c4_isp_vfce_cfg_wmif_ldf_orig(isp, vfce, plane);

	/* Select wmif as output port */
	c4_isp_base_update_bits(isp, C4_ISP_VFCE(VFCE_TOP0_CTRL_1, vfce->id),
				VFCE_TOP0_CTRL_1_MIF_MODE_MASK,
				VFCE_TOP0_CTRL_1_MIF_MODE_MIF);

	c4_isp_base_update_bits(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL1, vfce->id, plane),
				ISP_WMIF_CTRL1_EN_MASK,
				ISP_WMIF_CTRL1_EN);
}

void c4_isp_vfce_cfg_wmif_buff(struct c4_isp_device *isp,
			       struct c4_isp_vfce_params *vfce)
{
	c4_isp_base_write(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL4, vfce->id, C4_ISP_PLANE_Y),
			  ISP_WMIF_CTRL4_BADDR(vfce->body_addr_0));
	c4_isp_base_write(isp, C4_ISP_VFCE_WMIF(ISP_WMIF_CTRL4, vfce->id, C4_ISP_PLANE_UV),
			  ISP_WMIF_CTRL4_BADDR(vfce->body_addr_1));
}

void c4_isp_vfce_cfg_chnl_buff(struct c4_isp_device *isp,
			       struct c4_isp_vfce_params *vfce)
{
	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_BODY0_BADDR, vfce->id),
			  VFCE_CHNL0_BODY0_BADDR_ADDR(vfce->body_addr_0));

	c4_isp_base_write(isp, C4_ISP_VFCE(VFCE_CHNL0_BODY1_BADDR, vfce->id),
			  VFCE_CHNL0_BODY1_BADDR_ADDR(vfce->body_addr_1));
}
