// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-hw.h"
#include "c4-isp-regs.h"

void c4_isp_febe_cfg_stats_buff(struct c4_isp_device *isp, dma_addr_t base)
{
	u32 awb_addr = base + offsetof(struct c4_isp_stats_info, awb);
	u32 ae_addr = base + offsetof(struct c4_isp_stats_info, ae);
	u32 af_addr = base + offsetof(struct c4_isp_stats_info, af);
	u32 flkr_addr = base + offsetof(struct c4_isp_stats_info, flkr);
	u32 post_addr = base + offsetof(struct c4_isp_stats_info, post);

	c4_isp_base_update_bits(isp, VIU_DMAWR_BADDR0,
				VIU_DMAWR_BADDR0_AF_BADDR_MASK,
				VIU_DMAWR_BADDR0_AF_BADDR(af_addr));
	c4_isp_base_update_bits(isp, VIU_DMAWR_BADDR1,
				VIU_DMAWR_BADDR1_AWB_BADDR_MASK,
				VIU_DMAWR_BADDR1_AWB_BADDR(awb_addr));
	c4_isp_base_update_bits(isp, VIU_DMAWR_BADDR2,
				VIU_DMAWR_BADDR2_AE_BADDR_MASK,
				VIU_DMAWR_BADDR2_AE_BADDR(ae_addr));
	c4_isp_base_update_bits(isp, VIU_DMAWR_BADDR3,
				VIU_DMAWR_BADDR3_FLKR_BADDR_MASK,
				VIU_DMAWR_BADDR3_FLKR_BADDR(flkr_addr));
	c4_isp_base_update_bits(isp, VIU_DMAWR_BADDR4,
				VIU_DMAWR_BADDR4_POST_BADDR_MASK,
				VIU_DMAWR_BADDR4_POST_BADDR(post_addr));
}

void c4_isp_febe_get_stats_info(struct c4_isp_device *isp, void *base)
{
	void *info_vaddr = base + offsetof(struct c4_isp_stats_info, info);
	struct c4_isp_module_info *info = info_vaddr;
	u32 val;

	val = ((c4_isp_base_hw_read(isp, ISP_TOP_MODE_CTRL) >> 0) & 0x7);
	info->top_req_info.raw_mode = val;

	val = c4_isp_base_hw_read(isp, ISP_RO_PST_STA);
	info->lc_req_info.max_val_glb = val & 0x3ff;
	info->lc_req_info.min_val_glb = (val >> 16) & 0x3ff;

	val = c4_isp_base_hw_read(isp, ISP_RO_DNLP_LUMA_SUM_H);
	info->dnlp_req_info.ve_dnlp_luma_h = val;
	val = c4_isp_base_hw_read(isp, ISP_RO_DNLP_LUMA_SUM_L);
	info->dnlp_req_info.ve_dnlp_luma_l = val;
	val = c4_isp_base_hw_read(isp, ISP_RO_DNLP_PIX_AMOUNT);
	info->dnlp_req_info.ro_dnlp_pix_amount = val;

	val = c4_isp_base_hw_read(isp, ISP_DEFLICKER_CNTL);
	info->flkr_req_info.flkr_binning_rs = (val >> 4) & 0x07;
	val = c4_isp_base_hw_read(isp, ISP_TOP_FLKR_STAT_CRTL);
	info->flkr_req_info.flkr_det_en = (val >> 1) & 0x01;
	info->flkr_req_info.flkr_sta_pos = (val >> 2) & 0x03;
	val = c4_isp_base_hw_read(isp, ISP_DEFLICKER_CNTL);
	info->flkr_req_info.flkr_ro_mode = val & 0x01;

	val = c4_isp_base_hw_read(isp, ISP_TOP_TILE_CTRL0);
	info->flkr_req_info.flkr_tile_hnum = (val >> 16) & 0x07;
	val = c4_isp_base_hw_read(isp, ISP_DEFLICKER_STAT_YPOSITION);
	info->flkr_req_info.flkr_stat_yst = (val >> 16) & 0x03fff;
	val = c4_isp_base_hw_read(isp, ISP_DEFLICKER_STAT_YPOSITION);
	info->flkr_req_info.flkr_ro_mode = val & 0x03fff;

	val = c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_BLEND_THD_0);
	info->wdr_req_info.expcomb_blend_thd[0] = val & 0xfff;
	val = c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_BLEND_THD_1);
	info->wdr_req_info.expcomb_blend_thd[1] = (val >> 16) & 0xfff;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_UNSAT_CNT) & 0xfffffff);
	info->wdr_req_info.ro_wdr_unsat_cnt = val;
	val = c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_UNSAT_SUM_LONG);
	info->wdr_req_info.ro_wdr_unsat_sum[0] = val;
	val = c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_UNSAT_SUM_SHORT);
	info->wdr_req_info.ro_wdr_unsat_sum[1] = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_MV_OVSAT_BLKMAX_CNT) & 0xffff);
	info->wdr_req_info.ro_wdr_mv_ovsat_blkmax_cnt = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_RO_DWR_LCL_INVLA_CNT) >> 26) & 0x1;
	info->wdr_req_info.ro_wdr_still_flag = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_MV_OVSAT_CNT) & 0xffffff);
	info->wdr_req_info.ro_wdr_mv_ovsat_cnt = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_TOTALLY_MV_UNSAT_CNT) & 0xfffffff);
	info->wdr_req_info.ro_wdr_totally_mv_unsat_cnt = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_MV_UNSAT_CNT) & 0xfffffff);
	info->wdr_req_info.ro_wdr_mv_unsat_cnt = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_EXPCOMB_UNSAT_CNT) & 0xfffffff);
	info->wdr_req_info.ro_wdr_unsat_cnt = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_RO_WDR_MV_OVSAT_LUMA) & 0xfff);
	info->wdr_req_info.ro_wdr_mv_ovsat_luma = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_MDECI_STILL_TH1) & 0x3fffff);
	info->wdr_req_info.force_still_th1 = val;
	val = (c4_isp_base_hw_read(isp, ISP_WDR_FORCE_STILL_MV_UNSAT_TH) & 0xfffffff);
	info->wdr_req_info.force_still_mv_unsat_th = val;
	val = c4_isp_base_hw_read(isp, ISP_RO_AE_STAT_GPWGT_0);
	info->top_req_info.glbpixwgt = val;
	val = (c4_isp_base_hw_read(isp, ISP_TOP_POST_CTRL) >> 13) & 0x1;
	info->debug_en = val;
}

void c4_isp_febe_params_pre_cfg(struct c4_isp_device *isp)
{
	c4_isp_base_update_bits(isp, ISP_OFE_HW_CTRL0,
				ISP_OFE_HW_CTRL0_BYPASS_MASK,
				ISP_OFE_HW_CTRL0_BYPASS_DIS);

	/* Disable all sub-modules */
	c4_isp_base_write(isp, ISP_TOP_FEO_CTRL, 0);

	/* Disable all sub-modules */
	c4_isp_base_write(isp, ISP_TOP_FED_CTRL, 0);

	/* Disable all sub-modules */
	c4_isp_base_write(isp, ISP_TOP_OBE_CTRL, 0);

	c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
				ISP_TOP_OBE_CTRL_DMSC_MASK,
				ISP_TOP_OBE_CTRL_DMSC_EN);

	c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
				ISP_TOP_OBE_CTRL_BLC_MASK,
				ISP_TOP_OBE_CTRL_BLC_DIS);

	/* Based on dmsc_pp_en */
	c4_isp_base_update_bits(isp, ISP_DMS_PP_EN,
				ISP_DMS_PP_EN_PP_EN_MASK,
				ISP_DMS_PP_EN_PP_DIS);
	c4_isp_base_update_bits(isp, ISP_DMS_ENABLE,
				ISP_DMS_ENABLE_DMSPP_GRAD_MASK,
				ISP_DMS_ENABLE_DMSPP_GRAD_EN);
	c4_isp_base_update_bits(isp, ISP_DMS_ENABLE,
				ISP_DMS_ENABLE_DMS_WBUF_EN_MASK,
				ISP_DMS_ENABLE_DMS_WBUF_EN);
	c4_isp_base_update_bits(isp, ISP_DMS_ENABLE,
				ISP_DMS_ENABLE_DMSPP_WBUF_EN_MASK,
				ISP_DMS_ENABLE_DMSPP_WBUF_EN);

	/* Disable all sub-modules */
	c4_isp_base_write(isp, ISP_TOP_POST_CTRL, 0);

	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
				ISP_TOP_POST_CTRL_CCM_MASK, ISP_TOP_POST_CTRL_CCM_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
				ISP_TOP_POST_CTRL_GAMMA_MASK, ISP_TOP_POST_CTRL_GAMMA_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
				ISP_TOP_POST_CTRL_CSC_MASK, ISP_TOP_POST_CTRL_CSC_EN);

	/* Disable all sub-modules */
	c4_isp_base_update_bits(isp, ISP_TOP_AF_STAT_CRTL,
				ISP_TOP_AF_STAT_CRTL_EN_MASK, ISP_TOP_AF_STAT_CRTL_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_AWB_STAT_CRTL,
				ISP_TOP_AWB_STAT_CRTL_EN_MASK, ISP_TOP_AWB_STAT_CRTL_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_AE_STAT_CRTL,
				ISP_TOP_AE_STAT_CRTL_EN_MASK, ISP_TOP_AE_STAT_CRTL_DIS);
	c4_isp_base_update_bits(isp, ISP_TOP_FLKR_STAT_CRTL,
				ISP_TOP_FLKR_STAT_CRTL_STAT_EN_MASK, ISP_TOP_FLKR_STAT_CRTL_STAT_DIS);

	c4_isp_base_update_bits(isp, ISP_3A_TOP_CRTL,
				ISP_3A_TOP_CRTL_3A_FRM_CNT_CLR_MASK,
				ISP_3A_TOP_CRTL_3A_FRM_CNT_CLR_APPLY);

	/* Disable RAW NR mif */
	c4_isp_base_write(isp, ISP_RNR_MIF_CTRL, 0);

	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_TNR_PRE_EN_MASK,
				YUVNR_COMMON_CTRL_TNR_PRE_DIS);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_MIF_WR_TNR_EN_MASK,
				YUVNR_COMMON_CTRL_MIF_WR_TNR_DIS);
	c4_isp_base_update_bits(isp, YUVNR_COMMON_CTRL,
				YUVNR_COMMON_CTRL_MIF_WR_ALPIIR_EN_MASK,
				YUVNR_COMMON_CTRL_MIF_WR_ALPIIR_DIS);

	c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
				ISP_TOP_OBE_CTRL_WB_POS_MASK,
				ISP_TOP_OBE_CTRL_WB_POS_AFTER_SHADING);
	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_FORCEMASK1,
				ISP_WDR_MOTION_FORCE_SWITCH_MASK,
				ISP_WDR_MOTION_FORCE_HW_CALCULATION);
	c4_isp_base_update_bits(isp, ISP_CAC_VAR_CONTROL,
				ISP_CAC_VAR_THRESHOLD_MASK,
				ISP_CAC_VAR_THRESHOLD(25));
	c4_isp_base_update_bits(isp, YUVSNR_COMP_CORR_TH,
				YUVSNR_COMP_CORR_DIFF_EXTER_TH1_MASK,
				YUVSNR_COMP_CORR_DIFF_EXTER_TH1(40));
	c4_isp_base_update_bits(isp, YUVSNR_COMP_CORR_TH,
				YUVSNR_COMP_CORR_DIFF_EXTER_TH0_MASK,
				YUVSNR_COMP_CORR_DIFF_EXTER_TH0(4));
	c4_isp_base_update_bits(isp, YUVSNR_COMP_CORR_TH,
				YUVSNR_COMP_CORR_DIFF_INTER_TH_MASK,
				YUVSNR_COMP_CORR_DIFF_INTER_TH(20));
	c4_isp_base_write(isp, POST_DITHER_EN, 1);

	//PAT Default
	c4_isp_base_update_bits(isp, ISP_PAT_CTRL,
				ISP_PAT_CTRL_RATIO_EN_MASK,
				ISP_PAT_CTRL_RATIO_EN);
	c4_isp_base_update_bits(isp, ISP_PAT_CTRL,
				ISP_PAT_CTRL_EXP_RATIO_MASK,
				ISP_PAT_CTRL_EXP_RATIO(512));
	c4_isp_base_update_bits(isp, ISP_PAT_XYSCALE,
				ISP_PAT_XYSCALE_XIDX_SCALE_MASK,
				ISP_PAT_XYSCALE_XIDX_SCALE(2185));
	c4_isp_base_update_bits(isp, ISP_PAT_XYSCALE,
				ISP_PAT_XYSCALE_YIDX_SCALE_MASK,
				ISP_PAT_XYSCALE_YIDX_SCALE(3884));

	/* ISP HWlink DDR priority */
	c4_isp_base_write(isp, ISP_HW_WR_QOSH1, 0xffffffff);
	c4_isp_base_write(isp, ISP_HW_RD_QOSH1, 0xffffffff);
}

void c4_isp_febe_cfg_awb_gains(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block)
{
	const struct c4_isp_params_awb_gains *awb = &block->awb_gains;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_WB_GAIN_MASK,
					ISP_TOP_OBE_CTRL_WB_GAIN_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_LSWB_WB_GAIN0,
			  ISP_LSWB_WB_GAIN0_1(awb->wb_gain[1]) |
			  ISP_LSWB_WB_GAIN0_0(awb->wb_gain[0]));
	c4_isp_base_write(isp, ISP_LSWB_WB_GAIN1,
			  ISP_LSWB_WB_GAIN1_3(awb->wb_gain[3]) |
			  ISP_LSWB_WB_GAIN1_2(awb->wb_gain[2]));

	c4_isp_base_write(isp, ISP_LSWB_WB_LIMIT0,
			  ISP_LSWB_WB_LIMIT0_1(awb->wb_limit[1]) |
			  ISP_LSWB_WB_LIMIT0_0(awb->wb_limit[0]));
	c4_isp_base_write(isp, ISP_LSWB_WB_LIMIT1,
			  ISP_LSWB_WB_LIMIT1_3(awb->wb_limit[3]) |
			  ISP_LSWB_WB_LIMIT1_2(awb->wb_limit[2]));

	for (unsigned int i = 0; i < 4; i++) {
		c4_isp_base_update_bits(isp, ISP_AE_CRTL2_0 + i * 4,
					ISP_AE_CRTL2_0_BL12_GRBGI_0_MASK,
					ISP_AE_CRTL2_0_BL12_GRBGI_0(awb->ae_bl12_grbgi[i]));
		c4_isp_base_update_bits(isp, ISP_AE_CRTL2_0 + i * 4,
					ISP_AE_CRTL2_0_GAIN_GRGBI_0_MASK,
					ISP_AE_CRTL2_0_GAIN_GRGBI_0(awb->ae_gain_grbgi[i]));
	}

	c4_isp_base_write(isp, ISP_DPC_GAIN_CTL,
			  ISP_DPC_GAIN_CTL_RGAIN(awb->dpc_rgain) |
			  ISP_DPC_GAIN_CTL_BGAIN(awb->dpc_bgain));

	c4_isp_base_write(isp, ISP_LSWB_WB_GAIN2,
			  ISP_LSWB_WB_GAIN2_RATE_RS(awb->wb_rate_rs));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_WB_GAIN_MASK,
					ISP_TOP_OBE_CTRL_WB_GAIN_EN);
}

static void c4_isp_febe_cfg_awb_weight(struct c4_isp_device *isp,
				       const struct c4_isp_params_awb_config *awb)
{
	u32 zones_num = awb->blk_hnum * awb->blk_vnum;
	u32 data;
	u32 i, j;

	c4_isp_base_write(isp, ISP_AWB_BLK_WT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_AWB_BLK_WT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (i = 0; i < zones_num / 8; i++) {
		data = ISP_AWB_BLK_WT_DATA_WT(0, awb->blk_weight[i * 8 + 0]) |
		       ISP_AWB_BLK_WT_DATA_WT(1, awb->blk_weight[i * 8 + 1]) |
		       ISP_AWB_BLK_WT_DATA_WT(2, awb->blk_weight[i * 8 + 2]) |
		       ISP_AWB_BLK_WT_DATA_WT(3, awb->blk_weight[i * 8 + 3]) |
		       ISP_AWB_BLK_WT_DATA_WT(4, awb->blk_weight[i * 8 + 4]) |
		       ISP_AWB_BLK_WT_DATA_WT(5, awb->blk_weight[i * 8 + 5]) |
		       ISP_AWB_BLK_WT_DATA_WT(6, awb->blk_weight[i * 8 + 6]) |
		       ISP_AWB_BLK_WT_DATA_WT(7, awb->blk_weight[i * 8 + 7]);
		c4_isp_base_write(isp, ISP_AWB_BLK_WT_DATA, data);
	}

	if (zones_num % 8) {
		data = 0;
		for (j = 0; j < zones_num % 8; j++)
			data |= ISP_AWB_BLK_WT_DATA_WT(j, awb->blk_weight[i * 8 + j]);

		c4_isp_base_write(isp, ISP_AWB_BLK_WT_DATA, data);
	}

	c4_isp_base_rdma_set_lut_sign(isp, ISP_AWB_BLK_WT_DATA, C4_ISP_RDMA_LUT_END);
}

void c4_isp_febe_cfg_awb_config(struct c4_isp_device *isp,
				const union c4_isp_params_block *block)
{
	const struct c4_isp_params_awb_config *awb = &block->awb_cfg;
	u16 stat_size = DIV_ROUND_UP(awb->blk_hnum, 2);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_AWB_STAT_CRTL,
					ISP_TOP_AWB_STAT_CRTL_EN_MASK,
					ISP_TOP_AWB_STAT_CRTL_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_STA_CTRL0,
				ISP_STA_CTRL0_AWB_DOMAIN_MASK,
				awb->domain_sel << 1);

	c4_isp_base_update_bits(isp, ISP_AWB_BLK_SIZE,
				ISP_AWB_BLK_SIZE_HSTEP_MASK,
				ISP_AWB_BLK_SIZE_HSTEP(awb->blk_hstep));
	c4_isp_base_update_bits(isp, ISP_AWB_BLK_SIZE,
				ISP_AWB_BLK_SIZE_VSTEP_MASK,
				ISP_AWB_BLK_SIZE_VSTEP(awb->blk_vstep));

	c4_isp_base_update_bits(isp, ISP_AWB_HV_BLKNUM,
				ISP_AWB_HV_BLKNUM_HNUM_MASK,
				ISP_AWB_HV_BLKNUM_HNUM(awb->blk_hnum));
	c4_isp_base_update_bits(isp, ISP_AWB_HV_BLKNUM,
				ISP_AWB_HV_BLKNUM_VNUM_MASK,
				ISP_AWB_HV_BLKNUM_VNUM(awb->blk_vnum));

	c4_isp_base_update_bits(isp, ISP_TOP_AWB_STAT_CRTL,
				ISP_TOP_AWB_STAT_CRTL_POINT_MASK,
				ISP_TOP_AWB_STAT_CRTL_POINT(awb->tap_point));

	if (awb->tap_point == C4_ISP_AWB_STATS_TAP_FE ||
	    awb->tap_point == C4_ISP_AWB_STATS_TAP_GE)
		c4_isp_base_update_bits(isp, ISP_AWB_STAT_CTRL2,
					ISP_AWB_STAT_CTRL2_INPUT_2LINE_MASK,
					ISP_AWB_STAT_CTRL2_INPUT_2LINE_EN);
	else
		c4_isp_base_update_bits(isp, ISP_AWB_STAT_CTRL2,
					ISP_AWB_STAT_CTRL2_INPUT_2LINE_MASK,
					ISP_AWB_STAT_CTRL2_INPUT_2LINE_DIS);

	c4_isp_base_update_bits(isp, ISP_AWB_STAT_CTRL2,
				ISP_AWB_STAT_CTRL2_INPUT_FORMAT_MASK,
				ISP_AWB_STAT_CTRL2_INPUT_FORMAT_RAW);

	c4_isp_base_update_bits(isp, VIU_DMAWR_SIZE0,
				VIU_DMAWR_SIZE0_AWB_SIZE_MASK,
				VIU_DMAWR_SIZE0_AWB_SIZE(stat_size));

	c4_isp_base_write(isp, ISP_AWB_STAT_ROI0_WIN01,
			  ISP_AWB_STAT_ROI0_WIN01_00(awb->win_hstart) |
			  ISP_AWB_STAT_ROI0_WIN01_01(awb->win_hsize));
	c4_isp_base_write(isp, ISP_AWB_STAT_ROI0_WIN23,
			  ISP_AWB_STAT_ROI0_WIN23_02(awb->win_vstart) |
			  ISP_AWB_STAT_ROI0_WIN23_03(awb->win_vsize));
	c4_isp_base_update_bits(isp, ISP_AWB_STAT_ROI_EN_0,
				ISP_AWB_STAT_ROI_EN_0_ENABLE_MASK,
				ISP_AWB_STAT_ROI_EN_0_ENABLE(awb->roi_enable));

	c4_isp_base_update_bits(isp, ISP_AWB_STAT_CTRL2,
				ISP_AWB_STAT_CTRL2_STAT_SATUR_VALD_MASK,
				ISP_AWB_STAT_CTRL2_STAT_SATUR_VALD(awb->satur_vald));
	c4_isp_base_write(isp, ISP_AWB_STAT_RG,
			  ISP_AWB_STAT_RG_MIN(awb->rg_min) |
			  ISP_AWB_STAT_RG_MAX(awb->rg_max));
	c4_isp_base_write(isp, ISP_AWB_STAT_BG,
			  ISP_AWB_STAT_BG_MIN(awb->bg_min) |
			  ISP_AWB_STAT_BG_MAX(awb->bg_max));
	c4_isp_base_write(isp, ISP_AWB_STAT_RG_HL,
			  ISP_AWB_STAT_RG_HL_LOW(awb->rg_low) |
			  ISP_AWB_STAT_RG_HL_HIGH(awb->rg_high));
	c4_isp_base_write(isp, ISP_AWB_STAT_BG_HL,
			  ISP_AWB_STAT_BG_HL_LOW(awb->bg_low) |
			  ISP_AWB_STAT_BG_HL_HIGH(awb->bg_high));

	c4_isp_base_write(isp, ISP_AWB_STAT_BLC_0, awb->stat_blc[0]);
	c4_isp_base_write(isp, ISP_AWB_STAT_BLC_1, awb->stat_blc[1]);
	c4_isp_base_write(isp, ISP_AWB_STAT_BLC_2, awb->stat_blc[2]);
	c4_isp_base_write(isp, ISP_AWB_STAT_BLC_3, awb->stat_blc[3]);

	c4_isp_base_write(isp, ISP_AWB_STAT_GAIN10_01,
			  ISP_AWB_STAT_GAIN10_01_0(awb->stat_gain[0]) |
			  ISP_AWB_STAT_GAIN10_01_1(awb->stat_gain[1]));
	c4_isp_base_write(isp, ISP_AWB_STAT_GAIN10_23,
			  ISP_AWB_STAT_GAIN10_23_2(awb->stat_gain[2]) |
			  ISP_AWB_STAT_GAIN10_23_3(awb->stat_gain[3]));
	c4_isp_base_write(isp, ISP_AWB_STAT_SATUR_CTRL,
			  ISP_AWB_STAT_SATUR_CTRL_LOW(awb->stat_satur_low) |
			  ISP_AWB_STAT_SATUR_CTRL_HIGH(awb->stat_satur_high));

	c4_isp_base_update_bits(isp, ISP_AWB_STAT_CTRL2,
				ISP_AWB_STAT_CTRL2_GRN_USE_AVG_MASK,
				ISP_AWB_STAT_CTRL2_GRN_USE_AVG(awb->grn_use_avg));
	c4_isp_base_update_bits(isp, ISP_AWB_STAT_CTRL2,
				ISP_AWB_STAT_CTRL2_STAT_LOCAL_MODE_MASK,
				ISP_AWB_STAT_CTRL2_STAT_LOCAL_MODE(awb->stat_local_mode));

	c4_isp_base_update_bits(isp, ISP_AWB_CTRL,
				ISP_AWB_CTRL_STAT_FLT_MODE_MASK,
				ISP_AWB_CTRL_STAT_FLT_MODE(awb->stat_flt_mode));

	c4_isp_febe_cfg_awb_weight(isp, awb);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_AWB_STAT_CRTL,
					ISP_TOP_AWB_STAT_CRTL_EN_MASK,
					ISP_TOP_AWB_STAT_CRTL_EN);
}

static void c4_isp_febe_cfg_ae_weight(struct c4_isp_device *isp,
				      const struct c4_isp_params_ae_config *ae)
{
	u32 zones_num = ae->blk_hnum * ae->blk_vnum;
	u32 data;
	u32 i, j;

	c4_isp_base_write(isp, ISP_AE_BLK_WT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_AE_BLK_WT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (i = 0; i < zones_num / 8; i++) {
		data = ISP_AE_BLK_WT_DATA_WT(0, ae->blk_weight[i * 8 + 0]) |
		       ISP_AE_BLK_WT_DATA_WT(1, ae->blk_weight[i * 8 + 1]) |
		       ISP_AE_BLK_WT_DATA_WT(2, ae->blk_weight[i * 8 + 2]) |
		       ISP_AE_BLK_WT_DATA_WT(3, ae->blk_weight[i * 8 + 3]) |
		       ISP_AE_BLK_WT_DATA_WT(4, ae->blk_weight[i * 8 + 4]) |
		       ISP_AE_BLK_WT_DATA_WT(5, ae->blk_weight[i * 8 + 5]) |
		       ISP_AE_BLK_WT_DATA_WT(6, ae->blk_weight[i * 8 + 6]) |
		       ISP_AE_BLK_WT_DATA_WT(7, ae->blk_weight[i * 8 + 7]);
		c4_isp_base_write(isp, ISP_AE_BLK_WT_DATA, data);
	}

	if (zones_num % 8) {
		data = 0;
		for (j = 0; j < zones_num % 8; j++)
			data |= ISP_AE_BLK_WT_DATA_WT(j, ae->blk_weight[i * 8 + j]);

		c4_isp_base_write(isp, ISP_AE_BLK_WT_DATA, data);
	}

	c4_isp_base_rdma_set_lut_sign(isp, ISP_AE_BLK_WT_DATA, C4_ISP_RDMA_LUT_END);
}

void c4_isp_febe_cfg_ae_config(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block)
{
	const struct c4_isp_params_ae_config *ae = &block->ae_cfg;
	u16 stat_size = DIV_ROUND_UP(ae->blk_hnum, 2);
	u32 val;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_AE_STAT_CRTL,
					ISP_TOP_AE_STAT_CRTL_EN_MASK,
					ISP_TOP_AE_STAT_CRTL_DIS);
		return;
	}
	val = c4_isp_base_read(isp, ISP_TOP_AE_STAT_CRTL);

	c4_isp_base_update_bits(isp, ISP_STA_CTRL0,
				ISP_STA_CTRL0_AE_DOMAIN_MASK,
				ae->domain_sel << 2);

	c4_isp_base_update_bits(isp, ISP_AE_BLK_SIZE,
				ISP_AE_BLK_SIZE_HSTEP_MASK,
				ISP_AE_BLK_SIZE_HSTEP(ae->blk_hstep));
	c4_isp_base_update_bits(isp, ISP_AE_BLK_SIZE,
				ISP_AE_BLK_SIZE_VSTEP_MASK,
				ISP_AE_BLK_SIZE_VSTEP(ae->blk_vstep));

	c4_isp_base_update_bits(isp, ISP_AE_HV_BLKNUM,
				ISP_AE_HV_BLKNUM_HNUM_MASK,
				ISP_AE_HV_BLKNUM_HNUM(ae->blk_hnum));
	c4_isp_base_update_bits(isp, ISP_AE_HV_BLKNUM,
				ISP_AE_HV_BLKNUM_VNUM_MASK,
				ISP_AE_HV_BLKNUM_VNUM(ae->blk_vnum));

	c4_isp_base_update_bits(isp, ISP_TOP_AE_STAT_CRTL,
				ISP_TOP_AE_STAT_CRTL_POINT_MASK,
				ISP_TOP_AE_STAT_CRTL_POINT(ae->tap_point));

	if (ae->tap_point == C4_ISP_AE_STATS_TAP_GE)
		c4_isp_base_update_bits(isp, ISP_AE_CTRL,
					ISP_AE_CTRL_INPUT_2LINE_MASK,
					ISP_AE_CTRL_INPUT_2LINE_EN);
	else
		c4_isp_base_update_bits(isp, ISP_AE_CTRL,
					ISP_AE_CTRL_INPUT_2LINE_MASK,
					ISP_AE_CTRL_INPUT_2LINE_DIS);

	c4_isp_base_update_bits(isp, VIU_DMAWR_SIZE1,
				VIU_DMAWR_SIZE1_AE_SIZE_MASK,
				VIU_DMAWR_SIZE1_AE_SIZE(stat_size));

	c4_isp_febe_cfg_ae_weight(isp, ae);

	c4_isp_base_update_bits(isp, ISP_AE_CTRL, ISP_AE_CTRL_HIST_MODE_MASK,
				ISP_AE_CTRL_HIST_MODE(ae->stat_hist_mode));
	c4_isp_base_update_bits(isp, ISP_AE_CTRL, ISP_AE_CTRL_LUMA_MODE_MASK,
				ISP_AE_CTRL_LUMA_MODE(ae->luma_mode));
	c4_isp_base_write(isp, ISP_AE_STAT_THD01,
			  ISP_AE_STAT_THD01_0(ae->stat_thrd[0]) |
			  ISP_AE_STAT_THD01_1(ae->stat_thrd[1]));
	c4_isp_base_write(isp, ISP_AE_STAT_THD23,
			  ISP_AE_STAT_THD23_2(ae->stat_thrd[2]) |
			  ISP_AE_STAT_THD23_3(ae->stat_thrd[3]));

	c4_isp_base_update_bits(isp, ISP_AE_CTRL, ISP_AE_CTRL_EXPOS_STT_MASK,
				ISP_AE_CTRL_EXPOS_STT(ae->expos_stt));

	c4_isp_base_update_bits(isp, ISP_AE_CTRL, ISP_AE_CTRL_SQRT_MODE_MASK,
				ISP_AE_CTRL_SQRT_MODE(ae->stat_sqrt_mode));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_AE_STAT_CRTL,
					ISP_TOP_AE_STAT_CRTL_EN_MASK,
					ISP_TOP_AE_STAT_CRTL_EN);
}

void c4_isp_febe_cfg_af_config(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block)
{
	const struct c4_isp_params_af_config *af = &block->af_cfg;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_AF_STAT_CRTL,
					ISP_TOP_AF_STAT_CRTL_EN_MASK,
					ISP_TOP_AF_STAT_CRTL_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_STA_CTRL0,
				ISP_STA_CTRL0_AF_DOMAIN_MASK,
				af->domain_sel << 0);

	c4_isp_base_update_bits(isp, ISP_TOP_AF_STAT_CRTL,
				ISP_TOP_AF_STAT_CRTL_POINT_MASK,
				ISP_TOP_AF_STAT_CRTL_POINT(af->tap_point));

	if (af->tap_point == C4_ISP_AF_STATS_TAP_DMS)
		c4_isp_base_update_bits(isp, ISP_DMS_ENABLE,
					ISP_DMS_ENABLE_DMSPP_GRAD_MASK,
					ISP_DMS_ENABLE_DMSPP_GRAD_EN);

	c4_isp_base_update_bits(isp, ISP_AF_ROI01, ISP_AF_ROI_YUVLIMT_0_MASK, ISP_AF_ROI_YUVLIMT_0(0));
	c4_isp_base_update_bits(isp, ISP_AF_ROI01, ISP_AF_ROI_YUVLIMT_1_MASK, ISP_AF_ROI_YUVLIMT_1(4095));
	c4_isp_base_update_bits(isp, ISP_AF_ROI23, ISP_AF_ROI_YUVLIMT_2_MASK, ISP_AF_ROI_YUVLIMT_2(0));
	c4_isp_base_update_bits(isp, ISP_AF_ROI23, ISP_AF_ROI_YUVLIMT_3_MASK, ISP_AF_ROI_YUVLIMT_3(4095));
	c4_isp_base_update_bits(isp, ISP_AF_ROI45, ISP_AF_ROI_YUVLIMT_4_MASK, ISP_AF_ROI_YUVLIMT_4(0));
	c4_isp_base_update_bits(isp, ISP_AF_ROI45, ISP_AF_ROI_YUVLIMT_5_MASK, ISP_AF_ROI_YUVLIMT_5(4095));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_WIN01, ISP_AF_ROI_XYWIN_0_0_MASK, ISP_AF_ROI_XYWIN_0_0(50));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_WIN01, ISP_AF_ROI_XYWIN_0_1_MASK, ISP_AF_ROI_XYWIN_0_1(50));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_WIN01, ISP_AF_ROI_XYWIN_1_0_MASK, ISP_AF_ROI_XYWIN_1_0(100));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_WIN01, ISP_AF_ROI_XYWIN_1_1_MASK, ISP_AF_ROI_XYWIN_1_1(50));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_WIN23, ISP_AF_ROI_XYWIN_0_2_MASK, ISP_AF_ROI_XYWIN_0_2(80));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_WIN23, ISP_AF_ROI_XYWIN_0_3_MASK, ISP_AF_ROI_XYWIN_0_3(40));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_WIN23, ISP_AF_ROI_XYWIN_1_2_MASK, ISP_AF_ROI_XYWIN_1_2(80));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_WIN23, ISP_AF_ROI_XYWIN_1_3_MASK, ISP_AF_ROI_XYWIN_1_3(40));

	c4_isp_base_update_bits(isp, ISP_AF_ROI_EN_0, ISP_AF_ROI_EN_0_MASK, ISP_AF_ROI_EN_0_F(1));
	c4_isp_base_update_bits(isp, ISP_AF_ROI_EN_1, ISP_AF_ROI_EN_1_MASK,  ISP_AF_ROI_EN_1_F(1));

	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_C4RS_MASK, 0);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_RSFT_MASK, 0);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_FLT_HMODE_MASK, 0);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_C4_MODE_MASK, 0);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_FLT_VMODE_MASK, 0);

	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_ONCHN_4_MASK, 1);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_ONCHN_3_MASK, 1);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_ONCHN_2_MASK, 1);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_ONCHN_1_MASK, 1);
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_ONCHN_0_MASK, 1);

	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_CTRL_YPHS_OFST_MASK, ISP_AF_CTRL_YPHS_OFST(0));
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_CTRL_XPHS_OFST_MASK, ISP_AF_CTRL_XPHS_OFST(0));
	c4_isp_base_update_bits(isp, ISP_AF_CTRL, ISP_AF_STAT_RFREQ_TH_MASK, ISP_AF_STAT_RFREQ_TH(0));

	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_FIR1_CORING_EN_MASK, ISP_AF_EN_CTRL_FIR1_CORING_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_FIR0_CORING_EN_MASK, ISP_AF_EN_CTRL_FIR0_CORING_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_FIR1_LDG_EN_MASK, ISP_AF_EN_CTRL_FIR1_LDG_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_FIR0_LDG_EN_MASK, ISP_AF_EN_CTRL_FIR0_LDG_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_FIR1_EN_MASK, ISP_AF_EN_CTRL_FIR1_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_FIR0_EN_MASK, ISP_AF_EN_CTRL_FIR0_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_SQR_MODE_MASK, ISP_AF_EN_CTRL_SQR_MODE(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_PEAK_MODE_MASK, ISP_AF_EN_CTRL_PEAK_MODE(0));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_CORING_EN_MASK, ISP_AF_EN_CTRL_IIR1_CORING_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_CORING_EN_MASK, ISP_AF_EN_CTRL_IIR0_CORING_EN(1));

	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_LDG_EN_MASK, ISP_AF_EN_CTRL_IIR1_LDG_EN(0));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_LDG_EN_MASK, ISP_AF_EN_CTRL_IIR0_LDG_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_DS_EN_MASK, ISP_AF_EN_CTRL_IIR1_DS_EN(0));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_DS_EN_MASK, ISP_AF_EN_CTRL_IIR1_DS_EN(1));

	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_2_EN_MASK, ISP_AF_EN_CTRL_IIR1_2_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_1_EN_MASK, ISP_AF_EN_CTRL_IIR1_1_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_0_EN_MASK, ISP_AF_EN_CTRL_IIR1_0_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_2_EN_MASK, ISP_AF_EN_CTRL_IIR0_2_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_1_EN_MASK, ISP_AF_EN_CTRL_IIR0_1_EN(1));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_0_EN_MASK, ISP_AF_EN_CTRL_IIR0_0_EN(1));

	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_OE_SEL_MASK, ISP_AF_EN_CTRL_OE_SEL(0));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_STAT_SEL_MASK, ISP_AF_EN_CTRL_STAT_SEL(af->stat_sel));

	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR1_DS_SEL_MASK, ISP_AF_EN_CTRL_IIR1_DS_SEL(0));
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_IIR0_DS_SEL_MASK, ISP_AF_EN_CTRL_IIR0_DS_SEL(1));

	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_STORE_EN_MASK, ISP_AF_EN_CTRL_STORE_EN);
	c4_isp_base_update_bits(isp, ISP_AF_EN_CTRL, ISP_AF_EN_CTRL_STAT_RFREQ_EN_MASK, ISP_AF_EN_CTRL_STAT_RFREQ_EN(0));

	c4_isp_base_update_bits(isp, ISP_AF_IIR0_0_COEF, ISP_AF_IIR0_0_COEF_1_MASK, ISP_AF_IIR0_0_COEF_1(302));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_0_COEF, ISP_AF_IIR0_0_COEF_0_MASK, ISP_AF_IIR0_0_COEF_0(-391));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_1_COEF, ISP_AF_IIR0_1_COEF_1_MASK, ISP_AF_IIR0_1_COEF_1(466));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_1_COEF, ISP_AF_IIR0_1_COEF_0_MASK, ISP_AF_IIR0_1_COEF_0(-485));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_2_COEF, ISP_AF_IIR0_2_COEF_1_MASK, ISP_AF_IIR0_2_COEF_1(344));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_2_COEF, ISP_AF_IIR0_2_COEF_0_MASK, ISP_AF_IIR0_2_COEF_0(-353));

	c4_isp_base_update_bits(isp, ISP_AF_IIR1_0_COEF, ISP_AF_IIR1_0_COEF_1_MASK, ISP_AF_IIR1_0_COEF_1(-166));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_0_COEF, ISP_AF_IIR1_0_COEF_0_MASK, ISP_AF_IIR1_0_COEF_0(-60));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_1_COEF, ISP_AF_IIR1_1_COEF_1_MASK, ISP_AF_IIR1_1_COEF_1(382));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_1_COEF, ISP_AF_IIR1_1_COEF_0_MASK, ISP_AF_IIR1_1_COEF_0(-424));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_2_COEF, ISP_AF_IIR1_2_COEF_1_MASK, ISP_AF_IIR1_2_COEF_1(290));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_2_COEF, ISP_AF_IIR1_2_COEF_0_MASK, ISP_AF_IIR1_2_COEF_0(322));

	c4_isp_base_update_bits(isp, ISP_AF_IIR_INOUT_SHIFT, ISP_AF_IIR1_OUT_SFT_MASK, ISP_AF_IIR1_OUT_SFT(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_INOUT_SHIFT, ISP_AF_IIR0_OUT_SFT_MASK, ISP_AF_IIR0_OUT_SFT(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_INOUT_SHIFT, ISP_AF_IIR1_IN_SFT_MASK, ISP_AF_IIR1_IN_SFT(5));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_INOUT_SHIFT, ISP_AF_IIR0_IN_SFT_MASK, ISP_AF_IIR0_IN_SFT(5));

	c4_isp_base_update_bits(isp, ISP_AF_IIR_SHIFT, ISP_AF_IIR1_2_SFT_MASK, ISP_AF_IIR1_2_SFT(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_SHIFT, ISP_AF_IIR1_1_SFT_MASK, ISP_AF_IIR1_1_SFT(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_SHIFT, ISP_AF_IIR1_0_SFT_MASK, ISP_AF_IIR1_0_SFT(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_SHIFT, ISP_AF_IIR0_2_SFT_MASK, ISP_AF_IIR0_2_SFT(4));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_SHIFT, ISP_AF_IIR0_1_SFT_MASK, ISP_AF_IIR0_1_SFT(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_SHIFT, ISP_AF_IIR0_0_SFT_MASK, ISP_AF_IIR0_0_SFT(2));

	c4_isp_base_update_bits(isp, ISP_AF_IIR_GAIN, ISP_AF_IIR1_GAIN_MASK, ISP_AF_IIR1_GAIN(192));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_GAIN, ISP_AF_IIR0_GAIN_MASK, ISP_AF_IIR0_GAIN(167));

	c4_isp_base_update_bits(isp, ISP_AF_FIR0_COEF, ISP_AF_FIR0_COEF_4_MASK, ISP_AF_FIR0_COEF_4(-20));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_COEF, ISP_AF_FIR0_COEF_3_MASK, ISP_AF_FIR0_COEF_3(-16));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_COEF, ISP_AF_FIR0_COEF_2_MASK, ISP_AF_FIR0_COEF_2(0));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_COEF, ISP_AF_FIR0_COEF_1_MASK, ISP_AF_FIR0_COEF_1(16));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_COEF, ISP_AF_FIR0_COEF_0_MASK, ISP_AF_FIR0_COEF_0(20));

	c4_isp_base_update_bits(isp, ISP_AF_FIR1_COEF, ISP_AF_FIR1_COEF_4_MASK, ISP_AF_FIR1_COEF_4(12));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_COEF, ISP_AF_FIR1_COEF_3_MASK, ISP_AF_FIR1_COEF_3(24));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_COEF, ISP_AF_FIR1_COEF_2_MASK, ISP_AF_FIR1_COEF_2(0));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_COEF, ISP_AF_FIR1_COEF_1_MASK, ISP_AF_FIR1_COEF_1(-24));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_COEF, ISP_AF_FIR1_COEF_0_MASK, ISP_AF_FIR1_COEF_0(-12));


	c4_isp_base_update_bits(isp, ISP_AF_IIR0_LDG, ISP_AF_IIR0_GAIN_H_MASK, ISP_AF_IIR0_GAIN_H(8));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_LDG, ISP_AF_IIR0_GAIN_L_MASK, ISP_AF_IIR0_GAIN_L(255));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_LDG, ISP_AF_IIR0_THD_H_MASK, ISP_AF_IIR0_THD_H(220));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_LDG, ISP_AF_IIR0_THD_L_MASK, ISP_AF_IIR0_THD_L(0));

	c4_isp_base_update_bits(isp, ISP_AF_IIR1_LDG, ISP_AF_IIR1_GAIN_H_MASK, ISP_AF_IIR1_GAIN_H(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_LDG, ISP_AF_IIR1_GAIN_L_MASK, ISP_AF_IIR1_GAIN_L(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_LDG, ISP_AF_IIR1_THD_H_MASK, ISP_AF_IIR1_THD_H(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_LDG, ISP_AF_IIR1_THD_L_MASK, ISP_AF_IIR1_THD_L(0));

	c4_isp_base_update_bits(isp, ISP_AF_IIR_LDG_SLP, ISP_AF_IIR1_SLP_H_MASK, ISP_AF_IIR1_SLP_H(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_LDG_SLP, ISP_AF_IIR1_SLP_L_MASK, ISP_AF_IIR1_SLP_L(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_LDG_SLP, ISP_AF_IIR0_SLP_H_MASK, ISP_AF_IIR0_SLP_H(14));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_LDG_SLP, ISP_AF_IIR0_SLP_L_MASK, ISP_AF_IIR0_SLP_L(0));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_LDG_SLP, ISP_AF_IIR1_DILATE_MASK, ISP_AF_IIR1_DILATE(1));
	c4_isp_base_update_bits(isp, ISP_AF_IIR_LDG_SLP, ISP_AF_IIR0_DILATE_MASK, ISP_AF_IIR0_DILATE(1));

	c4_isp_base_update_bits(isp, ISP_AF_IIR0_CORING, ISP_AF_IIR0_CORING_LMT_MASK, ISP_AF_IIR0_CORING_LMT(2047));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_CORING, ISP_AF_IIR0_CORING_THD_MASK, ISP_AF_IIR0_CORING_THD(127));
	c4_isp_base_update_bits(isp, ISP_AF_IIR0_CORING, ISP_AF_IIR0_CORING_SLP_MASK, ISP_AF_IIR0_CORING_SLP(12));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_CORING, ISP_AF_IIR1_CORING_LMT_MASK, ISP_AF_IIR1_CORING_LMT(2047));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_CORING, ISP_AF_IIR1_CORING_THD_MASK, ISP_AF_IIR1_CORING_THD(15));
	c4_isp_base_update_bits(isp, ISP_AF_IIR1_CORING, ISP_AF_IIR1_CORING_SLP_MASK, ISP_AF_IIR1_CORING_SLP(12));

	c4_isp_base_update_bits(isp, ISP_AF_FIR0_LDG, ISP_AF_FIR0_GAIN_H_MASK, ISP_AF_FIR0_GAIN_H(8));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_LDG, ISP_AF_FIR0_GAIN_L_MASK, ISP_AF_FIR0_GAIN_L(255));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_LDG, ISP_AF_FIR0_THD_H_MASK, ISP_AF_FIR0_THD_H(220));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_LDG, ISP_AF_FIR0_THD_L_MASK, ISP_AF_FIR0_THD_L(0));

	c4_isp_base_update_bits(isp, ISP_AF_FIR1_LDG, ISP_AF_FIR1_GAIN_H_MASK, ISP_AF_FIR1_GAIN_H(8));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_LDG, ISP_AF_FIR1_GAIN_L_MASK, ISP_AF_FIR1_GAIN_L(255));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_LDG, ISP_AF_FIR1_THD_H_MASK, ISP_AF_FIR1_THD_H(220));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_LDG, ISP_AF_FIR1_THD_L_MASK, ISP_AF_FIR1_THD_L(0));

	c4_isp_base_update_bits(isp, ISP_AF_FIR_LDG_SLOPE, ISP_AF_FIR1_SLP_H_MASK, ISP_AF_FIR1_SLP_H(14));
	c4_isp_base_update_bits(isp, ISP_AF_FIR_LDG_SLOPE, ISP_AF_FIR1_SLP_L_MASK, ISP_AF_FIR1_SLP_L(0));
	c4_isp_base_update_bits(isp, ISP_AF_FIR_LDG_SLOPE, ISP_AF_FIR0_SLP_H_MASK, ISP_AF_FIR0_SLP_H(14));
	c4_isp_base_update_bits(isp, ISP_AF_FIR_LDG_SLOPE, ISP_AF_FIR0_SLP_L_MASK, ISP_AF_FIR0_SLP_L(0));
	c4_isp_base_update_bits(isp, ISP_AF_FIR_LDG_SLOPE, ISP_AF_FIR1_OUT_SFT_MASK, ISP_AF_FIR1_OUT_SFT(3));
	c4_isp_base_update_bits(isp, ISP_AF_FIR_LDG_SLOPE, ISP_AF_FIR0_OUT_SFT_MASK, ISP_AF_FIR0_OUT_SFT(1));

	c4_isp_base_update_bits(isp, ISP_AF_FIR0_CORING, ISP_AF_FIR0_CORING_LMT_MASK, ISP_AF_FIR0_CORING_LMT(1800));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_CORING, ISP_AF_FIR0_CORING_THD_MASK, ISP_AF_FIR0_CORING_THD(38));
	c4_isp_base_update_bits(isp, ISP_AF_FIR0_CORING, ISP_AF_FIR0_CORING_SLP_MASK, ISP_AF_FIR0_CORING_SLP(12));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_CORING, ISP_AF_FIR1_CORING_LMT_MASK, ISP_AF_FIR1_CORING_LMT(2047));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_CORING, ISP_AF_FIR1_CORING_THD_MASK, ISP_AF_FIR1_CORING_THD(15));
	c4_isp_base_update_bits(isp, ISP_AF_FIR1_CORING, ISP_AF_FIR1_CORING_SLP_MASK, ISP_AF_FIR1_CORING_SLP(12));

	c4_isp_base_update_bits(isp, ISP_AF_HOR_THD, ISP_AF_H1_THD_MASK, ISP_AF_H1_THD(900));
	c4_isp_base_update_bits(isp, ISP_AF_HOR_THD, ISP_AF_H0_THD_MASK, ISP_AF_H0_THD(800));

	c4_isp_base_update_bits(isp, ISP_AF_VER_THD, ISP_AF_V1_THD_MASK, ISP_AF_V1_THD(1100));
	c4_isp_base_update_bits(isp, ISP_AF_VER_THD, ISP_AF_V0_THD_MASK, ISP_AF_V0_THD(1000));

	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_VCNT1_SFT_MASK, ISP_AF_VCNT1_SFT(6));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_VCNT0_SFT_MASK, ISP_AF_VCNT0_SFT(5));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_HCNT1_SFT_MASK, ISP_AF_HCNT1_SFT(4));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_HCNT0_SFT_MASK, ISP_AF_HCNT0_SFT(3));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_V1_SFT_MASK, ISP_AF_V1_SFT(7));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_V0_SFT_MASK, ISP_AF_V0_SFT(8));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_H1_SFT_MASK, ISP_AF_H1_SFT(9));
	c4_isp_base_update_bits(isp, ISP_AF_STA_SHIFT, ISP_AF_H0_SFT_MASK, ISP_AF_H0_SFT(10));

	c4_isp_base_update_bits(isp, ISP_AF_STA_Y, ISP_AF_Y_THD_MASK, ISP_AF_Y_THD(2000));
	c4_isp_base_update_bits(isp, ISP_AF_STA_Y, ISP_AF_YCNT_SFT_MASK, ISP_AF_YCNT_SFT(5));
	c4_isp_base_update_bits(isp, ISP_AF_STA_Y, ISP_AF_Y_SFT_MASK, ISP_AF_Y_SFT(12));

	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_VCNT1_SFT_0_MASK, ISP_AF_ROI_VCNT1_SFT_0(2));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_VCNT0_SFT_0_MASK, ISP_AF_ROI_VCNT0_SFT_0(1));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_HCNT1_SFT_0_MASK, ISP_AF_ROI_HCNT1_SFT_0(4));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_HCNT0_SFT_0_MASK, ISP_AF_ROI_HCNT0_SFT_0(3));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_V1_SFT_0_MASK, ISP_AF_ROI_V1_SFT_0(5));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_V0_SFT_0_MASK, ISP_AF_ROI_V0_SFT_0(6));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_H1_SFT_0_MASK, ISP_AF_ROI_H1_SFT_0(7));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_SHIFT, ISP_AF_ROI_H0_SFT_0_MASK, ISP_AF_ROI_H0_SFT_0(8));


	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_Y_SFT, ISP_AF_ROI_YCNT_SFT_0_MASK, ISP_AF_ROI_YCNT_SFT_0(5));
	c4_isp_base_update_bits(isp, ISP_AF_ROI0_STA_Y_SFT, ISP_AF_ROI_Y_SFT_0_MASK, ISP_AF_ROI_Y_SFT_0(8));

	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_VCNT1_SFT_1_MASK, ISP_AF_ROI_VCNT1_SFT_1(2));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_VCNT0_SFT_1_MASK, ISP_AF_ROI_VCNT0_SFT_1(1));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_HCNT1_SFT_1_MASK, ISP_AF_ROI_HCNT1_SFT_1(4));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_HCNT0_SFT_1_MASK, ISP_AF_ROI_HCNT0_SFT_1(3));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_V1_SFT_1_MASK, ISP_AF_ROI_V1_SFT_1(5));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_V0_SFT_1_MASK, ISP_AF_ROI_V0_SFT_1(6));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_H1_SFT_1_MASK, ISP_AF_ROI_H1_SFT_1(7));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_SHIFT, ISP_AF_ROI_H0_SFT_1_MASK, ISP_AF_ROI_H0_SFT_1(8));

	c4_isp_base_update_bits(isp, ISP_AF_BLK_POINT, ISP_AF_WIN_VSTART_MASK, ISP_AF_WIN_VSTART(0));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_POINT, ISP_AF_WIN_HSTART_MASK, ISP_AF_WIN_HSTART(0));

	c4_isp_base_update_bits(isp, ISP_AF_BLK_SIZE, ISP_AF_BLK_SIZE_HSTEP_MASK, ISP_AF_BLK_SIZE_HSTEP(af->blk_hstep));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SIZE, ISP_AF_BLK_SIZE_VSTEP_MASK, ISP_AF_BLK_SIZE_VSTEP(af->blk_vstep));

	c4_isp_base_update_bits(isp, ISP_AF_HV_BLKNUM, ISP_AF_HV_BLKNUM_HNUM_MASK, ISP_AF_HV_BLKNUM_HNUM(af->blk_hnum));
	c4_isp_base_update_bits(isp, ISP_AF_HV_BLKNUM, ISP_AF_HV_BLKNUM_VNUM_MASK, ISP_AF_HV_BLKNUM_VNUM(af->blk_vnum));

	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT, ISP_AF_BLK_SFT_AST_BLK_VIDX_MASK, ISP_AF_BLK_SFT_AST_BLK_VIDX(0));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT, ISP_AF_BLK_SFT_AST_BLK_SFT_MASK, ISP_AF_BLK_SFT_AST_BLK_SFT(12));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT, ISP_AF_BLK_SFT_AST_BLK_GAIN_MASK, ISP_AF_BLK_SFT_AST_BLK_GAIN(146));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT, ISP_AF_BLK_SFT_SUM_SFT_MASK, ISP_AF_BLK_SFT_SUM_SFT(5));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT, ISP_AF_BLK_SFT_IIR_VSIZE_SFT_MASK, ISP_AF_BLK_SFT_IIR_VSIZE_SFT(1));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_Y_SFT, ISP_AF_ROI_YCNT_SFT_1_MASK, ISP_AF_ROI_YCNT_SFT_1(5));
	c4_isp_base_update_bits(isp, ISP_AF_ROI1_STA_Y_SFT, ISP_AF_ROI_Y_SFT_1_MASK, ISP_AF_ROI_Y_SFT_1(8));

	c4_isp_base_update_bits(isp, ISP_AF_REFREQ_INFO, ISP_AF_STAT_RFREQ_CNT_MASK, ISP_AF_STAT_RFREQ_CNT(1));
	c4_isp_base_update_bits(isp, ISP_AF_REFREQ_INFO, ISP_AF_DEBUG_MODE_MASK, ISP_AF_DEBUG_MODE(0));



#if 0
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT,
				ISP_AF_BLK_SFT_AST_BLK_GAIN_MASK,
				ISP_AF_BLK_SFT_AST_BLK_GAIN(af->ast_blk_gain));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT,
				ISP_AF_BLK_SFT_AST_BLK_SFT_MASK,
				ISP_AF_BLK_SFT_AST_BLK_SFT(af->ast_blk_sft));
	c4_isp_base_update_bits(isp, ISP_AF_BLK_SFT,
				ISP_AF_BLK_SFT_AST_BLK_VIDX_MASK,
				ISP_AF_BLK_SFT_AST_BLK_VIDX(af->ast_blk_vidx));
#endif

	c4_isp_base_update_bits(isp, VIU_DMAWR_SIZE0,
				VIU_DMAWR_SIZE0_AF_SIZE_MASK,
				VIU_DMAWR_SIZE0_AF_SIZE(af->blk_hnum));


	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_AF_STAT_CRTL,
					ISP_TOP_AF_STAT_CRTL_EN_MASK,
					ISP_TOP_AF_STAT_CRTL_EN);
}

void c4_isp_febe_cfg_flkr_config(struct c4_isp_device *isp,
				 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_flkr_config *flkr = &block->flkr_cfg;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FLKR_STAT_CRTL,
					ISP_TOP_FLKR_STAT_CRTL_STAT_EN_MASK,
					ISP_TOP_FLKR_STAT_CRTL_STAT_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_STA_CTRL0,
				ISP_STA_CTRL0_FLKR_DOMAIN_MASK,
				flkr->domain_sel << 3);

	c4_isp_base_update_bits(isp, ISP_DEFLICKER_CNTL,
				ISP_DEFLICKER_CNTL_BINNING_RS_MASK,
				ISP_DEFLICKER_CNTL_BINNING_RS(flkr->binning_rs));

	c4_isp_base_update_bits(isp, ISP_DEFLICKER_STAT_XPOSITION,
				ISP_DEFLICKER_STAT_XPOSITION_STAT_XST_MASK,
				ISP_DEFLICKER_STAT_XPOSITION_STAT_XST(flkr->stat_xst));
	c4_isp_base_update_bits(isp, ISP_DEFLICKER_STAT_XPOSITION,
				ISP_DEFLICKER_STAT_XPOSITION_STAT_XED_MASK,
				ISP_DEFLICKER_STAT_XPOSITION_STAT_XED(flkr->stat_xed));

	c4_isp_base_update_bits(isp, ISP_DEFLICKER_STAT_YPOSITION,
				ISP_DEFLICKER_STAT_YPOSITION_STAT_YST_MASK,
				ISP_DEFLICKER_STAT_YPOSITION_STAT_YST(flkr->stat_yst));
	c4_isp_base_update_bits(isp, ISP_DEFLICKER_STAT_YPOSITION,
				ISP_DEFLICKER_STAT_YPOSITION_STAT_YED_MASK,
				ISP_DEFLICKER_STAT_YPOSITION_STAT_YED(flkr->stat_yed));

	c4_isp_base_update_bits(isp, ISP_TOP_FLKR_STAT_CRTL,
				ISP_TOP_FLKR_STAT_CRTL_DET_EN_MASK,
				ISP_TOP_FLKR_STAT_CRTL_DET_EN);

	c4_isp_base_update_bits(isp, ISP_TOP_FLKR_STAT_CRTL,
				ISP_TOP_FLKR_STAT_CRTL_STAT_POS_MASK,
				ISP_TOP_FLKR_STAT_CRTL_STAT_POS(flkr->tap_point));

	if (flkr->tap_point == C4_ISP_FLKR_STATS_TAP_FEO) {
		c4_isp_base_update_bits(isp, ISP_DEFLICKER_CNTL,
					ISP_DEFLICKER_CNTL_RO_MODE_MASK,
					ISP_DEFLICKER_CNTL_RO_MODE_AVG_CUR_P1);
	} else {
		c4_isp_base_update_bits(isp, ISP_DEFLICKER_CNTL,
					ISP_DEFLICKER_CNTL_RO_MODE_MASK,
					ISP_DEFLICKER_CNTL_RO_MODE_AVG_CUR);
	}

	c4_isp_base_update_bits(isp, ISP_DEFLICKER_DIV_COEF,
				ISP_DEFLICKER_DIV_COEF_STAT_DIV_COEF_MASK,
				ISP_DEFLICKER_DIV_COEF_STAT_DIV_COEF(flkr->stat_div_coef));

	c4_isp_base_write(isp, ISP_DEFLICKER_WDR_RATIO, flkr->wdr_ratio);

	if (flkr->tap_point == C4_ISP_FLKR_STATS_TAP_POST)
		c4_isp_base_update_bits(isp, ISP_DEFLICKER_CNTL,
					ISP_DEFLICKER_CNTL_INPUT_FORMAT_MASK,
					ISP_DEFLICKER_CNTL_INPUT_FORMAT_RGB);
	else
		c4_isp_base_update_bits(isp, ISP_DEFLICKER_CNTL,
					ISP_DEFLICKER_CNTL_INPUT_FORMAT_MASK,
					ISP_DEFLICKER_CNTL_INPUT_FORMAT_RAW);

	c4_isp_base_update_bits(isp, VIU_DMAWR_SIZE1,
				VIU_DMAWR_SIZE1_FLKR_SIZE_MASK,
				VIU_DMAWR_SIZE1_FLKR_SIZE(32));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FLKR_STAT_CRTL,
					ISP_TOP_FLKR_STAT_CRTL_STAT_EN_MASK,
					ISP_TOP_FLKR_STAT_CRTL_STAT_EN);
}

void c4_isp_febe_cfg_post_config(struct c4_isp_device *isp,
				 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_post_config *post = &block->post_cfg;
	unsigned int i;
	u32 val;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_POST_LC_STA_CTRL0,
					ISP_POST_LC_STA_CTRL0_BLK_EN_MASK,
					ISP_POST_LC_STA_CTRL0_BLK_DIS);
		c4_isp_base_update_bits(isp, ISP_POST_LC_STA_CTRL0,
					ISP_POST_LC_STA_CTRL0_GLB_EN_MASK,
					ISP_POST_LC_STA_CTRL0_GLB_DIS);
		c4_isp_base_update_bits(isp, ISP_POST_LC_STA_CTRL0,
					ISP_POST_LC_STA_CTRL0_DNLP_EN_MASK,
					ISP_POST_LC_STA_CTRL0_DNLP_DIS);
		return;
	}

	val = post->pdpc_en ? ISP_TOP_POST_CTRL_DPC_EN : ISP_TOP_POST_CTRL_DPC_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL, ISP_TOP_POST_CTRL_DPC_MASK, val);

	val = post->bsc_en ? ISP_TOP_POST_CTRL_BSC_EN : ISP_TOP_POST_CTRL_BSC_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL, ISP_TOP_POST_CTRL_BSC_MASK, val);

	for (i = 0; i < 6; i++) {
		c4_isp_base_write(isp, ISP_LC_CURVE_BLK_HIDX_0 + i * 4,
				  ISP_LC_CURVE_BLK_HIDX_0_0(post->blk_hidx[i * 2 + 0]) |
				  ISP_LC_CURVE_BLK_HIDX_0_1(post->blk_hidx[i * 2 + 1]));

		c4_isp_base_write(isp, ISP_LC_STA_HIDX_0 + i * 4,
				  ISP_LC_STA_HIDX_0_0(post->lcsta_hidx[i * 2 + 0]) |
				  ISP_LC_STA_HIDX_0_1(post->lcsta_hidx[i * 2 + 1]));
	}

	c4_isp_base_write(isp, ISP_LC_CURVE_BLK_HIDX_12, post->blk_hidx[12]);
	c4_isp_base_write(isp, ISP_LC_STA_HIDX_12, post->lcsta_hidx[12]);

	for (i = 0; i < 4; i++) {
		c4_isp_base_write(isp, ISP_LC_CURVE_BLK_VIDX_0 + i * 4,
				  ISP_LC_CURVE_BLK_VIDX_0_0(post->blk_vidx[i * 2 + 0]) |
				  ISP_LC_CURVE_BLK_VIDX_0_1(post->blk_vidx[i * 2 + 1]));

		c4_isp_base_write(isp, ISP_LC_STA_VIDX_0 + i * 4,
				  ISP_LC_STA_VIDX_0_0(post->lcsta_vidx[i * 2 + 0]) |
				  ISP_LC_STA_VIDX_0_1(post->lcsta_vidx[i * 2 + 1]));
	}

	c4_isp_base_write(isp, ISP_LC_CURVE_BLK_VIDX_8, post->blk_vidx[8]);
	c4_isp_base_write(isp, ISP_LC_STA_VIDX_8, post->lcsta_vidx[8]);

	c4_isp_base_write(isp, ISP_LC_HV_NUM,
			  ISP_LC_HV_NUM_VNUM(post->blk_vnum) |
			  ISP_LC_HV_NUM_HNUM(post->blk_hnum));
	c4_isp_base_write(isp, ISP_LC_STA_HV_NUM,
			  ISP_LC_STA_HV_NUM_HNUM(post->lcsta_hnum) |
			  ISP_LC_STA_HV_NUM_VNUM(post->lcsta_vnum));

	c4_isp_base_write(isp, ISP_PST_GLBWIN_H,
			  ISP_PST_GLBWIN_H_START(post->pst_glbwin_hstart) |
			  ISP_PST_GLBWIN_H_END(post->pst_glbwin_hend));
	c4_isp_base_write(isp, ISP_PST_GLBWIN_V,
			  ISP_PST_GLBWIN_V_START(post->pst_glbwin_vstart) |
			  ISP_PST_GLBWIN_V_END(post->pst_glbwin_vend));

	c4_isp_base_write(isp, ISP_DNLP_GLBWIN_H,
			  ISP_DNLP_GLBWIN_H_START(post->dnlp_glbwin_hstart) |
			  ISP_DNLP_GLBWIN_H_END(post->dnlp_glbwin_hend));
	c4_isp_base_write(isp, ISP_DNLP_GLBWIN_V,
			  ISP_DNLP_GLBWIN_V_START(post->dnlp_glbwin_vstart) |
			  ISP_DNLP_GLBWIN_V_END(post->dnlp_glbwin_vend));

	c4_isp_base_update_bits(isp, VIU_DMAWR_SIZE2,
				VIU_DMAWR_SIZE2_POST_SIZE_MASK,
				VIU_DMAWR_SIZE2_POST_SIZE(64));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE) {
		c4_isp_base_update_bits(isp, ISP_POST_LC_STA_CTRL0,
					ISP_POST_LC_STA_CTRL0_BLK_EN_MASK,
					ISP_POST_LC_STA_CTRL0_BLK_EN);
		c4_isp_base_update_bits(isp, ISP_POST_LC_STA_CTRL0,
					ISP_POST_LC_STA_CTRL0_GLB_EN_MASK,
					ISP_POST_LC_STA_CTRL0_GLB_EN);
		c4_isp_base_update_bits(isp, ISP_POST_LC_STA_CTRL0,
					ISP_POST_LC_STA_CTRL0_DNLP_EN_MASK,
					ISP_POST_LC_STA_CTRL0_DNLP_EN);
	}
}

void c4_isp_febe_cfg_pst_gamma(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block)
{
	const struct c4_isp_params_pst_gamma *gm = &block->pst_gamma;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_GAMMA_MASK,
					ISP_TOP_POST_CTRL_GAMMA_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_PST_GAMMA_LUT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_PST_GAMMA_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (i = 0; i < ARRAY_SIZE(gm->lut) / 2; i++)
		c4_isp_base_write(isp, ISP_PST_GAMMA_LUT_DATA,
				  ISP_PST_GAMMA_LUT_DATA0(gm->lut[i * 2]) |
				  ISP_PST_GAMMA_LUT_DATA1(gm->lut[i * 2 + 1]));

	if (ARRAY_SIZE(gm->lut) % 2)
		c4_isp_base_write(isp, ISP_PST_GAMMA_LUT_DATA,
				  ISP_PST_GAMMA_LUT_DATA0(gm->lut[i * 2]));

	c4_isp_base_rdma_set_lut_sign(isp, ISP_PST_GAMMA_LUT_DATA, C4_ISP_RDMA_LUT_END);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_GAMMA_MASK,
					ISP_TOP_POST_CTRL_GAMMA_EN);
}

void c4_isp_febe_cfg_ccm(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_ccm *ccm = &block->ccm;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_CCM_MASK,
					ISP_TOP_POST_CTRL_CCM_DIS);
		return;
	}

	for (i = 0; i < 4; i++) {
		c4_isp_base_write(isp, ISP_CCM_CR_BY_LUMA0 + i * 4,
				  ISP_CCM_CR_BY_LUMA0_0(ccm->cr_by_luma[i * 4 + 0]) |
				  ISP_CCM_CR_BY_LUMA0_1(ccm->cr_by_luma[i * 4 + 1]) |
				  ISP_CCM_CR_BY_LUMA0_2(ccm->cr_by_luma[i * 4 + 2]) |
				  ISP_CCM_CR_BY_LUMA0_3(ccm->cr_by_luma[i * 4 + 3]));
		c4_isp_base_write(isp, ISP_CCM_CR_BY_SAT0 + i * 4,
				  ISP_CCM_CR_BY_SAT0_0(ccm->cr_by_sat[i * 4 + 0]) |
				  ISP_CCM_CR_BY_SAT0_1(ccm->cr_by_sat[i * 4 + 1]) |
				  ISP_CCM_CR_BY_SAT0_2(ccm->cr_by_sat[i * 4 + 2]) |
				  ISP_CCM_CR_BY_SAT0_3(ccm->cr_by_sat[i * 4 + 3]));
	}

	c4_isp_base_write(isp, ISP_CCM_CR_BY_LUMA4, ccm->cr_by_luma[16]);
	c4_isp_base_write(isp, ISP_CCM_CR_BY_SAT4, ccm->cr_by_sat[16]);

	c4_isp_base_update_bits(isp, ISP_PST_CCM_BLC_CMPS,
				ISP_PST_CCM_BLC_CMPS_NEG_PROT_STR_MASK,
				ISP_PST_CCM_BLC_CMPS_NEG_PROT_STR(ccm->neg_prot_str));

	for (i = 0; i < 3; i++) {
		c4_isp_base_write(isp, ISP_CCM_MTX_00_01 + i * 8,
				  ISP_CCM_MTX_00_01_00(ccm->matrix[i][0]) |
				  ISP_CCM_MTX_00_01_01(ccm->matrix[i][1]));
		c4_isp_base_write(isp, ISP_CCM_MTX_02_03 + i * 8,
				  ISP_CCM_MTX_02_03_02(ccm->matrix[i][2]));
	}

	c4_isp_base_write(isp, ISP_CCM_CTL, ccm->cr_en);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
			c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
						ISP_TOP_POST_CTRL_CCM_MASK,
						ISP_TOP_POST_CTRL_CCM_EN);
}

/* Configure color space conversion matrix parameters */
void c4_isp_febe_cfg_csc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_csc *csc = &block->csc;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_CSC_MASK,
					ISP_TOP_POST_CTRL_CSC_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_CM0_COEF00_01,
			  ISP_CM0_COEF00_01_00(csc->matrix[0][0]) |
			  ISP_CM0_COEF00_01_01(csc->matrix[0][1]));
	c4_isp_base_write(isp, ISP_CM0_COEF02_10,
			  ISP_CM0_COEF02_10_02(csc->matrix[0][2]) |
			  ISP_CM0_COEF02_10_10(csc->matrix[1][0]));
	c4_isp_base_write(isp, ISP_CM0_COEF11_12,
			  ISP_CM0_COEF11_12_11(csc->matrix[1][1]) |
			  ISP_CM0_COEF11_12_12(csc->matrix[1][2]));
	c4_isp_base_write(isp, ISP_CM0_COEF20_21,
			  ISP_CM0_COEF20_21_20(csc->matrix[2][0]) |
			  ISP_CM0_COEF20_21_21(csc->matrix[2][1]));
	c4_isp_base_write(isp, ISP_CM0_COEF22_OUP_OFST0,
			  ISP_CM0_COEF22_OUP_OFST0_22(csc->matrix[2][2]) |
			  ISP_CM0_COEF22_OUP_OFST0_OUP_0(csc->offset_oup[0]));
	c4_isp_base_write(isp, ISP_CM0_OUP_OFST12_RS,
			  ISP_CM0_OUP_OFST12_RS_OUP_1(csc->offset_oup[1]) |
			  ISP_CM0_OUP_OFST12_RS_OUP_2(csc->offset_oup[2]) |
			  ISP_CM0_OUP_OFST12_RS_MTRX_RS(csc->mtrx_rs));

	for (i = 0; i < 4; i++)
		c4_isp_base_write(isp, ISP_LC_YUV2RGB_MAT_0 + i * 4,
				  ISP_LC_YUV2RGB_MAT_0_0(csc->lc_yuv2rgb_mat3x3[i * 2 + 0]) |
				  ISP_LC_YUV2RGB_MAT_0_1(csc->lc_yuv2rgb_mat3x3[i * 2 + 1]));

	c4_isp_base_write(isp, ISP_LC_YUV2RGB_MAT_8, csc->lc_yuv2rgb_mat3x3[8]);

	c4_isp_base_write(isp, ISP_CM0_INP_OFST01,
			  ISP_CM0_INP_OFST01_0(csc->offset_inp[0]) |
			  ISP_CM0_INP_OFST01_1(csc->offset_inp[1]));
	c4_isp_base_write(isp, ISP_CM0_INP_OFST2,
			  ISP_CM0_INP_OFST2_2(csc->offset_inp[2]));

	c4_isp_base_write(isp, ISP_LC_YUV2RGB_OFST,
			  ISP_LC_YUV2RGB_OFST_0(csc->lc_yuv2rgb_ofset[0]) |
			  ISP_LC_YUV2RGB_OFST_1(csc->lc_yuv2rgb_ofset[1]));
	c4_isp_base_write(isp, ISP_LC_YUV2RGB_CLIP,
			  ISP_LC_YUV2RGB_CLIP_0(csc->lc_yuv2rgb_clip[0]) |
			  ISP_LC_YUV2RGB_CLIP_1(csc->lc_yuv2rgb_clip[1]) |
			  ISP_LC_YUV2RGB_CLIP_RS(csc->lc_yuv2rgb_rs));

	c4_isp_base_write(isp, ISP_LC_STA_CSC_PREOFST_GLB,
			  ISP_LC_STA_CSC_PREOFST_GLB_1(csc->lcsta_csc_preofst[1]) |
			  ISP_LC_STA_CSC_PREOFST_GLB_0(csc->lcsta_csc_preofst[0]));
	c4_isp_base_write(isp, ISP_LC_STA_CSC_PSTOFST_GLB,
			  ISP_LC_STA_CSC_PSTOFST_GLB_1(csc->lcsta_csc_pstofst[1]) |
			  ISP_LC_STA_CSC_PSTOFST_GLB_0(csc->lcsta_csc_pstofst[0]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_CSC_MASK,
					ISP_TOP_POST_CTRL_CSC_EN);
}

void c4_isp_febe_cfg_blc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_blc *blc = &block->blc;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_BLC_MASK,
					ISP_TOP_OBE_CTRL_BLC_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_LSWB_BLC_OFST0,
			  ISP_LSWB_BLC_OFST0_1(blc->blc_ofst[1]) |
			  ISP_LSWB_BLC_OFST0_0(blc->blc_ofst[0]));
	c4_isp_base_write(isp, ISP_LSWB_BLC_OFST1,
			  ISP_LSWB_BLC_OFST1_3(blc->blc_ofst[3]) |
			  ISP_LSWB_BLC_OFST1_2(blc->blc_ofst[2]));

	c4_isp_base_update_bits(isp, ISP_LSWB_IDG_OFST,
				ISP_LSWB_IDG_OFST_OFST_MASK,
				ISP_LSWB_IDG_OFST_OFST(blc->idg_ofst));
	c4_isp_base_write(isp, ISP_FED_DG_OFST, blc->dg_ofst);

	c4_isp_base_update_bits(isp, ISP_GE0_BLC, ISP_GE0_BLC_OFST_MASK,
				ISP_GE0_BLC_OFST(blc->ge_blc_ofst[0]));
	c4_isp_base_update_bits(isp, ISP_GE1_BLC, ISP_GE1_BLC_OFST_MASK,
				ISP_GE1_BLC_OFST(blc->ge_blc_ofst[1]));

	c4_isp_base_write(isp, ISP_DPC_FC_CTL2,
			  ISP_DPC_FC_CTL2_SAT_TH(blc->dpc_fc_sat_th) |
			  ISP_DPC_FC_CTL2_BL(blc->dpc_bl));
	c4_isp_base_write(isp, ISP_FED_SQRT_PRE_OFST, blc->sqrt_pre_ofst);
	c4_isp_base_write(isp, ISP_FED_SQRT_PST_OFST, blc->sqrt_pst_ofst);
	c4_isp_base_write(isp, ISP_LSWB_EOTF_OFST0, blc->eotf_pre_ofst);
	c4_isp_base_write(isp, ISP_LSWB_EOTF_OFST1, blc->eotf_pst_ofst);

	c4_isp_base_update_bits(isp, RAWTNR_NL_PART,
				RAWTNR_NL_PART_BLACK_LEVEL_MASK,
				RAWTNR_NL_PART_BLACK_LEVEL(blc->rawtnr_black_level));
	c4_isp_base_update_bits(isp, RAWSNR_NL_PART,
				RAWSNR_NL_PART_BLACK_LEVEL_MASK,
				RAWSNR_NL_PART_BLACK_LEVEL(blc->rawsnr_black_level));
	c4_isp_base_update_bits(isp, ISP_RAWTSNR_MN_2,
				ISP_RAWTSNR_MN_2_PRE_OFST_MASK,
				ISP_RAWTSNR_MN_2_PRE_OFST(blc->rawtsnr_mn_pre_ofst));

	c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
			ISP_TOP_POST_CTRL_BLC_EXT_MASK,
			blc->blc_ext_en? ISP_TOP_POST_CTRL_BLC_EXT_EN :
							ISP_TOP_POST_CTRL_BLC_EXT_DIS);
	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_BLC_MASK,
					ISP_TOP_OBE_CTRL_BLC_EN);
}

void c4_isp_febe_cfg_gtm(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_gtm *gtm = &block->gtm;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_GTM_MASK,
					ISP_TOP_OBE_CTRL_GTM_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_GTM_LUT129_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_GTM_LUT129_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (i = 0; i < ARRAY_SIZE(gtm->lut) / 2; i++)
		c4_isp_base_write(isp, ISP_GTM_LUT129_DATA,
				  ISP_GTM_LUT129_DATA0(gtm->lut[i * 2 + 0]) |
				  ISP_GTM_LUT129_DATA1(gtm->lut[i * 2 + 1]));

	if (ARRAY_SIZE(gtm->lut) % 2)
		c4_isp_base_write(isp, ISP_GTM_LUT129_DATA,
				  ISP_GTM_LUT129_DATA0(gtm->lut[i * 2 + 0]));

	c4_isp_base_rdma_set_lut_sign(isp, ISP_GTM_LUT129_DATA, C4_ISP_RDMA_LUT_END);

	c4_isp_base_update_bits(isp, ISP_GTM_GAIN,
				ISP_GTM_GAIN_LUT_MODE_MASK,
				ISP_GTM_GAIN_LUT_MODE(gtm->lut_mode));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_GTM_MASK,
					ISP_TOP_OBE_CTRL_GTM_EN);
}

void c4_isp_febe_cfg_lens_mesh(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block)
{
	const struct c4_isp_params_lens_mesh *mesh = &block->lens_mesh;
	u32 i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_LNS_MESH_MASK,
					ISP_TOP_OBE_CTRL_LNS_MESH_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_LSWB_MS_PARAM,
				ISP_LSWB_MS_PARAM_ALPMODE_MASK,
				ISP_LSWB_MS_PARAM_ALPMODE(mesh->mesh_alpmode));
	c4_isp_base_update_bits(isp, ISP_LSWB_MS_PARAM,
				ISP_LSWB_MS_PARAM_HLUT_MODE_MASK,
				ISP_LSWB_MS_PARAM_HLUT_MODE(mesh->mesh_hlut_mode));
	c4_isp_base_update_bits(isp, ISP_LSWB_MS_PARAM,
				ISP_LSWB_MS_PARAM_VLUT_MODE_MASK,
				ISP_LSWB_MS_PARAM_VLUT_MODE(mesh->mesh_vlut_mode));
	c4_isp_base_write(isp, ISP_LSWB_MS_LUTNORM_0, mesh->mesh_lutnorm_grbg[0]);
	c4_isp_base_write(isp, ISP_LSWB_MS_LUTNORM_1, mesh->mesh_lutnorm_grbg[1]);
	c4_isp_base_write(isp, ISP_LSWB_MS_LUTNORM_2, mesh->mesh_lutnorm_grbg[2]);

	c4_isp_base_write(isp, ISP_LSWB_MS_NUM,
			  ISP_LSWB_MS_NUM_YNUM(mesh->mesh_ynum) |
			  ISP_LSWB_MS_NUM_XNUM(mesh->mesh_xnum));
	c4_isp_base_write(isp, ISP_LSWB_MS_LIMIT,
			  ISP_LSWB_MS_LIMIT_YLIMIT(mesh->mesh_ylimit) |
			  ISP_LSWB_MS_LIMIT_XLIMIT(mesh->mesh_xlimit));
	c4_isp_base_write(isp, ISP_LSWB_MS_XSCALE, mesh->mesh_xscale);
	c4_isp_base_write(isp, ISP_LSWB_MS_YSCALE, mesh->mesh_yscale);

	c4_isp_base_update_bits(isp, ISP_LSWB_MS_PARAM,
				ISP_LSWB_MS_PARAM_MESH_STRENGTH_MASK,
				ISP_LSWB_MS_PARAM_MESH_STRENGTH(mesh->mesh_strength));
	c4_isp_base_write(isp, ISP_LSWB_MS_ALP,
			  ISP_LSWB_MS_ALP_3(mesh->mesh_alp[3]) |
			  ISP_LSWB_MS_ALP_2(mesh->mesh_alp[2]) |
			  ISP_LSWB_MS_ALP_1(mesh->mesh_alp[1]) |
			  ISP_LSWB_MS_ALP_0(mesh->mesh_alp[0]));
	c4_isp_base_update_bits(isp, ISP_LSWB_MS_PARAM,
				ISP_LSWB_MS_PARAM_PRTMODE_MASK,
				ISP_LSWB_MS_PARAM_PRTMODE(mesh->mesh_prtmode));

	if (mesh->light_update) {
		c4_isp_base_write(isp, ISP_LNS_MESH_LUT_ADDR, 0);

		c4_isp_base_rdma_set_lut_sign(isp, ISP_LNS_MESH_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

		for (i = 0; i < ARRAY_SIZE(mesh->light0_lut) / 3; i++)
			c4_isp_base_write(isp, ISP_LNS_MESH_LUT_DATA,
					  ISP_LNS_MESH_LUT_DATA0(mesh->light0_lut[i * 3 + 0]) |
					  ISP_LNS_MESH_LUT_DATA1(mesh->light0_lut[i * 3 + 1]) |
					  ISP_LNS_MESH_LUT_DATA2(mesh->light0_lut[i * 3 + 2]));
		for (i = 0; i < ARRAY_SIZE(mesh->light1_lut) / 3; i++)
			c4_isp_base_write(isp, ISP_LNS_MESH_LUT_DATA,
					  ISP_LNS_MESH_LUT_DATA0(mesh->light1_lut[i * 3 + 0]) |
					  ISP_LNS_MESH_LUT_DATA1(mesh->light1_lut[i * 3 + 1]) |
					  ISP_LNS_MESH_LUT_DATA2(mesh->light1_lut[i * 3 + 2]));
		for (i = 0; i < ARRAY_SIZE(mesh->light2_lut) / 3; i++)
			c4_isp_base_write(isp, ISP_LNS_MESH_LUT_DATA,
					  ISP_LNS_MESH_LUT_DATA0(mesh->light2_lut[i * 3 + 0]) |
					  ISP_LNS_MESH_LUT_DATA1(mesh->light2_lut[i * 3 + 1]) |
					  ISP_LNS_MESH_LUT_DATA2(mesh->light2_lut[i * 3 + 2]));
		for (i = 0; i < ARRAY_SIZE(mesh->light3_lut) / 3; i++)
			c4_isp_base_write(isp, ISP_LNS_MESH_LUT_DATA,
					  ISP_LNS_MESH_LUT_DATA0(mesh->light3_lut[i * 3 + 0]) |
					  ISP_LNS_MESH_LUT_DATA1(mesh->light3_lut[i * 3 + 1]) |
					  ISP_LNS_MESH_LUT_DATA2(mesh->light3_lut[i * 3 + 2]));

		c4_isp_base_rdma_set_lut_sign(isp, ISP_LNS_MESH_LUT_DATA, C4_ISP_RDMA_LUT_END);
	}

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_LNS_MESH_MASK,
					ISP_TOP_OBE_CTRL_LNS_MESH_EN);
}

void c4_isp_febe_cfg_lens_rad(struct c4_isp_device *isp,
			      const union c4_isp_params_block *block)
{
	const struct c4_isp_params_lens_rad *rad = &block->lens_rad;
	u32 i, j;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_LNS_RAD_MASK,
					ISP_TOP_OBE_CTRL_LNS_RAD_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_LSWB_RS_PARAM,
				ISP_LSWB_RS_PARAM_STRENGTH_MASK,
				ISP_LSWB_RS_PARAM_STRENGTH(rad->rad_strength));

	c4_isp_base_write(isp, ISP_LSWB_RS_SCALE,
			  ISP_LSWB_RS_SCALE_YSCALE(rad->rad_yscale) |
			  ISP_LSWB_RS_SCALE_XSCALE(rad->rad_xscale));
	c4_isp_base_write(isp, ISP_LSWB_RS_CENTER,
			  ISP_LSWB_RS_CENTER_Y(rad->rad_center_y) |
			  ISP_LSWB_RS_CENTER_X(rad->rad_center_x));

	for (i = 0; i < 3; i++)
		c4_isp_base_write(isp, ISP_LSWB_RS_CENTEROFST_0 + i * 4,
				  ISP_LSWB_RS_CENTEROFST_0_GAIN_0(rad->rad_mult_gain[i]) |
				  ISP_LSWB_RS_CENTEROFST_0_OFST_Y_0(rad->rad_centofst_y[i]) |
				  ISP_LSWB_RS_CENTEROFST_0_OFST_X_0(rad->rad_centofst_x[i]));

	if (rad->lut_update) {
		c4_isp_base_write(isp, ISP_LNS_RAD_LUT_ADDR, 0);

		c4_isp_base_rdma_set_lut_sign(isp, ISP_LNS_RAD_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

		for (j = 0; j < 3; j++) {
			for (i = 0; i < ARRAY_SIZE(rad->lut) / 2; i++) {
				c4_isp_base_write(isp, ISP_LNS_RAD_LUT_DATA,
						  ISP_LNS_RAD_LUT_DATA0(rad->lut[i * 2 + 0][j]) |
						  ISP_LNS_RAD_LUT_DATA1(rad->lut[i * 2 + 1][j]));
			}

			if (ARRAY_SIZE(rad->lut) % 6)
				c4_isp_base_write(isp, ISP_LNS_RAD_LUT_DATA,
						  ISP_LNS_RAD_LUT_DATA0(rad->lut[i * 2 + 0][j]));
		}

		c4_isp_base_rdma_set_lut_sign(isp, ISP_LNS_RAD_LUT_DATA, C4_ISP_RDMA_LUT_END);
	}

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_LNS_RAD_MASK,
					ISP_TOP_OBE_CTRL_LNS_RAD_EN);
}

void c4_isp_febe_cfg_lens_eotf1(struct c4_isp_device *isp,
				const union c4_isp_params_block *block)
{
	const struct c4_isp_params_lens_eotf1 *eotf1 = &block->lens_eotf1;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_EOTF_MASK,
					ISP_TOP_OBE_CTRL_EOTF_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_LNS_EOTF1_LUT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_LNS_EOTF1_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (unsigned int i = 0; i < ARRAY_SIZE(eotf1->lut); i++)
		c4_isp_base_write(isp, ISP_LNS_EOTF1_LUT_DATA,
				  ISP_LNS_EOTF1_LUT_DATA0(eotf1->lut[i]));

	c4_isp_base_rdma_set_lut_sign(isp, ISP_LNS_EOTF1_LUT_DATA, C4_ISP_RDMA_LUT_END);

	c4_isp_base_update_bits(isp, ISP_LSWB_EOTF_PARAM,
				ISP_LSWB_EOTF_PARAM_MODE_MASK,
				ISP_LSWB_EOTF_PARAM_MODE(eotf1->eotf1_mode));
	c4_isp_base_write(isp, ISP_LSWB_EOTF_NUM_4567,
			  ISP_LSWB_EOTF_NUM_4567_4(eotf1->eotf1_num[4]) |
			  ISP_LSWB_EOTF_NUM_4567_5(eotf1->eotf1_num[5]) |
			  ISP_LSWB_EOTF_NUM_4567_6(eotf1->eotf1_num[6]) |
			  ISP_LSWB_EOTF_NUM_4567_7(eotf1->eotf1_num[7]));
	c4_isp_base_write(isp, ISP_LSWB_EOTF_NUM_0123,
			  ISP_LSWB_EOTF_NUM_0123_0(eotf1->eotf1_num[0]) |
			  ISP_LSWB_EOTF_NUM_0123_1(eotf1->eotf1_num[1]) |
			  ISP_LSWB_EOTF_NUM_0123_2(eotf1->eotf1_num[2]) |
			  ISP_LSWB_EOTF_NUM_0123_3(eotf1->eotf1_num[3]));
	c4_isp_base_write(isp, ISP_LSWB_EOTF_STP,
			  ISP_LSWB_EOTF_STP_7(eotf1->eotf1_stp[7]) |
			  ISP_LSWB_EOTF_STP_6(eotf1->eotf1_stp[6]) |
			  ISP_LSWB_EOTF_STP_5(eotf1->eotf1_stp[5]) |
			  ISP_LSWB_EOTF_STP_4(eotf1->eotf1_stp[4]) |
			  ISP_LSWB_EOTF_STP_3(eotf1->eotf1_stp[3]) |
			  ISP_LSWB_EOTF_STP_2(eotf1->eotf1_stp[2]) |
			  ISP_LSWB_EOTF_STP_1(eotf1->eotf1_stp[1]) |
			  ISP_LSWB_EOTF_STP_0(eotf1->eotf1_stp[0]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_EOTF_MASK,
					ISP_TOP_OBE_CTRL_EOTF_EN);
}

void c4_isp_febe_cfg_sqrt(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block)
{
	const struct c4_isp_params_sqrt *sqrt = &block->sqrt;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_SQRT_MASK,
					ISP_TOP_FED_CTRL_SQRT_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_FED_SQRT0_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_FED_SQRT0_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (unsigned int i = 0; i < ARRAY_SIZE(sqrt->lut0); i++)
		c4_isp_base_write(isp, ISP_FED_SQRT0_DATA,
				  ISP_FED_SQRT0_DATA0(sqrt->lut0[i]));

	c4_isp_base_rdma_set_lut_sign(isp, ISP_FED_SQRT0_DATA, C4_ISP_RDMA_LUT_END);

	c4_isp_base_write(isp, ISP_FED_SQRT1_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_FED_SQRT1_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (unsigned int i = 0; i < ARRAY_SIZE(sqrt->lut1); i++)
		c4_isp_base_write(isp, ISP_FED_SQRT1_DATA,
				  ISP_FED_SQRT1_DATA0(sqrt->lut1[i]));

	c4_isp_base_rdma_set_lut_sign(isp, ISP_FED_SQRT1_DATA, C4_ISP_RDMA_LUT_END);

	c4_isp_base_update_bits(isp, ISP_FED_SQRT_EN_MODE,
				ISP_FED_SQRT_EN_MODE_MODE_MASK,
				ISP_FED_SQRT_EN_MODE_MODE(sqrt->sqrt1_mode));
	c4_isp_base_write(isp, ISP_FED_SQRT_STP,
			  ISP_FED_SQRT_STP_0(sqrt->sqrt1_stp[0]) |
			  ISP_FED_SQRT_STP_1(sqrt->sqrt1_stp[1]) |
			  ISP_FED_SQRT_STP_2(sqrt->sqrt1_stp[2]) |
			  ISP_FED_SQRT_STP_3(sqrt->sqrt1_stp[3]) |
			  ISP_FED_SQRT_STP_4(sqrt->sqrt1_stp[4]) |
			  ISP_FED_SQRT_STP_5(sqrt->sqrt1_stp[5]) |
			  ISP_FED_SQRT_STP_6(sqrt->sqrt1_stp[6]) |
			  ISP_FED_SQRT_STP_7(sqrt->sqrt1_stp[7]));

	c4_isp_base_write(isp, ISP_FED_SQRT_NUM_4567,
			  ISP_FED_SQRT_NUM_4567_4(sqrt->sqrt1_num[4]) |
			  ISP_FED_SQRT_NUM_4567_5(sqrt->sqrt1_num[5]) |
			  ISP_FED_SQRT_NUM_4567_6(sqrt->sqrt1_num[6]) |
			  ISP_FED_SQRT_NUM_4567_7(sqrt->sqrt1_num[7]));
	c4_isp_base_write(isp, ISP_FED_SQRT_NUM_0123,
			  ISP_FED_SQRT_NUM_0123_0(sqrt->sqrt1_num[0]) |
			  ISP_FED_SQRT_NUM_0123_1(sqrt->sqrt1_num[1]) |
			  ISP_FED_SQRT_NUM_0123_2(sqrt->sqrt1_num[2]) |
			  ISP_FED_SQRT_NUM_0123_3(sqrt->sqrt1_num[3]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_SQRT_MASK,
					ISP_TOP_FED_CTRL_SQRT_EN);
}

void c4_isp_febe_cfg_lut3d(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block)
{
	const struct c4_isp_params_lut3d *lut3d = &block->lut3d;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_LUT3D_MASK,
					ISP_TOP_POST_CTRL_LUT3D_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_LUT3D_APB2RAM_CTRL,
				ISP_LUT3D_APB2RAM_CTRL_CBUS_EN_MASK,
				ISP_LUT3D_APB2RAM_CTRL_CBUS_EN);

	c4_isp_base_write(isp, ISP_LUT3D_RAM_ADDR,
			  ISP_LUT3D_RAM_ADDR_ADDR(0) |
			  ISP_LUT3D_RAM_ADDR_PRERD_DIS);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_LUT3D_RAM_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (unsigned int i = 0; i < ARRAY_SIZE(lut3d->lut); i++) {
		c4_isp_base_write(isp, ISP_LUT3D_RAM_DATA,
				  ISP_LUT3D_RAM_DATA0(lut3d->lut[i][2]) |
				  ISP_LUT3D_RAM_DATA1(lut3d->lut[i][1]));
		c4_isp_base_write(isp, ISP_LUT3D_RAM_DATA,
				  ISP_LUT3D_RAM_DATA0(lut3d->lut[i][0]));
	}

	c4_isp_base_rdma_set_lut_sign(isp, ISP_LUT3D_RAM_DATA, C4_ISP_RDMA_LUT_END);

	c4_isp_base_update_bits(isp, ISP_LUT3D_APB2RAM_CTRL,
				ISP_LUT3D_APB2RAM_CTRL_CBUS_EN_MASK,
				ISP_LUT3D_APB2RAM_CTRL_CBUS_DIS);

	c4_isp_base_update_bits(isp, ISP_LUT3D_MOD,
				ISP_LUT3D_MOD_MODE_0_MASK,
				ISP_LUT3D_MOD_MODE_0(lut3d->mode[0]));
	c4_isp_base_update_bits(isp, ISP_LUT3D_MOD,
				ISP_LUT3D_MOD_MODE_1_MASK,
				ISP_LUT3D_MOD_MODE_1(lut3d->mode[1]));
	c4_isp_base_update_bits(isp, ISP_LUT3D_MOD,
				ISP_LUT3D_MOD_MODE_2_MASK,
				ISP_LUT3D_MOD_MODE_2(lut3d->mode[2]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_LUT3D_MASK,
					ISP_TOP_POST_CTRL_LUT3D_EN);
}

void c4_isp_febe_cfg_dpc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dpc *dpc = &block->dpc;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_DPC0_MASK,
					ISP_TOP_FEO_CTRL_DPC0_DIS);
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_DPC1_MASK,
					ISP_TOP_FEO_CTRL_DPC1_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_DPC_CTRL,
			  ISP_DPC_CTRL_FC_EN(dpc->fc_en) |
			  ISP_DPC_CTRL_PR_EN(dpc->pr_en) |
			  ISP_DPC_CTRL_EHN_EN(dpc->ehn_en) |
			  ISP_DPC_CTRL_SEC_EN(dpc->sec_en) |
			  ISP_DPC_CTRL_DESHRP_COR_EN(dpc->deshrp_cor_en) |
			  ISP_DPC_CTRL_BAD_COR_EN(dpc->bad_cor_en) |
			  ISP_DPC_CTRL_NR_EN(dpc->nr_en) |
			  ISP_DPC_CTRL_STC_EN(dpc->stc_en) |
			  ISP_DPC_CTRL_DYN_EN(dpc->dyn_en));

	c4_isp_base_write(isp, ISP_DPC_PR_SEL,
			  ISP_DPC_PR_SEL_PHSSEL(0, dpc->pr_phssel[0]) |
			  ISP_DPC_PR_SEL_PHSSEL(1, dpc->pr_phssel[1]) |
			  ISP_DPC_PR_SEL_PHSSEL(2, dpc->pr_phssel[2]) |
			  ISP_DPC_PR_SEL_PHSSEL(3, dpc->pr_phssel[3]) |
			  ISP_DPC_PR_SEL_PHSSEL(4, dpc->pr_phssel[4]) |
			  ISP_DPC_PR_SEL_PHSSEL(5, dpc->pr_phssel[5]) |
			  ISP_DPC_PR_SEL_PHSSEL(6, dpc->pr_phssel[6]) |
			  ISP_DPC_PR_SEL_PHSSEL(7, dpc->pr_phssel[7]) |
			  ISP_DPC_PR_SEL_PHSSEL(8, dpc->pr_phssel[8]) |
			  ISP_DPC_PR_SEL_PHSSEL(9, dpc->pr_phssel[9]) |
			  ISP_DPC_PR_SEL_PHSSEL(10, dpc->pr_phssel[10]) |
			  ISP_DPC_PR_SEL_PHSSEL(11, dpc->pr_phssel[11]) |
			  ISP_DPC_PR_SEL_PHSSEL(12, dpc->pr_phssel[12]) |
			  ISP_DPC_PR_SEL_PHSSEL(13, dpc->pr_phssel[13]) |
			  ISP_DPC_PR_SEL_PHSSEL(14, dpc->pr_phssel[14]) |
			  ISP_DPC_PR_SEL_PHSSEL(15, dpc->pr_phssel[15]));

	c4_isp_base_write(isp, ISP_DPC_PR_BLKSEL,
			  ISP_DPC_PR_BLKSEL_BLKSEL(0, dpc->pr_blksel[0]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(1, dpc->pr_blksel[1]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(2, dpc->pr_blksel[2]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(3, dpc->pr_blksel[3]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(4, dpc->pr_blksel[4]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(5, dpc->pr_blksel[5]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(6, dpc->pr_blksel[6]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(7, dpc->pr_blksel[7]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(8, dpc->pr_blksel[8]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(9, dpc->pr_blksel[9]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(10, dpc->pr_blksel[10]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(11, dpc->pr_blksel[11]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(12, dpc->pr_blksel[12]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(13, dpc->pr_blksel[13]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(14, dpc->pr_blksel[14]) |
			  ISP_DPC_PR_BLKSEL_BLKSEL(15, dpc->pr_blksel[15]));

	c4_isp_base_write(isp, ISP_DPC_FC_CTL,
			  ISP_DPC_FC_CTL_FC_RNG(dpc->fc_rng) |
			  ISP_DPC_FC_CTL_FC_RNG_SLP(dpc->fc_rng_slp));

	c4_isp_base_write(isp, ISP_DPC_BRBAD_CTL,
			  ISP_DPC_BRBAD_CTL_DIF_OFS(dpc->btbad_dif_ofs) |
			  ISP_DPC_BRBAD_CTL_DIF_TH(dpc->btbad_dif_th) |
			  ISP_DPC_BRBAD_CTL_RAT_TH(dpc->btbad_rat_th));
	c4_isp_base_write(isp, ISP_DPC_BRBAD_DTL,
			  ISP_DPC_BRBAD_DTL_DTL_TH(dpc->btbad_dtl_th) |
			  ISP_DPC_BRBAD_DTL_DTL_OFS(dpc->btbad_dtl_ofs));

	c4_isp_base_write(isp, ISP_DPC_DKBAD_CTL,
			  ISP_DPC_DKBAD_CTL_DIF_OFS(dpc->dkbad_dif_ofs) |
			  ISP_DPC_DKBAD_CTL_DIF_TH(dpc->dkbad_dif_th) |
			  ISP_DPC_DKBAD_CTL_RAT_TH(dpc->dkbad_rat_th));
	c4_isp_base_write(isp, ISP_DPC_DKBAD_DTL,
			  ISP_DPC_DKBAD_DTL_DTL_TH(dpc->dkbad_dtl_th) |
			  ISP_DPC_DKBAD_DTL_DTL_OFS(dpc->dkbad_dtl_ofs));

	c4_isp_base_write(isp, ISP_DPC_DESHARPBT_CTL,
			  ISP_DPC_DESHARPBT_CTL_DIF_OFS(dpc->deshrpbt_dif_ofs) |
			  ISP_DPC_DESHARPBT_CTL_DIF_TH(dpc->deshrpbt_dif_th) |
			  ISP_DPC_DESHARPBT_CTL_RAT_TH(dpc->deshrpbt_rat_th));
	c4_isp_base_write(isp, ISP_DPC_DESHARPDK_CTL,
			  ISP_DPC_DESHARPDK_CTL_DIF_OFS(dpc->deshrpdk_dif_ofs) |
			  ISP_DPC_DESHARPDK_CTL_DIF_TH(dpc->deshrpdk_dif_th) |
			  ISP_DPC_DESHARPDK_CTL_RAT_TH(dpc->deshrpdk_rat_th));

	c4_isp_base_write(isp, ISP_DPC_STRENGTH_CTL,
			  ISP_DPC_STRENGTH_CTL_BAD_STR(dpc->bad_str) |
			  ISP_DPC_STRENGTH_CTL_DESHRP_STR(dpc->deshrp_str));

	c4_isp_base_update_bits(isp, ISP_DPC_FLAT_CTL_0,
				ISP_DPC_FLAT_CTL_0_NR_FLAT_STR_0_MASK,
				ISP_DPC_FLAT_CTL_0_NR_FLAT_STR_0(dpc->nr_flat_str[0]));
	c4_isp_base_update_bits(isp, ISP_DPC_FLAT_CTL_1,
				ISP_DPC_FLAT_CTL_1_NR_FLAT_STR_1_MASK,
				ISP_DPC_FLAT_CTL_1_NR_FLAT_STR_1(dpc->nr_flat_str[1]));

	c4_isp_base_update_bits(isp, ISP_DPC_DETAIL_CTL_0,
				ISP_DPC_DETAIL_CTL_0_NR_DTAL_STR_0_MASK,
				ISP_DPC_DETAIL_CTL_0_NR_DTAL_STR_0(dpc->nr_dtal_str[0]));
	c4_isp_base_update_bits(isp, ISP_DPC_DETAIL_CTL_1,
				ISP_DPC_DETAIL_CTL_1_NR_DTAL_STR_1_MASK,
				ISP_DPC_DETAIL_CTL_1_NR_DTAL_STR_1(dpc->nr_dtal_str[1]));

	c4_isp_base_write(isp, ISP_DPC_SPC_LUT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, ISP_DPC_SPC_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (unsigned int i = 0; i < ARRAY_SIZE(dpc->lut); i++)
		c4_isp_base_write(isp, ISP_DPC_SPC_LUT_DATA,
				  ISP_DPC_SPC_LUT_DATA0(dpc->lut[i]));

	c4_isp_base_rdma_set_lut_sign(isp, ISP_DPC_SPC_LUT_DATA, C4_ISP_RDMA_LUT_END);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_DPC0_MASK,
					ISP_TOP_FEO_CTRL_DPC0_EN);
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_DPC1_MASK,
					ISP_TOP_FEO_CTRL_DPC1_EN);
	}
}

void c4_isp_febe_cfg_yuvtnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_yuvtnr *yuvtnr = &block->yuvtnr;

	// do not enable or disable yuvtnr in params
	if (!isp->core.cfg_info.yuvtnr_en)
		return;

	c4_isp_base_write(isp, YUVTNR_IIR_ALP_DS,
			  YUVTNR_IIR_ALP_DS_PRE_C_FRM_OPTION(yuvtnr->pre_c_frm_option) |
			  YUVTNR_IIR_ALP_DS_PRE_Y_FRM_OPTION(yuvtnr->pre_y_frm_option) |
			  YUVTNR_IIR_ALP_DS_PRE_PYRMD_OPTION_YUVCNR_OUT);

	c4_isp_base_write(isp, YUVTNR_FINE_DIFF_TH,
			  YUVTNR_FINE_DIFF_TH_0(yuvtnr->ssad_fine_diff_th[0]) |
			  YUVTNR_FINE_DIFF_TH_1(yuvtnr->ssad_fine_diff_th[1]) |
			  YUVTNR_FINE_DIFF_TH_2(yuvtnr->ssad_fine_diff_th[2]) |
			  YUVTNR_FINE_DIFF_TH_3(yuvtnr->ssad_fine_diff_th[3]));
	c4_isp_base_write(isp, YUVTNR_EDGE_GRAD_DIFF_TH,
			  YUVTNR_EDGE_GRAD_DIFF_TH_0(yuvtnr->max_grad_diff_th[0]) |
			  YUVTNR_EDGE_GRAD_DIFF_TH_1(yuvtnr->max_grad_diff_th[1]) |
			  YUVTNR_EDGE_GRAD_DIFF_TH_2(yuvtnr->max_grad_diff_th[2]) |
			  YUVTNR_EDGE_GRAD_DIFF_TH_3(yuvtnr->max_grad_diff_th[3]));

	c4_isp_base_write(isp, YUVTNR_EDGE_VAR_DIFF_TH,
			  YUVTNR_EDGE_VAR_DIFF_TH_0(yuvtnr->mn_var_diff_th[0]) |
			  YUVTNR_EDGE_VAR_DIFF_TH_1(yuvtnr->mn_var_diff_th[1]) |
			  YUVTNR_EDGE_VAR_DIFF_TH_2(yuvtnr->mn_var_diff_th[2]) |
			  YUVTNR_EDGE_VAR_DIFF_TH_3(yuvtnr->mn_var_diff_th[3]));
	c4_isp_base_write(isp, YUVTNR_EDGE_VAR_DIFF_ORG_TH,
			  YUVTNR_EDGE_VAR_DIFF_ORG_TH_0(yuvtnr->pro_var_diff_th[0]) |
			  YUVTNR_EDGE_VAR_DIFF_ORG_TH_1(yuvtnr->pro_var_diff_th[1]) |
			  YUVTNR_EDGE_VAR_DIFF_ORG_TH_2(yuvtnr->pro_var_diff_th[2]) |
			  YUVTNR_EDGE_VAR_DIFF_ORG_TH_3(yuvtnr->pro_var_diff_th[3]));
	c4_isp_base_write(isp, YUVTNR_EDGE_HP_DIFF_TH,
			  YUVTNR_EDGE_HP_DIFF_TH_0(yuvtnr->mn_fine_diff_th[0]) |
			  YUVTNR_EDGE_HP_DIFF_TH_1(yuvtnr->mn_fine_diff_th[1]) |
			  YUVTNR_EDGE_HP_DIFF_TH_2(yuvtnr->mn_fine_diff_th[2]) |
			  YUVTNR_EDGE_HP_DIFF_TH_3(yuvtnr->mn_fine_diff_th[3]));

	c4_isp_base_update_bits(isp, YUVTNR_COASE_UV_ALPHA_GAIN,
				YUVTNR_COASE_UV_ALPHA_GAIN_DS_FS_MODE_MASK,
				YUVTNR_COASE_UV_ALPHA_GAIN_DS_FS_MODE(yuvtnr->alpha_ds_pro_mode));

	c4_isp_base_write(isp, YUVTNR_Y_DIFF_GAIN,
			  YUVTNR_Y_DIFF_GAIN_SD_USE_Y_ONLY(yuvtnr->sd_use_y_only) |
			  YUVTNR_Y_DIFF_GAIN_C_DIFF_GAIN(yuvtnr->c_diff_gain) |
			  YUVTNR_Y_DIFF_GAIN_Y_DIFF_GAIN(yuvtnr->y_diff_gain));

	c4_isp_base_write(isp, YUVTNR_MN_LUT_SAD_THD_LP,
			  YUVTNR_MN_LUT_SAD_THD_LP_0(yuvtnr->mn_sad_thn_coarse[0]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_1(yuvtnr->mn_sad_thn_coarse[1]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_2(yuvtnr->mn_sad_thn_coarse[2]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_3(yuvtnr->mn_sad_thn_coarse[3]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_4(yuvtnr->mn_sad_thn_coarse[4]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_5(yuvtnr->mn_sad_thn_coarse[5]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_6(yuvtnr->mn_sad_thn_coarse[6]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_7(yuvtnr->mn_sad_thn_coarse[7]) |
			  YUVTNR_MN_LUT_SAD_THD_LP_8(yuvtnr->mn_sad_thn_coarse[8]));
	c4_isp_base_write(isp, YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_0,
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_0_LP0(yuvtnr->mn_sad2alpha_coarse[0]) |
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_0_LP1(yuvtnr->mn_sad2alpha_coarse[1]) |
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_0_LP2(yuvtnr->mn_sad2alpha_coarse[2]) |
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_0_LP3(yuvtnr->mn_sad2alpha_coarse[3]));
	c4_isp_base_write(isp, YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_1,
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_1_LP4(yuvtnr->mn_sad2alpha_coarse[4]) |
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_1_LP5(yuvtnr->mn_sad2alpha_coarse[5]) |
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_1_LP6(yuvtnr->mn_sad2alpha_coarse[6]) |
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_1_LP7(yuvtnr->mn_sad2alpha_coarse[7]));
	c4_isp_base_write(isp, YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_2,
			  YUVTNR_DS_SAD2ALPHA_LP_UNEQUAL_2_LP8(yuvtnr->mn_sad2alpha_coarse[8]));
	c4_isp_base_write(isp, YUVTNR_MN_SAD2ALPHA_HP1,
			  YUVTNR_MN_SAD2ALPHA_HP1_HP0(yuvtnr->mn_sad2alpha_fine[0]) |
			  YUVTNR_MN_SAD2ALPHA_HP1_HP1(yuvtnr->mn_sad2alpha_fine[1]) |
			  YUVTNR_MN_SAD2ALPHA_HP1_HP2(yuvtnr->mn_sad2alpha_fine[2]) |
			  YUVTNR_MN_SAD2ALPHA_HP1_HP3(yuvtnr->mn_sad2alpha_fine[3]));
	c4_isp_base_write(isp, YUVTNR_MN_SAD2ALPHA_HP2,
			  YUVTNR_MN_SAD2ALPHA_HP2_HP4(yuvtnr->mn_sad2alpha_fine[4]) |
			  YUVTNR_MN_SAD2ALPHA_HP2_HP5(yuvtnr->mn_sad2alpha_fine[5]) |
			  YUVTNR_MN_SAD2ALPHA_HP2_HP6(yuvtnr->mn_sad2alpha_fine[6]) |
			  YUVTNR_MN_SAD2ALPHA_HP2_HP7(yuvtnr->mn_sad2alpha_fine[7]));
	c4_isp_base_write(isp, YUVTNR_MN_SAD2ALPHA_HP3,
			  YUVTNR_MN_SAD2ALPHA_HP3_HP8(yuvtnr->mn_sad2alpha_fine[8]));

	c4_isp_base_write(isp, YUVTNR_SAD2ALPHA_LP_LUMA_GAIN1,
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN1_0(yuvtnr->iir_alpha_luma_gain[0]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN1_1(yuvtnr->iir_alpha_luma_gain[1]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN1_2(yuvtnr->iir_alpha_luma_gain[2]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN1_3(yuvtnr->iir_alpha_luma_gain[3]));
	c4_isp_base_write(isp, YUVTNR_SAD2ALPHA_LP_LUMA_GAIN2,
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN2_4(yuvtnr->iir_alpha_luma_gain[4]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN2_5(yuvtnr->iir_alpha_luma_gain[5]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN2_6(yuvtnr->iir_alpha_luma_gain[6]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN2_7(yuvtnr->iir_alpha_luma_gain[7]));
	c4_isp_base_write(isp, YUVTNR_SAD2ALPHA_LP_LUMA_GAIN3,
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN3_8(yuvtnr->iir_alpha_luma_gain[8]) |
			  YUVTNR_SAD2ALPHA_LP_LUMA_GAIN3_EN);

	c4_isp_base_write(isp, YUVTNR_LUT_SAD_THD_LP,
			  YUVTNR_LUT_SAD_THD_LP_0(yuvtnr->pro_sad_thn_coarse[0]) |
			  YUVTNR_LUT_SAD_THD_LP_1(yuvtnr->pro_sad_thn_coarse[1]) |
			  YUVTNR_LUT_SAD_THD_LP_2(yuvtnr->pro_sad_thn_coarse[2]) |
			  YUVTNR_LUT_SAD_THD_LP_3(yuvtnr->pro_sad_thn_coarse[3]) |
			  YUVTNR_LUT_SAD_THD_LP_4(yuvtnr->pro_sad_thn_coarse[4]) |
			  YUVTNR_LUT_SAD_THD_LP_5(yuvtnr->pro_sad_thn_coarse[5]) |
			  YUVTNR_LUT_SAD_THD_LP_6(yuvtnr->pro_sad_thn_coarse[6]) |
			  YUVTNR_LUT_SAD_THD_LP_7(yuvtnr->pro_sad_thn_coarse[7]) |
			  YUVTNR_LUT_SAD_THD_LP_8(yuvtnr->pro_sad_thn_coarse[8]));
	c4_isp_base_write(isp, YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_1,
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_1_LP0(yuvtnr->pro_sad2alpha_coarse[0]) |
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_1_LP1(yuvtnr->pro_sad2alpha_coarse[1]) |
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_1_LP2(yuvtnr->pro_sad2alpha_coarse[2]) |
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_1_LP3(yuvtnr->pro_sad2alpha_coarse[3]));
	c4_isp_base_write(isp, YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_2,
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_2_LP4(yuvtnr->pro_sad2alpha_coarse[4]) |
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_2_LP5(yuvtnr->pro_sad2alpha_coarse[5]) |
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_2_LP6(yuvtnr->pro_sad2alpha_coarse[6]) |
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_2_LP7(yuvtnr->pro_sad2alpha_coarse[7]));
	c4_isp_base_write(isp, YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_3,
			  YUVTNR_PRO_SAD2ALPHA_LP_UNEQUAL_3_LP8(yuvtnr->pro_sad2alpha_coarse[8]));

	c4_isp_base_update_bits(isp, YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN1,
				YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN1_TH0_MASK,
				YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN1_TH0(yuvtnr->iir_alpha_var_diff_th0));
	c4_isp_base_write(isp, YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN2,
			  YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN2_0(yuvtnr->iir_alpha_var_diff_gain[0]) |
			  YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN2_1(yuvtnr->iir_alpha_var_diff_gain[1]) |
			  YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN2_2(yuvtnr->iir_alpha_var_diff_gain[2]) |
			  YUVTNR_IIR_ALPHA_VAR_DIFF_GAIN2_3(yuvtnr->iir_alpha_var_diff_gain[3]));

	c4_isp_base_write(isp, YUVTNR_PRO_COR_LUT_0,
			  YUVTNR_PRO_COR_LUT_0_0(yuvtnr->pro_sad_cor_lut[0]) |
			  YUVTNR_PRO_COR_LUT_0_1(yuvtnr->pro_sad_cor_lut[1]) |
			  YUVTNR_PRO_COR_LUT_0_2(yuvtnr->pro_sad_cor_lut[2]) |
			  YUVTNR_PRO_COR_LUT_0_3(yuvtnr->pro_sad_cor_lut[3]));
	c4_isp_base_write(isp, YUVTNR_PRO_COR_LUT_1,
			  YUVTNR_PRO_COR_LUT_1_4(yuvtnr->pro_sad_cor_lut[4]) |
			  YUVTNR_PRO_COR_LUT_1_5(yuvtnr->pro_sad_cor_lut[5]) |
			  YUVTNR_PRO_COR_LUT_1_6(yuvtnr->pro_sad_cor_lut[6]) |
			  YUVTNR_PRO_COR_LUT_1_7(yuvtnr->pro_sad_cor_lut[7]));
	c4_isp_base_write(isp, YUVTNR_PRO_COR_LUT_2,
			  YUVTNR_PRO_COR_LUT_2_8(yuvtnr->pro_sad_cor_lut[8]) |
			  YUVTNR_PRO_COR_LUT_2_9(yuvtnr->pro_sad_cor_lut[9]) |
			  YUVTNR_PRO_COR_LUT_2_10(yuvtnr->pro_sad_cor_lut[10]) |
			  YUVTNR_PRO_COR_LUT_2_11(yuvtnr->pro_sad_cor_lut[11]));
	c4_isp_base_write(isp, YUVTNR_PRO_COR_LUT_3,
			  YUVTNR_PRO_COR_LUT_3_12(yuvtnr->pro_sad_cor_lut[12]) |
			  YUVTNR_PRO_COR_LUT_3_13(yuvtnr->pro_sad_cor_lut[13]) |
			  YUVTNR_PRO_COR_LUT_3_14(yuvtnr->pro_sad_cor_lut[14]) |
			  YUVTNR_PRO_COR_LUT_3_15(yuvtnr->pro_sad_cor_lut[15]));
	c4_isp_base_write(isp, YUVTNR_SAD_FACTOR1,
			  YUVTNR_SAD_FACTOR1_COR_OFST(yuvtnr->pro_sad_cor_ofst) |
			  YUVTNR_SAD_FACTOR1_COR_GAIN(yuvtnr->pro_sad_cor_gain) |
			  YUVTNR_SAD_FACTOR1_LUT_16(yuvtnr->pro_sad_cor_lut[16]));

	c4_isp_base_write(isp, YUVTNR_MN_FINE_COR_LUT_0,
			  YUVTNR_MN_FINE_COR_LUT_0_0(yuvtnr->mn_fine_sad_cor_lut[0]) |
			  YUVTNR_MN_FINE_COR_LUT_0_1(yuvtnr->mn_fine_sad_cor_lut[1]) |
			  YUVTNR_MN_FINE_COR_LUT_0_2(yuvtnr->mn_fine_sad_cor_lut[2]) |
			  YUVTNR_MN_FINE_COR_LUT_0_3(yuvtnr->mn_fine_sad_cor_lut[3]));
	c4_isp_base_write(isp, YUVTNR_MN_FINE_COR_LUT_1,
			  YUVTNR_MN_FINE_COR_LUT_1_4(yuvtnr->mn_fine_sad_cor_lut[4]) |
			  YUVTNR_MN_FINE_COR_LUT_1_5(yuvtnr->mn_fine_sad_cor_lut[5]) |
			  YUVTNR_MN_FINE_COR_LUT_1_6(yuvtnr->mn_fine_sad_cor_lut[6]) |
			  YUVTNR_MN_FINE_COR_LUT_1_7(yuvtnr->mn_fine_sad_cor_lut[7]));
	c4_isp_base_write(isp, YUVTNR_MN_FINE_COR_LUT_2,
			  YUVTNR_MN_FINE_COR_LUT_2_8(yuvtnr->mn_fine_sad_cor_lut[8]) |
			  YUVTNR_MN_FINE_COR_LUT_2_9(yuvtnr->mn_fine_sad_cor_lut[9]) |
			  YUVTNR_MN_FINE_COR_LUT_2_10(yuvtnr->mn_fine_sad_cor_lut[10]) |
			  YUVTNR_MN_FINE_COR_LUT_2_11(yuvtnr->mn_fine_sad_cor_lut[11]));
	c4_isp_base_write(isp, YUVTNR_MN_FINE_COR_LUT_3,
			  YUVTNR_MN_FINE_COR_LUT_3_12(yuvtnr->mn_fine_sad_cor_lut[12]) |
			  YUVTNR_MN_FINE_COR_LUT_3_13(yuvtnr->mn_fine_sad_cor_lut[13]) |
			  YUVTNR_MN_FINE_COR_LUT_3_14(yuvtnr->mn_fine_sad_cor_lut[14]) |
			  YUVTNR_MN_FINE_COR_LUT_3_15(yuvtnr->mn_fine_sad_cor_lut[15]));
	c4_isp_base_write(isp, YUVTNR_MN_FINE_SAD_COR_LUT,
			  YUVTNR_MN_FINE_SAD_COR_LUT_OFST(yuvtnr->mn_fine_sad_cor_ofst) |
			  YUVTNR_MN_FINE_SAD_COR_LUT_GAIN(yuvtnr->mn_fine_sad_cor_gain) |
			  YUVTNR_MN_FINE_SAD_COR_LUT_16(yuvtnr->mn_fine_sad_cor_lut[16]));

	c4_isp_base_write(isp, YUVTNR_MN_COARSE_COR_LUT_0,
			  YUVTNR_MN_COARSE_COR_LUT_0_0(yuvtnr->mn_coarse_sad_cor_lut[0]) |
			  YUVTNR_MN_COARSE_COR_LUT_0_1(yuvtnr->mn_coarse_sad_cor_lut[1]) |
			  YUVTNR_MN_COARSE_COR_LUT_0_2(yuvtnr->mn_coarse_sad_cor_lut[2]) |
			  YUVTNR_MN_COARSE_COR_LUT_0_3(yuvtnr->mn_coarse_sad_cor_lut[3]));
	c4_isp_base_write(isp, YUVTNR_MN_COARSE_COR_LUT_1,
			  YUVTNR_MN_COARSE_COR_LUT_1_4(yuvtnr->mn_coarse_sad_cor_lut[4]) |
			  YUVTNR_MN_COARSE_COR_LUT_1_5(yuvtnr->mn_coarse_sad_cor_lut[5]) |
			  YUVTNR_MN_COARSE_COR_LUT_1_6(yuvtnr->mn_coarse_sad_cor_lut[6]) |
			  YUVTNR_MN_COARSE_COR_LUT_1_7(yuvtnr->mn_coarse_sad_cor_lut[7]));
	c4_isp_base_write(isp, YUVTNR_MN_COARSE_COR_LUT_2,
			  YUVTNR_MN_COARSE_COR_LUT_2_8(yuvtnr->mn_coarse_sad_cor_lut[8]) |
			  YUVTNR_MN_COARSE_COR_LUT_2_9(yuvtnr->mn_coarse_sad_cor_lut[9]) |
			  YUVTNR_MN_COARSE_COR_LUT_2_10(yuvtnr->mn_coarse_sad_cor_lut[10]) |
			  YUVTNR_MN_COARSE_COR_LUT_2_11(yuvtnr->mn_coarse_sad_cor_lut[11]));
	c4_isp_base_write(isp, YUVTNR_MN_COARSE_COR_LUT_3,
			  YUVTNR_MN_COARSE_COR_LUT_3_12(yuvtnr->mn_coarse_sad_cor_lut[12]) |
			  YUVTNR_MN_COARSE_COR_LUT_3_13(yuvtnr->mn_coarse_sad_cor_lut[13]) |
			  YUVTNR_MN_COARSE_COR_LUT_3_14(yuvtnr->mn_coarse_sad_cor_lut[14]) |
			  YUVTNR_MN_COARSE_COR_LUT_3_15(yuvtnr->mn_coarse_sad_cor_lut[15]));
	c4_isp_base_write(isp, YUVTNR_MN_COARSE_SAD_COR_LUT,
			  YUVTNR_MN_COARSE_SAD_COR_LUT_OFST(yuvtnr->mn_coarse_sad_cor_ofst) |
			  YUVTNR_MN_COARSE_SAD_COR_LUT_GAIN(yuvtnr->mn_coarse_sad_cor_gain) |
			  YUVTNR_MN_COARSE_SAD_COR_LUT_16(yuvtnr->mn_coarse_sad_cor_lut[16]));

	c4_isp_base_write(isp, YUVTNR_MN_FINE_COR_VAR_GAIN,
			  YUVTNR_MN_FINE_COR_VAR_GAIN_0(yuvtnr->mn_fine_cor_var_gain[0]) |
			  YUVTNR_MN_FINE_COR_VAR_GAIN_1(yuvtnr->mn_fine_cor_var_gain[1]) |
			  YUVTNR_MN_FINE_COR_VAR_GAIN_2(yuvtnr->mn_fine_cor_var_gain[2]) |
			  YUVTNR_MN_FINE_COR_VAR_GAIN_3(yuvtnr->mn_fine_cor_var_gain[3]));

	c4_isp_base_write(isp, YUVTNR_EDGE_GRAD_DIFF_GAIN,
			  YUVTNR_EDGE_GRAD_DIFF_GAIN_0(yuvtnr->mn_max_grad_diff_gain[0]) |
			  YUVTNR_EDGE_GRAD_DIFF_GAIN_1(yuvtnr->mn_max_grad_diff_gain[1]) |
			  YUVTNR_EDGE_GRAD_DIFF_GAIN_2(yuvtnr->mn_max_grad_diff_gain[2]) |
			  YUVTNR_EDGE_GRAD_DIFF_GAIN_3(yuvtnr->mn_max_grad_diff_gain[3]));
	c4_isp_base_write(isp, YUVTNR_EDGE_VAR_DIFF_GAIN,
			  YUVTNR_EDGE_VAR_DIFF_GAIN_0(yuvtnr->mn_var_diff_gain[0]) |
			  YUVTNR_EDGE_VAR_DIFF_GAIN_1(yuvtnr->mn_var_diff_gain[1]) |
			  YUVTNR_EDGE_VAR_DIFF_GAIN_2(yuvtnr->mn_var_diff_gain[2]) |
			  YUVTNR_EDGE_VAR_DIFF_GAIN_3(yuvtnr->mn_var_diff_gain[3]));
	c4_isp_base_write(isp, YUVTNR_EDGE_VAR_DIFF_ORG_GAIN,
			  YUVTNR_EDGE_VAR_DIFF_ORG_GAIN_0(yuvtnr->pro_var_diff_gain[0]) |
			  YUVTNR_EDGE_VAR_DIFF_ORG_GAIN_1(yuvtnr->pro_var_diff_gain[1]) |
			  YUVTNR_EDGE_VAR_DIFF_ORG_GAIN_2(yuvtnr->pro_var_diff_gain[2]) |
			  YUVTNR_EDGE_VAR_DIFF_ORG_GAIN_3(yuvtnr->pro_var_diff_gain[3]));
	c4_isp_base_write(isp, YUVTNR_EDGE_HP_DIFF_GAIN,
			  YUVTNR_EDGE_HP_DIFF_GAIN_0(yuvtnr->mn_fine_diff_gain[0]) |
			  YUVTNR_EDGE_HP_DIFF_GAIN_1(yuvtnr->mn_fine_diff_gain[1]) |
			  YUVTNR_EDGE_HP_DIFF_GAIN_2(yuvtnr->mn_fine_diff_gain[2]) |
			  YUVTNR_EDGE_HP_DIFF_GAIN_3(yuvtnr->mn_fine_diff_gain[3]));
	c4_isp_base_write(isp, YUVTNR_META_CLIP_ALPHA_LUT_0,
			  YUVTNR_META_CLIP_ALPHA_LUT_0_0(yuvtnr->meta_clip_alpha_lut[0]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_0_1(yuvtnr->meta_clip_alpha_lut[1]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_0_2(yuvtnr->meta_clip_alpha_lut[2]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_0_3(yuvtnr->meta_clip_alpha_lut[3]));
	c4_isp_base_write(isp, YUVTNR_META_CLIP_ALPHA_LUT_1,
			  YUVTNR_META_CLIP_ALPHA_LUT_1_4(yuvtnr->meta_clip_alpha_lut[4]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_1_5(yuvtnr->meta_clip_alpha_lut[5]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_1_6(yuvtnr->meta_clip_alpha_lut[6]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_1_7(yuvtnr->meta_clip_alpha_lut[7]));
	c4_isp_base_write(isp, YUVTNR_META_CLIP_ALPHA_LUT_2,
			  YUVTNR_META_CLIP_ALPHA_LUT_2_8(yuvtnr->meta_clip_alpha_lut[8]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_2_9(yuvtnr->meta_clip_alpha_lut[9]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_2_10(yuvtnr->meta_clip_alpha_lut[10]) |
			  YUVTNR_META_CLIP_ALPHA_LUT_2_11(yuvtnr->meta_clip_alpha_lut[11]));
	c4_isp_base_write(isp, YUVTNR_ALPHA2META_TH,
			  YUVTNR_ALPHA2META_TH_RST_TH(yuvtnr->alpha2meta_rst_th) |
			  YUVTNR_ALPHA2META_TH_ADD_TH(yuvtnr->alpha2meta_add_th));

	c4_isp_base_write(isp, YUVTNR_FINE_STR, yuvtnr->fine_str);
	c4_isp_base_write(isp, YUVTNR_SAD_FACTOR2,
			  YUVTNR_SAD_FACTOR2_HP_DIFF(yuvtnr->mn_fine_diff_multi_factor) |
			  YUVTNR_SAD_FACTOR2_HP_SAD(yuvtnr->mn_fine_sad_multi_factor) |
			  YUVTNR_SAD_FACTOR2_LP_SAD(yuvtnr->mn_coarse_sad_multi_factor) |
			  YUVTNR_SAD_FACTOR2_FS_SAD(yuvtnr->pro_sad_multi_factor));
	c4_isp_base_write(isp, YUVTNR_MN_SSAD_BLD_RATIO,
			  YUVTNR_MN_SSAD_BLD_RATIO_0(yuvtnr->mn_ssad_bld_ratio[0]) |
			  YUVTNR_MN_SSAD_BLD_RATIO_1(yuvtnr->mn_ssad_bld_ratio[1]) |
			  YUVTNR_MN_SSAD_BLD_RATIO_2(yuvtnr->mn_ssad_bld_ratio[2]) |
			  YUVTNR_MN_SSAD_BLD_RATIO_3(yuvtnr->mn_ssad_bld_ratio[3]));
	c4_isp_base_write(isp, YUVTNR_PRO_SSAD_BLD_RATIO,
			  YUVTNR_PRO_SSAD_BLD_RATIO_0(yuvtnr->pro_ssad_bld_ratio[0]) |
			  YUVTNR_PRO_SSAD_BLD_RATIO_1(yuvtnr->pro_ssad_bld_ratio[1]) |
			  YUVTNR_PRO_SSAD_BLD_RATIO_2(yuvtnr->pro_ssad_bld_ratio[2]) |
			  YUVTNR_PRO_SSAD_BLD_RATIO_3(yuvtnr->pro_ssad_bld_ratio[3]));

	c4_isp_base_update_bits(isp, YUVTNR_COASE_UV_ALPHA_GAIN,
				YUVTNR_COASE_UV_ALPHA_GAIN_DS_FS_BLD_RATIO_MASK,
				YUVTNR_COASE_UV_ALPHA_GAIN_DS_FS_BLD_RATIO(yuvtnr->iir_alpha_ds_pro_bld_ratio));

	c4_isp_base_write(isp, YUVTNR_VAR_MULTI_FACTOR,
			  YUVTNR_VAR_MULTI_FACTOR_0(yuvtnr->var_multi_factor[0]) |
			  YUVTNR_VAR_MULTI_FACTOR_1(yuvtnr->var_multi_factor[1]));
	c4_isp_base_write(isp, YUVTNR_EDGE_MULTI_FACTOR, yuvtnr->edge_sad_multi_factor);

	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_MAX_MASK,
				YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_MAX(yuvtnr->fine_alpha_max));
	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_LP_ALPHA_MAX_MASK,
				YUVTNR_COASE_ALPHA_MAX_LP_ALPHA_MAX(yuvtnr->coarse_alpha_max));

	c4_isp_base_update_bits(isp, YUVTNR_RAD_EN,
				YUVTNR_RAD_EN_CENTER_Y_MASK,
				YUVTNR_RAD_EN_CENTER_Y(yuvtnr->rad_center_y));
	c4_isp_base_update_bits(isp, YUVTNR_RAD_EN,
				YUVTNR_RAD_EN_CENTER_X_MASK,
				YUVTNR_RAD_EN_CENTER_X(yuvtnr->rad_center_x));

	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE,
				YUVTNR_MN_MODE_MN_MIX_EN_MASK,
				YUVTNR_MN_MODE_MN_MIX_EN_EN(yuvtnr->mn_mix_en));
	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_ALPHA_FILT_WIN_MODE_MASK,
				YUVTNR_COASE_ALPHA_MAX_ALPHA_FILT_WIN_MODE(yuvtnr->mn_alpha_filt_win_mode));
	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_LP_ALPHA_FILT_EN_MASK,
				YUVTNR_COASE_ALPHA_MAX_LP_ALPHA_FILT(yuvtnr->mn_coarse_alpha_filt_en));
	c4_isp_base_update_bits(isp, YUVTNR_COASE_ALPHA_MAX,
				YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_FILT_EN_MASK,
				yuvtnr->mn_fine_alpha_filt_en ? YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_FILT_EN:
							       YUVTNR_COASE_ALPHA_MAX_HP_ALPHA_FILT_DIS);

	// do not enable or disable yuvtnr in params cfg_info.yuvtnr_en
}

void c4_isp_febe_cfg_yuvsnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_yuvsnr *yuvsnr = &block->yuvsnr;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_YUVSNR_MASK,
					ISP_TOP_POST_CTRL_YUVSNR_DIS);
		return;
	}

	c4_isp_base_write(isp, YUVSNR_LUMA_WT_LUT_0,
			  YUVSNR_LUMA_WT_LUT_0_0(yuvsnr->luma_wt_lut[0]) |
			  YUVSNR_LUMA_WT_LUT_0_1(yuvsnr->luma_wt_lut[1]) |
			  YUVSNR_LUMA_WT_LUT_0_2(yuvsnr->luma_wt_lut[2]) |
			  YUVSNR_LUMA_WT_LUT_0_3(yuvsnr->luma_wt_lut[3]));
	c4_isp_base_write(isp, YUVSNR_LUMA_WT_LUT_1,
			  YUVSNR_LUMA_WT_LUT_1_4(yuvsnr->luma_wt_lut[4]) |
			  YUVSNR_LUMA_WT_LUT_1_5(yuvsnr->luma_wt_lut[5]) |
			  YUVSNR_LUMA_WT_LUT_1_6(yuvsnr->luma_wt_lut[6]) |
			  YUVSNR_LUMA_WT_LUT_1_7(yuvsnr->luma_wt_lut[7]));
	c4_isp_base_write(isp, YUVSNR_LUMA_WT_LUT_2,
			  YUVSNR_LUMA_WT_LUT_2_8(yuvsnr->luma_wt_lut[8]) |
			  YUVSNR_LUMA_WT_LUT_2_9(yuvsnr->luma_wt_lut[9]) |
			  YUVSNR_LUMA_WT_LUT_2_10(yuvsnr->luma_wt_lut[10]) |
			  YUVSNR_LUMA_WT_LUT_2_11(yuvsnr->luma_wt_lut[11]));
	c4_isp_base_write(isp, YUVSNR_LUMA_WT_LUT_3,
			  YUVSNR_LUMA_WT_LUT_3_12(yuvsnr->luma_wt_lut[12]) |
			  YUVSNR_LUMA_WT_LUT_3_13(yuvsnr->luma_wt_lut[13]) |
			  YUVSNR_LUMA_WT_LUT_3_14(yuvsnr->luma_wt_lut[14]) |
			  YUVSNR_LUMA_WT_LUT_3_15(yuvsnr->luma_wt_lut[15]));

	c4_isp_base_write(isp, YUVSNR_COR_NOISE_GAIN,
			  YUVSNR_COR_NOISE_GAIN_COR_NLEL_OFST(yuvsnr->cor_nlel_ofst) |
			  YUVSNR_COR_NOISE_GAIN_COR_NLEL_GAIN(yuvsnr->cor_nlel_gain) |
			  YUVSNR_COR_NOISE_GAIN_SAD_SFT_HW(1));
	c4_isp_base_write(isp, YUVSNR_COR_VAR_TH,
			  YUVSNR_COR_VAR_TH_TH2(yuvsnr->cor_var_th[2]) |
			  YUVSNR_COR_VAR_TH_TH1(yuvsnr->cor_var_th[1]) |
			  YUVSNR_COR_VAR_TH_TH0(yuvsnr->cor_var_th[0]) |
			  YUVSNR_COR_VAR_TH_FACTOR(13) |
			  YUVSNR_COR_VAR_TH_COR_RATIO(8));
	c4_isp_base_write(isp, YUVSNR_COR_VAR_GAIN,
			  YUVSNR_COR_VAR_GAIN_0(yuvsnr->cor_var_gain[0]) |
			  YUVSNR_COR_VAR_GAIN_1(yuvsnr->cor_var_gain[1]) |
			  YUVSNR_COR_VAR_GAIN_2(yuvsnr->cor_var_gain[2]));

	c4_isp_base_write(isp, YUVSNR_COR_LUMA_GAIN_1,
			  YUVSNR_COR_LUMA_GAIN_1_TH2(yuvsnr->cor_luma_th[2]) |
			  YUVSNR_COR_LUMA_GAIN_1_TH1(yuvsnr->cor_luma_th[1]) |
			  YUVSNR_COR_LUMA_GAIN_1_TH0(yuvsnr->cor_luma_th[0]));
	c4_isp_base_write(isp, YUVSNR_COR_LUMA_GAIN_2,
			  YUVSNR_COR_LUMA_GAIN_2_GAIN0(yuvsnr->cor_luma_gain[0]) |
			  YUVSNR_COR_LUMA_GAIN_2_GAIN1(yuvsnr->cor_luma_gain[1]) |
			  YUVSNR_COR_LUMA_GAIN_2_GAIN2(yuvsnr->cor_luma_gain[2]));

	c4_isp_base_write(isp, YUVSNR_NOISE_LEVEL_0,
			  YUVSNR_NOISE_LEVEL_0_LUT16_0(yuvsnr->nlel_lut16[0]) |
			  YUVSNR_NOISE_LEVEL_0_LUT16_1(yuvsnr->nlel_lut16[1]) |
			  YUVSNR_NOISE_LEVEL_0_LUT16_2(yuvsnr->nlel_lut16[2]) |
			  YUVSNR_NOISE_LEVEL_0_LUT16_3(yuvsnr->nlel_lut16[3]));
	c4_isp_base_write(isp, YUVSNR_NOISE_LEVEL_1,
			  YUVSNR_NOISE_LEVEL_1_LUT16_4(yuvsnr->nlel_lut16[4]) |
			  YUVSNR_NOISE_LEVEL_1_LUT16_5(yuvsnr->nlel_lut16[5]) |
			  YUVSNR_NOISE_LEVEL_1_LUT16_6(yuvsnr->nlel_lut16[6]) |
			  YUVSNR_NOISE_LEVEL_1_LUT16_7(yuvsnr->nlel_lut16[7]));
	c4_isp_base_write(isp, YUVSNR_NOISE_LEVEL_2,
			  YUVSNR_NOISE_LEVEL_2_LUT16_8(yuvsnr->nlel_lut16[8]) |
			  YUVSNR_NOISE_LEVEL_2_LUT16_9(yuvsnr->nlel_lut16[9]) |
			  YUVSNR_NOISE_LEVEL_2_LUT16_10(yuvsnr->nlel_lut16[10]) |
			  YUVSNR_NOISE_LEVEL_2_LUT16_11(yuvsnr->nlel_lut16[11]));
	c4_isp_base_write(isp, YUVSNR_NOISE_LEVEL_3,
			  YUVSNR_NOISE_LEVEL_3_LUT16_12(yuvsnr->nlel_lut16[12]) |
			  YUVSNR_NOISE_LEVEL_3_LUT16_13(yuvsnr->nlel_lut16[13]) |
			  YUVSNR_NOISE_LEVEL_3_LUT16_14(yuvsnr->nlel_lut16[14]) |
			  YUVSNR_NOISE_LEVEL_3_LUT16_15(yuvsnr->nlel_lut16[15]));
	c4_isp_base_write(isp, YUVSNR_WT_LUMA_1,
			  YUVSNR_WT_LUMA_1_TH2(yuvsnr->wt_luma_th[2]) |
			  YUVSNR_WT_LUMA_1_TH1(yuvsnr->wt_luma_th[1]) |
			  YUVSNR_WT_LUMA_1_TH0(yuvsnr->wt_luma_th[0]));
	c4_isp_base_write(isp, YUVSNR_WT_LUMA_2,
			  YUVSNR_WT_LUMA_2_GAIN0(yuvsnr->wt_luma_gain[0]) |
			  YUVSNR_WT_LUMA_2_GAIN1(yuvsnr->wt_luma_gain[1]) |
			  YUVSNR_WT_LUMA_2_GAIN2(yuvsnr->wt_luma_gain[2]));
	c4_isp_base_write(isp, YUVSNR_WT_VAR_TH,
			  YUVSNR_WT_VAR_TH_2(yuvsnr->wt_var_th[2]) |
			  YUVSNR_WT_VAR_TH_1(yuvsnr->wt_var_th[1]) |
			  YUVSNR_WT_VAR_TH_0(yuvsnr->wt_var_th[0]));
	c4_isp_base_write(isp, YUVSNR_WT_VAR_GAIN,
			  YUVSNR_WT_VAR_GAIN_0(yuvsnr->wt_var_gain[0]) |
			  YUVSNR_WT_VAR_GAIN_1(yuvsnr->wt_var_gain[1]) |
			  YUVSNR_WT_VAR_GAIN_2(yuvsnr->wt_var_gain[2]));
	c4_isp_base_write(isp, YUVSNR_PDPC_THRD,
			  YUVSNR_PDPC_THRD_0(yuvsnr->pdpc_thrd[0]) |
			  YUVSNR_PDPC_THRD_1(yuvsnr->pdpc_thrd[1]) |
			  YUVSNR_PDPC_THRD_2(yuvsnr->pdpc_thrd[2]) |
			  YUVSNR_PDPC_THRD_3(yuvsnr->pdpc_thrd[3]));
	c4_isp_base_write(isp, YUVSNR_PDPC_IC_MIMX,
			  YUVSNR_PDPC_IC_MIMX_THRD_4(yuvsnr->pdpc_thrd[4]) |
			  YUVSNR_PDPC_IC_MIMX_HOTI_THR(1023) |
			  YUVSNR_PDPC_IC_MIMX_MIMX_MODE(yuvsnr->pdpc_ic_mimx_mode));

	c4_isp_base_update_bits(isp, YUVSNR_PDPC_OC_RATIO,
				YUVSNR_PDPC_OC_RATIO_LPF_ALP_MASK,
				YUVSNR_PDPC_OC_RATIO_LPF_ALP(yuvsnr->pdpc_lpf_alp));

	c4_isp_base_write(isp, YUVSNR_WT_META2ALPHA_0,
			  YUVSNR_WT_META2ALPHA_0_0(yuvsnr->wt_meta2alpha[0]) |
			  YUVSNR_WT_META2ALPHA_0_1(yuvsnr->wt_meta2alpha[1]) |
			  YUVSNR_WT_META2ALPHA_0_2(yuvsnr->wt_meta2alpha[2]) |
			  YUVSNR_WT_META2ALPHA_0_3(yuvsnr->wt_meta2alpha[3]));
	c4_isp_base_write(isp, YUVSNR_WT_META2ALPHA_1,
			  YUVSNR_WT_META2ALPHA_1_4(yuvsnr->wt_meta2alpha[4]) |
			  YUVSNR_WT_META2ALPHA_1_5(yuvsnr->wt_meta2alpha[5]) |
			  YUVSNR_WT_META2ALPHA_1_6(yuvsnr->wt_meta2alpha[6]) |
			  YUVSNR_WT_META2ALPHA_1_7(yuvsnr->wt_meta2alpha[7]));
	c4_isp_base_write(isp, YUVSNR_WT_META2ALPHA_2,
			  YUVSNR_WT_META2ALPHA_2_8(yuvsnr->wt_meta2alpha[8]) |
			  YUVSNR_WT_META2ALPHA_2_9(yuvsnr->wt_meta2alpha[9]) |
			  YUVSNR_WT_META2ALPHA_2_10(yuvsnr->wt_meta2alpha[10]) |
			  YUVSNR_WT_META2ALPHA_2_11(yuvsnr->wt_meta2alpha[11]));
	c4_isp_base_write(isp, YUVSNR_WT_META2ALPHA_3,
			  YUVSNR_WT_META2ALPHA_3_12(yuvsnr->wt_meta2alpha[12]) |
			  YUVSNR_WT_META2ALPHA_3_13(yuvsnr->wt_meta2alpha[13]) |
			  YUVSNR_WT_META2ALPHA_3_14(yuvsnr->wt_meta2alpha[14]) |
			  YUVSNR_WT_META2ALPHA_3_15(yuvsnr->wt_meta2alpha[15]));

	c4_isp_base_write(isp, YUVSNR_COR_META2ALPHA_0,
			  YUVSNR_COR_META2ALPHA_0_0(yuvsnr->cor_meta2alpha[0]) |
			  YUVSNR_COR_META2ALPHA_0_1(yuvsnr->cor_meta2alpha[1]) |
			  YUVSNR_COR_META2ALPHA_0_2(yuvsnr->cor_meta2alpha[2]) |
			  YUVSNR_COR_META2ALPHA_0_3(yuvsnr->cor_meta2alpha[3]));
	c4_isp_base_write(isp, YUVSNR_COR_META2ALPHA_1,
			  YUVSNR_COR_META2ALPHA_1_4(yuvsnr->cor_meta2alpha[4]) |
			  YUVSNR_COR_META2ALPHA_1_5(yuvsnr->cor_meta2alpha[5]) |
			  YUVSNR_COR_META2ALPHA_1_6(yuvsnr->cor_meta2alpha[6]) |
			  YUVSNR_COR_META2ALPHA_1_7(yuvsnr->cor_meta2alpha[7]));
	c4_isp_base_write(isp, YUVSNR_COR_META2ALPHA_2,
			  YUVSNR_COR_META2ALPHA_2_8(yuvsnr->cor_meta2alpha[8]) |
			  YUVSNR_COR_META2ALPHA_2_9(yuvsnr->cor_meta2alpha[9]) |
			  YUVSNR_COR_META2ALPHA_2_10(yuvsnr->cor_meta2alpha[10]) |
			  YUVSNR_COR_META2ALPHA_2_11(yuvsnr->cor_meta2alpha[11]));
	c4_isp_base_write(isp, YUVSNR_COR_META2ALPHA_3,
			  YUVSNR_COR_META2ALPHA_3_12(yuvsnr->cor_meta2alpha[12]) |
			  YUVSNR_COR_META2ALPHA_3_13(yuvsnr->cor_meta2alpha[13]) |
			  YUVSNR_COR_META2ALPHA_3_14(yuvsnr->cor_meta2alpha[14]) |
			  YUVSNR_COR_META2ALPHA_3_15(yuvsnr->cor_meta2alpha[15]));
	c4_isp_base_write(isp, YUVCNR_SAD_TH_1,
			  YUVCNR_SAD_TH_1_TH2(yuvsnr->c_sad_sigma_th[2]) |
			  YUVCNR_SAD_TH_1_TH3(yuvsnr->c_sad_sigma_th[3]));
	c4_isp_base_write(isp, YUVCNR_SAD_TH_0,
			  YUVCNR_SAD_TH_0_TH0(yuvsnr->c_sad_sigma_th[0]) |
			  YUVCNR_SAD_TH_0_TH1(yuvsnr->c_sad_sigma_th[1]));
	c4_isp_base_write(isp, YUVCNR_SAD_SIGMA,
			  YUVCNR_SAD_SIGMA_VALUE_0(yuvsnr->c_sad_sigma_value[0]) |
			  YUVCNR_SAD_SIGMA_VALUE_1(yuvsnr->c_sad_sigma_value[1]) |
			  YUVCNR_SAD_SIGMA_VALUE_2(yuvsnr->c_sad_sigma_value[2]));
	c4_isp_base_write(isp, YUVCNR_COLOR_TH,
			  YUVCNR_COLOR_TH_TH0(yuvsnr->c_color_wt_mdif_th[0]) |
			  YUVCNR_COLOR_TH_TH1(yuvsnr->c_color_wt_mdif_th[1]));

	c4_isp_base_write(isp, YUVCNR_SAD_TH_META_GAIN_0,
			  YUVCNR_SAD_TH_META_GAIN_0_0(yuvsnr->c_sad_th_meta2alpha[0]) |
			  YUVCNR_SAD_TH_META_GAIN_0_1(yuvsnr->c_sad_th_meta2alpha[1]) |
			  YUVCNR_SAD_TH_META_GAIN_0_2(yuvsnr->c_sad_th_meta2alpha[2]) |
			  YUVCNR_SAD_TH_META_GAIN_0_3(yuvsnr->c_sad_th_meta2alpha[3]));
	c4_isp_base_write(isp, YUVCNR_SAD_TH_META_GAIN_1,
			  YUVCNR_SAD_TH_META_GAIN_1_4(yuvsnr->c_sad_th_meta2alpha[4]) |
			  YUVCNR_SAD_TH_META_GAIN_1_5(yuvsnr->c_sad_th_meta2alpha[5]) |
			  YUVCNR_SAD_TH_META_GAIN_1_6(yuvsnr->c_sad_th_meta2alpha[6]) |
			  YUVCNR_SAD_TH_META_GAIN_1_7(yuvsnr->c_sad_th_meta2alpha[7]));
	c4_isp_base_write(isp, YUVCNR_SAD_TH_META_GAIN_2,
			  YUVCNR_SAD_TH_META_GAIN_2_8(yuvsnr->c_sad_th_meta2alpha[8]) |
			  YUVCNR_SAD_TH_META_GAIN_2_9(yuvsnr->c_sad_th_meta2alpha[9]) |
			  YUVCNR_SAD_TH_META_GAIN_2_10(yuvsnr->c_sad_th_meta2alpha[10]) |
			  YUVCNR_SAD_TH_META_GAIN_2_11(yuvsnr->c_sad_th_meta2alpha[11]));
	c4_isp_base_write(isp, YUVCNR_SAD_TH_META_GAIN_3,
			  YUVCNR_SAD_TH_META_GAIN_3_12(yuvsnr->c_sad_th_meta2alpha[12]) |
			  YUVCNR_SAD_TH_META_GAIN_3_13(yuvsnr->c_sad_th_meta2alpha[13]) |
			  YUVCNR_SAD_TH_META_GAIN_3_14(yuvsnr->c_sad_th_meta2alpha[14]) |
			  YUVCNR_SAD_TH_META_GAIN_3_15(yuvsnr->c_sad_th_meta2alpha[15]));

	c4_isp_base_write(isp, YUVCNR_DIST_WT_0,
			  YUVCNR_DIST_WT_0_0(yuvsnr->c_dis_wt_lut[0]) |
			  YUVCNR_DIST_WT_0_1(yuvsnr->c_dis_wt_lut[1]) |
			  YUVCNR_DIST_WT_0_2(yuvsnr->c_dis_wt_lut[2]) |
			  YUVCNR_DIST_WT_0_3(yuvsnr->c_dis_wt_lut[3]) |
			  YUVCNR_DIST_WT_1_0(yuvsnr->c_dis_wt_lut[4]) |
			  YUVCNR_DIST_WT_1_1(yuvsnr->c_dis_wt_lut[5]) |
			  YUVCNR_DIST_WT_1_2(yuvsnr->c_dis_wt_lut[6]) |
			  YUVCNR_DIST_WT_1_3(yuvsnr->c_dis_wt_lut[7]));
	c4_isp_base_write(isp, YUVCNR_DIST_WT_1,
			  YUVCNR_DIST_WT_2_0(yuvsnr->c_dis_wt_lut[8]) |
			  YUVCNR_DIST_WT_2_1(yuvsnr->c_dis_wt_lut[9]) |
			  YUVCNR_DIST_WT_2_2(yuvsnr->c_dis_wt_lut[10]) |
			  YUVCNR_DIST_WT_2_3(yuvsnr->c_dis_wt_lut[11]) |
			  YUVCNR_DIST_WT_3_0(yuvsnr->c_dis_wt_lut[12]) |
			  YUVCNR_DIST_WT_3_1(yuvsnr->c_dis_wt_lut[13]) |
			  YUVCNR_DIST_WT_3_2(yuvsnr->c_dis_wt_lut[14]) |
			  YUVCNR_DIST_WT_3_3(yuvsnr->c_dis_wt_lut[15]));

	c4_isp_base_write(isp, YUVCNR_RAD_CENTER,
			  YUVCNR_RAD_CENTER_Y(yuvsnr->rad_center_y) |
			  YUVCNR_RAD_CENTER_X(yuvsnr->rad_center_x));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_YUVSNR_MASK,
					ISP_TOP_POST_CTRL_YUVSNR_EN);
}

void c4_isp_febe_cfg_yuvcnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	//const struct c4_isp_params_yuvcnr *yuvcnr = &block->yuvcnr;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_YUVCNR_MASK,
					ISP_TOP_POST_CTRL_YUVCNR_DIS);
		return;
	}

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_YUVCNR_MASK,
					ISP_TOP_POST_CTRL_YUVCNR_EN);
}

void c4_isp_febe_cfg_cubic(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block)
{
	//const struct c4_isp_params_yuvcnr *cubic = &block->cubic;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_CUBIC_MASK,
					ISP_TOP_FED_CTRL_CUBIC_DIS);
		return;
	}

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_CUBIC_MASK,
					ISP_TOP_FED_CTRL_CUBIC_EN);
}
void c4_isp_febe_cfg_dmspp(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dmspp *dmspp = &block->dmspp;
	u32 val;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_DMS_PP_EN,
					ISP_DMS_PP_EN_PP_EN_MASK,
					ISP_DMS_PP_EN_PP_DIS);
		return;
	}

	val = dmspp->pfr_en ? ISP_PFR_CNTL0_PFR_EN : ISP_PFR_CNTL0_PFR_DIS;
	c4_isp_base_update_bits(isp, ISP_PFR_CNTL0,
				ISP_PFR_CNTL0_PFR_EN_MASK, val);

	val = dmspp->afc_en ? ISP_AFC_CNT0_AFC_EN : ISP_AFC_CNT0_AFC_DIS;
	c4_isp_base_update_bits(isp, ISP_AFC_CNT0,
				ISP_AFC_CNT0_AFC_EN_MASK, val);

	val = dmspp->pfr_cor_g_en ? ISP_PFR_CNTL0_PFR_COR_G_EN :
				    ISP_PFR_CNTL0_PFR_COR_G_DIS;
	c4_isp_base_update_bits(isp, ISP_PFR_CNTL0,
				ISP_PFR_CNTL0_PFR_COR_G_EN_MASK, val);

	c4_isp_base_write(isp, ISP_PFR_STR0,
			  ISP_PFR_STR0_COR_B_STR(dmspp->pfr_cor_b_str) |
			  ISP_PFR_STR0_COR_G_STR(dmspp->pfr_cor_g_str) |
			  ISP_PFR_STR0_COR_R_STR(dmspp->pfr_cor_r_str));
	c4_isp_base_write(isp, ISP_PFR_MAX_LUTA_TH,
			  ISP_PFR_MAX_LUTA_TH_SLOPE(dmspp->pfr_max_luma_slope) |
			  ISP_PFR_MAX_LUTA_TH_THD(dmspp->pfr_max_luma_thd));

	c4_isp_base_write(isp, ISP_PFR_DET_LDIF,
			  ISP_PFR_DET_LDIF_GRAD_SLOPE(dmspp->pfr_ldif_grad_slope) |
			  ISP_PFR_DET_LDIF_GRAD_THD(dmspp->pfr_ldif_grad_thd));

	c4_isp_base_write(isp, ISP_PFR_MAX_MAX_GRAD_TH,
			  ISP_PFR_MAX_MAX_GRAD_TH_SLOPE(dmspp->pfr_max_max_grad_slope) |
			  ISP_PFR_MAX_MAX_GRAD_TH_THD(dmspp->pfr_max_max_grad_thd));
	c4_isp_base_write(isp, ISP_PFR_MEAN_MIN_GRAD,
			  ISP_PFR_MEAN_MIN_GRAD_SLOPE(dmspp->pfr_mean_min_grad_slope) |
			  ISP_PFR_MEAN_MIN_GRAD_THD(dmspp->pfr_mean_min_grad_thd));

	c4_isp_base_write(isp, ISP_PFR_HUE_TH,
			  ISP_PFR_HUE_TH_THD_L(dmspp->pfr_hue_thd_l) |
			  ISP_PFR_HUE_TH_THD_H(dmspp->pfr_hue_thd_h));
	c4_isp_base_write(isp, ISP_PFR_HUE_SLOP,
			  ISP_PFR_HUE_SLOP_REF2_STR(dmspp->pfr_ref2_str) |
			  ISP_PFR_HUE_SLOP_REF1_STR(dmspp->pfr_ref1_str) |
			  ISP_PFR_HUE_SLOP_LITE_GAIN(dmspp->pfr_lite_gain) |
			  ISP_PFR_HUE_SLOP_PROC_MODE(dmspp->pfr_org_ext_proc_mode) |
			  ISP_PFR_HUE_SLOP_SLOPE_L(dmspp->pfr_hue_slope_l) |
			  ISP_PFR_HUE_SLOP_SLOPE_H(dmspp->pfr_hue_slope_h));
	c4_isp_base_write(isp, ISP_PFR_BLEND,
			  ISP_PFR_BLEND_DBG_MODE(dmspp->pfr_dbg_mode) |
			  ISP_PFR_BLEND_MAX_EXWT(dmspp->pfr_cor_max_exwt));

	c4_isp_base_write(isp, ISP_PFR_DET_CTR,
			  ISP_PFR_DET_MAXL_SLP(dmspp->pfr_non_maxl_slope) |
			  ISP_PFR_DET_MAXL_THD(dmspp->pfr_non_maxl_thd));
	c4_isp_base_write(isp, ISP_PFR_DET_LUMA,
			  ISP_PFR_DET_LUMA_SLP(dmspp->pfr_curl_slope) |
			  ISP_PFR_DET_LUMA_THD(dmspp->pfr_curl_thd));

	c4_isp_base_write(isp, ISP_PFR_SAT_WT_LUT_0,
			  ISP_PFR_SAT_WT_LUT_0_0(dmspp->pfr_sat_wt_lut[0]) |
			  ISP_PFR_SAT_WT_LUT_0_1(dmspp->pfr_sat_wt_lut[1]) |
			  ISP_PFR_SAT_WT_LUT_0_2(dmspp->pfr_sat_wt_lut[2]) |
			  ISP_PFR_SAT_WT_LUT_0_3(dmspp->pfr_sat_wt_lut[3]));
	c4_isp_base_write(isp, ISP_PFR_SAT_WT_LUT_1,
			  ISP_PFR_SAT_WT_LUT_1_4(dmspp->pfr_sat_wt_lut[4]) |
			  ISP_PFR_SAT_WT_LUT_1_5(dmspp->pfr_sat_wt_lut[5]) |
			  ISP_PFR_SAT_WT_LUT_1_6(dmspp->pfr_sat_wt_lut[6]) |
			  ISP_PFR_SAT_WT_LUT_1_7(dmspp->pfr_sat_wt_lut[7]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_DMS_PP_EN,
					ISP_DMS_PP_EN_PP_EN_MASK,
					ISP_DMS_PP_EN_PP_EN);
}

void c4_isp_febe_cfg_ge(struct c4_isp_device *isp,
			const union c4_isp_params_block *block)
{
	const struct c4_isp_params_ge *ge = &block->ge;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_GE0_MASK,
					ISP_TOP_FEO_CTRL_GE0_DIS);
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_GE1_MASK,
					ISP_TOP_FEO_CTRL_GE1_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_GE0_BLC,
				ISP_GE0_BLC_HV_THRD_MASK,
				ISP_GE0_BLC_HV_THRD(ge->hv_thrd[0]));
	c4_isp_base_update_bits(isp, ISP_GE1_BLC,
				ISP_GE1_BLC_HV_THRD_MASK,
				ISP_GE1_BLC_HV_THRD(ge->hv_thrd[1]));

	c4_isp_base_update_bits(isp, ISP_GE0_LPF_EDGE,
				ISP_GE0_LPF_EDGE_TH0_MASK,
				ISP_GE0_LPF_EDGE_TH0(ge->lpf_edge_th0[0]));
	c4_isp_base_update_bits(isp, ISP_GE1_LPF_EDGE,
				ISP_GE1_LPF_EDGE_TH0_MASK,
				ISP_GE1_LPF_EDGE_TH0(ge->lpf_edge_th0[1]));
	c4_isp_base_write(isp, ISP_GE0_WT,
			  ISP_GE0_WT_WTLUT_0(ge->hv_wtlut_0[0]) |
			  ISP_GE0_WT_WTLUT_1(ge->hv_wtlut_0[1]) |
			  ISP_GE0_WT_WTLUT_2(ge->hv_wtlut_0[2]) |
			  ISP_GE0_WT_WTLUT_3(ge->hv_wtlut_0[3]));
	c4_isp_base_write(isp, ISP_GE1_WT,
			  ISP_GE1_WT_WTLUT_0(ge->hv_wtlut_1[0]) |
			  ISP_GE1_WT_WTLUT_1(ge->hv_wtlut_1[1]) |
			  ISP_GE1_WT_WTLUT_2(ge->hv_wtlut_1[2]) |
			  ISP_GE1_WT_WTLUT_3(ge->hv_wtlut_1[3]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_GE0_MASK,
					ISP_TOP_FEO_CTRL_GE0_EN);
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_GE1_MASK,
					ISP_TOP_FEO_CTRL_GE1_EN);
	}
}

void c4_isp_febe_cfg_rawsnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_rawsnr *rawsnr = &block->rawsnr;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_RAWSNR_MASK,
					ISP_TOP_FED_CTRL_RAWSNR_DIS);
		return;
	}

	c4_isp_base_write(isp, RAWSNR_BLD_RATIO,
			  RAWSNR_BLD_RATIO_B_RATIO(rawsnr->bld_b_ratio) |
			  RAWSNR_BLD_RATIO_R_RATIO(rawsnr->bld_r_ratio) |
			  RAWSNR_BLD_RATIO_G_RATIO(rawsnr->bld_g_ratio));

	c4_isp_base_write(isp, RAWSNR_SAD_FACTOR1,
			  RAWSNR_SAD_FACTOR1_0(rawsnr->blk_sad_factor[0]) |
			  RAWSNR_SAD_FACTOR1_1(rawsnr->blk_sad_factor[1]) |
			  RAWSNR_SAD_FACTOR1_2(rawsnr->blk_sad_factor[2]) |
			  RAWSNR_SAD_FACTOR1_MEAN(73));
	c4_isp_base_write(isp, RAWSNR_SAD_FACTOR2,
			  RAWSNR_SAD_FACTOR2_3(rawsnr->blk_sad_factor[3]) |
			  RAWSNR_SAD_FACTOR2_4(rawsnr->blk_sad_factor[4]));
	c4_isp_base_update_bits(isp, RAWSNR_GE_SETTING1,
				RAWSNR_GE_SETTING1_FLAT_RATE_MASK,
				RAWSNR_GE_SETTING1_FLAT_RATE(rawsnr->ge_flat_rate));
	c4_isp_base_update_bits(isp, RAWSNR_ENABLE,
				RAWSNR_ENABLE_SIGMA_SHADING_GAIN_EN_MASK,
				RAWSNR_ENABLE_SIGMA_SHADING_GAIN_EN(rawsnr->sigma_shading_gain_en));

	c4_isp_base_update_bits(isp, RAWSNR_ENABLE,
				RAWSNR_ENABLE_WDR_MASK_BLD_RATIO_EN_MASK,
				RAWSNR_ENABLE_WDR_MASK_BLD_RATIO_EN(rawsnr->wdr_mask_bld_ratio_en));
	c4_isp_base_write(isp, RAWSNR_BLD_LUMA_THN0,
			  RAWSNR_BLD_LUMA_THN0_0(rawsnr->bld_luma_thn[0]));
	c4_isp_base_write(isp, BLD_LUMA_THN14,
			  BLD_LUMA_THN14_1(rawsnr->bld_luma_thn[1]) |
			  BLD_LUMA_THN14_2(rawsnr->bld_luma_thn[2]) |
			  BLD_LUMA_THN14_3(rawsnr->bld_luma_thn[3]) |
			  BLD_LUMA_THN14_4(rawsnr->bld_luma_thn[4]));
	c4_isp_base_write(isp, BLD_LUMA_THN58,
			  BLD_LUMA_THN58_5(rawsnr->bld_luma_thn[5]) |
			  BLD_LUMA_THN58_6(rawsnr->bld_luma_thn[6]) |
			  BLD_LUMA_THN58_7(rawsnr->bld_luma_thn[7]) |
			  BLD_LUMA_THN58_8(rawsnr->bld_luma_thn[8]));

	for (unsigned int i = 0; i < 5; i++) {
			c4_isp_base_write(isp, BLD_LUMA_THN0_0 + i * 4,
				  rawsnr->bld_wdr_mask_gain[i]);
	}
	for (unsigned int i = 0; i < 9; i++) {
		c4_isp_base_write(isp, RAWSNR_SIGMA_SHADING_GAIN_0 + i * 4,
				  rawsnr->sigma_shading_gain[i]);

		c4_isp_base_write(isp, RAWSNR_BLD_LUMA_GAIN2_0 + i * 4,
				  rawsnr->bld_luma_gain[i]);
	}

	c4_isp_base_write(isp, RAWSNR_SIGMA_TH_WT12,
			  RAWSNR_SIGMA_TH_WT12_TH2(rawsnr->sigma_th2) |
			  RAWSNR_SIGMA_TH_WT12_TH2_WEIGHT(rawsnr->sigma_th2_weight) |
			  RAWSNR_SIGMA_TH_WT12_TH1(rawsnr->sigma_th1) |
			  RAWSNR_SIGMA_TH_WT12_TH1_WEIGHT(rawsnr->sigma_th1_weight) |
			  RAWSNR_SIGMA_TH_WT12_CENTER_WEIGHT(rawsnr->sigma_center_weight));

	c4_isp_base_write(isp, RAWSNR_SIGMA_TH_WT23,
			  RAWSNR_SIGMA_TH_WT23_TH4(rawsnr->sigma_th4) |
			  RAWSNR_SIGMA_TH_WT23_TH4_WEIGHT(rawsnr->sigma_th4_weight) |
			  RAWSNR_SIGMA_TH_WT23_TH3(rawsnr->sigma_th3) |
			  RAWSNR_SIGMA_TH_WT23_TH3_WEIGHT(rawsnr->sigma_th3_weight));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_RAWSNR_MASK,
					ISP_TOP_FED_CTRL_RAWSNR_EN);
}

void c4_isp_febe_cfg_rawtnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_rawtnr *rawtnr = &block->rawtnr;
	unsigned int i;

	// do not enable or disable rawtnr in params

	c4_isp_base_write(isp, RAWTNR_VAR_DIFF_TH,
			  RAWTNR_VAR_DIFF_TH_TH(rawtnr->ssad_var_diff_th[0]) |
			  RAWTNR_VAR_DIFF_TH_THN_0(rawtnr->ssad_var_diff_th[1]) |
			  RAWTNR_VAR_DIFF_TH_THN_1(rawtnr->ssad_var_diff_th[2]) |
			  RAWTNR_VAR_DIFF_TH_THN_2(rawtnr->ssad_var_diff_th[3]));

	c4_isp_base_update_bits(isp, ISP_RAWTSNR_MN_1,
				ISP_RAWTSNR_MN_MODE_MASK,
				ISP_RAWTSNR_MN_MODE(rawtnr->rawtsnr_mn_mode));
	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE,
				YUVTNR_MN_MODE_MN_SD_OPTION_MASK,
				YUVTNR_MN_MODE_MN_SD_OPTION(rawtnr->yuvtnr_mn_sd_option));
	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE,
				YUVTNR_MN_MODE_MN_MODE_MASK,
				YUVTNR_MN_MODE_MN_MODE(rawtnr->yuvtnr_mn_mode));
	c4_isp_base_update_bits(isp, YUVTNR_MN_MODE,
				YUVTNR_MN_MODE_MN_MIX_EN_MASK,
				YUVTNR_MN_MODE_MN_MIX_EN_EN(rawtnr->yuvtnr_mn_mix_en));

	c4_isp_base_write(isp, ISP_RAWTSNR_MN_AWB_GAIN,
			  ISP_RAWTSNR_MN_AWB_GAIN_B_GAIN(rawtnr->mn_awb_b_gain) |
			  ISP_RAWTSNR_MN_AWB_GAIN_R_GAIN(rawtnr->mn_awb_r_gain) |
			  ISP_RAWTSNR_MN_AWB_GAIN_G_GAIN(16));

	for (i = 0; i < 16; i++)
		c4_isp_base_write(isp, ISP_RAWTNR_NP1_0 + i * 4,
				  ISP_RAWTNR_NP1_0_0(rawtnr->np_lut33[i * 2]) |
				  ISP_RAWTNR_NP1_0_1(rawtnr->np_lut33[i * 2 + 1]));

	c4_isp_base_write(isp, ISP_RAWTNR_NP2, rawtnr->np_lut33[32]);

	c4_isp_base_update_bits(isp, RAWTNR_SD_SAD_OPTION,
				RAWTNR_SD_SAD_OPTION_COR_GAIN_MASK,
				RAWTNR_SD_SAD_OPTION_COR_GAIN(rawtnr->sad_cor_gain));

	c4_isp_base_update_bits(isp, RAWTNR_HP_LP_ALPHA1,
				RAWTNR_HP_LP_ALPHA1_HP_MAX_MASK,
				RAWTNR_HP_LP_ALPHA1_HP_MAX(rawtnr->iir_alpha_fine_max));
	c4_isp_base_update_bits(isp, RAWTNR_HP_LP_ALPHA1,
				RAWTNR_HP_LP_ALPHA1_LP_MAX_MASK,
				RAWTNR_HP_LP_ALPHA1_LP_MAX(rawtnr->iir_alpha_coarse_max));

	c4_isp_base_write(isp, ISP_RAWTSNR_SNR_MIN_ALPHA,
			  ISP_RAWTSNR_SNR_MIN_ALPHA_RB(rawtnr->snr_rb_min_alpha) |
			  ISP_RAWTSNR_SNR_MIN_ALPHA_G(rawtnr->snr_g_min_alpha));

	c4_isp_base_update_bits(isp, RAWTNR_HP_LP_ALPHA2,
				RAWTNR_HP_LP_ALPHA2_HP_MN_GAIN_MASK,
				RAWTNR_HP_LP_ALPHA2_HP_MN_GAIN(rawtnr->fine_mn_gain));

	for (i = 0; i < 5; i++)
		c4_isp_base_write(isp, RAWTNR_SAD_CALCULATE_0 + i * 4,
				  RAWTNR_SAD_CALCULATE_0_MULTI_FACTOR_0(rawtnr->sad_pp_multi_factor[i]) |
				  RAWTNR_SAD_CALCULATE_0_SIGMA_MASK_GAIN_0(32) |
				  RAWTNR_SAD_CALCULATE_0_SCALE_RATIO_0(rawtnr->sad_scale_ratio[i]));

	c4_isp_base_write(isp, RAWTNR_VAR_MULTI_FACTOR1,
			  RAWTNR_VAR_MULTI_FACTOR1_0(rawtnr->var_multi_factor[0]) |
			  RAWTNR_VAR_MULTI_FACTOR1_1(rawtnr->var_multi_factor[1]) |
			  RAWTNR_VAR_MULTI_FACTOR1_2(rawtnr->var_multi_factor[2]) |
			  RAWTNR_VAR_MULTI_FACTOR1_3(rawtnr->var_multi_factor[3]));
	c4_isp_base_write(isp, RAWTNR_VAR_MULTI_FACTOR2,
			  RAWTNR_VAR_MULTI_FACTOR2_4(rawtnr->var_multi_factor[4]));

	c4_isp_base_write(isp, RAWTNR_SD_SAD_BLEND_RATIO,
			  RAWTNR_SD_SAD_BLEND_RATIO_0(rawtnr->ssad_bld_ratio[0]) |
			  RAWTNR_SD_SAD_BLEND_RATIO_1(rawtnr->ssad_bld_ratio[1]) |
			  RAWTNR_SD_SAD_BLEND_RATIO_2(rawtnr->ssad_bld_ratio[2]) |
			  RAWTNR_SD_SAD_BLEND_RATIO_3(rawtnr->ssad_bld_ratio[3]));

	for (i = 0; i < 9; i++) {
		c4_isp_base_update_bits(isp, RAWTNR_SAD2ALPHA_0 + i * 4,
					RAWTNR_SAD2ALPHA_0_SNR_ALPHA_LUT0_MASK,
					RAWTNR_SAD2ALPHA_0_SNR_ALPHA_LUT0(rawtnr->snr_alpha_lut[i]));
		c4_isp_base_update_bits(isp, RAWTNR_SAD2ALPHA_0 + i * 4,
					RAWTNR_SAD2ALPHA_0_SAD2ALPHA_LUT_HP0_MASK,
					RAWTNR_SAD2ALPHA_0_SAD2ALPHA_LUT_HP0(rawtnr->sad2alpha_lut_fine[i]));
		c4_isp_base_update_bits(isp, RAWTNR_SAD2ALPHA_0 + i * 4,
					RAWTNR_SAD2ALPHA_0_SAD2ALPHA_LUT_LP0_MASK,
					RAWTNR_SAD2ALPHA_0_SAD2ALPHA_LUT_LP0(rawtnr->sad2alpha_lut_coarse[i]));
	}

	for (i = 0; i < 4; i++) {
		c4_isp_base_write(isp, ISP_RAWSNT_MN_LUT2_0 + i * 12,
				  ISP_RAWSNT_MN_LUT2_0_LUT_0(rawtnr->rawtsnr_mn_lut[i * 4 + 0]) |
				  ISP_RAWSNT_MN_LUT2_0_LUT_1(rawtnr->rawtsnr_mn_lut[i * 4 + 1]));
		c4_isp_base_write(isp, ISP_RAWSNT_MN_LUT1_0 + i * 12,
				  ISP_RAWSNT_MN_LUT1_0_LUT_2(rawtnr->rawtsnr_mn_lut[i * 4 + 2]) |
				  ISP_RAWSNT_MN_LUT1_0_LUT_3(rawtnr->rawtsnr_mn_lut[i * 4 + 3]));
	}

	c4_isp_base_update_bits(isp, ISP_RAWTSNR_MN_OFST,
				ISP_RAWTSNR_MN_OFST_LUT_16_MASK,
				ISP_RAWTSNR_MN_OFST_LUT_16(rawtnr->rawtsnr_mn_lut[16]));

	c4_isp_base_write(isp, RAWTNR_SHADING_CENTER,
			  RAWTNR_SHADING_CENTER_Y(rawtnr->shading_center_y) |
			  RAWTNR_SHADING_CENTER_X(rawtnr->shading_center_x));

	// do not enable or disable rawtnr in params
}

void c4_isp_febe_cfg_dms(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dms *dms = &block->dms;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_DMSC_MASK,
					ISP_TOP_OBE_CTRL_DMSC_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_DMS_BOOST_REG5,
				ISP_DMS_BOOST_REG5_BOOST_SHIFT_MASK,
				ISP_DMS_BOOST_REG5_BOOST_SHIFT(dms->boost_shift));
	c4_isp_base_update_bits(isp, ISP_DMS_COMMON_PARAM1,
				ISP_DMS_COMMON_PARAM1_PIPE2B_ORG_EN_MASK,
				ISP_DMS_COMMON_PARAM1_PIPE2B_ORG_EN(dms->pipe2b_org_en));
	c4_isp_base_update_bits(isp, ISP_DMS_DRT_AMBG2,
				ISP_DMS_DRT_AMBG2_HFRQ_THD_MASK,
				ISP_DMS_DRT_AMBG2_HFRQ_THD(dms->drt_ambg_hfrq_thd));
	c4_isp_base_update_bits(isp, ISP_AFC_CNT0,
				ISP_AFC_CNT0_COLOR_ALPHA_MASK,
				ISP_AFC_CNT0_COLOR_ALPHA(dms->afc_color_alpha));

	c4_isp_base_write(isp, AFC_CDIF_RNG_LUT,
			  AFC_CDIF_RNG_LUT_0(dms->afc_cdif_rng_lut[0]) |
			  AFC_CDIF_RNG_LUT_1(dms->afc_cdif_rng_lut[1]) |
			  AFC_CDIF_RNG_LUT_2(dms->afc_cdif_rng_lut[2]));

	c4_isp_base_write(isp, ISP_DMS_BOOST_REG1,
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_2(dms->boost_via_grad_ratio[2]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_3(dms->boost_via_grad_ratio[3]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_4(dms->boost_via_grad_ratio[4]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_5(dms->boost_via_grad_ratio[5]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_6(dms->boost_via_grad_ratio[6]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_7(dms->boost_via_grad_ratio[7]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_8(dms->boost_via_grad_ratio[8]) |
			  ISP_DMS_BOOST_REG1_GRAD_RATIO_9(dms->boost_via_grad_ratio[9]));
	c4_isp_base_write(isp, ISP_DMS_BOOST_REG2,
			  ISP_DMS_BOOST_REG2_GRAD_1(dms->boost_via_grad[1]) |
			  ISP_DMS_BOOST_REG2_GRAD_2(dms->boost_via_grad[2]) |
			  ISP_DMS_BOOST_REG2_GRAD_3(dms->boost_via_grad[3]) |
			  ISP_DMS_BOOST_REG2_GRAD_RATIO_0(dms->boost_via_grad_ratio[0]) |
			  ISP_DMS_BOOST_REG2_GRAD_RATIO_1(dms->boost_via_grad_ratio[1]));
	c4_isp_base_write(isp, ISP_DMS_BOOST_REG3,
			  ISP_DMS_BOOST_REG3_GRAD_7(dms->boost_via_grad[7]) |
			  ISP_DMS_BOOST_REG3_GRAD_8(dms->boost_via_grad[8]) |
			  ISP_DMS_BOOST_REG3_GRAD_9(dms->boost_via_grad[9]) |
			  ISP_DMS_BOOST_REG3_GRAD_0(dms->boost_via_grad[0]));
	c4_isp_base_write(isp, ISP_DMS_BOOST_REG4,
			  ISP_DMS_BOOST_REG4_GRAD_10(dms->boost_via_grad[10]) |
			  ISP_DMS_BOOST_REG4_GRAD_4(dms->boost_via_grad[4]) |
			  ISP_DMS_BOOST_REG4_GRAD_5(dms->boost_via_grad[5]) |
			  ISP_DMS_BOOST_REG4_GRAD_6(dms->boost_via_grad[6]));

	c4_isp_base_update_bits(isp, ISP_DMS_COMMON_PARAM1,
				ISP_DMS_COMMON_PARAM1_RB_CERR_GAIN_MASK,
				ISP_DMS_COMMON_PARAM1_RB_CERR_GAIN(dms->rb_cerr_gain));
	c4_isp_base_update_bits(isp, ISP_DMS_DRT_AMBG2,
				ISP_DMS_DRT_AMBG2_GRAD_TH_MASK,
				ISP_DMS_DRT_AMBG2_GRAD_TH(dms->ambg_grad_th));
	c4_isp_base_update_bits(isp, ISP_DMS_DRT_AMBG3,
				ISP_DMS_DRT_AMBG3_REF_EN_0_MASK,
				ISP_DMS_DRT_AMBG3_REF_EN_0(dms->ambg_ref_en_0));
	c4_isp_base_update_bits(isp, ISP_DMS_DRT_AMBG3,
				ISP_DMS_DRT_AMBG3_REF_EN_4_MASK,
				ISP_DMS_DRT_AMBG3_REF_EN_4(dms->ambg_ref_en_4));

	for (unsigned int i = 0; i < 7; i++)
		c4_isp_base_write(isp, ISP_DRT_AMBG_GRAD_LUT_0 + i * 4,
				  ISP_DRT_AMBG_GRAD_LUT_0_0(dms->ambg_grad_lut[i][0]) |
				  ISP_DRT_AMBG_GRAD_LUT_0_1(dms->ambg_grad_lut[i][1]) |
				  ISP_DRT_AMBG_GRAD_LUT_0_2(dms->ambg_grad_lut[i][2]) |
				  ISP_DRT_AMBG_GRAD_LUT_0_3(dms->ambg_grad_lut[i][3]) |
				  ISP_DRT_AMBG_GRAD_LUT_0_4(dms->ambg_grad_lut[i][4]) |
				  ISP_DRT_AMBG_GRAD_LUT_0_5(dms->ambg_grad_lut[i][5]) |
				  ISP_DRT_AMBG_GRAD_LUT_0_6(dms->ambg_grad_lut[i][6]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_DMSC_MASK,
					ISP_TOP_OBE_CTRL_DMSC_EN);
}

void c4_isp_febe_cfg_dgain(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dgain *dgain = &block->dgain;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_DGAIN_MASK,
					ISP_TOP_FED_CTRL_DGAIN_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_FED_DG_GAIN01,
			  ISP_FED_DG_GAIN01_0(dgain->dg_gain[0]) |
			  ISP_FED_DG_GAIN01_1(dgain->dg_gain[1]));
	c4_isp_base_write(isp, ISP_FED_DG_GAIN23,
			  ISP_FED_DG_GAIN23_2(dgain->dg_gain[2]) |
			  ISP_FED_DG_GAIN23_3(dgain->dg_gain[3]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_DGAIN_MASK,
					ISP_TOP_FED_CTRL_DGAIN_EN);
}

void c4_isp_febe_cfg_idgain(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_idgain *idgain = &block->idgain;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_IDGAIN_MASK,
					ISP_TOP_OBE_CTRL_IDGAIN_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_LSWB_IDG_GAIN0,
			  ISP_LSWB_IDG_GAIN0_1(idgain->idg_gain[1]) |
			  ISP_LSWB_IDG_GAIN0_0(idgain->idg_gain[0]));
	c4_isp_base_write(isp, ISP_LSWB_IDG_GAIN1,
			  ISP_LSWB_IDG_GAIN1_3(idgain->idg_gain[3]) |
			  ISP_LSWB_IDG_GAIN1_2(idgain->idg_gain[2]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_IDGAIN_MASK,
					ISP_TOP_OBE_CTRL_IDGAIN_EN);
}

void c4_isp_febe_cfg_pk(struct c4_isp_device *isp,
			const union c4_isp_params_block *block)
{
	const struct c4_isp_params_pk *pk = &block->pk;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_PK_MASK,
					ISP_TOP_POST_CTRL_PK_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_POST_PK_FINAL_GAIN,
				ISP_POST_PK_FINAL_GAIN_FINAL_GAIN_MASK,
				ISP_POST_PK_FINAL_GAIN_FINAL_GAIN(pk->fine_final_gain));
	c4_isp_base_update_bits(isp, ISP_POST_NRY_GAU_FILTER,
				ISP_POST_NRY_GAU_FILTER_STRENGTH_MASK,
				ISP_POST_NRY_GAU_FILTER_STRENGTH(pk->nry_strength));

	c4_isp_base_write(isp, ISP_POST_PK_MOTION_FINAL_GAIN1,
			  ISP_POST_PK_MOTION_FINAL_GAIN1_LUT_3(pk->fine_motion_adp_gain_lut[3]) |
			  ISP_POST_PK_MOTION_FINAL_GAIN1_LUT_2(pk->fine_motion_adp_gain_lut[2]) |
			  ISP_POST_PK_MOTION_FINAL_GAIN1_LUT_1(pk->fine_motion_adp_gain_lut[1]) |
			  ISP_POST_PK_MOTION_FINAL_GAIN1_LUT_0(pk->fine_motion_adp_gain_lut[0]));
	c4_isp_base_write(isp, ISP_POST_PK_MOTION_FINAL_GAIN2,
			  ISP_POST_PK_MOTION_FINAL_GAIN2_LUT_7(pk->fine_motion_adp_gain_lut[7]) |
			  ISP_POST_PK_MOTION_FINAL_GAIN2_LUT_6(pk->fine_motion_adp_gain_lut[6]) |
			  ISP_POST_PK_MOTION_FINAL_GAIN2_LUT_5(pk->fine_motion_adp_gain_lut[5]) |
			  ISP_POST_PK_MOTION_FINAL_GAIN2_LUT_4(pk->fine_motion_adp_gain_lut[4]));

	c4_isp_base_write(isp, ISP_POST_PK_MOTION_NRY_STR1,
			  ISP_POST_PK_MOTION_NRY_STR1_LUT_3(pk->fine_motion_adp_nry_str_lut[3]) |
			  ISP_POST_PK_MOTION_NRY_STR1_LUT_2(pk->fine_motion_adp_nry_str_lut[2]) |
			  ISP_POST_PK_MOTION_NRY_STR1_LUT_1(pk->fine_motion_adp_nry_str_lut[1]) |
			  ISP_POST_PK_MOTION_NRY_STR1_LUT_0(pk->fine_motion_adp_nry_str_lut[0]));
	c4_isp_base_write(isp, ISP_POST_PK_MOTION_NRY_STR2,
			  ISP_POST_PK_MOTION_NRY_STR2_LUT_7(pk->fine_motion_adp_nry_str_lut[7]) |
			  ISP_POST_PK_MOTION_NRY_STR2_LUT_6(pk->fine_motion_adp_nry_str_lut[6]) |
			  ISP_POST_PK_MOTION_NRY_STR2_LUT_5(pk->fine_motion_adp_nry_str_lut[5]) |
			  ISP_POST_PK_MOTION_NRY_STR2_LUT_4(pk->fine_motion_adp_nry_str_lut[4]));

	c4_isp_base_write(isp, ISP_POST_PK_OS_UP_VIA_ALP_0,
			  ISP_POST_PK_OS_UP_VIA_ALP_0_6(pk->os_up_via_alp[6]) |
			  ISP_POST_PK_OS_UP_VIA_ALP_0_7(pk->os_up_via_alp[7]) |
			  ISP_POST_PK_OS_UP_VIA_ALP_0_8(pk->os_up_via_alp[8]));
	c4_isp_base_write(isp, ISP_POST_PK_OS_UP_VIA_ALP_1,
			  ISP_POST_PK_OS_UP_VIA_ALP_1_3(pk->os_up_via_alp[3]) |
			  ISP_POST_PK_OS_UP_VIA_ALP_1_4(pk->os_up_via_alp[4]) |
			  ISP_POST_PK_OS_UP_VIA_ALP_1_5(pk->os_up_via_alp[5]));
	c4_isp_base_write(isp, ISP_POST_PK_OS_UP_VIA_ALP_2,
			  ISP_POST_PK_OS_UP_VIA_ALP_2_0(pk->os_up_via_alp[0]) |
			  ISP_POST_PK_OS_UP_VIA_ALP_2_1(pk->os_up_via_alp[1]) |
			  ISP_POST_PK_OS_UP_VIA_ALP_2_2(pk->os_up_via_alp[2]));

	c4_isp_base_write(isp, ISP_POST_PK_OS_DW_VIA_ALP_0,
			  ISP_POST_PK_OS_DW_VIA_ALP_0_6(pk->os_dw_via_alp[6]) |
			  ISP_POST_PK_OS_DW_VIA_ALP_0_7(pk->os_dw_via_alp[7]) |
			  ISP_POST_PK_OS_DW_VIA_ALP_0_8(pk->os_dw_via_alp[8]));
	c4_isp_base_write(isp, ISP_POST_PK_OS_DW_VIA_ALP_1,
			  ISP_POST_PK_OS_DW_VIA_ALP_1_3(pk->os_dw_via_alp[3]) |
			  ISP_POST_PK_OS_DW_VIA_ALP_1_4(pk->os_dw_via_alp[4]) |
			  ISP_POST_PK_OS_DW_VIA_ALP_1_5(pk->os_dw_via_alp[5]));
	c4_isp_base_write(isp, ISP_POST_PK_OS_DW_VIA_ALP_2,
			  ISP_POST_PK_OS_DW_VIA_ALP_2_0(pk->os_dw_via_alp[0]) |
			  ISP_POST_PK_OS_DW_VIA_ALP_2_1(pk->os_dw_via_alp[1]) |
			  ISP_POST_PK_OS_DW_VIA_ALP_2_2(pk->os_dw_via_alp[2]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_1,
			  ISP_POST_PK_DRT_GAIN_1_CIR_GAIN_9(pk->cir_gain_table[9]) |
			  ISP_POST_PK_DRT_GAIN_1_CIR_GAIN_10(pk->cir_gain_table[10]) |
			  ISP_POST_PK_DRT_GAIN_1_CIR_GAIN_11(pk->cir_gain_table[11]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_2,
			  ISP_POST_PK_DRT_GAIN_2_CIR_GAIN_5(pk->cir_gain_table[5]) |
			  ISP_POST_PK_DRT_GAIN_2_CIR_GAIN_6(pk->cir_gain_table[6]) |
			  ISP_POST_PK_DRT_GAIN_2_CIR_GAIN_7(pk->cir_gain_table[7]) |
			  ISP_POST_PK_DRT_GAIN_2_CIR_GAIN_8(pk->cir_gain_table[8]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_3,
			  ISP_POST_PK_DRT_GAIN_3_CIR_GAIN_1(pk->cir_gain_table[1]) |
			  ISP_POST_PK_DRT_GAIN_3_CIR_GAIN_2(pk->cir_gain_table[2]) |
			  ISP_POST_PK_DRT_GAIN_3_CIR_GAIN_3(pk->cir_gain_table[3]) |
			  ISP_POST_PK_DRT_GAIN_3_CIR_GAIN_4(pk->cir_gain_table[4]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_4,
			  ISP_POST_PK_DRT_GAIN_4_CIR_GAIN_0(pk->cir_gain_table[0]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_5,
			  ISP_POST_PK_DRT_GAIN_5_DRT_GAIN_10(pk->drt_gain_table[10]) |
			  ISP_POST_PK_DRT_GAIN_5_DRT_GAIN_11(pk->drt_gain_table[11]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_6,
			  ISP_POST_PK_DRT_GAIN_6_DRT_GAIN_6(pk->drt_gain_table[6]) |
			  ISP_POST_PK_DRT_GAIN_6_DRT_GAIN_7(pk->drt_gain_table[7]) |
			  ISP_POST_PK_DRT_GAIN_6_DRT_GAIN_8(pk->drt_gain_table[8]) |
			  ISP_POST_PK_DRT_GAIN_6_DRT_GAIN_9(pk->drt_gain_table[9]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_7,
			  ISP_POST_PK_DRT_GAIN_7_DRT_GAIN_2(pk->drt_gain_table[2]) |
			  ISP_POST_PK_DRT_GAIN_7_DRT_GAIN_3(pk->drt_gain_table[3]) |
			  ISP_POST_PK_DRT_GAIN_7_DRT_GAIN_4(pk->drt_gain_table[4]) |
			  ISP_POST_PK_DRT_GAIN_7_DRT_GAIN_5(pk->drt_gain_table[5]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_8,
			  ISP_POST_PK_DRT_GAIN_8_DRT_GAIN_0(pk->drt_gain_table[0]) |
			  ISP_POST_PK_DRT_GAIN_8_DRT_GAIN_1(pk->drt_gain_table[1]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_1,
			  ISP_POST_PK_DRT_GAIN_WHITE_1_CIR_GAIN_9(pk->cir_gain_table_w[9]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_1_CIR_GAIN_10(pk->cir_gain_table_w[10]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_1_CIR_GAIN_11(pk->cir_gain_table_w[11]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_2,
			  ISP_POST_PK_DRT_GAIN_WHITE_2_CIR_GAIN_5(pk->cir_gain_table_w[5]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_2_CIR_GAIN_6(pk->cir_gain_table_w[6]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_2_CIR_GAIN_7(pk->cir_gain_table_w[7]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_2_CIR_GAIN_8(pk->cir_gain_table_w[8]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_3,
			  ISP_POST_PK_DRT_GAIN_WHITE_3_CIR_GAIN_1(pk->cir_gain_table_w[1]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_3_CIR_GAIN_2(pk->cir_gain_table_w[2]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_3_CIR_GAIN_3(pk->cir_gain_table_w[3]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_3_CIR_GAIN_4(pk->cir_gain_table_w[4]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_4,
			  ISP_POST_PK_DRT_GAIN_WHITE_4_CIR_GAIN_0(pk->cir_gain_table_w[0]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_5,
			  ISP_POST_PK_DRT_GAIN_WHITE_5_DRT_GAIN_10(pk->drt_gain_table_w[10]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_5_DRT_GAIN_11(pk->drt_gain_table_w[11]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_6,
			  ISP_POST_PK_DRT_GAIN_WHITE_6_DRT_GAIN_6(pk->drt_gain_table_w[6]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_6_DRT_GAIN_7(pk->drt_gain_table_w[7]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_6_DRT_GAIN_8(pk->drt_gain_table_w[8]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_6_DRT_GAIN_9(pk->drt_gain_table_w[9]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_7,
			  ISP_POST_PK_DRT_GAIN_WHITE_7_DRT_GAIN_2(pk->drt_gain_table_w[2]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_7_DRT_GAIN_3(pk->drt_gain_table_w[3]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_7_DRT_GAIN_4(pk->drt_gain_table_w[4]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_7_DRT_GAIN_5(pk->drt_gain_table_w[5]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_WHITE_8,
			  ISP_POST_PK_DRT_GAIN_WHITE_8_DRT_GAIN_0(pk->drt_gain_table_w[0]) |
			  ISP_POST_PK_DRT_GAIN_WHITE_8_DRT_GAIN_1(pk->drt_gain_table_w[1]));

	c4_isp_base_write(isp, ISP_PST_PK_COLOR_CTL_0,
			  ISP_PST_PK_COLOR_CTL_0_UV_ST_0(pk->color0_uv_st[0]) |
			  ISP_PST_PK_COLOR_CTL_0_UV_ST_1(pk->color0_uv_st[1]) |
			  ISP_PST_PK_COLOR_CTL_0_COLOR_DEP(1));
	c4_isp_base_write(isp, ISP_PST_PK_COLOR_CTL_1,
			  ISP_PST_PK_COLOR_CTL_1_UV_ST_0(pk->color1_uv_st[0]) |
			  ISP_PST_PK_COLOR_CTL_1_UV_ST_1(pk->color1_uv_st[1]));

	c4_isp_base_update_bits(isp, ISP_PST_PK_PFR_PROTC_CTL,
				ISP_PST_PK_PFR_PROTC_CTL_V_ST_MASK,
				ISP_PST_PK_PFR_PROTC_CTL_V_ST(pk->pfr_v_st));
	c4_isp_base_update_bits(isp, ISP_PST_PK_PFR_PROTC_CTL,
				ISP_PST_PK_PFR_PROTC_CTL_U_ST_MASK,
				ISP_PST_PK_PFR_PROTC_CTL_U_ST(pk->pfr_u_st));

	c4_isp_base_write(isp, ISP_POST_PK_LUMA_GAIN_LUT,
			  ISP_POST_PK_LUMA_GAIN_LUT_0_0(pk->gain_vsluma_lut[0]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_1(pk->gain_vsluma_lut[1]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_2(pk->gain_vsluma_lut[2]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_3(pk->gain_vsluma_lut[3]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_4(pk->gain_vsluma_lut[4]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_5(pk->gain_vsluma_lut[5]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_6(pk->gain_vsluma_lut[6]) |
			  ISP_POST_PK_LUMA_GAIN_LUT_0_7(pk->gain_vsluma_lut[7]));
	c4_isp_base_write(isp, ISP_POST_PK_LUMA_GAIN_LUT_1,
			  ISP_POST_PK_LUMA_GAIN_LUT_1_8(pk->gain_vsluma_lut[8]));

	c4_isp_base_update_bits(isp, ISP_PST_PRE_BPC_THRD_MARGIN,
				ISP_PST_PRE_BPC_THRD_MARGIN_MARGIN_MASK,
				ISP_PST_PRE_BPC_THRD_MARGIN_MARGIN(pk->pre_bpc_margin));
	c4_isp_base_update_bits(isp, ISP_POST_NR_CST_FILTER,
				ISP_POST_NR_CST_FILTER_CST_Y1_MASK,
				ISP_POST_NR_CST_FILTER_CST_Y1(pk->nr_cst_y1));
	c4_isp_base_update_bits(isp, ISP_POST_NR_CST_FILTER,
				ISP_POST_NR_CST_FILTER_CST_Y0_MASK,
				ISP_POST_NR_CST_FILTER_CST_Y0(pk->nr_cst_y0));

	c4_isp_base_write(isp, ISP_POST_SR3_DRTLPF_ALP0_0,
			  ISP_POST_SR3_DRTLPF_ALP0_0_4(pk->drtlpf_alpha[4]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_5(pk->drtlpf_alpha[5]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_6(pk->drtlpf_alpha[6]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_7(pk->drtlpf_alpha[7]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_0(pk->drtlpf_alpha[0]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_1(pk->drtlpf_alpha[1]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_2(pk->drtlpf_alpha[2]) |
			  ISP_POST_SR3_DRTLPF_ALP0_0_3(pk->drtlpf_alpha[3]));
	c4_isp_base_write(isp, ISP_POST_SR3_DRTLPF_ALP0_1,
			  ISP_POST_SR3_DRTLPF_ALP0_1_8(pk->drtlpf_alpha[8]) |
			  ISP_POST_SR3_DRTLPF_ALP0_1_9(pk->drtlpf_alpha[9]) |
			  ISP_POST_SR3_DRTLPF_ALP0_1_10(pk->drtlpf_alpha[10]) |
			  ISP_POST_SR3_DRTLPF_ALP0_1_11(pk->drtlpf_alpha[11]));

	c4_isp_base_write(isp, ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT,
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT_4(pk->bphp_drtblend_via_gradlut[4]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT_3(pk->bphp_drtblend_via_gradlut[3]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT_2(pk->bphp_drtblend_via_gradlut[2]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT_1(pk->bphp_drtblend_via_gradlut[1]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT_0(pk->bphp_drtblend_via_gradlut[0]));
	c4_isp_base_write(isp, ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT1,
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT1_8(pk->bphp_drtblend_via_gradlut[8]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT1_7(pk->bphp_drtblend_via_gradlut[7]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT1_6(pk->bphp_drtblend_via_gradlut[6]) |
			  ISP_POST_PK_BPHP_DRTBLEND_VIA_GRAD_LUT1_5(pk->bphp_drtblend_via_gradlut[5]));

	c4_isp_base_write(isp, ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT,
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT_4(pk->bphp_cirblend_via_gradlut[4]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT_3(pk->bphp_cirblend_via_gradlut[3]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT_2(pk->bphp_cirblend_via_gradlut[2]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT_1(pk->bphp_cirblend_via_gradlut[1]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT_0(pk->bphp_cirblend_via_gradlut[0]));
	c4_isp_base_write(isp, ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT1,
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT1_8(pk->bphp_cirblend_via_gradlut[8]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT1_7(pk->bphp_cirblend_via_gradlut[7]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT1_6(pk->bphp_cirblend_via_gradlut[6]) |
			  ISP_POST_PK_BPHP_CIRBLEND_VIA_GRAD_LUT1_5(pk->bphp_cirblend_via_gradlut[5]));

	c4_isp_base_write(isp, ISP_POST_PK_OSHT_WINSIZE,
			  ISP_POST_PK_OSHT_WINSIZE_OSV(pk->osv_winsize) |
			  ISP_POST_PK_OSHT_WINSIZE_OSH(pk->osh_winsize));

	c4_isp_base_update_bits(isp, ISP_POST_PK_SML_AGL_LMT,
				ISP_POST_PK_SML_AGL_LMT_AGL_CTL_MASK,
				ISP_POST_PK_SML_AGL_LMT_AGL_CTL(pk->sml_agl_ctl));
	c4_isp_base_update_bits(isp, ISP_POST_DRT_EN_CTL,
				ISP_POST_DRT_EN_CTL_DPS_DRTLPF_EN_MASK,
				ISP_POST_DRT_EN_CTL_DPS_DRTLPF_EN(pk->dps_drtlpf_en));

	c4_isp_base_write(isp, ISP_POST_PK_DEBUG_0, pk->debug_mode);

	c4_isp_base_update_bits(isp, ISP_POST_PK_FINAL_GAIN,
				ISP_POST_PK_FINAL_GAIN_NR_ADP_EN_MASK,
				ISP_POST_PK_FINAL_GAIN_NR_ADP_EN(pk->motion_nr_adp_en));
	c4_isp_base_update_bits(isp, ISP_POST_PK_FINAL_GAIN,
				ISP_POST_PK_FINAL_GAIN_ADP_EN_MASK,
				ISP_POST_PK_FINAL_GAIN_ADP_EN(pk->motion_adp_en));

	c4_isp_base_update_bits(isp, ISP_PST_PK_COLOR_CTL_2,
				ISP_PST_PK_COLOR_CTL_2_ENABLE_1_MASK,
				ISP_PST_PK_COLOR_CTL_2_ENABLE_1(pk->color_enable[1]));
	c4_isp_base_update_bits(isp, ISP_PST_PK_COLOR_CTL_2,
				ISP_PST_PK_COLOR_CTL_2_ENABLE_0_MASK,
				ISP_PST_PK_COLOR_CTL_2_ENABLE_0(pk->color_enable[0]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_FILT_BP_LUT,
			  ISP_POST_PK_DRT_FILT_BP_LUT_HZTAP09_0(pk->bpf_hztap09[0]) |
			  ISP_POST_PK_DRT_FILT_BP_LUT_HZTAP09_1(pk->bpf_hztap09[1]) |
			  ISP_POST_PK_DRT_FILT_BP_LUT_HZTAP09_2(pk->bpf_hztap09[2]) |
			  ISP_POST_PK_DRT_FILT_BP_LUT_HZTAP09_3(pk->bpf_hztap09[3]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_FILT_BP_LUT_1,
			  ISP_POST_PK_DRT_FILT_BP_LUT_1_VDTAP05_0(pk->bpf_vdtap05[0]) |
			  ISP_POST_PK_DRT_FILT_BP_LUT_1_VDTAP05_1(pk->bpf_vdtap05[1]) |
			  ISP_POST_PK_DRT_FILT_BP_LUT_1_VDTAP05_2(pk->bpf_vdtap05[2]) |
			  ISP_POST_PK_DRT_FILT_BP_LUT_1_HZTAP09_4(pk->bpf_hztap09[4]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_FILT_HP_LUT,
			  ISP_POST_PK_DRT_FILT_HP_LUT_HZTAP09_0(pk->hpf_hztap09[0]) |
			  ISP_POST_PK_DRT_FILT_HP_LUT_HZTAP09_1(pk->hpf_hztap09[1]) |
			  ISP_POST_PK_DRT_FILT_HP_LUT_HZTAP09_2(pk->hpf_hztap09[2]) |
			  ISP_POST_PK_DRT_FILT_HP_LUT_HZTAP09_3(pk->hpf_hztap09[3]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_FILT_HP_LUT_1,
			  ISP_POST_PK_DRT_FILT_HP_LUT_1_VDTAP05_0(pk->hpf_vdtap05[0]) |
			  ISP_POST_PK_DRT_FILT_HP_LUT_1_VDTAP05_1(pk->hpf_vdtap05[1]) |
			  ISP_POST_PK_DRT_FILT_HP_LUT_1_VDTAP05_2(pk->hpf_vdtap05[2]) |
			  ISP_POST_PK_DRT_FILT_HP_LUT_1_HZTAP09_4(pk->hpf_hztap09[4]));

	c4_isp_base_write(isp, ISP_POST_PK_LUMA_OSHT_LUT,
			  ISP_POST_PK_LUMA_OSHT_LUT_0_0(pk->osht_vsluma_lut[0]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_1(pk->osht_vsluma_lut[1]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_2(pk->osht_vsluma_lut[2]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_3(pk->osht_vsluma_lut[3]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_4(pk->osht_vsluma_lut[4]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_5(pk->osht_vsluma_lut[5]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_6(pk->osht_vsluma_lut[6]) |
			  ISP_POST_PK_LUMA_OSHT_LUT_0_7(pk->osht_vsluma_lut[7]));
	c4_isp_base_write(isp, ISP_POST_PK_LUMA_OSHT_LUT_1,
			  ISP_POST_PK_LUMA_OSHT_LUT_1_8(pk->osht_vsluma_lut[8]));
	c4_isp_base_write(isp, ISP_POST_PK_WLUMA_OSHT_LUT,
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_0(pk->osht_w_vsluma_lut[0]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_1(pk->osht_w_vsluma_lut[1]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_2(pk->osht_w_vsluma_lut[2]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_3(pk->osht_w_vsluma_lut[3]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_4(pk->osht_w_vsluma_lut[4]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_5(pk->osht_w_vsluma_lut[5]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_6(pk->osht_w_vsluma_lut[6]) |
			  ISP_POST_PK_WLUMA_OSHT_LUT_0_7(pk->osht_w_vsluma_lut[7]));
	c4_isp_base_write(isp, ISP_POST_PK_WLUMA_OSHT_LUT_1,
			  ISP_POST_PK_WLUMA_OSHT_LUT_1_8(pk->osht_w_vsluma_lut[8]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_1,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_1_9(pk->drt_gain_table_via_fir[9]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_2,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_2_5(pk->drt_gain_table_via_fir[5]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_2_6(pk->drt_gain_table_via_fir[6]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_2_7(pk->drt_gain_table_via_fir[7]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_2_8(pk->drt_gain_table_via_fir[8]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_3,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_3_1(pk->drt_gain_table_via_fir[1]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_3_2(pk->drt_gain_table_via_fir[2]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_3_3(pk->drt_gain_table_via_fir[3]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_3_4(pk->drt_gain_table_via_fir[4]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_4,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_4_0(pk->drt_gain_table_via_fir[0]));

	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_6,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_6_W_6(pk->drt_gain_table_w_via_fir[6]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_6_W_7(pk->drt_gain_table_w_via_fir[7]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_6_W_8(pk->drt_gain_table_w_via_fir[8]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_6_W_9(pk->drt_gain_table_w_via_fir[9]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_7,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_7_W_2(pk->drt_gain_table_w_via_fir[2]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_7_W_3(pk->drt_gain_table_w_via_fir[3]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_7_W_4(pk->drt_gain_table_w_via_fir[4]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_7_W_5(pk->drt_gain_table_w_via_fir[5]));
	c4_isp_base_write(isp, ISP_POST_PK_DRT_GAIN_VIA_FIR_8,
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_8_GAIN_SHIFT(0) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_8_W_0(pk->drt_gain_table_w_via_fir[0]) |
			  ISP_POST_PK_DRT_GAIN_VIA_FIR_8_W_1(pk->drt_gain_table_w_via_fir[1]));

	for (i = 0; i < 3; i++) {
		c4_isp_base_write(isp, ISP_POST_PK_CIR_FILTER_BPLUT_0 + i * 4,
				  ISP_POST_PK_CIR_FILTER_BPLUT_0_0(pk->circ_bpf_2d5x7[i][0]) |
				  ISP_POST_PK_CIR_FILTER_BPLUT_0_1(pk->circ_bpf_2d5x7[i][1]) |
				  ISP_POST_PK_CIR_FILTER_BPLUT_0_2(pk->circ_bpf_2d5x7[i][2]) |
				  ISP_POST_PK_CIR_FILTER_BPLUT_0_3(pk->circ_bpf_2d5x7[i][3]));
		c4_isp_base_write(isp, ISP_POST_PK_CIR_FILT_HPLUT_0 + i * 4,
				  ISP_POST_PK_CIR_FILT_HPLUT_0_0(pk->circ_hpf_2d5x7[i][0]) |
				  ISP_POST_PK_CIR_FILT_HPLUT_0_1(pk->circ_hpf_2d5x7[i][1]) |
				  ISP_POST_PK_CIR_FILT_HPLUT_0_2(pk->circ_hpf_2d5x7[i][2]) |
				  ISP_POST_PK_CIR_FILT_HPLUT_0_3(pk->circ_hpf_2d5x7[i][3]));
	}

	c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
				ISP_CVR_RECT_EN_HLC_EN_MASK,
				ISP_CVR_RECT_EN_HLC_EN(pk->hlc_en));
	c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
				ISP_CVR_RECT_LUMA_THD_MASK,
				ISP_CVR_RECT_LUMA_THD(pk->hlc_luma_thd));
	c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
				ISP_CVR_RECT_LUMA_TRGT_MASK,
				ISP_CVR_RECT_LUMA_TRGT(pk->hlc_luma_trgt));

	for (i = 0; i < 6; i++)
		c4_isp_base_write(isp, ISP_PST_PK_COLOR0_LUT_0 + i * 4,
				  ISP_PST_PK_COLOR0_LUT_0_0(pk->color0_lut2d[i * 6 + 0]) |
				  ISP_PST_PK_COLOR0_LUT_0_1(pk->color0_lut2d[i * 6 + 1]) |
				  ISP_PST_PK_COLOR0_LUT_0_2(pk->color0_lut2d[i * 6 + 2]) |
				  ISP_PST_PK_COLOR0_LUT_0_3(pk->color0_lut2d[i * 6 + 3]) |
				  ISP_PST_PK_COLOR0_LUT_0_4(pk->color0_lut2d[i * 6 + 4]) |
				  ISP_PST_PK_COLOR0_LUT_0_5(pk->color0_lut2d[i * 6 + 5]));
	for (i = 0; i < 4; i++)
		c4_isp_base_write(isp, ISP_POST_PK_BLEND_ALP_LUT_0 + i * 4,
				  ISP_POST_PK_BLEND_ALP_LUT_0_0(pk->alp2_lut2d[i * 8 + 0]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_1(pk->alp2_lut2d[i * 8 + 1]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_2(pk->alp2_lut2d[i * 8 + 2]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_3(pk->alp2_lut2d[i * 8 + 3]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_4(pk->alp2_lut2d[i * 8 + 4]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_5(pk->alp2_lut2d[i * 8 + 5]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_6(pk->alp2_lut2d[i * 8 + 6]) |
				  ISP_POST_PK_BLEND_ALP_LUT_0_7(pk->alp2_lut2d[i * 8 + 7]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND_ALP_LUT_L,
				ISP_POST_PK_BLEND_ALP_LUT_L_32_MASK,
				ISP_POST_PK_BLEND_ALP_LUT_L_32(pk->alp2_lut2d[32]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND_ALP_LUT_L,
				ISP_POST_PK_BLEND_ALP_LUT_L_33_MASK,
				ISP_POST_PK_BLEND_ALP_LUT_L_33(pk->alp2_lut2d[33]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND_ALP_LUT_L,
				ISP_POST_PK_BLEND_ALP_LUT_L_34_MASK,
				ISP_POST_PK_BLEND_ALP_LUT_L_34(pk->alp2_lut2d[34]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND_ALP_LUT_L,
				ISP_POST_PK_BLEND_ALP_LUT_L_35_MASK,
				ISP_POST_PK_BLEND_ALP_LUT_L_35(pk->alp2_lut2d[35]));

	c4_isp_base_update_bits(isp, ISP_POST_PK_SADRATIO_LUT2D_6,
				ISP_POST_PK_SADRATIO_LUT2D_6_DRTBLD_BETA_EN_MASK,
				ISP_POST_PK_SADRATIO_LUT2D_6_DRTBLD_BETA_EN(pk->drtbld_beta_en));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND,
				ISP_POST_PK_BLEND_BETA_0_MASK,
				ISP_POST_PK_BLEND_BETA_0(pk->drtbld_beta[0]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND,
				ISP_POST_PK_BLEND_BETA_1_MASK,
				ISP_POST_PK_BLEND_BETA_1(pk->drtbld_beta[1]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND,
				ISP_POST_PK_BLEND_BETA_2_MASK,
				ISP_POST_PK_BLEND_BETA_2(pk->drtbld_beta[2]));
	c4_isp_base_update_bits(isp, ISP_POST_PK_BLEND,
				ISP_POST_PK_BLEND_BETA_3_MASK,
				ISP_POST_PK_BLEND_BETA_3(pk->drtbld_beta[3]));

	for (i = 0; i < 7; i++) {
		c4_isp_base_write(isp, ISP_POST_PK_ADA_GIAN_LUT_0 + i * 4,
				  ISP_POST_PK_ADA_GIAN_LUT_0_0(pk->alp2_averstderr_lut2d[i * 4 + 0]) |
				  ISP_POST_PK_ADA_GIAN_LUT_0_1(pk->alp2_averstderr_lut2d[i * 4 + 1]) |
				  ISP_POST_PK_ADA_GIAN_LUT_0_2(pk->alp2_averstderr_lut2d[i * 4 + 2]) |
				  ISP_POST_PK_ADA_GIAN_LUT_0_3(pk->alp2_averstderr_lut2d[i * 4 + 3]));
	}
	c4_isp_base_write(isp, ISP_POST_PK_ADA_GIAN_LUT2,
			  ISP_POST_PK_ADA_GIAN_LUT_0_0(pk->alp2_averstderr_lut2d[29]) |
			  ISP_POST_PK_ADA_GIAN_LUT_0_1(pk->alp2_averstderr_lut2d[28]));
	c4_isp_base_update_bits(isp, ISP_POST_DRT_EN_CTL,
				ISP_POST_DRT_EN_CTL_FLT_SRC_MUX_MASK,
				ISP_POST_DRT_EN_CTL_FLT_SRC_MUX(pk->flt_src_mux));
	c4_isp_base_write(isp, ISP_PST_PRE_CTRL,
			  ISP_PST_PRE_CTRL_RMV_EN(pk->pre_art_rmv_en) |
			  ISP_PST_PRE_CTRL_BPC_EN(pk->pre_bpc_en));
	c4_isp_base_write(isp, ISP_PST_PRE_STRENGTH, pk->pre_bpc_strength);

	c4_isp_base_update_bits(isp, ISP_POST_DRT_EN_CTL,
				ISP_POST_DRT_EN_CTL_MIN_IDX_REPLACE_MASK,
				ISP_POST_DRT_EN_CTL_MIN_IDX_REPLACE(pk->drtlpf_theta_min_idx_replace));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_PK_MASK,
					ISP_TOP_POST_CTRL_PK_EN);
}

void c4_isp_febe_cfg_amcm(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block)
{
	const struct c4_isp_params_amcm *amcm = &block->amcm;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_AMCM_MASK,
					ISP_TOP_OBE_CTRL_AMCM_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_CM2_LUMA_BC,
			  ISP_CM2_LUMA_BC_CONTRAST(amcm->cm2_luma_contrast) |
			  ISP_CM2_LUMA_BC_BRIGHTNESS(amcm->cm2_luma_brightness));
	c4_isp_base_write(isp, ISP_CM2_EN,
			  ISP_CM2_EN_GLOBAL_SAT(amcm->cm2_global_sat) |
			  ISP_CM2_EN_GLOBAL_HUE(amcm->cm2_global_hue));

	for (i = 0; i < 4; i++)
		c4_isp_base_write(isp, ISP_CM2_SAT_GLB_GAIN_0 + i * 4,
				  ISP_CM2_SAT_GLB_GAIN_0_0(amcm->cm2_adj_satglbgain_via_y[i * 4 + 0]) |
				  ISP_CM2_SAT_GLB_GAIN_0_1(amcm->cm2_adj_satglbgain_via_y[i * 4 + 1]) |
				  ISP_CM2_SAT_GLB_GAIN_0_2(amcm->cm2_adj_satglbgain_via_y[i * 4 + 2]) |
				  ISP_CM2_SAT_GLB_GAIN_0_3(amcm->cm2_adj_satglbgain_via_y[i * 4 + 3]));

	c4_isp_base_write(isp, ISP_CM2_SAT_GLB_GAIN_4, amcm->cm2_adj_satglbgain_via_y[16]);

	for (i = 0; i < 8; i++)
		c4_isp_base_write(isp, ISP_CM2_SAT_GLB_GAIN_VIA_SAT_0 + i * 4,
				  ISP_CM2_SAT_GLB_GAIN_VIA_SAT_0_0(amcm->cm2_adj_satglbgain_via_sat[i * 4 + 0]) |
				  ISP_CM2_SAT_GLB_GAIN_VIA_SAT_0_1(amcm->cm2_adj_satglbgain_via_sat[i * 4 + 1]) |
				  ISP_CM2_SAT_GLB_GAIN_VIA_SAT_0_2(amcm->cm2_adj_satglbgain_via_sat[i * 4 + 2]) |
				  ISP_CM2_SAT_GLB_GAIN_VIA_SAT_0_3(amcm->cm2_adj_satglbgain_via_sat[i * 4 + 3]));

	c4_isp_base_write(isp, ISP_CM2_SAT_GLB_GAIN_VIA_SAT_8, amcm->cm2_adj_satglbgain_via_sat[32]);

	for (i = 0; i < 8; i++) {
		c4_isp_base_write(isp, ISP_CM2_SAT_GLB_GAIN_VIA_HUE_0 + i * 4,
				  ISP_CM2_SAT_GLB_GAIN_VIA_HUE_0_0(amcm->cm2_adj_sat_via_h[i * 4 + 0]) |
				  ISP_CM2_SAT_GLB_GAIN_VIA_HUE_0_1(amcm->cm2_adj_sat_via_h[i * 4 + 1]) |
				  ISP_CM2_SAT_GLB_GAIN_VIA_HUE_0_2(amcm->cm2_adj_sat_via_h[i * 4 + 2]) |
				  ISP_CM2_SAT_GLB_GAIN_VIA_HUE_0_3(amcm->cm2_adj_sat_via_h[i * 4 + 3]));
		c4_isp_base_write(isp, ISP_CM2_HUE_GLB_GAIN_VIA_HUE_0 + i * 4,
				  ISP_CM2_HUE_GLB_GAIN_VIA_HUE_0_0(amcm->cm2_adj_hue_via_h[i * 4 + 0]) |
				  ISP_CM2_HUE_GLB_GAIN_VIA_HUE_0_1(amcm->cm2_adj_hue_via_h[i * 4 + 1]) |
				  ISP_CM2_HUE_GLB_GAIN_VIA_HUE_0_2(amcm->cm2_adj_hue_via_h[i * 4 + 2]) |
				  ISP_CM2_HUE_GLB_GAIN_VIA_HUE_0_3(amcm->cm2_adj_hue_via_h[i * 4 + 3]));
	}

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_AMCM_MASK,
					ISP_TOP_OBE_CTRL_AMCM_EN);
}

void c4_isp_febe_cfg_wdr(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_wdr *wdr = &block->wdr;
	unsigned int i;
	u32 val;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_EXPSTITCH_MASK,
					ISP_TOP_FEO_CTRL_EXPSTITCH_LINEAR);
		return;
	}

	val = wdr->og_en ? ISP_TOP_FEO_CTRL_OG0_EN :  ISP_TOP_FEO_CTRL_OG0_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
				ISP_TOP_FEO_CTRL_OG0_MASK, val);

	val = wdr->og_en ? ISP_TOP_FEO_CTRL_OG1_EN : ISP_TOP_FEO_CTRL_OG1_DIS;
	c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
				ISP_TOP_FEO_CTRL_OG1_MASK, val);

	c4_isp_base_write(isp, ISP_WDR_LEXPRATIO_SHORT1_LONG,
			  ISP_WDR_LEXPRATIO_SHORT1_LONG_0(wdr->lexpratio_int64));

	c4_isp_base_update_bits(isp, ISP_WDR_EXPCOMB_COMMON,
				ISP_WDR_EXPCOMB_COMMON_SLOPE_WEIGHT_MASK,
				ISP_WDR_EXPCOMB_COMMON_SLOPE_WEIGHT(wdr->expcomb_slope_weight));

	c4_isp_base_write(isp, ISP_WDR_EXPCOMB_BLEND_THD_0,
			  ISP_WDR_EXPCOMB_BLEND_THD_0_THD0(wdr->expcomb_blend_thd0) |
			  ISP_WDR_EXPCOMB_BLEND_THD_0_SLOPE(wdr->expcomb_blend_slope));
	c4_isp_base_write(isp, ISP_WDR_EXPCOMB_BLEND_THD_1,
			  ISP_WDR_EXPCOMB_BLEND_THD_1_OS_TH(128) |
			  ISP_WDR_EXPCOMB_BLEND_THD_1_THD1(wdr->expcomb_blend_thd1));

	c4_isp_base_write(isp, ISP_WDR_EXPCOMB_RATIO,
			  ISP_WDR_EXPCOMB_RATIO_MAX_RATIO(wdr->expcomb_maxratio) |
			  ISP_WDR_EXPCOMB_RATIO_ADD_RATIO(wdr->short_add_ratio));
	c4_isp_base_write(isp, ISP_WDR_COMB_EXPRATIO,
			  ISP_WDR_COMB_EXPRATIO_INT1024(wdr->comb_exprratio_int1024) |
			  ISP_WDR_COMB_EXPRATIO_INT64(wdr->comb_expratio_int64));

	c4_isp_base_update_bits(isp, ISP_WDR_COMB_RATIO,
				ISP_WDR_COMB_RATIO_MAX_RATIO_MASK,
				ISP_WDR_COMB_RATIO_MAX_RATIO(wdr->comb_maxratio));
	c4_isp_base_update_bits(isp, ISP_WDR_COMMON,
				ISP_WDR_COMMON_MOTIONDECT_EN_MASK,
				ISP_WDR_COMMON_MOTIONDECT_EN(wdr->motiondect_en));
	c4_isp_base_update_bits(isp, ISP_WDR_COMMON,
				ISP_WDR_COMMON_FORCE_EXP_EN_MASK,
				ISP_WDR_COMMON_FORCE_EXP_EN(wdr->force_exp_en));
	c4_isp_base_update_bits(isp, ISP_WDR_COMMON,
				ISP_WDR_COMMON_FORCE_EXP_MODE_MASK,
				ISP_WDR_COMMON_FORCE_EXP_MODE(wdr->force_exp_mode));
	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_COMMON,
				ISP_WDR_MDECI_COMMON_STILL_THD_MASK,
				ISP_WDR_MDECI_COMMON_STILL_THD(wdr->mdeci_still_thd));

	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_FORCEMASK,
				ISP_WDR_MDECI_FORCEMASK_EN_MASK,
				ISP_WDR_MDECI_FORCEMASK_EN(wdr->force_mask_en));
	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_FORCEMASK,
				ISP_WDR_MDECI_FORCEMASK_LONG_MODE_MASK,
				ISP_WDR_MDECI_FORCEMASK_LONG_MODE(wdr->force_long_mode));
	c4_isp_base_update_bits(isp, ISP_WDR_EXPCOMB_COMMON,
				ISP_WDR_EXPCOMB_COMMON_MAXAVG_RATIO_MASK,
				ISP_WDR_EXPCOMB_COMMON_MAXAVG_RATIO(wdr->expcomb_maxavg_ratio));
	c4_isp_base_update_bits(isp, ISP_WDR_EXPCOMB_COMMON,
				ISP_WDR_EXPCOMB_COMMON_MAXAVG_MODE_MASK,
				ISP_WDR_EXPCOMB_COMMON_MAXAVG_MODE(wdr->expcomb_maxavg_mode));

	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_R_GR,
			  ISP_WDR_MDETC_SAT_R_GR_THD_0(wdr->mdetc_sat_thd[0]) |
			  ISP_WDR_MDETC_SAT_R_GR_THD_1(wdr->mdetc_sat_thd[1]));
	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_GB_B,
			  ISP_WDR_MDETC_SAT_GB_B_THD_2(wdr->mdetc_sat_thd[2]) |
			  ISP_WDR_MDETC_SAT_GB_B_THD_3(wdr->mdetc_sat_thd[3]));
	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_SHORT_R_GR,
			  ISP_WDR_MDETC_SAT_SHORT_R_GR_STHD_0(wdr->mdetc_sat_sthd[0]) |
			  ISP_WDR_MDETC_SAT_SHORT_R_GR_STHD_1(wdr->mdetc_sat_sthd[1]));
	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_SHORT_GB_B,
			  ISP_WDR_MDETC_SAT_SHORT_GB_B_STHD_2(wdr->mdetc_sat_sthd[2]) |
			  ISP_WDR_MDETC_SAT_SHORT_GB_B_STHD_3(wdr->mdetc_sat_sthd[3]));

	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_RGB_0,
			  ISP_WDR_MDETC_SAT_RGB_0_THD_0(wdr->mdetc_sat_rgb_thd[0]) |
			  ISP_WDR_MDETC_SAT_RGB_0_THD_1(wdr->mdetc_sat_rgb_thd[1]));
	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_RGB_1,
			  ISP_WDR_MDETC_SAT_RGB_1_THD_2(wdr->mdetc_sat_rgb_thd[2]));
	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_SHORT_RGB_0,
			  ISP_WDR_MDETC_SAT_SHORT_RGB_0_STHD_0(wdr->mdetc_sat_rgb_sthd[0]) |
			  ISP_WDR_MDETC_SAT_SHORT_RGB_0_STHD_1(wdr->mdetc_sat_rgb_sthd[1]));
	c4_isp_base_write(isp, ISP_WDR_MDETC_SAT_SHORT_RGB_2,
			  ISP_WDR_MDETC_SAT_SHORT_RGB_2_STHD_2(wdr->mdetc_sat_rgb_sthd[2]));

	c4_isp_base_write(isp, ISP_WDR_COMB_GR_RG,
			  ISP_WDR_COMB_GR_RG_0_0(wdr->comb_lsbarrier[0]) |
			  ISP_WDR_COMB_GR_RG_0_1(wdr->comb_lsbarrier[1]));
	c4_isp_base_write(isp, ISP_WDR_COMB_BG_GB,
			  ISP_WDR_COMB_BG_GB_0_2(wdr->comb_lsbarrier[2]) |
			  ISP_WDR_COMB_BG_GB_0_3(wdr->comb_lsbarrier[3]));

	c4_isp_base_write(isp, ISP_WDR_MDETC_WEIGHT,
			  ISP_WDR_MDETC_WEIGHT_NOISE_GAIN(wdr->mdetc_noise_gain) |
			  ISP_WDR_MDETC_WEIGHT_HI_TH(wdr->mdetc_hi_th) |
			  ISP_WDR_MDETC_WEIGHT_LO_TH(wdr->mdetc_lo_th));
	c4_isp_base_write(isp, ISP_WDR_MDETC_NOISE_TH_GAIN,
			  ISP_WDR_MDETC_NOISE_TH_GAIN_TH_GAIN(wdr->mdetc_noise_th_gain) |
			  ISP_WDR_MDETC_NOISE_TH_GAIN_RUNDTH_GAIN(wdr->mdetc_noise_rundth_gain));

	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_OS_LUMA_TH,
				ISP_WDR_MDECI_OS_LUMA_TH_MASK,
				ISP_WDR_MDECI_OS_LUMA_THR(wdr->mdeci_os_luma_thr));
	c4_isp_base_write(isp, ISP_WDR_MDECI_STILL_TH, wdr->force_still_th0);
	c4_isp_base_write(isp, ISP_WDR_MDECI_STILL_TH1, wdr->force_still_th1);
	c4_isp_base_write(isp, ISP_WDR_FORCE_STILL_MV_UNSAT_TH, wdr->force_still_mv_unsat_th);

	c4_isp_base_write(isp, ISP_WDR_FORCE_SHORT_OSMV_TH,
			  ISP_WDR_FORCE_SHORT_OSMV_TH_0(wdr->force_short_osmv_th0) |
			  ISP_WDR_FORCE_SHORT_OSMV_TH_1(wdr->force_short_osmv_th1));
	c4_isp_base_write(isp, ISP_WDR_FORCE_SHORT_MV_UNSAT_TH, wdr->force_short_mv_unsat_th);
	c4_isp_base_update_bits(isp, ISP_WDR_FORCE_SHORT_LUMA_TH,
				ISP_WDR_FORCE_SHORT_LUMA_TH_TH_MASK,
				ISP_WDR_FORCE_SHORT_LUMA_TH_TH(wdr->force_short_luma_th));

	c4_isp_base_update_bits(isp, ISP_WDR_COMMON,
				ISP_WDR_COMMON_SENSOR_BITDEPTH_MASK,
				ISP_WDR_COMMON_SENSOR_BITDEPTH(wdr->sensor_bitdepth));

	for (i = 0; i < 4; i++) {
		c4_isp_base_write(isp, ISP_WDR_CR_BY_LUMA0 + i * 4,
				  ISP_WDR_CR_BY_LUMA0_LUT_0(wdr->expcomb_desat_by_luma_lut[i * 4 + 0]) |
				  ISP_WDR_CR_BY_LUMA0_LUT_1(wdr->expcomb_desat_by_luma_lut[i * 4 + 1]) |
				  ISP_WDR_CR_BY_LUMA0_LUT_2(wdr->expcomb_desat_by_luma_lut[i * 4 + 2]) |
				  ISP_WDR_CR_BY_LUMA0_LUT_3(wdr->expcomb_desat_by_luma_lut[i * 4 + 3]));
		c4_isp_base_write(isp, ISP_WDR_CR_BY_SAT0 + i * 4,
				  ISP_WDR_CR_BY_SAT0_LUT_0(wdr->expcomb_desat_by_sat_lut[i * 4 + 0]) |
				  ISP_WDR_CR_BY_SAT0_LUT_1(wdr->expcomb_desat_by_sat_lut[i * 4 + 1]) |
				  ISP_WDR_CR_BY_SAT0_LUT_2(wdr->expcomb_desat_by_sat_lut[i * 4 + 2]) |
				  ISP_WDR_CR_BY_SAT0_LUT_3(wdr->expcomb_desat_by_sat_lut[i * 4 + 3]));
		c4_isp_base_write(isp, ISP_WDR_DFP_BY_SAT0 + i * 4,
				  ISP_WDR_DFP_BY_SAT0_LUT_0(wdr->expcomb_dpf_by_sat_lut[i * 4 + 0]) |
				  ISP_WDR_DFP_BY_SAT0_LUT_1(wdr->expcomb_dpf_by_sat_lut[i * 4 + 1]) |
				  ISP_WDR_DFP_BY_SAT0_LUT_2(wdr->expcomb_dpf_by_sat_lut[i * 4 + 2]) |
				  ISP_WDR_DFP_BY_SAT0_LUT_3(wdr->expcomb_dpf_by_sat_lut[i * 4 + 3]));
		c4_isp_base_write(isp, ISP_WDR_CORING_TAB0 + i * 4,
				  ISP_WDR_CORING_TAB0_LUT_0(wdr->mdeci_coring_lut[i * 4 + 0]) |
				  ISP_WDR_CORING_TAB0_LUT_1(wdr->mdeci_coring_lut[i * 4 + 1]) |
				  ISP_WDR_CORING_TAB0_LUT_2(wdr->mdeci_coring_lut[i * 4 + 2]) |
				  ISP_WDR_CORING_TAB0_LUT_3(wdr->mdeci_coring_lut[i * 4 + 3]));
	}

	c4_isp_base_write(isp, ISP_WDR_CR_BY_LUMA4, wdr->expcomb_desat_by_luma_lut[16]);
	c4_isp_base_write(isp, ISP_WDR_CR_BY_SAT4, wdr->expcomb_desat_by_sat_lut[16]);
	c4_isp_base_write(isp, ISP_WDR_DFP_BY_SAT4, wdr->expcomb_dpf_by_sat_lut[16]);
	c4_isp_base_write(isp, ISP_WDR_CORING_TAB4, wdr->mdeci_coring_lut[16]);

	c4_isp_base_write(isp, ISP_WDR_DESAT_CTL,
			  ISP_WDR_DESAT_CTL_SHORT_DESAT_EN(wdr->expcomb_short_desat_en) |
			  ISP_WDR_DESAT_CTL_DPF_EN(wdr->expcomb_dpf_en) |
			  ISP_WDR_DESAT_CTL_SHORT_DENOS_EN(wdr->expcomb_short_denos_en) |
			  ISP_WDR_DESAT_CTL_LONG_ENHN_EN(wdr->expcomb_long_enhn_en) |
			  ISP_WDR_DESAT_CTL_STR_0(wdr->expcomb_desat_str[0]) |
			  ISP_WDR_DESAT_CTL_STR_1(wdr->expcomb_desat_str[1]));

	c4_isp_base_write(isp, ISP_WDR_EXPCOMB_FLT_STR,
			  ISP_WDR_EXPCOMB_FLT_STR_SHORT_FLT_STR(wdr->expcomb_short_flt_str) |
			  ISP_WDR_EXPCOMB_FLT_STR_FLT_STR(wdr->expcomb_flt_str) |
			  ISP_WDR_EXPCOMB_FLT_STR_LUMA_SQRT(1));
	c4_isp_base_write(isp, ISP_WDR_ENHANCE_GAIN0,
			  ISP_WDR_ENHANCE_GAIN0_0(wdr->expcomb_long_enhn_lut[0]) |
			  ISP_WDR_ENHANCE_GAIN0_1(wdr->expcomb_long_enhn_lut[1]) |
			  ISP_WDR_ENHANCE_GAIN0_2(wdr->expcomb_long_enhn_lut[2]) |
			  ISP_WDR_ENHANCE_GAIN0_3(wdr->expcomb_long_enhn_lut[3]));
	c4_isp_base_write(isp, ISP_WDR_ENHANCE_GAIN1,
			  ISP_WDR_ENHANCE_GAIN1_4(wdr->expcomb_long_enhn_lut[4]) |
			  ISP_WDR_ENHANCE_GAIN1_5(wdr->expcomb_long_enhn_lut[5]) |
			  ISP_WDR_ENHANCE_GAIN1_6(wdr->expcomb_long_enhn_lut[6]) |
			  ISP_WDR_ENHANCE_GAIN1_7(wdr->expcomb_long_enhn_lut[7]));
	c4_isp_base_write(isp, ISP_WDR_ENHANCE_GAIN2,
			  ISP_WDR_ENHANCE_GAIN2_8(wdr->expcomb_long_enhn_lut[8]) |
			  ISP_WDR_ENHANCE_GAIN2_LIMIT(wdr->expcomb_long_enhn_limit));
	c4_isp_base_write(isp, ISP_WDR_DPF_TH0,
			  ISP_WDR_DPF_TH0_GRAD_TH(wdr->expcomb_dpf_grad_th) |
			  ISP_WDR_DPF_TH0_LUMA_TH(wdr->expcomb_dpf_luma_th));
	c4_isp_base_update_bits(isp, ISP_WDR_DPF_TH1,
			  ISP_WDR_DPF_TH1_GRAD_DIFF_TH_MASK,
			  ISP_WDR_DPF_TH1_GRAD_DIFF_TH(wdr->expcomb_dpf_grad_diff_th));
	c4_isp_base_write(isp, ISP_WDR_DPF_SHORT_STR,
			  ISP_WDR_DPF_SHORT_STR_R(wdr->expcomb_dpf_r_str[0]) |
			  ISP_WDR_DPF_SHORT_STR_G(wdr->expcomb_dpf_g_str[0]) |
			  ISP_WDR_DPF_SHORT_STR_B(wdr->expcomb_dpf_b_str[0]));
	c4_isp_base_write(isp, ISP_WDR_DPF_LONG_STR,
			  ISP_WDR_DPF_LONG_STR_R(wdr->expcomb_dpf_r_str[1]) |
			  ISP_WDR_DPF_LONG_STR_G(wdr->expcomb_dpf_g_str[1]) |
			  ISP_WDR_DPF_LONG_STR_B(wdr->expcomb_dpf_b_str[1]));
	c4_isp_base_write(isp, ISP_WDR_EXPCOMB_BLEND_X,
			  ISP_WDR_EXPCOMB_BLEND_X_KAPPA(wdr->expcomb_blend_kappa) |
			  ISP_WDR_EXPCOMB_BLEND_X_XTHD(wdr->expcomb_blend_xthd));
	c4_isp_base_write(isp, ISP_WDR_EXPCOMB_BLEND_Y,
			  ISP_WDR_EXPCOMB_BLEND_Y_THD1(wdr->expcomb_blend_ythd1) |
			  ISP_WDR_EXPCOMB_BLEND_Y_THD0(wdr->expcomb_blend_ythd0));

	for (i = 0; i < 8; i++) {
		c4_isp_base_write(isp, ISP_WDR_MDETC_NOISE_PROFILE0 + i * 4,
				  ISP_WDR_MDETC_NOISE_PROFILE0_0(wdr->mdetc_noise_profile[i * 2 + 0]) |
				  ISP_WDR_MDETC_NOISE_PROFILE0_1(wdr->mdetc_noise_profile[i * 2 + 1]));
		c4_isp_base_write(isp, ISP_WDR_MDETC_NOISE_TH0 + i * 4,
				  ISP_WDR_MDETC_NOISE_TH0_0(wdr->mdetc_noise_th[i * 2 + 0]) |
				  ISP_WDR_MDETC_NOISE_TH0_1(wdr->mdetc_noise_th[i * 2 + 1]));
	}

	c4_isp_base_write(isp, ISP_WDR_MDETC_NOISE_PROFILE8, wdr->mdetc_noise_profile[16]);
	c4_isp_base_write(isp, ISP_WDR_MDETC_NOISE_TH8, wdr->mdetc_noise_th[16]);

	c4_isp_base_update_bits(isp, ISP_WDR_MDETC_GAIN_NOISE_CTL,
				ISP_WDR_MDETC_GAIN_NOISE_CTL_NOISE_OFS_MASK,
				ISP_WDR_MDETC_GAIN_NOISE_CTL_NOISE_OFS(wdr->mdetc_noise_ofs));
	c4_isp_base_update_bits(isp, ISP_WDR_MDETC_GAIN_NOISE_CTL,
				ISP_WDR_MDETC_GAIN_NOISE_CTL_NOISE_IDX_MODE_MASK,
				ISP_WDR_MDETC_GAIN_NOISE_CTL_NOISE_IDX_MODE(wdr->mdetc_noise_idx_mode));
	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_FORCEMASK1,
				ISP_WDR_MDECI_FORCEMASK1_SHORT_EN_MASK,
				ISP_WDR_MDECI_FORCEMASK1_SHORT_EN(wdr->force_short_en));
	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_SHORT_BLEND,
				ISP_WDR_MDECI_SHORT_BLEND_FORCE_SHORT_BLD_EN_MASK,
				ISP_WDR_MDECI_SHORT_BLEND_FORCE_SHORT_BLD_EN(wdr->force_short_bld_en));

	c4_isp_base_write(isp, ISP_WDR_MDECI_AWB_LIMIT,
			  ISP_WDR_MDECI_AWB_LIMIT_B_LIMIT(wdr->mdeci_awb_b_limit) |
			  ISP_WDR_MDECI_AWB_LIMIT_R_LIMIT(wdr->mdeci_awb_r_limit));
	c4_isp_base_write(isp, ISP_WDR_AWB_GAIN_GB_B,
			  ISP_WDR_AWB_GAIN_GB_B_256_2(wdr->awb_gain_256[2]) |
			  ISP_WDR_AWB_GAIN_GB_B_256_3(wdr->awb_gain_256[3]));
	c4_isp_base_write(isp, ISP_WDR_AWB_GAIN_R_GR,
			  ISP_WDR_AWB_GAIN_R_GR_256_0(wdr->awb_gain_256[0]) |
			  ISP_WDR_AWB_GAIN_R_GR_256_1(wdr->awb_gain_256[1]));
	c4_isp_base_write(isp, ISP_WDR_DESAT_WB_INVERT,
			  ISP_WDR_DESAT_WB_INVERT_C_1(wdr->expcomb_desat_awb_c[1])|
			  ISP_WDR_DESAT_WB_INVERT_C_0(wdr->expcomb_desat_awb_c[0]));
	c4_isp_base_write(isp, ISP_WDR_DESAT_SHORT_STR,
			  ISP_WDR_DESAT_SHORT_STR_DESAT_B(wdr->expcomb_desat_b_str[0]) |
			  ISP_WDR_DESAT_SHORT_STR_DESAT_G(wdr->expcomb_desat_g_str[0]) |
			  ISP_WDR_DESAT_SHORT_STR_DESAT_R(wdr->expcomb_desat_r_str[0]));
	c4_isp_base_write(isp, ISP_WDR_DESAT_LONG_STR,
			  ISP_WDR_DESAT_LONG_STR_DESAT_B(wdr->expcomb_desat_b_str[1]) |
			  ISP_WDR_DESAT_LONG_STR_DESAT_G(wdr->expcomb_desat_g_str[1]) |
			  ISP_WDR_DESAT_LONG_STR_DESAT_R(wdr->expcomb_desat_r_str[1]));
	c4_isp_base_write(isp, ISP_WDR_BLC_OFST_G_R,
			  ISP_WDR_BLC_OFST_G_R_OFST_1(wdr->blc_ofst[1]) |
			  ISP_WDR_BLC_OFST_G_R_OFST_0(wdr->blc_ofst[0]));
	c4_isp_base_write(isp, ISP_WDR_BLC_OFST_B_G,
			  ISP_WDR_BLC_OFST_B_G_OFST_3(wdr->blc_ofst[3]) |
			  ISP_WDR_BLC_OFST_B_G_OFST_2(wdr->blc_ofst[2]));

	c4_isp_base_update_bits(isp, ISP_WDR_MDECI_EXPO_CHK,
				ISP_WDR_MDECI_EXPO_CHK_TH_MASK,
				ISP_WDR_MDECI_EXPO_CHK_TH(wdr->mdeci_short_expo_chk_th));

	c4_isp_base_write(isp, ISP_WDR_MDECI_STATS_STEP,
			  ISP_WDR_MDECI_STATS_STEP_VSTEP(wdr->force_stat_vstep) |
			  ISP_WDR_MDECI_STATS_STEP_HSTEP(wdr->force_stat_hstep));
	c4_isp_base_write(isp, ISP_WDR_MDECI_STATS_SCALE,
			  ISP_WDR_MDECI_STATS_SCALE_VSCALE(wdr->force_stat_vscale) |
			  ISP_WDR_MDECI_STATS_SCALE_HSCALE(wdr->force_stat_hscale));
	c4_isp_base_write(isp, ISP_WDR_MDECI_STATS_NUM,
			  ISP_WDR_MDECI_STATS_NUM_VNUM(wdr->force_stat_vnum) |
			  ISP_WDR_MDECI_STATS_NUM_HNUM(wdr->force_stat_hnum));
	c4_isp_base_write(isp, ISP_WDR_MDECI_STATS_BLK_SCALE1,
			  ISP_WDR_MDECI_STATS_BLK_SCALE1_BTSCALE(wdr->force_stat_btscale) |
			  ISP_WDR_MDECI_STATS_BLK_SCALE1_RTSCALE(wdr->force_stat_rtscale));
	c4_isp_base_write(isp, ISP_WDR_MDECI_STATS_BLK_SCALE2,
			  ISP_WDR_MDECI_STATS_BLK_SCALE2_BRSCALE(wdr->force_stat_brscale));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_EXPSTITCH_MASK,
					ISP_TOP_FEO_CTRL_EXPSTITCH_WDR);
}

void c4_isp_febe_cfg_ltm(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_ltm *ltm = &block->ltm;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_LTM_MASK,
					ISP_TOP_OBE_CTRL_LTM_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_LTM_POW_CRTL,
			  ISP_LTM_POW_CRTL_LO_GM(ltm->lo_gm_u10) |
			  ISP_LTM_POW_CRTL_HI_GM(ltm->hi_gm_u10));

	c4_isp_base_write(isp, ISP_LTM_DRC_CTL_APH,
			  ISP_LTM_DRC_CTL_APH_APH(ltm->aph) |
			  ISP_LTM_DRC_CTL_APH_BLD_RATIO(ltm->drop_bld_ratio));
	c4_isp_base_write(isp, ISP_LTM_DRC_CTL_BETA,
			  ISP_LTM_DRC_CTL_BETA_SAT_RATIO(ltm->sat_ratio) |
			  ISP_LTM_DRC_CTL_BETA_BETA(ltm->beta));

	c4_isp_base_update_bits(isp, ISP_LTM_FLT_CTRL,
				ISP_LTM_FLT_CTRL_CC_EN_MASK,
				ISP_LTM_FLT_CTRL_CC_EN(ltm->cc_en));
	c4_isp_base_update_bits(isp, ISP_LTM_FINAL_CTRL,
				ISP_LTM_FINAL_CTRL_B2LUMA_ALPHA_MASK,
				ISP_LTM_FINAL_CTRL_B2LUMA_ALPHA(ltm->b2luma_alpha));
	c4_isp_base_update_bits(isp, ISP_LTM_FINAL_CTRL,
				ISP_LTM_FINAL_CTRL_VS_GTM_ALPHA_MASK,
				ISP_LTM_FINAL_CTRL_VS_GTM_ALPHA(ltm->vs_gtm_alpha));
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_DROP_EN_MASK,
				ISP_LTM_DRC_IN_DROP1_DROP_EN(ltm->drop_en));

	c4_isp_base_write(isp, ISP_LTM_DRC_IN_DROP2,
			  ISP_LTM_DRC_IN_DROP2_DIFF_TH(ltm->maxmin_diff_th) |
			  ISP_LTM_DRC_IN_DROP2_SAT_TH(ltm->sat_th));
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_DIFF_TH_MASK,
				ISP_LTM_DRC_IN_DROP1_DIFF_TH(ltm->max_diff_th));
	c4_isp_base_write(isp, ISP_LTM_DRC_CTL_GAIN,
			  ISP_LTM_DRC_CTL_GAIN_GAIN_MAX(ltm->gain_max) |
			  ISP_LTM_DRC_CTL_GAIN_GAIN_MIN(ltm->gain_min) |
			  ISP_LTM_DRC_CTL_GAIN_LEVELSHIFT(3) |
			  ISP_LTM_DRC_CTL_GAIN_DROP_RATIO(ltm->drop_ratio));
	c4_isp_base_update_bits(isp, ISP_LTM_FLT_CTRL,
				ISP_LTM_FLT_CTRL_DIFF_RATIO_MASK,
				ISP_LTM_FLT_CTRL_DIFF_RATIO(ltm->max_min_diff_ratio));
	c4_isp_base_update_bits(isp, ISP_LTM_DRC_IN_DROP1,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE_MASK,
				ISP_LTM_DRC_IN_DROP1_LINE_BUF_MODE(ltm->line_buf_mode));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_LTM_MASK,
					ISP_TOP_OBE_CTRL_LTM_EN);
}

void c4_isp_febe_cfg_lc(struct c4_isp_device *isp,
			const union c4_isp_params_block *block)
{
	const struct c4_isp_params_lc *lc = &block->lc;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_LC_MASK,
					ISP_TOP_POST_CTRL_LC_DIS);
		c4_isp_base_update_bits(isp, ISP_LC_STA_CTRL,
					ISP_LC_STA_CTRL_STA_EN_MASK,
					ISP_LC_STA_CTRL_STA_DIS);
		return;
	}

	if (lc->ram_lcmap_update) {
		c4_isp_base_write(isp, ISP_LC_MAP_RAM_ADDR, 0);

		c4_isp_base_rdma_set_lut_sign(isp, ISP_LC_MAP_RAM_DATA, C4_ISP_RDMA_LUT_BEGIN);

		for (i = 0; i < 96; i++) {
			c4_isp_base_write(isp, ISP_LC_MAP_RAM_DATA,
					  ISP_LC_MAP_RAM_DATA_0(lc->ram_lcmap_nodes[i][0]) |
					  ISP_LC_MAP_RAM_DATA_1(lc->ram_lcmap_nodes[i][1]) |
					  ISP_LC_MAP_RAM_DATA_2(lc->ram_lcmap_nodes[i][2]));
			c4_isp_base_write(isp, ISP_LC_MAP_RAM_DATA,
					  ISP_LC_MAP_RAM_DATA_0(lc->ram_lcmap_nodes[i][3]) |
					  ISP_LC_MAP_RAM_DATA_1(lc->ram_lcmap_nodes[i][4]) |
					  ISP_LC_MAP_RAM_DATA_2(lc->ram_lcmap_nodes[i][5]));
		}
		c4_isp_base_rdma_set_lut_sign(isp, ISP_LC_MAP_RAM_DATA, C4_ISP_RDMA_LUT_END);
	}

	c4_isp_base_update_bits(isp, ISP_LC_TOP_CTRL, ISP_LC_TOP_CTRL_CC_EN_MASK,
				ISP_LC_TOP_CTRL_CC_EN(lc->cc_en));
	c4_isp_base_update_bits(isp, ISP_LC_TOP_CTRL,
				ISP_LC_TOP_CTRL_BLKBLEND_MODE_MASK,
				ISP_LC_TOP_CTRL_BLKBLEND_MODE(lc->blkblend_mode));

	if (lc->satur_lut_update) {
		for (i = 0; i < 31; i++)
			c4_isp_base_write(isp, ISP_LC_SAT_LUT_0 + i * 4,
					  ISP_LC_SAT_LUT_0_0(lc->satur_lut[i * 2 + 0]) |
					  ISP_LC_SAT_LUT_0_1(lc->satur_lut[i * 2 + 1]));

		c4_isp_base_write(isp, ISP_LC_SAT_LUT_62, lc->satur_lut[62]);
	}

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_LC_MASK,
					ISP_TOP_POST_CTRL_LC_EN);
		c4_isp_base_update_bits(isp, ISP_LC_STA_CTRL,
					ISP_LC_STA_CTRL_STA_EN_MASK,
					ISP_LC_STA_CTRL_STA_EN);
	}
}

void c4_isp_febe_cfg_dnlp(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dnlp *dnlp = &block->dnlp;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_DNLP_MASK,
					ISP_TOP_POST_CTRL_DNLP_DIS);
		c4_isp_base_update_bits(isp, ISP_PST_DNLP_STA_CTRL,
					ISP_PST_DNLP_STA_CTRL_DNLP_STA_EN_MASK,
					ISP_PST_DNLP_STA_CTRL_DNLP_STA_DIS);
		return;
	}

	for (unsigned int i = 0; i < 32; i++)
		c4_isp_base_write(isp, ISP_CNTRST_DNLP_YGRID_0 + i * 4,
				  ISP_CNTRST_DNLP_YGRID_0_0(dnlp->ygrid[i * 2 + 0]) |
				  ISP_CNTRST_DNLP_YGRID_0_1(dnlp->ygrid[i * 2 + 1]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_DNLP_MASK,
					ISP_TOP_POST_CTRL_DNLP_EN);
		c4_isp_base_update_bits(isp, ISP_PST_DNLP_STA_CTRL,
					ISP_PST_DNLP_STA_CTRL_DNLP_STA_EN_MASK,
					ISP_PST_DNLP_STA_CTRL_DNLP_STA_EN);
	}
}
void c4_isp_febe_cfg_dhz(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dhz *dhz = &block->dhz;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_DHZ_MASK,
					ISP_TOP_POST_CTRL_DHZ_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_LC_DHZ_SKY_PROT0,
			  ISP_LC_DHZ_SKY_PROT0_ATMOS_LIGHT(dhz->atmos_light) |
			  ISP_LC_DHZ_SKY_PROT0_PROT_STRE(dhz->sky_prot_stre) |
			  ISP_LC_DHZ_SKY_PROT0_PROT_EN(dhz->sky_prot_en));
	c4_isp_base_write(isp, ISP_LC_DHZ_SKY_PROT1,
			  ISP_LC_DHZ_SKY_PROT1_LIGHT_INVER(dhz->atmos_light_inver));
	c4_isp_base_write(isp, ISP_LC_DHZ_SKY_TRANS_COEF,
			  ISP_LC_DHZ_SKY_TRANS_COEF_PROT_OFFSET(dhz->sky_prot_offset) |
			  ISP_LC_DHZ_SKY_TRANS_COEF_CALCU_COEFT(973) |
			  ISP_LC_DHZ_SKY_TRANS_COEF_RATIO_SKY(dhz->satura_ratio_sky));

	c4_isp_base_write(isp, ISP_LC_DHZ_MIN_MAX_CUT,
			  ISP_LC_DHZ_MIN_MAX_CUT_MAX_CUT_RATIO(dhz->max_cut_ratio) |
			  ISP_LC_DHZ_MIN_MAX_CUT_MIN_CUT_RATIO(dhz->min_cut_ratio));

	for (unsigned int i = 0; i < 32; i++)
		c4_isp_base_write(isp, ISP_LC_DHZ_SKY_PROT_LUT_0 + i * 4,
				  ISP_LC_DHZ_SKY_PROT_LUT_0_0(dhz->sky_prot_lut[i * 2 + 0]) |
				  ISP_LC_DHZ_SKY_PROT_LUT_0_1(dhz->sky_prot_lut[i * 2 + 1]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_POST_CTRL,
					ISP_TOP_POST_CTRL_DHZ_MASK,
					ISP_TOP_POST_CTRL_DHZ_EN);
}

void c4_isp_febe_cfg_cac(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_cac *cac = &block->cac;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_CAC_MASK,
					ISP_TOP_OBE_CTRL_CAC_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_CAC_CENTER_RG,
			  ISP_CAC_CENTER_RG_CENTER_Y(cac->rad_rg_center_y) |
			  ISP_CAC_CENTER_RG_CENTER_X(cac->rad_rg_center_x));
	c4_isp_base_write(isp, ISP_CAC_CENTER_BG,
			  ISP_CAC_CENTER_BG_CENTER_Y(cac->rad_bg_center_y) |
			  ISP_CAC_CENTER_BG_CENTER_X(cac->rad_bg_center_x));

	c4_isp_base_update_bits(isp, ISP_CAC_CNTL, ISP_CAC_CNTL_ST_DIST_MASK,
				ISP_CAC_CNTL_ST_DIST(cac->st_dist));
	c4_isp_base_update_bits(isp, ISP_CAC_CNTL, ISP_CAC_CNTL_NORM_INV_MASK,
				ISP_CAC_CNTL_NORM_INV(cac->norm_inv));
	c4_isp_base_update_bits(isp, ISP_CAC_CNTL, ISP_CAC_CNTL_NORM_INV_DEPTH_MASK,
				ISP_CAC_CNTL_NORM_INV_DEPTH(cac->norm_inv_depth));

	c4_isp_base_update_bits(isp, ISP_CAC_COEF_0, ISP_CAC_COEF_0_R_2_MASK,
				ISP_CAC_COEF_0_R_2(cac->coef_r[2]));
	c4_isp_base_update_bits(isp, ISP_CAC_COEF_0, ISP_CAC_COEF_0_R_1_MASK,
				ISP_CAC_COEF_0_R_1(cac->coef_r[1]));
	c4_isp_base_update_bits(isp, ISP_CAC_COEF_0, ISP_CAC_COEF_0_R_0_MASK,
				ISP_CAC_COEF_0_R_0(cac->coef_r[0]));

	c4_isp_base_update_bits(isp, ISP_CAC_COEF_1, ISP_CAC_COEF_1_B_1_MASK,
				ISP_CAC_COEF_1_B_1(cac->coef_b[1]));
	c4_isp_base_update_bits(isp, ISP_CAC_COEF_1, ISP_CAC_COEF_1_B_0_MASK,
				ISP_CAC_COEF_1_B_0(cac->coef_b[0]));

	c4_isp_base_update_bits(isp, ISP_CAC_COEF_2, ISP_CAC_COEF_2_NORM_MASK,
				ISP_CAC_COEF_2_NORM(cac->coef_norm));
	c4_isp_base_update_bits(isp, ISP_CAC_COEF_2, ISP_CAC_COEF_2_B_2_MASK,
				ISP_CAC_COEF_2_B_2(cac->coef_b[2]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_OBE_CTRL,
					ISP_TOP_OBE_CTRL_CAC_MASK,
					ISP_TOP_OBE_CTRL_CAC_EN);
}

void c4_isp_febe_cfg_lblc(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block)
{
	const struct c4_isp_params_lblc *lblc = &block->lblc;
	unsigned int i;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_LBLC_MASK,
					ISP_TOP_FEO_CTRL_LBLC_DIS);
		return;
	}

	c4_isp_base_update_bits(isp, ISP_LBLC_CTL, ISP_LBLC_CTL_MODE_MASK,
				ISP_LBLC_CTL_MODE(lblc->mode));

	c4_isp_base_write(isp, ISP_LBLC_GLB_GR,
			  ISP_LBLC_GLB_GR_GLB_1(lblc->glb[1]) |
			  ISP_LBLC_GLB_GR_GLB_0(lblc->glb[0]));
	c4_isp_base_write(isp, ISP_LBLC_GLB_GB,
			  ISP_LBLC_GLB_GB_GLB_3(lblc->glb[3]) |
			  ISP_LBLC_GLB_GB_GLB_2(lblc->glb[2]));

	c4_isp_base_update_bits(isp, ISP_LBLC_CTL, ISP_LBLC_CTL_XSCALE_MASK,
				ISP_LBLC_CTL_XSCALE(lblc->xscale));
	c4_isp_base_update_bits(isp, ISP_LBLC_CTL, ISP_LBLC_CTL_YSCALE_MASK,
				ISP_LBLC_CTL_YSCALE(lblc->yscale));

	c4_isp_base_write(isp, LBLC_0_LUT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, LBLC_0_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (i = 0; i < 289; i++)
		c4_isp_base_write(isp, LBLC_0_LUT_DATA,
				  LBLC_0_LUT_DATA_0(lblc->lut[0][i * 4 + 0]) |
				  LBLC_0_LUT_DATA_1(lblc->lut[0][i * 4 + 1]) |
				  LBLC_0_LUT_DATA_2(lblc->lut[0][i * 4 + 2]) |
				  LBLC_0_LUT_DATA_3(lblc->lut[0][i * 4 + 3]));

	c4_isp_base_rdma_set_lut_sign(isp, LBLC_0_LUT_DATA, C4_ISP_RDMA_LUT_END);

	c4_isp_base_write(isp, LBLC_1_LUT_ADDR, 0);

	c4_isp_base_rdma_set_lut_sign(isp, LBLC_1_LUT_DATA, C4_ISP_RDMA_LUT_BEGIN);

	for (i = 0; i < 289; i++)
		c4_isp_base_write(isp, LBLC_1_LUT_DATA,
				  LBLC_1_LUT_DATA_0(lblc->lut[1][i * 4 + 0]) |
				  LBLC_1_LUT_DATA_1(lblc->lut[1][i * 4 + 1]) |
				  LBLC_1_LUT_DATA_2(lblc->lut[1][i * 4 + 2]) |
				  LBLC_1_LUT_DATA_3(lblc->lut[1][i * 4 + 3]));

	c4_isp_base_rdma_set_lut_sign(isp, LBLC_1_LUT_DATA, C4_ISP_RDMA_LUT_END);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_LBLC_MASK,
					ISP_TOP_FEO_CTRL_LBLC_EN);
}

void c4_isp_febe_cfg_fe_blc(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_fe_blc *fe_blc = &block->fe_blc;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_FE_BLC_MASK,
					ISP_TOP_FED_CTRL_FE_BLC_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_FED_BL_OFST_GR, fe_blc->bl_ofst[0]);
	c4_isp_base_write(isp, ISP_FED_BL_OFST_R, fe_blc->bl_ofst[1]);
	c4_isp_base_write(isp, ISP_FED_BL_OFST_B, fe_blc->bl_ofst[2]);
	c4_isp_base_write(isp, ISP_FED_BL_OFST_GB, fe_blc->bl_ofst[3]);

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FED_CTRL,
					ISP_TOP_FED_CTRL_FE_BLC_MASK,
					ISP_TOP_FED_CTRL_FE_BLC_EN);
}

void c4_isp_febe_cfg_bac(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_bac *bac = &block->bac;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_BAC_MASK,
					ISP_TOP_FEO_CTRL_BAC_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_BAC_HCOEF,
			  ISP_BAC_HCOEF_0(bac->hcoef[0]) |
			  ISP_BAC_HCOEF_1(bac->hcoef[1]) |
			  ISP_BAC_HCOEF_2(bac->hcoef[2]) |
			  ISP_BAC_HCOEF_3(bac->hcoef[3]));
	c4_isp_base_write(isp, ISP_BAC_VCOEF,
			  ISP_BAC_VCOEF_0(bac->vcoef[0]) |
			  ISP_BAC_VCOEF_1(bac->vcoef[1]) |
			  ISP_BAC_VCOEF_2(bac->vcoef[2]) |
			  ISP_BAC_VCOEF_3(bac->vcoef[3]));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_BAC_MASK,
					ISP_TOP_FEO_CTRL_BAC_EN);
}

void c4_isp_febe_cfg_bitcmb(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_bitcmb *bitcmb = &block->bitcmb;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_BITCMB_MASK,
					ISP_TOP_FEO_CTRL_BITCMB_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_BIT_COMBINE,
			  ISP_BIT_COMBINE_OBIT(bitcmb->obit) |
			  ISP_BIT_COMBINE_IBIT(bitcmb->ibit) |
			  ISP_BIT_COMBINE_MODE(bitcmb->mode) |
			  ISP_BIT_COMBINE_SBIT(bitcmb->sbit));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_TOP_FEO_CTRL,
					ISP_TOP_FEO_CTRL_BITCMB_MASK,
					ISP_TOP_FEO_CTRL_BITCMB_EN);
}

void c4_isp_febe_cfg_afc(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_afc_ctl *afc = &block->afc;
	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_AFC_CNT0,
					ISP_AFC_CNT0_AFC_EN_MASK,
					ISP_AFC_CNT0_AFC_DIS);
		return;
	}

	c4_isp_base_write(isp, ISP_HFAFC_GRAD,
			ISP_HFAFC_GRAD_SLOPE(afc->grad_cnt_slope) |
			ISP_HFAFC_GRAD_CNT(afc->grad_cnt) |
			ISP_HFAFC_GRAD_TH(afc->grad_th));

	c4_isp_base_write(isp, ISP_HFAFC_CERR,
			ISP_HFAFC_CERR_SLOPE(afc->cerr_slope) |
			ISP_HFAFC_CERR_TH(afc->cerr_th));

	c4_isp_base_write(isp, ISP_HFAFC_COLOR,
			ISP_HFAFC_COLOR_SLOPE(afc->color_slope) |
			ISP_HFAFC_COLOR_TH(afc->color_th));

	c4_isp_base_update_bits(isp, ISP_HFAFC_COLOR1,
			ISP_HFAFC_COLOR1_CNT_MASK,
			ISP_HFAFC_COLOR1_CNT(afc->color_cnt));

	c4_isp_base_write(isp, ISP_HFAFC_LUMA,
			ISP_HFAFC_LUMA_SLOPE(afc->luma_slope) |
			ISP_HFAFC_LUMA_GAIN(afc->luma_gain) |
			ISP_HFAFC_LUMA_TH(afc->luma_th));

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		c4_isp_base_update_bits(isp, ISP_AFC_CNT0,
					ISP_AFC_CNT0_AFC_EN_MASK,
					ISP_AFC_CNT0_AFC_EN);
}

void c4_isp_febe_cfg_dbg(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block)
{
	const struct c4_isp_params_dbg *dbgs = &block->dbgs;

	if (dbgs->dma_mode == C4_ISP_PARAMS_BLOCK_FL_DISABLE)
		isp->rdma_en = 0;
	else if (dbgs->dma_mode == C4_ISP_PARAMS_BLOCK_FL_ENABLE)
		isp->rdma_en = 1;

	dev_info(isp->dev, "isp->rdma_en %d - dbg %d\n", isp->rdma_en, dbgs->dma_mode);
}

void c4_isp_febe_cfg_hlc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block)
{
	const struct c4_isp_params_hlc *hlc = &block->hlc;

	if (block->header.flags & C4_ISP_PARAMS_BLOCK_FL_DISABLE) {
		c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
					ISP_CVR_RECT_EN_HLC_EN_MASK,
					ISP_CVR_RECT_EN_HLC_EN(0));
		return;
	}

	c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
				ISP_CVR_RECT_EN_HLC_EN_MASK,
				ISP_CVR_RECT_EN_HLC_EN(hlc->hlc_en));
	c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
				ISP_CVR_RECT_LUMA_THD_MASK,
				ISP_CVR_RECT_LUMA_THD(hlc->luma_thd));
	c4_isp_base_update_bits(isp, ISP_CVR_RECT_EN,
				ISP_CVR_RECT_LUMA_TRGT_MASK,
				ISP_CVR_RECT_LUMA_TRGT(hlc->luma_trgt));
}
