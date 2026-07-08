// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

#define C4_ISP_IPP(reg, id) ((reg) + (id) * 0x100)

static void c4_isp_top_cfg_dlynum(struct c4_isp_device *isp)
{
	struct c4_isp_core_cfg_info *cfg_info = &isp->core.cfg_info;
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;
	struct c4_isp_hwlink_info *hwlk = &isp->hwlk;
	u32 vs_dlynum0;
	u32 vs_dlynum1;
	u32 vs_dlynum2;

	if (cfg_info->work_mode == C4_ISP_ALLSCAN_MODE) {
		vs_dlynum0 = 0;

		if (cfg_info->img_mode == C4_ISP_IMAGE_SDR)
			vs_dlynum1 = hwlk->tile0_vsize - 4;
		else
			vs_dlynum1 = vs_dlynum0;

		vs_dlynum2 = vs_dlynum0 + 64 + 32;
	} else {
		vs_dlynum0 = 0;
		vs_dlynum1 = hwlk->tile0_vsize - 4;
		vs_dlynum2 = vs_dlynum1 + core_tile->vsize / 4;
	}

	if (hwlk->hwlk1_en)
		vs_dlynum2 = vs_dlynum2 >= core_tile->vsize ?
			     core_tile->vsize - 1 : vs_dlynum2;
	else
		vs_dlynum2 = 0xffff;

	c4_isp_base_write(isp, MIPI_ISP_VSDLY0,
			  MIPI_ISP_VSDLY0_VS_DLYNUM0(vs_dlynum0) |
			  MIPI_ISP_VSDLY0_VS_DLYNUM1(vs_dlynum1));
	c4_isp_base_update_bits(isp, MIPI_ISP_VSDLY1,
				MIPI_ISP_VSDLY1_VS_DLYNUM2_MASK,
				MIPI_ISP_VSDLY1_VS_DLYNUM2(vs_dlynum2));
}

static void c4_isp_top_cfg_vs_tmg(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	if (mode != C4_ISP_OUTPUT_MIF)
		return;

	c4_isp_base_update_bits(isp, MIPI_ISP_TMG_CTRL,
				MIPI_ISP_TMG_CTRL_TMG_PHASE_MASK,
				MIPI_ISP_TMG_CTRL_TMG_PHASE_1);
	c4_isp_base_update_bits(isp, MIPI_ISP_TMG_CTRL,
				MIPI_ISP_TMG_CTRL_TMG_MODE_MASK,
				MIPI_ISP_TMG_CTRL_TMG_MODE(3));

	c4_isp_base_write(isp, MIPI_ISP_TMG_SIZE,
			  MIPI_ISP_TMG_SIZE_TMG_HTOTAL(core_tile->hsize) |
			  MIPI_ISP_TMG_SIZE_TMG_VTOTAL(0xffff));
	c4_isp_base_write(isp, MIPI_ISP_TMG_CNT,
			  MIPI_ISP_TMG_CNT_REF_HCNT(0) |
			  MIPI_ISP_TMG_CNT_REF_VCNT(64));
}

void c4_isp_top_cfg_phs_ofst(struct c4_isp_device *isp,
			     const struct c4_isp_core_format_info *info)
{
	c4_isp_base_update_bits(isp, ISP_PREP_BLC_CTL,
				ISP_PREP_BLC_CTL_XPHS_OFST_MASK,
				ISP_PREP_BLC_CTL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_PREP_BLC_CTL,
				ISP_PREP_BLC_CTL_YPHS_OFST_MASK,
				ISP_PREP_BLC_CTL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_PREP_DG_CTL,
				ISP_PREP_DG_CTL_XPHS_OFST_MASK,
				ISP_PREP_DG_CTL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_PREP_DG_CTL,
				ISP_PREP_DG_CTL_YPHS_OFST_MASK,
				ISP_PREP_DG_CTL_YPHS_OFST(info->yofst));
}

void c4_isp_top_cfg_febe_undone(struct c4_isp_device *isp, bool enable)
{
	u32 fe_undone = enable ? MIPI_ISP_CTRL4_FE_UNDONE_EN :
				 MIPI_ISP_CTRL4_FE_UNDONE_DIS;
	u32 be_undone = enable ? MIPI_ISP_CTRL4_BE_UNDONE_EN :
				 MIPI_ISP_CTRL4_BE_UNDONE_DIS;
	u32 opp_undone = enable ? MIPI_ISP_CTRL4_OPP_UNDONE_EN :
				  MIPI_ISP_CTRL4_OPP_UNDONE_DIS;

	c4_isp_base_update_bits(isp, MIPI_ISP_CTRL4,
				   MIPI_ISP_CTRL4_FE_UNDONE_MASK, fe_undone);
	c4_isp_base_update_bits(isp, MIPI_ISP_CTRL4,
				   MIPI_ISP_CTRL4_BE_UNDONE_MASK, be_undone);
	c4_isp_base_update_bits(isp, MIPI_ISP_CTRL4,
				   MIPI_ISP_CTRL4_OPP_UNDONE_MASK, opp_undone);
}

void c4_isp_top_cfg_ipp_pattern(struct c4_isp_device *isp, bool enable)
{
	u8 ipp_id = isp->info->id;
	u8 ipp_mux_id = (ipp_id == 0 || ipp_id == 1) ? 0 : 2;
	u32 val;

	c4_isp_base_write(isp, C4_ISP_IPP(PRE_TMG_SIZE_TOTAL, ipp_mux_id),
			  PRE_TMG_SIZE_TOTAL_HTOTAL(5000) |
			  PRE_TMG_SIZE_TOTAL_VTOTAL(6000));
	c4_isp_base_write(isp, C4_ISP_IPP(PRE_TMG_SIZE_IDX, ipp_mux_id),
			  PRE_TMG_SIZE_IDX_XIDX_SCALE(0xfff) |
			  PRE_TMG_SIZE_IDX_YIDX_SCALE(0xff0));
	c4_isp_base_write(isp, C4_ISP_IPP(PRE_TMG_CTRL0, ipp_mux_id),
			  PRE_TMG_CTRL0_PAT_ROLL_EN |
			  PRE_TMG_CTRL0_PAT_DIRECT_VIRT |
			  PRE_TMG_CTRL0_PAT_GRAY_DIS |
			  PRE_TMG_CTRL0_PAT_XPHS_OFST(1) |
			  PRE_TMG_CTRL0_PAT_YPHS_OFST(0) |
			  PRE_TMG_CTRL0_PAT_RATIO(64) |
			  PRE_TMG_CTRL0_PAT_XIDX_RSHFT(0) |
			  PRE_TMG_CTRL0_PAT_YIDX_RSHFT(0) |
			  PRE_TMG_CTRL0_PAT_SHAD_DIS |
			  PRE_TMG_CTRL0_PAT_RATIO_DIS |
			  PRE_TMG_CTRL0_PAT_MODE(1));

	val = enable ? PRE_TMG_CTRL0_PAT_EN : PRE_TMG_CTRL0_PAT_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TMG_CTRL0, ipp_mux_id),
				PRE_TMG_CTRL0_PAT_EN_MASK, val);

	val = enable ? PRE_TOP_CTRL1_TMG_EN : PRE_TOP_CTRL1_TMG_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL1, ipp_mux_id),
				PRE_TOP_CTRL1_TMG_MASK, val);

	c4_isp_base_write(isp, C4_ISP_IPP(PRE_TMG_SIZE_TOTAL, ipp_mux_id + 1),
			  PRE_TMG_SIZE_TOTAL_HTOTAL(5000) |
			  PRE_TMG_SIZE_TOTAL_VTOTAL(6000));
	c4_isp_base_write(isp, C4_ISP_IPP(PRE_TMG_SIZE_IDX, ipp_mux_id + 1),
			  PRE_TMG_SIZE_IDX_XIDX_SCALE(0xfff) |
			  PRE_TMG_SIZE_IDX_YIDX_SCALE(0xff0));
	c4_isp_base_write(isp, C4_ISP_IPP(PRE_TMG_CTRL0, ipp_mux_id + 1),
			  PRE_TMG_CTRL0_PAT_ROLL_EN |
			  PRE_TMG_CTRL0_PAT_DIRECT_VIRT |
			  PRE_TMG_CTRL0_PAT_GRAY_DIS |
			  PRE_TMG_CTRL0_PAT_XPHS_OFST(1) |
			  PRE_TMG_CTRL0_PAT_YPHS_OFST(0) |
			  PRE_TMG_CTRL0_PAT_RATIO(64) |
			  PRE_TMG_CTRL0_PAT_XIDX_RSHFT(0) |
			  PRE_TMG_CTRL0_PAT_YIDX_RSHFT(0) |
			  PRE_TMG_CTRL0_PAT_SHAD_DIS |
			  PRE_TMG_CTRL0_PAT_RATIO_DIS |
			  PRE_TMG_CTRL0_PAT_MODE(1));

	val = enable ? PRE_TMG_CTRL0_PAT_EN : PRE_TMG_CTRL0_PAT_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TMG_CTRL0, ipp_mux_id + 1),
				PRE_TMG_CTRL0_PAT_EN_MASK, val);

	val = enable ? PRE_TOP_CTRL1_TMG_EN : PRE_TOP_CTRL1_TMG_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL1, ipp_mux_id + 1),
				PRE_TOP_CTRL1_TMG_MASK, val);
}

void c4_isp_top_cfg_ipp_sgl_vc_ctrl(struct c4_isp_device *isp,
				    u8 mode, struct v4l2_rect *crop)
{
	u8 ipp_id = isp->info->id;
	u8 ipp_mux_id = (ipp_id == 0 || ipp_id == 1) ? 0 : 2;
	u32 ch0_ss_sel;
	u32 ch1_ss_sel;
	u32 ch1_mask;

	if (ipp_id == 0 || ipp_id == 2) {
		ch0_ss_sel = PRE_4MUX2_CTL_CH0_SS_SEL_0;
		ch1_ss_sel = PRE_4MUX2_CTL_CH1_SS_SEL_0;
	} else {
		ch0_ss_sel = PRE_4MUX2_CTL_CH0_SS_SEL_1;
		ch1_ss_sel = PRE_4MUX2_CTL_CH1_SS_SEL_1;
	}

	/* mode: 0-SDR, 1-HDR */
	ch1_mask = mode ? PRE_4MUX2_CTL_CH1_MASK_EN :
			  PRE_4MUX2_CTL_CH1_MASK_DIS;

	c4_isp_base_write(isp, C4_ISP_IPP(PRE_4MUX2_CTL, ipp_mux_id),
			  PRE_4MUX2_CTL_CH0_VC_SEL(0) |
			  PRE_4MUX2_CTL_CH1_VC_SEL(1) |
			  PRE_4MUX2_CTL_CH0_MASK_EN |
			  ch1_mask | ch0_ss_sel | ch1_ss_sel);

	c4_isp_base_write(isp, C4_ISP_IPP(PRE_PROCESS_CROP_START, ipp_mux_id),
			  PRE_PROCESS_CROP_START_VSTART(crop->top) |
			  PRE_PROCESS_CROP_START_HSTART(crop->left));
	c4_isp_base_write(isp, C4_ISP_IPP(PRE_PROCESS_CROP_SIZE, ipp_mux_id),
			  PRE_PROCESS_CROP_SIZE_VSIZE(crop->height) |
			  PRE_PROCESS_CROP_SIZE_HSIZE(crop->width));

	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_PROCESS_CTL, ipp_mux_id),
				PRE_PROCESS_CTL_CROP_EN_MASK,
				PRE_PROCESS_CTL_CROP_EN);

	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL, ipp_mux_id),
				PRE_TOP_CTRL_RO_ENABLE_MASK,
				PRE_TOP_CTRL_RO_ENABLE_EN);
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL, ipp_mux_id),
				PRE_TOP_CTRL_MUTI_VC_MASK,
				PRE_TOP_CTRL_MUTI_VC_DIS);

	c4_isp_base_write(isp, C4_ISP_IPP(PRE_PROCESS_CROP_START, ipp_mux_id + 1),
			  PRE_PROCESS_CROP_START_VSTART(crop->top) |
			  PRE_PROCESS_CROP_START_HSTART(crop->left));
	c4_isp_base_write(isp, C4_ISP_IPP(PRE_PROCESS_CROP_SIZE, ipp_mux_id + 1),
			  PRE_PROCESS_CROP_SIZE_VSIZE(crop->height) |
			  PRE_PROCESS_CROP_SIZE_HSIZE(crop->width));

	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_PROCESS_CTL, ipp_mux_id + 1),
				PRE_PROCESS_CTL_CROP_EN_MASK,
				PRE_PROCESS_CTL_CROP_EN);

	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL, ipp_mux_id + 1),
				PRE_TOP_CTRL_RO_ENABLE_MASK,
				PRE_TOP_CTRL_RO_ENABLE_EN);
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL, ipp_mux_id + 1),
				PRE_TOP_CTRL_MUTI_VC_MASK,
				PRE_TOP_CTRL_MUTI_VC_DIS);
}

void c4_isp_top_cfg_ipp_multi_vc_ctrl(struct c4_isp_device *isp, bool enable)
{
	u8 ipp_id = isp->info->id;
	u8 ipp_mux_id = (ipp_id == 0 || ipp_id == 1) ? 0 : 2;
	u32 ch_mask_mask;
	u32 ch_mask_en;
	u32 ss_sel_mask;
	u32 ss_sel_x;
	u32 vc_sel_mask;
	u32 vc_sel;
	u32 multi_vc_en;

	if (ipp_id == 0 || ipp_id == 2) {
		ch_mask_mask = PRE_4MUX2_CTL_CH0_MASK_MASK;
		ch_mask_en = enable ? PRE_4MUX2_CTL_CH0_MASK_EN :
				      PRE_4MUX2_CTL_CH0_MASK_DIS;

		ss_sel_mask = PRE_4MUX2_CTL_CH0_SS_SEL_MASK;
		ss_sel_x = PRE_4MUX2_CTL_CH0_SS_SEL_0;

		vc_sel_mask = PRE_4MUX2_CTL_CH0_VC_SEL_MASK;
		vc_sel = PRE_4MUX2_CTL_CH0_VC_SEL(0);
	} else {
		ch_mask_mask = PRE_4MUX2_CTL_CH1_MASK_MASK;
		ch_mask_en = enable ? PRE_4MUX2_CTL_CH1_MASK_EN :
				      PRE_4MUX2_CTL_CH1_MASK_DIS;

		ss_sel_mask = PRE_4MUX2_CTL_CH1_SS_SEL_MASK;
		ss_sel_x = PRE_4MUX2_CTL_CH1_SS_SEL_1;

		vc_sel_mask = PRE_4MUX2_CTL_CH1_VC_SEL_MASK;
		vc_sel = PRE_4MUX2_CTL_CH0_VC_SEL(0);
	}

	c4_isp_base_hw_update_bits(isp, C4_ISP_IPP(PRE_4MUX2_CTL, ipp_mux_id),
				   ss_sel_mask, ss_sel_x);
	c4_isp_base_hw_update_bits(isp, C4_ISP_IPP(PRE_4MUX2_CTL, ipp_mux_id),
				   ch_mask_mask, ch_mask_en);
	c4_isp_base_hw_update_bits(isp, C4_ISP_IPP(PRE_4MUX2_CTL, ipp_mux_id),
				   vc_sel_mask, vc_sel);

	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL, ipp_id),
				PRE_TOP_CTRL_RO_ENABLE_MASK,
				PRE_TOP_CTRL_RO_ENABLE_EN);

	multi_vc_en = enable ? PRE_TOP_CTRL_MUTI_VC_EN : PRE_TOP_CTRL_MUTI_VC_DIS;
	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_TOP_CTRL, ipp_id),
				PRE_TOP_CTRL_MUTI_VC_MASK, multi_vc_en);
}

void c4_isp_top_cfg_ipp_multi_vc_crop(struct c4_isp_device *isp,
				      u8 vc, struct v4l2_rect *crop)
{
	u8 ipp_id = isp->info->id;
	u32 reg_crop_start;
	u32 reg_crop_size;
	u32 crop_en_mask;
	u32 crop_en;

	if (vc == 0) {
		reg_crop_start = PRE_PROCESS_CROP_START;
		reg_crop_size = PRE_PROCESS_CROP_SIZE;
		crop_en_mask = PRE_PROCESS_CTL_CROP_EN_MASK;
		crop_en = PRE_PROCESS_CTL_CROP_EN;
	} else if (vc == 1) {
		reg_crop_start = PRE_PROCESS_CROP1_START;
		reg_crop_size = PRE_PROCESS_CROP1_SIZE;
		crop_en_mask = PRE_PROCESS_CTL_MULTI_VC_CROP_EN_MASK;
		crop_en = PRE_PROCESS_CTL_MULTI_VC_CROP_EN;
	} else if (vc == 2) {
		reg_crop_start = PRE_PROCESS_CROP2_START;
		reg_crop_size = PRE_PROCESS_CROP2_SIZE;
		crop_en_mask = PRE_PROCESS_CTL_MULTI_VC_CROP_EN_MASK;
		crop_en = PRE_PROCESS_CTL_MULTI_VC_CROP_EN;
	} else {
		reg_crop_start = PRE_PROCESS_CROP3_START;
		reg_crop_size = PRE_PROCESS_CROP3_SIZE;
		crop_en_mask = PRE_PROCESS_CTL_MULTI_VC_CROP_EN_MASK;
		crop_en = PRE_PROCESS_CTL_MULTI_VC_CROP_EN;
	}

	c4_isp_base_write(isp, C4_ISP_IPP(reg_crop_start, ipp_id),
			  PRE_PROCESS_CROP_START_VSTART(crop->top) |
			  PRE_PROCESS_CROP_START_HSTART(crop->left));
	c4_isp_base_write(isp, C4_ISP_IPP(reg_crop_size, ipp_id),
			  PRE_PROCESS_CROP_SIZE_VSIZE(crop->height) |
			  PRE_PROCESS_CROP_SIZE_HSIZE(crop->width));

	c4_isp_base_update_bits(isp, C4_ISP_IPP(PRE_PROCESS_CTL, ipp_id),
				crop_en_mask, crop_en);
}

void c4_isp_top_sel_ipp_frm_start(struct c4_isp_device *isp, bool pls)
{
	u32 ipp_id = isp->info->id;
	u32 reg_frm_start_ctrl;
	u32 start_sel;

	reg_frm_start_ctrl = ipp_id == 0 ? ISP_FRM_START_CTRL_0 :
			     ipp_id == 1 ? ISP_FRM_START_CTRL_1 :
			     ipp_id == 2 ? ISP_FRM_START_CTRL_2 :
					   ISP_FRM_START_CTRL_3;
	start_sel = pls ? ISP_FRM_START_CTRL_0_START_SEL_PLS :
			  ISP_FRM_START_CTRL_0_START_SEL_AUTO_DELAY;

	c4_isp_base_update_bits(isp, reg_frm_start_ctrl,
				ISP_FRM_START_CTRL_0_START_SEL_MASK, start_sel);
}

void c4_isp_top_sel_ipp_frm_rst(struct c4_isp_device *isp, bool pls)
{
	u32 ipp_id = isp->info->id;
	u32 reg_frm_start_ctrl;
	u32 rst_sel;

	reg_frm_start_ctrl = ipp_id == 0 ? ISP_FRM_START_CTRL_0 :
			     ipp_id == 1 ? ISP_FRM_START_CTRL_1 :
			     ipp_id == 2 ? ISP_FRM_START_CTRL_2 :
					   ISP_FRM_START_CTRL_3;
	rst_sel = pls ? ISP_FRM_START_CTRL_0_RST_SEL_PLS :
			ISP_FRM_START_CTRL_0_RST_SEL_AUTO;

	c4_isp_base_update_bits(isp, reg_frm_start_ctrl,
				ISP_FRM_START_CTRL_0_RST_SEL_MASK, rst_sel);
}

void c4_isp_top_pls_ipp_frm_start(struct c4_isp_device *isp)
{
	u32 ipp_id = isp->info->id;
	u32 reg_frm_start_ctrl;

	reg_frm_start_ctrl = ipp_id == 0 ? ISP_FRM_START_CTRL_0 :
			     ipp_id == 1 ? ISP_FRM_START_CTRL_1 :
			     ipp_id == 2 ? ISP_FRM_START_CTRL_2 :
					   ISP_FRM_START_CTRL_3;

	c4_isp_base_hw_update_bits(isp, reg_frm_start_ctrl,
				   ISP_FRM_START_CTRL_0_START_MASK,
				   ISP_FRM_START_CTRL_0_START_PLS);
}

void c4_isp_top_pls_ipp_frm_rst(struct c4_isp_device *isp)
{
	u32 ipp_id = isp->info->id;
	u32 reg_frm_start_ctrl;

	reg_frm_start_ctrl = ipp_id == 0 ? ISP_FRM_START_CTRL_0 :
			     ipp_id == 1 ? ISP_FRM_START_CTRL_1 :
			     ipp_id == 2 ? ISP_FRM_START_CTRL_2 :
					   ISP_FRM_START_CTRL_3;

	c4_isp_base_hw_update_bits(isp, reg_frm_start_ctrl,
				   ISP_FRM_START_CTRL_0_RST_MASK,
				   ISP_FRM_START_CTRL_0_RST_PLS);
}

void c4_isp_top_cfg_fe_done(struct c4_isp_device *isp)
{
	u32 fe_wr_done;

	if (isp->core.cfg_info.fe2be_link)
		fe_wr_done = MIPI_INTF_CTRL4_FE_DONE_FE_WR_DONE_EXCL;
	else
		fe_wr_done = MIPI_INTF_CTRL4_FE_DONE_FE_WR_DONE_INCL;

	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_FE_DONE_FE_WR_DONE_MASK,
				fe_wr_done);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_FE_DONE_FE_CORE_DONE_MASK,
				MIPI_INTF_CTRL4_FE_DONE_FE_CORE_DONE_INCL);
}

void c4_isp_top_cfg_be_done(struct c4_isp_device *isp)
{
	u32 sc_y_done;
	u32 sc_c_done;
	u32 pps_core_done;
	u32 be_y_done;
	u32 be_c_done;
	u32 be_core_done;

	if (isp->core.cfg_info.out_mode == C4_ISP_OUTPUT_ALL_OFF) {
		sc_y_done = MIPI_INTF_CTRL4_BE_DONE_SC_Y_DONE_EXCL;
		sc_c_done = MIPI_INTF_CTRL4_BE_DONE_SC_C_DONE_EXCL;
		pps_core_done = MIPI_INTF_CTRL4_BE_DONE_PPS_CORE_DONE_EXCL;
		be_y_done = MIPI_INTF_CTRL4_BE_DONE_BE_Y_DONE_EXCL;
		be_c_done = MIPI_INTF_CTRL4_BE_DONE_BE_C_DONE_EXCL;
		be_core_done = MIPI_INTF_CTRL4_BE_DONE_BE_CORE_DONE_INCL;
	} else if (isp->core.cfg_info.out_mode == C4_ISP_OUTPUT_OPP) {
		sc_y_done = MIPI_INTF_CTRL4_BE_DONE_SC_Y_DONE_INCL;
		sc_c_done = MIPI_INTF_CTRL4_BE_DONE_SC_C_DONE_INCL;
		pps_core_done = MIPI_INTF_CTRL4_BE_DONE_PPS_CORE_DONE_INCL;
		be_y_done = MIPI_INTF_CTRL4_BE_DONE_BE_Y_DONE_EXCL;
		be_c_done = MIPI_INTF_CTRL4_BE_DONE_BE_C_DONE_EXCL;
		be_core_done = MIPI_INTF_CTRL4_BE_DONE_BE_CORE_DONE_EXCL;
	} else if (isp->core.cfg_info.out_mode == C4_ISP_OUTPUT_MIF) {
		sc_y_done = MIPI_INTF_CTRL4_BE_DONE_SC_Y_DONE_EXCL;
		sc_c_done = MIPI_INTF_CTRL4_BE_DONE_SC_C_DONE_EXCL;
		pps_core_done = MIPI_INTF_CTRL4_BE_DONE_PPS_CORE_DONE_EXCL;
		be_y_done = MIPI_INTF_CTRL4_BE_DONE_BE_Y_DONE_INCL;
		be_c_done = MIPI_INTF_CTRL4_BE_DONE_BE_C_DONE_INCL;
		be_core_done = MIPI_INTF_CTRL4_BE_DONE_BE_CORE_DONE_INCL;
	} else {
		sc_y_done = MIPI_INTF_CTRL4_BE_DONE_SC_Y_DONE_INCL;
		sc_c_done = MIPI_INTF_CTRL4_BE_DONE_SC_C_DONE_INCL;
		pps_core_done = MIPI_INTF_CTRL4_BE_DONE_PPS_CORE_DONE_INCL;
		be_y_done = MIPI_INTF_CTRL4_BE_DONE_BE_Y_DONE_INCL;
		be_c_done = MIPI_INTF_CTRL4_BE_DONE_BE_C_DONE_INCL;
		be_core_done = MIPI_INTF_CTRL4_BE_DONE_BE_CORE_DONE_INCL;
	}

	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_BE_DONE_SC_Y_DONE_MASK,
				sc_y_done);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_BE_DONE_SC_C_DONE_MASK,
				sc_c_done);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_BE_DONE_PPS_CORE_DONE_MASK,
				pps_core_done);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_BE_DONE_BE_Y_DONE_MASK,
				be_y_done);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_BE_DONE_BE_C_DONE_MASK,
				be_c_done);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_BE_DONE_BE_CORE_DONE_MASK,
				be_core_done);
}

void c4_isp_top_cfg_opp_done(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_OPP_DONE_SC_Y_DONE_MASK,
				MIPI_INTF_CTRL4_OPP_DONE_SC_Y_DONE_INCL);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_OPP_DONE_SC_C_DONE_MASK,
				MIPI_INTF_CTRL4_OPP_DONE_SC_C_DONE_INCL);
	c4_isp_base_update_bits(isp, MIPI_INTF_CTRL4,
				MIPI_INTF_CTRL4_OPP_DONE_PPS_CORE_DONE_MASK,
				MIPI_INTF_CTRL4_OPP_DONE_PPS_CORE_DONE_INCL);
}

void c4_isp_top_cfg_allscan_sdr_ctrl(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 vs_in_sel;
	u32 vs_out_sel;
	u32 hs_sel;

	if (isp->info->id == C4_ISP_VIRT_0 || isp->info->id == C4_ISP_VIRT_1) {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP0_CH0;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP0_CH0;
	} else {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP1_CH0;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP1_CH0;
	}

	vs_out_sel = MIPI_ISP_VS_SEL_FE_VS_OUT_SEL_DLYNUM0 |
		     MIPI_ISP_VS_SEL_BE_VS_OUT_SEL_DLYNUM0;
	vs_out_sel |= mode == C4_ISP_OUTPUT_MIF ?
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_TMG :
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_DLYNUM2;

	c4_isp_base_write(isp, MIPI_ISP_VS_SEL,
			  vs_in_sel | vs_out_sel | hs_sel);

	c4_isp_base_write(isp, MIPI_ISP_CTRL7, 0x03020100);
	c4_isp_base_write(isp, MIPI_ISP_CTRL8, 0x00ffffff);

	c4_isp_top_cfg_dlynum(isp);
	c4_isp_top_cfg_vs_tmg(isp);
}

void c4_isp_top_cfg_allscan_hdr_ctrl(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 vs_in_sel;
	u32 vs_out_sel;
	u32 hs_sel;

	if (isp->info->id == C4_ISP_VIRT_0 || isp->info->id == C4_ISP_VIRT_1) {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP0_CH1;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP0_CH1;
	} else {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP1_CH1;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP1_CH1;
	}

	vs_out_sel = MIPI_ISP_VS_SEL_FE_VS_OUT_SEL_DLYNUM0 |
		     MIPI_ISP_VS_SEL_BE_VS_OUT_SEL_DLYNUM0;
	vs_out_sel |= mode == C4_ISP_OUTPUT_MIF ?
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_TMG :
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_DLYNUM2;

	c4_isp_base_write(isp, MIPI_ISP_VS_SEL,
			  vs_in_sel | vs_out_sel | hs_sel);

	c4_isp_base_write(isp, MIPI_ISP_CTRL7, 0x03020100);
	c4_isp_base_write(isp, MIPI_ISP_CTRL8, 0x00ffffff);

	c4_isp_top_cfg_dlynum(isp);
	c4_isp_top_cfg_vs_tmg(isp);
}

void c4_isp_top_cfg_scantile_sdr_ctrl(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 vs_in_sel;
	u32 vs_out_sel;
	u32 hs_sel;

	if (isp->info->id == C4_ISP_VIRT_0 || isp->info->id == C4_ISP_VIRT_1) {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP0_CH0;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP0_CH0;
	} else {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP1_CH0;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP1_CH0;
	}

	vs_out_sel = MIPI_ISP_VS_SEL_FE_VS_OUT_SEL_DLYNUM0 |
		     MIPI_ISP_VS_SEL_BE_VS_OUT_SEL_DLYNUM1;
	vs_out_sel |= mode == C4_ISP_OUTPUT_MIF ?
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_TMG :
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_DLYNUM2;

	c4_isp_base_write(isp, MIPI_ISP_VS_SEL,
			  vs_in_sel | vs_out_sel | hs_sel);

	c4_isp_base_write(isp, MIPI_ISP_CTRL7, 0x03020100);
	c4_isp_base_write(isp, MIPI_ISP_CTRL8, 0x00ffffff);

	c4_isp_top_cfg_dlynum(isp);
	c4_isp_top_cfg_vs_tmg(isp);
}

void c4_isp_top_cfg_scantile_hdr_ctrl(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 vs_in_sel;
	u32 vs_out_sel;
	u32 hs_sel;

	if (isp->info->id == C4_ISP_VIRT_0 || isp->info->id == C4_ISP_VIRT_1) {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP0_CH1;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP0_CH1;
	} else {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP1_CH1;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP1_CH1;
	}

	vs_out_sel = MIPI_ISP_VS_SEL_FE_VS_OUT_SEL_DLYNUM0 |
		     MIPI_ISP_VS_SEL_BE_VS_OUT_SEL_DLYNUM1;
	vs_out_sel |= mode == C4_ISP_OUTPUT_MIF ?
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_TMG :
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_DLYNUM2;

	c4_isp_base_write(isp, MIPI_ISP_VS_SEL,
			  vs_in_sel | vs_out_sel | hs_sel);

	c4_isp_base_write(isp, MIPI_ISP_CTRL7, 0x03020100);
	c4_isp_base_write(isp, MIPI_ISP_CTRL8, 0x00ffffff);

	c4_isp_top_cfg_dlynum(isp);
	c4_isp_top_cfg_vs_tmg(isp);
}

void c4_isp_top_cfg_alltile_sdr_ctrl(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 vs_in_sel;
	u32 vs_out_sel;
	u32 hs_sel;

	if (isp->info->id == C4_ISP_VIRT_0 || isp->info->id == C4_ISP_VIRT_1) {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP0_CH0;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP0_CH0;
	} else {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP1_CH0;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP1_CH0;
	}

	vs_out_sel = MIPI_ISP_VS_SEL_FE_VS_OUT_SEL_DLYNUM1 |
		     MIPI_ISP_VS_SEL_BE_VS_OUT_SEL_DLYNUM1;
	vs_out_sel |= mode == C4_ISP_OUTPUT_MIF ?
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_TMG :
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_DLYNUM2;

	c4_isp_base_write(isp, MIPI_ISP_VS_SEL,
			  vs_in_sel | vs_out_sel | hs_sel);

	c4_isp_base_write(isp, MIPI_ISP_CTRL7, 0x03020100);
	c4_isp_base_write(isp, MIPI_ISP_CTRL8, 0x00ffffff);

	c4_isp_top_cfg_dlynum(isp);
	c4_isp_top_cfg_vs_tmg(isp);
}

void c4_isp_top_cfg_alltile_hdr_ctrl(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 vs_in_sel;
	u32 vs_out_sel;
	u32 hs_sel;

	if (isp->info->id == C4_ISP_VIRT_0 || isp->info->id == C4_ISP_VIRT_1) {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP0_CH1;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP0_CH1;
	} else {
		vs_in_sel = MIPI_ISP_VS_SEL_VS_IN_SEL_IPP1_CH1;
		hs_sel = MIPI_ISP_VS_SEL_HS_SEL_IPP1_CH1;
	}

	vs_out_sel = MIPI_ISP_VS_SEL_FE_VS_OUT_SEL_DLYNUM1 |
		     MIPI_ISP_VS_SEL_BE_VS_OUT_SEL_DLYNUM1;
	vs_out_sel |= mode == C4_ISP_OUTPUT_MIF ?
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_TMG :
		      MIPI_ISP_VS_SEL_VENC_VS_OUT_SEL_DLYNUM2;

	c4_isp_base_write(isp, MIPI_ISP_VS_SEL,
			  vs_in_sel | vs_out_sel | hs_sel);

	c4_isp_base_write(isp, MIPI_ISP_CTRL7, 0x03020100);
	c4_isp_base_write(isp, MIPI_ISP_CTRL8, 0x00ffffff);

	c4_isp_top_cfg_dlynum(isp);
	c4_isp_top_cfg_vs_tmg(isp);
}

void c4_isp_top_cfg_output_mode(struct c4_isp_device *isp)
{
	enum c4_isp_output_mode mode = isp->core.cfg_info.out_mode;
	u32 out_mode = mode == C4_ISP_OUTPUT_ALL_OFF ? MIPI_ISP_CTRL3_ISPOUT_SEL_ALL_OFF :
		       mode == C4_ISP_OUTPUT_OPP ? MIPI_ISP_CTRL3_ISPOUT_SEL_OPP :
		       mode == C4_ISP_OUTPUT_MIF ? MIPI_ISP_CTRL3_ISPOUT_SEL_MIF :
						   MIPI_ISP_CTRL3_ISPOUT_SEL_ALL_ON;

	u32 dwp_int_src = (mode == C4_ISP_OUTPUT_OPP || mode == C4_ISP_OUTPUT_ALL_ON) ?
		          MIPI_ISP_CTRL3_DWP_INT_SRC_DWP_MIF_DONE :
		          MIPI_ISP_CTRL3_DWP_INT_SRC_PPS_MIF_DONE;

	c4_isp_base_update_bits(isp, MIPI_ISP_CTRL3,
				MIPI_ISP_CTRL3_ISPOUT_SEL_MASK, out_mode);

	c4_isp_base_update_bits(isp, MIPI_ISP_CTRL3,
				MIPI_ISP_CTRL3_DWP_INT_SRC_MASK, dwp_int_src);
}

void c4_isp_top_cfg_core_reset(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_MASK,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_APPLY);

	c4_isp_base_hw_update_bits(isp, ISP_HW_LINK_VSIZE0,
				   ISP_HW_LINK_VSIZE0_SW_RST0_MASK,
				   ISP_HW_LINK_VSIZE0_SW_RST0(3));

	usleep_range(1000, 2000);

	c4_isp_base_hw_update_bits(isp, ISP_HW_LINK_VSIZE0,
				   ISP_HW_LINK_VSIZE0_SW_RST0_MASK,
				   ISP_HW_LINK_VSIZE0_SW_RST0(0));

	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_MASK,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_EXIT);
}

void c4_isp_top_cfg_reset(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_CSI_IPP_TOP_MASK,
				   MIPI_ISP_CTRL0_RST_CSI_IPP_TOP_APPLY);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_MASK,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_APPLY);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_TOP_CTRL_MASK,
				   MIPI_ISP_CTRL0_RST_TOP_CTRL_APPLY);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_MIPI_INTF_MASK,
				   MIPI_ISP_CTRL0_RST_MIPI_INTF_APPLY);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_RDMA_TRIGER_MASK,
				   MIPI_ISP_CTRL0_RST_RDMA_TRIGER_APPLY);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_VENC_SYNC_MASK,
				   MIPI_ISP_CTRL0_RST_VENC_SYNC_APPLY);

	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_CSI_IPP_TOP_MASK,
				   MIPI_ISP_CTRL0_RST_CSI_IPP_TOP_EXIT);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_MASK,
				   MIPI_ISP_CTRL0_RST_ISP_CORE_EXIT);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_TOP_CTRL_MASK,
				   MIPI_ISP_CTRL0_RST_TOP_CTRL_EXIT);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_MIPI_INTF_MASK,
				   MIPI_ISP_CTRL0_RST_MIPI_INTF_EXIT);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_RDMA_TRIGER_MASK,
				   MIPI_ISP_CTRL0_RST_RDMA_TRIGER_EXIT);
	c4_isp_base_hw_update_bits(isp, MIPI_ISP_CTRL0,
				   MIPI_ISP_CTRL0_RST_VENC_SYNC_MASK,
				   MIPI_ISP_CTRL0_RST_VENC_SYNC_EXIT);
}
