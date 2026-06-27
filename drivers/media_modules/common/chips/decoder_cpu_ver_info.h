/*
 * Copyright (C) 2017 Amlogic, Inc. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * Description:
 */
#ifndef DECODER_CPU_VER_INFO_H
#define DECODER_CPU_VER_INFO_H
#include <linux/platform_device.h>
#include <linux/amlogic/media/registers/cpu_version.h>
#include "../register/register.h"
#include "../media_clock/clk/low_power_clk.h"
#include "chips.h"

/* majoy chip id define */
#define MAJOY_ID_MASK (0x000000ff)

#define DECODE_CPU_VER_ID_NODE_NAME "cpu_ver_name"
#define CODEC_DOS_DEV_ID_NODE_NAME  "vcodec_dos_dev"

enum AM_MESON_CPU_MAJOR_ID {
	AM_MESON_CPU_MAJOR_ID_M6	= 0x16,
	AM_MESON_CPU_MAJOR_ID_M6TV	= 0x17,
	AM_MESON_CPU_MAJOR_ID_M6TVL	= 0x18,
	AM_MESON_CPU_MAJOR_ID_M8	= 0x19,
	AM_MESON_CPU_MAJOR_ID_MTVD	= 0x1A,
	AM_MESON_CPU_MAJOR_ID_M8B	= 0x1B,
	AM_MESON_CPU_MAJOR_ID_MG9TV	= 0x1C,
	AM_MESON_CPU_MAJOR_ID_M8M2	= 0x1D,
	AM_MESON_CPU_MAJOR_ID_UNUSE	= 0x1E,
	AM_MESON_CPU_MAJOR_ID_GXBB	= 0x1F,
	AM_MESON_CPU_MAJOR_ID_GXTVBB	= 0x20,
	AM_MESON_CPU_MAJOR_ID_GXL	= 0x21,
	AM_MESON_CPU_MAJOR_ID_GXM	= 0x22,
	AM_MESON_CPU_MAJOR_ID_TXL	= 0x23,
	AM_MESON_CPU_MAJOR_ID_TXLX	= 0x24,
	AM_MESON_CPU_MAJOR_ID_AXG	= 0x25,
	AM_MESON_CPU_MAJOR_ID_GXLX	= 0x26,
	AM_MESON_CPU_MAJOR_ID_TXHD	= 0x27,
	AM_MESON_CPU_MAJOR_ID_G12A	= 0x28,
	AM_MESON_CPU_MAJOR_ID_G12B	= 0x29,
	AM_MESON_CPU_MAJOR_ID_GXLX2	= 0x2a,
	AM_MESON_CPU_MAJOR_ID_SM1	= 0x2b,
	AM_MESON_CPU_MAJOR_ID_A1	= 0x2c,
	AM_MESON_CPU_MAJOR_ID_RES_0x2d,
	AM_MESON_CPU_MAJOR_ID_TL1	= 0x2e,
	AM_MESON_CPU_MAJOR_ID_TM2	= 0x2f,
	AM_MESON_CPU_MAJOR_ID_C1	= 0x30,
	AM_MESON_CPU_MAJOR_ID_RES_0x31,
	AM_MESON_CPU_MAJOR_ID_SC2	= 0x32,
	AM_MESON_CPU_MAJOR_ID_C2	= 0x33,
	AM_MESON_CPU_MAJOR_ID_T5	= 0x34,
	AM_MESON_CPU_MAJOR_ID_T5D	= 0x35,
	AM_MESON_CPU_MAJOR_ID_T7	= 0x36,
	AM_MESON_CPU_MAJOR_ID_S4	= 0x37,
	AM_MESON_CPU_MAJOR_ID_T3	= 0x38,
	AM_MESON_CPU_MAJOR_ID_P1	= 0x39,
	AM_MESON_CPU_MAJOR_ID_S4D	= 0x3a,
	AM_MESON_CPU_MAJOR_ID_T5W	= 0x3b,
	AM_MESON_CPU_MAJOR_ID_C3	= 0x3c,
	AM_MESON_CPU_MAJOR_ID_S5	= 0x3e,
	AM_MESON_CPU_MAJOR_ID_GXLX3	= 0x3f,
	AM_MESON_CPU_MAJOR_ID_T5M	= 0x41,
	AM_MESON_CPU_MAJOR_ID_T3X	= 0x42,
	AM_MESON_CPU_MAJOR_ID_T6W	= 0x43,
	AM_MESON_CPU_MAJOR_ID_TXHD2	= 0x44,
	AM_MESON_CPU_MAJOR_ID_S1A	= 0x45,
	AM_MESON_CPU_MAJOR_ID_S7	= 0x46,
	AM_MESON_CPU_MAJOR_ID_S7D	= 0x47,
	AM_MESON_CPU_MAJOR_ID_S6	= 0x48,
	AM_MESON_CPU_MAJOR_ID_T6D	= 0x49,
	AM_MESON_CPU_MAJOR_ID_GXLX4	= 0x4a,
	AM_MESON_CPU_MAJOR_ID_T6X	= 0x4b,
	AM_MESON_CPU_MAJOR_ID_RES_0x4c,
	AM_MESON_CPU_MAJOR_ID_A9	= 0x4d,
	AM_MESON_CPU_MAJOR_ID_C5	= 0x4e,
	AM_MESON_CPU_MAJOR_ID_MAX,
};

/* chips sub id define */
#define CHIP_REVA 0x0
#define CHIP_REVB 0x1
#define CHIP_REVC 0x2
#define CHIP_REVX 0x10

#define REVB_MASK (CHIP_REVB << 8)
#define REVC_MASK (CHIP_REVC << 8)
#define REVX_MASK (CHIP_REVX << 8)

#define MAJOR_ID_MASK 0xFF
#define SUB_ID_MASK (REVB_MASK | REVC_MASK | REVX_MASK)

#define AM_MESON_CPU_MINOR_ID_REVB_G12B  (REVB_MASK | AM_MESON_CPU_MAJOR_ID_G12B)
#define AM_MESON_CPU_MINOR_ID_REVB_TM2   (REVB_MASK | AM_MESON_CPU_MAJOR_ID_TM2)
#define AM_MESON_CPU_MINOR_ID_S4_S805X2  (REVX_MASK | AM_MESON_CPU_MAJOR_ID_S4)
#define AM_MESON_CPU_MINOR_ID_T7C        (REVC_MASK | AM_MESON_CPU_MAJOR_ID_T7)
#define AM_MESON_CPU_MINOR_ID_S7_S805X3  (REVX_MASK | AM_MESON_CPU_MAJOR_ID_S7)

/* for dos_of_dev_s max resolution define */
#define RESOLUTION_1080P  (1920 * 1088)
#define RESOLUTION_4K     (4096 * 2304)  //(4302 * 2176)  //4k
#define RESOLUTION_8K     (8192 * 4608)  //(8192 * 4352)  //8k
#define RANGE_IN(min, max, val) (((val) > (min)) && ((val) <= (max)))

#define MAX_SIZE_8K (8192 * 4608)
#define MAX_SIZE_4K (4096 * 2304)
#define MAX_SIZE_2K (1920 * 1088)

enum ResResult {
	RES_RET_NORMAL = 0,
	RES_RET_ABNORMAL = 1,
	RES_RET_OVERSIZE = 2
};

/* dos_bus_ctrl */
#define BUSCTL_DMC     (0)       /* dmc data channel ctrl*/
#define BUSCTL_VDEC    (BIT(0))  /* vdec wait dbus idle */
#define BUSCTL_HEVC_F  (BIT(1))  /* hevcf arbiter ctrl, or whole hevc ctrl when no hevcb */
#define BUSCTL_HEVC_B  (BIT(2))  /* hevcb arbiter ctrl */

#define BUSCTL_HEVC_ONLY (BUSCTL_HEVC_F)
#define BUSCTL_HEVC_FB   (BUSCTL_HEVC_F | BUSCTL_HEVC_B)

/* others */
/* t6d dos clk license bit */
#define OTP_LIC02 (0xfe440048)
#define T6D_LIC_DOS_HIGHER_SPEED_BIT  BIT(20)
#define S5_LIC_DOS_HIGHER_SPEED_BIT   BIT(21)

#define DOS_CLK_333M  (333)
#define DOS_CLK_500M  (500)
#define DOS_CLK_576M  (576)
#define DOS_CLK_666M  (667)
#define DOS_CLK_800M  (800)
#define DOS_CLK_840M  (840)
#define DOS_CLK_850M  (852)
#define DOS_CLK_1000M (1000)

/* dos hardware feature define. */
struct dos_of_dev_s {
	enum AM_MESON_CPU_MAJOR_ID chip_id;

	/* register*/
	reg_compat_func reg_compat;

	/* clock, Mhz. necessary!! */
	u32 max_vdec_clock;
	u32 max_hevcf_clock;
	u32 max_hevcb_clock;
	u32 max_hcodec_clock;
	bool hevc_clk_combine_flag;

	/* resolution. necessary!! */
	u32 fmt_support_flags;
	u32 dos_dw_capability;
	u32 vdec_max_resolution;	//just for h264
	u32 hevc_max_resolution;
	u32 vdec_fps_in_max_resolution;	//just for h264
	u32 hevc_fps_in_max_resolution;

	/* esparser */
	bool is_hw_parser_support;

	/* vdec */
	bool is_vdec_canvas_support;
	bool is_support_h264_mmu;
	bool is_mjpeg_endian_rematch;

	/* hevc */
	bool is_support_dual_core;
	bool is_support_p010;
	bool is_support_triple_write;
	bool is_support_rdma;
	bool is_support_mmu_copy;

	bool is_vp9_hw_adapt_prob;
	bool is_vdec_hevc_combine;  /* vdec merged in hevc */

	bool is_support_afgs;		/* film grain */

	bool is_support_path_monitor;    /* hevc path monitor */
	bool is_support_bandwidth_msr; /* bandwidth measure in path monitor */

	int hevc_stream_extra_shift;  /* extra shift bytes in hevc parser */

	bool is_support_34bit;   /* 34bit axi, 34bit addr, 16G addr */

	bool is_amrisc_imem_size_6k;

	struct profile_level_t profile_level_idc;

	/* low power ctrl */
	bool is_vcpu_clk_set;    		/* amrisc clk off in frame idle */

	struct low_power_ctrl_t *lpc;

	/* avbcd */
	bool is_support_avbc_wrapper;  /**/

	bool is_support_secure_remap;

	/* bus idle ctrl for reset */
	int dos_bus_ctrl;
	int dos_bus_idle_mask;  /* afifo idle mask */
	bool is_support_scatter_input;
};

/* export functions */
struct platform_device *initial_dos_device(void);

enum AM_MESON_CPU_MAJOR_ID get_cpu_major_id(void);

bool is_cpu_meson_revb(void);

bool is_cpu_tm2_revb(void);

int get_cpu_sub_id(void);

inline bool is_indep_fgs_buf(void);

bool is_cpu_s4_s805x2(void);

bool is_cpu_t7(void);
bool is_cpu_t7c(void);

bool is_cpu_s7(void);
bool is_cpu_s7_s805x3(void);

bool is_t6d_high_speed(void);

bool is_support_4k_h265(void);

inline bool is_support_new_dos_dev(void);

struct dos_of_dev_s *dos_dev_get(void);

inline bool is_core_vdec_fmt(int format);

inline bool is_core_hevc_fmt(int format);

inline bool is_hevc_align32(int blkmod);

inline bool is_di_postlink_enabled(void);

inline bool is_support_dpss_front_mode(void);

u32 vdec_width_align_force(u32 width, int blkmod);

/* clk get */
inline u32 vdec_max_clk_get(void);

inline u32 hevcf_max_clk_get(void);

inline u32 hevcb_max_clk_get(void);

inline u32 hcodec_max_clk_get(void);

inline bool is_hevc_clk_combined(void);

/* resolution check */
inline int vdec_is_support_4k(void);

inline int hevc_is_support_4k(void);

inline int hevc_is_support_8k(void);

inline bool is_oversize_vdec(unsigned int w, unsigned int h);

inline bool is_oversize_hevc(unsigned int w, unsigned int h);

inline u32 get_format_max_resolution(int format);

enum ResResult format_resolution_fatal_error(int format, int w, int h);

/* hardware features */
inline bool is_support_no_parser(void);

inline bool is_support_vdec_canvas(void);

inline bool is_support_dual_core(void);

inline bool is_support_p010_mode(void);

inline bool is_support_triple_write(void);

inline bool is_support_rdma(void);

inline bool is_support_path_monitor(void);

inline bool is_support_bandwidth_msr(void);

inline bool is_support_mmu_copy(void);

inline bool is_vdec_bus_ctrl(void);

inline bool is_hevc_bus_ctrl(void);

inline bool is_hevc_fb_bus_ctrl(void);

inline int get_hevc_bus_idle_mask(void);

inline bool is_support_format(int format);

inline int get_codec_support_level(int format);

inline int get_hevc_stream_extra_shift_bytes(void);

inline bool is_mjpeg_endian_rematch(void);

inline bool is_vcpu_clk_set(void);

struct low_power_ctrl_t *dos_low_power_ctrl_get(void);

inline bool is_vp9_adapt_prob_hw_mode(void);

inline bool is_support_34bit_mode(void);

inline bool is_vdec_hevc_combine(void);

inline bool is_need_fix_streambuf_rp(void);

inline bool is_support_avbc_wrapper(void);

inline bool is_support_hw_avbcd(void);

inline bool is_use_std_reset_if(void);

inline bool is_need_send_parser_cmd(void);

inline bool is_use_dcac_dma_hw(void);

inline bool is_use_ipp_dyn_cache(void);

inline bool is_amrisc_imem_size_6k(void);

inline bool is_support_axi_monitor(void);

inline u32 get_dos_dw_capability(void);

inline bool is_support_afgs(void);

inline bool is_support_secure_remap(void);

const char* get_vdec_max_resolution_str(void);

const char* get_hevc_max_resolution_str(void);

inline int get_vdec_fps_in_max_resolution(void);

inline int get_hevc_fps_in_max_resolution(void);

inline bool is_support_h264_mmu(void);

inline bool is_support_yuv_1_8_avbc(void);

inline bool is_support_yuv_only(int format);

void pr_dos_infos(void);

void dos_info_debug(void);

inline bool is_support_scatter_input(void);
#endif
