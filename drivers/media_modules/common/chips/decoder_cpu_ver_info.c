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
#include <linux/kernel.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/platform_device.h>
#include <linux/of_device.h>
#include <linux/mod_devicetable.h>
#include <linux/of_platform.h>
#include <linux/of.h>
#include <linux/amlogic/media/registers/cpu_version.h>
#include "decoder_cpu_ver_info.h"
#include "../register/register.h"
#include "../media_utils/media_kernel_version.h"
#include "chips.h"
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/di/di.h>

#define AM_SUCCESS 0
#define MAJOR_ID_START AM_MESON_CPU_MAJOR_ID_M6

static enum AM_MESON_CPU_MAJOR_ID cpu_ver_id = AM_MESON_CPU_MAJOR_ID_MAX;

static int cpu_sub_id = 0;

static bool codec_dos_dev = 0;		//to compat old dts

static struct dos_of_dev_s *platform_dos_dev = NULL;

static struct dos_of_dev_s dos_dev_data[AM_MESON_CPU_MAJOR_ID_MAX - MAJOR_ID_START] = {
	[AM_MESON_CPU_MAJOR_ID_M8B - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_M8B,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = false,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_1080P,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC | FMT_AVBCD,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_GXL - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_GXL,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC | FMT_VP9 | FMT_AVBCD,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_G12A - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_G12A,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,	//hevcb clk must be same with hevcf in g12a
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_G12B - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_G12B,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,
		.hevc_clk_combine_flag	= false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu	= true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_GXLX2 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_GXLX2,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,
		.hevc_clk_combine_flag	= false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu	= true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_SM1 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_SM1,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,  //support 8kp24
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 24,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_TL1 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_TL1,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K, //support 8kp24
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 24,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_TM2 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_TM2,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 24,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_C1 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_C1,
		.reg_compat = NULL,
		.is_vdec_canvas_support = true,
		.fmt_support_flags = FMT_JPEG_ENC,
	},


	[AM_MESON_CPU_MAJOR_ID_SC2 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_SC2,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_T5 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T5,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K, //unsupport vp9 & av1
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC | FMT_AVS2 | FMT_AVBCD,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_T5D - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T5D,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 667,
		.max_hevcb_clock = 667,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_1080P,	//unsupport 4k and avs2
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_T7 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T7,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_VDEC | BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (0xb << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 24,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4_8 |  AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_S4 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S4,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_T3 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T3,
		.reg_compat = t3_mm_registers_compat,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_rdma     = true,
		.is_support_mmu_copy = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_VDEC | BUSCTL_HEVC_FB,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,	//8kp30, rdma, mmu copy
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 30,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4_8 | AVBC_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_S4D - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S4D,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_T5W - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T5W,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_S5 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S5,
		.reg_compat = s5_mm_registers_compat,	//register compact
		.max_vdec_clock        = 800,
		.max_hevcf_clock       = 800,
		.max_hevcb_clock       = 800,
		.hevc_clk_combine_flag = true,
		.is_hw_parser_support  = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu   = true,
		.is_support_dual_core  = true,
		.is_mjpeg_endian_rematch = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.hevc_stream_extra_shift = 8,
		.dos_bus_ctrl = BUSCTL_VDEC | BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (0x31 << 26),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1_AVS3,
		.is_amrisc_imem_size_6k = true,
		.dos_dw_capability = YUV_1_2_4_8 | AVBC_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_T5M - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T5M,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_VDEC | BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	[AM_MESON_CPU_MAJOR_ID_T3X - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T3X,
		.reg_compat = s5_mm_registers_compat,	//register compact
		.max_vdec_clock        = 800,
		.max_hevcf_clock       = 800,
		.max_hevcb_clock       = 800,
		.hevc_clk_combine_flag = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_rdma     = true,
		.is_mjpeg_endian_rematch = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_triple_write = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.hevc_stream_extra_shift = 8,
		.dos_bus_ctrl = BUSCTL_VDEC | BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (0xb << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 30,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1_AVS3,
		.dos_dw_capability = YUV_1_2_4_8 | AVBC_1_2_4 | P010_1_2_4_8,
	},

	[AM_MESON_CPU_MAJOR_ID_TXHD2 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_TXHD2,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 500,
		.max_hevcb_clock = 500,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_4K,	//unsupport avs2,av1
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 30,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC | FMT_VP9 | FMT_AVBCD,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_S1A - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S1A,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 500,
		.max_hevcb_clock = 500,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = false,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_1080P,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_HEVC | FMT_H264 | FMT_MPEG2 | FMT_MPEG4 | FMT_VC1 | FMT_AVBCD,
	},

	[AM_MESON_CPU_MAJOR_ID_S7 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S7,
		.reg_compat = s7_mm_registers_compat,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_NO_AVS | FMT_HEVC_VP9_AV1,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_S7D - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S7D,
		.reg_compat = s7_mm_registers_compat,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.max_hcodec_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_S6 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_S6,
		.reg_compat = s6_mm_registers_compat,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_rdma     = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.is_support_bandwidth_msr = true,
		.is_support_avbc_wrapper = true,
		.hevc_stream_extra_shift = 8,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (0xf << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 120,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1_AVS3 | FMT_H266,
		.is_support_34bit = true,
		.is_amrisc_imem_size_6k = true,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_T6D - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T6D,
		.reg_compat = NULL,
		/* 576M or 667M*/
		.max_vdec_clock  = 576,
		.max_hevcf_clock = 576,
		.max_hevcb_clock = 576,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.hevc_stream_extra_shift = 8,
		.is_vdec_hevc_combine = true,
		.is_support_bandwidth_msr = false,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (3 << 27),
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_1080P,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AV1,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_GXLX4 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_GXLX4,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.hevc_stream_extra_shift = 8,
		.is_vdec_hevc_combine = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (3 << 26),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC | FMT_AVS2,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4,
	},

	[AM_MESON_CPU_MAJOR_ID_T6W - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T6W,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.is_vdec_hevc_combine = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (7 << 25) | (1 << 30),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1_AVS3 | FMT_H266,
		.is_support_34bit = true,
		.is_amrisc_imem_size_6k = true,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4 | AV1_H266_YUV_ONLY,
	},

	[AM_MESON_CPU_MAJOR_ID_T6X - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_T6X,
		.reg_compat = NULL,
		.max_vdec_clock  = DOS_CLK_840M,
		.max_hevcf_clock = DOS_CLK_840M,
		.max_hevcb_clock = DOS_CLK_840M,
		.hevc_clk_combine_flag  = true,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.is_vdec_hevc_combine = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (7 << 25) | (1 << 30),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 75,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1_AVS3 | FMT_H266,
		.is_support_34bit = true,
		.is_amrisc_imem_size_6k = true,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4 | AV1_H266_YUV_ONLY,
	},

	[AM_MESON_CPU_MAJOR_ID_A9 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_A9,
		.reg_compat = NULL,
		.max_vdec_clock  = DOS_CLK_850M,
		.max_hevcf_clock = DOS_CLK_850M,
		.max_hevcb_clock = DOS_CLK_850M,
		.hevc_clk_combine_flag  = true,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.is_vdec_hevc_combine = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (1 << 29),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 60,
		.hevc_fps_in_max_resolution = 120,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1_AVS3,
		.is_support_34bit = true,
		.is_amrisc_imem_size_6k = true,
		.is_support_afgs = true,
		.is_support_secure_remap = true,
		.is_support_scatter_input = true,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4 | AV1_YUV_ONLY,
	},

	[AM_MESON_CPU_MAJOR_ID_C5 - MAJOR_ID_START] = {
		.chip_id = AM_MESON_CPU_MAJOR_ID_C5,
		.reg_compat = NULL,
		.max_vdec_clock  = DOS_CLK_666M,
		.max_hevcf_clock = DOS_CLK_666M,
		.max_hevcb_clock = DOS_CLK_666M,
		.hevc_clk_combine_flag  = true,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_support_p010 = true,
		.is_support_path_monitor = true,
		.is_vdec_hevc_combine = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_FB,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 30,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC | FMT_AVBCD,
		.is_support_34bit = true,
		.dos_dw_capability = YUV_1_2_4 | P010_1_2_4,
	},
};

/* sub id features */
static struct dos_of_dev_s dos_dev_sub_table[] = {
	{	/* g12b revb */
		.chip_id = AM_MESON_CPU_MINOR_ID_REVB_G12B,
		.reg_compat = NULL,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,	//g12b revb hevc clk support 800mhz
		.hevc_clk_combine_flag	= true,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu	= true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_4K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 60,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2,
		.dos_dw_capability = YUV_1_2_4,
	},

	{	/* tm2 revb */
		.chip_id = AM_MESON_CPU_MINOR_ID_REVB_TM2,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = true,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_avbc_wrapper = true,
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 24,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	{
		.chip_id = AM_MESON_CPU_MINOR_ID_S4_S805X2,
		.reg_compat = NULL,
		.max_vdec_clock        = 500,
		.max_hevcf_clock       = 500,
		.max_hevcb_clock       = 500,
		.hevc_clk_combine_flag = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = false,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_1080P,
		.vdec_fps_in_max_resolution = 120,
		.hevc_fps_in_max_resolution = 120,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	{
		.chip_id = AM_MESON_CPU_MINOR_ID_T7C,
		.reg_compat = NULL,
		.max_vdec_clock  = 800,
		.max_hevcf_clock = 800,
		.max_hevcb_clock = 800,
		.hevc_clk_combine_flag  = false,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_VDEC | BUSCTL_HEVC_FB,
		.dos_bus_idle_mask = (0xb << 28),
		.vdec_max_resolution = RESOLUTION_4K,
		.hevc_max_resolution = RESOLUTION_8K,  //fixed endian issue
		.vdec_fps_in_max_resolution = 30,
		.hevc_fps_in_max_resolution = 24,
		.fmt_support_flags = FMT_VDEC_ALL | FMT_HEVC_VP9_AVS2_AV1,
		.dos_dw_capability = YUV_1_2_4 | AVBC_1_1,
	},

	{
		.chip_id = AM_MESON_CPU_MINOR_ID_S7_S805X3,
		.reg_compat = s7_mm_registers_compat,
		.max_vdec_clock  = 667,
		.max_hevcf_clock = 500,
		.max_hevcb_clock = 500,
		.hevc_clk_combine_flag  = true,
		.is_hw_parser_support   = false,
		.is_vdec_canvas_support = true,
		.is_support_h264_mmu    = true,
		.is_support_dual_core = false,
		.is_mjpeg_endian_rematch = true,
		.is_vcpu_clk_set = true,
		.is_vp9_hw_adapt_prob = true,
		.is_support_path_monitor = true,
		.is_support_avbc_wrapper = true,
		.dos_bus_ctrl = BUSCTL_HEVC_ONLY,
		.dos_bus_idle_mask = (1 << 28),
		.vdec_max_resolution = RESOLUTION_1080P,
		.hevc_max_resolution = RESOLUTION_1080P,
		.vdec_fps_in_max_resolution = 120,
		.hevc_fps_in_max_resolution = 120,
		.fmt_support_flags = FMT_VDEC_NO_AVS | FMT_HEVC_VP9_AV1,
		.dos_dw_capability = YUV_1_2_4,
	},
};

/* dos device match table */
static const struct of_device_id cpu_ver_of_match[] = {
	{
		.compatible = "amlogic, cpu-major-id-axg",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_AXG - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-g12a",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_G12A - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-gxl",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_GXL - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-gxm",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_GXM - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-txl",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_TXL - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-txlx",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_TXLX - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-sm1",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_SM1 - MAJOR_ID_START],
	},

	{
		.compatible = "amlogic, cpu-major-id-tl1",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_TL1 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-tm2",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_TM2 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-c1",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_C1 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-sc2",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_SC2 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t5",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T5 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t5d",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T5D - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t7",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T7 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s4",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S4 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t3",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T3 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-p1",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_P1 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s4d",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S4D - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t5w",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T5W - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s5",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S5 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t5m",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T5M - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t3x",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T3X - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-txhd2",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_TXHD2 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s1a",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S1A - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s7",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S7 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s7d",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S7D - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-s6",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_S6 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t6d",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T6D - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-gxlx4",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_GXLX4 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t6w",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T6W - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-t6x",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_T6X - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-a9",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_A9 - MAJOR_ID_START],
	},
	{
		.compatible = "amlogic, cpu-major-id-c5",
		.data = &dos_dev_data[AM_MESON_CPU_MAJOR_ID_C5 - MAJOR_ID_START],
	},
	{},
};

static const struct of_device_id cpu_sub_id_of_match[] = {
	{
		.compatible = "amlogic, cpu-major-id-g12b-b",
		.data = &dos_dev_sub_table[0],
	},
	{
		.compatible = "amlogic, cpu-major-id-tm2-b",
		.data = &dos_dev_sub_table[1],
	},
	{
		.compatible = "amlogic, cpu-major-id-s4-805x2",
		.data = &dos_dev_sub_table[2],
	},
	{
		.compatible = "amlogic, cpu-major-id-t7c",
		.data = &dos_dev_sub_table[3],
	},
	{
		.compatible = "amlogic, cpu-major-id-s7-805x3",
		.data = &dos_dev_sub_table[4],
	},
	{}
};

static struct platform_device *get_dos_dev_from_dtb(void)
{
	struct device_node *pnode = NULL;

	pnode = of_find_node_by_name(NULL, CODEC_DOS_DEV_ID_NODE_NAME);
	if (pnode == NULL) {
		codec_dos_dev = false;
		pnode = of_find_node_by_name(NULL, DECODE_CPU_VER_ID_NODE_NAME);
		if (pnode == NULL) {
			pr_err("No find node.\n");
			return NULL;
		}
	} else {
		codec_dos_dev = true;
	}

	return of_find_device_by_node(pnode);
}

static struct dos_of_dev_s * get_dos_of_dev_data(struct platform_device *pdev)
{
	const struct of_device_id *pmatch = NULL;

	if (pdev == NULL)
		return NULL;

	pmatch = of_match_device(cpu_ver_of_match, &pdev->dev);
	if (NULL == pmatch) {
		pmatch = of_match_device(cpu_sub_id_of_match, &pdev->dev);
		if (NULL == pmatch) {
			pr_err("No find of_match_device\n");
			return NULL;
		}
	}

	return (struct dos_of_dev_s *)pmatch->data;
}

/* dos to get platform data */
static int dos_device_search_data(int id, int sub_id)
{
	int i, j;
	int sub_dev_id;

	for (i = 0; i < ARRAY_SIZE(dos_dev_data); i++) {
		if (id == dos_dev_data[i].chip_id) {
			platform_dos_dev = &dos_dev_data[i];
			pr_info("%s, get major %d dos dev data success\n", __func__, i);

			if (sub_id) {
				for (j = 0; j < ARRAY_SIZE(dos_dev_sub_table); j++) {
					if (id == (dos_dev_sub_table[j].chip_id & MAJOR_ID_MASK)) {
						sub_dev_id = (dos_dev_sub_table[j].chip_id & SUB_ID_MASK) >> 8;
						if (sub_id == sub_dev_id) {
							platform_dos_dev = &dos_dev_sub_table[j];
							pr_info("%s, get sub %d dos dev data success\n", __func__, j);
						}
					}
				}
			}
		}
	}
	if (platform_dos_dev)
		return 0;
	else
		return -ENODEV;
}

static void dos_platform_ext_setup(struct dos_of_dev_s *dos)
{
	void __iomem *reg;
	int lic, package;

	if (!dos)
		return;

	if (dos->chip_id == AM_MESON_CPU_MAJOR_ID_T6D) {
		package = get_meson_cpu_version(MESON_CPU_VERSION_LVL_PACK);
		if (package == 2) {
			dos->max_vdec_clock = DOS_CLK_666M;
			dos->max_hevcf_clock = DOS_CLK_666M;
			dos->max_hevcb_clock = DOS_CLK_666M;
			return;
		}

		reg = ioremap(OTP_LIC02, sizeof(unsigned int));
		if (!reg) {
			pr_err("%s, t6d lic reg ioremap failed\n", __func__);
			return;
		}
		lic = readl(reg);
		if (lic & T6D_LIC_DOS_HIGHER_SPEED_BIT) {
			dos->max_vdec_clock = DOS_CLK_666M;
			dos->max_hevcf_clock = DOS_CLK_666M;
			dos->max_hevcb_clock = DOS_CLK_666M;
		}
		iounmap(reg);
	}


	if (dos->chip_id == AM_MESON_CPU_MAJOR_ID_S5) {
		reg = ioremap(OTP_LIC02, sizeof(unsigned int));
		if (!reg) {
			pr_err("%s, s5 lic reg ioremap failed\n", __func__);
			return;
		}
		lic = readl(reg);
		if (lic & S5_LIC_DOS_HIGHER_SPEED_BIT) {
			dos->max_hevcf_clock = DOS_CLK_1000M;
			dos->max_hevcb_clock = DOS_CLK_1000M;
		}
		iounmap(reg);
	}
}

struct platform_device *initial_dos_device(void)
{
	struct platform_device *pdev = NULL;
	struct dos_of_dev_s *of_dev_data;

	pdev = get_dos_dev_from_dtb();

	of_dev_data = get_dos_of_dev_data(pdev);

	if (of_dev_data) {
		cpu_ver_id = of_dev_data->chip_id & MAJOY_ID_MASK;
		cpu_sub_id = (of_dev_data->chip_id & SUB_ID_MASK) >> 8;
		platform_dos_dev = of_dev_data;
	} else {
		cpu_ver_id = (enum AM_MESON_CPU_MAJOR_ID)get_cpu_type();
		cpu_sub_id = is_meson_rev_b() ? CHIP_REVB :
					(is_meson_rev_c() ? CHIP_REVC : CHIP_REVA);

		pr_info("get dos dev failed, id %d(%d), try to search\n",
			cpu_ver_id, cpu_sub_id);

		if (dos_device_search_data(cpu_ver_id, cpu_sub_id) < 0) {
			pr_err("get dos device failed, dos maybe out of work\n");
			//return NULL;
		}
		of_dev_data = platform_dos_dev;
	}
	if ((cpu_ver_id == AM_MESON_CPU_MAJOR_ID_G12B) &&
		(cpu_sub_id == CHIP_REVB))
		cpu_ver_id = AM_MESON_CPU_MAJOR_ID_TL1;

	if (of_dev_data) {
		vcodec_profile_level_init(&of_dev_data->profile_level_idc);

		if (pdev)
			dos_register_probe(pdev, of_dev_data->reg_compat);
	}

	dos_platform_ext_setup(of_dev_data);

	of_dev_data->lpc = dos_low_power_ctrl_init();

	pr_info("initial_dos_device end, chip %d(%d)\n",
		cpu_ver_id, cpu_sub_id);

	return pdev;
}
EXPORT_SYMBOL(initial_dos_device);

enum AM_MESON_CPU_MAJOR_ID get_cpu_major_id(void)
{
	if (AM_MESON_CPU_MAJOR_ID_MAX == cpu_ver_id)
		initial_dos_device();

	return cpu_ver_id;
}
EXPORT_SYMBOL(get_cpu_major_id);

int get_cpu_sub_id(void)
{
	return cpu_sub_id;
}
EXPORT_SYMBOL(get_cpu_sub_id);

bool is_cpu_meson_revb(void)
{
	if (AM_MESON_CPU_MAJOR_ID_MAX == cpu_ver_id)
		initial_dos_device();

	return (cpu_sub_id == CHIP_REVB);
}
EXPORT_SYMBOL(is_cpu_meson_revb);

bool is_cpu_tm2_revb(void)
{
	return ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TM2)
		&& (is_cpu_meson_revb()));
}
EXPORT_SYMBOL(is_cpu_tm2_revb);

bool is_cpu_s4_s805x2(void)
{
	return ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S4)
		&& (get_cpu_sub_id() == CHIP_REVX));
}
EXPORT_SYMBOL(is_cpu_s4_s805x2);

bool is_cpu_t7(void)
{
	return ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T7)
		&& (get_cpu_sub_id() != CHIP_REVC));
}
EXPORT_SYMBOL(is_cpu_t7);

bool is_cpu_t7c(void)
{
	return ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T7)
		&& (get_cpu_sub_id() == CHIP_REVC));
}
EXPORT_SYMBOL(is_cpu_t7c);

bool is_cpu_s7(void)
{
	return ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S7)
		&& (get_cpu_sub_id() != CHIP_REVX));
}
EXPORT_SYMBOL(is_cpu_s7);

bool is_cpu_s7_s805x3(void)
{
	return ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S7)
		&& (get_cpu_sub_id() == CHIP_REVX));
}
EXPORT_SYMBOL(is_cpu_s7_s805x3);

bool is_t6d_high_speed(void)
{
	struct dos_of_dev_s *dos = dos_dev_get();

	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T6D) {
		if (dos->max_hevcf_clock == DOS_CLK_666M)
			return true;
	}
	return false;
}
EXPORT_SYMBOL(is_t6d_high_speed);

bool is_support_4k_h265(void)
{
	if (hevc_is_support_4k() || is_t6d_high_speed())
		return true;

	return false;
}
EXPORT_SYMBOL(is_support_4k_h265);

/* feature from dos dev functions
 * bit0: force support no_parser;
 * bit1: force support all video format;
 * bit2: force support resolution oversize;
 * bit3: force width align 64
 * bit4: force secure use legacy config
 */
#define FORCE_VDEC_NO_PARSER     BIT(0)
#define FORCE_VDEC_SUPPORT_FMT   BIT(1)
#define FORCE_VDEC_NO_OVERSIZE   BIT(2)
#define FORCE_VDEC_ALIGN64       BIT(3)
#define FORCE_VDEC_SECURE_LEGACY BIT(4)
extern u32 force_dos_support;

inline bool is_core_vdec_fmt(int format)
{
	switch (format) {
		case VFORMAT_MPEG12:
		case VFORMAT_MPEG4:
		case VFORMAT_H264:
		case VFORMAT_MJPEG:
		case VFORMAT_REAL:
		case VFORMAT_JPEG:
		case VFORMAT_VC1:
		case VFORMAT_AVS:
		case VFORMAT_YUV:
		case VFORMAT_H264MVC:
		case VFORMAT_H264_4K2K:
			return true;
		default:
			return false;
	}
}
EXPORT_SYMBOL(is_core_vdec_fmt);

inline bool is_core_hevc_fmt(int format)
{
	switch (format) {
		case VFORMAT_HEVC:
		case VFORMAT_AVS2:
		case VFORMAT_AV1:
		case VFORMAT_VP9:
		case VFORMAT_AVS3:
		case VFORMAT_H266:
		case VFORMAT_AVBCD:
			return true;
		default:
			return false;
	}
}
EXPORT_SYMBOL(is_core_hevc_fmt);

inline bool is_hevc_align32(int blkmod)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if (force_dos_support & FORCE_VDEC_ALIGN64)
		return false;

	if ((cpu_major_id == AM_MESON_CPU_MAJOR_ID_TXHD2) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_S1A) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_G12A))
		return true;

	return false;
}
EXPORT_SYMBOL(is_hevc_align32);

inline bool is_di_postlink_enabled(void)
{
	/*
	* DI post link attribute is configured in dts,
	* if it's enabled, also represents do not support DI front mode.
	*/
	return dim_get_post_link();
}
EXPORT_SYMBOL(is_di_postlink_enabled);

inline bool is_support_dpss_front_mode(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if ((cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6W) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6X))
		return true;

	return false;
}
EXPORT_SYMBOL(is_support_dpss_front_mode);

/* txhd2, s1a, g12a gxlx3? force align32. */
u32 vdec_width_align_force(u32 width, int blkmod)
{
	if (is_hevc_align32(blkmod) && (blkmod < 2))
		return ALIGN(width, 32);
	else
		return ALIGN(width, 64);
}
EXPORT_SYMBOL(vdec_width_align_force);

inline bool is_support_new_dos_dev(void)
{
	return codec_dos_dev;
}
EXPORT_SYMBOL(is_support_new_dos_dev);

inline struct dos_of_dev_s *dos_dev_get(void)
{
	return platform_dos_dev;
}
EXPORT_SYMBOL(dos_dev_get);

/* vdec & hevc clock */
inline u32 vdec_max_clk_get(void)
{
	return platform_dos_dev->max_vdec_clock;
}
EXPORT_SYMBOL(vdec_max_clk_get);

inline u32 hevcf_max_clk_get(void)
{
	return platform_dos_dev->max_hevcf_clock;
}
EXPORT_SYMBOL(hevcf_max_clk_get);

inline u32 hevcb_max_clk_get(void)
{
	return platform_dos_dev->max_hevcb_clock;
}
EXPORT_SYMBOL(hevcb_max_clk_get);
inline u32 hcodec_max_clk_get(void)
{
	return platform_dos_dev->max_hcodec_clock;
}
EXPORT_SYMBOL(hcodec_max_clk_get);

inline bool is_hevc_clk_combined(void)
{
	return (platform_dos_dev->hevc_clk_combine_flag);
}
EXPORT_SYMBOL(is_hevc_clk_combined);

/* ressolution */
inline int vdec_is_support_4k(void)
{
	if (force_dos_support & FORCE_VDEC_NO_OVERSIZE)
		return true;

	if (platform_dos_dev->vdec_max_resolution > RESOLUTION_1080P)
		return true;
	else
		return false;
}
EXPORT_SYMBOL(vdec_is_support_4k);

inline int hevc_is_support_4k(void)
{
	if (force_dos_support & FORCE_VDEC_NO_OVERSIZE)
		return true;

	if (platform_dos_dev->hevc_max_resolution > RESOLUTION_1080P)
		return true;
	else
		return false;
}
EXPORT_SYMBOL(hevc_is_support_4k);

inline int hevc_is_support_8k(void)
{
	if (force_dos_support & FORCE_VDEC_NO_OVERSIZE)
		return true;

	if (platform_dos_dev->hevc_max_resolution > RESOLUTION_4K)
		return true;

	return false;
}
EXPORT_SYMBOL(hevc_is_support_8k);

inline bool is_oversize_vdec(unsigned int w, unsigned int h)
{
	if (force_dos_support & FORCE_VDEC_NO_OVERSIZE)
		return false;

	if (h != 0 && (w > platform_dos_dev->vdec_max_resolution / h))
		return true;

	return false;
}
EXPORT_SYMBOL(is_oversize_vdec);

inline bool is_oversize_hevc(unsigned int w, unsigned int h)
{
	if (force_dos_support & FORCE_VDEC_NO_OVERSIZE)
		return false;

	if (h != 0 && (w > platform_dos_dev->hevc_max_resolution / h))
		return true;

	return false;
}
EXPORT_SYMBOL(is_oversize_hevc);

inline u32 get_format_max_resolution(int format)
{
	if (force_dos_support & FORCE_VDEC_NO_OVERSIZE)
		return RESOLUTION_8K;

	switch (format) {
		case VFORMAT_MPEG12:
		case VFORMAT_MPEG4:
		case VFORMAT_VC1:
		case VFORMAT_AVS:
			return RESOLUTION_1080P;
		case VFORMAT_H264:
		case VFORMAT_MJPEG:
		case VFORMAT_H264MVC:
			return platform_dos_dev->vdec_max_resolution;
		case VFORMAT_AVS2:
		case VFORMAT_AV1:
		case VFORMAT_AVS3:
		case VFORMAT_H266:
			return platform_dos_dev->hevc_max_resolution;
		case VFORMAT_HEVC:
			if (is_t6d_high_speed())
				return RESOLUTION_4K;
			else
				return platform_dos_dev->hevc_max_resolution;
		case VFORMAT_VP9:
			if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2)
				return RESOLUTION_1080P;
			else
				return platform_dos_dev->hevc_max_resolution;
		case VFORMAT_REAL:
		case VFORMAT_JPEG:
		case VFORMAT_YUV:
		case VFORMAT_H264_4K2K:
		default:
			return 0;
	}
}
EXPORT_SYMBOL(get_format_max_resolution);

enum ResResult format_resolution_fatal_error(int format, int w, int h)
{
	u32 max = get_format_max_resolution(format);

	switch (format) {
		case VFORMAT_MPEG12:
		case VFORMAT_MPEG4:
		case VFORMAT_VC1:
		case VFORMAT_AVS:
		case VFORMAT_H264:
		case VFORMAT_MJPEG:
		case VFORMAT_H264MVC:
			if (max == RESOLUTION_4K) {
				if ((w == h && w * h > MAX_SIZE_4K && w * h <= MAX_SIZE_8K) ||
				(w > h && RANGE_IN(4096, 8192, w) && RANGE_IN(2304, 4608, h)) ||
				(w < h && RANGE_IN(4096, 8192, h) && RANGE_IN(2304, 4608, w))) {
					return RES_RET_OVERSIZE;
				}
			} else if (max == RESOLUTION_1080P) {
				if ((w == h && w * h > MAX_SIZE_2K && w * h <= MAX_SIZE_8K) ||
				(w > h && RANGE_IN(1920, 8192, w) && RANGE_IN(1088, 4608, h)) ||
				(w < h && RANGE_IN(1920, 8192, h) && RANGE_IN(1088, 4608, w))) {
					return RES_RET_OVERSIZE;
				}
			}
			if (((w > h) && (w > 8192 || h > 4608)) ||
				((w < h) && (w > 4608 || h > 8192)) ||
				((w * h) > MAX_SIZE_8K) ||
				((w * h) > max)) {
				return RES_RET_ABNORMAL;
			}
			break;
		case VFORMAT_HEVC:
		case VFORMAT_VP9:
		case VFORMAT_AVS2:
		case VFORMAT_AV1:
		case VFORMAT_AVS3:
		case VFORMAT_H266:
			if (max == RESOLUTION_4K) {
				if ((w == h && w * h > MAX_SIZE_4K && w * h <= MAX_SIZE_8K) ||
				(w > h && RANGE_IN(4096, 8192, w) && RANGE_IN(2304, 4608, h)) ||
				(w < h && RANGE_IN(4096, 8192, h) && RANGE_IN(2304, 4608, w))) {
					return RES_RET_OVERSIZE;
				}
			} else if (max == RESOLUTION_1080P) {
				if ((w == h && w * h > MAX_SIZE_2K && w * h <= MAX_SIZE_8K) ||
				(w > h && RANGE_IN(1920, 8192, w) && RANGE_IN(1088, 4608, h)) ||
				(w < h && RANGE_IN(1920, 8192, h) && RANGE_IN(1088, 4608, w))) {
					return RES_RET_OVERSIZE;
				}
			}
			if (((w > h) && (w > 8192 || h > 4608)) ||
				((w < h) && (w > 4608 || h > 8192)) ||
				((w * h) > MAX_SIZE_8K) ||
				((w * h) > max)) {
				return RES_RET_ABNORMAL;
			}
			break;
		case VFORMAT_REAL:
		case VFORMAT_JPEG:
		case VFORMAT_YUV:
		case VFORMAT_H264_4K2K:
		default:
			break;
	}

	return RES_RET_NORMAL;
}
EXPORT_SYMBOL(format_resolution_fatal_error);

inline bool is_support_no_parser(void)
{
	return ((force_dos_support & FORCE_VDEC_NO_PARSER) ||
		(!platform_dos_dev->is_hw_parser_support));
}
EXPORT_SYMBOL(is_support_no_parser);

/* vdec intra canvas feature */
inline bool is_support_vdec_canvas(void)
{
	return (platform_dos_dev->is_vdec_canvas_support);
}
EXPORT_SYMBOL(is_support_vdec_canvas);

inline bool is_support_dual_core(void)
{
	return (platform_dos_dev->is_support_dual_core);
}
EXPORT_SYMBOL(is_support_dual_core);

inline bool is_support_p010_mode(void)
{
	return (platform_dos_dev->is_support_p010);
}
EXPORT_SYMBOL(is_support_p010_mode);

inline bool is_support_triple_write(void)
{
	return (platform_dos_dev->is_support_triple_write);
}
EXPORT_SYMBOL(is_support_triple_write);

inline bool is_support_rdma(void)
{
	return (platform_dos_dev->is_support_rdma);
}
EXPORT_SYMBOL(is_support_rdma);

inline bool is_support_path_monitor(void)
{
	return (platform_dos_dev->is_support_path_monitor);
}
EXPORT_SYMBOL(is_support_path_monitor);

inline bool is_support_bandwidth_msr(void)
{
	return (platform_dos_dev->is_support_bandwidth_msr);
}
EXPORT_SYMBOL(is_support_bandwidth_msr);

inline bool is_support_mmu_copy(void)
{
	return (platform_dos_dev->is_support_mmu_copy);
}
EXPORT_SYMBOL(is_support_mmu_copy);

inline bool is_vdec_bus_ctrl(void)
{
	return (bool)(platform_dos_dev->dos_bus_ctrl & BUSCTL_VDEC);
}
EXPORT_SYMBOL(is_vdec_bus_ctrl);

inline bool is_hevc_bus_ctrl(void)
{
	return (bool)(platform_dos_dev->dos_bus_ctrl & BUSCTL_HEVC_F);
}
EXPORT_SYMBOL(is_hevc_bus_ctrl);

inline bool is_hevc_fb_bus_ctrl(void)
{
	return (bool)(platform_dos_dev->dos_bus_ctrl & BUSCTL_HEVC_B);
}
EXPORT_SYMBOL(is_hevc_fb_bus_ctrl);

inline int get_hevc_bus_idle_mask(void)
{
	return platform_dos_dev->dos_bus_idle_mask;
}
EXPORT_SYMBOL(get_hevc_bus_idle_mask);

inline bool is_support_format(int format)
{
	if ((platform_dos_dev->fmt_support_flags == 0) ||
		(force_dos_support & FORCE_VDEC_SUPPORT_FMT))
		return true;

	return ((1 << format) &
		platform_dos_dev->fmt_support_flags);
}
EXPORT_SYMBOL(is_support_format);

inline int get_codec_support_level(int format)
{
	return platform_dos_dev->profile_level_idc.fmt_level[format];
}
EXPORT_SYMBOL(get_codec_support_level);

inline int get_hevc_stream_extra_shift_bytes(void)
{
	return platform_dos_dev->hevc_stream_extra_shift;
}
EXPORT_SYMBOL(get_hevc_stream_extra_shift_bytes);

inline bool is_mjpeg_endian_rematch(void)
{
	return platform_dos_dev->is_mjpeg_endian_rematch;
}
EXPORT_SYMBOL(is_mjpeg_endian_rematch);

inline bool is_vcpu_clk_set(void)
{
	return platform_dos_dev->is_vcpu_clk_set;
}
EXPORT_SYMBOL(is_vcpu_clk_set);

struct low_power_ctrl_t *dos_low_power_ctrl_get(void)
{
	return platform_dos_dev->lpc;
}

inline bool is_vp9_adapt_prob_hw_mode(void)
{
	return platform_dos_dev->is_vp9_hw_adapt_prob;
}
EXPORT_SYMBOL(is_vp9_adapt_prob_hw_mode);

inline bool is_support_34bit_mode(void)
{
	return platform_dos_dev->is_support_34bit;
}
EXPORT_SYMBOL(is_support_34bit_mode);

inline bool is_vdec_hevc_combine(void)
{
	return platform_dos_dev->is_vdec_hevc_combine;
}
EXPORT_SYMBOL(is_vdec_hevc_combine);

inline bool is_support_axi_monitor(void)
{
	return (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T6X);
}
EXPORT_SYMBOL(is_support_axi_monitor);

inline bool is_need_fix_streambuf_rp(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if (cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6D)
		return true;

	return false;
}
EXPORT_SYMBOL(is_need_fix_streambuf_rp);

inline bool is_support_avbc_wrapper(void)
{
	return platform_dos_dev->is_support_avbc_wrapper;
}
EXPORT_SYMBOL(is_support_avbc_wrapper);

inline bool is_support_hw_avbcd(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if (cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6W)
		return true;

	return false;
}
EXPORT_SYMBOL(is_support_hw_avbcd);

inline bool is_use_std_reset_if(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if ((cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6W) ||
		(cpu_major_id >= AM_MESON_CPU_MAJOR_ID_GXLX4))
		return true;

	return false;
}
EXPORT_SYMBOL(is_use_std_reset_if);

inline bool is_need_send_parser_cmd(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if ((cpu_major_id <= AM_MESON_CPU_MAJOR_ID_S6) &&
		(cpu_major_id != AM_MESON_CPU_MAJOR_ID_T3X) &&
		(cpu_major_id != AM_MESON_CPU_MAJOR_ID_T6W))
		return true;

	return false;
}
EXPORT_SYMBOL(is_need_send_parser_cmd);

inline bool is_use_dcac_dma_hw(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if ((cpu_major_id == AM_MESON_CPU_MAJOR_ID_S5) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_T3X) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6W) ||
		(cpu_major_id >= AM_MESON_CPU_MAJOR_ID_S7))
		return true;

	return false;
}
EXPORT_SYMBOL(is_use_dcac_dma_hw);

inline bool is_use_ipp_dyn_cache(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if ((cpu_major_id == AM_MESON_CPU_MAJOR_ID_S5) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_T3X) ||
		(cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6W) ||
		(cpu_major_id >= AM_MESON_CPU_MAJOR_ID_S6))
		return true;

	return false;
}
EXPORT_SYMBOL(is_use_ipp_dyn_cache);

inline bool is_indep_fgs_buf(void)
{
	if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_SC2) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T7) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5W) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5M) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3X))
		return true;
	return false;
}
EXPORT_SYMBOL(is_indep_fgs_buf);

inline bool is_amrisc_imem_size_6k(void)
{
	return platform_dos_dev->is_amrisc_imem_size_6k;
}
EXPORT_SYMBOL(is_amrisc_imem_size_6k);

inline u32 get_dos_dw_capability(void)
{
	return platform_dos_dev->dos_dw_capability;
}
EXPORT_SYMBOL(get_dos_dw_capability);

inline bool is_support_afgs(void)
{
	return platform_dos_dev->is_support_afgs;
}
EXPORT_SYMBOL(is_support_afgs);

inline bool is_support_secure_remap(void)
{
	if (force_dos_support & FORCE_VDEC_SECURE_LEGACY)
		return false;

	return platform_dos_dev->is_support_secure_remap;
}
EXPORT_SYMBOL(is_support_secure_remap);

const char* get_vdec_max_resolution_str(void)
{
	if (platform_dos_dev->vdec_max_resolution == RESOLUTION_1080P)
		return "1080p";
	else if (platform_dos_dev->vdec_max_resolution == RESOLUTION_4K)
		return "4k";
	else if (platform_dos_dev->vdec_max_resolution == RESOLUTION_8K)
		return "8k";
	else
		return "illegal res";
}
EXPORT_SYMBOL(get_vdec_max_resolution_str);

const char* get_hevc_max_resolution_str(void)
{
	if (platform_dos_dev->hevc_max_resolution == RESOLUTION_1080P)
		return "1080p";
	else if (platform_dos_dev->hevc_max_resolution == RESOLUTION_4K)
		return "4k";
	else if (platform_dos_dev->hevc_max_resolution == RESOLUTION_8K)
		return "8k";
	else
		return "illegal res";
}
EXPORT_SYMBOL(get_hevc_max_resolution_str);

inline int get_vdec_fps_in_max_resolution(void)
{
	return platform_dos_dev->vdec_fps_in_max_resolution;
}
EXPORT_SYMBOL(get_vdec_fps_in_max_resolution);

inline int get_hevc_fps_in_max_resolution(void)
{
	return platform_dos_dev->hevc_fps_in_max_resolution;
}
EXPORT_SYMBOL(get_hevc_fps_in_max_resolution);

inline bool is_support_h264_mmu(void)
{
	return platform_dos_dev->is_support_h264_mmu;
}
EXPORT_SYMBOL(is_support_h264_mmu);

inline bool is_support_yuv_1_8_avbc(void)
{
	return (get_dos_dw_capability() & YUV_1_8);
}
EXPORT_SYMBOL(is_support_yuv_1_8_avbc);

inline bool is_support_yuv_only(int format)
{
	bool status = false;
	u32 dw_cap = get_dos_dw_capability();

	if (is_core_vdec_fmt(format))
		status = true;
	else {
		switch (format) {
			case VFORMAT_HEVC:
			case VFORMAT_VP9:
				status = true;
				break;
			case VFORMAT_AVS2:
			case VFORMAT_AVS3:
				status = false;
				break;
			case VFORMAT_AV1:
				status = !!(dw_cap & AV1_YUV_ONLY);
				break;
			case VFORMAT_H266:
				status = !!(dw_cap & H266_YUV_ONLY);
				break;
			default:
				status = false;
				break;
		}
	}

	return status;
}
EXPORT_SYMBOL(is_support_yuv_only);

void pr_dos_infos(void)
{
	pr_info("dos device info:\n");
	pr_info("chip id: 0x%x(0x%x)\n", cpu_ver_id, cpu_sub_id);

	pr_info("max vdec  clock: %03d MHz\n", vdec_max_clk_get());
	pr_info("max hevcf clock: %03d MHz\n", hevcf_max_clk_get());
	if (!is_hevc_clk_combined()) {
		pr_info("max hevcb clock: %03d MHz\n", hevcb_max_clk_get());
	}

	pr_info("max vdec resolution : %s\n",
		platform_dos_dev->vdec_max_resolution > RESOLUTION_1080P ? "4K":"1080P");
	pr_info("max hevc resolution : %s\n",
		platform_dos_dev->hevc_max_resolution < RESOLUTION_4K ? "1080P" :
		(platform_dos_dev->hevc_max_resolution > RESOLUTION_4K ? "8K":"4K"));

	pr_info("support no parser   : %d\n", is_support_no_parser());
	pr_info("support vdec canvas : %d\n", is_support_vdec_canvas());
	pr_info("support dual core   : %d\n", is_support_dual_core());
	pr_info("support p010 mode   : %d\n", is_support_p010_mode());
	pr_info("support triple write: %d\n", is_support_triple_write());
	pr_info("support rdma        : %d\n", is_support_rdma());
	pr_info("support mmu copy    : %d\n", is_support_mmu_copy());
	pr_info("support dos bus ctrl: 0x%x\n", platform_dos_dev->dos_bus_ctrl);
	pr_info("support path monitor: %d\n", is_support_path_monitor());
	pr_info("hevc support get bandwidth   : %d\n", is_support_bandwidth_msr());
	pr_info("support format      : 0x%x\n", platform_dos_dev->fmt_support_flags);
	pr_info("hevc_stream_extra_shift_bytes: %d\n", get_hevc_stream_extra_shift_bytes());
	pr_info("mjpeg endian rematch: %d\n", is_mjpeg_endian_rematch());
	pr_info("vcpu clk set        : %d\n", is_vcpu_clk_set());
	pr_info("vp9 hw adatp prob   : %d\n", is_vp9_adapt_prob_hw_mode());
	pr_info("vdec hevc combine   : %d\n", is_vdec_hevc_combine());
	pr_info("is support axi monitor: %d\n", is_support_axi_monitor());
	pr_info("support afgs        : %d\n", is_support_afgs());
	pr_info("support secure remap: %d\n", is_support_secure_remap());

	show_profile_level_idc(&platform_dos_dev->profile_level_idc);
}
EXPORT_SYMBOL(pr_dos_infos);

void dos_info_debug(void)
{
	int i;
	struct dos_of_dev_s *save = platform_dos_dev;
	int save_major_id = cpu_ver_id;
	int save_sub_id = cpu_sub_id;

	for (i = 0; i < ARRAY_SIZE(dos_dev_data); i++) {
		platform_dos_dev = &dos_dev_data[i];
		if (platform_dos_dev->chip_id) {
			cpu_ver_id = platform_dos_dev->chip_id;
			vcodec_profile_level_init(&platform_dos_dev->profile_level_idc);
			pr_dos_infos();
			pr_info("\n=========================\n");
		}
	}
	for (i = 0; i < ARRAY_SIZE(dos_dev_sub_table); i++) {
		platform_dos_dev = &dos_dev_sub_table[i];
		if (platform_dos_dev->chip_id) {
			cpu_ver_id = platform_dos_dev->chip_id & MAJOR_ID_MASK;
			cpu_sub_id = (platform_dos_dev->chip_id & SUB_ID_MASK) >> 8;
			vcodec_profile_level_init(&platform_dos_dev->profile_level_idc);
			pr_dos_infos();
			pr_info("\n=========================\n");
		}
	}

	platform_dos_dev = save;
	cpu_ver_id = save_major_id;
	cpu_sub_id = save_sub_id;
}
EXPORT_SYMBOL(dos_info_debug);

bool is_support_scatter_input(void)
{
	return platform_dos_dev->is_support_scatter_input;
}
EXPORT_SYMBOL(is_support_scatter_input);