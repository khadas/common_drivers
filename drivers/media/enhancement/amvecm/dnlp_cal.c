// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#include <linux/string.h>
#include <linux/spinlock.h>
#include <linux/module.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/amlogic/media/utils/amstream.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/amvecm/ve.h>
#include "dnlp_cal.h"
#include "amve.h"
#include "arch/vpp_regs.h"
#include <linux/amlogic/media/amvecm/ve.h>
#include <linux/amlogic/media/amvecm/amvecm.h>
#include "ai_pq/ai_pq.h"
#include "reg_helper.h"
#include "amve_v2.h"

bool ve_en;
bool ve_en_pre;
unsigned int ve_dnlp_rt;
ulong ve_dnlp_lpf[64], ve_dnlp_reg[16];
ulong ve_dnlp_reg_v2[32];
ulong ve_dnlp_reg_def[16] = {
	0x0b070400,	0x1915120e,	0x2723201c,	0x35312e2a,
	0x47423d38,	0x5b56514c,	0x6f6a6560,	0x837e7974,
	0x97928d88,	0xaba6a19c,	0xbfbab5b0,	0xcfccc9c4,
	0xdad7d5d2,	0xe6e3e0dd,	0xf2efece9,	0xfdfaf7f4
};

unsigned int dnlp_dbg_final_curve[64];
unsigned int dnlp_dbg_mode;//0: auto, 1: ve_dnlp_final_curve
unsigned int dnlp_dbg_flag;
int dnlp_rd_param;
char dnlp_rd_curve[400];

int hist_sel = 1; /*1->vpp , 0->vdin*/
bool dnlp_insmod_ok; /*0:fail, 1:ok*/
unsigned int dnlp_dbg_print; /*1->vpp , 0->vdin*/

struct dnlp_alg_input_param_s *dnlp_alg_input;
struct dnlp_alg_output_param_s *dnlp_alg_output;
struct dnlp_dbg_ro_param_s *dnlp_dbg_ro_param;
struct dnlp_dbg_rw_param_s *dnlp_dbg_rw_param;
struct dnlp_dbg_print_s *dnlp_dbg_printk;
struct param_for_dnlp_s *dnlp_alg_param;
struct ble_whe_param_s *ble_whe_param;
struct aml_dnlp_drv_param_s dnlp_drv_param;
struct ve_dnlp_curve_param_s dnlp_curve_param_load;
struct ve_ble_whe_param_s ble_whe_param_load;
struct dnlp_parse_cmd_s *dnlp_parse_cmd;

struct aml_dnlp_drv_param_s *dnlp_drv_param_get(void)
{
	return &dnlp_drv_param;
};
EXPORT_SYMBOL(dnlp_drv_param_get);

void ble_whe_param_init(void)
{
	ble_whe_param_load.blk_adj_en = ble_whe_param->blk_adj_en;
	ble_whe_param_load.blk_end = ble_whe_param->blk_end;
	ble_whe_param_load.blk_slp = ble_whe_param->blk_slp;
	ble_whe_param_load.brt_adj_en = ble_whe_param->brt_adj_en;
	ble_whe_param_load.brt_start = ble_whe_param->brt_start;
	ble_whe_param_load.brt_slp = ble_whe_param->brt_slp;
}

void dnlp_alg_param_init(void)
{
	if (!dnlp_drv_param.dnlp_alg_param || !dnlp_drv_param.input_param ||
		!dnlp_drv_param.output_param || !dnlp_drv_param.ro_param ||
		!dnlp_drv_param.rw_param || !dnlp_drv_param.ble_whe_param ||
		!dnlp_drv_param.dbg_alg_print || !dnlp_drv_param.dnlp3_param_refrsh ||
		!dnlp_drv_param.dnlp_algorithm_main) {
		if (dnlp_dbg_print & 0x3)
			pr_info("%s: alg is NULL and return.\n",
				__func__);
		return;
	}
	if (dnlp_insmod_ok)
		return;

	dnlp_alg_input = dnlp_drv_param.input_param;
	dnlp_alg_output = dnlp_drv_param.output_param;
	dnlp_dbg_ro_param = dnlp_drv_param.ro_param;
	dnlp_dbg_rw_param = dnlp_drv_param.rw_param;
	dnlp_dbg_printk = dnlp_drv_param.dbg_alg_print;
	dnlp_alg_param = dnlp_drv_param.dnlp_alg_param;
	ble_whe_param = dnlp_drv_param.ble_whe_param;

	dnlp_alg_param->dnlp_alg_enable = 0;
	dnlp_alg_param->dnlp_respond = 0;
	dnlp_alg_param->dnlp_sel = 2;
	dnlp_alg_param->dnlp_respond_flag = 0;
	dnlp_alg_param->dnlp_smhist_ck = 0;
	dnlp_alg_param->dnlp_mvreflsh = 6;
	dnlp_alg_param->dnlp_pavg_btsft = 5;
	dnlp_alg_param->dnlp_dbg_i2r = 255;
	dnlp_alg_param->dnlp_cuvbld_min = 3;
	dnlp_alg_param->dnlp_cuvbld_max = 17;
	dnlp_alg_param->dnlp_schg_sft = 1;
	dnlp_alg_param->dnlp_bbd_ratio_low = 16;
	dnlp_alg_param->dnlp_bbd_ratio_hig = 128;
	dnlp_alg_param->dnlp_limit_rng = 1;
	dnlp_alg_param->dnlp_range_det = 0;
	dnlp_alg_param->dnlp_blk_cctr = 8;
	dnlp_alg_param->dnlp_brgt_ctrl = 48;
	dnlp_alg_param->dnlp_brgt_range = 16;
	dnlp_alg_param->dnlp_brght_add = 32;
	dnlp_alg_param->dnlp_brght_max = 0;
	dnlp_alg_param->dnlp_dbg_adjavg = 0;
	dnlp_alg_param->dnlp_auto_rng = 0;
	dnlp_alg_param->dnlp_lowrange = 18;
	dnlp_alg_param->dnlp_hghrange = 18;
	dnlp_alg_param->dnlp_satur_rat = 30;
	dnlp_alg_param->dnlp_satur_max = 0;
	dnlp_alg_param->dnlp_set_saturtn = 0;
	dnlp_alg_param->dnlp_sbgnbnd = 4;
	dnlp_alg_param->dnlp_sendbnd = 4;
	dnlp_alg_param->dnlp_clashbgn = 4;
	dnlp_alg_param->dnlp_clashend = 59;
	dnlp_alg_param->dnlp_var_th = 16;
	dnlp_alg_param->dnlp_clahe_gain_neg = 120;
	dnlp_alg_param->dnlp_clahe_gain_pos = 24;
	dnlp_alg_param->dnlp_clahe_gain_delta = 32;
	dnlp_alg_param->dnlp_mtdbld_rate = 40;
	dnlp_alg_param->dnlp_adpmtd_lbnd = 19;
	dnlp_alg_param->dnlp_adpmtd_hbnd = 20;
	dnlp_alg_param->dnlp_blkext_ofst = 2;
	dnlp_alg_param->dnlp_whtext_ofst = 1;
	dnlp_alg_param->dnlp_blkext_rate = 32;
	dnlp_alg_param->dnlp_whtext_rate = 16;
	dnlp_alg_param->dnlp_bwext_div4x_min = 16;
	dnlp_alg_param->dnlp_irgnbgn = 0;
	dnlp_alg_param->dnlp_irgnend = 64;
	dnlp_alg_param->dnlp_dbg_map = 0;
	dnlp_alg_param->dnlp_final_gain = 8;
	dnlp_alg_param->dnlp_cliprate_v3 = 36;
	dnlp_alg_param->dnlp_cliprate_min = 19;
	dnlp_alg_param->dnlp_adpcrat_lbnd = 10;
	dnlp_alg_param->dnlp_adpcrat_hbnd = 20;
	dnlp_alg_param->dnlp_scurv_low_th = 32;
	dnlp_alg_param->dnlp_scurv_mid1_th = 48;
	dnlp_alg_param->dnlp_scurv_mid2_th = 112;
	dnlp_alg_param->dnlp_scurv_hgh1_th = 176;
	dnlp_alg_param->dnlp_scurv_hgh2_th = 240;
	dnlp_alg_param->dnlp_mtdrate_adp_en = 1;
	dnlp_alg_param->dnlp_clahe_method = 1;
	dnlp_alg_param->dnlp_ble_en = 1;
	dnlp_alg_param->dnlp_norm = 10;
	dnlp_alg_param->dnlp_scn_chg_th = 48;
	dnlp_alg_param->dnlp_step_th = 1;
	dnlp_alg_param->dnlp_iir_step_mux = 1;
	dnlp_alg_param->dnlp_single_bin_bw = 2;
	dnlp_alg_param->dnlp_single_bin_method = 1;
	dnlp_alg_param->dnlp_reg_max_slop_1st = 614;
	dnlp_alg_param->dnlp_reg_max_slop_mid = 400;
	dnlp_alg_param->dnlp_reg_max_slop_fin = 614;
	dnlp_alg_param->dnlp_reg_min_slop_1st = 77;
	dnlp_alg_param->dnlp_reg_min_slop_mid = 144;
	dnlp_alg_param->dnlp_reg_min_slop_fin = 77;
	dnlp_alg_param->dnlp_reg_trend_wht_expand_mode = 2;
	dnlp_alg_param->dnlp_reg_trend_blk_expand_mode = 2;
	dnlp_alg_param->dnlp_ve_hist_cur_gain = 8;
	dnlp_alg_param->dnlp_ve_hist_cur_gain_precise = 8;
	dnlp_alg_param->dnlp_reg_mono_binrang_st = 7;
	dnlp_alg_param->dnlp_reg_mono_binrang_ed = 26;
	dnlp_alg_param->dnlp_c_hist_gain_base = 128;
	dnlp_alg_param->dnlp_s_hist_gain_base = 128;
	dnlp_alg_param->dnlp_mvreflsh_offset = 0;
	dnlp_alg_param->dnlp_luma_avg_th = 50;

	struct dnlp_parse_cmd_s temp_dnlp_parse_cmd[] = {
		{"alg_enable", &dnlp_alg_param->dnlp_alg_enable},
		{"respond", &dnlp_alg_param->dnlp_respond},
		{"sel", &dnlp_alg_param->dnlp_sel},
		{"respond_flag", &dnlp_alg_param->dnlp_respond_flag},
		{"smhist_ck", &dnlp_alg_param->dnlp_smhist_ck},
		{"mvreflsh", &dnlp_alg_param->dnlp_mvreflsh},
		{"pavg_btsft", &dnlp_alg_param->dnlp_pavg_btsft},
		{"dbg_i2r", &dnlp_alg_param->dnlp_dbg_i2r},
		{"cuvbld_min", &dnlp_alg_param->dnlp_cuvbld_min},
		{"cuvbld_max", &dnlp_alg_param->dnlp_cuvbld_max},
		{"schg_sft", &dnlp_alg_param->dnlp_schg_sft},
		{"bbd_ratio_low", &dnlp_alg_param->dnlp_bbd_ratio_low},
		{"bbd_ratio_hig", &dnlp_alg_param->dnlp_bbd_ratio_hig},
		{"limit_rng", &dnlp_alg_param->dnlp_limit_rng},
		{"range_det", &dnlp_alg_param->dnlp_range_det},
		{"blk_cctr", &dnlp_alg_param->dnlp_blk_cctr},
		{"brgt_ctrl", &dnlp_alg_param->dnlp_brgt_ctrl},
		{"brgt_range", &dnlp_alg_param->dnlp_brgt_range},
		{"brght_add", &dnlp_alg_param->dnlp_brght_add},
		{"brght_max", &dnlp_alg_param->dnlp_brght_max},
		{"dbg_adjavg", &dnlp_alg_param->dnlp_dbg_adjavg},
		{"auto_rng", &dnlp_alg_param->dnlp_auto_rng},
		{"lowrange", &dnlp_alg_param->dnlp_lowrange},
		{"hghrange", &dnlp_alg_param->dnlp_hghrange},
		{"satur_rat", &dnlp_alg_param->dnlp_satur_rat},
		{"satur_max", &dnlp_alg_param->dnlp_satur_max},
		{"set_saturtn", &dnlp_alg_param->dnlp_set_saturtn},
		{"sbgnbnd", &dnlp_alg_param->dnlp_sbgnbnd},
		{"sendbnd", &dnlp_alg_param->dnlp_sendbnd},
		{"clashbgn", &dnlp_alg_param->dnlp_clashbgn},
		{"clashend", &dnlp_alg_param->dnlp_clashend},
		{"var_th", &dnlp_alg_param->dnlp_var_th},
		{"clahe_gain_neg", &dnlp_alg_param->dnlp_clahe_gain_neg},
		{"clahe_gain_pos", &dnlp_alg_param->dnlp_clahe_gain_pos},
		{"clahe_gain_delta", &dnlp_alg_param->dnlp_clahe_gain_delta},
		{"mtdbld_rate", &dnlp_alg_param->dnlp_mtdbld_rate},
		{"adpmtd_lbnd", &dnlp_alg_param->dnlp_adpmtd_lbnd},
		{"adpmtd_hbnd", &dnlp_alg_param->dnlp_adpmtd_hbnd},
		{"blkext_ofst", &dnlp_alg_param->dnlp_blkext_ofst},
		{"whtext_ofst", &dnlp_alg_param->dnlp_whtext_ofst},
		{"blkext_rate", &dnlp_alg_param->dnlp_blkext_rate},
		{"whtext_rate", &dnlp_alg_param->dnlp_whtext_rate},
		{"bwext_div4x_min", &dnlp_alg_param->dnlp_bwext_div4x_min},
		{"irgnbgn", &dnlp_alg_param->dnlp_irgnbgn},
		{"irgnend", &dnlp_alg_param->dnlp_irgnend},
		{"dbg_map", &dnlp_alg_param->dnlp_dbg_map},
		{"final_gain", &dnlp_alg_param->dnlp_final_gain},
		{"cliprate_v3", &dnlp_alg_param->dnlp_cliprate_v3},
		{"cliprate_min", &dnlp_alg_param->dnlp_cliprate_min},
		{"adpcrat_lbnd", &dnlp_alg_param->dnlp_adpcrat_lbnd},
		{"adpcrat_hbnd", &dnlp_alg_param->dnlp_adpcrat_hbnd},
		{"scurv_low_th", &dnlp_alg_param->dnlp_scurv_low_th},
		{"scurv_mid1_th", &dnlp_alg_param->dnlp_scurv_mid1_th},
		{"scurv_mid2_th", &dnlp_alg_param->dnlp_scurv_mid2_th},
		{"scurv_hgh1_th", &dnlp_alg_param->dnlp_scurv_hgh1_th},
		{"scurv_hgh2_th", &dnlp_alg_param->dnlp_scurv_hgh2_th},
		{"mtdrate_adp_en", &dnlp_alg_param->dnlp_mtdrate_adp_en},
		{"clahe_method", &dnlp_alg_param->dnlp_clahe_method},
		{"ble_en", &dnlp_alg_param->dnlp_ble_en},
		{"norm", &dnlp_alg_param->dnlp_norm},
		{"scn_chg_th", &dnlp_alg_param->dnlp_scn_chg_th},
		{"step_th", &dnlp_alg_param->dnlp_step_th},
		{"iir_step_mux", &dnlp_alg_param->dnlp_iir_step_mux},
		{"single_bin_bw", &dnlp_alg_param->dnlp_single_bin_bw},
		{"single_bin_method", &dnlp_alg_param->dnlp_single_bin_method},
		{"reg_max_slop_1st", &dnlp_alg_param->dnlp_reg_max_slop_1st},
		{"reg_max_slop_mid", &dnlp_alg_param->dnlp_reg_max_slop_mid},
		{"reg_max_slop_fin", &dnlp_alg_param->dnlp_reg_max_slop_fin},
		{"reg_min_slop_1st", &dnlp_alg_param->dnlp_reg_min_slop_1st},
		{"reg_min_slop_mid", &dnlp_alg_param->dnlp_reg_min_slop_mid},
		{"reg_min_slop_fin", &dnlp_alg_param->dnlp_reg_min_slop_fin},
		{"reg_trend_wht_expand_mode",
			&dnlp_alg_param->dnlp_reg_trend_wht_expand_mode},
		{"reg_trend_blk_expand_mode",
			&dnlp_alg_param->dnlp_reg_trend_blk_expand_mode},
		{"ve_hist_cur_gain", &dnlp_alg_param->dnlp_ve_hist_cur_gain},
		{"ve_hist_cur_gain_precise",
			&dnlp_alg_param->dnlp_ve_hist_cur_gain_precise},
		{"reg_mono_binrang_st", &dnlp_alg_param->dnlp_reg_mono_binrang_st},
		{"reg_mono_binrang_ed", &dnlp_alg_param->dnlp_reg_mono_binrang_ed},
		{"c_hist_gain_base", &dnlp_alg_param->dnlp_c_hist_gain_base},
		{"s_hist_gain_base", &dnlp_alg_param->dnlp_s_hist_gain_base},
		{"mvreflsh_offset", &dnlp_alg_param->dnlp_mvreflsh_offset},
		{"luma_avg_th", &dnlp_alg_param->dnlp_luma_avg_th},
		{"", NULL}
	};

	dnlp_parse_cmd = kzalloc(sizeof(temp_dnlp_parse_cmd), GFP_ATOMIC);
	memcpy(dnlp_parse_cmd, temp_dnlp_parse_cmd, sizeof(temp_dnlp_parse_cmd));
	ble_whe_param_init();
	dnlp_insmod_ok = 1;
	dnlp_drv_param.dnlp_insmod_ok = &dnlp_insmod_ok;
}

static void ve_dnlp_add_cm(unsigned int value, int vpp_index)
{
	unsigned int reg_value;

	if (chip_type_id != chip_t3x) {
		VSYNC_WRITE_VPP_REG_VPP_SEL(VPP_CHROMA_ADDR_PORT, 0x207, vpp_index);
		reg_value =
			VSYNC_READ_VPP_REG_VPP_SEL(VPP_CHROMA_DATA_PORT, vpp_index);
		reg_value = (reg_value & 0xf000ffff) | (value << 16);
		VSYNC_WRITE_VPP_REG_VPP_SEL(VPP_CHROMA_ADDR_PORT, 0x207, vpp_index);
		VSYNC_WRITE_VPP_REG_VPP_SEL(VPP_CHROMA_DATA_PORT,
			reg_value, vpp_index);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	} else {
		ve_dnlp_sat_set(value, vpp_index);
#endif
	}
}

/*in: vf (hist), h_sel
 *out: hstSum,pre_0_gamma, *osamebin_num
 *return: hstSum
 */
static int load_histogram(int *osamebin_num, struct vframe_s *vf,
			  int h_sel, unsigned int ntstcnt, struct vpp_hist_param_s *vp)
{
	struct vframe_prop_s *p = &vf->prop;
	int samebin_num = 0;   /* counter number of bins same to last frame */
	int hstSum, diff, i, j; /* sum of pixels in histogram */

	hstSum = 0;
	for (i = 0; i < 64; i++) {
		/* histogram stored for one frame delay */
		dnlp_alg_input->pre_1_gamma[i] = dnlp_alg_input->pre_0_gamma[i];
		if (h_sel)
			dnlp_alg_input->pre_0_gamma[i] =
				(unsigned int)vp->vpp_gamma[i];
		else
			dnlp_alg_input->pre_0_gamma[i] = (unsigned int)p->hist.gamma[i];

		/* counter the same histogram */
		if (dnlp_alg_input->pre_1_gamma[i] == dnlp_alg_input->pre_0_gamma[i])
			samebin_num++;
		else if (dnlp_alg_input->pre_1_gamma[i] > dnlp_alg_input->pre_0_gamma[i])
			diff = (dnlp_alg_input->pre_1_gamma[i] - dnlp_alg_input->pre_0_gamma[i]);
		else
			diff = (dnlp_alg_input->pre_0_gamma[i] - dnlp_alg_input->pre_1_gamma[i]);

		hstSum += dnlp_alg_input->pre_0_gamma[i];
	}

	if (dnlp_dbg_print & 0x1)
		pr_info("\nRflsh%03d: %02d same bins hstSum(%d)\n",
			ntstcnt, samebin_num, hstSum);

	/* output, same hist bin nums of this frame */
	*osamebin_num = samebin_num;

	if (dnlp_dbg_print & 0x1) {
		pr_info("\n ==ntstcnt= %d====\n\n", ntstcnt);
			pr_info("\n#### %s()-1: [\n", __func__);
			for (j = 0; j < 4; j++) {
				i = j * 16;
				pr_info("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,\n",
					dnlp_alg_input->pre_0_gamma[i],
					dnlp_alg_input->pre_0_gamma[i + 1],
					dnlp_alg_input->pre_0_gamma[i + 2],
					dnlp_alg_input->pre_0_gamma[i + 3],
					dnlp_alg_input->pre_0_gamma[i + 4],
					dnlp_alg_input->pre_0_gamma[i + 5],
					dnlp_alg_input->pre_0_gamma[i + 6],
					dnlp_alg_input->pre_0_gamma[i + 7],
					dnlp_alg_input->pre_0_gamma[i + 8],
					dnlp_alg_input->pre_0_gamma[i + 9],
					dnlp_alg_input->pre_0_gamma[i + 10],
					dnlp_alg_input->pre_0_gamma[i + 11],
					dnlp_alg_input->pre_0_gamma[i + 12],
					dnlp_alg_input->pre_0_gamma[i + 13],
					dnlp_alg_input->pre_0_gamma[i + 14],
					dnlp_alg_input->pre_0_gamma[i + 15]);
			}
			pr_info("  ]\n");
		pr_info("### ===== hstSum = %d ======\n", hstSum);
		pr_info("### ve_dnlp_luma_sum(raw) = %d\n",
			*dnlp_alg_input->ve_dnlp_luma_sum);
	}

	return hstSum;
}

/* dnlp saturation compensations */
/* input: ve_dnlp_tgt[]; */
/* output: ve_dnlp_add_cm(nTmp + 512), and delta saturation; */
int dnlp_sat_compensation(int vpp_index)
{
	int nt0, nt1, ntmp0, ntmp, i;
	unsigned int pre_stur = 0;
	nt0 = 0;
	nt1 = 0;
	for (i = 1; i < 64; i++) {
		if (dnlp_alg_output->ve_dnlp_tgt[i] > 4 * i) {
			nt0 += (dnlp_alg_output->ve_dnlp_tgt[i] - 4 * i) * (65 - i);
			nt1 += (65 - i);
		}
	}
	ntmp0 = nt0 * dnlp_alg_param->dnlp_satur_rat + (nt1 >> 1);
	ntmp0 = ntmp0 / (nt1 + 1);
	ntmp0 = ((ntmp0 + 4) >> 3);

	ntmp =	(dnlp_alg_param->dnlp_satur_max << 3);
	if (ntmp0 < ntmp)
		ntmp = ntmp0;

	if (((dnlp_dbg_print) & 0x2))
		pr_info("#sat_comp: pre(%3d) => %5d / %3d => %3d cur(%3d)\n",
			pre_stur, nt0, nt1, ntmp0, ntmp);

	if (dnlp_alg_param->dnlp_set_saturtn == 0) {
		if (ntmp != pre_stur) {
			ve_dnlp_add_cm(ntmp + 512, vpp_index);
			pre_stur = ntmp;
		}
	} else {
		if (pre_stur != dnlp_alg_param->dnlp_set_saturtn) {
			if (dnlp_alg_param->dnlp_set_saturtn < 512)
				ve_dnlp_add_cm(dnlp_alg_param->dnlp_set_saturtn +
					512, vpp_index);
			else
				ve_dnlp_add_cm(dnlp_alg_param->dnlp_set_saturtn,
					vpp_index);
			pre_stur = dnlp_alg_param->dnlp_set_saturtn;
		}
	}

	return	ntmp;
}

int ve_dnlp_calculate_tgtx(struct vframe_s *vf, int vpp_index, struct vpp_hist_param_s *vp)
{
	struct vframe_prop_s *p = NULL;

	/*---- some intermediate variables ----*/
	unsigned int raw_hst_sum;
	int smbin_num;

	if (!vf || !dnlp_alg_param || !dnlp_alg_input)
		return 0;

	p = &vf->prop;

	if (dnlp_insmod_ok == 0)
		return 0;

	/* calc iir-coef params */
	if (dnlp_alg_param->dnlp_mvreflsh < 1)
		dnlp_alg_param->dnlp_mvreflsh = 1;
	*dnlp_alg_input->rbase = (1 << dnlp_alg_param->dnlp_mvreflsh);

	/* parameters refresh */
	dnlp_drv_param.dnlp3_param_refrsh();

	if (hist_sel)
		*dnlp_alg_input->ve_dnlp_luma_sum = vp->vpp_luma_sum;
	else
		*dnlp_alg_input->ve_dnlp_luma_sum = p->hist.luma_sum;

	/* counter the calling function  */
	(*dnlp_alg_input->ntstcnt)++;
	if (*dnlp_alg_input->ntstcnt > 16384)
		*dnlp_alg_input->ntstcnt = 0;

	/*--------------------------------------------------------*/

	/*STEP A: load histogram and
	 *do histogram pre-processing and detections
	 */
	/*step 0.00 load the histogram*/
	raw_hst_sum = load_histogram(&smbin_num, vf, hist_sel, *dnlp_alg_input->ntstcnt, vp);

	/*step 0.01 all the same histogram as last frame, freeze DNLP */
	if ((smbin_num == 64 &&
		dnlp_alg_param->dnlp_smhist_ck &&
		!dnlp_alg_param->dnlp_respond_flag) ||
		raw_hst_sum == 0) {
		if (dnlp_dbg_print & 0x2)
			pr_info("WARNING: invalid hist @ step 0.10\n");
		return 1;
	}
	dnlp_drv_param.dnlp_algorithm_main(raw_hst_sum);
	dnlp_sat_compensation(vpp_index);

	return 1;
}

 /* lpf[0] is always 0 & no need calculation */
void ve_dnlp_calculate_lpf(void)
{
	ulong i = 0;

	if (dnlp_insmod_ok == 0)
		return;

	if (dnlp_dbg_mode) {
		for (i = 0; i < 64; i++)
			ve_dnlp_lpf[i] = ve_dnlp_lpf[i] -
			(ve_dnlp_lpf[i] >> ve_dnlp_rt) + dnlp_dbg_final_curve[i];
	} else {
		for (i = 0; i < 64; i++) {
			ve_dnlp_lpf[i] = ve_dnlp_lpf[i] -
			(ve_dnlp_lpf[i] >> ve_dnlp_rt) + dnlp_alg_output->ve_dnlp_tgt[i];
			dnlp_dbg_final_curve[i] = dnlp_alg_output->ve_dnlp_tgt[i];
		}
	}
}

void ve_dnlp_calculate_reg(void)
{
	ulong i = 0, j = 0, cur = 0, data = 0,
			offset = ve_dnlp_rt ? (1 << (ve_dnlp_rt - 1)) : 0;

	if (dnlp_insmod_ok == 0)
		return;

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
		for (i = 0; i < 32; i++) {
			ve_dnlp_reg_v2[i] = 0;
			cur = i << 1;

			data = ve_dnlp_lpf[cur] << 2;
			if (data > 1023)
				data = 1023;
			ve_dnlp_reg_v2[i] |= data;

			data = ve_dnlp_lpf[cur + 1] << 2;
			if (data > 1023)
				data = 1023;
			if (chip_type_id == chip_s7d ||
				chip_type_id == chip_s6 ||
				chip_type_id == chip_t6d ||
				chip_type_id == chip_t6w ||
				chip_type_id == chip_t6x ||
				chip_type_id == chip_a9) {
				ve_dnlp_reg_v2[i] |= data << 12;
			} else {
				ve_dnlp_reg_v2[i] |= data << 16;
			}
		}
	} else {
		for (i = 0; i < 16; i++) {
			ve_dnlp_reg[i] = 0;
			cur = i << 2;
			for (j = 0; j < 4; j++) {
				data = (ve_dnlp_lpf[cur + j] + offset) >>
					ve_dnlp_rt;
				if (data > 255)
					data = 255;
				ve_dnlp_reg[i] |= data << (j << 3);
			}
		}
	}
}

void ai_dnlp_param_update(int value)
{
	if (dnlp_insmod_ok == 0)
		return;
	dnlp_alg_param->dnlp_final_gain = value;

}

void ve_set_v3_dnlp(struct ve_dnlp_curve_param_s *p)
{
	/* get command parameters */
	/* general settings */
	if (dnlp_insmod_ok == 0) {
		ve_new_dnlp_param_update();
		return;
	}
	/*load static curve*/
	memcpy(dnlp_dbg_rw_param->dnlp_scurv_low, p->ve_dnlp_scurv_low,
	       sizeof(int) * DNLP_SCURV_LEN);
	memcpy(dnlp_dbg_rw_param->dnlp_scurv_mid1, p->ve_dnlp_scurv_mid1,
	       sizeof(int) * DNLP_SCURV_LEN);
	memcpy(dnlp_dbg_rw_param->dnlp_scurv_mid2, p->ve_dnlp_scurv_mid2,
	       sizeof(int) * DNLP_SCURV_LEN);
	memcpy(dnlp_dbg_rw_param->dnlp_scurv_hgh1, p->ve_dnlp_scurv_hgh1,
	       sizeof(int) * DNLP_SCURV_LEN);
	memcpy(dnlp_dbg_rw_param->dnlp_scurv_hgh2, p->ve_dnlp_scurv_hgh2,
	       sizeof(int) * DNLP_SCURV_LEN);
	/*load gain var*/
	memcpy(dnlp_dbg_rw_param->gain_var_lut49, p->ve_gain_var_lut49,
	       sizeof(int) * GAIN_VAR_LUT_LEN);
	/*load wext gain*/
	memcpy(dnlp_dbg_rw_param->wext_gain, p->ve_wext_gain,
	       sizeof(int) * WEXT_GAIN_LEN);
	/*load new c curve lut for vlsi-kite.li*/
	memcpy(dnlp_dbg_rw_param->adp_thrd, p->ve_adp_thrd,
	       sizeof(int) * ADP_THRD_LEN);
	memcpy(dnlp_dbg_rw_param->reg_blk_boost_12, p->ve_reg_blk_boost_12,
	       sizeof(int) * REG_BLK_BOOST_LEN);
	memcpy(dnlp_dbg_rw_param->reg_adp_ofset_20, p->ve_reg_adp_ofset_20,
	       sizeof(int) * REG_ADP_OFSET_LEN);
	memcpy(dnlp_dbg_rw_param->reg_mono_protect, p->ve_reg_mono_protect,
	       sizeof(int) * REG_MONO_PROT_LEN);
	memcpy(dnlp_dbg_rw_param->reg_trend_wht_expand_lut8, p->ve_reg_trend_wht_expand_lut8,
	       sizeof(int) * TREND_WHT_EXP_LUT_LEN);
	memcpy(dnlp_dbg_rw_param->c_hist_gain, p->ve_c_hist_gain,
	       sizeof(int) * C_HIST_GAIN_LEN);
	memcpy(dnlp_dbg_rw_param->s_hist_gain, p->ve_s_hist_gain,
	       sizeof(int) * S_HIST_GAIN_LEN);

	if (ve_en != p->param[ve_dnlp_enable] ||
	    dnlp_sel != p->param[ve_dnlp_sel] ||
		dnlp_alg_param->dnlp_lowrange !=
			p->param[ve_dnlp_lowrange] ||
		dnlp_alg_param->dnlp_hghrange !=
			p->param[ve_dnlp_hghrange] ||
		dnlp_alg_param->dnlp_auto_rng !=
			p->param[ve_dnlp_auto_rng] ||
		dnlp_alg_param->dnlp_cuvbld_min !=
			p->param[ve_dnlp_cuvbld_min] ||
		dnlp_alg_param->dnlp_cuvbld_max !=
			p->param[ve_dnlp_cuvbld_max] ||
		dnlp_alg_param->dnlp_bbd_ratio_low !=
			p->param[ve_dnlp_bbd_ratio_low] ||
		dnlp_alg_param->dnlp_bbd_ratio_hig !=
			p->param[ve_dnlp_bbd_ratio_hig] ||
		dnlp_alg_param->dnlp_mvreflsh !=
			p->param[ve_dnlp_mvreflsh] ||
		dnlp_alg_param->dnlp_smhist_ck !=
			p->param[ve_dnlp_smhist_ck] ||
		dnlp_alg_param->dnlp_final_gain !=
			p->param[ve_dnlp_final_gain] ||
		dnlp_alg_param->dnlp_clahe_gain_neg !=
			p->param[ve_dnlp_clahe_gain_neg] ||
		dnlp_alg_param->dnlp_clahe_gain_pos !=
			p->param[ve_dnlp_clahe_gain_pos] ||
		dnlp_alg_param->dnlp_mtdbld_rate !=
			p->param[ve_dnlp_mtdbld_rate] ||
		dnlp_alg_param->dnlp_adpmtd_lbnd !=
			p->param[ve_dnlp_adpmtd_lbnd] ||
		dnlp_alg_param->dnlp_adpmtd_hbnd !=
			p->param[ve_dnlp_adpmtd_hbnd] ||
		dnlp_alg_param->dnlp_sbgnbnd !=
			p->param[ve_dnlp_sbgnbnd] ||
		dnlp_alg_param->dnlp_sendbnd !=
			p->param[ve_dnlp_sendbnd] ||
		dnlp_alg_param->dnlp_cliprate_v3 !=
			p->param[ve_dnlp_cliprate_v3] ||
		dnlp_alg_param->dnlp_cliprate_min !=
			p->param[ve_dnlp_cliprate_min] ||
		dnlp_alg_param->dnlp_adpcrat_lbnd !=
			p->param[ve_dnlp_adpcrat_lbnd] ||
		dnlp_alg_param->dnlp_adpcrat_hbnd !=
			p->param[ve_dnlp_adpcrat_hbnd] ||
		dnlp_alg_param->dnlp_clashbgn !=
			p->param[ve_dnlp_clashbgn] ||
		dnlp_alg_param->dnlp_clashend !=
			p->param[ve_dnlp_clashend] ||
		dnlp_alg_param->dnlp_blkext_rate !=
			p->param[ve_dnlp_blkext_rate] ||
		dnlp_alg_param->dnlp_whtext_rate !=
			p->param[ve_dnlp_whtext_rate] ||
		dnlp_alg_param->dnlp_blkext_ofst !=
			p->param[ve_dnlp_blkext_ofst] ||
		dnlp_alg_param->dnlp_whtext_ofst !=
			p->param[ve_dnlp_whtext_ofst] ||
		dnlp_alg_param->dnlp_bwext_div4x_min !=
			p->param[ve_dnlp_bwext_div4x_min] ||
		dnlp_alg_param->dnlp_irgnbgn !=
			p->param[ve_dnlp_irgnbgn] ||
		dnlp_alg_param->dnlp_irgnend !=
			p->param[ve_dnlp_irgnend] ||
		dnlp_alg_param->dnlp_blk_cctr !=
			p->param[ve_dnlp_blk_cctr] ||
		dnlp_alg_param->dnlp_brgt_ctrl !=
			p->param[ve_dnlp_brgt_ctrl] ||
		dnlp_alg_param->dnlp_brgt_range !=
			p->param[ve_dnlp_brgt_range] ||
		dnlp_alg_param->dnlp_brght_add !=
			p->param[ve_dnlp_brght_add] ||
		dnlp_alg_param->dnlp_brght_max !=
			p->param[ve_dnlp_brght_max] ||
		dnlp_alg_param->dnlp_satur_rat !=
			p->param[ve_dnlp_satur_rat] ||
		dnlp_alg_param->dnlp_satur_max !=
			p->param[ve_dnlp_satur_max] ||
		dnlp_alg_param->dnlp_scurv_low_th !=
			p->param[ve_dnlp_scurv_low_th] ||
		dnlp_alg_param->dnlp_scurv_mid1_th !=
			p->param[ve_dnlp_scurv_mid1_th] ||
		dnlp_alg_param->dnlp_scurv_mid2_th !=
			p->param[ve_dnlp_scurv_mid2_th] ||
		dnlp_alg_param->dnlp_scurv_hgh1_th !=
			p->param[ve_dnlp_scurv_hgh1_th] ||
		dnlp_alg_param->dnlp_scurv_hgh2_th !=
			p->param[ve_dnlp_scurv_hgh2_th] ||
		dnlp_alg_param->dnlp_mtdrate_adp_en !=
			p->param[ve_dnlp_mtdrate_adp_en] ||
		dnlp_alg_param->dnlp_clahe_method !=
			p->param[ve_dnlp_clahe_method] ||
		dnlp_alg_param->dnlp_ble_en !=
			p->param[ve_dnlp_ble_en] ||
		dnlp_alg_param->dnlp_norm !=
			p->param[ve_dnlp_norm] ||
		dnlp_alg_param->dnlp_scn_chg_th !=
			p->param[ve_dnlp_scn_chg_th] ||
		dnlp_alg_param->dnlp_iir_step_mux !=
			p->param[ve_dnlp_iir_step_mux] ||
		dnlp_alg_param->dnlp_single_bin_bw !=
			p->param[ve_dnlp_single_bin_bw] ||
		dnlp_alg_param->dnlp_single_bin_method !=
			p->param[ve_dnlp_single_bin_method] ||
		dnlp_alg_param->dnlp_reg_max_slop_1st !=
			p->param[ve_dnlp_reg_max_slop_1st] ||
		dnlp_alg_param->dnlp_reg_max_slop_mid !=
			p->param[ve_dnlp_reg_max_slop_mid] ||
		dnlp_alg_param->dnlp_reg_max_slop_fin !=
			p->param[ve_dnlp_reg_max_slop_fin] ||
		dnlp_alg_param->dnlp_reg_min_slop_1st !=
			p->param[ve_dnlp_reg_min_slop_1st] ||
		dnlp_alg_param->dnlp_reg_min_slop_mid !=
			p->param[ve_dnlp_reg_min_slop_mid] ||
		dnlp_alg_param->dnlp_reg_min_slop_fin !=
			p->param[ve_dnlp_reg_min_slop_fin] ||
		dnlp_alg_param->dnlp_reg_trend_wht_expand_mode !=
			p->param[ve_dnlp_reg_trend_wht_expand_mode] ||
		dnlp_alg_param->dnlp_reg_trend_blk_expand_mode !=
			p->param[ve_dnlp_reg_trend_blk_expand_mode] ||
		dnlp_alg_param->dnlp_ve_hist_cur_gain !=
			p->param[ve_dnlp_ve_hist_cur_gain] ||
		dnlp_alg_param->dnlp_ve_hist_cur_gain_precise !=
			p->param[ve_dnlp_ve_hist_cur_gain_precise] ||
		dnlp_alg_param->dnlp_reg_mono_binrang_st !=
			p->param[ve_dnlp_reg_mono_binrang_st] ||
		dnlp_alg_param->dnlp_reg_mono_binrang_ed !=
			p->param[ve_dnlp_reg_mono_binrang_ed] ||
		dnlp_alg_param->dnlp_c_hist_gain_base !=
			p->param[ve_dnlp_c_hist_gain_base] ||
		dnlp_alg_param->dnlp_s_hist_gain_base !=
			p->param[ve_dnlp_s_hist_gain_base] ||
		dnlp_alg_param->dnlp_mvreflsh_offset !=
			p->param[ve_dnlp_mvreflsh_offset] ||
		dnlp_alg_param->dnlp_luma_avg_th !=
			p->param[ve_dnlp_luma_avg_th]) {
		if (dnlp_insmod_ok)
			*dnlp_alg_input->menu_chg_en = 1;
	} else {
		return;
	}

	ve_en = p->param[ve_dnlp_enable];
	dnlp_sel = p->param[ve_dnlp_sel];

	/* hist auto range parms */
	dnlp_alg_param->dnlp_alg_enable = p->param[ve_dnlp_enable];
	dnlp_alg_param->dnlp_lowrange = p->param[ve_dnlp_lowrange];
	dnlp_alg_param->dnlp_hghrange = p->param[ve_dnlp_hghrange];
	dnlp_alg_param->dnlp_auto_rng = p->param[ve_dnlp_auto_rng];

	dnlp_alg_param->dnlp_cuvbld_min = p->param[ve_dnlp_cuvbld_min];
	dnlp_alg_param->dnlp_cuvbld_max = p->param[ve_dnlp_cuvbld_max];

	/* histogram refine parms (remove bb affects) */
	dnlp_alg_param->dnlp_bbd_ratio_low = p->param[ve_dnlp_bbd_ratio_low];
	dnlp_alg_param->dnlp_bbd_ratio_hig = p->param[ve_dnlp_bbd_ratio_hig];

	/* calc iir-coef params */
	dnlp_alg_param->dnlp_mvreflsh = p->param[ve_dnlp_mvreflsh];
	dnlp_alg_param->dnlp_smhist_ck = p->param[ve_dnlp_smhist_ck];

	/* gains to delta of curves (for strength of the DNLP) */
	dnlp_alg_param->dnlp_final_gain = p->param[ve_dnlp_final_gain];
	dnlp_alg_param->dnlp_clahe_gain_neg = p->param[ve_dnlp_clahe_gain_neg];
	dnlp_alg_param->dnlp_clahe_gain_pos = p->param[ve_dnlp_clahe_gain_pos];

	/* coef of blending between gma_scurv and clahe curves */
	dnlp_alg_param->dnlp_mtdbld_rate =  p->param[ve_dnlp_mtdbld_rate];
	dnlp_alg_param->dnlp_adpmtd_lbnd = p->param[ve_dnlp_adpmtd_lbnd];
	dnlp_alg_param->dnlp_adpmtd_hbnd = p->param[ve_dnlp_adpmtd_hbnd];

	/* for gma_scurvs processing range */
	dnlp_alg_param->dnlp_sbgnbnd = p->param[ve_dnlp_sbgnbnd];
	dnlp_alg_param->dnlp_sendbnd = p->param[ve_dnlp_sendbnd];

	/* curve- clahe */
	dnlp_alg_param->dnlp_cliprate_v3 = p->param[ve_dnlp_cliprate_v3];
	dnlp_alg_param->dnlp_cliprate_min = p->param[ve_dnlp_cliprate_min];
	dnlp_alg_param->dnlp_adpcrat_lbnd = p->param[ve_dnlp_adpcrat_lbnd];
	dnlp_alg_param->dnlp_adpcrat_hbnd = p->param[ve_dnlp_adpcrat_hbnd];

	/* for clahe_curvs processing range */
	dnlp_alg_param->dnlp_clashbgn = p->param[ve_dnlp_clashbgn];
	dnlp_alg_param->dnlp_clashend = p->param[ve_dnlp_clashend];

	/* black white extension control params */
	dnlp_alg_param->dnlp_blkext_rate = p->param[ve_dnlp_blkext_rate];
	dnlp_alg_param->dnlp_whtext_rate = p->param[ve_dnlp_whtext_rate];
	dnlp_alg_param->dnlp_blkext_ofst = p->param[ve_dnlp_blkext_ofst];
	dnlp_alg_param->dnlp_whtext_ofst = p->param[ve_dnlp_whtext_ofst];
	dnlp_alg_param->dnlp_bwext_div4x_min = p->param[ve_dnlp_bwext_div4x_min];
	dnlp_alg_param->dnlp_irgnbgn = p->param[ve_dnlp_irgnbgn];
	dnlp_alg_param->dnlp_irgnend = p->param[ve_dnlp_irgnend];

	/* brightness_plus */
	dnlp_alg_param->dnlp_blk_cctr = p->param[ve_dnlp_blk_cctr];
	dnlp_alg_param->dnlp_brgt_ctrl = p->param[ve_dnlp_brgt_ctrl];
	dnlp_alg_param->dnlp_brgt_range = p->param[ve_dnlp_brgt_range];
	dnlp_alg_param->dnlp_brght_add = p->param[ve_dnlp_brght_add];
	dnlp_alg_param->dnlp_brght_max = p->param[ve_dnlp_brght_max];

	/* adaptive saturation compensations */
	dnlp_alg_param->dnlp_satur_rat = p->param[ve_dnlp_satur_rat];
	dnlp_alg_param->dnlp_satur_max = p->param[ve_dnlp_satur_max];
	dnlp_alg_param->dnlp_scurv_low_th = p->param[ve_dnlp_scurv_low_th];
	dnlp_alg_param->dnlp_scurv_mid1_th = p->param[ve_dnlp_scurv_mid1_th];
	dnlp_alg_param->dnlp_scurv_mid2_th = p->param[ve_dnlp_scurv_mid2_th];
	dnlp_alg_param->dnlp_scurv_hgh1_th = p->param[ve_dnlp_scurv_hgh1_th];
	dnlp_alg_param->dnlp_scurv_hgh2_th = p->param[ve_dnlp_scurv_hgh2_th];
	dnlp_alg_param->dnlp_mtdrate_adp_en =
		p->param[ve_dnlp_mtdrate_adp_en];
	/* TODO: ve_dnlp_set_saturtn = p->dnlp_set_saturtn; */
	/*new c curve param add for vlsi-kiteli*/
	dnlp_alg_param->dnlp_mtdrate_adp_en =
		p->param[ve_dnlp_mtdrate_adp_en];

	dnlp_alg_param->dnlp_clahe_method =
		p->param[ve_dnlp_clahe_method];
	dnlp_alg_param->dnlp_ble_en =
		p->param[ve_dnlp_ble_en];
	dnlp_alg_param->dnlp_norm =
		p->param[ve_dnlp_norm];
	dnlp_alg_param->dnlp_scn_chg_th =
		p->param[ve_dnlp_scn_chg_th];
	dnlp_alg_param->dnlp_iir_step_mux =
		p->param[ve_dnlp_iir_step_mux];
	dnlp_alg_param->dnlp_single_bin_bw =
		p->param[ve_dnlp_single_bin_bw];
	dnlp_alg_param->dnlp_single_bin_method =
		p->param[ve_dnlp_single_bin_method];
	dnlp_alg_param->dnlp_reg_max_slop_1st =
		p->param[ve_dnlp_reg_max_slop_1st];
	dnlp_alg_param->dnlp_reg_max_slop_mid =
		p->param[ve_dnlp_reg_max_slop_mid];
	dnlp_alg_param->dnlp_reg_max_slop_fin =
		p->param[ve_dnlp_reg_max_slop_fin];
	dnlp_alg_param->dnlp_reg_min_slop_1st =
		p->param[ve_dnlp_reg_min_slop_1st];
	dnlp_alg_param->dnlp_reg_min_slop_mid =
		p->param[ve_dnlp_reg_min_slop_mid];
	dnlp_alg_param->dnlp_reg_min_slop_fin =
		p->param[ve_dnlp_reg_min_slop_fin];
	dnlp_alg_param->dnlp_reg_trend_wht_expand_mode =
		p->param[ve_dnlp_reg_trend_wht_expand_mode];
	dnlp_alg_param->dnlp_reg_trend_blk_expand_mode =
		p->param[ve_dnlp_reg_trend_blk_expand_mode];
	dnlp_alg_param->dnlp_ve_hist_cur_gain =
		p->param[ve_dnlp_ve_hist_cur_gain];
	dnlp_alg_param->dnlp_ve_hist_cur_gain_precise =
		p->param[ve_dnlp_ve_hist_cur_gain_precise];
	dnlp_alg_param->dnlp_reg_mono_binrang_st =
		p->param[ve_dnlp_reg_mono_binrang_st];
	dnlp_alg_param->dnlp_reg_mono_binrang_ed =
		p->param[ve_dnlp_reg_mono_binrang_ed];
	dnlp_alg_param->dnlp_c_hist_gain_base =
		p->param[ve_dnlp_c_hist_gain_base];
	dnlp_alg_param->dnlp_s_hist_gain_base =
		p->param[ve_dnlp_s_hist_gain_base];
	dnlp_alg_param->dnlp_mvreflsh_offset =
		p->param[ve_dnlp_mvreflsh_offset];
	dnlp_alg_param->dnlp_luma_avg_th =
		p->param[ve_dnlp_luma_avg_th];

	if (dnlp_dbg_print & 4)
		pr_info("ve_en = %d, dnlp_sel = %d, dnlp_alg_enable = %d\n",
			ve_en, dnlp_sel, dnlp_alg_param->dnlp_alg_enable);

	if (ve_en != ve_en_pre) {
		ve_en_pre = ve_en;
		if (ble_whe_param) {
			if (!ble_whe_param->blk_adj_en &&
				!ble_whe_param->brt_adj_en)
				ve_dnlp_ctrl_vsync(ve_en);
		} else {
			ve_dnlp_ctrl_vsync(ve_en);
		}
	}
}

void ble_whe_param_update(struct ve_ble_whe_param_s *p)
{
	if (dnlp_insmod_ok == 0)
		return;

	ble_whe_param->blk_adj_en = p->blk_adj_en;
	ble_whe_param->blk_end = p->blk_end;
	ble_whe_param->blk_slp = p->blk_slp;
	ble_whe_param->brt_adj_en = p->brt_adj_en;
	ble_whe_param->brt_slp = p->brt_slp;
	ble_whe_param->brt_start = p->brt_start;

	if (ble_whe_param->blk_adj_en ||
		ble_whe_param->brt_adj_en)
		ve_dnlp_ctrl_vsync(1);

	if (dnlp_dbg_print & 4) {
		pr_info("blk_adj_en = %d\n", ble_whe_param->blk_adj_en);
		pr_info("blk_end = %d\n", ble_whe_param->blk_end);
		pr_info("blk_slp = %d\n", ble_whe_param->blk_slp);
		pr_info("brt_adj_en = %d\n", ble_whe_param->brt_adj_en);
		pr_info("brt_slp = %d\n", ble_whe_param->brt_slp);
		pr_info("brt_start = %d\n", ble_whe_param->brt_start);
	}
}

void ve_dnlp_tgt_init(bool slt_en)
{
	ulong i = 0;

	if (dnlp_insmod_ok == 0)
		return;

	if (slt_en) {
		for (i = 0; i < 64; i++)
			ve_dnlp_lpf[i] = i * 4 + 1;
		ve_dnlp_lpf[63] = 254;
		return;
	}

	*dnlp_alg_input->ve_dnlp_luma_sum = 0;
	/* init tgt & lpf */
	for (i = 0; i < 64; i++) {
		dnlp_alg_output->ve_dnlp_tgt[i] = i << 2;
		dnlp_alg_output->ve_dnlp_tgt_10b[i] = i << 4;
		ve_dnlp_lpf[i] = (ulong)dnlp_alg_output->ve_dnlp_tgt[i] << ve_dnlp_rt;
	}
}

int dnlp_debug_store(char **parm)
{
	int i, *p;
	long val = 0;
	unsigned int num;
	int curve_val[65] = {0};
	unsigned short *hist_tmp;
	char *stemp = NULL;

	if (dnlp_insmod_ok == 0)
		return -1;

	stemp = kzalloc(400, GFP_KERNEL);
	if (!stemp)
		return -ENOMEM;

	if (!strcmp(parm[0], "r")) {/*read param*/
		if (!strcmp(parm[1], "param")) {
			if (!strcmp(parm[2], "all")) {
				for (i = 0;
				dnlp_parse_cmd[i].value; i++) {
					pr_info("%d ",
						*dnlp_parse_cmd[i].value);
				}
				pr_info("\n");
			} else {
				pr_info("error cmd\n");
			}
		} else {
			for (i = 0;
				dnlp_parse_cmd[i].value; i++) {
				if (!strcmp(parm[1],
						dnlp_parse_cmd[i].parse_string)) {
					dnlp_rd_param = *dnlp_parse_cmd[i].value;
					dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
					break;
				}
			}
		}
	} else if (!strcmp(parm[0], "w")) {/*write param*/
		for (i = 0; dnlp_parse_cmd[i].value; i++) {
			if (!strcmp(parm[1],
					dnlp_parse_cmd[i].parse_string)) {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				*dnlp_parse_cmd[i].value = val;
				pr_info(" %s: %d\n",
						  dnlp_parse_cmd[i].parse_string,
					*dnlp_parse_cmd[i].value);
				break;
			}
		}
	} else if (!strcmp(parm[0], "rc")) {/*read curve*/
		if (!strcmp(parm[1], "scurv_low")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->dnlp_scurv_low[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->dnlp_scurv_low[val]);
			}
		} else if (!strcmp(parm[1], "scurv_mid1")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->dnlp_scurv_mid1[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->dnlp_scurv_mid1[val]);
			}
		} else if (!strcmp(parm[1], "scurv_mid2")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->dnlp_scurv_mid2[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->dnlp_scurv_mid2[val]);
			}
		} else if (!strcmp(parm[1], "scurv_hgh1")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->dnlp_scurv_hgh1[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->dnlp_scurv_hgh1[val]);
			}
		} else if (!strcmp(parm[1], "scurv_hgh2")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->dnlp_scurv_hgh2[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->dnlp_scurv_hgh2[val]);
			}
		} else if (!strcmp(parm[1], "gain_var_lut49")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 49; i++)
					d_convert_str(dnlp_dbg_rw_param->gain_var_lut49[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 49);
				dnlp_rd_curve[4 * 49] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 48 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->gain_var_lut49[val]);
			}
		} else if (!strcmp(parm[1], "c_hist_gain")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->c_hist_gain[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp,
					sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->c_hist_gain[val]);
			}
		} else if (!strcmp(parm[1], "s_hist_gain")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_rw_param->s_hist_gain[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp,
					sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 64 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->s_hist_gain[val]);
			}
		} else if (!strcmp(parm[1], "wext_gain")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 48; i++)
					d_convert_str(dnlp_dbg_rw_param->wext_gain[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 48);
				dnlp_rd_curve[4 * 48] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 47 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n", dnlp_dbg_rw_param->wext_gain[val]);
			}
		} else if (!strcmp(parm[1], "adp_thrd")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 33; i++)
					d_convert_str(dnlp_dbg_rw_param->adp_thrd[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 33);
				dnlp_rd_curve[4 * 33] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 32 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n", dnlp_dbg_rw_param->adp_thrd[val]);
			}
		} else if (!strcmp(parm[1], "reg_blk_boost_12")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 13; i++)
					d_convert_str(dnlp_dbg_rw_param->reg_blk_boost_12[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 13);
				dnlp_rd_curve[4 * 13] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 12 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->reg_blk_boost_12[val]);
			}
		} else if (!strcmp(parm[1], "reg_adp_ofset_20")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 20; i++)
					d_convert_str(dnlp_dbg_rw_param->reg_adp_ofset_20[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 20);
				dnlp_rd_curve[4 * 20] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 19 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->reg_adp_ofset_20[val]);
			}
		} else if (!strcmp(parm[1], "reg_mono_protect")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 6; i++)
					d_convert_str(dnlp_dbg_rw_param->reg_mono_protect[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 6);
				dnlp_rd_curve[4 * 6] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 5 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						dnlp_dbg_rw_param->reg_mono_protect[val]);
			}
		} else if (!strcmp(parm[1], "reg_trend_wht_expand_lut8")) {
			p = dnlp_dbg_rw_param->reg_trend_wht_expand_lut8;
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 9; i++)
					d_convert_str(p[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 9);
				dnlp_rd_curve[4 * 9] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				if (val > 8 || val < 0)
					pr_info("error cmd\n");
				else
					pr_info("%d\n",
						p[val]);
			}
		} else if (!strcmp(parm[1], "ve_dnlp_tgt")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 64; i++)
					d_convert_str(dnlp_dbg_final_curve[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 64);
				dnlp_rd_curve[4 * 64] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		} else if (!strcmp(parm[1], "ve_dnlp_tgt_10b")) {
			/*read only curve*/
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_alg_output->ve_dnlp_tgt_10b[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		} else if (!strcmp(parm[1], "GmScurve")) {
			/*read only curve*/
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_ro_param->gmscurve[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		} else if (!strcmp(parm[1], "clash_curve")) {
			/*read only curve*/
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_ro_param->clash_curve[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		} else if (!strcmp(parm[1], "clsh_scvbld")) {
			/*read only curve*/
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_ro_param->clsh_scvbld[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		} else if (!strcmp(parm[1], "blkwht_ebld")) {
			/*read only curve*/
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 65; i++)
					d_convert_str(dnlp_dbg_ro_param->blkwht_ebld[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 65);
				dnlp_rd_curve[4 * 65] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		} else if (!strcmp(parm[1], "vpp_histgram")) {
			/*read only curve*/
			hist_tmp = get_vpp_hist()->vpp_gamma;
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				for (i = 0; i < 64; i++)
					d_convert_str(hist_tmp[i],
							  i, stemp, 4, 10);
				memcpy(dnlp_rd_curve, stemp, sizeof(char) * 4 * 64);
				dnlp_rd_curve[4 * 64] = '\0';
				dnlp_dbg_flag |= DNLP_CV_RD_UPDATE;
			} else {
				pr_info("error cmd\n");
			}
		}
	} else if (!strcmp(parm[0], "wc")) {/*write curve*/
		if (!strcmp(parm[1], "scurv_low")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->dnlp_scurv_low[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->dnlp_scurv_low[num] = val;
			}
		} else if (!strcmp(parm[1], "scurv_mid1")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->dnlp_scurv_mid1[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->dnlp_scurv_mid1[num] = val;
			}
		} else if (!strcmp(parm[1], "scurv_mid2")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->dnlp_scurv_mid2[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->dnlp_scurv_mid2[num] = val;
			}
		} else if (!strcmp(parm[1], "scurv_hgh1")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->dnlp_scurv_hgh1[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->dnlp_scurv_hgh1[num] = val;
			}
		} else if (!strcmp(parm[1], "scurv_hgh2")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->dnlp_scurv_hgh2[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->dnlp_scurv_hgh2[num] = val;
			}
		} else if (!strcmp(parm[1], "gain_var_lut49")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 49; i++)
					dnlp_dbg_rw_param->gain_var_lut49[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 48)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->gain_var_lut49[num] = val;
			}
		} else if (!strcmp(parm[1], "c_hist_gain")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->c_hist_gain[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->c_hist_gain[num] = val;
			}
		} else if (!strcmp(parm[1], "s_hist_gain")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 65; i++)
					dnlp_dbg_rw_param->s_hist_gain[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 64)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->s_hist_gain[num] = val;
			}
		} else if (!strcmp(parm[1], "wext_gain")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 48; i++)
					dnlp_dbg_rw_param->wext_gain[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 47)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->wext_gain[num] = val;
			}
		} else if (!strcmp(parm[1], "adp_thrd")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 33; i++)
					dnlp_dbg_rw_param->adp_thrd[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 32)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->adp_thrd[num] = val;
			}
		} else if (!strcmp(parm[1], "reg_blk_boost_12")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 13; i++)
					dnlp_dbg_rw_param->reg_blk_boost_12[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 12)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->reg_blk_boost_12[num] = val;
			}
		} else if (!strcmp(parm[1], "reg_adp_ofset_20")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 20; i++)
					dnlp_dbg_rw_param->reg_adp_ofset_20[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 19)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->reg_adp_ofset_20[num] = val;
			}
		} else if (!strcmp(parm[1], "reg_mono_protect")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 6; i++)
					dnlp_dbg_rw_param->reg_mono_protect[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 5)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->reg_mono_protect[num] = val;
			}
		} else if (!strcmp(parm[1], "reg_trend_wht_expand_lut8")) {
			p = dnlp_dbg_rw_param->reg_trend_wht_expand_lut8;
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 9; i++)
					dnlp_dbg_rw_param->reg_trend_wht_expand_lut8[i] =
						curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 8)
					pr_info("error cmd\n");
				else
					dnlp_dbg_rw_param->reg_trend_wht_expand_lut8[num] =
						val;
			}
		} else if (!strcmp(parm[1], "ve_dnlp_tgt")) {
			if (!parm[2]) {
				pr_info("error cmd\n");
				goto error;
			} else if (!strcmp(parm[2], "all")) {
				str_sapr_to_d(parm[3], curve_val, 5);
				for (i = 0; i < 64; i++)
					dnlp_dbg_final_curve[i] = curve_val[i];
			} else {
				if (kstrtoul(parm[2], 10, &val) < 0)
					goto error;

				num = val;
				if (kstrtoul(parm[3], 10, &val) < 0)
					goto error;

				if (num > 63)
					pr_info("error cmd\n");
				else
					dnlp_dbg_final_curve[num] = val;
			}
		}
	} else if (!strcmp(parm[0], "ro")) {
		if (!strcmp(parm[1], "luma_avg4")) {
			dnlp_rd_param = *dnlp_dbg_ro_param->ro_luma_avg4;
			dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
		} else if (!strcmp(parm[1], "var_d8")) {
			dnlp_rd_param = *dnlp_dbg_ro_param->ro_var_d8;
			dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
		} else if (!strcmp(parm[1], "scurv_gain")) {
			dnlp_rd_param = *dnlp_dbg_ro_param->ro_scurv_gain;
			dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
		} else if (!strcmp(parm[1], "blk_wht_ext0")) {
			dnlp_rd_param = *dnlp_dbg_ro_param->ro_blk_wht_ext0;
			dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
		} else if (!strcmp(parm[1], "blk_wht_ext1")) {
			dnlp_rd_param = *dnlp_dbg_ro_param->ro_blk_wht_ext1;
			dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
		} else if (!strcmp(parm[1], "dnlp_brightness")) {
			dnlp_rd_param = *dnlp_dbg_ro_param->ro_dnlp_brightness;
			dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
		} else {
			pr_info("error cmd\n");
		}
	} else if (!strcmp(parm[0], "dnlp_print")) {
		if (kstrtoul(parm[1], 16, &val) < 0)
			goto error;

		*dnlp_dbg_printk->dnlp_printk = val;
		pr_info("dnlp_print = %x\n", *dnlp_dbg_printk->dnlp_printk);
	} else if (!strcmp(parm[0], "dnlp_dump_reg")) {
		dump_dnlp_reg();
	} else if (!strcmp(parm[0], "version")) {
		pr_info("dnlp driver version : %s\n", DNLP_VER);
	} else if (!strcmp(parm[0], "set_dbg_mode")) {
		if (kstrtoul(parm[1], 10, &val) < 0)
			goto error;
		dnlp_dbg_mode = val;
	} else if (!strcmp(parm[0], "get_dbg_mode")) {
		dnlp_rd_param = dnlp_dbg_mode;
		dnlp_dbg_flag |= DNLP_PARAM_RD_UPDATE;
	}
	kfree(stemp);
	return 0;

error:
	kfree(stemp);
	return -EINVAL;
}

#endif

