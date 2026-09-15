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

void dpss_frc_set_dejudder(u8 dejudder_level)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;

	mutex_lock(&pchip_st->trick_play_lock);
	if (pchip_st->state_st.trick_play_en) {
		pchip_st->state_st.trick_play_orig_dejudder = dejudder_level;
		pchip_st->state_st.trick_play_level_saved = true;
		mutex_unlock(&pchip_st->trick_play_lock);
		pr_frc(1, "trick_play_en, save dejudder=%d\n", dejudder_level);
		return;
	}
	frc_set_dejudder_level(dejudder_level);
	mutex_unlock(&pchip_st->trick_play_lock);
}
EXPORT_SYMBOL(dpss_frc_set_dejudder);

void dpss_frc_set_deblur(u8 deblur_level)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();

	if (!pchip_st)
		return;

	mutex_lock(&pchip_st->trick_play_lock);
	if (pchip_st->state_st.trick_play_en) {
		pchip_st->state_st.trick_play_orig_deblur = deblur_level;
		pchip_st->state_st.trick_play_level_saved = true;
		mutex_unlock(&pchip_st->trick_play_lock);
		pr_frc(1, "trick_play_en, save deblur=%d\n", deblur_level);
		return;
	}
	frc_set_deblur_level(deblur_level);
	mutex_unlock(&pchip_st->trick_play_lock);
}
EXPORT_SYMBOL(dpss_frc_set_deblur);

///////////////////////////////////////////////////////////
/*
 * get current frc video latency
 * return: ms
 */
int dpss_frc_get_video_latency_for_gd(void)
{
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct vinfo_s *vinfo;
	struct frc_state_s *state_st;
	u32 vout_hz = 0, is_mc_link = 0;
	int delay_time = -1;/*ms*/
	u8 frm_rate;
	enum DPSS_FRC_RATIO frc_ratio;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st) {
		DBG_ERR("%s pchip_st is null\n", __func__);
		return -1;
	}
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return -1;
	frc_top = &pfw_data->frc_top_type;

	vinfo = get_current_vinfo();
	if (!vinfo)
		return -1;

	if (vinfo && vinfo->sync_duration_den != 0)
		vout_hz = vinfo->sync_duration_num / vinfo->sync_duration_den;
	else
		return -1;

	frc_top->film_mode  = rd(FRC_REG_PHS_TABLE) >> 8 & 0xFF;

	state_st = &pchip_st->state_st;
	frm_rate = state_st->n2m_status.input_framerate;
	frc_ratio = state_st->n2m_status.frc_ratio;
	is_mc_link = !is_vd1_link_state();

	if (is_mc_link) {
		if (frm_rate == 0)
			return -1;
		else if (frc_ratio == DPSS_FRC_RATIO_1_1 &&
				frm_rate == vout_hz)
			delay_time =  35 * 100 / vout_hz;
		else
			delay_time =  35 * 100 / frm_rate;
	} else {
		delay_time = 0;
	}
	dbg_f2("%s delay_time = %d ms\n",
		__func__, delay_time);
	return delay_time;
}
EXPORT_SYMBOL(dpss_frc_get_video_latency_for_gd);

/*
 * get current frc video latency 1
 * return: out vsync num
 */
int dpss_frc_get_video_latency_for_gd1(void)
{
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct vinfo_s *vinfo;
	struct frc_state_s *state_st;
	u32 vout_hz = 0, is_mc_link = 0;
	int delay_time = -1;/*ms*/
	u8 frm_rate;
	enum DPSS_FRC_RATIO frc_ratio;
	int delay_vsync_num = 0;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st) {
		DBG_ERR("%s pchip_st is null\n", __func__);
		return -1;
	}
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return -1;
	frc_top = &pfw_data->frc_top_type;

	vinfo = get_current_vinfo();
	if (!vinfo)
		return -1;
	if (vinfo && vinfo->sync_duration_den != 0)
		vout_hz = vinfo->sync_duration_num / vinfo->sync_duration_den;
	else
		return -1;

	frc_top->film_mode  = rd(FRC_REG_PHS_TABLE) >> 8 & 0xFF;

	state_st = &pchip_st->state_st;
	frm_rate = state_st->n2m_status.input_framerate;
	frc_ratio = state_st->n2m_status.frc_ratio;
	is_mc_link = !is_vd1_link_state();

	if (is_mc_link) {
		if (frm_rate == 0)
			return -1;
		else if (frc_ratio == DPSS_FRC_RATIO_1_1 &&
				frm_rate == vout_hz)
			delay_time =  35 * 100 / vout_hz;
		else
			delay_time =  35 * 100 / frm_rate;
	} else {
		delay_time = 0;
	}

	if (delay_time > 0)
		delay_vsync_num = delay_time * vout_hz / 1000;
	else
		delay_vsync_num = -2;
	dbg_f2("%s delay_vsync_num = %d\n",
			__func__, delay_vsync_num);

	return delay_vsync_num;
}
EXPORT_SYMBOL(dpss_frc_get_video_latency_for_gd1);

#define FRC_DELTA_CNT 64

/* for upper-layer configuration and debugging */
static struct frc_latency_st delta_ms[FRC_DELTA_CNT] = {
	/* in_fps  out_fps  delta_ms */
	{  0,      0,       0},
};

void dump_delta_ms(void)
{
	int i;

	for (i = 0; i < FRC_DELTA_CNT; i++) {
		if (!delta_ms[i].in_fps)
			break;
		DBG_INF("in_fps:%-4d out_fps:%-4d delta_ms:%d\n",
			delta_ms[i].in_fps, delta_ms[i].out_fps,
			delta_ms[i].delta_ms);
	}
}

static int get_delta_ms(int in_fps, int out_fps)
{
	int i, delta = 0;

	for (i = 0; i < FRC_DELTA_CNT; i++) {
		if (!delta_ms[i].in_fps)
			break;
		if (in_fps == delta_ms[i].in_fps && out_fps == delta_ms[i].out_fps)
			delta = delta_ms[i].delta_ms;
	}

	return delta;
}

void set_delta_ms(int in_fps, int out_fps, int delta)
{
	int i, old_delta = 0, found = 0;

	for (i = 0; i < FRC_DELTA_CNT; i++) {
		if (!delta_ms[i].in_fps)
			break;
		if (in_fps == delta_ms[i].in_fps && out_fps == delta_ms[i].out_fps) {
			old_delta = delta_ms[i].delta_ms;
			delta_ms[i].delta_ms = delta;
			found = 1;
			DBG_INF("in_fps:%d out_fps:%d delta_ms:%d->%d\n",
				in_fps, out_fps, old_delta, delta);
		}
	}
	if (!found) {
		if (i < FRC_DELTA_CNT) {
			delta_ms[i].in_fps = in_fps;
			delta_ms[i].out_fps = out_fps;
			delta_ms[i].delta_ms = delta;
			DBG_INF("in_fps:%d out_fps:%d delta_ms:%d\n",
				in_fps, out_fps, delta);
		} else {
			DBG_ERR("no space to store\n");
		}
	}
}

int dpss_frc_get_video_latency(void)
{
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct vinfo_s *vinfo;
	struct frc_state_s *state_st;
	u32 vout_hz = 0, is_mc_link = 0, memc_bypass;
	int delay_time = -1, delta_ms = 0;/*ms*/
	u8 frm_rate;
	enum DPSS_FRC_RATIO frc_ratio;

	pchip_st = dpss_get_frc_st();
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pchip_st || !pchip_st->frc_en || !pfw_data) {
		dbg_f2("dpss_get_video_latency pchip_st or frc no ready\n");
		return -1;
	}

	frc_top = &pfw_data->frc_top_type;

	vinfo = get_current_vinfo();
	if (!vinfo)
		return -1;

	if (vinfo && vinfo->sync_duration_den != 0)
		vout_hz = vinfo->sync_duration_num / vinfo->sync_duration_den;
	else
		return -1;

	frc_top->film_mode  = rd(FRC_REG_PHS_TABLE) >> 8 & 0xFF;

	state_st = &pchip_st->state_st;
	frm_rate = state_st->n2m_status.input_framerate;
	frc_ratio = state_st->n2m_status.frc_ratio;

	if (vpu_clk_get() > 400)
		is_mc_link = !is_vd1_link_state();
	else
		is_mc_link = 0;

	if (frc_top->memc_enable != 1 || !state_st->dpss_reg) {
		delay_time = 0;
		// dbg_f2("delay_time=0, memc_enable:%d", frc_top->memc_enable);
	} else if (is_mc_link) {
		memc_bypass = rd(FRC_MC_HW_CTRL0) & 0x1;
		// if (memc_bypass == 1) {
		//	delay_time = 0;
		//} else if (frm_rate == 0) {
		// if (frm_rate == 0) {
		//	delay_time = 50;
		if (frc_ratio == DPSS_FRC_RATIO_1_1 &&
				frm_rate == vout_hz) {
			delta_ms = get_delta_ms(frm_rate, vout_hz);
			//delay_time = (25 * 100 * 100 / vout_hz) / 100;
			delay_time = (35 * 100 * 100 / vout_hz) / 100;
			delay_time += delta_ms;
		} else {
			delta_ms = get_delta_ms(frm_rate, vout_hz);
			//delay_time = (20 * 100 * 100 / frm_rate) / 100 +
			//		(5 * 100 * 100 / vout_hz) / 100;
			delay_time = (20 * 100 * 100 / frm_rate) / 100 +
					(15 * 100 * 100 / vout_hz) / 100;
			delay_time += delta_ms;
		}
		// dbg_f2("delay_time:%d, memc_bypass:%d", delay_time, memc_bypass);
		if (frc_delay_dbg)
			delay_time = frc_delay_dbg; // ms
	} else {
		delay_time = 50;
		// dbg_f2("other delay_time = %d", delay_time);
	}
	dbg_f2("%s delay_time = %d ms delta_ms:%d vout_hz:%d frm_rate:%d frc_ratio:%d\n",
		__func__, delay_time, delta_ms, vout_hz, frm_rate, frc_ratio);

	return delay_time;
}
EXPORT_SYMBOL(dpss_frc_get_video_latency);

int dpss_frc_get_video_latency_new(u32 input_fps, u32 output_fps)
{
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_state_s *state_st;
	u32 is_mc_link = 0, memc_bypass;
	int delay_time = -1, delta_ms = 0;/*ms*/
	u8 frm_rate;
	enum DPSS_FRC_RATIO frc_ratio;

	pchip_st = dpss_get_frc_st();
	if (!pchip_st) {
		dbg_f2("get_frc_latency_new：pchip_st is null\n");
		return -1;
	}
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return -1;
	frc_top = &pfw_data->frc_top_type;

	frc_top->film_mode  = rd(FRC_REG_PHS_TABLE) >> 8 & 0xFF;

	state_st = &pchip_st->state_st;
	frm_rate = state_st->n2m_status.input_framerate;
	frc_ratio = state_st->n2m_status.frc_ratio;
	is_mc_link = !is_vd1_link_state();

	if (frc_top->memc_enable != 1) {
		delay_time = 0;
		// dbg_f2("delay_time=0, memc_enable:%d", frc_top->memc_enable);
	} else if (is_mc_link) {
		memc_bypass = rd(FRC_MC_HW_CTRL0) & 0x1;
		// if (memc_bypass == 1) {
		//	delay_time = 0;
		//} else if (frm_rate == 0) {
		// if (frm_rate == 0) {
		//	delay_time = 50;
		if (frc_ratio == DPSS_FRC_RATIO_1_1 &&
				frm_rate == output_fps) {
			delta_ms = get_delta_ms(frm_rate, output_fps);
			//delay_time = (25 * 100 * 100 / output_fps) / 100;
			delay_time = (35 * 100 * 100 / output_fps) / 100; // rdma_8buf
			delay_time += delta_ms;
		} else {
			delta_ms = get_delta_ms(frm_rate, output_fps);
			//delay_time = (20 * 100 * 100 / frm_rate) / 100 +
			//		(5 * 100 * 100 / output_fps) / 100;
			delay_time = (20 * 100 * 100 / frm_rate) / 100 +
					(15 * 100 * 100 / output_fps) / 100; // rdma_8buf
			delay_time += delta_ms;
		}
		// dbg_f2("delay_time:%d, memc_bypass:%d", delay_time, memc_bypass);
		if (frc_delay_dbg)
			delay_time = frc_delay_dbg; // ms
	} else {
		delay_time = 50;
		// dbg_f2("other delay_time = %d", delay_time);
	}
	dbg_f2("delay_time = %dms delta_ms:%d input_hz:%d vout_hz:%d frm_rate:%d frc_ratio:%d\n",
		 delay_time, delta_ms, input_fps, output_fps, frm_rate, frc_ratio);

	return delay_time;
}
EXPORT_SYMBOL(dpss_frc_get_video_latency_new);

//dpss_frc_get_video_latency_new1 used for tunnel avsync strategy called by videodisplay
int dpss_frc_get_video_latency_new1(u32 input_fps, u32 output_fps)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	int delay_time = -1, delta_ms = 0;/*ms*/

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return -1;
	frc_top = &pfw_data->frc_top_type;

	if (frc_top->memc_enable != 1) {
		delay_time = 0;
		// dbg_f2("delay_time=0, memc_enable:%d", frc_top->memc_enable);
	} else if (input_fps != 0 && output_fps != 0) {
		delta_ms = get_delta_ms(input_fps, output_fps);
		//delay_time = (20 * 100 * 100 / frm_rate) / 100 +
		//		(5 * 100 * 100 / output_fps) / 100;
		delay_time = (20 * 100 * 100 / input_fps) / 100 +
				(15 * 100 * 100 / output_fps) / 100; // rdma_8buf
		delay_time += delta_ms;
	} else {
		delay_time = 50;
	}

	dbg_f2("delay_time = %dms delta_ms:%d input_hz:%d vout_hz:%d\n",
		 delay_time, delta_ms, input_fps, output_fps);
	return delay_time;
}
EXPORT_SYMBOL(dpss_frc_get_video_latency_new1);

void dpss_frc_get_memc_gmv(struct memc_gmv_s *memc_gmv)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_fw_alg_ctrl_s *pfrc_fw_alg_ctrl;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data || !memc_gmv) {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return;
	}

	pfrc_fw_alg_ctrl = (struct dpss_frc_fw_alg_ctrl_s *)&pfw_data->frc_fw_alg_ctrl;

	memc_gmv->gmv_x = pfrc_fw_alg_ctrl->frc_algctrl_s16param1;
	memc_gmv->gmv_y = pfrc_fw_alg_ctrl->frc_algctrl_s16param2;

	pr_frc(1, "gmv_x=%d, gmv_y=%d\n", memc_gmv->gmv_x, memc_gmv->gmv_y);
}

void dpss_set_mc_link_state(u8 enable_mc_link)
{
	struct frc_chip_st *pchip_st = dpss_get_frc_st();
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data || !pchip_st)
		return;

	frc_top = &pfw_data->frc_top_type;

	if (enable_mc_link == frc_top->memc_enable)
		return;

	pr_frc(1, "ext_ctrl: link_en:%d\n", enable_mc_link);
	if (enable_mc_link) {
		pchip_st->state_st.need_disable_mc_link = false;
		pchip_st->state_st.ui_set_n2m = false;
	} else {
		pchip_st->state_st.need_disable_mc_link = true;
		pchip_st->state_st.ui_set_n2m = true;
	}

	frc_top->memc_enable = enable_mc_link;
	pr_frc(1, "need_disable_mc_link=%d\n", pchip_st->state_st.need_disable_mc_link);
	usleep_range(500, 800);
}
EXPORT_SYMBOL(dpss_set_mc_link_state);

void dpss_frc_set_mc_bypass(u8 enable_mc)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	u8 memc_stats = 0;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data)
		return;
	frc_top = &pfw_data->frc_top_type;
	if (frc_top->memc_enable == 2) {
		memc_stats = rd(FRC_MC_HW_CTRL0) & 0x1;
		frc_top->memc_enable = memc_stats ? 0 : 1;
	}
	if (enable_mc == frc_top->memc_enable)
		return;
	pr_frc(1, "ext_ctrl: memc_enable :%d\n", enable_mc);
	if (enable_mc == 0) {
		w_reg_bit(FRC_MC_DBG_PHASE_EN, 0x3, 16, 2);
		w_reg_bit(FRC_MC_HW_CTRL0, 0x3, 0, 2);
	} else  { //  if (enable_mc == 0)
		w_reg_bit(FRC_MC_DBG_PHASE_EN, 0x0, 16, 2);
		w_reg_bit(FRC_MC_HW_CTRL0, 0x0, 0, 2);
	}
	frc_top->memc_enable = enable_mc;
}

void dpss_get_motion(unsigned int *mot)
{
	struct dpss_frc_fw_data_s *pfw_data;
	int i;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (pfw_data && mot) {
		for (i = 0; i <= 19; i++)
			mot[i] = pfw_data->reg_val[i].val;
	}
}
EXPORT_SYMBOL(dpss_get_motion);

int dpss_frc_fpp_memc_set_level(u8 level, u8 num)
{
	struct dpss_frc_fw_data_s *pfw_data;
	int flag = 0;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pfw_data) {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return 0;
	}
	pr_frc(1, "fpp_set_memc_level:%d[%d]\n", level, num);
	if (level != pfw_data->frc_top_type.frc_memc_level) {
		pfw_data->frc_top_type.frc_memc_level = level;
		flag = 1;
	}
	if (num != pfw_data->frc_top_type.frc_memc_level_1) {
		pfw_data->frc_top_type.frc_memc_level_1 = num;
		flag = 1;
	}
	if (pfw_data->frc_memc_level && flag)
		pfw_data->frc_memc_level(pfw_data);
	return 1;
}

int dpss_frc_tell_alg_vendor(u8 vendor_info)
{
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct dpss_frc_fw_alg_ctrl_s *pfrc_fw_alg_ctrl;

	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (pfw_data) {
		frc_top = &pfw_data->frc_top_type;
	} else {
		DBG_ERR("%s: frc_fw is null\n", __func__);
		return 0; // add abnormal case
	}
	pfrc_fw_alg_ctrl = (struct dpss_frc_fw_alg_ctrl_s *)&pfw_data->frc_fw_alg_ctrl;
	pr_frc(1, "tell_alg_vendor:0x%x\n", vendor_info);
	if (pfrc_fw_alg_ctrl->frc_algctrl_u8vendor != vendor_info)
		pfrc_fw_alg_ctrl->frc_algctrl_u8vendor = vendor_info;
	return 1;
}

void dpss_get_frc_info(unsigned int *frc_info)
{
	struct frc_chip_st *pchip_st;
	struct dpss_frc_fw_data_s *pfw_data;
	struct dpss_frc_top_type_s *frc_top;
	struct frc_state_s *state_st;
	u32 is_mc_link = 0, i = 0;

	pchip_st = dpss_get_frc_st();
	pfw_data = (struct dpss_frc_fw_data_s *)dpss_get_fw_data();
	if (!pchip_st || !pchip_st->frc_en || !pfw_data) {
		dbg_f2("dpss frc is not ready\n");
		return;
	}

	frc_top = &pfw_data->frc_top_type;
	state_st = &pchip_st->state_st;

	if (vpu_clk_get() > 400)
		is_mc_link = is_vd1_link_state();
	else
		is_mc_link = 0;

	if (frc_top->memc_enable != 1 || !state_st->dpss_reg || is_mc_link) {
		for (i = 0; i < 50; i++)
			frc_info[i] = 0xf0f0f0f0;
		dbg_f2("dpss no frc motion\n");
	} else {
		for (i = 0; i < 50; i++)
			frc_info[i] = pfw_data->reg_val[i].addr;
		dbg_f2("dpss get frc motion\n");
	}
}
EXPORT_SYMBOL(dpss_get_frc_info);
