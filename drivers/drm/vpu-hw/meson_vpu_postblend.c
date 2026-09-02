// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

/* Amlogic Headers */
#include <linux/amlogic/media/vout/vout_notify.h>

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT
#include <linux/amlogic/media/amvecm/amvecm.h>
#endif

#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
#include <linux/amlogic/media/video_sink/video.h>
#endif

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
#include <linux/amlogic/media/vpu_secure/vpu_secure.h>
#endif
#include <linux/amlogic/media/registers/cpu_version.h>

#include <linux/amlogic/media/rdma/reg_shadow.h>

#include "meson_crtc.h"
#include "meson_vpu_pipeline.h"
#include "meson_vpu_util.h"
#include "meson_vpu_reg.h"
#include "meson_vpu_postblend.h"
#include "meson_osd_proc.h"

static u32 osd_vpp_misc_mask = 0x33330;
static u32 osd_vpp1_bld_ctrl;
static u32 osd_vpp1_bld_ctrl_mask = 0x30;
static u32 osd_vpp2_bld_ctrl;
static u32 osd_vpp2_bld_ctrl_mask = 0x30;
/* indicates whether vpp1&vpp2 has been notified or not */
static u32 osd_vpp_bld_ctrl_update_mask = 0x80000000;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static struct osd_scope_s vpp_osd1_scope;
#endif
static struct postblend_reg_s postblend_reg = {
	VPP_OSD1_BLD_H_SCOPE,
	VPP_OSD1_BLD_V_SCOPE,
	VPP_OSD2_BLD_H_SCOPE,
	VPP_OSD2_BLD_V_SCOPE,
	VD1_BLEND_SRC_CTRL,
	VD2_BLEND_SRC_CTRL,
	OSD1_BLEND_SRC_CTRL,
	OSD2_BLEND_SRC_CTRL,
	VPP_OSD1_IN_SIZE,
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static struct postblend1_reg_s postblend1_reg[3] = {
	{},
	{
		VPP1_BLD_DIN0_HSCOPE,
		VPP1_BLD_DIN0_VSCOPE,
		VPP1_BLD_DIN1_HSCOPE,
		VPP1_BLD_DIN1_VSCOPE,
		VPP1_BLD_DIN2_HSCOPE,
		VPP1_BLD_DIN2_VSCOPE,
		VPP1_BLD_CTRL,
		VPP1_BLD_OUT_SIZE,
		VPP1_BLEND_BLEND_DUMMY_DATA,
		VPP1_BLEND_DUMMY_ALPHA,
	},
	{
		VPP2_BLD_DIN0_HSCOPE,
		VPP2_BLD_DIN0_VSCOPE,
		VPP2_BLD_DIN1_HSCOPE,
		VPP2_BLD_DIN1_VSCOPE,
		VPP2_BLD_DIN2_HSCOPE,
		VPP2_BLD_DIN2_VSCOPE,
		VPP2_BLD_CTRL,
		VPP2_BLD_OUT_SIZE,
		VPP2_BLEND_BLEND_DUMMY_DATA,
		VPP2_BLEND_DUMMY_ALPHA,
	},
};

static struct postblend1_reg_s a9_postblend1_reg[3] = {
	{},
	{
		A9_VPP1_BLD_DIN0_HSCOPE,
		A9_VPP1_BLD_DIN0_VSCOPE,
		A9_VPP1_BLD_DIN1_HSCOPE,
		A9_VPP1_BLD_DIN1_VSCOPE,
		A9_VPP1_BLD_DIN2_HSCOPE,
		A9_VPP1_BLD_DIN2_VSCOPE,
		A9_VPP1_BLD_CTRL,
		A9_VPP1_BLD_OUT_SIZE,
		A9_VPP1_BLEND_BLEND_DUMMY_DATA,
		A9_VPP1_BLEND_DUMMY_ALPHA,
	},
	{},
};

static struct postblend_reg_s s5_postblend_reg = {
	VPP_OSD1_BLD_H_SCOPE_S5,
	VPP_OSD1_BLD_V_SCOPE_S5,
	VPP_OSD2_BLD_H_SCOPE_S5,
	VPP_OSD2_BLD_V_SCOPE_S5,
	VD1_BLEND_SRC_CTRL_S5,
	VD2_BLEND_SRC_CTRL_S5,
	OSD1_BLEND_SRC_CTRL_S5,
	OSD2_BLEND_SRC_CTRL_S5,
	VPP_OSD1_IN_SIZE,
};

static struct postblend_reg_s c5_postblend_reg = {
	VPU_VOUT_BLD_SRC1_HPOS,
	VPU_VOUT_BLD_SRC1_VPOS,
	0,
	0,
	0,
	0,
	VPU_VOUT_OSD_BLEND_CTRL,
	0,
	0,
};
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void fix_vpu_clk2_default_regs(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops, int crtc_index, u32 *crtcmask_osd);
#endif

/*vpp post&post blend for osd1 premult flag config as 0 default*/
static void osd1_blend_premult_set(struct meson_vpu_block *vblk,
				   struct rdma_reg_ops *reg_ops,
				   struct postblend_reg_s *reg)
{
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, 0, 4, 1);
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, 0, 16, 1);
}

/*vpp osd1 blend sel*/
static void osd1_blend_switch_set(struct meson_vpu_block *vblk,
				  struct rdma_reg_ops *reg_ops,
				  struct postblend_reg_s *reg,
				  enum vpp_blend_e blend_sel)
{
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, blend_sel, 20, 1);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/*vpp osd2 blend sel*/
static void osd2_blend_switch_set(struct meson_vpu_block *vblk,
				  struct rdma_reg_ops *reg_ops,
				  struct postblend_reg_s *reg,
				  enum vpp_blend_e blend_sel)
{
	reg_ops->rdma_write_reg_bits(reg->osd2_blend_src_ctrl, blend_sel, 20, 1);
}
#endif

/*vpp osd1 preblend mux sel*/
static void vpp_osd1_preblend_mux_set(struct meson_vpu_block *vblk,
				      struct rdma_reg_ops *reg_ops,
				      struct postblend_reg_s *reg,
				      enum vpp_blend_src_e src_sel)
{
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, src_sel, 0, 4);
}

/*vpp osd1 postblend mux sel*/
static void vpp_osd1_postblend_mux_set(struct meson_vpu_block *vblk,
				       struct rdma_reg_ops *reg_ops,
				       struct postblend_reg_s *reg,
				       enum vpp_blend_src_e src_sel)
{
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, src_sel, 8, 4);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void vpp_osd1_postblend_5mux_set(struct meson_vpu_block *vblk,
				       struct rdma_reg_ops *reg_ops,
					   struct postblend_reg_s *reg,
				       enum vpp_blend_src_e src_sel)
{
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, src_sel, 0, 4);
}

/*vpp osd2 postblend mux sel*/
static void vpp_osd2_postblend_mux_set(struct meson_vpu_block *vblk,
				       struct rdma_reg_ops *reg_ops,
				       struct postblend_reg_s *reg,
				       enum vpp_blend_src_e src_sel)
{
	reg_ops->rdma_write_reg_bits(reg->osd2_blend_src_ctrl, src_sel, 8, 4);
}
#endif

/*vpp osd1 blend scope set*/
static void vpp_osd1_blend_scope_set(struct meson_vpu_block *vblk,
				     struct rdma_reg_ops *reg_ops,
				     struct postblend_reg_s *reg,
				     struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg(reg->vpp_osd1_bld_h_scope,
				(scope.h_start << 16) | scope.h_end);
	reg_ops->rdma_write_reg(reg->vpp_osd1_bld_v_scope,
				(scope.v_start << 16) | scope.v_end);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/*vpp osd2 blend scope set*/
static void vpp_osd2_blend_scope_set(struct meson_vpu_block *vblk,
				     struct rdma_reg_ops *reg_ops,
				     struct postblend_reg_s *reg,
				     struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg(reg->vpp_osd2_bld_h_scope,
				(scope.h_start << 16) | scope.h_end);
	reg_ops->rdma_write_reg(reg->vpp_osd2_bld_v_scope,
				(scope.v_start << 16) | scope.v_end);
}
#endif

static int drm_postblend_notify_amvideo(void)
{
	u32 para[7];

	para[0] = meson_drm_read_reg(VPP_MISC);
	para[1] = osd_vpp_misc_mask;
	/* osd_vpp1_bld_ctrl */
	para[2] = osd_vpp1_bld_ctrl;
	para[3] = osd_vpp1_bld_ctrl_mask;
	/* osd_vpp2_bld_ctrl */
	para[4] = osd_vpp2_bld_ctrl;
	para[5] = osd_vpp2_bld_ctrl_mask;
	para[6] = osd_vpp_bld_ctrl_update_mask;

#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
	amvideo_notifier_call_chain(AMVIDEO_UPDATE_OSD_MODE,
					    (void *)&para[0]);
#endif
	return 0;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void vpp1_osd1_blend_scope_set(struct meson_vpu_block *vblk,
				      struct rdma_reg_ops *reg_ops,
				      struct postblend1_reg_s *reg,
				      struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg(reg->vpp_bld_din1_hscope,
				(scope.h_start << 16) | scope.h_end);
	reg_ops->rdma_write_reg(reg->vpp_bld_din1_vscope,
				(scope.v_start << 16) | scope.v_end);
}

static void osd_set_vpp_path_default(struct meson_vpu_block *vblk,
				     struct rdma_reg_ops *reg_ops,
				     u32 osd_index, u32 vpp_index)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	int go_field;

	/* The T3/T5M chips support memc.
	 * When memc is supported, VPP0 select post go_field with a
	 * value of 0x3; pre go_field must not be selected (value 0)
	 */
	if (postblend->memc_go_field && vpp_index == VPP0)
		go_field = 0x3;
	else
		go_field = vpp_index;

	/* default setting osd route to vpp0 vsync */
	if (osd_index == 1 && go_field)
		reg_ops->rdma_write_reg_bits(PATH_START_SEL, go_field, 16, 2);
	if (osd_index == 2 && go_field)
		reg_ops->rdma_write_reg_bits(PATH_START_SEL, go_field, 20, 2);
	if (osd_index == 3)
		reg_ops->rdma_write_reg_bits(PATH_START_SEL, go_field, 24, 2);
	if (osd_index == 4)
		reg_ops->rdma_write_reg_bits(PATH_START_SEL, go_field, 28, 2);
}
#endif

static void vpp_chk_crc(struct meson_vpu_block *vblk,
			struct rdma_reg_ops *reg_ops,
			struct am_meson_crtc *amcrtc)
{
	if (amcrtc->force_crc_chk ||
	    (amcrtc->vpp_crc_enable && cpu_after_eq(MESON_CPU_MAJOR_ID_SM1))) {
		reg_ops->rdma_write_reg(VPP_CRC_CHK, 1);
		amcrtc->force_crc_chk--;
	}
}

static int postblend_check_state(struct meson_vpu_block *vblk,
				 struct meson_vpu_block_state *state,
				 struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	u32 video_zorder, osd_zorder, top_flag, bottom_flag, i, j;

	if (state->checked)
		return 0;

	state->checked = true;
	for (i = 0; i < MESON_MAX_VIDEO &&
	     mvps->video_plane_info[i].enable; i++) {
		video_zorder = mvps->video_plane_info[i].zorder;
		top_flag = 0;
		bottom_flag = 0;
		for (j = 0; j < MESON_MAX_OSDS &&
		     mvps->plane_info[j].enable; j++) {
			osd_zorder = mvps->plane_info[j].zorder;
			if (video_zorder > osd_zorder)
				top_flag++;
			else
				bottom_flag++;
		}
		if (top_flag && bottom_flag) {
			MESON_DRM_BLOCK("unsupported zorder\n");
			return -1;
		} else if (top_flag) {
			set_video_zorder(video_zorder +
					 VPP_POST_BLEND_REF_ZORDER, i);
			MESON_DRM_BLOCK("video on the top\n");
		} else if (bottom_flag) {
			set_video_zorder(video_zorder, i);
			MESON_DRM_BLOCK("video on the bottom\n");
		}
	}

	MESON_DRM_BLOCK("%s check_state called.\n", postblend->base.name);
	return 0;
}

static int c5_postblend_check_state(struct meson_vpu_block *vblk,
				 struct meson_vpu_block_state *state,
				 struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	MESON_DRM_BLOCK("%s check_state called.\n", postblend->base.name);
	return 0;
}

static void postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int crtc_index;
	struct am_meson_crtc *amc;

	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope = {0};
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct meson_vpu_pipeline *pipeline = postblend->base.pipeline;
	struct postblend_reg_s *reg = postblend->reg;
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);

	/* coverity[null_field:SUPPRESS] */
	if (!(pipeline->osd_capability[MESON_OSD1] & BIT(LOCAL_SCALER_SUPPORT))) {
		scope.h_start = mvps->vpp_scope_x;
		scope.v_start = mvps->vpp_scope_y;
		scope.h_end = scope.h_start + mvps->scaler_param[0].output_width +
				mvps->scaler_param[0].output_width_offset - 1;
		scope.v_end = scope.v_start + mvps->scaler_param[0].output_height - 1;
	} else {
		scope.h_start = 0;
		scope.v_start = 0;
		scope.h_end = mvps->osdblend_output_width +
				mvps->scaler_param[0].output_width_offset - 1;
		scope.v_end = mvps->osdblend_output_height - 1;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif

	if (crtc_index == 0) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope);

		if (amc->blank_enable) {
			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg, VPP_NULL);
		} else {
			/*dout switch config*/
			osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
					      VPP_POSTBLEND);
			/*vpp input config*/
			vpp_osd1_preblend_mux_set(vblk, reg_ops,
						  postblend->reg, VPP_NULL);

			vpp_osd1_postblend_mux_set(vblk, reg_ops,
							   postblend->reg,
							   VPP_OSD1);
		}

		vpp_chk_crc(vblk, reg_ops, amc);
		osd1_blend_premult_set(vblk, reg_ops, reg);
	}

	MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
		  scope.h_start, scope.h_end, scope.v_start, scope.v_end);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void txhd2_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int i, crtc_index;
	struct am_meson_crtc *amc;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	int hardware_layer[MESON_MAX_OSDS] = {VPP_NULL, VPP_NULL, VPP_NULL, VPP_NULL};
	struct osd_scope_s scope_default = {0};
	struct osd_scope_s scope[MESON_MAX_OSDS] = {0};
	struct osd_zorder_s din[MESON_MAX_OSDS] = {0};
	int src_sel1 = VPP_NULL;
	int src_sel2 = VPP_NULL;
	int osd_num = 0;

	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);
	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (mvps->plane_info[i].enable &&
			mvps->plane_info[i].crtc_index == crtc_index) {
			scope[i].h_start = mvps->plane_info[i].dst_x;
			scope[i].h_end = scope[i].h_start + mvps->scaler_param[i].output_width - 1;
			scope[i].v_start = mvps->plane_info[i].dst_y;
			scope[i].v_end = scope[i].v_start + mvps->scaler_param[i].output_height - 1;
			din[osd_num].plane_index = mvps->plane_info[i].plane_index;
			din[osd_num].zorder = mvps->plane_info[i].zorder;
			osd_num++;
			MESON_DRM_BLOCK("scope[%d] h/v start/end [%d,%d,%d,%d].\n",
				i, scope[i].h_start, scope[i].h_end,
				scope[i].v_start, scope[i].v_end);
		}
	}

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, 0);
#endif

	sort_osd_by_zorder(din, osd_num);

	if (amc->blank_enable) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_postblend_mux_set(vblk, reg_ops,
							postblend->reg, VPP_NULL);
		vpp_osd2_postblend_mux_set(vblk, reg_ops,
								postblend->reg, VPP_NULL);
	} else {
		/* coverity[null_field:SUPPRESS] */
		if (reg_ops->rdma_read_reg(VPP_PROJECTOR) & (1 << 27)) {
			/*keystone disable osd2 postmatrix*/
			reg_ops->rdma_write_reg(VPP_OSD2_MATRIX_EN_CTRL, 0);
			if (crtc_index == 0) {
				vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope[0]);
				osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
						VPP_POSTBLEND);
				vpp_osd1_postblend_mux_set(vblk, reg_ops,
						postblend->reg, VPP_OSD1);
			} else {
				vpp_osd2_blend_scope_set(vblk, reg_ops, reg, scope_default);
				vpp_osd2_postblend_mux_set(vblk, reg_ops,
					postblend->reg, VPP_NULL);
			}
		} else {
			vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope[MESON_OSD1]);
			vpp_osd2_blend_scope_set(vblk, reg_ops, reg, scope[MESON_OSD2]);

			for (i = 0; i < osd_num; i++) {
				hardware_layer[i] = din[i].plane_index + VPP_OSD1;
				if (hardware_layer[i]) {
					if (din[i].plane_index == MESON_OSD1)
						osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
							VPP_POSTBLEND);
					if (din[i].plane_index == MESON_OSD2)
						osd2_blend_switch_set(vblk, reg_ops, postblend->reg,
							VPP_POSTBLEND);

					if (i == 0)
						src_sel1 = hardware_layer[i];
					else
						src_sel2 = hardware_layer[i];
				}
			}

			vpp_osd1_postblend_mux_set(vblk, reg_ops, postblend->reg, src_sel1);
			vpp_osd2_postblend_mux_set(vblk, reg_ops, postblend->reg, src_sel2);
		}

	}
	vpp_chk_crc(vblk, reg_ops, amc);
}

static void t7_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int i, crtc_index;
	struct am_meson_crtc *amc;

	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope = {0};
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	/* coverity[null_field:SUPPRESS] */
	struct meson_vpu_pipeline *pipeline = postblend->base.pipeline;
	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);
	/* coverity[null_field:SUPPRESS] */
	if (!(pipeline->osd_capability[MESON_OSD1] & BIT(LOCAL_SCALER_SUPPORT))) {
		scope.h_start = mvps->vpp_scope_x;
		scope.v_start = mvps->vpp_scope_y;
		scope.h_end = scope.h_start + mvps->scaler_param[0].output_width - 1;
		scope.v_end = scope.v_start + mvps->scaler_param[0].output_height - 1;
	} else {
		scope.h_start = 0;
		scope.v_start = 0;
		scope.h_end = mvps->osdblend_output_width - 1;
		scope.v_end = mvps->osdblend_output_height - 1;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif

	if (crtc_index == 0) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope);

		if (amc->blank_enable) {
			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg, VPP_NULL);
		} else {
			/*dout switch config*/
			osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
					      VPP_POSTBLEND);
			/*vpp input config*/
			vpp_osd1_preblend_mux_set(vblk, reg_ops,
						  postblend->reg, VPP_NULL);

			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg,
						   VPP_OSD2);
		}

		for (i = 0; i < MESON_MAX_OSDS; i++) {
			if (mvps->plane_info[i].enable &&
			    mvps->plane_info[i].crtc_index == crtc_index) {
				osd_set_vpp_path_default(vblk, reg_ops, i + 1,
							 crtc_index);
			}
		}

		vpp_chk_crc(vblk, reg_ops, amc);
		osd1_blend_premult_set(vblk, reg_ops, reg);
	} else {
		/* 1:vd1-din0, 2:osd1-din1 */

		u32 val, vppx_bld;
		u32 bld_src2_sel = 2;
		u32 scaler_index = 2;
		struct postblend1_reg_s *reg1 = postblend->reg1;

		for (i = 0; i < MESON_MAX_OSDS; i++) {
			if (mvps->plane_info[i].enable &&
			    mvps->plane_info[i].crtc_index == crtc_index) {
				bld_src2_sel = i;
				scaler_index = i;
				break;
			}
		}

		scope.h_start = mvps->plane_info[scaler_index].dst_x;
		scope.h_end = scope.h_start + mvps->scaler_param[scaler_index].output_width - 1;
		scope.v_start = mvps->plane_info[scaler_index].dst_y;
		scope.v_end = scope.v_start + mvps->scaler_param[scaler_index].output_height - 1;

		/* coverity[null_field:SUPPRESS] */
		vpp1_osd1_blend_scope_set(vblk, reg_ops, reg1, scope);

		vppx_bld = reg_ops->rdma_read_reg(reg1->vpp_bld_ctrl);
		if (amc->blank_enable)
			val = (vppx_bld & ~0xf0) | 1 << 31;
		else
			val = vppx_bld | 2 << 4 | 1 << 31;

		if (crtc_index == 1)
			osd_vpp1_bld_ctrl = val | osd_vpp_bld_ctrl_update_mask;
		else if (crtc_index == 2)
			osd_vpp2_bld_ctrl = val | osd_vpp_bld_ctrl_update_mask;
		else
			MESON_DRM_BLOCK("invalid crtc index\n");

		drm_postblend_notify_amvideo();

		if (bld_src2_sel == 2) {
			if (postblend->postblend_path_mask) {
				reg_ops->rdma_write_reg_bits(PATH_START_SEL, crtc_index, 24, 2);
				reg_ops->rdma_write_reg_bits(VIU_OSD3_PATH_CTRL, 1, 2, 1);
				reg_ops->rdma_write_reg_bits(VIU_OSD3_PATH_CTRL, 0x1, 4, 1);
			} else {
				reg_ops->rdma_write_reg(VPP_OSD3_SCALE_CTRL, 0x7);
			}
		} else if (bld_src2_sel == 3) {
			reg_ops->rdma_write_reg(VPP_OSD4_SCALE_CTRL, 0x7);
		} else {
			MESON_DRM_BLOCK("invalid src2_sel %d\n", bld_src2_sel);
		}
	}

	MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
		  scope.h_start, scope.h_end, scope.v_start, scope.v_end);
}

static void a9_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int i, crtc_index;
	struct am_meson_crtc *amc;

	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope = {0};
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);
	scope.h_start = mvps->vpp_scope_x;
	scope.v_start = mvps->vpp_scope_y;
	scope.h_end = scope.h_start + mvps->osdblend_output_width - 1;
	scope.v_end = scope.v_start + mvps->osdblend_output_height - 1;

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif

	if (crtc_index == 0) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope);

		if (amc->blank_enable) {
			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg, VPP_NULL);
		} else {
			/*dout switch config*/
			osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
					      VPP_POSTBLEND);
			/*vpp input config*/
			vpp_osd1_preblend_mux_set(vblk, reg_ops,
						  postblend->reg, VPP_NULL);

			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg,
						   VPP_OSD2);
		}

		for (i = 0; i < MESON_MAX_OSDS; i++) {
			if (mvps->plane_info[i].enable &&
			    mvps->plane_info[i].crtc_index == crtc_index) {
				osd_set_vpp_path_default(vblk, reg_ops, i + 1,
							 crtc_index);
			}
		}

		vpp_chk_crc(vblk, reg_ops, amc);
		osd1_blend_premult_set(vblk, reg_ops, reg);
	} else {
		/* 1:vd1-din0, 2:osd1-din1 */

		u32 bld_src2_sel = 2;
		u32 scaler_index = 2;
		struct postblend1_reg_s *reg1 = postblend->reg1;

		for (i = 0; i < MESON_MAX_OSDS; i++) {
			if (mvps->plane_info[i].enable &&
			    mvps->plane_info[i].crtc_index == crtc_index) {
				bld_src2_sel = i;
				scaler_index = i;
				break;
			}
		}

		scope.h_start = mvps->plane_info[scaler_index].dst_x;
		scope.h_end = scope.h_start + mvps->scaler_param[scaler_index].output_width - 1;
		scope.v_start = mvps->plane_info[scaler_index].dst_y;
		scope.v_end = scope.v_start + mvps->scaler_param[scaler_index].output_height - 1;

		/* coverity[null_field:SUPPRESS] */
		vpp1_osd1_blend_scope_set(vblk, reg_ops, reg1, scope);
		if (amc->blank_enable)
			reg_ops->rdma_write_reg_bits(A9_VPP1_OSD1_BLEND_SRC_CTRL, 0x0, 0, 4);
		else
			reg_ops->rdma_write_reg_bits(A9_VPP1_OSD1_BLEND_SRC_CTRL, 0x2, 0, 4);

		if (bld_src2_sel == 1) {
			if (postblend->postblend_path_mask) {
				//crtc_index=1
				reg_ops->rdma_write_reg_bits(OSD2_FIELD_SEL, crtc_index, 0, 2);
				meson_drm_shadow_update_bits(reg_ops,
					    VIU_OSD2_PATH_CTRL,
					    BIT(4),
					    BIT(4));
				reg_ops->rdma_write_reg_bits(OSD2_PATH_MISC_CTRL, 0x3, 0, 4);
			}
		} else if (bld_src2_sel == 2) {
			if (postblend->postblend_path_mask) {
				reg_ops->rdma_write_reg_bits(OSD3_FIELD_SEL, crtc_index, 0, 2);
				meson_drm_shadow_update_bits(reg_ops,
					    VIU_OSD3_PATH_CTRL,
					    BIT(4),
					    BIT(4));
				reg_ops->rdma_write_reg_bits(OSD3_PATH_MISC_CTRL, 0x3, 0, 4);
			} else {
				reg_ops->rdma_write_reg(VPP_OSD3_SCALE_CTRL, 0x7);
			}
		} else if (bld_src2_sel == 3) {
			reg_ops->rdma_write_reg(VPP_OSD4_SCALE_CTRL, 0x7);
		} else {
			MESON_DRM_BLOCK("invalid src2_sel %d\n", bld_src2_sel);
		}
	}

	MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
		  scope.h_start, scope.h_end, scope.v_start, scope.v_end);
}

static void a10_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int i, crtc_index;
	struct am_meson_crtc *amc;

	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope;
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * The OSD update dispatch checks block->pipeline, its priv and ops,
	 * and state->sub->reg_ops before calling update_state. This helper
	 * uses those same objects without replacing their members.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	crtc_index = vblk->index;
	/*
	 * The OSD update dispatch checks block->pipeline, its priv and ops,
	 * and state->sub->reg_ops before calling update_state. This helper
	 * uses those same objects without replacing their members.
	 */
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];

	/*
	 * The OSD update dispatch checks block->pipeline, its priv and ops,
	 * and state->sub->reg_ops before calling update_state. This helper
	 * uses those same objects without replacing their members.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/*
		 * The OSD update dispatch checks block->pipeline, its priv and ops,
		 * and state->sub->reg_ops before calling update_state. This helper
		 * uses those same objects without replacing their members.
		 */
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);
	scope.h_start = mvps->vpp_scope_x;
	scope.v_start = mvps->vpp_scope_y;
	scope.h_end = scope.h_start + mvps->osdblend_output_width - 1;
	scope.v_end = scope.v_start + mvps->osdblend_output_height - 1;

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif

	if (crtc_index == 0) {
		vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope);

		if (amc->blank_enable) {
			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg, VPP_NULL);
		} else {
			/*dout switch config*/
			osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
					      VPP_POSTBLEND);
			/*vpp input config*/
			vpp_osd1_preblend_mux_set(vblk, reg_ops,
						  postblend->reg, VPP_NULL);

			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg,
						   VPP_OSD2);
		}

		for (i = 0; i < MESON_MAX_OSDS; i++) {
			if (mvps->plane_info[i].enable &&
			    mvps->plane_info[i].crtc_index == crtc_index) {
				osd_set_vpp_path_default(vblk, reg_ops, i + 1,
							 crtc_index);
			}
		}

		vpp_chk_crc(vblk, reg_ops, amc);
		osd1_blend_premult_set(vblk, reg_ops, reg);
	} else {
		/* 1:vd1-din0, 2:osd1-din1 */

		u32 bld_src2_sel = 2;
		u32 scaler_index = 2;
		struct postblend1_reg_s *reg1 = postblend->reg1;

		for (i = 0; i < MESON_MAX_OSDS; i++) {
			if (mvps->plane_info[i].enable &&
			    mvps->plane_info[i].crtc_index == crtc_index) {
				bld_src2_sel = i;
				scaler_index = i;
				break;
			}
		}

		scope.h_start = mvps->plane_info[scaler_index].dst_x;
		scope.h_end = scope.h_start + mvps->scaler_param[scaler_index].output_width - 1;
		scope.v_start = mvps->plane_info[scaler_index].dst_y;
		scope.v_end = scope.v_start + mvps->scaler_param[scaler_index].output_height - 1;

		vpp1_osd1_blend_scope_set(vblk, reg_ops, reg1, scope);
		reg_ops->rdma_write_reg_bits(A9_VPP1_OSD1_BLEND_SRC_CTRL, 0x2, 0, 4);

		if (bld_src2_sel == 1) {
			if (postblend->postblend_path_mask) {
				//crtc_index=1
				reg_ops->rdma_write_reg_bits(OSD2_FIELD_SEL, crtc_index, 0, 2);
				reg_ops->rdma_write_reg_bits(VIU_OSD2_PATH_CTRL, 0x1, 4, 1);
				reg_ops->rdma_write_reg_bits(OSD2_PATH_MISC_CTRL, 0, 0, 4);
				reg_ops->rdma_write_reg_bits(OSD3_PATH_MISC_CTRL, 0x2, 0, 4);
			}
		} else {
			MESON_DRM_BLOCK("invalid src2_sel %d\n", bld_src2_sel);
		}
	}

	MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
		  scope.h_start, scope.h_end, scope.v_start, scope.v_end);
}

static void t6d_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int crtc_index;
	struct am_meson_crtc *amc;

	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	struct osd_scope_s scope = {0};
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct meson_vpu_pipeline *pipeline = postblend->base.pipeline;
	struct postblend_reg_s *reg = postblend->reg;
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	u32 *crtcmask_osd;

	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	if (!amc || !amc->priv)
		return;
	crtcmask_osd = amc->priv->of_conf.crtcmask_osd;

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	/* coverity[null_field:SUPPRESS] */
	if (!(pipeline->osd_capability[MESON_OSD1] & BIT(LOCAL_SCALER_SUPPORT))) {
		scope.h_start = mvps->vpp_scope_x;
		scope.v_start = mvps->vpp_scope_y;
		scope.h_end = scope.h_start + mvps->scaler_param[0].output_width - 1;
		scope.v_end = scope.v_start + mvps->scaler_param[0].output_height - 1;
	} else {
		scope.h_start = 0;
		scope.v_start = 0;
		scope.h_end = mvps->osdblend_output_width - 1;
		scope.v_end = mvps->osdblend_output_height - 1;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif
	if (crtc_index == 0) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope);

		if (amc->blank_enable) {
			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg, VPP_NULL);
		} else {
			/*dout switch config*/
			osd1_blend_switch_set(vblk, reg_ops, postblend->reg,
					      VPP_POSTBLEND);
			/*vpp input config*/
			vpp_osd1_preblend_mux_set(vblk, reg_ops,
						  postblend->reg, VPP_NULL);

			vpp_osd1_postblend_mux_set(vblk, reg_ops,
						   postblend->reg,
						   VPP_OSD2);
		}

		vpp_chk_crc(vblk, reg_ops, amc);
		osd1_blend_premult_set(vblk, reg_ops, reg);
	} else {
		/*keystone disable osd2 postmatrix*/
		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg(OSD2_HDR2_MATRIXI_EN_CTRL, 0);
		MESON_DRM_BLOCK("%s keystone vpp2.\n", postblend->base.name);
	}

	MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
		  scope.h_start, scope.h_end, scope.v_start, scope.v_end);
}

static void s5_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int crtc_index, vpp_osd1_mux;
	struct am_meson_crtc *amc;
	struct am_meson_crtc_state *meson_crtc_state;

	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope = {0};
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	meson_crtc_state = to_am_meson_crtc_state(amc->base.state);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);

	scope.h_start = 0;
	scope.v_start = 0;
	if (mvps->more_4k) {
		scope.h_end = mvps->blend_dout_hsize[0] * 2 - 1;
		scope.v_end = mvps->blend_dout_vsize[0] * 2 - 1;
	} else {
		scope.h_end = mvps->blend_dout_hsize[0] - 1;
		scope.v_end = mvps->blend_dout_vsize[0] - 1;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif

	/* coverity[null_field:SUPPRESS] */
	vpp_osd1_blend_scope_set(vblk, reg_ops, reg, scope);

	if (amc->blank_enable) {
		vpp_osd1_postblend_5mux_set(vblk, reg_ops, reg, VPP_NULL);
	} else {
		vpp_osd1_mux = VPP_5MUX_OSD1;
		vpp_osd1_postblend_5mux_set(vblk, reg_ops, reg, vpp_osd1_mux);
	}

	osd1_blend_premult_set(vblk, reg_ops, reg);
	reg_ops->rdma_write_reg_bits(VPP_POSTBLND_CTRL_S5, 1, 8, 1);

	MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
		  scope.h_start, scope.h_end, scope.v_start, scope.v_end);
}

static void t3x_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int crtc_index, vpp_osd1_mux;
	struct am_meson_crtc *amc;
	struct am_meson_crtc_state *meson_crtc_state;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope = {0};
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	crtc_index = vblk->index;
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	meson_crtc_state = to_am_meson_crtc_state(amc->base.state);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_config(OSD_MODULE, mvps->sec_src, crtc_index);
#endif

	if (crtc_index == 0) {
		scope.h_start = 0;
		scope.v_start = 0;
		if (mvps->more_4k) {
			scope.h_end = mvps->blend_dout_hsize[0] * 2 - 1;
			scope.v_end = mvps->blend_dout_vsize[0] * 2 - 1;
		} else {
			scope.h_end = mvps->blend_dout_hsize[0] - 1;
			scope.v_end = mvps->blend_dout_vsize[0] - 1;
		}

		memcpy(&vpp_osd1_scope, &scope, sizeof(struct osd_scope_s));

		if (amc->blank_enable) {
			/* coverity[null_field:SUPPRESS] */
			vpp_osd1_postblend_5mux_set(vblk, reg_ops, reg, VPP_NULL);
		} else {
			vpp_osd1_mux = VPP_5MUX_OSD1;
			/* coverity[null_field:SUPPRESS] */
			vpp_osd1_postblend_5mux_set(vblk, reg_ops, reg, vpp_osd1_mux);
		}

		osd1_blend_premult_set(vblk, reg_ops, reg);
		reg_ops->rdma_write_reg_bits(VPP_POSTBLND_CTRL_S5, 1, 8, 1);

		MESON_DRM_BLOCK("scope h/v start/end [%d,%d,%d,%d].\n",
			scope.h_start, scope.h_end, scope.v_start, scope.v_end);
	}
	if (crtc_index == 1) {
		u32 val, vpp1_bld;
		/* 1:vd1-din0, 2:osd1-din1*/
		scope.h_start = mvps->plane_info[2].dst_x;
		scope.h_end = scope.h_start + mvps->scaler_param[2].output_width - 1;
		scope.v_start = mvps->plane_info[2].dst_y;
		scope.v_end = scope.v_start + mvps->scaler_param[2].output_height - 1;
		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg_bits(VIU_MODE_CTRL, 1, 1, 1);
		reg_ops->rdma_write_reg(VPP1_OSD3_BLD_H_SCOPE,
					(scope.h_start << 16) | scope.h_end);
		reg_ops->rdma_write_reg(VPP1_OSD3_BLD_V_SCOPE,
					(scope.v_start << 16) | scope.v_end);

		vpp1_bld = reg_ops->rdma_read_reg(VPP1_BLD_CTRL_T3X);
		if (amc->blank_enable)
			val = (vpp1_bld & ~0xf0) | 1 << 31;
		else
			val = (vpp1_bld & (3 << 29)) | 1 << 31 | 2 << 4 | 1 << 29;

		osd_vpp1_bld_ctrl = val | osd_vpp_bld_ctrl_update_mask;
		drm_postblend_notify_amvideo();
		MESON_DRM_BLOCK("notify dv osd_vpp1_bld_ctrl = %d\n",
						osd_vpp1_bld_ctrl);
	}
}

static void c5_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct osd_scope_s scope = {0};
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	MESON_DRM_BLOCK("%s set_state called.\n", postblend->base.name);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	scope.h_start = mvps->plane_info[MESON_OSD1].dst_x;
	scope.v_start = mvps->plane_info[MESON_OSD1].dst_y;
	scope.h_end = scope.h_start + mvps->scaler_param[0].output_width - 1;
	scope.v_end = scope.v_start + mvps->scaler_param[0].output_height - 1;

	/* scope size */
	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg(reg->vpp_osd1_bld_h_scope,
				(scope.h_end << 16) | scope.h_start);
	reg_ops->rdma_write_reg(reg->vpp_osd1_bld_v_scope,
				(scope.v_end << 16) | scope.v_start);
	/* premult en */
	//reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, 1, 1, 1);
	/* osd enable */
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, 1, 0, 1);

	MESON_DRM_BLOCK("postblend set state done!\n");
}
#endif

static void postblend_hw_enable(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	MESON_DRM_BLOCK("%s enable called.\n", postblend->base.name);
}

static void postblend_hw_disable(struct meson_vpu_block *vblk,
				 struct meson_vpu_sub_pipeline *sub_pipeline)
{
	u32 vppx_bld;
	int crtc_index = vblk->index;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct postblend1_reg_s *reg1 = postblend->reg1;
	struct meson_vpu_sub_pipeline_state *mvsps;

	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
	 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before
	 * disable. This callback uses those same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	mvsps = priv_to_sub_pipeline_state(sub_pipeline->obj.state);

	if (vblk->index == 0) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_postblend_mux_set(vblk, sub_pipeline->reg_ops, postblend->reg, VPP_NULL);
	} else if (vblk->index == 1 || vblk->index == 2) {
		vppx_bld = meson_drm_read_reg(reg1->vpp_bld_ctrl);
		vppx_bld = vppx_bld & 0xffffff0f;
		if (crtc_index == 1)
			osd_vpp1_bld_ctrl = vppx_bld | osd_vpp_bld_ctrl_update_mask;
		else if (crtc_index == 2)
			osd_vpp2_bld_ctrl = vppx_bld | osd_vpp_bld_ctrl_update_mask;
		else
			MESON_DRM_BLOCK("invalid crtc index\n");

		drm_postblend_notify_amvideo();
		/* coverity[null_field:SUPPRESS] */
		if (mvsps->vsync_enabled)
			/* coverity[null_field:SUPPRESS] */
			drm_wait_one_vblank(sub_pipeline->pipeline->priv->drm, crtc_index);
		else
			MESON_DRM_BLOCK("vsync disabled %s do not wait vblank.\n",
				postblend->base.name);
	}

	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}

static void a9_postblend_hw_disable(struct meson_vpu_block *vblk,
				 struct meson_vpu_sub_pipeline *sub_pipeline)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	if (vblk->index == 0) {
		/*
		 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
		 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before
		 * disable. This callback uses those same checked objects.
		 */
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_postblend_mux_set(vblk, sub_pipeline->reg_ops, postblend->reg, VPP_NULL);
	} else if (vblk->index == 1) {
		/* coverity[null_field:SUPPRESS] */
		sub_pipeline->reg_ops->rdma_write_reg_bits(A9_VPP1_OSD1_BLEND_SRC_CTRL,
						0x0, 0, 5);
		/*When there is only one OSD on vpp1, disable OSD2 blending*/
		if (vblk->avail_inputs == 1)
			/* coverity[null_field:SUPPRESS] */
			sub_pipeline->reg_ops->rdma_write_reg(VPP1_OSD2_BLEND_SRC_CTRL, 0);
	}

	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT

#define MATRIX_5x3_COEF_SIZE 24

static int RGB709_to_YUV709l_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	186, 627, 63,
	-102, -344, 448,
	448, -406, -40,
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

/* color conversion of viu2 on sm1, g12b */
static void set_viu2_osd_matrix_rgb2yuv(bool on)
{
	int *m = RGB709_to_YUV709l_coeff;

	/* RGB -> 709 limit */
	/* VPP WRAP OSD3 matrix */
	meson_drm_write_reg(VIU2_OSD1_MATRIX_PRE_OFFSET0_1,
			((m[0] & 0xfff) << 16) | (m[1] & 0xfff));
	meson_drm_write_reg(VIU2_OSD1_MATRIX_PRE_OFFSET2,
			m[2] & 0xfff);
	meson_drm_write_reg(VIU2_OSD1_MATRIX_COEF00_01,
			((m[3] & 0x1fff) << 16) | (m[4] & 0x1fff));
	meson_drm_write_reg(VIU2_OSD1_MATRIX_COEF02_10,
			((m[5]  & 0x1fff) << 16) | (m[6] & 0x1fff));
	meson_drm_write_reg(VIU2_OSD1_MATRIX_COEF11_12,
			((m[7] & 0x1fff) << 16) | (m[8] & 0x1fff));
	meson_drm_write_reg(VIU2_OSD1_MATRIX_COEF20_21,
			((m[9] & 0x1fff) << 16) | (m[10] & 0x1fff));
	meson_drm_write_reg(VIU2_OSD1_MATRIX_COEF22,
			m[11] & 0x1fff);

	meson_drm_write_reg(VIU2_OSD1_MATRIX_OFFSET0_1,
			((m[18] & 0xfff) << 16) | (m[19] & 0xfff));
	meson_drm_write_reg(VIU2_OSD1_MATRIX_OFFSET2,
			m[20] & 0xfff);

	meson_drm_write_reg_bits(VIU2_OSD1_MATRIX_EN_CTRL, on, 0, 1);
}

static void g12b_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int crtc_index;
	enum vmode_e mode;

	crtc_index = vblk->index;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	mode = state->sub->vmode;
	mode &= VMODE_MODE_BIT_MASK;

	postblend_set_state(vblk, state, old_state, mvps);

	/* viu2 on g12b or sm1 */
	if (crtc_index == VPP1) {
		if (mode == VMODE_HDMI)
			set_viu2_osd_matrix_rgb2yuv(true);
		else
			set_viu2_osd_matrix_rgb2yuv(false);
	}

	MESON_DRM_BLOCK("g12b postblend set state done!\n");
}

static void s6_postblend_set_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
				struct meson_vpu_block_state *old_state,
				struct meson_vpu_sub_pipeline_state *mvps)
{
	int crtc_index;
	enum vmode_e mode;

	crtc_index = vblk->index;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	mode = state->sub->vmode;
	mode &= VMODE_MODE_BIT_MASK;

	if (crtc_index == VPP1) {
		if (mode == VMODE_HDMI)
			set_viu2_osd_matrix_rgb2yuv(true);
		else
			set_viu2_osd_matrix_rgb2yuv(false);
		return;
	}

	postblend_set_state(vblk, state, old_state, mvps);

	MESON_DRM_BLOCK("s6 postblend set state done!\n");
}

static void g12b_postblend_hw_disable(struct meson_vpu_block *vblk,
		struct meson_vpu_sub_pipeline *sub_pipeline)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	if (vblk->index == 0)
		/*
		 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
		 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before
		 * disable. This callback uses those same checked objects.
		 */
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_postblend_mux_set(vblk, sub_pipeline->reg_ops, postblend->reg, VPP_NULL);

	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}

static void txhd2_postblend_hw_disable(struct meson_vpu_block *vblk,
		struct meson_vpu_sub_pipeline *sub_pipeline)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
	 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before disable.
	 * This callback uses those same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = sub_pipeline->reg_ops;
	/* coverity[null_field:SUPPRESS] */
	u32 project_en = reg_ops->rdma_read_reg(VPP_PROJECTOR) & (1 << 27);

	if (vblk->index == 0) {
		vpp_osd1_postblend_mux_set(vblk, reg_ops, postblend->reg, VPP_NULL);
		if (!project_en)
			vpp_osd2_postblend_mux_set(vblk, reg_ops, postblend->reg, VPP_NULL);
	}

	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}

static void s5_postblend_hw_disable(struct meson_vpu_block *vblk,
				    struct meson_vpu_sub_pipeline *sub_pipeline)
{
	u32 vpp1_bld;
	int crtc_index = vblk->index;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct meson_vpu_sub_pipeline_state *mvsps;

	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
	 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before
	 * disable. This callback uses those same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	mvsps = priv_to_sub_pipeline_state(sub_pipeline->obj.state);

	if (crtc_index == 0) {
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_postblend_5mux_set(vblk, sub_pipeline->reg_ops, postblend->reg, VPP_NULL);
	} else if (crtc_index == 1) {
		vpp1_bld = meson_drm_read_reg(VPP1_BLD_CTRL_T3X);
		vpp1_bld = vpp1_bld & 0xffffff0f;
		osd_vpp1_bld_ctrl = vpp1_bld | osd_vpp_bld_ctrl_update_mask;
		drm_postblend_notify_amvideo();
		/* coverity[null_field:SUPPRESS] */
		if (mvsps->vsync_enabled)
			/* coverity[null_field:SUPPRESS] */
			drm_wait_one_vblank(vblk->pipeline->priv->drm, crtc_index);
		else
			MESON_DRM_BLOCK("vsync disabled %s do not wait vblank.\n",
				postblend->base.name);
	}
	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}

static void s6_postblend_hw_disable(struct meson_vpu_block *vblk,
				 struct meson_vpu_sub_pipeline *sub_pipeline)
{
//	u32 vppx_bld;
//	int crtc_index = vblk->index;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
//	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
//	struct postblend1_reg_s *reg1 = postblend->reg1;

	if (vblk->index == 0) {
		/*
		 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
		 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before
		 * disable. This callback uses those same checked objects.
		 */
		/* coverity[null_field:SUPPRESS] */
		vpp_osd1_postblend_mux_set(vblk, sub_pipeline->reg_ops, postblend->reg, VPP_NULL);
	} else if (vblk->index == 1 || vblk->index == 2) {
//		vppx_bld = reg_ops->rdma_read_reg(reg1->vpp_bld_ctrl);
//		vppx_bld = vppx_bld & 0xffffff0f;
//		if (crtc_index == 1) {
//			reg_ops->rdma_write_reg(reg1->vpp_bld_ctrl, vppx_bld);
//			osd_vpp1_bld_ctrl = vppx_bld | osd_vpp_bld_ctrl_update_mask;
//		} else if (crtc_index == 2) {
//			osd_vpp2_bld_ctrl = vppx_bld | osd_vpp_bld_ctrl_update_mask;
//		} else {
//			MESON_DRM_BLOCK("invalid crtc index\n");
//		}
//
//		drm_postblend_notify_amvideo();
	}

	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}

static void c5_postblend_hw_disable(struct meson_vpu_block *vblk,
		struct meson_vpu_sub_pipeline *sub_pipeline)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct postblend_reg_s *reg = postblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() check the block
	 * pipeline/priv and sub_pipeline->reg_ops/obj.state/pipeline/priv before disable.
	 * This callback uses those same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = sub_pipeline->reg_ops;

	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg_bits(reg->osd1_blend_src_ctrl, 0, 0, 1);

	MESON_DRM_BLOCK("%s disable called.\n", postblend->base.name);
}
#endif

static void postblend_dump_register(struct drm_printer *p,
						struct meson_vpu_block *vblk)
{
	u32 value, reg_addr;
	struct meson_vpu_postblend *postblend;
	struct postblend_reg_s *reg;

	postblend = to_postblend_block(vblk);
	reg = postblend->reg;

	reg_addr = reg->osd1_blend_src_ctrl;
	value = meson_drm_read_reg(reg->osd1_blend_src_ctrl);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD1_BLEND_SRC_CTRL",
		reg_addr, value);

	reg_addr = reg->osd2_blend_src_ctrl;
	value = meson_drm_read_reg(reg->osd2_blend_src_ctrl);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD2_BLEND_SRC_CTRL",
		reg_addr, value);

	reg_addr = reg->vd1_blend_src_ctrl;
	value = meson_drm_read_reg(reg->vd1_blend_src_ctrl);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VD1_BLEND_SRC_CTRL",
		reg_addr, value);

	reg_addr = reg->vd2_blend_src_ctrl;
	value = meson_drm_read_reg(reg->vd2_blend_src_ctrl);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VD2_BLEND_SRC_CTRL",
		reg_addr, value);

	reg_addr = reg->vpp_osd1_in_size;
	value = meson_drm_read_reg(reg->vpp_osd1_in_size);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_IN_SIZE:",
		reg_addr, value);

	reg_addr = reg->vpp_osd1_bld_h_scope;
	value = meson_drm_read_reg(reg->vpp_osd1_bld_h_scope);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_BLD_H_SCOPE",
		reg_addr, value);

	reg_addr = reg->vpp_osd1_bld_v_scope;
	value = meson_drm_read_reg(reg->vpp_osd1_bld_v_scope);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_BLD_V_SCOPE",
		reg_addr, value);

	reg_addr = reg->vpp_osd2_bld_h_scope;
	value = meson_drm_read_reg(reg->vpp_osd2_bld_h_scope);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD2_BLD_H_SCOPE",
		reg_addr, value);

	reg_addr = reg->vpp_osd2_bld_v_scope;
	value = meson_drm_read_reg(reg->vpp_osd2_bld_v_scope);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD2_BLD_V_SCOPE",
		reg_addr, value);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void t7_postblend_dump_register(struct drm_printer *p,
							struct meson_vpu_block *vblk)
{
	u32 value, reg_addr;
	struct meson_vpu_postblend *postblend;
	struct postblend_reg_s *reg;

	postblend = to_postblend_block(vblk);
	if (vblk->index == 0) {
		reg = postblend->reg;

		reg_addr = reg->osd1_blend_src_ctrl;
		value = meson_drm_read_reg(reg->osd1_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD1_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->osd2_blend_src_ctrl;
		value = meson_drm_read_reg(reg->osd2_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD2_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->vd1_blend_src_ctrl;
		value = meson_drm_read_reg(reg->vd1_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VD1_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->vd2_blend_src_ctrl;
		value = meson_drm_read_reg(reg->vd2_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VD2_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->vpp_osd1_in_size;
		value = meson_drm_read_reg(reg->vpp_osd1_in_size);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_IN_SIZE:",
			reg_addr, value);

		reg_addr = reg->vpp_osd1_bld_h_scope;
		value = meson_drm_read_reg(reg->vpp_osd1_bld_h_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_BLD_H_SCOPE",
			reg_addr, value);

		reg_addr = reg->vpp_osd1_bld_v_scope;
		value = meson_drm_read_reg(reg->vpp_osd1_bld_v_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_BLD_V_SCOPE",
			reg_addr, value);

		reg_addr = reg->vpp_osd2_bld_h_scope;
		value = meson_drm_read_reg(reg->vpp_osd2_bld_h_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD2_BLD_H_SCOPE",
			reg_addr, value);

		reg_addr = reg->vpp_osd2_bld_v_scope;
		value = meson_drm_read_reg(reg->vpp_osd2_bld_v_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD2_BLD_V_SCOPE",
			reg_addr, value);
	} else if (vblk->index == 1) {
		reg_addr = VPP1_BLD_DIN0_HSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN0_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN0_HSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN0_VSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN0_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN0_VSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN1_HSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN1_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN1_HSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN1_VSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN1_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN1_VSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN2_HSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN2_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN2_HSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN2_VSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN2_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN2_VSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_CTRL;
		value = meson_drm_read_reg(VPP1_BLD_CTRL);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_CTRL",
			reg_addr, value);

		reg_addr = VPP1_BLD_OUT_SIZE;
		value = meson_drm_read_reg(VPP1_BLD_OUT_SIZE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_OUT_SIZE",
			reg_addr, value);

		reg_addr = VPP1_BLEND_BLEND_DUMMY_DATA;
		value = meson_drm_read_reg(VPP1_BLEND_BLEND_DUMMY_DATA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VPP1_BLEND_BLEND_DUMMY_DATA", reg_addr, value);

		reg_addr = VPP1_BLEND_DUMMY_ALPHA;
		value = meson_drm_read_reg(VPP1_BLEND_DUMMY_ALPHA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLEND_DUMMY_ALPHA",
			reg_addr, value);
	} else if (vblk->index == 2) {
		reg_addr = VPP2_BLD_DIN0_HSCOPE;
		value = meson_drm_read_reg(VPP2_BLD_DIN0_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_DIN0_HSCOPE",
			reg_addr, value);

		reg_addr = VPP2_BLD_DIN0_VSCOPE;
		value = meson_drm_read_reg(VPP2_BLD_DIN0_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_DIN0_VSCOPE",
			reg_addr, value);

		reg_addr = VPP2_BLD_DIN1_HSCOPE;
		value = meson_drm_read_reg(VPP2_BLD_DIN1_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_DIN1_HSCOPE",
			reg_addr, value);

		reg_addr = VPP2_BLD_DIN1_VSCOPE;
		value = meson_drm_read_reg(VPP2_BLD_DIN1_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_DIN1_VSCOPE",
			reg_addr, value);

		reg_addr = VPP2_BLD_DIN2_HSCOPE;
		value = meson_drm_read_reg(VPP2_BLD_DIN2_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_DIN2_HSCOPE",
			reg_addr, value);

		reg_addr = VPP2_BLD_DIN2_VSCOPE;
		value = meson_drm_read_reg(VPP2_BLD_DIN2_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_DIN2_VSCOPE",
			reg_addr, value);

		reg_addr = VPP2_BLD_CTRL;
		value = meson_drm_read_reg(VPP2_BLD_CTRL);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_CTRL",
			reg_addr, value);

		reg_addr = VPP2_BLD_OUT_SIZE;
		value = meson_drm_read_reg(VPP2_BLD_OUT_SIZE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLD_OUT_SIZE",
			reg_addr, value);

		reg_addr = VPP2_BLEND_BLEND_DUMMY_DATA;
		value = meson_drm_read_reg(VPP2_BLEND_BLEND_DUMMY_DATA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VPP2_BLEND_BLEND_DUMMY_DATA", reg_addr, value);

		reg_addr = VPP2_BLEND_DUMMY_ALPHA;
		value = meson_drm_read_reg(VPP2_BLEND_DUMMY_ALPHA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP2_BLEND_DUMMY_ALPHA",
			reg_addr, value);
	}
}

static void a9_postblend_dump_register(struct drm_printer *p,
							struct meson_vpu_block *vblk)
{
	u32 value, reg_addr;
	struct meson_vpu_postblend *postblend;
	struct postblend_reg_s *reg;

	postblend = to_postblend_block(vblk);
	if (vblk->index == 0) {
		reg = postblend->reg;

		reg_addr = reg->osd1_blend_src_ctrl;
		value = meson_drm_read_reg(reg->osd1_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD1_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->osd2_blend_src_ctrl;
		value = meson_drm_read_reg(reg->osd2_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD2_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->vd1_blend_src_ctrl;
		value = meson_drm_read_reg(reg->vd1_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VD1_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->vd2_blend_src_ctrl;
		value = meson_drm_read_reg(reg->vd2_blend_src_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VD2_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = reg->vpp_osd1_in_size;
		value = meson_drm_read_reg(reg->vpp_osd1_in_size);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_IN_SIZE:",
			reg_addr, value);

		reg_addr = reg->vpp_osd1_bld_h_scope;
		value = meson_drm_read_reg(reg->vpp_osd1_bld_h_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_BLD_H_SCOPE",
			reg_addr, value);

		reg_addr = reg->vpp_osd1_bld_v_scope;
		value = meson_drm_read_reg(reg->vpp_osd1_bld_v_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD1_BLD_V_SCOPE",
			reg_addr, value);

		reg_addr = reg->vpp_osd2_bld_h_scope;
		value = meson_drm_read_reg(reg->vpp_osd2_bld_h_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD2_BLD_H_SCOPE",
			reg_addr, value);

		reg_addr = reg->vpp_osd2_bld_v_scope;
		value = meson_drm_read_reg(reg->vpp_osd2_bld_v_scope);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP_OSD2_BLD_V_SCOPE",
			reg_addr, value);
	} else if (vblk->index == 1) {
		reg_addr = VPP1_BLD_DIN0_HSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN0_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN0_HSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN0_VSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN0_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN0_VSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN1_HSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN1_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN1_HSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN1_VSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN1_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN1_VSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN2_HSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN2_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN2_HSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_DIN2_VSCOPE;
		value = meson_drm_read_reg(VPP1_BLD_DIN2_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_DIN2_VSCOPE",
			reg_addr, value);

		reg_addr = VPP1_BLD_CTRL;
		value = meson_drm_read_reg(VPP1_BLD_CTRL);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_CTRL",
			reg_addr, value);

		//new add
		reg_addr = A9_VPP1_OSD1_BLEND_SRC_CTRL;
		value = meson_drm_read_reg(A9_VPP1_OSD1_BLEND_SRC_CTRL);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_OSD1_BLEND_SRC_CTRL",
			reg_addr, value);

		reg_addr = VPP1_BLD_OUT_SIZE;
		value = meson_drm_read_reg(VPP1_BLD_OUT_SIZE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLD_OUT_SIZE",
			reg_addr, value);

		reg_addr = VPP1_BLEND_BLEND_DUMMY_DATA;
		value = meson_drm_read_reg(VPP1_BLEND_BLEND_DUMMY_DATA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VPP1_BLEND_BLEND_DUMMY_DATA", reg_addr, value);

		reg_addr = VPP1_BLEND_DUMMY_ALPHA;
		value = meson_drm_read_reg(VPP1_BLEND_DUMMY_ALPHA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VPP1_BLEND_DUMMY_ALPHA",
			reg_addr, value);
	}

	drm_printf(p, "************GLOBAL REG****************\n");
	reg_addr = VIU_OSD1_PATH_CTRL;
	value = meson_drm_read_reg(VIU_OSD1_PATH_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VIU_OSD1_PATH_CTRL",
		reg_addr, value);

	reg_addr = VIU_OSD2_PATH_CTRL;
	value = meson_drm_read_reg(VIU_OSD2_PATH_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VIU_OSD2_PATH_CTRL",
		reg_addr, value);

	reg_addr = VIU_OSD3_PATH_CTRL;
	value = meson_drm_read_reg(VIU_OSD3_PATH_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VIU_OSD3_PATH_CTRL",
		reg_addr, value);

	reg_addr = VIU_OSD4_PATH_CTRL;
	value = meson_drm_read_reg(VIU_OSD4_PATH_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VIU_OSD4_PATH_CTRL",
		reg_addr, value);

	reg_addr = VIU_OSD5_PATH_CTRL;
	value = meson_drm_read_reg(VIU_OSD5_PATH_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VIU_OSD5_PATH_CTRL",
		reg_addr, value);

	reg_addr = OSD1_PATH_MISC_CTRL;
	value = meson_drm_read_reg(OSD1_PATH_MISC_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD1_PATH_MISC_CTRL",
		reg_addr, value);

	reg_addr = OSD2_PATH_MISC_CTRL;
	value = meson_drm_read_reg(OSD2_PATH_MISC_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD2_PATH_MISC_CTRL",
		reg_addr, value);

	reg_addr = OSD3_PATH_MISC_CTRL;
	value = meson_drm_read_reg(OSD3_PATH_MISC_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD3_PATH_MISC_CTRL",
		reg_addr, value);

	reg_addr = OSD4_PATH_MISC_CTRL;
	value = meson_drm_read_reg(OSD4_PATH_MISC_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD4_PATH_MISC_CTRL",
		reg_addr, value);

	reg_addr = OSD5_PATH_MISC_CTRL;
	value = meson_drm_read_reg(OSD5_PATH_MISC_CTRL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD5_PATH_MISC_CTRL",
		reg_addr, value);

	reg_addr = OSD1_FIELD_SEL;
	value = meson_drm_read_reg(OSD1_FIELD_SEL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD1_FIELD_SEL",
		reg_addr, value);

	reg_addr = OSD2_FIELD_SEL;
	value = meson_drm_read_reg(OSD2_FIELD_SEL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD2_FIELD_SEL",
		reg_addr, value);

	reg_addr = OSD3_FIELD_SEL;
	value = meson_drm_read_reg(OSD3_FIELD_SEL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD3_FIELD_SEL",
		reg_addr, value);

	reg_addr = OSD4_FIELD_SEL;
	value = meson_drm_read_reg(OSD4_FIELD_SEL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD4_FIELD_SEL",
		reg_addr, value);

	reg_addr = OSD5_FIELD_SEL;
	value = meson_drm_read_reg(OSD5_FIELD_SEL);
	drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD5_FIELD_SEL",
		reg_addr, value);
}

/*based on crtc index select corresponding rdma handle write method*/
static void fix_vpu_clk2_default_regs(struct meson_vpu_block *vblk,
				 struct rdma_reg_ops *reg_ops, int crtc_index, u32 *crtcmask_osd)
{
	int i;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update()
	 * validate block ops/pipeline/priv, state->sub->reg_ops and
	 * the new pipeline state before update_state/enable. The
	 * update callback forwards these objects through
	 * init_register without replacing them. Derived base members
	 * and local pipeline aliases refer to the same checked
	 * objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct meson_vpu_pipeline *pipeline = postblend->base.pipeline;
	/* add for code format check*/
	u32 scale1_ctl = VPP_OSD1_SCALE_CTRL;
	u32 local_scaler = BIT(LOCAL_SCALER_SUPPORT);

	if (crtc_index == 0) {
		/* default: osd byp dolby */
		reg_ops->rdma_write_reg_bits(MALI_AFBCD_TOP_CTRL, 0x1, 19, 1);
		/* default: osd 12bit path */
		reg_ops->rdma_write_reg_bits(MALI_AFBCD_TOP_CTRL, 0x0, 15, 1);
		reg_ops->rdma_write_reg_bits(MALI_AFBCD_TOP_CTRL, 0x0, 20, 1);
	}

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (crtcmask_osd[i] == crtc_index) {
			/* OSD use the corresponding VPP according to crtcmask_osd */
			osd_set_vpp_path_default(vblk, reg_ops, i + 1, crtcmask_osd[i]);
			if (i == 0) {
				/* coverity[null_field:SUPPRESS] */
				if (pipeline->osd_capability[MESON_OSD1] & local_scaler)
					reg_ops->rdma_write_reg_bits(scale1_ctl, 0x3, 0, 3);
				else
					reg_ops->rdma_write_reg_bits(scale1_ctl, 0x2, 0, 3);
			} else if (i == 1) {
				reg_ops->rdma_write_reg_bits(VPP_OSD2_SCALE_CTRL, 0x3, 0, 3);
			} else if (i == 2) {
				reg_ops->rdma_write_reg_bits(VPP_OSD3_SCALE_CTRL, 0x7, 0, 3);
				reg_ops->rdma_write_reg_bits(MALI_AFBCD1_TOP_CTRL, 0x0, 20, 1);
			} else if (i == 3) {
				reg_ops->rdma_write_reg_bits(VPP_OSD4_SCALE_CTRL, 0x3, 0, 3);
				reg_ops->rdma_write_reg_bits(MALI_AFBCD2_TOP_CTRL, 0x1, 19, 1);
				reg_ops->rdma_write_reg_bits(MALI_AFBCD2_TOP_CTRL, 0x0, 20, 1);
			}
		}
	}
}

static void independ_path_default_regs(struct meson_vpu_block *vblk,
				       struct rdma_reg_ops *reg_ops)
{
	int i;

	/* default: osd1_bld_din_sel -- do not osd_data_byp osd_blend */
	reg_ops->rdma_write_reg_bits(VIU_OSD1_PATH_CTRL, 0x0, 4, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD2_PATH_CTRL, 0x0, 4, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD3_PATH_CTRL, 0x0, 4, 1);

	/* default: osd byp dolby */
	reg_ops->rdma_write_reg_bits(VIU_VD1_PATH_CTRL, 0x1, 16, 1);
	reg_ops->rdma_write_reg_bits(VIU_VD2_PATH_CTRL, 0x1, 16, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD1_PATH_CTRL, 0x1, 16, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD2_PATH_CTRL, 0x1, 16, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD3_PATH_CTRL, 0x1, 16, 1);

	/* default: osd 12bit path */
	reg_ops->rdma_write_reg_bits(VIU_VD1_PATH_CTRL, 0x0, 17, 1);
	reg_ops->rdma_write_reg_bits(VIU_VD2_PATH_CTRL, 0x0, 17, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD1_PATH_CTRL, 0x0, 17, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD2_PATH_CTRL, 0x0, 17, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD3_PATH_CTRL, 0x0, 17, 1);

	/* default setting vpp0_post_go_field */
	for (i = 0; i < MESON_MAX_OSDS; i++)
		osd_set_vpp_path_default(vblk, reg_ops, i + 1, 0);

	/* postblend uses dummy black with limit range YUV */
	reg_ops->rdma_write_reg(VPP_POST_BLEND_BLEND_DUMMY_DATA, 0x108080);
}
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
static void get_postblend_osd1_scope(struct vpp_postblend_scope_s *scope)
{
	scope->h_start = vpp_osd1_scope.h_start;
	scope->v_start = vpp_osd1_scope.v_start;
	scope->h_end = vpp_osd1_scope.h_end;
	scope->v_end = vpp_osd1_scope.v_end;
}
#endif
#endif

static void postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;
	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void txhd2_postblend_register_init(struct meson_vpu_block *vblk,
	struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct rdma_reg_ops *reg_ops;

	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (!vblk->pipeline->subs[VPP0] ||
	    !vblk->pipeline->subs[VPP0]->reg_ops)
		return;

	/* coverity[null_field:SUPPRESS] */
	reg_ops = vblk->pipeline->subs[VPP0]->reg_ops;

	if (vblk->init_done)
		return;

	vpp_osd2_postblend_mux_set(vblk, reg_ops,
					  postblend->reg, VPP_NULL);
	vpp_osd1_preblend_mux_set(vblk, reg_ops,
							  postblend->reg, VPP_NULL);
	osd1_blend_premult_set(vblk, reg_ops, postblend->reg);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void txhd2_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;

	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

static void s7_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;
	DRM_DEBUG("%s hw_init called.\n", postblend->base.name);
}

static void t7_postblend_register_init(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct am_meson_crtc *amc;
	int crtc_index = vblk->index;
	u32 *crtcmask_osd;

	if (vblk->init_done)
		return;

	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	if (!amc || !amc->priv)
		return;
	crtcmask_osd = amc->priv->of_conf.crtcmask_osd;

	if (!postblend->postblend_path_mask)
		/* coverity[null_field:SUPPRESS] */
		fix_vpu_clk2_default_regs(vblk, reg_ops, crtc_index,
					  crtcmask_osd);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void t7_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;
	postblend->reg1 = &postblend1_reg[vblk->index];

	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

static void t3_postblend_register_init(struct meson_vpu_block *vblk,
	struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	int crtc_index = vblk->index;
	struct am_meson_crtc *amc;
	u32 *crtcmask_osd = NULL;

	/* coverity[null_field:SUPPRESS] */
	if (!vblk->pipeline->subs[VPP0] ||
	    !vblk->pipeline->subs[VPP0]->reg_ops)
		return;

	if (vblk->init_done)
		return;

	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	if (!amc || !amc->priv)
		return;
	crtcmask_osd = amc->priv->of_conf.crtcmask_osd;

	/* coverity[null_field:SUPPRESS] */
	independ_path_default_regs(vblk, vblk->pipeline->subs[VPP0]->reg_ops);
	if (!postblend->postblend_path_mask)
		/* coverity[null_field:SUPPRESS] */
		fix_vpu_clk2_default_regs(vblk, reg_ops, crtc_index,
					  crtcmask_osd);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void a9_postblend_register_init(struct meson_vpu_block *vblk,
	struct meson_vpu_block_state *state)
{
	int i;
	u32 reg_val, reg_set = 0, reg_clr = 0;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	int crtc_index = vblk->index;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct am_meson_crtc *amc;
	u32 *crtcmask_osd = NULL;

	if (vblk->init_done)
		return;

	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	if (!amc || !amc->priv)
		return;
	crtcmask_osd = amc->priv->of_conf.crtcmask_osd;

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (crtcmask_osd[i] == crtc_index) {
			if (i == MESON_OSD1) {
				reg_set = BIT(0); /* osd scaler before osdblend */
				reg_clr = (BIT(4)  | /*no bypass osdblend*/
						BIT(12) | /* hdr after osdblend */
						BIT(17)); /* zero-pad the lower bits */

				meson_drm_shadow_update_bits(reg_ops,
					VIU_OSD1_PATH_CTRL,
					reg_set | reg_clr,
					reg_set);
			} else if (i == MESON_OSD2) {
				reg_set = BIT(0)  | /* osd scaler before osdblend */
						BIT(15) | /* bypass hdr */
						BIT(18) | /* osdblend45 to osdblend */
						BIT(19) | /* osd3 hdr */
						BIT(20);  /* osd3 go field */

				reg_clr = BIT(4)  | /* no bypass osdblend */
						BIT(12) | /* hdr after osdblend */
						BIT(16) | /* no bypass osd dolby */
						BIT(17);  /* zero-pad the lower bits */

				meson_drm_shadow_update_bits(reg_ops,
						VIU_OSD2_PATH_CTRL,
						reg_set | reg_clr,
						reg_set);
			} else if (i == MESON_OSD3) {
				if (crtc_index == 0) {
					reg_set = BIT(0);
					reg_clr = BIT(4)  | /* no bypass osdblend */
							BIT(12) | /* hdr after osdblend */
							BIT(17);  /* zero-pad the lower bits */
				} else if (crtc_index == 1) {
					reg_set = BIT(0)  | /* osd scaler before osdblend */
							BIT(12) | /* hdr before osdblend */
							BIT(16);  /* bypass osd dolby */
					reg_clr = BIT(4)  | /* no bypass osdblend */
							BIT(15) | /* no bypass hdr */
							BIT(17);  /* zero-pad the lower bits */
				}

				meson_drm_shadow_update_bits(reg_ops,
						VIU_OSD3_PATH_CTRL,
						reg_set | reg_clr,
						reg_set);
			} else if (i == MESON_OSD4) {
				reg_val = meson_drm_read_reg(VIU_OSD4_PATH_CTRL);
				reg_val = reg_val | BIT(0);  /* osd scaler before osdblend */
				reg_val &= ~(BIT(4)  | /*no bypass osdblend*/
						BIT(12) | /* hdr after osdblend */
						BIT(15) | /* no bypass hdr */
						BIT(16) | /* no bypass osd dolby */
						BIT(17)); /* zero-pad the lower bits */
				/* coverity[null_field:SUPPRESS] */
				reg_ops->rdma_write_reg(VIU_OSD4_PATH_CTRL, reg_val);
			} else if (i == MESON_OSD5) {
				reg_val = meson_drm_read_reg(VIU_OSD5_PATH_CTRL);
				reg_val = reg_val | BIT(0);  /* osd scaler before osdblend */
				reg_val &= ~(BIT(4)  | /*no bypass osdblend*/
						BIT(12) | /* hdr after osdblend */
						BIT(15) | /* no bypass hdr */
						BIT(16) | /* no bypass osd dolby */
						BIT(17) | /* zero-pad the lower bits */
						BIT(18)); /* osdblend45 to osdblend */
				/* coverity[null_field:SUPPRESS] */
				reg_ops->rdma_write_reg(VIU_OSD5_PATH_CTRL, reg_val);
			}
		}
	}

	if (crtc_index == 1) {
		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg(VPP1_OSD2_BLEND_SRC_CTRL, 0);
		reg_ops->rdma_write_reg(A9_VPP1_BLEND_DUMMY_ALPHA, 0x10080100);
	}

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void a10_postblend_register_init(struct meson_vpu_block *vblk,
	struct meson_vpu_block_state *state)
{
	int i;
	u32 reg_val;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	int crtc_index = vblk->index;
	/*
	 * The OSD update dispatch checks block->pipeline, its priv and ops,
	 * and state->sub->reg_ops before calling update_state. This helper
	 * uses those same objects without replacing their members.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct am_meson_crtc *amc;
	u32 *crtcmask_osd = NULL;

	if (vblk->init_done)
		return;

	/*
	 * The OSD update dispatch checks block->pipeline, its priv and ops,
	 * and state->sub->reg_ops before calling update_state. This helper
	 * uses those same objects without replacing their members.
	 */
	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	/*
	 * meson_crtc_bind() assigns amc->priv before registering the
	 * CRTC. Postblend updates run during that CRTC lifetime.
	 */
	/* coverity[null_field:SUPPRESS] */
	crtcmask_osd = amc->priv->of_conf.crtcmask_osd;

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (crtcmask_osd[i] == crtc_index) {
			if (i == MESON_OSD1) {
				reg_val = meson_drm_read_reg(VIU_OSD1_PATH_CTRL);
				reg_val = reg_val | BIT(0);	 /* osd scaler before osdblend */
				reg_val &= ~(BIT(4));   /*no bypass osdblend*/
				reg_ops->rdma_write_reg(VIU_OSD1_PATH_CTRL, reg_val);
			} else if (i == MESON_OSD2) {
				reg_val = meson_drm_read_reg(VIU_OSD2_PATH_CTRL);
				if (crtc_index == 0) {
					reg_val = reg_val |
							BIT(0); /* osd scaler before osdblend */
					reg_val &= ~(BIT(4)); /*no bypass osdblend*/
				} else if (crtc_index == 1) {
					reg_val = reg_val |
							BIT(0) | /* osd scaler before osdblend */
							BIT(4);  /*bypass osdblend*/
				}
				reg_ops->rdma_write_reg(VIU_OSD2_PATH_CTRL, reg_val);
			} else if (i == MESON_OSD3) {
				reg_val = meson_drm_read_reg(VIU_OSD3_PATH_CTRL);
				reg_val = reg_val |
						BIT(0);  /* osd scaler before osdblend */
				reg_val &= ~(BIT(4)); /*no bypass osdblend*/
				reg_ops->rdma_write_reg(VIU_OSD3_PATH_CTRL, reg_val);
			}
		}
	}

	if (crtc_index == 1) {
		reg_ops->rdma_write_reg(VPP1_OSD2_BLEND_SRC_CTRL, 0);
		reg_ops->rdma_write_reg(A9_VPP1_BLEND_DUMMY_ALPHA, 0x10080100);
	}

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void t3_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;

	/*t3 t5w t5m path crtl flag*/
	postblend->postblend_path_mask = true;
	postblend->memc_go_field = true;
	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

static void t5w_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;

	/*t3 t5w t5m paht crtl flag*/
	postblend->postblend_path_mask = true;
	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

static void a9_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;
	postblend->reg1 = &a9_postblend1_reg[vblk->index];

	/*t3 t5w t5m path crtl flag*/
	postblend->postblend_path_mask = true;
	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

static void t6d_postblend_register_init(struct meson_vpu_block *vblk,
	struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	struct rdma_reg_ops *reg_ops;
	int crtc_index = vblk->index;
	struct am_meson_crtc *amc;
	u32 *crtcmask_osd;

	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (!vblk->pipeline->subs[0] || !vblk->pipeline->subs[0]->reg_ops)
		return;

	/* coverity[null_field:SUPPRESS] */
	reg_ops = vblk->pipeline->subs[0]->reg_ops;

	/* coverity[null_field:SUPPRESS] */
	amc = vblk->pipeline->priv->crtcs[crtc_index];
	if (!amc || !amc->priv)
		return;
	crtcmask_osd = amc->priv->of_conf.crtcmask_osd;

	/*write only once to prevent rdma conflict*/
	if (vblk->init_done || crtc_index == VPP1)
		return;

	independ_path_default_regs(vblk, reg_ops);
	reg_ops->rdma_write_reg_bits(PATH_START_SEL, 0x3, 20, 2);

	/*osd2 bypass osdblend*/
	if (crtcmask_osd[MESON_OSD2] == VPP1)
		reg_ops->rdma_write_reg_bits(VIU_OSD2_PATH_CTRL, 0x1, 4, 1);
	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void t6d_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &postblend_reg;

	/*t3 t5w t5m t6d path crtl flag*/
	postblend->postblend_path_mask = true;

	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}

static void s5_postblend_register_init(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	if (vblk->init_done)
		return;

	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg_bits(VPP_INTF_OSD3_CTRL, 0, 1, 1);
	reg_ops->rdma_write_reg(VPP_MISC_T3X, 0);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void s5_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &s5_postblend_reg;
}

static void t3x_postblend_register_init(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. The update callback forwards these objects through
	 * init_register without replacing them. Derived base members and local pipeline
	 * aliases refer to the same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	int crtc_index = vblk->index;

	if (vblk->init_done)
		return;

	if (crtc_index == 1) {
		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg_bits(VPP_INTF_OSD3_CTRL, 0, 1, 1);
		reg_ops->rdma_write_reg_bits(VIU_OSD3_MISC, 1, 0, 1);
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 0, 4, 2);
		reg_ops->rdma_write_reg_bits(OSD_SYS_5MUX4_SEL, 5, 8, 4);
	}
	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg(VPP_MISC_T3X, 0);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", postblend->base.name);
}

static void t3x_postblend_hw_init(struct meson_vpu_block *vblk)
{
	int reg_h = 0, reg_v = 0;
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	s5_postblend_hw_init(vblk);

	reg_h = meson_drm_read_reg(postblend->reg->vpp_osd1_bld_h_scope);
	reg_v = meson_drm_read_reg(postblend->reg->vpp_osd1_bld_v_scope);
	vpp_osd1_scope.h_start = (reg_h & 0xffff0000) >> 16;
	vpp_osd1_scope.v_start = (reg_v & 0xffff0000) >> 16;
	vpp_osd1_scope.h_end = reg_h & 0xffff;
	vpp_osd1_scope.v_end = reg_v & 0xffff;

#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
	register_vpp_postblend_info_func(get_postblend_osd1_scope);
#endif
}

static void c5_postblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_postblend *postblend = to_postblend_block(vblk);

	postblend->reg = &c5_postblend_reg;
	MESON_DRM_BLOCK("%s hw_init called.\n", postblend->base.name);
}
#endif

struct meson_vpu_block_ops postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = postblend_hw_init,
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
struct meson_vpu_block_ops g12b_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = g12b_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = g12b_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = postblend_hw_init,
};

struct meson_vpu_block_ops s7_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = s7_postblend_hw_init,
};

struct meson_vpu_block_ops t7_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = t7_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = postblend_hw_disable,
	.dump_register = t7_postblend_dump_register,
	.init = t7_postblend_hw_init,
	.init_register = t7_postblend_register_init,
};

struct meson_vpu_block_ops t3_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = t7_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = t3_postblend_hw_init,
	.init_register = t3_postblend_register_init,
};

struct meson_vpu_block_ops t5w_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = t7_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = t5w_postblend_hw_init,
	.init_register = t3_postblend_register_init,
};

struct meson_vpu_block_ops t6d_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = t6d_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = g12b_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = t6d_postblend_hw_init,
	.init_register = t6d_postblend_register_init,
};

struct meson_vpu_block_ops s5_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = s5_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = s5_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = s5_postblend_hw_init,
	.init_register = s5_postblend_register_init,
};

struct meson_vpu_block_ops t3x_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = t3x_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = s5_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = t3x_postblend_hw_init,
	.init_register = t3x_postblend_register_init,
};

struct meson_vpu_block_ops txhd2_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = txhd2_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = txhd2_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = txhd2_postblend_hw_init,
	.init_register = txhd2_postblend_register_init,
};

struct meson_vpu_block_ops s6_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = s6_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = s6_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = postblend_hw_init,
};

struct meson_vpu_block_ops a9_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = a9_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = a9_postblend_hw_disable,
	.dump_register = a9_postblend_dump_register,
	.init = a9_postblend_hw_init,
	.init_register = a9_postblend_register_init,
};

struct meson_vpu_block_ops c5_postblend_ops = {
	.check_state = c5_postblend_check_state,
	.update_state = c5_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = c5_postblend_hw_disable,
	.dump_register = postblend_dump_register,
	.init = c5_postblend_hw_init,
};

struct meson_vpu_block_ops a10_postblend_ops = {
	.check_state = postblend_check_state,
	.update_state = a10_postblend_set_state,
	.enable = postblend_hw_enable,
	.disable = a9_postblend_hw_disable,
	.dump_register = a9_postblend_dump_register,
	.init = a9_postblend_hw_init,
	.init_register = a10_postblend_register_init,
};
#endif
