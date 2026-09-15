/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _DV_H_
#define _DV_H_


#include <linux/types.h>
#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/amvecm/amvecm.h>
#include <uapi/amlogic/amdv_ioc.h>

#define AMDV_OUTPUT_MODE_IPT			0
#define AMDV_OUTPUT_MODE_IPT_TUNNEL		1
#define AMDV_OUTPUT_MODE_HDR10			2
#define AMDV_OUTPUT_MODE_SDR10			3
#define AMDV_OUTPUT_MODE_SDR8			4
#define AMDV_OUTPUT_MODE_BYPASS			5

/* STB: if sink support DV, always output DV*/
/*		else always output SDR/HDR */
/* TV:  when source is DV, convert to SDR */
#define AMDV_FOLLOW_SINK		0

/* STB: output DV only if source is DV*/
/*		and sink support DV*/
/*		else always output SDR/HDR */
/* TV:  when source is DV or HDR, convert to SDR */
#define AMDV_FOLLOW_SOURCE		1

/* STB: always follow dolby_vision_mode */
/* TV:  if set dolby_vision_mode to SDR8,*/
/*		convert all format to SDR by TV core,*/
/*		else bypass Dolby Vision */
#define AMDV_FORCE_OUTPUT_MODE	2

#define MUTE_TYPE_NONE	0
#define MUTE_TYPE_YUV	1
#define MUTE_TYPE_RGB	2
#define MUTE_TYPE_IPT	3
struct vframe_s;
#define MD_BUF_SIZE 1024
#define COMP_BUF_SIZE 8196

#define DV_SEI 0x01000000
#define AV1_SEI 0x14000000 /*for both dv and hdr10plus*/
#define HDR10P 0x02000000

#define AMDV_UPDATE_OSD_MODE 0x00000001

#define MAX_ZERO_COUNT  40

enum py_level {
	PY_SIX_LEVEL = 0,
	PY_SEVEN_LEVEL = 1,
	PY_NO_LEVEL  = 2,
	PY_LEVEL_INVALID = 3
};

/*copy from dpss_intf.h*/
enum dolby_work_mode {
	DOLBY5_WRAP_BYPS          = 0,
	DOLBY5_CORE_BYPS          = 1,
	DOLBY5_VD1_MODE           = 2,
	DOLBY5_VD1_MODE_2PPC      = 3,//vd1 2ppc
	DOLBY5_VDIN_MODE          = 4,
	DOLBY5_VDIN_MODE_2PPC     = 5,//vdin 2ppc
	DOLBY5_DPSS_MODE          = 6,//serial mode
	DOLBY5_DPSS_MODE_2PPC     = 7,//serial mode 2ppc
	DOLBY5_DPSS_PRL_MODE      = 8,//parallel mode
	DOLBY5_DPSS_PRL_MODE_2PPC = 9,//parallel mode 2ppc
	DOLBY5_DPSS_DI_MODE       = 10,//serial mode
	DOLBY5_DPSS_DI_MODE_2PPC  = 11 //serial mode 2ppc
};

extern unsigned int debug_dolby;
extern struct apo_value_s apo_value;

struct dynamic_cfg_s {
	int update_flag;
	int ambient;
	int t_rearLum;
	int t_frontLux;
	int t_whiteX; // x * (1<<15) + 0.5
	int t_whiteY; // x * (1<<15) + 0.5
	int dark_detail;
	int precision_rendering_mode;
	int precision_rendering_strength; // x * (1<<15) + 0.5
	int global_dimming;
	int sv_on;
	int enable_l1l4_gen;
} __aligned(8);

struct composer_reg_ipcore {
	/* offset 0xc8 */
	u32 composer_mode;
	u32 vdr_resolution;
	u32 bit_depth;
	u32 coefficient_log2_denominator;
	u32 bl_num_pivots_y;
	u32 bl_pivot[5];
	u32 bl_order;
	u32 bl_coefficient_y[8][3];
	u32 el_nlq_offset_y;
	u32 el_coefficient_y[3];
	u32 mapping_idc_u;
	u32 bl_num_pivots_u;
	u32 bl_pivot_u[3];
	u32 bl_order_u;
	u32 bl_coefficient_u[4][3];
	u32 mmr_coefficient_u[22][2];
	u32 mmr_order_u;
	u32 el_nlq_offset_u;
	u32 el_coefficient_u[3];
	u32 mapping_idc_v;
	u32 bl_num_pivots_v;
	u32 bl_pivot_v[3];
	u32 bl_order_v;
	u32 bl_coefficient_v[4][3];
	u32 mmr_coefficient_v[22][2];
	u32 mmr_order_v;
	u32 el_nlq_off_v;
	u32 el_coefficient_v[3];
};

struct dm_reg_ipcore1 {
	u32 s_range;
	u32 s_range_inverse;
	u32 frame_fmt1;
	u32 frame_fmt2;
	u32 frame_pixel_def;
	u32 y2rgb_coeff1;
	u32 y2rgb_coeff2;
	u32 y2rgb_coeff3;
	u32 y2rgb_coeff4;
	u32 y2rgb_coeff5;
	u32 y2rgb_off1;
	u32 y2rgb_off2;
	u32 y2rgb_off3;
	u32 eotf;
	u32 a2b_coeff1;
	u32 a2b_coeff2;
	u32 a2b_coeff3;
	u32 a2b_coeff4;
	u32 a2b_coeff5;
	u32 c2d_coeff1;
	u32 c2d_coeff2;
	u32 c2d_coeff3;
	u32 c2d_coeff4;
	u32 c2d_coeff5;
	u32 c2d_off;
	u32 active_left_top;
	u32 active_bottom_right;
};

/*dm luts for core1 and core2 */
struct dm_lut_ipcore {
	u32 tm_lut_i[64 * 4];
	u32 tm_lut_s[64 * 4];
	u32 sm_lut_i[64 * 4];
	u32 sm_lut_s[64 * 4];
	u32 g_2_l[256];
};

enum OSD_INDEX {
	OSD1_INDEX = 0,
	OSD2_INDEX = 1,
	OSD3_INDEX = 2,
	OSD4_INDEX = 3,
	OSD_MAX_INDEX = 4
};

enum vd_module_type_e {
	module_dpss = 0,
	module_vc = 1,
	module_amvideo = 2,
	module_amdv = 3
};

struct apo_value_s {
	s16 content_type;
	s16 white_point;
	s16 L11_byte2;
	s16 L11_byte3;
};

struct dpss_info_s {
	u32 slice_num;
	u32 pad_mode;//*0:nonr+noaa;1:no_nr+aa;2:nr+no_aa;3:nr+aa*/
	u32 frm_hsize_sel;
	u32 vds_4k1k_en;
	u32 real_h;
	u32 real_v;
	bool tbc_mode;
	bool direct_mode;
	bool dct_ahead_dv_mode;//dct+dv mode
};

void enable_amdv(int enable);
bool is_amdv_enable(void);
bool is_amdv_dpss_path(void);
bool is_amdv_on(void);
bool is_amdv_video_on(void);
bool is_amdv_graphic_on(void);
bool is_amdv_graphic_on_osd3(void);
bool for_amdv_certification(void);
void set_amdv_ll_policy(u32 policy);
void set_amdv_enable(bool enable);
void set_amdv_mode(int mode);
int get_amdv_mode(void);
int get_amdv_force_mode(void);
int get_amdv_target_mode(void);
void amdv_set_toggle_flag(int flag);
int amdv_wait_metadata(struct vframe_s *vf, enum vd_path_e vd_path);
int amdv_pop_metadata(void);
int amdv_update_metadata(struct vframe_s *vf, enum vd_path_e vd_path, bool drop_flag);
int amdolby_vision_process
	(struct vframe_s *vf, u32 display_size,
	 struct vframe_s *vf_2, u32 display_size_2,
	 u8 toggle_mode_1, u8 toggle_mode_2, u8 pps_state);
void amdv_init_receiver(void *pdev);
void amdv_vf_put(struct vframe_s *vf);
struct vframe_s *amdv_vf_peek_el(struct vframe_s *vf);
void amdv_dump_setting(int debug_flag);
void amdv_dump_struct(void);
void enable_osd_path(int on, int shadow_mode);
void tv_amdv_config(int config);
void amdv_update_pq_config
	(char *pq_config_buf);
int amdv_update_last_setting(void);
int amdv_update_setting(bool update_top1, bool update_top2);
bool is_amdv_stb_mode(void);
bool is_aml_tvmode(void);
void amdv_crc_clear(int flag);
char *amdv_get_crc(u32 *len);
void amdv_insert_crc(bool print);
int amdv_check_format(struct vframe_s *vf);
void tv_amdv_dma_table_modify
	(u32 tbl_id, uint64_t value);
void tv_amdv_efuse_info(void);
int amdv_parse_metadata
	(struct vframe_s *vf, enum vd_path_e vd_path, u8 toggle_mode,
	 bool bypass_release, bool drop_flag);
void amdv_update_vsvdb_config
	(char *vsvdb_buf, u32 tbl_size);
void tv_amdv_el_info(void);

int enable_rgb_to_yuv_matrix_for_dvll
	(s32 on, uint32_t *coeff_orig, uint32_t bits);

int is_amdv_frame(struct vframe_s *vf);
void update_graphic_width_height(unsigned int width,
	unsigned int height, enum OSD_INDEX index);
int get_amdv_policy(void);
void set_amdv_policy(int policy);
int get_amdv_ll_policy(void);
int get_amdv_src_format(enum vd_path_e vd_path, struct vframe_s *vf);
bool is_amdv_el_disable(void);
bool is_dovi_dual_layer_frame(struct vframe_s *vf);
void amdv_set_provider(char *prov_name, enum vd_path_e vd_layer);
int amdv_check_mvc(struct vframe_s *vf);
bool for_amdv_video_effect(void);
int get_amdv_hdr_policy(struct vframe_s *vf);
int get_dv_support_info(void);
void dv_vf_light_reg_provider(void);
void dv_vf_light_unreg_provider(void);
void amdv_update_backlight(void);
int amdv_update_src_format(struct vframe_s *vf, u8 toggle_mode, enum vd_path_e vd_path);
void update_graphic_status(void);
int parse_sei_and_meta_ext
	(struct vframe_s *vf,
	 char *aux_buf,
	 int aux_size,
	 int *total_comp_size,
	 int *total_md_size,
	 void *fmt,
	 int *ret_flags,
	 char *md_buf,
	 char *comp_buf);
bool is_dv_control_backlight(void);
bool get_force_bypass_from_prebld_to_vadj1(void);
void update_dvcore2_timing(u32 *hsize, u32 *vsize);
int dv_inst_map(int *inst);
void dv_inst_unmap(int inst);
bool is_hdmi_ll_as_hdr10(void);
bool is_multi_dv_mode(void);
bool support_multi_core1(void);
bool support_8k_amdv(void);
bool is_aml_hw5(void);
void print_dv_ro(void);
u32 get_top1_onoff(void);
int amdolby_vision_process_hw5(struct vframe_s *vf_top1,
			 struct vframe_s *vf_top2, u32 display_size,
			 u8 toggle_mode);
int amdv_parse_metadata_hw5_top1(struct vframe_s *vf);
bool get_idk_need_pps(void);
int get_amdv_apo_enable(void);
void set_amdv_apo_enable(bool enable);
void amdv_set_pic_mode_id(int mode);
void amdv_set_dark_detail(int dark_detail);
void amdv_set_light_sense(struct light_sensor_s light_sensor);
void amdv_get_cfg_support(struct dv_cfg_support_s *dv_cfg_support);
void amdv_set_precision_detail_bypass(int bypass_pd);
void amdv_set_config_data(struct dv_config_data_s *config_data);

u32 *get_core2_lut(void);
void init_prm_dolby(struct dpss_info_s *dpss_info);
void update_dd_dpss_info(struct dpss_info_s *dpss_info);
void force_top1_done(void);

void update_dd_mode(enum dolby_work_mode mode);
bool get_dd_mode_update_status(void);
u32 get_hw5_status(struct vframe_s *vf);
u8 get_dd_align_count(void);
int amdv_notifier_call_chain(unsigned long val, void *v);
int register_osd_func(int (*get_osd_enable_status)(u32 index));
void amdv_mem_alloc_control(enum vd_module_type_e type, int enable);
int get_target_pic_mode(void);
int get_pic_mode(void);
void update_target_pic_mode(void);
void amdv_set_cur_render_vf_backlight(struct vframe_s *vf);
#endif
