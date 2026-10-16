// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/string.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/err.h>
#include <linux/mutex.h>
#include <linux/ctype.h>
#include <linux/sched.h>
#include <linux/slab.h>

#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
#include "../common/rdma/rdma.h"
#endif
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/amlogic/media/video_sink/vpp.h>
#include <linux/amlogic/media/video_sink/video.h>
#include <linux/amlogic/media/dpss/dpss_frc.h>
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#else
#include <linux/amlogic/media/amdolbyvision/dolby_vision_ext.h>
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
#include <linux/amlogic/media/di/di.h>
#include <linux/amlogic/media/di/di_interface.h>
#endif
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM
#include <linux/amlogic/media/amvecm/amvecm.h>
#endif
#endif
#ifdef CONFIG_AMLOGIC_VPU
#include <linux/amlogic/media/vpu/vpu.h>
#endif
#include "video_receiver.h"

/* #define ENABLE_DV */
#ifdef CONFIG_AMLOGIC_ZAPPER_CUT
atomic_t video_inirq_flag_vpp[2] = {ATOMIC_INIT(0), ATOMIC_INIT(0)};
atomic_t video_unreg_flag_vpp[2] = {ATOMIC_INIT(0), ATOMIC_INIT(0)};
#endif
/*********************************************************
 * vframe APIs
 *********************************************************/
static inline bool is_frc_vf(struct vframe_s *vf, struct video_recv_s *ins)
{
	if (!vf || !ins || !ins->active)
		return false;

	return (vf == ins->frc_vf_used ? true : false);
}

static inline struct vframe_s *check_frc_vf(struct video_recv_s *ins)
{
	struct vframe_s *vf = NULL;

	if (!ins || !ins->active)
		return NULL;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (glayer_info[0].display_path_id == ins->path_id && is_frc_link_on(&vd_layer[0])) {
		vf = get_vfm_from_frc();
		if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL) {
			if (vf)
				pr_info("get_vfm_from_frc w:%d h:%d vf:%p\n",
					vf->compWidth, vf->compHeight, vf);
			else
				pr_info("get_vfm_from_frc NULL\n");
		}
	}
#endif
	return vf;
}

static inline struct vframe_s *common_vf_peek(struct video_recv_s *ins)
{
	struct vframe_s *vf = NULL;

	if (!ins || !ins->recv_name || !ins->active)
		return NULL;

	/* if frc_vf has already been used, return NULL */
	if (ins->frc_vf_used)
		return NULL;

	vf = vf_peek(ins->recv_name);
	if (vf && vf->disp_pts && vf->disp_pts_us64) {
		vf->pts = vf->disp_pts;
		vf->pts_us64 = vf->disp_pts_us64;
		vf->disp_pts = 0;
		vf->disp_pts_us64 = 0;
	}

	if (glayer_info[0].display_path_id == ins->path_id) {
		if (vf) {
			/* skip FRC frame fetching if the latest frame has no link flag */
			if (!IS_FRC_LINK(vf->type_ext))
				ins->frc_vf_skip = true;
		} else {
			ins->vc_vf_skip = true;
		}
	}

	if (!vf && !ins->frc_vf_skip)
		vf = check_frc_vf(ins);

	return vf;
}

static inline struct vframe_s *common_vf_get(struct video_recv_s *ins)
{
	struct vframe_s *vf = NULL;

	if (!ins || !ins->recv_name || !ins->active)
		return NULL;

	if (!ins->vc_vf_skip)
		vf = vf_get(ins->recv_name);

	if (vf && debug_flag & DEBUG_FLAG_VPP_GET_BUFFER_TIME)
		pr_info("vpp_get buf_idx:%d vpp_cur_time:%lld\n",
		vf->index_disp, ktime_to_us(ktime_get()));

	if (vf) {
		if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
			pr_info("%s:recv_name=%s, vf=%p(%px), frame_index=%d, vf->type=0x%x, vf->type_ext=0x%x, vf->flag=0x%x,canvas adr:0x%lx, canvas0:%x, pnum:%d, afbc:0x%lx-0x%lx, zorder:%d\n",
				__func__, ins->recv_name,
				vf, vf, vf->frame_index, vf->type, vf->type_ext, vf->flag,
				vf->canvas0_config[0].phy_addr, vf->canvas0Addr, vf->plane_num,
				vf->compHeadAddr, vf->compBodyAddr, vf->zorder);
		vpp_trace_vframe("common_vf_get",
			(void *)vf, vf->type, vf->flag,
			ins->vpp_id, vsync_cnt[ins->vpp_id]);
		if (vf->type & VIDTYPE_V4L_EOS) {
			vf_put(vf, ins->recv_name);
			return NULL;
		}
		if (vf->disp_pts && vf->disp_pts_us64) {
			vf->pts = vf->disp_pts;
			vf->pts_us64 = vf->disp_pts_us64;
			vf->disp_pts = 0;
			vf->disp_pts_us64 = 0;
		}
		ins->notify_flag |= VIDEO_NOTIFY_PROVIDER_GET;
		if (!glayer_info[1].layer_support &&
			(vf->type & VIDTYPE_MVC))
			vf->type &= ~VIDTYPE_MVC;
		pre_process_for_3d(vf);
	}

	if (!vf && !ins->frc_vf_skip) {
		vf = check_frc_vf(ins);
		/* set this frc_vf as used */
		if (vf && vf != ins->frc_vf_used)
			ins->frc_vf_used = vf;
		else
			vf = NULL;
	}

	return vf;
}

#ifdef MORE_FUNCTION
static int common_vf_get_states(struct video_recv_s *ins,
				struct vframe_states *states)
{
	int ret = -1;
	unsigned long flags;

	if (!ins || !ins->recv_name || !ins->active || !states)
		return ret;

	spin_lock_irqsave(&ins->lock, flags);
	ret = vf_get_states_by_name(ins->recv_name, states);
	spin_unlock_irqrestore(&ins->lock, flags);
	return ret;
}
#endif

static inline void common_vf_put(struct video_recv_s *ins,
				 struct vframe_s *vf)
{
	struct vframe_provider_s *vfp = NULL;

	if (!ins || !ins->recv_name || vf == ins->frc_vf_used)
		return;

	check_present_fence_and_signal(vf);
	vfp = vf_get_provider(ins->recv_name);
	if (vfp && vf) {
		vpp_trace_vframe("common_vf_put",
			(void *)vf, vf->type, vf->flag,
			ins->vpp_id, vsync_cnt[ins->vpp_id]);
		vf_put(vf, ins->recv_name);
		if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
			pr_info("%s:recv_name=%s, vf=%p(%px), frame_index=%d, vf->type=0x%x, vf->flag=0x%x,canvas adr:0x%lx, canvas0:%x, pnum:%d, afbc:0x%lx-0x%lx\n",
				__func__, ins->recv_name,
				vf, vf, vf->frame_index, vf->type, vf->flag,
				vf->canvas0_config[0].phy_addr, vf->canvas0Addr, vf->plane_num,
				vf->compHeadAddr, vf->compBodyAddr);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#ifdef AMLOGIC_MEDIA_DPSS
		if ((glayer_info[0].display_path_id == ins->path_id || is_multi_dv_mode()) &&
		    is_amdv_enable() && !is_amdv_dpss_path())
#else
		if ((glayer_info[0].display_path_id == ins->path_id || is_multi_dv_mode()) &&
					is_amdv_enable())
#endif
			amdv_vf_put(vf);
#endif
		ins->notify_flag |= VIDEO_NOTIFY_PROVIDER_PUT;
	}
}

/* TODO: need add keep frame function */
static void common_vf_unreg_provider(struct video_recv_s *ins)
{
	ulong flags;
	bool layer1_used = false;
	bool layer2_used = false;
	bool layer3_used = false;
	int i;
	bool vpp1_used = false, vpp2_used = false;
	bool wait = false, force_wait = false;
	u64 cur_vsync_cnt = 0;
	u64 recv_vsync_cnt = 0;
	ulong start_jiffies, end_jiffies;

	if (!ins)
		return;

	if (ins->vpp_id == VPP1)
		vpp1_used = true;
	else if (ins->vpp_id == VPP2)
		vpp2_used = true;

	/* FIXME: remove the global variable */
	if (vpp1_used) {
		atomic_inc(&video_unreg_flag_vpp[0]);
		while (atomic_read(&video_inirq_flag_vpp[0]) > 0)
			schedule();
	} else if (vpp2_used) {
		atomic_inc(&video_unreg_flag_vpp[1]);
		while (atomic_read(&video_inirq_flag_vpp[1]) > 0)
			schedule();
	} else { /* vpp0 */
		atomic_inc(&video_unreg_flag);
		while (atomic_read(&video_inirq_flag) > 0)
			schedule();
		while (atomic_read(&video_prevsync_inirq_flag) > 0)
			schedule();
	}

	spin_lock_irqsave(&ins->lock, flags);
	ins->buf_to_put_num = 0;
	for (i = 0; i < DISPBUF_TO_PUT_MAX; i++)
		ins->buf_to_put[i] = NULL;
	ins->rdma_buf = NULL;
	ins->original_vf = NULL;
	ins->switch_vf = false;
	ins->last_switch_state = false;
	ins->frame_count = 0;
	ins->save_vf_en = false;
	ins->save_vf = NULL;
	ins->toggle_vf = NULL;
	if (!strcmp(ins->recv_name, "video_render.0"))
		clear_vsync_2to1_info();

	if (ins->cur_buf) {
		if ((ins->cur_buf->vf_ext ||  ins->cur_buf->uvm_vf) &&
		    IS_DI_POSTWRTIE(ins->cur_buf->type)) {
			struct vframe_s *tmp;

			if (ins->cur_buf->uvm_vf)
				tmp = ins->cur_buf->uvm_vf;
			else
				tmp = (struct vframe_s *)ins->cur_buf->vf_ext;
			memcpy(&tmp->pic_mode, &ins->cur_buf->pic_mode,
				sizeof(struct vframe_pic_mode_s));
			ins->local_buf_ext = *tmp;
			ins->local_buf = *ins->cur_buf;
			ins->local_buf.vf_ext = (void *)&ins->local_buf_ext;
			ins->local_buf.uvm_vf = NULL;
			ins->local_buf_ext.ratio_control = ins->local_buf.ratio_control;
		} else if (ins->cur_buf->vf_ext &&
			is_plink_source(ins->cur_buf) &&
			!HAS_DI_LOCAL_BUF(ins->cur_buf->di_flag)) {
			u32 tmp_rc;
			struct vframe_s *tmp;

			if (ins->cur_buf->uvm_vf)
				tmp = ins->cur_buf->uvm_vf;
			else
				tmp = (struct vframe_s *)ins->cur_buf->vf_ext;
			if (debug_flag & DEBUG_FLAG_PLINK)
				pr_info("common_vf_unreg: #1 plink: cur_buf:%px vf_ext:%px uvm_vf:%px final_vf:%px flag:%x\n",
					ins->cur_buf, ins->cur_buf->vf_ext,
					ins->cur_buf->uvm_vf, tmp,
					ins->cur_buf->flag);
			memcpy(&tmp->pic_mode, &ins->cur_buf->pic_mode,
				sizeof(struct vframe_pic_mode_s));
			tmp_rc = ins->cur_buf->ratio_control;
			ins->local_buf = *tmp;
			ins->local_buf.ratio_control = tmp_rc;
			ins->local_buf.vf_ext = NULL;
			ins->local_buf.uvm_vf = NULL;
		} else if (IS_DI_POST(ins->cur_buf->type) &&
			(ins->cur_buf->vf_ext || ins->cur_buf->uvm_vf) &&
			!HAS_DI_LOCAL_BUF(ins->cur_buf->di_flag)) {
			u32 tmp_rc;
			struct vframe_s *tmp;

			if (ins->cur_buf->uvm_vf)
				tmp = ins->cur_buf->uvm_vf;
			else
				tmp = (struct vframe_s *)ins->cur_buf->vf_ext;
			if (debug_flag & DEBUG_FLAG_PLINK)
				pr_info("common_vf_unreg: #2 plink: cur_buf:%px vf_ext:%px uvm_vf:%px final_vf:%px flag:%x\n",
					ins->cur_buf, ins->cur_buf->vf_ext,
					ins->cur_buf->uvm_vf, tmp,
					ins->cur_buf->flag);
			memcpy(&tmp->pic_mode, &ins->cur_buf->pic_mode,
				sizeof(struct vframe_pic_mode_s));
			tmp_rc = ins->cur_buf->ratio_control;
			ins->local_buf = *tmp;
			ins->local_buf.ratio_control = tmp_rc;
			ins->local_buf.vf_ext = NULL;
			ins->local_buf.uvm_vf = NULL;
		} else {
			ins->local_buf = *ins->cur_buf;
			ins->local_buf.vf_ext = NULL;
			ins->local_buf.uvm_vf = NULL;
		}
		ins->cur_buf = &ins->local_buf;
	}
	spin_unlock_irqrestore(&ins->lock, flags);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vpp1_used) {
		if (vd_layer_vpp[0].vpp_index != VPP0 &&
		    vd_layer_vpp[0].layer_id == 1) {
			if (vd_layer_vpp[0].dispbuf_mapping ==
			    &ins->cur_buf)
				layer2_used = true;
		}
	} else if (vpp2_used) {
		if (vd_layer_vpp[1].vpp_index != VPP0 &&
			vd_layer_vpp[1].layer_id == 2) {
			if (vd_layer_vpp[1].dispbuf_mapping ==
				&ins->cur_buf)
				layer3_used = true;
		}
	}
#endif
	/* vpp0 */
	if (vd_layer[0].dispbuf_mapping == &ins->cur_buf)
		layer1_used = true;
	if (vd_layer[1].dispbuf_mapping == &ins->cur_buf &&
		vd_layer[1].vpp_index == VPP0)
		layer2_used = true;
	if (vd_layer[2].dispbuf_mapping == &ins->cur_buf &&
		vd_layer[2].vpp_index == VPP0)
		layer3_used = true;

	if (layer1_used || !vd_layer[0].dispbuf_mapping)
		atomic_set(&primary_src_fmt, VFRAME_SIGNAL_FMT_INVALID);

	if (ins->vpp_id < VPP_MAX) {
		cur_vsync_cnt = vsync_cnt[ins->vpp_id];
		recv_vsync_cnt = ins->recv_vsync_cnt;
		if (recv_vsync_cnt + 2 > cur_vsync_cnt)
			force_wait = true;
	}
	if (!layer1_used && !layer2_used &&
	    !layer3_used && !force_wait) {
		ins->cur_buf = NULL;
	} else {
		ins->request_exit = true;
		ins->do_exit = false;
		ins->exited = false;
		wait = true;
	}

	if (layer1_used)
		safe_switch_videolayer(0, false, true);
	if (layer2_used)
		safe_switch_videolayer(1, false, true);
	if (layer3_used)
		safe_switch_videolayer(2, false, true);

	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("%s %s: vd1 used:%s, vd2 used:%s, vd3 used:%s, f_wait:%s (%lld %lld), b_out:%d, cur_buf:%p\n",
			__func__,
			ins->recv_name,
			layer1_used ? "true" : "false",
			layer2_used ? "true" : "false",
			layer3_used ? "true" : "false",
			force_wait ? "true" : "false",
			recv_vsync_cnt, cur_vsync_cnt,
			ins->blackout | force_blackout,
			ins->cur_buf);

	ins->active = false;
	if (vpp1_used)
		atomic_dec(&video_unreg_flag_vpp[0]);
	else if (vpp2_used)
		atomic_dec(&video_unreg_flag_vpp[1]);
	else
		atomic_dec(&video_unreg_flag);

	/* add 100ms timeout */
	start_jiffies = jiffies;
	end_jiffies = start_jiffies + msecs_to_jiffies(100);
	while (wait && !video_suspend &&
		(!ins->exited || ins->request_exit) &&
		time_before(jiffies, end_jiffies)) {
		schedule();
	}
	switch_from_lcevc_to_nonlcevc(true);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (video_is_meson_t6x_cpu() && dynamic_sideband_policy) {
		set_vpu_sideband_enable(0, 0);
		set_vdin_write_sideband_enable(false);
	}
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	amdv_mem_alloc_control(module_dpss, 0);
#endif
	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("%s %s: unreg cost %d ms\n",
			__func__, ins->recv_name,
			jiffies_to_msecs(jiffies - start_jiffies));
}

static void common_vf_light_unreg_provider(struct video_recv_s *ins)
{
	ulong flags;
	int i;
	bool vpp1_used = false, vpp2_used = false;

	if (!ins)
		return;

	if (ins->vpp_id == VPP1)
		vpp1_used = true;
	else if (ins->vpp_id == VPP2)
		vpp2_used = true;

	/* FIXME: remove the global variable */
	if (vpp1_used) {
		atomic_inc(&video_unreg_flag_vpp[0]);
		while (atomic_read(&video_inirq_flag_vpp[0]) > 0)
			schedule();
	} else if (vpp2_used) {
		atomic_inc(&video_unreg_flag_vpp[1]);
		while (atomic_read(&video_inirq_flag_vpp[1]) > 0)
			schedule();
	} else { /* vpp0 */
		atomic_inc(&video_unreg_flag);
		while (atomic_read(&video_inirq_flag) > 0)
			schedule();
		while (atomic_read(&video_prevsync_inirq_flag) > 0)
			schedule();
	}

	spin_lock_irqsave(&ins->lock, flags);
	ins->buf_to_put_num = 0;
	for (i = 0; i < DISPBUF_TO_PUT_MAX; i++)
		ins->buf_to_put[i] = NULL;
	ins->rdma_buf = NULL;

	if (ins->cur_buf) {
		ins->local_buf = *ins->cur_buf;
		ins->cur_buf = &ins->local_buf;
	}
	spin_unlock_irqrestore(&ins->lock, flags);

	if (vpp1_used)
		atomic_dec(&video_unreg_flag_vpp[0]);
	else if (vpp2_used)
		atomic_dec(&video_unreg_flag_vpp[1]);
	else
		atomic_dec(&video_unreg_flag);
}

static int common_receiver_event_fun(int type,
				     void *data,
				     void *private_data)
{
	struct video_recv_s *ins = (struct video_recv_s *)private_data;

	if (!ins) {
		pr_err("common_receiver_event: ins invalid, type:%d\n", type);
		return -1;
	}
	if (type == VFRAME_EVENT_PROVIDER_UNREG) {
		common_vf_unreg_provider(ins);
		atomic_dec(&video_recv_cnt);
	} else if (type == VFRAME_EVENT_PROVIDER_RESET) {
		common_vf_light_unreg_provider(ins);
	} else if (type == VFRAME_EVENT_PROVIDER_LIGHT_UNREG) {
		common_vf_light_unreg_provider(ins);
	} else if (type == VFRAME_EVENT_PROVIDER_REG) {
		atomic_inc(&video_recv_cnt);
		common_vf_light_unreg_provider(ins);
		ins->drop_vf_cnt = 0;
		ins->active = true;
		ins->request_exit = false;
		ins->do_exit = false;
		ins->exited = false;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		amdv_mem_alloc_control(module_dpss, 1);
#endif
	}
	return 0;
}

static inline int recycle_dvel_vf_put(void)
{
#define DVEL_RECV_NAME "dvel"

	int event = 0, ret = 0;
	struct vframe_s *vf = NULL;
	struct vframe_provider_s *vfp = vf_get_provider(DVEL_RECV_NAME);

	if (vfp) {
		vf = vf_get(DVEL_RECV_NAME);
		if (vf) {
			vf_put(vf, DVEL_RECV_NAME);
			event |= VFRAME_EVENT_RECEIVER_PUT;
			vf_notify_provider(DVEL_RECV_NAME, event, NULL);
			ret = 1;
		}
	}
	return ret;
}

static const struct vframe_receiver_op_s common_recv_func = {
	.event_cb = common_receiver_event_fun
};

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
static int dolby_vision_need_wait_common(struct video_recv_s *ins)
{
	struct vframe_s *vf;
	enum vd_path_e vd_path;
	int layer_info_id = 0;
	int ret = 0;
#ifdef AMLOGIC_MEDIA_DPSS
	if (!is_amdv_enable() || !ins || is_amdv_dpss_path())
#else
	if (!is_amdv_enable())
#endif
		return 0;

	vf = common_vf_peek(ins);

	if (ins->path_id == VFM_PATH_VIDEO_RENDER0)
		layer_info_id = 0;
	else if (ins->path_id == VFM_PATH_VIDEO_RENDER1)
		layer_info_id = 1;

	vd_path = glayer_info[layer_info_id].display_path_id ==
		VFM_PATH_VIDEO_RENDER0 ? VD1_PATH : VD2_PATH;

	if (!vf) {
		return 1;
	} else {
		ret = amdv_wait_metadata(vf, vd_path);
		if (ret > 0)
			return ret;
	}
	return 0;
}
#endif

static bool is_vsync_vppx_rdma_enable(u8 vpp_index)
{
	bool enable = false;

	if (vpp_index == VPP0)
		enable = is_vsync_rdma_enable();
	else if (vpp_index == VPP1)
		enable = is_vsync_vpp1_rdma_enable();
	else if (vpp_index == VPP2)
		enable = is_vsync_vpp2_rdma_enable();
	return enable;
}

static int  common_toggle_frame(struct video_recv_s *ins,
				struct vframe_s *vf)
{
	if (!ins || !vf)
		return -1;

	if (vf->width == 0 || vf->height == 0) {
		pr_err("%s %s: frame_index=%d, width=%d, height=%d invalid frame dimension\n",
		       __func__,
		       ins->recv_name,
		       vf->frame_index,
		       vf->width, vf->height);
		common_vf_put(ins, vf);
		return -1;
	}
	if (ins->cur_buf &&
	    ins->cur_buf != &ins->local_buf &&
	    (ins->original_vf != vf)) {
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		int i = 0;

		/* mif latch need a vync delay when put buf, which is same as rdma */
		if (is_vsync_vppx_rdma_enable(ins->vpp_id) || cur_dev->latch_enable) {
			if (ins->rdma_buf == ins->cur_buf) {
				if (ins->buf_to_put_num < DISPBUF_TO_PUT_MAX) {
					ins->buf_to_put[ins->buf_to_put_num] =
					    ins->original_vf;
					ins->buf_to_put_num++;
				} else {
					common_vf_put(ins, ins->original_vf);
				}
			} else {
				if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
					pr_info("toggle drop:recv_name=%s, vf=%p(%px), frame_index=%d\n",
						ins->recv_name,
						ins->original_vf, ins->original_vf,
						ins->original_vf->frame_index);
				common_vf_put(ins, ins->original_vf);
			}
		} else {
			for (i = 0; i < ins->buf_to_put_num; i++) {
				if (ins->buf_to_put[i]) {
					ins->buf_to_put[i]->rendered = true;
					common_vf_put(ins, ins->buf_to_put[i]);
					ins->buf_to_put[i] = NULL;
				}
			}
			ins->buf_to_put_num = 0;
			ins->original_vf->rendered = true;
			common_vf_put(ins, ins->original_vf);
		}
#else
		ins->original_vf->rendered = true;
		common_vf_put(ins, ins->original_vf);
#endif
		ins->frame_count++;
	}
	if (ins->original_vf != vf)
		vf->type_backup = vf->type;
	ins->cur_buf = vf;
	ins->original_vf = vf;
	return 0;
}

/*********************************************************
 * recv func APIs
 *********************************************************/
static s32 recv_common_early_process(struct video_recv_s *ins, u32 op)
{
	int i;

	if (!ins) {
		pr_err("%s error, empty ins\n", __func__);
		return -1;
	}

	/* not over vsync */
	if (!op) {
		for (i = 0; i < ins->buf_to_put_num; i++) {
			if (ins->buf_to_put[i]) {
				ins->buf_to_put[i]->rendered = true;
				common_vf_put(ins, ins->buf_to_put[i]);
				ins->buf_to_put[i] = NULL;
			}
		}
		ins->buf_to_put_num = 0;
	}
	if (ins->do_exit) {
		ins->exited = true;
		ins->do_exit = false;
	}
	return 0;
}

static struct vframe_s *recv_common_dequeue_frame(struct video_recv_s *ins,
								struct path_id_s *path_id)
{
	struct vframe_s *vf = NULL;
	struct vframe_s *toggle_vf = NULL;
	s32 drop_count = -1;
	int ret = -1;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	enum vframe_signal_fmt_e fmt;
	enum vd_path_e vd_path;
	int layer_info_id = 0;
	struct vframe_s *vf_top1 = NULL;
#endif
	struct cur_line_info_t *cur_line_info = NULL;

	if (!ins) {
		pr_err("%s error, empty ins\n", __func__);
		return NULL;
	}

	if (ins->request_exit) {
		ins->do_exit = true;
		ins->exited = false;
		ins->request_exit = false;
	}
	cur_line_info = ins->cur_line_info;
	vf = common_vf_peek(ins);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#ifdef AMLOGIC_MEDIA_DPSS
	if ((glayer_info[0].display_path_id == ins->path_id || is_multi_dv_mode()) &&
	    is_amdv_enable() && !is_amdv_dpss_path()) {
#else
	if ((glayer_info[0].display_path_id == ins->path_id || is_multi_dv_mode()) &&
	    is_amdv_enable()) {
#endif
		struct provider_aux_req_s req;
		u32 i, bl_cnt = 0xffffffff;

		if (vf)
			amdv_check_format(vf);

		fmt = get_vframe_src_fmt(vf);
		if ((fmt == VFRAME_SIGNAL_FMT_DOVI ||
		     fmt == VFRAME_SIGNAL_FMT_INVALID) &&
		    vf_peek("dvel")) {
			req.vf = NULL;
			req.bot_flag = 0;
			req.aux_buf = NULL;
			req.aux_size = 0xffffffff;
			req.dv_enhance_exist = 0;
			vf_notify_provider_by_name
				("dvbldec",
				VFRAME_EVENT_RECEIVER_GET_AUX_DATA,
				(void *)&req);
			bl_cnt = req.aux_size;

			req.vf = NULL;
			req.bot_flag = 0;
			req.aux_buf = NULL;
			req.aux_size = 0xffffffff;
			req.dv_enhance_exist = 0;
			vf_notify_provider_by_name
				("dveldec",
				VFRAME_EVENT_RECEIVER_GET_AUX_DATA,
				(void *)&req);
			if (req.aux_size != 0xffffffff &&
			    bl_cnt != 0xffffffff &&
			    bl_cnt > req.aux_size) {
				i = bl_cnt - req.aux_size;
				while (i > 0) {
					if (!recycle_dvel_vf_put())
						break;
					i--;
				}
			}
		}
	}
#endif
	while (vf) {
		if (!vf->frame_dirty) {
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM
			if (path_id->vd1_path_id == ins->path_id)
				amvecm_vd1_dpss_switch_proc(vf,
					(ins->cur_buf != &ins->local_buf) ?
					ins->cur_buf : NULL, ins->path_id);
#endif
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			ret = dolby_vision_need_wait_common(ins);
#ifdef AMLOGIC_MEDIA_DPSS
			if (!is_amdv_dpss_path() &&
				(glayer_info[0].display_path_id == ins->path_id ||
				is_multi_dv_mode()) && ret) {
#else
			if ((glayer_info[0].display_path_id == ins->path_id ||
				is_multi_dv_mode()) && ret) {
#endif
				if (debug_flag & DEBUG_FLAG_RECEIVER_DEBUG)
					pr_info("ins->path_id %d,%s, wait\n",
						ins->path_id, ins->recv_name);
				if (ret == 4) {
					if (debug_flag & DEBUG_FLAG_OMX_DV_DROP_FRAME)
						pr_info("first frame for top1\n");
					amdv_parse_metadata_hw5_top1(vf);
					amdolby_vision_process_hw5(vf, NULL,
						vf->compWidth << 16 | vf->compHeight, 1);
				}
				break;
			}
#endif
			vf = common_vf_get(ins);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#ifdef AMLOGIC_MEDIA_DPSS
			if (get_top1_onoff() == 3 && !is_amdv_dpss_path()) {
#else
			if (get_top1_onoff() == 3) {
#endif
				if (ins->save_vf_en && ins->save_vf) {
					/* need toggle */
					ins->toggle_vf = ins->save_vf;
					ins->save_vf = vf;
					vf = ins->toggle_vf;
				} else {
					/* save frame, not toggle */
					ins->save_vf = vf;
					ins->toggle_vf = NULL;
					vf = NULL;
					ins->save_vf_en = true;
				}
				if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL) {
					pr_info("%s: save_vf_en=%d,vf=%p(%d),save_vf=%p(%d),toggle_vf=%p(%d)\n",
						__func__,
						ins->save_vf_en, vf,
						vf ? vf->frame_index : 0,
						ins->save_vf ? ins->save_vf : NULL,
						ins->save_vf ? ins->save_vf->frame_index : 0,
						ins->toggle_vf ? ins->toggle_vf : NULL,
						ins->toggle_vf ? ins->toggle_vf->frame_index : 0);
				}
			} else {
				ins->toggle_vf = vf;
				if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
					pr_info("put save_vf=%p(%d),toggle_vf=%p(%d)\n",
						ins->save_vf ? ins->save_vf : NULL,
						ins->save_vf ? ins->save_vf->frame_index : 0,
						vf,
						vf ? vf->frame_index : 0);
				if (ins->save_vf) {
					common_vf_put(ins, ins->save_vf);
					ins->save_vf = NULL;
				}
				ins->save_vf_en = false;
			}
			vf = ins->toggle_vf;
#endif
			if (vf) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM
				amvecm_process(path_id, ins, vf);
#endif
				if (performance_debug & DEBUG_FLAG_VSYNC_PROCESS_TIME)
					do_gettimeofday(&cur_line_info->end2);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
				/*top1 enable, need check one more frame*/
#ifdef AMLOGIC_MEDIA_DPSS
				if (get_top1_onoff() ==  3 && !is_amdv_dpss_path()) {/*todo*/
#else
				if (get_top1_onoff() ==  3) {
#endif
					vf_top1 = ins->save_vf;//common_vf_peek(ins);
					/*wait next new Fn+1 for top1, proc top2 Fn + top1 Fn+1*/
					/*if no new frame, proc top2 Fn + repeat Top1 Fn*/
					if (!vf_top1 &&
						(debug_flag & DEBUG_FLAG_OMX_DV_DROP_FRAME)) {
						pr_info("wait new frame for top1, %px\n", vf);
						vf_top1 = vf;/*temporarily use cur vf for top1*/
					} else if (!vf_top1) {
						vf_top1 = vf;/*temporarily use cur vf for top1*/
					}
				}
#endif
				if (!is_frc_vf(vf, ins)) {
					ret = common_toggle_frame(ins, vf);
					if (ret < 0)
						return NULL;
				}
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
				if (ins->cur_buf && IS_FRC_LINK(ins->cur_buf->type_ext) &&
				    glayer_info[0].display_path_id == ins->path_id) {
					bool first_vpp_vfm = false;

					if (!vd_layer[0].new_vframe_count)
						first_vpp_vfm = true;
					put_vfm_to_frc(ins->cur_buf, first_vpp_vfm);
				}
#endif
				toggle_vf = vf;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#ifdef AMLOGIC_MEDIA_DPSS
				if (!is_amdv_dpss_path()) {
#endif
					if (ins->path_id == VFM_PATH_VIDEO_RENDER0)
						layer_info_id = 0;
					else if (ins->path_id == VFM_PATH_VIDEO_RENDER1)
						layer_info_id = 1;
					if (performance_debug & DEBUG_FLAG_VSYNC_PROCESS_TIME)
						do_gettimeofday(&cur_line_info->end3);
					if (debug_flag & DEBUG_FLAG_RECEIVER_DEBUG) {
						pr_info("ins->path_id %d,%s, display_path_id %d\n",
							ins->path_id, ins->recv_name,
							glayer_info[layer_info_id].display_path_id);
					}

					vd_path = glayer_info[layer_info_id].display_path_id ==
						VFM_PATH_VIDEO_RENDER0 ? VD1_PATH : VD2_PATH;
#ifdef AMLOGIC_MEDIA_DPSS
				}
				if (!is_amdv_dpss_path() &&
					(glayer_info[0].display_path_id ==
				    ins->path_id || is_multi_dv_mode())) {
#else
				if ((glayer_info[0].display_path_id ==
				    ins->path_id || is_multi_dv_mode())) {
#endif
					if (get_top1_onoff() == 0) {/*no top1*/
						dv_toggle_frame(vf, vd_path, true);
					} else if (get_top1_onoff() == 1) {
						/*top1 enabled but no need get frame in advance*/
						vf_top1 = vf;
						amdv_parse_metadata_hw5_top1(vf_top1);
						dv_toggle_frame(vf, VD1_PATH, true);
					} else if (get_top1_onoff() == 3) {/*top1 next + top2 cur*/
						amdv_parse_metadata_hw5_top1(vf_top1);
						dv_toggle_frame(vf, vd_path, true);
					}
				}
				if (performance_debug & DEBUG_FLAG_VSYNC_PROCESS_TIME)
					do_gettimeofday(&cur_line_info->end4);
#ifdef AMLOGIC_MEDIA_DPSS
				if (!is_amdv_dpss_path())
#endif
					vd_layer[0].vf_top1 = vf_top1;
					/*not drop frame or drop 3 in frame2-3*/
					/*currently drop 2 in frame2-3,frame 2 pyramid missed*/
					/*if (is_amdv_enable() && get_top1_onoff())*/
						/*break;*/
#endif
			}
		} else {
			vf = common_vf_get(ins);
			if (vf)
				common_vf_put(ins, vf);
		}
		drop_count++;
		vf = common_vf_peek(ins);
	}

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (toggle_vf && IS_DI_POST(toggle_vf->type) &&
	    dil_get_diff_ver_flag() == DI_DRV_DEINTERLACE &&
	    (toggle_vf->flag & VFRAME_FLAG_DOUBLE_FRAM) &&
	    glayer_info[0].display_path_id == ins->path_id) {
		if (toggle_vf->di_instance_id == di_api_get_instance_id()) {
			if (ins->switch_vf) {
				ins->switch_vf = false;
				pr_info("set switch_vf false\n");
			}
		} else {
			if (!ins->switch_vf) {
				ins->switch_vf = true;
				pr_info("set switch_vf true\n");
			}
		}
	}
#endif

	if (toggle_vf && (toggle_vf->flag & VFRAME_FLAG_DOUBLE_FRAM)) {
		/* new frame */
		if (ins->switch_vf && toggle_vf->vf_ext) {
			ins->cur_buf = toggle_vf->vf_ext;
			toggle_vf = ins->cur_buf;
		}
	} else if (ins->cur_buf) {
		/* repeat frame */
		if (ins->switch_vf && ins->cur_buf->vf_ext &&
		    (ins->cur_buf->flag & VFRAME_FLAG_DOUBLE_FRAM)) {
			ins->cur_buf = ins->cur_buf->vf_ext;
			toggle_vf = ins->cur_buf;
		} else if (!ins->switch_vf &&
			(ins->cur_buf != ins->original_vf)) {
			ins->cur_buf = ins->original_vf;
			toggle_vf = ins->cur_buf;
		}
	}
#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (ins->switch_vf &&
	    dil_get_diff_ver_flag() == DI_DRV_DEINTERLACE &&
	    ins->switch_vf != ins->last_switch_state) {
		di_api_post_disable();
	}
#endif

	if (ins->cur_buf && is_frc_vf(toggle_vf, ins)) {
		toggle_vf->type_backup = toggle_vf->type;
		toggle_vf->vf_ext = ins->cur_buf;
		/* if axis changed, turn off frc link and do not use frc vf */
		if (memcmp(toggle_vf->axis, ins->cur_buf->axis, sizeof(u32) * 4)) {
			vd_layer[0].axis_updated = true;
			toggle_vf = ins->cur_buf;
		}
	}
	ins->last_switch_state = ins->switch_vf;
	ins->frc_vf_used = NULL;
	ins->frc_vf_skip = false;
	ins->vc_vf_skip = false;
	if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
		pr_info("toggle_vf:%p vc_vf:%p\n", toggle_vf, ins->cur_buf);
	return toggle_vf;
}

static s32 recv_common_return_frame(struct video_recv_s *ins,
				    struct vframe_s *vf)
{
	if (!ins || !vf) {
		pr_err("%s error, empty ins\n", __func__);
		return -1;
	}

	if (vf == ins->cur_buf &&
	    ins->cur_buf == &ins->local_buf) {
		pr_info("recv_common_return_frame skip the local vf =%p\n",
			ins->original_vf);
		return 0;
	}

	if (vf == ins->cur_buf) {
		common_vf_put(ins, ins->original_vf);
		ins->cur_buf = NULL;
		ins->original_vf = NULL;
		pr_info("recv_common_return_frame force return the display vf: %p\n",
			ins->original_vf);
	} else {
		common_vf_put(ins, vf);
	}
	return 0;
}

static s32 recv_common_late_proc(struct video_recv_s *ins)
{
	u64 cur_vsync_cnt;

	if (!ins) {
		pr_err("%s error, empty ins\n", __func__);
		return -1;
	}
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
	ins->rdma_buf = ins->cur_buf;
#endif
	if (ins->vpp_id < VPP_MAX)
		cur_vsync_cnt = vsync_cnt[ins->vpp_id];

	/* sync last render vsync cnt */
	if (ins->vpp_id == VPP0) {
		if (vd_layer[0].dispbuf_mapping == &ins->cur_buf)
			ins->recv_vsync_cnt = cur_vsync_cnt;
		if (vd_layer[1].dispbuf_mapping == &ins->cur_buf &&
		    vd_layer[1].vpp_index == VPP0)
			ins->recv_vsync_cnt = cur_vsync_cnt;
		if (vd_layer[2].dispbuf_mapping == &ins->cur_buf &&
			vd_layer[2].vpp_index == VPP0)
			ins->recv_vsync_cnt = cur_vsync_cnt;
	}
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (ins->vpp_id != VPP0 && ins->vpp_id < VPP_MAX) {
		if (vd_layer_vpp[0].vpp_index == ins->vpp_id &&
		    vd_layer_vpp[0].dispbuf_mapping == &ins->cur_buf)
			ins->recv_vsync_cnt = cur_vsync_cnt;
		if (vd_layer_vpp[1].vpp_index == ins->vpp_id &&
			vd_layer_vpp[1].dispbuf_mapping == &ins->cur_buf)
			ins->recv_vsync_cnt = cur_vsync_cnt;
	}
#endif
	return 0;
}

const struct recv_func_s recv_common_ops = {
	.early_proc = recv_common_early_process,
	.dequeue_frame = recv_common_dequeue_frame,
	.return_frame = recv_common_return_frame,
	.late_proc = recv_common_late_proc,
};

struct video_recv_s *create_video_receiver(const char *recv_name,
	u8 path_id, u8 vpp_id)
{
	struct video_recv_s *ins = NULL;

	if (!recv_name) {
		pr_err("%s: recv_name is NULL.\n", __func__);
		goto CREATE_FAIL;
	}
	ins = kmalloc(sizeof(*ins), GFP_KERNEL);
	if (!ins)
		goto CREATE_FAIL;

	memset(ins, 0, sizeof(struct video_recv_s));
	ins->recv_name = (char *)recv_name;
	ins->vf_ops = (struct vframe_receiver_op_s *)&common_recv_func;
	ins->func = (struct recv_func_s *)&recv_common_ops;
	ins->path_id = path_id;
	ins->vpp_id = vpp_id;
	spin_lock_init(&ins->lock);
	vf_receiver_init(&ins->handle,
			 ins->recv_name,
			 ins->vf_ops, ins);
	if (vf_reg_receiver(&ins->handle)) {
		pr_err("%s %s: reg recv fail\n",
		       __func__, recv_name);
		goto CREATE_FAIL;
	}
	pr_debug("%s %s  %p, path_id:%d success\n",
		__func__, recv_name, ins, ins->path_id);
	return ins;
CREATE_FAIL:
	kfree(ins);
	return NULL;
}

void destroy_video_receiver(struct video_recv_s *ins)
{
	if (!ins) {
		pr_err("%s: ins is NULL.\n", __func__);
		return;
	}
	vf_unreg_receiver(&ins->handle);
	kfree(ins);
	pr_info("%s\n", __func__);
}

void switch_vf(struct video_recv_s *ins, bool switch_flag)
{
	if (!ins) {
		pr_err("%s: ins is NULL.\n", __func__);
		return;
	}
	ins->switch_vf = switch_flag;
	pr_info("set switch_flag %d\n", switch_flag);
}

__weak struct vframe_s *get_vfm_from_frc(void)
{
	return NULL;
}

__weak void *put_vfm_to_frc(struct vframe_s *vfm, bool first_vpp_vfm)
{
	return NULL;
}
