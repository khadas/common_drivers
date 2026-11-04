// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

#define C4_ISP_DISP_REG(reg, id) ((reg) + (id) * 0x100)

#define C4_ISP_PPS_LUT_H_NUM 33

enum c4_isp_pps_coef_type {
	PPS_VCOEF_0 = 0,
	PPS_VCOEF_1,
	PPS_HCOEF_0,
	PPS_HCOEF_1,
};

static int c4_isp_pps_lut_tap4[C4_ISP_PPS_LUT_H_NUM][4] = {
	{ 0, 128,  0,  0}, { 0, 127,  1,  0}, {-1, 127,  2,  0},
	{-3, 127,  4,  0}, {-4, 127,  5,  0}, {-4, 126,  6,  0},
	{-5, 126,  8, -1}, {-6, 125, 10, -1}, {-6, 123, 12, -1},
	{-7, 122, 14, -1}, {-7, 120, 16, -1}, {-8, 120, 18, -2},
	{-8, 118, 20, -2}, {-8, 116, 22, -2}, {-9, 115, 24, -2},
	{-9, 113, 27, -3}, {-9, 111, 29, -3}, {-9, 109, 31, -3},
	{-9, 107, 34, -4}, {-9, 104, 37, -4}, {-9, 102, 39, -4},
	{-9, 100, 42, -5}, {-9,  98, 44, -5}, {-9,  95, 47, -5},
	{-9,  93, 50, -6}, {-9,  90, 53, -6}, {-9,  88, 55, -6},
	{-9,  86, 58, -7}, {-9,  83, 61, -7}, {-9,  80, 64, -7},
	{-8,  77, 66, -7}, {-8,  75, 69, -8}, {-8,  72, 72, -8},
};

static int c4_isp_pps_lut_tap8[C4_ISP_PPS_LUT_H_NUM][8] = {
	{0,    0,   0, 128,  0,   0,  0,   0},
	{-1,   1,   0, 127,  2,  -1,  1,  -1},
	{-1,   2,  -2, 127,  4,  -2,  1,  -1},
	{-2,   3,  -4, 127,  6,  -3,  2,  -1},
	{-3,   4,  -7, 127, 10,  -4,  3,  -2},
	{-3,   5,  -9, 127, 12,  -5,  3,  -2},
	{-4,   6, -11, 127, 15,  -6,  4,  -3},
	{-4,   7, -13, 127, 16,  -7,  5,  -3},
	{-5,   7, -14, 127, 20,  -8,  5,  -4},
	{-5,   8, -16, 127, 21,  -9,  6,  -4},
	{-6,   9, -17, 127, 24, -11,  7,  -5},
	{-6,  10, -18, 126, 26, -12,  7,  -5},
	{-7,  10, -20, 127, 29, -13,  8,  -6},
	{-7,  11, -21, 124, 32, -14,  9,  -6},
	{-8,  12, -22, 124, 35, -15,  9,  -7},
	{-8,  12, -23, 123, 37, -16, 10,  -7},
	{-9,  13, -24, 121, 40, -17, 11,  -7},
	{-9,  14, -25, 120, 43, -18, 11,  -8},
	{-10, 14, -26, 119, 46, -19, 12,  -8},
	{-10, 15, -27, 118, 49, -20, 12,  -9},
	{-10, 15, -27, 115, 52, -21, 13,  -9},
	{-10, 15, -28, 114, 55, -22, 13,  -9},
	{-11, 16, -28, 112, 58, -23, 14, -10},
	{-11, 16, -29, 111, 61, -24, 14, -10},
	{-11, 16, -29, 107, 64, -24, 15, -10},
	{-11, 17, -29, 104, 67, -25, 15, -10},
	{-11, 17, -29, 103, 70, -26, 15, -11},
	{-12, 17, -29, 100, 73, -26, 16, -11},
	{-12, 17, -29,  98, 76, -27, 16, -11},
	{-12, 17, -29,  96, 79, -28, 16, -11},
	{-12, 17, -29,  92, 82, -28, 17, -11},
	{-12, 17, -29,  90, 85, -29, 17, -11},
	{-12, 17, -29,  88, 88, -29, 17, -12},
};

void c4_isp_disp_cfg_scan(struct c4_isp_resizer *rsz)
{
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_SCALE_TILE_NUM, rsz->id),
			  DISP_SCALE_TILE_NUM_OVNUM(1) |
			  DISP_SCALE_TILE_NUM_OHNUM(1) |
			  DISP_SCALE_TILE_NUM_IVNUM(1) |
			  DISP_SCALE_TILE_NUM_IHNUM(1));

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_OUT_HPOS0_LUMA, rsz->id),
			  DISP_OUT_HPOS0_LUMA_OUT_HBGN0(0) |
			  DISP_OUT_HPOS0_LUMA_OUT_HEND0(rsz->dst_hsize - 1));
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_OUT_VPOS0_LUMA, rsz->id),
			  DISP_OUT_VPOS0_LUMA_OUT_VBGN0(0) |
			  DISP_OUT_VPOS0_LUMA_OUT_VEND0(rsz->dst_vsize - 1));

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_HALIVE, rsz->id), 1);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_VALIVE, rsz->id), 1);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_HALIVE1, rsz->id), 0);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_VALIVE1, rsz->id), 0);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_HALIVE2, rsz->id), 0);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_VALIVE2, rsz->id), 0);
}

void c4_isp_disp_cfg_out(struct c4_isp_resizer *rsz)
{
	enum c4_isp_resizer_ids id = rsz->id;

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_OUT_SIZE, id),
			  DISP_OUT_SIZE_VSIZE(rsz->dst_vsize) |
			  DISP_OUT_SIZE_HSIZE(rsz->dst_hsize));
}

void c4_isp_disp_cfg_tile(struct c4_isp_resizer *rsz)
{
	enum c4_isp_resizer_ids id = rsz->id;
	struct c4_isp_pps_params *hsc = rsz->hsc;
	struct c4_isp_pps_params *vsc = rsz->vsc;

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_SCALE_TILE_NUM, id),
			  DISP_SCALE_TILE_NUM_OVNUM(vsc->tile_onum[id]) |
			  DISP_SCALE_TILE_NUM_OHNUM(hsc->tile_onum[id]) |
			  DISP_SCALE_TILE_NUM_IVNUM(vsc->tile_inum) |
			  DISP_SCALE_TILE_NUM_IHNUM(hsc->tile_inum));

	for (unsigned int i = 0; i < C4_ISP_TILE_NUM_MAX; i++) {
		c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_OUT_HPOS0_LUMA, id) + i * 0x4,
				  DISP_OUT_HPOS0_LUMA_OUT_HBGN0(hsc->dst_bgn[id][i]) |
				  DISP_OUT_HPOS0_LUMA_OUT_HEND0(hsc->dst_end[id][i]));

		c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_OUT_VPOS0_LUMA, id) + i * 0x4,
				  DISP_OUT_VPOS0_LUMA_OUT_VBGN0(vsc->dst_bgn[id][i]) |
				  DISP_OUT_VPOS0_LUMA_OUT_VEND0(vsc->dst_end[id][i]));
	}

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_HALIVE, id),
			  hsc->tile_alive_num[id][0]);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_VALIVE, id),
			  vsc->tile_alive_num[id][0]);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_HALIVE1, id),
			  hsc->tile_alive_num[id][1]);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_VALIVE1, id),
			  vsc->tile_alive_num[id][1]);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_HALIVE2, id),
			  hsc->tile_alive_num[id][2]);
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_TILE_VALIVE2, id),
			  vsc->tile_alive_num[id][2]);
}

void c4_isp_pps_disable(struct c4_isp_resizer *rsz)
{
	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_SCALE_EN, rsz->id),
				DISP_SCALE_EN_HSC_EN_MASK,
				DISP_SCALE_EN_HSC_DIS);
	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_SCALE_EN, rsz->id),
				DISP_SCALE_EN_VSC_EN_MASK,
				DISP_SCALE_EN_VSC_DIS);
}

void c4_isp_shrk_enable(struct c4_isp_resizer *rsz)
{
	u32 shrk_mult = 1024 / ((1 << rsz->shrk_hratio) * rsz->shrk_vratio);
	shrk_mult = (shrk_mult >= 512) ? 511 : shrk_mult;

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_SHRINK_CTRL, rsz->id),
			  DISP_HV_SHRINK_EN(rsz->shrk_en) |
			  DISP_H_SHRINK_RATIO(rsz->shrk_hratio) |
			  DISP_V_SHRINK_RATIO(rsz->shrk_vratio) |
			  DISP_HV_SHRINK_MULT(shrk_mult));
	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_SHRK_CTRL, rsz->id), rsz->shrk_ram_ofst);
}

void c4_isp_pps_cfg_luma_coef(struct c4_isp_resizer *rsz)
{
	unsigned int i;

	c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_IDX_LUMA,
			  DISP_SCALE_COEF_IDX_LUMA_INDEX(0) |
			  DISP_SCALE_COEF_IDX_LUMA_RD_COEF_DIS |
			  DISP_SCALE_COEF_IDX_LUMA_IDX_INC_DIS |
			  DISP_SCALE_COEF_IDX_LUMA_COEF_S11_MODE_DIS |
			  DISP_SCALE_COEF_IDX_LUMA_CTYPE(PPS_HCOEF_0));

	for (i = 0; i < C4_ISP_PPS_LUT_H_NUM; i++) {
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_LUMA,
				  DISP_SCALE_COEF_LUMA_DATA_H0(c4_isp_pps_lut_tap8[i][1]) |
				  DISP_SCALE_COEF_LUMA_DATA_H1(c4_isp_pps_lut_tap8[i][0]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_LUMA,
				  DISP_SCALE_COEF_LUMA_DATA_H0(c4_isp_pps_lut_tap8[i][3]) |
				  DISP_SCALE_COEF_LUMA_DATA_H1(c4_isp_pps_lut_tap8[i][2]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_LUMA,
				  DISP_SCALE_COEF_LUMA_DATA_H0(c4_isp_pps_lut_tap8[i][5]) |
				  DISP_SCALE_COEF_LUMA_DATA_H1(c4_isp_pps_lut_tap8[i][4]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_LUMA,
				  DISP_SCALE_COEF_LUMA_DATA_H0(c4_isp_pps_lut_tap8[i][7]) |
				  DISP_SCALE_COEF_LUMA_DATA_H1(c4_isp_pps_lut_tap8[i][6]));
	}

	c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_IDX_LUMA,
			  DISP_SCALE_COEF_IDX_LUMA_INDEX(0) |
			  DISP_SCALE_COEF_IDX_LUMA_RD_COEF_DIS |
			  DISP_SCALE_COEF_IDX_LUMA_IDX_INC_DIS |
			  DISP_SCALE_COEF_IDX_LUMA_COEF_S11_MODE_DIS |
			  DISP_SCALE_COEF_IDX_LUMA_CTYPE(PPS_VCOEF_0));

	for (i = 0; i < C4_ISP_PPS_LUT_H_NUM; i++) {
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_LUMA,
				  DISP_SCALE_COEF_LUMA_DATA_V0(c4_isp_pps_lut_tap4[i][1]) |
				  DISP_SCALE_COEF_LUMA_DATA_V1(c4_isp_pps_lut_tap4[i][0]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_LUMA,
				  DISP_SCALE_COEF_LUMA_DATA_V0(c4_isp_pps_lut_tap4[i][3]) |
				  DISP_SCALE_COEF_LUMA_DATA_V1(c4_isp_pps_lut_tap4[i][2]));
	}
}

void c4_isp_pps_cfg_chrm_coef(struct c4_isp_resizer *rsz)
{
	unsigned int i;

	c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_IDX_CHRM,
			  DISP_SCALE_COEF_IDX_CHRM_INDEX(0) |
			  DISP_SCALE_COEF_IDX_CHRM_RD_COEF_DIS |
			  DISP_SCALE_COEF_IDX_CHRM_IDX_INC_DIS |
			  DISP_SCALE_COEF_IDX_CHRM_COEF_S11_MODE_DIS |
			  DISP_SCALE_COEF_IDX_CHRM_CTYPE(PPS_HCOEF_0));

	for (i = 0; i < C4_ISP_PPS_LUT_H_NUM; i++) {
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_CHRM,
				  DISP_SCALE_COEF_CHRM_DATA_H0(c4_isp_pps_lut_tap4[i][1]) |
				  DISP_SCALE_COEF_CHRM_DATA_H1(c4_isp_pps_lut_tap4[i][0]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_CHRM,
				  DISP_SCALE_COEF_CHRM_DATA_H0(c4_isp_pps_lut_tap4[i][3]) |
				  DISP_SCALE_COEF_CHRM_DATA_H1(c4_isp_pps_lut_tap4[i][2]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_CHRM,
				  DISP_SCALE_COEF_CHRM_DATA_H0(0) |
				  DISP_SCALE_COEF_CHRM_DATA_H1(0));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_CHRM,
				  DISP_SCALE_COEF_CHRM_DATA_H0(0) |
				  DISP_SCALE_COEF_CHRM_DATA_H1(0));
	}

	c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_IDX_CHRM,
			  DISP_SCALE_COEF_IDX_CHRM_INDEX(0) |
			  DISP_SCALE_COEF_IDX_CHRM_RD_COEF_DIS |
			  DISP_SCALE_COEF_IDX_CHRM_IDX_INC_DIS |
			  DISP_SCALE_COEF_IDX_CHRM_COEF_S11_MODE_DIS |
			  DISP_SCALE_COEF_IDX_CHRM_CTYPE(PPS_VCOEF_0));

	for (i = 0; i < C4_ISP_PPS_LUT_H_NUM; i++) {
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_CHRM,
				  DISP_SCALE_COEF_CHRM_DATA_V0(c4_isp_pps_lut_tap4[i][1]) |
				  DISP_SCALE_COEF_CHRM_DATA_V1(c4_isp_pps_lut_tap4[i][0]));
		c4_isp_disp_write(rsz->isp, DISP_SCALE_COEF_CHRM,
				  DISP_SCALE_COEF_CHRM_DATA_V0(c4_isp_pps_lut_tap4[i][3]) |
				  DISP_SCALE_COEF_CHRM_DATA_V1(c4_isp_pps_lut_tap4[i][2]));
	}
}

void c4_isp_pps_enable(struct c4_isp_resizer *rsz)
{
	enum c4_isp_resizer_ids id = rsz->id;
	struct c4_isp_pps_params *hsc = rsz->hsc;
	struct c4_isp_pps_params *vsc = rsz->vsc;

	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_HSC_START_PHASE_STEP, id),
				DISP_HSC_START_PHASE_STEP_INTEGER_MASK,
				DISP_HSC_START_PHASE_STEP_INTEGER(hsc->postsc_integer_part[id]));
	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_HSC_START_PHASE_STEP, id),
				DISP_HSC_START_PHASE_STEP_FRACTION_MASK,
				DISP_HSC_START_PHASE_STEP_FRACTION(hsc->postsc_fraction_part[id]));
	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_VSC_START_PHASE_STEP, id),
				DISP_VSC_START_PHASE_STEP_INTEGER_MASK,
				DISP_VSC_START_PHASE_STEP_INTEGER(vsc->postsc_integer_part[id]));
	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_VSC_START_PHASE_STEP, id),
				DISP_VSC_START_PHASE_STEP_FRACTION_MASK,
				DISP_VSC_START_PHASE_STEP_FRACTION(vsc->postsc_fraction_part[id]));

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_HSC_CHORMA_TAP, id),
			  hsc->postsc_chrm_tap_num[id]);

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_SCALE_EN, id),
			  DISP_SCALE_EN_VSC_TAP_NUM(vsc->postsc_tap_num[id]) |
			  DISP_SCALE_EN_HSC_TAP_NUM(hsc->postsc_tap_num[id]) |
			  hsc->postsc_en[id] | vsc->postsc_en[id] |
			  DISP_SCALE_EN_HSC_NOR_RS_BITS(7) |
			  DISP_SCALE_EN_VSC_NOR_RS_BITS(7));
}

void c4_isp_disp_reset(struct c4_isp_resizer *rsz)
{
	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_SW_RST, ISP_OPP_SW_RST_DISP_MASK,
				ISP_OPP_SW_RST_DISP_FUNC_APPLY | ISP_OPP_SW_RST_DISP_REG_APPLY);
	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_SW_RST, ISP_OPP_SW_RST_DISP_MASK,
				ISP_OPP_SW_RST_DISP_FUNC_RELEASE | ISP_OPP_SW_RST_DISP_REG_RELEASE);
}

void c4_isp_disp_cfg_path_ispout(struct c4_isp_resizer *rsz, struct v4l2_mbus_framefmt *fmt)
{
	u32 ctrl_mode;
	u32 src_sel;

	c4_isp_disp_write(rsz->isp, ISP_OPP_DISP_SIZE,
			  ISP_OPP_DISP_SIZE_HSIZE(fmt->width) |
			  ISP_OPP_DISP_SIZE_VSIZE(fmt->height));

	if (rsz->out_mode == C4_ISP_OUTPUT_OPP ||
	    rsz->out_mode == C4_ISP_OUTPUT_ALL_ON) {
		ctrl_mode = ISP_OPP_DISP_TOP_CTRL_MODE_ISP;
		src_sel = ISP_OPP_DISP_PATH_CTRL_SRC_SEL_ISPOUT;
	} else {
		ctrl_mode = ISP_OPP_DISP_TOP_CTRL_MODE_DWAP;
		src_sel = ISP_OPP_DISP_PATH_CTRL_SRC_SEL_DWAP;
	}

	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_DISP_TOP_CTRL,
				ISP_OPP_DISP_TOP_CTRL_MODE_MASK, ctrl_mode);
	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_DISP_PATH_CTRL,
				ISP_OPP_DISP_PATH_CTRL_SRC_SEL_MASK, src_sel);

	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_TOP_CTRL,
				ISP_OPP_TOP_CTRL_SRC_WRDONE_MASK,
				ISP_OPP_TOP_CTRL_SRC_WRDONE(7));
}

void c4_isp_disp_cfg_crop(struct c4_isp_resizer *rsz, struct v4l2_rect *crop)
{
	u32 hend_abs = crop->left + crop->width - 1;
	u32 vend_abs = crop->top + crop->height - 1;

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_CRP2_START, rsz->id),
			  DISP_CRP2_START_VSTART(crop->top) |
			  DISP_CRP2_START_HSTART(crop->left));

	c4_isp_disp_write(rsz->isp, C4_ISP_DISP_REG(DISP_CRP2_END, rsz->id),
			  DISP_CRP2_END_VEND(vend_abs) |
			  DISP_CRP2_END_HEND(hend_abs));

	c4_isp_disp_update_bits(rsz->isp, C4_ISP_DISP_REG(DISP_TOP_CTRL, rsz->id),
				DISP_TOP_CTRL_CROP_MASK,
				DISP_TOP_CTRL_CROP_EN);
}

void c4_isp_disp_enable(struct c4_isp_resizer *rsz, bool hw_update)
{
	u32 disp_en;
	u32 disp_mask;

	if (rsz->id == C4_ISP_RSZ_0) {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP0_EN_MASK;
		disp_en = ISP_OPP_DISP_TOP_CTRL_DISP0_EN;
	} else if (rsz->id == C4_ISP_RSZ_1) {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP1_EN_MASK;
		disp_en = ISP_OPP_DISP_TOP_CTRL_DISP1_EN;
	} else if (rsz->id == C4_ISP_RSZ_2) {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP2_EN_MASK;
		disp_en = ISP_OPP_DISP_TOP_CTRL_DISP2_EN;
	} else {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP3_EN_MASK;
		disp_en = ISP_OPP_DISP_TOP_CTRL_DISP3_EN;
	}

	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_DISP_TOP_CTRL,
				disp_mask, disp_en);
	if (hw_update) {
		c4_isp_disp_hw_update_bits(rsz->isp, ISP_OPP_DISP_TOP_CTRL,
				disp_mask, disp_en);
	}
}

void c4_isp_disp_disable(struct c4_isp_resizer *rsz, bool hw_update)
{
	u32 disp_dis;
	u32 disp_mask;

	if (rsz->id == C4_ISP_RSZ_0) {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP0_EN_MASK;
		disp_dis = ISP_OPP_DISP_TOP_CTRL_DISP0_DIS;
	} else if (rsz->id == C4_ISP_RSZ_1) {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP1_EN_MASK;
		disp_dis = ISP_OPP_DISP_TOP_CTRL_DISP1_DIS;
	} else if (rsz->id == C4_ISP_RSZ_2) {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP2_EN_MASK;
		disp_dis = ISP_OPP_DISP_TOP_CTRL_DISP2_DIS;
	} else {
		disp_mask = ISP_OPP_DISP_TOP_CTRL_DISP3_EN_MASK;
		disp_dis = ISP_OPP_DISP_TOP_CTRL_DISP3_DIS;
	}

	c4_isp_disp_update_bits(rsz->isp, ISP_OPP_DISP_TOP_CTRL,
				disp_mask, disp_dis);
	if (hw_update) {
		c4_isp_disp_hw_update_bits(rsz->isp, ISP_OPP_DISP_TOP_CTRL,
				disp_mask, disp_dis);
	}
}
