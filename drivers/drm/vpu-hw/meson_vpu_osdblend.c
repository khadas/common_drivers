// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

/* Amlogic Headers */
#include <linux/amlogic/media/vout/vout_notify.h>

#include "meson_vpu_pipeline.h"
#include "meson_vpu_reg.h"
#include "meson_vpu_util.h"
#include "meson_vpu_osdblend.h"
#include "meson_osd_proc.h"
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#else
#include <linux/amlogic/media/amdolbyvision/dolby_vision_ext.h>
#endif

#define BLEND_DOUT_DEF_HSIZE 3840
#define BLEND_DOUT_DEF_VSIZE 2160
#define BLEND_DIN_WIDTH_2_PIXEL_ALIGN 2
#define BLEND_DIN_WIDTH_4_PIXEL_ALIGN 4

static struct osdblend_reg_s osdblend_reg = {
	VIU_OSD_BLEND_CTRL,
	VIU_OSD_BLEND_DIN0_SCOPE_H,
	VIU_OSD_BLEND_DIN0_SCOPE_V,
	VIU_OSD_BLEND_DIN1_SCOPE_H,
	VIU_OSD_BLEND_DIN1_SCOPE_V,
	VIU_OSD_BLEND_DIN2_SCOPE_H,
	VIU_OSD_BLEND_DIN2_SCOPE_V,
	VIU_OSD_BLEND_DIN3_SCOPE_H,
	VIU_OSD_BLEND_DIN3_SCOPE_V,
	VIU_OSD_BLEND_DUMMY_DATA0,
	VIU_OSD_BLEND_DUMMY_ALPHA,
	VIU_OSD_BLEND_BLEND0_SIZE,
	VIU_OSD_BLEND_BLEND1_SIZE,
	VIU_OSD_BLEND_CTRL1,
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static struct osdblend_reg_s osdblend_s5_reg = {
	VIU_OSD_BLEND_CTRL_S5,
	VIU_OSD_BLEND_DIN0_SCOPE_H_S5,
	VIU_OSD_BLEND_DIN0_SCOPE_V_S5,
	VIU_OSD_BLEND_DIN1_SCOPE_H_S5,
	VIU_OSD_BLEND_DIN1_SCOPE_V_S5,
	VIU_OSD_BLEND_DIN2_SCOPE_H_S5,
	VIU_OSD_BLEND_DIN2_SCOPE_V_S5,
	VIU_OSD_BLEND_DIN3_SCOPE_H_S5,
	VIU_OSD_BLEND_DIN3_SCOPE_V_S5,
	VIU_OSD_BLEND_DUMMY_DATA0_S5,
	VIU_OSD_BLEND_DUMMY_ALPHA_S5,
	VIU_OSD_BLEND_BLEND0_SIZE_S5,
	VIU_OSD_BLEND_BLEND1_SIZE_S5,
	VIU_OSD_BLEND_CTRL1_S5,
};
#endif

/*0:din0 go through blend0,1:bypass blend0,dirct to Dout0*/
static void osd_din0_switch_set(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg,
				bool bypass_state)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     bypass_state, 26, 1);
}

/*0:blend1 out to blend2,1:blend1 out to Dout1*/
static void osd_blend1_dout_switch_set(struct meson_vpu_block *vblk,
				       struct rdma_reg_ops *reg_ops,
				       struct osdblend_reg_s *reg,
				       bool bypass_state)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     bypass_state, 25, 1);
}

/*0:din3 pass through blend1,1:bypass blend1,direct to Dout1*/
static void osd_din3_switch_set(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg,
				bool bypass_state)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     bypass_state, 24, 1);
}

/*0:din0 input disable,1:din0 input enable*/
static void osd_din0_input_enable_set(struct meson_vpu_block *vblk,
				      struct rdma_reg_ops *reg_ops,
				      struct osdblend_reg_s *reg,
				      bool input_enable)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     input_enable, 20, 1);
}

/*0:din1 input disable,1:din1 input enable*/
static void osd_din1_input_enable_set(struct meson_vpu_block *vblk,
				      struct rdma_reg_ops *reg_ops,
				      struct osdblend_reg_s *reg,
				      bool input_enable)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     input_enable, 21, 1);
}

/*0:din2 input disable,1:din2 input enable*/
static void osd_din2_input_enable_set(struct meson_vpu_block *vblk,
				      struct rdma_reg_ops *reg_ops,
				      struct osdblend_reg_s *reg,
				      bool input_enable)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     input_enable, 22, 1);
}

/*0:din3 input disable,1:din3 input enable*/
static void osd_din3_input_enable_set(struct meson_vpu_block *vblk,
				      struct rdma_reg_ops *reg_ops,
				      struct osdblend_reg_s *reg,
				      bool input_enable)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl,
				     input_enable, 23, 1);
}

/*1/2/3:din0/1/2/3 select osd1/osd2/osd3,else select null*/
static void osd_din_channel_mux_set(struct meson_vpu_block *vblk,
				    struct rdma_reg_ops *reg_ops,
				    struct osdblend_reg_s *reg,
				    enum osd_channel_e osd_channel,
				    enum din_channel_e din_channel)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl, osd_channel,
				     (0 + din_channel * 4), 4);
}

/*din0 scope config*/
static void osd_din0_scope_set(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg,
			       struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din0_scope_h,
				     scope.h_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din0_scope_h,
				     scope.h_end, 16, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din0_scope_v,
				     scope.v_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din0_scope_v,
				     scope.v_end, 16, 16);
}

/*din1 scope config*/
static void osd_din1_scope_set(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg,
			       struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din1_scope_h,
				     scope.h_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din1_scope_h,
				     scope.h_end, 16, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din1_scope_v,
				     scope.v_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din1_scope_v,
				     scope.v_end, 16, 16);
}

/*din2 scope config*/
static void osd_din2_scope_set(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg,
			       struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din2_scope_h,
				     scope.h_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din2_scope_h,
				     scope.h_end, 16, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din2_scope_v,
				     scope.v_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din2_scope_v,
				     scope.v_end, 16, 16);
}

/*din3 scope config*/
static void osd_din3_scope_set(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg,
			       struct osd_scope_s scope)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din3_scope_h,
				     scope.h_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din3_scope_h,
				     scope.h_end, 16, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din3_scope_v,
				     scope.v_start, 0, 16);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_din3_scope_v,
				     scope.v_end, 16, 16);
}

/*osd blend dummy data config*/
static void osd_blend_dummy_data_set(struct meson_vpu_block *vblk,
				     struct rdma_reg_ops *reg_ops,
				     struct osdblend_reg_s *reg,
				     struct osd_dummy_data_s dummy_data)
{
	reg_ops->rdma_write_reg(reg->viu_osd_blend_dummy_data0,
				((dummy_data.channel0 & 0xff) << 16) |
				((dummy_data.channel1 & 0xff) << 8) |
				(dummy_data.channel2 & 0xff));
}

/*osd blend0 size config*/
static void osd_blend0_size_set(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg,
				unsigned int h_size, unsigned int v_size)
{
	reg_ops->rdma_write_reg(reg->viu_osd_blend0_size,
				(v_size << 16) | h_size);
}

/*osd blend1 size config*/
static void osd_blend1_size_set(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg,
				unsigned int h_size, unsigned int v_size)
{
	reg_ops->rdma_write_reg(reg->viu_osd_blend1_size,
				(v_size << 16) | h_size);
}

/*osd blend0 size config*/
static void osd_dv_core_size_set(u32 h_size, u32 v_size, struct rdma_reg_ops *reg_ops)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	u32 tmp_h = h_size;
	u32 tmp_v = v_size;

	update_dvcore2_timing(&tmp_h, &tmp_v);
	reg_ops->rdma_write_reg(DOLBY_CORE2A_SWAP_CTRL1,
			    ((tmp_h + 0x40) << 16) |
			     (tmp_v + 0x80));
	reg_ops->rdma_write_reg(DOLBY_CORE2A_SWAP_CTRL2,
			    (tmp_h << 16) | tmp_v);

	update_graphic_width_height(h_size, v_size, 0);
#endif
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void osd_dv_core_size_set_s5(u32 h_size, u32 v_size,
		enum OSD_INDEX index, struct rdma_reg_ops *reg_ops)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	u32 tmp_h = h_size;
	u32 tmp_v = v_size;

	update_dvcore2_timing(&tmp_h, &tmp_v);
	if (index == OSD1_INDEX) {
		reg_ops->rdma_write_reg(DOLBY_CORE2A_SWAP_CTRL1_S5,
				    ((tmp_h + 0x40) << 16) |
				     (tmp_v + 0x80));
		reg_ops->rdma_write_reg(DOLBY_CORE2A_SWAP_CTRL2_S5,
				    (tmp_h << 16) | tmp_v);
	}
	if (index == OSD3_INDEX) {
		reg_ops->rdma_write_reg(DOLBY_CORE2C_SWAP_CTRL1_S5,
				    ((tmp_h + 0x40) << 16) |
				     (tmp_v + 0x80));
		reg_ops->rdma_write_reg(DOLBY_CORE2C_SWAP_CTRL2_S5,
				    (tmp_h << 16) | tmp_v);
	}
	update_graphic_width_height(h_size, v_size, index);
#endif
}
#endif

/*osd blend0 & blend1 4 din inputs premult flag config as 0 default*/
void osd_blend01_premult_config(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg, unsigned int val)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl, val, 16, 4);
}

/*osd blend2 2 inputs premult flag config as 1 default*/
void osd_blend2_premult_config(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg, unsigned int val)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl, val, 27, 2);
}

/*osd blend dout0 output div en config as 1,alpha 9bit default*/
void osd_blend_dout0_div_config(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl1, 3, 4, 2);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl1, 1, 0, 1);
}

/*osd blend dout1 output div en config as 1,alpha 9bit default*/
void osd_blend_dout1_div_config(struct meson_vpu_block *vblk,
				struct rdma_reg_ops *reg_ops,
				struct osdblend_reg_s *reg)
{
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl1, 3, 16, 2);
	reg_ops->rdma_write_reg_bits(reg->viu_osd_blend_ctrl1, 1, 12, 1);
}

/*osd blend premult config*/
void osdblend_premult_config(struct meson_vpu_block *vblk,
			     struct rdma_reg_ops *reg_ops,
			     struct osdblend_reg_s *reg)
{
	osd_blend01_premult_config(vblk, reg_ops, reg, 0);
	osd_blend2_premult_config(vblk, reg_ops, reg, 3);
	osd_blend_dout0_div_config(vblk, reg_ops, reg);
	osd_blend_dout1_div_config(vblk, reg_ops, reg);
}

void s7d_osdblend_premult_config(struct meson_vpu_block *vblk,
			     struct rdma_reg_ops *reg_ops,
			     struct osdblend_reg_s *reg)
{
	osd_blend01_premult_config(vblk, reg_ops, reg, 0xf);
	osd_blend2_premult_config(vblk, reg_ops, reg, 0);
	osd_blend_dout0_div_config(vblk, reg_ops, reg);
	osd_blend_dout1_div_config(vblk, reg_ops, reg);
}

struct osd_global_alpha_s {
	u32 offset;
	u32 mask;
};

struct osd_global_alpha_s osd_global_alpha[MESON_MAX_OSDS] = {
	{20, 0x1ff00000},
	{11, 0x000ff800},
	{0, 0},
	{0, 0},
};

/*global alpha setting, osd1:bit[28:20] osd2:bit[19:11]*/
void s7d_osdblend_global_alpha_set(struct meson_vpu_block *vblk,
			  struct rdma_reg_ops *reg_ops,
			  struct meson_vpu_sub_pipeline_state *mvps)
{
	u32 val, core2_val, alpha[MESON_MAX_OSDS] = {0}, zorder[MESON_MAX_OSDS] = {0};
	int i, j, num_plane = 0;

	val = meson_drm_read_reg(VIU_OSD_BLEND_DUMMY_ALPHA);
	MESON_DRM_BLOCK("dummy alpha read val=0x%x", val);

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (mvps->plane_info[i].enable) {
			alpha[i] = mvps->plane_info[i].global_alpha >> 8;
			zorder[i] = mvps->plane_info[i].zorder;
			num_plane++;
		}
	}

	for (i = 0; i < num_plane; i++) {
		for (j = (1 + i); j < num_plane; j++) {
			if (zorder[i] > zorder[j])
				swap(alpha[i], alpha[j]);
		}
	}

	/*
	 *recovery the dummy alpha value.
	 *core2_val is osdblend core2 dummy alpha value,
	 *val = (((val & (0x7fff800)) << 2) | core2_val) is used to shift left 2bits
	 *for the read value of dummy alpha, 0x7fff800 means just core0(bit11~19) and
	 *core1(bit20~28) will be shifted, finally, the val will matched with real value.
	 */
	core2_val = val & 0x1ff;
	val = (((val & (0x7fff800)) << 2) | core2_val);
	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (mvps->plane_info[i].enable) {
			if (alpha[i] == 0xff)
				alpha[i] = 0x100;

			val &= (~osd_global_alpha[i].mask);
			val |= (alpha[i] << osd_global_alpha[i].offset);
		}
	}
	reg_ops->rdma_write_reg(VIU_OSD_BLEND_DUMMY_ALPHA, val);
	MESON_DRM_BLOCK("enable_count:%d alpha:0x%x 0x%x", num_plane, alpha[0], alpha[1]);
}

enum osd_channel_e osd2channel(u8 osd_index)
{
	u8 din_channel_seq[MAX_DIN_NUM] = {OSD_CHANNEL1, OSD_CHANNEL2,
		OSD_CHANNEL3, OSD_CHANNEL4};

	if (osd_index >= MAX_DIN_NUM) {
		MESON_DRM_BLOCK("osd_index:%d overflow!!.\n", osd_index);
		return OSD_CHANNEL_NUM;
	}
	return din_channel_seq[osd_index];
}

enum osd_channel_e a9_osd2channel(u8 osd_index)
{
	u8 din_channel_seq[MAX_DIN_NUM] = {OSD_CHANNEL1, OSD_CHANNEL2,
		OSD_CHANNEL3, OSD_CHANNEL4, OSD_CHANNEL4};

	if (osd_index >= MAX_DIN_NUM) {
		MESON_DRM_BLOCK("osd_index:%d overflow!!.\n", osd_index);
		return OSD_CHANNEL_NUM;
	}
	return din_channel_seq[osd_index];
}

static void osdblend_hw_update(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg,
			       struct meson_vpu_osdblend_state *mvobs)
{
	/*din channel mux config*/
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN0], DIN0);
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN1], DIN1);
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN2], DIN2);
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN3], DIN3);

	/*internal channel disable default*/
	osd_din0_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN0) & 0x1);
	osd_din1_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN1) & 0x1);
	osd_din2_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN2) & 0x1);
	osd_din3_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN3) & 0x1);

	/*blend switch config*/
	osd_din0_switch_set(vblk, reg_ops, reg, mvobs->din0_switch);
	osd_din3_switch_set(vblk, reg_ops, reg, mvobs->din3_switch);
	osd_blend1_dout_switch_set(vblk, reg_ops, reg, mvobs->blend1_switch);

	/*scope config*/
	osd_din0_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN0]);
	osd_din1_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN1]);
	osd_din2_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN2]);
	osd_din3_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN3]);

	/*premult config*/
	osdblend_premult_config(vblk, reg_ops, reg);

	/*blend0/blend1 size config*/
	osd_blend0_size_set(vblk, reg_ops, reg,
			    mvobs->input_width[OSD_SUB_BLEND0],
			    mvobs->input_height[OSD_SUB_BLEND0]);
	osd_blend1_size_set(vblk, reg_ops, reg,
			    mvobs->input_width[OSD_SUB_BLEND1],
			    mvobs->input_height[OSD_SUB_BLEND1]);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void s7d_osdblend_hw_update(struct meson_vpu_block *vblk,
			       struct rdma_reg_ops *reg_ops,
			       struct osdblend_reg_s *reg,
			       struct meson_vpu_osdblend_state *mvobs)
{
	/*din channel mux config*/
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN0], DIN0);
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN1], DIN1);
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN2], DIN2);
	osd_din_channel_mux_set(vblk, reg_ops, reg,
				mvobs->din_channel_mux[DIN3], DIN3);

	/*internal channel disable default*/
	osd_din0_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN0) & 0x1);
	osd_din1_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN1) & 0x1);
	osd_din2_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN2) & 0x1);
	osd_din3_input_enable_set(vblk, reg_ops, reg,
				  (mvobs->input_mask >> DIN3) & 0x1);

	/*blend switch config*/
	osd_din0_switch_set(vblk, reg_ops, reg, mvobs->din0_switch);
	osd_din3_switch_set(vblk, reg_ops, reg, mvobs->din3_switch);
	osd_blend1_dout_switch_set(vblk, reg_ops, reg, mvobs->blend1_switch);

	/*scope config*/
	osd_din0_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN0]);
	osd_din1_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN1]);
	osd_din2_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN2]);
	osd_din3_scope_set(vblk, reg_ops, reg, mvobs->din_channel_scope[DIN3]);

	/*premult config*/
	s7d_osdblend_premult_config(vblk, reg_ops, reg);

	/*blend0/blend1 size config*/
	osd_blend0_size_set(vblk, reg_ops, reg,
			    mvobs->input_width[OSD_SUB_BLEND0],
			    mvobs->input_height[OSD_SUB_BLEND0]);
	osd_blend1_size_set(vblk, reg_ops, reg,
			    mvobs->input_width[OSD_SUB_BLEND1],
			    mvobs->input_height[OSD_SUB_BLEND1]);
}
#endif

static int osdblend_check_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
		struct meson_vpu_sub_pipeline_state *mvps)
{
	int ret, num_planes;
	u32 *out_port;
	u32 i, j, m, n, num_plane_port0, num_plane_port1;
	u32 plane_index_port0[MAX_DIN_NUM], plane_index_port1[MAX_DIN_NUM];
	struct meson_vpu_osdblend_state *mvobs;
	u32 zorder[MAX_DIN_NUM], max_height = 0, max_width = 0;
	int delta_zorder[MAX_DIN_NUM] = {0};
	bool delta_zorder_flag;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0xffff, 0xffff};

	mvobs = to_osdblend_state(state);
	num_planes = mvps->num_plane;
	out_port = mvps->dout_index;

	if (state->checked)
		return 0;

	state->checked = true;

	ret = 0;
	num_plane_port0 = 0;
	num_plane_port1 = 0;
	MESON_DRM_BLOCK("%s check_state called.\n", vblk->name);
	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (!mvps->plane_info[i].enable ||
		    mvps->plane_info[i].crtc_index != 0) {
			mvobs->input_osd_mask &= ~BIT(i);
			continue;
		}

		mvobs->input_osd_mask |= BIT(i);
		if (out_port[i] == OSD_LEND_OUT_PORT1) {
			plane_index_port1[num_plane_port1] =
				mvps->plane_index[i];
			num_plane_port1++;
		} else {
			plane_index_port0[num_plane_port0] = mvps->plane_index[i];
			num_plane_port0++;
		}
	}
	/*check the unsupport case firstly*/
	if (num_plane_port0 > OSD_LEND_MAX_IN_NUM_PORT0 ||
	    num_plane_port1 > OSD_LEND_MAX_IN_NUM_PORT1) {
		MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
		return -1;
	}
	/*
	 * vpu_pipeline_check_block() and s5_check_pipeline_path() validate mvps->pipeline
	 * before dispatching check_state. This callback reads the same sub-pipeline state.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (mvps->pipeline->osd_version <= OSD_V2 &&
	    num_plane_port1) {
		MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
		return -1;
	}
	/*zorder check for one dout-port with multi plane*/
	for (i = 0; i < num_plane_port1; i++) {
		m = plane_index_port1[i];
		for (j = 0; j < num_plane_port0; j++) {
			n = plane_index_port0[j];
			delta_zorder[0] = mvps->plane_info[m].zorder -
				mvps->plane_info[n].zorder;
			delta_zorder_flag = ((delta_zorder[0] < 0) !=
				(delta_zorder[1] < 0));
			if (num_plane_port0 >= 2 && j > 0 &&
			    delta_zorder_flag) {
				MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
				return -1;
			}
			delta_zorder[1] = delta_zorder[0];
			/*find the max zorder as dout port zorder*/
			if (mvps->dout_zorder[OSD_LEND_OUT_PORT0] <
				mvps->plane_info[n].zorder)
				mvps->dout_zorder[OSD_LEND_OUT_PORT0] =
					mvps->plane_info[n].zorder;
		}
		delta_zorder[2] = delta_zorder[0];
		delta_zorder_flag = ((delta_zorder[2] < 0) !=
			(delta_zorder[3] < 0));
		if (num_plane_port1 >= 2 && i > 0 && delta_zorder_flag) {
			MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
			return -1;
		}
		delta_zorder[3] = delta_zorder[2];
		if (mvps->dout_zorder[OSD_LEND_OUT_PORT1] <
			mvps->plane_info[m].zorder)
			mvps->dout_zorder[OSD_LEND_OUT_PORT1] =
				mvps->plane_info[m].zorder;
	}
	/*
	 *confirm the Din enable and channel mux and sub blend input size
	 *according to input zorder and dout sel
	 */
	mvobs->input_mask = 0;
	MESON_DRM_BLOCK("num_plane_port0=%d\n", num_plane_port0);
	for (i = 0; i < num_plane_port0; i++) {
		j = plane_index_port0[i];
		mvobs->input_mask |= 1 << i;
		mvobs->din_channel_mux[i] = osd2channel(j);
		zorder[i] = mvps->plane_info[j].zorder;
		/*blend size calc*/
		if (max_width < mvps->osd_scope_pre[j].h_end + 1)
			max_width = mvps->osd_scope_pre[j].h_end + 1;
		if (max_height < mvps->osd_scope_pre[j].v_end + 1)
			max_height = mvps->osd_scope_pre[j].v_end + 1;
	}
	for (i = 0; i < num_plane_port0; i++) {
		for (j = (1 + i); j < num_plane_port0; j++) {
			if (zorder[i] > zorder[j]) {
				swap(mvobs->din_channel_mux[i],
					mvobs->din_channel_mux[j]);
				swap(zorder[i], zorder[j]);
			}
		}
	}
	MESON_DRM_BLOCK("num_plane_port1=%d\n", num_plane_port1);
	for (i = 0; i < num_plane_port1; i++) {
		m = MAX_DIN_NUM - i - 1;
		mvobs->input_mask |= 1 << m;
		j = plane_index_port1[i];
		mvobs->din_channel_mux[m] = osd2channel(j);
		zorder[i] = mvps->plane_info[j].zorder;
		/*blend size calc*/
		if (max_width < mvps->osd_scope_pre[j].h_end + 1)
			max_width = mvps->osd_scope_pre[j].h_end + 1;
		if (max_height < mvps->osd_scope_pre[j].v_end + 1)
			max_height = mvps->osd_scope_pre[j].v_end + 1;
	}
	for (i = 0; i < num_plane_port1; i++) {
		for (j = (1 + i); j < num_plane_port1; j++) {
			if (zorder[i] > zorder[j]) {
				swap(zorder[i], zorder[j]);
				swap(mvobs->din_channel_mux[i],
				     mvobs->din_channel_mux[j]);
			}
		}
	}
	for (i = 0; i < MAX_DIN_NUM; i++) {
		if (!mvobs->din_channel_mux[i])
			mvobs->din_channel_mux[i] = OSD_CHANNEL_NUM;
	}
	/*osdblend switch check*/
	if (mvps->plane_info[0].blend_bypass)
		mvobs->din0_switch = 1;
	else
		mvobs->din0_switch = 0;
	if ((mvobs->input_mask & (BIT(DIN2) | BIT(DIN3))) &&
	    num_plane_port0 == 3 && num_plane_port1 == 1)
		mvobs->din3_switch = 1;
	else
		mvobs->din3_switch = 0;
	if ((mvobs->input_mask & BIT(DIN2)) &&
	    num_plane_port1 == 2)
		mvobs->blend1_switch = 1;
	else
		mvobs->blend1_switch = 0;

	/*scope check*/
	for (i = 0; i < MAX_DIN_NUM; i++) {
		if (mvobs->input_osd_mask & BIT(i))
			memcpy(&mvobs->din_channel_scope[i],
				&mvps->osd_scope_pre[i], sizeof(struct osd_scope_s));
		else
			memcpy(&mvobs->din_channel_scope[i],
			       &scope_default,
				sizeof(struct osd_scope_s));
	}
	/*sub blend size check*/
	mvobs->input_width[OSD_SUB_BLEND0] = max_width;
	mvobs->input_width[OSD_SUB_BLEND1] = max_width;
	mvobs->input_height[OSD_SUB_BLEND0] = max_height;
	mvobs->input_height[OSD_SUB_BLEND1] = max_height;
	mvps->osdblend_output_width = max_width;
	mvps->osdblend_output_height = max_height;
	MESON_DRM_BLOCK("%s check done. width = %d, height = %d\n",
		vblk->name, mvps->osdblend_output_width, mvps->osdblend_output_height);
	return 0;
}

static int a9_osdblend_check_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
		struct meson_vpu_sub_pipeline_state *mvps)
{
	int ret, num_planes;
	u32 *out_port;
	u32 i, j, m, n, num_plane_port0, num_plane_port1;
	u32 plane_index_port0[MAX_DIN_NUM], plane_index_port1[MAX_DIN_NUM];
	struct meson_vpu_osdblend_state *mvobs;
	u32 zorder[MAX_DIN_NUM], max_height = 0, max_width = 0;
	int delta_zorder[MAX_DIN_NUM] = {0};
	bool delta_zorder_flag;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0xffff, 0xffff};

	mvobs = to_osdblend_state(state);
	num_planes = mvps->num_plane;
	out_port = mvps->dout_index;

	if (state->checked)
		return 0;

	state->checked = true;

	ret = 0;
	num_plane_port0 = 0;
	num_plane_port1 = 0;
	MESON_DRM_BLOCK("%s check_state called.\n", vblk->name);
	// sort osds for din except osd4 and osd5 in A9
	for (i = 0; i < MESON_MAX_OSDS - 2; i++) {
		if (!mvps->plane_info[i].enable ||
		    mvps->plane_info[i].crtc_index != 0) {
			mvobs->input_osd_mask &= ~BIT(i);
			continue;
		}

		mvobs->input_osd_mask |= BIT(i);
		if (out_port[i] == OSD_LEND_OUT_PORT1) {
			plane_index_port1[num_plane_port1] =
				mvps->plane_index[i];
			num_plane_port1++;
		} else {
			plane_index_port0[num_plane_port0] = mvps->plane_index[i];
			num_plane_port0++;
		}
	}

	/*zorder check for one dout-port with multi plane*/
	for (i = 0; i < num_plane_port1; i++) {
		m = plane_index_port1[i];
		for (j = 0; j < num_plane_port0; j++) {
			n = plane_index_port0[j];
			delta_zorder[0] = mvps->plane_info[m].zorder -
				mvps->plane_info[n].zorder;
			delta_zorder_flag = ((delta_zorder[0] < 0) !=
				(delta_zorder[1] < 0));
			if (num_plane_port0 >= 2 && j > 0 &&
			    delta_zorder_flag) {
				MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
				return -1;
			}
			delta_zorder[1] = delta_zorder[0];
			/*find the max zorder as dout port zorder*/
			if (mvps->dout_zorder[OSD_LEND_OUT_PORT0] <
				mvps->plane_info[n].zorder)
				mvps->dout_zorder[OSD_LEND_OUT_PORT0] =
					mvps->plane_info[n].zorder;
		}
		delta_zorder[2] = delta_zorder[0];
		delta_zorder_flag = ((delta_zorder[2] < 0) !=
			(delta_zorder[3] < 0));
		if (num_plane_port1 >= 2 && i > 0 && delta_zorder_flag) {
			MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
			return -1;
		}
		delta_zorder[3] = delta_zorder[2];
		if (mvps->dout_zorder[OSD_LEND_OUT_PORT1] <
			mvps->plane_info[m].zorder)
			mvps->dout_zorder[OSD_LEND_OUT_PORT1] =
				mvps->plane_info[m].zorder;
	}
	/*
	 *confirm the Din enable and channel mux and sub blend input size
	 *according to input zorder and dout sel
	 */
	mvobs->input_mask = 0;
	MESON_DRM_BLOCK("num_plane_port0=%d\n", num_plane_port0);
	for (i = 0; i < num_plane_port0; i++) {
		j = plane_index_port0[i];
		mvobs->input_mask |= 1 << i;
		mvobs->din_channel_mux[i] = a9_osd2channel(j);
		zorder[i] = mvps->plane_info[j].zorder;
		/*blend size calc*/
		if (max_width < mvps->osd_scope_pre[j].h_end + 1)
			max_width = mvps->osd_scope_pre[j].h_end + 1;
		if (max_height < mvps->osd_scope_pre[j].v_end + 1)
			max_height = mvps->osd_scope_pre[j].v_end + 1;
	}
	for (i = 0; i < num_plane_port0; i++) {
		for (j = (1 + i); j < num_plane_port0; j++) {
			if (zorder[i] > zorder[j]) {
				swap(mvobs->din_channel_mux[i],
					mvobs->din_channel_mux[j]);
				swap(zorder[i], zorder[j]);
			}
		}
	}
	MESON_DRM_BLOCK("num_plane_port1=%d\n", num_plane_port1);
	for (i = 0; i < num_plane_port1; i++) {
		m = MAX_DIN_NUM - i - 1;
		mvobs->input_mask |= 1 << m;
		j = plane_index_port1[i];
		mvobs->din_channel_mux[m] = osd2channel(j);
		zorder[i] = mvps->plane_info[j].zorder;
		/*blend size calc*/
		if (max_width < mvps->osd_scope_pre[j].h_end + 1)
			max_width = mvps->osd_scope_pre[j].h_end + 1;
		if (max_height < mvps->osd_scope_pre[j].v_end + 1)
			max_height = mvps->osd_scope_pre[j].v_end + 1;
	}
	for (i = 0; i < num_plane_port1; i++) {
		for (j = (1 + i); j < num_plane_port1; j++) {
			if (zorder[i] > zorder[j]) {
				swap(zorder[i], zorder[j]);
				swap(mvobs->din_channel_mux[i],
				     mvobs->din_channel_mux[j]);
			}
		}
	}
	for (i = 0; i < MAX_DIN_NUM; i++) {
		MESON_DRM_BLOCK("mvobs->din_channel_mux[%d]=%d\n",
			  i, mvobs->din_channel_mux[i]);
		if (!mvobs->din_channel_mux[i])
			mvobs->din_channel_mux[i] = OSD_CHANNEL_NUM;
	}
	/*osdblend switch check*/
	if (mvps->plane_info[0].blend_bypass)
		mvobs->din0_switch = 1;
	else
		mvobs->din0_switch = 0;
	if ((mvobs->input_mask & (BIT(DIN2) | BIT(DIN3))) &&
	    num_plane_port0 == 3 && num_plane_port1 == 1)
		mvobs->din3_switch = 1;
	else
		mvobs->din3_switch = 0;
	if ((mvobs->input_mask & BIT(DIN2)) &&
	    num_plane_port1 == 2)
		mvobs->blend1_switch = 1;
	else
		mvobs->blend1_switch = 0;

	/*scope check*/
	for (i = 0; i < MAX_DIN_NUM; i++) {
		if (mvobs->input_osd_mask & BIT(i))
			memcpy(&mvobs->din_channel_scope[i],
				&mvps->osd_scope_pre[i], sizeof(struct osd_scope_s));
		else
			memcpy(&mvobs->din_channel_scope[i],
			       &scope_default,
				sizeof(struct osd_scope_s));
	}
	/*sub blend size check*/
	mvobs->input_width[OSD_SUB_BLEND0] = max_width;
	mvobs->input_width[OSD_SUB_BLEND1] = max_width;
	mvobs->input_height[OSD_SUB_BLEND0] = max_height;
	mvobs->input_height[OSD_SUB_BLEND1] = max_height;
	mvps->osdblend_output_width = max_width;
	mvps->osdblend_output_height = max_height;
	MESON_DRM_BLOCK("%s check done. width = %d, height = %d\n",
		vblk->name, mvps->osdblend_output_width, mvps->osdblend_output_height);
	return 0;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int s5_osdblend_check_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
		struct meson_vpu_sub_pipeline_state *mvps)
{
	return 0;
}

static int txhd2_osdblend_check_state(struct meson_vpu_block *vblk,
				      struct meson_vpu_block_state *state,
				      struct meson_vpu_sub_pipeline_state *mvps)
{
	return 0;
}

static int s7d_osdblend_check_state(struct meson_vpu_block *vblk,
				struct meson_vpu_block_state *state,
		struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_osdblend_state *mvobs;
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	int ret, num_planes;
	u32 *out_port;
	u32 i, j, m, n, num_plane_port0, num_plane_port1;
	u32 plane_index_port0[MAX_DIN_NUM], plane_index_port1[MAX_DIN_NUM];
	u32 zorder[MAX_DIN_NUM], max_height = 0, max_width = 0;
	int delta_zorder[MAX_DIN_NUM] = {0};
	bool delta_zorder_flag;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0xffff, 0xffff};

	mvobs = to_osdblend_state(state);
	num_planes = mvps->num_plane;
	out_port = mvps->dout_index;

	if (state->checked)
		return 0;

	state->checked = true;

	ret = 0;
	num_plane_port0 = 0;
	num_plane_port1 = 0;
	MESON_DRM_BLOCK("%s check_state called.\n", vblk->name);
	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (!mvps->plane_info[i].enable ||
		    mvps->plane_info[i].crtc_index != 0) {
			mvobs->input_osd_mask &= ~BIT(i);
			continue;
		}

		mvobs->input_osd_mask |= BIT(i);
		if (out_port[i] == OSD_LEND_OUT_PORT1) {
			plane_index_port1[num_plane_port1] =
				mvps->plane_index[i];
			num_plane_port1++;
		} else {
			plane_index_port0[num_plane_port0] = mvps->plane_index[i];
			num_plane_port0++;
		}
	}
	/*check the unsupport case firstly*/
	if (num_plane_port0 > OSD_LEND_MAX_IN_NUM_PORT0 ||
	    num_plane_port1 > OSD_LEND_MAX_IN_NUM_PORT1) {
		MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
		return -1;
	}
	/*
	 * vpu_pipeline_check_block() and s5_check_pipeline_path() validate mvps->pipeline
	 * before dispatching check_state. This callback reads the same sub-pipeline state.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (mvps->pipeline->osd_version <= OSD_V2 &&
	    num_plane_port1) {
		MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
		return -1;
	}
	/*zorder check for one dout-port with multi plane*/
	for (i = 0; i < num_plane_port1; i++) {
		m = plane_index_port1[i];
		for (j = 0; j < num_plane_port0; j++) {
			n = plane_index_port0[j];
			delta_zorder[0] = mvps->plane_info[m].zorder -
				mvps->plane_info[n].zorder;
			delta_zorder_flag = ((delta_zorder[0] < 0) !=
				(delta_zorder[1] < 0));
			if (num_plane_port0 >= 2 && j > 0 &&
			    delta_zorder_flag) {
				MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
				return -1;
			}
			delta_zorder[1] = delta_zorder[0];
			/*find the max zorder as dout port zorder*/
			if (mvps->dout_zorder[OSD_LEND_OUT_PORT0] <
				mvps->plane_info[n].zorder)
				mvps->dout_zorder[OSD_LEND_OUT_PORT0] =
					mvps->plane_info[n].zorder;
		}
		delta_zorder[2] = delta_zorder[0];
		delta_zorder_flag = ((delta_zorder[2] < 0) !=
			(delta_zorder[3] < 0));
		if (num_plane_port1 >= 2 && i > 0 && delta_zorder_flag) {
			MESON_DRM_BLOCK("unsupport zorder %d\n", __LINE__);
			return -1;
		}
		delta_zorder[3] = delta_zorder[2];
		if (mvps->dout_zorder[OSD_LEND_OUT_PORT1] <
			mvps->plane_info[m].zorder)
			mvps->dout_zorder[OSD_LEND_OUT_PORT1] =
				mvps->plane_info[m].zorder;
	}
	/*
	 *confirm the Din enable and channel mux and sub blend input size
	 *according to input zorder and dout sel
	 */
	mvobs->input_mask = 0;
	MESON_DRM_BLOCK("num_plane_port0=%d\n", num_plane_port0);
	for (i = 0; i < num_plane_port0; i++) {
		j = plane_index_port0[i];
		if (osdblend->gfcd_global_alpha_policy) {
			if (i == 0) {
				mvobs->din_channel_mux[i + 1] = osd2channel(j);
				mvobs->input_mask |= 1 << (i + 1);
			} else if (i == 1) {
				mvobs->din_channel_mux[i + 2] = osd2channel(j);
				mvobs->input_mask |= 1 << (i + 2);
			}
		} else {
			mvobs->input_mask |= 1 << i;
			mvobs->din_channel_mux[i] = osd2channel(j);
		}

		zorder[i] = mvps->plane_info[j].zorder;
		/*blend size calc*/
		if (max_width < mvps->osd_scope_pre[j].h_end + 1)
			max_width = mvps->osd_scope_pre[j].h_end + 1;
		if (max_height < mvps->osd_scope_pre[j].v_end + 1)
			max_height = mvps->osd_scope_pre[j].v_end + 1;
	}
	for (i = 0; i < num_plane_port0; i++) {
		for (j = (1 + i); j < num_plane_port0; j++) {
			if (zorder[i] > zorder[j]) {
				if (osdblend->gfcd_global_alpha_policy) {
					if (i == 0 && j == 1)
						swap(mvobs->din_channel_mux[i + 1],
							mvobs->din_channel_mux[j + 2]);
				} else {
					swap(mvobs->din_channel_mux[i],
						mvobs->din_channel_mux[j]);
				}
				swap(zorder[i], zorder[j]);
			}
		}
	}
	MESON_DRM_BLOCK("num_plane_port1=%d\n", num_plane_port1);
	for (i = 0; i < num_plane_port1; i++) {
		m = MAX_DIN_NUM - i - 1;
		mvobs->input_mask |= 1 << m;
		j = plane_index_port1[i];
		mvobs->din_channel_mux[m] = osd2channel(j);
		zorder[i] = mvps->plane_info[j].zorder;
		/*blend size calc*/
		if (max_width < mvps->osd_scope_pre[j].h_end + 1)
			max_width = mvps->osd_scope_pre[j].h_end + 1;
		if (max_height < mvps->osd_scope_pre[j].v_end + 1)
			max_height = mvps->osd_scope_pre[j].v_end + 1;
	}
	for (i = 0; i < num_plane_port1; i++) {
		for (j = (1 + i); j < num_plane_port1; j++) {
			if (zorder[i] > zorder[j]) {
				swap(zorder[i], zorder[j]);
				swap(mvobs->din_channel_mux[i],
				     mvobs->din_channel_mux[j]);
			}
		}
	}
	for (i = 0; i < MAX_DIN_NUM; i++) {
		MESON_DRM_BLOCK("mvobs->din_channel_mux[%d]=%d\n",
			  i, mvobs->din_channel_mux[i]);
		if (!mvobs->din_channel_mux[i])
			mvobs->din_channel_mux[i] = OSD_CHANNEL_NUM;
	}
	/*osdblend switch check*/
	if (mvps->plane_info[0].blend_bypass)
		mvobs->din0_switch = 1;
	else
		mvobs->din0_switch = 0;
	if ((mvobs->input_mask & (BIT(DIN2) | BIT(DIN3))) &&
	    num_plane_port0 == 3 && num_plane_port1 == 1)
		mvobs->din3_switch = 1;
	else
		mvobs->din3_switch = 0;
	if ((mvobs->input_mask & BIT(DIN2)) &&
	    num_plane_port1 == 2)
		mvobs->blend1_switch = 1;
	else
		mvobs->blend1_switch = 0;

	/*scope check*/
	for (i = 0; i < MAX_DIN_NUM; i++) {
		if (mvobs->input_osd_mask & BIT(i))
			memcpy(&mvobs->din_channel_scope[i],
				&mvps->osd_scope_pre[i], sizeof(struct osd_scope_s));
		else
			memcpy(&mvobs->din_channel_scope[i],
			       &scope_default,
				sizeof(struct osd_scope_s));
	}
	/*sub blend size check*/
	mvobs->input_width[OSD_SUB_BLEND0] = max_width;
	mvobs->input_width[OSD_SUB_BLEND1] = max_width;
	mvobs->input_height[OSD_SUB_BLEND0] = max_height;
	mvobs->input_height[OSD_SUB_BLEND1] = max_height;
	mvps->osdblend_output_width = max_width;
	mvps->osdblend_output_height = max_height;
	MESON_DRM_BLOCK("%s check done.\n", vblk->name);
	return 0;
}

#endif

static void osdblend_set_state(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state,
			       struct meson_vpu_block_state *old_state,
			       struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct meson_vpu_osdblend_state *mvobs;
	struct osdblend_reg_s *reg = osdblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0x0439, 0x043a};
	int i = 0;

	MESON_DRM_BLOCK("%s set_state called.\n", osdblend->base.name);
	mvobs = to_osdblend_state(state);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	/* coverity[null_field:SUPPRESS] */
	if (mvps->pipeline->osd_version <= OSD_V5) {
		mvobs->input_mask |= 5;
		for (i = 0; i < MAX_DIN_NUM; i++) {
			if (mvobs->din_channel_mux[i] == 0)
				mvobs->din_channel_mux[i] = 4;
		}

		for (i = 0; i < MAX_DIN_NUM; i++) {
			if (!(mvobs->input_osd_mask & BIT(i))) {
				memcpy(&mvobs->din_channel_scope[i],
					&scope_default, sizeof(struct osd_scope_s));
			}
		}

		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg_bits(VIU_OSD_BLEND_CTRL, 4, 29, 3);
	}

	mvobs->input_width[OSD_SUB_BLEND0] += mvps->osdblend_input_width_offset;
	mvobs->input_width[OSD_SUB_BLEND1] += mvps->osdblend_input_width_offset;
	for (i = 0; i < MAX_DIN_NUM; i++)
		mvobs->din_channel_scope[i].h_end += mvps->osd_scope_width_offset[i];

	#ifdef OSDBLEND_CHECK_METHOD_COMBINATION
	osdblend_layer_set(vblk, state->sub->reg_ops,
			   reg, osdblend, mvps);
	#else
	/* coverity[null_field:SUPPRESS] */
	osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);
	#endif
	/*osd dv core size same with blend0 size*/
	/* coverity[null_field:SUPPRESS] */
	if (vblk->pipeline->osd_version >= OSD_V1)
		/* coverity[null_field:SUPPRESS] */
		osd_dv_core_size_set(mvobs->input_width[OSD_SUB_BLEND0],
				     mvobs->input_height[OSD_SUB_BLEND0],
				     state->sub->reg_ops);

	MESON_DRM_BLOCK("%s set_state done.\n", osdblend->base.name);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void s5_osdblend_set_state(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state,
				   struct meson_vpu_block_state *old_state,
				   struct meson_vpu_sub_pipeline_state *mvps)
{
	int i;
	u32 max_height = 0, max_width = 0;
	struct meson_vpu_osdblend_state *mvobs;
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct osdblend_reg_s *reg = osdblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0xffff, 0xffff};
	int align_proc;

	MESON_DRM_BLOCK("%s set_state called.\n", osdblend->base.name);
	mvobs = to_osdblend_state(state);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	for (i = 0; i < MAX_DIN_NUM; i++) {
		memcpy(&mvobs->din_channel_scope[i], &scope_default,
				sizeof(struct osd_scope_s));
	}

	if (mvps->plane_info[0].blend_bypass)
		mvobs->din0_switch = 1;
	else
		mvobs->din0_switch = 0;

	if (mvps->more_60) {
		mvobs->din3_switch = 0;
		mvobs->blend1_switch = 0;
		mvobs->din_channel_mux[0] = OSD_CHANNEL1;
		mvobs->din_channel_mux[1] = OSD_CHANNEL_NUM;
		mvobs->din_channel_mux[2] = OSD_CHANNEL_NUM;
		mvobs->din_channel_mux[3] = OSD_CHANNEL_NUM;
		mvobs->input_mask |= 1 << DIN0;
		memcpy(&mvobs->din_channel_scope[0],
			       &mvps->osd_scope_pre[0],
				sizeof(struct osd_scope_s));
	} else {
		mvobs->din3_switch = 0;
		mvobs->blend1_switch = 0;
		mvobs->din_channel_mux[1] = OSD_CHANNEL_NUM;
		mvobs->din_channel_mux[2] = OSD_CHANNEL_NUM;

		if (mvps->plane_info[0].enable) {
			mvobs->din_channel_mux[DIN0] = OSD_CHANNEL2;
			mvobs->input_mask |= 1 << DIN0;
			memcpy(&mvobs->din_channel_scope[DIN1],
				   &mvps->osd_scope_pre[0],
				   sizeof(struct osd_scope_s));
		}

		if (mvps->plane_info[2].enable) {
			if (mvps->plane_info[2].zorder < mvps->plane_info[0].zorder) {
				mvobs->din_channel_mux[DIN0] = OSD_CHANNEL4;
				mvobs->din_channel_mux[DIN3] = OSD_CHANNEL2;
			} else {
				mvobs->din_channel_mux[DIN0] = OSD_CHANNEL2;
				mvobs->din_channel_mux[DIN3] = OSD_CHANNEL4;
			}

			mvobs->input_mask |= 1 << DIN3;
			memcpy(&mvobs->din_channel_scope[DIN3],
			       &mvps->osd_scope_pre[2],
				sizeof(struct osd_scope_s));
		}
	}

	for (i = 0; i < MAX_DIN_NUM; i++) {
		MESON_DRM_BLOCK("scope: %u, %u, %u, %u\n",
			mvps->osd_scope_pre[i].h_start,
			  mvps->osd_scope_pre[i].h_end, mvps->osd_scope_pre[i].v_start,
			  mvps->osd_scope_pre[i].v_end);

		if (max_width < mvps->osd_scope_pre[i].h_end + 1)
			max_width = mvps->osd_scope_pre[i].h_end + 1;
		if (max_height < mvps->osd_scope_pre[i].v_end + 1)
			max_height = mvps->osd_scope_pre[i].v_end + 1;
	}
	/*sub blend size check*/
	align_proc = mvps->more_4k ? BLEND_DIN_WIDTH_2_PIXEL_ALIGN :
					BLEND_DIN_WIDTH_4_PIXEL_ALIGN;

	mvobs->input_width[OSD_SUB_BLEND0] = ALIGN(max_width, align_proc);
	mvobs->input_width[OSD_SUB_BLEND1] = ALIGN(max_width, align_proc);
	mvobs->input_height[OSD_SUB_BLEND0] = max_height;
	mvobs->input_height[OSD_SUB_BLEND1] = max_height;

	/*blend dout size */
	if (mvps->more_4k) {
		mvps->blend_dout_hsize[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_HSIZE;
		mvps->blend_dout_vsize[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_VSIZE;
		mvps->blend_dout_hsize[OSD_SUB_BLEND1] = BLEND_DOUT_DEF_HSIZE;
		mvps->blend_dout_vsize[OSD_SUB_BLEND1] = BLEND_DOUT_DEF_VSIZE;
		mvobs->input_width[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_HSIZE;
		mvobs->input_height[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_VSIZE;
	} else {
		mvps->blend_dout_hsize[OSD_SUB_BLEND0] = ALIGN(max_width, 2);
		mvps->blend_dout_vsize[OSD_SUB_BLEND0] = max_height;
		mvps->blend_dout_hsize[OSD_SUB_BLEND1] = ALIGN(max_width, 2);
		mvps->blend_dout_vsize[OSD_SUB_BLEND1] = max_height;
	}

	/* coverity[null_field:SUPPRESS] */
	osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);

	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg(OSD_BLEND_DOUT0_SIZE,
			    (mvps->blend_dout_vsize[OSD_SUB_BLEND0] << 16) |
			    mvps->blend_dout_hsize[OSD_SUB_BLEND0]);

	if (mvps->plane_info[0].enable) {
		reg_ops->rdma_write_reg(OSD1_PROC_IN_SIZE,
				    (mvps->scaler_din_vsize[0] << 16) |
				    mvps->scaler_din_hsize[0] * 2);
		reg_ops->rdma_write_reg(OSD1_PROC_OUT_SIZE,
				    (mvps->scaler_dout_vsize[0] << 16) |
				    mvps->scaler_dout_hsize[0]);
	}

	if (mvps->plane_info[2].enable) {
		reg_ops->rdma_write_reg(OSD3_PROC_IN_SIZE,
				    (mvps->scaler_din_vsize[2] << 16) |
				    mvps->scaler_din_hsize[2] * 2);
		reg_ops->rdma_write_reg(OSD3_PROC_OUT_SIZE,
				    (mvps->scaler_dout_vsize[2] << 16) |
				    mvps->scaler_dout_hsize[2]);
	}

	if (mvps->more_4k)
		reg_ops->rdma_write_reg_bits(OSD_PI_BYPASS_EN, 0, 0, 1);
	else
		reg_ops->rdma_write_reg_bits(OSD_PI_BYPASS_EN, 1, 0, 1);

	//osd 1
	if (mvps->more_60) {
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 0, 2);
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 6, 4);
	} else {
		// bypass slice and go blend
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 2, 0, 2);
	}

	//osd 3
	if (mvps->more_60) {
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 4, 2);
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 3, 10, 4);
	} else {
		// bypass slice and go blend
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 2, 4, 2);
	}

	reg_ops->rdma_write_reg_bits(OSD_SYS_5MUX4_SEL, 0x1, 0, 20);
	if (mvps->plane_info[0].enable) {
		reg_ops->rdma_write_reg_bits(VIU_OSD1_MISC, 1, 17, 1);
		osd_dv_core_size_set_s5(mvps->scaler_din_hsize[0],
					mvps->scaler_din_vsize[0], OSD1_INDEX,
					reg_ops);
	}

	if (mvps->plane_info[2].enable) {
		reg_ops->rdma_write_reg_bits(VIU_OSD3_MISC, 1, 17, 1);
		osd_dv_core_size_set_s5(mvps->scaler_din_hsize[2],
					mvps->scaler_din_vsize[2], OSD3_INDEX,
					reg_ops);
	}

	MESON_DRM_BLOCK("%s set_state done.\n", osdblend->base.name);
}

enum osd_channel_e t3x_osd_index_to_channel(u8 osd_index, int more_60)
{
	if (osd_index == MESON_OSD1) {
		if (more_60)
			return OSD_CHANNEL1;
		else
			return OSD_CHANNEL2;
	} else if (osd_index == MESON_OSD2) {
		return OSD_CHANNEL3;
	} else if (osd_index == MESON_OSD3) {
		return OSD_CHANNEL4;
	}

	MESON_DRM_BLOCK("osd_index %d is invalid!\n", osd_index);
	return OSD_CHANNEL_NUM;
}

static void t3x_osdblend_set_state(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state,
				   struct meson_vpu_block_state *old_state,
				   struct meson_vpu_sub_pipeline_state *mvps)
{
	int i, mask = 0;
	u32 max_height = 0, max_width = 0, osd_num = 0;
	struct meson_vpu_osdblend_state *mvobs;
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct osdblend_reg_s *reg = osdblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0xffff, 0xffff};
	struct osd_zorder_s osdblend_t3x_din[MESON_MAX_OSDS] = {
		{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}
	};
	bool has_x_reverse;
	int align_proc;
	int osd_index, scope_index;
	enum osd_channel_e osd_channel;

	MESON_DRM_BLOCK("%s set_state called.\n", osdblend->base.name);
	mvobs = to_osdblend_state(state);

	has_x_reverse =
		(mvps->plane_info[OSD3_SLICE1].rotation & DRM_MODE_REFLECT_X) &&
		(mvps->plane_info[OSD1_SLICE0].rotation & DRM_MODE_REFLECT_X);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	for (i = 0; i < MAX_DIN_NUM; i++) {
		memcpy(&mvobs->din_channel_scope[i], &scope_default,
				sizeof(struct osd_scope_s));
		mvobs->din_channel_mux[i] = OSD_CHANNEL_NUM;
	}

	if (mvps->plane_info[0].blend_bypass)
		mvobs->din0_switch = 1;
	else
		mvobs->din0_switch = 0;

	mvobs->din3_switch = 0;
	mvobs->blend1_switch = 0;
	mvobs->input_mask = 0;

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		/* coverity[null_field:SUPPRESS] */
		if (mvps->plane_info[i].enable &&
			mvps->plane_info[i].crtc_index == state->sub->index) {
			if (mvps->more_60 && i == MESON_OSD3)
				continue;
			osd_channel = t3x_osd_index_to_channel(i, mvps->more_60);
			if (osd_channel < OSD_CHANNEL1 || osd_channel > OSD_CHANNEL4)
				continue;
			scope_index = osd_channel - 1;
			memcpy(&mvobs->din_channel_scope[scope_index],
				&mvps->osd_scope_pre[i],
				sizeof(struct osd_scope_s));
			osdblend_t3x_din[osd_num].zorder = mvps->plane_info[i].zorder;
			osdblend_t3x_din[osd_num].plane_index = i;
			osd_num++;
		}
	}
	/* sort by zorder from smallest to largest */
	sort_osd_by_zorder(osdblend_t3x_din, osd_num);

	for (i = 0; i < osd_num; i++) {
		if (mask == MAX_DIN_NUM - 1)
			break;
		/*set corresponding osd path index (2/3/4) for din_channel_mux*/
		osd_index = osdblend_t3x_din[i].plane_index;
		osd_channel = t3x_osd_index_to_channel(osd_index, mvps->more_60);
		mvobs->din_channel_mux[mask] = osd_channel;
		mvobs->input_mask |= 1 << mask;
		mask++;
	}

	for (i = 0; i < MAX_DIN_NUM; i++) {
		MESON_DRM_BLOCK("osd:%d, scope:%u, %u, %u, %u\n",
			i,
			mvps->osd_scope_pre[i].h_start, mvps->osd_scope_pre[i].h_end,
			mvps->osd_scope_pre[i].v_start, mvps->osd_scope_pre[i].v_end);

		if (max_width < mvps->osd_scope_pre[i].h_end + 1)
			max_width = mvps->osd_scope_pre[i].h_end + 1;
		if (max_height < mvps->osd_scope_pre[i].v_end + 1)
			max_height = mvps->osd_scope_pre[i].v_end + 1;
	}
	/*sub blend size check*/
	align_proc = mvps->more_4k ? BLEND_DIN_WIDTH_2_PIXEL_ALIGN :
					BLEND_DIN_WIDTH_4_PIXEL_ALIGN;

	mvobs->input_width[OSD_SUB_BLEND0] = ALIGN(max_width, align_proc);
	mvobs->input_width[OSD_SUB_BLEND1] = ALIGN(max_width, align_proc);
	mvobs->input_height[OSD_SUB_BLEND0] = max_height;
	mvobs->input_height[OSD_SUB_BLEND1] = max_height;

	/*blend dout size */
	if (mvps->more_4k) {
		mvps->blend_dout_hsize[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_HSIZE;
		mvps->blend_dout_vsize[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_VSIZE;
		mvps->blend_dout_hsize[OSD_SUB_BLEND1] = BLEND_DOUT_DEF_HSIZE;
		mvps->blend_dout_vsize[OSD_SUB_BLEND1] = BLEND_DOUT_DEF_VSIZE;
		mvobs->input_width[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_HSIZE;
		mvobs->input_height[OSD_SUB_BLEND0] = BLEND_DOUT_DEF_VSIZE;
	} else {
		mvps->blend_dout_hsize[OSD_SUB_BLEND0] = ALIGN(max_width, 2);
		mvps->blend_dout_vsize[OSD_SUB_BLEND0] = max_height;
		mvps->blend_dout_hsize[OSD_SUB_BLEND1] = ALIGN(max_width, 2);
		mvps->blend_dout_vsize[OSD_SUB_BLEND1] = max_height;
	}

	/* coverity[null_field:SUPPRESS] */
	osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);

	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg(OSD_BLEND_DOUT0_SIZE,
			    (mvps->blend_dout_vsize[OSD_SUB_BLEND0] << 16) |
			    mvps->blend_dout_hsize[OSD_SUB_BLEND0]);

	if (mvps->plane_info[0].enable) {
		reg_ops->rdma_write_reg(OSD1_PROC_IN_SIZE,
				    (mvps->scaler_din_vsize[0] << 16) |
				    mvps->scaler_din_hsize[0] * 2);
		reg_ops->rdma_write_reg(OSD1_PROC_OUT_SIZE,
				    (mvps->scaler_dout_vsize[0] << 16) |
				    mvps->scaler_dout_hsize[0]);
	}

	if (mvps->plane_info[1].enable) {
		reg_ops->rdma_write_reg(OSD2_PROC_IN_SIZE,
				    (mvps->scaler_din_vsize[1] << 16) |
				    mvps->scaler_din_hsize[1] * 2);
		reg_ops->rdma_write_reg(OSD2_PROC_OUT_SIZE,
				    (mvps->scaler_dout_vsize[1] << 16) |
				    mvps->scaler_dout_hsize[1]);
	}

	if (mvps->plane_info[2].enable &&
	    mvps->plane_info[2].crtc_index == 0) {
		reg_ops->rdma_write_reg(OSD3_PROC_IN_SIZE,
				    (mvps->scaler_din_vsize[2] << 16) |
				    mvps->scaler_din_hsize[2] * 2);
		reg_ops->rdma_write_reg(OSD3_PROC_OUT_SIZE,
				    (mvps->scaler_dout_vsize[2] << 16) |
				    mvps->scaler_dout_hsize[2]);
	}

	if (mvps->more_4k)
		reg_ops->rdma_write_reg_bits(OSD_PI_BYPASS_EN, 0, 0, 1);
	else
		reg_ops->rdma_write_reg_bits(OSD_PI_BYPASS_EN, 1, 0, 1);

	//osd 1
	if (mvps->more_60) {
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 0, 2);
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 6, 4);
	} else {
		// bypass slice and go blend
		reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 2, 0, 2);
	}

	//osd 2
	reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 2, 2, 2);

	//osd 3
	if (mvps->plane_info[2].crtc_index == 0) {
		if (mvps->more_60) {
			reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 4, 2);
			if (!has_x_reverse) {
				reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 3, 10, 4);
			} else {
				reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 3, 6, 4);
				reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 1, 10, 4);
			}

		} else {
			// bypass slice and go blend
			reg_ops->rdma_write_reg_bits(OSD_PROC_1MUX3_SEL, 2, 4, 2);
		}
	}

	reg_ops->rdma_write_reg_bits(OSD_SYS_5MUX4_SEL, 0x1, 0, 4);

	if (mvps->plane_info[0].enable) {
		reg_ops->rdma_write_reg_bits(VIU_OSD1_MISC, 1, 17, 1);
		osd_dv_core_size_set_s5(mvps->scaler_din_hsize[0],
					mvps->scaler_din_vsize[0], OSD1_INDEX,
					reg_ops);
	}

	if (mvps->plane_info[1].enable) {
		reg_ops->rdma_write_reg_bits(VIU_OSD2_MISC, 1, 17, 1);
		osd_dv_core_size_set_s5(mvps->scaler_din_hsize[1],
					mvps->scaler_din_vsize[1], OSD2_INDEX,
					reg_ops);
	}

	if (mvps->plane_info[2].enable) {
		reg_ops->rdma_write_reg_bits(VIU_OSD3_MISC, 1, 17, 1);
		osd_dv_core_size_set_s5(mvps->scaler_din_hsize[2],
					mvps->scaler_din_vsize[2], OSD3_INDEX,
					reg_ops);
	}

	MESON_DRM_BLOCK("%s set_state done.\n", osdblend->base.name);
}

static void txhd2_osdblend_set_state(struct meson_vpu_block *vblk,
				     struct meson_vpu_block_state *state,
				     struct meson_vpu_block_state *old_state,
				     struct meson_vpu_sub_pipeline_state *mvps)
{
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);
	/*osd path dout alpha divider, default = 0*/
	/* coverity[null_field:SUPPRESS] */
	reg_ops->rdma_write_reg_bits(VIU_OSD_BLEND_CTRL, 0, 0, 1);
	reg_ops->rdma_write_reg_bits(VIU_OSD_BLEND_CTRL1, 0, 0, 1);

	MESON_DRM_BLOCK("%s set_state done.\n", vblk->name);
}

static void s7d_osdblend_set_state(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state,
			       struct meson_vpu_block_state *old_state,
			       struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct meson_vpu_osdblend_state *mvobs;
	struct osdblend_reg_s *reg = osdblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct osd_scope_s scope_default = {0xffff, 0xffff, 0x0439, 0x043a};
	int i = 0;

	MESON_DRM_BLOCK("%s set_state called.\n", osdblend->base.name);
	mvobs = to_osdblend_state(state);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	/* coverity[null_field:SUPPRESS] */
	if (mvps->pipeline->osd_version <= OSD_V5) {
		mvobs->input_mask |= 5;
		for (i = 0; i < MAX_DIN_NUM; i++) {
			if (mvobs->din_channel_mux[i] == 0)
				mvobs->din_channel_mux[i] = 4;
		}

		for (i = 0; i < MAX_DIN_NUM; i++) {
			if (!(mvobs->input_osd_mask & BIT(i))) {
				memcpy(&mvobs->din_channel_scope[i],
					&scope_default, sizeof(struct osd_scope_s));
			}
		}

		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg_bits(VIU_OSD_BLEND_CTRL, 4, 29, 3);
	}

	if (osdblend->gfcd_global_alpha_policy) {
		mvobs->din_channel_mux[DIN0] = OSD_CHANNEL3;
		mvobs->din_channel_scope[DIN2].h_start = 0x1fff;
		mvobs->din_channel_scope[DIN2].h_end = 0x1fff;
		mvobs->din_channel_scope[DIN2].v_start = 0x043a;
		mvobs->din_channel_scope[DIN2].v_end = 0x0439;
		mvobs->din_channel_mux[DIN2] = OSD_CHANNEL4;
		mvobs->din_channel_scope[DIN3].h_start = 0x1fff;
		mvobs->din_channel_scope[DIN3].h_end = 0x1fff;
		mvobs->din_channel_scope[DIN3].v_start = 0x043a;
		mvobs->din_channel_scope[DIN3].v_end = 0x0439;
	}

	mvobs->input_width[OSD_SUB_BLEND0] += mvps->osdblend_input_width_offset;
	mvobs->input_width[OSD_SUB_BLEND1] += mvps->osdblend_input_width_offset;
	for (i = 0; i < MAX_DIN_NUM; i++)
		mvobs->din_channel_scope[i].h_end += mvps->osd_scope_width_offset[i];

	#ifdef OSDBLEND_CHECK_METHOD_COMBINATION
	osdblend_layer_set(vblk, state->sub->reg_ops,
			   reg, osdblend, mvps);
	#else
	if (osdblend->gfcd_global_alpha_policy) {
		/* coverity[null_field:SUPPRESS] */
		s7d_osdblend_global_alpha_set(vblk, state->sub->reg_ops, mvps);
		/* coverity[null_field:SUPPRESS] */
		s7d_osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);
	} else {
		osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);
	}
	#endif
	/*osd dv core size same with blend0 size*/
	/* coverity[null_field:SUPPRESS] */
	if (vblk->pipeline->osd_version >= OSD_V1)
		/* coverity[null_field:SUPPRESS] */
		osd_dv_core_size_set(mvobs->input_width[OSD_SUB_BLEND0],
				     mvobs->input_height[OSD_SUB_BLEND0],
				     state->sub->reg_ops);

	MESON_DRM_BLOCK("%s set_state done.\n", osdblend->base.name);
}

/*
 * based on osdblend_set_state, have three changes:
 * 1.remove the patch of osd_version <= OSD_V5
 * 2.remove GFCD eco resolution
 * 3.remove write dv register because it leads to system halt
 */
static void t6w_osdblend_set_state(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state,
			       struct meson_vpu_block_state *old_state,
			       struct meson_vpu_sub_pipeline_state *mvps)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct meson_vpu_osdblend_state *mvobs;
	struct osdblend_reg_s *reg = osdblend->reg;

	MESON_DRM_BLOCK("%s set_state called.\n", osdblend->base.name);
	mvobs = to_osdblend_state(state);

	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	#ifdef OSDBLEND_CHECK_METHOD_COMBINATION
	osdblend_layer_set(vblk, state->sub->reg_ops,
			   reg, osdblend, mvps);
	#else
	/* coverity[null_field:SUPPRESS] */
	osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);
	#endif
	MESON_DRM_BLOCK("%s set_state done.\n", osdblend->base.name);
}

static void osd_sr_size_set(u32 h_size, u32 v_size, struct rdma_reg_ops *reg_ops)
{
	reg_ops->rdma_write_reg(OSD_SR_SIZE, (v_size << 16) | h_size);
}

static void a9_osdblend_set_state(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state,
			       struct meson_vpu_block_state *old_state,
			       struct meson_vpu_sub_pipeline_state *mvps)
{
	int osd4_enable, osd5_enable;
	unsigned int osd4_zorder, osd5_zorder, blend_hsize;
	unsigned int din0_h_start, din0_h_end, din0_v_start, din0_v_end;
	unsigned int din1_h_start, din1_h_end, din1_v_start, din1_v_end;
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct meson_vpu_osdblend_state *mvobs;
	struct osdblend_reg_s *reg = osdblend->reg;
	/*
	 * vpu_pipeline_osd_update() and vpu_osd_pipeline_update() validate block
	 * ops/pipeline/priv, state->sub->reg_ops and the new pipeline state before
	 * update_state/enable. Derived base members and local pipeline aliases refer to the
	 * same checked objects.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct rdma_reg_ops *reg_ops = state->sub->reg_ops;
	struct osd_scope_s scope_default = {0, 0, 0, 0};

	MESON_DRM_BLOCK("%s set_state called.\n", osdblend->base.name);
	mvobs = to_osdblend_state(state);

	/* coverity[null_field:SUPPRESS] */
	if (vblk->ops->init_register)
		/* coverity[null_field:SUPPRESS] */
		vblk->ops->init_register(vblk, state);

	// check which osd layer connect to osdblend2
	osd4_enable = mvps->plane_info[3].enable;
	osd5_enable = mvps->plane_info[4].enable;
	osd4_zorder = osd4_enable ? mvps->plane_info[3].zorder : 0;
	osd5_zorder = osd5_enable ? mvps->plane_info[4].zorder : 0;

	if (osd4_enable) {
		din0_h_start = mvps->plane_info[3].dst_x;
		din0_h_end = mvps->osd_scope_pre[3].h_end;
		din0_v_start = mvps->plane_info[3].dst_y;
		din0_v_end = mvps->osd_scope_pre[3].v_end;
	} else {
		din0_h_start = 0;
		din0_h_end = 0;
		din0_v_start = 0;
		din0_v_end = 0;
	}

	if (osd5_enable) {
		din1_h_start = mvps->plane_info[4].dst_x;
		din1_h_end = mvps->osd_scope_pre[4].h_end;
		din1_v_start = mvps->plane_info[4].dst_y;
		din1_v_end = mvps->osd_scope_pre[4].v_end;
	} else {
		din1_h_start = 0;
		din1_h_end = 0;
		din1_v_start = 0;
		din1_v_end = 0;
	}

	scope_default.h_start = 0;
	scope_default.v_start = 0;
	if (osd4_enable && osd5_enable) {
		scope_default.h_end = max(din0_h_end, din1_h_end);
		scope_default.v_end = max(din0_v_end, din1_v_end);
	} else if (osd4_enable && !osd5_enable) {
		scope_default.h_end = din0_h_end;
		scope_default.v_end = din0_v_end;
	} else if (!osd4_enable && osd5_enable) {
		scope_default.h_end = din1_h_end;
		scope_default.v_end = din1_v_end;
	} else {
		scope_default.h_end = 0;
		scope_default.v_end = 0;
	}

	if (vblk->index == 0) {
		#ifdef OSDBLEND_CHECK_METHOD_COMBINATION
		osdblend_layer_set(vblk, state->sub->reg_ops,
				   reg, osdblend, mvps);
		#else
		/* coverity[null_field:SUPPRESS] */
		osdblend_hw_update(vblk, state->sub->reg_ops, reg, mvobs);
		#endif
		/*osd dv core size same with blend0 size*/
		/* coverity[null_field:SUPPRESS] */
		if (vblk->pipeline->osd_version >= OSD_V1)
			/* coverity[null_field:SUPPRESS] */
			osd_dv_core_size_set(mvobs->input_width[OSD_SUB_BLEND0],
					     mvobs->input_height[OSD_SUB_BLEND0],
					     state->sub->reg_ops);

		if (osd4_enable || osd5_enable) {
			/* coverity[null_field:SUPPRESS] */
			osd_din_channel_mux_set(vblk, reg_ops, reg, 4, DIN3);
			osd_din3_input_enable_set(vblk, reg_ops, reg, true);
			osd_din3_scope_set(vblk, reg_ops, reg, scope_default);
		}

		/* update sr size register */
		/* coverity[null_field:SUPPRESS] */
		osd_sr_size_set(mvobs->input_width[OSD_SUB_BLEND0],
				mvobs->input_height[OSD_SUB_BLEND0],
				state->sub->reg_ops);
	} else {
		if (!osd4_enable && !osd5_enable) {
			/*blend en*/
			/* coverity[null_field:SUPPRESS] */
			reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, 0, 2, 1);

			/*din enable*/
			reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, osd4_enable, 0, 1);
			reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, osd5_enable, 1, 1);
			return;
		}

		blend_hsize = scope_default.h_end + 1;
		osd4_enable = mvps->plane_info[3].enable;
		osd5_enable = mvps->plane_info[4].enable;

		/* coverity[null_field:SUPPRESS] */
		reg_ops->rdma_write_reg_bits(OSD45_DIN0_HSCOPE, din0_h_end, 0, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN0_HSCOPE, din0_h_start, 16, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN0_VSCOPE, din0_v_end, 0, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN0_VSCOPE, din0_v_start, 16, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN1_HSCOPE, din1_h_end, 0, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN1_HSCOPE, din1_h_start, 16, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN1_VSCOPE, din1_v_end, 0, 13);
		reg_ops->rdma_write_reg_bits(OSD45_DIN1_VSCOPE, din1_v_start, 16, 13);

		/*blend_hsize */
		reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL1, blend_hsize, 16, 13);

		/*dummy data*/
		reg_ops->rdma_write_reg(OSD45_DUMMY_DATA, 0);
		/*dummy alpha*/
		reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL1, 0, 0, 9);

		/*zorder*/
		if (osd4_enable && osd5_enable && osd4_zorder > osd5_zorder)
			reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, 1, 9, 1);
		else
			reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, 0, 9, 1);

		/*premult config 0*/
		reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, 0, 4, 2);
		/*like osd_blend_doutXXXX_div_config*/
		/*reg_alp_mapping_mode*/
		reg_ops->rdma_write_reg_bits(DIV_ALPHA, 0x3, 0, 2);
		/*reg_div_alpha_en*/
		reg_ops->rdma_write_reg_bits(DIV_ALPHA, 0x1, 4, 1);
		/*reg_alp_mapping_mode*/
		reg_ops->rdma_write_reg_bits(DIV_ALPHA, 0x3, 6, 2);
		/*reg_div_alpha_en*/
		reg_ops->rdma_write_reg_bits(DIV_ALPHA, 0x1, 10, 1);

		/*blend en*/
		reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, 1, 2, 1);

		/*din enable*/
		reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, osd4_enable, 0, 1);
		reg_ops->rdma_write_reg_bits(OSD45_BLEND_CTRL0, osd5_enable, 1, 1);
	}

	MESON_DRM_BLOCK("%s set_state done.\n", osdblend->base.name);
}
#endif

static void osdblend_hw_enable(struct meson_vpu_block *vblk,
			       struct meson_vpu_block_state *state)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);

	MESON_DRM_BLOCK("%s enable called.\n", osdblend->base.name);
}

static void osdblend_hw_disable(struct meson_vpu_block *vblk,
				struct meson_vpu_sub_pipeline *sub_pipeline)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);

	MESON_DRM_BLOCK("%s disable called.\n", osdblend->base.name);
}

static void osdblend_dump_register(struct drm_printer *p,
					struct meson_vpu_block *vblk)
{
	u32 value, reg_addr;
	struct meson_vpu_osdblend *osdblend;
	struct osdblend_reg_s *reg;

	osdblend = to_osdblend_block(vblk);
	reg = osdblend->reg;

	if (vblk->index == 0) {
		reg_addr = reg->viu_osd_blend_ctrl;
		value = meson_drm_read_reg(reg->viu_osd_blend_ctrl);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "VIU_OSD_BLEND_CTRL",
			reg_addr, value);

		reg_addr = reg->viu_osd_blend_din0_scope_h;
		value = meson_drm_read_reg(reg->viu_osd_blend_din0_scope_h);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN0_SCOPE_H", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din0_scope_v;
		value = meson_drm_read_reg(reg->viu_osd_blend_din0_scope_v);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN0_SCOPE_V", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din1_scope_h;
		value = meson_drm_read_reg(reg->viu_osd_blend_din1_scope_h);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN1_SCOPE_H", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din1_scope_v;
		value = meson_drm_read_reg(reg->viu_osd_blend_din1_scope_v);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN1_SCOPE_V", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din2_scope_h;
		value = meson_drm_read_reg(reg->viu_osd_blend_din2_scope_h);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN2_SCOPE_H", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din2_scope_v;
		value = meson_drm_read_reg(reg->viu_osd_blend_din2_scope_v);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN2_SCOPE_V", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din3_scope_h;
		value = meson_drm_read_reg(reg->viu_osd_blend_din3_scope_h);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VIU_OSD_BLEND_DIN3_SCOPE_H", reg_addr, value);

		reg_addr = reg->viu_osd_blend_din3_scope_v;
		value = meson_drm_read_reg(reg->viu_osd_blend_din3_scope_v);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
				"VIU_OSD_BLEND_DIN3_SCOPE_V", reg_addr, value);

		reg_addr = reg->viu_osd_blend_dummy_data0;
		value = meson_drm_read_reg(reg->viu_osd_blend_dummy_data0);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VIU_OSD_BLEND_DUMMY_DATA0", reg_addr, value);

		reg_addr = reg->viu_osd_blend_dummy_alpha;
		value = meson_drm_read_reg(reg->viu_osd_blend_dummy_alpha);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VIU_OSD_BLEND_DUMMY_ALPHA", reg_addr, value);

		reg_addr = reg->viu_osd_blend0_size;
		value = meson_drm_read_reg(reg->viu_osd_blend0_size);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VIU_OSD_BLEND_BLEND0_SIZE", reg_addr, value);

		reg_addr = reg->viu_osd_blend1_size;
		value = meson_drm_read_reg(reg->viu_osd_blend1_size);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VIU_OSD_BLEND_BLEND1_SIZE", reg_addr, value);

		reg_addr = reg->viu_osd_blend_ctrl1;
		value = meson_drm_read_reg(reg->viu_osd_blend_ctrl1);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n",
			"VIU_OSD_BLEND_CTRL1", reg_addr, value);
	} else if (vblk->index == 1) {
		reg_addr = OSD45_DIN0_HSCOPE;
		value = meson_drm_read_reg(OSD45_DIN0_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_DIN0_HSCOPE",
			reg_addr, value);

		reg_addr = OSD45_DIN0_VSCOPE;
		value = meson_drm_read_reg(OSD45_DIN0_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_DIN0_VSCOPE",
			reg_addr, value);

		reg_addr = OSD45_DIN1_HSCOPE;
		value = meson_drm_read_reg(OSD45_DIN1_HSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_DIN1_HSCOPE",
			reg_addr, value);

		reg_addr = OSD45_DIN1_VSCOPE;
		value = meson_drm_read_reg(OSD45_DIN1_VSCOPE);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_DIN1_VSCOPE",
			reg_addr, value);

		reg_addr = OSD45_BLEND_CTRL1;
		value = meson_drm_read_reg(OSD45_BLEND_CTRL1);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_BLEND_CTRL1",
			reg_addr, value);

		reg_addr = OSD45_BLEND_CTRL0;
		value = meson_drm_read_reg(OSD45_BLEND_CTRL0);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_BLEND_CTRL0",
			reg_addr, value);

		reg_addr = DIV_ALPHA;
		value = meson_drm_read_reg(DIV_ALPHA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "DIV_ALPHA",
			reg_addr, value);

		reg_addr = OSD45_DUMMY_DATA;
		value = meson_drm_read_reg(OSD45_DUMMY_DATA);
		drm_printf(p, "%-35s\t\taddr: 0x%04X\tvalue: 0x%08X\n", "OSD45_DUMMY_DATA",
			reg_addr, value);
	}
}

static void osdblend_register_init(struct meson_vpu_block *vblk,
		struct meson_vpu_block_state *state)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct osd_dummy_data_s dummy_data = {0x80, 0x80, 0x80};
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

	/*dummy data/alpha config*/
	osd_blend_dummy_data_set(vblk, reg_ops, osdblend->reg, dummy_data);
	reg_ops->rdma_write_reg(osdblend->reg->viu_osd_blend_dummy_data0, 0);

	/*reset blend ctrl hold line*/
	reg_ops->rdma_write_reg_bits(osdblend->reg->viu_osd_blend_ctrl, 0, 29, 3);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", osdblend->base.name);
}

static void osdblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);

	osdblend->reg = &osdblend_reg;

	MESON_DRM_BLOCK("%s hw_init called.\n", osdblend->base.name);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void txhd2_osdblend_hw_init(struct meson_vpu_block *vblk)
{
	MESON_DRM_BLOCK("%s hw_init called.\n", vblk->name);
}

static void s5_osdblend_register_init(struct meson_vpu_block *vblk,
		struct meson_vpu_block_state *state)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct osd_dummy_data_s dummy_data = {0x80, 0x80, 0x80};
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

	/*dummy data/alpha config*/
	osd_blend_dummy_data_set(vblk, reg_ops, osdblend->reg, dummy_data);
	reg_ops->rdma_write_reg(osdblend->reg->viu_osd_blend_dummy_data0, 0);

	/*reset blend ctrl hold line*/
	reg_ops->rdma_write_reg_bits(osdblend->reg->viu_osd_blend_ctrl, 4, 29, 3);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", osdblend->base.name);
}

static void s5_osdblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);

	osdblend->reg = &osdblend_s5_reg;

	MESON_DRM_BLOCK("%s hw_init called.\n", osdblend->base.name);
}

static void s7d_osdblend_register_init(struct meson_vpu_block *vblk,
		struct meson_vpu_block_state *state)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	struct osd_dummy_data_s dummy_data = {0x80, 0x80, 0x80};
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

	/*dummy data/alpha config*/
	osd_blend_dummy_data_set(vblk, reg_ops, osdblend->reg, dummy_data);
	reg_ops->rdma_write_reg(osdblend->reg->viu_osd_blend_dummy_data0, 0);

	/* core0&core1 used for global alpha, range:0~0x100
	 * core2 still is dummy alpha
	 */
	if (osdblend->gfcd_global_alpha_policy)
		meson_drm_write_reg(osdblend->reg->viu_osd_blend_dummy_alpha, 0x10080000);

	/*reset blend ctrl hold line*/
	reg_ops->rdma_write_reg_bits(osdblend->reg->viu_osd_blend_ctrl, 0, 29, 3);

	vblk->init_done = 1;
	MESON_DRM_BLOCK("%s register_init called.\n", osdblend->base.name);
}

static void s7d_osdblend_hw_init(struct meson_vpu_block *vblk)
{
	struct meson_vpu_osdblend *osdblend = to_osdblend_block(vblk);
	/*
	 * VPU_PIPELINE_HW_INIT() validates vblk->ops, vblk->pipeline and pipeline->priv
	 * before the init callback. Derived block base members refer to that same checked
	 * vblk.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct meson_drm *priv = vblk->pipeline->priv;

	osdblend->reg = &osdblend_reg;
	/* coverity[null_field:SUPPRESS] */
	osdblend->gfcd_global_alpha_policy =
		!!(priv->of_conf.gfcd_mask & BIT(GFCD_GLOBAL_ALPHA));

	MESON_DRM_BLOCK("%s hw_init called.\n", osdblend->base.name);
}

#endif

struct meson_vpu_block_ops osdblend_ops = {
	.check_state = osdblend_check_state,
	.update_state = osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = osdblend_dump_register,
	.init = osdblend_hw_init,
	.init_register = osdblend_register_init,
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
struct meson_vpu_block_ops txhd2_osdblend_ops = {
	.check_state = txhd2_osdblend_check_state,
	.update_state = txhd2_osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = NULL,
	.init = txhd2_osdblend_hw_init,
};

struct meson_vpu_block_ops s5_osdblend_ops = {
	.check_state = s5_osdblend_check_state,
	.update_state = s5_osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = osdblend_dump_register,
	.init = s5_osdblend_hw_init,
	.init_register = s5_osdblend_register_init,
};

struct meson_vpu_block_ops t3x_osdblend_ops = {
	.check_state = s5_osdblend_check_state,
	.update_state = t3x_osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = osdblend_dump_register,
	.init = s5_osdblend_hw_init,
	.init_register = s5_osdblend_register_init,
};

struct meson_vpu_block_ops s7d_osdblend_ops = {
	.check_state = s7d_osdblend_check_state,
	.update_state = s7d_osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = osdblend_dump_register,
	.init = s7d_osdblend_hw_init,
	.init_register = s7d_osdblend_register_init,
};

struct meson_vpu_block_ops t6w_osdblend_ops = {
	.check_state = osdblend_check_state,
	.update_state = t6w_osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = osdblend_dump_register,
	.init = osdblend_hw_init,
	.init_register = osdblend_register_init,
};

struct meson_vpu_block_ops a9_osdblend_ops = {
	.check_state = a9_osdblend_check_state,
	.update_state = a9_osdblend_set_state,
	.enable = osdblend_hw_enable,
	.disable = osdblend_hw_disable,
	.dump_register = osdblend_dump_register,
	.init = s7d_osdblend_hw_init,
	.init_register = s7d_osdblend_register_init,
};
#endif
