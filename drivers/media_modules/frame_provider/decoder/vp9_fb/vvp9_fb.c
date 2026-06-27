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


#define DEBUG
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/interrupt.h>
#include <linux/semaphore.h>
#include <linux/delay.h>
#include <linux/timer.h>
#include <linux/kfifo.h>
#include <linux/kthread.h>
#include <linux/completion.h>
#include <linux/spinlock.h>
#include <linux/platform_device.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/utils/amstream.h>
#include <linux/amlogic/media/utils/vformat.h>
#include <linux/amlogic/media/frame_sync/ptsserv.h>
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/dma-mapping.h>
#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
#include <linux/dma-map-ops.h>
#else
#include <linux/dma-contiguous.h>
#endif
#include <linux/slab.h>
//#include <linux/amlogic/tee.h>
#include <uapi/linux/tee.h>
#include <linux/sched/clock.h>
#include "../../../stream_input/amports/amports_priv.h"
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include "../utils/decoder_mmu_box.h"
#include "../utils/decoder_bmmu_box.h"

#define MEM_NAME "codec_vp9"
#include "../utils/vdec.h"
#include "../utils/amvdec.h"
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
#include "../utils/vdec_profile.h"
#endif

#include <linux/amlogic/media/video_sink/video.h>
#include <linux/amlogic/media/codec_mm/configs.h>
#include "../utils/config_parser.h"
#include "../utils/firmware.h"
#include "../../../common/chips/decoder_cpu_ver_info.h"
#include "../utils/vdec_v4l2_buffer_ops.h"
#include <media/v4l2-mem2mem.h>
#include "../utils/vdec_feature.h"
#include "../utils/decoder_dma_alloc.h"

#define MIX_STREAM_SUPPORT

#define OW_TRIPLE_WRITE
#define P010_ENABLE

#include "vvp9.h"

#define VP9_10B_MMU_DW
/*#define SUPPORT_FB_DECODING*/
/*#define FB_DECODING_TEST_SCHEDULE*/

#define CO_MV_COMPRESS
#define HW_MASK_FRONT    0x1
#define HW_MASK_BACK     0x2

#ifdef NEW_FRONT_BACK_CODE
#define DYN_CACHE
#define LPF_OCT2017
#define MAP_8K
#define PRINT_HEVC_DATA_PATH_MONITOR
#define VP9_10B_HED_FB
#ifdef VP9_10B_HED_FB
#define HED_FB
#endif
#endif

#define LARGE_INSTRUCTION_SPACE_SUPORT
/*
 *#ifdef NEW_FRONT_BACK_CODE
 *#define HEVCD_MPP_DECOMP_AXIURG_CTL                0x34c7
 *
 *#define VP9D_MPP_REFINFO_TBL_ACCCONFIG_DBE1			0x3942
 *#define VP9D_MPP_REFINFO_DATA_DBE1					0x3943
 *#define VP9D_MPP_REF_SCALE_ENBL_DBE1				0x3941
 *#endif
 *
 */
#define VP9_10B_DEC_IDLE                           0
#define VP9_10B_DEC_FRAME_HEADER                   1
#define VP9_10B_DEC_SLICE_SEGMENT                  2
#define VP9_10B_DECODE_SLICE                     5
#define VP9_10B_DISCARD_NAL                  6
#define VP9_DUMP_LMEM                7
#define HEVC_DECPIC_DATA_DONE            0xa
#define HEVC_DECPIC_DATA_ERROR            0xb
#define HEVC_NAL_DECODE_DONE            0xe
#define HEVC_DECODE_BUFEMPTY        0x20
#define HEVC_DECODE_TIMEOUT         0x21
#define HEVC_SEARCH_BUFEMPTY        0x22
#define HEVC_DECODE_OVER_SIZE       0x23
#define HEVC_S2_DECODING_DONE       0x50
#define VP9_HEAD_PARSER_DONE            0xf0
#define VP9_HEAD_SEARCH_DONE          0xf1
#define VP9_EOS                        0xf2
#define HEVC_ACTION_DONE                0xff

#define VF_POOL_SIZE        32

//#undef pr_info
//#define pr_info pr_cont

#define DECODE_MODE_SINGLE		((0x80 << 24) | 0)
#define DECODE_MODE_MULTI_STREAMBASE	((0x80 << 24) | 1)
#define DECODE_MODE_MULTI_FRAMEBASE	((0x80 << 24) | 2)
#define DECODE_MODE_SINGLE_LOW_LATENCY ((0x80 << 24) | 3)
#define DECODE_MODE_MULTI_FRAMEBASE_NOHEAD ((0x80 << 24) | 4)

#define  VP9_TRIGGER_FRAME_DONE		0x100
#define  VP9_TRIGGER_FRAME_ENABLE	0x200

#define MV_MEM_UNIT 0x240
/*---------------------------------------------------
 * Include "parser_cmd.h"
 *---------------------------------------------------
 */
#define PARSER_CMD_SKIP_CFG_0 0x0000090b

#define PARSER_CMD_SKIP_CFG_1 0x1b14140f

#define PARSER_CMD_SKIP_CFG_2 0x001b1910

#define PARSER_CMD_NUMBER 37

/*#define HEVC_PIC_STRUCT_SUPPORT*/
/* to remove, fix build error */

/*#define CODEC_MM_FLAGS_FOR_VDECODER  0*/

#define MULTI_INSTANCE_SUPPORT
#define SUPPORT_10BIT
/* #define ERROR_HANDLE_DEBUG */

#ifndef STAT_KTHREAD
#define STAT_KTHREAD 0x40
#endif

#ifdef MULTI_INSTANCE_SUPPORT
#define MULTI_DRIVER_NAME "ammvdec_vp9_fb"

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0)
static unsigned int max_decode_instance_num = MAX_INSTANCE_MUN;
#endif
static unsigned int decode_frame_count[MAX_INSTANCE_MUN];
static unsigned int display_frame_count[MAX_INSTANCE_MUN];
static unsigned int max_process_time[MAX_INSTANCE_MUN];
static unsigned int run_count[MAX_INSTANCE_MUN];
static unsigned int input_empty[MAX_INSTANCE_MUN];
static unsigned int not_run_ready[MAX_INSTANCE_MUN];

#ifdef NEW_FB_CODE
static unsigned int run_count_back[MAX_INSTANCE_MUN];
static unsigned int max_process_time_back[MAX_INSTANCE_MUN];
static unsigned int test_debug;
static unsigned int test_dbg;
static unsigned int test_schedule;
#endif

static u32 decode_timeout_val = 200;
#ifdef NEW_FB_CODE
static unsigned int decode_timeout_val_back = 200;
#endif

static int start_decode_buf_level = 0x8000;
static u32 work_buf_size;

static u32 force_pts_unstable;

static u32 mv_buf_dynamic_alloc;
static u32 debug_mask = 0xffffffff;

#ifdef NEW_FB_CODE
#define MAX_FB_IFBUF_NUM             16
static u32 fb_ifbuf_num = 3;
/*
	0: single core mode
	1: front_back_mode
	2: front_back_test_mode
*/
static u32 front_back_mode = 1;

#define EE_ASSIST_MBOX0_IRQ_REG    0x3f70
#define EE_ASSIST_MBOX0_CLR_REG    0x3f71
#define EE_ASSIST_MBOX0_MASK       0x3f72

static u32 fb_ucode_debug;
static u32 efficiency_mode = 1;
#endif

/* DOUBLE_WRITE_MODE is enabled only when NV21 8 bit output is needed */
/* double_write_mode:
 * 0, no double write;
 * 1, 1:1 ratio;
 * 2, (1/4):(1/4) ratio;
 * 3, (1/4):(1/4) ratio, with both compressed frame included
 * 4, (1/2):(1/2) ratio;
 * 8, (1/8):(1/8) ratio;
 * 0x10, double write only
 * 0x100, if > 1080p,use mode 4,else use mode 1;
 * 0x200, if > 1080p,use mode 2,else use mode 1;
 * 0x300, if > 720p, use mode 4, else use mode 1;
 * 0x10000, double write p010 enable
 */
static u32 double_write_mode;

/* triple_write_mode:
 * 0, no triple write;
 * 1, 1:1 ratio;
 * 2, (1/4):(1/4) ratio;
 * 3, (1/4):(1/4) ratio, with both compressed frame included
 * 4, (1/2):(1/2) ratio;
 * 5, (1/2):(1/2) ratio, with both compressed frame included
 * 8, (1/8):(1/8) ratio
 * 0x10000, triple write p010 enable
 */
static u32 triple_write_mode;

#define DRIVER_NAME "amvdec_vp9_fb"
#define DRIVER_HEADER_NAME "amvdec_vp9_header_fb"

#define PUT_INTERVAL        (HZ/100)
#define ERROR_SYSTEM_RESET_COUNT   200

#define PTS_NORMAL                0
#define PTS_NONE_REF_USE_DURATION 1

#define PTS_MODE_SWITCHING_THRESHOLD           3
#define PTS_MODE_SWITCHING_RECOVERY_THRESHOLD 3

#define DUR2PTS(x) ((x)*90/96)

struct VP9Decoder_s;
static int vvp9_vf_states(struct vframe_states *states, void *);
static struct vframe_s *vvp9_vf_peek(void *);
static struct vframe_s *vvp9_vf_get(void *);
static void vvp9_vf_put(struct vframe_s *, void *);
static int vvp9_event_cb(int type, void *data, void *private_data);

static int vvp9_stop(struct VP9Decoder_s *pbi);
#ifdef MULTI_INSTANCE_SUPPORT
static s32 vvp9_init(struct vdec_s *vdec);
#else
static s32 vvp9_init(struct VP9Decoder_s *pbi);
#endif
static void vvp9_prot_init(struct VP9Decoder_s *pbi, u32 mask);
static int vvp9_local_init(struct VP9Decoder_s *pbi);
static void vvp9_put_timer_func(struct timer_list *timer);
static void dump_data(struct VP9Decoder_s *pbi, int size);
static unsigned char get_data_check_sum
	(struct VP9Decoder_s *pbi, int size);
static void dump_pic_list(struct VP9Decoder_s *pbi);
static int vp9_alloc_mmu(
		struct VP9Decoder_s *pbi,
		int cur_buf_idx,
		int pic_width,
		int pic_height,
		unsigned short bit_depth,
		unsigned int *mmu_index_adr);
#ifdef VP9_10B_MMU_DW
int vp9_alloc_mmu_dw(
	struct VP9Decoder_s *pbi,
	int cur_buf_idx,
	int pic_width,
	int pic_height,
	unsigned short bit_depth,
	unsigned int *mmu_index_adr);
#endif
static int vp9_hw_ctx_restore(struct VP9Decoder_s *pbi);
static int compute_losless_comp_header_size(struct VP9Decoder_s *pbi, int width, int height);
static void mcrcc_perfcount_reset(struct VP9Decoder_s *pbi);
static void decomp_perfcount_reset(struct VP9Decoder_s *pbi);

static const char vvp9_dec_id[] = "vvp9-dev";

#define PROVIDER_NAME   "decoder.vp9"
#define MULTI_INSTANCE_PROVIDER_NAME    "vdec.vp9"

static const struct vframe_operations_s vvp9_vf_provider = {
	.peek = vvp9_vf_peek,
	.get = vvp9_vf_get,
	.put = vvp9_vf_put,
	.event_cb = vvp9_event_cb,
	.vf_states = vvp9_vf_states,
};

static struct vframe_provider_s vvp9_vf_prov;

static u32 bit_depth_luma;
static u32 bit_depth_chroma;
static u32 frame_width;
static u32 frame_height;
static u32 video_signal_type;

static u32 on_no_keyframe_skiped;

#define PROB_SIZE    (496 * 2 * 4)
#define PROB_BUF_SIZE    (0x5000)
#define COUNT_BUF_SIZE   (0x300 * 4 * 4)
/*compute_losless_comp_body_size(4096, 2304, 1) = 18874368(0x1200000)*/
#define MAX_FRAME_4K_NUM 0x1200
#define MAX_FRAME_8K_NUM 0x4800

#ifdef NEW_FRONT_BACK_CODE
#define HEVC_EFFICIENCY_MODE_BACK        HEVC_ASSIST_SCRATCH_V
#define HEVC_DEC_STATUS_DBE       HEVC_ASSIST_SCRATCH_W
#ifdef NEW_FRONT_BACK_CODE
#define PIC_DECODE_COUNT_DBE      HEVC_ASSIST_SCRATCH_X
#else
#define LMEM_DUMP_ADR_DBE         HEVC_ASSIST_SCRATCH_X
#endif
#define DEBUG_REG1_DBE                  HEVC_ASSIST_SCRATCH_Y
#define DEBUG_REG2_DBE                  HEVC_ASSIST_SCRATCH_Z

#define HEVC_BE_DECODE_DATA_DONE   0xb0

#define HEVC_DEC_IDLE  VP9_10B_DEC_IDLE

#endif

#ifdef SUPPORT_FB_DECODING
#define MAX_STAGE_PAGE_NUM 0x1200
#define STAGE_MMU_MAP_SIZE (MAX_STAGE_PAGE_NUM * 4)
#endif

#ifdef NEW_FB_CODE
#define REFS_PER_FRAME 3
#endif

static inline int div_r32(int64_t m, int n)
{
/*
 *return (int)(m/n)
 */
#ifndef CONFIG_ARM64
	int64_t qu = 0;
	qu = div_s64(m, n);
	return (int)qu;
#else
	return (int)(m/n);
#endif
}

/*USE_BUF_BLOCK*/
struct BUF_s {
	int index;
	unsigned int alloc_flag;
	/*buffer */
	unsigned int cma_page_count;
	unsigned long alloc_addr;
	unsigned long start_adr;
	unsigned int size;

	unsigned int free_start_adr;
	ulong v4l_ref_buf_addr;
	ulong	header_addr;
	u32 	header_size;
	u32	luma_size;
	ulong	chroma_addr;
	u32	chroma_size;
} /*BUF_t */;

struct MVBUF_s {
	unsigned long start_adr;
	unsigned int size;
	int used_flag;
} /*MVBUF_t */;

	/* #undef BUFMGR_ONLY to enable hardware configuration */

/*#define TEST_WR_PTR_INC*/
/*#define WR_PTR_INC_NUM 128*/
#define WR_PTR_INC_NUM 1

#define SIMULATION
#define DOS_PROJECT
#undef MEMORY_MAP_IN_REAL_CHIP

/*#undef DOS_PROJECT*/
/*#define MEMORY_MAP_IN_REAL_CHIP*/

/*#define BUFFER_MGR_ONLY*/
/*#define CONFIG_HEVC_CLK_FORCED_ON*/
/*#define ENABLE_SWAP_TEST*/
#define   MCRCC_ENABLE

#define VP9_LPF_LVL_UPDATE
/*#define DBG_LF_PRINT*/

#ifdef VP9_10B_NV21
#else
#define LOSLESS_COMPRESS_MODE
#endif

#define VP9_DEBUG_BUFMGR                   0x01
#define VP9_DEBUG_BUFMGR_MORE              0x02
#define VP9_DEBUG_BUFMGR_DETAIL            0x04
#define VP9_DEBUG_OUT_PTS                  0x10
#define VP9_DEBUG_SEND_PARAM_WITH_REG      0x100
#define VP9_DEBUG_MERGE                    0x200
#define VP9_DEBUG_DBG_LF_PRINT             0x400
#define VP9_DEBUG_REG                      0x800
#define VP9_DEBUG_2_STAGE                  0x1000
#define VP9_DEBUG_2_STAGE_MORE             0x2000
#define VP9_DEBUG_QOS_INFO                 0x4000
#define VP9_DEBUG_DIS_LOC_ERROR_PROC       0x10000
#define VP9_DEBUG_DIS_SYS_ERROR_PROC   0x20000
#define VP9_DEBUG_DUMP_PIC_LIST       0x40000
#define VP9_DEBUG_TRIG_SLICE_SEGMENT_PROC 0x80000
#define VP9_DEBUG_NO_TRIGGER_FRAME       0x100000
#define VP9_DEBUG_LOAD_UCODE_FROM_FILE   0x200000
#define VP9_DEBUG_FORCE_SEND_AGAIN       0x400000
#define VP9_DEBUG_DUMP_DATA              0x800000
#define VP9_DEBUG_CACHE                  0x1000000
#define VP9_DEBUG_CACHE_HIT_RATE         0x2000000
#define VP9_DEBUG_DUAL_CORE              0x4000000
#define IGNORE_PARAM_FROM_CONFIG         0x8000000
#ifdef MULTI_INSTANCE_SUPPORT
#define PRINT_FLAG_ERROR		0x0
#define PRINT_FLAG_V4L_DETAIL		0x10000000
#define PRINT_FLAG_VDEC_STATUS		0x20000000
#define PRINT_FLAG_VDEC_DETAIL		0x40000000
#define PRINT_FLAG_VDEC_DATA		0x80000000
#endif
static u32 force_bufspec;
static u32 debug;
static bool is_reset;
/*for debug*/
/*
	udebug_flag:
	bit 0, enable ucode print
	bit 1, enable ucode detail print
	bit [31:16] not 0, pos to dump lmem
		bit 2, pop bits to lmem
		bit [11:8], pre-pop bits for alignment (when bit 2 is 1)
*/
static u32 udebug_flag;
/*
	when udebug_flag[1:0] is not 0
	udebug_pause_pos not 0,
		pause position
*/
static u32 udebug_pause_pos;
/*
	when udebug_flag[1:0] is not 0
	and udebug_pause_pos is not 0,
		pause only when DEBUG_REG2 is equal to this val
*/
static u32 udebug_pause_val;

static u32 udebug_pause_decode_idx;

static u32 without_display_mode;

static u32 v4l_bitstream_id_enable = 1;

/*
 *[3:0] 0: default use config from omx.
 *      1: force enable fence.
 *      2: disable fence.
 *[7:4] 0: fence use for driver.
 *      1: fence fd use for app.
 */
static u32 force_config_fence;
static u32 save_buffer = 1;
#define DEBUG_REG
#ifdef DEBUG_REG
void WRITE_VREG_DBG2(unsigned int adr, unsigned int val)
{
	if (debug & VP9_DEBUG_REG)
		pr_info("%s(%x, %x)\n", __func__, adr, val);
	if (adr != 0)
		WRITE_VREG(adr, val);
}

#undef WRITE_VREG
#define WRITE_VREG WRITE_VREG_DBG2
#endif

#define FRAME_CNT_WINDOW_SIZE 59
#define RATE_CORRECTION_THRESHOLD 5
/**************************************************

VP9 buffer management start

***************************************************/
#define MMU_COMPRESS_HEADER_SIZE_1080P  0x10000
#define MMU_COMPRESS_HEADER_SIZE_4K  0x48000
#define MMU_COMPRESS_HEADER_SIZE_8K  0x120000

//#define MMU_COMPRESS_HEADER_SIZE  0x48000
//#define MMU_COMPRESS_HEADER_SIZE_DW  0x48000
//#define MMU_COMPRESS_8K_HEADER_SIZE  (MMU_COMPRESS_HEADER_SIZE * 4)

#define MMU_COMPRESS_HEADER_SIZE  0x48000
#define MMU_COMPRESS_HEADER_SIZE_DW  0x48000
#define MMU_COMPRESS_8K_HEADER_SIZE  (MMU_COMPRESS_HEADER_SIZE * 4)

#define MAX_SIZE_8K (8192 * 4608)
#define MAX_SIZE_4K (4096 * 2304)
#define MAX_SIZE_2K (1920 * 1088)
#define IS_8K_SIZE(w, h)	(((w) * (h)) > MAX_SIZE_4K)
#define IS_4K_SIZE(w, h)  (((w) * (h)) > (1920*1088))

#define INVALID_IDX -1  /* Invalid buffer index.*/

#define RPM_BEGIN                                              0x200
#define RPM_END                                                0x280
#define RPM_VALID_E                                            0x230

union param_u {
	struct {
		unsigned short data[RPM_END - RPM_BEGIN];
	} l;
	struct {
		/* from ucode lmem, do not change this struct */
		unsigned short profile;
		unsigned short show_existing_frame;
		unsigned short frame_to_show_idx;
		unsigned short frame_type; /*1 bit*/
		unsigned short show_frame; /*1 bit*/
		unsigned short error_resilient_mode; /*1 bit*/
		unsigned short intra_only; /*1 bit*/
		unsigned short display_size_present; /*1 bit*/
		unsigned short reset_frame_context;
		unsigned short refresh_frame_flags;
		unsigned short width;
		unsigned short height;
		unsigned short display_width;
		unsigned short display_height;
	/*
	 *bit[11:8] - ref_frame_info_0 (ref(3-bits), ref_frame_sign_bias(1-bit))
	 *bit[7:4]  - ref_frame_info_1 (ref(3-bits), ref_frame_sign_bias(1-bit))
	 *bit[3:0]  - ref_frame_info_2 (ref(3-bits), ref_frame_sign_bias(1-bit))
	 */
		unsigned short ref_info;
		/*
		 *bit[2]: same_frame_size0
		 *bit[1]: same_frame_size1
		 *bit[0]: same_frame_size2
		 */
		unsigned short same_frame_size;

		unsigned short mode_ref_delta_enabled;
		unsigned short ref_deltas[4];
		unsigned short mode_deltas[2];
		unsigned short filter_level;
		unsigned short sharpness_level;
		unsigned short bit_depth;
		unsigned short seg_quant_info[8];
		unsigned short seg_enabled;
		unsigned short seg_abs_delta;
		/* bit 15: feature enabled; bit 8, sign; bit[5:0], data */
		unsigned short seg_lf_info[8];
	} p;
};

struct vpx_codec_frame_buffer_s {
	uint8_t *data;  /**< Pointer to the data buffer */
	size_t size;  /**< Size of data in bytes */
	void *priv;  /**< Frame's private data */
};

enum vpx_color_space_t {
	VPX_CS_UNKNOWN    = 0,  /**< Unknown */
	VPX_CS_BT_601     = 1,  /**< BT.601 */
	VPX_CS_BT_709     = 2,  /**< BT.709 */
	VPX_CS_SMPTE_170  = 3,  /**< SMPTE.170 */
	VPX_CS_SMPTE_240  = 4,  /**< SMPTE.240 */
	VPX_CS_BT_2020    = 5,  /**< BT.2020 */
	VPX_CS_RESERVED   = 6,  /**< Reserved */
	VPX_CS_SRGB       = 7   /**< sRGB */
}; /**< alias for enum vpx_color_space */

enum vpx_bit_depth_t {
	VPX_BITS_8  =  8,  /**<  8 bits */
	VPX_BITS_10 = 10,  /**< 10 bits */
	VPX_BITS_12 = 12,  /**< 12 bits */
};

#define MAX_SLICE_NUM 1024
struct PIC_BUFFER_CONFIG_s {
	int index;
	int BUF_index;
	int mv_buf_index;
	int comp_body_size;
	int buf_size;
	int vf_ref;
	int y_canvas_index;
	int uv_canvas_index;
#ifdef MULTI_INSTANCE_SUPPORT
	struct canvas_config_s canvas_config[2];
#endif
	int decode_idx;
	int slice_type;
	int stream_offset;
	u32 pts;
	u64 pts64;
	u64 timestamp;
	uint8_t error_mark;
	/**/
	int slice_idx;
	/*buffer*/
	unsigned long header_adr;
#ifdef VP9_10B_MMU_DW
	unsigned long header_dw_adr;
#endif
	unsigned long mpred_mv_wr_start_addr;
	int mv_size;
#ifdef NEW_FRONT_BACK_CODE
	unsigned long mc_y_adr;
	unsigned long mc_u_v_adr;
#endif
	unsigned int dw_y_adr;
	unsigned int dw_u_v_adr;
	u32	luma_size;
	u32	chroma_size;
	int mc_canvas_y;
	int mc_canvas_u_v;

	int lcu_total;
	/**/
	int   y_width;
	int   y_height;
	int   y_crop_width;
	int   y_crop_height;
	int   y_stride;

	int   uv_width;
	int   uv_height;
	int   uv_crop_width;
	int   uv_crop_height;
	int   uv_stride;

	int   alpha_width;
	int   alpha_height;
	int   alpha_stride;

	uint8_t *y_buffer;
	uint8_t *u_buffer;
	uint8_t *v_buffer;
	uint8_t *alpha_buffer;

	uint8_t *buffer_alloc;
	int buffer_alloc_sz;
	int border;
	int frame_size;
	int subsampling_x;
	int subsampling_y;
	unsigned int bit_depth;
	enum vpx_color_space_t color_space;

	int corrupted;
	int flags;
	unsigned long cma_alloc_addr;

	int double_write_mode;

	/* picture qos information*/
	int max_qp;
	int avg_qp;
	int min_qp;
	int max_skip;
	int avg_skip;
	int min_skip;
	int max_mv;
	int min_mv;
	int avg_mv;

	u32 hw_decode_time;
	u32 frame_size2; // For frame base mode

	/* vdec sync. */
	struct dma_fence *fence;

	/* hdr10 plus data */
	u32 hdr10p_data_size;
	char *hdr10p_data_buf;
	int vdec_data_index;
#ifdef NEW_FB_CODE
	unsigned char back_done_mark;
	unsigned char flush_mark;
#endif
#ifdef NEW_FRONT_BACK_CODE
	int mmu_alloc_flag;
	struct PIC_BUFFER_CONFIG_s *pic_refs[REFS_PER_FRAME];
	uint8_t depth;
	int backend_ref;
#endif
#ifdef OW_TRIPLE_WRITE
	unsigned int tw_y_adr;
	unsigned int tw_u_v_adr;

	//int tw_y_canvas_index;
	//int tw_uv_canvas_index;
	struct canvas_config_s tw_canvas_config[2];

	u32 triple_write_mode;
#endif
} PIC_BUFFER_CONFIG;

enum BITSTREAM_PROFILE {
	PROFILE_0,
	PROFILE_1,
	PROFILE_2,
	PROFILE_3,
	MAX_PROFILES
};

enum FRAME_TYPE {
	KEY_FRAME = 0,
	INTER_FRAME = 1,
	FRAME_TYPES,
};

enum REFERENCE_MODE {
	SINGLE_REFERENCE      = 0,
	COMPOUND_REFERENCE    = 1,
	REFERENCE_MODE_SELECT = 2,
	REFERENCE_MODES       = 3,
};

#define NONE           -1
#define INTRA_FRAME     0
#define LAST_FRAME      1
#define GOLDEN_FRAME    2
#define ALTREF_FRAME    3
#define MAX_REF_FRAMES  4

#define REFS_PER_FRAME 3

#define REF_FRAMES_LOG2 3
#define REF_FRAMES (1 << REF_FRAMES_LOG2)
#define REF_FRAMES_4K (6)

/*4 scratch frames for the new frames to support a maximum of 4 cores decoding
 *in parallel, 3 for scaled references on the encoder.
 *TODO(hkuang): Add ondemand frame buffers instead of hardcoding the number
 * // of framebuffers.
 *TODO(jkoleszar): These 3 extra references could probably come from the
 *normal reference pool.
 */
#define FRAME_BUFFERS (REF_FRAMES + 16)
#define HEADER_FRAME_BUFFERS (FRAME_BUFFERS)
#define MAX_BUF_NUM (FRAME_BUFFERS)
#define MV_BUFFER_NUM	FRAME_BUFFERS
#ifdef NEW_FB_CODE
#define FB_BUFFER_NUM	3
#else
#define FB_BUFFER_NUM	0
#endif
#ifdef SUPPORT_FB_DECODING
#define STAGE_MAX_BUFFERS		16
#else
#define STAGE_MAX_BUFFERS		0
#endif

#define FRAME_CONTEXTS_LOG2 2
#define FRAME_CONTEXTS (1 << FRAME_CONTEXTS_LOG2)
/*buffer + header buffer + workspace*/
#ifdef MV_USE_FIXED_BUF
#define MAX_BMMU_BUFFER_NUM (FRAME_BUFFERS + HEADER_FRAME_BUFFERS + 1 + FB_BUFFER_NUM)
#define VF_BUFFER_IDX(n) (n)
#define HEADER_BUFFER_IDX(n) (FRAME_BUFFERS + n)
#define WORK_SPACE_BUF_ID (FRAME_BUFFERS + HEADER_FRAME_BUFFERS)
#ifdef NEW_FB_CODE
#define FB_BUF_ID (WORK_SPACE_BUF_ID + 1)
#endif
#else
#define MAX_BMMU_BUFFER_NUM \
	(FRAME_BUFFERS + HEADER_FRAME_BUFFERS + MV_BUFFER_NUM + 1 + FB_BUFFER_NUM)
#define VF_BUFFER_IDX(n) (n)
#define HEADER_BUFFER_IDX(n) (FRAME_BUFFERS + n)
#define MV_BUFFER_IDX(n) (FRAME_BUFFERS + HEADER_FRAME_BUFFERS + n)
#define WORK_SPACE_BUF_ID \
	(FRAME_BUFFERS + HEADER_FRAME_BUFFERS + MV_BUFFER_NUM)
#ifdef NEW_FB_CODE
#define FB_BUF_ID (WORK_SPACE_BUF_ID + 1)
#endif
#endif

struct RefCntBuffer_s {
	int ref_count;
	/*MV_REF *mvs;*/
	int mi_rows;
	int mi_cols;
	struct vpx_codec_frame_buffer_s raw_frame_buffer;
	struct PIC_BUFFER_CONFIG_s buf;

/*The Following variables will only be used in frame parallel decode.
 *
 *frame_worker_owner indicates which FrameWorker owns this buffer. NULL means
 *that no FrameWorker owns, or is decoding, this buffer.
 *VP9Worker *frame_worker_owner;
 *
 *row and col indicate which position frame has been decoded to in real
 *pixel unit. They are reset to -1 when decoding begins and set to INT_MAX
 *when the frame is fully decoded.
 */
	int row;
	int col;

	int show_frame;
} RefCntBuffer;

struct RefBuffer_s {
/*TODO(dkovalev): idx is not really required and should be removed, now it
 *is used in vp9_onyxd_if.c
 */
	int idx;
	struct PIC_BUFFER_CONFIG_s *buf;
	/*struct scale_factors sf;*/
} RefBuffer;

struct InternalFrameBuffer_s {
	uint8_t *data;
	size_t size;
	int in_use;
} InternalFrameBuffer;

struct InternalFrameBufferList_s {
	int num_internal_frame_buffers;
	struct InternalFrameBuffer_s *int_fb;
} InternalFrameBufferList;

struct BufferPool_s {
/*Protect BufferPool from being accessed by several FrameWorkers at
 *the same time during frame parallel decode.
 *TODO(hkuang): Try to use atomic variable instead of locking the whole pool.
 *
 *Private data associated with the frame buffer callbacks.
 *void *cb_priv;
 *
 *vpx_get_frame_buffer_cb_fn_t get_fb_cb;
 *vpx_release_frame_buffer_cb_fn_t release_fb_cb;
 */

	struct RefCntBuffer_s frame_bufs[FRAME_BUFFERS];

/*Frame buffers allocated internally by the codec.*/
	struct InternalFrameBufferList_s int_frame_buffers;
	unsigned long flags;
	spinlock_t lock;

} BufferPool;

#define lock_buffer_pool(pool, flags) \
		spin_lock_irqsave(&pool->lock, flags)

#define unlock_buffer_pool(pool, flags) \
		spin_unlock_irqrestore(&pool->lock, flags)

struct VP9_Common_s {
	enum vpx_color_space_t color_space;
	int width;
	int height;
	int display_width;
	int display_height;
	int last_width;
	int last_height;

	int subsampling_x;
	int subsampling_y;

	int use_highbitdepth;/*Marks if we need to use 16bit frame buffers.*/

	struct PIC_BUFFER_CONFIG_s *frame_to_show;
	struct RefCntBuffer_s *prev_frame;

	/*TODO(hkuang): Combine this with cur_buf in macroblockd.*/
	struct RefCntBuffer_s *cur_frame;

	int ref_frame_map[REF_FRAMES]; /* maps fb_idx to reference slot */

	/*Prepare ref_frame_map for the next frame.
	 *Only used in frame parallel decode.
	 */
	int next_ref_frame_map[REF_FRAMES];

	/* TODO(jkoleszar): could expand active_ref_idx to 4,
	 *with 0 as intra, and roll new_fb_idx into it.
	 */

	/*Each frame can reference REFS_PER_FRAME buffers*/
	struct RefBuffer_s frame_refs[REFS_PER_FRAME];

	int prev_fb_idx;
	int new_fb_idx;
	int cur_fb_idx_mmu;
	/*last frame's frame type for motion search*/
	enum FRAME_TYPE last_frame_type;
	enum FRAME_TYPE frame_type;

	int show_frame;
	int last_show_frame;
	int show_existing_frame;

	/*Flag signaling that the frame is encoded using only INTRA modes.*/
	uint8_t intra_only;
	uint8_t last_intra_only;

	int allow_high_precision_mv;

	/*Flag signaling that the frame context should be reset to default
	 *values. 0 or 1 implies don't reset, 2 reset just the context
	 *specified in the  frame header, 3 reset all contexts.
	 */
	int reset_frame_context;

	/*MBs, mb_rows/cols is in 16-pixel units; mi_rows/cols is in
	 *	MODE_INFO (8-pixel) units.
	 */
	int MBs;
	int mb_rows, mi_rows;
	int mb_cols, mi_cols;
	int mi_stride;

	/*Whether to use previous frame's motion vectors for prediction.*/
	int use_prev_frame_mvs;

	int refresh_frame_context;    /* Two state 0 = NO, 1 = YES */

	int ref_frame_sign_bias[MAX_REF_FRAMES];    /* Two state 0, 1 */

	/*struct loopfilter lf;*/
	/*struct segmentation seg;*/

	/*TODO(hkuang):Remove this as it is the same as frame_parallel_decode*/
	/* in pbi.*/
	int frame_parallel_decode;  /* frame-based threading.*/

	/*Context probabilities for reference frame prediction*/
	/*MV_REFERENCE_FRAME comp_fixed_ref;*/
	/*MV_REFERENCE_FRAME comp_var_ref[2];*/
	enum REFERENCE_MODE reference_mode;

	/*FRAME_CONTEXT *fc; */ /* this frame entropy */
	/*FRAME_CONTEXT *frame_contexts; */  /*FRAME_CONTEXTS*/
	/*unsigned int  frame_context_idx; *//* Context to use/update */
	/*FRAME_COUNTS counts;*/

	unsigned int current_video_frame;
	enum BITSTREAM_PROFILE profile;

	enum vpx_bit_depth_t bit_depth;

	int error_resilient_mode;
	int frame_parallel_decoding_mode;

	int byte_alignment;
	int skip_loop_filter;

	/*External BufferPool passed from outside.*/
	struct BufferPool_s *buffer_pool;

	int above_context_alloc_cols;
};

#ifdef VP9_LPF_LVL_UPDATE
/*
 * Defines, declarations, sub-functions for vp9 de-block loop
	filter Thr/Lvl table update
 * - struct segmentation is for loop filter only (removed something)
 * - function "vp9_loop_filter_init" and "vp9_loop_filter_frame_init" will
	be instantiated in C_Entry
 * - vp9_loop_filter_init run once before decoding start
 * - vp9_loop_filter_frame_init run before every frame decoding start
 * - set video format to VP9 is in vp9_loop_filter_init
 */
#define MAX_LOOP_FILTER 63
#define MAX_REF_LF_DELTAS 4
#define MAX_MODE_LF_DELTAS 2
/*#define INTRA_FRAME 0*/
/*#define LAST_FRAME 1*/
/*#define MAX_REF_FRAMES 4*/
#define SEGMENT_DELTADATA   0
#define SEGMENT_ABSDATA     1
#define MAX_SEGMENTS     8
/*.#define SEG_TREE_PROBS   (MAX_SEGMENTS-1)*/
/*no use for loop filter, if this struct for common use, pls add it back*/
/*#define PREDICTION_PROBS 3*/
/* no use for loop filter, if this struct for common use, pls add it back*/

enum SEG_LVL_FEATURES {
	SEG_LVL_ALT_Q = 0, /*Use alternate Quantizer ....*/
	SEG_LVL_ALT_LF = 1, /*Use alternate loop filter value...*/
	SEG_LVL_REF_FRAME = 2, /*Optional Segment reference frame*/
	SEG_LVL_SKIP = 3,  /*Optional Segment (0,0) + skip mode*/
	SEG_LVL_MAX = 4    /*Number of features supported*/
};

struct segmentation {
	uint8_t enabled;
	uint8_t update_map;
	uint8_t update_data;
	uint8_t abs_delta;
	uint8_t temporal_update;

	/*no use for loop filter, if this struct
	 *for common use, pls add it back
	 */
	/*vp9_prob tree_probs[SEG_TREE_PROBS]; */
	/* no use for loop filter, if this struct
	 *	for common use, pls add it back
	 */
	/*vp9_prob pred_probs[PREDICTION_PROBS];*/

	int16_t feature_data[MAX_SEGMENTS][SEG_LVL_MAX];
	unsigned int feature_mask[MAX_SEGMENTS];
};

struct loop_filter_thresh {
	uint8_t mblim;
	uint8_t lim;
	uint8_t hev_thr;
};

struct loop_filter_info_n {
	struct loop_filter_thresh lfthr[MAX_LOOP_FILTER + 1];
	uint8_t lvl[MAX_SEGMENTS][MAX_REF_FRAMES][MAX_MODE_LF_DELTAS];
};

struct loopfilter {
	int filter_level;

	int sharpness_level;
	int last_sharpness_level;

	uint8_t mode_ref_delta_enabled;
	uint8_t mode_ref_delta_update;

	/*0 = Intra, Last, GF, ARF*/
	signed char ref_deltas[MAX_REF_LF_DELTAS];
	signed char last_ref_deltas[MAX_REF_LF_DELTAS];

	/*0 = ZERO_MV, MV*/
	signed char mode_deltas[MAX_MODE_LF_DELTAS];
	signed char last_mode_deltas[MAX_MODE_LF_DELTAS];
};
void vp9_loop_filter_init(struct VP9Decoder_s *pbi);
void vp9_loop_filter_frame_init(struct VP9Decoder_s *pbi, struct segmentation *seg,
		struct loop_filter_info_n *lfi, struct loopfilter *lf,
		int default_filt_lvl);
void vp9_loop_filter_frame_init_fb(struct VP9Decoder_s *pbi, struct segmentation *seg,
		struct loop_filter_info_n *lfi, struct loopfilter *lf, int default_filt_lvl);

#endif

static void set_canvas(struct VP9Decoder_s *pbi,
	struct PIC_BUFFER_CONFIG_s *pic_config);
static int prepare_display_buf(struct VP9Decoder_s *pbi,
					struct PIC_BUFFER_CONFIG_s *pic_config);

static void fill_frame_info(struct VP9Decoder_s *pbi,
	struct PIC_BUFFER_CONFIG_s *frame,
	unsigned int framesize,
	unsigned int pts);
static void update_vf_memhandle(struct VP9Decoder_s *pbi,
	struct vframe_s *vf, struct PIC_BUFFER_CONFIG_s *pic);

static struct PIC_BUFFER_CONFIG_s *get_frame_new_buffer(struct VP9_Common_s *cm)
{
	return &cm->buffer_pool->frame_bufs[cm->new_fb_idx].buf;
}

static void ref_cnt_fb(struct RefCntBuffer_s *bufs, int *idx, int new_idx)
{
	const int ref_index = *idx;

	if (ref_index >= 0 && bufs[ref_index].ref_count > 0) {
		bufs[ref_index].ref_count--;
		/*pr_info("[MMU DEBUG 2] dec ref_count[%d] : %d\n",
		 *		ref_index, bufs[ref_index].ref_count);
		 */
	}

	*idx = new_idx;

	bufs[new_idx].ref_count++;
	/*pr_info("[MMU DEBUG 3] inc ref_count[%d] : %d\n",
	 *			new_idx, bufs[new_idx].ref_count);
	 */
}

int vp9_release_frame_buffer(struct vpx_codec_frame_buffer_s *aml_buf)
{
	struct InternalFrameBuffer_s *const int_fb =
				(struct InternalFrameBuffer_s *)aml_buf->priv;
	if (int_fb)
		int_fb->in_use = 0;
	return 0;
}

uint8_t print_header_info = 0;

struct buff_s {
	u32 buf_start;
	u32 buf_size;
	u32 buf_end;
} buff_t;

struct BuffInfo_s {
	u32 max_width;
	u32 max_height;
	u32 start_adr;
	u32 end_adr;
	struct buff_s ipp;
	struct buff_s sao_abv;
	struct buff_s sao_vb;
	struct buff_s short_term_rps;
	struct buff_s vps;
	struct buff_s sps;
	struct buff_s pps;
	struct buff_s sao_up;
	struct buff_s swap_buf;
	struct buff_s swap_buf2;
	struct buff_s scalelut;
	struct buff_s dblk_para;
	struct buff_s dblk_data;
	struct buff_s seg_map;
	struct buff_s mmu_vbh;
	struct buff_s cm_header;
#ifdef VP9_10B_MMU_DW
	struct buff_s mmu_vbh_dw;
	struct buff_s cm_header_dw;
#endif
	struct buff_s mpred_above;
//#ifdef MV_USE_FIXED_BUF
	struct buff_s mpred_mv;
//#endif
#ifdef NEW_FRONT_BACK_CODE
	struct buff_s  fb_mpred_imp0;
	struct buff_s  fb_mpred_imp1;
	struct buff_s  tile_header_param;
#endif
	struct buff_s rpm;
	struct buff_s lmem;
#ifdef NEW_FRONT_BACK_CODE
	struct buff_s frame_header_lmem;
	struct buff_s ipp0;
	struct buff_s ipp1;
#endif
	struct buff_s prob_buf;
	struct buff_s prob_cnt_buf;
} BuffInfo_t;
#ifdef MULTI_INSTANCE_SUPPORT
#define DEC_RESULT_NONE             0
#define DEC_RESULT_DONE             1
#define DEC_RESULT_AGAIN            2
#define DEC_RESULT_CONFIG_PARAM     3
#define DEC_RESULT_ERROR            4
#define DEC_INIT_PICLIST			5
#define DEC_UNINIT_PICLIST			6
#define DEC_RESULT_GET_DATA         7
#define DEC_RESULT_GET_DATA_RETRY   8
#define DEC_RESULT_EOS              9
#define DEC_RESULT_FORCE_EXIT       10
#define DEC_RESULT_NEED_MORE_BUFFER	11
#define DEC_RESULT_UNFINISH	        12

#define DEC_V4L2_CONTINUE_DECODING  18

#define DEC_S1_RESULT_NONE          0
#define DEC_S1_RESULT_DONE          1
#define DEC_S1_RESULT_FORCE_EXIT       2
#define DEC_S1_RESULT_TEST_TRIGGER_DONE	0xf0

#ifdef FB_DECODING_TEST_SCHEDULE
#define TEST_SET_NONE        0
#define TEST_SET_PIC_DONE    1
#define TEST_SET_S2_DONE     2
#endif

#ifdef NEW_FB_CODE
#define DEC_BACK_RESULT_NONE             0
#define DEC_BACK_RESULT_DONE             1
#define DEC_BACK_RESULT_TIMEOUT          2
#define DEC_BACK_RESULT_FORCE_EXIT       10

//pyx cheked but need test
#define	BMMU_IFBUF_LMEM0_ID		(FB_BUF_ID)
#define	BMMU_IFBUFF_MPRED_IMP0_ID 	(BMMU_IFBUF_LMEM0_ID + 1)
#define	BMMU_IFBUFF_MPRED_IMP1_ID		(BMMU_IFBUFF_MPRED_IMP0_ID + 1)

#endif

static void vp9_work(struct work_struct *work);
static void vp9_work_implement(struct VP9Decoder_s *pbi);

#ifdef NEW_FB_CODE
static void vp9_work_back(struct work_struct *work);
static void vp9_work_back_implement(struct VP9Decoder_s *pbi,
	struct vdec_s *vdec);
#endif

#endif
struct loop_filter_info_n;
struct loopfilter;
struct segmentation;

#ifdef SUPPORT_FB_DECODING
static void mpred_process(struct VP9Decoder_s *pbi);
static void vp9_s1_work(struct work_struct *work);

struct stage_buf_s {
	int index;
	unsigned short rpm[RPM_END - RPM_BEGIN];
};

static unsigned int not_run2_ready[MAX_INSTANCE_MUN];

static unsigned int run2_count[MAX_INSTANCE_MUN];

#ifdef FB_DECODING_TEST_SCHEDULE
u32 stage_buf_num; /* = 16;*/
#else
u32 stage_buf_num;
#endif
#endif

#ifdef NEW_FRONT_BACK_CODE
typedef struct {
	uint32_t mmu0_ptr;
	uint32_t mmu1_ptr;
	uint32_t lmem0_ptr;
	uint32_t mpred_imp0_ptr;
	uint32_t mpred_imp1_ptr;
	uint32_t sys_imem_ptr;
	void *sys_imem_ptr_v;
} buff_ptr_t;

static void copy_loopbufs_ptr(buff_ptr_t* trg, buff_ptr_t* src);

#endif

struct VP9Decoder_s {
#ifdef MULTI_INSTANCE_SUPPORT
	unsigned char index;

	struct device *cma_dev;
	struct platform_device *platform_dev;
	void (*vdec_cb)(struct vdec_s *, void *, int);
	void *vdec_cb_arg;
	struct vframe_chunk_s *chunk;
	int dec_result;
	struct work_struct work;
	struct work_struct recycle_mmu_work;
	struct work_struct set_clk_work;
	u32 start_shift_bytes;

	struct BuffInfo_s work_space_buf_store;
	unsigned long buf_start;
	u32 buf_size;
	u32 cma_alloc_count;
	unsigned long cma_alloc_addr;
	uint8_t eos;
	unsigned long int start_process_time;
	unsigned last_lcu_idx;
	int decode_timeout_count;
	unsigned timeout_num;
	int save_buffer_mode;

	int double_write_mode;
#endif
	long used_4k_num;
	u32 curr_pic_offset;
	unsigned char m_ins_flag;
	char *provider_name;
	union param_u param;
	int frame_count;
	int pic_count;
	u32 stat;
	struct timer_list timer;
	u32 frame_dur;
	u32 frame_ar;
	int fatal_error;
	uint8_t init_flag;
	uint8_t first_sc_checked;
	uint8_t process_busy;
#define PROC_STATE_INIT			0
#define PROC_STATE_DECODESLICE	1
#define PROC_STATE_SENDAGAIN	2
	uint8_t process_state;
	u32 ucode_pause_pos;

	int show_frame_num;
	struct buff_s mc_buf_spec;
	struct dec_sysinfo vvp9_amstream_dec_info;
	void *rpm_addr;
	void *lmem_addr;
	dma_addr_t rpm_phy_addr;
	dma_addr_t lmem_phy_addr;
	unsigned short *lmem_ptr;
	unsigned short *debug_ptr;

	void *prob_buffer_addr;
	void *count_buffer_addr;
	dma_addr_t prob_buffer_phy_addr;
	dma_addr_t count_buffer_phy_addr;

	void *frame_mmu_map_addr;
	dma_addr_t frame_mmu_map_phy_addr;
#ifdef VP9_10B_MMU_DW
	void *frame_mmu_dw_map_addr;
	dma_addr_t frame_mmu_dw_map_phy_addr;
#endif
	unsigned int use_cma_flag;

	struct BUF_s m_BUF[MAX_BUF_NUM];
	struct MVBUF_s m_mv_BUF[MV_BUFFER_NUM];
	u32 used_buf_num;
	DECLARE_KFIFO(newframe_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(display_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(pending_q, struct vframe_s *, VF_POOL_SIZE);
	struct vframe_s vfpool[VF_POOL_SIZE];
	u32 vf_pre_count;
	u32 vf_get_count;
	u32 vf_put_count;
	int buf_num;
	int pic_num;
	int lcu_size_log2;
	unsigned int losless_comp_body_size;
	u32 video_signal_type;

	int pts_mode;
	int last_lookup_pts;
	int last_pts;
	u64 last_lookup_pts_us64;
	u64 last_pts_us64;
	u64 shift_byte_count;

	u32 pts_unstable;
	u32 frame_cnt_window;
	u32 pts1, pts2;
	u32 last_duration;
	u32 duration_from_pts_done;
	bool vp9_first_pts_ready;

	u32 shift_byte_count_lo;
	u32 shift_byte_count_hi;
	int pts_mode_switching_count;
	int pts_mode_recovery_count;

	bool get_frame_dur;
	u32 saved_resolution;

	/**/
	struct VP9_Common_s common;
	struct RefCntBuffer_s *cur_buf;
	int refresh_frame_flags;
	uint8_t need_resync;
	uint8_t hold_ref_buf;
	uint8_t ready_for_new_data;
	struct BufferPool_s vp9_buffer_pool;

	struct BuffInfo_s *work_space_buf;

	struct buff_s *mc_buf;

	unsigned int frame_width;
	unsigned int frame_height;

	unsigned short *rpm_ptr;
	int     init_pic_w;
	int     init_pic_h;
	int     lcu_total;
	int     lcu_size;

	int     slice_type;

	int skip_flag;
	int decode_idx;
	int slice_idx;
	uint8_t has_keyframe;
	uint8_t wait_buf;
	uint8_t error_flag;

	/* bit 0, for decoding; bit 1, for displaying */
	uint8_t ignore_bufmgr_error;
	int PB_skip_mode;
	int PB_skip_count_after_decoding;
	/*hw*/

	/*lf*/
	int default_filt_lvl;
	struct loop_filter_info_n *lfi;
	struct loopfilter *lf;
	struct segmentation *seg_4lf;
	/**/
	struct vdec_info *gvs;

	u32 pre_stream_offset;

	unsigned int dec_status;
	u32 last_put_idx;
	int new_frame_displayed;
	void *mmu_box;
	void *bmmu_box;
	int mmu_enable;
#ifdef VP9_10B_MMU_DW
	void *mmu_box_dw;
	int dw_mmu_enable;
#endif
	struct vframe_master_display_colour_s vf_dp;
	struct firmware_s *fw;
	int max_pic_w;
	int max_pic_h;
#ifdef SUPPORT_FB_DECODING
	int dec_s1_result;
	int s1_test_cmd;
	struct work_struct s1_work;
	int used_stage_buf_num;
	int s1_pos;
	int s2_pos;
	void *stage_mmu_map_addr;
	dma_addr_t stage_mmu_map_phy_addr;
	struct stage_buf_s *s1_buf;
	struct stage_buf_s *s2_buf;
	struct stage_buf_s *stage_bufs
		[STAGE_MAX_BUFFERS];
	unsigned char run2_busy;

	int s1_mv_buf_index;
	int s1_mv_buf_index_pre;
	int s1_mv_buf_index_pre_pre;
	unsigned long s1_mpred_mv_wr_start_addr;
	unsigned long s1_mpred_mv_wr_start_addr_pre;
	unsigned short s1_intra_only;
	unsigned short s1_frame_type;
	unsigned short s1_width;
	unsigned short s1_height;
	unsigned short s1_last_show_frame;
	union param_u s1_param;
	u8 back_not_run_ready;
#endif
	int need_cache_size;
	u64 sc_start_time;
	bool postproc_done;
	int low_latency_flag;
	bool no_head;
	bool pic_list_init_done;
	bool pic_list_init_done2;
	bool is_used_v4l;
	void *v4l2_ctx;
	bool v4l_params_parsed;
	int frameinfo_enable;
	struct vframe_qos_s vframe_qos;
	u32 mem_map_mode;
	u32 dynamic_buf_num_margin;
	struct vframe_s vframe_dummy;
	u32 res_ch_flag;
	/*struct VP9Decoder_s vp9_decoder;*/
	union param_u vp9_param;
	int sidebind_type;
	int sidebind_channel_id;
	bool enable_fence;
	int fence_usage;
	u32 frame_mode_pts_save[FRAME_BUFFERS];
	u64 frame_mode_pts64_save[FRAME_BUFFERS];
	int run_ready_min_buf_num;
	int one_package_frame_cnt;
	int buffer_wrap[FRAME_BUFFERS];
	int last_width;
	int last_height;
	u32 error_frame_width;
	u32 error_frame_height;
	u32 endian;
	ulong fb_token;
	struct vdec_fence_vf_t fence_vf_s;
	struct mutex fence_mutex;
	dma_addr_t rdma_phy_adr;
	unsigned *rdma_adr;
	struct trace_decoder_name trace;
	bool high_bandwidth_flag;
	u32 data_size;
	u32 data_offset;
	u32 data_invalid;
	u32 consume_byte;
	ulong rpm_mem_handle;
	ulong lmem_phy_handle;
	ulong prob_buf_handle;
	ulong count_buf_handle;
	ulong frame_mmu_map_handle;
	ulong frame_dw_mmu_map_handle;
	ulong stage_mmu_map_handle;
	ulong rdma_mem_handle;
#ifdef	NEW_FB_CODE
	u32 front_back_mode;
	int fb_ifbuf_num;
	void *mmu_box_fb;
	void *fb_buf_mmu0_addr;
	void *fb_buf_mmu1_addr;
	void (*vdec_back_cb)(struct vdec_s *, void *, int);
	void *vdec_back_cb_arg;
	struct work_struct work_back;
	struct work_struct timeout_work_back;
	u32 timeout_processing_back;
	u32 dec_status_back;
	void *mmu_box_1;
	void *mmu_box_dw_1;
	struct firmware_s *fw_back;
	struct timer_list timer_back;
	unsigned long int start_process_time_back;
	unsigned int decode_timeout_count_back;
	unsigned int timeout_num_back;
	int dec_back_result;
	void *frame_mmu_map_addr_1;
	dma_addr_t frame_mmu_map_phy_addr_1;
	void *frame_mmu_dw_map_addr_1;
	dma_addr_t frame_mmu_dw_map_phy_addr_1;
	struct mutex fb_mutex;
	uint32_t ASSIST_MBOX0_IRQ_REG;
	uint32_t ASSIST_MBOX0_CLR_REG;
	uint32_t ASSIST_MBOX0_MASK;
	uint32_t backend_ASSIST_MBOX0_IRQ_REG;
	uint32_t backend_ASSIST_MBOX0_CLR_REG;
	uint32_t backend_ASSIST_MBOX0_MASK;
#endif
#ifdef NEW_FRONT_BACK_CODE
	uint8_t wait_working_buf;
	uint8_t fb_wr_pos;
	uint8_t fb_rd_pos;
	struct buff_s fb_buf_mmu0;
	struct buff_s fb_buf_mmu1;
	struct buff_s fb_buf_sys_imem;
	struct buff_s fb_buf_lmem0;
	struct buff_s fb_buf_mpred_imp0;
	struct buff_s fb_buf_mpred_imp1;
	uint32_t frontend_decoded_count;
	uint32_t backend_decoded_count;
	buff_ptr_t fr;
	buff_ptr_t bk;
	buff_ptr_t next_bk[MAX_FB_IFBUF_NUM];
	struct PIC_BUFFER_CONFIG_s* next_be_decode_pic[MAX_FB_IFBUF_NUM];
	union param_u params[MAX_FB_IFBUF_NUM];
	uint32_t vp9_segment_data[8];
	uint32_t sys_imem_ptr;
	void *sys_imem_ptr_v;
	void *fb_buf_sys_imem_addr;
	ulong imem_mem_handle;
	uint32_t  instruction[256*4]; //avoid code crash, but only 256 used
	uint32_t ins_offset;
#endif
#ifdef OW_TRIPLE_WRITE
	int triple_write_mode;
#endif
	int start_decoder_flag;
	struct completion complete;
};

#ifdef NEW_FRONT_BACK_CODE
void print_hevc_b_data_path_monitor(int frame_count);
static void  config_mcrcc_axi_hw_new(struct VP9Decoder_s *pbi);
#endif

#define HEVC_PRINT_BUF		512
enum print_mode {
	print_debug,
	print_info,
	print_err
};

static int vp9_debug(struct VP9Decoder_s *pbi,
	int flag, enum print_mode mode, const char *fmt, ...)
{
	unsigned char buf[HEVC_PRINT_BUF];
	int len = 0;

	if (pbi == NULL ||
		(flag == 0) ||
		(debug & flag)) {
		va_list args;

		va_start(args, fmt);
		if (pbi)
			len = sprintf(buf, "%d: ", pbi->index);
		if (mode == print_err)
			len += sprintf(buf + len, "[ERR]: ");
		vsnprintf(buf + len, HEVC_PRINT_BUF - len, fmt, args);
		if (mode == print_debug)
			pr_debug("%s", buf);
		else
			pr_info("%s", buf);
		va_end(args);
	}
	return 0;
}

#define vp9_print(pbi, flag, fmt, args...)					\
	do {									\
		if (pbi == NULL ||	  \
			(flag == 0) || \
			((debug_mask & \
			(1 << pbi->index)) \
		&& (debug & flag))) { \
			vp9_debug(pbi, flag, print_debug, fmt, ##args);	\
			} \
	} while (0)

#define vp9_info(pbi, flag, fmt, args...) \
	do {									\
		if (pbi == NULL ||	  \
			(flag == 0) || \
			((debug_mask & \
			(1 << pbi->index)) \
		&& (debug & flag))) { \
			vp9_debug(pbi, flag, print_info, fmt, ##args);	\
			} \
	} while (0)

#define vp9_err(pbi, flag, fmt, args...) \
	do {									\
		if (pbi == NULL ||	  \
			(flag == 0) || \
			((debug_mask & \
			(1 << pbi->index)) \
		&& (debug & flag))) { \
			vp9_debug(pbi, flag, print_err, fmt, ##args);	\
			} \
	} while (0)


static int  compute_losless_comp_body_size(struct VP9Decoder_s *pbi,
	int width, int height, uint8_t is_bit_depth_10);

static void setup_display_size(struct VP9Decoder_s *pbi,
	struct VP9_Common_s *cm, union param_u *params, int print_header_info)
{
	cm->display_width = cm->width;
	cm->display_height = cm->height;
	if (params->p.display_size_present) {
		if (print_header_info)
			vp9_print(pbi, 0, " * 1-bit display_size_present read : 1\n");
		cm->display_width = params->p.display_width;
		cm->display_height = params->p.display_height;
		/*vp9_read_frame_size(rb, &cm->display_width,
		 *					&cm->display_height);
		 */
	} else {
		if (print_header_info)
			vp9_print(pbi, 0, " * 1-bit display_size_present read : 0\n");
	}
}

static int is_oversize(int w, int h)
{
	if (w <= 0 || h <= 0)
		return true;

	if (format_resolution_fatal_error(VFORMAT_VP9, w, h))
		return true;

	return false;
}

static int vvp9_mmu_compress_header_size(int w, int h)
{
	w = ALIGN(w, 64);
	h = ALIGN(h, 64);

	if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) &&
		IS_8K_SIZE(w, h))
		return (MMU_COMPRESS_HEADER_SIZE_8K);
	if (IS_4K_SIZE(w, h))
		return (MMU_COMPRESS_HEADER_SIZE_4K);
	return (MMU_COMPRESS_HEADER_SIZE_1080P);
}

/*#define FRAME_MMU_MAP_SIZE  (MAX_FRAME_4K_NUM * 4)*/
static int vvp9_frame_mmu_map_size(struct VP9Decoder_s *pbi)
{
	if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) &&
		IS_8K_SIZE(pbi->max_pic_w, pbi->max_pic_h))
		return (MAX_FRAME_8K_NUM << 2);

	return (MAX_FRAME_4K_NUM << 2);
}

static int v4l_alloc_and_config_pic(struct VP9Decoder_s *pbi,
	struct PIC_BUFFER_CONFIG_s *pic);

static void resize_context_buffers(struct VP9Decoder_s *pbi,
	struct VP9_Common_s *cm, int width, int height)
{
	if (cm->width != width || cm->height != height) {
		/* to do ..*/
		if (pbi != NULL) {
			pbi->vp9_first_pts_ready = 0;
			pbi->duration_from_pts_done = 0;
		}
		vp9_print(pbi, 0, "%s (%d,%d)=>(%d,%d)\n", __func__,
			cm->width, cm->height,
			width, height);
		cm->width = width;
		cm->height = height;
	}
	/*
	 *if (cm->cur_frame->mvs == NULL ||
	 *	cm->mi_rows > cm->cur_frame->mi_rows ||
	 *	cm->mi_cols > cm->cur_frame->mi_cols) {
	 *	resize_mv_buffer(cm);
	 *}
	 */
}

static int valid_ref_frame_size(int ref_width, int ref_height,
				int this_width, int this_height) {
	return 2 * this_width >= ref_width &&
		2 * this_height >= ref_height &&
		this_width <= 16 * ref_width &&
		this_height <= 16 * ref_height;
}

/*
 *static int valid_ref_frame_img_fmt(enum vpx_bit_depth_t ref_bit_depth,
 *					int ref_xss, int ref_yss,
 *					enum vpx_bit_depth_t this_bit_depth,
 *					int this_xss, int this_yss) {
 *	return ref_bit_depth == this_bit_depth && ref_xss == this_xss &&
 *		ref_yss == this_yss;
 *}
 */

static int setup_frame_size(
		struct VP9Decoder_s *pbi,
		struct VP9_Common_s *cm, union param_u *params,
		unsigned int *mmu_index_adr,
		unsigned int *mmu_dw_index_adr,
		int print_header_info) {
	int width, height;
	struct BufferPool_s * const pool = cm->buffer_pool;
	struct PIC_BUFFER_CONFIG_s *ybf;
	int ret = 0;

	width = params->p.width;
	height = params->p.height;
	if (is_oversize(width, height)) {
		pbi->error_frame_width = width;
		pbi->error_frame_height = height;
		vp9_print(pbi, 0, "%s, Error: Invalid frame size\n", __func__);
		return -1;
	}
	pbi->error_frame_width = 0;
	pbi->error_frame_height = 0;

	/*vp9_read_frame_size(rb, &width, &height);*/
	if (print_header_info)
		vp9_print(pbi, 0, " * 16-bits w read : %d (width : %d)\n", width, height);
	if (print_header_info)
		vp9_print(pbi, 0, " * 16-bits h read : %d (height : %d)\n", width, height);

	WRITE_VREG(HEVC_PARSER_PICTURE_SIZE, (height << 16) | width);
#ifdef VP9_10B_HED_FB
	if (pbi->front_back_mode == 1)
		WRITE_VREG(HEVC_ASSIST_PIC_SIZE_FB_READ, (height << 16) | width);
#endif
	if (pbi->mmu_enable && ((pbi->double_write_mode & 0x10) == 0)
#ifdef NEW_FB_CODE
			&& (pbi->front_back_mode != 1) && (pbi->front_back_mode != 3)
#endif
	) {
		ret = vp9_alloc_mmu(pbi,
			cm->new_fb_idx,
			params->p.width,
			params->p.height,
			params->p.bit_depth,
			mmu_index_adr);
		if (ret != 0) {
			vp9_err(pbi, 0, "can't alloc need mmu1,idx %d ret =%d\n",
				cm->new_fb_idx,
				ret);
			return ret;
		}
		cm->cur_fb_idx_mmu = cm->new_fb_idx;
	}
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable && (mmu_dw_index_adr != NULL)
#ifdef NEW_FB_CODE
			&& (pbi->front_back_mode != 1) && (pbi->front_back_mode != 3)
#endif
	) {
		ret = vp9_alloc_mmu_dw(pbi, cm->new_fb_idx,
			params->p.width, params->p.height,
			params->p.bit_depth, mmu_dw_index_adr);
		if (ret != 0) {
			vp9_err(pbi, 0, "can't alloc need mmu1 dw,idx %d ret =%d\n",
				cm->new_fb_idx,
				ret);
			return ret;
		}
	}
#endif
	resize_context_buffers(pbi, cm, width, height);
	setup_display_size(pbi, cm, params, print_header_info);
#if 0
	lock_buffer_pool(pool);
	if (vp9_realloc_frame_buffer(
		get_frame_new_buffer(cm), cm->width, cm->height,
		cm->subsampling_x, cm->subsampling_y,
#if CONFIG_VP9_HIGHBITDEPTH
		cm->use_highbitdepth,
#endif
		VP9_DEC_BORDER_IN_PIXELS,
		cm->byte_alignment,
		&pool->frame_bufs[cm->new_fb_idx].raw_frame_buffer,
		pool->get_fb_cb, pool->cb_priv)) {
		unlock_buffer_pool(pool);
		vpx_internal_error(&cm->error, VPX_CODEC_MEM_ERROR,
			"Failed to allocate frame buffer");
	}
	unlock_buffer_pool(pool);
#else
	/* porting */
	ybf = get_frame_new_buffer(cm);
	if (!ybf)
		return -1;

	ybf->y_crop_width = width;
	ybf->y_crop_height = height;
	ybf->bit_depth = params->p.bit_depth;
#endif
	pool->frame_bufs[cm->new_fb_idx].buf.subsampling_x = cm->subsampling_x;
	pool->frame_bufs[cm->new_fb_idx].buf.subsampling_y = cm->subsampling_y;
	pool->frame_bufs[cm->new_fb_idx].buf.bit_depth =
						(unsigned int)cm->bit_depth;
	pool->frame_bufs[cm->new_fb_idx].buf.color_space = cm->color_space;
	return ret;
}

static int setup_frame_size_with_refs(
		struct VP9Decoder_s *pbi,
		struct VP9_Common_s *cm,
		union param_u *params,
		unsigned int *mmu_index_adr,
		unsigned int *mmu_dw_index_adr,
		int print_header_info) {

	int width, height;
	int found = 0, i;
	int has_valid_ref_frame = 0;
	struct PIC_BUFFER_CONFIG_s *ybf;
	struct BufferPool_s * const pool = cm->buffer_pool;
	int ret = 0;

	for (i = 0; i < REFS_PER_FRAME; ++i) {
		if ((params->p.same_frame_size >>
				(REFS_PER_FRAME - i - 1)) & 0x1) {
			struct PIC_BUFFER_CONFIG_s *const buf =
							cm->frame_refs[i].buf;
			/*if (print_header_info)
			 *	pr_info
			 *	("1-bit same_frame_size[%d] read : 1\n", i);
			 */
				width = buf->y_crop_width;
				height = buf->y_crop_height;
			/*if (print_header_info)
			 *	pr_info
			 *	(" - same_frame_size width : %d\n", width);
			 */
			/*if (print_header_info)
			 *	pr_info
			 *	(" - same_frame_size height : %d\n", height);
			 */
			found = 1;
			break;
		} else {
			/*if (print_header_info)
			 *	pr_info
			 *	("1-bit same_frame_size[%d] read : 0\n", i);
			 */
		}
	}

	if (!found) {
		/*vp9_read_frame_size(rb, &width, &height);*/
		width = params->p.width;
		height = params->p.height;
		/*if (print_header_info)
		 *	pr_info
		 *	(" * 16-bits w read : %d (width : %d)\n",
		 *		width, height);
		 *if (print_header_info)
		 *	pr_info
		 *	(" * 16-bits h read : %d (height : %d)\n",
		 *		width, height);
		 */
	}

	if (is_oversize(width, height)) {
		pbi->error_frame_width = width;
		pbi->error_frame_height = height;
		vp9_print(pbi, 0, "%s, Error: Invalid frame size\n", __func__);
		return -1;
	}
	pbi->error_frame_width = 0;
	pbi->error_frame_height = 0;

	params->p.width = width;
	params->p.height = height;

	WRITE_VREG(HEVC_PARSER_PICTURE_SIZE, (height << 16) | width);
#ifdef DUAL_DECODE
#else
	if (pbi->front_back_mode == 1)
		WRITE_VREG(HEVC_ASSIST_PIC_SIZE_FB_READ, (height << 16) | width);
#endif
	if (pbi->mmu_enable && ((pbi->double_write_mode & 0x10) == 0)
#ifdef NEW_FB_CODE
			&& (pbi->front_back_mode != 1) && (pbi->front_back_mode != 3)
#endif
	) {
		/*if (cm->prev_fb_idx >= 0) release_unused_4k(cm->prev_fb_idx);
		 *cm->prev_fb_idx = cm->new_fb_idx;
		 */
	/*	pr_info
	 *	("[DEBUG DEBUG]Before alloc_mmu,
	 *	prev_fb_idx : %d, new_fb_idx : %d\n",
	 *	cm->prev_fb_idx, cm->new_fb_idx);
	 */
		ret = vp9_alloc_mmu(pbi, cm->new_fb_idx,
				params->p.width, params->p.height,
		params->p.bit_depth, mmu_index_adr);
		if (ret != 0) {
			vp9_err(pbi, 0, "can't alloc need mmu,idx %d\n",
				cm->new_fb_idx);
			return ret;
		}
		cm->cur_fb_idx_mmu = cm->new_fb_idx;
	}
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable && (mmu_dw_index_adr != NULL)
#ifdef NEW_FB_CODE
			&& (pbi->front_back_mode != 1) && (pbi->front_back_mode != 3)
#endif
	) {
		ret = vp9_alloc_mmu_dw(pbi, cm->new_fb_idx,
			params->p.width, params->p.height,
			params->p.bit_depth, mmu_dw_index_adr);
		if (ret != 0) {
			vp9_err(pbi, 0, "can't alloc need mmu dw,idx %d\n",
				cm->new_fb_idx);
			return ret;
		}
	}
#endif
	/*Check to make sure at least one of frames that this frame references
	 *has valid dimensions.
	 */
	for (i = 0; i < REFS_PER_FRAME; ++i) {
		struct RefBuffer_s * const ref_frame = &cm->frame_refs[i];

		has_valid_ref_frame |=
			valid_ref_frame_size(ref_frame->buf->y_crop_width,
			ref_frame->buf->y_crop_height,
			width, height);
	}
	if (!has_valid_ref_frame) {
		vp9_err(pbi, 0, "Error: Referenced frame has invalid size\n");
		return -1;
	}
#if 0
	for (i = 0; i < REFS_PER_FRAME; ++i) {
			struct RefBuffer_s * const ref_frame =
							&cm->frame_refs[i];
			if (!valid_ref_frame_img_fmt(
				ref_frame->buf->bit_depth,
				ref_frame->buf->subsampling_x,
				ref_frame->buf->subsampling_y,
				cm->bit_depth,
				cm->subsampling_x,
				cm->subsampling_y))
				vp9_err(pbi, 0, "Referenced frame incompatible color fmt\n");
				return -1;
	}
#endif
	resize_context_buffers(pbi, cm, width, height);
	setup_display_size(pbi, cm, params, print_header_info);

#if 0
	lock_buffer_pool(pool);
	if (vp9_realloc_frame_buffer(
		get_frame_new_buffer(cm), cm->width, cm->height,
		cm->subsampling_x, cm->subsampling_y,
#if CONFIG_VP9_HIGHBITDEPTH
		cm->use_highbitdepth,
#endif
		VP9_DEC_BORDER_IN_PIXELS,
		cm->byte_alignment,
		&pool->frame_bufs[cm->new_fb_idx].raw_frame_buffer,
		pool->get_fb_cb,
		pool->cb_priv)) {
		unlock_buffer_pool(pool);
		vpx_internal_error(&cm->error, VPX_CODEC_MEM_ERROR,
		"Failed to allocate frame buffer");
	}
	unlock_buffer_pool(pool);
#else
	/* porting */
	ybf = get_frame_new_buffer(cm);
	if (!ybf)
		return -1;

	ybf->y_crop_width = width;
	ybf->y_crop_height = height;
	ybf->bit_depth = params->p.bit_depth;
#endif
	pool->frame_bufs[cm->new_fb_idx].buf.subsampling_x = cm->subsampling_x;
	pool->frame_bufs[cm->new_fb_idx].buf.subsampling_y = cm->subsampling_y;
	pool->frame_bufs[cm->new_fb_idx].buf.bit_depth =
						(unsigned int)cm->bit_depth;
	pool->frame_bufs[cm->new_fb_idx].buf.color_space = cm->color_space;
	return ret;
}

static inline bool close_to(int a, int b, int m)
{
	return (abs(a - b) < m) ? true : false;
}

#ifdef NEW_FB_CODE
static void reset_process_time_back(struct VP9Decoder_s *pbi)
{
	if (pbi->start_process_time_back) {
		unsigned int process_time =
			1000 * (jiffies - pbi->start_process_time_back) / HZ;
		pbi->start_process_time_back = 0;
		if (process_time > max_process_time_back[pbi->index])
			max_process_time_back[pbi->index] = process_time;
	}
}

static void start_process_time_back(struct VP9Decoder_s *pbi)
{
	pbi->start_process_time_back = jiffies;
	pbi->decode_timeout_count_back = 2;
}

static void timeout_process_back(struct VP9Decoder_s *pbi)
{
	pbi->timeout_num_back++;

	if (pbi->front_back_mode == 1) {
		WRITE_VREG(pbi->backend_ASSIST_MBOX0_MASK, 0);
		amhevc_stop_b();
	}
	else if (fb_ucode_debug == 1)
		amhevc_stop();

	vp9_print(pbi,
		0, "%s decoder timeout\n", __func__);

	reset_process_time_back(pbi);
	pbi->dec_back_result = DEC_BACK_RESULT_TIMEOUT;
	vdec_schedule_work(&pbi->work_back);
}
#endif

#ifdef MULTI_INSTANCE_SUPPORT
static int vp9_print_cont(struct VP9Decoder_s *pbi,
	int flag, const char *fmt, ...)
{
	unsigned char buf[HEVC_PRINT_BUF];
	int len = 0;

	if (pbi == NULL ||
		(flag == 0) ||
		(debug & flag)) {
		va_list args;

		va_start(args, fmt);
		vsnprintf(buf + len, HEVC_PRINT_BUF - len, fmt, args);
		pr_cont("%s", buf);
		va_end(args);
	}
	return 0;
}

static void trigger_schedule(struct VP9Decoder_s *pbi)
{
	if (pbi->is_used_v4l) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);

		if (ctx->param_sets_from_ucode &&
			!pbi->v4l_params_parsed)
			vdec_v4l_write_frame_sync(ctx);
	}

	if (pbi->vdec_cb)
		pbi->vdec_cb(hw_to_vdec(pbi), pbi->vdec_cb_arg, CORE_MASK_HEVC);
}

static void reset_process_time(struct VP9Decoder_s *pbi)
{
	if (pbi->start_process_time) {
		//unsigned process_time =
			//1000 * (jiffies - pbi->start_process_time) / HZ;
		pbi->start_process_time = 0;
		//if (process_time > max_process_time[pbi->index])
			//max_process_time[pbi->index] = process_time;
	}
}

static void start_process_time(struct VP9Decoder_s *pbi)
{
	pbi->start_process_time = jiffies;
	pbi->decode_timeout_count = 0;
	pbi->last_lcu_idx = 0;
}

static void timeout_process(struct VP9Decoder_s *pbi)
{
	pbi->timeout_num++;
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1) {
		amhevc_stop_f();
	} else
#endif
	amhevc_stop();

	vp9_print(pbi,
		0, "%s decoder timeout\n", __func__);

	pbi->dec_result = DEC_RESULT_DONE;
	reset_process_time(pbi);
	vdec_schedule_work(&pbi->work);
}

static u32 get_valid_double_write_mode(struct VP9Decoder_s *pbi)
{
	u32 dw = ((double_write_mode & 0x80000000) == 0) ?
		pbi->double_write_mode :
		(double_write_mode & 0x7fffffff);
	if (dw & 0x20) {
		if ((get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T3)
			&& ((dw & 0xf) == 2 || (dw & 0xf) == 3)) {
			vp9_err(pbi, 0, "MMU double write 1:4 not supported !!!\n");
			dw = 0;
		}
	}
	return dw;
}

static int get_double_write_mode(struct VP9Decoder_s *pbi)
{
	u32 valid_dw_mode = get_valid_double_write_mode(pbi) & 0xffff;
	u32 dw;
	int w, h;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config;

	/* mask for supporting double write value bigger than 0x100 */
	if (valid_dw_mode & 0xffffff00) {
		if (!cm->cur_frame)
			return 1;/*no valid frame,*/
		cur_pic_config = &cm->cur_frame->buf;
		w = cur_pic_config->y_crop_width;
		h = cur_pic_config->y_crop_height;

		dw = 0x1; /*1:1*/
		switch (valid_dw_mode) {
		case 0x100:
			if (w * h > 1920 * 1088)
				dw = 0x4; /*1:2*/
			break;
		case 0x200:
			if (w * h > 1920 * 1088)
				dw = 0x2; /*1:4*/
			break;
		case 0x300:
			if (w * h > 1280 * 768)
				dw = 0x4; /*1:2*/
			break;
		default:
			break;
		}
		return dw;
	}

	return valid_dw_mode;
}

#ifdef OW_TRIPLE_WRITE
static int get_triple_write_mode(struct VP9Decoder_s *pbi)
{
	int tw = ((triple_write_mode & 0x80000000) == 0) ?
		pbi->triple_write_mode : (triple_write_mode & 0x7fffffff);

	return (tw & 0xffff);
}
#endif

#ifdef P010_ENABLE
static __inline__ bool is_dw_p010(struct VP9Decoder_s *pbi)
{
	int a = (double_write_mode & 0x80000000) ? (double_write_mode & 0x10000) : 0;

	return ((pbi->double_write_mode & 0x10000) || a);
}

static __inline__ bool is_tw_p010(struct VP9Decoder_s *pbi)
{
	int a = (triple_write_mode & 0x80000000) ? (triple_write_mode & 0x10000) : 0;

	return ((pbi->triple_write_mode & 0x10000) || a);
}

#else
static __inline__ bool is_dw_p010(struct VP9Decoder_s *pbi)
{
	return 0;
}

static __inline__ bool is_tw_p010(struct VP9Decoder_s *pbi)
{
	return 0;
}
#endif

/* for double write buf alloc */
static int get_double_write_mode_init(struct VP9Decoder_s *pbi)
{
	u32 valid_dw_mode = get_valid_double_write_mode(pbi);
	u32 dw;
	int w = pbi->init_pic_w;
	int h = pbi->init_pic_h;

	dw = 0x1; /*1:1*/
	switch (valid_dw_mode) {
	case 0x100:
		if (w > 1920 && h > 1088)
			dw = 0x4; /*1:2*/
		break;
	case 0x200:
		if (w > 1920 && h > 1088)
			dw = 0x2; /*1:4*/
		break;
	case 0x300:
		if (w > 1280 && h > 768)
			dw = 0x4; /*1:2*/
		break;
	default:
		dw = valid_dw_mode;
		break;
	}
	return dw;
}
#endif

//#define	MAX_4K_NUM		0x1200

/* return page number */
static int vp9_mmu_page_num(struct VP9Decoder_s *pbi,
		int w, int h, int save_mode)
{
	int picture_size;
	int cur_mmu_4k_number, max_frame_num;

	picture_size = compute_losless_comp_body_size(pbi, w, h, save_mode);
	cur_mmu_4k_number = ((picture_size + (PAGE_SIZE - 1)) >> PAGE_SHIFT);

	max_frame_num = (vvp9_frame_mmu_map_size(pbi) >> 2);

	if (cur_mmu_4k_number > max_frame_num) {
		vp9_err(pbi, 0, "over max !! cur_mmu_4k_number 0x%x width %d height %d\n",
			cur_mmu_4k_number, w, h);
		return -1;
	}

	return cur_mmu_4k_number;
}

static struct internal_comp_buf* v4lfb_to_icomp_buf(
		struct VP9Decoder_s *pbi,
		struct aml_buf *aml_buf)
{
	struct aml_v4l2_buf *aml_vb = NULL;
	struct aml_vcodec_ctx * v4l2_ctx = pbi->v4l2_ctx;

	aml_vb = container_of(&aml_buf, struct aml_v4l2_buf, aml_buf);
	return &v4l2_ctx->comp_bufs[aml_vb->internal_index];
}

static struct internal_comp_buf* index_to_icomp_buf(
		struct VP9Decoder_s *pbi, int index)
{
	struct aml_v4l2_buf *aml_vb = NULL;
	struct aml_vcodec_ctx * v4l2_ctx = pbi->v4l2_ctx;
	struct aml_buf *aml_buf = NULL;

	aml_buf = (struct aml_buf *)
		pbi->m_BUF[index].v4l_ref_buf_addr;
	aml_vb = container_of(&aml_buf, struct aml_v4l2_buf, aml_buf);
	return &v4l2_ctx->comp_bufs[aml_vb->internal_index];
}

int vp9_alloc_mmu(
	struct VP9Decoder_s *pbi,
	int cur_buf_idx,
	int pic_width,
	int pic_height,
	unsigned short bit_depth,
	unsigned int *mmu_index_adr)
{
	int ret;
	int bit_depth_10 = (bit_depth == VPX_BITS_10);
	int cur_mmu_4k_number;

	if (get_double_write_mode(pbi) == 0x10)
		return 0;

	if (bit_depth >= VPX_BITS_12) {
		pbi->fatal_error = DECODER_FATAL_ERROR_SIZE_OVERFLOW;
		vp9_err(pbi, 0, "fatal_error, un support bit depth 12!\n\n");
		return -1;
	}

	cur_mmu_4k_number = vp9_mmu_page_num(pbi,
				pic_width,
				pic_height,
				bit_depth_10);
	if (cur_mmu_4k_number < 0)
		return -1;

	if (pbi->is_used_v4l) {
		struct internal_comp_buf *ibuf =
			index_to_icomp_buf(pbi, cur_buf_idx);

		ret = decoder_mmu_box_alloc_idx(
				ibuf->mmu_box,
				ibuf->index,
				ibuf->frame_buffer_size,
				mmu_index_adr);
	} else {
		ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
		ret = decoder_mmu_box_alloc_idx(
				pbi->mmu_box,
				cur_buf_idx,
				cur_mmu_4k_number,
				mmu_index_adr);
		ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);
	}

	return ret;
}

#ifdef VP9_10B_MMU_DW
int vp9_alloc_mmu_dw(
	struct VP9Decoder_s *pbi,
	int cur_buf_idx,
	int pic_width,
	int pic_height,
	unsigned short bit_depth,
	unsigned int *mmu_index_adr)
{
	int ret;
	int bit_depth_10 = (bit_depth == VPX_BITS_10);
	int cur_mmu_4k_number;

	if (pbi->is_used_v4l)
		return -1;

	if (get_double_write_mode(pbi) == 0x10)
		return 0;

	if (bit_depth >= VPX_BITS_12) {
		pbi->fatal_error = DECODER_FATAL_ERROR_SIZE_OVERFLOW;
		vp9_err(pbi, 0, "fatal_error, un support bit depth 12!\n\n");
		return -1;
	}

	cur_mmu_4k_number = vp9_mmu_page_num(pbi,
				pic_width,
				pic_height,
				bit_depth_10);
	if (cur_mmu_4k_number < 0)
		return -1;

	ret = decoder_mmu_box_alloc_idx(
			pbi->mmu_box_dw,
			cur_buf_idx,
			cur_mmu_4k_number,
			mmu_index_adr);

	return ret;
}

#endif

#ifndef MV_USE_FIXED_BUF
static void dealloc_mv_bufs(struct VP9Decoder_s *pbi)
{
	int i;
	for (i = 0; i < MV_BUFFER_NUM; i++) {
		if (pbi->m_mv_BUF[i].start_adr) {
			vp9_print(pbi, VP9_DEBUG_BUFMGR,
				"dealloc mv buf(%d) adr %ld size 0x%x used_flag %d\n",
				i, pbi->m_mv_BUF[i].start_adr,
				pbi->m_mv_BUF[i].size,
				pbi->m_mv_BUF[i].used_flag);
			decoder_bmmu_box_free_idx(
				pbi->bmmu_box,
				MV_BUFFER_IDX(i));
			pbi->m_mv_BUF[i].start_adr = 0;
			pbi->m_mv_BUF[i].size = 0;
			pbi->m_mv_BUF[i].used_flag = 0;
		}
	}
}

static int alloc_mv_buf(struct VP9Decoder_s *pbi,
	int i, int size)
{
	int ret = 0;

	if (pbi->m_mv_BUF[i].start_adr &&
		size > pbi->m_mv_BUF[i].size) {
		dealloc_mv_bufs(pbi);
	} else if (pbi->m_mv_BUF[i].start_adr)
		return 0;

	if (decoder_bmmu_box_alloc_buf_phy
		(pbi->bmmu_box,
		MV_BUFFER_IDX(i), size,
		DRIVER_NAME,
		&pbi->m_mv_BUF[i].start_adr) < 0) {
		pbi->m_mv_BUF[i].start_adr = 0;
		ret = -1;
	} else {
		pbi->m_mv_BUF[i].size = size;
		pbi->m_mv_BUF[i].used_flag = 0;
		ret = 0;
		vp9_print(pbi, VP9_DEBUG_BUFMGR,
			"MV Buffer %d: start_adr %px size %x\n",
			i,
			(void *)pbi->m_mv_BUF[i].start_adr,
			pbi->m_mv_BUF[i].size);
	}
	return ret;
}

static int cal_mv_buf_size(struct VP9Decoder_s *pbi, int pic_width, int pic_height)
{
	int lcu_size = 64; /*fixed 64*/
	int pic_width_64 = (pic_width + 63) & (~0x3f);
	int pic_height_32 = (pic_height + 31) & (~0x1f);
	int pic_width_lcu  = (pic_width_64 % lcu_size) ?
				pic_width_64 / lcu_size  + 1
				: pic_width_64 / lcu_size;
	int pic_height_lcu = (pic_height_32 % lcu_size) ?
				pic_height_32 / lcu_size + 1
				: pic_height_32 / lcu_size;
	int lcu_total       = pic_width_lcu * pic_height_lcu;
	int size_a = lcu_total * 36 * 16;
	int size_b = pic_width_lcu * 16 *
		((pic_height_lcu >> 3) + (pic_height_lcu & 0x7));
	int size = (size_a + size_b + 0xffff) &
		(~0xffff);

	return size;
}

static int init_mv_buf_list(struct VP9Decoder_s *pbi)
{
	int i;
	int ret = 0;
	int count = 2;
	int pic_width = pbi->init_pic_w;
	int pic_height = pbi->init_pic_h;
	int size = cal_mv_buf_size(pbi, pic_width, pic_height);

	if (mv_buf_dynamic_alloc)
		return 0;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s w:%d, h:%d, count: %d\n",
		__func__, pbi->init_pic_w, pbi->init_pic_h, count);

	for (i = 0; i < count; i++) {
		if (alloc_mv_buf(pbi, i, size) < 0) {
			ret = -1;
			break;
		}
	}
	return ret;
}

static int get_mv_buf(struct VP9Decoder_s *pbi,
		struct PIC_BUFFER_CONFIG_s *pic_config)
{
	int i;
	int ret = -1;
	if (mv_buf_dynamic_alloc) {
		union param_u *params = &pbi->vp9_param;
		int size = cal_mv_buf_size(pbi,
			params->p.width, params->p.height);
		for (i = 0; i < MV_BUFFER_NUM; i++) {
			if (pbi->m_mv_BUF[i].start_adr == 0) {
				ret = i;
				break;
			}
		}
		if (i == MV_BUFFER_NUM) {
			vp9_err(pbi, 0, "%s: Error, mv buf MV_BUFFER_NUM is not enough\n", __func__);
			return ret;
		}

		if (alloc_mv_buf(pbi, ret, size) >= 0) {
			pic_config->mv_buf_index = ret;
			pic_config->mpred_mv_wr_start_addr = pbi->m_mv_BUF[ret].start_adr;
			pic_config->mv_size = size;

			vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
				"%s alloc => %d (%ld) size 0x%x\n",
				__func__, ret,
				pic_config->mpred_mv_wr_start_addr,
				pic_config->mv_size);
		} else {
			vp9_err(pbi, 0, "%s: Error, mv buf alloc fail\n", __func__);
		}
		return ret;
	}

	for (i = 0; i < MV_BUFFER_NUM; i++) {
		if (pbi->m_mv_BUF[i].start_adr &&
			pbi->m_mv_BUF[i].used_flag == 0) {
			pbi->m_mv_BUF[i].used_flag = 1;
			ret = i;
			break;
		}
	}

	if (ret >= 0) {
		pic_config->mv_buf_index = ret;
		pic_config->mpred_mv_wr_start_addr = pbi->m_mv_BUF[ret].start_adr;
		pic_config->mv_size = pbi->m_mv_BUF[ret].size;
		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
			"%s => %d (%lx) size 0x%x\n",
			__func__, ret,
			pic_config->mpred_mv_wr_start_addr,
			pic_config->mv_size);
	} else {
		vp9_err(pbi, 0, "%s: Error, mv buf is not enough\n", __func__);
	}
	return ret;
}

static void put_mv_buf(struct VP9Decoder_s *pbi,
				int *mv_buf_index)
{
	int i = *mv_buf_index;
	if (i >= MV_BUFFER_NUM) {
		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
			"%s: index %d beyond range\n",
			__func__, i);
		return;
	}

	if (mv_buf_dynamic_alloc) {
		if (pbi->m_mv_BUF[i].start_adr) {
			vp9_print(pbi, VP9_DEBUG_BUFMGR,
				"dealloc mv buf(%d) adr %ld size 0x%x used_flag %d\n",
				i, pbi->m_mv_BUF[i].start_adr,
				pbi->m_mv_BUF[i].size,
				pbi->m_mv_BUF[i].used_flag);
			decoder_bmmu_box_free_idx(
				pbi->bmmu_box,
				MV_BUFFER_IDX(i));
			pbi->m_mv_BUF[i].start_adr = 0;
			pbi->m_mv_BUF[i].size = 0;
			pbi->m_mv_BUF[i].used_flag = 0;
		}
		*mv_buf_index = -1;
		return;
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "%s(%d): used_flag(%d)\n",
		__func__, i,
		pbi->m_mv_BUF[i].used_flag);

	*mv_buf_index = -1;
	if (pbi->m_mv_BUF[i].start_adr &&
		pbi->m_mv_BUF[i].used_flag)
		pbi->m_mv_BUF[i].used_flag = 0;
}

static void	put_un_used_mv_bufs(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	int i;
	for (i = 0; i < pbi->used_buf_num; ++i) {
#if 0
		if ((frame_bufs[i].ref_count == 0) &&
			(frame_bufs[i].buf.index != -1) &&
			(frame_bufs[i].buf.mv_buf_index >= 0)
			)
#else
		if ((&frame_bufs[i] != cm->prev_frame) &&
			(frame_bufs[i].buf.index != -1) &&
			(frame_bufs[i].buf.mv_buf_index >= 0)
			)
#endif

			put_mv_buf(pbi, &frame_bufs[i].buf.mv_buf_index);
	}
}

#ifdef SUPPORT_FB_DECODING
static bool mv_buf_available(struct VP9Decoder_s *pbi)
{
	int i;
	bool ret = 0;
	for (i = 0; i < MV_BUFFER_NUM; i++) {
		if (pbi->m_mv_BUF[i].start_adr &&
			pbi->m_mv_BUF[i].used_flag == 0) {
			ret = 1;
			break;
		}
	}
	return ret;
}
#endif
#endif

#ifdef SUPPORT_FB_DECODING
static void init_stage_buf(struct VP9Decoder_s *pbi)
{
	uint i;
	for (i = 0; i < STAGE_MAX_BUFFERS
		&& i < stage_buf_num; i++) {
		pbi->stage_bufs[i] =
			vmalloc(sizeof(struct stage_buf_s));
		if (pbi->stage_bufs[i] == NULL) {
			vp9_print(pbi,
				0, "%s vmalloc fail\n", __func__);
			break;
		}
		pbi->stage_bufs[i]->index = i;
	}
	pbi->used_stage_buf_num = i;
	pbi->s1_pos = 0;
	pbi->s2_pos = 0;
	pbi->s1_buf = NULL;
	pbi->s2_buf = NULL;
	pbi->s1_mv_buf_index = FRAME_BUFFERS;
	pbi->s1_mv_buf_index_pre = FRAME_BUFFERS;
	pbi->s1_mv_buf_index_pre_pre = FRAME_BUFFERS;

	if (pbi->used_stage_buf_num > 0)
		vp9_print(pbi,
			0, "%s 2 stage decoding buf %d\n",
			__func__,
			pbi->used_stage_buf_num);
}

static void uninit_stage_buf(struct VP9Decoder_s *pbi)
{
	int i;
	for (i = 0; i < pbi->used_stage_buf_num; i++) {
		if (pbi->stage_bufs[i])
			vfree(pbi->stage_bufs[i]);
		pbi->stage_bufs[i] = NULL;
	}
	pbi->used_stage_buf_num = 0;
	pbi->s1_pos = 0;
	pbi->s2_pos = 0;
	pbi->s1_buf = NULL;
	pbi->s2_buf = NULL;
}

static int get_s1_buf(
	struct VP9Decoder_s *pbi)
{
	struct stage_buf_s *buf = NULL;
	int ret = -1;
	int buf_page_num = MAX_STAGE_PAGE_NUM;
	int next_s1_pos = pbi->s1_pos + 1;

	if (next_s1_pos >= pbi->used_stage_buf_num)
		next_s1_pos = 0;
	if (next_s1_pos == pbi->s2_pos) {
		pbi->s1_buf = NULL;
		return ret;
	}

	buf = pbi->stage_bufs[pbi->s1_pos];
	ret = decoder_mmu_box_alloc_idx(
		pbi->mmu_box,
		buf->index,
		buf_page_num,
		pbi->stage_mmu_map_addr);
	if (ret < 0) {
		vp9_print(pbi, 0,
			"%s decoder_mmu_box_alloc fail for index %d (s1_pos %d s2_pos %d)\n",
			__func__, buf->index,
			pbi->s1_pos, pbi->s2_pos);
		buf = NULL;
	} else {
		vp9_print(pbi, VP9_DEBUG_2_STAGE,
			"%s decoder_mmu_box_alloc %d page for index %d (s1_pos %d s2_pos %d)\n",
			__func__, buf_page_num, buf->index,
			pbi->s1_pos, pbi->s2_pos);
	}
	pbi->s1_buf = buf;
	return ret;
}

static void inc_s1_pos(struct VP9Decoder_s *pbi)
{
	struct stage_buf_s *buf =
		pbi->stage_bufs[pbi->s1_pos];

	int used_page_num =
#ifdef FB_DECODING_TEST_SCHEDULE
		MAX_STAGE_PAGE_NUM/2;
#else
		(READ_VREG(HEVC_ASSIST_HED_FB_W_CTL) >> 16);
#endif
	decoder_mmu_box_free_idx_tail(pbi->mmu_box,
		FRAME_BUFFERS + buf->index, used_page_num);

	pbi->s1_pos++;
	if (pbi->s1_pos >= pbi->used_stage_buf_num)
		pbi->s1_pos = 0;

	vp9_print(pbi, VP9_DEBUG_2_STAGE,
		"%s (used_page_num %d) for index %d (s1_pos %d s2_pos %d)\n",
		__func__, used_page_num, buf->index,
		pbi->s1_pos, pbi->s2_pos);
}

#define s2_buf_available(pbi) (pbi->s1_pos != pbi->s2_pos)

static int get_s2_buf(
	struct VP9Decoder_s *pbi)
{
	int ret = -1;
	struct stage_buf_s *buf = NULL;
	if (s2_buf_available(pbi)) {
		buf = pbi->stage_bufs[pbi->s2_pos];
		vp9_print(pbi, VP9_DEBUG_2_STAGE,
			"%s for index %d (s1_pos %d s2_pos %d)\n",
			__func__, buf->index,
			pbi->s1_pos, pbi->s2_pos);
		pbi->s2_buf = buf;
		ret = 0;
	}
	return ret;
}

static void inc_s2_pos(struct VP9Decoder_s *pbi)
{
	struct stage_buf_s *buf =
		pbi->stage_bufs[pbi->s2_pos];
	decoder_mmu_box_free_idx(pbi->mmu_box,
		FRAME_BUFFERS + buf->index);
	pbi->s2_pos++;
	if (pbi->s2_pos >= pbi->used_stage_buf_num)
		pbi->s2_pos = 0;
	vp9_print(pbi, VP9_DEBUG_2_STAGE,
		"%s for index %d (s1_pos %d s2_pos %d)\n",
		__func__, buf->index,
		pbi->s1_pos, pbi->s2_pos);
}

static int get_free_stage_buf_num(struct VP9Decoder_s *pbi)
{
	int num;
	if (pbi->s1_pos >= pbi->s2_pos)
		num = pbi->used_stage_buf_num -
			(pbi->s1_pos - pbi->s2_pos) - 1;
	else
		num = (pbi->s2_pos - pbi->s1_pos) - 1;
	return num;
}

#ifndef FB_DECODING_TEST_SCHEDULE
static DEFINE_SPINLOCK(fb_core_spin_lock);

static u8 is_s2_decoding_finished(struct VP9Decoder_s *pbi)
{
	/* to do: VLSI review
		completion of last LCU decoding in BACK
	 */
	return 1;
}

static void start_s1_decoding(struct VP9Decoder_s *pbi)
{
	/* to do: VLSI review
		after parser, how to start LCU decoding in BACK
	*/
}

static void fb_reset_core(struct vdec_s *vdec, u32 mask)
{
	/* to do: VLSI review
		1. how to disconnect DMC for FRONT and BACK
		2. reset bit 13, 24, FRONT or BACK ??
	*/

	unsigned long flags;
	u32 reset_bits = 0;
	if (mask & HW_MASK_FRONT)
		WRITE_VREG(HEVC_STREAM_CONTROL, 0);
	spin_lock_irqsave(&fb_core_spin_lock, flags);
	codec_dmcbus_write(DMC_REQ_CTRL,
		codec_dmcbus_read(DMC_REQ_CTRL) & (~(1 << 4)));
	spin_unlock_irqrestore(&fb_core_spin_lock, flags);

	while (!(codec_dmcbus_read(DMC_CHAN_STS)
		& (1 << 4)))
		;

	if ((mask & HW_MASK_FRONT) &&
		input_frame_based(vdec))
		WRITE_VREG(HEVC_STREAM_CONTROL, 0);

		/*
	 * 2: assist
	 * 3: parser
	 * 4: parser_state
	 * 8: dblk
	 * 11:mcpu
	 * 12:ccpu
	 * 13:ddr
	 * 14:iqit
	 * 15:ipp
	 * 17:qdct
	 * 18:mpred
	 * 19:sao
	 * 24:hevc_afifo
	 */
	if (mask & HW_MASK_FRONT) {
		reset_bits =
		(1<<3)|(1<<4)|(1<<11)|
		(1<<12)|(1<<18);
	}
	if (mask & HW_MASK_BACK) {
		reset_bits =
		(1<<8)|(1<<13)|(1<<14)|(1<<15)|
		(1<<17)|(1<<19)|(1<<24);
	}
	WRITE_VREG(DOS_SW_RESET3, reset_bits);
#if 0
		(1<<3)|(1<<4)|(1<<8)|(1<<11)|
		(1<<12)|(1<<13)|(1<<14)|(1<<15)|
		(1<<17)|(1<<18)|(1<<19)|(1<<24);
#endif
	WRITE_VREG(DOS_SW_RESET3, 0);

	spin_lock_irqsave(&fb_core_spin_lock, flags);
	codec_dmcbus_write(DMC_REQ_CTRL,
		codec_dmcbus_read(DMC_REQ_CTRL) | (1 << 4));
	spin_unlock_irqrestore(&fb_core_spin_lock, flags);

}
#endif

#endif

static void init_pic_list_hw(struct VP9Decoder_s *pbi);

static int get_free_fb(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	int i;
	unsigned long flags;

	lock_buffer_pool(cm->buffer_pool, flags);
	if (debug & VP9_DEBUG_BUFMGR_MORE) {
		for (i = 0; i < pbi->used_buf_num; ++i) {
			vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,"%s:%d, ref_count %d vf_ref %d index %d\n",
				__func__, i, frame_bufs[i].ref_count,
				frame_bufs[i].buf.vf_ref,
				frame_bufs[i].buf.index);
		}
	}
	for (i = 0; i < pbi->used_buf_num; ++i) {
		if ((frame_bufs[i].ref_count == 0) &&
			(frame_bufs[i].buf.vf_ref == 0) &&
			(frame_bufs[i].buf.index != -1) &&
			(cm->cur_frame != &frame_bufs[i])
#ifdef NEW_FRONT_BACK_CODE
			&& (frame_bufs[i].buf.backend_ref == 0)
#endif
			)
			break;
	}
	if (i != pbi->used_buf_num) {
		frame_bufs[i].ref_count = 1;
		/*pr_info("[MMU DEBUG 1] set ref_count[%d] : %d\n",
					i, frame_bufs[i].ref_count);*/
	} else {
		/* Reset i to be INVALID_IDX to indicate
			no free buffer found*/
		i = INVALID_IDX;
	}

	unlock_buffer_pool(cm->buffer_pool, flags);
	return i;
}

static void update_hide_frame_timestamp(struct VP9Decoder_s *pbi)
{
	struct RefCntBuffer_s *const frame_bufs =
		pbi->common.buffer_pool->frame_bufs;
	int i;

	for (i = 0; i < pbi->used_buf_num; ++i) {
		if ((!frame_bufs[i].show_frame) &&
			(!frame_bufs[i].buf.vf_ref) &&
			(frame_bufs[i].buf.BUF_index != -1)) {
			frame_bufs[i].buf.timestamp = pbi->chunk->timestamp;
			vp9_print(pbi, VP9_DEBUG_OUT_PTS,
				"%s, update %d hide frame ts: %lld\n",
				__func__, i, frame_bufs[i].buf.timestamp);
		}
	}
}

static int get_free_fb_idx(struct VP9Decoder_s *pbi)
{
	int i;
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;

	for (i = 0; i < pbi->used_buf_num; ++i) {
		if ((frame_bufs[i].ref_count == 0) &&
			(frame_bufs[i].buf.vf_ref == 0))
			break;
	}

	return i;
}

static int v4l_get_free_fb(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	struct aml_vcodec_ctx * v4l = pbi->v4l2_ctx;
	struct v4l_buff_pool *pool = &v4l->cap_pool;
	struct PIC_BUFFER_CONFIG_s *pic = NULL;
	struct PIC_BUFFER_CONFIG_s *free_pic = NULL;
	ulong flags;
	int idx, i;

	lock_buffer_pool(cm->buffer_pool, flags);

	for (i = 0; i < pool->in; ++i) {
		u32 state = (pool->seq[i] >> 16);
		u32 index = (pool->seq[i] & 0xffff);

		switch (state) {
		case V4L_CAP_BUFF_IN_DEC:
			pic = &frame_bufs[i].buf;
			if ((frame_bufs[i].ref_count == 0) &&
				(pic->vf_ref == 0) &&
				(pic->index != -1) &&
				pic->cma_alloc_addr) {
				free_pic = pic;
			}
			break;
		case V4L_CAP_BUFF_IN_M2M:
			idx = get_free_fb_idx(pbi);
			pic = &frame_bufs[idx].buf;
			pic->y_crop_width = pbi->frame_width;
			pic->y_crop_height = pbi->frame_height;
			pbi->buffer_wrap[idx] = index;
			if (!v4l_alloc_and_config_pic(pbi, pic)) {
				set_canvas(pbi, pic);
				init_pic_list_hw(pbi);
				free_pic = pic;
			}
			break;
		default:
			break;
		}

		if (free_pic) {
			frame_bufs[i].ref_count = 1;
			break;
		}
	}

	if (free_pic && pbi->chunk) {
		free_pic->timestamp = pbi->chunk->timestamp;
		update_hide_frame_timestamp(pbi);
	}

	unlock_buffer_pool(cm->buffer_pool, flags);

	if (free_pic) {
		struct aml_buf *aml_buf =
			(struct aml_buf *)
			pbi->m_BUF[i].v4l_ref_buf_addr;

		aml_buf->state = FB_ST_DECODER;
	}

	if (free_pic) {
		vp9_print(pbi, VP9_DEBUG_OUT_PTS, "%s, idx: %d, ts: %lld\n",
			__func__, free_pic->index, free_pic->timestamp);
	} else {
		vp9_print(pbi, VP9_DEBUG_OUT_PTS, "%s, vp9 get free pic null\n", __func__);
	}

	return free_pic ? free_pic->index : INVALID_IDX;
}

static int get_free_buf_count(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(pbi->v4l2_ctx);
	int i, free_buf_count = 0;

	if (pbi->is_used_v4l) {
		for (i = 0; i < pbi->used_buf_num; ++i) {
			if ((frame_bufs[i].ref_count == 0) &&
				(frame_bufs[i].buf.vf_ref == 0) &&
				frame_bufs[i].buf.cma_alloc_addr) {
				free_buf_count++;
			}
		}

		if (ctx->cap_pool.dec < pbi->used_buf_num) {
			free_buf_count +=
				v4l2_m2m_num_dst_bufs_ready(ctx->m2m_ctx);
		}

		/* trigger to parse head data. */
		if (!pbi->v4l_params_parsed) {
			free_buf_count = pbi->run_ready_min_buf_num;
		}
	} else {
		for (i = 0; i < pbi->used_buf_num; ++i) {
			if ((frame_bufs[i].ref_count == 0) &&
				(frame_bufs[i].buf.vf_ref == 0) &&
				(frame_bufs[i].buf.index != -1)
#ifdef NEW_FRONT_BACK_CODE
				&& (frame_bufs[i].buf.backend_ref == 0)
#endif
				)
				free_buf_count++;
		}
	}

	return free_buf_count;
}

static void decrease_ref_count(int idx, struct RefCntBuffer_s *const frame_bufs,
					struct BufferPool_s *const pool)
{
	if (idx >= 0) {
		--frame_bufs[idx].ref_count;
		/*pr_info("[MMU DEBUG 7] dec ref_count[%d] : %d\n", idx,
		 *	frame_bufs[idx].ref_count);
		 */
		/*A worker may only get a free framebuffer index when
		 *calling get_free_fb. But the private buffer is not set up
		 *until finish decoding header. So any error happens during
		 *decoding header, the frame_bufs will not have valid priv
		 *buffer.
		 */

		if (frame_bufs[idx].ref_count == 0 &&
			frame_bufs[idx].raw_frame_buffer.priv)
			vp9_release_frame_buffer
			(&frame_bufs[idx].raw_frame_buffer);
	}
}

static void generate_next_ref_frames(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *frame_bufs = cm->buffer_pool->frame_bufs;
	struct BufferPool_s *const pool = cm->buffer_pool;
	int mask, ref_index = 0;
	unsigned long flags;

	/* Generate next_ref_frame_map.*/
	lock_buffer_pool(pool, flags);
	for (mask = pbi->refresh_frame_flags; mask; mask >>= 1) {
		if (mask & 1) {
			cm->next_ref_frame_map[ref_index] = cm->new_fb_idx;
			++frame_bufs[cm->new_fb_idx].ref_count;
			/*pr_info("[MMU DEBUG 4] inc ref_count[%d] : %d\n",
			 *cm->new_fb_idx, frame_bufs[cm->new_fb_idx].ref_count);
			 */
		} else
			cm->next_ref_frame_map[ref_index] =
				cm->ref_frame_map[ref_index];
		/* Current thread holds the reference frame.*/
		if (cm->ref_frame_map[ref_index] >= 0) {
			++frame_bufs[cm->ref_frame_map[ref_index]].ref_count;
			/*pr_info
			 *("[MMU DEBUG 5] inc ref_count[%d] : %d\n",
			 *cm->ref_frame_map[ref_index],
			 *frame_bufs[cm->ref_frame_map[ref_index]].ref_count);
			 */
		}
		++ref_index;
	}

	for (; ref_index < REF_FRAMES; ++ref_index) {
		cm->next_ref_frame_map[ref_index] =
			cm->ref_frame_map[ref_index];
		/* Current thread holds the reference frame.*/
		if (cm->ref_frame_map[ref_index] >= 0) {
			++frame_bufs[cm->ref_frame_map[ref_index]].ref_count;
			/*pr_info("[MMU DEBUG 6] inc ref_count[%d] : %d\n",
			 *cm->ref_frame_map[ref_index],
			 *frame_bufs[cm->ref_frame_map[ref_index]].ref_count);
			 */
		}
	}
	unlock_buffer_pool(pool, flags);
	return;
}

static void refresh_ref_frames(struct VP9Decoder_s *pbi)

{
	struct VP9_Common_s *const cm = &pbi->common;
	struct BufferPool_s *pool = cm->buffer_pool;
	struct RefCntBuffer_s *frame_bufs = cm->buffer_pool->frame_bufs;
	int mask, ref_index = 0;
	unsigned long flags;

	lock_buffer_pool(pool, flags);
	for (mask = pbi->refresh_frame_flags; mask; mask >>= 1) {
		const int old_idx = cm->ref_frame_map[ref_index];
		/*Current thread releases the holding of reference frame.*/
		decrease_ref_count(old_idx, frame_bufs, pool);

		/*Release the reference frame in reference map.*/
		if ((mask & 1) && old_idx >= 0)
			decrease_ref_count(old_idx, frame_bufs, pool);
		cm->ref_frame_map[ref_index] =
			cm->next_ref_frame_map[ref_index];
		++ref_index;
	}

	/*Current thread releases the holding of reference frame.*/
	for (; ref_index < REF_FRAMES && !cm->show_existing_frame;
		++ref_index) {
		const int old_idx = cm->ref_frame_map[ref_index];

		decrease_ref_count(old_idx, frame_bufs, pool);
		cm->ref_frame_map[ref_index] =
			cm->next_ref_frame_map[ref_index];
	}
	unlock_buffer_pool(pool, flags);
	return;
}

int vp9_bufmgr_process(struct VP9Decoder_s *pbi, union param_u *params)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct BufferPool_s *pool = cm->buffer_pool;
	struct RefCntBuffer_s *frame_bufs = cm->buffer_pool->frame_bufs;
	struct PIC_BUFFER_CONFIG_s *pic = NULL;
	int i;
	int ret;

	pbi->ready_for_new_data = 0;

	if ((pbi->has_keyframe == 0) &&
		(params->p.frame_type != KEY_FRAME) &&
		(!params->p.intra_only)) {
		on_no_keyframe_skiped++;
		vp9_print(pbi, 0, "vp9_bufmgr_process no key frame return\n");
		return -2;
	}
	pbi->has_keyframe = 1;
	on_no_keyframe_skiped = 0;
#if 0
	if (pbi->mmu_enable) {
		if (!pbi->m_ins_flag)
			pbi->used_4k_num = (READ_VREG(HEVC_SAO_MMU_STATUS) >> 16);
		if (cm->prev_fb_idx >= 0) {
			decoder_mmu_box_free_idx_tail(pbi->mmu_box,
			cm->prev_fb_idx, pbi->used_4k_num);
		}
	}
#endif
	if (cm->new_fb_idx >= 0
		&& frame_bufs[cm->new_fb_idx].ref_count == 0
#ifdef NEW_FRONT_BACK_CODE
		&& (frame_bufs[cm->new_fb_idx].buf.backend_ref == 0)
#endif
		) {
		vp9_release_frame_buffer
			(&frame_bufs[cm->new_fb_idx].raw_frame_buffer);
	}
	/*pr_info("Before get_free_fb, prev_fb_idx : %d, new_fb_idx : %d\n",
		cm->prev_fb_idx, cm->new_fb_idx);*/
#ifndef MV_USE_FIXED_BUF
	put_un_used_mv_bufs(pbi);
	if (debug & VP9_DEBUG_BUFMGR_DETAIL)
		dump_pic_list(pbi);
#endif
	cm->new_fb_idx = pbi->is_used_v4l ?
		v4l_get_free_fb(pbi) :
		get_free_fb(pbi);
	if (cm->new_fb_idx == INVALID_IDX) {
		vp9_err(pbi, 0, "get_free_fb error\n");
		return -1;
	}

#ifndef MV_USE_FIXED_BUF
#ifdef SUPPORT_FB_DECODING
	if (pbi->used_stage_buf_num == 0) {
#endif
		if (get_mv_buf(pbi,
			&pool->frame_bufs[cm->new_fb_idx].
			buf) < 0) {
			vp9_err(pbi, 0, "get_mv_buf fail\n");
			return -1;
		}
		if (debug & VP9_DEBUG_BUFMGR_DETAIL)
			dump_pic_list(pbi);
#ifdef SUPPORT_FB_DECODING
	}
#endif
#endif
	cm->cur_frame = &pool->frame_bufs[cm->new_fb_idx];
	pool->frame_bufs[cm->new_fb_idx].buf.back_done_mark = 0;

	/*if (debug & VP9_DEBUG_BUFMGR)
		pr_info("[VP9 DEBUG]%s(get_free_fb): %d\n", __func__,
				cm->new_fb_idx);*/

	pbi->cur_buf = &frame_bufs[cm->new_fb_idx];
	if (pbi->mmu_enable) {
		/* moved to after picture size ready
		 *alloc_mmu(cm, params->p.width, params->p.height,
		 *params->p.bit_depth, pbi->frame_mmu_map_addr);
		 */
		cm->prev_fb_idx = cm->new_fb_idx;
	}
	/*read_uncompressed_header()*/
	cm->last_frame_type = cm->frame_type;
	cm->last_intra_only = cm->intra_only;
	cm->profile = params->p.profile;
	if (cm->profile >= MAX_PROFILES) {
		vp9_err(pbi, 0, "Error: Unsupported profile %d\n", cm->profile);
		return -1;
	}
	cm->show_existing_frame = params->p.show_existing_frame;
	if (cm->show_existing_frame) {
		/* Show an existing frame directly.*/
		int frame_to_show_idx = params->p.frame_to_show_idx;
		int frame_to_show;
		unsigned long flags;
		if (frame_to_show_idx >= REF_FRAMES) {
			vp9_print(pbi, 0, "frame_to_show_idx %d exceed max index\n",
					frame_to_show_idx);
			return -1;
		}

		frame_to_show = cm->ref_frame_map[frame_to_show_idx];
		/*pr_info("frame_to_show %d\n", frame_to_show);*/
		lock_buffer_pool(pool, flags);
		if (frame_to_show < 0 ||
			frame_bufs[frame_to_show].ref_count < 1) {
			unlock_buffer_pool(pool, flags);
			vp9_err(pbi, 0, "Error:Buffer %d does not contain a decoded frame",
			frame_to_show);
			return -1;
		}

		ref_cnt_fb(frame_bufs, &cm->new_fb_idx, frame_to_show);
		unlock_buffer_pool(pool, flags);
		pbi->refresh_frame_flags = 0;
		/*cm->lf.filter_level = 0;*/
		cm->show_frame = 1;
		cm->cur_frame->show_frame = 1;

		/*
		 *if (pbi->frame_parallel_decode) {
		 *	for (i = 0; i < REF_FRAMES; ++i)
		 *		cm->next_ref_frame_map[i] =
		 *		cm->ref_frame_map[i];
		 *}
		 */
		/* do not decode, search next start code */
		return 1;
	}
	cm->frame_type = params->p.frame_type;
	cm->show_frame = params->p.show_frame;
	cm->bit_depth = params->p.bit_depth;
	cm->error_resilient_mode = params->p.error_resilient_mode;
	cm->cur_frame->show_frame = cm->show_frame;

	if (cm->frame_type == KEY_FRAME) {
		pbi->refresh_frame_flags = (1 << REF_FRAMES) - 1;

		for (i = 0; i < REFS_PER_FRAME; ++i) {
			cm->frame_refs[i].idx = INVALID_IDX;
			cm->frame_refs[i].buf = NULL;
		}
#ifdef VP9_10B_MMU_DW
		ret = setup_frame_size(pbi,
			cm, params,
			pbi->frame_mmu_map_addr,
			pbi->frame_mmu_dw_map_addr,
			print_header_info);
#else
		ret = setup_frame_size(pbi,
			cm, params,
			pbi->frame_mmu_map_addr,
			NULL,
			print_header_info);
#endif
		if (ret)
			return -1;
		if (pbi->need_resync) {
			memset(&cm->ref_frame_map, -1,
				sizeof(cm->ref_frame_map));
			pbi->need_resync = 0;
		}
	} else {
		cm->intra_only = cm->show_frame ? 0 : params->p.intra_only;
		/*if (print_header_info) {
		 *	if (cm->show_frame)
		 *		pr_info
		 *		("intra_only set to 0 because of show_frame\n");
		 *	else
		 *		pr_info
		 *		("1-bit intra_only read: %d\n", cm->intra_only);
		 *}
		 */

		cm->reset_frame_context = cm->error_resilient_mode ?
			0 : params->p.reset_frame_context;
		if (print_header_info) {
			if (cm->error_resilient_mode)
				vp9_print(pbi, 0, "reset to 0 error_resilient_mode\n");
		else
			vp9_print(pbi, 0, " * 2-bits reset_frame_context read : %d\n",
				cm->reset_frame_context);
		}

		if (cm->intra_only) {
			if (cm->profile > PROFILE_0) {
				/*read_bitdepth_colorspace_sampling(cm,
				 *	rb, print_header_info);
				 */
			} else {
				/*NOTE: The intra-only frame header
				 *does not include the specification
				 *of either the color format or
				 *color sub-sampling
				 *in profile 0. VP9 specifies that the default
				 *color format should be YUV 4:2:0 in this
				 *case (normative).
				 */
				cm->color_space = VPX_CS_BT_601;
				cm->subsampling_y = cm->subsampling_x = 1;
				cm->bit_depth = VPX_BITS_8;
				cm->use_highbitdepth = 0;
			}

			pbi->refresh_frame_flags =
				params->p.refresh_frame_flags;
			/*if (print_header_info)
			 *	pr_info("*%d-bits refresh_frame read:0x%x\n",
			 *	REF_FRAMES, pbi->refresh_frame_flags);
			 */
#ifdef VP9_10B_MMU_DW
			ret = setup_frame_size(pbi,
				cm,
				params,
				pbi->frame_mmu_map_addr,
				pbi->frame_mmu_dw_map_addr,
				print_header_info);
#else
			ret = setup_frame_size(pbi,
				cm,
				params,
				pbi->frame_mmu_map_addr,
				NULL,
				print_header_info);
#endif
			if (ret)
				return -1;
			if (pbi->need_resync) {
				memset(&cm->ref_frame_map, -1,
					sizeof(cm->ref_frame_map));
				pbi->need_resync = 0;
			}
		} else if (pbi->need_resync != 1) {  /* Skip if need resync */
			pbi->refresh_frame_flags =
					params->p.refresh_frame_flags;
			if (print_header_info)
				vp9_print(pbi, 0, "*%d-bits refresh_frame read:0x%x\n",
					REF_FRAMES, pbi->refresh_frame_flags);
			for (i = 0; i < REFS_PER_FRAME; ++i) {
				const int ref =
					(params->p.ref_info >>
					(((REFS_PER_FRAME-i-1)*4)+1))
					& 0x7;
				const int idx =
					cm->ref_frame_map[ref];
				struct RefBuffer_s * const ref_frame =
					&cm->frame_refs[i];
				if (print_header_info)
					vp9_print(pbi, 0, "*%d-bits ref[%d]read:%d\n",
						REF_FRAMES_LOG2, i, ref);
				ref_frame->idx = idx;
				ref_frame->buf = &frame_bufs[idx].buf;
				cm->ref_frame_sign_bias[LAST_FRAME + i]
				= (params->p.ref_info >>
				((REFS_PER_FRAME-i-1)*4)) & 0x1;
				if (print_header_info)
					vp9_print(pbi, 0, "1bit ref_frame_sign_bias");
				/*pr_info
				 *("%dread: %d\n",
				 *LAST_FRAME+i,
				 *cm->ref_frame_sign_bias
				 *[LAST_FRAME + i]);
				 */
				/*pr_info
				 *("[VP9 DEBUG]%s(get ref):%d\n",
				 *__func__, ref_frame->idx);
				 */

			}
#ifdef VP9_10B_MMU_DW
			ret = setup_frame_size_with_refs(
				pbi,
				cm,
				params,
				pbi->frame_mmu_map_addr,
				pbi->frame_mmu_dw_map_addr,
				print_header_info);
#else
			ret = setup_frame_size_with_refs(
				pbi,
				cm,
				params,
				pbi->frame_mmu_map_addr,
				NULL,
				print_header_info);
#endif
			if (ret)
				return -1;
			for (i = 0; i < REFS_PER_FRAME; ++i) {
				/*struct RefBuffer_s *const ref_buf =
				 *&cm->frame_refs[i];
				 */
				/* to do:
				 *vp9_setup_scale_factors_for_frame
				 */
			}
		}
	}

	pic = get_frame_new_buffer(cm);
	if (!pic)
		return -1;

	pic->bit_depth = cm->bit_depth;
	pic->color_space = cm->color_space;
	pic->slice_type = cm->frame_type;

	if (pbi->need_resync) {
		vp9_err(pbi, 0, "Error: Keyframe/intra-only frame required to reset\n");
		return -1;
	}
	generate_next_ref_frames(pbi);
	pbi->hold_ref_buf = 1;

#if 0
	if (frame_is_intra_only(cm) || cm->error_resilient_mode)
		vp9_setup_past_independence(cm);
	setup_loopfilter(&cm->lf, rb, print_header_info);
	setup_quantization(cm, &pbi->mb, rb, print_header_info);
	setup_segmentation(&cm->seg, rb, print_header_info);
	setup_segmentation_dequant(cm, print_header_info);

	setup_tile_info(cm, rb, print_header_info);
	sz = vp9_rb_read_literal(rb, 16);
	if (print_header_info)
		pr_info(" * 16-bits size read : %d (0x%x)\n", sz, sz);

	if (sz == 0)
		vpx_internal_error(&cm->error, VPX_CODEC_CORRUPT_FRAME,
		"Invalid header size");
#endif
	/*end read_uncompressed_header()*/
	cm->use_prev_frame_mvs = !cm->error_resilient_mode &&
			cm->width == cm->last_width &&
			cm->height == cm->last_height &&
			!cm->last_intra_only &&
			cm->last_show_frame &&
			(cm->last_frame_type != KEY_FRAME);

	/*pr_info
	 *("set use_prev_frame_mvs to %d (last_width %d last_height %d",
	 *cm->use_prev_frame_mvs, cm->last_width, cm->last_height);
	 *pr_info
	 *(" last_intra_only %d last_show_frame %d last_frame_type %d)\n",
	 *cm->last_intra_only, cm->last_show_frame, cm->last_frame_type);
	 */

	if (pbi->enable_fence && cm->show_frame) {
		struct PIC_BUFFER_CONFIG_s *pic = &cm->cur_frame->buf;
		struct vdec_s *vdec = hw_to_vdec(pbi);

		/* create fence for each buffers. */
		ret = vdec_timeline_create_fence(vdec->sync);
		if (ret < 0)
			return ret;

		pic->fence		= vdec->sync->fence;
		pic->bit_depth		= cm->bit_depth;
		pic->slice_type		= cm->frame_type;
		pic->stream_offset	= pbi->pre_stream_offset;

		if (pbi->chunk) {
			pic->pts	= pbi->chunk->pts;
			pic->pts64	= pbi->chunk->pts64;
			pic->timestamp	= pbi->chunk->timestamp;
		}

		/* post video vframe. */
		prepare_display_buf(pbi, pic);
	}

	return 0;
}

void swap_frame_buffers(struct VP9Decoder_s *pbi)
{
	int ref_index = 0;
	struct VP9_Common_s *const cm = &pbi->common;
	struct BufferPool_s *const pool = cm->buffer_pool;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	unsigned long flags;
	refresh_ref_frames(pbi);
	pbi->hold_ref_buf = 0;
	cm->frame_to_show = get_frame_new_buffer(cm);

	if (cm->frame_to_show) {
		/*if (!pbi->frame_parallel_decode || !cm->show_frame) {*/
		lock_buffer_pool(pool, flags);
		--frame_bufs[cm->new_fb_idx].ref_count;
		/*pr_info("[MMU DEBUG 8] dec ref_count[%d] : %d\n", cm->new_fb_idx,
		 *	frame_bufs[cm->new_fb_idx].ref_count);
		 */
		unlock_buffer_pool(pool, flags);
		/*}*/
	}

	/*Invalidate these references until the next frame starts.*/
	for (ref_index = 0; ref_index < 3; ref_index++)
		cm->frame_refs[ref_index].idx = -1;
}

#if 0
static void check_resync(vpx_codec_alg_priv_t *const ctx,
				const struct VP9Decoder_s *const pbi)
{
	/* Clear resync flag if worker got a key frame or intra only frame.*/
	if (ctx->need_resync == 1 && pbi->need_resync == 0 &&
		(pbi->common.intra_only || pbi->common.frame_type == KEY_FRAME))
		ctx->need_resync = 0;
}
#endif

int vp9_get_raw_frame(struct VP9Decoder_s *pbi, struct PIC_BUFFER_CONFIG_s *sd)
{
	struct VP9_Common_s *const cm = &pbi->common;
	int ret = -1;

	if (pbi->ready_for_new_data == 1)
		return ret;

	pbi->ready_for_new_data = 1;

	/* no raw frame to show!!! */
	if (!cm->show_frame)
		return ret;

	/* may not be get buff in v4l2 */
	if (!cm->frame_to_show)
		return ret;

	pbi->ready_for_new_data = 1;

	*sd = *cm->frame_to_show;
	ret = 0;

	return ret;
}

int vp9_bufmgr_init(struct VP9Decoder_s *pbi, struct BuffInfo_s *buf_spec_i,
		struct buff_s *mc_buf_i) {
	struct VP9_Common_s *cm = &pbi->common;

	/*memset(pbi, 0, sizeof(struct VP9Decoder_s));*/
	pbi->frame_count = 0;
	pbi->pic_count = 0;
	pbi->pre_stream_offset = 0;
	cm->buffer_pool = &pbi->vp9_buffer_pool;
	spin_lock_init(&cm->buffer_pool->lock);
	cm->prev_fb_idx = INVALID_IDX;
	cm->new_fb_idx = INVALID_IDX;
	pbi->used_4k_num = -1;
	cm->cur_fb_idx_mmu = INVALID_IDX;
	vp9_print(pbi, 0, "After vp9_bufmgr_init, prev_fb_idx : %d, new_fb_idx : %d\n",
		cm->prev_fb_idx, cm->new_fb_idx);
	pbi->need_resync = 1;
	/* Initialize the references to not point to any frame buffers.*/
	memset(&cm->ref_frame_map, -1, sizeof(cm->ref_frame_map));
	memset(&cm->next_ref_frame_map, -1, sizeof(cm->next_ref_frame_map));
	cm->current_video_frame = 0;
	pbi->ready_for_new_data = 1;

	/* private init */
	pbi->work_space_buf = buf_spec_i;
	if (!pbi->mmu_enable)
		pbi->mc_buf = mc_buf_i;

	pbi->rpm_addr = NULL;
	pbi->lmem_addr = NULL;

	pbi->use_cma_flag = 0;
	pbi->decode_idx = 0;
	pbi->slice_idx = 0;
	/*int m_uiMaxCUWidth = 1<<7;*/
	/*int m_uiMaxCUHeight = 1<<7;*/
	pbi->has_keyframe = 0;
	pbi->skip_flag = 0;
	pbi->wait_buf = 0;
	pbi->error_flag = 0;

	pbi->pts_mode = PTS_NORMAL;
	pbi->last_pts = 0;
	pbi->last_lookup_pts = 0;
	pbi->last_pts_us64 = 0;
	pbi->last_lookup_pts_us64 = 0;
	pbi->shift_byte_count = 0;
	pbi->shift_byte_count_lo = 0;
	pbi->shift_byte_count_hi = 0;
	pbi->pts_mode_switching_count = 0;
	pbi->pts_mode_recovery_count = 0;

	pbi->buf_num = 0;
	pbi->pic_num = 0;
#ifdef NEW_FB_CODE
	pbi->start_process_time_back = 0;
	pbi->decode_timeout_count_back = 0;
	pbi->timeout_num_back = 0;
#endif

	return 0;
}

int vp9_bufmgr_postproc(struct VP9Decoder_s *pbi)
{
	struct vdec_s *vdec = hw_to_vdec(pbi);
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s sd;

	if (pbi->postproc_done)
		return 0;
	pbi->postproc_done = 1;
	swap_frame_buffers(pbi);
	if (!cm->show_existing_frame) {
		cm->last_show_frame = cm->show_frame;
		cm->prev_frame = cm->cur_frame;
#if 0
	if (cm->seg.enabled && !pbi->frame_parallel_decode)
		vp9_swap_current_and_last_seg_map(cm);
#endif
	}
	cm->last_width = cm->width;
	cm->last_height = cm->height;
	pbi->last_width = cm->width;
	pbi->last_height = cm->height;

	if (cm->show_frame)
		cm->current_video_frame++;

	if (vp9_get_raw_frame(pbi, &sd) == 0) {
		/*pr_info("Display frame index %d\n", sd.index);*/
		sd.stream_offset = pbi->pre_stream_offset;

		if (pbi->enable_fence) {
			int i, j, used_size, ret;
			int signed_count = 0;
			struct vframe_s *signed_fence[VF_POOL_SIZE];
			/* notify signal to wake up wq of fence. */
			vdec_timeline_increase(vdec->sync, 1);
			mutex_lock(&pbi->fence_mutex);
			used_size = pbi->fence_vf_s.used_size;
			if (used_size) {
				for (i = 0, j = 0; i < VF_POOL_SIZE && j < used_size; i++) {
					if (pbi->fence_vf_s.fence_vf[i] != NULL) {
						ret = dma_fence_get_status(pbi->fence_vf_s.fence_vf[i]->fence);
						if (ret == 1) {
							signed_fence[signed_count] = pbi->fence_vf_s.fence_vf[i];
							pbi->fence_vf_s.fence_vf[i] = NULL;
							pbi->fence_vf_s.used_size--;
							signed_count++;
						}
						j++;
					}
				}
			}
			mutex_unlock(&pbi->fence_mutex);
			for (i = 0; i < signed_count; i++) {
				if (!signed_fence[i])
					continue;
				vvp9_vf_put(signed_fence[i], pbi);
			}
		} else {
			prepare_display_buf(pbi, &sd);
		}

		pbi->pre_stream_offset = READ_VREG(HEVC_SHIFT_BYTE_COUNT);
	}

/* else
 *		pr_info
 *		("Not display this frame,ready_for_new_data%d show_frame%d\n",
 *		pbi->ready_for_new_data, cm->show_frame);
 */
	return 0;
}

/**************************************************
 *
 *VP9 buffer management end
 *
 ***************************************************
 */

#define LOSLESS_COMPRESS_MODE

/*#define DECOMP_HEADR_SURGENT*/
#ifdef VP9_10B_NV21
static u32 mem_map_mode = 2  /* 0:linear 1:32x32 2:64x32*/
#else
static u32 mem_map_mode; /* 0:linear 1:32x32 2:64x32 ; m8baby test1902 */
#endif
 static u32 force_w_h;

static u32 force_fps;

const u32 vp9_version = 201602101;
static u32 debug;
static u32 radr;
static u32 rval;
static u32 pop_shorts;
static u32 dbg_cmd;

/*
 * bit 0~3, for HEVCD_IPP_AXIIF_CONFIG endian config
 * bit 8~23, for HEVC_SAO_CTRL1 endian config
 */
static u32 endian;
#define HEVC_CONFIG_BIG_ENDIAN     ((0x880 << 8) | 0x8)
#define HEVC_CONFIG_LITTLE_ENDIAN  ((0xff0 << 8) | 0xf)
#define HEVC_CONFIG_P010_LE        (0x77007)

#ifdef ERROR_HANDLE_DEBUG
static u32 dbg_nal_skip_flag;
		/* bit[0], skip vps; bit[1], skip sps; bit[2], skip pps */
static u32 dbg_nal_skip_count;
#endif
/*for debug*/
 static u32 step;
static u32 vp9_max_pic_w;
static u32 vp9_max_pic_h;
static u32 dynamic_buf_num_margin;

static u32 buf_alloc_depth = 10;
static u32 buf_alloc_size;
/*
 *bit[0]: 0,
 *    bit[1]: 0, always release cma buffer when stop
 *    bit[1]: 1, never release cma buffer when stop
 *bit[0]: 1, when stop, release cma buffer if blackout is 1;
 *do not release cma buffer is blackout is not 1
 *
 *bit[2]: 0, when start decoding, check current displayed buffer
 *	 (only for buffer decoded by vp9) if blackout is 0
 *	 1, do not check current displayed buffer
 *
 *bit[3]: 1, if blackout is not 1, do not release current
 *			displayed cma buffer always.
 */
/* set to 1 for fast play;
 *	set to 8 for other case of "keep last frame"
 */

/*
 *bit 0, 1: only display I picture;
 *bit 1, 1: only decode I picture;
 */
static u32 i_only_flag;

static u32 no_head;

static u32 max_decoding_time;
/*
 *error handling
 */
/*error_handle_policy:
 *bit 0: 0, auto skip error_skip_nal_count nals before error recovery;
 *1, skip error_skip_nal_count nals before error recovery;
 *bit 1 (valid only when bit0 == 1):
 *1, wait vps/sps/pps after error recovery;
 *bit 2 (valid only when bit0 == 0):
 *0, auto search after error recovery (vp9_recover() called);
 *1, manual search after error recovery
 *(change to auto search after get IDR: WRITE_VREG(NAL_SEARCH_CTL, 0x2))
 *
 *bit 4: 0, set error_mark after reset/recover
 *    1, do not set error_mark after reset/recover
 *bit 5: 0, check total lcu for every picture
 *    1, do not check total lcu
 *
 */

static u32 error_handle_policy;
/*static u32 parser_sei_enable = 1;*/
#define MAX_BUF_NUM_NORMAL     12
#define MAX_BUF_NUM_LESS   10
static u32 max_buf_num = MAX_BUF_NUM_NORMAL;
#define MAX_BUF_NUM_SAVE_BUF  8

static u32 run_ready_min_buf_num = 2;

static DEFINE_MUTEX(vvp9_mutex);
#ifndef MULTI_INSTANCE_SUPPORT
static struct device *cma_dev;
#endif

#define HEVC_DEC_STATUS_REG       HEVC_ASSIST_SCRATCH_0
#define HEVC_RPM_BUFFER           HEVC_ASSIST_SCRATCH_1
#define HEVC_SHORT_TERM_RPS       HEVC_ASSIST_SCRATCH_2
#define VP9_ADAPT_PROB_REG        HEVC_ASSIST_SCRATCH_3
#define VP9_MMU_MAP_BUFFER        HEVC_ASSIST_SCRATCH_4
#define HEVC_PPS_BUFFER           HEVC_ASSIST_SCRATCH_5
#ifdef NEW_FRONT_BACK_CODE
#define HEVC_SAO_UP               HEVC_ASSIST_SCRATCH_6
#endif
#define HEVC_STREAM_SWAP_BUFFER   HEVC_ASSIST_SCRATCH_7
#define HEVC_STREAM_SWAP_BUFFER2  HEVC_ASSIST_SCRATCH_8
#define VP9_PROB_SWAP_BUFFER      HEVC_ASSIST_SCRATCH_9
#define VP9_COUNT_SWAP_BUFFER     HEVC_ASSIST_SCRATCH_A
#define VP9_SEG_MAP_BUFFER        HEVC_ASSIST_SCRATCH_B
#ifdef NEW_FRONT_BACK_CODE
#define HEVC_SCALELUT             HEVC_ASSIST_SCRATCH_D
#endif
#define HEVC_WAIT_FLAG            HEVC_ASSIST_SCRATCH_E
#define RPM_CMD_REG               HEVC_ASSIST_SCRATCH_F
#define LMEM_DUMP_ADR                 HEVC_ASSIST_SCRATCH_F
#define HEVC_STREAM_SWAP_TEST     HEVC_ASSIST_SCRATCH_L
#define HEVC_COMPATIBILITY        HEVC_ASSIST_SCRATCH_L
#ifdef MULTI_INSTANCE_SUPPORT
#define HEVC_DECODE_COUNT       HEVC_ASSIST_SCRATCH_M
#define HEVC_DECODE_SIZE		HEVC_ASSIST_SCRATCH_N
#else
#define HEVC_DECODE_PIC_BEGIN_REG HEVC_ASSIST_SCRATCH_M
#define HEVC_DECODE_PIC_NUM_REG   HEVC_ASSIST_SCRATCH_N
#endif
#define DEBUG_REG1              HEVC_ASSIST_SCRATCH_G
#define DEBUG_REG2              HEVC_ASSIST_SCRATCH_H

/*
 *ucode parser/search control
 *bit 0:  0, header auto parse; 1, header manual parse
 *bit 1:  0, auto skip for noneseamless stream; 1, no skip
 *bit [3:2]: valid when bit1 == 0;
 *0, auto skip nal before first vps/sps/pps/idr;
 *1, auto skip nal before first vps/sps/pps
 *2, auto skip nal before first  vps/sps/pps,
 *	and not decode until the first I slice (with slice address of 0)
 *
 *3, auto skip before first I slice (nal_type >=16 && nal_type <= 21)
 *bit [15:4] nal skip count (valid when bit0 == 1 (manual mode) )
 *bit [16]: for NAL_UNIT_EOS when bit0 is 0:
 *	0, send SEARCH_DONE to arm ;  1, do not send SEARCH_DONE to arm
 *bit [17]: for NAL_SEI when bit0 is 0:
 *	0, do not parse SEI in ucode; 1, parse SEI in ucode
 *bit [31:20]: used by ucode for debug purpose
 */
#define NAL_SEARCH_CTL            HEVC_ASSIST_SCRATCH_I
	/*[31:24] chip feature
		31: 0, use MBOX1; 1, use MBOX0
	*/
#define DECODE_MODE              HEVC_ASSIST_SCRATCH_J
#define DECODE_STOP_POS         HEVC_ASSIST_SCRATCH_K

#ifdef MULTI_INSTANCE_SUPPORT
#define RPM_BUF_SIZE (0x400 * 2)
#else
#define RPM_BUF_SIZE (0x80*2)
#endif
#define LMEM_BUF_SIZE (0x400 * 2)

#ifdef NEW_FRONT_BACK_CODE
#define RPM_BUF_SIZE_FB (0x400 * 4)
#endif

//#define VBH_BUF_SIZE (2 * 16 * 2304)
//#define VBH_BUF_COUNT 4

	/*mmu_vbh buf is used by HEVC_SAO_MMU_VH0_ADDR, HEVC_SAO_MMU_VH1_ADDR*/
#define VBH_BUF_SIZE_1080P 0x3000
#define VBH_BUF_SIZE_4K 0x5000
#define VBH_BUF_SIZE_8K 0xa000
#define VBH_BUF_SIZE(bufspec) (bufspec->mmu_vbh.buf_size / 2)
	/*mmu_vbh_dw buf is used by HEVC_SAO_MMU_VH0_ADDR2,HEVC_SAO_MMU_VH1_ADDR2,
		HEVC_DW_VH0_ADDDR, HEVC_DW_VH1_ADDDR*/
#define DW_VBH_BUF_SIZE_1080P (VBH_BUF_SIZE_1080P * 2)
#define DW_VBH_BUF_SIZE_4K (VBH_BUF_SIZE_4K * 2)
#define DW_VBH_BUF_SIZE_8K (VBH_BUF_SIZE_8K * 2)
#define DW_VBH_BUF_SIZE(bufspec) (bufspec->mmu_vbh_dw.buf_size / 4)

/* necessary 4K page size align for t7/t3 decoder and after */
#define WORKBUF_ALIGN(addr) (ALIGN(addr, PAGE_SIZE))

#define WORK_BUF_SPEC_NUM 7
static struct BuffInfo_s amvvp9_workbuff_spec[WORK_BUF_SPEC_NUM] = {
	{
		/* 8M bytes */
		.max_width = 1920,
		.max_height = 1088,
		.ipp = {
			/* IPP work space calculation :
			 *   4096 * (Y+CbCr+Flags) = 12k, round to 16k
			 */
			.buf_size = 0x4000,
		},
		.sao_abv = {
			.buf_size = 0x30000,
		},
		.sao_vb = {
			.buf_size = 0x30000,
		},
		.short_term_rps = {
			/* SHORT_TERM_RPS - Max 64 set, 16 entry every set,
			 *   total 64x16x2 = 2048 bytes (0x800)
			 */
			.buf_size = 0x800,
		},
		.vps = {
			/* VPS STORE AREA - Max 16 VPS, each has 0x80 bytes,
			 *   total 0x0800 bytes
			 */
			.buf_size = 0x800,
		},
		.sps = {
			/* SPS STORE AREA - Max 16 SPS, each has 0x80 bytes,
			 *   total 0x0800 bytes
			 */
			.buf_size = 0x800,
		},
		.pps = {
			/* PPS STORE AREA - Max 64 PPS, each has 0x80 bytes,
			 *   total 0x2000 bytes
			 */
			.buf_size = 0x2000,
		},
		.sao_up = {
			/* SAO UP STORE AREA - Max 640(10240/16) LCU,
			 *   each has 16 bytes total 0x2800 bytes
			 */
			.buf_size = 0x2800,
		},
		.swap_buf = {
			/* 256cyclex64bit = 2K bytes 0x800
			 *   (only 144 cycles valid)
			 */
			.buf_size = 0x800,
		},
		.swap_buf2 = {
			.buf_size = 0x800,
		},
		.scalelut = {
			/* support up to 32 SCALELUT 1024x32 =
			 *   32Kbytes (0x8000)
			 */
			.buf_size = 0x8000,
		},
		.dblk_para = {
			/* DBLK -> Max 256(4096/16) LCU,
			 *each para 1024bytes(total:0x40000),
			 *data 1024bytes(total:0x40000)
			 */
			.buf_size = 0x80000,
		},
		.dblk_data = {
			.buf_size = 0x80000,
		},
		.seg_map = {
		/*4096x2304/64/64 *24 = 0xd800 Bytes*/
			.buf_size = 0xd800,
		},
		.mmu_vbh = {
			.buf_size = 0x5000, /*2*16*(more than 2304)/4, 4K*/
		},
#if 0
		.cm_header = {
			/*add one for keeper.*/
			.buf_size = MMU_COMPRESS_HEADER_SIZE *
						(FRAME_BUFFERS + 1),
			/* 0x44000 = ((1088*2*1024*4)/32/4)*(32/8) */
		},
#endif
		.mpred_above = {
			.buf_size = 0x10000, /* 2 * size of hevc*/
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {/* 1080p, 0x40000 per buffer */
			.buf_size = 0x40000 * FRAME_BUFFERS,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x400 * 2,
		},
		.prob_buf = {
			.buf_size = PROB_BUF_SIZE,
		},
		.prob_cnt_buf = {
			.buf_size = COUNT_BUF_SIZE,
		},
	},
	{
		.max_width = 4096,
		.max_height = 2304,
		.ipp = {
			/* IPP work space calculation :
			 *   4096 * (Y+CbCr+Flags) = 12k, round to 16k
			 */
			.buf_size = 0x4000,
		},
		.sao_abv = {
			.buf_size = 0x30000,
		},
		.sao_vb = {
			.buf_size = 0x30000,
		},
		.short_term_rps = {
			/* SHORT_TERM_RPS - Max 64 set, 16 entry every set,
			 *   total 64x16x2 = 2048 bytes (0x800)
			 */
			.buf_size = 0x800,
		},
		.vps = {
			/* VPS STORE AREA - Max 16 VPS, each has 0x80 bytes,
			 *   total 0x0800 bytes
			 */
			.buf_size = 0x800,
		},
		.sps = {
			/* SPS STORE AREA - Max 16 SPS, each has 0x80 bytes,
			 *   total 0x0800 bytes
			 */
			.buf_size = 0x800,
		},
		.pps = {
			/* PPS STORE AREA - Max 64 PPS, each has 0x80 bytes,
			 *   total 0x2000 bytes
			 */
			.buf_size = 0x2000,
		},
		.sao_up = {
			/* SAO UP STORE AREA - Max 640(10240/16) LCU,
			 *   each has 16 bytes total 0x2800 bytes
			 */
			.buf_size = 0x2800,
		},
		.swap_buf = {
			/* 256cyclex64bit = 2K bytes 0x800
			 *   (only 144 cycles valid)
			 */
			.buf_size = 0x800,
		},
		.swap_buf2 = {
			.buf_size = 0x800,
		},
		.scalelut = {
			/* support up to 32 SCALELUT 1024x32 = 32Kbytes
			 *   (0x8000)
			 */
			.buf_size = 0x8000,
		},
		.dblk_para = {
			/* DBLK -> Max 256(4096/16) LCU,
			 *each para 1024bytes(total:0x40000),
			 *data 1024bytes(total:0x40000)
			 */
			.buf_size = 0x80000,
		},
		.dblk_data = {
			.buf_size = 0x80000,
		},
		.seg_map = {
			/*4096x2304/64/64 *24 = 0xd800 Bytes*/
			.buf_size = 0xd800,
		},
		.mmu_vbh = {
			.buf_size = 0x5000,/*2*16*(more than 2304)/4, 4K*/
		},
#if 0
		.cm_header = {
			/*add one for keeper.*/
			.buf_size = MMU_COMPRESS_HEADER_SIZE *
						(FRAME_BUFFERS + 1),
			/* 0x44000 = ((1088*2*1024*4)/32/4)*(32/8) */
		},
#endif
		.mpred_above = {
			.buf_size = 0x10000, /* 2 * size of hevc*/
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {
			/* .buf_size = 0x100000*16,
			 * //4k2k , 0x100000 per buffer
			 */
			/* 4096x2304 , 0x120000 per buffer */
			.buf_size = 0x120000 * FRAME_BUFFERS,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x400 * 2,
		},
		.prob_buf = {
			.buf_size = PROB_BUF_SIZE,
		},
		.prob_cnt_buf = {
			.buf_size = COUNT_BUF_SIZE,
		},
	},
	{
		.max_width = 4096*2,
		.max_height = 2304*2,
		.ipp = {
			// IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
			.buf_size = 0x4000*2,
		},
		.sao_abv = {
			.buf_size = 0x30000*2,
		},
		.sao_vb = {
			.buf_size = 0x30000*2,
		},
		.short_term_rps = {
			// SHORT_TERM_RPS - Max 64 set, 16 entry every set, total 64x16x2 = 2048 bytes (0x800)
			.buf_size = 0x800,
		},
		.vps = {
			// VPS STORE AREA - Max 16 VPS, each has 0x80 bytes, total 0x0800 bytes
			.buf_size = 0x800,
		},
		.sps = {
			// SPS STORE AREA - Max 16 SPS, each has 0x80 bytes, total 0x0800 bytes
			.buf_size = 0x800,
		},
		.pps = {
			// PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total 0x2000 bytes
			.buf_size = 0x2000,
		},
		.sao_up = {
			// SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
			.buf_size = 0x2800*2,
		},
		.swap_buf = {
			// 256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)
			.buf_size = 0x800,
		},
		.swap_buf2 = {
			.buf_size = 0x800,
		},
		.scalelut = {
			// support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)
			.buf_size = 0x8000*2,
		},
		.dblk_para = {
			// DBLK -> Max 256(4096/16) LCU, each para 1024bytes(total:0x40000), data 1024bytes(total:0x40000)
			.buf_size = 0x80000*2,
		},
		.dblk_data = {
			.buf_size = 0x80000*2,
		},
		.seg_map = {
			/*4096x2304/64/64 *24 = 0xd800 Bytes*/
			.buf_size = 0xd800*4,
		},
		.mmu_vbh = {
			.buf_size = 0x5000*2, //2*16*(more than 2304)/4, 4K
		},
#if 0
		.cm_header = {
			//.buf_size = MMU_COMPRESS_HEADER_SIZE*8, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
			.buf_size = MMU_COMPRESS_HEADER_SIZE*16, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
		},
#endif
		.mpred_above = {
			.buf_size = 0x10000*2, /* 2 * size of hevc*/
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {
			//4k2k , 0x100000 per buffer */
			/* 4096x2304 , 0x120000 per buffer */
			.buf_size = 0x120000 * FRAME_BUFFERS * 4,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x400 * 2,
		},
		.prob_buf = {
			.buf_size = PROB_BUF_SIZE,
		},
		.prob_cnt_buf = {
			.buf_size = COUNT_BUF_SIZE,
		},
	},
	{
		/* 8M bytes */
		.max_width		= 1920, //2048
		.max_height		= 1088, //1152
		.ipp			= {.buf_size = 0x1e00}, //IPP work space calculation :  4096 * (Y+CbCr+Flags) = 12k, round to 16k
		.sao_abv		= {.buf_size = 0},
		.sao_vb			= {.buf_size = 0},
		.short_term_rps		= {.buf_size = 0x800}, //SHORT_TERM_RPS - Max 64 set, 16 entry every set, total 64x16x2 = 2048 bytes (0x800)
		.vps			= {.buf_size = 0x800}, //VPS STORE AREA - Max 16 VPS, each has 0x80 bytes, total 0x0800 bytes
		.sps			= {.buf_size = 0x800}, //SPS STORE AREA - Max 16 SPS, each has 0x80 bytes, total 0x0800 bytes
		.pps			= {.buf_size = 0x2000}, //PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total 0x2000 bytes
		.sao_up			= {.buf_size = 0}, //SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
		.swap_buf		= {.buf_size = 0x800}, //256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)
		.swap_buf2		= {.buf_size = 0x800},
		.scalelut		= {.buf_size = 0}, //support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)
		.dblk_para		= {.buf_size = 0x50800}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(2048/64+1)*2048 = 0x50800
		.dblk_data		= {.buf_size = 0x50800}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(2048/64+1)*2048 = 0x50800
		.seg_map		= {.buf_size = 0x3600}, //2048x1152/64/64 *24 = 0x3600 Bytes
		.mmu_vbh		= {.buf_size = VBH_BUF_SIZE_1080P}, //2*16*(more than 2304)/4, 4K
#if 0
		.cm_header		= {.buf_size = MMU_COMPRESS_HEADER_SIZE * (FRAME_BUFFERS + 1)}, //add one for keeper.0x44000 = ((1088*2*1024*4)/32/4)*(32/8)s
#endif
#ifdef VP9_10B_MMU_DW
		.mmu_vbh_dw		= {.buf_size = DW_VBH_BUF_SIZE_1080P}, //VBH_BUF_SIZE * VBH_BUF_COUNT, //2*16*(more than 2304)/4, 4K
#if 0
		.cm_header_dw		= {.buf_size = MMU_COMPRESS_HEADER_SIZE_DW * 16}, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#endif
#endif
		.mpred_above 		= {.buf_size = 0x2400}, //(pic_width/64)*18*16 byte => 2048/64*18*16 = 0x2400
#ifdef MV_USE_FIXED_BUF
		.mpred_mv		= {.buf_size = 0x48200 * FRAME_BUFFERS},// 1080p, 0x40000 per buffer
#endif
		.rpm			= {.buf_size = RPM_BUF_SIZE},
		.lmem			= {.buf_size = 0x400 * 2},
		.prob_buf		= {.buf_size = PROB_BUF_SIZE,},
		.prob_cnt_buf		= {.buf_size = COUNT_BUF_SIZE,},
	},
	{
		.max_width		= 4096,
		.max_height		= 2304,
		.ipp			= {.buf_size = 0x4000}, //IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
		.sao_abv		= {.buf_size = 0},
		.sao_vb			= {.buf_size = 0},
		.short_term_rps		= {.buf_size = 0x800}, // SHORT_TERM_RPS - Max 64 set, 16 entry every set, total 64x16x2 = 2048 bytes (0x800)
		.vps			= {.buf_size = 0x800}, //VPS STORE AREA - Max 16 VPS, each has 0x80 bytes, total 0x0800 bytes
		.sps			= {.buf_size = 0x800}, //SPS STORE AREA - Max 16 SPS, each has 0x80 bytes, total 0x0800 bytes
		.pps			= {.buf_size = 0x2000}, //PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total 0x2000 bytes
		.sao_up			= {.buf_size = 0}, //SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
		.swap_buf		= {.buf_size = 0x800}, //256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)
		.swap_buf2		= {.buf_size = 0x800},
		.scalelut		= {.buf_size = 0}, //support up to 32 SCALELUT 1024x32 = 32Kbytes = (0x8000)
		.dblk_para		= {.buf_size = 0x60800}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(4096/64+1)*2048 = 0x60800
		.dblk_data		= {.buf_size = 0x60800}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(4096/64+1)*2048 = 0x60800
		.seg_map		= {.buf_size = 0xd800}, //4096x2304/64/64 *24bytes = 0xd800 Bytes
		.mmu_vbh		= {.buf_size = VBH_BUF_SIZE_4K}, //2*16*(more than 2304)/4, 4K
#if 0
		.cm_header		= {.buf_size = MMU_COMPRESS_HEADER_SIZE * (FRAME_BUFFERS + 1)}, //add one for keeper.0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#endif
#ifdef VP9_10B_MMU_DW
		.mmu_vbh_dw		= {.buf_size = DW_VBH_BUF_SIZE_4K}, //VBH_BUF_SIZE * VBH_BUF_COUNT, //2*16*(more than 2304)/4, 4K
#if 0
		.cm_header_dw		= {.buf_size = MMU_COMPRESS_HEADER_SIZE_DW * 16}, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#endif
#endif
		.mpred_above		= {.buf_size = 0x4800}, // (pic_width/64)*18*16 byte => 4096/64*18*16 = 0x4800
#ifdef MV_USE_FIXED_BUF
		.mpred_mv		= {.buf_size = 0x145400 * FRAME_BUFFERS}, //buf_size = 0x100000*16, 4k2k => 0x100000 per buffer 4096x2304 =>0x120000 per buffer
#endif
		.rpm			= {.buf_size = RPM_BUF_SIZE},
		.lmem			= {.buf_size = 0x400 * 2},
		.prob_buf		= {.buf_size = PROB_BUF_SIZE,},
		.prob_cnt_buf	= {.buf_size = COUNT_BUF_SIZE,},
	},
	{
		.max_width		= 4096*2,
		.max_height		= 2304*2,
		.ipp			= {.buf_size = 0x4000 * 2}, // IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
		.sao_abv		= {.buf_size = 0},
		.sao_vb			= {.buf_size = 0},
		.short_term_rps		= {.buf_size = 0x800}, // SHORT_TERM_RPS - Max 64 set, 16 entry every set, total 64x16x2 = 2048 bytes (0x800)
		.vps			= {.buf_size = 0x800}, // VPS STORE AREA - Max 16 VPS, each has 0x80 bytes, total 0x0800 bytes
		.sps			= {.buf_size = 0x800}, // SPS STORE AREA - Max 16 SPS, each has 0x80 bytes, total 0x0800 bytes
		.pps			= {.buf_size = 0x2000}, // PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total 0x2000 bytes
		.sao_up			= {.buf_size = 0}, // SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
		.swap_buf		= {.buf_size = 0x800}, // 256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)
		.swap_buf2		= {.buf_size = 0x800},
		.scalelut		= {.buf_size = 0}, // support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)
		.dblk_para		= {.buf_size = 0xa4800}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(8192/64+1)*2048 = 0x80800
		.dblk_data		= {.buf_size = 0xa4800}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(8192/64+1)*2048 = 0x80800
		.seg_map		= {.buf_size = 0x36000}, //8192*4608/64/64*24 = 0x36000 Bytes
		.mmu_vbh		= {.buf_size = VBH_BUF_SIZE_8K}, //2*16*(more than 2304)/4, 4K
#if 0
		.cm_header		= {.buf_size = MMU_COMPRESS_HEADER_SIZE*16}, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#endif
#ifdef VP9_10B_MMU_DW
		.mmu_vbh_dw		= {.buf_size = DW_VBH_BUF_SIZE_8K}, //VBH_BUF_SIZE * VBH_BUF_COUNT, //2*16*(more than 2304)/4, 4K
#if 0
		.cm_header_dw		= {.buf_size = MMU_COMPRESS_HEADER_SIZE_DW * 16}, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#endif
#endif
		.mpred_above		= {.buf_size = 0x9000,}, // (pic_width/64)*18*16 byte => 8192/64*18*16 = 0x9000
#ifdef MV_USE_FIXED_BUF
		.mpred_mv		= {.buf_size = 0x514800 * FRAME_BUFFERS}, //4k2k => 0x100000 per buffer 4096x2304 => 0x120000 per buffer */
#endif
		.rpm			= {.buf_size = RPM_BUF_SIZE},
		.lmem			= {.buf_size = 0x400 * 2},
		.prob_buf		= {.buf_size = PROB_BUF_SIZE,},
		.prob_cnt_buf	= {.buf_size = COUNT_BUF_SIZE,},
	},
#ifdef NEW_FRONT_BACK_CODE
	{
		.max_width		= 4096*2,
		.max_height		= 2304*2,
		.ipp0			= {.buf_size = 0x4000}, // IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
		.ipp1			= {.buf_size = 0x4000}, // IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
		.sao_abv		= {.buf_size = 0x30000 * 2},
		.sao_vb			= {.buf_size = 0x30000 * 2},
		.short_term_rps		= {.buf_size = 0x800}, // SHORT_TERM_RPS - Max 64 set, 16 entry every set, total 64x16x2 = 2048 bytes (0x800)
		.vps			= {.buf_size = 0x800}, // VPS STORE AREA - Max 16 VPS, each has 0x80 bytes, total 0x0800 bytes
		.sps			= {.buf_size = 0x800}, // SPS STORE AREA - Max 16 SPS, each has 0x80 bytes, total 0x0800 bytes
		.pps			= {.buf_size = 0x2000}, // PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total 0x2000 bytes
		.sao_up			= {.buf_size = 0x2800 * 2}, // SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
		.swap_buf		= {.buf_size = 0x800}, // 256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)
		.swap_buf2		= {.buf_size = 0x800},
		.scalelut		= {.buf_size = 0x8000 * 2}, // support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)
		.dblk_para		= {.buf_size = 0x80800 * 2}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(8192/64+1)*2048 = 0x80800
		.dblk_data		= {.buf_size = 0x80800 * 2}, //addr_offset_lft(64)*4096 + (ctu_numb_y+1)*2048 => 64*4096+(8192/64+1)*2048 = 0x80800
		.seg_map		= {.buf_size = 0x36000}, //8192*4608/64/64*24 = 0x36000 Bytes
		.mmu_vbh		= {.buf_size = 0x5000 * 2}, //2*16*(more than 2304)/4, 4K
		.cm_header		= {.buf_size = MMU_COMPRESS_8K_HEADER_SIZE * 16}, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#ifdef VP9_10B_MMU_DW
		.mmu_vbh_dw		= {.buf_size = 0x5000 * 2}, //2*16*(more than 2304)/4, 4K
		.cm_header_dw		= {.buf_size = MMU_COMPRESS_HEADER_SIZE_DW * 16}, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
#endif
		.mpred_above		= {.buf_size = 0x10000 * 2}, // 2 * size of hevc
		.mpred_mv		= {.buf_size = 0x120000 * 16 * 4}, //.buf_size = 0x100000*16, 4k2k => 0x100000 per buffer 4096x2304 => 0x120000 per buffer
		.fb_mpred_imp0		= {.buf_size = 0x40000 * 16},//TODO
		.fb_mpred_imp1		= {.buf_size = 0x40000 * 16},//TODO
		.tile_header_param	= {.buf_size = 0x600 * 2},
		.lmem			= {.buf_size = 0x600 * 2}, //new dual
		.frame_header_lmem	= {.buf_size = 0x8000}, //x49-5 =68  68+1=69    LMEM_FRAME_HEADER_END 0x049 LMEM_FRAME_HEADER_BEGIN 0x005
		.rpm			= {.buf_size = 0x80 * 4},
		.prob_buf		= {.buf_size = PROB_BUF_SIZE,},
		.prob_cnt_buf	= {.buf_size = COUNT_BUF_SIZE,},
	}
#endif
};

#ifdef NEW_FRONT_BACK_CODE

#define FB_MPRED_IMP0_BLOCK_SIZE        (4*1024*4)
#define FB_MPRED_IMP1_BLOCK_SIZE        (4*1024*4)
#define FB_SYSTEM_IMEM_SIZE             0x400

#define FB_LMEM_SIZE_LOG2           6
#define FB_LMEM_SIZE             (1 << FB_LMEM_SIZE_LOG2)
#define BUF_BLOCK_NUM 256
#define FB_IFBUF_LMEM0_BLOCK_SIZE   FB_LMEM_SIZE
#define FB_IFBUF_SYS_IMEM_BLOCK_SIZE FB_SYSTEM_IMEM_SIZE

#define IFBUF_LMEM0_SIZE                  (FB_IFBUF_LMEM0_BLOCK_SIZE * BUF_BLOCK_NUM)
#define IFBUF_MPRED_IMP0_SIZE             (FB_MPRED_IMP0_BLOCK_SIZE * BUF_BLOCK_NUM)
#define IFBUF_MPRED_IMP1_SIZE             (FB_MPRED_IMP1_BLOCK_SIZE * BUF_BLOCK_NUM)
#define IFBUF_SYS_IMEM_SIZE               (FB_IFBUF_SYS_IMEM_BLOCK_SIZE * BUF_BLOCK_NUM)

static void WRITE_BACK_RET(struct VP9Decoder_s *pbi)
{
	pbi->instruction[pbi->ins_offset] = 0xcc00000;   //ret
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"WRITE_BACK_RET()\ninstruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = 0;           //nop
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
}

static void WRITE_BACK_8(struct VP9Decoder_s *pbi, uint32_t spr_addr, uint8_t data)
{
	//spr_addr = ((spr_addr - DOS_BASE_ADR) >> 0) & 0xfff;
	spr_addr = (dos_reg_compat_convert(spr_addr) & 0xfff);
	pbi->instruction[pbi->ins_offset] = (0x20<<22) | ((spr_addr&0xfff)<<8) | (data&0xff);   //mtspi data, spr_addr
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"%s(%x,%x)\ninstruction[%3d] = %8x\n",
		__func__, spr_addr, data,
		pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
	if (pbi->ins_offset < 512 && (pbi->ins_offset + 16) >= 512) {
		WRITE_BACK_RET(pbi);
		pbi->ins_offset = 512;
	}
#endif
}

static void WRITE_BACK_16(struct VP9Decoder_s *pbi, uint32_t spr_addr, uint8_t rd_addr, uint16_t data)
{
	//spr_addr = ((spr_addr - DOS_BASE_ADR) >> 0) & 0xfff;
	spr_addr = (dos_reg_compat_convert(spr_addr) & 0xfff);
	pbi->instruction[pbi->ins_offset] = (0x1a<<22) | ((data&0xffff)<<6) | (rd_addr&0x3f);       // movi rd_addr, data[15:0]
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"%s(%x,%x,%x)\ninstruction[%3d] = %8x, data= %x\n",
		__func__, spr_addr, rd_addr, data,
		pbi->ins_offset, pbi->instruction[pbi->ins_offset], data&0xffff);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x18<<22) | ((spr_addr&0xfff)<<8) | (rd_addr&0x3f);  // mtsp rd_addr, spr_addr
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;

#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
	if (pbi->ins_offset < 512 && (pbi->ins_offset + 16) >= 512) {
		WRITE_BACK_RET(pbi);
		pbi->ins_offset = 512;
	}
#endif
}

static void WRITE_BACK_32(struct VP9Decoder_s *pbi, uint32_t spr_addr, uint32_t data)
{
	//spr_addr = ((spr_addr - DOS_BASE_ADR) >> 0) & 0xfff;
	spr_addr = (dos_reg_compat_convert(spr_addr) & 0xfff);
	pbi->instruction[pbi->ins_offset] = (0x1a<<22) | ((data&0xffff)<<6);   // movi COMMON_REG_0, data
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"%s(%x,%x)\ninstruction[%3d] = %8x\n",
		__func__, spr_addr, data,
		pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	data = (data & 0xffff0000)>>16;
	pbi->instruction[pbi->ins_offset] = (0x1b<<22) | (data<<6);                // mvihi COMMON_REG_0, data[31:16]
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x18<<22) | ((spr_addr&0xfff)<<8);    // mtsp COMMON_REG_0, spr_addr
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;

#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
	if (pbi->ins_offset < 512 && (pbi->ins_offset + 16) >= 512) {
		WRITE_BACK_RET(pbi);
		pbi->ins_offset = 512;
	}
#endif
}

static void READ_INS_WRITE(struct VP9Decoder_s *pbi, uint32_t spr_addr0, uint32_t spr_addr1, uint8_t rd_addr, uint8_t position, uint8_t size)
{
	//spr_addr0 = ((spr_addr0 - DOS_BASE_ADR) >> 0) & 0xfff;
	//spr_addr1 = ((spr_addr1 - DOS_BASE_ADR) >> 0) & 0xfff;
	spr_addr0 = (dos_reg_compat_convert(spr_addr0) & 0xfff);
	spr_addr1 = (dos_reg_compat_convert(spr_addr1) & 0xfff);
	pbi->instruction[pbi->ins_offset] = (0x19<<22) | ((spr_addr0&0xfff)<<8) | (rd_addr&0x3f);    //mfsp rd_addr, src_addr0
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"%s(%x,%x,%x,%x,%x)\n",
		__func__, spr_addr0, spr_addr1, rd_addr, position, size);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x25<<22) | ((position&0x1f)<<17) | ((size&0x1f)<<12) | ((rd_addr&0x3f)<<6) | (rd_addr&0x3f);   //ins rd_addr, rd_addr, position, size
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x18<<22) | ((spr_addr1&0xfff)<<8) | (rd_addr&0x3f);    //mtsp rd_addr, src_addr1
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
	if (pbi->ins_offset < 512 && (pbi->ins_offset + 16) >= 512) {
		WRITE_BACK_RET(pbi);
		pbi->ins_offset = 512;
	}
#endif
}

static void READ_WRITE_DATA16(struct VP9Decoder_s *pbi, uint32_t spr_addr, uint16_t data, uint8_t position, uint8_t size)
{
	//spr_addr = ((spr_addr - DOS_BASE_ADR) >> 0) & 0xfff;
	spr_addr = (dos_reg_compat_convert(spr_addr) & 0xfff);
	pbi->instruction[pbi->ins_offset] = (0x19<<22) | ((spr_addr&0xfff)<<8);    //mfsp COMON_REG_0, spr_addr
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"%s(%x,%x,%x,%x)\ninstruction[%3d] = %8x\n",
		__func__, spr_addr, data, position, size,
		pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x1a<<22) | (data<<6) | 1;        //movi COMMON_REG_1, data
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x25<<22) | ((position&0x1f)<<17) | ((size&0x1f)<<12) | (0<<6) | 1;  //ins COMMON_REG_0, COMMON_REG_1, position, size
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;
	pbi->instruction[pbi->ins_offset] = (0x18<<22) | ((spr_addr&0xfff)<<8);    //mtsp COMMON_REG_0, spr_addr
	vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
		"instruction[%3d] = %8x\n", pbi->ins_offset, pbi->instruction[pbi->ins_offset]);
	pbi->ins_offset++;

#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
	if (pbi->ins_offset < 512 && (pbi->ins_offset + 16) >= 512) {
		WRITE_BACK_RET(pbi);
		pbi->ins_offset = 512;
	}
#endif
}

static void config_hevc_irq_num(struct VP9Decoder_s *pbi)
{
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "line: %d\n", __LINE__);
#ifdef NEW_FB_CODE
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5) {
		pbi->ASSIST_MBOX0_IRQ_REG = EE_ASSIST_MBOX0_IRQ_REG;
		pbi->ASSIST_MBOX0_CLR_REG = EE_ASSIST_MBOX0_CLR_REG;
		pbi->ASSIST_MBOX0_MASK    = EE_ASSIST_MBOX0_MASK;
		pbi->backend_ASSIST_MBOX0_IRQ_REG = HEVC_ASSIST_MBOX0_IRQ_REG;
		pbi->backend_ASSIST_MBOX0_CLR_REG = HEVC_ASSIST_MBOX0_CLR_REG;
		pbi->backend_ASSIST_MBOX0_MASK    = HEVC_ASSIST_MBOX0_MASK;
	} else {
		pbi->ASSIST_MBOX0_IRQ_REG = HEVC_ASSIST_MBOX0_IRQ_REG;
		pbi->ASSIST_MBOX0_CLR_REG = HEVC_ASSIST_MBOX0_CLR_REG;
		pbi->ASSIST_MBOX0_MASK    = HEVC_ASSIST_MBOX0_MASK;
		pbi->backend_ASSIST_MBOX0_IRQ_REG = EE_ASSIST_MBOX0_IRQ_REG;
		pbi->backend_ASSIST_MBOX0_CLR_REG = EE_ASSIST_MBOX0_CLR_REG;
		pbi->backend_ASSIST_MBOX0_MASK    = EE_ASSIST_MBOX0_MASK;
	}
#else
	pbi->ASSIST_MBOX0_IRQ_REG = HEVC_ASSIST_MBOX0_IRQ_REG;
	pbi->ASSIST_MBOX0_CLR_REG = HEVC_ASSIST_MBOX0_CLR_REG;
	pbi->ASSIST_MBOX0_MASK    = HEVC_ASSIST_MBOX0_MASK;
#endif
}

void vp9_hw_init(struct VP9Decoder_s *pbi, int first_flag, int front_flag, int back_flag);

static void config_bufstate_front_hw(struct VP9Decoder_s *pbi)
{
	WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR0_START, pbi->fb_buf_mmu0.buf_start);
	WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR0_END, pbi->fb_buf_mmu0.buf_end);
	WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR0, pbi->fr.mmu0_ptr);

	WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR1_START, pbi->fb_buf_mmu1.buf_start);
	WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR1_END, pbi->fb_buf_mmu1.buf_end);
	WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR1, pbi->fr.mmu1_ptr);

//    config mpred_imp_if data write buffer start address
	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 2);
	WRITE_VREG(HEVC_ASSIST_RING_F_START, pbi->fb_buf_mpred_imp0.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_F_END, pbi->fb_buf_mpred_imp0.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, pbi->fr.mpred_imp0_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_RPTR, pbi->bk.mpred_imp0_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_THRESHOLD, 0);
	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 3);
	WRITE_VREG(HEVC_ASSIST_RING_F_START, pbi->fb_buf_mpred_imp1.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_F_END, pbi->fb_buf_mpred_imp1.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, pbi->fr.mpred_imp1_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_RPTR, pbi->bk.mpred_imp1_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_THRESHOLD, 0);

//config lmem buffers
	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 4);
	WRITE_VREG(HEVC_ASSIST_RING_F_START, pbi->fb_buf_lmem0.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_F_END, pbi->fb_buf_lmem0.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, pbi->fr.lmem0_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_RPTR, pbi->bk.lmem0_ptr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "pbi->fr.lmem0_ptr 0x%x, pbi->bk.lmem0_ptr 0x%x\n", pbi->fr.lmem0_ptr, pbi->bk.lmem0_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_THRESHOLD, FB_IFBUF_LMEM0_BLOCK_SIZE);

	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 8);
	WRITE_VREG(HEVC_ASSIST_RING_F_START, pbi->fb_buf_sys_imem.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_F_END, pbi->fb_buf_sys_imem.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, pbi->fr.sys_imem_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_RPTR, pbi->bk.sys_imem_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_F_THRESHOLD, 0);

}

static void config_bufstate_back_hw(struct VP9Decoder_s *pbi)
{
	WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR0_START, pbi->fb_buf_mmu0.buf_start);
	WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR0_END, pbi->fb_buf_mmu0.buf_end);
	WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR0, pbi->bk.mmu0_ptr);

	WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR1_START, pbi->fb_buf_mmu1.buf_start);
	WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR1_END, pbi->fb_buf_mmu1.buf_end);
	WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR1, pbi->bk.mmu1_ptr);

//    config mpred_imp_if data write buffer start address
	WRITE_VREG(HEVC_ASSIST_RING_B_INDEX, 2);
	WRITE_VREG(HEVC_ASSIST_RING_B_START, pbi->fb_buf_mpred_imp0.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_B_END, pbi->fb_buf_mpred_imp0.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_B_RPTR, pbi->bk.mpred_imp0_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_B_THRESHOLD, 0);
	WRITE_VREG(HEVC_ASSIST_RING_B_INDEX, 3);
	WRITE_VREG(HEVC_ASSIST_RING_B_START, pbi->fb_buf_mpred_imp1.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_B_END, pbi->fb_buf_mpred_imp1.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_B_RPTR, pbi->bk.mpred_imp1_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_B_THRESHOLD, 0);

// config lmem buffers
	WRITE_VREG(HEVC_ASSIST_RING_B_INDEX, 4);
	WRITE_VREG(HEVC_ASSIST_RING_B_START, pbi->fb_buf_lmem0.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_B_END, pbi->fb_buf_lmem0.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_B_RPTR, pbi->bk.lmem0_ptr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "pbi->bk.lmem0_ptr 0x%x\n", pbi->bk.lmem0_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_B_THRESHOLD, 0);

//config other buffers
	WRITE_VREG(HEVC_ASSIST_RING_B_INDEX, 8);
	WRITE_VREG(HEVC_ASSIST_RING_B_START, pbi->fb_buf_sys_imem.buf_start);
	WRITE_VREG(HEVC_ASSIST_RING_B_END, pbi->fb_buf_sys_imem.buf_end);
	WRITE_VREG(HEVC_ASSIST_RING_B_RPTR, pbi->bk.sys_imem_ptr);
	//WRITE_VREG(HEVC_ASSIST_RING_B_THRESHOLD, 0);

}

static void print_loopbufs_ptr(struct VP9Decoder_s *pbi, char* mark, buff_ptr_t* ptr)
{
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "==%s==:\n", mark);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE,
		"mmu0_ptr 0x%x, mmu1_ptr 0x%x, lmem0_ptr 0x%x, mpred_imp0_ptr 0x%x, mpred_imp1_ptr 0x%x\n",
		ptr->mmu0_ptr,
		ptr->mmu1_ptr,
		ptr->lmem0_ptr,
		ptr->mpred_imp0_ptr,
		ptr->mpred_imp1_ptr);
}
//pyx check done
//int32_t default_filt_lvl;

static void config_loop_filter_hw(struct VP9Decoder_s *pbi, union param_u *param)
{
	int i;
	struct loopfilter *lf = pbi->lf;
	struct loop_filter_info_n *lfi = pbi->lfi;
	struct segmentation *seg_4lf = pbi->seg_4lf;
	uint32_t lpf_data32;
	/*
	* Get loop filter related picture level parameters from Parser
	*/
	//printk("###### Loop Filter Param ######\n", frame_count);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  mode_ref_delta_enabled : %x\n", param->p.mode_ref_delta_enabled);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  sharpness_level : %x\n", param->p.sharpness_level);
	for (i = 0; i < 4; i++) vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  ref_deltas[%d] : %x\n", i, param->p.ref_deltas[i]);
	for (i = 0; i < 2; i++) vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  mode_deltas[%d] : %x\n", i, param->p.mode_deltas[i]);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  filter_level : %x\n", param->p.filter_level);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  seg_enabled : %x\n", param->p.seg_enabled);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  seg_abs_delta : %x\n", param->p.seg_abs_delta);
	for (i=0;i<MAX_SEGMENTS;i++) vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  seg_lf_info[%d] : %x\n", i, param->p.seg_lf_info[i]);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "  width : %x\n", param->p.width);

	lf->mode_ref_delta_enabled = param->p.mode_ref_delta_enabled;
	lf->sharpness_level = param->p.sharpness_level;
	for (i = 0; i < 4; i++) lf->ref_deltas[i] = param->p.ref_deltas[i];
	for (i = 0; i < 2; i++) lf->mode_deltas[i] = param->p.mode_deltas[i];
	//default_filt_lvl = param->p.filter_level;
	seg_4lf->enabled = param->p.seg_enabled;
	seg_4lf->abs_delta = param->p.seg_abs_delta;
	for (i=0;i<MAX_SEGMENTS;i++) seg_4lf->feature_mask[i] = (param->p.seg_lf_info[i] & 0x8000) ? (1 << SEG_LVL_ALT_LF) : 0;
	for (i=0;i<MAX_SEGMENTS;i++) seg_4lf->feature_data[i][SEG_LVL_ALT_LF] =
		(param->p.seg_lf_info[i] & 0x100) ? -(param->p.seg_lf_info[i] & 0x3f) : (param->p.seg_lf_info[i] & 0x3f);

	// Set pipeline mode
	//lpf_data32 = READ_VREG(HEVC_DBLK_CFGB);
	if (param->p.width >= 1280) lpf_data32 = 1; // dblk pipeline mode=1 for performance
	else                        lpf_data32 = 0;
	//WRITE_VREG(HEVC_DBLK_CFGB, lpf_data32);
	READ_WRITE_DATA16(pbi, HEVC_DBLK_CFGB, lpf_data32, 4, 4);

	/*
	* Update loop filter Thr/Lvl table for every frame
	*/
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE,"[test.c] vp9_loop_filter_frame_init (run before every frame decoding start)\n");
	vp9_loop_filter_frame_init_fb(pbi, seg_4lf, lfi, lf, param->p.filter_level);
}

/* to do */
#define DOUBLE_WRITE_VH0_TEMP    0
#define DOUBLE_WRITE_VH1_TEMP    0
#define DOUBLE_WRITE_VH0_HALF    0
#define DOUBLE_WRITE_VH1_HALF    0
#define DOS_BASE_ADR  0xd0050000

/**/

static void config_sao_hw_fb(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *pic_config = &cm->cur_frame->buf;
	uint32_t data32;
	//int32_t misc_flag0 = pbi->misc_flag0;
	int32_t lcu_size = 64;
	int32_t mc_buffer_size_u_v = pic_config->lcu_total*lcu_size*lcu_size/2;
	int32_t mc_buffer_size_u_v_h = (mc_buffer_size_u_v + 0xffff)>>16; //64k alignment
	int dw_mode = get_double_write_mode(pbi);

	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[config_sao_hw] lcu_total : %d\n", pic_config->lcu_total);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[config_sao_hw] mc_y_adr : 0x%x\n", pic_config->mc_y_adr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[config_sao_hw] mc_u_v_adr : 0x%x\n", pic_config->mc_u_v_adr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[config_sao_hw] header_adr : 0x%x\n", pic_config->header_adr);

#ifdef LOSLESS_COMPRESS_MODE
//pyx wait rain 265 modify
	WRITE_BACK_32(pbi, HEVC_SAO_Y_START_ADDR, pic_config->dw_y_adr);
	if (pbi->mmu_enable) {
		WRITE_BACK_32(pbi, HEVC_CM_HEADER_START_ADDR, pic_config->header_adr);
	}
	if (pbi->dw_mmu_enable) {
		WRITE_BACK_32(pbi, HEVC_CM_HEADER_START_ADDR2, pic_config->header_dw_adr);
	}

#else
	WRITE_BACK_32(pbi, HEVC_SAO_Y_START_ADDR, pic_config->mc_y_adr);
#endif
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[config_sao_hw] sao_body_addr:%x\n", pic_config->mc_y_adr);
	//pyx printk("[config_sao_hw] sao_header_addr:%x\n", pic_config->mc_y_adr + losless_comp_body_size );

	data32 = (mc_buffer_size_u_v_h<<16)<<1;
	//printk("data32 = %x, mc_buffer_size_u_v_h = %x, lcu_total = %x\n", data32, mc_buffer_size_u_v_h, pic_config->lcu_total);
	WRITE_BACK_32(pbi, HEVC_SAO_Y_LENGTH ,data32);

#ifndef LOSLESS_COMPRESS_MODE
	WRITE_BACK_32(pbi, HEVC_SAO_C_START_ADDR, pic_config->mc_u_v_adr);
#else
	WRITE_BACK_32(pbi, HEVC_SAO_C_START_ADDR,pic_config->dw_u_v_adr);
#endif

	data32 = (mc_buffer_size_u_v_h<<16);
	WRITE_BACK_32(pbi, HEVC_SAO_C_LENGTH  ,data32);

#ifndef LOSLESS_COMPRESS_MODE
	/* multi tile to do... */
	WRITE_BACK_32(pbi, HEVC_SAO_Y_WPTR , pic_config->mc_y_adr);

	WRITE_BACK_32(pbi, HEVC_SAO_C_WPTR , pic_config->mc_u_v_adr);
#else
	WRITE_BACK_32(pbi, HEVC_SAO_Y_WPTR ,pic_config->dw_y_adr);
	WRITE_BACK_32(pbi, HEVC_SAO_C_WPTR ,pic_config->dw_u_v_adr);
#endif

	if (pbi->dw_mmu_enable) {
		WRITE_BACK_32(pbi, HEVC_DW_VH0_ADDDR, DOUBLE_WRITE_VH0_TEMP);
		WRITE_BACK_32(pbi, HEVC_DW_VH1_ADDDR, DOUBLE_WRITE_VH1_TEMP);
	}

#ifdef VP9_10B_NV21
#ifdef DOS_PROJECT
	//data32 = READ_VREG(HEVC_SAO_CTRL1);
	//data32 &= (~0x3000);
	//data32 |= (MEM_MAP_MODE << 12); // [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1, MEM_MAP_MODE, 12, 2);
	//data32 &= (~0x3);
	//data32 |= 0x1; // [1]:dw_disable [0]:cm_disable
	//WRITE_VREG(HEVC_SAO_CTRL1, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1, 0x1, 0, 2);

	//data32 = READ_VREG(HEVC_SAO_CTRL1_DBE1);
	//data32 &= (~0x3000);
	//data32 |= (MEM_MAP_MODE << 12); // [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1_DBE1, MEM_MAP_MODE, 12, 2);
	//data32 &= (~0x3);
	//data32 |= 0x1; // [1]:dw_disable [0]:cm_disable
	//WRITE_VREG(HEVC_SAO_CTRL1_DBE1, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1_DBE1, 0x1, 0, 2);

	//data32 = READ_VREG(HEVC_SAO_CTRL5); // [23:22] dw_v1_ctrl [21:20] dw_v0_ctrl [19:18] dw_h1_ctrl [17:16] dw_h0_ctrl
	//data32 &= ~(0xff << 16);				 // set them all 0 for VP9_NV21 (no down-scale)
	//WRITE_VREG(HEVC_SAO_CTRL5, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5, 0, 16, 8);

	//data32 = READ_VREG(HEVC_SAO_CTRL5_DBE1); // [23:22] dw_v1_ctrl [21:20] dw_v0_ctrl [19:18] dw_h1_ctrl [17:16] dw_h0_ctrl
	//data32 &= ~(0xff << 16);				 // set them all 0 for VP9_NV21 (no down-scale)
	//WRITE_VREG(HEVC_SAO_CTRL5_DBE1, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5_DBE1, 0, 16, 8);

	//data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	//data32 &= (~0x30);
	//data32 |= (MEM_MAP_MODE << 4); // [5:4]	 -- address_format 00:linear 01:32x32 10:64x32
	//WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);
	READ_WRITE_DATA16(pbi, HEVCD_IPP_AXIIF_CONFIG, MEM_MAP_MODE, 4, 2);

	//data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG_DBE1);
	//data32 &= (~0x30);
	//data32 |= (MEM_MAP_MODE << 4); // [5:4]	 -- address_format 00:linear 01:32x32 10:64x32
	//WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG_DBE1, data32);
	READ_WRITE_DATA16(pbi, HEVCD_IPP_AXIIF_CONFIG_DBE1, MEM_MAP_MODE, 4, 2);
#else
// m8baby test1902
	//data32 = READ_VREG(HEVC_SAO_CTRL1);
	//data32 &= (~0x3000);
	//data32 |= (MEM_MAP_MODE << 12); // [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1, MEM_MAP_MODE, 12, 2);
	//data32 &= (~0xff0);
	//data32 |= 0x670;	// Big-Endian per 64-bit
	//data32 |= 0x880;	// Big-Endian per 64-bit
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1, 0x880, 0, 12);
	//data32 &= (~0x3);
	//data32 |= 0x1; // [1]:dw_disable [0]:cm_disable
	//WRITE_VREG(HEVC_SAO_CTRL1, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1, 0x1, 0, 2);

	//data32 = READ_VREG(HEVC_SAO_CTRL1_DBE1);
	//data32 &= (~0x3000);
	//data32 |= (MEM_MAP_MODE << 12); // [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1_DBE1, MEM_MAP_MODE, 12, 2);
	//data32 &= (~0xff0);
	//data32 |= 0x670;	// Big-Endian per 64-bit
	//data32 |= 0x880;	// Big-Endian per 64-bit
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1_DBE1, 0x880, 0, 12);
	//data32 &= (~0x3);
	//data32 |= 0x1; // [1]:dw_disable [0]:cm_disable
	//WRITE_VREG(HEVC_SAO_CTRL1_DBE1, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL1_DBE1, 0x1, 0, 2);

	//data32 = READ_VREG(HEVC_SAO_CTRL5); // [23:22] dw_v1_ctrl [21:20] dw_v0_ctrl [19:18] dw_h1_ctrl [17:16] dw_h0_ctrl
	//data32 &= ~(0xff << 16);				 // set them all 0 for VP9_NV21 (no down-scale)
	//WRITE_VREG(HEVC_SAO_CTRL5, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5, 0, 16, 8);

	//data32 = READ_VREG(HEVC_SAO_CTRL5_DBE1); // [23:22] dw_v1_ctrl [21:20] dw_v0_ctrl [19:18] dw_h1_ctrl [17:16] dw_h0_ctrl
	//data32 &= ~(0xff << 16);				 // set them all 0 for VP9_NV21 (no down-scale)
	//WRITE_VREG(HEVC_SAO_CTRL5_DBE1, data32);
	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5_DBE1, 0, 16, 8);

	//data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	//data32 &= (~0x30);
	//data32 |= (MEM_MAP_MODE << 4); // [5:4]	 -- address_format 00:linear 01:32x32 10:64x32
	READ_WRITE_DATA16(pbi, HEVCD_IPP_AXIIF_CONFIG, MEM_MAP_MODE, 4, 2);
	//data32 &= (~0xF);
	//data32 |= 0x8;	// Big-Endian per 64-bit
	//WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);
	READ_WRITE_DATA16(pbi, HEVCD_IPP_AXIIF_CONFIG, 0x8, 0, 4);

	//data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG_DBE1);
	//data32 &= (~0x30);
	//data32 |= (MEM_MAP_MODE << 4); // [5:4]	 -- address_format 00:linear 01:32x32 10:64x32
	READ_WRITE_DATA16(pbi, HEVCD_IPP_AXIIF_CONFIG_DBE1, MEM_MAP_MODE, 4, 2);
	//data32 &= (~0xF);
	//data32 |= 0x8;	// Big-Endian per 64-bit
	//WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG_DBE1, data32);
	READ_WRITE_DATA16(pbi, HEVCD_IPP_AXIIF_CONFIG_DBE1, 0x8, 0, 4);
#endif
#else
	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~(3 << 14));
	data32 |= (2 << 14);	/* line align with 64*/

	data32 &= (~0x3000);
	/* [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32 */
	data32 |= (pbi->mem_map_mode << 12);

	data32 &= (~0xff0);
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable == 0)
		data32 |= ((pbi->endian >> 8) & 0xfff); /* Big-Endian per 64-bit */
#else
	data32 |= ((pbi->endian >> 8) & 0xfff);
#endif
	data32 &= (~0x3);		/*[1]:dw_disable [0]:cm_disable*/
	if (dw_mode == 0)
		data32 |= 0x2; /*disable double write*/
	else if (dw_mode & 0x10)
		data32 |= 0x1; /*disable cm*/
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) { /* >= G12A dw write control */
		unsigned int data;
		//data = READ_VREG(HEVC_DBLK_CFGB);
		//data &= (~0x300); /*[8]:first write enable (compress)  [9]:double write enable (uncompress)*/
		if (dw_mode == 0)
			data = 1; /*enable first write*/
		else if (dw_mode & 0x10)
			data = 2; /*double write only*/
		else
			data = 3;
		//WRITE_VREG(HEVC_DBLK_CFGB, data);
		READ_WRITE_DATA16(pbi, HEVC_DBLK_CFGB, data, 8, 2);
	}

	/*
	*  [31:24] ar_fifo1_axi_thred
	*  [23:16] ar_fifo0_axi_thred
	*  [15:14] axi_linealign, 0-16bytes, 1-32bytes, 2-64bytes
	*  [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	*  [11:08] axi_lendian_C
	*  [07:04] axi_lendian_Y
	*  [3]	   reserved
	*  [2]	   clk_forceon
	*  [1]	   dw_disable:disable double write output
	*  [0]	   cm_disable:disable compress output
	*/
	WRITE_BACK_32(pbi, HEVC_SAO_CTRL1, data32);

	if (dw_mode & 0x10) {
		/* [23:22] dw_v1_ctrl
		 *[21:20] dw_v0_ctrl
		 *[19:18] dw_h1_ctrl
		 *[17:16] dw_h0_ctrl
		 */
		//data32 = READ_VREG(HEVC_SAO_CTRL5);
		/*set them all 0 for H265_NV21 (no down-scale)*/
		//data32 &= ~(0xff << 16);
		//WRITE_VREG(HEVC_SAO_CTRL5, data32);
		READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5, 0, 16, 8);
	} else {
		uint32_t data = 0;
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T7)
			WRITE_BACK_8(pbi, HEVC_SAO_CTRL26, 0);

		//data32 = READ_VREG(HEVC_SAO_CTRL5);
		//data32 &= (~(0xff << 16));
		if ((dw_mode & 0xf) == 8 ||
			(dw_mode & 0xf) == 9) {
			data = 0xff;
			WRITE_BACK_8(pbi, HEVC_SAO_CTRL26, 0xf);
		} else if ((dw_mode & 0xf) == 2 ||
			(dw_mode & 0xf) == 3)
			data = 0xff;
		else if ((dw_mode & 0xf) == 4)
			data = 0x33;
		//WRITE_VREG(HEVC_SAO_CTRL5, data32);
		READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5, data, 16, 8);
	}

	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x30);
	/* [5:4]	-- address_format 00:linear 01:32x32 10:64x32 */
	data32 |= (pbi->mem_map_mode << 4);
	data32 &= (~0xf);
	data32 |= (pbi->endian & 0xf);	/* valid only when double write only */

	data32 &= (~(3 << 8));
	data32 |= (2 << 8); 	/* line align with 64 for dw only */
	/*
	* [3:0]   little_endian
	* [5:4]   address_format 00:linear 01:32x32 10:64x32
	* [7:6]   reserved
	* [9:8]   Linear_LineAlignment 00:16byte 01:32byte 10:64byte
	* [11:10] reserved
	* [12]	  CbCr_byte_swap
	* [31:13] reserved
	*/
	WRITE_BACK_32(pbi, HEVCD_IPP_AXIIF_CONFIG, data32);
#endif
}

static int32_t config_mc_buffer_fb(struct VP9Decoder_s *pbi, unsigned short bit_depth)
{
	int32_t i;
	uint8_t scale_enable = 0;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config = &cm->cur_frame->buf;

	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "config_mc_buffer entered .....\n");

	WRITE_BACK_8(pbi, HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0<<1) | 1);
	for (i = 0; i < REFS_PER_FRAME; ++i) {
		struct PIC_BUFFER_CONFIG_s *pic_config = cur_pic_config->pic_refs[i];
		if (!pic_config)
			continue;
		WRITE_BACK_32(pbi, HEVCD_MPP_ANC_CANVAS_DATA_ADDR, (pic_config->mc_canvas_u_v<<16)|(pic_config->mc_canvas_u_v<<8)|pic_config->mc_canvas_y);
		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "refid %x mc_canvas_u_v %x mc_canvas_y %x\n",
			i,pic_config->mc_canvas_u_v,pic_config->mc_canvas_y);

	}
	WRITE_BACK_16(pbi, HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, 0, (16 << 8) | (0<<1) | 1);
	for (i = 0; i < REFS_PER_FRAME; ++i) {
		struct PIC_BUFFER_CONFIG_s *pic_config = cur_pic_config->pic_refs[i];
		if (!pic_config)
			continue;
		WRITE_BACK_32(pbi, HEVCD_MPP_ANC_CANVAS_DATA_ADDR, (pic_config->mc_canvas_u_v<<16)|(pic_config->mc_canvas_u_v<<8)|pic_config->mc_canvas_y);
	}

	WRITE_BACK_8(pbi, VP9D_MPP_REFINFO_TBL_ACCCONFIG, 0x1 << 2); // auto_inc start index:0 field:0
	for (i=0; i<REFS_PER_FRAME; i++) // index 0:last 1:golden 2:altref
	{
		int32_t ref_pic_body_size;
		struct PIC_BUFFER_CONFIG_s *pic_config = cur_pic_config->pic_refs[i];

		WRITE_BACK_32(pbi, VP9D_MPP_REFINFO_DATA, pic_config->y_crop_width);
		WRITE_BACK_32(pbi, VP9D_MPP_REFINFO_DATA, pic_config->y_crop_height);
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "refid %x y_crop_width 0x%x y_crop_height 0x%x\n", i,pic_config->y_crop_width,pic_config->y_crop_height);

		if (pic_config->y_crop_width != cur_pic_config->y_crop_width ||
		pic_config->y_crop_height != cur_pic_config->y_crop_height) {
		scale_enable |= (1<<i);
		}
		ref_pic_body_size = compute_losless_comp_body_size(pbi, pic_config->y_crop_width, pic_config->y_crop_height, (bit_depth == VPX_BITS_10));

		//printk("%d: ref width/height(%d,%d), cur width/height(%d,%d) ref_pic_body_size 0x%x\n",
		//  i, pic_config->y_crop_width, pic_config->y_crop_height,
		//  cur_pic_config->y_crop_width, cur_pic_config->y_crop_height,
		//  ref_pic_body_size);
		WRITE_BACK_32(pbi, VP9D_MPP_REFINFO_DATA, (pic_config->y_crop_width<<14)/cur_pic_config->y_crop_width);
		WRITE_BACK_32(pbi, VP9D_MPP_REFINFO_DATA, (pic_config->y_crop_height<<14)/cur_pic_config->y_crop_height);
		if (pbi->mmu_enable) {
			WRITE_BACK_8(pbi, VP9D_MPP_REFINFO_DATA, 0);
		} else {
			WRITE_BACK_32(pbi, VP9D_MPP_REFINFO_DATA, ref_pic_body_size >> 5);
		}
	}
	WRITE_BACK_8(pbi, VP9D_MPP_REF_SCALE_ENBL, scale_enable);

	return 0;
}

static int32_t config_pic_size_fb(struct VP9Decoder_s *pbi, unsigned short bit_depth)
{
	uint32_t data32;
	int losless_comp_header_size, losless_comp_body_size;
	int losless_comp_header_size_dw, losless_comp_body_size_dw;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config = &cm->cur_frame->buf;

	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "    #### config_pic_size #### \n");
	frame_width = cur_pic_config->y_crop_width;
	frame_height = cur_pic_config->y_crop_height;
	cur_pic_config->bit_depth = bit_depth;
	cur_pic_config->double_write_mode = get_double_write_mode(pbi);
	losless_comp_header_size =
		compute_losless_comp_header_size(pbi, cur_pic_config->y_crop_width,
		cur_pic_config->y_crop_height);
	losless_comp_body_size =
		compute_losless_comp_body_size(pbi, cur_pic_config->y_crop_width,
		cur_pic_config->y_crop_height, (bit_depth == VPX_BITS_10));
	cur_pic_config->comp_body_size = losless_comp_body_size;
	losless_comp_header_size_dw = losless_comp_header_size;
	losless_comp_body_size_dw = losless_comp_body_size;

//pyx check done
//#ifdef VP9_10B_MMU_DW
//    losless_comp_header_size_dw = compute_losless_comp_header_size_dw(frame_width, frame_height);
//    losless_comp_body_size_dw = compute_losless_comp_body_size_dw(frame_width, frame_height, (bit_depth == VPX_BITS_10));
//#endif

	//printk("%s: width %d height %d depth %d head_size 0x%x body_size 0x%x\n",
	//  __func__, frame_width, frame_height, bit_depth,
	//  losless_comp_header_size, losless_comp_body_size);
#ifdef LOSLESS_COMPRESS_MODE
//pyx check done
	//data32 = READ_VREG(HEVC_SAO_CTRL5);
	if (bit_depth == VPX_BITS_10)
	data32 = 0;
	else
	data32 = 1;

	READ_WRITE_DATA16(pbi, HEVC_SAO_CTRL5, data32, 9, 1);

	if (pbi->mmu_enable) {
		WRITE_BACK_8(pbi, HEVCD_MPP_DECOMP_CTL1,(0x1<< 4)); // bit[4] : paged_mem_mode
	} else {
		if (bit_depth == VPX_BITS_10) {
		WRITE_BACK_8(pbi, HEVCD_MPP_DECOMP_CTL1, (0<<3)); // bit[3] smem mdoe
		}
		else {
		WRITE_BACK_8(pbi, HEVCD_MPP_DECOMP_CTL1, (1<<3)); // bit[3] smem mdoe
		}
	}

	//WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL2,(losless_comp_body_size >> 5));
	//WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL3,(0xff<<20) | (0xff<<10) | 0xff); //8-bit mode
	WRITE_BACK_32(pbi, HEVC_CM_BODY_LENGTH,losless_comp_body_size);
	WRITE_BACK_32(pbi, HEVC_CM_HEADER_OFFSET,losless_comp_body_size);
	WRITE_BACK_32(pbi, HEVC_CM_HEADER_LENGTH,losless_comp_header_size);
	if (pbi->dw_mmu_enable) {
		WRITE_BACK_32(pbi, HEVC_CM_BODY_LENGTH2,losless_comp_body_size_dw);
		WRITE_BACK_32(pbi, HEVC_CM_HEADER_OFFSET2,losless_comp_body_size_dw);
		WRITE_BACK_32(pbi, HEVC_CM_HEADER_LENGTH2,losless_comp_header_size_dw);
	}
	if (cur_pic_config->double_write_mode & 0x10) {
		WRITE_BACK_32(pbi, HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
	}
#else
	WRITE_BACK_32(pbi, HEVCD_MPP_DECOMP_CTL1,0x1 << 31);
#endif
	return 0;
}

//pyx write h265, need check again
#define HEVC_BE_DECODE_DATA 0xa0

void BackEnd_StartDecoding(struct VP9Decoder_s *pbi)
{
	struct PIC_BUFFER_CONFIG_s *pic = pbi->next_be_decode_pic[pbi->fb_rd_pos];
	int ret;
	int cur_mmu_4k_number;

	//struct BuffInfo_s *buf_spec = pbi->work_space_buf;
	//union param_u *param = &pbi->params[pbi->fb_rd_pos];
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "Start BackEnd Decoding %d (wr pos %d, rd pos %d)\n",
		pbi->backend_decoded_count, pbi->fb_wr_pos, pbi->fb_rd_pos);

	if (pbi->front_back_mode != 1 &&
		pbi->front_back_mode != 3) {
		copy_loopbufs_ptr(&pbi->bk, &pbi->next_bk[pbi->fb_rd_pos]);
		print_loopbufs_ptr(pbi, "bk", &pbi->bk);
		vp9_hw_init(pbi, pbi->backend_decoded_count == 0, 0, 1);
		return;
	}

	if (pbi->mmu_enable) {
		// to do: !bit_depth_10  and page need/2 ?
		cur_mmu_4k_number = vp9_mmu_page_num(pbi, pic->y_crop_width, pic->y_crop_height/2 + 64 + 8, buf_alloc_depth == 10);
		if (cur_mmu_4k_number < 0)
				return;
		ret = decoder_mmu_box_alloc_idx(
			pbi->mmu_box,
			pic->index,
			cur_mmu_4k_number,
			pbi->frame_mmu_map_addr);
		if (ret == 0)
			ret = decoder_mmu_box_alloc_idx(
			pbi->mmu_box_1,
			pic->index,
			cur_mmu_4k_number,
			pbi->frame_mmu_map_addr_1);

		if (pbi->dw_mmu_enable) {
			if (ret == 0)
				ret = decoder_mmu_box_alloc_idx(
					pbi->mmu_box_dw,
					pic->index,
					cur_mmu_4k_number,
					pbi->frame_mmu_dw_map_addr);
			if (ret == 0)
				ret = decoder_mmu_box_alloc_idx(
					pbi->mmu_box_dw_1,
					pic->index,
					cur_mmu_4k_number,
					pbi->frame_mmu_dw_map_addr_1);
		}
		// pyx need? i think no, should double check
		pic->mmu_alloc_flag = 1;
	}

	copy_loopbufs_ptr(&pbi->bk, &pbi->next_bk[pbi->fb_rd_pos]);
	print_loopbufs_ptr(pbi, "bk", &pbi->bk);
#ifdef NEW_FRONT_BACK_CODE
#ifdef PRINT_HEVC_DATA_PATH_MONITOR
			if (pbi->backend_decoded_count > 0) {
			//print_hevc_b_data_path_monitor(pbi->backend_decoded_count-1); //pyx delete
			;
			}
#endif
#endif
	if (pbi->front_back_mode == 1)
		amhevc_reset_b();

	/*
		HEVC_EFFICIENCY_MODE_BACK
		bit[1] 1: open efficiency mode, 0: close efficiency mode
	*/
	if (efficiency_mode) {
		WRITE_VREG(HEVC_EFFICIENCY_MODE_BACK, (READ_VREG(HEVC_EFFICIENCY_MODE_BACK) | (1<<1)));
	} else {
		WRITE_VREG(HEVC_EFFICIENCY_MODE_BACK, (READ_VREG(HEVC_EFFICIENCY_MODE_BACK) & (~(1<<1))));
	}
	vp9_hw_init(pbi, pbi->backend_decoded_count == 0, 0, 1);
	if (pbi->front_back_mode == 1) {
		config_bufstate_back_hw(pbi);
		WRITE_VREG(PIC_DECODE_COUNT_DBE, pbi->backend_decoded_count);
		WRITE_VREG(HEVC_DEC_STATUS_DBE, HEVC_BE_DECODE_DATA);
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5)
			WRITE_VREG(HEVC_SAO_CRC, 0);
		amhevc_start_b();
		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODER_START, CORE_MASK_HEVC_BACK);
	}
}

/*static void print_scratch_error(int32_t error_num)
{
	//if (debug) printk(" ERROR : HEVC_ASSIST_SCRATCH_TEST Error : %d\n", error_num);
	;
}*/

static void vp9_init_decoder_hw_fb(struct VP9Decoder_s *pbi, int32_t decode_pic_begin, int32_t decode_pic_num, int first_flag, int front_flag, int back_flag)
{
	int32_t i;
#if 0
	const unsigned short parser_cmd[PARSER_CMD_NUMBER] = {
		0x0401, 0x8401, 0x0800, 0x0402, 0x9002, 0x1423,
		0x8CC3, 0x1423, 0x8804, 0x9825, 0x0800, 0x04FE,
		0x8406, 0x8411, 0x1800, 0x8408, 0x8409, 0x8C2A,
		0x9C2B, 0x1C00, 0x840F, 0x8407, 0x8000, 0x8408,
		0x2000, 0xA800, 0x8410, 0x04DE, 0x840C, 0x840D,
		0xAC00, 0xA000, 0x08C0, 0x08E0, 0xA40E, 0xFC00,
		0x7C00
	};
#endif
	//printk("[test.c] Entering vp9_init_decoder_hw\n");
#if 0
	//printk("[test.c] Test Parser Register Read/Write\n");
	data32 = READ_VREG(P_HEVC_PARSER_VERSION);
	if (data32 != 0x00010001) { print_scratch_error(25); return; }
	WRITE_VREG(P_HEVC_PARSER_VERSION, 0x5a5a55aa);
	data32 = READ_VREG(P_HEVC_PARSER_VERSION);
	if (data32 != 0x5a5a55aa) { print_scratch_error(26); return; }

	// test Parser Reset
	WRITE_VREG(P_DOS_SW_RESET1, (1<<3)); // reset_whole parser
	WRITE_VREG(P_DOS_SW_RESET1, 0); // reset_whole parser
	data32 = READ_VREG(P_HEVC_PARSER_VERSION);
	if (data32 != 0x00010001) { print_scratch_error(27); return; }
#endif

#if 0 // JT
	if (debug&VP9_DEBUG_BUFMGR)
		//printk("[test.c] Enable BitStream Fetch\n");
	data32 = READ_VREG(P_HEVC_STREAM_CONTROL);
	data32 = data32 |
		(1 << 0) // stream_fetch_enable
		;
	WRITE_VREG(P_HEVC_STREAM_CONTROL, data32);

	data32 = READ_VREG(P_HEVC_SHIFT_STARTCODE);
	if (data32 != 0x00000100) { print_scratch_error(29); return; }
	data32 = READ_VREG(P_HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x00000300) { print_scratch_error(30); return; }
	WRITE_VREG(P_HEVC_SHIFT_STARTCODE, 0x12345678);
	WRITE_VREG(P_HEVC_SHIFT_EMULATECODE, 0x9abcdef0);
	data32 = READ_VREG(P_HEVC_SHIFT_STARTCODE);
	if (data32 != 0x12345678) { print_scratch_error(31); return; }
	data32 = READ_VREG(P_HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x9abcdef0) { print_scratch_error(32); return; }
	WRITE_VREG(P_HEVC_SHIFT_STARTCODE, 0x00000100);
	WRITE_VREG(P_HEVC_SHIFT_EMULATECODE, 0x00000300);
#endif // JT

//    data32 = READ_VREG(P_HEVC_ASSIST_FB_CTL);
//    data32 = data32 |
//             (1 << 7) |    // fb_en
//             (1 << 8) |    // dual core en
//             (1 << 0)     // fb vp9 en
//             ;
//    WRITE_VREG(P_HEVC_ASSIST_FB_CTL, data32);
//
//    data32 = (1 << 0);     // fb wr enable
//    WRITE_VREG(P_HEVC_ASSIST_FB_W_CTL, data32);
//
//    data32 = READ_VREG(P_HEVC_ASSIST_HED_FB_W_CTL);
//    data32 = data32 |
//             (1 << 0)    // hed_fb_wr_en
//             ;
//    WRITE_VREG(P_HEVC_ASSIST_HED_FB_W_CTL, data32);
//
//
//
//
//#ifdef VP9_10B_HED_FB
//    printk("[test.c] Init VP9_10B_HED_FB\n");
//    data32 = READ_VREG(P_HEVC_ASSIST_HED_FB_W_CTL);
//    data32 = data32 |
//             (1 << 0)    // hed_fb_wr_en
//             ;
//    WRITE_VREG(P_HEVC_ASSIST_HED_FB_W_CTL, data32);
//
//#ifdef VP9_10B_HED_SAME_FB
//    printk("[test.c] Init VP9_10B_HED_SAME_FB\n");
//    data32 = READ_VREG(P_HEVC_ASSIST_HED_FB_R_CTL);
//    data32 = data32 |
//             (1 << 0)    // hed_fb_rd_en
//             ;
//    WRITE_VREG(P_HEVC_ASSIST_HED_FB_R_CTL, data32);
//#endif
//
//#endif
	if (!efficiency_mode && front_flag) {
		uint32_t data32;
		//if (debug&VP9_DEBUG_BUFMGR)
			//printk("[test.c] Enable HEVC Parser Interrupt\n");
		data32 = READ_VREG(HEVC_PARSER_INT_CONTROL);
		data32 = data32 & 0x1fffffff;
		data32 = data32 |
			(3 << 29) |  // stream_buffer_empty_int_ctl ( 0x200 interrupt)
			(1 << 24) |  // stream_buffer_empty_int_amrisc_enable
			(1 << 22) |  // stream_fifo_empty_int_amrisc_enable
#ifdef VP9_10B_HED_FB
#ifdef DUAL_DECODE
			// For HALT CCPU test. Use Pull inside CCPU to generate interrupt
			// (1 << 9) |  // fed_fb_slice_done_int_amrisc_enable
#else
			(1 << 10) |  // fed_fb_slice_done_int_cpu_enable
#endif
#endif
			(1 << 7) |  // dec_done_int_cpu_enable
			(1 << 4) |  // startcode_found_int_cpu_enable
			(0 << 3) |  // startcode_found_int_amrisc_enable
			(1 << 0)    // parser_int_enable
			;
		WRITE_VREG(HEVC_PARSER_INT_CONTROL, data32);

		//if (debug&VP9_DEBUG_BUFMGR)
			//printk("[test.c] Enable HEVC Parser Shift\n");

		data32 = READ_VREG(HEVC_SHIFT_STATUS);
		data32 = data32 |
			(0 << 1) |  // emulation_check_off // VP9 do not have emulation
			(1 << 0)    // startcode_check_on
			;
		WRITE_VREG(HEVC_SHIFT_STATUS, data32);

		WRITE_VREG(HEVC_SHIFT_CONTROL,
			(0 << 14) | // disable_start_code_protect
			(1 << 10) | // length_zero_startcode_en // for VP9
			(1 << 9) | // length_valid_startcode_en // for VP9
			(3 << 6) | // sft_valid_wr_position
			(2 << 4) | // emulate_code_length_sub_1
			(3 << 1) | // start_code_length_sub_1 // VP9 use 0x00000001 as startcode (4 Bytes)
			(1 << 0)   // stream_shift_enable
			);

		WRITE_VREG(HEVC_CABAC_CONTROL,
			(1 << 0)   // cabac_enable
			);

		WRITE_VREG(HEVC_PARSER_CORE_CONTROL,
			(1 << 0)   // hevc_parser_core_clk_en
			);

	}

	if (!efficiency_mode && back_flag && first_flag) {
		// Initial IQIT_SCALELUT memory -- just to avoid X in simulation
		//if (debug&VP9_DEBUG_BUFMGR)
			//printk("[test.c] Initial IQIT_SCALELUT memory -- just to avoid X in simulation...\n");
		WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR, 0); // cfg_p_addr
		for (i=0; i<1024; i++) WRITE_VREG(HEVC_IQIT_SCALELUT_DATA, 0);
		WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR_DBE1, 0); // cfg_p_addr
		for (i=0; i<1024; i++) WRITE_VREG(HEVC_IQIT_SCALELUT_DATA_DBE1, 0);
	}
	if (!efficiency_mode && front_flag) {
		WRITE_VREG(HEVC_STREAM_SWAP_TEST, 0);
		//pyx need check by rain
		//WRITE_VREG(HEVC_DECODE_PIC_BEGIN_REG, 0);
		//WRITE_VREG(HEVC_DECODE_PIC_NUM_REG, decode_pic_num);
#if 0
		// Send parser_cmd
		//if (debug) //printk("[test.c] SEND Parser Command ...\n");
		WRITE_VREG(HEVC_PARSER_CMD_WRITE, (1<<16) | (0<<0));
		for (i=0; i<PARSER_CMD_NUMBER; i++) {
		WRITE_VREG(HEVC_PARSER_CMD_WRITE, parser_cmd[i]);
		}

		WRITE_VREG(HEVC_PARSER_CMD_SKIP_0, PARSER_CMD_SKIP_CFG_0);
		WRITE_VREG(HEVC_PARSER_CMD_SKIP_1, PARSER_CMD_SKIP_CFG_1);
		WRITE_VREG(HEVC_PARSER_CMD_SKIP_2, PARSER_CMD_SKIP_CFG_2);
#endif
		WRITE_VREG(HEVC_PARSER_IF_CONTROL,
			//  (1 << 8) | // sao_sw_pred_enable
			(1 << 5) | // parser_sao_if_en
			(1 << 2) | // parser_mpred_if_en
			(1 << 0) // parser_scaler_if_en
			);

		// Changed to Start MPRED in microcode
		/*
		//printk("[test.c] Start MPRED\n");
		WRITE_VREG(P_HEVC_MPRED_INT_STATUS,
			(1<<31)
			);
		*/
	}
	if (!efficiency_mode && back_flag) {
		//if (debug) //printk("[test.c] Reset IPP\n");
		WRITE_VREG(HEVCD_IPP_TOP_CNTL,
			(0 << 1) | // enable ipp
			(1 << 0)   // software reset ipp and mpp
			);
		WRITE_VREG(HEVCD_IPP_TOP_CNTL,
			(1 << 1) | // enable ipp
			(0 << 0)   // software reset ipp and mpp
			);

		WRITE_VREG(HEVCD_IPP_TOP_CNTL_DBE1,
			(0 << 1) | // enable ipp
			(1 << 0)   // software reset ipp and mpp
			);
		WRITE_VREG(HEVCD_IPP_TOP_CNTL_DBE1,
			(1 << 1) | // enable ipp
			(0 << 0)   // software reset ipp and mpp
			);

		WRITE_VREG(HEVCD_IPP_MULTICORE_CFG, 0x1);// muti core enable
		WRITE_VREG(HEVCD_IPP_MULTICORE_CFG_DBE1, 0x1);// muti core enable

		WRITE_VREG(HEVC_DBLK_MCP, 0x4);//dual core - core 0
		WRITE_VREG(HEVC_DBLK_MCP_DBE1, 0x5);//dual core - core 1

		// Initialize mcrcc and decomp perf counters
		mcrcc_perfcount_reset(pbi);
		decomp_perfcount_reset(pbi);
	}

	if (back_flag && (get_double_write_mode(pbi) & 0x10)) {
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31); // Enable NV21 reference read mode for MC
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1_DBE1, 0x1 << 31); // Enable NV21 reference read mode for MC
	}
	return;
}

static void init_pic_list_hw_fb(struct VP9Decoder_s *pbi)
{
	int32_t i;
	struct VP9_Common_s *const cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *pic_config;
	pbi->ins_offset = 0;

	//WRITE_VREG(P_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x0);
	WRITE_BACK_8(pbi, HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x1 << 1) | (0x1 << 2));

	for (i=0; i<FRAME_BUFFERS; i++) {
		pic_config = &cm->buffer_pool->frame_bufs[i].buf;
		if (pic_config->index < 0)
			break;
		if (pic_config->index >= 0) {
			if (pbi->mmu_enable && ((pic_config->double_write_mode & 0x10) == 0)) {
				WRITE_BACK_32(pbi, HEVCD_MPP_ANC2AXI_TBL_DATA, pic_config->header_adr>>5);
			} else {
				WRITE_BACK_32(pbi, HEVCD_MPP_ANC2AXI_TBL_DATA, pic_config->dw_y_adr>>5);
			}

#ifndef LOSLESS_COMPRESS_MODE
			//pyx no mc_u_v_adr need check again
			//WRITE_VREG(P_HEVCD_MPP_ANC2AXI_TBL_CMD_ADDR, pic_config->mc_u_v_adr|(pic_config->mc_canvas_u_v<<8)|0x1);
			WRITE_BACK_32(pbi, HEVCD_MPP_ANC2AXI_TBL_DATA, pic_config->mc_u_v_adr>>5);
#else
			if (get_double_write_mode(pbi) & 0x10) {
					WRITE_BACK_32(pbi, HEVCD_MPP_ANC2AXI_TBL_DATA, pic_config->dw_u_v_adr >> 5);
			}
#endif
		}
	}
	WRITE_BACK_8(pbi, HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);

#if 0
	if (first_flag) {
	// Zero out canvas registers in IPP -- avoid simulation X
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0<<1) | 1);
	for (i=0; i<32; i++) {
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR, 0);
		}
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR_DBE1, (0 << 8) | (0<<1) | 1);
	for (i=0; i<32; i++) {
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR_DBE1, 0);
		}
	}
#endif
}

void print_hevc_b_data_path_monitor(int frame_count)
{
		uint32_t total_clk_count;
		uint32_t path_transfer_count;
		uint32_t path_wait_count;
		uint32_t path_status;
	uint32_t path_wait_ratio;

		pr_info("\n[WAITING DATA/CMD] Parser/IQIT/IPP/DBLK/OW/DDR/MPRED_IPP_CMD/IPP_DBLK_CMD\n");

	//---------------------- CORE 0 -------------------------------
		WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0); // Disable monitor and set rd_idx to 0
		total_clk_count = READ_VREG(HEVC_PATH_MONITOR_DATA);

		WRITE_VREG(HEVC_PATH_MONITOR_CTRL, (1<<4)); // Disable monitor and set rd_idx to 1

	// parser --> iqit
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info("[P%d HEVC CORE0 PATH] WAITING Ratio : %d",
		frame_count,
		path_wait_ratio);

	// iqit --> ipp
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// dblk <-- ipp
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %.2d", path_wait_ratio);

	// dblk --> ow
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// <--> DDR
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// IMP
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// path status
	path_status = READ_VREG(HEVC_PATH_MONITOR_DATA);

	// CMD
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

#if 0
		WRITE_VREG(P_HEVC_PARSER_IF_MONITOR_CTRL, (2<<4)); // Disable monitor and set rd_idx to 2

	// Parser-Mpred CMD
		path_transfer_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA);
		path_wait_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0.0;
	else path_wait_ratio = (float)path_wait_count/(float)path_transfer_count;
		printk(" %.2f", path_wait_ratio);

	// Parser-SAO CMD
		path_transfer_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA);
		path_wait_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA);
	if (path_transfer_count == 0) path_wait_ratio = 0.0;
	else path_wait_ratio = (float)path_wait_count/(float)path_transfer_count;
		printk(" %.2f\n", path_wait_ratio);
	}
#else
	pr_info("\n");
#endif
	//---------------------- CORE 1 -------------------------------
		WRITE_VREG(HEVC_PATH_MONITOR_CTRL_DBE1, 0); // Disable monitor and set rd_idx to 0
		total_clk_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);

		WRITE_VREG(HEVC_PATH_MONITOR_CTRL_DBE1, (1<<4)); // Disable monitor and set rd_idx to 1

	// parser --> iqit
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info("[P%d HEVC CORE1 PATH] WAITING Ratio : %d",
		frame_count,
		path_wait_ratio);

	// iqit --> ipp
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// dblk <-- ipp
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// dblk --> ow
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// <--> DDR
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// IMP
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

	// path status
	path_status = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);

	// CMD
		path_transfer_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(HEVC_PATH_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0;
	else path_wait_ratio = path_wait_count * 100 / path_transfer_count;
		pr_info(" %d", path_wait_ratio);

# if 0
		WRITE_VREG(P_HEVC_PARSER_IF_MONITOR_CTRL, (2<<4)); // Disable monitor and set rd_idx to 2

	// Parser-Mpred CMD
		path_transfer_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0.0;
	else path_wait_ratio = (float)path_wait_count/(float)path_transfer_count;
		printk(" %.2f", path_wait_ratio);

	// Parser-SAO CMD
		path_transfer_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA_DBE1);
		path_wait_count = READ_VREG(P_HEVC_PARSER_IF_MONITOR_DATA_DBE1);
	if (path_transfer_count == 0) path_wait_ratio = 0.0;
	else path_wait_ratio = (float)path_wait_count/(float)path_transfer_count;
		printk(" %.2f\n", path_wait_ratio);
	}
#else
	pr_info("\n");
#endif
}

static void vp9_config_work_space_hw_fb(struct VP9Decoder_s *pbi, int front_flag, int back_flag)
{
	struct BuffInfo_s* buf_spec = pbi->work_space_buf;
	struct VP9_Common_s *const cm = &pbi->common;
	uint32_t data32;
	int losless_comp_header_size = compute_losless_comp_header_size(pbi, cm->width, cm->height);
	int losless_comp_body_size = compute_losless_comp_body_size(pbi, cm->width, cm->height, cm->bit_depth == 10);
	int losless_comp_header_size_dw = compute_losless_comp_header_size(pbi, cm->width, cm->height);
	int losless_comp_body_size_dw = compute_losless_comp_body_size(pbi, cm->width, cm->height, cm->bit_depth == 10);

	if (cm->width == 0) {
		losless_comp_header_size = compute_losless_comp_header_size(pbi, pbi->init_pic_w, pbi->init_pic_h);
		losless_comp_body_size = compute_losless_comp_body_size(pbi, pbi->init_pic_w, pbi->init_pic_h, buf_alloc_depth == 10);
		losless_comp_header_size_dw = compute_losless_comp_header_size(pbi, pbi->init_pic_w, pbi->init_pic_h);
		losless_comp_body_size_dw = compute_losless_comp_body_size(pbi, pbi->init_pic_w, pbi->init_pic_h, buf_alloc_depth == 10);
	}
//    if (debug) //printk("%s %x %x %x %x %x %x %x %x %x %x %x %x\n", __func__,
//			buf_spec->ipp.buf_start,
//			buf_spec->start_adr,
//			buf_spec->short_term_rps.buf_start,
//			buf_spec->vps.buf_start,
//			buf_spec->sps.buf_start,
//                        buf_spec->pps.buf_start,
//                        buf_spec->sao_up.buf_start,
//                        buf_spec->swap_buf.buf_start,
//			buf_spec->swap_buf2.buf_start,
//			buf_spec->scalelut.buf_start,
//			buf_spec->dblk_para.buf_start,
//			buf_spec->dblk_data.buf_start);
//--rb--

	if (back_flag) {
		WRITE_VREG(HEVCD_IPP_LINEBUFF_BASE,buf_spec->ipp0.buf_start);
		WRITE_VREG(HEVCD_IPP_LINEBUFF_BASE2,buf_spec->ipp1.buf_start);
		WRITE_VREG(HEVCD_IPP_LINEBUFF_BASE_DBE1,buf_spec->ipp1.buf_start);
		WRITE_VREG(HEVCD_IPP_LINEBUFF_BASE2_DBE1,buf_spec->ipp0.buf_start);
	}
	//--rb--
	//WRITE_VREG(P_HEVCD_IPP_LINEBUFF_BASE,buf_spec->ipp.buf_start);

	if (front_flag) {
	{
		WRITE_VREG(HEVC_RPM_BUFFER, pbi->rpm_phy_addr);
	}
	WRITE_VREG(HEVC_SHORT_TERM_RPS, buf_spec->short_term_rps.buf_start);
	//WRITE_VREG(HEVC_VPS_BUFFER, buf_spec->vps.buf_start);
	//WRITE_VREG(HEVC_SPS_BUFFER, buf_spec->sps.buf_start);
	WRITE_VREG(HEVC_PPS_BUFFER, buf_spec->pps.buf_start);
	WRITE_VREG(HEVC_SAO_UP, buf_spec->sao_up.buf_start);
	WRITE_VREG(HEVC_STREAM_SWAP_BUFFER, buf_spec->swap_buf.buf_start);
	WRITE_VREG(HEVC_STREAM_SWAP_BUFFER2, buf_spec->swap_buf2.buf_start);
	WRITE_VREG(HEVC_SCALELUT, buf_spec->scalelut.buf_start);
	}
	if (back_flag) {
#ifdef LPF_OCT2017
	WRITE_VREG(HEVC_DBLK_CFGE, buf_spec->dblk_para.buf_start); // cfg_addr_adp
	WRITE_VREG(HEVC_DBLK_CFGE_DBE1, buf_spec->dblk_para.buf_start); // cfg_addr_adp
#else
	WRITE_VREG(HEVC_DBLK_CFG4, buf_spec->dblk_para.buf_start); // cfg_addr_cif
	WRITE_VREG(HEVC_DBLK_CFG4_DBE1, buf_spec->dblk_para.buf_start); // cfg_addr_cif
#endif
	WRITE_VREG(HEVC_DBLK_CFG5, buf_spec->dblk_data.buf_start); // cfg_addr_xio
	WRITE_VREG(HEVC_DBLK_CFG5_DBE1, buf_spec->dblk_data.buf_start); // cfg_addr_xio

#ifdef MAP_8K
	/*
	* data32 = (READ_VREG(P_HEVC_DBLK_CFG3)>>8) & 0xff; // xio left offset, default is 0x40
	* data32 = data32 * 2;
	* data32 = (READ_VREG(P_HEVC_DBLK_CFG3)>>16) & 0xff; // adp left offset, default is 0x040
	* data32 = data32 * 2;
	*/
	WRITE_VREG(HEVC_DBLK_CFG3, 0x808010); // make left storage 2 x 4k
	WRITE_VREG(HEVC_DBLK_CFG3_DBE1, 0x808010); // make left storage 2 x 4k
#endif

#ifdef LOSLESS_COMPRESS_MODE
	if (pbi->mmu_enable) {
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1,(0x1<< 4)); // bit[4] : paged_mem_mode
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1_DBE1,(0x1<< 4)); // bit[4] : paged_mem_mode
		//WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL2,0);
	} else {
		// if (cur_pic_config->bit_depth == VPX_BITS_10) WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL1, (0<<3)); // bit[3] smem mdoe
		// else WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL1, (1<<3)); // bit[3] smem mdoe
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL2,(losless_comp_body_size >> 5));
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL2_DBE1,(losless_comp_body_size >> 5));
	}
	//WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL2,(losless_comp_body_size >> 5));
	//WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL3,(0xff<<20) | (0xff<<10) | 0xff); //8-bit mode
	WRITE_VREG(HEVC_CM_BODY_LENGTH,losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_OFFSET,losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_LENGTH,losless_comp_header_size);
	WRITE_VREG(HEVC_CM_BODY_LENGTH_DBE1,losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_OFFSET_DBE1,losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_LENGTH_DBE1,losless_comp_header_size);
	if (pbi->dw_mmu_enable) {
		WRITE_VREG(HEVC_CM_BODY_LENGTH2,losless_comp_body_size_dw);
		WRITE_VREG(HEVC_CM_HEADER_OFFSET2,losless_comp_body_size_dw);
		WRITE_VREG(HEVC_CM_HEADER_LENGTH2,losless_comp_header_size_dw);
		WRITE_VREG(HEVC_CM_BODY_LENGTH2_DBE1,losless_comp_body_size_dw);
		WRITE_VREG(HEVC_CM_HEADER_OFFSET2_DBE1,losless_comp_body_size_dw);
		WRITE_VREG(HEVC_CM_HEADER_LENGTH2_DBE1,losless_comp_header_size_dw);
	}
	if (get_double_write_mode(pbi) & 0x10) {
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1_DBE1, 0x1 << 31);
	}
#else
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1,0x1 << 31);
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1_DBE1,0x1 << 31);
#endif

	if (pbi->mmu_enable) {
		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR, buf_spec->mmu_vbh.buf_start);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR, buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size/4);
		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR_DBE1, buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size/2);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR_DBE1, buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size/2 + buf_spec->mmu_vbh.buf_size/4);

		/* use HEVC_CM_HEADER_START_ADDR */
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 |= (1<<10);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);

		data32 = READ_VREG(HEVC_SAO_CTRL5_DBE1);
		data32 |= (1<<10);
		WRITE_VREG(HEVC_SAO_CTRL5_DBE1, data32);
	}
	if (pbi->dw_mmu_enable) {
		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR2, buf_spec->mmu_vbh_dw.buf_start);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR2, buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size/4);
		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR2_DBE1, buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size/2);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR2_DBE1, buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size/2 + buf_spec->mmu_vbh_dw.buf_size/4);

		/* use HEVC_CM_HEADER_START_ADDR */
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 |= (1<<15);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
		data32 = READ_VREG(HEVC_SAO_CTRL5_DBE1);
		data32 |= (1<<15);
		WRITE_VREG(HEVC_SAO_CTRL5_DBE1, data32);
	}
	}
	if (front_flag) {
#ifdef CO_MV_COMPRESS
		data32 = READ_VREG(HEVC_MPRED_CTRL4);
		data32 |=  (1<<1);
		WRITE_VREG(HEVC_MPRED_CTRL4, data32);
#endif
	}
}

void vp9_hw_init(struct VP9Decoder_s *pbi, int first_flag, int front_flag, int back_flag)
{
//pyx checked decode_pic_begin decode_pic_num need not use
	//int  decode_pic_begin = picParam[2];
	//int decode_pic_num = picParam[3];
	//int  decode_pic_begin = 0;
	//int decode_pic_num = 0;
	uint32_t data32;
	uint32_t tmp = 0;
	struct BuffInfo_s *buf_spec = pbi->work_space_buf;
	struct loopfilter *lf = pbi->lf;
	//struct loop_filter_info_n *lfi = pbi->lfi;

	if ((pbi->front_back_mode != 1)|| test_debug == 20) {
		if (front_flag)
		vp9_hw_ctx_restore(pbi);
		if (back_flag) {
		/* clear mailbox interrupt */
		WRITE_VREG(pbi->backend_ASSIST_MBOX0_CLR_REG, 1);

		/* enable mailbox interrupt */
		WRITE_VREG(pbi->backend_ASSIST_MBOX0_MASK, 1);

		}
		return;
	}

	if (front_flag) {
		data32 = READ_VREG(HEVC_ASSIST_FB_CTL);
		data32 = data32 | (3 << 7) | (1 << 0);
		tmp = (1 << 1) | (1 << 9) | (1 << 10);
		data32 &= ~tmp;
		WRITE_VREG(HEVC_ASSIST_FB_CTL, data32);
	}

	if (back_flag) {
		data32 = READ_VREG(HEVC_ASSIST_FB_CTL);
		data32 = data32 | (3 << 7) | (1 << 2) | (1 << 5);
		tmp = (1 << 3) | (1 << 13) |  (1 << 11) | (1 << 6) | (1 << 14) | (1 << 12);
		data32 &= ~tmp;
		WRITE_VREG(HEVC_ASSIST_FB_CTL, data32);
	}

	if (back_flag) {
#ifdef  MCREAD_MERGE_BYPASS
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, 0x1);
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2_DBE1, 0x1);
#else
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, 0x2 << 1);
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2_DBE1, 0x2 << 1);
#endif
	}
	vp9_config_work_space_hw_fb(pbi, front_flag, back_flag);
	if (test_debug == 11) {

			test_debug = 10;
			return;
		}
	if (!efficiency_mode && pbi->pic_list_init_done && front_flag)
		init_pic_list_hw_fb(pbi);

	if (front_flag) {
	WRITE_VREG(VP9_SEG_MAP_BUFFER, buf_spec->seg_map.buf_start);
	WRITE_VREG(VP9_PROB_SWAP_BUFFER, pbi->prob_buffer_phy_addr);
	WRITE_VREG(VP9_COUNT_SWAP_BUFFER, pbi->count_buffer_phy_addr);
	}
	if (back_flag) {
		//pyx need pbi->mmu_enable && ((pbi->double_write_mode & 0x10) == 0)??
	if (pbi->mmu_enable) {
		WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR, pbi->frame_mmu_map_phy_addr);
		WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR_DBE1, pbi->frame_mmu_map_phy_addr_1); //new dual
		WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL, pbi->frame_mmu_map_phy_addr);
		WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL_DBE1, pbi->frame_mmu_map_phy_addr_1);

		if (pbi->dw_mmu_enable) {
		//WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR2, FRAME_MMU_MAP_ADDR_DW);
			WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL2, pbi->frame_mmu_dw_map_phy_addr);
			WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL2_DBE1, pbi->frame_mmu_dw_map_phy_addr_1); //new dual
			vp9_print(pbi, 0, "WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL2, 0x%llx\n", (u64)pbi->frame_mmu_dw_map_phy_addr);
			vp9_print(pbi, 0, "WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL2_DBE1, 0x%llx\n", (u64)pbi->frame_mmu_dw_map_phy_addr_1);
		}
	}
	}

	vp9_init_decoder_hw_fb(pbi, 0, 0, first_flag, front_flag, back_flag);
	if (test_debug == 12) {

			test_debug = 10;
			return;
		}
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "Leaving vp9_init_decoder_hw\n");
//  if (back_flag && first_flag) {
	if (back_flag) {
#ifdef VP9_LPF_LVL_UPDATE
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[test.c] vp9_loop_filter_init (run once before decoding start)\n");
		lf->sharpness_level = 0; // init to 0
		vp9_loop_filter_init(pbi);
#endif

		/* clear mailbox interrupt */
		WRITE_VREG(pbi->backend_ASSIST_MBOX0_CLR_REG, 1);

		/* enable mailbox interrupt */
		WRITE_VREG(pbi->backend_ASSIST_MBOX0_MASK, 1);
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "back irq enabled\n");
	}

	if (!efficiency_mode && back_flag) {
// Set MCR fetch priorities
		data32 = 0x1 | (0x1 << 2) | (0x1 <<3) | (24 << 4) | (32 << 11) | (24 << 18) | (32 << 25);
		WRITE_VREG(HEVCD_MPP_DECOMP_AXIURG_CTL, data32);
		WRITE_VREG(HEVCD_MPP_DECOMP_AXIURG_CTL_DBE1, data32);

#ifdef DYN_CACHE
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "HEVC DYN MCRCC\n");
		WRITE_VREG(HEVCD_IPP_DYN_CACHE,0x2b);//enable new mcrcc
		WRITE_VREG(HEVCD_IPP_DYN_CACHE_DBE1,0x2b);//enable new mcrcc
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "HEVC DYN MCRCC\n");
#endif
	}

	if (!efficiency_mode && front_flag) {
//Start JT
#if 1
#if 0
	if (debug&VP9_DEBUG_BUFMGR)
		printk("[test.c] Enable BitStream Fetch\n");

	data32 = READ_VREG(HEVC_STREAM_CONTROL);
	data32 = data32 |
		(1 << 0) // stream_fetch_enable
		;
	WRITE_VREG(HEVC_STREAM_CONTROL, data32);

	if (debug&VP9_DEBUG_BUFMGR)
		printk("[test.c] Config STREAM_FIFO_CTL\n");
	data32 = READ_VREG(HEVC_STREAM_FIFO_CTL);
	data32 = data32 |
		(1 << 29) // stream_fifo_hole
		;
	WRITE_VREG(HEVC_STREAM_FIFO_CTL, data32);

	data32 = READ_VREG(HEVC_SHIFT_STARTCODE);
	if ((data32 != 0x00000100) && (data32 != 0x00000001)) { print_scratch_error(29); return; }
	data32 = READ_VREG(HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x00000300) { print_scratch_error(30); return; }
	WRITE_VREG(HEVC_SHIFT_STARTCODE, 0x12345678);
	WRITE_VREG(HEVC_SHIFT_EMULATECODE, 0x9abcdef0);
	data32 = READ_VREG(HEVC_SHIFT_STARTCODE);
	if (data32 != 0x12345678) { print_scratch_error(31); return; }
	data32 = READ_VREG(HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x9abcdef0) { print_scratch_error(32); return; }

	WRITE_VREG(HEVC_STREAM_PACKET_LENGTH, 0x11223344);
	data32 = READ_VREG(HEVC_STREAM_PACKET_LENGTH);
	if (data32 != 0x11223344) { print_scratch_error(33); return; }
	WRITE_VREG(HEVC_STREAM_PACKET_LENGTH, 0);
#endif
	WRITE_VREG(HEVC_SHIFT_STARTCODE, 0x00000001); // VP9 use 4 Bytes Startcode
	WRITE_VREG(HEVC_SHIFT_EMULATECODE, 0x00000300);
#endif
// End JT
	}

	if (front_flag) {
#if 0 //def SIMULATION
	if (decode_pic_begin == 0)
		WRITE_VREG(HEVC_WAIT_FLAG, 1);
	else
		WRITE_VREG(HEVC_WAIT_FLAG, 0);
#else
	WRITE_VREG(HEVC_WAIT_FLAG, 1);
#endif

	/* disable PSCALE for hardware sharing */
#ifdef DOS_PROJECT
#else
	WRITE_VREG(HEVC_PSCALE_CTRL, 0);
#endif
	if (test_debug == 13) {

			test_debug = 10;
			return;
		}
	//WRITE_VREG(HEVC_ASSIST_AXIADDR_PREFIX, 0xa55a5aa5);
	//printk("HEVC_ASSIST_AXIADDR_PREFIX  : 0x%x\n", READ_VREG(HEVC_ASSIST_AXIADDR_PREFIX));

	//WRITE_VREG(DEBUG_REG1, 0x0);  //no debug
	if (first_flag)
		WRITE_VREG(NAL_SEARCH_CTL, 0x8); //check vps/sps/pps/i-slice in ucode
	WRITE_VREG(DECODE_STOP_POS, 0x0);

	/* clear mailbox interrupt */
	WRITE_VREG(pbi->ASSIST_MBOX0_CLR_REG, 1);

	/* enable mailbox interrupt */
	WRITE_VREG(pbi->ASSIST_MBOX0_MASK, 1);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "front irq enabled\n");
	}

}

static void copy_loopbufs_ptr(buff_ptr_t* trg, buff_ptr_t* src)
{
	trg->mmu0_ptr = src->mmu0_ptr;
	trg->mmu1_ptr = src->mmu1_ptr;
	trg->lmem0_ptr = src->lmem0_ptr;
	trg->mpred_imp0_ptr = src->mpred_imp0_ptr;
	trg->mpred_imp1_ptr = src->mpred_imp1_ptr;
	trg->sys_imem_ptr = src->sys_imem_ptr;
	trg->sys_imem_ptr_v = src->sys_imem_ptr_v;
}

static int init_fb_bufstate(struct VP9Decoder_s *pbi)
{
	int size = 0;
	int ret;
	dma_addr_t tmp_phy_adr;
	unsigned long tmp_adr = 0;

	int mmu_4k_number = pbi->fb_ifbuf_num * vp9_mmu_page_num(pbi, pbi->max_pic_w,
			pbi->max_pic_h, buf_alloc_depth == 10); //hevc->bit_depth_luma == 8);
	int mmu_map_size = ((mmu_4k_number * 4) >> 6) << 6;
	struct vdec_s *vdec = hw_to_vdec(pbi);
	int tvp_flag = vdec_secure(vdec) ? CODEC_MM_FLAGS_TVP : 0;

	if (mmu_4k_number <= 0) {
		vp9_err(pbi, 0, "%s: invalid mmu_4k_number value: %d\n", __func__, mmu_4k_number);
		return -1;
	}
	pbi->fb_buf_sys_imem.buf_size = IFBUF_SYS_IMEM_SIZE * pbi->fb_ifbuf_num;
	pbi->fb_buf_sys_imem_addr =
		dma_alloc_coherent(amports_get_dma_device(),
		pbi->fb_buf_sys_imem.buf_size,
		&tmp_phy_adr, GFP_KERNEL);
	pbi->fb_buf_sys_imem.buf_start = tmp_phy_adr;
	if (pbi->fb_buf_sys_imem_addr == NULL) {
		vp9_err(pbi, 0, "%s: failed to alloc fb_buf_sys_imem\n", __func__);
		return -ENOMEM;
	}
	memset(pbi->fb_buf_sys_imem_addr, 0, pbi->fb_buf_sys_imem.buf_size);
	pbi->fb_buf_sys_imem.buf_end = pbi->fb_buf_sys_imem.buf_start + pbi->fb_buf_sys_imem.buf_size;

	pbi->mmu_box_fb = decoder_mmu_box_alloc_box(DRIVER_NAME,
		vdec->resman_ssid, 2,
		(mmu_4k_number << 12) * 2,
		tvp_flag
		);

	pbi->fb_buf_mmu0_addr =
			dma_alloc_coherent(amports_get_dma_device(),
			mmu_map_size,
			&tmp_phy_adr, GFP_KERNEL);
	pbi->fb_buf_mmu0.buf_start = tmp_phy_adr;
	if (pbi->fb_buf_mmu0_addr == NULL) {
		vp9_err(pbi, 0, "%s: failed to alloc fb_mmu0_map\n", __func__);
		return -ENOMEM;
	}
	memset(pbi->fb_buf_mmu0_addr, 0, mmu_map_size);
	pbi->fb_buf_mmu0.buf_size = mmu_map_size;
	pbi->fb_buf_mmu0.buf_end = pbi->fb_buf_mmu0.buf_start + mmu_map_size;

	pbi->fb_buf_mmu1_addr =
			dma_alloc_coherent(amports_get_dma_device(),
			mmu_map_size,
			&tmp_phy_adr, GFP_KERNEL);
	pbi->fb_buf_mmu1.buf_start = tmp_phy_adr;
	if (pbi->fb_buf_mmu1_addr == NULL) {
		vp9_err(pbi, 0, "%s: failed to alloc fb_mmu1_map\n", __func__);
		return -ENOMEM;
	}
	memset(pbi->fb_buf_mmu1_addr, 0, mmu_map_size);
	pbi->fb_buf_mmu1.buf_size = mmu_map_size;
	pbi->fb_buf_mmu1.buf_end = pbi->fb_buf_mmu1.buf_start + mmu_map_size;

	ret = decoder_mmu_box_alloc_idx(
			pbi->mmu_box_fb,
			0,
			mmu_4k_number,
			pbi->fb_buf_mmu0_addr);
	if (ret != 0) {
		vp9_err(pbi, 0, "%s: failed to alloc fb_mmu0 pages", __func__);
		return -ENOMEM;
	}

	ret = decoder_mmu_box_alloc_idx(
			pbi->mmu_box_fb,
			1,
			mmu_4k_number,
			pbi->fb_buf_mmu1_addr);
	if (ret != 0) {
		vp9_err(pbi, 0, "%s: failed to alloc fb_mmu1 pages", __func__);
		return -ENOMEM;
	}

	pbi->fb_buf_lmem0.buf_size = IFBUF_LMEM0_SIZE * pbi->fb_ifbuf_num;
	size += pbi->fb_buf_lmem0.buf_size;
	ret = decoder_bmmu_box_alloc_buf_phy(pbi->bmmu_box,
			BMMU_IFBUF_LMEM0_ID, pbi->fb_buf_lmem0.buf_size,
			DRIVER_NAME, &tmp_adr);
	pbi->fb_buf_lmem0.buf_start = tmp_adr;
	pbi->fb_buf_lmem0.buf_end = pbi->fb_buf_lmem0.buf_start + pbi->fb_buf_lmem0.buf_size;

	pbi->fb_buf_mpred_imp0.buf_size = IFBUF_MPRED_IMP0_SIZE * pbi->fb_ifbuf_num;
	size += pbi->fb_buf_mpred_imp0.buf_size;
	ret = decoder_bmmu_box_alloc_buf_phy(pbi->bmmu_box,
			BMMU_IFBUFF_MPRED_IMP0_ID, pbi->fb_buf_mpred_imp0.buf_size,
			DRIVER_NAME, &tmp_adr);
	pbi->fb_buf_mpred_imp0.buf_start = tmp_adr;
	pbi->fb_buf_mpred_imp0.buf_end = pbi->fb_buf_mpred_imp0.buf_start + pbi->fb_buf_mpred_imp0.buf_size;

	pbi->fb_buf_mpred_imp1.buf_size = IFBUF_MPRED_IMP1_SIZE * pbi->fb_ifbuf_num;
	size += pbi->fb_buf_mpred_imp1.buf_size;
	ret = decoder_bmmu_box_alloc_buf_phy(pbi->bmmu_box,
			BMMU_IFBUFF_MPRED_IMP1_ID, pbi->fb_buf_mpred_imp1.buf_size,
			DRIVER_NAME, &tmp_adr);
	pbi->fb_buf_mpred_imp1.buf_start = tmp_adr;
	pbi->fb_buf_mpred_imp1.buf_end = pbi->fb_buf_mpred_imp1.buf_start + pbi->fb_buf_mpred_imp1.buf_size;

	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "%s workspace (%x %x) size = %x\n", __func__, pbi->fb_buf_mmu0.buf_start, pbi->fb_buf_mpred_imp1.buf_end, pbi->fb_buf_mpred_imp1.buf_end-pbi->fb_buf_mmu0.buf_start);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_buf_mmu0.buf_start        :%x\n"  , pbi->fb_buf_mmu0.buf_start         );
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_buf_mmu1.buf_start        :%x\n"  , pbi->fb_buf_mmu1.buf_start         );
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_buf_lmem0.buf_start       :%x\n"  , pbi->fb_buf_lmem0.buf_start            );
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_buf_mpred_imp0.buf_start  :%x\n"  , pbi->fb_buf_mpred_imp0.buf_start            );
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_buf_mpred_imp1.buf_start  :%x\n"  , pbi->fb_buf_mpred_imp1.buf_start            );
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "total size                   :%x\n"  , size);

	pbi->fr.mmu0_ptr = pbi->fb_buf_mmu0.buf_start;
	pbi->bk.mmu0_ptr = pbi->fb_buf_mmu0.buf_start;
	pbi->fr.mmu1_ptr = pbi->fb_buf_mmu1.buf_start;
	pbi->bk.mmu1_ptr = pbi->fb_buf_mmu1.buf_start;
	pbi->fr.lmem0_ptr = pbi->fb_buf_lmem0.buf_start;
	pbi->bk.lmem0_ptr = pbi->fb_buf_lmem0.buf_start;
	pbi->fr.mpred_imp0_ptr = pbi->fb_buf_mpred_imp0.buf_start;
	pbi->bk.mpred_imp0_ptr = pbi->fb_buf_mpred_imp0.buf_start;
	pbi->fr.mpred_imp1_ptr = pbi->fb_buf_mpred_imp1.buf_start;
	pbi->bk.mpred_imp1_ptr = pbi->fb_buf_mpred_imp1.buf_start;
	pbi->fr.sys_imem_ptr = pbi->fb_buf_sys_imem.buf_start;
	pbi->bk.sys_imem_ptr = pbi->fb_buf_sys_imem.buf_start;
	pbi->fr.sys_imem_ptr_v = pbi->fb_buf_sys_imem_addr;

	return 0;
}

static void uninit_fb_bufstate(struct VP9Decoder_s* pbi)
{
	//pyx modify need check
	int i;
	for (i = BMMU_IFBUF_LMEM0_ID; i <= BMMU_IFBUFF_MPRED_IMP1_ID; i++) {
		decoder_bmmu_box_free_idx(pbi->bmmu_box, i);
	}

	if (pbi->fb_buf_mmu0_addr) {
		dma_free_coherent(amports_get_dma_device(),
				pbi->fb_buf_mmu0.buf_size, pbi->fb_buf_mmu0_addr,
					pbi->fb_buf_mmu0.buf_start);
		pbi->fb_buf_mmu0_addr = NULL;
	}
	if (pbi->fb_buf_mmu1_addr) {
		dma_free_coherent(amports_get_dma_device(),
				pbi->fb_buf_mmu1.buf_size, pbi->fb_buf_mmu1_addr,
					pbi->fb_buf_mmu1.buf_start);
		pbi->fb_buf_mmu1_addr = NULL;
	}
	if (pbi->mmu_box_fb) {
		decoder_mmu_box_free(pbi->mmu_box_fb);
		pbi->mmu_box_fb = NULL;
	}
	if (pbi->fb_buf_sys_imem_addr) {
		dma_free_coherent(amports_get_dma_device(),
			pbi->fb_buf_sys_imem.buf_size, pbi->fb_buf_sys_imem_addr,
			pbi->fb_buf_sys_imem.buf_start);
		pbi->fb_buf_sys_imem_addr = NULL;
	}
}

//pyx  no show frame how to do
static void read_bufstate_front(struct VP9Decoder_s *pbi)
{
	pbi->fr.mmu0_ptr = READ_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR0);
	pbi->fr.mmu1_ptr = READ_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR1);
	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 4);
	pbi->fr.lmem0_ptr = READ_VREG(HEVC_ASSIST_RING_F_WPTR);
	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 2);
	pbi->fr.mpred_imp0_ptr = READ_VREG(HEVC_ASSIST_RING_F_WPTR);
	WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 3);
	pbi->fr.mpred_imp1_ptr = READ_VREG(HEVC_ASSIST_RING_F_WPTR);

	pbi->fr.sys_imem_ptr = pbi->sys_imem_ptr;
	pbi->fr.sys_imem_ptr_v = pbi->sys_imem_ptr_v;
}

static void print_bufstate_front(struct VP9Decoder_s *pbi)
{
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "mmu0_ptr: 0x%x\n", pbi->fr.mmu0_ptr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "mmu1_ptr: 0x%x\n", pbi->fr.mmu1_ptr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "lmem0buf fwptr : 0x%x\n", pbi->fr.lmem0_ptr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "mpredimp0 fwptr : 0x%x\n", pbi->fr.mpred_imp0_ptr);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "mpredimp1 fwptr : 0x%x\n", pbi->fr.mpred_imp1_ptr);
}

static int front_decpic_done_update(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *cm = &pbi->common;
	int i;
	//WRITE_VREG(HEVC_DECODE_SIZE, 0xffffffff);
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "========= HEVC_DECPIC_DATA_DONE == \n");

	if (pbi->front_back_mode == 1) {
		read_bufstate_front(pbi);
		print_bufstate_front(pbi);

		WRITE_VREG(HEVC_ASSIST_FB_PIC_CLR, 1);

		WRITE_VREG(HEVC_DEC_STATUS_REG, HEVC_DEC_IDLE);
		pbi->frontend_decoded_count++;
		pbi->next_be_decode_pic[pbi->fb_wr_pos] = &cm->cur_frame->buf;
		mutex_lock(&pbi->fb_mutex);
		pbi->fb_wr_pos++;
		if (pbi->fb_wr_pos >= pbi->fb_ifbuf_num)
			pbi->fb_wr_pos = 0;

		if (pbi->fb_wr_pos == pbi->fb_rd_pos) {
			pbi->wait_working_buf = 1;
			vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_wr_pos %d fb_rd_pos %d, set wait_working_buf = 1\n", pbi->fb_wr_pos, pbi->fb_rd_pos);
		} else {
			vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_wr_pos %d fb_rd_pos %d\n", pbi->fb_wr_pos, pbi->fb_rd_pos);
		}
		mutex_unlock(&pbi->fb_mutex);
		for (i = 0; i < 8; i++) {
			pbi->vp9_segment_data[i] = READ_VREG(VP9_QUANT_WR);
		}
		amhevc_stop_f();
	} else {
		pbi->frontend_decoded_count++;
		pbi->next_be_decode_pic[pbi->fb_wr_pos] = &cm->cur_frame->buf;
		mutex_lock(&pbi->fb_mutex);
		pbi->fb_wr_pos++;
		if (pbi->fb_wr_pos >= pbi->fb_ifbuf_num)
			pbi->fb_wr_pos = 0;

		if (pbi->fb_wr_pos == pbi->fb_rd_pos) {
			pbi->wait_working_buf = 1;
				vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_wr_pos %d fb_rd_pos %d, set wait_working_buf = 1\n", pbi->fb_wr_pos, pbi->fb_rd_pos);
		} else {
				vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "fb_wr_pos %d fb_rd_pos %d\n", pbi->fb_wr_pos, pbi->fb_rd_pos);
			}
		mutex_unlock(&pbi->fb_mutex);
		amhevc_stop();
	}

	return 0;
}
#endif  //NEW_FRONT_BACK_CODE END

/*Losless compression body buffer size 4K per 64x32 (jt)*/
static int compute_losless_comp_body_size(struct VP9Decoder_s *pbi,
	int width, int height, uint8_t is_bit_depth_10)
{
	int     width_x64;
	int     height_x32;
	int     bsize;

	width_x64 = width + 63;
	width_x64 >>= 6;
	height_x32 = height + 31;
	height_x32 >>= 5;
	bsize = (is_bit_depth_10?4096:3200)*width_x64*height_x32;
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "%s(%d,%d,%d)=>%d\n",
		__func__, width, height,
		is_bit_depth_10, bsize);

	return  bsize;
}

/* Losless compression header buffer size 32bytes per 128x64 (jt)*/
static int compute_losless_comp_header_size(struct VP9Decoder_s *pbi, int width, int height)
{
	int     width_x128;
	int     height_x64;
	int     hsize;

	width_x128 = width + 127;
	width_x128 >>= 7;
	height_x64 = height + 63;
	height_x64 >>= 6;

	hsize = 32 * width_x128 * height_x64;
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "%s(%d,%d)=>%d\n",
		__func__, width, height,
		hsize);

	return  hsize;
}
#ifdef NEW_FRONT_BACK_CODE
static void init_buff_spec_fb(struct VP9Decoder_s *pbi, struct BuffInfo_s* buf_spec)
{
//pyx check
		//buf_spec->ipp.buf_start = buf_spec->start_adr;
		buf_spec->ipp0.buf_start = buf_spec->start_adr;
		buf_spec->ipp1.buf_start = buf_spec->ipp0.buf_start + buf_spec->ipp0.buf_size;
		buf_spec->sao_abv.buf_start = buf_spec->ipp1.buf_start + buf_spec->ipp1.buf_size;

		buf_spec->sao_vb.buf_start	 = buf_spec->sao_abv.buf_start + buf_spec->sao_abv.buf_size;
		buf_spec->short_term_rps.buf_start	  = buf_spec->sao_vb.buf_start + buf_spec->sao_vb.buf_size;
		buf_spec->vps.buf_start 	= buf_spec->short_term_rps.buf_start + buf_spec->short_term_rps.buf_size;
		buf_spec->sps.buf_start 	= buf_spec->vps.buf_start + buf_spec->vps.buf_size;
		buf_spec->pps.buf_start 	= buf_spec->sps.buf_start + buf_spec->sps.buf_size;
		buf_spec->sao_up.buf_start	= buf_spec->pps.buf_start + buf_spec->pps.buf_size;
		buf_spec->swap_buf.buf_start= buf_spec->sao_up.buf_start + buf_spec->sao_up.buf_size;
		buf_spec->swap_buf2.buf_start  = buf_spec->swap_buf.buf_start + buf_spec->swap_buf.buf_size;
		buf_spec->scalelut.buf_start= buf_spec->swap_buf2.buf_start + buf_spec->swap_buf2.buf_size;
		buf_spec->dblk_para.buf_start = buf_spec->scalelut.buf_start + buf_spec->scalelut.buf_size;
		buf_spec->dblk_data.buf_start = buf_spec->dblk_para.buf_start + buf_spec->dblk_para.buf_size;
		buf_spec->seg_map.buf_start = buf_spec->dblk_data.buf_start + buf_spec->dblk_data.buf_size;
		if (pbi == NULL || pbi->mmu_enable) {
			buf_spec->mmu_vbh.buf_start  = buf_spec->seg_map.buf_start + buf_spec->seg_map.buf_size;
			buf_spec->cm_header.buf_start  = buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size;
#ifdef VP9_10B_MMU_DW
			if (pbi == NULL || pbi->dw_mmu_enable) {
				buf_spec->mmu_vbh_dw.buf_start	= buf_spec->cm_header.buf_start + buf_spec->cm_header.buf_size;
				buf_spec->cm_header_dw.buf_start = buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size;
				buf_spec->mpred_above.buf_start = buf_spec->cm_header_dw.buf_start + buf_spec->cm_header_dw.buf_size;
			} else {
				buf_spec->mpred_above.buf_start = buf_spec->cm_header.buf_start + buf_spec->cm_header.buf_size;
			}
#else
			buf_spec->mpred_above.buf_start = buf_spec->cm_header.buf_start + buf_spec->cm_header.buf_size;
#endif
		} else {
			buf_spec->mpred_above.buf_start = buf_spec->seg_map.buf_start + buf_spec->seg_map.buf_size;
		}
		buf_spec->mpred_mv.buf_start	= buf_spec->mpred_above.buf_start + buf_spec->mpred_above.buf_size;
		buf_spec->fb_mpred_imp0.buf_start	 = buf_spec->mpred_mv.buf_start + buf_spec->mpred_mv.buf_size;
		buf_spec->fb_mpred_imp1.buf_start	 = buf_spec->fb_mpred_imp0.buf_start + buf_spec->fb_mpred_imp0.buf_size;
			buf_spec->tile_header_param.buf_start	 = buf_spec->fb_mpred_imp1.buf_start + buf_spec->fb_mpred_imp1.buf_size;
		buf_spec->lmem.buf_start		 = buf_spec->tile_header_param.buf_start + buf_spec->tile_header_param.buf_size;
		buf_spec->frame_header_lmem.buf_start	  = buf_spec->lmem.buf_start + buf_spec->lmem.buf_size;

		buf_spec->rpm.buf_start 		= buf_spec->frame_header_lmem.buf_start + buf_spec->frame_header_lmem.buf_size;
		buf_spec->prob_buf.buf_start 	= buf_spec->rpm.buf_start + buf_spec->rpm.buf_size;
		buf_spec->prob_cnt_buf.buf_start = buf_spec->prob_buf.buf_start + buf_spec->prob_buf.buf_size;
		buf_spec->end_adr = buf_spec->prob_cnt_buf.buf_start + buf_spec->prob_cnt_buf.buf_size;
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s workspace (%x %x) size = %x\n", __func__,buf_spec->start_adr, buf_spec->end_adr, buf_spec->end_adr-buf_spec->start_adr);
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "ipp0.buf_start			   :%x\n"  , buf_spec->ipp0.buf_start		  );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "ipp1.buf_start			   :%x\n"  , buf_spec->ipp1.buf_start		  );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "sao_abv.buf_start		   :%x\n"  , buf_spec->sao_abv.buf_start		 );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "sao_vb.buf_start		  :%x\n"  , buf_spec->sao_vb.buf_start		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "short_term_rps.buf_start  :%x\n"  , buf_spec->short_term_rps.buf_start );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "vps.buf_start			  :%x\n"  , buf_spec->vps.buf_start 		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "sps.buf_start			  :%x\n"  , buf_spec->sps.buf_start 		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "pps.buf_start			  :%x\n"  , buf_spec->pps.buf_start 		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "sao_up.buf_start		  :%x\n"  , buf_spec->sao_up.buf_start		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "swap_buf.buf_start		  :%x\n"  , buf_spec->swap_buf.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "swap_buf2.buf_start 	  :%x\n"  , buf_spec->swap_buf2.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "scalelut.buf_start		  :%x\n"  , buf_spec->scalelut.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "dblk_para.buf_start 	  :%x\n"  , buf_spec->dblk_para.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "dblk_data.buf_start 	  :%x\n"  , buf_spec->dblk_data.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "mpred_above.buf_start	  :%x\n"  , buf_spec->mpred_above.buf_start    );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "mpred_mv.buf_start		  :%x\n"  , buf_spec->mpred_mv.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "lmem.buf_start		  :%x\n"  , buf_spec->lmem.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "frame_header_lmem.buf_start 			:%x\n"	, buf_spec->frame_header_lmem.buf_start 		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "fb_mpred_imp0.buf_start 	:%x\n"	, buf_spec->fb_mpred_imp0.buf_start    );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "fb_mpred_imp1.buf_start 	:%x\n"	, buf_spec->fb_mpred_imp1.buf_start    );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "tile_header_param.buf_start :%x\n"	, buf_spec->tile_header_param.buf_start);
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "rpm.buf_start				:%x\n"  , buf_spec->rpm.buf_start 		   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "prob_buf.buf_start			:%x\n"  , buf_spec->prob_buf.buf_start	   );
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "prob_cnt_buf.buf_start		:%x\n"  , buf_spec->prob_cnt_buf.buf_start	   );
}
#endif

static void init_buff_spec(struct VP9Decoder_s *pbi,
	struct BuffInfo_s *buf_spec)
{
	void *mem_start_virt;

	buf_spec->ipp.buf_start =
		WORKBUF_ALIGN(buf_spec->start_adr);
	buf_spec->sao_abv.buf_start =
		WORKBUF_ALIGN(buf_spec->ipp.buf_start + buf_spec->ipp.buf_size);
	buf_spec->sao_vb.buf_start =
		WORKBUF_ALIGN(buf_spec->sao_abv.buf_start + buf_spec->sao_abv.buf_size);
	buf_spec->short_term_rps.buf_start =
		WORKBUF_ALIGN(buf_spec->sao_vb.buf_start + buf_spec->sao_vb.buf_size);
	buf_spec->vps.buf_start =
		WORKBUF_ALIGN(buf_spec->short_term_rps.buf_start + buf_spec->short_term_rps.buf_size);
	buf_spec->sps.buf_start =
		WORKBUF_ALIGN(buf_spec->vps.buf_start + buf_spec->vps.buf_size);
	buf_spec->pps.buf_start =
		WORKBUF_ALIGN(buf_spec->sps.buf_start + buf_spec->sps.buf_size);
	buf_spec->sao_up.buf_start =
		WORKBUF_ALIGN(buf_spec->pps.buf_start + buf_spec->pps.buf_size);
	buf_spec->swap_buf.buf_start =
		WORKBUF_ALIGN(buf_spec->sao_up.buf_start + buf_spec->sao_up.buf_size);
	buf_spec->swap_buf2.buf_start =
		WORKBUF_ALIGN(buf_spec->swap_buf.buf_start + buf_spec->swap_buf.buf_size);
	buf_spec->scalelut.buf_start =
		WORKBUF_ALIGN(buf_spec->swap_buf2.buf_start + buf_spec->swap_buf2.buf_size);
	buf_spec->dblk_para.buf_start =
		WORKBUF_ALIGN(buf_spec->scalelut.buf_start + buf_spec->scalelut.buf_size);
	buf_spec->dblk_data.buf_start =
		WORKBUF_ALIGN(buf_spec->dblk_para.buf_start + buf_spec->dblk_para.buf_size);
	buf_spec->seg_map.buf_start =
		WORKBUF_ALIGN(buf_spec->dblk_data.buf_start + buf_spec->dblk_data.buf_size);
	if (pbi == NULL || pbi->mmu_enable) {
		buf_spec->mmu_vbh.buf_start  =
			WORKBUF_ALIGN(buf_spec->seg_map.buf_start + buf_spec->seg_map.buf_size);
		buf_spec->cm_header.buf_start  =
			WORKBUF_ALIGN(buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size);
#ifdef VP9_10B_MMU_DW
		if (pbi == NULL || pbi->dw_mmu_enable) {
			buf_spec->mmu_vbh_dw.buf_start  =
				WORKBUF_ALIGN(buf_spec->cm_header.buf_start + buf_spec->cm_header.buf_size);
			buf_spec->cm_header_dw.buf_start  =
				WORKBUF_ALIGN(buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size);
			buf_spec->mpred_above.buf_start =
				WORKBUF_ALIGN(buf_spec->cm_header_dw.buf_start + buf_spec->cm_header_dw.buf_size);
		} else {
			buf_spec->mpred_above.buf_start =
				WORKBUF_ALIGN(buf_spec->cm_header.buf_start + buf_spec->cm_header.buf_size);
		}
#else
		buf_spec->mpred_above.buf_start =
			WORKBUF_ALIGN(buf_spec->cm_header.buf_start + buf_spec->cm_header.buf_size);
#endif
	} else {
		buf_spec->mpred_above.buf_start =
			WORKBUF_ALIGN(buf_spec->seg_map.buf_start + buf_spec->seg_map.buf_size);
	}
#ifdef MV_USE_FIXED_BUF
	buf_spec->mpred_mv.buf_start =
		WORKBUF_ALIGN(buf_spec->mpred_above.buf_start + buf_spec->mpred_above.buf_size);
	buf_spec->rpm.buf_start =
		WORKBUF_ALIGN(buf_spec->mpred_mv.buf_start + buf_spec->mpred_mv.buf_size);
#else
	buf_spec->rpm.buf_start =
		WORKBUF_ALIGN(buf_spec->mpred_above.buf_start + buf_spec->mpred_above.buf_size);
#endif
	buf_spec->lmem.buf_start =
		WORKBUF_ALIGN(buf_spec->rpm.buf_start + buf_spec->rpm.buf_size);
	buf_spec->prob_buf.buf_start =
		WORKBUF_ALIGN(buf_spec->lmem.buf_start + buf_spec->lmem.buf_size);
	buf_spec->prob_cnt_buf.buf_start =
		WORKBUF_ALIGN(buf_spec->prob_buf.buf_start + buf_spec->prob_buf.buf_size);
	buf_spec->end_adr =
		WORKBUF_ALIGN(buf_spec->prob_cnt_buf.buf_start + buf_spec->prob_cnt_buf.buf_size);

	if (!pbi)
		return;

	if (!vdec_secure(hw_to_vdec(pbi))) {
		mem_start_virt =
			codec_mm_phys_to_virt(buf_spec->dblk_para.buf_start);
		if (mem_start_virt) {
			memset(mem_start_virt, 0,
				buf_spec->dblk_para.buf_size);
			codec_mm_dma_flush(mem_start_virt,
				buf_spec->dblk_para.buf_size,
				DMA_TO_DEVICE);
		} else {
			mem_start_virt = codec_mm_vmap(
				buf_spec->dblk_para.buf_start,
				buf_spec->dblk_para.buf_size);
			if (mem_start_virt) {
				memset(mem_start_virt, 0,
					buf_spec->dblk_para.buf_size);
				codec_mm_dma_flush(mem_start_virt,
					buf_spec->dblk_para.buf_size,
					DMA_TO_DEVICE);
				codec_mm_unmap_phyaddr(mem_start_virt);
			} else {
				/*not virt for tvp playing,
				may need clear on ucode.*/
				vp9_err(pbi, 0, "mem_start_virt failed\n");
			}
		}
	}

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s workspace (%x %x) size = %x\n", __func__,
			buf_spec->start_adr, buf_spec->end_adr,
			buf_spec->end_adr - buf_spec->start_adr);

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "ipp.buf_start             :%x\n",
			buf_spec->ipp.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "sao_abv.buf_start          :%x\n",
			buf_spec->sao_abv.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "sao_vb.buf_start          :%x\n",
			buf_spec->sao_vb.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "short_term_rps.buf_start  :%x\n",
			buf_spec->short_term_rps.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "vps.buf_start             :%x\n",
			buf_spec->vps.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "sps.buf_start             :%x\n",
			buf_spec->sps.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "pps.buf_start             :%x\n",
			buf_spec->pps.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "sao_up.buf_start          :%x\n",
			buf_spec->sao_up.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "swap_buf.buf_start        :%x\n",
			buf_spec->swap_buf.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "swap_buf2.buf_start       :%x\n",
			buf_spec->swap_buf2.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "scalelut.buf_start        :%x\n",
			buf_spec->scalelut.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "dblk_para.buf_start       :%x\n",
			buf_spec->dblk_para.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "dblk_data.buf_start       :%x\n",
			buf_spec->dblk_data.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "seg_map.buf_start       :%x\n",
		buf_spec->seg_map.buf_start);
	if (pbi->mmu_enable) {
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "mmu_vbh.buf_start     :%x\n",
			buf_spec->mmu_vbh.buf_start);
#ifdef VP9_10B_MMU_DW
		if (pbi->dw_mmu_enable) {
			vp9_print(pbi, VP9_DEBUG_BUFMGR, "mmu_vbh_dw.buf_start     :%x",
				buf_spec->mmu_vbh_dw.buf_start);
#if 0
			pr_info("cm_header_dw.buf_start     :%x",
				buf_spec->mmu_vbh_dw.buf_start);
#endif
		}
#endif
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "mpred_above.buf_start     :%x\n",
			buf_spec->mpred_above.buf_start);
#ifdef MV_USE_FIXED_BUF
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "mpred_mv.buf_start        :%x\n",
			buf_spec->mpred_mv.buf_start);
#endif
	if ((debug & VP9_DEBUG_SEND_PARAM_WITH_REG) == 0) {
		vp9_print(pbi, VP9_DEBUG_BUFMGR, "rpm.buf_start             :%x\n",
			   buf_spec->rpm.buf_start);
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "prob_buf.buf_start        :%x\n",
			buf_spec->prob_buf.buf_start);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "prob_cnt_buf.buf_start    :%x\n",
			buf_spec->prob_cnt_buf.buf_start);
}

/* cache_util.c */
#define   THODIYIL_MCRCC_CANVAS_ALGX    4

static u32 mcrcc_cache_alg_flag = THODIYIL_MCRCC_CANVAS_ALGX;

static void mcrcc_perfcount_reset(struct VP9Decoder_s *pbi)
{
	vp9_print(pbi, VP9_DEBUG_CACHE, "[cache_util.c] Entered mcrcc_perfcount_reset...\n");
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)0x1);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)0x0);
	return;
}

static unsigned raw_mcr_cnt_total_prev;
static unsigned hit_mcr_0_cnt_total_prev;
static unsigned hit_mcr_1_cnt_total_prev;
static unsigned byp_mcr_cnt_nchcanv_total_prev;
static unsigned byp_mcr_cnt_nchoutwin_total_prev;

static void mcrcc_get_hitrate(struct VP9Decoder_s *pbi, unsigned reset_pre)
{
#ifndef NEW_FRONT_BACK_CODE
	unsigned delta_hit_mcr_0_cnt;
	unsigned delta_hit_mcr_1_cnt;
	unsigned delta_raw_mcr_cnt;
	unsigned delta_mcr_cnt_nchcanv;
	unsigned delta_mcr_cnt_nchoutwin;

	unsigned tmp;
#endif
	unsigned raw_mcr_cnt;
	unsigned hit_mcr_cnt;
	unsigned byp_mcr_cnt_nchoutwin;
	unsigned byp_mcr_cnt_nchcanv;
	int hitrate;
	if (reset_pre) {
		raw_mcr_cnt_total_prev = 0;
		hit_mcr_0_cnt_total_prev = 0;
		hit_mcr_1_cnt_total_prev = 0;
		byp_mcr_cnt_nchcanv_total_prev = 0;
		byp_mcr_cnt_nchoutwin_total_prev = 0;
	}
	vp9_print(pbi, VP9_DEBUG_CACHE, "[cache_util.c] Entered mcrcc_get_hitrate...\n");
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x0<<1));
	raw_mcr_cnt = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x1<<1));
	hit_mcr_cnt = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x2<<1));
	byp_mcr_cnt_nchoutwin = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x3<<1));
	byp_mcr_cnt_nchcanv = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);

	vp9_print(pbi, VP9_DEBUG_CACHE, "raw_mcr_cnt_total: %d\n",
		raw_mcr_cnt);
	vp9_print(pbi, VP9_DEBUG_CACHE, "hit_mcr_cnt_total: %d\n",
		hit_mcr_cnt);
	vp9_print(pbi, VP9_DEBUG_CACHE, "byp_mcr_cnt_nchoutwin_total: %d\n",
		byp_mcr_cnt_nchoutwin);
	vp9_print(pbi, VP9_DEBUG_CACHE, "byp_mcr_cnt_nchcanv_total: %d\n",
		byp_mcr_cnt_nchcanv);
#ifndef NEW_FRONT_BACK_CODE
	delta_raw_mcr_cnt = raw_mcr_cnt -
		raw_mcr_cnt_total_prev;
	delta_mcr_cnt_nchcanv = byp_mcr_cnt_nchcanv -
		byp_mcr_cnt_nchcanv_total_prev;
	delta_mcr_cnt_nchoutwin = byp_mcr_cnt_nchoutwin -
		byp_mcr_cnt_nchoutwin_total_prev;
	raw_mcr_cnt_total_prev = raw_mcr_cnt;
	byp_mcr_cnt_nchcanv_total_prev = byp_mcr_cnt_nchcanv;
	byp_mcr_cnt_nchoutwin_total_prev = byp_mcr_cnt_nchoutwin;

	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x4<<1));
	tmp = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	vp9_print(pbi, VP9_DEBUG_CACHE, "miss_mcr_0_cnt_total: %d\n", tmp);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x5<<1));
	tmp = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	vp9_print(pbi, VP9_DEBUG_CACHE, "miss_mcr_1_cnt_total: %d\n", tmp);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x6<<1));
	tmp = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	vp9_print(pbi, VP9_DEBUG_CACHE, "hit_mcr_0_cnt_total: %d\n", tmp);
	delta_hit_mcr_0_cnt = tmp - hit_mcr_0_cnt_total_prev;
	hit_mcr_0_cnt_total_prev = tmp;
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x7<<1));
	tmp = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	vp9_print(pbi, VP9_DEBUG_CACHE, "hit_mcr_1_cnt_total: %d\n", tmp);
	delta_hit_mcr_1_cnt = tmp - hit_mcr_1_cnt_total_prev;
	hit_mcr_1_cnt_total_prev = tmp;

	if (delta_raw_mcr_cnt != 0) {
		hitrate = 100 * delta_hit_mcr_0_cnt
			/ delta_raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "CANV0_HIT_RATE : %d\n", hitrate);
		hitrate = 100 * delta_hit_mcr_1_cnt
			/ delta_raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "CANV1_HIT_RATE : %d\n", hitrate);
		hitrate = 100 * delta_mcr_cnt_nchcanv
			/ delta_raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "NONCACH_CANV_BYP_RATE : %d\n", hitrate);
		hitrate = 100 * delta_mcr_cnt_nchoutwin
			/ delta_raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "CACHE_OUTWIN_BYP_RATE : %d\n", hitrate);
	}
#endif

	if (raw_mcr_cnt != 0) {
		hitrate = 100 * hit_mcr_cnt / raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "MCRCC_HIT_RATE : %d\n", hitrate);
		hitrate = 100 * (byp_mcr_cnt_nchoutwin + byp_mcr_cnt_nchcanv)
			/ raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "MCRCC_BYP_RATE : %d\n", hitrate);
	} else {
		vp9_print(pbi, VP9_DEBUG_CACHE, "MCRCC_HIT_RATE : na\n");
		vp9_print(pbi, VP9_DEBUG_CACHE, "MCRCC_BYP_RATE : na\n");
	}
	return;
}

static void decomp_perfcount_reset(struct VP9Decoder_s *pbi)
{
	vp9_print(pbi, VP9_DEBUG_CACHE, "[cache_util.c] Entered decomp_perfcount_reset...\n");
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)0x1);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)0x0);
	return;
}

static void decomp_get_hitrate(struct VP9Decoder_s *pbi)
{
	unsigned   raw_mcr_cnt;
	unsigned   hit_mcr_cnt;
	int      hitrate;
	vp9_print(pbi, VP9_DEBUG_CACHE, "[cache_util.c] Entered decomp_get_hitrate...\n");
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x0<<1));
	raw_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x1<<1));
	hit_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);

	vp9_print(pbi, VP9_DEBUG_CACHE, "hcache_raw_cnt_total: %d\n", raw_mcr_cnt);
	vp9_print(pbi, VP9_DEBUG_CACHE, "hcache_hit_cnt_total: %d\n", hit_mcr_cnt);

	if (raw_mcr_cnt != 0) {
		hitrate = hit_mcr_cnt * 100 / raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "DECOMP_HCACHE_HIT_RATE : %d\n", hitrate);
	} else {
		vp9_print(pbi, VP9_DEBUG_CACHE, "DECOMP_HCACHE_HIT_RATE : na\n");
	}
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x2<<1));
	raw_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x3<<1));
	hit_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);

	vp9_print(pbi, VP9_DEBUG_CACHE, "dcache_raw_cnt_total: %d\n", raw_mcr_cnt);
	vp9_print(pbi, VP9_DEBUG_CACHE, "dcache_hit_cnt_total: %d\n", hit_mcr_cnt);

	if (raw_mcr_cnt != 0) {
		hitrate = hit_mcr_cnt * 100 / raw_mcr_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "DECOMP_DCACHE_HIT_RATE : %d\n", hitrate);
	} else {
		vp9_print(pbi, VP9_DEBUG_CACHE, "DECOMP_DCACHE_HIT_RATE : na\n");
	}
	return;
}

static void decomp_get_comprate(struct VP9Decoder_s *pbi)
{
	unsigned   raw_ucomp_cnt;
	unsigned   fast_comp_cnt;
	unsigned   slow_comp_cnt;
	int      comprate;

	vp9_print(pbi, VP9_DEBUG_CACHE, "[cache_util.c] Entered decomp_get_comprate...\n");
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x4<<1));
	fast_comp_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x5<<1));
	slow_comp_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x6<<1));
	raw_ucomp_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);

	vp9_print(pbi, VP9_DEBUG_CACHE, "decomp_fast_comp_total: %d\n", fast_comp_cnt);
	vp9_print(pbi, VP9_DEBUG_CACHE, "decomp_slow_comp_total: %d\n", slow_comp_cnt);
	vp9_print(pbi, VP9_DEBUG_CACHE, "decomp_raw_uncomp_total: %d\n", raw_ucomp_cnt);

	if (raw_ucomp_cnt != 0) {
		comprate = (fast_comp_cnt + slow_comp_cnt)
		* 100 / raw_ucomp_cnt;
		vp9_print(pbi, VP9_DEBUG_CACHE, "DECOMP_COMP_RATIO : %d\n", comprate);
	} else {
		vp9_print(pbi, VP9_DEBUG_CACHE, "DECOMP_COMP_RATIO : na\n");
	}
	return;
}
/* cache_util.c end */

/*====================================================
 *========================================================================
 *vp9_prob define
 *========================================================================
 */
#define VP9_PARTITION_START      0
#define VP9_PARTITION_SIZE_STEP  (3 * 4)
#define VP9_PARTITION_ONE_SIZE   (4 * VP9_PARTITION_SIZE_STEP)
#define VP9_PARTITION_KEY_START  0
#define VP9_PARTITION_P_START    VP9_PARTITION_ONE_SIZE
#define VP9_PARTITION_SIZE       (2 * VP9_PARTITION_ONE_SIZE)
#define VP9_SKIP_START           (VP9_PARTITION_START + VP9_PARTITION_SIZE)
#define VP9_SKIP_SIZE            4 /* only use 3*/
#define VP9_TX_MODE_START        (VP9_SKIP_START+VP9_SKIP_SIZE)
#define VP9_TX_MODE_8_0_OFFSET   0
#define VP9_TX_MODE_8_1_OFFSET   1
#define VP9_TX_MODE_16_0_OFFSET  2
#define VP9_TX_MODE_16_1_OFFSET  4
#define VP9_TX_MODE_32_0_OFFSET  6
#define VP9_TX_MODE_32_1_OFFSET  9
#define VP9_TX_MODE_SIZE         12
#define VP9_COEF_START           (VP9_TX_MODE_START+VP9_TX_MODE_SIZE)
#define VP9_COEF_BAND_0_OFFSET   0
#define VP9_COEF_BAND_1_OFFSET   (VP9_COEF_BAND_0_OFFSET + 3 * 3 + 1)
#define VP9_COEF_BAND_2_OFFSET   (VP9_COEF_BAND_1_OFFSET + 6 * 3)
#define VP9_COEF_BAND_3_OFFSET   (VP9_COEF_BAND_2_OFFSET + 6 * 3)
#define VP9_COEF_BAND_4_OFFSET   (VP9_COEF_BAND_3_OFFSET + 6 * 3)
#define VP9_COEF_BAND_5_OFFSET   (VP9_COEF_BAND_4_OFFSET + 6 * 3)
#define VP9_COEF_SIZE_ONE_SET    100 /* ((3 +5*6)*3 + 1 padding)*/
#define VP9_COEF_4X4_START       (VP9_COEF_START + 0 * VP9_COEF_SIZE_ONE_SET)
#define VP9_COEF_8X8_START       (VP9_COEF_START + 4 * VP9_COEF_SIZE_ONE_SET)
#define VP9_COEF_16X16_START     (VP9_COEF_START + 8 * VP9_COEF_SIZE_ONE_SET)
#define VP9_COEF_32X32_START     (VP9_COEF_START + 12 * VP9_COEF_SIZE_ONE_SET)
#define VP9_COEF_SIZE_PLANE      (2 * VP9_COEF_SIZE_ONE_SET)
#define VP9_COEF_SIZE            (4 * 2 * 2 * VP9_COEF_SIZE_ONE_SET)
#define VP9_INTER_MODE_START     (VP9_COEF_START+VP9_COEF_SIZE)
#define VP9_INTER_MODE_SIZE      24 /* only use 21 ( #*7)*/
#define VP9_INTERP_START         (VP9_INTER_MODE_START+VP9_INTER_MODE_SIZE)
#define VP9_INTERP_SIZE          8
#define VP9_INTRA_INTER_START    (VP9_INTERP_START+VP9_INTERP_SIZE)
#define VP9_INTRA_INTER_SIZE     4
#define VP9_INTERP_INTRA_INTER_START  VP9_INTERP_START
#define VP9_INTERP_INTRA_INTER_SIZE   (VP9_INTERP_SIZE + VP9_INTRA_INTER_SIZE)
#define VP9_COMP_INTER_START     \
		(VP9_INTERP_INTRA_INTER_START+VP9_INTERP_INTRA_INTER_SIZE)
#define VP9_COMP_INTER_SIZE      5
#define VP9_COMP_REF_START       (VP9_COMP_INTER_START+VP9_COMP_INTER_SIZE)
#define VP9_COMP_REF_SIZE        5
#define VP9_SINGLE_REF_START     (VP9_COMP_REF_START+VP9_COMP_REF_SIZE)
#define VP9_SINGLE_REF_SIZE      10
#define VP9_REF_MODE_START       VP9_COMP_INTER_START
#define VP9_REF_MODE_SIZE        \
		(VP9_COMP_INTER_SIZE+VP9_COMP_REF_SIZE+VP9_SINGLE_REF_SIZE)
#define VP9_IF_Y_MODE_START      (VP9_REF_MODE_START+VP9_REF_MODE_SIZE)
#define VP9_IF_Y_MODE_SIZE       36
#define VP9_IF_UV_MODE_START     (VP9_IF_Y_MODE_START+VP9_IF_Y_MODE_SIZE)
#define VP9_IF_UV_MODE_SIZE      92 /* only use 90*/
#define VP9_MV_JOINTS_START      (VP9_IF_UV_MODE_START+VP9_IF_UV_MODE_SIZE)
#define VP9_MV_JOINTS_SIZE       3
#define VP9_MV_SIGN_0_START      (VP9_MV_JOINTS_START+VP9_MV_JOINTS_SIZE)
#define VP9_MV_SIGN_0_SIZE       1
#define VP9_MV_CLASSES_0_START   (VP9_MV_SIGN_0_START+VP9_MV_SIGN_0_SIZE)
#define VP9_MV_CLASSES_0_SIZE    10
#define VP9_MV_CLASS0_0_START    (VP9_MV_CLASSES_0_START+VP9_MV_CLASSES_0_SIZE)
#define VP9_MV_CLASS0_0_SIZE     1
#define VP9_MV_BITS_0_START      (VP9_MV_CLASS0_0_START+VP9_MV_CLASS0_0_SIZE)
#define VP9_MV_BITS_0_SIZE       10
#define VP9_MV_SIGN_1_START      (VP9_MV_BITS_0_START+VP9_MV_BITS_0_SIZE)
#define VP9_MV_SIGN_1_SIZE       1
#define VP9_MV_CLASSES_1_START   \
			(VP9_MV_SIGN_1_START+VP9_MV_SIGN_1_SIZE)
#define VP9_MV_CLASSES_1_SIZE    10
#define VP9_MV_CLASS0_1_START    \
			(VP9_MV_CLASSES_1_START+VP9_MV_CLASSES_1_SIZE)
#define VP9_MV_CLASS0_1_SIZE     1
#define VP9_MV_BITS_1_START      \
			(VP9_MV_CLASS0_1_START+VP9_MV_CLASS0_1_SIZE)
#define VP9_MV_BITS_1_SIZE       10
#define VP9_MV_CLASS0_FP_0_START \
			(VP9_MV_BITS_1_START+VP9_MV_BITS_1_SIZE)
#define VP9_MV_CLASS0_FP_0_SIZE  9
#define VP9_MV_CLASS0_FP_1_START \
			(VP9_MV_CLASS0_FP_0_START+VP9_MV_CLASS0_FP_0_SIZE)
#define VP9_MV_CLASS0_FP_1_SIZE  9
#define VP9_MV_CLASS0_HP_0_START \
			(VP9_MV_CLASS0_FP_1_START+VP9_MV_CLASS0_FP_1_SIZE)
#define VP9_MV_CLASS0_HP_0_SIZE  2
#define VP9_MV_CLASS0_HP_1_START \
			(VP9_MV_CLASS0_HP_0_START+VP9_MV_CLASS0_HP_0_SIZE)
#define VP9_MV_CLASS0_HP_1_SIZE  2
#define VP9_MV_START             VP9_MV_JOINTS_START
#define VP9_MV_SIZE              72 /*only use 69*/

#define VP9_TOTAL_SIZE           (VP9_MV_START + VP9_MV_SIZE)

/*========================================================================
 *	vp9_count_mem define
 *========================================================================
 */
#define VP9_COEF_COUNT_START           0
#define VP9_COEF_COUNT_BAND_0_OFFSET   0
#define VP9_COEF_COUNT_BAND_1_OFFSET   \
			(VP9_COEF_COUNT_BAND_0_OFFSET + 3*5)
#define VP9_COEF_COUNT_BAND_2_OFFSET   \
			(VP9_COEF_COUNT_BAND_1_OFFSET + 6*5)
#define VP9_COEF_COUNT_BAND_3_OFFSET   \
			(VP9_COEF_COUNT_BAND_2_OFFSET + 6*5)
#define VP9_COEF_COUNT_BAND_4_OFFSET   \
			(VP9_COEF_COUNT_BAND_3_OFFSET + 6*5)
#define VP9_COEF_COUNT_BAND_5_OFFSET   \
			(VP9_COEF_COUNT_BAND_4_OFFSET + 6*5)
#define VP9_COEF_COUNT_SIZE_ONE_SET    165 /* ((3 +5*6)*5 */
#define VP9_COEF_COUNT_4X4_START       \
	(VP9_COEF_COUNT_START + 0*VP9_COEF_COUNT_SIZE_ONE_SET)
#define VP9_COEF_COUNT_8X8_START       \
	(VP9_COEF_COUNT_START + 4*VP9_COEF_COUNT_SIZE_ONE_SET)
#define VP9_COEF_COUNT_16X16_START     \
	(VP9_COEF_COUNT_START + 8*VP9_COEF_COUNT_SIZE_ONE_SET)
#define VP9_COEF_COUNT_32X32_START     \
	(VP9_COEF_COUNT_START + 12*VP9_COEF_COUNT_SIZE_ONE_SET)
#define VP9_COEF_COUNT_SIZE_PLANE      (2 * VP9_COEF_COUNT_SIZE_ONE_SET)
#define VP9_COEF_COUNT_SIZE            (4 * 2 * 2 * VP9_COEF_COUNT_SIZE_ONE_SET)

#define VP9_INTRA_INTER_COUNT_START    \
	(VP9_COEF_COUNT_START+VP9_COEF_COUNT_SIZE)
#define VP9_INTRA_INTER_COUNT_SIZE     (4*2)
#define VP9_COMP_INTER_COUNT_START     \
	(VP9_INTRA_INTER_COUNT_START+VP9_INTRA_INTER_COUNT_SIZE)
#define VP9_COMP_INTER_COUNT_SIZE      (5*2)
#define VP9_COMP_REF_COUNT_START       \
	(VP9_COMP_INTER_COUNT_START+VP9_COMP_INTER_COUNT_SIZE)
#define VP9_COMP_REF_COUNT_SIZE        (5*2)
#define VP9_SINGLE_REF_COUNT_START     \
	(VP9_COMP_REF_COUNT_START+VP9_COMP_REF_COUNT_SIZE)
#define VP9_SINGLE_REF_COUNT_SIZE      (10*2)
#define VP9_TX_MODE_COUNT_START        \
	(VP9_SINGLE_REF_COUNT_START+VP9_SINGLE_REF_COUNT_SIZE)
#define VP9_TX_MODE_COUNT_SIZE         (12*2)
#define VP9_SKIP_COUNT_START           \
	(VP9_TX_MODE_COUNT_START+VP9_TX_MODE_COUNT_SIZE)
#define VP9_SKIP_COUNT_SIZE            (3*2)
#define VP9_MV_SIGN_0_COUNT_START      \
	(VP9_SKIP_COUNT_START+VP9_SKIP_COUNT_SIZE)
#define VP9_MV_SIGN_0_COUNT_SIZE       (1*2)
#define VP9_MV_SIGN_1_COUNT_START      \
	(VP9_MV_SIGN_0_COUNT_START+VP9_MV_SIGN_0_COUNT_SIZE)
#define VP9_MV_SIGN_1_COUNT_SIZE       (1*2)
#define VP9_MV_BITS_0_COUNT_START      \
	(VP9_MV_SIGN_1_COUNT_START+VP9_MV_SIGN_1_COUNT_SIZE)
#define VP9_MV_BITS_0_COUNT_SIZE       (10*2)
#define VP9_MV_BITS_1_COUNT_START      \
	(VP9_MV_BITS_0_COUNT_START+VP9_MV_BITS_0_COUNT_SIZE)
#define VP9_MV_BITS_1_COUNT_SIZE       (10*2)
#define VP9_MV_CLASS0_HP_0_COUNT_START \
	(VP9_MV_BITS_1_COUNT_START+VP9_MV_BITS_1_COUNT_SIZE)
#define VP9_MV_CLASS0_HP_0_COUNT_SIZE  (2*2)
#define VP9_MV_CLASS0_HP_1_COUNT_START \
	(VP9_MV_CLASS0_HP_0_COUNT_START+VP9_MV_CLASS0_HP_0_COUNT_SIZE)
#define VP9_MV_CLASS0_HP_1_COUNT_SIZE  (2*2)
/* Start merge_tree*/
#define VP9_INTER_MODE_COUNT_START     \
	(VP9_MV_CLASS0_HP_1_COUNT_START+VP9_MV_CLASS0_HP_1_COUNT_SIZE)
#define VP9_INTER_MODE_COUNT_SIZE      (7*4)
#define VP9_IF_Y_MODE_COUNT_START      \
	(VP9_INTER_MODE_COUNT_START+VP9_INTER_MODE_COUNT_SIZE)
#define VP9_IF_Y_MODE_COUNT_SIZE       (10*4)
#define VP9_IF_UV_MODE_COUNT_START     \
	(VP9_IF_Y_MODE_COUNT_START+VP9_IF_Y_MODE_COUNT_SIZE)
#define VP9_IF_UV_MODE_COUNT_SIZE      (10*10)
#define VP9_PARTITION_P_COUNT_START    \
	(VP9_IF_UV_MODE_COUNT_START+VP9_IF_UV_MODE_COUNT_SIZE)
#define VP9_PARTITION_P_COUNT_SIZE     (4*4*4)
#define VP9_INTERP_COUNT_START         \
	(VP9_PARTITION_P_COUNT_START+VP9_PARTITION_P_COUNT_SIZE)
#define VP9_INTERP_COUNT_SIZE          (4*3)
#define VP9_MV_JOINTS_COUNT_START      \
	(VP9_INTERP_COUNT_START+VP9_INTERP_COUNT_SIZE)
#define VP9_MV_JOINTS_COUNT_SIZE       (1 * 4)
#define VP9_MV_CLASSES_0_COUNT_START   \
	(VP9_MV_JOINTS_COUNT_START+VP9_MV_JOINTS_COUNT_SIZE)
#define VP9_MV_CLASSES_0_COUNT_SIZE    (1*11)
#define VP9_MV_CLASS0_0_COUNT_START    \
	(VP9_MV_CLASSES_0_COUNT_START+VP9_MV_CLASSES_0_COUNT_SIZE)
#define VP9_MV_CLASS0_0_COUNT_SIZE     (1*2)
#define VP9_MV_CLASSES_1_COUNT_START   \
	(VP9_MV_CLASS0_0_COUNT_START+VP9_MV_CLASS0_0_COUNT_SIZE)
#define VP9_MV_CLASSES_1_COUNT_SIZE    (1*11)
#define VP9_MV_CLASS0_1_COUNT_START    \
	(VP9_MV_CLASSES_1_COUNT_START+VP9_MV_CLASSES_1_COUNT_SIZE)
#define VP9_MV_CLASS0_1_COUNT_SIZE     (1*2)
#define VP9_MV_CLASS0_FP_0_COUNT_START \
	(VP9_MV_CLASS0_1_COUNT_START+VP9_MV_CLASS0_1_COUNT_SIZE)
#define VP9_MV_CLASS0_FP_0_COUNT_SIZE  (3*4)
#define VP9_MV_CLASS0_FP_1_COUNT_START \
	(VP9_MV_CLASS0_FP_0_COUNT_START+VP9_MV_CLASS0_FP_0_COUNT_SIZE)
#define VP9_MV_CLASS0_FP_1_COUNT_SIZE  (3*4)

#define DC_PRED    0       /* Average of above and left pixels*/
#define V_PRED     1       /* Vertical*/
#define H_PRED     2       /* Horizontal*/
#define D45_PRED   3       /*Directional 45 deg = round(arctan(1/1) * 180/pi)*/
#define D135_PRED  4       /* Directional 135 deg = 180 - 45*/
#define D117_PRED  5       /* Directional 117 deg = 180 - 63*/
#define D153_PRED  6       /* Directional 153 deg = 180 - 27*/
#define D207_PRED  7       /* Directional 207 deg = 180 + 27*/
#define D63_PRED   8       /*Directional 63 deg = round(arctan(2/1) * 180/pi)*/
#define TM_PRED    9       /*True-motion*/

int clip_prob(int p)
{
	return (p > 255) ? 255 : (p < 1) ? 1 : p;
}

#define ROUND_POWER_OF_TWO(value, n) \
	(((value) + (1 << ((n) - 1))) >> (n))

#define MODE_MV_COUNT_SAT 20
static const int count_to_update_factor[MODE_MV_COUNT_SAT + 1] = {
	0, 6, 12, 19, 25, 32, 38, 44, 51, 57, 64,
	70, 76, 83, 89, 96, 102, 108, 115, 121, 128
};

void   vp9_tree_merge_probs(unsigned int *prev_prob, unsigned int *cur_prob,
	int coef_node_start, int tree_left, int tree_right, int tree_i,
	int node) {

	int prob_32, prob_res, prob_shift;
	int pre_prob, new_prob;
	int den, m_count, get_prob, factor;

	prob_32 = prev_prob[coef_node_start / 4 * 2];
	prob_res = coef_node_start & 3;
	prob_shift = prob_res * 8;
	pre_prob = (prob_32 >> prob_shift) & 0xff;

	den = tree_left + tree_right;

	if (den == 0)
		new_prob = pre_prob;
	else {
		m_count = (den < MODE_MV_COUNT_SAT) ?
			den : MODE_MV_COUNT_SAT;
		get_prob = clip_prob(
				div_r32(((int64_t)tree_left * 256 + (den >> 1)),
				den));
		/*weighted_prob*/
		factor = count_to_update_factor[m_count];
		new_prob = ROUND_POWER_OF_TWO(pre_prob * (256 - factor)
				+ get_prob * factor, 8);
	}
	cur_prob[coef_node_start / 4 * 2] = (cur_prob[coef_node_start / 4 * 2]
			& (~(0xff << prob_shift))) | (new_prob << prob_shift);

	/*pr_info(" - [%d][%d] 0x%02X --> 0x%02X (0x%X 0x%X) (%X)\n",
	 *tree_i, node, pre_prob, new_prob, tree_left, tree_right,
	 *cur_prob[coef_node_start/4*2]);
	 */
}

/*void adapt_coef_probs(void)*/
void adapt_coef_probs(struct VP9Decoder_s *pbi,
	int pic_count, int prev_kf, int cur_kf, int pre_fc,
	unsigned int *prev_prob, unsigned int *cur_prob, unsigned int *count)
{
	/* 80 * 64bits = 0xF00 ( use 0x1000 4K bytes)
	 *unsigned int prev_prob[496*2];
	 *unsigned int cur_prob[496*2];
	 *0x300 * 128bits = 0x3000 (32K Bytes)
	 *unsigned int count[0x300*4];
	 */

	int tx_size, coef_tx_size_start, coef_count_tx_size_start;
	int plane, coef_plane_start, coef_count_plane_start;
	int type, coef_type_start, coef_count_type_start;
	int band, coef_band_start, coef_count_band_start;
	int cxt_num;
	int cxt, coef_cxt_start, coef_count_cxt_start;
	int node, coef_node_start, coef_count_node_start;

	int tree_i, tree_left, tree_right;
	int mvd_i;

	int count_sat = 24;
	/*int update_factor = 112;*/ /*If COEF_MAX_UPDATE_FACTOR_AFTER_KEY,
	 *use 128
	 */
	/* If COEF_MAX_UPDATE_FACTOR_AFTER_KEY, use 128*/
	/*int update_factor = (pic_count == 1) ? 128 : 112;*/
	int update_factor =   cur_kf ? 112 :
			prev_kf ? 128 : 112;

	int prob_32;
	int prob_res;
	int prob_shift;
	int pre_prob;

	int num, den;
	int get_prob;
	int m_count;
	int factor;

	int new_prob;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "\n ##adapt_coef_probs (pre_fc : %d ,prev_kf : %d,cur_kf : %d)##\n\n",
	pre_fc, prev_kf, cur_kf);

	/*adapt_coef_probs*/
	for (tx_size = 0; tx_size < 4; tx_size++) {
		coef_tx_size_start = VP9_COEF_START
			+ tx_size * 4 * VP9_COEF_SIZE_ONE_SET;
		coef_count_tx_size_start = VP9_COEF_COUNT_START
			+ tx_size * 4 * VP9_COEF_COUNT_SIZE_ONE_SET;
		coef_plane_start = coef_tx_size_start;
		coef_count_plane_start = coef_count_tx_size_start;
		for (plane = 0; plane < 2; plane++) {
			coef_type_start = coef_plane_start;
			coef_count_type_start = coef_count_plane_start;
			for (type = 0; type < 2; type++) {
				coef_band_start = coef_type_start;
				coef_count_band_start = coef_count_type_start;
				for (band = 0; band < 6; band++) {
					if (band == 0)
						cxt_num = 3;
					else
						cxt_num = 6;
					coef_cxt_start = coef_band_start;
					coef_count_cxt_start =
						coef_count_band_start;
					for (cxt = 0; cxt < cxt_num; cxt++) {
						const int n0 =
						count[coef_count_cxt_start];
						const int n1 =
						count[coef_count_cxt_start + 1];
						const int n2 =
						count[coef_count_cxt_start + 2];
						const int neob =
						count[coef_count_cxt_start + 3];
						const int nneob =
						count[coef_count_cxt_start + 4];
						const unsigned int
						branch_ct[3][2] = {
						{ neob, nneob },
						{ n0, n1 + n2 },
						{ n1, n2 }
						};
						coef_node_start =
							coef_cxt_start;
						for
						(node = 0; node < 3; node++) {
							prob_32 =
							prev_prob[
							coef_node_start
							/ 4 * 2];
							prob_res =
							coef_node_start & 3;
							prob_shift =
							prob_res * 8;
							pre_prob =
							(prob_32 >> prob_shift)
							& 0xff;

							/*get_binary_prob*/
							num =
							branch_ct[node][0];
							den =
							branch_ct[node][0] +
							 branch_ct[node][1];
							m_count = (den <
							count_sat)
							? den : count_sat;

							get_prob =
							(den == 0) ? 128u :
							clip_prob(
							div_r32(((int64_t)
							num * 256
							+ (den >> 1)),
							den));

							factor =
							update_factor * m_count
							/ count_sat;
							new_prob =
							ROUND_POWER_OF_TWO
							(pre_prob *
							(256 - factor) +
							get_prob * factor, 8);

							cur_prob[coef_node_start
							/ 4 * 2] =
							(cur_prob
							[coef_node_start
							/ 4 * 2] & (~(0xff <<
							prob_shift))) |
							(new_prob <<
							prob_shift);

							coef_node_start += 1;
						}

						coef_cxt_start =
							coef_cxt_start + 3;
						coef_count_cxt_start =
							coef_count_cxt_start
							+ 5;
					}
					if (band == 0) {
						coef_band_start += 10;
						coef_count_band_start += 15;
					} else {
						coef_band_start += 18;
						coef_count_band_start += 30;
					}
				}
				coef_type_start += VP9_COEF_SIZE_ONE_SET;
				coef_count_type_start +=
					VP9_COEF_COUNT_SIZE_ONE_SET;
			}
			coef_plane_start += 2 * VP9_COEF_SIZE_ONE_SET;
			coef_count_plane_start +=
					2 * VP9_COEF_COUNT_SIZE_ONE_SET;
		}
	}

	if (cur_kf == 0) {
		/*mode_mv_merge_probs - merge_intra_inter_prob*/
		for (coef_count_node_start = VP9_INTRA_INTER_COUNT_START;
		coef_count_node_start < (VP9_MV_CLASS0_HP_1_COUNT_START +
		VP9_MV_CLASS0_HP_1_COUNT_SIZE);	coef_count_node_start += 2) {

			if (coef_count_node_start ==
				VP9_INTRA_INTER_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_intra_inter_prob\n");
				coef_node_start = VP9_INTRA_INTER_START;
			} else if (coef_count_node_start ==
				VP9_COMP_INTER_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_comp_inter_prob\n");
				coef_node_start = VP9_COMP_INTER_START;
			}
			/*
			 *else if (coef_count_node_start ==
			 *	VP9_COMP_REF_COUNT_START) {
			 *	pr_info(" # merge_comp_inter_prob\n");
			 *	coef_node_start = VP9_COMP_REF_START;
			 *}
			 *else if (coef_count_node_start ==
			 *	VP9_SINGLE_REF_COUNT_START) {
			 *	pr_info(" # merge_comp_inter_prob\n");
			 *	coef_node_start = VP9_SINGLE_REF_START;
			 *}
			 */
			else if (coef_count_node_start ==
				VP9_TX_MODE_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_tx_mode_probs\n");
				coef_node_start = VP9_TX_MODE_START;
			} else if (coef_count_node_start ==
				VP9_SKIP_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_skip_probs\n");
				coef_node_start = VP9_SKIP_START;
			} else if (coef_count_node_start ==
				VP9_MV_SIGN_0_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_sign_0\n");
				coef_node_start = VP9_MV_SIGN_0_START;
			} else if (coef_count_node_start ==
				VP9_MV_SIGN_1_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_sign_1\n");
				coef_node_start = VP9_MV_SIGN_1_START;
			} else if (coef_count_node_start ==
				VP9_MV_BITS_0_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_bits_0\n");
				coef_node_start = VP9_MV_BITS_0_START;
			} else if (coef_count_node_start ==
				VP9_MV_BITS_1_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_bits_1\n");
				coef_node_start = VP9_MV_BITS_1_START;
			} else if (coef_count_node_start ==
					VP9_MV_CLASS0_HP_0_COUNT_START) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_class0_hp\n");
				coef_node_start = VP9_MV_CLASS0_HP_0_START;
			}

		den = count[coef_count_node_start] +
			count[coef_count_node_start + 1];

		prob_32 = prev_prob[coef_node_start / 4 * 2];
		prob_res = coef_node_start & 3;
		prob_shift = prob_res * 8;
		pre_prob = (prob_32 >> prob_shift) & 0xff;

		if (den == 0)
			new_prob = pre_prob;
		else {
			m_count = (den < MODE_MV_COUNT_SAT) ?
				den : MODE_MV_COUNT_SAT;
			get_prob =
				clip_prob(
				div_r32(((int64_t)count[coef_count_node_start]
				* 256 + (den >> 1)),
				den));
			/*weighted_prob*/
			factor = count_to_update_factor[m_count];
			new_prob =
				ROUND_POWER_OF_TWO(pre_prob * (256 - factor)
				+ get_prob * factor, 8);
		}
		cur_prob[coef_node_start / 4 * 2] =
			(cur_prob[coef_node_start / 4 * 2] &
			(~(0xff << prob_shift)))
			| (new_prob << prob_shift);

		coef_node_start = coef_node_start + 1;
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_inter_mode_tree\n");
	coef_node_start = VP9_INTER_MODE_START;
	coef_count_node_start = VP9_INTER_MODE_COUNT_START;
	for (tree_i = 0; tree_i < 7; tree_i++) {
		for (node = 0; node < 3; node++) {
			switch (node) {
			case 2:
				tree_left =
				count[coef_count_node_start + 1];
				tree_right =
				count[coef_count_node_start + 3];
				break;
			case 1:
				tree_left =
				count[coef_count_node_start + 0];
				tree_right =
				count[coef_count_node_start + 1]
				+ count[coef_count_node_start + 3];
				break;
			default:
				tree_left =
				count[coef_count_node_start + 2];
				tree_right =
				count[coef_count_node_start + 0]
				+ count[coef_count_node_start + 1]
				+ count[coef_count_node_start + 3];
				break;

			}

			vp9_tree_merge_probs(prev_prob, cur_prob,
				coef_node_start, tree_left, tree_right,
				tree_i, node);

			coef_node_start = coef_node_start + 1;
		}
		coef_count_node_start = coef_count_node_start + 4;
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_intra_mode_tree\n");
	coef_node_start = VP9_IF_Y_MODE_START;
	coef_count_node_start = VP9_IF_Y_MODE_COUNT_START;
	for (tree_i = 0; tree_i < 14; tree_i++) {
		for (node = 0; node < 9; node++) {
			switch (node) {
			case 8:
				tree_left =
				count[coef_count_node_start+D153_PRED];
				tree_right =
				count[coef_count_node_start+D207_PRED];
				break;
			case 7:
				tree_left =
				count[coef_count_node_start+D63_PRED];
				tree_right =
				count[coef_count_node_start+D207_PRED] +
				count[coef_count_node_start+D153_PRED];
				break;
			case 6:
				tree_left =
				count[coef_count_node_start + D45_PRED];
				tree_right =
				count[coef_count_node_start+D207_PRED] +
				count[coef_count_node_start+D153_PRED] +
				count[coef_count_node_start+D63_PRED];
				break;
			case 5:
				tree_left =
				count[coef_count_node_start+D135_PRED];
				tree_right =
				count[coef_count_node_start+D117_PRED];
				break;
			case 4:
				tree_left =
				count[coef_count_node_start+H_PRED];
				tree_right =
				count[coef_count_node_start+D117_PRED] +
				count[coef_count_node_start+D135_PRED];
				break;
			case 3:
				tree_left =
				count[coef_count_node_start+H_PRED] +
				count[coef_count_node_start+D117_PRED] +
				count[coef_count_node_start+D135_PRED];
				tree_right =
				count[coef_count_node_start+D45_PRED] +
				count[coef_count_node_start+D207_PRED] +
				count[coef_count_node_start+D153_PRED] +
				count[coef_count_node_start+D63_PRED];
				break;
			case 2:
				tree_left =
				count[coef_count_node_start+V_PRED];
				tree_right =
				count[coef_count_node_start+H_PRED] +
				count[coef_count_node_start+D117_PRED] +
				count[coef_count_node_start+D135_PRED] +
				count[coef_count_node_start+D45_PRED] +
				count[coef_count_node_start+D207_PRED] +
				count[coef_count_node_start+D153_PRED] +
				count[coef_count_node_start+D63_PRED];
				break;
			case 1:
				tree_left =
				count[coef_count_node_start+TM_PRED];
				tree_right =
				count[coef_count_node_start+V_PRED] +
				count[coef_count_node_start+H_PRED] +
				count[coef_count_node_start+D117_PRED] +
				count[coef_count_node_start+D135_PRED] +
				count[coef_count_node_start+D45_PRED] +
				count[coef_count_node_start+D207_PRED] +
				count[coef_count_node_start+D153_PRED] +
				count[coef_count_node_start+D63_PRED];
				break;
			default:
				tree_left =
				count[coef_count_node_start+DC_PRED];
				tree_right =
				count[coef_count_node_start+TM_PRED] +
				count[coef_count_node_start+V_PRED] +
				count[coef_count_node_start+H_PRED] +
				count[coef_count_node_start+D117_PRED] +
				count[coef_count_node_start+D135_PRED] +
				count[coef_count_node_start+D45_PRED] +
				count[coef_count_node_start+D207_PRED] +
				count[coef_count_node_start+D153_PRED] +
				count[coef_count_node_start+D63_PRED];
				break;

				}

			vp9_tree_merge_probs(prev_prob, cur_prob,
				coef_node_start, tree_left, tree_right,
				tree_i, node);

			coef_node_start = coef_node_start + 1;
		}
		coef_count_node_start = coef_count_node_start + 10;
	}

	vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_partition_tree\n");
	coef_node_start = VP9_PARTITION_P_START;
	coef_count_node_start = VP9_PARTITION_P_COUNT_START;
	for (tree_i = 0; tree_i < 16; tree_i++) {
		for (node = 0; node < 3; node++) {
			switch (node) {
			case 2:
				tree_left =
				count[coef_count_node_start + 2];
				tree_right =
				count[coef_count_node_start + 3];
				break;
			case 1:
				tree_left =
				count[coef_count_node_start + 1];
				tree_right =
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3];
				break;
			default:
				tree_left =
				count[coef_count_node_start + 0];
				tree_right =
				count[coef_count_node_start + 1] +
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3];
				break;

			}

			vp9_tree_merge_probs(prev_prob, cur_prob,
				coef_node_start,
				tree_left, tree_right, tree_i, node);

			coef_node_start = coef_node_start + 1;
		}
		coef_count_node_start = coef_count_node_start + 4;
	}

	vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_switchable_interp_tree\n");
	coef_node_start = VP9_INTERP_START;
	coef_count_node_start = VP9_INTERP_COUNT_START;
	for (tree_i = 0; tree_i < 4; tree_i++) {
		for (node = 0; node < 2; node++) {
			switch (node) {
			case 1:
				tree_left =
				count[coef_count_node_start + 1];
				tree_right =
				count[coef_count_node_start + 2];
				break;
			default:
				tree_left =
				count[coef_count_node_start + 0];
				tree_right =
				count[coef_count_node_start + 1] +
				count[coef_count_node_start + 2];
				break;

			}

			vp9_tree_merge_probs(prev_prob, cur_prob,
				coef_node_start,
				tree_left, tree_right, tree_i, node);

			coef_node_start = coef_node_start + 1;
		}
		coef_count_node_start = coef_count_node_start + 3;
	}

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "# merge_vp9_mv_joint_tree\n");
	coef_node_start = VP9_MV_JOINTS_START;
	coef_count_node_start = VP9_MV_JOINTS_COUNT_START;
	for (tree_i = 0; tree_i < 1; tree_i++) {
		for (node = 0; node < 3; node++) {
			switch (node) {
			case 2:
				tree_left =
				count[coef_count_node_start + 2];
				tree_right =
				count[coef_count_node_start + 3];
				break;
			case 1:
				tree_left =
				count[coef_count_node_start + 1];
				tree_right =
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3];
				break;
			default:
				tree_left =
				count[coef_count_node_start + 0];
				tree_right =
				count[coef_count_node_start + 1] +
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3];
				break;
			}

			vp9_tree_merge_probs(prev_prob, cur_prob,
				coef_node_start,
				tree_left, tree_right, tree_i, node);

			coef_node_start = coef_node_start + 1;
		}
		coef_count_node_start = coef_count_node_start + 4;
	}

	for (mvd_i = 0; mvd_i < 2; mvd_i++) {
		vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_mv_class_tree [%d]  -\n", mvd_i);
		coef_node_start =
			mvd_i ? VP9_MV_CLASSES_1_START : VP9_MV_CLASSES_0_START;
		coef_count_node_start =
			mvd_i ? VP9_MV_CLASSES_1_COUNT_START
			: VP9_MV_CLASSES_0_COUNT_START;
		tree_i = 0;
		for (node = 0; node < 10; node++) {
			switch (node) {
			case 9:
				tree_left =
				count[coef_count_node_start + 9];
				tree_right =
				count[coef_count_node_start + 10];
				break;
			case 8:
				tree_left =
				count[coef_count_node_start + 7];
				tree_right =
				count[coef_count_node_start + 8];
				break;
			case 7:
				tree_left =
				count[coef_count_node_start + 7] +
				count[coef_count_node_start + 8];
				tree_right =
				count[coef_count_node_start + 9] +
				count[coef_count_node_start + 10];
				break;
			case 6:
				tree_left =
				count[coef_count_node_start + 6];
				tree_right =
				count[coef_count_node_start + 7] +
				count[coef_count_node_start + 8] +
				count[coef_count_node_start + 9] +
				count[coef_count_node_start + 10];
				break;
			case 5:
				tree_left =
				count[coef_count_node_start + 4];
				tree_right =
				count[coef_count_node_start + 5];
				break;
			case 4:
				tree_left =
				count[coef_count_node_start + 4] +
				count[coef_count_node_start + 5];
				tree_right =
				count[coef_count_node_start + 6] +
				count[coef_count_node_start + 7] +
				count[coef_count_node_start + 8] +
				count[coef_count_node_start + 9] +
				count[coef_count_node_start + 10];
				break;
			case 3:
				tree_left =
				count[coef_count_node_start + 2];
				tree_right =
				count[coef_count_node_start + 3];
				break;
			case 2:
				tree_left =
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3];
				tree_right =
				count[coef_count_node_start + 4] +
				count[coef_count_node_start + 5] +
				count[coef_count_node_start + 6] +
				count[coef_count_node_start + 7] +
				count[coef_count_node_start + 8] +
				count[coef_count_node_start + 9] +
				count[coef_count_node_start + 10];
				break;
			case 1:
				tree_left =
				count[coef_count_node_start + 1];
				tree_right =
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3] +
				count[coef_count_node_start + 4] +
				count[coef_count_node_start + 5] +
				count[coef_count_node_start + 6] +
				count[coef_count_node_start + 7] +
				count[coef_count_node_start + 8] +
				count[coef_count_node_start + 9] +
				count[coef_count_node_start + 10];
				break;
			default:
				tree_left =
				count[coef_count_node_start + 0];
				tree_right =
				count[coef_count_node_start + 1] +
				count[coef_count_node_start + 2] +
				count[coef_count_node_start + 3] +
				count[coef_count_node_start + 4] +
				count[coef_count_node_start + 5] +
				count[coef_count_node_start + 6] +
				count[coef_count_node_start + 7] +
				count[coef_count_node_start + 8] +
				count[coef_count_node_start + 9] +
				count[coef_count_node_start + 10];
				break;

			}

			vp9_tree_merge_probs(prev_prob, cur_prob,
				coef_node_start, tree_left, tree_right,
				tree_i, node);

			coef_node_start = coef_node_start + 1;
		}

		vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_mv_class0_tree [%d]  -\n", mvd_i);
		coef_node_start =
			mvd_i ? VP9_MV_CLASS0_1_START : VP9_MV_CLASS0_0_START;
		coef_count_node_start =
			mvd_i ? VP9_MV_CLASS0_1_COUNT_START :
			VP9_MV_CLASS0_0_COUNT_START;
		tree_i = 0;
		node = 0;
		tree_left = count[coef_count_node_start + 0];
		tree_right = count[coef_count_node_start + 1];

		vp9_tree_merge_probs(prev_prob, cur_prob, coef_node_start,
			tree_left, tree_right, tree_i, node);
		vp9_print(pbi, VP9_DEBUG_BUFMGR, " # merge_vp9_mv_fp_tree_class0_fp [%d]  -\n",
				mvd_i);
		coef_node_start =
			mvd_i ? VP9_MV_CLASS0_FP_1_START :
			VP9_MV_CLASS0_FP_0_START;
		coef_count_node_start =
			mvd_i ? VP9_MV_CLASS0_FP_1_COUNT_START :
			VP9_MV_CLASS0_FP_0_COUNT_START;
		for (tree_i = 0; tree_i < 3; tree_i++) {
			for (node = 0; node < 3; node++) {
				switch (node) {
				case 2:
					tree_left =
					count[coef_count_node_start + 2];
					tree_right =
					count[coef_count_node_start + 3];
					break;
				case 1:
					tree_left =
					count[coef_count_node_start + 1];
					tree_right =
					count[coef_count_node_start + 2]
					+ count[coef_count_node_start + 3];
					break;
				default:
					tree_left =
					count[coef_count_node_start + 0];
					tree_right =
					count[coef_count_node_start + 1]
					+ count[coef_count_node_start + 2]
					+ count[coef_count_node_start + 3];
					break;

				}

				vp9_tree_merge_probs(prev_prob, cur_prob,
					coef_node_start, tree_left, tree_right,
					tree_i, node);

				coef_node_start = coef_node_start + 1;
			}
			coef_count_node_start = coef_count_node_start + 4;
		}

	} /* for mvd_i (mvd_y or mvd_x)*/
}

}

static void uninit_mmu_buffers(struct VP9Decoder_s *pbi)
{
//pyx checked
#ifndef MV_USE_FIXED_BUF
	dealloc_mv_bufs(pbi);
#endif
	if (pbi->mmu_box) {
		decoder_mmu_box_free(pbi->mmu_box);
		pbi->mmu_box = NULL;
	}
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode && pbi->mmu_box_1) {
		decoder_mmu_box_free(pbi->mmu_box_1);
		pbi->mmu_box_1 = NULL;
	}
#endif

#ifdef VP9_10B_MMU_DW
	if (pbi->mmu_box_dw) {
		decoder_mmu_box_free(pbi->mmu_box_dw);
		pbi->mmu_box_dw = NULL;
	}
#endif

#ifdef NEW_FB_CODE
	if (pbi->front_back_mode && pbi->mmu_box_dw_1) {
		decoder_mmu_box_free(pbi->mmu_box_dw_1);
		pbi->mmu_box_dw_1 = NULL;
	}
#endif

#ifdef NEW_FB_CODE
		if (pbi->front_back_mode)
			uninit_fb_bufstate(pbi);
#endif

	if (pbi->bmmu_box) {
		decoder_bmmu_box_free(pbi->bmmu_box);
		pbi->bmmu_box = NULL;
	}
}

static int calc_luc_quantity(u32 w, u32 h)
{
	int lcu_size = 64; /*fixed 64*/
	int pic_width_64 = (w + 63) & (~0x3f);
	int pic_height_32 = (h + 31) & (~0x1f);
	int pic_width_lcu  = (pic_width_64 % lcu_size) ?
		pic_width_64 / lcu_size  + 1 : pic_width_64 / lcu_size;
	int pic_height_lcu = (pic_height_32 % lcu_size) ?
		pic_height_32 / lcu_size + 1 : pic_height_32 / lcu_size;

	return pic_width_lcu * pic_height_lcu;
}

/* return in MB */
static int vp9_max_mmu_buf_size(int max_w, int max_h)
{
	int buf_size = 48;

	if ((max_w * max_h > 1280*736) &&
		(max_w * max_h <= 1920*1088)) {
		buf_size = 12;
	} else if ((max_w * max_h > 0) &&
		(max_w * max_h <= 1280*736)) {
		buf_size = 4;
	}

	return buf_size;
}

static int v4l_alloc_and_config_pic(struct VP9Decoder_s *pbi,
	struct PIC_BUFFER_CONFIG_s *pic)
{
	int ret = -1;
	int i = pic->index;
	int dw_mode = get_double_write_mode_init(pbi);
	int lcu_total = calc_luc_quantity(pbi->frame_width, pbi->frame_height);
#ifdef MV_USE_FIXED_BUF
	u32 mpred_mv_end = pbi->work_space_buf->mpred_mv.buf_start +
		pbi->work_space_buf->mpred_mv.buf_size;
	int mv_size = cal_mv_buf_size(pbi, pbi->frame_width, pbi->frame_height);
#endif
	struct aml_vcodec_ctx * ctx = (struct aml_vcodec_ctx *)pbi->v4l2_ctx;
	struct aml_buf *aml_buf = NULL;

	if (i < 0)
		return ret;

	ret = ctx->fb_ops.alloc(&ctx->fb_ops, pbi->fb_token, &aml_buf, AML_FB_REQ_DEC);
	if (ret < 0) {
		vp9_print(pbi, 0, "[%d] VP9 get buffer fail.\n",
			((struct aml_vcodec_ctx *) (pbi->v4l2_ctx))->id);
		return ret;
	}

	aml_buf->state = FB_ST_DECODER;

	if (pbi->mmu_enable) {
		struct internal_comp_buf *ibuf = v4lfb_to_icomp_buf(pbi, aml_buf);

		pbi->m_BUF[i].header_addr = ibuf->header_addr;
		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "MMU header_adr %d: %ld\n",
			i, pbi->m_BUF[i].header_addr);
	}

#ifdef MV_USE_FIXED_BUF
	if ((pbi->work_space_buf->mpred_mv.buf_start +
		((i + 1) * mv_size))
		<= mpred_mv_end) {
#endif
	pbi->m_BUF[i].v4l_ref_buf_addr = (ulong)aml_buf;
	pic->cma_alloc_addr = aml_buf->planes[0].addr;
	if (aml_buf->num_planes == 1) {
		pbi->m_BUF[i].start_adr = aml_buf->planes[0].addr;
		pbi->m_BUF[i].luma_size = aml_buf->planes[0].offset;
		pbi->m_BUF[i].size = aml_buf->planes[0].length;
		aml_buf->planes[0].bytes_used = aml_buf->planes[0].length;
		pic->dw_y_adr = pbi->m_BUF[i].start_adr;
		pic->dw_u_v_adr = pic->dw_y_adr + pbi->m_BUF[i].luma_size;
		pic->luma_size = aml_buf->planes[0].offset;
		pic->chroma_size = aml_buf->planes[0].length - aml_buf->planes[0].offset;
	} else if (aml_buf->num_planes == 2) {
		pbi->m_BUF[i].start_adr = aml_buf->planes[0].addr;
		pbi->m_BUF[i].size = aml_buf->planes[0].length;
		pbi->m_BUF[i].chroma_addr = aml_buf->planes[1].addr;
		pbi->m_BUF[i].chroma_size = aml_buf->planes[1].length;
		aml_buf->planes[0].bytes_used = aml_buf->planes[0].length;
		aml_buf->planes[1].bytes_used = aml_buf->planes[1].length;
		pic->dw_y_adr = pbi->m_BUF[i].start_adr;
		pic->dw_u_v_adr = pbi->m_BUF[i].chroma_addr;
		pic->luma_size = aml_buf->planes[0].length;
		pic->chroma_size = aml_buf->planes[1].length;
	}

	/* config frame buffer */
	if (pbi->mmu_enable)
		pic->header_adr = pbi->m_BUF[i].header_addr;

	pic->BUF_index		= i;
	pic->lcu_total		= lcu_total;
	pic->mc_canvas_y	= pic->index;
	pic->mc_canvas_u_v	= pic->index;

	if (dw_mode & 0x10) {
		pic->mc_canvas_y = (pic->index << 1);
		pic->mc_canvas_u_v = (pic->index << 1) + 1;
	}

#ifdef MV_USE_FIXED_BUF
	pic->mpred_mv_wr_start_addr =
		pbi->work_space_buf->mpred_mv.buf_start +
		(pic->index * mv_size);
	pic->mv_size = mv_size;
#endif
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s index %d BUF_index %d ",
		__func__, pic->index,
		pic->BUF_index);
	vp9_print_cont(pbi, VP9_DEBUG_BUFMGR, "comp_body_size %x comp_buf_size %x ",
		pic->comp_body_size,
		pic->buf_size);
	vp9_print_cont(pbi, VP9_DEBUG_BUFMGR, "mpred_mv_wr_start_adr %ld\n",
		pic->mpred_mv_wr_start_addr);
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "dw_y_adr %d, pic_config->dw_u_v_adr =%d\n",
		pic->dw_y_adr,
		pic->dw_u_v_adr);
#ifdef MV_USE_FIXED_BUF
	}
#endif
	return ret;
}

static u32 calc_buffer_u_v_h_size(u32 w, u32 h, u32 ratio, u32 lcu_size)
{
	int pic_width_dw = w / ratio;
	int pic_height_dw = h / ratio;

	int pic_width_lcu_dw = (pic_width_dw % lcu_size) ?
		(pic_width_dw / lcu_size + 1)  : (pic_width_dw / lcu_size);
	int pic_height_lcu_dw = (pic_height_dw % lcu_size) ?
		(pic_height_dw / lcu_size + 1) : (pic_height_dw / lcu_size);

	int lcu_total_dw = pic_width_lcu_dw * pic_height_lcu_dw;
	int mc_buffer_size_u_v = (lcu_total_dw * lcu_size * lcu_size) >> 1;	// div 2

	return ((mc_buffer_size_u_v + 0xffff) >> 16);
}

static int config_pic(struct VP9Decoder_s *pbi,
				struct PIC_BUFFER_CONFIG_s *pic_config)
{
	int ret = -1;
	int i;
	int pic_width = pbi->init_pic_w;
	int pic_height = pbi->init_pic_h;
	int lcu_size = 64; /*fixed 64*/
	int pic_width_64 = (pic_width + 63) & (~0x3f);
	int pic_height_32 = (pic_height + 31) & (~0x1f);
	int pic_width_lcu  = (pic_width_64 % lcu_size) ?
				pic_width_64 / lcu_size  + 1
				: pic_width_64 / lcu_size;
	int pic_height_lcu = (pic_height_32 % lcu_size) ?
				pic_height_32 / lcu_size + 1
				: pic_height_32 / lcu_size;
	int lcu_total       = pic_width_lcu * pic_height_lcu;
#ifdef MV_USE_FIXED_BUF
	u32 mpred_mv_end = pbi->work_space_buf->mpred_mv.buf_start +
			pbi->work_space_buf->mpred_mv.buf_size;
	int mv_size = cal_mv_buf_size(pbi, pbi->init_pic_w, pbi->init_pic_h);
#endif
	u32 y_adr = 0;
	int buf_size = 0;

	int losless_comp_header_size =
			compute_losless_comp_header_size(pbi, pic_width,
			pic_height);
	int losless_comp_body_size = compute_losless_comp_body_size(pbi, pic_width,
			pic_height, buf_alloc_depth == 10);
	int mc_buffer_size = losless_comp_header_size + losless_comp_body_size;
	int mc_buffer_size_h = (mc_buffer_size + 0xffff) >> 16;
	int mc_buffer_size_u_v_h = 0;
	int dw_uv_size;
	int dw_mode = get_double_write_mode_init(pbi);
#ifdef OW_TRIPLE_WRITE
	int tw_mode = get_triple_write_mode(pbi);
#endif
	struct vdec_s *vdec = hw_to_vdec(pbi);

	pbi->lcu_total = lcu_total;

	if (dw_mode && (dw_mode & 0x20) == 0) {
		mc_buffer_size_u_v_h = calc_buffer_u_v_h_size(pic_width,
			pic_height, get_double_write_ratio(dw_mode & 0xf), lcu_size);
		/*64k alignment*/
		buf_size = ((mc_buffer_size_u_v_h << 16) * 3);
		buf_size = ((buf_size + 0xffff) >> 16) << 16;
#ifdef P010_ENABLE
		if (is_dw_p010(pbi)) {  //double size mem for p010 mode
			buf_size += ((mc_buffer_size_u_v_h << 16) * 3);
		}
#endif
	}
#ifdef OW_TRIPLE_WRITE
	if (tw_mode) {
		mc_buffer_size_u_v_h = calc_buffer_u_v_h_size(pic_width,
			pic_height, get_double_write_ratio(tw_mode), lcu_size);

		buf_size += ((mc_buffer_size_u_v_h << 16) * 3);
		if (is_tw_p010(pbi)) {
			buf_size += ((mc_buffer_size_u_v_h << 16) * 3);
		}
	}
#endif

	if (mc_buffer_size & 0xffff) /*64k alignment*/
		mc_buffer_size_h += 1;
	if ((!pbi->mmu_enable) && ((dw_mode & 0x10) == 0))
		buf_size += (mc_buffer_size_h << 16);

	if (pbi->mmu_enable) {
		pic_config->header_adr = decoder_bmmu_box_get_phy_addr(
			pbi->bmmu_box, HEADER_BUFFER_IDX(pic_config->index));

		vp9_print(pbi, VP9_DEBUG_BUFMGR, "MMU header_adr %d: %ld\n",
			pic_config->index, pic_config->header_adr);
#ifdef VP9_10B_MMU_DW
		if (pbi->dw_mmu_enable) {
			pic_config->header_dw_adr = pic_config->header_adr +
				vvp9_mmu_compress_header_size(pbi->init_pic_w, pbi->init_pic_h);

			vp9_print(pbi, VP9_DEBUG_BUFMGR, "MMU header_dw_adr %d: %ld size 0x%x\n",
				pic_config->index, pic_config->header_dw_adr,
				vvp9_mmu_compress_header_size(pbi->init_pic_w, pbi->init_pic_h));
		}
#endif
	}
	i = pic_config->index;
#ifdef MV_USE_FIXED_BUF
	if ((pbi->work_space_buf->mpred_mv.buf_start + ((i + 1) * mv_size)) <= mpred_mv_end) {
#endif
		if (buf_size > 0) {
			ret = decoder_bmmu_box_alloc_buf_phy(pbi->bmmu_box,
					VF_BUFFER_IDX(i),
					buf_size, DRIVER_NAME,
					&pic_config->cma_alloc_addr);
			if (ret < 0) {
				vp9_err(pbi, 0, "decoder_bmmu_box_alloc_buf_phy idx %d size %d fail\n",
					VF_BUFFER_IDX(i), buf_size);
				return ret;
			}

			if (vdec->vdata == NULL ||
				atomic_read(&vdec->vdata->use_flag) == 0) {
				vdec->vdata = vdec_data_get();
			}

			if (vdec->vdata != NULL) {
				int index = 0;
				int j = 0;
				struct vdec_data_buf_s data_buf = { 0 };

				data_buf.alloc_policy = ALLOC_HDR10P_BUF;
				data_buf.hdr10p_buf_size = HDR10P_BUF_SIZE;

				if (pic_config->vdec_data_index == -1) {
					index = vdec_data_get_index((ulong)vdec->vdata, &data_buf);
					pic_config->vdec_data_index = index;
					j = i;
				} else {
					index = pic_config->vdec_data_index;
					j = i + pbi->used_buf_num;
				}

				if (index >= 0) {
					pic_config->hdr10p_data_buf = vdec->vdata->data[index].hdr10p_data_buf;
					vdec_data_buffer_count_increase((ulong)vdec->vdata, index, j);
					INIT_LIST_HEAD(&vdec->vdata->release_callback[j].node);
					decoder_bmmu_box_add_callback_func(pbi->bmmu_box, VF_BUFFER_IDX(i),
						(void *)&vdec->vdata->release_callback[j]);
				} else {
					vp9_print(pbi, 0, "vdec data is full\n");
				}
			}

			if (pbi->enable_fence) {
				//mm->fence_ref_release = vdec_fence_buffer_count_decrease;
				vdec_fence_buffer_count_increase((ulong)vdec->sync);
				INIT_LIST_HEAD(&vdec->sync->release_callback[VF_BUFFER_IDX(i)].node);
				decoder_bmmu_box_add_callback_func(pbi->bmmu_box, VF_BUFFER_IDX(i), (void *)&vdec->sync->release_callback[VF_BUFFER_IDX(i)]);
			}

			if (pic_config->cma_alloc_addr)
				y_adr = pic_config->cma_alloc_addr;
			else {
				vp9_print(pbi, 0, "decoder_bmmu_box_alloc_buf_phy idx %d size %d return null\n",
					VF_BUFFER_IDX(i), buf_size);
				return -1;
			}
		}
		{
			dw_uv_size = mc_buffer_size_u_v_h << (16 + is_dw_p010(pbi));

			/*ensure get_pic_by_POC()
			not get the buffer not decoded*/
			pic_config->BUF_index = i;
			pic_config->lcu_total = lcu_total;

			pic_config->comp_body_size = losless_comp_body_size;
			pic_config->buf_size = buf_size;

			pic_config->mc_canvas_y = pic_config->index;
			pic_config->mc_canvas_u_v = pic_config->index;
			if (dw_mode & 0x10) {
				pic_config->dw_y_adr = y_adr;
				pic_config->dw_u_v_adr = y_adr + (dw_uv_size << 1);

				pic_config->mc_canvas_y =
					(pic_config->index << 1);
				pic_config->mc_canvas_u_v =
					(pic_config->index << 1) + 1;
			} else if (dw_mode && ((dw_mode & 0x20) == 0)) {
				pic_config->dw_y_adr = y_adr;
				pic_config->dw_u_v_adr = pic_config->dw_y_adr + (dw_uv_size << 1);
			}

#ifdef OW_TRIPLE_WRITE
			if (tw_mode) {
				if (dw_mode) {
					pic_config->tw_y_adr = pic_config->dw_u_v_adr + dw_uv_size;  //base dw buf addr
				} else {
					pic_config->tw_y_adr = y_adr;  //base no dw buf addr
				}
				pic_config->tw_u_v_adr = pic_config->tw_y_adr + (mc_buffer_size_u_v_h << (16 + is_tw_p010(pbi) + 1));
			}
#endif

#ifdef MV_USE_FIXED_BUF
			pic_config->mpred_mv_wr_start_addr =
			pbi->work_space_buf->mpred_mv.buf_start +
					(pic_config->index * mv_size);
			pic_config->mv_size = mv_size;
#endif
			vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s index %d BUF_index %d ",
				__func__, pic_config->index, pic_config->BUF_index);
			vp9_print_cont(pbi, VP9_DEBUG_BUFMGR, "comp_body_size %x comp_buf_size %x ",
				pic_config->comp_body_size, pic_config->buf_size);
			vp9_print_cont(pbi, VP9_DEBUG_BUFMGR, "mpred_mv_wr_start_adr %ld\n",
				pic_config->mpred_mv_wr_start_addr);
			vp9_print(pbi, VP9_DEBUG_BUFMGR, "dw_y_adr %d, pic_config->dw_u_v_adr =%d\n",
				pic_config->dw_y_adr, pic_config->dw_u_v_adr);
			vp9_print(pbi, VP9_DEBUG_BUFMGR, "tw y_addr %x, uv_addr %x\n",
				pic_config->tw_y_adr, pic_config->tw_u_v_adr);
			ret = 0;
		}
#ifdef MV_USE_FIXED_BUF
	}
#endif
	return ret;
}

static void init_pic_list(struct VP9Decoder_s *pbi)
{
//pyx confirm need new function like simulation code?
	int i;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *pic_config;
	u32 header_size;
	struct vdec_s *vdec = hw_to_vdec(pbi);

	for (i = 0; i < pbi->used_buf_num; i++) {
		pic_config = &cm->buffer_pool->frame_bufs[i].buf;
		pic_config->vdec_data_index = -1;
	}

	if (!pbi->is_used_v4l && pbi->mmu_enable && ((pbi->double_write_mode & 0x10) == 0)) {
		header_size = vvp9_mmu_compress_header_size(
			pbi->max_pic_w, pbi->max_pic_h);
#ifdef VP9_10B_MMU_DW
		if (pbi->dw_mmu_enable)
			header_size <<= 1;
#endif
		/*alloc VP9 compress header first*/
		for (i = 0; i < pbi->used_buf_num; i++) {
			unsigned long buf_addr;
			if (decoder_bmmu_box_alloc_buf_phy
				(pbi->bmmu_box,
				HEADER_BUFFER_IDX(i), header_size,
				DRIVER_HEADER_NAME,
				&buf_addr) < 0) {
				vp9_err(pbi, 0, "%s malloc compress header failed %d\n",
					DRIVER_HEADER_NAME, i);
				pbi->fatal_error |= DECODER_FATAL_ERROR_NO_MEM;
				return;
			}

			if (vdec->vdata == NULL ||
				atomic_read(&vdec->vdata->use_flag) == 0) {
				vdec->vdata = vdec_data_get();
			}

			if (vdec->vdata != NULL) {
				int index = 0;
				struct vdec_data_buf_s data_buf = { 0 };
				data_buf.alloc_policy = ALLOC_HDR10P_BUF;
				data_buf.hdr10p_buf_size = HDR10P_BUF_SIZE;

				index = vdec_data_get_index((ulong)vdec->vdata, &data_buf);

				if (index >= 0) {
					struct PIC_BUFFER_CONFIG_s *pic;
					pic = &cm->buffer_pool->frame_bufs[i].buf;
					pic->vdec_data_index = index;
					pic->hdr10p_data_buf = vdec->vdata->data[index].hdr10p_data_buf;
					vdec_data_buffer_count_increase((ulong)vdec->vdata, index, i);
					INIT_LIST_HEAD(&vdec->vdata->release_callback[i].node);
					decoder_bmmu_box_add_callback_func(pbi->bmmu_box, HEADER_BUFFER_IDX(i),
						(void *)&vdec->vdata->release_callback[i]);
				} else {
					vp9_print(pbi, 0, "vdec data is full\n");
				}
			}

			if (pbi->enable_fence) {
				vdec_fence_buffer_count_increase((ulong)vdec->sync);
				INIT_LIST_HEAD(&vdec->sync->release_callback[HEADER_BUFFER_IDX(i)].node);
				decoder_bmmu_box_add_callback_func(pbi->bmmu_box, HEADER_BUFFER_IDX(i), (void *)&vdec->sync->release_callback[HEADER_BUFFER_IDX(i)]);
				//mm->fence_ref_release = vdec_fence_buffer_count_decrease;
			}
		}
	}
	for (i = 0; i < pbi->used_buf_num; i++) {
		pic_config = &cm->buffer_pool->frame_bufs[i].buf;
		pic_config->index = i;
		pic_config->BUF_index = -1;
		pic_config->mv_buf_index = -1;
		if (vdec->parallel_dec == 1) {
			pic_config->y_canvas_index = -1;
			pic_config->uv_canvas_index = -1;
#if 0 //def OW_TRIPLE_WRITE
			pic_config->tw_y_canvas_index = -1;
			pic_config->tw-uv_canvas_index = -1;
#endif
		}
		pic_config->y_crop_width = pbi->init_pic_w;
		pic_config->y_crop_height = pbi->init_pic_h;
		pic_config->double_write_mode = get_double_write_mode(pbi);
#ifdef OW_TRIPLE_WRITE
		pic_config->triple_write_mode = get_triple_write_mode(pbi);
#endif
		if (!pbi->is_used_v4l) {
			if (config_pic(pbi, pic_config) < 0) {
				vp9_err(pbi, 0, "Config_pic %d fail\n",
					pic_config->index);
				pic_config->index = -1;
				break;
			}
#ifdef OW_TRIPLE_WRITE
			if ((pic_config->triple_write_mode) ||
				(pic_config->double_write_mode &&
				(pic_config->double_write_mode & 0x20) == 0))
#else
			if (pic_config->double_write_mode &&
				(pic_config->double_write_mode & 0x20) == 0)
#endif
				set_canvas(pbi, pic_config);
		}
	}
	for (; i < FRAME_BUFFERS; i++) {
		pic_config = &cm->buffer_pool->frame_bufs[i].buf;
		pic_config->index = -1;
		pic_config->BUF_index = -1;
		pic_config->mv_buf_index = -1;
		if (vdec->parallel_dec == 1) {
			pic_config->y_canvas_index = -1;
			pic_config->uv_canvas_index = -1;
#if 0 //def OW_TRIPLE_WRITE
			pic_config->tw_y_canvas_index = -1;
			pic_config->tw-uv_canvas_index = -1;
#endif
		}
	}
	vp9_print(pbi, 0, "%s ok, used_buf_num = %d\n",
		__func__, pbi->used_buf_num);
}

static void init_pic_list_hw(struct VP9Decoder_s *pbi)
{
	int i;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *pic_config;
	/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x0);*/
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
		(0x1 << 1) | (0x1 << 2));

	for (i = 0; i < pbi->used_buf_num; i++) {
		pic_config = &cm->buffer_pool->frame_bufs[i].buf;
		if (pic_config->index < 0)
			break;

		if (pbi->mmu_enable && ((pic_config->double_write_mode & 0x10) == 0)) {
			WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
				pic_config->header_adr >> 5);
		} else {
			/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CMD_ADDR,
			 *	pic_config->mc_y_adr
			 *	| (pic_config->mc_canvas_y << 8) | 0x1);
			 */
			WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
				pic_config->dw_y_adr >> 5);
		}
#ifndef LOSLESS_COMPRESS_MODE
		/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CMD_ADDR,
		 *	pic_config->mc_u_v_adr
		 *	| (pic_config->mc_canvas_u_v << 8)| 0x1);
		 */
			WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
				pic_config->header_adr >> 5);
#else
		if (pic_config->double_write_mode & 0x10) {
				WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
				pic_config->dw_u_v_adr >> 5);
		}
#endif
	}
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);

	/*Zero out canvas registers in IPP -- avoid simulation X*/
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(0 << 8) | (0 << 1) | 1);
	for (i = 0; i < 32; i++)
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR, 0);
}

static void dump_pic_list(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *pic_config;
	int i;
	for (i = 0; i < FRAME_BUFFERS; i++) {
		pic_config = &cm->buffer_pool->frame_bufs[i].buf;
		vp9_print(pbi, 0,
			"Buf(%d) index %d mv_buf_index %d ref_count %d vf_ref %d dec_idx %d slice_type %d w/h %d/%d adr: %x, backend_ref %d, back_done_mark %d\n",
			i,
			pic_config->index,
#ifndef MV_USE_FIXED_BUF
			pic_config->mv_buf_index,
#else
			-1,
#endif
			cm->buffer_pool->
			frame_bufs[i].ref_count,
			pic_config->vf_ref,
			pic_config->decode_idx,
			pic_config->slice_type,
			pic_config->y_crop_width,
			pic_config->y_crop_height,
			pic_config->cma_alloc_addr,
#ifdef NEW_FRONT_BACK_CODE
			pic_config->backend_ref,
			pic_config->back_done_mark
#else
			-1,
			-1
#endif
			);
	}
	return;
}

static int config_pic_size(struct VP9Decoder_s *pbi, unsigned short bit_depth)
{
#ifdef LOSLESS_COMPRESS_MODE
	unsigned int data32;
#endif
	int losless_comp_header_size, losless_comp_body_size;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config = &cm->cur_frame->buf;

	frame_width = cur_pic_config->y_crop_width;
	frame_height = cur_pic_config->y_crop_height;
	cur_pic_config->bit_depth = bit_depth;
	cur_pic_config->double_write_mode = get_double_write_mode(pbi);
	losless_comp_header_size =
		compute_losless_comp_header_size(pbi, cur_pic_config->y_crop_width,
		cur_pic_config->y_crop_height);
	losless_comp_body_size =
		compute_losless_comp_body_size(pbi, cur_pic_config->y_crop_width,
		cur_pic_config->y_crop_height, (bit_depth == VPX_BITS_10));
	cur_pic_config->comp_body_size = losless_comp_body_size;
#ifdef LOSLESS_COMPRESS_MODE
	data32 = READ_VREG(HEVC_SAO_CTRL5);
	if (bit_depth == VPX_BITS_10)
		data32 &= ~(1 << 9);
	else
		data32 |= (1 << 9);

	WRITE_VREG(HEVC_SAO_CTRL5, data32);
	if (pbi->mmu_enable) {
		/*bit[4] : paged_mem_mode*/
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (0x1 << 4));
	} else {
	/*bit[3] smem mdoe*/
		if (bit_depth == VPX_BITS_10) {
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (0 << 3));
		}
		else {
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (1 << 3));
		}
	}
	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_SM1)
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, (losless_comp_body_size >> 5));
	/*WRITE_VREG(HEVCD_MPP_DECOMP_CTL3,(0xff<<20) | (0xff<<10) | 0xff);*/
	WRITE_VREG(HEVC_CM_BODY_LENGTH, losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_OFFSET, losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_LENGTH, losless_comp_header_size);
#ifdef P010_ENABLE
	if (get_double_write_mode(pbi) & 0x10) {
		if (is_dw_p010(pbi)) {
			/* Enable P010 reference read mode for MC */
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL1,
				(0x1 << 31) | (1 << 24) | (((pbi->endian >> 12) & 0xff) << 16));
		} else {
			/* Enable NV21 reference read mode for MC */
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
		}
	}
#endif
#else
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
#endif
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable) {
		/*losless_comp_header_size_dw same as losless_comp_header_size*/
		WRITE_VREG(HEVC_CM_BODY_LENGTH2, losless_comp_body_size);
		WRITE_VREG(HEVC_CM_HEADER_OFFSET2, losless_comp_body_size);
		WRITE_VREG(HEVC_CM_HEADER_LENGTH2, losless_comp_header_size);
	}
#endif
	return 0;
}

static int config_mc_buffer(struct VP9Decoder_s *pbi, unsigned short bit_depth)
{
	int i;
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config = &cm->cur_frame->buf;
	uint8_t scale_enable = 0;

	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "config_mc_buffer entered .....\n");

	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(0 << 8) | (0 << 1) | 1);
	for (i = 0; i < REFS_PER_FRAME; ++i) {
		struct PIC_BUFFER_CONFIG_s *pic_config = cm->frame_refs[i].buf;
		if (!pic_config)
			continue;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
		(pic_config->mc_canvas_u_v << 16)
		| (pic_config->mc_canvas_u_v << 8)
		| pic_config->mc_canvas_y);

		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "refid %x mc_canvas_u_v %x mc_canvas_y %x\n",
			i, pic_config->mc_canvas_u_v,
			pic_config->mc_canvas_y);
	}
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(16 << 8) | (0 << 1) | 1);

	for (i = 0; i < REFS_PER_FRAME; ++i) {
		struct PIC_BUFFER_CONFIG_s *pic_config = cm->frame_refs[i].buf;
		if (!pic_config)
			continue;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
			(pic_config->mc_canvas_u_v << 16)
			| (pic_config->mc_canvas_u_v << 8)
			| pic_config->mc_canvas_y);
	}

	/*auto_inc start index:0 field:0*/
	WRITE_VREG(VP9D_MPP_REFINFO_TBL_ACCCONFIG, 0x1 << 2);

	/*index 0:last 1:golden 2:altref*/
	for (i = 0; i < REFS_PER_FRAME; i++) {
		int ref_pic_body_size;
		struct PIC_BUFFER_CONFIG_s *pic_config = cm->frame_refs[i].buf;
		if (!pic_config)
			continue;
		WRITE_VREG(VP9D_MPP_REFINFO_DATA, pic_config->y_crop_width);
		WRITE_VREG(VP9D_MPP_REFINFO_DATA, pic_config->y_crop_height);

	if (pic_config->y_crop_width != cur_pic_config->y_crop_width ||
		pic_config->y_crop_height != cur_pic_config->y_crop_height) {
		scale_enable |= (1 << i);
	}
	ref_pic_body_size =
		compute_losless_comp_body_size(pbi, pic_config->y_crop_width,
		pic_config->y_crop_height, (bit_depth == VPX_BITS_10));
	WRITE_VREG(VP9D_MPP_REFINFO_DATA,
		(pic_config->y_crop_width << 14)
		/ cur_pic_config->y_crop_width);
	WRITE_VREG(VP9D_MPP_REFINFO_DATA,
		(pic_config->y_crop_height << 14)
		/ cur_pic_config->y_crop_height);
#ifdef NEW_FRONT_BACK_CODE
	if (pbi->front_back_mode == 1) {
		WRITE_VREG(VP9D_MPP_REFINFO_DATA_DBE1, (pic_config->y_crop_width<<14)/cur_pic_config->y_crop_width);
		WRITE_VREG(VP9D_MPP_REFINFO_DATA_DBE1, (pic_config->y_crop_height<<14)/cur_pic_config->y_crop_height);
	}
#endif
	if (pbi->mmu_enable) {
		WRITE_VREG(VP9D_MPP_REFINFO_DATA, 0);
	}
	else {
		WRITE_VREG(VP9D_MPP_REFINFO_DATA, ref_pic_body_size >> 5);
	}
	}
	WRITE_VREG(VP9D_MPP_REF_SCALE_ENBL, scale_enable);

	return 0;
}

static void clear_mpred_hw(struct VP9Decoder_s *pbi)
{
	unsigned int data32;

	data32 = READ_VREG(HEVC_MPRED_CTRL4);
	data32 &=  (~(1 << 6));
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5)
		WRITE_VREG(HEVC_MPRED_CTRL3,0x24122412); // use short burst length for costdown chip
	WRITE_VREG(HEVC_MPRED_CTRL4, data32);
}

static void config_mpred_hw(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config = &cm->cur_frame->buf;
	struct PIC_BUFFER_CONFIG_s *last_frame_pic_config =
						&cm->prev_frame->buf;

	unsigned int data32;
	int     mpred_curr_lcu_x;
	int     mpred_curr_lcu_y;
	int     mpred_mv_rd_end_addr;

	mpred_mv_rd_end_addr = last_frame_pic_config->mpred_mv_wr_start_addr
			+ last_frame_pic_config->mv_size;
			//+ (last_frame_pic_config->lcu_total * MV_MEM_UNIT);

	data32 = READ_VREG(HEVC_MPRED_CURR_LCU);
	mpred_curr_lcu_x   = data32 & 0xffff;
	mpred_curr_lcu_y   = (data32 >> 16) & 0xffff;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "cur pic_config index %d  col pic_config index %d\n",
		cur_pic_config->index, last_frame_pic_config->index);
	WRITE_VREG(HEVC_MPRED_CTRL3, 0x24122412);
	WRITE_VREG(HEVC_MPRED_ABV_START_ADDR,
			pbi->work_space_buf->mpred_above.buf_start);

	data32 = READ_VREG(HEVC_MPRED_CTRL4);

	data32 &=  (~(1 << 6));
	data32 |= (cm->use_prev_frame_mvs << 6);
	WRITE_VREG(HEVC_MPRED_CTRL4, data32);

	WRITE_VREG(HEVC_MPRED_MV_WR_START_ADDR,
			cur_pic_config->mpred_mv_wr_start_addr);
	WRITE_VREG(HEVC_MPRED_MV_WPTR, cur_pic_config->mpred_mv_wr_start_addr);

	WRITE_VREG(HEVC_MPRED_MV_RD_START_ADDR,
			last_frame_pic_config->mpred_mv_wr_start_addr);
	WRITE_VREG(HEVC_MPRED_MV_RPTR,
			last_frame_pic_config->mpred_mv_wr_start_addr);
	/*data32 = ((pbi->lcu_x_num - pbi->tile_width_lcu)*MV_MEM_UNIT);*/
	/*WRITE_VREG(HEVC_MPRED_MV_WR_ROW_JUMP,data32);*/
	/*WRITE_VREG(HEVC_MPRED_MV_RD_ROW_JUMP,data32);*/
	WRITE_VREG(HEVC_MPRED_MV_RD_END_ADDR, mpred_mv_rd_end_addr);

}

static void config_sao_hw(struct VP9Decoder_s *pbi, union param_u *params)
{
	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *pic_config = &cm->cur_frame->buf;

	unsigned int data32;
	int lcu_size = 64;
	int mc_buffer_size_u_v =
		pic_config->lcu_total * lcu_size*lcu_size/2;
	int mc_buffer_size_u_v_h =
		(mc_buffer_size_u_v + 0xffff) >> 16;/*64k alignment*/
	struct aml_vcodec_ctx * v4l2_ctx = pbi->v4l2_ctx;
	int dw_mode = get_double_write_mode(pbi);
#ifdef OW_TRIPLE_WRITE
	int tw_mode = get_triple_write_mode(pbi);
#endif

	if (dw_mode && ((dw_mode & 0x20) == 0)) {
		WRITE_VREG(HEVC_SAO_Y_START_ADDR, pic_config->dw_y_adr);
		WRITE_VREG(HEVC_SAO_C_START_ADDR, pic_config->dw_u_v_adr);
		WRITE_VREG(HEVC_SAO_Y_WPTR, pic_config->dw_y_adr);
		WRITE_VREG(HEVC_SAO_C_WPTR, pic_config->dw_u_v_adr);
	} else {
		if (!pbi->dw_mmu_enable) {
			WRITE_VREG(HEVC_SAO_Y_START_ADDR, 0xffffffff);
			WRITE_VREG(HEVC_SAO_C_START_ADDR, 0xffffffff);
		}
	}
#ifdef OW_TRIPLE_WRITE
	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3X) {
		if (tw_mode) {
			WRITE_VREG(HEVC_SAO_Y_START_ADDR3, pic_config->tw_y_adr);
			WRITE_VREG(HEVC_SAO_C_START_ADDR3, pic_config->tw_u_v_adr);
		} else {
			WRITE_VREG(HEVC_SAO_Y_START_ADDR3, 0xffffffff);
			WRITE_VREG(HEVC_SAO_C_START_ADDR3, 0xffffffff);
		}
	}
#endif
	if (pbi->mmu_enable)
		WRITE_VREG(HEVC_CM_HEADER_START_ADDR, pic_config->header_adr);

	if (pbi->is_used_v4l) {
		WRITE_VREG(HEVC_SAO_Y_LENGTH, pic_config->luma_size);
		WRITE_VREG(HEVC_SAO_C_LENGTH, pic_config->chroma_size);
		vp9_print(pbi, PRINT_FLAG_V4L_DETAIL, "[%d] config pic, id: %d, Y:(%x, %d) C:(%x, %d).\n",
			v4l2_ctx->id, pic_config->index,
			pic_config->dw_y_adr, pic_config->luma_size,
			pic_config->dw_u_v_adr, pic_config->chroma_size);
	} else {
#ifdef VP9_10B_MMU_DW
		if (pbi->dw_mmu_enable) {
			WRITE_VREG(HEVC_CM_HEADER_START_ADDR2, pic_config->header_dw_adr);
		}
#endif
		data32 = mc_buffer_size_u_v_h << (16 + is_dw_p010(pbi) + 1);
		WRITE_VREG(HEVC_SAO_Y_LENGTH, data32);
		data32 = mc_buffer_size_u_v_h << (16 + is_dw_p010(pbi));
		WRITE_VREG(HEVC_SAO_C_LENGTH, data32);

		if (tw_mode) {
			data32 = mc_buffer_size_u_v_h << (16 + is_tw_p010(pbi) + 1);
			WRITE_VREG(HEVC_SAO_Y_LENGTH3, data32);
			data32 = mc_buffer_size_u_v_h << (16 + is_tw_p010(pbi));
			WRITE_VREG(HEVC_SAO_C_LENGTH3, data32);

			if (debug & VP9_DEBUG_REG) {
				vp9_print(pbi, 0, "triple write SAO_Y_ADDR3 %x, SAO_Y_LENGTH3 %x, SAO_C_ADDR3 %x, SAO_C_LENGTH3 %x\n",
				READ_VREG(HEVC_SAO_Y_START_ADDR3), READ_VREG(HEVC_SAO_Y_LENGTH3),
				READ_VREG(HEVC_SAO_C_START_ADDR3), READ_VREG(HEVC_SAO_C_LENGTH3));
			}
		}
	}

#ifdef VP9_10B_NV21
#ifdef DOS_PROJECT
	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~0x3000);
	/*[13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32*/
	data32 |= (pbi->mem_map_mode << 12);
	data32 &= (~0x3);
	data32 |= 0x1; /* [1]:dw_disable [0]:cm_disable*/
	WRITE_VREG(HEVC_SAO_CTRL1, data32);
	/*[23:22] dw_v1_ctrl [21:20] dw_v0_ctrl [19:18] dw_h1_ctrl
	 *	[17:16] dw_h0_ctrl
	 */
	data32 = READ_VREG(HEVC_SAO_CTRL5);
	/*set them all 0 for H265_NV21 (no down-scale)*/
	data32 &= ~(0xff << 16);
	WRITE_VREG(HEVC_SAO_CTRL5, data32);
	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x30);
	/*[5:4] address_format 00:linear 01:32x32 10:64x32*/
	data32 |= (pbi->mem_map_mode << 4);
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);
#else
	/*m8baby test1902*/
	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~0x3000);
	/*[13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32*/
	data32 |= (pbi->mem_map_mode << 12);
	data32 &= (~0xff0);
	/*data32 |= 0x670;*/ /*Big-Endian per 64-bit*/
	data32 |= 0x880;  /*.Big-Endian per 64-bit */
	data32 &= (~0x3);
	data32 |= 0x1; /*[1]:dw_disable [0]:cm_disable*/
	WRITE_VREG(HEVC_SAO_CTRL1, data32);
	/* [23:22] dw_v1_ctrl [21:20] dw_v0_ctrl
	 *[19:18] dw_h1_ctrl [17:16] dw_h0_ctrl
	 */
	data32 = READ_VREG(HEVC_SAO_CTRL5);
	/* set them all 0 for H265_NV21 (no down-scale)*/
	data32 &= ~(0xff << 16);
	WRITE_VREG(HEVC_SAO_CTRL5, data32);

	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x30);
	/*[5:4] address_format 00:linear 01:32x32 10:64x32*/
	data32 |= (pbi->mem_map_mode << 4);
	data32 &= (~0xF);
	data32 |= 0x8; /*Big-Endian per 64-bit*/
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);
#endif
#else
	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~(3 << 14));
	data32 |= (2 << 14);	/* line align with 64*/

	data32 &= (~0x3000);
	/* [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32 */
	data32 |= (pbi->mem_map_mode << 12);

	data32 &= (~0xff0);
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable == 0)
		data32 |= ((pbi->endian >> 8) & 0xfff);	/* Big-Endian per 64-bit */
#else
	data32 |= ((pbi->endian >> 8) & 0xfff);
#endif
	data32 &= (~0x3); 		/*[1]:dw_disable [0]:cm_disable*/
	if (dw_mode == 0)
		data32 |= 0x2; /*disable double write*/
	else if (dw_mode & 0x10)
		data32 |= 0x1; /*disable cm*/
	if  (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) { /* >= G12A dw write control */
		unsigned int data;
		data = READ_VREG(HEVC_DBLK_CFGB);
		data &= (~0x300); /*[8]:first write enable (compress)  [9]:double write enable (uncompress)*/
		if (dw_mode == 0)
			data |= (0x1 << 8); /*enable first write*/
		else if (dw_mode & 0x10)
			data |= (0x1 << 9); /*double write only*/
		else
			data |= ((0x1 << 8)  |(0x1 << 9));
		WRITE_VREG(HEVC_DBLK_CFGB, data);
	}

	/* swap uv */
	if (pbi->is_used_v4l) {
		if ((v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21) ||
			(v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21M))
			data32 &= ~(1 << 8); /* NV21 */
		else
			data32 |= (1 << 8); /* NV12 */
	}

	/*
	*  [31:24] ar_fifo1_axi_thred
	*  [23:16] ar_fifo0_axi_thred
	*  [15:14] axi_linealign, 0-16bytes, 1-32bytes, 2-64bytes
	*  [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	*  [11:08] axi_lendian_C
	*  [07:04] axi_lendian_Y
	*  [3]     reserved
	*  [2]     clk_forceon
	*  [1]     dw_disable:disable double write output
	*  [0]     cm_disable:disable compress output
	*/
	WRITE_VREG(HEVC_SAO_CTRL1, data32);

	if (dw_mode & 0x10) {
		/* [23:22] dw_v1_ctrl
		 *[21:20] dw_v0_ctrl
		 *[19:18] dw_h1_ctrl
		 *[17:16] dw_h0_ctrl
		 */
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		/*set them all 0 for H265_NV21 (no down-scale)*/
		data32 &= ~(0xff << 16);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
	} else {
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T7)
			WRITE_VREG(HEVC_SAO_CTRL26, 0);

		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 &= (~(0xff << 16));
		if ((dw_mode & 0xf) == 8 ||
			(dw_mode & 0xf) == 9) {
			data32 |= (0xff << 16);
			WRITE_VREG(HEVC_SAO_CTRL26, 0xf);
		} else if ((dw_mode & 0xf) == 2 ||
			(dw_mode & 0xf) == 3)
			data32 |= (0xff << 16);
		else if ((dw_mode & 0xf) == 4)
			data32 |= (0x33 << 16);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
	}
#ifdef P010_ENABLE
	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3X) {
		data32 = READ_VREG(HEVC_SAO_CTRL3);
		if (is_dw_p010(pbi)) {
			WRITE_VREG_BITS(HEVC_SAO_CTRL8, 0x8, 24, 4);  /*[24:27] set 4'b1000, shift 10bit data to MSB*/
			data32 |= (1 << 1);
			WRITE_VREG(HEVC_SAO_CTRL3, data32);
		} else {
			data32 &= ~(1 << 1);
			WRITE_VREG(HEVC_SAO_CTRL3, data32);
		}
	}
#endif

#ifdef OW_TRIPLE_WRITE
	if (tw_mode) {
		data32 = READ_VREG(HEVC_SAO_CTRL31);
		data32 &= ~0xfff;
		if ((tw_mode == 2) || (tw_mode == 3)) {
			data32 |= ((0xf << 6) | 0xf);	//1:4
		} else if ((tw_mode == 4) || (tw_mode == 5)) {
			data32 |= ((0x3 << 6) | 0x3);	//1:2
		} else if ((tw_mode == 8) || (tw_mode == 9)) {
			data32 |= ((0x3f << 6) | 0x3f);
		}
		WRITE_VREG(HEVC_SAO_CTRL31, data32);

		data32 = READ_VREG(HEVC_SAO_CTRL32);
		data32 &= (~0xfff); /* clr endian, blkmod and align */
		data32 |= ((pbi->endian >> 12) & 0xff);
		data32 |= ((pbi->mem_map_mode & 0x3) << 8);
		/* Linear_LineAlignment 00:16byte 01:32byte 10:64byte */
		data32 |= (2 << 10);
		WRITE_VREG(HEVC_SAO_CTRL32, data32);


		data32 = READ_VREG(HEVC_SAO_CTRL3);
		data32 |= (1 << 2);
#ifdef P010_ENABLE
		if (is_tw_p010(pbi)) {
			WRITE_VREG_BITS(HEVC_SAO_CTRL8, 0x8, 28, 4);  /*[28:31] set 4'b1000, shift 10bit data to MSB*/
			data32 |= (1 << 3);
		} else {
			data32 &= ~(1 << 3);
		}
#endif
		WRITE_VREG(HEVC_SAO_CTRL3, data32);

		if (debug & VP9_DEBUG_REG) {
			vp9_print(pbi, VP9_DEBUG_REG,
				"%s, HEVC_SAO_CTRL3 0x%x HEVC_SAO_CTRL31 0x%x HEVC_SAO_CTRL32 0x%x\n",
				__func__, READ_VREG(HEVC_SAO_CTRL3), READ_VREG(HEVC_SAO_CTRL31), READ_VREG(HEVC_SAO_CTRL32));
		}
	}
#endif

	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x30);
	/* [5:4]    -- address_format 00:linear 01:32x32 10:64x32 */
	data32 |= (pbi->mem_map_mode << 4);
	data32 &= (~0xf);
	data32 |= (pbi->endian & 0xf);  /* valid only when double write only */

	/* swap uv */
	if (pbi->is_used_v4l) {
		if ((v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21) ||
			(v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21M))
			data32 |= (1 << 12); /* NV21 */
		else
			data32 &= ~(1 << 12); /* NV12 */
	}
	data32 &= (~(3 << 8));
	data32 |= (2 << 8);		/* line align with 64 for dw only */
	/*
	* [3:0]   little_endian
	* [5:4]   address_format 00:linear 01:32x32 10:64x32
	* [7:6]   reserved
	* [9:8]   Linear_LineAlignment 00:16byte 01:32byte 10:64byte
	* [11:10] reserved
	* [12]    CbCr_byte_swap
	* [31:13] reserved
	*/
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);
#endif
}

static void vp9_config_work_space_hw(struct VP9Decoder_s *pbi, u32 mask)
{
	struct BuffInfo_s *buf_spec = pbi->work_space_buf;
	unsigned int data32, data_tmp;
	int losless_comp_header_size, losless_comp_body_size;

	if (debug && pbi->init_flag == 0)
		vp9_print(pbi, 0, "%s w %d h %d %x %x %x %x %x %x %x %x %x %x %x %x\n",
			__func__,
			buf_spec->max_width,
			buf_spec->max_height,
			buf_spec->ipp.buf_start,
			buf_spec->start_adr,
			buf_spec->short_term_rps.buf_start,
			buf_spec->vps.buf_start,
			buf_spec->sps.buf_start,
			buf_spec->pps.buf_start,
			buf_spec->sao_up.buf_start,
			buf_spec->swap_buf.buf_start,
			buf_spec->swap_buf2.buf_start,
			buf_spec->scalelut.buf_start,
			buf_spec->dblk_para.buf_start,
			buf_spec->dblk_data.buf_start);

	if (mask & HW_MASK_FRONT) {
		if ((debug & VP9_DEBUG_SEND_PARAM_WITH_REG) == 0)
			WRITE_VREG(HEVC_RPM_BUFFER, (u32)pbi->rpm_phy_addr);

		WRITE_VREG(HEVC_SHORT_TERM_RPS,
			buf_spec->short_term_rps.buf_start);
		/*WRITE_VREG(HEVC_VPS_BUFFER, buf_spec->vps.buf_start);*/
		/*WRITE_VREG(HEVC_SPS_BUFFER, buf_spec->sps.buf_start);*/
		WRITE_VREG(HEVC_PPS_BUFFER, buf_spec->pps.buf_start);
		WRITE_VREG(HEVC_STREAM_SWAP_BUFFER,
			buf_spec->swap_buf.buf_start);
		WRITE_VREG(HEVC_STREAM_SWAP_BUFFER2,
			buf_spec->swap_buf2.buf_start);
		WRITE_VREG(LMEM_DUMP_ADR, (u32)pbi->lmem_phy_addr);

	}

	if ((mask & HW_MASK_BACK) == 0)
		return;

#ifdef LOSLESS_COMPRESS_MODE
	losless_comp_header_size =
		compute_losless_comp_header_size(pbi, pbi->init_pic_w,
		pbi->init_pic_h);
	losless_comp_body_size =
		compute_losless_comp_body_size(pbi, pbi->init_pic_w,
		pbi->init_pic_h, buf_alloc_depth == 10);
#endif
	WRITE_VREG(HEVCD_IPP_LINEBUFF_BASE,
		buf_spec->ipp.buf_start);
	//WRITE_VREG(HEVC_SAO_UP, buf_spec->sao_up.buf_start);
	//WRITE_VREG(HEVC_SCALELUT, buf_spec->scalelut.buf_start);
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
		/* cfg_addr_adp*/
		WRITE_VREG(HEVC_DBLK_CFGE, buf_spec->dblk_para.buf_start);
		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "Write HEVC_DBLK_CFGE\n");
	}
	/* cfg_p_addr */
	WRITE_VREG(HEVC_DBLK_CFG4, buf_spec->dblk_para.buf_start);

	/* cfg_d_addr */
	WRITE_VREG(HEVC_DBLK_CFG5, buf_spec->dblk_data.buf_start);

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
			/*
		* data32 = (READ_VREG(P_HEVC_DBLK_CFG3)>>8) & 0xff; // xio left offset, default is 0x40
		* data32 = data32 * 2;
		* data32 = (READ_VREG(P_HEVC_DBLK_CFG3)>>16) & 0xff; // adp left offset, default is 0x040
		* data32 = data32 * 2;
		*/
		if (buf_spec->max_width <= 4096 && buf_spec->max_height <= 2304)
			WRITE_VREG(HEVC_DBLK_CFG3, 0x404010); //default value
		else
			WRITE_VREG(HEVC_DBLK_CFG3, 0x808020); // make left storage 2 x 4k]
		vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
			"HEVC_DBLK_CFG3 = %x\n", READ_VREG(HEVC_DBLK_CFG3));
	}
#ifdef LOSLESS_COMPRESS_MODE
	if (pbi->mmu_enable) {
		/*bit[4] : paged_mem_mode*/
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (0x1 << 4));
		if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_SM1)
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, 0);
	} else {
		/*if (cur_pic_config->bit_depth == VPX_BITS_10)
		 *	WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL1, (0<<3));
		 */
		/*bit[3] smem mdoe*/
		/*else WRITE_VREG(P_HEVCD_MPP_DECOMP_CTL1, (1<<3));*/
		/*bit[3] smem mdoe*/
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL2,
			(losless_comp_body_size >> 5));
	}
	/*WRITE_VREG(HEVCD_MPP_DECOMP_CTL2,
		(losless_comp_body_size >> 5));*/
	/*WRITE_VREG(HEVCD_MPP_DECOMP_CTL3,
		(0xff<<20) | (0xff<<10) | 0xff);*/
	/*8-bit mode */
	WRITE_VREG(HEVC_CM_BODY_LENGTH, losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_OFFSET, losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_LENGTH, losless_comp_header_size);
#if 0
	if (get_double_write_mode(pbi) & 0x10)
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
#endif
#else
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
#endif

	if (pbi->mmu_enable) {
		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR, buf_spec->mmu_vbh.buf_start);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR, buf_spec->mmu_vbh.buf_start
				+ VBH_BUF_SIZE(buf_spec));
		/*data32 = READ_VREG(P_HEVC_SAO_CTRL9);*/
		/*data32 |= 0x1;*/
		/*WRITE_VREG(P_HEVC_SAO_CTRL9, data32);*/

		/* use HEVC_CM_HEADER_START_ADDR */
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 |= (1<<10);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
	}
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable) {
		data_tmp = READ_VREG(HEVC_SAO_CTRL9);
		data_tmp |= (1<<10);
		WRITE_VREG(HEVC_SAO_CTRL9, data_tmp);

		WRITE_VREG(HEVC_CM_BODY_LENGTH2, losless_comp_body_size);
		WRITE_VREG(HEVC_CM_HEADER_OFFSET2, losless_comp_body_size);
		WRITE_VREG(HEVC_CM_HEADER_LENGTH2, losless_comp_header_size);

		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR2, buf_spec->mmu_vbh_dw.buf_start);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR2, buf_spec->mmu_vbh_dw.buf_start
			+ DW_VBH_BUF_SIZE(buf_spec));

		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T5D) {
			if (get_double_write_mode(pbi) & 0x20) {
				WRITE_VREG(HEVC_DW_VH0_ADDDR,
					buf_spec->mmu_vbh_dw.buf_start + DW_VBH_BUF_SIZE(buf_spec) * 2);
				WRITE_VREG(HEVC_DW_VH1_ADDDR,
					buf_spec->mmu_vbh_dw.buf_start + DW_VBH_BUF_SIZE(buf_spec) * 3);
			}
		}
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		/* use HEVC_CM_HEADER_START_ADDR */
		data32 |= (1<<15);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
	}
#endif

	/* config mpred axi burst threshold */
	WRITE_VREG(HEVC_MPRED_CTRL3, 0x24122412);

#ifdef CO_MV_COMPRESS
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T7) {
		data32 = READ_VREG(HEVC_MPRED_CTRL4);
		data32 |=  (1 << 1);
		WRITE_VREG(HEVC_MPRED_CTRL4, data32);
	}
#endif

	WRITE_VREG(VP9_SEG_MAP_BUFFER, buf_spec->seg_map.buf_start);

	WRITE_VREG(LMEM_DUMP_ADR, (u32)pbi->lmem_phy_addr);

	WRITE_VREG(VP9_PROB_SWAP_BUFFER, pbi->prob_buffer_phy_addr);
	WRITE_VREG(VP9_COUNT_SWAP_BUFFER, pbi->count_buffer_phy_addr);
	if (pbi->mmu_enable) {
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A)
			WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR, pbi->frame_mmu_map_phy_addr);
		else
			WRITE_VREG(VP9_MMU_MAP_BUFFER, pbi->frame_mmu_map_phy_addr);
	}
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable) {
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T5D) {
			WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL2, pbi->frame_mmu_dw_map_phy_addr);
			//WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR2, pbi->frame_mmu_dw_map_phy_addr);
		} else {
			WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR2, pbi->frame_mmu_dw_map_phy_addr);
		}
		WRITE_VREG(HEVC_SAO_Y_START_ADDR, 0);
		WRITE_VREG(HEVC_SAO_C_START_ADDR, 0);
#ifdef VP9_10B_HED_FB1 //pyx set
		WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR2, FB_FRAME_MMU_MAP_ADDR);
	#ifdef VP9_10B_HED_SAME_FB
		WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR2, FB_FRAME_MMU_MAP_ADDR);
	#endif
#endif
	}
#endif
}

#ifdef VP9_LPF_LVL_UPDATE

static int vp9_clamp(int value, int low, int high)
{
	return value < low ? low : (value > high ? high : value);
}

int segfeature_active(struct segmentation *seg,
			int segment_id,
			enum SEG_LVL_FEATURES feature_id) {
	return seg->enabled &&
		(seg->feature_mask[segment_id] & (1 << feature_id));
}

int get_segdata(struct segmentation *seg, int segment_id,
				enum SEG_LVL_FEATURES feature_id) {
	return seg->feature_data[segment_id][feature_id];
}

static void vp9_update_sharpness(struct loop_filter_info_n *lfi,
					int sharpness_lvl)
{
	int lvl;
	/*For each possible value for the loop filter fill out limits*/
	for (lvl = 0; lvl <= MAX_LOOP_FILTER; lvl++) {
		/*Set loop filter parameters that control sharpness.*/
		int block_inside_limit = lvl >> ((sharpness_lvl > 0) +
					(sharpness_lvl > 4));

		if (sharpness_lvl > 0) {
			if (block_inside_limit > (9 - sharpness_lvl))
				block_inside_limit = (9 - sharpness_lvl);
		}

		if (block_inside_limit < 1)
			block_inside_limit = 1;

		lfi->lfthr[lvl].lim = (uint8_t)block_inside_limit;
		lfi->lfthr[lvl].mblim = (uint8_t)(2 * (lvl + 2) +
				block_inside_limit);
	}
}

/*instantiate this function once when decode is started*/
void vp9_loop_filter_init(struct VP9Decoder_s *pbi)
{
	struct loop_filter_info_n *lfi = pbi->lfi;
	struct loopfilter *lf = pbi->lf;
	struct segmentation *seg_4lf = pbi->seg_4lf;
	int i;
	unsigned int data32;

	memset(lfi, 0, sizeof(struct loop_filter_info_n));
	memset(lf, 0, sizeof(struct loopfilter));
	memset(seg_4lf, 0, sizeof(struct segmentation));
	lf->sharpness_level = 0; /*init to 0 */
	/*init limits for given sharpness*/
	vp9_update_sharpness(lfi, lf->sharpness_level);
	lf->last_sharpness_level = lf->sharpness_level;
	/*init hev threshold const vectors (actually no use)
	 *for (i = 0; i <= MAX_LOOP_FILTER; i++)
	 *	lfi->lfthr[i].hev_thr = (uint8_t)(i >> 4);
	 */

	/*Write to register*/
	for (i = 0; i < 32; i++) {
		unsigned int thr;

		thr = ((lfi->lfthr[i * 2 + 1].lim & 0x3f)<<8) |
			(lfi->lfthr[i * 2 + 1].mblim & 0xff);
		thr = (thr<<16) | ((lfi->lfthr[i*2].lim & 0x3f)<<8) |
			(lfi->lfthr[i * 2].mblim & 0xff);
		WRITE_VREG(HEVC_DBLK_CFG9, thr);
		if (pbi->front_back_mode == 1)
			WRITE_VREG(HEVC_DBLK_CFG9_DBE1, thr); //pyx ffff
	}

	/*video format is VP9*/
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
		data32 = (0x3 << 14) | // (dw fifo thres r and b)
		(0x3 << 12) | // (dw fifo thres r or b)
		(0x3 << 10) | // (dw fifo thres not r/b)
		(0x3 << 8) | // 1st/2nd write both enable
		(0x1 << 0); // vp9 video format
		if (get_double_write_mode(pbi) == 0x10)
				data32 &= (~0x100);
	} else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
		data32 = (0x57 << 8) |  /*1st/2nd write both enable*/
			(0x1  << 0); /*vp9 video format*/
		if (get_double_write_mode(pbi) == 0x10)
				data32 &= (~0x100);
	} else
		data32 = 0x40400001;

	WRITE_VREG(HEVC_DBLK_CFGB, data32);
	if (pbi->front_back_mode == 1)
		WRITE_VREG(HEVC_DBLK_CFGB_DBE1, data32);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "[DBLK DEBUG] CFGB : 0x%x\n", data32);
}
	/* perform this function per frame*/
void vp9_loop_filter_frame_init(struct VP9Decoder_s *pbi, struct segmentation *seg,
		struct loop_filter_info_n *lfi, struct loopfilter *lf,
		int default_filt_lvl) {
	int i;
	int seg_id;
	/*n_shift is the multiplier for lf_deltas
	 *the multiplier is 1 for when filter_lvl is between 0 and 31;
	 *2 when filter_lvl is between 32 and 63
	 */
	const int scale = 1 << (default_filt_lvl >> 5);

	/*update limits if sharpness has changed*/
	if (lf->last_sharpness_level != lf->sharpness_level) {
		vp9_update_sharpness(lfi, lf->sharpness_level);
		lf->last_sharpness_level = lf->sharpness_level;

	/*Write to register*/
	for (i = 0; i < 32; i++) {
		unsigned int thr;

		thr = ((lfi->lfthr[i * 2 + 1].lim & 0x3f) << 8)
			| (lfi->lfthr[i * 2 + 1].mblim & 0xff);
		thr = (thr << 16) | ((lfi->lfthr[i * 2].lim & 0x3f) << 8)
			| (lfi->lfthr[i * 2].mblim & 0xff);
		WRITE_VREG(HEVC_DBLK_CFG9, thr);
		}
	}

	for (seg_id = 0; seg_id < MAX_SEGMENTS; seg_id++) {/*MAX_SEGMENTS = 8*/
		int lvl_seg = default_filt_lvl;

		if (segfeature_active(seg, seg_id, SEG_LVL_ALT_LF)) {
			const int data = get_segdata(seg, seg_id,
						SEG_LVL_ALT_LF);
			lvl_seg = vp9_clamp(seg->abs_delta == SEGMENT_ABSDATA ?
				data : default_filt_lvl + data,
				0, MAX_LOOP_FILTER);
#ifdef DBG_LF_PRINT
	pr_info("segfeature_active!!!seg_id=%d,lvl_seg=%d\n", seg_id, lvl_seg);
#endif
	}

	if (!lf->mode_ref_delta_enabled) {
		/*we could get rid of this if we assume that deltas are set to
		 *zero when not in use; encoder always uses deltas
		 */
		memset(lfi->lvl[seg_id], lvl_seg, sizeof(lfi->lvl[seg_id]));
	} else {
		int ref, mode;
		const int intra_lvl = lvl_seg +	lf->ref_deltas[INTRA_FRAME]
					* scale;
#ifdef DBG_LF_PRINT
	pr_info("LF_PRINT:vp9_loop_filter_frame_init,seg_id=%d\n", seg_id);
	pr_info("ref_deltas[INTRA_FRAME]=%d\n", lf->ref_deltas[INTRA_FRAME]);
#endif
		lfi->lvl[seg_id][INTRA_FRAME][0] =
				vp9_clamp(intra_lvl, 0, MAX_LOOP_FILTER);

		for (ref = LAST_FRAME; ref < MAX_REF_FRAMES; ++ref) {
			/* LAST_FRAME = 1, MAX_REF_FRAMES = 4*/
			for (mode = 0; mode < MAX_MODE_LF_DELTAS; ++mode) {
				/*MAX_MODE_LF_DELTAS = 2*/
				const int inter_lvl =
					lvl_seg + lf->ref_deltas[ref] * scale
					+ lf->mode_deltas[mode] * scale;
#ifdef DBG_LF_PRINT
#endif
				lfi->lvl[seg_id][ref][mode] =
					vp9_clamp(inter_lvl, 0,
					MAX_LOOP_FILTER);
				}
			}
		}
	}

#ifdef DBG_LF_PRINT
	/*print out thr/lvl table per frame*/
	for (i = 0; i <= MAX_LOOP_FILTER; i++) {
		pr_info("LF_PRINT:(%d)thr=%d,blim=%d,lim=%d\n",
			i, lfi->lfthr[i].hev_thr, lfi->lfthr[i].mblim,
			lfi->lfthr[i].lim);
	}
	for (seg_id = 0; seg_id < MAX_SEGMENTS; seg_id++) {
		pr_info("LF_PRINT:lvl(seg_id=%d)(mode=0,%d,%d,%d,%d)\n",
			seg_id, lfi->lvl[seg_id][0][0],
			lfi->lvl[seg_id][1][0], lfi->lvl[seg_id][2][0],
			lfi->lvl[seg_id][3][0]);
		pr_info("i(mode=1,%d,%d,%d,%d)\n", lfi->lvl[seg_id][0][1],
			lfi->lvl[seg_id][1][1], lfi->lvl[seg_id][2][1],
			lfi->lvl[seg_id][3][1]);
	}
#endif

	/*Write to register */
	for (i = 0; i < 16; i++) {
		unsigned int level;

		level = ((lfi->lvl[i >> 1][3][i & 1] & 0x3f) << 24) |
			((lfi->lvl[i >> 1][2][i & 1] & 0x3f) << 16) |
			((lfi->lvl[i >> 1][1][i & 1] & 0x3f) << 8) |
			(lfi->lvl[i >> 1][0][i & 1] & 0x3f);
		if (!default_filt_lvl)
			level = 0;
		WRITE_VREG(HEVC_DBLK_CFGA, level);
	}
}

void vp9_loop_filter_frame_init_fb(struct VP9Decoder_s *pbi, struct segmentation *seg,
		struct loop_filter_info_n *lfi, struct loopfilter *lf,
		int default_filt_lvl) {
	int i;
	int seg_id;
	/*n_shift is the multiplier for lf_deltas
	 *the multiplier is 1 for when filter_lvl is between 0 and 31;
	 *2 when filter_lvl is between 32 and 63
	 */
	const int scale = 1 << (default_filt_lvl >> 5);

	/*update limits if sharpness has changed*/
	if (lf->last_sharpness_level != lf->sharpness_level) {
		vp9_update_sharpness(lfi, lf->sharpness_level);
		lf->last_sharpness_level = lf->sharpness_level;

	/*Write to register*/
		for (i = 0; i < 32; i++) {
			unsigned int thr;

			thr = ((lfi->lfthr[i * 2 + 1].lim & 0x3f) << 8)
				| (lfi->lfthr[i * 2 + 1].mblim & 0xff);
			thr = (thr << 16) | ((lfi->lfthr[i * 2].lim & 0x3f) << 8)
				| (lfi->lfthr[i * 2].mblim & 0xff);
			WRITE_BACK_32(pbi, HEVC_DBLK_CFG9, thr);
		}
	}

	for (seg_id = 0; seg_id < MAX_SEGMENTS; seg_id++) {/*MAX_SEGMENTS = 8*/
		int lvl_seg = default_filt_lvl;

		if (segfeature_active(seg, seg_id, SEG_LVL_ALT_LF)) {
			const int data = get_segdata(seg, seg_id,
						SEG_LVL_ALT_LF);
			lvl_seg = vp9_clamp(seg->abs_delta == SEGMENT_ABSDATA ?
				data : default_filt_lvl + data,
				0, MAX_LOOP_FILTER);
#ifdef DBG_LF_PRINT
	pr_info("segfeature_active!!!seg_id=%d,lvl_seg=%d\n", seg_id, lvl_seg);
#endif
	}

	if (!lf->mode_ref_delta_enabled) {
		/*we could get rid of this if we assume that deltas are set to
		 *zero when not in use; encoder always uses deltas
		 */
		memset(lfi->lvl[seg_id], lvl_seg, sizeof(lfi->lvl[seg_id]));
	} else {
		int ref, mode;
		const int intra_lvl = lvl_seg +	lf->ref_deltas[INTRA_FRAME]
					* scale;
#ifdef DBG_LF_PRINT
	pr_info("LF_PRINT:vp9_loop_filter_frame_init,seg_id=%d\n", seg_id);
	pr_info("ref_deltas[INTRA_FRAME]=%d\n", lf->ref_deltas[INTRA_FRAME]);
#endif
		lfi->lvl[seg_id][INTRA_FRAME][0] =
				vp9_clamp(intra_lvl, 0, MAX_LOOP_FILTER);

		for (ref = LAST_FRAME; ref < MAX_REF_FRAMES; ++ref) {
			/* LAST_FRAME = 1, MAX_REF_FRAMES = 4*/
			for (mode = 0; mode < MAX_MODE_LF_DELTAS; ++mode) {
				/*MAX_MODE_LF_DELTAS = 2*/
				const int inter_lvl =
					lvl_seg + lf->ref_deltas[ref] * scale
					+ lf->mode_deltas[mode] * scale;
#ifdef DBG_LF_PRINT
#endif
				lfi->lvl[seg_id][ref][mode] =
					vp9_clamp(inter_lvl, 0,
					MAX_LOOP_FILTER);
				}
			}
		}
	}

#ifdef DBG_LF_PRINT
	/*print out thr/lvl table per frame*/
	for (i = 0; i <= MAX_LOOP_FILTER; i++) {
		pr_info("LF_PRINT:(%d)thr=%d,blim=%d,lim=%d\n",
			i, lfi->lfthr[i].hev_thr, lfi->lfthr[i].mblim,
			lfi->lfthr[i].lim);
	}
	for (seg_id = 0; seg_id < MAX_SEGMENTS; seg_id++) {
		pr_info("LF_PRINT:lvl(seg_id=%d)(mode=0,%d,%d,%d,%d)\n",
			seg_id, lfi->lvl[seg_id][0][0],
			lfi->lvl[seg_id][1][0], lfi->lvl[seg_id][2][0],
			lfi->lvl[seg_id][3][0]);
		pr_info("i(mode=1,%d,%d,%d,%d)\n", lfi->lvl[seg_id][0][1],
			lfi->lvl[seg_id][1][1], lfi->lvl[seg_id][2][1],
			lfi->lvl[seg_id][3][1]);
	}
#endif

	/*Write to register */
	for (i = 0; i < 16; i++) {
		unsigned int level;

		level = ((lfi->lvl[i >> 1][3][i & 1] & 0x3f) << 24) |
			((lfi->lvl[i >> 1][2][i & 1] & 0x3f) << 16) |
			((lfi->lvl[i >> 1][1][i & 1] & 0x3f) << 8) |
			(lfi->lvl[i >> 1][0][i & 1] & 0x3f);
		if (!default_filt_lvl)
			level = 0;
		WRITE_BACK_32(pbi, HEVC_DBLK_CFGA, level);
	}
}
/* VP9_LPF_LVL_UPDATE */
#endif

static void vp9_init_decoder_hw(struct VP9Decoder_s *pbi, u32 mask)
{
	int i;
#if 0
	const unsigned short parser_cmd[PARSER_CMD_NUMBER] = {
		0x0401, 0x8401, 0x0800, 0x0402, 0x9002, 0x1423,
		0x8CC3, 0x1423, 0x8804, 0x9825, 0x0800, 0x04FE,
		0x8406, 0x8411, 0x1800, 0x8408, 0x8409, 0x8C2A,
		0x9C2B, 0x1C00, 0x840F, 0x8407, 0x8000, 0x8408,
		0x2000, 0xA800, 0x8410, 0x04DE, 0x840C, 0x840D,
		0xAC00, 0xA000, 0x08C0, 0x08E0, 0xA40E, 0xFC00,
		0x7C00
	};
#endif
#if 0
	if (get_cpu_major_id() >= MESON_CPU_MAJOR_ID_G12A) {
		/* Set MCR fetch priorities*/
		data32 = 0x1 | (0x1 << 2) | (0x1 <<3) |
			(24 << 4) | (32 << 11) | (24 << 18) | (32 << 25);
		WRITE_VREG(HEVCD_MPP_DECOMP_AXIURG_CTL, data32);
	}
#endif
	/*if (debug & VP9_DEBUG_BUFMGR_MORE)
		pr_info("%s\n", __func__);*/
	if (mask & HW_MASK_FRONT) {
		if (!efficiency_mode) {
				unsigned int data32;
			data32 = READ_VREG(HEVC_PARSER_INT_CONTROL);
#if 1
			/* set bit 31~29 to 3 if HEVC_STREAM_FIFO_CTL[29] is 1 */
			data32 &= ~(7 << 29);
			data32 |= (3 << 29);
#endif
			data32 = data32 |
			(1 << 24) |/*stream_buffer_empty_int_amrisc_enable*/
			(1 << 22) |/*stream_fifo_empty_int_amrisc_enable*/
			(1 << 7) |/*dec_done_int_cpu_enable*/
			(1 << 4) |/*startcode_found_int_cpu_enable*/
			(0 << 3) |/*startcode_found_int_amrisc_enable*/
			(1 << 0)    /*parser_int_enable*/
			;
#ifdef SUPPORT_FB_DECODING
#ifndef FB_DECODING_TEST_SCHEDULE
			/*fed_fb_slice_done_int_cpu_enable*/
			if (pbi->used_stage_buf_num > 0)
				data32 |= (1 << 10);
#endif
#endif
			WRITE_VREG(HEVC_PARSER_INT_CONTROL, data32);

			data32 = READ_VREG(HEVC_SHIFT_STATUS);
			data32 = data32 |
			(0 << 1) |/*emulation_check_off VP9
				do not have emulation*/
			(1 << 0)/*startcode_check_on*/
			;
			WRITE_VREG(HEVC_SHIFT_STATUS, data32);

			WRITE_VREG(HEVC_CABAC_CONTROL,
				(1 << 0)/*cabac_enable*/
			);

			WRITE_VREG(HEVC_PARSER_CORE_CONTROL,
				(1 << 0)/* hevc_parser_core_clk_en*/
			);
#ifdef ENABLE_SWAP_TEST
			WRITE_VREG(HEVC_STREAM_SWAP_TEST, 100);
#else
			WRITE_VREG(HEVC_STREAM_SWAP_TEST, 0);
#endif
		}
		WRITE_VREG(HEVC_SHIFT_CONTROL,
		(0 << 14) | /*disable_start_code_protect*/
		(1 << 10) | /*length_zero_startcode_en for VP9*/
		(1 << 9) | /*length_valid_startcode_en for VP9*/
		(3 << 6) | /*sft_valid_wr_position*/
		(2 << 4) | /*emulate_code_length_sub_1*/
		(3 << 1) | /*start_code_length_sub_1
		VP9 use 0x00000001 as startcode (4 Bytes)*/
		(1 << 0)   /*stream_shift_enable*/
		);
		WRITE_VREG(HEVC_DEC_STATUS_REG, 0);

	}

	if (mask & HW_MASK_BACK) {
		/*Initial IQIT_SCALELUT memory
		-- just to avoid X in simulation*/
		if (is_rdma_enable()) {
			WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) & (~(1<<0))));
			rdma_back_end_work(pbi->rdma_phy_adr, RDMA_SIZE);
		} else {
			if (efficiency_mode) {
				WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) | (1<<0)));
			} else {
				WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) & (~(1<<0))));
				WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR, 0);
				for (i = 0; i < 1024; i++)
					WRITE_VREG(HEVC_IQIT_SCALELUT_DATA, 0);
			}
		}
	}

	if (mask & HW_MASK_FRONT) {
		u32 decode_mode;
#ifdef MULTI_INSTANCE_SUPPORT
		if (!pbi->m_ins_flag) {
			if (pbi->low_latency_flag)
				decode_mode = DECODE_MODE_SINGLE_LOW_LATENCY;
			else
				decode_mode = DECODE_MODE_SINGLE;
		} else if (vdec_frame_based(hw_to_vdec(pbi)))
			decode_mode = pbi->no_head ?
				DECODE_MODE_MULTI_FRAMEBASE_NOHEAD :
				DECODE_MODE_MULTI_FRAMEBASE;
		else
			decode_mode = DECODE_MODE_MULTI_STREAMBASE;
#ifdef SUPPORT_FB_DECODING
#ifndef FB_DECODING_TEST_SCHEDULE
		if (pbi->used_stage_buf_num > 0)
			decode_mode |= (0x01 << 24);
#endif
#endif
		WRITE_VREG(DECODE_MODE, decode_mode);
		WRITE_VREG(HEVC_DECODE_SIZE, 0);
		WRITE_VREG(HEVC_DECODE_COUNT, 0);
#else
	WRITE_VREG(DECODE_MODE, DECODE_MODE_SINGLE);
	WRITE_VREG(HEVC_DECODE_PIC_BEGIN_REG, 0);
	WRITE_VREG(HEVC_DECODE_PIC_NUM_REG, 0x7fffffff); /*to remove*/
#endif

#if 0
	/*Send parser_cmd*/
	WRITE_VREG(HEVC_PARSER_CMD_WRITE, (1 << 16) | (0 << 0));
	for (i = 0; i < PARSER_CMD_NUMBER; i++)
		WRITE_VREG(HEVC_PARSER_CMD_WRITE, parser_cmd[i]);
	WRITE_VREG(HEVC_PARSER_CMD_SKIP_0, PARSER_CMD_SKIP_CFG_0);
	WRITE_VREG(HEVC_PARSER_CMD_SKIP_1, PARSER_CMD_SKIP_CFG_1);
	WRITE_VREG(HEVC_PARSER_CMD_SKIP_2, PARSER_CMD_SKIP_CFG_2);
#endif
		if (!efficiency_mode)
		WRITE_VREG(HEVC_PARSER_IF_CONTROL,
			/*  (1 << 8) |*/ /*sao_sw_pred_enable*/
			(1 << 5) | /*parser_sao_if_en*/
			(1 << 2) | /*parser_mpred_if_en*/
			(1 << 0) /*parser_scaler_if_en*/
		);
	}

	if (mask & HW_MASK_BACK) {
		if (!efficiency_mode) {
			/*Changed to Start MPRED in microcode*/
			/*
			pr_info("[test.c] Start MPRED\n");
			WRITE_VREG(HEVC_MPRED_INT_STATUS,
			(1<<31)
			);
			*/
			WRITE_VREG(HEVCD_IPP_TOP_CNTL,
				(0 << 1) | /*enable ipp*/
				(1 << 0)   /*software reset ipp and mpp*/
			);
			WRITE_VREG(HEVCD_IPP_TOP_CNTL,
				(1 << 1) | /*enable ipp*/
				(0 << 0)   /*software reset ipp and mpp*/
			);
		}
		if (get_double_write_mode(pbi) & 0x10) {
			if (is_dw_p010(pbi)) {
				/* Enable P010 reference read mode for MC*/
				WRITE_VREG(HEVCD_MPP_DECOMP_CTL1,
				(0x1 << 31) | (1 << 24) | (((pbi->endian >> 12) & 0xff) << 16));
			} else {
				/* Enable NV21 reference read mode for MC*/
				WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
			}
		}

		/*Initialize mcrcc and decomp perf counters*/
		if (mcrcc_cache_alg_flag &&
			pbi->init_flag == 0) {
			mcrcc_perfcount_reset(pbi);
			decomp_perfcount_reset(pbi);
		}
	}
	return;
}

#ifdef CONFIG_HEVC_CLK_FORCED_ON
static void config_vp9_clk_forced_on(void)
{
	unsigned int rdata32;
	/*IQIT*/
	rdata32 = READ_VREG(HEVC_IQIT_CLK_RST_CTRL);
	WRITE_VREG(HEVC_IQIT_CLK_RST_CTRL, rdata32 | (0x1 << 2));

	/* DBLK*/
	rdata32 = READ_VREG(HEVC_DBLK_CFG0);
	WRITE_VREG(HEVC_DBLK_CFG0, rdata32 | (0x1 << 2));

	/* SAO*/
	rdata32 = READ_VREG(HEVC_SAO_CTRL1);
	WRITE_VREG(HEVC_SAO_CTRL1, rdata32 | (0x1 << 2));

	/*MPRED*/
	rdata32 = READ_VREG(HEVC_MPRED_CTRL1);
	WRITE_VREG(HEVC_MPRED_CTRL1, rdata32 | (0x1 << 24));

	/* PARSER*/
	rdata32 = READ_VREG(HEVC_STREAM_CONTROL);
	WRITE_VREG(HEVC_STREAM_CONTROL, rdata32 | (0x1 << 15));
	rdata32 = READ_VREG(HEVC_SHIFT_CONTROL);
	WRITE_VREG(HEVC_SHIFT_CONTROL, rdata32 | (0x1 << 15));
	rdata32 = READ_VREG(HEVC_CABAC_CONTROL);
	WRITE_VREG(HEVC_CABAC_CONTROL, rdata32 | (0x1 << 13));
	rdata32 = READ_VREG(HEVC_PARSER_CORE_CONTROL);
	WRITE_VREG(HEVC_PARSER_CORE_CONTROL, rdata32 | (0x1 << 15));
	rdata32 = READ_VREG(HEVC_PARSER_INT_CONTROL);
	WRITE_VREG(HEVC_PARSER_INT_CONTROL, rdata32 | (0x1 << 15));
	rdata32 = READ_VREG(HEVC_PARSER_IF_CONTROL);
	WRITE_VREG(HEVC_PARSER_IF_CONTROL,
			rdata32 | (0x1 << 6) | (0x1 << 3) | (0x1 << 1));

	/*IPP*/
	rdata32 = READ_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG);
	WRITE_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG, rdata32 | 0xffffffff);

	/* MCRCC*/
	rdata32 = READ_VREG(HEVCD_MCRCC_CTL1);
	WRITE_VREG(HEVCD_MCRCC_CTL1, rdata32 | (0x1 << 3));
}
#endif

#ifdef MCRCC_ENABLE
static void dump_hit_rate(struct VP9Decoder_s *pbi)
{
	if (debug & VP9_DEBUG_CACHE_HIT_RATE) {
		mcrcc_get_hitrate(pbi, pbi->m_ins_flag);
		decomp_get_hitrate(pbi);
		decomp_get_comprate(pbi);
	}
}

static void  config_mcrcc_axi_hw(struct VP9Decoder_s *pbi)
{
	unsigned int rdata32;
	unsigned short is_inter;
	/*pr_info("Entered config_mcrcc_axi_hw...\n");*/
	WRITE_VREG(HEVCD_MCRCC_CTL1, 0x2);/* reset mcrcc*/
	is_inter = ((pbi->common.frame_type != KEY_FRAME) &&
			(!pbi->common.intra_only)) ? 1 : 0;
	if (!is_inter) { /* I-PIC*/
		/*remove reset -- disables clock*/
		WRITE_VREG(HEVCD_MCRCC_CTL1, 0x0);
		return;
	}

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
		mcrcc_get_hitrate(pbi, pbi->m_ins_flag);
		decomp_get_hitrate(pbi);
		decomp_get_comprate(pbi);
	}

	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(0 << 8) | (1 << 1) | 0);
	rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	rdata32 = rdata32 & 0xffff;
	rdata32 = rdata32 | (rdata32 << 16);
	WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);
	/*Programme canvas1 */
	rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	rdata32 = rdata32 & 0xffff;
	rdata32 = rdata32 | (rdata32 << 16);
	WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32);
	/*enable mcrcc progressive-mode*/
	WRITE_VREG(HEVCD_MCRCC_CTL1, 0xff0);
}

static void  config_mcrcc_axi_hw_fb(struct VP9Decoder_s *pbi)
{
	u32 curr_picnum = -1;
	u32 lastref_picnum = -1;
	u32 goldenref_picnum = -1;
	u32 altref_picnum = -1;

	u32 lastref_delta_picnum;
	u32 goldenref_delta_picnum;
	u32 altref_delta_picnum;

	u32 rdata32;

	u32 lastcanvas;
	u32 goldencanvas;
	u32 altrefcanvas;

	u16 is_inter;
	u16 lastref_inref;
	u16 goldenref_inref;
	u16 altref_inref;

	u32 refcanvas_array[3], utmp;
	int deltapicnum_array[3], tmp;

	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config
		= &cm->cur_frame->buf;
	curr_picnum = cur_pic_config->decode_idx;
	if (cm->frame_refs[0].buf)
		lastref_picnum = cm->frame_refs[0].buf->decode_idx;
	if (cm->frame_refs[1].buf)
		goldenref_picnum = cm->frame_refs[1].buf->decode_idx;
	if (cm->frame_refs[2].buf)
		altref_picnum = cm->frame_refs[2].buf->decode_idx;

	lastref_delta_picnum = (lastref_picnum >= curr_picnum) ?
		(lastref_picnum - curr_picnum) : (curr_picnum - lastref_picnum);
	goldenref_delta_picnum = (goldenref_picnum >= curr_picnum) ?
		(goldenref_picnum - curr_picnum) :
		(curr_picnum - goldenref_picnum);
	altref_delta_picnum =
		(altref_picnum >= curr_picnum) ?
		(altref_picnum - curr_picnum) : (curr_picnum - altref_picnum);

	lastref_inref = (cm->frame_refs[0].idx != INVALID_IDX) ? 1 : 0;
	goldenref_inref = (cm->frame_refs[1].idx != INVALID_IDX) ? 1 : 0;
	altref_inref = (cm->frame_refs[2].idx != INVALID_IDX) ? 1 : 0;

	vp9_print(pbi, VP9_DEBUG_CACHE, "%s--0--lastref_inref:%d goldenref_inref:%d altref_inref:%d\n",
		__func__, lastref_inref, goldenref_inref, altref_inref);

	WRITE_BACK_8(pbi, HEVCD_MCRCC_CTL1, 0x2); /* reset mcrcc */


	is_inter = ((pbi->common.frame_type != KEY_FRAME)
		&& (!pbi->common.intra_only)) ? 1 : 0;

	if (!is_inter) { /* I-PIC */
		/* remove reset -- disables clock */
		WRITE_BACK_8(pbi, HEVCD_MCRCC_CTL1, 0x0);
		return;
	}

	if (!pbi->m_ins_flag)
		dump_hit_rate(pbi);

	WRITE_BACK_8(pbi, HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (1<<1) | 0);


	lastcanvas = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	goldencanvas = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	altrefcanvas = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);

	vp9_print(pbi, VP9_DEBUG_CACHE, "[test.c] lastref_canv:%x goldenref_canv:%x altref_canv:%x\n",
		lastcanvas, goldencanvas, altrefcanvas);

	altref_inref = ((altref_inref == 1) &&
			(altrefcanvas != (goldenref_inref
			? goldencanvas : 0xffffffff)) &&
			(altrefcanvas != (lastref_inref ?
			lastcanvas : 0xffffffff))) ? 1 : 0;
	goldenref_inref = ((goldenref_inref == 1) &&
		(goldencanvas != (lastref_inref ?
		lastcanvas : 0xffffffff))) ? 1 : 0;
	vp9_print(pbi, VP9_DEBUG_CACHE, "[test.c]--1--lastref_inref:%d goldenref_inref:%d altref_inref:%d\n",
		lastref_inref, goldenref_inref, altref_inref);

	altref_delta_picnum = altref_inref ? altref_delta_picnum : 0x7fffffff;
	goldenref_delta_picnum = goldenref_inref ?
		goldenref_delta_picnum : 0x7fffffff;
	lastref_delta_picnum = lastref_inref ?
		lastref_delta_picnum : 0x7fffffff;
	vp9_print(pbi, VP9_DEBUG_CACHE, "[test.c]--1--lastref_delta_picnum:%d goldenref_delta_picnum:%d altref_delta_picnum:%d\n",
		lastref_delta_picnum, goldenref_delta_picnum,
		altref_delta_picnum);
	/*ARRAY SORT HERE DELTA/CANVAS ARRAY SORT -- use DELTA*/

	refcanvas_array[0] = lastcanvas;
	refcanvas_array[1] = goldencanvas;
	refcanvas_array[2] = altrefcanvas;

	deltapicnum_array[0] = lastref_delta_picnum;
	deltapicnum_array[1] = goldenref_delta_picnum;
	deltapicnum_array[2] = altref_delta_picnum;

	/* sort0 : 2-to-1 */
	if (deltapicnum_array[2] < deltapicnum_array[1]) {
		utmp = refcanvas_array[2];
		refcanvas_array[2] = refcanvas_array[1];
		refcanvas_array[1] = utmp;
		tmp = deltapicnum_array[2];
		deltapicnum_array[2] = deltapicnum_array[1];
		deltapicnum_array[1] = tmp;
	}
	/* sort1 : 1-to-0 */
	if (deltapicnum_array[1] < deltapicnum_array[0]) {
		utmp = refcanvas_array[1];
		refcanvas_array[1] = refcanvas_array[0];
		refcanvas_array[0] = utmp;
		tmp = deltapicnum_array[1];
		deltapicnum_array[1] = deltapicnum_array[0];
		deltapicnum_array[0] = tmp;
	}
	/* sort2 : 2-to-1 */
	if (deltapicnum_array[2] < deltapicnum_array[1]) {
		utmp = refcanvas_array[2];  refcanvas_array[2] =
			refcanvas_array[1]; refcanvas_array[1] =  utmp;
		tmp  = deltapicnum_array[2]; deltapicnum_array[2] =
			deltapicnum_array[1]; deltapicnum_array[1] = tmp;
	}
	if (mcrcc_cache_alg_flag ==
		THODIYIL_MCRCC_CANVAS_ALGX) { /*09/15/2017*/
		/* lowest delta_picnum */
		rdata32 = refcanvas_array[0];
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_BACK_32(pbi, HEVCD_MCRCC_CTL2, rdata32);

		/* 2nd-lowest delta_picnum */
		rdata32 = refcanvas_array[1];
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_BACK_32(pbi, HEVCD_MCRCC_CTL3, rdata32);
	} else {
		/* previous version -- LAST/GOLDEN ALWAYS -- before 09/13/2017*/
		WRITE_BACK_8(pbi, HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(0 << 8) | (1<<1) | 0);
		//rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		//rdata32 = rdata32 & 0xffff;
		//rdata32 = rdata32 | (rdata32 << 16);
		READ_INS_WRITE(pbi, HEVCD_MPP_ANC_CANVAS_DATA_ADDR, HEVCD_MCRCC_CTL2, 0, 16, 16);

		/* Programme canvas1 */
		//rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		//rdata32 = rdata32 & 0xffff;
		//rdata32 = rdata32 | (rdata32 << 16);
		//WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32);
		READ_INS_WRITE(pbi, HEVCD_MPP_ANC_CANVAS_DATA_ADDR, HEVCD_MCRCC_CTL3, 0, 16, 16);

	}

	WRITE_BACK_16(pbi, HEVCD_MCRCC_CTL1, 0, 0xff0); /* enable mcrcc progressive-mode */

	return;
}

static void  config_mcrcc_axi_hw_new(struct VP9Decoder_s *pbi)
{
	u32 curr_picnum = -1;
	u32 lastref_picnum = -1;
	u32 goldenref_picnum = -1;
	u32 altref_picnum = -1;

	u32 lastref_delta_picnum;
	u32 goldenref_delta_picnum;
	u32 altref_delta_picnum;

	u32 rdata32;

	u32 lastcanvas;
	u32 goldencanvas;
	u32 altrefcanvas;

	u16 is_inter;
	u16 lastref_inref;
	u16 goldenref_inref;
	u16 altref_inref;

	u32 refcanvas_array[3], utmp;
	int deltapicnum_array[3], tmp;

	struct VP9_Common_s *cm = &pbi->common;
	struct PIC_BUFFER_CONFIG_s *cur_pic_config
		= &cm->cur_frame->buf;
	curr_picnum = cur_pic_config->decode_idx;
	if (cm->frame_refs[0].buf)
		lastref_picnum = cm->frame_refs[0].buf->decode_idx;
	if (cm->frame_refs[1].buf)
		goldenref_picnum = cm->frame_refs[1].buf->decode_idx;
	if (cm->frame_refs[2].buf)
		altref_picnum = cm->frame_refs[2].buf->decode_idx;

	lastref_delta_picnum = (lastref_picnum >= curr_picnum) ?
		(lastref_picnum - curr_picnum) : (curr_picnum - lastref_picnum);
	goldenref_delta_picnum = (goldenref_picnum >= curr_picnum) ?
		(goldenref_picnum - curr_picnum) :
		(curr_picnum - goldenref_picnum);
	altref_delta_picnum =
		(altref_picnum >= curr_picnum) ?
		(altref_picnum - curr_picnum) : (curr_picnum - altref_picnum);

	lastref_inref = (cm->frame_refs[0].idx != INVALID_IDX) ? 1 : 0;
	goldenref_inref = (cm->frame_refs[1].idx != INVALID_IDX) ? 1 : 0;
	altref_inref = (cm->frame_refs[2].idx != INVALID_IDX) ? 1 : 0;

	vp9_print(pbi, VP9_DEBUG_CACHE, "%s--0--lastref_inref:%d goldenref_inref:%d altref_inref:%d\n",
		__func__, lastref_inref, goldenref_inref, altref_inref);

	WRITE_VREG(HEVCD_MCRCC_CTL1, 0x2); /* reset mcrcc */

	is_inter = ((pbi->common.frame_type != KEY_FRAME)
		&& (!pbi->common.intra_only)) ? 1 : 0;

	if (!is_inter) { /* I-PIC */
		/* remove reset -- disables clock */
		WRITE_VREG(HEVCD_MCRCC_CTL1, 0x0);
		return;
	}

	if (!pbi->m_ins_flag)
		dump_hit_rate(pbi);

	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (1<<1) | 0);

	lastcanvas = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	goldencanvas = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	altrefcanvas = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);

	vp9_print(pbi, VP9_DEBUG_CACHE, "[test.c] lastref_canv:%x goldenref_canv:%x altref_canv:%x\n",
		lastcanvas, goldencanvas, altrefcanvas);

	altref_inref = ((altref_inref == 1) &&
			(altrefcanvas != (goldenref_inref
			? goldencanvas : 0xffffffff)) &&
			(altrefcanvas != (lastref_inref ?
			lastcanvas : 0xffffffff))) ? 1 : 0;
	goldenref_inref = ((goldenref_inref == 1) &&
		(goldencanvas != (lastref_inref ?
		lastcanvas : 0xffffffff))) ? 1 : 0;
	vp9_print(pbi, VP9_DEBUG_CACHE, "[test.c]--1--lastref_inref:%d goldenref_inref:%d altref_inref:%d\n",
		lastref_inref, goldenref_inref, altref_inref);

	altref_delta_picnum = altref_inref ? altref_delta_picnum : 0x7fffffff;
	goldenref_delta_picnum = goldenref_inref ?
		goldenref_delta_picnum : 0x7fffffff;
	lastref_delta_picnum = lastref_inref ?
		lastref_delta_picnum : 0x7fffffff;
	vp9_print(pbi, VP9_DEBUG_CACHE, "[test.c]--1--lastref_delta_picnum:%d goldenref_delta_picnum:%d altref_delta_picnum:%d\n",
		lastref_delta_picnum, goldenref_delta_picnum,
		altref_delta_picnum);
	/*ARRAY SORT HERE DELTA/CANVAS ARRAY SORT -- use DELTA*/

	refcanvas_array[0] = lastcanvas;
	refcanvas_array[1] = goldencanvas;
	refcanvas_array[2] = altrefcanvas;

	deltapicnum_array[0] = lastref_delta_picnum;
	deltapicnum_array[1] = goldenref_delta_picnum;
	deltapicnum_array[2] = altref_delta_picnum;

	/* sort0 : 2-to-1 */
	if (deltapicnum_array[2] < deltapicnum_array[1]) {
		utmp = refcanvas_array[2];
		refcanvas_array[2] = refcanvas_array[1];
		refcanvas_array[1] = utmp;
		tmp = deltapicnum_array[2];
		deltapicnum_array[2] = deltapicnum_array[1];
		deltapicnum_array[1] = tmp;
	}
	/* sort1 : 1-to-0 */
	if (deltapicnum_array[1] < deltapicnum_array[0]) {
		utmp = refcanvas_array[1];
		refcanvas_array[1] = refcanvas_array[0];
		refcanvas_array[0] = utmp;
		tmp = deltapicnum_array[1];
		deltapicnum_array[1] = deltapicnum_array[0];
		deltapicnum_array[0] = tmp;
	}
	/* sort2 : 2-to-1 */
	if (deltapicnum_array[2] < deltapicnum_array[1]) {
		utmp = refcanvas_array[2];  refcanvas_array[2] =
			refcanvas_array[1]; refcanvas_array[1] =  utmp;
		tmp  = deltapicnum_array[2]; deltapicnum_array[2] =
			deltapicnum_array[1]; deltapicnum_array[1] = tmp;
	}
	if (mcrcc_cache_alg_flag ==
		THODIYIL_MCRCC_CANVAS_ALGX) { /*09/15/2017*/
		/* lowest delta_picnum */
		rdata32 = refcanvas_array[0];
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);

		/* 2nd-lowest delta_picnum */
		rdata32 = refcanvas_array[1];
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32);
	} else {
		/* previous version -- LAST/GOLDEN ALWAYS -- before 09/13/2017*/
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(0 << 8) | (1<<1) | 0);
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);

		/* Programme canvas1 */
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32);
	}

	WRITE_VREG(HEVCD_MCRCC_CTL1, 0xff0); /* enable mcrcc progressive-mode */
	return;
}

#endif

static void free_lf_buf(struct VP9Decoder_s *pbi)
{
	if (pbi->lfi)
		vfree(pbi->lfi);
	if (pbi->lf)
		vfree(pbi->lf);
	if (pbi->seg_4lf)
		vfree(pbi->seg_4lf);
	pbi->lfi = NULL;
	pbi->lf = NULL;
	pbi->seg_4lf = NULL;
}

static int alloc_lf_buf(struct VP9Decoder_s *pbi)
{
	pbi->lfi = vmalloc(sizeof(struct loop_filter_info_n));
	pbi->lf = vmalloc(sizeof(struct loopfilter));
	pbi->seg_4lf = vmalloc(sizeof(struct segmentation));
	if (pbi->lfi == NULL || pbi->lf == NULL || pbi->seg_4lf == NULL) {
		free_lf_buf(pbi);
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "[test.c] vp9_loop_filter init malloc error!!!\n");
		return -1;
	}
	return 0;
}

static void vp9_local_uninit(struct VP9Decoder_s *pbi)
{
	pbi->rpm_ptr = NULL;
	pbi->lmem_ptr = NULL;
	if (pbi->rpm_addr) {
		decoder_dma_free_coherent(pbi->rpm_mem_handle,
					RPM_BUF_SIZE,
					pbi->rpm_addr,
					pbi->rpm_phy_addr);
		pbi->rpm_addr = NULL;
	}
	if (pbi->lmem_addr) {
		if (pbi->lmem_phy_addr)
			decoder_dma_free_coherent(pbi->lmem_phy_handle,
				LMEM_BUF_SIZE, pbi->lmem_addr,
				pbi->lmem_phy_addr);
		pbi->lmem_addr = NULL;
	}
	if (is_vp9_adapt_prob_hw_mode()) {
		pbi->prob_buffer_phy_addr = 0;
		pbi->count_buffer_phy_addr = 0;
		pbi->prob_buffer_addr = NULL;
		pbi->count_buffer_addr = NULL;
	} else {
		if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) &&
			(vdec_secure(hw_to_vdec(pbi)))) {
			tee_vp9_prob_free((u32)pbi->prob_buffer_phy_addr);
			pbi->prob_buffer_phy_addr = 0;
			pbi->count_buffer_phy_addr = 0;
			pbi->prob_buffer_addr = NULL;
			pbi->count_buffer_addr = NULL;
		} else {
			if (pbi->prob_buffer_addr) {
				if (pbi->prob_buffer_phy_addr)
					decoder_dma_free_coherent(pbi->prob_buf_handle,
						PROB_BUF_SIZE, pbi->prob_buffer_addr,
						pbi->prob_buffer_phy_addr);

				pbi->prob_buffer_addr = NULL;
			}
			if (pbi->count_buffer_addr) {
				if (pbi->count_buffer_phy_addr)
					decoder_dma_free_coherent(pbi->count_buf_handle,
						COUNT_BUF_SIZE, pbi->count_buffer_addr,
						pbi->count_buffer_phy_addr);

				pbi->count_buffer_addr = NULL;
			}
		}
	}
	if (pbi->mmu_enable) {
		u32 mmu_map_size = vvp9_frame_mmu_map_size(pbi);
		if (pbi->frame_mmu_map_addr) {
			if (pbi->frame_mmu_map_phy_addr)
				decoder_dma_free_coherent(pbi->frame_mmu_map_handle,
					mmu_map_size,
					pbi->frame_mmu_map_addr,
					pbi->frame_mmu_map_phy_addr);
			pbi->frame_mmu_map_addr = NULL;
		}
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			if (pbi->frame_mmu_map_addr_1) {
				if (pbi->frame_mmu_map_phy_addr_1)
					dma_free_coherent(amports_get_dma_device(),
						mmu_map_size,
						pbi->frame_mmu_map_addr_1,
						pbi->frame_mmu_map_phy_addr_1);
				pbi->frame_mmu_map_addr_1 = NULL;
			}
		}
#endif
	}

#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable) {
		u32 dw_mmu_map_size = vvp9_frame_mmu_map_size(pbi);
		if (pbi->frame_mmu_dw_map_addr) {
			if (pbi->frame_mmu_dw_map_phy_addr)
				decoder_dma_free_coherent(pbi->frame_dw_mmu_map_handle,
					dw_mmu_map_size,
					pbi->frame_mmu_dw_map_addr,
					pbi->frame_mmu_dw_map_phy_addr);
			pbi->frame_mmu_dw_map_addr = NULL;
		}
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			if (pbi->frame_mmu_dw_map_addr_1) {
			if (pbi->frame_mmu_dw_map_phy_addr_1)
				dma_free_coherent(amports_get_dma_device(),
					dw_mmu_map_size,
					pbi->frame_mmu_dw_map_addr_1,
					pbi->frame_mmu_dw_map_phy_addr_1);
			pbi->frame_mmu_dw_map_addr_1 = NULL;
		}
		}
#endif
	}
#endif

#ifdef SUPPORT_FB_DECODING
	if (pbi->stage_mmu_map_addr) {
		if (pbi->stage_mmu_map_phy_addr)
			decoder_dma_free_coherent(pbi->stage_mmu_map_handle,
				STAGE_MMU_MAP_SIZE * STAGE_MAX_BUFFERS,
				pbi->stage_mmu_map_addr,
					pbi->stage_mmu_map_phy_addr);
		pbi->stage_mmu_map_addr = NULL;
	}

	uninit_stage_buf(pbi);
#endif

#ifdef VP9_LPF_LVL_UPDATE
	free_lf_buf(pbi);
#endif
	if (pbi->gvs)
		vfree(pbi->gvs);
	pbi->gvs = NULL;
}

static u32 get_dynamic_buf_num_margin(struct VP9Decoder_s *pbi)
{
	return((dynamic_buf_num_margin & 0x80000000) == 0) ?
		pbi->dynamic_buf_num_margin :
		(dynamic_buf_num_margin & 0x7fffffff);
}

static int vp9_local_init(struct VP9Decoder_s *pbi)
{
	int ret = -1;
	/*int losless_comp_header_size, losless_comp_body_size;*/

	struct BuffInfo_s *cur_buf_info = NULL;

	memset(&pbi->param, 0, sizeof(union param_u));
	memset(&pbi->common, 0, sizeof(struct VP9_Common_s));
#ifdef MULTI_INSTANCE_SUPPORT
	cur_buf_info = &pbi->work_space_buf_store;
	if (force_bufspec) {
		memcpy(cur_buf_info, &amvvp9_workbuff_spec[force_bufspec & 0xf],
		sizeof(struct BuffInfo_s));
		vp9_print(pbi, 0, "force buffer spec %d\n", force_bufspec & 0xf);
	} else {
#ifdef NEW_FRONT_BACK_CODE
		// pyx
		if (pbi->front_back_mode == 1 || pbi->front_back_mode == 3) {
			memcpy(cur_buf_info, &amvvp9_workbuff_spec[6],
					sizeof(struct BuffInfo_s));
		} else
#endif
		if (get_cpu_major_id() <= AM_MESON_CPU_MAJOR_ID_TM2 && !is_cpu_tm2_revb()) {
			if (hevc_is_support_4k()) {
				if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
					memcpy(cur_buf_info, &amvvp9_workbuff_spec[2],	/* 8k */
					sizeof(struct BuffInfo_s));
				} else
					memcpy(cur_buf_info, &amvvp9_workbuff_spec[1],	/* 4k */
					sizeof(struct BuffInfo_s));
			} else
				memcpy(cur_buf_info, &amvvp9_workbuff_spec[0],/* 1080p */
				sizeof(struct BuffInfo_s));
		} else { //get_cpu_major_id() > AM_MESON_CPU_MAJOR_ID_TM2 || is_cpu_tm2_revb()
			if (hevc_is_support_4k()) {
				memcpy(cur_buf_info, &amvvp9_workbuff_spec[5],	/* 8k */
				sizeof(struct BuffInfo_s));
			} else
				memcpy(cur_buf_info, &amvvp9_workbuff_spec[3],/* 1080p */
				sizeof(struct BuffInfo_s));
		}
	}

	cur_buf_info->start_adr = pbi->buf_start;
	if (!pbi->mmu_enable)
		pbi->mc_buf_spec.buf_end = pbi->buf_start + pbi->buf_size;
#endif
#ifdef NEW_FRONT_BACK_CODE
	if (pbi->front_back_mode == 1 || pbi->front_back_mode == 3)
		init_buff_spec_fb(pbi, cur_buf_info);
	else
#endif
	init_buff_spec(pbi, cur_buf_info);
	vp9_bufmgr_init(pbi, cur_buf_info, NULL);

	/* vp9_max_pic_w/h for debug */
	pbi->init_pic_w = (vp9_max_pic_w) ? vp9_max_pic_w:
		((pbi->max_pic_w) ? pbi->max_pic_w : pbi->work_space_buf->max_width);
	pbi->init_pic_h = (vp9_max_pic_h) ? vp9_max_pic_h:
		((pbi->max_pic_h) ? pbi->max_pic_h : pbi->work_space_buf->max_height);

#ifndef MV_USE_FIXED_BUF
	if (!pbi->is_used_v4l) {
		if (init_mv_buf_list(pbi) < 0) {
			vp9_err(pbi, 0, "%s: init_mv_buf_list fail\n", __func__);
			return -1;
		}
	}
#endif
	if (pbi->save_buffer_mode)
		pbi->used_buf_num = MAX_BUF_NUM_SAVE_BUF;
	else {
		if (save_buffer)
			pbi->used_buf_num = 9 + pbi->dynamic_buf_num_margin;
		else
			pbi->used_buf_num = max_buf_num;
	}

	if (pbi->used_buf_num > MAX_BUF_NUM)
		pbi->used_buf_num = MAX_BUF_NUM;
	if (pbi->used_buf_num > FRAME_BUFFERS)
		pbi->used_buf_num = FRAME_BUFFERS;

	pbi->pts_unstable = ((unsigned long)(pbi->vvp9_amstream_dec_info.param)
			& 0x40) >> 6;

	if ((debug & VP9_DEBUG_SEND_PARAM_WITH_REG) == 0) {
		pbi->rpm_addr = decoder_dma_alloc_coherent(&pbi->rpm_mem_handle,
				RPM_BUF_SIZE,
				&pbi->rpm_phy_addr, "VP9_RPM_BUF");
		if (pbi->rpm_addr == NULL) {
			vp9_err(pbi, 0, "%s: failed to alloc rpm buffer\n", __func__);
			return -1;
		}

		pbi->rpm_ptr = pbi->rpm_addr;
	}

	pbi->lmem_addr = decoder_dma_alloc_coherent(&pbi->lmem_phy_handle,
			LMEM_BUF_SIZE,
			&pbi->lmem_phy_addr, "VP9_LMEM_BUF");
	if (pbi->lmem_addr == NULL) {
		vp9_err(pbi, 0, "%s: failed to alloc lmem buffer\n", __func__);
		return -1;
	}
	pbi->lmem_ptr = pbi->lmem_addr;

	if (is_vp9_adapt_prob_hw_mode()) {
		pbi->prob_buffer_phy_addr = cur_buf_info->prob_buf.buf_start;
		pbi->count_buffer_phy_addr = cur_buf_info->prob_cnt_buf.buf_start;
		pbi->prob_buffer_addr = NULL;
		pbi->count_buffer_addr = NULL;
	} else {
		if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) &&
			(vdec_secure(hw_to_vdec(pbi)))) {
			u32 prob_addr, id;
			id = tee_vp9_prob_malloc(&prob_addr);
			if (prob_addr <= 0)
				vp9_err(pbi, 0, "%s, tee[%d] malloc prob buf failed\n", __func__, id);
			else {
				pbi->prob_buffer_phy_addr = prob_addr;
				pbi->count_buffer_phy_addr = pbi->prob_buffer_phy_addr + PROB_BUF_SIZE;
			}
			pbi->prob_buffer_addr = NULL;
			pbi->count_buffer_addr = NULL;
		} else {
			pbi->prob_buffer_addr = decoder_dma_alloc_coherent(&pbi->prob_buf_handle,
						PROB_BUF_SIZE,
						&pbi->prob_buffer_phy_addr, "VP9_PROB_BUF");
			if (pbi->prob_buffer_addr == NULL) {
				vp9_err(pbi, 0, "%s: failed to alloc prob_buffer\n", __func__);
				return -1;
			}
			memset(pbi->prob_buffer_addr, 0, PROB_BUF_SIZE);
			pbi->count_buffer_addr = decoder_dma_alloc_coherent(&pbi->count_buf_handle,
						COUNT_BUF_SIZE,
						&pbi->count_buffer_phy_addr, "VP9_COUNT_BUF");
			if (pbi->count_buffer_addr == NULL) {
				vp9_err(pbi, 0, "%s: failed to alloc count_buffer\n", __func__);
				return -1;
			}
			memset(pbi->count_buffer_addr, 0, COUNT_BUF_SIZE);
		}
	}

	if (pbi->mmu_enable) {
		u32 mmu_map_size = vvp9_frame_mmu_map_size(pbi);
		pbi->frame_mmu_map_addr =
			decoder_dma_alloc_coherent(&pbi->frame_mmu_map_handle,
				mmu_map_size,
				&pbi->frame_mmu_map_phy_addr, "VP9_MMU_BUF");
		if (pbi->frame_mmu_map_addr == NULL) {
			vp9_err(pbi, 0, "%s: failed to alloc count_buffer\n", __func__);
			return -1;
		}
		memset(pbi->frame_mmu_map_addr, 0, mmu_map_size);
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			pbi->frame_mmu_map_addr_1 =
				dma_alloc_coherent(amports_get_dma_device(),
				mmu_map_size,
				&pbi->frame_mmu_map_phy_addr_1, GFP_KERNEL);
			if (pbi->frame_mmu_map_addr_1 == NULL) {
				vp9_err(pbi, 0, "%s: failed to alloc count_buffer\n", __func__);
				return IRQ_HANDLED;
			}
			memset(pbi->frame_mmu_map_addr_1, 0, mmu_map_size);
		}
#endif
	}
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable) {
		u32 dw_mmu_map_size = vvp9_frame_mmu_map_size(pbi);
		pbi->frame_mmu_dw_map_addr =
			decoder_dma_alloc_coherent(&pbi->frame_dw_mmu_map_handle,
				dw_mmu_map_size,
				&pbi->frame_mmu_dw_map_phy_addr, "VP9_DWMMU_BUF");
		if (pbi->frame_mmu_dw_map_addr == NULL) {
			vp9_err(pbi, 0, "%s: failed to alloc count_buffer mmu dw\n", __func__);
			return -1;
		}
		memset(pbi->frame_mmu_dw_map_addr, 0, dw_mmu_map_size);
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			pbi->frame_mmu_dw_map_addr_1 =
			dma_alloc_coherent(amports_get_dma_device(),
				dw_mmu_map_size,
				&pbi->frame_mmu_dw_map_phy_addr_1, GFP_KERNEL);
			if (pbi->frame_mmu_dw_map_addr_1 == NULL) {
				vp9_err(pbi, 0, "%s: failed to alloc count_buffer mmu dw\n", __func__);
				return -1;
			}
			memset(pbi->frame_mmu_dw_map_addr_1, 0, dw_mmu_map_size);
		}
#endif
	}
#endif
#ifdef SUPPORT_FB_DECODING
	if (pbi->m_ins_flag && stage_buf_num > 0) {
		pbi->stage_mmu_map_addr =
			decoder_dma_alloc_coherent(&pbi->stage_mmu_map_handle,
				STAGE_MMU_MAP_SIZE * STAGE_MAX_BUFFERS,
				&pbi->stage_mmu_map_phy_addr, "VP9_STAGE_BUF");
		if (pbi->stage_mmu_map_addr == NULL) {
			vp9_err(pbi, 0, "%s: failed to alloc count_buffer\n", __func__);
			return -1;
		}
		memset(pbi->stage_mmu_map_addr,
			0, STAGE_MMU_MAP_SIZE * STAGE_MAX_BUFFERS);

		init_stage_buf(pbi);
	}
#endif
#ifdef NEW_FB_CODE
	pbi->wait_working_buf = 0;
	if (pbi->front_back_mode) {
		pbi->frontend_decoded_count = 0;
		pbi->backend_decoded_count = 0;
		pbi->fb_wr_pos = 0;
		pbi->fb_rd_pos = 0;
		ret = init_fb_bufstate(pbi);
		if (ret < 0) {
			vp9_err(pbi, 0, "init_fb_bufstate failed\n");
			return ret;
		}
		copy_loopbufs_ptr(&pbi->next_bk[pbi->fb_wr_pos], &pbi->fr);
	}
#endif

	ret = 0;
	return ret;
}

/********************************************
 *  Mailbox command
 ********************************************/
#define CMD_FINISHED               0
#define CMD_ALLOC_VIEW             1
#define CMD_FRAME_DISPLAY          3
#define CMD_DEBUG                  10

#define DECODE_BUFFER_NUM_MAX    32
#define DISPLAY_BUFFER_NUM       6

#define video_domain_addr(adr) (adr&0x7fffffff)
#define DECODER_WORK_SPACE_SIZE 0x800000

#define spec2canvas(x)  \
	(((x)->uv_canvas_index << 16) | \
		((x)->uv_canvas_index << 8)  | \
		((x)->y_canvas_index << 0))

static void set_canvas(struct VP9Decoder_s *pbi,
	struct PIC_BUFFER_CONFIG_s *pic_config)
{
	struct vdec_s *vdec = hw_to_vdec(pbi);
	int canvas_w = ALIGN(pic_config->y_crop_width, 64)/4;
	int canvas_h = ALIGN(pic_config->y_crop_height, 32)/4;
	int blkmode = pbi->mem_map_mode;
	/*CANVAS_BLKMODE_64X32*/
	if	(pic_config->double_write_mode) {
		canvas_w = pic_config->y_crop_width /
				get_double_write_ratio(
					pic_config->double_write_mode & 0xf);
		canvas_h = pic_config->y_crop_height /
				get_double_write_ratio(
					pic_config->double_write_mode & 0xf);

		/* sao ctrl1 reg alignline with 64, align with 64 */
		canvas_w = ALIGN(canvas_w, 64);
		canvas_h = ALIGN(canvas_h, 32);

		if (vdec->parallel_dec == 1) {
			if (pic_config->y_canvas_index == -1)
				pic_config->y_canvas_index =
					vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
			if (pic_config->uv_canvas_index == -1)
				pic_config->uv_canvas_index =
					vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
		} else {
			pic_config->y_canvas_index = 128 + pic_config->index * 2;
			pic_config->uv_canvas_index = 128 + pic_config->index * 2 + 1;
		}

		config_cav_lut_ex(pic_config->y_canvas_index,
			pic_config->dw_y_adr, canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, pbi->is_used_v4l ? 0 : 7, VDEC_HEVC);
		config_cav_lut_ex(pic_config->uv_canvas_index,
			pic_config->dw_u_v_adr,	canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, pbi->is_used_v4l ? 0 : 7, VDEC_HEVC);

#ifdef MULTI_INSTANCE_SUPPORT
		pic_config->canvas_config[0].phy_addr =
				pic_config->dw_y_adr;
		pic_config->canvas_config[0].width =
				canvas_w;
		pic_config->canvas_config[0].height =
				canvas_h;
		pic_config->canvas_config[0].block_mode =
				blkmode;
		pic_config->canvas_config[0].endian = pbi->is_used_v4l ? 0 : 7;

		pic_config->canvas_config[0].bit_depth = is_dw_p010(pbi);

		pic_config->canvas_config[1].phy_addr =
				pic_config->dw_u_v_adr;
		pic_config->canvas_config[1].width =
				canvas_w;
		pic_config->canvas_config[1].height =
				canvas_h;
		pic_config->canvas_config[1].block_mode =
				blkmode;
		pic_config->canvas_config[1].endian = pbi->is_used_v4l ? 0 : 7;

		pic_config->canvas_config[1].bit_depth = is_dw_p010(pbi);
#endif
	}

#ifdef OW_TRIPLE_WRITE
	if (pic_config->triple_write_mode) {
		canvas_w = pic_config->y_crop_width /
			get_double_write_ratio(pic_config->triple_write_mode & 0xf);	//same ratio with double write
		canvas_h = pic_config->y_crop_width /
			get_double_write_ratio(pic_config->triple_write_mode & 0xf);

		canvas_w = ALIGN(canvas_w, 64);
		canvas_h = ALIGN(canvas_h, 32);

#if 0
		if (vdec->parallel_dec == 1) {
			if (pic->tw_y_canvas_index == -1)
				pic->tw_y_canvas_index = vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
			if (pic->tw_uv_canvas_index == -1)
				pic->tw_uv_canvas_index = vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
		} else {
			pic->tw_y_canvas_index = 128 + pic->index * 2;
			pic->tw_uv_canvas_index = 128 + pic->index * 2 + 1;
		}

		config_cav_lut_ex(pic->y_canvas_index,
			pic->dw_y_adr, canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, 7, VDEC_HEVC);
		config_cav_lut_ex(pic->uv_canvas_index, pic->dw_u_v_adr,
			canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, 7, VDEC_HEVC);
#endif
		pic_config->tw_canvas_config[0].phy_addr   = pic_config->tw_y_adr;
		pic_config->tw_canvas_config[0].width      = canvas_w;
		pic_config->tw_canvas_config[0].height     = canvas_h;
		pic_config->tw_canvas_config[0].block_mode = blkmode;
		pic_config->tw_canvas_config[0].endian     = 7;
		pic_config->tw_canvas_config[0].bit_depth  = is_tw_p010(pbi);

		pic_config->tw_canvas_config[1].phy_addr   = pic_config->tw_u_v_adr;
		pic_config->tw_canvas_config[1].width      = canvas_w;
		pic_config->tw_canvas_config[1].height     = canvas_h;
		pic_config->tw_canvas_config[1].block_mode = blkmode;
		pic_config->tw_canvas_config[1].endian     = 7;
		pic_config->tw_canvas_config[1].bit_depth  = is_tw_p010(pbi);
	}
#endif
}


static void set_frame_info(struct VP9Decoder_s *pbi, struct vframe_s *vf, struct PIC_BUFFER_CONFIG_s *pic)
{
	unsigned int ar = DISP_RATIO_ASPECT_RATIO_MAX;
	vf->duration = pbi->frame_dur;
	vf->duration_pulldown = 0;
	vf->flag = 0;
	vf->prop.master_display_colour = pbi->vf_dp;
	vf->signal_type = pbi->video_signal_type;
	if (vf->compWidth && vf->compHeight)
		pbi->frame_ar = vf->compHeight * 0x100 / vf->compWidth;
	ar = min_t(u32, ar, DISP_RATIO_ASPECT_RATIO_MAX);
	vf->ratio_control = (ar << DISP_RATIO_ASPECT_RATIO_BIT);
	vf->sar_width = 1;
	vf->sar_height = 1;

	if (pbi->is_used_v4l && pbi->vf_dp.present_flag) {
		struct aml_vdec_hdr_infos hdr;
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);

		memset(&hdr, 0, sizeof(hdr));
		hdr.signal_type = vf->signal_type;
		hdr.color_parms = pbi->vf_dp;

		hdr.color_parms.luminance[0] = hdr.color_parms.luminance[0] / 10000;

		vdec_v4l_set_hdr_infos(ctx, &hdr);
	}

	if ((pbi->chunk != NULL) && (pbi->chunk->hdr10p_data_buf != NULL) && (pbi->chunk->hdr10p_data_size > 0) &&
		(pbi->chunk->hdr10p_data_size < HDR10P_BUF_SIZE) && (pic->hdr10p_data_buf != NULL)) {
		memcpy(pic->hdr10p_data_buf, pbi->chunk->hdr10p_data_buf,
			pbi->chunk->hdr10p_data_size);
		pic->hdr10p_data_size = pbi->chunk->hdr10p_data_size;
		if (debug & VP9_DEBUG_BUFMGR_MORE) {
			int i = 0;
			vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
				"hdr10p data: (size %d)\n",
				pbi->chunk->hdr10p_data_size);
			for (i = 0; i < pbi->chunk->hdr10p_data_size; i++) {
				vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
					"%02x ", pbi->chunk->hdr10p_data_buf[i]);
				if (((i + 1) & 0xf) == 0)
					vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "\n");
			}
			vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "\n");
		}
		vf->hdr10p_data_buf = pic->hdr10p_data_buf;
		vf->hdr10p_data_size = pic->hdr10p_data_size;
	} else {
		vf->hdr10p_data_buf = NULL;
		vf->hdr10p_data_size = 0;
	}

	vf->sidebind_type = pbi->sidebind_type;
	vf->sidebind_channel_id = pbi->sidebind_channel_id;
	vf->codec_vfmt = VFORMAT_VP9;
}

static int vvp9_vf_states(struct vframe_states *states, void *op_arg)
{
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)op_arg;

	states->vf_pool_size = VF_POOL_SIZE;
	states->buf_free_num = kfifo_len(&pbi->newframe_q);
	states->buf_avail_num = kfifo_len(&pbi->display_q);

	if (step == 2)
		states->buf_avail_num = 0;
	return 0;
}

static struct vframe_s *vvp9_vf_peek(void *op_arg)
{
	struct vframe_s *vf[2] = {0, 0};
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)op_arg;

	if (step == 2)
		return NULL;

	if (kfifo_len(&pbi->display_q) > VF_POOL_SIZE) {
		vp9_print(pbi, VP9_DEBUG_BUFMGR,
			"kfifo len:%d invalid, peek error\n",
			kfifo_len(&pbi->display_q));
		return NULL;
	}

#ifdef NEW_FB_CODE
	{
		struct vframe_s *vf_tmp = NULL;
		if (pbi->front_back_mode) {
			if (kfifo_peek(&pbi->display_q, (void *)&vf_tmp) && vf_tmp) {
				u32 index;
				struct VP9_Common_s *cm = &pbi->common;
				struct BufferPool_s *pool = cm->buffer_pool;

				index = vf_tmp->index & 0xff;
				if (index < FRAME_BUFFERS) {
					if (!pool->frame_bufs[index].buf.back_done_mark)
						return NULL;
				}
			} else
				return NULL;
		}
	}
#endif

	if (kfifo_out_peek(&pbi->display_q, (void *)&vf, 2)) {
		if (vf[1]) {
			vf[0]->next_vf_pts_valid = true;
			vf[0]->next_vf_pts = vf[1]->pts;
		} else
			vf[0]->next_vf_pts_valid = false;
		return vf[0];
	}

	return NULL;
}

static struct vframe_s *vvp9_vf_get(void *op_arg)
{
	struct vframe_s *vf;
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)op_arg;
	struct vdec_s *vdec = hw_to_vdec(pbi);

	if (step == 2)
		return NULL;
	else if (step == 1)
			step = 2;

#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			if (kfifo_peek(&pbi->display_q, &vf) && vf) {
				uint8_t index;
				struct VP9_Common_s *cm = &pbi->common;
				struct BufferPool_s *pool = cm->buffer_pool;

				index = vf->index & 0xff;
				if (index < FRAME_BUFFERS) {
					if (!pool->frame_bufs[index].buf.back_done_mark)
						return NULL;
				}
			} else
				return NULL;
		}
#endif

	if (kfifo_get(&pbi->display_q, &vf)) {
		struct vframe_s *next_vf = NULL;
		uint8_t index = vf->index & 0xff;
		struct PIC_BUFFER_CONFIG_s *pic = &pbi->common.buffer_pool->frame_bufs[index].buf;
		ATRACE_COUNTER(pbi->trace.disp_q_name, kfifo_len(&pbi->display_q));
		if (index < pbi->used_buf_num ||
			(vf->type & VIDTYPE_V4L_EOS)) {
			vf->index_disp = pbi->vf_get_count;
			vf->frame_index = pbi->vf_get_count;
			pbi->vf_get_count++;
			vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s idx: %d, type 0x%x w/h %d/%d, pts %d, %lld, ts: %lld\n",
				__func__, index, vf->type,
				vf->width, vf->height,
				vf->pts,
				vf->pts_us64,
				vf->timestamp);

			if (kfifo_peek(&pbi->display_q, &next_vf) && next_vf) {
				vf->next_vf_pts_valid = true;
				vf->next_vf_pts = next_vf->pts;
			} else
				vf->next_vf_pts_valid = false;

			vf->vf_ud_param.magic_code = UD_MAGIC_CODE;
			vf->vf_ud_param.ud_param.buf_len = 0;
			vf->vf_ud_param.ud_param.pbuf_addr = NULL;
			vf->vf_ud_param.ud_param.instance_id = vdec->afd_video_id;

			vf->vf_ud_param.ud_param.meta_info.duration = vf->duration;
			vf->vf_ud_param.ud_param.meta_info.flags = (VFORMAT_VP9 << 3);
			vf->vf_ud_param.ud_param.meta_info.vpts = vf->pts;
			if (vf->pts)
				vf->vf_ud_param.ud_param.meta_info.vpts_valid = 1;

			if (pbi->front_back_mode == 1)
				update_vf_memhandle(pbi, vf, pic);

			if (pbi->front_back_mode == 1)
				decoder_do_frame_check(hw_to_vdec(pbi), vf);

			return vf;
		}
	}

	return NULL;
}

static void vvp9_vf_put(struct vframe_s *vf, void *op_arg)
{
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)op_arg;
#ifdef MULTI_INSTANCE_SUPPORT
	struct vdec_s *vdec = hw_to_vdec(pbi);
#endif
	uint8_t index;

	if (vf == (&pbi->vframe_dummy))
		return;

	if (!vf)
		return;

	if (pbi->enable_fence && vf->fence) {
		int ret, i;

		mutex_lock(&pbi->fence_mutex);
		ret = dma_fence_get_status(vf->fence);
		if (ret == 0) {
			for (i = 0; i < VF_POOL_SIZE; i++) {
				if (pbi->fence_vf_s.fence_vf[i] == NULL) {
					pbi->fence_vf_s.fence_vf[i] = vf;
					pbi->fence_vf_s.used_size++;
					mutex_unlock(&pbi->fence_mutex);
					return;
				}
			}
		}
		mutex_unlock(&pbi->fence_mutex);
	}

	index = vf->index & 0xff;

	if (pbi->enable_fence && vf->fence) {
		vdec_fence_put(vf->fence);
		vf->fence = NULL;
	}

	kfifo_put(&pbi->newframe_q, (const struct vframe_s *)vf);
	ATRACE_COUNTER(pbi->trace.new_q_name, kfifo_len(&pbi->newframe_q));
	pbi->vf_put_count++;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s idx: %d, type 0x%x w/h %d/%d, pts %d, %lld, ts: %lld\n",
		__func__, index, vf->type,
		vf->width, vf->height,
		vf->pts,
		vf->pts_us64,
		vf->timestamp);

	if (index < pbi->used_buf_num) {
		struct VP9_Common_s *cm = &pbi->common;
		struct BufferPool_s *pool = cm->buffer_pool;
		unsigned long flags;

		lock_buffer_pool(pool, flags);
		if (pool->frame_bufs[index].buf.vf_ref > 0)
			pool->frame_bufs[index].buf.vf_ref--;

		if (pbi->wait_buf)
			WRITE_VREG(pbi->ASSIST_MBOX0_IRQ_REG,
						0x1);
		pbi->last_put_idx = index;
		pbi->new_frame_displayed++;
		unlock_buffer_pool(pool, flags);
#ifdef SUPPORT_FB_DECODING
		if (pbi->used_stage_buf_num > 0 &&
			pbi->back_not_run_ready)
			trigger_schedule(pbi);
#endif
	}

#ifdef MULTI_INSTANCE_SUPPORT
	vdec_up(vdec);
#endif
}

static int vvp9_event_cb(int type, void *data, void *private_data)
{
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)private_data;

	if (type & VFRAME_EVENT_RECEIVER_RESET) {
#if 0
		unsigned long flags;

		amhevc_stop();
#ifndef CONFIG_AMLOGIC_POST_PROCESS_MANAGER
		vf_light_unreg_provider(&vvp9_vf_prov);
#endif
		spin_lock_irqsave(&pbi->lock, flags);
		vvp9_local_init();
		vvp9_prot_init();
		spin_unlock_irqrestore(&pbi->lock, flags);
#ifndef CONFIG_AMLOGIC_POST_PROCESS_MANAGER
		vf_reg_provider(&vvp9_vf_prov);
#endif
		amhevc_start();
#endif
	} else if (type & VFRAME_EVENT_RECEIVER_REQ_STATE) {
		struct provider_state_req_s *req =
			(struct provider_state_req_s *)data;
		if (req->req_type == REQ_STATE_SECURE)
			req->req_result[0] = vdec_secure(hw_to_vdec(pbi));
		else
			req->req_result[0] = 0xffffffff;
	}

	return 0;
}

void inc_vf_ref(struct VP9Decoder_s *pbi, int index)
{
	struct VP9_Common_s *cm = &pbi->common;

	cm->buffer_pool->frame_bufs[index].buf.vf_ref++;

	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "%s index = %d new vf_ref = %d\n",
		__func__, index,
		cm->buffer_pool->frame_bufs[index].buf.vf_ref);
}

static int frame_duration_adapt(struct VP9Decoder_s *pbi, struct vframe_s *vf, u32 valid)
{
	u32 old_duration, pts_duration = 0;
	u32 pts = vf->pts;

	if (pbi->get_frame_dur == true)
		return true;

	pbi->frame_cnt_window++;
	if (!(pbi->vp9_first_pts_ready == 1)) {
		if (valid) {
			pbi->pts1 = pts;
			pbi->frame_cnt_window = 0;
			pbi->duration_from_pts_done = 0;
			pbi->vp9_first_pts_ready = 1;
		} else {
			return false;
		}
	} else {
		if (pts < pbi->pts1) {
			if (pbi->frame_cnt_window > FRAME_CNT_WINDOW_SIZE) {
				pbi->pts1 = pts;
				pbi->frame_cnt_window = 0;
			}
		}

		if (valid && (pbi->frame_cnt_window > FRAME_CNT_WINDOW_SIZE) &&
			(pts > pbi->pts1) && (pbi->duration_from_pts_done == 0)) {
				old_duration = pbi->frame_dur;
				pbi->pts2 = pts;
				pts_duration = (((pbi->pts2 - pbi->pts1) * 16) /
					(pbi->frame_cnt_window * 15));

			if (close_to(pts_duration, old_duration, 2000)) {
				pbi->frame_dur = pts_duration;
				if ((debug & VP9_DEBUG_OUT_PTS) != 0)
					vp9_print(pbi, 0, "use calc duration %d\n", pts_duration);
			}

			if (pbi->duration_from_pts_done == 0) {
				if (close_to(pts_duration, old_duration, RATE_CORRECTION_THRESHOLD)) {
					pbi->duration_from_pts_done = 1;
				} else {
					if (!close_to(pts_duration,
						 old_duration, 1000) &&
						!close_to(pts_duration,
						pbi->frame_dur, 1000) &&
						close_to(pts_duration,
						pbi->last_duration, 200)) {
						/* frame_dur must
						 *  wrong,recover it.
						 */
						pbi->frame_dur = pts_duration;
					}
					pbi->pts1 = pbi->pts2;
					pbi->frame_cnt_window = 0;
					pbi->duration_from_pts_done = 0;
				}
			}
			pbi->last_duration = pts_duration;
		}
	}
	return true;
}

static void update_vf_memhandle(struct VP9Decoder_s *pbi,
	struct vframe_s *vf, struct PIC_BUFFER_CONFIG_s *pic)
{
	vf->mem_handle = NULL;
	vf->mem_handle_1 = NULL;
	vf->mem_head_handle = NULL;
	vf->mem_dw_handle = NULL;

	/* keeper not needed for v4l solution */
	if (pbi->is_used_v4l)
		return;

	if (vf->type & VIDTYPE_SCATTER) {

#ifdef VP9_10B_MMU_DW
		if (pic->double_write_mode & 0x20) {
			vf->mem_handle =
				decoder_mmu_box_get_mem_handle(
					pbi->mmu_box_dw, pic->index);
			if (pbi->front_back_mode)
				vf->mem_handle_1 = decoder_mmu_box_get_mem_handle(pbi->mmu_box_dw_1, pic->index);
			vf->mem_head_handle =
				decoder_bmmu_box_get_mem_handle(
					pbi->bmmu_box,
					HEADER_BUFFER_IDX(pic->BUF_index));
			vf->mem_dw_handle = NULL;
		} else
#endif
		{
		vf->mem_handle =
			decoder_mmu_box_get_mem_handle(
				pbi->mmu_box, pic->index);
		if (pbi->front_back_mode)
			vf->mem_handle_1 = decoder_mmu_box_get_mem_handle(pbi->mmu_box_1, pic->index);
		vf->mem_head_handle =
			decoder_bmmu_box_get_mem_handle(
				pbi->bmmu_box,
				HEADER_BUFFER_IDX(pic->BUF_index));
		if (pbi->double_write_mode == 3)
			vf->mem_dw_handle =
				decoder_bmmu_box_get_mem_handle(
					pbi->bmmu_box,
					VF_BUFFER_IDX(pic->BUF_index));
		else
			vf->mem_dw_handle = NULL;
		}
	} else {
		vf->mem_handle =
			decoder_bmmu_box_get_mem_handle(
				pbi->bmmu_box, VF_BUFFER_IDX(pic->BUF_index));
		vf->mem_head_handle = NULL;
		vf->mem_dw_handle = NULL;
		/*vf->mem_head_handle =
		 *decoder_bmmu_box_get_mem_handle(
		 *hevc->bmmu_box, VF_BUFFER_IDX(BUF_index));
		 */
	}
}

static inline void pbi_update_gvs(struct VP9Decoder_s *pbi,
				  struct PIC_BUFFER_CONFIG_s *pic_config)
{
	if (pbi->gvs->frame_height != pic_config->y_crop_height) {
		pbi->gvs->frame_width = pic_config->y_crop_width;
		pbi->gvs->frame_height = pic_config->y_crop_height;
	}
	if (pbi->gvs->frame_dur != pbi->frame_dur) {
		pbi->gvs->frame_dur = pbi->frame_dur;
		if (pbi->frame_dur != 0)
			pbi->gvs->frame_rate = ((96000 * 10 / pbi->frame_dur) % 10) < 5 ?
					96000 / pbi->frame_dur : (96000 / pbi->frame_dur +1);
		else
			pbi->gvs->frame_rate = -1;
	}
	pbi->gvs->status = pbi->stat | pbi->fatal_error;
}

static int prepare_display_buf(struct VP9Decoder_s *pbi,
				struct PIC_BUFFER_CONFIG_s *pic_config)
{
	struct vframe_s *vf = NULL;
	struct vdec_s *pvdec = hw_to_vdec(pbi);
	int stream_offset = pic_config->stream_offset;
	unsigned short slice_type = pic_config->slice_type;
	struct aml_vcodec_ctx * v4l2_ctx = pbi->v4l2_ctx;
	struct aml_buf *aml_buf = NULL;
	ulong nv_order = VIDTYPE_VIU_NV21;
	u32 pts_valid = 0, pts_us64_valid = 0;
	u32 pts_save;
	u64 pts_us64_save;
	u32 frame_size = 0;
	int i = 0;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "%s index = %d\n", __func__, pic_config->index);
	if (kfifo_get(&pbi->newframe_q, &vf) == 0) {
		vp9_err(pbi, 0, "fatal error, no available buffer slot.");
		return -1;
	}

	/* swap uv */
	if (pbi->is_used_v4l) {
		if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12) ||
			(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12M))
			nv_order = VIDTYPE_VIU_NV12;
	}
#ifdef OW_TRIPLE_WRITE
	if ((pic_config->triple_write_mode) || (pic_config->double_write_mode &&
		(pic_config->double_write_mode & 0x20) == 0))
#else
	if (pic_config->double_write_mode &&
		(pic_config->double_write_mode & 0x20) == 0)
#endif
		set_canvas(pbi, pic_config);

	display_frame_count[pbi->index]++;
	if (vf) {
		if (!force_pts_unstable) {
			if ((pic_config->pts == 0) || ((pic_config->pts <= pbi->last_pts) &&
				(pic_config->pts64 <= pbi->last_pts_us64))) {
				for (i = (FRAME_BUFFERS - 1); i > 0; i--) {
					if ((pbi->last_pts == pbi->frame_mode_pts_save[i]) ||
						(pbi->last_pts_us64 == pbi->frame_mode_pts64_save[i])) {
						pic_config->pts = pbi->frame_mode_pts_save[i - 1];
						pic_config->pts64 = pbi->frame_mode_pts64_save[i - 1];
						break;
					}
				}
				if ((i == 0) || (pic_config->pts <= pbi->last_pts)) {
					vp9_print(pbi, VP9_DEBUG_OUT_PTS,
						"no found pts %d, set 0. %d, %d\n",
						i, pic_config->pts, pbi->last_pts);
					pic_config->pts = 0;
					pic_config->pts64 = 0;
				}
			}
		}

		if (pbi->is_used_v4l) {
			vf->v4l_mem_handle
				= pbi->m_BUF[pic_config->BUF_index].v4l_ref_buf_addr;
			aml_buf = (struct aml_buf *)vf->v4l_mem_handle;
			if (pbi->mmu_enable) {
				vf->mm_box.bmmu_box	= pbi->bmmu_box;
				vf->mm_box.bmmu_idx	= HEADER_BUFFER_IDX(pbi->buffer_wrap[pic_config->BUF_index]);
				vf->mm_box.mmu_box	= pbi->mmu_box;
				vf->mm_box.mmu_idx	= pbi->buffer_wrap[pic_config->index];
			}
		}

		if (pbi->enable_fence) {
			/* fill fence information. */
			if (pbi->fence_usage == FENCE_USE_FOR_DRIVER)
				vf->fence	= pic_config->fence;
		}

#ifdef MULTI_INSTANCE_SUPPORT
		if (vdec_frame_based(pvdec)) {
			vf->pts = pic_config->pts;
			vf->pts_us64 = pic_config->pts64;

			if (pbi->is_used_v4l && v4l_bitstream_id_enable)
				vf->timestamp = pic_config->timestamp;
			else
				vf->timestamp = pic_config->pts64;

			if (vf->pts != 0 || vf->pts_us64 != 0) {
				pts_valid = 1;
				pts_us64_valid = 1;
			} else {
				pts_valid = 0;
				pts_us64_valid = 0;
			}
		} else
#endif
		/* if (pts_lookup_offset(PTS_TYPE_VIDEO,
		 *   stream_offset, &vf->pts, 0) != 0) {
		 */
		if ((pvdec->vbuf.no_parser == 0) || (pvdec->vbuf.use_ptsserv)) {
			if (pts_lookup_offset_us64
				(PTS_TYPE_VIDEO, stream_offset, &vf->pts,
				&frame_size, 0,
				&vf->pts_us64) != 0) {
#ifdef DEBUG_PTS
				pbi->pts_missed++;
#endif
				vf->pts = 0;
				vf->pts_us64 = 0;
				pts_valid = 0;
				pts_us64_valid = 0;
			} else {
#ifdef DEBUG_PTS
				pbi->pts_hit++;
#endif
				pts_valid = 1;
				pts_us64_valid = 1;
			}
		}

		fill_frame_info(pbi, pic_config, frame_size, vf->pts);
		vf->dec_set_screen_mode = pvdec->screen_mode;

		pts_save = vf->pts;
		pts_us64_save = vf->pts_us64;
		if (pbi->is_used_v4l || pbi->pts_unstable) {
			frame_duration_adapt(pbi, vf, pts_valid);
			if (pbi->duration_from_pts_done) {
				pbi->pts_mode = PTS_NONE_REF_USE_DURATION;
			} else {
				if (pts_valid || pts_us64_valid)
					pbi->pts_mode = PTS_NORMAL;
			}
		}

		if ((pbi->pts_mode == PTS_NORMAL) && (vf->pts != 0)
			&& pbi->get_frame_dur) {
			int pts_diff = (int)vf->pts - pbi->last_lookup_pts;

			if (pts_diff < 0) {
				pbi->pts_mode_switching_count++;
				pbi->pts_mode_recovery_count = 0;

				if (pbi->pts_mode_switching_count >=
					PTS_MODE_SWITCHING_THRESHOLD) {
					pbi->pts_mode =
						PTS_NONE_REF_USE_DURATION;
					pr_info
					("HEVC: switch to n_d mode.\n");
				}

			} else {
				int p = PTS_MODE_SWITCHING_RECOVERY_THRESHOLD;

				pbi->pts_mode_recovery_count++;
				if (pbi->pts_mode_recovery_count > p) {
					pbi->pts_mode_switching_count = 0;
					pbi->pts_mode_recovery_count = 0;
				}
			}
		}

		if (vf->pts != 0)
			pbi->last_lookup_pts = vf->pts;

		if ((pbi->pts_mode == PTS_NONE_REF_USE_DURATION)
			&& (slice_type != KEY_FRAME))
			vf->pts = pbi->last_pts + DUR2PTS(pbi->frame_dur);
		pbi->last_pts = vf->pts;

		if (vf->pts_us64 != 0)
			pbi->last_lookup_pts_us64 = vf->pts_us64;

		if ((pbi->pts_mode == PTS_NONE_REF_USE_DURATION)
			&& (slice_type != KEY_FRAME)) {
			vf->pts_us64 =
				pbi->last_pts_us64 +
				(DUR2PTS(pbi->frame_dur) * 100 / 9);
		}
		pbi->last_pts_us64 = vf->pts_us64;

		if (pbi->pts_mode == PTS_NONE_REF_USE_DURATION) {
			vf->disp_pts = vf->pts;
			vf->disp_pts_us64 = vf->pts_us64;
			vf->pts = pts_save;
			vf->pts_us64 = pts_us64_save;
		} else {
			vf->disp_pts = 0;
			vf->disp_pts_us64 = 0;
		}

		vf->index = 0xff00 | pic_config->index;

		if (pic_config->double_write_mode & 0x10) {
			/* double write only */
			vf->compBodyAddr = 0;
			vf->compHeadAddr = 0;
#ifdef VP9_10B_MMU_DW
			vf->dwBodyAddr = 0;
			vf->dwHeadAddr = 0;
#endif
		} else {
			if (pbi->mmu_enable) {
				vf->compBodyAddr = 0;
				vf->compHeadAddr = pic_config->header_adr;
#ifdef VP9_10B_MMU_DW
				vf->dwBodyAddr = 0;
				vf->dwHeadAddr = 0;
				if (pic_config->double_write_mode & 0x20) {
					u32 mode = pic_config->double_write_mode & 0xf;
					if (mode == 5 || mode == 3)
						vf->dwHeadAddr = pic_config->header_dw_adr;
					else if ((mode == 1 || mode == 2 || mode == 4)
					&& (debug & VP9_DEBUG_OUT_PTS) == 0) {
						vf->compHeadAddr = pic_config->header_dw_adr;
						vp9_print(pbi, 0, "Use dw mmu for display\n");
					}
				}
#endif
			} else {
				/*vf->compBodyAddr = pic_config->mc_y_adr;
				 *vf->compHeadAddr = pic_config->mc_y_adr +
				 *pic_config->comp_body_size; */
				/*head adr*/
			}
			vf->canvas0Addr = vf->canvas1Addr = 0;
		}
		if (pic_config->double_write_mode &&
			(pic_config->double_write_mode & 0x20) == 0) {
			vf->type = VIDTYPE_PROGRESSIVE |
				VIDTYPE_VIU_FIELD;
			vf->type |= nv_order;
			if ((pic_config->double_write_mode == 3 ||
				pic_config->double_write_mode == 5) &&
				((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) ||
				!IS_8K_SIZE(pic_config->y_crop_width, pic_config->y_crop_height))) {
				vf->type |= VIDTYPE_COMPRESS;
				if (pbi->mmu_enable)
					vf->type |= VIDTYPE_SCATTER;
			}
#ifdef MULTI_INSTANCE_SUPPORT
			if (pbi->m_ins_flag) {
				vf->canvas0Addr = vf->canvas1Addr = -1;
				vf->plane_num = 2;
				vf->canvas0_config[0] =
					pic_config->canvas_config[0];
				vf->canvas0_config[1] =
					pic_config->canvas_config[1];
				vf->canvas1_config[0] =
					pic_config->canvas_config[0];
				vf->canvas1_config[1] =
					pic_config->canvas_config[1];

			} else
#endif
				vf->canvas0Addr = vf->canvas1Addr =
					spec2canvas(pic_config);
		} else {
			vf->canvas0Addr = vf->canvas1Addr = 0;
			vf->type = VIDTYPE_COMPRESS | VIDTYPE_VIU_FIELD;
			if (pbi->mmu_enable)
				vf->type |= VIDTYPE_SCATTER;
		}

		switch (pic_config->bit_depth) {
		case VPX_BITS_8:
			vf->bitdepth = BITDEPTH_Y8 |
				BITDEPTH_U8 | BITDEPTH_V8;
			break;
		case VPX_BITS_10:
		case VPX_BITS_12:
			vf->bitdepth = BITDEPTH_Y10 |
				BITDEPTH_U10 | BITDEPTH_V10;
			break;
		default:
			vf->bitdepth = BITDEPTH_Y10 |
				BITDEPTH_U10 | BITDEPTH_V10;
			break;
		}
		if ((vf->type & VIDTYPE_COMPRESS) == 0)
			vf->bitdepth =
				BITDEPTH_Y8 | BITDEPTH_U8 | BITDEPTH_V8;
		if (pic_config->bit_depth == VPX_BITS_8)
			vf->bitdepth |= BITDEPTH_SAVING_MODE;

		vf->width = pic_config->y_crop_width /
			get_double_write_ratio(
				pic_config->double_write_mode & 0xf);
		vf->height = pic_config->y_crop_height /
			get_double_write_ratio(
				pic_config->double_write_mode & 0xf);
		if (force_w_h != 0) {
			vf->width = (force_w_h >> 16) & 0xffff;
			vf->height = force_w_h & 0xffff;
		}
		if ((pic_config->double_write_mode & 0x20) &&
			((pic_config->double_write_mode & 0xf) == 2 ||
			(pic_config->double_write_mode & 0xf) == 4)) {
			vf->compWidth = pic_config->y_crop_width /
				get_double_write_ratio(
					pic_config->double_write_mode & 0xf);
			vf->compHeight = pic_config->y_crop_height /
				get_double_write_ratio(
					pic_config->double_write_mode & 0xf);
		} else {
			vf->compWidth = pic_config->y_crop_width;
			vf->compHeight = pic_config->y_crop_height;
		}
#ifdef OW_TRIPLE_WRITE
		if (!pic_config->double_write_mode && pic_config->triple_write_mode) {
			vf->type |= nv_order;		//nv12 flag
			vf->canvas0_config[0] = pic_config->tw_canvas_config[0];
			vf->canvas0_config[1] = pic_config->tw_canvas_config[1];
			vf->canvas1_config[0] = pic_config->tw_canvas_config[0];
			vf->canvas1_config[1] = pic_config->tw_canvas_config[1];
			vf->width = pic_config->y_crop_width /
				get_double_write_ratio(pic_config->triple_write_mode & 0xf);  //tw same ratio defined with dw
			vf->height = pic_config->y_crop_height /
				get_double_write_ratio(pic_config->triple_write_mode & 0xf);
			vp9_print(pbi, 0, "output triple write w %d, h %d bitdepth %s\n",
				vf->width, vf->height, vf->canvas0_config[0].bit_depth?"10":"8");
		}
#endif
		set_frame_info(pbi, vf, pic_config);
		if (force_fps & 0x100) {
			u32 rate = force_fps & 0xff;

			if (rate)
				vf->duration = 96000/rate;
			else
				vf->duration = 0;
		}

		if (pbi->high_bandwidth_flag) {
			vf->flag |= VFRAME_FLAG_HIGH_BANDWIDTH;
		}
		if (pbi->front_back_mode != 1)
			update_vf_memhandle(pbi, vf, pic_config);
		if (vdec_stream_based(pvdec) && (!pvdec->vbuf.use_ptsserv)) {
			vf->pts_us64 = stream_offset;
			vf->pts = 0;
		}
		if ((debug & VP9_DEBUG_OUT_PTS) != 0) {
			pr_info
			("VP9 dec out pts: pts_mode=%d,dur=%d,pts(%d,%lld,%lld)(%d,%lld)\n",
			pbi->pts_mode, pbi->frame_dur, vf->pts,
			vf->pts_us64, vf->timestamp, pts_save,
			pts_us64_save);
		}
		if (!(pic_config->y_crop_width == 196
		&& pic_config->y_crop_height == 196
		&& (debug & VP9_DEBUG_NO_TRIGGER_FRAME) == 0
		&& (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_TXLX))) {
			struct vdec_info tmp4x;

			inc_vf_ref(pbi, pic_config->index);
			if (pbi->front_back_mode != 1)
				decoder_do_frame_check(pvdec, vf);
			vdec_vframe_ready(pvdec, vf);
			kfifo_put(&pbi->display_q, (const struct vframe_s *)vf);
			ATRACE_COUNTER(pbi->trace.pts_name, vf->pts);
			ATRACE_COUNTER(pbi->trace.new_q_name, kfifo_len(&pbi->newframe_q));
			ATRACE_COUNTER(pbi->trace.disp_q_name, kfifo_len(&pbi->display_q));
			pbi->vf_pre_count++;
			pbi_update_gvs(pbi, pic_config);
			/*count info*/
			if (pbi->chunk)
				pbi->curr_pic_offset += pbi->chunk->size;
			else
				pbi->curr_pic_offset = stream_offset;
			vdec_count_info(pbi->gvs, 0, pbi->curr_pic_offset);
			if (stream_offset) {
				if (slice_type == KEY_FRAME) {
					pbi->gvs->i_decoded_frames++;
				} else if (slice_type == INTER_FRAME) {
					pbi->gvs->p_decoded_frames++;
				} else if (slice_type == FRAME_TYPES) {
					pbi->gvs->b_decoded_frames++;
				}
			}
			memcpy(&tmp4x, pbi->gvs, sizeof(struct vdec_info));
			tmp4x.bit_depth_luma = pbi->vp9_param.p.bit_depth;
			tmp4x.bit_depth_chroma = pbi->vp9_param.p.bit_depth;
			tmp4x.double_write_mode = pic_config->double_write_mode;
			vdec_fill_vdec_frame(pvdec, &pbi->vframe_qos, &tmp4x,
				vf, pic_config->hw_decode_time);
			pvdec->vdec_fps_detec(pvdec->id);
			if (without_display_mode == 0) {
				if (pbi->is_used_v4l) {
					if (v4l2_ctx->is_stream_off) {
						vvp9_vf_put(vvp9_vf_get(pbi), pbi);
					} else {
						aml_buf->task->submit(aml_buf->task, TASK_TYPE_DEC);
					}
				} else {
					vf_notify_receiver(pbi->provider_name,
						VFRAME_EVENT_PROVIDER_VFRAME_READY, NULL);
				}
			} else {
				vvp9_vf_put(vvp9_vf_get(pbi), pbi);
			}
		} else {
			pbi->stat |= VP9_TRIGGER_FRAME_DONE;
			hevc_source_changed(VFORMAT_VP9, 196, 196, 30);
			vp9_print(pbi, 0, "[%s %d] drop trigger frame width %d height %d  state 0x%x\n",
				__func__, __LINE__, vf->width,
				vf->height, pbi->stat);
		}
	}

	return 0;
}

static int notify_v4l_eos(struct vdec_s *vdec)
{
	struct VP9Decoder_s *hw = (struct VP9Decoder_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vframe_s *vf = &hw->vframe_dummy;
	struct aml_buf *aml_buf = NULL;
	int index = INVALID_IDX;
	ulong expires;

	if (hw->eos) {
		if (hw->is_used_v4l) {
			expires = jiffies + msecs_to_jiffies(2000);
			while (INVALID_IDX == (index = v4l_get_free_fb(hw))) {
				if (time_after(jiffies, expires) ||
					v4l2_m2m_num_dst_bufs_ready(ctx->m2m_ctx))
					break;
			}

			if (index == INVALID_IDX) {
				ctx->fb_ops.query(&ctx->fb_ops, &hw->fb_token);
				if (ctx->fb_ops.alloc(&ctx->fb_ops, hw->fb_token, &aml_buf, AML_FB_REQ_DEC) < 0) {
					vp9_err(hw, 0, "[%d] EOS get free buff fail.\n", ctx->id);
					return -1;
				}
			}
		}

		vf->type		|= VIDTYPE_V4L_EOS;
		vf->timestamp		= ULONG_MAX;
		vf->flag		= VFRAME_FLAG_EMPTY_FRAME_V4L;
		vf->v4l_mem_handle	= (index == INVALID_IDX) ? (ulong)aml_buf :
					hw->m_BUF[index].v4l_ref_buf_addr;
		aml_buf = (struct aml_buf *)vf->v4l_mem_handle;

		vdec_vframe_ready(vdec, vf);
		kfifo_put(&hw->display_q, (const struct vframe_s *)vf);

		if (hw->is_used_v4l)
			aml_buf->task->submit(aml_buf->task, TASK_TYPE_DEC);
		else
			vf_notify_receiver(vdec->vf_provider_name,
				VFRAME_EVENT_PROVIDER_VFRAME_READY, NULL);

		vp9_print(hw, 0, "[%d] VP9 EOS notify.\n", (hw->is_used_v4l)?ctx->id:vdec->id);
	}

	return 0;
}

static void get_rpm_param(struct VP9Decoder_s *pbi, union param_u *params)
{
	int i;
	unsigned int data32;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "enter %s\n", __func__);
	for (i = 0; i < 128; i++) {
		do {
			data32 = READ_VREG(RPM_CMD_REG);
			/*pr_info("%x\n", data32);*/
		} while ((data32 & 0x10000) == 0);
		params->l.data[i] = data32&0xffff;
		/*pr_info("%x\n", data32);*/
		WRITE_VREG(RPM_CMD_REG, 0);
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "leave %s\n", __func__);
}
static void debug_buffer_mgr_more(struct VP9Decoder_s *pbi)
{
	int i;

	if (!(debug & VP9_DEBUG_BUFMGR_MORE))
		return;
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "vp9_param: (%d)\n", pbi->slice_idx);
	for (i = 0; i < (RPM_END-RPM_BEGIN); i++) {
		if ((i & 0xf) == 0)
			vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "%04x ", pbi->vp9_param.l.data[i]);
		else
			vp9_print_cont(pbi, VP9_DEBUG_BUFMGR_MORE, "%04x ", pbi->vp9_param.l.data[i]);
		if (((i + 1) & 0xf) == 0)
			vp9_print_cont(pbi, VP9_DEBUG_BUFMGR_MORE, "\n");
	}
	vp9_print_cont(pbi, VP9_DEBUG_BUFMGR_MORE, "\n");
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "\n");
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "=============param==========\n");
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "profile               %x\n", pbi->vp9_param.p.profile);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "show_existing_frame   %x\n",
		pbi->vp9_param.p.show_existing_frame);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "frame_to_show_idx     %x\n",
		pbi->vp9_param.p.frame_to_show_idx);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "frame_type            %x\n", pbi->vp9_param.p.frame_type);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "show_frame            %x\n", pbi->vp9_param.p.show_frame);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "e.r.r.o.r_resilient_mode  %x\n",
		pbi->vp9_param.p.error_resilient_mode);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "intra_only            %x\n", pbi->vp9_param.p.intra_only);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "display_size_present  %x\n",
		pbi->vp9_param.p.display_size_present);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "reset_frame_context   %x\n",
		pbi->vp9_param.p.reset_frame_context);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "refresh_frame_flags   %x\n",
		pbi->vp9_param.p.refresh_frame_flags);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "bit_depth             %x\n", pbi->vp9_param.p.bit_depth);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "width                 %x\n", pbi->vp9_param.p.width);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "height                %x\n", pbi->vp9_param.p.height);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "display_width         %x\n", pbi->vp9_param.p.display_width);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "display_height        %x\n", pbi->vp9_param.p.display_height);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "ref_info              %x\n", pbi->vp9_param.p.ref_info);
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "same_frame_size       %x\n", pbi->vp9_param.p.same_frame_size);
	if (!(debug & VP9_DEBUG_DBG_LF_PRINT))
		return;
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "mode_ref_delta_enabled: 0x%x\n",
		pbi->vp9_param.p.mode_ref_delta_enabled);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "sharpness_level: 0x%x\n",
		pbi->vp9_param.p.sharpness_level);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "ref_deltas: 0x%x, 0x%x, 0x%x, 0x%x\n",
		pbi->vp9_param.p.ref_deltas[0], pbi->vp9_param.p.ref_deltas[1],
		pbi->vp9_param.p.ref_deltas[2], pbi->vp9_param.p.ref_deltas[3]);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "mode_deltas: 0x%x, 0x%x\n", pbi->vp9_param.p.mode_deltas[0],
		pbi->vp9_param.p.mode_deltas[1]);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "filter_level: 0x%x\n", pbi->vp9_param.p.filter_level);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "seg_enabled: 0x%x\n", pbi->vp9_param.p.seg_enabled);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "seg_abs_delta: 0x%x\n", pbi->vp9_param.p.seg_abs_delta);
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "seg_lf_feature_enabled: 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n",
		(pbi->vp9_param.p.seg_lf_info[0]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[1]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[2]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[3]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[4]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[5]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[6]>>15 & 1),
		(pbi->vp9_param.p.seg_lf_info[7]>>15 & 1));
	vp9_print(pbi, VP9_DEBUG_DBG_LF_PRINT, "seg_lf_feature_data: 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x 0x%x\n",
		(pbi->vp9_param.p.seg_lf_info[0] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[1] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[2] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[3] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[4] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[5] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[6] & 0x13f),
		(pbi->vp9_param.p.seg_lf_info[7] & 0x13f));
}

static int recycle_mmu_buf_tail(struct VP9Decoder_s *pbi,
		bool check_dma)
{
	struct VP9_Common_s *const cm = &pbi->common;

	if (pbi->used_4k_num == -1) {
		pbi->used_4k_num =
			READ_VREG(HEVC_SAO_MMU_STATUS) >> 16;
	}
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
		"pic index %d page_start %d\n",
		cm->cur_fb_idx_mmu, pbi->used_4k_num);

	if (check_dma)
		hevc_mmu_dma_check(hw_to_vdec(pbi));

	if (pbi->is_used_v4l) {
		int index = cm->cur_fb_idx_mmu;
		struct internal_comp_buf *ibuf =
			index_to_icomp_buf(pbi, index);

		decoder_mmu_box_free_idx_tail(
				ibuf->mmu_box,
				ibuf->index,
				pbi->used_4k_num);
	} else {
		decoder_mmu_box_free_idx_tail(
				pbi->mmu_box,
				cm->cur_fb_idx_mmu,
				pbi->used_4k_num);
	}

	cm->cur_fb_idx_mmu = INVALID_IDX;
	pbi->used_4k_num = -1;

	return 0;
}

static void vp9_recycle_mmu_buf_tail(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	if (pbi->double_write_mode & 0x10)
		return;
	if (cm->cur_fb_idx_mmu != INVALID_IDX) {
		recycle_mmu_buf_tail(pbi,
			((pbi->used_4k_num == -1) &&
			pbi->m_ins_flag) ? 1 : 0);
	}
}

#ifdef MULTI_INSTANCE_SUPPORT
static void vp9_recycle_mmu_buf(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;

	if (pbi->is_used_v4l)
		return;

	if (pbi->double_write_mode & 0x10)
		return;
	if (cm->cur_fb_idx_mmu != INVALID_IDX) {
		decoder_mmu_box_free_idx(pbi->mmu_box,
			cm->cur_fb_idx_mmu);

		cm->cur_fb_idx_mmu = INVALID_IDX;
		pbi->used_4k_num = -1;
	}
}

void vp9_recycle_mmu_work(struct work_struct *work)
{
	struct VP9Decoder_s *pbi = container_of(work,
		struct VP9Decoder_s, recycle_mmu_work);

	if (pbi)
		vp9_recycle_mmu_buf(pbi);
}
#endif

static void dec_again_process(struct VP9Decoder_s *pbi)
{
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1)
		amhevc_stop_f();
	else
#endif
	{
		amhevc_stop();
	}
	pbi->dec_result = DEC_RESULT_AGAIN;
	if (pbi->process_state ==
		PROC_STATE_DECODESLICE) {
		pbi->process_state =
		PROC_STATE_SENDAGAIN;
		if (pbi->mmu_enable) {
			/*
			 * Because vp9_recycle_mmu_buf has sleep function,we can't
			 * call it directly. Use a recycle_mmu_work to substitude it.
			 */
			vdec_schedule_work(&pbi->recycle_mmu_work);
		}
	}

	reset_process_time(pbi);
	vdec_schedule_work(&pbi->work);
}

int continue_decoding(struct VP9Decoder_s *pbi)
{
	int ret;
	int i;
	struct VP9_Common_s *const cm = &pbi->common;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(pbi->v4l2_ctx);
	debug_buffer_mgr_more(pbi);

	if (pbi->is_used_v4l && ctx->param_sets_from_ucode)
		pbi->res_ch_flag = 0;
	bit_depth_luma = pbi->vp9_param.p.bit_depth;
	bit_depth_chroma = pbi->vp9_param.p.bit_depth;

	if ((pbi->vp9_param.p.bit_depth >= VPX_BITS_10) &&
		(get_double_write_mode(pbi) == 0x10)) {
		pbi->fatal_error |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
		vp9_err(pbi, 0, "fatal err, bit_depth %d, unsupport dw 0x10\n",
			pbi->vp9_param.p.bit_depth);
		start_process_time(pbi);
		return -1;
	}

	if (pbi->process_state != PROC_STATE_SENDAGAIN) {
		ret = vp9_bufmgr_process(pbi, &pbi->vp9_param);
		if (!pbi->m_ins_flag)
			pbi->slice_idx++;
	} else {
		union param_u *params = &pbi->vp9_param;
		if (pbi->mmu_enable && ((pbi->double_write_mode & 0x10) == 0)
#ifdef NEW_FB_CODE
			&& (pbi->front_back_mode != 1) && (pbi->front_back_mode != 3)
#endif
		) {
			ret = vp9_alloc_mmu(pbi,
				cm->new_fb_idx,
				params->p.width,
				params->p.height,
				params->p.bit_depth,
				pbi->frame_mmu_map_addr);
			if (ret >= 0)
				cm->cur_fb_idx_mmu = cm->new_fb_idx;
			else
				vp9_err(pbi, 0, "can't alloc need mmu1,idx %d ret =%d\n",
					cm->new_fb_idx,
					ret);

#ifdef VP9_10B_MMU_DW
			if (pbi->dw_mmu_enable && ((pbi->double_write_mode & 0x10) == 0)) {
				ret = vp9_alloc_mmu_dw(pbi,
					cm->new_fb_idx,
					params->p.width,
					params->p.height,
					params->p.bit_depth,
					pbi->frame_mmu_dw_map_addr);
				if (ret < 0)
					vp9_err(pbi, 0, "can't alloc need dw mmu1,idx %d ret =%d\n",
						cm->new_fb_idx,
						ret);
			}
#endif

		} else {
			ret = 0;
		}
		WRITE_VREG(HEVC_PARSER_PICTURE_SIZE,
		(params->p.height << 16) | params->p.width);
	}
	if (ret < 0) {
		vp9_print(pbi, 0, "vp9_bufmgr_process=> %d, VP9_10B_DISCARD_NAL\n",
			ret);
		WRITE_VREG(HEVC_DEC_STATUS_REG, VP9_10B_DISCARD_NAL);
		cm->show_frame = 0;
		if (pbi->mmu_enable) {
			ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
			vp9_recycle_mmu_buf(pbi);
			ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);
		}
#ifdef MULTI_INSTANCE_SUPPORT
		if (pbi->m_ins_flag) {
			reset_process_time(pbi);
			pbi->dec_result = DEC_RESULT_DONE;
#ifdef SUPPORT_FB_DECODING
			if (pbi->used_stage_buf_num == 0)
#endif
#ifdef NEW_FB_CODE
			if (pbi->front_back_mode == 1) {
				amhevc_stop_f();
			}
			else
#endif
			{
				amhevc_stop();
			}
			vdec_schedule_work(&pbi->work);
		}
#endif
		return ret;
	} else if (ret == 0) {
		struct PIC_BUFFER_CONFIG_s *cur_pic_config
			= &cm->cur_frame->buf;
		cur_pic_config->decode_idx = pbi->frame_count;

#ifdef NEW_FRONT_BACK_CODE
		if (pbi->front_back_mode) {
			int ii,j;
			for (ii = 0; ii < REFS_PER_FRAME; ii++)
				cur_pic_config->pic_refs[ii] = cm->frame_refs[ii].buf;
			mutex_lock(&pbi->fb_mutex);
			cur_pic_config->backend_ref = 1;
			for (j = 0; j < REFS_PER_FRAME; j++) {
				if (cur_pic_config->pic_refs[j])
				  cur_pic_config->pic_refs[j]->backend_ref++;
			}
			mutex_unlock(&pbi->fb_mutex);
		}
#endif

		if (pbi->process_state != PROC_STATE_SENDAGAIN) {
			if (!pbi->m_ins_flag) {
				pbi->frame_count++;
				decode_frame_count[pbi->index]
					= pbi->frame_count;
			}
#ifdef MULTI_INSTANCE_SUPPORT
			if (pbi->chunk) {
				cur_pic_config->pts = pbi->chunk->pts;
				cur_pic_config->pts64 = pbi->chunk->pts64;

				if (pbi->is_used_v4l && !v4l_bitstream_id_enable)
					cur_pic_config->pts64 = pbi->chunk->timestamp;
			}
#endif
		}
		/*pr_info("Decode Frame Data %d\n", pbi->frame_count);*/
		ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_REGISTER_START);
#ifdef NEW_FRONT_BACK_CODE
		if (efficiency_mode == 0 &&
			(pbi->front_back_mode == 1 || pbi->front_back_mode == 3)) {
			config_pic_size_fb(pbi, pbi->vp9_param.p.bit_depth);
			if (cur_pic_config->pic_refs[0])
				config_mc_buffer_fb(pbi, pbi->vp9_param.p.bit_depth);
			config_mcrcc_axi_hw_fb(pbi);
			config_sao_hw_fb(pbi);
			config_loop_filter_hw(pbi, &pbi->vp9_param);
		}
#endif

#ifdef NEW_FRONT_BACK_CODE
		if (pbi->front_back_mode != 1 && pbi->front_back_mode != 3)
#endif
		config_pic_size(pbi, pbi->vp9_param.p.bit_depth);

		if ((pbi->common.frame_type != KEY_FRAME)
			&& (!pbi->common.intra_only)) {
#ifdef NEW_FRONT_BACK_CODE
			if (pbi->front_back_mode != 1 && pbi->front_back_mode != 3)
#endif
			config_mc_buffer(pbi, pbi->vp9_param.p.bit_depth);
#ifdef SUPPORT_FB_DECODING
			if (pbi->used_stage_buf_num == 0)
#endif
				config_mpred_hw(pbi);
		} else {
#ifdef SUPPORT_FB_DECODING
			if (pbi->used_stage_buf_num == 0)
#endif
				clear_mpred_hw(pbi);
		}

#ifdef MCRCC_ENABLE
#ifdef NEW_FRONT_BACK_CODE
		if (pbi->front_back_mode != 1 && pbi->front_back_mode != 3) {
#endif
		if (mcrcc_cache_alg_flag)
			config_mcrcc_axi_hw_new(pbi);
		else
			config_mcrcc_axi_hw(pbi);
#ifdef NEW_FRONT_BACK_CODE
		}
#endif
#endif
#ifdef NEW_FRONT_BACK_CODE
		if (pbi->front_back_mode != 1 && pbi->front_back_mode != 3)
#endif
		config_sao_hw(pbi, &pbi->vp9_param);

	if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5) && !pbi->front_back_mode)	{
		// Disable interface which will reset history -- can be match with Dual result with RESET
			WRITE_VREG(HEVC_PARSER_IF_CONTROL,
					//	(1 << 8) | // sao_sw_pred_enable
					  (1 << 5) | // parser_sao_if_en
					  (1 << 2) | // parser_mpred_if_en
					  (0 << 0) // parser_scaler_if_en
					);
			WRITE_VREG(HEVC_PARSER_IF_CONTROL,
					//	(1 << 8) | // sao_sw_pred_enable
					  (1 << 5) | // parser_sao_if_en
					  (1 << 2) | // parser_mpred_if_en
					  (1 << 0) // parser_scaler_if_en
					);
		}

#ifdef VP9_LPF_LVL_UPDATE
#ifdef NEW_FRONT_BACK_CODE
		if (pbi->front_back_mode != 1) {
#endif
		/*
		* Get loop filter related picture level parameters from Parser
		*/
		pbi->lf->mode_ref_delta_enabled = pbi->vp9_param.p.mode_ref_delta_enabled;
		pbi->lf->sharpness_level = pbi->vp9_param.p.sharpness_level;
		for (i = 0; i < 4; i++)
			pbi->lf->ref_deltas[i] = pbi->vp9_param.p.ref_deltas[i];
		for (i = 0; i < 2; i++)
			pbi->lf->mode_deltas[i] = pbi->vp9_param.p.mode_deltas[i];
		pbi->default_filt_lvl = pbi->vp9_param.p.filter_level;
		pbi->seg_4lf->enabled = pbi->vp9_param.p.seg_enabled;
		pbi->seg_4lf->abs_delta = pbi->vp9_param.p.seg_abs_delta;
		for (i = 0; i < MAX_SEGMENTS; i++)
			pbi->seg_4lf->feature_mask[i] = (pbi->vp9_param.p.seg_lf_info[i] &
			0x8000) ? (1 << SEG_LVL_ALT_LF) : 0;
		for (i = 0; i < MAX_SEGMENTS; i++)
			pbi->seg_4lf->feature_data[i][SEG_LVL_ALT_LF]
			= (pbi->vp9_param.p.seg_lf_info[i]
			& 0x100) ? -(pbi->vp9_param.p.seg_lf_info[i]
			& 0x3f) : (pbi->vp9_param.p.seg_lf_info[i] & 0x3f);
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
			/*Set pipeline mode*/
			uint32_t lpf_data32 = READ_VREG(HEVC_DBLK_CFGB);
			/*dblk pipeline mode=1 for performance*/
			if (pbi->vp9_param.p.width >= 1280)
				lpf_data32 |= (0x1 << 4);
			else
				lpf_data32 &= ~(0x3 << 4);
			WRITE_VREG(HEVC_DBLK_CFGB, lpf_data32);
		}
		/*
		* Update loop filter Thr/Lvl table for every frame
		*/
		/*pr_info
		("vp9_loop_filter (run before every frame decoding start)\n");*/
		vp9_loop_filter_frame_init(pbi, pbi->seg_4lf,
			pbi->lfi, pbi->lf, pbi->default_filt_lvl);
#ifdef NEW_FRONT_BACK_CODE
		} else if (!efficiency_mode) {

			WRITE_BACK_RET(pbi);
			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"write system instruction, ins_offset = %d, addr = 0x%x\n",
				pbi->ins_offset, pbi->fr.sys_imem_ptr);
			pbi->sys_imem_ptr = pbi->fr.sys_imem_ptr;
			pbi->sys_imem_ptr_v = pbi->fr.sys_imem_ptr_v;
#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
			if (pbi->ins_offset > 1024) {
				vp9_print(pbi, 0,
					"!!!!!Error!!!!!!!!, ins_offset %d is too big (>512)\n", pbi->ins_offset);
				pbi->ins_offset = 1024;
			} else if (pbi->ins_offset < 512) {
				pbi->ins_offset = 512;
				WRITE_BACK_RET(pbi);
			}
			memcpy(pbi->sys_imem_ptr_v, (void*)(&pbi->instruction[0]), pbi->ins_offset*4);
			//pbi->ins_offset = 0; //for next slice
			//copyToDDR_32bits(hevc->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
			pbi->sys_imem_ptr += 4 * FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
			pbi->sys_imem_ptr_v += 4 * FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#else
			if (pbi->ins_offset > 256) {
				vp9_print(pbi, 0,
					"!!!!!Error!!!!!!!!, ins_offset %d is too big (>256)\n", pbi->ins_offset);
				pbi->ins_offset = 256;
			}
			memcpy(pbi->sys_imem_ptr_v, (void*)(&pbi->instruction[0]), pbi->ins_offset*4);
			//pbi->ins_offset = 0; //for next slice
			//copyToDDR_32bits(hevc->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
			pbi->sys_imem_ptr += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
			pbi->sys_imem_ptr_v += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#endif
			if (pbi->sys_imem_ptr >= pbi->fb_buf_sys_imem.buf_end) {
				vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
					"sys_imem_ptr is 0x%x, wrap around\n", pbi->sys_imem_ptr);
				pbi->sys_imem_ptr = pbi->fb_buf_sys_imem.buf_start;
				pbi->sys_imem_ptr_v = pbi->fb_buf_sys_imem_addr;
			}

			if (pbi->front_back_mode == 1) {
				//WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 8);
				//WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, hevc->sys_imem_ptr);
				//imem_count++;
				WRITE_VREG(DOS_HEVC_STALL_START, 0); // disable stall
			}
		}
#endif
#endif
		pbi->start_decoder_flag = 1;
		/*pr_info("HEVC_DEC_STATUS_REG <= VP9_10B_DECODE_SLICE\n");*/
		WRITE_VREG(HEVC_DEC_STATUS_REG, VP9_10B_DECODE_SLICE);
	} else {
		vp9_print(pbi, 0, "Skip search next start code\n");
		cm->prev_fb_idx = INVALID_IDX;
		pbi->start_decoder_flag = 1;
		/*skip, search next start code*/
		WRITE_VREG(HEVC_DEC_STATUS_REG, VP9_10B_DECODE_SLICE);
	}
	pbi->process_state = PROC_STATE_DECODESLICE;
	if (pbi->mmu_enable && ((pbi->double_write_mode & 0x10) == 0)) {
		if (pbi->last_put_idx < pbi->used_buf_num) {
			struct RefCntBuffer_s *frame_bufs =
				cm->buffer_pool->frame_bufs;
			int i = pbi->last_put_idx;
			/*free not used buffers.*/
			if ((frame_bufs[i].ref_count == 0) &&
				(frame_bufs[i].buf.vf_ref == 0) &&
#ifdef NEW_FRONT_BACK_CODE
				(frame_bufs[i].buf.backend_ref == 0) &&
#endif
				(frame_bufs[i].buf.index != -1)) {
				if (pbi->is_used_v4l) {
					struct internal_comp_buf *ibuf =
						index_to_icomp_buf(pbi, i);
					ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
					decoder_mmu_box_free_idx(ibuf->mmu_box, ibuf->index);
					ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);
				} else {
					ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
					decoder_mmu_box_free_idx(pbi->mmu_box, i);
					ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);

#ifdef VP9_10B_MMU_DW
					if (pbi->dw_mmu_enable)
						decoder_mmu_box_free_idx(pbi->mmu_box_dw, i);
#endif

				}
			}
			pbi->last_put_idx = -1;
		}
	}
	ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_REGISTER_END);
	start_process_time(pbi);
	return ret;
}

static void fill_frame_info(struct VP9Decoder_s *pbi,
	struct PIC_BUFFER_CONFIG_s *frame,
	unsigned int framesize,
	unsigned int pts)
{
	struct vframe_qos_s *vframe_qos = &pbi->vframe_qos;

	if (frame->slice_type == KEY_FRAME)
		vframe_qos->type = 1;
	else if (frame->slice_type == INTER_FRAME)
		vframe_qos->type = 2;
/*
#define SHOW_QOS_INFO
*/
	if (input_frame_based(hw_to_vdec(pbi)))
		vframe_qos->size = frame->frame_size2;
	else
		vframe_qos->size = framesize;
	vframe_qos->pts = pts;
#ifdef SHOW_QOS_INFO
	vp9_print(pbi, 0, "slice:%d\n", frame->slice_type);
#endif
	vframe_qos->max_mv = frame->max_mv;
	vframe_qos->avg_mv = frame->avg_mv;
	vframe_qos->min_mv = frame->min_mv;
#ifdef SHOW_QOS_INFO
	vp9_print(pbi, 0, "mv: max:%d,  avg:%d, min:%d\n",
			vframe_qos->max_mv,
			vframe_qos->avg_mv,
			vframe_qos->min_mv);
#endif
	vframe_qos->max_qp = frame->max_qp;
	vframe_qos->avg_qp = frame->avg_qp;
	vframe_qos->min_qp = frame->min_qp;
#ifdef SHOW_QOS_INFO
	vp9_print(pbi, 0, "qp: max:%d,  avg:%d, min:%d\n",
			vframe_qos->max_qp,
			vframe_qos->avg_qp,
			vframe_qos->min_qp);
#endif
	vframe_qos->max_skip = frame->max_skip;
	vframe_qos->avg_skip = frame->avg_skip;
	vframe_qos->min_skip = frame->min_skip;
#ifdef SHOW_QOS_INFO
	vp9_print(pbi, 0, "skip: max:%d,	avg:%d, min:%d\n",
			vframe_qos->max_skip,
			vframe_qos->avg_skip,
			vframe_qos->min_skip);
#endif
	vframe_qos->num++;
}

/* only when we decoded one field or one frame,
we can call this function to get qos info*/
static void get_picture_qos_info(struct VP9Decoder_s *pbi)
{
	struct PIC_BUFFER_CONFIG_s *frame = &pbi->cur_buf->buf;
	struct vdec_s *vdec = hw_to_vdec(pbi);

	if (!frame)
		return;
	if (vdec->mvfrm) {
		frame->frame_size2 = vdec->mvfrm->frame_size;
		frame->hw_decode_time =
		local_clock() - vdec->mvfrm->hw_decode_start;
	}

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_G12A) {
		unsigned char a[3];
		unsigned char i, j, t;
		unsigned long  data;

		data = READ_VREG(HEVC_MV_INFO);
		if (frame->slice_type == KEY_FRAME)
			data = 0;
		a[0] = data & 0xff;
		a[1] = (data >> 8) & 0xff;
		a[2] = (data >> 16) & 0xff;

		for (i = 0; i < 3; i++) {
			for (j = i+1; j < 3; j++) {
				if (a[j] < a[i]) {
					t = a[j];
					a[j] = a[i];
					a[i] = t;
				} else if (a[j] == a[i]) {
					a[i]++;
					t = a[j];
					a[j] = a[i];
					a[i] = t;
				}
			}
		}
		frame->max_mv = a[2];
		frame->avg_mv = a[1];
		frame->min_mv = a[0];

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"mv data %x  a[0]= %x a[1]= %x a[2]= %x\n",
			data, a[0], a[1], a[2]);

		data = READ_VREG(HEVC_QP_INFO);
		a[0] = data & 0x1f;
		a[1] = (data >> 8) & 0x3f;
		a[2] = (data >> 16) & 0x7f;

		for (i = 0; i < 3; i++) {
			for (j = i+1; j < 3; j++) {
				if (a[j] < a[i]) {
					t = a[j];
					a[j] = a[i];
					a[i] = t;
				} else if (a[j] == a[i]) {
					a[i]++;
					t = a[j];
					a[j] = a[i];
					a[i] = t;
				}
			}
		}
		frame->max_qp = a[2];
		frame->avg_qp = a[1];
		frame->min_qp = a[0];

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"qp data %x  a[0]= %x a[1]= %x a[2]= %x\n",
			data, a[0], a[1], a[2]);

		data = READ_VREG(HEVC_SKIP_INFO);
		a[0] = data & 0x1f;
		a[1] = (data >> 8) & 0x3f;
		a[2] = (data >> 16) & 0x7f;

		for (i = 0; i < 3; i++) {
			for (j = i+1; j < 3; j++) {
				if (a[j] < a[i]) {
					t = a[j];
					a[j] = a[i];
					a[i] = t;
				} else if (a[j] == a[i]) {
					a[i]++;
					t = a[j];
					a[j] = a[i];
					a[i] = t;
				}
			}
		}
		frame->max_skip = a[2];
		frame->avg_skip = a[1];
		frame->min_skip = a[0];

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"skip data %x  a[0]= %x a[1]= %x a[2]= %x\n",
			data, a[0], a[1], a[2]);
	} else {
		uint32_t blk88_y_count;
		uint32_t blk88_c_count;
		uint32_t blk22_mv_count;
		uint32_t rdata32;
		int32_t mv_hi;
		int32_t mv_lo;
		uint32_t rdata32_l;
		uint32_t mvx_L0_hi;
		uint32_t mvy_L0_hi;
		uint32_t mvx_L1_hi;
		uint32_t mvy_L1_hi;
		int64_t value;
		uint64_t temp_value;
		int pic_number = frame->decode_idx;

		frame->max_mv = 0;
		frame->avg_mv = 0;
		frame->min_mv = 0;

		frame->max_skip = 0;
		frame->avg_skip = 0;
		frame->min_skip = 0;

		frame->max_qp = 0;
		frame->avg_qp = 0;
		frame->min_qp = 0;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO, "slice_type:%d, poc:%d\n",
			frame->slice_type,
			pic_number);

		/* set rd_idx to 0 */
		WRITE_VREG(HEVC_PIC_QUALITY_CTRL, 0);

		blk88_y_count = READ_VREG(HEVC_PIC_QUALITY_DATA);
		if (blk88_y_count == 0) {

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] NO Data yet.\n",
			pic_number);

			/* reset all counts */
			WRITE_VREG(HEVC_PIC_QUALITY_CTRL, (1<<8));
			return;
		}
		/* qp_y_sum */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] Y QP AVG : %d (%d/%d)\n",
			pic_number, rdata32/blk88_y_count,
			rdata32, blk88_y_count);

		frame->avg_qp = rdata32/blk88_y_count;
		/* intra_y_count */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] Y intra rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_y_count,
			'%', rdata32);

		/* skipped_y_count */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] Y skipped rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_y_count,
			'%', rdata32);

		frame->avg_skip = rdata32*100/blk88_y_count;
		/* coeff_non_zero_y_count */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] Y ZERO_Coeff rate : %d%c (%d)\n",
			pic_number, (100 - rdata32*100/(blk88_y_count*1)),
			'%', rdata32);

		/* blk66_c_count */
		blk88_c_count = READ_VREG(HEVC_PIC_QUALITY_DATA);
		if (blk88_c_count == 0) {
			vp9_print(pbi, VP9_DEBUG_QOS_INFO,
				"[Picture %d Quality] NO Data yet.\n",
				pic_number);
			/* reset all counts */
			WRITE_VREG(HEVC_PIC_QUALITY_CTRL, (1<<8));
			return;
		}
		/* qp_c_sum */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
				"[Picture %d Quality] C QP AVG : %d (%d/%d)\n",
				pic_number, rdata32/blk88_c_count,
				rdata32, blk88_c_count);

		/* intra_c_count */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] C intra rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_c_count,
			'%', rdata32);

		/* skipped_cu_c_count */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] C skipped rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_c_count,
			'%', rdata32);

		/* coeff_non_zero_c_count */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] C ZERO_Coeff rate : %d%c (%d)\n",
			pic_number, (100 - rdata32*100/(blk88_c_count*1)),
			'%', rdata32);

		/* 1'h0, qp_c_max[6:0], 1'h0, qp_c_min[6:0],
		1'h0, qp_y_max[6:0], 1'h0, qp_y_min[6:0] */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] Y QP min : %d\n",
			pic_number, (rdata32>>0)&0xff);

		frame->min_qp = (rdata32>>0)&0xff;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] Y QP max : %d\n",
			pic_number, (rdata32>>8)&0xff);

		frame->max_qp = (rdata32>>8)&0xff;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] C QP min : %d\n",
			pic_number, (rdata32>>16)&0xff);
		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] C QP max : %d\n",
			pic_number, (rdata32>>24)&0xff);

		/* blk22_mv_count */
		blk22_mv_count = READ_VREG(HEVC_PIC_QUALITY_DATA);
		if (blk22_mv_count == 0) {
			vp9_print(pbi, VP9_DEBUG_QOS_INFO,
				"[Picture %d Quality] NO MV Data yet.\n",
				pic_number);
			/* reset all counts */
			WRITE_VREG(HEVC_PIC_QUALITY_CTRL, (1<<8));
			return;
		}
		/* mvy_L1_count[39:32], mvx_L1_count[39:32],
		mvy_L0_count[39:32], mvx_L0_count[39:32] */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);
		/* should all be 0x00 or 0xff */
		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MV AVG High Bits: 0x%X\n",
			pic_number, rdata32);

		mvx_L0_hi = ((rdata32>>0)&0xff);
		mvy_L0_hi = ((rdata32>>8)&0xff);
		mvx_L1_hi = ((rdata32>>16)&0xff);
		mvy_L1_hi = ((rdata32>>24)&0xff);

		/* mvx_L0_count[31:0] */
		rdata32_l = READ_VREG(HEVC_PIC_QUALITY_DATA);
		temp_value = mvx_L0_hi;
		temp_value = (temp_value << 32) | rdata32_l;

		if (mvx_L0_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;

		value = div_s64(value, blk22_mv_count);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVX_L0 AVG : %d (%lld/%d)\n",
			pic_number, (int)value,
			value, blk22_mv_count);

		frame->avg_mv = value;

		/* mvy_L0_count[31:0] */
		rdata32_l = READ_VREG(HEVC_PIC_QUALITY_DATA);
		temp_value = mvy_L0_hi;
		temp_value = (temp_value << 32) | rdata32_l;

		if (mvy_L0_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVY_L0 AVG : %d (%lld/%d)\n",
			pic_number, rdata32_l/blk22_mv_count,
			value, blk22_mv_count);

		/* mvx_L1_count[31:0] */
		rdata32_l = READ_VREG(HEVC_PIC_QUALITY_DATA);
		temp_value = mvx_L1_hi;
		temp_value = (temp_value << 32) | rdata32_l;
		if (mvx_L1_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVX_L1 AVG : %d (%lld/%d)\n",
			pic_number, rdata32_l/blk22_mv_count,
			value, blk22_mv_count);

		/* mvy_L1_count[31:0] */
		rdata32_l = READ_VREG(HEVC_PIC_QUALITY_DATA);
		temp_value = mvy_L1_hi;
		temp_value = (temp_value << 32) | rdata32_l;
		if (mvy_L1_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVY_L1 AVG : %d (%lld/%d)\n",
			pic_number, rdata32_l/blk22_mv_count,
			value, blk22_mv_count);

		/* {mvx_L0_max, mvx_L0_min} // format : {sign, abs[14:0]}  */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);
		mv_hi = (rdata32>>16)&0xffff;
		if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVX_L0 MAX : %d\n",
			pic_number, mv_hi);

		frame->max_mv = mv_hi;

		mv_lo = (rdata32>>0)&0xffff;
		if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVX_L0 MIN : %d\n",
			pic_number, mv_lo);

		frame->min_mv = mv_lo;

		/* {mvy_L0_max, mvy_L0_min} */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);
		mv_hi = (rdata32>>16)&0xffff;
		if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVY_L0 MAX : %d\n",
			pic_number, mv_hi);

		mv_lo = (rdata32>>0)&0xffff;
		if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVY_L0 MIN : %d\n",
			pic_number, mv_lo);

		/* {mvx_L1_max, mvx_L1_min} */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);
		mv_hi = (rdata32>>16)&0xffff;
		if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVX_L1 MAX : %d\n",
			pic_number, mv_hi);

		mv_lo = (rdata32>>0)&0xffff;
		if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVX_L1 MIN : %d\n",
			pic_number, mv_lo);

		/* {mvy_L1_max, mvy_L1_min} */
		rdata32 = READ_VREG(HEVC_PIC_QUALITY_DATA);
		mv_hi = (rdata32>>16)&0xffff;
		if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVY_L1 MAX : %d\n",
			pic_number, mv_hi);

		mv_lo = (rdata32>>0)&0xffff;
		if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] MVY_L1 MIN : %d\n",
			pic_number, mv_lo);

		rdata32 = READ_VREG(HEVC_PIC_QUALITY_CTRL);

		vp9_print(pbi, VP9_DEBUG_QOS_INFO,
			"[Picture %d Quality] After Read : VDEC_PIC_QUALITY_CTRL : 0x%x\n",
			pic_number, rdata32);

		/* reset all counts */
		WRITE_VREG(HEVC_PIC_QUALITY_CTRL, (1<<8));
	}
}

static void vvp9_get_comp_buf_info(struct VP9Decoder_s *pbi,
					struct vdec_comp_buf_info *info)
{
	u16 bit_depth = pbi->param.p.bit_depth;

	info->max_size = vp9_max_mmu_buf_size(
			pbi->max_pic_w,
			pbi->max_pic_h);
	info->header_size = vvp9_mmu_compress_header_size(
			pbi->frame_width,
			pbi->frame_height);
	info->frame_buffer_size = vp9_mmu_page_num(
			pbi, pbi->frame_width,
			pbi->frame_height,
			bit_depth == 0);
}

static int vvp9_get_ps_info(struct VP9Decoder_s *pbi, struct aml_vdec_ps_infos *ps)
{
	ps->visible_width 	= pbi->frame_width;
	ps->visible_height 	= pbi->frame_height;
	ps->coded_width 	= ALIGN(pbi->frame_width, 64);
	ps->coded_height 	= ALIGN(pbi->frame_height, 64);
	ps->dpb_size 		= pbi->used_buf_num;

	return 0;
}

static int v4l_res_change(struct VP9Decoder_s *pbi)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);
	int ret = 0;

	if (ctx->param_sets_from_ucode &&
		pbi->res_ch_flag == 0) {
		struct aml_vdec_ps_infos ps;
		struct vdec_comp_buf_info comp;

		if ((pbi->last_width != 0 &&
			pbi->last_height != 0) &&
			(pbi->frame_width != pbi->last_width ||
			pbi->frame_height != pbi->last_height)) {

			vp9_print(pbi, 0, "%s (%d,%d)=>(%d,%d)\n", __func__, pbi->last_width,
				pbi->last_height, pbi->frame_width, pbi->frame_height);

			if (get_valid_double_write_mode(pbi) != 16) {
				vvp9_get_comp_buf_info(pbi, &comp);
				vdec_v4l_set_comp_buf_info(ctx, &comp);
			}

			vvp9_get_ps_info(pbi, &ps);
			vdec_v4l_set_ps_infos(ctx, &ps);
			vdec_v4l_res_ch_event(ctx);

			pbi->init_pic_w = pbi->frame_width;
			pbi->init_pic_h = pbi->frame_height;
			init_mv_buf_list(pbi);

			pbi->v4l_params_parsed = false;
			pbi->res_ch_flag = 1;
			ctx->v4l_resolution_change = 1;
			pbi->eos = 1;
			vp9_bufmgr_postproc(pbi);
			//del_timer_sync(&pbi->timer);
			notify_v4l_eos(hw_to_vdec(pbi));
			ret = 1;
		}
	}

	return ret;
}

#ifdef NEW_FB_CODE
irqreturn_t vp9_back_irq_cb(struct vdec_s *vdec, int irq)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;

	pbi->dec_status_back = READ_VREG(HEVC_DEC_STATUS_DBE);
	if (pbi->dec_status_back == HEVC_BE_DECODE_DATA_DONE) {
		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODER_PIC_END, CORE_MASK_HEVC_BACK);
	}

	WRITE_VREG(pbi->backend_ASSIST_MBOX0_CLR_REG, 1);

	if (pbi->front_back_mode != 1) {
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE,"[BE] %s\n", __func__);
		return IRQ_WAKE_THREAD;
	}

	/*BackEnd_Handle()*/
	if (READ_VREG(DEBUG_REG1_DBE)) {
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE,"[BE] dbg%x: %x\n", READ_VREG(DEBUG_REG1_DBE),
		READ_VREG(DEBUG_REG2_DBE));
		WRITE_VREG(DEBUG_REG1_DBE, 0);
	}
	if (pbi->dec_status_back == HEVC_DEC_IDLE) {
		return IRQ_HANDLED;
	}
	/**/
	return IRQ_WAKE_THREAD;
}

irqreturn_t vp9_back_threaded_irq_cb(struct vdec_s *vdec, int irq)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	unsigned int dec_status = pbi->dec_status_back;
	int i;
	/*simulation code: if (READ_VREG(HEVC_DEC_STATUS_DBE)==HEVC_BE_DECODE_DATA_DONE)*/
	if ((dec_status == HEVC_BE_DECODE_DATA_DONE)  || pbi->front_back_mode == 2 || pbi->front_back_mode == 3) {
		struct PIC_BUFFER_CONFIG_s* pic = pbi->next_be_decode_pic[pbi->fb_rd_pos];
		struct PIC_BUFFER_CONFIG_s* ref_pic;
		vdec->back_pic_done = true;
		reset_process_time_back(pbi);
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "BackEnd data done %d, fb_rd_pos %d pic index %d\n",
			pbi->backend_decoded_count, pbi->fb_rd_pos, pic->index);
		if (pbi->front_back_mode == 1) {
		WRITE_VREG(HEVC_DEC_STATUS_DBE, HEVC_DEC_IDLE);
		WRITE_VREG(HEVC_ASSIST_FB_PIC_CLR, 2);
		}
		if (pbi->front_back_mode == 1) {
			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5)
				vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "pic %d HEVC_SAO_CRC 0x%x HEVC_SAO_CRC_DBE1 0x%x\n",
						pbi->backend_decoded_count, READ_VREG(HEVC_SAO_CRC), READ_VREG(HEVC_SAO_CRC_DBE1));
		}
		pbi->backend_decoded_count++;
#ifdef NEW_FB_CODE
		pic->back_done_mark = 1;
#endif
		mutex_lock(&pbi->fb_mutex);
		pic->backend_ref--;
		for (i = 0; i < REFS_PER_FRAME; i++) {
			ref_pic = pic->pic_refs[i];
		if (ref_pic)
		ref_pic->backend_ref--;
		}
		mutex_unlock(&pbi->fb_mutex);

		if ((pbi->front_back_mode == 1 || pbi->front_back_mode == 3) &&
			((get_double_write_mode(pbi) & 0x10) == 0)) {
			if (pbi->is_used_v4l) {
				/* to do */
			} else {
				/*to do: change hevc->used_4k_num*/
				//pyx need modify
				/*decoder_mmu_box_free_idx_tail(
						pbi->mmu_box,
						pic->index,
						pbi->used_4k_num);
				decoder_mmu_box_free_idx_tail(
						pbi->mmu_box_1,
						pic->index,
						pbi->used_4k_num);
				if (pbi->dw_mmu_enable) {
					decoder_mmu_box_free_idx_tail(
							pbi->mmu_box_dw,
							pic->index,
							pbi->used_4k_num);
					decoder_mmu_box_free_idx_tail(
							pbi->mmu_box_dw_1,
							pic->index,
							pbi->used_4k_num);
				}*/
				unsigned used_4k_num0;
				unsigned used_4k_num1;
				used_4k_num0 = READ_VREG(HEVC_SAO_MMU_STATUS) >> 16;
				if (pbi->front_back_mode == 3)
					used_4k_num1 = used_4k_num0;
				else
					used_4k_num1 = READ_VREG(HEVC_SAO_MMU_STATUS_DBE1) >> 16;
				vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
					"decoder_mmu_box_free_idx_tail core0 %d core1 %d\n",
					used_4k_num0, used_4k_num1);
				decoder_mmu_box_free_idx_tail(
						pbi->mmu_box,
						pic->index,
						used_4k_num0);
				decoder_mmu_box_free_idx_tail(
						pbi->mmu_box_1,
						pic->index,
						used_4k_num1);
				if (pbi->dw_mmu_enable) {
					used_4k_num0 = READ_VREG(HEVC_SAO_MMU_STATUS2) >> 16;
					if (pbi->front_back_mode == 3)
						used_4k_num1 = used_4k_num0;
					else
						used_4k_num1 = READ_VREG(HEVC_SAO_MMU_STATUS2_DBE1) >> 16;
					vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE,
						"DW decoder_mmu_box_free_idx_tail core0 %d core1 %d\n",
						used_4k_num0, used_4k_num1);
					decoder_mmu_box_free_idx_tail(
							pbi->mmu_box_dw,
							pic->index,
							used_4k_num0);
					decoder_mmu_box_free_idx_tail(
							pbi->mmu_box_dw_1,
							pic->index,
							used_4k_num1);
				}
			}
		}

		mutex_lock(&pbi->fb_mutex);
		pbi->fb_rd_pos++;
		if (pbi->fb_rd_pos >= pbi->fb_ifbuf_num)
			pbi->fb_rd_pos = 0;

		pbi->wait_working_buf = 0;
		mutex_unlock(&pbi->fb_mutex);
		if (pbi->front_back_mode == 1)
			amhevc_stop_b();
		else if (fb_ucode_debug == 1)
			amhevc_stop();
		//pyx checked no need
		//release_free_mmu_buffers(pbi);
		pbi->dec_back_result = DEC_BACK_RESULT_DONE;
		vp9_work_back_implement(pbi, vdec);
	}

	return IRQ_HANDLED;
}
#endif

static irqreturn_t vvp9_isr_thread_fn(int irq, void *data)
{
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)data;
	struct VP9_Common_s *cm = &pbi->common;
	unsigned int dec_status = pbi->dec_status;
	struct vdec_s *vdec = hw_to_vdec(pbi);
	int i;

	/*if (pbi->wait_buf)
	 *	pr_info("set wait_buf to 0\n");
	 */

	if (dec_status == VP9_HEAD_PARSER_DONE) {
		ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_START);
	}
	else if (dec_status == HEVC_DECPIC_DATA_DONE) {
		ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_THREAD_PIC_DONE_START);
	}

	if (pbi->eos)
		return IRQ_HANDLED;
	pbi->wait_buf = 0;
#ifdef MULTI_INSTANCE_SUPPORT
#ifdef SUPPORT_FB_DECODING
#ifdef FB_DECODING_TEST_SCHEDULE
	if (pbi->s1_test_cmd == TEST_SET_PIC_DONE)
		dec_status = HEVC_DECPIC_DATA_DONE;
	else if (pbi->s1_test_cmd == TEST_SET_S2_DONE
		&& dec_status == HEVC_DECPIC_DATA_DONE)
		dec_status = HEVC_S2_DECODING_DONE;
	pbi->s1_test_cmd = TEST_SET_NONE;
#else
	/*if (irq != VDEC_IRQ_0)
		dec_status = HEVC_S2_DECODING_DONE;*/
#endif
	if (dec_status == HEVC_S2_DECODING_DONE) {
		pbi->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&pbi->work);
#ifdef FB_DECODING_TEST_SCHEDULE
		amhevc_stop();
		pbi->dec_s1_result = DEC_S1_RESULT_DONE;
		vdec_schedule_work(&pbi->s1_work);
#endif
	} else
#endif
	if ((dec_status == HEVC_NAL_DECODE_DONE) ||
			(dec_status == HEVC_SEARCH_BUFEMPTY) ||
			(dec_status == HEVC_DECODE_BUFEMPTY)
		) {
		if (pbi->m_ins_flag) {
			reset_process_time(pbi);
			if (!vdec_frame_based(hw_to_vdec(pbi)))
				dec_again_process(pbi);
			else {
				pbi->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
				if (pbi->front_back_mode == 1) {
					amhevc_stop_f();
				}
				else
#endif
				{
				amhevc_stop();
				}
				vdec_schedule_work(&pbi->work);
			}
		}
		pbi->process_busy = 0;
		return IRQ_HANDLED;
	} else if (dec_status == HEVC_DECPIC_DATA_DONE) {

		if (efficiency_mode) {
			if (!wait_for_completion_timeout(&pbi->complete, msecs_to_jiffies(34)))
				vp9_print(pbi, 0, "!!!wait for completion timeout %d\n", __LINE__);
		}
		vdec->front_pic_done = true;
		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODED_FRAME, CORE_MASK_HEVC);

		if (pbi->m_ins_flag) {

#ifdef NEW_FB_CODE
			if (pbi->front_back_mode == 0)
#endif
			get_picture_qos_info(pbi);
#ifdef SUPPORT_FB_DECODING
			if (pbi->used_stage_buf_num > 0) {
				reset_process_time(pbi);
				inc_s1_pos(pbi);
				trigger_schedule(pbi);
#ifdef NEW_FB_CODE
				if (pbi->front_back_mode == 1) {
					amhevc_stop_f();
				}
				else
#else
				{
				amhevc_stop();
				}
				pbi->dec_s1_result = DEC_S1_RESULT_DONE;
				vdec_schedule_work(&pbi->s1_work);
#endif
			} else
#endif
			{
				reset_process_time(pbi);
				if (pbi->vf_pre_count == 0 || pbi->low_latency_flag)
					vp9_bufmgr_postproc(pbi);

				pbi->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
			if (pbi->front_back_mode) {
				/*simulation code: if (dec_status == HEVC_DECPIC_DATA_DONE) {*/
				front_decpic_done_update(pbi);
			}
#endif

#ifdef NEW_FB_CODE
				if (pbi->front_back_mode != 1)
#endif
				amhevc_stop();

				if (vdec_frame_based(hw_to_vdec(pbi)) &&
					(READ_VREG(HEVC_SHIFT_BYTE_COUNT) + 4 < pbi->data_size)
#ifdef NEW_FRONT_BACK_CODE
					&& pbi->front_back_mode != 3
#endif
				) {
					pbi->consume_byte = READ_VREG(HEVC_SHIFT_BYTE_COUNT) - 8;
					pbi->dec_result = DEC_RESULT_UNFINISH;
				} else {
					pbi->data_size = 0;
					pbi->data_offset = 0;
				}
				if (mcrcc_cache_alg_flag)
					dump_hit_rate(pbi);
				ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_THREAD_EDN);
				vp9_work_implement(pbi);
			}
		} else {
			if (pbi->low_latency_flag) {
				vp9_bufmgr_postproc(pbi);
				WRITE_VREG(HEVC_DEC_STATUS_REG, HEVC_ACTION_DONE);
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
				vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_EVENT_CB, 0);
				vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL, "%s VP9 frame done \n", __func__);
#endif
			}
		}

		pbi->process_busy = 0;
		return IRQ_HANDLED;
	}
#endif

	if (dec_status == VP9_EOS) {
#ifdef MULTI_INSTANCE_SUPPORT
		if (pbi->m_ins_flag)
			reset_process_time(pbi);
#endif

		vp9_print(pbi, 0, "VP9_EOS, flush buffer\n");

		if (cm->new_fb_idx != INVALID_IDX)
			vp9_bufmgr_postproc(pbi);

		vp9_print(pbi, 0, "send VP9_10B_DISCARD_NAL\n");
		WRITE_VREG(HEVC_DEC_STATUS_REG, VP9_10B_DISCARD_NAL);
		pbi->process_busy = 0;
#ifdef MULTI_INSTANCE_SUPPORT
		if (pbi->m_ins_flag) {
			pbi->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
			if (pbi->front_back_mode == 1) {
				amhevc_stop_f();
			}
			else
#endif
		{
			amhevc_stop();
		}
			vdec_schedule_work(&pbi->work);
		}
#endif
		return IRQ_HANDLED;
	} else if (dec_status == HEVC_DECODE_OVER_SIZE) {
		vp9_print(pbi, 0, "vp9  decode oversize !!\n");
		debug |= (VP9_DEBUG_DIS_LOC_ERROR_PROC |
			VP9_DEBUG_DIS_SYS_ERROR_PROC);
		pbi->fatal_error |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
#ifdef MULTI_INSTANCE_SUPPORT
	if (pbi->m_ins_flag)
		reset_process_time(pbi);
#endif
		return IRQ_HANDLED;
	}

	if (dec_status == VP9_HEAD_PARSER_DONE) {
		//WRITE_VREG(0x3e3176, 0x6);
		//pr_err("VP9_ACP_CTRL = %d\n", READ_VREG(0x3e3176));
		if (debug & 1)
			dump_pic_list(pbi);
		if (pbi->m_ins_flag &&
				!get_free_buf_count(pbi)) {
			pbi->run_ready_min_buf_num = pbi->one_package_frame_cnt + 1;
			vp9_err(pbi, 0, "need buffer, one package frame count = %d\n", pbi->one_package_frame_cnt + 1);
			pbi->dec_result = DEC_RESULT_NEED_MORE_BUFFER;
			vdec_schedule_work(&pbi->work);
			return IRQ_HANDLED;
		}

		pbi->one_package_frame_cnt++;

#ifdef MULTI_INSTANCE_SUPPORT
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
		if (pbi->m_ins_flag ==0 && pbi->low_latency_flag) {
			vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_EVENT_RUN, 0);
			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL, "%s VP9 frame header found \n", __func__);
		}
#endif
		if (pbi->m_ins_flag)
			reset_process_time(pbi);
#endif
		if (pbi->process_state != PROC_STATE_SENDAGAIN
#ifdef SUPPORT_FB_DECODING
			&& pbi->used_stage_buf_num == 0
#endif
			) {
#if 1
			//pyx can not free tail on front but need free on other place
			if (pbi->mmu_enable
#ifdef NEW_FB_CODE
				&& ((pbi->front_back_mode == 0) || (pbi->front_back_mode == 2))
#endif
				) {
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
				vp9_recycle_mmu_buf_tail(pbi);
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);
			}
#endif
			if ((!pbi->low_latency_flag &&
				pbi->frame_count > 0) ||
				pbi->common.show_existing_frame)
				vp9_bufmgr_postproc(pbi);
		}

		if (debug & VP9_DEBUG_SEND_PARAM_WITH_REG) {
			get_rpm_param(pbi, &pbi->vp9_param);
		} else {
#ifdef SUPPORT_FB_DECODING
			if (pbi->used_stage_buf_num > 0) {
				reset_process_time(pbi);
				get_s1_buf(pbi);

				if (get_mv_buf(pbi,
					&pbi->s1_mv_buf_index,
					&pbi->s1_mpred_mv_wr_start_addr
					) < 0) {
					vp9_print(pbi, 0,
						"%s: Error get_mv_buf fail\n",
						__func__);
				}

				if (pbi->s1_buf == NULL) {
					vp9_print(pbi, 0,
						"%s: Error get_s1_buf fail\n",
						__func__);
					pbi->process_busy = 0;
					return IRQ_HANDLED;
				}

				for (i = 0; i < (RPM_END - RPM_BEGIN); i += 4) {
					int ii;
					for (ii = 0; ii < 4; ii++) {
						pbi->s1_buf->rpm[i + 3 - ii] =
							pbi->rpm_ptr[i + 3 - ii];
						pbi->s1_param.l.data[i + ii] =
							pbi->rpm_ptr[i + 3 - ii];
					}
				}

				mpred_process(pbi);
#ifdef FB_DECODING_TEST_SCHEDULE
				pbi->dec_s1_result =
					DEC_S1_RESULT_TEST_TRIGGER_DONE;
				vdec_schedule_work(&pbi->s1_work);
#else
				WRITE_VREG(HEVC_ASSIST_FB_MMU_MAP_ADDR,
					pbi->stage_mmu_map_phy_addr +
					pbi->s1_buf->index * STAGE_MMU_MAP_SIZE);

				start_s1_decoding(pbi);
#endif
				start_process_time(pbi);
				pbi->process_busy = 0;
				return IRQ_HANDLED;
			} else
#endif
			{
				/*pr_err("test rpm\n");
				for (i = 0; i < (RPM_END-RPM_BEGIN); i++) {
						pr_info("%04x ", pbi->rpm_ptr[i]);
						if (((i + 1) & 0xf) == 0)
							pr_info("\n");
					}
				pr_err("test rpm done\n");*/
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_RPM_START);
				if (efficiency_mode) {
					memcpy(pbi->vp9_param.l.data, pbi->rpm_ptr,
						(RPM_VALID_E - RPM_BEGIN) * sizeof(pbi->rpm_ptr[0]));
				} else {
					for (i = 0; i < (RPM_VALID_E - RPM_BEGIN); i += 4) {
						int ii;
						for (ii = 0; ii < 4; ii++)
							pbi->vp9_param.l.data[i + ii] =
								pbi->rpm_ptr[i + 3 - ii];
					}
				}
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_RPM_END);
			}
		}

		if (pbi->is_used_v4l) {
			struct aml_vcodec_ctx *ctx =
				(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);

			pbi->frame_width = pbi->vp9_param.p.width;
			pbi->frame_height = pbi->vp9_param.p.height;

			if (!pbi->has_keyframe &&
				((pbi->frame_width == 0) ||
				(pbi->frame_height == 0))) {
				continue_decoding(pbi);
				pbi->postproc_done = 0;
				pbi->process_busy = 0;
				return IRQ_HANDLED;
			}

			if (!v4l_res_change(pbi)) {
				if (ctx->param_sets_from_ucode && !pbi->v4l_params_parsed) {
					struct aml_vdec_ps_infos ps;
					struct vdec_comp_buf_info comp;

					vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL, "set ucode parse\n");
					if (get_valid_double_write_mode(pbi) != 16) {
						vvp9_get_comp_buf_info(pbi, &comp);
						vdec_v4l_set_comp_buf_info(ctx, &comp);
					}

					vvp9_get_ps_info(pbi, &ps);
					/*notice the v4l2 codec.*/
					vdec_v4l_set_ps_infos(ctx, &ps);

					pbi->init_pic_w = pbi->frame_width;
					pbi->init_pic_h = pbi->frame_height;
					init_mv_buf_list(pbi);

					pbi->v4l_params_parsed	= true;
					pbi->postproc_done = 0;
					pbi->process_busy = 0;
					dec_again_process(pbi);
					return IRQ_HANDLED;
				}
			} else {
				pbi->postproc_done = 0;
				pbi->process_busy = 0;
				dec_again_process(pbi);
				return IRQ_HANDLED;
			}
		}

		continue_decoding(pbi);
		pbi->postproc_done = 0;

		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODER_START, CORE_MASK_HEVC);
		ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_END);
	}

	if (efficiency_mode &&
		dec_status == VP9_HEAD_PARSER_DONE) {
		struct VP9_Common_s *const cm = &pbi->common;
		struct PIC_BUFFER_CONFIG_s *cur_pic_config
			= &cm->cur_frame->buf;

#ifdef NEW_FRONT_BACK_CODE
		if (pbi->start_decoder_flag == 1 &&
			(pbi->front_back_mode == 1 || pbi->front_back_mode == 3)) {
			if (pbi->pic_list_init_done)
				init_pic_list_hw_fb(pbi);

			config_pic_size_fb(pbi, pbi->vp9_param.p.bit_depth);
			if (cur_pic_config->pic_refs[0])
				config_mc_buffer_fb(pbi, pbi->vp9_param.p.bit_depth);
			config_mcrcc_axi_hw_fb(pbi);
			config_sao_hw_fb(pbi);
			config_loop_filter_hw(pbi, &pbi->vp9_param);

			WRITE_BACK_RET(pbi);
			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"write system instruction, ins_offset = %d, addr = 0x%x\n",
				pbi->ins_offset, pbi->fr.sys_imem_ptr);
			pbi->sys_imem_ptr = pbi->fr.sys_imem_ptr;
			pbi->sys_imem_ptr_v = pbi->fr.sys_imem_ptr_v;
#ifdef LARGE_INSTRUCTION_SPACE_SUPORT
			if (pbi->ins_offset > 1024) {
				vp9_print(pbi, 0,
					"!!!!!Error!!!!!!!!, ins_offset %d is too big (>512)\n", pbi->ins_offset);
				pbi->ins_offset = 1024;
			} else if (pbi->ins_offset < 512) {
				pbi->ins_offset = 512;
				WRITE_BACK_RET(pbi);
			}
			memcpy(pbi->sys_imem_ptr_v, (void*)(&pbi->instruction[0]), pbi->ins_offset*4);
			//pbi->ins_offset = 0; //for next slice
			//copyToDDR_32bits(hevc->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
			pbi->sys_imem_ptr += 4 * FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
			pbi->sys_imem_ptr_v += 4 * FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#else
			if (pbi->ins_offset > 256) {
				vp9_print(pbi, 0,
					"!!!!!Error!!!!!!!!, ins_offset %d is too big (>256)\n", pbi->ins_offset);
				pbi->ins_offset = 256;
			}
			memcpy(pbi->sys_imem_ptr_v, (void*)(&pbi->instruction[0]), pbi->ins_offset*4);
			//pbi->ins_offset = 0; //for next slice
			//copyToDDR_32bits(hevc->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
			pbi->sys_imem_ptr += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
			pbi->sys_imem_ptr_v += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#endif
			if (pbi->sys_imem_ptr >= pbi->fb_buf_sys_imem.buf_end) {
				vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
					"sys_imem_ptr is 0x%x, wrap around\n", pbi->sys_imem_ptr);
				pbi->sys_imem_ptr = pbi->fb_buf_sys_imem.buf_start;
				pbi->sys_imem_ptr_v = pbi->fb_buf_sys_imem_addr;
			}

			if (pbi->front_back_mode == 1) {
				//WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 8);
				//WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, hevc->sys_imem_ptr);
				//imem_count++;
				WRITE_VREG(DOS_HEVC_STALL_START, 0); // disable stall
			}
		}
#endif
		complete(&pbi->complete);
	}
	pbi->process_busy = 0;
	return IRQ_HANDLED;
}

static irqreturn_t vvp9_isr(int irq, void *data)
{
	int i;
	unsigned int dec_status;
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)data;
	unsigned int adapt_prob_status;
	uint debug_tag;

	dec_status = READ_VREG(HEVC_DEC_STATUS_REG);
	if (dec_status == HEVC_DECPIC_DATA_DONE) {
		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODER_PIC_END, CORE_MASK_HEVC);
	}

	WRITE_VREG(pbi->ASSIST_MBOX0_CLR_REG, 1);

	if (dec_status == VP9_HEAD_PARSER_DONE) {
		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODER_HEADER_END, CORE_MASK_HEVC);
		ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_HEAD_DONE);
	}
	else if (dec_status == HEVC_DECPIC_DATA_DONE) {
		ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_PIC_DONE);
	}

	adapt_prob_status = READ_VREG(VP9_ADAPT_PROB_REG);
	if (!pbi)
		return IRQ_HANDLED;
	if (pbi->init_flag == 0)
		return IRQ_HANDLED;
	if (pbi->process_busy)/*on process.*/
		return IRQ_HANDLED;
	pbi->dec_status = dec_status;
	pbi->process_busy = 1;
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "vp9 isr (%d) dec status  = 0x%x, lcu 0x%x shiftbyte 0x%x (%x %x lev %x, wr %x, rd %x)\n",
		irq,
		dec_status, READ_VREG(HEVC_PARSER_LCU_START),
		READ_VREG(HEVC_SHIFT_BYTE_COUNT),
		READ_VREG(HEVC_STREAM_START_ADDR),
		READ_VREG(HEVC_STREAM_END_ADDR),
		READ_VREG(HEVC_STREAM_LEVEL),
		READ_VREG(HEVC_STREAM_WR_PTR),
		READ_VREG(HEVC_STREAM_RD_PTR));
#ifdef SUPPORT_FB_DECODING
	/*if (irq != VDEC_IRQ_0)
		return IRQ_WAKE_THREAD;*/
#endif

	debug_tag = READ_HREG(DEBUG_REG1);
	if (debug_tag & 0x10000) {
		vp9_print(pbi, 0, "LMEM<tag %x>:\n", READ_HREG(DEBUG_REG1));
		for (i = 0; i < 0x400; i += 4) {
			int ii;
			if ((i & 0xf) == 0)
				vp9_print(pbi, 0, "%03x: ", i);
			for (ii = 0; ii < 4; ii++) {
				vp9_print_cont(pbi, 0, "%04x ",
					   pbi->lmem_ptr[i + 3 - ii]);
			}
			if (((i + ii) & 0xf) == 0)
				vp9_print_cont(pbi, 0, "\n");
		}
		vp9_print_cont(pbi, 0, "\n");
		if ((udebug_pause_pos == (debug_tag & 0xffff)) &&
			(udebug_pause_decode_idx == 0 ||
			udebug_pause_decode_idx == pbi->slice_idx) &&
			(udebug_pause_val == 0 ||
			udebug_pause_val == READ_HREG(DEBUG_REG2)))
			pbi->ucode_pause_pos = udebug_pause_pos;
		else if (debug_tag & 0x20000)
			pbi->ucode_pause_pos = 0xffffffff;
		if (pbi->ucode_pause_pos)
			reset_process_time(pbi);
		else
			WRITE_HREG(DEBUG_REG1, 0);
	} else if (debug_tag != 0) {
		vp9_print(pbi, 0, "dbg%x: %x lcu %x\n", READ_HREG(DEBUG_REG1),
			READ_HREG(DEBUG_REG2),
			READ_VREG(HEVC_PARSER_LCU_START));
		if ((udebug_pause_pos == (debug_tag & 0xffff)) &&
			(udebug_pause_decode_idx == 0 ||
			udebug_pause_decode_idx == pbi->slice_idx) &&
			(udebug_pause_val == 0 ||
			udebug_pause_val == READ_HREG(DEBUG_REG2)))
			pbi->ucode_pause_pos = udebug_pause_pos;
		if (test_dbg == READ_HREG(DEBUG_REG1)) {
			pbi->dec_result = DEC_RESULT_DONE;
			test_dbg = 0;
			vp9_print(pbi, 0,
				"ammvdec_vp9: dbg test next\n");

			vdec_schedule_work(&pbi->work);
			pbi->process_busy = 0;
			return IRQ_HANDLED;
		}
		if (pbi->ucode_pause_pos)
			reset_process_time(pbi);
		else
			WRITE_HREG(DEBUG_REG1, 0);
		pbi->process_busy = 0;
		return IRQ_HANDLED;
	}

#ifdef MULTI_INSTANCE_SUPPORT
	if (!pbi->m_ins_flag) {
#endif
		if (pbi->error_flag == 1) {
			pbi->error_flag = 2;
			pbi->process_busy = 0;
			return IRQ_HANDLED;
		} else if (pbi->error_flag == 3) {
			pbi->process_busy = 0;
			return IRQ_HANDLED;
		}

		if (get_free_buf_count(pbi) <= 0) {
			/*
			if (pbi->wait_buf == 0)
				pr_info("set wait_buf to 1\n");
			*/
			pbi->wait_buf = 1;
			pbi->process_busy = 0;
			return IRQ_HANDLED;
		}
#ifdef MULTI_INSTANCE_SUPPORT
	}
#endif
	if ((adapt_prob_status & 0xff) == 0xfd) {
		struct VP9_Common_s *const cm = &pbi->common;
		int pre_fc = 0;

		if (pbi->prob_buffer_phy_addr) {
			vp9_print(pbi, VP9_DEBUG_BUFMGR_DETAIL,
				"VP9: use adapt prob soft mode\n");
		} else {
			vp9_print(pbi, PRINT_FLAG_ERROR,
				"Error: the vp9 prob_buffer_phy_addr is NULL\n");
		}

		if (pbi->m_ins_flag)
				reset_process_time(pbi);

		if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) &&
			(vdec_secure(hw_to_vdec(pbi)))) {
			pre_fc = ((cm->frame_type == KEY_FRAME) || (cm->intra_only)) ? 0 : 1;
			tee_vp9_prob_process(pre_fc, cm->last_frame_type,
				adapt_prob_status, (unsigned int)pbi->prob_buffer_phy_addr);
		} else {
			uint8_t *prev_prob_b, *cur_prob_b, *count_b;

			/*VP9_REQ_ADAPT_PROB*/
			pre_fc = ((cm->frame_type == KEY_FRAME) || (cm->intra_only));
			prev_prob_b = ((uint8_t *)pbi->prob_buffer_addr) +
				((adapt_prob_status >> 8) * 0x1000);
			cur_prob_b = ((uint8_t *)pbi->prob_buffer_addr) + 0x4000;
			count_b = (uint8_t *)pbi->count_buffer_addr;

			adapt_coef_probs(pbi, pbi->pic_count,
				(cm->last_frame_type == KEY_FRAME),
				pre_fc, (adapt_prob_status >> 8),
				(unsigned int *)prev_prob_b,
				(unsigned int *)cur_prob_b, (unsigned int *)count_b);

			memcpy(prev_prob_b, cur_prob_b, PROB_SIZE);
		}

		WRITE_VREG(VP9_ADAPT_PROB_REG, 0);
		pbi->pic_count += 1;
#ifdef MULTI_INSTANCE_SUPPORT
		if (pbi->m_ins_flag)
			start_process_time(pbi);
#endif
	}
	ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_ISR_END);
	return IRQ_WAKE_THREAD;
}

static void vp9_set_clk(struct work_struct *work)
{
	struct VP9Decoder_s *pbi = container_of(work,
		struct VP9Decoder_s, set_clk_work);
	int fps = 96000 / pbi->frame_dur;

	if (hevc_source_changed(VFORMAT_VP9,
		frame_width, frame_height, fps) > 0)
		pbi->saved_resolution = frame_width *
		frame_height * fps;
}

#ifdef NEW_FB_CODE
static void vvp9_put_timer_func_back(struct timer_list *timer)
{
	struct VP9Decoder_s *pbi = container_of(timer,
		struct VP9Decoder_s, timer_back);

	if (pbi->init_flag == 0) {
		if (pbi->stat & STAT_TIMER_BACK_ARM) {
			timer->expires = jiffies + PUT_INTERVAL;
			add_timer(&pbi->timer);
		}
		return;
	}

#ifdef MULTI_INSTANCE_SUPPORT
	if (
		(decode_timeout_val_back > 0) &&
		(pbi->start_process_time_back > 0) &&
		((1000 * (jiffies - pbi->start_process_time_back) / HZ)
			> decode_timeout_val_back)
	) {
		if (pbi->decode_timeout_count_back > 0)
			pbi->decode_timeout_count_back--;
		if (pbi->decode_timeout_count_back == 0)
			timeout_process_back(pbi);
	}

#endif

	timer->expires = jiffies + PUT_INTERVAL;
	add_timer(timer);

}
#endif

static void vvp9_put_timer_func(struct timer_list *timer)
{
	struct VP9Decoder_s *pbi = container_of(timer,
		struct VP9Decoder_s, timer);
	enum receiver_start_e state = RECEIVER_INACTIVE;
	uint8_t empty_flag;
	unsigned int buf_level;

	if (pbi->init_flag == 0) {
		if (pbi->stat & STAT_TIMER_ARM) {
			timer->expires = jiffies + PUT_INTERVAL;
			add_timer(&pbi->timer);
		}
		return;
	}
	if (pbi->m_ins_flag == 0) {
		if (vf_get_receiver(pbi->provider_name)) {
			state =
				vf_notify_receiver(pbi->provider_name,
					VFRAME_EVENT_PROVIDER_QUREY_STATE,
					NULL);
			if ((state == RECEIVER_STATE_NULL)
				|| (state == RECEIVER_STATE_NONE))
				state = RECEIVER_INACTIVE;
		} else
			state = RECEIVER_INACTIVE;

		empty_flag = (READ_VREG(HEVC_PARSER_INT_STATUS) >> 6) & 0x1;
		/* error watchdog */
		if (empty_flag == 0) {
			/* decoder has input */
			if ((debug & VP9_DEBUG_DIS_LOC_ERROR_PROC) == 0) {

				buf_level = READ_VREG(HEVC_STREAM_LEVEL);
				/* receiver has no buffer to recycle */
				if ((state == RECEIVER_INACTIVE) &&
					(kfifo_is_empty(&pbi->display_q) &&
					 buf_level > 0x200)
					) {
						WRITE_VREG
						(pbi->ASSIST_MBOX0_IRQ_REG,
						 0x1);
				}
			}

			if ((debug & VP9_DEBUG_DIS_SYS_ERROR_PROC) == 0) {
				/* receiver has no buffer to recycle */
				/*if ((state == RECEIVER_INACTIVE) &&
				 *	(kfifo_is_empty(&pbi->display_q))) {
				 *pr_info("vp9 something error,need reset\n");
				 *}
				 */
			}
		}
	}
#ifdef MULTI_INSTANCE_SUPPORT
	else {
		if (
			(decode_timeout_val > 0) &&
			(pbi->start_process_time > 0) &&
			((1000 * (jiffies - pbi->start_process_time) / HZ)
				> decode_timeout_val)
		) {
			int current_lcu_idx =
				READ_VREG(HEVC_PARSER_LCU_START)
				& 0xffffff;
			if (pbi->last_lcu_idx == current_lcu_idx) {
				if (pbi->decode_timeout_count > 0)
					pbi->decode_timeout_count--;
				if (pbi->decode_timeout_count == 0) {
					if (input_frame_based(
						hw_to_vdec(pbi)) ||
					(READ_VREG(HEVC_STREAM_LEVEL) > 0x200))
						timeout_process(pbi);
					else {
						vp9_print(pbi, 0,
							"timeout & empty, again\n");
						dec_again_process(pbi);
					}
				}
			} else {
				start_process_time(pbi);
				pbi->last_lcu_idx = current_lcu_idx;
			}
		}
	}
#endif

	if ((pbi->ucode_pause_pos != 0) &&
		(pbi->ucode_pause_pos != 0xffffffff) &&
		udebug_pause_pos != pbi->ucode_pause_pos) {
		pbi->ucode_pause_pos = 0;
		WRITE_HREG(DEBUG_REG1, 0);
	}
#ifdef MULTI_INSTANCE_SUPPORT
	if (debug & VP9_DEBUG_FORCE_SEND_AGAIN) {
		vp9_print(pbi, VP9_DEBUG_FORCE_SEND_AGAIN, "Force Send Again\n");
		debug &= ~VP9_DEBUG_FORCE_SEND_AGAIN;
		reset_process_time(pbi);
		pbi->dec_result = DEC_RESULT_AGAIN;
		if (pbi->process_state ==
			PROC_STATE_DECODESLICE) {
			if (pbi->mmu_enable)
				vp9_recycle_mmu_buf(pbi);
			pbi->process_state =
			PROC_STATE_SENDAGAIN;
		}
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1) {
		amhevc_stop_f();
	}
	else
#endif
	{
		amhevc_stop();
	}

		vdec_schedule_work(&pbi->work);
	}

	if (debug & VP9_DEBUG_DUMP_DATA) {
		debug &= ~VP9_DEBUG_DUMP_DATA;
		vp9_print(pbi, 0,
			"%s: chunk size 0x%x off 0x%x sum 0x%x\n",
			__func__,
			pbi->data_size,
			pbi->data_offset,
			get_data_check_sum(pbi, pbi->data_size)
			);
		dump_data(pbi, pbi->data_size);
	}
#endif
	if (debug & VP9_DEBUG_DUMP_PIC_LIST) {
		dump_pic_list(pbi);
		debug &= ~VP9_DEBUG_DUMP_PIC_LIST;
	}
	if (debug & VP9_DEBUG_TRIG_SLICE_SEGMENT_PROC) {
		WRITE_VREG(pbi->ASSIST_MBOX0_IRQ_REG, 0x1);
		debug &= ~VP9_DEBUG_TRIG_SLICE_SEGMENT_PROC;
	}
	/*if (debug & VP9_DEBUG_HW_RESET) {
	}*/

	if (radr != 0) {
		if (rval != 0) {
			WRITE_VREG(radr, rval);
			vp9_print(pbi, 0, "WRITE_VREG(%x,%x)\n", radr, rval);
		} else
			vp9_print(pbi, 0, "READ_VREG(%x)=%x\n", radr, READ_VREG(radr));
		rval = 0;
		radr = 0;
	}
	if (pop_shorts != 0) {
		int i;
		u32 sum = 0;

		vp9_print(pbi, 0, "pop stream 0x%x shorts\n", pop_shorts);
		for (i = 0; i < pop_shorts; i++) {
			u32 data =
			(READ_HREG(HEVC_SHIFTED_DATA) >> 16);
			WRITE_HREG(HEVC_SHIFT_COMMAND,
			(1<<7)|16);
			if ((i & 0xf) == 0)
				vp9_print(pbi, 0, "%04x:", i);
			vp9_print_cont(pbi, 0, "%04x ", data);
			if (((i + 1) & 0xf) == 0)
				vp9_print_cont(pbi, 0, "\n");
			sum += data;
		}
		vp9_print_cont(pbi, 0, "\n");
		vp9_print(pbi, 0, "sum = %x\n", sum);
		pop_shorts = 0;
	}
	if (dbg_cmd != 0) {
		if (dbg_cmd == 1) {
			u32 disp_laddr;

			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_GXBB &&
				get_double_write_mode(pbi) == 0) {
				disp_laddr =
					READ_VCBUS_REG(AFBC_BODY_BADDR) << 4;
			} else {
				struct canvas_s cur_canvas = { 0 };

				canvas_read((READ_VCBUS_REG(VD1_IF0_CANVAS0)
					& 0xff), &cur_canvas);
				disp_laddr = cur_canvas.addr;
			}
			vp9_print(pbi, 0, "current displayed buffer address %x\n",
				disp_laddr);
		}
		dbg_cmd = 0;
	}
	/*don't changed at start.*/
	if (pbi->get_frame_dur && pbi->show_frame_num > 60 &&
		pbi->frame_dur > 0 && pbi->saved_resolution !=
		frame_width * frame_height *
			(96000 / pbi->frame_dur))
		vdec_schedule_work(&pbi->set_clk_work);

	timer->expires = jiffies + PUT_INTERVAL;
	add_timer(timer);
}

int vvp9_dec_status(struct vdec_s *vdec, struct vdec_info *vstatus)
{
	struct VP9Decoder_s *vp9 =
		(struct VP9Decoder_s *)vdec->private;

	if (!vp9)
		return -1;

	vstatus->frame_width = frame_width;
	vstatus->frame_height = frame_height;
	if (vp9->error_frame_width &&
		vp9->error_frame_height) {
		vstatus->frame_width = vp9->error_frame_width;
		vstatus->frame_height = vp9->error_frame_height;
	}

	if (vp9->frame_dur != 0)
		vstatus->frame_rate = ((96000 * 10 / vp9->frame_dur) % 10) < 5 ?
				96000 / vp9->frame_dur : (96000 / vp9->frame_dur +1);
	else
		vstatus->frame_rate = -1;
	vstatus->error_count = 0;
	vstatus->status = vp9->stat | vp9->fatal_error;
	vstatus->frame_dur = vp9->frame_dur;
	vstatus->bit_rate = vp9->gvs->bit_rate;
	vstatus->frame_data = vp9->gvs->frame_data;
	vstatus->total_data = vp9->gvs->total_data;
	vstatus->frame_count = vp9->gvs->frame_count;
	vstatus->error_frame_count = vp9->gvs->error_frame_count;
	vstatus->drop_frame_count = vp9->gvs->drop_frame_count;
	vstatus->i_decoded_frames = vp9->gvs->i_decoded_frames;
	vstatus->i_lost_frames = vp9->gvs->i_lost_frames;
	vstatus->i_concealed_frames = vp9->gvs->i_concealed_frames;
	vstatus->p_decoded_frames = vp9->gvs->p_decoded_frames;
	vstatus->p_lost_frames = vp9->gvs->p_lost_frames;
	vstatus->p_concealed_frames = vp9->gvs->p_concealed_frames;
	vstatus->b_decoded_frames = vp9->gvs->b_decoded_frames;
	vstatus->b_lost_frames = vp9->gvs->b_lost_frames;
	vstatus->b_concealed_frames = vp9->gvs->b_concealed_frames;
	vstatus->total_data = vp9->gvs->total_data;
	vstatus->samp_cnt = vp9->gvs->samp_cnt;
	vstatus->offset = vp9->gvs->offset;
	vdec->vdec_info_statistic.bit_depth = vp9->param.p.bit_depth;
	vdec->vdec_info_statistic.is_interlace = false; //Only supports progressive
	snprintf(vstatus->vdec_name, sizeof(vstatus->vdec_name),
		"%s", DRIVER_NAME);
	return 0;
}

int vvp9_set_isreset(struct vdec_s *vdec, int isreset)
{
	is_reset = isreset;
	return 0;
}

#if 0
static void VP9_DECODE_INIT(void)
{
	/* enable vp9 clocks */
	WRITE_VREG(DOS_GCLK_EN3, 0xffffffff);
	/* *************************************************************** */
	/* Power ON HEVC */
	/* *************************************************************** */
	/* Powerup HEVC */
	WRITE_VREG(AO_RTI_GEN_PWR_SLEEP0,
			READ_VREG(AO_RTI_GEN_PWR_SLEEP0) & (~(0x3 << 6)));
	WRITE_VREG(DOS_MEM_PD_HEVC, 0x0);
	WRITE_VREG(DOS_SW_RESET3, READ_VREG(DOS_SW_RESET3) | (0x3ffff << 2));
	WRITE_VREG(DOS_SW_RESET3, READ_VREG(DOS_SW_RESET3) & (~(0x3ffff << 2)));
	/* remove isolation */
	WRITE_VREG(AO_RTI_GEN_PWR_ISO0,
			READ_VREG(AO_RTI_GEN_PWR_ISO0) & (~(0x3 << 10)));

}
#endif

static void vvp9_prot_init(struct VP9Decoder_s *pbi, u32 mask)
{
	/* VP9_DECODE_INIT(); */

	vp9_config_work_space_hw(pbi, mask);

	if (mask & HW_MASK_BACK)
		init_pic_list_hw(pbi);

	vp9_init_decoder_hw(pbi, mask);

#ifdef VP9_LPF_LVL_UPDATE
	if (mask & HW_MASK_BACK)
		vp9_loop_filter_init(pbi);
#endif

	if ((mask & HW_MASK_FRONT) == 0)
		return;
#if 1
	vp9_print(pbi, VP9_DEBUG_BUFMGR_MORE, "%s\n", __func__);
#if 0
	data32 = READ_VREG(HEVC_STREAM_CONTROL);
	data32 = data32 |
		(1 << 0)/*stream_fetch_enable*/
		;
	WRITE_VREG(HEVC_STREAM_CONTROL, data32);

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
		if (debug & VP9_DEBUG_BUFMGR)
			pr_info("[test.c] Config STREAM_FIFO_CTL\n");
		data32 = READ_VREG(HEVC_STREAM_FIFO_CTL);
		data32 = data32 |
			(1 << 29) // stream_fifo_hole
			;
		WRITE_VREG(HEVC_STREAM_FIFO_CTL, data32);
	}

	data32 = READ_VREG(HEVC_SHIFT_STARTCODE);
	if (data32 != 0x00000100) {
		pr_info("vp9 prot init error %d\n", __LINE__);
		return;
	}
	data32 = READ_VREG(HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x00000300) {
		pr_info("vp9 prot init error %d\n", __LINE__);
		return;
	}
	WRITE_VREG(HEVC_SHIFT_STARTCODE, 0x12345678);
	WRITE_VREG(HEVC_SHIFT_EMULATECODE, 0x9abcdef0);
	data32 = READ_VREG(HEVC_SHIFT_STARTCODE);
	if (data32 != 0x12345678) {
		pr_info("vp9 prot init error %d\n", __LINE__);
		return;
	}
	data32 = READ_VREG(HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x9abcdef0) {
		pr_info("vp9 prot init error %d\n", __LINE__);
		return;
	}
#endif
	WRITE_VREG(HEVC_SHIFT_STARTCODE, 0x000000001);
	WRITE_VREG(HEVC_SHIFT_EMULATECODE, 0x00000300);
#endif

	WRITE_VREG(HEVC_WAIT_FLAG, 1);

	/* WRITE_VREG(HEVC_MPSR, 1); */

	WRITE_VREG(pbi->ASSIST_MBOX0_CLR_REG, 1);
	/* enable mailbox interrupt */
	WRITE_VREG(pbi->ASSIST_MBOX0_MASK, 1);
	//if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_S5) {
		/* disable PSCALE for hardware sharing */
		//pyx test delete
	//	WRITE_VREG(HEVC_PSCALE_CTRL, 0);
	//}
	WRITE_VREG(DEBUG_REG1, 0x0);
	/*check vps/sps/pps/i-slice in ucode*/
	WRITE_VREG(NAL_SEARCH_CTL, 0x8);

	WRITE_VREG(DECODE_STOP_POS, udebug_flag);
#ifdef SUPPORT_FB_DECODING
#ifndef FB_DECODING_TEST_SCHEDULE
	if (pbi->used_stage_buf_num > 0) {
		if (mask & HW_MASK_FRONT) {
			data32 = READ_VREG(
				HEVC_ASSIST_HED_FB_W_CTL);
			data32 = data32 |
				(1 << 0) /*hed_fb_wr_en*/
				;
			WRITE_VREG(HEVC_ASSIST_HED_FB_W_CTL,
				data32);
		}
		if (mask & HW_MASK_BACK) {
			data32 = READ_VREG(
				HEVC_ASSIST_HED_FB_R_CTL);
			while (data32 & (1 << 7)) {
				/*wait finish*/
				data32 = READ_VREG(
					HEVC_ASSIST_HED_FB_R_CTL);
			}
			data32 &= (~(0x1 << 0));
			/*hed_fb_rd_addr_auto_rd*/
			data32 &= (~(0x1 << 1));
			/*rd_id = 0, hed_rd_map_auto_halt_num,
			after wr 2 ready, then start reading*/
			data32 |= (0x2 << 16);
			WRITE_VREG(HEVC_ASSIST_HED_FB_R_CTL,
				data32);

			data32 |= (0x1 << 11); /*hed_rd_map_auto_halt_en*/
			data32 |= (0x1 << 1); /*hed_fb_rd_addr_auto_rd*/
			data32 |= (0x1 << 0); /*hed_fb_rd_en*/
			WRITE_VREG(HEVC_ASSIST_HED_FB_R_CTL,
				data32);
		}

	}
#endif
#endif
}

static int vvp9_local_init(struct VP9Decoder_s *pbi)
{
	int i;
	int ret;
	int width, height;
	if (alloc_lf_buf(pbi) < 0)
		return -1;

	pbi->gvs = vzalloc(sizeof(struct vdec_info));
	if (NULL == pbi->gvs) {
		vp9_print(pbi, 0, "the struct of vdec status malloc failed.\n");
		return -1;
	}
	vdec_set_vframe_comm(hw_to_vdec(pbi), DRIVER_NAME);
#ifdef DEBUG_PTS
	pbi->pts_missed = 0;
	pbi->pts_hit = 0;
#endif
	pbi->new_frame_displayed = 0;
	pbi->last_put_idx = -1;
	pbi->saved_resolution = 0;
	pbi->get_frame_dur = false;
	on_no_keyframe_skiped = 0;
	pbi->duration_from_pts_done = 0;
	pbi->vp9_first_pts_ready = 0;
	pbi->frame_cnt_window = 0;
	width = pbi->vvp9_amstream_dec_info.width;
	height = pbi->vvp9_amstream_dec_info.height;
	pbi->frame_dur =
		(pbi->vvp9_amstream_dec_info.rate ==
			0) ? 3200 : pbi->vvp9_amstream_dec_info.rate;
	if (width && height)
		pbi->frame_ar = height * 0x100 / width;
/*
 *TODO:FOR VERSION
 */
	vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL, "vp9: ver (%d,%d) decinfo: %dx%d rate=%d\n", vp9_version,
			0, width, height, pbi->frame_dur);

	if (pbi->frame_dur == 0)
		pbi->frame_dur = 96000 / 24;

	INIT_KFIFO(pbi->display_q);
	INIT_KFIFO(pbi->newframe_q);

	for (i = 0; i < VF_POOL_SIZE; i++) {
		const struct vframe_s *vf = &pbi->vfpool[i];

		pbi->vfpool[i].index = -1;
		kfifo_put(&pbi->newframe_q, vf);
	}

	ret = vp9_local_init(pbi);

	if (!pbi->pts_unstable) {
		pbi->pts_unstable =
		(pbi->vvp9_amstream_dec_info.rate == 0)?1:0;
		vp9_print(pbi, 0, "set pts unstable\n");
	}

	return ret;
}

#ifdef MULTI_INSTANCE_SUPPORT
static s32 vvp9_init(struct vdec_s *vdec)
{
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)vdec->private;
#else
static s32 vvp9_init(struct VP9Decoder_s *pbi)
{
#endif
	int ret;
	int fw_size = 0x1000 * 16;
	struct firmware_s *fw = NULL;
#ifdef NEW_FB_CODE
	struct firmware_s *fw_back = NULL;
#endif

	pbi->stat |= STAT_TIMER_INIT;
#ifdef NEW_FB_CODE
	timer_setup(&pbi->timer_back, vvp9_put_timer_func_back, 0);
	pbi->stat |= STAT_TIMER_BACK_INIT;
	mutex_init(&pbi->fb_mutex);
#endif
	if (vvp9_local_init(pbi) < 0)
		return -EBUSY;

	fw = fw_firmware_s_creat(fw_size);
	if (IS_ERR_OR_NULL(fw))
		return -ENOMEM;
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1 || pbi->front_back_mode == 3) {
		fw_back = fw_firmware_s_creat(fw_size);
		if (!fw_back)
			return -ENOMEM;

		fw_size = get_firmware_data(VIDEO_DEC_VP9_FRONT, fw->data);

		fw_back->len = get_firmware_data(VIDEO_DEC_VP9_BACK, fw_back->data);
		if (fw_back->len < 0) {
			vp9_err(pbi, 0, "get back firmware fail.\n");
			vfree(fw_back);
			return -1;
		}
	} else
#endif
	if (get_firmware_data(VIDEO_DEC_VP9_MMU, fw->data) < 0) {
		vp9_err(pbi, 0, "get firmware fail.\n");
		vfree(fw);
		return -1;
	}

	fw->len = fw_size;

	INIT_WORK(&pbi->set_clk_work, vp9_set_clk);
	timer_setup(&pbi->timer, vvp9_put_timer_func, 0);

#ifdef MULTI_INSTANCE_SUPPORT
	if (pbi->m_ins_flag) {
		pbi->timer.expires = jiffies + PUT_INTERVAL;
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			pbi->timer_back.expires = jiffies + PUT_INTERVAL;
			pbi->fw_back = fw_back;
		}
#endif
		/*add_timer(&pbi->timer);

		pbi->stat |= STAT_TIMER_ARM;
		pbi->stat |= STAT_ISR_REG;*/

		INIT_WORK(&pbi->work, vp9_work);
		INIT_WORK(&pbi->recycle_mmu_work, vp9_recycle_mmu_work);
#ifdef SUPPORT_FB_DECODING
		if (pbi->used_stage_buf_num > 0)
			INIT_WORK(&pbi->s1_work, vp9_s1_work);
#endif
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			INIT_WORK(&pbi->work_back, vp9_work_back);
		}
#endif

		pbi->fw = fw;

		/* picture list init.*/
		pbi->dec_result = DEC_INIT_PICLIST;
		vdec_schedule_work(&pbi->work);

		return 0;
	}
#endif
	amhevc_enable();

	init_pic_list(pbi);

	ret = amhevc_loadmc_ex(vdec, NULL, fw->data);
	if (ret < 0) {
		amhevc_disable();
		vfree(fw);
		vp9_err(pbi, 0, "VP9: the %s fw loading failed, err: %x\n",
			fw_tee_enabled() ? "TEE" : "local", ret);
#ifdef NEW_FB_CODE
		vfree(fw_back);
#endif
		return -EBUSY;
	}

	vfree(fw);

	pbi->stat |= STAT_MC_LOAD;

	/* enable AMRISC side protocol */
	vvp9_prot_init(pbi, HW_MASK_FRONT | HW_MASK_BACK);

	if (vdec_request_threaded_irq(VDEC_IRQ_0,
				vvp9_isr,
				vvp9_isr_thread_fn,
				IRQF_ONESHOT,/*run thread on this irq disabled*/
				"vvp9-irq", (void *)pbi)) {
		vp9_err(pbi, 0, "vvp9 irq register error.\n");
		amhevc_disable();
#ifdef NEW_FB_CODE
		vfree(fw_back);
#endif
		return -ENOENT;
	}

	pbi->stat |= STAT_ISR_REG;

	pbi->provider_name = PROVIDER_NAME;
#ifdef MULTI_INSTANCE_SUPPORT
	if (!pbi->is_used_v4l) {
		vf_provider_init(&vvp9_vf_prov, PROVIDER_NAME,
					&vvp9_vf_provider, pbi);
		vf_reg_provider(&vvp9_vf_prov);
		vf_notify_receiver(PROVIDER_NAME, VFRAME_EVENT_PROVIDER_START, NULL);
		if (pbi->frame_dur != 0) {
			if (!is_reset)
				vf_notify_receiver(pbi->provider_name,
						VFRAME_EVENT_PROVIDER_FR_HINT,
						(void *)
						((unsigned long)pbi->frame_dur));
		}
	}
#else
	vf_provider_init(&vvp9_vf_prov, PROVIDER_NAME, &vvp9_vf_provider,
					 pbi);
	vf_reg_provider(&vvp9_vf_prov);
	vf_notify_receiver(PROVIDER_NAME, VFRAME_EVENT_PROVIDER_START, NULL);
	if (!is_reset)
		vf_notify_receiver(PROVIDER_NAME, VFRAME_EVENT_PROVIDER_FR_HINT,
		(void *)((unsigned long)pbi->frame_dur));
#endif
	pbi->stat |= STAT_VF_HOOK;

	pbi->timer.expires = jiffies + PUT_INTERVAL;
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode) {
		pbi->timer_back.expires = jiffies + PUT_INTERVAL;
		pbi->fw_back = fw_back;
	}
#endif
	add_timer(&pbi->timer);

	pbi->stat |= STAT_VDEC_RUN;

	pbi->stat |= STAT_TIMER_ARM;

	amhevc_start();

	pbi->init_flag = 1;
	pbi->process_busy = 0;
	vp9_print(pbi, 0, "%d, vvp9_init, RP=0x%x\n",
		__LINE__, READ_VREG(HEVC_STREAM_RD_PTR));
	return 0;
}

static int vmvp9_stop(struct VP9Decoder_s *pbi)
{
	pbi->init_flag = 0;

	if (pbi->stat & STAT_VDEC_RUN) {
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1) {
		amhevc_stop_f();
		//amhevc_stop_b(); //pyx
	}
	else
#endif
	{
		amhevc_stop();
	}
		pbi->stat &= ~STAT_VDEC_RUN;
	}
	if (pbi->stat & STAT_ISR_REG) {
		vdec_free_irq(VDEC_IRQ_0, (void *)pbi);
		pbi->stat &= ~STAT_ISR_REG;
	}
	if (pbi->stat & STAT_TIMER_ARM) {
		del_timer_sync(&pbi->timer);
		pbi->stat &= ~STAT_TIMER_ARM;
	}

#ifdef NEW_FB_CODE
		if (pbi->front_back_mode && (pbi->stat & STAT_TIMER_BACK_ARM)) {
			del_timer_sync(&pbi->timer_back);
			pbi->stat &= ~STAT_TIMER_BACK_ARM;
		}
#endif

	if (!pbi->is_used_v4l && (pbi->stat & STAT_VF_HOOK)) {
		if (!is_reset)
			vf_notify_receiver(pbi->provider_name,
					VFRAME_EVENT_PROVIDER_FR_END_HINT,
					NULL);

		vf_unreg_provider(&vvp9_vf_prov);
		pbi->stat &= ~STAT_VF_HOOK;
	}
	vp9_local_uninit(pbi);
	reset_process_time(pbi);
	cancel_work_sync(&pbi->work);
	cancel_work_sync(&pbi->recycle_mmu_work);
#ifdef SUPPORT_FB_DECODING
	if (pbi->used_stage_buf_num > 0)
		cancel_work_sync(&pbi->s1_work);
#endif
	cancel_work_sync(&pbi->set_clk_work);
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode) {
		cancel_work_sync(&pbi->work_back);
		vfree(pbi->fw_back);
		pbi->fw_back = NULL;
	}
#endif

	uninit_mmu_buffers(pbi);
	if (pbi->fw)
		vfree(pbi->fw);
	pbi->fw = NULL;
	return 0;
}

static int vvp9_stop(struct VP9Decoder_s *pbi)
{

	pbi->init_flag = 0;
	pbi->first_sc_checked = 0;
	if (pbi->stat & STAT_VDEC_RUN) {
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1) {
		amhevc_stop_f();
		//amhevc_stop_b(); pyx
	}
	else
#endif
	{
		amhevc_stop();
	}
		pbi->stat &= ~STAT_VDEC_RUN;
	}

	if (pbi->stat & STAT_ISR_REG) {
#ifdef MULTI_INSTANCE_SUPPORT
		if (!pbi->m_ins_flag)
#endif
			WRITE_VREG(pbi->ASSIST_MBOX0_MASK, 0);
		vdec_free_irq(VDEC_IRQ_0, (void *)pbi);
		pbi->stat &= ~STAT_ISR_REG;
	}

	if (pbi->stat & STAT_TIMER_ARM) {
		del_timer_sync(&pbi->timer);
		pbi->stat &= ~STAT_TIMER_ARM;
	}

#ifdef NEW_FB_CODE
		if (pbi->front_back_mode && (pbi->stat & STAT_TIMER_BACK_ARM)) {
			del_timer_sync(&pbi->timer_back);
			pbi->stat &= ~STAT_TIMER_BACK_ARM;
		}
#endif

	if (!pbi->is_used_v4l && (pbi->stat & STAT_VF_HOOK)) {
		if (!is_reset)
			vf_notify_receiver(pbi->provider_name,
					VFRAME_EVENT_PROVIDER_FR_END_HINT,
					NULL);

		vf_unreg_provider(&vvp9_vf_prov);
		pbi->stat &= ~STAT_VF_HOOK;
	}
	vp9_local_uninit(pbi);

	cancel_work_sync(&pbi->set_clk_work);
#ifdef MULTI_INSTANCE_SUPPORT
	if (pbi->m_ins_flag) {
#ifdef SUPPORT_FB_DECODING
		if (pbi->used_stage_buf_num > 0)
			cancel_work_sync(&pbi->s1_work);
#endif
		cancel_work_sync(&pbi->work);
		cancel_work_sync(&pbi->recycle_mmu_work);
	} else
		amhevc_disable();
#else
	amhevc_disable();
#endif
	uninit_mmu_buffers(pbi);

	vfree(pbi->fw);
	pbi->fw = NULL;
	return 0;
}

static int amvdec_vp9_mmu_init(struct VP9Decoder_s *pbi)
{
	struct vdec_s *vdec = hw_to_vdec(pbi);
	int tvp_flag = vdec_secure(vdec) ?
		CODEC_MM_FLAGS_TVP : 0;
	int buf_size = vp9_max_mmu_buf_size(pbi->max_pic_w, pbi->max_pic_h);

	pbi->need_cache_size = buf_size * SZ_1M;
	pbi->sc_start_time = get_jiffies_64();
	if (pbi->mmu_enable && !pbi->is_used_v4l) {
		pbi->mmu_box = decoder_mmu_box_alloc_box(DRIVER_NAME,
			vdec->resman_ssid, FRAME_BUFFERS,
			pbi->need_cache_size,
			tvp_flag
			);
		if (!pbi->mmu_box) {
			vp9_err(pbi, 0, "vp9 alloc mmu box failed!!\n");
			return -1;
		}
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			pbi->mmu_box_1 = decoder_mmu_box_alloc_box(DRIVER_NAME,
			vdec->resman_ssid, FRAME_BUFFERS,
			pbi->need_cache_size,
			tvp_flag
			);
			if (!pbi->mmu_box_1) {
				vp9_err(pbi, 0, "vp9 alloc mmu box 1 failed!!\n");
				return -1;
			}
		}
#endif
	}
#ifdef VP9_10B_MMU_DW
	if (pbi->dw_mmu_enable && !pbi->is_used_v4l) {
		pbi->mmu_box_dw = decoder_mmu_box_alloc_box(DRIVER_NAME,
			vdec->resman_ssid, FRAME_BUFFERS,
			pbi->need_cache_size,
			tvp_flag
			);
		if (!pbi->mmu_box_dw) {
			vp9_err(pbi, 0, "vp9 alloc mmu dw box failed!!\n");
		}
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode) {
			pbi->mmu_box_dw_1 = decoder_mmu_box_alloc_box(DRIVER_NAME,
				vdec->resman_ssid, FRAME_BUFFERS,
				pbi->need_cache_size,
				tvp_flag
				);
			if (!pbi->mmu_box_dw_1) {
				vp9_err(pbi, 0, "vp9 alloc mmu dw box 1 failed!!\n");
			}
		}
#endif
	}
#endif
	pbi->bmmu_box = decoder_bmmu_box_alloc_box(
			DRIVER_NAME,
			vdec->resman_ssid,
			MAX_BMMU_BUFFER_NUM,
			PAGE_SHIFT,
			CODEC_MM_FLAGS_CMA_CLEAR |
			CODEC_MM_FLAGS_FOR_VDECODER |
			tvp_flag,
			BMMU_ALLOC_FLAGS_WAITCLEAR);
	if (!pbi->bmmu_box) {
		vp9_err(pbi, 0, "vp9 alloc bmmu box failed!!\n");
		return -1;
	}
	return 0;
}

static struct VP9Decoder_s *gHevc;

static int amvdec_vp9_probe(struct platform_device *pdev)
{
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	struct BUF_s *BUF;
	struct VP9Decoder_s *pbi;
	int ret;
#ifndef MULTI_INSTANCE_SUPPORT
	int i;
#endif
	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_GXL ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXL ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5) {
		pr_info("vp9 unsupported on cpu 0x%x\n", get_cpu_major_id());
		return -EINVAL;
	}
	pr_debug("%s\n", __func__);

	mutex_lock(&vvp9_mutex);
	pbi = vzalloc(sizeof(struct VP9Decoder_s));
	if (pbi == NULL) {
		pr_info("\namvdec_vp9 device data allocation failed\n");
		mutex_unlock(&vvp9_mutex);
		return -ENOMEM;
	}

	BUF = aml_media_mem_alloc(sizeof(struct BUF_s) * MAX_BUF_NUM, GFP_KERNEL);
	if (!BUF) {
		vfree(pbi);
		mutex_unlock(&vvp9_mutex);
		return -ENOMEM;
	}
	gHevc = pbi;
	memcpy(&BUF[0], &pbi->m_BUF[0], sizeof(struct BUF_s) * MAX_BUF_NUM);
	memset(pbi, 0, sizeof(struct VP9Decoder_s));
	memcpy(&pbi->m_BUF[0], &BUF[0], sizeof(struct BUF_s) * MAX_BUF_NUM);
	aml_media_mem_free(BUF);

	pbi->init_flag = 0;
	pbi->first_sc_checked= 0;

#ifdef NEW_FB_CODE
		config_hevc_irq_num(pbi);
#endif

	if (!hevc_is_support_4k()) {
		pbi->max_pic_w = 1920;
		pbi->max_pic_h = 1088;
	} else if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_SM1) {
		pbi->max_pic_w = 4096;
		pbi->max_pic_h = 2304;
	} else {
		pbi->max_pic_w = 8192;
		pbi->max_pic_h = 4608;
	}
	if (pdata->sys_info) {
		pbi->vvp9_amstream_dec_info = *pdata->sys_info;
		if ((pbi->vvp9_amstream_dec_info.width != 0) &&
			(pbi->vvp9_amstream_dec_info.height != 0)) {
			pbi->max_pic_w = pbi->vvp9_amstream_dec_info.width;
			pbi->max_pic_h = pbi->vvp9_amstream_dec_info.height;
		}
	} else {
		pbi->vvp9_amstream_dec_info.width = 0;
		pbi->vvp9_amstream_dec_info.height = 0;
		pbi->vvp9_amstream_dec_info.rate = 30;
	}

#ifdef MULTI_INSTANCE_SUPPORT
	pbi->eos = 0;
	pbi->start_process_time = 0;
	pbi->timeout_num = 0;
#endif
	pbi->fatal_error = 0;
	pbi->show_frame_num = 0;
	if (pdata == NULL) {
		pr_info("\namvdec_vp9 memory resource undefined.\n");
		vfree(pbi);
		mutex_unlock(&vvp9_mutex);
		return -EFAULT;
	}
	pbi->m_ins_flag = 0;
#ifdef MULTI_INSTANCE_SUPPORT
	pbi->platform_dev = pdev;
	platform_set_drvdata(pdev, pdata);
#endif
	pbi->double_write_mode = double_write_mode;
	pbi->mmu_enable = 1;
#ifdef VP9_10B_MMU_DW
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T5D) {
		pbi->dw_mmu_enable =
			(get_double_write_mode(pbi) & 0x20) ? 1 : 0;
	} else {
		pbi->dw_mmu_enable = 0;
	}
#endif
	if (amvdec_vp9_mmu_init(pbi) < 0) {
		vfree(pbi);
		mutex_unlock(&vvp9_mutex);
		pr_err("vp9 alloc bmmu box failed!!\n");
		return -1;
	}

	ret = decoder_bmmu_box_alloc_buf_phy(pbi->bmmu_box, WORK_SPACE_BUF_ID,
			work_buf_size, DRIVER_NAME, &pdata->mem_start);
	if (ret < 0) {
		uninit_mmu_buffers(pbi);
		vfree(pbi);
		mutex_unlock(&vvp9_mutex);
		return ret;
	}
	pbi->buf_size = work_buf_size;

#ifdef MULTI_INSTANCE_SUPPORT
	pbi->buf_start = pdata->mem_start;
#else
	if (!pbi->mmu_enable)
		pbi->mc_buf_spec.buf_end = pdata->mem_start + pbi->buf_size;

	for (i = 0; i < WORK_BUF_SPEC_NUM; i++)
		amvvp9_workbuff_spec[i].start_adr = pdata->mem_start;
#endif

	if (debug) {
		pr_info("===VP9 decoder mem resource 0x%lx size 0x%x\n",
				pdata->mem_start, pbi->buf_size);
	}
	pbi->no_head = no_head;
#ifdef MULTI_INSTANCE_SUPPORT
	pbi->cma_dev = pdata->cma_dev;
#else
	cma_dev = pdata->cma_dev;
#endif
	/* config endian */
	pbi->endian = HEVC_CONFIG_LITTLE_ENDIAN;
	if (is_support_vdec_canvas())
		pbi->endian = HEVC_CONFIG_BIG_ENDIAN;
	if (endian)
		pbi->endian = endian;

#ifdef MULTI_INSTANCE_SUPPORT
	pdata->private = pbi;
	pdata->dec_status = vvp9_dec_status;
	pdata->set_isreset = vvp9_set_isreset;
	is_reset = 0;
	if (vvp9_init(pdata) < 0) {
#else
	if (vvp9_init(pbi) < 0) {
#endif
		pr_info("\namvdec_vp9 init failed.\n");
		vp9_local_uninit(pbi);
		uninit_mmu_buffers(pbi);
		vfree(pbi);
		pdata->dec_status = NULL;
		mutex_unlock(&vvp9_mutex);
		return -ENODEV;
	}
	/*set the max clk for smooth playing...*/
	hevc_source_changed(VFORMAT_VP9,
			4096, 2048, 60);
	mutex_unlock(&vvp9_mutex);

	return 0;
}

static void vdec_fence_release(struct VP9Decoder_s *pbi,
				struct vdec_sync *sync)
{
	ulong expires;

	/* notify signal to wake up all fences. */
	vdec_timeline_increase(sync, VF_POOL_SIZE);

	expires = jiffies + msecs_to_jiffies(2000);
	while (!check_objs_all_signaled(sync)) {
		if (time_after(jiffies, expires)) {
			vp9_err(pbi, 0, "wait fence signaled timeout.\n");
			break;
		}
	}

	/* decreases refcnt of timeline. */
	vdec_timeline_put(sync);
}

static KV_INT_TO_VOID amvdec_vp9_remove(struct platform_device *pdev)
{
	struct VP9Decoder_s *pbi = gHevc;
	struct vdec_s *vdec = hw_to_vdec(pbi);
	int i;

	if (debug)
		pr_info("amvdec_vp9_remove\n");

	mutex_lock(&vvp9_mutex);

	vvp9_stop(pbi);

	hevc_source_changed(VFORMAT_VP9, 0, 0, 0);

	if (vdec->parallel_dec == 1) {
		for (i = 0; i < FRAME_BUFFERS; i++) {
			vdec->free_canvas_ex(pbi->common.buffer_pool->
				frame_bufs[i].buf.y_canvas_index, vdec->id);
			vdec->free_canvas_ex(pbi->common.buffer_pool->
				frame_bufs[i].buf.uv_canvas_index, vdec->id);
		}
	}

#ifdef DEBUG_PTS
	pr_info("pts missed %ld, pts hit %ld, duration %d\n",
			pbi->pts_missed, pbi->pts_hit, pbi->frame_dur);
#endif
	mem_map_mode = 0;

	if (pbi->enable_fence)
		vdec_fence_release(pbi, vdec->sync);

	vfree(pbi);
	mutex_unlock(&vvp9_mutex);

	return KV_RET_x_TO_VOID(0);
}

/****************************************/

static struct platform_driver amvdec_vp9_driver = {
	.probe = amvdec_vp9_probe,
	.remove = amvdec_vp9_remove,
#ifdef CONFIG_PM
	.suspend = amhevc_suspend,
	.resume = amhevc_resume,
#endif
	.driver = {
		.name = DRIVER_NAME,
	}
};

static unsigned char get_data_check_sum
	(struct VP9Decoder_s *pbi, int size)
{
	int jj;
	int sum = 0;
	u8 *data = NULL;

	if (vdec_secure(hw_to_vdec(pbi)))
		return 0;

	if (!pbi->chunk->block->is_mapped)
		data = codec_mm_vmap(pbi->chunk->block->start +
			pbi->data_offset, size);
	else
		data = ((u8 *)pbi->chunk->block->start_virt) +
			pbi->data_offset;

	for (jj = 0; jj < size; jj++)
		sum += data[jj];

	vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
		"%s: size 0x%x sum 0x%x %02x %02x %02x %02x %02x %02x .. %02x %02x %02x %02x\n",
		__func__, size, sum,
		(size < 1) ? 0 : data[0],
		(size < 2) ? 0 : data[1],
		(size < 3) ? 0 : data[2],
		(size < 4) ? 0 : data[3],
		(size < 5) ? 0 : data[4],
		(size < 6) ? 0 : data[5],
		(size < 4) ? 0 : data[size - 4],
		(size < 3) ? 0 : data[size - 3],
		(size < 2) ? 0 : data[size - 2],
		(size < 1) ? 0 : data[size - 1]);

	if (!pbi->chunk->block->is_mapped)
		codec_mm_unmap_phyaddr(data);
	return sum;
}

static void dump_data(struct VP9Decoder_s *pbi, int size)
{
	int jj;
	u8 *data = NULL;
	int padding_size = pbi->data_offset &
		(VDEC_FIFO_ALIGN - 1);

	if (!pbi->chunk->block->is_mapped)
		data = codec_mm_vmap(pbi->chunk->block->start +
			pbi->data_offset, size);
	else
		data = ((u8 *)pbi->chunk->block->start_virt) +
			pbi->data_offset;

	vp9_print(pbi, PRINT_FLAG_VDEC_DATA, "padding: ");
	for (jj = padding_size; jj > 0; jj--)
		vp9_print_cont(pbi,
			0,
			"%02x ", *(data - jj));
	vp9_print_cont(pbi, 0, "data adr %p\n",
		data);

	for (jj = 0; jj < size; jj++) {
		if ((jj & 0xf) == 0)
			vp9_print(pbi,
				PRINT_FLAG_VDEC_DATA, "%06x:", jj);
		vp9_print_cont(pbi,
			0,
			"%02x ", data[jj]);
		if (((jj + 1) & 0xf) == 0)
			vp9_print_cont(pbi, 0, "\n");
	}
	vp9_print_cont(pbi, 0, "\n");

	if (!pbi->chunk->block->is_mapped)
		codec_mm_unmap_phyaddr(data);
}

#ifdef NEW_FB_CODE
static void vp9_work_back(struct work_struct *work)
{
	struct VP9Decoder_s *pbi = container_of(work,
		struct VP9Decoder_s, work_back);
	struct vdec_s *vdec = hw_to_vdec(pbi);

	vp9_work_back_implement(pbi, vdec);
}
static void vp9_work_back_implement(struct VP9Decoder_s *pbi,
	struct vdec_s *vdec)
{
	vp9_print(pbi, PRINT_FLAG_VDEC_STATUS, "%s result %x\n",
		__func__, pbi->dec_back_result);

	if (pbi->dec_back_result == DEC_BACK_RESULT_TIMEOUT) {
		int i;
		struct PIC_BUFFER_CONFIG_s* pic = pbi->next_be_decode_pic[pbi->fb_rd_pos];
		struct PIC_BUFFER_CONFIG_s* ref_pic;

		WRITE_VREG(HEVC_DEC_STATUS_DBE, HEVC_DEC_IDLE);
		amhevc_stop_b();

		mutex_lock(&pbi->fb_mutex);
		pbi->backend_decoded_count++;
		pic->error_mark = 1;
		pic->back_done_mark = 1;

		pic->backend_ref--;
		for (i = 0; i < REFS_PER_FRAME; i++) {
			ref_pic = pic->pic_refs[i];
			if (ref_pic)
				ref_pic->backend_ref--;
		}

		pbi->fb_rd_pos++;
		if (pbi->fb_rd_pos >= pbi->fb_ifbuf_num)
				pbi->fb_rd_pos = 0;

		pbi->wait_working_buf = 0;
		mutex_unlock(&pbi->fb_mutex);
	}

	if (pbi->stat & STAT_TIMER_BACK_ARM) {
		del_timer_sync(&pbi->timer_back);
		pbi->stat &= ~STAT_TIMER_BACK_ARM;
	}

	if (!vdec->back_pic_done && (pbi->front_back_mode == 1)) {
		fb_hw_status_clear(false);
		vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
			"%s, clear back, status 0x%x, status_back 0x%x\n",
			__func__, pbi->dec_status, pbi->dec_status_back);
	}

	if (pbi->front_back_mode == 1)
		amhevc_stop_b();
	else if (fb_ucode_debug == 1)
		amhevc_stop();
	if (without_display_mode == 1) {
		vvp9_vf_put(vvp9_vf_get(pbi), pbi);
	}
	vdec_core_finish_run(vdec, CORE_MASK_HEVC_BACK);

	if (pbi->vdec_back_cb)
		pbi->vdec_back_cb(hw_to_vdec(pbi), pbi->vdec_back_cb_arg, CORE_MASK_HEVC_BACK);

}

#endif

static void vp9_work_implement(struct VP9Decoder_s *pbi)
{
	struct vdec_s *vdec = hw_to_vdec(pbi);
	struct VP9_Common_s *cm = &pbi->common;
	/* finished decoding one frame or error,
	 * notify vdec core to switch context
	 */
	ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_WORKER_START);
	if (pbi->dec_result == DEC_RESULT_AGAIN) {
		vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_EVENT_AGAIN, CORE_MASK_HEVC);
		ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_WORKER_AGAIN);
	}
	vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
		"%s dec_result %d %x %x %x\n",
		__func__,
		pbi->dec_result,
		READ_VREG(HEVC_STREAM_LEVEL),
		READ_VREG(HEVC_STREAM_WR_PTR),
		READ_VREG(HEVC_STREAM_RD_PTR));

	if (pbi->dec_result == DEC_INIT_PICLIST) {
		init_pic_list(pbi);
		pbi->pic_list_init_done = true;
		vdec_up(vdec);
		return;
	}

	if (pbi->dec_result == DEC_RESULT_NEED_MORE_BUFFER) {
		reset_process_time(pbi);
		if (!get_free_buf_count(pbi)) {
			pbi->dec_result = DEC_RESULT_NEED_MORE_BUFFER;
			vdec_schedule_work(&pbi->work);
		} else {
			int i;

			if (pbi->mmu_enable)
				vp9_recycle_mmu_buf_tail(pbi);

			if (pbi->frame_count > 0)
				vp9_bufmgr_postproc(pbi);

			for (i = 0; i < (RPM_END - RPM_BEGIN); i += 4) {
				int ii;
				for (ii = 0; ii < 4; ii++)
					pbi->vp9_param.l.data[i + ii] =
						pbi->rpm_ptr[i + 3 - ii];
			}
			continue_decoding(pbi);
			pbi->postproc_done = 0;
			pbi->process_busy = 0;
		}
		return;
	}

	if (((pbi->dec_result == DEC_RESULT_GET_DATA) ||
		(pbi->dec_result == DEC_RESULT_GET_DATA_RETRY))
		&& (hw_to_vdec(pbi)->next_status !=
		VDEC_STATUS_DISCONNECTED)) {
		if (!vdec_has_more_input(vdec)) {
			pbi->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&pbi->work);
			return;
		}

		if (pbi->dec_result == DEC_RESULT_GET_DATA) {
			vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
				"%s DEC_RESULT_GET_DATA %x %x %x\n",
				__func__,
				READ_VREG(HEVC_STREAM_LEVEL),
				READ_VREG(HEVC_STREAM_WR_PTR),
				READ_VREG(HEVC_STREAM_RD_PTR));
			vdec_vframe_dirty(vdec, pbi->chunk);
			vdec_clean_input(vdec);
		}

		if (get_free_buf_count(pbi) >=
			pbi->run_ready_min_buf_num) {
			int r;
			int decode_size;
			r = vdec_prepare_input(vdec, &pbi->chunk);
			if (r < 0) {
				pbi->dec_result = DEC_RESULT_GET_DATA_RETRY;

				vp9_print(pbi,
					PRINT_FLAG_VDEC_DETAIL,
					"amvdec_vh265: Insufficient data\n");

				vdec_schedule_work(&pbi->work);
				return;
			}
			pbi->dec_result = DEC_RESULT_NONE;
			vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
				"%s: chunk size 0x%x sum 0x%x\n",
				__func__, r,
				(debug & PRINT_FLAG_VDEC_STATUS) ?
				get_data_check_sum(pbi, r) : 0
				);

			if (debug & PRINT_FLAG_VDEC_DATA)
				dump_data(pbi, pbi->data_size);

			decode_size = pbi->data_size +
				(pbi->data_offset & (VDEC_FIFO_ALIGN - 1));

			WRITE_VREG(HEVC_DECODE_SIZE,
				READ_VREG(HEVC_DECODE_SIZE) + decode_size);

			vdec_enable_input(vdec);

			WRITE_VREG(HEVC_DEC_STATUS_REG, HEVC_ACTION_DONE);

			start_process_time(pbi);

		} else{
			pbi->dec_result = DEC_RESULT_GET_DATA_RETRY;

			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"amvdec_vh265: Insufficient data\n");

			vdec_schedule_work(&pbi->work);
		}
		return;
	} else if (pbi->dec_result == DEC_RESULT_DONE) {
#ifdef SUPPORT_FB_DECODING
		if (pbi->used_stage_buf_num > 0) {
#ifndef FB_DECODING_TEST_SCHEDULE
			if (!is_s2_decoding_finished(pbi)) {
				vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
					"s2 decoding not done, check again later\n");
				vdec_schedule_work(&pbi->work);
			}
#endif
			inc_s2_pos(pbi);
			if (mcrcc_cache_alg_flag)
				dump_hit_rate(pbi);
		}
#endif
		/* if (!pbi->ctx_valid)
			pbi->ctx_valid = 1; */
		pbi->slice_idx++;
		pbi->frame_count++;
		pbi->process_state = PROC_STATE_INIT;
		decode_frame_count[pbi->index] = pbi->frame_count;

		if (pbi->mmu_enable) {
			pbi->used_4k_num =
				(READ_VREG(HEVC_SAO_MMU_STATUS) >> 16);
			if (pbi->front_back_mode == 0) {
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
				vp9_recycle_mmu_buf_tail(pbi);
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);
			}
		}
		vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
			"%s (===> %d) dec_result %d %x %x %x shiftbytes 0x%x decbytes 0x%x\n",
			__func__,
			pbi->frame_count,
			pbi->dec_result,
			READ_VREG(HEVC_STREAM_LEVEL),
			READ_VREG(HEVC_STREAM_WR_PTR),
			READ_VREG(HEVC_STREAM_RD_PTR),
			READ_VREG(HEVC_SHIFT_BYTE_COUNT),
			READ_VREG(HEVC_SHIFT_BYTE_COUNT) -
			pbi->start_shift_bytes
			);
		vdec_vframe_dirty(hw_to_vdec(pbi), pbi->chunk);
		if (pbi->dec_status == HEVC_DECPIC_DATA_DONE)
			vdec_code_rate(vdec, READ_VREG(HEVC_SHIFT_BYTE_COUNT) - pbi->start_shift_bytes);
	} else if (pbi->dec_result == DEC_RESULT_AGAIN) {
		/*
			stream base: stream buf empty or timeout
			frame base: vdec_prepare_input fail
		*/
		if (!vdec_has_more_input(vdec)) {
			pbi->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&pbi->work);
			return;
		}
	} else if (pbi->dec_result == DEC_RESULT_EOS) {
		vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
			"%s: end of stream\n",
			__func__);
		pbi->eos = 1;
		if (cm->new_fb_idx != INVALID_IDX)
			vp9_bufmgr_postproc(pbi);

		vdec_vframe_dirty(hw_to_vdec(pbi), pbi->chunk);
		vdec_code_rate(vdec, READ_VREG(HEVC_SHIFT_BYTE_COUNT) - pbi->start_shift_bytes);
	} else if (pbi->dec_result == DEC_RESULT_FORCE_EXIT) {
		vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
			"%s: force exit\n",
			__func__);
		if (pbi->stat & STAT_VDEC_RUN) {
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1)
		amhevc_stop_f();
	else
#endif
		{
			amhevc_stop();
		}
			pbi->stat &= ~STAT_VDEC_RUN;
		}

		if (pbi->stat & STAT_ISR_REG) {
#ifdef MULTI_INSTANCE_SUPPORT
			if (!pbi->m_ins_flag)
#endif
				WRITE_VREG(pbi->ASSIST_MBOX0_MASK, 0);
			vdec_free_irq(VDEC_IRQ_0, (void *)pbi);
			pbi->stat &= ~STAT_ISR_REG;
		}
	} else if (pbi->dec_result == DEC_RESULT_UNFINISH) {
		pbi->frame_count++;
		pbi->process_state = PROC_STATE_INIT;

		if (pbi->mmu_enable) {
			pbi->used_4k_num =
				(READ_VREG(HEVC_SAO_MMU_STATUS) >> 16);
			if (pbi->front_back_mode == 0) {
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START);
				vp9_recycle_mmu_buf_tail(pbi);
				ATRACE_COUNTER(pbi->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END);
			}
		}
		vdec_code_rate(vdec, READ_VREG(HEVC_SHIFT_BYTE_COUNT) - pbi->start_shift_bytes);
		vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
			"%s (===> %d) dec_result %d %x %x %x shiftbytes 0x%x decbytes 0x%x\n",
			__func__,
			pbi->frame_count,
			pbi->dec_result,
			READ_VREG(HEVC_STREAM_LEVEL),
			READ_VREG(HEVC_STREAM_WR_PTR),
			READ_VREG(HEVC_STREAM_RD_PTR),
			READ_VREG(HEVC_SHIFT_BYTE_COUNT),
			READ_VREG(HEVC_SHIFT_BYTE_COUNT) -
			pbi->start_shift_bytes
			);
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode == 1)
			amhevc_stop_f();
		else
#endif
		{
			amhevc_stop();
		}
	}

#ifdef NEW_FB_CODE
	if (!vdec->front_pic_done && (pbi->front_back_mode == 1)) {
		fb_hw_status_clear(true);
		vp9_print(pbi, PRINT_FLAG_VDEC_STATUS,
			"%s, clear front, status 0x%x, status_back 0x%x\n",
			__func__, pbi->dec_status, pbi->dec_status_back);
	}
#endif

	if (pbi->stat & STAT_VDEC_RUN) {
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1)
		amhevc_stop_f();
	else
#endif
	{
		amhevc_stop();
	}
		pbi->stat &= ~STAT_VDEC_RUN;
	}

	if (pbi->stat & STAT_TIMER_ARM) {
		del_timer_sync(&pbi->timer);
		pbi->stat &= ~STAT_TIMER_ARM;
	}
	/* mark itself has all HW resource released and input released */
	ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_WORKER_END);
#ifdef SUPPORT_FB_DECODING
	if (pbi->used_stage_buf_num > 0)
		vdec_core_finish_run(hw_to_vdec(pbi), CORE_MASK_HEVC_BACK);
	else
		vdec_core_finish_run(hw_to_vdec(pbi), CORE_MASK_VDEC_1
				| CORE_MASK_HEVC
				| CORE_MASK_HEVC_FRONT
				| CORE_MASK_HEVC_BACK
				);
#else
	if (vdec->parallel_dec == 1)
		vdec_core_finish_run(vdec, CORE_MASK_HEVC);
	else
		vdec_core_finish_run(hw_to_vdec(pbi), CORE_MASK_VDEC_1
					| CORE_MASK_HEVC);
#endif
	trigger_schedule(pbi);
}

static void vp9_work(struct work_struct *work)
{
	struct VP9Decoder_s *pbi = container_of(work,
		struct VP9Decoder_s, work);

	vp9_work_implement(pbi);
}

static int vp9_hw_ctx_restore(struct VP9Decoder_s *pbi)
{
	/* new to do ... */
#if (!defined SUPPORT_FB_DECODING)
	vvp9_prot_init(pbi, HW_MASK_FRONT | HW_MASK_BACK);
#elif (defined FB_DECODING_TEST_SCHEDULE)
	vvp9_prot_init(pbi, HW_MASK_FRONT | HW_MASK_BACK);
#else
	if (pbi->used_stage_buf_num > 0)
		vvp9_prot_init(pbi, HW_MASK_FRONT);
	else
		vvp9_prot_init(pbi, HW_MASK_FRONT | HW_MASK_BACK);
#endif
	return 0;
}

static bool is_available_buffer(struct VP9Decoder_s *pbi)
{
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);
	int i, free_count = 0;

	if (ctx->cap_pool.dec < pbi->used_buf_num) {
		free_count = v4l2_m2m_num_dst_bufs_ready(ctx->m2m_ctx);
		if (free_count &&
			!ctx->fb_ops.query(&ctx->fb_ops, &pbi->fb_token)) {
			return false;
		}
	}

	for (i = 0; i < pbi->used_buf_num; ++i) {
		if ((frame_bufs[i].ref_count == 0) &&
			(frame_bufs[i].buf.vf_ref == 0) &&
			frame_bufs[i].buf.cma_alloc_addr) {
			free_count++;
		}
	}

	return free_count < pbi->run_ready_min_buf_num ? 0 : 1;
}

#ifdef NEW_FB_CODE
	/*run_ready_back*/
static unsigned long check_input_data(struct vdec_s *vdec, unsigned long mask)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	//pr_err("check_input_data\n");
	if (pbi->front_back_mode == 1) {
		if (((pbi->fb_wr_pos != pbi->fb_rd_pos) || pbi->wait_working_buf))
			return mask;
		else {
			//pr_err("%x, wr %d rd %d, wait %d\n",
				//READ_VREG(HEVC_DEC_STATUS_DBE), pbi->fb_wr_pos, pbi->fb_rd_pos, pbi->wait_working_buf);
			return 0;
		}
	} else if (pbi->front_back_mode) {
		if ((pbi->fb_wr_pos != pbi->fb_rd_pos)  || pbi->wait_working_buf)
			return mask;
		else
			return 0;
	}
	return 0;
}
#endif

static unsigned long run_ready(struct vdec_s *vdec, unsigned long mask)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	int tvp = vdec_secure(hw_to_vdec(pbi)) ?
		CODEC_MM_FLAGS_TVP : 0;
	unsigned long ret = 0;

	if (!(pbi->pic_list_init_done && pbi->pic_list_init_done2) || pbi->eos)
		return ret;
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode && pbi->wait_working_buf)
		return 0xffffffff;
#endif

	if (!pbi->first_sc_checked && pbi->mmu_enable) {
		int size;
		void * mmu_box;

		if (pbi->is_used_v4l) {
			struct aml_vcodec_ctx *ctx =
				(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);
			mmu_box = ctx->mmu_box;
		} else
			mmu_box = pbi->mmu_box;

		size = decoder_mmu_box_sc_check(mmu_box, tvp);
		pbi->first_sc_checked = 1;
		vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL, "vp9 cached=%d  need_size=%d speed= %lld ms\n",
			size, (pbi->need_cache_size >> PAGE_SHIFT),
			(get_jiffies_64() - pbi->sc_start_time) * (1000/HZ));
	}

#ifdef SUPPORT_FB_DECODING
	if (pbi->used_stage_buf_num > 0) {
		if (mask & CORE_MASK_HEVC_FRONT) {
			if (get_free_stage_buf_num(pbi) > 0
				&& mv_buf_available(pbi))
				ret |= CORE_MASK_HEVC_FRONT;
		}
		if (mask & CORE_MASK_HEVC_BACK) {
			if (s2_buf_available(pbi) &&
				(get_free_buf_count(pbi) >=
				pbi->run_ready_min_buf_num)) {
				ret |= CORE_MASK_HEVC_BACK;
				pbi->back_not_run_ready = 0;
			} else
				pbi->back_not_run_ready = 1;
#if 0
			if (get_free_buf_count(pbi) <
				run_ready_min_buf_num)
				dump_pic_list(pbi);
#endif
		}
	} else if (get_free_buf_count(pbi) >=
		pbi->run_ready_min_buf_num)
		ret = CORE_MASK_VDEC_1 | CORE_MASK_HEVC
			| CORE_MASK_HEVC_FRONT
			| CORE_MASK_HEVC_BACK;

	if (ret & CORE_MASK_HEVC_FRONT)
		not_run_ready[pbi->index] = 0;
	else
		not_run_ready[pbi->index]++;

	if (ret & CORE_MASK_HEVC_BACK)
		not_run2_ready[pbi->index] = 0;
	else
		not_run2_ready[pbi->index]++;

	vp9_print(pbi,
		PRINT_FLAG_VDEC_DETAIL, "%s mask %lx=>%lx (%d %d %d %d)\n",
		__func__, mask, ret,
		get_free_stage_buf_num(pbi),
		mv_buf_available(pbi),
		s2_buf_available(pbi),
		get_free_buf_count(pbi)
		);

	return ret;

#else
	if (get_free_buf_count(pbi) >=
		pbi->run_ready_min_buf_num) {
		if (vdec->parallel_dec == 1)
		ret = CORE_MASK_HEVC;
		else
			ret = CORE_MASK_VDEC_1 | CORE_MASK_HEVC;
	}

	if (pbi->is_used_v4l) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(pbi->v4l2_ctx);

		if (ctx->param_sets_from_ucode) {
			if (pbi->v4l_params_parsed) {
				if (ctx->cap_pool.dec < pbi->used_buf_num) {
					if (is_available_buffer(pbi))
						ret = CORE_MASK_HEVC;
					else
						ret = 0;
				}
			} else {
				if (ctx->v4l_resolution_change)
					ret = 0;
			}
		} else if (ctx->cap_pool.in < ctx->dpb_size) {
			if (v4l2_m2m_num_dst_bufs_ready(ctx->m2m_ctx) <
				pbi->run_ready_min_buf_num)
				ret = 0;
		}
	}

	if (ret)
		not_run_ready[pbi->index] = 0;
	else
		not_run_ready[pbi->index]++;

#ifdef NEW_FB_CODE
		ret = ret ? mask : mask & ~(CORE_MASK_HEVC);
#endif

	vp9_print(pbi,
		PRINT_FLAG_VDEC_DETAIL, "%s mask %lx=>%lx\n",
		__func__, mask, ret);
	return ret;
#endif
}

static void vp9_frame_mode_pts_save(struct VP9Decoder_s *pbi)
{
	int i = 0;

	if (pbi->chunk == NULL)
		return;
	vp9_print(pbi, VP9_DEBUG_OUT_PTS,
		"run front: pts %d, pts64 %lld, ts: %lld\n",
		pbi->chunk->pts, pbi->chunk->pts64, pbi->chunk->timestamp);
	for (i = (FRAME_BUFFERS - 1); i > 0; i--) {
		pbi->frame_mode_pts_save[i] = pbi->frame_mode_pts_save[i - 1];
		pbi->frame_mode_pts64_save[i] = pbi->frame_mode_pts64_save[i - 1];
	}
	pbi->frame_mode_pts_save[0] = pbi->chunk->pts;
	pbi->frame_mode_pts64_save[0] = pbi->chunk->pts64;

	if (pbi->is_used_v4l && !v4l_bitstream_id_enable)
		pbi->frame_mode_pts64_save[0] = pbi->chunk->timestamp;
}

static void run_front(struct vdec_s *vdec)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	int ret, size;

	run_count[pbi->index]++;
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "run_count = %d\n", run_count[pbi->index]);
	/* pbi->chunk = vdec_prepare_input(vdec); */
#if (!defined SUPPORT_FB_DECODING)
#ifdef NEW_FRONT_BACK_CODE
	if (pbi->front_back_mode) {
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "Start FrontEnd Decoding %d\n", pbi->frontend_decoded_count);
		vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "copy loopbuf to next_bk[%d]\n",pbi->fb_wr_pos);
		if (pbi->front_back_mode == 1) {
			copy_loopbufs_ptr(&pbi->next_bk[pbi->fb_wr_pos], &pbi->fr);
			amhevc_reset_f();
		} else
			hevc_reset_core(vdec);

	} else
#endif
	hevc_reset_core(vdec);
#elif (defined FB_DECODING_TEST_SCHEDULE)
	hevc_reset_core(vdec);
#else
	if (pbi->used_stage_buf_num > 0)
		fb_reset_core(vdec, HW_MASK_FRONT);
	else
		hevc_reset_core(vdec);
#endif
	if ((vdec_frame_based(vdec)) &&
		(pbi->dec_result == DEC_RESULT_UNFINISH)) {
		u32 res_byte = pbi->data_size - pbi->consume_byte;

		vp9_print(pbi, VP9_DEBUG_BUFMGR,
			"%s before, consume 0x%x, size 0x%x, offset 0x%x, res 0x%x\n", __func__,
			pbi->consume_byte, pbi->data_size, pbi->data_offset + pbi->consume_byte, res_byte);

		pbi->data_invalid = vdec_offset_prepare_input(vdec, pbi->consume_byte, pbi->data_offset, pbi->data_size);
		pbi->data_offset -= (pbi->data_invalid - pbi->consume_byte);
		pbi->data_size += (pbi->data_invalid - pbi->consume_byte);
		size = pbi->data_size;
		WRITE_VREG(HEVC_ASSIST_SCRATCH_C, pbi->data_invalid);

		vp9_print(pbi, VP9_DEBUG_BUFMGR,
			"%s after, consume 0x%x, size 0x%x, offset 0x%x, invalid 0x%x, res 0x%x\n", __func__,
			pbi->consume_byte, pbi->data_size, pbi->data_offset, pbi->data_invalid, res_byte);
	} else {
		size = vdec_prepare_input(vdec, &pbi->chunk);
		if (size < 0) {
			input_empty[pbi->index]++;

			pbi->dec_result = DEC_RESULT_AGAIN;

			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"ammvdec_vp9: Insufficient data\n");

			vdec_schedule_work(&pbi->work);
			return;
		}
		if ((vdec_frame_based(vdec)) &&
			(pbi->chunk != NULL)) {
			pbi->data_offset = pbi->chunk->offset;
			pbi->data_size = size;
		}
		WRITE_VREG(HEVC_ASSIST_SCRATCH_C, 0);
	}

	input_empty[pbi->index] = 0;

	pbi->start_shift_bytes = READ_VREG(HEVC_SHIFT_BYTE_COUNT);

	vp9_frame_mode_pts_save(pbi);

	if (debug & PRINT_FLAG_VDEC_STATUS) {
		int ii;
		vp9_print(pbi, 0,
			"%s (%d): size 0x%x (0x%x 0x%x) sum 0x%x (%x %x %x %x %x) bytes 0x%x",
			__func__,
			pbi->frame_count, size,
			pbi->chunk ? pbi->data_size : 0,
			pbi->chunk ? pbi->data_offset : 0,
			pbi->chunk ? ((vdec_frame_based(vdec) &&
			(debug & PRINT_FLAG_VDEC_STATUS)) ?
			get_data_check_sum(pbi, size) : 0) : 0,
		READ_VREG(HEVC_STREAM_START_ADDR),
		READ_VREG(HEVC_STREAM_END_ADDR),
		READ_VREG(HEVC_STREAM_LEVEL),
		READ_VREG(HEVC_STREAM_WR_PTR),
		READ_VREG(HEVC_STREAM_RD_PTR),
		pbi->start_shift_bytes);

		if (!vdec_secure(hw_to_vdec(pbi)) &&
			vdec_frame_based(vdec) && pbi->chunk) {
			u8 *data = NULL;

			if (!pbi->chunk->block->is_mapped)
				data = codec_mm_vmap(pbi->chunk->block->start +
					pbi->data_offset, 8);
			else
				data = ((u8 *)pbi->chunk->block->start_virt) +
					pbi->data_offset;

			vp9_print_cont(pbi, 0, "data adr %p:",
				data);
			for (ii = 0; ii < 8; ii++)
				vp9_print_cont(pbi, 0, "%02x ",
					data[ii]);

			if (!pbi->chunk->block->is_mapped)
				codec_mm_unmap_phyaddr(data);
		}
		vp9_print_cont(pbi, 0, "\n");
	}
	ATRACE_COUNTER(pbi->trace.decode_run_time_name, TRACE_RUN_LOADING_FW_START);
	if (test_debug == 4) {
		test_debug = 0;
		pbi->dec_result = DEC_RESULT_AGAIN;

		vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
			"ammvdec_vp9: next %d\n", test_debug);

		vdec_schedule_work(&pbi->work);
		return;
	}
	pbi->dec_result = DEC_RESULT_NONE;
	if (vdec->mc_loaded) {
	/*firmware have load before,
		and not changes to another.
		ignore reload.
	*/
	} else {
#ifdef NEW_FB_CODE
			if (pbi->front_back_mode == 1 || pbi->front_back_mode == 3)
				ret = amhevc_loadmc_ex(vdec, "vp9_front", pbi->fw->data);
			else
#endif
			ret = amhevc_loadmc_ex(vdec, NULL, pbi->fw->data);
			if (ret < 0) {
			amhevc_disable();
			vp9_print(pbi, PRINT_FLAG_ERROR,
				"VP9: the %s fw loading failed, err: %x\n",
				fw_tee_enabled() ? "TEE" : "local", ret);
			pbi->dec_result = DEC_RESULT_FORCE_EXIT;
			vdec_schedule_work(&pbi->work);
			return;
		}
		//vdec->mc_loaded = 1;
		vdec->mc_type = VFORMAT_VP9;
	}
	ATRACE_COUNTER(pbi->trace.decode_run_time_name, TRACE_RUN_LOADING_FW_END);

	ATRACE_COUNTER(pbi->trace.decode_run_time_name, TRACE_RUN_LOADING_RESTORE_START);
	if (test_debug == 2) {
		test_debug = 0;
		pbi->dec_result = DEC_RESULT_AGAIN;

		vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
			"ammvdec_vp9: next %d\n", test_debug);

		vdec_schedule_work(&pbi->work);
		return;
	}
	/*
		HEVC_COMPATIBILITY
		bit[1] 1: open efficiency mode, 0: close efficiency mode
	*/
	if (efficiency_mode) {
		WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) | (1<<1)));
	} else {
		WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) & (~(1<<1))));
	}
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1 || pbi->front_back_mode == 3) {
		u32 decode_mode;
		/*check to do*/
		vp9_hw_init(pbi, pbi->frontend_decoded_count == 0, 1, 0);
		if (test_debug == 10) {

			pbi->dec_result = DEC_RESULT_AGAIN;

			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"ammvdec_vp9: next %d\n", test_debug);
			test_debug = 0;
			vdec_schedule_work(&pbi->work);
			return;
		}
			//config_decode_mode(hevc);
			//config_decode_mode(pbi);
			if (vdec_frame_based(hw_to_vdec(pbi)))
			decode_mode = pbi->no_head ?
				DECODE_MODE_MULTI_FRAMEBASE_NOHEAD :
				DECODE_MODE_MULTI_FRAMEBASE;
		else
			decode_mode = DECODE_MODE_MULTI_STREAMBASE;
		WRITE_VREG(DECODE_MODE, decode_mode);
		if (test_debug == 11) {

			pbi->dec_result = DEC_RESULT_AGAIN;

			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"ammvdec_vp9: next %d\n", test_debug);
			test_debug = 0;
			vdec_schedule_work(&pbi->work);
			return;
		}
		//pyx delete? I think no need
		/*WRITE_VREG(HEVC_DECODE_PIC_BEGIN_REG,
			pbi->frontend_decoded_count);*/
		if (pbi->front_back_mode == 1)
			config_bufstate_front_hw(pbi);
		if (test_debug == 12) {

			pbi->dec_result = DEC_RESULT_AGAIN;

			vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
				"ammvdec_vp9: next %d\n", test_debug);
			test_debug = 0;
			vdec_schedule_work(&pbi->work);
			return;
		}
	} else
#endif
	if (vp9_hw_ctx_restore(pbi) < 0) {
		vdec_schedule_work(&pbi->work);
		return;
	}
	ATRACE_COUNTER(pbi->trace.decode_run_time_name, TRACE_RUN_LOADING_RESTORE_END);
	if (test_debug == 3) {
		test_debug = 0;
		pbi->dec_result = DEC_RESULT_AGAIN;

		vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
			"ammvdec_vp9: next %d\n", test_debug);

		vdec_schedule_work(&pbi->work);
		return;
	}

	vdec_enable_input(vdec);

#ifdef NEW_FRONT_BACK_CODE
	if (pbi->front_back_mode == 1) {
		int i;
		WRITE_VREG(VP9_CONTROL, 1); // Enable vp9_enable
		for (i = 0; i < 8; i++) {
		WRITE_VREG(VP9_QUANT_WR, pbi->vp9_segment_data[i]);
		}
	}
#endif
	WRITE_VREG(HEVC_DEC_STATUS_REG, HEVC_ACTION_DONE);

	if (vdec_frame_based(vdec)) {
		if (debug & PRINT_FLAG_VDEC_DATA)
			dump_data(pbi, pbi->data_size);

		WRITE_VREG(HEVC_SHIFT_BYTE_COUNT, 0);
		size = pbi->data_size +
			(pbi->data_offset & (VDEC_FIFO_ALIGN - 1));
		if (vdec->mvfrm)
			vdec->mvfrm->frame_size = pbi->data_size;
	}

	WRITE_VREG(HEVC_DECODE_SIZE, size);
	WRITE_VREG(HEVC_DECODE_COUNT, pbi->slice_idx);
	pbi->init_flag = 1;
//pyx ucode test
	WRITE_VREG(DECODE_STOP_POS, udebug_flag);
	vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
		"%s: start hevc (%x %x %x %x)\n",
		__func__,
		READ_VREG(HEVC_DEC_STATUS_REG),
		READ_VREG(HEVC_MPC_E),
		READ_VREG(HEVC_MPSR),READ_VREG(DECODE_STOP_POS));

	start_process_time(pbi);
	mod_timer(&pbi->timer, jiffies);
	pbi->stat |= STAT_TIMER_ARM;
	pbi->stat |= STAT_ISR_REG;
	if (test_debug == 1) {
		test_debug = 0;
		pbi->dec_result = DEC_RESULT_AGAIN;

		vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
			"ammvdec_vp9: next %d\n", test_debug);

		vdec_schedule_work(&pbi->work);
		return;
	}
#ifdef NEW_FB_CODE
	if (pbi->front_back_mode == 1)
		amhevc_start_f();
	else
#endif
	amhevc_start();
	vdec_profile(hw_to_vdec(pbi), VDEC_PROFILE_DECODER_START, CORE_MASK_HEVC);

	pbi->stat |= STAT_VDEC_RUN;
}

#ifdef SUPPORT_FB_DECODING
static void mpred_process(struct VP9Decoder_s *pbi)
{
	union param_u *params = &pbi->s1_param;
	unsigned char use_prev_frame_mvs =
		!params->p.error_resilient_mode &&
		params->p.width == pbi->s1_width &&
		params->p.height == pbi->s1_height &&
		!pbi->s1_intra_only &&
		pbi->s1_last_show_frame &&
		(pbi->s1_frame_type != KEY_FRAME);
	pbi->s1_width = params->p.width;
	pbi->s1_height = params->p.height;
	pbi->s1_frame_type = params->p.frame_type;
	pbi->s1_intra_only =
		(params->p.show_frame ||
		params->p.show_existing_frame)
		? 0 : params->p.intra_only;
	if ((pbi->s1_frame_type != KEY_FRAME)
		&& (!pbi->s1_intra_only)) {
		unsigned int data32;
		int mpred_mv_rd_end_addr;

		mpred_mv_rd_end_addr =
			pbi->s1_mpred_mv_wr_start_addr_pre
			+ (pbi->lcu_total * MV_MEM_UNIT);

		WRITE_VREG(HEVC_MPRED_CTRL3, 0x24122412);
		WRITE_VREG(HEVC_MPRED_ABV_START_ADDR,
			pbi->work_space_buf->
			mpred_above.buf_start);

		data32 = READ_VREG(HEVC_MPRED_CTRL4);

		data32 &=  (~(1 << 6));
		data32 |= (use_prev_frame_mvs << 6);
		WRITE_VREG(HEVC_MPRED_CTRL4, data32);

		WRITE_VREG(HEVC_MPRED_MV_WR_START_ADDR,
				pbi->s1_mpred_mv_wr_start_addr);
		WRITE_VREG(HEVC_MPRED_MV_WPTR,
			pbi->s1_mpred_mv_wr_start_addr);

		WRITE_VREG(HEVC_MPRED_MV_RD_START_ADDR,
			pbi->s1_mpred_mv_wr_start_addr_pre);
		WRITE_VREG(HEVC_MPRED_MV_RPTR,
			pbi->s1_mpred_mv_wr_start_addr_pre);

		WRITE_VREG(HEVC_MPRED_MV_RD_END_ADDR,
			mpred_mv_rd_end_addr);

	} else
		clear_mpred_hw(pbi);

	if (!params->p.show_existing_frame) {
		pbi->s1_mpred_mv_wr_start_addr_pre =
			pbi->s1_mpred_mv_wr_start_addr;
		pbi->s1_last_show_frame =
			params->p.show_frame;
		if (pbi->s1_mv_buf_index_pre_pre != MV_BUFFER_NUM)
			put_mv_buf(pbi, &pbi->s1_mv_buf_index_pre_pre);
		pbi->s1_mv_buf_index_pre_pre =
			pbi->s1_mv_buf_index_pre;
		pbi->s1_mv_buf_index_pre = pbi->s1_mv_buf_index;
	} else
		put_mv_buf(pbi, &pbi->s1_mv_buf_index);
}

static void vp9_s1_work(struct work_struct *s1_work)
{
	struct VP9Decoder_s *pbi = container_of(s1_work,
		struct VP9Decoder_s, s1_work);
	vp9_print(pbi, PRINT_FLAG_VDEC_DETAIL,
		"%s dec_s1_result %d\n",
		__func__,
		pbi->dec_s1_result);

#ifdef FB_DECODING_TEST_SCHEDULE
	if (pbi->dec_s1_result ==
		DEC_S1_RESULT_TEST_TRIGGER_DONE) {
		pbi->s1_test_cmd = TEST_SET_PIC_DONE;
		WRITE_VREG(pbi->ASSIST_MBOX0_IRQ_REG, 0x1);
	}
#endif
	if (pbi->dec_s1_result == DEC_S1_RESULT_DONE ||
		pbi->dec_s1_result == DEC_S1_RESULT_FORCE_EXIT) {

		vdec_core_finish_run(hw_to_vdec(pbi),
			CORE_MASK_HEVC_FRONT);

		trigger_schedule(pbi);
		/*pbi->dec_s1_result = DEC_S1_RESULT_NONE;*/
	}

}

static void run_back(struct vdec_s *vdec)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	int i;
	run2_count[pbi->index]++;
	if (debug & PRINT_FLAG_VDEC_STATUS) {
		vp9_print(pbi, 0,
			"%s", __func__);
	}
	pbi->run2_busy = 1;
#ifndef FB_DECODING_TEST_SCHEDULE
	fb_reset_core(vdec, HW_MASK_BACK);

	vvp9_prot_init(pbi, HW_MASK_BACK);
#endif
	vp9_recycle_mmu_buf_tail(pbi);

	if (pbi->frame_count > 0)
		vp9_bufmgr_postproc(pbi);

	if (get_s2_buf(pbi) >= 0) {
		for (i = 0; i < (RPM_END - RPM_BEGIN); i += 4) {
			int ii;
			for (ii = 0; ii < 4; ii++)
				pbi->vp9_param.l.data[i + ii] =
					pbi->s2_buf->rpm[i + 3 - ii];
		}
#ifndef FB_DECODING_TEST_SCHEDULE
		WRITE_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR,
			pbi->stage_mmu_map_phy_addr +
			pbi->s2_buf->index * STAGE_MMU_MAP_SIZE);
#endif
		continue_decoding(pbi);
	}
	pbi->run2_busy = 0;
}
#endif

#ifdef NEW_FB_CODE
static void run_back_fb(struct vdec_s *vdec, void (*callback)(struct vdec_s *, void *, int), void *arg)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	int loadr = 0;

	if (vdec->mc_back_loaded) {
		/*firmware have load before,
			and not changes to another.
			ignore reload.
		*/
#if 0
		if (fw_tee_enabled() && hevc->is_swap &&
			get_cpu_major_id() <= AM_MESON_CPU_MAJOR_ID_GXM)
			WRITE_VREG(HEVC_STREAM_SWAP_BUFFER2, hevc->swap_addr);
#endif
	} else {
		if (pbi->front_back_mode == 1) {
			loadr = amhevc_loadmc_ex(vdec, "vp9_back", pbi->fw_back->data);
			if (loadr < 0) {
				amhevc_disable();
				vp9_print(pbi, 0, "vp9: the %s back fw loading failed, err: %x\n",
					fw_tee_enabled() ? "TEE" : "local", loadr);
				pbi->dec_back_result = DEC_BACK_RESULT_FORCE_EXIT;
				vdec_schedule_work(&pbi->work_back);
				return;
			}
#if 0
			if (fw_tee_enabled() && hevc->is_swap &&
				get_cpu_major_id() <= AM_MESON_CPU_MAJOR_ID_GXM)
				hevc->swap_addr = READ_VREG(HEVC_STREAM_SWAP_BUFFER2);
#ifdef DETREFILL_ENABLE
			if (hevc->is_swap &&
				get_cpu_major_id() <= AM_MESON_CPU_MAJOR_ID_GXM)
				init_detrefill_buf(hevc);
#endif
#endif
			//vdec->mc_back_loaded = 1;
			vdec->mc_back_type = VFORMAT_VP9;
		} else if (fb_ucode_debug == 1) {
			loadr = amhevc_loadmc_ex(vdec, "vp9_back", pbi->fw_back->data);
			vp9_print(pbi, 0, "fb_ucode_debug test load\n");
			if (loadr < 0) {
				amhevc_disable();
				vp9_print(pbi, 0, "vp9: the %s back fw loading failed, err: %x\n",
					fw_tee_enabled() ? "TEE" : "local", loadr);
				pbi->dec_back_result = DEC_BACK_RESULT_FORCE_EXIT;
				vdec_schedule_work(&pbi->work_back);
				return;
			}
			//vdec->mc_back_loaded = 1;
			vdec->mc_back_type = VFORMAT_VP9;
		}
	}

	mod_timer(&pbi->timer_back, jiffies);
	pbi->stat |= STAT_TIMER_BACK_ARM;

	run_count_back[pbi->index]++;
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "run_count_back = %d\n", run_count_back[pbi->index]);
	pbi->vdec_back_cb_arg = arg;
	pbi->vdec_back_cb = callback;
	vdec->back_pic_done = false;

	BackEnd_StartDecoding(pbi);
	start_process_time_back(pbi);

	if (fb_ucode_debug == 1) {
		amhevc_start();
	} else {
		/*if (pbi->front_back_mode == 1)
			amhevc_start_b();*/

		if (pbi->front_back_mode == 2 || pbi->front_back_mode == 3) {
			WRITE_VREG(pbi->backend_ASSIST_MBOX0_IRQ_REG, 1);
		}
	}
}
#endif

static void run(struct vdec_s *vdec, unsigned long mask,
	void (*callback)(struct vdec_s *, void *, int), void *arg)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_RUN_START);
	vp9_print(pbi,
		PRINT_FLAG_VDEC_DETAIL, "%s mask %lx\n",
		__func__, mask);

#ifdef NEW_FB_CODE
	/*simulation code: if (dec_status == HEVC_DEC_IDLE)*/
	vp9_print(pbi, VP9_DEBUG_DUAL_CORE, "mask = 0x%lx\n", mask);
	if (test_schedule == 1) {
		mask = CORE_MASK_HEVC;
		pr_err("pyx just run front mask = 0x%lx\n", mask);
	}
	if (pbi->front_back_mode == 0 || (mask & CORE_MASK_HEVC)) {
#endif
	if (vdec->mvfrm)
		vdec->mvfrm->hw_decode_start = local_clock();
	//run_count[pbi->index]++;

	pbi->vdec_cb_arg = arg;
	pbi->vdec_cb = callback;
	vdec->front_pic_done = false;
	pbi->one_package_frame_cnt = 0;
#ifdef SUPPORT_FB_DECODING
	if ((mask & CORE_MASK_HEVC) ||
		(mask & CORE_MASK_HEVC_FRONT))
		run_front(vdec);

	if ((pbi->used_stage_buf_num > 0)
		&& (mask & CORE_MASK_HEVC_BACK))
		run_back(vdec);
#else
	run_front(vdec);
#endif
	ATRACE_COUNTER(pbi->trace.decode_time_name, DECODER_RUN_END);
#ifdef NEW_FB_CODE
	}
	if (pbi->front_back_mode &&
		(mask & CORE_MASK_HEVC_BACK)) {
		run_back_fb(vdec, callback, arg);
	}
#endif

}

static void  vp9_decoder_ctx_reset(struct VP9Decoder_s *pbi)
{
	struct vdec_s *vdec = hw_to_vdec(pbi);
	struct VP9_Common_s *const cm = &pbi->common;
	struct RefCntBuffer_s *const frame_bufs = cm->buffer_pool->frame_bufs;
	struct BufferPool_s *buffer_pool = cm->buffer_pool;
	int i;

	cm->buffer_pool = buffer_pool;

	for (i = 0; i < FRAME_BUFFERS; ++i) {
		frame_bufs[i].buf.index		= i;
		frame_bufs[i].ref_count		= 0;
		frame_bufs[i].buf.vf_ref	= 0;
		frame_bufs[i].buf.decode_idx	= 0;
		frame_bufs[i].buf.cma_alloc_addr = 0;
		frame_bufs[i].buf.BUF_index	= -1;
		frame_bufs[i].buf.slice_type	= 0;
	}

	for (i = 0; i < MV_BUFFER_NUM; ++i) {
		pbi->m_mv_BUF[i].used_flag = 0;
	}

	for (i = 0; i < FRAME_BUFFERS; i++) {
		pbi->buffer_wrap[i] = i;
	}

	if (vdec->parallel_dec == 1) {
		for (i = 0; i < FRAME_BUFFERS; i++) {
			vdec->free_canvas_ex
				(pbi->common.buffer_pool->frame_bufs[i].buf.y_canvas_index,
				vdec->id);
			vdec->free_canvas_ex
				(pbi->common.buffer_pool->frame_bufs[i].buf.uv_canvas_index,
				vdec->id);
		}
	}

	pbi->init_flag		= 0;
	pbi->first_sc_checked	= 0;
	pbi->fatal_error	= 0;
	pbi->show_frame_num	= 0;
	pbi->eos		= 0;
}

static void reset(struct vdec_s *vdec)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;

	cancel_work_sync(&pbi->set_clk_work);
	cancel_work_sync(&pbi->work);
	if (pbi->stat & STAT_VDEC_RUN) {
		amhevc_stop();
		pbi->stat &= ~STAT_VDEC_RUN;
	}

	if (pbi->stat & STAT_TIMER_ARM) {
		del_timer_sync(&pbi->timer);
		pbi->stat &= ~STAT_TIMER_ARM;
	}

	reset_process_time(pbi);

	vp9_local_uninit(pbi);
	if (vvp9_local_init(pbi) < 0)
		vp9_print(pbi, 0, "%s local_init failed \n", __func__);

	vp9_decoder_ctx_reset(pbi);

	vp9_print(pbi, 0, "%s\n", __func__);
}

static irqreturn_t vp9_irq_cb(struct vdec_s *vdec, int irq)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	return vvp9_isr(0, pbi);
}

static irqreturn_t vp9_threaded_irq_cb(struct vdec_s *vdec, int irq)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	return vvp9_isr_thread_fn(0, pbi);
}

static void vp9_dump_state(struct vdec_s *vdec)
{
	struct VP9Decoder_s *pbi =
		(struct VP9Decoder_s *)vdec->private;
	struct VP9_Common_s *const cm = &pbi->common;
	int i;
	vp9_print(pbi, 0, "====== %s\n", __func__);

	vp9_print(pbi, 0,
		"width/height (%d/%d), used_buf_num %d video_signal_type 0x%x\n",
		cm->width,
		cm->height,
		pbi->used_buf_num,
		pbi->video_signal_type
		);

	vp9_print(pbi, 0,
		"is_framebase(%d), eos %d, dec_result 0x%x dec_frm %d disp_frm %d run %d not_run_ready %d input_empty %d low_latency %d no_head %d, fb_rd_pos %d, fb_wr_pos %d, wait_working_buf %d, front_back_mode %d\n",
		input_frame_based(vdec),
		pbi->eos,
		pbi->dec_result,
		decode_frame_count[pbi->index],
		display_frame_count[pbi->index],
		run_count[pbi->index],
		not_run_ready[pbi->index],
		input_empty[pbi->index],
		pbi->low_latency_flag,
#ifdef NEW_FRONT_BACK_CODE
		pbi->no_head,
		pbi->fb_rd_pos,
		pbi->fb_wr_pos,
		pbi->wait_working_buf,
		pbi->front_back_mode
#else
		-1,
		-1,
		-1,
		-1,
		-1
#endif
		);

	if (!pbi->is_used_v4l && vf_get_receiver(vdec->vf_provider_name)) {
		enum receiver_start_e state =
		vf_notify_receiver(vdec->vf_provider_name,
			VFRAME_EVENT_PROVIDER_QUREY_STATE,
			NULL);
		vp9_print(pbi, 0,
			"\nreceiver(%s) state %d\n",
			vdec->vf_provider_name,
			state);
	}

	vp9_print(pbi, 0,
	"%s, newq(%d/%d), dispq(%d/%d), vf prepare/get/put (%d/%d/%d), free_buf_count %d (min %d for run_ready)\n",
	__func__,
	kfifo_len(&pbi->newframe_q),
	VF_POOL_SIZE,
	kfifo_len(&pbi->display_q),
	VF_POOL_SIZE,
	pbi->vf_pre_count,
	pbi->vf_get_count,
	pbi->vf_put_count,
	get_free_buf_count(pbi),
	pbi->run_ready_min_buf_num
	);

	dump_pic_list(pbi);

	for (i = 0; i < MAX_BUF_NUM; i++) {
		vp9_print(pbi, 0,
			"mv_Buf(%d) start_adr 0x%x size 0x%x used %d\n",
			i,
			pbi->m_mv_BUF[i].start_adr,
			pbi->m_mv_BUF[i].size,
			pbi->m_mv_BUF[i].used_flag);
	}

	vp9_print(pbi, 0,
		"HEVC_DEC_STATUS_REG=0x%x\n",
		READ_VREG(HEVC_DEC_STATUS_REG));
	vp9_print(pbi, 0,
		"HEVC_MPC_E=0x%x\n",
		READ_VREG(HEVC_MPC_E));
	vp9_print(pbi, 0,
		"DECODE_MODE=0x%x\n",
		READ_VREG(DECODE_MODE));
	vp9_print(pbi, 0,
		"NAL_SEARCH_CTL=0x%x\n",
		READ_VREG(NAL_SEARCH_CTL));
	vp9_print(pbi, 0,
		"HEVC_PARSER_LCU_START=0x%x\n",
		READ_VREG(HEVC_PARSER_LCU_START));
	vp9_print(pbi, 0,
		"HEVC_DECODE_SIZE=0x%x\n",
		READ_VREG(HEVC_DECODE_SIZE));
	vp9_print(pbi, 0,
		"HEVC_SHIFT_BYTE_COUNT=0x%x\n",
		READ_VREG(HEVC_SHIFT_BYTE_COUNT));
	vp9_print(pbi, 0,
		"HEVC_STREAM_START_ADDR=0x%x\n",
		READ_VREG(HEVC_STREAM_START_ADDR));
	vp9_print(pbi, 0,
		"HEVC_STREAM_END_ADDR=0x%x\n",
		READ_VREG(HEVC_STREAM_END_ADDR));
	vp9_print(pbi, 0,
		"HEVC_STREAM_LEVEL=0x%x\n",
		READ_VREG(HEVC_STREAM_LEVEL));
	vp9_print(pbi, 0,
		"HEVC_STREAM_WR_PTR=0x%x\n",
		READ_VREG(HEVC_STREAM_WR_PTR));
	vp9_print(pbi, 0,
		"HEVC_STREAM_RD_PTR=0x%x\n",
		READ_VREG(HEVC_STREAM_RD_PTR));
	vp9_print(pbi, 0,
		"PARSER_VIDEO_RP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_rp));
	vp9_print(pbi, 0,
		"PARSER_VIDEO_WP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_wp));

	if (input_frame_based(vdec) &&
		(debug & PRINT_FLAG_VDEC_DATA)
		) {
		int jj;
		if (pbi->chunk && pbi->chunk->block &&
			pbi->data_size > 0) {
			u8 *data = NULL;

			if (!pbi->chunk->block->is_mapped)
				data = codec_mm_vmap(
					pbi->chunk->block->start +
					pbi->data_offset,
					pbi->data_size);
			else
				data = ((u8 *)pbi->chunk->block->start_virt)
					+ pbi->data_offset;
			vp9_print(pbi, 0,
				"frame data size 0x%x\n",
				pbi->data_size);
			for (jj = 0; jj < pbi->data_size; jj++) {
				if ((jj & 0xf) == 0)
					vp9_print(pbi, PRINT_FLAG_VDEC_DATA,
						"%06x:", jj);
				vp9_print_cont(pbi, 0,
					"%02x ", data[jj]);
				if (((jj + 1) & 0xf) == 0)
					vp9_print_cont(pbi, 0,
						"\n");
			}
			vp9_print_cont(pbi, 0, "\n");
			if (!pbi->chunk->block->is_mapped)
				codec_mm_unmap_phyaddr(data);
		}
	}

}

static int ammvdec_vp9_probe(struct platform_device *pdev)
{
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	int ret;
	int config_val;
	int transfer_val;
	struct vframe_content_light_level_s content_light_level;
	struct vframe_master_display_colour_s vf_dp;
	struct VP9Decoder_s *pbi = NULL;
	int i;
	static struct vframe_operations_s vf_tmp_ops;

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_GXL ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXL ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5) {
		pr_info("%d: vp9 unsupported on cpu 0x%x\n", pdev->id, get_cpu_major_id());
		return -EINVAL;
	}
	pr_debug("%d: %s_dual\n", pdev->id, __func__);

	if (pdata == NULL) {
		pr_info("%d: [ERR]: ammvdec_vp9 memory resource undefined.\n", pdev->id);
		return -EFAULT;
	}
	/*pbi = (struct VP9Decoder_s *)devm_kzalloc(&pdev->dev,
		sizeof(struct VP9Decoder_s), GFP_KERNEL);*/
	memset(&vf_dp, 0, sizeof(struct vframe_master_display_colour_s));

	pbi = vmalloc(sizeof(struct VP9Decoder_s));
	if (pbi == NULL) {
		pr_info("%d: [ERR]: ammvdec_vp9 device data allocation failed\n", pdev->id);
		return -ENOMEM;
	}
	memset(pbi, 0, sizeof(struct VP9Decoder_s));

	/* the ctx from v4l2 driver. */
	pbi->v4l2_ctx = pdata->private;

	pdata->private = pbi;
	pdata->dec_status = vvp9_dec_status;
	/* pdata->set_trickmode = set_trickmode; */
	pdata->run_ready = run_ready;
	pdata->run = run;
#ifdef NEW_FB_CODE
	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) {
		pbi->front_back_mode = front_back_mode;
	} else {
		pbi->front_back_mode = 0;
	}
	if (pbi->front_back_mode) {
		pbi->fb_ifbuf_num = fb_ifbuf_num;
		if (pbi->fb_ifbuf_num > MAX_FB_IFBUF_NUM)
			pbi->fb_ifbuf_num = MAX_FB_IFBUF_NUM;
		pdata->check_input_data = check_input_data;
		pdata->reset = NULL;
		pdata->back_irq_handler = vp9_back_irq_cb;
		pdata->back_threaded_irq_handler = vp9_back_threaded_irq_cb;
	} else
#endif
	pdata->reset = reset;
	pdata->irq_handler = vp9_irq_cb;
	pdata->threaded_irq_handler = vp9_threaded_irq_cb;
	pdata->dump_state = vp9_dump_state;

	pbi->index = pdev->id;

	if (is_rdma_enable()) {
		pbi->rdma_adr = decoder_dma_alloc_coherent(&pbi->rdma_mem_handle,
			RDMA_SIZE, &pbi->rdma_phy_adr, "VP9_RDMA_BUF");
		for (i = 0; i < SCALELUT_DATA_WRITE_NUM; i++) {
			pbi->rdma_adr[i * 4] = HEVC_IQIT_SCALELUT_WR_ADDR & 0xfff;
			pbi->rdma_adr[i * 4 + 1] = i;
			pbi->rdma_adr[i * 4 + 2] = HEVC_IQIT_SCALELUT_DATA & 0xfff;
			pbi->rdma_adr[i * 4 + 3] = 0;
			if (i == SCALELUT_DATA_WRITE_NUM - 1) {
				pbi->rdma_adr[i * 4 + 2] = (HEVC_IQIT_SCALELUT_DATA & 0xfff) | 0x20000;
			}
		}
	}

	snprintf(pbi->trace.vdec_name, sizeof(pbi->trace.vdec_name),
		"vp9-%d", pbi->index);
	snprintf(pbi->trace.pts_name, sizeof(pbi->trace.pts_name),
		"%s-pts", pbi->trace.vdec_name);
	snprintf(pbi->trace.new_q_name, sizeof(pbi->trace.new_q_name),
		"%s-newframe_q", pbi->trace.vdec_name);
	snprintf(pbi->trace.disp_q_name, sizeof(pbi->trace.disp_q_name),
		"%s-dispframe_q", pbi->trace.vdec_name);
	snprintf(pbi->trace.decode_time_name, sizeof(pbi->trace.decode_time_name),
		"decoder_time%d", pdev->id);
	snprintf(pbi->trace.decode_run_time_name, sizeof(pbi->trace.decode_run_time_name),
		"decoder_run_time%d", pdev->id);
	snprintf(pbi->trace.decode_header_memory_time_name, sizeof(pbi->trace.decode_header_memory_time_name),
			"decoder_header_time%d", pdev->id);

#ifdef NEW_FB_CODE
	config_hevc_irq_num(pbi);
#endif

	if (pdata->use_vfm_path)
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			VFM_DEC_PROVIDER_NAME);
	else
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			MULTI_INSTANCE_PROVIDER_NAME ".%02x", pdev->id & 0xff);

	pbi->provider_name = pdata->vf_provider_name;
	platform_set_drvdata(pdev, pdata);

	pbi->platform_dev = pdev;
	pbi->video_signal_type = 0;
	pbi->m_ins_flag = 1;
	pbi->dynamic_buf_num_margin = dynamic_buf_num_margin;
	if (hevc_is_support_4k()) {
		pbi->max_pic_w = 4096;
		pbi->max_pic_h = 2304;
		if (hevc_is_support_8k()) {
			pbi->max_pic_w = 8192;
			pbi->max_pic_h = 4608;
		}
	} else {
		pbi->max_pic_w = 1920;
		pbi->max_pic_h = 1088;
	}
	init_completion(&pbi->complete);

	if ((debug & IGNORE_PARAM_FROM_CONFIG) == 0 &&
			pdata->config_len) {
#ifdef MULTI_INSTANCE_SUPPORT
		int vp9_buf_width = 0;
		int vp9_buf_height = 0;
		/*use ptr config for double_write_mode, etc*/
		vp9_print(pbi, 0, "pdata->config=%s\n", pdata->config);
		if (get_config_int(pdata->config, "vp9_double_write_mode",
				&config_val) == 0)
			pbi->double_write_mode = config_val;
		else
			pbi->double_write_mode = double_write_mode;
#ifdef OW_TRIPLE_WRITE
		if (get_config_int(pdata->config, "vp9_triple_write_mode",
			&config_val) == 0)
			pbi->triple_write_mode = config_val;
		else
			pbi->triple_write_mode = triple_write_mode;
#endif
		if (get_config_int(pdata->config, "save_buffer_mode",
				&config_val) == 0)
			pbi->save_buffer_mode = config_val;
		else
			pbi->save_buffer_mode = 0;
		if (get_config_int(pdata->config, "vp9_buf_width",
				&config_val) == 0) {
			vp9_buf_width = config_val;
		}
		if (get_config_int(pdata->config, "vp9_buf_height",
				&config_val) == 0) {
			vp9_buf_height = config_val;
		}

		if (get_config_int(pdata->config, "no_head",
				&config_val) == 0)
			pbi->no_head = config_val;
		else
			pbi->no_head = no_head;

		/*use ptr config for max_pic_w, etc*/
		if (get_config_int(pdata->config, "vp9_max_pic_w",
				&config_val) == 0) {
				pbi->max_pic_w = config_val;
		}
		if (get_config_int(pdata->config, "vp9_max_pic_h",
				&config_val) == 0) {
				pbi->max_pic_h = config_val;
		}

		if ((pbi->max_pic_w * pbi->max_pic_h)
			< (vp9_buf_width * vp9_buf_height)) {
			pbi->max_pic_w = vp9_buf_width;
			pbi->max_pic_h = vp9_buf_height;
			vp9_print(pbi, 0, "use buf resolution\n");
		}

		if (get_config_int(pdata->config, "sidebind_type",
				&config_val) == 0)
			pbi->sidebind_type = config_val;

		if (get_config_int(pdata->config, "sidebind_channel_id",
				&config_val) == 0)
			pbi->sidebind_channel_id = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_codec_enable",
			&config_val) == 0)
			pbi->is_used_v4l = config_val;

		if (get_config_int(pdata->config,
			"parm_buffer_margin",
			&config_val) == 0)
			pbi->dynamic_buf_num_margin = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_canvas_mem_mode",
			&config_val) == 0)
			pbi->mem_map_mode = config_val;

		if (get_config_int(pdata->config,
			"parm_enable_fence",
			&config_val) == 0)
			pbi->enable_fence = config_val;

		if (get_config_int(pdata->config,
			"parm_fence_usage",
			&config_val) == 0)
			pbi->fence_usage = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_low_latency_mode",
			&config_val) == 0)
			pbi->low_latency_flag = config_val;

		if (get_config_int(pdata->config,
			"parm_metadata_config_flag",
			&config_val) == 0) {
			pbi->high_bandwidth_flag = config_val & VDEC_CFG_FLAG_HIGH_BANDWIDTH;
			if (pbi->high_bandwidth_flag)
				vp9_print(pbi, 0, "high bandwidth\n");
		}

#endif
		if (get_config_int(pdata->config, "HDRStaticInfo",
				&vf_dp.present_flag) == 0
				&& vf_dp.present_flag == 1) {
			get_config_int(pdata->config, "signal_type",
					&pbi->video_signal_type);
			get_config_int(pdata->config, "mG.x",
					&vf_dp.primaries[0][0]);
			get_config_int(pdata->config, "mG.y",
					&vf_dp.primaries[0][1]);
			get_config_int(pdata->config, "mB.x",
					&vf_dp.primaries[1][0]);
			get_config_int(pdata->config, "mB.y",
					&vf_dp.primaries[1][1]);
			get_config_int(pdata->config, "mR.x",
					&vf_dp.primaries[2][0]);
			get_config_int(pdata->config, "mR.y",
					&vf_dp.primaries[2][1]);
			get_config_int(pdata->config, "mW.x",
					&vf_dp.white_point[0]);
			get_config_int(pdata->config, "mW.y",
					&vf_dp.white_point[1]);
			get_config_int(pdata->config, "mMaxDL",
					&vf_dp.luminance[0]);
			get_config_int(pdata->config, "mMinDL",
					&vf_dp.luminance[1]);
			vf_dp.content_light_level.present_flag = 1;
			get_config_int(pdata->config, "mMaxCLL",
					&content_light_level.max_content);
			get_config_int(pdata->config, "mMaxFALL",
					&content_light_level.max_pic_average);

			get_config_int(pdata->config, "mTransfer",
					&transfer_val);

			if (transfer_val == 0)
				transfer_val = 16;

			vp9_print(pbi, 0, "transfer_val=%d\n",transfer_val);

			vf_dp.content_light_level = content_light_level;
			if (!pbi->video_signal_type) {
				pbi->video_signal_type = (1 << 29)
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/* color available */
					| (9 << 16)	/* 2020 */
					| (transfer_val << 8)	/* 2084 */
					| (9 << 0);	/* 2020 */
			}
		}
		pbi->vf_dp = vf_dp;
	} else {
		if (pdata->sys_info) {
			pbi->vvp9_amstream_dec_info = *pdata->sys_info;
			if ((pbi->vvp9_amstream_dec_info.width != 0) &&
				(pbi->vvp9_amstream_dec_info.height != 0)) {
				pbi->max_pic_w = pbi->vvp9_amstream_dec_info.width;
				pbi->max_pic_h = pbi->vvp9_amstream_dec_info.height;
			}
		}
		/*pbi->vvp9_amstream_dec_info.width = 0;
		pbi->vvp9_amstream_dec_info.height = 0;
		pbi->vvp9_amstream_dec_info.rate = 30;*/
		pbi->double_write_mode = double_write_mode;
	}
#ifdef OW_TRIPLE_WRITE
	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T3X) {
		if ((pbi->triple_write_mode) || (triple_write_mode) ||
			(pbi->double_write_mode & 0x10000) || (double_write_mode & 0x10000)) {
			double_write_mode &= ~(1 <<16);
			pbi->double_write_mode &= ~(1 <<16);
			triple_write_mode = 0;
			pbi->triple_write_mode = 0;
			vp9_err(pbi, 0, "%s warn: unsupport triple write or p010 mode, force disabled\n", __func__);
		}
	}
#endif
	if (!pbi->is_used_v4l) {
		memcpy(&vf_tmp_ops, &vvp9_vf_provider, sizeof(struct vframe_operations_s));

		if (without_display_mode == 1) {
			vf_tmp_ops.get = NULL;
		}

		vf_provider_init(&pdata->vframe_provider, pdata->vf_provider_name,
			&vf_tmp_ops, pbi);
	}

	pbi->dynamic_buf_num_margin = get_dynamic_buf_num_margin(pbi);

	if (no_head & 0x10) {
		pbi->no_head = (no_head & 0xf);
	}

	pbi->endian = HEVC_CONFIG_LITTLE_ENDIAN;
	if (!pbi->is_used_v4l) {
		pbi->mem_map_mode = mem_map_mode;
		if (is_support_vdec_canvas())
			pbi->endian = HEVC_CONFIG_BIG_ENDIAN;
	}
	if (is_dw_p010(pbi) || is_tw_p010(pbi))
		pbi->endian = HEVC_CONFIG_P010_LE;
	if (endian)
		pbi->endian = endian;

	if (pbi->is_used_v4l)
		pbi->run_ready_min_buf_num = run_ready_min_buf_num - 1 ;
	else
		pbi->run_ready_min_buf_num = run_ready_min_buf_num;

	if (is_oversize(pbi->max_pic_w, pbi->max_pic_h)) {
		vp9_err(pbi, 0, "over size: %dx%d, probe failed\n",
			pbi->max_pic_w, pbi->max_pic_h);
		return -1;
	}

	if (force_config_fence) {
		pbi->enable_fence = true;
		pbi->fence_usage =
			(force_config_fence >> 4) & 0xf;
		if (force_config_fence & 0x2)
			pbi->enable_fence = false;
		vp9_print(pbi, 0, "enable fence: %d, fence usage: %d\n",
			pbi->enable_fence, pbi->fence_usage);
	}

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_GXL ||
		pbi->double_write_mode == 0x10)
		pbi->mmu_enable = 0;
	else
		pbi->mmu_enable = 1;

#ifdef VP9_10B_MMU_DW
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T5D) {
		pbi->dw_mmu_enable =
			(get_double_write_mode(pbi) & 0x20) ? 1 : 0;
	} else {
		pbi->dw_mmu_enable = 0;
	}
#endif
	video_signal_type = pbi->video_signal_type;

	if (pdata->sys_info) {
		pbi->vvp9_amstream_dec_info = *pdata->sys_info;
	} else {
		pbi->vvp9_amstream_dec_info.width = 0;
		pbi->vvp9_amstream_dec_info.height = 0;
		pbi->vvp9_amstream_dec_info.rate = 30;
	}

	pbi->low_latency_flag = 1;
	vp9_print(pbi, 0,
			"no_head %d  low_latency %d, signal_type 0x%x\n",
			pbi->no_head, pbi->low_latency_flag, pbi->video_signal_type);
#if 0
	pbi->buf_start = pdata->mem_start;
	pbi->buf_size = pdata->mem_end - pdata->mem_start + 1;
#else
	if (amvdec_vp9_mmu_init(pbi) < 0) {
		vp9_err(pbi, 0, "vp9 alloc bmmu box failed!!\n");
		/* devm_kfree(&pdev->dev, (void *)pbi); */
		vfree((void *)pbi);
		pdata->dec_status = NULL;
		return -1;
	}

#ifdef NEW_FRONT_BACK_CODE
		// pyx need add chip choice
		if (pbi->front_back_mode == 1 || pbi->front_back_mode == 3) {
			struct BuffInfo_s *cur_buf_info = NULL;
			cur_buf_info = &pbi->work_space_buf_store;
			memcpy(cur_buf_info, &amvvp9_workbuff_spec[6],
					sizeof(struct BuffInfo_s));
			init_buff_spec_fb(NULL, cur_buf_info);
			work_buf_size =
				(cur_buf_info->end_adr - cur_buf_info->start_adr
				 + 0xffff) & (~0xffff);
		}
#endif

	pbi->cma_alloc_count = PAGE_ALIGN(work_buf_size) / PAGE_SIZE;
	ret = decoder_bmmu_box_alloc_buf_phy(pbi->bmmu_box, WORK_SPACE_BUF_ID,
			pbi->cma_alloc_count * PAGE_SIZE, DRIVER_NAME,
			&pbi->cma_alloc_addr);
	if (ret < 0) {
		uninit_mmu_buffers(pbi);
		/* devm_kfree(&pdev->dev, (void *)pbi); */
		vfree((void *)pbi);
		pdata->dec_status = NULL;
		return ret;
	}
	pbi->buf_start = pbi->cma_alloc_addr;
	pbi->buf_size = work_buf_size;
#endif

	pbi->init_flag = 0;
	pbi->first_sc_checked = 0;
	pbi->fatal_error = 0;
	pbi->show_frame_num = 0;

	vp9_print(pbi, VP9_DEBUG_BUFMGR, "===VP9 decoder mem resource 0x%lx size 0x%x\n",
		pbi->buf_start,
		pbi->buf_size);

	pbi->cma_dev = pdata->cma_dev;

	mutex_init(&pbi->fence_mutex);

	if (pbi->enable_fence) {
		pdata->sync = vdec_sync_get();
		if (!pdata->sync) {
			vp9_print(pbi, 0, "alloc fence timeline error\n");
			vp9_local_uninit(pbi);
			uninit_mmu_buffers(pbi);
			/* devm_kfree(&pdev->dev, (void *)pbi); */
			vfree((void *)pbi);
			pdata->dec_status = NULL;
			return -1;
		}
		pdata->sync->usage = pbi->fence_usage;
		vdec_timeline_create(pdata->sync, DRIVER_NAME);
	}

	if (vvp9_init(pdata) < 0) {
		vp9_err(pbi, 0, "\namvdec_vp9 init failed.\n");
		if (pbi->enable_fence)
			vdec_timeline_put(pdata->sync);
		vp9_local_uninit(pbi);
		uninit_mmu_buffers(pbi);
		/* devm_kfree(&pdev->dev, (void *)pbi); */
		vfree((void *)pbi);
		pdata->dec_status = NULL;
		return -ENODEV;
	}
	vdec_set_prepare_level(pdata, start_decode_buf_level);
	hevc_source_changed(VFORMAT_VP9,
			4096, 2048, 60);
#ifdef SUPPORT_FB_DECODING
	if (pbi->used_stage_buf_num > 0)
		vdec_core_request(pdata,
			CORE_MASK_HEVC_FRONT | CORE_MASK_HEVC_BACK);
	else
		vdec_core_request(pdata, CORE_MASK_VDEC_1 | CORE_MASK_HEVC
			| CORE_MASK_HEVC_FRONT | CORE_MASK_HEVC_BACK
					| CORE_MASK_COMBINE);
#else
	if (pdata->parallel_dec == 1) {
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode)
			vdec_core_request(pdata, CORE_MASK_HEVC | CORE_MASK_HEVC_BACK);
		else
#endif
		vdec_core_request(pdata, CORE_MASK_HEVC);
	}
	else
		vdec_core_request(pdata, CORE_MASK_VDEC_1 | CORE_MASK_HEVC
					| CORE_MASK_COMBINE);
#endif
	pbi->pic_list_init_done2 = true;

	return 0;
}

static KV_INT_TO_VOID ammvdec_vp9_remove(struct platform_device *pdev)
{
	struct VP9Decoder_s *pbi = (struct VP9Decoder_s *)
		(((struct vdec_s *)(platform_get_drvdata(pdev)))->private);
	struct vdec_s *vdec = hw_to_vdec(pbi);
	int i;
	vp9_print(pbi, VP9_DEBUG_BUFMGR, "amvdec_vp9_remove\n");

	vmvp9_stop(pbi);

#ifdef SUPPORT_FB_DECODING
	vdec_core_release(hw_to_vdec(pbi), CORE_MASK_VDEC_1 | CORE_MASK_HEVC
		| CORE_MASK_HEVC_FRONT | CORE_MASK_HEVC_BACK
		);
#else
	if (vdec->parallel_dec == 1) {
#ifdef NEW_FB_CODE
		if (pbi->front_back_mode)
			vdec_core_release(hw_to_vdec(pbi), CORE_MASK_HEVC | CORE_MASK_HEVC_BACK);
		else
#endif
		vdec_core_release(hw_to_vdec(pbi), CORE_MASK_HEVC);
	}
	else
		vdec_core_release(hw_to_vdec(pbi), CORE_MASK_VDEC_1 | CORE_MASK_HEVC);
#endif
	vdec_set_status(hw_to_vdec(pbi), VDEC_STATUS_DISCONNECTED);

	if (vdec->parallel_dec == 1) {
		for (i = 0; i < FRAME_BUFFERS; i++) {
			vdec->free_canvas_ex
				(pbi->common.buffer_pool->frame_bufs[i].buf.y_canvas_index,
				vdec->id);
			vdec->free_canvas_ex
				(pbi->common.buffer_pool->frame_bufs[i].buf.uv_canvas_index,
				vdec->id);
		}
	}

	if (pbi->enable_fence)
		vdec_fence_release(pbi, vdec->sync);

#ifdef DEBUG_PTS
	vp9_print(pbi, 0, "pts missed %ld, pts hit %ld, duration %d\n",
			pbi->pts_missed, pbi->pts_hit, pbi->frame_dur);
#endif
	mem_map_mode = 0;

	/* devm_kfree(&pdev->dev, (void *)pbi); */
	if (is_rdma_enable())
		decoder_dma_free_coherent(pbi->rdma_mem_handle,
			RDMA_SIZE, pbi->rdma_adr, pbi->rdma_phy_adr);
	vfree((void *)pbi);
	return KV_RET_x_TO_VOID(0);
}

static struct platform_driver ammvdec_vp9_driver = {
	.probe = ammvdec_vp9_probe,
	.remove = ammvdec_vp9_remove,
#ifdef CONFIG_PM
	.suspend = amhevc_suspend,
	.resume = amhevc_resume,
#endif
	.driver = {
		.name = MULTI_DRIVER_NAME,
	}
};
#endif

#if 1
static struct mconfig vp9_configs[] = {
	MC_PU32("bit_depth_luma", &bit_depth_luma),
	MC_PU32("bit_depth_chroma", &bit_depth_chroma),
	MC_PU32("frame_width", &frame_width),
	MC_PU32("frame_height", &frame_height),
	MC_PU32("debug", &debug),
	MC_PU32("radr", &radr),
	MC_PU32("rval", &rval),
	MC_PU32("pop_shorts", &pop_shorts),
	MC_PU32("dbg_cmd", &dbg_cmd),
	MC_PU32("endian", &endian),
	MC_PU32("step", &step),
	MC_PU32("udebug_flag", &udebug_flag),
	MC_PU32("i_only_flag", &i_only_flag),
	MC_PU32("error_handle_policy", &error_handle_policy),
	MC_PU32("buf_alloc_depth", &buf_alloc_depth),
	MC_PU32("buf_alloc_size", &buf_alloc_size),
	MC_PU32("max_buf_num", &max_buf_num),
	MC_PU32("dynamic_buf_num_margin", &dynamic_buf_num_margin),
	MC_PU32("mem_map_mode", &mem_map_mode),
	MC_PU32("double_write_mode", &double_write_mode),
	MC_PU32("force_w_h", &force_w_h),
	MC_PU32("force_fps", &force_fps),
	MC_PU32("max_decoding_time", &max_decoding_time),
	MC_PU32("on_no_keyframe_skiped", &on_no_keyframe_skiped),
	MC_PU32("start_decode_buf_level", &start_decode_buf_level),
	MC_PU32("decode_timeout_val", &decode_timeout_val),
	MC_PU32("vp9_max_pic_w", &vp9_max_pic_w),
	MC_PU32("vp9_max_pic_h", &vp9_max_pic_h),
};
static struct mconfig_node vp9_node;
#endif

static void set_debug_flag(const char *module, int debug_flags)
{
	debug = debug_flags;
}

static int __init amvdec_vp9_driver_init_module(void)
{

	struct BuffInfo_s *p_buf_info;

	if (get_cpu_major_id() <= AM_MESON_CPU_MAJOR_ID_TM2 && !is_cpu_tm2_revb()) {
		if (hevc_is_support_4k()) {
			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1)
				p_buf_info = &amvvp9_workbuff_spec[2];
			else
				p_buf_info = &amvvp9_workbuff_spec[1];
		} else
			p_buf_info = &amvvp9_workbuff_spec[0];
	} else { //get_cpu_major_id() > AM_MESON_CPU_MAJOR_ID_TM2 || is_cpu_tm2_revb()
		if (hevc_is_support_4k())
			p_buf_info = &amvvp9_workbuff_spec[5];
		else
			p_buf_info = &amvvp9_workbuff_spec[4];
	}

	register_set_debug_flag_func(DEBUG_AMVDEC_VP9_FB, set_debug_flag);
	init_buff_spec(NULL, p_buf_info);
	work_buf_size =
		(p_buf_info->end_adr - p_buf_info->start_adr
			+ 0xffff) & (~0xffff);

	pr_debug("amvdec_vp9 module init\n");

	error_handle_policy = 0;

#ifdef ERROR_HANDLE_DEBUG
	dbg_nal_skip_flag = 0;
	dbg_nal_skip_count = 0;
#endif
	udebug_flag = 0;
	step = 0;
	buf_alloc_size = 0;
#ifdef MULTI_INSTANCE_SUPPORT
	if (platform_driver_register(&ammvdec_vp9_driver))
		pr_err("failed to register ammvdec_vp9 driver\n");

#endif
	if (platform_driver_register(&amvdec_vp9_driver)) {
		pr_err("failed to register amvdec_vp9 driver\n");
		return -ENODEV;
	}

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A)
		max_buf_num = MAX_BUF_NUM_LESS;

	vcodec_profile_register_v2("vp9_fb", VFORMAT_VP9, 0);
	INIT_REG_NODE_CONFIGS("media.decoder", &vp9_node,
		"vp9_fb", vp9_configs, CONFIG_FOR_RW);
	vcodec_feature_register(VFORMAT_VP9, 0);

	return 0;
}

static void __exit amvdec_vp9_driver_remove_module(void)
{
	pr_debug("amvdec_vp9 module remove.\n");
#ifdef MULTI_INSTANCE_SUPPORT
	platform_driver_unregister(&ammvdec_vp9_driver);
#endif
	platform_driver_unregister(&amvdec_vp9_driver);
}

/****************************************/
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
static struct param_entry amvdec_vp9_fb_params[] = {
	PARAM_UINT(bit_depth_luma),
	PARAM_UINT(bit_depth_chroma),
	PARAM_UINT(frame_width),
	PARAM_UINT(frame_height),
	PARAM_UINT(debug),
	PARAM_UINT(radr),
	PARAM_UINT(rval),
	PARAM_UINT(pop_shorts),
	PARAM_UINT(dbg_cmd),
	PARAM_UINT(endian),
	PARAM_UINT(step),
	PARAM_UINT(i_only_flag),
	PARAM_UINT(no_head),
	PARAM_UINT(error_handle_policy),
	PARAM_UINT(buf_alloc_depth),
	PARAM_UINT(max_buf_num),
	PARAM_UINT(dynamic_buf_num_margin),
	PARAM_UINT(mv_buf_dynamic_alloc),
	PARAM_UINT(run_ready_min_buf_num),
	PARAM_UINT(mem_map_mode),
#ifdef SUPPORT_10BIT
	PARAM_UINT(double_write_mode),
#ifdef OW_TRIPLE_WRITE
	PARAM_UINT(triple_write_mode),
#endif
	PARAM_UINT(force_w_h),
#endif
	PARAM_UINT(force_fps),
	PARAM_UINT(max_decoding_time),
	PARAM_UINT(on_no_keyframe_skiped),
	PARAM_UINT(mcrcc_cache_alg_flag),
#ifdef MULTI_INSTANCE_SUPPORT
	PARAM_INT(start_decode_buf_level),
	PARAM_UINT(decode_timeout_val),
	PARAM_UINT(vp9_max_pic_w),
	PARAM_UINT(vp9_max_pic_h),
	PARAM_UINT_ARRAY(decode_frame_count),
	PARAM_UINT_ARRAY(display_frame_count),
	PARAM_UINT_ARRAY(max_process_time),
	PARAM_UINT_ARRAY(run_count),
	PARAM_UINT_ARRAY(input_empty),
	PARAM_UINT_ARRAY(not_run_ready),
#endif
#ifdef SUPPORT_FB_DECODING
	PARAM_UINT_ARRAY(not_run2_ready),
	PARAM_UINT_ARRAY(run2_count),
	PARAM_UINT(stage_buf_num),
#endif
	PARAM_UINT(force_bufspec),
	PARAM_UINT(udebug_flag),
	PARAM_UINT(udebug_pause_pos),
	PARAM_UINT(udebug_pause_val),
	PARAM_UINT(udebug_pause_decode_idx),
	PARAM_UINT(without_display_mode),
	PARAM_UINT(force_config_fence),
	PARAM_UINT(force_pts_unstable),
	PARAM_UINT(v4l_bitstream_id_enable),
#ifdef NEW_FB_CODE
	PARAM_UINT(front_back_mode),
	PARAM_UINT(fb_ucode_debug ),
	PARAM_UINT_ARRAY(run_count_back),
	PARAM_UINT(test_debug),
	PARAM_UINT(test_dbg),
	PARAM_UINT(test_schedule),
	PARAM_UINT(efficiency_mode),
	PARAM_UINT(save_buffer),
#endif
	{ /* sentinel */ }
};
module_param_cb(params, &key_value_param_ops, &amvdec_vp9_fb_params, 0644);
#endif

MEDIA_PARAM(bit_depth_luma, uint, 0664);
MODULE_PARM_DESC(bit_depth_luma, "\n amvdec_vp9 bit_depth_luma\n");

MEDIA_PARAM(bit_depth_chroma, uint, 0664);
MODULE_PARM_DESC(bit_depth_chroma, "\n amvdec_vp9 bit_depth_chroma\n");

MEDIA_PARAM(frame_width, uint, 0664);
MODULE_PARM_DESC(frame_width, "\n amvdec_vp9 frame_width\n");

MEDIA_PARAM(frame_height, uint, 0664);
MODULE_PARM_DESC(frame_height, "\n amvdec_vp9 frame_height\n");

MEDIA_PARAM(debug, uint, 0664);
MODULE_PARM_DESC(debug, "\n amvdec_vp9 debug\n");

MEDIA_PARAM(radr, uint, 0664);
MODULE_PARM_DESC(radr, "\n radr\n");

MEDIA_PARAM(rval, uint, 0664);
MODULE_PARM_DESC(rval, "\n rval\n");

MEDIA_PARAM(pop_shorts, uint, 0664);
MODULE_PARM_DESC(pop_shorts, "\n rval\n");

MEDIA_PARAM(dbg_cmd, uint, 0664);
MODULE_PARM_DESC(dbg_cmd, "\n dbg_cmd\n");

MEDIA_PARAM(endian, uint, 0664);
MODULE_PARM_DESC(endian, "\n rval\n");

MEDIA_PARAM(step, uint, 0664);
MODULE_PARM_DESC(step, "\n amvdec_vp9 step\n");

MEDIA_PARAM(i_only_flag, uint, 0664);
MODULE_PARM_DESC(i_only_flag, "\n amvdec_vp9 i_only_flag\n");

MEDIA_PARAM(no_head, uint, 0664);
MODULE_PARM_DESC(no_head, "\n amvdec_vp9 no_head\n");

MEDIA_PARAM(error_handle_policy, uint, 0664);
MODULE_PARM_DESC(error_handle_policy, "\n amvdec_vp9 error_handle_policy\n");

MEDIA_PARAM(buf_alloc_depth, uint, 0664);
MODULE_PARM_DESC(buf_alloc_depth, "\n buf_alloc_depth\n");

MEDIA_PARAM(buf_alloc_size, uint, 0664);
MODULE_PARM_DESC(buf_alloc_size, "\n buf_alloc_size\n");

/*USE_BUF_BLOCK*/
MEDIA_PARAM(max_buf_num, uint, 0664);
MODULE_PARM_DESC(max_buf_num, "\n max_buf_num\n");

MEDIA_PARAM(dynamic_buf_num_margin, uint, 0664);
MODULE_PARM_DESC(dynamic_buf_num_margin, "\n dynamic_buf_num_margin\n");

MEDIA_PARAM(mv_buf_dynamic_alloc, uint, 0664);
MODULE_PARM_DESC(mv_buf_dynamic_alloc, "\n mv_buf_dynamic_alloc\n");

MEDIA_PARAM(run_ready_min_buf_num, uint, 0664);
MODULE_PARM_DESC(run_ready_min_buf_num, "\n run_ready_min_buf_num\n");

/**/

MEDIA_PARAM(mem_map_mode, uint, 0664);
MODULE_PARM_DESC(mem_map_mode, "\n mem_map_mode\n");

#ifdef SUPPORT_10BIT
MEDIA_PARAM(double_write_mode, uint, 0664);
MODULE_PARM_DESC(double_write_mode, "\n double_write_mode\n");

#ifdef OW_TRIPLE_WRITE
MEDIA_PARAM(triple_write_mode, uint, 0664);
MODULE_PARM_DESC(triple_write_mode, "\n triple_write_mode\n");
#endif

MEDIA_PARAM(force_w_h, uint, 0664);
MODULE_PARM_DESC(force_w_h, "\n force_w_h\n");
#endif

MEDIA_PARAM(force_fps, uint, 0664);
MODULE_PARM_DESC(force_fps, "\n force_fps\n");

MEDIA_PARAM(max_decoding_time, uint, 0664);
MODULE_PARM_DESC(max_decoding_time, "\n max_decoding_time\n");

MEDIA_PARAM(on_no_keyframe_skiped, uint, 0664);
MODULE_PARM_DESC(on_no_keyframe_skiped, "\n on_no_keyframe_skiped\n");

MEDIA_PARAM(mcrcc_cache_alg_flag, uint, 0664);
MODULE_PARM_DESC(mcrcc_cache_alg_flag, "\n mcrcc_cache_alg_flag\n");

#ifdef MULTI_INSTANCE_SUPPORT
MEDIA_PARAM(start_decode_buf_level, int, 0664);
MODULE_PARM_DESC(start_decode_buf_level,
		"\n vp9 start_decode_buf_level\n");

MEDIA_PARAM(decode_timeout_val, uint, 0664);
MODULE_PARM_DESC(decode_timeout_val,
	"\n vp9 decode_timeout_val\n");

MEDIA_PARAM(vp9_max_pic_w, uint, 0664);
MODULE_PARM_DESC(vp9_max_pic_w, "\n vp9_max_pic_w\n");

MEDIA_PARAM(vp9_max_pic_h, uint, 0664);
MODULE_PARM_DESC(vp9_max_pic_h, "\n vp9_max_pic_h\n");

MEDIA_PARAM_ARRAY(decode_frame_count, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(display_frame_count, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(max_process_time, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(run_count, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(input_empty, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(not_run_ready, uint,
	&max_decode_instance_num, 0664);
#endif

#ifdef SUPPORT_FB_DECODING
MEDIA_PARAM_ARRAY(not_run2_ready, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(run2_count, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM(stage_buf_num, uint, 0664);
MODULE_PARM_DESC(stage_buf_num, "\n amvdec_vp9 stage_buf_num\n");
#endif
MEDIA_PARAM(force_bufspec, uint, 0664);
MODULE_PARM_DESC(force_bufspec, "\n amvdec_vp9 force_bufspec\n");

MEDIA_PARAM(udebug_flag, uint, 0664);
MODULE_PARM_DESC(udebug_flag, "\n amvdec_vp9 udebug_flag\n");

MEDIA_PARAM(udebug_pause_pos, uint, 0664);
MODULE_PARM_DESC(udebug_pause_pos, "\n udebug_pause_pos\n");

MEDIA_PARAM(udebug_pause_val, uint, 0664);
MODULE_PARM_DESC(udebug_pause_val, "\n udebug_pause_val\n");

MEDIA_PARAM(udebug_pause_decode_idx, uint, 0664);
MODULE_PARM_DESC(udebug_pause_decode_idx, "\n udebug_pause_decode_idx\n");

MEDIA_PARAM(without_display_mode, uint, 0664);
MODULE_PARM_DESC(without_display_mode, "\n without_display_mode\n");

MEDIA_PARAM(force_config_fence, uint, 0664);
MODULE_PARM_DESC(force_config_fence, "\n force enable fence\n");

MEDIA_PARAM(save_buffer, uint, 0664);
MODULE_PARM_DESC(save_buffer, "\n save_buffer\n");

MEDIA_PARAM(force_pts_unstable, uint, 0664);
MODULE_PARM_DESC(force_pts_unstable, "\n force_pts_unstable\n");

MEDIA_PARAM(v4l_bitstream_id_enable, uint, 0664);
MODULE_PARM_DESC(v4l_bitstream_id_enable, "\n v4l_bitstream_id_enable\n");

#ifdef NEW_FB_CODE
MEDIA_PARAM(front_back_mode, uint, 0664);
MODULE_PARM_DESC(front_back_mode, "\n amvdec_vp9 front_back_mode\n");

MEDIA_PARAM(fb_ucode_debug, uint, 0664);
MODULE_PARM_DESC(fb_ucode_debug, "\n fb_ucode_debug\n");

MEDIA_PARAM_ARRAY(run_count_back, uint,
		&max_decode_instance_num, 0664);

MEDIA_PARAM(test_debug, uint, 0664);
MODULE_PARM_DESC(test_debug, "\n fb_ucode_debug\n");

MEDIA_PARAM(test_dbg, uint, 0664);
MODULE_PARM_DESC(test_dbg, "\n fb_ucode_debug\n");

MEDIA_PARAM(test_schedule, uint, 0664);
MODULE_PARM_DESC(test_schedule, "\n test_schedule\n");

MEDIA_PARAM(efficiency_mode, uint, 0664);
MODULE_PARM_DESC(efficiency_mode, "\n  efficiency_mode\n");
#endif

module_init(amvdec_vp9_driver_init_module);
module_exit(amvdec_vp9_driver_remove_module);

MODULE_DESCRIPTION("AMLOGIC vp9 Video Decoder Driver");
MODULE_LICENSE("GPL");

