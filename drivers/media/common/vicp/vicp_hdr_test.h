/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef _VICP_HDR_TEST_H_
#define _VICP_HDR_TEST_H_

struct aml_vicp_hdr_reg_s {
	int reg_highlight_en;
	int reg_probe_post;
	int reg_probe_sel;

	int ro_hl_color;
	int reg_probe_pos_x;
	int reg_probe_pos_y;
	int ro_probe_color0;
	int ro_probe_color1;

	int reg_in_shift;
	int reg_in_fmt;
	int reg_eo_enable;
	int reg_oe_enable;
	int reg_ogain_enable;
	int reg_cgain_enable;
	s64 reg_eo_lut[143];
	s64 reg_oe_lut[149];
	s64 reg_ogain_lut[149];
	s64 reg_ogain_lut1[149];
	s64 reg_cgain_lut[65];

	int reg_mtrxi_en;
	int reg_mtrxi_offst_inp[3];
	int reg_mtrxi_coef[5][3];
	int reg_mtrxi_rs;
	int reg_mtrxi_clmod;
	int reg_mtrxi_offst_oup[3];

	int reg_gmut_mode;
	int reg_ergb_sel_mode;
	int reg_gmut_coef[3][3];
	int reg_gmut_shift;

	int reg_mtrxo_en;
	int reg_mtrxo_offst_inp[3];
	int reg_mtrxo_coef[5][3];
	int reg_mtrxo_rs;
	int reg_mtrxo_clmod;
	int reg_mtrxo_offst_oup[3];

	int reg_adpscl_mode;
	int reg_adpscl1_mode;
	int reg_adpscl1_sft;
	int reg_ogain_blend_mode;
	int reg_adpscl_bypass[3];
	int reg_adpscl_alpha[3];
	int reg_adpscl_shift[3];
	int reg_adpscl_beta_s[3];
	s64 reg_adpscl_beta[3];
	int reg_adpscl_ys_coef[3];
	int reg_adpscl_ys_coef1[3];
	int reg_adpscl_shift0;
	int reg_adpscl_shift1;
	int reg_adpscl_clip_en;
	s64 reg_adpscl_max;
	int reg_ogain_blend;
	int reg_maxrgb_sel;
	int reg_maxrgb_rshift;
	int reg_piecewise_mode;
	int reg_hist_win_mode;
	int reg_maxRGB_rshift;
	int reg_maxRGB_sel;
	int reg_hist_proc_x_st;
	int reg_hist_proc_x_ed;
	int reg_hist_proc_y_st;
	int reg_hist_proc_y_ed;

	int reg_proc_x_st;
	int reg_proc_x_ed;
	int reg_proc_y_st;
	int reg_proc_y_ed;

	int reg_c_gain_mode;
	int reg_c_gain_lim_coef[3];
	int reg_c_gain_lim_maxrgb;
	int reg_c_gain_lim_m[3];
	int reg_out_rgb;
	s64 ro_tm_hist[128];

//HW related registers
	int reg_mtrxi_comp_thrd;
	int reg_mtrxo_comp_thrd;
	int reg_cgain_oft[3];
	int reg_sel_opt;
	int reg_adpscl_sel_opt;
	int reg_adpscl_shift2[3];
	int reg_new_mode;
	int reg_matrixi_en_ctrl;
	int reg_matrixo_en_ctrl;
	int reg_vcbus_rd_idx;
	int reg_gclk_ctrl0;
	int reg_din_swap;
	int reg_only_mat;
	int reg_hdr2_top_en;
	int reg_proc_win_gmut_en;
	int reg_proc_win_adps_en;
	int reg_proc_win_cgain_en;
	int reg_hdr_demo_mode;
	int reg_hdr2_gm_comp_en;
	int reg_hdr_comp_ofst_r;
	int reg_hdr_comp_ofst_g;
	int reg_hdr_comp_ofst_b;
	int reg_hdr_comp_min_r;
	int reg_hdr_comp_min_g;
	int reg_hdr_comp_min_b;
	int reg_hdr_comp_rat_r;
	int reg_hdr_comp_rat_g;
	int reg_hdr_comp_rat_b;
	int reg_hdr_demo_winx_st;
	int reg_hdr_demo_winx_ed;
	int reg_hdr_demo_winy_st;
	int reg_hdr_demo_winy_ed;
	int reg_omax_sync_gain_sft;
	int reg_omax_sync_gain;
	int reg_cgain_pos;
	int reg_ogain_inser;
	int reg_rgb_gm_mode;
	int reg_rgb_gm_en;
	int reg_bypass_ootf2_gain;
};

/**
 * @brief  vid_cmpr_hdr2  vicp hdr set
 *
 * @param[in]  int is_hdr_10bit: 1 10bit 0 other
 * @param[in]  hdr2_top_en: hdr enable 1:open hdr, 0:close
 * @param[in]  hdr2_only_mat:1: hdr only used as matrix
 * @param[in]  hdr2_fmt_cfg:0: sdr to hdr 1: hdr to sdr, 2: ?, 3: hlg+
 * @param[in]  in_fmt: 1:yuv in   0:rgb in
 * @param[in]  rgb_out_en: 1:rgb out  0:yuv out
 *
 * @return     void
 */
void vid_cmpr_hdr2(int hdr2_top_en, int is_hdr_10bit, int hdr2_only_mat, int hdr2_fmt_cfg,
	int in_fmt, int rgb_out_en);
#endif
