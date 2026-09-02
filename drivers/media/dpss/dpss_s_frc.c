// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

//#include "register_t6w.h"
//#include "register_t6w_vc.h"

#include "sys_def.h"
#include <linux/module.h>
#include <linux/kfifo.h>
#include <linux/sched/clock.h>
#include <linux/amlogic/gki_module.h>
#include <uapi/amlogic/frc.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>

#include <linux/amlogic/media/vpu/vpu.h>
/*dma_get_cma_size_int_byte*/
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <linux/amlogic/media/di/dpss_interface.h>
#ifdef CONFIG_AMLOGIC_VPU
#include <linux/amlogic/media/vpu/vpu.h>
#endif
#include <linux/amlogic/media/video_sink/vpp.h>
#include <linux/amlogic/media/video_sink/video.h>
#include <linux/amlogic/media/dpss/dpss_frc.h>
#include <linux/amlogic/media/amvecm/amvecm.h>
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#else
#include <linux/amlogic/media/amdolbyvision/dolby_vision_ext.h>
#endif
#include <linux/platform_device.h>
#include <linux/amlogic/media/dpss/frc_common_x.h>
#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include <linux/amlogic/media/frame_provider/tvin/tvin.h>
#include <linux/amlogic/media/vrr/vrr.h>
#include "dpss_base.h"
#include "dpss_s.h"
#include "dpss_sys.h"
#include "dpss_hw.h"
#include "dpss_hw_frc.h"
#include "dpss_func.h"
#include "dpss_frc_dbg.h"
#include "dpss_frc_memc_dbg.h"
#include "dpss_s_frc.h"
#include "dpss_frc_game.h"
#include "dpss_frc_rev.h"
#include "dpss_rdma_frc.h"
#include "hw/define.h"
#include "hw/dpss.h"
#include "hw/dpss_phslut.h"
#include "hw/dpss_mc.h"
#include "hw/dpss_lib.h"
#include "drv/d_pq.h"
#include "drv/d_hdr.h"

static struct frc_chip_st frc_st;
static struct dpss_frc_fw_data_s fw_data;	// important 2021_0510
static const char frc_alg_def_ver[] = "alg_ver:default";

struct display_queue display_buf_q;
int enable_mc_link = 1;
int frc_delay_dbg; // for avsync debug

#define N2M_LIST                     30
#define FRAME_LIST                   27
#define TRICK_DETECT_WIN             20
#define DPSS_FRC_NO_FREE		(0xff)

//hdr_flag
#define hdr_color_primaries ((vfm->signal_type >> 16) & 0xff)
#define hdr_transfer_characteristic ((vfm->signal_type >> 8) & 0xff)
#define hdr_signal_cuva ((vfm->signal_type >> 31) & 1)

const char *vid_src_fmt_str[] = {
	"YUV444",
	"YUV422",
	"YUV420",
	"RGB",
	"_NG_",
	"PL_X1",
	"PL_X2",
	"PL_X3",
	"_NG_",
	"_NG_",
	"8b",
	"10b",
	"12b",
	"14b",
	"16b",
	"P010b",
	"10IN12b",
	"_NG_",
	"_NG_",
	"_NG_",
	"CMP_UN",
	"CMP_AFBC",
	"CMP_AFRC",
	"_NG_",
	"_NG_",
	"_NG_",
	"_NG_",
	"_NG_",
	"_NG_",
	"_NG_",
	"P_SRC",
	"I_SRC",
};

const char *stats_fmt_str[] = {
	"IDLE",
	"REQ",
	"INIT",
	"PROC",
	"IRDY",
	"ORDY",
	"NULL",
};

struct n2m_lut_s n2m_table[N2M_LIST] = {
	{12, 48, DPSS_FRC_RATIO_1_4},
	{12, 60, DPSS_FRC_RATIO_1_5},
	{12, 120, DPSS_FRC_RATIO_1_10},
	{15, 60, DPSS_FRC_RATIO_1_4},
	{15, 120, DPSS_FRC_RATIO_1_8},
	{24, 48, DPSS_FRC_RATIO_1_2},
	{24, 60, DPSS_FRC_RATIO_2_5},
	{24, 120, DPSS_FRC_RATIO_1_5},
	{24, 144, DPSS_FRC_RATIO_1_6},
	{25, 50, DPSS_FRC_RATIO_1_2},
	{25, 60, DPSS_FRC_RATIO_5_12},
	{25, 100, DPSS_FRC_RATIO_1_4},
	{30, 60, DPSS_FRC_RATIO_1_2},
	{30, 120, DPSS_FRC_RATIO_1_4},
	{50, 60, DPSS_FRC_RATIO_5_6},
	{50, 100, DPSS_FRC_RATIO_1_2},
	{50, 120, DPSS_FRC_RATIO_5_12},
	{60, 120, DPSS_FRC_RATIO_1_2},
	{60, 144, DPSS_FRC_RATIO_5_12},
	//t6x dlg
	{12, 240, DPSS_FRC_RATIO_1_20},
	{24, 240, DPSS_FRC_RATIO_1_10},
	{24, 288, DPSS_FRC_RATIO_1_12},
	{25, 200, DPSS_FRC_RATIO_1_8},
	{30, 240, DPSS_FRC_RATIO_1_8},
	{50, 200, DPSS_FRC_RATIO_1_4},
	{60, 240, DPSS_FRC_RATIO_1_4},
	{100, 200, DPSS_FRC_RATIO_1_2},
	{120, 240, DPSS_FRC_RATIO_1_2},
	{144, 288, DPSS_FRC_RATIO_1_2},

	{60, 60, DPSS_FRC_RATIO_1_1},
};

const struct frame_time_lut_s check_inp_duration[FRAME_LIST] = {
	{12,  60,  83333, 83333, 83333,  5,  5},
	{12,  120, 83333, 83333, 83333, 10, 10},
	{15,  60,  66667, 66667, 66667,  4,  4},
	{15,  120, 66667, 66667, 66667,  8,  8},
	{24,  60,  50000, 33333, 41667,  3,  2},
	{24,  120, 41667, 41667, 41667,  5,  5},
	{24,  144, 41667, 41667, 41667,  6,  6},
	{24,  240, 41667, 41667, 41667, 10, 10},
	{24,  288, 41667, 41667, 41667, 12, 12},
	{25,  50,  40000, 40000, 40000,  2,  2},
	{25,  100, 40000, 40000, 40000,  4,  4},
	{25,  200, 40000, 40000, 40000,  8,  8},
	{30,  60,  33333, 33333, 33333,  2,  2},
	{30,  120, 33333, 33333, 33333,  4,  4},
	{30,  240, 33333, 33333, 33333,  8,  8},
	{48,  144, 20833, 20833, 20833,  3,  3},
	{48,  288, 20833, 20833, 20833,  6,  6},
	{50,  50,  20000, 20000, 20000,  1,  1},
	{50,  100, 20000, 20000, 20000,  2,  2},
	{50,  200, 20000, 20000, 20000,  4,  4},
	{60,  60,  16667, 16667, 16667,  1,  1},
	{60,  120, 16667, 16667, 16667,  2,  2},
	{60,  240, 16667, 16667, 16667,  4,  4},
	{100, 100, 10000, 10000, 10000,  1,  1},
	{100, 200, 10000, 10000, 10000,  2,  2},
	{120, 120, 8333,  8333,  8333,   1,  1},
	{120, 240, 8333,  8333,  8333,   2,  2},
};

/*****************************************************************************/
#if !(IS_ENABLED(CONFIG_AMLOGIC_MEDIA_FRC))
int frc_dbg_en;
EXPORT_SYMBOL(frc_dbg_en);

int frc_kerdrv_ver;
EXPORT_SYMBOL(frc_kerdrv_ver);
#endif

enum frc_log_level_t frc_module_log_level[DPSS_MODULE_MAX] = {
	FRC_LOG_LEVEL_ERROR,	// ERROR
	FRC_LOG_LEVEL_WARN,	// WARN
	FRC_LOG_LEVEL_DEBUG,	// debug
	FRC_LOG_LEVEL_INFO,	// INFO
	FRC_LOG_LEVEL_NONE,
};
EXPORT_SYMBOL(frc_module_log_level);

const char *frc_module_name[DPSS_MODULE_MAX] = {
	"DPSS_FRC_TOP",
	"DPSS_FRC_INP",
	"DPSS_FRC_DAE",
	"DPSS_FRC_MC",
	"DPSS_FRC_DPE",

	"DPSS_FRC_GAME",
	"DPSS_FRC_OTHER",
	"DPSS_DRV_FIFO",
	"DPSS_CORE_DISP",
	"DPSS_VDIN_INF",

	"FRC_ALG_BBD",
	"FRC_ALG_FILM",
	"FRC_ALG_LOGO",
	"FRC_ALG_ME",
	"FRC_ALG_MC",
	"FRC_ALG_SCENE",
	"FRC_ALG_VP",
	"FRC_ALG_GLB",
};
EXPORT_SYMBOL(frc_module_name);

static struct class_attribute frc_class_attrs[] = {
	__ATTR(debug, 0644, dpss_frc_debug_show, dpss_frc_debug_store),
	__ATTR(reg, 0644, dpss_frc_reg_show, dpss_frc_reg_store),
	__ATTR(tool_debug, 0644, dpss_frc_tool_debug_show,
			dpss_frc_tool_debug_store),
	__ATTR(buf, 0644, dpss_frc_buf_show, dpss_frc_buf_store),
	__ATTR(param, 0644, dpss_frc_param_show, dpss_frc_param_store),
	__ATTR(other, 0644, dpss_frc_other_show, dpss_frc_other_store),
	__ATTR(probe, 0664, dpss_frc_probe_dbg_show, dpss_frc_probe_dbg_store),
	__ATTR(dump_table, 0644, dpss_frc_dump_reg_table_show,
			dpss_frc_dump_reg_table_store),
	__ATTR(rdma, 0644, dpss_frc_rdma_show, dpss_frc_rdma_store),
	__ATTR(game, 0644, dpss_frc_game_show, dpss_frc_game_store),
	__ATTR(frc_reverse, 0644, dpss_frc_rev_show, dpss_frc_rev_store),
	__ATTR(bbd_ctrl_param, 0644, dpss_frc_bbd_ctrl_param_show,
		dpss_frc_bbd_ctrl_param_store),
	__ATTR(vp_ctrl_param, 0644, dpss_frc_vp_ctrl_param_show,
			dpss_frc_vp_ctrl_param_store),
	__ATTR(logo_ctrl_param, 0644, dpss_frc_logo_ctrl_param_show,
			dpss_frc_logo_ctrl_param_store),
	__ATTR(iplogo_ctrl_param, 0644, dpss_frc_iplogo_ctrl_param_show,
			dpss_frc_iplogo_ctrl_param_store),
	__ATTR(melogo_ctrl_param, 0644, dpss_frc_melogo_ctrl_param_show,
			dpss_frc_melogo_ctrl_param_store),
	__ATTR(scene_chg_detect_param, 0644,
			dpss_frc_scene_chg_detect_param_show,
			dpss_frc_scene_chg_detect_param_store),
	__ATTR(fb_ctrl_param, 0644, dpss_frc_fb_ctrl_param_show,
			dpss_frc_fb_ctrl_param_store),
	__ATTR(me_ctrl_param, 0644, dpss_frc_me_ctrl_param_show,
	       dpss_frc_me_ctrl_param_store),
	__ATTR(search_rang_param, 0644, dpss_frc_search_rang_param_show,
	       dpss_frc_search_rang_param_store),
	__ATTR(mc_ctrl_param, 0644, dpss_frc_mc_ctrl_param_show,
	       dpss_frc_mc_ctrl_param_store),
	__ATTR(me_rule_param, 0644, dpss_frc_me_rule_param_show,
	       dpss_frc_me_rule_param_store),
	__ATTR(film_ctrl_param, 0644, dpss_frc_film_ctrl_param_show,
	       dpss_frc_film_ctrl_param_store),
	__ATTR(glb_ctrl_param, 0644, dpss_frc_glb_ctrl_param_show,
	       dpss_frc_glb_ctrl_param_store),
	__ATTR(bad_edit_ctrl_param, 0644, dpss_frc_bad_edit_ctrl_param_show,
	       dpss_frc_bad_edit_ctrl_param_store),
	__ATTR(region_fb_ctrl_param, 0644, dpss_frc_region_fb_ctrl_param_show,
	       dpss_frc_region_fb_ctrl_param_store),
	__ATTR(me_patch_param, 0644, dpss_frc_me_patch_param_show,
	       dpss_frc_me_patch_param_store),
	__ATTR(vp_rule_param, 0644, dpss_frc_vp_rule_param_show,
	       dpss_frc_vp_rule_param_store),
	__ATTR(vp_patch_param, 0644, dpss_frc_vp_patch_param_show,
	       dpss_frc_vp_patch_param_store),
	__ATTR(logo_rule_param, 0644, dpss_frc_logo_rule_param_show,
	       dpss_frc_logo_rule_param_store),
	__ATTR(logo_patch_param, 0644, dpss_frc_logo_patch_param_show,
	       dpss_frc_logo_patch_param_store),
	__ATTR(bbd_rule_param, 0644, dpss_frc_bbd_rule_param_show,
	       dpss_frc_bbd_rule_param_store),
	__ATTR(mc_rule_param, 0644, dpss_frc_mc_rule_param_show,
	       dpss_frc_mc_rule_param_store),
	__ATTR(film_out_ctrl_param, 0644, dpss_frc_film_out_ctrl_param_show,
	       dpss_frc_film_out_ctrl_param_store),

	__ATTR(pq_di, 0644, dpss_pq_di_show, dpss_pq_di_store),
	__ATTR(pq_nr, 0644, dpss_pq_nr_show, dpss_pq_nr_store),
	__ATTR(pq_film, 0644, dpss_pq_film_show, dpss_pq_film_store),
	__ATTR(pq_en, 0644, dpss_pq_en_show, dpss_pq_en_store),
	__ATTR(pq_nrme, 0644, dpss_pq_nrme_show, dpss_pq_nrme_store),
	__ATTR(pq_ne, 0644, dpss_pq_ne_show, dpss_pq_ne_store),
	__ATTR(pq_deblock, 0644, dpss_pq_deblock_show, dpss_pq_deblock_store),
	__ATTR(pq_mnr, 0644, dpss_pq_mnr_show, dpss_pq_mnr_store),
	__ATTR(pq_snr, 0644, dpss_pq_snr_show, dpss_pq_snr_store),
	__ATTR(pq_tnr1, 0644, dpss_pq_tnr1_show, dpss_pq_tnr1_store),
	__ATTR(pq_tnr2, 0644, dpss_pq_tnr2_show, dpss_pq_tnr2_store),
	__ATTR(pq_tnr3, 0644, dpss_pq_tnr3_show, dpss_pq_tnr3_store),
	__ATTR(pq_tnr4, 0644, dpss_pq_tnr4_show, dpss_pq_tnr4_store),
	__ATTR(pq_tnr5, 0644, dpss_pq_tnr5_show, dpss_pq_tnr5_store),
	__ATTR(pq_tnr6, 0644, dpss_pq_tnr6_show, dpss_pq_tnr6_store),
	__ATTR(pq_tnr7, 0644, dpss_pq_tnr7_show, dpss_pq_tnr7_store),
	__ATTR(pq_tnr8, 0644, dpss_pq_tnr8_show, dpss_pq_tnr8_store),
	__ATTR(pq_film2, 0644, dpss_pq_film2_show, dpss_pq_film2_store),
	__ATTR(pq_madi, 0644, dpss_pq_madi_show, dpss_pq_madi_store),
	__ATTR(pq_madi2, 0644, dpss_pq_madi2_show, dpss_pq_madi2_store),
	__ATTR(pq_mcdi, 0644, dpss_pq_mcdi_show, dpss_pq_mcdi_store),
	__ATTR(pq_mcdi2, 0644, dpss_pq_mcdi2_show, dpss_pq_mcdi2_store),
	__ATTR(pq_di2, 0644, dpss_pq_di2_show, dpss_pq_di2_store),
	__ATTR(pq_di3, 0644, dpss_pq_di3_show, dpss_pq_di3_store),
	__ATTR(pq_dct, 0644, dpss_pq_dct_show, dpss_pq_dct_store),
	__ATTR_NULL
};

unsigned int dpss_dbg_in_fmt_frc;
module_param_named(dpss_dbg_in_fmt_frc, dpss_dbg_in_fmt_frc, uint, 0664);

unsigned int dpss_dbg_o_fmt_frc;
module_param_named(dpss_dbg_o_fmt_frc, dpss_dbg_o_fmt_frc, uint, 0664);

unsigned int dpss_reset_ctrl = 0x10; // = 1; //bit 0 for frc rev
module_param_named(dpss_reset_ctrl, dpss_reset_ctrl, uint, 0664);
unsigned int dpss_ds_ctrl = 2;
module_param_named(dpss_ds_ctrl, dpss_ds_ctrl, uint, 0664);

unsigned int dae_wrpt_full_num = 3;  //DPSS_HW_LOOP_IN_OUT_BUF_NUB;
module_param_named(dae_wrpt_full_num, dae_wrpt_full_num, uint, 0664);

unsigned int dpss_dbg_game_frc_reset = 1; // 1: enable game frc re-lock
module_param_named(dpss_dbg_game_frc_reset, dpss_dbg_game_frc_reset, uint, 0664);

//extern void dpss_val_2_top(struct PRM_DPSS_TOP *prm_top, struct dpss_user_para_s *prm_user);
//extern void _prm_top_init_buffer(struct PRM_DPSS_TOP *prm_top,
//				struct dpss_ch_s *pch,
//				unsigned int src,
//				unsigned int buf_nub);
//extern void _prm_top_init_vfm(struct dpss_ch_s *pch,
//				struct PRM_DPSS_TOP *prm_top,
//				struct dpss_sub_vf_s *vfms,
//				bool is_ex_di); //user case

// extern unsigned int dpss_dbg_dae_dpe_cfg; //bit 0 for dae  set 4 by console
struct frc_state_s g_frc_work_stats;
unsigned int mc_undone_cnt;
u32 mc_reset_cnt;
unsigned int inp_undone_cnt;
unsigned int me_undone_cnt;
unsigned int vp_undone_cnt;

static void mc_undone_check(void)
{
	bool mc_undone_flag = 0;
	u32 tmpreg_value, mc_uncnt, readback = 0;
	struct frc_debug_s *dbg_st;
	struct frc_chip_st *pchip_st;
	struct frc_interrupt_s *frc_int_st;
	struct frc_state_s *state_st;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;

	dbg_st =  &pchip_st->dbg_st;
	state_st = &pchip_st->state_st;
	frc_int_st = &state_st->frc_int_st;

	if (state_st->is_frc_vpp_link == 0)
		return;

	tmpreg_value = rd(FRC_RO_MC_STAT);
	mc_undone_flag = (tmpreg_value >> 12) & 0x1;
	mc_uncnt = (tmpreg_value >> 16) & 0x1fff;
	if (mc_undone_flag) {
		w_reg_bit(DPSS_DPE_MC_TOP_RESET, 1, 9, 1);
		if (mc_uncnt == 0) {
			g_frc_work_stats.undone_stats.frc_mc++;
			if (mc_undone_cnt < 10) {
				dbg_h2("%s cnt %d[inp:%d, dae0:%d, pre_vsync:%d, vsync:%d]\n",
					__func__,
					mc_undone_cnt,
					frc_int_st->inp_int_cnt,
					frc_int_st->dae0_int_cnt,
					frc_int_st->pre_vsync_cnt,
					frc_int_st->frc_vsync_cnt);
				//DBG_INF("mc_undone_stats:%#x 0xE006=%#x,0xE026=%#xn",
				//		tmpreg_value, rd(0xE026));
				dbg_h2("mc_undone_stats:%#x\n", tmpreg_value);
			}
		} else {
			g_frc_work_stats.undone_stats.frc_mc = 0;
		}
		g_frc_work_stats.undone_stats.frc_mc_undone_vcnt = mc_uncnt;
		mc_undone_cnt++;
		readback = rd(FRC_RO_MC_STAT);
		dbg_h2("%s stats:%#x, mc_udo_cnt:%d,  total:%d, clr to read:%#x\n",
			__func__, tmpreg_value, mc_uncnt, mc_undone_cnt, readback);
	} else {
		g_frc_work_stats.undone_stats.frc_mc = 0;
		g_frc_work_stats.undone_stats.frc_mc_undone_vcnt = 0;
	}

	if (dbg_st->ctrl_dbg.mc_rdmif_err_reset_en == 1)
		if (g_frc_work_stats.undone_stats.frc_mc >= 8 &&
			mc_uncnt == 0 &&
			mc_undone_flag &&
			g_frc_work_stats.undone_stats.frc_aa == 0) {
			wr(DPSS_DPE_MC_TOP_RESET, BIT_25);
			DBG_ERR("reset mc_top(rst_cnt:%d,un_cnt:%d, rd:%#x)\n",
				mc_reset_cnt, mc_undone_cnt, readback);
			DBG_ERR("un_occur[inp:%d, dae0:%d, pre_vs:%d, vs:%d]\n",
				frc_int_st->inp_int_cnt, frc_int_st->dae0_int_cnt,
				frc_int_st->pre_vsync_cnt, frc_int_st->frc_vsync_cnt);
			wr(DPSS_DPE_MC_TOP_RESET, BIT_25);
			g_frc_work_stats.undone_stats.frc_mc = 0;
			g_frc_work_stats.undone_stats.frc_aa = 0x55;
			mc_reset_cnt++;
		}
}

static void inp_undone_check(void)
{
	bool inp_undone_flag = 0;
	// static unsigned int inp_undone_cnt = 0;

	inp_undone_flag = rd(FRC_INP_UE_DBG) & 0x3f;
	if (inp_undone_flag) {
		g_frc_work_stats.undone_stats.frc_inp = inp_undone_flag;
		w_reg_bit(FRC_INP_UE_CLR, inp_undone_flag, 0, 6);
		inp_undone_cnt++;
		dbg_h2("%s inp_undone_cnt: %d\n", __func__, inp_undone_cnt);
	}
}

static void me_undone_check(void)
{
	bool me_undone_flag = 0;
	// static unsigned int me_undone_cnt = 0;

	me_undone_flag = rd(FRC_MEVP_RO_STAT0) & 0x1;
	if (me_undone_flag) {
		w_reg_bit(FRC_MEVP_CTRL0, 1, 31, 1);
		g_frc_work_stats.undone_stats.frc_mevp = me_undone_flag;
		me_undone_cnt++;
		dbg_h2("%s me_undone_cnt: %d\n", __func__, me_undone_cnt);
	}
}

static void vp_undone_check(void)
{
	bool vp_undone_flag = 0;
	// static unsigned int vp_undone_cnt = 0;

	vp_undone_flag = rd(FRC_VP_TOP_STAT) & 0x3;
	if (vp_undone_flag) {
		w_reg_bit(FRC_VP_TOP_CLR_STAT, 3, 0, 2);
		g_frc_work_stats.undone_stats.frc_vp = vp_undone_flag;
		vp_undone_cnt++;
		dbg_h2("%s vp_undone_cnt: %d\n", __func__, vp_undone_cnt);
	}
}

void dpss_nr_inp_undone_check(void)
{
	u32 temp = 0;
	static unsigned int nr_inp_undone_cnt;

	temp = rd(DPSS_INP_UNDONE) & 0x3;
	g_frc_work_stats.undone_stats.dpss_inp = temp & 0x1;
	if (g_frc_work_stats.undone_stats.dpss_inp) {
		g_frc_work_stats.undone_stats.dpss_inp_undo_info = temp >> 3;
		w_reg_bit(DPSS_CLR_INP_FLAG, 1, 0, 1);
		nr_inp_undone_cnt++;
		dbg_h2("%s undo_info: %#x\n", __func__,
		       g_frc_work_stats.undone_stats.dpss_inp_undo_info);
	}
}

void dpss_nr_undone_check(void)
{
	u32 temp = 0;

	temp = rd(DPSS_UNDONE_FLAG) & 0x3;
	if (temp & 3) {
		g_frc_work_stats.undone_stats.dpss_dpe = temp & 0x1;
		g_frc_work_stats.undone_stats.dpss_dae = temp >> 1 & 0x1;
		if (g_frc_work_stats.undone_stats.dpss_dae)
			w_reg_bit(DPSS_CLR_DAE_FLAG, 1, 0, 1);
		if (g_frc_work_stats.undone_stats.dpss_dpe)
			w_reg_bit(DPSS_CLR_DPE_FLAG, 1, 0, 1);
		dbg_h2("%s undone : %#x\n", __func__, temp);
	}
}

void dpss_aapps_undone_check(void)
{
	u32 temp = 0;

	temp = rd(FRC_AA_PPS_RO_DBG) & 0x3;
	if (temp) {
		// g_frc_work_stats.undone_stats.frc_aa = temp & 0x3;
		w_reg_bit(FRC_AA_PPS_CTRL, 1, 20, 1);
		dbg_h2("%s undo_info: %#x\n", __func__, temp);
	}
}

void frc_undone_check(void)
{
	inp_undone_check();
	me_undone_check();
	vp_undone_check();
	mc_undone_check();
	// dpss_nr_inp_undone_check();
	// dpss_nr_undone_check();
	// dpss_aapps_undone_check();
}

void dpss_frc_check_undone_stats(void)
{
	PR_FRC("mc_reset_cnt: %d, cur_udo_cnt:%d,  cur_total:%d\n",
		mc_reset_cnt,
		g_frc_work_stats.undone_stats.frc_mc_undone_vcnt,
		g_frc_work_stats.undone_stats.frc_mc);
	PR_FRC("undone cnt[mc:%d  inp:%d  me:%d  vp:%d]\n",
		mc_undone_cnt, inp_undone_cnt, me_undone_cnt, vp_undone_cnt);
}

void check_dpss_frc_status(void)
{
	u32 tmp1, tmp2, tmp3, tmp4;
	struct frc_chip_st *pchip_st;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st || !pchip_st->state_st.check_frc_status_en)
		return;

	tmp1 = rd(DPSS_FRC_INP_BUF_STATUS) & 0xff;
	tmp2 = rd(DPSS_FRC_DAE_BUF_STATUS) & 0xff;
	tmp3 = rd(DPSS_FRC_MC_IUFF_STATUS) & 0xf;
	tmp4 = rd(VPU_DAE_WRAP_INTF_RO);
	PR_FRC("ro_inp_status:%#x ro_dae_status:%#x ro_mc_status:%#x dae_check:%#x\n",
		tmp1, tmp2, tmp3, tmp4);
	g_frc_work_stats.buf_stats.inp_in_order_idx = rd(FRC_REG_INPUT_FUL_IDX);
	g_frc_work_stats.buf_stats.inp_out_order_idx =
	    rd(FRC_REG_OUT_FRAME_IDX);
	g_frc_work_stats.buf_stats.inp_out_w_order_idx =
	    rd(DPSS_FRC_INP_OBUF_WDATA);

	g_frc_work_stats.buf_stats.dae_in_order_idx = rd(DPSS_FBUF_DAE_FRM_IDX);
	g_frc_work_stats.buf_stats.dae_out_order_idx = rd(FRC_DAE_FRM_IDX);
	g_frc_work_stats.buf_stats.dpe_order_idx = rd(DPSS_FBUF_DPE_FRM_IDX);

	g_frc_work_stats.buf_stats.inp_rotation_idx =
	    rd(FRC_REG_PAT_POINTER) >> 4 & 0xF;
	g_frc_work_stats.buf_stats.dae_rotation_idx =
	    rd(FRC_DAE_IN_FRM_IDX) & 0xF;

	PR_FRC
	    ("%s: inp_idx(%d, %d); dae_idx(%d, %d), dpe_idx(%d), inp(%d),dae(%d)\n",
	     __func__, g_frc_work_stats.buf_stats.inp_in_order_idx,
	     g_frc_work_stats.buf_stats.inp_out_order_idx,
	     g_frc_work_stats.buf_stats.dae_in_order_idx,
	     g_frc_work_stats.buf_stats.dae_out_order_idx,
	     g_frc_work_stats.buf_stats.dpe_order_idx,
	     g_frc_work_stats.buf_stats.inp_rotation_idx,
	     g_frc_work_stats.buf_stats.dae_rotation_idx);

	tmp1 = rd(DPSS_FRC_BUF_ERR_FLAG);	// check overflow
	if (tmp1 != 0) {
		g_frc_work_stats.buf_stats.buf_err = tmp1 >> 28 & 0x1;
		g_frc_work_stats.buf_stats.inp_obuf_free_err = tmp1 >> 24 & 0x1;
		g_frc_work_stats.buf_stats.frc_inp_ibuf_err = tmp1 >> 16 & 0x1;
		g_frc_work_stats.buf_stats.frc_inp_obuf_err = tmp1 >> 12 & 0x1;
		g_frc_work_stats.buf_stats.frc_dae_ibuf_err = tmp1 >> 8 & 0x1;
		g_frc_work_stats.buf_stats.frc_dpe_ibuf_err = tmp1 >> 4 & 0x1;
		g_frc_work_stats.buf_stats.frc_dpe_obuf_err = tmp1 >> 0 & 0x1;
		PR_ERR("%s: frc_buf_overflow is err(%#x)\n", __func__, tmp1);
	}
	tmp2 = rd(DPSS_FBUF_BUF_ERR_FLAG);
	if (tmp2 != 0) {
		g_frc_work_stats.buf_stats.dpe_free_err = tmp2 >> 4 & 0x1;
		g_frc_work_stats.buf_stats.dae_ibuf_err = tmp2 >> 0 & 0x1;
		PR_ERR("%s: nr_buf_overflow is err(%#x)\n", __func__, tmp2);
	}

	tmp1 = rd(DPSS_FRC_PROC_STATUS);
	g_frc_work_stats.proc_stats.frc_inp_proc_st = tmp1 >> 16 & 0x7;
	g_frc_work_stats.proc_stats.frc_dae_proc_st = tmp1 >> 8 & 0x7;
	g_frc_work_stats.proc_stats.frc_dpe_proc_st = tmp1 >> 0 & 0x7;
	g_frc_work_stats.proc_stats.dpss_ctl_idle_stats =
	    rd(FRC_DPSS_CTRL_IDLE);
	PR_FRC("%s: proc_status: %#x, idle_stats:%#x\n", __func__, tmp1,
	       g_frc_work_stats.proc_stats.dpss_ctl_idle_stats);
}

/**********************************************************/
static bool frc_reverse_panel;
static u32 frc_mirror_panel;
static bool frc_reverse_user;  //interface for UI

static int frc_get_panel_reverse(char *str)
{
	char *ptr = str;

	/* Bootargs are defined as follows:
	 *   "video_reverse=n"
	 *      n=0: No flip
	 *      n=1: X and Y flip
	 *      n=2: X flip
	 *      n=3: Y flip
	 * The corresponding global vars:
	 *   reverse -- 0:No flip  1.X and Y flip
	 *    mirror -- 0:No flip  1:X flip 2:Y flip
	 */
	if (strstr(ptr, "1")) {
		frc_reverse_panel = true;
		frc_mirror_panel = DPSS_NO_MIRROR;
	} else if (strstr(ptr, "2")) {
		frc_reverse_panel = false;
		frc_mirror_panel = DPSS_H_MIRROR;
	} else if (strstr(ptr, "3")) {
		frc_reverse_panel = false;
		frc_mirror_panel = DPSS_V_MIRROR;
	} else {
		frc_reverse_panel = false;
		frc_mirror_panel = DPSS_NO_MIRROR;
	}

	return 0;
}

__setup("video_reverse=", frc_get_panel_reverse);

void set_frc_reverse_user(bool en)
{
	frc_reverse_user = en;
}

bool get_frc_reverse_user(void)
{
	return frc_reverse_user;
}
/**********************************************************/

static void frc_drv_initial(struct dpss_dev_s *devp)
{
	int idx = 0;
	//struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_frc_fw_alg_ctrl_s *frc_fw_alg_ctrl;
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct dpss_data_s *pdata;
	struct frc_work_s *work_st;
	struct frc_debug_s *dbg_st;
	struct dpss_game_state_s *game_st;
	struct dpss_game_dly_s *dly_st;

	if (!devp || !devp->data_l) {
		PR_ERR("%s: dpss_devp null\n", __func__);
		return;
	}
	pdata = (struct dpss_data_s *)devp->data_l;
	devp->pchip_st = &frc_st;
	devp->fw_data = &fw_data;
	pchip_st = devp->pchip_st;
	state_st = &pchip_st->state_st;
	mutex_init(&pchip_st->trick_play_lock);
	dbg_st =  &pchip_st->dbg_st;
	work_st = &devp->pchip_st->work_st;
	game_st = &pchip_st->game_st;
	dly_st = &game_st->dly_st;
	INIT_WORK(&work_st->print_work, frc_dbg_table_print);
	for (idx = 0; idx < DPSS_MODULE_MAX; idx++)
		frc_module_log_level[idx] = FRC_LOG_LEVEL_DEBUG;

	memset(devp->fw_data, 0, (sizeof(struct dpss_frc_fw_data_s)));
	strncpy(&fw_data.frc_alg_ver[0], &frc_alg_def_ver[0],
		strlen(frc_alg_def_ver));

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (pfw_data) {
		frc_top = &pfw_data->frc_top_type;
		frc_fw_alg_ctrl =
			(struct dpss_frc_fw_alg_ctrl_s *)&pfw_data->frc_fw_alg_ctrl;
	} else {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;		// add abnormal case
	}
	frc_top->hsize = 1920;
	frc_top->vsize = 1088;
	frc_top->auto_align_en = 1;
	frc_top->align_hmode = 0;
	frc_top->align_vmode = 0;
	frc_top->dpss_mode = (enum DPSS_WORK_MODE)DPSS_FRC_MODE;
	frc_top->in_out_ratio = (enum frc_ratio_mode_type)DPSS_FRC_RATIO_1_1;
	frc_top->film_mode =  (enum en_drv_film_mode)DPSS_VIDEO;
	frc_top->mc_auto_en = 0;
	frc_top->dpss_nr_byp = 1;
	frc_top->mc_bypass = 0;
	frc_top->disp_pat_en = 0;
	frc_top->frc_ds_scale_en = 0;
	frc_top->frc_fbuf_only = 0;
	frc_top->badedit_en = 1;
	frc_top->force_mix = 1;
	frc_top->me_mc_link_en = 0;
	frc_top->mc_skip_mode = 0; // b10:h/2,v/2, b0:v/2, b1:h/2
	frc_top->frc_input_n = 1;
	frc_top->frc_output_m = 1;
	state_st->unformat_bypass = 0;
	state_st->special_format = 0;
	// state_st->mc_cut_position = 1;
	state_st->mc_cut_position = 0;
	state_st->pre_vsync_offset = 0;
	state_st->mc_lp_mode = 0;
	state_st->use_inp_big = 0x10;
	state_st->detect_speed = 0;
	state_st->detect_threshold = 3;
	state_st->dst_buf_th = 5;
	state_st->enable_frclink_cnt = 2;
	state_st->first_put_vfm = true;
	state_st->frc_only_rst = 0x3;
	state_st->frc_off_delay_vs_cnt = 1;
	state_st->trick_play_abnormal_level = 5;
	state_st->trick_play_check_opt = false;
	state_st->dae0_byp_for_ui_dbg = true;
	state_st->first_excu_dae0 = 3;
	frc_top->memc_enable = 2;
	frc_top->frc_memc_level = 10;
	frc_top->frc_deblur_level = 10;
	frc_top->mc_cut_en = 1;
	frc_fw_alg_ctrl->bbd_en = 1;
	frc_fw_alg_ctrl->vp_en = 1;
	frc_fw_alg_ctrl->iplogo_en = 1;
	frc_fw_alg_ctrl->melogo_en = 1;
	frc_fw_alg_ctrl->frc_me_en = 1;
	dbg_st->ctrl_dbg.mc_rdmif_err_reset_en = 1;
	dbg_st->ctrl_dbg.frc_dae_div4 = 1;

	dbg_st->ctrl_dbg.me_reverse = 1;
	dbg_st->ctrl_dbg.me_lg_reverse = 0;
	dbg_st->ctrl_dbg.cur_lg_reverse = 0;
	dbg_st->ctrl_dbg.pre_lg_reverse = 0;
	dbg_st->ctrl_dbg.mv_reverse = 0;

	// frc game
	dly_st->vtotal = 2250;
	dly_st->vsp_dly = 700;
	dly_st->pre_dly = 700;
	dly_st->vmin_num_adj = 20;
	dly_st->vmax_num_adj = 50;
	game_st->vrr_drop_cnt = 10;
	game_st->video_mute_cnt = 15;
	game_st->game_deblur = 0x40;
	game_st->delay_enable_cnt = 2;
	game_st->mc_link_en = true;
	game_st->game_vrr_en = true;
	game_st->inp_ctrl = true;
	game_st->game_dae_byp_en = false;
	game_st->pre_frames_en = true;
	game_st->switch_game_cnt = 3;
	game_st->vrr_reset_en = dpss_dbg_game_frc_reset ? true : false;
	game_st->vrr_reset_cnt = 15;
	game_st->back_frm_cnt = 4;
	set_dpss_rdma_reset_enable(1);

	if (frc_module_log_level[DPSS_FRC_TOP] <= FRC_LOG_LEVEL_DEBUG)
		pr_info("%s init_version_20250905\n", __func__);
	if (pdata && pdata->mdata) {
		if (pdata->mdata->ic_id == IC_ID_T6W) {
			frc_st.chip = ID_T6W;
			frc_st.encl_frc_ctrl = ENCL_FRC_CTRL;
			frc_st.venc_vrr_ctrl = VENC_VRR_CTRL;
			frc_st.venc_vrr_adj_lmt = VENC_VRR_ADJ_LMT;
			frc_st.venc_vrr_ctrl_1 = VENC_VRR_CTRL1;
			frc_st.venc_ro_vrr = VENC_RO_VRR;
		} else if (pdata->mdata->ic_id == IC_ID_T6X) {
			frc_st.chip = ID_T6X;
			// dpss_light_chg = 0;
			frc_st.encl_frc_ctrl = ENCL_FRC_CTRL_T6X;
			frc_st.venc_vrr_ctrl = VENC_VRR_CTRL_T6X;
			frc_st.venc_vrr_adj_lmt = VENC_VRR_ADJ_LMT_T6X;
			frc_st.venc_vrr_ctrl_1 = VENC_VRR_CTRL1_T6X;
			frc_st.venc_ro_vrr = VENC_RO_VRR_T6X;
		} else { // for further
			frc_st.chip = ID_T6W;
			frc_st.encl_frc_ctrl = ENCL_FRC_CTRL;
		}
		if (frc_module_log_level[DPSS_FRC_TOP] <= FRC_LOG_LEVEL_DEBUG)
			pr_info("ic_id=%d, chip=%d\n",
				pdata->mdata->ic_id, frc_st.chip);
	}
	frc_top->chip = frc_st.chip;
	// frc_fw_alg_init();
	dpss_frc_get_init_csc();
	mc_reset_cnt = 0;
}

void dpss_frc_prob(struct dpss_dev_s *devp)
{
	int ret = 0, i;

	if (!devp) {
		PR_ERR("%s: devp null\n", __func__);
		goto fail_class_create_file;
	}
	if (IS_ERR(devp->pclss)) {
		ret = PTR_ERR(devp->pclss);
		PR_ERR("%s: class is err(%d)\n", __func__, ret);
		devp->pclss = class_create(CLASS_NAME);
		if (IS_ERR(devp->pclss)) {
			ret = PTR_ERR(devp->pclss);
			PR_ERR("%s: failed to create class(%d)\n", __func__,
			       ret);
			goto fail_class_create_file;
		}
	}
	for (i = 0; frc_class_attrs[i].attr.name; i++) {
		ret = class_create_file(devp->pclss, &frc_class_attrs[i]);
		// pr_info("%s: pclss:%p, attrs[%d].name:%s\n", __func__,
		// devp->pclss, i, frc_class_attrs[i].attr.name);
		if (ret < 0) {
			PR_ERR("%s: failed to create attr file %s\n",
			       __func__, frc_class_attrs[i].attr.name);
			goto fail_attr_create;
		}
	}
	// disable mc_sub_mif
	w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 0x0, 20, 8);
	frc_drv_initial(devp);
	dpss_frc_sync_status(1);

#ifdef USE_FRC_PRE_VS_RDMA
	dpss_rdma_init();
#endif
	return;
fail_attr_create:
	while (--i >= 0)
		class_remove_file(devp->pclss, &frc_class_attrs[i]);
	return;
fail_class_create_file:
	return;
}

void dpss_frc_remove(void)
{
#ifdef USE_FRC_PRE_VS_RDMA
	dpss_rdma_exit();
#endif
}

unsigned int dpss_dbg_pre_dly_dae = 0x1500001;
module_param_named(dpss_dbg_pre_dly_dae, dpss_dbg_pre_dly_dae, uint, 0664);

void hw_init_part1(struct vframe_s *vfrm)
{
	struct frc_chip_st *pchip_st;
	u32 vsync_lines, real_vtotal; // 8cc
	struct frc_state_s *state_st;
	u32 input_height;
	struct vinfo_s *vinfo = get_current_vinfo();
	u32 out_frm_rate = 0;
	u32 out_4k2k_120_up_flag;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st || !vinfo) {
		DBG_ERR("%s pchip_st or vinfo is null\n", "hw_init_part");
		return;
	}

	if (pchip_st->encl_frc_ctrl == 0) {
		DBG_ERR("%s encl_frc_ctrl reg null\n", __func__);
		return;
	}

	if (show_dpss_rdma_reset_status() == 1) {
		w_reg_bit(DPSS_RDMA_CTRL, 1, 1, 1);
		w_reg_bit(DPSS_RDMA_CTRL, 0, 1, 1);
	}

	if (vinfo->sync_duration_den != 0)
		out_frm_rate = vinfo->sync_duration_num / vinfo->sync_duration_den;

	//if (pchip_st->chip == ID_T6X)
	//	real_vtotal = rd_vc(ENCL_VIDEO_MAX_LNCNT_T6X) & 0xFFFF;
	//else if (pchip_st->chip == ID_T6W)
	//	real_vtotal = rd_vc(ENCL_VIDEO_MAX_LNCNT);
	//else
	//	real_vtotal = 0x466;
	state_st = &pchip_st->state_st;
	real_vtotal = vinfo->vtotal;
	vsync_lines = vinfo->vtotal / 2;
	dbg_f1("%s:real_vtotal %d, out_frm_rate:%d\n",
			__func__, real_vtotal, out_frm_rate);

	if (pchip_st->chip == ID_T6X) {
		if (vinfo->height == 2160 && out_frm_rate > 99)
			out_4k2k_120_up_flag = 1;
		else if (vinfo->height == 1080 &&
				out_frm_rate > 199)
			out_4k2k_120_up_flag = 1;
		else
			out_4k2k_120_up_flag = 0;
	} else {
		out_4k2k_120_up_flag = 0;
	}
	if (vinfo->height > real_vtotal || real_vtotal == 0)
		real_vtotal = 0x466;

	if (vfrm->type & VIDTYPE_COMPRESS)
		input_height = vfrm->compHeight;
	else
		input_height = vfrm->height;

	if (pchip_st->state_st.pre_vsync_offset) {
		vsync_lines =
			pchip_st->state_st.pre_vsync_offset;
	} else if (out_4k2k_120_up_flag == 0) {
		if (input_height < 500)
			vsync_lines = 0x299;
		else if (input_height < 730)
			vsync_lines = 0x320;
		else
			vsync_lines = real_vtotal / 3 + 0x150;
	} else if (out_4k2k_120_up_flag == 1) {
		if (input_height < 730)
			vsync_lines = 0x320;
		else
			vsync_lines = real_vtotal / 3 + 0x150;
	}

	if (vsync_lines > vinfo->height)
		DBG_ERR("%s:vsync_lines %d, panel_height:%d\n",
				__func__, vsync_lines, vinfo->height);
	w_reg_bit_vc(pchip_st->encl_frc_ctrl, vsync_lines, 0, 16);//cfg_vrr_vtotal,cfg_frc_st_ln
	// w_reg_bit(DPSS_TOP_PER_DLY, 0x1, 0, 16);  //pre_vsync dae_dly_num
	// w_reg_bit(DPSS_TOP_PER_DLY, 0x150, 16, 16);   //pre_vsync dpe_dly_num
	wr(DPSS_TOP_PER_DLY, dpss_dbg_pre_dly_dae);
	//w_reg_bit(DPSS_TOP_SOFT_RST , 0xfff,1,12);//top initial reset
	w_reg_bit(DPSS_TOP_SYNC_RST, 0x1ff, 0, 9);// pls_ctrl_syn_rst  //for some regs latch
	dbg_f1("%s:vsync_line %d\n", __func__, vsync_lines);
}

// extern unsigned int g_dpss_dbg_vfm_in;
//dpss_prm_init
//0:nr_frc path 1:nr_di path
void _prm_top_init_frc(struct dpss_ch_s *pch, struct PRM_DPSS_TOP *prm_top,
		       int path_id)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	unsigned int fmt = YUV422, plan, bit = BIT_010;
	unsigned int i_p, cmpr;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;

	if (!pchip_st) {
		dbg_h0("%s pchip_st is null\n", __func__);
		return;
	}
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	dbg_h1("%s:path_id =%d\n", __func__, path_id);
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (pfw_data) {
		frc_top = &pfw_data->frc_top_type;
	} else {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;		// add abnormal case
	}

	//ary add:
	prm_top->dae_dpe_cfg_en = dpss_dbg_dae_dpe_cfg;
	dbg_h1("dae_dpe_cfg_en = %d\n", prm_top->dae_dpe_cfg_en);
	//---------
	if (path_id == 0) {
		prm_top->reverse[0] = 0;
		prm_top->reverse[1] = 0;
		prm_top->dae_dsx_scale = 1;
		prm_top->dae_dsy_scale = 1;
		prm_top->mvx_div_mode = 1;
		prm_top->mvy_div_mode = 1;
		prm_top->dpe_slc_num = 1;
		prm_top->dpe_dw_dsx = 1;
		prm_top->dpe_dw_dsy = 1;
		prm_top->dpe_mc_phsx2 = 0;	//set_need_check //ary set 1. ? if 0:vdin; 1:tbc?
		prm_top->auto_alig_en = frc_top->auto_align_en;
		prm_top->alig_hmode = frc_top->align_hmode;
		prm_top->alig_vmode = frc_top->align_hmode;
		prm_top->org_hsize = 0xffff;
		prm_top->film_mode = (enum DPSS_FILM_MODE)frc_top->film_mode;
		prm_top->frc_ratio = (enum DPSS_FRC_RATIO)frc_top->in_out_ratio;
		prm_top->dpss_mode = frc_top->dpss_mode; //DPSS_FRC_MODE;
		prm_top->badedit_en	= frc_top->badedit_en;
	}

	fmt = YUV422;
	plan = PLANAR_X1;
	bit = BIT_010;
	i_p = IS_PSRC;
	if (pch->d->is_10bit)
		bit = BIT_010;
	if (pch->d->is_afbcd) {
		if (pch->d->is_afrcd) {
			cmpr = CMPR_AFRC;
			plan = PLANAR_X2;
		} else {
			cmpr = CMPR_AFBC;
			plan = PLANAR_X1;
		}
	} else {
		cmpr = CMPR_UN;
		plan = PLANAR_X2;
		fmt = YUV422;
	}

	prm_top->frc_ds_scale_en   = frc_top->frc_ds_scale_en;
	prm_top->mc_skip_mode   = frc_top->mc_skip_mode;
	pch->d->frc_ds_scale_en = prm_top->frc_ds_scale_en;
	pch->d->mc_skip_mode = prm_top->mc_skip_mode;
	if (prm_top->frc_ds_scale_en == 1 && cmpr != CMPR_UN) {
		cmpr = CMPR_UN;
		state_st->compr_sel = DDR_MIF;
		plan = PLANAR_X1;
	}
	if (pch->d->fmt == YUV420)
		fmt = YUV420;
	else if (pch->d->fmt == YUV422)
		fmt = YUV422;
	else
		fmt = YUV444;

	if (fmt == YUV420 && cmpr == CMPR_UN)
		prm_top->frc_vfcd_vfmt = 1;
	else
		prm_top->frc_vfcd_vfmt = 0;

	if (pch->d->is_i || pch->d->proc_as_i)
		i_p = IS_ISRC;
	else
		i_p = IS_PSRC;

	dbg_h1("src fmt= %s, bit= %s, plane= %s, cmpr= %s\n",
			vid_src_fmt_str[fmt],
			vid_src_fmt_str[bit],
			vid_src_fmt_str[plan],
			vid_src_fmt_str[cmpr]);
	if (dpss_dbg_in_fmt_frc) {
		i_p = (dpss_dbg_in_fmt_frc >> 24) & 0xff;
		fmt = (dpss_dbg_in_fmt_frc >> 16) & 0xff;
		plan = (dpss_dbg_in_fmt_frc >> 8) & 0xff;
		bit = (dpss_dbg_in_fmt_frc) & 0xff;
		if (fmt < ARRAY_SIZE(vid_src_fmt_str) &&
		    bit < ARRAY_SIZE(vid_src_fmt_str) &&
		    plan < ARRAY_SIZE(vid_src_fmt_str))
			dbg_h1("frc_dbg set fmt= %s, bit= %s, plane= %s, cmpr= %s\n",
				vid_src_fmt_str[fmt],
				vid_src_fmt_str[bit],
				vid_src_fmt_str[plan],
				vid_src_fmt_str[cmpr]);
	}
	prm_top->src_fs_fmt = fmt_cfg(fmt, plan, bit, cmpr, i_p);
	// fmt = YUV422; // YUV422; //  YUV420
	plan = PLANAR_X1;
	bit = BIT_008;
	i_p = IS_PSRC;
	cmpr = CMPR_UN;
	if (fmt < ARRAY_SIZE(vid_src_fmt_str))
		dbg_h1("src dw fmt= %s, bit= %s, plane= %s, cmpr= %s\n",
			vid_src_fmt_str[fmt],
			vid_src_fmt_str[bit],
			vid_src_fmt_str[plan],
			vid_src_fmt_str[cmpr]);
	prm_top->src_ds_fmt	=
		fmt_cfg(fmt, plan, bit, cmpr, i_p); //to-do

	if (dpss_en_afbc) {
		prm_top->nro_fs_fmt =
		    fmt_cfg(YUV420, PLANAR_X1, BIT_008, CMPR_AFBC, IS_PSRC);
	} else {
		prm_top->nro_fs_fmt =
		    fmt_cfg(YUV420, PLANAR_X2, BIT_008, CMPR_UN, IS_PSRC);
	}
	prm_top->nro_ds_fmt =
	    fmt_cfg(YUV422, PLANAR_X1, BIT_010, CMPR_UN, IS_PSRC);

//      if (dpss_dbg_o_fmt) {
//              uncm = (dpss_dbg_o_fmt >> 24) & 0xff;
//              fmt = (dpss_dbg_o_fmt >> 16) & 0xff;
//              plan = (dpss_dbg_o_fmt >> 8) & 0xff;
//              bit = (dpss_dbg_o_fmt) & 0xff;
//              prm_top->nro_fs_fmt     = fmt_cfg(fmt,plan,bit,uncm,IS_PSRC);
//              dbg_h1("o:fmt:%d,%d,%d", fmt, plan, bit);
//      }

	prm_top->dpe_game_mode = game_st->game_n2m | game_st->game_film;
	prm_top->me_mc_link_en = frc_top->me_mc_link_en;	//me_mc_link_en
	prm_top->dae_step_sel = 2;
	prm_top->dolby_mode = DOLBY_WRAP_BYPS;
	prm_top->pvsync_intr_en = 1;

	prm_top->mc_setting.luma_srng_mode = SRNG_NORMAL;
	prm_top->mc_setting.chrm_srng_mode = SRNG_NORMAL;

	prm_top->frm_hsize_sel = 0;	//3;//frame hsize align mode
	prm_top->mif_mmu_mode_en = 0;
	prm_top->ds_mif_mmu_mode_en = 0;

	prm_top->comp_setting.vdin_mmu_mode_en = 0;	//0:disable 1:enable
	//prm_top->comp_setting.mmu_mode_en         = 0;//0:disable 1:enable
	prm_top->comp_setting.mmu_mode_en = pch->d->is_afbcd ? 1 : 0;
	prm_top->comp_setting.mmu_page_mode = 0;	//0:4k page 1:8k page
	prm_top->comp_setting.reg_444to422_mode = 0;	//filter mode
	prm_top->comp_setting.vfce_in_overlap = 0;	//vfce input overlap
	prm_top->comp_setting.src_comp_switch = 0;	//afrc afbc switch
	prm_top->comp_setting.src_switch_num = 3;	//switch num
	prm_top->comp_setting.nro_comp_switch = 0;	//afrc afbc switch
	prm_top->comp_setting.nro_switch_num = 3;	//switch num
	prm_top->comp_setting.afrc_head_mode = 1; //dpss_afrc_head;	//0:wo header 1: wi header
	prm_top->comp_setting.afrc_dict_mode_y = 0;	//
	prm_top->comp_setting.afrc_dict_mode_c = 0;	//
	prm_top->comp_setting.afrc_target_byte_y = 24; //dpss_afrc;	//target byte
	prm_top->comp_setting.afrc_target_byte_c = 24; //dpss_afrc;	//target byte
	prm_top->comp_setting.vfcd_rev_mode       = frc_top->frc_rev_mode;//rev mode
	prm_top->comp_setting.vfcd_h_skip = 0;	//skip
	prm_top->comp_setting.fmt444_comb = 0;	//comb 8bit 444
	prm_top->comp_setting.dpe_vfce_num = 0;	//vfce start num
	prm_top->comp_setting.dpe_vfcd_num = 1;	//vfcd start num

	prm_top->dp_set_rev_mode = frc_top->frc_rev_mode;
	prm_top->fnr_sw_mode = 0;
	prm_top->vdi_sw_mode = 0;
	prm_top->sw_tbc_mode = 0;
	prm_top->sw_ctrl_en = 0;
	prm_top->src_is_1080p_nods = frc_top->src_is_1080p_nods;
	prm_top->nr_hscale_on = 0;
	// prm_top->frc_fbuf_only = frc_top->frc_fbuf_only;
	prm_top->nr_double_rst_mode = 1;
	prm_top->bbd_only = 0;
	prm_top->bbd_parallel = 0;
	prm_top->cut_win_en = 0;	// dpss_frc_cut_win_en;
	prm_top->dpe_ro_wdma_en = 0;
	prm_top->lcevc_en = 0;
	prm_top->dpe_dw_off = 0;
	prm_top->nr_aapps_up = 0;
	prm_top->nr_aapps_ds = 0;
	prm_top->nr_aapps_on = 0;
	prm_top->nr_aapps_mode = 0;
	prm_top->di_interlace = 0;	//yu.zong 2024-12-06
	prm_top->dpss_nr_byp = frc_top->dpss_nr_byp;
	dbg_h2("%s\n", __func__);
}

static void frc_state_init(void)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st) {
		dbg_h0("%s pchip_st is null\n", __func__);
		return;
	}
	state_st = &pchip_st->state_st;

	state_st->frc_init = true;
	state_st->need_chg_trig_pos = false;
	state_st->trig_pos_chg = false;
	state_st->frc_src = FROM_DEC;
	state_st->src0_disp_obuf_rdy = 0;
	state_st->mc_bypass = true;
	state_st->have_update_vfcd = false;
	state_st->mc_bypass_cnt = state_st->force_mc_byp_cnt ? state_st->force_mc_byp_cnt : 1;
	state_st->is_frc_vpp_link = false;
	state_st->need_set_phase0 = false;
	state_st->mc_set_phase0 = false;
	state_st->mc_bypass_always = 0;
	state_st->is_dos = true;
	state_st->check_fallback = 0;
	state_st->enable_last_drop = false;
	state_st->enable_seek_drop = false;
	state_st->seek_drop_work = false;
	state_st->mc_last_idx = 0xff;
	state_st->vpp_display_frame = 0xff;
	state_st->is_pause_state_last_frmae = false;
	state_st->mc_seek_idx = 0xff;
	state_st->is_seek_work_last_frmae = false;
	state_st->need_drop_dd = false;
	state_st->is_seek_bar = false;
	state_st->is_eos_flag = false;
	state_st->dae_ready = false;
	state_st->dpe_ready = false;
	state_st->mc_last_ready = false;
	state_st->dpe_mix = false;
	state_st->mv_buf_idx = 0;
	state_st->bypass_chg = false;
	state_st->mc_phase0_rdma = false;
	state_st->mc_link_available = false;
	state_st->dae0_available_cnt = 0;
	state_st->dae0_mv_valid = false;
	state_st->dae0_mv_mix_cnt = 0;
	state_st->disable_mc_link_intf = false;
	state_st->display_buf_info_cnt = 0;
	state_st->check_light_chg_mc = 0;
	state_st->need_force_mc_pre = 0;
	state_st->dae0_light_chg_done = false;

	//dae0
	state_st->dae0_film_mode = 0;
	state_st->first_excu_dae0 = 3;
	state_st->dae0_reverse = 0;
	state_st->dae0_mix_st_chg = false;
	state_st->dae0_mix_cnt = 3;

	if (state_st->force_n2m == 0)
		memset(&state_st->n2m_status, 0, sizeof(state_st->n2m_status));
	memset(&state_st->me_pcn_st, 0, sizeof(state_st->me_pcn_st));
	memset(&state_st->mc_disp_st, 0, sizeof(state_st->mc_disp_st));
	memset(&pchip_st->win_st, 0, sizeof(struct frc_cut_win_s));
	memset(&pchip_st->vinfo_st, 0, sizeof(struct disp_screen_vinfo_s));
	memset(&state_st->frc_int_st, 0, sizeof(state_st->frc_int_st));
	memset(&g_frc_work_stats, 0, sizeof(struct frc_state_s));
	vpu_initqueue(&inp_bufQ);
	state_st->frc_en = true;
}

static void frc_compress_fmt_parse(struct dpss_sub_vf_s *vfs)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;

	if (!pchip_st || !vfs)
		return;

	state_st = &pchip_st->state_st;

	if (prm_top->dpss_mode != DPSS_FRC_MODE) {
		if (prm_top->nro_fs_fmt.src_cmpr == CMPR_UN)
			state_st->compr_sel = DDR_MIF;
		else if (prm_top->nro_fs_fmt.src_cmpr == CMPR_AFRC)
			state_st->compr_sel = DDR_AFRC;
		state_st->big_fmt = prm_top->nro_fs_fmt.src_fmt;
		state_st->big_bits = prm_top->nro_fs_fmt.src_bit;
		state_st->big_plane = prm_top->nro_fs_fmt.src_plan;
	} else {
		if (VFM_IS_COMP_MODE(vfs->type))
			if (VFM_IS_COMP_AFRC(vfs->type_ext))
				state_st->compr_sel = DDR_AFRC;
			else
				state_st->compr_sel = DDR_AFBC;
		else
			state_st->compr_sel = DDR_MIF;

		if (VFM_IS_FMT_420(vfs->type))
			state_st->big_fmt = YUV420;
		else if (VFM_IS_FMT_422(vfs->type))
			state_st->big_fmt = YUV422;
		else if (VFM_IS_FMT_444(vfs->type))
			state_st->big_fmt = YUV444;

		if (vfs->bitdepth & BITDEPTH_Y10)
			state_st->big_bits = BIT_010;
		else
			state_st->big_bits = BIT_008;

		state_st->big_plane = vfs->plane_num;
	}
	dbg_h2("frc compr_sel:%d\n", state_st->compr_sel);
}

extern unsigned int dpss_dbg_top_cfg0;
void init_frc_pre_light(struct vframe_s *vf)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st)
		return;

	state_st = &pchip_st->state_st;
	state_st->dae0_bypass_mode = 1;
	state_st->dae0_mode = DAE_FRC_MODE;
	state_st->trick_play_expect = 0;
}

void init_frc_pre(struct dpss_sub_vf_s *vfs, struct dpss_ch_s *pch)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top; //ary need check
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top = NULL;
	struct dpss_frc_fw_alg_ctrl_s *frc_fw_alg_ctrl = NULL;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct PRM_DPSS_DPE *prm_dpe = &pch->c.prm_dpe;
	struct frc_debug_s *dbg_st;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pchip_st || !pfw_data) {
		DBG_ERR("frc_pre_init: frc_fw/chip is null\n");
		return;
	}
	state_st = &pchip_st->state_st;
	dbg_st =  &pchip_st->dbg_st;
	frc_top = &pfw_data->frc_top_type;

	if (pps_out_w && pps_out_h) {
		frc_top->hsize = pch->c.prm_top.is_pps ? pps_out_w : prm_top->frm_hsize;
		frc_top->vsize = pch->c.prm_top.is_pps ? pps_out_h : prm_top->frm_vsize;
	} else {
		frc_top->hsize = pch->c.prm_top.is_pps ?
			prm_dpe->dpe_nr_size.pps_hsize : prm_top->frm_hsize;
		frc_top->vsize = pch->c.prm_top.is_pps ?
			prm_dpe->dpe_nr_size.pps_vsize : prm_top->frm_vsize;
	}
	frc_top->auto_align_en = 0;
	dbg_i0("frc_pre_init::is_pps ch=%d,=%d,=%d\n",
		pch->c.ch, pch->c.prm_top.is_pps, pch->c.prm_top.is_di2pps);

	frc_top->motion_ctrl = prm_top->amdv_2_frc_frm;
	frc_top->mc_hsize = prm_top->frm_hsize;
	frc_top->mc_vsize = prm_top->frm_vsize;
	frc_top->crop_top = 0;
	frc_top->crop_left = 0;
	frc_top->crop_bottom = 0;
	frc_top->crop_right = 0;
	frc_top->need_dpe_mix = 0;
	frc_top->dpe_mix_cnt = 0;

	prm_top->mc_auto_en = frc_top->mc_auto_en;

	if (pch->c.prm_top.is_di2pps) {
		prm_top->mc_auto_en = 0;
		dbg_h2("dis mc_auto_en %d\n", prm_top->mc_auto_en);
	}

	mc_undone_cnt = 0;
	inp_undone_cnt = 0;
	me_undone_cnt = 0;
	vp_undone_cnt = 0;
	det_film_mode = 0;
	det_film_phs = 0;
	det_filmmode_chg = 0;
	bbd_init = 1;
	frc_state_init();
	display_init_queue(&display_buf_q);
	display_tag_reset();
	frc_compress_fmt_parse(vfs);
	frc_fw_alg_ctrl = &pfw_data->frc_fw_alg_ctrl;
	prm_top->frc_melogo_en = frc_fw_alg_ctrl->melogo_en;
	prm_top->frc_iplogo_en = frc_fw_alg_ctrl->iplogo_en;
	prm_top->frc_me_en = frc_fw_alg_ctrl->frc_me_en;
	prm_top->frc_vp_en = frc_fw_alg_ctrl->vp_en;
	prm_top->frc_bbd_en = frc_fw_alg_ctrl->bbd_en;
	prm_top->mc_lp_mode = state_st->mc_lp_mode;
	prm_top->use_inp_big = state_st->use_inp_big;
	prm_top->frc_dae_div4 = dbg_st->ctrl_dbg.frc_dae_div4;

	prm_top->frc_me_reverse = dbg_st->ctrl_dbg.me_reverse;
	prm_top->frc_melg_reverse = dbg_st->ctrl_dbg.me_lg_reverse;
	prm_top->frc_curlg_reverse = dbg_st->ctrl_dbg.cur_lg_reverse;
	prm_top->frc_prelg_reverse = dbg_st->ctrl_dbg.pre_lg_reverse;
	prm_top->frc_mv_reverse = dbg_st->ctrl_dbg.mv_reverse;

	prm_top->badedit_en = 1; // nr + frc default
	frc_top->badedit_en = 1; // nr + frc default
	nr_dpe_dw_cfg(prm_top);
	if (prm_top->dpe_dw_dsx == 1 && prm_top->dpe_dw_dsy == 1)
		frc_top->is_me1mc4 = 0;
	else if (prm_top->dpe_dw_dsx == 2 && prm_top->dpe_dw_dsy == 2)
		frc_top->is_me1mc4 = 1;
	else if (prm_top->dpe_dw_dsx == 2 && prm_top->dpe_dw_dsy == 1)
		frc_top->is_me1mc4 = 2;

	if (pfw_data->frc_input_cfg)
		pfw_data->frc_input_cfg(pfw_data);

	prm_top->trig_byp_dae0 = false;
	prm_top->trig_byp_mc = false;
	state_st->mc_byp_switch_on = false;
	state_st->mc_byp_switch_off = false;
	state_st->mc_ini_rdma_done = false;
	state_st->use_phase0_done = true;
	state_st->enable_mc_cnt = 0;
	state_st->src_chg = false;
	state_st->first_put_vfm = true;
	state_st->cur_fw_pause = frc_top->fw_pause;
	state_st->cur_frc_me_en = prm_top->frc_me_en;
	state_st->used_seq_vfm = false;
	state_st->pps_frc = false;

	if (state_st->force_n2m == 1) {
		frc_top->in_out_ratio = state_st->n2m_status.frc_ratio;
		dbg_f1("frc_pre_init: force_n2m = %d\n",
			frc_top->in_out_ratio);
	}
	if (state_st->unformat_bypass) {
		if (prm_top->frm_vsize * 100 / prm_top->frm_hsize > 124 &&
				prm_top->frm_hsize < 1300)
			state_st->special_format = 1;
		else
			state_st->special_format = 0;
	}
	frc_transform_check();
}

void init_frc_post(struct dpss_ch_s *pch, struct dpss_sub_vf_s *vfs)
{
	struct vinfo_s *vinfo = get_current_vinfo();
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top; //ary need check
	struct PRM_DPSS_DAE *prm_dae = prm_dpss_dae;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;

	if (!pchip_st) {
		DBG_ERR("frc_post init: pchip_st is null\n");
		return;
	}
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;

	if (prm_top->sw_tbc_ctrl_en == 1) {
		//split inp->nrdi
		w_reg_bit(DPSS_FNR_SW_DRV_CTRL1, 2, 0, 2);	//change fnr dae to sw-tbc ctrl mode

		//split nrdi->frc
		w_reg_bit(FRC_DAE_SW_CTRL0, 2, 30, 2);	//change frc dae to sw-tbc ctrl mode
		//w_reg_bit(DPSS_TOP_INT_MODE_CTRL,3,2*5,2);//change nr dpe int to frm done
		//w_reg_bit(DPSS_DPE_START_CTRL,0,0,1);//change nr dpe to hold-line start mode

		//w_reg_bit(DPSS_DPE_FRM_ST_CTRL,1,20,1);//change nr dpe tbc frm_start to reg config

		if (prm_top->dpss_mode == DPSS_FRC_MODE)
			wr(FRC_DPSS_TBC_MUX_DOUT_SEL, 0x88883180);//tbc mux, vdin->inp->me->mc->vpp
	}
	if (is_memc_game_enabled(prm_top)) {
		dpss_frc_game_post_cfg(prm_top, prm_dae);
	} else {
		w_reg_bit(FRC_DPSS_SRC_BUFF_RLS_CTRL, 0, 0, 1);
		w_reg_bit(FRC_DAE_FRM_DLY_NUM, 2, 0, 5);
		w_reg_bit(FRC_ME_TOP_CTRL, 0, 29, 1);
	}

	if (game_st->inp_ctrl) // reback inp start value
		w_reg_bit(FRC_INP_HOLD_CTRL, 0, 24, 1);

	venc_vrr_vdin();
	// prm_dpss_top.badedit_en == 0/1
	// w_reg_bit(DPSS_REG_LOOP_PHASE_ADJ, 3/0, 4, 2);
	if (prm_top->me_mc_link_en == 1 || is_memc_game_enabled(prm_top))
		w_reg_bit(DPSS_DAE_TOP_ARB_MODE, 2, 0, 2);	//reg_dae_top_arb_mode
	else
		w_reg_bit(DPSS_DAE_TOP_ARB_MODE, 1, 0, 2);	//reg_dae_top_arb_mode

	if (vinfo) {
		if (vinfo->width == 3840 && vinfo->height == 1080)
			w_reg_bit(FRC_MC_PREWR_BLANK, 4, 0, 11);
	}

	prm_top->film_hwfw_sel = 1;
	prm_top->dae_step_sel = 2;
	w_reg_bit(FRC_REG_FILM_PHS_1, prm_top->film_hwfw_sel, 16, 1);
	w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 1, 0, 8); //reset mc rdmif

	if (state_st->mc_cut_position == 1)
		w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 1, 8, 1);
	else
		w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 0, 8, 1);

	w_reg_bit(DPSS_REG_DAE_WRPT_FULL_NUM, dae_wrpt_full_num, 0, 4);
	w_reg_bit(FRC_REG_CURSOR, 0, 0, 3); //cancel dae force mix

	// nr+frc restore game frc rst mode
	w_reg_bit(FRC_REG_INP_FRM_RST_CTRL, 0, 0, 1);

	frc_set_mc_bypass(3);

	if (pchip_st && pchip_st->state_st.demo_win_en)
		dpss_frc_demo_win(1, 0); // update mc demo size
	dbg_h2("frc_post init done\n");
}

void frc_prm_top_init_vfm(struct dpss_ch_s *pch,
	struct PRM_DPSS_TOP *prm_top, struct dpss_sub_vf_s *vfms, bool is_ex_di)
{
	unsigned int vout_fr = 0;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct vinfo_s *vinfo = get_current_vinfo();

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!prm_top || !vfms || !pfw_data) {
		DBG_ERR("frc_top_init_vfm: is_ex_di:%d\n", is_ex_di);
		return;
	}

	frc_top = &pfw_data->frc_top_type;
	prm_top->frm_hsize = vfms->width;
	prm_top->frm_vsize = vfms->height;

	prm_top->amdv_frm_hsize = vfms->width;
	prm_top->amdv_frm_vsize = vfms->height;
	prm_top->amdv_org_hsize = vfms->width;
	prm_top->amdv_org_vsize = vfms->height;

	prm_top->src_h_buf_size = vfms->cvs_h;	//tmp for nv21/12
	dbg_h2("src_h_buf_size=%d\n", prm_top->src_h_buf_size);

	if (prm_top->cfg_slc == 1) {
		prm_top->slc_num = 4;
		prm_top->dpe_slc_num = 4;	//
	} else {
		prm_top->slc_num = 1;
		prm_top->dpe_slc_num = 1;	//
	}

	if (prm_top->frm_hsize * prm_top->frm_vsize < 1920 * 1080)
		prm_top->frc_fbuf_only = 1; //no dw buf
	else
		prm_top->frc_fbuf_only = 0;

	if (pch->c.case_id == TST_CASE_IDX_0002) {
		// prm_top->frc_ratio	   = DPSS_FRC_RATIO_1_2;
		if (prm_top->frm_hsize <= 1920 &&
			(prm_top->frm_hsize * prm_top->frm_vsize <= 1920 * 1080)) {
			prm_top->dae_dsx_scale  = 1;
			prm_top->dae_dsy_scale  = 1;
			prm_top->dpe_dw_dsx		= 1;
			prm_top->dpe_dw_dsy		= 1;
			prm_top->mvx_div_mode	= 1;
			prm_top->mvy_div_mode	= 1;
			prm_top->dpe_slc_num	= 2;
			prm_top->alig_hmode     = 0;
			prm_top->alig_vmode     = 0;
			dbg_i2("input is FHD\n");
		} else if (prm_top->frm_hsize <= 3840 &&
				(prm_top->frm_hsize * prm_top->frm_vsize <= 3840 * 1080)) {
			prm_top->dae_dsx_scale = 2;
			prm_top->dae_dsy_scale = 1;
			prm_top->dpe_dw_dsx    = 2;
			prm_top->dpe_dw_dsy    = 1;
			prm_top->mvx_div_mode  = 2;
			prm_top->mvy_div_mode  = 1;
			prm_top->dpe_slc_num   = 4;
			prm_top->alig_hmode    = 1;
			prm_top->alig_vmode    = 0;
			dbg_i2("input is 4K1k\n");
		} else {
			prm_top->dae_dsx_scale  = 2;
			prm_top->dae_dsy_scale  = 2;
			prm_top->dpe_dw_dsx		= 2;
			prm_top->dpe_dw_dsy		= 2;
			prm_top->mvx_div_mode	= 2;
			prm_top->mvy_div_mode	= 2;
			prm_top->dpe_slc_num	= 4;
			prm_top->alig_hmode     = 1;
			prm_top->alig_vmode     = 1;
			dbg_i2("input is UHD\n");
	}
		prm_top->fnr_sw_mode = 0;
		prm_top->cfg_seed = 1;
		prm_top->frc_en = true;
		if (prm_top->frc_ds_scale_en == 1) {
			prm_top->dpe_mc_size.frm_hsize =
				prm_top->frm_hsize >> prm_top->dae_dsx_scale;
			prm_top->dpe_mc_size.frm_vsize =
				prm_top->frm_vsize >> prm_top->dae_dsy_scale;
			prm_top->dpe_mc_size.src_hsize =
				prm_top->frm_hsize >> prm_top->dae_dsx_scale;
			prm_top->dpe_mc_size.src_vsize =
				prm_top->frm_vsize >> prm_top->dae_dsy_scale;
			prm_top->dae_dsx_scale  = 1;
			prm_top->dae_dsy_scale  = 1;
			prm_top->auto_alig_en	= 1;
			prm_top->dpe_dw_dsx		= 1;
			prm_top->dpe_dw_dsy		= 1;
			prm_top->mvx_div_mode	= 1;
			prm_top->mvy_div_mode	= 1;
			prm_top->dpe_slc_num	= 2;
			prm_top->alig_hmode     = 0;
			prm_top->alig_vmode     = 0;
			dbg_i2("dpe_mc_size frm(%d,%d),src(%d,%d)\n",
				prm_top->dpe_mc_size.frm_hsize,
				prm_top->dpe_mc_size.frm_vsize,
				prm_top->dpe_mc_size.src_hsize,
				prm_top->dpe_mc_size.src_vsize);
			// prm_top->frc_no_ds = 1;
		}
		//w_reg_bit(VPU_AXIRD_PATH_CTRL,0,0,3);

		// test game mode
		prm_top->game_mode_n2m = frc_top->game_mode & 0x1;
		prm_top->game_mode_film = (frc_top->game_mode >> 1) & 0x1;
		dbg_i2("frc_init_vfm: game_mode_n2m = %d game_mode_film = %d\n",
				prm_top->game_mode_n2m, prm_top->game_mode_film);
			// test soft contrl case
			prm_top->sw_buf_rls_en = 0;
			prm_top->sw_tbc_ctrl_en = 0;
			// prm_top->inp_done_int = 1;
			prm_top->me_mc_link_en = 0;

			if (prm_top->game_mode_n2m | prm_top->game_mode_film) {
				prm_top->dpe_game_mode = 1;
				prm_top->inp_done_int = 0;
			} else {
				prm_top->dpe_game_mode = 0;
				prm_top->inp_done_int = 1;
			}
			fnr_dpe_obuf_rls_ini = 0;
			if (prm_top->frc_fbuf_only == 1) {
				prm_top->dae_dsx_scale = 1;
				prm_top->dae_dsx_scale = 1;
			}
			if (prm_top->mc_skip_mode == 3) { // h/2, v/2
				prm_top->dpe_mc_size.frm_hsize = prm_top->frm_hsize >> 1;
				prm_top->dpe_mc_size.frm_vsize = prm_top->frm_vsize >> 1;
			} else if (prm_top->mc_skip_mode == 1) { // h, v/2
				prm_top->dpe_mc_size.frm_hsize = prm_top->frm_hsize;
				prm_top->dpe_mc_size.frm_vsize = prm_top->frm_vsize >> 1;
			} else if (prm_top->mc_skip_mode == 2) { // h/2, v
				prm_top->dpe_mc_size.frm_hsize = prm_top->frm_hsize >> 1;
				prm_top->dpe_mc_size.frm_vsize = prm_top->frm_vsize;
			}
			dbg_i2("mc_skip_mode:%d, mc_frm(%d,%d)\n", prm_top->mc_skip_mode,
				prm_top->dpe_mc_size.frm_hsize, prm_top->dpe_mc_size.frm_vsize);
		} else if (pch->c.case_id == TST_CASE_IDX_0102) {
			// frc only case is not run this flow
			prm_top->fnr_sw_mode = 0;
			prm_top->cfg_seed = 0;
			prm_top->frc_en = true;
			if (prm_top->frc_ds_scale_en == 1) {
				prm_top->dpe_mc_size.frm_hsize =
				    prm_top->frm_hsize >> prm_top->dae_dsx_scale;
				prm_top->dpe_mc_size.frm_vsize =
				    prm_top->frm_vsize >> prm_top->dae_dsy_scale;
				prm_top->dpe_mc_size.src_hsize =
				    prm_top->frm_hsize >> prm_top->dae_dsx_scale;
				prm_top->dpe_mc_size.src_vsize =
				    prm_top->frm_vsize >> prm_top->dae_dsy_scale;
			}
			//w_reg_bit(VPU_AXIRD_PATH_CTRL,0,0,3);
			// test game mode
			prm_top->game_mode_n2m = frc_top->game_mode & 0x1;
			prm_top->game_mode_film = (frc_top->game_mode >> 1) & 0x1;
			dbg_i2("frc_init_vfm: game_mode_n2m = %d game_mode_film = %d\n",
				prm_top->game_mode_n2m, prm_top->game_mode_film);
		// test soft contrl case
		prm_top->sw_buf_rls_en = 0;
		prm_top->sw_tbc_ctrl_en = 0;
		// prm_top->inp_done_int = 1;
		prm_top->me_mc_link_en = 0;

		if (prm_top->game_mode_n2m | prm_top->game_mode_film) {
			prm_top->dpe_game_mode = 1;
			prm_top->inp_done_int = 0;
		} else {
			prm_top->dpe_game_mode = 0;
			prm_top->inp_done_int = 1;
		}
		fnr_dpe_obuf_rls_ini = 0;
		if (prm_top->frm_hsize <= 1920 &&
			(prm_top->frm_hsize * prm_top->frm_vsize <= 1920 * 1080)) {
			prm_top->dae_dsx_scale  = 1;
			prm_top->dae_dsy_scale  = 1;
			prm_top->dpe_dw_dsx     = 1;
			prm_top->dpe_dw_dsy     = 1;
			prm_top->mvx_div_mode   = 1;
			prm_top->mvy_div_mode   = 1;
			prm_top->dpe_slc_num    = 2;
			dbg_i2("input is FHD\n");
		} else if (prm_top->frm_hsize <= 3840 &&
			(prm_top->frm_hsize * prm_top->frm_vsize <= 3840 * 1080)) {
			prm_top->dae_dsx_scale = 2;
			prm_top->dae_dsy_scale = 1;
			prm_top->dpe_dw_dsx    = 2;
			prm_top->dpe_dw_dsy    = 1;
			prm_top->mvx_div_mode  = 2;
			prm_top->mvy_div_mode  = 1;
			prm_top->dpe_slc_num   = 4;
			dbg_i2("input is 4K1k\n");
		} else {
			prm_top->dae_dsx_scale = 2;
			prm_top->dae_dsy_scale = 2;
			prm_top->dpe_dw_dsx    = 2;
			prm_top->dpe_dw_dsy    = 2;
			prm_top->mvx_div_mode  = 2;
			prm_top->mvy_div_mode  = 2;
			prm_top->dpe_slc_num   = 4;
			dbg_i2("input is UHD\n");
		}
	}

	if (pch->c.case_id == TST_CASE_IDX_0002 ||
		pch->c.case_id == TST_CASE_IDX_0102) {
		pch->d->frc_link = true;
	}

	if (vinfo)
		vout_fr = vinfo->sync_duration_num / vinfo->sync_duration_den;

	if (prm_top->frc_dae_div4 == 1 && vout_fr > 199 && prm_top->frm_vsize >= 1080) {
		prm_top->dpe_dw_dsx = 2;
		prm_top->dpe_dw_dsy = 2;
	}
	dbg_i2("frc link = %d\n", pch->d->frc_link);
}

static void dpss_frc_h_val_init(struct dpss_ch_s *pch)
{
	if (!pch) {
		DBG_WARN("%s:no input:\n", __func__);
		return;
	}
	memset(&pch->c.prm_top, 0, sizeof(pch->c.prm_top));
	memset(&pch->c.prm_dae, 0, sizeof(pch->c.prm_dae));
	// memset(&pch->c.prm_dpe, 0, sizeof(pch->c.prm_dpe));

	memset(&pch->c.dae_yuv_intf, 0, sizeof(pch->c.dae_yuv_intf));
	memset(&pch->c.prm_size, 0, sizeof(pch->c.prm_size));

	pch->c.prm_dae.ext_yuv_intf = &pch->c.dae_yuv_intf;
	pch->c.prm_dae.prm_size_ext = &pch->c.prm_size;
}

void dpss_frc_only_reset(unsigned int para)
{
	if (para & 0x1) {
		wr(DPSS_DPE_MC_TOP_RESET, BIT_22 + BIT_25);
		dbg_f1("mc reset bit 22+25\n");
	}
	if (para & 0x2) {
		w_reg_bit(DPSS_TOP_SOFT_RST, 0x047e, 0, 13);
		w_reg_bit(DPSS_TOP_SOFT_RST, 0x0000, 0, 13);
	}
}

void frc_only_int(struct dpss_ch_s *pch, struct dpss_sub_vf_s *vfs, struct vframe_s *vf)
{
	struct PRM_DPSS_TOP *prm_top = &pch->c.prm_top;//&prm_dpss_top;
	struct PRM_DPSS_DAE *prm_dae = &pch->c.prm_dae;//&prm_dpss_dae;
	struct PRM_DPSS_DPE *prm_dpe = &pch->c.prm_dpe;//&prm_dpss_dpe;
	struct dpss_frc_fw_alg_ctrl_s *frc_fw_alg_ctrl;
	struct dpss_user_para_s *prm_user, user_d;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	int i;
	unsigned int src = 0;

	if (!pchip_st) {
		dbg_h0("%s pchip_st is null\n", __func__);
		return;
	}
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data) {
		dbg_h0("%s pfw_data is null\n", __func__);
		return;
	}
	frc_top = &pfw_data->frc_top_type;
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;

	dpss_frc_h_val_init(pch);
	dpss_frc_only_reset(state_st->frc_only_rst);
	hw_init_part1(vf);

	// game clr
	w_reg_bit(VPU_DAE_WRAP_GMAE_MODE, 0xf, 4, 4); //4:7
	w_reg_bit(VPU_DAE_WRAP_GMAE_MODE, 0x0, 4, 4);
	w_reg_bit(DPSS_DPE_MC_TOP_RESET, 0xf, 11, 4);  //11:14
	w_reg_bit(DPSS_DPE_MC_TOP_RESET, 0x0, 11, 4);
	w_reg_bit(FRC_INP_RD_YLINE, 0xf, 20, 4);     //20:23
	w_reg_bit(FRC_INP_RD_YLINE, 0x0, 20, 4);

	w_reg_bit(VPU_DAE_WRAP_MIF_MASK, 1, 27, 1);

	//tmp here:
	for (i = 0; i < DPSS_VFM_IN_NUB; i++)
		pch->d->h_dae_vf_idx[i] = 0xff;
	dbg_h2("%s:dae_vf:clean\n", __func__);
	//..
	dpss_inp_frm_cnt	      = 0;
	dpss_dae_frm_cnt_src0	  = 0;
	dpss_dae_frm_cnt_src1	  = 0;
	dpss_dae_frm_cnt_src2	  = 0;
	dpss_dpe_nr_frm_cnt	  = 0;
	dpss_dpe_di_frm_cnt	  = 0;
	mc_undone_cnt = 0;
	inp_undone_cnt = 0;
	me_undone_cnt = 0;
	vp_undone_cnt = 0;
	dpss_mc_rls_cnt = 0;

	src0_frm_idx_cnt = 0;

	ini_cfg_frc_dae = 0;
	frc_fst_frm = 0;
	//dpss_dbg_uv_swap = 0x1f4; // only frc used
	pch->c.cnt_in = 0;
	pch->c.cnt_proce = 0;
	frc_top->auto_align_en = 1;
	frc_state_init();
	frc_compress_fmt_parse(vfs);
	hw_val_init(pch->c.ch);
	frc_fw_alg_ctrl = &pfw_data->frc_fw_alg_ctrl;
	prm_top->frc_melogo_en = frc_fw_alg_ctrl->melogo_en;
	prm_top->frc_iplogo_en = frc_fw_alg_ctrl->iplogo_en;
	prm_top->frc_me_en = frc_fw_alg_ctrl->frc_me_en;
	prm_top->frc_vp_en = frc_fw_alg_ctrl->vp_en;
	prm_top->frc_bbd_en = frc_fw_alg_ctrl->bbd_en;
	prm_top->mc_lp_mode = state_st->mc_lp_mode;
	prm_dae->dctgrd_en = 0;
	prm_dpe->dcntr_en = 0;
	prm_top->mc_auto_en = 0;
	dpss_hdr_sw(false, vf);
	dbg_h2("%s dpss_hdr_sw false\n", __func__);

	prm_user = &user_d;
	memset(prm_user, 0, sizeof(*prm_user));

	dpss_val_user_frc(pch, prm_user, vfs);
	pch->d->is_i = false;
	dbg_i1("%s:is_i:%d %d %d\n", __func__,
		pch->d->is_i,
		pch->d->is_field,
		pch->d->is_top_first);
	if (VFM_IS_COMP_MODE(vfs->type)) {
		pch->d->is_afbcd = true;
		if (VFM_IS_COMP_AFRC(vfs->type_ext))
			pch->d->is_afrcd = true;
		else
			pch->d->is_afrcd = false;
		prm_top->mc_auto_en = 0;
	} else {
		pch->d->is_afbcd = false;
		pch->d->is_afrcd = false;
		prm_top->mc_auto_en = 0;
	}
	if (VFM_IS_VDIN_SRC(vfs->source_type))
		prm_top->force_dos_mode = 0;
	else
		prm_top->force_dos_mode = 1;

	if (vfs->bitdepth & BITDEPTH_Y10)
		pch->d->is_10bit = true;
	if (VFM_IS_FMT_420(vfs->type))
		pch->d->fmt = YUV420;
	else if (VFM_IS_FMT_422(vfs->type))
		pch->d->fmt = YUV422;
	else if (VFM_IS_FMT_444(vfs->type))
		pch->d->fmt = YUV444;
	src = prm_user->src_mode;

	if (vfs->plane_num == 1)
		pch->d->plane = PLANAR_X1;
	else if (vfs->plane_num == 2)
		pch->d->plane = PLANAR_X2;
	else
		pch->d->plane = PLANAR_X3;

	if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR) {
		prm_top->little_endian = 1;
		prm_top->swap_64bit = 0;
	} else {
		prm_top->little_endian = 0;
		prm_top->swap_64bit = 1;
	}

	//dpss_dbg_irq_ko = 0x0; // frc only close fw irq
	_prm_top_init_frc(pch, prm_top, src); //path id 0 is src 0 //dpss_prm_init
	dpss_val_2_top(prm_top, prm_user);
	fpga_ucode_1217(prm_top, dpss_dbg_top_cfg0); //part of HW_Initialize 12-17
	_prm_top_init_buffer(prm_top, pch, src);
	hw_init_small_addr(prm_top, src);
	frc_prm_top_init_vfm(pch, prm_top, vfs, false);
	// pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	//if (pfw_data) {
	frc_top->hsize = prm_top->frm_hsize;
	frc_top->vsize = prm_top->frm_vsize;
	frc_top->dpss_mode = prm_top->dpss_mode;

	if (prm_top->dpe_dw_dsx == 1 && prm_top->dpe_dw_dsy == 1)
		frc_top->is_me1mc4 = 0;
	else if (prm_top->dpe_dw_dsx == 2 && prm_top->dpe_dw_dsy == 2)
		frc_top->is_me1mc4 = 1;
	else if (prm_top->dpe_dw_dsx == 2 && prm_top->dpe_dw_dsy == 1)
		frc_top->is_me1mc4 = 2;
	dbg_h2("frc_top->is_me1mc4:%d\n", frc_top->is_me1mc4);

	if (pfw_data->frc_input_cfg)
		pfw_data->frc_input_cfg(pfw_data);
	//} else {
	//	DBG_ERR("%s: frc_fw is null\n", __func__);
	//	return;
	//}
	hw_cfg_dpss_top(prm_top);
	hw_cfg_dpss_inp(prm_top, prm_dpss_inp);
	// hw_cfg_dpss_dae(DAE_FRC_MODE, prm_top, prm_dae);
	// hw_cfg_dpss_dae(DAE_FRC_MODE, prm_top, prm_dae);
	hw_cfg_dpss_dae_frc(DAE_FRC_MODE, prm_top, prm_dae);
	prm_top->film_hwfw_sel = 1;
	w_reg_bit(FRC_REG_FILM_PHS_1, prm_top->film_hwfw_sel, 16, 1);
	w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 1, 0, 8); //reset mc rdmif

	game_st->mc_idx_pre = 0;
	game_st->mc_idx_cur = 0;
	game_st->check_mc_using_buf_en = false;

	if (prm_top->sw_tbc_ctrl_en == 1) {
		//split inp->nrdi
		w_reg_bit(DPSS_FNR_SW_DRV_CTRL1, 2, 0, 2);	//change fnr dae to sw-tbc ctrl mode

		//split nrdi->frc
		w_reg_bit(FRC_DAE_SW_CTRL0, 2, 30, 2);	//change frc dae to sw-tbc ctrl mode
		//w_reg_bit(DPSS_TOP_INT_MODE_CTRL,3,2*5,2);//change nr dpe int to frm done
		//w_reg_bit(DPSS_DPE_START_CTRL,0,0,1);//change nr dpe to hold-line start mode

		//w_reg_bit(DPSS_DPE_FRM_ST_CTRL,1,20,1);//change nr dpe tbc frm_start to reg config

		if (prm_top->dpss_mode == DPSS_FRC_MODE)
			wr(FRC_DPSS_TBC_MUX_DOUT_SEL, 0x88883180);//tbc mux, vdin->inp->me->mc->vpp
	}
	if (is_memc_game_enabled(prm_top)) {
		dpss_frc_game_cfg(prm_top, prm_dae);
	} else {
		w_reg_bit(FRC_DPSS_SRC_BUFF_RLS_CTRL, 1, 0, 1);//release in order=1, 0:disorder
		w_reg_bit(FRC_DAE_FRM_DLY_NUM, 2, 0, 5);	//reg_dae_frm_dly_num
		w_reg_bit(FRC_ME_TOP_CTRL, 0, 29, 1);	//reg_me_mode_ctrl
	}

	game_st->vdin_buf_num = get_vdin_buffer_num_frc();
	w_reg_bit(FRC_AUTO_MODE_BUFF_NUM,
		game_st->vdin_buf_num, 0, 5); //set vdin buf num 1.29 from tao.yao

	frc_set_mc_bypass(3);
	venc_vrr_vdin();

	w_reg_bit(FRC_REG_CURSOR, 1, 3, 1);
	w_reg_bit(VPU_DAE_WRAP_ASYNC, 0, 25, 2);

	// prm_dpss_top.badedit_en == 0/1
	// w_reg_bit(DPSS_REG_LOOP_PHASE_ADJ, 3/0, 4, 2);

	if (prm_top->me_mc_link_en == 1 || is_memc_game_enabled(prm_top))
		// w_reg_bit(DPSS_DAE_TOP_ARB_MODE, 2, 0, 2); //reg_dae_top_arb_mode
		w_reg_bit(DPSS_DAE_TOP_ARB_MODE, 0, 0, 2); //reg_dae_top_arb_mode
	else
		w_reg_bit(DPSS_DAE_TOP_ARB_MODE, 1, 0, 2);	//reg_dae_top_arb_mode
	// hw_config_top_post(prm_top);

	if (pchip_st && pchip_st->state_st.demo_win_en)
		dpss_frc_demo_win(1, 0); // update mc demo size

	if (dpss_dbg_top_cfg0 & C_BIT31)
		f_dpss_hw_init(prm_top);
	vpu_initqueue(&inp_bufQ);
	pch->d->init = true;
}

//use this for auto mode only:
static void frc_prm_top_input_buffer_set(struct PRM_DPSS_TOP *prm_top,
					unsigned int src,
					unsigned int idx,
					struct dpss_sub_vf_s *vfms)
{
	unsigned long laddr1, laddr2;
	unsigned int *addr_t1_src, *addr_t2_src, *addr_t3_dw, *addr_t4_dw;
	unsigned int reg_t1_src, reg_t2_src, reg_t3_dw, reg_t4_dw;

	if (src > 1) {
		DBG_WARN("%s:src fix to 0:%d\n", __func__, src);
		src = 0;
	}
	if (idx >= 16)
		idx = 0;
//for frc:
	if (prm_top->frc_en) {
		dae_rd_less_one = (rd(FRC_DPSS_LLM) >> 2) & 0x1;
		dbg_h2("%s:frc:dae_rd_less_one = %d\n", __func__, dae_rd_less_one);
	}

	if (src == 0) {
		addr_t1_src = &prm_top->src0_fbuf_yaddr[idx];
		addr_t2_src = &prm_top->src0_fbuf_caddr[idx];
		addr_t3_dw = &prm_top->src0_dwbuf_yaddr[idx];
		addr_t4_dw = &prm_top->src0_dwbuf_caddr[idx];
		reg_t1_src = DPSS_SRC0_FBUF_YADDR0 + idx;
		reg_t2_src  = DPSS_SRC0_FBUF_CADDR0 + idx;
		reg_t3_dw = DPSS_SRC0_DWBUF_YADDR0 + idx;
		reg_t4_dw = DPSS_SRC0_DWBUF_CADDR0 + idx;
	} else {
		addr_t1_src = &prm_top->src1_fbuf_yaddr[idx];
		addr_t2_src = &prm_top->src1_fbuf_caddr[idx];
		addr_t3_dw = &prm_top->src1_dwbuf_yaddr[idx];
		addr_t4_dw = &prm_top->src1_dwbuf_caddr[idx];
		reg_t1_src = DPSS_SRC1_FBUF_YADDR0 + idx;
		reg_t2_src  = DPSS_SRC1_FBUF_CADDR0 + idx;
		reg_t3_dw = DPSS_SRC1_DWBUF_YADDR0 + idx;
		reg_t4_dw = DPSS_SRC1_DWBUF_CADDR0 + idx;
	}
	laddr1 = vfms->canvas0_config[0].phy_addr;
	laddr2 = vfms->canvas0_config[1].phy_addr;

	*addr_t1_src = (unsigned int)(laddr1 >> 4);
	*addr_t2_src = (unsigned int)(laddr2 >> 4);
	*addr_t3_dw =  (unsigned int)(laddr1 >> 9);
	*addr_t4_dw =  (unsigned int)(laddr2 >> 9);

	wr(reg_t1_src, *addr_t1_src);
	wr(reg_t2_src, *addr_t2_src);
	wr(reg_t3_dw, *addr_t3_dw);
	wr(reg_t4_dw, *addr_t4_dw);
	dbg_h1("%s:idx:%d\n", __func__, idx);
	dbg_h1("\treg:addr_src:0x%x = 0x%x\n", reg_t1_src, rd(reg_t1_src));
	dbg_h1("\treg:addr_src:0x%x = 0x%x\n", reg_t2_src, rd(reg_t2_src));
	dbg_h1("\treg:addr_dw:0x%x = 0x%x\n", reg_t3_dw, rd(reg_t3_dw));
	dbg_h1("\treg:addr_dw:0x%x = 0x%x\n", reg_t4_dw, rd(reg_t4_dw));
}

static void frc_prm_top_input_afbcd(struct PRM_DPSS_TOP *prm_top,
				    unsigned int idx,
				    struct dpss_sub_vf_s *vfms)
{
	unsigned long laddr1, laddr2;
	unsigned int *addr_t1_dw, *addr_t2_dw;
	unsigned int reg_t1_dw, reg_t2_dw;
	unsigned int *addr_t1_src, *addr_t2_src;
	unsigned int reg_t1_src, reg_t2_src;

	if (!vfms) {
		DBG_WARN("%s:vfm is null\n", __func__);
		return;
	}
	if (idx >= (rd(FRC_AUTO_MODE_BUFF_NUM) & 0x1f))
		idx = 0;

	if (VFM_IS_COMP_MODE(vfms->type)) {
		if (VFM_IS_COMP_AFRC(vfms->type_ext)) {
			prm_top->src0_head_yaddr[idx] = vfms->afrc_info.luma_head_addr >> 4;
			prm_top->src0_fbuf_yaddr[idx] = vfms->afrc_info.luma_body_addr >> 4;
			prm_top->src0_head_caddr[idx] = vfms->afrc_info.chrm_head_addr >> 4;
			prm_top->src0_fbuf_caddr[idx] = vfms->afrc_info.chrm_body_addr >> 4;
			dbg_h2("afrc: addr <0x%x, 0x%x> <0x%x, 0x%x>\n",
				prm_top->src0_head_yaddr[idx], prm_top->src0_fbuf_yaddr[idx],
				prm_top->src0_head_caddr[idx], prm_top->src0_fbuf_caddr[idx]);
		} else {
			prm_top->src0_head_yaddr[idx] = vfms->compHeadAddr >> 4;
			prm_top->src0_head_caddr[idx] = prm_top->src0_head_yaddr[idx];
			prm_top->src0_fbuf_yaddr[idx] = vfms->compBodyAddr >> 4;
			dbg_h2("afbcd: addr <0x%lx, 0x%x> <0x%lx, 0x%x>\n",
				vfms->compHeadAddr, prm_top->src0_head_yaddr[idx],
				vfms->compBodyAddr, prm_top->src0_fbuf_yaddr[idx]);
	}
	}

	addr_t1_dw = &prm_top->src0_dwbuf_yaddr[idx];
	addr_t2_dw = &prm_top->src0_dwbuf_caddr[idx];

	reg_t1_dw = DPSS_SRC0_DWBUF_YADDR0 + idx;
	reg_t2_dw = DPSS_SRC0_DWBUF_CADDR0 + idx;

	laddr1 = vfms->canvas0_config[0].phy_addr;
	laddr2 = vfms->canvas0_config[1].phy_addr;

	dbg_h1("\tvfms->canvas0_config[0].phy_addr = %#lx\n", laddr1);
	dbg_h1("\tvfms->canvas0_config[1].phy_addr = %#lx\n", laddr2);

	*addr_t1_dw = (unsigned int)(laddr1 >> 9);
	*addr_t2_dw = (unsigned int)(laddr2 >> 9);

	wr(reg_t1_dw, *addr_t1_dw);
	wr(reg_t2_dw, *addr_t2_dw);
	dbg_h1("%s:idx:%d\n", __func__, idx);
	dbg_h1("\tdw_reg:addr:0x%x = %#x\n", reg_t1_dw, rd(reg_t1_dw));
	dbg_h1("\tdw_reg:addr:0x%x = %#x\n", reg_t2_dw, rd(reg_t2_dw));
	if (prm_top->frc_ds_scale_en == 0) {
		if (VFM_IS_COMP_MODE(vfms->type)) {
			if (VFM_IS_COMP_AFRC(vfms->type_ext)) {
				prm_top->src0_head_yaddr[idx] =
					vfms->afrc_info.luma_head_addr >> 4;
				prm_top->src0_fbuf_yaddr[idx] =
					vfms->afrc_info.luma_body_addr >> 4;
				prm_top->src0_head_caddr[idx] =
					vfms->afrc_info.chrm_head_addr >> 4;
				prm_top->src0_fbuf_caddr[idx] =
					vfms->afrc_info.chrm_body_addr >> 4;
				dbg_h2("afrcd: addr y<%#x, %#x> c<%#x, %#x>\n",
					prm_top->src0_head_yaddr[idx],
					prm_top->src0_fbuf_yaddr[idx],
					prm_top->src0_head_caddr[idx],
					prm_top->src0_fbuf_caddr[idx]);
			} else {
				prm_top->src0_head_yaddr[idx] = vfms->compHeadAddr >> 4;
				prm_top->src0_head_caddr[idx] = prm_top->src0_head_yaddr[idx];
				prm_top->src0_fbuf_yaddr[idx] = vfms->compBodyAddr >> 4;
				dbg_h2("afbcd: addr <%#lx, %#x> <%#lx, %#x>\n",
					vfms->compHeadAddr, prm_top->src0_head_yaddr[idx],
					vfms->compBodyAddr, prm_top->src0_fbuf_yaddr[idx]);
			}
		}
	} else { // frc_ds_scale_en == 1
		if (VFM_IS_COMP_MODE(vfms->type)) {
			if (VFM_IS_COMP_AFRC(vfms->type_ext))
				dbg_h2("afrcd: luma <%#lx, %#lx> chrm:<%#lx, %#lx>\n",
						(ulong)(vfms->afrc_info.luma_head_addr >> 4),
						(ulong)(vfms->afrc_info.luma_body_addr >> 4),
						(ulong)(vfms->afrc_info.chrm_head_addr >> 4),
						(ulong)(vfms->afrc_info.chrm_body_addr >> 4));
			else
				dbg_h2("afbcd: addr <%#lx, %#lx>\n",
					vfms->compHeadAddr,
					vfms->compBodyAddr);
		}
		addr_t1_src = &prm_top->src0_fbuf_yaddr[idx];
		addr_t2_src = &prm_top->src0_fbuf_caddr[idx];
		reg_t1_src = DPSS_SRC0_FBUF_YADDR0 + idx;
		reg_t2_src  = DPSS_SRC0_FBUF_CADDR0 + idx;
		*addr_t1_src = (unsigned int)(laddr1 >> 4);
		*addr_t2_src = (unsigned int)(laddr2 >> 4);
		wr(reg_t1_src, *addr_t1_src);
		wr(reg_t2_src, *addr_t2_src);
		dbg_h1("\tsrc_reg:addr:%#x = %#x\n", reg_t1_src, rd(reg_t1_src));
		dbg_h1("\tsrc_reg:addr:%#x = %#x\n", reg_t2_src, rd(reg_t2_src));
		dbg_h2("frc_ds_scale_en==1: addr<0x%x, 0x%x>\n",
				prm_top->src0_fbuf_yaddr[idx],
				prm_top->src0_fbuf_caddr[idx]);
	}
}

bool frc_only_input_buf(struct dpss_ch_s *pch, struct dpss_frc_i_s *frc_i)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	unsigned int src = prm_top->src_mode;
	unsigned int index;
	struct dpss_sub_vf_s *vfs;
	struct vframe_s *vf;
	struct dpss_game_state_s *game_st;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return false;

	game_st = &pchip_st->game_st;

	if (!frc_i || !frc_i->in_vfm) {
		DBG_ERR("%s:no vf?\n", __func__);
		return false;
	}

	vfs = &frc_i->sub_vf_in;
	vf = frc_i->in_vfm;

	index = pch->c.in_cnt % pch->c.in_b_nub;
	if (game_st->vdin_buf_num)
		index = pch->c.in_cnt % game_st->vdin_buf_num;
	pch->c.in_cnt++;
	frc_i->inp_idx = index;
	if (pch->d->is_afbcd)
		frc_prm_top_input_afbcd(prm_top, index, vfs);
	else
		frc_prm_top_input_buffer_set(prm_top, src, index, vfs);
	dbg_h2("in:%d vdin_buf_num:%d\n", index, game_st->vdin_buf_num);
	pch->d->h_dae_vf_idx[index] = frc_i->idx;
	dbg_h2("%s:dae_vf:set:%d,%d\n", __func__, index, frc_i->idx);

	if (src == 0)
		dbg_step0_trig_input(index);
	else
		dpss_trig_input_src1(index);

	return true;
}

void frc_update_ds_scale(struct vframe_s *vfm)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;

	if (prm_top->frc_ds_scale_en == 1) {
		dbg_h1("%s vfm_type(%#x)\n", __func__, vfm->type);
		if (VFM_IS_COMP_MODE(vfm->type)) {
			vfm->type &= ~VIDTYPE_COMPRESS;
			vfm->width = prm_top->dpe_mc_size.frm_hsize;
			vfm->height = prm_top->dpe_mc_size.frm_vsize;
			dbg_h1("after: vfm_type(%#x) mc:size(%d,%d), frm(%d,%d), comp(%d,%d)\n",
				vfm->type,
				prm_top->dpe_mc_size.frm_hsize,
				prm_top->dpe_mc_size.frm_vsize,
				vfm->width, vfm->height,
				vfm->compWidth, vfm->compHeight);
		}
	}
}

void detect_axis_change(struct pvpp_dis_frc_para_in_s *in_para)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct disp_screen_vinfo_s *frc_vinfo;

	if (!in_para || !pchip_st) {
		dbg_f1("not update axis\n");
		return;
	}

	frc_vinfo = &pchip_st->vinfo_st;

	if (frc_vinfo->x_d_st != in_para->vinfo.x_d_st ||
		frc_vinfo->y_d_st != in_para->vinfo.y_d_st ||
		frc_vinfo->x_d_end != in_para->vinfo.x_d_end ||
		frc_vinfo->y_d_end != in_para->vinfo.y_d_end) {
		frc_vinfo->vinfo_chg = 1;
		update_frc_screen_vinfo(in_para);
	} else {
		frc_vinfo->vinfo_chg = 0;
	}
}

void frc_transform_check(void)
{
	struct frc_chip_st *pchip;
	struct dpss_frc_fw_data_s *pfw_data;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	int reverse, mirror;
	u32 plink_rev_mode = 0, frc_rev_mode = 0, rev_x = 0, uv_swap = 0;
	u32 rev_intf = 0;
	struct DPSS_MC0_TYPE *prm_mc;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_state_s *state_st;
	struct PRM_INTF_TYPE *pix_rmif;

	pchip = dpss_get_frc_st();
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();

	if (!pchip || !pfw_data)
		return;

	prm_mc = &pchip->prm_mc;
	pix_rmif = &pchip->mc_pix_rmif;
	frc_top = &pfw_data->frc_top_type;
	state_st = &pchip->state_st;

	reverse = frc_reverse_panel;
	mirror = frc_mirror_panel;

	if (reverse)
		plink_rev_mode |= DPSS_HV_MIRROR;
	else if (mirror & DPSS_H_MIRROR)
		plink_rev_mode |= DPSS_H_MIRROR;
	else if (mirror & DPSS_V_MIRROR)
		plink_rev_mode |= DPSS_V_MIRROR;

	rev_intf = frc_reverse_user ? 3 : 0;

	frc_rev_mode = (prm_top->dp_set_rev_mode | rev_intf) ^ plink_rev_mode;

	if (state_st->force_frc_rev_mode & 0x10)
		frc_rev_mode = state_st->force_frc_rev_mode & 0x3;
	if (!state_st->reverse_need_update)
		state_st->reverse_need_update =
			frc_rev_mode != prm_top->frc_rev_mode ? true : false;

	rev_x = frc_rev_mode & DPSS_H_MIRROR;
	if (((prm_top->dpss_mode == DPSS_FRC_MODE && prm_top->src_fs_fmt.src_cmpr == CMPR_UN) ||
		(prm_top->dpss_mode != DPSS_FRC_MODE &&
		prm_top->nro_fs_fmt.src_cmpr == CMPR_UN)) && rev_x)
		uv_swap = 1;
	prm_top->frc_rev_mode = frc_rev_mode;
	pix_rmif->uv_swap = uv_swap;
	prm_mc->mc_rev_mode = prm_top->frc_rev_mode;
	frc_top->frc_rev_mode = prm_top->frc_rev_mode & 0x3;

	dbg_f2("frc_rev_mode:%d[%d,%d,%d]force:%d uv_swap:%d,update:%d\n",
		prm_top->frc_rev_mode, prm_top->dp_set_rev_mode, rev_intf,
		plink_rev_mode, state_st->force_frc_rev_mode, pix_rmif->uv_swap,
		state_st->reverse_need_update);
}

void check_readback_reg(u8 reg_type)
{
	struct frc_chip_st *pchip_st;
	struct frc_debug_s *dbg_st;
	u32 dpss_dpe0_out_idx;
	u32 dpss_dpe1_out_idx;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;

	dbg_st = &pchip_st->dbg_st;
	if (dbg_st->ctrl_dbg.check_reg_status == 0)
		return;

	if (reg_type == BIT_0 &&
		(dbg_st->ctrl_dbg.check_reg_status & reg_type) == reg_type) {  // check mc cut reg
		dbg_f1("check: mc_cut reg(%#x,%#x), mc_phase(%#x)",
			rd(DPSS_DPE_MC_WIN_CUT_H),
			rd(DPSS_DPE_MC_WIN_CUT_V),
			rd(DPSS_DPE_MC_PHASE));
	} else if (reg_type == BIT_1 &&
		(dbg_st->ctrl_dbg.check_reg_status & reg_type) == reg_type) {
		dbg_f1("vd pps blend regs:\n");
		dbg_f1("prebld_h_size[0x1d20] = %#x\n", rd_vc(0x1d20));
		dbg_f1("prebld_h_start_end[0x1d1a] = %#x\n", rd_vc(0x1d1a));
		dbg_f1("prebld_v_start_end[0x1d1b] = %#x\n", rd_vc(0x1d1b));
		dbg_f1("pstbld_h_size[0x1d21] = %#x\n", rd_vc(0x1d21));
		dbg_f1("pstbld_h_start_end[0x1d1c] = %#x\n", rd_vc(0x1d1c));
		dbg_f1("pstbld_v_start_end[0x1d1d] = %#x\n", rd_vc(0x1d1d));
	} else if (reg_type == BIT_2 &&
		(dbg_st->ctrl_dbg.check_reg_status & reg_type) == reg_type) {
		dbg_f1("vsr pi regs:\n");
		dbg_f1("pi_en_mode[0x5048] = %#x\n", rd_vc(0x5048));
		dbg_f1("pi_in_hsc_part[0x505b] = %#x\n", rd_vc(0x505b));
		dbg_f1("pi_in_hsc_ini[0x505c] = %#x\n", rd_vc(0x505c));
		dbg_f1("pi_in_vsc_part[0x505d] = %#x\n", rd_vc(0x505d));
		dbg_f1("pi_in_vsc_ini[0x505e] = %#x\n", rd_vc(0x505e));
		dbg_f1("pi_hf_hsc_part[0x5057] =%#x\n", rd_vc(0x5057));
		dbg_f1("pi_hf_hsc_ini[0x5058] = %#x\n", rd_vc(0x5058));
		dbg_f1("pi_hf_vsc_part[0x5059] = %#x\n", rd_vc(0x5059));
		dbg_f1("pi_hf_vsc_ini[0x505a] = %#x\n", rd_vc(0x505a));
	} else if (reg_type == BIT_3 &&
		(dbg_st->ctrl_dbg.check_reg_status & reg_type) == reg_type) {
		dbg_f1("vsr safa regs:\n");
		dbg_f1("safa_pps_hsc_start_phase_step[0x5102] = %#x\n", rd_vc(0x5102));
		dbg_f1("safa_pps_vsc_start_phase_step[0x5101] = %#x\n", rd_vc(0x5101));
		dbg_f1("safa_pps_vsc_init[0x510b] = %#x\n", rd_vc(0x510b));
		dbg_f1("safa_pps_hsc_init[0x510c] = %#x\n", rd_vc(0x510c));
		dbg_f1("safa_pps_scale_idx_luma[0x5195] = %#x\n", rd_vc(0x5195));
		dbg_f1("safa_pps_scale_idx_chro[0x5197] = %#x\n", rd_vc(0x5197));
		dbg_f1("safa_pps_bot_vsc_init[0x519a] = %#x\n", rd_vc(0x519a));
	} else if (reg_type == BIT_4 &&
		(dbg_st->ctrl_dbg.check_reg_status & reg_type) == reg_type) {
		dbg_f1("vfcd-mif_scoe (%#x,%#x,%#x,%#x)\n",
			rd_vc(0x690e), rd_vc(0x690f), rd_vc(0x6916), rd_vc(0x6917));
		dbg_f1("vfcd-pix_pos (%#x,%#x,%#x,%#x)\n",
			rd_vc(0x696b), rd_vc(0x696c), rd_vc(0x696d), rd_vc(0x696e));
	} else if (reg_type == BIT_5 &&
		(dbg_st->ctrl_dbg.check_reg_status & reg_type) == reg_type) {
		dbg_f1("dpe_out_idx_regs:\n");
		dpss_dpe1_out_idx = rd(DPSS_FBUF_DPE_LOOP_IDX) & 0xff;
		dbg_f1("ro_dpe1_out_w_idx[0x83f1] = %2d [%#x]\n",
			(dpss_dpe1_out_idx >> 4), dpss_dpe1_out_idx);
		// dpss_dpe0_out_idx = rd(FRC_DPSS_DPE_OUT_IDX) & 0xff;
		dpss_dpe0_out_idx = rd(FRC_DPSS_DISP_BUFF_INFO_0);
		dbg_f1("ro_dpe0_out_r_pre/nxt_idx[0x80d0] = %2d/%2d\n",
			(dpss_dpe0_out_idx >> 2) & 0xf,
			(dpss_dpe0_out_idx >> 8) & 0xf);
	}
}

void get_nr_buf_idx(struct vframe_s *vfm, struct frc_state_s *state_st)
{
	struct dpss_nr_i_s *nr_i;

	if (!vfm || !state_st)
		return;

	nr_i = lk_get_nr_i(vfm);

	if (!nr_i)
		return;

	state_st->nr_buf_idx = nr_i->nr_buf_idx;
	pr_frc(1, "get nr_buf_idx=%d\n", state_st->nr_buf_idx);
}

void update_frc_screen_vinfo(struct pvpp_dis_frc_para_in_s *in_para)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct disp_screen_vinfo_s *frc_vinfo;

	if (!in_para || !pchip_st) {
		dbg_f1("not update frc vinfo\n");
		return;
	}

	frc_vinfo = &pchip_st->vinfo_st;

	frc_vinfo->vtotal = in_para->vinfo.vtotal;
	frc_vinfo->htotal = in_para->vinfo.htotal;
	frc_vinfo->width = in_para->vinfo.width;
	frc_vinfo->height = in_para->vinfo.height;
	frc_vinfo->frequency = in_para->vinfo.frequency;
	frc_vinfo->x_d_st = in_para->vinfo.x_d_st;
	frc_vinfo->y_d_st = in_para->vinfo.y_d_st;
	frc_vinfo->x_d_end = in_para->vinfo.x_d_end;
	frc_vinfo->y_d_end = in_para->vinfo.y_d_end;
	frc_vinfo->x_d_size = in_para->vinfo.x_d_size;
	frc_vinfo->y_d_size = in_para->vinfo.y_d_size;
}

void frc_unreg_hw(u32 ch)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	unsigned int wait_cnt = 0, vout_hz = 0, vsync_us = 0, wait_cnt_max = 200;
	struct vinfo_s *vinfo;
	u32 delay_us = 0;

	if (!pchip_st || ch)
		return;

	state_st = &pchip_st->state_st;

	state_st->dpss_reg = 0;
	vinfo = get_current_vinfo();
	if (vinfo && vinfo->sync_duration_den) {
		vout_hz = vinfo->sync_duration_num / vinfo->sync_duration_den;
		vout_hz = vinfo->brr_duration ? vinfo->brr_duration : vout_hz;
		if (vout_hz) {
			vsync_us = 1000000 / vout_hz;
			wait_cnt_max = (35 * vsync_us / 10) / 500; /* 3.5 vsync time */
		}
	}

	/* wait for frc link off */
	while (!is_vd1_link_state() && wait_cnt < wait_cnt_max) {
		usleep_range(500, 600);
		wait_cnt++;
	}

	w_reg_bit(FRC_REG_INPUT_SIZE, 0, 30, 1); //off frc hw

	/* wait fixed vsync frames before release buf*/
	if (vsync_us && state_st->frc_off_delay_vs_cnt) {
		delay_us = vsync_us * state_st->frc_off_delay_vs_cnt;
		if (delay_us > 2000000)
			delay_us = 2000000;

		if (delay_us >= 20000) {
			msleep(DIV_ROUND_UP((unsigned int)delay_us, 1000));
		} else {
			usleep_range((unsigned int)delay_us,
						(unsigned int)delay_us + 100);
		}
	}
	w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 0x0, 20, 8);

	dbg_h1("frc unreg wait_cnt:%d(%dms), wait_cnt_max:%d wait frc stop(%dms)\n",
		wait_cnt, wait_cnt * 500 / 1000, wait_cnt_max, delay_us / 1000);
}

static void frc_trick_play_level_ctrl(bool en);

void frc_unreg_clear_state(u32 ch)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;

	if (!pchip_st || ch)
		return;

	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;

	state_st->dpss_reg = 0;
	state_st->is_frc_vpp_link = 0;
	state_st->inp_alg_worked = 0;
	state_st->put_frame_cnt = 0;
	state_st->src0_disp_obuf_rdy = 0;
	state_st->frc_en = false;
	display_tag_reset();
	dpss_inp_frm_cnt = 0;
	dpss_dae_frm_cnt_src0 = 0;
	memset(&state_st->frc_int_st, 0, sizeof(state_st->frc_int_st));

	if (game_st->game_n2m || game_st->game_film) {
		// exit dpss need disable frc vrr
		game_st->off_game_mode = true;
		game_st->game_n2m = 0;
		game_st->game_film = 0;
		// venc_vrr_vdin();
		game_st->switch_game_en = true;
	}

	if (game_st->video_mute_en) {
		game_st->video_mute_en = false;
		set_video_mute(FRC_MUTE_SET, false);
	}

	frc_trick_play_level_ctrl(false);
	dpss_frc_rdma_unreg();
}

void frc_reg_update_state(u32 ch)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st || ch)
		return;
	state_st = &pchip_st->state_st;

	state_st->dpss_reg = 1;
	state_st->is_first_frame = 1;
	state_st->fast_pat_set_n2m = false;
	state_st->fast_pat_set_phase0 = false;
	dpss_frc_rdma_reg();
}

/* Test whether demo window works properly for t6w
 * input: dome window num (1/2/3/4)
 * input: style: 0 for demo, 1 for debug
 * output: number of demo window
 */
void dpss_frc_demo_win(u8 demo_num, u8 style)
{
	u32 hsize, vsize;
	u32 tmp, tmp_x, tmp_y;
	static u8 demo_style;
	struct frc_chip_st *pchip_st;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st) {
		DBG_ERR("%s pchip_st is null\n", __func__);
		return;
	}

	tmp = rd(DPSS_DPE_MC_TOP_FSIZE);
	hsize = tmp >> 16 & 0xffff;
	vsize = tmp & 0xffff;

	if (!style)
		demo_style = 0;

	if (demo_num)
		pchip_st->state_st.demo_win_en = true;
	else
		pchip_st->state_st.demo_win_en = false;

	if (demo_num == 0) {
		w_reg_bit(FRC_MC_DEMO_WINDOW, 0, 0, 5);
		w_reg_bit(DPSS_DPE_MC_MC_DBG, 0, 17, 4);
		w_reg_bit(FRC_REG_MC_DEBUG1, 0, 17, 4);
		demo_style = 0;
	} else if (demo_num == 1) {
		if (!demo_style) {
			tmp_x = (hsize / 2) << 16;
			tmp_y = (vsize - 1) << 16;
		} else if (demo_style == 1) {
			tmp_x = hsize << 16;
			tmp_y = (vsize / 2) << 16;
		} else {
			tmp_x = (hsize / 4) * 3 << 16 | (hsize / 4);
			tmp_y = (vsize / 4) * 3 << 16 | vsize / 4;
		}
		demo_style++;
		if (demo_style > 2)
			demo_style = 0;
		// set demo window-1 position
		wr(DPSS_DPE_MC_DEMO_WIN1_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN1_Y, tmp_y);
		// enable demo window1
		//w_reg_bit(DPSS_DPE_MC_MC_DBG, 0x1, 17, 4);
		//w_reg_bit(FRC_REG_MC_DEBUG1, 0x1, 17, 4);
		w_reg_bit(FRC_MC_DEMO_WINDOW, 0x18, 0, 5);
	} else if (demo_num == 2) {
		tmp_x = (hsize / 2) << 16;
		tmp_y = (vsize / 2) << 16;
		// set demo window position
		wr(DPSS_DPE_MC_DEMO_WIN1_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN1_Y, tmp_y);

		tmp_x = hsize << 16 | hsize / 2;
		tmp_y = vsize << 16 | vsize / 2;
		wr(DPSS_DPE_MC_DEMO_WIN2_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN2_Y, tmp_y);

		// enable demo window
		//w_reg_bit(DPSS_DPE_MC_MC_DBG, 0x3, 17, 4);
		//w_reg_bit(FRC_REG_MC_DEBUG1, 0x3, 17, 4);
		w_reg_bit(FRC_MC_DEMO_WINDOW, 0x1c, 0, 5);
	} else if (demo_num == 3) {
		tmp_x = (hsize / 10) * 3 << 16;
		tmp_y = vsize << 16;
		// set demo window1 position
		wr(DPSS_DPE_MC_DEMO_WIN1_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN1_Y, tmp_y);

		tmp_x = (hsize / 10) * 7 << 16 | (hsize / 10) * 3;
		tmp_y = vsize << 16;
		// set demo window2 position
		wr(DPSS_DPE_MC_DEMO_WIN2_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN2_Y, tmp_y);

		tmp_x = (hsize) << 16 | (hsize / 10) * 7;
		tmp_y = (vsize) << 16;
		// set demo window3 position
		wr(DPSS_DPE_MC_DEMO_WIN3_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN3_Y, tmp_y);

		// enable demo window
		//w_reg_bit(DPSS_DPE_MC_MC_DBG, 0x7, 17, 4);
		//w_reg_bit(FRC_REG_MC_DEBUG1, 0x7, 17, 4);
		w_reg_bit(FRC_MC_DEMO_WINDOW, 0x1e, 0, 5);
	} else if (demo_num == 4) {
		tmp_x = (hsize / 10) * 4 << 16 | hsize / 10;
		tmp_y = (vsize / 10) * 4 << 16 | vsize / 10;
		// set demo window1 position
		wr(DPSS_DPE_MC_DEMO_WIN1_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN1_Y, tmp_y);

		tmp_x = (hsize / 10) * 9 << 16 | (hsize / 10) * 6;
		tmp_y = (vsize / 10) * 4 << 16 | (vsize / 10);
		// set demo window2 position
		wr(DPSS_DPE_MC_DEMO_WIN2_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN2_Y, tmp_y);

		tmp_x = (hsize / 10) * 4 << 16 | (hsize / 10);
		tmp_y = (vsize / 10) * 9 << 16 | (vsize / 10) * 6;
		// set demo window3 position
		wr(DPSS_DPE_MC_DEMO_WIN3_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN3_Y, tmp_y);

		tmp_x = (hsize / 10) * 9 << 16 | (hsize / 10) * 6;
		tmp_y = (vsize / 10) * 9 << 16 | (vsize / 10) * 6;
		// set demo window4 position
		wr(DPSS_DPE_MC_DEMO_WIN4_X, tmp_x);
		wr(DPSS_DPE_MC_DEMO_WIN4_Y, tmp_y);

		// enable demo window
		//w_reg_bit(DPSS_DPE_MC_MC_DBG, 0xf, 17, 4);
		//w_reg_bit(FRC_REG_MC_DEBUG1, 0xf, 17, 4);
		w_reg_bit(FRC_MC_DEMO_WINDOW, 0x1f, 0, 5);
	}

	dbg_h1("%s demo_num:%d, demo_style :%d\n",
			__func__, demo_num, demo_style);
}

void frc_set_mc_bypass(u8 bypass)
{
	if (bypass == 1) {
		w_reg_bit(FRC_MC_DBG_PHASE_EN, 0x3, 16, 2);
		w_reg_bit(FRC_MC_HW_CTRL0, 0x1, 0, 2);
	} else if (bypass == 3) {
		w_reg_bit(FRC_MC_DBG_PHASE_EN, 0x3, 16, 2);
		w_reg_bit(FRC_MC_HW_CTRL0, 0x3, 0, 2);
	} else if (bypass == 0) {
		w_reg_bit(FRC_MC_DBG_PHASE_EN, 0x0, 16, 2);
		w_reg_bit(FRC_MC_HW_CTRL0, 0x0, 0, 2);
	}
}

void frc_set_mc_bypass_rdma(u8 bypass)
{
	if (bypass == 1) {
		DPSS_RDMA_WR_BIT_PRE_VS(FRC_MC_DBG_PHASE_EN, 0x3, 16, 2);
		DPSS_RDMA_WR_BIT_PRE_VS(FRC_MC_HW_CTRL0, 0x1, 0, 2);
	} else if (bypass == 3) {
		DPSS_RDMA_WR_BIT_PRE_VS(FRC_MC_DBG_PHASE_EN, 0x3, 16, 2);
		DPSS_RDMA_WR_BIT_PRE_VS(FRC_MC_HW_CTRL0, 0x3, 0, 2);
	} else if (bypass == 0) {
		DPSS_RDMA_WR_BIT_PRE_VS(FRC_MC_DBG_PHASE_EN, 0x0, 16, 2);
		DPSS_RDMA_WR_BIT_PRE_VS(FRC_MC_HW_CTRL0, 0x0, 0, 2);
	}
}

int dpss_frc_get_enable(void)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return 0;
	frc_top = &pfw_data->frc_top_type;
	return frc_top->memc_enable;
}

void frc_set_dejudder_level(u8 dejudder_level)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_game_state_s *game_st;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;

	game_st = &pchip_st->game_st;
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (pfw_data) {
		frc_top = &pfw_data->frc_top_type;
	} else {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;	// add abnormal case
	}

	pr_frc(1, "ext_ctrl: set_memc_level:%d\n", dejudder_level);
	// if (dejudder_level == pfw_data->frc_top_type.frc_memc_level)
		// return;

	if (dejudder_level == FPP_MEMC_24PFILM) {
		pfw_data->frc_top_type.frc_memc_level_1 = 2;
		pfw_data->frc_top_type.frc_memc_level = 10;
	} else {
		pfw_data->frc_top_type.frc_memc_level_1 = 0;
		pfw_data->frc_top_type.frc_memc_level = dejudder_level;
	}

	// bug fix, game frc
	if (dejudder_level > 10)
		dejudder_level = 10;
	game_st->game_deblur = (64 * dejudder_level) / 10;
	if (frc_top->game_mode) {
		pr_frc(1, "game frc: dejudder_level(mc phs):0x%x\n",
			game_st->game_deblur);
		pfw_data->frc_top_type.frc_memc_level = 10;
		if (pfw_data->frc_memc_level && is_vd1_link_state())
			pfw_data->frc_memc_level(pfw_data);
		return;
	}

	if (pfw_data->frc_memc_level)
		pfw_data->frc_memc_level(pfw_data);
}

void frc_set_deblur_level(u8 deblur_level)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_game_state_s *game_st;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;

	game_st = &pchip_st->game_st;
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (pfw_data) {
		frc_top = &pfw_data->frc_top_type;
	} else {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;	// add abnormal case
	}

	game_st->game_deblur = (64 * deblur_level) / 10;
	pr_frc(1, "ext_ctrl: deblur_level:%d\n", deblur_level);
	if (frc_top->game_mode) { // bug fix, game frc
		pfw_data->frc_top_type.frc_deblur_level = 10;
		if (pfw_data->frc_memc_level && is_vd1_link_state())
			pfw_data->frc_memc_level(pfw_data);
		pr_frc(1, "game frc: deblur_level(mc phs):0x%x\n",
			game_st->game_deblur);
		return;
	}
	if (deblur_level != pfw_data->frc_top_type.frc_deblur_level) {
		pfw_data->frc_top_type.frc_deblur_level = deblur_level;
		if (pfw_data->frc_memc_level)
			pfw_data->frc_memc_level(pfw_data);
	}
}

static void frc_trick_play_level_ctrl(bool en)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_frc_fw_data_s *pfw_data;
	u8 orig_dejudder = 0;
	u8 orig_deblur = 0;

	if (!pchip_st)
		return;

	state_st = &pchip_st->state_st;
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();

	mutex_lock(&pchip_st->trick_play_lock);
	if (en == state_st->trick_play_en) {
		mutex_unlock(&pchip_st->trick_play_lock);
		return;
	}

	if (en) {
		if (pfw_data) {
			state_st->trick_play_orig_dejudder =
				pfw_data->frc_top_type.frc_memc_level;
			state_st->trick_play_orig_deblur =
				pfw_data->frc_top_type.frc_deblur_level;
		}
		state_st->trick_play_level_saved = true;
		state_st->trick_play_en = true;
		pr_frc(1, "on, save dejudder=%d deblur=%d, force to 0\n",
			state_st->trick_play_orig_dejudder,
			state_st->trick_play_orig_deblur);
		frc_set_dejudder_level(0);
		frc_set_deblur_level(0);
	} else {
		orig_dejudder = state_st->trick_play_orig_dejudder;
		orig_deblur = state_st->trick_play_orig_deblur;
		state_st->trick_play_en = false;
		state_st->trick_play_level_saved = false;
		pr_frc(1, "off, restore dejudder=%d deblur=%d\n",
			orig_dejudder, orig_deblur);
		frc_set_dejudder_level(orig_dejudder);
		frc_set_deblur_level(orig_deblur);
	}
	mutex_unlock(&pchip_st->trick_play_lock);
}

static void frc_set_force_n2m(struct frc_state_s *state_st)
{
	if (!state_st)
		return;
	if (state_st->ui_set_n2m || state_st->dbg_set_n2m) {
		if (!state_st->force_n2m) {
			state_st->force_n2m = true;
			pr_frc(1, "force_n2m=%d\n", state_st->force_n2m);
		}
	} else if (state_st->fast_pat_set_n2m) {
		if (!state_st->force_n2m) {
			state_st->force_n2m = true;
			state_st->n2m_status.force_frc_ratio = DPSS_FRC_RATIO_1_1;
			pr_frc(1, "force_n2m=%d, force_frc_ratio=%d\n",
				state_st->force_n2m, state_st->n2m_status.force_frc_ratio);
		}
	} else {
		if (state_st->force_n2m) {
			state_st->n2m_property_change = true;
			state_st->force_n2m = false;
			pr_frc(1, "force_n2m=%d, n2m_property_change=%d\n",
				state_st->force_n2m, state_st->n2m_property_change);
		}
	}
}

static void get_vout_framerate(struct frc_state_s *state_st)
{
	struct vinfo_s *vinfo = get_current_vinfo();
	u16 out_fr_int;
	u16 out_fr_frac;

	if (!vinfo || !state_st)
		return;

	out_fr_int = vinfo->sync_duration_num / vinfo->sync_duration_den;
	out_fr_frac = (vinfo->sync_duration_num * 1000 / vinfo->sync_duration_den) % 1000;

	state_st->n2m_status.out_fr.integer = out_fr_int;
	state_st->n2m_status.out_fr.fraction = out_fr_frac;
	state_st->n2m_status.output_framerate = out_fr_int + (out_fr_frac + 500) / 1000;

	pr_frc(1, "vout:rate-%d.%d (%d)\n",
		out_fr_int, out_fr_frac, state_st->n2m_status.output_framerate);
}

static void frc_set_n2m(u32 in_fr, u32 out_fr, struct frc_state_s *state_st)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	enum DPSS_FRC_RATIO frc_ratio;
	int i;

	if (!state_st)
		return;
	if (state_st->force_n2m)
		return;

	for (i = 0; i < N2M_LIST; i++) {
		if (in_fr == n2m_table[i].input_framerate &&
				out_fr == n2m_table[i].output_framerate) {
			frc_ratio = n2m_table[i].frc_ratio;
			break;
		}
	}

	if (i == N2M_LIST) {
		dbg_f2("%s set ratio 1:1 in:%3d out:%3d\n", __func__, in_fr, out_fr);
		frc_ratio = DPSS_FRC_RATIO_1_1;
	}

	prm_top->frc_ratio = frc_ratio;
	state_st->n2m_status.frc_ratio = frc_ratio;
	dbg_f2("frc set n2m:%d\n", frc_ratio);
}

bool check_trick_play(void)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct frc_interrupt_s *frc_int_st;
	u32 in_fr;
	u32 out_fr;
	u32 actual_interval;
	u32 target_interval;
	u32 avg_interval;
	u32 actual_vsync_cnt;
	u32 target_vsync_cnt;
	u32 i;
	u32 tolerance;
	u32 tmp_time_low;
	u32 tmp_time_high;
	bool ret = false;
	bool hist = false;
	u8 hist_raw;
	u64 timestamp = sched_clock();
	static u8 expect;
	static u8 is_abnormal_last;
	static u8 trick_det_idx;
	static u8 abnormal_cnt;
	static u8 det_array[TRICK_DETECT_WIN];
	static u32 actual_interval_last;

	if (!pchip_st) {
		WARN_ON(1);
		return false;
	}

	state_st = &pchip_st->state_st;
	frc_int_st = &state_st->frc_int_st;
	if (!state_st->is_dos)
		return false;
	timestamp = div64_u64(timestamp, 1000);
	if (!frc_int_st->work_normal) {
		is_abnormal_last = 0;
		actual_interval_last = 0;
		trick_det_idx = 0;
		abnormal_cnt = 0;
		for (i = 0; i < TRICK_DETECT_WIN; i++)
			det_array[i] = 1;
		goto first;
	}
	frc_int_st->src_duration = timestamp - frc_int_st->src_timestamp;
	in_fr = state_st->n2m_status.input_framerate;
	out_fr = state_st->n2m_status.output_framerate;
	for (i = 0; i < FRAME_LIST; i++) {
		if (check_inp_duration[i].input_framerate == in_fr &&
			check_inp_duration[i].output_framerate == out_fr) {
			target_interval = expect == 0 ? check_inp_duration[i].time_interval1 :
				check_inp_duration[i].time_interval2;
			target_vsync_cnt = expect == 0 ? check_inp_duration[i].cadence1 :
				check_inp_duration[i].cadence2;
			avg_interval = check_inp_duration[i].avg_interval;
			break;
		}
	}
	if (i == FRAME_LIST)
		goto exit;

	tolerance = 500000 / state_st->n2m_status.output_framerate;
	actual_interval = state_st->frc_int_st.src_duration;
	tmp_time_low = target_interval - tolerance;
	tmp_time_high = target_interval + tolerance;
	actual_vsync_cnt = rd(DPSS_DISP_GO_FIELD_CNT) - state_st->frc_int_st.frc_vsync_cnt_ro;

	hist_raw = det_array[trick_det_idx];

	if ((actual_interval > tmp_time_low && actual_interval < tmp_time_high) ||
		actual_vsync_cnt == target_vsync_cnt) {
		if (hist_raw == 0)
			abnormal_cnt--;
		det_array[trick_det_idx] = 1;
		expect ^= 1;
		hist = true;
	} else {
		if (hist_raw == 1)
			abnormal_cnt++;
		det_array[trick_det_idx] = 0;
		hist = false;
	}

	if (is_abnormal_last &&
		actual_interval_last + actual_interval > 2 * avg_interval - tolerance &&
		actual_interval_last + actual_interval < 2 * avg_interval + tolerance) {
		expect = hist ? expect ^ 1 : expect;
		det_array[trick_det_idx] = 1;
		abnormal_cnt = hist ? abnormal_cnt - 1 : abnormal_cnt - 2;
		if (trick_det_idx == 0)
			det_array[TRICK_DETECT_WIN - 1] = 1;
		else
			det_array[trick_det_idx - 1] = 1;
		hist = true;
	}

	is_abnormal_last = !hist;
	actual_interval_last = actual_interval;

	if (abnormal_cnt >= state_st->trick_play_abnormal_level)
		ret = true;

	pr_frc(3, "%s(%d),in_fr=%d,src_dur=%5d(%d,%d)->%5d,vsync=%d->%d,ng=%d,ep=%d,ht=%d\n",
		"trick_play", ret, in_fr, frc_int_st->src_duration,
		tmp_time_low, tmp_time_high, target_interval, actual_vsync_cnt, target_vsync_cnt,
		abnormal_cnt, expect, hist);

	trick_det_idx = (trick_det_idx + 1) % TRICK_DETECT_WIN;

first:
	frc_int_st->src_timestamp = timestamp;
	frc_int_st->frc_vsync_cnt_ro = rd(DPSS_DISP_GO_FIELD_CNT);
	frc_int_st->work_normal = true;
	return ret;

exit:
	pr_frc(3, "%dfps->%dfps not support\n", in_fr, out_fr);
	return false;
}

void dpss_check_trick_play(void)
{
	bool trick_play_en = false;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st) {
		WARN_ON(1);
		return;
	}
	if (!pchip_st->state_st.trick_play_check_opt)
		return;

	trick_play_en = check_trick_play();
	if (trick_play_en != pchip_st->state_st.trick_play_en)
		dp_dynamic_detect_play_speed(trick_play_en);
}

bool  frc_dynamic_detect_play_speed(void)
{
	u32 nr_buf_stats;
	u32 nr_dae_buf_cnt;
	bool condition_flag = false;

	nr_buf_stats = (rd(DPSS_FBUF_BUF_CNT) >> 16) & 0x1F;
	nr_dae_buf_cnt = (rd(DPSS_FBUF_BUF_CTRL) >> 16) & 0x1F;
	if (nr_buf_stats > nr_dae_buf_cnt - 3)
		condition_flag = true;
	else
		condition_flag = false;
	return condition_flag;
}

void dp_dynamic_detect_play_speed(bool en)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st)
		return;

	state_st = &pchip_st->state_st;
	state_st->fast_pat_set_n2m = en;
	state_st->fast_pat_set_phase0 = en;
	frc_trick_play_level_ctrl(en);
	dbg_f1("trick play=%d\n", en);
}

enum hdr_fmt_s {
	FMT_SDR,
	FMT_HDR10,
	FMT_HDR10PLUS,
	FMT_HDR10PRIME,
	FMT_HLG,
	FMT_AMDV,
};

static enum hdr_fmt_s frc_set_hdr_flag(struct vframe_s *vfm)
{
	enum hdr_fmt_s hdr_flag = FMT_SDR;

	if (!vfm)
		return FMT_SDR;

	if (hdr_transfer_characteristic == 16 &&
			(hdr_color_primaries == 9 || hdr_color_primaries == 2))
		hdr_flag = FMT_HDR10;
	else if (hdr_transfer_characteristic == 0x30 &&
			(hdr_color_primaries == 9 || hdr_color_primaries == 2))
		hdr_flag = FMT_HDR10PLUS;
	else if (hdr_transfer_characteristic == 18 &&
			hdr_color_primaries == 9)
		hdr_flag = FMT_HLG;

	return hdr_flag;
}

void dpss_h_update_frc(struct vframe_s *vfm)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	u16 in_fr_int;
	u16 in_fr_frac;
	u32 in_fr;
	u32 out_fr;
	u32 duration;
	u32 src_w, src_h;
	bool is_dos = false;
	bool is_4k2k = false;
	char frac_str[5];
	int len;
	static u32 detect_fast_cnt;

	if (!pchip_st) {
		dbg_f1("%s pchip is null\n", __func__);
		return;
	}
	if (!vfm)
		return;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return;
	frc_top = &pfw_data->frc_top_type;
	state_st = &pchip_st->state_st;

	frc_set_force_n2m(state_st);

	in_fr = state_st->n2m_status.input_framerate;
	out_fr = state_st->n2m_status.output_framerate;

	get_vout_framerate(state_st);

	duration = vfm->duration;
	in_fr_int = 96000 / duration;
	in_fr_frac = 96000 * 1000 / duration % 1000;
	sprintf(frac_str, "%03d", in_fr_frac);
	len = strlen(frac_str);
	while (len > 0 && frac_str[len - 1] == '0') {
		frac_str[len - 1] = '\0';
		len--;
	}
	state_st->n2m_status.duration = duration;
	state_st->n2m_status.in_fr.integer = in_fr_int;
	state_st->n2m_status.in_fr.fraction = in_fr_frac;
	state_st->n2m_status.input_framerate = in_fr_int + (in_fr_frac + 500) / 1000;
	if (state_st->n2m_status.input_framerate == 59)
		state_st->n2m_status.input_framerate = 60;//duration 1617
	dbg_f1("in:rate-%d.%s (%d)\n",
		in_fr_int, len > 0 ? frac_str : "0",
		state_st->n2m_status.input_framerate);
	if (state_st->force_n2m == 1 &&
		(frc_top->in_out_ratio != state_st->n2m_status.force_frc_ratio ||
		prm_top->frc_ratio != state_st->n2m_status.force_frc_ratio)) {
		prm_top->frc_ratio = state_st->n2m_status.frc_ratio;
		frc_top->in_out_ratio = state_st->n2m_status.frc_ratio;
		state_st->n2m_status.frc_ratio = state_st->n2m_status.force_frc_ratio;
		frc_top->frc_in_frm_rate = state_st->n2m_status.input_framerate;
		frc_top->frc_out_frm_rate = state_st->n2m_status.output_framerate;
		update_n2m_info_to_fw(prm_top->frc_ratio);
		dbg_f1("force-n2m:%d, frm_rate: %d to %d\n",
				prm_top->frc_ratio,
				frc_top->frc_in_frm_rate,
				frc_top->frc_out_frm_rate);
	}

	if (in_fr != state_st->n2m_status.input_framerate ||
			out_fr != state_st->n2m_status.output_framerate)
		state_st->n2m_property_change = true;

	if (state_st->n2m_property_change) {
		state_st->n2m_property_change = false;
		in_fr = state_st->n2m_status.input_framerate;
		out_fr = state_st->n2m_status.output_framerate;
		frc_top->frc_in_frm_rate = in_fr;
		frc_top->frc_out_frm_rate = out_fr;
		frc_set_n2m(in_fr, out_fr, state_st);
		update_n2m_info_to_fw(prm_top->frc_ratio);
	}
	if (state_st->detect_speed && prm_top->dpss_mode != DPSS_FRC_MODE) {
		if (frc_dynamic_detect_play_speed())
			detect_fast_cnt++;
		else if (detect_fast_cnt > 0)
			detect_fast_cnt--;
		if (detect_fast_cnt >= state_st->detect_threshold &&
			prm_top->frc_ratio != DPSS_FRC_RATIO_1_1) {
			prm_top->frc_ratio = DPSS_FRC_RATIO_1_1;
			frc_top->in_out_ratio = DPSS_FRC_RATIO_1_1;
			update_n2m_info_to_fw(prm_top->frc_ratio);
			dbg_f1("detect-speed_n2m:%d, frm_rate: %d to %d, cnt:%d\n",
				prm_top->frc_ratio,
				frc_top->frc_in_frm_rate,
				frc_top->frc_out_frm_rate,
				detect_fast_cnt);
		} else if (detect_fast_cnt == 0 &&
			prm_top->frc_ratio != state_st->n2m_status.frc_ratio) {
			prm_top->frc_ratio = state_st->n2m_status.frc_ratio;
			frc_top->in_out_ratio = state_st->n2m_status.frc_ratio;
			update_n2m_info_to_fw(prm_top->frc_ratio);
			dbg_f1("detect-normal_n2m:%d, frm_rate: %d to %d, cnt:%d\n",
				prm_top->frc_ratio,
				frc_top->frc_in_frm_rate,
				frc_top->frc_out_frm_rate,
				detect_fast_cnt);
		}
	}

	is_dos = !VFM_IS_VDIN_SRC(vfm->source_type);
	frc_top->frc_reserved = 0;
	frc_top->frc_reserved = VFM_IS_HDMI_SRC(vfm->source_type); // BIT0 =1
	if (VFM_IS_DTV_SRC(vfm->source_type) != 0)
		frc_top->frc_reserved |= BIT_2;    //BIT_2 = 4
	src_w = (vfm->type & VIDTYPE_COMPRESS) ? vfm->compWidth : vfm->width;
	src_h = (vfm->type & VIDTYPE_COMPRESS) ? vfm->compHeight : vfm->height;
	state_st->src_frm_height = src_h;
	state_st->src_frm_width = src_w;
	if (vfm->dpss_flg != frc_top->frc_prot_mode)
		frc_top->frc_prot_mode = vfm->dpss_flg;
	is_4k2k = (src_w > 1920 && src_h > 1088);
	state_st->is_dos = is_dos;
	if (is_dos && is_4k2k) {
		if (pchip_st->chip == ID_T6W && in_fr >= 50)
			state_st->mc_bypass_always = 2;
		else if (pchip_st->chip == ID_T6X && in_fr == out_fr)
			state_st->mc_bypass_always = 1;
		else
			state_st->mc_bypass_always = 0;
		dbg_f2("is_dos=%d is_4k2k=%d(%d,%d) mc_bypass_always=%d\n",
			is_dos, is_4k2k, src_w, src_h, state_st->mc_bypass_always);
	}

	if (vfm->type_ext & (VIDTYPE_EXT_DPSS_EOS | VIDTYPE_EXT_PAUSE_FRAME) &&
			!state_st->need_drop_dd && !state_st->is_seek_bar) {
		state_st->need_drop_dd = true;
		dbg_f2("need_drop_dd=%d\n", state_st->need_drop_dd);
	} else if (!(vfm->type_ext & (VIDTYPE_EXT_DPSS_EOS | VIDTYPE_EXT_PAUSE_FRAME)) &&
			state_st->need_drop_dd) {
		state_st->need_drop_dd = false;
		dbg_f2("need_drop_dd=%d\n", state_st->need_drop_dd);
	}

	state_st->need_inp_ofrm_vld = vfm->type_ext & VIDTYPE_EXT_PAUSE_FRAME;

	if (state_st->is_seek_bar && !(vfm->type_ext & VIDTYPE_EXT_DPSS_EOS))
		state_st->is_seek_bar = false;
	if (state_st->is_eos_flag && !(vfm->type_ext & VIDTYPE_EXT_DPSS_EOS))
		state_st->is_eos_flag = false;

	frc_top->hdr_flag = (u8)frc_set_hdr_flag(vfm);
	dbg_f2("hdr_flag=%d\n", frc_top->hdr_flag);
}

static void frc_parse_vfcd_format(u32 format_value,
		unsigned int *fmt, unsigned int *bit, unsigned int *plan)
{
	unsigned int tmp;

	tmp = (format_value >> 8) & 0x3;
	if (tmp == 0)
		*bit = BIT_008;
	else if (tmp == 1)
		*bit = BIT_010;
	else
		*bit = BIT_012;

	tmp = (format_value >> 6) & 0x3;
	if (tmp == 0)
		*fmt = YUV444;
	else if (tmp == 1)
		*fmt = YUV422;
	else
		*fmt = YUV420;

	tmp = (format_value >> 4) & 0x3;
	if (tmp == 0)
		*plan = PLANAR_X1;
	else if (tmp == 1)
		*plan = PLANAR_X2;
	else
		*plan = PLANAR_X3;
}

static unsigned int frc_parse_compression(u32 format_value)
{
	unsigned int tmp = (format_value >> 16) & 0x3;

	if (tmp == 1)
		return CMPR_AFBC;
	else if (tmp == 3)
		return CMPR_AFRC;
	else
		return CMPR_UN;
}

static void frc_display_vfcd_info(u32 rmif_id, const char *name)
{
	u32 regs_ofst, format_value, vfcd_ro_stats;
	unsigned int cur_fmt, cur_plan, cur_bit, cur_cmpr;
	u32 frm_size, src_size, pad_en;
	u32 frm_width, frm_height, src_width, src_height;

	regs_ofst = get_vfcd_regs_ofst(rmif_id);

	format_value = rd_vc(RMIF_TOP_CTRL + regs_ofst);
	frc_parse_vfcd_format(format_value, &cur_fmt, &cur_bit, &cur_plan);

	format_value = rd_vc(VFCD_TOP_CTRL0 + regs_ofst);
	cur_cmpr = frc_parse_compression(format_value);

	vfcd_ro_stats = rd_vc(RMIF_RO_STAT + regs_ofst);
	PR_FRC("vfcd_%s fmt= %s, bit= %s, plane= %s, cmpr= %s, rmif_stat= %#x\n",
			name, vid_src_fmt_str[cur_fmt], vid_src_fmt_str[cur_bit],
			vid_src_fmt_str[cur_plan], vid_src_fmt_str[cur_cmpr],
			vfcd_ro_stats);

	// LUMA rmif size
	frm_size = rd_vc(LUMA_RMIF_SCOPE_X + regs_ofst);
	src_size = rd_vc(LUMA_RMIF_SCOPE_Y + regs_ofst);
	frm_width = frm_size & 0x1FFF;
	frm_height = (frm_size >> 16) & 0x1FFF;
	src_width = src_size & 0x1FFF;
	src_height = (src_size >> 16) & 0x1FFF;
	PR_FRC("%s_luma_rmif_start [%d, %d], end [%d, %d]\n",
		name, frm_width, src_width, frm_height, src_height);

	// CHRM rmif size
	frm_size = rd_vc(CHRM_RMIF_SCOPE_X + regs_ofst);
	src_size = rd_vc(CHRM_RMIF_SCOPE_Y + regs_ofst);
	frm_width = frm_size & 0x1FFF;
	frm_height = (frm_size >> 16) & 0x1FFF;
	src_width = src_size & 0x1FFF;
	src_height = (src_size >> 16) & 0x1FFF;
	PR_FRC("%s_chrm_rmif_start [%d, %d], end [%d, %d]\n",
		name, frm_width, src_width, frm_height, src_height);

	// LUMA pic size
	frm_size = rd_vc(VFCD_LUMA_PIC_XPOS + regs_ofst);
	src_size = rd_vc(VFCD_LUMA_PIC_YPOS + regs_ofst);
	frm_width = frm_size & 0x1FFF;
	frm_height = (frm_size >> 16) & 0x1FFF;
	src_width = src_size & 0x1FFF;
	src_height = (src_size >> 16) & 0x1FFF;
	PR_FRC("%s_luma_pic_start [%d, %d], end [%d, %d]\n",
		name, frm_height, src_height, frm_width, src_width);

	// CHRM pic size
	frm_size = rd_vc(VFCD_CHRM_PIC_XPOS + regs_ofst);
	src_size = rd_vc(VFCD_CHRM_PIC_YPOS + regs_ofst);
	frm_width = frm_size & 0x1FFF;
	frm_height = (frm_size >> 16) & 0x1FFF;
	src_width = src_size & 0x1FFF;
	src_height = (src_size >> 16) & 0x1FFF;
	PR_FRC("%s_chrm_pic_start [%d, %d], end [%d, %d]\n",
		name, frm_height, src_height, frm_width, src_width);

	// PAD info
	frm_size = rd_vc(VFCD_LUMA_PAD_SIZE + regs_ofst);
	src_size = rd_vc(VFCD_CHRM_PAD_SIZE + regs_ofst);
	pad_en = (frm_size >> 29) & 0x1;
	frm_width = frm_size & 0x1FFF;
	frm_height = (frm_size >> 16) & 0x1FFF;
	src_width = src_size & 0x1FFF;
	src_height = (src_size >> 16) & 0x1FFF;
	PR_FRC("%s_pad_en %d pad_luma_size [%d, %d], pad_chrm_size [%d, %d]\n",
		name, pad_en, frm_width, frm_height, src_width, src_height);

	//reverse
	frm_size = rd_vc(RMIF_TOP_CTRL + regs_ofst) & 0x3;
	src_size = (rd_vc(VFCD_AFBC_MODE + regs_ofst) >> 26) & 3;
	PR_FRC("%s_reverse [mif:%2d, compr:%2d]\n", name, frm_size, src_size);
}

void dpss_frc_check_reg_stats(void)
{
	u32 frm_size, src_size, det_size;
	u32 frm_height, frm_width, src_height, src_width;
	u32 det_height, det_width, frm_hofst;
	u32 mc_tmp_stats, nr_tmp_stats, di_tmp_stats;
	u32 frc_stats, nr_stats, di_stats;
	const char *dae_type;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;

	// read basic info
	frm_size = rd(FRC_INP_SW_FRM_ALIGNED_SIZE);
	frm_height = frm_size & 0x1FFF;
	frm_width = (frm_size >> 16) & 0x1FFF;
	src_size = rd(FRC_INP_SW_FRM_ORIGINAL_SIZE);
	src_height = src_size & 0x1FFF;
	src_width = (src_size >> 16) & 0x1FFF;
	det_size = rd(FRC_INP_SW_DETECT_SIZE);
	det_height = det_size & 0x1FFF;
	det_width = (det_size >> 16) & 0x1FFF;

	PR_FRC("inp_size frm= [%d,%d], src= [%d,%d], det= [%d,%d]\n",
		frm_width, frm_height, src_width, src_height,
		det_width, det_height);

	// read proc status
	frc_stats = rd(DPSS_FRC_PROC_STATUS);
	nr_stats = rd(DPSS_FBUF_PROC_STATUS);
	di_stats = rd(DPSS_FBUF_PROC_STATUS + (0x86 - 0x83) * 256);

	PR_FRC("frc_status\t: inp= %s, dae0= %s, dpe= %s\n",
		stats_fmt_str[min_t(u32, (frc_stats >> 16) & 0x7, 6)],
		stats_fmt_str[min_t(u32, (frc_stats >> 8) & 0x7, 6)],
		stats_fmt_str[min_t(u32, frc_stats & 0x7, 6)]);
	PR_FRC("nr__status\t: dae= %s, dpe= %s\n",
		stats_fmt_str[min_t(u32, (nr_stats >> 16) & 0x7, 6)],
		stats_fmt_str[min_t(u32, nr_stats & 0x7, 6)]);
	PR_FRC("di__status\t: dae= %s, dpe= %s\n",
		stats_fmt_str[min_t(u32, (di_stats >> 16) & 0x7, 6)],
		stats_fmt_str[min_t(u32, di_stats & 0x7, 6)]);

	// gat dae info
	mc_tmp_stats = (frc_stats >> 8) & 0x7;
	nr_tmp_stats = (nr_stats >> 16) & 0x7;
	di_tmp_stats = (di_stats >> 16) & 0x7;

	frm_size = rd(VPU_DAE_WRAP_SW_SIZE0);
	frm_width = frm_size & 0x1FFF;
	frm_height = (frm_size >> 16) & 0x1FFF;
	src_size = rd(VPU_DAE_WRAP_SW_SIZE1);
	src_width = src_size & 0x1FFF;
	src_height = (src_size >> 16) & 0x1FFF;

	if (mc_tmp_stats == 0x3)
		dae_type = "frc_dae";
	else if (nr_tmp_stats == 0x3)
		dae_type = "nr_dae";
	else if (di_tmp_stats == 0x3)
		dae_type = "di_dae";
	else
		dae_type = "com_dae";

	PR_FRC("%s inp_size\t= [%d, %d], me_size [%d, %d]\n",
		dae_type, frm_width, frm_height, src_width, src_height);

	// MC size
	frm_size = rd(DPSS_DPE_MC_TOP_FSIZE);
	src_size = rd(DPSS_DPE_MC_SRC_FSIZE);
	frm_height = frm_size & 0x1FFF;
	frm_width = (frm_size >> 16) & 0x1FFF;
	src_height = src_size & 0x1FFF;
	src_width = (src_size >> 16) & 0x1FFF;
	PR_FRC("mc_size frame\t= [%d, %d], src= [%d, %d]\n",
		frm_width, frm_height, src_width, src_height);

	// sub mif size
	PR_FRC("cut_win_align_posi\t= [%d, %d][%d, %d]\n",
		prm_top->prm_cut_win.win_hbgn_align, prm_top->prm_cut_win.win_vbgn_align,
		prm_top->prm_cut_win.win_hend_align, prm_top->prm_cut_win.win_vend_align);
	PR_FRC("cut_win_align_size\t= [%d, %d]\n",
		prm_top->prm_cut_win.win_hsize_align,
		prm_top->prm_cut_win.win_vsize_align);
	// cut info
	frm_size = rd(DPSS_DPE_MC_WIN_CUT_H);
	src_size = rd(DPSS_DPE_MC_WIN_CUT_V);
	frm_height = frm_size & 0x1FFF;
	frm_width = (frm_size >> 16) & 0x1FFF;
	src_height = src_size & 0x1FFF;
	src_width = (src_size >> 16) & 0x1FFF;
	PR_FRC("mc cut enable\t= %d\n", (rd(DPSS_DPE_MC_MIF_CTRL0) >> 8) & 0x1);
	PR_FRC("cut posi after mc\t= [%d, %d], [%d, %d]\n",
		frm_height, src_height, frm_width, src_width);
	PR_FRC("cut size after mc\t= [%d, %d]\n",
		frm_width - frm_height + 1, src_width - src_height + 1);

	// mc_sub_mif
	frc_mc_sub_rmif_info(0, "pre_lg");
	frc_mc_sub_rmif_info(1, "cur_lg");
	frc_mc_sub_rmif_info(2, "mv");
	frc_mc_sub_rmif_info(3, "me_lg");

	// VFCD MC0   MC1 info
	frc_display_vfcd_info(DPSS_RMIF_MC0, "mc0");
	frc_display_vfcd_info(DPSS_RMIF_MC1, "mc1");

	// VPU NR post info
	frm_width = rd(VPU_POST_NR_SLC_ACT_HSIZE_0);
	frm_hofst = rd(VPU_POST_NR_SLC_ACT_HSIZE_1);
	PR_FRC("vpu_nr_post_slc_hor_size\t= [%d, %d, %d, %d]\n",
		frm_width & 0xFFFF, (frm_width >> 16) & 0xFFFF,
		frm_hofst & 0xFFFF, (frm_hofst >> 16) & 0xFFFF);

	//frm_vofst = rd(VPU_POST_NR_SLC_OVLP_SIZE);
	//PR_FRC("vpu_nr_post_slc_ovlp_size\t= [%d, %d, %d, %d]\n",
	//	frm_vofst & 0xFF, (frm_vofst >> 8) & 0xFF,
	//	(frm_vofst >> 16) & 0xFF, (frm_vofst >> 24) & 0xFF);
	//frm_height = rd(VPU_NR_OUT_CROP);
	//PR_FRC("vpu_nr_out_crop\t= [%d, %d, %d, %d]\n",
	//	(frm_height >> 16) & 0xFF, (frm_height >> 24) & 0xFF,
	//	frm_height & 0xFF, (frm_height >> 8) & 0xFF);
}

void dpss_frc_set_memc_enable(u8 function, u8 enable)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_fw_alg_ctrl_s *frc_fw_alg_ctrl;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return;
	frc_fw_alg_ctrl = (struct dpss_frc_fw_alg_ctrl_s *)&pfw_data->frc_fw_alg_ctrl;

	PR_FRC("%s func:%x, enable:%d\n",
			__func__, function, enable);
	switch (function) {
	case FRC_ME_FUNC:
		prm_top->frc_me_en = enable;
		frc_fw_alg_ctrl->frc_me_en = enable;
		break;
	case FRC_VP_FUNC:
		prm_top->frc_vp_en = enable;
		frc_fw_alg_ctrl->vp_en = enable;
		break;
	case FRC_BBD_FUNC:
		prm_top->frc_bbd_en = enable;
		frc_fw_alg_ctrl->bbd_en = enable;
		break;
	case FRC_MELG_FUNC:
		prm_top->frc_melogo_en = enable;
		frc_fw_alg_ctrl->melogo_en = enable;
		break;
	case FRC_IPLG_FUNC:
		prm_top->frc_iplogo_en = enable;
		frc_fw_alg_ctrl->iplogo_en = enable;
		break;
	default:
		break;
	}
}

void dpss_frc_set_reverse_enable(u8 function, u8 enable)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	struct frc_debug_s *dbg_st;

	if (!pchip_st)
		return;

	dbg_st =  &pchip_st->dbg_st;
	PR_FRC("%s func:%x, reverse:%d\n",
			__func__, function, enable);
	switch (function) {
	case FRC_ME_FUNC:
		prm_top->frc_me_reverse = enable;
		dbg_st->ctrl_dbg.me_reverse = enable;
		break;
	case FRC_PRE_LG_FUNC:
		prm_top->frc_prelg_reverse = enable;
		dbg_st->ctrl_dbg.pre_lg_reverse = enable;

		break;
	case FRC_CUR_LG_FUNC:
		prm_top->frc_curlg_reverse = enable;
		dbg_st->ctrl_dbg.cur_lg_reverse = enable;
		break;

	case FRC_MV_FUNC:
		prm_top->frc_mv_reverse = enable;
		dbg_st->ctrl_dbg.mv_reverse = enable;
		break;

	case FRC_MELG_FUNC:
		prm_top->frc_melg_reverse = enable;
		dbg_st->ctrl_dbg.me_lg_reverse = enable;
		break;

	default:
		break;
	}
}

void update_n2m_info_to_fw(enum DPSS_FRC_RATIO frc_ratio)
{
	u32 irn = 1, irm = 1;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return;

	frc_top = &pfw_data->frc_top_type;
	get_n2m_value_from_frc_ratio(frc_ratio, &irn, &irm);
	frc_top->frc_input_n = irn;
	frc_top->frc_output_m = irm;
	frc_top->in_out_ratio = frc_ratio;
}

void get_n2m_value_from_frc_ratio(enum DPSS_FRC_RATIO frc_ratio, u32 *inp_n, u32 *outp_m)
{
	switch (frc_ratio) {
	case DPSS_FRC_RATIO_1_1:
		*inp_n = 1;
		*outp_m = 1;
		break;
	case DPSS_FRC_RATIO_1_2:
		*inp_n = 1;
		*outp_m = 2;
		break;
	case DPSS_FRC_RATIO_2_3:
		*inp_n = 2;
		*outp_m = 3;
		break;
	case DPSS_FRC_RATIO_2_5:
		*inp_n = 2;
		*outp_m = 5;
		break;
	case DPSS_FRC_RATIO_5_6:
		*inp_n = 5;
		*outp_m = 6;
		break;
	case DPSS_FRC_RATIO_5_12:
		*inp_n = 5;
		*outp_m = 12;
		break;
	case DPSS_FRC_RATIO_2_9:
		*inp_n = 2;
		*outp_m = 9;
		break;
	case DPSS_FRC_RATIO_2_15:
		*inp_n = 2;
		*outp_m = 15;
		break;
	case DPSS_FRC_RATIO_1_4:
		*inp_n = 1;
		*outp_m = 4;
		break;
	case DPSS_FRC_RATIO_1_5:
		*inp_n = 1;
		*outp_m = 5;
		break;
	case DPSS_FRC_RATIO_1_6:
		*inp_n = 1;
		*outp_m = 6;
		break;
	case DPSS_FRC_RATIO_1_3:
		*inp_n = 1;
		*outp_m = 3;
		break;
	case DPSS_FRC_RATIO_3_5:
		*inp_n = 3;
		*outp_m = 5;
		break;
	case DPSS_FRC_RATIO_3_10:
		*inp_n = 3;
		*outp_m = 10;
		break;
	case DPSS_FRC_RATIO_4_5:
		*inp_n = 4;
		*outp_m = 5;
		break;
	case DPSS_FRC_RATIO_1_8:
		*inp_n = 1;
		*outp_m = 8;
		break;
	case DPSS_FRC_RATIO_1_10:
		*inp_n = 1;
		*outp_m = 10;
		break;
	case DPSS_FRC_RATIO_1_12:
		*inp_n = 1;
		*outp_m = 12;
		break;
	case DPSS_FRC_RATIO_1_20:
		*inp_n = 1;
		*outp_m = 20;
		break;
	default:
		*inp_n = 1;
		*outp_m = 1;
		break;
	}
}

const char * const mc_csc_str[] = {
	"CSC_OFF",
	"RGB_YUV709L",
	"RGB_YUV709F",
	"YUV709L_RGB",
	"YUV709F_RGB",
	"PAT_RED",
	"PAT_GREEN",
	"PAT_BLUE",
	"PAT_WHITE",
	"PAT_BLACK",
	"RETORE_DEF",
};

void dpss_frc_get_init_csc(void)
{
	struct frc_chip_st *pchip_st;
	struct frc_mc_csc_set_s *mc_csc_s;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;

	mc_csc_s = &pchip_st->init_csc;
	mc_csc_s->coef00_01 = rd(FRC_MC_CSC_COEF_00_01);
	mc_csc_s->coef02_10 = rd(FRC_MC_CSC_COEF_02_10);
	mc_csc_s->coef11_12 = rd(FRC_MC_CSC_COEF_11_12);
	mc_csc_s->coef20_21 = rd(FRC_MC_CSC_COEF_20_21);
	mc_csc_s->coef22 = rd(FRC_MC_CSC_COEF_22);
	mc_csc_s->pre_offset01 = rd(FRC_MC_CSC_OFFSET_INP01);
	mc_csc_s->pre_offset2 = rd(FRC_MC_CSC_OFFSET_INP2);
	mc_csc_s->pst_offset01 = rd(FRC_MC_CSC_OFFSET_OUP01);
	mc_csc_s->pst_offset2 = rd(FRC_MC_CSC_OFFSET_OUP2);
	mc_csc_s->enable =
			(rd(FRC_MC_CSC_CTRL) >> 3) & BIT_0;

	pr_frc(1, "%s,mc_csc_en:%d mtx(%x-%x-%x)\n",
		__func__,
		mc_csc_s->enable,
		mc_csc_s->coef00_01,
		mc_csc_s->pre_offset01,
		mc_csc_s->pre_offset01);
}

void dpss_frc_mtx_cfg(enum frc_mc_mtx_csc_e mtx_csc)
{
	struct frc_chip_st *pchip_st;
	struct frc_mc_csc_set_s *mc_csc_s;
	unsigned int pre_offset01 = 0;
	unsigned int pre_offset2 = 0;
	unsigned int pst_offset01 = 0x0200, pst_offset2 = 0x0200;
	unsigned int coef00_01 = 0, coef02_10 = 0, coef11_12 = 0;
	unsigned int coef20_21 = 0, coef22 = 0;
	unsigned int en = 1;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;

	mc_csc_s = &pchip_st->init_csc;
	switch (mtx_csc) {
	case CSC_OFF:
		en = 0;
		break;
	case RGB_YUV709L:
		coef00_01 = 0x00bb0275;
		coef02_10 = 0x003f1f99;
		coef11_12 = 0x1ea601c2;
		coef20_21 = 0x01c21e67;
		coef22 = 0x00001fd7;
		pre_offset01 = 0x0;
		pre_offset2 = 0x0;
		pst_offset01 = 0x00400200;
		pst_offset2 = 0x00000200;
		break;
	case RGB_YUV709F:
		coef00_01 = 0xda02dc;
		coef02_10 = 0x4a1f8b;
		coef11_12 = 0x1e750200;
		coef20_21 = 0x2001e2f;
		coef22 = 0x1fd0;
		pre_offset01 = 0x0;
		pre_offset2 = 0x0;
		pst_offset01 = 0x200;
		pst_offset2 = 0x200;
		break;
	case YUV709L_RGB:
		coef00_01 = 0x04A80000;
		coef02_10 = 0x072C04A8;
		coef11_12 = 0x1F261DDD;
		coef20_21 = 0x04A80876;
		coef22 = 0x0;
		pre_offset01 = 0x1fc01e00;
		pre_offset2 = 0x000001e00;
		pst_offset01 = 0x0;
		pst_offset2 = 0x0;
		break;
	case YUV709F_RGB:
		coef00_01 = 0x04000000;
		coef02_10 = 0x064D0400;
		coef11_12 = 0x1F411E21;
		coef20_21 = 0x0400076D;
		coef22 = 0x0;
		pre_offset01 = 0x000001e00;
		pre_offset2 = 0x000001e00;
		pst_offset01 = 0x0;
		pst_offset2 = 0x0;
		break;
	case PAT_RD:
		coef00_01 = 0x0;
		coef02_10 = 0x0;
		coef11_12 = 0x0;
		coef20_21 = 0x0;
		coef22 = 0x0;
		pst_offset01 = 0x0;
		pst_offset2 = 0xFFF;
		break;
	case PAT_GR:
		coef00_01 = 0x0;
		coef02_10 = 0x0;
		coef11_12 = 0x0;
		coef20_21 = 0x0;
		coef22 = 0x0;
		pst_offset01 = 0x0FFF0000;
		pst_offset2 = 0x0;
		break;
	case PAT_BU:
		coef00_01 = 0x0;
		coef02_10 = 0x0;
		coef11_12 = 0x0;
		coef20_21 = 0x0;
		coef22 = 0x0;
		pst_offset01 = 0x0FFF;
		pst_offset2 = 0x0;
		break;
	case PAT_WT:
		coef00_01 = 0x0;
		coef02_10 = 0x0;
		coef11_12 = 0x0;
		coef20_21 = 0x0;
		coef22 = 0x0;
		pst_offset01 = 0x0FFF0FFF;
		pst_offset2 = 0x0200;
		break;
	case PAT_BK:
		coef00_01 = 0x0;
		coef02_10 = 0x0;
		coef11_12 = 0x0;
		coef20_21 = 0x0;
		coef22 = 0x0;
		pst_offset01 = 0x0200;
		pst_offset2 = 0x0200;
		break;
	case DEFAULT:
		coef00_01 = mc_csc_s->coef00_01;
		coef02_10 = mc_csc_s->coef02_10;
		coef11_12 = mc_csc_s->coef11_12;
		coef20_21 = mc_csc_s->coef20_21;
		coef22 = mc_csc_s->coef22;
		pre_offset01 = mc_csc_s->pre_offset01;
		pre_offset2 = mc_csc_s->pre_offset2;
		pst_offset01 = mc_csc_s->pst_offset01;
		pst_offset2 = mc_csc_s->pst_offset2;
		en = mc_csc_s->enable;
		break;
	default:
		pr_frc(1, "invalid CSC mode: %d, using defaults\n",
				mtx_csc);
		coef00_01 = 0x0;
		coef02_10 = 0x0;
		coef11_12 = 0x0;
		coef20_21 = 0x0;
		coef22 = 0x0;
		pst_offset01 = 0x0200;
		pst_offset2 = 0x0200;
		en = 0;  // invalid case
		break;
	}

	wr(FRC_MC_CSC_OFFSET_INP01, pre_offset01);
	wr(FRC_MC_CSC_OFFSET_INP2, pre_offset2);
	wr(FRC_MC_CSC_COEF_00_01, coef00_01);
	wr(FRC_MC_CSC_COEF_02_10, coef02_10);
	wr(FRC_MC_CSC_COEF_11_12, coef11_12);
	wr(FRC_MC_CSC_COEF_20_21, coef20_21);
	wr(FRC_MC_CSC_COEF_22, coef22);
	wr(FRC_MC_CSC_OFFSET_OUP01, pst_offset01);
	wr(FRC_MC_CSC_OFFSET_OUP2, pst_offset2);
	w_reg_bit(FRC_MC_CSC_CTRL, en, 3, 1);
	pr_frc(1, "%s, en:%d, mtx csc : %s\n",
		__func__, en, mc_csc_str[mtx_csc]);
}

void dpss_frc_set_mc_pattern(u8 enpat)
{
	u8 realpattern =  4;

	if (enpat) {
		realpattern = realpattern + enpat;
		if (realpattern > 9)
			realpattern = 9;
		dpss_frc_mtx_cfg(realpattern);
	} else {
		dpss_frc_mtx_cfg(DEFAULT);
	}
}

void dpss_frc_pattern_dbg_ctrl(void)
{
	struct frc_chip_st *pchip_st;
	struct frc_debug_s *dbg_st;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;
	dbg_st = &pchip_st->dbg_st;
	if (!dbg_st->pat_dbg.pat_en)
		return;
	dpss_frc_set_mc_pattern(dbg_st->pat_dbg.pat_color);
}

void dpss_frc_resume(void)
{
	struct dpss_frc_fw_data_s *pfw_data;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data) {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;
	}
	if (pfw_data->frc_fw_reinit)
		pfw_data->frc_fw_reinit(pfw_data);
}

void update_mc_cut_size_to_fw(u16 mc_hsize, u16 mc_vsize,
				u16 crop_top, u16 crop_left, u16 crop_bottom, u16 crop_right)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data) {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;
	}

	frc_top = &pfw_data->frc_top_type;

	frc_top->mc_hsize = mc_hsize;
	frc_top->mc_vsize = mc_vsize;
	if (frc_top->frc_rev_mode == 3) {
		frc_top->crop_top = crop_bottom;
		frc_top->crop_left = crop_right;
		frc_top->crop_bottom = crop_top;
		frc_top->crop_right = crop_left;
	} else {
		frc_top->crop_top = crop_top;
		frc_top->crop_left = crop_left;
		frc_top->crop_bottom = crop_bottom;
		frc_top->crop_right = crop_right;
	}
	if (pfw_data->frc_input_cfg)
		pfw_data->frc_input_cfg(pfw_data);
}

static struct dpss_frc_vf_s frc_vf_s[DPSS_DPS_NUB];
static struct vframe_s get_frc_vf_s[DPSS_DPS_NUB];
static unsigned int inp_vfm_cnt;
static struct frc_vf_ctrl_s frc_vf_ctrl;

static inline void frc_vf_ctrl_reset(void)
{
	memset(&frc_vf_ctrl, 0, sizeof(frc_vf_ctrl));
}

static inline void frc_vf_ctrl_record_wr(u32 nr_buf_id)
{
	u32 idx = nr_buf_id % DPSS_DPS_NUB;

	if (!frc_vf_ctrl.wr_initialized) {
		frc_vf_ctrl.wr_initialized = true;
	} else if (nr_buf_id <= frc_vf_ctrl.wr_seq) {
		dbg_h2("wr_seq back off new:%u last:%u\n",
			nr_buf_id, frc_vf_ctrl.wr_seq);
	}

	frc_vf_ctrl.wr_idx = idx;
	frc_vf_ctrl.wr_seq = nr_buf_id;
}

static inline u32 frc_vf_ctrl_update_rd(u32 hw_idx, u32 *sequence, bool *reuse_last)
{
	u32 idx = hw_idx % DPSS_DPS_NUB;
	u32 expected, ret_idx;

	if (reuse_last)
		*reuse_last = false;

	if (!frc_vf_ctrl.rd_initialized) {
		frc_vf_ctrl.rd_initialized = true;
		frc_vf_ctrl.rd_idx = idx;
		frc_vf_ctrl.rd_seq = frc_vf_s[idx].sequence;
		frc_vf_ctrl.last_idx = idx;
		frc_vf_ctrl.last_seq = frc_vf_ctrl.rd_seq;
		frc_vf_ctrl.last_valid = true;
		ret_idx = idx;
	} else {
		expected = (frc_vf_ctrl.rd_idx + 1) % DPSS_DPS_NUB;
		if (idx != expected) {
			dbg_h2("idx adjust hw:%u expect:%u\n",
				idx, expected);
			if (frc_vf_ctrl.last_valid) {
				if (reuse_last)
					*reuse_last = true;
				if (sequence)
					*sequence = frc_vf_ctrl.last_seq;
				return frc_vf_ctrl.last_idx;
			}
		}

		frc_vf_ctrl.rd_idx = idx;
		frc_vf_ctrl.rd_seq = frc_vf_s[idx].sequence;
		frc_vf_ctrl.last_idx = idx;
		frc_vf_ctrl.last_seq = frc_vf_ctrl.rd_seq;
		frc_vf_ctrl.last_valid = true;
		ret_idx = idx;
	}

	if (sequence)
		*sequence = frc_vf_ctrl.rd_seq;

	return ret_idx;
}

struct vframe_s *frc_get_vfm(void)
{
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct vframe_s *vfm = NULL;
	u32 cur_idx, ro_disp_info_0, seq_id;
	bool reuse_last = false;
	u32 abnormal_flag = 0;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return NULL;
	if (!inp_vfm_cnt)
		abnormal_flag = 1;
	else if (pchip_st->chip < ID_T6W || !(dpss_light_chg & C_BIT0))
		abnormal_flag = 2;
	else if (is_vd1_link_state())
		abnormal_flag = 3;
	else if (prm_top->is_i)
		abnormal_flag = 4;

	state_st = &pchip_st->state_st;
	if (state_st->force_not_send_frc_vf)
		abnormal_flag = 5;
	if (abnormal_flag)
		goto exit;
	ro_disp_info_0 = rd(FRC_DPSS_DISP_BUFF_INFO_0);
	cur_idx = state_st->mc_disp_st.wr_cur_idx;

	if (state_st->used_seq_vfm)
		cur_idx = frc_vf_ctrl_update_rd(cur_idx,
			&seq_id, &reuse_last);
	else
		cur_idx = state_st->mc_disp_st.wr_cur_idx % DPSS_DPS_NUB;

	get_frc_vf_s[cur_idx] = frc_vf_s[cur_idx].vfm;
	vfm = &get_frc_vf_s[cur_idx];

	dbg_h2("cur_idx:%d nr_buf_id:%d, vfm(w,h)=(%d,%d) vf:%p\n",
		cur_idx, vfm->nr_buf_id,
		vfm->compWidth, vfm->compHeight, vfm);

	return vfm;

exit:
	dbg_f2("frc put NULL:%d\n", abnormal_flag);
	return NULL;
}

struct vframe_s *get_vfm_from_frc(void)
{
	struct vframe_s *vfm = NULL;

	vfm = frc_get_vfm();

	return vfm;
}

void *put_vfm_to_frc(struct vframe_s *vfm, bool first_vpp_vfm)
{
	u32 i, vfm_id, idx;
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;

	if (!vfm)
		return NULL;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st || !prm_top)
		return NULL;
	if (pchip_st->chip < ID_T6W)
		return NULL;

	if (prm_top->is_i)
		return NULL;

	dbg_f2("vf->nr_buf_id:%d, vfm-(w,h)=(%d,%d) vf:%p\n",
		vfm->nr_buf_id,
		vfm->compWidth, vfm->compHeight, vfm);
	state_st = &pchip_st->state_st;
	if (state_st->first_put_vfm || first_vpp_vfm) {
		dbg_f2("first vfm, nr_id:%d first_vpp_vfm:%d\n",
			vfm->nr_buf_id, first_vpp_vfm);
		// frc_init_vfm_s();
		inp_vfm_cnt = 0;
		state_st->first_put_vfm = false;
		frc_vf_ctrl_reset();
		for (i = 0; i < DPSS_DPS_NUB; i++) {
			frc_vf_s[i].nr_buf_id = i;
			frc_vf_s[i].sequence = 0;
			frc_vf_s[i].vfm = *vfm;
			frc_vf_s[i].vfm.nr_buf_id = i;
			get_frc_vf_s[i] = *vfm;
		}
	}

	vfm_id = vfm->nr_buf_id;
	frc_vf_ctrl_record_wr(vfm_id);
	idx = vfm_id % DPSS_DPS_NUB;
	frc_vf_s[idx].nr_buf_id = vfm_id;
	frc_vf_s[idx].sequence = vfm_id;
	frc_vf_s[idx].vfm = *vfm;
	frc_vf_s[idx].vfm.nr_buf_id = vfm_id;
	inp_vfm_cnt++;

	state_st->vpp_display_frame = idx;

	return NULL;
}

void update_frc_state(void)
{
	bool not_use_vf_flag = false;
	u32 cur_idx;
	struct vframe_s *vfs;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct AA_PPS_TOP_TYPE *pps = &g_nr_pps_cfg;
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;

	if (!pchip_st || !prm_top)
		return;

	state_st = &pchip_st->state_st;
	state_st->pps_frc = pps->pps_en ? true : false;
	pps->trig_pps = 0;

	cur_idx = state_st->mc_disp_st.wr_cur_idx % DPSS_DPS_NUB;
	vfs = &get_frc_vf_s[cur_idx];

	if (VFM_IS_COMP_MODE(vfs->type))
		if (VFM_IS_COMP_AFRC(vfs->type_ext))
			state_st->compr_sel = DDR_AFRC;
		else
			state_st->compr_sel = DDR_AFBC;
	else
		state_st->compr_sel = DDR_MIF;

	if (prm_top->nro_fs_fmt.src_cmpr == CMPR_UN && state_st->compr_sel != DDR_MIF) {
		state_st->compr_sel = DDR_MIF;
		not_use_vf_flag = true;
	} else if (prm_top->nro_fs_fmt.src_cmpr == CMPR_AFRC && state_st->compr_sel != DDR_AFRC) {
		state_st->compr_sel = DDR_AFRC;
		not_use_vf_flag = true;
	}

	if (VFM_IS_FMT_420(vfs->type))
		state_st->big_fmt = YUV420;
	else if (VFM_IS_FMT_422(vfs->type))
		state_st->big_fmt = YUV422;
	else if (VFM_IS_FMT_444(vfs->type))
		state_st->big_fmt = YUV444;

	if (vfs->bitdepth & BITDEPTH_Y10)
		state_st->big_bits = BIT_010;
	else
		state_st->big_bits = BIT_008;

	state_st->big_plane = vfs->plane_num;

	dbg_h2("update frc state done, compr_sel:%d-%d(flag),frc_pps:%d\n",
		state_st->compr_sel, not_use_vf_flag, state_st->pps_frc);
}

//call function only eos
// 1:eos   2:seek
void get_eos_from_dp(int eos_sel)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st)
		return;

	state_st = &pchip_st->state_st;

	if (eos_sel == 1 && !state_st->is_eos_flag)
		state_st->is_eos_flag = true;
	else
		state_st->is_eos_flag = false;
	if (eos_sel == 2 && !state_st->is_seek_bar)
		state_st->is_seek_bar = true;
	else
		state_st->is_seek_bar = false;
	dbg_f2("is_seek_bar=%d,is_eos_flag=%d\n",
		state_st->is_seek_bar, state_st->is_eos_flag);
}

void mc_res_switch_begin(bool need_update_res_swth)
{
	struct PRM_DPSS_TOP *prm_top = prm_dpss_top;
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	u32 new_size_id;
	u32 mc_cur_id;

	pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;

	state_st = &pchip_st->state_st;
	mc_cur_id = state_st->mc_disp_st.wr_cur_idx;
	new_size_id = (prm_top->idx_done + 1) % DPSS_DPS_NUB;
	if (prm_top->trig_byp_mc) {
		if (mc_cur_id == new_size_id || need_update_res_swth) {
			prm_top->trig_byp_mc = false;
			state_st->src_chg = 1;
			state_st->force_mc_pre_idx = mc_cur_id;
			state_st->need_force_mc_pre = 1;
			update_frc_state();
			dbg_h2("cur_idx:%d, new size idx:%d, update:%d\n",
				mc_cur_id, new_size_id, need_update_res_swth);
		}
		state_st->mc_byp_switch_on = true;
		dbg_h2("trig byp mc\n");
	}
}

bool mc_phase0_ready(void)
{
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;

	pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return false;
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;

	if (game_st->game_n2m || game_st->game_film)
		return 1;
	else
		return state_st->mc_phase0_rdma;
}

void dpss_frc_sync_status(u8 working)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st) {
		dbg_h0("sync status: pchip_st is null\n");
		return;
	}
	pchip_st->frc_en = working;
}

void frc_mc_sub_rmif_info(u32 rmif_id, const char *name)
{
	u32 regs_ofst;
	u32 x_end, x_start, y_end, y_start;

	regs_ofst = get_mc_sub_regs_ofst(rmif_id);

	// (x_end << 16 | x_start)
	x_start = rd(VPU_VPSS_RMIF_SCOPE_X + regs_ofst);
	// (y_end << 16 | y_start)
	y_start = rd(VPU_VPSS_RMIF_SCOPE_Y + regs_ofst);
	x_end = (x_start >> 16) & 0x1FFF;
	x_start = x_start & 0x1FFF;
	y_end = (y_start >> 16) & 0x1FFF;
	y_start = y_start & 0x1FFF;
	PR_FRC("%s_rmif_start [%d, %d], end [%d, %d]\n",
		name, x_start, y_start, x_end, y_end);
}

static bool frc_is_4k1khz_out(const struct vinfo_s *vinfo,
			      u32 brr, u32 lo, u32 hi)
{
	u32 vfr = vinfo->sync_duration_num / vinfo->sync_duration_den;

	if (vinfo->width < 3840 || vinfo->height < 1080)
		return false;
	if (vinfo->brr_duration == brr || (vfr > lo && vfr < hi))
		return true;
	return false;
}

static bool frc_is_4k1k120hz_out(const struct vinfo_s *vinfo)
{
	return frc_is_4k1khz_out(vinfo, 120, 115, 125);
}

static bool frc_is_4k1k144hz_out(const struct vinfo_s *vinfo)
{
	return frc_is_4k1khz_out(vinfo, 144, 140, 148);
}

static bool frc_is_4k1k240hz_out(const struct vinfo_s *vinfo)
{
	return frc_is_4k1khz_out(vinfo, 240, 237, 243);
}

static bool frc_is_4k1k288hz_out(const struct vinfo_s *vinfo)
{
	return frc_is_4k1khz_out(vinfo, 288, 285, 291);
}

static u32 frc_t6x_min_ratio_1000(const struct vinfo_s *vinfo,
				  u32 width_in, u32 height_in,
				  u32 width_out)
{
	u32 min_ratio_1000;

	if (frc_is_4k1k288hz_out(vinfo)) {
		/* 3840x1080 */
		min_ratio_1000 = 1732;
		/* 2560x1080 */
		if (width_in <= 2560 && height_in <= 1080) {
			if (width_out <= 2560)
				min_ratio_1000 = 2310;
			else
				min_ratio_1000 = 2007;
		}
		/* 1920x1080 */
		if (width_in <= 1920 && height_in <= 1080)
			min_ratio_1000 = 1816;
	} else if (frc_is_4k1k240hz_out(vinfo)) {
		/* 3840x1080 */
		min_ratio_1000 = 1400;
		/* 2560x1080 */
		if (width_in <= 2560 && height_in <= 1080)
			min_ratio_1000 = 1574;
		/* 1920x1080 */
		if (width_in <= 1920 && height_in <= 1080)
			min_ratio_1000 = 1436;
	} else if (frc_is_4k1k144hz_out(vinfo)) {
		min_ratio_1000 = 2421;
	} else if (frc_is_4k1k120hz_out(vinfo)) {
		min_ratio_1000 = 1445;
	} else {
		min_ratio_1000 = 2494;
	}

	return min_ratio_1000;
}

bool vpu_speed_check(struct frc_screen_vinfo *frc_vinfo)
{
	struct vinfo_s *vinfo = get_current_vinfo();
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct vinfo_s safe_vinfo;
	u32 sync_duration_den, sync_duration_num;
	u32 clk_in_dpss = 800;
	u32 input_time_us = 0, display_time_us = 0;
	u32 src_size, height_in, width_in;
	u32 height_out, vtotal, frc_ratio = 1100;
	u32 freq_ratio = 1, max_height = 2160, cur_ratio;
	u32 min_ratio_1000;

	if (!pchip_st || !frc_vinfo || !vinfo)
		return 0;

	state_st = &pchip_st->state_st;

	sync_duration_den = vinfo->sync_duration_den;
	sync_duration_num = vinfo->sync_duration_num;
	if (!sync_duration_den)
		sync_duration_den = 1;
	if (!sync_duration_num)
		sync_duration_num = 60;
	safe_vinfo = *vinfo;
	if (!safe_vinfo.sync_duration_den)
		safe_vinfo.sync_duration_den = 1;
	if (!safe_vinfo.sync_duration_num)
		safe_vinfo.sync_duration_num = 60;

	if (pchip_st->chip == ID_T6X) //2ppc
		sync_duration_num /= 2;

	src_size = rd(DPSS_DPE_MC_SRC_FSIZE);
	height_in = src_size & 0x1FFF;
	width_in = (src_size >> 16) & 0x1FFF;

	//clk_in_dpss = dpss_clk_get();
	input_time_us = height_in * width_in / clk_in_dpss;
	input_time_us = input_time_us * frc_ratio / 1000;

	display_time_us = 1000000 * sync_duration_den /
		sync_duration_num;

	height_out = frc_vinfo->y_d_size;
	vtotal = frc_vinfo->vtotal;
	if (!vtotal)
		vtotal = 1;
	display_time_us = height_out * display_time_us / vtotal;
	dbg_f1("%s width_in=%d, height_in=%d, height_out=%d, vtotal=%d, time(%d,%d)\n",
		"vpu_speed_check", width_in, height_in, height_out, vtotal,
		input_time_us, display_time_us);
	if (input_time_us > display_time_us)
		return 1;

	if (pchip_st->chip != ID_T6X || !height_out || !frc_vinfo->height)
		return 0;

	if ((sync_duration_num / sync_duration_den) > 60)
		freq_ratio = (sync_duration_num / sync_duration_den + 1) * 10 / 60;
	freq_ratio = (freq_ratio + 9) / 10;

	if (height_in * freq_ratio <= height_out)
		return 0;

	if (height_in > height_out &&
			(height_in - height_out) < height_in / 20 &&
			!(frc_vinfo->width >= 3840 && frc_vinfo->height >= 2160 &&
			freq_ratio >= 2))
		return 0;

	min_ratio_1000 = frc_t6x_min_ratio_1000(&safe_vinfo, width_in, height_in,
			frc_vinfo->x_d_size);
	cur_ratio = (u32)div_u64((u64)height_in * frc_vinfo->height * 1000 * freq_ratio,
			((u64)height_out * max_height));
	dbg_f1("%s cur_ratio=%d, min_ratio_1000=%d, freq_ratio=%d, max_height=%d\n",
		"vpu_speed_check", cur_ratio, min_ratio_1000,
		freq_ratio, max_height);
	if (cur_ratio > min_ratio_1000)
		return 1;
	return 0;
}

void dpss_s2_recycle_back_frc(struct dpss_ch_s *pch)
{
	struct vframe_s *vfm;
	struct frc_chip_st *pchip_st;
	struct dpss_frc_i_s *frc_i;
	unsigned int len;
	unsigned char type;
	struct dpss_game_state_s *game_st;

	len = kfifo_len(&pch->d->q_ch[EDPSS_Q_CH_BACK].f);
	if (!len)
		return;
	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;

	if (dpss_dae_frm_cnt_src0 <= 3)
		return;

	dbg_h2("recycle_back_frc vpp return num: %d\n", len);

	game_st = &pchip_st->game_st;
	if (len < game_st->back_frm_cnt)
		return;

	// check mc using frame buffer
	vfm = dpss_q_peek_vfm(pch, EDPSS_Q_CH_BACK);
	frc_i = vfm ? lk_get_frc_i(vfm) : NULL;
	if (frc_i &&
		game_st->check_mc_using_buf_en &&
		(frc_i->inp_idx == game_st->mc_idx_pre ||
		frc_i->inp_idx == game_st->mc_idx_cur)) {
		dbg_h2("hold: buf(%d) is pre(%d)/cur(%d), wait next field\n",
			frc_i->inp_idx, game_st->mc_idx_pre, game_st->mc_idx_cur);
		return;
	}

	vfm = dpss_q_out_vfm(pch, EDPSS_Q_CH_BACK);
	if (vfm)
		frc_i = lk_get_frc_i(vfm);
	if (!vfm || !frc_i)
		return;

	type = lk_owner_get(vfm);
	if (type == DPSS_VF_OWNER_FRC) {
		if (frc_i->in_vfm) //recycle input vfm:
		//recycle input vfm:
			dpss_q_in_vfm(&pch->d->q_ch[EDPSS_Q_CH_IN_RECYCLE], vfm);
		dbg_h2("%s type:%d, frc:%d)\n", __func__,
			type, DPSS_VF_OWNER_FRC);
	}

	dbg_h2("frc only release buf addr:<%lx,%lx> <%lx,%lx> <0x%x,0x%x>\n",
		(ulong)vfm->afrc_info.luma_head_addr,
		(ulong)vfm->afrc_info.luma_body_addr,
		(ulong)vfm->afrc_info.chrm_head_addr,
		(ulong)vfm->afrc_info.chrm_body_addr,
		vfm->afrc_info.mmu_baddr0,
		vfm->afrc_info.mmu_baddr1);
}

// itf_polling_in_o(pch);
void dpss_s2_parser_rd_frc(struct dpss_ch_s *pch)
{
	unsigned int idx;
	struct vframe_s *vfm;
	// struct canvas_config_s *cvs;
	struct dpss_frc_i_s *frc_i;
	unsigned char b_idx;
	unsigned int rd_cnt;

	if (!pch->d || !pch->d->init)
		return;

	//nr_h_wait_mode(pch);//tmp here
	rd_cnt = 1;//frc_ocnt_status;
	if (!rd_cnt) {
		dbg_i2("%s:rd_cnt is 0\n", __func__);
		return;
	}

	if (pch->c.in_cnt < pch->c.out_cnt) {
		DBG_WARN("%s:overflow:0x%x, 0x%x\n", __func__, pch->c.in_cnt,
			 pch->c.out_cnt);
		//to-do
		return;
	}
	idx = pch->c.out_cnt % pch->c.o_b_nub;

	vfm = dpss_h_b_buf_put(pch, idx);
	b_idx = dpss_h_buf_get_b_idx(pch, idx);
	dbg_h1("%s:g_dpss_out_cnt=%d,idx = %d:%d\n", __func__,
			pch->c.out_cnt, idx, b_idx);

	if (!vfm || !vfm->dpss_data) {
		dbg_h2("%s:no vfm?\n", __func__);
		return;
	}
	frc_i = lk_get_frc_i(vfm);

	// vfm->plane_num = 1;

	if (pch->d->frc_link)
		vfm->type_ext |= VIDTYPE_EXT_FRC_LINK;

	if (pch->d->is_afbcd) {
		//vfm->type = VIDTYPE_VIU_NV21 | VIDTYPE_VIU_FIELD;
		//vfm->bitdepth = 0;
	}
	if (b_idx > pch->c.o_b_nub) {
		DBG_ERR("%s:idx is overflow:%d,%d\n", __func__, b_idx,
			pch->c.o_b_nub);
	}
	//if (dpss_dbg_o_w) {
	//	dbg_f2("force o w=%d -> %d\n", vfm->width, dpss_dbg_o_w);
	//	vfm->width = dpss_dbg_o_w;
	//}
	//if (dpss_dbg_o_h) {
	//	dbg_f2("force o h=%d -> %d\n", vfm->height, dpss_dbg_o_h);
	//	vfm->height = dpss_dbg_o_h;
	//}
	dbg_f2("frm_comp_size(%d,%d), size(%d,%d)\n",
		vfm->compWidth, vfm->compHeight,
		vfm->width, vfm->height);
	if (pch->d->mc_skip_mode == 3) {
		if (pch->d->is_afbcd) {
			vfm->compWidth = vfm->compWidth >> 1;
			vfm->compHeight = vfm->compHeight >> 1;
		} else {
			vfm->width = vfm->width >> 1;
			vfm->height = vfm->height >> 1;
		}
	} else if (pch->d->mc_skip_mode == 1) {
		if (pch->d->is_afbcd) {
			// vfm->compWidth = vfm->compWidth;
			vfm->compHeight = vfm->compHeight >> 1;
		} else {
			// vfm->width = vfm->width;
			vfm->height = vfm->height >> 1;
		}
	} else if (pch->d->mc_skip_mode == 2) {
		if (pch->d->is_afbcd) {
			vfm->compWidth = vfm->compWidth >> 1;
			// vfm->compHeight = vfm->compHeight;
		} else {
			vfm->width = vfm->width >> 1;
			// vfm->height = vfm->height;
		}
	}
	dbg_f2("mc_skip_mode frm_comp_size(%d,%d), size(%d,%d)\n",
		vfm->compWidth, vfm->compHeight,
		vfm->width, vfm->height);

	vfm->canvas0Addr = (u32)-1;
//      cvs = &vfm->canvas0_config[0];
//      cvs->bit_depth = 8;
//      cvs->phy_addr = pch->c.addr_nr[b_idx];
//      cvs->width = frc_i->sub_vf_in.width;
//      cvs->height = frc_i->sub_vf_in.height;
//      cvs->block_mode = 0;
//      cvs->endian = 0;
//      cvs = &vfm->canvas0_config[1];
//      cvs->bit_depth = 8;
//      cvs->phy_addr = pch->c.addr_nr_uv[b_idx];
//      cvs->width = frc_i->sub_vf_in.width;
//      cvs->height =frc_i->sub_vf_in.height / 2;
//      cvs->block_mode = 0;
//      cvs->endian = 0;

		//vfm->width = dpss_dbg_o_w;
		//vfm->height = dpss_dbg_o_h;
//		release buffer;
//		hw_release_buf(prm_top->src_mode); //check
//	if (prm_top->sw_tbc_mode)
//		tbc_mode = true;
//	else
//		tbc_mode = false;
//	hw_release_buf(prm_top->src_mode, idx, tbc_mode); //check to-do

	pch->c.out_cnt++;
	dpss_dis_vfm(pch, vfm);
}

void dpss_s2_parser_input_frc(struct dpss_ch_s *pch)
{
	struct vframe_s *vfm = NULL, *vfm_in;
	unsigned int chg;
	unsigned int w_mode;
	struct dpss_frc_i_s *frc_i;
	unsigned int frc_free_id;

	if (pch->c.parm.dps_work_mode != DPSS_WORK_MODE_FRC)
		return;

	//if (dpss_pause_in == 1)
	//	return;

	//if (dpss_pause_in == 2)	//step
	//	dpss_pause_in = 1;

	// USE_FRC_ONLY_CASE
	frc_free_id = dpss_h_b_buf_get_free(pch);
	if (frc_free_id == DPSS_FRC_NO_FREE) {
		dbg_i2("wait frc free\n");
		pch->d->cnt_wait_frc_free++; //dbg only
		return;
	}
	pch->d->cnt_wait_frc_free = 0; //dbg only
	if (pch->c.last_chg) {	//set by nr
		dbg_i2("wait last chg\n");
		return;
	}
	vfm = dpss_q_peek_vfm(pch, EDPSS_Q_CH_IN);
	if (!vfm || !vfm->dpss_data)
		return;

	frc_i = lk_get_frc_i(vfm);
	if (!frc_i) {
		DBG_ERR("%s:2:%p\n", __func__, vfm);
		return;
	}
	vfm = dpss_q_out_vfm(pch, EDPSS_Q_CH_IN);
	if (!vfm)
		return;
	vfm_in = frc_i->in_vfm;
	dpss_vfm_cp(vfm, vfm_in);
	w_mode = dpss_work_mode_count(pch, vfm);
	chg = dpss_m_chg_count(pch, vfm);  // need check only frc
	if (pch->c.work_mode_curr != w_mode ||
		chg) {
		frc_i->chg = C_BIT31 | chg;
		frc_i->work_mode_v = w_mode;
		frc_i->sub_vf_in.is_chg = true; //tmp
		pch->c.last_chg = true;
	} else {
		frc_i->chg = 0;
	}
	if (pch->d->frc_ds_scale_en == 0 &&
		!VFM_IS_COMP_MODE(vfm->type)) {
		vfm->width = frc_i->sub_vf_in.width;
		vfm->height = frc_i->sub_vf_in.height;
	}
	dbg_i2("chg: vfm->(%d,%d)\n", vfm->width, vfm->height);
	frc_i->info_out.idx_m = frc_i->info_in.idx_m;
	dbg_i2("%s:m_idx = %d\n", __func__, frc_i->info_out.idx_m);
	itf_clear_caller_data(pch, vfm);
	dpss_q_in_vfm(&pch->d->q_ch[EDPSS_Q_CH_FRC_DOING], vfm);
	pch->d->cnt_parser_in++;
	dbg_i2("vdin:%d  mc:%d\n", pch->d->cnt_pre_get, dpss_mc_rls_cnt);
}

void dpss_h_parser_frc(struct dpss_ch_s *pch)
{
	struct dpss_frc_i_s *frc_i;
	struct vframe_s *vfm = NULL;
	unsigned int frc_free_id;
	unsigned int len;
	unsigned int work_nub;

	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;
	if (!src0_data_trigger() && !pchip_st->state_st.is_first_frame) {
		DBG_WARN("%s:src0 no rd\n", __func__);
		return;
	}
	//=============================================
	//peek:
	vfm = dpss_q_peek_vfm(pch, EDPSS_Q_CH_FRC_DOING);
	len = kfifo_len(&pch->d->q_ch[EDPSS_Q_CH_FRC_DOING].f);

	if (!vfm || !vfm->dpss_data)
		return;
	//check if chg:
	dbg_i2("%s:vf_frc_peek: %p\n", __func__, (void *)vfm);
	frc_free_id = dpss_h_b_buf_get_free(pch);
	if (frc_free_id == DPSS_FRC_NO_FREE) {
		dbg_ins2("wait input vfm\n");
		return;
	}

	frc_i = lk_get_frc_i(vfm);
	if (!frc_i) {
		DBG_ERR("%s:illegal:vfm = %p\n", __func__, (void *)frc_i);
		return;
	}
	if (frc_i->chg) {
		work_nub = dpss_h_b_buf_get_work(pch);
		if (work_nub) {
			dbg_i2("%s:wait hw finish\n", __func__);
			return;
		}
	}
	//=============================================
	//out
	vfm = dpss_q_out_vfm(pch, EDPSS_Q_CH_FRC_DOING);
	if (!vfm) {
		DBG_ERR("%s:out vfm null\n", __func__);
		return;
	}
	dbg_i2("%s:vf_frc_get: %p\n", __func__, (void *)vfm);
	frc_i = lk_get_frc_i(vfm);
	if (!frc_i) {
		DBG_ERR("%s:2: %p\n", __func__, (void *)vfm->dpss_data);
		return;
	}

	if (frc_i->chg) {
		dpss_h_b_int(pch);
		// frc_only_int(pch, &frc_i->sub_vf_in);
		if (frc_i->in_vfm)
			frc_only_int(pch, &frc_i->sub_vf_in, frc_i->in_vfm);
		pch->c.out_cnt = 0;	//tmp;
		pch->c.in_cnt = 0;	//tmp;
		pch->c.disp_cnt = 0;	//tmp
		pch->c.last_chg = false;	//use this to start doing que input
		pch->c.work_mode_curr = frc_i->work_mode_v;
		frc_i->chg = 0;
		pchip_st->state_st.is_first_frame = 0;
		dbg_ins0("%s:restart\n", __func__);
	}
	frc_free_id = dpss_h_b_buf_get_free(pch);
	if (frc_free_id == DPSS_FRC_NO_FREE) {
		dbg_ins2("wait input vfm\n");
		return;
	}
	dbg_i2("%s:ch[%d] in:%d\n", __func__, pch->c.ch, pch->d->cnt_h_in);
	//=====================================
	dpss_h_b_buf_get(pch, frc_free_id, vfm);
	dpss_h_update_frc(vfm);
	frc_only_input_buf(pch, frc_i);
	pch->d->cnt_h_in++;
}

