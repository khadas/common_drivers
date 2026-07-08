// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

#define C4_ISP_CORE_USER_WMIF(x, id)	((x) + id * 0x80)
#define C4_ISP_CORE_BNR_WMIF(x)		((x) - 0x10400)
#define C4_ISP_CORE_ALP_WMIF(x)		((x) - 0xde80)
#define C4_ISP_CORE_LITE_RMIF(x, id)	((x) + (id) * 0x80)

void c4_isp_febe_cfg_frm_sync(struct c4_isp_device *isp, bool sync)
{
	u32 frm_rst;
	u32 frm_start;

	frm_rst = sync ? ISP_FE_CTRL0_FRM_RST_SEL_AUTO :
			 ISP_FE_CTRL0_FRM_RST_SEL_PLS;
	frm_start = sync ? ISP_FE_CTRL0_START_SEL_FST_DIN :
			   ISP_FE_CTRL0_START_SEL_PLS;
	c4_isp_base_update_bits(isp, ISP_FE_CTRL0,
				ISP_FE_CTRL0_FRM_RST_SEL_MASK, frm_rst);
	c4_isp_base_update_bits(isp, ISP_FE_CTRL0,
				ISP_FE_CTRL0_START_SEL_MASK, frm_start);

	frm_rst = sync ? ISP_BE_CTRL0_RST_SEL_AUTO :
			 ISP_BE_CTRL0_RST_SEL_PLS;
	frm_start = sync ? ISP_BE_CTRL0_START_SEL_FST_DIN :
			   ISP_BE_CTRL0_START_SEL_PLS;
	c4_isp_base_update_bits(isp, ISP_BE_CTRL0,
				ISP_BE_CTRL0_RST_SEL_MASK, frm_rst);
	c4_isp_base_update_bits(isp, ISP_BE_CTRL0,
				ISP_BE_CTRL0_START_SEL_MASK, frm_start);
}

void c4_isp_febe_cfg_frm_rst_trig(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, ISP_FE_CTRL0,
				ISP_FE_CTRL0_PLS_FE_FRM_RST_MASK,
				ISP_FE_CTRL0_PLS_FE_FRM_RST);

	c4_isp_base_hw_update_bits(isp, ISP_BE_CTRL0,
				ISP_BE_CTRL0_PLS_BE_FRM_RST_MASK,
				ISP_BE_CTRL0_PLS_BE_FRM_RST);
}

void c4_isp_febe_cfg_frm_start_trig(struct c4_isp_device *isp)
{
	c4_isp_base_hw_update_bits(isp, ISP_FE_CTRL0,
				ISP_FE_CTRL0_PLS_FE_FRM_START_MASK,
				ISP_FE_CTRL0_PLS_FE_FRM_START);

	c4_isp_base_hw_update_bits(isp, ISP_BE_CTRL0,
				ISP_BE_CTRL0_PLS_BE_FRM_START_MASK,
				ISP_BE_CTRL0_PLS_BE_FRM_START);
}

void c4_isp_febe_fanr_cfg_ovlp(struct c4_isp_device *isp,
			       struct c4_isp_core_cfg_info *core_cfg,
			       struct c4_isp_tile_info *tinfo)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;
	u32 tnr_fs_hext[2];
	u32 tnr_fs_vext[2] = { 6, 4 };
	u32 tnr_ds_hext[2];
	u32 tnr_ds_vext[2];
	u32 snr_hext[2] = { 6, 6 };
	u32 snr_vext[2] = { 4, 4 };
	u32 cnr_hext[2];
	u32 cnr_vext[2];
	u32 cnr_def_bext[3][4] = { { 4, 4, 4, 4 }, { 5, 5, 3, 1 }, { 5, 5, 4, 0 } };
	u32 cnr_bext[4];
	u32 tile_crop_en = core_tile->crop_en;
	u32 top_ovlp = core_tile->ovlap[3];
	u32 bot_ovlp = core_tile->ovlap[2];
	u32 lft_ovlp = core_tile->ovlap[1];
	u32 rgt_ovlp = core_tile->ovlap[0];
	u32 top_ovlp_ex = (core_tile->ovlap[3] <= 62 ) ? 0 : (core_tile->ovlap[3] - 62 );
	u32 bot_ovlp_ex = (core_tile->ovlap[2] <= 62 ) ? 0 : (core_tile->ovlap[2] - 62 );
	u32 lft_ovlp_ex = (core_tile->ovlap[1] <= 126) ? 0 : (core_tile->ovlap[1] - 126);
	u32 rgt_ovlp_ex = (core_tile->ovlap[0] <= 126) ? 0 : (core_tile->ovlap[0] - 126);
	u32 reg_rdata;

	u32 reg_yuvtnr_iir_alpha_lpf_en   = (c4_isp_base_read(isp, YUVTNR_COASE_UV_ALPHA_GAIN) >> 13) & 0x1;
	u32 reg_yuvtnr_iir_alpha_lpf_mode = (c4_isp_base_read(isp, YUVTNR_COASE_UV_ALPHA_GAIN)  >> 12) & 0x1;
	u32 reg_yuvtnr_mn_sad_blk_mode     = (c4_isp_base_read(isp, YUVTNR_MN_MODE)>>4)  & 0x3;
	u32 reg_yuvtnr_mn_hp_alpha_filt_en = (c4_isp_base_read(isp, YUVTNR_COASE_ALPHA_MAX) >> 1) & 0x1;
	u32 reg_yuvtnr_mn_lp_alpha_filt_en = (c4_isp_base_read(isp, YUVTNR_COASE_ALPHA_MAX) >> 2) & 0x1;
	u32 reg_yuvtnr_mn_alpha_filt_win_mode = (c4_isp_base_read(isp, YUVTNR_COASE_ALPHA_MAX) >> 0) & 0x1;
	u32 reg_yuvtnr_en = (c4_isp_base_read(isp, ISP_TOP_POST_CTRL) >> 12) & 0x1;
	u32 reg_yuvcnr_en = (c4_isp_base_read(isp, ISP_TOP_POST_CTRL) >> 10) & 0x1;

	u32 reg_ofe_en = ((c4_isp_base_read(isp, ISP_OFE_HW_CTRL0) & 0x1) == 0);
	u32 reg_expstitch_mode = (c4_isp_base_read(isp, ISP_TOP_FEO_CTRL) >> 4) & 0x3;
	u32 reg_ofe_wdr_en = reg_ofe_en & (reg_expstitch_mode > 0);
	u32 reg_pre_mux_mode = (c4_isp_base_read(isp, ISP_TOP_FEO_CTRL) >> 1) & 0x7;
	u32 reg_src_inp_chn  = (c4_isp_base_read(isp, ISP_TOP_MODE_CTRL) >> 8) & 0x3;
	u32 ifmt_num = reg_src_inp_chn > 0 ? 2 : 1;
	u32 reg_pre_mux_en = reg_pre_mux_mode >= ifmt_num;
	u32 reg_bac_en = (c4_isp_base_read(isp, ISP_TOP_FEO_CTRL) >> 9) & 0x1;
	u32 reg_ge_en_0 = (c4_isp_base_read(isp, ISP_TOP_FEO_CTRL) >> 18) & 0x1;
	u32 reg_dpc_en_0 = (c4_isp_base_read(isp, ISP_TOP_FEO_CTRL) >> 19) & 0x1;
	u32 reg_ofe_win_en = reg_ofe_en & !reg_pre_mux_en & (reg_bac_en | reg_ge_en_0 | reg_dpc_en_0);

	u32 reg_rawtnr_en = ((c4_isp_base_read(isp, ISP_TOP_FED_CTRL)>> 12) & 0x1);
	u32 reg_rawsnr_en = ((c4_isp_base_read(isp, ISP_TOP_FED_CTRL)>>  8) & 0x1);
	u32 reg_bnr_en = reg_rawtnr_en | reg_rawsnr_en;
	u32 reg_rawnr_nr_cur_din_en = (c4_isp_base_read(isp, ISP_TOP_POST_CTRL) >> 12) & 0x1;
	u32 reg_lcge_enable = (c4_isp_base_read(isp, ISP_TOP_FED_CTRL) & 0x1);
	u32 reg_cac_en = ((c4_isp_base_read(isp, ISP_TOP_FED_CTRL) >> 2) & 0x1);
	u32 reg_ltm_en = ((c4_isp_base_read(isp, ISP_TOP_OBE_CTRL) >> 2) & 0x1);
	u32 reg_dmsc_en = ((c4_isp_base_read(isp, ISP_TOP_OBE_CTRL) >> 0) & 0x1);
	u32 reg_raw_mode = ((c4_isp_base_read(isp, ISP_TOP_MODE_CTRL) >> 0) & 0x7);
	u32 reg_pp_en = ((c4_isp_base_read(isp, ISP_DMS_PP_EN) >> 0) & 0x1);
	u32 reg_dmspp_grad_en = ((c4_isp_base_read(isp, ISP_DMS_ENABLE) >> 0) & 0x1);
	u32 reg_dms_rbref_on = ((c4_isp_base_read(isp, ISP_DMS_RBREF) >> 31) & 0x1);
	u32 reg_dms_gref_on = ((c4_isp_base_read(isp, ISP_DMS_FUNC) >> 31) & 0x1);
	u32 reg_dpp_en = reg_pp_en | (reg_dmspp_grad_en & reg_dmsc_en) | reg_dms_rbref_on | reg_dms_gref_on;
	u32 reg_be_pst_glb_en = ((c4_isp_base_read(isp, ISP_BE_MISC_CTRL) >> 1) & 0x1);
	u32 reg_be_pst1_lcut = reg_be_pst_glb_en ? 12 : 0;
	u32 reg_be_pst1_rcut = reg_be_pst_glb_en ? 12 : 0;
	u32 reg_be_pst1_tcut = reg_be_pst_glb_en ? 4 : 0;
	u32 reg_be_pst1_bcut = reg_be_pst_glb_en ? 2 : 0;
	u32 reg_pps_lcut = 0;
	u32 reg_pps_rcut = 0;
	u32 reg_pps_tcut = 0;
	u32 reg_pps_bcut = 0;
	u32 reg_yuvsnr_c_layer2_en = reg_yuvcnr_en & ((c4_isp_base_read(isp, YUVCNR_CTRL) >> 6) & 0x1);
	u32 reg_yuvsnr_c_layer3_en = reg_yuvcnr_en & ((c4_isp_base_read(isp, YUVCNR_CTRL) >> 5) & 0x1);
	u32 reg_febe_link = (c4_isp_base_read(isp, ISP_TOP_CTRL0) >> 4) & 0x1;

	u32 reg_dfe_bnr_vcut;
	u32 reg_dfe_bnr_hcut;
	u32 reg_ofe_out_vcut;
	u32 reg_ofe_out_hcut;
	u32 reg_obe_tm_vcut;
	u32 reg_obe_tm_hcut;
	u32 reg_obe_cac_vcut;
	u32 reg_obe_cac_hcut;
	u32 reg_dms_core_vcut;
	u32 reg_dms_core_hcut;
	u32 reg_dmspp_vcut;
	u32 reg_dmspp_hcut;
	u32 fe_dirty_hacc = 0;
	u32 me_dirty_hacc = 0;
	u32 fe_dirty_vacc = 0;
	u32 me_dirty_vacc = 0;
	u32 fe_mode;
	u32 be_mode;
	u32 wdr_en;
	u32 ext;
	u32 mn_in_tcut;
	u32 mn_in_bcut;
	u32 mn_in_lcut;
	u32 mn_in_rcut;

	u32 fe_o_lcut4mn_t;
	u32 fe_o_rcut4mn_t;
	u32 fe_o_tcut4mn_t;
	u32 fe_o_bcut4mn_t;
	u32 fe_o_lcut4mn_t1;
	u32 fe_o_rcut4mn_t1;
	u32 fe_o_tcut4mn_t1;
	u32 fe_o_bcut4mn_t1;
	u32 fe_o_lcut4mn;
	u32 fe_o_rcut4mn;
	u32 fe_o_tcut4mn;
	u32 fe_o_bcut4mn;
	u32 reg_fe_out_lcut;
	u32 reg_fe_out_rcut;
	u32 reg_fe_out_tcut;
	u32 reg_fe_out_bcut;
	u32 cnr_in_hext[2];
	u32 cnr_in_vext[2];
	u32 cnr_out_hext[2];
	u32 cnr_out_vext[2];
	u32 cnr_act_hext[2];
	u32 cnr_act_vext[2];
	u32 obe_hext_sum[2];
	u32 obe_vext_sum[2];
	u32 fe_hext_sum[2];
	u32 fe_vext_sum[2];

	u32 be_in_tcut;
	u32 be_in_bcut;
	u32 be_in_lcut;
	u32 be_in_rcut;
	u32 fanr_out_text;
	u32 fanr_out_bext;
	u32 fanr_out_lext;
	u32 fanr_out_rext;
	u32 be_out_text;
	u32 be_out_bext;
	u32 be_out_lext;
	u32 be_out_rext;
	u32 mn_t2f_bnd_scl;

	if (reg_yuvtnr_iir_alpha_lpf_en == 0) {
		tnr_fs_hext[0] = 8 + 0;
		tnr_fs_hext[1] = 6 + 0;
	} else if (reg_yuvtnr_iir_alpha_lpf_mode == 0) {
		tnr_fs_hext[0] = 8 + 4;
		tnr_fs_hext[1] = 6 + 4;
	} else {
		tnr_fs_hext[0] = 8 + 2;
		tnr_fs_hext[1] = 6 + 2;
	}

	if (reg_yuvtnr_mn_sad_blk_mode == 0) {
		if (reg_yuvtnr_mn_hp_alpha_filt_en == 0 &&
		    reg_yuvtnr_mn_lp_alpha_filt_en == 0) {
			tnr_ds_hext[0] = 2 + 0;
			tnr_ds_hext[1] = 2 + 0;
			tnr_ds_vext[0] = 1 + 0;
			tnr_ds_vext[1] = 1 + 0;
		} else if (reg_yuvtnr_mn_alpha_filt_win_mode == 0) {
			tnr_ds_hext[0] = 2 + 3;
			tnr_ds_hext[1] = 2 + 3;
			tnr_ds_vext[0] = 1 + 2;
			tnr_ds_vext[1] = 1 + 2;
		} else {
			tnr_ds_hext[0] = 2 + 2;
			tnr_ds_hext[1] = 2 + 2;
			tnr_ds_vext[0] = 1 + 1;
			tnr_ds_vext[1] = 1 + 1;
		}
	} else if (reg_yuvtnr_mn_sad_blk_mode == 1) {
		if (reg_yuvtnr_mn_hp_alpha_filt_en == 0 &&
		   reg_yuvtnr_mn_lp_alpha_filt_en == 0) {
			tnr_ds_hext[0] = 3 + 0;
			tnr_ds_hext[1] = 3 + 0;
			tnr_ds_vext[0] = 2 + 0;
			tnr_ds_vext[1] = 2 + 0;
		} else if (reg_yuvtnr_mn_alpha_filt_win_mode == 0) {
			tnr_ds_hext[0] = 3 + 3;
			tnr_ds_hext[1] = 3 + 3;
			tnr_ds_vext[0] = 2 + 2;
			tnr_ds_vext[1] = 2 + 2;
		} else {
			tnr_ds_hext[0] = 3 + 2;
			tnr_ds_hext[1] = 3 + 2;
			tnr_ds_vext[0] = 2 + 1;
			tnr_ds_vext[1] = 2 + 1;
		}
	} else {
		if (reg_yuvtnr_mn_hp_alpha_filt_en == 0 &&
		    reg_yuvtnr_mn_lp_alpha_filt_en == 0) {
			tnr_ds_hext[0] = 4 + 0;
			tnr_ds_hext[1] = 4 + 0;
			tnr_ds_vext[0] = 3 + 0;
			tnr_ds_vext[1] = 3 + 0;
		} else if (reg_yuvtnr_mn_alpha_filt_win_mode == 0) {
			tnr_ds_hext[0] = 4 + 3;
			tnr_ds_hext[1] = 4 + 3;
			tnr_ds_vext[0] = 3 + 2;
			tnr_ds_vext[1] = 3 + 2;
		} else {
			tnr_ds_hext[0] = 4 + 2;
			tnr_ds_hext[1] = 4 + 2;
			tnr_ds_vext[0] = 3 + 1;
			tnr_ds_vext[1] = 3 + 1;
		}
	}

	reg_rdata = c4_isp_base_read(isp, ISP_TOP_TILE_CROP_0);
	reg_dfe_bnr_vcut = ((reg_bnr_en | reg_rawnr_nr_cur_din_en) & reg_febe_link) ? ((reg_rdata >> 24) & 0x3f) : 0;
	reg_dfe_bnr_hcut = ((reg_bnr_en | reg_rawnr_nr_cur_din_en) & reg_febe_link) ? ((reg_rdata >> 16) & 0x3f) : 0;
	reg_ofe_out_vcut = ((reg_ofe_wdr_en | reg_ofe_win_en) & reg_febe_link) ? ((reg_rdata >>  8) & 0x3f) : 0;
	reg_ofe_out_hcut = ((reg_ofe_wdr_en | reg_ofe_win_en) & reg_febe_link) ? ((reg_rdata >>  0) & 0x3f) : 0;

	reg_rdata = c4_isp_base_read(isp, ISP_TOP_TILE_CROP_1);
	reg_obe_tm_vcut  = reg_ltm_en ? (reg_rdata >> 24) & 0x3f : 0;
	reg_obe_tm_hcut  = reg_ltm_en ? (reg_rdata >> 16) & 0x3f : 0;

	reg_rdata = c4_isp_base_read(isp, ISP_TOP_TILE_CROP_2);
	reg_obe_cac_vcut  = (reg_lcge_enable | reg_cac_en) ? (reg_rdata >> 24) & 0x3f : 0;
	reg_obe_cac_hcut  = (reg_lcge_enable | reg_cac_en) ? (reg_rdata >> 16) & 0x3f : 0;
	reg_dms_core_vcut = (reg_dmsc_en && (reg_raw_mode > 0)) ? (reg_rdata >>  8) & 0x3f : 0;
	reg_dms_core_hcut = (reg_dmsc_en && (reg_raw_mode > 0)) ? (reg_rdata >>  0) & 0x3f : 0;

	reg_rdata = c4_isp_base_read(isp, ISP_TOP_TILE_CROP_3);
	reg_dmspp_vcut = reg_dpp_en ? (reg_rdata >> 8) & 0x3f : 0;
	reg_dmspp_hcut = reg_dpp_en ? (reg_rdata >> 0) & 0x3f : 0;

	if (core_cfg->work_mode == C4_ISP_SCANTILE_MODE) {
		fe_mode = 0;
		be_mode = 1;
	} else if (core_cfg->work_mode == C4_ISP_ALLTILE_MODE ||
		   core_cfg->work_mode == C4_ISP_OFFTILE_MODE ||
		   core_cfg->work_mode == C4_ISP_OFFHUGE_MODE) {
		fe_mode = 1;
		be_mode = 1;
	} else {
		fe_mode = 0;
		be_mode = 0;
	}

	if (core_cfg->img_mode == C4_ISP_IMAGE_HDR)
		wdr_en = 1;
	else
		wdr_en = 0;

	ext = 0;

	if (fe_mode) {
		fe_dirty_hacc += reg_ofe_en ? wdr_en ? 4 : 2 : 0;
		fe_dirty_vacc += reg_ofe_en ? 2 : 0;

		fe_dirty_hacc += reg_bnr_en ? ext ? 12 : 8 : 0;
		fe_dirty_vacc += reg_bnr_en ? 4 : 0;
	}

	if (be_mode) {
		me_dirty_hacc += (reg_lcge_enable||reg_cac_en) ? fe_mode ? 7 : 4 : 0;
		me_dirty_vacc += (reg_lcge_enable||reg_cac_en) ? 2 : 0;

		me_dirty_hacc += reg_ltm_en ? 3 : 0;
		me_dirty_vacc += reg_ltm_en ? 3 : 0;

		me_dirty_vacc += (reg_dmsc_en && reg_raw_mode) ? 4  : 0;
		me_dirty_hacc += (reg_dmsc_en && reg_raw_mode) ? 10 : 0;

		me_dirty_vacc += reg_dpp_en ? 2 : 0;
		me_dirty_hacc += reg_dpp_en ? 6 : 0;

		me_dirty_vacc += (fe_dirty_vacc + me_dirty_vacc) % 2;
		me_dirty_hacc += (fe_dirty_hacc + me_dirty_hacc) % 2;
	}

	mn_in_tcut = tinfo->lap_align[3] == 4 ? 0 : 0;
	mn_in_bcut = tinfo->lap_align[2] == 4 ? 0 : 0;
	mn_in_lcut = tinfo->lap_align[1] == 4 ? 0 : 0;
	mn_in_rcut = tinfo->lap_align[0] == 4 ? 0 : 0;

	fe_o_lcut4mn_t = reg_febe_link ? ((tile_crop_en == 0) ? mn_in_lcut : ((4 * tnr_ds_hext[0] - (8 - 4 * 1)) > 0 ? (tnr_ds_hext[0] * 4 - (8 - 4 * 1)) : 0)) : 0;//TODO
	fe_o_rcut4mn_t = reg_febe_link ? ((tile_crop_en == 0) ? mn_in_rcut : ((4 * tnr_ds_hext[1] - (6 - 4 * 1)) > 0 ? (tnr_ds_hext[1] * 4 - (6 - 4 * 1)) : 0)) : 0;
	fe_o_tcut4mn_t = reg_febe_link ? ((tile_crop_en == 0) ? mn_in_tcut : ((4 * tnr_ds_vext[0] - (6 - 4 * 1)) > 0 ? (tnr_ds_vext[0] * 4 - (6 - 4 * 1)) : 0)) : 0;
	fe_o_bcut4mn_t = reg_febe_link ? ((tile_crop_en == 0) ? mn_in_bcut : ((4 * tnr_ds_vext[1] - (4 - 4 * 1)) > 0 ? (tnr_ds_vext[1] * 4 - (4 - 4 * 1)) : 0)) : 0;

	fe_o_lcut4mn_t1 = fe_o_lcut4mn_t > lft_ovlp ? lft_ovlp : fe_o_lcut4mn_t;
	fe_o_rcut4mn_t1 = fe_o_rcut4mn_t > rgt_ovlp ? rgt_ovlp : fe_o_rcut4mn_t;
	fe_o_tcut4mn_t1 = fe_o_tcut4mn_t > top_ovlp ? top_ovlp : fe_o_tcut4mn_t;
	fe_o_bcut4mn_t1 = fe_o_bcut4mn_t > bot_ovlp ? bot_ovlp : fe_o_bcut4mn_t;

	fe_o_lcut4mn = fe_o_lcut4mn_t1 <= lft_ovlp_ex ? lft_ovlp_ex : fe_o_lcut4mn_t1;
	fe_o_rcut4mn = fe_o_rcut4mn_t1 <= rgt_ovlp_ex ? rgt_ovlp_ex : fe_o_rcut4mn_t1;
	fe_o_tcut4mn = fe_o_tcut4mn_t1 <= top_ovlp_ex ? top_ovlp_ex : fe_o_tcut4mn_t1;
	fe_o_bcut4mn = fe_o_bcut4mn_t1 <= bot_ovlp_ex ? bot_ovlp_ex : fe_o_bcut4mn_t1;

	reg_fe_out_lcut = tile_crop_en ? (me_dirty_hacc >= 4 * tnr_ds_hext[0] ? 2 : 4 * tnr_ds_hext[0] - me_dirty_hacc) : fe_o_lcut4mn;
	reg_fe_out_rcut = tile_crop_en ? (me_dirty_hacc >= 4 * tnr_ds_hext[1] ? 2 : 4 * tnr_ds_hext[1] - me_dirty_hacc) : fe_o_rcut4mn;
	reg_fe_out_tcut = tile_crop_en ? (me_dirty_vacc >= 4 * tnr_ds_vext[0] ? 2 : 4 * tnr_ds_vext[0] - me_dirty_vacc) : fe_o_tcut4mn;
	reg_fe_out_bcut = tile_crop_en ? (me_dirty_vacc >= 4 * tnr_ds_vext[1] ? 2 : 4 * tnr_ds_vext[1] - me_dirty_vacc) : fe_o_bcut4mn;

	fe_hext_sum[0] = reg_dfe_bnr_hcut + reg_ofe_out_hcut;
	fe_hext_sum[1] = fe_hext_sum[0];
	fe_vext_sum[0] = reg_dfe_bnr_vcut + reg_ofe_out_vcut;
	fe_vext_sum[1] = fe_vext_sum[0];

	obe_hext_sum[0] = reg_obe_tm_hcut + reg_obe_cac_hcut + reg_dms_core_hcut + reg_dmspp_hcut  + reg_fe_out_lcut;
	obe_hext_sum[1] = reg_obe_tm_hcut + reg_obe_cac_hcut + reg_dms_core_hcut + reg_dmspp_hcut  + reg_fe_out_rcut;
	obe_vext_sum[0] = reg_obe_tm_vcut + reg_obe_cac_vcut + reg_dms_core_vcut + reg_dmspp_vcut  + reg_fe_out_tcut;
	obe_vext_sum[1] = reg_obe_tm_vcut + reg_obe_cac_vcut + reg_dms_core_vcut + reg_dmspp_vcut  + reg_fe_out_bcut;

	be_in_lcut = tile_crop_en ? (me_dirty_hacc >= 4 * tnr_ds_hext[0] ? me_dirty_hacc + 2 : 4 * tnr_ds_hext[0]) : (((reg_fe_out_lcut + 1) >> 1) << 1);
	be_in_rcut = tile_crop_en ? (me_dirty_hacc >= 4 * tnr_ds_hext[1] ? me_dirty_hacc + 2 : 4 * tnr_ds_hext[1]) : (((reg_fe_out_rcut + 1) >> 1) << 1);
	be_in_tcut = tile_crop_en ? (me_dirty_vacc >= 4 * tnr_ds_vext[0] ? me_dirty_vacc + 2 : 4 * tnr_ds_vext[0]) : (((reg_fe_out_tcut + 1) >> 1) << 1);
	be_in_bcut = tile_crop_en ? (me_dirty_vacc >= 4 * tnr_ds_vext[1] ? me_dirty_vacc + 2 : 4 * tnr_ds_vext[1]) : (((reg_fe_out_bcut + 1) >> 1) << 1);

	cnr_in_hext[0] = lft_ovlp - be_in_lcut - fe_hext_sum[0] - (reg_yuvtnr_en ? tnr_fs_hext[0] : 0);
	cnr_in_hext[1] = rgt_ovlp - be_in_rcut - fe_hext_sum[1] - (reg_yuvtnr_en ? tnr_fs_hext[1] : 0);
	cnr_in_vext[0] = top_ovlp - be_in_tcut - fe_vext_sum[0] - (reg_yuvtnr_en ? tnr_fs_vext[0] : 0);
	cnr_in_vext[1] = bot_ovlp - be_in_bcut - fe_vext_sum[1] - (reg_yuvtnr_en ? tnr_fs_vext[1] : 0);

	cnr_out_hext[0] = reg_be_pst1_lcut + reg_pps_lcut;
	cnr_out_hext[1] = reg_be_pst1_rcut + reg_pps_rcut;
	cnr_out_vext[0] = reg_be_pst1_tcut + reg_pps_tcut;
	cnr_out_vext[1] = reg_be_pst1_bcut + reg_pps_bcut;

	cnr_act_hext[0] = ((cnr_in_hext[0] - cnr_out_hext[0]) >> 1);
	cnr_act_hext[1] = ((cnr_in_hext[1] - cnr_out_hext[1]) >> 1);
	cnr_act_vext[0] = ((cnr_in_vext[0] - cnr_out_vext[0]) >> 1);
	cnr_act_vext[1] = ((cnr_in_vext[1] - cnr_out_vext[1]) >> 1);

	cnr_bext[0] = cnr_def_bext[0][0] + (reg_yuvsnr_c_layer2_en ? 2 * cnr_def_bext[1][0] : 0) +
	                                   (reg_yuvsnr_c_layer3_en ? 4 * cnr_def_bext[2][0] : 0);
	cnr_bext[1] = cnr_def_bext[0][1] + (reg_yuvsnr_c_layer2_en ? 2 * cnr_def_bext[1][1] : 0) +
	                                   (reg_yuvsnr_c_layer3_en ? 4 * cnr_def_bext[2][1] : 0);
	cnr_bext[2] = cnr_def_bext[0][2] + (reg_yuvsnr_c_layer2_en ? 2 * cnr_def_bext[1][2] : 0) +
	                                   (reg_yuvsnr_c_layer3_en ? 4 * cnr_def_bext[2][2] : 0);
	cnr_bext[3] = cnr_def_bext[0][3] + (reg_yuvsnr_c_layer2_en ? 2 * cnr_def_bext[1][3] : 0) +
	                                   (reg_yuvsnr_c_layer3_en ? 4 * cnr_def_bext[2][3] : 0);

	cnr_hext[0] = cnr_bext[0] < cnr_act_hext[0] ? cnr_bext[0] : cnr_act_hext[0];
	cnr_hext[1] = cnr_bext[1] < cnr_act_hext[1] ? cnr_bext[1] : cnr_act_hext[1];
	cnr_vext[0] = cnr_bext[2] < cnr_act_vext[0] ? cnr_bext[2] : cnr_act_vext[0];
	cnr_vext[1] = cnr_bext[3] < cnr_act_vext[1] ? cnr_bext[3] : cnr_act_vext[1];

	if (tile_crop_en) {
		fanr_out_lext = cnr_in_hext[0] - (reg_yuvcnr_en ? cnr_hext[0] * 2 : 0);
		fanr_out_rext = cnr_in_hext[1] - (reg_yuvcnr_en ? cnr_hext[1] * 2 : 0);
		fanr_out_text = cnr_in_vext[0] - (reg_yuvcnr_en ? cnr_vext[0] * 2 : 0);
		fanr_out_bext = cnr_in_vext[1] - (reg_yuvcnr_en ? cnr_vext[1] * 2 : 0);

		be_out_lext = (fanr_out_lext < reg_pps_lcut) ? 0 : (fanr_out_lext - reg_pps_lcut);
		be_out_rext = (fanr_out_rext < reg_pps_rcut) ? 0 : (fanr_out_rext - reg_pps_rcut);
		be_out_text = (fanr_out_text < reg_pps_tcut) ? 0 : (fanr_out_text - reg_pps_tcut);
		be_out_bext = (fanr_out_bext < reg_pps_bcut) ? 0 : (fanr_out_bext - reg_pps_bcut);
	} else {
		be_out_lext = (lft_ovlp < (be_in_lcut + reg_pps_lcut)) ? 0 : (lft_ovlp - be_in_lcut - reg_pps_lcut);
		be_out_rext = (rgt_ovlp < (be_in_rcut + reg_pps_rcut)) ? 0 : (rgt_ovlp - be_in_rcut - reg_pps_rcut);
		be_out_text = (top_ovlp < (be_in_tcut + reg_pps_tcut)) ? 0 : (top_ovlp - be_in_tcut - reg_pps_tcut);
		be_out_bext = (bot_ovlp < (be_in_bcut + reg_pps_bcut)) ? 0 : (bot_ovlp - be_in_bcut - reg_pps_bcut);

		fanr_out_lext = reg_be_pst1_lcut + reg_pps_lcut;
		fanr_out_rext = reg_be_pst1_rcut + reg_pps_rcut;
		fanr_out_text = reg_be_pst1_tcut + reg_pps_tcut;
		fanr_out_bext = reg_be_pst1_bcut + reg_pps_bcut;
	}

	c4_isp_base_write(isp, YUVNR_TNR_MN_BEXT,
			  tnr_ds_hext[0] | tnr_ds_hext[1] << 8 |
			  tnr_ds_vext[0] << 16 | tnr_ds_vext[1] << 24);

	c4_isp_base_write(isp, YUVNR_TNR_FS_BEXT,
			  tnr_fs_hext[0] | tnr_fs_hext[1] << 8 |
			  tnr_fs_vext[0] << 16 | tnr_fs_vext[1] << 24);

	c4_isp_base_write(isp, YUVNR_SNR_BEXT,
			  snr_hext[0] | snr_hext[1] << 8 |
			  snr_vext[0] << 16 | snr_vext[1] << 24);

	c4_isp_base_write(isp, YUVNR_CNR_BEXT,
			  cnr_hext[0] | (cnr_hext[1] << 8 |
			  cnr_vext[0] << 16) | cnr_vext[1] << 24);

	c4_isp_base_write(isp, ISP_BE_DIN_CROP,
			  be_in_rcut | be_in_lcut << 8 |
			  be_in_bcut << 16 | be_in_tcut << 24);

	c4_isp_base_write(isp, ISP_PST_USE_SW_CROP,
			  be_out_lext | be_out_rext << 8 |
			  be_out_text << 16 | be_out_bext << 24 | BIT(31));

	c4_isp_base_write(isp, ISP_BE_FANR_OUTER_BEXT,
			  fanr_out_lext | fanr_out_rext << 8 |
			  fanr_out_text << 16 | fanr_out_bext << 24);

	c4_isp_base_write(isp, ISP_TOP_TILE_CROP_5,
			  ALIGN(reg_fe_out_tcut, 2) << 24 |
			  ALIGN(reg_fe_out_bcut, 2) << 16 |
			  ALIGN(reg_fe_out_lcut, 2) << 8 |
			  ALIGN(reg_fe_out_rcut, 2) << 0);

	mn_t2f_bnd_scl = reg_febe_link ? tile_crop_en == 0 ? 1  : 0  : 0;

	if (core_tile->crop_en == ISP_TOP_TILE_CTRL_EXT_CROP_DIS) {
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_FS_TILE_T2F_MASK,
					YUVNR_COMMON_CTRL_TNR_FS_TILE_T2F_EN);
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_DS_TILE_T2F_MASK,
					YUVNR_COMMON_CTRL_TNR_DS_TILE_T2F(mn_t2f_bnd_scl));
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_SNR_TILE_T2F_MASK,
					YUVNR_COMMON_CTRL_SNR_TILE_T2F_EN);
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_DS_TILE_BND4SCL_MASK,
					YUVNR_COMMON_CTRL_TNR_DS_TILE_BND4SCL(mn_t2f_bnd_scl));

		c4_isp_base_write(isp, YUVNR_TNR_SW_CROP,0x80000000);
		c4_isp_base_write(isp, YUVNR_TNR2CNR_SW_CROP,0x80000000);
		c4_isp_base_write(isp, YUVNR_TNR2SNR_SW_CROP,0x80000000);
		c4_isp_base_write(isp, YUVNR_SNR_SW_CROP,0x80000000);
		c4_isp_base_write(isp, YUVNR_CNR_SW_CROP,0x40000000);
	}
}

void c4_isp_febe_cfg_hdr(struct c4_isp_device *isp,
			 struct v4l2_mbus_framefmt *fmt)
{
	u32 hstep;
	u32 vstep;

	c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
				ISP_TOP_FEO_CTRL_CROSSBAR_MUX_1_MASK,
				ISP_TOP_FEO_CTRL_CROSSBAR_MUX_1_1);
	c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
				ISP_TOP_FEO_CTRL_EXPSTITCH_MASK,
				ISP_TOP_FEO_CTRL_EXPSTITCH_WDR);

	c4_isp_base_update_bits(isp, ISP_WDR_EXPCOMB_RATIO,
				ISP_WDR_EXPCOMB_RATIO_MAX_RATIO_MASK,
				ISP_WDR_EXPCOMB_RATIO_MAX_RATIO(0x3fff));
	c4_isp_base_update_bits(isp, ISP_WDR_COMB_RATIO,
				ISP_WDR_COMB_RATIO_MAX_RATIO_MASK,
				ISP_WDR_COMB_RATIO_MAX_RATIO(0x1504));
	c4_isp_base_update_bits(isp, ISP_WDR_COMMON,
				ISP_WDR_COMMON_SENSOR_BITDEPTH_MASK,
				ISP_WDR_COMMON_SENSOR_BITDEPTH(12));

	hstep = fmt->width <= 1920 ? 64 :
		fmt->width <= 3000 ? 128 : 256;
	vstep = fmt->height <= 1000 ? 64 :
		fmt->height <= 2000 ? 128 : 256;
	c4_isp_base_write(isp, ISP_WDR_MDECI_STATS_STEP,
			  ISP_WDR_MDECI_STATS_STEP_HSTEP(hstep) |
			  ISP_WDR_MDECI_STATS_STEP_VSTEP(vstep));
}

void c4_isp_febe_cfg_fe2ddr_link(struct c4_isp_device *isp, bool enable)
{
	u32 fe2ddr_link = enable ? ISP_TOP_CTRL0_FE2DDR_LINK_EN :
				   ISP_TOP_CTRL0_FE2DDR_LINK_DIS;

	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE2DDR_LINK_MASK, fe2ddr_link);
}

void c4_isp_febe_cfg_fe2be_link(struct c4_isp_device *isp, bool enable)
{
	u32 fe2be_link = enable ? ISP_TOP_CTRL0_FE2BE_LINK_EN :
				  ISP_TOP_CTRL0_FE2BE_LINK_DIS;

	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE2BE_LINK_MASK, fe2be_link);
}

void c4_isp_febe_cfg_allscan_sdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_4);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_LINE);

	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_MODE_MASK,
				ISP_TOP_TILE_CTRL0_TILE_MODE_SCANLINE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_allscan_hdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_3);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_LINE);

	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_MODE_MASK,
				ISP_TOP_TILE_CTRL0_TILE_MODE_SCANLINE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_1 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_1 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_scantile_sdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_SHARE);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_TILE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_scantile_hdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_6);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_TILE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_1 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_1 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_alltile_sdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_NO_SHARE);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_TILE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_alltile_hdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_NO_SHARE);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_TILE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_1 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_1 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_offpost_sdr(struct c4_isp_device *isp)
{
	/* cfg ram_share_mode */
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_14);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH0_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH0_SEL_MIPI);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_FE_CH1_SEL_MASK,
				ISP_TOP_CTRL0_FE_CH1_SEL_MIPI);

	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_TILE);

	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_MODE_MASK,
				ISP_TOP_TILE_CTRL0_TILE_MODE_SCANLINE);

	c4_isp_base_write(isp, ISP_TOP_MODE_CTRL,
			  ISP_TOP_MODE_CTRL_RAW_MODE_GR |
			  ISP_TOP_MODE_CTRL_WDR_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_INP_CHN_0 |
			  ISP_TOP_MODE_CTRL_SRC_BIT_DEPTH_16);
}

void c4_isp_febe_cfg_phs_ofst(struct c4_isp_device *isp,
			      const struct c4_isp_core_format_info *info)
{
	c4_isp_base_update_bits(isp, ISP_OFE_CTRL, ISP_OFE_CTRL_XPHS_OFST_MASK,
				ISP_OFE_CTRL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_OFE_CTRL, ISP_OFE_CTRL_YPHS_OFST_MASK,
				ISP_OFE_CTRL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_PAT_CTRL, ISP_PAT_CTRL_XPHS_OFST_MASK,
				ISP_PAT_CTRL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_PAT_CTRL, ISP_PAT_CTRL_YPHS_OFST_MASK,
				ISP_PAT_CTRL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_FED_DG_PHS_OFST,
				ISP_FED_DG_PHS_OFST_XPHS_OFST_MASK,
				ISP_FED_DG_PHS_OFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_FED_DG_PHS_OFST,
				ISP_FED_DG_PHS_OFST_YPHS_OFST_MASK,
				ISP_FED_DG_PHS_OFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_FED_BL_PHS, ISP_FED_BL_PHS_XPHS_OFST_MASK,
				ISP_FED_BL_PHS_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_FED_BL_PHS, ISP_FED_BL_PHS_YPHS_OFST_MASK,
				ISP_FED_BL_PHS_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_DEFLICKER_OFST, ISP_DEFLICKER_OFST_XPHS_OFST_MASK,
				ISP_DEFLICKER_OFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_DEFLICKER_OFST, ISP_DEFLICKER_OFST_YPHS_OFST_MASK,
				ISP_DEFLICKER_OFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_CAC_CNTL, ISP_CAC_CNTL_XPHS_OFST_MASK,
				ISP_CAC_CNTL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_CAC_CNTL, ISP_CAC_CNTL_YPHS_OFST_MASK,
				ISP_CAC_CNTL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_LSWB_IDG_OFST, ISP_LSWB_IDG_OFST_XPHS_OFST_MASK,
				ISP_LSWB_IDG_OFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_LSWB_IDG_OFST, ISP_LSWB_IDG_OFST_YPHS_OFST_MASK,
				ISP_LSWB_IDG_OFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_LSWB_BLC_PHSOFST, ISP_LSWB_BLC_PHSOFST_XPHS_OFST_MASK,
				ISP_LSWB_BLC_PHSOFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_LSWB_BLC_PHSOFST, ISP_LSWB_BLC_PHSOFST_YPHS_OFST_MASK,
				ISP_LSWB_BLC_PHSOFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_LSWB_WB_PHSOFST, ISP_LSWB_WB_PHSOFST_XPHS_OFST_MASK,
				ISP_LSWB_WB_PHSOFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_LSWB_WB_PHSOFST, ISP_LSWB_WB_PHSOFST_YPHS_OFST_MASK,
				ISP_LSWB_WB_PHSOFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_LSWB_LNS_PHSOFST, ISP_LSWB_LNS_PHSOFST_XPHS_OFST_MASK,
				ISP_LSWB_LNS_PHSOFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_LSWB_LNS_PHSOFST, ISP_LSWB_LNS_PHSOFST_YPHS_OFST_MASK,
				ISP_LSWB_LNS_PHSOFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_LTM_FLT_CTRL, ISP_LTM_FLT_CTRL_XPHS_OFST_MASK,
				ISP_LTM_FLT_CTRL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_LTM_FLT_CTRL, ISP_LTM_FLT_CTRL_YPHS_OFST_MASK,
				ISP_LTM_FLT_CTRL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_DMS_COMMON_PARAM0, ISP_DMS_COMMON_PARAM0_XPHS_OFST_MASK,
				ISP_DMS_COMMON_PARAM0_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_DMS_COMMON_PARAM0, ISP_DMS_COMMON_PARAM0_YPHS_OFST_MASK,
				ISP_DMS_COMMON_PARAM0_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_DMS_RBREF, ISP_DMS_RBREF_XPHASE_OFST_MASK,
				ISP_DMS_RBREF_XPHASE_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_DMS_RBREF, ISP_DMS_RBREF_YPHASE_OFST_MASK,
				ISP_DMS_RBREF_YPHASE_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_CTRL_XPHS_OFST_MASK,
				ISP_AF_CTRL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_CTRL_YPHS_OFST_MASK,
				ISP_AF_CTRL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_AE_CTRL, ISP_AE_CTRL_XPHS_OFST_MASK,
				ISP_AE_CTRL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_AE_CTRL, ISP_AE_CTRL_YPHS_OFST_MASK,
				ISP_AE_CTRL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_AWB_CTRL, ISP_AWB_CTRL_XPHS_OFST_MASK,
				ISP_AWB_CTRL_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_AWB_CTRL, ISP_AWB_CTRL_YPHS_OFST_MASK,
				ISP_AWB_CTRL_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_WDR_COMMON, ISP_WDR_COMMON_XPHS_OFST_MASK,
				ISP_WDR_COMMON_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_WDR_COMMON, ISP_WDR_COMMON_YPHS_OFST_MASK,
				ISP_WDR_COMMON_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, ISP_RAWTNR_XPHS_OFST, ISP_RAWTNR_XPHS_OFST_XPHS_OFST_MASK,
				ISP_RAWTNR_XPHS_OFST_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, ISP_RAWTNR_XPHS_OFST, ISP_RAWTNR_XPHS_OFST_YPHS_OFST_MASK,
				ISP_RAWTNR_XPHS_OFST_YPHS_OFST(info->yofst));

	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE, YUVTNR_MN_MODE_XPHS_OFST_MASK,
				YUVTNR_MN_MODE_XPHS_OFST(info->xofst));
	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE, YUVTNR_MN_MODE_YPHS_OFST_MASK,
				YUVTNR_MN_MODE_YPHS_OFST(info->yofst));
}

void c4_isp_febe_cfg_size(struct c4_isp_device *isp,
			  struct v4l2_mbus_framefmt *fmt)
{
	c4_isp_base_write(isp, ISP_TOP_FRM_SIZE,
			  ISP_TOP_FRM_SIZE_IHSIZE(fmt->width) |
			  ISP_TOP_FRM_SIZE_IVSIZE(fmt->height));
}

void c4_isp_febe_cfg_tile_coord(struct c4_isp_device *isp)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_BLANK_MASK,
				ISP_TOP_TILE_CTRL0_BLANK(core_tile->blank));
	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_MODE_MASK,
				core_tile->mode);
	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_IDX_SEL_MASK,
				ISP_TOP_TILE_CTRL0_TILE_IDX_SEL_EN);
	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_HNUM_MASK,
				ISP_TOP_TILE_CTRL0_TILE_HNUM(core_tile->hnum));
	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_VNUM_MASK,
				ISP_TOP_TILE_CTRL0_TILE_VNUM(core_tile->vnum));

	c4_isp_base_write(isp, ISP_TOP_TILE_CTRL1,
			  ISP_TOP_TILE_CTRL1_ROVLP(core_tile->ovlap[0]) |
			  ISP_TOP_TILE_CTRL1_LOVLP(core_tile->ovlap[1]) |
			  ISP_TOP_TILE_CTRL1_BOVLP(core_tile->ovlap[2]) |
			  ISP_TOP_TILE_CTRL1_TOVLP(core_tile->ovlap[3]));

	for (unsigned int i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		c4_isp_base_write(isp, ISP_TOP_TILE_CTRL_IH0 + i * 4,
				  ISP_TOP_TILE_CTRL_IH0_IHGBN(core_tile->ihbgn[i]) |
				  ISP_TOP_TILE_CTRL_IH0_IHEND(core_tile->ihend[i]));

		c4_isp_base_write(isp, ISP_TOP_TILE_CTRL_IV0 + i * 4,
				  ISP_TOP_TILE_CTRL_IV0_IVBGN(core_tile->ivbgn[i]) |
				  ISP_TOP_TILE_CTRL_IV0_IVEND(core_tile->ivend[i]));

		c4_isp_base_write(isp, ISP_TOP_TILE_CTRL_OH0 + i * 4,
				  ISP_TOP_TILE_CTRL_OH0_OHBGN(core_tile->ohbgn[i]) |
				  ISP_TOP_TILE_CTRL_OH0_OHEND(core_tile->ohend[i]));

		c4_isp_base_write(isp, ISP_TOP_TILE_CTRL_OV0 + i * 4,
				  ISP_TOP_TILE_CTRL_OV0_OVBGN(core_tile->ovbgn[i]) |
				  ISP_TOP_TILE_CTRL_OV0_OVEND(core_tile->ovend[i]));
	}
}

static void c4_isp_febe_cfg_tile_crop_enable(struct c4_isp_device *isp, char idx, bool ofe_en)
{
	u32 val;

	if (idx == 1) {
		val = isp->core.cfg_info.img_mode == C4_ISP_IMAGE_HDR ? 4 :
			ofe_en ? 2 : 0;
		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_0,
				  ISP_TOP_TILE_CROP_0_OFE_OUT_HCUT(val) |
				  ISP_TOP_TILE_CROP_0_OFE_OUT_VCUT(2) |
				  ISP_TOP_TILE_CROP_0_DFE_BNR_HCUT(8) |
				  ISP_TOP_TILE_CROP_0_DFE_BNR_VCUT(4));
	}

	if (idx == 2) {
		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_1,
				  ISP_TOP_TILE_CROP_1_OBE_LNS_HCUT(0) |
				  ISP_TOP_TILE_CROP_1_OBE_LNS_VCUT(0) |
				  ISP_TOP_TILE_CROP_1_OBE_TM_HCUT(3) |
				  ISP_TOP_TILE_CROP_1_OBE_TM_VCUT(3));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_2,
				  ISP_TOP_TILE_CROP_2_DMS_CORE_HCUT(10) |
				  ISP_TOP_TILE_CROP_2_DMS_WBUF_VCUT(4) |
				  ISP_TOP_TILE_CROP_2_CAC_HCUT(4) |
				  ISP_TOP_TILE_CROP_2_CAC_VCUT(2));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_3,
				  ISP_TOP_TILE_CROP_3_DMSPP_HCUT(6) |
				  ISP_TOP_TILE_CROP_3_DMSPP_VCUT(2));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_4,
				  ISP_TOP_TILE_CROP_4_POST0_HCUT(0) |
				  ISP_TOP_TILE_CROP_4_POST0_VCUT(0));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_5,
				  ISP_TOP_TILE_CROP_5_FE_OUT_RCUT(2) |
				  ISP_TOP_TILE_CROP_5_FE_OUT_LCUT(2) |
				  ISP_TOP_TILE_CROP_5_FE_OUT_BCUT(2) |
				  ISP_TOP_TILE_CROP_5_FE_OUT_TCUT(2));
	}
}

static void c4_isp_febe_cfg_tile_crop_disable(struct c4_isp_device *isp, char idx)
{
	if (idx == 1)
		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_0,
				  ISP_TOP_TILE_CROP_0_OFE_OUT_HCUT(0) |
				  ISP_TOP_TILE_CROP_0_OFE_OUT_VCUT(0) |
				  ISP_TOP_TILE_CROP_0_DFE_BNR_HCUT(0) |
				  ISP_TOP_TILE_CROP_0_DFE_BNR_VCUT(0));

	if (idx == 2) {
		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_1,
				  ISP_TOP_TILE_CROP_1_OBE_LNS_HCUT(0) |
				  ISP_TOP_TILE_CROP_1_OBE_LNS_VCUT(0) |
				  ISP_TOP_TILE_CROP_1_OBE_TM_HCUT(0) |
				  ISP_TOP_TILE_CROP_1_OBE_TM_VCUT(0));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_2,
				  ISP_TOP_TILE_CROP_2_DMS_CORE_HCUT(0) |
				  ISP_TOP_TILE_CROP_2_DMS_WBUF_VCUT(0) |
				  ISP_TOP_TILE_CROP_2_CAC_HCUT(0) |
				  ISP_TOP_TILE_CROP_2_CAC_VCUT(0));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_3,
				  ISP_TOP_TILE_CROP_3_DMSPP_HCUT(0) |
				  ISP_TOP_TILE_CROP_3_DMSPP_VCUT(0));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_4,
				  ISP_TOP_TILE_CROP_4_POST0_HCUT(0) |
				  ISP_TOP_TILE_CROP_4_POST0_VCUT(0));

		c4_isp_base_write(isp, ISP_TOP_TILE_CROP_5,
				  ISP_TOP_TILE_CROP_5_FE_OUT_RCUT(0) |
				  ISP_TOP_TILE_CROP_5_FE_OUT_LCUT(0) |
				  ISP_TOP_TILE_CROP_5_FE_OUT_BCUT(0) |
				  ISP_TOP_TILE_CROP_5_FE_OUT_TCUT(0));
	}
}

void c4_isp_febe_cfg_tile_crop(struct c4_isp_device *isp, char idx, bool ofe_en)
{
	struct c4_isp_tile_cfg *core_tile = &isp->core_tile;

	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL_EXT,
				ISP_TOP_TILE_CTRL_EXT_CROP_MASK,
				core_tile->crop_en);

	if (core_tile->crop_en == ISP_TOP_TILE_CTRL_EXT_CROP_DIS)
		c4_isp_febe_cfg_tile_crop_disable(isp, idx);
	else
		c4_isp_febe_cfg_tile_crop_enable(isp, idx, ofe_en);
}

void c4_isp_febe_cfg_line_tile(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_WBUF_MODE_MASK,
				ISP_TOP_CTRL0_WBUF_MODE_TILE_BLANK);

	c4_isp_base_update_bits(isp, ISP_TOP_TILE_CTRL0,
				ISP_TOP_TILE_CTRL0_TILE_SRC_MASK,
				ISP_TOP_TILE_CTRL0_TILE_SRC_DOUT_VEND);
	c4_isp_base_update_bits(isp, ISP_CAC_CLK_CTRL,
				ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_MASK,
				ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_EN);
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_MASK,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_EN);

	c4_isp_base_update_bits(isp, ISP_YUV444TO420,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_MASK,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_0);
	c4_isp_base_update_bits(isp, ISP_TOP_CTRL0,
				ISP_TOP_CTRL0_RAM_MODE_MASK,
				ISP_TOP_CTRL0_RAM_MODE_3);
	c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
				ISP_BE_CTRL1_NR_RAM_MODE_MASK,
				ISP_BE_CTRL1_NR_RAM_MODE_LINE);

	c4_isp_base_update_bits(isp, YUVCNR_CTRL,
				YUVCNR_CTRL_C_LAYER3_EN_MASK,
				YUVCNR_CTRL_C_LAYER3_DIS);
	c4_isp_base_update_bits(isp, YUVCNR_CTRL,
				YUVCNR_CTRL_C_LAYER2_EN_MASK,
				YUVCNR_CTRL_C_LAYER2_DIS);

	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_FORCEMASK,
				ISP_WDR_MDECI_FORCEMASK_EN_MASK,
				ISP_WDR_MDECI_FORCEMASK_EN(0));

	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_FS_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_FS_VLAP_MODE_DIS);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_SNR_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_SNR_VLAP_MODE_DIS);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_CNR_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_CNR_VLAP_MODE_DIS);

	c4_isp_base_write(isp, YUVNR_SNR_BEXT,
			  YUVNR_SNR_BEXT_HEXT_LFT(0) |
			  YUVNR_SNR_BEXT_HEXT_RGT(0) |
			  YUVNR_SNR_BEXT_VEXT_TOP(0) |
			  YUVNR_SNR_BEXT_VEXT_BOT(0));
}

void c4_isp_febe_cfg_user_wmif_fmt(struct c4_isp_device *isp,
				   struct c4_isp_pyr_wmif_params *wmif)
{
	u32 reg_idwmif_cfg;
	u32 reg_idwmif_len_size;
	u32 reg_idwmif_ddr_loop;
	u32 bits_mode;
	u32 loop_en;
	u32 stride;

	if (wmif->id > C4_ISP_USER4_WMIF)
		return;

	if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_0) {
		reg_idwmif_cfg = IDWMIF_CFG_0;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_0;
		reg_idwmif_ddr_loop = IDWMIF_DDR_LOOP_0;
	} else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_1) {
		reg_idwmif_cfg = IDWMIF_CFG_1;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_1;
		reg_idwmif_ddr_loop = IDWMIF_DDR_LOOP_1;
	} else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_2) {
		reg_idwmif_cfg = IDWMIF_CFG_2;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_2;
		reg_idwmif_ddr_loop = IDWMIF_DDR_LOOP_2;
	} else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_3) {
		reg_idwmif_cfg = IDWMIF_CFG_3;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_3;
		reg_idwmif_ddr_loop = IDWMIF_DDR_LOOP_3;
	} else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_4) {
		reg_idwmif_cfg = IDWMIF_CFG_4;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_4;
		reg_idwmif_ddr_loop = IDWMIF_DDR_LOOP_4;
	} else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_5) {
		reg_idwmif_cfg = IDWMIF_CFG_5;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_5;
		reg_idwmif_ddr_loop = IDWMIF_DDR_LOOP_5;
	} else {
		return;
	}

	stride = ALIGN(wmif->src_hsize * wmif->src_bits,
		       C4_ISP_WMIF_STRIDE_ALIGN_BYTES * BITS_PER_BYTE);
	stride /= (C4_ISP_WMIF_STRIDE_ALIGN_DIV * BITS_PER_BYTE);
	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_cfg, wmif->id),
				   IDWMIF_CFG_0_STRIDE_MASK,
				   IDWMIF_CFG_0_STRIDE(stride));

	bits_mode = wmif->src_bits == 8 ? IDWMIF_CFG_0_BITS_MODE_8BITS :
		    wmif->src_bits == 10 ? IDWMIF_CFG_0_BITS_MODE_10BITS :
		    wmif->src_bits == 12 ? IDWMIF_CFG_0_BITS_MODE_12BITS :
		    wmif->src_bits == 14 ? IDWMIF_CFG_0_BITS_MODE_14BITS :
		    wmif->src_bits == 16 ? IDWMIF_CFG_0_BITS_MODE_16BITS :
		    wmif->src_bits == 32 ? IDWMIF_CFG_0_BITS_MODE_32BITS :
		    IDWMIF_CFG_0_BITS_MODE_8BITS;
	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_cfg, wmif->id),
				   IDWMIF_CFG_0_BITS_MODE_MASK,
				   bits_mode);

	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_cfg, wmif->id),
				   IDWMIF_CFG_0_PACK_MODE_MASK,
				   IDWMIF_CFG_0_PACK_MODE_1X);

	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(IDWMIF_FRM_CTRL, wmif->id),
				   IDWMIF_FRM_CTRL_EOL_SEL_MASK,
				   IDWMIF_FRM_CTRL_EOL_SEL_1);
	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(IDWMIF_FRM_CTRL, wmif->id),
				   IDWMIF_FRM_CTRL_VMODE_SEL_MASK,
				   IDWMIF_FRM_CTRL_VMODE_SEL_1);

	c4_isp_base_hw_write(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_len_size, wmif->id),
			     IDWMIF_LEN_SIZE_0_LEN_SIZE(wmif->src_vsize) |
			     IDWMIF_LEN_SIZE_0_HSIZE(0) |
			     IDWMIF_LEN_SIZE_0_CNT_NUM(1));

	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_ddr_loop, wmif->id),
				   IDWMIF_DDR_LOOP_0_DDR_MAXIMUM_MASK,
				   IDWMIF_DDR_LOOP_0_DDR_MAXIMUM(wmif->ldf_vsize));

	loop_en = wmif->ldf_en ? IDWMIF_DDR_LOOP_0_LOOP_EN : IDWMIF_DDR_LOOP_0_LOOP_DIS;
	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_ddr_loop, wmif->id),
				   IDWMIF_DDR_LOOP_0_LOOP_EN_MASK, loop_en);
}

void c4_isp_febe_cfg_user_wmif_buff(struct c4_isp_device *isp,
				    struct c4_isp_pyr_wmif_params *wmif)
{
	u32 reg_idwmif_baddr;

	if (wmif->id > C4_ISP_USER4_WMIF)
		return;

	if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_0)
		reg_idwmif_baddr = IDWMIF_BADDR_0;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_1)
		reg_idwmif_baddr = IDWMIF_BADDR_1;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_2)
		reg_idwmif_baddr = IDWMIF_BADDR_2;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_3)
		reg_idwmif_baddr = IDWMIF_BADDR_3;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_4)
		reg_idwmif_baddr = IDWMIF_BADDR_4;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_5)
		reg_idwmif_baddr = IDWMIF_BADDR_5;
	else
		return;

	c4_isp_base_hw_write(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_baddr, wmif->id),
			     IDWMIF_BADDR_0_BADDR(wmif->addr));
}

void c4_isp_febe_user_wmif_enable(struct c4_isp_device *isp,
				  struct c4_isp_pyr_wmif_params *wmif)
{
	u32 reg_idwmif_cfg;

	if (wmif->id > C4_ISP_USER4_WMIF)
		return;

	if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_0)
		reg_idwmif_cfg = IDWMIF_CFG_0;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_1)
		reg_idwmif_cfg = IDWMIF_CFG_1;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_2)
		reg_idwmif_cfg = IDWMIF_CFG_2;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_3)
		reg_idwmif_cfg = IDWMIF_CFG_3;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_4)
		reg_idwmif_cfg = IDWMIF_CFG_4;
	else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_5)
		reg_idwmif_cfg = IDWMIF_CFG_5;
	else
		return;

	c4_isp_base_hw_update_bits(isp, C4_ISP_CORE_USER_WMIF(reg_idwmif_cfg, wmif->id),
				   IDWMIF_CFG_0_EN_MASK, wmif->enable);
}

void c4_isp_febe_cfg_bnr_wmif(struct c4_isp_device *isp,
			      struct c4_isp_pyr_wmif_params *wmif)
{
	u32 reg_idwmif_cfg;
	u32 reg_idwmif_len_size;
	u32 reg_idwmif_baddr;
	u16 stride;

	if (wmif->id != C4_ISP_BNR_WMIF)
		return;

	if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_0) {
		reg_idwmif_cfg = IDWMIF_CFG_0;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_0;
		reg_idwmif_baddr = IDWMIF_BADDR_0;
	} else if (wmif->chnl == C4_ISP_PYR_WMIF_CHNL_1) {
		reg_idwmif_cfg = IDWMIF_CFG_1;
		reg_idwmif_len_size = IDWMIF_LEN_SIZE_1;
		reg_idwmif_baddr = IDWMIF_BADDR_1;
	} else {
		return;
	}

	stride = DIV_ROUND_UP(wmif->src_hsize * wmif->src_bits, 512) * 4;
	c4_isp_base_update_bits(isp, C4_ISP_CORE_BNR_WMIF(reg_idwmif_cfg),
				IDWMIF_CFG_0_STRIDE_MASK,
				IDWMIF_CFG_0_STRIDE(stride));

	c4_isp_base_update_bits(isp, C4_ISP_CORE_BNR_WMIF(reg_idwmif_cfg),
				IDWMIF_CFG_0_BITS_MODE_MASK,
				IDWMIF_CFG_0_BITS_MODE_16BITS);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_BNR_WMIF(reg_idwmif_cfg),
				IDWMIF_CFG_0_PACK_MODE_MASK,
				IDWMIF_CFG_0_PACK_MODE_1X);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_FRM_CTRL),
				IDWMIF_FRM_CTRL_EOL_SEL_MASK,
				IDWMIF_FRM_CTRL_EOL_SEL_0);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_FRM_CTRL),
				IDWMIF_FRM_CTRL_VMODE_SEL_MASK,
				IDWMIF_FRM_CTRL_VMODE_SEL_0);

	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(reg_idwmif_len_size),
			  IDWMIF_LEN_SIZE_0_LEN_SIZE(wmif->src_vsize) |
			  IDWMIF_LEN_SIZE_0_HSIZE(0) |
			  IDWMIF_LEN_SIZE_0_CNT_NUM(1));

	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(reg_idwmif_baddr),
			  IDWMIF_BADDR_0_BADDR(wmif->addr));

	c4_isp_base_update_bits(isp, C4_ISP_CORE_BNR_WMIF(reg_idwmif_cfg),
				IDWMIF_CFG_0_EN_MASK,
				wmif->enable);
}

void c4_isp_febe_cfg_lite_rmif(struct c4_isp_device *isp,
			       struct c4_isp_lite_rmif_params *rmif)
{
	u32 luma_fifo_size = isp->fpga_env ? 64 : 32;
	u32 chrm_fifo_size = isp->fpga_env ? 64 : 32;
	u32 bits_mode;
	u32 stride;

	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL1, rmif->id),
				LITE_MIF0_RMIF_CTRL1_WIND_MODE_MASK,
				LITE_MIF0_RMIF_CTRL1_WIND_MODE_DIS);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL1, rmif->id),
				LITE_MIF0_RMIF_CTRL1_BADDR_MODE_MASK,
				LITE_MIF0_RMIF_CTRL1_BADDR_MODE_EN);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_TOP_CTRL, rmif->id),
				LITE_RMIF_TOP_CTRL_PLANE_MODE_MASK,
				LITE_RMIF_TOP_CTRL_PLANE_MODE_1PLANE);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_TOP_CTRL, rmif->id),
				LITE_RMIF_TOP_CTRL_FMT_MODE_MASK,
				rmif->fmt_mode);

	bits_mode = rmif->src_bits == 8 ? LITE_RMIF_TOP_CTRL_BITS_MODE_8 :
		    rmif->src_bits == 10 ? LITE_RMIF_TOP_CTRL_BITS_MODE_10IN10 :
		    rmif->src_bits == 16 ? LITE_RMIF_TOP_CTRL_BITS_MODE_10IN16 :
					   LITE_RMIF_TOP_CTRL_BITS_MODE_10IN12;
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_TOP_CTRL, rmif->id),
				LITE_RMIF_TOP_CTRL_BITS_MODE_MASK,
				bits_mode);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_TOP_CTRL, rmif->id),
				LITE_RMIF_TOP_CTRL_LATENCY_MODE_MASK,
				LITE_RMIF_TOP_CTRL_LATENCY_MODE_EN);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_TOP_CTRL, rmif->id),
				LITE_RMIF_TOP_CTRL_LUMA_ONLY_MASK,
				rmif->luma_only);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_FIFO_SIZE, rmif->id),
				LITE_RMIF_FIFO_SIZE_LUMA_FIFO_SIZE_MASK,
				LITE_RMIF_FIFO_SIZE_LUMA_FIFO_SIZE(luma_fifo_size));
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_RMIF_FIFO_SIZE, rmif->id),
				LITE_RMIF_FIFO_SIZE_CHRM_FIFO_SIZE_MASK,
				LITE_RMIF_FIFO_SIZE_CHRM_FIFO_SIZE(chrm_fifo_size));

	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL2, rmif->id),
				LITE_MIF0_RMIF_CTRL2_BUBBLE_MASK,
				rmif->bubble);

	stride = rmif->luma_only ? DIV_ROUND_UP(rmif->src_hsize * rmif->src_bits, 512) * 4 : 0;
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL3, rmif->id),
				LITE_MIF0_RMIF_CTRL3_STRIDE_MASK,
				LITE_MIF0_RMIF_CTRL3_STRIDE(stride));

	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL5, rmif->id),
				LITE_MIF0_RMIF_CTRL5_PACK_MODE_MASK,
				rmif->pack_mode);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL5, rmif->id),
				LITE_MIF0_RMIF_CTRL5_BITS_MODE_MASK,
				rmif->bits_mode);

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, rmif->id),
			  LITE_MIF0_RMIF_CTRL4_BADDR(rmif->addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_LUMA_RMIF_SCOPE_X, rmif->id),
			  LITE_LUMA_RMIF_SCOPE_X_START(0) |
			  LITE_LUMA_RMIF_SCOPE_X_END(0));
	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_LUMA_RMIF_SCOPE_Y, rmif->id),
			  LITE_LUMA_RMIF_SCOPE_Y_START(0) |
			  LITE_LUMA_RMIF_SCOPE_Y_END(0));

	c4_isp_base_update_bits(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL1, rmif->id),
				LITE_MIF0_RMIF_CTRL1_MIF0_EN_MASK,
				rmif->enable);
}

void c4_isp_febe_cfg_alp_wmif(struct c4_isp_device *isp,
			      struct c4_isp_alp_wmif_params *wmif)
{
	u32 stride = DIV_ROUND_UP(wmif->src_hsize * wmif->src_bits, 512) * 4;

	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL3),
				ISP_WMIF_CTRL3_STRIDE_MASK,
				ISP_WMIF_CTRL3_STRIDE(stride));

	c4_isp_base_write(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL4),
			  ISP_WMIF_CTRL4_BADDR(wmif->base_addr));

	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL5),
				ISP_WMIF_CTRL5_BITS_MODE_MASK,
				wmif->bits_mode);
	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL5),
				ISP_WMIF_CTRL5_PACK_MODE_MASK,
				wmif->pack_mode);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL1),
				ISP_WMIF_CTRL1_BURST_LEN_MASK,
				ISP_WMIF_CTRL1_BURST_LEN_8_BYTES);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL1),
				ISP_WMIF_CTRL1_SIZE_COMB_MODE_MASK,
				ISP_WMIF_CTRL1_SIZE_COMB_MODE_1X);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL2),
				ISP_WMIF_CTRL2_VMODE_EN_MASK,
				ISP_WMIF_CTRL2_VMODE_DIS);

	c4_isp_base_update_bits(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL1),
				ISP_WMIF_CTRL1_EN_MASK,
				wmif->enable);
}

void c4_isp_febe_cfg_nr_dpath(struct c4_isp_device *isp)
{
	struct c4_isp_core_cfg_info *cfg_info = &isp->core.cfg_info;
	u32 ddr_to_cur; // rawtnr read pre frame from ddr
	u32 alp_to_ddr; // rawtnr write alp_ds to ddr
	u32 ddr_to_alp; // rawtnr read alp_ds from ddr
	u32 mix_to_ddr; // fe write pix_ds(ds_pre) to ddr
	u32 mix_to_out; // fe transfer pix_ds(ds_cur) to yuvtnr directly
	u32 lcge_alp_force; // lcge need the alpha info of rawtnr

	c4_isp_base_update_bits(isp, ISP_RNR_FRM_CTRL,
				ISP_RNR_FRM_CTRL_FRM_REF_MASK,
				ISP_RNR_FRM_CTRL_FRM_REF_SOFT);

	ddr_to_cur = (cfg_info->rawtnr_en && isp->be_frm_seq) ? ISP_RNR_MIF_CTRL_DDR_TO_CUR_EN :
								ISP_RNR_MIF_CTRL_DDR_TO_CUR_DIS;
	c4_isp_base_update_bits(isp, ISP_RNR_MIF_CTRL, ISP_RNR_MIF_CTRL_DDR_TO_CUR_MASK, ddr_to_cur);

	alp_to_ddr = (cfg_info->rawtnr_en && isp->be_frm_seq > 1) ? ISP_RNR_MIF_CTRL_ALP_TO_DDR_EN :
								    ISP_RNR_MIF_CTRL_ALP_TO_DDR_DIS;
	c4_isp_base_update_bits(isp, ISP_RNR_MIF_CTRL, ISP_RNR_MIF_CTRL_ALP_TO_DDR_MASK, alp_to_ddr);

	ddr_to_alp = (cfg_info->rawtnr_en && isp->be_frm_seq > 2) ? ISP_RNR_MIF_CTRL_DDR_TO_ALP_EN :
								    ISP_RNR_MIF_CTRL_DDR_TO_ALP_DIS;
	c4_isp_base_update_bits(isp, ISP_RNR_MIF_CTRL, ISP_RNR_MIF_CTRL_DDR_TO_ALP_MASK, ddr_to_alp);

	lcge_alp_force = (cfg_info->rawtnr_en && isp->be_frm_seq > 2) ? ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_DIS :
									ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_EN;
	c4_isp_base_update_bits(isp, ISP_CAC_CLK_CTRL, ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_MASK, lcge_alp_force);

	mix_to_ddr = cfg_info->yuvtnr_en ? ISP_RNR_MIF_CTRL_MIX_TO_DDR_EN :
					   ISP_RNR_MIF_CTRL_MIX_TO_DDR_DIS;
	c4_isp_base_update_bits(isp, ISP_RNR_MIF_CTRL, ISP_RNR_MIF_CTRL_MIX_TO_DDR_MASK, mix_to_ddr);

	mix_to_out = (cfg_info->yuvtnr_en && cfg_info->fe2be_link) ? ISP_RNR_MIF_CTRL_MIX_TO_OUT_EN :
								     ISP_RNR_MIF_CTRL_MIX_TO_OUT_DIS;
	c4_isp_base_update_bits(isp, ISP_RNR_MIF_CTRL, ISP_RNR_MIF_CTRL_MIX_TO_OUT_MASK, mix_to_out);
}

void c4_isp_febe_cfg_yuvtnr_ctrl(struct c4_isp_device *isp)
{
	u32 mn_mode;

	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
				YUVNR_COMMON_CTRL_TNR_PRE_DIS);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_MIF_WR_TNR_EN_MASK,
				YUVNR_COMMON_CTRL_MIF_WR_TNR_EN);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_MIF_WR_ALPIIR_EN_MASK,
				YUVNR_COMMON_CTRL_MIF_WR_ALPIIR_EN);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_MN_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_MN_VLAP_MODE_DIS);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_FS_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_FS_VLAP_MODE_EN);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_SNR_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_SNR_VLAP_MODE_EN);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_CNR_VLAP_MODE_MASK,
				YUVNR_COMMON_CTRL_CNR_VLAP_MODE_EN);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_HP_PROC_MODE_MASK,
				YUVNR_COMMON_CTRL_HP_PROC_MODE_EN);

	c4_isp_base_update_bits(isp, ISP_BE_MISC_CTRL,
				ISP_BE_MISC_CTRL_MIF2PST_EN_MASK,
				ISP_BE_MISC_CTRL_MIF2PST_DIS);

	if (isp->core.cfg_info.work_mode != C4_ISP_SCANTILE_MODE) {
		mn_mode = isp->core.cfg_info.yuvtnr_en ?
			   ISP_BE_CTRL1_MN_MODE_EN :
			   ISP_BE_CTRL1_MN_MODE_DIS;
		c4_isp_base_update_bits(isp, ISP_BE_CTRL1,
					ISP_BE_CTRL1_MN_MODE_MASK,
					mn_mode);
	}

	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE,
				YUVTNR_MN_MODE_SAD_BLK_MODE_MASK,
				YUVTNR_MN_MODE_SAD_BLK_MODE_9X7);

	c4_isp_base_update_bits(isp, YUVCNR_CTRL,
				YUVCNR_CTRL_C_LAYER3_EN_MASK,
				YUVCNR_CTRL_C_LAYER3_EN);
	c4_isp_base_update_bits(isp, YUVCNR_CTRL,
				YUVCNR_CTRL_C_LAYER2_EN_MASK,
				YUVCNR_CTRL_C_LAYER2_EN);

	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE,
				YUVTNR_MN_MODE_MN_MIX_EN_MASK,
				YUVTNR_MN_MODE_MN_MIX_DIS);

	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_FILT_EN_MASK,
				YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_FILT_DIS);
	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_LP_ALPHA_FILT_EN_MASK,
				YUVTNR_COASE_ALPHA_MAX_LP_ALPHA_FILT_DIS);
}

void c4_isp_febe_cfg_yuvnr_post(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_BE_MISC_CTRL,
				ISP_BE_MISC_CTRL_MIF2PST_EN_MASK,
				ISP_BE_MISC_CTRL_MIF2PST_EN);
}

void c4_isp_febe_cfg_nr_enable(struct c4_isp_device *isp)
{
	struct c4_isp_core_cfg_info *cfg_info = &isp->core.cfg_info;
	u32 rawtnr_en;
	u32 lcge_en;
	u32 yuvtnr_en;

	rawtnr_en = cfg_info->rawtnr_en ? ISP_TOP_FED_CTRL_RAWTNR_EN :
					  ISP_TOP_FED_CTRL_RAWTNR_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
				ISP_TOP_FED_CTRL_RAWTNR_MASK, rawtnr_en);

	lcge_en = cfg_info->lcge_en ? ISP_TOP_OBE_CTRL_LCGE_EN :
				      ISP_TOP_OBE_CTRL_LCGE_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
				ISP_TOP_OBE_CTRL_LCGE_MASK, lcge_en);

	yuvtnr_en = cfg_info->yuvtnr_en ? ISP_TOP_POST_CTRL_YUVTNR0_EN :
					  ISP_TOP_POST_CTRL_YUVTNR0_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
				ISP_TOP_POST_CTRL_YUVTNR0_MASK, yuvtnr_en);

	c4_isp_base_update_bits(isp, ISP_CAC_CLK_CTRL,
				ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_MASK,
				ISP_CAC_CLK_CTRL_LCGE_ALP_FORCE0_EN);
}

void c4_isp_febe_cfg_nr_disable(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
				ISP_TOP_FED_CTRL_RAWTNR_MASK,
				ISP_TOP_FED_CTRL_RAWTNR_DIS);

	c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
				ISP_TOP_OBE_CTRL_LCGE_MASK,
				ISP_TOP_OBE_CTRL_LCGE_DIS);

	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
				ISP_TOP_POST_CTRL_YUVTNR0_MASK,
				ISP_TOP_POST_CTRL_YUVTNR0_DIS);
}

void c4_isp_febe_cfg_allscan_nr_buff(struct c4_isp_device *isp)
{
	struct c4_isp_vfce_params vfce;
	struct c4_isp_vfcd_params vfcd;

	vfce.id = C4_ISP_VFCE_2;
	vfce.body_addr_0 = isp->core.yuvnr_body.cur_buff->dma_addr;
	vfce.body_addr_1 = isp->core.yuvnr_body.cur_buff->dma_addr + isp->core.yuvnr_body.offset;
	c4_isp_vfce_cfg_chnl_buff(isp, &vfce);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.luma_body_base_addr = isp->core.yuvnr_body.done_buff->dma_addr;
	vfcd.chrm_body_base_addr = isp->core.yuvnr_body.done_buff->dma_addr + isp->core.yuvnr_body.offset;
	c4_isp_vfcd_cfg_chnl_buff(isp, &vfcd);

	c4_isp_base_write(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL4),
			  ISP_WMIF_CTRL4_BADDR(isp->core.yuvnr_alp.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_4),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.yuvnr_alp.done_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_BADDR_0),
			  IDWMIF_BADDR_0_BADDR(isp->core.bnr_mn.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_3),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_mn.done_buff->dma_addr));

	if (isp->be_frm_seq > 1)
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
					YUVNR_COMMON_CTRL_TNR_PRE_EN);
	else
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
					YUVNR_COMMON_CTRL_TNR_PRE_DIS);
}

void c4_isp_febe_cfg_scantile_fe_raw_buff(struct c4_isp_device *isp)
{
	struct c4_isp_vfce_params vfce;
	struct c4_isp_vfcd_params vfcd;

	vfce.id = C4_ISP_VFCE_1;
	vfce.body_addr_0 = isp->core.fe_raw.cur_buff->dma_addr;
	vfce.body_addr_1 = isp->core.fe_raw.cur_buff->dma_addr;
	c4_isp_vfce_cfg_chnl_buff(isp, &vfce);

	vfcd.id = C4_ISP_VFCD_4;
	vfcd.luma_body_base_addr = isp->core.fe_raw.cur_buff->dma_addr;
	vfcd.chrm_body_base_addr = isp->core.fe_raw.cur_buff->dma_addr;
	c4_isp_vfcd_cfg_chnl_buff(isp, &vfcd);
}

void c4_isp_febe_cfg_scantile_rawtnr_buff(struct c4_isp_device *isp)
{
	struct c4_isp_hwlink_info *hwlk = &isp->hwlk;
	struct c4_isp_vfcd_params vfcd;

	/* Rawtnr alpha write  */
	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_BADDR_1),
			  IDWMIF_BADDR_1_BADDR(isp->core.bnr_alp.cur_buff->dma_addr));

	/* Rawtnr alpha read */
	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_0),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_alp.done_buff->dma_addr));

	/* Lcge alpha read */
	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_1),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_alp.cur_buff->dma_addr));

	/* Rawtnr ref read */
	vfcd.id = C4_ISP_VFCD_1;
	vfcd.luma_body_base_addr = hwlk->hwlk0_en ? isp->core.fe_raw.cur_buff->dma_addr :
						    isp->core.fe_raw.done_buff->dma_addr;
	vfcd.chrm_body_base_addr = hwlk->hwlk0_en ? isp->core.fe_raw.cur_buff->dma_addr :
						    isp->core.fe_raw.done_buff->dma_addr;
	c4_isp_vfcd_cfg_chnl_buff(isp, &vfcd);
}

void c4_isp_febe_cfg_scantile_yuvtnr_buff(struct c4_isp_device *isp)
{
	struct c4_isp_vfce_params vfce;
	struct c4_isp_vfcd_params vfcd;

	vfce.id = C4_ISP_VFCE_2;
	vfce.body_addr_0 = isp->core.yuvnr_body.cur_buff->dma_addr;
	vfce.body_addr_1 = isp->core.yuvnr_body.cur_buff->dma_addr + isp->core.yuvnr_body.offset;
	c4_isp_vfce_cfg_chnl_buff(isp, &vfce);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.luma_body_base_addr = isp->core.yuvnr_body.done_buff->dma_addr;
	vfcd.chrm_body_base_addr = isp->core.yuvnr_body.done_buff->dma_addr + isp->core.yuvnr_body.offset;
	c4_isp_vfcd_cfg_chnl_buff(isp, &vfcd);

	c4_isp_base_write(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL4),
			  ISP_WMIF_CTRL4_BADDR(isp->core.yuvnr_alp.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_4),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.yuvnr_alp.done_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_BADDR_0),
			  IDWMIF_BADDR_0_BADDR(isp->core.bnr_mn.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_2),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_mn.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_3),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_mn.done_buff->dma_addr));

	if (isp->be_frm_seq > 1)
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
					YUVNR_COMMON_CTRL_TNR_PRE_EN);
	else
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
					YUVNR_COMMON_CTRL_TNR_PRE_DIS);
}

void c4_isp_febe_cfg_alltile_rawtnr_buff(struct c4_isp_device *isp)
{
	struct c4_isp_vfce_params vfce;
	struct c4_isp_vfcd_params vfcd;

	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_BADDR_1),
			  IDWMIF_BADDR_1_BADDR(isp->core.bnr_alp.cur_buff->dma_addr));
	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_0),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_alp.done_buff->dma_addr));

	vfce.id = C4_ISP_VFCE_1;
	vfce.body_addr_0 = isp->core.fe_raw.cur_buff->dma_addr;
	vfce.body_addr_1 = isp->core.fe_raw.cur_buff->dma_addr;
	c4_isp_vfce_cfg_chnl_buff(isp, &vfce);

	vfcd.id = C4_ISP_VFCD_1;
	vfcd.luma_body_base_addr = isp->core.fe_raw.done_buff->dma_addr;
	vfcd.chrm_body_base_addr = isp->core.fe_raw.done_buff->dma_addr;
	c4_isp_vfcd_cfg_chnl_buff(isp, &vfcd);
}

void c4_isp_febe_cfg_alltile_yuvtnr_buff(struct c4_isp_device *isp)
{
	struct c4_isp_vfce_params vfce;
	struct c4_isp_vfcd_params vfcd;

	vfce.id = C4_ISP_VFCE_2;
	vfce.body_addr_0 = isp->core.yuvnr_body.cur_buff->dma_addr;
	vfce.body_addr_1 = isp->core.yuvnr_body.cur_buff->dma_addr + isp->core.yuvnr_body.offset;
	c4_isp_vfce_cfg_chnl_buff(isp, &vfce);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.luma_body_base_addr = isp->core.yuvnr_body.done_buff->dma_addr;
	vfcd.chrm_body_base_addr = isp->core.yuvnr_body.done_buff->dma_addr + isp->core.yuvnr_body.offset;
	c4_isp_vfcd_cfg_chnl_buff(isp, &vfcd);

	c4_isp_base_write(isp, C4_ISP_CORE_ALP_WMIF(ISP_WMIF_CTRL4),
			  ISP_WMIF_CTRL4_BADDR(isp->core.yuvnr_alp.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_4),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.yuvnr_alp.done_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_BNR_WMIF(IDWMIF_BADDR_0),
			  IDWMIF_BADDR_0_BADDR(isp->core.bnr_mn.cur_buff->dma_addr));

	c4_isp_base_write(isp, C4_ISP_CORE_LITE_RMIF(LITE_MIF0_RMIF_CTRL4, C4_ISP_LITE_RMIF_3),
			  LITE_MIF0_RMIF_CTRL4_BADDR(isp->core.bnr_mn.done_buff->dma_addr));

	if (isp->be_frm_seq > 1)
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
					YUVNR_COMMON_CTRL_TNR_PRE_EN);
	else
		c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
					YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
					YUVNR_COMMON_CTRL_TNR_PRE_DIS);
}

void c4_isp_febe_allscan_start(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_INTF_MASK,
				ISP_TOP_FRM_END_MASK_INTF_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_3A_MASK,
				ISP_TOP_FRM_END_MASK_3A_DIS);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_RST);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_EN);

	/* Based on ram_share_mode == 4 or 3*/
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_MASK,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_EN);
	c4_isp_base_update_bits(isp, ISP_YUV444TO420,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_MASK,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_0);
}

void c4_isp_febe_scantile_start(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_INTF_MASK,
				ISP_TOP_FRM_END_MASK_INTF_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_3A_MASK,
				ISP_TOP_FRM_END_MASK_3A_DIS);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_RST);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_EN);

	/* Based on ram_share_mode == 1 */
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_MASK,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_DIS);
	c4_isp_base_update_bits(isp, ISP_YUV444TO420,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_MASK,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_6);
}

void c4_isp_febe_alltile_start(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_INTF_MASK,
				ISP_TOP_FRM_END_MASK_INTF_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_3A_MASK,
				ISP_TOP_FRM_END_MASK_3A_DIS);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_RST);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_EN);

	/* Based on ram_share_mode == 1 */
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_MASK,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_DIS);
	c4_isp_base_update_bits(isp, ISP_YUV444TO420,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_MASK,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_6);
}

void c4_isp_febe_offpost_start(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_INTF_MASK,
				ISP_TOP_FRM_END_MASK_INTF_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_FRM_END_MASK,
				ISP_TOP_FRM_END_MASK_3A_MASK,
				ISP_TOP_FRM_END_MASK_3A_DIS);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_RST);

	c4_isp_base_write(isp, ISP_INTF_CTRL1, ISP_INTF_CTRL1_DMAWR_FRM_EN);

	/* Based on ram_share_mode == 4 or 3*/
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_MASK,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_DIS);
	c4_isp_base_update_bits(isp, ISP_YUV444TO420,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_MASK,
				ISP_YUV444TO420_PST_YUV422TO420_MODE_6);
}

void c4_isp_febe_stop(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_TOP_IRQ_EN,
				ISP_TOP_IRQ_EN_FRM_END_MASK,
				ISP_TOP_IRQ_EN_FRM_END_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_IRQ_EN,
				ISP_TOP_IRQ_EN_FRM_RST_MASK,
				ISP_TOP_IRQ_EN_FRM_RST_DIS);
}

u32 c4_isp_febe_irq_status(struct c4_isp_device *isp)
{
	u32 status = c4_isp_base_read(isp, ISP_TOP_RO_IRQ_STAT);

	c4_isp_base_write(isp, ISP_TOP_IRQ_CLR, status);

	return status;
}
