// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/amlogic/media/vrr/vrr.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/video_sink/vpp.h>
#include <linux/amlogic/media/registers/cpu_version.h>
#include <linux/amlogic/media/amvecm/amvecm.h>
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include "reg_helper.h"
#include "frame_lock_policy.h"
#include "vlock.h"
#include <linux/amlogic/media/vout/backlight/aml_ldim.h>
#include <linux/amlogic/media/vout/backlight/aml_bl.h>
#include <linux/amlogic/media/dpss/frc_common_x.h>
#include "../../vrr/vrr_drv.h"
#ifdef CONFIG_AMLOGIC_LCD
#include <linux/amlogic/media/vout/lcd/lcd_vout.h>
#endif

#define framelock_pr_info(fmt, args...)      pr_info("FrameLock: " fmt "", ## args)
#define FrameLockERR(fmt, args...)     pr_err("FrameLock ERR: " fmt "", ## args)

#define VRR_VARIANCE_CNT 10
#define VRR_POLICY_DEBUG_FLAG				BIT(0)
#define VRR_POLICY_VARIANCE_FLAG			BIT(1)
#define VRR_POLICY_LOCK_STATUS_DEBUG_FLAG	BIT(2)
#define VRR_POLICY_DEBUG_RANGE_FLAG			BIT(3)
#define VRR_POLICY_DEBUG_FREERUN_FLAG		BIT(4)
#define VRR_POLICY_DEBUG_VF_FLAG			BIT(5)
#define VRR_POLICY_DEBUG_LD_FLAG			BIT(6)

#define VRRLOCK_SUP_MODE	(VRRLOCK_SUPPORT_HDMI | VRRLOCK_SUPPORT_CVBS)

int frame_lock_debug;

int sum1, sum2;
int avg_val;
int frame_in_cnt, vrr_lcnt_variance;
int lcnt_reg_val[VRR_VARIANCE_CNT] = {0};
unsigned int frame_lock_en = 1;
unsigned int vrr_priority;
unsigned int vrr_delay_line = 200;
unsigned int vrr_delay_line_50hz = 550;
unsigned int vrr_delay_line_pre;

unsigned int qms_input_pre;
unsigned int vrr_delay_line_pre;
bool lfc_mode_pre;

static unsigned int vrrlock_support = VRRLOCK_SUP_MODE;
static unsigned int vrr_dis_cnt_no_vf_limit = 5;
static unsigned int vrr_outof_rge_cnt = 10;
static unsigned int vrr_skip_frame_cnt = 15;

static unsigned int vrr_display_mode_chg_cmd;
//static unsigned int vrr_display_mode_chg_cmd_pre;
static unsigned int vrr_mode_chg_skip_cnt = 10;

static struct completion vrr_off_done;

struct freesync_vsif_s freesync_vsif_data;
struct freesync_vtem_s freesync_vtem_data;
static unsigned int freesync_pb6_data_pre;

static unsigned int hdr_low_latency;
unsigned int vrr_line_hdr_50hz = 3250;
unsigned int vrr_line_hdr_60hz = 2350;

u8 freesync_ld_ctrl;

static unsigned int lfc_support;
static unsigned int vrrlock_double_support;

static int lock_flag;
static int base_fps;
static unsigned int vrr_dec_state;
static unsigned int vrr_signal_pre;

static int vrr_disable_cnt = 3;
static unsigned int vrr_enable_cnt;
static unsigned int vout_base;
static unsigned int check_delay_vsync;
static unsigned int vrr_phase_cnt;

struct vrr_sig_sts frame_sts = {
	.vrr_support = false,
	.vrr_lfc_mode = false,
	.vrr_cinema_flg = true,
	.vrr_m_const_flg = false,
	.vrr_pre_en = 0,
	.vrr_en = 0,
	.vrr_policy = 0,
	.vrr_policy_pre = 0,
	.vrr_frame_sts = FRAMELOCK_INVALID,
	.vrr_frame_pre_sts = FRAMELOCK_INVALID,
	.vrr_frame_lock_type = 0,
	.vrr_frame_cur = 0,
	.vrr_frame_in_frame_cnt = 0,
	.vrr_frame_in_frame_cnt = 0,
	.vrr_frame_in_fps_min = 48,
	.vrr_frame_in_fps_max = 120,
	.vrr_frame_out_fps_min = 48,
	.vrr_frame_out_fps_max = 120,
	.vrr_small_window = false,
	.vrr_check_signal = 10,
};

int get_framelock_sta(void)
{
	return frame_sts.vrr_frame_sts;
}

void frame_lock_set_vrr_support_flag(bool support_flag)
{
	frame_sts.vrr_support = support_flag;
}

bool get_vrr_support_st(void)
{
	return frame_sts.vrr_support;
}

void frame_lock_param_config(struct device_node *node)
{
	unsigned int val = 0;
	int ret;

	ret = of_property_read_u32(node, "vrr_priority", &val);
	if (!ret)
		vrr_priority = val;
}

unsigned int frame_lock_show_vout_framerate(void)
{
	unsigned int fr = 0;

	#ifdef CONFIG_AMLOGIC_VOUT_SERVE
	fr = vout_frame_rate_measure(1);
	#endif

	return fr;
}

void frame_lock_vrr_off_done_init(void)
{
	init_completion(&vrr_off_done);
}

void frame_lock_mode_chg(unsigned int cmd)
{
	int ret;

	if (cmd == VOUT_EVENT_MODE_CHANGE) {
		vrr_mode_chg_skip_cnt = 10;
		vrr_display_mode_chg_cmd = cmd;
	} else if (cmd == VOUT_EVENT_MODE_CHANGE_PRE) {
		vrr_display_mode_chg_cmd = cmd;
		if (frame_sts.vrr_en) {
			reinit_completion(&vrr_off_done);
			ret = wait_for_completion_timeout(&vrr_off_done, msecs_to_jiffies(100));
			if (!ret)
				framelock_pr_info("%s: wait_for_completion_timeout\n", __func__);
		}
	}
}

void frame_lock_parse_param(char *buf_orig, char **parm)
{
	char *ps, *token;
	unsigned int n = 0;
	char delim1[3] = " ";
	char delim2[2] = "\n";

	ps = buf_orig;
	strcat(delim1, delim2);
	while (1) {
		token = strsep(&ps, delim1);
		if (!token)
			break;
		if (*token == '\0')
			continue;
		parm[n++] = token;
	}
}

void frame_lock_local_dimming_ctrl(u8 freesync_spd_pb6)
{
#ifdef CONFIG_AMLOGIC_BL_LDIM
	struct aml_ldim_driver_s *ldim_drv = aml_ldim_get_driver();
#endif

	if (freesync_spd_pb6 & 0x20 && freesync_spd_pb6 & 0x8) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_LD_FLAG)
			framelock_pr_info("disable local dimming!!!");
#ifdef CONFIG_AMLOGIC_BL_LDIM
		if (ldim_drv->ld_sel_ctrl)
			ldim_drv->ld_sel_ctrl(0);
#endif
	} else {
		if (frame_lock_debug & VRR_POLICY_DEBUG_LD_FLAG)
			framelock_pr_info("enable local dimming!!!");
#ifdef CONFIG_AMLOGIC_BL_LDIM
		if (ldim_drv->ld_sel_ctrl)
			ldim_drv->ld_sel_ctrl(1);
#endif
	}
}

int frame_lock_phase_vtem_data(struct vframe_s *vf)
{
	int  ret = -1;

	if (!vf) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
			framelock_pr_info("%s vf is NULL!!!\n", __func__);
		return ret;
	}

	if (!vf->vtem.addr) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
			framelock_pr_info("vf->vtem.addr is NULL!!!\n");
		return ret;
	}

	if (vf->vtem.size == 0) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
			framelock_pr_info("vf->vtem.size = 0\n");
		return ret;
	}

	if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
		framelock_pr_info("vtem.size = %d\n", vf->vtem.size);

	memset(&freesync_vtem_data, 0, sizeof(struct freesync_vtem_s));
	memcpy(&freesync_vtem_data, vf->vtem.addr, vf->vtem.size * sizeof(u8));

	return ret;
}

int frame_lock_parse_spd_data(struct vframe_s *vf)
{
	int ret = -1;

	if (!vf) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
			framelock_pr_info("vf is NULL!!!");
		return ret;
	}

	if (!vf->spd.addr) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
			framelock_pr_info("vf->spd.addr is NULL!!!");
		return ret;
	}

	if (vf->spd.size == 0) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
			framelock_pr_info("vf->spd.size = 0, return !!!");
		return ret;
	}

	if (frame_lock_debug & VRR_POLICY_DEBUG_VF_FLAG)
		framelock_pr_info("vf->spd.size = %d", vf->spd.size);

	memset(&freesync_vsif_data, 0, sizeof(struct freesync_vsif_s));
	memcpy(&freesync_vsif_data, vf->spd.addr, vf->spd.size * sizeof(u8));

	frame_lock_phase_vtem_data(vf);

	if (freesync_pb6_data_pre != freesync_vsif_data.freesync_ctr1)
		frame_lock_local_dimming_ctrl(freesync_vsif_data.freesync_ctr1);

	freesync_pb6_data_pre = freesync_vsif_data.freesync_ctr1;

	return ret;
}

int flock_vrr_nfy_callback(struct notifier_block *block, unsigned long cmd,
			  void *para)
{
	struct vrr_notifier_data_s *vrr_data;

	vrr_data = (struct vrr_notifier_data_s *)para;

	if (!vrr_data)
		return 0;

	switch (cmd) {
	case FRAME_LOCK_EVENT_ON:
		if (frame_sts.vrr_support) {
			frame_sts.vrr_policy = vrr_data->vrr_mode;
			frame_sts.vrr_en = vrr_priority ? 1 : vrr_data->vrr_mode;
		} else {
			frame_sts.vrr_en = 0;
		}

		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s FRAME_LOCK_EVENT_ON vrr_en:%d, line_dly:%d\n",
			__func__, frame_sts.vrr_en, vrr_data->line_dly);

		break;
	case FRAME_LOCK_EVENT_OFF:
		frame_sts.vrr_en = 0;

		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s FRAME_LOCK_EVENT_OFF vrr_en:%d\n",
			__func__, frame_sts.vrr_en);

		break;
	case VRR_EVENT_UPDATE:
		frame_sts.vrr_frame_out_fps_min = vrr_data->dev_vfreq_min;
		frame_sts.vrr_frame_out_fps_max = vrr_data->dev_vfreq_max;

		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s vrr_frame_out_fps_min:%d  vrr_frame_out_fps_max:%d\n",
			__func__, frame_sts.vrr_frame_out_fps_min,
			frame_sts.vrr_frame_out_fps_max);

		break;
	default:
		break;
	}

	return 0;
}

u16 frame_lock_get_vrr_status(void)
{
	return frame_sts.vrr_policy;//0:fixed frame rate,1:variable frame rate
}

u32 frame_lock_chk_is_small_win(struct vpp_frame_par_s *cur_video_sts, struct vinfo_s *vinfo)
{
	u32 scaler_vout;
	u32 panel_vout;

	if (!cur_video_sts || !vinfo) {
		frame_sts.vrr_small_window = true;
		return 1;
	}

	panel_vout = (vinfo->height * 75) / 100;
	scaler_vout = cur_video_sts->VPP_vsc_endp -
		cur_video_sts->VPP_vsc_startp;

	if (scaler_vout < panel_vout &&
	    cur_video_sts->VPP_vsc_endp > cur_video_sts->VPP_vsc_startp) {
		frame_sts.vrr_small_window = true;
		if (frame_lock_debug & VRR_POLICY_VARIANCE_FLAG)
			framelock_pr_info("active:%d start:%d end:%d\n",
				vinfo->height, cur_video_sts->VPP_vsc_startp,
				cur_video_sts->VPP_vsc_endp);
		return 1;
	}

	frame_sts.vrr_small_window = false;
	return 0;
}

bool frame_lock_check_freerun_mode(struct vinfo_s *vinfo)
{
	int ret = false;

	if (!vinfo)
		return ret;

	if (vinfo->fr_adj_type == VOUT_FR_ADJ_FREERUN &&
		frame_sts.vrr_frame_cur == 60)
		ret = true;
	else
		ret = false;

	if ((frame_lock_debug & VRR_POLICY_DEBUG_FREERUN_FLAG) &&
		vinfo->fr_adj_type == VOUT_FR_ADJ_FREERUN)
		framelock_pr_info("%s vrr_frame_cur:%d fr_adj_type:%d ret:%d\n",
			__func__, frame_sts.vrr_frame_cur,
			vinfo->fr_adj_type, ret);

	return ret;
}
#endif

bool frame_lock_vrr_lock_status(void)
{
	int ret = false;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (aml_vrr_state() && vrr_phase_cnt <= 1)
		ret = true;

	if (frame_lock_debug & VRR_POLICY_LOCK_STATUS_DEBUG_FLAG)
		framelock_pr_info("lock_status = %d\n", ret);
#endif

	return ret;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
bool frame_lock_lfc_mode_check(void)
{
	bool ret = false;

	if (frame_sts.vrr_cinema_flg)
		if (frame_sts.vrr_m_const_flg)
			ret = true;
		else if (frame_sts.vrr_policy)
			ret = false;
		else
			ret = vrr_priority ? true : false;
	else if (frame_sts.vrr_policy)
		ret = false;
	else
		ret = vrr_priority ? true : false;

	return ret;
}

bool frame_lock_lfc_rate_check(struct vframe_s *vf, struct vinfo_s *vinfo)
{
	bool ret = false;

	if (!vf || !vinfo)
		return ret;

	if ((frame_sts.vrr_frame_cur == 50 && vinfo->std_duration == 100) ||
		(frame_sts.vrr_frame_cur == 60 && vinfo->std_duration == 120))
		ret = true;

	return ret;
}

int frame_lock_calc_lcnt_variance_val(struct vframe_s *vf)
{
	int i;
	int lcnt_reg_status;

	if (!vf) {
		//FrameLockERR("vf NULL,return!!!, cur_out_frame_rate:%d\n",
		//	frame_lock_show_vout_framerate());
		frame_in_cnt = 0;
		sum1 = 0;
		sum2 = 0;
		return -1;
	}

	lcnt_reg_status = READ_VPP_REG_EX(0x1204, 0);
	lcnt_reg_val[frame_in_cnt] = lcnt_reg_status & 0xffff;

	if (frame_in_cnt == 0)
		vrr_lcnt_variance = 0;

	if (frame_lock_debug & VRR_POLICY_VARIANCE_FLAG)
		framelock_pr_info("lcnt_reg_val:0x%x  lcnt_reg_status[%d] = %d\n",
			lcnt_reg_status, frame_in_cnt, lcnt_reg_val[frame_in_cnt]);

	if (frame_in_cnt >= VRR_VARIANCE_CNT - 1) {
		for (i = 0; i < VRR_VARIANCE_CNT; i++)
			sum1 += lcnt_reg_val[i];

		avg_val = sum1 / VRR_VARIANCE_CNT;

		for (i = 0; i < VRR_VARIANCE_CNT; i++)
			sum2 += (lcnt_reg_val[i] - avg_val) *
				(lcnt_reg_val[i] - avg_val);
		vrr_lcnt_variance = sum2 / VRR_VARIANCE_CNT;

		sum1 = 0;
		sum2 = 0;
		frame_in_cnt = 0;

		if (frame_lock_debug & VRR_POLICY_VARIANCE_FLAG)
			framelock_pr_info("avg_val:%d vrr_lcnt_variance = %d\n",
				avg_val, vrr_lcnt_variance);
		return 0;
	}
	frame_in_cnt++;

	return 0;
}

static int frame_lock_check_base_fps(struct vframe_s *vf)
{
	int fps = 0;

	if (diff(vf->vf_vrr_param.vin_base_fps, 288) <= 1)
		fps = 288;
	else if (diff(vf->vf_vrr_param.vin_base_fps, 330) <= 1)
		fps = 330;
	else if (diff(vf->vf_vrr_param.vin_base_fps, 340) <= 1)
		fps = 340;
	else if (diff(vf->vf_vrr_param.vin_base_fps, 360) <= 1)
		fps = 360;
	else
		fps = vf->vf_vrr_param.vin_base_fps;

	return fps;
}

static int frame_lock_check_out_fps(struct vinfo_s *vinfo)
{
	int fps = 0;
	unsigned int out_fps = 0;

	out_fps = vinfo->sync_duration_num / vinfo->sync_duration_den;

	if (diff(out_fps, 50) <= 1)
		fps = 50;
	else if (diff(out_fps, 60) <= 1)
		fps = 60;
	else if (diff(out_fps, 100) <= 1)
		fps = 100;
	else if (diff(out_fps, 120) <= 1)
		fps = 120;
	else if (diff(out_fps, 144) <= 1)
		fps = 144;
	else if (diff(out_fps, 165) <= 1)
		fps = 165;
	else if (diff(out_fps, 170) <= 1)
		fps = 170;
	else if (diff(out_fps, 180) <= 1)
		fps = 180;
	else if (diff(out_fps, 200) <= 1)
		fps = 200;
	else if (diff(out_fps, 240) <= 1)
		fps = 240;
	else if (diff(out_fps, 288) <= 1)
		fps = 288;
	else if (diff(out_fps, 330) <= 1)
		fps = 330;
	else if (diff(out_fps, 340) <= 1)
		fps = 340;
	else if (diff(out_fps, 360) <= 1)
		fps = 360;
	else
		fps = out_fps;

	return fps;
}

bool frame_check_in_diff(unsigned int fps)
{
	bool ret = false;

	if ((fps == 50 && vout_base == 60) ||
		(fps == 100 && vout_base == 120))
		ret = true;

	return ret;
}

int frame_lock_frame_rate_check(struct vframe_s *vf, struct vinfo_s *vinfo)
{
	bool ret = false;

	if (!vinfo || !vf)
		return ret;

	if (frame_lock_check_freerun_mode(vinfo)) {
		ret = true;
		frame_sts.vrr_frame_outof_range_cnt = 0;

		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s freerun mode fps_cur:%d  fr_adj_type:%d\n",
				__func__, frame_sts.vrr_frame_cur,
				vinfo->fr_adj_type);

		return ret;
	}

	if (vf->duration >= 1585 && vf->duration <= 1595 &&
		vf->compWidth == 800 && vf->compHeight == 600) {
		ret = false;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s 800x600 60.3hz no vrr! duration:%d\n",
				__func__, vf->duration);
		return ret;
	}

	if (vf->duration == 1899 && vf->compWidth == 1360 && vf->compHeight == 768) {
		ret = false;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("1360 50.5hz no vrr! duration:%d\n",
				vf->duration);
		return ret;
	}

	if (vf->vf_vrr_param.vrr_signal) {
		base_fps = frame_lock_check_base_fps(vf);
		if (base_fps != vout_base && !frame_check_in_diff(base_fps)) {
			ret = false;
			frame_sts.vrr_lfc_mode = false;
			hdr_low_latency = 0;
		} else {
			if (frame_sts.vrr_frame_cur >= frame_sts.vrr_frame_out_fps_min &&
				frame_sts.vrr_frame_cur <= frame_sts.vrr_frame_out_fps_max) {
				if (frame_sts.vrr_frame_outof_range_cnt == vrr_outof_rge_cnt)
					ret = false;
				else
					ret = true;
				frame_sts.vrr_frame_outof_range_cnt = 0;
			} else {
				if (frame_sts.vrr_frame_outof_range_cnt < vrr_outof_rge_cnt) {
					frame_sts.vrr_frame_outof_range_cnt++;
					ret = true;
				} else {
					ret = false;
				}
			}
			frame_sts.vrr_lfc_mode = false;
			hdr_low_latency = 0;
		}
		if (frame_lock_debug & VRR_POLICY_DEBUG_RANGE_FLAG)
			framelock_pr_info("%s in base:%d out base:%d fps:%d min:%d max:%d lfc:%d hdr:%d\n",
				__func__, vf->vf_vrr_param.vin_base_fps, vout_base,
				frame_sts.vrr_frame_cur, frame_sts.vrr_frame_out_fps_min,
				frame_sts.vrr_frame_out_fps_max, frame_sts.vrr_lfc_mode,
				hdr_low_latency);
	} else {
		if ((vf->signal_type == VRR_LATENCY_SIGNAL || vf->signal_type == VRR_HDR_SIGNAL) &&
			((frame_sts.vrr_frame_cur == 50 && vout_base == 100) ||
			(frame_sts.vrr_frame_cur == 60 && vout_base == 120)) &&
			(is_meson_t3x_cpu() || is_meson_t6x_cpu()) && vrrlock_double_support) {
			ret = true;
			frame_sts.vrr_frame_outof_range_cnt = 0;
			frame_sts.vrr_lfc_mode = false;
			hdr_low_latency = 1;
			if (frame_lock_debug & VRR_POLICY_DEBUG_RANGE_FLAG)
				framelock_pr_info("%s signal:%d in:%d out:%d type:%d lfc:%d hdr:%d\n",
					__func__, vf->signal_type, frame_sts.vrr_frame_cur,
					vinfo->std_duration, ret, frame_sts.vrr_lfc_mode,
					hdr_low_latency);
		} else if (frame_lock_lfc_mode_check() &&
			frame_lock_lfc_rate_check(vf, vinfo)) {
			frame_sts.vrr_frame_outof_range_cnt = 0;
			hdr_low_latency = 0;
			if (lfc_support) {
				frame_sts.vrr_lfc_mode = true;
				ret =  true;
			} else {
				frame_sts.vrr_lfc_mode = false;
				ret =  false;
			}
			if (frame_lock_debug & VRR_POLICY_DEBUG_RANGE_FLAG)
				framelock_pr_info("frame_rate_check lfc mode:%d rate:%d sup:%d md:%d\n",
					frame_lock_lfc_mode_check(),
					frame_lock_lfc_rate_check(vf, vinfo), lfc_support,
					frame_sts.vrr_lfc_mode);
		} else {
			if (frame_sts.vrr_frame_cur != vout_base &&
				!frame_check_in_diff(frame_sts.vrr_frame_cur)) {
				ret = false;
				frame_sts.vrr_frame_outof_range_cnt = 0;
			} else if (frame_sts.vrr_frame_cur >= frame_sts.vrr_frame_out_fps_min &&
				frame_sts.vrr_frame_cur <= frame_sts.vrr_frame_out_fps_max) {
				if (frame_sts.vrr_frame_outof_range_cnt == vrr_outof_rge_cnt)
					ret = false;
				else
					ret = true;
				frame_sts.vrr_frame_outof_range_cnt = 0;
			} else {
				if (frame_sts.vrr_frame_outof_range_cnt < vrr_outof_rge_cnt) {
					frame_sts.vrr_frame_outof_range_cnt++;
					ret = true;
				} else {
					ret = false;
				}
			}
			hdr_low_latency = 0;
			frame_sts.vrr_lfc_mode = false;
			if (frame_lock_debug & VRR_POLICY_DEBUG_RANGE_FLAG)
				framelock_pr_info("frame_rate_check fps:%d out:%d rate:%d min:%d max:%d ranc:%d outc:%d hdr:%d\n",
					frame_sts.vrr_frame_cur, vout_base,
					frame_lock_lfc_rate_check(vf, vinfo),
					frame_sts.vrr_frame_out_fps_min,
					frame_sts.vrr_frame_out_fps_max,
					frame_sts.vrr_frame_outof_range_cnt, vrr_outof_rge_cnt,
					hdr_low_latency);
		}
	}

	return ret;
}

static unsigned int frame_lock_check_input_hz(struct vframe_s *vf)
{
	unsigned int ret_hz = 0;
	unsigned int duration = 0;
	unsigned int fr = 0;

	if (!vf) {
		frame_sts.vrr_frame_in_frame_cnt++;
		return ret_hz;
	}

	if (vf->vf_vrr_param.qms_en) {
		ret_hz = vf->vf_vrr_param.qms_in_fps;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s qms signal %dhz\n", __func__, ret_hz);
	}

	duration = vf->duration;
	frame_sts.vrr_frame_in_frame_cnt = 0;

	if (vf->source_type != VFRAME_SOURCE_TYPE_CVBS &&
	    vf->source_type != VFRAME_SOURCE_TYPE_HDMI)
		ret_hz = 0;
	else if (vf->source_type == VFRAME_SOURCE_TYPE_HDMI &&
		 (vrrlock_support & VRRLOCK_SUP_MODE)) {
		if (duration != 0)
			ret_hz = (96000 + duration / 2) / duration;
	} else if (vf->source_type == VFRAME_SOURCE_TYPE_CVBS &&
	   (vrrlock_support & VRRLOCK_SUPPORT_CVBS)) {
		ret_hz = 0;
	}

	if (duration == 0)
		return ret_hz;

	if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG) {
		fr = frame_lock_show_vout_framerate();
		framelock_pr_info("in_fps: %d.%3d out_fps: %d.%3d duration: %d  no_vf_limit: %d\n",
		(96000 / duration), ((96000 * 100) / duration) % 100,
		(fr / 1000), (fr % 1000), duration, vrr_dis_cnt_no_vf_limit);
	}

	return ret_hz;
}

static void frame_lock_vrr_ctrl(bool en, struct vrr_notifier_data_s *data)
{
	if (en)
		aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_VRR_ON_MODE, data);
	else
		aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_VRR_OFF_MODE, data);
}

void frame_lock_disable_vrr(bool en)
{
	struct vrr_notifier_data_s vdata;

	vdata.line_dly = 500;

	if (frame_sts.vrr_lfc_mode) {
		aml_vrr_atomic_notifier_call_chain(VRR_EVENT_LFC_OFF, &vdata);
		if (frame_lock_debug & VRR_POLICY_LOCK_STATUS_DEBUG_FLAG)
			framelock_pr_info("%s lfc:%d\n", __func__, frame_sts.vrr_lfc_mode);
		frame_sts.vrr_lfc_mode = false;
	}

	aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_VRR_OFF_MODE, &vdata);
	vlock_set_sts_by_frame_lock(true);
}
#endif

void vrr_check_dec(unsigned int state)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vrr_dec_state != state)
		frame_sts.vrr_check_signal = state;

	if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
		framelock_pr_info("vrr_check_dec state:%d->%d vrr:%d chk_sig:%d\n",
			vrr_dec_state, state, aml_vrr_state(),
			frame_sts.vrr_check_signal);

	vrr_dec_state = state;
#endif
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
u16 frame_lock_check_lock_type(struct vpp_frame_par_s *cur_video_sts, struct vframe_s *vf)
{
	int ret = FRAMELOCK_VLOCK;
	struct vinfo_s *vinfo = NULL;

	vinfo = get_current_vinfo();
	if (!vinfo)
		return FRAMELOCK_VLOCK;

	if (frame_lock_chk_is_small_win(cur_video_sts, vinfo)) {
		vrr_skip_frame_cnt = 5;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("check_type small window, VRR disable!!!\n");
		return FRAMELOCK_VLOCK;
	}

	if (!frame_sts.vrr_check_signal && aml_vrr_state() &&
		vrr_enable_cnt >= 2) {
		vrr_skip_frame_cnt = 5;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("check_type unstable, disable vrr!\n");
		return FRAMELOCK_VLOCK;
	}

	if (!vf) {
		vrr_skip_frame_cnt = 5;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("check_type vf is null\n");
		return FRAMELOCK_VLOCK;
	}

	frame_sts.vrr_frame_cur = frame_lock_check_input_hz(vf);

	if (aml_vrr_state() && vrr_enable_cnt < vrr_disable_cnt) {
		ret = FRAMELOCK_VRRLOCK;
#ifdef CONFIG_AMLOGIC_MEDIA_DPSS
	} else if ((vf->vf_vrr_param.game_frc || get_dpss_game_frc_locked()) &&
#else
	} else if ((vf->vf_vrr_param.game_frc) &&
#endif
		!vf->vf_vrr_param.vrr_signal) {
		ret = FRAMELOCK_GAMEFRC;
		vrr_skip_frame_cnt = 5;
		hdr_low_latency = 0;
	} else if (vinfo->fr_adj_type == VOUT_FR_ADJ_NONE ||
		vinfo->fr_adj_type == VOUT_FR_ADJ_HDMI) {
		ret = FRAMELOCK_VLOCK;
		vrr_skip_frame_cnt = 5;
		hdr_low_latency = 0;
	} else if (vf->vf_vrr_param.qms_en) {
		ret = FRAMELOCK_NOLOCK;
		vrr_skip_frame_cnt = 5;
		hdr_low_latency = 0;
	} else if (frame_sts.vrr_en) {
		if (frame_lock_frame_rate_check(vf, vinfo) &&
			frame_sts.vrr_frame_outof_range_cnt < vrr_outof_rge_cnt &&
			vrr_skip_frame_cnt == 0 && frame_sts.vrr_frame_cur != 0) {
			ret = FRAMELOCK_VRRLOCK;
		} else {
			if (vrr_skip_frame_cnt != 0)
				vrr_skip_frame_cnt--;
			else
				vrr_skip_frame_cnt = 5;
			ret = FRAMELOCK_VLOCK;
			hdr_low_latency = 0;
		}
	} else {
		ret = FRAMELOCK_VLOCK;
		vrr_skip_frame_cnt = 5;
		hdr_low_latency = 0;
	}
	frame_sts.vrr_frame_sts = ret;

	if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG) {
#if defined(CONFIG_AMLOGIC_MEDIA_DPSS)
		framelock_pr_info("check_type vrrst:%d g_frc:%d g_frc_l:%d qms:%d fr_adj:%d\n",
			aml_vrr_state(), vf->vf_vrr_param.game_frc,
			get_dpss_game_frc_locked(), vf->vf_vrr_param.qms_en,
			vinfo->fr_adj_type);
#endif
		framelock_pr_info("check_types en:%d ranc:%d outc:%d ret:%d skip:%d\n",
			frame_sts.vrr_en, frame_sts.vrr_frame_outof_range_cnt,
			vrr_outof_rge_cnt, ret, vrr_skip_frame_cnt);
	}

	return ret;
}

unsigned int vrr_low_latency(unsigned int time, int flag)
{
	unsigned int low_latency = 0;
	struct vrr_notifier_data_s vdata;
	struct vinfo_s *vinfo = NULL;

	vinfo = get_current_vinfo();
	memset(&vdata, 0, sizeof(struct vrr_notifier_data_s));

	if (!vinfo)
		return 0;

	if (frame_sts.vrr_lfc_mode) {
		if (flag >= 10)
			low_latency = (vdata.line_dly / vinfo->vtotal) * time + time;
		else
			low_latency = (vdata.line_dly / vinfo->vtotal) * time + time * 2;
	} else {
		if (flag >= 10)
			low_latency = (vdata.line_dly / vinfo->vtotal) * time;
		else
			low_latency = (vdata.line_dly / vinfo->vtotal) * time + time;
	}

	if (frame_lock_debug & VRR_POLICY_VARIANCE_FLAG)
		framelock_pr_info("%s vrr_latency:%d lfc:%d line:%d vtotal:%d\n",
			__func__, low_latency, frame_sts.vrr_lfc_mode,
			vdata.line_dly, vinfo->vtotal);

	return low_latency;
}

unsigned int game_mode_low_latency(void)
{
	unsigned int low_latency = 0;
	unsigned int out_time = 0;
	struct vinfo_s *vinfo = NULL;

	vinfo = get_current_vinfo();
	if (!vinfo)
		return 0;

	out_time = 1000000 / (vinfo->sync_duration_num / vinfo->sync_duration_den);

	if ((vlock_get_phlock_flag() && vlock_get_vlock_flag()) ||
		frame_lock_vrr_lock_status())
		lock_flag++;
	else
		lock_flag = 0;

	if (frame_sts.vrr_frame_lock_type == FRAMELOCK_VRRLOCK)
		low_latency = vrr_low_latency(out_time, lock_flag);
	else if (frame_sts.vrr_frame_lock_type == FRAMELOCK_VLOCK)
		low_latency = vlock_low_latency(out_time, lock_flag);

	if (frame_lock_debug & VRR_POLICY_VARIANCE_FLAG)
		framelock_pr_info("%s low_latency:%d flag:%d out_time:%d\n",
			__func__, low_latency, lock_flag, out_time);

	return low_latency;
}

void vrr_check_phase_error(struct vframe_s *vf)
{
	unsigned int fr = frame_lock_show_vout_framerate();

	if (!vf) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("check_phase vf is null, vrr:%d\n",
				aml_vrr_state());
		return;
	}

	if ((vf->vf_vrr_param.vin_base_fps == 60 && vout_base == 60 &&
		fr >= 60200) || (vf->vf_vrr_param.vin_base_fps == 120 &&
		vout_base == 120 && fr >= 120400)) {
		vrr_skip_frame_cnt = 5;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("check_phase base:%d out:%d fr:%d skip:%d\n",
				vf->vf_vrr_param.vin_base_fps, vout_base,
				fr, vrr_skip_frame_cnt);
	}

	if ((fr <= 47900 && frame_sts.vrr_frame_out_fps_min == 48) ||
		(fr <= 39900 && frame_sts.vrr_frame_out_fps_min == 40))
		vrr_phase_cnt++;
	else
		vrr_phase_cnt = 0;
}

bool frame_check_diplays_mode(struct vinfo_s *vinfo)
{
	bool ret = false;

	if (!vinfo)
		return ret;

	if (vinfo->width == 3840 && vinfo->height == 1080)
		ret = true;
	else
		ret = false;

	return ret;
}

void vrrlock_process(struct vframe_s *vf,
		   struct vpp_frame_par_s *cur_video_sts, u16 line)
{
	u32 cur_frame_rate = frame_sts.vrr_frame_cur;
	struct vrr_notifier_data_s vdata;
	struct vinfo_s *vinfo = NULL;
	int state = 0;

	memset(&vdata, 0, sizeof(struct vrr_notifier_data_s));
	memset(&freesync_vsif_data, 0, sizeof(struct freesync_vsif_s));
	memcpy(&freesync_vsif_data, vf->spd.addr, vf->spd.size * sizeof(u8));

	vinfo = get_current_vinfo();
	if (!vinfo)
		return;

	if (hdr_low_latency) {
		if (frame_sts.vrr_frame_cur == 50)
			vdata.line_dly = vrr_line_hdr_50hz;
		else if (frame_sts.vrr_frame_cur == 60)
			vdata.line_dly = vrr_line_hdr_60hz;
	} else if (vf->signal_type == VRR_LATENCY_SIGNAL &&
		vf->vf_vrr_param.vin_base_fps == 144) {
		vdata.line_dly = vrr_delay_line + 50;
	} else if ((frame_sts.vrr_frame_cur == 50 && !vf->vf_vrr_param.vrr_signal) ||
		vf->vf_vrr_param.vin_base_fps == 50) {
		if (vf->compWidth == 1280 && vf->compHeight == 720)
			vdata.line_dly = vrr_delay_line_50hz + 50;
		else
			vdata.line_dly = vrr_delay_line_50hz;
	} else if ((frame_sts.vrr_frame_cur == 100 && !vf->vf_vrr_param.vrr_signal) ||
		vf->vf_vrr_param.vin_base_fps == 100) {
		vdata.line_dly = vrr_delay_line_50hz;
		if (frame_lock_debug & VRR_POLICY_LOCK_STATUS_DEBUG_FLAG)
			framelock_pr_info("%s 50/100hz vdata.line_dly:%d\n",
				__func__, vdata.line_dly);
	} else if (frame_check_diplays_mode(vinfo) && ((frame_sts.vrr_frame_cur >= 288 &&
		!vf->vf_vrr_param.vrr_signal) || vf->vf_vrr_param.vin_base_fps >= 288)) {
		vdata.line_dly = vrr_delay_line + 100;
	} else if (!frame_check_diplays_mode(vinfo) && ((frame_sts.vrr_frame_cur >= 165 &&
		!vf->vf_vrr_param.vrr_signal) || vf->vf_vrr_param.vin_base_fps >= 165)) {
		vdata.line_dly = vrr_delay_line + 100;
	} else if ((frame_sts.vrr_frame_cur == 144 && !vf->vf_vrr_param.vrr_signal) ||
		vf->vf_vrr_param.vin_base_fps == 144) {
		if (vf->compWidth == 3840 && vf->compHeight == 2160)
			vdata.line_dly = vrr_delay_line;
		else
			vdata.line_dly = vrr_delay_line + 50;
	} else {
		if (vf->compWidth == 2560 && vf->compHeight == 1440 &&
			((frame_sts.vrr_frame_cur == 60 || frame_sts.vrr_frame_cur == 120) &&
			!vf->vf_vrr_param.vrr_signal)) {
			vdata.line_dly = vrr_delay_line + line + 50;
		} else if (vf->compWidth == 1280 && vf->compHeight == 768 &&
			((frame_sts.vrr_frame_cur == 60 && !vf->vf_vrr_param.vrr_signal) ||
			vf->vf_vrr_param.vin_base_fps == 60)) {
			vdata.line_dly = vrr_delay_line + line + 50;
		} else if (vf->compWidth * 9 == vf->compHeight * 16) {
			if (vf->compWidth == 1280 && vf->compHeight == 720)
				vdata.line_dly = vrr_delay_line + line + 50;
			else
				vdata.line_dly = vrr_delay_line + line;
		} else if (vinfo->height == 2160) {
			vdata.line_dly =
			(vf->compHeight < vinfo->height &&
			vf->compHeight >= 1080 && line <= 1080) ?
			(vinfo->height - vf->compHeight - line) + vrr_delay_line :
			vrr_delay_line;
		} else if (vinfo->height == 1080) {
			vdata.line_dly =
				vf->compHeight > vinfo->height ?
					(vf->compHeight - vinfo->height) : vrr_delay_line;
		} else {
			vdata.line_dly = vrr_delay_line;
		}
	}

	vdata.vrr_enable_cnt = vrr_enable_cnt;

	if (frame_sts.vrr_en && frame_sts.vrr_check_signal) {
		frame_lock_calc_lcnt_variance_val(vf);

		if (frame_sts.vrr_switch_off) {
			aml_vrr_atomic_notifier_call_chain(VRR_EVENT_GET_STATE, &state);
			if (state == 0) {
				frame_sts.vrr_switch_off = 0;
				complete(&vrr_off_done);
			}
		}
		if (vrr_display_mode_chg_cmd == VOUT_EVENT_MODE_CHANGE_PRE) {
			vrr_display_mode_chg_cmd = 0;
			frame_sts.vrr_switch_off = 1;
			frame_lock_vrr_ctrl(false, &vdata);
		} else if (vrr_display_mode_chg_cmd == VOUT_EVENT_MODE_CHANGE) {
			if (vrr_mode_chg_skip_cnt > 0) {
				vrr_mode_chg_skip_cnt--;
			} else {
				vrr_display_mode_chg_cmd = 0;
				frame_lock_vrr_ctrl(true, &vdata);
			}
		} else if (vrr_display_mode_chg_cmd == 0) {
			if (frame_sts.vrr_frame_sts != frame_sts.vrr_frame_pre_sts ||
				vdata.line_dly != vrr_delay_line_pre ||
				(!frame_sts.vrr_lfc_mode && lfc_mode_pre == 1) ||
				!aml_vrr_state() || vrr_enable_cnt == 2) {
				if (frame_sts.vrr_frame_sts == FRAMELOCK_VRRLOCK) {
					vlock_set_sts_by_frame_lock(false);
					frame_lock_vrr_ctrl(true, &vdata);
				} else {
					frame_lock_vrr_ctrl(false, &vdata);
					vlock_set_sts_by_frame_lock(true);
				}
			}
		}
	}

	if (frame_sts.vrr_lfc_mode && frame_sts.vrr_check_signal) {
		vdata.vrr_policy = 0;

		if (frame_sts.vrr_frame_sts != frame_sts.vrr_frame_pre_sts ||
			vrr_signal_pre != vf->vf_vrr_param.vrr_signal ||
			qms_input_pre != frame_sts.vrr_frame_cur) {
			if (frame_sts.vrr_frame_sts == FRAMELOCK_VRRLOCK) {
				vlock_set_sts_by_frame_lock(false);

				aml_vrr_atomic_notifier_call_chain(VRR_EVENT_LFC_ON,
					&cur_frame_rate);

				aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_VRR_ON_MODE,
					&vdata);
			} else {
				aml_vrr_atomic_notifier_call_chain(VRR_EVENT_LFC_OFF,
					&cur_frame_rate);

				aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_VRR_OFF_MODE,
					&vdata);

				vlock_set_sts_by_frame_lock(true);
			}
		}
	}

	if (frame_lock_debug & VRR_POLICY_LOCK_STATUS_DEBUG_FLAG) {
		framelock_pr_info("vrr_frame_sts:%d vrr_frame_pre_sts:%d vlock_en:%d lfc:%d",
			frame_sts.vrr_frame_sts,
			frame_sts.vrr_frame_pre_sts,
			vlock_en,
			frame_sts.vrr_lfc_mode);
		framelock_pr_info("pol_pre:%d pol:%d cHei:%d hei:%d l_d:%d l_d_pre:%d l:%d",
			frame_sts.vrr_policy_pre,
			frame_sts.vrr_policy,
			vf->compHeight,
			vinfo->height,
			vdata.line_dly,
			vrr_delay_line_pre,
			line);
		framelock_pr_info("spd_max:%d spd_min:%d line:%d check_signal:%d\n",
			freesync_vsif_data.freesync_max_fps,
			freesync_vsif_data.freesync_min_fps, line,
			frame_sts.vrr_check_signal);
	}

	vrr_delay_line_pre = vdata.line_dly;
	qms_input_pre = frame_sts.vrr_frame_cur;
	lfc_mode_pre = frame_sts.vrr_lfc_mode;
	vrr_signal_pre = vf->vf_vrr_param.vrr_signal;
}

#endif

/*
 * Summary:
 *
 * Parameters:
 *
 * Returns:
 *
 * Remarks:
 *
 */

void frame_lock_process(struct vframe_s *vf,
		   struct vpp_frame_par_s *cur_video_sts, u16 line)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	struct vinfo_s *vinfo = NULL;
	unsigned int index = 0;

	vinfo = get_current_vinfo();
	if (!vinfo)
		return;

	index = (vinfo->viu_mux >> 4) & 0xf;
	vout_base = frame_lock_check_out_fps(vinfo);

	if (probe_ok == 0) {
		return;
	}

	if (!frame_lock_en) {
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG) {
			framelock_pr_info("%s frame_lock_en:%d\n",
				__func__, frame_lock_en);
		}
		return;
	}

	vrr_check_phase_error(vf);

	if (aml_vrr_state())
		vrr_enable_cnt++;
	else
		vrr_enable_cnt = 0;

	frame_sts.vrr_frame_lock_type =
		frame_lock_check_lock_type(cur_video_sts, vf);

	if (frame_lock_debug & VRR_POLICY_LOCK_STATUS_DEBUG_FLAG)
		framelock_pr_info("%s lock_type:%d vrr_skip_frame_cnt:%d vrr_enable:%d de_vs:%d\n",
			__func__, frame_sts.vrr_frame_lock_type, vrr_skip_frame_cnt,
			vrr_enable_cnt, check_delay_vsync);

	switch (frame_sts.vrr_frame_lock_type) {
	case FRAMELOCK_VRRLOCK:
#ifdef CONFIG_AMLOGIC_LCD
		if (frame_sts.vrr_frame_pre_sts == FRAMELOCK_NOLOCK)
			lcd_sw_vrr_enable(index, 0);
#endif
		vrrlock_process(vf, cur_video_sts, line);
		break;
	case FRAMELOCK_VLOCK:
		if (aml_vrr_state() && ((vrr_enable_cnt >= vrr_disable_cnt &&
			frame_sts.vrr_check_signal) || !frame_sts.vrr_check_signal))
			frame_lock_disable_vrr(false);
#ifdef CONFIG_AMLOGIC_LCD
		if (frame_sts.vrr_frame_pre_sts == FRAMELOCK_NOLOCK)
			lcd_sw_vrr_enable(index, 0);
#endif
		vlock_process(vf, cur_video_sts);
		break;
	case FRAMELOCK_NOLOCK:
		if (frame_sts.vrr_frame_pre_sts != frame_sts.vrr_frame_lock_type) {
#ifdef CONFIG_AMLOGIC_LCD
			lcd_sw_vrr_enable(index, 1);
#endif
			vlock_set_sts_by_frame_lock(false);
		}
		if (aml_vrr_state() && ((vrr_enable_cnt >= vrr_disable_cnt &&
			frame_sts.vrr_check_signal) || !frame_sts.vrr_check_signal))
			frame_lock_disable_vrr(false);
		break;
	case FRAMELOCK_GAMEFRC:
		if (frame_sts.vrr_frame_pre_sts != frame_sts.vrr_frame_lock_type) {
			if (frame_sts.vrr_frame_pre_sts == FRAMELOCK_NOLOCK)
#ifdef CONFIG_AMLOGIC_LCD
				lcd_sw_vrr_enable(index, 0);
#endif
			vlock_set_disable();
		}
		if (aml_vrr_state() && ((vrr_enable_cnt >= vrr_disable_cnt &&
			frame_sts.vrr_check_signal) || !frame_sts.vrr_check_signal))
			frame_lock_disable_vrr(false);
		break;
	default:
		break;
	}

	frame_lock_parse_spd_data(vf);
	game_mode_low_latency();

	frame_sts.vrr_frame_pre_sts = frame_sts.vrr_frame_lock_type;
	frame_sts.vrr_policy_pre = frame_sts.vrr_policy;
#endif
}

/* vrr/freesync signel and game mode vrr instead vlock low latency */
/* get frame lock type, vrr or vlock */
bool frame_lock_type_vrr_lock(void)
{
	bool ret = false;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (frame_sts.vrr_frame_lock_type == FRAMELOCK_VRRLOCK)
		ret = true;
	else if (frame_sts.vrr_frame_lock_type == FRAMELOCK_VLOCK)
		ret = false;
#endif

	return ret;
}

/* check min value of vrr frame rate range */
unsigned int vrr_check_frame_rate_min_hz(void)
{
	unsigned int vrr_min = 0;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	struct aml_vrr_drv_s *vdrv = NULL;
#ifdef CONFIG_AMLOGIC_MEDIA_VRR
	vdrv = aml_vrr_drv_active_sel();
#endif
	if (!vdrv || !vdrv->vrr_dev) {
		vrr_min = 48;
		if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG)
			framelock_pr_info("%s: vdrv or vrr_dev is null!\n",
					  __func__);
		return vrr_min;
	}

	if (frame_sts.vrr_support) {
		vrr_min = vdrv->vrr_dev->vfreq_min + 5;
		if (vrr_min != 40)
			vrr_min = 48;
	} else {
		vrr_min = 48;
	}

	if (frame_lock_debug & VRR_POLICY_DEBUG_FLAG) {
		framelock_pr_info("%s: vrr support:%d vrr_min:%d vfreq_min:%d\n",
			__func__,
			frame_sts.vrr_support,
			vrr_min, vdrv->vrr_dev->vfreq_min + 5);
	}
#endif

	return vrr_min;
}

unsigned int vrr_instead_vlock(void)
{
	unsigned int ret = 0;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	ret = vrr_priority;
#endif

	return ret;
}
EXPORT_SYMBOL(vrr_instead_vlock);

bool vrr_small_window(void)
{
	bool ret = false;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	ret = frame_sts.vrr_small_window;
#endif

	return ret;
}

bool vrr_hdr_latency(void)
{
	bool ret = false;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	ret = hdr_low_latency;
#endif

	return ret;
}

bool vrr_check_input_to_out(struct vframe_s *vf)
{
	bool ret = false;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	unsigned int out = 0;
	struct vinfo_s *vinfo = NULL;

	vinfo = get_current_vinfo();
	if (!vinfo || !vf)
		return ret;

	out = vinfo->sync_duration_num / vinfo->sync_duration_den;
	if (!check_delay_vsync && aml_vrr_state()) {
		ret = true;
	} else {
		if (vf->vf_vrr_param.vrr_signal) {
			if ((vf->vf_vrr_param.vin_base_fps == 50 && out == 100) ||
				(vf->vf_vrr_param.vin_base_fps == 60 && out == 120))
				ret = true;
			else
				ret = false;
		} else {
			if ((frame_sts.vrr_frame_cur == 50 && out == 100) ||
				(frame_sts.vrr_frame_cur == 60 && out == 120))
				ret = true;
			else
				ret = false;
		}
	}

	if (frame_lock_debug & VRR_POLICY_DEBUG_RANGE_FLAG)
		framelock_pr_info("%s vrr:%d in:%d out:%d fps:%d ret:%d\n",
			__func__, vf->vf_vrr_param.vrr_signal,
			vf->vf_vrr_param.vin_base_fps, out,
			frame_sts.vrr_frame_cur, ret);
#endif
	return ret;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
ssize_t frame_lock_debug_store(const struct class *cla,
			  const struct class_attribute *attr,
		const char *buf, size_t count)
{
	char *buf_orig, *parm[8] = {NULL};
	long val = 1;

	if (!buf)
		return count;

	buf_orig = kstrdup(buf, GFP_KERNEL);
	frame_lock_parse_param(buf_orig, (char **)&parm);

	if (!strncmp(parm[0], "fl_en", 5)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		frame_lock_en = val;
		pr_info("\n frame_lock_en = %d\n", frame_lock_en);
	} else if (!strncmp(parm[0], "cinemavrr", 9)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		frame_sts.vrr_cinema_flg = val;
		pr_info("\n vrr_cinema_flg = %d\n", frame_sts.vrr_cinema_flg);
	}  else if (!strncmp(parm[0], "m_const", 7)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		frame_sts.vrr_m_const_flg = val;
		pr_info("\n vrr_m_const_flg = %d\n", frame_sts.vrr_m_const_flg);
	} else if (!strncmp(parm[0], "delay_line", 10)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		vrr_delay_line = val;
		frame_sts.vrr_frame_lock_type = FRAMELOCK_INVALID;
		pr_info("\n vrr_delay_line = %d\n", vrr_delay_line);
	} else if (!strncmp(parm[0], "line_delay", 10)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		vrr_delay_line_50hz = val;
		frame_sts.vrr_frame_lock_type = FRAMELOCK_INVALID;
		pr_info("\n vrr_delay_line_50hz = %d\n", vrr_delay_line_50hz);
	} else if (!strncmp(parm[0], "frame_lock_debug", 16)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		frame_lock_debug = val;
		pr_info("\n frame_lock_debug = %d\n", frame_lock_debug);
	} else if (!strncmp(parm[0], "freesync_ld_ctrl", 16)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		freesync_ld_ctrl = val;
		frame_lock_local_dimming_ctrl(freesync_ld_ctrl);
		pr_info("\n freesync_ld_ctrl = %d\n", freesync_ld_ctrl);
	} else if (!strncmp(parm[0], "lfc_support", 11)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		lfc_support = val;
		pr_info("\n lfc_support = %d\n", lfc_support);
	} else if (!strncmp(parm[0], "vrrlock_double_support", 22)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		vrrlock_double_support = val;
		pr_info("\n vrrlock_double_support = %d\n", vrrlock_double_support);
	} else if (!strncmp(parm[0], "out_cnt", 7)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		vrr_outof_rge_cnt = val;
		pr_info("\n vrr_outof_rge_cnt = %d\n", vrr_outof_rge_cnt);
	} else if (!strncmp(parm[0], "delay_vs", 8)) {
		if (kstrtol(parm[1], 10, &val) < 0)
			return -EINVAL;
		check_delay_vsync = val;
		pr_info("\n check_delay_vsync = %d\n", check_delay_vsync);
	} else {
		pr_info("\n frame lock debug cmd invalid\n");
	}

	return count;
}

ssize_t frame_lock_debug_show(const struct class *cla,
			 const struct class_attribute *attr, char *buf)
{
	ssize_t len = 0;

	frame_sts.vrr_frame_in_fps_max = frame_sts.vrr_frame_out_fps_max;
	pr_info("frame_lock_version = %s", FRAME_LOCK_POLICY_VERSION);
	pr_info("frame_lock_en = %d", frame_lock_en);
	pr_info("vrr_support = %d", frame_sts.vrr_support);
	pr_info("vrrlock_double_support = %d", vrrlock_double_support);
	pr_info("vrr_en = %d", frame_sts.vrr_en);
	pr_info("vrr_frame_in_fps_min = %d", frame_sts.vrr_frame_in_fps_min);
	pr_info("vrr_frame_in_fps_max = %d", frame_sts.vrr_frame_in_fps_max);
	pr_info("vrr_frame_out_fps_min = %d", frame_sts.vrr_frame_out_fps_min);
	pr_info("vrr_frame_out_fps_maxs = %d", frame_sts.vrr_frame_out_fps_max);
	pr_info("vrr_cinema_flg = %d", frame_sts.vrr_cinema_flg);
	pr_info("vrr_m_const_flg = %d", frame_sts.vrr_m_const_flg);
	pr_info("vrr_lfc_mode = %d", frame_sts.vrr_lfc_mode);
	pr_info("vrr_frame_sts = %d", frame_sts.vrr_frame_sts);
	pr_info("vrr_frame_lock_type = %d", frame_sts.vrr_frame_lock_type);
	pr_info("vrr_frame_cur = %d", frame_sts.vrr_frame_cur);
	pr_info("\n");

	return len;
}
#endif
