// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2026 Amlogic, Inc. All rights reserved.
 */

//#include "register_t6w.h"
//#include "register_t6w_vc.h"

#include "sys_def.h"
#include <linux/module.h>
#include <linux/kfifo.h>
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
#include "dpss_frc_rev.h"
#include "dpss_rdma_frc.h"
#include "hw/define.h"
#include "hw/dpss.h"
#include "hw/dpss_phslut.h"
#include "hw/dpss_mc.h"
#include "hw/dpss_lib.h"

static inline unsigned int frc_align_up(unsigned int x, unsigned int a)
{
	// return (x + (a - 1)) & ~(a - 1);
	return (x + a) & ~(a - 1);
}

static inline unsigned int frc_align_down(unsigned int x, unsigned int a)
{
	return x & ~(a - 1);
}

//check_fallback
static bool frc_get_current_frame(void)
{
	u8 inp_idx;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!pchip_st)
		return false;

	state_st = &pchip_st->state_st;
	inp_idx = display_buf_q.inp_idx % DPSS_QUEEN_NUM;
	if (inp_idx == 0)
		inp_idx = DPSS_QUEEN_NUM - 1;
	else
		inp_idx--;

	state_st->force_mc_cur_idx = display_buf_q.data[inp_idx].n;
	dbg_f2("force_mc_cur_idx=%d, vpp_put_idx=%d\n",
		state_st->force_mc_cur_idx, state_st->vpp_display_frame);

	return true;
}

void detect_crop_change(struct frc_win_s *vpp_win, struct vframe_s *vfm)
{
	struct frc_chip_st *pchip_st;
	struct frc_cut_win_s *frc_win;
	struct PRM_DPSS_TOP *prm_top;
	u32 src_width, src_height;
	bool cut_win_chg = false;

	pchip_st = dpss_get_frc_st();

	if (!vpp_win || !pchip_st || !vfm)
		return;

	frc_win = &pchip_st->win_st;
	prm_top  = prm_dpss_top;

	if (vpp_win->x_size == 0 || vpp_win->y_size == 0)
		return;

	if (vfm->type & VIDTYPE_COMPRESS) {
		src_width = vfm->compWidth;
		src_height = vfm->compHeight;
	} else {
		src_width = vfm->width;
		src_height = vfm->height;
	}

	if (frc_win->win_hbgn != vpp_win->x_st || frc_win->win_hend != vpp_win->x_end ||
		frc_win->win_vbgn != vpp_win->y_st || frc_win->win_vend != vpp_win->y_end)
		cut_win_chg = true;

	if (vpp_win->x_size == src_width && vpp_win->y_size == src_height && !prm_top->cut_win_en)
		cut_win_chg = false;

	frc_win->cut_win_chg = cut_win_chg;
	dbg_f2("cut_win_chg=%d sizes[(%d,%d) (%d,%d)]\n",
		frc_win->cut_win_chg,
		vpp_win->x_size, vpp_win->y_size,
		src_width, src_height);
}

void frc_cut_win_chk_2_step(struct frc_win_s *vpp_win, struct vframe_s *vfm)
{
	struct PRM_DPSS_TOP *prm_top;
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_cut_win_s *frc_win;
	unsigned int src_width, src_height;
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	static bool win_size_chg_flag;
	u32 src_from_nr;
	u32 align_base_h = 8, align_base_v = 8;
	u32 win_hbgn_align = 0;
	u32 win_hend_align = 0;
	u32 win_vbgn_align = 0;
	u32 win_vend_align = 0;
	u16 mc_hsize = 0;
	u16 mc_vsize = 0;
	u16 crop_top  = 0;
	u16 crop_left = 0;
	u16 crop_bottom = 0;
	u16 crop_right = 0;

	pchip_st = dpss_get_frc_st();
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data || !pchip_st || !vpp_win | !vfm) {
		DBG_ERR("frc_fw or pchip_st or win is null\n");
		win_size_chg_flag = 0;
		return;
	}
	prm_top  = prm_dpss_top;
	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	frc_top = &pfw_data->frc_top_type;
	frc_win = &pchip_st->win_st;

	if (state_st->mc_cut_position == 1)
		return;   // cut after mc

	if (!game_st->game_n2m && !game_st->game_film) {
		detect_crop_change(vpp_win, vfm);
		if (!frc_win->cut_win_chg)
			return;

		if (!state_st->mc_phase0_rdma)
			return;
	}

	if (vpp_win->x_size == 0 || vpp_win->y_size == 0) {
		dbg_f1("win size = 0, chg_fleg reset 0\n");
		win_size_chg_flag = 0;
		return;
	}
	if (vfm->type & VIDTYPE_COMPRESS) {
		src_width = vfm->compWidth;
		src_height = vfm->compHeight;
	} else {
		src_width = vfm->width;
		src_height = vfm->height;
	}

	//if (src_width > 1920) {
	//	align_base_h = 16;
	//	if (src_height > 1080)
	//		align_base_v = 16;
	//} else if (src_height > 1080) {
	//	align_base_h = 16;
	//	align_base_v = 16;
	//}

	if (prm_top->dpe_dw_dsx == 2)
		align_base_h = 16;
	if (prm_top->dpe_dw_dsy == 2)
		align_base_v = 16;

	if (state_st->crop_align_h > 0 && (state_st->crop_align_h & 7) == 0)
		align_base_h = state_st->crop_align_h;
	if (state_st->crop_align_v > 0 && (state_st->crop_align_v & 7) == 0)
		align_base_v = state_st->crop_align_v;

	if (frc_win->win_hbgn != vpp_win->x_st || frc_win->win_hend != vpp_win->x_end ||
		frc_win->win_vbgn != vpp_win->y_st || frc_win->win_vend != vpp_win->y_end) {
		frc_win->win_hbgn  = vpp_win->x_st;
		frc_win->win_hend  = vpp_win->x_end;
		frc_win->win_vbgn  = vpp_win->y_st;
		frc_win->win_vend  = vpp_win->y_end;
		frc_win->win_hsize = vpp_win->x_size;
		frc_win->win_vsize = vpp_win->y_size;
		frc_win->frm_hsize = vpp_win->orig_w;
		frc_win->frm_vsize = vpp_win->orig_h;
		if (vpp_win->x_size == src_width && vpp_win->y_size == src_height)
			frc_win->cut_win_en = 0;
		else
			frc_win->cut_win_en = 1;
		win_size_chg_flag = 1;
		dbg_f1("frc_cut_win_1_step:src_hv <%d,%d> win hv<%d,%d> org hv<%d,%d>\n",
				src_width, src_height,
				vpp_win->x_size, vpp_win->y_size,
				vpp_win->orig_w, vpp_win->orig_h);
		dbg_f1("frc_cut_win_1_step:win_size_chg_flag = %d\n",
				win_size_chg_flag);
		if (frc_top->mc_cut_en == 0)
			return;
	}

	if (win_size_chg_flag  == 1) {
		if (prm_top->dpss_mode == DPSS_FRC_MODE)
			src_from_nr = 0;
		else
			src_from_nr = 1;
		if (frc_win->cut_win_en == 1) {
			prm_top->cut_win_en = 1;
			state_st->cut_pre_mc_work = 1;
			prm_top->prm_cut_win.frm_hsize = src_width;
			prm_top->prm_cut_win.frm_vsize = src_height;

			win_hbgn_align = frc_align_down(frc_win->win_hbgn, align_base_h);
			win_hend_align = frc_align_up(frc_win->win_hend, align_base_h) - 1;
			win_vbgn_align = frc_align_down(frc_win->win_vbgn, align_base_v);
			win_vend_align = frc_align_up(frc_win->win_vend, align_base_v) - 1;
			if (win_vend_align > prm_top->frm_vsize)
				win_vend_align = frc_win->win_vend;
			if (win_hend_align > prm_top->frm_hsize)
				win_hend_align = frc_win->win_hend;

			prm_top->prm_cut_win.win_hbgn_align = win_hbgn_align;
			prm_top->prm_cut_win.win_hend_align = win_hend_align;
			prm_top->prm_cut_win.win_vbgn_align = win_vbgn_align;
			prm_top->prm_cut_win.win_vend_align = win_vend_align;

			prm_top->prm_cut_win.win_hsize_align = win_hend_align - win_hbgn_align + 1;
			prm_top->prm_cut_win.win_vsize_align = win_vend_align - win_vbgn_align + 1;

			mc_hsize = prm_top->prm_cut_win.win_hsize_align;
			mc_vsize = prm_top->prm_cut_win.win_vsize_align;
			crop_top  = win_vbgn_align;
			crop_left = win_hbgn_align;
			crop_bottom = src_height - 1 - win_vend_align;
			crop_right = frc_align_up(src_width, align_base_v) - 1 - win_hend_align;

			prm_top->prm_cut_win.win_hbgn  = frc_win->win_hbgn - win_hbgn_align;
			prm_top->prm_cut_win.win_hend  = frc_win->win_hend - win_hbgn_align;
			prm_top->prm_cut_win.win_vbgn  = frc_win->win_vbgn - win_vbgn_align;
			prm_top->prm_cut_win.win_vend  = frc_win->win_vend - win_vbgn_align;

			prm_top->prm_cut_win.win_hsize = prm_top->prm_cut_win.win_hsize_align;
			prm_top->prm_cut_win.win_vsize = prm_top->prm_cut_win.win_vsize_align;
			dbg_f1("frc_cut_win_1_step:prm_cut_win point <%d,%d,%d,%d>\n",
					prm_top->prm_cut_win.win_hbgn,
					prm_top->prm_cut_win.win_hend,
					prm_top->prm_cut_win.win_vbgn,
					prm_top->prm_cut_win.win_vend);
			dbg_f1("frc_cut_win_1_step:prm_cut_win size <%d,%d>,<%d,%d>\n",
					prm_top->prm_cut_win.win_hsize,
					prm_top->prm_cut_win.win_vsize,
					prm_top->prm_cut_win.win_hsize_align,
					prm_top->prm_cut_win.win_vsize_align);

			if (frc_top->mc_cut_en == 0)
				frc_mc_cut_0(prm_top, src_from_nr);
			else
				frc_mc_cut_1(prm_top, src_from_nr);
			//dpss_rdma_auto_wr_tri(2);
			update_mc_cut_size_to_fw(mc_hsize, mc_vsize,
						crop_top, crop_left, crop_bottom, crop_right);
			dbg_f1("cut_win_en=<%d, %d> frc_mc_cut_1_1\n",
					frc_win->cut_win_en, prm_top->cut_win_en);
		} else if (frc_win->cut_win_en == 0 && prm_top->cut_win_en == 1) {
			prm_top->cut_win_en = 0;
			state_st->cut_pre_mc_work = 1;
			if (frc_top->mc_cut_en == 0)
				frc_mc_cut_0(prm_top, src_from_nr);
			else
				frc_mc_cut_1(prm_top, src_from_nr);
			//dpss_rdma_auto_wr_tri(2);
			update_mc_cut_size_to_fw(prm_top->frm_hsize, prm_top->frm_vsize,
						0, 0, 0, 0);
			dbg_f1("cut_win_en=<%d, %d> frc_mc_cut_1_2\n",
				frc_win->cut_win_en, prm_top->cut_win_en);
		} else {
			dbg_f1("cut_win_en=<%d, %d>\n",
				frc_win->cut_win_en, prm_top->cut_win_en);
		}
		dbg_f1("frc_cut_win_2_step: win set <%d, %d, %d, %d>\n",
				vpp_win->x_st, vpp_win->x_end,
				vpp_win->y_st, vpp_win->y_end);
		win_size_chg_flag = 0;
	}
}

void frc_cut_win_set_2_step(struct frc_win_s *win, struct vframe_s *vfm)
{
	struct PRM_DPSS_TOP *prm_top;
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_cut_win_s *win_s;
	unsigned int src_width, src_height;
	struct frc_state_s *state_st;
	static bool win_size_chg_flag;
	u32 temp_value, temp_value1;

	pchip_st = dpss_get_frc_st();
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data || !pchip_st || !win | !vfm) {
		DBG_ERR("%s: frc_fw or pchip_st or win is null\n", __func__);
		win_size_chg_flag = 0;
		return;
	}
	prm_top  = prm_dpss_top;
	state_st = &pchip_st->state_st;
	frc_top = &pfw_data->frc_top_type;

	if (state_st->mc_cut_position == 0)
		return;  //  // cut before mc

	if ((win->x_size == 0 || win->y_size == 0) && state_st->win_size_zero_flag)
		return;

	prm_top->cut_win_en = 0;
	if (vfm->type & VIDTYPE_COMPRESS) {
		src_width = vfm->compWidth;
		src_height = vfm->compHeight;
	} else {
		src_width = vfm->width;
		src_height = vfm->height;
	}
	win_s    = &pchip_st->win_st;
	if (win_s->win_hbgn != win->x_st || win_s->win_hend != win->x_end ||
		win_s->win_vbgn != win->y_st || win_s->win_vend != win->y_end) {
		win_s->win_hbgn  = win->x_st;
		win_s->win_hend  = win->x_end;
		win_s->win_vbgn  = win->y_st;
		win_s->win_vend  = win->y_end;
		dbg_f1("cut_win_2_step:src_hv<%d,%d>,win st<%d,%d>,win end<%d,%d>,chg_flag:%d\n",
				src_width, src_height,
				win->x_st, win->y_st,
				win->x_end, win->y_end,
				win_size_chg_flag);
		//wr(DPSS_DPE_MC_WIN_CUT_H, temp_value);
		//temp_value = win_s->win_vbgn | (win_s->win_vend << 16);
		//wr(DPSS_DPE_MC_WIN_CUT_V, temp_value);
		// set size register will result to garbage display
#ifdef USE_FRC_PRE_VS_RDMA
		if (rdma_enable()) {
			temp_value = win_s->win_hbgn | (win_s->win_hend << 16);
			DPSS_RDMA_WR_VS(DPSS_DPE_MC_WIN_CUT_H, temp_value);
			temp_value1 = win_s->win_vbgn | (win_s->win_vend << 16);
			DPSS_RDMA_WR_VS(DPSS_DPE_MC_WIN_CUT_V, temp_value1);
			// dpss_rdma_auto_wr_tri(2); // use new rdam function
			win_size_chg_flag = 0;
		} else {
			win_size_chg_flag = 1;
			return;
		}
#else
		win_size_chg_flag = 1;
		return;
#endif
	}
	if (win_size_chg_flag  == 1) {
		temp_value = win_s->win_hbgn | (win_s->win_hend << 16);
		wr(DPSS_DPE_MC_WIN_CUT_H, temp_value);
		temp_value = win_s->win_vbgn | (win_s->win_vend << 16);
		wr(DPSS_DPE_MC_WIN_CUT_V, temp_value);
		// w_reg_bit(DPSS_DPE_MC_MIF_CTRL0, 1, 8, 1);
		dbg_f1("frc_cut_win_2_en=<%d, %d> set\n",
			win_s->cut_win_en, prm_top->cut_win_en);
		dbg_f1("frc_cut_win_2_step: win set <%d, %d, %d, %d> set\n",
				win->x_st, win->x_end,
				win->y_st, win->y_end);
		win_size_chg_flag = 0;
	}
}

int frclink_vpp_check_vf(struct vframe_s *vfm)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;

	if (!vfm || !pchip_st)
		return -1;

	state_st = &pchip_st->state_st;

	if (!state_st->dpss_reg)
		return 0;
	return 1;
}

bool frclink_vpp_check_act(void)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct vinfo_s *vinfo = get_current_vinfo();
	u16  cur_frm_rate = 0;
	u32 width;
	u32 height;

	if (!pchip_st)
		return false;
	state_st = &pchip_st->state_st;

	if (!state_st->dpss_reg)
		return false;

	if (vinfo->sync_duration_den > 0)
		cur_frm_rate = vinfo->sync_duration_num / vinfo->sync_duration_den;
	else
		cur_frm_rate = 0;

	if (cur_frm_rate == 0)
		return false;

	width = vinfo->width;
	height = vinfo->height;
	if (pchip_st->chip == ID_T6W) {
		if (cur_frm_rate > 144 && cur_frm_rate < 200)
			return false;
	} else if (pchip_st->chip == ID_T6X) {
		if ((width == 3840 && height == 2160) &&
			(cur_frm_rate > 150 && cur_frm_rate < 199))
			return false;
		else if ((width == 3840 && height == 1080) &&
			(cur_frm_rate > 288))
			return false;
	}
	dbg_h1("frclink chk act done\n");
	return true;
};

int pvpp_sw_frc(bool on)
{
	return 1;
}

bool get_mc_link_property_change(void)
{
	bool is_vd1_link = false;
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return false;
	state_st = &pchip_st->state_st;
	is_vd1_link = is_vd1_link_state();
	if (!is_vd1_link || !state_st->frc_en || !enable_mc_link ||
		state_st->need_disable_mc_link || state_st->disable_mc_link_intf)
		return false;
	dbg_f2("notify vpp enable mc link (%d,%d,%d,%d,%d)\n",
		is_vd1_link, state_st->frc_en, enable_mc_link,
		state_st->need_disable_mc_link, state_st->disable_mc_link_intf);
	return true;
}

bool is_vd1_link_state(void)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	bool is_vd1_link = rd_vc(VPU_AXIRD_PATH_CTRL) & 0x1;
	bool ret = false;

	if (!pchip_st)
		return is_vd1_link;

	state_st = &pchip_st->state_st;

	if (is_vd1_link && !state_st->is_frc_vpp_link)
		ret = true;
	if (is_vd1_link == state_st->is_frc_vpp_link)
		dbg_f1("vd1_link_state_sw=%d(%d,%d)\n",
			ret, is_vd1_link, !state_st->is_frc_vpp_link);
	return ret;
}

void dpss_enable_mc_link(bool enable)
{
	struct frc_chip_st *pchip_st;
	struct frc_state_s *state_st;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st)
		return;
	state_st = &pchip_st->state_st;

	state_st->disable_mc_link_intf = !enable;
	dbg_f1("disable_mc_link_intf=%d\n", state_st->disable_mc_link_intf);
}

/* for asynchronous temperature control*/
void dpss_set_mc_link_state_asy(u8 enable_mc_link)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;

	pr_frc(1, "cmd_asy: link_en:%d\n", enable_mc_link);
	if (enable_mc_link)
		pchip_st->state_st.need_disable_mc_link_asy = 0;
	else
		pchip_st->state_st.need_disable_mc_link_asy = 1;
}

int pvpp_display_frc(struct vframe_s *vfm,
			struct pvpp_dis_frc_para_in_s *in_para,
			void *out_para)
{
	int ret = 0;
	enum EPVPP_FRC_API_MODE mode;
	enum EPVPP_DISPLAY_FRC_MODE display_mode;
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct frc_state_s *state_st;
	struct dpss_game_state_s *game_st;
	struct frc_cut_win_s *frc_win;
	bool is_vd1_link = false;

	if (!pchip_st || !in_para)
		return ret;

	state_st = &pchip_st->state_st;
	game_st = &pchip_st->game_st;
	frc_win = &pchip_st->win_st;

	if (game_st->game_n2m || game_st->game_film) { // game frc
		ret = pvpp_display_frc_game(vfm, in_para, out_para);
		return ret;
	}

	is_vd1_link = is_vd1_link_state();

	mode = in_para->link_mode;
	display_mode = in_para->dmode;
	if (in_para) {
		dbg_h1("in_para win:size(%d,%d),start(%d,%d),end(%d,%d), orig(%d,%d)\n",
			in_para->win.x_size, in_para->win.y_size,
			in_para->win.x_st, in_para->win.y_st,
			in_para->win.x_end, in_para->win.y_end,
			in_para->win.orig_w, in_para->win.orig_h);
		dbg_h1("in_para vinfo:size(%d,%d)(%d,%d),start(%d,%d),end(%d,%d)\n",
			in_para->vinfo.width, in_para->vinfo.height,
			in_para->vinfo.x_d_size, in_para->vinfo.y_d_size,
			in_para->vinfo.x_d_st, in_para->vinfo.y_d_st,
			in_para->vinfo.x_d_end, in_para->vinfo.y_d_end);
	}

	if (display_mode == EPVPP_DISPLAY_MODE_FRC_BYPASS) {
		if (state_st->is_frc_vpp_link) {
			if (!state_st->mc_phase0_rdma && pchip_st->chip == ID_T6W)
				dpss_rdma_pvs_patch(DPSS_DPE_MC_PHASE, 0);
			state_st->is_frc_vpp_link = 0;
			state_st->have_update_vfcd = 0;
			state_st->check_fallback = 0;
			state_st->mc_link_available = false;
			state_st->dae0_available_cnt = 0;
			dbg_f1("bypass frc\n");
		}
		if (is_vd1_link)
			w_reg_bit(DPSS_DPE_MC_START_CTRL, 3, 0, 2);
		ret = 0;
	} else if (display_mode == EPVPP_DISPLAY_MODE_FRC) {
		state_st->vpp_speed_no_ok = vpu_speed_check(&in_para->vinfo);

		if (!state_st->dpss_reg || !state_st->dpe_ready ||
			!enable_mc_link || state_st->need_disable_mc_link ||
			state_st->need_disable_mc_link_asy ||
			state_st->disable_mc_link_intf ||
			(state_st->unformat_bypass && state_st->special_format == 1) ||
			dpss_dae_frm_cnt_src0 <= state_st->enable_frclink_cnt ||
			state_st->vpp_speed_no_ok)
			goto exit;

		if (is_vd1_link && (!state_st->mc_set_phase0 || !state_st->mc_link_available)) {
			state_st->need_set_phase0 = true;
			state_st->is_frc_vpp_link = 0;
			dbg_f1("need_set_phase0=%d, mc_link_avail=%d\n",
				state_st->need_set_phase0, state_st->mc_link_available);
			return ret;
		}
		if (is_vd1_link && state_st->check_fallback == 0) {
			if (frc_get_current_frame())
				state_st->check_fallback = 1;
			return ret;
		}
		state_st->need_set_phase0 = false;
		if (!state_st->is_frc_vpp_link) {
			state_st->is_frc_vpp_link = 1;
			state_st->have_update_vfcd = 1;
			wr(DPSS_DPE_MC_TOP_RESET, BIT_25); // RESET BIT 25
			w_reg_bit(DPSS_DPE_MC_START_CTRL, 2, 0, 2);
			hw_mc_vfcd_cfg_update();
			state_st->mc_bypass = true;
			state_st->mc_bypass_cnt = 1;
			frc_set_mc_bypass(3);
			dbg_f1("enable frc\n");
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

exit:
	state_st->is_frc_vpp_link = 0;
	state_st->have_update_vfcd = 0;
	state_st->check_fallback = 0;
	state_st->mc_link_available = false;
	state_st->dae0_available_cnt = 0;
	dbg_f2("reg=%d,dpe_rdy=%d,enable_mc_link=%d,dis_mc_link=(%d,%d),%d,skip=%d\n",
		state_st->dpss_reg, state_st->dpe_ready, enable_mc_link,
		state_st->need_disable_mc_link,
		state_st->need_disable_mc_link_asy,
		state_st->disable_mc_link_intf,
		state_st->vpp_speed_no_ok);
	return 0;
}

