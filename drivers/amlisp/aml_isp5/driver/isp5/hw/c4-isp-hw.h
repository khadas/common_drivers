/* SPDX-License-Identifier: (GPL-2.0-only OR MIT) */
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#ifndef __C4_ISP_HW_H__
#define __C4_ISP_HW_H__

#include "c4-isp-config.h"
#include "../c4-isp-common.h"

enum c4_isp_vfcd_ids {
	C4_ISP_VFCD_0,
	C4_ISP_VFCD_1,
	C4_ISP_VFCD_2,
	C4_ISP_VFCD_3,
	C4_ISP_VFCD_4,
	C4_ISP_VFCD_MAX
};

enum c4_isp_vfce_ids {
	C4_ISP_VFCE_0,
	C4_ISP_VFCE_1,
	C4_ISP_VFCE_2,
	C4_ISP_VFCE_3,
	C4_ISP_VFCE_4,
	C4_ISP_VFCE_MAX
};

enum c4_isp_lite_rmif_ids {
	C4_ISP_LITE_RMIF_0,
	C4_ISP_LITE_RMIF_1,
	C4_ISP_LITE_RMIF_2,
	C4_ISP_LITE_RMIF_3,
	C4_ISP_LITE_RMIF_4,
	C4_ISP_LITE_RMIF_MAX
};

enum c4_isp_pyr_wmif_chnl {
	C4_ISP_PYR_WMIF_CHNL_0,
	C4_ISP_PYR_WMIF_CHNL_1,
	C4_ISP_PYR_WMIF_CHNL_2,
	C4_ISP_PYR_WMIF_CHNL_3,
	C4_ISP_PYR_WMIF_CHNL_4,
	C4_ISP_PYR_WMIF_CHNL_5,
	C4_ISP_PYR_WMIF_CHNL_MAX
};

enum c4_isp_pyr_wmif_ids {
	C4_ISP_USER0_WMIF = 2,
	C4_ISP_USER1_WMIF,
	C4_ISP_USER2_WMIF,
	C4_ISP_USER3_WMIF,
	C4_ISP_USER4_WMIF,
	C4_ISP_BNR_WMIF,
	C4_ISP_PYR_WMIF_MAX
};

enum c4_ipp_other_out_ids {
	C4_IPP_OTHER_OUT_0, // 0 Multi VC
	C4_IPP_OTHER_OUT_1, // 1 Multi VC
	C4_IPP_OTHER_OUT_2, // 2 Multi VC
	C4_IPP_OTHER_OUT_3, // 3 Multi VC
	C4_IPP_OTHER_OUT_4, // Chroma 0
	C4_IPP_OTHER_OUT_5, // Chroma 1
	C4_IPP_OTHER_OUT_6, // Chroma 2
	C4_IPP_OTHER_OUT_7, // Chroma 3
	C4_IPP_OTHER_OUT_8, // Sep VC0
	C4_IPP_OTHER_OUT_9, // Sep VC1
	C4_IPP_OTHER_OUT_10, // Sep VC2
	C4_IPP_OTHER_OUT_11, // Sep VC3
	C4_IPP_OTHER_OUT_12, // PD
	C4_IPP_OTHER_OUT_13, // Reserved
	C4_IPP_OTHER_OUT_14, // Reserved
	C4_IPP_OTHER_OUT_DIS, // Disabled
	C4_IPP_OTHER_OUT_MAX,
};

enum c4_isp_rdma_wr_phase {
	C4_ISP_RDMA_WR_INIT,
	C4_ISP_RDMA_WR_CFG,
	C4_ISP_RDMA_WR_PHASE_MAX
};

enum c4_isp_rdma_reg_type {
	C4_ISP_RDMA_REG_LUT = 0xff00,
	C4_ISP_RDMA_REG_NORMAL = 0xffff,
	C4_ISP_RDMA_REG_SENTINEL
};

enum c4_isp_rdma_lut_status {
	C4_ISP_RDMA_LUT_BEGIN,
	C4_ISP_RDMA_LUT_END,
	C4_ISP_RDMA_LUT_SENTINEL
};

struct c4_isp_rdma_reg {
	u32 value;
	u32 addr;
};

struct c4_isp_rdma_base_reg {
	u32 value;
	u32 addr;
	u16 index; // The index in rdma_cfg
	u16 curr; // The current position in rdma_cfg for Lut
	u16 type; // The register type: normal or lut
	u16 status; // Control the lut start and stop
};

struct c4_isp_vfce_params {
	enum c4_isp_vfce_ids id;
	u32 hsize;
	u32 vsize;
	u32 inp_format;
	u32 enc_format;
	u8 target_byte0;
	u8 target_byte1;
	u32 block_mode;
	u32 bayer_mode;
	u32 pixel_format;
	u32 input_yuv_format;
	u32 format_mode;
	u32 raw_data_mode;
	u32 raw_data_csc_en;
	u32 ram_offset_mode;
	u32 uncmp_size0;
	u32 uncmp_size1;
	u32 bayer_input_plane;
	u32 frame_ctrl_plane;
	u32 uv_swap;
	u32 yc_ctrl_unlink;
	u32 yc_size_unlink;
	u32 yc_hsize_uncal;
	u32 yc_vsize_uncal;
	u8 yc_hsize_sft;
	u8 yc_vsize_sft;
	u16 cbuf_offset;
	u16 ovlp_win_h_bgn;
	u16 ovlp_win_h_end;
	u16 head_buf_ofst0;
	u16 head_buf_ofst1;
	u16 body_buf_ofst0;
	u16 body_buf_ofst1;
	u32 wr_ldf_vsize;
	u32 wr_loop_sync;
	bool wr_ldf_en;
	dma_addr_t head_addr_0;
	dma_addr_t head_addr_1;
	dma_addr_t body_addr_0;
	dma_addr_t body_addr_1;
	const struct c4_isp_core_format_info *info;
};

struct c4_isp_vfcd_params {
	enum c4_isp_vfcd_ids id;
	u32 hsize;
	u32 vsize;
	u32 fmt_mode;
	u32 raw_en;
	u32 afrc0_raw_csc_en;
	u32 afrc1_raw_csc_en;
	u32 afrc_block_mode;
	u8 luma_comp_target;
	u8 chrm_comp_target;
	u32 tile_max_hsize;
	u32 blk_line_num;
	u16 head_ram_ofst;
	u16 head_ram_ofst1;
	u32 compbits_y;
	u32 compbits_u;
	u32 compbits_v;
	u8 luma_cu_bits;
	u8 chrm_cu_bits;
	u32 luma_input_bayer_mode;
	u32 chrm_input_bayer_mode;
	u32 bayer_plane_sel;
	u32 luma_diff_chn_en;
	u32 chrm_diff_chn_en;
	u8 luma_max_ac_depth;
	u8 chrm_max_ac_depth;
	u32 luma_target_sep_en;
	u32 chrm_target_sep_en;
	u32 luma_last_extend_en;
	u32 chrm_last_extend_en;
	u32 luma_pixel_format;
	u32 chrm_pixel_format;
	u32 afrc0_raw_mode;
	u32 afrc1_raw_mode;
	u32 pad_dumy_data;
	u8 hz_yc_ratio;
	u8 vt_yc_ratio;
	u32 addr_reg_mode;
	u32 size_reg_mode;
	u32 pack_mode;
	u32 rd_ldf_vsize;
	u32 rd_loop_vofst;
	bool rd_ldf_en;
	dma_addr_t luma_head_base_addr;
	dma_addr_t luma_body_base_addr;
	dma_addr_t chrm_head_base_addr;
	dma_addr_t chrm_body_base_addr;
	const struct c4_isp_core_format_info *info;
};

struct c4_isp_lite_rmif_params {
	enum c4_isp_lite_rmif_ids id;
	u32 enable;
	u32 src_hsize;
	u8 src_bits;
	u32 luma_only;
	u32 fmt_mode;
	u32 bubble;
	u32 pack_mode;
	u32 bits_mode;
	dma_addr_t addr;
};

struct c4_isp_pyr_wmif_params {
	enum c4_isp_pyr_wmif_ids id;
	enum c4_isp_pyr_wmif_chnl chnl;
	u32 enable;
	u16 src_hsize;
	u16 src_vsize;
	u8 src_bits;
	u32 ldf_vsize;
	bool ldf_en;
	dma_addr_t addr;
};

struct c4_isp_alp_wmif_params {
	u32 enable;
	u32 src_hsize;
	u32 src_vsize;
	u8 src_bits;
	u32 bits_mode;
	u32 pack_mode;
	u32 base_addr;
};

/*
 * union c4_isp_params_block - Generalisation of a parameter block
 *
 * This union allows the driver to treat a block as a generic struct to this
 * union and safely access the header and block-specific struct without having
 * to resort to casting. The header member is accessed first, and the type field
 * checked which allows the driver to determine which of the other members
 * should be used.
 *
 * @header:		The shared header struct embedded as the first member
 *			of all the possible other members. This member would be
 *			accessed first and the type field checked to determine
 *			which of the other members should be accessed.
 * @awb_gains:		For header.type == C4_ISP_PARAMS_BLOCK_AWB_GAINS
 * @awb_cfg:		For header.type == C4_ISP_PARAMS_BLOCK_AWB_CONFIG
 * @ae_cfg:		For header.type == C4_ISP_PARAMS_BLOCK_AE_CONFIG
 * @af_cfg:		For header.type == C4_ISP_PARAMS_BLOCK_AF_CONFIG
 * @pst_gamma:		For header.type == C4_ISP_PARAMS_BLOCK_PST_GAMMA
 * @ccm:		For header.type == C4_ISP_PARAMS_BLOCK_CCM
 * @csc:		For header.type == C4_ISP_PARAMS_BLOCK_CSC
 * @blc:		For header.type == C4_ISP_PARAMS_BLOCK_BLC
 */
union c4_isp_params_block {
	struct c4_isp_params_block_header header;
	struct c4_isp_params_awb_gains awb_gains;
	struct c4_isp_params_awb_config awb_cfg;
	struct c4_isp_params_ae_config ae_cfg;
	struct c4_isp_params_af_config af_cfg;
	struct c4_isp_params_flkr_config flkr_cfg;
	struct c4_isp_params_post_config post_cfg;
	struct c4_isp_params_pst_gamma pst_gamma;
	struct c4_isp_params_ccm ccm;
	struct c4_isp_params_csc csc;
	struct c4_isp_params_blc blc;
	struct c4_isp_params_gtm gtm;
	struct c4_isp_params_lens_mesh lens_mesh;
	struct c4_isp_params_lens_rad lens_rad;
	struct c4_isp_params_lens_eotf1 lens_eotf1;
	struct c4_isp_params_sqrt sqrt;
	struct c4_isp_params_lut3d lut3d;
	struct c4_isp_params_dpc dpc;
	struct c4_isp_params_yuvtnr yuvtnr;
	struct c4_isp_params_yuvsnr yuvsnr;
	struct c4_isp_params_dmspp dmspp;
	struct c4_isp_params_ge ge;
	struct c4_isp_params_rawsnr rawsnr;
	struct c4_isp_params_rawtnr rawtnr;
	struct c4_isp_params_dms dms;
	struct c4_isp_params_dgain dgain;
	struct c4_isp_params_idgain idgain;
	struct c4_isp_params_pk pk;
	struct c4_isp_params_amcm amcm;
	struct c4_isp_params_wdr wdr;
	struct c4_isp_params_ltm ltm;
	struct c4_isp_params_lc lc;
	struct c4_isp_params_dnlp dnlp;
	struct c4_isp_params_dhz dhz;
	struct c4_isp_params_cac cac;
	struct c4_isp_params_lblc lblc;
	struct c4_isp_params_fe_blc fe_blc;
	struct c4_isp_params_bac bac;
	struct c4_isp_params_bitcmb bitcmb;
	struct c4_isp_params_afc_ctl afc;
	struct c4_isp_params_dbg dbgs;
	struct c4_isp_params_hlc hlc;
};

void c4_isp_init_core_tile(struct c4_isp_device *isp,
			   struct v4l2_mbus_framefmt *fmt);
void c4_isp_init_opp_tile(struct c4_isp_device *isp,
			  struct c4_isp_tile_cfg *opp_tile);
void c4_isp_get_tile_info(struct c4_isp_device *isp,
			  struct c4_isp_tile_info *tile_info);
int c4_isp_calc_dyn_core_tile(struct c4_isp_device *isp,
			      struct c4_isp_tile_cfg *opp_tile);
void c4_isp_calc_avg_core_tile(struct c4_isp_device *isp,
			       struct v4l2_mbus_framefmt *fmt);
u32 c4_isp_calc_max_tile_hsize(struct c4_isp_device *isp);
int c4_isp_calc_sys_tile(struct c4_isp_device *isp);
void c4_isp_cfg_sys_tile(struct c4_isp_device *isp);
void c4_isp_calc_hwlk_info(struct c4_isp_device *isp, struct v4l2_mbus_framefmt *fmt);

u32 c4_isp_base_hw_read(struct c4_isp_device *isp, u32 reg);
void c4_isp_base_hw_write(struct c4_isp_device *isp, u32 reg, u32 val);
void c4_isp_base_hw_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val);
u32 c4_isp_base_read(struct c4_isp_device *isp, u32 reg);
void c4_isp_base_write(struct c4_isp_device *isp, u32 reg, u32 val);
void c4_isp_base_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val);

void c4_isp_febe_cfg_stats_buff(struct c4_isp_device *isp, dma_addr_t base);
void c4_isp_febe_get_stats_info(struct c4_isp_device *isp, void *base);
void c4_isp_febe_params_pre_cfg(struct c4_isp_device *isp);
void c4_isp_febe_cfg_awb_gains(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block);
void c4_isp_febe_cfg_awb_config(struct c4_isp_device *isp,
				const union c4_isp_params_block *block);
void c4_isp_febe_cfg_ae_config(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block);
void c4_isp_febe_cfg_af_config(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block);
void c4_isp_febe_cfg_flkr_config(struct c4_isp_device *isp,
				 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_post_config(struct c4_isp_device *isp,
				 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_pst_gamma(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block);
void c4_isp_febe_cfg_ccm(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_csc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_blc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_gtm(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_lens_mesh(struct c4_isp_device *isp,
			       const union c4_isp_params_block *block);
void c4_isp_febe_cfg_lens_rad(struct c4_isp_device *isp,
			      const union c4_isp_params_block *block);
void c4_isp_febe_cfg_lens_eotf1(struct c4_isp_device *isp,
				const union c4_isp_params_block *block);
void c4_isp_febe_cfg_sqrt(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block);
void c4_isp_febe_cfg_lut3d(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dpc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_yuvtnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_yuvsnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_yuvcnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_cubic(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dmspp(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block);
void c4_isp_febe_cfg_ge(struct c4_isp_device *isp,
			const union c4_isp_params_block *block);
void c4_isp_febe_cfg_rawsnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_rawtnr(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dms(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dgain(struct c4_isp_device *isp,
			   const union c4_isp_params_block *block);
void c4_isp_febe_cfg_idgain(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_pk(struct c4_isp_device *isp,
			const union c4_isp_params_block *block);
void c4_isp_febe_cfg_amcm(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block);
void c4_isp_febe_cfg_wdr(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_ltm(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_lc(struct c4_isp_device *isp,
			const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dnlp(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dhz(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_cac(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_lblc(struct c4_isp_device *isp,
			  const union c4_isp_params_block *block);
void c4_isp_febe_cfg_fe_blc(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_bac(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);
void c4_isp_febe_cfg_bitcmb(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_afc(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_dbg(struct c4_isp_device *isp,
			    const union c4_isp_params_block *block);
void c4_isp_febe_cfg_hlc(struct c4_isp_device *isp,
			 const union c4_isp_params_block *block);

void c4_isp_febe_allscan_start(struct c4_isp_device *isp);
void c4_isp_febe_stop(struct c4_isp_device *isp);
void c4_isp_febe_cfg_frm_sync(struct c4_isp_device *isp, bool sync);
void c4_isp_febe_cfg_frm_rst_trig(struct c4_isp_device *isp);
void c4_isp_febe_cfg_frm_start_trig(struct c4_isp_device *isp);
void c4_isp_febe_fanr_cfg_ovlp(struct c4_isp_device *isp,
			       struct c4_isp_core_cfg_info *core_cfg,
			       struct c4_isp_tile_info *tinfo);
void c4_isp_febe_cfg_yuvtnr_ctrl(struct c4_isp_device *isp);
void c4_isp_febe_cfg_yuvnr_post(struct c4_isp_device *isp);
void c4_isp_febe_cfg_allscan_sdr(struct c4_isp_device *isp);
void c4_isp_febe_cfg_allscan_hdr(struct c4_isp_device *isp);
void c4_isp_febe_cfg_phs_ofst(struct c4_isp_device *isp,
			      const struct c4_isp_core_format_info *info);
void c4_isp_febe_cfg_size(struct c4_isp_device *isp,
			  struct v4l2_mbus_framefmt *fmt);
u32 c4_isp_febe_irq_status(struct c4_isp_device *isp);
void c4_isp_febe_cfg_tile_coord(struct c4_isp_device *isp);
void c4_isp_febe_cfg_tile_crop(struct c4_isp_device *isp, char idx, bool ofe_en);
void c4_isp_febe_cfg_line_tile(struct c4_isp_device *isp);
void c4_isp_febe_cfg_hdr(struct c4_isp_device *isp,
			 struct v4l2_mbus_framefmt *fmt);
void c4_isp_febe_cfg_nr_dpath(struct c4_isp_device *isp);
void c4_isp_febe_cfg_allscan_nr_buff(struct c4_isp_device *isp);
void c4_isp_febe_cfg_scantile_fe_raw_buff(struct c4_isp_device *isp);
void c4_isp_febe_cfg_scantile_rawtnr_buff(struct c4_isp_device *isp);
void c4_isp_febe_cfg_scantile_yuvtnr_buff(struct c4_isp_device *isp);
void c4_isp_febe_cfg_alltile_rawtnr_buff(struct c4_isp_device *isp);
void c4_isp_febe_cfg_alltile_yuvtnr_buff(struct c4_isp_device *isp);

void c4_isp_febe_cfg_bnr_wmif(struct c4_isp_device *isp,
			      struct c4_isp_pyr_wmif_params *wmif);
void c4_isp_febe_cfg_user_wmif_fmt(struct c4_isp_device *isp,
				   struct c4_isp_pyr_wmif_params *wmif);
void c4_isp_febe_cfg_user_wmif_buff(struct c4_isp_device *isp,
				    struct c4_isp_pyr_wmif_params *wmif);
void c4_isp_febe_user_wmif_enable(struct c4_isp_device *isp,
				  struct c4_isp_pyr_wmif_params *wmif);
void c4_isp_febe_cfg_lite_rmif(struct c4_isp_device *isp,
			       struct c4_isp_lite_rmif_params *rmif);
void c4_isp_febe_cfg_alp_wmif(struct c4_isp_device *isp,
			      struct c4_isp_alp_wmif_params *wmif);
void c4_isp_febe_cfg_nr_enable(struct c4_isp_device *isp);
void c4_isp_febe_cfg_nr_disable(struct c4_isp_device *isp);
void c4_isp_febe_cfg_scantile_sdr(struct c4_isp_device *isp);
void c4_isp_febe_cfg_scantile_hdr(struct c4_isp_device *isp);
void c4_isp_febe_scantile_start(struct c4_isp_device *isp);
void c4_isp_febe_cfg_alltile_sdr(struct c4_isp_device *isp);
void c4_isp_febe_cfg_alltile_hdr(struct c4_isp_device *isp);
void c4_isp_febe_cfg_offpost_sdr(struct c4_isp_device *isp);
void c4_isp_febe_cfg_fe2be_link(struct c4_isp_device *isp, bool enable);
void c4_isp_febe_cfg_fe2ddr_link(struct c4_isp_device *isp, bool enable);
void c4_isp_febe_alltile_start(struct c4_isp_device *isp);
void c4_isp_febe_offpost_start(struct c4_isp_device *isp);

void c4_isp_intf_cfg_raw2ddr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_allscan_sdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_allscan_hdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_scantile_sdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_scantile_hdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_alltile_sdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_alltile_hdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_offtile_sdr_dpth(struct c4_isp_device *isp);
void c4_isp_intf_cfg_offtile_hdr_dpth(struct c4_isp_device *isp);
void c4_isp_hw_link_raw2ddr(struct c4_isp_device *isp, struct v4l2_mbus_framefmt *fmt);
void c4_isp_hw_link_allscan(struct c4_isp_device *isp, struct v4l2_mbus_framefmt *fmt);
void c4_isp_hw_link_scantile(struct c4_isp_device *isp, struct v4l2_mbus_framefmt *fmt);
void c4_isp_hw_link_alltile(struct c4_isp_device *isp, struct v4l2_mbus_framefmt *fmt);
void c4_isp_hw_link_venc(struct c4_isp_device *isp, u32 vsize, u32 *buf_vsize);
void c4_isp_intf_cfg_ram_ofst(struct c4_isp_device *isp);
void c4_isp_intf_cfg_bits_mode(struct c4_isp_device *isp, u8 id, u8 bpp);
void c4_isp_intf_cfg_inmux_force(struct c4_isp_device *isp, u8 id, bool enable);
void c4_isp_intf_cfg_force_other(struct c4_isp_device *isp, u8 id, bool enable);
void c4_isp_intf_cfg_other_out(struct c4_isp_device *isp,
			       enum c4_isp_pyr_wmif_ids wmif_id,
			       enum c4_ipp_other_out_ids out_id);
void c4_isp_intf_cfg_loss_mode(struct c4_isp_device *isp, bool enable);
void c4_isp_intf_cfg_planes_mode(struct c4_isp_device *isp, u8 planes);
void c4_isp_intf_cfg_yuv420_mode(struct c4_isp_device *isp, bool enable);
void c4_isp_intf_cfg_4vc_sep(struct c4_isp_device *isp, u8 id, bool enable);
int c4_isp_intf_get_4vc_sep_status(struct c4_isp_device *isp);
void c4_isp_intf_cfg_4vc_intr(struct c4_isp_device *isp, u8 id, bool enable);
u32 c4_isp_intf_get_user_idmif_irq_status(struct c4_isp_device *isp);
void c4_isp_intf_clr_user_idmif_irq_status(struct c4_isp_device *isp, u32 status);

void c4_isp_top_cfg_output_mode(struct c4_isp_device *isp);
void c4_isp_top_cfg_core_reset(struct c4_isp_device *isp);
void c4_isp_top_cfg_reset(struct c4_isp_device *isp);
void c4_isp_top_cfg_phs_ofst(struct c4_isp_device *isp,
			     const struct c4_isp_core_format_info *info);
void c4_isp_top_cfg_febe_undone(struct c4_isp_device *isp, bool enable);
void c4_isp_top_cfg_ipp_pattern(struct c4_isp_device *isp, bool enable);
void c4_isp_top_cfg_ipp_sgl_vc_ctrl(struct c4_isp_device *isp,
				    u8 mode, struct v4l2_rect *crop);
void c4_isp_top_cfg_ipp_multi_vc_ctrl(struct c4_isp_device *isp, bool enable);
void c4_isp_top_cfg_ipp_multi_vc_crop(struct c4_isp_device *isp,
				      u8 vc, struct v4l2_rect *crop);
void c4_isp_top_sel_ipp_frm_start(struct c4_isp_device *isp, bool pls);
void c4_isp_top_sel_ipp_frm_rst(struct c4_isp_device *isp, bool pls);
void c4_isp_top_pls_ipp_frm_start(struct c4_isp_device *isp);
void c4_isp_top_pls_ipp_frm_rst(struct c4_isp_device *isp);
void c4_isp_top_cfg_fe_done(struct c4_isp_device *isp);
void c4_isp_top_cfg_be_done(struct c4_isp_device *isp);
void c4_isp_top_cfg_opp_done(struct c4_isp_device *isp);
void c4_isp_top_cfg_allscan_sdr_ctrl(struct c4_isp_device *isp);
void c4_isp_top_cfg_allscan_hdr_ctrl(struct c4_isp_device *isp);
void c4_isp_top_cfg_scantile_sdr_ctrl(struct c4_isp_device *isp);
void c4_isp_top_cfg_scantile_hdr_ctrl(struct c4_isp_device *isp);
void c4_isp_top_cfg_alltile_sdr_ctrl(struct c4_isp_device *isp);
void c4_isp_top_cfg_alltile_hdr_ctrl(struct c4_isp_device *isp);

u32 c4_isp_disp_hw_read(struct c4_isp_device *isp, u32 reg);
void c4_isp_disp_hw_write(struct c4_isp_device *isp, u32 reg, u32 val);
void c4_isp_disp_hw_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val);
u32 c4_isp_disp_read(struct c4_isp_device *isp, u32 reg);
void c4_isp_disp_write(struct c4_isp_device *isp, u32 reg, u32 val);
void c4_isp_disp_update_bits(struct c4_isp_device *isp, u32 reg, u32 mask, u32 val);

void c4_isp_disp_cfg_scan(struct c4_isp_resizer *rsz);
void c4_isp_disp_cfg_out(struct c4_isp_resizer *rsz);
void c4_isp_disp_cfg_tile(struct c4_isp_resizer *rsz);
void c4_isp_pps_cfg_luma_coef(struct c4_isp_resizer *rsz);
void c4_isp_pps_cfg_chrm_coef(struct c4_isp_resizer *rsz);
void c4_isp_pps_enable(struct c4_isp_resizer *rsz);
void c4_isp_pps_disable(struct c4_isp_resizer *rsz);
void c4_isp_shrk_enable(struct c4_isp_resizer *rsz);
void c4_isp_disp_reset(struct c4_isp_resizer *rsz);
void c4_isp_disp_cfg_path_ispout(struct c4_isp_resizer *rsz, struct v4l2_mbus_framefmt *fmt);
void c4_isp_disp_cfg_crop(struct c4_isp_resizer *rsz, struct v4l2_rect *crop);

void c4_isp_disp_enable(struct c4_isp_resizer *rsz, bool hw_update);
void c4_isp_disp_disable(struct c4_isp_resizer *rsz, bool hw_update);

void c4_isp_scwmif_cfg_buff(struct c4_isp_capture *cap);
void c4_isp_scwmif_cfg_format(struct c4_isp_capture *cap);
void c4_isp_scwmif_cfg_loop(struct c4_isp_capture *cap, u32 buf_vsize);
void c4_isp_scwmif_enable(struct c4_isp_capture *cap, bool hw_update);
void c4_isp_scwmif_disable(struct c4_isp_capture *cap, bool hw_update);
u32 c4_isp_scwmif_hw_enable_bit(struct c4_isp_capture *cap);

void c4_isp_vfce_cfg_raw_comp(struct c4_isp_device *isp,
			      struct c4_isp_vfce_params *vfce);
void c4_isp_vfce_cfg_yuv420_comp(struct c4_isp_device *isp,
				 struct c4_isp_vfce_params *vfce);
void c4_isp_vfce_cfg_wmif_uncomp(struct c4_isp_device *isp,
				 struct c4_isp_vfce_params *vfce,
				 enum c4_isp_planes plane);
void c4_isp_vfce_cfg_wmif_buff(struct c4_isp_device *isp,
			       struct c4_isp_vfce_params *vfce);
void c4_isp_vfce_cfg_chnl_buff(struct c4_isp_device *isp,
			       struct c4_isp_vfce_params *vfce);

void c4_isp_vfcd_cfg_raw_decomp(struct c4_isp_device *isp,
				struct c4_isp_vfcd_params *vfcd);
void c4_isp_vfcd_cfg_yuv420_decomp(struct c4_isp_device *isp,
				   struct c4_isp_vfcd_params *vfcd);
void c4_isp_vfcd_cfg_chnl_buff(struct c4_isp_device *isp,
			       struct c4_isp_vfcd_params *vfcd);
void c4_isp_vfcd_cfg_rmif_buff(struct c4_isp_device *isp,
			       struct c4_isp_vfcd_params *vfcd);
void c4_isp_vfcd_cfg_raw_rmif(struct c4_isp_device *isp,
			      struct c4_isp_vfcd_params *vfcd);
void c4_isp_vfcd_cfg_nv12_rmif(struct c4_isp_device *isp,
			       struct c4_isp_vfcd_params *vfcd);

void c4_isp_rdma_init_config(struct c4_isp_device *isp);
void c4_isp_rdma_deinit_config(struct c4_isp_device *isp);
int c4_isp_rdma_manual_start(struct c4_isp_device *isp,
			     struct c4_isp_data_buffer *buff, u16 cnt);
void c4_isp_rdma_auto_start(struct c4_isp_device *isp,
			   struct c4_isp_data_buffer *buff, u16 cnt);
void c4_ipp_rdma_mutex_lock(struct c4_isp_device *isp, bool lock);
void c4_ipp_rdma_runtime_mutex_lock(struct c4_isp_device *isp, bool lock);
int c4_ipp_rdma_runtime_mutex_trylock_time(struct c4_isp_device *isp,
					   unsigned long timeout_ms);
void c4_ipp_rdma_work_flag(struct c4_isp_device *isp, bool work);
void c4_ipp_rdma_start_count(struct c4_isp_device *isp, bool inc);
void c4_isp_base_rdma_set_lut_sign(struct c4_isp_device *isp, u32 reg, u16 status);

#endif
