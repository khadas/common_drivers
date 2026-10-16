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
#include <linux/amlogic/major.h>
#include <linux/err.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/ctype.h>
#include <asm/div64.h>

#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/amlogic/media/utils/amstream.h>
#ifdef CONFIG_AMLOGIC_VOUT
#include <linux/amlogic/media/vout/vout_notify.h>
#endif
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/poll.h>
#include <linux/clk.h>
#include <linux/amlogic/arm-smccc.h>
#include <linux/debugfs.h>
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/canvas/canvas_mgr.h>
#include <linux/sched.h>
#include <linux/amlogic/media/video_sink/video_keeper.h>
#include "video_priv.h"
#include "video_reg.h"
#include "video_common.h"
#include "video_hw.h"
#include "video_hw_s5.h"
#include "vpp_post_s5.h"
#include "vpp_regs_s5.h"
#include "video_reg_common.h"
#include "video_uevent.h"
#include "video_safa_reg.h"

#if defined(CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM)
#include <linux/amlogic/media/amvecm/amvecm.h>
#endif
#include <linux/amlogic/media/utils/vdec_reg.h>

#include <linux/amlogic/media/registers/register.h>
#include <linux/uaccess.h>
#include <linux/amlogic/media/utils/amports_config.h>
#ifdef CONFIG_AMLOGIC_VPU
#include <linux/amlogic/media/vpu/vpu.h>
#endif
#include "videolog.h"

#if IS_ENABLED(CONFIG_AMLOGIC_DEBUG_ATRACE)
#define KERNEL_ATRACE_TAG KERNEL_ATRACE_TAG_VIDEO
#include <trace/events/meson_atrace.h>
#endif

#include <linux/amlogic/media/video_sink/vpp.h>
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN
#include "linux/amlogic/media/frame_provider/tvin/tvin_v4l2.h"
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
#include "../common/rdma/rdma.h"
#endif
#include <linux/amlogic/media/video_sink/video.h>
#include "../common/vfm/vfm.h"
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#include "../enhancement/amdolby_vision/amdv_uevent.h"
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#else
#include <linux/amlogic/media/amdolbyvision/dolby_vision_ext.h>
#endif
#include "video_receiver.h"
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
#include <linux/amlogic/media/lut_dma/lut_dma.h>
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
#include <linux/amlogic/media/vpu_secure/vpu_secure.h>
#endif
#include <linux/amlogic/media/video_sink/video_signal_notify.h>
#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
#include <linux/amlogic/media/di/di_interface.h>
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_FRC
#include <linux/amlogic/media/frc/frc_common.h>
#endif
#ifdef AMLOGIC_MEDIA_DPSS
#include <linux/amlogic/media/dpss/dpss_frc.h>
#include <linux/amlogic/media/dpss/frc_common_x.h>
#endif
#include <linux/amlogic/media/di/dpss_interface.h>

#ifdef CONFIG_AMLOGIC_MEDIA_RESMANAGE
#include <linux/amlogic/media/resource_mgr/resourcemanage.h>
#endif

struct video_layer_s vd_layer[MAX_VD_LAYER];
struct disp_info_s glayer_info[MAX_VD_LAYER];
struct vpu_venc_regs_s venc_regs[VPP_NUM];
static bool video_mute_array[MAX_VD_LAYER][MAX_VIDEO_MUTE_OWNER];
static bool video_mute_rgb[MAX_VD_LAYER][MAX_VIDEO_MUTE_OWNER]; /* 0:yuv 1:rgb */
static bool video_mute_vcbus[MAX_VD_LAYER][MAX_VIDEO_MUTE_OWNER];

struct video_dev_s video_dev;
struct video_dev_s *cur_dev = &video_dev;
bool legacy_vpp = true;

static u32 bypass_cm;
bool hscaler_8tap_enable[MAX_VD_LAYER];
struct pre_scaler_info pre_scaler[MAX_VD_LAYER];
int aisr_demo_types[3] = {1, 1, 1};
static u32 layer_alpha_save[MAX_VD_LAYER];
static DEFINE_SPINLOCK(video_onoff_lock);
static DEFINE_SPINLOCK(video2_onoff_lock);
static DEFINE_SPINLOCK(video3_onoff_lock);

static DEFINE_SPINLOCK(videox_vpp1_onoff_lock);
static DEFINE_SPINLOCK(videox_vpp2_onoff_lock);
static DEFINE_MUTEX(video_mute_mutex);

#ifdef CONFIG_AMLOGIC_VPU
/* VPU delay work */
#define VPU_DELAYWORK_VPU_VD1_CLK		BIT(0)
#define VPU_DELAYWORK_VPU_VD2_CLK		BIT(1)
#define VPU_DELAYWORK_VPU_VD3_CLK		BIT(2)

#define VPU_DELAYWORK_MEM_POWER_OFF_VD1		BIT(3)
#define VPU_DELAYWORK_MEM_POWER_OFF_VD2		BIT(4)
#define VPU_DELAYWORK_MEM_POWER_OFF_VD3		BIT(5)

#define VPU_VIDEO_LAYER1_CHANGED		BIT(6)
#define VPU_VIDEO_LAYER2_CHANGED		BIT(7)
#define VPU_VIDEO_LAYER3_CHANGED		BIT(8)

#define VPU_DELAYWORK_MEM_POWER_OFF_DOLBY0		BIT(9)
#define VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1A		BIT(10)
#define VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1B		BIT(11)
#define VPU_DELAYWORK_MEM_POWER_OFF_DOLBY2		BIT(12)
#define VPU_DELAYWORK_MEM_POWER_OFF_DOLBY_CORE3		BIT(13)
#define VPU_DELAYWORK_MEM_POWER_OFF_PRIME_DOLBY		BIT(14)
#define VPU_DELAYWORK_APO_FLAG_DOLBY		        BIT(15)
#define VPU_PRIMARY_FMT_CHANGED		BIT(16)

#define VPU_MEM_POWEROFF_DELAY	100
#define DV_MEM_POWEROFF_DELAY	2

static struct work_struct vpu_delay_work;
static int vpu_vd1_clk_level;
static int vpu_vd2_clk_level;
static int vpu_vd3_clk_level;
static DEFINE_SPINLOCK(delay_work_lock);
static int vpu_delay_work_flag;
static int vpu_mem_power_off_count;
static int dv_mem_power_off_count;
static struct vpu_dev_s *vd1_vpu_dev;
static struct vpu_dev_s *afbc_vpu_dev;
#ifdef DI_POST_PWR
static struct vpu_dev_s *di_post_vpu_dev;
#endif
static struct vpu_dev_s *vd1_scale_vpu_dev;
static struct vpu_dev_s *vpu_fgrain0;
static struct vpu_dev_s *vd2_vpu_dev;
static struct vpu_dev_s *afbc2_vpu_dev;
static struct vpu_dev_s *vd2_scale_vpu_dev;

static struct vpu_dev_s *vpu_fgrain1;

static struct vpu_dev_s *vd3_vpu_dev;
static struct vpu_dev_s *afbc3_vpu_dev;
static struct vpu_dev_s *vd3_scale_vpu_dev;
static struct vpu_dev_s *vpu_fgrain2;

static struct vpu_dev_s *vpu_dolby0;
static struct vpu_dev_s *vpu_dolby1a;
static struct vpu_dev_s *vpu_dolby1b;
static struct vpu_dev_s *vpu_dolby2;
static struct vpu_dev_s *vpu_dolby_core3;
static struct vpu_dev_s *vpu_prime_dolby_ram;

bool force_vpp_blend_update;
static bool force_axi_path_update;
static u32 dd_path_mode;
static u32 hdr_path_mode;

#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
static void fgrain_stop(struct video_layer_s *layer, u8 vpp_index);
#endif

#define VPU_VD1_CLK_SWITCH(level) \
	do { \
		unsigned long flags; \
		int next_level = (level); \
		if (vpu_vd1_clk_level != next_level) { \
			vpu_vd1_clk_level = next_level; \
			spin_lock_irqsave(&delay_work_lock, flags); \
			vpu_delay_work_flag |= \
				VPU_DELAYWORK_VPU_VD1_CLK; \
			spin_unlock_irqrestore(&delay_work_lock, flags); \
		} \
	} while (0)

#define VPU_VD2_CLK_SWITCH(level) \
	do { \
		unsigned long flags; \
		int next_level = (level); \
		if (vpu_vd2_clk_level != next_level) { \
			vpu_vd2_clk_level = next_level; \
			spin_lock_irqsave(&delay_work_lock, flags); \
			vpu_delay_work_flag |= \
				VPU_DELAYWORK_VPU_VD2_CLK; \
			spin_unlock_irqrestore(&delay_work_lock, flags); \
		} \
	} while (0)

#define VPU_VD3_CLK_SWITCH(level) \
	do { \
		unsigned long flags; \
		int next_level = (level); \
		if (vpu_vd3_clk_level != next_level) { \
			vpu_vd3_clk_level = next_level; \
			spin_lock_irqsave(&delay_work_lock, flags); \
			vpu_delay_work_flag |= \
				VPU_DELAYWORK_VPU_VD3_CLK; \
			spin_unlock_irqrestore(&delay_work_lock, flags); \
		} \
	} while (0)

#ifdef DI_POST_PWR
#define VD1_MEM_POWER_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag &= ~VPU_DELAYWORK_MEM_POWER_OFF_VD1; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
		vpu_dev_mem_power_on(vd1_vpu_dev); \
		vpu_dev_mem_power_on(afbc_vpu_dev); \
		vpu_dev_mem_power_on(di_post_vpu_dev); \
		if (!legacy_vpp) \
			vpu_dev_mem_power_on(vd1_scale_vpu_dev); \
		if (glayer_info[0].fgrain_support) \
			vpu_dev_mem_power_on(vpu_fgrain0); \
	} while (0)
#else
#define VD1_MEM_POWER_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag &= ~VPU_DELAYWORK_MEM_POWER_OFF_VD1; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
		vpu_dev_mem_power_on(vd1_vpu_dev); \
		vpu_dev_mem_power_on(afbc_vpu_dev); \
		if (!legacy_vpp) \
			vpu_dev_mem_power_on(vd1_scale_vpu_dev); \
		if (glayer_info[0].fgrain_support) \
			vpu_dev_mem_power_on(vpu_fgrain0); \
	} while (0)
#endif
#define VD2_MEM_POWER_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag &= ~VPU_DELAYWORK_MEM_POWER_OFF_VD2; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
		vpu_dev_mem_power_on(vd2_vpu_dev); \
		vpu_dev_mem_power_on(afbc2_vpu_dev); \
		if (!legacy_vpp) \
			vpu_dev_mem_power_on(vd2_scale_vpu_dev); \
		if (glayer_info[1].fgrain_support) \
			vpu_dev_mem_power_on(vpu_fgrain1); \
	} while (0)
#define VD3_MEM_POWER_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag &= ~VPU_DELAYWORK_MEM_POWER_OFF_VD3; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
		vpu_dev_mem_power_on(vd3_vpu_dev); \
		vpu_dev_mem_power_on(afbc3_vpu_dev); \
		if (!legacy_vpp) \
			vpu_dev_mem_power_on(vd3_scale_vpu_dev); \
		if (glayer_info[2].fgrain_support) \
			vpu_dev_mem_power_on(vpu_fgrain2); \
	} while (0)

#define VD1_MEM_POWER_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag |= VPU_DELAYWORK_MEM_POWER_OFF_VD1; \
		vpu_mem_power_off_count = VPU_MEM_POWEROFF_DELAY; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
	} while (0)
#define VD2_MEM_POWER_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag |= VPU_DELAYWORK_MEM_POWER_OFF_VD2; \
		vpu_mem_power_off_count = VPU_MEM_POWEROFF_DELAY; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
	} while (0)
#define VD3_MEM_POWER_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&delay_work_lock, flags); \
		vpu_delay_work_flag |= VPU_DELAYWORK_MEM_POWER_OFF_VD3; \
		vpu_mem_power_off_count = VPU_MEM_POWEROFF_DELAY; \
		spin_unlock_irqrestore(&delay_work_lock, flags); \
	} while (0)
#endif

#define VIDEO_LAYER_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&video_onoff_lock, flags); \
		if (vd_layer[0].onoff_state != VIDEO_ENABLE_STATE_ON_PENDING) \
			vd_layer[0].onoff_state = \
			VIDEO_ENABLE_STATE_ON_PENDING; \
		vd_layer[0].enabled = 1; \
		vd_layer[0].enabled_status_saved = 1; \
		spin_unlock_irqrestore(&video_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYER_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&video_onoff_lock, flags); \
		vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_OFF_REQ; \
		vd_layer[0].enabled = 0; \
		vd_layer[0].enabled_status_saved = 0; \
		spin_unlock_irqrestore(&video_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYER2_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&video2_onoff_lock, flags); \
		if (vd_layer[1].onoff_state != VIDEO_ENABLE_STATE_ON_PENDING) \
			vd_layer[1].onoff_state = \
			VIDEO_ENABLE_STATE_ON_PENDING; \
		vd_layer[1].enabled = 1; \
		vd_layer[1].enabled_status_saved = 1; \
		spin_unlock_irqrestore(&video2_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYER2_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&video2_onoff_lock, flags); \
		vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_OFF_REQ; \
		vd_layer[1].enabled = 0; \
		vd_layer[1].enabled_status_saved = 0; \
		spin_unlock_irqrestore(&video2_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYER3_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&video3_onoff_lock, flags); \
		if (vd_layer[2].onoff_state != VIDEO_ENABLE_STATE_ON_PENDING) \
			vd_layer[2].onoff_state = \
			VIDEO_ENABLE_STATE_ON_PENDING; \
		vd_layer[2].enabled = 1; \
		vd_layer[2].enabled_status_saved = 1; \
		spin_unlock_irqrestore(&video3_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYER3_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&video3_onoff_lock, flags); \
		vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_OFF_REQ; \
		vd_layer[2].enabled = 0; \
		vd_layer[2].enabled_status_saved = 0; \
		spin_unlock_irqrestore(&video3_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYERX_VPP1_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&videox_vpp1_onoff_lock, flags); \
		if (vd_layer_vpp[0].onoff_state != VIDEO_ENABLE_STATE_ON_PENDING) \
			vd_layer_vpp[0].onoff_state = \
			VIDEO_ENABLE_STATE_ON_PENDING; \
		vd_layer_vpp[0].enabled = 1; \
		vd_layer_vpp[0].enabled_status_saved = 1; \
		spin_unlock_irqrestore(&videox_vpp1_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYERX_VPP1_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&videox_vpp1_onoff_lock, flags); \
		vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_OFF_REQ; \
		vd_layer_vpp[0].enabled = 0; \
		vd_layer_vpp[0].enabled_status_saved = 0; \
		spin_unlock_irqrestore(&videox_vpp1_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYERX_VPP2_ON() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&videox_vpp2_onoff_lock, flags); \
		if (vd_layer_vpp[1].onoff_state != VIDEO_ENABLE_STATE_ON_PENDING) \
			vd_layer_vpp[1].onoff_state = \
			VIDEO_ENABLE_STATE_ON_PENDING; \
		vd_layer_vpp[1].enabled = 1; \
		vd_layer_vpp[1].enabled_status_saved = 1; \
		spin_unlock_irqrestore(&videox_vpp2_onoff_lock, flags); \
	} while (0)

#define VIDEO_LAYERX_VPP2_OFF() \
	do { \
		unsigned long flags; \
		spin_lock_irqsave(&videox_vpp2_onoff_lock, flags); \
		vd_layer_vpp[1].onoff_state = VIDEO_ENABLE_STATE_OFF_REQ; \
		vd_layer_vpp[1].enabled = 0; \
		vd_layer_vpp[1].enabled_status_saved = 0; \
		spin_unlock_irqrestore(&videox_vpp2_onoff_lock, flags); \
	} while (0)

#ifdef CONFIG_AMLOGIC_VPU
#define enable_video_layer()  \
	do { \
		VD1_MEM_POWER_ON(); \
		VIDEO_LAYER_ON(); \
	} while (0)

#define enable_video_layer2()  \
	do { \
		VD2_MEM_POWER_ON(); \
		if (vd_layer[1].vpp_index == VPP0) \
			VIDEO_LAYER2_ON(); \
		if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 1) \
			VIDEO_LAYERX_VPP1_ON(); \
		if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 1) \
			VIDEO_LAYERX_VPP2_ON(); \
	} while (0)

#define enable_video_layer3()  \
	do { \
		VD3_MEM_POWER_ON(); \
		if (vd_layer[2].vpp_index == VPP0) \
			VIDEO_LAYER3_ON(); \
		if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 2) \
			VIDEO_LAYERX_VPP1_ON(); \
		if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 2) \
			VIDEO_LAYERX_VPP2_ON(); \
	} while (0)

#define disable_video_layer(async) \
	do { \
		if (!(async)  && \
			cur_dev->display_module != C3_DISPLAY_MODULE) { \
			CLEAR_VCBUS_REG_MASK( \
				VPP_MISC + cur_dev->vpp_off, \
				VPP_VD1_PREBLEND | \
				VPP_VD1_POSTBLEND); \
			if (!legacy_vpp) \
				WRITE_VCBUS_REG( \
					VD1_BLEND_SRC_CTRL + \
					vd_layer[0].misc_reg_offt, 0); \
			if (cur_dev->display_module == T6W_DISPLAY_MODULE) { \
				WRITE_VCBUS_REG_BITS( \
					vd_layer[0].vd_hw_vfcd_reg.vfcd_top_ctrl0, 0, 16, 2); \
				WRITE_VCBUS_REG_BITS( \
					vd_layer[0].vd_hw_vfcd_reg.vfcd_top_ctrl2, 0, 31, 1); \
			} else {\
				if (!vd_layer[0].vd1_vd2_mux) { \
					WRITE_VCBUS_REG( \
						vd_layer[0].vd_afbc_reg.afbc_enable, 0); \
					WRITE_VCBUS_REG( \
						vd_layer[0].vd_mif_reg.vd_if0_gen_reg, 0); \
				} else { \
					WRITE_VCBUS_REG( \
						vd_layer[1].vd_mif_reg.vd_if0_gen_reg, 0); \
				} \
			} \
		} \
		VIDEO_LAYER_OFF(); \
		VD1_MEM_POWER_OFF(); \
		if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO) {  \
			pr_info("VIDEO: DisableVideoLayer()\n"); \
		} \
	} while (0)

#define disable_video_layer2(async) \
		do { \
			if (!(async)) { \
				CLEAR_VCBUS_REG_MASK( \
					VPP_MISC + cur_dev->vpp_off, \
					VPP_VD2_POSTBLEND | \
					VPP_VD2_PREBLEND); \
				if (!legacy_vpp) \
					WRITE_VCBUS_REG( \
						VD2_BLEND_SRC_CTRL + \
						vd_layer[1].misc_reg_offt, 0); \
				if (cur_dev->display_module == T6W_DISPLAY_MODULE) { \
					WRITE_VCBUS_REG_BITS( \
						vd_layer[1].vd_hw_vfcd_reg.vfcd_top_ctrl0, \
							0, 16, 2); \
					WRITE_VCBUS_REG_BITS( \
						vd_layer[1].vd_hw_vfcd_reg.vfcd_top_ctrl2, \
						0, 31, 1); \
				} else { \
					WRITE_VCBUS_REG( \
						vd_layer[1].vd_afbc_reg.afbc_enable, 0); \
					WRITE_VCBUS_REG( \
						vd_layer[1].vd_mif_reg.vd_if0_gen_reg, 0); \
				} \
			} \
			if (vd_layer[1].vpp_index == VPP0) \
				VIDEO_LAYER2_OFF(); \
			if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 1) \
				VIDEO_LAYERX_VPP1_OFF(); \
			if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 1) \
				VIDEO_LAYERX_VPP2_OFF(); \
			VD2_MEM_POWER_OFF(); \
			if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO) {  \
				pr_info("VIDEO: DisableVideoLayer2()\n"); \
			} \
		} while (0)

#define disable_video_layer3(async) \
	do { \
		if (!(async)) { \
			if (!legacy_vpp) \
				WRITE_VCBUS_REG( \
					VD3_BLEND_SRC_CTRL + \
					vd_layer[2].misc_reg_offt, 0); \
			WRITE_VCBUS_REG( \
				vd_layer[2].vd_afbc_reg.afbc_enable, 0); \
			WRITE_VCBUS_REG( \
				vd_layer[2].vd_mif_reg.vd_if0_gen_reg, 0); \
		} \
		if (vd_layer[2].vpp_index == VPP0) \
			VIDEO_LAYER3_OFF(); \
		if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 2) \
			VIDEO_LAYERX_VPP1_OFF(); \
		if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 2) \
			VIDEO_LAYERX_VPP2_OFF(); \
		VD3_MEM_POWER_OFF(); \
		if (vd_layer[2].global_debug & DEBUG_FLAG_BASIC_INFO) {  \
			pr_info("VIDEO: DisableVideoLayer3()\n"); \
		} \
	} while (0)
#endif

#ifndef CONFIG_AMLOGIC_VPU
#define enable_video_layer()  \
		do { \
			VIDEO_LAYER_ON(); \
		} while (0)

#define enable_video_layer2()  \
		do { \
			if (vd_layer[1].vpp_index == VPP0) \
				VIDEO_LAYER2_ON(); \
			if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 1) \
				VIDEO_LAYERX_VPP1_ON(); \
			if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 1) \
				VIDEO_LAYERX_VPP2_ON(); \
		} while (0)

#define enable_video_layer3()  \
		do { \
			if (vd_layer[2].vpp_index == VPP0) \
				VIDEO_LAYER3_ON(); \
			if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 2) \
				VIDEO_LAYERX_VPP1_ON(); \
			if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 2) \
				VIDEO_LAYERX_VPP2_ON(); \
		} while (0)

#define disable_video_layer(async) \
		do { \
			if (!(async)) { \
				CLEAR_VCBUS_REG_MASK( \
					VPP_MISC + cur_dev->vpp_off, \
					VPP_VD1_PREBLEND | \
					VPP_VD1_POSTBLEND); \
				if (!legacy_vpp) \
					WRITE_VCBUS_REG( \
						VD1_BLEND_SRC_CTRL + \
						vd_layer[0].misc_reg_offt, 0); \
				if (cur_dev->display_module == T6W_DISPLAY_MODULE) { \
					WRITE_VCBUS_REG_BITS( \
						vd_layer[0].vd_hw_vfcd_reg.vfcd_top_ctrl0, \
							0, 16, 2); \
					WRITE_VCBUS_REG_BITS( \
						vd_layer[0].vd_hw_vfcd_reg.vfcd_top_ctrl2, \
							0, 31, 1); \
				else { \
					if (!vd_layer[0].vd1_vd2_mux) { \
						WRITE_VCBUS_REG( \
							vd_layer[0].vd_afbc_reg.afbc_enable, 0); \
						WRITE_VCBUS_REG( \
							vd_layer[0].vd_mif_reg.vd_if0_gen_reg, 0); \
					} else { \
						WRITE_VCBUS_REG( \
							vd_layer[1].vd_mif_reg.vd_if0_gen_reg, 0); \
					} \
				} \
			} \
			VIDEO_LAYER_OFF(); \
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO) {  \
				pr_info("VIDEO: DisableVideoLayer()\n"); \
			} \
		} while (0)

#define disable_video_layer2(async) \
		do { \
			if (!(async)) { \
				CLEAR_VCBUS_REG_MASK( \
					VPP_MISC + cur_dev->vpp_off, \
					VPP_VD2_POSTBLEND | \
					VPP_VD2_PREBLEND); \
				if (!legacy_vpp) \
					WRITE_VCBUS_REG( \
						VD2_BLEND_SRC_CTRL + \
						vd_layer[1].misc_reg_offt, 0); \
				if (cur_dev->display_module == T6W_DISPLAY_MODULE) { \
					WRITE_VCBUS_REG_BITS( \
						vd_layer[1].vd_hw_vfcd_reg.vfcd_top_ctrl0, \
							0, 16, 2); \
					WRITE_VCBUS_REG_BITS( \
						vd_layer[1].vd_hw_vfcd_reg.vfcd_top_ctrl2, \
							0, 31, 1); \
				} else { \
					WRITE_VCBUS_REG( \
						vd_layer[1].vd_afbc_reg.afbc_enable, 0); \
					WRITE_VCBUS_REG( \
						vd_layer[1].vd_mif_reg.vd_if0_gen_reg, 0); \
				} \
			} \
			if (vd_layer[1].vpp_index == VPP0) \
				VIDEO_LAYER2_OFF(); \
			if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 1) \
				VIDEO_LAYERX_VPP1_OFF(); \
			if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 1) \
				VIDEO_LAYERX_VPP2_OFF(); \
			if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO) {  \
				pr_info("VIDEO: DisableVideoLayer2()\n"); \
			} \
		} while (0)

#define disable_video_layer3(async) \
		do { \
			if (!(async)) { \
				if (!legacy_vpp) \
					WRITE_VCBUS_REG( \
						VD3_BLEND_SRC_CTRL + \
						vd_layer[2].misc_reg_offt, 0); \
				WRITE_VCBUS_REG( \
					vd_layer[2].vd_afbc_reg.afbc_enable, 0); \
				WRITE_VCBUS_REG( \
					vd_layer[2].vd_mif_reg.vd_if0_gen_reg, 0); \
			} \
			if (vd_layer[2].vpp_index == VPP0) \
				VIDEO_LAYER3_OFF(); \
			if (vd_layer_vpp[0].vpp_index != VPP0 && vd_layer_vpp[0].layer_id == 2) \
				VIDEO_LAYERX_VPP1_OFF(); \
			if (vd_layer_vpp[1].vpp_index != VPP0 && vd_layer_vpp[1].layer_id == 2) \
				VIDEO_LAYERX_VPP2_OFF(); \
			if (vd_layer[2].global_debug & DEBUG_FLAG_BASIC_INFO) {  \
				pr_info("VIDEO: DisableVideoLayer3()\n"); \
			} \
		} while (0)
#endif

#define disable_video_all_layer_nodelay() \
	do { \
		CLEAR_VCBUS_REG_MASK( \
			VPP_MISC + cur_dev->vpp_off, \
			VPP_VD1_PREBLEND | VPP_VD2_PREBLEND |\
			VPP_VD2_POSTBLEND | VPP_VD1_POSTBLEND); \
		if (!legacy_vpp) \
			WRITE_VCBUS_REG( \
				VD1_BLEND_SRC_CTRL + \
				vd_layer[0].misc_reg_offt, 0); \
		if (!vd_layer[0].vd1_vd2_mux) \
			WRITE_VCBUS_REG( \
				vd_layer[0].vd_afbc_reg.afbc_enable, 0); \
		WRITE_VCBUS_REG( \
			vd_layer[0].vd_mif_reg.vd_if0_gen_reg, \
			0); \
		if (!legacy_vpp) \
			WRITE_VCBUS_REG( \
				VD2_BLEND_SRC_CTRL + \
				vd_layer[1].misc_reg_offt, 0); \
		WRITE_VCBUS_REG( \
			vd_layer[1].vd_afbc_reg.afbc_enable, 0); \
		WRITE_VCBUS_REG( \
			vd_layer[1].vd_mif_reg.vd_if0_gen_reg, 0); \
		if (cur_dev->max_vd_layers == 3) { \
			if (!legacy_vpp) \
				WRITE_VCBUS_REG( \
					VD3_BLEND_SRC_CTRL + \
					vd_layer[2].misc_reg_offt, 0); \
			WRITE_VCBUS_REG( \
				vd_layer[2].vd_afbc_reg.afbc_enable, 0); \
			WRITE_VCBUS_REG( \
				vd_layer[2].vd_mif_reg.vd_if0_gen_reg, 0); \
		} \
		pr_info("VIDEO: disable_video_all_layer_nodelay()\n"); \
	} while (0)

static void disable_video_all_layer_nodelay_t6w(void)
{
	u32 vfcd_top_ctrl0, vfcd_top_ctrl2;

	vfcd_top_ctrl0 = vd_layer[0].vd_hw_vfcd_reg.vfcd_top_ctrl0;
	vfcd_top_ctrl2 = vd_layer[0].vd_hw_vfcd_reg.vfcd_top_ctrl2;
	CLEAR_VCBUS_REG_MASK(VPP_MISC + cur_dev->vpp_off,
		VPP_VD1_PREBLEND | VPP_VD2_PREBLEND |
		VPP_VD2_POSTBLEND | VPP_VD1_POSTBLEND);
	WRITE_VCBUS_REG(VD1_BLEND_SRC_CTRL +
		vd_layer[0].misc_reg_offt, 0);
	WRITE_VCBUS_REG_BITS(vfcd_top_ctrl0, 0, 16, 2);
	WRITE_VCBUS_REG_BITS(vfcd_top_ctrl2, 0, 31, 1);
	WRITE_VCBUS_REG(VD2_BLEND_SRC_CTRL +
		vd_layer[1].misc_reg_offt, 0);
	vfcd_top_ctrl0 = vd_layer[1].vd_hw_vfcd_reg.vfcd_top_ctrl0;
	vfcd_top_ctrl2 = vd_layer[1].vd_hw_vfcd_reg.vfcd_top_ctrl2;
	WRITE_VCBUS_REG_BITS(vfcd_top_ctrl0, 0, 16, 2);
	WRITE_VCBUS_REG_BITS(vfcd_top_ctrl2, 0, 31, 1);
	pr_info("VIDEO: disable_video_all_layer_nodelay()\n");
}

static void disable_video_layer_s5(u32 layer_id, u32 async)
{
	int i;
	u32 layer_id_temp;
	struct video_layer_s *layer = NULL;

	if (!async) {
		/* disable vd blend */
		if (layer_id == 0) {
			layer =  &vd_layer[layer_id];
			for (i = 0; i < layer->slice_num; i++) {
				WRITE_VCBUS_REG
					(vd_proc_reg.vd_afbc_reg[i].afbc_enable, 0);
				WRITE_VCBUS_REG
					(vd_proc_reg.vd_mif_reg[i].vd_if0_gen_reg, 0);
			}
		} else {
			layer_id_temp = layer_id;
			layer_id_temp += SLICE_NUM - 1;
			WRITE_VCBUS_REG
				(vd_proc_reg.vd_afbc_reg[layer_id_temp].afbc_enable, 0);
			WRITE_VCBUS_REG
				(vd_proc_reg.vd_mif_reg[layer_id_temp].vd_if0_gen_reg, 0);
		}
	}
	switch (layer_id) {
	case 0:
		VIDEO_LAYER_OFF();
		VD1_MEM_POWER_OFF();
		break;
	case 1:
		VIDEO_LAYER2_OFF();
		VD2_MEM_POWER_OFF();
		break;
	case 2:
		VIDEO_LAYER3_OFF();
		VD3_MEM_POWER_OFF();
		break;
	}
	if (vd_layer[layer_id].global_debug & DEBUG_FLAG_BASIC_INFO)
		pr_info("VIDEO(%d): DisableVideoLayer()\n", layer_id);
}

static void disable_video_all_layer_nodelay_s5(void)
{
	int i = 0;
	struct video_layer_s *layer = NULL;

	layer =  &vd_layer[0];

	for (i = 0; i < layer->slice_num; i++) {
		WRITE_VCBUS_REG(vd_proc_reg.vd_afbc_reg[i].afbc_enable, 0);
		WRITE_VCBUS_REG(vd_proc_reg.vd_mif_reg[i].vd_if0_gen_reg, 0);
	}
	WRITE_VCBUS_REG(vd_proc_reg.vd_afbc_reg[SLICE_NUM].afbc_enable, 0);
	WRITE_VCBUS_REG(vd_proc_reg.vd_mif_reg[SLICE_NUM].vd_if0_gen_reg, 0);
}

#ifdef CONFIG_AMLOGIC_VPU
void dv_mem_power_off(enum vpu_mod_e mode)
{
#ifdef DV_PWR
	unsigned long flags;
#endif
	unsigned int dv_flag;

	if (mode == VPU_DOLBY0)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY0;
	else if (mode == VPU_DOLBY1A)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1A;
	else if (mode == VPU_DOLBY1B)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1B;
	else if (mode == VPU_DOLBY2)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY2;
	else if (mode == VPU_DOLBY_CORE3)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY_CORE3;
	else if (mode == VPU_PRIME_DOLBY_RAM)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_PRIME_DOLBY;
	else
		return;
	/*currently power function not ok*/
#ifdef DV_PWR
	spin_lock_irqsave(&delay_work_lock, flags);
	vpu_delay_work_flag |= dv_flag;
	dv_mem_power_off_count = DV_MEM_POWEROFF_DELAY;
	spin_unlock_irqrestore(&delay_work_lock, flags);
#endif
}
EXPORT_SYMBOL(dv_mem_power_off);

void dv_mem_power_on(enum vpu_mod_e mode)
{
	unsigned long flags;
	unsigned int dv_flag;
	static struct vpu_dev_s *p_dev;

	if (mode == VPU_DOLBY0) {
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY0;
		p_dev = vpu_dolby0;
	} else if (mode == VPU_DOLBY1A) {
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1A;
		p_dev = vpu_dolby1a;
	} else if (mode == VPU_DOLBY1B) {
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1B;
		p_dev = vpu_dolby1b;
	} else if (mode == VPU_DOLBY2) {
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY2;
		p_dev = vpu_dolby2;
	} else if (mode == VPU_DOLBY_CORE3) {
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY_CORE3;
		p_dev = vpu_dolby_core3;
	} else if (mode == VPU_PRIME_DOLBY_RAM) {
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_PRIME_DOLBY;
		p_dev = vpu_prime_dolby_ram;
	} else {
		return;
	}
	spin_lock_irqsave(&delay_work_lock, flags);
	vpu_delay_work_flag &= ~dv_flag;
	spin_unlock_irqrestore(&delay_work_lock, flags);
	vpu_dev_mem_power_on(p_dev);
}
EXPORT_SYMBOL(dv_mem_power_on);

/*get mem power status on the way*/
int get_dv_mem_power_flag(enum vpu_mod_e mode)
{
#ifdef DV_PWR
	unsigned long flags;
#endif
	unsigned int dv_flag;
	int ret = VPU_MEM_POWER_ON;

	if (mode == VPU_DOLBY0)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY0;
	else if (mode == VPU_DOLBY1A)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1A;
	else if (mode == VPU_DOLBY1B)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1B;
	else if (mode == VPU_DOLBY2)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY2;
	else if (mode == VPU_DOLBY_CORE3)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_DOLBY_CORE3;
	else if (mode == VPU_PRIME_DOLBY_RAM)
		dv_flag = VPU_DELAYWORK_MEM_POWER_OFF_PRIME_DOLBY;
	else
		return -1;
	/*currently power function not ok*/
#ifndef DV_PWR
	return ret;
#else
	spin_lock_irqsave(&delay_work_lock, flags);
	if (vpu_delay_work_flag & dv_flag)
		ret = VPU_MEM_POWER_DOWN;
	spin_unlock_irqrestore(&delay_work_lock, flags);
	return ret;
#endif
}
EXPORT_SYMBOL(get_dv_mem_power_flag);

/*get vpu mem power status*/
int get_dv_vpu_mem_power_status(enum vpu_mod_e mode)
{
	int ret = VPU_MEM_POWER_ON;
	static struct vpu_dev_s *p_dev;

	if (mode == VPU_DOLBY0)
		p_dev = vpu_dolby0;
	else if (mode == VPU_DOLBY1A)
		p_dev = vpu_dolby1a;
	else if (mode == VPU_DOLBY1B)
		p_dev = vpu_dolby1b;
	else if (mode == VPU_DOLBY2)
		p_dev = vpu_dolby2;
	else if (mode == VPU_DOLBY_CORE3)
		p_dev = vpu_dolby_core3;
	else if (mode == VPU_PRIME_DOLBY_RAM)
		p_dev = vpu_prime_dolby_ram;
	else
		return ret;
	/*currently power function not ok*/
#ifndef DV_PWR
	return ret;
#else
	ret = vpu_dev_mem_pd_get(p_dev);
	return ret;
#endif
}
EXPORT_SYMBOL(get_dv_vpu_mem_power_status);
#endif

/*********************************************************/
static struct vframe_pic_mode_s gpic_info[MAX_VD_LAYERS];
u32 reference_zorder = 128;
//static int param_vpp_num = VPP_MAX;
u32 vpp_hold_line[VPP_MAX] = {8, 8, 8, 8};
//static u32 cur_vpp_num = MAX_VPP_NUM;
static unsigned int cur_vf_flag[MAX_VPP_NUM];
static u32 vpp_ofifo_size = 0x1000;
static u32 conv_lbuf_len[MAX_VD_LAYER] = {0x100, 0x100, 0x100};

static const enum f2v_vphase_type_e vpp_phase_table[4][3] = {
	{F2V_P2IT, F2V_P2IB, F2V_P2P},	/* VIDTYPE_PROGRESSIVE */
	{F2V_IT2IT, F2V_IT2IB, F2V_IT2P},	/* VIDTYPE_INTERLACE_TOP */
	{F2V_P2IT, F2V_P2IB, F2V_P2P},
	{F2V_IB2IT, F2V_IB2IB, F2V_IB2P}	/* VIDTYPE_INTERLACE_BOTTOM */
};

static const u8 skip_tab[6] = { 0x24, 0x04, 0x68, 0x48, 0x28, 0x08 };

bool video_mute_on[MAX_VD_LAYER];
bool video_mute_on_vcbus[MAX_VD_LAYER];
/* 0: mute off, 1: mute on */
static int video_mute_status[MAX_VD_LAYER];
static bool output_mute_on;
/* 0: mute off, 1: vpp mute on 2:dv mute on */
static int output_mute_status;
static int debug_flag_3d = 0xf;
static  int vd1_matrix;

static int video_testpattern_status[MAX_VD_LAYER];
static int postblend_testpattern_status = VIDEO_TESTPATTERN_OFF;
static bool vdx_test_pattern_on[MAX_VD_LAYER];
static bool postblend_test_pattern_on;
static u32 vdx_color[MAX_VD_LAYER];
static u32 postblend_color;

static u32 bypass_mute;
u32 g_mosaic_mode;
static s32 pic_axis_get[4][4];
static s32 pic_axis_set[4][4];
#define PIC_AXIS_INVALID (-4096)

bool is_dovi_tv_on(void)
{
#ifndef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	return false;
#else
	return ((is_meson_txlx_package_962X() ||
		is_meson_tm2_cpu() ||
		is_meson_t7_cpu() ||
		is_meson_t3_cpu() ||
		is_meson_t5w_cpu() ||
		is_meson_t5m_cpu() ||
		is_meson_t3x_cpu() ||
		is_meson_t6w_cpu() ||
		is_meson_t6x_cpu()) &&
		!is_amdv_stb_mode() && is_amdv_on());
#endif
}

#ifdef CONFIG_AMLOGIC_MEDIA_FRC
void update_frc_in_size(struct video_layer_s *layer)
{
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		update_frc_in_size_s5(layer);
	} else {
		if (!layer || !layer->next_frame_par)
			return;
		layer->next_frame_par->frc_h_size = layer->next_frame_par->nnhf_input_w;
		layer->next_frame_par->frc_v_size = layer->next_frame_par->nnhf_input_h;
	}
}
#endif
struct video_dev_s *get_video_cur_dev(void)
{
	return cur_dev;
}

u32 get_video_enabled(u8 layer_id)
{
	u32 global_output = 0;

	switch (layer_id) {
	case 0:
		global_output = vd_layer[0].enabled &&
			vd_layer[0].global_output &&
			!vd_layer[0].force_disable;
		break;
	case 1:
		if (vd_layer[1].vpp_index == VPP0)
			global_output = vd_layer[1].enabled &&
				vd_layer[1].global_output &&
				!vd_layer[1].force_disable;
		else if (vd_layer_vpp[0].layer_id == 1 &&
			vd_layer_vpp[0].vpp_index != VPP0)
			global_output =  vd_layer_vpp[0].enabled &&
				vd_layer_vpp[0].global_output &&
				!vd_layer_vpp[0].force_disable;
		break;
	case 2:
		if (vd_layer[2].vpp_index == VPP0)
			global_output = vd_layer[2].enabled &&
				vd_layer[2].global_output &&
				!vd_layer[2].force_disable;
		else if (vd_layer_vpp[0].layer_id == 2 &&
			vd_layer_vpp[0].vpp_index != VPP0)
			global_output = vd_layer_vpp[0].enabled &&
				vd_layer_vpp[0].global_output &&
				!vd_layer_vpp[0].force_disable;
		else if (vd_layer_vpp[1].layer_id == 2 &&
			vd_layer_vpp[1].vpp_index != VPP0)
			global_output = vd_layer_vpp[1].enabled &&
				vd_layer_vpp[1].global_output &&
				!vd_layer_vpp[1].force_disable;
		break;
	default:
		break;
	}
	return global_output;
}
EXPORT_SYMBOL(get_video_enabled);

void set_video_enabled(u32 value, u32 index)
{
	u32 disable_video = value ? 0 : 1;
	struct video_layer_s *layer = NULL;

	if (index >= MAX_VD_LAYER)
		return;
	layer = get_layer_by_layer_id(index);

	if (!layer)
		return;
	layer->global_output = value;
	if (index == 0)
		_video_set_disable(disable_video);
	else
		_videopip_set_disable(index, disable_video);
}
EXPORT_SYMBOL(set_video_enabled);

bool get_disable_video_flag(enum vd_path_e vd_path)
{
	if (vd_path == VD1_PATH)
		return vd_layer[0].disable_video == VIDEO_DISABLE_NORMAL;
	else if (vd_path == VD2_PATH)
		return vd_layer[1].disable_video == VIDEO_DISABLE_NORMAL;
	else if (vd_path == VD3_PATH)
		return vd_layer[2].disable_video == VIDEO_DISABLE_NORMAL;
	return false;
}
EXPORT_SYMBOL(get_disable_video_flag);

u32 get_video_onoff_state(u8 layer_id)
{
	u32 state = VIDEO_ENABLE_STATE_IDLE;

	switch (layer_id) {
	case 0:
		state = vd_layer[0].onoff_state;
		break;
	case 1:
		if (vd_layer[1].vpp_index == VPP0)
			state = vd_layer[1].onoff_state;
		else if (vd_layer_vpp[0].layer_id == 1 &&
			vd_layer_vpp[0].vpp_index != VPP0)
			state =  vd_layer_vpp[0].onoff_state;
		break;
	case 2:
		if (vd_layer[2].vpp_index == VPP0)
			state = vd_layer[2].onoff_state;
		else if (vd_layer_vpp[0].layer_id == 2 &&
			vd_layer_vpp[0].vpp_index != VPP0)
			state =  vd_layer_vpp[0].onoff_state;
		else if (vd_layer_vpp[1].layer_id == 2 &&
			vd_layer_vpp[1].vpp_index != VPP0)
			state =  vd_layer_vpp[1].onoff_state;
		break;
	default:
		break;
	}
	return state;
}

struct video_layer_s *get_vd_layer(u8 layer_id)
{
	struct video_layer_s *layer = &vd_layer[layer_id];

	if (is_vpp0(layer_id))
		/* single vpp */
		layer = &vd_layer[layer_id];
	else if (is_vpp1(layer_id))
		layer = &vd_layer_vpp[VPP1 - 1];
	else if (is_vpp2(layer_id))
		layer = &vd_layer_vpp[VPP2 - 1];
	return layer;
}

void update_vd_src_info(u8 layer_id,
							u32 src_width, u32 src_height,
							u32 compWidth, u32 compHeight)
{
	struct video_layer_s *layer = get_vd_layer(layer_id);

	layer->src_width = src_width;
	layer->src_height = src_height;
	layer->compWidth = compWidth;
	layer->compHeight = compHeight;
}

static bool is_layer_8k_to_4k_input(u8 layer_id)
{
	bool video_en = false;
	ulong vdec_output, vd_input;
	struct video_layer_s *layer = get_vd_layer(layer_id);

	if (layer->new_vframe_count)
		video_en = true;
	if (!video_en)
		return false;

	if ((layer->compWidth && layer->compHeight) &&
		(layer->compWidth * layer->compHeight >=
		layer->src_width * layer->src_height))
		vdec_output = layer->compWidth * layer->compHeight;
	else
		vdec_output = layer->src_width * layer->src_height;
	/* check decoder is 8K */
	if (vdec_output < 7680 * 4320 * vdec_out_size_threshold_8k / 10)
		return false;
	vd_input = layer->src_width * layer->src_height;
	if (vd_input >= 3840 * 2160 * vpp_in_size_threshold_8k / 10)
		return true;
	else
		return false;
}

static bool is_layer_4k_to_4k_input(u8 layer_id)
{
	bool video_en = false;
	ulong vdec_output, vd_input;
	struct video_layer_s *layer = get_vd_layer(layer_id);

	if (layer->new_vframe_count)
		video_en = true;
	if (!video_en)
		return false;
	/* only need adjust for none afbc case */
	if ((layer->compWidth && layer->compHeight) &&
		(layer->compWidth * layer->compHeight >=
		layer->src_width * layer->src_height))
		vdec_output = 0;
	/* layer->compWidth * layer->compHeight; */
	else
		vdec_output = layer->src_width * layer->src_height;
	/* check decoder is 4K */
	if (vdec_output < 3840 * 2160 * vdec_out_size_threshold_4k / 10)
		return false;
	vd_input = layer->src_width * layer->src_height;
	if (vd_input >= 3840 * 2160 * vpp_in_size_threshold_4k / 10)
		return true;
	else
		return false;
}

#ifdef CHECK_LATER
bool is_bandwidth_policy_hit(u8 layer_id, struct vframe_s *vf, u32 *vpp_flags)
{
	struct video_layer_s *layer = NULL;
	static bool re_trigger;
	bool hit_8k_to_4k[3] = {false};
	bool hit_4k_to_4k[3] = {false};

	if (video_is_meson_t7_cpu()) {
		layer = get_vd_layer(0);
		if (is_layer_8k_to_4k_input(layer->layer_id))
			hit_8k_to_4k[0] = true;

		layer = get_vd_layer(1);
		if (is_layer_8k_to_4k_input(layer->layer_id)) {
			hit_8k_to_4k[1] = true;
			/* vd1 re-trigger */
			if (!re_trigger) {
				vd_layer[0].property_changed = true;
				re_trigger = true;
			}
		}
		layer = get_vd_layer(2);
		if (is_layer_8k_to_4k_input(layer->layer_id)) {
			hit_8k_to_4k[2] = true;
			/* vd1 re-trigger */
			if (!re_trigger) {
				vd_layer[0].property_changed = true;
				re_trigger = true;
			}
		}
		pr_info("hit_8k_to_4k[0/1/2]=%d %d %d\n",
			hit_8k_to_4k[0],
			hit_8k_to_4k[1],
			hit_8k_to_4k[2]);

		if (layer_id == 0 && hit_8k_to_4k[0] &&
			(hit_8k_to_4k[1] ||
			hit_8k_to_4k[2])) {
			re_trigger = false;
			vd_layer[0].property_changed = false;
			pr_info("vd1 hit 8k to 4k input!\n");
			return true;
		}

		layer = get_vd_layer(0);
		if (is_layer_4k_to_4k_input(layer->layer_id))
			hit_4k_to_4k[0] = true;
		layer = get_vd_layer(1);
		if (is_layer_4k_to_4k_input(layer->layer_id))
			hit_4k_to_4k[1] = true;
		layer = get_vd_layer(2);
		if (is_layer_4k_to_4k_input(layer->layer_id))
			hit_4k_to_4k[2] = true;

		pr_info("hit_4k_to_4k[0/1/2]=%d, %d %d\n",
			hit_4k_to_4k[0],
			hit_4k_to_4k[1],
			hit_4k_to_4k[2]);

		if (layer_id == 1 &&
			hit_4k_to_4k[0] &&
			hit_4k_to_4k[1]) {
			pr_info("vd%d hit 4k to 4k input!\n",
				layer_id + 1);
			re_trigger = false;
			return true;
		}

		if (layer_id == 2 &&
			hit_4k_to_4k[2] &&
			hit_4k_to_4k[0]) {
			pr_info("vd%d hit 4k to 4k input!\n",
				layer_id + 1);
			re_trigger = false;
			return true;
		}
	}
	return false;
}
#else
bool is_bandwidth_policy_hit(u8 layer_id, struct vframe_s *vf, u32 *vpp_flags)
{
	struct video_layer_s *layer = NULL;
	static bool re_trigger;
	bool hit_vskip[3] = {false};
	int input_hz = 0, output_hz = 0;

	if (video_is_meson_t7_cpu()) {
		layer = get_vd_layer(0);
		if (is_layer_8k_to_4k_input(layer->layer_id) ||
			(is_layer_4k_to_4k_input(layer->layer_id)))
			hit_vskip[0] = true;

		layer = get_vd_layer(1);
		if (is_layer_8k_to_4k_input(layer->layer_id) ||
			is_layer_4k_to_4k_input(layer->layer_id)) {
			hit_vskip[1] = true;
			/* vd1 re-trigger */
			if (!re_trigger) {
				vd_layer[0].property_changed = true;
				re_trigger = true;
				pr_info("vd%d hit larger than 4k to 4k input! hit_vskip[1]=%d\n",
					layer_id, hit_vskip[1]);
			}
		}
		layer = get_vd_layer(2);
		if (is_layer_8k_to_4k_input(layer->layer_id) ||
			is_layer_4k_to_4k_input(layer->layer_id)) {
			hit_vskip[2] = true;
			/* vd1 re-trigger */
			if (!re_trigger) {
				vd_layer[0].property_changed = true;
				re_trigger = true;
				pr_info("vd%d hit larger than 4k to 4k input! hit_vskip[2]=%d\n",
					layer_id, hit_vskip[2]);
			}
		}
		if (layer_id == 0 && hit_vskip[0] &&
			(hit_vskip[1] ||
			hit_vskip[2])) {
			re_trigger = false;
			vd_layer[0].property_changed = false;
			pr_info("line=%d,vd%d hit larger than 4k to 4k input! hit_vskip=%d, %d, %d\n",
				__LINE__,
				layer_id,
				hit_vskip[0],
				hit_vskip[1],
				hit_vskip[2]);
			return true;
		}
		if ((layer_id == 1 && hit_vskip[1]) &&
			(hit_vskip[0] ||
			hit_vskip[2])) {
			pr_info("line=%d,vd%d hit larger than 4k to 4k input! hit_vskip=%d, %d, %d\n",
				__LINE__,
				layer_id,
				hit_vskip[0],
				hit_vskip[1],
				hit_vskip[2]);
			return true;
		}
	}
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		const struct vinfo_s *vinfo = get_current_vinfo();

		/* for mosaic mode 1080p100 1080p120hz need vskip= 1*/
		/* for 4k120hz not supported */
		layer = get_vd_layer(0);
		if (layer->mosaic_mode) {
			/* > 1080p60 output, for 1080p120hz */
			if ((vinfo->width >= 1920 && vinfo->height >= 1080 &&
				(vinfo->sync_duration_num /
				vinfo->sync_duration_den > 60)) &&
				(vinfo->width < 3840 && vinfo->height < 2160))
				return true;
		}
		if (video_is_meson_t3x_cpu() && layer_id == 1) {
			layer = get_vd_layer(layer_id);
			if (is_layer_8k_to_4k_input(layer->layer_id)) {
				vd_layer[layer_id].property_changed = true;
				if (debug_flag & DEBUG_FLAG_BASIC_INFO)
					pr_info("vd%d hit larger than 8k to 4k input!\n",
						layer_id);
				return true;
			}
		}

		layer = get_vd_layer(layer_id);
		if (vf->duration != 0)
			input_hz = (96000 + vf->duration / 2) / vf->duration;
		output_hz = vinfo->sync_duration_num / vinfo->sync_duration_den + 1;

		/* 8k60hz input + 120hz output */
		if (is_layer_8k_to_4k_input(layer->layer_id) &&
		    (vf->type & VIDTYPE_COMPRESS) &&
		    !(vf->type & VIDTYPE_NO_DW) &&
		    input_hz >= 60 &&
		    output_hz >= 120)
			*vpp_flags |= VPP_FLAG_FORCE_NO_COMPRESS;

	}
	return false;
}
#endif

bool is_di_on(void)
{
	bool ret = false;

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if ((dil_get_diff_ver_flag() == DI_DRV_DEINTERLACE) &&
	    (DI_POST_REG_RD(DI_IF1_GEN_REG) & 0x1))
		ret = true;
#endif
	return ret;
}

bool is_di_post_on(void)
{
	bool ret = false;

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if ((dil_get_diff_ver_flag() == DI_DRV_DEINTERLACE) &&
	    (DI_POST_REG_RD(DI_POST_CTRL) & 0x100))
		ret = true;
#endif
	return ret;
}

bool is_di_post_link_on(void)
{
	bool ret = false;

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if ((dil_get_diff_ver_flag() == DI_DRV_DEINTERLACE) &&
	    (DI_POST_REG_RD(DI_POST_CTRL) & 0x1000))
		ret = true;
#endif
	return ret;
}

bool is_di_post_mode(struct vframe_s *vf)
{
	bool ret = false;

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if ((dil_get_diff_ver_flag() == DI_DRV_DEINTERLACE) &&
	    vf && IS_DI_POST(vf->type))
		ret = true;
#endif
	return ret;
}

bool is_plink_source(struct vframe_s *vf)
{
#ifdef ENABLE_PLINK
	if (vf && pvpp_check_vf(vf) > 0 &&
	    (vf->vf_ext || IS_DI_PSTLINK(vf->di_flag)))
		return true;
#endif
	return false;
}

bool is_plink_on(struct video_layer_s *layer)
{
	if (!layer)
		return false;
	return layer->plink_en;
}

#ifdef ENABLE_PLINK
bool is_plink_available(struct vframe_s *vf)
{
	if (pvpp_check_vf(vf) > 0 &&
	    pvpp_check_act(IS_DI_PSTLINK(vf->di_flag) ? true : false) > 0)
		return true;
	return false;
}
#endif

bool is_frc_link_on(struct video_layer_s *layer)
{
	if (!layer)
		return false;
	return layer->frc_link_en;
}

#ifdef ENABLE_DPSS_FRC
#ifdef AMLOGIC_MEDIA_DPSS
bool is_frc_link_source(struct vframe_s *vf)
{
	if (vf && frclink_vpp_check_vf(vf) > 0 &&
		IS_FRC_LINK(vf->type_ext))
		return true;

	return false;
}

bool is_frc_link_available(struct vframe_s *vf)
{
	if (frclink_vpp_check_vf(vf) > 0 &&
	    frclink_vpp_check_act())
		return true;
	return false;
}
#endif
#endif

static bool is_afbc_enabled_t6w(u8 layer_id)
{
	struct video_layer_s *layer = &vd_layer[layer_id];
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	u32 value = 0;

	//reg_afbc_vd_sel 1:afbc_dec 2:nor_rdmif 3:afrc
	value = READ_VCBUS_REG(vd_vfcd_reg->vfcd_top_ctrl0);
	value = (value & 0x30000) >> 16;
	return (value == 1) ? true : false;
}

bool is_afbc_enabled(u8 layer_id)
{
	struct video_layer_s *layer = NULL;
	u32 value;

	if (layer_id >= MAX_VD_LAYER)
		return -1;

	layer = &vd_layer[layer_id];
	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		return is_afbc_enabled_t6w(layer_id);
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		if (layer_id == MAX_VD_CHAN_S5 - 1)
			layer_id += SLICE_NUM - 1;
		value = READ_VCBUS_REG(vd_proc_reg.vd_afbc_reg[layer_id].afbc_enable);
	} else {
		value = READ_VCBUS_REG(layer->vd_afbc_reg.afbc_enable);
	}
	return (value & 0x100) ? true : false;
}

bool is_local_vf(struct vframe_s *vf)
{
	if (vf &&
	    (vf == &vf_local[0] ||
	     vf == &vf_local2 ||
	     vf == &vf_local[1] ||
	     vf == &vf_local[2]))
		return true;

	/* FIXEME: remove gvideo_recv */
	if (vf && gvideo_recv[0] &&
	    vf == &gvideo_recv[0]->local_buf)
		return true;
	if (vf && gvideo_recv[1] &&
	    vf == &gvideo_recv[1]->local_buf)
		return true;
	if (vf && gvideo_recv[2] &&
	    vf == &gvideo_recv[2]->local_buf)
		return true;
	if (vf && gvideo_recv_vpp[0] &&
	    vf == &gvideo_recv_vpp[0]->local_buf)
		return true;
	if (vf && gvideo_recv_vpp[1] &&
	    vf == &gvideo_recv_vpp[1]->local_buf)
		return true;
	return false;
}

/*********************************************************
 * vd HW APIs
 *********************************************************/
void vpu_module_clk_enable(u32 vpp_index, u32 module, bool async)
{
	if (!cur_dev->power_ctrl)
		return;
	u32 vpp_sc_gclk_ctrl, vd2_sc_gclk_ctrl, vd1_hdr2_clk_gate,
		vd2_hdr2_clk_gate, osd2_hdr2_clk_gate, vpp_pi_gclk_ctrl,
		safa_pps_gate_ctrl;
	/*t6w dolby clk gate influence hdr*/
	if (video_is_meson_t6w_cpu() && module == DV_TVCORE)
		return;
	if (video_is_meson_txhd2_cpu() || video_is_meson_s1a_cpu() ||
		video_is_meson_s7_cpu() || video_is_meson_s7d_cpu() ||
		video_is_meson_s6_cpu()) {
		vpp_sc_gclk_ctrl = VPP_SC_GCLK_CTRL;
		vd2_sc_gclk_ctrl = VD2_SC_GCLK_CTRL;
	} else {
		vpp_sc_gclk_ctrl = VPP_SC_GCLK_CTRL_T7;
		vd2_sc_gclk_ctrl = VD2_SC_GCLK_CTRL_T7;
	}
	if (video_is_meson_t6d_cpu()) {
		vd1_hdr2_clk_gate = VD1_HDR2_CLK_GATE_T6D;
		vd2_hdr2_clk_gate = VD2_HDR2_CLK_GATE_T6D;
	}  else if (video_is_meson_t6w_cpu()) {
		vd1_hdr2_clk_gate = DOLBY_HDR2_CLK_GATE;
		vd2_hdr2_clk_gate = VD2_HDR2_CLK_GATE_T6D;
	} else {
		vd1_hdr2_clk_gate = VD1_HDR2_CLK_GATE;
		vd2_hdr2_clk_gate = VD2_HDR2_CLK_GATE;
	}
	if (video_is_meson_t5m_cpu() || video_is_meson_t6d_cpu() ||
		video_is_meson_t6w_cpu())
		osd2_hdr2_clk_gate = OSD2_HDR2_CLK_GATE_T5M;
	else
		osd2_hdr2_clk_gate = OSD2_HDR2_CLK_GATE;
	if (module >= SAFA_PI && module <= SAFA_PREV) {
		if (!cur_dev->vd1_vsr_safa_support)
			return;
		vpp_pi_gclk_ctrl = VPP_PI_GCLK_CTRL;
		safa_pps_gate_ctrl = SAFA_PPS_GATE_CTRL;
		if (video_is_meson_s6_cpu())
			safa_pps_gate_ctrl = S6_SAFA_PPS_GATE_CTRL;
		else if (video_is_meson_t6d_cpu())
			safa_pps_gate_ctrl = T6D_SAFA_PPS_GATE_CTRL;
		else if (video_is_meson_t6w_cpu())
			safa_pps_gate_ctrl = T6W_SAFA_PPS_GATE_CTRL;
	}
	if (async) {
		switch (module) {
		case VD1_SCALER:
			WRITE_VCBUS_REG_BITS
			(vpp_sc_gclk_ctrl,
			0x0, 0, 16);
		break;
		case VD2_SCALER:
			WRITE_VCBUS_REG_BITS
			(vd2_sc_gclk_ctrl,
			0x0, 0, 16);
		break;
		case SR0:
			WRITE_VCBUS_REG_BITS
			(VPP_SRSCL_GCLK_CTRL,
			0x0, 0, 8);
		break;
		case SR1:
			WRITE_VCBUS_REG_BITS
			(VPP_SRSCL_GCLK_CTRL,
			0x0, 8, 8);
		break;
		case VD1_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(vd1_hdr2_clk_gate,
			0x0, 0, 30);
		break;
		case VD2_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(vd2_hdr2_clk_gate,
			0x0, 0, 30);
		break;
		case OSD1_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(OSD1_HDR2_CLK_GATE,
			0x0, 0, 30);
		break;
		case OSD2_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(osd2_hdr2_clk_gate,
			0x0, 0, 30);
		break;
		case SAFA_PI:
			WRITE_VCBUS_REG_BITS
			(vpp_pi_gclk_ctrl,
			0x0, 0, 32);
		break;
		case SAFA_POSTSC:
			WRITE_VCBUS_REG_BITS
			(safa_pps_gate_ctrl,
			0x0, 0, 2);
		break;
		case SAFA_PREH:
			WRITE_VCBUS_REG_BITS
			(safa_pps_gate_ctrl,
			0x0, 8, 2);
		break;
		case SAFA_PREV:
			WRITE_VCBUS_REG_BITS
			(safa_pps_gate_ctrl,
			0x0, 10, 2);
		break;
		case DV_TVCORE:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			1, 4, 1);
		break;
		case DPSS:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			1, 5, 1);
		break;
		case VDIN:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			1, 6, 1);
		break;
		case VPU_INTF:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			1, 7, 1);
		break;
		case DPSS_APB:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			1, 19, 1);
		break;
		}

	} else {
		switch (module) {
		case VD1_SCALER:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vpp_sc_gclk_ctrl,
			0x0, 0, 16);
		break;
		case VD2_SCALER:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd2_sc_gclk_ctrl,
			0x0, 0, 16);
		break;
		case SR0:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPP_SRSCL_GCLK_CTRL,
			0x0, 0, 8);
		break;
		case SR1:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPP_SRSCL_GCLK_CTRL,
			0x0, 8, 8);
		break;
		case VD1_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd1_hdr2_clk_gate,
			0x0, 0, 30);
		break;
		case VD2_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd2_hdr2_clk_gate,
			0x0, 0, 30);
		break;
		case OSD1_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(OSD1_HDR2_CLK_GATE,
			0x0, 0, 30);
		break;
		case OSD2_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(osd2_hdr2_clk_gate,
			0x0, 0, 30);
		break;
		case SAFA_PI:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vpp_pi_gclk_ctrl,
			0x0, 0, 32);
		break;
		case SAFA_POSTSC:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(safa_pps_gate_ctrl,
			0x0, 0, 2);
		break;
		case SAFA_PREH:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(safa_pps_gate_ctrl,
			0x0, 8, 2);
		break;
		case SAFA_PREV:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(safa_pps_gate_ctrl,
			0x0, 10, 2);
		break;
		case DV_TVCORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			1, 4, 1);
		break;
		case DPSS:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			1, 5, 1);
		break;
		case VDIN:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			1, 6, 1);
		break;
		case VPU_INTF:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			1, 7, 1);
		break;
		case DPSS_APB:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			1, 19, 1);
		break;

		}
	}
}

void vpu_module_clk_disable(u32 vpp_index, u32 module, bool async)
{
	if (!cur_dev->power_ctrl)
		return;
	u32 vpp_sc_gclk_ctrl, vd2_sc_gclk_ctrl, vd1_hdr2_clk_gate,
		vd2_hdr2_clk_gate, osd2_hdr2_clk_gate, vpp_pi_gclk_ctrl,
		safa_pps_gate_ctrl;
	/*t6w dolby clk gate influence hdr*/
	if ((video_is_meson_t6w_cpu() || video_is_meson_t6x_cpu()) &&
		module == DV_TVCORE)
		return;
	if (video_is_meson_txhd2_cpu() || video_is_meson_s1a_cpu() ||
		video_is_meson_s7_cpu() || video_is_meson_s7d_cpu() ||
		video_is_meson_s6_cpu()) {
		vpp_sc_gclk_ctrl = VPP_SC_GCLK_CTRL;
		vd2_sc_gclk_ctrl = VD2_SC_GCLK_CTRL;
	} else {
		vpp_sc_gclk_ctrl = VPP_SC_GCLK_CTRL_T7;
		vd2_sc_gclk_ctrl = VD2_SC_GCLK_CTRL_T7;
	}
	if (video_is_meson_t6d_cpu()) {
		vd1_hdr2_clk_gate = VD1_HDR2_CLK_GATE_T6D;
		vd2_hdr2_clk_gate = VD2_HDR2_CLK_GATE_T6D;
	} else if (video_is_meson_t6w_cpu()) {
		vd1_hdr2_clk_gate = DOLBY_HDR2_CLK_GATE;
		vd2_hdr2_clk_gate = VD2_HDR2_CLK_GATE_T6D;
	} else {
		vd1_hdr2_clk_gate = VD1_HDR2_CLK_GATE;
		vd2_hdr2_clk_gate = VD2_HDR2_CLK_GATE;
	}
	if (video_is_meson_t5m_cpu() || video_is_meson_t6d_cpu() ||
		video_is_meson_t6w_cpu())
		osd2_hdr2_clk_gate = OSD2_HDR2_CLK_GATE_T5M;
	else
		osd2_hdr2_clk_gate = OSD2_HDR2_CLK_GATE;

	if (module >= SAFA_PI && module <= SAFA_PREV) {
		if (!cur_dev->vd1_vsr_safa_support)
			return;
		vpp_pi_gclk_ctrl = VPP_PI_GCLK_CTRL;
		safa_pps_gate_ctrl = SAFA_PPS_GATE_CTRL;
		if (video_is_meson_s6_cpu())
			safa_pps_gate_ctrl = S6_SAFA_PPS_GATE_CTRL;
		else if (video_is_meson_t6d_cpu())
			safa_pps_gate_ctrl = T6D_SAFA_PPS_GATE_CTRL;
		else if (video_is_meson_t6w_cpu())
			safa_pps_gate_ctrl = T6W_SAFA_PPS_GATE_CTRL;
	}
	if (async) {
		switch (module) {
		case VD1_SCALER:
			WRITE_VCBUS_REG_BITS
			(vpp_sc_gclk_ctrl,
			0x5554, 0, 16);
		break;
		case VD2_SCALER:
			WRITE_VCBUS_REG_BITS
			(vd2_sc_gclk_ctrl,
			0x5554, 0, 16);
		break;
		case SR0:
			if ((READ_VCBUS_REG(VPP_SRSCL_GCLK_CTRL) &
			    0xff) != 0x05)
				WRITE_VCBUS_REG_BITS
				(VPP_SRSCL_GCLK_CTRL,
				0x05, 0, 8);
		break;
		case SR1:
			if ((READ_VCBUS_REG(VPP_SRSCL_GCLK_CTRL) &
			    0xff00) != 0x0500)
				WRITE_VCBUS_REG_BITS
				(VPP_SRSCL_GCLK_CTRL,
				0x05, 8, 8);
		break;
		case VD1_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(vd1_hdr2_clk_gate,
			0x11555555, 0, 30);
		break;
		case VD2_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(vd2_hdr2_clk_gate,
			0x11555555, 0, 30);
		break;
		case OSD1_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(OSD1_HDR2_CLK_GATE,
			0x11555555, 0, 30);
		break;
		case OSD2_HDR_CORE:
			WRITE_VCBUS_REG_BITS
			(osd2_hdr2_clk_gate,
			0x11555555, 0, 30);
		break;
		case SAFA_PI:
			WRITE_VCBUS_REG_BITS
			(vpp_pi_gclk_ctrl,
			0x55555555, 0, 32);
		break;
		case SAFA_POSTSC:
			WRITE_VCBUS_REG_BITS
			(safa_pps_gate_ctrl,
			0x1, 0, 2);
		break;
		case SAFA_PREH:
			WRITE_VCBUS_REG_BITS
			(safa_pps_gate_ctrl,
			0x1, 8, 2);
		break;
		case SAFA_PREV:
			WRITE_VCBUS_REG_BITS
			(safa_pps_gate_ctrl,
			0x1, 10, 2);
		break;
		case DV_TVCORE:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			0, 4, 1);
		break;
		case DPSS:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			0, 5, 1);
		break;
		case VDIN:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			0, 6, 1);
		break;
		case VPU_INTF:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			0, 7, 1);
		break;
		case DPSS_APB:
			WRITE_VCBUS_REG_BITS
			(VPU_CLK_GATE,
			0, 19, 1);
		break;
		}
	} else {
		switch (module) {
		case VD1_SCALER:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vpp_sc_gclk_ctrl,
			0x5554, 0, 16);
		break;
		case VD2_SCALER:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd2_sc_gclk_ctrl,
			0x5554, 0, 16);
		break;
		case SR0:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPP_SRSCL_GCLK_CTRL,
			0x05, 0, 8);
		break;
		case SR1:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPP_SRSCL_GCLK_CTRL,
			0x05, 8, 8);
		break;
		case VD1_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd1_hdr2_clk_gate,
			0x11555555, 0, 30);
		break;
		case VD2_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd2_hdr2_clk_gate,
			0x11555555, 0, 30);
		break;
		case OSD1_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(OSD1_HDR2_CLK_GATE,
			0x11555555, 0, 30);
		break;
		case OSD2_HDR_CORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(osd2_hdr2_clk_gate,
			0x11555555, 0, 30);
		break;
		case SAFA_PI:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vpp_pi_gclk_ctrl,
			0x55555555, 0, 32);
		break;
		case SAFA_POSTSC:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(safa_pps_gate_ctrl,
			0x1, 0, 2);
		break;
		case SAFA_PREH:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(safa_pps_gate_ctrl,
			0x1, 8, 2);
		break;
		case SAFA_PREV:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(safa_pps_gate_ctrl,
			0x1, 10, 2);
		break;
		case DV_TVCORE:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			0, 4, 1);
		break;
		case DPSS:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			0, 5, 1);
		break;
		case VDIN:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			0, 6, 1);
		break;
		case VPU_INTF:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			0, 7, 1);
		break;
		case DPSS_APB:
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPU_CLK_GATE,
			0, 19, 1);
		break;
		}
	}
}

void safe_switch_videolayer(u8 layer_id, bool on, bool async)
{
	if (debug_flag & DEBUG_FLAG_BASIC_INFO) {
		if (layer_id == 0xff)
			pr_info("VID: VD all %s with async %s\n",
				 on ? "on" : "off",
				 async ? "true" : "false");
		else
			pr_info("VID: VD%d %s with async %s\n",
				 layer_id,
				 on ? "on" : "off",
				 async ? "true" : "false");
	}

	if (layer_id == 0) {
		if (on) {
			enable_video_layer();
		} else {
			vd_layer[0].need_disable_frc_link = true;
			atomic_set(&vd_layer[0].disable_frc_link_done, 0);
			vd_layer[0].property_changed = true;
			force_axi_path_update = true;
			if (debug_flag & DEBUG_FLAG_PLINK)
				pr_info("%s: start:need_disable_frc_link %d\n",
					__func__, vd_layer[0].need_disable_frc_link);
			if (cur_dev->display_module == S5_DISPLAY_MODULE)
				disable_video_layer_s5(layer_id, async);
			else
				disable_video_layer(async);
		}
	}

	if (layer_id == 1) {
		if (on) {
			enable_video_layer2();
		} else {
			if (cur_dev->display_module == S5_DISPLAY_MODULE)
				disable_video_layer_s5(layer_id, async);
			else
				disable_video_layer2(async);
		}
	}

	if (layer_id == 2 && cur_dev->max_vd_layers == 3) {
		if (on) {
			enable_video_layer3();
		} else {
			if (cur_dev->display_module == S5_DISPLAY_MODULE) {
				/*coverity[overrun-call] error report*/
				disable_video_layer_s5(layer_id, async);
			} else {
				disable_video_layer3(async);
			}
		}
	}

	if (layer_id == 0xff) {
		if (on) {
			enable_video_layer();
			enable_video_layer2();
			if (cur_dev->max_vd_layers == 3)
				enable_video_layer3();
		} else  if (async) {
			if (cur_dev->display_module == S5_DISPLAY_MODULE) {
				int i;

				for (i = 0; i < cur_dev->max_vd_layers; i++)
					disable_video_layer_s5(i, async);
			} else {
				disable_video_layer(async);
				disable_video_layer2(async);
				if (cur_dev->max_vd_layers == 3)
					disable_video_layer3(async);
			}
		} else {
			if (cur_dev->display_module == T6W_DISPLAY_MODULE)
				disable_video_all_layer_nodelay_t6w();
			else if (cur_dev->display_module == S5_DISPLAY_MODULE)
				disable_video_all_layer_nodelay_s5();
			else
				disable_video_all_layer_nodelay();
		}
	}
}

/*dd path and vpu path share reg. only for t6w, not t6x*/
void update_dd_axi_path_mode(u32 mode)
{
	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("update dd axipath bit8:%d\n", mode);

	dd_path_mode = mode;
	/*vd_layer[0].property_changed = true;*/
}

void update_hdr_axi_path_mode(u32 mode)
{
	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("update hdr axipath bit8:%d\n", mode);

	hdr_path_mode = mode;
	/*vd_layer[0].property_changed = true;*/
}

static u32 pre_dd_path_mode = 0xff;
void dpss_axipath_update(struct video_layer_s *layer)
{
	u8 vpp_index = layer->vpp_index;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;

	/*dd path and vpu path share reg.only for t6w, not t6x*/
	if (is_meson_t6w_cpu()) {
		if (pre_dd_path_mode != dd_path_mode) {
			if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s:axipath bit8-9 %d->%d\n",
					__func__, pre_dd_path_mode, dd_path_mode);
			rdma_wr_bits(VPU_AXIRD_PATH_CTRL, dd_path_mode & 0x3, 8, 2);
			pre_dd_path_mode = dd_path_mode;
		}
	}
}

static void vd1_path_select_t6w(struct video_layer_s *layer,
			    bool vd1_link,
			    bool frc_link, bool di_link)
{
	u8 vpp_index = layer->vpp_index;
	u32 value = 0;
	u32 vfcd_top_value;
	static u32 last_value;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;

	//bit29, 30 reg_soft_rst for frc phase0
	if (layer->frc_bypass_done) {
		vfcd_top_value = cur_dev->rdma_func[0].rdma_rd(vd_vfcd_reg->vfcd_top_ctrl0);
		vfcd_top_value |= 0x60000000;
		rdma_wr(vd_vfcd_reg->vfcd_top_ctrl0, vfcd_top_value);
		vfcd_top_value &= ~0x60000000;
		rdma_wr(vd_vfcd_reg->vfcd_top_ctrl0, vfcd_top_value);
		layer->frc_bypass_done = false;
	}

	if (frc_link) {
		value = 0x0;
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("%s:frc_link=%d %d\n", __func__, value, last_value);
	} else if (di_link) {
		value = 0x4;
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("%s:di_link=%d %d\n", __func__, value, last_value);
	} else if (vd1_link) {
		value = 0x1;
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("%s:vd1_link=%d %d\n", __func__, value, last_value);
	}
	//nr vpp link
	//value = 0x2;
	if (value != last_value) {
		if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
			pr_info("%s:axipath bit0-3 %d\n",  __func__, value);
		rdma_wr_bits(VPU_AXIRD_PATH_CTRL, value, 0, 3);
	}
	last_value = value;
}

static void vd1_path_select(struct video_layer_s *layer,
			    bool afbc, bool di_afbc,
			    bool di_post, bool di_pre_link)
{
	u32 misc_off = layer->misc_reg_offt;
	u8 vpp_index;

	vpp_index = layer->vpp_index;
	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		return;
	if (cur_dev->display_module == T7_DISPLAY_MODULE &&
		!video_is_meson_t6d_cpu())
		return;

	if (!legacy_vpp && !layer->vd1_vd2_mux) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VD1_AFBCD0_MISC_CTRL,
			/* go field sel */
			(0 << 20) |
			/* linebuffer en */
			(0 << 16) |
			/* vd1 -> dolby -> vpp top */
			(0 << 14) |
			/* axi sel: vd1 mif or afbc */
			(((afbc || di_afbc) ? 1 : 0) << 12) |
			/* data sel: vd1 & afbc0 (not osd4) */
			(0 << 11) |
			/* data sel: afbc0 or vd1 */
			((afbc ? 1 : 0) << 10) |
			/* afbc0 to vd1 (not di) */
			((di_afbc ? 1 : 0) << 9) |
			/* vd1 mif to vpp (not di) */
			(0 << 8) |
			/* afbc0 gclk ctrl */
			(0 << 0),
			0, 22);
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if (video_is_meson_txhd2_cpu() || video_is_meson_t6d_cpu())
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VD1_AFBCD0_MISC_CTRL,
					/* txhd2 is two memory, this ram always to afbcd */
					1, 22, 1);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VD1_AFBCD0_MISC_CTRL,
					/* Vd1_afbc0_mem_sel */
					(afbc ? 1 : 0),
					22, 1);
		}
		if (di_post || di_pre_link) {
			if (video_is_meson_txhd2_cpu() || video_is_meson_t6d_cpu()) {
				/* bit10 must set to 0 */
				/* bit9: 0: afbc0 to vd1, 1: afbc0 to di */
				/* bit8: vd1 input is afbc, 1 vd1 input is di*/
				/* bit8 = 1, bit9 = 1 */
				if (video_is_meson_txhd2_cpu() || di_pre_link)
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(VD1_AFBCD0_MISC_CTRL,
						/* vd1 mif to di */
						3, 8, 3);
				else /* TODO: need check bit9 for t6d post-link */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(VD1_AFBCD0_MISC_CTRL,
						/* vd1 mif to di */
						1, 8, 3);
				/* txhd2 not need set go filed*/
			} else {
				/* check di_vpp_out_en bit */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VD1_AFBCD0_MISC_CTRL,
					/* vd1 mif to di(vd1 input is afbc, 1 vd1 input is di) */
					1, 8, 2);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VD1_AFBCD0_MISC_CTRL,
					/* go field select di post */
					1,
					20, 2);
			}
		}
		if (video_is_meson_t6d_cpu())
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VIU_MISC_CTRL0 + misc_off,
			1, 16, 4);
	} else {
		if (!di_post)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VIU_MISC_CTRL0 + misc_off,
				0, 16, 3);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VIU_MISC_CTRL0 + misc_off,
			(afbc ? 1 : 0), 20, 1);
	}
}

static void vdx_path_select(struct video_layer_s *layer,
			    bool afbc, bool di_afbc)
{
	u32 misc_off = layer->misc_reg_offt;
	u8 vpp_index;

	vpp_index = layer->vpp_index;
	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		return;

	if (cur_dev->display_module == T7_DISPLAY_MODULE &&
		!video_is_meson_t6d_cpu())
		return;

	if (!legacy_vpp) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VD2_AFBCD1_MISC_CTRL,
			/* go field sel */
			(0 << 20) |
			/* linebuffer en */
			(0 << 16) |
			/* TODO: vd2 -> dolby -> vpp top ?? */
			(0 << 14) |
			/* axi sel: vd2 mif */
			(((afbc || di_afbc) ? 1 : 0) << 12) |
			/* data sel: vd2 & afbc1 (not osd4) */
			(0 << 11) |
			/* data sel: afbc1 */
			((afbc ? 1 : 0) << 10) |
			/* afbc1 to vd2 (not di) */
			((di_afbc ? 1 : 0)  << 9) |
			/* vd2 mif to vpp (not di) */
			(0 << 8) |
			/* afbc1 gclk ctrl */
			(0 << 0),
			0, 22);
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if (video_is_meson_t6d_cpu())
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VD1_AFBCD0_MISC_CTRL,
					/* txhd2 is two memory, this ram always to afbcd */
					1, 22, 1);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VD2_AFBCD1_MISC_CTRL,
					/* Vd2_afbc0_mem_sel */
					(afbc ? 1 : 0),
					22, 1);
		}
		if (video_is_meson_t6d_cpu())
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VIU_MISC_CTRL0 + misc_off,
			(afbc ? 2 : 3), 20, 4);
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VIU_MISC_CTRL1 + misc_off,
			(afbc ? 2 : 0), 0, 2);
	}
}

static bool is_compress_afbcd(struct video_layer_s *layer)
{
	if (layer->compress_fmt == DDR_AFBC)
		return true;
	else
		return false;
}

#ifdef used_later
static bool is_compress_afrcd(struct video_layer_s *layer)
{
	if (layer->compress_fmt == DDR_AFRC)
		return true;
	else
		return false;
}
#endif

static void vfcd_compress_disable(struct video_layer_s *layer)
{
	u8 vpp_index = layer->vpp_index;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;

	//reg_afbc_vd_sel 1:afbc_dec 2:nor_rdmif 3:afrc 0: disable
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl0,
		0, 16, 2);
	//disable read from ddr
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl2,
		0x0, 31, 1);
}

static void vfcd_compress_enable(struct video_layer_s *layer)
{
	u8 vpp_index = layer->vpp_index;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	u32 afbc_vd_sel = 0;

	//reg_afbc_vd_sel 1:afbc_dec 2:nor_rdmif 3:afrc
	if (layer->compress_fmt == DDR_AFBC)
		afbc_vd_sel = 1;
	else if (layer->compress_fmt == DDR_MIF)
		afbc_vd_sel = 2;
	else if (layer->compress_fmt == DDR_AFRC)
		afbc_vd_sel = 3;
	else if (layer->compress_fmt == DDR_DISABLE)
		afbc_vd_sel = 0;
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl0,
		afbc_vd_sel, 16, 2);
	//enable read from ddr
	if (layer->enabled)
		rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl2,
			0x1, 31, 1);
}

static void get_combine_fmt_mode(u32 plane, u32 fmt, u32 bit,
	u32 luma_only,
	struct combine_fmt_mode_s *fmt_mode)
{
	u32 y_pack_mode;//0:1x 1:2x  2:4x  3:8x  4:16x  5:32x 6:64x
	u32 y_bits_mode;//1:8b 2:16b 3:32b 4:64b 5:128b 9:24b a:40b d:48b
	u32 cb_pack_mode;//0:1x 1:2x  2:4x  3:8x  4:16x  5:32x 6:64x
	u32 cb_bits_mode;//1:8b 2:16b 3:32b 4:64b 5:128b 9:24b a:40b d:48b

	switch ((plane << 8) | (fmt << 4) | bit) {
	case 0x000:
		//444_1p_8b
		y_bits_mode = 9;
		y_pack_mode = 1;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		/* for 8bit luma only */
		if (luma_only) {
			y_bits_mode = 1;
			y_pack_mode = 1;
		}
		break;
	case 0x001:
		//444_1p_10b
		y_bits_mode = 3;
		y_pack_mode = 1;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		/* for 10bit luma only */
		if (luma_only) {
			y_bits_mode = 10;
			y_pack_mode = 0;
		}
		break;
	case 0x003:
		//444_1p_16b
		y_bits_mode = 13;
		y_pack_mode = 1;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		/* for 10bit in 16bit(p010) luma only */
		if (luma_only) {
			y_bits_mode = 2;
			y_pack_mode = 1;
		}
		break;
	case 0x010:
		//422_1p_8b
		y_bits_mode = 2;
		y_pack_mode = 2;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		break;
	case 0x011:
		//422_1p_10b
		y_bits_mode = 10;
		y_pack_mode = 1;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		break;
	case 0x012:
		//422_1p_12b
		y_bits_mode = 9;
		y_pack_mode = 2;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		break;
	case 0x013:
		//422_1p_16b
		y_bits_mode = 3;
		y_pack_mode = 2;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		break;
	case 0x110:
		//422_2p_8b
		y_bits_mode = 1;
		y_pack_mode = 1;
		cb_bits_mode = 2;
		cb_pack_mode = 1;
		break;
	case 0x111:
		//422_2p_10b
		y_bits_mode = 10;
		y_pack_mode = 0;
		cb_bits_mode = 10;
		cb_pack_mode = 0;
		break;
	case 0x112:
		//422_2p_12b
		y_bits_mode = 9;
		y_pack_mode = 0;
		cb_bits_mode = 9;
		cb_pack_mode = 1;
		break;
	case 0x113:
		//422_2p_16b
		y_bits_mode = 2;
		y_pack_mode = 1;
		cb_bits_mode = 3;
		cb_pack_mode = 1;
		break;
	case 0x120:
		//420_2p_8b
		y_bits_mode = 1;
		y_pack_mode = 1;
		cb_bits_mode = 2;
		cb_pack_mode = 1;
		break;
	case 0x121:
		//420_2p_10b, 420_full packet
		y_bits_mode = 10;
		y_pack_mode = 0;
		cb_bits_mode = 10;
		cb_pack_mode = 0;
		break;
	case 0x122:
		//420_2p_12b, 420 10 bit in 12bit
		y_bits_mode = 9;
		y_pack_mode = 0;
		cb_bits_mode = 9;
		cb_pack_mode = 1;
		break;
	case 0x123:
		//420_2p_16b
		y_bits_mode = 2;
		y_pack_mode = 1;
		cb_bits_mode = 3;
		cb_pack_mode = 1;
		break;
	case 0x200:
		//444_3p_8b
		y_bits_mode = 1;
		y_pack_mode = 1;
		cb_bits_mode = 1;
		cb_pack_mode = 1;
		break;
	case 0x202:
		//444_3p_10in12b
		y_bits_mode = 9;
		y_pack_mode = 0;
		cb_bits_mode = 9;
		cb_pack_mode = 0;
		break;
	case 0x220:
		//420_3p_8b
		y_bits_mode = 1;
		y_pack_mode = 1;
		cb_bits_mode = 1;
		cb_pack_mode = 1;
		break;
	case 0x222:
		//420_3p_10in12b
		y_bits_mode = 9;
		y_pack_mode = 0;
		cb_bits_mode = 9;
		cb_pack_mode = 0;
		break;
	default:
		y_bits_mode = 9;
		y_pack_mode = 1;
		cb_bits_mode = 0;
		cb_pack_mode = 0;
		break;
	}
	fmt_mode->y_bits_mode = y_bits_mode;
	fmt_mode->y_pack_mode = y_pack_mode;
	fmt_mode->cb_bits_mode = cb_bits_mode;
	fmt_mode->cb_pack_mode = cb_pack_mode;
	if (debug_flag & DEBUG_FLAG_BASIC_INFO) {
		pr_info("%s,plane=%d, fmt=%d, bit=%d, luma_only=%d\n",
			__func__, plane, fmt, bit, luma_only);
		pr_info("%s,y_bits_mode=%d, y_pack_mode=%d, cb_bits_mode=%d, cb_pack_mode=%d\n",
			__func__, y_bits_mode, y_pack_mode, cb_bits_mode, cb_pack_mode);
	}
}

static void parse_vframe_format(struct video_layer_s *layer,
	struct vframe_s *vf)
{
	u32 fmt = 0, type = 0;
	struct mif_info_s *mif_info_setting;

	mif_info_setting = &layer->mif_info_setting;
	type = vf->type;

	if (type & VIDTYPE_VIU_NV12 || type & VIDTYPE_VIU_NV21)
		fmt = PIX_420;
	else if (type & VIDTYPE_VIU_422)
		fmt = PIX_422;
	else if (type & VIDTYPE_VIU_444 || type & VIDTYPE_RGB_444)
		fmt = PIX_444;

	mif_info_setting->fmt = fmt;
	mif_info_setting->mmu_en = 0;
	if (!glayer_info[layer->layer_id].need_no_compress &&
		(type & VIDTYPE_COMPRESS)) {
		if (vf->type_ext & VIDTYPE_EXT_AFRC_COMPRESS)
			layer->compress_fmt = DDR_AFRC;
		else
			layer->compress_fmt = DDR_AFBC;
	} else {
		layer->compress_fmt = DDR_MIF;
	}
	if (layer->compress_fmt == DDR_AFRC)
		mif_info_setting->mmu_en = vf->afrc_info.mmu_mode_en;

	if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
		pr_info("%s %d layer_id=%d vf->bitdepth=0x%x mmu_en=%d fmt=0x%x, vf->type=0x%x vf->type_ext=0x%x\n",
			__func__, __LINE__, layer->layer_id,
			vf->bitdepth, mif_info_setting->mmu_en,
			fmt, vf->type, vf->type_ext);
}

static void update_vframe_bit(struct video_layer_s *layer,
	struct vframe_s *vf)
{
	u32 bit = 0, type = 0;
	struct mif_info_s *mif_info_setting;

	if (cur_dev->display_module != T6W_DISPLAY_MODULE)
		return;

	mif_info_setting = &layer->mif_info_setting;
	type = vf->type;
	if (layer->next_frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;

	/* P010_MODE only worked when nv21 10bit */
	if (!(type & VIDTYPE_COMPRESS) &&
		(type & VIDTYPE_VIU_NV21 || type & VIDTYPE_VIU_NV12)) {
		//10 bit in 16 bit
		bit = (vf->canvas0_config[0].bit_depth & P010_MODE) ? PIX_10_IN_16BIT : 0;
	}

	if (bit != PIX_10_IN_16BIT) {
		if (type & VIDTYPE_COMPRESS) {
			if (BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10))
				bit = PIX_10BIT;
			else if (BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y12))
				bit = PIX_12BIT;
			else
				bit = PIX_8BIT;
		} else {
			if (BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10)) {
				if ((type & VIDTYPE_VIU_444) ||
					(type & VIDTYPE_RGB_444) ||
					((type & VIDTYPE_VIU_422) &&
					vf->bitdepth & FULL_PACK_422_MODE) ||
					(((type & VIDTYPE_VIU_NV12) ||
					(type & VIDTYPE_VIU_NV21)) &&
					(vf->bitdepth & FULL_PACK_420_MODE)))
					//10 bit full packet
					bit = PIX_10BIT;
				else
					//10 bit in 12 bit
					bit = PIX_10_IN_12BIT;
			} else {
				//8 bit
				bit = PIX_8BIT;
			}
		}
	}
	mif_info_setting->bit = bit;
	if (!glayer_info[layer->layer_id].need_no_compress &&
		(type & VIDTYPE_COMPRESS)) {
		if (vf->type_ext & VIDTYPE_EXT_AFRC_COMPRESS)
			layer->compress_fmt = DDR_AFRC;
		else
			layer->compress_fmt = DDR_AFBC;
	} else {
		layer->compress_fmt = DDR_MIF;
	}
	if (layer->compress_fmt == DDR_AFRC)
		mif_info_setting->mmu_en = vf->afrc_info.mmu_mode_en;
	else
		mif_info_setting->mmu_en = 0;
	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("%s %d layer_id= %d bit = %d mmu_en=%d, compress_fmt=%d, vf->type = 0x%x vf->type_ext = 0x%x\n",
			__func__, __LINE__, layer->layer_id,
			bit, mif_info_setting->mmu_en,
			layer->compress_fmt,
			vf->type, vf->type_ext);
}

static void viu_pix_rdmif(struct video_layer_s *layer,
	struct mif_info_s *mif_setting)
{
	u32 plane, fmt, bit, burst_len;
	u32 y_pack_mode;//0:1x 1:2x  2:4x  3:8x  4:16x  5:32x 6:64x
	u32 y_bits_mode;//1:8b 2:16b 3:32b 4:64b 5:128b 9:24b a:40b d:48b
	u32 cb_pack_mode;//0:1x 1:2x  2:4x  3:8x  4:16x  5:32x 6:64x
	u32 cb_bits_mode;//1:8b 2:16b 3:32b 4:64b 5:128b 9:24b a:40b d:48b
	struct combine_fmt_mode_s combine_fmt_mode;
	u32 mif1_en, mif2_en;
	u32 luma_fifo_size, chrm_fifo_size;
	u32 u_ram_ofst, v_ram_ofst;
	u32 hformatter, vformatter, vformatter_mvc;
	u32 loop, pat, pat_mvc;
	struct hw_mif_reg_s *vd_mif_reg = &layer->vd_hw_mif_reg;
	struct hw_mif_reg_s *vd_mif_reg_mvc = NULL;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	u32 vpp_index = layer->vpp_index;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	bool is_mvc;
	u32 value = 0;

	is_mvc = mif_setting->is_mvc;
	if (is_mvc)
		vd_mif_reg_mvc = &vd_layer[1].vd_hw_mif_reg;
	fmt = mif_setting->fmt;
	bit = mif_setting->bit == PIX_8BIT ? 0
		: mif_setting->bit == PIX_10BIT ? 1
		: mif_setting->bit == PIX_12BIT ? 2
		: mif_setting->bit == PIX_10_IN_12BIT ? 2 : 3;
	plane = mif_setting->planes - 1;
	burst_len = mif_setting->burst_len;
	hformatter = mif_setting->hformatter;
	vformatter = mif_setting->vformatter;
	vformatter_mvc = mif_setting->vformatter_mvc;
	loop = mif_setting->loop;
	pat = mif_setting->pat;
	pat_mvc = mif_setting->pat_mvc;

	get_combine_fmt_mode(plane, fmt, bit,
		mif_setting->luma_only,
		&combine_fmt_mode);
	y_pack_mode = combine_fmt_mode.y_pack_mode;
	y_bits_mode = combine_fmt_mode.y_bits_mode;
	cb_pack_mode = combine_fmt_mode.cb_pack_mode;
	cb_bits_mode = combine_fmt_mode.cb_bits_mode;

	mif1_en = plane == 0 ? 0 : 1;
	mif2_en = plane == 2 ? 1 : 0;

	if (!cur_dev->has_2ppc_support) {
		luma_fifo_size = (mif_setting->id == 0) ? 128 : 64;
		chrm_fifo_size = (mif_setting->id == 0) ? 64 : 32;
		u_ram_ofst = (mif_setting->id == 0) ? 128 : 64;
		v_ram_ofst = (mif_setting->id == 0) ? 192 : 96;
	} else {
		luma_fifo_size = 128;
		chrm_fifo_size = 64;
		u_ram_ofst = 64;
		v_ram_ofst = 96;
	}
	rdma_wr_bits(vd_mif_reg->vfcd_top_ctrl2, u_ram_ofst, 10, 10);
	rdma_wr_bits(vd_mif_reg->vfcd_top_ctrl2, v_ram_ofst, 20, 10);
	rdma_wr(vd_mif_reg->rmif_fifo_size,
		chrm_fifo_size << 16 | luma_fifo_size);

	//bit 11 uv_swap move to vfcd_afbc_vd_cfmt_h bit13
	value = mif_setting->mif_x_rev << 0 |
		mif_setting->mif_y_rev << 1 |
		mif_setting->endian << 2 |
		mif_setting->swap_64 << 3 |
		plane << 4 |
		fmt << 6 |
		bit << 8 |
		1 << 10 |
		0 << 11 |
		0 << 12 |
		mif_setting->reg_hz_avg << 13 |
		0 << 14 |
		0 << 15 |
		0 << 28 |
		1 << 29 |
		0 << 30 |
		mif_setting->luma_only << 31;
	rdma_wr(vd_mif_reg->rmif_top_ctrl, value);
	//ch0 reg_mif_en
	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl1,
		1, 19, 1);
	//write burst len
	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl1,
		burst_len, 0, 3);
	//ch0 out_pack_mode
	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl5,
		y_pack_mode, 0, 3);
	//ch0 out_bits_mode
	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl5,
		y_bits_mode, 3, 4);

	//ch1 reg_mif_en
	rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl1,
		mif1_en, 19, 1);
	rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl1,
		burst_len, 0, 3);

	//ch1 out_pack_mode
	rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl5,
		cb_pack_mode, 0, 3);
	//ch1 out_bits_mode
	rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl5,
		cb_bits_mode, 3, 4);

	//ch2 reg_mif_en
	rdma_wr_bits(vd_mif_reg->mif2_rmif_ctrl,
		mif2_en, 19, 1);
	rdma_wr_bits(vd_mif_reg->mif2_rmif_ctrl,
		burst_len, 0, 3);

	rdma_wr((vd_mif_reg->vfcd_afbc_vd_cfmt_ctrl),
		hformatter | vformatter);

	rdma_wr(vd_mif_reg->rmif_rpt_loop,
		(loop << VDIF_CHROMA_LOOP1_BIT) |
		(loop << VDIF_LUMA_LOOP1_BIT) |
		(loop << VDIF_CHROMA_LOOP0_BIT) |
		(loop << VDIF_LUMA_LOOP0_BIT));

	rdma_wr(vd_mif_reg->rmif_f0_luma_rpt_pat, pat);
	rdma_wr(vd_mif_reg->rmif_f0_chrm_rpt_pat, pat);
	rdma_wr(vd_mif_reg->rmif_f1_luma_rpt_pat, pat);
	rdma_wr(vd_mif_reg->rmif_f1_chrm_rpt_pat, pat);

	rdma_wr_bits(vd_mif_reg->rmif_f1_stride0,
		mif_setting->psel_mode, 29, 2);
	rdma_wr_bits(vd_mif_reg->rmif_f1_stride0,
		mif_setting->psel_mode, 13, 2);
	rdma_wr_bits(vd_mif_reg->rmif_f1_stride1,
		mif_setting->psel_pattern, 16, 16);
	rdma_wr_bits(vd_mif_reg->rmif_chrm_psel,
		mif_setting->psel_pattern, 16, 16);
	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl5,
		mif_setting->psel_loop, 20, 8);
	rdma_wr_bits(vd_mif_reg->rmif_chrm_psel,
		mif_setting->psel_loop, 0, 8);

	//reg_afbc_vd_sel 1:afbc_dec 2:nor_rdmif 3:afrc
	value = 0 << 2 |
		vpp_hold_line[vpp_index] << 4 |
		2 << 16;
	rdma_wr_bits(vd_mif_reg->vfcd_top_ctrl0,
		value, 0, 18);
	//fmt_mode
	rdma_wr_bits(vd_mif_reg->vfcd_afbc_conv_ctrl,
		fmt, 12, 2);
	//compbits_yuv, mif do inter auto, so set 0x2a
	rdma_wr_bits(vd_mif_reg->vfcd_top_ctrl2,
		0x2a, 4, 6);
	//enable read from ddr
	if (layer->enabled)
		rdma_wr_bits(vd_mif_reg->vfcd_top_ctrl2,
			0x1, 31, 1);
	rdma_wr_bits(vd_vfcd_reg->vfcd_mmu_ctrl, 0, 0, 1);

	if (is_mvc) {
		rdma_wr_bits(vd_mif_reg_mvc->vfcd_top_ctrl2, u_ram_ofst, 10, 10);
		rdma_wr_bits(vd_mif_reg_mvc->vfcd_top_ctrl2, v_ram_ofst, 20, 10);
		rdma_wr(vd_mif_reg_mvc->rmif_fifo_size,
			chrm_fifo_size << 16 | luma_fifo_size);
		rdma_wr(vd_mif_reg_mvc->rmif_top_ctrl, value);
		//ch0 reg_mif_en
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl1,
			1, 19, 1);
		//write burst len
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl1,
			burst_len, 0, 3);
		//ch0 out_pack_mode
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl5,
			y_pack_mode, 0, 3);
		//ch0 out_bits_mode
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl5,
			y_bits_mode, 3, 4);

		//ch1 reg_mif_en
		rdma_wr_bits(vd_mif_reg_mvc->mif1_rmif_ctrl1,
			mif1_en, 19, 1);
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl1,
			burst_len, 0, 3);

		//ch1 out_pack_mode
		rdma_wr_bits(vd_mif_reg_mvc->mif1_rmif_ctrl5,
			cb_pack_mode, 0, 3);
		//ch1 out_bits_mode
		rdma_wr_bits(vd_mif_reg_mvc->mif1_rmif_ctrl5,
			cb_bits_mode, 3, 4);

		//ch2 reg_mif_en
		rdma_wr_bits(vd_mif_reg_mvc->mif2_rmif_ctrl,
			mif2_en, 19, 1);
		rdma_wr_bits(vd_mif_reg_mvc->mif2_rmif_ctrl,
			burst_len, 0, 3);

		rdma_wr((vd_mif_reg_mvc->vfcd_afbc_vd_cfmt_ctrl),
			hformatter | vformatter_mvc);

		rdma_wr(vd_mif_reg->rmif_rpt_loop,
			(loop << VDIF_CHROMA_LOOP1_BIT) |
			(loop << VDIF_LUMA_LOOP1_BIT) |
			(loop << VDIF_CHROMA_LOOP0_BIT) |
			(loop << VDIF_LUMA_LOOP0_BIT));

		rdma_wr(vd_mif_reg->rmif_f0_luma_rpt_pat, pat_mvc);
		rdma_wr(vd_mif_reg->rmif_f0_chrm_rpt_pat, pat_mvc);
		rdma_wr(vd_mif_reg->rmif_f1_luma_rpt_pat, pat_mvc);
		rdma_wr(vd_mif_reg->rmif_f1_chrm_rpt_pat, pat_mvc);

		rdma_wr_bits(vd_mif_reg_mvc->rmif_f1_stride1,
			mif_setting->psel_pattern, 16, 16);
		rdma_wr_bits(vd_mif_reg_mvc->rmif_chrm_psel,
			mif_setting->psel_pattern, 16, 16);
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl5,
			mif_setting->psel_loop, 20, 8);
		rdma_wr_bits(vd_mif_reg_mvc->rmif_chrm_psel,
			mif_setting->psel_loop, 0, 8);

		//reg_afbc_vd_sel 1:afbc_dec 2:nor_rdmif 3:afrc
		value = 0 << 2 |
			vpp_hold_line[vpp_index] << 4 |
			2 << 16;
		rdma_wr_bits(vd_mif_reg_mvc->vfcd_top_ctrl0,
			value, 2, 16);
		////set format 0:yuv444 1:yuv422 2:yuv420
		rdma_wr_bits(vd_mif_reg_mvc->vfcd_afbc_conv_ctrl,
			fmt, 12, 2);
		//compbits_yuv
		rdma_wr_bits(vd_mif_reg_mvc->vfcd_top_ctrl2,
			0x2a, 4, 6);
		rdma_wr_bits(vd_vfcd_reg->vfcd_mmu_ctrl, 0, 0, 1);
	}
}

#ifdef check_later
static u32 viu_line_stride_t6w(u32 src_hsize, u8 planes, enum pix_bit_e bit, enum pix_fmt_e fmt)
{
	u32 stride_y;
	u32 src_bit = bit == PIX_8BIT ? 8
		: bit == PIX_10BIT ? 10
		: bit == PIX_10_IN_12BIT ? 12 : 16;

	if (planes == 1) {
		if (fmt == PIX_444) {
			if (src_bit == 10)
				stride_y = (src_hsize * (3 * src_bit + 2) + 511) / 512 * 4;
			else
				stride_y = (src_hsize * src_bit * 3 + 511) / 512 * 4;
		} else {
			stride_y = (src_hsize * src_bit * 2 + 511) / 512 * 4;
		}
	} else {
		stride_y  = (src_hsize * src_bit + 511) / 512 * 4;
	}
	return stride_y;
}
#endif

static void set_vd_mif_linear_cs_t6w(struct video_layer_s *layer,
				   struct canvas_s *cs0,
				   struct canvas_s *cs1,
				   struct canvas_s *cs2,
				   struct vframe_s *vf,
				   u32 lr_select)
{
	u32 y_line_stride = 0;
	u32 c_line_stride = 0;
	int y_buffer_width, c_buffer_width;
	u64 baddr_y, baddr_cb, baddr_cr;
	struct hw_mif_reg_s *vd_mif_reg = &layer->vd_hw_mif_reg;
	u8 vpp_index = layer->vpp_index;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	u32 vd_if_baddr_y, vd_if_baddr_cb, vd_if_baddr_cr;
	u32 vd_if_stride_0, vd_if_stride_1, vd_if_stride_2 = 0;
	u32 planes;

	if (!lr_select) {
		vd_if_baddr_y = vd_mif_reg->mif0_rmif_ctrl4;
		vd_if_baddr_cb = vd_mif_reg->mif1_rmif_ctrl4;
		vd_if_baddr_cr = vd_mif_reg->mif2_rmif_baddr;
		vd_if_stride_0 = vd_mif_reg->mif0_rmif_ctrl3;
		vd_if_stride_1 = vd_mif_reg->mif1_rmif_ctrl3;
		vd_if_stride_2 = vd_mif_reg->mif2_rmif_stride;
	} else {
		vd_if_baddr_y = vd_mif_reg->rmif_f1_mif0_baddr;
		vd_if_baddr_cb = vd_mif_reg->rmif_f1_mif1_baddr;
		vd_if_baddr_cr = vd_mif_reg->rmif_f1_mif2_baddr;
		/* y:bit 0:12 , cb: bit 16:26 */
		vd_if_stride_0 = vd_mif_reg->rmif_f1_stride0;
		/* cr: bit 0: 12 */
		vd_if_stride_1 = vd_mif_reg->rmif_f1_stride1;
	}
	if ((vf->type & VIDTYPE_VIU_444) ||
		    (vf->type & VIDTYPE_RGB_444) ||
		    (vf->type & VIDTYPE_VIU_422)) {
		planes = 1;
		baddr_y = cs0->addr;
		y_buffer_width = cs0->width;
		y_line_stride = viu_line_stride(y_buffer_width);
		baddr_cb = 0;
		baddr_cr = 0;
		rdma_wr(vd_if_baddr_y, baddr_y >> 4);
		rdma_wr(vd_if_baddr_cb, baddr_cb >> 4);
		rdma_wr(vd_if_baddr_cr, baddr_cr >> 4);
	} else {
		planes = 2;
		baddr_y = cs0->addr;
		y_buffer_width = cs0->width;
		baddr_cb = cs1->addr;
		c_buffer_width = cs1->width;
		baddr_cr = cs2->addr;
		y_line_stride = viu_line_stride(y_buffer_width);
		c_line_stride = viu_line_stride(c_buffer_width);
		rdma_wr(vd_if_baddr_y, baddr_y >> 4);
		rdma_wr(vd_if_baddr_cb, baddr_cb >> 4);
		rdma_wr(vd_if_baddr_cr, baddr_cr >> 4);
	}
	if (!lr_select) {
		rdma_wr_bits(vd_if_stride_0,
			(y_line_stride & 0x1fff), 0, 13);
		rdma_wr_bits(vd_if_stride_1,
			(c_line_stride & 0x1fff), 0, 13);
		rdma_wr_bits(vd_if_stride_2,
			(c_line_stride & 0x1fff), 0, 13);
	} else {
		rdma_wr_bits(vd_if_stride_0,
			(y_line_stride & 0x1fff), 0, 13);
		rdma_wr_bits(vd_if_stride_0,
			(c_line_stride & 0x1fff), 16, 13);
		rdma_wr_bits(vd_if_stride_1,
			(c_line_stride & 0x1fff), 0, 13);
	}
	layer->mif_info_setting.planes = planes;
}

static void set_vd_mif_linear_t6w(struct video_layer_s *layer,
				   struct canvas_config_s *config,
				   u32 planes,
				   struct vframe_s *vf,
				   u32 lr_select)
{
	u32 vd_if_baddr_y = 0, vd_if_baddr_cb = 0, vd_if_baddr_cr = 0;
	u32 vd_if_stride_0 = 0, vd_if_stride_1 = 0, vd_if_stride_2 = 0;
	u32 y_line_stride = 0;
	u32 c_line_stride = 0;
	int y_buffer_width, c_buffer_width;
	u64 baddr_y = 0, baddr_cb = 0, baddr_cr = 0;
	struct canvas_config_s *cfg = config;
	struct hw_mif_reg_s *vd_mif_reg = &layer->vd_hw_mif_reg;
	u8 vpp_index = layer->vpp_index;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	u8 plane_bits = 0;
	u32 p010_mode = 0;

	vpp_index = layer->vpp_index;

	layer->mif_info_setting.planes = planes;
	//select left/right
	if (!lr_select) {
		vd_if_baddr_y = vd_mif_reg->mif0_rmif_ctrl4;
		vd_if_baddr_cb = vd_mif_reg->mif1_rmif_ctrl4;
		vd_if_baddr_cr = vd_mif_reg->mif2_rmif_baddr;
		vd_if_stride_0 = vd_mif_reg->mif0_rmif_ctrl3;
		vd_if_stride_1 = vd_mif_reg->mif1_rmif_ctrl3;
		vd_if_stride_2 = vd_mif_reg->mif2_rmif_stride;
	} else {
		vd_if_baddr_y = vd_mif_reg->rmif_f1_mif0_baddr;
		vd_if_baddr_cb = vd_mif_reg->rmif_f1_mif1_baddr;
		vd_if_baddr_cr = vd_mif_reg->rmif_f1_mif2_baddr;
		/* y:bit 0:12 , cb: bit 16:26 */
		vd_if_stride_0 = vd_mif_reg->rmif_f1_stride0;
		/* cr: bit 0: 12 */
		vd_if_stride_1 = vd_mif_reg->rmif_f1_stride1;
	}
	switch (planes) {
	case 1:
		baddr_y = cfg->phy_addr;
		y_buffer_width = cfg->width;
		y_line_stride = viu_line_stride(y_buffer_width);
		c_line_stride = 0;
		baddr_cb = 0;
		baddr_cr = 0;
		break;
	case 2:
		if (vf->type & VIDTYPE_VIU_NV21 || vf->type & VIDTYPE_VIU_NV12)
			p010_mode = cfg->bit_depth & P010_MODE;
		baddr_y = cfg->phy_addr;
		y_buffer_width = cfg->width;
		cfg++;
		baddr_cb = cfg->phy_addr;
		c_buffer_width = cfg->width;
		baddr_cr = 0;
		if (p010_mode) {
			plane_bits = 16;
			y_line_stride = viu_line_stride_ex(y_buffer_width, plane_bits);
			c_line_stride = viu_line_stride_ex(c_buffer_width, plane_bits);
		} else {
			y_line_stride = viu_line_stride(y_buffer_width);
			c_line_stride = viu_line_stride(c_buffer_width);
		}
		break;
	case 3:
		baddr_y = cfg->phy_addr;
		y_buffer_width = cfg->width;
		cfg++;
		baddr_cb = cfg->phy_addr;
		c_buffer_width = cfg->width;
		cfg++;
		baddr_cr = cfg->phy_addr;
		y_line_stride = viu_line_stride(y_buffer_width);
		c_line_stride = viu_line_stride(c_buffer_width);
		break;
	default:
		pr_err("error planes=%d\n", planes);
		break;
	}
	rdma_wr(vd_if_baddr_y,
		baddr_y >> 4);
	rdma_wr(vd_if_baddr_cb,
		baddr_cb >> 4);
	rdma_wr(vd_if_baddr_cr,
		baddr_cr >> 4);
	if (!lr_select) {
		rdma_wr_bits(vd_if_stride_0,
			(y_line_stride & 0x1fff), 0, 13);
		rdma_wr_bits(vd_if_stride_1,
			(c_line_stride & 0x1fff), 0, 13);
		rdma_wr_bits(vd_if_stride_2,
			(c_line_stride & 0x1fff), 0, 13);
	} else {
		rdma_wr_bits(vd_if_stride_0,
			(y_line_stride & 0x1fff), 0, 13);
		rdma_wr_bits(vd_if_stride_0,
			(c_line_stride & 0x1fff), 16, 13);
		rdma_wr_bits(vd_if_stride_1,
			(c_line_stride & 0x1fff), 0, 13);
	}
	if (layer->mif_info_setting.mmu_en) {
		// rdma_wr_bits(vd_mif_reg->vfcd_mmu_ctrl, 1, 0, 1);
		rdma_wr(vd_mif_reg->vfcd_mmu_baddr0, baddr_y >> 4);
		rdma_wr(vd_mif_reg->vfcd_mmu_baddr1, baddr_cb >> 4);
		rdma_wr(vd_mif_reg->vfcd_mmu_baddr2, baddr_cr >> 4);
	}
}

static void vd_set_blk_mode_t6w(struct video_layer_s *layer, u8 block_mode)
{
	struct hw_mif_reg_s *vd_mif_reg = &layer->vd_hw_mif_reg;
	struct hw_mif_reg_s *vd_mif_reg_mvc = NULL;
	u32 pic_32byte_aligned = 0;
	u8 vpp_index = layer->vpp_index;
	u32 value = 0, burst_size = 0;
	bool is_mvc;
	//rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;

	is_mvc = layer->mif_info_setting.is_mvc;
	if (block_mode)
		pic_32byte_aligned = 1;
	burst_size = 1;

	//set burst len in viu_pix_rdmif

	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl1,
		burst_size, 3, 3);
	rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl1,
		burst_size, 3, 3);
	rdma_wr_bits(vd_mif_reg->mif2_rmif_ctrl,
		burst_size, 3, 3);

	//write block_mode and bit22 32 aligned
	value = pic_32byte_aligned << 2 | block_mode;
	rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl1,
		value, 20, 3);
	rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl1,
		value, 20, 3);
	rdma_wr_bits(vd_mif_reg->mif2_rmif_ctrl,
		value, 20, 3);
	if (is_mvc) {
		vd_mif_reg_mvc = &vd_layer[1].vd_hw_mif_reg;
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl1,
			value, 20, 3);
		rdma_wr_bits(vd_mif_reg_mvc->mif1_rmif_ctrl1,
			value, 20, 3);
		rdma_wr_bits(vd_mif_reg_mvc->mif2_rmif_ctrl,
			value, 20, 3);

		//write block_mode and bit22 32 aligned
		value = pic_32byte_aligned << 2 | block_mode;
		rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl1,
			value, 20, 3);
		rdma_wr_bits(vd_mif_reg_mvc->mif1_rmif_ctrl1,
			value, 20, 3);
		rdma_wr_bits(vd_mif_reg_mvc->mif2_rmif_ctrl,
			value, 20, 3);
	}
}

static void vd_afbc_setting_t6w(struct video_layer_s *layer,
	struct mif_pos_s *setting)
{
	//int crop_left, crop_top;
	u8 layer_id;
	u8 vpp_index = layer->vpp_index;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;

	u32 out_horz_bgn, out_horz_end;
	u32 out_vert_bgn, out_vert_end;
	u32 hsize_in, vsize_in;
	enum pix_bit_e bit;
	enum pix_fmt_e fmt_mode;
	u32 cu_hdw = 0, cu_vdw = 2;
	u32 mif_algblk_bgn_h, mif_algblk_bgn_v;
	u32 mif_algblk_end_h, mif_algblk_end_v;
	u32 out_end_dif_h, out_end_dif_v;
	u32 dec_pixel_bgn_h, dec_pixel_bgn_v;
	u32 dec_pixel_end_h, dec_pixel_end_v;
	u32 rev_mode_h, rev_mode_v;
	u32 fmt_size_h, fmt_size_v;
	u32 horz_skip_y, vert_skip_y;
	u32 horz_skip_uv, vert_skip_uv;
	u32 vt_yc_ratio, hz_yc_ratio, hfmt_en, vfmt_en;
	u32 cvfmt_h, vfmt_w, chfmt_w, vt_ini_phase;
	u32 win_yout_hsize, win_yout_vsize;
	u32 pad_ydout_hsize, pad_ydout_vsize;
	u32 pad_cdout_hsize, pad_cdout_vsize;
	u32 r, pad_en = 0, pad_hmode = 0, pad_vmode = 0;
	u32 hfmt_mode = 0, vfmt_mode = 0;
	u32 vt_rpt_fst0_en = 0, hz_rpt_fst0_en = 0;
	u32 fmt_siez_sw_mode = 0;
	u32 uv_swap = 0;
	u32 policy = 1, dos_pad_en = 0, pad_en_sel = 0, pad_rpt_mode = 0;
	u32 lft_pad_num = 0, rgt_pad_num = 0;
	u32 dec_pixel_bgn_h_bak, dec_pixel_bgn_v_bak;
	u32 dec_pixel_end_h_bak, dec_pixel_end_v_bak;

	bit = layer->mif_info_setting.bit;
	fmt_mode = layer->mif_info_setting.fmt;
	rev_mode_h = layer->mif_info_setting.mif_x_rev;
	rev_mode_v = layer->mif_info_setting.mif_y_rev;
	if (!setting)
		return;
	layer_id = layer->layer_id;

	out_horz_bgn = setting->start_x_lines;
	out_horz_end = setting->end_x_lines;
	out_vert_bgn = setting->start_y_lines;
	out_vert_end = setting->end_y_lines;

	hsize_in = setting->src_w;
	vsize_in = setting->src_h;
	horz_skip_y = setting->h_skip;
	horz_skip_uv = horz_skip_y;
	vert_skip_y = setting->v_skip;

	/* already vertical / 2 in config_vd_param_internal */
	if (setting->interlace_field && vert_skip_y > 0)
		vert_skip_y >>= 1;
	vert_skip_uv  = vert_skip_y;
	if (layer->afrcd_info.input_fmt_mode == 2)
		//RAW_MODE :FMTNEED CFG 422
		fmt_mode = PIX_422;

	if (is_compress_afbcd(layer)) {
		//pixel scope
		rdma_wr(vd_vfcd_reg->vfcd_luma_pic_xpos,
			(out_horz_bgn << 16) |
			out_horz_end);
		rdma_wr(vd_vfcd_reg->vfcd_luma_pic_ypos,
			(out_vert_bgn << 16) |
			out_vert_end);
		rdma_wr(vd_vfcd_reg->vfcd_frm_pic_size,
			(hsize_in << 16) |
			vsize_in);
		cu_hdw = 5;
	} else {
		u32 chrm_win_bgn_h = fmt_mode != PIX_444 ?
			out_horz_bgn >> 1 : out_horz_bgn;
		u32 chrm_win_end_h = fmt_mode != PIX_444 ?
			out_horz_end >> 1 : out_horz_end;
		u32 chrm_win_bgn_v = fmt_mode == PIX_420 ?
			out_vert_bgn >> 1 : out_vert_bgn;
		u32 chrm_win_end_v = fmt_mode == PIX_420 ?
			out_vert_end >> 1 : out_vert_end;

		//for afrc_chrm_blk:u+v
		cu_hdw = 4;
		rdma_wr(vd_vfcd_reg->vfcd_luma_pic_xpos,
			(out_horz_bgn << 16) |
			out_horz_end);
		rdma_wr(vd_vfcd_reg->vfcd_luma_pic_ypos,
			(out_vert_bgn << 16) |
			out_vert_end);
		rdma_wr(vd_vfcd_reg->vfcd_chrm_pic_xpos,
			(chrm_win_bgn_h << 16) |
			chrm_win_end_h);
		rdma_wr(vd_vfcd_reg->vfcd_chrm_pic_ypos,
			(chrm_win_bgn_v << 16) |
			chrm_win_end_v);
		rdma_wr(vd_vfcd_reg->vfcd_frm_pic_size,
			(hsize_in << 16) |
			vsize_in);
	}
	mif_algblk_bgn_h = (out_horz_bgn >> cu_hdw) << cu_hdw;
	mif_algblk_bgn_v = (out_vert_bgn >> cu_vdw) << cu_vdw;
	mif_algblk_end_h = ((out_horz_end >> cu_hdw) << cu_hdw) +
		((1 << cu_hdw) - 1);
	mif_algblk_end_v = ((out_vert_end >> cu_vdw) << cu_vdw) +
		((1 << cu_vdw) - 1);

	out_end_dif_h = out_horz_end - out_horz_bgn;
	out_end_dif_v = out_vert_end - out_vert_bgn;

	dec_pixel_bgn_h = (out_horz_bgn & ((1 << cu_hdw) - 1));
	dec_pixel_bgn_v = (out_vert_bgn & ((1 << cu_vdw) - 1));
	dec_pixel_end_h = (dec_pixel_bgn_h + out_end_dif_h);
	dec_pixel_end_v = (dec_pixel_bgn_v + out_end_dif_v);

	if (debug_common_flag & DEBUG_FLAG_COMMON_VFCD)
		pr_info("mif_algblk:%d, %d, %d, %d,out_end_dif_h/v:%d, %d, dec_pixel:%d, %d, %d, %d\n",
			mif_algblk_bgn_h,
			mif_algblk_bgn_v,
			mif_algblk_end_h,
			mif_algblk_end_v,
			out_end_dif_h,
			out_end_dif_v,
			dec_pixel_bgn_h,
			dec_pixel_bgn_v,
			dec_pixel_end_h,
			dec_pixel_end_v);

	dec_pixel_bgn_h_bak = rev_mode_h ?
		mif_algblk_end_h - dec_pixel_end_h : dec_pixel_bgn_h;
	dec_pixel_bgn_v_bak = rev_mode_v ?
		mif_algblk_end_v - dec_pixel_end_v : dec_pixel_bgn_v;
	dec_pixel_end_h_bak = rev_mode_h ?
		mif_algblk_end_h - dec_pixel_bgn_h : dec_pixel_end_h;
	dec_pixel_end_v_bak = rev_mode_v ?
		mif_algblk_end_v - dec_pixel_bgn_v : dec_pixel_end_v;

	dec_pixel_bgn_h = dec_pixel_bgn_h_bak;
	dec_pixel_bgn_v = dec_pixel_bgn_v_bak;
	dec_pixel_end_h = dec_pixel_end_h_bak;
	dec_pixel_end_v = dec_pixel_end_v_bak;

	if (debug_common_flag & DEBUG_FLAG_COMMON_VFCD)
		pr_info("after reverse adj dec_pixel:%d, %d, %d, %d\n",
			dec_pixel_bgn_h,
			dec_pixel_bgn_v,
			dec_pixel_end_h,
			dec_pixel_end_v);

	fmt_size_h = mif_algblk_end_h - mif_algblk_bgn_h + 1;
	fmt_size_v = mif_algblk_end_v - mif_algblk_bgn_v + 1;
	//after v/h skip
	fmt_size_h = horz_skip_y != 0 ?
		(fmt_size_h >> 1) : fmt_size_h;
	fmt_size_v = vert_skip_y != 0 ?
		(fmt_size_v >> 1) : fmt_size_v;

	if (fmt_mode == PIX_420) {
		vt_yc_ratio = 2;//420 used
		vfmt_en = 1;
	} else {
		//422 or 444
		vt_yc_ratio = 1;
		vfmt_en = 0;
	}

	if (fmt_mode != PIX_444) {
		//420 or 422
		hz_yc_ratio = 2;//420, 422 used
		hfmt_en = 1;
	} else {
		//444
		hz_yc_ratio = 1;
		hfmt_en = 0;
	}

	//FMT_IN
	cvfmt_h = (fmt_size_v >> (vt_yc_ratio - 1));
	vfmt_w = (fmt_size_h >> (hz_yc_ratio - 1));
	//FMT_OUT
	chfmt_w  = hfmt_en ? vfmt_w * 2 : vfmt_w;

	if (debug_common_flag & DEBUG_FLAG_COMMON_VFCD) {
		pr_info("%s: h/v size_in=%d, %d, dec_pixel_bgn_h/v=%d, %d, dec_pixel_end_h=%d, %d\n",
			__func__,
			hsize_in,
			vsize_in,
			dec_pixel_bgn_h,
			dec_pixel_bgn_v,
			dec_pixel_end_h,
			dec_pixel_end_v);
		pr_info("%s: out_horz_h/e=%d, %d, fmt_size_h/v=%d, %d, cvfmt_h=%d, vfmt_w=%d, chfmt_w=%d\n",
			__func__,
			out_horz_bgn,
			out_horz_end,
			fmt_size_h,
			fmt_size_v,
			cvfmt_h,
			vfmt_w,
			chfmt_w);
		pr_info("%s: hz_yc_ratio/vt=%d, %d, h/vfmt_en=%d %d\n",
			__func__,
			hz_yc_ratio,
			vt_yc_ratio,
			hfmt_en,
			vfmt_en);
	}
	if (layer_id == 0) {
		if (is_dovi_tv_on()) {/*dv tv case*/
			hfmt_mode = 1;
			vt_ini_phase = 0;
			/*repeat only in cert mode*/
			if (for_amdv_certification())
				vfmt_mode = 1;
		} else {
			vt_ini_phase = 0xc;
			vt_rpt_fst0_en = 1;
		}
	} else {
		if (video_lcevc.vd2_vd1_shared_vf) {
			vt_ini_phase = 0;
		} else {
			if (is_dovi_tv_on()) {/*dv tv case */
				if (for_amdv_certification())
					vfmt_mode = 1;/*v repeat only in cert mode*/
				hfmt_mode = 1;
				vt_ini_phase = 0;
			} else if (is_amdv_on()) {/*dv stb case */
				hfmt_mode = 1;
				vt_ini_phase = 0x0c;
				vt_rpt_fst0_en = 1;
			} else {
				hfmt_mode = 0;
				vt_ini_phase = 0;
				vt_rpt_fst0_en = 1;
				hz_rpt_fst0_en = 1;
			}
		}
	}
	//afbc source and frm_hsize not 32 align, win out of right border
	if (is_compress_afbcd(layer))
		dos_pad_en = ((hsize_in % 32) != 0) &
			(fmt_mode == PIX_420) &
			(out_horz_end >= (hsize_in - 1));
	//policy = 1: repeat last line
	//policy = 2: cut + padding
	//default used rpt last line
	pad_en_sel = pad_en;
	pad_rpt_mode = 0;
	policy = afbc_not_align_policy;
	if (dos_pad_en) {
		if (policy == 1) {
			hfmt_mode = 1;
		} else if (policy == 2) {
			lft_pad_num = (dos_pad_en & (rev_mode_h == 1)) ? 2 : 0;
			rgt_pad_num = (dos_pad_en & (rev_mode_h == 0)) ? 1 : 0;
			pad_en_sel = dos_pad_en ? 1 : pad_en;
			pad_rpt_mode = dos_pad_en ? 1 : 0;
		}
	}

	/* chroma formatter */
	r = (hfmt_mode << 28) | //hz rpt pixel
		(0 << 24) | //hz ini phase
		(hz_rpt_fst0_en << 23) | //repeat p0 enable
		((hz_yc_ratio - 1) << 21) | //hz yc ratio
		(hfmt_en << 20) | //hz enable
		(vfmt_mode << 19) | //cvfmt_always_en
		(0 << 18) | //cvfmt_rpt_lst_line_disable
		(1 << 17) | //nrpt_phase0 enable
		(vt_rpt_fst0_en << 16) | //repeat l0 enable
		(0 << 12) | //skip line num
		(vt_ini_phase << 8)  | //vt ini phase
		(0x8 << 1) | //vt phase step (3.4)
		(vfmt_en << 0); //vt enable

	rdma_wr(vd_vfcd_reg->vfcd_afbc_vd_cfmt_ctrl, r);
	r = (chfmt_w << 16) | //hz format width
		(vfmt_w << 0); //vt format width
	rdma_wr(vd_vfcd_reg->vfcd_afbc_vd_cfmt_w, r);
	rdma_wr(vd_vfcd_reg->vfcd_afbc_vd_cfmt_h,
		(cvfmt_h & 0x1fff) | (fmt_siez_sw_mode << 18)
		| uv_swap << 13);
	rdma_wr(vd_vfcd_reg->vfcd_post_luma_size,
		(fmt_size_h & 0x1fff) << 16 |
		(fmt_size_v & 0x1fff));

	dec_pixel_bgn_h = (horz_skip_y ? dec_pixel_bgn_h >> 1 : dec_pixel_bgn_h) + lft_pad_num;
	dec_pixel_bgn_v = vert_skip_y ? dec_pixel_bgn_v >> 1 : dec_pixel_bgn_v;
	dec_pixel_end_h = (horz_skip_y ? dec_pixel_end_h >> 1 : dec_pixel_end_h) - rgt_pad_num;
	dec_pixel_end_v = vert_skip_y ? dec_pixel_end_v >> 1 : dec_pixel_end_v;

	rdma_wr(vd_vfcd_reg->vfcd_post_luma_win_h,
		dec_pixel_bgn_h << 16 | dec_pixel_end_h);
	rdma_wr(vd_vfcd_reg->vfcd_post_chrm_win_h,
		dec_pixel_bgn_h << 16 | dec_pixel_end_h);
	rdma_wr(vd_vfcd_reg->vfcd_post_luma_win_v,
		dec_pixel_bgn_v << 16 | dec_pixel_end_v);
	rdma_wr(vd_vfcd_reg->vfcd_post_chrm_win_v,
		dec_pixel_bgn_v << 16 | dec_pixel_end_v);

	win_yout_hsize = dec_pixel_end_h - dec_pixel_bgn_h + 1;
	win_yout_vsize  = dec_pixel_end_v - dec_pixel_bgn_v + 1;

	// coverity[DEADCODE]
	pad_ydout_hsize = pad_en_sel ?
		(dos_pad_en ? (win_yout_hsize + lft_pad_num + rgt_pad_num) :
		(pad_hmode == 0 ? ((win_yout_hsize + 7) / 8 * 8) :
		(win_yout_hsize + 15) / 16 * 16)) :
		win_yout_hsize;
	pad_ydout_vsize = pad_en_sel ?
		(dos_pad_en ? win_yout_vsize :
		(pad_vmode == 0 ? (win_yout_vsize + 7) / 8 * 8 :
		(win_yout_vsize + 15) / 16 * 16)) :
		win_yout_vsize;

	pad_cdout_hsize = pad_ydout_hsize;
	pad_cdout_vsize = pad_ydout_vsize;

	rdma_wr_bits(vd_vfcd_reg->vfcd_afbc_vd_cfmt_h,
		dos_pad_en, 18, 1);

	rdma_wr(vd_vfcd_reg->vfcd_luma_pad_size,
		pad_rpt_mode << 30 |
		pad_en_sel << 29 |
		((pad_ydout_vsize & 0x7ff) << 16) |
		(pad_ydout_hsize & 0x7ff));
	rdma_wr(vd_vfcd_reg->vfcd_luma_pad_ofst, 0);
	rdma_wr(vd_vfcd_reg->vfcd_chrm_pad_size,
		pad_cdout_vsize << 16 | pad_cdout_hsize);
	rdma_wr(vd_vfcd_reg->vfcd_chrm_pad_ofst, 0);
	rdma_wr(vd_vfcd_reg->vfcd_pad_dumy_data,
		0 << 16 | (0x800 & 0xfff));
	if (debug_common_flag & DEBUG_FLAG_COMMON_VFCD) {
		pr_info("%s: h/vert_skip_y=%d, %d pad l/r: %d %d, dec_pixel_bgn_h/v=%d, %d, dec_pixel_end_h=%d, %d\n",
			__func__,
			horz_skip_y,
			vert_skip_y,
			lft_pad_num,
			rgt_pad_num,
			dec_pixel_bgn_h,
			dec_pixel_bgn_v,
			dec_pixel_end_h,
			dec_pixel_end_v);

		pr_info("%s: pad_en:%d %d, mode:%d, pad_ydout_h/vsize=%d, %d, pad_cdout_h/vsize=%d, %d\n",
			__func__,
			dos_pad_en,
			pad_en,
			pad_rpt_mode,
			pad_ydout_hsize,
			pad_ydout_vsize,
			pad_cdout_hsize,
			pad_cdout_vsize);
	}
}

static void vd_mif_setting_t6w(struct video_layer_s *layer,
			struct mif_pos_s *setting)
{
	u32 ls = 0, le = 0;
	u32 lbuf_depth = 0, frm_hsize = 0, frm_vsize = 0, uv_vsize_in = 0;
	u32 h_skip, v_skip, hc_skip, vc_skip;
	struct hw_mif_reg_s *vd_mif_reg;
	struct hw_vfcd_reg_s *vd_vfcd_reg;
	u8 vpp_index = layer->vpp_index;
	u8 layer_id;
	u32 fmt_siez_sw_mode = 0;

	if (is_frc_link_on(layer))
		return;

	if (!setting)
		return;

	if (!setting->skip_afbc) {
		vd_afbc_setting_t6w(layer, setting);
	} else {
		rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
		rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;

		layer_id = layer->layer_id;
		vd_mif_reg = setting->vd_hw_mif_reg;
		vd_vfcd_reg = setting->vd_hw_vfcd_reg;
		h_skip = setting->h_skip + 1;
		hc_skip = setting->hc_skip;
		v_skip = setting->v_skip;
		/* already vertical / 2 in config_vd_param_internal */
		if (setting->interlace_field && v_skip > 0)
			v_skip >>= 1;
		v_skip += 1;
		vc_skip = setting->vc_skip;

		//disable pad en
		rdma_wr_bits(vd_vfcd_reg->vfcd_luma_pad_size,
			0, 29, 1);

		/* vd horizontal setting */
		rdma_wr(vd_mif_reg->luma_rmif_scope_x,
			(setting->l_hs_luma << VDIF_PIC_START_BIT) |
			(setting->l_he_luma << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->chrm_rmif_scope_x,
			(setting->l_hs_chrm << VDIF_PIC_START_BIT) |
			(setting->l_he_chrm << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->vfcd_luma_pic_xpos,
			(setting->l_hs_luma << VDIF_PIC_START_BIT) |
			(setting->l_he_luma << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->vfcd_chrm_pic_xpos,
			(setting->l_hs_chrm << VDIF_PIC_START_BIT) |
			(setting->l_he_chrm << VDIF_PIC_END_BIT));

		ls = setting->start_x_lines;
		le = setting->end_x_lines;

		rdma_wr(vd_mif_reg->vfcd_afbc_vd_cfmt_w,
			(((le - ls + 1) / h_skip)
			<< VD1_FMT_LUMA_WIDTH_BIT) |
			(((le / 2 - ls / 2 + 1) / h_skip)
			<< VD1_FMT_CHROMA_WIDTH_BIT));

		/* vd vertical setting */
		rdma_wr(vd_mif_reg->luma_rmif_scope_y,
			(setting->l_vs_luma << VDIF_PIC_START_BIT) |
			(setting->l_ve_luma << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->chrm_rmif_scope_y,
			(setting->l_vs_chrm << VDIF_PIC_START_BIT) |
			(setting->l_ve_chrm << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->vfcd_luma_pic_ypos,
			(setting->l_vs_luma << VDIF_PIC_START_BIT) |
			(setting->l_ve_luma << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->vfcd_chrm_pic_ypos,
			(setting->l_vs_chrm << VDIF_PIC_START_BIT) |
			(setting->l_ve_chrm << VDIF_PIC_END_BIT));

		//f1 need set y, f1 x shared with f0
		rdma_wr(vd_mif_reg->rmif_f1_luma_ysize,
			(setting->l_vs_luma << VDIF_PIC_START_BIT) |
			(setting->l_ve_luma << VDIF_PIC_END_BIT));

		rdma_wr(vd_mif_reg->rmif_f1_chrm_ysize,
			(setting->l_vs_chrm << VDIF_PIC_START_BIT) |
			(setting->l_ve_chrm << VDIF_PIC_END_BIT));

		frm_vsize = (setting->end_y_lines -
			setting->start_y_lines + 1) / v_skip;

		frm_hsize = (le - ls + 1) / h_skip;
		rdma_wr(vd_vfcd_reg->vfcd_post_luma_size,
			(frm_hsize & 0x1fff) << 16 |
			(frm_vsize & 0x1fff));
		if ((setting->v_skip >= 1 &&
			(ls != 0 || setting->start_y_lines != 0)) || setting->v_skip >= 2) {
			u32 type = 0;
			u32 frm_hsize_aligned = 0, ls_aligned = 0, aligned_mode = 4;
			u32 post_luma_s = 0, post_luma_e = 0, frm_hsize_adj = 0;

			fmt_siez_sw_mode = 1;
			//yuv444 1p, yuv444 3p, rgba8888, rgba1010
			//luma only 8bit, luma only p010 2 aligned
			if (layer->dispbuf)
				type = layer->dispbuf->type;
			if (type & VIDTYPE_VIU_444 || type & VIDTYPE_RGB_444) {
				//luma only p010 10bit 4 aligned
				if ((type & VIDTYPE_VIU_444) &&
					(layer->dispbuf->type_ext & VIDTYPE_EXT_LUMA_ONLY) &&
					(BITDEPTH_HAS(layer->dispbuf->bitdepth, BITDEPTH_Y10)))
					aligned_mode = 4;
				else
					aligned_mode = 2;
			}
			if (aligned_mode == 2) {
				ls_aligned = round_down(ls, 2);
				frm_hsize_adj = frm_hsize + ls - ls_aligned;
				frm_hsize_aligned = round_up(frm_hsize_adj, 2);
			} else if (aligned_mode == 4) {
				ls_aligned = round_down(ls, 4);
				frm_hsize_adj = frm_hsize + ls - ls_aligned;
				frm_hsize_aligned = round_up(frm_hsize_adj, 4);
			}
			rdma_wr(vd_vfcd_reg->vfcd_post_luma_size,
				(frm_hsize_aligned & 0x1fff) << 16 |
				(frm_vsize & 0x1fff));

			rdma_wr(vd_mif_reg->vfcd_afbc_vd_cfmt_w,
				(((le - ls + 1) / h_skip)
				<< VD1_FMT_LUMA_WIDTH_BIT) |
				((frm_hsize_aligned / 2 / h_skip)
				<< VD1_FMT_CHROMA_WIDTH_BIT));

			post_luma_s = ls - ls_aligned;
			post_luma_e = le - ls_aligned;

			rdma_wr(vd_vfcd_reg->vfcd_post_luma_win_h,
				(post_luma_s & 0x1fff) << 16 |
				(post_luma_e & 0x1fff));
			rdma_wr(vd_vfcd_reg->vfcd_post_chrm_win_h,
				(post_luma_s & 0x1fff) << 16 |
				(post_luma_e & 0x1fff));
			rdma_wr(vd_vfcd_reg->vfcd_post_luma_win_v,
				0 << 16 |
				((frm_vsize - 1) & 0x1fff));
			rdma_wr(vd_vfcd_reg->vfcd_post_chrm_win_v,
				0 << 16 |
				((frm_vsize  - 1) & 0x1fff));
			if (debug_common_flag & DEBUG_FLAG_COMMON_VFCD)
				pr_info("%s:fmt_siez_sw_mode aligned_mode=%d, l_hs/he=%d, %d, ls_aligned=%d, frm_hsize_adj=%d, frm_hsize_aligned=%d, frm_vsize=%d\n",
					__func__,
					aligned_mode,
					ls,
					le,
					ls_aligned,
					frm_hsize_adj,
					frm_hsize_aligned,
					frm_vsize);
		}
		//chrm vsize | bit 18: fmt_siez_sw_mode | bit13 uv_swap(for both rdmif and afbc)
		if (vc_skip == 1)
			uv_vsize_in = frm_vsize / vc_skip;
		else if (vc_skip == 2)
			uv_vsize_in = (frm_vsize + 1) / vc_skip;
		rdma_wr(vd_mif_reg->vfcd_afbc_vd_cfmt_h,
			uv_vsize_in |
			fmt_siez_sw_mode << 18 |
			setting->uv_swap << 13);

		lbuf_depth = setting->lbuf_en ? (frm_hsize  + 31) / 32 : 0;
		//cbuf_depth/ybuf_depth
		rdma_wr(vd_mif_reg->vfcd_conv_buf_lens,
			((0 & 0xfff) << 16) |
			((0 & 0xfff) << 0));
		//y_delaybuf_depth
		rdma_wr(vd_mif_reg->vfcd_afbc_lbuf_depth,
			((lbuf_depth & 0xfff) << 16));

		if (debug_common_flag & DEBUG_FLAG_COMMON_VFCD) {
			pr_info("%s: l_hs/he_luma/v=%d, %d, l_hs/he_chrm=%d, %d, l_vs/ve_luma=%d, %d l_vs/ve_chrm=%d,%d, frm_vsize=%d, uv_vsize_in=%d\n",
				__func__,
				setting->l_hs_luma,
				setting->l_he_luma,
				setting->l_hs_chrm,
				setting->l_he_chrm,
				setting->l_vs_luma,
				setting->l_ve_luma,
				setting->l_vs_chrm,
				setting->l_ve_chrm,
				frm_vsize,
				uv_vsize_in);
			pr_info("%s: h_skip/v=%d, %d, h/vc_skip=%d %d\n",
				__func__,
				h_skip,
				setting->v_skip,
				hc_skip,
				vc_skip);
		}
	}
}

static void set_afrcd_info(struct video_layer_s *layer,
	struct vframe_s *vf)
{
	struct afrcd_info_t *afrcd;
	u32 type = 0;
	enum pix_bit_e bit;
	enum pix_fmt_e fmt;

	afrcd = &layer->afrcd_info;
	bit = layer->mif_info_setting.bit;
	fmt = layer->mif_info_setting.fmt;

	type = vf->type;
	/* rgb, yuv set 1, only raw mode need set input_bayer_mode */
	if ((type & VIDTYPE_RGB_444) |
		(type & VIDTYPE_VIU_444) |
		(type & VIDTYPE_VIU_422) |
		(type & VIDTYPE_VIU_NV12) |
		(type & VIDTYPE_VIU_NV21))
		afrcd->input_fmt_mode = 1;
	else
		afrcd->input_fmt_mode = 2;
	/* following two only raw mode need cfg */
	afrcd->input_bayer_mode = 1;
	afrcd->raw_8x16_en  =  0;

	afrcd->compbits_luma = bit;
	afrcd->compbits_chrm = bit;

	/* following para need set from encode */
	afrcd->luma_dict_en = vf->afrc_info.luma_dict_en;
	afrcd->chrm_dict_en = vf->afrc_info.chrm_dict_en;

	afrcd->luma_comp_target = vf->afrc_info.luma_comp_target;
	afrcd->luma_header_en = vf->afrc_info.luma_header_en;

	afrcd->chrm_comp_target = vf->afrc_info.chrm_comp_target;
	afrcd->chrm_header_en = vf->afrc_info.chrm_header_en;

	afrcd->mmu_mode_en = vf->afrc_info.mmu_mode_en;
	afrcd->mmu_page_mode = vf->afrc_info.mmu_page_mode;
}

void set_vfcd_afrcd(struct video_layer_s *layer,
	struct afrcd_info_t *afrcd)
{
	u32 mmu_mode_en;
	u32 luma_pixel_format = 0, luma_raw_last_th = 0;
	u32 luma_max_ac_depth = 0, luma_last_extend_en = 0;
	u32 chrm_pixel_format = 0, chrm_raw_last_th = 0;
	u32 chrm_max_ac_depth = 0, chrm_last_extend_en = 0;
	u32 pixel_is_diff_chn = 0, r = 0;
	u32 afrc_raw_en = afrcd->input_fmt_mode == 2;
	u8 vpp_index = layer->vpp_index;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;

	if (afrcd->chrm_comp_target < 16 ||
		afrcd->chrm_comp_target > 48) {
		pr_err("rtl not support this target\n");
		return;
	}

	afrcd->chrm_cu_bits = (afrcd->chrm_comp_target - 16) / 4;
	afrcd->luma_cu_bits = (afrcd->luma_comp_target - 16) / 4;

	if (afrcd->compbits_luma == PIX_12BIT &&
		afrcd->compbits_chrm == PIX_12BIT) {
		afrcd->chrm_pixel_bits = 12;
		afrcd->luma_pixel_bits = 12;
	} else if (afrcd->compbits_luma == PIX_10BIT &&
		afrcd->compbits_chrm == PIX_10BIT) {
		afrcd->chrm_pixel_bits = 10;
		afrcd->luma_pixel_bits = 10;
	} else if (afrcd->compbits_luma == PIX_8BIT &&
		afrcd->compbits_chrm == PIX_8BIT) {
		afrcd->chrm_pixel_bits = 8;
		afrcd->luma_pixel_bits = 8;
	}
	//luma
	if (afrcd->input_fmt_mode == 0) {
		//rgb
		luma_pixel_format = 2;
		chrm_pixel_format = 2;
		pixel_is_diff_chn = 1;
	} else if (afrcd->input_fmt_mode == 1) {
		//yuv
		luma_pixel_format = 5;
		chrm_pixel_format = 5;
		pixel_is_diff_chn = 0;
	} else if (afrcd->raw_8x16_en) {
		//raw_8x16_for_npu
		luma_pixel_format = 8;
		chrm_pixel_format = 8;
		pixel_is_diff_chn = 0;
	} else if ((afrcd->input_fmt_mode == 2) &&
		(afrcd->input_bayer_mode == 0)) {
		//bayer_1x1
		luma_pixel_format = 6;
		chrm_pixel_format = 6;
		pixel_is_diff_chn = 0;
	} else if ((afrcd->input_fmt_mode == 2) &&
		(afrcd->input_bayer_mode == 1)) {
		//bayer_2x2
		luma_pixel_format = 7;
		chrm_pixel_format = 7;
		pixel_is_diff_chn = 1;
	} else {
		pr_err("rtl not support reg_input_fmt_mode\n");
		return;
	}

	if (afrcd->compbits_luma <= PIX_10BIT) {
		luma_raw_last_th = 9;
		luma_max_ac_depth = 9;
		luma_last_extend_en = 0;
	} else if (afrcd->compbits_luma <= PIX_12BIT) {
		luma_raw_last_th = 12;
		luma_max_ac_depth = 12;
		luma_last_extend_en = 1;
	} else {
		pr_err("rtl not support reg_compbits_y\n");
		return;
	}

	//chrm
	if (afrcd->compbits_chrm <= PIX_10BIT) {
		chrm_raw_last_th = 9;
		chrm_max_ac_depth = 9;
		chrm_last_extend_en = 0;
	} else if (afrcd->compbits_chrm <= PIX_12BIT) {
		chrm_raw_last_th = 12;
		chrm_max_ac_depth = 12;
		chrm_last_extend_en = 1;
	} else {
		pr_err("rtl not support reg_compbits_c\n");
		return;
	}
	mmu_mode_en = afrcd->luma_header_en ? 0 :
		afrcd->mmu_mode_en;
	//for isp_bayer afrc_raw_en
	rdma_wr_bits(vd_vfcd_reg->vfcd_mif1_urgent,
		afrc_raw_en, 25, 1);
	rdma_wr(vd_vfcd_reg->vfcd_mmu_ctrl,
		((4 & 0x1f) << 2 |
		(afrcd->mmu_page_mode & 0x1) << 1 |
		(mmu_mode_en & 0x1)));

	//for luma
	//afrc0_core_fmt
	r = luma_pixel_format |
		afrcd->luma_dict_en << 4 |
		0 << 8 |
		1 << 12 |
		luma_last_extend_en << 16 |
		luma_max_ac_depth << 20 |
		pixel_is_diff_chn << 24 |
		afrcd->input_bayer_mode << 25;

	rdma_wr(vd_vfcd_reg->vfcd_afrc_ctrl0, r);
	//for chrm
	r = chrm_pixel_format |
		afrcd->chrm_dict_en << 4 |
		0 << 8 |
		1 << 12 |
		luma_last_extend_en << 16 |
		luma_max_ac_depth << 20 |
		pixel_is_diff_chn << 24 |
		afrcd->input_bayer_mode << 25;

	rdma_wr(vd_vfcd_reg->vfcd_afrc_ctrl1, r);

	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc0_ctrl,
		afrcd->luma_header_en, 4, 1);
	//0:16;1:20;2:24;...12:64
	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc0_ctrl,
		afrcd->luma_cu_bits, 8, 4);
	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc0_ctrl,
		afrcd->luma_pixel_bits, 20, 4);

	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc1_ctrl,
		afrcd->chrm_header_en, 4, 1);
	//0:16;1:20;2:24;...12:64
	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc1_ctrl,
		afrcd->chrm_cu_bits, 8, 4);
	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc1_ctrl,
		afrcd->chrm_pixel_bits, 20, 4);
}

static void vfcd_common_compress_info(struct video_layer_s *layer,
			struct vpp_frame_par_s *frame_par,
			struct vframe_s *vf)
{
	u32 r = 0, burst_len;
	u8 vpp_index = layer->vpp_index;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	u32 mif_lbuf_depth = 128;
	u32 tfmt_ram_ofst0 = 0, tfmt_ram_ofst1 = 0, tfmt_ram_ofst2 = 0;
	u32 head_ram_ofst = 128, body_ram_ofst = 128;
	enum pix_bit_e bit;
	enum pix_fmt_e fmt;
	u32 compbits_yuv, vscale_skip_count, yc_rst_sep;
	u32 slice_num = 1, frm_en_sel = 0, compbits = 0;
	u32 bc_4k_444_10bit = 0;
	u32 input_width = 0;

	input_width = frame_par->video_input_w;
	bit = layer->mif_info_setting.bit;
	fmt = layer->mif_info_setting.fmt;
	//only afrc ,for mc path open
	yc_rst_sep  = 0;
	vfcd_compress_enable(layer);
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl0,
		frm_en_sel, 2, 2);
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl0,
		vpp_hold_line[vpp_index], 4, 12);

	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl0,
		slice_num, 24, 3);
	//need set addr and crop window
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl0,
		3, 27, 2);

	if (is_compress_afbcd(layer)) {
		// t6x support afbc yuv444 10bit
		if (fmt == PIX_444 && bit == PIX_10BIT &&
			input_width >= 2048)
			bc_4k_444_10bit = 1;
		if (conv_lbuf_len[layer->layer_id] == 0x100) {
			//4k buf
			if (!cur_dev->has_2ppc_support)
				mif_lbuf_depth = 256;
			else
				mif_lbuf_depth = 128;
			head_ram_ofst = 128;
			body_ram_ofst = 128;
			tfmt_ram_ofst0 = 512;
			tfmt_ram_ofst1 = 1024;
		} else if (conv_lbuf_len[layer->layer_id] == 0x80) {
			//2k buf
			if (!cur_dev->has_2ppc_support)
				mif_lbuf_depth = 256;
			else
				mif_lbuf_depth = 128;
			head_ram_ofst = 64;
			body_ram_ofst = 128;
			tfmt_ram_ofst0 = 256;
			tfmt_ram_ofst1 = 512;
		}
		//bc_420_fmtup need 1line_lbuf
		//YUV 420 vfmt_en = 1
		if (fmt == PIX_420 /* && vfmt_en  */) {
			tfmt_ram_ofst2 = tfmt_ram_ofst1;
			tfmt_ram_ofst1 = tfmt_ram_ofst1 * 3 / 4;
		} else if (bc_4k_444_10bit &&
			conv_lbuf_len[layer->layer_id] == 0x100) {
			tfmt_ram_ofst1 = tfmt_ram_ofst0 * 3;
			tfmt_ram_ofst2 = tfmt_ram_ofst1;
		} else {
			//tfmt_ram_ofst1 = tfmt_ram_ofst1;
			tfmt_ram_ofst2 = tfmt_ram_ofst1;
		}
	} else {
		if (conv_lbuf_len[layer->layer_id] == 0x100) {
			//4k buf
			if (!cur_dev->has_2ppc_support) {
				mif_lbuf_depth = 128;
				head_ram_ofst = 128;
				body_ram_ofst = 128;
			} else {
				mif_lbuf_depth = 64;
				head_ram_ofst = 64;
				body_ram_ofst = 64;
			}
			tfmt_ram_ofst0 = 512;
			tfmt_ram_ofst1 = 1024;
		} else if (conv_lbuf_len[layer->layer_id] == 0x80) {
			//2k buf
			if (!cur_dev->has_2ppc_support) {
				mif_lbuf_depth = 128;
				head_ram_ofst = 64;
				body_ram_ofst = 128;
			} else {
				mif_lbuf_depth = 64;
				head_ram_ofst = 32;
				body_ram_ofst = 64;
			}
			tfmt_ram_ofst0 = 256;
			tfmt_ram_ofst1 = 512;
		}
		//bc_420_fmtup need 1line_lbuf
		//YUV 420 vfmt_en = 1
		if (fmt == PIX_420 /* && vfmt_en  */) {
			tfmt_ram_ofst2 = tfmt_ram_ofst1;
			tfmt_ram_ofst1 = tfmt_ram_ofst1 * 3 / 4;
		} else {
			//tfmt_ram_ofst1 = tfmt_ram_ofst1;
			tfmt_ram_ofst2 = tfmt_ram_ofst1;
		}
	}

	rdma_wr_bits(vd_vfcd_reg->vfcd_afrc1_param,
		head_ram_ofst & 0x7ff, 21, 11);

	// mif_lbuf_depth
	rdma_wr(vd_vfcd_reg->vfcd_conv_buf_lens,
		((tfmt_ram_ofst1 & 0xfff) << 16) |
		((tfmt_ram_ofst0 & 0xfff) << 0));
	//set dec_lbuf_depth and mif_lbuf_depth
	rdma_wr(vd_vfcd_reg->vfcd_afbc_lbuf_depth,
		((tfmt_ram_ofst2 & 0xfff) << 16) |
		((mif_lbuf_depth & 0xfff) << 0));

	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl2,
		yc_rst_sep, 30, 1);
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl2,
		body_ram_ofst & 0x3ff, 10, 10);
	//reg_vfcd_enable
	//rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl2,
	//	yc_rst_sep, 31, 1);

	if (bit == PIX_8BIT)
		compbits = 0;
	else if (bit == PIX_10BIT)
		compbits = 2;
	else if (bit == PIX_12BIT)
		compbits = 3;
	compbits_yuv = ((compbits & 0x3) << 4) |
		((compbits & 0x3) << 2) |
		((compbits & 0x3) << 0);
	/* vf->bitdepth & BITDEPTH_MASK; */
	//compbits_yuv
	rdma_wr_bits(vd_vfcd_reg->vfcd_top_ctrl2,
		compbits_yuv, 4, 6);

	burst_len = 4;
	r = (3 << 24) |
		(burst_len << 14);

	/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
	/* only INTERLACE h264 vskip is effect */
	if ((vf->type & VIDTYPE_INTERLACE) &&
		(vf->type & VIDTYPE_VIU_FIELD))
		vscale_skip_count = 0;
	else
		vscale_skip_count = frame_par->vscale_skip_count;

	if (for_amdv_certification()) {
		if (frame_par->hscale_skip_count)
			r |= 0x11;
		if (vscale_skip_count)
			r |= 0x44;
	} else {
		if (frame_par->hscale_skip_count)
			r |= 0x33;
		if (vscale_skip_count)
			r |= 0xcc;
	}
	/* FIXME: don't use glayer_info[0].reverse */
	if (glayer_info[0].reverse)
		r |= (1 << 26) | (1 << 27);
	else if (glayer_info[0].mirror == H_MIRROR)
		r |= (1 << 26) | (0 << 27);
	else if (glayer_info[0].mirror == V_MIRROR)
		r |= (0 << 26) | (1 << 27);

	if (vf->bitdepth & BITDEPTH_SAVING_MODE)
		r |= (1 << 28); /* mem_saving_mode */
	if (vf->type & VIDTYPE_SCATTER)
		r |= (1 << 29);
	/* afbc_emit_mode 0:16DW ,1:64DW */
	r |= (1 << 30);
	rdma_wr(vd_vfcd_reg->vfcd_afbc_mode, r);

	rdma_wr(vd_vfcd_reg->vfcd_afbc_conv_ctrl,
		(fmt & 0x3) << 12);
}

static int is_rdmif_frame_need_swap(u32 type,
	u32 little_endian, u32 rev_x)
{
	u32 big_endian = 0, temp_uv = 0;
	u32 uv_swap = 0;

	if (cur_dev->display_module != T6W_DISPLAY_MODULE) {
		pr_info("%s only support t6w type chips!\n", __func__);
		return -1;
	}
	big_endian = little_endian ? 0 : 1;
	temp_uv = big_endian ^ rev_x;

	if (type & VIDTYPE_VIU_NV12) {
	/* NV12 and big_endian = 0 and rev_x = 0 default uvuv */
		if (temp_uv == 0)
			uv_swap = 1;
		else
			uv_swap = 0;
	} else if (type & VIDTYPE_VIU_NV21) {
		if (temp_uv == 0)
			uv_swap = 0;
		else
			uv_swap = 1;
	} else if (type & VIDTYPE_VIU_422) {
		if (temp_uv == 0)
			uv_swap = 1;
		else
			uv_swap = 0;
	}
	return uv_swap;
}

static bool is_mosaic_layer(struct video_layer_s *layer)
{
	int i;
	struct video_layer_s *virtual_layer;

	if (!layer)
		return false;

	for (i = 0; i < SLICE_NUM; i++) {
		virtual_layer = &g_mosaic_frame[i].virtual_layer;
		if (layer == virtual_layer)
			return true;
	}

	return false;
}

static void vd1_set_dcu_t6w(struct video_layer_s *layer,
			struct vpp_frame_par_s *frame_par,
			struct vframe_s *vf)
{
	u32 r;
	u32 vphase, vini_phase, vformatter = 0, vrepeat, hphase = 0;
	u32 hformatter = 0;
	u32 pat, loop;
	static const u32 vpat[MAX_VSKIP_COUNT + 1] = {
		0, 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf};
	u32 y, u, v;
	u32 type, canvas_w;
	bool is_mvc = false;
	u8 burst_len = 1, bit = 0;
	u8 vpp_index = layer->vpp_index;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	struct mif_info_s *mif_setting;
	bool vd1_link = true, frc_link = false, di_link = false;
	//u32 vscale_skip_count = 0;
	u32 little_endian = 0, swap_64 = 0, uv_swap = 0, reg_hz_avg = 0;
	u32 ofset_brst4_en = 0, brst_len_add_en = 0, brst_len_add_value = 0;
	u32 luma_only_10bit = 0, p010_mode = 0;
	u32 vpp_tunnel_en = 0;
	u32 bc_4k_444_10bit = 0;
	u32 input_width = 0;

	if (!vf) {
		pr_info("%s vf NULL, return\n", __func__);
		return;
	}

	type = vf->type;
	if ((vf->type & VIDTYPE_VIU_444) &&
		(vf->type_ext & VIDTYPE_EXT_LUMA_ONLY) &&
		(BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10)))
		luma_only_10bit = 1;
	else
		luma_only_10bit = 0;

	input_width = frame_par->video_input_w;
	// t6x support 4k afbc yuv444 10bit
	if (type & VIDTYPE_COMPRESS &&
		is_compress_afbcd(layer) &&
		(vf->type & VIDTYPE_VIU_444 || vf->type & VIDTYPE_RGB_444) &&
		vf->bitdepth & BITDEPTH_Y10 &&
		input_width >= 2048)
		bc_4k_444_10bit = 1;

	mif_setting = &layer->mif_info_setting;

	if (!is_mosaic_layer(layer))  {
		if (is_frc_link_on(layer)) {
			frc_link = true;
			vd1_link = false;
		}
		vd1_path_select_t6w(layer, vd1_link, frc_link, di_link);
		if (frc_link || di_link)
			return;
	}

	if (type & VIDTYPE_MVC)
		is_mvc = true;
	//mif_setting->is_mvc = is_mvc;

	//vdin detunnel, vd1 need tunnel, used for dv afbc case
	if (vf->type_ext & VIDTYPE_EXT_DETUNNEL_ENABLED)
		vpp_tunnel_en = 1;

	if (frame_par->nocomp) {
		type &= ~VIDTYPE_COMPRESS;
		//for dw case need disable
		vpp_tunnel_en = 0;
	}
	//vpp tunnel reg,bit31: enable(1)
	//bit23: reg_tunnel_sel 0，need set (1<<31) + 0x123045
	rdma_wr(VPU_AXIRD_TUNNEL_CTRL1,
		vpp_tunnel_en << 31 | 0x123045);

	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("%s for vd%d %p, type:0x%x, flag:%x, luma_only_10bit=%d bc_4k_444_10bit:%d\n",
			__func__, layer->layer_id, vf, type, vf->flag,
			luma_only_10bit, bc_4k_444_10bit);

	if (frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;
	if (type & VIDTYPE_COMPRESS) {
		vfcd_common_compress_info(layer, frame_par, vf);
		if (!is_compress_afbcd(layer)) {
			/* comb bit only works with afbc 444 data sources,
			 * but it affects afrc display, so disable it.
			 */
			rdma_wr_bits(vd_vfcd_reg->vfcd_afbc_enable, 0, 20, 1);
			set_afrcd_info(layer, vf);
			return set_vfcd_afrcd(layer, &layer->afrcd_info);
		}
		//vfcd_mmu_mode_en ,bc not support
		rdma_wr_bits(vd_vfcd_reg->vfcd_mmu_ctrl, 0, 0, 1);

		r = 0x1701;
		if (vf &&
			(vf->source_type != VFRAME_SOURCE_TYPE_HDMI &&
			(!IS_DI_POSTWRTIE(vf->type) &&
			!(vf->flag & VFRAME_FLAG_COMPOSER_DONE))))
			r |= (1 << 19); /* dos_uncomp */
		if (type & VIDTYPE_COMB_MODE)
			r |= (1 << 20);
		r |= 3 << 21;
		r |= 2 << 29;
		r |= bc_4k_444_10bit << 31;
		/* karry not sure bit 20-30 may update by vlsi */
		rdma_wr(vd_vfcd_reg->vfcd_afbc_enable, r);

		/* expand to 12 bit */
		/* karry not sure */
		u = (vf->bitdepth >> (BITDEPTH_U_SHIFT)) & 0x3;
		v = (vf->bitdepth >> (BITDEPTH_V_SHIFT)) & 0x3;
		if (vf->flag & VFRAME_FLAG_COMPOSER_DONE)
			y = 0;
		else
			y = 0xFFF;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_vfcd_reg->vfcd_afbc_dec_def_color,
			0x80 << (u + 16) |
			0x80 << v);

		r = conv_lbuf_len[layer->layer_id];
		//set format
		if ((type & VIDTYPE_VIU_444) ||
			(type & VIDTYPE_RGB_444))
			r |= 0;
		else if (type & VIDTYPE_VIU_422)
			r |= (1 << 12);
		else
			r |= (2 << 12);
		r |= y << 16;
		rdma_wr(vd_vfcd_reg->vfcd_afbc_conv_ctrl, r);

		if (type & VIDTYPE_COMPRESS_LOSS)
			rdma_wr(vd_vfcd_reg->vfcd_afbc_iquant_enable,
				((1 << 11) |
				(1 << 10) |
				(1 << 4) |
				(1 << 0)));
		else
			rdma_wr(vd_vfcd_reg->vfcd_afbc_iquant_enable, 0);

		rdma_wr(vd_vfcd_reg->vfcd_afbc_burst_ctrl,
			((ofset_brst4_en & 0x1) << 4) |
			((brst_len_add_en & 0x1) << 3) |
			((brst_len_add_value & 0x7) << 0));
		return;
	}

	if (frame_par->nocomp && vf->type_dw) {
		u32 fmt_temp = 0;
		/* for dw case, add type_dw for process dw type diff with */
		/* org vframe type, if vf->type_dw == 0, same with vf->type */
		type = vf->type_dw;
		if (type & VIDTYPE_VIU_NV12 || type & VIDTYPE_VIU_NV21)
			fmt_temp = PIX_420;
		else if (type & VIDTYPE_VIU_422)
			fmt_temp = PIX_422;
		else if (type & VIDTYPE_VIU_444 || type & VIDTYPE_RGB_444)
			fmt_temp = PIX_444;
		mif_setting->fmt = fmt_temp;
		if (debug_flag & DEBUG_FLAG_BASIC_INFO)
			pr_info("%s line=%d, for vd%d %p, vf->type:0x%x, vf->type_dw=0x%x, dw_fmt=0x%x\n",
				__func__, __LINE__,
				layer->layer_id, vf, vf->type, vf->type_dw, fmt_temp);
	}

	/* DI only output NV21 8bit DW buffer */
	if (frame_par->nocomp &&
	    vf->plane_num == 2 &&
	    (vf->flag & VFRAME_FLAG_DI_DW)) {
		type &= ~(VIDTYPE_VIU_SINGLE_PLANE |
			VIDTYPE_VIU_NV12 |
			VIDTYPE_VIU_422 |
			VIDTYPE_VIU_444 |
			VIDTYPE_RGB_444);
		type |= VIDTYPE_VIU_NV21;
	}

	/* vd mif burst len is 2 as default */
	burst_len = 2;
	if (vf->canvas0Addr != (u32)-1) {
		canvas_w = canvas_get_width
			(vf->canvas0Addr & 0xff);
	} else {
		canvas_w = vf->canvas0_config[0].width;
		/* 8bit yuv 0, p010 mode*/
		/* P010_MODE only worked when nv21 10bit */
		if (vf->type & VIDTYPE_VIU_NV21 || vf->type & VIDTYPE_VIU_NV12)
			p010_mode = vf->canvas0_config[0].bit_depth & P010_MODE;
	}

	if (canvas_w % 32)
		burst_len = 0;
	else if (canvas_w % 64)
		burst_len = 1;
	if (layer->mif_setting.block_mode) {
		burst_len = layer->mif_setting.block_mode == 1 ? 1 : 2;
		if (video_is_meson_t6x_cpu())
			burst_len--;
	}
	mif_setting->burst_len = burst_len;
	//dw, set bit again, no dw already call parse_mif_format
	if (frame_par->nocomp) {/*use dw data*/
		//double write data used bitdepth_dw
		if (BITDEPTH_HAS(vf->bitdepth_dw, BITDEPTH_Y10)) {
			if ((type & VIDTYPE_VIU_444) ||
				(type & VIDTYPE_RGB_444) ||
				((type & VIDTYPE_VIU_422) &&
				vf->bitdepth_dw & FULL_PACK_422_MODE) ||
				(((type & VIDTYPE_VIU_NV12) ||
				(type & VIDTYPE_VIU_NV21)) &&
				(vf->bitdepth_dw & FULL_PACK_420_MODE)))
				//10 bit full packet
				bit = PIX_10BIT;
			else
				//10 bit in 12 bit
				bit = PIX_10_IN_12BIT;
		} else {
			if (p010_mode)
				bit = PIX_10_IN_16BIT;
			else
				bit = PIX_8BIT;
		}
		mif_setting->bit = bit;
	}
	vd_set_blk_mode_t6w(layer, layer->mif_setting.block_mode);

	if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR) {
		little_endian = 1;
		swap_64 = 0;
	} else {
		little_endian = 0;
		swap_64 = 1;
	}

	if (frame_par->hscale_skip_count)
		reg_hz_avg = 1;

	if (glayer_info[0].reverse) {
		mif_setting->mif_x_rev = 1;
		mif_setting->mif_y_rev = 1;
	} else if (glayer_info[0].mirror == H_MIRROR) {
		mif_setting->mif_x_rev = 1;
		mif_setting->mif_y_rev = 0;
	} else if (glayer_info[0].mirror == V_MIRROR) {
		mif_setting->mif_x_rev = 0;
		mif_setting->mif_y_rev = 1;
	} else {
		mif_setting->mif_x_rev = 0;
		mif_setting->mif_y_rev = 0;
	}

	uv_swap = is_rdmif_frame_need_swap(vf->type,
		little_endian, mif_setting->mif_x_rev);
	if (vf->type_ext & VIDTYPE_EXT_422_10_2P_DPSS) {
		if (mif_setting->mif_x_rev)
			uv_swap = 1;
		else
			uv_swap = 0;
	}
	mif_setting->endian = little_endian;
	mif_setting->swap_64 = swap_64;
	mif_setting->uv_swap = uv_swap;
	mif_setting->reg_hz_avg = reg_hz_avg;
	layer->mif_setting.uv_swap = uv_swap;

	/* chroma formatter */
	// luma only 10bit hfmt same as yuv422
	if (((type & VIDTYPE_VIU_444) ||
	    (type & VIDTYPE_RGB_444)) &&
	    !luma_only_10bit) {
		hformatter = 0;
		vformatter = 0;
		mif_setting->hformatter = hformatter;
		mif_setting->vformatter = vformatter;
		if (is_mvc)
			mif_setting->vformatter_mvc = vformatter;
		mif_setting->hfmt_en = false;
		mif_setting->vfmt_en = false;
	} else {
		/* TODO: if always use HFORMATTER_REPEAT */
		if (is_crop_left_odd(frame_par)) {
			if ((type & VIDTYPE_VIU_NV21) ||
			     (type & VIDTYPE_VIU_NV12) ||
			    (type & VIDTYPE_VIU_422))
				hphase = 0x8 << HFORMATTER_PHASE_BIT;
		}
		if (frame_par->hscale_skip_count &&
		    (type & VIDTYPE_VIU_422)) {
			hformatter =
			(HFORMATTER_YC_RATIO_2_1 |
			hphase);
			mif_setting->hfmt_en = false;
		} else {
			hformatter =
				(HFORMATTER_YC_RATIO_2_1 |
				hphase |
				HFORMATTER_EN);
			mif_setting->hfmt_en = true;
		}
		if (is_amdv_on())
			hformatter |= HFORMATTER_REPEAT;
		mif_setting->hformatter = hformatter;

		vrepeat = VFORMATTER_RPTLINE0_EN;
		vini_phase = (0xc << VFORMATTER_INIPHASE_BIT);
		if (type & VIDTYPE_VIU_422 || luma_only_10bit) {
			vformatter = 0;
			vphase = (0x10 << VFORMATTER_PHASE_BIT);
			mif_setting->vfmt_en = false;
		} else {
			/*vlsi suggest only for yuv420 vformatter should be 1*/
			vformatter = VFORMATTER_EN;
			vphase = (0x08 << VFORMATTER_PHASE_BIT);
			mif_setting->vfmt_en = true;
		}
		if (is_dovi_tv_on()) {
			/* dolby vision tv mode */
			vini_phase = (0 << VFORMATTER_INIPHASE_BIT);
			/* TODO: check the vrepeat */
			if (type & VIDTYPE_VIU_422)
				vrepeat = VFORMATTER_RPTLINE0_EN;
			else if (for_amdv_certification())/*v-repeat only for cert*/
				vrepeat = VFORMATTER_ALWAYS_RPT;
			else
				vrepeat = 0;
		} else if (is_mvc) {
			/* mvc source */
			vini_phase = (0xe << VFORMATTER_INIPHASE_BIT);
		} else if (type & VIDTYPE_TYPEMASK) {
			/* interlace source */
			if ((type & VIDTYPE_TYPEMASK) ==
			     VIDTYPE_INTERLACE_TOP)
				vini_phase =
					(0xe << VFORMATTER_INIPHASE_BIT);
			else
				vini_phase =
					(0xa << VFORMATTER_INIPHASE_BIT);
		}
		vformatter |= (vphase | vini_phase | vrepeat);
		mif_setting->vformatter = vformatter;
		if (is_mvc) {
			vini_phase = (0xa << VFORMATTER_INIPHASE_BIT);
			vformatter = (vphase | vini_phase
				| vrepeat | VFORMATTER_EN);
			mif_setting->vformatter_mvc = vformatter;
		}
	}

	/* LOOP/SKIP pattern */
	pat = vpat[frame_par->vscale_skip_count];

	/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
	/* only INTERLACE h264 vskip is effect */
	if (type & VIDTYPE_VIU_FIELD) {
		loop = 0;

		if (type & VIDTYPE_INTERLACE)
			pat = vpat[frame_par->vscale_skip_count >> 1];
	} else if (is_mvc) {
		loop = 0x11;
		if (framepacking_support)
			pat = 0;
		else
			pat = 0x80;
	} else if ((type & VIDTYPE_TYPEMASK) == VIDTYPE_INTERLACE_TOP) {
		loop = 0x11;
		pat <<= 4;
	} else {
		loop = 0;
	}
	mif_setting->loop = loop;
	mif_setting->pat = pat;

	if (is_mvc) {
		if (framepacking_support)
			pat = 0;
		else
			pat = 0x88;
		mif_setting->pat_mvc = pat;
	}

	/* picture 0/1 control */
	if ((((type & VIDTYPE_INTERLACE) == 0) &&
	     ((type & VIDTYPE_VIU_FIELD) == 0) &&
	     ((type & VIDTYPE_MVC) == 0)) ||
	    (frame_par->vpp_2pic_mode & 0x3)) {
		mif_setting->psel_mode = 2;/* two pic mode */
		/* progressive frame in two pictures */
		mif_setting->psel_loop = 0x01; /* loop pattern */
		if (frame_par->vpp_2pic_mode & VPP_PIC1_FIRST)
			mif_setting->psel_pattern = 1;
		else
			mif_setting->psel_pattern = 2;
	} else if (process_3d_type & MODE_3D_OUT_FA_MASK) {
		/*FA LR/TB output , do nothing*/
	} else {
		mif_setting->psel_mode = 0;
		mif_setting->psel_pattern = 0;
		mif_setting->psel_loop = 0;
	}
	layer->mif_setting.lbuf_en =
		(mif_setting->fmt == PIX_420) && mif_setting->vfmt_en;

	if ((vf->type & VIDTYPE_VIU_444) &&
		(vf->type_ext & VIDTYPE_EXT_LUMA_ONLY))
		mif_setting->luma_only = 1;
	else
		mif_setting->luma_only = 0;

	viu_pix_rdmif(layer, mif_setting);
}

static void vdx_set_dcu_t6w(struct video_layer_s *layer,
			struct vpp_frame_par_s *frame_par,
			struct vframe_s *vf)
{
	u32 r;
	u32 vphase, vini_phase, vformatter, vrepeat, hphase = 0;
	u32 hformatter;
	u32 pat, loop;
	static const u32 vpat[MAX_VSKIP_COUNT + 1] = {
		0, 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf};
	u32 y, u, v;
	u32 type, canvas_w;
	bool is_mvc = false;
	u8 burst_len = 1;
	int layer_id = layer->layer_id;
	u8 vpp_index = layer->vpp_index;
	struct mif_info_s *mif_setting;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	struct hw_vfcd_reg_s *vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	u32 vscale_skip_count = 0;
	u32 little_endian = 0, swap_64 = 0, uv_swap = 0, reg_hz_avg = 0;
	u32 ofset_brst4_en = 0, brst_len_add_en = 0, brst_len_add_value = 0;
	u32 bit, luma_only_10bit = 0, p010_mode = 0;

	if (!vf) {
		pr_err("%s vf is NULL\n", __func__);
		return;
	}
	if (!glayer_info[layer_id].layer_support)
		return;

	mif_setting = &layer->mif_info_setting;
	type = vf->type;
	if ((vf->type & VIDTYPE_VIU_444) &&
		(vf->type_ext & VIDTYPE_EXT_LUMA_ONLY) &&
		(BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10)))
		luma_only_10bit = 1;
	else
		luma_only_10bit = 0;

	if (type & VIDTYPE_MVC)
		is_mvc = true;
	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("%s for vd%d %p, type:0x%x, flag:%x, luma_only_10bit=%d\n",
			__func__, layer->layer_id, vf, type, vf->flag, luma_only_10bit);

	if (frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;

	if (type & VIDTYPE_COMPRESS) {
		vfcd_common_compress_info(layer, frame_par, vf);
		if (!is_compress_afbcd(layer)) {
			/* comb bit only works with afbc 444 data sources,
			 * but it affects afrc display, so disable it.
			 */
			rdma_wr_bits(vd_vfcd_reg->vfcd_afbc_enable, 0, 20, 1);
			set_afrcd_info(layer, vf);
			return set_vfcd_afrcd(layer, &layer->afrcd_info);
		}
		//vfcd_mmu_mode_en ,bc not support
		rdma_wr_bits(vd_vfcd_reg->vfcd_mmu_ctrl, 0, 0, 1);

		burst_len = 2;
		r = (3 << 24) |
			(vpp_hold_line[vpp_index] << 16) |
			(burst_len << 14);
			//(vf->bitdepth & BITDEPTH_MASK);

		/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
		/* only INTERLACE h264 vskip is effect */
		if ((vf->type & VIDTYPE_INTERLACE) &&
			(vf->type & VIDTYPE_VIU_FIELD))
			vscale_skip_count = 0;
		else
			vscale_skip_count = frame_par->vscale_skip_count;

		if (for_amdv_certification()) {
			if (frame_par->hscale_skip_count)
				r |= 0x11;
			if (vscale_skip_count)
				r |= 0x44;
		} else {
			if (frame_par->hscale_skip_count)
				r |= 0x33;
			if (vscale_skip_count)
				r |= 0xcc;
		}

		/* FIXME: don't use glayer_info[1].reverse */
		if (glayer_info[layer_id].reverse)
			r |= (1 << 26) | (1 << 27);
		else if (glayer_info[layer_id].mirror == H_MIRROR)
			r |= (1 << 26) | (0 << 27);
		else if (glayer_info[layer_id].mirror == V_MIRROR)
			r |= (0 << 26) | (1 << 27);

		if (vf->bitdepth & BITDEPTH_SAVING_MODE)
			r |= (1 << 28); /* mem_saving_mode */
		if (type & VIDTYPE_SCATTER)
			r |= (1 << 29);
		r |= (1 << 30);
		rdma_wr(vd_vfcd_reg->vfcd_afbc_mode, r);

		r = 0x1701;
		if (vf &&
			(vf->source_type != VFRAME_SOURCE_TYPE_HDMI &&
			(!IS_DI_POSTWRTIE(vf->type) &&
			!(vf->flag & VFRAME_FLAG_COMPOSER_DONE))))
			r |= (1 << 19); /* dos_uncomp */
		if (type & VIDTYPE_COMB_MODE)
			r |= (1 << 20);
		r |= 3 << 21;
		r |= 2 << 29;
		/* karry not sure bit 20-30 may update by vlsi */
		rdma_wr(vd_vfcd_reg->vfcd_afbc_enable, r);

		/* expand to 12 bit */
		/* karry not sure */
		u = (vf->bitdepth >> (BITDEPTH_U_SHIFT)) & 0x3;
		v = (vf->bitdepth >> (BITDEPTH_V_SHIFT)) & 0x3;
		if (vf->flag & VFRAME_FLAG_COMPOSER_DONE)
			y = 0;
		else
			y = 0xFFF;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_vfcd_reg->vfcd_afbc_dec_def_color,
			0x80 << (u + 16) |
			0x80 << v);

		r = conv_lbuf_len[layer_id];
		if ((type & VIDTYPE_VIU_444) ||
			(type & VIDTYPE_RGB_444))
			r |= 0;
		else if (type & VIDTYPE_VIU_422)
			r |= (1 << 12);
		else
			r |= (2 << 12);
		r |= y << 16;
		rdma_wr(vd_vfcd_reg->vfcd_afbc_conv_ctrl, r);

		if (type & VIDTYPE_COMPRESS_LOSS)
			rdma_wr(vd_vfcd_reg->vfcd_afbc_iquant_enable,
				((1 << 11) |
				(1 << 10) |
				(1 << 4) |
				(1 << 0)));
		else
			rdma_wr(vd_vfcd_reg->vfcd_afbc_iquant_enable, 0);

		rdma_wr(vd_vfcd_reg->vfcd_afbc_burst_ctrl,
			((ofset_brst4_en & 0x1) << 4) |
			((brst_len_add_en & 0x1) << 3) |
			((brst_len_add_value & 0x7) << 0));
		return;
	}

	/* DI only output NV21 8bit DW buffer */
	if (frame_par->nocomp &&
	    vf->plane_num == 2 &&
	    (vf->flag & VFRAME_FLAG_DI_DW)) {
		type &= ~(VIDTYPE_VIU_SINGLE_PLANE |
			VIDTYPE_VIU_NV12 |
			VIDTYPE_VIU_422 |
			VIDTYPE_VIU_444 |
			VIDTYPE_RGB_444);
		type |= VIDTYPE_VIU_NV21;
	}

	/* vd mif burst len is 2 as default */
	burst_len = 2;
	if (vf->canvas0Addr != (u32)-1) {
		canvas_w = canvas_get_width
			(vf->canvas0Addr & 0xff);
	} else {
		canvas_w = vf->canvas0_config[0].width;
		/* 8bit yuv 0, p010 mode*/
		/* P010_MODE only worked when nv21 10bit */
		if (vf->type & VIDTYPE_VIU_NV21 || vf->type & VIDTYPE_VIU_NV12)
			p010_mode = vf->canvas0_config[0].bit_depth & P010_MODE;
	}

	if (canvas_w % 32)
		burst_len = 0;
	else if (canvas_w % 64)
		burst_len = 1;
	if (layer->mif_setting.block_mode) {
		burst_len = layer->mif_setting.block_mode == 1 ? 1 : 2;
		if (cur_dev->has_2ppc_support)
			burst_len--;
	}
	mif_setting->burst_len = burst_len;

	//dw, set bit again, no dw already call parse_mif_format
	if (frame_par->nocomp) {/*use dw data*/
		//double write data used bitdepth_dw
		if (BITDEPTH_HAS(vf->bitdepth_dw, BITDEPTH_Y10)) {
			if ((vf->type & VIDTYPE_VIU_444) ||
				(vf->type & VIDTYPE_RGB_444) ||
				((vf->type & VIDTYPE_VIU_422) &&
				vf->bitdepth_dw & FULL_PACK_422_MODE) ||
				(((vf->type & VIDTYPE_VIU_NV12) ||
				(vf->type & VIDTYPE_VIU_NV21)) &&
				(vf->bitdepth_dw & FULL_PACK_420_MODE)))
				//10 bit full packet
				bit = PIX_10BIT;
			else
				//10 bit in 12 bit
				bit = PIX_10_IN_12BIT;
		} else {
			if (p010_mode)
				bit = PIX_10_IN_16BIT;
			else
				bit = PIX_8BIT;
		}
		mif_setting->bit = bit;
	}
	vd_set_blk_mode_t6w(layer, layer->mif_setting.block_mode);

	if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR) {
		little_endian = 1;
		swap_64 = 0;
	} else {
		little_endian = 0;
		swap_64 = 1;
	}

	if (frame_par->hscale_skip_count)
		reg_hz_avg = 1;

	if (glayer_info[layer_id].reverse) {
		mif_setting->mif_x_rev = 1;
		mif_setting->mif_y_rev = 1;
	} else if (glayer_info[layer_id].mirror == H_MIRROR) {
		mif_setting->mif_x_rev = 1;
		mif_setting->mif_y_rev = 0;
	} else if (glayer_info[layer_id].mirror == V_MIRROR) {
		mif_setting->mif_x_rev = 0;
		mif_setting->mif_y_rev = 1;
	} else {
		mif_setting->mif_x_rev = 0;
		mif_setting->mif_y_rev = 0;
	}

	uv_swap = is_rdmif_frame_need_swap(vf->type,
		little_endian, mif_setting->mif_x_rev);
	if (vf->type_ext & VIDTYPE_EXT_422_10_2P_DPSS) {
		if (mif_setting->mif_x_rev)
			uv_swap = 1;
		else
			uv_swap = 0;
	}
	mif_setting->endian = little_endian;
	mif_setting->swap_64 = swap_64;
	mif_setting->uv_swap = uv_swap;
	mif_setting->reg_hz_avg = reg_hz_avg;
	layer->mif_setting.uv_swap = uv_swap;

	/* chroma formatter */
	if (((type & VIDTYPE_VIU_444) ||
	    (type & VIDTYPE_RGB_444)) &&
	    !luma_only_10bit) {
		hformatter = 0;
		vformatter = 0;
		if ((vf->type & VIDTYPE_VIU_444) &&
			(vf->type_ext & VIDTYPE_EXT_LUMA_ONLY) &&
			vf->bitdepth == BITDEPTH_Y10)
			hformatter = HFORMATTER_EN |
				HFORMATTER_YC_RATIO_2_1;
		mif_setting->hformatter = hformatter;
		mif_setting->vformatter = vformatter;
		if (is_mvc)
			mif_setting->vformatter_mvc = vformatter;
		mif_setting->hfmt_en = false;
		mif_setting->vfmt_en = false;
	} else {
		/* TODO: if always use HFORMATTER_REPEAT */
		if (is_crop_left_odd(frame_par)) {
			if ((type & VIDTYPE_VIU_NV21) ||
			     (type & VIDTYPE_VIU_NV12) ||
			    (type & VIDTYPE_VIU_422))
				hphase = 0x8 << HFORMATTER_PHASE_BIT;
		}
		if (frame_par->hscale_skip_count &&
		    (type & VIDTYPE_VIU_422)) {
			hformatter =
			(HFORMATTER_YC_RATIO_2_1 |
			hphase);
			mif_setting->hfmt_en = false;
		} else {
			hformatter =
				(HFORMATTER_YC_RATIO_2_1 |
				hphase |
				HFORMATTER_EN);
			mif_setting->hfmt_en = true;
		}
		if (is_amdv_on())
			hformatter |= HFORMATTER_REPEAT;
		mif_setting->hformatter = hformatter;

		vrepeat = VFORMATTER_RPTLINE0_EN;
		vini_phase = (0xc << VFORMATTER_INIPHASE_BIT);
		if (type & VIDTYPE_VIU_422 || luma_only_10bit) {
			vformatter = 0;
			vphase = (0x10 << VFORMATTER_PHASE_BIT);
			mif_setting->vfmt_en = false;
		} else {
			/*vlsi suggest only for yuv420 vformatter should be 1*/
			vformatter = VFORMATTER_EN;
			vphase = (0x08 << VFORMATTER_PHASE_BIT);
			mif_setting->vfmt_en = true;
		}
		if (is_dovi_tv_on()) {
			/* dolby vision tv mode */
			vini_phase = (0 << VFORMATTER_INIPHASE_BIT);
			/* TODO: check the vrepeat */
			if (type & VIDTYPE_VIU_422)
				vrepeat = VFORMATTER_RPTLINE0_EN;
			else if (for_amdv_certification())/*v-repeat only for cert*/
				vrepeat = VFORMATTER_ALWAYS_RPT;
			else
				vrepeat = 0;
		} else if (is_mvc) {
			/* mvc source */
			vini_phase = (0xe << VFORMATTER_INIPHASE_BIT);
		} else if (type & VIDTYPE_TYPEMASK) {
			/* interlace source */
			if ((type & VIDTYPE_TYPEMASK) ==
			     VIDTYPE_INTERLACE_TOP)
				vini_phase =
					(0xe << VFORMATTER_INIPHASE_BIT);
			else
				vini_phase =
					(0xa << VFORMATTER_INIPHASE_BIT);
		}
		vformatter |= (vphase | vini_phase | vrepeat);
		mif_setting->vformatter = vformatter;

		if (is_mvc) {
			vini_phase = (0xa << VFORMATTER_INIPHASE_BIT);
			vformatter = (vphase | vini_phase
				| vrepeat | VFORMATTER_EN);
			mif_setting->vformatter_mvc = vformatter;
		}
	}

	/* LOOP/SKIP pattern */
	pat = vpat[frame_par->vscale_skip_count];

	/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
	/* only INTERLACE h264 vskip is effect */
	if (type & VIDTYPE_VIU_FIELD) {
		loop = 0;

		if (type & VIDTYPE_INTERLACE)
			pat = vpat[frame_par->vscale_skip_count >> 1];
	} else if (is_mvc) {
		loop = 0x11;
		pat = 0x80;
	} else if ((type & VIDTYPE_TYPEMASK) == VIDTYPE_INTERLACE_TOP) {
		loop = 0x11;
		pat <<= 4;
	} else {
		loop = 0;
	}
	mif_setting->loop = loop;
	mif_setting->pat = pat;

	if (is_mvc) {
		pat = 0x88;
		mif_setting->pat_mvc = pat;
	}
	layer->mif_setting.lbuf_en =
		(mif_setting->fmt == PIX_420) && mif_setting->vfmt_en;
	if ((vf->type & VIDTYPE_VIU_444) &&
		(vf->type_ext & VIDTYPE_EXT_LUMA_ONLY))
		mif_setting->luma_only = 1;
	else
		mif_setting->luma_only = 0;
	viu_pix_rdmif(layer, mif_setting);
}

static void set_vd_mif_linear_cs(struct video_layer_s *layer,
				   struct canvas_s *cs0,
				   struct canvas_s *cs1,
				   struct canvas_s *cs2,
				   struct vframe_s *vf,
				   u32 lr_select)
{
	u32 y_line_stride = 0;
	u32 c_line_stride = 0;
	int y_buffer_width, c_buffer_width;
	u64 baddr_y, baddr_cb, baddr_cr;
	struct hw_vd_linear_reg_s *vd_mif_linear_reg = &layer->vd_mif_linear_reg;
	u8 vpp_index;
	u32 vd_if_baddr_y, vd_if_baddr_cb, vd_if_baddr_cr;
	u32 vd_if_stride_0, vd_if_stride_1;

	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		set_vd_mif_linear_cs_s5(layer, cs0, cs1, cs2, vf, lr_select);
		return;
	}
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		set_vd_mif_linear_cs_t6w(layer, cs0, cs1, cs2, vf, lr_select);
		return;
	}

	if (!lr_select) {
		vd_if_baddr_y = vd_mif_linear_reg->vd_if0_baddr_y;
		vd_if_baddr_cb = vd_mif_linear_reg->vd_if0_baddr_cb;
		vd_if_baddr_cr = vd_mif_linear_reg->vd_if0_baddr_cr;
		vd_if_stride_0 = vd_mif_linear_reg->vd_if0_stride_0;
		vd_if_stride_1 = vd_mif_linear_reg->vd_if0_stride_1;
	} else {
		vd_if_baddr_y = vd_mif_linear_reg->vd_if0_baddr_y_f1;
		vd_if_baddr_cb = vd_mif_linear_reg->vd_if0_baddr_cb_f1;
		vd_if_baddr_cr = vd_mif_linear_reg->vd_if0_baddr_cr_f1;
		vd_if_stride_0 = vd_mif_linear_reg->vd_if0_stride_0_f1;
		vd_if_stride_1 = vd_mif_linear_reg->vd_if0_stride_1_f1;
	}
	vpp_index = layer->vpp_index;
	if (((vf->type & VIDTYPE_VIU_444) && (vf->type & VIDTYPE_VIU_SINGLE_PLANE)) ||
		    (vf->type & VIDTYPE_RGB_444) ||
		    (vf->type & VIDTYPE_VIU_422)) {
		baddr_y = cs0->addr;
		y_buffer_width = cs0->width;
		y_line_stride = viu_line_stride(y_buffer_width);
		baddr_cb = 0;
		baddr_cr = 0;
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_y,
			baddr_y >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cb,
			baddr_cb >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cr,
			baddr_cr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_stride_0,
			y_line_stride | 0 << 16);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_if_stride_1,
			1 << 16 | 0, 0, 16);
	} else {
		baddr_y = cs0->addr;
		y_buffer_width = cs0->width;
		baddr_cb = cs1->addr;
		c_buffer_width = cs1->width;
		baddr_cr = cs2->addr;

		y_line_stride = viu_line_stride(y_buffer_width);
		c_line_stride = viu_line_stride(c_buffer_width);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_y,
			baddr_y >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cb,
			baddr_cb >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cr,
			baddr_cr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_stride_0,
			y_line_stride | c_line_stride << 16);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_if_stride_1,
			1 << 16 | c_line_stride, 0, 16);
	}
}

static void set_vd_mif_linear(struct video_layer_s *layer,
				   struct canvas_config_s *config,
				   u32 planes,
				   struct vframe_s *vf,
				   u32 lr_select)
{
	u32 y_line_stride = 0;
	u32 c_line_stride = 0;
	int y_buffer_width, c_buffer_width;
	u64 baddr_y, baddr_cb, baddr_cr;
	struct hw_vd_linear_reg_s *vd_mif_linear_reg = &layer->vd_mif_linear_reg;
	struct canvas_config_s *cfg = config;
	u8 vpp_index;
	u32 vd_if_baddr_y, vd_if_baddr_cb, vd_if_baddr_cr;
	u32 vd_if_stride_0, vd_if_stride_1;

	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		set_vd_mif_linear_s5(layer, config, planes, vf, lr_select);
		return;
	}
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		set_vd_mif_linear_t6w(layer, config, planes, vf, lr_select);
		return;
	}

	vpp_index = layer->vpp_index;
	if (!lr_select) {
		vd_if_baddr_y = vd_mif_linear_reg->vd_if0_baddr_y;
		vd_if_baddr_cb = vd_mif_linear_reg->vd_if0_baddr_cb;
		vd_if_baddr_cr = vd_mif_linear_reg->vd_if0_baddr_cr;
		vd_if_stride_0 = vd_mif_linear_reg->vd_if0_stride_0;
		vd_if_stride_1 = vd_mif_linear_reg->vd_if0_stride_1;
	} else {
		vd_if_baddr_y = vd_mif_linear_reg->vd_if0_baddr_y_f1;
		vd_if_baddr_cb = vd_mif_linear_reg->vd_if0_baddr_cb_f1;
		vd_if_baddr_cr = vd_mif_linear_reg->vd_if0_baddr_cr_f1;
		vd_if_stride_0 = vd_mif_linear_reg->vd_if0_stride_0_f1;
		vd_if_stride_1 = vd_mif_linear_reg->vd_if0_stride_1_f1;
	}
	switch (planes) {
	case 1:
		baddr_y = cfg->phy_addr;
		y_buffer_width = cfg->width;
		y_line_stride = viu_line_stride(y_buffer_width);
		baddr_cb = 0;
		baddr_cr = 0;
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_y,
			baddr_y >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cb,
			baddr_cb >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cr,
			baddr_cr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_stride_0,
			y_line_stride | 0 << 16);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_if_stride_1,
			1 << 16 | 0, 0, 16);
		break;
	case 2:
		baddr_y = cfg->phy_addr;
		y_buffer_width = cfg->width;
		cfg++;
		baddr_cb = cfg->phy_addr;
		c_buffer_width = cfg->width;
		baddr_cr = 0;
		y_line_stride = viu_line_stride(y_buffer_width);
		c_line_stride = viu_line_stride(c_buffer_width);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_y,
			baddr_y >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cb,
			baddr_cb >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cr,
			baddr_cr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_stride_0,
			y_line_stride | c_line_stride << 16);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_if_stride_1,
			1 << 16 | c_line_stride, 0, 16);
		break;
	case 3:
		baddr_y = cfg->phy_addr;
		y_buffer_width = cfg->width;
		cfg++;
		baddr_cb = cfg->phy_addr;
		c_buffer_width = cfg->width;
		cfg++;
		baddr_cr = cfg->phy_addr;
		y_line_stride = viu_line_stride(y_buffer_width);
		c_line_stride = viu_line_stride(c_buffer_width);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_y,
			baddr_y >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cb,
			baddr_cb >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_baddr_cr,
			baddr_cr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_if_stride_0,
			y_line_stride | c_line_stride << 16);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_if_stride_1,
			1 << 16 | c_line_stride, 0, 16);
		break;
	default:
		pr_err("error planes=%d\n", planes);
		break;
	}
}

static void vd_set_blk_mode(struct video_layer_s *layer, u8 block_mode)
{
	struct hw_vd_reg_s *vd_mif_reg = &layer->vd_mif_reg;
	u32 pic_32byte_aligned = 0;
	u8 vpp_index;
	u8 burst_len = layer->mif_setting.burst_len;

	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		vd_set_blk_mode_s5(layer, block_mode);
		return;
	}
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		vd_set_blk_mode_t6w(layer, block_mode);
		return;
	}

	vpp_index = layer->vpp_index;
	if (block_mode == 1 || block_mode == 2)
		pic_32byte_aligned = 7;

	cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_mif_reg->vd_if0_gen_reg3,
		burst_len, 12, 2);
	cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_mif_reg->vd_if0_gen_reg3,
		burst_len, 14, 2);
	cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_mif_reg->vd_if0_gen_reg3,
		(pic_32byte_aligned << 6) |
		(block_mode << 4) |
		(block_mode << 2) |
		(block_mode << 0),
		18,
		9);
	/* VD1_IF0_STRIDE_1_F1 bit31:18 same as vd_if0_gen_reg3 */
	if ((process_3d_type & MODE_3D_ENABLE) &&
		cur_dev->mif_linear) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(layer->vd_mif_linear_reg.vd_if0_stride_1_f1,
			(pic_32byte_aligned << 6) |
			(block_mode << 4) |
			(block_mode << 2) |
			(block_mode << 0),
			18,
			9);
	}
}

static void set_vd1_vd2_mux_reg(u8 vpp_index)
{
	cur_dev->rdma_func[vpp_index].rdma_wr
		(VPP_INPUT_CTRL, 0x280);

}

static void set_vd1_vd2_unmux_reg(u8 vpp_index)
{
	cur_dev->rdma_func[vpp_index].rdma_wr
		(VPP_INPUT_CTRL, 0x440);

}

static void vd1_set_dcu(struct video_layer_s *layer,
			struct vpp_frame_par_s *frame_par,
			struct vframe_s *vf)
{
	u32 r;
	u32 vphase, vini_phase, vformatter, vrepeat, hphase = 0;
	u32 hformatter;
	u32 pat, loop;
	static const u32 vpat[MAX_VSKIP_COUNT + 1] = {
		0, 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf};
	u32 y, u, v;
	u32 type, bit_mode = 0, canvas_w;
	bool is_mvc = false;
	u8 burst_len = 1;
	struct hw_vd_reg_s *vd_mif_reg = &layer->vd_mif_reg;
	struct hw_vd_reg_s *vd2_mif_reg = &vd_layer[1].vd_mif_reg;
	struct hw_afbc_reg_s *vd_afbc_reg = &layer->vd_afbc_reg;
	bool di_post = false, di_pre_link = false;
	u8 vpp_index = layer->vpp_index;
	bool skip_afbc = false, interlace_top_swap = false;
	u32 vscale_skip_count = 0, p010_mode = 0;

	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		return vd1_set_dcu_t6w(layer, frame_par, vf);

	if (!vf) {
		pr_info("%s vf NULL, return\n", __func__);
		return;
	}

	type = vf->type;
#ifdef ENABLE_PLINK
	if (cur_dev->share_afbc_with_di &&
	    !layer->vd1_vd2_mux &&
	    !is_local_vf(vf) &&
	    is_plink_on(layer) &&
	    is_plink_source(vf)) {
		struct vframe_s *dec_vf;

		/* TODO: check postlink with afbc interlace case */
		if (vf->uvm_vf)
			dec_vf = vf->uvm_vf;
		else
			dec_vf = (struct vframe_s *)vf->vf_ext;
		if (dec_vf && (dec_vf->type & VIDTYPE_COMPRESS)) {
			type |= VIDTYPE_COMPRESS;
			skip_afbc = true;
		}
	}
#endif

	if (type & VIDTYPE_MVC)
		is_mvc = true;

	pr_debug("%s for vd%d %p, type:0x%x, flag:%x\n",
		 __func__, layer->layer_id, vf, type, vf->flag);
	if (cur_dev->display_module != C3_DISPLAY_MODULE) {
		if (layer->vd1_vd2_mux) {
			vd_mif_reg = &vd_layer[1].vd_mif_reg;
			vd_afbc_reg = &vd_layer[1].vd_afbc_reg;
			set_vd1_vd2_mux_reg(vpp_index);
		} else {
			set_vd1_vd2_unmux_reg(vpp_index);
		}
	}

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (is_di_post_mode(vf) && is_di_post_on())
		di_post = true;
#ifdef ENABLE_PLINK
	if (is_plink_on(layer)) {
		if (IS_DI_PSTLINK(vf->di_flag))
			di_post = true;
		else
			di_pre_link = true;
	}
#endif
#endif

	if (frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;
/*
 * not dead code,just for T5DB enable
 */
/*coverity[dead_error_line:SUPPRESS]*/
	if (skip_afbc && (type & VIDTYPE_COMPRESS)) {
		/* t5d_revb, txhd2, t6d will set afbc */
		vd1_path_select(layer, true, false, di_post, di_pre_link);
		if (video_is_meson_t5d_revb_cpu())
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VD1_AFBCD0_MISC_CTRL,
			/* vd1 afbc to di */
			1, 1, 1);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_gen_reg, 0);
		return;
	} else if (type & VIDTYPE_COMPRESS) {
		if (cur_dev->display_module == T7_DISPLAY_MODULE ||
			is_meson_s6_cpu()) {
			if (conv_lbuf_len[layer->layer_id] == VIDEO_USE_4K_RAM)
				r = 3;
			else
				r = 1;

			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_afbc_reg->afbc_top_ctrl,
				 r, 13, 2);
		}
		if (!legacy_vpp || is_meson_txlx_cpu())
			burst_len = 2;
		r = (3 << 24) |
			(vpp_hold_line[vpp_index] << 16) |
			(burst_len << 14) | /* burst1 */
			(vf->bitdepth & BITDEPTH_MASK);

		/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
		/* only INTERLACE h264 vskip is effect */
		if ((vf->type & VIDTYPE_INTERLACE) &&
			(vf->type & VIDTYPE_VIU_FIELD))
			vscale_skip_count = 0;
		else
			vscale_skip_count = frame_par->vscale_skip_count;

		if (for_amdv_certification()) {
			if (frame_par->hscale_skip_count)
				r |= 0x11;
			if (vscale_skip_count)
				r |= 0x44;
		} else {
			if (frame_par->hscale_skip_count)
				r |= 0x33;
			if (vscale_skip_count)
				r |= 0xcc;
		}

		/* FIXME: don't use glayer_info[0].reverse */
		if (glayer_info[0].reverse)
			r |= (1 << 26) | (1 << 27);
		else if (glayer_info[0].mirror == H_MIRROR)
			r |= (1 << 26) | (0 << 27);
		else if (glayer_info[0].mirror == V_MIRROR)
			r |= (0 << 26) | (1 << 27);

		if (vf->bitdepth & BITDEPTH_SAVING_MODE)
			r |= (1 << 28); /* mem_saving_mode */
		if (type & VIDTYPE_SCATTER)
			r |= (1 << 29);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_mode, r);

		r = 0x1700;
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if (vf &&
			    (vf->source_type != VFRAME_SOURCE_TYPE_HDMI &&
				(!IS_DI_POSTWRTIE(vf->type) &&
				!(vf->flag & VFRAME_FLAG_COMPOSER_DONE))))
				r |= (1 << 19); /* dos_uncomp */
			if (type & VIDTYPE_COMB_MODE)
				r |= (1 << 20);
		}
		/* chip attr share_afbc_with_di = 0, disable vd1 afbc when pre-link enabled */
		if (is_plink_on(layer))
			r = 0;
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_enable, r);

		r = conv_lbuf_len[layer->layer_id];
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if ((type & VIDTYPE_VIU_444) ||
			    (type & VIDTYPE_RGB_444))
				r |= 0;
			else if (type & VIDTYPE_VIU_422)
				r |= (1 << 12);
			else
				r |= (2 << 12);
		}
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_conv_ctrl, r);

		u = (vf->bitdepth >> (BITDEPTH_U_SHIFT)) & 0x3;
		v = (vf->bitdepth >> (BITDEPTH_V_SHIFT)) & 0x3;
		if (vf->flag & VFRAME_FLAG_COMPOSER_DONE)
			y = 0;
		else
			y = 0x3FF;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_dec_def_color,
			y << 20 | /*Y,bit20+*/
			0x80 << (u + 10) |
			0x80 << v);
		/* chroma formatter */
		r = HFORMATTER_REPEAT |
			HFORMATTER_YC_RATIO_2_1 |
			HFORMATTER_EN |
			(0x8 << VFORMATTER_PHASE_BIT) |
			VFORMATTER_EN;
		if (is_dovi_tv_on())
			r |= VFORMATTER_ALWAYS_RPT |
				(0x0 << VFORMATTER_INIPHASE_BIT);
		else
			r |= VFORMATTER_RPTLINE0_EN |
				(0xc << VFORMATTER_INIPHASE_BIT);
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if ((type & VIDTYPE_VIU_444) ||
			    (type & VIDTYPE_RGB_444)) {
				r &= ~HFORMATTER_EN;
				r &= ~VFORMATTER_EN;
				r &= ~HFORMATTER_YC_RATIO_2_1;
			} else if (type & VIDTYPE_VIU_422) {
				r &= ~VFORMATTER_EN;
			}
		}
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_vd_cfmt_ctrl, r);

		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if (type & VIDTYPE_COMPRESS_LOSS)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_afbc_reg->afbcdec_iquant_enable,
					((1 << 11) |
					(1 << 10) |
					(1 << 4) |
					(1 << 0)));
			else
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_afbc_reg->afbcdec_iquant_enable, 0);
		}
		vd1_path_select(layer, true, false, di_post, di_pre_link);
		if (is_mvc)
			vdx_path_select(layer, true, false);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_gen_reg, 0);
		return;
	}

	/* DI only output NV21 8bit DW buffer */
	if (frame_par->nocomp &&
	    vf->plane_num == 2 &&
	    (vf->flag & VFRAME_FLAG_DI_DW)) {
		type &= ~(VIDTYPE_VIU_SINGLE_PLANE |
			VIDTYPE_VIU_NV12 |
			VIDTYPE_VIU_422 |
			VIDTYPE_VIU_444 |
			VIDTYPE_RGB_444);
		type |= VIDTYPE_VIU_NV21;
	}

	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		is_meson_s6_cpu())
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_afbc_reg->afbc_top_ctrl,
			0, 13, 2);

	/* vd mif burst len is 2 as default */
	burst_len = 2;
	if (vf->canvas0Addr != (u32)-1)
		canvas_w = canvas_get_width
			(vf->canvas0Addr & 0xff);
	else
		canvas_w = vf->canvas0_config[0].width;

	/* 8bit yuv 0, p010 mode*/
	/* P010_MODE only worked when nv21 10bit */
	if (vf->type & VIDTYPE_VIU_NV21 || vf->type & VIDTYPE_VIU_NV12)
		p010_mode = vf->canvas0_config[0].bit_depth & P010_MODE;

	if (canvas_w % 32)
		burst_len = 0;
	else if (canvas_w % 64)
		burst_len = 1;
	if (layer->mif_setting.block_mode) {
		burst_len = layer->mif_setting.block_mode == 1 ? 1 : 2;
		if (video_is_meson_a9_cpu())
			burst_len--;
	}
	layer->mif_setting.burst_len = burst_len;

	if (!frame_par->nocomp) {/*use afbc/mif data*/
		if ((BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10)) &&
		    !(vf->flag & VFRAME_FLAG_DI_DW)) {
			if ((vf->type & VIDTYPE_VIU_444) ||
			    (vf->type & VIDTYPE_RGB_444)) {
				bit_mode = 2;
			} else {
				if ((vf->bitdepth & FULL_PACK_422_MODE) ||
					(((vf->type & VIDTYPE_VIU_NV12) ||
					(vf->type & VIDTYPE_VIU_NV21)) &&
					(vf->bitdepth & FULL_PACK_420_MODE)))
					bit_mode = 3;
				else
					bit_mode = 1;
			}
		} else {
			bit_mode = 0;
		}
	} else {/*use dw data*/
		if (BITDEPTH_HAS(vf->bitdepth_dw, BITDEPTH_Y10)) {
			if ((vf->type & VIDTYPE_VIU_444) ||
				(vf->type & VIDTYPE_RGB_444)) {
				bit_mode = 2;
			} else {
				if ((vf->bitdepth_dw & FULL_PACK_422_MODE) ||
					(((vf->type & VIDTYPE_VIU_NV12) ||
					(vf->type & VIDTYPE_VIU_NV21)) &&
					(vf->bitdepth_dw & FULL_PACK_420_MODE)))
					bit_mode = 3;
				else
					bit_mode = 1;
			}
		} else {
			bit_mode = 0;
		}
	}

	if (!legacy_vpp) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg3,
			(bit_mode & 0x3), 8, 2);
		if (cur_dev->display_module == C3_DISPLAY_MODULE)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				p010_mode, 7, 1);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg3,
			(burst_len & 0x3), 1, 2);
		if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				0, 0, 1);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				1, 0, 1);
		vd_set_blk_mode(layer, layer->mif_setting.block_mode);
		if (is_mvc) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd2_mif_reg->vd_if0_gen_reg3,
				(bit_mode & 0x3), 8, 2);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd2_mif_reg->vd_if0_gen_reg3,
				(burst_len & 0x3), 1, 2);
			if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg3,
					0, 0, 1);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg3,
					1, 0, 1);
			vd_layer[1].mif_setting.burst_len = burst_len;
			vd_set_blk_mode(&vd_layer[1],
				layer->mif_setting.block_mode);
		}
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg3,
			(bit_mode & 0x3), 8, 2);
		if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				0, 0, 1);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				1, 0, 1);

		if (is_mvc) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd2_mif_reg->vd_if0_gen_reg3,
				(bit_mode & 0x3), 8, 2);
			if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg3,
					0, 0, 1);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg3,
					1, 0, 1);
		}
	}
#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (is_di_post_mode(vf)) {
		DI_POST_WR_REG_BITS
		(DI_IF1_GEN_REG3,
		(bit_mode & 0x3), 8, 2);
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TXLX))
			DI_POST_WR_REG_BITS
				(DI_IF2_GEN_REG3,
				(bit_mode & 0x3), 8, 2);
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
			DI_POST_WR_REG_BITS
				(DI_IF0_GEN_REG3,
				(bit_mode & 0x3), 8, 2);
	}
#endif
	if (glayer_info[0].need_no_compress ||
	    (vf->type & VIDTYPE_PRE_DI_AFBC)) {
		vd1_path_select(layer, false, true, di_post, di_pre_link);
	} else {
		vd1_path_select(layer, false, false, di_post, di_pre_link);
		if (is_mvc)
			vdx_path_select(layer, false, false);
		if (!layer->vd1_vd2_mux &&
			cur_dev->display_module != C3_DISPLAY_MODULE)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbc_enable, 0);
	}

	if (cur_dev->display_module != C3_DISPLAY_MODULE)
		r = (3 << VDIF_URGENT_BIT) |
			(vpp_hold_line[vpp_index] << VDIF_HOLD_LINES_BIT) |
			VDIF_FORMAT_SPLIT |
			VDIF_CHRO_RPT_LAST | VDIF_ENABLE;
	else
		r = (3 << VDIF_URGENT_BIT) |
			VDIF_LUMA_END_AT_LAST_LINE |
			(vpp_hold_line[vpp_index] << VDIF_HOLD_LINES_BIT) |
			VDIF_LAST_LINE |
			VDIF_FORMAT_SPLIT |
			(2 << VDIF_BURSTSIZE_Y_BIT) |
			(2 << VDIF_BURSTSIZE_CB_BIT) |
			(2 << VDIF_BURSTSIZE_CR_BIT) |
			VDIF_CHRO_RPT_LAST | VDIF_ENABLE;
			/* add no dummy data(bit25), push dummy pixel(bit18) */
	//yuv422 or yuv444 multi planes, disable rpt_last
	if (((vf->type & VIDTYPE_VIU_444) ||
		(vf->type & VIDTYPE_VIU_422)) &&
		!(vf->type & VIDTYPE_VIU_SINGLE_PLANE))
		r &= ~VDIF_CHRO_RPT_LAST;
	/*  | VDIF_RESET_ON_GO_FIELD;*/
	if (layer->global_debug & DEBUG_FLAG_GOFIELD_MANUL)
		r |= 1 << 7; /*for manul triggle gofiled.*/

	if ((type & VIDTYPE_VIU_SINGLE_PLANE) == 0) {
		r |= VDIF_SEPARATE_EN;
	} else {
		if (type & VIDTYPE_VIU_422)
			r |= VDIF_FORMAT_422;
		else
			r |= VDIF_FORMAT_RGB888_YUV444 |
			    VDIF_DEMUX_MODE_RGB_444;
	}

	/* if (cur_dev->display_module != C3_DISPLAY_MODULE) { */
	if (glayer_info[0].pps_support) {
		if (frame_par->hscale_skip_count) {
			if ((type & VIDTYPE_VIU_444) || (type & VIDTYPE_RGB_444))
				r |= VDIF_LUMA_HZ_AVG;
			else
				r |= VDIF_CHROMA_HZ_AVG | VDIF_LUMA_HZ_AVG;
		}
	}
	if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
		r |= (1 << 4);

	/*enable go field reset default according to vlsi*/
	r |= VDIF_RESET_ON_GO_FIELD;
	/* When pre-link enabled, disable vd1 rd mif */
	if (is_plink_on(layer))
		r = 0;
	cur_dev->rdma_func[vpp_index].rdma_wr(vd_mif_reg->vd_if0_gen_reg, r);
	if (is_mvc)
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd2_mif_reg->vd_if0_gen_reg, r);

	if (type & VIDTYPE_VIU_NV21 || type & VIDTYPE_VIU_NV61)
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2, 1, 0, 2);
	else if (type & VIDTYPE_VIU_NV12 || type & VIDTYPE_VIU_NV16)
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2, 2, 0, 2);
	else
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2, 0, 0, 2);

	/* FIXME: don't use glayer_info[0].reverse */
	if (cur_dev->display_module != C3_DISPLAY_MODULE) {
		if (glayer_info[0].reverse) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg2, 0xf, 2, 4);
			if (is_mvc)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg2, 0xf, 2, 4);
			//h264 interlace, need swap top/bottom when revese
			if (!(type & VIDTYPE_VIU_FIELD))
				interlace_top_swap = true;
		} else if (glayer_info[0].mirror == H_MIRROR) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg2, 0x5, 2, 4);
			if (is_mvc)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg2, 0x5, 2, 4);
		} else if (glayer_info[0].mirror == V_MIRROR) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg2, 0xa, 2, 4);
			if (is_mvc)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg2, 0xa, 2, 4);
			//h264 interlace, need swap top/bottom when revese
			if (!(type & VIDTYPE_VIU_FIELD))
				interlace_top_swap = true;
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg2, 0, 2, 4);
			if (is_mvc)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd2_mif_reg->vd_if0_gen_reg2, 0, 2, 4);
		}
	} else {
		if (glayer_info[0].reverse)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg2, 0x3, 2, 2);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg2, 0x0, 2, 2);
	}
	/* chroma formatter */
	if ((type & VIDTYPE_VIU_444) ||
	    (type & VIDTYPE_RGB_444)) {
		r = HFORMATTER_YC_RATIO_1_1;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->viu_vd_fmt_ctrl, r);
		if (is_mvc)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->viu_vd_fmt_ctrl, r);
	} else {
		/* TODO: if always use HFORMATTER_REPEAT */
		if (is_crop_left_odd(frame_par)) {
			if ((type & VIDTYPE_VIU_NV21) ||
			     (type & VIDTYPE_VIU_NV12) ||
			     (type & VIDTYPE_VIU_NV16) ||
			     (type & VIDTYPE_VIU_NV61) ||
			    (type & VIDTYPE_VIU_422))
				hphase = 0x8 << HFORMATTER_PHASE_BIT;
		}
		if (frame_par->hscale_skip_count &&
		    (type & VIDTYPE_VIU_422))
			hformatter =
			(HFORMATTER_YC_RATIO_2_1 |
			hphase);
		else
			hformatter =
				(HFORMATTER_YC_RATIO_2_1 |
				hphase |
				HFORMATTER_EN);
		if (is_amdv_on())
			hformatter |= HFORMATTER_REPEAT;
		vrepeat = VFORMATTER_RPTLINE0_EN;
		vini_phase = (0xc << VFORMATTER_INIPHASE_BIT);
		if (type & VIDTYPE_VIU_NV16 || type & VIDTYPE_VIU_NV61) {
			vformatter = 1;
			vphase = (0x10 << VFORMATTER_PHASE_BIT);
		} else if (type & VIDTYPE_VIU_422) {
			vformatter = 0;
			vphase = (0x10 << VFORMATTER_PHASE_BIT);
		} else {
			/*vlsi suggest only for yuv420 vformatter should be 1*/
			vformatter = VFORMATTER_EN;
			vphase = (0x08 << VFORMATTER_PHASE_BIT);
		}
		if (is_dovi_tv_on()) {
			/* dolby vision tv mode */
			vini_phase = (0 << VFORMATTER_INIPHASE_BIT);
			/* TODO: check the vrepeat */
			if (type & VIDTYPE_VIU_422)
				vrepeat = VFORMATTER_RPTLINE0_EN;
			else
				vrepeat = VFORMATTER_ALWAYS_RPT;
		} else if (is_mvc) {
			/* mvc source */
			vini_phase = (0xe << VFORMATTER_INIPHASE_BIT);
		} else if (type & VIDTYPE_TYPEMASK) {
			/* interlace source */
			if (((type & VIDTYPE_TYPEMASK) ==
			     VIDTYPE_INTERLACE_TOP) && !interlace_top_swap)
				vini_phase =
					(0xe << VFORMATTER_INIPHASE_BIT);
			else
				vini_phase =
					(0xa << VFORMATTER_INIPHASE_BIT);
		}
		vformatter |= (vphase | vini_phase | vrepeat);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->viu_vd_fmt_ctrl,
			hformatter | vformatter);

		if (is_mvc) {
			vini_phase = (0xa << VFORMATTER_INIPHASE_BIT);
			vformatter = (vphase | vini_phase
				| vrepeat | VFORMATTER_EN);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->viu_vd_fmt_ctrl,
				hformatter | vformatter);
		}
	}

	if (is_meson_txlx_cpu()	||
	    cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->viu_vd_fmt_ctrl,
			1, 29, 1);

	/* LOOP/SKIP pattern */
	pat = vpat[frame_par->vscale_skip_count];

	/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
	/* only INTERLACE h264 vskip is effect */
	if (type & VIDTYPE_VIU_FIELD) {
		loop = 0;

		if (type & VIDTYPE_INTERLACE)
			pat = vpat[frame_par->vscale_skip_count >> 1];
	} else if (is_mvc) {
		loop = 0x11;
		if (framepacking_support)
			pat = 0;
		else
			pat = 0x80;
	} else if (((type & VIDTYPE_TYPEMASK) == VIDTYPE_INTERLACE_TOP) &&
		!interlace_top_swap) {
		loop = 0x11;
		pat <<= 4;
	} else {
		loop = 0;
	}

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_rpt_loop,
		(loop << VDIF_CHROMA_LOOP1_BIT) |
		(loop << VDIF_LUMA_LOOP1_BIT) |
		(loop << VDIF_CHROMA_LOOP0_BIT) |
		(loop << VDIF_LUMA_LOOP0_BIT));
	if (is_mvc)
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd2_mif_reg->vd_if0_rpt_loop,
			(loop << VDIF_CHROMA_LOOP1_BIT) |
			(loop << VDIF_LUMA_LOOP1_BIT) |
			(loop << VDIF_CHROMA_LOOP0_BIT) |
			(loop << VDIF_LUMA_LOOP0_BIT));

	cur_dev->rdma_func[vpp_index].rdma_wr(vd_mif_reg->vd_if0_luma0_rpt_pat, pat);
	cur_dev->rdma_func[vpp_index].rdma_wr(vd_mif_reg->vd_if0_chroma0_rpt_pat, pat);
	cur_dev->rdma_func[vpp_index].rdma_wr(vd_mif_reg->vd_if0_luma1_rpt_pat, pat);
	cur_dev->rdma_func[vpp_index].rdma_wr(vd_mif_reg->vd_if0_chroma1_rpt_pat, pat);

	if (is_mvc) {
		if (framepacking_support)
			pat = 0;
		else
			pat = 0x88;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd2_mif_reg->vd_if0_luma0_rpt_pat, pat);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd2_mif_reg->vd_if0_chroma0_rpt_pat, pat);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd2_mif_reg->vd_if0_luma1_rpt_pat, pat);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd2_mif_reg->vd_if0_chroma1_rpt_pat, pat);
	}

	/* picture 0/1 control */
	if ((((type & VIDTYPE_INTERLACE) == 0) &&
	     ((type & VIDTYPE_VIU_FIELD) == 0) &&
	     ((type & VIDTYPE_MVC) == 0)) ||
	    (frame_par->vpp_2pic_mode & 0x3)) {
		/* progressive frame in two pictures */
		r = ((2 << 26) | /* two pic mode */
			(2 << 24) | /* use own last line */
			0x01); /* loop pattern */
		if (frame_par->vpp_2pic_mode & VPP_PIC1_FIRST)
			r |= (1 << 8); /* use pic1 first*/
		else
			r |= (2 << 8);	 /* use pic0 first */
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_psel, r);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_chroma_psel, r);
	} else if (process_3d_type & MODE_3D_OUT_FA_MASK) {
		/*FA LR/TB output , do nothing*/
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_psel, 0);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_chroma_psel, 0);
		if (is_mvc) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_luma_psel, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_chroma_psel, 0);
		}
	}
}

static void vdx_set_dcu(struct video_layer_s *layer,
			struct vpp_frame_par_s *frame_par,
			struct vframe_s *vf)
{
	u32 r;
	u32 vphase, vini_phase, vformatter, vrepeat, hphase = 0;
	u32 hformatter;
	u32 pat, loop;
	static const u32 vpat[MAX_VSKIP_COUNT + 1] = {
		0, 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe, 0xf};
	u32 y, u, v;
	u32 type, bit_mode = 0, canvas_w;
	bool is_mvc = false;
	u8 burst_len = 1;
	struct hw_vd_reg_s *vd_mif_reg = &layer->vd_mif_reg;
	struct hw_afbc_reg_s *vd_afbc_reg = &layer->vd_afbc_reg;
	int layer_id = layer->layer_id;
	u8 vpp_index = layer->vpp_index;
	u32 vscale_skip_count = 0;
	bool interlace_top_swap = false;

	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		return vdx_set_dcu_t6w(layer, frame_par, vf);

	if (!vf) {
		pr_err("%s vf is NULL\n", __func__);
		return;
	}
	if (!glayer_info[layer_id].layer_support)
		return;

	type = vf->type;
	if (type & VIDTYPE_MVC)
		is_mvc = true;
	pr_debug("%s for vd%d %p, type:0x%x, flag:%x\n",
		 __func__, layer->layer_id, vf, type, vf->flag);

	if (frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;

	if (type & VIDTYPE_COMPRESS) {
		if (cur_dev->display_module == T7_DISPLAY_MODULE ||
			is_meson_s6_cpu()) {
			if (conv_lbuf_len[layer->layer_id] == VIDEO_USE_4K_RAM)
				r = 3;
			else
				r = 1;

			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_afbc_reg->afbc_top_ctrl,
				 r, 13, 2);
		}

		if (!legacy_vpp || is_meson_txlx_cpu())
			burst_len = 2;
		r = (3 << 24) |
		    (vpp_hold_line[vpp_index] << 16) |
		    (burst_len << 14) | /* burst1 */
		    (vf->bitdepth & BITDEPTH_MASK);

		/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
		/* only INTERLACE h264 vskip is effect */
		if ((vf->type & VIDTYPE_INTERLACE) &&
			(vf->type & VIDTYPE_VIU_FIELD))
			vscale_skip_count = 0;
		else
			vscale_skip_count = frame_par->vscale_skip_count;

		if (for_amdv_certification()) {
			if (frame_par->hscale_skip_count)
				r |= 0x11;
			if (vscale_skip_count)
				r |= 0x44;
		} else {
			if (frame_par->hscale_skip_count)
				r |= 0x33;
			if (vscale_skip_count)
				r |= 0xcc;
		}

		/* FIXME: don't use glayer_info[1].reverse */
		if (glayer_info[layer_id].reverse)
			r |= (1 << 26) | (1 << 27);
		else if (glayer_info[layer_id].mirror == H_MIRROR)
			r |= (1 << 26) | (0 << 27);
		else if (glayer_info[layer_id].mirror == V_MIRROR)
			r |= (0 << 26) | (1 << 27);

		if (vf->bitdepth & BITDEPTH_SAVING_MODE)
			r |= (1 << 28); /* mem_saving_mode */
		if (type & VIDTYPE_SCATTER)
			r |= (1 << 29);
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_mode, r);

		r = 0x1700;
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if (vf &&
			    (vf->source_type != VFRAME_SOURCE_TYPE_HDMI &&
				(!IS_DI_POSTWRTIE(vf->type) &&
				!(vf->flag & VFRAME_FLAG_COMPOSER_DONE))))
				r |= (1 << 19); /* dos_uncomp */
			if (type & VIDTYPE_COMB_MODE)
				r |= (1 << 20);
		}
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_enable, r);

		r = conv_lbuf_len[layer_id];
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if ((type & VIDTYPE_VIU_444) ||
			    (type & VIDTYPE_RGB_444))
				r |= 0;
			else if (type & VIDTYPE_VIU_422)
				r |= (1 << 12);
			else
				r |= (2 << 12);
		}
		cur_dev->rdma_func[vpp_index].rdma_wr(vd_afbc_reg->afbc_conv_ctrl, r);

		u = (vf->bitdepth >> (BITDEPTH_U_SHIFT)) & 0x3;
		v = (vf->bitdepth >> (BITDEPTH_V_SHIFT)) & 0x3;
		if (vf->flag & VFRAME_FLAG_COMPOSER_DONE)
			y = 0;
		else
			y = 0x3FF;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_dec_def_color,
			y << 20 | /*Y,bit20+*/
			0x80 << (u + 10) |
			0x80 << v);

		/* chroma formatter */
		r = HFORMATTER_YC_RATIO_2_1 |
			HFORMATTER_EN |
			(0x8 << VFORMATTER_PHASE_BIT) |
			VFORMATTER_EN;
		if (video_lcevc.vd2_vd1_shared_vf) {
			r |= (0 << VFORMATTER_INIPHASE_BIT);
		} else {
			if (is_dovi_tv_on())
				r |= HFORMATTER_REPEAT |
					VFORMATTER_ALWAYS_RPT |
					(0x0 << VFORMATTER_INIPHASE_BIT);
			else if (is_amdv_on()) /* stb case */
				r |= HFORMATTER_REPEAT |
					VFORMATTER_RPTLINE0_EN |
					(0xc << VFORMATTER_INIPHASE_BIT);
			else
				r |= HFORMATTER_RRT_PIXEL0 |
					VFORMATTER_RPTLINE0_EN |
					(0 << VFORMATTER_INIPHASE_BIT);
		}
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if ((type & VIDTYPE_VIU_444) ||
			    (type & VIDTYPE_RGB_444)) {
				r &= ~HFORMATTER_EN;
				r &= ~VFORMATTER_EN;
				r &= ~HFORMATTER_YC_RATIO_2_1;
			} else if (type & VIDTYPE_VIU_422) {
				r &= ~VFORMATTER_EN;
			}
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_vd_cfmt_ctrl, r);

		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			if (type & VIDTYPE_COMPRESS_LOSS)
				cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbcdec_iquant_enable,
				((1 << 11) |
				(1 << 10) |
				(1 << 4) |
				(1 << 0)));
			else
				cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbcdec_iquant_enable, 0);
		}

		vdx_path_select(layer, true, false);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_gen_reg, 0);
		return;
	}

	/* DI only output NV21 8bit DW buffer */
	if (frame_par->nocomp &&
	    vf->plane_num == 2 &&
	    (vf->flag & VFRAME_FLAG_DI_DW)) {
		type &= ~(VIDTYPE_VIU_SINGLE_PLANE |
			VIDTYPE_VIU_NV12 |
			VIDTYPE_VIU_422 |
			VIDTYPE_VIU_444 |
			VIDTYPE_RGB_444);
		type |= VIDTYPE_VIU_NV21;
	}

	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		is_meson_s6_cpu())
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_afbc_reg->afbc_top_ctrl,
			0, 13, 2);

	/* vd mif burst len is 2 as default */
	burst_len = 2;
	if (vf->canvas0Addr != (u32)-1)
		canvas_w = canvas_get_width
			(vf->canvas0Addr & 0xff);
	else
		canvas_w = vf->canvas0_config[0].width;

	if (canvas_w % 32)
		burst_len = 0;
	else if (canvas_w % 64)
		burst_len = 1;
	if (layer->mif_setting.block_mode) {
		burst_len = layer->mif_setting.block_mode == 1 ? 1 : 2;
		if (video_is_meson_a9_cpu())
			burst_len--;
	}
	layer->mif_setting.burst_len = burst_len;

	if ((BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10)) &&
	    !(vf->flag & VFRAME_FLAG_DI_DW) &&
	    !frame_par->nocomp) {
		if ((vf->type & VIDTYPE_VIU_444) ||
		    (vf->type & VIDTYPE_RGB_444)) {
			bit_mode = 2;
		} else {
			if (vf->bitdepth & FULL_PACK_422_MODE)
				bit_mode = 3;
			else
				bit_mode = 1;
		}
	} else {
		bit_mode = 0;
	}

	vdx_path_select(layer, false, false);
	if (!legacy_vpp) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg3,
			(bit_mode & 0x3), 8, 2);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg3,
			(burst_len & 0x3), 1, 2);
		if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				0, 0, 1);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				1, 0, 1);
		vd_set_blk_mode(layer, layer->mif_setting.block_mode);
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg3,
			(bit_mode & 0x3), 8, 2);
		if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				0, 0, 1);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_mif_reg->vd_if0_gen_reg3,
				1, 0, 1);
	}
	if (!(cur_dev->rdma_func[vpp_index].rdma_rd(VIU_MISC_CTRL1) & 0x1))
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_enable, 0);

	r = (3 << VDIF_URGENT_BIT) |
		(vpp_hold_line[vpp_index] << VDIF_HOLD_LINES_BIT) |
		VDIF_FORMAT_SPLIT |
		VDIF_CHRO_RPT_LAST | VDIF_ENABLE;
	//yuv422 or yuv444 multi planes, disable rpt_last
	if (((vf->type & VIDTYPE_VIU_444) ||
		(vf->type & VIDTYPE_VIU_422)) &&
		!(vf->type & VIDTYPE_VIU_SINGLE_PLANE))
		r &= ~VDIF_CHRO_RPT_LAST;

	/*  | VDIF_RESET_ON_GO_FIELD;*/
	if (layer->global_debug & DEBUG_FLAG_GOFIELD_MANUL)
		r |= 1 << 7; /*for manul triggle gofiled.*/

	if ((type & VIDTYPE_VIU_SINGLE_PLANE) == 0) {
		r |= VDIF_SEPARATE_EN;
	} else {
		if (type & VIDTYPE_VIU_422)
			r |= VDIF_FORMAT_422;
		else
			r |= VDIF_FORMAT_RGB888_YUV444 |
			    VDIF_DEMUX_MODE_RGB_444;
	}

	if (frame_par->hscale_skip_count) {
		if ((type & VIDTYPE_VIU_444) || (type & VIDTYPE_RGB_444))
			r |= VDIF_LUMA_HZ_AVG;
		else
			r |= VDIF_CHROMA_HZ_AVG | VDIF_LUMA_HZ_AVG;
	}

	if (vf->flag & VFRAME_FLAG_VIDEO_LINEAR)
		r |= (1 << 4);

	cur_dev->rdma_func[vpp_index].rdma_wr(vd_mif_reg->vd_if0_gen_reg, r);

	if (type & VIDTYPE_VIU_NV21 || type & VIDTYPE_VIU_NV61)
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			1, 0, 2);
	else if (type & VIDTYPE_VIU_NV12 || type & VIDTYPE_VIU_NV16)
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			2, 0, 2);
	else
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			0, 0, 2);

	/* FIXME: don't use glayer_info[1].reverse */
	if (glayer_info[layer_id].reverse) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			0xf, 2, 4);
		//h264 interlace, need swap top/bottom when revese
		if (!(type & VIDTYPE_VIU_FIELD))
			interlace_top_swap = true;
	} else if (glayer_info[layer_id].mirror == H_MIRROR) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			0x5, 2, 4);
	} else if (glayer_info[layer_id].mirror == V_MIRROR) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			0xa, 2, 4);
		//h264 interlace, need swap top/bottom when revese
		if (!(type & VIDTYPE_VIU_FIELD))
			interlace_top_swap = true;
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->vd_if0_gen_reg2,
			0, 2, 4);
	}
	/* chroma formatter */
	if ((type & VIDTYPE_VIU_444) ||
	    (type & VIDTYPE_RGB_444)) {
		r = HFORMATTER_YC_RATIO_1_1;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->viu_vd_fmt_ctrl, r);
	} else {
		/* TODO: if always use HFORMATTER_REPEAT */
		if (is_crop_left_odd(frame_par)) {
			if ((type & VIDTYPE_VIU_NV21) ||
			     (type & VIDTYPE_VIU_NV12) ||
			    (type & VIDTYPE_VIU_422))
				hphase = 0x8 << HFORMATTER_PHASE_BIT;
		}
		if (frame_par->hscale_skip_count &&
		    (type & VIDTYPE_VIU_422))
			hformatter =
			(HFORMATTER_YC_RATIO_2_1 |
			hphase);
		else
			hformatter =
				(HFORMATTER_YC_RATIO_2_1 |
				hphase |
				HFORMATTER_EN);
		if (is_amdv_on())
			hformatter |= HFORMATTER_REPEAT;
		vrepeat = VFORMATTER_RPTLINE0_EN;
		vini_phase = (0xc << VFORMATTER_INIPHASE_BIT);
		if (type & VIDTYPE_VIU_NV16 || type & VIDTYPE_VIU_NV61) {
			vformatter = 1;
			vphase = (0x10 << VFORMATTER_PHASE_BIT);
		} else if (type & VIDTYPE_VIU_422) {
			vformatter = 0;
			vphase = (0x10 << VFORMATTER_PHASE_BIT);
		} else {
			/*vlsi suggest only for yuv420 vformatter should be 1*/
			vformatter = VFORMATTER_EN;
			vphase = (0x08 << VFORMATTER_PHASE_BIT);
		}
		if (is_dovi_tv_on()) {
			/* dolby vision tv mode */
			vini_phase = (0 << VFORMATTER_INIPHASE_BIT);
			/* TODO: check the vrepeat */
			if (type & VIDTYPE_VIU_422)
				vrepeat = VFORMATTER_RPTLINE0_EN;
			else
				vrepeat = VFORMATTER_ALWAYS_RPT;
		} else if (is_mvc) {
			/* mvc source */
			/* vini_phase = (0xe << VFORMATTER_INIPHASE_BIT); */
			vini_phase = (0xa << VFORMATTER_INIPHASE_BIT);
		} else if (type & VIDTYPE_TYPEMASK) {
			/* interlace source */
			if (((type & VIDTYPE_TYPEMASK) ==
			     VIDTYPE_INTERLACE_TOP) && !interlace_top_swap)
				vini_phase =
					(0xe << VFORMATTER_INIPHASE_BIT);
			else
				vini_phase =
					(0xa << VFORMATTER_INIPHASE_BIT);
		}
		vformatter |= (vphase | vini_phase | vrepeat);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->viu_vd_fmt_ctrl,
			hformatter | vformatter);
	}
	if (is_meson_txlx_cpu()	||
	    cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_mif_reg->viu_vd_fmt_ctrl,
			1, 29, 1);
	/* LOOP/SKIP pattern */
	pat = vpat[frame_par->vscale_skip_count];

	/* for FIELD INTERLACE from vdin & decoder afbc vskip is fake;*/
	/* only INTERLACE h264 vskip is effect */
	if (type & VIDTYPE_VIU_FIELD) {
		loop = 0;

		if (type & VIDTYPE_INTERLACE)
			pat = vpat[frame_par->vscale_skip_count >> 1];
	} else if (is_mvc) {
		loop = 0x11;
		pat = 0x80;
	} else if (((type & VIDTYPE_TYPEMASK) == VIDTYPE_INTERLACE_TOP) &&
		!interlace_top_swap) {
		loop = 0x11;
		pat <<= 4;
	} else {
		loop = 0;
	}

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_rpt_loop,
		(loop << VDIF_CHROMA_LOOP1_BIT) |
		(loop << VDIF_LUMA_LOOP1_BIT) |
		(loop << VDIF_CHROMA_LOOP0_BIT) |
		(loop << VDIF_LUMA_LOOP0_BIT));

	if (is_mvc)
		pat = 0x88;

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_luma0_rpt_pat, pat);
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_chroma0_rpt_pat, pat);
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_luma1_rpt_pat, pat);
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_chroma1_rpt_pat, pat);

	/* picture 0/1 control */
	if ((((type & VIDTYPE_INTERLACE) == 0) &&
	     ((type & VIDTYPE_VIU_FIELD) == 0) &&
	     ((type & VIDTYPE_MVC) == 0)) ||
	    (frame_par->vpp_2pic_mode & 0x3)) {
		/* progressive frame in two pictures */
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_psel, 0);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_chroma_psel, 0);
	}
}

static void vd_afbc_setting_tl1(struct video_layer_s *layer, struct mif_pos_s *setting)
{
	int crop_left, crop_top;
	int vsize_in, hsize_in;
	int mif_blk_bgn_h, mif_blk_end_h;
	int mif_blk_bgn_v, mif_blk_end_v;
	int pix_bgn_h, pix_end_h;
	int pix_bgn_v, pix_end_v;
	struct hw_afbc_reg_s *vd_afbc_reg;
	u8 vpp_index, layer_id;

	if (!setting)
		return;
	layer_id = layer->layer_id;
	vpp_index = layer->vpp_index;

	vd_afbc_reg = setting->p_vd_afbc_reg;
	/* afbc horizontal setting */
	crop_left = setting->start_x_lines;
	hsize_in = round_up
		((setting->src_w - 1) + 1, 32);
	mif_blk_bgn_h = crop_left / 32;
	mif_blk_end_h = (crop_left + setting->end_x_lines -
		setting->start_x_lines) / 32;
	pix_bgn_h = crop_left - mif_blk_bgn_h * 32;
	pix_end_h = pix_bgn_h + setting->end_x_lines -
		setting->start_x_lines;

	if (((process_3d_type & MODE_3D_FA) ||
	     (process_3d_type & MODE_FORCE_3D_FA_LR)) &&
	    setting->vpp_3d_mode == 1) {
		/* do nothing*/
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_mif_hor_scope,
			(mif_blk_bgn_h << 16) |
			mif_blk_end_h);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_pixel_hor_scope,
			((pix_bgn_h << 16) |
			pix_end_h));
	}

	/* afbc vertical setting */
	crop_top = setting->start_y_lines;
	vsize_in = round_up((setting->src_h - 1) + 1, 4);
	mif_blk_bgn_v = crop_top / 4;
	mif_blk_end_v = (crop_top + setting->end_y_lines -
		setting->start_y_lines) / 4;
	pix_bgn_v = crop_top - mif_blk_bgn_v * 4;
	pix_end_v = pix_bgn_v + setting->end_y_lines -
		setting->start_y_lines;

	if (layer_id != 2 &&
	   ((process_3d_type & MODE_3D_FA) ||
	   (process_3d_type & MODE_FORCE_3D_FA_TB)) &&
	    setting->vpp_3d_mode == 2) {
		int block_h;

		block_h = vsize_in;
		block_h = block_h / 8;
		if (toggle_3d_fa_frame == OUT_FA_B_FRAME) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbc_mif_ver_scope,
				(block_h << 16) |
				(vsize_in / 4));
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbc_mif_ver_scope,
				(0 << 16) |
				block_h);
		}
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_mif_ver_scope,
			(mif_blk_bgn_v << 16) |
			mif_blk_end_v);
	}
	if (video_is_meson_t3_cpu() ||
		video_is_meson_t5w_cpu()) {
		if ((pix_end_v - pix_bgn_v + 1) % 2) {
			if (pix_bgn_v % 2)
				pix_bgn_v--;
			else
				pix_end_v++;
		}
	}
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_pixel_ver_scope,
		(pix_bgn_v << 16) |
		pix_end_v);

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_size_in,
		(hsize_in << 16) |
		(vsize_in & 0xffff));
	return;
}

void vd_mif_setting(struct video_layer_s *layer,
			struct mif_pos_s *setting)
{
	u32 ls = 0, le = 0;
	u32 h_skip, v_skip, hc_skip, vc_skip;
	int l_aligned, r_aligned;
	int t_aligned, b_aligned, ori_t_aligned, ori_b_aligned;
	int content_w, content_l, content_r;
	struct hw_vd_reg_s *vd_mif_reg;
	struct hw_afbc_reg_s *vd_afbc_reg;
	u8 vpp_index, layer_id;

	if (!setting)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		if (layer->mosaic_mode) {
			int i;
			struct mosaic_frame_s *mosaic_frame;
			struct video_layer_s *virtual_layer;
			struct mif_pos_s *setting;

			for (i = 0; i < SLICE_NUM; i++) {
				mosaic_frame = get_mosaic_vframe_info(i);
				virtual_layer = &mosaic_frame->virtual_layer;
				if (!virtual_layer)
					return;
				setting = &virtual_layer->mif_setting;
				vd_mif_setting_t6w(virtual_layer, setting);
			}
			return;
		} else {
			return vd_mif_setting_t6w(layer, setting);
		}
	}

	layer_id = layer->layer_id;
	vpp_index = layer->vpp_index;
	vd_mif_reg = setting->p_vd_mif_reg;
	vd_afbc_reg = setting->p_vd_afbc_reg;
	h_skip = setting->h_skip + 1;
	v_skip = setting->v_skip + 1;
	hc_skip = setting->hc_skip;
	vc_skip = setting->vc_skip;

	/* vd horizontal setting */
	if (is_meson_t6d_cpu() && layer->dispbuf &&
		((layer->dispbuf->bitdepth & BITDEPTH_Y10) &&
		(((layer->dispbuf->type & VIDTYPE_VIU_NV12) ||
			layer->dispbuf->type & VIDTYPE_VIU_NV21)) &&
			(layer->dispbuf->bitdepth & FULL_PACK_420_MODE))) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_x0,
			((setting->l_hs_luma >> 1) << VDIF_PIC_START_BIT) |
			(setting->l_he_luma << VDIF_PIC_END_BIT));
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_x0,
			(setting->l_hs_luma << VDIF_PIC_START_BIT) |
			(setting->l_he_luma << VDIF_PIC_END_BIT));
	}
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_chroma_x0,
		(setting->l_hs_chrm << VDIF_PIC_START_BIT) |
		(setting->l_he_chrm << VDIF_PIC_END_BIT));

	if (cur_dev->display_module != C3_DISPLAY_MODULE) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_x1,
			(setting->r_hs_luma  << VDIF_PIC_START_BIT) |
			(setting->r_he_luma  << VDIF_PIC_END_BIT));

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_chroma_x1,
			(setting->r_hs_chrm << VDIF_PIC_START_BIT) |
			(setting->r_he_chrm << VDIF_PIC_END_BIT));
	}
	ls = setting->start_x_lines;
	le = setting->end_x_lines;
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->viu_vd_fmt_w,
		(((le - ls + 1) / h_skip)
		<< VD1_FMT_LUMA_WIDTH_BIT) |
		(((le / 2 - ls / 2 + 1) / h_skip)
		<< VD1_FMT_CHROMA_WIDTH_BIT));

	/* vd vertical setting */
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_luma_y0,
		(setting->l_vs_luma << VDIF_PIC_START_BIT) |
		(setting->l_ve_luma << VDIF_PIC_END_BIT));

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_mif_reg->vd_if0_chroma_y0,
		(setting->l_vs_chrm << VDIF_PIC_START_BIT) |
		(setting->l_ve_chrm << VDIF_PIC_END_BIT));

	if (cur_dev->display_module != C3_DISPLAY_MODULE) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_luma_y1,
			(setting->r_vs_luma << VDIF_PIC_START_BIT) |
			(setting->r_ve_luma << VDIF_PIC_END_BIT));

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_chroma_y1,
			(setting->r_vs_chrm << VDIF_PIC_START_BIT) |
			(setting->r_ve_chrm << VDIF_PIC_END_BIT));
	}
	if (setting->skip_afbc ||
		cur_dev->display_module == C3_DISPLAY_MODULE)
		goto SKIP_VD1_AFBC;

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_TL1)
		return vd_afbc_setting_tl1(layer, setting);

	/* afbc horizontal setting */
	if (setting->start_x_lines > 0 ||
	    (setting->end_x_lines < (setting->src_w - 1))) {
		/* also 0 line as start */
		l_aligned = round_down(0, 32);
		r_aligned = round_up
			((setting->src_w - 1) + 1, 32);
	} else {
		l_aligned = round_down
			(setting->start_x_lines, 32);
		r_aligned = round_up
			(setting->end_x_lines + 1, 32);
	}

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_vd_cfmt_w,
		(((r_aligned - l_aligned) / h_skip) << 16) |
		((r_aligned / 2 - l_aligned / hc_skip) / h_skip));

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_mif_hor_scope,
		((l_aligned / 32) << 16) |
		((r_aligned / 32) - 1));

	if (setting->reverse) {
		content_w = setting->end_x_lines
			- setting->start_x_lines + 1;
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1))
			content_l = 0;
		else
			content_l = r_aligned - setting->end_x_lines - 1;
		content_r = content_l + content_w - 1;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_pixel_hor_scope,
			(((content_l << 16)) | content_r) / h_skip);
	} else {
		if (((process_3d_type & MODE_3D_FA) ||
		     (process_3d_type & MODE_FORCE_3D_FA_LR)) &&
		    setting->vpp_3d_mode == 1) {
			/* do nothing*/
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbc_pixel_hor_scope,
				(((setting->start_x_lines - l_aligned) << 16) |
				(setting->end_x_lines - l_aligned)) / h_skip);
		}
	}

	/* afbc vertical setting */
	t_aligned = round_down(setting->start_y_lines, 4);
	b_aligned = round_up(setting->end_y_lines + 1, 4);

	ori_t_aligned = round_down(0, 4);
	ori_b_aligned = round_up((setting->src_h - 1) + 1, 4);

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_vd_cfmt_h,
		(b_aligned - t_aligned) / vc_skip / v_skip);

	if (layer_id == 0 &&
	     ((process_3d_type & MODE_3D_FA) ||
	     (process_3d_type & MODE_FORCE_3D_FA_TB)) &&
	    setting->vpp_3d_mode == 2) {
		int block_h;

		block_h = ori_b_aligned - ori_t_aligned;
		block_h = block_h / 8;
		if (toggle_3d_fa_frame == OUT_FA_B_FRAME) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbc_mif_ver_scope,
				(((ori_t_aligned / 4) +  block_h) << 16) |
				((ori_b_aligned / 4)  - 1));
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_afbc_reg->afbc_mif_ver_scope,
				((ori_t_aligned / 4) << 16) |
				((ori_t_aligned / 4)  + block_h - 1));
		}
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_mif_ver_scope,
			((t_aligned / 4) << 16) |
			((b_aligned / 4) - 1));
	}

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_mif_ver_scope,
		((t_aligned / 4) << 16) |
		((b_aligned / 4) - 1));

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_pixel_ver_scope,
		((setting->start_y_lines - t_aligned) << 16) |
		(setting->end_y_lines - t_aligned));

	/* TODO: if need remove this limit */
	/* afbc pixel vertical output region must be */
	/* [0, end_y_lines - start_y_lines] */
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_pixel_ver_scope,
		(setting->end_y_lines -
		setting->start_y_lines));

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vd_afbc_reg->afbc_size_in,
		((r_aligned - l_aligned) << 16) |
		((ori_b_aligned - ori_t_aligned) & 0xffff));
	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_GXL) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_size_out,
			(((r_aligned - l_aligned) / h_skip) << 16) |
			(((b_aligned - t_aligned) / v_skip) & 0xffff));
	}
SKIP_VD1_AFBC:
	return;
}

static void vd1_postscaler_setting(struct video_layer_s *layer, struct scaler_setting_s *setting)
{
	u32 misc_off, i;
	u32 r1, r2, r3;
	struct vpp_frame_par_s *frame_par;
	struct hw_pps_reg_s *vd_pps_reg;
	u8 vpp_index = layer->vpp_index;
	u32 vpp_vert_coeff;
	u32 vpp_horz_coeff;
	u32 hsize_in = 0, vsize_in = 0, dst_w = 0, dst_h = 0;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;
	bool sc_top_enable = false;
	u32 vpp_pre_hsc_en = 0, vpp_pre_vsc_en = 0;
	int ds_ratio = 1;
	int flt_num = 2;
	int pre_hscaler_table[4] = {0x100, 0x0, 0x0, 0x0};
	int pre_vscaler_table[2] = {0x100, 0x0};
	u32 hsc_rpt_p0_num0 = 1, hsc_init_rev_num0 = 4;
	u32 VPP_hf_ini_phase_ = 0, VPP_vf_init_phase = 0;
	u32 reg_prehsc_mode = 2, vsc_double_line_mode = 0;
	u32 vpp_vf_rpt_num = 1, vpp_vf_rcv_num = 4;
	u32 vpp_hf_start_phase_step, vpp_vsc_start_phase_step;
	u32 hdr_size_dpss_mode = 1, post_en_h = 1, post_en_v = 1;

	if (!setting || !setting->frame_par)
		return;
	if (!video_is_meson_t6x_cpu())
		return;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	hdr_size_dpss_mode = dpss_mode;
#endif
#endif
	vd_pps_reg = &layer->pps_reg;
	frame_par = setting->frame_par;
	misc_off = setting->misc_reg_offt;

	hsize_in = frame_par->VPP_line_in_length_;
	vsize_in = frame_par->VPP_pic_in_height_;

	dst_w = hsize_in;
	dst_h = vsize_in;

	if (layer->nr_pps_h_scaler_rate || layer->nr_pps_v_scaler_rate) {
		sc_top_enable = true;
		vpp_pre_hsc_en = 0;
		vpp_pre_vsc_en = 0;
		if (layer->nr_pps_h_scaler_rate)
			dst_w = hsize_in / (layer->nr_pps_h_scaler_rate + 1);
		if (layer->nr_pps_v_scaler_rate)
			dst_h = vsize_in / (layer->nr_pps_v_scaler_rate + 1);
	}

	r1 = 0;
	r2 = dst_w;
	r3 = dst_w - 1;
	vpp_hf_start_phase_step = ((hsize_in << 20) / dst_w) << 4;
	vpp_vsc_start_phase_step = ((vsize_in << 20) / dst_h) << 4;
	#ifdef check_later
	if (vpp_pre_hsc_en)
		vpp_hf_start_phase_step >>= 1;
	if (vpp_pre_vsc_en)
		vpp_vsc_start_phase_step >>= 1;
	#endif
	VPP_vf_init_phase = 0;
	VPP_hf_ini_phase_ = 0;
	vpp_horz_coeff = 0x00800000;
	vpp_vert_coeff = 0x00800000;

	if (debug_flag & DEBUG_FLAG_BASIC_INFO)
		pr_info("%s:vpp_pre_h/vsc_en=%d, %d, h/vsize_in=%d, %d,dst_w/h=%d, %d, h/v phase_step:0x%x, 0x%x\n",
			__func__,
			vpp_pre_hsc_en,
			vpp_pre_vsc_en,
			hsize_in, vsize_in,
			dst_w, dst_h,
			vpp_hf_start_phase_step,
			vpp_vsc_start_phase_step);

	if (sc_top_enable) {
		u32 sc_misc_val;

		sc_misc_val = VPP_SC_TOP_EN | VPP_SC_V1OUT_EN;
		/* enable seprate luma chroma coef */
		if (cur_dev->scaler_sep_coef_en)
			sc_misc_val |= VPP_HF_SEP_COEF_4SRNET_EN;
		if (setting->sc_h_enable) {
			sc_misc_val |=
				((vpp_pre_hsc_en & 1)
				<< VPP_SC_PREHORZ_EN_BIT);
			sc_misc_val |=
				(4 << VPP_SC_HBANK_LENGTH_BIT);
			if (post_en_h)
				sc_misc_val |= VPP_SC_HORZ_EN;
		}

		if (setting->sc_v_enable) {
			sc_misc_val |= ((vpp_pre_vsc_en & 1)
				<< VPP_SC_PREVERT_EN_BIT);
			sc_misc_val |= ((vpp_pre_vsc_en & 1)
				<< VPP_LINE_BUFFER_EN_BIT);
			sc_misc_val |= (4 << VPP_SC_VBANK_LENGTH_BIT);
			if (post_en_v)
				sc_misc_val |= VPP_SC_VERT_EN;
		}

		if (setting->last_line_fix)
			sc_misc_val |= VPP_PPS_LAST_LINE_FIX;

		rdma_wr(vd_pps_reg->vd_sc_misc,
			sc_misc_val);
		vpu_module_clk_enable(vpp_index, VD1_SCALER, 0);
	} else {
		setting->sc_v_enable = false;
		setting->sc_h_enable = false;
		rdma_wr_bits(vd_pps_reg->vd_sc_misc,
			0, VPP_SC_TOP_EN_BIT,
			VPP_SC_TOP_EN_WID);
		vpu_module_clk_disable(vpp_index, VD1_SCALER, 0);
	}

	/* horizontal filter settings */
	if (setting->sc_h_enable) {
		rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
			0x77, 12, 9);
		rdma_wr(vd_pps_reg->vd_scale_coef_idx,
			VPP_COEF_HORZ);
		for (i = 0; i < 33; i++)
			rdma_wr(vd_pps_reg->vd_scale_coef, vpp_horz_coeff);

		//pre scaler setting
		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl1,
			VPP_hf_ini_phase_,
			VPP_HSC_TOP_INI_PHASE_BIT,
			VPP_HSC_TOP_INI_PHASE_WID);
		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl,
			hsc_init_rev_num0,
			VPP_HSC_INIRCV_NUM_BIT,
			VPP_HSC_INIRCV_NUM_WID);
		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl,
			hsc_rpt_p0_num0,
			VPP_HSC_INIRPT_NUM_BIT_8TAP,
			VPP_HSC_INIRPT_NUM_WID_8TAP);
		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl1,
			hsc_init_rev_num0,
			VPP_HSC_INIRCV_NUM_BIT,
			VPP_HSC_INIRCV_NUM_WID);
		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl1,
			hsc_rpt_p0_num0,
			VPP_HSC_INIRPT_NUM_BIT_8TAP,
			VPP_HSC_INIRPT_NUM_WID_8TAP);
		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl1,
			reg_prehsc_mode,
			24, 4);

		//get_pre_hscaler_para(0, &ds_ratio, &flt_num);
		//get_pre_hscaler_coef(0, pre_hscaler_table);
		rdma_wr_bits(vd_pps_reg->vd_prehsc_coef,
			pre_hscaler_table[0],
			VPP_PREHSC_8TAP_COEF0_BIT,
			VPP_PREHSC_8TAP_COEF0_WID);
		rdma_wr_bits(vd_pps_reg->vd_prehsc_coef,
			pre_hscaler_table[1],
			VPP_PREHSC_8TAP_COEF1_BIT,
			VPP_PREHSC_8TAP_COEF1_WID);
		rdma_wr_bits(vd_pps_reg->vd_prehsc_coef1,
			pre_hscaler_table[2],
			VPP_PREHSC_8TAP_COEF2_BIT,
			VPP_PREHSC_8TAP_COEF2_WID);
		rdma_wr_bits(vd_pps_reg->vd_prehsc_coef1,
			pre_hscaler_table[3],
			VPP_PREHSC_8TAP_COEF3_BIT,
			VPP_PREHSC_8TAP_COEF3_WID);
		rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
			flt_num,
			VPP_PREHSC_FLT_NUM_BIT_T7,
			VPP_PREHSC_FLT_NUM_WID_T7);
		rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
			ds_ratio,
			VPP_PREHSC_DS_RATIO_BIT_T7,
			VPP_PREHSC_DS_RATIO_WID_T7);

		//get_pre_vscaler_para(0, &ds_ratio, &flt_num);
		//get_pre_vscaler_coef(0, pre_vscaler_table);
		rdma_wr_bits(vd_pps_reg->vd_prevsc_coef,
			pre_vscaler_table[0],
			VPP_PREVSC_COEF0_BIT_T7,
			VPP_PREVSC_COEF0_WID_T7);
		rdma_wr_bits(vd_pps_reg->vd_prevsc_coef,
			pre_vscaler_table[1],
			VPP_PREVSC_COEF1_BIT_T7,
			VPP_PREVSC_COEF1_WID_T7);

		rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
			flt_num,
			VPP_PREVSC_FLT_NUM_BIT_T7,
			VPP_PREVSC_FLT_NUM_WID_T7);
		rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
			ds_ratio,
			VPP_PREVSC_DS_RATIO_BIT_T7,
			VPP_PREVSC_DS_RATIO_WID_T7);

		rdma_wr_bits(vd_pps_reg->vd_hsc_phase_ctrl,
			VPP_hf_ini_phase_,
			VPP_HSC_TOP_INI_PHASE_BIT,
			VPP_HSC_TOP_INI_PHASE_WID);
		rdma_wr(vd_pps_reg->vd_hsc_region12_startp,
			(0 << VPP_REGION1_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION2_BIT));
		rdma_wr(vd_pps_reg->vd_hsc_region34_startp,
			((r2 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r3 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));
		rdma_wr(vd_pps_reg->vd_hsc_region4_endp, r3);
		rdma_wr(vd_pps_reg->vd_hsc_start_phase_step,
			vpp_hf_start_phase_step);
		rdma_wr(vd_pps_reg->vd_hsc_region1_phase_slope, 0);
		rdma_wr(vd_pps_reg->vd_hsc_region3_phase_slope, 0);
	}

	/* vertical filter settings */
	if (setting->sc_v_enable) {
		rdma_wr_bits(vd_pps_reg->vd_vsc_phase_ctrl,
			vsc_double_line_mode,
			VPP_PHASECTL_DOUBLELINE_BIT,
			VPP_PHASECTL_DOUBLELINE_WID);
		rdma_wr_bits(vd_pps_reg->vd_vsc_phase_ctrl,
			vpp_vf_rpt_num,
			VPP_PHASECTL_INIRPTNUMT_BIT,
			VPP_PHASECTL_INIRPTNUM_WID);
		rdma_wr_bits(vd_pps_reg->vd_vsc_phase_ctrl,
			vpp_vf_rcv_num,
			VPP_PHASECTL_INIRCVNUMT_BIT,
			VPP_PHASECTL_INIRCVNUM_WID);

		rdma_wr(vd_pps_reg->vd_vsc_init_phase,
			VPP_vf_init_phase | (VPP_vf_init_phase << 16));

		rdma_wr(vd_pps_reg->vd_scale_coef_idx,
			VPP_COEF_VERT);
		for (i = 0; i < 33; i++)
			rdma_wr(vd_pps_reg->vd_scale_coef,
					vpp_vert_coeff);

		r1 = dst_h - 1;
		rdma_wr(vd_pps_reg->vd_vsc_region12_startp, 0);
		rdma_wr(vd_pps_reg->vd_vsc_region34_startp,
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));
		rdma_wr(vd_pps_reg->vd_vsc_region4_endp, r1);
		rdma_wr(vd_pps_reg->vd_vsc_start_phase_step,
			vpp_vsc_start_phase_step);
	}

	/*vpp input size setting*/
	rdma_wr(VD1_HDR_IN_SIZE + misc_off,
		(vsize_in << 16) | hsize_in);

	if (cur_dev->display_module == T6W_DISPLAY_MODULE &&
		!hdr_size_dpss_mode) {
		u32 hdr2_size_offset = 0;

		if (video_is_after_meson_t6x_cpu())
			hdr2_size_offset = 1;
		rdma_wr(VPU_HDR2_SIZE_IN + hdr2_size_offset,
			(vsize_in << 16) | hsize_in);
		if (debug_flag & DEBUG_FLAG_BASIC_INFO)
			pr_info("%s VPU_HDR2_SIZE_IN updated\n", __func__);
	}
}

/* mosaic_slice_num:
 * if mosaic mode is enabled, set the corresponding slice number; otherwise, set it to 0.
 */
static void vd1_scaler_setting(struct video_layer_s *layer, struct scaler_setting_s *setting,
			       u32 mosaic_slice_num)
{
	u32 misc_off, i;
	u32 r1, r2, r3;
	struct vpp_frame_par_s *frame_par;
	struct vppfilter_mode_s *vpp_filter;
	struct vppfilter_mode_s *aisr_vpp_filter = NULL;
	u32 hsc_init_rev_num0 = 4, reg_prehsc_mode = 0;
	struct hw_pps_reg_s *vd_pps_reg;
	u32 bit9_mode = 0, s11_mode = 0;
	u8 vpp_index;
	const u32 *vpp_vert_coeff;
	const u32 *vpp_horz_coeff;

	if (!setting || !setting->frame_par)
		return;

	vd_pps_reg = &layer->pps_reg;
	frame_par = setting->frame_par;
	misc_off = setting->misc_reg_offt;
	vpp_index = layer->vpp_index;
	/* vpp super scaler */
	vpu_module_clk_enable(vd_layer[0].vpp_index, SR0, 0);
	vpu_module_clk_enable(vd_layer[0].vpp_index, SR1, 0);
	vpp_set_super_scaler_regs
		(layer,
		frame_par->supscl_path,
		frame_par->supsc0_enable,
		frame_par->spsc0_w_in,
		frame_par->spsc0_h_in,
		frame_par->supsc0_hori_ratio,
		frame_par->supsc0_vert_ratio,
		frame_par->supsc1_enable,
		frame_par->spsc1_w_in,
		frame_par->spsc1_h_in,
		frame_par->supsc1_hori_ratio,
		frame_par->supsc1_vert_ratio,
		setting->vinfo_width,
		setting->vinfo_height);

	if (is_amdv_on() &&
	    is_amdv_stb_mode() &&
	    !frame_par->supsc0_enable &&
	    !frame_par->supsc1_enable) {
		cur_dev->rdma_func[vpp_index].rdma_wr(VPP_SRSHARP0_CTRL, 0);
		cur_dev->rdma_func[vpp_index].rdma_wr(VPP_SRSHARP1_CTRL, 0);
	}

	vpp_filter = &frame_par->vpp_filter;
	aisr_vpp_filter = &cur_dev->aisr_frame_parms.vpp_filter;
	if (setting->sc_top_enable) {
		u32 sc_misc_val;

		sc_misc_val = VPP_SC_TOP_EN | VPP_SC_V1OUT_EN;
		/* enable seprate luma chroma coef */
		if (cur_dev->scaler_sep_coef_en)
			sc_misc_val |= VPP_HF_SEP_COEF_4SRNET_EN;
		if (setting->sc_h_enable) {
			if (has_pre_hscaler_ntap(0)) {
				/* for sc2/t5 support hscaler 8 tap */
				if (pre_scaler[0].pre_hscaler_ntap_enable) {
					sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT)
					| VPP_SC_HORZ_EN);
				} else {
					sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT_OLD)
					| VPP_SC_HORZ_EN);
				}
			} else {
				sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT)
					| VPP_SC_HORZ_EN);
			}
			if (hscaler_8tap_enable[0]) {
				sc_misc_val |=
				((vpp_filter->vpp_horz_coeff[0] & 0xf)
					<< VPP_SC_HBANK_LENGTH_BIT);

			} else {
				sc_misc_val |=
					((vpp_filter->vpp_horz_coeff[0] & 7)
					<< VPP_SC_HBANK_LENGTH_BIT);
			}
		}

		if (setting->sc_v_enable) {
			sc_misc_val |= (((vpp_filter->vpp_pre_vsc_en & 1)
				<< VPP_SC_PREVERT_EN_BIT)
				| VPP_SC_VERT_EN);
			sc_misc_val |= ((vpp_filter->vpp_pre_vsc_en & 1)
				<< VPP_LINE_BUFFER_EN_BIT);
			sc_misc_val |= ((vpp_filter->vpp_vert_coeff[0] & 7)
				<< VPP_SC_VBANK_LENGTH_BIT);
		}

		if (setting->last_line_fix)
			sc_misc_val |= VPP_PPS_LAST_LINE_FIX;

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_sc_misc,
			sc_misc_val);

		/* enable latch for c5 */
		if (cur_dev->display_module == C3_DISPLAY_MODULE &&
			video_is_after_meson_c5_cpu())
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_sc_misc, 1, 27, 1);
		vpu_module_clk_enable(vpp_index, VD1_SCALER, 0);
	} else {
		setting->sc_v_enable = false;
		setting->sc_h_enable = false;
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_sc_misc,
			0, VPP_SC_TOP_EN_BIT,
			VPP_SC_TOP_EN_WID);
		vpu_module_clk_disable(vpp_index, VD1_SCALER, 0);
	}

	/* horizontal filter settings */
	if (setting->sc_h_enable) {
		bit9_mode = vpp_filter->vpp_horz_coeff[1] & 0x8000;
		s11_mode = vpp_filter->vpp_horz_coeff[1] & 0x4000;
		if (s11_mode && (cur_dev->display_module == T7_DISPLAY_MODULE ||
		    cur_dev->display_module == T6W_DISPLAY_MODULE))
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x199, 12, 9);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x77, 12, 9);
		if (layer->aisr_mif_setting.aisr_enable &&
		   cur_dev->pps_auto_calc)
			vpp_horz_coeff = aisr_vpp_filter->vpp_horz_coeff;
		else
			vpp_horz_coeff = vpp_filter->vpp_horz_coeff;
		if (hscaler_8tap_enable[0]) {
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ | VPP_COEF_9BIT);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
				cur_dev->rdma_func[vpp_index].rdma_wr(vd_pps_reg->vd_scale_coef_idx,
						  VPP_COEF_HORZ |
						  VPP_COEF_VERT_CHROMA |
						  VPP_COEF_9BIT);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM * 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM * 3]);
				}
				if (cur_dev->scaler_sep_coef_en) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef_idx,
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2]);
					}
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
					}
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef_idx,
						VPP_SEP_COEF_HORZ_CHROMA_PARTB |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2 +
						VPP_FILER_COEFS_NUM * 2]);
					}
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2 +
						VPP_FILER_COEFS_NUM * 3]);
					}
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr(vd_pps_reg->vd_scale_coef_idx,
						  VPP_COEF_HORZ);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2]);
				}
				cur_dev->rdma_func[vpp_index].rdma_wr(vd_pps_reg->vd_scale_coef_idx,
						  VPP_COEF_HORZ |
						  VPP_COEF_VERT_CHROMA);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
				if (cur_dev->scaler_sep_coef_en) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef_idx,
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF);
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2]);
					}
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef_idx,
						VPP_SEP_COEF_HORZ_CHROMA_PARTB |
						VPP_SEP_COEF);
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
					}
				}
			}
		} else {
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ | VPP_COEF_9BIT);
				for (i = 0; i <
					(vpp_filter->vpp_horz_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
				if (cur_dev->scaler_sep_coef_en) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef_idx,
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					for (i = 0; i <
						(vpp_filter->vpp_horz_coeff[1]
						& 0xff); i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2]);
					}
					for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
					}
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ);
				for (i = 0; i < (vpp_filter->vpp_horz_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_horz_coeff[i + 2]);
				}
				if (cur_dev->scaler_sep_coef_en) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef_idx,
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF);
					for (i = 0; i < (vpp_filter->vpp_horz_coeff[1]
						& 0xff); i++) {
						cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_horz_coeff[i + 2]);
					}
				}
			}
		}
		r1 = frame_par->VPP_hsc_linear_startp
			- frame_par->VPP_hsc_startp;
		r2 = frame_par->VPP_hsc_linear_endp
			- frame_par->VPP_hsc_startp;
		r3 = frame_par->VPP_hsc_endp
			- frame_par->VPP_hsc_startp;

		if (frame_par->supscl_path ==
		     CORE0_PPS_CORE1 ||
		    frame_par->supscl_path ==
		     CORE1_AFTER_PPS ||
		    frame_par->supscl_path ==
		     PPS_CORE0_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_CORE0_POSTBLEND_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_POSTBLEND_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_CORE1_CM)
			r3 >>= frame_par->supsc1_hori_ratio;
		if (frame_par->supscl_path ==
		     CORE0_AFTER_PPS ||
		    frame_par->supscl_path ==
		     PPS_CORE0_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_CORE0_POSTBLEND_CORE1)
			r3 >>= frame_par->supsc0_hori_ratio;

		if (has_pre_hscaler_ntap(0)) {
			int ds_ratio = 1;
			int flt_num = 4;
			int pre_hscaler_table[4] = {
				0x0, 0x0, 0xf8, 0x48};
			get_pre_hscaler_para(0, &ds_ratio, &flt_num);
			if (hscaler_8tap_enable[0])
				hsc_init_rev_num0 = 8;
			else
				hsc_init_rev_num0 = 4;
			//recovery default value 0, vd1_pre_scaler_setting will modify it
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				reg_prehsc_mode,
				24, 4);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				frame_par->VPP_hf_ini_phase_,
				VPP_HSC_TOP_INI_PHASE_BIT,
				VPP_HSC_TOP_INI_PHASE_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl,
				hsc_init_rev_num0,
				VPP_HSC_INIRCV_NUM_BIT,
				VPP_HSC_INIRCV_NUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl,
				frame_par->hsc_rpt_p0_num0,
				VPP_HSC_INIRPT_NUM_BIT_8TAP,
				VPP_HSC_INIRPT_NUM_WID_8TAP);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				hsc_init_rev_num0,
				VPP_HSC_INIRCV_NUM_BIT,
				VPP_HSC_INIRCV_NUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				frame_par->hsc_rpt_p0_num0,
				VPP_HSC_INIRPT_NUM_BIT_8TAP,
				VPP_HSC_INIRPT_NUM_WID_8TAP);
			if (has_pre_hscaler_8tap(0)) {
				/* 8 tap */
				get_pre_hscaler_coef(0, pre_hscaler_table);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[0],
					VPP_PREHSC_8TAP_COEF0_BIT,
					VPP_PREHSC_8TAP_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[1],
					VPP_PREHSC_8TAP_COEF1_BIT,
					VPP_PREHSC_8TAP_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef1,
					pre_hscaler_table[2],
					VPP_PREHSC_8TAP_COEF2_BIT,
					VPP_PREHSC_8TAP_COEF2_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef1,
					pre_hscaler_table[3],
					VPP_PREHSC_8TAP_COEF3_BIT,
					VPP_PREHSC_8TAP_COEF3_WID);
			} else {
				/* 2,4 tap */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[0],
					VPP_PREHSC_COEF0_BIT,
					VPP_PREHSC_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[1],
					VPP_PREHSC_COEF1_BIT,
					VPP_PREHSC_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[2],
					VPP_PREHSC_COEF2_BIT,
					VPP_PREHSC_COEF2_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[3],
					VPP_PREHSC_COEF3_BIT,
					VPP_PREHSC_COEF3_WID);
			}
			if (has_pre_vscaler_ntap(0)) {
				/* T5, T7 */
				if (has_pre_hscaler_8tap(0)) {
					/* T7 */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						flt_num,
						VPP_PREHSC_FLT_NUM_BIT_T7,
						VPP_PREHSC_FLT_NUM_WID_T7);
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						ds_ratio,
						VPP_PREHSC_DS_RATIO_BIT_T7,
						VPP_PREHSC_DS_RATIO_WID_T7);
				} else {
					/* T5 */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						flt_num,
						VPP_PREHSC_FLT_NUM_BIT_T5,
						VPP_PREHSC_FLT_NUM_WID_T5);
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						ds_ratio,
						VPP_PREHSC_DS_RATIO_BIT_T5,
						VPP_PREHSC_DS_RATIO_WID_T5);
				}
			} else {
				/* SC2 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREHSC_FLT_NUM_BIT,
					VPP_PREHSC_FLT_NUM_WID);
			}
		}
		if (has_pre_vscaler_ntap(0)) {
			int ds_ratio = 1;
			int flt_num = 4;
			int pre_vscaler_table[2];

			get_pre_vscaler_para(0, &ds_ratio, &flt_num);
			get_pre_vscaler_coef(0, pre_vscaler_table);
			if (has_pre_hscaler_8tap(0)) {
				//int pre_vscaler_table[2] = {0xc0, 0x40};

				if (!pre_scaler[0].pre_vscaler_ntap_enable) {
					pre_vscaler_table[0] = 0x100;
					pre_vscaler_table[1] = 0x0;
					flt_num = 2;
				}
				/* T7 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[0],
					VPP_PREVSC_COEF0_BIT_T7,
					VPP_PREVSC_COEF0_WID_T7);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[1],
					VPP_PREVSC_COEF1_BIT_T7,
					VPP_PREVSC_COEF1_WID_T7);

				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREVSC_FLT_NUM_BIT_T7,
					VPP_PREVSC_FLT_NUM_WID_T7);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					ds_ratio,
					VPP_PREVSC_DS_RATIO_BIT_T7,
					VPP_PREVSC_DS_RATIO_WID_T7);
			} else {
				//int pre_vscaler_table[2] = {0xf8, 0x48};

				if (!pre_scaler[0].pre_vscaler_ntap_enable) {
					pre_vscaler_table[0] = 0;
					pre_vscaler_table[1] = 0x40;
					flt_num = 2;
				}
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[0],
					VPP_PREVSC_COEF0_BIT,
					VPP_PREVSC_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[1],
					VPP_PREVSC_COEF1_BIT,
					VPP_PREVSC_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREVSC_FLT_NUM_BIT_T5,
					VPP_PREVSC_FLT_NUM_WID_T5);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					ds_ratio,
					VPP_PREVSC_DS_RATIO_BIT_T5,
					VPP_PREVSC_DS_RATIO_WID_T5);
			}
		}

		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_hsc_phase_ctrl,
			frame_par->VPP_hf_ini_phase_,
			VPP_HSC_TOP_INI_PHASE_BIT,
			VPP_HSC_TOP_INI_PHASE_WID);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region12_startp,
			(0 << VPP_REGION1_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION2_BIT));
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region34_startp,
			((r2 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r3 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region4_endp, r3);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_start_phase_step,
			vpp_filter->vpp_hf_start_phase_step);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region1_phase_slope,
			vpp_filter->vpp_hf_start_phase_slope);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region3_phase_slope,
			vpp_filter->vpp_hf_end_phase_slope);
	}

	/* vertical filter settings */
	if (setting->sc_v_enable) {
		if (cur_dev->pps_auto_calc) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				4,
				VPP_PHASECTL_INIRCVNUMT_BIT,
				VPP_PHASECTL_INIRCVNUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				frame_par->vsc_top_rpt_l0_num,
				VPP_PHASECTL_INIRPTNUMT_BIT,
				VPP_PHASECTL_INIRPTNUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_vsc_init_phase,
				frame_par->VPP_vf_init_phase |
				(frame_par->VPP_vf_init_phase << 16));
		}
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_vsc_phase_ctrl,
			(vpp_filter->vpp_vert_coeff[0] == 2) ? 1 : 0,
			VPP_PHASECTL_DOUBLELINE_BIT,
			VPP_PHASECTL_DOUBLELINE_WID);
		if (frame_par->vpp_vf_rpt_num_load)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				frame_par->vpp_vf_rpt_num,
				VPP_PHASECTL_INIRPTNUMT_BIT,
				VPP_PHASECTL_INIRPTNUM_WID);
		if (frame_par->vpp_vf_init_phase_load)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_vsc_init_phase,
				frame_par->VPP_vf_init_phase |
				(frame_par->VPP_vf_init_phase << 16));
		bit9_mode = vpp_filter->vpp_vert_coeff[1] & 0x8000;
		s11_mode = vpp_filter->vpp_vert_coeff[1] & 0x4000;
		if (s11_mode && (cur_dev->display_module == T7_DISPLAY_MODULE ||
		    cur_dev->display_module == T6W_DISPLAY_MODULE))
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x199, 12, 9);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x77, 12, 9);
		if (layer->aisr_mif_setting.aisr_enable &&
		   cur_dev->pps_auto_calc)
			vpp_vert_coeff = aisr_vpp_filter->vpp_vert_coeff;
		else
			vpp_vert_coeff = vpp_filter->vpp_vert_coeff;
		if (bit9_mode || s11_mode) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_scale_coef_idx,
				VPP_COEF_VERT |
				VPP_COEF_9BIT);
			for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
				& 0xff); i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_vert_coeff[i + 2]);
			}
			for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_vert_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
			}
			if (cur_dev->scaler_sep_coef_en) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_SEP_COEF_VERT_CHROMA |
					VPP_SEP_COEF |
					VPP_COEF_9BIT);
				for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_vert_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_vert_coeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
				}
			}
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_scale_coef_idx,
				VPP_COEF_VERT);
			for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
				& 0xff); i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_vert_coeff[i + 2]);
			}
			if (cur_dev->scaler_sep_coef_en) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_SEP_COEF_VERT_CHROMA |
					VPP_SEP_COEF);
				for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						vpp_filter->vpp_vert_coeff[i + 2]);
				}
			}
		}
		/* vertical chroma filter settings */
		if (vpp_filter->vpp_vert_chroma_filter_en) {
			const u32 *pcoeff = vpp_filter->vpp_vert_chroma_coeff;

			bit9_mode = pcoeff[1] & 0x8000;
			s11_mode = pcoeff[1] & 0x4000;
			if (s11_mode && (cur_dev->display_module == T7_DISPLAY_MODULE ||
			    cur_dev->display_module == T6W_DISPLAY_MODULE))
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_pre_scale_ctrl,
				0x199, 12, 9);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_pre_scale_ctrl,
				0x77, 12, 9);
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_VERT_CHROMA | VPP_COEF_SEP_EN);
				for (i = 0; i < pcoeff[1]; i++)
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						pcoeff[i + 2]);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						pcoeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_VERT_CHROMA | VPP_COEF_SEP_EN);
				for (i = 0; i < pcoeff[1]; i++)
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						pcoeff[i + 2]);
			}
		}

		r1 = frame_par->VPP_vsc_endp
			- frame_par->VPP_vsc_startp;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_region12_startp, 0);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_region34_startp,
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));

		if (frame_par->supscl_path ==
		     CORE0_PPS_CORE1 ||
		    frame_par->supscl_path ==
		     CORE1_AFTER_PPS ||
		    frame_par->supscl_path ==
		     PPS_CORE0_POSTBLEND_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_POSTBLEND_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_CORE1_CM)
			r1 >>= frame_par->supsc1_vert_ratio;
		if (frame_par->supscl_path ==
		     CORE0_AFTER_PPS ||
		    frame_par->supscl_path ==
		     PPS_CORE0_CORE1 ||
		    frame_par->supscl_path ==
		     PPS_CORE0_POSTBLEND_CORE1 ||
		     frame_par->supscl_path ==
		     PPS_POSTBLEND_CORE1 ||
		     frame_par->supscl_path ==
		     PPS_CORE1_CM)
			r1 >>= frame_par->supsc0_vert_ratio;

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_region4_endp, r1);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_start_phase_step,
			vpp_filter->vpp_vsc_start_phase_step);
	}

	/*vpp input size setting*/
	if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		/* a4 vd1 pps input scaler */
		cur_dev->rdma_func[vpp_index].rdma_wr
			(A4_VPU_VOUT_VDSC_SIZE,
			frame_par->VPP_line_in_length_ << 16 |
			frame_par->VPP_pic_in_height_);
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_IN_H_V_SIZE + misc_off,
			((frame_par->video_input_w & 0x1fff) << 16)
			| (frame_par->video_input_h & 0x1fff));

		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_PIC_IN_HEIGHT + misc_off,
			frame_par->VPP_pic_in_height_);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_LINE_IN_LENGTH + misc_off,
			frame_par->VPP_line_in_length_);
	}
	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
	    cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 hdr_in_size = VD1_HDR_IN_SIZE;
		u32 hdr2_size_offset = 0;

		if (video_is_after_meson_t6x_cpu())
			hdr2_size_offset = 1;

		if (mosaic_slice_num == 0) {
			cur_dev->rdma_func[vpp_index].rdma_wr
			(VPU_HDR2_SIZE_IN + hdr2_size_offset,
			(frame_par->VPP_pic_in_height_ << 16)
			| frame_par->VPP_line_in_length_);
		} else if (mosaic_slice_num == 1) {
			hdr_in_size = VD1_1_HDR_IN_SIZE;
			cur_dev->rdma_func[vpp_index].rdma_wr
			(VPU_HDR2_FRM2_SIZE,
			(frame_par->VPP_pic_in_height_ << 16)
			| frame_par->VPP_line_in_length_);
		} else if (mosaic_slice_num == 2) {
			hdr_in_size = VD2_HDR_IN_SIZE;
		} else if (mosaic_slice_num == 3) {
			hdr_in_size = VD2_1_HDR_IN_SIZE;
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(hdr_in_size + misc_off,
			(frame_par->VPP_pic_in_height_ << 16)
			| frame_par->VPP_line_in_length_);
	}
	/* FIXME: if enable it */
#ifdef CHECK_LATER
	if (layer->enabled == 1) {
		struct vppfilter_mode_s *vpp_filter =
		    &cur_frame_par[0]->vpp_filter;
		u32 h_phase_step, v_phase_step;

		h_phase_step = READ_VCBUS_REG
			(vd_pps_reg->vd_hsc_start_phase_step);
		v_phase_step = READ_VCBUS_REG
			(vd_pps_reg->vd_vsc_start_phase_step);
		if (vpp_filter->vpp_hf_start_phase_step != h_phase_step ||
		    vpp_filter->vpp_vsc_start_phase_step != v_phase_step)
			layer->property_changed = true;
	}
#endif
}

static void vdx_scaler_setting(struct video_layer_s *layer, struct scaler_setting_s *setting,
			       u32 mosaic_slice_num)
{
	u32 misc_off, i;
	u32 r1, r2, r3;
	struct vpp_frame_par_s *frame_par;
	struct vppfilter_mode_s *vpp_filter;
	u32 hsc_rpt_p0_num0 = 1;
	u32 hsc_init_rev_num0 = 4;
	struct hw_pps_reg_s *vd_pps_reg;
	u32 bit9_mode = 0, s11_mode = 0;
	u8 vpp_index, layer_id;

	if (!setting || !setting->frame_par)
		return;

	layer_id = layer->layer_id;
	frame_par = setting->frame_par;
	misc_off = setting->misc_reg_offt;
	vpp_filter = &frame_par->vpp_filter;
	vd_pps_reg = &layer->pps_reg;
	vpp_index = layer->vpp_index;

	if (setting->sc_top_enable) {
		u32 sc_misc_val;

		sc_misc_val = VPP_SC_TOP_EN | VPP_SC_V1OUT_EN;
		if (setting->sc_h_enable) {
			if (has_pre_hscaler_ntap(layer_id)) {
				if (pre_scaler[layer_id].pre_hscaler_ntap_enable) {
					sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT)
					| VPP_SC_HORZ_EN);
				} else {
					sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT_OLD)
					| VPP_SC_HORZ_EN);
				}
			} else {
				sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT)
					| VPP_SC_HORZ_EN);
			}
			if (hscaler_8tap_enable[layer_id])
				sc_misc_val |=
					((vpp_filter->vpp_horz_coeff[0] & 0xf)
					<< VPP_SC_HBANK_LENGTH_BIT);
			else
				sc_misc_val |=
					((vpp_filter->vpp_horz_coeff[0] & 7)
					<< VPP_SC_HBANK_LENGTH_BIT);
		}

		if (setting->sc_v_enable) {
			sc_misc_val |= (((vpp_filter->vpp_pre_vsc_en & 1)
				<< VPP_SC_PREVERT_EN_BIT)
				| VPP_SC_VERT_EN);
			sc_misc_val |= ((vpp_filter->vpp_pre_vsc_en & 1)
				<< VPP_LINE_BUFFER_EN_BIT);
			sc_misc_val |= ((vpp_filter->vpp_vert_coeff[0] & 7)
				<< VPP_SC_VBANK_LENGTH_BIT);
		}

		if (setting->last_line_fix)
			sc_misc_val |= VPP_PPS_LAST_LINE_FIX;

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_sc_misc,
			sc_misc_val);
		if (layer_id == 1)
			vpu_module_clk_enable(vpp_index, VD2_SCALER, 0);
	} else {
		setting->sc_v_enable = false;
		setting->sc_h_enable = false;
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_sc_misc,
			0, VPP_SC_TOP_EN_BIT,
			VPP_SC_TOP_EN_WID);
		if (layer_id == 1)
			vpu_module_clk_disable(vpp_index, VD2_SCALER, 0);
	}

	/* horizontal filter settings */
	if (setting->sc_h_enable) {
		bit9_mode = vpp_filter->vpp_horz_coeff[1] & 0x8000;
		s11_mode = vpp_filter->vpp_horz_coeff[1] & 0x4000;
		if (s11_mode && (cur_dev->display_module == T7_DISPLAY_MODULE ||
			cur_dev->display_module == T6W_DISPLAY_MODULE))
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x199, 12, 9);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x77, 12, 9);
		if (hscaler_8tap_enable[layer_id]) {
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ | VPP_COEF_9BIT);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
				cur_dev->rdma_func[vpp_index].rdma_wr(vd_pps_reg->vd_scale_coef_idx,
						  VPP_COEF_HORZ |
						  VPP_COEF_VERT_CHROMA |
						  VPP_COEF_9BIT);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM * 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM * 3]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr(vd_pps_reg->vd_scale_coef_idx,
						  VPP_COEF_HORZ);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
				cur_dev->rdma_func[vpp_index].rdma_wr(vd_pps_reg->vd_scale_coef_idx,
						  VPP_COEF_HORZ |
						  VPP_COEF_VERT_CHROMA);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
			}
		} else {
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ | VPP_COEF_9BIT);
				for (i = 0; i < (vpp_filter->vpp_horz_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ);
				for (i = 0; i < (vpp_filter->vpp_horz_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
			}
		}
		r1 = frame_par->VPP_hsc_linear_startp
			- frame_par->VPP_hsc_startp;
		r2 = frame_par->VPP_hsc_linear_endp
			- frame_par->VPP_hsc_startp;
		r3 = frame_par->VPP_hsc_endp
			- frame_par->VPP_hsc_startp;

		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_hsc_phase_ctrl,
			frame_par->VPP_hf_ini_phase_,
			VPP_HSC_TOP_INI_PHASE_BIT,
			VPP_HSC_TOP_INI_PHASE_WID);
		if (has_pre_hscaler_ntap(layer_id)) {
			int ds_ratio = 1;
			int flt_num = 4;
			int pre_hscaler_table[4] = {
				0x0, 0x0, 0xf8, 0x48};

			get_pre_hscaler_para(layer_id, &ds_ratio, &flt_num);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				frame_par->VPP_hf_ini_phase_,
				VPP_HSC_TOP_INI_PHASE_BIT,
				VPP_HSC_TOP_INI_PHASE_WID);
			if (hscaler_8tap_enable[layer_id]) {
				hsc_rpt_p0_num0 = 3;
				hsc_init_rev_num0 = 8;
			} else {
				hsc_init_rev_num0 = 4;
				hsc_rpt_p0_num0 = frame_par->vpp_hf_rpt_num;
				//hsc_rpt_p0_num0 = 1;
			}
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl,
				hsc_init_rev_num0,
				VPP_HSC_INIRCV_NUM_BIT,
				VPP_HSC_INIRCV_NUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl,
				hsc_rpt_p0_num0,
				VPP_HSC_INIRPT_NUM_BIT_8TAP,
				VPP_HSC_INIRPT_NUM_WID_8TAP);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				hsc_init_rev_num0,
				VPP_HSC_INIRCV_NUM_BIT,
				VPP_HSC_INIRCV_NUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_hsc_phase_ctrl1,
				hsc_rpt_p0_num0,
				VPP_HSC_INIRPT_NUM_BIT_8TAP,
				VPP_HSC_INIRPT_NUM_WID_8TAP);
			if (has_pre_hscaler_8tap(layer_id)) {
				/* 8 tap */
				get_pre_hscaler_coef(layer_id, pre_hscaler_table);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[0],
					VPP_PREHSC_8TAP_COEF0_BIT,
					VPP_PREHSC_8TAP_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[1],
					VPP_PREHSC_8TAP_COEF1_BIT,
					VPP_PREHSC_8TAP_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef1,
					pre_hscaler_table[2],
					VPP_PREHSC_8TAP_COEF2_BIT,
					VPP_PREHSC_8TAP_COEF2_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef1,
					pre_hscaler_table[3],
					VPP_PREHSC_8TAP_COEF3_BIT,
					VPP_PREHSC_8TAP_COEF3_WID);
			} else {
				/* 2,4 tap */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[0],
					VPP_PREHSC_COEF0_BIT,
					VPP_PREHSC_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[1],
					VPP_PREHSC_COEF1_BIT,
					VPP_PREHSC_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[2],
					VPP_PREHSC_COEF2_BIT,
					VPP_PREHSC_COEF2_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[3],
					VPP_PREHSC_COEF3_BIT,
					VPP_PREHSC_COEF3_WID);
			}
			if (has_pre_vscaler_ntap(layer_id)) {
				/* T5, T7 */
				if (has_pre_hscaler_8tap(layer_id)) {
					/* T7 */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						flt_num,
						VPP_PREHSC_FLT_NUM_BIT_T7,
						VPP_PREHSC_FLT_NUM_WID_T7);
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						ds_ratio,
						VPP_PREHSC_DS_RATIO_BIT_T7,
						VPP_PREHSC_DS_RATIO_WID_T7);
				} else {
					/* T5 */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						flt_num,
						VPP_PREHSC_FLT_NUM_BIT_T5,
						VPP_PREHSC_FLT_NUM_WID_T5);
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(vd_pps_reg->vd_pre_scale_ctrl,
						ds_ratio,
						VPP_PREHSC_DS_RATIO_BIT_T5,
						VPP_PREHSC_DS_RATIO_WID_T5);
				}
			} else {
				/* SC2 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREHSC_FLT_NUM_BIT,
					VPP_PREHSC_FLT_NUM_WID);
			}
		}
		if (has_pre_vscaler_ntap(layer_id)) {
			int ds_ratio = 1;
			int flt_num = 4;

			if (has_pre_hscaler_8tap(layer_id)) {
				int pre_vscaler_table[2] = {0xc0, 0x40};

				if (!pre_scaler[layer_id].pre_vscaler_ntap_enable) {
					pre_vscaler_table[0] = 0x100;
					pre_vscaler_table[1] = 0x0;
					flt_num = 2;
				}
				/* T7 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[0],
					VPP_PREVSC_COEF0_BIT_T7,
					VPP_PREVSC_COEF0_WID_T7);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[1],
					VPP_PREVSC_COEF1_BIT_T7,
					VPP_PREVSC_COEF1_WID_T7);

				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREVSC_FLT_NUM_BIT_T7,
					VPP_PREVSC_FLT_NUM_WID_T7);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					ds_ratio,
					VPP_PREVSC_DS_RATIO_BIT_T7,
					VPP_PREVSC_DS_RATIO_WID_T7);

			} else {
				int pre_vscaler_table[2] = {0xf8, 0x48};

				if (!pre_scaler[layer_id].pre_vscaler_ntap_enable) {
					pre_vscaler_table[0] = 0;
					pre_vscaler_table[1] = 0x40;
					flt_num = 2;
				}
				/* T5 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[0],
					VPP_PREVSC_COEF0_BIT,
					VPP_PREVSC_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[1],
					VPP_PREVSC_COEF1_BIT,
					VPP_PREVSC_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREVSC_FLT_NUM_BIT_T5,
					VPP_PREVSC_FLT_NUM_WID_T5);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_pre_scale_ctrl,
					ds_ratio,
					VPP_PREVSC_DS_RATIO_BIT_T5,
					VPP_PREVSC_DS_RATIO_WID_T5);
			}
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region12_startp,
			(0 << VPP_REGION1_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION2_BIT));
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region34_startp,
			((r2 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r3 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region4_endp, r3);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_start_phase_step,
			vpp_filter->vpp_hf_start_phase_step);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region1_phase_slope,
			vpp_filter->vpp_hf_start_phase_slope);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_hsc_region3_phase_slope,
			vpp_filter->vpp_hf_end_phase_slope);
	}

	/* vertical filter settings */
	if (setting->sc_v_enable) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_vsc_phase_ctrl,
			(vpp_filter->vpp_vert_coeff[0] == 2) ? 1 : 0,
			VPP_PHASECTL_DOUBLELINE_BIT,
			VPP_PHASECTL_DOUBLELINE_WID);

		if (frame_par->vpp_vf_rpt_num_load) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				frame_par->vpp_vf_rpt_num,
				VPP_PHASECTL_INIRPTNUMT_BIT,
				VPP_PHASECTL_INIRPTNUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				frame_par->vpp_vf_rpt_num,
				VPP_PHASECTL_INIRPTNUMB_BIT,
				VPP_PHASECTL_INIRPTNUM_WID);
		}
		if (frame_par->vpp_vf_init_phase_load)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_vsc_init_phase,
				frame_par->VPP_vf_init_phase |
				(frame_par->VPP_vf_init_phase << 16));
		bit9_mode = vpp_filter->vpp_vert_coeff[1] & 0x8000;
		s11_mode = vpp_filter->vpp_vert_coeff[1] & 0x4000;
		if (s11_mode && (cur_dev->display_module == T7_DISPLAY_MODULE ||
			cur_dev->display_module == T6W_DISPLAY_MODULE))
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x199, 12, 9);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(vd_pps_reg->vd_pre_scale_ctrl,
					       0x77, 12, 9);
		if (bit9_mode || s11_mode) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_scale_coef_idx,
				VPP_COEF_VERT |
				VPP_COEF_9BIT);
			for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
				& 0xff); i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_vert_coeff[i + 2]);
			}
			for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_vert_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
			}
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_scale_coef_idx,
				VPP_COEF_VERT);
			for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
				& 0xff); i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef,
					vpp_filter->vpp_vert_coeff[i + 2]);
			}
		}

		/* vertical chroma filter settings */
		if (vpp_filter->vpp_vert_chroma_filter_en) {
			const u32 *pcoeff = vpp_filter->vpp_vert_chroma_coeff;

			bit9_mode = pcoeff[1] & 0x8000;
			s11_mode = pcoeff[1] & 0x4000;
			if (s11_mode && (cur_dev->display_module == T7_DISPLAY_MODULE ||
				cur_dev->display_module == T6W_DISPLAY_MODULE))
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_pre_scale_ctrl,
				0x199, 12, 9);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_pre_scale_ctrl,
				0x77, 12, 9);
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_VERT_CHROMA | VPP_COEF_SEP_EN);
				for (i = 0; i < pcoeff[1]; i++)
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						pcoeff[i + 2]);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						pcoeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_VERT_CHROMA | VPP_COEF_SEP_EN);
				for (i = 0; i < pcoeff[1]; i++)
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_pps_reg->vd_scale_coef,
						pcoeff[i + 2]);
			}
		}

		r1 = frame_par->VPP_vsc_endp
			- frame_par->VPP_vsc_startp;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_region12_startp, 0);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_region34_startp,
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_region4_endp, r1);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_pps_reg->vd_vsc_start_phase_step,
			vpp_filter->vpp_vsc_start_phase_step);
	}
	if (layer_id == 1) {
		if (cur_dev->display_module == T7_DISPLAY_MODULE ||
			cur_dev->display_module == T6W_DISPLAY_MODULE) {
			u32 hdr_in_size = VD2_HDR_IN_SIZE;

			if (mosaic_slice_num == 1)
				hdr_in_size = VD1_1_HDR_IN_SIZE;
			else if (mosaic_slice_num == 2)
				hdr_in_size = VD2_HDR_IN_SIZE;
			else if (mosaic_slice_num == 3)
				hdr_in_size = VD2_1_HDR_IN_SIZE;
			cur_dev->rdma_func[vpp_index].rdma_wr
				(hdr_in_size + misc_off,
				(frame_par->VPP_pic_in_height_ << 16)
				| frame_par->VPP_line_in_length_);
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_VD2_HDR_IN_SIZE + misc_off,
				(frame_par->VPP_pic_in_height_ << 16)
				| frame_par->VPP_line_in_length_);
		}
		if (video_is_after_meson_t6x_cpu()) {
			u32 vd2_pps_ofifo_hsize, hsize_in;

			hsize_in = frame_par->VPP_pic_in_height_;
			vd2_pps_ofifo_hsize = (hsize_in & 0x1) == 1 ?
				hsize_in : (hsize_in - 1);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(T6X_VD2_SCO_FIFO_CTRL,
				vd2_pps_ofifo_hsize, 16, 13);
		}
	} else if (layer_id == 2) {
		if (cur_dev->display_module == T7_DISPLAY_MODULE)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VD3_HDR_IN_SIZE + misc_off,
				(frame_par->VPP_pic_in_height_ << 16)
				| frame_par->VPP_line_in_length_);
	}
}

static void disable_vd1_blend(struct video_layer_s *layer)
{
	u32 misc_off;
	u8 vpp_index;
	static bool first_set = true;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return disable_vd1_blend_s5(layer);
	if (!layer)
		return;
	vpp_index = layer->vpp_index;

	misc_off = layer->misc_reg_offt;
	if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
		pr_info("VIDEO: VD1 AFBC off now. dispbuf:%p vf_ext:%p, *dispbuf_mapping:%p, local: %p, %p, %p, %p\n",
			layer->dispbuf,
			layer->vf_ext,
			layer->dispbuf_mapping ?
			*layer->dispbuf_mapping : NULL,
			&vf_local[0], &vf_local[1],
			gvideo_recv[0] ? &gvideo_recv[0]->local_buf : NULL,
			gvideo_recv[1] ? &gvideo_recv[1]->local_buf : NULL);
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		vfcd_compress_disable(layer);
	} else {
		if (layer->vd1_vd2_mux) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(layer->vd_mif_reg.vd_if0_gen_reg, 0);
		} else {
			if (cur_dev->display_module != C3_DISPLAY_MODULE)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(layer->vd_afbc_reg.afbc_enable, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(layer->vd_mif_reg.vd_if0_gen_reg, 0);
		}
	}
	if (is_amdv_enable()) {
		if (is_meson_txlx_cpu() ||
		    is_meson_gxm_cpu()) {
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VIU_MISC_CTRL1 + misc_off,
				3, 16, 2); /* bypass core1 */
#endif
		} else if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(AMDV_PATH_CTRL + misc_off,
				3, 0, 2);
	}

	/*auto disable sr when video off*/
	if (!is_meson_txl_cpu() &&
	    !is_meson_txlx_cpu() &&
	    cur_dev->display_module != C3_DISPLAY_MODULE) {
		cur_dev->rdma_func[vpp_index].rdma_wr(VPP_SRSHARP0_CTRL, 0);
		cur_dev->rdma_func[vpp_index].rdma_wr(VPP_SRSHARP1_CTRL, 0);
	}
	if (cur_dev->display_module != C3_DISPLAY_MODULE) {
		vpu_module_clk_disable(vpp_index, VD1_SCALER, 0);
		if (!first_set) {
			vpu_module_clk_disable(vpp_index, SR0, 0);
			vpu_module_clk_disable(vpp_index, SR1, 0);
		}
		first_set = false;
	}
	/* disable lcevc when video off */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM
	amve_lc_evc_ctrl(false, false);
#endif
	if (layer->dispbuf &&
	    is_local_vf(layer->dispbuf)) {
		layer->dispbuf = NULL;
		layer->vf_ext = NULL;
	}
	if (layer->dispbuf_mapping) {
		if (*layer->dispbuf_mapping &&
		    is_local_vf(*layer->dispbuf_mapping))
			*layer->dispbuf_mapping = NULL;
		layer->dispbuf_mapping = NULL;
		layer->dispbuf = NULL;
		layer->vf_ext = NULL;
	}
	layer->new_vframe_count = 0;
}

static void disable_vd2_blend(struct video_layer_s *layer)
{
	u8 vpp_index;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return disable_vd2_blend_s5(layer);

	if (!layer)
		return;
	vpp_index = layer->vpp_index;

	if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
		pr_info("VIDEO: VD2 AFBC off now. dispbuf:%p, vf_ext:%p, *dispbuf_mapping:%p, local: %p, %p, %p, %p\n",
			layer->dispbuf,
			layer->vf_ext,
			layer->dispbuf_mapping ?
			*layer->dispbuf_mapping : NULL,
			&vf_local[0], &vf_local[1],
			gvideo_recv[0] ? &gvideo_recv[0]->local_buf : NULL,
			gvideo_recv[1] ? &gvideo_recv[1]->local_buf : NULL);
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		vfcd_compress_disable(layer);
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr(layer->vd_afbc_reg.afbc_enable, 0);
		cur_dev->rdma_func[vpp_index].rdma_wr(layer->vd_mif_reg.vd_if0_gen_reg, 0);
	}
	vpu_module_clk_disable(vpp_index, VD2_SCALER, 0);
	if (layer->dispbuf &&
	    is_local_vf(layer->dispbuf)) {
		layer->dispbuf = NULL;
		layer->vf_ext = NULL;
	}
	if (layer->dispbuf_mapping) {
		if (*layer->dispbuf_mapping &&
		    is_local_vf(*layer->dispbuf_mapping))
			*layer->dispbuf_mapping = NULL;
		layer->dispbuf_mapping = NULL;
		layer->dispbuf = NULL;
		layer->vf_ext = NULL;
	}
	/* FIXME: remove global variables */
	last_el_status = 0;
	need_disable_vd[1] = false;
	layer->new_vframe_count = 0;
}

static void disable_vd3_blend(struct video_layer_s *layer)
{
	u8 vpp_index;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;

	if (!layer)
		return;

	if (!glayer_info[layer->layer_id].layer_support)
		return;

	vpp_index = layer->vpp_index;

	if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
		pr_info("VIDEO: VD3 AFBC off now. dispbuf:%p vf_ext:%p, *dispbuf_mapping:%p, local: %p, %p, %p, %p, %p\n",
			layer->dispbuf,
			layer->vf_ext,
			layer->dispbuf_mapping ?
			*layer->dispbuf_mapping : NULL,
			&vf_local[0], &vf_local[2],
			gvideo_recv[0] ? &gvideo_recv[0]->local_buf : NULL,
			gvideo_recv[1] ? &gvideo_recv[1]->local_buf : NULL,
			gvideo_recv[2] ? &gvideo_recv[2]->local_buf : NULL);
	cur_dev->rdma_func[vpp_index].rdma_wr(layer->vd_afbc_reg.afbc_enable, 0);
	cur_dev->rdma_func[vpp_index].rdma_wr(layer->vd_mif_reg.vd_if0_gen_reg, 0);

	if (layer->dispbuf &&
	    is_local_vf(layer->dispbuf)) {
		layer->dispbuf = NULL;
		layer->vf_ext = NULL;
	}
	if (layer->dispbuf_mapping) {
		if (*layer->dispbuf_mapping &&
		    is_local_vf(*layer->dispbuf_mapping))
			*layer->dispbuf_mapping = NULL;
		layer->dispbuf_mapping = NULL;
		layer->dispbuf = NULL;
		layer->vf_ext = NULL;
	}
	/* FIXME: remove global variables */
	need_disable_vd[2] = false;
	layer->new_vframe_count = 0;
}

static void vdx_clip_setting_c5(u8 layer_id, struct clip_setting_s *setting)
{
	u8 vpp_index = 0;
	struct video_layer_s *layer;

	if (!setting)
		return;
	layer = get_vd_layer(layer_id);
	vpp_index = layer->vpp_index;

	switch (layer_id) {
	case 0:
		WRITE_VCBUS_REG(VPU_VOUT_VD1_CLIP_MISC0,
				setting->clip_max);
		WRITE_VCBUS_REG(VPU_VOUT_VD1_CLIP_MISC1,
				setting->clip_min);
		break;
	default:
		break;
	}
}

static void vdx_clip_setting(u8 layer_id, struct clip_setting_s *setting, bool use_vcbus)
{
	u32 misc_off;
	u32 vdx_clip_misc0, vdx_clip_misc1;
	u8 vpp_index = 0;
	struct video_layer_s *layer;

	if (!setting)
		return;
	layer = get_vd_layer(layer_id);
	vpp_index = layer->vpp_index;
	setting->misc_reg_offt = layer->misc_reg_offt;

	switch (layer_id) {
	case 0:
		misc_off = setting->misc_reg_offt;
		if (vd1_vd2_mux) {
			vdx_clip_misc0 = VPP_VD2_CLIP_MISC0;
			vdx_clip_misc1 = VPP_VD2_CLIP_MISC1;
		} else {
			vdx_clip_misc0 = VPP_VD1_CLIP_MISC0;
			vdx_clip_misc1 = VPP_VD1_CLIP_MISC1;
		}
		if (use_vcbus) {
			WRITE_VCBUS_REG(vdx_clip_misc0 + misc_off,
					setting->clip_max);
			WRITE_VCBUS_REG(vdx_clip_misc1 + misc_off,
					setting->clip_min);
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vdx_clip_misc0 + misc_off,
			setting->clip_max);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vdx_clip_misc1 + misc_off,
			setting->clip_min);
		break;
	case 1:
		misc_off = setting->misc_reg_offt;
		if (use_vcbus) {
			WRITE_VCBUS_REG(VPP_VD2_CLIP_MISC0 + misc_off,
					setting->clip_max);
			WRITE_VCBUS_REG(VPP_VD2_CLIP_MISC1 + misc_off,
					setting->clip_min);
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_VD2_CLIP_MISC0 + misc_off,
			setting->clip_max);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_VD2_CLIP_MISC1 + misc_off,
			setting->clip_min);
		break;
	case 2:
		misc_off = setting->misc_reg_offt;
		if (use_vcbus) {
			WRITE_VCBUS_REG(VPP_VD3_CLIP_MISC0 + misc_off,
					setting->clip_max);
			WRITE_VCBUS_REG(VPP_VD3_CLIP_MISC1 + misc_off,
					setting->clip_min);
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_VD3_CLIP_MISC0 + misc_off,
			setting->clip_max);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_VD3_CLIP_MISC1 + misc_off,
			setting->clip_min);
		break;
	default:
		break;
	}
}

/*********************************************************
 * DV EL APIs
 *********************************************************/
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
static bool is_sc_enable_before_pps(struct vpp_frame_par_s *par)
{
	bool ret = false;

	if (par) {
		if (par->supsc0_enable &&
		    (par->supscl_path == CORE0_PPS_CORE1 ||
		     par->supscl_path == CORE0_BEFORE_PPS))
			ret = true;
		else if (par->supsc1_enable &&
			 (par->supscl_path == CORE1_BEFORE_PPS))
			ret = true;
		else if ((par->supsc0_enable || par->supsc1_enable) &&
			 (par->supscl_path == CORE0_CORE1_PPS))
			ret = true;
	}
	return ret;
}

void config_dvel_position(struct video_layer_s *layer,
			  struct mif_pos_s *setting,
			  struct vframe_s *el_vf)
{
	int width_bl, width_el;
	int height_bl, height_el;
	int shift = 0, line_in_length;
	struct vpp_frame_par_s *cur_frame_par;
	struct vframe_s *bl_vf;
	int h_chrm_ratio = 1, v_chrm_ratio = 1;

	if (!layer || !layer->cur_frame_par ||
	    !layer->dispbuf || !setting || !el_vf)
		return;

	bl_vf = layer->dispbuf;
	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);

	setting->id = 1;
	setting->p_vd_mif_reg = &vd_layer[1].vd_mif_reg;
	setting->p_vd_afbc_reg = &vd_layer[1].vd_afbc_reg;
	setting->reverse = glayer_info[0].reverse;

	width_el = (el_vf->type & VIDTYPE_COMPRESS) ?
		el_vf->compWidth : el_vf->width;
	if (!(el_vf->type & VIDTYPE_VD2)) {
		width_bl =
			(bl_vf->type & VIDTYPE_COMPRESS) ?
			bl_vf->compWidth : bl_vf->width;
		if (width_el >= width_bl)
			width_el = width_bl;
		else if (width_el != width_bl / 2)
			width_el = width_bl / 2;
		if (width_el >= width_bl)
			shift = 0;
		else
			shift = 1;
	}

	height_el = (el_vf->type & VIDTYPE_COMPRESS) ?
		el_vf->compHeight : el_vf->height;
	if (!(el_vf->type & VIDTYPE_VD2)) {
		height_bl =
			(bl_vf->type & VIDTYPE_COMPRESS) ?
			bl_vf->compHeight : bl_vf->height;
		if (height_el >= height_bl)
			height_el = height_bl;
		else if (height_el != height_bl / 2)
			height_el = height_bl / 2;
	}

	setting->src_w = width_el;
	setting->src_h = height_el;

	setting->start_x_lines = 0;
	setting->end_x_lines = width_el - 1;
	setting->start_y_lines = 0;
	setting->end_y_lines = height_el - 1;

	/* TODO: remove it */
	if ((is_amdv_on() == true) &&
	    cur_frame_par->VPP_line_in_length_ > 0 &&
	    !is_sc_enable_before_pps(cur_frame_par)) {
		setting->start_x_lines =
			cur_frame_par->VPP_hd_start_lines_ >> shift;
		line_in_length =
			cur_frame_par->VPP_line_in_length_ >> shift;
		line_in_length &= 0xfffffffe;
		if (line_in_length > 1)
			setting->end_x_lines =
				setting->start_x_lines +
				line_in_length - 1;
		else
			setting->end_x_lines = setting->start_x_lines;

		setting->start_y_lines =
			cur_frame_par->VPP_vd_start_lines_ >> shift;
		if (setting->start_y_lines >= setting->end_y_lines)
			setting->end_y_lines = setting->start_y_lines;
		/* FIXME: if el len is 0, need disable bl */
	}

	setting->h_skip = layer->cur_frame_par->hscale_skip_count;
	setting->v_skip = layer->cur_frame_par->vscale_skip_count;
	/* afbc is nv12 as default */
	setting->hc_skip = 2;
	setting->vc_skip = 2;

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
		if ((bl_vf->type & VIDTYPE_VIU_444) ||
		    (bl_vf->type & VIDTYPE_RGB_444)) {
			setting->hc_skip = 1;
			setting->vc_skip = 1;
		} else if (bl_vf->type & VIDTYPE_VIU_422) {
			setting->vc_skip = 1;
		}
	}

	if ((bl_vf->type & VIDTYPE_COMPRESS) &&
	    !cur_frame_par->nocomp)
		setting->skip_afbc = false;
	else
		setting->skip_afbc = true;

	setting->l_hs_luma = setting->start_x_lines;
	setting->l_he_luma = setting->end_x_lines;
	setting->l_vs_luma = setting->start_y_lines;
	setting->l_ve_luma = setting->end_y_lines;
	setting->r_hs_luma = setting->start_x_lines;
	setting->r_he_luma = setting->end_x_lines;
	setting->r_vs_luma = setting->start_y_lines;
	setting->r_ve_luma = setting->end_y_lines;

	if ((el_vf->type & VIDTYPE_VIU_NV12) ||
		(el_vf->type & VIDTYPE_VIU_NV21)) {
		h_chrm_ratio = 1;
		v_chrm_ratio = 1;
	} else if (bl_vf->type & VIDTYPE_VIU_422 ||
		bl_vf->type & VIDTYPE_VIU_NV16 ||
	    bl_vf->type & VIDTYPE_VIU_NV61) {
		h_chrm_ratio = 1;
		v_chrm_ratio = 0;
	} else if (el_vf->type & VIDTYPE_VIU_444) {
		h_chrm_ratio = 0;
		v_chrm_ratio = 0;
	}
	setting->l_hs_chrm = setting->l_hs_luma >> h_chrm_ratio;
	setting->l_he_chrm = setting->l_he_luma >> h_chrm_ratio;
	setting->r_hs_chrm = setting->r_hs_luma >> h_chrm_ratio;
	setting->r_he_chrm = setting->r_he_luma >> h_chrm_ratio;

	setting->l_vs_chrm = setting->l_vs_luma >> v_chrm_ratio;
	setting->l_ve_chrm = setting->l_ve_luma >> v_chrm_ratio;
	setting->r_vs_chrm = setting->r_vs_luma >> v_chrm_ratio;
	setting->r_ve_chrm = setting->r_ve_luma >> v_chrm_ratio;

	setting->vpp_3d_mode = 0;
}

s32 config_dvel_pps(struct video_layer_s *layer,
		    struct scaler_setting_s *setting,
		    const struct vinfo_s *info)
{
	if (!layer || !layer->cur_frame_par ||
	    !setting || !info)
		return -1;

	setting->support =
		glayer_info[1].pps_support;
	//setting->frame_par = layer->cur_frame_par;
	setting->frame_par = get_cur_frame_par(layer);
	setting->id = 1;
	setting->misc_reg_offt = vd_layer[1].misc_reg_offt;

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12B))
		setting->last_line_fix = true;
	else
		setting->last_line_fix = false;

	setting->sc_top_enable = false;

	setting->vinfo_width = info->width;
	setting->vinfo_height = info->height;
	return 0;
}

s32 config_dvel_blend(struct video_layer_s *layer,
		      struct blend_setting_s *setting,
		      struct vframe_s *dvel_vf)
{
	if (!layer || !layer->cur_frame_par || !setting)
		return -1;

	//setting->frame_par = layer->cur_frame_par;
	setting->frame_par = get_cur_frame_par(layer);
	setting->id = 1;
	setting->misc_reg_offt = vd_layer[1].misc_reg_offt;
	setting->layer_alpha = layer->layer_alpha;

	setting->postblend_h_start = 0;
	setting->postblend_h_end =
		((dvel_vf->type & VIDTYPE_COMPRESS) ?
		dvel_vf->compWidth :
		dvel_vf->width) - 1;
	setting->postblend_v_start = 0;
	setting->postblend_v_end =
		((dvel_vf->type & VIDTYPE_COMPRESS) ?
		dvel_vf->compHeight :
		dvel_vf->height) - 1;
	return 0;
}

void set_amdv_delay_work_flag(void)
{
	if (get_amdv_apo_enable())
		vpu_delay_work_flag |= VPU_DELAYWORK_APO_FLAG_DOLBY;
}
#endif

/*********************************************************
 * 3D APIs
 *********************************************************/
#ifdef TV_3D_FUNCTION_OPEN
static void get_3d_horz_pos(struct video_layer_s *layer,
			    struct vframe_s *vf,
	u32 *ls, u32 *le, u32 *rs, u32 *re)
{
	u32 crop_sx, crop_ex;
	int frame_width;
	struct disp_info_s *info = &glayer_info[0];
	struct vpp_frame_par_s *cur_frame_par;
	u32 vpp_3d_mode;

	if (!vf || !layer->cur_frame_par)
		return;

	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	vpp_3d_mode = cur_frame_par->vpp_3d_mode;
	crop_sx = info->crop_left;
	crop_ex = info->crop_right;

	if (!cur_frame_par->nocomp &&
	    (vf->type & VIDTYPE_COMPRESS))
		frame_width = vf->compWidth;
	else
		frame_width = vf->width;

	if (vpp_3d_mode == VPP_3D_MODE_LR) {
		/*half width, double height */
		*ls = layer->start_x_lines;
		if (process_3d_type & MODE_3D_OUT_LR)
			*le = layer->end_x_lines >> 1;
		else
			*le = layer->end_x_lines;
		*rs = *ls + (frame_width >> 1);
		*re = *le + (frame_width >> 1);
	} else {
		/* VPP_3D_MODE_TB: */
		/* VPP_3D_MODE_LA: */
		/* VPP_3D_MODE_FA: */
		/* and others. */
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN
		if (vf->trans_fmt == TVIN_TFMT_3D_FP) {
			*ls = vf->left_eye.start_x + crop_sx;
			*le = vf->left_eye.start_x
				+ vf->left_eye.width
				- crop_ex - 1;
			*rs = vf->right_eye.start_x + crop_sx;
			*re = vf->right_eye.start_x
				+ vf->right_eye.width
				- crop_ex - 1;
		} else if (process_3d_type
			   & MODE_3D_OUT_LR) {
			*ls = layer->start_x_lines;
			*le = layer->end_x_lines >> 1;
			*rs = *ls;
			*re = *le;
		} else {
			*ls = *rs = layer->start_x_lines;
			*le = *re = layer->end_x_lines;
		}
#endif
	}
}

static void get_3d_vert_pos(struct video_layer_s *layer,
			    struct vframe_s *vf,
	u32 *ls, u32 *le, u32 *rs, u32 *re)
{
	u32 crop_sy, crop_ey, height;
	int frame_height;
	struct disp_info_s *info = &glayer_info[0];
	struct vpp_frame_par_s *cur_frame_par;
	u32 vpp_3d_mode;

	if (!vf || !layer->cur_frame_par)
		return;

	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	vpp_3d_mode = cur_frame_par->vpp_3d_mode;
	crop_sy = info->crop_top;
	crop_ey = info->crop_bottom;

	if (!cur_frame_par->nocomp &&
	    (vf->type & VIDTYPE_COMPRESS))
		frame_height = vf->compHeight;
	else
		frame_height = vf->height;

	if (vf->type & VIDTYPE_INTERLACE)
		height = frame_height >> 1;
	else
		height = frame_height;

	if (vpp_3d_mode == VPP_3D_MODE_TB) {
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN
		if (vf->trans_fmt == TVIN_TFMT_3D_FP) {
			*ls = vf->left_eye.start_y + (crop_sy >> 1);
			*le = vf->left_eye.start_y
				+ vf->left_eye.height
				- (crop_ey >> 1);
			*rs = vf->right_eye.start_y + (crop_sy >> 1);
			*re = vf->right_eye.start_y
				+ vf->left_eye.height
				- (crop_ey >> 1);
			if (vf->type & VIDTYPE_INTERLACE) {
				/*if input is interlace vertical*/
				/*crop will be reduce by half */
				*ls = *ls >> 1;
				*le = *le >> 1;
				*rs = *rs >> 1;
				*re = *re >> 1;
			}
			*le = *le - 1;
			*re = *re - 1;
		} else {
			*ls = layer->start_y_lines >> 1;
			*le = layer->end_y_lines >> 1;
			if ((vf->type & VIDTYPE_VIU_FIELD) &&
			    (vf->type & VIDTYPE_INTERLACE)) {
				/* vdin interlace case */
				*rs = *ls + (height >> 1);
				*re = *le + (height >> 1);
			} else if (vf->type & VIDTYPE_INTERLACE) {
				/* decode interlace case */
				*rs = *ls + height;
				*re = *le + height;
			} else {
				/* mvc case: same width, same height */
				*rs = *ls + (height >> 1);
				*re = *le + (height >> 1);
			}
			if ((process_3d_type
			     & MODE_3D_TO_2D_MASK) ||
			    (process_3d_type
			     & MODE_3D_OUT_LR)) {
				u32 blank;

				if (framepacking_support)
					blank = framepacking_blank;
				else
					blank = 0;
				/* same width, half height */
				*ls = layer->start_y_lines;
				*le = layer->end_y_lines;
				*rs = *ls + ((height - blank) >> 1) + blank;
				*re = *le + ((height - blank) >> 1) + blank;
			}
		}
#endif
	} else if (vpp_3d_mode == VPP_3D_MODE_LR) {
		if ((process_3d_type & MODE_3D_TO_2D_MASK) ||
		    (process_3d_type & MODE_3D_OUT_LR)) {
			/*half width ,same height */
			*ls = layer->start_y_lines;
			*le = layer->end_y_lines;
			*rs = layer->start_y_lines;
			*re = layer->end_y_lines;
		} else {
			/* half width,double height */
			*ls = layer->start_y_lines >> 1;
			*le = layer->end_y_lines >> 1;
			*rs = layer->start_y_lines >> 1;
			*re = layer->end_y_lines >> 1;
		}
	} else if (vpp_3d_mode == VPP_3D_MODE_FA) {
		/*same width same height */
		if ((process_3d_type & MODE_3D_TO_2D_MASK) ||
		    (process_3d_type & MODE_3D_OUT_LR)) {
			*ls = layer->start_y_lines;
			*le = layer->end_y_lines;
			*rs = layer->start_y_lines;
			*re = layer->end_y_lines;
		} else {
			*ls = (layer->start_y_lines + crop_sy) >> 1;
			*le = (layer->end_y_lines + crop_ey) >> 1;
			*rs = (layer->start_y_lines + crop_sy) >> 1;
			*re = (layer->end_y_lines + crop_ey) >> 1;
		}
	} else if (vpp_3d_mode == VPP_3D_MODE_LA) {
		if ((process_3d_type & MODE_3D_OUT_FA_MASK) ||
		    (process_3d_type & MODE_3D_OUT_TB) ||
		    (process_3d_type & MODE_3D_OUT_LR)) {
			*rs = layer->start_y_lines + 1;
			*ls = layer->start_y_lines;
		} else if ((process_3d_type & MODE_3D_LR_SWITCH) ||
			   (process_3d_type & MODE_3D_TO_2D_R)) {
			*ls = layer->start_y_lines + 1;
			*rs = layer->start_y_lines + 1;
		} else {
			*ls = layer->start_y_lines;
			*rs = layer->start_y_lines;
		}
		*le = layer->end_y_lines;
		*re = layer->end_y_lines;
	} else {
		*ls = layer->start_y_lines;
		*le = layer->end_y_lines;
		*rs = layer->start_y_lines;
		*re = layer->end_y_lines;
	}
}

void config_3d_vd2_position(struct video_layer_s *layer,
			    struct mif_pos_s *setting)
{
	struct vframe_s *dispbuf = NULL;

	if (!layer || !layer->cur_frame_par || !layer->dispbuf || !setting)
		return;

	if (layer->switch_vf && layer->vf_ext)
		dispbuf = layer->vf_ext;
	else
		dispbuf = layer->dispbuf;

	memcpy(setting, &layer->mif_setting, sizeof(struct mif_pos_s));
	setting->id = 1;
	setting->p_vd_mif_reg = &vd_layer[1].vd_mif_reg;
	setting->p_vd_afbc_reg = &vd_layer[1].vd_afbc_reg;

	/* need not change the horz position */
	/* not framepacking mode, need process vert position more */
	/* framepacking mode, need use right eye position */
	/* to set vd2 Y0 not vd1 Y1*/
	if ((dispbuf->type & VIDTYPE_MVC) && framepacking_support) {
		setting->l_vs_chrm =
			setting->r_vs_chrm;
		setting->l_ve_chrm =
			setting->r_ve_chrm;
		setting->l_vs_luma =
			setting->r_vs_luma;
		setting->l_ve_luma =
			setting->r_ve_luma;
		setting->r_vs_luma = 0;
		setting->r_ve_luma = 0;
		setting->r_vs_chrm = 0;
		setting->r_ve_chrm = 0;
	}
	setting->vpp_3d_mode = 0;
}

s32 config_3d_vd2_pps(struct video_layer_s *layer,
		      struct scaler_setting_s *setting,
		      const struct vinfo_s *info)
{
	if (!layer || !layer->cur_frame_par || !setting || !info)
		return -1;

	memcpy(setting, &layer->sc_setting, sizeof(struct scaler_setting_s));
	setting->support = glayer_info[1].pps_support;
	setting->sc_top_enable = false;
	setting->id = 1;
	return 0;
}

s32 config_3d_vd2_blend(struct video_layer_s *layer,
			struct blend_setting_s *setting)
{
	struct vpp_frame_par_s *cur_frame_par;
	u32 x_lines, y_lines;
	struct vframe_s *dispbuf = NULL;

	if (!layer || !layer->cur_frame_par || !setting)
		return -1;

	if (layer->switch_vf && layer->vf_ext)
		dispbuf = layer->vf_ext;
	else
		dispbuf = layer->dispbuf;

	memcpy(setting, &layer->bld_setting, sizeof(struct blend_setting_s));
	setting->id = 1;

	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	x_lines = layer->end_x_lines /
		(cur_frame_par->hscale_skip_count + 1);
	y_lines = layer->end_y_lines /
		(cur_frame_par->vscale_skip_count + 1);

	if (process_3d_type & MODE_3D_OUT_TB) {
		setting->postblend_h_start =
			layer->start_x_lines;
		setting->postblend_h_end =
			layer->end_x_lines;
		setting->postblend_v_start =
			(y_lines + 1) >> 1;
		setting->postblend_v_end = y_lines;
	} else if (process_3d_type & MODE_3D_OUT_LR) {
		/* vd1 and vd2 do pre blend */
		setting->postblend_h_start =
			(x_lines + 1) >> 1;
		setting->postblend_h_end = x_lines;
		setting->postblend_v_start =
			layer->start_y_lines;
		setting->postblend_v_end =
			layer->end_y_lines;
	} else if (dispbuf && (dispbuf->type & VIDTYPE_MVC)) {
		u32 blank;

		if (framepacking_support)
			blank = framepacking_blank;
		else
			blank = 0;
		setting->postblend_v_start =
			(cur_frame_par->VPP_vd_end_lines_
			- blank + 1) >> 1;
		setting->postblend_v_start += blank;
		setting->postblend_v_end =
			cur_frame_par->VPP_vd_end_lines_;
		setting->postblend_h_start =
			cur_frame_par->VPP_hd_start_lines_;
		setting->postblend_h_end =
			cur_frame_par->VPP_hd_end_lines_;
	}
	return 0;
}

void switch_3d_view_per_vsync(struct video_layer_s *layer)
{
	struct vpp_frame_par_s *cur_frame_par;
	u32 misc_off;
	u32 start_aligned, end_aligned, block_len;
	u32 FA_enable = process_3d_type & MODE_3D_OUT_FA_MASK;
	u32 src_start_x_lines, src_end_x_lines;
	u32 src_start_y_lines, src_end_y_lines;
	u32 mif_blk_bgn_h, mif_blk_end_h;
	struct vframe_s *dispbuf = NULL;
	struct hw_vd_reg_s *vd_mif_reg;
	struct hw_vd_reg_s *vd2_mif_reg;
	struct hw_afbc_reg_s *vd_afbc_reg;
	u8 vpp_index = VPP0;
	u32 blank;

	if (!layer || !layer->cur_frame_par || !layer->dispbuf)
		return;
	vpp_index = layer->vpp_index;
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		switch_3d_view_per_vsync_s5(layer);
		return;
	}

	if (layer->switch_vf && layer->vf_ext)
		dispbuf = layer->vf_ext;
	else
		dispbuf = layer->dispbuf;
	vd_mif_reg = &layer->vd_mif_reg;
	vd2_mif_reg = &vd_layer[1].vd_mif_reg;
	vd_afbc_reg = &layer->vd_afbc_reg;

	src_start_x_lines = 0;
	src_end_x_lines =
		(dispbuf->type & VIDTYPE_COMPRESS) ?
		dispbuf->compWidth : dispbuf->width;
	src_end_x_lines -= 1;
	src_start_y_lines = 0;
	src_end_y_lines =
		(dispbuf->type & VIDTYPE_COMPRESS) ?
		dispbuf->compHeight : dispbuf->height;
	if (framepacking_support)
		blank = framepacking_blank;
	else
		blank = 0;
	src_end_y_lines -= blank;
	src_end_y_lines -= 1;

	misc_off = layer->misc_reg_offt;
	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	if (FA_enable && toggle_3d_fa_frame == OUT_FA_A_FRAME) {
		if (get_cpu_type() < MESON_CPU_MAJOR_ID_SC2 &&
			cur_dev->display_module == OLD_DISPLAY_MODULE) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VPP_MISC + misc_off, 1, 14, 1);
				/* VPP_VD1_PREBLEND disable */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPP_MISC +
				VPP_MISC + misc_off, 1, 10, 1);
				/* VPP_VD1_POSTBLEND disable */
		}
		if (debug_flag_3d & 0x01) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_luma_psel,
				0x4000000);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_chroma_psel,
				0x4000000);
		}
		if (debug_flag_3d & 0x02) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_luma_psel,
				0x4000000);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_chroma_psel,
				0x4000000);
		}
		if (dispbuf->type & VIDTYPE_COMPRESS) {
			if ((process_3d_type & MODE_FORCE_3D_FA_LR) &&
			    cur_frame_par->vpp_3d_mode == 1) {
				if (get_cpu_type() >= MESON_CPU_MAJOR_ID_TL1) {
					start_aligned = src_start_x_lines;
					end_aligned = src_end_x_lines + 1;
					block_len =
						(end_aligned - start_aligned) / 2;
					mif_blk_bgn_h = src_start_x_lines / 32;
					mif_blk_end_h =
						(start_aligned + block_len - 1) / 32;
					start_aligned =
						src_start_x_lines -	(mif_blk_bgn_h << 5);
					block_len = block_len /
						(cur_frame_par->hscale_skip_count + 1);
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_afbc_reg->afbc_mif_hor_scope,
						(mif_blk_bgn_h << 16) |
						mif_blk_end_h);
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_afbc_reg->afbc_pixel_hor_scope,
						(start_aligned << 16) |
						(start_aligned + block_len - 1));
				} else {
					start_aligned = src_start_x_lines;
					end_aligned = src_end_x_lines + 1;
					block_len =
						(end_aligned - start_aligned) / 2;
					block_len = block_len /
						(cur_frame_par->hscale_skip_count + 1);
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_afbc_reg->afbc_pixel_hor_scope,
						(start_aligned << 16) |
						(start_aligned + block_len - 1));
				}
			}
			if ((process_3d_type & MODE_FORCE_3D_FA_TB) &&
			    cur_frame_par->vpp_3d_mode == 2) {
				start_aligned =
					round_down(src_start_y_lines, 4);
				end_aligned =
					round_up(src_end_y_lines + 1, 4);
				block_len = end_aligned - start_aligned;
				block_len = block_len / 8;
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_afbc_reg->afbc_mif_ver_scope,
					((start_aligned / 4) << 16) |
					((start_aligned / 4)  + block_len - 1));
			}
		}
	} else if (FA_enable && (toggle_3d_fa_frame == OUT_FA_B_FRAME)) {
		if (get_cpu_type() < MESON_CPU_MAJOR_ID_SC2 &&
			cur_dev->display_module == OLD_DISPLAY_MODULE) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VPP_MISC + misc_off, 1, 14, 1);
			/* VPP_VD1_PREBLEND disable */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VPP_MISC + misc_off, 1, 10, 1);
			/* VPP_VD1_POSTBLEND disable */
		}
		if (debug_flag_3d & 0x4) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_luma_psel, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_chroma_psel, 0);
		}
		if (debug_flag_3d & 0x8) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_luma_psel, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_chroma_psel, 0);
		}
		if (dispbuf->type & VIDTYPE_COMPRESS) {
			if ((process_3d_type & MODE_FORCE_3D_FA_LR) &&
			    cur_frame_par->vpp_3d_mode == 1) {
				if (get_cpu_type() >= MESON_CPU_MAJOR_ID_TL1) {
					start_aligned = src_start_x_lines;
					end_aligned = src_end_x_lines + 1;
					block_len =
						(end_aligned - start_aligned) / 2;
					mif_blk_bgn_h =
						(src_start_x_lines + block_len) / 32;
					mif_blk_end_h = src_end_x_lines / 32;
					start_aligned =
						src_start_x_lines + block_len -
						(mif_blk_bgn_h << 5);
					block_len = block_len /
						(cur_frame_par->hscale_skip_count + 1);
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_afbc_reg->afbc_mif_hor_scope,
						(mif_blk_bgn_h << 16) |
						mif_blk_end_h);
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_afbc_reg->afbc_pixel_hor_scope,
						(start_aligned << 16) |
						(start_aligned + block_len - 1));
				} else {
					start_aligned = src_start_x_lines;
					end_aligned = src_end_x_lines + 1;
					block_len =
						(end_aligned - start_aligned) / 2;
					block_len = block_len /
						(cur_frame_par->hscale_skip_count + 1);
					cur_dev->rdma_func[vpp_index].rdma_wr
						(vd_afbc_reg->afbc_pixel_hor_scope,
						((start_aligned + block_len) << 16) |
						(end_aligned - 1));
				}
			}
			if ((process_3d_type & MODE_FORCE_3D_FA_TB) &&
			    cur_frame_par->vpp_3d_mode == 2) {
				start_aligned =
					round_down(src_start_y_lines, 4);
				end_aligned =
					round_up(src_end_y_lines + 1, 4);
				block_len = end_aligned - start_aligned;
				block_len = block_len / 8;
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_afbc_reg->afbc_mif_ver_scope,
				(((start_aligned / 4) + block_len) << 16) |
				((end_aligned / 4)  - 1));
			}
		}
	} else if (FA_enable && (toggle_3d_fa_frame == OUT_FA_BANK_FRAME)) {
		if (get_cpu_type() < MESON_CPU_MAJOR_ID_SC2 &&
			cur_dev->display_module == OLD_DISPLAY_MODULE) {
			/* output a banking frame */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VPP_MISC + misc_off, 0, 14, 1);
			/* VPP_VD1_PREBLEND disable */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(VPP_MISC + misc_off, 0, 10, 1);
			/* VPP_VD1_POSTBLEND disable */
		}
	}

	if ((process_3d_type & MODE_3D_OUT_TB) ||
	    (process_3d_type & MODE_3D_OUT_LR)) {
		if (cur_frame_par->vpp_2pic_mode & VPP_PIC1_FIRST) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_luma_psel,
				0x4000000);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_chroma_psel,
				0x4000000);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_luma_psel, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_chroma_psel, 0);
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_luma_psel, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_chroma_psel, 0);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_luma_psel,
				0x4000000);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd2_mif_reg->vd_if0_chroma_psel,
				0x4000000);
		}
	}

	if (force_3d_scaler <= 3 &&
	    cur_frame_par->vpp_3d_scale) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(VPP_VSC_PHASE_CTRL + misc_off,
			force_3d_scaler,
			VPP_PHASECTL_DOUBLELINE_BIT,
			VPP_PHASECTL_DOUBLELINE_WID);
	}
}
#endif

s32 config_vd_position_internal(struct video_layer_s *layer,
		       struct mif_pos_s *setting)
{
	struct vframe_s *dispbuf = NULL;
	u32 blank;
	u32 start_x_lines, end_x_lines, start_y_lines, end_y_lines;
	int h_chrm_ratio = 1, v_chrm_ratio = 1;
	struct vpp_frame_par_s *cur_frame_par;

	if (!layer || !layer->cur_frame_par || !layer->dispbuf || !setting)
		return -1;

	cur_frame_par = get_cur_frame_par(layer);

	if (layer->switch_vf && layer->vf_ext)
		dispbuf = layer->vf_ext;
	else
		dispbuf = layer->dispbuf;

	start_x_lines = layer->start_x_lines;
	end_x_lines = layer->end_x_lines;
	start_y_lines = layer->start_y_lines;
	end_y_lines = layer->end_y_lines;

	setting->id = layer->layer_id;
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		setting->vd_hw_mif_reg = &layer->vd_hw_mif_reg;
		setting->vd_hw_vfcd_reg = &layer->vd_hw_vfcd_reg;
	} else {
		setting->p_vd_mif_reg = &layer->vd_mif_reg;
		setting->p_vd_afbc_reg = &layer->vd_afbc_reg;
	}

	if ((dispbuf->type & VIDTYPE_INTERLACE) &&
		(dispbuf->type & VIDTYPE_VIU_FIELD))
		setting->interlace_field = true;
	else
		setting->interlace_field = false;
	setting->reverse = glayer_info[setting->id].reverse;
	setting->src_w =
		(dispbuf->type & VIDTYPE_COMPRESS) ?
		dispbuf->compWidth : dispbuf->width;
	setting->src_h =
		(dispbuf->type & VIDTYPE_COMPRESS) ?
		dispbuf->compHeight : dispbuf->height;
	if (framepacking_support)
		blank = framepacking_blank;
	else
		blank = 0;
	setting->src_h -= blank;

	if (layer->reverse_local_buff) {
		u32 size;
		s32 start_pos, end_pos;

		/* horizontal re-calculation */
		size = end_x_lines - start_x_lines + 1;
		start_pos = setting->src_w - start_x_lines - size;
		end_pos = size + start_pos - 1;
		if (end_pos > (setting->src_w - 1))
			end_pos = setting->src_w - 1;
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("layer%d: src horizontal position from (%d %d)->(%d %d)\n",
				layer->layer_id,
				start_x_lines, end_x_lines,
				start_pos, end_pos);
		start_x_lines = start_pos;
		end_x_lines = end_pos;

		/* vertical re-calculation */
		size = end_y_lines - start_y_lines + 1;
		start_pos = (setting->src_h >> 1) - start_y_lines - size;
		end_pos = size + start_pos - 1;
		if (end_pos > ((setting->src_h >> 1) - 1))
			end_pos = (setting->src_h >> 1) - 1;
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("layer%d: src vertical position from (%d %d)->(%d %d)\n",
				layer->layer_id,
				start_y_lines, end_y_lines,
				start_pos, end_pos);
		start_y_lines = start_pos;
		end_y_lines = end_pos;
	}

	setting->start_x_lines = start_x_lines;
	setting->end_x_lines = end_x_lines;
	setting->start_y_lines = start_y_lines;
	setting->end_y_lines = end_y_lines;
	setting->h_skip = cur_frame_par->hscale_skip_count;
	setting->v_skip = cur_frame_par->vscale_skip_count;
	/* afbc is nv12 as default */
	setting->hc_skip = 2;
	setting->vc_skip = 2;

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
		if ((dispbuf->type & VIDTYPE_VIU_444) ||
		    (dispbuf->type & VIDTYPE_RGB_444)) {
			setting->hc_skip = 1;
			setting->vc_skip = 1;
		} else if (dispbuf->type & VIDTYPE_VIU_422) {
			setting->vc_skip = 1;
		}
	}

	if ((dispbuf->type & VIDTYPE_COMPRESS) &&
	    !cur_frame_par->nocomp)
		setting->skip_afbc = false;
	else
		setting->skip_afbc = true;

	setting->l_hs_luma = start_x_lines;
	setting->l_he_luma = end_x_lines;
	setting->l_vs_luma = start_y_lines;
	setting->l_ve_luma = end_y_lines;
	setting->r_hs_luma = start_x_lines;
	setting->r_he_luma = end_x_lines;
	setting->r_vs_luma = start_y_lines;
	setting->r_ve_luma = end_y_lines;

#ifdef TV_3D_FUNCTION_OPEN
	if (setting->id == 0 &&
	    (process_3d_type & MODE_3D_ENABLE)) {
		get_3d_horz_pos
			(layer, dispbuf,
			&setting->l_hs_luma, &setting->l_he_luma,
			&setting->r_hs_luma, &setting->r_he_luma);
		get_3d_vert_pos
			(layer, dispbuf,
			&setting->l_vs_luma, &setting->l_ve_luma,
			&setting->r_vs_luma, &setting->r_ve_luma);
	}
#endif

	if ((dispbuf->type & VIDTYPE_VIU_NV12) ||
		(dispbuf->type & VIDTYPE_VIU_NV21)) {
		h_chrm_ratio = 1;
		v_chrm_ratio = 1;
	} else if (dispbuf->type & VIDTYPE_VIU_422 ||
		dispbuf->type & VIDTYPE_VIU_NV16 ||
	    dispbuf->type & VIDTYPE_VIU_NV61) {
		h_chrm_ratio = 1;
		v_chrm_ratio = 0;
	} else if (dispbuf->type & VIDTYPE_VIU_444) {
		h_chrm_ratio = 0;
		v_chrm_ratio = 0;
	}
	setting->l_hs_chrm = setting->l_hs_luma >> h_chrm_ratio;
	setting->l_he_chrm = setting->l_he_luma >> h_chrm_ratio;
	setting->r_hs_chrm = setting->r_hs_luma >> h_chrm_ratio;
	setting->r_he_chrm = setting->r_he_luma >> h_chrm_ratio;

	setting->l_vs_chrm = setting->l_vs_luma >> v_chrm_ratio;
	setting->l_ve_chrm = setting->l_ve_luma >> v_chrm_ratio;
	setting->r_vs_chrm = setting->r_vs_luma >> v_chrm_ratio;
	setting->r_ve_chrm = setting->r_ve_luma >> v_chrm_ratio;

#ifdef TV_3D_FUNCTION_OPEN
	/* need not change the horz position */
	/* not framepacking mode, need process vert position more */
	/* framepacking mode, need use right eye position */
	/* to set vd2 Y0 not vd1 Y1*/
	if (setting->id == 0 &&
	    (dispbuf->type & VIDTYPE_MVC) &&
	    !framepacking_support) {
		setting->l_vs_chrm =
			setting->l_vs_luma;
		setting->l_ve_chrm =
			setting->l_ve_luma - 1;
		setting->l_vs_luma *= 2;
		setting->l_ve_luma =
			setting->l_ve_luma * 2 - 1;
		setting->r_vs_luma = 0;
		setting->r_ve_luma = 0;
		setting->r_vs_chrm = 0;
		setting->r_ve_chrm = 0;
	}
#endif
	setting->vpp_3d_mode =
		cur_frame_par->vpp_3d_mode;
	return 0;
}

static void config_vd_param_internal(struct video_layer_s *layer,
	struct vframe_s *dispbuf)
{
	u32 zoom_start_y, zoom_end_y, blank = 0;
	struct vpp_frame_par_s *frame_par = NULL;

	//frame_par = layer->cur_frame_par;
	frame_par = get_cur_frame_par(layer);

	/* progressive or decode interlace case height 1:1 */
	/* vdin afbc and interlace case height 1:1 */
	zoom_start_y = frame_par->VPP_vd_start_lines_;
	zoom_end_y = frame_par->VPP_vd_end_lines_;
	if ((dispbuf->type & VIDTYPE_INTERLACE) &&
		(dispbuf->type & VIDTYPE_VIU_FIELD)) {
		/* vdin interlace non afbc frame case height/2 */
		zoom_start_y /= 2;
		zoom_end_y = ((zoom_end_y + 1) >> 1) - 1;
	} else if (dispbuf->type & VIDTYPE_MVC) {
		/* mvc case, (height - blank)/2 */
		if (framepacking_support)
			blank = framepacking_blank;
		else
			blank = 0;
		zoom_start_y /= 2;
		zoom_end_y = ((zoom_end_y - blank + 1) >> 1) - 1;
	}

	layer->start_x_lines = frame_par->VPP_hd_start_lines_;
	layer->end_x_lines = frame_par->VPP_hd_end_lines_;
	layer->start_y_lines = zoom_start_y;
	layer->end_y_lines = zoom_end_y;
}

void config_vd_param(struct video_layer_s *layer,
	struct vframe_s *dispbuf)
{
	config_vd_param_internal(layer, dispbuf);
	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame;
		struct video_layer_s *virtual_layer;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			if (!virtual_layer)
				return;
			config_vd_param_internal(virtual_layer,
				virtual_layer->dispbuf);
		}
	}
}

s32 config_vd_position(struct video_layer_s *layer,
		       struct mif_pos_s *setting)
{
	config_vd_position_internal(layer, setting);

	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame;
		struct video_layer_s *virtual_layer;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			if (!virtual_layer)
				return -1;
			config_vd_position_internal(virtual_layer,
				&virtual_layer->mif_setting);
		}
	}
	return 0;
}

s32 config_vd_pps_internal(struct video_layer_s *layer,
		  struct scaler_setting_s *setting,
		  const struct vinfo_s *info, bool is_mosaic_layer)
{
	struct vppfilter_mode_s *vpp_filter;
	struct vpp_frame_par_s *cur_frame_par;
	s32 src_w, src_h, dst_w, dst_h;
	s32 pre_w, pre_h;

	if (!layer || !layer->cur_frame_par || !setting || !info)
		return -1;

	setting->support = glayer_info[layer->layer_id].pps_support;
	/* for mosaic layer, no vsr support, only pps */
	if (is_mosaic_layer) {
		setting->vsr_safa_support = 0;
		setting->vsr.vsr_top.vsr_en = 0;
	} else {
		setting->vsr_safa_support = glayer_info[layer->layer_id].vsr_safa_support;
	}
	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	vpp_filter = &cur_frame_par->vpp_filter;
	setting->frame_par = cur_frame_par;
	setting->id = layer->layer_id;
	setting->misc_reg_offt = layer->misc_reg_offt;
	/* enable pps as default */
	setting->sc_top_enable = true;
	setting->sc_h_enable = true;
	setting->sc_v_enable = true;
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12B))
		setting->last_line_fix = true;
	else
		setting->last_line_fix = false;

	if (cur_dev->display_module != S5_DISPLAY_MODULE) {
		src_w = cur_frame_par->video_input_w << cur_frame_par->supsc0_hori_ratio;
		src_h = cur_frame_par->video_input_h << cur_frame_par->supsc0_vert_ratio;
		dst_w = cur_frame_par->VPP_hsc_endp - cur_frame_par->VPP_hsc_startp + 1;
		dst_h = cur_frame_par->VPP_vsc_endp - cur_frame_par->VPP_vsc_startp + 1;
	} else {
		/* for s5 calc sr later */
		src_w = cur_frame_par->video_input_w;
		src_h = cur_frame_par->video_input_h;
		dst_w = (cur_frame_par->VPP_hsc_endp - cur_frame_par->VPP_hsc_startp + 1) >>
			cur_frame_par->supsc1_hori_ratio;
		dst_h = (cur_frame_par->VPP_vsc_endp - cur_frame_par->VPP_vsc_startp + 1) >>
			cur_frame_par->supsc1_vert_ratio;
	}
	if (setting->vsr_safa_support) {
		bool postsc_en = true;

		/* nr_pps_scaler, pps will do force postscaler, input size /2 */
		if (layer->nr_pps_h_scaler_rate)
			src_w = src_w / (layer->nr_pps_h_scaler_rate + 1);
		if (layer->nr_pps_v_scaler_rate)
			src_h = src_h / (layer->nr_pps_v_scaler_rate + 1);
		if ((vpp_filter->vpp_hsc_start_phase_step == 0x1000000 &&
			vpp_filter->vpp_vsc_start_phase_step == 0x1000000 &&
			src_w == dst_w &&
			src_h == dst_h &&
			!vpp_filter->vpp_pre_vsc_en &&
			!vpp_filter->vpp_pre_hsc_en) || layer->bypass_pps)
			setting->sc_top_enable = false;

		pre_w = vpp_filter->vpp_pre_hsc_en ? vpp_filter->vpp_pre_hsc_ratio == 0 ?
			src_w : (vpp_filter->vpp_pre_hsc_ratio == 1) ? ((src_w + 1) >> 1) :
			vpp_filter->vpp_pre_hsc_ratio == 2 ? ((src_w + 3) >> 2) :
			((src_w + 7) >> 3) : src_w;
		/*prev en limited by pre_hsize*/
		if (pre_w > (glayer_info[0].src_width_max / 2))
			vpp_filter->vpp_pre_vsc_en = 0;
		pre_h  = vpp_filter->vpp_pre_vsc_en ? (vpp_filter->vpp_pre_vsc_ratio == 0) ?
			src_h : (vpp_filter->vpp_pre_vsc_ratio == 1) ? ((src_h + 1) >> 1) :
			(vpp_filter->vpp_pre_vsc_ratio == 2) ? ((src_h + 3) >> 2) :
			((src_h + 7) >> 3) : src_h;
		if (vpp_filter->vpp_hsc_start_phase_step == 0x1000000 &&
			vpp_filter->vpp_vsc_start_phase_step == 0x1000000 &&
			pre_w == dst_w &&
			pre_h == dst_h)
			postsc_en = false;
		setting->vsr.layer_id = layer->layer_id;
		setting->vsr.vpp_index = layer->vpp_index;
		setting->vsr.vsr_top.hsize_in = src_w;
		setting->vsr.vsr_top.vsize_in = src_h;
		setting->vsr.vsr_top.hsize_out = dst_w;
		setting->vsr.vsr_top.vsize_out = dst_h;
		setting->vsr.vsr_top.vskip_cnt = cur_frame_par->vscale_skip_count;
		setting->vsr.vsr_top.is_interlaced = cur_frame_par->is_interlaced;
		/* todo for pc mode 444 other 422 */
		if (layer->dispbuf) {
			setting->vsr.vsr_top.input_422_en = 1;
			if (layer->dispbuf->type & VIDTYPE_RGB_444 ||
			    layer->dispbuf->type & VIDTYPE_VIU_444) {
				if ((layer->dispbuf->flag & VFRAME_FLAG_PC_MODE) ||
				    (layer->dispbuf->type & VIDTYPE_PIC) ||
				    (layer->dispbuf->type_ext & VIDTYPE_EXT_LUMA_ONLY))
					setting->vsr.vsr_top.input_422_en = 0;
			}
		}
		//for lc rmeter need postsc_en enable
		if (cur_dev->display_module == T6W_DISPLAY_MODULE)
			postsc_en = 1;
		/* safa scaler config */
		/* vsr top disable must bypass pps */
		setting->vsr.vsr_top.vsr_en = vsr_top_en ? true : setting->sc_top_enable;
		/* mosaic_mode, need to disable vsr scaler, keep vsr top enabled */
		if (layer->mosaic_mode) {
			//setting->vsr.vsr_top.vsr_en = 0;
			vpp_filter->vpp_pre_hsc_en = 0;
			vpp_filter->vpp_pre_vsc_en = 0;
			postsc_en = 0;
			vpp_filter->vpp_pre_hsc_ratio = 0;
			vpp_filter->vpp_pre_vsc_ratio = 0;
		}
		setting->vsr.vsr_safa.preh_en = vpp_filter->vpp_pre_hsc_en;
		setting->vsr.vsr_safa.prev_en = vpp_filter->vpp_pre_vsc_en;
		setting->vsr.vsr_safa.postsc_en = postsc_en;
		setting->vsr.vsr_safa.preh_ratio = vpp_filter->vpp_pre_hsc_ratio;
		setting->vsr.vsr_safa.prev_ratio = vpp_filter->vpp_pre_vsc_ratio;
		/* nr_pps_scaler, pps will do force postcaler, vsr precaler force disable */
		if (layer->nr_pps_h_scaler_rate) {
			setting->vsr.vsr_safa.preh_en = 0;
			setting->sc_h_enable = true;
		}
		if (layer->nr_pps_v_scaler_rate) {
			setting->vsr.vsr_safa.prev_en = 0;
			setting->sc_v_enable = true;
		}
		/* vsr safa non-linear */
		setting->vsr.vsr_safa.nonlinear_4region_en =
			vpp_filter->vpp_hsc_nonlinear_4region_en;
		setting->vsr.vsr_safa.vpp_hsc_r1 =
			cur_frame_par->VPP_hsc_linear_startp
			- cur_frame_par->VPP_hsc_startp;
		setting->vsr.vsr_safa.vpp_hsc_r2 =
			cur_frame_par->VPP_hsc_linear_endp
			- cur_frame_par->VPP_hsc_startp;
		setting->vsr.vsr_safa.vpp_hsc_r3 =
			cur_frame_par->VPP_hsc_endp
			- cur_frame_par->VPP_hsc_startp;
		setting->vsr.vsr_safa.vpp_hf_start_phase_step =
			vpp_filter->vpp_hf_start_phase_step;
		setting->vsr.vsr_safa.vpp_hf_start_phase_slope =
			vpp_filter->vpp_hf_start_phase_slope;
		setting->vsr.vsr_safa.vpp_hf_end_phase_slope =
			vpp_filter->vpp_hf_end_phase_slope;
		setting->vsr.vsr_safa.nonlinear_mode = vpp_filter->nonlinear_mode;
		/* 0:tv 4k 1:stb 2:tv 2k */
		if (!cur_dev->is_tv_panel)
			setting->vsr.vsr_safa.mode = 1;
		else if (glayer_info[0].src_width_max <= 2048)
			setting->vsr.vsr_safa.mode = 2;
		else
			setting->vsr.vsr_safa.mode = 0;

		if (debug_common_flag & DEBUG_FLAG_COMMON_SAFA)
			pr_info("safa_mode :%d, h/vsize_in:%d %d, h/vsize_out:%d %d\n",
				setting->vsr.vsr_safa.mode,
				setting->vsr.vsr_top.hsize_in,
				setting->vsr.vsr_top.vsize_in,
				setting->vsr.vsr_top.hsize_out,
				setting->vsr.vsr_top.vsize_out);

		/* pi config for inline_aisr */
		setting->vsr.vsr_pi.index = layer->layer_id;
		if (setting->vsr.vsr_top.input_422_en &&
			(aisr_en && !vpp_filter->vpp_hsc_nonlinear_4region_en))
			setting->vsr.vsr_pi.pi_en = true;
		else
			setting->vsr.vsr_pi.pi_en = false;
		if (setting->vsr.vsr_pi.pi_en) {
			setting->vsr.vsr_pi.hsize_in = src_w;
			setting->vsr.vsr_pi.vsize_in = src_h;
			setting->vsr.vsr_pi.hsize_out = dst_w;
			setting->vsr.vsr_pi.vsize_out = dst_h;
		}
	} else {
		if (vpp_filter->vpp_hsc_start_phase_step == 0x1000000 &&
		    vpp_filter->vpp_vsc_start_phase_step == 0x1000000 &&
		    vpp_filter->vpp_hsc_start_phase_step ==
		     vpp_filter->vpp_hf_start_phase_step &&
		    src_w == dst_w &&
		    src_h == dst_h &&
		    !vpp_filter->vpp_pre_vsc_en &&
		    !vpp_filter->vpp_pre_hsc_en &&
		    layer->bypass_pps &&
		    !glayer_info[layer->layer_id].ver_coef_adjust)
			setting->sc_top_enable = false;
	}
	setting->vinfo_width = info->width;
	setting->vinfo_height = info->height;

	return 0;
}

s32 config_vd_pps(struct video_layer_s *layer,
		  struct scaler_setting_s *setting,
		  const struct vinfo_s *info)
{
	config_vd_pps_internal(layer, setting, info, false);

	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame;
		struct video_layer_s *virtual_layer;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			if (!virtual_layer)
				return -1;
			config_vd_pps_internal(virtual_layer,
				&virtual_layer->sc_setting, info, true);
		}
	}
	return 0;
}

s32 config_vd_blend_mosaic(struct video_layer_s *layer,
			   struct blend_setting_s *setting)
{
	struct vpp_frame_par_s *cur_frame_par;
#ifdef CHECK_LATER
	u32 type = 0;
#endif
	int i, tmp_v;
	struct mosaic_frame_s *mosaic_frame;
	struct video_layer_s *virtual_layer;

	/* t6x mosaic hardware path: pps->preblend->postblend */
	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	setting->frame_par = cur_frame_par;
	setting->id = layer->layer_id;
	setting->misc_reg_offt = layer->misc_reg_offt;
	setting->layer_alpha = layer->layer_alpha;

	tmp_v = cur_frame_par->VPP_post_blend_vd_v_end_ + 1;
	setting->preblend_h_size =
		cur_frame_par->VPP_post_blend_h_size_ | (tmp_v << 16);
	setting->postblend_h_size = setting->preblend_h_size;

	setting->postblend_h_start = 0;
	setting->postblend_h_end = cur_frame_par->VPP_post_blend_vd_h_end_;
	setting->postblend_v_start = 0;
	setting->postblend_v_end = cur_frame_par->VPP_post_blend_vd_v_end_;

	for (i = 0; i < SLICE_NUM; i++) {
		mosaic_frame = get_mosaic_vframe_info(i);
		virtual_layer = &mosaic_frame->virtual_layer;
		if (!virtual_layer) {
			pr_err("%s, virtual_layer %d is NULL\n", __func__, i);
			return -1;
		}
		cur_frame_par = virtual_layer->cur_frame_par;

		setting = &virtual_layer->bld_setting;
		setting->preblend_h_start = cur_frame_par->VPP_hsc_startp;
		setting->preblend_h_end = cur_frame_par->VPP_hsc_endp;
		setting->preblend_v_start = cur_frame_par->VPP_vsc_startp;
		setting->preblend_v_end = cur_frame_par->VPP_vsc_endp;
	}
	return 0;
}

s32 config_vd_blend(struct video_layer_s *layer,
		    struct blend_setting_s *setting)
{
	struct vpp_frame_par_s *cur_frame_par;
	struct vframe_s *dispbuf = NULL;
	u32 x_lines, y_lines;
#ifdef CHECK_LATER
	u32 type = 0;
#endif
	u32 preblend_hsize = 0, preblend_vsize = 0;

	if (!layer || !layer->cur_frame_par || !setting)
		return -1;

	if (layer->mosaic_mode)
		return config_vd_blend_mosaic(layer, setting);

	if (layer->switch_vf && layer->vf_ext)
		dispbuf = layer->vf_ext;
	else
		dispbuf = layer->dispbuf;
	//cur_frame_par = layer->cur_frame_par;
	cur_frame_par = get_cur_frame_par(layer);
	setting->frame_par = cur_frame_par;
	setting->id = layer->layer_id;
	setting->misc_reg_offt = layer->misc_reg_offt;
	setting->layer_alpha = layer->layer_alpha;
	x_lines = layer->end_x_lines /
		(cur_frame_par->hscale_skip_count + 1);
	y_lines = layer->end_y_lines /
		(cur_frame_par->vscale_skip_count + 1);

	if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		if (!glayer_info[layer->layer_id].pps_support) {
			setting->postblend_h_start =
				cur_frame_par->VPP_hd_start_lines_;
			setting->postblend_h_end =
				cur_frame_par->VPP_hd_start_lines_ +
				cur_frame_par->video_input_w - 1;
			setting->postblend_v_start =
				cur_frame_par->VPP_vd_start_lines_;
			setting->postblend_v_end =
				cur_frame_par->VPP_vd_start_lines_ +
				cur_frame_par->video_input_h - 1;
		} else {
			setting->postblend_h_start =
				cur_frame_par->VPP_hsc_startp;
			setting->postblend_h_end =
				cur_frame_par->VPP_hsc_endp;
			setting->postblend_v_start =
				cur_frame_par->VPP_vsc_startp;
			setting->postblend_v_end =
				cur_frame_par->VPP_vsc_endp;
		}
		return 0;
	}

	// nr_pps_scaler, pps will do force postscaler
	//pps before preblend, preblend input size /2
	if (layer->nr_pps_h_scaler_rate)
		preblend_hsize = cur_frame_par->video_input_w /
		(layer->nr_pps_h_scaler_rate + 1);
	else
		preblend_hsize = cur_frame_par->video_input_w;
	if (layer->nr_pps_v_scaler_rate)
		preblend_vsize = cur_frame_par->video_input_h /
		(layer->nr_pps_v_scaler_rate + 1);
	else
		preblend_vsize = cur_frame_par->video_input_h;

	if (legacy_vpp) {
		setting->preblend_h_start = 0;
		setting->preblend_h_end = 4096;
	} else {
		setting->preblend_h_start = 0;
		setting->preblend_h_end = preblend_hsize - 1;
	}
	if (dispbuf && (dispbuf->type & VIDTYPE_MVC)) {
		setting->preblend_v_start =
			cur_frame_par->VPP_vd_start_lines_;
		setting->preblend_v_end = y_lines;
		setting->preblend_h_start =
			cur_frame_par->VPP_hd_start_lines_;
		setting->preblend_h_end =
			cur_frame_par->VPP_hd_end_lines_;
	}

	if (legacy_vpp) {
		if ((cur_frame_par->VPP_post_blend_vd_v_end_ -
		     cur_frame_par->VPP_post_blend_vd_v_start_ + 1)
		    > VPP_PREBLEND_VD_V_END_LIMIT) {
			setting->preblend_v_start =
				cur_frame_par->VPP_post_blend_vd_v_start_;
			setting->preblend_v_end =
				cur_frame_par->VPP_post_blend_vd_v_end_;
		} else {
			setting->preblend_v_start = 0;
			setting->preblend_v_end =
				VPP_PREBLEND_VD_V_END_LIMIT - 1;
		}
	} else {
		setting->preblend_v_start = 0;
		setting->preblend_v_end = preblend_vsize - 1;
	}

	setting->preblend_h_size = preblend_hsize;
	setting->postblend_h_size =
		cur_frame_par->VPP_post_blend_h_size_;

	/* no scaler, so only can use mif setting */
	if (!glayer_info[layer->layer_id].pps_support) {
		setting->postblend_h_start =
			cur_frame_par->VPP_hd_start_lines_;
		setting->postblend_h_end =
			cur_frame_par->VPP_hd_start_lines_ +
			cur_frame_par->video_input_w - 1;
		setting->postblend_v_start =
			cur_frame_par->VPP_vd_start_lines_;
		setting->postblend_v_end =
			cur_frame_par->VPP_vd_start_lines_ +
			cur_frame_par->video_input_h - 1;
	} else {
		const struct vinfo_s *vinfo = get_current_vinfo();

		/* FIXME: use sr output */
		setting->postblend_h_start =
			cur_frame_par->VPP_hsc_startp;
		setting->postblend_h_end =
			cur_frame_par->VPP_hsc_endp;
		if ((cur_dev->frm2fld_support && layer->layer_id == 0) &&
		    vinfo->field_height != vinfo->height) {
			int height = 0, h_start = 0, h_end = 0;

			height = (cur_frame_par->VPP_vsc_endp -
				  cur_frame_par->VPP_vsc_startp + 1) / 2;
			h_start = cur_frame_par->VPP_vsc_startp >> 1;
			h_end = h_start + height - 1;
			setting->postblend_v_start = h_start;
			setting->postblend_v_end = h_end;
		} else {
			setting->postblend_v_start =
				cur_frame_par->VPP_vsc_startp;
			setting->postblend_v_end =
				cur_frame_par->VPP_vsc_endp;
		}
	}

	if (!legacy_vpp) {
		u32 temp_h = preblend_vsize;

		temp_h <<= 16;
		setting->preblend_h_size |= temp_h;

		temp_h =
			cur_frame_par->VPP_post_blend_vd_v_end_ + 1;
		temp_h <<= 16;
		setting->postblend_h_size |= temp_h;
	}
#ifdef TV_3D_FUNCTION_OPEN
	if (setting->id == 0) {
		if (process_3d_type & MODE_3D_OUT_TB) {
			setting->preblend_h_start =
				cur_frame_par->VPP_hd_start_lines_;
			setting->preblend_h_end =
				cur_frame_par->VPP_hd_end_lines_;
			setting->preblend_v_start =
				cur_frame_par->VPP_vd_start_lines_;
			setting->preblend_v_end = y_lines >> 1;
		} else if (process_3d_type & MODE_3D_OUT_LR) {
			/* vd1 and vd2 do pre blend */
			setting->preblend_h_start =
				cur_frame_par->VPP_hd_start_lines_;
			setting->preblend_h_end = x_lines >> 1;
			setting->preblend_v_start =
				cur_frame_par->VPP_vd_start_lines_;
			setting->preblend_v_end =
				cur_frame_par->VPP_vd_end_lines_;
		}
	}
#endif
	/* FIXME: need remove this work around check for afbc */
#ifdef CHECK_LATER
	if (dispbuf)
		type = dispbuf->type;
	if (cur_frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;

	if (type & VIDTYPE_COMPRESS) {
		u32 v_phase;
		struct vppfilter_mode_s *vpp_filter =
			&cur_frame_par->vpp_filter;

		v_phase = vpp_filter->vpp_vsc_start_phase_step;
		v_phase *= (cur_frame_par->vscale_skip_count + 1);
		if (v_phase > 0x1000000 &&
		    glayer_info[setting->id].layer_top < 0) {
			if (cur_frame_par->VPP_vsc_endp > 0x6 &&
			    (cur_frame_par->VPP_vsc_endp < 0x250 ||
			     (cur_frame_par->VPP_vsc_endp <
			      cur_frame_par->VPP_post_blend_vd_v_end_ / 2))) {
				setting->postblend_v_end -= 6;
			}
		}
	}
#endif
	return 0;
}

void vd_blend_setting(struct video_layer_s *layer, struct blend_setting_s *setting)
{
	u32 misc_off = 0;
	u32 vd_size_mask = VPP_VD_SIZE_MASK;
	struct hw_vpp_blend_reg_s *vpp_blend_reg =
		&layer->vpp_blend_reg;
	u8 vpp_index = layer->vpp_index;

	if (!setting)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		vd_blend_setting_s5(layer, setting);
		return;
	}
	/* g12a change to 13 bits */
	if (!legacy_vpp)
		vd_size_mask = 0x1fff;

	if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		/* default video is background */
		/* forground setting */
		/* misc_off = 0x10; */
		cur_dev->rdma_func[vpp_index].rdma_wr
		(cur_dev->vout_blend_reg.vpu_vout_bld_src0_hpos,
		((setting->postblend_h_start & vd_size_mask)
		<< 0) |
		((setting->postblend_h_end & vd_size_mask)
		<< 16));

		cur_dev->rdma_func[vpp_index].rdma_wr
		(cur_dev->vout_blend_reg.vpu_vout_bld_src0_vpos,
		((setting->postblend_v_start & vd_size_mask)
		<< 0) |
		((setting->postblend_v_end & vd_size_mask)
		<< 16));
		return;
	}

	misc_off = setting->misc_reg_offt;
	/* preblend setting */
	if (layer->layer_id == 0) {
		if (layer->mosaic_mode) {
			int i;
			struct mosaic_frame_s *mosaic_frame;
			struct video_layer_s *virtual_layer;

			for (i = 0; i < SLICE_NUM; i++) {
				/* each mosaic position */
				mosaic_frame = get_mosaic_vframe_info(i);
				virtual_layer = &mosaic_frame->virtual_layer;
				struct blend_setting_s *setting;
				struct hw_vpp_blend_reg_s *vpp_blend_reg;

				if (!virtual_layer)
					return;
				vpp_blend_reg = &virtual_layer->vpp_blend_reg;
				setting = &virtual_layer->bld_setting;
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vpp_blend_reg->preblend_h_start_end,
					((setting->preblend_h_start & vd_size_mask)
					<< VPP_VD1_START_BIT) |
					((setting->preblend_h_end & vd_size_mask)
					<< VPP_VD1_END_BIT));

				cur_dev->rdma_func[vpp_index].rdma_wr
					(vpp_blend_reg->preblend_v_start_end,
					((setting->preblend_v_start & vd_size_mask)
					<< VPP_VD1_START_BIT) |
					((setting->preblend_v_end & vd_size_mask)
					<< VPP_VD1_END_BIT));
			}
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vpp_blend_reg->preblend_h_start_end,
				((setting->preblend_h_start & vd_size_mask)
				<< VPP_VD1_START_BIT) |
				((setting->preblend_h_end & vd_size_mask)
				<< VPP_VD1_END_BIT));

			cur_dev->rdma_func[vpp_index].rdma_wr
				(vpp_blend_reg->preblend_v_start_end,
				((setting->preblend_v_start & vd_size_mask)
				<< VPP_VD1_START_BIT) |
				((setting->preblend_v_end & vd_size_mask)
				<< VPP_VD1_END_BIT));
		}
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vpp_blend_reg->preblend_h_size,
			setting->preblend_h_size);

		if (!legacy_vpp)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_MISC1 + misc_off,
				setting->layer_alpha);
	}
	/* postblend setting */
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vpp_blend_reg->postblend_h_start_end,
		((setting->postblend_h_start & vd_size_mask)
		<< VPP_VD1_START_BIT) |
		((setting->postblend_h_end & vd_size_mask)
		<< VPP_VD1_END_BIT));

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vpp_blend_reg->postblend_v_start_end,
		((setting->postblend_v_start & vd_size_mask)
		<< VPP_VD1_START_BIT) |
		((setting->postblend_v_end & vd_size_mask)
		<< VPP_VD1_END_BIT));
}

void vd_set_dcu(u8 layer_id,
		struct video_layer_s *layer,
		struct vpp_frame_par_s *frame_par,
		struct vframe_s *vf)
{
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;

	if (layer_id == 0)
		vd1_set_dcu(layer, frame_par, vf);
	else
		vdx_set_dcu(layer, frame_par, vf);

	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame;
		struct video_layer_s *virtual_layer;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			if (!virtual_layer)
				return;
			vd1_set_dcu(virtual_layer,
				    virtual_layer->cur_frame_par,
				    mosaic_frame->vf);
		}
	}
}

static void disable_pps(void)
{
	struct hw_pps_reg_s *vd_pps_reg;

	vd_pps_reg = &vd_layer[0].pps_reg;
	cur_dev->rdma_func[0].rdma_wr_bits(vd_pps_reg->vd_sc_misc,
					   0, VPP_SC_TOP_EN_BIT,
					   VPP_SC_TOP_EN_WID);
}

void vd_scaler_setting(struct video_layer_s *layer,
		       struct scaler_setting_s *setting)
{
	u8 layer_id = 0;

	if (!setting || !setting->support)
		return;
	layer_id = layer->layer_id;
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;

	if (layer_id == 0) {
		if  (setting->vsr_safa_support) {
			set_vsr_scaler(&setting->vsr);
			vd1_postscaler_setting(layer, setting);
		} else {
			vd1_scaler_setting(layer, setting, 0);
		}
	} else {
		vdx_scaler_setting(layer, setting, 0);
	}

	if (cur_dev->mosaic_support) {
		if (layer->mosaic_mode) {
			int i;
			struct mosaic_frame_s *mosaic_frame;
			struct video_layer_s *virtual_layer;

			for (i = 0; i < SLICE_NUM; i++) {
				mosaic_frame = get_mosaic_vframe_info(i);
				virtual_layer = &mosaic_frame->virtual_layer;
				if (!virtual_layer)
					return;
				if (virtual_layer->layer_id == 0)
					vd1_scaler_setting(virtual_layer,
							   &virtual_layer->sc_setting, i);
				else
					vdx_scaler_setting(virtual_layer,
							   &virtual_layer->sc_setting, i);
			}
		} else {
			if (cur_dev->vd1_vsr_safa_support && layer_id == 0 &&
				!(layer->nr_pps_h_scaler_rate || layer->nr_pps_v_scaler_rate))
				disable_pps();
		}
	}
}

void vd_clip_setting(u8 vpp_index, u8 layer_id,
	struct clip_setting_s *setting, bool use_vcbus)
{
	if (setting->clip_done)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		vd_clip_setting_s5(vpp_index, layer_id, setting);
		setting->clip_done = true;
		return;
	} else if (cur_dev->display_module == C3_DISPLAY_MODULE &&
		cpu_after_eq(MESON_CPU_MAJOR_ID_C5)) {
		vdx_clip_setting_c5(layer_id, setting);
	} else {
		vdx_clip_setting(layer_id, setting, use_vcbus);
	}
	setting->clip_done = true;
}

void vpp_clip_setting(u8 vpp_index, struct clip_setting_s *setting)
{
	if (setting->clip_done)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		vpp_clip_setting_s5(vpp_index, setting);
		setting->clip_done = true;
		return;
	}
	if (cur_dev->display_module == C3_DISPLAY_MODULE &&
			video_is_after_meson_c5_cpu()) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPU_VOUT_CLIP_MISC0,
			setting->clip_max);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPU_VOUT_CLIP_MISC1,
			setting->clip_min);
		setting->clip_done = true;
	} else {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_CLIP_MISC0,
			setting->clip_max);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_CLIP_MISC1,
			setting->clip_min);
		setting->clip_done = true;
	}
}

void proc_vd_vsc_phase_per_vsync(struct video_layer_s *layer,
					 struct vpp_frame_par_s *frame_par,
					 struct vframe_s *vf)
{
	struct f2v_vphase_s *vphase;
	u32 misc_off, vin_type;
	struct vppfilter_mode_s *vpp_filter;
	struct hw_pps_reg_s *vd_pps_reg;
	u8 vpp_index;
	u8 layer_id = 0;
	u32 vd_vsc_phase_ctrl_val = 0;
	u32 slice = 1;
	int i = 0, use_pps_save = 0;
	struct vd_pps_reg_s *vd_pps_reg_s5;
	int layer_index = 0;

	if (!layer || !frame_par || !vf)
		return;
	if (layer->aisr_mif_setting.aisr_enable)
		return;
	layer_id = layer->layer_id;
	if (!glayer_info[layer_id].pps_support)
		return;

	vpp_filter = &frame_par->vpp_filter;
	misc_off = layer->misc_reg_offt;
	vin_type = vf->type & VIDTYPE_TYPEMASK;
	vpp_index = layer->vpp_index;
	/* safa has no interlace phase, used set_vd1_frm2fld_en */
	if (glayer_info[layer_id].vsr_safa_support)
		return;
	vd_pps_reg = &layer->pps_reg;
	slice = get_slice_num(layer_id);
	if (video_lcevc.vd2_vd1_shared_vf || layer->mosaic_mode)
		return;
	for (i = 0; i < slice; i++) {
		if (cur_dev->display_module == S5_DISPLAY_MODULE) {
			if (layer_id != 0) {
				layer_index = layer_id + SLICE_NUM - 1;
			} else {
				layer_index = i;
				use_pps_save = 1;
			}
			vd_pps_reg_s5 = &vd_proc_reg.vd_pps_reg[layer_index];
			memcpy(&vd_pps_reg, &vd_pps_reg_s5, sizeof(vd_pps_reg_s5));
		}
		/* vertical phase */
		vphase = &frame_par->VPP_vf_ini_phase_
			[vpp_phase_table[vin_type]
			[layer->vout_type]];
		if (vin_type == 0 && frame_par->vpp_vf_init_phase_load)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_vsc_init_phase,
				frame_par->VPP_vf_init_phase);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_pps_reg->vd_vsc_init_phase,
				((u32)(vphase->phase) << 8));
		if (vphase->repeat_skip >= 0) {
			/* skip lines */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				skip_tab[vphase->repeat_skip],
				VPP_PHASECTL_INIRCVNUMT_BIT,
				VPP_PHASECTL_INIRCVNUM_WID +
				VPP_PHASECTL_INIRPTNUM_WID);
			if (vin_type == 0 && frame_par->vpp_vf_rpt_num_load) {
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_vsc_phase_ctrl,
					frame_par->vpp_vf_rpt_num,
					VPP_PHASECTL_INIRPTNUMB_BIT,
					VPP_PHASECTL_INIRPTNUM_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_vsc_phase_ctrl,
					frame_par->vpp_vf_rpt_num,
					VPP_PHASECTL_INIRPTNUMT_BIT,
					VPP_PHASECTL_INIRPTNUM_WID);
			}
		} else {
			/* repeat first line */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(vd_pps_reg->vd_vsc_phase_ctrl,
				4,
				VPP_PHASECTL_INIRCVNUMT_BIT,
				VPP_PHASECTL_INIRCVNUM_WID);
			if (vin_type == 0 && frame_par->vpp_vf_rpt_num_load) {
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_vsc_phase_ctrl,
					frame_par->vpp_vf_rpt_num,
					VPP_PHASECTL_INIRPTNUMT_BIT,
					VPP_PHASECTL_INIRPTNUM_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_vsc_phase_ctrl,
					frame_par->vpp_vf_rpt_num,
					VPP_PHASECTL_INIRPTNUMB_BIT,
					VPP_PHASECTL_INIRPTNUM_WID);
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(vd_pps_reg->vd_vsc_phase_ctrl,
					1 - vphase->repeat_skip,
					VPP_PHASECTL_INIRPTNUMT_BIT,
					VPP_PHASECTL_INIRPTNUM_WID);
			}
		}
		if (use_pps_save) {
			vd_vsc_phase_ctrl_val = get_pps_data(i);
			vd_vsc_phase_ctrl_val &= ~0x6007f;
			if (vphase->repeat_skip >= 0) {
				/* skip lines */
				vd_vsc_phase_ctrl_val |=
					skip_tab[vphase->repeat_skip];
			} else {
				/* repeat first line */
				vd_vsc_phase_ctrl_val |=
					4 | (1 - vphase->repeat_skip) << 5;
			}
			vd_vsc_phase_ctrl_val |=
				(vpp_filter->vpp_vert_coeff[0] == 2) ? 1 : 0 << 17;
			save_pps_data(i, vd_vsc_phase_ctrl_val);
		}

		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_pps_reg->vd_vsc_phase_ctrl,
			(vpp_filter->vpp_vert_coeff[0] == 2) ? 1 : 0,
			VPP_PHASECTL_DOUBLELINE_BIT,
			VPP_PHASECTL_DOUBLELINE_WID);
	}
}

/*********************************************************
 * Vpp APIs
 *********************************************************/
/* set mute registers via rdma on next vsync */
void set_video_mute(u32 owner, bool on)
{
	if (on && (get_video_debug_flags() & DEBUG_FLAG_HDMI_DV_CRC))
		dump_stack();
	if (bypass_mute)
		return;

	set_video_mute_info(owner, 0, on, false);
}
EXPORT_SYMBOL(set_video_mute);

/* set mute registers via vcbus and rdma on next vsync */
void set_video_mute_vcbus(u32 owner, bool on)
{
	if (on && (get_video_debug_flags() & DEBUG_FLAG_HDMI_DV_CRC))
		dump_stack();
	if (bypass_mute)
		return;

	set_video_mute_info(owner, 0, on, true);
}
EXPORT_SYMBOL(set_video_mute_vcbus);

bool get_video_mute_val(u32 owner)
{
	return video_mute_array[0][owner];
}
EXPORT_SYMBOL(get_video_mute_val);

int get_video_mute(void)
{
	return video_mute_status[0];
}
EXPORT_SYMBOL(get_video_mute);

void set_videopip_mute(u32 owner, bool on)
{
	if (on && (get_video_debug_flags() & DEBUG_FLAG_HDMI_DV_CRC))
		dump_stack();
	if (bypass_mute)
		return;

	set_video_mute_info(owner, 1, on, false);
}
EXPORT_SYMBOL(set_videopip_mute);

void set_videopip_mute_vcbus(u32 owner, bool on)
{
	if (on && (get_video_debug_flags() & DEBUG_FLAG_HDMI_DV_CRC))
		dump_stack();
	if (bypass_mute)
		return;

	set_video_mute_info(owner, 1, on, true);
}
EXPORT_SYMBOL(set_videopip_mute_vcbus);

bool get_videopip_mute_val(u32 owner)
{
	return video_mute_array[1][owner];
}
EXPORT_SYMBOL(get_videopip_mute_val);

int get_videopip_mute(void)
{
	return video_mute_status[1];
}
EXPORT_SYMBOL(get_videopip_mute);

void set_output_mute(bool on)
{
	output_mute_on = on;
}
EXPORT_SYMBOL(set_output_mute);

int get_output_mute(void)
{
	return output_mute_status;
}
EXPORT_SYMBOL(get_output_mute);

void set_vdx_test_pattern(u32 index, bool on, u32 color)
{
	vdx_test_pattern_on[index] = on;
	vdx_color[index] = color;
	if (on)
		video_testpattern_status[index] = VIDEO_TESTPATTERN_OFF;
	else
		video_testpattern_status[index] = VIDEO_TESTPATTERN_ON;
}
EXPORT_SYMBOL(set_vdx_test_pattern);

void get_vdx_test_pattern(u32 index, bool *on, u32 *color)
{
	*on = vdx_test_pattern_on[index];
	*color = vdx_color[index];
}
EXPORT_SYMBOL(get_vdx_test_pattern);

void set_postblend_test_pattern(bool on, u32 color)
{
	postblend_test_pattern_on = on;
	postblend_color = color;
	if (on)
		postblend_testpattern_status = VIDEO_TESTPATTERN_OFF;
	else
		postblend_testpattern_status = VIDEO_TESTPATTERN_ON;
}
EXPORT_SYMBOL(set_postblend_test_pattern);

void get_postblend_test_pattern(bool *on, u32 *color)
{
	*on = postblend_test_pattern_on;
	*color = postblend_color;
}
EXPORT_SYMBOL(get_postblend_test_pattern);

static inline bool is_tv_panel(void)
{
	const struct vinfo_s *vinfo = get_current_vinfo();
	static bool tv_panel;

	/* for shutdown lcd disable case */
	if (!vinfo || vinfo->mode == VMODE_NULL ||
	    vinfo->mode == VMODE_INVALID)
		return tv_panel;

	/*panel*/
	if (!(vinfo->mode == VMODE_LCD ||
		vinfo->mode == VMODE_DUMMY_ENCP))
		//yuv
		tv_panel = false;
	else
		//rgb
		tv_panel = true;
	return tv_panel;
}

bool is_panel_output(void)
{
	return is_tv_panel();
}
EXPORT_SYMBOL(is_panel_output);

void rx_mute_vpp(u8 port_type)
{
	u32 black_val;

	if (port_type || bypass_mute)
		return;
	black_val = (0x0 << 20) | (0x200 << 10) | 0x200; /* YUV */
	video_mute_rgb[0][HDMI_RX_MUTE_SET] = 0;
	if (!cpu_after_eq(MESON_CPU_MAJOR_ID_T7) ||
		cur_dev->display_module == OLD_DISPLAY_MODULE) {
		/* vd1 hdr core after vd1 clip */
		if (vd_layer[0].dispbuf)
			if (vd_layer[0].dispbuf->type & VIDTYPE_RGB_444) {
				black_val = (0x0 << 20) | (0x0 << 10) | 0x0; /* RGB */
				video_mute_rgb[0][HDMI_RX_MUTE_SET] = 1;
			}
	}
	pr_info("call %s to mute video, rgb:%d\n", __func__,
		video_mute_rgb[0][HDMI_RX_MUTE_SET]);
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		rx_mute_vpp_s5(black_val);
	} else {
#ifdef ENABLE_DPSS_FRC
#ifdef CONFIG_AMLOGIC_MEDIA_DPSS
		rx_game_frc_notify(); //game memc need
#endif
#endif
		WRITE_VCBUS_REG(VPP_VD1_CLIP_MISC0, black_val);
		WRITE_VCBUS_REG(VPP_VD1_CLIP_MISC1, black_val);
	}
	video_mute_array[0][HDMI_RX_MUTE_SET] = true;
}
EXPORT_SYMBOL(rx_mute_vpp);

void rx_mute_videopip(void)
{
	u32 black_val;
	if (bypass_mute)
		return;
	black_val = (0x0 << 20) | (0x200 << 10) | 0x200; /* YUV */
	video_mute_rgb[1][HDMI_RX_MUTE_SET] = 0;
	if (!cpu_after_eq(MESON_CPU_MAJOR_ID_T7) ||
		cur_dev->display_module == OLD_DISPLAY_MODULE) {
		/* vd1 hdr core after vd1 clip */
		if (vd_layer[1].dispbuf)
			if (vd_layer[1].dispbuf->type & VIDTYPE_RGB_444) {
				black_val = (0x0 << 20) | (0x0 << 10) | 0x0; /* RGB */
				video_mute_rgb[1][HDMI_RX_MUTE_SET] = 1;
			}
	}
	pr_info("call %s to mute video, rgb:%d\n", __func__,
		video_mute_rgb[1][HDMI_RX_MUTE_SET]);

	pr_info("call %s to mute videopip\n", __func__);
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		rx_mute_videopip_s5(black_val);
	} else {
		WRITE_VCBUS_REG(VPP_VD2_CLIP_MISC0, black_val);
		WRITE_VCBUS_REG(VPP_VD2_CLIP_MISC1, black_val);
	}
	video_mute_array[1][HDMI_RX_MUTE_SET] = true;
}
EXPORT_SYMBOL(rx_mute_videopip);

int set_video_mute_info(u32 owner, u32 video_layer, bool on, bool use_vcbus)
{
	if (bypass_mute)
		return 0;
	if (owner >= MAX_VIDEO_MUTE_OWNER) {
		pr_info("Invalid owner id: %u\n", owner);
		return 0;
	}

	if (on) {
		if (video_mute_array[video_layer][owner])
			return -EINVAL;
		video_mute_array[video_layer][owner] = true;
		if (use_vcbus)
			video_mute_vcbus[video_layer][owner] = true;
		if (debug_flag & DEBUG_FLAG_BASIC_INFO)
			pr_info("%d mute vd%d, use_vcbus:%d\n", owner, video_layer, use_vcbus);
	} else {
		if (!video_mute_array[video_layer][owner])
			return -EINVAL;
		video_mute_array[video_layer][owner] = false;
		video_mute_vcbus[video_layer][owner] = false;
		if (debug_flag & DEBUG_FLAG_BASIC_INFO)
			pr_info("%d unmute vd%d\n", owner, video_layer);
	}
	return 0;
}

void get_video_mute_info(u32 video_layer)
{
	int i;
	static const char *const mute_owner[] = {
		"video_mute_set", "hdmi_rx_mute_set", "user_mute_set",
		"aml_dolby_mute_set", "drm_mute_set", "vpp_internal",
		"vc_mute_set", "path_sw_mute_set", "vdin_mute_set",
		"frc_mute_set", "tvafe_mute_set"
	};

	pr_info("video mute owner list:\n");
	for (i = 0; i < MAX_VIDEO_MUTE_OWNER; i++) {
		if (video_mute_array[video_layer][i])
			pr_info("%d:%s\n", i, mute_owner[i]);
	}
}

static void check_video_mute_state(u32 video_layer)
{
	int i;

	for (i = 0; i < MAX_VIDEO_MUTE_OWNER; i++) {
		if (video_mute_array[video_layer][i]) {
			video_mute_on[video_layer] = true;
			if (video_mute_vcbus[video_layer][i])
				video_mute_on_vcbus[video_layer] = true;
			if (vd_layer[video_layer].dispbuf) {
				int cur_mute_rgb = 0, next_mute_rgb = 0;

				cur_mute_rgb = video_mute_rgb[video_layer][i];
				next_mute_rgb =
					vd_layer[video_layer].cur_vf_type & VIDTYPE_RGB_444;

				/* if the color space changes
				 * reset video_mute_status[0] to trigger the mute again
				 */
				if (next_mute_rgb != cur_mute_rgb)
					video_mute_status[0] = VIDEO_MUTE_OFF;
				video_mute_rgb[video_layer][i] = next_mute_rgb;
			}
			return;
		}
	}
	video_mute_on[video_layer] = false;
}

static inline void mute_video(u8 layer_id, bool use_vcbus)
{
	u32 black_val;
	u8 vpp_index = vd_layer[layer_id].vpp_index;
	struct clip_setting_s setting;

	black_val = (0x0 << 20) | (0x200 << 10) | 0x200; /* YUV */
	setting.clip_done = false;
	setting.clip_max = black_val;
	setting.clip_min = black_val;

	if (!cpu_after_eq(MESON_CPU_MAJOR_ID_T7) ||
		cur_dev->display_module == OLD_DISPLAY_MODULE) {
		/* vd1 hdr core after vd1 clip */
		if (vd_layer[layer_id].dispbuf)
			if (vd_layer[layer_id].dispbuf->type & VIDTYPE_RGB_444) {
				black_val = (0x0 << 20) | (0x0 << 10) | 0x0; /* RGB */
				setting.clip_max = black_val;
				setting.clip_min = black_val;
			}
	}
	vd_clip_setting(vpp_index, layer_id, &setting, use_vcbus);
}

static inline void unmute_video(u8 layer_id)
{
	u8 vpp_index = vd_layer[layer_id].vpp_index;
	struct clip_setting_s setting;

	setting.clip_done = false;
	setting.clip_max = 0x3fffffff;
	setting.clip_min = 0x0;

	vd_clip_setting(vpp_index, layer_id, &setting, false);
}

void check_video_mute(void)
{
	check_video_mute_state(0);
	if (video_mute_on[0]) {
		if (video_mute_status[0] != VIDEO_MUTE_ON_VPP) {
			mute_video(0, video_mute_on_vcbus[0]);
			video_mute_on_vcbus[0] = false;
			if (is_aisr_enable(&vd_layer[0]))
				aisr_sr1_nn_enable_sync(false);
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s: VIDEO_MUTE_ON_VPP\n", __func__);
		}
		video_mute_status[0] = VIDEO_MUTE_ON_VPP;
	} else {
		if (video_mute_status[0] != VIDEO_MUTE_OFF) {
			unmute_video(0);
			if (is_aisr_enable(&vd_layer[0]))
				aisr_sr1_nn_enable_sync(true);
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s: VIDEO_MUTE_OFF\n", __func__);
		}
		video_mute_status[0] = VIDEO_MUTE_OFF;
	}
}

void check_videopip_mute(void)
{
	check_video_mute_state(1);
	if (video_mute_on[1]) {
		if (video_mute_status[1] != VIDEO_MUTE_ON_VPP) {
			mute_video(1, false);
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s: VIDEOPIP_MUTE_ON_VPP\n", __func__);
		}
		video_mute_status[1] = VIDEO_MUTE_ON_VPP;
	} else {
		if (video_mute_status[1] != VIDEO_MUTE_OFF) {
			unmute_video(1);
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s: VIDEOPIP_MUTE_OFF vpp\n", __func__);
		}
		video_mute_status[1] = VIDEO_MUTE_OFF;
	}
}

void rx_mute_dual_video_rdma(int vdin0_mute, int vdin1_mute)
{
	struct vframe_s *dispbuf0 = NULL;
	struct vframe_s *dispbuf1 = NULL;
	static int vdin0_use_layer; /* bit0:VD1 bit1:VD2 */
	static int vdin1_use_layer; /* bit0:VD1 bit1:VD2 */

	dispbuf0 = get_dispbuf(0);
	dispbuf1 = get_dispbuf(1);

	if (bypass_mute)
		return;
	if (vdin0_mute == E_RX_MUTE) {
		if (dispbuf0 && dispbuf0->vdin_channel_id == CHANNEL_VDIN0 &&
			vf_source_from_vdin(dispbuf0)) {
			video_mute_array[0][HDMI_RX_MUTE_SET] = true;
			vdin0_use_layer |= BIT(0);
		}
		if (dispbuf1 && dispbuf1->vdin_channel_id == CHANNEL_VDIN0 &&
			vf_source_from_vdin(dispbuf1)) {
			video_mute_array[1][HDMI_RX_MUTE_SET] = true;
			vdin0_use_layer |= BIT(1);
		}
	} else if (vdin0_mute == E_RX_UNMUTE) {
		if (vdin0_use_layer & BIT(0)) {
			video_mute_array[0][HDMI_RX_MUTE_SET] = false;
			vdin0_use_layer &= ~BIT(0);
		}
		if (vdin0_use_layer & BIT(1)) {
			video_mute_array[1][HDMI_RX_MUTE_SET] = false;
			vdin0_use_layer &= ~BIT(1);
		}
	}

	if (vdin1_mute == E_RX_MUTE) {
		if (dispbuf0 && dispbuf0->vdin_channel_id == CHANNEL_VDIN1 &&
			vf_source_from_vdin(dispbuf0)) {
			video_mute_array[0][HDMI_RX_MUTE_SET] = true;
			vdin1_use_layer |= BIT(0);
		}
		if (dispbuf1 && dispbuf1->vdin_channel_id == CHANNEL_VDIN1 &&
			vf_source_from_vdin(dispbuf1)) {
			video_mute_array[1][HDMI_RX_MUTE_SET] = true;
			vdin1_use_layer |= BIT(1);
		}
	} else if (vdin1_mute == E_RX_UNMUTE) {
		if (vdin1_use_layer & BIT(0)) {
			video_mute_array[0][HDMI_RX_MUTE_SET] = false;
			vdin1_use_layer &= ~BIT(0);
		}
		if (vdin1_use_layer & BIT(1)) {
			video_mute_array[1][HDMI_RX_MUTE_SET] = false;
			vdin1_use_layer &= ~BIT(1);
		}
	}
}
EXPORT_SYMBOL(rx_mute_dual_video_rdma);

void rx_mute_dual_video_vcbus(int vdin0_mute, int vdin1_mute)
{
	struct vframe_s *dispbuf0 = NULL;
	struct vframe_s *dispbuf1 = NULL;
	static int vdin0_use_layer; /* bit0:VD1 bit1:VD2 */
	static int vdin1_use_layer; /* bit0:VD1 bit1:VD2 */

	if (bypass_mute)
		return;
	dispbuf0 = get_dispbuf(0);
	dispbuf1 = get_dispbuf(1);
	if (vdin0_mute == E_RX_MUTE) {
		if (dispbuf0 && dispbuf0->vdin_channel_id == CHANNEL_VDIN0 &&
			vf_source_from_vdin(dispbuf0)) {
			rx_mute_vpp(0);
			vdin0_use_layer |= BIT(0);
		}
		if (dispbuf1 && dispbuf1->vdin_channel_id == CHANNEL_VDIN0 &&
			vf_source_from_vdin(dispbuf1)) {
			rx_mute_videopip();
			vdin0_use_layer |= BIT(1);
		}
	} else if (vdin0_mute == E_RX_UNMUTE) {
		if (vdin0_use_layer & BIT(0)) {
			video_mute_array[0][HDMI_RX_MUTE_SET] = false;
			vdin0_use_layer &= ~BIT(0);
		}
		if (vdin0_use_layer & BIT(1)) {
			video_mute_array[1][HDMI_RX_MUTE_SET] = false;
			vdin0_use_layer &= ~BIT(1);
		}
	}

	if (vdin1_mute == E_RX_MUTE) {
		if (dispbuf0 && dispbuf0->vdin_channel_id == CHANNEL_VDIN1 &&
			vf_source_from_vdin(dispbuf0)) {
			rx_mute_vpp(0);
			vdin1_use_layer |= BIT(0);
		}
		if (dispbuf1 && dispbuf1->vdin_channel_id == CHANNEL_VDIN1 &&
			vf_source_from_vdin(dispbuf1)) {
			rx_mute_videopip();
			vdin1_use_layer |= BIT(1);
		}
	} else if (vdin1_mute == E_RX_UNMUTE) {
		if (vdin1_use_layer & BIT(0)) {
			video_mute_array[0][HDMI_RX_MUTE_SET] = false;
			vdin1_use_layer &= ~BIT(0);
		}
		if (vdin1_use_layer & BIT(1)) {
			video_mute_array[1][HDMI_RX_MUTE_SET] = false;
			vdin1_use_layer &= ~BIT(1);
		}
	}
}
EXPORT_SYMBOL(rx_mute_dual_video_vcbus);

/* for s6 lcd output mute */
void mute_output_vcbus(void)
{
	u32 black_val;

	if (is_tv_panel())
		black_val = (0x0 << 20) | (0x0 << 10) | 0;
	else
		black_val = (0x0 << 20) | (0x200 << 10) | 0x200; /* YUV */

	WRITE_VCBUS_REG(VPP_CLIP_MISC0,
		black_val);
	WRITE_VCBUS_REG(VPP_CLIP_MISC1,
		black_val);
	output_mute_status = VIDEO_MUTE_ON_VPP;
}
EXPORT_SYMBOL(mute_output_vcbus);

static void mute_video_vcbus(void)
{
	u32 black_val;

	black_val = (0x0 << 20) | (0x200 << 10) | 0x200; /* YUV */
	if (!cpu_after_eq(MESON_CPU_MAJOR_ID_T7) ||
		cur_dev->display_module == OLD_DISPLAY_MODULE) {
		/* vd1 hdr core after vd1 clip */
		if (vd_layer[0].dispbuf)
			if (vd_layer[0].dispbuf->type & VIDTYPE_RGB_444)
				black_val = (0x0 << 20) | (0x0 << 10) | 0x0; /* RGB */
	}
	WRITE_VCBUS_REG(VPP_VD1_CLIP_MISC0, black_val);
	WRITE_VCBUS_REG(VPP_VD1_CLIP_MISC1, black_val);
	video_mute_status[0] = VIDEO_MUTE_ON_VPP;
}

static inline void mute_output(void)
{
	u32 black_val;
	u8 vpp_index = VPP0;
	struct clip_setting_s setting;

	if (is_tv_panel())
		black_val = (0x0 << 20) | (0x0 << 10) | 0;
	else
		black_val = (0x0 << 20) | (0x200 << 10) | 0x200; /* YUV */

	setting.clip_done = false;
	setting.clip_max = black_val;
	setting.clip_min = black_val;
	vpp_clip_setting(vpp_index, &setting);
}

static inline void unmute_output(void)
{
	u8 vpp_index = VPP0;
	struct clip_setting_s setting;

	setting.clip_done = false;
	setting.clip_max = 0x3fffffff;
	setting.clip_min = 0x0;

	vpp_clip_setting(vpp_index, &setting);
}

static void check_output_mute(void)
{
	if (output_mute_on) {
		if (!is_tv_panel() && is_amdv_on()) {
			/* core 3 black */
			if (output_mute_status != VIDEO_MUTE_ON_DV) {
				amdv_set_toggle_flag(1);
				if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("%s: DOLBY VIDEO_MUTE_ON_DV\n", __func__);
			}
			output_mute_status = VIDEO_MUTE_ON_DV;
		} else {
			if (output_mute_status != VIDEO_MUTE_ON_VPP) {
				/* vpp black */
				mute_output();
				pr_info("%s: VPP OUTPUT_MUTE_ON\n", __func__);
			}
			output_mute_status = VIDEO_MUTE_ON_VPP;
		}
	} else {
		if (!is_tv_panel() && is_amdv_on()) {
			if (output_mute_status != VIDEO_MUTE_OFF) {
				amdv_set_toggle_flag(2);
				if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("%s: DOLBY VIDEO_MUTE_OFF\n", __func__);
			}
			output_mute_status = VIDEO_MUTE_OFF;
		} else {
			if (output_mute_status != VIDEO_MUTE_OFF) {
				unmute_output();
				pr_info("%s: VPP OUTPUT_MUTE_OFF\n", __func__);
			}
			output_mute_status = VIDEO_MUTE_OFF;
		}
	}
}

static inline void vdx_test_pattern_output(u32 index, u32 on, u32 color)
{
	u8 vpp_index = vd_layer[index].vpp_index;
	u32 vdx_clip_misc0, vdx_clip_misc1;
	struct clip_setting_s setting;

	switch (index) {
	case 0:
		if (vd1_vd2_mux) {
			vdx_clip_misc0 = viu_misc_reg.vd2_clip_misc0;
			vdx_clip_misc1 = viu_misc_reg.vd2_clip_misc1;
		} else {
			vdx_clip_misc0 = viu_misc_reg.vd1_clip_misc0;
			vdx_clip_misc1 = viu_misc_reg.vd1_clip_misc1;
		}
		break;
	case 1:
		vdx_clip_misc0 = viu_misc_reg.vd2_clip_misc0;
		vdx_clip_misc1 = viu_misc_reg.vd2_clip_misc1;
		break;
	case 2:
		vdx_clip_misc0 = viu_misc_reg.vd3_clip_misc0;
		vdx_clip_misc1 = viu_misc_reg.vd3_clip_misc1;
		break;
	default:
		return;
	}
	if (on) {
		if (/*!is_tv_panel() ||*/
			((!cpu_after_eq(MESON_CPU_MAJOR_ID_T7) ||
			cur_dev->display_module == OLD_DISPLAY_MODULE) &&
			vd_layer[0].dispbuf &&
			(vd_layer[0].dispbuf->type & VIDTYPE_RGB_444))) {
		/* vd1 hdr core after vd1 clip */
			u32 R, G, B;

			R = (color & 0xff0000) >> 16;
			G = (color & 0xff00) >> 8;
			B = color & 0xff;
			pr_info("R=%x, G=%x, B=%x\n", R, G, B);
			color = (R << 22) | (G << 12) | (B << 2);
		} else {
			u32 Y, U, V;
			int R, G, B;

			R = ((color & 0xff0000) >> 16);
			G = ((color & 0xff00) >> 8);
			B = (color & 0xff);
			Y = 257 * R / 1000 +
				504 * G / 1000 +
				98 * B / 1000 + 16;
			V = 439 * R / 1000 -
				368 * G / 1000 -
				71 * B / 1000 + 128;
			U = -148 * R / 1000 -
				291 * G / 1000 +
				439 * B / 1000 + 128;
			pr_info("Y=%x, U=%x, V=%x\n", Y, U, V);
			color = (Y << 22) | (U << 12) | V << 2; /* YUV */
		}
		setting.clip_done = false;
		setting.clip_min = color;
		setting.clip_max = color;
		vd_clip_setting(vpp_index, index, &setting, false);
	} else {
		setting.clip_done = false;
		setting.clip_min = 0;
		setting.clip_max = 0x3fffffff;
		vd_clip_setting(vpp_index, index, &setting, false);
	}
}

static void check_video_pattern_output(void)
{
	int index;

	for (index = 0; index < MAX_VD_LAYER; index++) {
		if (vdx_test_pattern_on[index]) {
			if (video_testpattern_status[index] != VIDEO_TESTPATTERN_ON) {
				vdx_test_pattern_output(index, 1, vdx_color[index]);
				if (debug_flag & DEBUG_FLAG_BASIC_INFO)
					pr_info("%s: VD%d TESTPATTERN ON\n", __func__, index);
			}
			video_testpattern_status[index] = VIDEO_TESTPATTERN_ON;
		} else {
			if (video_testpattern_status[index] != VIDEO_TESTPATTERN_OFF) {
				vdx_test_pattern_output(index, 0, vdx_color[index]);
				if (debug_flag & DEBUG_FLAG_BASIC_INFO)
					pr_info("%s: VD%d TESTPATTERN OFF\n", __func__, index);
			}
			video_testpattern_status[index] = VIDEO_TESTPATTERN_OFF;
		}
	}
}

static inline void postblend_test_pattern_output(u32 on, u32 color)
{
	u8 vpp_index = VPP0;
	static u32 blend_din_en_save;
	struct clip_setting_s setting;

	if (on) {
		if (is_tv_panel()) {
			u32 R, G, B;

			R = (color & 0xff0000) >> 16;
			G = (color & 0xff00) >> 8;
			B = color & 0xff;
			pr_info("R=%x, G=%x, B=%x\n", R, G, B);
			color = (R << 22) | (G << 12) | (B << 2);
		} else {
			u32 Y, U, V;
			int R, G, B;

			R = ((color & 0xff0000) >> 16);
			G = ((color & 0xff00) >> 8);
			B = (color & 0xff);
			Y = 257 * R / 1000 +
				504 * G / 1000 +
				98 * B / 1000 + 16;
			V = 439 * R / 1000 -
				368 * G / 1000 -
				71 * B / 1000 + 128;
			U = -148 * R / 1000 -
				291 * G / 1000 +
				439 * B / 1000 + 128;
			pr_info("Y=%x, U=%x, V=%x\n", Y, U, V);
			color = (Y << 22) | (U << 12) | V << 2; /* YUV */
		}

		if (cur_dev->display_module == C3_DISPLAY_MODULE &&
			!cpu_after_eq(MESON_CPU_MAJOR_ID_C5)) {
			blend_din_en_save = READ_VCBUS_REG(VPU_VOUT_BLEND_CTRL);
			WRITE_VCBUS_REG(VPU_VOUT_BLEND_DUMDATA, color);
			WRITE_VCBUS_REG(VPU_VOUT_BLEND_CTRL, 0x7);
		} else {
			setting.clip_done = false;
			setting.clip_max = color;
			setting.clip_min = color;
			vpp_clip_setting(vpp_index, &setting);
		}
	} else {
		if (cur_dev->display_module == C3_DISPLAY_MODULE) {
			WRITE_VCBUS_REG(VPU_VOUT_BLEND_DUMDATA, 0x0);
			WRITE_VCBUS_REG(VPU_VOUT_BLEND_CTRL,
				blend_din_en_save);
		} else {
			setting.clip_done = false;
			setting.clip_max = 0x3fffffff;
			setting.clip_min = 0x0;
			vpp_clip_setting(vpp_index, &setting);
		}
	}
}

static void check_postblend_pattern_output(void)
{
	if (postblend_test_pattern_on) {
		if (postblend_testpattern_status != VIDEO_TESTPATTERN_ON) {
			postblend_test_pattern_output(1, postblend_color);
			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s: VPP TESTPATTERN ON\n", __func__);
		}
		postblend_testpattern_status = VIDEO_TESTPATTERN_ON;
	} else {
		if (postblend_testpattern_status != VIDEO_TESTPATTERN_OFF) {
			postblend_test_pattern_output(0, postblend_color);
			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s: VPP TESTPATTERN OFF\n", __func__);
		}
		postblend_testpattern_status = VIDEO_TESTPATTERN_OFF;
	}
}

static int vpp_zorder_check(void)
{
	int force_flush = 0;
	u32 layer0_sel = 0; /* vd1 */
	u32 layer1_sel = 1; /* vd2 */

	if (legacy_vpp)
		return 0;

	if (glayer_info[1].zorder < glayer_info[0].zorder) {
		layer0_sel = 1;
		layer1_sel = 0;
		if (glayer_info[0].zorder >= reference_zorder &&
		    glayer_info[1].zorder < reference_zorder)
			layer0_sel++;
	} else {
		layer0_sel = 0;
		layer1_sel = 1;
		if (glayer_info[1].zorder >= reference_zorder &&
		    glayer_info[0].zorder < reference_zorder)
			layer1_sel++;
	}
	if (glayer_info[0].zorder >= reference_zorder &&
	    glayer_info[1].zorder >= reference_zorder) {
		if (vd_layer[0].enabled && vd_layer[1].enabled) {
			if (glayer_info[1].zorder < glayer_info[0].zorder) {
				layer0_sel = 1;
				layer1_sel = 0;
			} else {
				layer0_sel = 0;
				layer1_sel = 1;
			}
		} else if (vd_layer[0].enabled) {
			layer0_sel = 2;
			layer1_sel = 0;
		} else if (vd_layer[1].enabled) {
			layer0_sel = 0;
			layer1_sel = 2;
		}
	}

	glayer_info[0].cur_sel_port = layer0_sel;
	glayer_info[1].cur_sel_port = layer1_sel;

	if (glayer_info[0].cur_sel_port != glayer_info[0].last_sel_port ||
	    glayer_info[1].cur_sel_port != glayer_info[1].last_sel_port) {
		force_flush = 1;
		glayer_info[0].last_sel_port = glayer_info[0].cur_sel_port;
		glayer_info[1].last_sel_port = glayer_info[1].cur_sel_port;
	}
	return force_flush;
}

static bool vout_change_check(const struct vinfo_s *vinfo)
{
	bool ret;
	static u32 field_height_save, height_save, width_save;

	if (field_height_save != vinfo->field_height ||
		width_save != vinfo->width ||
		height_save != vinfo->height)
		ret = true;
	else
		ret = false;
	if (ret)
		pr_info("vout changed: %dx%d->%dx%d\n",
			width_save, field_height_save,
			vinfo->width, vinfo->field_height);
	width_save = vinfo->width;
	height_save = vinfo->height;
	field_height_save = vinfo->field_height;
	return ret;
}

#ifndef CONFIG_AMLOGIC_C3_REMOVE
static int video_alpha_check_t7(void)
{
	int i;
	int ret = 0;

	for (i = 0; i < MAX_VD_LAYER; i++) {
		if (layer_alpha_save[i] != vd_layer[i].layer_alpha)
			ret++;
		layer_alpha_save[i] = vd_layer[i].layer_alpha;
	}

	return ret;
}

static int vpp_zorder_check_t7(void)
{
	int i = 0;
	int force_flush = 0;
	u8 layer_sel[3] = {0, 1, 2};
	u8 overlay_cnt = 0;
	u8 max_port_id = 2;

	if (legacy_vpp)
		return 0;

	if (glayer_info[2].zorder < glayer_info[1].zorder) {
		/* layer2 = 1, layer1 = 2, layer0 = 0 */
		layer_sel[2]--;
		layer_sel[1]++;
		max_port_id = 1;
		if (glayer_info[2].zorder < glayer_info[0].zorder) {
			/* layer2 = 0, layer1 = 2, layer0 = 1 */
			layer_sel[0]++;
			layer_sel[2]--;
			if (glayer_info[1].zorder < glayer_info[0].zorder) {
				/* layer2 = 0, layer1 = 1, layer0 = 2 */
				layer_sel[0]++;
				layer_sel[1]--;
				max_port_id = 0;
			}
		}
	} else {
		/* layer2 = 2, layer1 = 1, layer0 = 0 */
		if (glayer_info[1].zorder < glayer_info[0].zorder) {
			/* layer2 = 2, layer1 = 0, layer0 = 1 */
			layer_sel[0]++;
			layer_sel[1]--;
			if (glayer_info[2].zorder < glayer_info[0].zorder) {
				/* layer2 = 1, layer1 = 0, layer0 = 2 */
				layer_sel[0]++;
				layer_sel[2]--;
				max_port_id = 0;
			}
		}
	}

	if (glayer_info[0].zorder >= reference_zorder)
		overlay_cnt++;
	if (glayer_info[1].zorder >= reference_zorder)
		overlay_cnt++;
	if (glayer_info[2].zorder >= reference_zorder)
		overlay_cnt++;

	if (overlay_cnt == 1)
		layer_sel[max_port_id]++;
	/* (overlay_cnt > 1 || overlay_cnt == 0) */

	/* TODO */
#ifdef vd3_zorder
	if (glayer_info[0].zorder >= reference_zorder &&
	    glayer_info[1].zorder >= reference_zorder) {
		if (vd_layer[0].enabled && vd_layer[1].enabled) {
			if (glayer_info[1].zorder < glayer_info[0].zorder) {
				layer0_sel = 1;
				layer1_sel = 0;
			} else {
				layer0_sel = 0;
				layer1_sel = 1;
			}
		} else if (vd_layer[0].enabled) {
			layer0_sel = 2;
			layer1_sel = 0;
		} else if (vd_layer[1].enabled) {
			layer0_sel = 0;
			layer1_sel = 2;
		}
	}
#endif
	if (cur_dev->max_vd_layers == 2 && two_layer_alpha_ctrl) {
		for (i = 0; i < MAX_VD_LAYER; i++) {
			if (overlay_cnt && i == max_port_id)
				continue;
			if (layer_sel[i] < 2)
				layer_sel[i]++;
		}
	}
	glayer_info[0].cur_sel_port = layer_sel[0];
	glayer_info[1].cur_sel_port = layer_sel[1];
	glayer_info[2].cur_sel_port = layer_sel[2];

	if (glayer_info[0].cur_sel_port != glayer_info[0].last_sel_port ||
	    glayer_info[1].cur_sel_port != glayer_info[1].last_sel_port ||
	    glayer_info[2].cur_sel_port != glayer_info[2].last_sel_port) {
		force_flush = 1;
		if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO) {
			pr_info("two_layer_alpha_ctrl:%d overlay_cnt:%d max_port_id:%d\n",
				two_layer_alpha_ctrl,
				overlay_cnt,
				max_port_id);
			pr_info("vd1/vd2/vd3 glayer_info.zorder: %d %d %d\n",
				glayer_info[0].zorder,
				glayer_info[1].zorder,
				glayer_info[2].zorder);
			pr_info("vd1/vd2/vd3 glayer_info.cur_sel_port: %d %d %d\n",
				glayer_info[0].cur_sel_port,
				glayer_info[1].cur_sel_port,
				glayer_info[2].cur_sel_port);
		}
		glayer_info[0].last_sel_port = glayer_info[0].cur_sel_port;
		glayer_info[1].last_sel_port = glayer_info[1].cur_sel_port;
		glayer_info[2].last_sel_port = glayer_info[2].cur_sel_port;
	}
	return force_flush;
}
#endif

static void post_blend_dummy_data_update(u32 vpp_index)
{
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	u32 bg_color;

	if (vd_layer[0].enabled)
		bg_color = vd_layer[0].video_en_bg_color;
	else
		bg_color = vd_layer[0].video_dis_bg_color;

	/* for channel background setting
	 * no auto flag, return
	 */
	if (!(bg_color & VIDEO_AUTO_POST_BLEND_DUMMY))
		return;

	if (!legacy_vpp) {
		rdma_wr(VPP_POST_BLEND_BLEND_DUMMY_DATA, bg_color & 0x00ffffff);
		rdma_wr(VPP_POST_BLEND_DUMMY_ALPHA,
			vd_layer[0].dummy_alpha);
		if (vpp_index == 1) {
			rdma_wr(VPP1_BLEND_BLEND_DUMMY_DATA, bg_color & 0x00ffffff);
			rdma_wr(VPP1_BLEND_DUMMY_ALPHA,
				vd_layer[0].dummy_alpha);
		}
		if (vpp_index == 2) {
			rdma_wr(VPP2_BLEND_BLEND_DUMMY_DATA, bg_color & 0x00ffffff);
			rdma_wr(VPP2_BLEND_DUMMY_ALPHA,
				vd_layer[0].dummy_alpha);
		}
	} else {
		rdma_wr(VPP_DUMMY_DATA1, bg_color & 0x00ffffff);
	}
}

void vppx_vdx_mux_set(void)
{
	u32 vd_path_msic_ctrl;

	vd_path_msic_ctrl =
		READ_VCBUS_REG(viu_misc_reg.vd_path_misc_ctrl);
	/* remove vpp0 */
	vd_path_msic_ctrl &= 0xfffff00f;
	/* set vd2 vpp1 */
	vd_path_msic_ctrl |= 2 << 12;
	/* set vd3 vpp2 */
	vd_path_msic_ctrl &= 0xfffff0ff;
	vd_path_msic_ctrl |= 3 << 16;
	WRITE_VCBUS_REG(viu_misc_reg.vd_path_misc_ctrl,
		vd_path_msic_ctrl);
}

#ifndef CONFIG_AMLOGIC_C3_REMOVE
void vpp_blend_update_t7(const struct vinfo_s *vinfo)
{
	static u32 t7_vd1_enabled, vpp_misc_set_save;
	static u32 total_vd_status, total_vd_status_save;
	u32 vpp_misc_save, vpp_misc_set, mode = 0;
	u32 vpp_off = cur_dev->vpp_off;
	int video1_off_req = 0;
	int video2_off_req = 0;
	int video3_off_req = 0;
	static int video1_on_req;
	unsigned long flags;
	struct vpp_frame_par_s *vd1_frame_par =
		vd_layer[0].cur_frame_par;
	bool force_flush = false;
	int i;
	u8 vpp_index = VPP0;

	if (vd_layer[0].enable_3d_mode == mode_3d_mvc_enable)
		mode |= COMPOSE_MODE_3D;
	else if (is_amdv_on() && last_el_status)
		mode |= COMPOSE_MODE_DV;
	if (bypass_cm)
		mode |= COMPOSE_MODE_BYPASS_CM;

	vpp_misc_save = READ_VCBUS_REG(VPP_MISC + vpp_off);

	vpp_misc_set = vpp_misc_save;
	if (is_amdv_on() && !is_tv_panel())
		vpp_misc_set &= ~VPP_CM_ENABLE;
	else if (mode & COMPOSE_MODE_BYPASS_CM)
		vpp_misc_set &= ~VPP_CM_ENABLE;
	else
		vpp_misc_set |= VPP_CM_ENABLE;

	for (i = 0; i < MAX_VD_LAYERS; i++) {
		vd_layer[i].pre_blend_en = 0;
		vd_layer[i].post_blend_en = 0;
	}
	if (likely(vd_layer[0].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
		/* state change for video layer enable/disable */
		spin_lock_irqsave(&video_onoff_lock, flags);
		if (vd_layer[0].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
			/*
			 * the video layer is enabled one vsync later,assumming
			 * all registers are ready from RDMA.
			 */
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_ON_PENDING) {
			vd_layer[0].pre_blend_en = 1;
			vd_layer[0].post_blend_en = 1;
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[0].onoff_time = jiffies_to_msecs(jiffies);
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncEnableVideoLayer\n");
#ifdef CONFIG_AMLOGIC_VPU
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER1_CHANGED;
#endif
			video1_on_req = 1;
			force_flush = true;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_OFF_REQ) {
			vd_layer[0].pre_blend_en = 0;
			vd_layer[0].post_blend_en = 0;
			if (mode & COMPOSE_MODE_3D)
				vd_layer[1].pre_blend_en = 0;
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[0].onoff_time = jiffies_to_msecs(jiffies);
			if (video_lcevc.vd2_vd1_shared_vf) {
				vd_layer[1].disable_video = vd_layer[0].disable_video;
				vd_layer[1].global_output = vd_layer[0].global_output;
			}
#ifdef CONFIG_AMLOGIC_VPU
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER1_CHANGED;
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
			fgrain_stop(&vd_layer[0], vd_layer[0].vpp_index);
#endif
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncDisableVideoLayer\n");
			video1_off_req = 1;
			force_flush = true;
		}
		spin_unlock_irqrestore(&video_onoff_lock, flags);
	} else if (vd_layer[0].enabled) {
		vd_layer[0].pre_blend_en = 1;
		vd_layer[0].post_blend_en = 1;
	}

	if (vd_layer[1].vpp_index == VPP0) {
		if (likely(vd_layer[1].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer2 enable/disable */
			spin_lock_irqsave(&video2_onoff_lock, flags);
			if (vd_layer[1].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 2
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer[1].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (mode & COMPOSE_MODE_3D) {
					vd_layer[1].pre_blend_en = 1;
					vd_layer[1].post_blend_en = 0;
					vpp_misc_set &= ~VPP_VD2_POSTBLEND;
				} else if (vd_layer[0].enabled &&
					(mode & COMPOSE_MODE_DV)) {
					/* DV el case */
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[1].dispbuf) {
					if (video_lcevc.vd2_vd1_shared_vf) {
						vd_layer[1].pre_blend_en = 1;
						vd_layer[1].post_blend_en = 1;
						vd_layer[1].global_output = 1;
						vpp_misc_set |= VPP_VD2_PREBLEND |
							VPP_PREBLEND_EN;
					} else {
						vd_layer[1].pre_blend_en = 0;
						vd_layer[1].post_blend_en = 1;
						vpp_misc_set &=
							~(VPP_PREBLEND_EN | VPP_VD2_PREBLEND);
						vpp_misc_set |= VPP_VD2_POSTBLEND |
							VPP_POSTBLEND_EN;
					}
				} else {
					vd_layer[1].pre_blend_en = 1;
				}
				vpp_misc_set |= (vd_layer[1].layer_alpha
					<< VPP_VD2_ALPHA_BIT);
				vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[1].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER2_CHANGED;
#endif
				if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer2\n");
				force_flush = true;
			} else if (vd_layer[1].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
				vpp_misc_set &= ~(0x1ff << VPP_VD2_ALPHA_BIT);
				vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[1].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER2_CHANGED;
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
				fgrain_stop(&vd_layer[1], vd_layer[1].vpp_index);
#endif
				if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer2\n");
				video2_off_req = 1;
				force_flush = true;
			}
			spin_unlock_irqrestore(&video2_onoff_lock, flags);
		} else if (vd_layer[1].enabled) {
			if (mode & COMPOSE_MODE_3D) {
				vd_layer[1].pre_blend_en = 1;
				vd_layer[1].post_blend_en = 0;
			} else if (vd_layer[0].enabled &&
				(mode & COMPOSE_MODE_DV)) {
				/* DV el case */
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
			} else if (vd_layer[1].dispbuf) {
				if (video_lcevc.vd2_vd1_shared_vf)
					vd_layer[1].pre_blend_en = 1;
				else
					vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 1;
			} else {
				vd_layer[1].pre_blend_en = 1;
			}
			if (!cur_dev->vd2_independ_blend_ctrl)
				vpp_misc_set |= (vd_layer[1].layer_alpha
					<< VPP_VD2_ALPHA_BIT);
		}
	}
	if (vd_layer[2].vpp_index == VPP0) {
		if (likely(vd_layer[2].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer3 enable/disable */
			spin_lock_irqsave(&video3_onoff_lock, flags);
			if (vd_layer[2].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 3
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer[2].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (vd_layer[2].dispbuf) {
					vd_layer[2].pre_blend_en = 0;
					vd_layer[2].post_blend_en = 1;
				} else {
					vd_layer[2].pre_blend_en = 1;
				}
				//vpp_misc_set |= (vd_layer[2].layer_alpha);
				vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[2].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER3_CHANGED;
#endif
				if (vd_layer[2].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer3\n");
				force_flush = true;
			} else if (vd_layer[2].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer[2].pre_blend_en = 0;
				vd_layer[2].post_blend_en = 0;
				//vpp_misc_set &= 0x1ff << VPP_VD2_ALPHA_BIT;
				vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[2].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER3_CHANGED;
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
				fgrain_stop(&vd_layer[2], vd_layer[2].vpp_index);
#endif
				if (vd_layer[2].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer2\n");
				video3_off_req = 1;
				force_flush = true;
			}
			spin_unlock_irqrestore(&video3_onoff_lock, flags);
		} else if (vd_layer[2].enabled) {
			if (vd_layer[2].dispbuf) {
				vd_layer[2].pre_blend_en = 0;
				vd_layer[2].post_blend_en = 1;
			} else {
				vd_layer[2].pre_blend_en = 1;
			}
		}
	}
	if ((vd_layer[0].global_output == 0 && !vd_layer[0].force_black) ||
	    vd_layer[0].force_disable ||
	    black_threshold_check(0)) {
		if (vd_layer[0].enabled)
			force_flush = true;
		vd_layer[0].enabled = 0;
		/* preblend need disable together */
		vd_layer[0].pre_blend_en = 0;
		vd_layer[0].post_blend_en = 0;

	} else {
		if (vd_layer[0].enabled != vd_layer[0].enabled_status_saved)
			force_flush = true;
		vd_layer[0].enabled = vd_layer[0].enabled_status_saved;
		if (vd_layer[0].enabled) {
			vd_layer[0].pre_blend_en = 1;
			vd_layer[0].post_blend_en = 1;
		} else {
			vd_layer[0].pre_blend_en = 0;
			vd_layer[0].post_blend_en = 0;
		}
	}

	if (t7_vd1_enabled != vd_layer[0].enabled) {
		if (vd_layer[0].enabled) {
			video_prop_status &= ~VIDEO_PROP_CHANGE_DISABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_ENABLE;
		} else {
			video_prop_status &= ~VIDEO_PROP_CHANGE_ENABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_DISABLE;
		}
		if (vd_layer[0].global_debug & DEBUG_FLAG_TRACE_EVENT)
			pr_info("VD1 enable/disable status changed: %s->%s.\n",
				t7_vd1_enabled ? "enable" : "disable",
				vd_layer[0].enabled ? "enable" : "disable");
		t7_vd1_enabled = vd_layer[0].enabled;
	}

	if (vd_layer[1].vpp_index == VPP0) {
		if (!(mode & COMPOSE_MODE_3D) &&
		    (vd_layer[1].global_output == 0 ||
		     vd_layer[1].force_disable ||
		     black_threshold_check(1))) {
			if (vd_layer[1].enabled)
				force_flush = true;
			vd_layer[1].enabled = 0;
			vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 0;
		} else {
			if (vd_layer[1].enabled != vd_layer[1].enabled_status_saved)
				force_flush = true;
			vd_layer[1].enabled = vd_layer[1].enabled_status_saved;
			if (vd_layer[1].enabled) {
				if (mode & COMPOSE_MODE_3D) {
					vd_layer[1].pre_blend_en = 1;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[0].enabled &&
					(mode & COMPOSE_MODE_DV)) {
					/* DV el case */
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[1].dispbuf) {
					if (video_lcevc.vd2_vd1_shared_vf)
						vd_layer[1].pre_blend_en = 1;
					else
						vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 1;
				} else {
					vd_layer[1].pre_blend_en = 1;
				}
			} else {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
			}
		}
	} else {
		vd_layer[1].pre_blend_en = 0;
		vd_layer[1].post_blend_en = 0;
	}
	if (vd_layer[2].vpp_index == VPP0) {
		if ((vd_layer[2].global_output == 0 ||
		     vd_layer[2].force_disable ||
		     black_threshold_check(2))) {
			if (vd_layer[2].enabled)
				force_flush = true;
			vd_layer[2].enabled = 0;
			vd_layer[2].pre_blend_en = 0;
			vd_layer[2].post_blend_en = 0;
		} else {
			if (vd_layer[2].enabled != vd_layer[2].enabled_status_saved)
				force_flush = true;
			vd_layer[2].enabled = vd_layer[2].enabled_status_saved;
			if (vd_layer[2].enabled) {
				if (vd_layer[2].dispbuf) {
					vd_layer[2].pre_blend_en = 0;
					vd_layer[2].post_blend_en = 1;
				} else {
					vd_layer[2].pre_blend_en = 1;
				}
			} else {
				vd_layer[2].pre_blend_en = 0;
				vd_layer[2].post_blend_en = 0;
			}
		}
	} else {
		vd_layer[2].pre_blend_en = 0;
		vd_layer[2].post_blend_en = 0;
	}

	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		total_vd_status = vd_layer[0].enabled | vd_layer[1].enabled | vd_layer[2].enabled;
		if (total_vd_status != total_vd_status_save) {
			if (total_vd_status)
				vpu_module_clk_enable(vd_layer[0].vpp_index, VPU_INTF, 1);
			else
				vpu_module_clk_disable(vd_layer[0].vpp_index, VPU_INTF, 0);
		}
		total_vd_status_save = total_vd_status;
	}
	/* use the latest frame's z-order in frc_link mode. */
	if (is_frc_link_on(&vd_layer[0]) && vd_layer[0].dispbuf && vd_layer[0].dispbuf->vf_ext) {
		struct vframe_s *vf = vd_layer[0].dispbuf->vf_ext;

		glayer_info[0].zorder = vf->zorder;
	}
	if (video_lcevc.vd2_vd1_shared_vf &&
		vd_layer[1].pre_blend_en &&
		vd_layer[1].post_blend_en) {
		vd_layer[1].post_blend_en = 0;
		/* force vd2 zorder > vd1 zorder */
		video_lcevc.vd1_zorder = glayer_info[0].zorder;
		video_lcevc.vd2_zorder = glayer_info[1].zorder;
		glayer_info[1].zorder = 2;
		glayer_info[0].zorder = 1;
	}
	if (vd_layer[0].mosaic_mode) {
		if (video1_on_req) {
			vd_layer[1].pre_blend_en = 1;
			vd_layer[1].post_blend_en = 0;
			vpp_misc_set |= VPP_VD2_PREBLEND |
				VPP_PREBLEND_EN;
			vpp_misc_set &= ~VPP_VD2_POSTBLEND;
		}
		if (video1_off_req) {
			video1_on_req = 0;
			vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 0;
			vpp_misc_set &= ~(VPP_VD2_PREBLEND |
				VPP_VD2_POSTBLEND | VPP_PREBLEND_EN);
		}
		/* 2x2 uses video2 */
		video2_off_req = 0;
		glayer_info[0].zorder = 2;
		glayer_info[1].zorder = 1;
	}

	if (vd_layer[0].mosaic_mode && (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL))
		pr_info("mosaic_mode:%d vpp_misc_set 0x%x video1_on_req:%d video1_off_req:%d video2_off_req:%d VD2 pre:%d post:%d en:%d\n",
			vd_layer[0].mosaic_mode, vpp_misc_set, video1_on_req, video1_off_req,
			video2_off_req, vd_layer[1].pre_blend_en, vd_layer[1].post_blend_en,
			vd_layer[1].enabled);

	if (force_vpp_blend_update) {
		force_flush = true;
		force_vpp_blend_update = false;
	}

	if (force_axi_path_update) {
		//switch back to vd1 link when need_disable_frc_link
		if (cur_dev->display_module == T6W_DISPLAY_MODULE)
			if (vd_layer[0].need_disable_frc_link)
				vd1_path_select_t6w(&vd_layer[0], true, false, false);
		force_axi_path_update = false;
	}

	if (video_lcevc.lcevc_switch_normal) {
		if (debug_flag & DEBUG_FLAG_BASIC_INFO)
			pr_info("%s,line=%d, vpp_misc_set=0x%x, layer_alpha=%x,blend:%d, %d,%d,%d, zorder:%d,%d\n",
				__func__, __LINE__, vpp_misc_set, vd_layer[1].layer_alpha,
				vd_layer[0].pre_blend_en,
				vd_layer[0].post_blend_en,
				vd_layer[1].pre_blend_en,
				vd_layer[1].post_blend_en,
				glayer_info[0].zorder,
				glayer_info[1].zorder);
		force_flush = true;
		vd_layer[1].pre_blend_en = 0;
		vd_layer[1].post_blend_en = 0;
		glayer_info[0].zorder = video_lcevc.vd1_zorder;
		glayer_info[1].zorder = video_lcevc.vd2_zorder;
		vpp_misc_set &= ~(VPP_VD2_PREBLEND |
				VPP_VD2_POSTBLEND | VPP_PREBLEND_EN
				| (0x1ff << VPP_VD2_ALPHA_BIT));
		vpp_misc_set |= (vd_layer[1].layer_alpha
			<< VPP_VD2_ALPHA_BIT);
		video_lcevc.lcevc_switch_normal = false;
	}
	force_flush |= vpp_zorder_check_t7();
	if (vinfo)
		force_flush |= vout_change_check(vinfo);

	if (force_flush) {
		/* check the vpp post size first */
		if (!legacy_vpp && vinfo) {
			u32 read_value = cur_dev->rdma_func[vpp_index].rdma_rd
				(VPP_POSTBLEND_H_SIZE + vpp_off);
			if (((vinfo->field_height << 16) | vinfo->width)
				!= read_value)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(VPP_POSTBLEND_H_SIZE + vpp_off,
					((vinfo->field_height << 16) | vinfo->width));
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_OUT_H_V_SIZE + vpp_off,
				vinfo->width << 16 |
				vinfo->field_height);
		} else if (vinfo) {
			if (cur_dev->rdma_func[vpp_index].rdma_rd
				(VPP_POSTBLEND_H_SIZE + vpp_off)
				!= vinfo->width)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(VPP_POSTBLEND_H_SIZE + vpp_off,
					vinfo->width);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_OUT_H_V_SIZE + vpp_off,
				vinfo->width << 16 |
				vinfo->field_height);
		}
	}
	force_flush |= video_alpha_check_t7();
	if (!legacy_vpp) {
		u32 set_value = 0;

		/* for sr core0, put it between prebld & pps as default */
		if (vd1_frame_par &&
		    (vd1_frame_par->sr_core_support & SUPER_CORE0_SUPPORT))
			if (vd1_frame_par->sr0_position)
				vpp_misc_set |=
					PREBLD_SR0_VD1_SCALER;
			else /* SR0_AFTER_DNLP */
				vpp_misc_set &=
					~PREBLD_SR0_VD1_SCALER;
		else
			vpp_misc_set |=
				PREBLD_SR0_VD1_SCALER;
		/* for sr core1, put it before post blend as default */
		if (vd1_frame_par &&
		    (vd1_frame_par->sr_core_support & SUPER_CORE1_SUPPORT))
			if (vd1_frame_par->sr1_position)
				vpp_misc_set |=
					DNLP_SR1_CM;
			else /* SR1_AFTER_POSTBLEN */
				vpp_misc_set &=
					~DNLP_SR1_CM;
		else
			vpp_misc_set |=
				DNLP_SR1_CM;

		vpp_misc_set &=
			((1 << 29) | VPP_CM_ENABLE |
			(0x1ff << VPP_VD2_ALPHA_BIT) |
			VPP_PREBLEND_EN |
			VPP_POSTBLEND_EN |
			VPP_VD2_PREBLEND |
			VPP_VD2_POSTBLEND |
			0xf);

		/* if vd2 is bottom layer, need remove alpha for vd2 */
		/* 3d case vd2 preblend, need remove alpha for vd2 */
		if ((!vd_layer[0].post_blend_en &&
		    vd_layer[1].post_blend_en) ||
		    vd_layer[1].pre_blend_en) {
			if (!cur_dev->vd2_independ_blend_ctrl) {
				vpp_misc_set &= ~(0x1ff << VPP_VD2_ALPHA_BIT);
				vpp_misc_set |= (vd_layer[1].layer_alpha
					<< VPP_VD2_ALPHA_BIT);
			}
		}

		vpp_misc_save &=
			((1 << 29) | VPP_CM_ENABLE |
			(0x1ff << VPP_VD2_ALPHA_BIT) |
			VPP_PREBLEND_EN |
			VPP_POSTBLEND_EN |
			0xf);
		if (vpp_loopback_en != 0xff) {
			if (vpp_loopback_en)
				vpp_misc_set |= (0x1 << 27);
			else
				vpp_misc_set &= ~(0x1 << 27);
		} else {
			vpp_misc_set |= READ_VCBUS_REG(VPP_MISC) & (1 << 27);
		}
		if (vpp_misc_set != vpp_misc_set_save || force_flush) {
			u32 port_val[4] = {0, 0, 0, 0};
			u32 vd1_port, vd2_port, vd3_port;
			u32 post_blend_reg[4] = {
				VD1_BLEND_SRC_CTRL,
				VD2_BLEND_SRC_CTRL,
				VD3_BLEND_SRC_CTRL,
				OSD2_BLEND_SRC_CTRL
			};

			/* just reset the select port */
			if (glayer_info[0].cur_sel_port > 3 ||
				glayer_info[1].cur_sel_port > 3 ||
			    glayer_info[2].cur_sel_port > 3) {
				glayer_info[0].cur_sel_port = 0;
				glayer_info[1].cur_sel_port = 1;
				glayer_info[2].cur_sel_port = 2;
			}

			vd1_port = glayer_info[0].cur_sel_port;
			vd2_port = glayer_info[1].cur_sel_port;
			vd3_port = glayer_info[2].cur_sel_port;

			/* post bld premult*/
			port_val[0] |= (1 << 16);

			/* vd2 path sel */
			if (vd_layer[1].post_blend_en) {
				if (cur_dev->vd2_independ_blend_ctrl)
					port_val[1] |= (1 << 17);
				else
					port_val[1] |= (1 << 20);
			} else {
				if (cur_dev->vd2_independ_blend_ctrl)
					port_val[1] &= ~(1 << 17);
				else
					port_val[1] &= ~(1 << 20);
			}

			/* vd3 path sel */
			if (vd_layer[2].post_blend_en) {
				if (cur_dev->vd2_independ_blend_ctrl)
					port_val[2] |= (1 << 17);
				else
					port_val[2] |= (1 << 20);
			} else {
				if (cur_dev->vd2_independ_blend_ctrl)
					port_val[2] &= ~(1 << 17);
				else
					port_val[2] &= ~(1 << 20);
			}

			/* osd2 path sel */
			port_val[3] |= (1 << 20);

			if (vd_layer[0].post_blend_en) {
				 /* post src */
				port_val[vd1_port] |= (1 << 8);
				port_val[0] |=
					((1 << 4) | /* pre bld premult*/
					(1 << 0)); /* pre bld src 1 */
			} else {
				port_val[0] &= ~0xff;
			}

			if (lcevc_ctrl != 2) {
				if (vd_layer[1].post_blend_en) {
					 /* post src */
					port_val[vd2_port] |= (2 << 8);
					 /* vd2 alpha*/
					if (cur_dev->vd2_independ_blend_ctrl)
						port_val[1] |= vd_layer[1].layer_alpha << 20;
				} else if (vd_layer[1].pre_blend_en) {
					port_val[1] |=
						((0 << 4) | /* pre bld premult*/
						(2 << 0)); /* pre bld src 1 */
					 /* vd2 alpha*/
					if (cur_dev->vd2_independ_blend_ctrl)
						port_val[1] |= vd_layer[1].layer_alpha << 20;
				}
			} else {
				port_val[1] |=
					((0 << 4) | /* pre bld premult*/
					(0 << 0)); /* pre bld src 1 */
			}

			if (vd_layer[2].post_blend_en) {
				 /* post src */
				port_val[vd3_port] |= (3 << 8);
				/* vd3 alpha*/
				if (cur_dev->vd2_independ_blend_ctrl)
					port_val[2] |= vd_layer[2].layer_alpha << 20;
			} else if (vd_layer[2].pre_blend_en) {
				port_val[2] |=
					((1 << 4) | /* pre bld premult*/
					(3 << 0)); /* pre bld src 1 */
				if (cur_dev->vd2_independ_blend_ctrl)
					port_val[2] |= vd_layer[2].layer_alpha << 20;
			}

			for (i = 0; i < 4; i++)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(post_blend_reg[i]
					+ vpp_off,
					port_val[i]);

			set_value = vpp_misc_set;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			if (get_force_bypass_from_prebld_to_vadj1() &&
			    for_amdv_certification()) {
				/* t3/t5w/t6w/a9, 1d93 bit0 -> 1d26 bit8*/
				set_value |= (1 << 8);
			}
#endif
			if (vd_layer[0].pre_blend_en ||
			    vd_layer[1].pre_blend_en ||
			    vd_layer[2].pre_blend_en)
				set_value |= VPP_PREBLEND_EN;
			if (vd_layer[0].post_blend_en ||
			    vd_layer[1].post_blend_en ||
			    vd_layer[2].post_blend_en)
				set_value |= VPP_POSTBLEND_EN;
			if (mode & COMPOSE_MODE_BYPASS_CM)
				set_value &= ~VPP_CM_ENABLE;
			if (osd_preblend_en) {
				set_value |= VPP_POSTBLEND_EN;
				set_value |= VPP_PREBLEND_EN;
			}
			/* t5d bit 9:11 used by wm ctrl, chip after g12 not used bit 9:11, mask it*/
			set_value &= 0xfffff1ff;
			set_value |= (vpp_misc_save & 0xe00);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_MISC + vpp_off,
				set_value);
			if (vd_layer[2].layer_support)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(VPP_MISC2 + vpp_off,
					vd_layer[2].layer_alpha, 0, 9);
		}
	}
	vpp_misc_set_save = vpp_misc_set;
	post_blend_dummy_data_update(vpp_index);

	if (vd_layer[2].vpp_index == VPP0 &&
	    ((vd_layer[2].dispbuf && video3_off_req) ||
	    (!vd_layer[2].dispbuf &&
	     (video3_off_req))))
		disable_vd3_blend(&vd_layer[2]);

	if (vd_layer[1].vpp_index == VPP0 &&
	    ((vd_layer[1].dispbuf && video2_off_req) ||
	    (!vd_layer[1].dispbuf &&
	     (video2_off_req))))
		disable_vd2_blend(&vd_layer[1]);

	if (video1_off_req) {
		disable_vd1_blend(&vd_layer[0]);
		if (vd_layer[0].mosaic_mode) {
			int i;
			struct mosaic_frame_s *mosaic_frame;
			struct video_layer_s *virtual_layer;

			for (i = 0; i < SLICE_NUM; i++) {
				mosaic_frame = get_mosaic_vframe_info(i);
				virtual_layer = &mosaic_frame->virtual_layer;
				if (!virtual_layer)
					return;
				disable_vd1_blend(virtual_layer);
				virtual_layer->mosaic_mode = 0;
			}
			vd_layer[0].mosaic_mode = 0;
		}
	}
}

static void vpp_blend_update_s5(const struct vinfo_s *vinfo, u8 vpp_index)
{
	static u32 t7_vd1_enabled;
	bool force_flush = false;
	int video1_off_req = 0;
	int video2_off_req = 0;
	int video3_off_req = 0;
	unsigned long flags;
	int mode = 0;

	if (vd_layer[0].enable_3d_mode == mode_3d_mvc_enable)
		mode |= COMPOSE_MODE_3D;
	else if (is_amdv_on() && last_el_status)
		mode |= COMPOSE_MODE_DV;
	if (bypass_cm)
		mode |= COMPOSE_MODE_BYPASS_CM;

	if (likely(vd_layer[0].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
		/* state change for video layer enable/disable */
		spin_lock_irqsave(&video_onoff_lock, flags);
		if (vd_layer[0].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
			/*
			 * the video layer is enabled one vsync later,assumming
			 * all registers are ready from RDMA.
			 */
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_ON_PENDING) {
			vd_layer[0].pre_blend_en = 1;
			vd_layer[0].post_blend_en = 1;
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[0].onoff_time = jiffies_to_msecs(jiffies);
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncEnableVideoLayer\n");
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER1_CHANGED;
			force_flush = true;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_OFF_REQ) {
			vd_layer[0].pre_blend_en = 0;
			vd_layer[0].post_blend_en = 0;
			if (mode & COMPOSE_MODE_3D)
				vd_layer[1].pre_blend_en = 0;
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[0].onoff_time = jiffies_to_msecs(jiffies);
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER1_CHANGED;
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
			fgrain_stop(&vd_layer[0], vd_layer[0].vpp_index);
#endif
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncDisableVideoLayer\n");
			video1_off_req = 1;
			force_flush = true;
		}
		spin_unlock_irqrestore(&video_onoff_lock, flags);
	} else if (vd_layer[0].enabled) {
		vd_layer[0].pre_blend_en = 1;
		vd_layer[0].post_blend_en = 1;
	}

	if (vd_layer[1].vpp_index == VPP0) {
		if (likely(vd_layer[1].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer2 enable/disable */
			spin_lock_irqsave(&video2_onoff_lock, flags);
			if (vd_layer[1].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 2
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer[1].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (mode & COMPOSE_MODE_3D) {
					vd_layer[1].pre_blend_en = 1;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[0].enabled &&
					(mode & COMPOSE_MODE_DV)) {
					/* DV el case */
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[1].dispbuf) {
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 1;
				} else {
					vd_layer[1].pre_blend_en = 1;
				}
				vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[1].onoff_time = jiffies_to_msecs(jiffies);
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER2_CHANGED;
				if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer2\n");
				force_flush = true;
			} else if (vd_layer[1].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
				vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[1].onoff_time = jiffies_to_msecs(jiffies);
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER2_CHANGED;
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
				fgrain_stop(&vd_layer[1], vd_layer[1].vpp_index);
#endif
				if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer2\n");
				video2_off_req = 1;
				force_flush = true;
			}
			spin_unlock_irqrestore(&video2_onoff_lock, flags);
		} else if (vd_layer[1].enabled) {
			if (mode & COMPOSE_MODE_3D) {
				vd_layer[1].pre_blend_en = 1;
				vd_layer[1].post_blend_en = 0;
			} else if (vd_layer[0].enabled &&
				(mode & COMPOSE_MODE_DV)) {
				/* DV el case */
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
			} else if (vd_layer[1].dispbuf) {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 1;
			} else {
				vd_layer[1].pre_blend_en = 1;
			}
		}
	}
	if (vd_layer[2].vpp_index == VPP0) {
		if (likely(vd_layer[2].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer3 enable/disable */
			spin_lock_irqsave(&video3_onoff_lock, flags);
			if (vd_layer[2].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 3
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer[2].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (vd_layer[2].dispbuf) {
					vd_layer[2].pre_blend_en = 0;
					vd_layer[2].post_blend_en = 1;
				} else {
					vd_layer[2].pre_blend_en = 1;
				}
				vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[2].onoff_time = jiffies_to_msecs(jiffies);
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER3_CHANGED;
				if (vd_layer[2].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer3\n");
				force_flush = true;
			} else if (vd_layer[2].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer[2].pre_blend_en = 0;
				vd_layer[2].post_blend_en = 0;
				vd_layer[2].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer[2].onoff_time = jiffies_to_msecs(jiffies);
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER3_CHANGED;
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
				fgrain_stop(&vd_layer[2], vd_layer[2].vpp_index);
#endif
				if (vd_layer[2].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer2\n");
				video3_off_req = 1;
				force_flush = true;
			}
			spin_unlock_irqrestore(&video3_onoff_lock, flags);
		} else if (vd_layer[2].enabled) {
			if (vd_layer[2].dispbuf) {
				vd_layer[2].pre_blend_en = 0;
				vd_layer[2].post_blend_en = 1;
			} else {
				vd_layer[2].pre_blend_en = 1;
			}
		}
	}
	if ((vd_layer[0].global_output == 0 && !vd_layer[0].force_black) ||
	    vd_layer[0].force_disable ||
	    black_threshold_check_s5(0)) {
		if (vd_layer[0].enabled)
			force_flush = true;
		vd_layer[0].enabled = 0;
		/* preblend need disable together */
		vd_layer[0].pre_blend_en = 0;
		vd_layer[0].post_blend_en = 0;

	} else {
		if (vd_layer[0].enabled != vd_layer[0].enabled_status_saved)
			force_flush = true;
		vd_layer[0].enabled = vd_layer[0].enabled_status_saved;
		if (vd_layer[0].enabled) {
			vd_layer[0].pre_blend_en = 1;
			vd_layer[0].post_blend_en = 1;
		} else {
			vd_layer[0].pre_blend_en = 0;
			vd_layer[0].post_blend_en = 0;
		}
	}

	if (t7_vd1_enabled != vd_layer[0].enabled) {
		if (vd_layer[0].enabled) {
			video_prop_status &= ~VIDEO_PROP_CHANGE_DISABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_ENABLE;
		} else {
			video_prop_status &= ~VIDEO_PROP_CHANGE_ENABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_DISABLE;
		}
		if (vd_layer[0].global_debug & DEBUG_FLAG_TRACE_EVENT)
			pr_info("VD1 enable/disable status changed: %s->%s.\n",
				t7_vd1_enabled ? "enable" : "disable",
				vd_layer[0].enabled ? "enable" : "disable");
		t7_vd1_enabled = vd_layer[0].enabled;
	}

	if (vd_layer[1].vpp_index == VPP0) {
		if (!(mode & COMPOSE_MODE_3D) &&
		    (vd_layer[1].global_output == 0 ||
		     vd_layer[1].force_disable ||
		     black_threshold_check_s5(1))) {
			if (vd_layer[1].enabled)
				force_flush = true;
			vd_layer[1].enabled = 0;
			vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 0;
		} else {
			if (vd_layer[1].enabled != vd_layer[1].enabled_status_saved)
				force_flush = true;
			vd_layer[1].enabled = vd_layer[1].enabled_status_saved;
			if (vd_layer[1].enabled) {
				if (mode & COMPOSE_MODE_3D) {
					vd_layer[1].pre_blend_en = 1;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[0].enabled &&
					(mode & COMPOSE_MODE_DV)) {
					/* DV el case */
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 0;
				} else if (vd_layer[1].dispbuf) {
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 1;
				} else {
					vd_layer[1].pre_blend_en = 1;
				}
			} else {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
			}
		}
	} else {
		vd_layer[1].pre_blend_en = 0;
		vd_layer[1].post_blend_en = 0;
	}
	if (vd_layer[2].vpp_index == VPP0) {
		if ((vd_layer[2].global_output == 0 ||
		     vd_layer[2].force_disable ||
		     black_threshold_check_s5(2))) {
			if (vd_layer[2].enabled)
				force_flush = true;
			vd_layer[2].enabled = 0;
			vd_layer[2].pre_blend_en = 0;
			vd_layer[2].post_blend_en = 0;
		} else {
			if (vd_layer[2].enabled != vd_layer[2].enabled_status_saved)
				force_flush = true;
			vd_layer[2].enabled = vd_layer[2].enabled_status_saved;
			if (vd_layer[2].enabled) {
				if (vd_layer[2].dispbuf) {
					vd_layer[2].pre_blend_en = 0;
					vd_layer[2].post_blend_en = 1;
				} else {
					vd_layer[2].pre_blend_en = 1;
				}
			} else {
				vd_layer[2].pre_blend_en = 0;
				vd_layer[2].post_blend_en = 0;
			}
		}
	} else {
		vd_layer[2].pre_blend_en = 0;
		vd_layer[2].post_blend_en = 0;
	}

	if (force_vpp_blend_update) {
		force_flush = true;
		force_vpp_blend_update = false;
	}
	force_flush |= vpp_zorder_check();
	force_flush |= update_vpp_input_info(vinfo, vpp_index);

	if (force_flush)
		vpp_post_blend_update_s5(vinfo, vpp_index);

	if (vd_layer[2].vpp_index == VPP0 &&
	    ((vd_layer[2].dispbuf && video3_off_req) ||
	    (!vd_layer[2].dispbuf &&
	     (video3_off_req))))
		disable_vd3_blend(&vd_layer[2]);

	if (vd_layer[1].vpp_index == VPP0 &&
	    ((vd_layer[1].dispbuf && video2_off_req) ||
	    (!vd_layer[1].dispbuf &&
	     (video2_off_req))))
		disable_vd2_blend(&vd_layer[1]);

	if (video1_off_req)
		disable_vd1_blend(&vd_layer[0]);
}
#endif

void vpp_blend_update(const struct vinfo_s *vinfo, u8 vpp_index)
{
	static u32 vd1_enabled;
	static u32 vpp_misc_set_save;
	u32 vpp_misc_save, vpp_misc_set, mode = 0;
	u32 vpp_off = cur_dev->vpp_off;
	int video1_off_req = 0;
	int video2_off_req = 0;
	unsigned long flags;
	struct vpp_frame_par_s *vd1_frame_par =
		vd_layer[0].cur_frame_par;
	bool force_flush = false;
	int i;

	if (!vinfo)
		return;

	if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		vpp_blend_update_c3(vinfo);
		return;
	}

	check_video_pattern_output();
	check_postblend_pattern_output();
	/* check mute status at both ISR start and end. */
	check_video_mute();
	check_videopip_mute();
	check_output_mute();

#ifndef CONFIG_AMLOGIC_C3_REMOVE
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		vpp_blend_update_s5(vinfo, vpp_index);
		return;
	}
	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		vpp_blend_update_t7(vinfo);
		return;
	}
#endif

	if (vd_layer[0].enable_3d_mode == mode_3d_mvc_enable)
		mode |= COMPOSE_MODE_3D;
	else if (is_amdv_on() && last_el_status)
		mode |= COMPOSE_MODE_DV;
	if (bypass_cm)
		mode |= COMPOSE_MODE_BYPASS_CM;

	vpp_misc_save = READ_VCBUS_REG(VPP_MISC + vpp_off);

	vpp_misc_set = vpp_misc_save;
	if (is_amdv_on() && !is_tv_panel())
		vpp_misc_set &= ~VPP_CM_ENABLE;
	else if (mode & COMPOSE_MODE_BYPASS_CM)
		vpp_misc_set &= ~VPP_CM_ENABLE;
	else
		vpp_misc_set |= VPP_CM_ENABLE;

	if (update_osd_vpp_misc && legacy_vpp) {
		vpp_misc_set &= ~osd_vpp_misc_mask;
		vpp_misc_set |=
			(osd_vpp_misc & osd_vpp_misc_mask);
		if (vpp_misc_set &
		    (VPP_OSD1_POSTBLEND | VPP_OSD2_POSTBLEND))
			vpp_misc_set |= VPP_POSTBLEND_EN;
	}

	for (i = 0; i < MAX_VD_LAYERS; i++) {
		vd_layer[i].pre_blend_en = 0;
		vd_layer[i].post_blend_en = 0;
	}
	spin_lock_irqsave(&video_onoff_lock, flags);
	if (likely(vd_layer[0].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
		/* state change for video layer enable/disable */
		if (vd_layer[0].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
			/*
			 * the video layer is enabled one vsync later,assumming
			 * all registers are ready from RDMA.
			 */
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_ON_PENDING) {
			vd_layer[0].pre_blend_en = 1;
			vd_layer[0].post_blend_en = 1;
			vpp_misc_set |=
				VPP_VD1_PREBLEND |
				VPP_VD1_POSTBLEND |
				VPP_POSTBLEND_EN;
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[0].onoff_time = jiffies_to_msecs(jiffies);
			if (video_lcevc.vd2_vd1_shared_vf) {
				vd_layer[1].disable_video = vd_layer[0].disable_video;
				vd_layer[1].global_output = vd_layer[0].global_output;
			}
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncEnableVideoLayer\n");
#ifdef CONFIG_AMLOGIC_VPU
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER1_CHANGED;
#endif
			force_flush = true;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_OFF_REQ) {
			vd_layer[0].pre_blend_en = 0;
			vd_layer[0].post_blend_en = 0;
			vpp_misc_set &= ~(VPP_VD1_PREBLEND |
				  VPP_VD1_POSTBLEND);
			if (mode & COMPOSE_MODE_3D)
				vpp_misc_set &= ~(VPP_VD2_PREBLEND |
					VPP_PREBLEND_EN);
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[0].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER1_CHANGED;
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
			fgrain_stop(&vd_layer[0], vd_layer[0].vpp_index);
#endif
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncDisableVideoLayer\n");
			video1_off_req = 1;
			force_flush = true;
		}
	} else if (vd_layer[0].enabled) {
		vd_layer[0].pre_blend_en = 1;
		vd_layer[0].post_blend_en = 1;
		vpp_misc_set |=
			VPP_VD1_PREBLEND |
			VPP_VD1_POSTBLEND |
			VPP_POSTBLEND_EN;
	}
	spin_unlock_irqrestore(&video_onoff_lock, flags);

	spin_lock_irqsave(&video2_onoff_lock, flags);
	if (likely(vd_layer[1].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
		/* state change for video layer2 enable/disable */
		if (vd_layer[1].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
			/*
			 * the video layer 2
			 * is enabled one vsync later, assumming
			 * all registers are ready from RDMA.
			 */
			vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
		} else if (vd_layer[1].onoff_state ==
			VIDEO_ENABLE_STATE_ON_PENDING) {
			if (mode & COMPOSE_MODE_3D) {
				vd_layer[1].pre_blend_en = 1;
				vd_layer[1].post_blend_en = 0;
				vpp_misc_set |= VPP_VD2_PREBLEND |
					VPP_PREBLEND_EN;
				vpp_misc_set &= ~VPP_VD2_POSTBLEND;
			} else if (vd_layer[0].enabled &&
				(mode & COMPOSE_MODE_DV)) {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
				/* DV el case */
				vpp_misc_set &= ~(VPP_VD2_PREBLEND |
					VPP_VD2_POSTBLEND | VPP_PREBLEND_EN);
			} else if (vd_layer[1].dispbuf) {
				if (video_lcevc.vd2_vd1_shared_vf) {
					vd_layer[1].pre_blend_en = 1;
					vd_layer[1].post_blend_en = 1;
					vd_layer[1].global_output = 1;
					vpp_misc_set |= VPP_VD2_PREBLEND |
						VPP_PREBLEND_EN;
				} else {
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 1;
					vpp_misc_set &=
						~(VPP_PREBLEND_EN | VPP_VD2_PREBLEND);
					vpp_misc_set |= VPP_VD2_POSTBLEND |
						VPP_POSTBLEND_EN;
				}
			} else {
				vd_layer[1].pre_blend_en = 1;
				vpp_misc_set |= VPP_VD2_PREBLEND |
					VPP_PREBLEND_EN;
			}
			vpp_misc_set |= (vd_layer[1].layer_alpha
				<< VPP_VD2_ALPHA_BIT);
			vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[1].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER2_CHANGED;
#endif
			if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncEnableVideoLayer2\n");
			force_flush = true;
		} else if (vd_layer[1].onoff_state ==
			VIDEO_ENABLE_STATE_OFF_REQ) {
			vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 0;
			vpp_misc_set &= ~(VPP_VD2_PREBLEND |
				VPP_VD2_POSTBLEND | VPP_PREBLEND_EN
				| (0x1ff << VPP_VD2_ALPHA_BIT));
			vd_layer[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			vd_layer[1].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
			vpu_delay_work_flag |=
				VPU_VIDEO_LAYER2_CHANGED;
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
			fgrain_stop(&vd_layer[1], vd_layer[1].vpp_index);
#endif
			if (vd_layer[1].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncDisableVideoLayer2\n");
			video2_off_req = 1;
			force_flush = true;
		}
	} else if (vd_layer[1].enabled) {
		if (mode & COMPOSE_MODE_3D) {
			vd_layer[1].pre_blend_en = 1;
			vd_layer[1].post_blend_en = 0;
			vpp_misc_set |= VPP_VD2_PREBLEND |
				VPP_PREBLEND_EN;
			vpp_misc_set &= ~VPP_VD2_POSTBLEND;
		} else if (vd_layer[0].enabled &&
			(mode & COMPOSE_MODE_DV)) {
			vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 0;
			/* DV el case */
			vpp_misc_set &= ~(VPP_VD2_PREBLEND |
				VPP_VD2_POSTBLEND | VPP_PREBLEND_EN);
		} else if (vd_layer[1].dispbuf) {
			if (video_lcevc.vd2_vd1_shared_vf)
				vd_layer[1].pre_blend_en = 1;
			else
				vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 1;
			vpp_misc_set &=
				~(VPP_PREBLEND_EN | VPP_VD2_PREBLEND);
			vpp_misc_set |= VPP_VD2_POSTBLEND |
				VPP_POSTBLEND_EN;
		} else {
			vd_layer[1].pre_blend_en = 1;
			vpp_misc_set |= VPP_VD2_PREBLEND |
				VPP_PREBLEND_EN;
		}
		vpp_misc_set |= (vd_layer[1].layer_alpha
			<< VPP_VD2_ALPHA_BIT);
	}
	spin_unlock_irqrestore(&video2_onoff_lock, flags);

	if ((vd_layer[0].global_output == 0 && !vd_layer[0].force_black) ||
	    vd_layer[0].force_disable ||
	    black_threshold_check(0)) {
		if (vd_layer[0].enabled)
			force_flush = true;
		vd_layer[0].enabled = 0;
		/* preblend need disable together */
		vpp_misc_set &= ~(VPP_VD1_PREBLEND |
			VPP_VD2_PREBLEND |
			VPP_VD1_POSTBLEND |
			VPP_PREBLEND_EN);
		vd_layer[0].pre_blend_en = 0;
		vd_layer[0].post_blend_en = 0;
	} else {
		if (vd_layer[0].enabled != vd_layer[0].enabled_status_saved)
			force_flush = true;
		vd_layer[0].enabled = vd_layer[0].enabled_status_saved;
		if (vd_layer[0].enabled) {
			vd_layer[0].pre_blend_en = 1;
			vd_layer[0].post_blend_en = 1;
		} else {
			vd_layer[0].pre_blend_en = 0;
			vd_layer[0].post_blend_en = 0;
		}
	}
	if (!vd_layer[0].enabled &&
	    ((vpp_misc_set & VPP_VD1_POSTBLEND) ||
	     (vpp_misc_set & VPP_VD1_PREBLEND)))
		vpp_misc_set &= ~(VPP_VD1_PREBLEND |
			VPP_VD1_POSTBLEND |
			VPP_PREBLEND_EN);

	if (vd1_enabled != vd_layer[0].enabled) {
		if (vd_layer[0].enabled) {
			video_prop_status &= ~VIDEO_PROP_CHANGE_DISABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_ENABLE;
		} else {
			video_prop_status &= ~VIDEO_PROP_CHANGE_ENABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_DISABLE;
		}
		if (vd_layer[0].global_debug & DEBUG_FLAG_TRACE_EVENT)
			pr_info("VD1 enable/disable status changed: %s->%s.\n",
				vd1_enabled ? "enable" : "disable",
				vd_layer[0].enabled ? "enable" : "disable");
		vd1_enabled = vd_layer[0].enabled;
	}

	if (!(mode & COMPOSE_MODE_3D) &&
	    (vd_layer[1].global_output == 0 ||
	     vd_layer[1].force_disable ||
	     black_threshold_check(1))) {
		if (vd_layer[1].enabled)
			force_flush = true;
		vd_layer[1].enabled = 0;
		vpp_misc_set &= ~(VPP_VD2_PREBLEND |
			VPP_VD2_POSTBLEND);
		vd_layer[1].pre_blend_en = 0;
		vd_layer[1].post_blend_en = 0;
	} else {
		if (vd_layer[1].enabled != vd_layer[1].enabled_status_saved)
			force_flush = true;
		vd_layer[1].enabled = vd_layer[1].enabled_status_saved;
		if (vd_layer[1].enabled) {
			if (mode & COMPOSE_MODE_3D) {
				vd_layer[1].pre_blend_en = 1;
				vd_layer[1].post_blend_en = 0;
			} else if (vd_layer[0].enabled &&
				(mode & COMPOSE_MODE_DV)) {
				vd_layer[1].pre_blend_en = 0;
				vd_layer[1].post_blend_en = 0;
			} else if (vd_layer[1].dispbuf) {
				if (video_lcevc.vd2_vd1_shared_vf) {
					vd_layer[1].pre_blend_en = 1;
					vd_layer[1].post_blend_en = 1;
				} else {
					vd_layer[1].pre_blend_en = 0;
					vd_layer[1].post_blend_en = 1;
				}
			} else {
				vd_layer[1].pre_blend_en = 1;
			}
		} else {
			vd_layer[1].pre_blend_en = 0;
			vd_layer[1].post_blend_en = 0;
		}
	}

	if (video_lcevc.vd2_vd1_shared_vf &&
		vd_layer[1].pre_blend_en &&
		vd_layer[1].post_blend_en) {
		vd_layer[1].post_blend_en = 0;
		/* force vd2 zorder > vd1 zorder */
		video_lcevc.vd1_zorder = glayer_info[0].zorder;
		video_lcevc.vd2_zorder = glayer_info[1].zorder;
		glayer_info[1].zorder = 2;
		glayer_info[0].zorder = 1;
	}

	if (!vd_layer[1].enabled &&
	    ((vpp_misc_set & VPP_VD2_POSTBLEND) ||
	     (vpp_misc_set & VPP_VD2_PREBLEND)))
		vpp_misc_set &= ~(VPP_VD2_PREBLEND |
			VPP_VD2_POSTBLEND);

	if (!vd_layer[0].enabled && is_local_vf(vd_layer[0].dispbuf)) {
		safe_switch_videolayer(0, false, true);
		video_keeper_new_frame_notify(vd_layer[0].keep_frame_id);
	}

	if (!vd_layer[1].enabled && is_local_vf(vd_layer[1].dispbuf)) {
		safe_switch_videolayer(1, false, true);
		video_keeper_new_frame_notify(vd_layer[0].keep_frame_id);
	}

	if (force_vpp_blend_update) {
		force_flush = true;
		force_vpp_blend_update = false;
	}
	if (video_lcevc.lcevc_switch_normal) {
		if (debug_flag & DEBUG_FLAG_BASIC_INFO)
			pr_info("%s,line=%d, vpp_misc_set=0x%x, layer_alpha=%x,blend:%d, %d,%d,%d, zorder:%d,%d\n",
				__func__, __LINE__, vpp_misc_set, vd_layer[1].layer_alpha,
				vd_layer[0].pre_blend_en,
				vd_layer[0].post_blend_en,
				vd_layer[1].pre_blend_en,
				vd_layer[1].post_blend_en,
				glayer_info[0].zorder,
				glayer_info[1].zorder);
		force_flush = true;
		vd_layer[1].pre_blend_en = 0;
		vd_layer[1].post_blend_en = 0;
		glayer_info[0].zorder = video_lcevc.vd1_zorder;
		glayer_info[1].zorder = video_lcevc.vd2_zorder;
		vpp_misc_set &= ~(VPP_VD2_PREBLEND |
				VPP_VD2_POSTBLEND | VPP_PREBLEND_EN
				| (0x1ff << VPP_VD2_ALPHA_BIT));
		vpp_misc_set |= (vd_layer[1].layer_alpha
			<< VPP_VD2_ALPHA_BIT);
		video_lcevc.lcevc_switch_normal = false;
	}
	force_flush |= vpp_zorder_check();
	force_flush |= vout_change_check(vinfo);
	if (force_flush) {
		/* check the vpp post size first */
		if (!legacy_vpp && vinfo) {
			u32 read_value = cur_dev->rdma_func[vpp_index].rdma_rd
				(VPP_POSTBLEND_H_SIZE + vpp_off);

			if (((vinfo->field_height << 16) | vinfo->width)
				!= read_value)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(VPP_POSTBLEND_H_SIZE + vpp_off,
					((vinfo->field_height << 16) | vinfo->width));
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_OUT_H_V_SIZE + vpp_off,
				vinfo->width << 16 |
				vinfo->field_height);
		} else if (vinfo) {
			if (cur_dev->rdma_func[vpp_index].rdma_rd
				(VPP_POSTBLEND_H_SIZE + vpp_off)
				!= vinfo->width)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(VPP_POSTBLEND_H_SIZE + vpp_off,
					vinfo->width);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_OUT_H_V_SIZE + vpp_off,
				vinfo->width << 16 |
				vinfo->field_height);
		}
	}

	if (!legacy_vpp) {
		u32 set_value = 0;
		u8 max_cnt = 3;

		/* for sr core0, put it between prebld & pps as default */
		if (vd1_frame_par &&
		    (vd1_frame_par->sr_core_support & SUPER_CORE0_SUPPORT))
			if (vd1_frame_par->sr0_position)
				vpp_misc_set |=
					PREBLD_SR0_VD1_SCALER;
			else /* SR0_AFTER_DNLP */
				vpp_misc_set &=
					~PREBLD_SR0_VD1_SCALER;
		else
			vpp_misc_set |=
				PREBLD_SR0_VD1_SCALER;
		/* for sr core1, put it before post blend as default */
		if (vd1_frame_par &&
		    (vd1_frame_par->sr_core_support & SUPER_CORE1_SUPPORT))
			if (vd1_frame_par->sr1_position)
				vpp_misc_set |=
					DNLP_SR1_CM;
			else /* SR1_AFTER_POSTBLEN */
				vpp_misc_set &=
					~DNLP_SR1_CM;
		else
			vpp_misc_set |=
				DNLP_SR1_CM;
		vpp_misc_set &=
			((1 << 29) | VPP_CM_ENABLE |
			(0x1ff << VPP_VD2_ALPHA_BIT) |
			VPP_PREBLEND_EN |
			VPP_POSTBLEND_EN |
			0xf);
		/* if vd2 is bottom layer, need remove alpha for vd2 */
		/* 3d case vd2 preblend, need remove alpha for vd2 */
		if ((!vd_layer[0].post_blend_en &&
		    vd_layer[1].post_blend_en) ||
		    vd_layer[1].pre_blend_en) {
			vpp_misc_set &= ~(0x1ff << VPP_VD2_ALPHA_BIT);
			vpp_misc_set |= (vd_layer[1].layer_alpha
				<< VPP_VD2_ALPHA_BIT);
		}
		vpp_misc_save &=
			((1 << 29) | VPP_CM_ENABLE |
			(0x1ff << VPP_VD2_ALPHA_BIT) |
			VPP_PREBLEND_EN |
			VPP_POSTBLEND_EN |
			0xf);
		if (vpp_loopback_en != 0xff) {
			if (vpp_loopback_en)
				vpp_misc_set |= (0x1 << 27);
			else
				vpp_misc_set &= ~(0x1 << 27);
		} else {
			vpp_misc_set |= READ_VCBUS_REG(VPP_MISC) & (1 << 27);
		}
		if (vpp_misc_set != vpp_misc_set_save || force_flush) {
			u32 port_val[3] = {0, 0, 0};
			u32 vd1_port, vd2_port, icnt;
			u32 post_blend_reg[3] = {
				VD1_BLEND_SRC_CTRL,
				VD2_BLEND_SRC_CTRL,
				OSD2_BLEND_SRC_CTRL
			};

			/* just reset the select port */
			if (glayer_info[0].cur_sel_port > 2 ||
			    glayer_info[1].cur_sel_port > 2) {
				glayer_info[0].cur_sel_port = 0;
				glayer_info[1].cur_sel_port = 1;
			}

			vd1_port = glayer_info[0].cur_sel_port;
			vd2_port = glayer_info[1].cur_sel_port;

			/* post bld premult*/
			port_val[0] |= (1 << 16);

			/* vd2 path sel */
			if (vd_layer[1].post_blend_en)
				port_val[1] |= (1 << 20);
			else
				port_val[1] &= ~(1 << 20);

			/* osd2 path sel */
			port_val[2] |= (1 << 20);
			if (vd_layer[0].post_blend_en) {
				 /* post src */
				port_val[vd1_port] |= (1 << 8);
				port_val[0] |=
					((1 << 4) | /* pre bld premult*/
					(1 << 0)); /* pre bld src 1 */
			} else {
				port_val[0] &= ~0xff;
			}

			if (lcevc_ctrl != 2) {
				if (vd_layer[1].post_blend_en)
					 /* post src */
					port_val[vd2_port] |= (2 << 8);
				else if (vd_layer[1].pre_blend_en)
					port_val[1] |=
						((0 << 4) | /* pre bld premult*/
						(2 << 0)); /* pre bld src 1 */
			} else {
				port_val[1] |=
					((0 << 4) | /* pre bld premult*/
					(0 << 0)); /* pre bld src 1 */
			}
			/* for txhd2 force video under osd blend ctrl */
			if (video_is_meson_txhd2_cpu())
				max_cnt = 2;
			for (icnt = 0; icnt < max_cnt; icnt++)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(post_blend_reg[icnt]
					+ vpp_off,
					port_val[icnt]);

			set_value = vpp_misc_set;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			if (get_force_bypass_from_prebld_to_vadj1() &&
			    for_amdv_certification()) {
				/* t3/t5w/t6w/a9, 1d93 bit0 -> 1d26 bit8*/
				set_value |= (1 << 8);
			}
#endif
			if (vd_layer[0].pre_blend_en ||
			    vd_layer[1].pre_blend_en ||
			    vd_layer[2].pre_blend_en)
				set_value |= VPP_PREBLEND_EN;
			if (vd_layer[0].post_blend_en ||
			    vd_layer[1].post_blend_en ||
			    vd_layer[2].post_blend_en)
				set_value |= VPP_POSTBLEND_EN;

			if (mode & COMPOSE_MODE_BYPASS_CM)
				set_value &= ~VPP_CM_ENABLE;
			set_value |= VPP_POSTBLEND_EN;
			set_value |= VPP_PREBLEND_EN;
			if (osd_preblend_en) {
				set_value |= VPP_VD1_POSTBLEND;
				set_value |= VPP_VD1_PREBLEND;
			}

			/* t5d bit 9:11 used by wm ctrl, chip after g12 not used bit 9:11, mask it*/
			set_value &= 0xfffff1ff;
			set_value |= (vpp_misc_save & 0xe00);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(VPP_MISC + vpp_off,
				set_value);
			if (cur_dev->frm2fld_support &&
				vinfo->field_height != vinfo->height) {
				cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPP_MISC,
					1, 4, 1);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPP_MISC,
					0, 5, 1);
			}
		}
	} else if (vpp_misc_save != vpp_misc_set) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(VPP_MISC + vpp_off,
			vpp_misc_set);
	}
	vpp_misc_set_save = vpp_misc_set;

	post_blend_dummy_data_update(vpp_index);

	if (glayer_info[1].layer_support &&
		((vd_layer[1].dispbuf && video2_off_req) ||
	    (!vd_layer[1].dispbuf &&
	     (video1_off_req || video2_off_req))))
		disable_vd2_blend(&vd_layer[1]);

	if (video1_off_req)
		disable_vd1_blend(&vd_layer[0]);
}

static void vd1_matrix_yuv2rgb(int yuv2rgb)
{
	int mat_conv_en = 0;
	static int matrix_save;
	u32 vpp_index = 0;
	int marix_coef[9] = {0};
	if (matrix_save == yuv2rgb)
		return;
	switch (yuv2rgb) {
	case MATRIX_BYPASS:
		mat_conv_en = 0;
		break;
	case YUV2RGB:
		mat_conv_en = 1;
		marix_coef[0] = 0x04ad0000;
		marix_coef[1] = 0x06be04ad;
		marix_coef[2] = 0x1f3f1d63;
		marix_coef[3] = 0x04ad089a;
		marix_coef[4] = 0x00000000;
		marix_coef[5] = 0x0;
		marix_coef[6] = 0x0;
		marix_coef[7] = 0x1fc00e00;
		marix_coef[8] = 0x00001e00;
		break;
	case RGB2YUV:
		mat_conv_en = 1;
		marix_coef[0] = 0x01080204;
		marix_coef[1] = 0x00641f68;
		marix_coef[2] = 0x1ed801c0;
		marix_coef[3] = 0x01c01e88;
		marix_coef[4] = 0x00001fb8;
		marix_coef[5] = 0x00400200;
		marix_coef[6] = 0x00000200;
		marix_coef[7] = 0x0;
		marix_coef[8] = 0x0;
		break;
	case RGB2YUV709:
		mat_conv_en = 1;
		marix_coef[0] = 0x00bb0275;
		marix_coef[1] = 0x003f1f99;
		marix_coef[2] = 0x1ea601c2;
		marix_coef[3] = 0x01c21e67;
		marix_coef[4] = 0x00001fd7;
		marix_coef[5] = 0x00400200;
		marix_coef[6] = 0x00000200;
		marix_coef[7] = 0x0;
		marix_coef[8] = 0x0;
		break;
	case YUV7092RGB:
		mat_conv_en = 1;
		marix_coef[0] = 0x04ac0000;
		marix_coef[1] = 0x073104ac;
		marix_coef[2] = 0x1f251ddd;
		marix_coef[3] = 0x04ac0879;
		marix_coef[4] = 0x0;
		marix_coef[5] = 0x0;
		marix_coef[6] = 0x0;
		marix_coef[7] = 0x7c00600;
		marix_coef[8] = 0x00000600;
		break;
	}
	if (yuv2rgb != MATRIX_BYPASS) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_coef00_01,
			marix_coef[0]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_coef02_10,
			marix_coef[1]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_coef11_12,
			marix_coef[2]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_coef20_21,
			marix_coef[3]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_coef22,
			marix_coef[4]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_offset0_1,
			marix_coef[5]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_offset2,
			marix_coef[6]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_pre_offset0_1,
			marix_coef[7]);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_pre_offset2,
			marix_coef[8]);
	}
	/* vd1_mat_en */
	cur_dev->rdma_func[vpp_index].rdma_wr_bits
		(vd_layer[0].vd_csc_reg.vout_vd1_csc_en_ctrl,
		mat_conv_en, 0, 1);

	/* enable latch for c5 */
	if (cur_dev->display_module == C3_DISPLAY_MODULE &&
			video_is_after_meson_c5_cpu())
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(vd_layer[0].vd_csc_reg.vout_vd1_csc_en_ctrl,
			1, 7, 1);
	matrix_save = yuv2rgb;
}

void vd_csc_setting(struct video_layer_s *layer,
		    struct vframe_s *vf)
{
	if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		if (!video_is_meson_c3_cpu() ||
			!video_is_meson_c5_cpu()) {
			bool is_rgb = false;

			if (vf && (vf->type & VIDTYPE_RGB_444 ||
				vf->type & VIDTYPE_VIU_444))
				is_rgb = true;
			if (is_rgb)
				vd1_matrix_yuv2rgb(RGB2YUV709);
		}
	}
}

void vpp_blend_update_c3(const struct vinfo_s *vinfo)
{
	static u32 vd1_enabled;
	static int save_setting = -1;
	int video1_off_req = 0;
	unsigned long flags;
	u32 vpp_index = 0;

	if (video_is_after_meson_c5_cpu()) {
		check_video_pattern_output();
		check_postblend_pattern_output();
	}

	if (vd1_matrix != save_setting) {
		if (video_is_meson_c3_cpu())
			vd1_matrix_yuv2rgb(vd1_matrix);

		save_setting = vd1_matrix;
	}

	if (vinfo && vinfo->mode != VMODE_INVALID) {
		u32 read_value = cur_dev->rdma_func[vpp_index].rdma_rd
			(cur_dev->vout_blend_reg.vpu_vout_blend_size);
		if ((vinfo->field_height | (vinfo->width << 16))
			!= read_value) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(cur_dev->vout_blend_reg.vpu_vout_blend_size,
				 vinfo->field_height, 0, 13);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(cur_dev->vout_blend_reg.vpu_vout_blend_size,
				vinfo->width, 16, 13);
		}
	}
	spin_lock_irqsave(&video_onoff_lock, flags);
	if (likely(vd_layer[0].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
		/* state change for video layer enable/disable */
		if (vd_layer[0].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
			/*
			 * the video layer is enabled one vsync later,assumming
			 * all registers are ready from RDMA.
			 */
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_ON_PENDING) {
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncEnableVideoLayer\n");
		} else if (vd_layer[0].onoff_state ==
			VIDEO_ENABLE_STATE_OFF_REQ) {
			vd_layer[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
			if (vd_layer[0].global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("VIDEO: VsyncDisableVideoLayer\n");
			video1_off_req = 1;
		}
	}
	spin_unlock_irqrestore(&video_onoff_lock, flags);
	if ((vd_layer[0].global_output == 0 && !vd_layer[0].force_black) ||
	    vd_layer[0].force_disable) {
		vd_layer[0].enabled = 0;
	} else {
		vd_layer[0].enabled = vd_layer[0].enabled_status_saved;
	}
	if (vd1_enabled != vd_layer[0].enabled ||
		video1_off_req) {
		if (vd_layer[0].enabled) {
			video_prop_status &= ~VIDEO_PROP_CHANGE_DISABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_ENABLE;
		} else {
			video_prop_status &= ~VIDEO_PROP_CHANGE_ENABLE;
			video_prop_status |= VIDEO_PROP_CHANGE_DISABLE;
		}
		if (vd_layer[0].global_debug & DEBUG_FLAG_TRACE_EVENT)
			pr_info("VD1 enable/disable status changed: %s->%s.\n",
				vd1_enabled ? "enable" : "disable",
				vd_layer[0].enabled ? "enable" : "disable");
		vd1_enabled = vd_layer[0].enabled;
		if (vd1_enabled)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(cur_dev->vout_blend_reg.vpu_vout_blend_ctrl, 1, 0, 1);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(cur_dev->vout_blend_reg.vpu_vout_blend_ctrl, 0, 0, 1);
		if (video1_off_req || !vd1_enabled)
			disable_vd1_blend(&vd_layer[0]);
	}
}

void vppx_vd_blend_setting(struct video_layer_s *layer, struct blend_setting_s *setting)
{
	u32 vpp_index;
	u32 vd_size_mask = 0x1fff;
	struct hw_vppx_blend_reg_s *vppx_blend_reg;

	if (!setting || layer->layer_id == 0)
		return;
	vpp_index = layer->vpp_index;
	if (vpp_index > VPP2)
		return;

	if (video_is_meson_a9_cpu())
		vppx_blend_reg = &vppx_blend_reg_a9_array[vpp_index - 1];
	else
		vppx_blend_reg = &vppx_blend_reg_array[vpp_index - 1];
	/* vppx blend setting */
	cur_dev->rdma_func[vpp_index].rdma_wr
		(vppx_blend_reg->vpp_bld_din0_hscope,
		((setting->postblend_h_start & vd_size_mask)
		<< VPP_VD1_START_BIT) |
		((setting->postblend_h_end & vd_size_mask)
		<< VPP_VD1_END_BIT));

	cur_dev->rdma_func[vpp_index].rdma_wr
		(vppx_blend_reg->vpp_bld_din0_vscope,
		((setting->postblend_v_start & vd_size_mask)
		<< VPP_VD1_START_BIT) |
		((setting->postblend_v_end & vd_size_mask)
		<< VPP_VD1_END_BIT));
}

static void vpp1_blend_update_s5(const struct vinfo_s *vinfo, u32 vpp_index)
{
	unsigned long flags;
	int videox_off_req = 0;
	bool force_flush = false;
	static u32 blend_en_status_save;
	static u32 osd_en_status_save;

	if (vd_layer_vpp[0].vpp_index != VPP0) {
		spin_lock_irqsave(&videox_vpp1_onoff_lock, flags);
		if (likely(vd_layer_vpp[0].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer2 enable/disable */
			if (vd_layer_vpp[0].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 2
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer_vpp[0].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (vd_layer_vpp[0].dispbuf)
					vd_layer_vpp[0].vppx_blend_en = 1;
				vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer_vpp[0].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
					vpu_delay_work_flag |=
						VPU_VIDEO_LAYER2_CHANGED;
#endif
				if (vd_layer_vpp[0].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer2\n");
				force_flush = true;
			} else if (vd_layer_vpp[0].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer_vpp[0].vppx_blend_en = 0;
				vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer_vpp[0].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
					vpu_delay_work_flag |=
						VPU_VIDEO_LAYER2_CHANGED;
#endif
				if (vd_layer_vpp[0].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer2\n");
				videox_off_req = 1;
				force_flush = true;
			}
		} else if (vd_layer_vpp[0].enabled) {
			if (vd_layer_vpp[0].dispbuf)
				vd_layer_vpp[0].vppx_blend_en = 1;
		}
		spin_unlock_irqrestore(&videox_vpp1_onoff_lock, flags);
	}

	if (vd_layer_vpp[0].vpp_index != VPP0) {
		if (vd_layer_vpp[0].global_output == 0 ||
			vd_layer_vpp[0].force_disable ||
			black_threshold_check(1)) {
			if (vd_layer_vpp[0].enabled)
				force_flush = true;
			vd_layer_vpp[0].enabled = 0;
			vd_layer_vpp[0].vppx_blend_en = 0;
		} else {
			if (vd_layer_vpp[0].enabled != vd_layer_vpp[0].enabled_status_saved)
				force_flush = true;
			vd_layer_vpp[0].enabled = vd_layer_vpp[0].enabled_status_saved;
			if (vd_layer_vpp[0].enabled) {
				if (vd_layer_vpp[0].dispbuf)
					vd_layer_vpp[0].vppx_blend_en = 1;
			} else {
				vd_layer_vpp[0].vppx_blend_en = 0;
			}
		}
	}
	if (vd_layer_vpp[0].vpp_index != VPP0 &&
		blend_en_status_save != vd_layer_vpp[0].vppx_blend_en)
		force_flush = true;

	/* check vpp1 osd */
	if (update_osd_vpp1_bld_ctrl) {
		if (osd_vpp1_bld_ctrl != osd_en_status_save)
			force_flush = true;
		osd_en_status_save = osd_vpp1_bld_ctrl;
	}

	if (force_vpp_blend_update) {
		force_flush = true;
		force_vpp_blend_update = false;
	}
	force_flush |= update_vpp1_input_info(vinfo);

	if (force_flush)
		vpp1_post_blend_update_s5(vinfo);

	blend_en_status_save = vd_layer_vpp[0].vppx_blend_en;
	if (vd_layer_vpp[0].vpp_index != VPP0 &&
	    videox_off_req) {
		if (vd_layer_vpp[0].layer_id == 1)
			disable_vd2_blend(&vd_layer_vpp[0]);
	}
}

void vpp1_blend_update(u32 vpp_index)
{
	unsigned long flags;
	int videox_off_req = 0;
	bool force_flush = false;
	u32 vd_path_start_sel;
	u32 vd_path_msic_ctrl;
	u32 vpp1_blend_ctrl = 0, vpp1_blend_ctrl_save = 0;
	u32 blend_en, vd1_premult = 1, osd1_premult = 0;
	u32 layer_id;
	static u32 bld_src1_sel;
	static u32 blend_en_status_save;
	struct hw_vppx_blend_reg_s (*vppx_blend_reg)[MAX_VPP_NUM - 1];

	if (video_is_meson_a9_cpu())
		vppx_blend_reg = &vppx_blend_reg_a9_array;
	else
		vppx_blend_reg = &vppx_blend_reg_array;

	if (vd_layer_vpp[0].vpp_index != VPP0) {
		spin_lock_irqsave(&videox_vpp1_onoff_lock, flags);
		if (likely(vd_layer_vpp[0].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer2 enable/disable */
			if (vd_layer_vpp[0].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 2
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer_vpp[0].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (vd_layer_vpp[0].dispbuf)
					vd_layer_vpp[0].vppx_blend_en = 1;
				vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer_vpp[0].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER2_CHANGED;
#endif
				if (vd_layer_vpp[0].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer2\n");
				force_flush = true;
			} else if (vd_layer_vpp[0].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer_vpp[0].vppx_blend_en = 0;
				vd_layer_vpp[0].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer_vpp[0].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER2_CHANGED;
#endif
				if (vd_layer_vpp[0].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer2\n");
				videox_off_req = 1;
				force_flush = true;
			}
		} else if (vd_layer_vpp[0].enabled) {
			if (vd_layer_vpp[0].dispbuf)
				vd_layer_vpp[0].vppx_blend_en = 1;
		}
		spin_unlock_irqrestore(&videox_vpp1_onoff_lock, flags);
	}

	if (vd_layer_vpp[0].vpp_index != VPP0) {
		if (vd_layer_vpp[0].global_output == 0 ||
		    vd_layer_vpp[0].force_disable ||
		    black_threshold_check(1)) {
			if (vd_layer_vpp[0].enabled)
				force_flush = true;
			vd_layer_vpp[0].enabled = 0;
			vd_layer_vpp[0].vppx_blend_en = 0;
		} else {
			if (vd_layer_vpp[0].enabled != vd_layer_vpp[0].enabled_status_saved)
				force_flush = true;
			vd_layer_vpp[0].enabled = vd_layer_vpp[0].enabled_status_saved;
			if (vd_layer_vpp[0].enabled) {
				if (vd_layer_vpp[0].dispbuf)
					vd_layer_vpp[0].vppx_blend_en = 1;
			} else {
				vd_layer_vpp[0].vppx_blend_en = 0;
			}
		}
	}

	if (force_vpp_blend_update) {
		force_flush = true;
		if (!videox_off_req)
			videox_off_req = blend_en_status_save ? 0 : 1;
		force_vpp_blend_update = false;
	}
	layer_id = vd_layer_vpp[0].layer_id;
	if ((vd_layer_vpp[0].vpp_index != VPP0) &&
		(blend_en_status_save != vd_layer_vpp[0].vppx_blend_en ||
		force_flush)) {
		if (videox_off_req)
			bld_src1_sel = 0;
		else
			bld_src1_sel = 1;

		/* 1:vd1  2:osd1 else :close */
		/* osd1 is top, vd1 is bottom */

		vd_path_msic_ctrl =
			cur_dev->rdma_func[vpp_index].rdma_rd(viu_misc_reg.vd_path_misc_ctrl);
		if (vd_layer_vpp[0].vppx_blend_en) {
			/* vd2 case */
			if (layer_id == 1) {
				/* remove vpp0 */
				vd_path_msic_ctrl &= 0xffffff0f;
				/* set vpp1 */
				vd_path_msic_ctrl |= 2 << 12;
			} else if (layer_id == 2) {
			/* vd3 case */
				vd_path_msic_ctrl &= 0xfffff0ff;
				vd_path_msic_ctrl |= 3 << 16;
			}
			blend_en = 1;
		} else {
			blend_en = 0;
		}

		// VPP1_VD1_BLEND_SRC_CTRL 1:VIU_VPP_VD_DIN3_CTRL 2:VIU_VPP_VD_DIN4_CTRL
		if (video_is_meson_a9_cpu())
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPP1_VD1_BLEND_SRC_CTRL,
				blend_en, 0, 3);
		cur_dev->rdma_func[vpp_index].rdma_wr(viu_misc_reg.vd_path_misc_ctrl,
			vd_path_msic_ctrl);
		/* 0:use vpp0_go_field 1:use vpp1_go_field 2:use vpp2_go_field  */
		vd_path_start_sel = vd_layer_vpp[0].vpp_index;
		if (vd_layer_vpp[0].layer_id == 1)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(viu_misc_reg.path_start_sel,
				vd_path_start_sel, 4, 4);
		else if (vd_layer_vpp[0].layer_id == 2)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(viu_misc_reg.path_start_sel,
				vd_path_start_sel, 8, 4);

	}
	vpp1_blend_ctrl_save =
		cur_dev->rdma_func[vpp_index].rdma_rd
			(vppx_blend_reg[0]->vpp_bld_ctrl);

	if (update_osd_vpp1_bld_ctrl) {
		vpp1_blend_ctrl = bld_src1_sel;
		vpp1_blend_ctrl |= osd_vpp1_bld_ctrl;
	} else {
		vpp1_blend_ctrl = vpp1_blend_ctrl_save;
		/*should reset video control.*/
		vpp1_blend_ctrl &= 0xfffe;
		vpp1_blend_ctrl |= bld_src1_sel;
	}

	vpp1_blend_ctrl |=
		vd1_premult << 16 |
		osd1_premult << 17 |
		(vd_layer_vpp[0].layer_alpha & 0x1ff) << 20 |
		1 << 31;

	if (vpp1_blend_ctrl_save != vpp1_blend_ctrl)
		cur_dev->rdma_func[vpp_index].rdma_wr(vppx_blend_reg[0]->vpp_bld_ctrl,
			vpp1_blend_ctrl);

	blend_en_status_save = vd_layer_vpp[0].vppx_blend_en;
	post_blend_dummy_data_update(vpp_index);
	if (vd_layer_vpp[0].vpp_index != VPP0 &&
	    videox_off_req) {
		if (vd_layer_vpp[0].layer_id == 1)
			disable_vd2_blend(&vd_layer_vpp[0]);
		else if (vd_layer_vpp[0].layer_id == 2)
			disable_vd3_blend(&vd_layer_vpp[0]);
	}
}

void vpp2_blend_update(u32 vpp_index)
{
	unsigned long flags;
	int videox_off_req = 0;
	bool force_flush = false;
	u32 vd_path_start_sel;
	u32 vd_path_msic_ctrl;
	u32 vpp2_blend_ctrl = 0, vpp2_blend_ctrl_save = 0;
	u32 blend_en, vd1_premult = 1, osd1_premult = 0;
	u32 layer_id;
	static u32 bld_src1_sel;
	static u32 blend_en_status_save;
	struct hw_vppx_blend_reg_s *vppx_blend_reg;

	if (video_is_meson_a9_cpu())
		vppx_blend_reg = vppx_blend_reg_a9_array;
	else
		vppx_blend_reg = vppx_blend_reg_array;

	if (vd_layer_vpp[1].vpp_index != VPP0) {
		spin_lock_irqsave(&videox_vpp2_onoff_lock, flags);
		if (likely(vd_layer_vpp[1].onoff_state != VIDEO_ENABLE_STATE_IDLE)) {
			/* state change for video layer3 enable/disable */
			if (vd_layer_vpp[1].onoff_state == VIDEO_ENABLE_STATE_ON_REQ) {
				/*
				 * the video layer 3
				 * is enabled one vsync later, assumming
				 * all registers are ready from RDMA.
				 */
				vd_layer_vpp[1].onoff_state = VIDEO_ENABLE_STATE_ON_PENDING;
			} else if (vd_layer_vpp[1].onoff_state ==
				VIDEO_ENABLE_STATE_ON_PENDING) {
				if (vd_layer_vpp[1].dispbuf)
					vd_layer_vpp[1].vppx_blend_en = 1;
				vd_layer_vpp[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer_vpp[1].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER3_CHANGED;
#endif
				if (vd_layer_vpp[1].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncEnableVideoLayer3\n");
				force_flush = true;
			} else if (vd_layer_vpp[1].onoff_state ==
				VIDEO_ENABLE_STATE_OFF_REQ) {
				vd_layer_vpp[1].vppx_blend_en = 0;
				vd_layer_vpp[1].onoff_state = VIDEO_ENABLE_STATE_IDLE;
				vd_layer_vpp[1].onoff_time = jiffies_to_msecs(jiffies);
#ifdef CONFIG_AMLOGIC_VPU
				vpu_delay_work_flag |=
					VPU_VIDEO_LAYER3_CHANGED;
#endif
				if (vd_layer_vpp[1].global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info("VIDEO: VsyncDisableVideoLayer3\n");
				videox_off_req = 1;
				force_flush = true;
			}
		} else if (vd_layer_vpp[1].enabled) {
			if (vd_layer_vpp[1].dispbuf)
				vd_layer_vpp[1].vppx_blend_en = 1;
		}
		spin_unlock_irqrestore(&videox_vpp2_onoff_lock, flags);
	}

	if (vd_layer_vpp[1].vpp_index != VPP0) {
		if (vd_layer_vpp[1].global_output == 0 ||
		    vd_layer_vpp[1].force_disable ||
		    black_threshold_check(2)) {
			if (vd_layer_vpp[1].enabled)
				force_flush = true;
			vd_layer_vpp[1].enabled = 0;
			vd_layer_vpp[1].vppx_blend_en = 0;
		} else {
			if (vd_layer_vpp[1].enabled != vd_layer_vpp[1].enabled_status_saved)
				force_flush = true;
			vd_layer_vpp[1].enabled = vd_layer_vpp[1].enabled_status_saved;
			if (vd_layer_vpp[1].enabled) {
				if (vd_layer_vpp[1].dispbuf)
					vd_layer_vpp[1].vppx_blend_en = 1;
			} else {
				vd_layer_vpp[1].vppx_blend_en = 0;
			}
		}
	}

	if (force_vpp_blend_update) {
		force_flush = true;
		if (!videox_off_req)
			videox_off_req = blend_en_status_save ? 0 : 1;
		force_vpp_blend_update = false;
	}
	layer_id = vd_layer_vpp[1].layer_id;
	if (vd_layer_vpp[1].vpp_index != VPP0 &&
		(blend_en_status_save != vd_layer_vpp[1].vppx_blend_en ||
		force_flush)) {
		if (videox_off_req)
			bld_src1_sel = 0;
		else
			bld_src1_sel = 1;
		/* 1:vd1  2:osd1 else :close */
		/* osd1 is top, vd1 is bottom */

		vd_path_msic_ctrl =
			cur_dev->rdma_func[vpp_index].rdma_rd(viu_misc_reg.vd_path_misc_ctrl);
		if (vd_layer_vpp[1].vppx_blend_en) {
			/* vd3 case */
			if (layer_id == 2) {
				/* remove vpp0 */
				vd_path_msic_ctrl &= 0xfffff0ff;
				/* set vpp2 */
				vd_path_msic_ctrl |= 3 << 16;
			}
			blend_en = 1;
		} else {
			blend_en = 0;
		}
		cur_dev->rdma_func[vpp_index].rdma_wr(viu_misc_reg.vd_path_misc_ctrl,
			vd_path_msic_ctrl);
		/* 0:use vpp0_go_field 1:use vpp1_go_field 2:use vpp2_go_field */
		vd_path_start_sel = vd_layer_vpp[1].vpp_index;

		cur_dev->rdma_func[vpp_index].rdma_wr_bits(viu_misc_reg.path_start_sel,
			vd_path_start_sel, 8, 4);
	}

	vpp2_blend_ctrl_save =
		cur_dev->rdma_func[vpp_index].rdma_rd
			(vppx_blend_reg[1].vpp_bld_ctrl);

	if (update_osd_vpp2_bld_ctrl) {
		vpp2_blend_ctrl = bld_src1_sel;
		vpp2_blend_ctrl |= osd_vpp2_bld_ctrl;
	} else {
		vpp2_blend_ctrl = vpp2_blend_ctrl_save;
		/*should reset video control.*/
		vpp2_blend_ctrl &= 0xfffe;
		vpp2_blend_ctrl |= bld_src1_sel;
	}

	vpp2_blend_ctrl |=
		vd1_premult << 16 |
		osd1_premult << 17 |
		(vd_layer_vpp[1].layer_alpha & 0x1ff) << 20 |
		1 << 31;

	if (vpp2_blend_ctrl_save != vpp2_blend_ctrl)
		cur_dev->rdma_func[vpp_index].rdma_wr(vppx_blend_reg[1].vpp_bld_ctrl,
			vpp2_blend_ctrl);

	blend_en_status_save = vd_layer_vpp[1].vppx_blend_en;
	post_blend_dummy_data_update(vpp_index);
	if (vd_layer_vpp[1].vpp_index != VPP0 &&
	    videox_off_req) {
		if (vd_layer_vpp[1].layer_id == 2)
			disable_vd3_blend(&vd_layer_vpp[1]);
	}
}

void vppx_blend_update(const struct vinfo_s *vinfo, u32 vpp_index)
{
	struct hw_vppx_blend_reg_s (*vppx_blend_reg)[MAX_VPP_NUM - 1];

	if (video_is_meson_a9_cpu())
		vppx_blend_reg = &vppx_blend_reg_a9_array;
	else
		vppx_blend_reg = &vppx_blend_reg_array;

	if (cur_dev->display_module == S5_DISPLAY_MODULE &&
		cur_dev->is_tv_panel) {
		vpp1_blend_update_s5(vinfo, vpp_index);
		return;
	}
	if (vinfo && vinfo->mode != VMODE_INVALID) {
		u32 read_value;

		read_value = cur_dev->rdma_func[vpp_index].rdma_rd
			(vppx_blend_reg[vpp_index - VPP1]->vpp_bld_out_size);
		if (((vinfo->field_height << 16) | vinfo->width)
			!= read_value)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vppx_blend_reg[vpp_index - VPP1]->vpp_bld_out_size,
				((vinfo->field_height << 16) | vinfo->width));
	}

	if (vpp_index == VPP1)
		vpp1_blend_update(vpp_index);
	else if (vpp_index == VPP2)
		vpp2_blend_update(vpp_index);
}

/*********************************************************
 * frame canvas APIs
 *********************************************************/
static void update_nr_pps_scaler(struct video_layer_s *layer, struct vframe_s *vf)
{
	if (vf) {
		layer->nr_pps_h_scaler_rate = vf->dpss_pps_dsx;
		layer->nr_pps_v_scaler_rate = vf->dpss_pps_dsy;
	} else {
		layer->nr_pps_h_scaler_rate = 0;
		layer->nr_pps_v_scaler_rate = 0;
	}
}

static bool get_frc_link_property_change(u32 layer_id)
{
	bool ret = false;

#ifdef AMLOGIC_MEDIA_DPSS
	ret = get_mc_link_property_change() &&
		!(vd_layer[layer_id].next_frame_par->vscale_skip_count > 0 ||
		vd_layer[layer_id].next_frame_par->nocomp);
#endif
	return ret;
}

static bool is_vframe_changed
	(u8 layer_id,
	struct vframe_s *cur_vf,
	struct vframe_s *new_vf)
{
	u32 old_flag, new_flag;

	if (cur_vf && new_vf &&
	    (cur_vf->ratio_control & DISP_RATIO_ADAPTED_PICMODE) &&
	    cur_vf->ratio_control == new_vf->ratio_control &&
	    memcmp(&cur_vf->pic_mode, &new_vf->pic_mode,
		   sizeof(struct vframe_pic_mode_s)))
		return true;
	else if (cur_vf &&
		 memcmp(&cur_vf->pic_mode, &gpic_info[layer_id],
			sizeof(struct vframe_pic_mode_s)))
		return true;

	if (glayer_info[layer_id].proc_3d_type != process_3d_type)
		return true;
	if (cur_vf && new_vf &&
	    (((cur_vf->type & VIDTYPE_COMPRESS) &&
	      ((cur_vf->compWidth != new_vf->compWidth ||
	       cur_vf->compHeight != new_vf->compHeight) ||
	       (cur_vf->flag & VFRAME_FLAG_COMPOSER_DONE) !=
	       (new_vf->flag & VFRAME_FLAG_COMPOSER_DONE))) ||
	    (cur_vf->flag & VFRAME_FLAG_FIX_TUNNEL) !=
	    (new_vf->flag & VFRAME_FLAG_FIX_TUNNEL) ||
	    (cur_vf->flag & VFRAME_FLAG_HIGH_BANDWIDTH) !=
	    (new_vf->flag & VFRAME_FLAG_HIGH_BANDWIDTH) ||
	    (cur_vf->flag & VFRAME_FLAG_PC_MODE) !=
	    (new_vf->flag & VFRAME_FLAG_PC_MODE) ||
	    (cur_vf->type_ext & VIDTYPE_EXT_HIGH_BANDWIDTH) !=
	    (new_vf->type_ext & VIDTYPE_EXT_HIGH_BANDWIDTH) ||
	    (cur_vf->type_ext & VIDTYPE_EXT_FRC_LINK) !=
	    (new_vf->type_ext & VIDTYPE_EXT_FRC_LINK) ||
	    (cur_vf->dpss_flg & DPSS_FLG_ROTATE_DONE) !=
	    (new_vf->dpss_flg & DPSS_FLG_ROTATE_DONE) ||
	     cur_vf->bufWidth != new_vf->bufWidth ||
	     cur_vf->width != new_vf->width ||
	     cur_vf->height != new_vf->height ||
	     cur_vf->sar_width != new_vf->sar_width ||
	     cur_vf->sar_height != new_vf->sar_height ||
	     cur_vf->bitdepth != new_vf->bitdepth ||
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN
	     cur_vf->trans_fmt != new_vf->trans_fmt ||
#endif
	     cur_vf->ratio_control != new_vf->ratio_control ||
	     ((cur_vf->type_backup & VIDTYPE_INTERLACE) !=
	      (new_vf->type_backup & VIDTYPE_INTERLACE)) ||
	     cur_vf->type != new_vf->type ||
	     get_frc_link_property_change(layer_id) ||
	     ((is_src_crop_valid(cur_vf->src_crop) &&
	     is_src_crop_valid(new_vf->src_crop) &&
	     (cur_vf->src_crop.top != new_vf->src_crop.top ||
	     cur_vf->src_crop.left != new_vf->src_crop.left ||
	     cur_vf->src_crop.bottom != new_vf->src_crop.bottom ||
	     cur_vf->src_crop.right != new_vf->src_crop.right)) ||
	     (is_src_crop_valid(cur_vf->src_crop) &&
	     !is_src_crop_valid(new_vf->src_crop)) ||
	     (!is_src_crop_valid(cur_vf->src_crop) &&
	     is_src_crop_valid(new_vf->src_crop)) ||
	     cur_vf->dpss_pps_dsx != new_vf->dpss_pps_dsx ||
	     cur_vf->dpss_pps_dsy != new_vf->dpss_pps_dsy)))
		return true;

	if (cur_vf && new_vf) {
		old_flag = cur_vf->flag & VFRAME_FLAG_DISP_ATTR_MASK;
		new_flag = new_vf->flag & VFRAME_FLAG_DISP_ATTR_MASK;
		if (old_flag != new_flag)
			return true;
		/* check di attr */
		if (cur_vf->di_flag != new_vf->di_flag)
			return true;
	}
	return false;
}

bool is_picmode_changed(u8 layer_id, struct vframe_s *vf)
{
	if (vf &&
	    memcmp(&vf->pic_mode, &gpic_info[layer_id],
			sizeof(struct vframe_pic_mode_s)))
		return true;
	return false;
}

static bool is_sr_phase_changed(void)
{
	struct sr_info_s *sr;
	u32 sr0_sharp_sr2_ctrl2;
	u32 sr1_sharp_sr2_ctrl2;
	static u32 sr0_sharp_sr2_ctrl2_pre;
	static u32 sr1_sharp_sr2_ctrl2_pre;
	bool changed = false;
	u32 vpp_index = vd_layer[0].vpp_index;

	if (!cur_dev->aisr_support ||
	    !cur_dev->pps_auto_calc)
		return false;
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return is_sr_phase_changed_s5();

	sr = &sr_info;
	sr0_sharp_sr2_ctrl2 =
		cur_dev->rdma_func[vpp_index].rdma_rd
			(SRSHARP0_SHARP_SR2_CTRL2 + sr->sr_reg_offt);
	sr1_sharp_sr2_ctrl2 =
		cur_dev->rdma_func[vpp_index].rdma_rd
			(SRSHARP1_SHARP_SR2_CTRL2 + sr->sr_reg_offt2);
	sr0_sharp_sr2_ctrl2 &= 0x7fff;
	sr1_sharp_sr2_ctrl2 &= 0x7fff;
	if (sr0_sharp_sr2_ctrl2 != sr0_sharp_sr2_ctrl2_pre ||
	    sr1_sharp_sr2_ctrl2 != sr1_sharp_sr2_ctrl2_pre)
		changed = true;
	sr0_sharp_sr2_ctrl2_pre = sr0_sharp_sr2_ctrl2;
	sr1_sharp_sr2_ctrl2_pre = sr1_sharp_sr2_ctrl2;
	return changed;
}

static bool is_frc_changed(void)
{
	bool changed = false;
#ifdef CONFIG_AMLOGIC_MEDIA_FRC
	static int n2m_worked_pre, n2m_ratio_pre;
	int n2m_worked = 0, n2m_ratio = 0;

	n2m_worked = frc_n2m_worked();
	n2m_ratio  = frc_get_n2m_ratio();
	if (n2m_worked != n2m_worked_pre || n2m_ratio != n2m_ratio_pre)
		changed = true;
	n2m_worked_pre = n2m_worked;
	n2m_ratio_pre = n2m_ratio;
#endif

	return changed;
}

int get_layer_display_canvas(u8 layer_id)
{
	int ret = -1;
	struct video_layer_s *layer = NULL;

	if (layer_id >= MAX_VD_LAYER)
		return -1;
	layer = &vd_layer[layer_id];
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 canvas_id1 = 0, canvas_id2 = 0, canvas_id3 = 0;

		canvas_id1 = (READ_VCBUS_REG(layer->vd_hw_mif_reg.mif0_rmif_ctrl1) >> 9) & 0xff;
		canvas_id2 = (READ_VCBUS_REG(layer->vd_hw_mif_reg.mif1_rmif_ctrl1) >> 9) & 0xff;
		canvas_id3 = (READ_VCBUS_REG(layer->vd_hw_mif_reg.mif2_rmif_ctrl) >> 9) & 0xff;
		ret = canvas_id1 | canvas_id2 << 8 | canvas_id3 << 8;
	} else if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		if (layer_id == MAX_VD_CHAN_S5 - 1)
			layer_id += SLICE_NUM - 1;
		ret = READ_VCBUS_REG(vd_proc_reg.vd_mif_reg[layer_id].vd_if0_canvas0);
	} else {
		ret = READ_VCBUS_REG(layer->vd_mif_reg.vd_if0_canvas0);
	}
	return ret;
}

static void canvas_update_for_mif(struct video_layer_s *layer,
			     struct vframe_s *vf)
{
	struct canvas_s cs0[2], cs1[2], cs2[2];
	u32 *cur_canvas_tbl;
	u8 cur_canvas_id;

	cur_canvas_id = layer->cur_canvas_id;
	cur_canvas_tbl =
		&layer->canvas_tbl[cur_canvas_id][0];

	if (vf->canvas0Addr != (u32)-1) {
		canvas_copy(vf->canvas0Addr & 0xff,
			    cur_canvas_tbl[0]);
		canvas_copy((vf->canvas0Addr >> 8) & 0xff,
			    cur_canvas_tbl[1]);
		canvas_copy((vf->canvas0Addr >> 16) & 0xff,
			    cur_canvas_tbl[2]);
		if (cur_dev->mif_linear) {
			canvas_read(cur_canvas_tbl[0], &cs0[0]);
			canvas_read(cur_canvas_tbl[1], &cs1[0]);
			canvas_read(cur_canvas_tbl[2], &cs2[0]);
			set_vd_mif_linear_cs(layer,
				&cs0[0], &cs1[0], &cs2[0],
				vf,
				0);
			if (layer->mif_setting.block_mode != cs0[0].blkmode) {
				layer->mif_setting.block_mode = cs0[0].blkmode;
				layer->mif_setting.burst_len =
					layer->mif_setting.block_mode == 1 ? 1 : 2;
				if (video_is_meson_a9_cpu() &&
				    layer->mif_setting.block_mode)
					layer->mif_setting.burst_len--;
				vd_set_blk_mode(layer,
					layer->mif_setting.block_mode);
			}
		}
	} else {
		vframe_canvas_set
			(&vf->canvas0_config[0],
			vf->plane_num,
			&cur_canvas_tbl[0]);
		if (cur_dev->mif_linear) {
			set_vd_mif_linear(layer,
				&vf->canvas0_config[0],
				vf->plane_num,
				vf,
				0);
			if (layer->mif_setting.block_mode !=
				vf->canvas0_config[0].block_mode) {
				layer->mif_setting.block_mode =
					vf->canvas0_config[0].block_mode;
				layer->mif_setting.burst_len =
					layer->mif_setting.block_mode == 1 ? 1 : 2;
				if (video_is_meson_a9_cpu() &&
				    layer->mif_setting.block_mode)
					layer->mif_setting.burst_len--;
				vd_set_blk_mode(layer,
					layer->mif_setting.block_mode);
			}
		}
	}
}

static void canvas_update_for_3d(struct video_layer_s *layer,
			     struct vframe_s *vf,
			     struct vpp_frame_par_s *cur_frame_par,
			     struct disp_info_s *disp_info,
			     bool is_mvc)
{
	struct canvas_s cs0[2], cs1[2], cs2[2];
	u32 *cur_canvas_tbl;
	u8 cur_canvas_id;

	cur_canvas_id = layer->cur_canvas_id;
	cur_canvas_tbl =
		&layer->canvas_tbl[cur_canvas_id][0];

	if (vf->canvas1Addr != (u32)-1) {
		canvas_copy
			(vf->canvas1Addr & 0xff,
			cur_canvas_tbl[3]);
		canvas_copy
			((vf->canvas1Addr >> 8) & 0xff,
			cur_canvas_tbl[4]);
		canvas_copy
			((vf->canvas1Addr >> 16) & 0xff,
			cur_canvas_tbl[5]);
		canvas_read(cur_canvas_tbl[3], &cs0[1]);
		canvas_read(cur_canvas_tbl[4], &cs1[1]);
		canvas_read(cur_canvas_tbl[5], &cs2[1]);
		if (cur_dev->mif_linear) {
			if (is_mvc) {
				set_vd_mif_linear_cs(&vd_layer[1],
					&cs0[1], &cs1[1], &cs2[1],
					vf,
					0);
				if (vd_layer[1].mif_setting.block_mode !=
				    cs0[1].blkmode) {
					vd_layer[1].mif_setting.block_mode =
						cs0[1].blkmode;
					vd_layer[1].mif_setting.burst_len =
						vd_layer[1].mif_setting.block_mode == 1 ? 1 : 2;
					if (video_is_meson_a9_cpu() &&
					    vd_layer[1].mif_setting.block_mode)
						vd_layer[1].mif_setting.burst_len--;
					vd_set_blk_mode(&vd_layer[1],
						vd_layer[1].mif_setting.block_mode);
				}
			}
			set_vd_mif_linear_cs(&vd_layer[0],
				&cs0[0], &cs1[0], &cs2[0],
				vf,
				1);
			if (is_mvc)
				set_vd_mif_linear_cs(&vd_layer[1],
					&cs0[0], &cs1[0], &cs2[0],
					vf,
					1);
			if (cur_frame_par && disp_info &&
			    (disp_info->proc_3d_type & MODE_3D_ENABLE) &&
			    (disp_info->proc_3d_type & MODE_3D_TO_2D_R) &&
			    cur_frame_par->vpp_2pic_mode == VPP_SELECT_PIC1) {
				set_vd_mif_linear_cs(&vd_layer[0],
					&cs0[1], &cs1[1], &cs2[1],
					vf,
					0);
				set_vd_mif_linear_cs(&vd_layer[0],
					&cs0[1], &cs1[1], &cs2[1],
					vf,
					1);
				if (is_mvc) {
					set_vd_mif_linear_cs(&vd_layer[1],
						&cs0[1], &cs1[1], &cs2[1],
						vf,
						0);
					set_vd_mif_linear_cs(&vd_layer[1],
						&cs0[1], &cs1[1], &cs2[1],
						vf,
						1);
				}
			}
		}
	} else {
		vframe_canvas_set
			(&vf->canvas1_config[0],
			vf->plane_num,
			&cur_canvas_tbl[3]);
		if (cur_dev->mif_linear) {
			if (is_mvc) {
				set_vd_mif_linear(&vd_layer[1],
					&vf->canvas1_config[0],
					vf->plane_num,
					vf,
					0);
				if (vd_layer[1].mif_setting.block_mode !=
					vf->canvas1_config[0].block_mode) {
					vd_layer[1].mif_setting.block_mode =
						vf->canvas1_config[0].block_mode;
					vd_layer[1].mif_setting.burst_len =
						vd_layer[1].mif_setting.block_mode == 1 ? 1 : 2;
					if (video_is_meson_a9_cpu() &&
					    vd_layer[1].mif_setting.block_mode)
						vd_layer[1].mif_setting.burst_len--;
					vd_set_blk_mode(&vd_layer[1],
						vd_layer[1].mif_setting.block_mode);
				}
			}
			set_vd_mif_linear(&vd_layer[0],
				&vf->canvas0_config[0],
				vf->plane_num,
				vf,
				1);
			if (is_mvc)
				set_vd_mif_linear(&vd_layer[1],
					&vf->canvas0_config[0],
					vf->plane_num,
					vf,
					1);
			if (cur_frame_par && disp_info &&
			    (disp_info->proc_3d_type & MODE_3D_ENABLE) &&
			    (disp_info->proc_3d_type & MODE_3D_TO_2D_R) &&
			    cur_frame_par->vpp_2pic_mode == VPP_SELECT_PIC1) {
				set_vd_mif_linear(&vd_layer[0],
					&vf->canvas1_config[0],
					vf->plane_num,
					vf,
					0);
				set_vd_mif_linear(&vd_layer[0],
					&vf->canvas1_config[0],
					vf->plane_num,
					vf,
					1);
				if (is_mvc) {
					set_vd_mif_linear(&vd_layer[1],
						&vf->canvas1_config[0],
						vf->plane_num,
						vf,
						0);
					set_vd_mif_linear(&vd_layer[1],
						&vf->canvas1_config[0],
						vf->plane_num,
						vf,
						1);
				}
			}
		}
	}
}

void set_mosaic_axis(u32 pic_index, u32 x_start, u32 y_start,
	u32 x_end, u32 y_end)
{
	if (pic_index < 4) {
		pic_axis_set[pic_index][0] = x_start;
		pic_axis_set[pic_index][1] = y_start;
		pic_axis_set[pic_index][2] = x_end;
		pic_axis_set[pic_index][3] = y_end;
	}
}

void get_mosaic_axis(void)
{
	int i;

	for (i = 0; i < 4; i++) {
		pr_info("pic%d: axis %d, %d, %d, %d\n",
			i, pic_axis_get[i][0], pic_axis_get[i][1],
			pic_axis_get[i][2],
			pic_axis_get[i][3]);
	}
}

static int mosaic_map_to_hw_index(u32 i)
{
	int vpp_mosaic_index0[4] = {0, 1, 2, 3};
	int vpp_mosaic_index1[4] = {0, 2, 1, 3};
	int hw_index = 0;

	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		hw_index = vpp_mosaic_index1[i];
	else
		hw_index = vpp_mosaic_index0[i];

	return hw_index;
}

static void set_mosaic_vframe_info(struct video_layer_s *layer,
	struct disp_info_s *layer_info,
	struct vframe_s *vf)
{
	int i = 0;
	int mirror = 0;

	if (!cur_dev->mosaic_support)
		return;
	if (vf->type_ext & VIDTYPE_EXT_MOSAIC_22 && vf->vc_private) {
		layer->slice_num = 4;
		layer->pi_enable = 0;
		layer->vd1s1_vd2_prebld_en = 0;
		g_mosaic_mode = 1;
		enable_mosaic_mode(layer->vpp_index, 1);
	} else {
		g_mosaic_mode = 0;
		enable_mosaic_mode(layer->vpp_index, 0);
	}
	layer->mosaic_mode = g_mosaic_mode;
	if (layer->mosaic_mode) {
		struct vframe_s *mosaic_vfp[SLICE_NUM] = {NULL, NULL, NULL, NULL};

		for (i = 0; i < SLICE_NUM; i++) {
			struct vframe_s *mosaic_vf;
			int axis[4];

			g_mosaic_frame[i].slice_id = i;
			mosaic_vf = vf->vc_private->mosaic_vf[mosaic_map_to_hw_index(i)];
			g_mosaic_frame[i].vf = mosaic_vf;
			memcpy(&g_mosaic_frame[i].virtual_layer,
				layer,
				sizeof(struct video_layer_s));
			memcpy(&g_mosaic_frame[i].virtual_layer_info,
				layer_info,
				sizeof(struct disp_info_s));

			memcpy(&g_mosaic_frame[i].virtual_layer.vd_hw_vfcd_reg,
			       &g_mosaic_frame[i].reg.vd_hw_vfcd_reg,
			       sizeof(struct hw_vfcd_reg_s));
			memcpy(&g_mosaic_frame[i].virtual_layer.vd_hw_mif_reg,
			       &g_mosaic_frame[i].reg.vd_hw_mif_reg,
			       sizeof(struct hw_mif_reg_s));
			memcpy(&g_mosaic_frame[i].virtual_layer.fg_reg,
			       &g_mosaic_frame[i].reg.fg_reg,
			       sizeof(struct hw_fg_reg_s));
			memcpy(&g_mosaic_frame[i].virtual_layer.pps_reg,
			       &g_mosaic_frame[i].reg.pps_reg,
			       sizeof(struct hw_pps_reg_s));
			memcpy(&g_mosaic_frame[i].virtual_layer.vpp_blend_reg,
			       &g_mosaic_frame[i].reg.vpp_blend_reg,
			       sizeof(struct hw_vpp_blend_reg_s));

			if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
				g_mosaic_frame[i].virtual_layer.frc_link_en = 0;
				g_mosaic_frame[i].virtual_layer.need_disable_frc_link = 0;
				g_mosaic_frame[i].virtual_layer.frc_link_bypass_check = 0;
				g_mosaic_frame[i].virtual_layer.cur_frc_link_mode = 0;
				g_mosaic_frame[i].virtual_layer.frc_link_skip_cnt = 0;
				atomic_set(&g_mosaic_frame[i].virtual_layer.disable_frc_link_done,
					   0);
				g_mosaic_frame[i].virtual_layer_info.vsr_safa_support = false;
				if (i == 0 || i == 1)
					g_mosaic_frame[i].virtual_layer.layer_id = 0;
				else
					g_mosaic_frame[i].virtual_layer.layer_id = 1;
			}
			if (pic_axis_set[i][0] != PIC_AXIS_INVALID) {
				axis[0] = pic_axis_set[i][0];
				axis[1] = pic_axis_set[i][1];
				axis[2] = pic_axis_set[i][2];
				axis[3] = pic_axis_set[i][3];
			} else {
				axis[0] = mosaic_vf->axis[0];
				axis[1] = mosaic_vf->axis[1];
				axis[2] = mosaic_vf->axis[2];
				axis[3] = mosaic_vf->axis[3];
			}
			pic_axis_get[i][0] = axis[0];
			pic_axis_get[i][1] = axis[1];
			pic_axis_get[i][2] = axis[2];
			pic_axis_get[i][3] = axis[3];

			_set_video_window(&g_mosaic_frame[i].virtual_layer_info, axis);
			memcpy(&g_mosaic_frame[i].virtual_layer_info.src_crop,
			       &mosaic_vf->src_crop, sizeof(struct src_crop_s));
			if (is_crop_from_vf(mosaic_vf))
				_set_video_crop(&g_mosaic_frame[i].virtual_layer_info,
					mosaic_vf->crop);
			if (mosaic_vf->flag & VFRAME_FLAG_MIRROR_H)
				mirror = H_MIRROR;
			if (mosaic_vf->flag & VFRAME_FLAG_MIRROR_V)
				mirror |= V_MIRROR;
			_set_video_mirror(&g_mosaic_frame[i].virtual_layer_info, mirror);
			/* disable pip alpha */
			vd_layer[0].alpha_win_en = 0;
			vd_layer[1].alpha_win_en = 0;
			mosaic_vfp[i] = mosaic_vf;
		}
		layer->property_changed = false;
		if (debug_flag & DEBUG_FLAG_PRINT_DISBUF_PER_VSYNC) {
			u32 frame_index[SLICE_NUM] = {0};
			u64 timestamp[SLICE_NUM] = {0};
			struct vframe_s *new_frame = NULL;

			pr_info("VID(%s): new_frame:%p, %p, %p, %p\n",
				__func__,
				mosaic_vfp[0], mosaic_vfp[1], mosaic_vfp[2], mosaic_vfp[3]);
			for (i = 0; i < SLICE_NUM; i++) {
				new_frame = mosaic_vfp[i];
				if (new_frame) {
					frame_index[i] = new_frame->frame_index;
					timestamp[i] = div_u64(new_frame->timestamp,
							       1000000000);
				}
			}
			pr_info("VID(%s): new_frame frame_index:%d, %d, %d, %d; new_frame timestamp:%lld %lld %lld %lld\n",
				 __func__,
				 frame_index[0], frame_index[1], frame_index[2], frame_index[3],
				 timestamp[0], timestamp[1], timestamp[2], timestamp[3]);
		}
	} else {
		for (i = 0; i < SLICE_NUM; i++)
			g_mosaic_frame[i].virtual_layer.mosaic_mode = 0;
	}
}

struct mosaic_frame_s *get_mosaic_vframe_info(u32 slice)
{
	return &g_mosaic_frame[slice];
}

int set_layer_mosaic_display_canvas_s5(struct video_layer_s *layer,
			     struct vframe_s *vf,
			     struct vpp_frame_par_s *cur_frame_par,
			     struct disp_info_s *disp_info,
			     u32 slice,
			     u8 frame_id)
{
	u8 cur_canvas_id;
	bool update_mif = true;
	u8 vpp_index;
	u8 layer_id;
	struct vd_mif_reg_s *vd_mif_reg;
	struct vd_afbc_reg_s *vd_afbc_reg;
	struct mosaic_frame_s *mosaic_frame = NULL;

	layer_id = layer->layer_id;
	if (layer->layer_id != 0 || slice > SLICE_NUM)
		return -1;

	if ((vf->type & VIDTYPE_MVC) && layer_id == 0) {
		pr_info("multi slice not support mvc\n");
		return -1;
	}
	vpp_index = layer->vpp_index;

	cur_canvas_id = layer->cur_canvas_id;
	vd_mif_reg = &vd_proc_reg.vd_mif_reg[slice];
	vd_afbc_reg = &vd_proc_reg.vd_afbc_reg[slice];

	if (frame_id == 0) {
		/* pic 0 & pic 1 */
		if (slice == 0 || slice == 1)
			mosaic_frame = get_mosaic_vframe_info(0);
		else if (slice == 2 || slice == 3)
			mosaic_frame = get_mosaic_vframe_info(1);
	} else if (frame_id == 1) {
		/* pic 2 & pic 3 */
		if (slice == 0 || slice == 1)
			mosaic_frame = get_mosaic_vframe_info(2);
		else if (slice == 2 || slice == 3)
			mosaic_frame = get_mosaic_vframe_info(3);
	}
	if (!mosaic_frame) {
		pr_info("mosaic_frame is NULL\n");
		return -1;
	}
	vf = mosaic_frame->vf;

	/* switch buffer */
	if (!glayer_info[layer_id].need_no_compress &&
	    (vf->type & VIDTYPE_COMPRESS)) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_head_baddr,
			vf->compHeadAddr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_body_baddr,
			vf->compBodyAddr >> 4);
	}

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (layer_id == 0 &&
	    is_di_post_mode(vf) &&
	    is_di_post_link_on())
		update_mif = false;
#endif
	if (vf->canvas0Addr == 0)
		update_mif = false;

	if (update_mif) {
		canvas_update_for_mif_mosaic(layer, vf, slice, frame_id);
		/* not really used */
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_canvas0,
			mosaic_frame->disp_canvas[cur_canvas_id]);

#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		layer->next_canvas_id = layer->cur_canvas_id ? 0 : 1;
#endif
	}
	return 0;
}

int set_layer_slice_display_canvas_s5(struct video_layer_s *layer,
			     struct vframe_s *vf,
			     struct vpp_frame_par_s *cur_frame_par,
			     struct disp_info_s *disp_info,
			     u32 slice, u32 line)
{
	u32 *cur_canvas_tbl;
	u8 cur_canvas_id;
	bool update_mif = true;
	u8 vpp_index;
	u8 layer_id;
	struct vd_mif_reg_s *vd_mif_reg;
	struct vd_afbc_reg_s *vd_afbc_reg;

	layer_id = layer->layer_id;
	if (layer->layer_id != 0 || slice > SLICE_NUM)
		return -1;

	if ((vf->type & VIDTYPE_MVC) && layer_id == 0) {
		pr_info("multi slice not support mvc\n");
		return -1;
	}
	vpp_index = layer->vpp_index;

	cur_canvas_id = layer->cur_canvas_id;
	cur_canvas_tbl =
		&layer->canvas_tbl[cur_canvas_id][0];
	vd_mif_reg = &vd_proc_reg.vd_mif_reg[slice];
	vd_afbc_reg = &vd_proc_reg.vd_afbc_reg[slice];

	/* switch buffer */
	if (!glayer_info[layer_id].need_no_compress &&
	    (vf->type & VIDTYPE_COMPRESS)) {
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_head_baddr,
			vf->compHeadAddr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_body_baddr,
			vf->compBodyAddr >> 4);
	}

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (layer_id == 0 &&
	    is_di_post_mode(vf) &&
	    is_di_post_link_on())
		update_mif = false;
#endif
	if (vf->canvas0Addr == 0)
		update_mif = false;

	if (update_mif) {
		canvas_update_for_mif_slice(layer, vf, slice);
		vpp_trace_vframe("swap_vf", (void *)vf, vf->type, vf->flag, layer_id, 0);
		if (layer->global_debug & DEBUG_FLAG_PRINT_FRAME_DETAIL) {
			struct canvas_s tmp;

			canvas_read(cur_canvas_tbl[0], &tmp);
			pr_info("%s %d: vf:%p, frame_index=%d, y:%02x, adr:0x%lx, canvas0Addr:%x, pnum:%d, type:%x, flag:%x, afbc:0x%lx-0x%lx, vf->vf_ext:%px, line:%d\n",
				__func__, layer_id, vf,
				vf->frame_index,
				cur_canvas_tbl[0], tmp.addr,
				vf->canvas0Addr, vf->plane_num,
				vf->type, vf->flag,
				vf->compHeadAddr, vf->compBodyAddr,
				vf->vf_ext, line);
		}

		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_canvas0,
			layer->disp_canvas[cur_canvas_id][0]);

		if (cur_frame_par &&
		    cur_frame_par->vpp_2pic_mode == 1) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas1,
				layer->disp_canvas[cur_canvas_id][0]);
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas1,
				layer->disp_canvas[cur_canvas_id][1]);
		}
		if (cur_frame_par && disp_info &&
		    (disp_info->proc_3d_type & MODE_3D_ENABLE) &&
		    (disp_info->proc_3d_type & MODE_3D_TO_2D_R) &&
		    cur_frame_par->vpp_2pic_mode == VPP_SELECT_PIC1) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas0,
				layer->disp_canvas[cur_canvas_id][1]);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas1,
				layer->disp_canvas[cur_canvas_id][1]);
		}
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		layer->next_canvas_id = layer->cur_canvas_id ? 0 : 1;
#endif
	}
	return 0;
}

static int set_layer_display_canvas_t6w(struct video_layer_s *layer,
			     struct vframe_s *vf,
			     struct vpp_frame_par_s *cur_frame_par,
			     struct disp_info_s *disp_info, u32 line)
{
	u32 *cur_canvas_tbl;
	u8 cur_canvas_id;
	bool is_mvc = false;
	bool update_mif = true;
	u8 vpp_index = layer->vpp_index;
	u8 layer_id;
	struct hw_mif_reg_s *vd_mif_reg;
	struct hw_mif_reg_s *vd_mif_reg_mvc;
	struct hw_vfcd_reg_s *vd_vfcd_reg;
	rdma_wr_op rdma_wr = cur_dev->rdma_func[vpp_index].rdma_wr;
	rdma_wr_bits_op rdma_wr_bits = cur_dev->rdma_func[vpp_index].rdma_wr_bits;

	layer_id = layer->layer_id;

	if ((vf->type & VIDTYPE_MVC) && layer_id == 0)
		is_mvc = true;

	cur_canvas_id = layer->cur_canvas_id;
	cur_canvas_tbl =
		&layer->canvas_tbl[cur_canvas_id][0];

	vd_mif_reg = &layer->vd_hw_mif_reg;
	vd_vfcd_reg = &layer->vd_hw_vfcd_reg;
	vd_mif_reg_mvc = &vd_layer[1].vd_hw_mif_reg;

	/* switch buffer */
	parse_vframe_format(layer, vf);
	layer->mif_info_setting.is_mvc = is_mvc;
	layer->mif_info_setting.id = layer_id;

	if (glayer_info[0].reverse) {
		layer->mif_info_setting.mif_x_rev = 1;
		layer->mif_info_setting.mif_y_rev = 1;
	} else if (glayer_info[0].mirror == H_MIRROR) {
		layer->mif_info_setting.mif_x_rev = 1;
		layer->mif_info_setting.mif_y_rev = 0;
	} else if (glayer_info[0].mirror == V_MIRROR) {
		layer->mif_info_setting.mif_x_rev = 0;
		layer->mif_info_setting.mif_y_rev = 1;
	}  else {
		layer->mif_info_setting.mif_x_rev = 0;
		layer->mif_info_setting.mif_y_rev = 0;
	}
	if (!glayer_info[layer_id].need_no_compress &&
	    (vf->type & VIDTYPE_COMPRESS)) {
		/*coverity[overrun-local]*/
		if (is_compress_afbcd(layer)) {
			rdma_wr(vd_vfcd_reg->vfcd_afbc_head_baddr,
				vf->compHeadAddr >> 4);
			rdma_wr(vd_vfcd_reg->vfcd_afbc_body_baddr,
				vf->compBodyAddr >> 4);
		} else {
			/* luma */
			if (vf->afrc_info.luma_header_en)
				rdma_wr(vd_vfcd_reg->vfcd_afbc_head_baddr,
					vf->afrc_info.luma_head_addr >> 4);
			rdma_wr(vd_vfcd_reg->vfcd_afbc_body_baddr,
				vf->afrc_info.luma_body_addr >> 4);
			/* chrm */
			if (vf->afrc_info.chrm_header_en)
				rdma_wr(vd_vfcd_reg->vfcd_afrc_chrm_head_baddr,
					vf->afrc_info.chrm_head_addr >> 4);
			rdma_wr(vd_vfcd_reg->vfcd_afrc_chrm_body_baddr,
				vf->afrc_info.chrm_body_addr >> 4);
			/* mmu addr */
			if (vf->afrc_info.mmu_mode_en) {
				rdma_wr(vd_vfcd_reg->vfcd_mmu_baddr0,
					vf->afrc_info.mmu_baddr0);
				rdma_wr(vd_vfcd_reg->vfcd_mmu_baddr1,
					vf->afrc_info.mmu_baddr1);
			}
		}
	}

	if (vf->canvas0Addr == 0)
		update_mif = false;

	if (update_mif) {
		canvas_update_for_mif(layer, vf);

		vpp_trace_vframe("swap_vf", (void *)vf, vf->type, vf->flag, layer_id, 0);
		if (layer_id == 0 &&
		    (is_mvc || process_3d_type))
			canvas_update_for_3d(layer, vf,
				cur_frame_par, disp_info,
				is_mvc);

		rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl1,
			layer->disp_canvas[cur_canvas_id][0] & 0xff, 9, 8);
		rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl1,
			(layer->disp_canvas[cur_canvas_id][0] >> 8) & 0xff, 9, 8);
		rdma_wr_bits(vd_mif_reg->mif2_rmif_ctrl,
			(layer->disp_canvas[cur_canvas_id][0] >> 16) & 0xff, 9, 8);

		if (is_mvc) {
			rdma_wr_bits(vd_mif_reg_mvc->mif0_rmif_ctrl1,
				layer->disp_canvas[cur_canvas_id][1], 9, 8);
			rdma_wr_bits(vd_mif_reg_mvc->mif1_rmif_ctrl1,
				(layer->disp_canvas[cur_canvas_id][1] >> 8) & 0xff, 9, 8);
			rdma_wr_bits(vd_mif_reg_mvc->mif2_rmif_ctrl,
				(layer->disp_canvas[cur_canvas_id][1] >> 16) & 0xff, 9, 8);
		}
		if (cur_frame_par &&
		    cur_frame_par->vpp_2pic_mode == 1) {
			rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl5,
				layer->disp_canvas[cur_canvas_id][0] & 0xff, 7, 8);
			rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl5,
				(layer->disp_canvas[cur_canvas_id][0] >> 8) & 0xff, 20, 8);
		} else {
			rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl5,
				layer->disp_canvas[cur_canvas_id][1] & 0xff, 7, 8);
			rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl5,
				(layer->disp_canvas[cur_canvas_id][1] >> 8) & 0xff, 20, 8);
		}
		if (cur_frame_par && disp_info &&
		    (disp_info->proc_3d_type & MODE_3D_ENABLE) &&
		    (disp_info->proc_3d_type & MODE_3D_TO_2D_R) &&
		    cur_frame_par->vpp_2pic_mode == VPP_SELECT_PIC1) {
			rdma_wr_bits(vd_mif_reg->mif0_rmif_ctrl5,
				layer->disp_canvas[cur_canvas_id][1] & 0xff, 7, 8);
			rdma_wr_bits(vd_mif_reg->mif1_rmif_ctrl5,
				(layer->disp_canvas[cur_canvas_id][1] >> 8) & 0xff, 20, 8);
		}

#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		layer->next_canvas_id = layer->cur_canvas_id ? 0 : 1;
#endif
	}
	if (layer->global_debug & DEBUG_FLAG_PRINT_FRAME_DETAIL) {
		struct canvas_s tmp;

		canvas_read(cur_canvas_tbl[0], &tmp);
		pr_info("%s %d: update_mif %d: vf(%px %p):%d, vsync =%d, frame_index=%d, y:%02x, adr:0x%lx (0x%lx), canvas0:%x, pnum:%d, type:%x, flag:%x, afbc:0x%lx-0x%lx, vf_ext:%px uvm_vf:%px di_flag:%x size:%d %d, vframe size:%d line:%d\n",
			__func__, layer_id, update_mif ? 1 : 0,
			vf, vf, vf->index_disp, layer->display_cnt,
			vf->frame_index, cur_canvas_tbl[0],
			tmp.addr, vf->canvas0_config[0].phy_addr,
			vf->canvas0Addr, vf->plane_num,
			vf->type, vf->flag,
			vf->compHeadAddr, vf->compBodyAddr,
			vf->vf_ext, vf->uvm_vf, vf->di_flag,
			vf->compWidth, vf->width, (u32)sizeof(struct vframe_s), line);
	}
	layer->display_cnt = 0;
	return 0;
}

int set_layer_display_canvas(struct video_layer_s *layer,
			     struct vframe_s *vf,
			     struct vpp_frame_par_s *cur_frame_par,
			     struct disp_info_s *disp_info, u32 line)
{
	u32 *cur_canvas_tbl;
	u8 cur_canvas_id;
	bool is_mvc = false;
	bool update_mif = true;
	u8 vpp_index;
	u8 layer_id;
	u8 layer_index;
	struct vd_mif_reg_s *vd_mif_reg_s5;
	struct vd_mif_reg_s *vd_mif_reg_mvc_s5;
	struct vd_afbc_reg_s *vd_afbc_reg_s5;
	struct hw_vd_reg_s *vd_mif_reg;
	struct hw_vd_reg_s *vd_mif_reg_mvc;
	struct hw_afbc_reg_s *vd_afbc_reg;
	int slice = 0, temp_slice = 0;
	u8 frame_id = 0;

#if IS_ENABLED(CONFIG_AMLOGIC_DEBUG_ATRACE)
	ATRACE_COUNTER("vpp_frame_index", vf->frame_index);
	ATRACE_COUNTER("vpp_frame_index", 0);
	ATRACE_COUNTER("vpp_timestamp",
		       (unsigned long)div_u64(vf->timestamp, 1000000000));
	ATRACE_COUNTER("vpp_timestamp", 0);
#endif
	/* && layer->slice_num > 1*/
	if (layer->layer_id == 0 && cur_dev->display_module == S5_DISPLAY_MODULE) {
		u32 slice_num = 0;
		if (layer->mosaic_mode)
			vd_switch_frm_idx(layer->vpp_index, frame_id);
		/* for t3x always write 2 slice mif/afbc addr */
		if (video_is_meson_t3x_cpu())
			slice_num = 2;
		else
			slice_num = layer->slice_num;
		for (slice = 0; slice < slice_num; slice++) {
			if (layer->vd1s1_vd2_prebld_en &&
				layer->slice_num == 2 &&
				slice == 1)
				/* used vd2 instead */
				temp_slice = SLICE_NUM;
			else
				temp_slice = slice;

			if (layer->mosaic_mode) {
				/* set pic0/1 */
				set_layer_mosaic_display_canvas_s5(layer, vf,
					cur_frame_par, disp_info, temp_slice, frame_id);
			} else {
				set_layer_slice_display_canvas_s5(layer, vf,
					cur_frame_par, disp_info, temp_slice, line);
			}
		}
		if (layer->mosaic_mode) {
			frame_id = 1;
			vd_switch_frm_idx(layer->vpp_index, frame_id);
			for (slice = 0; slice < layer->slice_num; slice++) {
				/* switch frame, set pic2/3 */
				set_layer_mosaic_display_canvas_s5(layer, vf,
					cur_frame_par, disp_info, slice, frame_id);
			}
			layer->mosaic_frame = true;
			frame_id = 0;
			vd_switch_frm_idx(layer->vpp_index, frame_id);
		}
		return 0;
	}
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		if (layer->mosaic_mode) {
			for (slice = 0; slice < SLICE_NUM; slice++) {
				set_layer_display_canvas_t6w
					(&g_mosaic_frame[slice].virtual_layer,
					 g_mosaic_frame[slice].vf,
					 g_mosaic_frame[slice].virtual_layer.cur_frame_par,
					 &g_mosaic_frame[slice].virtual_layer_info,
					 line);
			}
			return 0;
		} else {
			return set_layer_display_canvas_t6w(layer, vf,
				cur_frame_par, disp_info, line);
		}
	}

	layer_id = layer->layer_id;
	vpp_index = layer->vpp_index;

	if ((vf->type & VIDTYPE_MVC) && layer_id == 0)
		is_mvc = true;

	cur_canvas_id = layer->cur_canvas_id;
	cur_canvas_tbl =
		&layer->canvas_tbl[cur_canvas_id][0];
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		if (layer_id > MAX_VD_CHAN_S5)
			return -1;
		if (layer_id != 0)
			layer_index = layer_id + SLICE_NUM - 1;
		else
			layer_index = layer_id;
		vd_mif_reg_s5 = &vd_proc_reg.vd_mif_reg[layer_index];
		vd_afbc_reg_s5 = &vd_proc_reg.vd_afbc_reg[layer_index];
		vd_mif_reg_mvc_s5 = &vd_proc_reg.vd_mif_reg[SLICE_NUM];
		memcpy(&vd_mif_reg, &vd_mif_reg_s5, sizeof(vd_mif_reg));
		memcpy(&vd_mif_reg_mvc, &vd_mif_reg_mvc_s5, sizeof(vd_mif_reg));
		memcpy(&vd_afbc_reg, &vd_afbc_reg_s5, sizeof(vd_afbc_reg));
	} else {
		if (layer_id >= MAX_VD_LAYER)
			return -1;
		vd_mif_reg = &vd_layer[layer_id].vd_mif_reg;
		vd_afbc_reg = &vd_layer[layer_id].vd_afbc_reg;
		vd_mif_reg_mvc = &vd_layer[1].vd_mif_reg;
		if (layer_id == 0 && layer->vd1_vd2_mux) {
			/* vd2 replaced vd1 mif reg */
			vd_mif_reg = &vd_layer[1].vd_mif_reg;
		}
	}

	/* switch buffer */
	if (!glayer_info[layer_id].need_no_compress &&
	    (vf->type & VIDTYPE_COMPRESS)) {
	    /*coverity[overrun-local]*/
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_head_baddr, vf->compHeadAddr >> 4);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_afbc_reg->afbc_body_baddr, vf->compBodyAddr >> 4);
	}

#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
	if (layer_id == 0) {
		if (is_di_post_mode(vf) &&
		    is_di_post_link_on())
			update_mif = false;

#ifdef ENABLE_PLINK
		if (is_plink_on(layer) &&
		    !layer->need_disable_plink &&
		    (IS_DI_POST(vf->type) || IS_DI_PRELINK(vf->di_flag)))
			update_mif = false;
		if (HAS_DI_LOCAL_BUF(vf->di_flag))
			update_mif = true;
#endif
	}
#endif
	if (is_frc_link_on(layer))
		update_mif = false;
	else
		update_mif = true;
	if (vf->canvas0Addr == 0)
		update_mif = false;

	if (update_mif) {
		canvas_update_for_mif(layer, vf);

		vpp_trace_vframe("swap_vf", (void *)vf, vf->type, vf->flag, layer_id, 0);
		if (layer_id == 0 &&
		    (is_mvc || process_3d_type))
			canvas_update_for_3d(layer, vf,
					    cur_frame_par, disp_info,
					    is_mvc);

		/* enable latch for c5 */
		if (cur_dev->display_module == C3_DISPLAY_MODULE &&
			cur_dev->latch_enable)
			cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_canvas0,
			layer->disp_canvas[cur_canvas_id][0] | 3 << 30);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr
			(vd_mif_reg->vd_if0_canvas0,
			layer->disp_canvas[cur_canvas_id][0]);

		if (is_mvc)
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg_mvc->vd_if0_canvas0,
				layer->disp_canvas[cur_canvas_id][1]);
		if (cur_frame_par &&
		    cur_frame_par->vpp_2pic_mode == 1) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas1,
				layer->disp_canvas[cur_canvas_id][0]);
			if (is_mvc)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_mif_reg_mvc->vd_if0_canvas1,
					layer->disp_canvas[cur_canvas_id][0]);
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas1,
				layer->disp_canvas[cur_canvas_id][1]);
			if (is_mvc)
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_mif_reg_mvc->vd_if0_canvas1,
					layer->disp_canvas[cur_canvas_id][0]);
		}
		if (cur_frame_par && disp_info &&
		    (disp_info->proc_3d_type & MODE_3D_ENABLE) &&
		    (disp_info->proc_3d_type & MODE_3D_TO_2D_R) &&
		    cur_frame_par->vpp_2pic_mode == VPP_SELECT_PIC1) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas0,
				layer->disp_canvas[cur_canvas_id][1]);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(vd_mif_reg->vd_if0_canvas1,
				layer->disp_canvas[cur_canvas_id][1]);
			if (is_mvc) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_mif_reg_mvc->vd_if0_canvas0,
					layer->disp_canvas[cur_canvas_id][1]);
				cur_dev->rdma_func[vpp_index].rdma_wr
					(vd_mif_reg_mvc->vd_if0_canvas1,
					layer->disp_canvas[cur_canvas_id][1]);
			}
		}
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		layer->next_canvas_id = layer->cur_canvas_id ? 0 : 1;
#endif
	}
	if (layer->global_debug & DEBUG_FLAG_PRINT_FRAME_DETAIL) {
		struct canvas_s tmp;

		canvas_read(cur_canvas_tbl[0], &tmp);
		pr_info("%s %d: update_mif %d: vf(%px):%d, vsync =%d, frame_index=%d, y:%02x, adr:0x%lx (0x%lx), canvas0:%x, pnum:%d, type:%x, flag:%x, afbc:0x%lx-0x%lx, vf_ext:%px uvm_vf:%px di_flag:%x size:%d %d, vframe size:%d line:%d\n",
			__func__, layer_id, update_mif ? 1 : 0,
			vf, vf->index_disp, layer->display_cnt,
			vf->frame_index, cur_canvas_tbl[0],
			tmp.addr, vf->canvas0_config[0].phy_addr,
			vf->canvas0Addr, vf->plane_num,
			vf->type, vf->flag,
			vf->compHeadAddr, vf->compBodyAddr,
			vf->vf_ext, vf->uvm_vf, vf->di_flag,
			vf->compWidth, vf->width, (u32)sizeof(struct vframe_s), line);
	}
	layer->display_cnt = 0;
	return 0;
}

u32 *get_canvase_tbl(u8 layer_id)
{
	struct video_layer_s *layer = NULL;

	if (layer_id >= MAX_VD_LAYER)
		return NULL;

	layer = &vd_layer[layer_id];
	return (u32 *)&layer->canvas_tbl[0][0];
}

static int update_afd_param(u8 id,
	struct vframe_s *vf, const struct vinfo_s *vinfo, u32 crop_mode)
{
	struct afd_in_param in_p;
	struct afd_out_param out_p;
	bool is_comp = false;
	struct disp_info_s *layer_info = NULL;
	struct video_layer_s *layer = NULL;
	int ret;
	u32 frame_ar;
	u32 nr_pps_h_scaler_rate = 0, nr_pps_v_scaler_rate = 0;

	if (id >= MAX_VD_LAYER)
		return -1;

	if (!vf || !vinfo)
		return -1;

	layer = &vd_layer[id];
	layer_info = &glayer_info[id];

	if (vf->type & VIDTYPE_COMPRESS)
		is_comp = true;
	memset(&in_p, 0, sizeof(struct afd_in_param));
	memset(&out_p, 0, sizeof(struct afd_out_param));

	in_p.screen_w = vinfo->width;
	in_p.screen_h = vinfo->height;
	in_p.screen_ar.numerator = vinfo->aspect_ratio_num;
	in_p.screen_ar.denominator = vinfo->aspect_ratio_den;

	in_p.video_w = is_comp ? vf->compWidth : vf->width;
	in_p.video_h = is_comp ? vf->compHeight : vf->height;

	nr_pps_h_scaler_rate = vd_layer[id].nr_pps_h_scaler_rate;
	nr_pps_v_scaler_rate = vd_layer[id].nr_pps_v_scaler_rate;
	in_p.video_w = in_p.video_w / (nr_pps_h_scaler_rate + 1);
	in_p.video_h = in_p.video_h / (nr_pps_v_scaler_rate + 1);

	if (vf->ratio_control & DISP_RATIO_PARSE_BY_AFD) {
		in_p.source_type = (enum E_AFD_SOURCE_TYPE_T)vf->source_type;
		in_p.afd_info = vf->afd_info;
	} else {
		in_p.source_type = 0;
		frame_ar = (vf->ratio_control & DISP_RATIO_ASPECT_RATIO_MASK);
		frame_ar = frame_ar >> DISP_RATIO_ASPECT_RATIO_BIT;
		if (frame_ar == DISP_RATIO_ASPECT_RATIO_MAX) {
			in_p.video_ar.numerator = in_p.video_w * vf->sar_width;
			in_p.video_ar.denominator = in_p.video_h * vf->sar_height;
		} else if (frame_ar != 0) {
			/* frame_width/frame_height = 0x100/ar */
			in_p.video_ar.numerator = 0x100;
			in_p.video_ar.denominator = frame_ar;
		} else {
			in_p.video_ar.numerator = in_p.video_w;
			in_p.video_ar.denominator = in_p.video_h;
		}
		if (in_p.video_ar.numerator * 9 == in_p.video_ar.denominator * 16) {
			in_p.video_ar.numerator = 16;
			in_p.video_ar.denominator = 9;
		} else if (in_p.video_ar.numerator * 3 == in_p.video_ar.denominator * 4) {
			in_p.video_ar.numerator = 4;
			in_p.video_ar.denominator = 3;
		}
	}
	if (is_ud_param_valid(vf->vf_ud_param)) {
		in_p.ud_param = (void *)&vf->vf_ud_param.ud_param;
		in_p.ud_param_size = vf->vf_ud_param.ud_param.buf_len; /* data_size? */
	}

	/* porting from roku project */
	in_p.user_crop_type = AFD_CROP_INVALID;
	/* CROP_SEL_DEF or CROP_SEL_SRC without src_crop*/
	if (crop_mode == CROP_SEL_DEF) {
		if (vf->ratio_control & DISP_RATIO_DISABLE_OVERSCAN) {
			in_p.user_crop.top = 0;
			in_p.user_crop.bottom = 0;
			in_p.user_crop.left = 0;
			in_p.user_crop.right = 0;
		} else {
			if (vf->ratio_control & DISP_RATIO_ADAPTED_PICMODE) {
				in_p.user_crop.top = vf->pic_mode.vs;
				in_p.user_crop.bottom = vf->pic_mode.ve;
				in_p.user_crop.left = vf->pic_mode.hs;
				in_p.user_crop.right = vf->pic_mode.he;
				in_p.user_crop_type = AFD_CROP_DB;
			} else {
				in_p.user_crop.top = layer_info->crop_top;
				in_p.user_crop.bottom = layer_info->crop_bottom;
				in_p.user_crop.left = layer_info->crop_left;
				in_p.user_crop.right = layer_info->crop_right;
				in_p.user_crop_type = AFD_CROP_SYSFS;
			}
		}
	}
	if (is_src_crop_valid(vf->src_crop)) {
		if (vf->type & VIDTYPE_COMPRESS) {
			in_p.src_crop.top = vf->src_crop.top;
			in_p.src_crop.left = vf->src_crop.left;
			in_p.src_crop.bottom = vf->src_crop.bottom;
			in_p.src_crop.right = vf->src_crop.right;
		} else {
			in_p.src_crop.top = vf->src_crop.top;
			in_p.src_crop.left = vf->src_crop.left;
		}
	}

	if (crop_mode < CROP_SEL_MAX)
		in_p.select_mode = crop_mode;
	else
		in_p.select_mode = CROP_SEL_DEF;

	in_p.disp_info.x_start = layer_info->layer_left;
	in_p.disp_info.x_end =
		layer_info->layer_left +
		layer_info->layer_width - 1;
	in_p.disp_info.y_start = layer_info->layer_top;
	in_p.disp_info.y_end =
		layer_info->layer_top +
		layer_info->layer_height - 1;

	if (layer->global_debug & DEBUG_FLAG_AFD_INFO)
		pr_info("%s: frame_index=%d, magic_code=0x%x, ud_addr=%p, ud_len=%d.\n",
			__func__,
			vf->frame_index,
			vf->vf_ud_param.magic_code,
			vf->vf_ud_param.ud_param.pbuf_addr,
			vf->vf_ud_param.ud_param.buf_len);

	ret = afd_process(id, &in_p, &out_p);
	if (ret >= 0) {
		layer_info->afd_enable = out_p.afd_enable;
		memcpy(&layer_info->afd_pos, &out_p.dst_pos, sizeof(struct pos_rect_s));
		memcpy(&layer_info->afd_crop, &out_p.crop_info, sizeof(struct crop_rect_s));
	} else {
		layer_info->afd_enable = false;
	}
	if (layer->global_debug & DEBUG_FLAG_AFD_INFO)
		pr_info("%s: ret:%d; layer%d(%d %d %d %d) afd pos(%d %d %d %d) crop(%d %d %d %d) %s\n",
			__func__, ret, id,
			layer_info->layer_left, layer_info->layer_top,
			layer_info->layer_width, layer_info->layer_height,
			layer_info->afd_pos.x_start, layer_info->afd_pos.y_start,
			layer_info->afd_pos.x_end, layer_info->afd_pos.y_end,
			layer_info->afd_crop.top, layer_info->afd_crop.left,
			layer_info->afd_crop.bottom, layer_info->afd_crop.right,
			layer_info->afd_enable ? "enable" : "disable");
	return ret;
}

#ifdef ENABLE_DPSS_FRC
#ifdef AMLOGIC_MEDIA_DPSS
static bool update_frc_link_state(struct video_layer_s *layer,
		struct vframe_s *vf, const struct vinfo_s *vinfo)
{
	bool ret = false;
	int iret = 0xff;
	struct pvpp_dis_frc_para_in_s frc_in_p;
	u8 vpp_index = 0;

	if (!layer || !vf || layer->layer_id != 0)
		return ret;

	vpp_index = layer->vpp_index;
	if (layer->global_debug & DEBUG_FLAG_PLINK)
		pr_info("%s:dispbuf:%px,is_local_vf:%d, vf:%px, type:0x%x, type_ext: 0x%x, layer->need_disable_frc_link=%d, frc_link_bypass_check=%d, frc_link_skip_cnt=%d, is_frc_link_on:%d, is_frc_link_source:%d, is_frc_link_available=%d,IS_FRC_LINK=%d\n",
			__func__,
			layer->dispbuf, is_local_vf(vf), vf, vf->type, vf->type_ext,
			layer->need_disable_frc_link,
			layer->frc_link_bypass_check,
			layer->frc_link_skip_cnt,
			is_frc_link_on(layer),
			is_frc_link_source(vf),
			is_frc_link_available(vf),
			IS_FRC_LINK(vf->type_ext));

	if (layer->axis_updated) {
		layer->axis_updated = false;
		layer->need_disable_frc_link = true;
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("%s: axis_updated\n", __func__);
	}

	if (!layer->need_disable_frc_link &&
		is_frc_link_on(layer)) {
		if (!layer->dispbuf) {
			layer->need_disable_frc_link = true;
			if (layer->global_debug & DEBUG_FLAG_PLINK)
				pr_info("%s: frc_link: vf is null\n", __func__);
		}

		if (!IS_FRC_LINK(vf->type_ext))
			layer->need_disable_frc_link = true;

		if (layer->need_disable_frc_link && (layer->global_debug & DEBUG_FLAG_PLINK))
			pr_info("%s: trigger need_disable_frc_link!!, disp:%px vf:%px, type:0x%x\n",
				__func__, layer->dispbuf, vf, vf->type);
	}
	/* for new pipeline and front-end already unreg->reg */
	if (layer->need_disable_frc_link &&
	    !is_frc_link_on(layer)) {
		bool trig_flag = false;

		memset(&frc_in_p, 0, sizeof(struct pvpp_dis_frc_para_in_s));
		frc_in_p.dmode = EPVPP_DISPLAY_MODE_FRC_BYPASS;
		iret = pvpp_display_frc(vf, &frc_in_p, NULL);
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("update_frc_link: handle frc bypass request ret %d\n", iret);

		if (!is_frc_link_source(vf) || !is_frc_link_available(vf)) {
			layer->need_disable_frc_link = false;
			trig_flag = true;
		}
		if (trig_flag && (layer->global_debug & DEBUG_FLAG_PLINK))
			pr_info("%s:trigger need_disable_plink to false\n", __func__);
	}
	if (layer->need_disable_frc_link) {
		if (!is_frc_link_on(layer)) {
			layer->need_disable_frc_link = false;
		} else if (is_frc_link_on(layer) &&
			/*is_frc_link_source(vf) && */
			layer->dispbuf) {
			memset(&frc_in_p, 0, sizeof(struct pvpp_dis_frc_para_in_s));
			frc_in_p.dmode = EPVPP_DISPLAY_MODE_FRC_BYPASS;
			frc_in_p.unreg_bypass = 0;
			frc_in_p.follow_hold_line = vpp_hold_line[vpp_index];
			frc_in_p.link_mode = layer->cur_link_mode;
			frc_in_p.win.x_st = layer->next_frame_par->VPP_hd_start_lines_;
			frc_in_p.win.x_end = layer->next_frame_par->VPP_hd_end_lines_;
			frc_in_p.win.y_st = layer->next_frame_par->VPP_vd_start_lines_;
			frc_in_p.win.y_end = layer->next_frame_par->VPP_vd_end_lines_;
			frc_in_p.vinfo.x_d_st = layer->next_frame_par->VPP_hsc_startp;
			frc_in_p.vinfo.x_d_end = layer->next_frame_par->VPP_hsc_endp;
			frc_in_p.vinfo.y_d_st = layer->next_frame_par->VPP_vsc_startp;
			frc_in_p.vinfo.y_d_end = layer->next_frame_par->VPP_vsc_endp;
			frc_in_p.vinfo.x_d_size = frc_in_p.vinfo.x_d_end -
				frc_in_p.vinfo.x_d_st + 1;
			frc_in_p.vinfo.y_d_size = frc_in_p.vinfo.y_d_end -
				frc_in_p.vinfo.y_d_st + 1;
			frc_in_p.win.x_size = frc_in_p.win.x_end - frc_in_p.win.x_st + 1;
			frc_in_p.win.y_size = frc_in_p.win.y_end - frc_in_p.win.y_st + 1;
			frc_in_p.vinfo.htotal = vinfo->htotal;
			frc_in_p.vinfo.vtotal = vinfo->vtotal;
			frc_in_p.vinfo.height = vinfo->height;
			frc_in_p.vinfo.width = vinfo->width;
			frc_in_p.vinfo.frequency = vinfo->std_duration;
			frc_in_p.plink_reverse = glayer_info[0].reverse;
			frc_in_p.plink_hv_mirror = glayer_info[0].mirror;
			iret = pvpp_display_frc(vf, &frc_in_p, NULL);
			if (layer->global_debug & DEBUG_FLAG_PLINK)
				pr_info("%s:Bypass frc link mode ret %d\n", __func__, iret);
			if (!iret)
				layer->frc_bypass_done = true;
			iret = pvpp_sw_frc(false);
			layer->frc_link_en = false;
			layer->frc_link_bypass_check = false;
			layer->need_disable_frc_link = false;
			layer->frc_link_skip_cnt = 0;
			layer->cur_frc_link_mode = EPVPP_API_MODE_FRC_NONE;
			atomic_set(&vd_layer[0].disable_frc_link_done, 1);

			if (layer->global_debug & DEBUG_FLAG_PLINK_MORE) {
				pr_info("warning: keeping need_disable_frc_link: vf %px type:%x flag:%x di_instance_id:%d last_di_instance:%d\n",
					vf, vf->type, vf->flag,
					vf->di_instance_id, layer->last_di_instance);
				if (!IS_FRC_LINK(vf->type_ext))
					pr_info("is not frc_link_source\n");
				else
					pr_info("is_frc_link_source:%d, is_frc_link_available:%d\n",
						is_frc_link_source(vf) ? 1 : 0,
						is_frc_link_available(vf) ? 1 : 0);
			}
		}
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("%s: Disable frc link mode. need_disable_frc_link:%d, iret:%d ret:%d\n",
				__func__,
				layer->need_disable_frc_link ? 1 : 0,
				iret, ret ? 1 : 0);
	} else {
		/* dynamic switch when frc is in active */
		if (is_frc_link_on(layer) &&
		    (layer->next_frame_par->vscale_skip_count > 0 ||
		    layer->next_frame_par->nocomp ||
		     layer->frc_link_bypass_check) &&
		     IS_FRC_LINK(vf->type_ext)) {
			memset(&frc_in_p, 0, sizeof(struct pvpp_dis_para_in_s));
			frc_in_p.dmode = EPVPP_DISPLAY_MODE_FRC_BYPASS;
			frc_in_p.unreg_bypass = 0;
			frc_in_p.follow_hold_line = vpp_hold_line[vpp_index];
			frc_in_p.link_mode = layer->cur_frc_link_mode;
			frc_in_p.win.x_st = layer->next_frame_par->VPP_hd_start_lines_;
			frc_in_p.win.x_end = layer->next_frame_par->VPP_hd_end_lines_;
			frc_in_p.win.y_st = layer->next_frame_par->VPP_vd_start_lines_;
			frc_in_p.win.y_end = layer->next_frame_par->VPP_vd_end_lines_;
			frc_in_p.vinfo.x_d_st = layer->next_frame_par->VPP_hsc_startp;
			frc_in_p.vinfo.x_d_end = layer->next_frame_par->VPP_hsc_endp;
			frc_in_p.vinfo.y_d_st = layer->next_frame_par->VPP_vsc_startp;
			frc_in_p.vinfo.y_d_end = layer->next_frame_par->VPP_vsc_endp;
			frc_in_p.vinfo.x_d_size = frc_in_p.vinfo.x_d_end -
				frc_in_p.vinfo.x_d_st + 1;
			frc_in_p.vinfo.y_d_size = frc_in_p.vinfo.y_d_end -
				frc_in_p.vinfo.y_d_st + 1;
			frc_in_p.win.x_size = frc_in_p.win.x_end - frc_in_p.win.x_st + 1;
			frc_in_p.win.y_size = frc_in_p.win.y_end - frc_in_p.win.y_st + 1;
			frc_in_p.vinfo.htotal = vinfo->htotal;
			frc_in_p.vinfo.vtotal = vinfo->vtotal;
			frc_in_p.vinfo.height = vinfo->height;
			frc_in_p.vinfo.width = vinfo->width;
			frc_in_p.vinfo.frequency = vinfo->std_duration;
			frc_in_p.plink_reverse = glayer_info[0].reverse;
			frc_in_p.plink_hv_mirror = glayer_info[0].mirror;
			iret = pvpp_display_frc(vf, &frc_in_p, NULL);
			if (layer->global_debug & DEBUG_FLAG_PLINK)
				pr_info("%s: bypass frc link. vscale_skip_cnt:%d, nocomp:%d, frc_link_bypass_check:%d, iret=%d\n",
					__func__,
					layer->next_frame_par->vscale_skip_count,
					layer->next_frame_par->nocomp,
					layer->frc_link_bypass_check,
					iret);
			if (iret == 0) {
				iret = pvpp_sw_frc(false);
				if (layer->global_debug & DEBUG_FLAG_PLINK)
					pr_info("%s: Bypass frc link mode ret %d\n",
						__func__, iret);
				ret = true;
				layer->frc_link_en = false;
				layer->frc_link_bypass_check = false;
				layer->frc_link_skip_cnt = 0;
				layer->cur_frc_link_mode = EPVPP_API_MODE_FRC_NONE;
				layer->frc_bypass_done = true;
			} else {
				if (layer->global_debug & DEBUG_FLAG_PLINK_MORE)
					pr_info("%s: Bypass frc link fail %d\n",
						__func__, iret);
			}
		} else if (!is_frc_link_on(layer) &&
			!is_local_vf(vf) &&
			is_frc_link_source(vf) &&
			is_frc_link_available(vf) &&
			!layer->next_frame_par->vscale_skip_count &&
			!layer->next_frame_par->nocomp &&
			!layer->frc_link_bypass_check) {
			/* enable frc when it is available and frc is in active */
			iret = pvpp_sw_frc(true);
			if (iret >= 0) {
				memset(&frc_in_p, 0, sizeof(struct pvpp_dis_frc_para_in_s));
				frc_in_p.win.x_st =
					layer->next_frame_par->VPP_hd_start_lines_;
				frc_in_p.win.x_end =
					layer->next_frame_par->VPP_hd_end_lines_;
				frc_in_p.win.y_st =
					layer->next_frame_par->VPP_vd_start_lines_;
				frc_in_p.win.y_end =
					layer->next_frame_par->VPP_vd_end_lines_;
				frc_in_p.win.x_size =
					frc_in_p.win.x_end - frc_in_p.win.x_st + 1;
				frc_in_p.win.y_size =
					frc_in_p.win.y_end - frc_in_p.win.y_st + 1;
				frc_in_p.plink_reverse = glayer_info[0].reverse;
				frc_in_p.plink_hv_mirror = glayer_info[0].mirror;

				frc_in_p.dmode = EPVPP_DISPLAY_MODE_FRC;
				frc_in_p.link_mode = EPVPP_API_MODE_FRC;
				frc_in_p.unreg_bypass = 0;
				layer->cur_link_mode = frc_in_p.link_mode;
				frc_in_p.follow_hold_line = vpp_hold_line[vpp_index];
				frc_in_p.vinfo.x_d_st = layer->next_frame_par->VPP_hsc_startp;
				frc_in_p.vinfo.x_d_end = layer->next_frame_par->VPP_hsc_endp;
				frc_in_p.vinfo.y_d_st = layer->next_frame_par->VPP_vsc_startp;
				frc_in_p.vinfo.y_d_end = layer->next_frame_par->VPP_vsc_endp;
				frc_in_p.vinfo.x_d_size = frc_in_p.vinfo.x_d_end -
					frc_in_p.vinfo.x_d_st + 1;
				frc_in_p.vinfo.y_d_size = frc_in_p.vinfo.y_d_end -
					frc_in_p.vinfo.y_d_st + 1;
				frc_in_p.vinfo.htotal = vinfo->htotal;
				frc_in_p.vinfo.vtotal = vinfo->vtotal;
				frc_in_p.vinfo.height = vinfo->height;
				frc_in_p.vinfo.width = vinfo->width;
				frc_in_p.vinfo.frequency = vinfo->std_duration;
				iret = pvpp_display_frc(vf, &frc_in_p, NULL);
				if (iret > 0) {
					layer->frc_link_en = true;
					layer->frc_link_skip_cnt = 1;
					atomic_set(&vd_layer[0].disable_frc_link_done, 0);
				} else {
					/* force config in next frame swap */
					if (ret == 0)
						layer->force_config_cnt++;
					layer->frc_link_skip_cnt = 0;
					ret = true;
				}
				if (layer->global_debug & DEBUG_FLAG_PLINK)
					pr_info("%s:Enable frc link ret %d\n",
						__func__, iret);
			} else {
				ret = true;
				pr_info("%s: Enable frc link but pvpp_sw fail ret %d\n",
					__func__, iret);
			}
		} else if (!is_frc_link_on(layer) &&
			!is_local_vf(vf) &&
			!layer->next_frame_par->vscale_skip_count &&
			!layer->next_frame_par->nocomp &&
			is_frc_link_source(vf)) {
			ret = true;
			layer->frc_link_bypass_check = false;
			if (layer->global_debug & DEBUG_FLAG_PLINK_MORE)
				pr_info("Do not enable plink yet\n");
		} else if (is_frc_link_on(layer) &&
			layer->need_disable_frc_link &&
			IS_FRC_LINK(vf->type_ext)) {
			/* is_plink_source maybe invalid here */
			/* should be not run here */
			//if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("Warning: need disable plink and switch vf %px vf_ext:%px uvm_vf:%px\n",
				vf, vf->vf_ext, vf->uvm_vf);
			ret = true;
			layer->frc_link_en = false;
			layer->frc_link_bypass_check = false;
			layer->frc_link_skip_cnt = 0;
			layer->cur_frc_link_mode = EPVPP_API_MODE_NONE;
			/* atomic_set(&vd_layer[0].disable_plink_done, 1); */
		}
	}
	if (layer->global_debug & DEBUG_FLAG_PLINK)
		pr_info("%s, ret=%d\n", __func__, ret);
	return ret;
}
#endif
#endif

#ifdef ENABLE_PLINK
/* return true to switch vf ext */
static bool update_plink_state(struct video_layer_s *layer,
		struct vframe_s *vf, const struct vinfo_s *vinfo)
{
	bool ret = false;
	int iret = 0xff;
	struct pvpp_dis_para_in_s di_in_p;
	u8 vpp_index = 0;
	bool is_high_freq = false;
	bool is_interlace = false;

	if (!layer || !vf || layer->layer_id != 0)
		return ret;

	if (!IS_ERR_OR_NULL(vinfo) && vinfo->sync_duration_den > 0 &&
		vinfo->sync_duration_num > 0) {
		if ((vinfo->sync_duration_num / vinfo->sync_duration_den) > 60)
			is_high_freq = true;
	}

	vpp_index = layer->vpp_index;
	if (!layer->need_disable_plink &&
	    is_plink_on(layer)) {
		if (!layer->dispbuf ||
		    layer->dispbuf->di_instance_id !=
		    vf->di_instance_id ||
		    vf->di_instance_id !=
		    di_api_get_plink_instance_id()) {
			layer->need_disable_plink = true;
			if (layer->global_debug & DEBUG_FLAG_PLINK)
				pr_info("plink: vf instance_id changed: %d->%d, cur:%d\n",
					layer->dispbuf ? layer->dispbuf->di_instance_id : -1,
					vf->di_instance_id, di_api_get_plink_instance_id());
		}
		if (!IS_DI_PSTLINK(vf->di_flag) && !IS_DI_PRELINK(vf->di_flag))
			layer->need_disable_plink = true;
		if (layer->need_disable_plink && (layer->global_debug & DEBUG_FLAG_PLINK))
			pr_info("warning: need trigger need_disable_plink!!, disp:%px id:%d, vf:%px, id:%d type:0x%x\n",
				layer->dispbuf,
				layer->dispbuf ? layer->dispbuf->di_instance_id : -1,
				vf, vf->di_instance_id, vf->type);
	}
	/* for new pipeline and front-end already unreg->reg */
	if (layer->need_disable_plink &&
	    !is_plink_on(layer)) {
		bool trig_flag = false;

		if (!layer->dispbuf ||
		    layer->dispbuf->di_instance_id !=
		    vf->di_instance_id ||
		    layer->last_di_instance != vf->di_instance_id) {
			layer->need_disable_plink = false;
			layer->last_di_instance = -1;
			trig_flag = true;
		}
		if (trig_flag && (layer->global_debug & DEBUG_FLAG_PLINK))
			pr_info("trigger need_disable_plink to false\n");
	}
	if (layer->need_disable_plink) {
		/* meet non plink vf and set need_disable_plink as 0 */
		if (is_local_vf(vf) || !vf->vf_ext) {
			layer->need_disable_plink = false;
			layer->last_di_instance = -1;
		} else {
			/* is_plink_source maybe invalid here */
			/* check if vf is remained and same instance as before */
			if (is_plink_on(layer) &&
			    is_plink_source(vf) &&
			    layer->dispbuf &&
			    vf->di_instance_id ==
			    layer->dispbuf->di_instance_id) {
				memset(&di_in_p, 0, sizeof(struct pvpp_dis_para_in_s));
				di_in_p.dmode = EPVPP_DISPLAY_MODE_BYPASS;
				di_in_p.unreg_bypass = 0; /* 1? */
				di_in_p.follow_hold_line = vpp_hold_line[vpp_index];
				di_in_p.link_mode = layer->cur_link_mode;
				iret = pvpp_display(vf, &di_in_p, NULL);
				if (layer->global_debug & DEBUG_FLAG_PLINK)
					pr_info("Disable/Bypass plink mode ret %d\n", iret);
			}

			/* just bypass plink and not switch */
			if (IS_DI_PRELINK(vf->di_flag))
				ret = true;
			else
				ret = false;
			if (layer->global_debug & DEBUG_FLAG_PLINK_MORE) {
				pr_info("warning: keeping need_disable_plink: vf %px type:%x flag:%x di_instance_id:%d last_di_instance:%d\n",
					vf, vf->type, vf->flag,
					vf->di_instance_id, layer->last_di_instance);
				if (!IS_DI_PSTLINK(vf->di_flag) && !IS_DI_PRELINK(vf->di_flag))
					pr_info("is not plink_source\n");
				else
					pr_info("is_plink_source:%d, is_plink_available:%d\n",
						is_plink_source(vf) ? 1 : 0,
						is_plink_available(vf) ? 1 : 0);
			}
		}
		if (is_plink_on(layer)) {
			memset(&di_in_p, 0, sizeof(struct pvpp_dis_para_in_s));
			di_in_p.dmode = EPVPP_DISPLAY_MODE_BYPASS;
			di_in_p.unreg_bypass = 1;
			di_in_p.link_mode = layer->cur_link_mode;
			di_in_p.follow_hold_line = vpp_hold_line[vpp_index];
			iret = pvpp_display(NULL, &di_in_p, NULL);
			if (layer->global_debug & DEBUG_FLAG_PLINK)
				pr_info("%s: unreg_bypass plink mode ret %d\n",
					__func__, iret);
			if (layer->cur_link_mode == EPVPP_API_MODE_POST)
				is_interlace = true;
			else
				is_interlace = false;
			iret = pvpp_sw(false, is_interlace);
			layer->plink_en = false;
			layer->plink_bypass_check = false;
			layer->last_di_instance = vf->di_instance_id;
			layer->plink_skip_cnt = 0;
			layer->cur_link_mode = EPVPP_API_MODE_NONE;
			atomic_set(&vd_layer[0].disable_plink_done, 1);
		}
		if (!layer->dispbuf ||
		    layer->dispbuf->di_instance_id !=
		    vf->di_instance_id ||
		    layer->last_di_instance != vf->di_instance_id) {
			layer->need_disable_plink = false;
			layer->last_di_instance = -1;
		}
		if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("Disable plink mode. need_disable_plink:%d, iret:%d ret:%d\n",
				layer->need_disable_plink ? 1 : 0,
				iret, ret ? 1 : 0);
		if (layer->global_debug & DEBUG_FLAG_PLINK_MORE)
			pr_info("Disable plink mode. dispbuf->di_instance_id:%d, vf->di_instance_id:%d last_di_instance:%d\n",
				layer->dispbuf ? layer->dispbuf->di_instance_id : -2,
				vf->di_instance_id, layer->last_di_instance);
	} else {
		if (layer->next_frame_par->vscale_skip_count > 0 &&
		    is_plink_on(layer) && IS_DI_PRELINK(vf->di_flag) &&
		    !is_local_vf(vf) && !vf->vf_ext)
			pr_info("Error, no vf_ext to switch for plink\n");

		/* dynamic switch when di is in active */
		if (is_plink_on(layer) &&
		    (layer->next_frame_par->vscale_skip_count > 0 ||
		     layer->plink_bypass_check || is_high_freq) &&
		    (IS_DI_PRELINK(vf->di_flag) || IS_DI_PSTLINK(vf->di_flag))) {
			memset(&di_in_p, 0, sizeof(struct pvpp_dis_para_in_s));
			di_in_p.dmode = EPVPP_DISPLAY_MODE_BYPASS;
			di_in_p.unreg_bypass = 0;
			di_in_p.follow_hold_line = vpp_hold_line[vpp_index];
			di_in_p.link_mode = layer->cur_link_mode;
			iret = pvpp_display(vf, &di_in_p, NULL);
			if (iret >= 0) {
				if (layer->cur_link_mode == EPVPP_API_MODE_POST)
					is_interlace = true;
				else
					is_interlace = false;
				iret = pvpp_sw(false, is_interlace);
				if (layer->global_debug & DEBUG_FLAG_PLINK)
					pr_info("Bypass plink mode ret %d\n", iret);
				ret = true;
				layer->plink_en = false;
				layer->plink_bypass_check = false;
				layer->last_di_instance = vf->di_instance_id;
				layer->plink_skip_cnt = 0;
				layer->cur_link_mode = EPVPP_API_MODE_NONE;
			} else {
				pr_info("Bypass plink fail %d\n", iret);
			}
		} else if (!is_plink_on(layer) &&
				!is_local_vf(vf) &&
				is_plink_available(vf) &&
				!layer->next_frame_par->vscale_skip_count &&
				!layer->plink_bypass_check &&
				!is_high_freq) {
			/* enable plink when it is available and di is in active */
			/* TODO: need update vf->type to check plink again */
			/* if only check the dec vf at first time */
			if (IS_DI_PSTLINK(vf->di_flag))
				is_interlace = true;
			else
				is_interlace = false;
			iret = pvpp_sw(true, is_interlace);
			if (iret >= 0) {
				memset(&di_in_p, 0, sizeof(struct pvpp_dis_para_in_s));
				di_in_p.win.x_st =
					layer->next_frame_par->VPP_hd_start_lines_;
				di_in_p.win.x_end =
					layer->next_frame_par->VPP_hd_end_lines_;
				di_in_p.win.y_st =
					layer->next_frame_par->VPP_vd_start_lines_;
				di_in_p.win.y_end =
					layer->next_frame_par->VPP_vd_end_lines_;
				di_in_p.win.x_size =
					di_in_p.win.x_end - di_in_p.win.x_st + 1;
				di_in_p.win.y_size =
					di_in_p.win.y_end - di_in_p.win.y_st + 1;
				di_in_p.plink_reverse = glayer_info[0].reverse;
				di_in_p.plink_hv_mirror = glayer_info[0].mirror;
				if (IS_DI_PSTLINK(vf->di_flag)) {
					di_in_p.dmode = EPVPP_DISPLAY_MODE_DI;
					di_in_p.link_mode = EPVPP_API_MODE_POST;
				} else {
					di_in_p.dmode = EPVPP_DISPLAY_MODE_NR;
					di_in_p.link_mode = EPVPP_API_MODE_PRE;
				}
				di_in_p.unreg_bypass = 0;
				layer->cur_link_mode = di_in_p.link_mode;
				di_in_p.follow_hold_line = vpp_hold_line[vpp_index];
				iret = pvpp_display(vf, &di_in_p, NULL);
				if (iret > 0) {
					layer->plink_en = true;
					layer->plink_skip_cnt = 1;
					atomic_set(&vd_layer[0].disable_plink_done, 0);
				} else {
					/* force config in next frame swap */
					if (ret == 0)
						layer->force_config_cnt++;
					layer->plink_skip_cnt = 0;
					ret = true;
				}
				if (layer->global_debug & DEBUG_FLAG_PLINK)
					pr_info("Enable plink ret %d\n", iret);
			} else {
				ret = true;
				pr_info("Enable plink but pvpp_sw fail ret %d\n", iret);
			}
		} else if (!is_plink_on(layer) &&
				!is_local_vf(vf) &&
				!layer->next_frame_par->vscale_skip_count &&
				is_plink_source(vf)) {
			ret = true;
			layer->plink_bypass_check = false;
			if (layer->global_debug & DEBUG_FLAG_PLINK_MORE)
				pr_info("Do not enable plink yet\n");
		} else if (is_plink_on(layer) &&
				layer->need_disable_plink &&
				(IS_DI_PRELINK(vf->di_flag) || IS_DI_PSTLINK(vf->di_flag))) {
			/* is_plink_source maybe invalid here */
			/* should be not run here */
			//if (layer->global_debug & DEBUG_FLAG_PLINK)
			pr_info("Warning: need disable plink and switch vf %px vf_ext:%px uvm_vf:%px\n",
				vf, vf->vf_ext, vf->uvm_vf);
			ret = true;
			layer->plink_en = false;
			layer->plink_bypass_check = false;
			layer->last_di_instance = vf->di_instance_id;
			layer->plink_skip_cnt = 0;
			layer->cur_link_mode = EPVPP_API_MODE_NONE;
			/* atomic_set(&vd_layer[0].disable_plink_done, 1); */
		} else if (!is_plink_on(layer) &&
				vf->vf_ext &&
				!IS_DI_POSTWRTIE(vf->type)) {
			/* Just test the exception case */
			layer->plink_bypass_check = false;
			if (IS_DI_PSTLINK(vf->di_flag) &&
			    !HAS_DI_LOCAL_BUF(vf->di_flag) &&
			    layer->next_frame_par->vscale_skip_count > 0) {
				ret = true;
			} else if (IS_DI_PRELINK(vf->di_flag)) {
				ret = true;
				if (layer->global_debug & DEBUG_FLAG_PLINK)
					pr_info("can't enable plink, force switch: vf %px vf_ext:%px uvm_vf:%px type:%x flag:%x di_flag:%x\n",
						vf, vf->vf_ext, vf->uvm_vf,
						vf->type, vf->flag, vf->di_flag);
			} else if (layer->global_debug & DEBUG_FLAG_PLINK) {
				pr_info("plink warning: vf %px vf_ext:%px uvm_vf:%px type:0x%x flag:0x%x di_flag:0x%x\n",
					vf, vf->vf_ext, vf->uvm_vf,
					vf->type, vf->flag, vf->di_flag);
			}
		}
	}
	return ret;
}
#endif

static void is_framepacking_support(struct vframe_s *vf)
{
	if (!vf)
		return;

	if (vf->type & VIDTYPE_MVC) {
		framepacking_support = g_framepacking_support;
	} else {
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN
		u32 sig_fmt = 0;

		sig_fmt = vf->sig_fmt;
		if (sig_fmt >= TVIN_SIG_FMT_HDMI_1280X720P_60HZ_FRAME_PACKING &&
			sig_fmt <= TVIN_SIG_FMT_HDMI_1920X1080P_30HZ_FRAME_PACKING)
			framepacking_support = 1;
		else
			framepacking_support = 0;
#else
		framepacking_support = g_framepacking_support;
#endif
	}
}

#ifdef roku_policy
static void set_gamemode_policy(struct video_layer_s *layer, struct vframe_s *vf,
	const struct vinfo_s *vinfo)
{
	if (video_is_meson_t6x_cpu() && dynamic_sideband_policy) {
		u32 src_width = 0;
		u32 src_height = 0;
		u32 sync_duration_num = 60;
		bool sideband_en = false;
		bool is_game_mode = false;
		/* true=game mode，false=pc mode */
		bool cur_game_trigger = false;
		struct vpp_frame_par_s *cur_frame_par = NULL;
		static bool set_once;
		static bool prev_sideband_en;
		static bool prev_game_mode;
		static bool level_inited;

		if (vf->type & VIDTYPE_COMPRESS) {
			src_width = vf->compWidth;
			src_height = vf->compHeight;
		}
		if (vinfo) {
			if (vinfo->brr_duration)
				sync_duration_num = vinfo->brr_duration * vinfo->sync_duration_den;
			else
				sync_duration_num = vinfo->sync_duration_num;
		} else {
			return;
		}

		cur_frame_par = layer->next_frame_par;
		if (!cur_frame_par)
			return;
		//game && 4k2k120hz output && 4k afbc input && > 60hz, enable vpu sideband
		//duration = 1600 60hz, duration = 800 120hz
		if (((vf->flag & VFRAME_FLAG_GAME_MODE) ||
			(vf->flag & VFRAME_FLAG_PC_MODE)) &&
			((vinfo->width >= 3840 && vinfo->height >= 2160 &&
			(sync_duration_num /
			vinfo->sync_duration_den >= 144)) &&
			(src_width >= (3840 * 9 / 10) && src_height >= (2160 * 9 / 10)) &&
			!cur_frame_par->nocomp))
			sideband_en = true;

		is_game_mode = !!(vf->flag & VFRAME_FLAG_GAME_MODE);
		cur_game_trigger = is_game_mode;

		/* Only update sideband when state changes */
		if (sideband_en != prev_sideband_en) {
			set_vpu_sideband_enable(0, sideband_en);
			set_vdin_write_sideband_enable(sideband_en);

			/* when sideband disabled, reset set_once */
			if (!sideband_en) {
				set_once = false;
				level_inited = false;
			} else {
				/* sideband enable, force trigger vdin sideband level */
				if (!level_inited) {
					if (cur_game_trigger)
						set_vdin_write_sideband_level(1, 0, 0);
					else
						set_vdin_write_sideband_level(0, 1, 1);

					if (debug_flag & DEBUG_FLAG_BASIC_INFO)
						pr_info("init vdin sideband level[first open], game_trigger=%d\n",
							cur_game_trigger);

					prev_game_mode = cur_game_trigger;
					level_inited = true;
				}
			}

			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("update sideband %d->%d, set_once=%d, level_inited=%d\n",
					prev_sideband_en,
					sideband_en,
					set_once, level_inited);

			prev_sideband_en = sideband_en;
		}

		/* Only update level when sideband enable and game/pc mode state changes */
		if (sideband_en && cur_game_trigger != prev_game_mode) {
			if (cur_game_trigger)
				set_vdin_write_sideband_level(1, 0, 0);
			else
				set_vdin_write_sideband_level(0, 1, 1);
			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("update vdin sideband level, game trigger=%d->%d\n",
					cur_game_trigger,
					prev_game_mode);

			prev_game_mode = cur_game_trigger;
		}

		/* one-time setup after sideband enabled */
		if (sideband_en && !set_once) {
			set_vpu_sideband_block_device(1);
			set_vpu_sideband_level_set(8, 5);
			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("update vpu0 read sideband level\n");

			set_once = true;
		}

		if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
			pr_info("game/pc mode hit sideband=%d, vf->flag=0x%x, duration=%d, set_once=%d:num/den:%d, %d, src:%d,%d, nocomp=%d\n",
				sideband_en,
				vf->flag,
				vf->duration, set_once,
				sync_duration_num, vinfo->sync_duration_den, src_width, src_height,
				cur_frame_par->nocomp);
	}
}
#else
static void set_gamemode_policy(struct video_layer_s *layer, struct vframe_s *vf,
	const struct vinfo_s *vinfo)
{
	if (video_is_meson_t6x_cpu() && dynamic_sideband_policy) {
		u32 src_width = 0;
		u32 src_height = 0;
		u32 sync_duration_num = 60;
		bool sideband_en = false;
		struct vpp_frame_par_s *cur_frame_par = NULL;
		static bool set_once;
		static bool prev_sideband_en;

		if (vf->type & VIDTYPE_COMPRESS) {
			src_width = vf->compWidth;
			src_height = vf->compHeight;
		}
		if (vinfo) {
			if (vinfo->brr_duration)
				sync_duration_num = vinfo->brr_duration * vinfo->sync_duration_den;
			else
				sync_duration_num = vinfo->sync_duration_num;
		} else {
			return;
		}

		cur_frame_par = layer->next_frame_par;
		if (!cur_frame_par)
			return;
		//game && 4k2k120hz output && 4k afbc input && > 60hz, enable vpu sideband
		//duration = 1600 60hz, duration = 800 120hz
		if (((vf->flag & VFRAME_FLAG_GAME_MODE) ||
			(vf->flag & VFRAME_FLAG_PC_MODE) ||
			is_amdv_on()) &&
			((vinfo->width >= 3840 && vinfo->height >= 2160 &&
			(sync_duration_num /
			vinfo->sync_duration_den >= 120)) &&
			(src_width >= (3840 * 9 / 10) && src_height >= (2160 * 9 / 10)) &&
			!cur_frame_par->nocomp))
			sideband_en = true;

		/* Only update sideband when state changes */
		if (sideband_en != prev_sideband_en) {
			set_vpu_sideband_enable(0, sideband_en);
			set_vdin_write_sideband_enable(sideband_en);

			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("update sideband %d->%d, set_once=%d\n",
					prev_sideband_en,
					sideband_en,
					set_once);

			prev_sideband_en = sideband_en;
		}

		//set_vpu_sideband_enable(0, sideband_en);
		if (sideband_en && !set_once) {
			set_vpu_sideband_block_device(1);
			set_vpu_sideband_level_set(8, 5);
			set_vdin_write_sideband_level(1, 0, 0);
			//not suggest used limit cpu0 ots value for bandwidth issue
			//set_bus_ots_by_value(0, 0x0c0b0c0b);
			set_once = true;
			if (debug_flag & DEBUG_FLAG_BASIC_INFO)
				pr_info("update vpu0 read sideband level, set_once=%d\n", set_once);
		}
		if (!sideband_en)
			set_once = false;
			//recovery cpu ots value;
			//set_bus_ots_by_value(0, ots_default_value);
		if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
			pr_info("game/pc mode hit sideband=%d, vf->flag=0x%x, duration=%d, set_once=%d:num/den:%d, %d, src:%d,%d, nocomp=%d\n",
				sideband_en,
				vf->flag,
				vf->duration, set_once,
				sync_duration_num, vinfo->sync_duration_den, src_width, src_height,
				cur_frame_par->nocomp);
	}
}
#endif

s32 layer_swap_frame(struct vframe_s *vf, struct video_layer_s *layer,
		     bool force_toggle,
		     const struct vinfo_s *vinfo, u32 swap_op_flag)
{
	bool first_picture = false;
	bool enable_layer = false;
	bool frame_changed;
	bool sr_phase_changed = false;
	bool frc_changed = false;
	struct disp_info_s *layer_info = NULL;
	int ret = vppfilter_success;
	bool is_mvc = false;
	u8 layer_id;
	bool aisr_update = false;
	struct vframe_s *vf_ext = NULL;
	u32 cur_crop_select = crop_select_mode;

	if (!vf)
		return vppfilter_fail;

	if (IS_DI_PROCESSED(vf->type) || IS_FRC_LINK(vf->type_ext)) {
		if (vf->uvm_vf)
			vf_ext = vf->uvm_vf;
		else
			vf_ext = (struct vframe_s *)vf->vf_ext;

		/* If vf is from di local buffer, don't switch to decode buffer */
		if (HAS_DI_LOCAL_BUF(vf->di_flag))
			vf_ext = NULL;
	}
	layer_id = layer->layer_id;
	layer_info = &glayer_info[layer_id];

	if ((vf->type & VIDTYPE_MVC) && layer_id == 0)
		is_mvc = true;

	if (layer->dispbuf != vf) {
		layer->new_vframe_count++;
		layer->new_frame = true;
		if (!layer->dispbuf ||
		    layer->new_vframe_count == 1 ||
		    (is_local_vf(layer->dispbuf))) {
			first_picture = true;
			if (layer_id == 0)
				frc_muted_frames = frc_mute_frames;
		}
	}

	if (is_afd_available(layer_id)) {
		if (update_afd_param(layer_id, vf, vinfo, cur_crop_select) > 0)
			layer->property_changed = true;
	}
	set_gamemode_policy(layer, vf, vinfo);
	set_video_slice_policy(layer, vf);

	if (layer->property_changed) {
		layer->force_config_cnt = 2;
		layer->property_changed = false;
		force_toggle = true;
	}

	if (layer->force_config_cnt > 0) {
		layer->force_config_cnt--;
		force_toggle = true;
	}

	set_mosaic_vframe_info(layer, layer_info, vf);

	if (!vf_ext) {
		if (layer->switch_vf) {
			force_toggle = true;
			if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info
					("layer%d: force disable switch vf: %px\n",
					layer->layer_id, vf);
		}
		layer->switch_vf = false;
	} else if (layer->switch_vf) {
		if (vf_ext)
			memcpy(&vf_ext->pic_mode, &vf->pic_mode,
				sizeof(struct vframe_pic_mode_s));
		if (!layer->vf_ext)
			force_toggle = true;
	}

	if ((layer->global_debug & DEBUG_FLAG_BASIC_INFO) && first_picture)
		pr_info("first swap picture {%d,%d} pts:%x, switch:%d\n",
			vf->width, vf->height, vf->pts,
			layer->switch_vf ? 1 : 0);
#ifdef CONFIG_AMLOGIC_MEDIA_RESMANAGE
	if (first_picture)
		PR_PIPE_KPI_INFO("TP_VPP_Capbuf_First_Ready_To_DISP",
				vf->decoder_instid, MAIN_INFO,
				"#%d TP_VPP_Capbuf_First_Ready_To_DISP, layer_id %d, {%d,%d} pts:%x, switch:%d, time %llu",
				vf->decoder_instid,
				layer->layer_id,
				vf->width, vf->height, vf->pts,
				layer->switch_vf ? 1 : 0,
				ktime_get_ns());
#endif
	is_framepacking_support(vf);
	aisr_update = aisr_update_frame_info(layer, vf);
	aisr_reshape_addr_set(layer, &layer->aisr_mif_setting);
	set_layer_display_canvas
		(layer,
		(layer->switch_vf && vf_ext) ? vf_ext : vf,
		layer->cur_frame_par, layer_info, __LINE__);

	if (layer->global_debug & DEBUG_FLAG_TRACE_EVENT) {
		struct vframe_s *dispbuf = NULL;
		u32 adapted_mode, info_frame;
		bool print_info = false;

		if (layer->dispbuf && vf &&
			(layer->dispbuf->ratio_control & DISP_RATIO_ADAPTED_PICMODE) &&
			layer->dispbuf->ratio_control == vf->ratio_control &&
			memcmp(&layer->dispbuf->pic_mode, &vf->pic_mode,
			   sizeof(struct vframe_pic_mode_s)))
			print_info = true;
		else if (layer->dispbuf &&
			 memcmp(&layer->dispbuf->pic_mode, &gpic_info[layer_id],
				sizeof(struct vframe_pic_mode_s)))
			print_info = true;
		else if (!layer->dispbuf)
			print_info = true;

		if (layer->dispbuf && print_info) {
			dispbuf = layer->dispbuf;
			adapted_mode = (dispbuf->ratio_control
				& DISP_RATIO_ADAPTED_PICMODE) ? 1 : 0;
			info_frame = (dispbuf->ratio_control
				& DISP_RATIO_INFOFRAME_AVAIL) ? 1 : 0;

			pr_info("VID%d: dispbuf:%p; ratio_control=0x%x;\n",
				layer_id,
				dispbuf, dispbuf->ratio_control);
			pr_info("VID%d: adapted_mode=%d; info_frame=%d;\n",
				layer_id,
				adapted_mode, info_frame);
			pr_info("VID%d: hs=%d, he=%d, vs=%d, ve=%d;\n",
				layer_id,
				dispbuf->pic_mode.hs,
				dispbuf->pic_mode.he,
				dispbuf->pic_mode.vs,
				dispbuf->pic_mode.ve);
			pr_info("VID%d: screen_mode=%d; custom_ar=%d; AFD_enable=%d\n",
				layer_id,
				dispbuf->pic_mode.screen_mode,
				dispbuf->pic_mode.custom_ar,
				dispbuf->pic_mode.AFD_enable);
		}

		if (vf && print_info) {
			dispbuf = vf;
			adapted_mode = (dispbuf->ratio_control
				& DISP_RATIO_ADAPTED_PICMODE) ? 1 : 0;
			info_frame = (dispbuf->ratio_control
				& DISP_RATIO_INFOFRAME_AVAIL) ? 1 : 0;

			pr_info("VID%d: new vf:%p; ratio_control=0x%x;\n",
				layer_id,
				dispbuf, dispbuf->ratio_control);
			pr_info("VID%d: adapted_mode=%d; info_frame=%d;\n",
				layer_id,
				adapted_mode, info_frame);
			pr_info("VID%d: hs=%d, he=%d, vs=%d, ve=%d;\n",
				layer_id,
				dispbuf->pic_mode.hs,
				dispbuf->pic_mode.he,
				dispbuf->pic_mode.vs,
				dispbuf->pic_mode.ve);
			pr_info("VID%d: screen_mode=%d; custom_ar=%d; AFD_enable=%d\n",
				layer_id,
				dispbuf->pic_mode.screen_mode,
				dispbuf->pic_mode.custom_ar,
				dispbuf->pic_mode.AFD_enable);
		}
	}

	frame_changed = is_vframe_changed
		(layer_id,
		layer->dispbuf, vf);
	sr_phase_changed = is_sr_phase_changed();
	frc_changed = is_frc_changed();
	update_nr_pps_scaler(layer, vf);
	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame;
		struct video_layer_s *virtual_layer;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			frame_changed |= is_vframe_changed
					(layer_id,
					 virtual_layer->dispbuf, mosaic_frame->vf);
		}
	}

	if (debug_flag & DEBUG_FLAG_PRINT_FRAME_DETAIL)
		pr_info("first_picture=%d, force_toggle=%d, frame_changed=%d, sr_phase_changed=%d, aisr_update=%d, frc_changed=%d\n",
			first_picture, force_toggle,
			frame_changed, sr_phase_changed,
			aisr_update, frc_changed);
	/* enable new config on the new frames */
	if (first_picture || force_toggle || frame_changed ||
	    sr_phase_changed || aisr_update || frc_changed) {
		u32 op_flag = OP_VPP_MORE_LOG | swap_op_flag;

		if (layer->next_frame_par == layer->cur_frame_par)
			layer->next_frame_par =
				(&layer->frame_parms[0] == layer->next_frame_par) ?
				&layer->frame_parms[1] : &layer->frame_parms[0];
		/* FIXME: remove the global variables */
		//glayer_info[layer_id].reverse = reverse;
		//glayer_info[layer_id].mirror = mirror;
		glayer_info[layer_id].proc_3d_type =
			process_3d_type;
		memcpy(&glayer_info[layer_id].src_crop, &vf->src_crop,
			sizeof(struct src_crop_s));
		glayer_info[layer_id].select_mode = cur_crop_select;
		layer->reverse_local_buff = false;

		if (layer->force_switch_mode == 1)
			op_flag |= OP_FORCE_SWITCH_VF;
		else if (layer->force_switch_mode == 2)
			op_flag |= OP_FORCE_NOT_SWITCH_VF;

		if (HAS_DI_LOCAL_BUF(vf->di_flag) && layer->layer_id != 0)
			op_flag |= OP_HAS_DI_LOCAL;
		ret = vpp_set_filters
			(&glayer_info[layer_id], vf,
			layer->next_frame_par, vinfo,
			(is_amdv_on() &&
			is_amdv_stb_mode() &&
			for_amdv_certification()),
			op_flag);
		if (layer_id == 0 &&
			video_lcevc.vd2_vd1_shared_vf &&
			((!lcevc_smallwindow_enable &&
			layer->next_frame_par->vscale_skip_count >= 1))) {
			/* switch vf to vd2 vf, disable vd2, disable lcevc */
			layer->switch_vd2_vf = true;
			vf  = video_lcevc.enhance_vf;
			switch_from_lcevc_to_nonlcevc(false);
			/* disable vd2 */
			vd_layer[1].global_output = 0;
			if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("%s switch vf to vd2\n", __func__);
		} else {
			layer->switch_vd2_vf = false;
		}
#ifdef ENABLE_DPSS_FRC
#ifdef AMLOGIC_MEDIA_DPSS
		if (layer->layer_id == 0 &&
		    update_frc_link_state(layer, vf, vinfo))
			ret = vppfilter_success_and_switched;
#endif
#endif
#ifdef ENABLE_PLINK
		if (layer->layer_id == 0 &&
		    update_plink_state(layer, vf, vinfo))
			ret = vppfilter_success_and_switched;
#endif
		/* prelink/old postlink/new postlink on vd2 */
		if (layer->layer_id != 0 &&
		    (IS_DI_PRELINK(vf->di_flag) ||
		     (IS_DI_POST(vf->type) && !HAS_DI_LOCAL_BUF(vf->di_flag))))
			ret = vppfilter_success_and_switched;

		/* need flush setting but not switch vf */
		if (HAS_DI_LOCAL_BUF(vf->di_flag) &&
		    (!is_plink_on(layer) || layer->layer_id != 0)) {
			ret = vpp_set_filters
				(&glayer_info[layer_id], vf,
				layer->next_frame_par, vinfo,
				(is_amdv_on() &&
				is_amdv_stb_mode() &&
				for_amdv_certification()),
				op_flag | OP_HAS_DI_LOCAL);
			if (reverse && reverse != glayer_info[layer_id].reverse &&
			    (video_is_meson_txhd2_cpu() || video_is_meson_t6d_cpu()))
				layer->reverse_local_buff = true;
			if (ret && (layer->global_debug & DEBUG_FLAG_BASIC_INFO))
				pr_info
				("layer%d: for di local buffer setting ret:%d\n",
				 layer->layer_id, ret);
			layer->new_vpp_setting = true;
		}
		if (layer->switch_vd2_vf  && layer->layer_id == 0) {
			ret = vpp_set_filters
				(&glayer_info[layer_id], vf,
				layer->next_frame_par, vinfo,
				(is_amdv_on() &&
				is_amdv_stb_mode() &&
				for_amdv_certification()),
				op_flag);
			if (ret && (layer->global_debug & DEBUG_FLAG_BASIC_INFO))
				pr_info
				("layer%d: for lcevc switch_vd2_vf setting ret:%d\n",
				 layer->layer_id, ret);
			layer->new_vpp_setting = true;
		}

		memcpy(&gpic_info[layer_id], &vf->pic_mode,
		       sizeof(struct vframe_pic_mode_s));

		if (ret == vppfilter_success_and_changed ||
		    ret == vppfilter_changed_but_hold ||
			ret == vppfilter_changed_but_switch)
			layer->property_changed = true;

		if (ret != vppfilter_changed_but_hold &&
		    ret != vppfilter_changed_but_switch)
			layer->new_vpp_setting = true;

		if (layer->mosaic_mode) {
			int i;
			struct mosaic_frame_s *mosaic_frame;
			struct video_layer_s *virtual_layer;

			for (i = 0; i < SLICE_NUM; i++) {
				mosaic_frame = get_mosaic_vframe_info(i);
				virtual_layer = &mosaic_frame->virtual_layer;
				if (virtual_layer->next_frame_par ==
					virtual_layer->cur_frame_par)
					virtual_layer->next_frame_par =
						(&virtual_layer->frame_parms[0] ==
						virtual_layer->next_frame_par) ?
						&virtual_layer->frame_parms[1] :
						&virtual_layer->frame_parms[0];

				ret = vpp_set_filters
					(&mosaic_frame->virtual_layer_info,
					mosaic_frame->vf,
					virtual_layer->next_frame_par,
					vinfo,
					false,
					op_flag);

				if (ret == vppfilter_success_and_changed ||
					ret == vppfilter_changed_but_hold ||
					ret == vppfilter_changed_but_switch)
					layer->property_changed = true;

				if (ret != vppfilter_changed_but_hold &&
					ret != vppfilter_changed_but_switch)
					layer->new_vpp_setting = true;
			}
		}

		if (ret == vppfilter_success_and_switched && !vf_ext &&
		    (layer->global_debug & DEBUG_FLAG_BASIC_INFO))
			pr_info
				("Warning: layer%d: pending switch the display to vf_ext %px\n",
				layer->layer_id, vf);
		if (ret == vppfilter_success_and_switched && vf_ext) {
			/* first switch, need re-config vf ext canvas */
			if (!layer->switch_vf) {
				set_layer_display_canvas
					(layer,
					vf_ext,
					layer->cur_frame_par,
					layer_info, __LINE__);
				memcpy(&vf_ext->pic_mode, &vf->pic_mode,
					sizeof(struct vframe_pic_mode_s));
				if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info
						("layer%d: switch to vf_ext %px->%px(%px %px)\n",
						 layer->layer_id, vf, vf_ext,
						 vf->vf_ext, vf->uvm_vf);
			}
			/* if vskip > 1, need set next_frame_par again with dw buffer */
			if ((layer->next_frame_par->vscale_skip_count > 1 ||
			     !glayer_info[layer_id].afbc_support) &&
			    (vf_ext->type & VIDTYPE_COMPRESS)) {
				ret = vpp_set_filters
					(&glayer_info[layer_id], vf_ext,
					layer->next_frame_par, vinfo,
					(is_amdv_on() &&
					is_amdv_stb_mode() &&
					for_amdv_certification()),
					op_flag);
				if (ret == vppfilter_success_and_changed ||
					ret == vppfilter_changed_but_hold ||
					ret == vppfilter_changed_but_switch)
					layer->property_changed = true;
				if (ret != vppfilter_changed_but_hold &&
					ret != vppfilter_changed_but_switch)
					layer->new_vpp_setting = true;
				if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info
					("layer%d: switch and vpp_set_filters ret:%d\n",
					 layer->layer_id, ret);
			}
			layer->switch_vf = true;
		} else {
			/* first switch, need re-config orig vf canvas */
			if (layer->switch_vf || layer->switch_vd2_vf) {
				set_layer_display_canvas
					(layer,
					vf,
					layer->cur_frame_par,
					layer_info, __LINE__);
				if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
					pr_info
						("layer%d: switch to orig vf %px(%px %px)->%px\n",
						layer->layer_id, vf_ext,
						vf->vf_ext, vf->uvm_vf, vf);
			}
			layer->switch_vf = false;
		}
		if (layer->mosaic_mode) {
			int i;
			struct mosaic_frame_s *mosaic_frame;
			struct video_layer_s *virtual_layer;

			for (i = 0; i < SLICE_NUM; i++) {
				mosaic_frame = get_mosaic_vframe_info(i);
				virtual_layer = &mosaic_frame->virtual_layer;

				update_vframe_bit(virtual_layer, mosaic_frame->vf);
			}
		} else {
			update_vframe_bit(layer, vf);
		}
#ifdef CONFIG_AMLOGIC_VPU
		if (layer_id == 0) {
			if ((vf->width > 1920 && vf->height > 1088) ||
			    ((vf->type & VIDTYPE_COMPRESS) &&
			     vf->compWidth > 1920 &&
			     vf->compHeight > 1080)) {
				VPU_VD1_CLK_SWITCH(1);
			} else {
				VPU_VD1_CLK_SWITCH(0);
			}
		} else if (layer_id == 1) {
			if ((vf->width > 1920 && vf->height > 1088) ||
			    ((vf->type & VIDTYPE_COMPRESS) &&
			     vf->compWidth > 1920 &&
			     vf->compHeight > 1080)) {
				VPU_VD2_CLK_SWITCH(1);
			} else {
				VPU_VD2_CLK_SWITCH(0);
			}
		} else if (layer_id == 2) {
			if ((vf->width > 1920 && vf->height > 1088) ||
			    ((vf->type & VIDTYPE_COMPRESS) &&
			     vf->compWidth > 1920 &&
			     vf->compHeight > 1080)) {
				VPU_VD3_CLK_SWITCH(1);
			} else {
				VPU_VD3_CLK_SWITCH(0);
			}
		}
#endif
	}

	if (((vf->type & VIDTYPE_NO_VIDEO_ENABLE) == 0) &&
	    (!layer->force_config_cnt || vf != layer->dispbuf)) {
		if (layer->disable_video == VIDEO_DISABLE_FORNEXT) {
			enable_layer = true;
			layer->disable_video = VIDEO_DISABLE_NONE;
		}
		if (first_picture &&
		    (layer->disable_video !=
		     VIDEO_DISABLE_NORMAL))
			enable_layer = true;
		if (enable_layer) {
			if (layer_id == 0)
				enable_video_layer();
			if (layer_id == 1 || is_mvc)
				enable_video_layer2();
			if (layer_id == 2)
				enable_video_layer3();
		}
	}
	if (vd_layer[0].enabled && !vd_layer[1].enabled &&
		(is_mvc || video_lcevc.vd2_vd1_shared_vf))
		enable_video_layer2();
	if (first_picture || sr_phase_changed)
		layer->new_vpp_setting = true;
	layer->dispbuf = vf;
	layer->cur_vf_type = vf->type;
	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame = NULL;
		struct video_layer_s *virtual_layer = NULL;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			virtual_layer->dispbuf = mosaic_frame->vf;
		}
	}
	if (layer->switch_vf) {
		if (is_vframe_changed(layer_id, layer->vf_ext, vf_ext)) {
			layer->new_vpp_setting = true;
			if (layer->global_debug & DEBUG_FLAG_BASIC_INFO)
				pr_info("layer%d: need prop change for vf_ext: %px\n",
					layer->layer_id, vf_ext);
		}
		layer->vf_ext = vf_ext;
	} else {
		layer->vf_ext = NULL;
	}

#ifdef CONFIG_AMLOGIC_VIDEO_DISPLAY
	vd_vpp_toggle_cur_vf(vf, layer_id);
#endif

	return ret;
}

/* pip apha APIs */
static void vd_set_alpha(struct video_layer_s *layer,
			     struct pip_alpha_scpxn_s *alpha_win)
{
	int i;
	u32 alph_gen_mode = 1;
	/* 0:original, 1:  0.5 alpha 2: 0.25/0.5/0.75 */
	u32 alph_gen_byps = 0;
	u8 vpp_index;
	struct hw_vpp_blend_reg_s *vpp_blend_reg =
		&layer->vpp_blend_reg;
	u32 win_en = layer->alpha_win_en;

	vpp_index = layer->vpp_index;
	/* for vd1 pip alpha, always after memc, need used post vsync */
	if (layer->layer_id == 0 &&
		cur_dev->pre_vsync_enable &&
		vpp_index == PRE_VSYNC)
		vpp_index = VPP0;

	if (!win_en)
		alph_gen_byps = 1;
	cur_dev->rdma_func[vpp_index].rdma_wr(vpp_blend_reg->vd_pip_alph_ctrl,
			  ((0 & 0x1) << 28) |
			  ((win_en & 0xffff) << 12) |
			  ((0 & 0x1ff) << 3) |
			  ((alph_gen_mode & 0x3) << 1) |
			  ((alph_gen_byps & 0x1) << 0));
	for (i = 0; i < MAX_PIP_WINDOW; i++) {
		if (win_en & 1) {
			cur_dev->rdma_func[vpp_index].rdma_wr(vpp_blend_reg->vd_pip_alph_scp_h + i,
				(alpha_win->scpxn_end_h[i] & 0x1fff) << 16 |
				(alpha_win->scpxn_bgn_h[i] & 0x1fff));

			cur_dev->rdma_func[vpp_index].rdma_wr(vpp_blend_reg->vd_pip_alph_scp_v + i,
				(alpha_win->scpxn_end_v[i] & 0x1fff) << 16 |
				(alpha_win->scpxn_bgn_v[i] & 0x1fff));
			win_en >>= 1;
		}
	}
}

void alpha_win_set(struct video_layer_s *layer)
{
	u8 layer_id = layer->layer_id;

	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		if (glayer_info[layer_id].alpha_support) {
			if (layer_id == 0 &&
				get_pi_enabled(layer_id)) {
				layer->alpha_win_en = 1;
				layer->alpha_win.scpxn_bgn_h[0] = glayer_info[layer_id].layer_left;
				layer->alpha_win.scpxn_end_h[0] = glayer_info[layer_id].layer_left +
					glayer_info[layer_id].layer_width - 1;
				layer->alpha_win.scpxn_bgn_v[0] = glayer_info[layer_id].layer_top;
				layer->alpha_win.scpxn_end_v[0] = glayer_info[layer_id].layer_top +
					glayer_info[layer_id].layer_height - 1;
			}
			vd_set_alpha_s5(layer, &layer->alpha_win);
		}
	} else {
		if (glayer_info[layer_id].alpha_support)
			vd_set_alpha(layer, &layer->alpha_win);
	}
}
/*********************************************************
 * vout APIs
 *********************************************************/
int detect_vout_type(const struct vinfo_s *vinfo)
{
	int vout_type = VOUT_TYPE_PROG;
	u32 encl_info_reg, encp_info_reg;

	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == S5_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		if (video_is_meson_a9_cpu()) {
			encl_info_reg = VPU_VENCI_STAT;
			encp_info_reg = VPU_VENCP_STAT_A9;
		} else {
			encl_info_reg = VPU_VENCI_STAT;
			encp_info_reg = VPU_VENCP_STAT;
		}
	} else {
		encl_info_reg = ENCI_INFO_READ;
		encp_info_reg = ENCP_INFO_READ;
	}
	if (vinfo && vinfo->field_height != vinfo->height) {
		if (vinfo->height == 576 || vinfo->height == 480)
			if (cur_dev->display_module == T7_DISPLAY_MODULE ||
				cur_dev->display_module == S5_DISPLAY_MODULE ||
				cur_dev->display_module == T6W_DISPLAY_MODULE)
				vout_type = (READ_VCBUS_REG(encl_info_reg) &
					(1 << 28)) ?
					VOUT_TYPE_BOT_FIELD : VOUT_TYPE_TOP_FIELD;
			else
				vout_type = (READ_VCBUS_REG(encl_info_reg) &
					(1 << 29)) ?
					VOUT_TYPE_BOT_FIELD : VOUT_TYPE_TOP_FIELD;
		else if (vinfo->height == 1080)
			vout_type = (((READ_VCBUS_REG(encp_info_reg) >> 16) &
				0x1fff) < 562) ?
				VOUT_TYPE_TOP_FIELD : VOUT_TYPE_BOT_FIELD;

#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		if (is_vsync_rdma_enable() || cur_dev->latch_enable) {
			if (vout_type == VOUT_TYPE_TOP_FIELD)
				vout_type = VOUT_TYPE_BOT_FIELD;
			else if (vout_type == VOUT_TYPE_BOT_FIELD)
				vout_type = VOUT_TYPE_TOP_FIELD;
		}
#endif
	}
	return vout_type;
}

int calc_hold_line(void)
{
	if ((READ_VCBUS_REG(ENCI_VIDEO_EN) & 1) == 0)
		return READ_VCBUS_REG(ENCP_VIDEO_VAVON_BLINE) >> 1;
	else
		return READ_VCBUS_REG(ENCP_VFIFO2VD_LINE_TOP_START) >> 1;
}

static int get_venc_type(void)
{
	u32 venc_type = 0;

	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 venc_mux = 3;
		u32 venc_addr = VPU_VENC_CTRL;

		venc_mux = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL) & 0x3f;
		venc_mux &= 0x3;

		switch (venc_mux) {
		case 0:
			venc_addr = VPU_VENC_CTRL;
			break;
		case 1:
			venc_addr = VPU1_VENC_CTRL;
			break;
		case 2:
			venc_addr = VPU2_VENC_CTRL;
			break;
		}
		venc_type = READ_VCBUS_REG(venc_addr);
	} else {
		venc_type = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL);
	}
	venc_type &= 0x3;
	return venc_type;
}

u32 get_active_start_line(void)
{
	int active_line_begin = 0;
	u32 offset = 0;
	u32 reg = ENCL_VIDEO_VAVON_BLINE;

	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == S5_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 venc_mux = 3;

		venc_mux = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL) & 0x3f;
		venc_mux &= 0x3;

		switch (venc_mux) {
		case 0:
			offset = 0;
			break;
		case 1:
			offset = 0x600;
			break;
		case 2:
			offset = 0x800;
			break;
		}
		switch (get_venc_type()) {
		case 0:
			reg = ENCI_VFIFO2VD_LINE_TOP_START;
			break;
		case 1:
			reg = ENCP_VIDEO_VAVON_BLINE;
			break;
		case 2:
			reg = ENCL_VIDEO_VAVON_BLINE;
			break;
		}

	} else {
		switch (get_venc_type()) {
		case 0:
			reg = ENCL_VIDEO_VAVON_BLINE;
			break;
		case 1:
			reg = ENCI_VFIFO2VD_LINE_TOP_START;
			break;
		case 2:
			reg = ENCP_VIDEO_VAVON_BLINE;
			break;
		case 3:
			reg = ENCT_VIDEO_VAVON_BLINE;
			break;
		}
	}

	active_line_begin = READ_VCBUS_REG(reg + offset);

	return active_line_begin;
}

u32 get_cur_enc_line(void)
{
	int enc_line = 0;
	unsigned int reg = VPU_VENCI_STAT;
	unsigned int reg_val = 0;
	u32 offset = 0;
	u32 is_interlace = 0, is_encp = 0, start_line = 0, total_line = 0;
	struct vinfo_s *vinfo = NULL;
	u32 venc_type = 0;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return get_cur_enc_line_s5();

	venc_type = get_venc_type();
	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 venc_mux = 3;

		venc_mux = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL) & 0x3f;
		venc_mux &= 0x3;
		switch (venc_mux) {
		case 0:
			offset = 0;
			break;
		case 1:
			offset = 0x600;
			break;
		case 2:
			offset = 0x800;
			break;
		}
		if (video_is_meson_a9_cpu()) {
			switch (venc_type) {
			case 0:
				reg = VPU_VENCI_STAT;
				break;
			case 1:
				is_encp = 1;
				reg = VPU_VENCP_STAT_A9;
				break;
			case 2:
				reg = VPU_VENCL_STAT_A9;
				break;
			}
		} else {
			switch (venc_type) {
			case 0:
				reg = VPU_VENCI_STAT;
				break;
			case 1:
				is_encp = 1;
				reg = VPU_VENCP_STAT;
				break;
			case 2:
				reg = VPU_VENCL_STAT;
				break;
			}
		}
	} else {
		switch (venc_type) {
		case 0:
			reg = ENCL_INFO_READ;
			break;
		case 1:
			reg = ENCI_INFO_READ;
			break;
		case 2:
			is_encp = 1;
			reg = ENCP_INFO_READ;
			break;
		case 3:
			reg = ENCT_INFO_READ;
			break;
		}
	}

	reg_val = READ_VCBUS_REG(reg + offset);

	enc_line = (reg_val >> 16) & 0x1fff;
	/* progressive device + interlace mode
	 * 1080i is encp, top half and bottom half lines
	 * other cvbs is enci
	 */
	vinfo = get_current_vinfo();
	if (vinfo) {
		if (vinfo->field_height != vinfo->height)
			is_interlace = 1;

		if (is_interlace && is_encp) {
			start_line = get_active_start_line();
			total_line = vinfo->field_height + start_line;
			if (enc_line > total_line)
				enc_line -= total_line;
		}
	}

	return enc_line;
}
EXPORT_SYMBOL(get_cur_enc_line);


u32 get_cur_enc_num(void)
{
	u32 enc_num = 0;
	unsigned int reg = VPU_VENCI_STAT;
	unsigned int reg_val = 0;
	u32 offset = 0;
	u32 venc_type = get_venc_type();
	u32 bit_offest = 0;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return get_cur_enc_num_s5();
	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 venc_mux = 3;

		bit_offest = 13;
		venc_mux = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL) & 0x3f;
		venc_mux &= 0x3;
		switch (venc_mux) {
		case 0:
			offset = 0;
			break;
		case 1:
			offset = 0x600;
			break;
		case 2:
			offset = 0x800;
			break;
		}
		if (video_is_meson_a9_cpu()) {
			switch (venc_type) {
			case 0:
				reg = VPU_VENCI_STAT;
				break;
			case 1:
				reg = VPU_VENCP_STAT_A9;
				break;
			case 2:
				reg = VPU_VENCL_STAT_A9;
				break;
			}
		} else {
			switch (venc_type) {
			case 0:
				reg = VPU_VENCI_STAT;
				break;
			case 1:
				reg = VPU_VENCP_STAT;
				break;
			case 2:
				reg = VPU_VENCL_STAT;
				break;
			}
		}
	} else {
		bit_offest = 29;
		switch (venc_type) {
		case 0:
			reg = ENCL_INFO_READ;
			break;
		case 1:
			reg = ENCI_INFO_READ;
			break;
		case 2:
			reg = ENCP_INFO_READ;
			break;
		case 3:
			reg = ENCT_INFO_READ;
			break;
		}
	}

	reg_val = READ_VCBUS_REG(reg + offset);

	enc_num = (reg_val >> bit_offest) & 0x7;
	return enc_num;
}

#ifdef CONFIG_AMLOGIC_VPU
static void do_vpu_delay_work(struct work_struct *work)
{
	unsigned long flags;
	unsigned int r;
	enum vframe_signal_fmt_e fmt = VFRAME_SIGNAL_FMT_INVALID;

	if (vpu_delay_work_flag & VPU_PRIMARY_FMT_CHANGED) {
		vpu_delay_work_flag &= ~VPU_PRIMARY_FMT_CHANGED;
		fmt = (enum vframe_signal_fmt_e)atomic_read(&cur_primary_src_fmt);
		video_send_uevent(VIDEO_FMT_EVENT, fmt);
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		if (vpu_delay_work_flag & VPU_DELAYWORK_APO_FLAG_DOLBY) {
			vpu_delay_work_flag &= ~VPU_DELAYWORK_APO_FLAG_DOLBY;
			set_amdv_apo_enable(false);
			amdv_send_uevent(AMDV_CONT_EVENT, &apo_value);
		}
#endif

	if (vpu_delay_work_flag & VPU_VIDEO_LAYER1_CHANGED)
		vpu_delay_work_flag &= ~VPU_VIDEO_LAYER1_CHANGED;

	if (vpu_delay_work_flag & VPU_VIDEO_LAYER2_CHANGED)
		vpu_delay_work_flag &= ~VPU_VIDEO_LAYER2_CHANGED;

	if (vpu_delay_work_flag & VPU_VIDEO_LAYER3_CHANGED)
		vpu_delay_work_flag &= ~VPU_VIDEO_LAYER3_CHANGED;

	spin_lock_irqsave(&delay_work_lock, flags);

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		r = 0xffffffff;
	else
		r = READ_VCBUS_REG(VPP_MISC + cur_dev->vpp_off);

	if (vpu_mem_power_off_count > 0) {
		vpu_mem_power_off_count--;

		if (vpu_mem_power_off_count == 0) {
			if ((vpu_delay_work_flag &
			     VPU_DELAYWORK_MEM_POWER_OFF_VD1) &&
			    ((r & VPP_VD1_PREBLEND) == 0)) {
				vpu_delay_work_flag &=
				    ~VPU_DELAYWORK_MEM_POWER_OFF_VD1;
				vpu_dev_mem_power_down(vd1_vpu_dev);
				vpu_dev_mem_power_down(afbc_vpu_dev);
#ifdef DI_POST_PWR
				vpu_dev_mem_power_down(di_post_vpu_dev);
#endif
				if (!legacy_vpp)
					vpu_dev_mem_power_down
					(vd1_scale_vpu_dev);
				if (glayer_info[0].fgrain_support)
					vpu_dev_mem_power_down
						(vpu_fgrain0);
			}

			if ((vpu_delay_work_flag &
			     VPU_DELAYWORK_MEM_POWER_OFF_VD2) &&
			    ((r & VPP_VD2_PREBLEND) == 0)) {
				vpu_delay_work_flag &=
				    ~VPU_DELAYWORK_MEM_POWER_OFF_VD2;
				vpu_dev_mem_power_down(vd2_vpu_dev);
				vpu_dev_mem_power_down(afbc2_vpu_dev);
				if (!legacy_vpp)
					vpu_dev_mem_power_down
					(vd2_scale_vpu_dev);
				if (glayer_info[1].fgrain_support)
					vpu_dev_mem_power_down
						(vpu_fgrain1);
			}
			#ifdef vpu_clk
			if ((vpu_delay_work_flag &
			     VPU_DELAYWORK_MEM_POWER_OFF_VD3)) {
				vpu_delay_work_flag &=
				    ~VPU_DELAYWORK_MEM_POWER_OFF_VD3;
				vpu_dev_mem_power_down(vd3_vpu_dev);
				vpu_dev_mem_power_down(afbc3_vpu_dev);
				if (!legacy_vpp)
					vpu_dev_mem_power_down
					(vd3_scale_vpu_dev);
				if (glayer_info[2].fgrain_support)
					vpu_dev_mem_power_down
						(vpu_fgrain2);
			}
			#endif
		}
	}

	if (dv_mem_power_off_count > 0) {
		dv_mem_power_off_count--;
		if (dv_mem_power_off_count == 0) {
			if ((vpu_delay_work_flag &
			     VPU_DELAYWORK_MEM_POWER_OFF_DOLBY0)) {
				vpu_delay_work_flag &=
				    ~VPU_DELAYWORK_MEM_POWER_OFF_DOLBY0;
				vpu_dev_mem_power_down(vpu_dolby0);
			}
			if ((vpu_delay_work_flag &
				VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1A)) {
				vpu_delay_work_flag &=
					 ~VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1A;
				vpu_dev_mem_power_down(vpu_dolby1a);
			}
			if ((vpu_delay_work_flag &
				VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1B)) {
				vpu_delay_work_flag &=
					~VPU_DELAYWORK_MEM_POWER_OFF_DOLBY1B;
				vpu_dev_mem_power_down(vpu_dolby1b);
			}
			if ((vpu_delay_work_flag &
				VPU_DELAYWORK_MEM_POWER_OFF_DOLBY2)) {
				vpu_delay_work_flag &=
				~VPU_DELAYWORK_MEM_POWER_OFF_DOLBY2;
				vpu_dev_mem_power_down(vpu_dolby2);
			}
			if ((vpu_delay_work_flag &
				VPU_DELAYWORK_MEM_POWER_OFF_DOLBY_CORE3)) {
				vpu_delay_work_flag &=
				~VPU_DELAYWORK_MEM_POWER_OFF_DOLBY_CORE3;
				vpu_dev_mem_power_down(vpu_dolby_core3);
			}
			if ((vpu_delay_work_flag &
				VPU_DELAYWORK_MEM_POWER_OFF_PRIME_DOLBY)) {
				vpu_delay_work_flag &=
				~VPU_DELAYWORK_MEM_POWER_OFF_PRIME_DOLBY;
				vpu_dev_mem_power_down(vpu_prime_dolby_ram);
			}
		}
	}
	spin_unlock_irqrestore(&delay_work_lock, flags);
}

void vpu_work_process(void)
{
	if (vpu_delay_work_flag)
		schedule_work(&vpu_delay_work);
}
#endif

int vpp_crc_check(u32 vpp_crc_en, u8 vpp_index)
{
	u32 val = 0;
	int vpp_crc_result = 0;
	static u32 val_pre, crc_cnt;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return vpp_crc_check_s5(vpp_crc_en, vpp_index);
	if (vpp_crc_en && cpu_after_eq(MESON_CPU_MAJOR_ID_SM1)) {
		if (cur_dev->display_module == C3_DISPLAY_MODULE &&
			video_is_after_meson_c5_cpu())
			cur_dev->rdma_func[vpp_index].rdma_wr(VPU_VOUT_CRC_CHK, 1);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr(VPP_CRC_CHK, 1);
		if (crc_cnt >= 1) {
			if (cur_dev->display_module == C3_DISPLAY_MODULE &&
				video_is_after_meson_c5_cpu())
				val = cur_dev->rdma_func[vpp_index].rdma_rd(VPU_VOUT_RO_CRCSUM);
			else
				val = cur_dev->rdma_func[vpp_index].rdma_rd(VPP_RO_CRCSUM);
			if (val_pre && val != val_pre)
				vpp_crc_result = -1;
			else
				vpp_crc_result = val;
		}
		val_pre = val;
		crc_cnt++;
	} else {
		crc_cnt  = 0;
	}
	return vpp_crc_result;
}

int vpp_crc_viu2_check(u32 vpp_crc_en)
{
	int vpp_crc_result = 0;

	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return 0;
	if (vpp_crc_en) {
		if (video_is_meson_a9_cpu())
			vpp_crc_result = READ_VCBUS_REG(VPP1_CRC_RO);
		else
			vpp_crc_result = READ_VCBUS_REG(VPP2_RO_CRCSUM);
	}

	return vpp_crc_result;
}

void enable_vpp_crc_viu2(u32 vpp_crc_en)
{
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;
	if (vpp_crc_en) {
		if (video_is_meson_a9_cpu())
			WRITE_VCBUS_REG_BITS(VPP1_TOP_CTRL, 1, 0, 1);
		else
			WRITE_VCBUS_REG_BITS(VPP2_CRC_CHK, 1, 0, 1);
	}
}

#ifdef TMP_DISABLE
int get_osd_reverse(void)
{
	u8 vpp_index = VPP0;

	return (cur_dev->rdma_func[vpp_index].rdma_rd
		(VIU_OSD1_BLK0_CFG_W0) >> 28) & 3;
}
EXPORT_SYMBOL(get_osd_reverse);
#endif

void dump_pps_coefs_info(u8 layer_id, u8 bit9_mode, u8 coef_type)
{
	u32 pps_coef_idx_save;
	int i;
	struct hw_pps_reg_s *vd_pps_reg;
	struct vd_pps_reg_s *vd_pps_reg_s5;
	u8 layer_index;
	int scaler_sep_coef_en;

	/* bit9_mode : 0 8bit, 1: 9bit*/
	/* coef_type : 0 horz, 1: vert*/
	vd_pps_reg = &vd_layer[layer_id].pps_reg;
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		if (layer_id != 0)
			layer_index = layer_id + SLICE_NUM - 1;
		else
			layer_index = layer_id;
		vd_pps_reg_s5 = &vd_proc_reg.vd_pps_reg[layer_index];
		memcpy(&vd_pps_reg, &vd_pps_reg_s5, sizeof(vd_pps_reg_s5));
	}
	scaler_sep_coef_en = cur_dev->scaler_sep_coef_en;
	if (layer_id == 0xff) {
		vd_pps_reg = &cur_dev->aisr_pps_reg;
		scaler_sep_coef_en = 0;
		layer_id = 0;
	}
	pps_coef_idx_save = READ_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx);
	if (hscaler_8tap_enable[layer_id]) {
		if (bit9_mode) {
			if (coef_type == 0) {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ |
					VPP_COEF_9BIT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 8TAP 9bit HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 8TAP 9bit HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));

				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ |
					VPP_COEF_VERT_CHROMA |
					VPP_COEF_9BIT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 8TAP 9bit HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 8TAP 9bit HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 8TAP 9bit HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 8TAP 9bit HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_HORZ_CHROMA_PARTB |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 8TAP 9bit HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 8TAP 9bit HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			} else {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_VERT |
					VPP_COEF_9BIT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 9bit VERT coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 9bit VERT coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_VERT_CHROMA |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 9bit VERT chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 9bit VERT chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			}
		} else {
			if (coef_type == 0) {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ);
				pr_info("[0x%x]=0x%lx",
					vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 8TAP HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ |
					VPP_COEF_VERT_CHROMA);
				pr_info("[0x%x]=0x%lx",
					vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ |
					VPP_COEF_VERT_CHROMA);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 8 TAP HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF);
					pr_info("[0x%x]=0x%lx",
					vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_SEP_COEF_HORZ_CHROMA |
					VPP_SEP_COEF);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 8TAP HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_HORZ_CHROMA_PARTB |
						VPP_SEP_COEF);
					pr_info("[0x%x]=0x%lx",
					vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_SEP_COEF_HORZ_CHROMA_PARTB |
					VPP_SEP_COEF);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 8 TAP HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			} else {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_VERT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 VERT coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (cur_dev->scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_VERT_CHROMA |
						VPP_SEP_COEF);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 VERT chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			}
		}
	} else {
		if (bit9_mode) {
			if (coef_type == 0) {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ |
					VPP_COEF_9BIT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 9bit HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 9bit HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 9bit HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 9bit HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			} else {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_VERT |
					VPP_COEF_9BIT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 9bit VERT coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 9bit VERT coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_VERT_CHROMA |
						VPP_SEP_COEF |
						VPP_COEF_9BIT);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 9bit VERT chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 9bit VERT chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			}
		} else {
			if (coef_type == 0) {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_HORZ);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 HORZ coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_HORZ_CHROMA |
						VPP_SEP_COEF);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 HORZ chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			} else {
				WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
					VPP_COEF_RD_CBUS |
					VPP_COEF_VERT);
				READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
				for (i = 0;
					i < VPP_FILER_COEFS_NUM; i++)
					pr_info("VD1 VERT coef[%d]=%x\n",
					i,
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				if (scaler_sep_coef_en) {
					WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
						VPP_COEF_RD_CBUS |
						VPP_SEP_COEF_VERT_CHROMA |
						VPP_SEP_COEF);
					READ_VCBUS_REG(vd_pps_reg->vd_scale_coef);
					for (i = 0;
						i < VPP_FILER_COEFS_NUM; i++)
						pr_info("VD1 VERT chroma coef[%d]=%x\n",
						i,
						READ_VCBUS_REG(vd_pps_reg->vd_scale_coef));
				}
			}
		}
	}
	WRITE_VCBUS_REG(vd_pps_reg->vd_scale_coef_idx,
			pps_coef_idx_save);
}
/*********************************************************
 * Film Grain APIs
 *********************************************************/
//#define FGRAIN_TBL_SIZE  (498 * 16)
/* for the 2x2 mosaic mode, the lut_dma reads two fgrain tables each time */
#define FGRAIN_TBL_MOSAIC_SIZE  (FGRAIN_TBL_SIZE * 2)

#ifdef CONFIG_AMLOGIC_MEDIA_LUT_DMA
static void fgrain_set_config(struct video_layer_s *layer,
				  struct fgrain_setting_s *setting, u8 vpp_index)
{
	u32 reg_fgrain_glb_en = 1 << 0;
	u32 reg_fgrain_loc_en = 1 << 1;
	u32 reg_block_mode = 1 << 2;
	u32 reg_rev_mode = 0 << 4;
	u32 reg_comp_bits = 0 << 6;
	/* unsigned , RW, default = 0:8bits; 1:10bits, else 12 bits */
	u32 reg_fmt_mode = 2 << 8;
	/* unsigned , RW, default =  0:444; 1:422; 2:420; 3:reserved */
	u32 reg_last_in_mode = 0;
	/* for none-afbc, it need set to 1,  default it is 0 */
	u32 reg_fgrain_ext_imode = 1;
	/*  unsigned , RW, default = 0 to indicate the
	 *input data is *4 in 8bit mode
	 */
	u32 frm_chg_auto_en = 0;
	u32 reg_use_input_size = 1;
	u32 reg_slice_size_num = 1;
	u32 layer_id = 0;
	struct hw_fg_reg_s *fg_reg;

	if (!glayer_info[layer->layer_id].fgrain_support)
		return;
	if (!setting)
		return;
	layer_id = setting->id;
	fg_reg = &layer->fg_reg;

	reg_block_mode = setting->afbc << 2;
	reg_rev_mode = setting->reverse << 4;
	reg_comp_bits = setting->bitdepth << 6;
	reg_fmt_mode = setting->fmt_mode << 8;
	reg_last_in_mode = setting->last_in_mode;

	if (cur_dev->mosaic_support) {
		if (vd_layer[0].mosaic_mode) {
			frm_chg_auto_en = 1;
			reg_use_input_size = 0;
		}
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
				       frm_chg_auto_en, 30, 1);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
				       reg_use_input_size, 29, 1);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
				       reg_slice_size_num, 26, 3);
	}
	cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
			       reg_fgrain_glb_en |
			       reg_fgrain_loc_en |
			       reg_block_mode |
			       reg_rev_mode |
			       reg_comp_bits |
			       reg_fmt_mode,
			       0, 10);
	cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
			       reg_last_in_mode, 14, 1);
	if (cur_dev->display_module == T6W_DISPLAY_MODULE)
		reg_fgrain_ext_imode = 0;
	cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
			       reg_fgrain_ext_imode, 16, 1);
}

static void fgrain_start(struct video_layer_s *layer, u8 vpp_index)
{
	u32 reg_fgrain_glb_en = 1 << 0;
	u32 reg_fgrain_loc_en = 1 << 1;
	struct hw_fg_reg_s *fg_reg;
	u8 layer_id = layer->layer_id;

	if (!glayer_info[layer_id].fgrain_support)
		return;
	if (glayer_info[layer_id].fgrain_start)
		return;
	fg_reg = &layer->fg_reg;

	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		u32 vfcd_src_sel = 0;

		//karry not sure
		if (layer_id == 0 && is_frc_link_on(layer)) {
			vfcd_src_sel = 4;
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPU_AXIRD_FG_CTRL,
				vfcd_src_sel, 0, 4);
			return;
		} else if ((layer_id == 0) && !is_frc_link_on(layer)) {
			vfcd_src_sel = 4;
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPU_AXIRD_FG_CTRL,
				vfcd_src_sel, 0, 4);
		} else if (layer_id == 1) {
			vfcd_src_sel = 6;
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPU_AXIRD_FG_CTRL_1,
				1, 8, 1);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(VPU_AXIRD_FG_CTRL_1,
				vfcd_src_sel, 0, 4);
		}
	}
	cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
			       reg_fgrain_glb_en |
			       reg_fgrain_loc_en,
			       0, 2);
	if (layer->mosaic_mode) {
		struct mosaic_frame_s *mosaic_frame = NULL;
		struct video_layer_s *virtual_layer = NULL;

		if (layer_id > 1)
			return;
		mosaic_frame = get_mosaic_vframe_info(layer_id * 2 + 1);
		virtual_layer = &mosaic_frame->virtual_layer;
		fg_reg = &virtual_layer->fg_reg;
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
							   reg_fgrain_glb_en |
							   reg_fgrain_loc_en,
							   0, 2);
	}
	glayer_info[layer_id].fgrain_start = true;
	glayer_info[layer_id].fgrain_force_update = true;
	if (debug_common_flag & DEBUG_FLAG_COMMON_FG)
		pr_info("%s:vd=%d, mosaic_mode:%d\n",
			__func__, layer->layer_id, layer->mosaic_mode);
}

static void fgrain_stop(struct video_layer_s *layer, u8 vpp_index)
{
	u32 reg_fgrain_glb_en = 1 << 0;
	u32 reg_fgrain_loc_en = 0 << 1;
	struct hw_fg_reg_s *fg_reg;
	u8 layer_id = layer->layer_id;
	u32 channel = FILM_GRAIN0_CHAN;

	if (!glayer_info[layer_id].fgrain_support)
		return;
	if (!glayer_info[layer_id].fgrain_start)
		return;
	fg_reg = &layer->fg_reg;

	cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
			       reg_fgrain_glb_en |
			       reg_fgrain_loc_en,
			       0, 2);
	if (layer->mosaic_mode) {
		struct mosaic_frame_s *mosaic_frame = NULL;
		struct video_layer_s *virtual_layer = NULL;

		mosaic_frame = get_mosaic_vframe_info(layer_id * 2 + 1);
		virtual_layer = &mosaic_frame->virtual_layer;
		fg_reg = &virtual_layer->fg_reg;
		cur_dev->rdma_func[vpp_index].rdma_wr_bits(fg_reg->fgrain_ctrl,
							   reg_fgrain_glb_en |
							   reg_fgrain_loc_en,
							   0, 2);
	}
	glayer_info[layer_id].fgrain_start = false;
	//disable lut_dma

	if (layer_id == 0)
		channel = FILM_GRAIN0_CHAN;
	else if (layer_id == 1)
		channel = FILM_GRAIN1_CHAN;
	else if (layer_id == 2)
		channel = FILM_GRAIN2_CHAN;

	lut_dma_disable(LUT_DMA_WR, channel, layer->vpp_index);
	if (debug_common_flag & DEBUG_FLAG_COMMON_FG)
		pr_info("%s:vd=%d, mosaic_mode:%d\n",
			__func__, layer->layer_id, layer->mosaic_mode);
}

static void fgrain_set_window(struct video_layer_s *layer,
			      struct fgrain_setting_s *setting,
			      u8 vpp_index)
{
	struct hw_fg_reg_s *fg_reg;

	fg_reg = &layer->fg_reg;
	cur_dev->rdma_func[vpp_index].rdma_wr(fg_reg->fgrain_win_h,
			  (setting->start_x << 0) |
			  (setting->end_x << 16));
	cur_dev->rdma_func[vpp_index].rdma_wr(fg_reg->fgrain_win_v,
			  (setting->start_y << 0) |
			  (setting->end_y << 16));
}

static int fgrain_init(u8 layer_id, u32 table_size)
{
	int ret;
	u32 channel = FILM_GRAIN0_CHAN;
	struct lut_dma_set_t lut_dma_set;

	if (!glayer_info[layer_id].fgrain_support)
		return -1;
	if (layer_id == 0)
		channel = FILM_GRAIN0_CHAN;
	else if (layer_id == 1)
		channel = FILM_GRAIN1_CHAN;
	else if (layer_id == 2)
		channel = FILM_GRAIN2_CHAN;
	lut_dma_set.channel = channel;
	lut_dma_set.dma_dir = LUT_DMA_WR;
	lut_dma_set.irq_source = VIU1_VSYNC;
	lut_dma_set.mode = LUT_DMA_MANUAL;
	lut_dma_set.table_size = table_size;
	ret = lut_dma_register(&lut_dma_set);
	if (ret >= 0) {
		glayer_info[layer_id].lut_dma_support = 1;

	} else {
		pr_info("%s failed, fg not support\n", __func__);
		glayer_info[layer_id].lut_dma_support = 0;
	}
	return ret;
}

static void fgrain_uninit(u8 layer_id)
{
	u32 channel = FILM_GRAIN0_CHAN;

	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		fgrain_uninit_s5(layer_id);
		return;
	}
	if (!glayer_info[layer_id].fgrain_support)
		return;

	if (layer_id == 0)
		channel = FILM_GRAIN0_CHAN;
	else if (layer_id == 1)
		channel = FILM_GRAIN1_CHAN;
	else if (layer_id == 2)
		channel = FILM_GRAIN2_CHAN;

	lut_dma_unregister(LUT_DMA_WR, channel);
}

static int fgrain_write(u32 layer_id, ulong fgs_table_addr)
{
	int table_size = FGRAIN_TBL_SIZE;
	u32 channel = 0;

	if (layer_id == 0)
		channel = FILM_GRAIN0_CHAN;
	else if (layer_id == 1)
		channel = FILM_GRAIN1_CHAN;
	else if (layer_id == 2)
		channel = FILM_GRAIN2_CHAN;

	if (vd_layer[0].mosaic_mode)
		table_size = FGRAIN_TBL_MOSAIC_SIZE;
	lut_dma_write_phy_addr(channel,
			       fgs_table_addr,
			       table_size,
			       vd_layer[layer_id].vpp_index);
	return 0;
}

static int get_viu_irq_source(u8 vpp_index)
{
	u32 venc_mux = 3;
	u32 irq_source = ENCP_GO_FIELD;

	venc_mux = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL) & 0x3f;
	venc_mux >>= (vpp_index * 2);
	venc_mux &= 0x3;

	switch (venc_mux) {
	case 0:
		/* venc0 */
		irq_source = VENC0_GO_FIELD;
		break;
	case 1:
		irq_source = VENC1_GO_FIELD;
		break;
	case 2:
		irq_source = VENC2_GO_FIELD;
		break;
	}
	return irq_source;
}

static int get_viu_irq_source_t6w(u8 layer_id)
{
	u32 irq_source = FGRAIN0_DMA;

	switch (layer_id) {
	case 0:
		irq_source = FGRAIN0_DMA;
		break;
	case 1:
		irq_source = FGRAIN1_DMA;
		break;
	default:
		pr_info("%s layer%d fg not support\n", __func__, layer_id);
		break;
	}
	return irq_source;
}

static void fgrain_update_irq_source(u8 layer_id, u8 vpp_index)
{
	u32 irq_source = ENCP_GO_FIELD;
	u32 viu, channel = 0;

	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		irq_source = get_viu_irq_source_t6w(layer_id);
	} else if (cur_dev->display_module == T7_DISPLAY_MODULE) {
		/* get vpp0 irq source */
		irq_source = get_viu_irq_source(vpp_index);
	} else {
		viu = READ_VCBUS_REG(VPU_VIU_VENC_MUX_CTRL) & 0x3;

		switch (viu) {
		case 0:
			irq_source = ENCL_GO_FIELD;
			break;
		case 1:
			irq_source = ENCI_GO_FIELD;
			break;
		case 2:
			irq_source = ENCP_GO_FIELD;
			break;
		}
	}
	if (layer_id == 0)
		channel = FILM_GRAIN0_CHAN;
	else if (layer_id == 1)
		channel = FILM_GRAIN1_CHAN;
	else if (layer_id == 2)
		channel = FILM_GRAIN2_CHAN;
	lut_dma_update_irq_source(channel, irq_source, vpp_index);
}

static void _fgrain_config(struct video_layer_s *layer,
		   struct vpp_frame_par_s *frame_par,
		   struct mif_pos_s *mif_setting,
		   struct fgrain_setting_s *setting,
		   struct vframe_s *vf)
{
	u32 type;
	u8 layer_id;

	if (!vf || !mif_setting || !setting || !frame_par) {
		pr_err("%s, wrong param: %p %p %p %p\n",
			__func__, vf, mif_setting, setting, frame_par);
		return;
	}
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;
	layer_id = layer->layer_id;
	if (!glayer_info[layer_id].fgrain_support)
		return;
	if (!glayer_info[layer_id].lut_dma_support)
		return;
	setting->id = layer_id;
	type = vf->type;
	if (frame_par->nocomp)
		type &= ~VIDTYPE_COMPRESS;

	if (type & VIDTYPE_COMPRESS) {
		/* 1:afbc mode or 0: non-afbc mode  */
		setting->afbc = 1;
		/* bit[2]=0, non-afbc mode */
		setting->last_in_mode = 0;
		/* afbc copress is always 420 */
		setting->fmt_mode = 2;
		setting->used = 1;
		if (BITDEPTH_HAS(vf->bitdepth, BITDEPTH_Y10))
			setting->bitdepth = 1;
		else
			setting->bitdepth = 0;
	} else {
		setting->afbc = 0;
		setting->last_in_mode = 1;
		if (type & VIDTYPE_VIU_NV21) {
			setting->fmt_mode = 2;
			setting->used = 1;
		} else {
			/* only support 420 */
			setting->used = 0;
		}
		/* fg after mif always 10 bits */
		setting->bitdepth = 1;
	}

	if (glayer_info[layer_id].reverse)
		setting->reverse = 3;
	else
		setting->reverse = 0;

	setting->start_x = mif_setting->start_x_lines;
	setting->end_x = mif_setting->end_x_lines;
	setting->start_y = mif_setting->start_y_lines;
	setting->end_y = mif_setting->end_y_lines;

	/* if VFCD is supported, FG window alignment is not required */
	if (!(cur_dev->display_module == T6W_DISPLAY_MODULE)) {
		if (setting->afbc) {
			setting->start_x = setting->start_x / 32 * 32;
			setting->end_x = setting->end_x / 32 * 32;
			setting->start_y = setting->start_y / 4 * 4;
			setting->end_y = setting->end_y / 4 * 4;
		} else {
			setting->end_x = (setting->end_x >> 1) << 1;
			setting->end_y = (setting->end_y >> 1) << 1;

			setting->start_x = (setting->start_x >> 1) << 1;
			setting->start_y = (setting->start_y >> 1) << 1;
		}
	}
}

void fgrain_config(struct video_layer_s *layer,
		   struct vpp_frame_par_s *frame_par,
		   struct mif_pos_s *mif_setting,
		   struct fgrain_setting_s *setting,
		   struct vframe_s *vf)
{
	_fgrain_config(layer, frame_par, mif_setting, setting, vf);
	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame = NULL;
		struct video_layer_s *virtual_layer = NULL;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			_fgrain_config(virtual_layer,
				       virtual_layer->cur_frame_par,
				       &virtual_layer->mif_setting,
				       &virtual_layer->fgrain_setting,
				       virtual_layer->dispbuf);
		}
	}
}

void _fgrain_setting(struct video_layer_s *layer,
		     struct fgrain_setting_s *setting,
		     struct vframe_s *vf)
{
	u8 vpp_index, layer_id;

	if (!vf || !setting)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return;

	layer_id = layer->layer_id;
	if (!glayer_info[layer_id].lut_dma_support)
		return;
	vpp_index = layer->vpp_index;
	if (!setting->used || !vf->fgs_valid ||
	    !glayer_info[layer_id].fgrain_enable)
		fgrain_stop(layer, vpp_index);
	if (glayer_info[layer_id].fgrain_enable) {
		if (setting->used && vf->fgs_valid &&
		    vf->fgs_table_adr) {
			fgrain_set_config(layer, setting, vpp_index);
			fgrain_set_window(layer, setting, vpp_index);
		}
	}
	if (debug_common_flag & DEBUG_FLAG_COMMON_FG)
		pr_info("%s:vd=%d, fgrain_enable=%d, fgs_valid=%d\n",
			__func__,
			layer->layer_id,
			glayer_info[layer_id].fgrain_enable,
			vf->fgs_valid);
}

void fgrain_setting(struct video_layer_s *layer,
		    struct fgrain_setting_s *setting,
		    struct vframe_s *vf)
{
	_fgrain_setting(layer, setting, vf);
	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame = NULL;
		struct video_layer_s *virtual_layer = NULL;

		for (i = 0; i < SLICE_NUM; i++) {
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			_fgrain_setting(virtual_layer,
				       &virtual_layer->fgrain_setting,
				       virtual_layer->dispbuf);
		}
	}
}

void _fgrain_update_table(struct video_layer_s *layer,
			 struct vframe_s *vf)
{
	u8 vpp_index, layer_id;

	if (!vf)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return fgrain_update_table_s5(layer, vf);
	layer_id = layer->layer_id;
	if (!glayer_info[layer_id].lut_dma_support)
		return;
	vpp_index = layer->vpp_index;
	if (!vf->fgs_valid || !glayer_info[layer_id].fgrain_enable)
		fgrain_stop(layer, vpp_index);

	if (glayer_info[layer_id].fgrain_enable) {
		if (vf->fgs_valid && vf->fgs_table_adr) {
			fgrain_start(layer, vpp_index);
			fgrain_update_irq_source(layer_id, vpp_index);
			fgrain_write(layer_id, vf->fgs_table_adr);
		}
	}
	if (debug_common_flag & DEBUG_FLAG_COMMON_FG_MORE)
		pr_info("%s:vd=%d, fgrain_enable=%d, fgs_valid=%d\n",
			__func__,
			layer->layer_id,
			glayer_info[layer_id].fgrain_enable,
			vf->fgs_valid);
}

void fgrain_update_table(struct video_layer_s *layer,
			 struct vframe_s *vf)
{
	_fgrain_update_table(layer, vf);
	if (layer->mosaic_mode) {
		int i;
		struct mosaic_frame_s *mosaic_frame = NULL;
		struct video_layer_s *virtual_layer = NULL;

		for (i = 0; i < SLICE_NUM; i++) {
			/* slice 0 and 1 share one FG
			 * slice 2 and 3 share another FG
			 */
			if (i % 2)
				continue;
			mosaic_frame = get_mosaic_vframe_info(i);
			virtual_layer = &mosaic_frame->virtual_layer;
			_fgrain_update_table(virtual_layer, virtual_layer->dispbuf);
		}
	}
}
#else
static int fgrain_init(u8 layer_id, u32 table_size)
{
	pr_info("warning: film grain not support!\n");
	return 0;
}

static void fgrain_uninit(u8 layer_id)
{
}

void fgrain_config(struct video_layer_s *layer,
		   struct vpp_frame_par_s *frame_par,
		   struct mif_pos_s *mif_setting,
		   struct fgrain_setting_s *setting,
		   struct vframe_s *vf)
{
}

void fgrain_setting(struct video_layer_s *layer,
		    struct fgrain_setting_s *setting,
		    struct vframe_s *vf)
{
}

void fgrain_update_table(struct video_layer_s *layer,
			 struct vframe_s *vf)

{
}
#endif

#define DI_HF_Y_REVERSE
bool aisr_update_frame_info(struct video_layer_s *layer,
			 struct vframe_s *vf)
{
	struct vpp_frame_par_s *aisr_frame_par = NULL;

	if (!is_layer_aisr_supported(layer))
		return false;
	/* update layer->aisr_mif_setting */
	if (vf->vc_private &&
	    vf->vc_private->flag & VC_FLAG_AI_SR &&
	    !check_aisr_need_disable(layer)) {
		struct vf_nn_sr_t *srout_data = NULL;

		//layer->slice_num = 1;
		layer->aisr_mif_setting.aisr_enable = 1;
		srout_data = vf->vc_private->srout_data;
		if (srout_data) {
			u32 reshape_scaler;
			u32 src_w, src_h;
			u32 di_hf_y_reverse;

			layer->aisr_mif_setting.src_w =
				srout_data->hf_width;
			layer->aisr_mif_setting.src_h =
				srout_data->hf_height;
			layer->aisr_mif_setting.src_align_w =
				srout_data->hf_align_w;
			layer->aisr_mif_setting.src_align_h =
				srout_data->hf_align_h;
			layer->aisr_mif_setting.buf_align_w =
				srout_data->buf_align_w;
			layer->aisr_mif_setting.buf_align_h =
				srout_data->buf_align_h;
			layer->aisr_mif_setting.phy_addr =
				srout_data->nn_out_phy_addr;
			layer->aisr_mif_setting.x_start = 0;
			layer->aisr_mif_setting.x_end =
				layer->aisr_mif_setting.src_w - 1;
			layer->aisr_mif_setting.y_start = 0;
			layer->aisr_mif_setting.y_end =
				layer->aisr_mif_setting.src_h - 1;
			layer->aisr_mif_setting.in_ratio =
				srout_data->nn_mode;
			layer->aisr_mif_setting.little_endian = 1;
			layer->aisr_mif_setting.swap_64bit = 0;
			aisr_frame_par = &cur_dev->aisr_frame_parms;
			src_w = layer->aisr_mif_setting.src_w;
			src_h = layer->aisr_mif_setting.src_h;
			aisr_frame_par->video_input_w = src_w;
			aisr_frame_par->video_input_h = src_h;
			reshape_scaler = layer->aisr_mif_setting.in_ratio + 1;
			src_w = src_w * reshape_scaler;
			src_h = src_h * reshape_scaler;
			aisr_frame_par->reshape_output_w = src_w;
			aisr_frame_par->reshape_output_h = src_h;
			aisr_frame_par->reshape_scaler_w = reshape_scaler;
			aisr_frame_par->reshape_scaler_h = reshape_scaler;
			if (vf->hf_info && vf->hf_info->revert_mode)
				di_hf_y_reverse = 1;
			else
				di_hf_y_reverse = 0;
			/* mif setting changed, need new_vpp_setting to true */
			if (di_hf_y_reverse != layer->aisr_mif_setting.di_hf_y_reverse)
				layer->new_vpp_setting = true;
			layer->aisr_mif_setting.di_hf_y_reverse = di_hf_y_reverse;
			if (debug_common_flag & DEBUG_FLAG_COMMON_AISR)
				pr_info("%s(%d):aisr_enable(%d, %d)\n",
					__func__, __LINE__,
					layer->aisr_mif_setting.aisr_enable,
					cur_dev->aisr_enable);
		}
	} else {
		layer->aisr_mif_setting.aisr_enable = 0;
	}
	if (layer->aisr_mif_setting.aisr_enable !=
		cur_dev->aisr_enable)
		layer->new_vpp_setting = true;
	return layer->new_vpp_setting;
}

void aisr_reshape_addr_set(struct video_layer_s *layer,
				  struct aisr_setting_s *aisr_mif_setting)
{
	ulong baddr[4][4];
	ulong baddr_base = aisr_mif_setting->phy_addr;
	u32 aisr_stride, aisr_align_h;
	int i, j;

	if (!is_layer_aisr_supported(layer))
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		aisr_reshape_addr_set_s5(layer, aisr_mif_setting);
		return;
	}
	if (!aisr_mif_setting->aisr_enable) {
		cur_dev->rdma_func[VPP0].rdma_wr_bits
			(aisr_reshape_reg.aisr_post_ctrl,
			0,
			31, 1);
		cur_dev->scaler_sep_coef_en = 0;
		cur_dev->aisr_enable = 0;
		cur_dev->pps_auto_calc = 0;
		video_info_change_status &= ~VIDEO_AISR_FRAME_EVENT;
		return;
	}
	cur_dev->scaler_sep_coef_en = 1;
	cur_dev->aisr_enable = 1;
	cur_dev->pps_auto_calc = 1;
	aisr_stride = aisr_mif_setting->buf_align_w;
	aisr_align_h = aisr_mif_setting->buf_align_h;
	video_info_change_status |= VIDEO_AISR_FRAME_EVENT;

	for (i = 0; i < 4; i++)
		for (j = 0; j < 4; j++)
			baddr[i][j] = 0;
	if (glayer_info[0].reverse ||
	    glayer_info[0].mirror == H_MIRROR) {
		switch (aisr_mif_setting->in_ratio) {
		case MODE_2X2:
			baddr[0][0] = baddr_base + aisr_stride * aisr_align_h;
			baddr[0][1] = baddr_base;
			baddr[0][2] = 0;
			baddr[0][3] = 0;
			baddr[1][0] = baddr_base + aisr_stride * aisr_align_h * 3;
			baddr[1][1] = baddr_base + aisr_stride * aisr_align_h * 2;
			baddr[1][2] = 0;
			baddr[1][3] = 0;
			baddr[2][0] = 0;
			baddr[2][1] = 0;
			baddr[2][2] = 0;
			baddr[2][3] = 0;
			baddr[3][0] = 0;
			baddr[3][1] = 0;
			baddr[3][2] = 0;
			baddr[3][3] = 0;
			break;
		case MODE_3X3:
			baddr[0][0] = baddr_base + aisr_stride * aisr_align_h * 2;
			baddr[0][1] = baddr_base + aisr_stride * aisr_align_h;
			baddr[0][2] = baddr_base;
			baddr[0][3] = 0;
			baddr[1][0] = baddr_base + aisr_stride * aisr_align_h * 5;
			baddr[1][1] = baddr_base + aisr_stride * aisr_align_h * 4;
			baddr[1][2] = baddr_base + aisr_stride * aisr_align_h * 3;
			baddr[1][3] = 0;
			baddr[2][0] = baddr_base + aisr_stride * aisr_align_h * 8;
			baddr[2][1] = baddr_base + aisr_stride * aisr_align_h * 7;
			baddr[2][2] = baddr_base + aisr_stride * aisr_align_h * 6;
			baddr[2][3] = 0;
			baddr[3][0] = 0;
			baddr[3][1] = 0;
			baddr[3][2] = 0;
			baddr[3][3] = 0;
			break;
		case MODE_4X4:
			baddr[0][0] = baddr_base + aisr_stride * aisr_align_h * 3;
			baddr[0][1] = baddr_base + aisr_stride * aisr_align_h * 2;
			baddr[0][2] = baddr_base + aisr_stride * aisr_align_h;
			baddr[0][3] = baddr_base;
			baddr[1][0] = baddr_base + aisr_stride * aisr_align_h * 7;
			baddr[1][1] = baddr_base + aisr_stride * aisr_align_h * 6;
			baddr[1][2] = baddr_base + aisr_stride * aisr_align_h * 5;
			baddr[1][3] = baddr_base + aisr_stride * aisr_align_h * 4;
			baddr[2][0] = baddr_base + aisr_stride * aisr_align_h * 11;
			baddr[2][1] = baddr_base + aisr_stride * aisr_align_h * 10;
			baddr[2][2] = baddr_base + aisr_stride * aisr_align_h * 9;
			baddr[2][3] = baddr_base + aisr_stride * aisr_align_h * 8;
			baddr[3][0] = baddr_base + aisr_stride * aisr_align_h * 15;
			baddr[3][1] = baddr_base + aisr_stride * aisr_align_h * 14;
			baddr[3][2] = baddr_base + aisr_stride * aisr_align_h * 13;
			baddr[3][3] = baddr_base + aisr_stride * aisr_align_h * 12;
			break;
		default:
			pr_err("invalid mode=%d\n", aisr_mif_setting->in_ratio);
			break;
		}
	} else {
		switch (aisr_mif_setting->in_ratio) {
		case MODE_2X2:
			baddr[0][0] = baddr_base;
			baddr[0][1] = baddr_base + aisr_stride * aisr_align_h;
			baddr[0][2] = 0;
			baddr[0][3] = 0;
			baddr[1][0] = baddr_base + aisr_stride * aisr_align_h * 2;
			baddr[1][1] = baddr_base + aisr_stride * aisr_align_h * 3;
			baddr[1][2] = 0;
			baddr[1][3] = 0;
			baddr[2][0] = 0;
			baddr[2][1] = 0;
			baddr[2][2] = 0;
			baddr[2][3] = 0;
			baddr[3][0] = 0;
			baddr[3][1] = 0;
			baddr[3][2] = 0;
			baddr[3][3] = 0;
			break;
		case MODE_3X3:
			baddr[0][0] = baddr_base;
			baddr[0][1] = baddr_base + aisr_stride * aisr_align_h;
			baddr[0][2] = baddr_base + aisr_stride * aisr_align_h * 2;
			baddr[0][3] = 0;
			baddr[1][0] = baddr_base + aisr_stride * aisr_align_h * 3;
			baddr[1][1] = baddr_base + aisr_stride * aisr_align_h * 4;
			baddr[1][2] = baddr_base + aisr_stride * aisr_align_h * 5;
			baddr[1][3] = 0;
			baddr[2][0] = baddr_base + aisr_stride * aisr_align_h * 6;
			baddr[2][1] = baddr_base + aisr_stride * aisr_align_h * 7;
			baddr[2][2] = baddr_base + aisr_stride * aisr_align_h * 8;
			baddr[2][3] = 0;
			baddr[3][0] = 0;
			baddr[3][1] = 0;
			baddr[3][2] = 0;
			baddr[3][3] = 0;
			break;
		case MODE_4X4:
			baddr[0][0] = baddr_base;
			baddr[0][1] = baddr_base + aisr_stride * aisr_align_h;
			baddr[0][2] = baddr_base + aisr_stride * aisr_align_h * 2;
			baddr[0][3] = baddr_base + aisr_stride * aisr_align_h * 3;
			baddr[1][0] = baddr_base + aisr_stride * aisr_align_h * 4;
			baddr[1][1] = baddr_base + aisr_stride * aisr_align_h * 5;
			baddr[1][2] = baddr_base + aisr_stride * aisr_align_h * 6;
			baddr[1][3] = baddr_base + aisr_stride * aisr_align_h * 7;
			baddr[2][0] = baddr_base + aisr_stride * aisr_align_h * 8;
			baddr[2][1] = baddr_base + aisr_stride * aisr_align_h * 9;
			baddr[2][2] = baddr_base + aisr_stride * aisr_align_h * 10;
			baddr[2][3] = baddr_base + aisr_stride * aisr_align_h * 11;
			baddr[3][0] = baddr_base + aisr_stride * aisr_align_h * 12;
			baddr[3][1] = baddr_base + aisr_stride * aisr_align_h * 13;
			baddr[3][2] = baddr_base + aisr_stride * aisr_align_h * 14;
			baddr[3][3] = baddr_base + aisr_stride * aisr_align_h * 15;
			break;
		default:
			pr_err("invalid mode=%d\n", aisr_mif_setting->in_ratio);
			break;
		}
	}
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr00,
		baddr[0][0] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr01,
		baddr[0][1] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr02,
		baddr[0][2] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr03,
		baddr[0][3] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr10,
		baddr[1][0] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr11,
		baddr[1][1] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr12,
		baddr[1][2] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr13,
		baddr[1][3] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr20,
		baddr[2][0] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr21,
		baddr[2][1] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr22,
		baddr[2][2] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr23,
		baddr[2][3] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr30,
		baddr[3][0] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr31,
		baddr[3][1] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr32,
		baddr[3][2] >> 4);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_baddr33,
		baddr[3][3] >> 4);
}

void aisr_reshape_cfg(struct video_layer_s *layer,
		     struct aisr_setting_s *aisr_mif_setting)
{
	u32 aisr_hsize = 0;
	u32 aisr_vsize = 0;
	u32 vscale_skip_count;
	int reg_hloop_num, reg_vloop_num;
	int r = 0;

	if (!is_layer_aisr_supported(layer) ||
	    !aisr_mif_setting)
		return;
	if (!aisr_mif_setting->aisr_enable)
		return;
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		return aisr_reshape_cfg_s5(layer, aisr_mif_setting);
	vscale_skip_count = aisr_mif_setting->vscale_skip_count;
	aisr_hsize = aisr_mif_setting->x_end - aisr_mif_setting->x_start + 1;
	aisr_vsize = aisr_mif_setting->y_end - aisr_mif_setting->y_start + 1;
	aisr_hsize *= (aisr_mif_setting->in_ratio + 1);
	aisr_vsize *= (aisr_mif_setting->in_ratio + 1 -
		vscale_skip_count);
	reg_hloop_num = aisr_mif_setting->in_ratio;
	reg_vloop_num = aisr_mif_setting->in_ratio -
		vscale_skip_count;
	if (reg_vloop_num < 0)
		reg_vloop_num = 0;
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_reshape_ctrl0,
		aisr_mif_setting->swap_64bit, 7, 1);
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_reshape_ctrl0,
		aisr_mif_setting->little_endian, 6, 1);
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_reshape_ctrl0,
		1, 0, 3);
	if (aisr_mif_setting->di_hf_y_reverse) {
		if (glayer_info[0].reverse)
			r |= (1 << 0) | (0 << 1);
		else if (glayer_info[0].mirror == H_MIRROR)
			r |= (1 << 0) | (0 << 1);
		else if (glayer_info[0].mirror == V_MIRROR)
			pr_info("not supported v mirror, please used di hf y reverse\n");
	} else {
		if (glayer_info[0].reverse)
			r |= (1 << 0) | (1 << 1);
		else if (glayer_info[0].mirror == H_MIRROR)
			r |= (1 << 0) | (0 << 1);
		else if (glayer_info[0].mirror == V_MIRROR)
			r |= (0 << 0) | (1 << 1);
	}
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_reshape_ctrl0,
		r, 4, 2);
	/* stride set */
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_reshape_ctrl1,
		((aisr_mif_setting->src_align_w * 8 + 511) >> 9) << 2,
		0, 13);
	/* h v skip set */
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_reshape_ctrl1,
		reg_hloop_num << 4 |
		reg_vloop_num,
		20, 7);
	/* scope x, y set */
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_scope_x,
		(aisr_mif_setting->x_end << 16) |
		aisr_mif_setting->x_start);
	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_reshape_scope_y,
		(aisr_mif_setting->y_end << 16) |
		aisr_mif_setting->y_start);

	cur_dev->rdma_func[VPP0].rdma_wr
		(aisr_reshape_reg.aisr_post_size,
		(aisr_vsize << 16) |
		aisr_hsize);
	cur_dev->rdma_func[VPP0].rdma_wr_bits
		(aisr_reshape_reg.aisr_post_ctrl,
		aisr_mif_setting->aisr_enable,
		31, 1);
}

s32 config_aisr_position(struct video_layer_s *layer,
			     struct aisr_setting_s *aisr_mif_setting)
{
	int padding_y;

	if (!is_layer_aisr_supported(layer) ||
	    !aisr_mif_setting ||
	    !aisr_mif_setting->aisr_enable)
		return -1;

	if (!cur_dev->aisr_frame_parms.aisr_enable) {
		aisr_mif_setting->aisr_enable = 0;
		if (debug_common_flag & DEBUG_FLAG_COMMON_AISR)
			pr_info("%s(%d):aisr_enable(%d, %d, %d)\n",
				__func__, __LINE__,
				aisr_mif_setting->aisr_enable,
				cur_dev->aisr_enable,
				cur_dev->aisr_frame_parms.aisr_enable);
	}
	aisr_mif_setting->vscale_skip_count =
		cur_dev->aisr_frame_parms.vscale_skip_count;
	if (aisr_mif_setting->di_hf_y_reverse) {
		aisr_mif_setting->x_start = layer->start_x_lines;
		aisr_mif_setting->x_end = layer->end_x_lines;
		if (glayer_info[0].reverse ||
		    glayer_info[0].mirror == V_MIRROR) {
			u32 height, y_start, y_end;

			height = aisr_mif_setting->src_h -
				cur_dev->aisr_frame_parms.crop_top -
				cur_dev->aisr_frame_parms.crop_bottom;
			y_start = aisr_mif_setting->y_start +
				cur_dev->aisr_frame_parms.crop_bottom;
			y_end = y_start + height;

			aisr_mif_setting->y_start = y_start;
			aisr_mif_setting->y_end = y_end;
		} else {
			aisr_mif_setting->y_start = layer->start_y_lines;
			aisr_mif_setting->y_end = layer->end_y_lines;
		}
	} else {
		aisr_mif_setting->x_start = layer->start_x_lines;
		aisr_mif_setting->x_end = layer->end_x_lines;
		aisr_mif_setting->y_start = layer->start_y_lines;
		aisr_mif_setting->y_end = layer->end_y_lines;
	}
	padding_y = aisr_mif_setting->src_align_h - aisr_mif_setting->src_h;
	if (glayer_info[0].reverse ||
	    glayer_info[0].mirror == V_MIRROR) {
		aisr_mif_setting->y_start += padding_y;
		aisr_mif_setting->y_end += padding_y;
	}
	return 0;
}

s32 config_aisr_pps(struct video_layer_s *layer,
			 struct scaler_setting_s *aisr_setting)
{
	u32 src_w, src_h;
	u32 dst_w, dst_h;
	struct vpp_frame_par_s *aisr_frame_par = NULL;
	if (!is_layer_aisr_supported(layer) ||
	    !aisr_setting)
		return -1;
	if (!layer->aisr_mif_setting.aisr_enable)
		return -1;
	aisr_setting->frame_par = &cur_dev->aisr_frame_parms;
	aisr_frame_par = aisr_setting->frame_par;
	aisr_setting->support = true;
	aisr_setting->last_line_fix = true;
	src_w = aisr_frame_par->reshape_output_w;
	src_h = aisr_frame_par->reshape_output_h;
	dst_w = aisr_frame_par->nnhf_input_w;
	dst_h = aisr_frame_par->nnhf_input_h;
	if (src_w == dst_w && src_h == dst_h) {
		aisr_setting->sc_top_enable = false;
		aisr_setting->sc_h_enable = false;
		aisr_setting->sc_v_enable = false;
	} else {
		aisr_setting->sc_top_enable = true;
		aisr_setting->sc_h_enable = true;
		aisr_setting->sc_v_enable = true;
	}
	return 0;
}

void aisr_scaler_setting(struct video_layer_s *layer,
			     struct scaler_setting_s *setting)
{
	u32 i;
	u32 r1, r2, r3;
	struct vpp_frame_par_s *frame_par;
	struct vppfilter_mode_s *vpp_filter;
	u32 hsc_init_rev_num0 = 4;
	struct hw_pps_reg_s *aisr_pps_reg;
	u32 bit9_mode = 0, s11_mode = 0;
	u8 vpp_index, layer_id;
	u32 aisr_enable = layer->aisr_mif_setting.aisr_enable;

	if (cur_dev->display_module == S5_DISPLAY_MODULE) {
		aisr_scaler_setting_s5(layer, setting);
		return;
	}

	if (!is_layer_aisr_supported(layer) ||
	    !setting || !setting->frame_par)
		return;
	if (!aisr_enable) {
		aisr_sr1_nn_enable(0);
		video_info_change_status &= ~VIDEO_AISR_FRAME_EVENT;
		return;
	}
	video_info_change_status |= VIDEO_AISR_FRAME_EVENT;
	layer_id = layer->layer_id;
	frame_par = setting->frame_par;
	vpp_filter = &frame_par->vpp_filter;
	aisr_pps_reg = &cur_dev->aisr_pps_reg;
	vpp_index = layer->vpp_index;

	if (setting->sc_top_enable) {
		u32 sc_misc_val;

		sc_misc_val = VPP_SC_TOP_EN | VPP_SC_V1OUT_EN;
		if (setting->sc_h_enable) {
			if (has_pre_hscaler_ntap(layer_id)) {
				if (pre_scaler[layer_id].pre_hscaler_ntap_enable) {
					sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT)
					| VPP_SC_HORZ_EN);
				} else {
					sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT_OLD)
					| VPP_SC_HORZ_EN);
				}
			} else {
				sc_misc_val |=
					(((vpp_filter->vpp_pre_hsc_en & 1)
					<< VPP_SC_PREHORZ_EN_BIT)
					| VPP_SC_HORZ_EN);
			}
			if (hscaler_8tap_enable[layer_id])
				sc_misc_val |=
					((vpp_filter->vpp_horz_coeff[0] & 0xf)
					<< VPP_SC_HBANK_LENGTH_BIT);
			else
				sc_misc_val |=
					((vpp_filter->vpp_horz_coeff[0] & 7)
					<< VPP_SC_HBANK_LENGTH_BIT);
		}

		if (setting->sc_v_enable) {
			sc_misc_val |= (((vpp_filter->vpp_pre_vsc_en & 1)
				<< VPP_SC_PREVERT_EN_BIT)
				| VPP_SC_VERT_EN);
			sc_misc_val |= ((vpp_filter->vpp_pre_vsc_en & 1)
				<< VPP_LINE_BUFFER_EN_BIT);
			sc_misc_val |= ((vpp_filter->vpp_vert_coeff[0] & 7)
				<< VPP_SC_VBANK_LENGTH_BIT);
		}

		if (setting->last_line_fix)
			sc_misc_val |= VPP_PPS_LAST_LINE_FIX;

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_sc_misc,
			sc_misc_val);
	} else {
		setting->sc_v_enable = false;
		setting->sc_h_enable = false;
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(aisr_pps_reg->vd_sc_misc,
			0, VPP_SC_TOP_EN_BIT,
			VPP_SC_TOP_EN_WID);
	}

	/* horizontal filter settings */
	if (setting->sc_h_enable) {
		bit9_mode = vpp_filter->vpp_horz_coeff[1] & 0x8000;
		s11_mode = vpp_filter->vpp_horz_coeff[1] & 0x4000;
		if (s11_mode && cur_dev->display_module == T7_DISPLAY_MODULE)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(aisr_pps_reg->vd_pre_scale_ctrl,
					       0x199, 12, 9);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(aisr_pps_reg->vd_pre_scale_ctrl,
					       0x77, 12, 9);
		if (hscaler_8tap_enable[layer_id]) {
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ | VPP_COEF_9BIT);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ |
					VPP_COEF_VERT_CHROMA |
					VPP_COEF_9BIT);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM * 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM * 3]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ |
					VPP_COEF_VERT_CHROMA);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
			}
		} else {
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ | VPP_COEF_9BIT);
				for (i = 0; i < (vpp_filter->vpp_horz_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_HORZ);
				for (i = 0; i < (vpp_filter->vpp_horz_coeff[1]
					& 0xff); i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_horz_coeff[i + 2]);
				}
			}
		}
		r1 = frame_par->VPP_hsc_linear_startp
			- frame_par->VPP_hsc_startp;
		r2 = frame_par->VPP_hsc_linear_endp
			- frame_par->VPP_hsc_startp;
		r3 = frame_par->VPP_hsc_endp
			- frame_par->VPP_hsc_startp;

		if (has_pre_hscaler_ntap(layer_id)) {
			int ds_ratio = 1;
			int flt_num = 4;
			int pre_hscaler_table[4] = {
				0x0, 0x0, 0xf8, 0x48};

			get_pre_hscaler_para(layer_id, &ds_ratio, &flt_num);
			if (hscaler_8tap_enable[layer_id])
				hsc_init_rev_num0 = 8;
			else
				hsc_init_rev_num0 = 4;
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_hsc_phase_ctrl1,
				frame_par->VPP_hf_ini_phase_,
				VPP_HSC_TOP_INI_PHASE_BIT,
				VPP_HSC_TOP_INI_PHASE_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_hsc_phase_ctrl,
				hsc_init_rev_num0,
				VPP_HSC_INIRCV_NUM_BIT,
				VPP_HSC_INIRCV_NUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_hsc_phase_ctrl,
				frame_par->hsc_rpt_p0_num0,
				VPP_HSC_INIRPT_NUM_BIT_8TAP,
				VPP_HSC_INIRPT_NUM_WID_8TAP);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_hsc_phase_ctrl1,
				hsc_init_rev_num0,
				VPP_HSC_INIRCV_NUM_BIT,
				VPP_HSC_INIRCV_NUM_WID);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_hsc_phase_ctrl1,
				frame_par->hsc_rpt_p0_num0,
				VPP_HSC_INIRPT_NUM_BIT_8TAP,
				VPP_HSC_INIRPT_NUM_WID_8TAP);
			if (has_pre_hscaler_8tap(layer_id)) {
				/* 8 tap */
				get_pre_hscaler_coef(layer_id, pre_hscaler_table);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[0],
					VPP_PREHSC_8TAP_COEF0_BIT,
					VPP_PREHSC_8TAP_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[1],
					VPP_PREHSC_8TAP_COEF1_BIT,
					VPP_PREHSC_8TAP_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef1,
					pre_hscaler_table[2],
					VPP_PREHSC_8TAP_COEF2_BIT,
					VPP_PREHSC_8TAP_COEF2_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef1,
					pre_hscaler_table[3],
					VPP_PREHSC_8TAP_COEF3_BIT,
					VPP_PREHSC_8TAP_COEF3_WID);
			} else {
				/* 2,4 tap */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[0],
					VPP_PREHSC_COEF0_BIT,
					VPP_PREHSC_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[1],
					VPP_PREHSC_COEF1_BIT,
					VPP_PREHSC_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[2],
					VPP_PREHSC_COEF2_BIT,
					VPP_PREHSC_COEF2_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prehsc_coef,
					pre_hscaler_table[3],
					VPP_PREHSC_COEF3_BIT,
					VPP_PREHSC_COEF3_WID);
			}
			if (has_pre_vscaler_ntap(layer_id)) {
				/* T5, T7 */
				if (has_pre_hscaler_8tap(layer_id)) {
					/* T7 */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(aisr_pps_reg->vd_pre_scale_ctrl,
						flt_num,
						VPP_PREHSC_FLT_NUM_BIT_T7,
						VPP_PREHSC_FLT_NUM_WID_T7);
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(aisr_pps_reg->vd_pre_scale_ctrl,
						ds_ratio,
						VPP_PREHSC_DS_RATIO_BIT_T7,
						VPP_PREHSC_DS_RATIO_WID_T7);
				} else {
					/* T5 */
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(aisr_pps_reg->vd_pre_scale_ctrl,
						flt_num,
						VPP_PREHSC_FLT_NUM_BIT_T5,
						VPP_PREHSC_FLT_NUM_WID_T5);
					cur_dev->rdma_func[vpp_index].rdma_wr_bits
						(aisr_pps_reg->vd_pre_scale_ctrl,
						ds_ratio,
						VPP_PREHSC_DS_RATIO_BIT_T5,
						VPP_PREHSC_DS_RATIO_WID_T5);
				}
			} else {
				/* SC2 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREHSC_FLT_NUM_BIT,
					VPP_PREHSC_FLT_NUM_WID);
			}
		}
		if (has_pre_vscaler_ntap(layer_id)) {
			int ds_ratio = 1;
			int flt_num = 4;

			if (has_pre_hscaler_8tap(layer_id)) {
				int pre_vscaler_table[2] = {0xc0, 0x40};

				if (!pre_scaler[layer_id].pre_vscaler_ntap_enable) {
					pre_vscaler_table[0] = 0x100;
					pre_vscaler_table[1] = 0x0;
					flt_num = 2;
				}
				/* T7 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[0],
					VPP_PREVSC_COEF0_BIT_T7,
					VPP_PREVSC_COEF0_WID_T7);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[1],
					VPP_PREVSC_COEF1_BIT_T7,
					VPP_PREVSC_COEF1_WID_T7);

				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREVSC_FLT_NUM_BIT_T7,
					VPP_PREVSC_FLT_NUM_WID_T7);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_pre_scale_ctrl,
					ds_ratio,
					VPP_PREVSC_DS_RATIO_BIT_T7,
					VPP_PREVSC_DS_RATIO_WID_T7);

			} else {
				int pre_vscaler_table[2] = {0xf8, 0x48};

				if (!pre_scaler[layer_id].pre_vscaler_ntap_enable) {
					pre_vscaler_table[0] = 0;
					pre_vscaler_table[1] = 0x40;
					flt_num = 2;
				}
				/* T5 */
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[0],
					VPP_PREVSC_COEF0_BIT,
					VPP_PREVSC_COEF0_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_prevsc_coef,
					pre_vscaler_table[1],
					VPP_PREVSC_COEF1_BIT,
					VPP_PREVSC_COEF1_WID);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_pre_scale_ctrl,
					flt_num,
					VPP_PREVSC_FLT_NUM_BIT_T5,
					VPP_PREVSC_FLT_NUM_WID_T5);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(aisr_pps_reg->vd_pre_scale_ctrl,
					ds_ratio,
					VPP_PREVSC_DS_RATIO_BIT_T5,
					VPP_PREVSC_DS_RATIO_WID_T5);
			}
		}
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(aisr_pps_reg->vd_hsc_phase_ctrl,
			frame_par->VPP_hf_ini_phase_,
			VPP_HSC_TOP_INI_PHASE_BIT,
			VPP_HSC_TOP_INI_PHASE_WID);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_hsc_region12_startp,
			(0 << VPP_REGION1_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION2_BIT));
		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_hsc_region34_startp,
			((r2 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r3 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));
		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_hsc_region4_endp, r3);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_hsc_start_phase_step,
			vpp_filter->vpp_hf_start_phase_step);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_hsc_region1_phase_slope,
			vpp_filter->vpp_hf_start_phase_slope);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_hsc_region3_phase_slope,
			vpp_filter->vpp_hf_end_phase_slope);
	}

	/* vertical filter settings */
	if (setting->sc_v_enable) {
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(aisr_pps_reg->vd_vsc_phase_ctrl,
			4,
			VPP_PHASECTL_INIRCVNUMT_BIT,
			VPP_PHASECTL_INIRCVNUM_WID);
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(aisr_pps_reg->vd_vsc_phase_ctrl,
			frame_par->vsc_top_rpt_l0_num,
			VPP_PHASECTL_INIRPTNUMT_BIT,
			VPP_PHASECTL_INIRPTNUM_WID);
		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_vsc_init_phase,
			frame_par->VPP_vf_init_phase |
			(frame_par->VPP_vf_init_phase << 16));
		cur_dev->rdma_func[vpp_index].rdma_wr_bits
			(aisr_pps_reg->vd_vsc_phase_ctrl,
			(vpp_filter->vpp_vert_coeff[0] == 2) ? 1 : 0,
			VPP_PHASECTL_DOUBLELINE_BIT,
			VPP_PHASECTL_DOUBLELINE_WID);
		bit9_mode = vpp_filter->vpp_vert_coeff[1] & 0x8000;
		s11_mode = vpp_filter->vpp_vert_coeff[1] & 0x4000;
		if (s11_mode && cur_dev->display_module == T7_DISPLAY_MODULE)
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(aisr_pps_reg->vd_pre_scale_ctrl,
					       0x199, 12, 9);
		else
			cur_dev->rdma_func[vpp_index].rdma_wr_bits(aisr_pps_reg->vd_pre_scale_ctrl,
					       0x77, 12, 9);
		if (bit9_mode || s11_mode) {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(aisr_pps_reg->vd_scale_coef_idx,
				VPP_COEF_VERT |
				VPP_COEF_9BIT);
			for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
				& 0xff); i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_vert_coeff[i + 2]);
			}
			for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_vert_coeff[i + 2 +
					VPP_FILER_COEFS_NUM]);
			}
		} else {
			cur_dev->rdma_func[vpp_index].rdma_wr
				(aisr_pps_reg->vd_scale_coef_idx,
				VPP_COEF_VERT);
			for (i = 0; i < (vpp_filter->vpp_vert_coeff[1]
				& 0xff); i++) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef,
					vpp_filter->vpp_vert_coeff[i + 2]);
			}
		}

		/* vertical chroma filter settings */
		if (vpp_filter->vpp_vert_chroma_filter_en) {
			const u32 *pcoeff = vpp_filter->vpp_vert_chroma_coeff;

			bit9_mode = pcoeff[1] & 0x8000;
			s11_mode = pcoeff[1] & 0x4000;
			if (s11_mode && cur_dev->display_module == T7_DISPLAY_MODULE)
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_pre_scale_ctrl,
				0x199, 12, 9);
			else
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(aisr_pps_reg->vd_pre_scale_ctrl,
				0x77, 12, 9);
			if (bit9_mode || s11_mode) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_VERT_CHROMA | VPP_COEF_SEP_EN);
				for (i = 0; i < pcoeff[1]; i++)
					cur_dev->rdma_func[vpp_index].rdma_wr
						(aisr_pps_reg->vd_scale_coef,
						pcoeff[i + 2]);
				for (i = 0; i < VPP_FILER_COEFS_NUM; i++) {
					cur_dev->rdma_func[vpp_index].rdma_wr
						(aisr_pps_reg->vd_scale_coef,
						pcoeff[i + 2 +
						VPP_FILER_COEFS_NUM]);
				}
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(aisr_pps_reg->vd_scale_coef_idx,
					VPP_COEF_VERT_CHROMA | VPP_COEF_SEP_EN);
				for (i = 0; i < pcoeff[1]; i++)
					cur_dev->rdma_func[vpp_index].rdma_wr
						(aisr_pps_reg->vd_scale_coef,
						pcoeff[i + 2]);
			}
		}

		r1 = frame_par->VPP_vsc_endp
			- frame_par->VPP_vsc_startp;
		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_vsc_region12_startp, 0);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_vsc_region34_startp,
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION3_BIT) |
			((r1 & VPP_REGION_MASK)
			<< VPP_REGION4_BIT));

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_vsc_region4_endp, r1);

		cur_dev->rdma_func[vpp_index].rdma_wr
			(aisr_pps_reg->vd_vsc_start_phase_step,
			vpp_filter->vpp_vsc_start_phase_step);
	}
	if (aisr_en)
		aisr_sr1_nn_enable(1);
	else
		aisr_sr1_nn_enable(0);
}

void aisr_demo_axis_set(struct video_layer_s *layer)
{
	u8 vpp_index = VPP0;
	static bool en_flag;
	static u32 original_reg_value1;
	static u32 original_reg_value2;
	static u32 original_reg_value3;
	static u32 last_aisr_demo_xstart;
	static u32 new_aisr_demo_xstart;
	static u32 last_aisr_demo_xend;
	static u32 new_aisr_demo_xend;
	static u32 last_aisr_demo_ystart;
	static u32 new_aisr_demo_ystart;
	static u32 last_aisr_demo_yend;
	static u32 new_aisr_demo_yend;
	struct disp_info_s *layer_info = &glayer_info[0];
	const struct vinfo_s *vinfo = get_current_vinfo();
	struct hw_aisr_demo_reg_s demo_mode_reg = cur_dev->aisr_demo_mode_reg;

	if (cur_dev->aisr_demo_en) {
		if (!cur_dev->aisr_support &&
			!cur_dev->inline_aisr_support)
			return;
		/*for black margin on left and right, cause aisr axis can not match setting*/
		new_aisr_demo_xstart = cur_dev->aisr_demo_xstart;
		new_aisr_demo_xend = cur_dev->aisr_demo_xend;
		new_aisr_demo_ystart = cur_dev->aisr_demo_ystart;
		new_aisr_demo_yend = cur_dev->aisr_demo_yend;
		if (layer_info->layer_left || layer_info->layer_top ||
			layer_info->layer_width < vinfo->width ||
			layer_info->layer_height < vinfo->height ||
			last_aisr_demo_xstart != new_aisr_demo_xstart ||
			last_aisr_demo_xend != new_aisr_demo_xend ||
			last_aisr_demo_ystart != new_aisr_demo_ystart ||
			last_aisr_demo_yend != new_aisr_demo_yend) {
			/*demo window in black margin or not*/
			if (new_aisr_demo_xend < layer_info->layer_left ||
				new_aisr_demo_xstart > layer_info->layer_width ||
				new_aisr_demo_yend < layer_info->layer_top ||
				new_aisr_demo_ystart > layer_info->layer_height) {
				new_aisr_demo_xstart = 0;
				new_aisr_demo_xend = 0;
				new_aisr_demo_ystart = 0;
				new_aisr_demo_yend = 0;
			} else {
				if (new_aisr_demo_xstart < layer_info->layer_left)
					new_aisr_demo_xstart = 0;
				else
					new_aisr_demo_xstart -= layer_info->layer_left;
				if (new_aisr_demo_xend >
					(layer_info->layer_width + layer_info->layer_left))
					new_aisr_demo_xend = layer_info->layer_width;
				else
					new_aisr_demo_xend -= layer_info->layer_left;
				if (new_aisr_demo_ystart < layer_info->layer_top)
					new_aisr_demo_ystart = 0;
				else
					new_aisr_demo_ystart -= layer_info->layer_top;
				if (new_aisr_demo_yend >
					(layer_info->layer_height + layer_info->layer_top))
					new_aisr_demo_yend = layer_info->layer_height;
				else
					new_aisr_demo_yend -= layer_info->layer_top;
			}
			last_aisr_demo_xstart = new_aisr_demo_xstart;
			last_aisr_demo_xend = new_aisr_demo_xend;
			last_aisr_demo_ystart = new_aisr_demo_ystart;
			last_aisr_demo_yend = new_aisr_demo_yend;
		}
		if (cur_dev->display_module == S5_DISPLAY_MODULE)
			return aisr_demo_axis_set_s5(layer);
		if (layer->pi_enable) {
			new_aisr_demo_xstart /= 2;
			new_aisr_demo_xend /= 2;
			new_aisr_demo_ystart /= 2;
			new_aisr_demo_yend /= 2;
		}
		if (!en_flag) {
			if (!cur_dev->inline_aisr_support) {
				original_reg_value1 = READ_VCBUS_REG(DEMO_MODE_WINDO_CTRL0);
				original_reg_value2 = READ_VCBUS_REG(DEMO_MODE_WINDO_CTRL1);
			} else {
				original_reg_value1 = READ_VCBUS_REG
							(demo_mode_reg.safa_pps_debug_demo_en);
				original_reg_value2 = READ_VCBUS_REG
							(demo_mode_reg.vpp_pi_debug_demo_wnd_en);
				original_reg_value3 = READ_VCBUS_REG
							(demo_mode_reg.vpp_sr_debug_demo_wnd_en);
			}
			en_flag = true;
		}
		if (!cur_dev->inline_aisr_support) {
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(DEMO_MODE_WINDO_CTRL0,
				cur_dev->aisr_demo_en, 29, 1);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(DEMO_MODE_WINDO_CTRL0,
				1, 12, 4);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(DEMO_MODE_WINDO_CTRL0,
				new_aisr_demo_xstart, 16, 12);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(DEMO_MODE_WINDO_CTRL0,
				new_aisr_demo_xend, 0, 12);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(DEMO_MODE_WINDO_CTRL1,
				new_aisr_demo_ystart, 16, 12);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(DEMO_MODE_WINDO_CTRL1,
				new_aisr_demo_yend, 0, 12);
		} else {
			/*
			 *safa setting
			 *SAFA_PPS_DEBUG_DEMO_EN bit0
			 *0: pi will valid out of setting window
			 *1: pi will valid in seting window
			 */

			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(demo_mode_reg.safa_pps_debug_demo_en,
				aisr_demo_types[SAFA] ? 1 : 0, 8, 1);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(demo_mode_reg.safa_pps_debug_demo_en,
				aisr_demo_win, 0, 1);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(demo_mode_reg.safa_pps_debug_demo_wnd_coef_1,
				(new_aisr_demo_yend << 16) |
				(new_aisr_demo_xend));
			cur_dev->rdma_func[vpp_index].rdma_wr
				(demo_mode_reg.safa_pps_debug_demo_wnd_coef_0,
				(new_aisr_demo_ystart << 16) |
				(new_aisr_demo_xstart));
			/*
			 *pi setting
			 */
			if (video_is_meson_t6w_cpu() ||
				video_is_meson_t6x_cpu() ||
				video_is_meson_a9_cpu()) {
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(demo_mode_reg.vpp_pi_debug_demo_wnd_en,
					aisr_demo_types[PI] ? 1 : 0, 8, 1);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(demo_mode_reg.vpp_pi_debug_demo_wnd_en,
					aisr_demo_win, 4, 1);
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(demo_mode_reg.vpp_pi_debug_demo_wnd_en,
					aisr_demo_types[PI] ? 1 : 0, 4, 1);
				cur_dev->rdma_func[vpp_index].rdma_wr_bits
					(demo_mode_reg.vpp_pi_debug_demo_wnd_en,
					aisr_demo_win, 0, 1);
			}
			cur_dev->rdma_func[vpp_index].rdma_wr
				(demo_mode_reg.vpp_pi_debug_demo_wnd_coef_1,
				(new_aisr_demo_yend << 16) |
				(new_aisr_demo_xend));
			cur_dev->rdma_func[vpp_index].rdma_wr
				(demo_mode_reg.vpp_pi_debug_demo_wnd_coef_0,
				(new_aisr_demo_ystart << 16) |
				(new_aisr_demo_xstart));
			/*
			 *sharpness setting
			 */
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(demo_mode_reg.vpp_sr_debug_demo_wnd_en,
				aisr_demo_types[SHARPNESS] ? 1 : 0, 4, 1);
			cur_dev->rdma_func[vpp_index].rdma_wr_bits
				(demo_mode_reg.vpp_sr_debug_demo_wnd_en,
				aisr_demo_win, 0, 1);
			cur_dev->rdma_func[vpp_index].rdma_wr
				(demo_mode_reg.vpp_sr_debug_demo_wnd_coef_1,
				(new_aisr_demo_yend << 16) |
				(new_aisr_demo_xend));
			cur_dev->rdma_func[vpp_index].rdma_wr
				(demo_mode_reg.vpp_sr_debug_demo_wnd_coef_0,
				(new_aisr_demo_ystart << 16) |
				(new_aisr_demo_xstart));
		}
	} else {
		if (!cur_dev->aisr_support &&
			!cur_dev->inline_aisr_support)
			return;
		if (cur_dev->display_module == S5_DISPLAY_MODULE)
			return aisr_demo_axis_set_s5(layer);
		if (en_flag) {
			if (!cur_dev->inline_aisr_support) {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(DEMO_MODE_WINDO_CTRL0, original_reg_value1);
				cur_dev->rdma_func[vpp_index].rdma_wr
					(DEMO_MODE_WINDO_CTRL1, original_reg_value2);
			} else {
				cur_dev->rdma_func[vpp_index].rdma_wr
					(demo_mode_reg.safa_pps_debug_demo_en,
					original_reg_value1);
				cur_dev->rdma_func[vpp_index].rdma_wr
					(demo_mode_reg.vpp_pi_debug_demo_wnd_en,
					original_reg_value2);
				cur_dev->rdma_func[vpp_index].rdma_wr
					(demo_mode_reg.vpp_sr_debug_demo_wnd_en,
					original_reg_value3);
			}
			en_flag = false;
		}
	}

}

void set_probe_ctrl_a4(u8 probe_id)
{
	u32 hsize = 0, vsize = 0;
	u32 val = 0;

	if (cur_dev->display_module == C3_DISPLAY_MODULE &&
		cpu_after_eq(MESON_CPU_MAJOR_ID_A4)) {
		WRITE_VCBUS_REG(VPU_VOUT_PROB_CTRL, 0x10 | probe_id);
		switch (probe_id) {
		case 0:
			/* vd1 */
			val = READ_VCBUS_REG(A4_VOUT_VD1_LUMA_X0);
			hsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
			val = READ_VCBUS_REG(A4_VOUT_VD1_LUMA_Y0);
			vsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
			val = hsize << 16 | vsize;
			break;
		case 1:
			/* vd1sc */
			val = READ_VCBUS_REG(A4_VPU_VOUT_BLD_SRC0_HPOS);
			hsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
			val = READ_VCBUS_REG(A4_VPU_VOUT_BLD_SRC0_VPOS);
			vsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
			val = hsize << 16 | vsize;
			break;
		case 2:
			/* osd1 */
			val = READ_VCBUS_REG(A4_VOUT_OSD1_BLK0_CFG_W1);
			hsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
			val = READ_VCBUS_REG(A4_VOUT_OSD1_BLK0_CFG_W2);
			vsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
			val = hsize << 16 | vsize;
			break;
		case 3:
			/* osd1sc */
			if (READ_VCBUS_REG(VPP_OSD_SC_CTRL0) & 0xc) {
				/* osd1 scaler enable */
				val = READ_VCBUS_REG(A4_VOUT_OSD1_SCO_H_START_END);
				hsize = (val & 0x3ff) - ((val >> 16) & 0x3ff) + 1;
				val = READ_VCBUS_REG(A4_VOUT_OSD1_SCO_V_START_END);
				vsize = (val & 0x3ff) - ((val >> 16) & 0x3ff) + 1;
				val = hsize << 16 | vsize;
			} else {
				val = READ_VCBUS_REG(A4_VOUT_OSD1_BLK0_CFG_W3);
				hsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
				val = READ_VCBUS_REG(A4_VOUT_OSD1_BLK0_CFG_W4);
				vsize = ((val >> 16) & 0x3ff) - (val & 0x3ff) + 1;
				val = hsize << 16 | vsize;
			}
			break;
		case 4:
		case 5:
			/* blend out, gainoff */
			val = READ_VCBUS_REG(A4_VPU_VOUT_BLEND_SIZE);
			break;
		default:
			break;
		}
		WRITE_VCBUS_REG(VPU_VOUT_PROB_SIZE, val);
	}
}

u32 get_probe_pos_a4(u8 probe_id)
{
	u32 val = 0;

	if (cur_dev->display_module == C3_DISPLAY_MODULE &&
		cpu_after_eq(MESON_CPU_MAJOR_ID_A4))
		val = READ_VCBUS_REG(VPU_VOUT_PROB_POS);
	return val;
}

void set_probe_pos_a4(u32 val_x, u32 val_y)
{
	if (cur_dev->display_module == C3_DISPLAY_MODULE &&
		cpu_after_eq(MESON_CPU_MAJOR_ID_A4))
		WRITE_VCBUS_REG(VPU_VOUT_PROB_POS,
			(val_x << 16) | val_y);
}

u32 get_probe_data_a4(void)
{
	u32 val = 0;

	if (cur_dev->display_module == C3_DISPLAY_MODULE &&
		cpu_after_eq(MESON_CPU_MAJOR_ID_A4))
		val = READ_VCBUS_REG(VPU_VOUT_RO_PROB);
	return val;
}

void update_primary_fmt_event(void)
{
	vpu_delay_work_flag |= VPU_PRIMARY_FMT_CHANGED;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void init_vd_proc_amdv_info(void)
{
	memset(&vd_proc_amdv, 0, sizeof(struct vd_proc_info_t));
	vd_proc_amdv.slice_num = 1;
}

static void init_vd_proc_amvecm_info(void)
{
	memset(&vd_proc_amvecm, 0, sizeof(struct vd_proc_amvecm_info_t));
	vd_proc_amvecm.slice_num = 1;
}

void update_vd_amdv_info(struct video_layer_s *layer)
{
	struct vpp_frame_par_s *cur_frame_par;
	s32 src_w = 0, src_h = 0, dst_w = 0, dst_h = 0;

	cur_frame_par = layer->cur_frame_par;
	if (!cur_frame_par)
		return;

	vd_proc_amdv.mosaic_mode = g_mosaic_mode;
	if (cur_dev->display_module != S5_DISPLAY_MODULE) {
		src_w = cur_frame_par->video_input_w << cur_frame_par->supsc0_hori_ratio;
		src_h = cur_frame_par->video_input_h << cur_frame_par->supsc0_vert_ratio;
		dst_w = cur_frame_par->VPP_hsc_endp - cur_frame_par->VPP_hsc_startp + 1;
		dst_h = cur_frame_par->VPP_vsc_endp - cur_frame_par->VPP_vsc_startp + 1;
	}
	if (layer->layer_id == 0) {
		vd_proc_amdv.vd1_in_hsize = src_w;
		vd_proc_amdv.vd1_in_vsize = src_h;
		vd_proc_amdv.vd1_crop_left = cur_frame_par->crop_left;
		vd_proc_amdv.vd1_crop_right = cur_frame_par->crop_right;
		vd_proc_amdv.vd1_crop_top = cur_frame_par->crop_top;
		vd_proc_amdv.vd1_crop_bottom = cur_frame_par->crop_bottom;
		vd_proc_amdv.vd1_no_compress = cur_frame_par->nocomp;
	}
	if (layer->layer_id == 1) {
		vd_proc_amdv.vd2_in_hsize = src_w;
		vd_proc_amdv.vd2_in_vsize = src_h;
		vd_proc_amdv.vd2_crop_left = cur_frame_par->crop_left;
		vd_proc_amdv.vd2_crop_right = cur_frame_par->crop_right;
		vd_proc_amdv.vd2_crop_top = cur_frame_par->crop_top;
		vd_proc_amdv.vd2_crop_bottom = cur_frame_par->crop_bottom;
		vd_proc_amdv.vd2_no_compress = cur_frame_par->nocomp;
	}
}

void update_vd_amvecm_info(struct video_layer_s *layer)
{
	struct vpp_frame_par_s *cur_frame_par;
	s32 src_w = 0, src_h = 0, dst_w = 0, dst_h = 0;

	cur_frame_par = layer->cur_frame_par;
	if (!cur_frame_par)
		return;

	if (cur_dev->display_module != S5_DISPLAY_MODULE) {
		vd_proc_amvecm.slice_num = 1;
		src_w = cur_frame_par->video_input_w << cur_frame_par->supsc0_hori_ratio;
		src_h = cur_frame_par->video_input_h << cur_frame_par->supsc0_vert_ratio;
		dst_w = cur_frame_par->VPP_hsc_endp - cur_frame_par->VPP_hsc_startp + 1;
		dst_h = cur_frame_par->VPP_vsc_endp - cur_frame_par->VPP_vsc_startp + 1;
	}
	if (layer->layer_id == 0) {
		u8 nr_pps_h_scaler_rate = vd_layer[0].nr_pps_h_scaler_rate;
		u8 nr_pps_v_scaler_rate = vd_layer[0].nr_pps_v_scaler_rate;

		if (nr_pps_h_scaler_rate)
			src_w = src_w / (nr_pps_h_scaler_rate + 1);
		if (nr_pps_v_scaler_rate)
			src_h = src_h / (nr_pps_v_scaler_rate + 1);
		vd_proc_amvecm.vd1_in_hsize = src_w;
		vd_proc_amvecm.vd1_in_vsize = src_h;
		vd_proc_amvecm.vd1_dout_hsize = dst_w;
		vd_proc_amvecm.vd1_dout_vsize = dst_h;
	}
	if (layer->layer_id == 1) {
		vd_proc_amvecm.vd2_in_hsize = src_w;
		vd_proc_amvecm.vd2_in_vsize = src_h;
		vd_proc_amvecm.vd2_dout_hsize = dst_w;
		vd_proc_amvecm.vd2_dout_vsize = dst_h;
	}
}
#endif
/*********************************************************
 * Init APIs
 *********************************************************/
static noinline int __invoke_psci_fn_smc(u64 function_id, u64 arg0, u64 arg1,
					 u64 arg2)
{
	struct arm_smccc_res res;

	arm_smccc_smc((unsigned long)function_id,
		      (unsigned long)arg0,
		      (unsigned long)arg1,
		      (unsigned long)arg2,
		      0, 0, 0, 0, &res);
	return res.a0;
}

void vpp_probe_en_set(u32 enable)
{
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
		cur_dev->display_module != C3_DISPLAY_MODULE) {
		if (enable)
			__invoke_psci_fn_smc(0x82000080, 1, 0, 0);
		else
			__invoke_psci_fn_smc(0x82000080, 0, 0, 0);
	}
}

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
void vpp_secure_cb(u32 arg)
{
	pr_debug("%s: arg=%x, reg:%x\n",
		 __func__,
		 arg,
		 READ_VCBUS_REG(VIU_DATA_SEC));
}
#endif

void video_secure_set(u8 vpp_index)
{
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	int i;
	u32 secure_src = 0;
	u32 secure_enable = 0;
	u32 fg_secure_enable = 0;
	u32 video_enable = 0;
	static bool disable_update[VPP_MAX] = {true, true, true, true};
	struct video_layer_s *layer = NULL;
	u32 real_vpp = (vpp_index == PRE_VSYNC) ? VPP0 : vpp_index;

	for (i = 0; i < MAX_VD_LAYERS; i++) {
		if (cur_dev->display_module == T6W_DISPLAY_MODULE &&
		    vd_layer[0].mosaic_mode) {
			/* g_mosaic_frame[0] and [2] represent VD1/VD2 layers. */
			if (i > 1)
				break;
			layer = &g_mosaic_frame[i * 2].virtual_layer;
		} else {
			layer = get_layer_by_layer_id(i);
		}

		/* layer is NULL or vpp_index does not match, skip */
		if (!layer || layer->vpp_index != real_vpp)
			continue;
		if (layer->dispbuf &&
		    (layer->dispbuf->flag & VFRAME_FLAG_VIDEO_SECURE))
			secure_enable = 1;
		else
			secure_enable = 0;

		if (layer->dispbuf && layer->dispbuf->fgs_valid && secure_enable)
			fg_secure_enable = 1;
		else
			fg_secure_enable = 0;
		if (layer->dispbuf)
			cur_vf_flag[layer->layer_id] = layer->dispbuf->flag;
		if (layer->dispbuf &&
		    secure_enable) {
			if (layer->layer_id == 0)
				secure_src |= VD1_INPUT_SECURE;
			else if (layer->layer_id == 1)
				secure_src |= VD2_INPUT_SECURE;
			else if (layer->layer_id == 2)
				secure_src |= VD3_INPUT_SECURE;
		}
		if (layer->dispbuf &&
		    fg_secure_enable) {
			if (layer->layer_id == 0)
				secure_src |= VD1_FGRAIN_SECURE;
			else if (layer->layer_id == 1)
				secure_src |= VD2_FGRAIN_SECURE;
		}
		video_enable |= layer->enabled << i;
	}

	if (video_enable) {
		secure_config(VIDEO_MODULE, secure_src, vpp_index);
		disable_update[vpp_index] = true;
	} else {
		if (disable_update[vpp_index]) {
			secure_config(VIDEO_MODULE, secure_src, vpp_index);
			disable_update[vpp_index] = false;
		}
	}
#endif
}

void di_used_vd1_afbc(bool di_used)
{
	if (di_used)
		WRITE_VCBUS_REG_BITS(VD1_AFBCD0_MISC_CTRL, 1, 1, 1);
	else
		WRITE_VCBUS_REG_BITS(VD1_AFBCD0_MISC_CTRL, 0, 1, 1);
}

#ifndef CONFIG_AMLOGIC_C3_REMOVE
int get_vpu_urgent_info_t5m(void)
{
	u32 value;

	value = READ_VCBUS_REG(VPU_RDARB_UGT_L2C1);
	pr_info("urgent value: 0x%x\n", value);
	return 0;
}

int set_vpu_super_urgent_t7(u32 module_id, u32 urgent_level)
{
	u32 value = 0, reg_value;

	if (urgent_level >= 3)
		urgent_level = 3;
	reg_value = READ_VCBUS_REG(VPU_RDARB_UGT_L2C1);
	switch (module_id) {
	case VPP_ARB0_T7:
		value = urgent_level & 0x3;
		reg_value &= ~0x3;
		reg_value |= value;
		break;
	case VPP_ARB1_T7:
		value = (urgent_level & 0x3) << 2;
		reg_value &= ~0xc;
		reg_value |= value;
		break;
	case RDMA_READ_T7:
		value = (urgent_level & 0x3) << 4;
		reg_value &= ~0x30;
		reg_value |= value;
		break;
	case LDIM_T7:
		value = (urgent_level & 0x3) << 14;
		reg_value &= ~0xC000;
		reg_value |= value;
		break;
	case VDIN_AFBCE_T7:
		value = (urgent_level & 0x3) << 16;
		reg_value &= ~0x30000;
		reg_value |= value;
		break;
	case VPU_DMA_T7:
		value = (urgent_level & 0x3) << 18;
		reg_value &= ~0xc0000;
		reg_value |= value;
		break;
	default:
		return -1;
	}
	pr_info("value=0x%x, reg_value=0x%x\n", value, reg_value);
	WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, reg_value);
	return 0;
}

int set_vpu_super_urgent_t5m(u32 module_id, u32 urgent_level)
{
	u32 value = 0, reg_value;

	if (urgent_level >= 3)
		urgent_level = 3;
	reg_value = READ_VCBUS_REG(VPU_RDARB_UGT_L2C1);
	switch (module_id) {
	case VPP_ARB0_T5M:
		value = urgent_level & 0x3;
		reg_value &= ~0x3;
		reg_value |= value;
		break;
	case VPP_ARB1_T5M:
		value = (urgent_level & 0x3) << 2;
		reg_value &= ~0xc;
		reg_value |= value;
		break;
	case RDMA_READ_T5M:
		value = (urgent_level & 0x3) << 4;
		reg_value &= ~0x30;
		reg_value |= value;
		break;
	case VPU_SUB_READ_T5M:
		value = (urgent_level & 0x3) << 6;
		reg_value &= ~0xc0;
		reg_value |= value;
		break;
	case TCON_P1_T5M:
		value = (urgent_level & 0x3) << 8;
		reg_value &= ~0x300;
		reg_value |= value;
		break;
	case DCNTR_GRID_T5M:
		value = (urgent_level & 0x3) << 10;
		reg_value &= ~0xc00;
		reg_value |= value;
		break;
	case TCON_P2_T5M:
		value = (urgent_level & 0x3) << 12;
		reg_value &= ~0x3000;
		reg_value |= value;
		break;
	default:
		return -1;
	}
	pr_info("value=0x%x, reg_value=0x%x\n", value, reg_value);
	WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, reg_value);
	return 0;
}

int get_vpu_urgent_info_t3(void)
{
	int i;
	u32 reg = 0, value;

	for (i = 0; i < 10; i++) {
		switch (i) {
		case FRC0_R:
			reg = NOC_VPU_QOS_R_OFFSET_FRC0;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("FRC0_R:value=0x%x\n", value);
			break;
		case FRC0_W:
			reg = NOC_VPU_QOS_W_OFFSET_FRC0;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("FRC0_W:value=0x%x\n", value);
			break;
		case FRC1_R:
			reg = NOC_VPU_QOS_R_OFFSET_FRC1;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("FRC1_R:value=0x%x\n", value);
			break;
		case FRC1_W:
			reg = NOC_VPU_QOS_W_OFFSET_FRC1;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("FRC1_W:value=0x%x\n", value);
			break;
		case FRC2_R:
			reg = NOC_VPU_QOS_R_OFFSET_FRC2;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("FRC2_R:value=0x%x\n", value);
			break;
		case VPU0_R:
			reg = NOC_VPU_QOS_R_OFFSET_VPU0;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("VPU0_R:value=0x%x\n", value);
			break;
		case VPU0_W:
			reg = NOC_VPU_QOS_W_OFFSET_VPU0;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("VPU0_W:value=0x%x\n", value);
			break;
		case VPU1_R:
			reg = NOC_VPU_QOS_R_OFFSET_VPU1;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("VPU1_R:value=0x%x\n", value);
			break;
		case VPU1_W:
			reg = NOC_VPU_QOS_W_OFFSET_VPU1;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("VPU1_W:value=0x%x\n", value);
			break;
		case VPU2_R:
			reg = NOC_VPU_QOS_R_OFFSET_VPU2;
			reg += 8;
			value = codecio_read_nocbus(reg);
			pr_info("VPU2_R:value=0x%x\n", value);
			break;
		}
	}
	return 0;
}

int set_vpu_super_urgent_t3(u32 module_id, u32 low_level, u32 high_level)
{
	u32 reg = 0;

	if (low_level >= 7)
		low_level = 7;
	if (high_level >= 7)
		high_level = 7;
	switch (module_id) {
	case FRC0_R:
		reg = NOC_VPU_QOS_R_OFFSET_FRC0;
		break;
	case FRC0_W:
		reg = NOC_VPU_QOS_W_OFFSET_FRC0;
		break;
	case FRC1_R:
		reg = NOC_VPU_QOS_R_OFFSET_FRC1;
		break;
	case FRC1_W:
		reg = NOC_VPU_QOS_W_OFFSET_FRC1;
		break;
	case FRC2_R:
		reg = NOC_VPU_QOS_R_OFFSET_FRC2;
		break;
	case VPU0_R:
		reg = NOC_VPU_QOS_R_OFFSET_VPU0;
		break;
	case VPU0_W:
		reg = NOC_VPU_QOS_W_OFFSET_VPU0;
		break;
	case VPU1_R:
		reg = NOC_VPU_QOS_R_OFFSET_VPU1;
		break;
	case VPU1_W:
		reg = NOC_VPU_QOS_W_OFFSET_VPU1;
		break;
	case VPU2_R:
		reg = NOC_VPU_QOS_R_OFFSET_VPU2;
		break;
	default:
		return -1;
	}
	codecio_write_nocbus(reg + 0x08,
		low_level << 8 | high_level);
	return 0;
}
#endif

u32 get_vpu_venc_error_status(void)
{
	u32 status = 0;

	/* t6w/t6x not support */
	if (video_is_meson_t6w_cpu())
		return 0;

	if (video_is_meson_t3x_cpu())
		status = (READ_VCBUS_REG(VPU_VENC_ERROR) & 0xff00) >> 8;
	else if (video_is_meson_s6_cpu())
		status = (READ_VCBUS_REG(VPU_ENC_ERROR) & 0xff00) >> 8;
	else if (video_is_meson_a9_cpu())
		status = (READ_VCBUS_REG(VPU_VENC_ERROR) & 0xff00) >> 8 |
			(READ_VCBUS_REG(VPU1_VENC_ERROR) & 0xff00);
	return status;
}

void clear_vpu_venc_error(void)
{
	/* t6w not support */
	/* t6d/t5w not work */
	if (video_is_meson_t6w_cpu())
		return;

	if (video_is_meson_t3x_cpu() || video_is_meson_t6x_cpu()) {
		u32 value = 0;

		//for t7/s5/ serials chip regs is same
		value = READ_VCBUS_REG(VPU_VENC_ERROR) & 0xff00;

		if (value && (debug_flag & DEBUG_FLAG_BASIC_INFO))
			pr_info("before clear VPU_VENC_ERROR(0x1cea=0x%x)\n",
				READ_VCBUS_REG(VPU_VENC_ERROR));
		//clear venc error status
		WRITE_VCBUS_REG_BITS(VPU_VENC_ERROR, 0x1, 0, 1);
		WRITE_VCBUS_REG_BITS(VPU_VENC_ERROR, 0x0, 0, 1);
		if (value && (debug_flag & DEBUG_FLAG_BASIC_INFO))
			pr_info("after clear VPU_VENC_ERROR(0x1cea=0x%x)\n",
				READ_VCBUS_REG(VPU_VENC_ERROR));
	} else if (video_is_meson_s6_cpu() ||
		video_is_meson_txhd2_cpu() ||
		video_is_meson_s7_cpu() ||
		video_is_meson_s7d_cpu()) {
		u32 value = 0;
		u32 venc_type = 0, reset_bit = 0, err_bit = 0;

		//for s6, encl ：bit0;   encp：bit1;   enci：bit2
		//encl err : bit15:8, encp err : bit23:16, enci err : bit31:24
		venc_type = get_venc_type();

		switch (venc_type) {
		case 0:
			//encl
			err_bit = 0xff00;
			reset_bit = 4;
			break;
		case 1:
			//enci
			err_bit = 0xff000000;
			reset_bit = 1;
			break;
		case 2:
			//encp
			err_bit = 0xff0000;
			reset_bit = 2;
			break;
		}
		value = READ_VCBUS_REG(VPU_ENC_ERROR) & err_bit;

		if (value && (debug_flag & DEBUG_FLAG_BASIC_INFO))
			pr_info("before clear VPU_VENC_ERROR(0x270c=0x%x)\n",
				READ_VCBUS_REG(VPU_ENC_ERROR));
		//clear venc error status
		WRITE_VCBUS_REG(VPU_ENC_ERROR, reset_bit);
		WRITE_VCBUS_REG(VPU_ENC_ERROR, 0);
		if (value && (debug_flag & DEBUG_FLAG_BASIC_INFO))
			pr_info("after clear VPU_ENC_ERROR(0x270c=0x%x)\n",
				READ_VCBUS_REG(VPU_ENC_ERROR));
	} else if (video_is_meson_a9_cpu()) {
		u32 reset_bit = 1, err_bit = 0xff00;
		u32 value_vpp0 = 0, value_vpp1 = 0;

		value_vpp0 = (READ_VCBUS_REG(VPU_VENC_ERROR) & err_bit) >> 8;
		value_vpp1 = (READ_VCBUS_REG(VPU1_VENC_ERROR) & err_bit) >> 8;

		if ((value_vpp0 > 10 || value_vpp1 > 10) && (debug_flag & DEBUG_FLAG_BASIC_INFO))
			pr_info("before clear VPU_VENC_ERROR(0x1cea=0x%x) VPU1_VENC_ERROR(0x22ea=0x%x)\n",
				READ_VCBUS_REG(VPU_VENC_ERROR), READ_VCBUS_REG(VPU1_VENC_ERROR));
		//clear venc error status
		WRITE_VCBUS_REG(VPU_VENC_ERROR, reset_bit);
		WRITE_VCBUS_REG(VPU_VENC_ERROR, 0);

		WRITE_VCBUS_REG(VPU1_VENC_ERROR, reset_bit);
		WRITE_VCBUS_REG(VPU1_VENC_ERROR, 0);

		if ((value_vpp0 > 10 || value_vpp1 > 10) && (debug_flag & DEBUG_FLAG_BASIC_INFO))
			pr_info("after clear VPU_VENC_ERROR(0x1cea=0x%x) VPU1_VENC_ERROR(0x22ea=0x%x)\n",
				READ_VCBUS_REG(VPU_VENC_ERROR), READ_VCBUS_REG(VPU1_VENC_ERROR));
	}
}

static void status_save_reg_array_init(void)
{
	int i = 0;

	if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		cur_dev->display_module == T6W_DISPLAY_MODULE) {
		status_save_reg[i++] = VPP_VD1_DSC_CTRL;
		status_save_reg[i++] = VPP_VD2_DSC_CTRL;
		status_save_reg[i++] = VPP_VD3_DSC_CTRL;

		status_save_reg[i++] = MALI_AFBCD_TOP_CTRL;
		status_save_reg[i++] = MALI_AFBCD1_TOP_CTRL;
		status_save_reg[i++] = MALI_AFBCD1_TOP_CTRL;

		status_save_reg[i++] = VPP1_BLD_CTRL;
		status_save_reg[i++] = VPP2_BLD_CTRL;

		status_save_reg[i++] = VPP1_BLEND_BLEND_DUMMY_DATA;
		status_save_reg[i++] = VPP1_BLEND_DUMMY_ALPHA;
		status_save_reg[i++] = VPP2_BLEND_BLEND_DUMMY_DATA;
		status_save_reg[i] = VPP2_BLEND_DUMMY_ALPHA;
	}
}

static void video_hw_init_c3(void)
{
	vd1_matrix = YUV2RGB;
	if (video_is_meson_a4_cpu() ||
		video_is_meson_c5_cpu()) {
		/* set blend dummy alpha and data for osd alpha */
		WRITE_VCBUS_REG_BITS
			(cur_dev->vout_blend_reg.vpu_vout_blend_ctrl,
			0x100, 16, 9);
		/* add latch support after c5 chip */
		if (video_is_after_meson_c5_cpu())
			WRITE_VCBUS_REG_BITS
				(cur_dev->vout_blend_reg.vpu_vout_blend_ctrl,
				0x1, 26, 2);
		WRITE_VCBUS_REG
			(cur_dev->vout_blend_reg.vpu_vout_blend_dumdata,
			0x4080200);
		WRITE_VCBUS_REG
			(vd_layer[0].vd_mif_reg.vd_if0_luma_fifo_size,
			0xc0);
	} else if (video_is_meson_c3_cpu()) {
		WRITE_VCBUS_REG
			(vd_layer[0].vd_mif_reg.vd_if0_luma_fifo_size,
			0x60);
	}
#ifdef CONFIG_AMLOGIC_VPU
	vd1_vpu_dev = vpu_dev_register(VPU_VIU_VD1, "VD1");
#endif
}

static void vd_set_go_field_default(void)
{
	if (cur_dev->prevsync_support || video_is_meson_t3_cpu()) {
		/* vd2, vd3 always used post go field if connect to vpp0*/
		if (vd_layer[1].vpp_index == VPP0)
			WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 4, 2);
		if (cur_dev->max_vd_layers == 3)
			if (vd_layer[2].vpp_index == VPP0)
				WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 8, 2);
		if (cur_dev->pre_vsync_enable)
			/* set vd1 vpp0_pre_go_field if it is vpp0 */
			WRITE_VCBUS_REG_BITS(PATH_START_SEL, 0, 0, 2);
		else
			/* set vd1 vpp0_post_go_field if it is vpp0 */
			WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 0, 2);
		/* set osd default post go_field */
		/* set osd1 vpp0_post_go_field */
		WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 16, 2);
		/* set osd2 vpp0_post_go_field */
		WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 20, 2);
		/* set osd3 vpp0_post_go_field */
		WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 24, 2);
	}
}

static void vd_set_vpp1_postblend_reg(void)
{
	/* a9 select vd2 to vpp1 path */
	if (video_is_meson_a9_cpu() && cur_dev->display_device_cnt == 2) {
		/*
		 * VIU_VPP_VD_DIN1_CTRL ~ VIU_VPP_VD_DIN3_CTRL used to vpp0
		 * VIU_VPP_VD_DIN4_CTRL ~ VIU_VPP_VD_DIN5_CTRL used to vpp0
		 * bit0~2 1:vd1 2:vd2 3:vd3
		 */
		WRITE_VCBUS_REG_BITS(VIU_VPP_VD_DIN1_CTRL, 0, 0, 2);
		WRITE_VCBUS_REG_BITS(VIU_VPP_VD_DIN3_CTRL, 2, 0, 2);
		/* clear VPP1_VD1/2_BLEND_SRC_CTRL, otherwise vpp1 osd can not display */
		WRITE_VCBUS_REG_BITS(VPP1_VD1_BLEND_SRC_CTRL, 0, 0, 3);
		WRITE_VCBUS_REG_BITS(VPP1_VD2_BLEND_SRC_CTRL, 0, 0, 3);
		/* set vd2 select vpp1 timing */
		WRITE_VCBUS_REG_BITS(VIU_VD2_PATH_CTRL, 1, 24, 2);
	}
}

void vd1_set_go_field(void)
{
	if (cur_dev->prevsync_support) {
		if (cur_dev->display_module == S5_DISPLAY_MODULE) {
			vd1_set_go_field_s5();
		} else {
			if (cur_dev->pre_vsync_enable)
				/* set vd1 vpp0_pre_go_field if it is vpp0 */
				WRITE_VCBUS_REG_BITS(PATH_START_SEL, 0, 0, 2);
			else
				/* set vd1 vpp0_post_go_field if it is vpp0 */
				WRITE_VCBUS_REG_BITS(PATH_START_SEL, 3, 0, 2);
		}
	}
}

static int _video_hw_init(void)
{
	u32 ofifo_size;

#ifndef CONFIG_AMLOGIC_C3_REMOVE
	if (video_is_meson_t3_cpu()) {
		WRITE_VCBUS_REG(VPU_AXI_CACHE, 0x11111);
		set_vpu_super_urgent_t3(FRC0_R, 3, 3);
		set_vpu_super_urgent_t3(FRC0_W, 3, 3);
		set_vpu_super_urgent_t3(FRC1_R, 2, 2);
		set_vpu_super_urgent_t3(FRC1_W, 2, 2);
		set_vpu_super_urgent_t3(FRC2_R, 3, 7);
		set_vpu_super_urgent_t3(VPU0_R, 3, 5);
		set_vpu_super_urgent_t3(VPU0_W, 3, 5);
		set_vpu_super_urgent_t3(VPU1_R, 0, 0);
		set_vpu_super_urgent_t3(VPU1_W, 0, 0);
		set_vpu_super_urgent_t3(VPU2_R, 3, 5);
	}
#endif
	if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		video_hw_init_c3();
		irq_clr_c5();
		return 0;
	}

	if (!legacy_vpp) {
		if (vpp_ofifo_size == 0xff)
			ofifo_size = 0x1000;
		else
			ofifo_size = vpp_ofifo_size;
		WRITE_VCBUS_REG_BITS
			(VPP_OFIFO_SIZE, ofifo_size,
			VPP_OFIFO_SIZE_BIT, VPP_OFIFO_SIZE_WID);
		/* a9 vpp1 ofifo size */
		if (video_is_meson_a9_cpu())
			WRITE_VCBUS_REG_BITS
			(VPP1_LFIFO_CTRL, ofifo_size,
			VPP_OFIFO_SIZE_BIT, VPP_OFIFO_SIZE_WID);
		WRITE_VCBUS_REG_BITS
			(VPP_MATRIX_CTRL, 0, 10, 5);
	} else if (cpu_after_eq(MESON_CPU_MAJOR_ID_GXTVBB))
		WRITE_VCBUS_REG_BITS
			(VPP_OFIFO_SIZE, 0xfff,
			VPP_OFIFO_SIZE_BIT, VPP_OFIFO_SIZE_WID);
	WRITE_VCBUS_REG(VPP_PREBLEND_VD1_H_START_END, 4096);
	WRITE_VCBUS_REG(VPP_BLEND_VD2_H_START_END, 4096);
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	if (is_meson_txl_cpu() || is_meson_txlx_cpu()) {
		/* fifo max size on txl :128*3=384[0x180]  */
		WRITE_VCBUS_REG
			(vd_layer[0].vd_mif_reg.vd_if0_luma_fifo_size,
			0x180);
		WRITE_VCBUS_REG
			(vd_layer[1].vd_mif_reg.vd_if0_luma_fifo_size,
			0x180);
	}
#endif

	/* default 10bit setting for gxm */
	if (is_meson_gxm_cpu()) {
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		WRITE_VCBUS_REG_BITS(VIU_MISC_CTRL1, 0xff, 16, 8);
		WRITE_VCBUS_REG(VPP_AMDV_CTRL, 0x22000);
		/*
		 *default setting is black for dummy data1& dummy data0,
		 *for dummy data1 the y/cb/cr data width is 10bit on gxm,
		 *for dummy data the y/cb/cr data width is 8bit but
		 *vpp_dummy_data will be left shift 2bit auto on gxm!!!
		 */
		WRITE_VCBUS_REG(VPP_DUMMY_DATA1, 0x1020080);
		WRITE_VCBUS_REG(VPP_DUMMY_DATA, 0x42020);
#endif
	} else if (is_meson_txlx_cpu() ||
		cpu_after_eq(MESON_CPU_MAJOR_ID_G12A)) {
		/*black 10bit*/
		WRITE_VCBUS_REG(VPP_DUMMY_DATA, 0x4080200);
		if (cur_dev->display_module == T7_DISPLAY_MODULE ||
			cur_dev->display_module == T6W_DISPLAY_MODULE) {
			WRITE_VCBUS_REG(T7_VD2_PPS_DUMMY_DATA, 0x4080200);
			WRITE_VCBUS_REG(VD3_PPS_DUMMY_DATA, 0x4080200);
		}
	}
	if (cur_dev->display_module == T7_DISPLAY_MODULE) {
		WRITE_VCBUS_REG_BITS(VPP_VD1_DSC_CTRL, 0x1, 4, 1);
		WRITE_VCBUS_REG_BITS(VPP_VD2_DSC_CTRL, 0x1, 4, 1);
		WRITE_VCBUS_REG_BITS(VPP_VD3_DSC_CTRL, 0x1, 4, 1);

		WRITE_VCBUS_REG_BITS(VPP_VD1_DSC_CTRL, 0x0, 5, 1);
		WRITE_VCBUS_REG_BITS(VPP_VD2_DSC_CTRL, 0x0, 5, 1);
		WRITE_VCBUS_REG_BITS(VPP_VD3_DSC_CTRL, 0x0, 5, 1);
	}
	/* set vpp1/2 holdline
	 * if (cur_dev->display_module == T7_DISPLAY_MODULE) {
	 *	if (cur_dev->has_vpp1)
	 *		WRITE_VCBUS_REG_BITS(VPP1_BLEND_CTRL, 16, 20, 5);
	 *	if (cur_dev->has_vpp2)
	 *		WRITE_VCBUS_REG_BITS(VPP2_BLEND_CTRL, 16, 20, 5);
	 * }
	 */
	/* select afbcd output to di pre */
	if (video_is_meson_t5d_revb_cpu() && vd1_vd2_mux_dts) {
		/* default false */
		vd1_vd2_mux = true;
		vd_layer[0].vd1_vd2_mux = true;
		di_used_vd1_afbc(true);
	} else {
		vd1_vd2_mux = false;
		vd_layer[0].vd1_vd2_mux = false;
		di_used_vd1_afbc(false);
	}
	/*disable sr default when power up*/
	if (cur_dev->sr0_support)
		WRITE_VCBUS_REG(VPP_SRSHARP0_CTRL, 0);
	if (cur_dev->sr1_support)
		WRITE_VCBUS_REG(VPP_SRSHARP1_CTRL, 0);
	/* disable aisr_sr1_nn func */
	if (cur_dev->aisr_support)
		aisr_sr1_nn_enable_sync(0);
	/* set postsc coef lut*/
	if (cur_dev->vd1_vsr_safa_support)
		safa_postsc_coef_lut_config();
	/* Temp force set dmc */
	if (!legacy_vpp) {
		if (cur_dev->display_module == OLD_DISPLAY_MODULE ||
			video_is_meson_t5w_cpu())
			WRITE_DMCREG
				(DMC_AM0_CHAN_CTRL,
				0x8ff403cf);
		if (video_is_meson_t5m_cpu())
			WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, 0xffff);
		/* for vd1 & vd2 dummy alpha*/
		WRITE_VCBUS_REG
			(VPP_POST_BLEND_DUMMY_ALPHA,
			0x7fffffff);
		WRITE_VCBUS_REG_BITS
			(VPP_MISC1, 0x100, 0, 9);
	}
	if (sr_info.sr_support) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
			/* disable latch for sr core0/1 scaler */
			WRITE_VCBUS_REG_BITS
				(sr_info.sr0_sharp_sync_ctrl,
				1, 0, 1);
			WRITE_VCBUS_REG_BITS
				(sr_info.sr0_sharp_sync_ctrl,
				1, 8, 1);
			WRITE_VCBUS_REG_BITS
				(sr_info.sr1_sharp_sync_ctrl,
				1, 8, 1);
			if (cur_dev->aisr_support)
				WRITE_VCBUS_REG_BITS
				(sr_info.sr1_sharp_sync_ctrl,
				1, 17, 1);
		} else if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12B)) {
			WRITE_VCBUS_REG_BITS
				(sr_info.sr0_sharp_sync_ctrl,
				1, 0, 1);
			WRITE_VCBUS_REG_BITS
				(sr_info.sr0_sharp_sync_ctrl,
				1, 8, 1);
		}
	}
	/* force bypass dolby for TL1/T5, no dolby function */
	if (!glayer_info[0].dv_support && !is_meson_s4d_cpu())
		WRITE_VCBUS_REG_BITS(AMDV_PATH_CTRL, 0xf, 0, 6);

	if (video_is_meson_t7_cpu()) {
		/* vpu port map for t7 */
		/* vpp_arb0: osd1, vd1, osd3, dolby0, vd3 */
		/* vpp_arb1: osd2, vd2, osd4, mali-afbc */
		/* arb rd0:  vpp_arb0, rdma read, ldim, vdin_afbce, vpu dma */
		/* arb rd2:  vpp_arb1, */
		/* VPU[0x3978]=0x0aa00000 */
		/* VPU[0x279d]=0x00900000 */
		/*
		 *setting move to vpu arb driver init
		 *WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, 0xffff);
		 */
	} else if (video_is_meson_t5m_cpu()) {
		/* vpu port map for t5m */
		/* vpp_arb0: vd1, vd2, dolby0 */
		/* vpp_arb1: osd1, osd2, osd3, mali-afbc */
		/* arb rd0: vpp_arb0, rdma read, vpu sub, dcntr, tcon p2 */
		/* arb rd2: vpp_arb1, tcon p1 */
		/* VPU[0x3978]=0x0b300000 */
		/* VPU[0x279d]=0x00920000 */
		/* vpp_arb0, vpp_arb1 super urgent */
		WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, 0xffff);
	} else if (video_is_meson_s7d_cpu()) {
		/* todo: s7d vpu arb */
		s7d_vsr_default_init();
	} else if (video_is_meson_s6_cpu()) {
		/* set vd2 scaler fifo max */
		WRITE_VCBUS_REG(VD2_SCO_FIFO_CTRL, 0xffff0800);
	}
	if (cur_dev->vd1_vsr_safa_support)
		vsr_default_init();
	vd_set_go_field_default();
	vd_set_vpp1_postblend_reg();
	set_vpu_super_uregent_level();
	return 0;
}

int video_hw_init(void)
{
	u32 cur_hold_line;
#ifdef CONFIG_AMLOGIC_VPU
	struct vpu_dev_s *arb_vpu_dev;
#endif
	int i;
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	void *video_secure_op[VPP_TOP_MAX] = {VSYNC_WR_VIDEO_TABLE_REG_BITS,
					       VSYNC_WR_MPEG_REG_BITS_VPP1,
					       VSYNC_WR_MPEG_REG_BITS_VPP2,
					       PRE_VSYNC_WR_VIDEO_TABLE_REG_BITS};
#endif

	_video_hw_init();

	/* temp: enable VPU arb mem */
#ifdef CONFIG_AMLOGIC_VPU
	vd1_vpu_dev = vpu_dev_register(VPU_VIU_VD1, "VD1");
	afbc_vpu_dev = vpu_dev_register(VPU_AFBC_DEC, "VD1_AFBC");
#ifdef DI_POST_PWR
	di_post_vpu_dev = vpu_dev_register(VPU_DI_POST, "DI_POST");
#endif
	vd1_scale_vpu_dev = vpu_dev_register(VPU_VD1_SCALE, "VD1_SCALE");
	if (glayer_info[0].fgrain_support)
		vpu_fgrain0 = vpu_dev_register(VPU_FGRAIN0, "VPU_FGRAIN0");
	vd2_vpu_dev = vpu_dev_register(VPU_VIU_VD2, "VD2");
	afbc2_vpu_dev = vpu_dev_register(VPU_AFBC_DEC1, "VD2_AFBC");
	vd2_scale_vpu_dev = vpu_dev_register(VPU_VD2_SCALE, "VD2_SCALE");
	if (glayer_info[1].fgrain_support)
		vpu_fgrain1 = vpu_dev_register(VPU_FGRAIN1, "VPU_FGRAIN1");
#ifdef DEPEND_VPU
	vd3_vpu_dev = vpu_dev_register(VPU_VIU_VD3, "VD3");
	afbc3_vpu_dev = vpu_dev_register(VPU_AFBC_DEC2, "VD3_AFBC");
	vd3_scale_vpu_dev = vpu_dev_register(VPU_VD3_SCALE, "VD3_SCALE");
	if (glayer_info[2].fgrain_support)
		vpu_fgrain2 = vpu_dev_register(VPU_FGRAIN2, "VPU_FGRAIN2");

#endif
	vpu_dolby0 = vpu_dev_register(VPU_DOLBY0, "DOLBY0");
	vpu_dolby1a = vpu_dev_register(VPU_DOLBY1A, "DOLBY1A");
	vpu_dolby1b = vpu_dev_register(VPU_DOLBY1B, "DOLBY1B");
	vpu_dolby2 = vpu_dev_register(VPU_DOLBY2, "DOLBY2");
	vpu_dolby_core3 = vpu_dev_register(VPU_DOLBY_CORE3, "DOLBY_CORE3");
	vpu_prime_dolby_ram = vpu_dev_register(VPU_PRIME_DOLBY_RAM, "PRIME_DOLBY_RAM");

	arb_vpu_dev = vpu_dev_register(VPU_VPU_ARB, "ARB");
	vpu_dev_mem_power_on(arb_vpu_dev);
#endif

	if (cur_dev->display_module != C3_DISPLAY_MODULE) {
		cur_hold_line = READ_VCBUS_REG(VPP_HOLD_LINES + cur_dev->vpp_off);
		cur_hold_line = cur_hold_line & 0xff;
	} else {
		cur_hold_line = 4;
	}
	if (cur_hold_line > 0x1f)
		vpp_hold_line[0] = 0x1f;
	else
		vpp_hold_line[0] = cur_hold_line;

	for (i = 0; i < MAX_VD_LAYER; i++) {
		if (glayer_info[i].fgrain_support)
			fgrain_init(i, FGRAIN_TBL_SIZE);
	}

	if (video_is_meson_t7_cpu()) {
		/* vpu port map for t7 */
		/* vpp_arb0: osd1, vd1, osd3, dolby0, vd3 */
		/* vpp_arb1: osd2, vd2, osd4, mali-afbc */
		/* arb rd0:  vpp_arb0, rdma read, ldim, vdin_afbce, vpu dma */
		/* arb rd2:  vpp_arb1, */
		/* VPU[0x3978]=0x0aa00000 */
		/* VPU[0x279d]=0x00900000 */
		/*
		 *setting move to vpu arb driver init
		 *WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, 0xffff);
		 */
	} else if (video_is_meson_t5m_cpu()) {
		/* vpu port map for t5m */
		/* vpp_arb0: vd1, vd2, dolby0 */
		/* vpp_arb1: osd1, osd2, osd3, mali-afbc */
		/* arb rd0: vpp_arb0, rdma read, vpu sub, dcntr, tcon p2 */
		/* arb rd2: vpp_arb1, tcon p1 */
		/* VPU[0x3978]=0x0b300000 */
		/* VPU[0x279d]=0x00920000 */
		/* vpp_arb0, vpp_arb1 super urgent */
		WRITE_VCBUS_REG(VPU_RDARB_UGT_L2C1, 0xffff);
	} else if (video_is_meson_s7d_cpu()) {
		/* todo: s7d vpu arb */
		s7d_vsr_default_init();
	} else if (video_is_meson_s6_cpu()) {
		/* set vd2 scaler fifo max */
		WRITE_VCBUS_REG(VD2_SCO_FIFO_CTRL, 0xffff0800);
	}
	if (cur_dev->vd1_vsr_safa_support)
		vsr_default_init();
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	secure_register(VIDEO_MODULE, 0, video_secure_op, vpp_secure_cb);
#endif
	return 0;
}

static int get_sr_core_support(struct amvideo_device_data_s *p_amvideo)
{
	u32 core_support = 0;

	if (p_amvideo->sr0_support == 0xff &&
	    p_amvideo->sr1_support == 0xff) {
		/* chip before tm2 revb, used old logic */
		if (is_meson_tl1_cpu() ||
		    is_meson_tm2_cpu())
			core_support = NEW_CORE0_CORE1;
		else if (is_meson_txhd_cpu() ||
			 is_meson_g12a_cpu() ||
			 is_meson_g12b_cpu() ||
			 is_meson_sm1_cpu())
			core_support = ONLY_CORE0;
		else if (is_meson_gxlx_cpu())
			core_support = ONLY_CORE1;
		else if (is_meson_txlx_cpu() ||
			 is_meson_txl_cpu() ||
			 is_meson_gxtvbb_cpu())
			core_support = OLD_CORE0_CORE1;
		return core_support;
	} else if ((p_amvideo->sr0_support == 1) &&
		(p_amvideo->sr1_support == 1)) {
		core_support = NEW_CORE0_CORE1;
	} else if (p_amvideo->sr0_support == 1) {
		core_support = ONLY_CORE0;
	} else if (p_amvideo->sr1_support == 1) {
		core_support = ONLY_CORE1;
	}
	return core_support;
}

static void vpp_sr_init(struct amvideo_device_data_s *p_amvideo)
{
	struct sr_info_s *sr;

	sr = &sr_info;
	/* sr_info */
	if (is_meson_g12a_cpu() ||
	    is_meson_g12b_cpu() ||
	    is_meson_sm1_cpu()) {
		sr->sr_reg_offt = 0xc00;
		sr->sr_reg_offt2 = 0x00;
	} else if (is_meson_tl1_cpu() ||
		   is_meson_tm2_cpu()) {
		sr->sr_reg_offt = 0xc00;
		sr->sr_reg_offt2 = 0xc80;
	} else {
		sr->sr_reg_offt = 0;
		sr->sr_reg_offt2 = 0x00;
	}

	if (p_amvideo->sr_reg_offt != 0xff) {
		sr->sr_reg_offt = p_amvideo->sr_reg_offt;
		sr->sr0_sharp_sync_ctrl =
			TM2REVB_SRSHARP0_SHARP_SYNC_CTRL;
	} else {
		sr->sr0_sharp_sync_ctrl =
			SRSHARP0_SHARP_SYNC_CTRL;
	}
	if (p_amvideo->sr_reg_offt2 != 0xff) {
		sr->sr_reg_offt2 = p_amvideo->sr_reg_offt2;
		sr->sr1_sharp_sync_ctrl =
			TM2REVB_SRSHARP1_SHARP_SYNC_CTRL;
	} else {
		sr->sr1_sharp_sync_ctrl =
			SRSHARP1_SHARP_SYNC_CTRL;
	}

	if (p_amvideo->sr0_support == 0xff &&
	    p_amvideo->sr1_support == 0xff) {
		if (is_meson_gxlx_cpu()) {
			sr->sr_support &= ~SUPER_CORE0_SUPPORT;
			sr->sr_support |= SUPER_CORE1_SUPPORT;
			sr->core1_v_disable_width_max = 4096;
			sr->core1_v_enable_width_max = 2048;
		} else if (is_meson_txhd_cpu()) {
			/* 2k panel */
			sr->sr_support |= SUPER_CORE0_SUPPORT;
			sr->sr_support &= ~SUPER_CORE1_SUPPORT;
			sr->core0_v_disable_width_max = 2048;
			sr->core0_v_enable_width_max = 1024;
		} else if (is_meson_g12a_cpu() ||
			is_meson_g12b_cpu() ||
			is_meson_sm1_cpu()) {
			sr->sr_support |= SUPER_CORE0_SUPPORT;
			sr->sr_support &= ~SUPER_CORE1_SUPPORT;
			sr->core0_v_disable_width_max = 4096;
			sr->core0_v_enable_width_max = 2048;
		} else if (is_meson_gxtvbb_cpu() ||
			   is_meson_txl_cpu() ||
			   is_meson_txlx_cpu() ||
			   is_meson_tl1_cpu() ||
			   is_meson_tm2_cpu()) {
			sr->sr_support |= SUPER_CORE0_SUPPORT;
			sr->sr_support |= SUPER_CORE1_SUPPORT;
			sr->core0_v_disable_width_max = 2048;
			sr->core0_v_enable_width_max = 1024;
			sr->core1_v_disable_width_max = 4096;
			sr->core1_v_enable_width_max = 2048;
		} else {
			sr->sr_support &= ~SUPER_CORE0_SUPPORT;
			sr->sr_support &= ~SUPER_CORE1_SUPPORT;
		}
	} else {
		if (p_amvideo->sr0_support == 1) {
			sr->sr_support |= SUPER_CORE0_SUPPORT;
			sr->core0_v_disable_width_max =
				p_amvideo->core_v_disable_width_max[0];
			sr->core0_v_enable_width_max =
				p_amvideo->core_v_enable_width_max[0];
		}
		if (p_amvideo->sr1_support == 1) {
			sr->sr_support |= SUPER_CORE1_SUPPORT;
			sr->core1_v_disable_width_max =
				p_amvideo->core_v_disable_width_max[1];
			sr->core1_v_enable_width_max =
				p_amvideo->core_v_enable_width_max[1];
		}
	}
	sr->supscl_path = p_amvideo->supscl_path;
	sr->core_support = get_sr_core_support(p_amvideo);
}

void int_vpu_delay_work(void)
{
	INIT_WORK(&vpu_delay_work, do_vpu_delay_work);
}

int init_conflict_reg_table(u32 *conflict_item)
{
	int vd_reg_cnt = 0;
	struct hw_vsr_safa_reg_s *vsr_reg;

	vsr_reg = &vd_layer[0].vsr_safa_reg;
	conflict_item[vd_reg_cnt++] = vsr_reg->safa_pps_dejaggy_ctrl;
	conflict_item[vd_reg_cnt++] = vsr_reg->safa_pps_dir_en_mode;
	conflict_item[vd_reg_cnt++] = vsr_reg->vpp_pi_en_mode;
	conflict_item[vd_reg_cnt++] = vsr_reg->vpp_pi_dict_num;
	conflict_item[vd_reg_cnt++] = vsr_reg->vpp_pi_win_ofst;
	conflict_item[vd_reg_cnt++] = vsr_reg->safa_pps_sr_422_en;
	if (video_is_meson_t6w_cpu())
		conflict_item[vd_reg_cnt++] = VPU_AXIRD_PATH_CTRL;
	else if (video_is_meson_s5_cpu())
		conflict_item[vd_reg_cnt++] = S5_SRSHARP1_NN_POST_TOP;

	return vd_reg_cnt;
}

int get_video_reg_table(u32 *check_item)
{
	int i;
	int vd_reg_cnt = 0;

	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(check_item,
			       &vd_vfcd_reg_t6w_array[i],
			       sizeof(struct hw_vfcd_reg_s));
			vd_reg_cnt += sizeof(struct hw_vfcd_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vfcd_reg_s) / sizeof(u32);
			memcpy(check_item,
			       &vd_mif_reg_t6w_array[i],
			       sizeof(struct hw_mif_reg_s));
			vd_reg_cnt += sizeof(struct hw_mif_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_mif_reg_s) / sizeof(u32);
			memcpy(check_item,
			       &fg_reg_t6w_array[i],
			       sizeof(struct hw_fg_reg_s));
			vd_reg_cnt += sizeof(struct hw_fg_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_fg_reg_s) / sizeof(u32);
			memcpy(check_item,
			       &pps_reg_t7_array[i],
			       sizeof(struct hw_pps_reg_s));
			vd_reg_cnt += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			memcpy(check_item,
			       &vpp_blend_reg_t7_array[i],
			       sizeof(struct hw_vpp_blend_reg_s));
			vd_reg_cnt += sizeof(struct hw_vpp_blend_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vpp_blend_reg_s) / sizeof(u32);
			if ((video_is_meson_t6w_cpu() ||
				video_is_meson_t6x_cpu() ||
				video_is_meson_a9_cpu()) && i == 0) {
				memcpy(check_item,
					&vsr_safa_reg_t6w,
					sizeof(struct hw_vsr_safa_reg_s));
				vd_reg_cnt += sizeof(struct hw_vsr_safa_reg_s) / sizeof(u32);
				check_item += sizeof(struct hw_vsr_safa_reg_s) / sizeof(u32);
				memcpy(check_item,
					&vsr_safa_nonlinear_reg_t6w,
					sizeof(struct hw_vsr_safa_nonlinear_reg_s));
				vd_reg_cnt += sizeof(struct hw_vsr_safa_nonlinear_reg_s) /
							sizeof(u32);
				check_item += sizeof(struct hw_vsr_safa_nonlinear_reg_s) /
							sizeof(u32);
			}
		}
		if (cur_dev->inline_aisr_support) {
			if (video_is_meson_t6w_cpu()) {
				memcpy(check_item,
						&t6w_aisr_demo_reg,
						sizeof(struct hw_aisr_demo_reg_s));
			} else if (video_is_meson_t6x_cpu()) {
				memcpy(check_item,
						&t6x_aisr_demo_reg,
						sizeof(struct hw_aisr_demo_reg_s));
			}
			vd_reg_cnt += sizeof(struct hw_aisr_demo_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_aisr_demo_reg_s) / sizeof(u32);
		}
	} else if (cur_dev->display_module == T7_DISPLAY_MODULE ||
		video_is_meson_sc2_cpu() ||
			video_is_meson_s4_cpu() ||
			video_is_meson_s1a_cpu() ||
			video_is_meson_s7_cpu() ||
			video_is_meson_s7d_cpu() ||
			video_is_meson_s6_cpu()) {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(check_item, &vd_layer[i].vd_afbc_reg,
					sizeof(struct hw_afbc_reg_s));
			vd_reg_cnt += sizeof(struct hw_afbc_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_afbc_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].vd_mif_reg,
					sizeof(struct hw_vd_reg_s));
			vd_reg_cnt += sizeof(struct hw_vd_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vd_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].vd_mif_linear_reg,
					sizeof(struct hw_vd_linear_reg_s));
			vd_reg_cnt += sizeof(struct hw_vd_linear_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vd_linear_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].fg_reg,
					sizeof(struct hw_fg_reg_s));
			vd_reg_cnt += sizeof(struct hw_fg_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_fg_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].pps_reg,
					sizeof(struct hw_pps_reg_s));
			vd_reg_cnt += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].vpp_blend_reg,
					sizeof(struct hw_vpp_blend_reg_s));
			vd_reg_cnt += sizeof(struct hw_vpp_blend_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vpp_blend_reg_s) / sizeof(u32);
			if (i == 0 &&
				(video_is_meson_s7d_cpu() ||
				video_is_meson_s6_cpu() ||
				video_is_meson_t6d_cpu() ||
				video_is_meson_a9_cpu())) {
				memcpy(check_item, &vd_layer[i].vsr_safa_reg,
					sizeof(struct hw_vsr_safa_reg_s));
				vd_reg_cnt += sizeof(struct hw_vsr_safa_reg_s) / sizeof(u32);
				check_item += sizeof(struct hw_vsr_safa_reg_s) / sizeof(u32);
				memcpy(check_item, &vd_layer[i].vsr_safa_nonlinear_reg,
					sizeof(struct hw_vsr_safa_nonlinear_reg_s));
				vd_reg_cnt +=
					sizeof(struct hw_vsr_safa_nonlinear_reg_s) / sizeof(u32);
				check_item +=
					sizeof(struct hw_vsr_safa_nonlinear_reg_s) / sizeof(u32);
			}
		}
		if (cur_dev->aisr_support) {
			memcpy(check_item, &cur_dev->aisr_pps_reg,
					sizeof(struct hw_pps_reg_s));
			vd_reg_cnt += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_pps_reg_s) / sizeof(u32);
		}
	} else if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(check_item, &vd_layer[i].vd_mif_reg,
					sizeof(struct hw_vd_reg_s));
			vd_reg_cnt += sizeof(struct hw_vd_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vd_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].vd_mif_linear_reg,
					sizeof(struct hw_vd_linear_reg_s));
			vd_reg_cnt += sizeof(struct hw_vd_linear_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vd_linear_reg_s) / sizeof(u32);
		}
	} else {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(check_item, &vd_layer[i].vd_afbc_reg,
					sizeof(struct hw_afbc_reg_s));
			vd_reg_cnt += sizeof(struct hw_afbc_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_afbc_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].vd_mif_reg,
					sizeof(struct hw_vd_reg_s));
			vd_reg_cnt += sizeof(struct hw_vd_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vd_reg_s) / sizeof(u32);
			if (is_meson_tm2_revb()) {
				memcpy(check_item, &vd_layer[i].fg_reg,
						sizeof(struct hw_fg_reg_s));
				vd_reg_cnt += sizeof(struct hw_fg_reg_s) / sizeof(u32);
				check_item += sizeof(struct hw_fg_reg_s) / sizeof(u32);
			}
			memcpy(check_item, &vd_layer[i].pps_reg,
				sizeof(struct hw_pps_reg_s));
			vd_reg_cnt += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_pps_reg_s) / sizeof(u32);
			memcpy(check_item, &vd_layer[i].vpp_blend_reg,
					sizeof(struct hw_vpp_blend_reg_s));
			vd_reg_cnt += sizeof(struct hw_vpp_blend_reg_s) / sizeof(u32);
			check_item += sizeof(struct hw_vpp_blend_reg_s) / sizeof(u32);
		}
	}
	if (cur_dev->display_module == T7_DISPLAY_MODULE) {
		memcpy(check_item, &venc_regs[0],
				sizeof(struct vpu_venc_regs_s) * VPP_NUM);
		vd_reg_cnt += (sizeof(struct vpu_venc_regs_s) * VPP_NUM) / sizeof(u32);
		check_item += (sizeof(struct vpu_venc_regs_s) * VPP_NUM) / sizeof(u32);
	}
	return vd_reg_cnt;
}
int video_early_init(struct amvideo_device_data_s *p_amvideo)
{
	int r = 0;
	u8 i = 0, j = 0;

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
		legacy_vpp = false;

	/* check super scaler support status */
	vpp_sr_init(p_amvideo);
	/* adaptive config bypass ratio */
	vpp_bypass_ratio_config();

	memset(vd_layer, 0, sizeof(vd_layer));
	memset(vd_layer_vpp, 0, sizeof(vd_layer_vpp));
	for (i = 0; i < MAX_VD_LAYER; i++) {
		vd_layer[i].layer_id = i;
		vd_layer[i].cur_canvas_id = 0;
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		vd_layer[i].next_canvas_id = 1;
#endif
		/* vd_layer[i].global_output = 1; */
		vd_layer[i].keep_frame_id = 0xff;
		vd_layer[i].disable_video = VIDEO_DISABLE_FORNEXT;
		vd_layer[i].vpp_index = VPP0;
		vd_layer[i].last_di_instance = -1;

		/* clip config */
		vd_layer[i].clip_setting.id = i;
		vd_layer[i].clip_setting.misc_reg_offt = cur_dev->vpp_off;
		vd_layer[i].clip_setting.clip_max = 0x3fffffff;
		vd_layer[i].clip_setting.clip_min = 0;
		vd_layer[i].clip_setting.clip_done = true;
		atomic_set(&vd_layer[i].disable_plink_done, 0);
		atomic_set(&vd_layer[i].disable_frc_link_done, 0);

		vpp_disp_info_init(&glayer_info[i], i);
		memset(&gpic_info[i], 0, sizeof(struct vframe_pic_mode_s));
		glayer_info[i].wide_mode = 1;
		glayer_info[i].zorder = reference_zorder - MAX_VD_LAYER + i;
		glayer_info[i].cur_sel_port = i;
		glayer_info[i].last_sel_port = i;
		glayer_info[i].display_path_id = VFM_PATH_DEF;
		glayer_info[i].need_no_compress = false;
		glayer_info[i].afbc_support = 0;
		if (p_amvideo->layer_support[i] == 0) {
			glayer_info[i].afbc_support = false;
			glayer_info[i].pps_support = false;
			glayer_info[i].dv_support = false;
			glayer_info[i].fgrain_support = false;
			glayer_info[i].fgrain_enable = false;
			glayer_info[i].alpha_support = false;
			hscaler_8tap_enable[i] = false;
			pre_scaler[i].pre_hscaler_ntap_enable = false;
			pre_scaler[i].pre_vscaler_ntap_enable = false;
			pre_scaler[i].pre_hscaler_ntap_set = 0xff;
			pre_scaler[i].pre_vscaler_ntap_set = 0xff;
			continue;
		}
		if (legacy_vpp) {
			glayer_info[i].afbc_support = true;
			glayer_info[i].pps_support =
				(i == 0) ? true : false;
		} else if (is_meson_tl1_cpu()) {
			glayer_info[i].afbc_support =
				(i == 0) ? true : false;
			glayer_info[i].pps_support =
				(i == 0) ? true : false;
			/* force bypass dolby for TL1/T5, no dolby function */
			p_amvideo->dv_support = 0;
		} else if (is_meson_tm2_cpu()) {
			glayer_info[i].afbc_support =
				(i == 0) ? true : false;
			glayer_info[i].pps_support = true;
		} else if (is_meson_g12a_cpu() ||
			is_meson_g12b_cpu() ||
			is_meson_sm1_cpu()) {
			glayer_info[i].afbc_support = true;
			glayer_info[i].pps_support = true;
		} else {
			/* after tm2 revb */
			glayer_info[i].afbc_support =
				p_amvideo->afbc_support[i];
			glayer_info[i].pps_support =
				p_amvideo->pps_support[i];
		}
		if ((video_is_meson_s7d_cpu() ||
			 video_is_meson_s6_cpu() ||
			 video_is_meson_t6d_cpu() ||
			 video_is_meson_t6w_cpu() ||
			 video_is_meson_t6x_cpu() ||
			 video_is_meson_a9_cpu()) && i == 0)
			glayer_info[i].vsr_safa_support =
				p_amvideo->dev_property.vd1_vsr_safa_support;
		if (p_amvideo->dv_support)
			glayer_info[i].dv_support = true;
		else
			glayer_info[i].dv_support = false;
		if (p_amvideo->fgrain_support[i]) {
			glayer_info[i].fgrain_support = true;
			glayer_info[i].fgrain_enable = true;
		} else {
			glayer_info[i].fgrain_support = false;
			glayer_info[i].fgrain_enable = false;
		}
		vd_layer[i].layer_support = p_amvideo->layer_support[i];
		glayer_info[i].layer_support = p_amvideo->layer_support[i];
		glayer_info[i].alpha_support = p_amvideo->alpha_support[i];
		hscaler_8tap_enable[i] = has_hscaler_8tap(i);
		vd_layer[i].hscaler_8tap_enable_save = hscaler_8tap_enable[i];
		pre_scaler[i].force_pre_scaler = 0;
		pre_scaler[i].pre_hscaler_ntap_enable =
			has_pre_hscaler_ntap(i);
		pre_scaler[i].pre_vscaler_ntap_enable =
			has_pre_vscaler_ntap(i);
		pre_scaler[i].pre_hscaler_ntap_set = 0xff;
		pre_scaler[i].pre_vscaler_ntap_set = 0xff;
		pre_scaler[i].pre_hscaler_ntap = PRE_HSCALER_4TAP;
		if (has_pre_vscaler_ntap(i))
			pre_scaler[i].pre_vscaler_ntap = PRE_VSCALER_4TAP;
		else
			pre_scaler[i].pre_vscaler_ntap = PRE_VSCALER_2TAP;
		if (glayer_info[i].vsr_safa_support) {
			pre_scaler[i].pre_hscaler_ntap = PRE_HSCALER_2TAP;
			pre_scaler[i].pre_vscaler_ntap = PRE_VSCALER_2TAP;
		}
		pre_scaler[i].pre_hscaler_rate = 1;
		pre_scaler[i].pre_vscaler_rate = 1;
		pre_scaler[i].pre_hscaler_coef_set = 0;
		pre_scaler[i].pre_vscaler_coef_set = 0;
		if (p_amvideo->src_width_max[i] != 0xff)
			glayer_info[i].src_width_max =
				p_amvideo->src_width_max[i];
		else
			glayer_info[i].src_width_max = 4096;
		if (p_amvideo->src_height_max[i] != 0xff)
			glayer_info[i].src_height_max =
				p_amvideo->src_height_max[i];
		else
			glayer_info[i].src_height_max = 2160;
		glayer_info[i].afd_enable = false;
	}

	/* only enable vd1 as default */
	vd_layer[0].global_output = 1;
	vd_layer[0].misc_reg_offt = 0 + cur_dev->vpp_off;
	vd_layer[1].misc_reg_offt = 0 + cur_dev->vpp_off;
	vd_layer[2].misc_reg_offt = 0 + cur_dev->vpp_off;
	vd_layer[0].dummy_alpha = 0x7fffffff;
	cur_dev->has_vpp1 = p_amvideo->has_vpp1;
	cur_dev->has_vpp2 = p_amvideo->has_vpp2;
	cur_dev->sr0_support = p_amvideo->sr0_support;
	cur_dev->sr1_support = p_amvideo->sr1_support;
	cur_dev->inline_aisr_support = p_amvideo->inline_aisr_support;
	cur_dev->is_tv_panel = p_amvideo->is_tv_panel;
	cur_dev->mif_linear = p_amvideo->mif_linear;
	cur_dev->display_module = p_amvideo->display_module;
	cur_dev->max_vd_layers = p_amvideo->max_vd_layers;
	cur_dev->share_afbc_with_di = p_amvideo->share_afbc_with_di;
	cur_dev->has_2ppc_support = p_amvideo->has_2ppc_support;
	cur_dev->vd2_independ_blend_ctrl =
		p_amvideo->dev_property.vd2_independ_blend_ctrl;
	cur_dev->aisr_support = p_amvideo->dev_property.aisr_support;
	cur_dev->di_hf_y_reverse = p_amvideo->dev_property.di_hf_y_reverse;
	cur_dev->sr_in_size = p_amvideo->dev_property.sr_in_size;
	cur_dev->mosaic_support = p_amvideo->dev_property.mosaic_support;
	cur_dev->prevsync_support = p_amvideo->dev_property.prevsync_support;
	cur_dev->vd1_vsr_safa_support =
		p_amvideo->dev_property.vd1_vsr_safa_support;
	cur_dev->frm2fld_support =
		p_amvideo->dev_property.frm2fld_support;
	cur_dev->dejaggy_support = p_amvideo->dev_property.dejaggy_support;
	cur_dev->vsr_nonlinear_support = p_amvideo->dev_property.vsr_nonlinear_support;
	cur_dev->vsf_mode_support =
		p_amvideo->dev_property.vsf_mode_support;
	cur_dev->yuv_sharpen_support = p_amvideo->dev_property.yuv_sharpen_support;
	cur_dev->display_device_cnt = p_amvideo->display_device_cnt;
	cur_dev->latch_enable = p_amvideo->latch_enable;
	if (cur_dev->aisr_support)
		cur_dev->pps_auto_calc = 1;
	if (cur_dev->display_module == T6W_DISPLAY_MODULE) {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(&vd_layer[i].vd_hw_vfcd_reg,
			       &vd_vfcd_reg_t6w_array[i],
			       sizeof(struct hw_vfcd_reg_s));
			memcpy(&vd_layer[i].vd_hw_mif_reg,
			       &vd_mif_reg_t6w_array[i],
			       sizeof(struct hw_mif_reg_s));
			memcpy(&vd_layer[i].fg_reg,
			       &fg_reg_t6w_array[i],
			       sizeof(struct hw_fg_reg_s));
			if (video_is_meson_t6x_cpu())
				memcpy(&vd_layer[i].pps_reg,
				       &pps_reg_t6x_array[i],
				       sizeof(struct hw_pps_reg_s));
			else
				memcpy(&vd_layer[i].pps_reg,
				       &pps_reg_t7_array[i],
				       sizeof(struct hw_pps_reg_s));
			memcpy(&vd_layer[i].vpp_blend_reg,
			       &vpp_blend_reg_t7_array[i],
			       sizeof(struct hw_vpp_blend_reg_s));
			if ((video_is_meson_t6w_cpu() ||
				video_is_meson_t6x_cpu()) && i == 0) {
				memcpy(&vd_layer[i].vsr_safa_reg,
					&vsr_safa_reg_t6w,
					sizeof(struct hw_vsr_safa_reg_s));
				memcpy(&vd_layer[i].vsr_safa_nonlinear_reg,
					&vsr_safa_nonlinear_reg_t6w,
					sizeof(struct hw_vsr_safa_nonlinear_reg_s));
			}
		}
		if (cur_dev->inline_aisr_support) {
			if (video_is_meson_t6w_cpu()) {
				memcpy(&cur_dev->aisr_demo_mode_reg,
						&t6w_aisr_demo_reg,
						sizeof(struct hw_aisr_demo_reg_s));
			} else if (video_is_meson_t6x_cpu()) {
				memcpy(&cur_dev->aisr_demo_mode_reg,
						&t6x_aisr_demo_reg,
						sizeof(struct hw_aisr_demo_reg_s));
			}
		}
		if (cur_dev->mosaic_support) {
			for (i = 0; i < SLICE_NUM; i++) {
				memcpy(&g_mosaic_frame[i].reg.vd_hw_vfcd_reg,
				       &mosaic_vd_vfcd_reg_t6w_array[i],
				       sizeof(struct hw_vfcd_reg_s));
				memcpy(&g_mosaic_frame[i].reg.vd_hw_mif_reg,
				       &mosaic_vd_mif_reg_t6w_array[i],
				       sizeof(struct hw_mif_reg_s));
				memcpy(&g_mosaic_frame[i].reg.fg_reg,
				       &fg_reg_t6x_array[i],
				       sizeof(struct hw_fg_reg_s));
				memcpy(&g_mosaic_frame[i].reg.pps_reg,
					       &mosaic_pps_reg_t6x_array[i],
					       sizeof(struct hw_pps_reg_s));
				memcpy(&g_mosaic_frame[i].reg.vpp_blend_reg,
				       &mosaic_vpp_blend_reg_t6x_array[i],
				       sizeof(struct hw_vpp_blend_reg_s));
			}
		}
	} else if (cur_dev->display_module == T7_DISPLAY_MODULE) {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(&vd_layer[i].vd_afbc_reg,
			       &vd_afbc_reg_t7_array[i],
			       sizeof(struct hw_afbc_reg_s));
			memcpy(&vd_layer[i].vd_mif_reg,
			       &vd_mif_reg_t7_array[i],
			       sizeof(struct hw_vd_reg_s));
			memcpy(&vd_layer[i].vd_mif_linear_reg,
			      &vd_mif_linear_reg_t7_array[i],
			      sizeof(struct hw_vd_linear_reg_s));
			memcpy(&vd_layer[i].fg_reg,
			       &fg_reg_t7_array[i],
			       sizeof(struct hw_fg_reg_s));
			memcpy(&vd_layer[i].pps_reg,
			       &pps_reg_t7_array[i],
			       sizeof(struct hw_pps_reg_s));
			memcpy(&vd_layer[i].vpp_blend_reg,
			       &vpp_blend_reg_t7_array[i],
			       sizeof(struct hw_vpp_blend_reg_s));
			if (i == 0 && video_is_meson_t6d_cpu()) {
				memcpy(&vd_layer[i].vsr_safa_reg,
					&vsr_safa_reg_t6d,
					sizeof(struct hw_vsr_safa_reg_s));
				memcpy(&vd_layer[i].vsr_safa_nonlinear_reg,
					&vsr_safa_nonlinear_reg,
					sizeof(struct hw_vsr_safa_nonlinear_reg_s));
			} else if (i == 0 && video_is_meson_a9_cpu()) {
				memcpy(&vd_layer[i].vsr_safa_reg,
					&vsr_safa_reg_t6w,
					sizeof(struct hw_vsr_safa_reg_s));
				memcpy(&vd_layer[i].vsr_safa_nonlinear_reg,
					&vsr_safa_nonlinear_reg_t6w,
					sizeof(struct hw_vsr_safa_nonlinear_reg_s));
			}
		}
		if (cur_dev->inline_aisr_support)
			memcpy(&cur_dev->aisr_demo_mode_reg,
					&t6w_aisr_demo_reg,
					sizeof(struct hw_aisr_demo_reg_s));
		if (cur_dev->aisr_support)
			memcpy(&cur_dev->aisr_pps_reg,
			       &pps_reg_t7_array[3],
			       sizeof(struct hw_pps_reg_s));
	} else if (cur_dev->display_module == C3_DISPLAY_MODULE) {
		if (video_is_meson_c3_cpu()) {
			for (i = 0; i < cur_dev->max_vd_layers; i++) {
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].vd_mif_reg,
					   &vd_mif_reg_c3_array[i],
					   sizeof(struct hw_vd_reg_s));
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].vd_mif_linear_reg,
					  &vd_mif_linear_reg_c3_array[i],
					  sizeof(struct hw_vd_linear_reg_s));
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].vd_csc_reg,
					  &vd_csc_c3_reg[i],
					  sizeof(struct hw_vd_csc_reg_s));
			}
			memcpy(&cur_dev->vout_blend_reg,
				  &vout_blend_c3_reg,
				  sizeof(struct hw_vout_blend_reg_s));
		} else if (video_is_meson_a4_cpu() ||
			video_is_meson_c5_cpu()) {
			for (i = 0; i < cur_dev->max_vd_layers; i++) {
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].vd_mif_reg,
					   &vd_mif_reg_a4_array[i],
					   sizeof(struct hw_vd_reg_s));
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].vd_mif_linear_reg,
					  &vd_mif_linear_reg_a4_array[i],
					  sizeof(struct hw_vd_linear_reg_s));
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].pps_reg,
					  &pps_reg_a4_array[i],
					  sizeof(struct hw_pps_reg_s));
				/*coverity[overrun-buffer-arg] copy size is same size*/
				memcpy(&vd_layer[i].vd_csc_reg,
					  &vd_csc_a4_reg[i],
					  sizeof(struct hw_vd_csc_reg_s));
			}
			memcpy(&cur_dev->vout_blend_reg,
				  &vout_blend_a4_reg,
				  sizeof(struct hw_vout_blend_reg_s));
		}
	} else if (video_is_meson_sc2_cpu() ||
			video_is_meson_s4_cpu() ||
			video_is_meson_s1a_cpu() ||
			video_is_meson_s7_cpu() ||
			video_is_meson_s7d_cpu() ||
			video_is_meson_s6_cpu()) {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			if (video_is_meson_s6_cpu())
				memcpy(&vd_layer[i].vd_afbc_reg,
			       &vd_afbc_reg_t7_array[i],
			       sizeof(struct hw_afbc_reg_s));
			else
				memcpy(&vd_layer[i].vd_afbc_reg,
			       &vd_afbc_reg_sc2_array[i],
			       sizeof(struct hw_afbc_reg_s));
			memcpy(&vd_layer[i].vd_mif_reg,
			       &vd_mif_reg_sc2_array[i],
			       sizeof(struct hw_vd_reg_s));
			if (video_is_meson_s7_cpu() ||
				video_is_meson_s7d_cpu() ||
				video_is_meson_s6_cpu())
				memcpy(&vd_layer[i].vd_mif_linear_reg,
				      &vd_mif_linear_reg_t7_array[i],
				      sizeof(struct hw_vd_linear_reg_s));
			memcpy(&vd_layer[i].fg_reg,
			       &fg_reg_sc2_array[i],
			       sizeof(struct hw_fg_reg_s));
			if (video_is_meson_s4_cpu() ||
			video_is_meson_s1a_cpu() ||
			video_is_meson_s7_cpu() ||
			video_is_meson_s7d_cpu() ||
			video_is_meson_s6_cpu())
				memcpy(&vd_layer[i].pps_reg,
				       &pps_reg_array_t5d[i],
				       sizeof(struct hw_pps_reg_s));
			else
				memcpy(&vd_layer[i].pps_reg,
				       &pps_reg_array[i],
				       sizeof(struct hw_pps_reg_s));
			if (i == 0 && video_is_meson_s7d_cpu())
				memcpy(&vd_layer[i].vsr_safa_reg,
					&vsr_safa_reg,
					sizeof(struct hw_vsr_safa_reg_s));
			if (i == 0 && video_is_meson_s6_cpu())
				memcpy(&vd_layer[i].vsr_safa_reg,
					&s6_vsr_safa_reg,
					sizeof(struct hw_vsr_safa_reg_s));
			memcpy(&vd_layer[i].vpp_blend_reg,
			       &vpp_blend_reg_array[i],
			       sizeof(struct hw_vpp_blend_reg_s));
		}
		if (cur_dev->inline_aisr_support)
			memcpy(&cur_dev->aisr_demo_mode_reg,
					&s7d_aisr_demo_reg,
					sizeof(struct hw_aisr_demo_reg_s));
	} else {
		for (i = 0; i < cur_dev->max_vd_layers; i++) {
			memcpy(&vd_layer[i].vd_afbc_reg,
			       &vd_afbc_reg_array[i],
			       sizeof(struct hw_afbc_reg_s));
			if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A)) {
				memcpy(&vd_layer[i].vd_mif_reg,
				       &vd_mif_reg_g12_array[i],
				       sizeof(struct hw_vd_reg_s));
				if (is_meson_tm2_revb()) {
					memcpy(&vd_layer[i].fg_reg,
					       &fg_reg_g12_array[i],
					       sizeof(struct hw_fg_reg_s));
				}
			} else {
				memcpy(&vd_layer[i].vd_mif_reg,
				       &vd_mif_reg_legacy_array[i],
				       sizeof(struct hw_vd_reg_s));
			}
			if (video_is_meson_t5d_cpu() || video_is_meson_txhd2_cpu())
				memcpy(&vd_layer[i].pps_reg,
				       &pps_reg_array_t5d[i],
				       sizeof(struct hw_pps_reg_s));
			else
				memcpy(&vd_layer[i].pps_reg,
				       &pps_reg_array[i],
				       sizeof(struct hw_pps_reg_s));
			memcpy(&vd_layer[i].vpp_blend_reg,
			       &vpp_blend_reg_array[i],
			       sizeof(struct hw_vpp_blend_reg_s));
		}
	}
	if (cur_dev->display_module == T7_DISPLAY_MODULE) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_T3X)) {
			memcpy(&venc_regs[0], &venc_regs_t3x[0],
				sizeof(struct vpu_venc_regs_s) * VPP_NUM);
		} else {
			memcpy(&venc_regs[0], &venc_regs_t7[0],
				sizeof(struct vpu_venc_regs_s) * VPP_NUM);
		}
	}
	status_save_reg_array_init();
	vd_layer[0].layer_alpha = 0x100;

	/* g12a has no alpha overflow check in hardware */
	vd_layer[1].layer_alpha = legacy_vpp ? 0x1ff : 0x100;
	vd_layer[2].layer_alpha = legacy_vpp ? 0x1ff : 0x100;
	for (i = 0; i < MAX_VD_LAYER; i++)
		layer_alpha_save[i] = vd_layer[i].layer_alpha;
	vpp_ofifo_size = p_amvideo->ofifo_size;
	memcpy(conv_lbuf_len, p_amvideo->afbc_conv_lbuf_len,
	       sizeof(u32) * MAX_VD_LAYER);

#ifdef CONFIG_AMLOGIC_VPU
	if (cur_dev->display_module != C3_DISPLAY_MODULE)
		int_vpu_delay_work();
#endif

	init_layer_canvas(&vd_layer[0], LAYER1_CANVAS_BASE_INDEX);
	init_layer_canvas(&vd_layer[1], LAYER2_CANVAS_BASE_INDEX);
	init_layer_canvas(&vd_layer[2], LAYER3_CANVAS_BASE_INDEX);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	init_vd_proc_amdv_info();
	init_vd_proc_amvecm_info();
#endif
	/* vd_layer_vpp is for multiple vpp */
	memcpy(&vd_layer_vpp[0], &vd_layer[1], sizeof(struct video_layer_s));
	memcpy(&vd_layer_vpp[1], &vd_layer[2], sizeof(struct video_layer_s));
	for (i = 0; i < 2; i++) {
		vd_layer_vpp[i].cur_canvas_id = 0;
#ifdef CONFIG_AMLOGIC_MEDIA_VSYNC_RDMA
		vd_layer_vpp[i].next_canvas_id = 1;
#endif
		/* vd_layer[i].global_output = 1; */
		vd_layer_vpp[i].keep_frame_id = 0xff;
		vd_layer_vpp[i].disable_video = VIDEO_DISABLE_FORNEXT;
		vd_layer_vpp[i].vpp_index = VPP0;
		vd_layer_vpp[i].global_output = 1;
	}
	if (cur_dev->pre_vsync_enable)
		vd_layer[0].vpp_index = PRE_VSYNC;
	if (cur_dev->vd1_vsr_safa_support)
		vsr_top_en = true;
	lcevc_en = true;
	lcevc_ctrl = 1;
	video_lcevc.alpha = 0x80;
	for (i = 0; i < 4; i++) {
		for (j = 0; j < 4; j++) {
			pic_axis_get[i][j] = PIC_AXIS_INVALID;
			pic_axis_set[i][j] = PIC_AXIS_INVALID;
		}
	}
	return r;
}

void video_resume_hw_recovery(bool restore_vpu_sec)
{
	if (cur_dev->display_module == S5_DISPLAY_MODULE)
		_video_hw_init_s5();
	else
		_video_hw_init();
	if (restore_vpu_sec)
		vpp_probe_en_set(1);
	vd_layer[0].property_changed = true;
	vd_layer[1].property_changed = true;
	vd_layer[2].property_changed = true;
	vd_layer_vpp[0].property_changed = true;
	vd_layer_vpp[1].property_changed = true;
	if (output_mute_status == VIDEO_MUTE_ON_VPP)
		mute_output_vcbus();
	if (video_mute_status[0] == VIDEO_MUTE_ON_VPP)
		mute_video_vcbus();
	force_vpp_blend_update = true;
}

int video_late_uninit(void)
{
	int i;

	for (i = 0; i < MAX_VD_LAYER; i++)
		fgrain_uninit(i);
	return 0;
}

struct video_module_debug_s debug_video_hw[10] = {
	{"g_mosaic_mode", &g_mosaic_mode, 1, 0},
	{"vpp_hold_line", vpp_hold_line, VPP_MAX, 0},
	{"bypass_cm", &bypass_cm, 1, 0},
	{"reference_zorder", &reference_zorder, 1, 0},
	{"cur_vf_flag", cur_vf_flag, MAX_VPP_NUM, 1},
	{"debug_flag_3d", &debug_flag_3d, 1, 0},
	{"vd1_matrix", &vd1_matrix, 1, 0},
	{"debug_common_flag", &debug_common_flag, 1, 0},
	{"aisr_size_threshold", &aisr_size_threshold, 1, 0},
	{"bypass_mute", &bypass_mute, 1, 0},
};
