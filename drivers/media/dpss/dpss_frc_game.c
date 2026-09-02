// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include "sys_def.h"
#ifdef RUN_ON_ARM
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/sched/clock.h>
#include <linux/math64.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vrr/vrr.h>
#include <linux/amlogic/media/video_sink/video.h>
#include <linux/amlogic/media/di/dpss_interface.h>
#include <linux/amlogic/media/dpss/frc_common_x.h>
#include <linux/amlogic/media/dpss/dpss_frc.h>
#endif /* RUN_ON_ARM */

#include "dpss_base.h"
#include "dpss_s.h"
#include "dpss_sys.h"
#include "dpss_func.h"
#include "dpss_frc_game.h"
#include "dpss_hw.h"
#include "dpss_hw_frc.h"
#include "dpss_rdma_frc.h"
#include "dpss_s_frc.h"
#include "dpss_frc_dbg.h"
#include "hw/dpss_phslut.h"

extern u32 dpss_disp0_frm_cnt;
unsigned int dpss_dbg_delay_cnt = 2;
unsigned int dpss_dbg_mc_byp_cnt = 0x5;
module_param_named(dpss_dbg_mc_byp_cnt, dpss_dbg_mc_byp_cnt, uint, 0664);
unsigned int dpss_game_liter_win_ctl;
module_param_named(dpss_game_liter_win_ctl, dpss_game_liter_win_ctl, uint, 0664);
unsigned int dpss_dbg_off_vrr_in_vdin = 1;
module_param_named(dpss_dbg_off_vrr_in_vdin, dpss_dbg_off_vrr_in_vdin, uint, 0664);
unsigned int dpss_init_vrr;
module_param_named(dpss_init_vrr, dpss_init_vrr, uint, 0664);

#define GAME_RES_LIST_MAX 3
#define GAME_N2M_LIST_MAX_T6W 4
#define GAME_N2M_LIST_MAX_T6X 4

static struct dpss_frc_game_res_t frc_res_list[GAME_RES_LIST_MAX] = {
	{1280, 720},
	{1920, 1080},
	//{2560, 1440},
	{3840, 2160},
};

static struct dpss_game_n2m_t frc_n2m_list_t6w[GAME_N2M_LIST_MAX_T6W] = {
	{25,  50},
	{50,  50},
	{30,  60},
	{60,  60},
};

static struct dpss_game_n2m_t frc_n2m_list_t6x[GAME_N2M_LIST_MAX_T6X] = {
	{50,  100},
	{60,  120},
	{100, 100},
	{120, 120},
};

bool check_need_do_game_frc(struct vframe_s *vf)
{
	int i;
	u32 in_frm_rate, in_frm_frac, out_frm_rate, out_frm_frac, frc_n2m_list_max;
	struct vinfo_s *vinfo;
	bool need_do_game_frc = true;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;
	struct dpss_game_n2m_t *frc_n2m_list;

	vinfo = get_current_vinfo();

	if (!pchip_st || !vinfo || !vf) {
		dbg_h0("pchip_st or vinfo is null\n");
		return false;
	}
	//INTERLACE not support , quick return
	if (vf->type & VIDTYPE_INTERLACE)
		return false;

	// no game flag,quick return
	if (!(vf->flag & VFRAME_FLAG_GAME_MODE) ||
		!(vf->flag_ext & VDIN_GAME_FRC_FLAG_EN))
		need_do_game_frc = false;

	if (pchip_st->chip == ID_T6X) {
		frc_n2m_list = frc_n2m_list_t6x;
		frc_n2m_list_max = GAME_N2M_LIST_MAX_T6X;
	} else {
		frc_n2m_list = frc_n2m_list_t6w;
		frc_n2m_list_max = GAME_N2M_LIST_MAX_T6W;
	}

	//Resolution
	for (i = 0; i < GAME_RES_LIST_MAX; i++)
		if (vf->compWidth == frc_res_list[i].width &&
			vf->compHeight == frc_res_list[i].height)
			break;

	if (i == GAME_RES_LIST_MAX)
		need_do_game_frc = false;

	//N2M
	in_frm_rate = 96000 / vf->duration;
	in_frm_frac = 96000 * 1000 / vf->duration % 1000;
	in_frm_rate = in_frm_rate + (in_frm_frac + 500) / 1000;
	out_frm_rate = vinfo->sync_duration_num / vinfo->sync_duration_den;
	out_frm_frac = (vinfo->sync_duration_num * 1000 /
			vinfo->sync_duration_den) % 1000;
	out_frm_rate = out_frm_rate + (out_frm_frac + 500) / 1000;
	for (i = 0; i < frc_n2m_list_max; i++)
		if (in_frm_rate == frc_n2m_list[i].input_framerate &&
			out_frm_rate == frc_n2m_list[i].output_framerate)
			break;

	if (i == frc_n2m_list_max)
		need_do_game_frc = false;

	if (vf->axis[0] != 0 || vf->axis[1] != 0) // window
		need_do_game_frc = false;

	game_st = &pchip_st->game_st;
	game_st->do_game_frc = need_do_game_frc;
	dbg_h2("%s: need_do_game_frc:%d, res:(%d,%d),in/out:(%d/%d),vf_ext:%d,axis[%d,%d,%d,%d]\n",
		__func__,
		need_do_game_frc,
		vf->compWidth,
		vf->compHeight,
		in_frm_rate,
		out_frm_rate,
		vf->flag_ext,
		vf->axis[0],
		vf->axis[1],
		vf->axis[2],
		vf->axis[3]);

	return need_do_game_frc;
}

bool vdin_check_need_do_game_frc(struct vdin_dpss_game_frc_s *parm)
{
	int i;
	u32 in_frm_rate, in_frm_frac, out_frm_rate, out_frm_frac, frc_n2m_list_max;
	struct vinfo_s *vinfo;
	bool need_do_game_frc = true;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	// struct dpss_game_state_s *game_st;
	struct dpss_game_n2m_t *frc_n2m_list;

	vinfo = get_current_vinfo();

	if (!pchip_st || !vinfo || !parm) {
		dbg_h0("pchip_st is null\n");
		return false;
	}

	if (pchip_st->chip == ID_T6X) {
		frc_n2m_list = frc_n2m_list_t6x;
		frc_n2m_list_max = GAME_N2M_LIST_MAX_T6X;
	} else {
		frc_n2m_list = frc_n2m_list_t6w;
		frc_n2m_list_max = GAME_N2M_LIST_MAX_T6W;
	}

	//Resolution
	for (i = 0; i < GAME_RES_LIST_MAX; i++)
		if (parm->vf_width == frc_res_list[i].width &&
			parm->vf_height == frc_res_list[i].height)
			break;

	if (i == GAME_RES_LIST_MAX)
		need_do_game_frc = false;

	//N2M
	in_frm_rate = 96000 / parm->duration;
	in_frm_frac = 96000 * 1000 / parm->duration % 1000;
	in_frm_rate = in_frm_rate + (in_frm_frac + 500) / 1000;
	out_frm_rate = vinfo->sync_duration_num / vinfo->sync_duration_den;
	out_frm_frac = (vinfo->sync_duration_num * 1000 /
			vinfo->sync_duration_den) % 1000;
	out_frm_rate = out_frm_rate + (out_frm_frac + 500) / 1000;
	for (i = 0; i < frc_n2m_list_max; i++)
		if (in_frm_rate == frc_n2m_list[i].input_framerate &&
			out_frm_rate == frc_n2m_list[i].output_framerate)
			break;

	if (i == frc_n2m_list_max)
		need_do_game_frc = false;

	dbg_h2("vdin game ret:%d, res:(%d,%d),in/out:(%d/%d)\n",
		need_do_game_frc, parm->vf_width, parm->vf_height,
		in_frm_rate, out_frm_rate);

	return need_do_game_frc;
}

int config_game_frc_param(struct dpss_init_parm *parm, bool enable)
{
	int i;
	u32 in_frm_rate, in_frm_frac, out_frm_rate, out_frm_frac, frc_n2m_list_max;
	struct vinfo_s *vinfo;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;
	struct dpss_game_n2m_t *frc_n2m_list;
	struct dpss_init_parm *dpss_parm = parm;

	vinfo = get_current_vinfo();

	if (!pchip_st || !vinfo) {
		dbg_h0("pchip_st or vinfo is null\n");
		return -1;
	}

	if (pchip_st->chip == ID_T6X) {
		frc_n2m_list = frc_n2m_list_t6x;
		frc_n2m_list_max = GAME_N2M_LIST_MAX_T6X;
	} else {
		frc_n2m_list = frc_n2m_list_t6w;
		frc_n2m_list_max = GAME_N2M_LIST_MAX_T6W;
	}

	//N2M
	in_frm_rate = 96000 / parm->di_parm.duration;
	in_frm_frac = 96000 * 1000 / parm->di_parm.duration % 1000;
	in_frm_rate = in_frm_rate + (in_frm_frac + 500) / 1000;
	out_frm_rate = vinfo->sync_duration_num / vinfo->sync_duration_den;
	out_frm_frac = (vinfo->sync_duration_num * 1000 /
			vinfo->sync_duration_den) % 1000;
	out_frm_rate = out_frm_rate + (out_frm_frac + 500) / 1000;
	for (i = 0; i < frc_n2m_list_max; i++)
		if (in_frm_rate == frc_n2m_list[i].input_framerate &&
			out_frm_rate == frc_n2m_list[i].output_framerate)
			break;

	game_st = &pchip_st->game_st;
	dpss_parm->frc_parm.do_game_frc = enable;
	dpss_parm->frc_parm.width = parm->di_parm.width;
	dpss_parm->frc_parm.height = parm->di_parm.height;
	dpss_parm->frc_parm.duration =  parm->di_parm.duration;
	dpss_parm->frc_parm.in_frm_rate = in_frm_rate;
	dpss_parm->frc_parm.out_frm_rate = out_frm_rate;
	game_st->do_game_frc = enable;

	dbg_h2("config game frc: en:%d, w*h:(%d*%d), reate in/out:(%d/%d).\n",
		enable,
		dpss_parm->frc_parm.width,
		dpss_parm->frc_parm.height,
		in_frm_rate,
		out_frm_rate);

	return 0;
}

void dpss_game_frc_lock(struct dpss_init_parm *parm)
{
	u32 in_frm_rate, out_frm_rate;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;

	if (!pchip_st || !parm)
		return;

	if (!parm->frc_parm.do_game_frc)
		return;

	game_st = &pchip_st->game_st;
	in_frm_rate = parm->frc_parm.in_frm_rate;
	out_frm_rate = parm->frc_parm.out_frm_rate;
	if (out_frm_rate > in_frm_rate) {
		game_st->game_n2m = 1;
		game_st->game_film = 0;
	} else {
		game_st->game_n2m = 0;
		game_st->game_film = 1;
	}

	if (game_st->game_vrr_en) {
		// venc_vrr_vdin();
		game_st->need_switch_game_en = true;
		dbg_h0("do frc game mdoe:[film:%d, n2m:%d]\n",
			game_st->game_film, game_st->game_n2m);
	} else {
		game_st->game_n2m = 0;
		game_st->game_film = 0;
		// venc_vrr_vdin();
		game_st->need_switch_game_en = true;
		dbg_h0("frc only mdoe:[film:%d, n2m:%d]\n",
			game_st->game_film, game_st->game_n2m);
	}
}

void dpss_frc_game_cfg(struct PRM_DPSS_TOP *prm_top,
	struct PRM_DPSS_DAE *prm_dae)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_game_state_s *game_st;

	if (!pchip_st || !prm_top || !prm_dae)
		return;

	pfw_data = dpss_get_fw_data();
	if (!pfw_data)
		return;

	frc_top = &pfw_data->frc_top_type;
	game_st = &pchip_st->game_st;

	w_reg_bit(FRC_DPSS_SRC_BUFF_RLS_CTRL, 1, 0, 1);	//release in order=1, 0:disorder
	w_reg_bit(FRC_DAE_FRM_DLY_NUM, 1, 0, 5);	//reg_dae_frm_dly_num
	w_reg_bit(FRC_DPSS_LLM, 1, 0, 1);	// game mode
	w_reg_bit(FRC_DPSS_LLM, 1, 3, 1);   // game mode inp
	w_reg_bit(FRC_ME_TOP_CTRL, 1, 29, 1);	//reg_me_mode_ctrl
	// w_reg_bit(0x1139,3,8,2);//reg_line_clr,chg vdin line clr from frm_done to frm_rst
	// wr(VPU_DAE_WRAP_BYPASS, (prm_top->frm_hsize << 16) | prm_top->frm_vsize);
	wr(VPU_DAE_WRAP_BYPASS,
		(prm_dae->prm_size.me_hsize << 16) | prm_dae->prm_size.me_vsize);

	w_reg_bit(FRC_REG_BLK_SCALE, 0, 0, 2);	//phase gain chg form badedit to normal mode
	w_reg_bit(VPU_DAE_WRAP_CTRL, 0, 0, 1);	//change frc me frm_start to hold-lint mode
	//if (prm_top->game_mode_n2m == 1) {
		// wr(FRC_DPSS_TBC_MUX_DOUT_SEL, 0x88883088);	//tbc mux, vdin->me->mc->vpp
		//w_reg_bit(FRC_REG_TOP_CTRL7, 0x40000,0,20); //todo 1:2
		//w_reg_bit_vc(VDIN_TOP_MISC, 2, 10, 2);
	//} else {
		//w_reg_bit_vc(VDIN_TOP_MISC, 0, 10, 2);  // game film ((vdin done chg index)
	//}
	w_reg_bit_vc(VDIN_TOP_MISC, 2, 10, 2); //vdin isr start chg index
	wr(FRC_DPSS_TBC_MUX_DOUT_SEL, 0x88883180); //tbc mux, vdin->inp->me->mc->vpp
	cfg_dpss_gmd_phs_lut(prm_top->frc_ratio, 1);	//set phase ini

	//change inp-tbc-ctrl frm_start from auto-config to reg-config
	if (prm_top->sw_buf_rls_en == 1 || game_st->inp_ctrl)
		w_reg_bit(FRC_INP_HOLD_CTRL, 1, 24, 1);

	dpss_frc_set_dejudder(pfw_data->frc_top_type.frc_memc_level);
	dpss_frc_set_deblur(pfw_data->frc_top_type.frc_deblur_level);
	set_video_mute(FRC_MUTE_SET, true);
	game_st->video_mute_en = true;
	game_st->check_mc_using_buf_en = true;
	//w_reg_bit(FRC_ME_GCV_EN, 0, 16, 1); // disable clear v-buffer
	//w_reg_bit(FRC_ME_GCV2_EN, 0, 15, 1);// disable clear v-buffer2
	//w_reg_bit(FRC_MC_HW_CTRL1, 0, 16, 1); // fhd->4K err mc_fhd_lbuf
	//frc_top->fw_pause = 1; // pause fw
	prm_top->badedit_en = 0;
	frc_top->badedit_en = 0;
	w_reg_bit(FRC_REG_INP_FRM_CTRL, 0, 4, 1); //game mode used auto frm_start mode
	w_reg_bit(FRC_REG_INP_FRM_RST_CTRL, 1, 0, 1);
}

void dpss_frc_game_post_cfg(struct PRM_DPSS_TOP *prm_top,
	struct PRM_DPSS_DAE *prm_dae)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_game_state_s *game_st;
	u32 reg_val;

	if (!pchip_st || !prm_top || !prm_dae)
		return;

	pfw_data = dpss_get_fw_data();
	if (!pfw_data)
		return;

	frc_top = &pfw_data->frc_top_type;
	game_st = &pchip_st->game_st;

	w_reg_bit(FRC_DPSS_SRC_BUFF_RLS_CTRL, 1, 0, 1);	//release in order=1, 0:disorder
	w_reg_bit(FRC_DAE_FRM_DLY_NUM, 1, 0, 5);	//reg_dae_frm_dly_num
	//w_reg_bit(FRC_DPSS_LLM, 1, 0, 1);	// game mode
	//w_reg_bit(FRC_DPSS_LLM, 1, 3, 1);
	reg_val = rd(FRC_DPSS_LLM);
	reg_val |= (1 << 0) | (1 << 3);  // set bits 0 and 3
	wr(FRC_DPSS_LLM, reg_val);

	w_reg_bit(FRC_ME_TOP_CTRL, 1, 29, 1);	//reg_me_mode_ctrl
	// w_reg_bit(0x1139,3,8,2);// change vdin line clr from frm_done to frm_rst
	// wr(VPU_DAE_WRAP_BYPASS, (prm_top->frm_hsize << 16) | prm_top->frm_vsize);
	wr(VPU_DAE_WRAP_BYPASS,
		(prm_dae->prm_size.me_hsize << 16) | prm_dae->prm_size.me_vsize);

	w_reg_bit(FRC_REG_BLK_SCALE, 0, 0, 2);	//change form badedit to normal mode
	w_reg_bit(VPU_DAE_WRAP_CTRL, 0, 0, 1);	//change frc me frm_start to hold-lint mode
	if (prm_top->game_mode_n2m == 1) {
		// wr(FRC_DPSS_TBC_MUX_DOUT_SEL, 0x88883088);	//tbc mux, vdin->me->mc->vpp
		//w_reg_bit(FRC_REG_TOP_CTRL7, 0x40000,0,20); //todo 1:2
		w_reg_bit_vc(VDIN_TOP_MISC, 2, 10, 2);
	} else {
		w_reg_bit_vc(VDIN_TOP_MISC, 0, 10, 2);  // game film
	}
	cfg_dpss_gmd_phs_lut(prm_top->frc_ratio, 1);	//set phase ini

	//change inp-tbc-ctrl frm_start from auto-config to reg-config
	if (prm_top->sw_buf_rls_en == 1)
		w_reg_bit(FRC_INP_HOLD_CTRL, 1, 24, 1);
}

void hw_dpss_dpe_game_info_cfg(struct PRM_DPSS_TOP *prm_top, bool obuf_rdy)
{
	u32 data32;
	u32 dpe_pre_pixl_buf;
	u32 dpe_cur_pixl_buf;
	u32 dpe_plogo_buf;
	u32 dpe_clogo_buf;
	u32 dpe_intp_phs;
	u32 dpe_byp_en;
	u32 dpe_mvlogo_buf;
	u32 dpe_mv_cur_frm_idx;
	u32 dpe_image_cur_frm_idx;
	u32 dpe_image_pre_frm_idx;

	u32 mc_inp_body_ybuf_addr[2];
	u32 mc_inp_body_cbuf_addr[2];
	u32 mc_inp_head_ybuf_addr;
	u32 mc_inp_head_cbuf_addr;

	u32 mc_inp_head_ybuf_step;
	u32 mc_inp_head_cbuf_step;

	u32 mc_pix_logo_buf;
	u32 mc_blk_logo_buf;
	u32 mc_vpmc_mv_buf;

	u32 mc_pix_logo_step;
	u32 mc_blk_logo_step;
	u32 mc_vpmc_mv_step;
	u32 mc_ibuf_vld;
	u32 game_mode_ntm;

	u32 mc_luma0_rdmif_baddr0;
	u32 mc_luma0_rdmif_baddr1;
	u32 mc_luma1_rdmif_baddr0;
	u32 mc_luma1_rdmif_baddr1;

	u32 mc_chrm0_rdmif_baddr0;
	u32 mc_chrm0_rdmif_baddr1;
	u32 mc_chrm1_rdmif_baddr0;
	u32 mc_chrm1_rdmif_baddr1;

	u32 ip_logo0_rdmif_baddr;
	u32 ip_logo1_rdmif_baddr;
	u32 dpe_melogo_baddr;
	u32 dpe_vpmc_mv_baddr;

	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;

	if (!pchip_st || !obuf_rdy)
		return;

	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;

	data32		  = rd(DPSS_FRC_MC_IUFF_STATUS);
	mc_ibuf_vld	  = (data32 >> 4) & 0x1;
	game_mode_ntm = (rd(FRC_DPSS_LLM) >> 2) & 0x1;

	data32			 = rd(FRC_DPSS_DISP_BUFF_INFO_0);
	dpe_pre_pixl_buf = (data32 >> 2) & 0xf;
	dpe_cur_pixl_buf = (data32 >> 8) & 0xf;

	dpe_plogo_buf		 = (data32 >> 14) & 0xf;
	dpe_clogo_buf		 = (data32 >> 18) & 0xf;
	dpe_intp_phs		 = (mc_ibuf_vld) ? (data32 >> 22) & 0xff : 0;
	dpe_byp_en			 = (data32 >> 30) & 0x1;

	if (pchip_st && (pchip_st->state_st.mc_bypass || pchip_st->state_st.force_mc_phase0))
		dpe_intp_phs = 0;

	state_st->dpe_ready = true;
	game_st->mc_idx_pre = dpe_pre_pixl_buf;
	game_st->mc_idx_cur = dpe_cur_pixl_buf;
	pr_frc(1, "dpe_pre_pixl_buf=%d, dpe_cur_pixl_buf=%d\n",
		dpe_pre_pixl_buf, dpe_cur_pixl_buf);

	pr_frc(1, "display buff info: %x\n", data32);
	pr_frc(1, "dpe_plogo_buf        = %#x\n", dpe_plogo_buf);
	pr_frc(1, "dpe_clogo_buf        = %#x\n", dpe_clogo_buf);
	pr_frc(1, "dpe_intp_phs         = %#x\n", dpe_intp_phs);

	data32				  = rd(FRC_DPSS_DISP_BUFF_INFO_1);
	dpe_mvlogo_buf		  = (data32 >> 0) & 0xf;
	dpe_mv_cur_frm_idx	  = dpe_mvlogo_buf;
	dpe_image_cur_frm_idx = dpe_cur_pixl_buf;
	dpe_image_pre_frm_idx = dpe_pre_pixl_buf;
	pr_frc(1, "dpe_mv_cur_frm_idx      = %#x\n", dpe_mv_cur_frm_idx);

	bool mc_mif_reg_mode = (rd(DPSS_DPE_MC_MIF_CTRL0) >> 2) & 0x1;
	u32	 dpe_pixl_buf_idx0 =
		 mc_mif_reg_mode && dpe_intp_phs <= 64 ? dpe_cur_pixl_buf : dpe_pre_pixl_buf;
	u32 dpe_pixl_buf_idx1 =
		mc_mif_reg_mode && dpe_intp_phs <= 64 ? dpe_pre_pixl_buf : dpe_cur_pixl_buf;

	u32 src0_fbuf_yaddr[2];
	u32 src0_fbuf_caddr[2];

	w_reg_bit(DPSS_DPE_INTF_CTRL2, 0, 4, 2);

	src0_fbuf_yaddr[0]		 = rd(DPSS_SRC0_FBUF_YADDR0 + dpe_pixl_buf_idx0);
	src0_fbuf_caddr[0]		 = rd(DPSS_SRC0_FBUF_CADDR0 + dpe_pixl_buf_idx0);
	src0_fbuf_yaddr[1]		 = rd(DPSS_SRC0_FBUF_YADDR0 + dpe_pixl_buf_idx1);
	src0_fbuf_caddr[1]		 = rd(DPSS_SRC0_FBUF_CADDR0 + dpe_pixl_buf_idx1);
	mc_inp_body_ybuf_addr[0] = src0_fbuf_yaddr[0];
	mc_inp_body_cbuf_addr[0] = src0_fbuf_caddr[0];
	mc_inp_body_ybuf_addr[1] = src0_fbuf_yaddr[1];
	mc_inp_body_cbuf_addr[1] = src0_fbuf_caddr[1];
	mc_inp_head_ybuf_addr = 0;
	mc_inp_head_cbuf_addr = 0;
	mc_inp_head_ybuf_step = 0;
	mc_inp_head_cbuf_step = 0;

	mc_pix_logo_buf = rd(DPSS_SRC0_PIX_LOGO_ADDR);
	mc_blk_logo_buf = rd(DPSS_SRC0_VP_MC_LOGO_ADDR);
	mc_vpmc_mv_buf	= rd(DPSS_SRC0_VP_MC_MV_ADDR);

	mc_pix_logo_step = rd(DPSS_SRC0_PIX_LOGO_STEP);
	mc_blk_logo_step = rd(DPSS_SRC0_VP_MC_LOGO_STEP);
	mc_vpmc_mv_step	 = rd(DPSS_SRC0_VP_MC_MV_STEP);

	//=====================================================================================////
	// dpe input data
	//=====================================================================================////
	mc_luma0_rdmif_baddr0 = mc_inp_body_ybuf_addr[0] << 5;
	if (game_mode_ntm)
		mc_luma0_rdmif_baddr1 = prm_top->src0_head_yaddr[dpe_pixl_buf_idx0];
	else
		mc_luma0_rdmif_baddr1 = mc_inp_head_ybuf_addr +
			mc_inp_head_ybuf_step * dpe_pixl_buf_idx0;

	mc_luma1_rdmif_baddr0 = mc_inp_body_ybuf_addr[1] << 5;
	if (game_mode_ntm)
		mc_luma1_rdmif_baddr1 = prm_top->src0_head_yaddr[dpe_pixl_buf_idx1];
	else
		mc_luma1_rdmif_baddr1 = mc_inp_head_ybuf_addr +
			mc_inp_head_ybuf_step * dpe_pixl_buf_idx1;

	mc_chrm0_rdmif_baddr0 = mc_inp_body_cbuf_addr[0] << 5;
	mc_chrm0_rdmif_baddr1 =
		mc_inp_head_cbuf_addr + mc_inp_head_cbuf_step * dpe_pixl_buf_idx0;

	mc_chrm1_rdmif_baddr0 = mc_inp_body_cbuf_addr[1] << 5;
	mc_chrm1_rdmif_baddr1 =
		mc_inp_head_cbuf_addr + mc_inp_head_cbuf_step * dpe_pixl_buf_idx1;
	if (prm_top->dpss_mode == DPSS_FRC_MODE) {
		mc_luma0_rdmif_baddr1 = prm_top->src0_head_yaddr[dpe_pixl_buf_idx0];
		mc_luma0_rdmif_baddr0 = prm_top->src0_fbuf_yaddr[dpe_pixl_buf_idx0];
		mc_chrm0_rdmif_baddr1 = prm_top->src0_head_caddr[dpe_pixl_buf_idx0];
		mc_chrm0_rdmif_baddr0 = prm_top->src0_fbuf_caddr[dpe_pixl_buf_idx0];
		mc_luma1_rdmif_baddr1 = prm_top->src0_head_yaddr[dpe_pixl_buf_idx1];
		mc_luma1_rdmif_baddr0 = prm_top->src0_fbuf_yaddr[dpe_pixl_buf_idx1];
		mc_chrm1_rdmif_baddr1 = prm_top->src0_head_caddr[dpe_pixl_buf_idx1];
		mc_chrm1_rdmif_baddr0 = prm_top->src0_fbuf_caddr[dpe_pixl_buf_idx1];
	}
	ip_logo0_rdmif_baddr = mc_pix_logo_buf + dpe_plogo_buf * mc_pix_logo_step;
	ip_logo1_rdmif_baddr = mc_pix_logo_buf + dpe_clogo_buf * mc_pix_logo_step;
	dpe_melogo_baddr	 = mc_blk_logo_buf + dpe_mvlogo_buf * mc_blk_logo_step;
	dpe_vpmc_mv_baddr	 = mc_vpmc_mv_buf + dpe_mvlogo_buf * mc_vpmc_mv_step;

	pr_frc(1, "%s mc_luma0_rdmif_baddr1= %x\n", __func__, mc_luma0_rdmif_baddr1);
	pr_frc(1, "%s mc_luma0_rdmif_baddr0= %x\n", __func__, mc_luma0_rdmif_baddr0);
	pr_frc(1, "%s mc_chrm0_rdmif_baddr1= %x\n", __func__, mc_chrm0_rdmif_baddr1);
	pr_frc(1, "%s mc_chrm0_rdmif_baddr0= %x\n", __func__, mc_chrm0_rdmif_baddr0);
	pr_frc(1, "%s mc_luma1_rdmif_baddr1= %x\n", __func__, mc_luma1_rdmif_baddr1);
	pr_frc(1, "%s mc_luma1_rdmif_baddr0= %x\n", __func__, mc_luma1_rdmif_baddr0);
	pr_frc(1, "%s mc_chrm1_rdmif_baddr1= %x\n", __func__, mc_chrm1_rdmif_baddr1);
	pr_frc(1, "%s mc_chrm1_rdmif_baddr0= %x\n", __func__, mc_chrm1_rdmif_baddr0);

	pr_frc(1, "%s ip_logo0_rdmif_baddr = %x\n", __func__, ip_logo0_rdmif_baddr);
	pr_frc(1, "%s ip_logo1_rdmif_baddr = %x\n", __func__, ip_logo1_rdmif_baddr);
	pr_frc(1, "%s dpe_melogo_baddr     = %x\n", __func__, dpe_melogo_baddr);
	pr_frc(1, "%s dpe_vpmc_mv_baddr    = %x\n", __func__, dpe_vpmc_mv_baddr);

	////==========================================================////
	//// dpe input data
	////==========================================================////

	u32 mc_use_tbc_addr = rd(DPSS_TOP_APB_TBC_SEL_CTRL) & 0x1;

	if (mc_use_tbc_addr == 0) {
		pr_frc(1, "MC use driver config\n");

		wr(DPSS_DPE_MC_DIN_LUMA0_BADDR0, mc_luma0_rdmif_baddr0);
		wr(DPSS_DPE_MC_DIN_LUMA0_BADDR1, mc_luma0_rdmif_baddr1);

		wr(DPSS_DPE_MC_DIN_LUMA1_BADDR0, mc_luma1_rdmif_baddr0);
		wr(DPSS_DPE_MC_DIN_LUMA1_BADDR1, mc_luma1_rdmif_baddr1);

		wr(DPSS_DPE_MC_DIN_CHRM0_BADDR0, mc_chrm0_rdmif_baddr0);
		wr(DPSS_DPE_MC_DIN_CHRM0_BADDR1, mc_chrm0_rdmif_baddr1);

		wr(DPSS_DPE_MC_DIN_CHRM1_BADDR0, mc_chrm1_rdmif_baddr0);
		wr(DPSS_DPE_MC_DIN_CHRM1_BADDR1, mc_chrm1_rdmif_baddr1);
		if (prm_top->dpss_mode == DPSS_FRC_MODE &&
			pchip_st->state_st.compr_sel != DDR_MIF) {
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC0) +
				VFCD_AFBC_HEAD_BADDR, mc_luma0_rdmif_baddr1);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC0) +
				VFCD_AFBC_BODY_BADDR, mc_luma0_rdmif_baddr0);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC0) +
				VFCD_AFRC_CHRM_HEAD_BADDR, mc_chrm0_rdmif_baddr1);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC0) +
				VFCD_AFRC_CHRM_BODY_BADDR, mc_chrm0_rdmif_baddr0);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC1) +
				VFCD_AFBC_HEAD_BADDR, mc_luma1_rdmif_baddr1);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC1) +
				VFCD_AFBC_BODY_BADDR, mc_luma1_rdmif_baddr0);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC1) +
				VFCD_AFRC_CHRM_HEAD_BADDR, mc_chrm1_rdmif_baddr1);
			wr_vc(get_vfcd_regs_ofst(DPSS_RMIF_MC1) +
				VFCD_AFRC_CHRM_BODY_BADDR, mc_chrm1_rdmif_baddr0);
			pr_frc(1, "MC vfcd afbc/afrc config\n");
		}

		wr(DPSS_DPE_MC_DIN_LOGO_BADDR0, ip_logo0_rdmif_baddr);
		wr(DPSS_DPE_MC_DIN_LOGO_BADDR1, ip_logo1_rdmif_baddr);
		wr(DPSS_DPE_MC_DIN_MELG_BADDR1, dpe_melogo_baddr);
		wr(DPSS_DPE_MC_DIN_MV_BADDR1, dpe_vpmc_mv_baddr);
		w_reg_bit(DPSS_DPE_MC_DIN_FRM_IDX0, dpe_image_pre_frm_idx, 8, 4);
		w_reg_bit(DPSS_DPE_MC_DIN_FRM_IDX0, dpe_image_cur_frm_idx, 4, 4);
		w_reg_bit(DPSS_DPE_MC_DIN_FRM_IDX0, dpe_mv_cur_frm_idx, 0, 4);
		// w_reg_bit(DPSS_DPE_MC_CTRL0,dpe_intp_phs,20,8);
		if (dpe_intp_phs == 0x0)
			w_reg_bit(DPSS_DPE_MC_PHASE, dpe_intp_phs, 0, 8);
		else if (dpe_intp_phs == 0x40) // for game frc deblur
			w_reg_bit(DPSS_DPE_MC_PHASE, game_st->game_deblur, 0, 8);

		dpss_dpe_dbg_cfg();
	} else {
		pr_frc(1, "MC use tbc config\n");
	}

	bool cut_win_en = prm_top->cut_win_en;
	u32 get_pix_logo_mode;
	struct frc_chip_st *pchip = dpss_get_frc_st();

	if (unlikely(!pchip)) {
		DBG_ERR("dpe cfg null pointer: pchip is NULL\n");
		return;
	}

	struct PRM_INTF_TYPE *pre_logo_rmif = &pchip->pre_logo_rmif;
	struct PRM_INTF_TYPE *cur_logo_rmif = &pchip->cur_logo_rmif;
	struct PRM_INTF_TYPE *mv_rmif = &pchip->mv_rmif;
	struct PRM_INTF_TYPE *me_logo_rmif = &pchip->me_logo_rmif;

	memset((void *)(pre_logo_rmif), 0, sizeof(struct PRM_INTF_TYPE));
	memset((void *)(cur_logo_rmif), 0, sizeof(struct PRM_INTF_TYPE));
	memset((void *)(mv_rmif), 0, sizeof(struct PRM_INTF_TYPE));
	memset((void *)(me_logo_rmif), 0, sizeof(struct PRM_INTF_TYPE));

	pre_logo_rmif->burst_len = 2;   // 1: burst4, 2: brst8, 3: burst16
	cur_logo_rmif->burst_len = 2;
	mv_rmif->burst_len		= 2;
	me_logo_rmif->burst_len	= 2;
	if (cut_win_en) {
		get_pix_logo_mode = rd(FRC_MC_LOGO_OPTION);
		pre_logo_rmif->src_baddr[0] =
			get_pix_logo_mode == 2 ? ip_logo1_rdmif_baddr : ip_logo0_rdmif_baddr;
		cur_logo_rmif->src_baddr[0] =
			get_pix_logo_mode == 1 ? ip_logo0_rdmif_baddr : ip_logo1_rdmif_baddr;
		mv_rmif->src_baddr[0]	  = dpe_vpmc_mv_baddr;
		me_logo_rmif->src_baddr[0] = dpe_melogo_baddr;

		cfg_mc_sub_rdmif(pre_logo_rmif, 0, 1);
		cfg_mc_sub_rdmif(cur_logo_rmif, 1, 1);
		cfg_mc_sub_rdmif(mv_rmif, 2, 1);
		cfg_mc_sub_rdmif(me_logo_rmif, 3, 1);
	}
}

int pvpp_display_frc_game(struct vframe_s *vfm,
			struct pvpp_dis_frc_para_in_s *in_para,
			void *out_para)
{
	int ret = 0;
	//struct pvpp_dis_frc_para_in_s *in;
	//static int last_x, last_v;
	enum EPVPP_FRC_API_MODE mode;
	enum EPVPP_DISPLAY_FRC_MODE display_mode;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	bool is_vd1_link = false;

	if (!vfm || !pchip_st)
		return ret;

	if (!in_para) {
		dbg_h1("%s: in_para is null\n", __func__);
		return ret;
	}

	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;

	if (!state_st->dpss_reg || !state_st->dpe_ready)
		return ret;

	is_vd1_link = is_vd1_link_state();

	// if (is_vd1_link && state_st->need_switch_to_vd1)
		// state_st->need_switch_to_vd1 = false;

	if (!enable_mc_link && state_st->mc_set_phase0) {
		state_st->is_frc_vpp_link = 0;
		dbg_f1("\tret:0 enable_mc_link:%d mc_set_phase0:%d\n",
				enable_mc_link,
				state_st->mc_set_phase0);
		return ret;
	}
	if (state_st->need_disable_mc_link || !game_st->mc_link_en) {
		state_st->is_frc_vpp_link = 0;
		return ret;
	}
	if (state_st->unformat_bypass &&
		state_st->special_format == 1) {
		state_st->is_frc_vpp_link = 0;
		dbg_f1("\tret:0 unformat_bypass:%d special_format:%d\n",
				state_st->unformat_bypass,
				state_st->special_format);
		return ret;
	}

	// if (game_st->mc_need_byp_en)
		// return ret;

	//get_nr_buf_idx(vfm, state_st);
	//frc_cut_win_check(&in_para->win, vfm);
	if (dpss_dae_frm_cnt_src0 <= state_st->enable_frclink_cnt) {
		dbg_h1("\tret:0 dae0_cnt:%d link_cnt:%d\n", dpss_dae_frm_cnt_src0,
			state_st->enable_frclink_cnt);
		return ret;
	}

	mode = in_para->link_mode;
	display_mode = in_para->dmode;
	if (in_para) {
		dbg_h1("%s in_para win:size(%d,%d),start(%d,%d),end(%d,%d), orig(%d,%d)\n",
			__func__,
			in_para->win.x_size, in_para->win.y_size,
			in_para->win.x_st, in_para->win.y_st,
			in_para->win.x_end, in_para->win.y_end,
			in_para->win.orig_w, in_para->win.orig_h);
		dbg_h1("%s in_para vinfo:size(%d,%d)(%d,%d),start(%d,%d),end(%d,%d)\n",
			__func__,
			in_para->vinfo.width, in_para->vinfo.height,
			in_para->vinfo.x_d_size, in_para->vinfo.y_d_size,
			in_para->vinfo.x_d_st, in_para->vinfo.y_d_st,
			in_para->vinfo.x_d_end, in_para->vinfo.y_d_end);

		if (in_para->vinfo.x_d_size * in_para->vinfo.y_d_size <
			in_para->vinfo.width * in_para->vinfo.height && dpss_game_liter_win_ctl) {
			//dbg_h1("%s: litter_win bypass game frc\n", __func__);
			state_st->is_frc_vpp_link = 0;
			game_st->mc_need_byp_en = true;
			frc_cut_win_chk_2_step(&in_para->win, vfm);
			frc_cut_win_set_2_step(&in_para->win, vfm);
			return ret;
		}
	}

	if (display_mode == EPVPP_DISPLAY_MODE_FRC_BYPASS) {
		if (state_st->is_frc_vpp_link) {
			// state_st->need_switch_to_vd1 = true;
			state_st->is_frc_vpp_link = 0;
			state_st->have_update_vfcd = 0;
			dbg_f1("%s bypass frc\n", __func__);
		}
		if (is_vd1_link)
			w_reg_bit(DPSS_DPE_MC_START_CTRL, 3, 0, 2);
		ret = 0;
	} else if (display_mode == EPVPP_DISPLAY_MODE_FRC) {
		if (!state_st->is_frc_vpp_link) {
			state_st->is_frc_vpp_link = 1;
			state_st->have_update_vfcd = 1;
			state_st->mc_set_phase0 = false;
			wr(DPSS_DPE_MC_TOP_RESET, BIT_25); // RESET BIT 25
			w_reg_bit(DPSS_DPE_MC_START_CTRL, 2, 0, 2);
			hw_mc_vfcd_cfg_update();
			state_st->mc_bypass = true;
			state_st->mc_bypass_cnt = dpss_dbg_mc_byp_cnt & 0xffff;
			frc_set_mc_bypass(1);
			dbg_f1("%s enable frc\n", __func__);
		}
		hw_mc_reverse_update();
		frc_cut_win_chk_2_step(&in_para->win, vfm);
		frc_cut_win_set_2_step(&in_para->win, vfm);
		check_readback_reg(BIT_0);
		check_readback_reg(BIT_5);
		ret = 1;
	}
	check_readback_reg(BIT_1);
	check_readback_reg(BIT_2);
	check_readback_reg(BIT_3);
	check_readback_reg(BIT_4);
	return ret;
}

void pre_vs_game(void)
{
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_game_state_s *game_st;
	u32 ro_disp_info_0;
	bool src0_disp_obuf_rdy = 0;
	unsigned int dpss_frc_vpp_link;
	// unsigned int mc_ibuf_stats = rd(DPSS_FRC_MC_IUFF_STATUS);
	unsigned int pre_idx, cur_idx;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct frc_interrupt_s *frc_int_st;
	u32 dae_frm_phs;
	u32 dpe_intp_phs;
	bool mc_ibuf_vld;
	bool is_vd1_link;
	bool manual_disable_link = false;
	bool phs_swth = false;
	u64 timestamp = sched_clock();
	u32 frc_dst_buf;
	static u32 cur_idx_last;

	pchip_st = dpss_get_frc_st();

	if (!pchip_st || !pchip_st->state_st.frc_en)
		return;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data) {
		DBG_ERR("irq_pre_vsync  dpss_frc fw_data is null\n");
		return;
	}
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	frc_int_st = &state_st->frc_int_st;
	frc_top = &pfw_data->frc_top_type;

	/*update inp_irq time*/
	timestamp = div64_u64(timestamp, 1000);
	frc_int_st->pre_vsync_duration = timestamp - frc_int_st->pre_vsync_timestamp;
	frc_int_st->pre_vsync_timestamp = timestamp;
	frc_int_st->pre_vsync_cnt++;
	// w_reg_bit(VPU_DAE_WRAP_DI, 1, 22, 1);

	// dpss_frc_check_reg_stats();
	dbg_h2("irq_pre_vsync start %d\n", frc_int_st->pre_vsync_cnt);
	dpss_frc_vpp_link = rd(FRC_DPSS_VPP_LINK);
	src0_disp_obuf_rdy = state_st->src0_disp_obuf_rdy;

	if (dpss_frc_vpp_link)
		frc_undone_check();

	if (src0_disp_obuf_rdy && dpss_frc_vpp_link) {
		w_reg_bit(FRC_DAE_SW_CTRL0, 1, 25, 1);
		cfg_dpss_done_trigger(FRC_DST_DONE);	//last frame
	}
	frc_dst_buf = rd(DPSS_FRC_DST_BUFF_STATUS) & 0xf;
	dbg_f2("frc_dst_buf pre = %d\n", frc_dst_buf);

	check_dpss_frc_status();
	dpss_pre_vs_reg_monitor();
	src0_disp_obuf_rdy = disp_obuf_trigger(FRC_DST_DONE);
	dbg_h2("src0_disp_obuf_rdy_cur: %d\n", src0_disp_obuf_rdy);

	dae_frm_phs = (rd(FRC_DPSS_DISP_BUFF_INFO_1) >> 12) & 0x1;

	state_st->src0_disp_obuf_rdy = src0_disp_obuf_rdy;
	frc_ocnt_status = src0_disp_obuf_rdy;
	ro_disp_info_0 = rd(FRC_DPSS_DISP_BUFF_INFO_0);
	pre_idx = (ro_disp_info_0 >> 2) & 0xf;
	cur_idx = (ro_disp_info_0 >> 8) & 0xf;
	if (src0_disp_obuf_rdy) {
		if (cur_idx_last == pre_idx)
			phs_swth = true;
		cur_idx_last = cur_idx;
		dbg_f2("ro_disp_info_0:%#x pre_idx/cur_idx:%x %x, phs_swth=%d, cur_last=%x\n",
			ro_disp_info_0, pre_idx, cur_idx, phs_swth, cur_idx_last);
	}

	is_vd1_link = is_vd1_link_state();
	if (!enable_mc_link && !is_vd1_link)
		manual_disable_link = true;

	hw_dpss_dpe_game_info_cfg(prm_top, src0_disp_obuf_rdy);
	if (src0_disp_obuf_rdy && frc_top->fw_pause == 0 &&
		pfw_data->pre_vsync_irq_handler && (dpss_dbg_irq_ko & C_BIT0))
		pfw_data->pre_vsync_irq_handler(pfw_data);

	if (state_st->mc_bypass || manual_disable_link) {
		wr(DPSS_DPE_MC_PHASE, 0);
		dbg_f2("set mc phase 0 (mcbypass:%d, disable_link:%d)\n",
			state_st->mc_bypass, manual_disable_link);
		state_st->mc_set_phase0 = true;
	}

	mc_ibuf_vld = (rd(DPSS_FRC_MC_IUFF_STATUS) >> 4) & 0x1;
	dpe_intp_phs = mc_ibuf_vld ? (rd(FRC_DPSS_DISP_BUFF_INFO_0) >> 22) & 0xff : 0;

	if (state_st->cut_pre_mc_work == 1) {
		wr(DPSS_DPE_MC_PHASE, 0);
		dbg_f2("only for cut set phase0)\n");
		state_st->cut_pre_mc_work = 0;
	}

	if (state_st->mc_bypass && phs_swth && state_st->have_update_vfcd &&
		!state_st->mc_bypass_always && frc_top->memc_enable) {
		if (state_st->mc_bypass_cnt) {
			dbg_f2("mc_bypass_cnt = %d\n", state_st->mc_bypass_cnt);
			state_st->mc_bypass_cnt--;
		} else {
			frc_set_mc_bypass(0);
			state_st->mc_bypass = false;
			dbg_f2("mc bypass set 0\n");
		}
	}

	dbg_f2("mc_intp_phs=%x, mc_phase=%x, mc_ibuf_vld=%d, mc_bypass:%d\n",
		dpe_intp_phs, rd(DPSS_DPE_MC_PHASE), mc_ibuf_vld, state_st->mc_bypass);

	//don't add  logic after triggle function,add by fxj
	// hw_cfg_dpss_mc_pre_triggle();
	if (game_st->mc_need_byp_en) {
		frc_set_mc_bypass(1);
		game_st->mc_need_byp_en = false;
		dbg_f2("game mode mc bypass set 1\n");
	}

	w_reg_bit(DPSS_DPE_MC_START_CTRL, 1, 30, 1); //mc pre trig

#ifdef USE_FRC_PRE_VS_RDMA
	// dpss_rdma_auto_wr_reg(reg, val + idx);
	DPSS_RDMA_WR_PRE_VS(FRC_REG_TOP_RESERVE0, frc_int_st->pre_vsync_cnt);
	dpss_rdma_auto_wr_tri(1);

#endif
	if (pchip_st->dbg_st.ctrl_dbg.reg_tab_pr_en & 0x1)
		frc_dbg_read_table_value();
}

void display_game(void)
{
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	bool src0_disp_obuf_rdy;
	bool phs_swth;
	u64 timestamp = sched_clock();
	// struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct frc_interrupt_s *frc_int_st;
	u32 ro_disp_info;
	u32 mc_ibuf_rdy = 0;

	pchip_st = dpss_get_frc_st();

	if (!pchip_st || !pchip_st->state_st.frc_en)
		return;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data) {
		DBG_ERR("irq_pre_vsync  dpss_frc fw_data is null\n");
		return;
	}
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	frc_int_st = &state_st->frc_int_st;
	frc_top = &pfw_data->frc_top_type;

	/*update inp_irq time*/
	timestamp = div64_u64(timestamp, 1000);
	frc_int_st->frc_vsync_duration = timestamp - frc_int_st->frc_vsync_timestamp;
	frc_int_st->frc_vsync_timestamp = timestamp;
	frc_int_st->frc_vsync_cnt++;

	dpss_vsync_reg_monitor();
	if (frc_ocnt_status)
		dpss_disp0_frm_cnt++;

	src0_disp_obuf_rdy = disp_obuf_trigger(FRC_DST_DONE);
	ro_disp_info = rd(FRC_DPSS_DISP_BUFF_INFO_0);
	mc_ibuf_rdy = (rd(DPSS_FRC_MC_IUFF_STATUS) >> 4) & 0x1;
	state_st->pre_idx = state_st->cur_idx;
	if (mc_ibuf_rdy == 1)
		state_st->cur_idx = (ro_disp_info >> 2) & 0xf;
	phs_swth = state_st->pre_idx != state_st->cur_idx;

	if (phs_swth && src0_disp_obuf_rdy) {
		dbg_h2("now mc rls pre_idx: %d\n", state_st->pre_idx);
		w_reg_bit(DPSS_FNR_SW_DRV_CTRL1, state_st->pre_idx, 4, 4);
		w_reg_bit(DPSS_FNR_SW_DRV_CTRL0, 1, 1, 1);
		// if (prm_top->dpss_mode == DPSS_FRC_MODE)
		dpss_tsk_m_wake(2); // recycle buf
	}

	if (frc_top->fw_pause == 0 && (dpss_dbg_irq_ko & C_BIT4)) {
		if (pfw_data->vsync_irq_handler)
			pfw_data->vsync_irq_handler(pfw_data);
	}
	if (state_st->is_frc_vpp_link) {
		hw_cfg_dpss_mc_triggle();
		dbg_h2("vsync, trigger mc\n");
	}

	if (game_st->video_mute_en &&
		(dpss_disp0_frm_cnt > game_st->video_mute_cnt ||
		frc_int_st->frc_vsync_cnt > 100)) {
		set_video_mute(FRC_MUTE_SET, false);
		game_st->video_mute_en = false;
		dbg_h2("video unmute cnt %d\n", game_st->video_mute_cnt);
	}

	dbg_h2("vsync disp_done_int_cnt=%d\tvsync_cnt=%d\n",
		dpss_disp0_frm_cnt, frc_int_st->frc_vsync_cnt);

#ifdef USE_FRC_VS_RDMA
	// dpss_rdma_auto_wr_reg(reg, val + idx);
	DPSS_RDMA_WR_VS(FRC_REG_TOP_RESERVE13, dpss_disp0_frm_cnt);
	DPSS_RDMA_WR_BIT_VS(FRC_REG_TOP_RESERVE14, dpss_disp0_frm_cnt, 16, 16);
	DPSS_RDMA_WR_BIT_VS(FRC_REG_TOP_RESERVE14, dpss_disp0_frm_cnt + 1, 0, 16);
	// dpss_rdma_auto_wr_tri(2);
#endif
}

void dae0_game(void)
{
	// unsigned int frc_reg_top_reserve0 = rd(FRC_REG_TOP_RESERVE0);
	//unsigned int badedit_en = frc_reg_top_reserve0&0x1;
	//unsigned int memc_link_en = (frc_reg_top_reserve0>>1)&0x1;
	unsigned int start_mode;
	unsigned int inp_cnt = rd(FRC_REG_INPUT_FUL_IDX);
	u32 dae_out_fid = rd(FRC_REG_OUT_FID);
	u32 pre_fid;
	u32 cur_fid;
	u32 nxt_fid;
	u32 phs_swth;
	// u32 tmpseg;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	struct frc_interrupt_s *frc_int_st;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct PRM_DPSS_DAE *prm_dae = prm_dpss_dae;
	u64 timestamp = sched_clock();

	//unsigned int pvsync_intr_en = rd(FRC_REG_TOP_RESERVE2);

	enum DPSS_FILM_MODE dae_film_mode =
		(enum DPSS_FILM_MODE)(rd(FRC_FRC_DAE_STATUS) & 0xff);

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return;

	game_st = &pchip_st->game_st;
	state_st = &pchip_st->state_st;
	frc_int_st = &state_st->frc_int_st;
	frc_top = &pfw_data->frc_top_type;

	/*update inp_irq time*/
	timestamp = div64_u64(timestamp, 1000);
	frc_int_st->dae0_duration = timestamp - frc_int_st->dae0_timestamp;
	frc_int_st->dae0_timestamp = timestamp;

	// frc_int_st->dae0_int_cnt++;

	// u32 frc_stats = rd(DPSS_FRC_PROC_STATUS);
	dbg_h2("irq_dae0: yline_sync: %#X, cline_sync:%#X\r\n",
		rd(VPU_DAE_WRAP_LLM_RO), rd(VPU_DAE_WRAP_LLM_R1));

	pre_fid = (dae_out_fid >> 16) & 0xf;
	cur_fid = (dae_out_fid >> 12) & 0xf;
	nxt_fid = rd(FRC_DAE_IN_FRM_IDX) & 0xf;
	phs_swth = (dae_out_fid >> 20) & 0x1;
	if (dpss_slt_mode)
		w_reg_bit(FRC_ME_CMV_CTRL, 1, 31, 1);
	dpss_dae0_reg_monitor();
	dbg_h2("phs_swth=%d,pre_fid = %d,cur_fid = %d,nxt_fid= %d\r\n",
	       phs_swth, pre_fid, cur_fid, nxt_fid);

	dbg_h2("inp_cnt = %d frc_dae_cnt = %d dpss_dae_frm_cnt_src0 = %d\n",
			inp_cnt, frc_int_st->dae0_int_cnt, dpss_dae_frm_cnt_src0);

	dbg_h2("DAE (dae_in_idx(80a3):%d,dae_idx(80a4):%d,fbuf_dae_idx(83e8):%d,sw_dae_cnt:%d)\n",
		rd(FRC_DAE_IN_FRM_IDX), rd(FRC_DAE_FRM_IDX),
		rd(DPSS_FBUF_DAE_FRM_IDX), frc_int_st->dae0_int_cnt);
	dbg_h2("DAE (stats:%d, film:%d)\n",
		rd(DPSS_FRC_DAE_BUF_STATUS), dae_film_mode);
	dpss_dae_frm_cnt_src0++;
	prm_top->frame_count = dpss_dae_frm_cnt_src0;

	if (pfw_data->dae_irq_handler)
		prm_top->frc_no_alg_ko = 0;
	else
		prm_top->frc_no_alg_ko = 1;

	if (unlikely(game_st->game_dae_byp_en))
		hw_cfg_dpss_dae_frc(DAE_BYPS_MODE, prm_top, prm_dae);
	else
		hw_cfg_dpss_dae_frc(DAE_FRC_MODE, prm_top, prm_dae);

	if (!pfw_data->dae_irq_handler || frc_top->fw_pause == 1)
		prm_top->fw_en = 0;
	else
		prm_top->fw_en = 1;
	hw_config_dae_loop_tab(prm_top->frc_ratio, dae_film_mode, 0);
	//tmpseg = 0xA0A00000;
	//tmpseg |= ((rd(FRC_REG_FILM_PHS_1) >> 8) & 0xff) << 16;
	//wr(FRC_MC_SEVEN_FLAG_NUM13_NUM14_NUM15_NUM16, tmpseg);

	if (frc_top->fw_pause == 0 && pfw_data->dae_irq_handler &&
		(dpss_dbg_irq_ko & C_BIT12))
		pfw_data->dae_irq_handler(pfw_data);
	// hw_config_dae_loop_tab(prm_dpss_top.frc_ratio, dae_film_mode, 0);

	//don't add  logic after triggle function,add by fxj
	start_mode = rd(VPU_DAE_WRAP_CTRL) & 0x1;
	dbg_h2("dae0 start_mode = %d\n", start_mode);
	if (start_mode == 1)
		cfg_dae_triggle();
}

void venc_vrr_vdin(void)
{
	// static u32 enable;
	u32 vtotal, vmin_num, vmax_num, out_frm_rate;
	u32 encl_frc_ctrl, venc_vrr_ctrl, venc_vrr_adj_lmt, venc_vrr_ctrl_1;
	struct dpss_frc_fw_data_s *pfw_data;
	struct vinfo_s *vinfo;
	struct dpss_game_dly_s *dly_st;
	struct dpss_game_state_s *game_st;
	struct dpss_frc_top_type_s *frc_top;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data || !pchip_st)
		return;

	game_st = &pchip_st->game_st;
	dly_st = &game_st->dly_st;
	venc_vrr_ctrl = pchip_st->venc_vrr_ctrl;
	encl_frc_ctrl = pchip_st->encl_frc_ctrl;
	venc_vrr_adj_lmt = pchip_st->venc_vrr_adj_lmt;
	venc_vrr_ctrl_1 = pchip_st->venc_vrr_ctrl_1;
	frc_top = &pfw_data->frc_top_type;
	frc_top->game_mode = (game_st->game_film << 1) | game_st->game_n2m;
	prm_top->game_mode_n2m = frc_top->game_mode & 0x1;
	prm_top->game_mode_film = (frc_top->game_mode >> 1) & 0x1;

	vinfo = get_current_vinfo();
	if (vinfo)
		out_frm_rate = vinfo->sync_duration_num / vinfo->sync_duration_den;

	if (game_st->off_game_mode) {
		prm_top->game_mode_n2m  = 0;
		prm_top->game_mode_film = 0;
		game_st->off_game_mode = false;
	}

	dbg_h2("frc game_mode:%d->%d\n",
		frc_top->game_mode, (prm_top->game_mode_n2m | prm_top->game_mode_film));
	if (is_memc_game_enabled(prm_top)) {
		if (game_st->vrr_enabled == 1)
			return;
		if (aml_vrr_state()) { // vrr enable, delay enable game frc
			game_st->delay_enable_game_frc = true;
			game_st->delay_enable_cnt = dpss_dbg_delay_cnt;
			return;
		}
		game_st->vrr_enabled = 1;
		vtotal = vinfo->vtotal;
		dly_st->vtotal = vtotal;
		vmin_num = vtotal - dly_st->pre_dly - dly_st->vmin_num_adj;
		vmax_num = vtotal - dly_st->pre_dly + dly_st->vmax_num_adj;

		wr_vc(venc_vrr_ctrl,
			(1 & 0xf) << 30 |  // pls_vrr_clr
			(1 & 0xf) << 24 |  //cfg_vrr_frm_num
			(dly_st->vsp_dly & 0xffff) << 8 |  //cfg_vsp_dly_num
			(0 & 0xf) << 4 |        //cfg_vrr_frm_ths
			1 << 2 |                //cfg_vrr_vsp_en  vdin en
			(game_st->vrr_enabled & 0x1) << 1 |   //cfg_vrr_mode
			1                       //sel vdin
		);

		wr_vc(encl_frc_ctrl, vtotal << 16); //cfg_vrr_vtotal,cfg_frc_st_ln
		wr_vc(venc_vrr_adj_lmt, vmin_num << 16 | vmax_num);//cfg_vrr_min/max_vnum
		if (prm_top->game_mode_film)
			w_reg_bit_vc(venc_vrr_ctrl_1, 0x0, 4, 8); //film iofrm_num set 0
		else
			w_reg_bit_vc(venc_vrr_ctrl_1, 0x10, 4, 8); //cfg_iofrm_num 1:2

		w_reg_bit_vc(venc_vrr_ctrl_1, dly_st->pre_dly, 12, 16); //cfg_iofrm_num
		w_reg_bit_vc(venc_vrr_ctrl, 0, 30, 1);
		game_st->mc_need_byp_en = false;
		dbg_h2("game_frc enable : %d\n", game_st->vrr_enabled);
	} else if (prm_top->game_mode_film == 0 &&
		   prm_top->game_mode_n2m == 0) {
		if (game_st->vrr_enabled == 0)
			return;
		game_st->vrr_enabled = 0;
		wr_vc(venc_vrr_ctrl, (0 & 0xf) << 24 | //cfg_vrr_frm_num
			(0 & 0xffff) << 8 |     //cfg_vsp_dly_num
			(0 & 0xf) << 4 |        //cfg_vrr_frm_ths
			0 << 2 |                //cfg_vrr_vsp_en  vdin en
			(game_st->vrr_enabled & 0x1) << 1 |   //cfg_vrr_mode
			0                       //sel vdin
		);

		w_reg_bit_vc(venc_vrr_ctrl, 1, 30, 1); // clr vrr
		wr_vc(venc_vrr_adj_lmt, 0);
		wr_vc(encl_frc_ctrl, 0); //cfg_vrr_vtotal,cfg_frc_st_ln
		w_reg_bit_vc(venc_vrr_ctrl_1, 0x0, 4, 8);       //cfg_iofrm_num
		w_reg_bit_vc(venc_vrr_ctrl_1, 0x0, 12, 16);     //cfg_iofrm_num
		w_reg_bit_vc(VDIN_TOP_SIZE, 0, 16, 4);
		w_reg_bit_vc(VDIN_TOP_SIZE, 0, 20, 4);
		dbg_h2("game_frc enable : %d\n", game_st->vrr_enabled);
		//frc_top->game_mode = 0;
	}
}

void vsync_signal_to_game_frc(void)
{
	// static int delay_cnt;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;

	if (!pchip_st)
		return;

	game_st = &pchip_st->game_st;

	if (game_st->delay_enable_game_frc) {
		if (aml_vrr_state())
			return;
		if (game_st->delay_enable_cnt > 0)
			game_st->delay_enable_cnt--;

		if (game_st->delay_enable_cnt == 0) {
			venc_vrr_vdin();
			game_st->delay_enable_game_frc = false;
			dbg_h0("delay enable game frc ok\n");
		}
	}
}

void vdin_vrr_frc_proc(void)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st || pchip_st->chip < ID_T6W)
		return;

	dbg_h1("%s ------\n", __func__);

	state_st = &pchip_st->state_st;

	if (dpss_init_vrr)
		return;

	// game clr
	// w_reg_bit(VPU_DAE_WRAP_GMAE_MODE, 0xf, 4, 4); //4:7
	// w_reg_bit(VPU_DAE_WRAP_GMAE_MODE, 0x0, 4, 4);
	// w_reg_bit(DPSS_DPE_MC_TOP_RESET, 0xf, 11, 4);  //11:14
	// w_reg_bit(DPSS_DPE_MC_TOP_RESET, 0x0, 11, 4);
	// w_reg_bit(FRC_INP_RD_YLINE, 0xf, 20, 4);

	// venc_vrr_vdin();// init game
}

void vdin_game_frc_notify(struct game_frc_s *frc_data)
{
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_frc_fw_data_s *pfw_data;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	// struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pchip_st || !pfw_data)
		return;

	// state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	frc_top = &pfw_data->frc_top_type;

	if (!frc_data->vdin_stop_dec && game_st->vrr_enabled &&
		dpss_dbg_off_vrr_in_vdin) {
		dbg_h0("vdin stop dec\n");
		game_st->mc_need_byp_en = true; // byp mc and dis mc link
		w_reg_bit(FRC_MC_HW_CTRL0, 0, 4, 1); // dis olap mode
		frc_set_mc_bypass(1);
		w_reg_bit(DPSS_DPE_MC_START_CTRL, 1, 30, 1); //mc pre trig
		// if (frc_top->game_mode) {
		// game_st->off_game_mode = true;
		// venc_vrr_vdin();
		// }
	}
}

void rx_game_frc_notify(void)
{
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_frc_fw_data_s *pfw_data;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	// struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pchip_st || !pfw_data)
		return;

	// state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	frc_top = &pfw_data->frc_top_type;

	if (frc_top->game_mode) {
		// game_st->off_game_mode = true;
		// venc_vrr_vdin();
		dbg_h0("rx sig chg\n");
		game_st->mc_need_byp_en = true; // byp mc and dis mc link
	}
}

int vdin_get_game_frc_lock_st(void)
{
	u8 vrr_status;
	u32 vrr_val;
	static u8 stable_cnt;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;

	if (!pchip_st)
		return 0;

	game_st = &pchip_st->game_st;

	if (!game_st->pre_frames_en) { //dbg
		stable_cnt = 0;
		return 0;
	}
	vrr_val = rd_vc(pchip_st->venc_ro_vrr);
	vrr_status = (vrr_val >> 31) & 0x1;
	dbg_h0("vrr_val_ro:%x,\n", vrr_val);

	if (vrr_status == 1) {
		if (stable_cnt < 2)
			stable_cnt++;
	} else {
		stable_cnt = 0;
	}

	return (stable_cnt > 1) ? 1 : 0;
}
EXPORT_SYMBOL(vdin_get_game_frc_lock_st);

int dpss_get_game_lock_st(struct dpss_status *state)
{
	u8 vrr_status;
	u32 vrr_val;
	static u32 vrr_lock_cnt, vrr_en_cnt, unlock_cnt;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;

	if (!pchip_st)
		return 0;

	game_st = &pchip_st->game_st;
	vrr_val = rd_vc(pchip_st->venc_ro_vrr);

	if (!game_st->game_vrr_en) {
		state->game_mode = 0;
		state->game_frc_locked = 1;
		unlock_cnt = 0;
		return 0;
	}

	// dpss_game_frc_lock();
	if (game_st->need_switch_game_en) {
		vrr_en_cnt++;
		if (vrr_en_cnt > game_st->switch_game_cnt) {
			// venc_vrr_vdin();
			game_st->switch_game_en = true;
			vrr_en_cnt = 0;
			game_st->need_switch_game_en = false;
			dbg_h0("switch game mode to %d\n", state->game_mode);
		}
	}

	dbg_h0("vrr_val_ro:%x, vrr_lock_cnt:%d, vrr_en_cnt:%d\n",
		vrr_val, vrr_lock_cnt, vrr_en_cnt);
	vrr_status = (vrr_val >> 31) & 0x1;
	state->game_mode = game_st->game_n2m ? 0x1 :
					   game_st->game_film ? 0x2 : 0;

	if (vrr_status && game_st->vrr_enabled) {
		unlock_cnt = 0;
		vrr_lock_cnt++;
	} else {
		vrr_lock_cnt = 0;
		// re-lock
		if (game_st->vrr_reset_en && game_st->vrr_enabled) {
			unlock_cnt++;
			if (unlock_cnt >= game_st->vrr_reset_cnt) {
				unlock_cnt = 0;
				game_st->vrr_enabled = 0; // force re-init vrr
				game_st->switch_game_en = true; // trigger venc_vrr_vdin
				dbg_h0("game frc unlock %d frames, re-lock\n",
					game_st->vrr_reset_cnt);
			}
		}
	}

	state->game_frc_locked =
		(game_st->vrr_enabled &&
		 vrr_lock_cnt > game_st->vrr_drop_cnt) ? vrr_status : 0;

	return 0;
}

bool get_dpss_game_frc_locked(void)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_game_state_s *game_st;

	if (!pchip_st)
		return false;

	game_st = &pchip_st->game_st;
	return game_st->do_game_frc;
}

