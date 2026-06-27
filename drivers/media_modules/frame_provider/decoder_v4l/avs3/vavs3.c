 /*
 * drivers/amlogic/amports/avs3.c
 *
 * Copyright (C) 2015 Amlogic, Inc. All rights reserved.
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

#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
#include <linux/dma-map-ops.h>
#else
#include <linux/dma-contiguous.h>
#endif
#include <linux/platform_device.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/utils/amstream.h>
#include <linux/amlogic/media/utils/vformat.h>
#include <linux/amlogic/media/frame_sync/ptsserv.h>
#include <linux/amlogic/media/frame_sync/tsync.h>
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/video_sink/video.h>
#include <linux/amlogic/media/codec_mm/configs.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <linux/sched/clock.h>
#include <uapi/linux/tee.h>
#include <media/v4l2-mem2mem.h>

#include "vavs3.h"
#include "avs3_global.h"
#include "../../decoder/utils/decoder_mmu_box.h"
#include "../../decoder/utils/decoder_bmmu_box.h"
#include "../../decoder/utils/vdec.h"
#include "../../decoder/utils/amvdec.h"
#include "../../decoder/utils/config_parser.h"
#include "../../decoder/utils/firmware.h"
#include "../../decoder/utils/vdec_feature.h"
#include "../../decoder/utils/vdec_v4l2_buffer_ops.h"
#include "../../decoder/utils/aml_buf_helper.h"
#include "../../../include/regs/dos_registers.h"
#include "../../../stream_input/amports/amports_priv.h"
#include "../../../amvdec_ports/vdec_drv_base.h"
#include "../../../common/chips/decoder_cpu_ver_info.h"
#include "../../decoder/utils/decoder_dma_alloc.h"
#include "../../../common/media_utils/media_utils.h"
#include "../../decoder/utils/aml_buf_helper.h"
#include "../../decoder/utils/vdec_profile.h"
#include "../../decoder/utils/scatter_input.h"
//#define TMP_DEBUG

//#define USE_FRONT_ISR_HANDLE_FOR_BACK

#define FOR_S5
#define PXP_DEBUG
#define USE_SIM_BUFSPEC

//#define DEBUG_CMD

#define MEM_NAME "codec_avs3"

#define DYN_CACHE
#define I_ONLY_SUPPORT
#define MIX_STREAM_SUPPORT
//#define CONSTRAIN_MAX_BUF_NUM

#define CO_MV_COMPRESS

/*
* AVS3_DEC_STATUS define
*/
/*internal*/
#define AVS3_DEC_IDLE                           0
#define AVS3_SEQUENCE                           1
#define AVS3_I_PICTURE                          2
#define AVS3_PB_PICTURE                         3
#define AVS3_DISCARD_STARTCODE                  4
#define AVS3_DISCARD_NAL                        4

#define AVS3_SLICE_DECODING                     6

#define SWAP_IN_CMD                          0x10
#define SWAP_OUT_CMD                         0x11
#define SWAP_OUTIN_CMD                       0x12
#define SWAP_DONE                            0x13
#define SWAP_POST_INIT                       0x14

/*head*/
#define AVS3_HEAD_SEQ_READY                  0x21
#define AVS3_HEAD_PIC_I_READY                0x22
#define AVS3_HEAD_PIC_PB_READY               0x23
#define AVS3_HEAD_SEQ_END_READY              0x24
#define AVS3_STARTCODE_SEARCH_DONE           0x25

/*pic done*/
#define HEVC_DECPIC_DATA_DONE       0x30
#define HEVC_DECPIC_DATA_ERROR      0x31
#define HEVC_NAL_DECODE_DONE        0x32
#define AVS3_DECODE_BUFEMPTY        0x33
#define AVS3_DECODE_TIMEOUT         0x34
#define AVS3_DECODE_OVER_SIZE       0x35
#define AVS3_EOS                    0x36

/*cmd*/
#define AVS3_10B_DISCARD_NAL                 0xf0
#define AVS3_SEARCH_NEW_PIC                  0xf1
#define AVS3_ACTION_ERROR                    0xfe
#define HEVC_ACTION_ERROR                    0xfe
#define AVS3_ACTION_DONE                     0xff
/*AVS3_DEC_STATUS end*/

#define VF_POOL_SIZE        32

//#undef pr_info
//#define pr_info printk

#define DECODE_MODE_SINGLE				(0 | (0x80 << 24))
#define DECODE_MODE_MULTI_STREAMBASE	(1 | (0x80 << 24))
#define DECODE_MODE_MULTI_FRAMEBASE		(2 | (0x80 << 24))

#define  VP9_TRIGGER_FRAME_DONE		0x100
#define  VP9_TRIGGER_FRAME_ENABLE	0x200

/*#define MV_MEM_UNIT 0x240*/
#define MV_MEM_UNIT 0x200
/*---------------------------------------------------
 Include "parser_cmd.h"
---------------------------------------------------*/
#define PARSER_CMD_SKIP_CFG_0 0x0000090b

#define PARSER_CMD_SKIP_CFG_1 0x1b14140f

#define PARSER_CMD_SKIP_CFG_2 0x001b1910

#define PARSER_CMD_NUMBER 37

#define AVS3_MINI_SIZE                    8    // according to spec
#define AVS3_LEVEL_ID_2_0_15			  0x10
#define AVS3_LEVEL_ID_2_0_30			  0x12
#define AVS3_LEVEL_ID_2_0_60			  0x14
#define AVS3_LEVEL_ID_4_0_30			  0x20
#define AVS3_LEVEL_ID_4_0_60			  0x22
#define AVS3_LEVEL_ID_6_0_30			  0x40
#define AVS3_LEVEL_ID_6_2_30			  0x42
#define AVS3_LEVEL_ID_6_0_60			  0x44
#define AVS3_LEVEL_ID_6_2_60			  0x46
#define AVS3_LEVEL_ID_6_0_120			  0x48
#define AVS3_LEVEL_ID_6_2_120			  0x4a
#define AVS3_LEVEL_ID_8_0_30			  0x50
#define AVS3_LEVEL_ID_8_2_30			  0x52
#define AVS3_LEVEL_ID_8_0_60			  0x54
#define AVS3_LEVEL_ID_8_2_60			  0x56
#define AVS3_LEVEL_ID_8_0_120			  0x58
#define AVS3_LEVEL_ID_8_2_120			  0x5a
#define AVS3_LEVEL_ID_10_0_30			  0x60
#define AVS3_LEVEL_ID_10_2_30			  0x62
#define AVS3_LEVEL_ID_10_0_60			  0x64
#define AVS3_LEVEL_ID_10_2_60			  0x66
#define AVS3_LEVEL_ID_10_0_120			  0x68
#define AVS3_LEVEL_ID_10_2_120			  0x6a

static unsigned short parser_cmd[PARSER_CMD_NUMBER] = {
0x0401,
0x8401,
0x0800,
0x0402,
0x9002,
0x1423,
0x8CC3,
0x1423,
0x8804,
0x9825,
0x0800,
0x04FE,
0x8406,
0x8411,
0x1800,
0x8408,
0x8409,
0x8C2A,
0x9C2B,
0x1C00,
0x840F,
0x8407,
0x8000,
0x8408,
0x2000,
0xA800,
0x8410,
0x04DE,
0x840C,
0x840D,
0xAC00,
0xA000,
0x08C0,
0x08E0,
0xA40E,
0xFC00,
0x7C00
};

static int32_t g_WqMDefault4x4[16] = {
	64,     64,     64,     68,
	64,     64,     68,     72,
	64,     68,     76,     80,
	72,     76,     84,     96
};

static int32_t g_WqMDefault8x8[64] = {
	64,     64,     64,     64,     68,     68,     72,     76,
	64,     64,     64,     68,     72,     76,     84,     92,
	64,     64,     68,     72,     76,     80,     88,     100,
	64,     68,     72,     80,     84,     92,     100,    112,
	68,     72,     80,     84,     92,     104,    112,    128,
	76,     80,     84,     92,     104,    116,    132,    152,
	96,     100,    104,    116,    124,    140,    164,    188,
	104,    108,    116,    128,    152,    172,    192,    216
};
/*#define HEVC_PIC_STRUCT_SUPPORT*/
/* to remove, fix build error */

/*#define CODEC_MM_FLAGS_FOR_VDECODER  0*/

#define MULTI_INSTANCE_SUPPORT
/* #define ERROR_HANDLE_DEBUG */

#ifndef STAT_KTHREAD
#define STAT_KTHREAD 0x40
#endif

#ifdef MULTI_INSTANCE_SUPPORT
#define MULTI_DRIVER_NAME "ammvdec_avs3_v4l"

#define lock_buffer(dec, flags) \
		spin_lock_irqsave(&dec->buffer_lock, flags)

#define unlock_buffer(dec, flags) \
		spin_unlock_irqrestore(&dec->buffer_lock, flags)

#define lock_front_back(dec, flags) \
		spin_lock_irqsave(&dec->front_back_lock, flags)

#define unlock_front_back(dec, flags) \
		spin_unlock_irqrestore(&dec->front_back_lock, flags)

u32 debug_mask = 0xffffffff;
#define get_dbg_flag(dec) ((debug_mask & (1 << dec->index)) ? debug : 0)

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0)
static unsigned int max_decode_instance_num = MAX_INSTANCE_MUN;
#endif
static unsigned int decode_frame_count[MAX_INSTANCE_MUN];
static unsigned int display_frame_count[MAX_INSTANCE_MUN];
static unsigned int max_process_time[MAX_INSTANCE_MUN];
static unsigned int run_count[MAX_INSTANCE_MUN];
#ifdef NEW_FB_CODE
static unsigned int max_process_time_back[MAX_INSTANCE_MUN];
static unsigned int run_count_back[MAX_INSTANCE_MUN];
#endif
static unsigned int input_empty[MAX_INSTANCE_MUN];
static unsigned int not_run_ready[MAX_INSTANCE_MUN];

static u32 over_decoder_shiftbytes = 0x80;

static u32 decode_timeout_val = 200;
#endif
static int start_decode_buf_level = 0x8000;

static u32 work_buf_size;

static u32 again_threshold = 0x300;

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

static u32 without_display_mode;

static u32 trace_debug_mode = 7;

static u32 mv_buf_dynamic_alloc;

#define DRIVER_NAME "amvdec_avs3_v4l"
#define DRIVER_HEADER_NAME "amvdec_avs3_header"

#define PUT_INTERVAL        (HZ/100)
#define ERROR_SYSTEM_RESET_COUNT   200

#define PTS_NORMAL                0
#define PTS_NONE_REF_USE_DURATION 1

#define PTS_MODE_SWITCHING_THRESHOLD           3
#define PTS_MODE_SWITCHING_RECOVERY_THRESHOLD 3

#define DUR2PTS(x) ((x)*90/96)

struct AVS3Decoder_s;
static int vavs3_vf_states(struct vframe_states *states, void *);
static struct vframe_s *vavs3_vf_peek(void *);
static struct vframe_s *vavs3_vf_get(void *);
static void vavs3_vf_put(struct vframe_s *, void *);
static int vavs3_event_cb(int type, void *data, void *private_data);
static void set_vframe(struct AVS3Decoder_s *dec,
	struct vframe_s *vf, struct avs3_frame_s *pic, u8 dummy);

static void error_handle_mmu_copy(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic);

static int vavs3_stop(struct AVS3Decoder_s *dec);
static s32 vavs3_init(struct vdec_s *vdec);
static void vavs3_prot_init(struct AVS3Decoder_s *dec);
static int vavs3_local_init(struct AVS3Decoder_s *dec);
static void vavs3_put_timer_func(struct timer_list *timer);
static void dump_data(struct AVS3Decoder_s *dec, int size);
static unsigned char get_data_check_sum
	(struct AVS3Decoder_s *dec, int size);
static struct avs3_frame_s *get_pic_by_index(
	struct AVS3Decoder_s *dec, int index);
static int avs3_hw_ctx_restore(struct AVS3Decoder_s *dec);
static void dump_or_fill_phy_buffer(struct AVS3Decoder_s *dec, dos_addr_t phy_adr, u32 size, char *file, u8 flag, char *mark);
static void d_dump(struct AVS3Decoder_s *dec, dos_addr_t phy_adr, int size,
	struct file *fp, loff_t *wr_off, u32 * total_check_sum, u8 print_flag);
static int avs3_recycle_frame_buffer(struct AVS3Decoder_s *dec);
static void avs3_buf_ref_process_for_exception(struct AVS3Decoder_s *dec, bool is_front);
static void check_pic_error(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic);

#ifdef NEW_FB_CODE
static unsigned int decode_timeout_val_back = 200;
static unsigned int fast_timer_check_count = 3;

static unsigned int efficiency_mode = 1;

static void avs3_work_back(struct work_struct *work);
static void avs3_timeout_work_back(struct work_struct *work);
static void avs3_work_back_implement(struct AVS3Decoder_s *dec,
	struct vdec_s *vdec,int from);
#endif

static const char vavs3_dec_id[] = "vavs3-dev";

#define PROVIDER_NAME   "decoder.avs3"
#define MULTI_INSTANCE_PROVIDER_NAME    "vdec.avs3"

static const struct vframe_operations_s vavs3_vf_provider = {
	.peek = vavs3_vf_peek,
	.get = vavs3_vf_get,
	.put = vavs3_vf_put,
	.event_cb = vavs3_event_cb,
	.vf_states = vavs3_vf_states,
};

static struct task_ops_s task_dec_ops;

static u32 frame_width;
static u32 frame_height;
static u32 video_signal_type;
static u32 pts_unstable;

static u32 force_video_signal_type;
static u32 enable_force_video_signal_type;
#define VIDEO_SIGNAL_TYPE_AVAILABLE_MASK	0x20000000
#define HDR_CUVA_MASK                           0x40000000

static const char * const video_format_names[] = {
	"component", "PAL", "NTSC", "SECAM",
	"MAC", "unspecified", "Reserved", "Reserved"
};

static inline int div_r32(int64_t m, int n)
{
/*
return (int)(m/n)
*/
#ifndef CONFIG_ARM64
	int64_t qu = 0;
	qu = div_s64(m, n);
	return (int)qu;
#else
	return (int)(m/n);
#endif
}

enum vpx_bit_depth_t {
	AVS3_BITS_8  =  8,  /**<  8 bits */
	AVS3_BITS_10 = 10,  /**< 10 bits */
	AVS3_BITS_12 = 12,  /**< 12 bits */
};

enum trace_debug_t {
	TRACE_BASIC  =  1,
	TRACE_BUFFER = 2,
	TRACE_PERFORMANCE_DETAIL = 4,
};

enum alloc_buffer_status_t {
	BUFFER_INIT  =  0,
	BUFFER_ALLOCATING = 1,
	BUFFER_ALLOCATE_DONE = 2,
};


/*USE_BUF_BLOCK*/
struct BUF_s {
	int index;
	unsigned int alloc_flag;
	/*buffer */
	unsigned int cma_page_count;
	dos_addr_t alloc_addr;
	dos_addr_t start_adr;
	unsigned int size;

	dos_addr_t free_start_adr;
	dos_addr_t v4l_ref_buf_addr;
	dos_addr_t header_addr;
	u32 luma_size;
	dos_addr_t chroma_addr;
	u32 chroma_size;
	dos_addr_t start_adr_tw;
	u32 size_tw;
	u32 luma_size_tw;
	dos_addr_t chroma_addr_tw;
	u32 chroma_size_tw;
} /*BUF_t */;

struct MVBUF_s {
	dos_addr_t start_adr;
	unsigned int size;
	int used_flag;
	int used_pic_index;
} /*MVBUF_t */;

	/* #undef BUFMGR_ONLY to enable hardware configuration */

/*#define TEST_WR_PTR_INC*/
#define WR_PTR_INC_NUM 128

#define SIMULATION
#define DOS_PROJECT
#undef MEMORY_MAP_IN_REAL_CHIP

/*#undef DOS_PROJECT*/
/*#define MEMORY_MAP_IN_REAL_CHIP*/

/*#define BUFFER_MGR_ONLY*/
/*#define CONFIG_HEVC_CLK_FORCED_ON*/
/*#define ENABLE_SWAP_TEST*/

#ifdef AVS3_10B_NV21
#define MEM_MAP_MODE 2  /* 0:linear 1:32x32 2:64x32*/
#else
#define MEM_MAP_MODE 0  /* 0:linear 1:32x32 2:64x32*/
#endif

#ifdef AVS3_10B_NV21
#else
#define LOSLESS_COMPRESS_MODE
#endif

#define DOUBLE_WRITE_YSTART_TEMP 0x02000000
#define DOUBLE_WRITE_CSTART_TEMP 0x02900000

#if (defined DEBUG_UCODE_LOG) || (defined DEBUG_CMD)
//#define UCODE_LOG_BUF_SIZE   (16 * 1024)
#define UCODE_LOG_BUF_SIZE   (1024 * 1024)
#endif

/*  bit 0, disable backend
	bit 1, start frontend only after last backend done (not pipeline front-back)
	bit 2, do not loop buffer (use with bit[1] of 1)
	bit 3, fill loop buffer 0 before starting front decoding
	##
	bit[31:28],1: dump loop buffer at frontend data done for specific frame to file
	bit[27:16], frame num
	bit[31:28],2: dump frame count of frames to file
	bit[27:16], frame count
	bit[31:28],3: dump every frame and print checksum
	bit[31:28] 8: dump loop buffer to file in dump_state()
*/
static u32 fbdebug_flag;

static u32 debug;

static u32 debug_again;

u32 avs3_get_debug_flag(void)
{
	return debug;
}

bool is_avs3_print_param(void)
{
	bool ret = false;
	if (debug & AVS3_DBG_PRINT_PARAM)
		ret = true;
	return ret;
}

inline bool is_avs3_print_bufmgr_detail(void)
{
	bool ret = false;
	if (debug & AVS3_DBG_BUFMGR_DETAIL)
		ret = true;
	return ret;
}
static bool is_reset;
/*for debug*/
static u32 force_bufspec;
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

static u32 force_disp_pic_index;

static u32 dump_phy_adr;
static u32 dump_phy_size;

#define AUX_BUF_ALIGN(adr) ((adr + 0xf) & (~0xf))
static u32 cuva_buf_size = 512;

#define DEBUG_REG
#ifdef DEBUG_REG
static void WRITE_VREG_DBG2(unsigned adr, unsigned val)
{
	if (debug & AVS3_DBG_REG) {
		unsigned adr_conv = dos_reg_compat_convert(adr);
		pr_info("%s(%x, %x)\n", __func__, adr_conv, val);
	}
	if (adr != 0)
		WRITE_VREG(adr, val);

	if (debug & AVS3_DBG_BUFMGR_DETAIL) {
		if (adr == HEVC_ASSIST_SCRATCH_0) // && val == AVS3_ACTION_DONE)
			pr_info("!!write HEVC_ASSIST_SCRATCH_0 %x\n", val);
	}
}

#undef WRITE_VREG
#define WRITE_VREG WRITE_VREG_DBG2
#endif

#define MMU_COMPRESS_HEADER_SIZE_1080P  0x10000
#define MMU_COMPRESS_HEADER_SIZE_4K  0x48000
#define MMU_COMPRESS_HEADER_SIZE_8K  0x120000

#define INVALID_IDX -1  /* Invalid buffer index.*/

#define FRAME_BUFFERS (MAX_PB_SIZE)
#define HEADER_FRAME_BUFFERS (FRAME_BUFFERS)
#define MAX_BUF_NUM 	24

#define FRAME_CONTEXTS_LOG2 2
#define FRAME_CONTEXTS (1 << FRAME_CONTEXTS_LOG2)
/*buffer + header buffer + workspace*/

#ifdef NEW_FB_CODE
#define	BMMU_IFBUF_SCALELUT_ID		(0)
#define	BMMU_IFBUF_VCPU_IMEM_ID 	(BMMU_IFBUF_SCALELUT_ID + 1)
#define	BMMU_IFBUF_SYS_IMEM_ID		(BMMU_IFBUF_VCPU_IMEM_ID + 1)
#define	BMMU_IFBUF_LMEM0_ID			(BMMU_IFBUF_SYS_IMEM_ID + 1)
#define	BMMU_IFBUF_LMEM1_ID			(BMMU_IFBUF_LMEM0_ID + 1)
#define	BMMU_IFBUF_PARSER_SAO0_ID	(BMMU_IFBUF_LMEM1_ID + 1)
#define	BMMU_IFBUF_PARSER_SAO1_ID	(BMMU_IFBUF_PARSER_SAO0_ID + 1)
#define	BMMU_IFBUFF_MPRED_IMP0_ID	(BMMU_IFBUF_PARSER_SAO1_ID + 1)
#define	BMMU_IFBUFF_MPRED_IMP1_ID	(BMMU_IFBUFF_MPRED_IMP0_ID + 1)
#define FB_LOOP_BUF_COUNT	(BMMU_IFBUFF_MPRED_IMP1_ID + 1)
#else
#define FB_LOOP_BUF_COUNT	0
#endif

#undef MV_USE_FIXED_BUF
#ifdef MV_USE_FIXED_BUF
#define MAX_BMMU_BUFFER_NUM (FB_LOOP_BUF_COUNT + (FRAME_BUFFERS * 2 + HEADER_FRAME_BUFFERS + 1) + 1)
#define VF_BUFFER_IDX(n) (FB_LOOP_BUF_COUNT + n)
#define HEADER_BUFFER_IDX(n) (FB_LOOP_BUF_COUNT + FRAME_BUFFERS + n+1)
#define WORK_SPACE_BUF_ID (FB_LOOP_BUF_COUNT + FRAME_BUFFERS + HEADER_FRAME_BUFFERS+1)
#define MMU_COPY_IDX(n) (FB_LOOP_BUF_COUNT + FRAME_BUFFERS + HEADER_FRAME_BUFFERS + 1 + n + 1)
#else
#define MAX_BMMU_BUFFER_NUM (FB_LOOP_BUF_COUNT + ((FRAME_BUFFERS * 3) + HEADER_FRAME_BUFFERS + 1) + 1)
#define VF_BUFFER_IDX(n) (FB_LOOP_BUF_COUNT + n)
#define HEADER_BUFFER_IDX(n) (FB_LOOP_BUF_COUNT + FRAME_BUFFERS + n+1)
#define MV_BUFFER_IDX(n) (FB_LOOP_BUF_COUNT + (FRAME_BUFFERS * 2) + n+1)
#define WORK_SPACE_BUF_ID (FB_LOOP_BUF_COUNT + (FRAME_BUFFERS * 2) + HEADER_FRAME_BUFFERS+1)
#define MMU_COPY_IDX(n) (FB_LOOP_BUF_COUNT + (FRAME_BUFFERS * 2) + HEADER_FRAME_BUFFERS + 1 + n + 1)
//#define DW_HEADER_BUFFER_IDX(n) ((FRAME_BUFFERS * 3) + n+1)
#endif

#define CO_MV_BUF_SIZE_1080P  0x3fc00
#define CO_MV_BUF_SIZE_4K     0x120000
#define CO_MV_BUF_SIZE_8K     0x480000
/*
static void set_canvas(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic);
int avs3_prepare_display_buf(struct AVS3Decoder_s *dec,
					int pos);
*/

#ifdef NEW_FB_CODE
static u32 fb_ifbuf_num = 3;
/*
	0: single core mode
	1: front_back_mode
	2: front_back_test_mode
*/
static u32 front_back_mode = 1;
#endif

struct BuffInfo_s {
	u32 max_width;
	u32 max_height;
	dos_addr_t start_adr;
	dos_addr_t end_adr;
	struct buff_s ipp;
#ifdef NEW_FRONT_BACK_CODE
	struct buff_s ipp1;
#endif
	struct buff_s sao_abv;
	struct buff_s sao_vb;
	struct buff_s short_term_rps;
	struct buff_s rcs;
	struct buff_s sps;
	struct buff_s pps;
	struct buff_s sbac_top;
	struct buff_s sao_up;
	struct buff_s swap_buf;
	struct buff_s swap_buf2;
	struct buff_s scalelut;
	struct buff_s dblk_para;
	struct buff_s dblk_data;
	struct buff_s dblk_data2;
#ifdef AVS3_10B_MMU
	struct buff_s mmu_vbh;
	struct buff_s cm_header;
#endif
#ifdef AVS3_10B_MMU_DW
	struct buff_s mmu_vbh_dw;
	struct buff_s cm_header_dw;
#endif
	struct buff_s mpred_above;
#ifdef MV_USE_FIXED_BUF
	struct buff_s mpred_mv;
#endif
	struct buff_s rpm;
	struct buff_s lmem;
};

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
#define DEC_RESULT_TIMEOUT          12

#ifdef NEW_FB_CODE
#define DEC_BACK_RESULT_NONE             0
#define DEC_BACK_RESULT_DONE             1
#define DEC_BACK_RESULT_TIMEOUT          2
#define DEC_BACK_RESULT_FORCE_EXIT       10
#endif

static void avs3_work(struct work_struct *work);
struct loop_filter_info_n;
struct loopfilter;
struct segmentation;

struct afbc_buf {
	ulong fb;
	int   used;
	int   POC;
};

struct mmu_copy {
	unsigned long mmu_copy_buf_start;
	u32 mmu_copy_buf_size;
};

struct AVS3Decoder_s {
	int pic_list_init_flag;
	unsigned char index;
	spinlock_t front_back_lock;
	spinlock_t buffer_lock;
	struct device *cma_dev;
	struct platform_device *platform_dev;
	void (*vdec_cb)(struct vdec_s *, void *, int);
	void *vdec_cb_arg;
	struct vframe_chunk_s *chunk;
	int dec_result;
	struct work_struct work;
	u32 start_shift_bytes;

	struct BuffInfo_s work_space_buf_store;
	unsigned long buf_start;
	u32 buf_size;
	u32 cma_alloc_count;
	dos_addr_t cma_alloc_addr;
	uint8_t eos;
	unsigned long int start_process_time;
	unsigned last_lcu_idx;
	int decode_timeout_count;
	unsigned timeout_num;

	int double_write_mode;

	unsigned char m_ins_flag;
	char *provider_name;
	int frame_count;
	u32 stat;
	struct timer_list timer;
	u32 frame_dur;
	u32 frame_ar;
	u32 vavs3_ratio;
	int fatal_error;
	uint8_t init_flag;
	uint8_t first_sc_checked;
	uint8_t process_busy;
#define PROC_STATE_INIT			0
#define PROC_STATE_HEAD_DONE	1
#define PROC_STATE_DECODING		2
#define PROC_STATE_HEAD_AGAIN	3
#define PROC_STATE_DECODE_AGAIN	4
#define PROC_STATE_TEST1		5
	uint8_t process_state;
	u32 ucode_pause_pos;

	int show_frame_num;
#ifndef AVS3_10B_MMU
	struct buff_s mc_buf_spec;
#endif
	struct dec_sysinfo vavs3_amstream_dec_info;
	void *rpm_addr;
	void *lmem_addr;
	dma_addr_t rpm_phy_addr;
	dma_addr_t lmem_phy_addr;
	unsigned short *lmem_ptr;
	unsigned short *debug_ptr;

#if (defined DEBUG_UCODE_LOG) || (defined DEBUG_CMD)
	void *ucode_log_addr;
	dma_addr_t ucode_log_phy_addr;
#endif

#ifdef AVS3_10B_MMU
	bool mmu_enable;

	u32 cuva_size;
	void *cuva_addr;
	dma_addr_t cuva_phy_addr;

	void *frame_mmu_map_addr;
	dma_addr_t frame_mmu_map_phy_addr;
#endif
#ifdef AVS3_10B_MMU_DW
	bool dw_mmu_enable;
	void *dw_mmu_box;
	void *dw_frame_mmu_map_addr;
	dma_addr_t dw_frame_mmu_map_phy_addr;
#endif
	unsigned int use_cma_flag;

	DECLARE_KFIFO(newframe_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(display_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(pending_q, struct vframe_s *, VF_POOL_SIZE);
	struct vframe_s vfpool[VF_POOL_SIZE];
	atomic_t vf_pre_count;
	atomic_t vf_get_count;
	atomic_t vf_put_count;
	int buf_num;
	unsigned int losless_comp_body_size;

	u32 video_signal_type;
	u32 video_ori_signal_type;

	int pts_mode;
	int last_lookup_pts;
	int last_pts;
	u64 last_lookup_pts_us64;
	u64 last_pts_us64;
	u64 shift_byte_count;
	u32 shift_byte_count_lo;
	u32 shift_byte_count_hi;
	int pts_mode_switching_count;
	int pts_mode_recovery_count;

	bool get_frame_dur;
	u32 saved_resolution;

	/**/
	int refresh_frame_flags;
	uint8_t hold_ref_buf;
	struct BuffInfo_s *work_space_buf;
#ifndef AVS3_10B_MMU
	struct buff_s *mc_buf;
#endif
	unsigned int frame_width;
	unsigned int frame_height;

	unsigned short *rpm_ptr;
	int     init_pic_w;
	int     init_pic_h;

	int     slice_type;

	int decode_idx;
	int slice_idx;
	uint8_t wait_buf;
	uint8_t error_flag;
	unsigned int bufmgr_error_count;

	/* bit 0, for decoding; bit 1, for displaying */
	uint8_t ignore_bufmgr_error;
	uint8_t skip_PB_before_I;
	int PB_skip_mode;
	int PB_skip_count_after_decoding;
	/*hw*/

	/**/
	struct vdec_info *gvs;

	unsigned int dec_status;
	u32 last_put_idx;
	int new_frame_displayed;
	void *mmu_box;
	void *bmmu_box;
	struct vframe_master_display_colour_s vf_dp;
	struct firmware_s *fw;
#ifdef AVS3_10B_MMU
	int cur_fb_idx_mmu;
#endif
	struct avs3_decoder avs3_dec;
	int32_t m_filterCoeffSym[16][9];
	int32_t m_varIndTab[NO_VAR_BINS];

	struct vframe_s vframe_dummy;
		/* start_decoding_flag,
			bit 0, SEQ ready
			bit 1, I ready
		*/
	unsigned char start_decoding_flag;
	uint32_t mpred_abv_start_addr;
	uint32_t mpred_abv_start_addr_bak;
	u8 next_again_flag;
	u32 pre_parser_wr_ptr;
	int need_cache_size;
	u64 sc_start_time;
#ifdef I_ONLY_SUPPORT
	u32 i_only;
#endif
	int frameinfo_enable;
	u32 dynamic_buf_margin;
	int sidebind_type;
	int sidebind_channel_id;
	u32 endian;
	dma_addr_t rdma_phy_adr;
	unsigned *rdma_adr;
	int hdr_flag;

	ulong rpm_mem_handle;
	ulong lmem_phy_handle;
	ulong frame_mmu_map_handle;
	ulong frame_mmu_map_handle_1;
	ulong frame_dw_mmu_map_handle;
	ulong frame_dw_mmu_map_handle_1;
	ulong ucode_log_handle;
	ulong rdma_mem_handle;
	ulong cuva_handle;
#ifdef NEW_FB_CODE
	u32 front_back_mode;
	int fb_ifbuf_num;
	//int pic_wr_count;
	//int pic_rd_count;
	//struct PIC_s *decoded_PIC[MAX_REF_PIC_NUM];
	//u32 flush_count;

	/*init_fb_bufstate() for linux APIs*/
	struct work_struct work_back;
	struct work_struct timeout_work_back;

	void *frame_mmu_map_addr_1;
	dma_addr_t frame_mmu_map_phy_addr_1;
	void *mmu_box_1;

	void *dw_mmu_box_1;
	void *dw_frame_mmu_map_addr_1;
	dma_addr_t dw_frame_mmu_map_phy_addr_1;

	void *mmu_box_fb;
	void *fb_buf_mmu0_addr;
	void *fb_buf_mmu1_addr;
	/**/
	void (*vdec_back_cb)(struct vdec_s *, void *, int);
	void *vdec_back_cb_arg;
	struct firmware_s *fw_back;
	struct timer_list timer_back;
	unsigned long int start_process_time_back;
	unsigned int decode_timeout_count_back;
	unsigned int timeout_num_back;

	int dec_back_result;
	u32 dec_status_back;
	struct mutex fb_mutex;
	u32 mmu_fb_4k_number;
#endif
	uint32_t ASSIST_MBOX0_IRQ_REG;
	uint32_t ASSIST_MBOX0_CLR_REG;
	uint32_t ASSIST_MBOX0_MASK;
	uint32_t backend_ASSIST_MBOX0_IRQ_REG;
	uint32_t backend_ASSIST_MBOX0_CLR_REG;
	uint32_t backend_ASSIST_MBOX0_MASK;

	unsigned char print_buf[1024*16+16];
	int print_buf_len;
	struct trace_decoder_name trace;
	int has_i_frame;
	void *v4l2_ctx;
	u32 res_ch_flag;
	bool v4l_params_parsed;
	u32 run_ready_min_buf_num;
	struct BUF_s m_BUF[MAX_BUF_NUM];
	int last_width;
	int last_height;
	ulong fb_token;
	struct mutex slice_header_lock;
	struct aml_buf *aml_buf;
	struct afbc_buf afbc_buf_table[BUF_FBC_NUM_MAX];
	bool resolution_change;
	bool reset_flag;
	s32 cur_idx;
	bool timeout;
	int triple_write_mode;
	u32 last_monitor_data;
	int v4l_duration;
	struct MVBUF_s m_mv_BUF[FRAME_BUFFERS];
	u32 mv_buf_size;
	s32 cur_back_idx;
	bool mmu_copy_disable;
	u32 error_handle_mode;
	u32 error_handle_policy;
	u32 lcu_percentage_threshold;
	struct completion complete;
	struct mmu_copy mmu_copy_array[BUF_FBC_NUM_MAX];
	u32 last_dur;
	bool init_set_dw_flag;
	u32 metadata_config_flag;
};

static int  compute_losless_comp_body_size(
		struct AVS3Decoder_s *dec, int width, int height,
		uint8_t is_bit_depth_10);

static int avs3_mmu_page_num(struct AVS3Decoder_s *dec,
	int pic_width, int pic_height, int is_bit_depth_10);

static void avs3_work_implement(struct AVS3Decoder_s *dec);
static void v4l_avs3_collect_stream_info(struct vdec_s *vdec,
				struct AVS3Decoder_s *dec, struct aml_vdec_ps_infos *ps);

//#undef pr_info
//#define pr_info printk
#define HEVC_PRINT_BUF		512

int avs3_debug(struct AVS3Decoder_s *dec,
	int flag, enum print_mode mode, const char *fmt, ...)
{
	struct aml_vcodec_ctx *ctx = NULL;
	unsigned char buf[HEVC_PRINT_BUF];
	int len = 0;
	if (dec && dec->print_buf_len > 0) {
		dec->print_buf_len = 0;
		pr_info("%s", dec->print_buf);
	}
	if (dec == NULL ||
		(flag == 0) ||
		((debug_mask &
		(1 << dec->index))
		&& (debug & flag))) {
		va_list args;

		va_start(args, fmt);
		if (dec) {
			ctx = dec->v4l2_ctx;
			len = sprintf(buf, "[%d]: %d: ", ctx->id, dec->index);
		}
		if (mode == print_err)
			len += sprintf(buf + len, "[ERR]: ");

#ifdef DEBUG_AMRISC
		if (dec && dec->front_back_mode == 1)
			len += sprintf(buf+len, "<%x,%x,%x>", READ_VREG(HEVC_ASSIST_SCRATCH_0), READ_VREG(HEVC_MPC_E), READ_VREG(HEVC_MPC_E_DBE));
		else
			len += sprintf(buf+len, "<%x,%x>", READ_VREG(HEVC_ASSIST_SCRATCH_0), READ_VREG(HEVC_MPC_E));
#endif
		vsnprintf(buf + len, HEVC_PRINT_BUF - len, fmt, args);
		if (mode == print_debug)
			pr_debug("%s", buf);
		else
			pr_info("%s", buf);
		va_end(args);
	}
	return 0;
}

static void avs3_print_flush(struct AVS3Decoder_s *dec)
{
	if (dec->print_buf_len > 0) {
		dec->print_buf_len = 0;
		pr_info("%s", dec->print_buf);
	}
}

static int avs3_print_cont(struct AVS3Decoder_s *dec,
	int flag, const char *fmt, ...)
{
	unsigned char buf[HEVC_PRINT_BUF];
	int len = 0;
	if (dec == NULL ||
		(flag == 0) ||
		((debug_mask &
		(1 << dec->index))
		&& (debug & flag))) {
		va_list args;
		va_start(args, fmt);
		vsnprintf(buf + len, HEVC_PRINT_BUF - len, fmt, args);
		pr_cont("%s", buf);
		va_end(args);
	}
	return 0;
}

int avs3_debug2(struct avs3_decoder *hw,
	int flag, enum print_mode mode, const char *fmt, ...)
{
	unsigned char buf[HEVC_PRINT_BUF];
	int len = 0;
	if (hw == NULL ||
		(flag == 0) ||
		((debug_mask &
		(1 << hw->index))
		&& (debug & flag))) {
		va_list args;

		va_start(args, fmt);
		if (hw)
			len = sprintf(buf, "%d: ", hw->index);
		if (mode == print_err)
			len += sprintf(buf + len, "[ERR]: ");

		vsnprintf(buf + len, HEVC_PRINT_BUF - len, fmt, args);
		//pr_debug("%s", buf);
		if (mode == print_debug)
			pr_debug("%s", buf);
		else
			pr_info("%s", buf);
		va_end(args);
	}
	return 0;
}

#define PROB_SIZE    (496 * 2 * 4)
#define PROB_BUF_SIZE    (0x5000)
#define COUNT_BUF_SIZE   (0x300 * 4 * 4)
/*compute_losless_comp_body_size(4096, 2304, 1) = 18874368(0x1200000)*/
#define MAX_FRAME_4K_NUM 0x1200
#define MAX_FRAME_8K_NUM 0x4800
#define MAX_SIZE_8K (8192 * 4608)
#define MAX_SIZE_4K (4096 * 2304)
#define MAX_SIZE_2K (1920 * 1088)

#define IS_8K_SIZE(w, h)	(((w) * (h)) > MAX_SIZE_4K)
#define IS_4K_SIZE(w, h)  (((w) * (h)) > (1920*1088))

/*
error handling
*/
/*error_handle_policy:
bit 0: search seq again if buffer mgr error occur
	(buffer mgr error count need big than
	re_search_seq_threshold)
bit 1:  1: display from I picture; 0: display from any correct pic;
bit 2:  1: not output error frame; 0: output error frame;
bit31:  1:the value of bits 0 to 31 is used as the error_handle_policy.
*/

static u32 error_handle_policy = 5;

/*
 error_handle_mode:
 1: Use the closest frame to the current frame as the reference frame.
 */
static u32 error_handle_mode = 1;

/*
 lcu_percentage_threshold:
   0: All Error Frame will be discard.
 100: All Error Frame will be display.
*/
static u32 lcu_percentage_threshold = 0;

u32 avs3_get_error_policy(COM_PM *pm)
{
	DEC_CTX *ctx = container_of(pm, DEC_CTX, dpm);
	struct avs3_decoder *avs3_dec = container_of(ctx, struct avs3_decoder, ctx);
	struct AVS3Decoder_s *dec = container_of(avs3_dec, struct AVS3Decoder_s, avs3_dec);

	return dec->error_handle_policy;
}

u32 avs3_get_error_handle_mode(COM_PM *pm)
{
	DEC_CTX *ctx = container_of(pm, DEC_CTX, dpm);
	struct avs3_decoder *avs3_dec = container_of(ctx, struct avs3_decoder, ctx);
	struct AVS3Decoder_s *dec = container_of(avs3_dec, struct AVS3Decoder_s, avs3_dec);

	return dec->error_handle_mode;
}

static int is_oversize(int w, int h)
{
	if (w < 64 || h < 64)
		return true;

	if (format_resolution_fatal_error(VFORMAT_AVS3, w, h))
		return true;

	return false;
}

static int get_frame_mmu_map_size(void)
{
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1)
		return (MAX_FRAME_8K_NUM * 4);

	return (MAX_FRAME_4K_NUM * 4);
}

static void reset_process_time(struct AVS3Decoder_s *dec)
{
	if (dec->start_process_time) {
		//unsigned process_time =
		//	1000 * (jiffies - dec->start_process_time) / HZ;
		dec->start_process_time = 0;
		//if (process_time > max_process_time[dec->index])
		//	max_process_time[dec->index] = process_time;
	}
}

static void start_process_time(struct AVS3Decoder_s *dec)
{
	dec->start_process_time = jiffies;
	if ((dec->start_process_time != 0) &&
		!(dec->error_handle_policy & 0x4) &&
		(decode_timeout_val > 0)) {
		dec->decode_timeout_count = fast_timer_check_count;
	} else
		dec->decode_timeout_count = 0;
	dec->last_lcu_idx = 0;
}

static void update_decoded_pic(struct AVS3Decoder_s *dec);

static void timeout_process(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct avs3_frame_s *cur_pic = avs3_dec->cur_pic;
	DEC_CTX *ctx = &dec->avs3_dec.ctx;
	struct aml_vcodec_ctx *v4l2_ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);

	avs3_print(dec,
		0, "%s decoder timeout, HEVC_MPC_E=0x%x LCU 0x%x\n",
		__func__, READ_VREG(HEVC_MPC_E), READ_VREG(HEVC_PARSER_LCU_START));

	dec->timeout_num++;

#ifdef NEW_FB_CODE
	if (dec->front_back_mode == 1) {
		amhevc_stop_f();
	} else
#endif
	amhevc_stop();
	dec->timeout = true;

	if (dec->cur_idx != INVALID_IDX) {
		if (cur_pic) {
			cur_pic->poc = ctx->info.pic_header.dtr;
			update_decoded_pic(dec);
			check_pic_error(dec, cur_pic);
			cur_pic->error_mark = 1;

#ifdef NEW_FB_CODE
			if (dec->front_back_mode == 1)
				cur_pic->drop_flag = 1;
#endif
		}
	} else {
		if (vdec_frame_based(hw_to_vdec(dec))) {
			vdec_v4l_post_error_frame_event(v4l2_ctx);
		}
	}

	dec->dec_result = DEC_RESULT_DONE;
	reset_process_time(dec);
	vdec_schedule_work(&dec->work);
}

#ifdef NEW_FB_CODE
static void reset_process_time_back(struct AVS3Decoder_s *dec)
{
	if (dec->start_process_time_back) {
		unsigned int process_time =
			1000 * (jiffies - dec->start_process_time_back) / HZ;
		dec->start_process_time_back = 0;
		if (process_time > max_process_time_back[dec->index])
			max_process_time_back[dec->index] = process_time;
	}
}

static void start_process_time_back(struct AVS3Decoder_s *dec)
{
	dec->start_process_time_back = jiffies;
	dec->decode_timeout_count_back = 0;
}

/*
static void restart_process_time_back(struct AVS3Decoder_s *dec)
{
	dec->start_process_time_back = jiffies;
	dec->decode_timeout_count_back = 2;
}
*/
static void timeout_process_back(struct AVS3Decoder_s *dec)
{
	/*
	 * In this very timeout point,the vh265_work arrives,
	 * or in some cases the system become slow,  then come
	 * this second timeout. In both cases we return.
	 */
	if (work_pending(&dec->work_back) ||
		work_busy(&dec->work_back) ||
		work_busy(&dec->timeout_work_back) ||
		work_pending(&dec->timeout_work_back)) {
		avs3_err(dec, 0, "%s avs3[%d] work back pending, do nothing.\n",__func__, dec->index);
		return;
	}
	WRITE_VREG(dec->backend_ASSIST_MBOX0_MASK, 0);
	avs3_print(dec, 0, "%s decoder timeout HEVC_MPC_E_DBE=0x%x\n",
		__func__, READ_VREG(HEVC_MPC_E_DBE));

	dec->timeout_num_back++;
	reset_process_time_back(dec);

	if (work_pending(&dec->work_back))
		return;
	dec->dec_back_result = DEC_BACK_RESULT_TIMEOUT;
	vdec_schedule_work(&dec->timeout_work_back);
}
#endif

static inline void decoder_trace(char *name, int value, int flag)
{
	if (trace_debug_mode & flag)
		ATRACE_COUNTER(name, value);
}

static u32 get_valid_double_write_mode(struct AVS3Decoder_s *dec)
{
	u32 dw_mode;

	dw_mode = (dec->m_ins_flag &&
		((double_write_mode & 0x80000000) == 0)) ?
		dec->double_write_mode :
		(double_write_mode & 0x7fffffff);
	if (dw_mode & 0x20) {
		if ((get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T3)
			&& ((dw_mode & 0xf) == 2 || (dw_mode & 0xf) == 3))
			dw_mode = 0;
	}

	return dw_mode;
}

static int get_double_write_mode(struct AVS3Decoder_s *dec)
{
	unsigned int out = 0x1;
	u32 dw = 0x1; /*1:1*/

	vdec_v4l_get_dw_mode(dec->v4l2_ctx, &out);
	/*
	 * out has been initialized through vdec_v4l_get_dw_mode.
	 */
	/* coverity[uninit_use] */
	dw = out;

	return (dw & 0Xffff);
}

static int get_triple_write_mode(struct AVS3Decoder_s *dec)
{
	u32 tw = 0x1;

	vdec_v4l_get_tw_mode(dec->v4l2_ctx, &tw);

	return (tw & 0xffff);
}

static __inline__ bool is_dw_p010(struct AVS3Decoder_s *dec)
{
	unsigned int dw = 0x1;

	vdec_v4l_get_dw_mode(dec->v4l2_ctx, &dw);

	return (dw & 0x10000) ? 1 : 0;
}

static __inline__ bool is_tw_p010(struct AVS3Decoder_s *dec)
{
	unsigned int tw = 0x1;

	vdec_v4l_get_tw_mode(dec->v4l2_ctx, &tw);

	return (tw & 0x10000) ? 1 : 0;
}

static bool is_p010_mode(struct AVS3Decoder_s *dec)
{
	return is_dw_p010(dec) || is_tw_p010(dec);
}

#if 0
static struct aml_buf *index_to_afbc_aml_buf(struct AVS3Decoder_s *dec, int index)
{
	return (struct aml_buf *)dec->afbc_buf_table[index].fb;
}
#endif

static struct aml_buf *index_to_aml_buf(struct AVS3Decoder_s *dec, int index)
{
	return (struct aml_buf *)dec->m_BUF[index].v4l_ref_buf_addr;
}

#if 0
static int avs3_get_current_fbc_index(struct AVS3Decoder_s *dec, int index)
{
	int i;

	for (i = 0; i < BUF_FBC_NUM_MAX; i++) {
		if (dec->m_BUF[index].v4l_ref_buf_addr
			== dec->afbc_buf_table[i].fb) {
			avs3_print(dec, AVS3_DBG_BUFMGR, "cur fb idx mmu %d\n", i);
			break;
		}
	}

	if (i >= BUF_FBC_NUM_MAX)
		avs3_print(dec, 0, "[ERR]can't find fb(0x%lx) in afbc table\n",
			dec->m_BUF[index].v4l_ref_buf_addr);

	return i;
}
#endif

//#define	MAX_4K_NUM		0x1200
#ifdef AVS3_10B_MMU
int avs3_alloc_mmu(
	struct AVS3Decoder_s *dec,
	int cur_buf_idx,
	int pic_width,
	int pic_height,
	unsigned short bit_depth,
	unsigned int *mmu_index_adr)
{
	struct aml_buf *aml_buf = index_to_aml_buf(dec, cur_buf_idx);
	int ret;

	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"%s decoder_mmu_box_alloc_idx index=%d mmu_4k_number %d\n",
		__func__, cur_buf_idx, aml_buf->fbc->frame_size);

	dec->avs3_dec.cur_pic->cur_mmu_4k_number = aml_buf->fbc->frame_size;

	decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START, TRACE_BASIC);
	ret = decoder_mmu_box_alloc_idx(
		aml_buf->fbc->mmu,
		aml_buf->fbc->index,
		aml_buf->fbc->frame_size,
		mmu_index_adr);
	decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END, TRACE_BASIC);

	return ret;
}
#endif

#ifdef AVS3_10B_MMU_DW
int avs3_alloc_dw_mmu(
	struct AVS3Decoder_s *dec,
	int cur_buf_idx,
	int pic_width,
	int pic_height,
	unsigned short bit_depth,
	unsigned int *mmu_index_adr)
{
	int bit_depth_10 = (bit_depth == AVS3_BITS_10);
	int picture_size;
	int cur_mmu_4k_number, max_frame_num;
	int ret;

	struct aml_buf *aml_buf = index_to_aml_buf(dec, cur_buf_idx);
	picture_size = compute_losless_comp_body_size(
		dec, pic_width, pic_height,
		bit_depth_10);
	cur_mmu_4k_number = ((picture_size + (1 << 12) - 1) >> 12);
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1)
		max_frame_num = MAX_FRAME_8K_NUM;
	else
		max_frame_num = MAX_FRAME_4K_NUM;

	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"%s DW decoder_mmu_box_alloc_idx index=%d mmu_4k_number %d\n",
		__func__, cur_buf_idx, cur_mmu_4k_number);

	if (cur_mmu_4k_number > max_frame_num) {
		avs3_err(dec, 0, "over max !! cur_mmu_4k_number 0x%x width %d height %d\n",
			cur_mmu_4k_number, pic_width, pic_height);
		return -1;
	}

	decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START, TRACE_BASIC);
	ret = decoder_mmu_box_alloc_idx(
		aml_buf->fbc->mmu_dw,
		aml_buf->fbc->index,
		aml_buf->fbc->frame_size,
		mmu_index_adr);
	decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END, TRACE_BASIC);

	return ret;
}
#endif

static int check_free_buf_count(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int i;
	int free_slot = 0;

	for (i = 0; i < avs3_dec->max_pb_size; ++i) {
		if ((avs3_dec->pic_pool[i].buf_cfg.index != -1) &&
			(avs3_dec->pic_pool[i].buf_cfg.bg_flag == 0) &&
#ifdef NEW_FRONT_BACK_CODE
			(avs3_dec->pic_pool[i].buf_cfg.backend_ref == 0) &&
#endif
			(avs3_dec->pic_pool[i].buf_cfg.vf_ref == 0) &&
			(avs3_dec->pic_pool[i].buf_cfg.used == 0) &&
			(!avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr)) {
			free_slot++;
		}
	}

	return free_slot;
}

static int get_free_buf_count(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int i, free_count = 0;
	int free_slot = 0;

	free_slot = check_free_buf_count(dec);

	if (!free_slot) {
		avs3_print(dec,
			PRINT_FLAG_VDEC_DETAIL, "%s not enough free_slot %d!\n", __func__, free_slot);
		for (i = 0; i < avs3_dec->max_pb_size; ++i) {
			avs3_print(dec,
				PRINT_FLAG_VDEC_DETAIL, "%s idx %d bg_flag %d vf_ref %d "
				"used %d index %d backend_ref %d cma_alloc_addr = 0x%lx\n",
				__func__, i,
				avs3_dec->pic_pool[i].buf_cfg.bg_flag,
				avs3_dec->pic_pool[i].buf_cfg.vf_ref,
				avs3_dec->pic_pool[i].buf_cfg.used,
				avs3_dec->pic_pool[i].buf_cfg.index,
				avs3_dec->pic_pool[i].buf_cfg.backend_ref,
				avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr);
		}

		return false;
	}

	if (!dec->aml_buf && !aml_buf_empty(&ctx->bm)) {
		dec->aml_buf = aml_buf_get(&ctx->bm, BUF_USER_DEC, false);
		if (!dec->aml_buf) {
			return false;
		}
		dec->aml_buf->task->attach(dec->aml_buf->task, &task_dec_ops, hw_to_vdec(dec));
		dec->aml_buf->state = FB_ST_DECODER;
	}

	if (dec->aml_buf) {
		free_count++;
		avs3_print(dec,
			PRINT_FLAG_VDEC_DETAIL, "%s get fb: 0x%lx fb idx: %d\n",
			__func__, dec->aml_buf, dec->aml_buf->index);
	}

	if (!dec->v4l_params_parsed) {
		free_count = dec->run_ready_min_buf_num;
	}

	return free_count;
}

static int get_idle_pos(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int i;
	for (i = 0; i < avs3_dec->max_pb_size; ++i) {
		if ((avs3_dec->pic_pool[i].buf_cfg.bg_flag == 0) &&
#ifdef NEW_FRONT_BACK_CODE
			(avs3_dec->pic_pool[i].buf_cfg.backend_ref == 0) &&
#endif
			(avs3_dec->pic_pool[i].buf_cfg.vf_ref == 0) &&
			(avs3_dec->pic_pool[i].buf_cfg.used == 0) &&
			!avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr) {
			break;
		}
	}

	return (i != avs3_dec->max_pb_size) ? i : INVALID_IDX;
}

#ifdef CONSTRAIN_MAX_BUF_NUM
static int get_vf_ref_only_buf_count(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int ii;
	int count = 0;
	for (ii = 0; ii < avs3_dec->max_pb_size; ii++) {
		if (avs3_dec->pic_pool[ii].buf_cfg.used > 0 &&
			avs3_dec->pic_pool[ii].buf_cfg.vf_ref > 0 &&
#ifdef NEW_FRONT_BACK_CODE
			avs3_dec->pic_pool[ii].buf_cfg.backend_ref == 0 && /*?? why need it in case0763,
				                               used is supposed to be 1 if backend_ref is not 0*/
#endif
			avs3_dec->pic_pool[ii].is_ref == 0 &&
			avs3_dec->pic_pool[ii].need_for_out == 0) {
			count++;
		}
	}
	return count;
}

static int get_used_buf_count(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int ii;
	int count = 0;
	for (ii = 0; ii < avs3_dec->max_pb_size; ii++) {
		if (avs3_dec->pic_pool[ii].buf_cfg.used > 0)
			count++;
	}
	return count;
}
#endif

static int v4l_alloc_and_config_pic(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic);
static void set_canvas(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic);
static void init_pic_list_hw(struct AVS3Decoder_s *dec);

static int v4l_get_free_fb(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct avs3_frame_s *pic = NULL;
	struct avs3_frame_s *free_pic = NULL;
	int free_ref_idx;
	int pos = get_idle_pos(dec);

	if (pos < 0) {
		avs3_print(dec, 0,
			"get_idle_pos fail!\n");
		return INVALID_IDX;
	}

	pic = &avs3_dec->pic_pool[pos].buf_cfg;
	if (v4l_alloc_and_config_pic(dec, pic))
		return INVALID_IDX;

	pic->width = dec->frame_width;
	pic->height = dec->frame_height;
	free_pic = pic;
	free_ref_idx = pos;
	dec->cur_idx = free_ref_idx;

	set_canvas(dec, pic);
#ifdef NEW_FB_CODE
	if ((dec->front_back_mode != 1) && (dec->front_back_mode != 3))
#endif
		init_pic_list_hw(dec);

	if (free_pic && dec->chunk) {
		free_pic->timestamp = dec->chunk->timestamp;
	}

	if (free_pic) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(dec->v4l2_ctx);

		dec->aml_buf->state = FB_ST_DECODER;

		aml_buf_get_ref(&ctx->bm, dec->aml_buf);
		dec->aml_buf = NULL;
		free_pic->error_mark = 0;
	}

	if (free_pic) {
		avs3_print(dec, AVS3_DBG_OUT_PTS, "%s, idx: %d, ts: %lld, free_ref_idx %d\n",
			__func__, free_pic->index, free_pic->timestamp, free_ref_idx);
	} else {
		avs3_print(dec, AVS3_DBG_OUT_PTS, "%s, avs3 get free pic null\n", __func__);
		print_pic_pool(&dec->avs3_dec, "");
	}

	return free_ref_idx;
}

int get_free_frame_buffer(struct avs3_decoder * avs3_dec)
{
	struct AVS3Decoder_s *dec = container_of(avs3_dec, struct AVS3Decoder_s, avs3_dec);

	return v4l_get_free_fb(dec);
}

static void avs3_report_err_timestamp_for_decoded_pic(struct aml_vcodec_ctx *ctx,
	struct avs3_frame_s *pic)
{
	u64 timestamp_bak;
	timestamp_bak = ctx->current_timestamp;
	ctx->current_timestamp = pic->timestamp;
	vdec_v4l_post_error_frame_event(ctx);
	ctx->decoder_status_info.decoder_error_count++;
	vdec_v4l_post_error_event(ctx, DECODER_WARNING_DATA_ERROR);
	ctx->current_timestamp = timestamp_bak;
}

int avs3_dec_init(struct AVS3Decoder_s *dec, struct BuffInfo_s *buf_spec_i,
		struct buff_s *mc_buf_i) {

	dec->frame_count = 0;
#ifdef AVS3_10B_MMU
	dec->cur_fb_idx_mmu = INVALID_IDX;
#endif

	/* private init */
	dec->work_space_buf = buf_spec_i;
#ifndef AVS3_10B_MMU
	dec->mc_buf = mc_buf_i;
#endif
	dec->rpm_addr = NULL;
	dec->lmem_addr = NULL;

	dec->use_cma_flag = 0;
	dec->decode_idx = 0;
	dec->slice_idx = 0;
	/*int m_uiMaxCUWidth = 1<<7;*/
	/*int m_uiMaxCUHeight = 1<<7;*/
	dec->wait_buf = 0;
	dec->error_flag = 0;
	dec->skip_PB_before_I = 0;

	dec->pts_mode = PTS_NORMAL;
	dec->last_pts = 0;
	dec->last_lookup_pts = 0;
	dec->last_pts_us64 = 0;
	dec->last_lookup_pts_us64 = 0;
	dec->shift_byte_count = 0;
	dec->shift_byte_count_lo = 0;
	dec->shift_byte_count_hi = 0;
	dec->pts_mode_switching_count = 0;
	dec->pts_mode_recovery_count = 0;

	dec->buf_num = 0;
	dec->has_i_frame = 0;
	dec->bufmgr_error_count = 0;
#ifdef NEW_FB_CODE
	dec->start_process_time_back = 0;
	dec->decode_timeout_count_back = 0;
	dec->timeout_num_back = 0;
	dec->decode_timeout_count_back = 0;
#endif
	return 0;
}

#define LOSLESS_COMPRESS_MODE

/*#define DECOMP_HEADR_SURGENT*/

static u32 mem_map_mode; /* 0:linear 1:32x32 2:64x32 ; m8baby test1902 */
static u32 force_w_h;

static u32 force_fps;

const u32 avs3_version = 201602101;
static u32 radr;
static u32 rval;
static u32 pop_shorts;
	/*dbg_cmd[3:0]:
		2, dump phy address of (dbg_cmd[31:4]<<4)
	*/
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
#ifdef MIX_STREAM_SUPPORT
static u32 buf_alloc_width = 4096;
static u32 buf_alloc_height = 2304;

static u32 dynamic_buf_num_margin;
#else
static u32 buf_alloc_width;
static u32 buf_alloc_height;
static u32 dynamic_buf_num_margin = 7;
#endif
#ifdef CONSTRAIN_MAX_BUF_NUM
static u32 run_ready_max_vf_only_num;
static u32 run_ready_display_q_num;
	/*0: not check
		0xff: avs3_dec.ref_maxbuffer
		*/
static u32 run_ready_max_buf_num = 0xff;
#endif
static u32 buf_alloc_depth = 10;

/*
bit[0]: 0,
	bit[1]: 0, always release cma buffer when stop
	bit[1]: 1, never release cma buffer when stop
bit[0]: 1, when stop, release cma buffer if blackout is 1;
do not release cma buffer is blackout is not 1

bit[2]: 0, when start decoding, check current displayed buffer
		(only for buffer decoded by vp9) if blackout is 0
		1, do not check current displayed buffer

bit[3]: 1, if blackout is not 1, do not release current
			displayed cma buffer always.
*/
/* set to 1 for fast play;
	set to 8 for other case of "keep last frame"
*/
/**/

/*
bit 0, 1: only display I picture;
bit 1, 1: only decode I picture;
*/
static u32 i_only_flag;

/*
re_search_seq_threshold:
	bit 7~0: buffer mgr error research seq count
	bit 15~8: frame count threshold
*/
static u32 re_search_seq_threshold = 0x800; /*0x8;*/
/*static u32 parser_sei_enable = 1;*/

static u32 max_buf_num = (MAX_NUM_REF_PICS + 5);
static u32 used_dpb_size = 0;

static u32 run_ready_min_buf_num = 1;

static DEFINE_MUTEX(vavs3_mutex);

#define HEVC_DEC_STATUS_REG       HEVC_ASSIST_SCRATCH_0
#define HEVC_RPM_BUFFER           HEVC_ASSIST_SCRATCH_1
#define AVS3_ALF_SWAP_BUFFER      HEVC_ASSIST_SCRATCH_2
#define HEVC_RCS_BUFFER           HEVC_ASSIST_SCRATCH_3
//#define HEVC_SPS_BUFFER           HEVC_ASSIST_SCRATCH_4
//#define HEVC_PPS_BUFFER           HEVC_ASSIST_SCRATCH_5
#define HEVC_SAO_UP               HEVC_ASSIST_SCRATCH_6
#ifdef AVS3_10B_MMU
#define AVS3_MMU_MAP_BUFFER       HEVC_ASSIST_SCRATCH_7
#else
#define HEVC_STREAM_SWAP_BUFFER   HEVC_ASSIST_SCRATCH_7
#endif
#define HEVC_STREAM_SWAP_BUFFER2  HEVC_ASSIST_SCRATCH_8
/*
#define VP9_PROB_SWAP_BUFFER      HEVC_ASSIST_SCRATCH_9
#define VP9_COUNT_SWAP_BUFFER     HEVC_ASSIST_SCRATCH_A
#define VP9_SEG_MAP_BUFFER        HEVC_ASSIST_SCRATCH_B
*/
//#define AVS3_CUVA_ADR             HEVC_ASSIST_SCRATCH_A
//#define AVS3_CUVA_DATA_SIZE       HEVC_ASSIST_SCRATCH_B
/*same as simulation*/
#define HEVC_DECODE_COUNT       HEVC_ASSIST_SCRATCH_A
#define HEVC_DECODE_SIZE		HEVC_ASSIST_SCRATCH_B
/**/

#define AVS3_SBAC_TOP_BUFFER      HEVC_ASSIST_SCRATCH_C
#define HEVC_SCALELUT             HEVC_ASSIST_SCRATCH_D
#define HEVC_WAIT_FLAG            HEVC_ASSIST_SCRATCH_E
#define RPM_CMD_REG               HEVC_ASSIST_SCRATCH_F

#define LMEM_DUMP_ADR             HEVC_ASSIST_SCRATCH_9
#define HEVC_STREAM_SWAP_TEST     HEVC_ASSIST_SCRATCH_L
#define HEVC_COMPATIBILITY        HEVC_ASSIST_SCRATCH_L
/*!!!*/
#define AVS3_CUVA_ADR       HEVC_ASSIST_SCRATCH_M
#define AVS3_CUVA_DATA_SIZE		HEVC_ASSIST_SCRATCH_N
#define HEVC_DECODE_PIC_BEGIN     HEVC_ASSIST_SCRATCH_M
#define DEBUG_REG1              HEVC_ASSIST_SCRATCH_G
#define DEBUG_REG2              HEVC_ASSIST_SCRATCH_H

#if (defined DEBUG_UCODE_LOG) || (defined DEBUG_CMD)
#define HEVC_DBG_LOG_ADR       HEVC_ASSIST_SCRATCH_5
#ifdef DEBUG_CMD
#define HEVC_D_ADR               HEVC_ASSIST_SCRATCH_4
#endif
#endif

#ifdef NEW_FRONT_BACK_CODE
#define HEVC_DEC_STATUS_DBE             HEVC_ASSIST_SCRATCH_W
#define PIC_DECODE_COUNT_DBE            HEVC_ASSIST_SCRATCH_X
#define DEBUG_REG1_DBE                  HEVC_ASSIST_SCRATCH_Y
#define DEBUG_REG2_DBE                  HEVC_ASSIST_SCRATCH_Z
#define HEVC_EFFICIENCY_MODE_BACK       HEVC_ASSIST_SCRATCH_10
#endif
/*
ucode parser/search control
bit 0:  0, header auto parse; 1, header manual parse
bit 1:  0, auto skip for noneseamless stream; 1, no skip
bit [3:2]: valid when bit1 == 0;
0, auto skip nal before first vps/sps/pps/idr;
1, auto skip nal before first vps/sps/pps
2, auto skip nal before first  vps/sps/pps,
	and not decode until the first I slice (with slice address of 0)

3, auto skip before first I slice (nal_type >=16 && nal_type <= 21)
bit [15:4] nal skip count (valid when bit0 == 1 (manual mode) )
bit [16]: for NAL_UNIT_EOS when bit0 is 0:
	0, send SEARCH_DONE to arm ;  1, do not send SEARCH_DONE to arm
bit [17]: for NAL_SEI when bit0 is 0:
	0, do not parse SEI in ucode; 1, parse SEI in ucode
bit [31:20]: used by ucode for debug purpose
*/
#define NAL_SEARCH_CTL            HEVC_ASSIST_SCRATCH_I
	/*DECODE_MODE: set before start decoder
		bit 7~0: decode mode
		bit 23~16: start_decoding_flag
			bit [0]   - SEQ_ready
			bit [2:1] - I Picture Count
		bit 31~24: chip feature
	*/
#define DECODE_MODE              HEVC_ASSIST_SCRATCH_J
#define DECODE_STOP_POS         HEVC_ASSIST_SCRATCH_K
	/*read only*/
#define CUR_NAL_UNIT_TYPE       HEVC_ASSIST_SCRATCH_J

#ifdef NEW_FRONT_BACK_CODE
#define HEVC_DEC_STATUS_DBE             HEVC_ASSIST_SCRATCH_W
#define PIC_DECODE_COUNT_DBE            HEVC_ASSIST_SCRATCH_X
#define DEBUG_REG1_DBE                  HEVC_ASSIST_SCRATCH_Y
#define DEBUG_REG2_DBE                  HEVC_ASSIST_SCRATCH_Z

//???
#define HEVC_BE_DECODE_DATA        0xa0
#define HEVC_BE_DECODE_DATA_DONE   0xb0

#define EE_ASSIST_MBOX0_IRQ_REG    0x3f70
#define EE_ASSIST_MBOX0_CLR_REG    0x3f71
#define EE_ASSIST_MBOX0_MASK       0x3f72
#endif

#define RPM_BUF_SIZE (0x600 * 2)
#define LMEM_BUF_SIZE (0x600 * 2)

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

#define WORK_BUF_SPEC_NUM 6
static struct BuffInfo_s amvavs3_workbuff_spec[WORK_BUF_SPEC_NUM] = {
	{
		/* 8M bytes */
		.max_width = 1920,
		.max_height = 1088,
		.ipp = {
			/* IPP work space calculation :
				4096 * (Y+CbCr+Flags) = 12k, round to 16k */
			.buf_size = 0x1e00,
		},
#ifdef NEW_FRONT_BACK_CODE
		.ipp1 = {
			// IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
			.buf_size = 0x1e00,
		},
#endif
		.sao_abv = {
			.buf_size = 0,
		},
		.sao_vb = {
			.buf_size = 0,
		},
		.short_term_rps = {
			/* SHORT_TERM_RPS - Max 64 set, 16 entry every set,
				total 64x16x2 = 2048 bytes (0x800) */
			.buf_size = 0x800,
		},
		.rcs = {
			/* RCS STORE AREA - Max 32 RCS, each has 32 bytes,
				total 0x0400 bytes */
			.buf_size = 0x400,
		},
		.sps = {
			/* SPS STORE AREA - Max 16 SPS, each has 0x80 bytes,
			total 0x0800 bytes*/
			.buf_size = 0x800,
		},
		.pps = {
			/*PPS STORE AREA - Max 64 PPS, each has 0x80 bytes,
			total 0x2000 bytes*/
			.buf_size = 0x2000,
		},
		.sbac_top = {
			// DAALA TOP STORE AREA - 224 Bytes (use 256 Bytes for LPDDR4) per 128. Total 4096/128*256 = 0x2000
			.buf_size = 0x2000,
		},
		.sao_up = {
			/* SAO UP STORE AREA - Max 640(10240/16) LCU,
				each has 16 bytes total 0x2800 bytes */
			.buf_size = 0,
		},
		.swap_buf = {
			/* 256cyclex64bit = 2K bytes 0x800
				(only 144 cycles valid) */
			.buf_size = 0x800,
		},
		.swap_buf2 = {
			.buf_size = 0x800,
		},
		.scalelut = {
			/* support up to 32 SCALELUT 1024x32 =
				32Kbytes (0x8000) */
			.buf_size = 0,
		},
		.dblk_para = {
			/* DBLK -> Max 256(4096/16) LCU,
			each para 1024bytes(total:0x40000),
			data 1024bytes(total:0x40000)*/
			.buf_size = 0x3d00, //0x3c80,
		},
		.dblk_data = {
			.buf_size = 0x62800,
		},
		.dblk_data2 = {
			.buf_size = 0x62800,
		},
#ifdef AVS3_10B_MMU
		.mmu_vbh = {
			.buf_size = VBH_BUF_SIZE_1080P, /*2*16*(more than 2304)/4, 4K*/
		},
#if 0
		.cm_header = {
			/*add one for keeper.*/
			.buf_size = MMU_COMPRESS_HEADER_SIZE *
						(FRAME_BUFFERS + 1),
			/* 0x44000 = ((1088*2*1024*4)/32/4)*(32/8) */
		},
#endif
#endif
#ifdef AVS3_10B_MMU_DW
		.mmu_vbh_dw = {
			.buf_size = DW_VBH_BUF_SIZE_1080P, //2*16*2304/4, 4K
		},
#if 0
		.cm_header_dw = {
			.buf_size = MMU_COMPRESS_HEADER_SIZE_DW*17, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
		},
#endif
#endif
		.mpred_above = {
			.buf_size = 0x1e00, /* 2 * size of hevc*/
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {/* 1080p, 0x40000 per buffer */
			.buf_size = CO_MV_BUF_SIZE_1080P * FRAME_BUFFERS,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x600 * 2,
		}
	},
	{
		.max_width = 4096,
		.max_height = 2304,
		.ipp = {
			/* IPP work space calculation :
				4096 * (Y+CbCr+Flags) = 12k, round to 16k */
			.buf_size = 0x4000,
		},
#ifdef NEW_FRONT_BACK_CODE
		.ipp1 = {
			// IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
			.buf_size = 0x4000,
		},
#endif
		.sao_abv = {
			.buf_size = 0,
		},
		.sao_vb = {
			.buf_size = 0,
		},
		.short_term_rps = {
			/* SHORT_TERM_RPS - Max 64 set, 16 entry every set,
				total 64x16x2 = 2048 bytes (0x800) */
			.buf_size = 0x800,
		},
		.rcs = {
			/* RCS STORE AREA - Max 16 RCS, each has 32 bytes,
			total 0x0400 bytes */
			// RLP STORE AREA - Max 64 L0 + 64 L1 RLP, each has 32 bytes, total 0x1000 bytes
			.buf_size = 0x1000,
		},
		.sps = {
			/* SPS STORE AREA - Max 16 SPS, each has 0x80 bytes,
				total 0x0800 bytes */
			.buf_size = 0x800,
		},
		.pps = {
			/* PPS STORE AREA - Max 64 PPS, each has 0x80 bytes,
				total 0x2000 bytes */
			.buf_size = 0x2000,
		},
		.sbac_top = {
			// DAALA TOP STORE AREA - 224 Bytes (use 256 Bytes for LPDDR4) per 128. Total 4096/128*256 = 0x2000
			.buf_size = 0x2000,
		},
		.sao_up = {
			/* SAO UP STORE AREA - Max 640(10240/16) LCU,
				each has 16 bytes total 0x2800 bytes */
			.buf_size = 0,
		},
		.swap_buf = {
			/* 256cyclex64bit = 2K bytes 0x800
				(only 144 cycles valid) */
			.buf_size = 0x800,
		},
		.swap_buf2 = {
			.buf_size = 0x800,
		},
		.scalelut = {
			/* support up to 32 SCALELUT 1024x32 = 32Kbytes
				(0x8000) */
			.buf_size = 0,
		},
		.dblk_para  = { .buf_size = 0x40000, },
		.dblk_data  = { .buf_size = 0x80000, },
		.dblk_data2 = { .buf_size = 0x80000, },
#ifdef AVS3_10B_MMU
		.mmu_vbh = {
			.buf_size = VBH_BUF_SIZE_4K,/*2*16*(more than 2304)/4, 4K*/
		},
#if 0
		.cm_header = {
			/*add one for keeper.*/
			.buf_size = MMU_COMPRESS_HEADER_SIZE *
						(FRAME_BUFFERS + 1),
			/* 0x44000 = ((1088*2*1024*4)/32/4)*(32/8) */
		},
#endif
#endif
#ifdef AVS3_10B_MMU_DW
		.mmu_vbh_dw = {
			.buf_size = DW_VBH_BUF_SIZE_4K, //2*16*2304/4, 4K
		},
#if 0
		.cm_header_dw = {
			.buf_size = MMU_COMPRESS_HEADER_SIZE_DW*17, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
		},
#endif
#endif
		.mpred_above = {
			.buf_size = 0x8000, /* 2 * size of hevc*/
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {
			/* .buf_size = 0x100000*16,
			//4k2k , 0x100000 per buffer */
			/* 4096x2304 , 0x120000 per buffer */
			.buf_size = CO_MV_BUF_SIZE_4K * FRAME_BUFFERS,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x600 * 2,
		}
	},
	{
		.max_width = 4096 * 2,
		.max_height = 2304 * 2,
		.ipp = {
		/*IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k,
		round to 16k*/
			.buf_size = 0x4000 * 2,
		},
#ifdef NEW_FRONT_BACK_CODE
		.ipp1 = {
			// IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
			.buf_size = 0x4000 * 2,
		},
#endif
#ifdef USE_SIM_BUFSPEC
		.sao_abv = {
			.buf_size = 0x30000*2,
		},
			.sao_vb = {
			.buf_size = 0x30000*2,
		},
#else
		.sao_abv = {
			.buf_size = 0,
		},
		.sao_vb = {
			.buf_size = 0,
		},
#endif
		.short_term_rps = {
		/*SHORT_TERM_RPS - Max 64 set, 16 entry every set,
			total 64x16x2 = 2048 bytes (0x800)*/
			.buf_size = 0x800,
		},
		.rcs = {
		/*RCS STORE AREA - Max 16 RCS, each has 32 bytes,
		total 0x0400 bytes*/
			// RLP STORE AREA - Max 64 L0 + 64 L1 RLP, each has 32 bytes, total 0x1000 bytes
			.buf_size = 0x1000,
		},
		.sps = {
		/*SPS STORE AREA - Max 16 SPS, each has 0x80 bytes,
			total 0x0800 bytes*/
			.buf_size = 0x800,
		},
		.pps = {
		/*PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total
			0x2000 bytes*/
			.buf_size = 0x2000,
		},
		.sbac_top = {
			// DAALA TOP STORE AREA - 224 Bytes (use 256 Bytes for LPDDR4) per 128. Total 4096/128*256 = 0x2000
			.buf_size = 0x2000 * 2,
		},
#ifdef USE_SIM_BUFSPEC
		.sao_up = {
			// SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
			.buf_size = 0x2800*2,
		},
#else
		.sao_up = {
		/*SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes i
				total 0x2800 bytes*/
			.buf_size = 0,
		},
#endif
		.swap_buf = {
		/*256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)*/
			.buf_size = 0x800,
		},
		.swap_buf2 = {
			.buf_size = 0x800,
		},
#ifdef USE_SIM_BUFSPEC
		.scalelut = {
			// support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)
			.buf_size = 0x8000*2,
		},
#else
		.scalelut = {
		/*support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)*/
			.buf_size = 0,
		},
#endif
		.dblk_para  = { .buf_size = 0x40000*2, },
		.dblk_data  = { .buf_size = 0x80000*2, },
		.dblk_data2 = { .buf_size = 0x80000*2, },
#ifdef AVS3_10B_MMU
		.mmu_vbh = {
			.buf_size = VBH_BUF_SIZE_8K, /*2*16*2304/4, 4K*/
		},
#if 0
		.cm_header = {
			/*0x44000 = ((1088*2*1024*4)/32/4)*(32/8)*/
			.buf_size = MMU_COMPRESS_8K_HEADER_SIZE * 17,
		},
#endif
#endif
#ifdef AVS3_10B_MMU_DW
		.mmu_vbh_dw = {
			.buf_size = DW_VBH_BUF_SIZE_8K, //2*16*2304/4, 4K
		},
#if 0
		.cm_header_dw = {
			.buf_size = MMU_COMPRESS_HEADER_SIZE_DW*17, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
		},
#endif
#endif
		.mpred_above = {
			.buf_size = 0x8000*2,
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {
			/*4k2k , 0x100000 per buffer*/
			.buf_size = CO_MV_BUF_SIZE_8K * FRAME_BUFFERS,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x600 * 2,
		}
	},

	//large buf size for debugging only
	{
		.max_width = 4096 * 2,
		.max_height = 2304 * 2,
		.ipp = {
		/*IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k,
		round to 16k*/
			.buf_size = 0x4000 * 4,
		},
#ifdef NEW_FRONT_BACK_CODE
		.ipp1 = {
		// IPP work space calculation : 4096 * (Y+CbCr+Flags) = 12k, round to 16k
			.buf_size = 0x4000 * 4,
		},
#endif
#ifdef USE_SIM_BUFSPEC
		.sao_abv = {
			.buf_size = 0x30000*4,
		},
		.sao_vb = {
			.buf_size = 0x30000*4,
		},
#else
		.sao_abv = {
			.buf_size = 0,
		},
		.sao_vb = {
			.buf_size = 0,
		},
#endif
		.short_term_rps = {
		/*SHORT_TERM_RPS - Max 64 set, 16 entry every set,
			total 64x16x2 = 2048 bytes (0x800)*/
			.buf_size = 0x800*4
		},
		.rcs = {
		/*RCS STORE AREA - Max 16 RCS, each has 32 bytes,
		total 0x0400 bytes*/
		// RLP STORE AREA - Max 64 L0 + 64 L1 RLP, each has 32 bytes, total 0x1000 bytes
			.buf_size = 0x1000*4,
		},
		.sps = {
		/*SPS STORE AREA - Max 16 SPS, each has 0x80 bytes,
			total 0x0800 bytes*/
			.buf_size = 0x800*4,
		},
		.pps = {
		/*PPS STORE AREA - Max 64 PPS, each has 0x80 bytes, total
			0x2000 bytes*/
			.buf_size = 0x2000*2,
		},
		.sbac_top = {
			// DAALA TOP STORE AREA - 224 Bytes (use 256 Bytes for LPDDR4) per 128. Total 4096/128*256 = 0x2000
			.buf_size = 0x2000 * 4,
		},
#ifdef USE_SIM_BUFSPEC
		.sao_up = {
			// SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes total 0x2800 bytes
			.buf_size = 0x2800*4,
		},
#else
		.sao_up = {
		/*SAO UP STORE AREA - Max 640(10240/16) LCU, each has 16 bytes i
				total 0x2800 bytes*/
			.buf_size = 0,
		},
#endif
		.swap_buf = {
		/*256cyclex64bit = 2K bytes 0x800 (only 144 cycles valid)*/
			.buf_size = 0x800*4,
		},
		.swap_buf2 = {
			.buf_size = 0x800*4,
		},
#ifdef USE_SIM_BUFSPEC
		.scalelut = {
		// support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)
			.buf_size = 0x8000*2,
		},
#else
		.scalelut = {
		/*support up to 32 SCALELUT 1024x32 = 32Kbytes (0x8000)*/
			.buf_size = 0,
		},
#endif
		.dblk_para  = { .buf_size = 0x40000*4, },
		.dblk_data  = { .buf_size = 0x80000*4, },
		.dblk_data2 = { .buf_size = 0x80000*4, },
#ifdef AVS3_10B_MMU
		.mmu_vbh = {
			.buf_size = VBH_BUF_SIZE_8K*2, /*2*16*2304/4, 4K*/
		},
#if 0
		.cm_header = {
			/*0x44000 = ((1088*2*1024*4)/32/4)*(32/8)*/
			.buf_size = MMU_COMPRESS_8K_HEADER_SIZE * 17,
		},
#endif
#endif
#ifdef AVS3_10B_MMU_DW
		.mmu_vbh_dw = {
			.buf_size = DW_VBH_BUF_SIZE_8K*2, //2*16*2304/4, 4K
		},
#if 0
		.cm_header_dw = {
			.buf_size = MMU_COMPRESS_HEADER_SIZE_DW*17, // 0x44000 = ((1088*2*1024*4)/32/4)*(32/8)
		},
#endif
#endif
		.mpred_above = {
			.buf_size = 0x8000*4,
		},
#ifdef MV_USE_FIXED_BUF
		.mpred_mv = {
			/*4k2k , 0x100000 per buffer*/
			.buf_size = CO_MV_BUF_SIZE_8K * FRAME_BUFFERS,
		},
#endif
		.rpm = {
			.buf_size = RPM_BUF_SIZE,
		},
		.lmem = {
			.buf_size = 0x600 * 2,
		}
	}

};

#define IS_8K_SIZE(w, h)  (((w) * (h)) > MAX_SIZE_4K)
#define IS_4K_SIZE(w, h)  (((w) * (h)) > (1920*1088))

static u32 get_mv_mem_unit(int lcu_size_log2)
{
	u32 mv_mem_unit;
	mv_mem_unit = lcu_size_log2 == 7 ? 512 : lcu_size_log2 == 6 ? 128 : 32;
	return mv_mem_unit;
}

#ifndef MV_USE_FIXED_BUF
static uint32_t get_mv_buf_size(struct AVS3Decoder_s *dec, int width, int height) {
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	uint32_t size;
	int w = ALIGN(width, 64);
	int h = ALIGN(height, 64);
	if (mv_buf_dynamic_alloc == 1) {
		int mv_mem_unit = get_mv_mem_unit(avs3_dec->lcu_size_log2);
		int32_t pic_width = avs3_dec->img.width;
		int32_t pic_height = avs3_dec->img.height;
		int32_t lcu_size = 1 << avs3_dec->lcu_size_log2;
		int32_t pic_width_lcu  = (pic_width % lcu_size) ? pic_width / lcu_size  + 1 : pic_width / lcu_size;
		int32_t pic_height_lcu = (pic_height % lcu_size) ? pic_height / lcu_size + 1 : pic_height / lcu_size;
		int32_t lcu_total = pic_width_lcu*pic_height_lcu;
		int new_size =  lcu_total * mv_mem_unit;
		size = (new_size + 0xffff) & (~0xffff);
	} else {
		if (IS_8K_SIZE(w, h))
			size = CO_MV_BUF_SIZE_8K;
		else if (IS_4K_SIZE(w, h))
			size = CO_MV_BUF_SIZE_4K;
		else
			size = CO_MV_BUF_SIZE_1080P;
	}
	return size;
}

static void dealloc_mv_bufs(struct AVS3Decoder_s *dec)
{
	int i;
	for (i = 0; i < FRAME_BUFFERS; i++) {
		if (dec->m_mv_BUF[i].start_adr) {
			avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
				"dealloc mv buf(%d) adr 0x%p size 0x%x used_flag %d\n",
				i, dec->m_mv_BUF[i].start_adr,
				dec->m_mv_BUF[i].size,
				dec->m_mv_BUF[i].used_flag);
			decoder_bmmu_box_free_idx(dec->bmmu_box, MV_BUFFER_IDX(i));
			dec->m_mv_BUF[i].start_adr = 0;
			dec->m_mv_BUF[i].size = 0;
			dec->m_mv_BUF[i].used_flag = 0;
			dec->m_mv_BUF[i].used_pic_index = -1;
		}
		dec->avs3_dec.pic_pool[i].buf_cfg.mv_buf_index = -1;
	}
}

static int alloc_mv_buf(struct AVS3Decoder_s *dec, int i)
{
	int ret = 0;

	if (decoder_bmmu_box_alloc_buf_phy
		(dec->bmmu_box,
		MV_BUFFER_IDX(i), dec->mv_buf_size,
		DRIVER_NAME,
		&dec->m_mv_BUF[i].start_adr) < 0) {
		dec->m_mv_BUF[i].start_adr = 0;
		ret = -1;
	} else {
		dec->m_mv_BUF[i].size = dec->mv_buf_size;
		dec->m_mv_BUF[i].used_flag = 0;
		ret = 0;
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"MV Buffer %d: start_adr %p size %x\n",
			i,
			(void *)dec->m_mv_BUF[i].start_adr,
			dec->m_mv_BUF[i].size);
		if (!vdec_secure(hw_to_vdec(dec)) && (dec->m_mv_BUF[i].start_adr)) {
			codec_mm_memset(dec->m_mv_BUF[i].start_adr, 0, dec->m_mv_BUF[i].size);
		}
		dec->m_mv_BUF[i].used_flag = 0;
		dec->m_mv_BUF[i].used_pic_index = -1;
	}
	return ret;
}

static void put_mv_buf(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic)
{
	int i = pic->mv_buf_index;
	if (i < 0 || i >= FRAME_BUFFERS) {
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s: index %d beyond range\n", __func__, i);
		return;
	}

	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"%s(%d): used_flag(%d)\n",
		__func__, i, dec->m_mv_BUF[i].used_flag);

	if (dec->m_mv_BUF[i].start_adr &&
		dec->m_mv_BUF[i].used_flag) {
		dec->m_mv_BUF[i].used_flag = 0;
		dec->m_mv_BUF[i].used_pic_index = -1;
	}
	pic->mv_buf_index = -1;
}

static int get_mv_buf(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic)
{
	int i;
	int ret = -1;
	int new_size;

	new_size = get_mv_buf_size(dec, pic->width, pic->height);

	if (mv_buf_dynamic_alloc) {
		dec->mv_buf_size = new_size;
	} else {
		if (new_size != dec->mv_buf_size) {
			dealloc_mv_bufs(dec);
			dec->mv_buf_size = new_size;
		}
		for (i = 0; i < FRAME_BUFFERS; i++) {
			if (dec->m_mv_BUF[i].start_adr &&
				dec->m_mv_BUF[i].used_flag == 0) {
				dec->m_mv_BUF[i].used_flag = 1;
				ret = i;
				break;
			}
		}
	}

	if (pic->mv_buf_index != -1) {
		avs3_print(dec, AVS3_DBG_BUFMGR, "%s : warning, mv buff:%d hasn't been released\n",
			__func__, pic->mv_buf_index);
		put_mv_buf(dec, pic);
	}

	if (ret < 0) {
		for (i = 0; i < FRAME_BUFFERS; i++) {
			if (dec->m_mv_BUF[i].start_adr == 0) {
				if (alloc_mv_buf(dec, i) >= 0) {
					dec->m_mv_BUF[i].used_flag = 1;
					ret = i;
				}
				break;
			}
		}
	}

	if (ret >= 0) {
		pic->mv_buf_index = ret;
		pic->mv_size = dec->m_mv_BUF[ret].size;
		dec->m_mv_BUF[ret].used_pic_index = pic->index;
		pic->mpred_mv_wr_start_addr =
			(dec->m_mv_BUF[ret].start_adr + 0xffff) & (~0xffff);
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s => %d (0x%x) size 0x%x\n",
			__func__, ret,
			pic->mpred_mv_wr_start_addr,
			pic->mv_size);
	} else {
		avs3_print(dec, 0, "%s: Error, mv buf is not enough\n", __func__);
	}
	return ret;
}
#endif

static void put_un_used_mv_bufs(struct AVS3Decoder_s *dec)
{
#ifndef MV_USE_FIXED_BUF
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int ii;
	for (ii = 0; ii < avs3_dec->max_pb_size; ii++) {
		if (avs3_dec->pic_pool[ii].is_ref == 0 &&
			avs3_dec->pic_pool[ii].buf_cfg.backend_ref == 0 &&
			avs3_dec->pic_pool[ii].buf_cfg.mv_buf_index >= 0)
			put_mv_buf(dec, &avs3_dec->pic_pool[ii].buf_cfg);
	}
#endif
}

static void config_hevc_irq_num(struct AVS3Decoder_s *dec)
{
#ifdef NEW_FB_CODE
	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5 ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3X) {
		dec->ASSIST_MBOX0_IRQ_REG = EE_ASSIST_MBOX0_IRQ_REG;
		dec->ASSIST_MBOX0_CLR_REG = EE_ASSIST_MBOX0_CLR_REG;
		dec->ASSIST_MBOX0_MASK    = EE_ASSIST_MBOX0_MASK;
		dec->backend_ASSIST_MBOX0_IRQ_REG = HEVC_ASSIST_MBOX0_IRQ_REG;
		dec->backend_ASSIST_MBOX0_CLR_REG = HEVC_ASSIST_MBOX0_CLR_REG;
		dec->backend_ASSIST_MBOX0_MASK    = HEVC_ASSIST_MBOX0_MASK;
	} else {
		dec->ASSIST_MBOX0_IRQ_REG = HEVC_ASSIST_MBOX0_IRQ_REG;
		dec->ASSIST_MBOX0_CLR_REG = HEVC_ASSIST_MBOX0_CLR_REG;
		dec->ASSIST_MBOX0_MASK    = HEVC_ASSIST_MBOX0_MASK;
		dec->backend_ASSIST_MBOX0_IRQ_REG = EE_ASSIST_MBOX0_IRQ_REG;
		dec->backend_ASSIST_MBOX0_CLR_REG = EE_ASSIST_MBOX0_CLR_REG;
		dec->backend_ASSIST_MBOX0_MASK    = EE_ASSIST_MBOX0_MASK;
	}
#else
	dec->ASSIST_MBOX0_IRQ_REG = HEVC_ASSIST_MBOX0_IRQ_REG;
	dec->ASSIST_MBOX0_CLR_REG = HEVC_ASSIST_MBOX0_CLR_REG;
	dec->ASSIST_MBOX0_MASK    = HEVC_ASSIST_MBOX0_MASK;
#endif
}

#ifdef NEW_FB_CODE
#include "avs3_fb_hw.c"

void pic_backend_ref_operation(struct AVS3Decoder_s *dec, avs3_frame_t *pic, bool add_flag)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	avs3_frame_t *ref_pic = NULL;
	int i = 0;

	mutex_lock(&dec->fb_mutex);
	for (i = 0; i < pic->list0_num_refp; i++) {
		ref_pic = &avs3_dec->pic_pool[pic->list0_index[i]].buf_cfg;
		if (add_flag) {
			ref_pic->backend_ref++;
		} else {
			ref_pic->backend_ref--;
			if (ref_pic->backend_ref < 0) {
				ref_pic->backend_ref = 0;
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "%s:L0 ref_pic %d backend_ref error\n",
					__func__, pic->list0_index[i]);
			}
		}
	}

	for (i = 0; i < pic->list1_num_refp; i++) {
		ref_pic = &avs3_dec->pic_pool[pic->list1_index[i]].buf_cfg;
		if (add_flag) {
			ref_pic->backend_ref++;
		} else {
			ref_pic->backend_ref--;
			if (ref_pic->backend_ref < 0) {
				ref_pic->backend_ref = 0;
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "%s:L1 ref_pic %d backend_ref error\n",
				__func__, pic->list1_index[i]);
			}
		}
	}

	if (add_flag) {
		pic->backend_ref = 1;
		pic->back_done_mark = 0;
	} else {
		pic->backend_ref--;
		if (pic->backend_ref < 0) {
			pic->backend_ref = 0;
			avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s:pic(%px) backend_ref error\n",
				__func__, pic);
		}
		pic->back_done_mark = 1;
	}

	mutex_unlock(&dec->fb_mutex);
}

int find_near_pic_index(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	avs3_frame_t *cur_pic = avs3_dec->cur_pic;
	int i = 0;
	u32 diff = 0xffffffff;
	int index = -1;
	struct afbc_buf *afbc_buf = NULL;

	for (i = 0; i < BUF_FBC_NUM_MAX; i++) {
		afbc_buf = &dec->afbc_buf_table[i];

		if (((afbc_buf->fb == 0) && (afbc_buf->used == 0)) ||
			(cur_pic->poc == afbc_buf->POC))
			continue;

		if (abs(cur_pic->poc - afbc_buf->POC) < diff) {
			diff = abs(cur_pic->poc - afbc_buf->POC);
			index = i;
		}
	}

	for (i = 0; i < BUF_FBC_NUM_MAX; i++) {
		afbc_buf = &dec->afbc_buf_table[i];

		if (((afbc_buf->fb == 0) && (afbc_buf->used == 0)))
			continue;

		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
			"%s:i %d afbc_buf->POC %d\n", __func__, i, afbc_buf->POC);
	}

	return index;
}

static int check_pic_decoded_lcu(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic)
{
	int decoder_lcu = dec->avs3_dec.lcu_total;

	if (pic->decoded_lcu < (decoder_lcu * (100 - dec->lcu_percentage_threshold) / 100)) {
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
			"%s:decoded_lcu %d drop flag is true\n", __func__, pic->decoded_lcu);
		return 1;
	}

	return 0;
}

/*simulation code: if (dec_status == HEVC_DECPIC_DATA_DONE) {*/
static int front_decpic_done_update(struct AVS3Decoder_s *dec, uint8_t reset_flag)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	avs3_frame_t *cur_pic = avs3_dec->cur_pic;

	if ((dec->error_handle_policy & 0x4) && cur_pic->error_mark)
		return 0;

	if (dec->lcu_percentage_threshold) {
		cur_pic->drop_flag = check_pic_decoded_lcu(dec, cur_pic);
		if (cur_pic->drop_flag) {
			return 0;
		}
	}

	if (debug & AVS3_DBG_PRINT_PIC_LIST) {
		print_pic_pool(avs3_dec, "before inc backend_ref");
	}

	pic_backend_ref_operation(dec, cur_pic, 1);

	if (debug & AVS3_DBG_PRINT_PIC_LIST)
		print_pic_pool(avs3_dec, "after inc backend_ref");

	if ((!(dec->error_handle_policy & 0x4))
		&& (dec->mmu_enable)
		&& is_mmu_copy_enable()
		&& (dec->mmu_copy_disable == false)) {
		if (cur_pic->decoded_lcu != dec->avs3_dec.lcu_total) {
			int index = find_near_pic_index(dec);
			struct afbc_buf *afbc_buf = NULL;

			if (index != -1)
				afbc_buf = &dec->afbc_buf_table[index];

			if (afbc_buf != NULL) {
				struct aml_buf *aml_buf = (struct aml_buf *)afbc_buf->fb;

				cur_pic->need_mmu_copy = 1;
				cur_pic->mmu_copy_header_adr = aml_buf->fbc->haddr;

				avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
					"CUR_POC(%d) need use mmu copy POC(%d) index %d\n",
					cur_pic->poc, afbc_buf->POC, index);
			}
		}
	}

	if (dec->front_back_mode == 1) {
		if (fbdebug_flag & 0x70000000) {
			u8 cmd = (fbdebug_flag >> 28) & 0x7;
			u32 dump_c = (fbdebug_flag >> 16) & 0xfff;
			if ((cmd == 3) ||
				(cmd == 1 && dump_c == avs3_dec->frontend_decoded_count) ||
				(cmd == 2 && avs3_dec->frontend_decoded_count < dump_c))
				dump_loop_buffer(dec, avs3_dec->frontend_decoded_count, cmd ==1 || cmd == 2);
		}

		if (fbdebug_flag & 0x4) {
			copy_loopbufs_ptr(&avs3_dec->fr, &avs3_dec->init_fr);
			print_loopbufs_ptr(dec, "fr", &avs3_dec->fr);
		} else {
			copy_loopbufs_ptr(&avs3_dec->p_fr, &avs3_dec->fr);
			read_bufstate_front(avs3_dec);
			avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
				"update fr from loop buf register\n");

			print_loopbufs_ptr2(dec, "fr", &avs3_dec->p_fr, &avs3_dec->fr);
		}

		WRITE_VREG(HEVC_ASSIST_FB_PIC_CLR, 1);

		//WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_DEC_IDLE);
#if 0 //def RESET_FRONT_PER_PICTURE
		if (reset_flag) {
			/*not multi pictures in one packe*/
			amhevc_stop_f();
			//save_stream_context(dec->work_space_buf->swap_buf.buf_start);
		}
#endif
	} else {
		if (reset_flag) /*not multi pictures in one packe*/
			amhevc_stop();
	}

	avs3_dec->frontend_decoded_count++;
	avs3_dec->next_be_decode_pic[avs3_dec->fb_wr_pos] = avs3_dec->cur_pic;

	mutex_lock(&dec->fb_mutex);
	avs3_dec->fb_wr_pos++;
	if (avs3_dec->fb_wr_pos >= dec->fb_ifbuf_num)
		avs3_dec->fb_wr_pos = 0;

	if (avs3_dec->fb_wr_pos == avs3_dec->fb_rd_pos) {
		avs3_dec->wait_working_buf = 1;
	}
	mutex_unlock(&dec->fb_mutex);

	avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
		"fb_wr_pos %d, fb_rd_pos %d, wait_working_buf %d\n", avs3_dec->fb_wr_pos, avs3_dec->fb_rd_pos, avs3_dec->wait_working_buf);

	return 0;
}

#endif

/*Losless compression body buffer size 4K per 64x32 (jt)*/
static int  compute_losless_comp_body_size(struct AVS3Decoder_s *dec,
	int width, int height,
	uint8_t is_bit_depth_10)
{
	int     width_x64;
	int     height_x32;
	int     bsize;
	width_x64 = width + 63;
	width_x64 >>= 6;
	height_x32 = height + 31;
	height_x32 >>= 5;
		bsize = (is_bit_depth_10 ? 4096 : 3200)
		* width_x64 * height_x32;

	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"%s(%d,%d,%d)=>%d\n",
		__func__, width, height,
		is_bit_depth_10, bsize);

	return  bsize;
}

/* Losless compression header buffer size 32bytes per 128x64 (jt)*/
static  int  compute_losless_comp_header_size(struct AVS3Decoder_s *dec,
	int width, int height)
{
	int     width_x128;
	int     height_x64;
	int     hsize;
	width_x128 = width + 127;
	width_x128 >>= 7;
	height_x64 = height + 63;
	height_x64 >>= 6;

	hsize = 32 * width_x128 * height_x64;
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"%s(%d,%d)=>%d\n",
		__func__, width, height,
		hsize);

	return  hsize;
}

static void init_buff_spec(struct AVS3Decoder_s *dec,
	struct BuffInfo_s *buf_spec)
{
	void *mem_start_virt;
	buf_spec->ipp.buf_start =
		WORKBUF_ALIGN(buf_spec->start_adr);
#ifdef NEW_FRONT_BACK_CODE
	buf_spec->ipp1.buf_start =
		WORKBUF_ALIGN(buf_spec->ipp.buf_start + buf_spec->ipp.buf_size);
	buf_spec->sao_abv.buf_start =
		WORKBUF_ALIGN(buf_spec->ipp1.buf_start + buf_spec->ipp1.buf_size);
#else
	buf_spec->sao_abv.buf_start =
		WORKBUF_ALIGN(buf_spec->ipp.buf_start + buf_spec->ipp.buf_size);
#endif
	buf_spec->sao_vb.buf_start =
		WORKBUF_ALIGN(buf_spec->sao_abv.buf_start + buf_spec->sao_abv.buf_size);
	buf_spec->short_term_rps.buf_start =
		WORKBUF_ALIGN(buf_spec->sao_vb.buf_start + buf_spec->sao_vb.buf_size);
	buf_spec->rcs.buf_start =
		WORKBUF_ALIGN(buf_spec->short_term_rps.buf_start + buf_spec->short_term_rps.buf_size);
	buf_spec->sps.buf_start =
		WORKBUF_ALIGN(buf_spec->rcs.buf_start + buf_spec->rcs.buf_size);
	buf_spec->pps.buf_start =
		WORKBUF_ALIGN(buf_spec->sps.buf_start + buf_spec->sps.buf_size);
	buf_spec->sbac_top.buf_start =
		WORKBUF_ALIGN(buf_spec->pps.buf_start + buf_spec->pps.buf_size);
	buf_spec->sao_up.buf_start =
		WORKBUF_ALIGN(buf_spec->sbac_top.buf_start + buf_spec->sbac_top.buf_size);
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
	buf_spec->dblk_data2.buf_start =
		WORKBUF_ALIGN(buf_spec->dblk_data.buf_start + buf_spec->dblk_data.buf_size);
#ifdef AVS3_10B_MMU
	buf_spec->mmu_vbh.buf_start  =
		WORKBUF_ALIGN(buf_spec->dblk_data2.buf_start + buf_spec->dblk_data2.buf_size);
	#ifdef AVS3_10B_MMU_DW
	buf_spec->mmu_vbh_dw.buf_start =
		WORKBUF_ALIGN(buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size);
	buf_spec->mpred_above.buf_start =
		WORKBUF_ALIGN(buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size);
	#else
	buf_spec->mpred_above.buf_start =
		WORKBUF_ALIGN(buf_spec->mmu_vbh.buf_start + buf_spec->mmu_vbh.buf_size);
	#endif
#else /* AVS3_10B_MMU */
	#ifdef AVS3_10B_MMU_DW
	buf_spec->mmu_vbh_dw.buf_start =
		WORKBUF_ALIGN(buf_spec->dblk_data2.buf_start + buf_spec->dblk_data2.buf_size);
	buf_spec->mpred_above.buf_start =
		WORKBUF_ALIGN(buf_spec->mmu_vbh_dw.buf_start + buf_spec->mmu_vbh_dw.buf_size);
	#else
	buf_spec->mpred_above.buf_start =
		WORKBUF_ALIGN(buf_spec->dblk_data2.buf_start + buf_spec->dblk_data2.buf_size);
	#endif
#endif /* AVS3_10B_MMU */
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
	buf_spec->end_adr =
		WORKBUF_ALIGN(buf_spec->lmem.buf_start + buf_spec->lmem.buf_size);

	if (dec) {
		if (!vdec_secure(hw_to_vdec(dec))) {
			mem_start_virt =
				codec_mm_phys_to_virt(buf_spec->dblk_para.buf_start);
			if (mem_start_virt) {
				memset(mem_start_virt, 0, buf_spec->dblk_para.buf_size);
				codec_mm_dma_flush(mem_start_virt,
					buf_spec->dblk_para.buf_size,
					DMA_TO_DEVICE);
			} else {
				/*not virt for tvp playing,
				may need clear on ucode.*/
				avs3_err(dec, 0, "mem_start_virt failed\n");
			}
		}

		if (debug) {
			avs3_print(dec, 0, "%s workspace (%lx %lx) size = %lx\n", __func__,
				   buf_spec->start_adr, buf_spec->end_adr,
				   buf_spec->end_adr - buf_spec->start_adr);
		}
		if (debug) {
			avs3_print(dec, 0, "ipp.buf_start             :%lx\n",
				   buf_spec->ipp.buf_start);
#ifdef NEW_FRONT_BACK_CODE
			avs3_print(dec, 0, "ipp1.buf_start             :%lx\n",
				   buf_spec->ipp1.buf_start);
#endif
			avs3_print(dec, 0, "sao_abv.buf_start          :%lx\n",
				   buf_spec->sao_abv.buf_start);
			avs3_print(dec, 0, "sao_vb.buf_start          :%lx\n",
				   buf_spec->sao_vb.buf_start);
			avs3_print(dec, 0, "short_term_rps.buf_start  :%lx\n",
				   buf_spec->short_term_rps.buf_start);
			avs3_print(dec, 0, "rcs.buf_start             :%lx\n",
				   buf_spec->rcs.buf_start);
			avs3_print(dec, 0, "sps.buf_start             :%lx\n",
				   buf_spec->sps.buf_start);
			avs3_print(dec, 0, "pps.buf_start             :%lx\n",
				   buf_spec->pps.buf_start);
			avs3_print(dec, 0, "sao_up.buf_start          :%lx\n",
				   buf_spec->sao_up.buf_start);
			avs3_print(dec, 0, "swap_buf.buf_start        :%lx\n",
				   buf_spec->swap_buf.buf_start);
			avs3_print(dec, 0, "swap_buf2.buf_start       :%lx\n",
				   buf_spec->swap_buf2.buf_start);
			avs3_print(dec, 0, "scalelut.buf_start        :%lx\n",
				   buf_spec->scalelut.buf_start);
			avs3_print(dec, 0, "dblk_para.buf_start       :%lx\n",
				   buf_spec->dblk_para.buf_start);
			avs3_print(dec, 0, "dblk_data.buf_start       :%lx\n",
				   buf_spec->dblk_data.buf_start);
			avs3_print(dec, 0, "dblk_data2.buf_start       :%lx\n",
				   buf_spec->dblk_data2.buf_start);
	#ifdef AVS3_10B_MMU
			avs3_print(dec, 0, "mmu_vbh.buf_start     :%lx\n",
				buf_spec->mmu_vbh.buf_start);
	#endif
	#ifdef AVS3_10B_MMU_DW
			avs3_print(dec, 0, "mmu_vbh_dw.buf_start     :%lx\n",
				buf_spec->mmu_vbh_dw.buf_start);
	#endif
			avs3_print(dec, 0, "mpred_above.buf_start     :%lx\n",
				   buf_spec->mpred_above.buf_start);
#ifdef MV_USE_FIXED_BUF
			avs3_print(dec, 0, "mpred_mv.buf_start        :%lx\n",
				   buf_spec->mpred_mv.buf_start);
#endif
			if ((debug & AVS3_DBG_SEND_PARAM_WITH_REG) == 0) {
				avs3_print(dec, 0, "rpm.buf_start             :%lx\n",
					   buf_spec->rpm.buf_start);
			}
		}
	}

}

static void uninit_mmu_buffers(struct AVS3Decoder_s *dec)
{
#ifndef MV_USE_FIXED_BUF
	dealloc_mv_bufs(dec);
#endif
#ifdef AVS3_10B_MMU_DW
	if (dec->dw_mmu_enable && dec->dw_mmu_box) {
		decoder_mmu_box_free(dec->dw_mmu_box);
		dec->dw_mmu_box = NULL;
	}
#endif
	if (dec->mmu_box)
		decoder_mmu_box_free(dec->mmu_box);
	dec->mmu_box = NULL;
#ifdef NEW_FB_CODE
	if (dec->front_back_mode) {
		if (dec->mmu_box_1)
			decoder_mmu_box_free(dec->mmu_box_1);
		dec->mmu_box_1 = NULL;
		if (dec->dw_mmu_enable && dec->dw_mmu_box_1) {
			decoder_mmu_box_free(dec->dw_mmu_box_1);
			dec->dw_mmu_box_1 = NULL;
		}
	}
	if (dec->front_back_mode) {
		uninit_fb_bufstate(dec);
	}
#endif
	if (dec->bmmu_box)
		decoder_bmmu_box_free(dec->bmmu_box);
	dec->bmmu_box = NULL;
}

static void init_pic_list(struct AVS3Decoder_s *dec)
{
	int i;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct avs3_frame_s *pic;
	dec->frame_height = avs3_dec->img.height;
	dec->frame_width = avs3_dec->img.width;

	for (i = 0; i < avs3_dec->max_pb_size; i++) {
		pic = &avs3_dec->pic_pool[i].buf_cfg;
		pic->index = i;
		pic->double_write_mode = get_double_write_mode(dec);
		pic->width = avs3_dec->img.width;
		pic->height = avs3_dec->img.height;
	}
	avs3_print(dec, AVS3_DBG_BUFMGR,
		"%s ok, max_pb_size = %d\n", __func__, avs3_dec->max_pb_size);
	dec->pic_list_init_flag = 1;
}

static void init_pic_list_hw(struct AVS3Decoder_s *dec)
{
	int i;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct avs3_frame_s *pic;
	/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x0);*/
#if 0
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
		(0x1 << 1) | (0x1 << 2));

#ifdef DUAL_CORE_64
	WRITE_VREG(HEVC2_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
		(0x1 << 1) | (0x1 << 2));
#endif
#endif
	for (i = 0; i < avs3_dec->max_pb_size; i++) {
		pic = &avs3_dec->pic_pool[i].buf_cfg;
		if (pic->index < 0)
			break;
#ifdef AVS3_10B_MMU
	/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CMD_ADDR,
		pic->header_adr
		| (pic->mc_canvas_y << 8)|0x1);*/
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
			(0x1 << 1) | (pic->index << 8));

#ifdef DUAL_CORE_64
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_GXLX2)
		WRITE_VREG(HEVC2_MPP_ANC2AXI_TBL_CONF_ADDR,
			(0x1 << 1) | (pic->index << 8));
	else
		WRITE_VREG(HEVC2_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
			(0x1 << 1) | (pic->index << 8));
#endif
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA, pic->header_adr >> 5);
#else
	/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CMD_ADDR,
		pic->mc_y_adr
		| (pic->mc_canvas_y << 8) | 0x1);*/
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA, pic->mc_y_adr >> 5);
#endif
#ifndef LOSLESS_COMPRESS_MODE
	/*WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CMD_ADDR,
		pic->mc_u_v_adr
		| (pic->mc_canvas_u_v << 8)| 0x1);*/
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA, pic->mc_u_v_adr >> 5);
#endif
#ifdef DUAL_CORE_64
#ifdef AVS3_10B_MMU
	WRITE_VREG(HEVC2_HEVCD_MPP_ANC2AXI_TBL_DATA,
		pic->header_adr >> 5);
#else
	WRITE_VREG(HEVC2_HEVCD_MPP_ANC2AXI_TBL_DATA,
		pic->mc_y_adr >> 5);
#endif
#ifndef LOSLESS_COMPRESS_MODE
	WRITE_VREG(HEVC2_HEVCD_MPP_ANC2AXI_TBL_DATA,
		pic->mc_u_v_adr >> 5);
#endif
/*DUAL_CORE_64*/
#endif
	}
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);
#ifdef DUAL_CORE_64
	WRITE_VREG(HEVC2_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);
#endif
	/*Zero out canvas registers in IPP -- avoid simulation X*/
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0 << 1) | 1);
	for (i = 0; i < 32; i++) {
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR, 0);
#ifdef DUAL_CORE_64
		WRITE_VREG(HEVC2_HEVCD_MPP_ANC_CANVAS_DATA_ADDR, 0);
#endif
	}
}

static int vdec_parms_setup_and_sanity_check(struct AVS3Decoder_s *dec)
{
	/* Collect and check configurations before playback. */

	dec->endian = is_p010_mode(dec) ?
		HEVC_CONFIG_P010_LE :
		HEVC_CONFIG_LITTLE_ENDIAN;

	return 0;
}

static int calc_luc_quantity(int lcu_size, u32 w, u32 h)
{
	int pic_width_64 = (w + 63) & (~0x3f);
	int pic_height_32 = (h + 31) & (~0x1f);
	int pic_width_lcu  = (pic_width_64 % lcu_size) ?
		pic_width_64 / lcu_size  + 1 : pic_width_64 / lcu_size;
	int pic_height_lcu = (pic_height_32 % lcu_size) ?
		pic_height_32 / lcu_size + 1 : pic_height_32 / lcu_size;

	return pic_width_lcu * pic_height_lcu;
}

static void avs3_put_video_frame(void *vdec_ctx, struct vframe_s *vf)
{
	vavs3_vf_put(vf, vdec_ctx);
}

static void avs3_get_video_frame(void *vdec_ctx, struct vframe_s *vf)
{
	memcpy(vf, vavs3_vf_get(vdec_ctx), sizeof(struct vframe_s));
}

static struct task_ops_s task_dec_ops = {
	.type		= TASK_TYPE_DEC,
	.get_vframe	= avs3_get_video_frame,
	.put_vframe	= avs3_put_video_frame,
};

static int v4l_alloc_and_config_pic(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic)
{
	int i = pic->index;
	int dw_mode = get_double_write_mode(dec);
	int tw_mode = get_triple_write_mode(dec);
	int lcu_total = calc_luc_quantity(1 << dec->avs3_dec.lcu_size_log2, dec->frame_width, dec->frame_height);
	struct aml_buf *aml_buf = dec->aml_buf;

	if (!aml_buf) {
		avs3_print(dec, 0, "[ERR]aml_buf is NULL!\n");
		return -1;
	}

#ifdef AVS3_10B_MMU
	if (dec->mmu_enable) {
		dec->m_BUF[i].header_addr = aml_buf->fbc->haddr;
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE, "MMU header_adr %d: %ld\n",
			i, dec->m_BUF[i].header_addr);
	}
#endif

	dec->m_BUF[i].v4l_ref_buf_addr = (ulong)aml_buf;
	pic->cma_alloc_addr = aml_buf->planes[0].addr;

	if (dec->mmu_enable &&
		(!dec->afbc_buf_table[aml_buf->fbc->index].used)) {
		dec->afbc_buf_table[aml_buf->fbc->index].fb = dec->m_BUF[i].v4l_ref_buf_addr;
		dec->afbc_buf_table[aml_buf->fbc->index].used = 1;

		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"%s afbc_index %d, i: %d, fb 0x%lx\n",
			__func__, aml_buf->fbc->index, i,
			dec->afbc_buf_table[aml_buf->fbc->index].fb);
	}

	if (aml_buf->num_planes == 1) {
		if (dw_mode) {
			dec->m_BUF[i].start_adr = aml_buf->planes[0].addr;
			dec->m_BUF[i].luma_size = aml_buf->planes[0].offset;
			dec->m_BUF[i].size = aml_buf->planes[0].length;
			aml_buf->planes[0].bytes_used = aml_buf->planes[0].length;
			pic->dw_y_adr = dec->m_BUF[i].start_adr;
			pic->dw_u_v_adr = pic->dw_y_adr + dec->m_BUF[i].luma_size;
			pic->luma_size = aml_buf->planes[0].offset;
			pic->chroma_size = aml_buf->planes[0].length - aml_buf->planes[0].offset;
		}
		if (tw_mode) {
			dec->m_BUF[i].start_adr_tw = aml_buf->planes_tw[0].addr;
			dec->m_BUF[i].luma_size_tw = aml_buf->planes_tw[0].offset;
			dec->m_BUF[i].size_tw = aml_buf->planes_tw[0].length;
			aml_buf->planes_tw[0].bytes_used = aml_buf->planes_tw[0].length;
			pic->tw_y_adr = dec->m_BUF[i].start_adr_tw;
			pic->tw_u_v_adr = pic->tw_y_adr + dec->m_BUF[i].luma_size_tw;
			pic->luma_size_tw = aml_buf->planes_tw[0].offset;
			pic->chroma_size_tw = aml_buf->planes_tw[0].length - aml_buf->planes_tw[0].offset;

			pic->cma_alloc_addr = aml_buf->planes_tw[0].addr;
		}
	} else if (aml_buf->num_planes == 2) {
		if (dw_mode) {
			dec->m_BUF[i].start_adr = aml_buf->planes[0].addr;
			dec->m_BUF[i].size = aml_buf->planes[0].length;
			dec->m_BUF[i].chroma_addr = aml_buf->planes[1].addr;
			dec->m_BUF[i].chroma_size = aml_buf->planes[1].length;
			aml_buf->planes[0].bytes_used = aml_buf->planes[0].length;
			aml_buf->planes[1].bytes_used = aml_buf->planes[1].length;
			pic->dw_y_adr = dec->m_BUF[i].start_adr;
			pic->dw_u_v_adr = dec->m_BUF[i].chroma_addr;
			pic->luma_size = aml_buf->planes[0].length;
			pic->chroma_size = aml_buf->planes[1].length;
		}
		/* Triple write buffer configure. */
		if (tw_mode) {
			dec->m_BUF[i].start_adr_tw = aml_buf->planes_tw[0].addr;
			dec->m_BUF[i].luma_size_tw = aml_buf->planes_tw[0].length;
			dec->m_BUF[i].chroma_addr_tw = aml_buf->planes_tw[1].addr;
			dec->m_BUF[i].chroma_size_tw = aml_buf->planes_tw[1].length;
			dec->m_BUF[i].size_tw = aml_buf->planes_tw[0].length + aml_buf->planes_tw[1].length;
			aml_buf->planes_tw[0].bytes_used = aml_buf->planes_tw[0].length;
			aml_buf->planes_tw[1].bytes_used = aml_buf->planes_tw[1].length;
			pic->tw_y_adr = dec->m_BUF[i].start_adr_tw;
			pic->tw_u_v_adr = dec->m_BUF[i].chroma_addr_tw;
			pic->luma_size_tw = aml_buf->planes_tw[0].length;
			pic->chroma_size_tw = aml_buf->planes_tw[1].length;

			pic->cma_alloc_addr = aml_buf->planes_tw[0].addr;
		}
	}

#ifdef AVS3_10B_MMU
	pic->header_adr = dec->m_BUF[i].header_addr;
#endif

	pic->BUF_index		= i;
	pic->lcu_total		= lcu_total;
	pic->mc_canvas_y	= pic->index;
	pic->mc_canvas_u_v	= pic->index;
	if (dw_mode & 0x10) {
		pic->mc_canvas_y = (pic->index << 1);
		pic->mc_canvas_u_v = (pic->index << 1) + 1;
	}

#ifdef MV_USE_FIXED_BUF
	pic->mpred_mv_wr_start_addr = dec->work_space_buf->mpred_mv.buf_start +
		pic->index * (dec->work_space_buf->mpred_mv.buf_size / FRAME_BUFFERS);
	if (pic->mpred_mv_wr_start_addr >
		(dec->work_space_buf->mpred_mv.buf_start + dec->work_space_buf->mpred_mv.buf_size)) {
		avs3_print(dec, 0, "err: fixed mv buf out of size, 0x0%x\n", pic->mpred_mv_wr_start_addr);
		pic->mpred_mv_wr_start_addr = dec->work_space_buf->mpred_mv.buf_start;
	}
#endif

	avs3_print(dec, AVS3_DBG_BUFMGR_MORE, "%s index %d BUF_index %d ",
		__func__, pic->index, pic->BUF_index);
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE, "comp_body_size %x comp_buf_size %x ",
		pic->comp_body_size, pic->buf_size);
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"DW(%x), Y(%lx, %u), C(%lx, %u), %dbit\n",
		dw_mode,
		pic->dw_y_adr, pic->luma_size,
		pic->dw_u_v_adr, pic->chroma_size,
		is_dw_p010(dec) ? 10 : 8);
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"TW(%x), Y(%lx, %u), C(%lx, %u), %dbit\n",
		tw_mode,
		pic->tw_y_adr, pic->luma_size_tw,
		pic->tw_u_v_adr, pic->chroma_size_tw,
		is_tw_p010(dec) ? 10 : 8);

	return 0;
}

static int config_mc_buffer(struct AVS3Decoder_s *dec)
{
	int32_t i;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	//avs3_frame_t *cur_pic = avs3_dec->cur_pic;
	avs3_frame_t *pic;
	//uint32_t rdata32;
	//uint32_t rdata32_2;
	//if (avs3_dec->img.type == I_IMG)
	//    return 0;
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE, "Entered config_mc_buffer....\n");
	if (avs3_dec->f_bg != NULL) {
		avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
			"config_mc_buffer for background (canvas_y %d, canvas_u_v %d)\n",
			avs3_dec->f_bg->mc_canvas_y, avs3_dec->f_bg->mc_canvas_u_v);
		//WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (7 << 8) | (0<<1) | 1);   // L0:BG
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (15 << 8) | (0 << 1) | 1);   // L0:BG
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
			(avs3_dec->f_bg->mc_canvas_u_v << 16) | (avs3_dec->f_bg->mc_canvas_u_v << 8) | avs3_dec->f_bg->mc_canvas_y);
		//WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (23 << 8) | (0<<1) | 1);  // L1:BG
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (31 << 8) | (0 << 1) | 1);  // L1:BG
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
			(avs3_dec->f_bg->mc_canvas_u_v << 16) | (avs3_dec->f_bg->mc_canvas_u_v << 8) | avs3_dec->f_bg->mc_canvas_y);
	}
	if (avs3_dec->slice_type == SLICE_I)
		return 0;
	if (avs3_dec->slice_type == SLICE_P || avs3_dec->slice_type == SLICE_B) {
		avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
			"config_mc_buffer for REF_0, img type %d\n", avs3_dec->slice_type);
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0 << 1) | 1);
		for (i = 0; i < avs3_dec->ctx.dpm.num_refp[REFP_0]; i++) {
			pic = &avs3_dec->ctx.refp[i][REFP_0].pic->buf_cfg;
			WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
				(pic->mc_canvas_u_v << 16) | (pic->mc_canvas_u_v << 8) | pic->mc_canvas_y);
			if (pic->error_mark) {
				avs3_dec->ctx.pic->buf_cfg.error_mark = 1;
				avs3_print(dec, AVS3_DBG_BUFMGR, "%s:L0 refid %d pic error\n", __func__, i);
			}
			avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
				"L0 refid %x mc_canvas_u_v %x mc_canvas_y %x\n", i, pic->mc_canvas_u_v, pic->mc_canvas_y);
		}
	}
	if (avs3_dec->slice_type == SLICE_B) {
		avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "config_mc_buffer for REF_1\n");
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (16 << 8) | (0 << 1) | 1);
		for (i = 0; i < avs3_dec->ctx.dpm.num_refp[REFP_1]; i++) {
			pic = &avs3_dec->ctx.refp[i][REFP_1].pic->buf_cfg;
			WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
				(pic->mc_canvas_u_v << 16) | (pic->mc_canvas_u_v << 8) | pic->mc_canvas_y);
			if (pic->error_mark) {
				avs3_dec->ctx.pic->buf_cfg.error_mark = 1;
				avs3_print(dec, AVS3_DBG_BUFMGR, "%s:L1 refid %d pic error\n", __func__, i);
			}
			avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
				"L1 refid %x mc_canvas_u_v %x mc_canvas_y %x\n", i, pic->mc_canvas_u_v, pic->mc_canvas_y);
		}
	}
	return 0;
}

static void config_mcrcc_axi_hw(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	uint32_t rdata32;
	uint32_t rdata32_2;

	WRITE_VREG(HEVCD_MCRCC_CTL1, 0x2); // reset mcrcc
	if (avs3_dec->slice_type == SLICE_I) {
		WRITE_VREG(HEVCD_MCRCC_CTL1, 0x0); // remove reset -- disables clock
		return;
	}

	if ((avs3_dec->slice_type == SLICE_B) || (avs3_dec->slice_type == SLICE_P)) {
		// Programme canvas0
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0 << 1) | 0);
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);

		// Programme canvas1
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (16 << 8) | (1 << 1) | 0);
		rdata32_2 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32_2 = rdata32_2 & 0xffff;
		rdata32_2 = rdata32_2 | (rdata32_2 << 16);
		if (rdata32 == rdata32_2) {
			rdata32_2 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
			rdata32_2 = rdata32_2 & 0xffff;
			rdata32_2 = rdata32_2 | (rdata32_2 << 16);
		}
		WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32_2);
	} else { // P-PIC
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (1 << 1) | 0);
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);

		// Programme canvas1
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32);
	}

	WRITE_VREG(HEVCD_MCRCC_CTL1, 0xff0); // enable mcrcc progressive-mode
	return;
}

static void config_mpred_hw(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int32_t i;
	uint32_t data32;
	avs3_frame_t *cur_pic = avs3_dec->cur_pic;
	avs3_frame_t *col_pic;
	int32_t     above_ptr_ctrl = 0;
	int32_t     mpred_mv_rd_start_addr ;
	//int32_t     mpred_curr_lcu_x;
	//int32_t     mpred_curr_lcu_y;
	int32_t     mpred_mv_rd_end_addr;
	int32_t     MV_MEM_UNIT_l;

	int32_t     above_en;
	int32_t     mv_wr_en;
	int32_t     mv_rd_en;
	int32_t     col_isIntra;
	int32_t     col_ptr;

	if (avs3_dec->slice_type == SLICE_P) {
		col_pic = &avs3_dec->ctx.refp[0][REFP_0].pic->buf_cfg;
	} else if (avs3_dec->slice_type == SLICE_B) {
		col_pic = &avs3_dec->ctx.refp[0][REFP_1].pic->buf_cfg;
	} else {
		col_pic = cur_pic;
	}

	if (avs3_dec->slice_type != SLICE_I) {
		above_en = 1;
		mv_wr_en = 1;
		if (col_pic->slice_type != SLICE_I)
			mv_rd_en = 1;
		else
			mv_rd_en = 0;
		col_isIntra = 0;
	} else {
		above_en = 1;
		mv_wr_en = 1;
		mv_rd_en = 0;
		col_isIntra = 0;
	}

	mpred_mv_rd_start_addr = col_pic->mpred_mv_wr_start_addr;
	/*data32 = READ_VREG(HEVC_MPRED_CURR_LCU);
	mpred_curr_lcu_x = data32 & 0xffff;
	mpred_curr_lcu_y = (data32 >> 16) & 0xffff;*/

	MV_MEM_UNIT_l = get_mv_mem_unit(avs3_dec->lcu_size_log2);

#ifndef MV_USE_FIXED_BUF
	mpred_mv_rd_end_addr = mpred_mv_rd_start_addr + col_pic->mv_size;
#else
	mpred_mv_rd_end_addr = mpred_mv_rd_start_addr +
		((avs3_dec->lcu_x_num * avs3_dec->lcu_y_num) * MV_MEM_UNIT_l);
#endif

	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"cur pic index %d  slicetype %d col pic index %d slicetype %d\n",
		cur_pic->index, cur_pic->slice_type,
		col_pic->index, col_pic->slice_type);

	WRITE_VREG(HEVC_MPRED_MV_WR_START_ADDR, cur_pic->mpred_mv_wr_start_addr);
	WRITE_VREG(HEVC_MPRED_MV_RD_START_ADDR, col_pic->mpred_mv_wr_start_addr);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[MPRED CO_MV] write 0x%x  read 0x%x\n", cur_pic->mpred_mv_wr_start_addr, col_pic->mpred_mv_wr_start_addr);
#if 1
	data32 = READ_VREG(HEVC_MPRED_CTRL0);
	data32 &= (~(0x3 | (0xf << 8) | (0xf << 16)));
	data32 = (avs3_dec->slice_type |
		above_ptr_ctrl << 8 |
		above_en << 9 |
		mv_wr_en << 10 |
		mv_rd_en << 11 |
		avs3_dec->lcu_size_log2 << 16
		/*|cu_size_log2<<20*/
		);
	WRITE_VREG(HEVC_MPRED_CTRL0, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"P_HEVC_MPRED_CTRL0=0x%x\n", READ_VREG(HEVC_MPRED_CTRL0));

	data32 = READ_VREG(HEVC_MPRED_CTRL1);
	data32 &= (~0xf);
	data32 |= avs3_dec->ctx.info.sqh.num_of_hmvp_cand;
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"write P_HEVC_MPRED_CTRL1=0x%x, avs3_dec->ctx.info.sqh.num_of_hmvp_cand=%d\n",
		data32, avs3_dec->ctx.info.sqh.num_of_hmvp_cand);
	WRITE_VREG(HEVC_MPRED_CTRL1, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"P_HEVC_MPRED_CTRL1=0x%x\n", READ_VREG(HEVC_MPRED_CTRL1));

	data32 = (avs3_dec->img.width | avs3_dec->img.height << 16);
	WRITE_VREG(HEVC_MPRED_PIC_SIZE, data32);

	data32 = ((avs3_dec->lcu_x_num - 1) | (avs3_dec->lcu_y_num - 1) << 16);
	WRITE_VREG(HEVC_MPRED_PIC_SIZE_LCU, data32);

	data32 = (avs3_dec->ctx.dpm.num_refp[REFP_0] |
		avs3_dec->ctx.dpm.num_refp[REFP_1] << 8 |
		0
		//col_RefNum_L0 << 16 |
		//col_RefNum_L1 << 24
		);
	WRITE_VREG(HEVC_MPRED_REF_NUM, data32);

	data32 = 0;
	for (i = 0; i < avs3_dec->ctx.dpm.num_refp[REFP_0]; i++) data32 = data32 | (1 << i);
	WRITE_VREG(HEVC_MPRED_REF_EN_L0, data32);
	data32 = 0;
	for (i = 0; i < avs3_dec->ctx.dpm.num_refp[REFP_1]; i++) data32 = data32 | (1 << i);
	WRITE_VREG(HEVC_MPRED_REF_EN_L1,data32);
#endif
	WRITE_VREG(HEVC_MPRED_CUR_POC, avs3_dec->ctx.ptr & 0xffff);
	if (avs3_dec->slice_type == SLICE_P) {
		col_ptr = avs3_dec->ctx.refp[0][REFP_0].ptr;
		//colPic = avs3_dec->ctx.refp[0][REFP_0].pic;
	} else if (avs3_dec->slice_type == SLICE_B) {
		col_ptr = avs3_dec->ctx.refp[0][REFP_1].ptr;
		//colPic = avs3_dec->ctx.refp[0][REFP_0].pic;
	} else {
		col_ptr = avs3_dec->ctx.pic->ptr;
		//colPic = avs3_dec->ctx.pic;
	}
	WRITE_VREG(HEVC_MPRED_COL_POC, col_ptr & 0xffff);
	//below MPRED Ref_POC_xx_Lx registers must follow Ref_POC_xx_L0 -> Ref_POC_xx_L1 in pair write order!!!
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"P_HEVC_MPRED_CUR_POC=0x%x, P_HEVC_MPRED_COL_POC=0x%x\n",
		READ_VREG(HEVC_MPRED_CUR_POC), READ_VREG(HEVC_MPRED_COL_POC));

	for (i = 0; i < MAX_NUM_REF_PICS; i++) {
		data32 = 0;
		if (i < cur_pic->list0_num_refp || i < col_pic->list0_num_refp) {
			if (i < cur_pic->list0_num_refp) {
				data32 |= cur_pic->list0_ptr[i] & 0xffff;
			}
			if (i < col_pic->list0_num_refp) {
				data32 |= ((col_pic->list0_ptr[i] & 0xffff) << 16);
			}
		}
		WRITE_VREG(HEVC_MPRED_L0_REF_POC_ADR[i], data32);
	}
	if (debug & AVS3_DBG_BUFMGR_DETAIL) {
		for (i = 0; i < MAX_NUM_REF_PICS; i++) {
			if (i < cur_pic->list0_num_refp || i < col_pic->list0_num_refp) {
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "");
				if (i < cur_pic->list0_num_refp) {
					avs3_print_cont(dec, AVS3_DBG_BUFMGR_DETAIL,
						"[%d] ", cur_pic->list0_ptr[i]);
				}
				if (i < col_pic->list0_num_refp) {
					avs3_print_cont(dec, AVS3_DBG_BUFMGR_DETAIL,
						"<%d> ", col_pic->list0_ptr[i]);
				}
			}
			if (i < cur_pic->list0_num_refp || i < col_pic->list0_num_refp) {
				avs3_print_cont(dec, AVS3_DBG_BUFMGR_DETAIL,
					"P_HEVC_MPRED_L0_REF=0x%x (readback 0x%x)\n", i,
					data32, READ_VREG(HEVC_MPRED_L0_REF_POC_ADR[i]));
			}
		}
	}
	for (i = 0; i < avs3_dec->ctx.dpm.num_refp[REFP_1]; i++) {
		WRITE_VREG(HEVC_MPRED_L1_REF_POC_ADR[i], avs3_dec->ctx.refp[i][REFP_1].ptr & 0xffff);
	}
	if (debug & AVS3_DBG_BUFMGR_DETAIL) {
		for (i = 0; i < avs3_dec->ctx.dpm.num_refp[REFP_1]; i++) {
			avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
				"P_HEVC_MPRED_L1_REF%02d_POC=0x%x (readback 0x%x)\n", i, avs3_dec->ctx.refp[i][REFP_1].ptr & 0xffff, READ_VREG(HEVC_MPRED_L1_REF_POC_ADR[i]));
		}
	}

	WRITE_VREG(HEVC_MPRED_MV_RD_END_ADDR,mpred_mv_rd_end_addr);
}

static void config_dblk_hw(struct AVS3Decoder_s *dec)
{
	/*
	* Picture level de-block parameter configuration here
	*/
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	union param_u *rpm_param = &avs3_dec->param;
	uint32_t data32;
	DEC_CTX * ctx = &avs3_dec->ctx;
	int32_t alpha_c_offset = rpm_param->p.pic_header_alpha_c_offset;
	int32_t beta_offset = rpm_param->p.pic_header_beta_offset;

	alpha_c_offset = (alpha_c_offset >= 16) ? 15 : ((alpha_c_offset < -16) ? -16 : alpha_c_offset);
	beta_offset = (beta_offset >= 16) ? 15 : ((beta_offset < -16) ? -16 : beta_offset);

	data32 = READ_VREG(HEVC_DBLK_CFG1);
	data32 = (((data32 >> 20) & 0xfff) << 20) |
		(((ctx->info.bit_depth_internal == 10) ? 0xa : 0x0) << 16) |             // [16 +: 4]: {luma_bd[1:0],chroma_bd[1:0]}
		(((data32 >> 2) & 0x3fff) << 2) |
		(((ctx->info.log2_max_cuwh == 6) ? 0 : (ctx->info.log2_max_cuwh == 5) ? 1 : (ctx->info.log2_max_cuwh == 4) ? 2 : 3) << 0);// [ 0 +: 2]: lcu_size
	WRITE_VREG(HEVC_DBLK_CFG1, data32);

	data32 = (avs3_dec->img.height << 16) | avs3_dec->img.width;
	WRITE_VREG(HEVC_DBLK_CFG2, data32);

	data32 = ((rpm_param->p.sqh_cross_patch_loop_filter & 0x1) << 27) |// [27 +: 1]: cross_slice_loopfilter_enable_flag
		((rpm_param->p.pic_header_loop_filter_disable_flag & 0x1) << 26) |               // [26 +: 1]: loop_filter_disable
		((alpha_c_offset & 0x1f) << 17) |                    // [17 +: 5]: alpha_c_offset (-8~8)
		((beta_offset & 0x1f) << 12) |                       // [12 +: 5]: beta_offset (-8~8)
		((rpm_param->p.pic_header_chroma_quant_param_delta_cb & 0x3f) << 6) |         // [ 6 +: 6]: chroma_quant_param_delta_u (-16~16)
		((rpm_param->p.pic_header_chroma_quant_param_delta_cr & 0x3f) << 0);          // [ 0 +: 6]: chroma_quant_param_delta_v (-16~16)
	WRITE_VREG(HEVC_DBLK_CFG9, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[c] cfgDBLK: crossslice(%d),lfdisable(%d),bitDepth(%d,%d),log2_lcuSize(%d)\n",
		rpm_param->p.sqh_cross_patch_loop_filter,rpm_param->p.pic_header_loop_filter_disable_flag,
		ctx->info.bit_depth_input,ctx->info.bit_depth_internal,ctx->info.log2_max_cuwh);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[c] cfgDBLK: alphaCOffset(%d crop to %d),betaOffset(%d crop to %d),quantDeltaCb(%d),quantDeltaCr(%d)\n",
		rpm_param->p.pic_header_alpha_c_offset, alpha_c_offset,rpm_param->p.pic_header_beta_offset, beta_offset,
		rpm_param->p.pic_header_chroma_quant_param_delta_cb,rpm_param->p.pic_header_chroma_quant_param_delta_cr);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "[c] cfgDBLK: .done.\n");
}

static void config_dw(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic,
	u32 mc_buffer_size_u_v_h)
{
	int dw_mode = get_double_write_mode(dec);
	int tw_mode = get_triple_write_mode(dec);
	struct aml_vcodec_ctx * v4l2_ctx = dec->v4l2_ctx;
	uint32_t data32;

	if ((dw_mode & 0x10) == 0) {
		WRITE_VREG(HEVC_SAO_CTRL26, 0);

		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 &= (~(0xff << 16));
		if (((dw_mode & 0xf) == 8) ||
			((dw_mode & 0xf) == 9)) {
			data32 |= (0xff << 16);
			WRITE_VREG(HEVC_SAO_CTRL5, data32);
			WRITE_VREG(HEVC_SAO_CTRL26, 0xf);
		} else {
			if ((dw_mode & 0xf) == 2 ||
				(dw_mode & 0xf) == 3)
				data32 |= (0xff<<16);
			else if ((dw_mode & 0xf) == 4 ||
				(dw_mode & 0xf) == 5)
				data32 |= (0x33<<16);

			data32 &= ~(1 << 9);
			WRITE_VREG(HEVC_SAO_CTRL5, data32);
		}
	}

	/* m8baby test1902 */
	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~0x3000);
	/* [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32 */
	data32 |= (MEM_MAP_MODE << 12);
	data32 &= (~0xff0);
#ifdef AVS3_10B_MMU_DW
	if (dec->dw_mmu_enable == 0)
		data32 |= ((dec->endian >> 8) & 0xfff); //endian: ((0x880 << 8) | 0x8) or ((0xff0 << 8) | 0xf)
#else
	data32 |= ((dec->endian >> 8) & 0xfff);    /* data32 |= 0x670; Big-Endian per 64-bit */
#endif
	data32 &= (~0x3); /*[1]:dw_disable [0]:cm_disable*/
	if (dw_mode == 0)
		data32 |= 0x2; /*disable double write*/
	else if (dw_mode & 0x10)
		data32 |= 0x1; /*disable cm*/

	data32 &= (~(3 << 14));
	data32 |= (2 << 14);
	if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV21) ||
		(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV21M))
		data32 &= ~(1 << 8); /* NV21 */
	else
		data32 |= (1 << 8); /* NV12 */

	if (is_dw_p010(dec))
		data32 |= (1 << 8);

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

	data32 = READ_VREG(HEVC_DBLK_CFGB);
	data32 &= (~0x300); /*[8]:first write enable (compress)
	[9]:double write enable (uncompress)*/
	if (dw_mode == 0)
		data32 |= (0x1 << 8); /*enable first write*/
	else if (dw_mode == 0x10)
		data32 |= (0x1 << 9); /*double write only*/
	else
		data32 |= ((0x1 << 8) | (0x1 << 9));
	WRITE_VREG(HEVC_DBLK_CFGB, data32);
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
	}

	if (is_support_p010_mode()) {
		data32 = READ_VREG(HEVC_SAO_CTRL3);
		if (is_dw_p010(dec)) {
			data32 |= (1 << 1);  /* enable double write p010 */
		} else {
			data32 &= ~(1 << 1);
		}
		WRITE_VREG(HEVC_SAO_CTRL3, data32);
	}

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
		data32 |= ((dec->endian >> 12) & 0xff);
		data32 |= ((mem_map_mode & 0x3) << 8);
		/* Linear_LineAlignment 00:16byte 01:32byte 10:64byte */
		data32 |= (2 << 10);
		WRITE_VREG(HEVC_SAO_CTRL32, data32);

		data32 = READ_VREG(HEVC_SAO_CTRL3);
		data32 |= (1 << 2);  /* enable triple write */
		if (is_tw_p010(dec)) {
			data32 |= (1 << 3);  /* enable triple write p010 */
		} else {
			data32 &= ~(1 << 3);
		}
		WRITE_VREG(HEVC_SAO_CTRL3, data32);

		if (debug & AVS3_DBG_REG) {
			avs3_print(dec, 0, "%s, HEVC_SAO_CTRL3 %x, HEVC_SAO_CTRL31 %x, HEVC_SAO_CTRL32 %x\n",
				__func__, READ_VREG(HEVC_SAO_CTRL3), READ_VREG(HEVC_SAO_CTRL31), READ_VREG(HEVC_SAO_CTRL32));
		}
	}

#ifdef LOSLESS_COMPRESS_MODE
	/*SUPPORT_10BIT*/
	data32 = pic->mc_y_adr;
	if (dw_mode && ((dw_mode & 0x20) == 0)) {
		WRITE_VREG(HEVC_SAO_Y_START_ADDR, pic->dw_y_adr);
		WRITE_VREG(HEVC_SAO_C_START_ADDR, pic->dw_u_v_adr);
		WRITE_VREG(HEVC_SAO_Y_WPTR, pic->dw_y_adr);
		WRITE_VREG(HEVC_SAO_C_WPTR, pic->dw_u_v_adr);
	} else {
		WRITE_VREG(HEVC_SAO_Y_START_ADDR, 0xffffffff);
		WRITE_VREG(HEVC_SAO_C_START_ADDR, 0xffffffff);
	}
	if ((dw_mode & 0x10) == 0)
		WRITE_VREG(HEVC_CM_BODY_START_ADDR, data32);
	if (is_support_triple_write()) {
		if (tw_mode) {
			WRITE_VREG(HEVC_SAO_Y_START_ADDR3, pic->tw_y_adr);
			WRITE_VREG(HEVC_SAO_C_START_ADDR3, pic->tw_u_v_adr);
		} else {
			WRITE_VREG(HEVC_SAO_Y_START_ADDR3, 0xffffffff);
			WRITE_VREG(HEVC_SAO_C_START_ADDR3, 0xffffffff);
		}
	}

	if (dec->mmu_enable)
		WRITE_VREG(HEVC_CM_HEADER_START_ADDR, pic->header_adr);
#ifdef AVS3_10B_MMU_DW
	if (dec->dw_mmu_enable) {
		WRITE_VREG(HEVC_SAO_Y_START_ADDR, 0);
		WRITE_VREG(HEVC_SAO_C_START_ADDR, 0);
		WRITE_VREG(HEVC_CM_HEADER_START_ADDR2, pic->dw_header_adr);
	}
#endif
#else
	WRITE_VREG(HEVC_SAO_Y_START_ADDR, pic->mc_y_adr);
	WRITE_VREG(HEVC_SAO_C_START_ADDR, pic->mc_u_v_adr);
	WRITE_VREG(HEVC_SAO_Y_WPTR, pic->mc_y_adr);
	WRITE_VREG(HEVC_SAO_C_WPTR, pic->mc_u_v_adr);
#endif
	data32 = mc_buffer_size_u_v_h << (16 + is_dw_p010(dec) + 1);
	WRITE_VREG(HEVC_SAO_Y_LENGTH, data32);

	data32 = mc_buffer_size_u_v_h << (16 + is_dw_p010(dec));
	WRITE_VREG(HEVC_SAO_C_LENGTH, data32);

	if (tw_mode) {
		data32 = mc_buffer_size_u_v_h << (16 + is_tw_p010(dec) + 1);
		WRITE_VREG(HEVC_SAO_Y_LENGTH3, data32);
		data32 = mc_buffer_size_u_v_h << (16 + is_tw_p010(dec));
		WRITE_VREG(HEVC_SAO_C_LENGTH3, data32);

		if (debug & AVS3_DBG_REG) {
			avs3_print(dec, 0, "triple write SAO_Y_ADDR3 %x, SAO_Y_LENGTH3 %x, SAO_C_ADDR3 %x, SAO_C_LENGTH3 %x\n",
				READ_VREG(HEVC_SAO_Y_START_ADDR3), READ_VREG(HEVC_SAO_Y_LENGTH3),
				READ_VREG(HEVC_SAO_C_START_ADDR3), READ_VREG(HEVC_SAO_C_LENGTH3));
		}
	}
}

static void config_sao_hw(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	avs3_frame_t *pic = avs3_dec->cur_pic;
#ifdef AVS3_10B_NV21
	struct aml_vcodec_ctx * v4l2_ctx = dec->v4l2_ctx;
#endif
	//union param_u* params = &avs3_dec->param;
	uint32_t data32;
	int32_t pic_width = avs3_dec->img.width;
	int32_t pic_height = avs3_dec->img.height;
	int32_t lcu_size_log2 = avs3_dec->lcu_size_log2;
	int32_t lcu_size = 1 << lcu_size_log2;
	int32_t pic_width_lcu  = ( pic_width % lcu_size  ) ? pic_width / lcu_size + 1 : pic_width / lcu_size;
	int32_t pic_height_lcu = ( pic_height % lcu_size ) ? pic_height / lcu_size + 1 : pic_height / lcu_size;
	int32_t lcu_total = pic_width_lcu*pic_height_lcu;
	int32_t mc_buffer_size_u_v = lcu_total*lcu_size * lcu_size / 2;
	int32_t mc_buffer_size_u_v_h = (mc_buffer_size_u_v + 0xffff) >> 16; //64k alignment

	config_dw(dec, pic, mc_buffer_size_u_v_h);
	data32 = READ_VREG(HEVC_SAO_CTRL0);
	data32 &= (~0xf);
	data32 |= avs3_dec->lcu_size_log2;
	WRITE_VREG(HEVC_SAO_CTRL0, data32);

#ifdef AVS3_10B_NV21
	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~0x3000);
	data32 |= (MEM_MAP_MODE << 12); // [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	data32 &= (~0x3);
	data32 |= 0x1; // [1]:dw_disable [0]:cm_disable
	WRITE_VREG(HEVC_SAO_CTRL1, data32);

	data32 = READ_VREG(HEVC_SAO_CTRL5); // [23:22] dw_v1_ctrl [21:20] dw_v0_ctrl [19:18] dw_h1_ctrl [17:16] dw_h0_ctrl
	data32 &= ~(0xff << 16);               // set them all 0 for H265_NV21 (no down-scale)
	WRITE_VREG(HEVC_SAO_CTRL5, data32);

	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x30);
	data32 |= (MEM_MAP_MODE << 4); // [5:4]    -- address_format 00:linear 01:32x32 10:64x32
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);
#endif

#ifndef AVS3_10B_NV21
#ifdef AVS3_10B_MMU_DW
	if (dec->dw_mmu_enable) {
		WRITE_VREG(HEVC_DW_VH0_ADDDR, DOUBLE_WRITE_VH0_TEMP);
		WRITE_VREG(HEVC_DW_VH1_ADDDR, DOUBLE_WRITE_VH1_TEMP);
	}
#endif
#endif
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "[c] cfgSAO .done.\n");
}

static void config_alf_hw(struct AVS3Decoder_s *dec)
{
	/*
	* Picture level ALF parameter configuration here
	*/
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	uint32_t data32;
	int32_t i, j;
	int32_t m_filters_per_group;
#ifdef USE_FORCED_ALF_PARAM
	ALFParam forced_alf_cr;
	forced_alf_cr.alf_flag = 1;
	forced_alf_cr.num_coeff = 9;
	forced_alf_cr.filters_per_group = 1;
	forced_alf_cr.component_id = 2;
	forced_alf_cr.coeff_multi[0][0] = -3;
	forced_alf_cr.coeff_multi[0][1] = -3;
	forced_alf_cr.coeff_multi[0][2] = 4;
	forced_alf_cr.coeff_multi[0][3] = 7;
	forced_alf_cr.coeff_multi[0][4] = 6;
	forced_alf_cr.coeff_multi[0][5] = -1;
	forced_alf_cr.coeff_multi[0][6] = 3;
	forced_alf_cr.coeff_multi[0][7] = 6;
	forced_alf_cr.coeff_multi[0][8] = 0;
#endif

	ALFParam *m_alfPictureParam_y = &avs3_dec->m_alfPictureParam[0];
	ALFParam *m_alfPictureParam_cb = &avs3_dec->m_alfPictureParam[1];
#ifdef USE_FORCED_ALF_PARAM
	ALFParam *m_alfPictureParam_cr = &forced_alf_cr; // &avs3_dec->m_alfPictureParam[2];
#else
	ALFParam *m_alfPictureParam_cr = &avs3_dec->m_alfPictureParam[2];
#endif

	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "[t]alfy,cidx(%d),flag(%d),filters_per_group(%d),filter_pattern[0]=0x%x,[15]=0x%x\n",
		m_alfPictureParam_y->component_id,
		m_alfPictureParam_y->alf_flag,
		m_alfPictureParam_y->filters_per_group,
		m_alfPictureParam_y->filter_pattern[0],m_alfPictureParam_y->filter_pattern[15]);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "[t]alfy,num_coeff(%d),coeff_multi[0][0]=0x%x,[0][1]=0x%x,[1][0]=0x%x,[1][1]=0x%x\n",
		m_alfPictureParam_y->num_coeff,
		m_alfPictureParam_y->coeff_multi[0][0],
		m_alfPictureParam_y->coeff_multi[0][1],
		m_alfPictureParam_y->coeff_multi[1][0],
		m_alfPictureParam_y->coeff_multi[1][1]);

	// Cr
	for (i = 0; i < 16; i++) dec->m_varIndTab[i] = 0;
	for (j = 0; j < 16; j++) for (i = 0; i < 9; i++) dec->m_filterCoeffSym[j][i] = 0;
	reconstructCoefInfo(dec, 2, m_alfPictureParam_cr);
	data32 = ((dec->m_filterCoeffSym[0][4] & 0xf ) << 28) |
		((dec->m_filterCoeffSym[0][3] & 0x7f) << 21) |
		((dec->m_filterCoeffSym[0][2] & 0x7f) << 14) |
		((dec->m_filterCoeffSym[0][1] & 0x7f) <<  7) |
		((dec->m_filterCoeffSym[0][0] & 0x7f) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	data32 = ((dec->m_filterCoeffSym[0][8] & 0x7f) << 24) |
		((dec->m_filterCoeffSym[0][7] & 0x7f) << 17) |
		((dec->m_filterCoeffSym[0][6] & 0x7f) << 10) |
		((dec->m_filterCoeffSym[0][5] & 0x7f) <<  3) |
		(((dec->m_filterCoeffSym[0][4]>>4) & 0x7 ) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[c] pic_alf_on_cr(%d), alf_cr_coef(%d %d %d %d %d %d %d %d %d)\n", m_alfPictureParam_cr->alf_flag,
		dec->m_filterCoeffSym[0][0],dec->m_filterCoeffSym[0][1],dec->m_filterCoeffSym[0][2],
		dec->m_filterCoeffSym[0][3],dec->m_filterCoeffSym[0][4],dec->m_filterCoeffSym[0][5],
		dec->m_filterCoeffSym[0][6],dec->m_filterCoeffSym[0][7],dec->m_filterCoeffSym[0][8]);

	// Cb
	for (j = 0; j < 16; j++) for (i = 0; i < 9; i++) dec->m_filterCoeffSym[j][i] = 0;
	reconstructCoefInfo(dec, 1, m_alfPictureParam_cb);
	data32 = ((dec->m_filterCoeffSym[0][4] & 0xf ) << 28) |
		((dec->m_filterCoeffSym[0][3] & 0x7f) << 21) |
		((dec->m_filterCoeffSym[0][2] & 0x7f) << 14) |
		((dec->m_filterCoeffSym[0][1] & 0x7f) <<  7) |
		((dec->m_filterCoeffSym[0][0] & 0x7f) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	data32 = ((dec->m_filterCoeffSym[0][8] & 0x7f) << 24) |
		((dec->m_filterCoeffSym[0][7] & 0x7f) << 17) |
		((dec->m_filterCoeffSym[0][6] & 0x7f) << 10) |
		((dec->m_filterCoeffSym[0][5] & 0x7f) <<  3) |
		(((dec->m_filterCoeffSym[0][4] >> 4) & 0x7 ) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[c] pic_alf_on_cb(%d), alf_cb_coef(%d %d %d %d %d %d %d %d %d)\n", m_alfPictureParam_cb->alf_flag,
		dec->m_filterCoeffSym[0][0],dec->m_filterCoeffSym[0][1],dec->m_filterCoeffSym[0][2],
		dec->m_filterCoeffSym[0][3],dec->m_filterCoeffSym[0][4],dec->m_filterCoeffSym[0][5],
		dec->m_filterCoeffSym[0][6],dec->m_filterCoeffSym[0][7],dec->m_filterCoeffSym[0][8]);

	// Y
	for (j = 0; j < 16; j++) for (i = 0; i < 9; i++) dec->m_filterCoeffSym[j][i] = 0;
	reconstructCoefInfo(dec, 0, m_alfPictureParam_y);
	data32 = ((dec->m_varIndTab[7] & 0xf) << 28) | ((dec->m_varIndTab[6] & 0xf) << 24) |
		((dec->m_varIndTab[5] & 0xf) << 20) | ((dec->m_varIndTab[4] & 0xf) << 16) |
		((dec->m_varIndTab[3] & 0xf) << 12) | ((dec->m_varIndTab[2] & 0xf) <<  8) |
		((dec->m_varIndTab[1] & 0xf) <<  4) | ((dec->m_varIndTab[0] & 0xf) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	data32 = ((dec->m_varIndTab[15] & 0xf) << 28) | ((dec->m_varIndTab[14] & 0xf) << 24) |
		((dec->m_varIndTab[13] & 0xf) << 20) | ((dec->m_varIndTab[12] & 0xf) << 16) |
		((dec->m_varIndTab[11] & 0xf) << 12) | ((dec->m_varIndTab[10] & 0xf) <<  8) |
		((dec->m_varIndTab[ 9] & 0xf) <<  4) | ((dec->m_varIndTab[ 8] & 0xf) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[c] pic_alf_on_y(%d), alf_y_tab(%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d)\n", m_alfPictureParam_y->alf_flag,
		dec->m_varIndTab[ 0],dec->m_varIndTab[ 1],dec->m_varIndTab[ 2],dec->m_varIndTab[ 3],
		dec->m_varIndTab[ 4],dec->m_varIndTab[ 5],dec->m_varIndTab[ 6],dec->m_varIndTab[ 7],
		dec->m_varIndTab[ 8],dec->m_varIndTab[ 9],dec->m_varIndTab[10],dec->m_varIndTab[11],
		dec->m_varIndTab[12],dec->m_varIndTab[13],dec->m_varIndTab[14],dec->m_varIndTab[15]);

	m_filters_per_group = (m_alfPictureParam_y->alf_flag == 0) ? 1 : m_alfPictureParam_y->filters_per_group;
	for (i=0;i<m_filters_per_group;i++) {
	data32 = ((dec->m_filterCoeffSym[i][4] & 0xf ) << 28) |
		((dec->m_filterCoeffSym[i][3] & 0x7f) << 21) |
		((dec->m_filterCoeffSym[i][2] & 0x7f) << 14) |
		((dec->m_filterCoeffSym[i][1] & 0x7f) <<  7) |
		((dec->m_filterCoeffSym[i][0] & 0x7f) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	data32 = ((i == m_filters_per_group-1) << 31) | // [31] last indication
		((dec->m_filterCoeffSym[i][8] & 0x7f) << 24) |
		((dec->m_filterCoeffSym[i][7] & 0x7f) << 17) |
		((dec->m_filterCoeffSym[i][6] & 0x7f) << 10) |
		((dec->m_filterCoeffSym[i][5] & 0x7f) <<  3) |
		(((dec->m_filterCoeffSym[i][4] >> 4) & 0x7 ) <<  0);
	WRITE_VREG(HEVC_DBLK_CFGD, data32);
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"[c] alf_y_coef[%d](%d %d %d %d %d %d %d %d %d)\n",i,dec->m_filterCoeffSym[i][0],dec->m_filterCoeffSym[i][1],dec->m_filterCoeffSym[i][2],
		dec->m_filterCoeffSym[i][3],dec->m_filterCoeffSym[i][4],dec->m_filterCoeffSym[i][5],
		dec->m_filterCoeffSym[i][6],dec->m_filterCoeffSym[i][7],dec->m_filterCoeffSym[i][8]);
	}
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "[c] cfgALF .done.\n");
}

static u32 init_cuva_size;

static int cuva_data_is_available(struct AVS3Decoder_s *dec, u32 reg_val)
{
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"%s:reg_val: %u \n", __func__, reg_val);
	if (reg_val != 0 && reg_val != init_cuva_size)
		return 1;
	else
		return 0;
}

void config_cuva_buf(struct AVS3Decoder_s *dec)
{
	WRITE_VREG(AVS3_CUVA_ADR, dec->cuva_phy_addr);
	init_cuva_size = (dec->cuva_size >> 4) << 16;
	WRITE_VREG(AVS3_CUVA_DATA_SIZE, init_cuva_size);
}

static void set_cuva_data(struct AVS3Decoder_s *dec)
{
	int i;
	unsigned short *cuva_adr;
	unsigned int size_reg_val = READ_VREG(AVS3_CUVA_DATA_SIZE);
	unsigned int cuva_count = 0;
	int cuva_size = 0;
	struct avs3_frame_s *pic = dec->avs3_dec.cur_pic;
	if (pic == NULL || 0 == cuva_data_is_available(dec, size_reg_val)) {
		avs3_print(dec, AVS3_DBG_HDR_INFO,
			"%s:pic 0x%p or data not available\n", __func__, pic);
		return;
	}

	cuva_adr = (unsigned short *)dec->cuva_addr;
	cuva_count = ((size_reg_val >> 16) << 4) >> 1;
	cuva_size = dec->cuva_size;
	dec->hdr_flag |= HDR_CUVA_MASK;

	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"%s:pic 0x%p cuva_count(%d) cuva_size(%d) hdr_flag 0x%x\n",
		__func__, pic, cuva_count, cuva_size, dec->hdr_flag);
	if (cuva_size > 0 && cuva_count > 0) {
		int new_size;
		char *new_buf;

		new_size = cuva_size;
		new_buf = vzalloc(new_size);
		if (new_buf) {
			unsigned char *p = new_buf;
			int len = 0;
			pic->cuva_data_buf = new_buf;

			for (i = 0; i < cuva_count; i += 4) {
				int j;

				for (j = 0; j < 4; j++) {
					unsigned short aa = cuva_adr[i + 3 - j];
					*p = aa & 0xff;
					p++;
					len++;
				}
			}
			if (len > 0) {
				pic->cuva_data_size = len;
			}

			if (pic->cuva_data_buf[0] == 0x26
				&& pic->cuva_data_buf[1] == 0x00
				&& pic->cuva_data_buf[2] == 0x04
				&& pic->cuva_data_buf[3] == 0x00
				&& pic->cuva_data_buf[4] == 0x05) {
				dec->hdr_flag |= HDR_CUVA_MASK;
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
					"cuva stream: (size %d)\n", pic->cuva_data_size);
			} else {
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
					" other hdr stream (size %d)\n", pic->cuva_data_size);
			}

			if (get_dbg_flag(dec) & AVS3_DBG_HDR_INFO) {
				for (i = 0; i < pic->cuva_data_size; i++) {
					if ((i & 0xf) == 0)
						avs3_print(dec, 0, "%02x ", pic->cuva_data_buf[i]);
					else
						avs3_print_cont(dec, 0, "%02x ", pic->cuva_data_buf[i]);
					if (((i + 1) & 0xf) == 0)
						avs3_print_cont(dec, 0, "\n");
				}
				avs3_print_cont(dec, 0, "\n");
			}

		} else {
			avs3_print(dec, 0, "new buf alloc failed\n");
			if (pic->cuva_data_buf)
				vfree(pic->cuva_data_buf);
			pic->cuva_data_buf = NULL;
			pic->cuva_data_size = 0;
		}
	}
}

static void release_cuva_data(struct avs3_frame_s *pic)
{
	if (pic == NULL)
		return;
	if (pic->cuva_data_buf) {
		vfree(pic->cuva_data_buf);
	}
	pic->cuva_data_buf = NULL;
	pic->cuva_data_size = 0;
}

static void avs3_config_work_space_hw(struct AVS3Decoder_s *dec)
{
	struct BuffInfo_s *buf_spec = dec->work_space_buf;
	int is_bit_depth_10 = (dec->avs3_dec.input.sample_bit_depth == 8) ? 0 : 1;
#ifdef LOSLESS_COMPRESS_MODE
	int losless_comp_header_size =
		compute_losless_comp_header_size(
		dec, dec->init_pic_w,
		dec->init_pic_h);
	int losless_comp_body_size =
		compute_losless_comp_body_size(dec,
		dec->init_pic_w,
		dec->init_pic_h, is_bit_depth_10);
#endif
#ifdef AVS3_10B_MMU
	unsigned int data32;
#endif
	if (debug && dec->init_flag == 0)
		avs3_print(dec, 0,
			"%s %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
			__func__,
			buf_spec->ipp.buf_start,
			buf_spec->start_adr,
			buf_spec->short_term_rps.buf_start,
			buf_spec->rcs.buf_start,
			buf_spec->sps.buf_start,
			buf_spec->pps.buf_start,
			buf_spec->sao_up.buf_start,
			buf_spec->swap_buf.buf_start,
			buf_spec->swap_buf2.buf_start,
			buf_spec->scalelut.buf_start,
			buf_spec->dblk_para.buf_start,
			buf_spec->dblk_data.buf_start,
			buf_spec->dblk_data2.buf_start);
	WRITE_VREG(HEVCD_IPP_LINEBUFF_BASE, buf_spec->ipp.buf_start);
	if ((debug & AVS3_DBG_SEND_PARAM_WITH_REG) == 0)
		WRITE_VREG(HEVC_RPM_BUFFER, (u32)dec->rpm_phy_addr);
	WRITE_VREG(AVS3_ALF_SWAP_BUFFER, buf_spec->short_term_rps.buf_start);
	WRITE_VREG(HEVC_RCS_BUFFER, buf_spec->rcs.buf_start);
	//WRITE_VREG(HEVC_SPS_BUFFER, buf_spec->sps.buf_start);
	//WRITE_VREG(HEVC_PPS_BUFFER, buf_spec->pps.buf_start);
	WRITE_VREG(AVS3_SBAC_TOP_BUFFER, buf_spec->sbac_top.buf_start);
	//WRITE_VREG(HEVC_SAO_UP, buf_spec->sao_up.buf_start);
#ifdef AVS3_10B_MMU
	WRITE_VREG(AVS3_MMU_MAP_BUFFER, dec->frame_mmu_map_phy_addr);
#else
	WRITE_VREG(HEVC_STREAM_SWAP_BUFFER, buf_spec->swap_buf.buf_start);
#endif
#ifdef AVS3_10B_MMU_DW
	if (dec->dw_mmu_enable) {
		//WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR2, FRAME_MMU_MAP_ADDR_DW);
		WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL2, dec->dw_frame_mmu_map_phy_addr);
	}
#endif
	WRITE_VREG(HEVC_STREAM_SWAP_BUFFER2, buf_spec->swap_buf2.buf_start);
	WRITE_VREG(HEVC_SCALELUT, buf_spec->scalelut.buf_start);
#ifndef FOR_S5
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
		if (buf_spec->max_width <= 4096 && buf_spec->max_height <= 2304)
			WRITE_VREG(HEVC_DBLK_CFG3, 0x404010); //default value
		else
			WRITE_VREG(HEVC_DBLK_CFG3, 0x808020); // make left storage 2 x 4k]
		avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
			"HEVC_DBLK_CFG3 = %x\n", READ_VREG(HEVC_DBLK_CFG3));
	}
#endif
	/* cfg_p_addr */
	WRITE_VREG(HEVC_DBLK_CFG4, buf_spec->dblk_para.buf_start);
	/* cfg_d_addr */
	WRITE_VREG(HEVC_DBLK_CFG5, buf_spec->dblk_data.buf_start);

	WRITE_VREG(HEVC_DBLK_CFGE, buf_spec->dblk_data2.buf_start);

#ifdef LOSLESS_COMPRESS_MODE
	data32 = READ_VREG(HEVC_SAO_CTRL5);
#if 1
	data32 &= ~(1<<9);
#else
	if (params->p.bit_depth != 0x00)
		data32 &= ~(1<<9);
	else
		data32 |= (1<<9);
#endif
	WRITE_VREG(HEVC_SAO_CTRL5, data32);
#ifdef AVS3_10B_MMU
	/*bit[4] : paged_mem_mode*/
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (0x1 << 4));
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, 0);
#else
	/* bit[3] smem mode*/
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (0<<3));

	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, (losless_comp_body_size >> 5));
#endif
	/*WRITE_VREG(HEVCD_MPP_DECOMP_CTL2,(losless_comp_body_size >> 5));*/
	/*WRITE_VREG(HEVCD_MPP_DECOMP_CTL3,(0xff<<20) | (0xff<<10) | 0xff);*/
/*8-bit mode */
	WRITE_VREG(HEVC_CM_BODY_LENGTH, losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_OFFSET, losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_LENGTH, losless_comp_header_size);
#else
	if (get_double_write_mode(dec) & 0x10) {
		if (is_dw_p010(dec)) {
			/* Enable P010 reference read mode for MC */
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL1,
				(0x1 << 31) | (8 << 24) | (((dec->endian >> 12) & 0xff) << 16));
		} else {
			/* Enable NV21 reference read mode for MC */
			WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
		}
	}
#endif

#ifdef AVS3_10B_MMU
	WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR, buf_spec->mmu_vbh.buf_start);
	WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR, buf_spec->mmu_vbh.buf_start + VBH_BUF_SIZE(buf_spec));
	/*data32 = READ_VREG(HEVC_SAO_CTRL9);*/
	/*data32 |= 0x1;*/
	/*WRITE_VREG(HEVC_SAO_CTRL9, data32);*/

	/* use HEVC_CM_HEADER_START_ADDR */
	data32 = READ_VREG(HEVC_SAO_CTRL5);
	data32 |= (1<<10);
#if 0
	if (debug & AVS3_DBG_FORCE_UNCOMPRESS)
		data32 |= 0x80;
#endif
	WRITE_VREG(HEVC_SAO_CTRL5, data32);

#endif

#ifdef AVS3_10B_MMU_DW
	if (dec->dw_mmu_enable) {
		u32 data_tmp;
		data_tmp = READ_VREG(HEVC_SAO_CTRL9);
		data_tmp |= (1<<10);
		WRITE_VREG(HEVC_SAO_CTRL9, data_tmp);

		WRITE_VREG(HEVC_CM_BODY_LENGTH2,losless_comp_body_size);
		WRITE_VREG(HEVC_CM_HEADER_OFFSET2,losless_comp_body_size);
		WRITE_VREG(HEVC_CM_HEADER_LENGTH2,losless_comp_header_size);

		WRITE_VREG(HEVC_SAO_MMU_VH0_ADDR2, buf_spec->mmu_vbh_dw.buf_start);
		WRITE_VREG(HEVC_SAO_MMU_VH1_ADDR2, buf_spec->mmu_vbh_dw.buf_start + DW_VBH_BUF_SIZE(buf_spec));

		/* use HEVC_CM_HEADER_START_ADDR */
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 |= (1<<15);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
	}
#endif

	WRITE_VREG(LMEM_DUMP_ADR, (u32)dec->lmem_phy_addr);
	hevc_prefix_config(PREFIX_ADDR(dec->lmem_phy_addr),
			PREFIX_ADDR(dec->buf_start));

	WRITE_VREG(HEVC_MPRED_ABV_START_ADDR, buf_spec->mpred_above.buf_start);

#ifdef CO_MV_COMPRESS
	data32 = READ_VREG(HEVC_MPRED_CTRL4);
	data32 |=  (1 << 1);
	WRITE_VREG(HEVC_MPRED_CTRL4, data32);
#endif
	data32 = READ_VREG(HEVC_MPRED_CTRL4);
	data32 |=  (1<<26); //enable AVS3 mode
	WRITE_VREG(HEVC_MPRED_CTRL4, data32);
}

static void decomp_perfcount_reset(struct AVS3Decoder_s *dec)
{
	if (debug & AVS3_DBG_CACHE)
		avs3_print(dec, 0, "[cache_util.c] Entered decomp_perfcount_reset...\n");
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)0x1);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)0x0);
	return;
}

static void mcrcc_perfcount_reset(struct AVS3Decoder_s *dec)
{
	if (debug & AVS3_DBG_CACHE)
		avs3_print(dec, 0, "[cache_util.c] Entered mcrcc_perfcount_reset...\n");
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)0x1);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)0x0);
	return;
}

#ifdef TMP_DEBUG

static void avs2_init_decoder_hw(struct AVS3Decoder_s *dec)
{
	unsigned int data32;
	unsigned int decode_mode;
	int i;
	struct vdec_s *vdec = hw_to_vdec(dec);
	data32 = READ_VREG(HEVC_PARSER_INT_CONTROL);

	/* set bit 31~29 to 3 if HEVC_STREAM_FIFO_CTL[29] is 1 */
	data32 &= ~(7 << 29);
	data32 |= (3 << 29);

	data32 = data32 |
		(1 << 24) |/*stream_buffer_empty_int_amrisc_enable*/
		(1 << 22) |/*stream_fifo_empty_int_amrisc_enable*/
		(1 << 7) |/*dec_done_int_cpu_enable*/
		(1 << 4) |/*startcode_found_int_cpu_enable*/
		(0 << 3) |/*startcode_found_int_amrisc_enable*/
		(1 << 0);    /*parser_int_enable*/
	if (vdec->is_scatter_input_mode) {
		data32 &= ~(1 << 24);
		data32 &= ~(1 << 21);
		data32 &= ~(1 << 4);
		data32 |= (1 << 2);
	}
	WRITE_VREG(HEVC_PARSER_INT_CONTROL, data32);

	data32 = READ_VREG(HEVC_SHIFT_STATUS);
	data32 = data32 |
		(0 << 1) |/*emulation_check_off VP9
		do not have emulation*/
		(1 << 0);/*startcode_check_on*/

	WRITE_VREG(HEVC_SHIFT_STATUS, data32);
	WRITE_VREG(HEVC_SHIFT_CONTROL,
		(6 << 20) | /* emu_push_bits  (6-bits for AVS2)*/
		(0 << 19) | /* emu_3_enable, maybe turned on in microcode*/
		(0 << 18) | /* emu_2_enable, maybe turned on in microcode*/
		(0 << 17) | /* emu_1_enable, maybe turned on in microcode*/
		(0 << 16) | /* emu_0_enable, maybe turned on in microcode*/
		(0 << 14) | /*disable_start_code_protect*/
		(3 << 6) | /* sft_valid_wr_position*/
		(2 << 4) | /* emulate_code_length_sub_1*/
		(2 << 1) | /* start_code_length_sub_1*/
		(1 << 0));   /* stream_shift_enable*/

	WRITE_VREG(HEVC_SHIFT_LENGTH_PROTECT,
		(0 << 30) |   /*data_protect_fill_00_enable*/
		(1 << 29));     /*data_protect_fill_ff_enable*/

	WRITE_VREG(HEVC_CABAC_CONTROL, (1 << 0));/*cabac_enable*/

	WRITE_VREG(HEVC_PARSER_CORE_CONTROL, (1 << 0));/* hevc_parser_core_clk_en*/

	WRITE_VREG(HEVC_DEC_STATUS_REG, 0);

	/*Initial IQIT_SCALELUT memory -- just to avoid X in simulation*/
	if (is_rdma_enable())
		rdma_back_end_work(dec->rdma_phy_adr, RDMA_SIZE);
	else {
		WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR, 0);/*cfg_p_addr*/
		for (i = 0; i < 1024; i++)
			WRITE_VREG(HEVC_IQIT_SCALELUT_DATA, 0);
	}

#ifdef ENABLE_SWAP_TEST
	WRITE_VREG(HEVC_STREAM_SWAP_TEST, 100);
#else
	WRITE_VREG(HEVC_STREAM_SWAP_TEST, 0);
#endif
	if (!dec->m_ins_flag)
		decode_mode = DECODE_MODE_SINGLE;
	else if (vdec_frame_based(hw_to_vdec(dec)))
		decode_mode = DECODE_MODE_MULTI_FRAMEBASE;
	else
		decode_mode = DECODE_MODE_MULTI_STREAMBASE;
	dec->start_decoding_flag = 3;
	decode_mode |= (dec->start_decoding_flag << 16);

	WRITE_VREG(DECODE_MODE, decode_mode);
	WRITE_VREG(HEVC_DECODE_SIZE, 0);
	WRITE_VREG(HEVC_DECODE_COUNT, 0);
#ifdef DYN_CACHE
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5) {
		avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "HEVC DYN MCRCC\n");
		WRITE_VREG(HEVCD_IPP_DYN_CACHE, 0x2b);//enable new mcrcc
	}
#endif

	/*Send parser_cmd*/
	WRITE_VREG(HEVC_PARSER_CMD_WRITE, (1 << 16) | (0 << 0));
	for (i = 0; i < PARSER_CMD_NUMBER; i++)
		WRITE_VREG(HEVC_PARSER_CMD_WRITE, parser_cmd[i]);
	WRITE_VREG(HEVC_PARSER_CMD_SKIP_0, PARSER_CMD_SKIP_CFG_0);
	WRITE_VREG(HEVC_PARSER_CMD_SKIP_1, PARSER_CMD_SKIP_CFG_1);
	WRITE_VREG(HEVC_PARSER_CMD_SKIP_2, PARSER_CMD_SKIP_CFG_2);

	WRITE_VREG(HEVC_PARSER_IF_CONTROL,
		(1 << 9) | /* parser_alf_if_en*/
		/*  (1 << 8) |*/ /*sao_sw_pred_enable*/
		(1 << 5) | /*parser_sao_if_en*/
		(1 << 2) | /*parser_mpred_if_en*/
		(1 << 0) /*parser_scaler_if_en*/
	);

#ifdef MULTI_INSTANCE_SUPPORT
	WRITE_VREG(HEVC_MPRED_INT_STATUS, (1<<31));

	WRITE_VREG(HEVC_PARSER_RESULT_3, 0xffffffff);

	for (i = 0; i < 8; i++)
		data32 = READ_VREG(HEVC_MPRED_ABV_START_ADDR);

	WRITE_VREG(DOS_SW_RESET3, (1<<18)); /* reset mpred */
	WRITE_VREG(DOS_SW_RESET3, 0);
	WRITE_VREG(HEVC_MPRED_ABV_START_ADDR, data32);
	WRITE_VREG(HEVC_MPRED_ABV_START_ADDR, data32);
	WRITE_VREG(HEVC_MPRED_ABV_START_ADDR, data32);
#endif
	return;
}

#else
static
#endif
void avs3_init_decoder_hw(struct AVS3Decoder_s *dec)
{
	unsigned int data32;
	unsigned int decode_mode;
	int i;
	struct vdec_s *vdec = hw_to_vdec(dec);
	/*if (debug & AVS3_DBG_BUFMGR_MORE)
	pr_info("%s\n", __func__);*/
	if (!efficiency_mode) {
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
		if (vdec->is_scatter_input_mode) {
			data32 &= ~(1 << 24);
			data32 &= ~(1 << 21);
			data32 &= ~(1 << 4);
			data32 |= (1 << 2);
		}
		WRITE_VREG(HEVC_PARSER_INT_CONTROL, data32);

		WRITE_VREG(HEVC_SHIFT_CONTROL,
			(6 << 20) | /* emu_push_bits  (6-bits for AVS3)*/
			(0 << 19) | /* emu_3_enable, maybe turned on in microcode*/
			(0 << 18) | /* emu_2_enable, maybe turned on in microcode*/
			(0 << 17) | /* emu_1_enable, maybe turned on in microcode*/
			(0 << 16) | /* emu_0_enable, maybe turned on in microcode*/
			(0 << 14) | /*disable_start_code_protect*/
			(3 << 6) | /* sft_valid_wr_position*/
			(2 << 4) | /* emulate_code_length_sub_1*/
			(2 << 1) | /* start_code_length_sub_1*/
			(1 << 0)   /* stream_shift_enable*/
			);

		WRITE_VREG(HEVC_SHIFT_LENGTH_PROTECT,
			(0 << 30) |   /*data_protect_fill_00_enable*/
			(1 << 29)     /*data_protect_fill_ff_enable*/
			);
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

	data32 = READ_VREG(HEVC_SHIFT_STATUS);
	data32 = data32 |
		(0 << 1) |/*emulation_check_off VP9
			do not have emulation*/
		(1 << 0)/*startcode_check_on*/
		;
	WRITE_VREG(HEVC_SHIFT_STATUS, data32);

	WRITE_VREG(HEVC_DEC_STATUS_REG, 0);

	/*Initial IQIT_SCALELUT memory -- just to avoid X in simulation*/
	if (is_rdma_enable()) {
		WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) & (~(1<<2))));
		rdma_back_end_work(dec->rdma_phy_adr, RDMA_SIZE);
	} else {
		if (efficiency_mode)
			WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) | (1<<2)));
		else {
			if ((debug & AVS3_DBG_DISABLE_IQIT_SCALELUT_INIT) == 0) {
				WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) & (~(1<<2))));
				WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR, 0);/*cfg_p_addr*/
				for (i = 0; i < 1024; i++)
					WRITE_VREG(HEVC_IQIT_SCALELUT_DATA, 0);
			}
		}
	}

	if (!dec->m_ins_flag)
		decode_mode = DECODE_MODE_SINGLE;
	else if (vdec_frame_based(hw_to_vdec(dec)))
		decode_mode = DECODE_MODE_MULTI_FRAMEBASE;
	else
		decode_mode = DECODE_MODE_MULTI_STREAMBASE;
	if (dec->avs3_dec.bufmgr_error_flag &&
		(dec->error_handle_policy & 0x1)) {
		dec->bufmgr_error_count++;
		dec->avs3_dec.bufmgr_error_flag = 0;
		if (dec->bufmgr_error_count >
			(re_search_seq_threshold & 0xff)
			&& dec->frame_count >
			((re_search_seq_threshold >> 8) & 0xff)) {
			//struct avs3_decoder *avs3_dec = &dec->avs3_dec;
			dec->start_decoding_flag = 0;
			//avs3_dec->hd.vec_flag = 1;
			dec->skip_PB_before_I = 1;
			avs3_print(dec, 0,
				"!!Bufmgr error, search seq again (0x%x %d %d)\n",
				dec->error_handle_policy,
				dec->frame_count,
				dec->bufmgr_error_count);
			dec->bufmgr_error_count = 0;
		}
	}
#ifdef FOR_S5
	/*to do..*/
	dec->start_decoding_flag = 3;
#endif
	decode_mode |= (dec->start_decoding_flag << 16);
	WRITE_VREG(DECODE_MODE, decode_mode);
	WRITE_VREG(HEVC_DECODE_SIZE, 0);
	WRITE_VREG(HEVC_DECODE_COUNT, 0);
#ifdef DYN_CACHE
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5) {
		avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL, "HEVC DYN MCRCC\n");
		WRITE_VREG(HEVCD_IPP_DYN_CACHE, 0x2b);//enable new mcrcc}
	}
#endif

	if (is_need_send_parser_cmd()) {
		/*Send parser_cmd*/
		WRITE_VREG(HEVC_PARSER_CMD_WRITE, (1 << 16) | (0 << 0));
		for (i = 0; i < PARSER_CMD_NUMBER; i++)
			WRITE_VREG(HEVC_PARSER_CMD_WRITE, parser_cmd[i]);
		WRITE_VREG(HEVC_PARSER_CMD_SKIP_0, PARSER_CMD_SKIP_CFG_0);
		WRITE_VREG(HEVC_PARSER_CMD_SKIP_1, PARSER_CMD_SKIP_CFG_1);
		WRITE_VREG(HEVC_PARSER_CMD_SKIP_2, PARSER_CMD_SKIP_CFG_2);
	}
	WRITE_VREG(HEVC_PARSER_IF_CONTROL,
		(1 << 9) | /* parser_alf_if_en*/
		/* (1 << 8) |*/ /*sao_sw_pred_enable*/
		(1 << 5) | /*parser_sao_if_en*/
		(1 << 2) | /*parser_mpred_if_en*/
		(1 << 0) /*parser_scaler_if_en*/
	);

	/*AVS3 default seq_wq_matrix config*/

	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"Config AVS3 default seq_wq_matrix ...\n");
	/*4x4*/
		/* default seq_wq_matrix_4x4 begin address*/
	WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR, 64);
	for (i = 0; i < 16; i++)
		WRITE_VREG(HEVC_IQIT_SCALELUT_DATA, g_WqMDefault4x4[i]);

	/*8x8*/
	/*default seq_wq_matrix_8x8 begin address*/
	WRITE_VREG(HEVC_IQIT_SCALELUT_WR_ADDR, 0);
	for (i = 0; i < 64; i++)
		WRITE_VREG(HEVC_IQIT_SCALELUT_DATA, g_WqMDefault8x8[i]);

	WRITE_VREG(HEVCD_IPP_TOP_CNTL,
		(0 << 1) | /*enable ipp*/
		(1 << 0)   /*software reset ipp and mpp*/
		);
	WRITE_VREG(HEVCD_IPP_TOP_CNTL,
		(1 << 1) | /*enable ipp*/
		(0 << 0)   /*software reset ipp and mpp*/
		);
#if 0
/*AVS3_10B_NV21*/
	/*Enable NV21 reference read mode for MC*/
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
#endif
	/* Init dblk*/
	data32 = READ_VREG(HEVC_DBLK_CFGB);
	data32 |= (5 << 0);
	/* [3:0] cfg_video_type -> AVS3*/
#ifndef FOR_S5
	data32 &= (~0x300); /*[8]:first write enable (compress)
					[9]:double write enable (uncompress)*/
	if (get_double_write_mode(dec) == 0)
		data32 |= (0x1 << 8); /*enable first write*/
	else if (get_double_write_mode(dec) == 0x10)
		data32 |= (0x1 << 9); /*double write only*/
	else
		data32 |= ((0x1 << 8) | (0x1 << 9));
#endif
	WRITE_VREG(HEVC_DBLK_CFGB, data32);

	WRITE_VREG(HEVC_DBLK_CFG0, (1<<18) | (1 << 0)); /* [0] rst_sync*/
	avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
		"Bitstream level Init for DBLK .Done.\n");

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
		mcrcc_perfcount_reset(dec);
		decomp_perfcount_reset(dec);
	}

	return;
}

#ifdef CONFIG_HEVC_CLK_FORCED_ON
static void config_avs3_clk_forced_on(void)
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

static struct AVS3Decoder_s gAVS3Decoder;

static void avs3_local_uninit(struct AVS3Decoder_s *dec)
{
	dec->rpm_ptr = NULL;
	dec->lmem_ptr = NULL;
	if (dec->rpm_addr) {
		decoder_dma_free_coherent(dec->rpm_mem_handle,
			RPM_BUF_SIZE, dec->rpm_addr,
			dec->rpm_phy_addr);
		dec->rpm_addr = NULL;
	}

	if (dec->cuva_addr) {
		decoder_dma_free_coherent(dec->cuva_handle,
			dec->cuva_size, dec->cuva_addr,
			dec->cuva_phy_addr);
		dec->cuva_addr = NULL;
	}
#if (defined DEBUG_UCODE_LOG) || (defined DEBUG_CMD)
	if (dec->ucode_log_addr) {
		decoder_dma_free_coherent(dec->ucode_log_handle,
			UCODE_LOG_BUF_SIZE, dec->ucode_log_addr,
			dec->ucode_log_phy_addr);
		dec->ucode_log_addr = NULL;
	}
#endif
	if (dec->lmem_addr) {
			if (dec->lmem_phy_addr)
				decoder_dma_free_coherent(dec->lmem_phy_handle,
					LMEM_BUF_SIZE, dec->lmem_addr,
					dec->lmem_phy_addr);
		dec->lmem_addr = NULL;
	}

#ifdef AVS3_10B_MMU
	if (dec->frame_mmu_map_addr) {
		if (dec->frame_mmu_map_phy_addr)
			decoder_dma_free_coherent(dec->frame_mmu_map_handle,
				get_frame_mmu_map_size(), dec->frame_mmu_map_addr,
				dec->frame_mmu_map_phy_addr);
		dec->frame_mmu_map_addr = NULL;
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode) {
		if (dec->frame_mmu_map_phy_addr_1)
			decoder_dma_free_coherent(dec->frame_mmu_map_handle_1,
				get_frame_mmu_map_size(), dec->frame_mmu_map_addr_1,
				dec->frame_mmu_map_phy_addr_1);

		dec->frame_mmu_map_addr_1 = NULL;
	}
#endif
#endif

#ifdef AVS3_10B_MMU_DW
	if (dec->dw_frame_mmu_map_addr) {
		if (dec->dw_frame_mmu_map_phy_addr)
			decoder_dma_free_coherent(dec->frame_dw_mmu_map_handle,
				get_frame_mmu_map_size(), dec->dw_frame_mmu_map_addr,
				dec->dw_frame_mmu_map_phy_addr);
		dec->dw_frame_mmu_map_addr = NULL;
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode && dec->dw_frame_mmu_map_addr_1) {
		if (dec->dw_frame_mmu_map_phy_addr_1)
			decoder_dma_free_coherent(dec->frame_dw_mmu_map_handle_1,
				get_frame_mmu_map_size(), dec->dw_frame_mmu_map_addr_1,
				dec->dw_frame_mmu_map_phy_addr_1);

		dec->dw_frame_mmu_map_addr_1 = NULL;
	}
#endif
#endif

	if (dec->gvs)
		vfree(dec->gvs);
	dec->gvs = NULL;
	dec->mmu_enable = 0;
	dec->dw_mmu_enable = 0;
}

static int avs3_local_init(struct AVS3Decoder_s *dec)
{
	int ret = -1;
	struct BuffInfo_s *cur_buf_info = NULL;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	unsigned bufspec_index = 0;
	cur_buf_info = &dec->work_space_buf_store;
	if (force_bufspec) {
		bufspec_index = force_bufspec & 0xf;
		avs3_print(dec, 0, "force buffer spec %d\n", force_bufspec & 0xf);
	} else {
		if (hevc_is_support_4k()) {
			bufspec_index = 2;	/* 8k */
		} else
			bufspec_index = 0;/* 1080p */
	}
	avs3_print(dec, 0, "buffer spec %d\n", bufspec_index);
	memcpy(cur_buf_info, &amvavs3_workbuff_spec[bufspec_index],
		sizeof(struct BuffInfo_s));

	cur_buf_info->start_adr = dec->buf_start;
#ifndef AVS3_10B_MMU
	dec->mc_buf_spec.buf_end = dec->buf_start + dec->buf_size;
#endif

	init_buff_spec(dec, cur_buf_info);
	avs3_bufmgr_init(&dec->avs3_dec);
	//init_avs3_decoder(&dec->avs3_dec);
	dec->avs3_dec.index = dec->index;
#ifdef AVS3_10B_MMU
	avs3_dec_init(dec, cur_buf_info, NULL);
#else
	dec->mc_buf_spec.buf_start = (cur_buf_info->end_adr + 0xffff)
		& (~0xffff);
	dec->mc_buf_spec.buf_size = (dec->mc_buf_spec.buf_end
		- dec->mc_buf_spec.buf_start);
	if (debug) {
		avs3_print(dec, 0, "dec->mc_buf_spec.buf_start %x-%x\n",
			dec->mc_buf_spec.buf_start,
			dec->mc_buf_spec.buf_start +
			dec->mc_buf_spec.buf_size);
	}
	avs3_dec_init(dec, cur_buf_info, &dec->mc_buf_spec);
#endif
	dec->pic_list_init_flag = 0;
	if ((buf_alloc_width & buf_alloc_height) == 0) {
		if (!hevc_is_support_4k()
			&& (buf_alloc_width > 1920 &&  buf_alloc_height > 1088)) {
			buf_alloc_width = 1920;
			buf_alloc_height = 1088;
		} else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) {
			buf_alloc_width = 3840;
			buf_alloc_height = 2160;
		}
	}

	dec->init_pic_w = buf_alloc_width ? buf_alloc_width :
		(dec->vavs3_amstream_dec_info.width ?
		dec->vavs3_amstream_dec_info.width :
		dec->work_space_buf->max_width);
	dec->init_pic_h = buf_alloc_height ? buf_alloc_height :
		(dec->vavs3_amstream_dec_info.height ?
		dec->vavs3_amstream_dec_info.height :
		dec->work_space_buf->max_height);

	avs3_print(dec, 0, "init_pic_w %d init_pic_h %d\n", dec->init_pic_w, dec->init_pic_h);

	pts_unstable = ((unsigned long)(dec->vavs3_amstream_dec_info.param)
			& 0x40) >> 6;

	if ((debug & AVS3_DBG_SEND_PARAM_WITH_REG) == 0) {
		dec->rpm_addr = decoder_dma_alloc_coherent(&dec->rpm_mem_handle,
			RPM_BUF_SIZE,
			&dec->rpm_phy_addr, "AVS3_RPM_BUF");
		if (dec->rpm_addr == NULL) {
			avs3_err(dec, 0, "%s: failed to alloc rpm buffer\n", __func__);
			return -1;
		}
		avs3_print(dec, AVS3_DBG_BUFMGR,
			"rpm_phy_addr %x\n", (u32) dec->rpm_phy_addr);
		dec->rpm_ptr = dec->rpm_addr;
	}

	if (cuva_buf_size > 0) {
		dec->cuva_size = AUX_BUF_ALIGN(cuva_buf_size);

		dec->cuva_addr = decoder_dma_alloc_coherent(&dec->cuva_handle,
				dec->cuva_size, &dec->cuva_phy_addr, "AVS3_CUVA_BUF");
			avs3_print(dec, AVS3_DBG_BUFMGR,
			"%s, cuva_size = %d cuva_phy_addr %x dec->cuva_addr = %px\n",
			__func__, dec->cuva_size, (u32)dec->cuva_phy_addr, dec->cuva_addr);
		if (dec->cuva_addr == NULL) {
			avs3_err(dec, 0, "%s: failed to alloc cuva buffer\n", __func__);
			return -1;
		}
	}
#if (defined DEBUG_UCODE_LOG) || (defined DEBUG_CMD)
	//if (udebug_flag & 0x8) {
		dec->ucode_log_addr = decoder_dma_alloc_coherent(&dec->ucode_log_handle,
				UCODE_LOG_BUF_SIZE, &dec->ucode_log_phy_addr, "AVS3_UCODE_LOG_BUF");
		if (dec->ucode_log_addr == NULL) {
			dec->ucode_log_phy_addr = 0;
		}
		avs3_print(dec, 0, "%s: alloc ucode log buffer %p\n",
			__func__, dec->ucode_log_addr);
	//}
#endif
	dec->lmem_addr = decoder_dma_alloc_coherent(&dec->lmem_phy_handle,
			LMEM_BUF_SIZE,
			&dec->lmem_phy_addr, "AVS3_LMEM_BUF");
	if (dec->lmem_addr == NULL) {
		avs3_err(dec, 0, "%s: failed to alloc lmem buffer\n", __func__);
		return -1;
	} else
		avs3_print(dec, AVS3_DBG_BUFMGR,
			"%s, lmem_phy_addr %x\n",
			__func__, (u32)dec->lmem_phy_addr);
	dec->lmem_ptr = dec->lmem_addr;

#ifdef NEW_FB_CODE
	avs3_dec->wait_working_buf = 0;
	avs3_dec->front_pause_flag = 0; /*multi pictures in one packe*/
	if (dec->front_back_mode) {
		avs3_dec->frontend_decoded_count = 0;
		avs3_dec->backend_decoded_count = 0;
		avs3_dec->fb_wr_pos = 0;
		avs3_dec->fb_rd_pos = 0;
		if (!dec->reset_flag) {
			init_fb_bufstate(dec);
			avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
				"copy loopbuf fr to next_bk[fb_wr_pos=%d]\n",avs3_dec->fb_wr_pos);
			copy_loopbufs_ptr(&avs3_dec->next_bk[avs3_dec->fb_wr_pos], &avs3_dec->fr);
		}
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

static void set_canvas(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic)
{
	int canvas_w = ALIGN(pic->width, 64)/4;
	int canvas_h = ALIGN(pic->height, 32)/4;
	int blkmode = mem_map_mode;
	struct vdec_s *vdec = hw_to_vdec(dec);
	/*CANVAS_BLKMODE_64X32*/
	if (pic->double_write_mode) {
		canvas_w = pic->width /
			get_double_write_ratio(pic->double_write_mode);
		canvas_h = pic->height /
			get_double_write_ratio(pic->double_write_mode);
		/*sao_crtl1 aligned with 64*/
		canvas_w = ALIGN(canvas_w, 64);
		canvas_h = ALIGN(canvas_h, 32);

		if (vdec->parallel_dec == 1) {
			if (pic->y_canvas_index == -1)
				pic->y_canvas_index = vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
			if (pic->uv_canvas_index == -1)
				pic->uv_canvas_index = vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
		} else {
			pic->y_canvas_index = 128 + pic->index * 2;
			pic->uv_canvas_index = 128 + pic->index * 2 + 1;
		}

		config_cav_lut_ex(pic->y_canvas_index,
			pic->dw_y_adr, canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, 0, VDEC_HEVC);
		config_cav_lut_ex(pic->uv_canvas_index,
			pic->dw_u_v_adr,	canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, 0, VDEC_HEVC);
#ifdef MULTI_INSTANCE_SUPPORT
		pic->canvas_config[0].phy_addr = pic->dw_y_adr;
		pic->canvas_config[0].width = canvas_w;
		pic->canvas_config[0].height = canvas_h;
		pic->canvas_config[0].block_mode = blkmode;
		pic->canvas_config[0].endian = 0;
		pic->canvas_config[0].bit_depth = is_dw_p010(dec);

		pic->canvas_config[1].phy_addr = pic->dw_u_v_adr;
		pic->canvas_config[1].width = canvas_w;
		pic->canvas_config[1].height = canvas_h;
		pic->canvas_config[1].block_mode = blkmode;
		pic->canvas_config[1].endian = 0;
		pic->canvas_config[1].bit_depth = is_dw_p010(dec);

		decoder_trace(dec->trace.set_canvas0_addr, pic->canvas_config[0].phy_addr, TRACE_BUFFER);
#endif
	} else {
#ifndef AVS3_10B_MMU
		if (vdec->parallel_dec == 1) {
			if (pic->y_canvas_index == -1)
				pic->y_canvas_index = vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
			if (pic->uv_canvas_index == -1)
				pic->uv_canvas_index = vdec->get_canvas_ex(CORE_MASK_HEVC, vdec->id);
		} else {
			pic->y_canvas_index = 128 + pic->index;
			pic->uv_canvas_index = 128 + pic->index;
		}

		config_cav_lut_ex(pic->y_canvas_index,
			pic->mc_y_adr, canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, 0, VDEC_HEVC);
		config_cav_lut_ex(pic->uv_canvas_index,
			pic->mc_u_v_adr,canvas_w, canvas_h,
			CANVAS_ADDR_NOWRAP, blkmode, 0, VDEC_HEVC);

		decoder_trace(dec->trace.set_canvas0_addr, spec2canvas(pic), TRACE_BUFFER);
#endif
	}

	if (pic->triple_write_mode) {
		canvas_w = pic->width /
			get_double_write_ratio(pic->triple_write_mode & 0xf);	//same ratio with double write
		canvas_h = pic->height /
			get_double_write_ratio(pic->triple_write_mode & 0xf);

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
		pic->tw_canvas_config[0].phy_addr = pic->tw_y_adr;
		pic->tw_canvas_config[0].width = canvas_w;
		pic->tw_canvas_config[0].height = canvas_h;
		pic->tw_canvas_config[0].block_mode = blkmode;
		pic->tw_canvas_config[0].endian     = 0;
		pic->tw_canvas_config[0].bit_depth   = is_tw_p010(dec);

		pic->tw_canvas_config[1].phy_addr = pic->tw_u_v_adr;
		pic->tw_canvas_config[1].width = canvas_w;
		pic->tw_canvas_config[1].height = canvas_h;
		pic->tw_canvas_config[1].block_mode = blkmode;
		pic->tw_canvas_config[1].endian     = 0;
		pic->tw_canvas_config[1].bit_depth   = is_tw_p010(dec);
	}
}

static void set_frame_info(struct AVS3Decoder_s *dec, struct vframe_s *vf)
{
	struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int vf_dur = ctx->duration;
	unsigned int ar = 0;
	unsigned int pixel_ratio = 0;

	vf->duration = vf_dur ? vf_dur : dec->frame_dur;
	vf->duration_pulldown = 0;
	vf->flag = 0;

	if (dec->last_dur != dec->frame_dur) {
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
			"decoder duration change old: %d new: %d\n", dec->last_dur, dec->frame_dur);
		dec->last_dur = dec->frame_dur;
		v4l_avs3_collect_stream_info(hw_to_vdec(dec), dec, NULL);
	}

	vf->prop.master_display_colour = dec->vf_dp;
	if (dec->hdr_flag & HDR_CUVA_MASK)
		dec->video_signal_type |= 1 << 31;
	vf->signal_type = dec->video_signal_type;

	avs3_print(dec, AVS3_DBG_HDR_INFO,
			"signal_type 0x%x \n",
			vf->signal_type);

	pixel_ratio = dec->vavs3_amstream_dec_info.ratio;

	if (dec->vavs3_ratio == 0) {
		/* always stretch to 16:9 */
		vf->ratio_control |= (0x90 <<
				DISP_RATIO_ASPECT_RATIO_BIT);
		vf->sar_width = 1;
		vf->sar_height = 1;
	} else {
		switch (pixel_ratio) {
		case 1:
			vf->sar_width = 1;
			vf->sar_height = 1;
			ar = (vf->height * dec->vavs3_ratio) / vf->width;
			break;
		case 2:
			vf->sar_width = 4;
			vf->sar_height = 3;
			ar = (vf->height * 3 * dec->vavs3_ratio) / (vf->width * 4);
			break;
		case 3:
			vf->sar_width = 16;
			vf->sar_height = 9;
			ar = (vf->height * 9 * dec->vavs3_ratio) / (vf->width * 16);
			break;
		case 4:
			vf->sar_width = 221;
			vf->sar_height = 100;
			ar = (vf->height * 100 * dec->vavs3_ratio) / (vf->width *
					221);
			break;
		default:
			vf->sar_width = 1;
			vf->sar_height = 1;
			ar = (vf->height * dec->vavs3_ratio) / vf->width;
			break;
		}
	}

	ar = min_t(u32, ar, DISP_RATIO_ASPECT_RATIO_MAX);
	vf->ratio_control = (ar << DISP_RATIO_ASPECT_RATIO_BIT);

	if (dec->vf_dp.present_flag) {
		struct aml_vdec_hdr_infos hdr;
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(dec->v4l2_ctx);

		memset(&hdr, 0, sizeof(hdr));
		hdr.signal_type = vf->signal_type;
		hdr.color_parms = dec->vf_dp;
		vdec_v4l_set_hdr_infos(ctx, &hdr);
	}
	vf->sidebind_type = dec->sidebind_type;
	vf->sidebind_channel_id = dec->sidebind_channel_id;
	vf->codec_vfmt = VFORMAT_AVS3;

	return;
}

static int vavs3_vf_states(struct vframe_states *states, void *op_arg)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)op_arg;

	states->vf_pool_size = VF_POOL_SIZE;
	states->buf_free_num = kfifo_len(&dec->newframe_q);
	states->buf_avail_num = kfifo_len(&dec->display_q);

	if (step == 2)
		states->buf_avail_num = 0;
	return 0;
}

static struct vframe_s *vavs3_vf_peek(void *op_arg)
{
	struct vframe_s *vf;
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)op_arg;
	if (step == 2)
		return NULL;

	if (force_disp_pic_index & 0x100) {
		if (force_disp_pic_index & 0x200)
			return NULL;
		return &dec->vframe_dummy;
	}

	if (kfifo_len(&dec->display_q) > VF_POOL_SIZE) {
		avs3_print(dec, AVS3_DBG_BUFMGR,
			"kfifo len:%d invalid, peek error\n",
			kfifo_len(&dec->display_q));
		return NULL;
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode) {
		struct vframe_s *vf_tmp;
		if (kfifo_peek(&dec->display_q, &vf_tmp) && vf_tmp) {
				uint8_t index = vf_tmp->index & 0xff;
				struct avs3_frame_s *pic = get_pic_by_index(dec, index);
				if (!pic->back_done_mark) {
					return NULL;
				}
		} else
			return NULL;
	}
#endif

	if (kfifo_peek(&dec->display_q, &vf)) {
		return vf;
	}

	return NULL;
}

static struct avs3_frame_s *get_pic_by_index(
	struct AVS3Decoder_s *dec, int index)
{
	struct avs3_frame_s *pic = NULL;

	if ((index >= 0) && (index < dec->avs3_dec.max_pb_size))
		pic = &dec->avs3_dec.pic_pool[index].buf_cfg;
	return pic;
}


static void fill_frame_info(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic, unsigned int framesize, unsigned int pts);

static struct vframe_s *vavs3_vf_get(void *op_arg)
{
	struct vframe_s *vf;
	struct vdec_s *vdec = op_arg;
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)dec->v4l2_ctx;
	if (step == 2)
		return NULL;
	else if (step == 1)
			step = 2;

	if (force_disp_pic_index & 0x100) {
		int idx = force_disp_pic_index & 0xff;
		struct avs3_frame_s *pic = get_pic_by_index(dec, idx);

		if (pic == NULL)
			return NULL;
		if (force_disp_pic_index & 0x200)
			return NULL;

		vf = &dec->vframe_dummy;

		set_vframe(dec, vf, pic, 1);

		force_disp_pic_index |= 0x200;
		return vf;
	}

	if (kfifo_get(&dec->display_q, &vf)) {
		uint8_t index = vf->index & 0xff;
		struct vdec_s *vdec = hw_to_vdec(dec);

		decoder_trace(dec->trace.vf_get_name, (long)vf, TRACE_BUFFER);
		decoder_trace(dec->trace.disp_q_name, kfifo_len(&dec->display_q), TRACE_BUFFER);
#ifdef MULTI_INSTANCE_SUPPORT
		decoder_trace(dec->trace.set_canvas0_addr, vf->canvas0_config[0].phy_addr, TRACE_BUFFER);
#else
		decoder_trace(dec->trace.get_canvas0_addr, vf->canvas0Addr, TRACE_BUFFER);
#endif

		if (index < dec->avs3_dec.max_pb_size ||
			(vf->type & VIDTYPE_V4L_EOS)) {
			struct avs3_frame_s *pic = get_pic_by_index(dec, index);

			if (pic == NULL &&
				(debug & AVS3_DBG_PIC_LEAK)) {
				int i;
				avs3_print(dec, 0,
				"%s error index 0x%x pic not exist\n",
				__func__, index);
				print_pic_pool(&dec->avs3_dec, "");
				for (i = 0; i < 10; i++) {
					pic = get_pic_by_index(dec, index);
					avs3_print(dec, 0, "pic = %p\n", pic);
				}

				if (debug & AVS3_DBG_PIC_LEAK)
					debug |= AVS3_DBG_PIC_LEAK_WAIT;
				return NULL;
			}

			vf->vf_ud_param.magic_code = UD_MAGIC_CODE;
			vf->vf_ud_param.ud_param.buf_len = 0;
			vf->vf_ud_param.ud_param.pbuf_addr = NULL;
			vf->vf_ud_param.ud_param.instance_id = vdec->afd_video_id;

			vf->vf_ud_param.ud_param.meta_info.duration = vf->duration;
			vf->vf_ud_param.ud_param.meta_info.flags = (VFORMAT_AVS3 << 3);
			vf->vf_ud_param.ud_param.meta_info.vpts = vf->pts;
			if (vf->pts)
				vf->vf_ud_param.ud_param.meta_info.vpts_valid = 1;

			if (!ctx->enable_di_post)
				vf->frame_index = atomic_read(&dec->vf_get_count);
			else {
				ctx->bm.get_bm_frm_cnt(&ctx->bm, vf);
				ctx->bm.frm_cnt++;
			}

			if (pic && (!(pic->error_mark) || !(dec->error_handle_policy & 0x4)))
				atomic_add(1, &dec->vf_get_count);
			else
				atomic_dec(&dec->vf_pre_count);

			kfifo_put(&dec->newframe_q, (const struct vframe_s *)vf);
			decoder_trace(dec->trace.new_q_name, kfifo_len(&dec->newframe_q), TRACE_BUFFER);

			if (pic)
				avs3_print(dec, AVS3_DBG_BUFMGR,
				"%s vf %p pic %p index 0x%x getcount %d poc %d type 0x%x w/h/depth %d/%d/0x%x, compHeadAddr 0x%08x, pts %d, %lld, timestamp %llu, decoded_lcu %d\n",
				__func__, vf, pic, index,
				//pic->imgtr_fwRefDistance_bak,
				dec->vf_get_count,
				pic->poc,
				vf->type,
				vf->width, vf->height,
				vf->bitdepth,
				vf->compHeadAddr,
				vf->pts,
				vf->pts_us64,
				vf->timestamp,
				pic->decoded_lcu);
			if (dec->front_back_mode == 1)
				decoder_do_frame_check(hw_to_vdec(dec), vf);
#ifdef NEW_FB_CODE
			if ((pic != NULL) &&(dec->front_back_mode == 1)) {
				fill_frame_info(dec, pic, 0, vf->pts);
				vdec_fill_vdec_frame(vdec, &pic->vqos, dec->gvs, vf, pic->hw_decode_time);
			}
#endif
			return vf;
		}
	}
	return NULL;
}

static void avs3_recycle_dec_resource(void *priv,
	struct aml_buf *aml_buf)
{
}

static void vavs3_vf_put(struct vframe_s *vf, void *op_arg)
{
	struct vdec_s *vdec = op_arg;
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = dec->v4l2_ctx;
	struct aml_buf *aml_buf;
	uint8_t index;

	if (vf == (&dec->vframe_dummy))
		return;

	if (!vf)
		return;

	aml_buf = (struct aml_buf *)vf->v4l_mem_handle;
	aml_buf_put_ref(&ctx->bm, aml_buf);
	avs3_recycle_dec_resource(dec, aml_buf);

	index = vf->index & 0xff;

	decoder_trace(dec->trace.vf_put_name, (long)vf, TRACE_BUFFER);
#ifdef MULTI_INSTANCE_SUPPORT
	decoder_trace(dec->trace.put_canvas0_addr, vf->canvas0_config[0].phy_addr, TRACE_BUFFER);
#else
	decoder_trace(dec->trace.put_canvas0_addr, vf->canvas0Addr, TRACE_BUFFER);
#endif

	if (index < dec->avs3_dec.max_pb_size) {
		if (dec->wait_buf)
			WRITE_VREG(dec->ASSIST_MBOX0_IRQ_REG, 0x1);
	}

#ifdef MULTI_INSTANCE_SUPPORT
	vdec_up(vdec);
#endif
}

static int vavs3_event_cb(int type, void *data, void *private_data)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)private_data;

	if (type & VFRAME_EVENT_RECEIVER_REQ_STATE) {
		struct provider_state_req_s *req =
			(struct provider_state_req_s *)data;
		if (req->req_type == REQ_STATE_SECURE)
			req->req_result[0] = vdec_secure(hw_to_vdec(dec));
		else
			req->req_result[0] = 0xffffffff;
	} else if (type & VFRAME_EVENT_RECEIVER_GET_AUX_DATA) {
		struct provider_aux_req_s *req =
			(struct provider_aux_req_s *)data;
		unsigned char index;
		unsigned long flags;
		struct avs3_frame_s *pic = NULL;

		if (!req->vf) {
			req->aux_size = atomic_read(&dec->vf_put_count);
			return 0;
		}
		lock_buffer(dec, flags);
		index = req->vf->index & 0xff;
		req->aux_buf = NULL;
		req->aux_size = 0;
		req->format = VFORMAT_AVS3;
		if (index < dec->avs3_dec.max_pb_size) {
			pic = get_pic_by_index(dec, index);
			req->aux_buf = pic->cuva_data_buf;
			req->aux_size = pic->cuva_data_size;
		}
		unlock_buffer(dec, flags);

		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"%s pic 0x%p index %d =>size %d\n",
			__func__, pic, index, req->aux_size);
	}

	return 0;
}

/*
static struct avs3_frame_s *get_disp_pic(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct avs3_frame_s *pic = NULL;
	int32_t j;
	int32_t pre_disp_count_min = 0x7fffffff;
	for (j = 0; j < avs3_dec->ref_maxbuffer; j++) {
		if (avs3_dec->fref[j]->to_prepare_disp &&
			avs3_dec->fref[j]->to_prepare_disp <
			pre_disp_count_min) {
			pre_disp_count_min =
				avs3_dec->fref[j]->to_prepare_disp;
			pic = avs3_dec->fref[j];
		}
	}
	if (pic)
		pic->to_prepare_disp = 0;

	return pic;

}
*/

static void v4l_avs3_update_frame_info(struct AVS3Decoder_s *dec, struct vframe_s *vf,
	struct avs3_frame_s *pic_config)
{
	struct aml_vcodec_ctx *ctx = dec->v4l2_ctx;
	struct dec_frame_info_s frm_info = {0};

	memcpy(&(frm_info.qos), &(pic_config->vqos), sizeof(struct vframe_qos_s));

	frm_info.frame_size = pic_config->frame_size;
	frm_info.offset = pic_config->stream_offset;
	frm_info.frame_poc = pic_config->poc;
	frm_info.type = pic_config->slice_type;
	frm_info.error_flag = pic_config->error_mark;
	frm_info.decode_time_cost = pic_config->hw_decode_time;
	frm_info.pic_height = dec->frame_width;
	frm_info.pic_width = dec->frame_width;
	frm_info.signal_type = dec->video_signal_type;
	frm_info.bitrate = dec->gvs->bit_rate;
	frm_info.status = dec->gvs->status;
	frm_info.ratio_control = dec->gvs->ratio_control;

	if (vf) {
		frm_info.ext_signal_type = vf->ext_signal_type;
		frm_info.vf_type = vf->type;
		frm_info.timestamp = vf->timestamp;
		frm_info.pts = vf->pts;
		frm_info.pts_us64 = vf->pts_us64;
	}
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_FRAME, &frm_info);
}

static void fill_frame_info(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic, unsigned int framesize, unsigned int pts)
{
	struct vdec_s *vdec = hw_to_vdec(dec);

	if (pic->slice_type == SLICE_I)
		pic->vqos.type = 1;
	else if (pic->slice_type == SLICE_P)
		pic->vqos.type = 2;
	else if (pic->slice_type == SLICE_B)
		pic->vqos.type = 3;

	if (input_frame_based(hw_to_vdec(dec)))
		pic->vqos.size = pic->frame_size;
	else {
		if (!((vdec->vbuf.no_parser == 0) || (vdec->vbuf.use_ptsserv))
			&& vdec_stream_based(vdec))
			pic->vqos.size = pic->stream_size;
		else if (framesize == 0)
			pic->vqos.size = pic->stream_size;
		else
			pic->vqos.size = framesize;
	}

	if (pic->error_mark)
		pic->vqos.decode_buffer = 3;
	else
		pic->vqos.decode_buffer = 0;

	pic->vqos.num++;
	pic->vqos.pts = pts;

	if (debug & AVS3_DBG_QOS_INFO) {
		avs3_print(dec, 0, "slice:%d, poc:%d, size %d, decode_buffer %d, time %dus\n",
			pic->vqos.type, pic->poc, pic->vqos.size, pic->vqos.decode_buffer, pic->hw_decode_time);
		avs3_print(dec, 0, "mv: max:%d, avg:%d, min:%d\n",
			pic->vqos.max_mv,
			pic->vqos.avg_mv,
			pic->vqos.min_mv);

		avs3_print(dec, 0, "qp: max:%d, avg:%d, min:%d\n",
			pic->vqos.max_qp,
			pic->vqos.avg_qp,
			pic->vqos.min_qp);

		avs3_print(dec, 0, "skip: max:%d, avg:%d, min:%d\n",
			pic->vqos.max_skip,
			pic->vqos.avg_skip,
			pic->vqos.min_skip);
	}

	return ;
}

static void set_vframe(struct AVS3Decoder_s *dec,
	struct vframe_s *vf, struct avs3_frame_s *pic, u8 dummy)
{
	u32 stream_offset = pic->stream_offset;
	unsigned int frame_size = 0;
	int pts_discontinue;
	struct vdec_s *vdec = hw_to_vdec(dec);
	struct aml_vcodec_ctx * v4l2_ctx = dec->v4l2_ctx;
	ulong nv_order = VIDTYPE_VIU_NV21;

	avs3_print(dec, AVS3_DBG_BUFMGR,
		"%s index = %d\n",
		__func__, pic->index);

	if ((pic->double_write_mode && (pic->double_write_mode & 0x20) == 0) ||
		pic->triple_write_mode)
		set_canvas(dec, pic);

	display_frame_count[dec->index]++;

	if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12) ||
		(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12M)) {
		nv_order = VIDTYPE_VIU_NV12;
	}
	if (!dummy) {
		vf->v4l_mem_handle = dec->m_BUF[pic->BUF_index].v4l_ref_buf_addr;

#ifdef MULTI_INSTANCE_SUPPORT
		if (vdec_frame_based(vdec)) {
			vf->pts = pic->pts;
			vf->pts_us64 = pic->pts64;
			vf->timestamp = pic->timestamp;
		} else {
#endif
			if ((vdec->vbuf.no_parser == 0) || (vdec->vbuf.use_ptsserv)) {
			/* if (pts_lookup_offset(PTS_TYPE_VIDEO,
				stream_offset, &vf->pts, 0) != 0) { */
				if (pts_lookup_offset_us64
					(PTS_TYPE_VIDEO, stream_offset,
					&vf->pts, &frame_size, 0,
					 &vf->pts_us64) != 0) {
#ifdef DEBUG_PTS
					dec->pts_missed++;
#endif
					vf->pts = 0;
					vf->pts_us64 = 0;
				}
			}
		}
#ifdef DEBUG_PTS
		else
			dec->pts_hit++;
#endif
		if (pts_unstable)
			dec->pts_mode = PTS_NONE_REF_USE_DURATION;

#ifdef NEW_FB_CODE
		if (dec->front_back_mode != 1)
#endif
		fill_frame_info(dec, pic, frame_size, vf->pts);

		if ((dec->pts_mode == PTS_NORMAL) && (vf->pts != 0)
			&& dec->get_frame_dur) {
			int pts_diff = (int)vf->pts - dec->last_lookup_pts;

			if (pts_diff < 0) {
				dec->pts_mode_switching_count++;
				dec->pts_mode_recovery_count = 0;

				if (dec->pts_mode_switching_count >=
					PTS_MODE_SWITCHING_THRESHOLD) {
					dec->pts_mode =
						PTS_NONE_REF_USE_DURATION;
					avs3_print(dec, 0, "HEVC: switch to n_d mode.\n");
				}

			} else {
				int p = PTS_MODE_SWITCHING_RECOVERY_THRESHOLD;
				dec->pts_mode_recovery_count++;
				if (dec->pts_mode_recovery_count > p) {
					dec->pts_mode_switching_count = 0;
					dec->pts_mode_recovery_count = 0;
				}
			}
		}

		pts_discontinue =
			(abs(dec->last_pts  - vf->pts) >=
				tsync_vpts_discontinuity_margin());

		if (vf->pts != 0)
			dec->last_lookup_pts = vf->pts;

		if ((dec->pts_mode == PTS_NONE_REF_USE_DURATION)
			&& ((pic->slice_type != I_IMG) || (!pts_discontinue &&
			!first_pts_checkin_complete(PTS_TYPE_AUDIO))))
			vf->pts = dec->last_pts + DUR2PTS(dec->frame_dur);
		dec->last_pts = vf->pts;

		if (vf->pts_us64 != 0)
			dec->last_lookup_pts_us64 = vf->pts_us64;

		if ((dec->pts_mode == PTS_NONE_REF_USE_DURATION)
			&& ((pic->slice_type != I_IMG) || (!pts_discontinue &&
			!first_pts_checkin_complete(PTS_TYPE_AUDIO)))) {
			vf->pts_us64 =
				dec->last_pts_us64 +
				(DUR2PTS(dec->frame_dur) * 100 / 9);
		}

		dec->last_pts_us64 = vf->pts_us64;
		avs3_print(dec, AVS3_DBG_OUT_PTS,
			"avs3 dec out pts: vf->pts=%d, vf->pts_us64 = %lld\n",
			vf->pts, vf->pts_us64);
	}

	vf->index = 0xff00 | pic->index;
	vf->dec_set_screen_mode = vdec->screen_mode;

	if (pic->double_write_mode & 0x10) {
		/* double write only */
		vf->compBodyAddr = 0;
		vf->compHeadAddr = 0;
	} else {
#ifdef AVS3_10B_MMU
		vf->compBodyAddr = 0;
		vf->compHeadAddr = pic->header_adr;
#ifdef AVS3_10B_MMU_DW
		vf->dwBodyAddr = 0;
		vf->dwHeadAddr = 0;
		if (pic->double_write_mode & 0x20) {
			u32 mode = pic->double_write_mode & 0xf;
			if (mode == 5 || mode == 3)
				vf->dwHeadAddr = pic->dw_header_adr;
			else if ((mode == 1 || mode == 2 || mode == 4)
				&& ((debug & AVS3_DBG_OUT_PTS) == 0)) {
				vf->compHeadAddr = pic->dw_header_adr;
				avs3_print(dec, 0, "Use dw mmu for display\n");
			}
		}
#endif

#else
		vf->compBodyAddr = pic->mc_y_adr; /*body adr*/
		vf->compHeadAddr = pic->mc_y_adr + pic->comp_body_size;
#endif
	}
	if (pic->double_write_mode &&
		((pic->double_write_mode & 0x20) == 0)) {
		vf->type = VIDTYPE_PROGRESSIVE |
			VIDTYPE_VIU_FIELD;
		vf->type |= nv_order;
		if ((pic->double_write_mode != 16) &&
			((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) ||
			!IS_8K_SIZE(pic->width, pic->height))) {
			vf->type |= VIDTYPE_COMPRESS;
#ifdef AVS3_10B_MMU
			vf->type |= VIDTYPE_SCATTER;
#endif
		}
#ifdef MULTI_INSTANCE_SUPPORT
		if (dec->m_ins_flag) {
				vf->canvas0Addr = vf->canvas1Addr = -1;
				vf->plane_num = 2;
				vf->canvas0_config[0] =
					pic->canvas_config[0];
				vf->canvas0_config[1] =
					pic->canvas_config[1];

				vf->canvas1_config[0] =
					pic->canvas_config[0];
				vf->canvas1_config[1] =
					pic->canvas_config[1];

		} else
#endif
			vf->canvas0Addr = vf->canvas1Addr =
				spec2canvas(pic);
	} else {
		vf->canvas0Addr = vf->canvas1Addr = 0;
		vf->type = VIDTYPE_COMPRESS | VIDTYPE_VIU_FIELD;
#ifdef AVS3_10B_MMU
		vf->type |= VIDTYPE_SCATTER;
#endif
	}

	switch (pic->depth) {
	case AVS3_BITS_8:
		vf->bitdepth = BITDEPTH_Y8 |
			BITDEPTH_U8 | BITDEPTH_V8;
		break;
	case AVS3_BITS_10:
	case AVS3_BITS_12:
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
	if (pic->depth == AVS3_BITS_8)
		vf->bitdepth |= BITDEPTH_SAVING_MODE;

	set_frame_info(dec, vf);
	/* if ((vf->width!=pic->width)|
		(vf->height!=pic->height)) */
	/* pr_info("aaa: %d/%d, %d/%d\n",
		vf->width,vf->height, pic->width,
		pic->height); */
	vf->width = pic->width /
		get_double_write_ratio(pic->double_write_mode);
	vf->height = pic->height /
		get_double_write_ratio(pic->double_write_mode);
	if (force_w_h != 0) {
		vf->width = (force_w_h >> 16) & 0xffff;
		vf->height = force_w_h & 0xffff;
	}
	if ((pic->double_write_mode & 0x20) &&
		((pic->double_write_mode & 0xf) == 2 ||
		(pic->double_write_mode & 0xf) == 4)) {
		vf->compWidth = pic->width /
			get_double_write_ratio(
				pic->double_write_mode & 0xf);
		vf->compHeight = pic->height /
			get_double_write_ratio(
				pic->double_write_mode & 0xf);
	} else {
		vf->compWidth = pic->width;
		vf->compHeight = pic->height;
	}

	if (!pic->double_write_mode && pic->triple_write_mode) {
		vf->type |= nv_order;
		vf->type |= VIDTYPE_PROGRESSIVE |
			VIDTYPE_VIU_FIELD |
			VIDTYPE_COMPRESS |
			VIDTYPE_SCATTER;
		vf->plane_num = 2;
		vf->canvas0Addr = vf->canvas1Addr = -1;
		vf->canvas0_config[0] = pic->tw_canvas_config[0];
		vf->canvas0_config[1] = pic->tw_canvas_config[1];
		vf->canvas1_config[0] = pic->tw_canvas_config[0];
		vf->canvas1_config[1] = pic->tw_canvas_config[1];
		vf->width = pic->width /
			get_double_write_ratio(pic->triple_write_mode & 0xf);	//tw same ratio defined with dw
		vf->height = pic->height /
			get_double_write_ratio(pic->triple_write_mode & 0xf);
		avs3_print(dec, AVS3_DBG_BUFMGR,
			"output triple write w %d, h %d, bitdepth %s\n",
			vf->width, vf->height,
			vf->canvas0_config[0].bit_depth?"10":"8");
	}

	if (force_fps & 0x100) {
		u32 rate = force_fps & 0xff;
		if (rate)
			vf->duration = 96000/rate;
		else
			vf->duration = 0;
	}

	if (vdec_stream_based(vdec)) {
		/* lookup by decoder */
		u64 frame_type = 0;
		struct checkoutptsoffset pts_st;
		u64 dur_offset = vf->duration;

		if (pic->slice_type == I_IMG)
			frame_type = KEYFRAME_FLAG;
		else if ((pic->slice_type == P_IMG) ||
			(pic->slice_type == F_IMG))
			frame_type = PFRAME_FLAG;
		else if (pic->slice_type == B_IMG)
			frame_type = BFRAME_FLAG;

		dur_offset = ((dur_offset << 32 | (frame_type << PTS_US64_FRAME_TYPE_SHIFT)) & 0xffffffff00000000) | stream_offset;

		if (!v4l2_ctx->pts_serves_ops->checkout(v4l2_ctx->ptsserver_id, dur_offset, &pts_st)) {
			vf->pts = pts_st.pts;
			vf->pts_us64 = pts_st.pts_64;
			vf->timestamp = pts_st.pts_64;
#ifdef DEBUG_PTS
			dec->pts_hit++;
#endif
		} else {
#ifdef DEBUG_PTS
			dec->pts_missed++;
#endif
			vf->pts = 0;
			vf->pts_us64 = 0;
			vf->timestamp = 0;
		}
	}

	if (!dummy) {
		pic->vf_ref = 1;
	}
	atomic_add(1, &dec->vf_pre_count);
}

static inline void dec_update_gvs(struct AVS3Decoder_s *dec)
{
	if (dec->gvs->frame_height != dec->frame_height) {
		dec->gvs->frame_width = dec->frame_width;
		dec->gvs->frame_height = dec->frame_height;
	}
	/*if (dec->gvs->frame_dur != dec->frame_dur) {
		dec->gvs->frame_dur = dec->frame_dur;
		if (dec->frame_dur != 0)
			dec->gvs->frame_rate = ((96000 * 10 / dec->frame_dur) % 10) < 5 ?
					96000 / dec->frame_dur : (96000 / dec->frame_dur +1);
		else
			dec->gvs->frame_rate = -1;
	}*/
	dec->gvs->status = dec->stat | dec->fatal_error;
}

static void v4l_submit_vframe(struct AVS3Decoder_s *dec)
{
	struct aml_buf *aml_buf = NULL;
	struct vframe_s *vf = NULL;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	struct vdec_s *pvdec = hw_to_vdec(dec);
#ifdef NEW_FB_CODE
	mutex_lock(&dec->fb_mutex);
#endif
	while (kfifo_peek(&dec->display_q, &vf) && vf) {
		struct avs3_frame_s *pic =
			&dec->avs3_dec.pic_pool[vf->index & 0xff].buf_cfg;

		aml_buf = (struct aml_buf *)vf->v4l_mem_handle;

		if (pic->error_mark && dec->lcu_percentage_threshold) {
			int ret = check_pic_decoded_lcu(dec, pic);

			if (ret == 0) {
				pic->error_mark = 0;
				avs3_print(dec, AVS3_DBG_BUFMGR,
					"Clean pic(%d) error_mark\n", pic->poc);
			}
		}

#ifdef NEW_FB_CODE
		if (((dec->front_back_mode) && (pic->back_done_mark)) ||
			(!dec->front_back_mode)) {
#endif
			ATRACE_COUNTER("VC_OUT_DEC-submit", aml_buf->index);
			pic->is_display = 1;

			if (pic->drop_flag ||
				((dec->error_handle_policy & 0x4) && pic->error_mark)) {
				avs3_report_err_timestamp_for_decoded_pic(ctx, pic);
				vavs3_vf_put(vavs3_vf_get(pvdec), pvdec);
				avs3_print(dec, 0, "%s pic has error_mark, get err\n", __func__);
			} else {
				aml_buf_set_vframe(aml_buf, vf);
				aml_buf_done(&ctx->bm, aml_buf, BUF_USER_DEC);
			}

			if (vf->type & VIDTYPE_V4L_EOS) {
				avs3_print(dec, 0, "[%d] AVS3 EOS notify.\n", ctx->id);
				break;
			}
#ifdef NEW_FB_CODE
		} else {
			break;
		}
#endif
	}
#ifdef NEW_FB_CODE
	mutex_unlock(&dec->fb_mutex);
#endif
}

static int avs3_prepare_display_buf(struct AVS3Decoder_s *dec, struct avs3_frame_s *first_pic)
{
#ifndef NO_DISPLAY
	struct vframe_s *vf = NULL;
	/*unsigned short slice_type;*/
	struct avs3_frame_s *pic;
	COM_PIC *com_pic = NULL;
	struct vdec_s *pvdec = hw_to_vdec(dec);
	struct aml_vcodec_ctx * v4l2_ctx = dec->v4l2_ctx;
	struct aml_buf *aml_buf = NULL;
	while (1) {
		if (first_pic) {
			pic = first_pic;
		} else {
			com_pic = dec_pull_frm(&dec->avs3_dec, &dec->avs3_dec.ctx, 0);
			if (com_pic == NULL)
				break;
			pic = &com_pic->buf_cfg;
		}
		if (force_disp_pic_index & 0x100) {
			/*recycle directly*/
			continue;
		}

		if (pic->error_mark && dec->lcu_percentage_threshold) {
			int ret = check_pic_decoded_lcu(dec, pic);

			if (ret == 0) {
				pic->error_mark = 0;
				avs3_print(dec, AVS3_DBG_BUFMGR,
					"Clean pic(%d) error_mark\n", pic->poc);
			}
		}

		if (pic->drop_flag ||
			((dec->error_handle_policy & 0x4) && pic->error_mark)) {
			avs3_print(dec, AVS3_DBG_BUFMGR, "!!!error pic poc(%d), skip\n",
				pic->poc);

			if (first_pic) {
				break;		// do not output 1st frame when it has error
			}
			avs3_report_err_timestamp_for_decoded_pic(v4l2_ctx, pic);
			pic->drop_flag = 1;
			pic->is_display = 1;
			pic->vf_ref = 1;
			continue;
		}

		if (dec->start_decoding_flag != 0) {
			if (dec->skip_PB_before_I &&
				pic->slice_type != I_IMG) {

				if (first_pic) {
					break;
				}
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
					"!!!slice type %d (not I) skip\n",
					0, pic->slice_type);
				continue;
			}
			dec->skip_PB_before_I = 0;
		}

		if (kfifo_get(&dec->newframe_q, &vf) == 0) {
			avs3_err(dec, 0, "fatal error, no available buffer slot.");
			return -1;
		}
		if (vf) {
			aml_buf = index_to_aml_buf(dec, pic->BUF_index);
			vf->v4l_mem_handle = (ulong)aml_buf;

			vf->src_fmt.dv_id = v4l2_ctx->dv_id;
			vf->decoder_instid = v4l2_ctx->id;
			set_vframe(dec, vf, pic, 0);
			if (dec->front_back_mode != 1)
				decoder_do_frame_check(pvdec, vf);
			vdec_vframe_ready(pvdec, vf);

#ifdef AUX_DATA_CRC
			decoder_do_aux_data_check(pvdec, pic->cuva_data_buf, pic->cuva_data_size, pic->poc);
#endif

			avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
				"%s: com_pic %p stream_offset 0x%x, poc %d, cuva_data_size %d, signal_type:0x%x, vf:%p timestamp %llu\n",
				__func__, com_pic, pic->stream_offset, pic->poc, pic->cuva_data_size, vf->signal_type, vf, vf->timestamp);

			if (get_dbg_flag(dec) & AVS3_DBG_HDR_INFO) {
				u32 i;
				for (i = 0; i < pic->cuva_data_size; i++) {
					if ((i & 0xf) == 0)
						avs3_print(dec, 0, "%02x ", pic->cuva_data_buf[i]);
					else
						avs3_print_cont(dec, 0, "%02x ", pic->cuva_data_buf[i]);
					if (((i + 1) & 0xf) == 0)
						avs3_print_cont(dec, 0, "\n");
				}
				avs3_print_cont(dec, 0, "\n");
			}

			kfifo_put(&dec->display_q, (const struct vframe_s *)vf);
			decoder_trace(dec->trace.pts_name, vf->pts, TRACE_BUFFER);
			decoder_trace(dec->trace.new_q_name, kfifo_len(&dec->newframe_q), TRACE_BUFFER);
			decoder_trace(dec->trace.disp_q_name, kfifo_len(&dec->display_q), TRACE_BUFFER);

#ifdef NEW_FB_CODE
			if (dec->front_back_mode == 0) {
#endif
			dec_update_gvs(dec);
			/*count info*/
			vdec_count_info(dec->gvs, 2, pic->stream_offset);

			if (v4l2_ctx->enable_di_post)
				v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
					aml_buf, vf);

			dec->gvs->bit_depth_luma = pic->depth;
			dec->gvs->bit_depth_chroma = pic->depth;
			dec->gvs->double_write_mode = pic->double_write_mode;
			vdec_fill_vdec_frame(pvdec, &pic->vqos, dec->gvs, vf, pic->hw_decode_time);
			v4l_avs3_update_frame_info(dec, vf, pic);
#ifdef NEW_FB_CODE
			}
#endif
			pvdec->vdec_fps_detec(pvdec->id);
			if (without_display_mode == 0) {
				if (v4l2_ctx->is_stream_off) {
					vavs3_vf_put(vavs3_vf_get(pvdec), pvdec);
				} else {
					v4l_submit_vframe(dec);
				}
			} else
				vavs3_vf_put(vavs3_vf_get(pvdec), pvdec);
		}
		if (first_pic)
			break;		// output 1st frame, and jump out of loop
	}
/*!NO_DISPLAY*/
#endif
	return 0;
}

static bool is_available_buffer(struct AVS3Decoder_s *dec);

static int notify_v4l_eos(struct vdec_s *vdec)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	struct vframe_s *vf = &dec->vframe_dummy;
	struct aml_buf *aml_buf = NULL;
	struct avs3_frame_s *pic = NULL;
	int index = INVALID_IDX;
	ulong expires;

	expires = jiffies + msecs_to_jiffies(2000);
	while (!is_available_buffer(dec)) {
		if (ctx->is_stream_off) {
			pr_info("The capture is streamoff, no longer need eos.\n");
			return 0;
		}
		if (time_after(jiffies, expires)) {
			avs3_print(dec, 0, "[%d] AVS3 isn't enough buff for notify eos.\n", ctx->id);
			return 0;
		}
		usleep_range(500, 1000);
	}

	index = v4l_get_free_fb(dec);
	if (INVALID_IDX == index) {
		avs3_print(dec, 0, "[%d] AVS3 EOS get free buff fail.\n", ctx->id);
		return 0;
	}

	aml_buf = (struct aml_buf *)dec->m_BUF[index].v4l_ref_buf_addr;

	pic = &dec->avs3_dec.pic_pool[index].buf_cfg;
	vf->type		|= VIDTYPE_V4L_EOS;
	vf->timestamp		= ULLONG_MAX;
	vf->flag		= VFRAME_FLAG_EMPTY_FRAME_V4L;
	vf->v4l_mem_handle	= (ulong)aml_buf;
	vf->index = 0xff00 | pic->index;

#ifdef	NEW_FB_CODE
	pic->back_done_mark = 1;
#endif
	pic->error_mark = 0;
	pic->drop_flag = 0;

	vdec_vframe_ready(vdec, vf);

	kfifo_put(&dec->display_q, (const struct vframe_s *)vf);
	atomic_add(1, &dec->vf_pre_count);
	dec->eos = 1;

	if (without_display_mode == 0) {
		if (ctx->is_stream_off) {
			vavs3_vf_put(vavs3_vf_get(vdec), vdec);
			avs3_print(dec, 0, "[%d] AVS3 EOS notify.\n", ctx->id);
		} else {
			v4l_submit_vframe(dec);
		}
	} else {
		vavs3_vf_put(vavs3_vf_get(vdec), vdec);
		avs3_print(dec, 0, "[%d] AVS3 EOS notify.\n", ctx->id);
	}

	return 0;
}

static void get_rpm_param(struct AVS3Decoder_s *dec, union param_u *params)
{
	int i;
	unsigned int data32;
	if (debug & AVS3_DBG_BUFMGR)
		avs3_print(dec, 0, "enter %s\n", __func__);
	for (i = 0; i < (RPM_END - RPM_BEGIN); i++) {
		do {
			data32 = READ_VREG(RPM_CMD_REG);
			/*pr_info("%x\n", data32);*/
		} while ((data32 & 0x10000) == 0);
		params->l.data[i] = data32&0xffff;
		/*pr_info("%x\n", data32);*/
		WRITE_VREG(RPM_CMD_REG, 0);
	}
	if (debug & AVS3_DBG_BUFMGR)
		avs3_print(dec, 0, "leave %s\n", __func__);
}
static void debug_buffer_mgr_more(struct AVS3Decoder_s *dec)
{
	int i;
	if (!(debug & AVS3_DBG_BUFMGR_MORE))
		return;
	//avs3_print(dec, 0, "avs3_param: (%d)\n", dec->avs3_dec.img.number);
	avs3_print(dec, 0, "avs3_param: (%d)\n", dec->avs3_dec.img.number);
	for (i = 0; i < (RPM_END-RPM_BEGIN); i++) {
		if ((i & 0xf) == 0)
			avs3_print(dec, 0, "%04x ", dec->avs3_dec.param.l.data[i]);
		else
			avs3_print_cont(dec, 0, "%04x ", dec->avs3_dec.param.l.data[i]);
		if (((i + 1) & 0xf) == 0) {
			avs3_print_cont(dec, 0, "\n");
			avs3_print_flush(dec);
		}
	}
	avs3_print_cont(dec, 0, "\n");
}

#ifdef AVS3_10B_MMU
static void avs3_recycle_mmu_buf_tail(struct AVS3Decoder_s *dec)
{
	struct avs3_frame_s *pic = NULL;

	if ((dec->front_back_mode == 1) || (dec->front_back_mode == 3)) {
		pic = dec->avs3_dec.next_be_decode_pic[dec->avs3_dec.fb_rd_pos];
	} else {
		pic = dec->avs3_dec.cur_pic;
	}

	if (pic == NULL)
		return ;

	if ((debug & AVS3_DBG_NOT_RECYCLE_MMU_TAIL) != 0)
		return ;

	if (dec->cur_fb_idx_mmu != INVALID_IDX) {
		int index = dec->cur_fb_idx_mmu;
		struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
		struct aml_buf *aml_buf = index_to_aml_buf(dec, index);
		u32 used_4k_num = 0;
		u32 used_4k_num1 = 0;

		if (pic->need_mmu_copy == 0)
			used_4k_num = (READ_VREG(HEVC_SAO_MMU_STATUS) >> 16);
		else {
			used_4k_num = pic->used_4k_num;
			if (used_4k_num == 0)
				return ;
		}

#ifdef NEW_FB_CODE
		if (dec->front_back_mode == 3) {
			used_4k_num1 = used_4k_num;
		} else if (dec->front_back_mode == 1) {
			if (pic->need_mmu_copy == 0)
				used_4k_num1 = (READ_VREG(HEVC_SAO_MMU_STATUS_DBE1) >> 16);
			else
				used_4k_num1 = pic->used_4k_num1;
		}
#endif

		if (dec->m_ins_flag)
			hevc_mmu_dma_check(hw_to_vdec(dec));

		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s decoder_mmu_box_free_idx_tail index=%d used_4k_num %d, used_4k_num1 %d\n",
			__func__, aml_buf->fbc->index, used_4k_num, used_4k_num1);

		ctx->cal_compress_buff_info(used_4k_num, ctx);
		decoder_mmu_box_free_idx_tail(aml_buf->fbc->mmu, aml_buf->fbc->index, used_4k_num);

#ifdef NEW_FB_CODE
		if ((dec->front_back_mode == 1) || (dec->front_back_mode == 3))
			decoder_mmu_box_free_idx_tail(aml_buf->fbc->mmu_1, aml_buf->fbc->index, used_4k_num1);
#endif

#ifdef AVS3_10B_MMU_DW
		if (dec->dw_mmu_enable) {
			used_4k_num = READ_VREG(HEVC_SAO_MMU_STATUS2) >> 16;
			used_4k_num1 = 0;

#ifdef NEW_FB_CODE
			if (dec->front_back_mode == 3) {
				used_4k_num1 = used_4k_num;
			} else if (dec->front_back_mode == 1) {
				used_4k_num1 = READ_VREG(HEVC_SAO_MMU_STATUS2_DBE1) >> 16;
			}
#endif

			avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
				"%s DW decoder_mmu_box_free_idx_tail index=%d used_4k_num %d, used_4k_num1 %d\n",
				__func__, dec->cur_fb_idx_mmu, used_4k_num, used_4k_num1);

			decoder_mmu_box_free_idx_tail(aml_buf->fbc->mmu_dw, aml_buf->fbc->index, used_4k_num);
#ifdef NEW_FB_CODE
			if ((dec->front_back_mode == 1) || (dec->front_back_mode == 3))
				decoder_mmu_box_free_idx_tail(aml_buf->fbc->mmu_dw_1, aml_buf->fbc->index, used_4k_num1);
#endif
		}
#endif
		if (pic->need_mmu_copy == 0)
			dec->cur_fb_idx_mmu = INVALID_IDX;
	}
}

static void avs3_recycle_mmu_buf(struct AVS3Decoder_s *dec)
{
	if (dec->cur_fb_idx_mmu != INVALID_IDX) {
		int index = dec->cur_fb_idx_mmu;
		struct aml_buf *aml_buf = index_to_aml_buf(dec, index);

		decoder_mmu_box_free_idx(aml_buf->fbc->mmu,
			aml_buf->fbc->index);

#ifdef NEW_FB_CODE
		if (dec->front_back_mode)
			decoder_mmu_box_free_idx(aml_buf->fbc->mmu_1,
				aml_buf->fbc->index);
#endif
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s decoder_mmu_box_free_idx index=%d\n",
			__func__, dec->cur_fb_idx_mmu);

#ifdef AVS3_10B_MMU_DW
		if (dec->dw_mmu_enable) {
			decoder_mmu_box_free_idx(aml_buf->fbc->mmu_dw,
				aml_buf->fbc->index);
#ifdef NEW_FB_CODE
			if (dec->front_back_mode)
				decoder_mmu_box_free_idx(aml_buf->fbc->mmu_dw_1,
					aml_buf->fbc->index);
#endif
			avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
				"%s DW decoder_mmu_box_free_idx index=%d\n",
				__func__, dec->cur_fb_idx_mmu);
		}
#endif
		dec->cur_fb_idx_mmu = INVALID_IDX;
	}
}
#endif

static void dec_again_process(struct AVS3Decoder_s *dec)
{
#ifdef NEW_FB_CODE
	if (dec->front_back_mode == 1)
		amhevc_stop_f();
	else
#endif
	amhevc_stop();
	dec->dec_result = DEC_RESULT_AGAIN;
	if (dec->process_state ==
		PROC_STATE_DECODING) {
		dec->process_state =
		PROC_STATE_DECODE_AGAIN;
	} else if (dec->process_state ==
		PROC_STATE_HEAD_DONE) {
		dec->process_state =
		PROC_STATE_HEAD_AGAIN;
	}
	dec->next_again_flag = 1;

	vdec_schedule_work(&dec->work);
}
/*
static uint32_t log2i(uint32_t val)
{
	uint32_t ret = -1;
	while (val != 0) {
		val >>= 1;
		ret++;
	}
	return ret;
}
*/
static void check_pic_error(struct AVS3Decoder_s *dec,
	struct avs3_frame_s *pic)
{
	if (dec->front_back_mode == 3 ||
		(debug & AVS3_DBG_DIS_LOC_ERROR_PROC))
		return;

	if (pic == NULL)
		return ;

	if (pic->decoded_lcu != dec->avs3_dec.lcu_total) {
		avs3_print(dec, AVS3_DBG_BUFMGR,
			"%s error pic(index %d) decoded lcu %d (total %d)\n",
			__func__, pic->index, pic->decoded_lcu, dec->avs3_dec.lcu_total);
		pic->error_mark = 1;
		if (dec->front_back_mode == 0) {
			if ((!(dec->error_handle_policy & 0x4))
				&& (dec->mmu_enable)
				&& is_mmu_copy_enable()
				&& (dec->mmu_copy_disable == false)) {
				struct afbc_buf *afbc_buf = NULL;
				int index = find_near_pic_index(dec);

				if (index != -1)
					afbc_buf = &dec->afbc_buf_table[index];

				if (afbc_buf != NULL) {
					struct aml_buf *aml_buf = (struct aml_buf *)afbc_buf->fb;

					pic->need_mmu_copy = 1;
					pic->mmu_copy_header_adr = aml_buf->fbc->haddr;

					avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
						"CUR_POC(%d) need use mmu copy POC(%d) index %d\n",
						pic->poc, afbc_buf->POC, index);
				}
			}
		}
	} else {
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s pic(index %d) decoded lcu %d (total %d)\n",
			__func__, pic->index, pic->decoded_lcu, dec->avs3_dec.lcu_total);
	}

	if (dec->lcu_percentage_threshold
#ifdef NEW_FB_CODE
		&& (dec->front_back_mode == 0)
#endif
		) {
		pic->drop_flag = check_pic_decoded_lcu(dec, pic);

		if (pic->drop_flag) {
			pic->need_mmu_copy = 0;
			avs3_print(dec, AVS3_DBG_BUFMGR,
				"Not need check lcu info\n");
		}
	}
}

static void update_decoded_pic(struct AVS3Decoder_s *dec)
{
	struct avs3_frame_s *pic = dec->avs3_dec.cur_pic;
	if (pic) {
		dec->avs3_dec.cur_pic->decoded_lcu =
			(READ_VREG(HEVC_PARSER_LCU_START)
					& 0xffffff) + 1;
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s pic(index %d) decoded lcu %d (total %d)\n",
			__func__, pic->index,
			pic->decoded_lcu, dec->avs3_dec.lcu_total);
	}
}
/* +[SE] [BUG][BUG-171463][chuanqi.wang]: get frame rate by video sequeue*/
static int get_frame_rate(union param_u *params, struct AVS3Decoder_s *dec)
{
	int tmp = 0;

	switch (params->p.sqh_frame_rate_code) {
	case 1:
	case 2:
		tmp = 24;
		break;
	case 3:
		tmp =  25;
		break;
	case 4:
	case 5:
		tmp =  30;
		break;
	case 6:
		tmp =  50;
		break;
	case 7:
	case 8:
		tmp =  60;
		break;
	case 9:
		tmp =  100;
		break;
	case 10:
		tmp = 120;
		break;
	default:
		tmp =  25;
		break;
	}

	if (!params->p.sqh_progressive_sequence)
		tmp = tmp / 2;
	dec->frame_dur = div_u64(96000ULL, tmp);
	dec->get_frame_dur = true;
	avs3_print(dec, PRINT_FLAG_VDEC_STATUS, "avs3 frame_dur:%d,progressive:%d\n",
		dec->frame_dur, params->p.sqh_progressive_sequence);
	return 0;
}

static void get_qos_info(struct AVS3Decoder_s *dec, struct vframe_qos_s* vqos, int pic_number, int core_num)
{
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
	uint64_t ctrl_reg = HEVC_PIC_QUALITY_CTRL;
	uint64_t data_reg = HEVC_PIC_QUALITY_DATA;

	if (core_num == 1) {
		ctrl_reg = HEVC_PIC_QUALITY_CTRL_DBE1;
		data_reg = HEVC_PIC_QUALITY_DATA_DBE1;
	}

	/* set rd_idx to 0 */
	WRITE_VREG(ctrl_reg, 0);

	blk88_y_count = READ_VREG(data_reg);
	if (blk88_y_count == 0) {
		avs3_print(dec, AVS3_DBG_QOS_INFO,
			"[Picture %d Quality] NO Data yet.\n",
			pic_number);
		/* reset all counts */
		WRITE_VREG(ctrl_reg, (1 << 8));
		return;
	}

	/* qp_y_sum */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] Y QP AVG:%d (%d/%d)\n",
		pic_number, rdata32/blk88_y_count, rdata32, blk88_y_count);
	vqos->avg_qp = rdata32 * 10 / blk88_y_count;

	/* intra_y_count */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] Y intra rate:%d%c (%d)\n",
		pic_number, rdata32 * 100 / blk88_y_count, '%', rdata32);

	/* skipped_y_count */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] Y skipped rate:%d%c (%d)\n",
		pic_number, rdata32 * 100 / blk88_y_count, '%', rdata32);
	vqos->avg_skip = rdata32 * 1000 / blk88_y_count;

	/* coeff_non_zero_y_count */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] Y ZERO_Coeff rate:%d%c (%d)\n",
		pic_number, (100 - rdata32 * 100 / blk88_y_count), '%', rdata32);

	/* blk66_c_count */
	blk88_c_count = READ_VREG(data_reg);
	if (blk88_c_count == 0) {
		avs3_print(dec, AVS3_DBG_QOS_INFO,
			"[Picture %d Quality] NO Data yet.\n",
			pic_number);

		/* reset all counts */
		WRITE_VREG(ctrl_reg, (1 << 8));
		return;
	}

	/* qp_c_sum */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] C QP AVG:%d (%d/%d)\n",
		pic_number, rdata32 / blk88_c_count, rdata32, blk88_c_count);

	/* intra_c_count */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] C intra rate:%d%c (%d)\n",
		pic_number, rdata32 * 100 / blk88_c_count, '%', rdata32);

	/* skipped_cu_c_count */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] C skipped rate:%d%c (%d)\n",
		pic_number, rdata32 * 100 / blk88_c_count, '%', rdata32);

	/* coeff_non_zero_c_count */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] C ZERO_Coeff rate:%d%c (%d)\n",
		pic_number, (100 - rdata32 * 100 / blk88_c_count), '%', rdata32);

	/* 1'h0, qp_c_max[6:0], 1'h0, qp_c_min[6:0],
	1'h0, qp_y_max[6:0], 1'h0, qp_y_min[6:0] */
	rdata32 = READ_VREG(data_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] Y QP min:%d max:%d\n",
		pic_number, (rdata32 >> 0) & 0xff, (rdata32 >> 8) & 0xff);

	vqos->min_qp = (rdata32 >> 0) & 0xff;
	vqos->max_qp = (rdata32 >> 8) & 0xff;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] C QP min:%d max:%d\n",
		pic_number, (rdata32 >> 16) & 0xff, (rdata32 >> 24) & 0xff);

	/* blk22_mv_count */
	blk22_mv_count = READ_VREG(data_reg);
	if (blk22_mv_count == 0) {
		avs3_print(dec, AVS3_DBG_QOS_INFO,
			"[Picture %d Quality] NO MV Data yet.\n",
			pic_number);

		/* reset all counts */
		WRITE_VREG(ctrl_reg, (1 << 8));
		return;
	}

	/* mvy_L1_count[39:32], mvx_L1_count[39:32],
		mvy_L0_count[39:32], mvx_L0_count[39:32] */
	rdata32 = READ_VREG(data_reg);

	/* should all be 0x00 or 0xff */
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MV AVG High Bits:0x%X\n",
		pic_number, rdata32);

	mvx_L0_hi = ((rdata32 >> 0) & 0xff);
	mvy_L0_hi = ((rdata32 >> 8) & 0xff);
	mvx_L1_hi = ((rdata32 >> 16) & 0xff);
	mvy_L1_hi = ((rdata32 >> 24) & 0xff);

	/* mvx_L0_count[31:0] */
	rdata32_l = READ_VREG(data_reg);
	temp_value = mvx_L0_hi;
	temp_value = (temp_value << 32) | rdata32_l;

	if (mvx_L0_hi & 0x80)
		value = 0xFFFFFFF000000000 | temp_value;
	else
		value = temp_value;
	value = div_s64(value * 10, blk22_mv_count);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVX_L0 AVG:%d (%lld/%d)\n",
		pic_number, div_s64(value, 10), div_s64(value, 10), blk22_mv_count);

	vqos->avg_mv = value;

	/* mvy_L0_count[31:0] */
	rdata32_l = READ_VREG(data_reg);
	temp_value = mvy_L0_hi;
	temp_value = (temp_value << 32) | rdata32_l;

	if (mvy_L0_hi & 0x80)
		value = 0xFFFFFFF000000000 | temp_value;
	else
		value = temp_value;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVY_L0 AVG:%d (%lld/%d)\n",
		pic_number, rdata32_l / blk22_mv_count, value, blk22_mv_count);

	/* mvx_L1_count[31:0] */
	rdata32_l = READ_VREG(data_reg);
	temp_value = mvx_L1_hi;
	temp_value = (temp_value << 32) | rdata32_l;
	if (mvx_L1_hi & 0x80)
		value = 0xFFFFFFF000000000 | temp_value;
	else
		value = temp_value;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVX_L1 AVG:%d (%lld/%d)\n",
		pic_number, rdata32_l / blk22_mv_count, value, blk22_mv_count);

	/* mvy_L1_count[31:0] */
	rdata32_l = READ_VREG(data_reg);
	temp_value = mvy_L1_hi;
	temp_value = (temp_value << 32) | rdata32_l;
	if (mvy_L1_hi & 0x80)
		value = 0xFFFFFFF000000000 | temp_value;
	else
		value = temp_value;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVY_L1 AVG:%d (%lld/%d)\n",
		pic_number, rdata32_l/blk22_mv_count, value, blk22_mv_count);

	/* {mvx_L0_max, mvx_L0_min} // format : {sign, abs[14:0]}  */
	rdata32 = READ_VREG(data_reg);
	mv_hi = (rdata32 >> 16) & 0xffff;
	if (mv_hi & 0x8000)
		mv_hi = 0x8000 - mv_hi;
	vqos->max_mv = mv_hi;

	mv_lo = (rdata32 >> 0) & 0xffff;
	if (mv_lo & 0x8000)
		mv_lo = 0x8000 - mv_lo;
	vqos->min_mv = mv_lo;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVX_L0 MAX:%d MIN:%d\n",
		pic_number, mv_hi, mv_lo);

	/* {mvy_L0_max, mvy_L0_min} */
	rdata32 = READ_VREG(data_reg);
	mv_hi = (rdata32 >> 16) & 0xffff;
	if (mv_hi & 0x8000)
		mv_hi = 0x8000 - mv_hi;

	mv_lo = (rdata32 >> 0) & 0xffff;
	if (mv_lo & 0x8000)
		mv_lo = 0x8000 - mv_lo;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVY_L0 MAX:%d MIN:%d\n",
		pic_number, mv_hi, mv_lo);

	/* {mvx_L1_max, mvx_L1_min} */
	rdata32 = READ_VREG(data_reg);
	mv_hi = (rdata32 >> 16) & 0xffff;
	if (mv_hi & 0x8000)
		mv_hi = 0x8000 - mv_hi;

	mv_lo = (rdata32 >> 0) & 0xffff;
	if (mv_lo & 0x8000)
		mv_lo = 0x8000 - mv_lo;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVX_L1 MAX:%d MIN:%d\n",
		pic_number, mv_hi, mv_lo);

	/* {mvy_L1_max, mvy_L1_min} */
	rdata32 = READ_VREG(data_reg);
	mv_hi = (rdata32 >> 16) & 0xffff;
	if (mv_hi & 0x8000)
		mv_hi = 0x8000 - mv_hi;

	mv_lo = (rdata32 >> 0) & 0xffff;
	if (mv_lo & 0x8000)
		mv_lo = 0x8000 - mv_lo;

	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] MVY_L1 MAX:%d MIN:%d\n",
		pic_number, mv_hi, mv_lo);

	rdata32 = READ_VREG(ctrl_reg);
	avs3_print(dec, AVS3_DBG_QOS_INFO,
		"[Picture %d Quality] After Read:VDEC_PIC_QUALITY_CTRL: 0x%x\n",
		pic_number, rdata32);

	/* reset all counts */
	WRITE_VREG(ctrl_reg, (1 << 8));

}

/* only when we decoded one field or one frame,
we can call this function to get qos info*/
static void get_picture_qos_info(struct AVS3Decoder_s *dec, bool back_flag)
{
	struct avs3_frame_s *picture = NULL;
	struct vdec_s *vdec = hw_to_vdec(dec);
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct vframe_qos_s vqos_0, vqos_1;

	if (back_flag) {
#ifdef NEW_FB_CODE
		picture = avs3_dec->next_be_decode_pic[avs3_dec->fb_rd_pos];
#endif
	} else {
		picture = dec->avs3_dec.cur_pic;
	}

	if (!picture) {
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
			"%s decode picture is none exist\n");
		return;
	}

	if (vdec->mvfrm) {
#ifdef NEW_FB_CODE
		if (dec->front_back_mode != 0) {
			if (back_flag) {
				picture->hw_decode_time =
					local_clock() - vdec->hw_back_decode_start;
				if (picture->hw_decode_time < picture->hw_front_decode_time)
					picture->hw_decode_time = picture->hw_front_decode_time;

			} else {
				picture->hw_front_decode_time =
					local_clock() - vdec->hw_front_decode_start;
				return ;
			}
		} else
#endif
			picture->hw_decode_time =
				local_clock() - vdec->mvfrm->hw_decode_start;
	}

	avs3_print(dec, AVS3_DBG_QOS_INFO, "slice_type:%d, poc:%d hw_decode_time:%d\n",
		picture->slice_type, picture->poc, picture->hw_decode_time);

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_G12A) {
		unsigned char a[3];
		unsigned char i, j, t;
		unsigned long  data;

		data = READ_VREG(HEVC_MV_INFO);
		if (picture->slice_type == SLICE_I)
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
		picture->vqos.max_mv = a[2];
		picture->vqos.avg_mv = a[1];
		picture->vqos.min_mv = a[0];
		avs3_print(dec, AVS3_DBG_QOS_INFO, "mv data %x  a[0]= %x a[1]= %x a[2]= %x\n",
			data, a[0], a[1], a[2]);

		data = READ_VREG(HEVC_QP_INFO);
		a[0] = data & 0x1f;
		a[1] = (data >> 8) & 0x3f;
		a[2] = (data >> 16) & 0x7f;

		for (i = 0; i < 3; i++)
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
		picture->vqos.max_qp = a[2];
		picture->vqos.avg_qp = a[1];
		picture->vqos.min_qp = a[0];

		avs3_print(dec, AVS3_DBG_QOS_INFO, "qp data %x  a[0]= %x a[1]= %x a[2]= %x\n",
			data, a[0], a[1], a[2]);

		data = READ_VREG(HEVC_SKIP_INFO);
		a[0] = data & 0x1f;
		a[1] = (data >> 8) & 0x3f;
		a[2] = (data >> 16) & 0x7f;

		for (i = 0; i < 3; i++)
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
		picture->vqos.max_skip = a[2];
		picture->vqos.avg_skip = a[1];
		picture->vqos.min_skip = a[0];

		avs3_print(dec, AVS3_DBG_QOS_INFO,
			"skip data %x  a[0]= %x a[1]= %x a[2]= %x\n",
			data, a[0], a[1], a[2]);
	} else {
		picture->vqos.max_mv = 0;
		picture->vqos.avg_mv = 0;
		picture->vqos.min_mv = 0;

		picture->vqos.max_skip = 0;
		picture->vqos.avg_skip = 0;
		picture->vqos.min_skip = 0;

		picture->vqos.max_qp = 0;
		picture->vqos.avg_qp = 0;
		picture->vqos.min_qp = 0;

		get_qos_info(dec, &vqos_0, picture->poc, 0);

		if (back_flag) {
#ifdef NEW_FB_CODE
			get_qos_info(dec, &vqos_1, picture->poc, 1);

			vqos_0.max_mv = max(vqos_0.max_mv, vqos_1.max_mv);
			vqos_0.min_mv = min(vqos_0.min_mv, vqos_1.min_mv);
			vqos_0.max_qp = max(vqos_0.max_qp, vqos_1.max_qp);
			vqos_0.min_qp = min(vqos_0.min_qp, vqos_1.min_qp);

			vqos_0.avg_qp = (vqos_0.avg_qp + vqos_1.avg_qp) / 20;
			vqos_0.avg_skip = (vqos_0.avg_skip + vqos_1.avg_skip) / 20;
			vqos_0.avg_mv = (vqos_0.avg_mv + vqos_1.avg_mv) / 20;
#endif
		} else {
			vqos_0.avg_qp = vqos_0.avg_qp / 10;
			vqos_0.avg_skip = vqos_0.avg_skip / 10;
			vqos_0.avg_mv = vqos_0.avg_mv / 10;
		}

		picture->vqos = vqos_0;
	}
}

#ifdef NEW_FB_CODE
irqreturn_t avs3_back_irq_cb(struct vdec_s *vdec, int irq)
{
	struct AVS3Decoder_s *dec =
		(struct AVS3Decoder_s *)vdec->private;
	/*BackEnd_Handle()*/

	dec->dec_status_back = READ_VREG(HEVC_DEC_STATUS_DBE);
	if (dec->dec_status_back == HEVC_BE_DECODE_DATA_DONE) {
		vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_DECODER_PIC_END, CORE_MASK_HEVC_BACK);
	}

	if (dec->front_back_mode != 1) {
		avs3_print(dec, AVS3_DBG_IRQ_EVENT, "[BE] %s\n", __func__);
		if (dec->front_back_mode == 3)
			dec->dec_status_back = HEVC_BE_DECODE_DATA_DONE;
		return IRQ_WAKE_THREAD;
	}

	if (READ_VREG(DEBUG_REG1_DBE)) {
#ifdef USE_FRONT_ISR_HANDLE_FOR_BACK
		WRITE_VREG(dec->ASSIST_MBOX0_IRQ_REG, 0x1);
		return IRQ_HANDLED;
#else
		return IRQ_WAKE_THREAD;
#endif
	}
	if (dec->dec_status_back == AVS3_DEC_IDLE) {
		return IRQ_HANDLED;
	}
	/**/
#ifdef USE_FRONT_ISR_HANDLE_FOR_BACK
	WRITE_VREG(dec->ASSIST_MBOX0_IRQ_REG, 0x1);
	return IRQ_HANDLED;
#else
	return IRQ_WAKE_THREAD;
#endif
}

irqreturn_t vavs3_back_isr_thread_fn(struct AVS3Decoder_s *dec)
{
	unsigned int dec_status = dec->dec_status_back;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct vdec_s *vdec = hw_to_vdec(dec);

	if (debug & AVS3_DBG_IRQ_EVENT)
		avs3_print(dec, 0, "[BE] avs3 back isr dec_status_back  = 0x%x\n", dec->dec_status_back);
	if (READ_VREG(DEBUG_REG1_DBE)) {
		avs3_print(dec, 0, "[BE] dbg%x: %x\n",
			READ_VREG(DEBUG_REG1_DBE), READ_VREG(DEBUG_REG2_DBE));
		WRITE_VREG(DEBUG_REG1_DBE, 0);
	}

	/*simulation code: if (READ_VREG(HEVC_DEC_STATUS_DBE)==HEVC_BE_DECODE_DATA_DONE)*/
	if (dec_status == HEVC_BE_DECODE_DATA_DONE || dec->front_back_mode == 2) {
		struct avs3_frame_s *pic = avs3_dec->next_be_decode_pic[avs3_dec->fb_rd_pos];

		get_picture_qos_info(dec, true);

		dec_update_gvs(dec);
		/*count info*/
		vdec_count_info(dec->gvs, 2, pic->stream_offset);
		dec->gvs->bit_depth_luma = pic->depth;
		dec->gvs->bit_depth_chroma = pic->depth;
		dec->gvs->double_write_mode = pic->double_write_mode;

		vdec->back_pic_done = true;
		reset_process_time_back(dec);
		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"BackEnd data done %d, fb_rd_pos %d, pic index %d, poc %d HEVC_SAO_CRC %x HEVC_SAO_CRC_DBE1 %x\n",
			avs3_dec->backend_decoded_count, avs3_dec->fb_rd_pos, pic->index, pic->poc,
			READ_VREG(HEVC_SAO_CRC), READ_VREG(HEVC_SAO_CRC_DBE1));

		if (debug & AVS3_DBG_BUFMGR_DETAIL) {
			avs3_print(dec, 0,
				"CM_BODY_START_ADDR 0x%x CM_HEADER_START_ADDR 0x%x SAO_Y_START_ADDR 0x%x SAO_Y_LENGTH 0x%x\n",
				READ_VREG(HEVC_CM_BODY_START_ADDR), READ_VREG(HEVC_CM_HEADER_START_ADDR),
				READ_VREG(HEVC_SAO_Y_START_ADDR), READ_VREG(HEVC_SAO_Y_LENGTH));

			avs3_print(dec, 0,
				"SAO_C_START_ADDR 0x%x SAO_C_LENGTH 0x%x SAO_Y_WPTR 0x%x SAO_C_WPTR 0x%x\n",
				READ_VREG(HEVC_SAO_C_START_ADDR), READ_VREG(HEVC_SAO_C_LENGTH),
				READ_VREG(HEVC_SAO_Y_WPTR), READ_VREG(HEVC_SAO_C_WPTR));

			avs3_print(dec, 0,
				"SAO_CTRL0 0x%x SAO_CTRL1 0x%x SAO_CTRL2 0x%x SAO_CTRL3 0x%x SAO_CTRL4 0x%x SAO_CTRL5 0x%x\n",
				READ_VREG(HEVC_SAO_CTRL0), READ_VREG(HEVC_SAO_CTRL1), READ_VREG(HEVC_SAO_CTRL2),
				READ_VREG(HEVC_SAO_CTRL3), READ_VREG(HEVC_SAO_CTRL4), READ_VREG(HEVC_SAO_CTRL5));

			avs3_print(dec, 0,
				"CM_BODY_START_ADDR_DBE1 0x%x CM_HEADER_START_ADDR_DBE1 0x%x SAO_Y_START_ADDR_DBE1 0x%x SAO_Y_LENGTH_DBE1 0x%x\n",
				READ_VREG(HEVC_CM_BODY_START_ADDR_DBE1), READ_VREG(HEVC_CM_HEADER_START_ADDR_DBE1),
				READ_VREG(HEVC_SAO_Y_START_ADDR_DBE1), READ_VREG(HEVC_SAO_Y_LENGTH_DBE1));

			avs3_print(dec, 0,
				"SAO_C_START_ADDR_DBE1 0x%x SAO_C_LENGTH_DBE1 0x%x SAO_Y_WPTR_DBE1 0x%x SAO_C_WPTR_DBE1 0x%x\n",
				READ_VREG(HEVC_SAO_C_START_ADDR_DBE1), READ_VREG(HEVC_SAO_C_LENGTH_DBE1),
				READ_VREG(HEVC_SAO_Y_WPTR_DBE1), READ_VREG(HEVC_SAO_C_WPTR_DBE1));

			avs3_print(dec, 0,
				"SAO_CTRL0_DBE1 0x%x SAO_CTRL1_DBE1 0x%x SAO_CTRL2_DBE1 0x%x SAO_CTRL3_DBE1 0x%x SAO_CTRL4_DBE1 0x%x SAO_CTRL5_DBE1 0x%x\n",
				READ_VREG(HEVC_SAO_CTRL0_DBE1), READ_VREG(HEVC_SAO_CTRL1_DBE1), READ_VREG(HEVC_SAO_CTRL2_DBE1),
				READ_VREG(HEVC_SAO_CTRL3_DBE1), READ_VREG(HEVC_SAO_CTRL4_DBE1), READ_VREG(HEVC_SAO_CTRL5_DBE1));
		}

		if (fbdebug_flag & 0x70000000) {
			u8 cmd = (fbdebug_flag >> 28) & 0x7;
			u32 dump_c = (fbdebug_flag >> 16) & 0xfff;
			if ((cmd == 3) ||
				(cmd == 1 && dump_c == avs3_dec->backend_decoded_count) ||
				(cmd == 2 && avs3_dec->backend_decoded_count < dump_c))
				//10000, make log different from dump_loop_buffer after FrontEnd data done.
				dump_loop_buffer(dec, 10000 + avs3_dec->backend_decoded_count, cmd ==1 || cmd == 2);
		}

		if (dec->front_back_mode == 1) {
			avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
				"MMU0 b cur addr : 0x%x\n", READ_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR0));
			avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
				"MMU1 b cur addr : 0x%x\n", READ_VREG(HEVC_ASSIST_FBD_MMU_MAP_ADDR1));
			WRITE_VREG(HEVC_DEC_STATUS_DBE, AVS3_DEC_IDLE);
			WRITE_VREG(HEVC_ASSIST_FB_PIC_CLR, 2);
		}

		if (pic->need_mmu_copy == 0)
			avs3_recycle_mmu_buf_tail(dec);

		dec->dec_back_result = DEC_BACK_RESULT_DONE;

		if (avs3_dec->front_pause_flag) {
			/*multi pictures in one packe*/
			WRITE_VREG(dec->ASSIST_MBOX0_IRQ_REG,
						0x1);
		}
		avs3_work_back_implement(dec, vdec, 0);
	}
	//unlock_front_back(dec, flags);
	return IRQ_HANDLED;
}

irqreturn_t avs3_back_threaded_irq_cb(struct vdec_s *vdec, int irq)
{
	struct AVS3Decoder_s *dec =
		(struct AVS3Decoder_s *)vdec->private;
	irqreturn_t ret;
	//unsigned long flags;
	//lock_front_back(dec, flags);
	ret = vavs3_back_isr_thread_fn(dec);
	//unlock_front_back(dec, flags);
	return ret;
}

#endif

static void handle_ucode_dbg(struct AVS3Decoder_s *dec, uint debug_tag)
{

	int i;
	if (debug_tag & 0x10000) {
		dma_sync_single_for_cpu(
			amports_get_dma_device(),
			dec->lmem_phy_addr,
			LMEM_BUF_SIZE,
			DMA_FROM_DEVICE);

		avs3_print(dec, 0, "LMEM<tag %x>:\n", READ_HREG(DEBUG_REG1));
		for (i = 0; i < 0x400; i += 4) {
			int ii;
			if ((i & 0xf) == 0)
				avs3_print(dec, 0, "%03x: ", i);
			for (ii = 0; ii < 4; ii++) {
				avs3_print_cont(dec, 0, "%04x ",
					   dec->lmem_ptr[i + 3 - ii]);
			}
			if (((i + ii) & 0xf) == 0)
				avs3_print_cont(dec, 0, "\n");
		}
		avs3_print_cont(dec, 0, "\n");

		if (((udebug_pause_pos & 0xffff)
			== (debug_tag & 0xffff)) &&
			(udebug_pause_decode_idx == 0 ||
			udebug_pause_decode_idx == dec->decode_idx) &&
			(udebug_pause_val == 0 ||
			udebug_pause_val == READ_HREG(DEBUG_REG2))) {
			udebug_pause_pos &= 0xffff;
			dec->ucode_pause_pos = udebug_pause_pos;
		} else if (debug_tag & 0x20000)
			dec->ucode_pause_pos = 0xffffffff;
		if (dec->ucode_pause_pos)
			reset_process_time(dec);
		else
			WRITE_VREG(DEBUG_REG1, 0);
	} else if (debug_tag != 0) {
		avs3_print(dec, 0,
			"dbg%x: %x lcu %x stream crc %x, shiftbytes 0x%x decbytes 0x%x\n", READ_HREG(DEBUG_REG1),
				READ_HREG(DEBUG_REG2),
				READ_VREG(HEVC_PARSER_LCU_START),
				READ_VREG(HEVC_STREAM_CRC), READ_VREG(HEVC_SHIFT_BYTE_COUNT),
				READ_VREG(HEVC_SHIFT_BYTE_COUNT) -
				dec->start_shift_bytes);
		if ((debug & AVS3_DBG_SAO_CRC) &&
			(get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5)) {
			unsigned old_crc = READ_VREG(HEVC_SAO_CRC);
			int count = 0;
			while (1) {
				unsigned crc;
				crc = READ_VREG(HEVC_SAO_CRC);
				if (crc == old_crc) {
					avs3_print(dec, 0, "stable HEVC_SAO_CRC = %x, count=%d\n", crc, count);
					break;
				}
				count++;
				old_crc = crc;
				if (count > 100) {
					avs3_print(dec, 0, "read HEVC_SAO_CRC = %x\n", crc);
					count = 0;
				}
			}
		}

		if (((udebug_pause_pos & 0xffff)
			== (debug_tag & 0xffff)) &&
			(udebug_pause_decode_idx == 0 ||
			udebug_pause_decode_idx == dec->decode_idx) &&
			(udebug_pause_val == 0 ||
			udebug_pause_val == READ_HREG(DEBUG_REG2))) {
			udebug_pause_pos &= 0xffff;
			dec->ucode_pause_pos = udebug_pause_pos;
		}
		if (dec->ucode_pause_pos)
			reset_process_time(dec);
		else
			WRITE_VREG(DEBUG_REG1, 0);
		/*if (dec->dec_status) {
			return IRQ_WAKE_THREAD;
		} else*/ {
			//dec->process_busy = 0;
		}
	}
}

static int avs3_mmu_page_num(struct AVS3Decoder_s *dec,
		int w, int h, int save_mode)
{
	int picture_size;
	int cur_mmu_4k_number, max_frame_num;

	picture_size = compute_losless_comp_body_size(dec, w, h, save_mode);
	cur_mmu_4k_number = ((picture_size + (PAGE_SIZE - 1)) >> PAGE_SHIFT);

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1)
		max_frame_num = MAX_FRAME_8K_NUM;
	else
		max_frame_num = MAX_FRAME_4K_NUM;

	if (cur_mmu_4k_number > max_frame_num) {
		avs3_err(dec, 0, "over max !! cur_mmu_4k_number 0x%x width %d height %d\n",
			cur_mmu_4k_number, w, h);
		return -1;
	}

	return cur_mmu_4k_number;
}

static int avs3_get_header_size(int w, int h)
{
	if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1) &&
		IS_8K_SIZE(w, h))
		return MMU_COMPRESS_HEADER_SIZE_8K;
	if (IS_4K_SIZE(w, h))
		return MMU_COMPRESS_HEADER_SIZE_4K;

	return MMU_COMPRESS_HEADER_SIZE_1080P;
}

static void vavs3_get_comp_buf_info(struct AVS3Decoder_s *dec,
					struct vdec_comp_buf_info *info)
{
	u8 bit_depth = (u8)dec->avs3_dec.param.p.sqh_encoding_precision;
	u32 height = dec->frame_height;

	bit_depth = (bit_depth == 2) ? 10 : 8;
	info->max_size = 48;
	info->header_size = avs3_get_header_size(
		dec->frame_width, dec->frame_height);

#ifdef NEW_FB_CODE
	if (dec->front_back_mode == 1)
		height = height /2 + 32 + 8;
#endif

	info->frame_buffer_size = avs3_mmu_page_num(
		dec, dec->frame_width, height, bit_depth == AVS3_BITS_10);

	avs3_print(dec, AVS3_DBG_BUFMGR,
		"%s, width %d, height %d, bit_depth %d, frame_buffer_size %d\n",
		__func__, dec->frame_width, height, bit_depth, info->frame_buffer_size);
}

static void v4l_avs3_collect_stream_info(struct vdec_s *vdec,
	struct AVS3Decoder_s *dec, struct aml_vdec_ps_infos *ps)
{
	struct aml_vcodec_ctx *ctx = dec->v4l2_ctx;
	struct dec_stream_info_s *str_info = NULL;

	if (ctx == NULL) {
		avs3_err(dec, 0, "param invalid\n");
		return;
	}
	str_info = &ctx->dec_intf.dec_stream;

	snprintf(str_info->vdec_name, sizeof(str_info->vdec_name),
		"%s", DRIVER_NAME);

	str_info->vdec_type = input_frame_based(vdec);
	str_info->dual_core_flag = vdec_dual(vdec);
	str_info->is_secure = vdec_secure(vdec);
	str_info->profile_idc = dec->avs3_dec.param.p.sqh_profile_id;
	str_info->level_idc = dec->avs3_dec.param.p.sqh_level_id;
	str_info->filed_flag = 0;
	str_info->frame_height = dec->frame_height;
	str_info->frame_width = dec->frame_width;
	str_info->crop_top = 0;
	str_info->crop_bottom = 0;
	str_info->crop_left= 0;
	str_info->crop_right = 0;
	str_info->double_write_mode = dec->double_write_mode;
	str_info->error_handle_policy = dec->error_handle_policy;
	str_info->bit_depth = 8;
	str_info->fence_enable = 0;
	if (ps != NULL) {
		str_info->dpb_num = ps->dpb_frames;
		str_info->margin_num = ps->dpb_margin;
	}

	if (dec->avs3_dec.param.p.sqh_aspect_ratio == 0) {
		str_info->ratio_size.dar_width = -1;
		str_info->ratio_size.dar_height = -1;
		str_info->ratio_size.sar_width = -1;
		str_info->ratio_size.sar_height = -1;
	} else {
		str_info->ratio_size.sar_width = -1;
		str_info->ratio_size.sar_height = -1;
		switch (dec->avs3_dec.param.p.sqh_aspect_ratio) {
		case 1:
			str_info->ratio_size.dar_width = -1;
			str_info->ratio_size.dar_height = -1;
			str_info->ratio_size.sar_width = 1;
			str_info->ratio_size.sar_height = 1;
			break;
		case 2:
			str_info->ratio_size.dar_width = 4;
			str_info->ratio_size.dar_height = 3;
			break;
		case 3:
			str_info->ratio_size.dar_width = 16;
			str_info->ratio_size.dar_height = 9;
			break;
		case 4:
			str_info->ratio_size.dar_width = 221;
			str_info->ratio_size.dar_height = 100;
			break;
		default:
			break;
		}
	}
	str_info->trick_mode = dec->i_only;
	str_info->frame_dur = dec->last_dur;
	if (str_info->frame_dur != 0)
		str_info->frame_rate = ((96000 * 10 / str_info->frame_dur) % 10) < 5 ?
				96000 / str_info->frame_dur : (96000 / str_info->frame_dur +1);
	else
		str_info->frame_rate = -1;
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_STREAM, NULL);
}

static u32 avs3_calc_dbp_size_with_level_id(uint16_t level_id, u32 PictureWidthInMinBu, u32 PictureHeightInMinBu) {
	u32 dbp_size = 16;
	u32 frame_size = PictureWidthInMinBu * AVS3_MINI_SIZE * PictureHeightInMinBu * AVS3_MINI_SIZE;
	switch (level_id)
	{
	case AVS3_LEVEL_ID_2_0_15:
	case AVS3_LEVEL_ID_2_0_30:
	case AVS3_LEVEL_ID_2_0_60:
	case AVS3_LEVEL_ID_4_0_30:
	case AVS3_LEVEL_ID_4_0_60:
		dbp_size = 16;
		break;
	case AVS3_LEVEL_ID_6_0_30:
	case AVS3_LEVEL_ID_6_2_30:
	case AVS3_LEVEL_ID_6_0_60:
	case AVS3_LEVEL_ID_6_2_60:
	case AVS3_LEVEL_ID_6_0_120:
	case AVS3_LEVEL_ID_6_2_120:
		dbp_size = min((14622720 + frame_size - 1) / frame_size, (u32)16);
		break;
	case AVS3_LEVEL_ID_8_0_30:
	case AVS3_LEVEL_ID_8_2_30:
	case AVS3_LEVEL_ID_8_0_60:
	case AVS3_LEVEL_ID_8_2_60:
	case AVS3_LEVEL_ID_8_0_120:
	case AVS3_LEVEL_ID_8_2_120:
		dbp_size = min((58490880 + frame_size - 1) / frame_size, (u32)16);
		break;
	case AVS3_LEVEL_ID_10_0_30:
	case AVS3_LEVEL_ID_10_2_30:
	case AVS3_LEVEL_ID_10_0_60:
	case AVS3_LEVEL_ID_10_2_60:
	case AVS3_LEVEL_ID_10_0_120:
	case AVS3_LEVEL_ID_10_2_120:
		dbp_size = min((226492416  + frame_size - 1) / frame_size, (u32)16);
		break;
	default:
		break;
	}
	return dbp_size;
}

static u32 avs3_calc_dpb_size(struct AVS3Decoder_s *dec) {
	u32 PictureWidthInMinBu = 0;
	u32 PictureHeightInMinBu = 0;

	if (dec->avs3_dec.param.p.sqh_level_id == 0) {
		avs3_print(dec, 0, "[%s] level_id == 0 is forbidden according to avs3 spec doc\n", __func__);
		return 12;
	}

	PictureWidthInMinBu = (dec->avs3_dec.param.p.sqh_horizontal_size + AVS3_MINI_SIZE - 1) / AVS3_MINI_SIZE;

	if (dec->avs3_dec.param.p.sqh_progressive_sequence == 0 && dec->avs3_dec.param.p.sqh_field_coded_sequence == 0) {
		PictureHeightInMinBu = 2 * ( (dec->avs3_dec.param.p.sqh_vertical_size + 2 * AVS3_MINI_SIZE - 1) / (2 * AVS3_MINI_SIZE) );
	} else  {
		PictureHeightInMinBu = (dec->avs3_dec.param.p.sqh_vertical_size + AVS3_MINI_SIZE - 1) / AVS3_MINI_SIZE;
	}

	return avs3_calc_dbp_size_with_level_id(dec->avs3_dec.param.p.sqh_level_id, PictureWidthInMinBu, PictureHeightInMinBu);
}

static int vavs3_get_dpb_frames(struct AVS3Decoder_s *dec)
{
	int max_dpb_size_minus1 = 0;
	if (used_dpb_size > 0) {
		avs3_print(dec, 0, "[%s]  use custom dbp size:%d, Out of memory if using 17\n", __func__, used_dpb_size);
		return used_dpb_size;
	}

	if (dec->avs3_dec.param.p.sqh_max_dpb_size > 15)
		max_dpb_size_minus1 = 15;
	else if (dec->avs3_dec.param.p.sqh_max_dpb_size <= 0)
		max_dpb_size_minus1 = 15;
	else
		max_dpb_size_minus1 = dec->avs3_dec.param.p.sqh_max_dpb_size;

	return min((int)(avs3_calc_dpb_size(dec) - 1), max_dpb_size_minus1)  + 1; //Out of memory if using 17
}

static int avs3_set_mmu_config(struct AVS3Decoder_s *dec, bool enable_mmu, bool enable_dw_mmu)
{
#ifdef AVS3_10B_MMU
	if (enable_mmu && !dec->mmu_enable) {
		dec->mmu_enable = 1;
		dec->frame_mmu_map_addr = decoder_dma_alloc_coherent(&dec->frame_mmu_map_handle,
					get_frame_mmu_map_size(),
					&dec->frame_mmu_map_phy_addr, "AVS3_MMU_BUF");
		if (dec->frame_mmu_map_addr == NULL) {
			avs3_err(dec, 0, "%s: failed to alloc count_buffer\n", __func__);
			return -1;
		}
		memset(dec->frame_mmu_map_addr, 0, get_frame_mmu_map_size());
#ifdef NEW_FB_CODE
		if (dec->front_back_mode && dec->frame_mmu_map_addr_1 == NULL) {
			dec->frame_mmu_map_addr_1 =
				decoder_dma_alloc_coherent(&dec->frame_mmu_map_handle_1,
				get_frame_mmu_map_size(),
				&dec->frame_mmu_map_phy_addr_1, "AVS3_MMU_1_BUF");
			if (dec->frame_mmu_map_addr_1 == NULL) {
				avs3_err(dec, 0, "%s: failed to alloc count_buffer\n", __func__);
				return -1;
			}
			memset(dec->frame_mmu_map_addr_1, 0, get_frame_mmu_map_size());
		}
#endif
	}
#endif

#ifdef AVS3_10B_MMU_DW
	if (enable_dw_mmu && !dec->dw_mmu_enable) {
		dec->dw_mmu_enable = 1;
		dec->dw_frame_mmu_map_addr = decoder_dma_alloc_coherent(&dec->frame_dw_mmu_map_handle,
					get_frame_mmu_map_size(),
					&dec->dw_frame_mmu_map_phy_addr, "AVS3_DWMMU_BUF");
		if (dec->dw_frame_mmu_map_addr == NULL) {
			avs3_err(dec, 0, "%s: failed to alloc count_buffer\n", __func__);
			return -1;
		}
		memset(dec->dw_frame_mmu_map_addr, 0, get_frame_mmu_map_size());
#ifdef NEW_FB_CODE
		if (dec->front_back_mode) {
			dec->dw_frame_mmu_map_addr_1 =
					decoder_dma_alloc_coherent(&dec->frame_dw_mmu_map_handle_1,
					get_frame_mmu_map_size(),
					&dec->dw_frame_mmu_map_phy_addr_1, "AVS3_DWMMU_1_BUF");
			if (dec->dw_frame_mmu_map_addr_1 == NULL) {
				avs3_err(dec, 0, "%s: failed to alloc count_buffer\n", __func__);
				return -1;
			}
			memset(dec->dw_frame_mmu_map_addr_1, 0, get_frame_mmu_map_size());
		}
#endif
	}
#endif

	return 0;
}

static int set_mmu_parm_config(struct AVS3Decoder_s *dec)
{
	int ret = 0;
	int enable_mmu = 0;
	int enable_dw_mmu = 0;

	dec->double_write_mode = get_double_write_mode(dec);

	if ((dec->double_write_mode & 0x10) == 0)
		enable_mmu = 1;
	else
		enable_mmu = 0;

#ifdef AVS3_10B_MMU_DW
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T5D) {
		enable_dw_mmu = (get_double_write_mode(dec) & 0x20) ? 1 : 0;
	} else {
		enable_dw_mmu = 0;
	}
#endif

	if (dec->mmu_enable != enable_mmu ||
		dec->dw_mmu_enable != enable_dw_mmu) {
		ret = avs3_set_mmu_config(dec, enable_mmu, enable_dw_mmu);
	}

	avs3_print(dec, PRINT_FLAG_V4L_DETAIL, "%s mmu_enable:%d dw:%d\n",
		__func__, dec->mmu_enable, dec->double_write_mode);

	return ret;
}

static int vavs3_get_ps_info(struct AVS3Decoder_s *dec, struct aml_vdec_ps_infos *ps)
{
	ps->visible_width 	= dec->frame_width;
	ps->visible_height 	= dec->frame_height;
	ps->coded_width 	= ALIGN(dec->frame_width, 64);
	ps->coded_height 	= ALIGN(dec->frame_height, 64);
	ps->dpb_size 		= dec->avs3_dec.max_pb_size;
	ps->dpb_margin	= dec->dynamic_buf_margin;
	ps->dpb_frames	= vavs3_get_dpb_frames(dec);
	if (ps->dpb_margin + ps->dpb_frames > max_buf_num) {
		u32 delta;
		delta = ps->dpb_margin + ps->dpb_frames - max_buf_num;
		ps->dpb_margin -= delta;
		dec->dynamic_buf_margin = ps->dpb_margin;
	}

	ps->field = V4L2_FIELD_NONE;

	if (dec->init_set_dw_flag)
		set_mmu_parm_config(dec);

	return 0;
}

static void update_comp_info(struct aml_vcodec_ctx *ctx, void *hw)
{
	struct vdec_comp_buf_info info;
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)hw;
	int w = ctx->picinfo.visible_width;
	int h = ctx->picinfo.visible_height;

	if (!w || !h) {
		avs3_print(dec, 0, "comp_info w and h is 0\n");
		return;
	}
	avs3_print(dec, PRINT_FLAG_V4L_DETAIL, "avs3 update comp info\n");
	vavs3_get_comp_buf_info(dec, &info);
	vdec_v4l_set_comp_buf_info(ctx, &info);
}

static int v4l_res_change(struct AVS3Decoder_s *dec)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int ret = 0;

	if (ctx->param_sets_from_ucode &&
		dec->res_ch_flag == 0) {
		struct aml_vdec_ps_infos ps;
		struct vdec_comp_buf_info comp;

		if ((dec->last_width != 0 &&
			dec->last_height != 0) &&
			(dec->frame_width != dec->last_width ||
			dec->frame_height != dec->last_height)) {
			avs3_print(dec, 0, "%s (%d,%d)=>(%d,%d)\n", __func__, dec->last_width,
				dec->last_height, dec->frame_width, dec->frame_height);

			if (get_valid_double_write_mode(dec) != 16) {
				vavs3_get_comp_buf_info(dec, &comp);
				vdec_v4l_set_comp_buf_info(ctx, &comp);
			}

			vavs3_get_ps_info(dec, &ps);
			vdec_v4l_set_ps_infos(ctx, &ps);
			vdec_v4l_res_ch_event(ctx);

			dec->init_pic_w = dec->frame_width;
			dec->init_pic_h = dec->frame_height;
			dec->v4l_params_parsed = false;
			dec->res_ch_flag = 1;
			ctx->v4l_resolution_change = 1;
			dec->resolution_change = true;
			dec->eos = 1;
			avs3_prepare_display_buf(dec, NULL);
			ATRACE_COUNTER("V_ST_DEC-submit_eos", __LINE__);
			notify_v4l_eos(hw_to_vdec(dec));
			ATRACE_COUNTER("V_ST_DEC-submit_eos", 0);
			ret = 1;
		}
	}

	return ret;
}

static void avs3_buf_ref_process_for_exception(struct AVS3Decoder_s *dec, bool is_front)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	struct aml_buf *aml_buf = NULL;
	int cur_idx = is_front ? dec->cur_idx: dec->cur_back_idx;

	if (is_front)
		dec->cur_idx = INVALID_IDX;
	else
		dec->cur_back_idx = INVALID_IDX;

	if (cur_idx != INVALID_IDX) {
		aml_buf = (struct aml_buf *)dec->m_BUF[cur_idx].v4l_ref_buf_addr;

		avs3_print(dec, AVS3_DBG_BUFMGR,
			"process_for_exception: dma addr(0x%lx)\n",
			avs3_dec->pic_pool[cur_idx].buf_cfg.cma_alloc_addr);

		aml_buf_put_ref(&ctx->bm, aml_buf);
		aml_buf_put_ref(&ctx->bm, aml_buf);

		avs3_dec->pic_pool[cur_idx].buf_cfg.cma_alloc_addr = 0;
		avs3_dec->pic_pool[cur_idx].buf_cfg.vf_ref = 0;
		dec->m_BUF[cur_idx].v4l_ref_buf_addr = 0;
	}
}

int check_rpm_info(struct AVS3Decoder_s *dec)
{
	int frame_width = dec->avs3_dec.param.p.sqh_horizontal_size;
	int frame_height = dec->avs3_dec.param.p.sqh_vertical_size;

	if (is_oversize(frame_width, frame_height))
		return 1;

	return 0;
}

static irqreturn_t vavs3_isr_thread_fn(int irq, void *data)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)data;
	DEC_CTX *ctx = &dec->avs3_dec.ctx;
	struct aml_vcodec_ctx *v4l2_ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	unsigned int dec_status = dec->dec_status;
	int i, ret;
	int32_t start_code = 0;
#ifdef NEW_FB_CODE
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
#endif
	unsigned char avs3_bi_mid_ptr;
	int first_init_pic_list = 0;

	struct vdec_s *vdec = hw_to_vdec(dec);

#if 0
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"%s decode_status 0x%x process_state %d lcu 0x%x\n",
		__func__, dec_status, dec->process_state,
		READ_VREG(HEVC_PARSER_LCU_START));
#else
	if (debug & AVS3_DBG_IRQ_EVENT) {
		if (dec->front_back_mode != 1)
			avs3_print(dec, 0,
				"avs3 isr dec status  = 0x%x, debug_tag 0x%x, lcu 0x%x shiftbyte 0x%x (%x %x lev %x, wr %x, rd %x)\n",
				dec_status, READ_HREG(DEBUG_REG1), READ_VREG(HEVC_PARSER_LCU_START),
				READ_VREG(HEVC_SHIFT_BYTE_COUNT),
				READ_VREG(HEVC_STREAM_START_ADDR),
				READ_VREG(HEVC_STREAM_END_ADDR),
				READ_VREG(HEVC_STREAM_LEVEL),
				READ_VREG(HEVC_STREAM_WR_PTR),
				READ_VREG(HEVC_STREAM_RD_PTR)
			);
		else
			avs3_print(dec, 0,
				"avs3 isr dec status  = 0x%x, debug_tag 0x%x, lcu 0x%x shiftbyte 0x%x (%x %x lev %x, wr %x, rd %x) [BE] pc %x psr %x DEC_STATUS %x\n",
				dec_status, READ_HREG(DEBUG_REG1), READ_VREG(HEVC_PARSER_LCU_START),
				READ_VREG(HEVC_SHIFT_BYTE_COUNT),
				READ_VREG(HEVC_STREAM_START_ADDR),
				READ_VREG(HEVC_STREAM_END_ADDR),
				READ_VREG(HEVC_STREAM_LEVEL),
				READ_VREG(HEVC_STREAM_WR_PTR),
				READ_VREG(HEVC_STREAM_RD_PTR),
				READ_VREG(HEVC_MPC_E_DBE),
			READ_VREG(HEVC_MPSR_DBE),
			READ_VREG(HEVC_DEC_STATUS_DBE)
			);
	}
	if (udebug_flag) {
		uint debug_tag = READ_HREG(DEBUG_REG1);

		if (debug_tag != 0) {
			handle_ucode_dbg(dec, debug_tag);
			//dec->process_busy = 0;
			//return IRQ_HANDLED;
		}
	}

#endif

	if ((dec_status == AVS3_HEAD_PIC_I_READY) ||
		(dec_status == AVS3_HEAD_PIC_PB_READY)) {
		decoder_trace(dec->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_START, TRACE_BASIC);
	} else if (dec_status == HEVC_DECPIC_DATA_DONE) {
		decoder_trace(dec->trace.decode_time_name, DECODER_ISR_THREAD_PIC_DONE_START, TRACE_BASIC);
	}

#ifndef G12A_BRINGUP_DEBUG
	if (dec->eos) {
		goto irq_handled_exit;
	}
#endif
	dec->wait_buf = 0;
	if (dec_status == AVS3_DECODE_BUFEMPTY) {
		if (dec->m_ins_flag) {
			if (!vdec_frame_based(hw_to_vdec(dec)))
				dec_again_process(dec);
			else {
				struct avs3_frame_s *pic = dec->avs3_dec.cur_pic;

				if (dec->cur_idx != INVALID_IDX) {
					if (pic != NULL)
						pic->poc = ctx->info.pic_header.dtr;
					update_decoded_pic(dec);
					check_pic_error(dec, pic);
#ifdef AVS2_10B_MMU
					if (dec->front_back_mode == 0)
						avs2_recycle_mmu_buf_tail(dec);
#endif

#ifdef NEW_FB_CODE
					if ((dec->front_back_mode == 1) && pic)
						pic->drop_flag = 1;
#endif
				} else {
#ifdef NEW_FB_CODE
					mutex_lock(&dec->fb_mutex);
#endif
					vdec_v4l_post_error_frame_event(v4l2_ctx);
#ifdef NEW_FB_CODE
					mutex_unlock(&dec->fb_mutex);
#endif
				}

				dec->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
				if (dec->front_back_mode == 1) {
					amhevc_stop_f();
				} else
#endif
				amhevc_stop();
				vdec_schedule_work(&dec->work);
			}
		}
		goto irq_handled_exit;
	} else if ((dec_status == HEVC_DECPIC_DATA_DONE) ||
		(dec_status == HEVC_DECPIC_DATA_ERROR)) {
		struct avs3_frame_s *pic = dec->avs3_dec.cur_pic;
		u32 shiftbytes = 0;

		if ((dec->front_back_mode == 1) && efficiency_mode && (dec_status == HEVC_DECPIC_DATA_DONE)) {
			if (!wait_for_completion_timeout(&dec->complete, msecs_to_jiffies(34)))
				avs3_print(dec, 0, "!!!wait for completion timeout %d\n", __LINE__);
		}

		if (pic != NULL) {
			pic->poc = ctx->info.pic_header.dtr;

			if (dec->mmu_enable) {
				struct aml_buf *aml_buf = index_to_aml_buf(dec, pic->BUF_index);

				dec->afbc_buf_table[aml_buf->fbc->index].POC = pic->poc;
			}
		}
		if (dec_status == HEVC_DECPIC_DATA_DONE) {
			vdec->front_pic_done = true;
			vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_DECODED_FRAME, CORE_MASK_HEVC);
		}

		if (pic && (vdec_stream_based(hw_to_vdec(dec)))
			&& (dec_status == HEVC_DECPIC_DATA_DONE))
			pic->stream_size = vdec_get_stream_size(hw_to_vdec(dec));

		WRITE_VREG(HEVC_PARSER_DEBUG_IDX, 0xb);
		shiftbytes = READ_VREG(HEVC_PARSER_DEBUG_DAT) & 0xffff;
		if ((shiftbytes > over_decoder_shiftbytes) && (pic != NULL)) {
			pic->error_mark = 1;
			pic->need_mmu_copy = 2;
			avs3_print(dec, PRINT_FLAG_VDEC_STATUS, "%s: over decoder(0x%x),set pic error\n",
				__func__, shiftbytes);
		}

		if (dec->front_back_mode == 0) {
			avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
				"HEVC_DECPIC_DATA_DONE: decode_idx %d poc %d stream crc %x shiftcnt=0x%x, HEVC_SAO_CRC %x HEVC_SAO_MMU_STATUS %x\n",
				dec->frame_count,
				pic->poc,
				READ_VREG(HEVC_STREAM_CRC),
				READ_VREG(HEVC_SHIFT_BYTE_COUNT),
				READ_VREG(HEVC_SAO_CRC),
				READ_VREG(HEVC_SAO_MMU_STATUS));

			if (debug & AVS3_DBG_BUFMGR_DETAIL) {
				avs3_print(dec, 0, "HEVC_CM_BODY_START_ADDR = %x\n", READ_VREG(HEVC_CM_BODY_START_ADDR));
				avs3_print(dec, 0, "HEVC_CM_HEADER_START_ADDR = %x\n", READ_VREG(HEVC_CM_HEADER_START_ADDR));
				avs3_print(dec, 0, "HEVC_SAO_Y_START_ADDR = %x\n", READ_VREG(HEVC_SAO_Y_START_ADDR));
				avs3_print(dec, 0, "HEVC_SAO_Y_LENGTH = %x\n", READ_VREG(HEVC_SAO_Y_LENGTH));
				avs3_print(dec, 0, "HEVC_SAO_C_START_ADDR = %x\n", READ_VREG(HEVC_SAO_C_START_ADDR));
				avs3_print(dec, 0, "HEVC_SAO_C_LENGTH = %x\n", READ_VREG(HEVC_SAO_C_LENGTH));
				avs3_print(dec, 0, "HEVC_SAO_Y_WPTR = %x\n", READ_VREG(HEVC_SAO_Y_WPTR));
				avs3_print(dec, 0, "HEVC_SAO_C_WPTR = %x\n", READ_VREG(HEVC_SAO_C_WPTR));

				avs3_print(dec, 0, "HEVC_SAO_CTRL0 = %x\n", READ_VREG(HEVC_SAO_CTRL0));
				avs3_print(dec, 0, "HEVC_SAO_CTRL1 = %x\n", READ_VREG(HEVC_SAO_CTRL1));
				avs3_print(dec, 0, "HEVC_SAO_CTRL2 = %x\n", READ_VREG(HEVC_SAO_CTRL2));
				avs3_print(dec, 0, "HEVC_SAO_CTRL3 = %x\n", READ_VREG(HEVC_SAO_CTRL3));
				avs3_print(dec, 0, "HEVC_SAO_CTRL4 = %x\n", READ_VREG(HEVC_SAO_CTRL4));
				avs3_print(dec, 0, "HEVC_SAO_CTRL5 = %x\n", READ_VREG(HEVC_SAO_CTRL5));
			}

		} else {
			if (pic != NULL)
				avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
					"FrontEnd data done %d, fb_rd_pos %d, pic index %d, poc %d stream crc %x shiftbyte %x\n",
					avs3_dec->frontend_decoded_count, avs3_dec->fb_rd_pos, pic->index, pic->poc,
					READ_VREG(HEVC_STREAM_CRC), READ_VREG(HEVC_SHIFT_BYTE_COUNT));
			else
				avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
					"FrontEnd data done %d, fb_rd_pos %d, stream crc %x shiftbyte %x\n",
					avs3_dec->frontend_decoded_count, avs3_dec->fb_rd_pos,
					READ_VREG(HEVC_STREAM_CRC), READ_VREG(HEVC_SHIFT_BYTE_COUNT));
		}

		dec->start_decoding_flag |= 0x3;
		if (dec->m_ins_flag) {
			if ((dec_status == HEVC_DECPIC_DATA_ERROR) && pic)
				pic->error_mark = 1;
			set_cuva_data(dec);
			update_decoded_pic(dec);
			check_pic_error(dec, pic);
			if (pic && dec->avs3_dec.ctx.pic_cnt == 1) {
				dec->avs3_dec.ctx.pic->is_ref = 1;
				avs3_prepare_display_buf(dec, pic);
			}

			if (pic) {
				if ((dec->front_back_mode == 0) && (pic->need_mmu_copy == 0)) {
					avs3_recycle_mmu_buf_tail(dec);
				} else if ((dec->front_back_mode == 0) && (pic->need_mmu_copy == 2)) {
					dec->cur_fb_idx_mmu = INVALID_IDX;
				}
			}

			get_picture_qos_info(dec, false);
			dec->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
			if (dec->front_back_mode) {
				/*simulation code: if (dec_status == HEVC_DECPIC_DATA_DONE) {*/
				if (pic != NULL)
					front_decpic_done_update(dec, 1); /*not multi pictures in one packe*/
			} else
#endif
			amhevc_stop();
			decoder_trace(dec->trace.decode_time_name, DECODER_ISR_THREAD_EDN, TRACE_BASIC);
			avs3_work_implement(dec);
		}
		goto irq_handled_exit;
	}
#if 0
	if (dec_status == AVS3_EOS) {
		if (dec->m_ins_flag)
			reset_process_time(dec);

		avs3_print(dec, AVS3_DBG_BUFMGR,
			"AVS3_EOS, flush buffer\n");

		avs3_post_process(&dec->avs3_dec);
		avs3_prepare_display_buf(dec);

		avs3_print(dec, AVS3_DBG_BUFMGR,
			"send AVS3_10B_DISCARD_NAL\n");
		WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_10B_DISCARD_NAL);
		if (dec->m_ins_flag) {
			update_decoded_pic(dec);
			dec->dec_result = DEC_RESULT_DONE;
			amhevc_stop();
			vdec_schedule_work(&dec->work);
		}
		goto irq_handled_exit;
	} else
#endif
	if (dec_status == AVS3_DECODE_OVER_SIZE) {
		avs3_print(dec, 0,
			"avs3  decode oversize !!\n");
		debug |= (AVS3_DBG_DIS_LOC_ERROR_PROC |
			AVS3_DBG_DIS_SYS_ERROR_PROC);
		dec->fatal_error |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
		goto irq_handled_exit;
	}

	if (dec_status == AVS3_HEAD_SEQ_READY)
		start_code = SEQUENCE_HEADER_CODE;
	else if (dec_status == AVS3_HEAD_PIC_I_READY)
		start_code = I_PICTURE_START_CODE;
	else if (dec_status == AVS3_HEAD_PIC_PB_READY)
		start_code = PB_PICTURE_START_CODE;
	else if (dec_status == AVS3_HEAD_SEQ_END_READY)
		start_code = SEQUENCE_END_CODE;
	else if (dec_status == AVS3_STARTCODE_SEARCH_DONE)
		/*VIDEO_EDIT_CODE*/
		start_code = READ_VREG(CUR_NAL_UNIT_TYPE);
	else {
		goto irq_handled_exit_and_start_timer;
	}
	if (dec->process_state ==
			PROC_STATE_HEAD_AGAIN
			) {
		if ((start_code == I_PICTURE_START_CODE)
		|| (start_code == PB_PICTURE_START_CODE)) {
			avs3_print(dec, 0,
				"PROC_STATE_HEAD_AGAIN error, start_code 0x%x!!!\n",
				start_code);
			goto irq_handled_exit_and_start_timer;
		} else {
			avs3_print(dec, AVS3_DBG_BUFMGR,
				"PROC_STATE_HEAD_AGAIN, start_code 0x%x\n",
				start_code);
			dec->process_state = PROC_STATE_HEAD_DONE;
			WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
			goto irq_handled_exit_and_start_timer;
		}
	} else if (dec->process_state ==
			PROC_STATE_DECODE_AGAIN) {
		if ((start_code == I_PICTURE_START_CODE)
		|| (start_code == PB_PICTURE_START_CODE)) {
			avs3_print(dec, AVS3_DBG_BUFMGR,
				"PROC_STATE_DECODE_AGAIN=> decode_slice, start_code 0x%x\n",
				start_code);
			goto decode_slice;
		} else {
			avs3_print(dec, 0,
				"PROC_STATE_DECODE_AGAIN, start_code 0x%x!!!\n",
				start_code);
			WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
			goto irq_handled_exit_and_start_timer;
		}
	}

	if ((start_code == I_PICTURE_START_CODE)
		|| (start_code == PB_PICTURE_START_CODE)
		|| (start_code == SEQUENCE_END_CODE)
		|| (start_code == VIDEO_EDIT_CODE)) {

		if (dec->avs3_dec.cur_pic != NULL) {
#ifndef NEW_FB_CODE
			int32_t ii;
#endif
			if (debug & AVS3_DBG_PRINT_PIC_LIST)
				print_pic_pool(avs3_dec, "before post process");
			ret = avs3_bufmgr_post_process(avs3_dec);

			if (debug & AVS3_DBG_PRINT_PIC_LIST)
				print_pic_pool(&dec->avs3_dec, "after post_process");

			if ((dec->front_back_mode != 1) || !efficiency_mode)
				avs3_prepare_display_buf(dec, NULL);
			dec->avs3_dec.cur_pic = NULL;
		}
	}

	if ((dec_status == AVS3_HEAD_PIC_I_READY)
		|| (dec_status == AVS3_HEAD_PIC_PB_READY)) {

		if (debug & AVS3_DBG_SEND_PARAM_WITH_REG) {
			get_rpm_param(dec, &dec->avs3_dec.param);
		} else {
			decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_RPM_START, TRACE_BASIC);
			if (efficiency_mode) {
				memcpy(dec->avs3_dec.param.l.data, dec->rpm_ptr,
					(RPM_VALID_END - RPM_BEGIN) * sizeof(dec->rpm_ptr[0]));
			} else {
				for (i = 0; i < (RPM_VALID_END - RPM_BEGIN); i += 4) {
					int ii;
					for (ii = 0; ii < 4; ii++)
						dec->avs3_dec.param.l.data[i + ii] = dec->rpm_ptr[i + 3 - ii];
				}
			}
			decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_RPM_END, TRACE_BASIC);
		}
#if 0 //def SANITY_CHECK
		if (dec->avs3_dec.param.p.num_of_ref_cur >
			dec->avs3_dec.ref_maxbuffer) {
			pr_info("Warning: Wrong num_of_ref_cur %d, force to %d\n",
				dec->avs3_dec.param.p.num_of_ref_cur,
				dec->avs3_dec.ref_maxbuffer);
			dec->avs3_dec.param.p.num_of_ref_cur =
				dec->avs3_dec.ref_maxbuffer;
		}
#endif

		debug_buffer_mgr_more(dec);
		get_frame_rate(&dec->avs3_dec.param, dec);

		ret = check_rpm_info(dec);
		if (ret) {

			mutex_lock(&dec->fb_mutex);
			vdec_v4l_post_error_frame_event(v4l2_ctx);
			mutex_unlock(&dec->fb_mutex);

			dec->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
			if (dec->front_back_mode == 1)
				amhevc_stop_f();
			else
#endif
			amhevc_stop();
			avs3_print(dec, 0, "rmp info error ret %d\n", ret);
			vdec_schedule_work(&dec->work);
			goto irq_handled_exit;
		}

		if (dec->avs3_dec.param.p.video_signal_type & (1<<14)) {
			union param_u *pPara;

			avs3_print(dec, AVS3_DBG_HDR_INFO, "avs3 HDR meta data present\n");
			pPara = &dec->avs3_dec.param;

			/*clean this flag*/
			pPara->p.video_signal_type &= ~(1<<14);

			dec->vf_dp.present_flag = 1;

			dec->vf_dp.white_point[0] = pPara->p.white_point_x;
			avs3_print(dec, AVS3_DBG_HDR_INFO,
				"white_point[0]:0x%x\n",
				dec->vf_dp.white_point[0]);

			dec->vf_dp.white_point[1] = pPara->p.white_point_y;
			avs3_print(dec, AVS3_DBG_HDR_INFO,
				"white_point[1]:0x%x\n",
				dec->vf_dp.white_point[1]);

			for (i = 0; i < 3; i++) {
				dec->vf_dp.primaries[i][0] = pPara->p.display_primaries_x[i];
				avs3_print(dec, AVS3_DBG_HDR_INFO,
					"primaries[%d][0]:0x%x\n",
					i, dec->vf_dp.primaries[i][0]);
			}

			for (i = 0; i < 3; i++) {
				dec->vf_dp.primaries[i][1] = pPara->p.display_primaries_y[i];
				avs3_print(dec, AVS3_DBG_HDR_INFO,
					"primaries[%d][1]:0x%x\n",
					i, dec->vf_dp.primaries[i][1]);
			}

			dec->vf_dp.luminance[0] = pPara->p.max_display_mastering_luminance;
			avs3_print(dec, AVS3_DBG_HDR_INFO,
				"luminance[0]:0x%x\n",
				dec->vf_dp.luminance[0]);

			dec->vf_dp.luminance[1] = pPara->p.min_display_mastering_luminance;
			avs3_print(dec, AVS3_DBG_HDR_INFO,
				"luminance[1]:0x%x\n",
				dec->vf_dp.luminance[1]);

			dec->vf_dp.content_light_level.present_flag = 1;
			dec->vf_dp.content_light_level.max_content = pPara->p.max_content_light_level;
			avs3_print(dec, AVS3_DBG_HDR_INFO,
				"max_content:0x%x\n",
				dec->vf_dp.content_light_level.max_content);

			dec->vf_dp.content_light_level.max_pic_average = pPara->p.max_picture_average_light_level;

			avs3_print(dec, AVS3_DBG_HDR_INFO,
				"max_pic_average:0x%x\n",
				dec->vf_dp.content_light_level.max_pic_average);
		}

		if (dec->video_ori_signal_type !=
			((dec->avs3_dec.param.p.video_signal_type << 16)
			| dec->avs3_dec.param.p.color_description)) {
			u32 v = dec->avs3_dec.param.p.video_signal_type;
			u32 c = dec->avs3_dec.param.p.color_description;
			u32 convert_c = c;

			if (v & 0x2000) {
				avs3_print(dec, AVS3_DBG_HDR_INFO,
					"video_signal_type present:\n");
				avs3_print(dec, AVS3_DBG_HDR_INFO,
					" %s %s\n",
					video_format_names[(v >> 10) & 7],
					((v >> 9) & 1) ? "full_range" : "limited");
				if (v & 0x100) {
					u32 transfer;
					u32 maxtrix;

					avs3_print(dec, AVS3_DBG_HDR_INFO,
						"color_description present:\n");
					avs3_print(dec, AVS3_DBG_HDR_INFO,
						"color_primarie = %d\n",
						v & 0xff);
					avs3_print(dec, AVS3_DBG_HDR_INFO,
						"transfer_characteristic = %d\n",
						(c >> 8) & 0xff);
					avs3_print(dec, AVS3_DBG_HDR_INFO,
						"  matrix_coefficient = %d\n",
						c & 0xff);

					transfer = (c >> 8) & 0xFF;
					if (transfer >= 15)
						avs3_print(dec, AVS3_DBG_HDR_INFO,
							"unsupport transfer_characteristic\n");
					else if (transfer  == 14)
						transfer = 18; /* HLG */
					else if (transfer == 13)
						transfer = 32;
					else if (transfer == 12)
						transfer = 16;
					else if (transfer == 11)
						transfer = 15;

					maxtrix = c & 0xFF;
					if (maxtrix >= 10)
						avs3_print(dec, AVS3_DBG_HDR_INFO,
							"unsupport matrix_coefficient\n");
					else if (maxtrix == 9)
						maxtrix = 10;
					else if (maxtrix == 8)
						maxtrix = 9;

					convert_c = (transfer << 8) | (maxtrix);

					avs3_print(dec, AVS3_DBG_HDR_INFO,
						" convered c:0x%x\n",
						convert_c);
				}
			}

			if (enable_force_video_signal_type)
				dec->video_signal_type
					= force_video_signal_type;
			else {
				dec->video_signal_type
					= (v << 16) | convert_c;

				dec->video_ori_signal_type
					= (v << 16) | c;
			}

			video_signal_type = dec->video_signal_type;
		}

		dec->frame_width = dec->avs3_dec.param.p.sqh_horizontal_size;
		dec->frame_height = dec->avs3_dec.param.p.sqh_vertical_size;

		if (dec->metadata_config_flag & THUMBNAIL_MODE_FLAG) {
			int dec_res_available = -1;
			dec_res_available = check_dec_res_available(vdec, dec->chunk->size, dec->frame_width, dec->frame_height);
			if (dec_res_available != true) {
				avs3_print(dec, 0, "i_oversize, post unsupport\n");
				dec->fatal_error |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
				vdec_v4l_post_error_event(v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
				amhevc_stop();
				dec->dec_result = DEC_RESULT_DONE;
				vdec_schedule_work(&dec->work);
				goto irq_handled_exit;
			}
		}

		if ((start_code == I_PICTURE_START_CODE) &&
			(!is_oversize(dec->frame_width, dec->frame_height))) {
			if (!v4l_res_change(dec)) {
				if (v4l2_ctx->param_sets_from_ucode && !dec->v4l_params_parsed) {
					struct aml_vdec_ps_infos ps;
					struct vdec_comp_buf_info comp;

					avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "set ucode parse\n");
					if (get_valid_double_write_mode(dec) != 16) {
						vavs3_get_comp_buf_info(dec, &comp);
						vdec_v4l_set_comp_buf_info(v4l2_ctx, &comp);
					}

					vavs3_get_ps_info(dec, &ps);
					/*notice the v4l2 codec.*/
					vdec_v4l_set_ps_infos(v4l2_ctx, &ps);
					dec->init_pic_w = dec->frame_width;
					dec->init_pic_h = dec->frame_height;
					dec->last_width = dec->frame_width;
					dec->last_height = dec->frame_height;
					v4l_avs3_collect_stream_info(vdec, dec, &ps);
					v4l2_ctx->dec_intf.decinfo_event_report(v4l2_ctx, AML_DECINFO_EVENT_STATISTIC, NULL);
					dec->v4l_params_parsed = true;
					dec->process_busy = 0;
#ifdef NEW_FB_CODE
					if (dec->m_ins_flag) {
						u32 width = avs3_dec->param.p.sqh_horizontal_size;
						u32 height = avs3_dec->param.p.sqh_vertical_size;
						u8 bit_depth = (u8)avs3_dec->param.p.sqh_encoding_precision;
						int cur_mmu_fb_4k_number = 0;

						width = ((width + MINI_SIZE - 1) >> MINI_SIZE_LOG2) << MINI_SIZE_LOG2;
						height = ((height   + MINI_SIZE - 1) >> MINI_SIZE_LOG2) << MINI_SIZE_LOG2;
						bit_depth = (bit_depth == 2) ? 10 : 8;
						cur_mmu_fb_4k_number = dec->fb_ifbuf_num * avs3_mmu_page_num(dec,
							width, height, (bit_depth == 10));

						if ((dec->front_back_mode == 1) &&
							(start_code == I_PICTURE_START_CODE) &&
							(dec->mmu_fb_4k_number < cur_mmu_fb_4k_number) &&
							(cur_mmu_fb_4k_number > 0)) {
							amhevc_stop_f();
							avs3_print(dec, AVS3_DBG_BUFMGR, "need realloc mmu fb\n");
							uninit_mmu_fb_bufstate(dec);
							init_mmu_fb_bufstate(dec, cur_mmu_fb_4k_number);
						}
					}
#endif
					dec_again_process(dec);
					return IRQ_HANDLED;
				} else {
					struct vdec_pic_info pic = {0};

					vdec_v4l_get_pic_info(v4l2_ctx, &pic);
					dec->avs3_dec.max_pb_size = pic.dpb_frames + pic.dpb_margin;
					if (dec->avs3_dec.max_pb_size > MAX_BUF_NUM)
						dec->avs3_dec.max_pb_size = MAX_BUF_NUM;
					if (dec->avs3_dec.max_pb_size > FRAME_BUFFERS)
						dec->avs3_dec.max_pb_size = FRAME_BUFFERS;

					vdec_parms_setup_and_sanity_check(dec);
				}
			} else {
				dec->process_busy = 0;
				dec_again_process(dec);
				return IRQ_HANDLED;
			}
		}
	}

	if (start_code == SEQUENCE_HEADER_CODE) {
		avs3_print(dec, AVS3_DBG_BUFMGR_MORE, " ## SEQUENCE_HEADER_CODE ##\n");
		dec->avs3_dec.seq_change_flag = 1;
		dec->avs3_dec.init_hw_flag = 0;
	}

	if (dec->has_i_frame == 0 &&
		start_code == PB_PICTURE_START_CODE) {
		dec->dec_result = DEC_RESULT_DONE;
#ifdef NEW_FB_CODE
		if (dec->front_back_mode == 1)
			amhevc_stop_f();
		else
#endif
		amhevc_stop();
		avs3_print(dec, 0, "no i frame!!\n");
		vdec_schedule_work(&dec->work);
		goto irq_handled_exit;
	}

	mutex_lock(&dec->slice_header_lock);
	if (start_code == SEQUENCE_END_CODE) {
		avs3_bufmgr_process(&dec->avs3_dec, SEQUENCE_END_CODE);
		WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
	} else if (start_code == SEQUENCE_HEADER_CODE ||
		start_code == VIDEO_EDIT_CODE) {
		/*if (dec->m_ins_flag &&
		vdec_frame_based(hw_to_vdec(dec)))
		dec->start_decoding_flag |= 0x1;*/
		dec->process_state = PROC_STATE_HEAD_DONE;
		WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
	} else if (start_code == I_PICTURE_START_CODE ||
		start_code == PB_PICTURE_START_CODE) {
		struct aml_vcodec_ctx *v4l_ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
		avs3_frame_t *cur_pic;
		ret = 0;

		avs3_print(dec, AVS3_DBG_BUFMGR, "========== Picture %d\n", avs3_dec->decode_id++);
		//avs3_dec->ins_offset = 0; //move to init_pic_list_hw_fb
		if (debug & AVS3_DBG_PRINT_PIC_LIST)
			print_pic_pool(avs3_dec, "before bufmgr process");
		if (is_avs3_print_param()) {
			print_param(avs3_dec, &avs3_dec->param);
			print_alf_param(avs3_dec, &avs3_dec->param);
		}

		decoder_trace(dec->trace.decode_header_memory_time_name, 9, TRACE_BASIC);

		if (avs3_dec->seq_change_flag) {
			avs3_bufmgr_process(avs3_dec, SEQUENCE_HEADER_CODE);
			avs3_dec->seq_change_flag = 0;
		}

		ret = avs3_bufmgr_process(avs3_dec, start_code);
		if (debug & AVS3_DBG_PRINT_PIC_LIST)
			print_pic_pool(avs3_dec, "after bufmgr process");

		if (start_code == I_PICTURE_START_CODE) {
			if (((dec->error_handle_policy & 0x4) == 0) &&
				!(IS_8K_SIZE(dec->avs3_dec.img.width, dec->avs3_dec.img.height)) &&
				((dec->mmu_copy_disable == false)))
				vdec_set_mmu_copy_flag(true);
			else
				vdec_set_mmu_copy_flag(false);
		}

		if (dec->pic_list_init_flag == 0) {
			init_pic_list(dec);
#ifdef NEW_FB_CODE
			if ((dec->front_back_mode == 1) ||
				(dec->front_back_mode == 3))
				init_pic_list_hw_fb(dec);
			else
#endif
			init_pic_list_hw(dec);
			first_init_pic_list = 1;
		}
		decoder_trace(dec->trace.decode_header_memory_time_name, 10, TRACE_BASIC);

		avs3_recycle_frame_buffer(dec);

		if ((ret == 0) && (avs3_dec->cur_pic != NULL)) {
			cur_pic = avs3_dec->cur_pic;
#ifdef NEW_FRONT_BACK_CODE
			cur_pic->width = avs3_dec->img.width;
			cur_pic->height = avs3_dec->img.height;
			cur_pic->depth = avs3_dec->input.sample_bit_depth;
#endif
			if (!dec->m_ins_flag)
				dec->slice_idx++;
			else
				release_cuva_data(cur_pic);
		}

		if (v4l_ctx->param_sets_from_ucode)
			dec->res_ch_flag = 0;
#ifdef I_ONLY_SUPPORT
		if ((start_code == PB_PICTURE_START_CODE) &&
			(dec->i_only & 0x2))
			ret = -2;
#endif

		if (ret == 0) {
#ifdef AVS3_10B_MMU
			if (dec->mmu_enable
#ifdef NEW_FB_CODE
				&& (dec->front_back_mode != 1)
#endif
				) {
				//dec->cur_fb_idx_mmu = avs3_get_current_fbc_index(dec, dec->avs3_dec.cur_pic->index);
				ret = avs3_alloc_mmu(dec,
					cur_pic->index,
					cur_pic->width,
					cur_pic->height,
					cur_pic->depth,
					dec->frame_mmu_map_addr);
				if (ret >= 0) {
					dec->cur_fb_idx_mmu =
						cur_pic->index;
				} else
					avs3_print(dec, 0,"can't alloc need mmu1,idx %d ret =%d\n",
						cur_pic->index, ret);
			}
#endif
#ifdef AVS3_10B_MMU_DW
			if (dec->dw_mmu_enable
#ifdef NEW_FB_CODE
				&& (dec->front_back_mode != 1)
#endif
				) {
				//dec->cur_fb_idx_mmu = avs3_get_current_fbc_index(dec, dec->avs3_dec.cur_pic->index);
				ret = avs3_alloc_dw_mmu(dec,
					cur_pic->index,
					cur_pic->width,
					cur_pic->height,
					cur_pic->depth,
					dec->dw_frame_mmu_map_addr);
				if (ret >= 0) {
					dec->cur_fb_idx_mmu =
						cur_pic->index;
				} else
					avs3_print(dec, 0,"can't alloc need dw mmu1,idx %d ret =%d\n",
						cur_pic->index, ret);
			}
#endif
		}

#ifndef MV_USE_FIXED_BUF
		put_un_used_mv_bufs(dec);

		decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_START, TRACE_BASIC);

		if (ret == 0)
			if (get_mv_buf(dec, cur_pic) < 0)
				ret = -1;

		decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_MEMORY_END, TRACE_BASIC);
#endif
		if (ret) {
			avs3_print(dec, AVS3_DBG_BUFMGR,
				"avs3_bufmgr_process=> %d, AVS3_10B_DISCARD_NAL, dec->cur_fb_idx_mmu %d\n",
				ret, dec->cur_fb_idx_mmu);
			WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_10B_DISCARD_NAL);

#ifdef AVS3_10B_MMU
			if (dec->mmu_enable
#ifdef NEW_FB_CODE
				&& (dec->front_back_mode != 1)
#endif
				)
				avs3_recycle_mmu_buf(dec);
#endif

			if (vdec_frame_based(hw_to_vdec(dec))) {
				mutex_lock(&dec->fb_mutex);
				avs3_buf_ref_process_for_exception(dec, true);
				vdec_v4l_post_error_frame_event(v4l_ctx);
				mutex_unlock(&dec->fb_mutex);
			}

			if (dec->m_ins_flag) {
				int slice_type = 0;

#ifdef NEW_FB_CODE
				mutex_lock(&dec->fb_mutex);
#endif
				if (avs3_dec->cur_pic != NULL) {
					slice_type = avs3_dec->cur_pic->slice_type;
				} else {
					slice_type = dec->avs3_dec.param.p.pic_header_slice_type;
				}

				dec->gvs->frame_count++;
				dec->gvs->drop_frame_count++;
				dec->gvs->error_frame_count++;

				if (slice_type == SLICE_I) {
					dec->gvs->i_lost_frames++;
					dec->gvs->i_concealed_frames++;
					dec->gvs->i_decoded_frames++;
				} else if (slice_type == SLICE_P) {
					dec->gvs->p_lost_frames++;
					dec->gvs->p_concealed_frames++;
					dec->gvs->p_decoded_frames++;
				} else if (slice_type == SLICE_B) {
					dec->gvs->b_lost_frames++;
					dec->gvs->b_concealed_frames++;
					dec->gvs->b_decoded_frames++;
				}

#ifdef NEW_FB_CODE
				mutex_unlock(&dec->fb_mutex);
#endif
				dec->dec_result = DEC_RESULT_ERROR;
				vdec_schedule_work(&dec->work);
			}
			mutex_unlock(&dec->slice_header_lock);
			goto irq_handled_exit;
		} else {
			if (avs3_dec->cur_pic != NULL) {
				dec->gvs->frame_count++;
				if (avs3_dec->cur_pic->slice_type == SLICE_I) {
					dec->gvs->i_decoded_frames++;
				} else if (avs3_dec->cur_pic->slice_type == SLICE_P) {
					dec->gvs->p_decoded_frames++;
				} else if (avs3_dec->cur_pic->slice_type == SLICE_B) {
					dec->gvs->b_decoded_frames++;
				}
			}

			dec->avs3_dec.cur_pic->stream_offset = READ_VREG(HEVC_SHIFT_BYTE_COUNT);

			if (!dec->m_ins_flag) {
				dec->frame_count++;
				decode_frame_count[dec->index]
					= dec->frame_count;
			}
			/*MULTI_INSTANCE_SUPPORT*/
			if (dec->chunk) {
				dec->avs3_dec.cur_pic->pts =
				dec->chunk->pts;
				dec->avs3_dec.cur_pic->pts64 =
				dec->chunk->pts64;
				dec->avs3_dec.cur_pic->pts64 = dec->chunk->timestamp;
			}
			if (vdec->mvfrm)
				dec->avs3_dec.cur_pic->frame_size = vdec->mvfrm->frame_size;
decode_slice:
			dec->avs3_dec.cur_pic->double_write_mode
				= get_double_write_mode(dec);
			dec->avs3_dec.cur_pic->triple_write_mode
				= get_triple_write_mode(dec);

			decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_REGISTER_START, TRACE_BASIC);
#ifdef NEW_FB_CODE
			if (dec->front_back_mode == 1 || dec->front_back_mode == 3) {
				if (!efficiency_mode) {
					config_mc_buffer_fb(dec);
					config_mcrcc_axi_hw_fb(dec);
				}
				config_mpred_hw_fb(dec);
				if (!efficiency_mode) {
					config_dblk_hw_fb(dec);
					config_sao_hw_fb(dec);
					config_alf_hw_fb(dec);
				}
			} else {
#endif
				config_mc_buffer(dec);
#ifdef NEW_FB_CODE
				if (dec->front_back_mode == 0)
#endif
					config_mcrcc_axi_hw(dec);
				config_mpred_hw(dec);
				config_dblk_hw(dec);
				config_sao_hw(dec);
				config_alf_hw(dec);
#ifdef NEW_FB_CODE
			}
#endif
			decoder_trace(dec->trace.decode_header_memory_time_name, TRACE_HEADER_REGISTER_END, TRACE_BASIC);

			// HEVC_PARSER_HEADER_INFO :
			// bit[30]    --  avs3_bi_mid_ptr  // (ctx->ptr - ctx->refp[0][REFP_0].ptr == ctx->refp[0][REFP_1].ptr - ctx->ptr)
			// bit[21:16] --  ctx->dpm.num_refp[REFP_1]
			// bit[15:10] --  ctx->dpm.num_refp[REFP_0]
			avs3_bi_mid_ptr = (ctx->ptr - ctx->refp[0][REFP_0].ptr == ctx->refp[0][REFP_1].ptr - ctx->ptr);
			WRITE_VREG(HEVC_PARSER_HEADER_INFO, (ctx->dpm.num_refp[REFP_0]<<10) | (ctx->dpm.num_refp[REFP_1]<<16) | (avs3_bi_mid_ptr<<30));

#ifdef BUFMGR_ONLY
			WRITE_VREG(NAL_SEARCH_CTL, 0x1);
#else
			WRITE_VREG(NAL_SEARCH_CTL, 0);
#endif

#ifdef NEW_FRONT_BACK_CODE
			if ((!efficiency_mode) && (dec->front_back_mode == 1 ||
				dec->front_back_mode == 3)) {

				WRITE_BACK_RET(avs3_dec);
				avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
					"write system instruction, ins_offset = %d, addr = 0x%x\n",
					avs3_dec->ins_offset, avs3_dec->fr.sys_imem_ptr);

				avs3_dec->sys_imem_ptr = avs3_dec->fr.sys_imem_ptr;
				avs3_dec->sys_imem_ptr_v = avs3_dec->fr.sys_imem_ptr_v;

#ifdef LARGE_INSTRUCTION_SPACE_SUPPORT
				if (avs3_dec->ins_offset > 512) {
					avs3_print(dec, 0,
						"!!!!!Error!!!!!!!!, ins_offset %d is too big (>512)\n", avs3_dec->ins_offset);
					avs3_dec->ins_offset = 512;
				} else if (avs3_dec->ins_offset < 256) {
					avs3_dec->ins_offset = 256;
					WRITE_BACK_RET(avs3_dec);
				}

				memcpy(avs3_dec->sys_imem_ptr_v, (void*)(&avs3_dec->instruction[0]), avs3_dec->ins_offset*4);
				//copyToDDR_32bits(dec->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
					"cur_imem_ptr_v 0x%x: %02x %02x %02x %02x\n",
					avs3_dec->sys_imem_ptr_v,
					((u8 *)avs3_dec->sys_imem_ptr_v)[0], ((u8 *)avs3_dec->sys_imem_ptr_v)[1],
					((u8 *)avs3_dec->sys_imem_ptr_v)[2], ((u8 *)avs3_dec->sys_imem_ptr_v)[3]);
				avs3_dec->sys_imem_ptr += 2 * FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
				avs3_dec->sys_imem_ptr_v += 2 * FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#else
				if (avs3_dec->ins_offset > 256) {
					avs3_print(dec, 0,
						"!!!!!Error!!!!!!!!, ins_offset %d is too big (>256)\n", avs3_dec->ins_offset);
					avs3_dec->ins_offset = 256;
				}

				memcpy(avs3_dec->sys_imem_ptr_v, (void*)(&avs3_dec->instruction[0]), avs3_dec->ins_offset*4);
				//copyToDDR_32bits(dec->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
				avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
					"cur_imem_ptr_v 0x%x: %02x %02x %02x %02x\n",
					avs3_dec->sys_imem_ptr_v,
					((u8 *)avs3_dec->sys_imem_ptr_v)[0], ((u8 *)avs3_dec->sys_imem_ptr_v)[1],
					((u8 *)avs3_dec->sys_imem_ptr_v)[2], ((u8 *)avs3_dec->sys_imem_ptr_v)[3]);
				avs3_dec->sys_imem_ptr += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
				avs3_dec->sys_imem_ptr_v +=FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#endif
				if (avs3_dec->sys_imem_ptr >= avs3_dec->fb_buf_sys_imem.buf_end) {
					avs3_print(dec, AVS3_DBG_BUFMGR,
						"sys_imem_ptr is 0x%x, wrap around\n", avs3_dec->sys_imem_ptr);
					avs3_dec->sys_imem_ptr = avs3_dec->fb_buf_sys_imem.buf_start;
					avs3_dec->sys_imem_ptr_v = avs3_dec->fb_buf_sys_imem_addr;
				}
				if (dec->front_back_mode == 1) {
					//WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 8);
					//WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, sys_imem_ptr);
					//imem_count++;
					WRITE_VREG(DOS_HEVC_STALL_START, 0); // disable stall
				}

				WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
			} else {
				WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
			}
#endif
			if ((debug_again & 0x2) &&
				dec->process_state ==
				PROC_STATE_INIT) {
				dec->process_state = PROC_STATE_DECODING;
				dec_again_process(dec);
				mutex_unlock(&dec->slice_header_lock);
				goto irq_handled_exit;
			}

			dec->process_state = PROC_STATE_DECODING;

		}
		if (start_code == I_PICTURE_START_CODE)
			dec->has_i_frame = 1;
		vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_DECODER_START, CORE_MASK_HEVC);
	}

	if ((dec_status == AVS3_HEAD_PIC_I_READY) ||
		(dec_status == AVS3_HEAD_PIC_PB_READY)) {
		decoder_trace(dec->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_END, TRACE_PERFORMANCE_DETAIL);
	}

	if (efficiency_mode && (dec->front_back_mode == 1)) {
		if (dec->pic_list_init_flag && (first_init_pic_list == 0)) {
			init_pic_list_hw_fb(dec);
		}
		if ((dec->front_back_mode == 1 || dec->front_back_mode == 3) &&
			(start_code == I_PICTURE_START_CODE ||
			start_code == PB_PICTURE_START_CODE)) {
			int32_t g_WqMDefault4x4[16] = {
				64,     64,     64,     68,
				64,     64,     68,     72,
				64,     68,     76,     80,
				72,     76,     84,     96
			};

			int32_t g_WqMDefault8x8[64] = {
				64,     64,     64,     64,     68,     68,     72,     76,
				64,     64,     64,     68,     72,     76,     84,     92,
				64,     64,     68,     72,     76,     80,     88,     100,
				64,     68,     72,     80,     84,     92,     100,    112,
				68,     72,     80,     84,     92,     104,    112,    128,
				76,     80,     84,     92,     104,    116,    132,    152,
				96,     100,    104,    116,    124,    140,    164,    188,
				104,    108,    116,    128,    152,    172,    192,    216
			};
			config_mc_buffer_fb(dec);
			config_mcrcc_axi_hw_fb(dec);
			config_dblk_hw_fb(dec);
			config_sao_hw_fb(dec);
			config_alf_hw_fb(dec);

			// 4x4
			WRITE_BACK_8(avs3_dec, HEVC_IQIT_SCALELUT_WR_ADDR, 64); // default seq_wq_matrix_4x4 begin address
			for (i = 0; i < 16; i++) WRITE_BACK_8(avs3_dec, HEVC_IQIT_SCALELUT_DATA, g_WqMDefault4x4[i]);

			// 8x8
			WRITE_BACK_8(avs3_dec, HEVC_IQIT_SCALELUT_WR_ADDR, 0); // default seq_wq_matrix_8x8 begin address
			for (i = 0; i < 64; i++) WRITE_BACK_8(avs3_dec, HEVC_IQIT_SCALELUT_DATA, g_WqMDefault8x8[i]);

			WRITE_BACK_RET(avs3_dec);
			avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
				"write system instruction, ins_offset = %d, addr = 0x%x\n",
				avs3_dec->ins_offset, avs3_dec->fr.sys_imem_ptr);

			avs3_dec->sys_imem_ptr = avs3_dec->fr.sys_imem_ptr;
			avs3_dec->sys_imem_ptr_v = avs3_dec->fr.sys_imem_ptr_v;
#ifdef LARGE_INSTRUCTION_SPACE_SUPPORT
			if (avs3_dec->ins_offset > 512) {
				avs3_print(dec, 0,
					"!!!!!Error!!!!!!!!, ins_offset %d is too big (>512)\n", avs3_dec->ins_offset);
				avs3_dec->ins_offset = 512;
			} else if (avs3_dec->ins_offset < 256) {
				avs3_dec->ins_offset = 256;
				WRITE_BACK_RET(avs3_dec);
			}
			memcpy(avs3_dec->sys_imem_ptr_v, (void*)(&avs3_dec->instruction[0]), avs3_dec->ins_offset*4);
			//copyToDDR_32bits(dec->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
			avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
				"cur_imem_ptr_v 0x%x: %02x %02x %02x %02x\n",
				avs3_dec->sys_imem_ptr_v,
				((u8 *)avs3_dec->sys_imem_ptr_v)[0], ((u8 *)avs3_dec->sys_imem_ptr_v)[1],
				((u8 *)avs3_dec->sys_imem_ptr_v)[2], ((u8 *)avs3_dec->sys_imem_ptr_v)[3]);

			avs3_dec->sys_imem_ptr += 2*FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
			avs3_dec->sys_imem_ptr_v += 2*FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#else
			if (avs3_dec->ins_offset > 256) {
				avs3_print(dec, 0,
					"!!!!!Error!!!!!!!!, ins_offset %d is too big (>256)\n", avs3_dec->ins_offset);
				avs3_dec->ins_offset = 256;
			}
			memcpy(avs3_dec->sys_imem_ptr_v, (void*)(&avs3_dec->instruction[0]), avs3_dec->ins_offset*4);
			//copyToDDR_32bits(dec->fr.sys_imem_ptr, instruction, ins_offset*4, 0);
			avs3_print(dec, AVS3_DBG_BUFMGR_DETAIL,
				"cur_imem_ptr_v 0x%x: %02x %02x %02x %02x\n",
				avs3_dec->sys_imem_ptr_v,
				((u8 *)avs3_dec->sys_imem_ptr_v)[0], ((u8 *)avs3_dec->sys_imem_ptr_v)[1],
				((u8 *)avs3_dec->sys_imem_ptr_v)[2], ((u8 *)avs3_dec->sys_imem_ptr_v)[3]);
			avs3_dec->sys_imem_ptr += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
			avs3_dec->sys_imem_ptr_v += FB_IFBUF_SYS_IMEM_BLOCK_SIZE;
#endif
			if (avs3_dec->sys_imem_ptr >= avs3_dec->fb_buf_sys_imem.buf_end) {
				avs3_print(dec, AVS3_DBG_BUFMGR,
					"sys_imem_ptr is 0x%x, wrap around\n", avs3_dec->sys_imem_ptr);
				avs3_dec->sys_imem_ptr = avs3_dec->fb_buf_sys_imem.buf_start;
				avs3_dec->sys_imem_ptr_v = avs3_dec->fb_buf_sys_imem_addr;
			}
			if (dec->front_back_mode == 1) {
				//WRITE_VREG(HEVC_ASSIST_RING_F_INDEX, 8);
				//WRITE_VREG(HEVC_ASSIST_RING_F_WPTR, sys_imem_ptr);
				//imem_count++;
				WRITE_VREG(DOS_HEVC_STALL_START, 0); // disable stall
			}
		}

		if ((start_code == I_PICTURE_START_CODE)
			|| (start_code == PB_PICTURE_START_CODE)
			|| (start_code == SEQUENCE_END_CODE)
			|| (start_code == VIDEO_EDIT_CODE)) {
			avs3_prepare_display_buf(dec, NULL);
			complete(&dec->complete);
		}
	}

	mutex_unlock(&dec->slice_header_lock);

irq_handled_exit_and_start_timer:
	if (dec->m_ins_flag)
		start_process_time(dec);

irq_handled_exit:

	dec->process_busy = 0;
	return IRQ_HANDLED;
}

static irqreturn_t vavs3_isr(int irq, void *data)
{
	//int i;
	unsigned int dec_status;
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)data;
	uint debug_tag = 0;
#if 0
	if ((debug & AVS3_DBG_BE_SIMULATE_IRQ)
		&&(READ_VREG(DEBUG_REG1_DBE) ||
			READ_VREG(HEVC_DEC_STATUS_DBE)== HEVC_BE_DECODE_DATA_DONE)) {
		pr_info("Simulate BE irq\n");
		WRITE_VREG(dec->backend_ASSIST_MBOX0_IRQ_REG, 1);
	}
#endif

	dec_status = READ_VREG(HEVC_DEC_STATUS_REG);
	if (dec_status == HEVC_DECPIC_DATA_DONE) {
		vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_DECODER_PIC_END, CORE_MASK_HEVC);
	}

	WRITE_VREG(dec->ASSIST_MBOX0_CLR_REG, 1);

	if ((dec_status == AVS3_HEAD_PIC_I_READY) ||
		(dec_status == AVS3_HEAD_PIC_PB_READY)) {
		vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_DECODER_HEADER_END, CORE_MASK_HEVC);
		decoder_trace(dec->trace.decode_time_name, DECODER_ISR_HEAD_DONE, TRACE_PERFORMANCE_DETAIL);
	} else if (dec_status == HEVC_DECPIC_DATA_DONE) {
		decoder_trace(dec->trace.decode_time_name, DECODER_ISR_PIC_DONE, TRACE_PERFORMANCE_DETAIL);
	}

	if (!dec)
		return IRQ_HANDLED;
	if (dec->init_flag == 0)
		return IRQ_HANDLED;
	if (dec->process_busy)/*on process.*/
		return IRQ_HANDLED;
	dec->dec_status = dec_status;
	dec->process_busy = 1;
	if (udebug_flag)
		debug_tag = READ_HREG(DEBUG_REG1);
	if (debug_tag != 0) {
#if 0
		handle_ucode_dbg(dec, debug_tag);
		dec->process_busy = 0;
		return IRQ_HANDLED;
#else
		decoder_trace(dec->trace.decode_time_name, DECODER_ISR_END, TRACE_BASIC);
		return IRQ_WAKE_THREAD;
#endif
	}

	if (!dec->m_ins_flag) {
		if (dec->error_flag == 1) {
			dec->error_flag = 2;
			dec->process_busy = 0;
			return IRQ_HANDLED;
		} else if (dec->error_flag == 3) {
			dec->process_busy = 0;
			return IRQ_HANDLED;
		}

		if ((dec->pic_list_init_flag) &&
			get_free_buf_count(dec) <= 0) {
			/*
			if (dec->wait_buf == 0)
				pr_info("set wait_buf to 1\n");
			*/
			dec->wait_buf = 1;
			dec->process_busy = 0;
			if (debug & AVS3_DBG_IRQ_EVENT)
				avs3_print(dec, 0, "wait_buf\n");
			return IRQ_HANDLED;
		} else if (force_disp_pic_index) {
			dec->process_busy = 0;
			return IRQ_HANDLED;
		}
	}

	if (dec->m_ins_flag)
		reset_process_time(dec);

	decoder_trace(dec->trace.decode_time_name, DECODER_ISR_END, TRACE_BASIC);
	return IRQ_WAKE_THREAD;
}

#ifdef NEW_FB_CODE
static void avs3_check_timer_back_func(struct timer_list *timer)
{
	struct AVS3Decoder_s *dec = container_of(timer,
			struct AVS3Decoder_s, timer_back);

	if (dec->init_flag == 0) {
		if (dec->stat & STAT_TIMER_BACK_ARM) {
			mod_timer(&dec->timer_back, jiffies + PUT_INTERVAL);
		}
		return;
	}

	if (fast_timer_check_count != 0) {
		WRITE_VREG(HEVC_PATH_MONITOR_CTRL,
			(READ_VREG(HEVC_PATH_MONITOR_CTRL) & 0xfffffe0f) | 0x91);

		if (dec->decode_timeout_count_back == 0) {
			dec->last_monitor_data = READ_VREG(HEVC_PATH_MONITOR_DATA);
			dec->decode_timeout_count_back++;
		} else {
			int tmp_ddr_data = READ_VREG(HEVC_PATH_MONITOR_DATA);

			if (dec->last_monitor_data == tmp_ddr_data)
				dec->decode_timeout_count_back++;
			else {
				dec->decode_timeout_count_back = 1;
				dec->last_monitor_data = tmp_ddr_data;
			}
		}
	}

	if (
		(decode_timeout_val_back > 0) &&
		(dec->start_process_time_back > 0) &&
		((1000 * (jiffies - dec->start_process_time_back) / HZ)
			> decode_timeout_val_back)
	) {
		if (dec->decode_timeout_count_back > 0)
			dec->decode_timeout_count_back--;
		if (dec->decode_timeout_count_back == 0)
			timeout_process_back(dec);
	} else if ((fast_timer_check_count != 0) &&
		(fast_timer_check_count > 0) &&
		(dec->start_process_time_back > 0) &&
		(dec->decode_timeout_count_back >= fast_timer_check_count)) {
		dec->decode_timeout_count_back = 0;
		avs3_err(dec, 0, "fast back timeout\n");
		timeout_process_back(dec);
	}

	mod_timer(timer, jiffies + 1);
}
#endif

static void vavs3_put_timer_func(struct timer_list *timer)
{
	struct AVS3Decoder_s *dec = container_of(timer, struct AVS3Decoder_s, timer);
#ifndef PXP_DEBUG
	uint8_t empty_flag;
	unsigned int buf_level;
	enum receiver_start_e state = RECEIVER_INACTIVE;
#endif
	if (dec->init_flag == 0) {
		if (dec->stat & STAT_TIMER_ARM) {
			timer->expires = jiffies + PUT_INTERVAL;
			add_timer(&dec->timer);
		}
		return;
	}
	if (dec->m_ins_flag == 0) {
#ifndef PXP_DEBUG
		if (vf_get_receiver(dec->provider_name)) {
			state =
				vf_notify_receiver(dec->provider_name,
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
			if ((debug & AVS3_DBG_DIS_LOC_ERROR_PROC) == 0) {

				buf_level = READ_VREG(HEVC_STREAM_LEVEL);
				/* receiver has no buffer to recycle */
				if ((state == RECEIVER_INACTIVE) &&
					(kfifo_is_empty(&dec->display_q) &&
					 buf_level > 0x200)
					) {
						WRITE_VREG
						(dec->ASSIST_MBOX0_IRQ_REG,
						 0x1);
				}
			}

			if ((debug & AVS3_DBG_DIS_SYS_ERROR_PROC) == 0) {
				/* receiver has no buffer to recycle */
				/*if ((state == RECEIVER_INACTIVE) &&
					(kfifo_is_empty(&dec->display_q))) {
				pr_info("avs3 something error,need reset\n");
				}*/
			}
		}
#endif
	} else {
		if ((decode_timeout_val > 0) &&
			(dec->start_process_time > 0) &&
			((1000 * (jiffies - dec->start_process_time) / HZ)
				> decode_timeout_val)) {
			int current_lcu_idx =
				READ_VREG(HEVC_PARSER_LCU_START)
				& 0xffffff;
			if (dec->last_lcu_idx == current_lcu_idx) {
				if (dec->decode_timeout_count > 0)
					dec->decode_timeout_count--;
				if (dec->decode_timeout_count == 0) {
					if (input_frame_based(hw_to_vdec(dec)) ||
						(READ_VREG(HEVC_STREAM_LEVEL) > 0x200))
						timeout_process(dec);
					else {
						avs3_print(dec, 0, "timeout & empty, again\n");
						dec_again_process(dec);
					}
				}
			} else {
				start_process_time(dec);
				dec->last_lcu_idx = current_lcu_idx;
			}
		}
	}
	if ((dec->ucode_pause_pos != 0) &&
		(dec->ucode_pause_pos != 0xffffffff) &&
		udebug_pause_pos != dec->ucode_pause_pos) {
		dec->ucode_pause_pos = 0;
		WRITE_VREG(DEBUG_REG1, 0);
	}
	if (debug & AVS3_DBG_DUMP_DATA) {
		debug &= ~AVS3_DBG_DUMP_DATA;
		avs3_print(dec, 0,
			"%s: chunk size 0x%x off 0x%x sum 0x%x\n",
			__func__,
			dec->chunk->size,
			dec->chunk->offset,
			get_data_check_sum(dec, dec->chunk->size));
		dump_data(dec, dec->chunk->size);
	}
	if (debug & AVS3_DBG_DUMP_PIC_LIST) {
		print_pic_pool(&dec->avs3_dec, "");
		debug &= ~AVS3_DBG_DUMP_PIC_LIST;
	}
	if (debug & AVS3_DBG_TRIG_SLICE_SEGMENT_PROC) {
		WRITE_VREG(dec->ASSIST_MBOX0_IRQ_REG, 0x1);
		debug &= ~AVS3_DBG_TRIG_SLICE_SEGMENT_PROC;
	}
	if (debug & AVS3_DBG_DUMP_RPM_BUF) {
		int i;

		avs3_print(dec, 0, "RPM:\n");
		for (i = 0; i < RPM_BUF_SIZE; i += 4) {
			int ii;
			if ((i & 0xf) == 0)
				avs3_print(dec, 0, "%03x: ", i);
			for (ii = 0; ii < 4; ii++) {
				avs3_print_cont(dec, 0, "%04x ",
					   dec->lmem_ptr[i + 3 - ii]);
			}
			if (((i + ii) & 0xf) == 0)
				avs3_print_cont(dec, 0, "\n");
		}
		avs3_print_cont(dec, 0, "\n");
		debug &= ~AVS3_DBG_DUMP_RPM_BUF;
	}
	if (debug & AVS3_DBG_DUMP_LMEM_BUF) {
		int i;

		avs3_print(dec, 0, "LMEM:\n");
		for (i = 0; i < LMEM_BUF_SIZE; i += 4) {
			int ii;
			if ((i & 0xf) == 0)
				avs3_print(dec, 0, "%03x: ", i);
			for (ii = 0; ii < 4; ii++) {
				avs3_print_cont(dec, 0, "%04x ",
					   dec->lmem_ptr[i + 3 - ii]);
			}
			if (((i + ii) & 0xf) == 0)
				avs3_print_cont(dec, 0, "\n");
		}
		avs3_print_cont(dec, 0, "\n");
		debug &= ~AVS3_DBG_DUMP_LMEM_BUF;
	}

	if (radr != 0) {
		if (rval != 0) {
			WRITE_VREG(radr, rval);
			avs3_print(dec, 0, "WRITE_VREG(%x,%x)\n", radr, rval);
		} else
			avs3_print(dec, 0, "READ_VREG(%x)=%x\n", radr, READ_VREG(radr));
		rval = 0;
		radr = 0;
	}
	if (pop_shorts != 0) {
		int i;
		u32 sum = 0;
		avs3_print(dec, 0, "pop stream 0x%x shorts\n", pop_shorts);
		for (i = 0; i < pop_shorts; i++) {
			u32 data = (READ_HREG(HEVC_SHIFTED_DATA) >> 16);
			WRITE_VREG(HEVC_SHIFT_COMMAND, (1<<7)|16);
			if ((i & 0xf) == 0)
				avs3_print(dec, 0, "%04x:", i);
			avs3_print_cont(dec, 0, "%04x ", data);
			if (((i + 1) & 0xf) == 0)
				avs3_print_cont(dec, 0, "\n");
			sum += data;
		}
		avs3_print_cont(dec, 0, "\n");
		avs3_print(dec, 0, "sum = %x\n", sum);
		pop_shorts = 0;
	}
	if (dbg_cmd != 0) {
		if (dbg_cmd == 1) {
			u32 disp_laddr;
			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_GXBB &&
				get_double_write_mode(dec) == 0) {
				disp_laddr = READ_VCBUS_REG(AFBC_BODY_BADDR) << 4;
			} else {
				struct canvas_s cur_canvas;
				canvas_read((READ_VCBUS_REG(VD1_IF0_CANVAS0) & 0xff), &cur_canvas);
				/*
				 * The variable cur_canvas is initialised in
				 * canvas_read.
				 */
				/* coverity[uninit_use] */
				disp_laddr = cur_canvas.addr;
			}
			avs3_print(dec, 0, "current displayed buffer address %x\n", disp_laddr);
		}
#ifdef DEBUG_CMD
		else if ((dbg_cmd & 0xf) == 2) {
			d_dump(dec, dbg_cmd & (~0xf), 128, NULL, NULL);
		}
#endif
		dbg_cmd = 0;
	}
	/*don't changed at start.*/
	if (dec->get_frame_dur && dec->show_frame_num > 60 &&
		dec->frame_dur > 0 && dec->saved_resolution !=
		frame_width * frame_height *
			(96000 / dec->frame_dur)) {
		int fps = 96000 / dec->frame_dur;
		if (hevc_source_changed(VFORMAT_AVS3,
			frame_width, frame_height, fps) > 0)
			dec->saved_resolution = frame_width *
			frame_height * fps;
	}

	if ((dec->start_process_time != 0) &&
		!(dec->error_handle_policy & 0x4) &&
		(decode_timeout_val > 0)) {
		int current_lcu_idx =
			READ_VREG(HEVC_PARSER_LCU_START) & 0xffffff;
		if (dec->last_lcu_idx == current_lcu_idx) {
			if (dec->decode_timeout_count > 0)
				dec->decode_timeout_count--;
			if (dec->decode_timeout_count == 0) {
				timeout_process(dec);
			}
		} else {
			dec->decode_timeout_count = fast_timer_check_count;
			dec->last_lcu_idx = current_lcu_idx;
		}
		mod_timer(timer, jiffies + 1);
	} else
		mod_timer(timer, jiffies + PUT_INTERVAL);
}

int vavs3_dec_status(struct vdec_s *vdec, struct vdec_info *vstatus)
{
	struct AVS3Decoder_s *dec =
		(struct AVS3Decoder_s *)vdec->private;
	struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int vf_dur = ctx->duration;

	if (!dec)
		return -1;

	vstatus->frame_width = dec->frame_width;
	vstatus->frame_height = dec->frame_height;

	vf_dur = vf_dur ? vf_dur : dec->frame_dur;
	if (vf_dur != 0)
		vstatus->frame_rate = 96000 / vf_dur;
	else
		vstatus->frame_rate = -1;
	vstatus->error_count = 0;
	vstatus->status = dec->stat | dec->fatal_error;
	vstatus->frame_dur = vf_dur;
	vstatus->bit_rate = dec->gvs->bit_rate;
	vstatus->frame_data = dec->gvs->frame_data;
	vstatus->total_data = dec->gvs->total_data;
	vstatus->frame_count = dec->gvs->frame_count;
	vstatus->error_frame_count = dec->gvs->error_frame_count;
	vstatus->drop_frame_count = dec->gvs->drop_frame_count;
	vstatus->i_decoded_frames = dec->gvs->i_decoded_frames;
	vstatus->i_lost_frames =  dec->gvs->i_lost_frames;
	vstatus->i_concealed_frames =  dec->gvs->i_concealed_frames;
	vstatus->p_decoded_frames =  dec->gvs->p_decoded_frames;
	vstatus->p_lost_frames =  dec->gvs->p_lost_frames;
	vstatus->p_concealed_frames =  dec->gvs->p_concealed_frames;
	vstatus->b_decoded_frames =  dec->gvs->b_decoded_frames;
	vstatus->b_lost_frames =  dec->gvs->b_lost_frames;
	vstatus->b_concealed_frames =  dec->gvs->b_concealed_frames;
	vstatus->total_data = dec->gvs->total_data;
	vstatus->samp_cnt = dec->gvs->samp_cnt;
	vstatus->offset = dec->gvs->offset;
	vdec->vdec_info_statistic.bit_depth = dec->avs3_dec.input.sample_bit_depth;
	vdec->vdec_info_statistic.is_interlace = false; //Only supports progressive
	snprintf(vstatus->vdec_name, sizeof(vstatus->vdec_name), "%s", DRIVER_NAME);
	return 0;
}

int vavs3_set_isreset(struct vdec_s *vdec, int isreset)
{
#ifndef PXP_DEBUG
	is_reset = isreset;
#endif
	return 0;
}

static void vavs3_prot_init(struct AVS3Decoder_s *dec)
{
	unsigned int data32;

	avs3_config_work_space_hw(dec);
	if (dec->pic_list_init_flag)
		init_pic_list_hw(dec);
#ifdef TMP_DEBUG
	avs2_init_decoder_hw(dec);
#else
	avs3_init_decoder_hw(dec);
#endif
#if 1
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"%s\n", __func__);
#if 0
	data32 = READ_VREG(HEVC_STREAM_CONTROL);
	data32 = data32 |
		(1 << 0)/*stream_fetch_enable*/
		;
	WRITE_VREG(HEVC_STREAM_CONTROL, data32);
#endif
#if 0
	data32 = READ_VREG(HEVC_SHIFT_STARTCODE);
	if (data32 != 0x00000100) {
		pr_info("avs3 prot init error %d\n", __LINE__);
		return;
	}
	data32 = READ_VREG(HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x00000300) {
		pr_info("avs3 prot init error %d\n", __LINE__);
		return;
	}
	WRITE_VREG(HEVC_SHIFT_STARTCODE, 0x12345678);
	WRITE_VREG(HEVC_SHIFT_EMULATECODE, 0x9abcdef0);
	data32 = READ_VREG(HEVC_SHIFT_STARTCODE);
	if (data32 != 0x12345678) {
		pr_info("avs3 prot init error %d\n", __LINE__);
		return;
	}
	data32 = READ_VREG(HEVC_SHIFT_EMULATECODE);
	if (data32 != 0x9abcdef0) {
		pr_info("avs3 prot init error %d\n", __LINE__);
		return;
	}
#endif
	if (!efficiency_mode) {
		WRITE_VREG(HEVC_SHIFT_STARTCODE, 0x00000100);
		WRITE_VREG(HEVC_SHIFT_EMULATECODE, 0x00000000);
		// Set MCR fetch priorities
		data32 = 0x1 | (0x1 << 2) | (0x1 <<3) | (24 << 4) | (32 << 11) | (24 << 18) | (32 << 25);
		WRITE_VREG(HEVCD_MPP_DECOMP_AXIURG_CTL, data32);
	}
#endif

	WRITE_VREG(HEVC_WAIT_FLAG, 1);

	/* WRITE_VREG(HEVC_MPSR, 1); */

	/* clear mailbox interrupt */
	WRITE_VREG(dec->ASSIST_MBOX0_CLR_REG, 1);

	/* enable mailbox interrupt */
	WRITE_VREG(dec->ASSIST_MBOX0_MASK, 1);
	/* disable PSCALE for hardware sharing */
#ifndef FOR_S5
	WRITE_VREG(HEVC_PSCALE_CTRL, 0);
#endif
	if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T6W) ||
		(get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S6))
		WRITE_VREG(HEVC_PSCALE_CTRL, 0);

	WRITE_VREG(DEBUG_REG1, 0x0);
	/*check vps/sps/pps/i-slice in ucode*/
	WRITE_VREG(NAL_SEARCH_CTL, 0x8);

	WRITE_VREG(DECODE_STOP_POS, udebug_flag);
#if (defined DEBUG_UCODE_LOG) || (defined DEBUG_CMD)
	WRITE_VREG(HEVC_DBG_LOG_ADR, dec->ucode_log_phy_addr);
#endif
	config_cuva_buf(dec);
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S5) {
		WRITE_VREG(HEVC_SAO_CRC, 0);
		if (dec->front_back_mode == 1)
			WRITE_VREG(HEVC_SAO_CRC_DBE1, 0);
	}
}

#ifdef I_ONLY_SUPPORT
static int vavs3_set_trickmode(struct vdec_s *vdec, unsigned long trickmode)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	if (i_only_flag & 0x100)
		return 0;
	if (trickmode == TRICKMODE_I || trickmode == TRICKMODE_I_HEVC)
		dec->i_only = 0x3;
	else if (trickmode == TRICKMODE_NONE)
		dec->i_only = 0x0;
	return 0;
}
#endif

static int vavs3_local_init(struct AVS3Decoder_s *dec)
{
	int i;
	int ret = 0;
	int width, height;

	dec->vavs3_ratio = dec->vavs3_amstream_dec_info.ratio;

	dec->gvs = vzalloc(sizeof(struct vdec_info));
	if (NULL == dec->gvs) {
		avs3_print(dec, 0, "the struct of vdec status malloc failed.\n");
		return -1;
	}
#ifdef DEBUG_PTS
	dec->pts_missed = 0;
	dec->pts_hit = 0;
#endif
	dec->new_frame_displayed = 0;
	dec->last_put_idx = -1;
	dec->saved_resolution = 0;
	dec->get_frame_dur = false;
	width = dec->vavs3_amstream_dec_info.width;
	height = dec->vavs3_amstream_dec_info.height;
	dec->frame_dur = dec->v4l_duration ? dec->v4l_duration : ((dec->vavs3_amstream_dec_info.rate ==
			0) ? 3600 : dec->vavs3_amstream_dec_info.rate);
	if (width && height)
		dec->frame_ar = height * 0x100 / width;
/*
TODO:FOR VERSION
*/
	avs3_print(dec, AVS3_DBG_BUFMGR,
		"avs3: ver (%d,%d) decinfo: %dx%d rate=%d\n", avs3_version,
		0, width, height, dec->frame_dur);

	if (dec->frame_dur == 0)
		dec->frame_dur = 96000 / 24;
#ifdef I_ONLY_SUPPORT
	if (i_only_flag & 0x100)
		dec->i_only = i_only_flag & 0xff;
	else if ((unsigned long) dec->vavs3_amstream_dec_info.param
		& 0x08)
		dec->i_only = 0x7;
	else
		dec->i_only = 0x0;
#endif
	INIT_KFIFO(dec->display_q);
	INIT_KFIFO(dec->newframe_q);

	for (i = 0; i < VF_POOL_SIZE; i++) {
		const struct vframe_s *vf = &dec->vfpool[i];
		dec->vfpool[i].index = -1;
		kfifo_put(&dec->newframe_q, vf);
	}

	if (!dec->resolution_change)
		ret = avs3_local_init(dec);

	return ret;
}

static s32 vavs3_init(struct vdec_s *vdec)
{
	int ret = -1, size = -1;
	int fw_size = 0x1000 * 16;
	struct firmware_s *fw = NULL;
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
#ifdef NEW_FB_CODE
	struct firmware_s *fw_back = NULL;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
#endif

	avs3_dec->start_time = div64_u64(local_clock(), 1000);
	timer_setup(&dec->timer, vavs3_put_timer_func, 0);
#ifdef NEW_FB_CODE
	timer_setup(&dec->timer_back, avs3_check_timer_back_func, 0);
	dec->stat |= STAT_TIMER_BACK_INIT;
#endif

	dec->stat |= STAT_TIMER_INIT;
	if (vavs3_local_init(dec) < 0)
		return -EBUSY;

	vdec_set_vframe_comm(vdec, DRIVER_NAME);

	fw = fw_firmware_s_creat(fw_size);
	if (!fw)
		return -ENOMEM;
#ifdef NEW_FB_CODE
	if (dec->front_back_mode == 1 || dec->front_back_mode == 3) {
		fw_back = fw_firmware_s_creat(fw_size);
		if (!fw_back) {
			vfree(fw);
			return -ENOMEM;
		}

		size = get_firmware_data(VIDEO_DEC_AVS3_FRONT, fw->data);

		fw_back->len = get_firmware_data(VIDEO_DEC_AVS3_BACK, fw_back->data);
		if (fw_back->len < 0) {
			avs3_err(dec, 0, "get back firmware fail.\n");
			vfree(fw);
			vfree(fw_back);
			return -1;
		}
	} else
#endif
	size = get_firmware_data(VIDEO_DEC_AVS3, fw->data);
	if (size < 0) {
		avs3_err(dec, 0, "get firmware fail.\n");
		vfree(fw);
#ifdef NEW_FB_CODE
		vfree(fw_back);
#endif
		return -1;
	}

	fw->len = fw_size;

	if (dec->m_ins_flag) {
		dec->timer.expires = jiffies + PUT_INTERVAL;
#ifdef NEW_FB_CODE
		if (dec->front_back_mode) {
			dec->timer_back.expires = jiffies + PUT_INTERVAL;
			dec->fw_back = fw_back;
		}
#endif
		INIT_WORK(&dec->work, avs3_work);
#ifdef NEW_FB_CODE
		if (dec->front_back_mode) {
			INIT_WORK(&dec->work_back, avs3_work_back);
			INIT_WORK(&dec->timeout_work_back, avs3_timeout_work_back);
			mutex_init(&dec->fb_mutex);
		}
#endif
		dec->fw = fw;

		return 0;
	}
	spin_lock_init(&dec->buffer_lock);
	amhevc_enable();

	ret = amhevc_loadmc_ex(vdec, NULL, fw->data);
	if (ret < 0) {
		amhevc_disable();
		vfree(fw);
#ifdef NEW_FB_CODE
		vfree(fw_back);
#endif
		avs3_err(dec, 0, "AVS3: the %s fw loading failed, err: %x\n",
			fw_tee_enabled() ? "TEE" : "local", ret);
		return -EBUSY;
	}

	vfree(fw);
#ifdef NEW_FB_CODE
	vfree(fw_back);
#endif

	dec->stat |= STAT_MC_LOAD;

	/* enable AMRISC side protocol */
	vavs3_prot_init(dec);

	if (vdec_request_threaded_irq(VDEC_IRQ_0,
		vavs3_isr,
		vavs3_isr_thread_fn,
		IRQF_ONESHOT,/*run thread on this irq disabled*/
		"vavs3-irq", (void *)dec)) {
		avs3_err(dec, 0, "vavs3 irq register error.\n");
		amhevc_disable();
		return -ENOENT;
	}
	dec->stat |= STAT_ISR_REG;
	dec->provider_name = PROVIDER_NAME;
	dec->stat |= STAT_VF_HOOK;

	dec->timer.expires = jiffies + PUT_INTERVAL;
	add_timer(&dec->timer);
	dec->stat |= STAT_TIMER_ARM;

	/* dec->stat |= STAT_KTHREAD; */
	dec->process_busy = 0;
	avs3_print(dec, AVS3_DBG_BUFMGR_MORE,
		"%d, vavs3_init, RP=0x%x\n",
		__LINE__, READ_VREG(HEVC_STREAM_RD_PTR));
	return 0;
}

static int vmavs3_stop(struct AVS3Decoder_s *dec)
{
	dec->init_flag = 0;
	dec->first_sc_checked = 0;
	if (dec->stat & STAT_TIMER_ARM) {
		del_timer_sync(&dec->timer);
		dec->stat &= ~STAT_TIMER_ARM;
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode && (dec->stat & STAT_TIMER_BACK_ARM)) {
		del_timer_sync(&dec->timer_back);
		dec->stat &= ~STAT_TIMER_BACK_ARM;
	}
#endif
	avs3_local_uninit(dec);
	reset_process_time(dec);
	cancel_work_sync(&dec->work);
#ifdef NEW_FB_CODE
	if (dec->front_back_mode) {
		cancel_work_sync(&dec->work_back);
		vfree(dec->fw_back);
		dec->fw_back = NULL;
	}
#endif
	uninit_mmu_buffers(dec);
	if (dec->fw) {
		vfree(dec->fw);
		dec->fw = NULL;
	}

	return 0;
}

static int vavs3_stop(struct AVS3Decoder_s *dec)
{

	dec->init_flag = 0;
	dec->first_sc_checked = 0;
	if (dec->stat & STAT_VDEC_RUN) {
		amhevc_stop();
		dec->stat &= ~STAT_VDEC_RUN;
	}

	if (dec->stat & STAT_ISR_REG) {
		if (!dec->m_ins_flag)
			WRITE_VREG(dec->ASSIST_MBOX0_MASK, 0);
		vdec_free_irq(VDEC_IRQ_0, (void *)dec);
		dec->stat &= ~STAT_ISR_REG;
	}

	if (dec->stat & STAT_TIMER_ARM) {
		del_timer_sync(&dec->timer);
		dec->stat &= ~STAT_TIMER_ARM;
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode && (dec->stat & STAT_TIMER_BACK_ARM)) {
		del_timer_sync(&dec->timer_back);
		dec->stat &= ~STAT_TIMER_BACK_ARM;
	}
#endif
	avs3_local_uninit(dec);

	if (dec->m_ins_flag) {
		cancel_work_sync(&dec->work);
#ifdef NEW_FB_CODE
		if (dec->front_back_mode) {
			cancel_work_sync(&dec->work_back);
			vfree(dec->fw_back);
			dec->fw_back = NULL;
		}
#endif
	} else
		amhevc_disable();
	uninit_mmu_buffers(dec);

	return 0;
}

static int amvdec_avs3_mmu_init(struct AVS3Decoder_s *dec)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int tvp_flag = vdec_secure(hw_to_vdec(dec)) ?
		CODEC_MM_FLAGS_TVP : 0;
	int buf_size = 48;

	dec->need_cache_size = buf_size * SZ_1M;
	dec->sc_start_time = get_jiffies_64();
#ifdef AVS3_10B_MMU
	dec->bmmu_box = decoder_bmmu_box_alloc_box(
		DRIVER_NAME,
		ctx->id,
		MAX_BMMU_BUFFER_NUM,
		4 + PAGE_SHIFT,
		CODEC_MM_FLAGS_CMA_CLEAR |
		CODEC_MM_FLAGS_FOR_VDECODER |
		tvp_flag,
		BMMU_ALLOC_FLAGS_WAITCLEAR);
	if (!dec->bmmu_box) {
		avs3_err(dec, 0, "avs3 alloc bmmu box failed!!\n");
		return -1;
	}
	return 0;
}

static int amvdec_avs3_probe(struct platform_device *pdev)
{
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	/*struct BUF_s BUF[MAX_BUF_NUM];*/
	struct AVS3Decoder_s *dec = &gAVS3Decoder;
	int ret;
	pr_info("%s\n", __func__);

	dec = vzalloc(sizeof(struct AVS3Decoder_s));
	if (!dec)
		return -ENOMEM;

	pdata->private = dec;
	platform_set_drvdata(pdev, pdata);

	mutex_lock(&vavs3_mutex);

	dec->init_flag = 0;
	dec->first_sc_checked = 0;
	dec->eos = 0;
	dec->start_process_time = 0;
	dec->timeout_num = 0;
	dec->fatal_error = 0;
	dec->show_frame_num = 0;
	if (pdata == NULL) {
		avs3_print(dec, 0, "\namvdec_avs3 memory resource undefined.\n");
		mutex_unlock(&vavs3_mutex);
		return -EFAULT;
	}
	dec->m_ins_flag = 0;
	dec->platform_dev = pdev;
	platform_set_drvdata(pdev, pdata);

#ifdef NEW_FB_CODE
	dec->front_back_mode = 0;
#endif
	config_hevc_irq_num(dec);

	if (amvdec_avs3_mmu_init(dec) < 0) {
		mutex_unlock(&vavs3_mutex);
		pr_err("avs3 alloc bmmu box failed!!\n");
		return -1;
	}

	ret = decoder_bmmu_box_alloc_buf_phy(dec->bmmu_box, WORK_SPACE_BUF_ID,
			work_buf_size, DRIVER_NAME, &pdata->mem_start);
	if (ret < 0) {
		uninit_mmu_buffers(dec);
		mutex_unlock(&vavs3_mutex);
		return ret;
	}
	dec->buf_size = work_buf_size;

	dec->buf_start = pdata->mem_start;

	if (debug) {
		avs3_print(dec, 0,
			"===AVS3 decoder mem resource 0x%lx size 0x%x\n",
			pdata->mem_start, dec->buf_size);
	}

	if (pdata->sys_info) {
		dec->vavs3_amstream_dec_info = *pdata->sys_info;
		dec->frame_width = dec->vavs3_amstream_dec_info.width;
		dec->frame_height = dec->vavs3_amstream_dec_info.height;
	} else {
		dec->vavs3_amstream_dec_info.width = 0;
		dec->vavs3_amstream_dec_info.height = 0;
		dec->vavs3_amstream_dec_info.rate = 30;
	}
	dec->cma_dev = pdata->cma_dev;

	dec->endian = HEVC_CONFIG_LITTLE_ENDIAN;
	if (endian)
		dec->endian = endian;

	pdata->private = dec;
	pdata->dec_status = vavs3_dec_status;
	/*pdata->set_isreset = vavs3_set_isreset;*/
	is_reset = 0;
	if (vavs3_init(pdata) < 0) {
		pr_info("\namvdec_avs3 init failed.\n");
		avs3_local_uninit(dec);
		uninit_mmu_buffers(dec);
		pdata->dec_status = NULL;
		mutex_unlock(&vavs3_mutex);
		return -ENODEV;
	}
	/*set the max clk for smooth playing...*/
	hevc_source_changed(VFORMAT_AVS3, 4096, 2048, 60);
	mutex_unlock(&vavs3_mutex);

	return 0;
}

static KV_INT_TO_VOID amvdec_avs3_remove(struct platform_device *pdev)
{
	struct AVS3Decoder_s *dec = &gAVS3Decoder;
	if (debug)
		pr_info("amvdec_avs3_remove\n");

	mutex_lock(&vavs3_mutex);

	vavs3_stop(dec);

	hevc_source_changed(VFORMAT_AVS3, 0, 0, 0);
#ifdef DEBUG_PTS
	pr_info("pts missed %ld, pts hit %ld, duration %d\n",
		dec->pts_missed, dec->pts_hit, dec->frame_dur);
#endif

	mutex_unlock(&vavs3_mutex);

	return KV_RET_x_TO_VOID(0);
}

/****************************************/

static struct platform_driver amvdec_avs3_driver = {
	.probe = amvdec_avs3_probe,
	.remove = amvdec_avs3_remove,
#ifdef CONFIG_PM
	.suspend = amhevc_suspend,
	.resume = amhevc_resume,
#endif
	.driver = {
		.name = DRIVER_NAME,
	}
};

static unsigned char get_data_check_sum
	(struct AVS3Decoder_s *dec, int size)
{
	int jj;
	int sum = 0;
	u8 *data = NULL;

	if (vdec_secure(hw_to_vdec(dec)))
		return 0;

	if (hw_to_vdec(dec)->is_scatter_input_mode) {
		return scatter_input_crc32_sum(dec->chunk->scatter_input_data_package->sgt, size);
	}

	if (!dec->chunk->block->is_mapped)
		data = codec_mm_vmap(dec->chunk->block->start +
			dec->chunk->offset, size);
	else
		data = ((u8 *)dec->chunk->block->start_virt) +
			dec->chunk->offset;

	for (jj = 0; jj < size; jj++)
		sum += data[jj];

	if (!dec->chunk->block->is_mapped)
		codec_mm_unmap_phyaddr(data);
	return sum;
}

static void dump_data(struct AVS3Decoder_s *dec, int size)
{
	int jj;
	u8 *data = NULL;
	int padding_size = dec->chunk->offset & (VDEC_FIFO_ALIGN - 1);

	if (vdec_secure(hw_to_vdec(dec)))
		return;

	if (!dec->chunk->block->is_mapped)
		data = codec_mm_vmap(dec->chunk->block->start +
			dec->chunk->offset, size);
	else
		data = ((u8 *)dec->chunk->block->start_virt) +
			dec->chunk->offset;

	avs3_print(dec, 0, "padding: ");
	for (jj = padding_size; jj > 0; jj--)
		avs3_print_cont(dec, 0, "%02x ", *(data - jj));
	avs3_print_cont(dec, 0, "data adr %p\n", data);

	for (jj = 0; jj < size; jj++) {
		if ((jj & 0xf) == 0)
			avs3_print(dec, 0, "%06x:", jj);
		avs3_print_cont(dec, 0, "%02x ", data[jj]);
		if (((jj + 1) & 0xf) == 0)
			avs3_print(dec, 0, "\n");
	}
	avs3_print(dec, 0, "\n");

	if (!dec->chunk->block->is_mapped)
		codec_mm_unmap_phyaddr(data);
}

void wait_shift_byte_search_done(struct AVS3Decoder_s *dec)
{
	u32 shift_byte = READ_VREG(HEVC_SHIFT_BYTE_COUNT);
	int count = 0;
	do {
		usleep_range(1000, 1010);
		if (shift_byte == READ_VREG(HEVC_SHIFT_BYTE_COUNT))
			break;
		if (count > 200) {
			avs3_print(dec,
			0, "%s timeout count %d vld_rp 0x%x VLD_MEM_VIFIFO_RP 0x%x\n",
				__func__, count, shift_byte, READ_VREG(HEVC_SHIFT_BYTE_COUNT));
			break;
		} else
			shift_byte = READ_VREG(HEVC_SHIFT_BYTE_COUNT);
		count++;
	} while (1);
		avs3_err(dec, 0, "count %d, shift_byte 0x%x\n", count, shift_byte);
}
void wait_hevc_search_done(struct AVS3Decoder_s *dec)
{
	int count = 0;
	WRITE_VREG(HEVC_SHIFT_STATUS, 0);
	while (READ_VREG(HEVC_STREAM_CONTROL) & 0x2) {
		usleep_range(100, 101);
		count++;
		if (count > 100) {
			avs3_print(dec, 0, "%s timeout\n", __func__);
			break;
		}
	}
}

static void avs3_work_implement(struct AVS3Decoder_s *dec)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	struct vdec_s *vdec = hw_to_vdec(dec);
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;

	if (dec->dec_result == DEC_RESULT_DONE)
		decoder_trace(dec->trace.decode_time_name, DECODER_WORKER_START, TRACE_BASIC);
	else if (dec->dec_result == DEC_RESULT_AGAIN) {
		vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_EVENT_AGAIN, CORE_MASK_HEVC);
		decoder_trace(dec->trace.decode_time_name, DECODER_WORKER_AGAIN, TRACE_BASIC);
	}
	/* finished decoding one frame or error,
	 * notify vdec core to switch context
	 */
	avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
		"%s dec_result %d %x %x %x\n",
		__func__,
		dec->dec_result,
		READ_VREG(HEVC_STREAM_LEVEL),
		READ_VREG(HEVC_STREAM_WR_PTR),
		READ_VREG(HEVC_STREAM_RD_PTR));

	if (((dec->dec_result == DEC_RESULT_GET_DATA) ||
		(dec->dec_result == DEC_RESULT_GET_DATA_RETRY))
		&& (hw_to_vdec(dec)->next_status !=
		VDEC_STATUS_DISCONNECTED)) {
		if (!vdec_has_more_input(vdec)) {
			dec->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&dec->work);
			return;
		}

		if (dec->dec_result == DEC_RESULT_GET_DATA) {
			avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
				"%s DEC_RESULT_GET_DATA %x %x %x\n",
				__func__,
				READ_VREG(HEVC_STREAM_LEVEL),
				READ_VREG(HEVC_STREAM_WR_PTR),
				READ_VREG(HEVC_STREAM_RD_PTR));
			vdec_vframe_dirty(vdec, dec->chunk);
			vdec_clean_input(vdec);
			if (ctx->es_free)
				ctx->es_free(ctx, vdec->vbuf.buf_rp);
			if (ctx->scatter_es_free)
				ctx->scatter_es_free(ctx);
		}

		if (get_free_buf_count(dec) >= dec->run_ready_min_buf_num) {
			int r;
			int decode_size;
			r = vdec_prepare_input(vdec, &dec->chunk);
			if (r < 0) {
				dec->dec_result = DEC_RESULT_GET_DATA_RETRY;

				avs3_print(dec,
					PRINT_FLAG_VDEC_DETAIL,
					"amvdec_avs3: Insufficient data\n");

				vdec_schedule_work(&dec->work);
				return;
			}
			dec->dec_result = DEC_RESULT_NONE;
			avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
				"%s: chunk size 0x%x sum 0x%x\n",
				__func__, r,
				(debug & PRINT_FLAG_VDEC_STATUS) ?
				get_data_check_sum(dec, r) : 0);
			if (debug & PRINT_FLAG_VDEC_DATA)
				dump_data(dec, dec->chunk->size);

			decode_size = dec->chunk->size + (dec->chunk->offset & (VDEC_FIFO_ALIGN - 1));

			WRITE_VREG(HEVC_DECODE_SIZE, READ_VREG(HEVC_DECODE_SIZE) + decode_size);

			vdec_enable_input(vdec);

			WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);

			start_process_time(dec);

		} else{
			dec->dec_result = DEC_RESULT_GET_DATA_RETRY;

			avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "amvdec_avs3: Insufficient data\n");

			vdec_schedule_work(&dec->work);
		}
		return;
	} else if ((dec->dec_result == DEC_RESULT_DONE)
		|| (dec->dec_result == DEC_RESULT_ERROR)){
		struct avs3_frame_s *pic = dec->avs3_dec.cur_pic;

		/* if (!dec->ctx_valid)
			dec->ctx_valid = 1; */
		dec->slice_idx++;
		dec->frame_count++;
		dec->process_state = PROC_STATE_INIT;
		decode_frame_count[dec->index] = dec->frame_count;

		if (dec->cur_idx != INVALID_IDX) {
#ifdef AVS3_10B_MMU
			if (dec->front_back_mode == 0)
				avs3_recycle_mmu_buf_tail(dec);
#endif
		}

		if (dec->timeout && vdec_frame_based(vdec)) {
			vdec_v4l_post_error_frame_event(ctx);
			dec->timeout = false;
		}

		if ((pic != NULL) && (pic->error_mark) &&
			(dec->dec_result == DEC_RESULT_DONE)) {
#ifdef NEW_FB_CODE
			mutex_lock(&dec->fb_mutex);
#endif
			dec->gvs->error_frame_count++;
			if (pic->slice_type == SLICE_I) {
				dec->gvs->i_concealed_frames++;
			} else if (pic->slice_type == SLICE_P) {
				dec->gvs->p_concealed_frames++;
			} else if (pic->slice_type == SLICE_B) {
				dec->gvs->b_concealed_frames++;
			}

			if (pic->backend_ref == 0) {
				dec->gvs->drop_frame_count++;
				if (pic->slice_type == SLICE_I) {
					dec->gvs->i_lost_frames++;
				} else if (pic->slice_type == SLICE_P) {
					dec->gvs->p_lost_frames++;
				} else if (pic->slice_type == SLICE_B) {
					dec->gvs->b_lost_frames++;
				}
			}
#ifdef NEW_FB_CODE
			mutex_unlock(&dec->fb_mutex);
#endif
		}

		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"%s (===> %d) dec_result %d %x %x %x stream crc %x shiftbytes 0x%x decbytes 0x%x\n",
			__func__,
			dec->frame_count,
			dec->dec_result,
			READ_VREG(HEVC_STREAM_LEVEL),
			READ_VREG(HEVC_STREAM_WR_PTR),
			READ_VREG(HEVC_STREAM_RD_PTR),
			READ_VREG(HEVC_STREAM_CRC),
			READ_VREG(HEVC_SHIFT_BYTE_COUNT),
			READ_VREG(HEVC_SHIFT_BYTE_COUNT) - dec->start_shift_bytes);
		vdec_vframe_dirty(hw_to_vdec(dec), dec->chunk);
		if (ctx->es_free)
			ctx->es_free(ctx, vdec->vbuf.buf_rp);
		if (ctx->scatter_es_free)
				ctx->scatter_es_free(ctx);
		if (dec->dec_status == HEVC_DECPIC_DATA_DONE)
			vdec_code_rate(vdec, READ_VREG(HEVC_SHIFT_BYTE_COUNT) - dec->start_shift_bytes);
	} else if (dec->dec_result == DEC_RESULT_AGAIN) {
		/*
			stream base: stream buf empty or timeout
			frame base: vdec_prepare_input fail
		*/
		if (!vdec_has_more_input(vdec)) {
			dec->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&dec->work);
			return;
		}
	} else if (dec->dec_result == DEC_RESULT_EOS) {
		DEC_CTX *avs3_ctx = &avs3_dec->ctx;
		avs3_print(dec, 0, "%s: end of stream\n", __func__);
		if (dec->avs3_dec.cur_pic != NULL) {
			avs3_bufmgr_post_process(&dec->avs3_dec);
		}

		//output all pic;
		avs3_ctx->info.pic_header.decode_order_index =
			avs3_ctx->info.pic_header.decode_order_index + DOI_CYCLE_LENGTH;
		avs3_prepare_display_buf(dec, NULL);
		notify_v4l_eos(hw_to_vdec(dec));
		vdec_vframe_dirty(hw_to_vdec(dec), dec->chunk);
		if (ctx->es_free)
			ctx->es_free(ctx, vdec->vbuf.buf_rp);
		if (ctx->scatter_es_free)
				ctx->scatter_es_free(ctx);
		vdec_code_rate(vdec, READ_VREG(HEVC_SHIFT_BYTE_COUNT) - dec->start_shift_bytes);
	} else if (dec->dec_result == DEC_RESULT_FORCE_EXIT) {
		avs3_print(dec, PRINT_FLAG_VDEC_STATUS, "%s: force exit\n", __func__);
		if (dec->stat & STAT_VDEC_RUN) {
			amhevc_stop();
			dec->stat &= ~STAT_VDEC_RUN;
		}

		if (dec->stat & STAT_ISR_REG) {
			if (!dec->m_ins_flag)
				WRITE_VREG(dec->ASSIST_MBOX0_MASK, 0);
			vdec_free_irq(VDEC_IRQ_0, (void *)dec);
			dec->stat &= ~STAT_ISR_REG;
		}
	}

	//wait_shift_byte_search_done(dec);

#ifdef NEW_FRONT_BACK_CODE
	if (!vdec->front_pic_done && (dec->front_back_mode == 1)) {
		fb_hw_status_clear(true);
		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"%s, clear front, status 0x%x, status_back 0x%x\n",
			__func__, dec->dec_status, dec->dec_status_back);
	}
#endif

	if (dec->front_back_mode == 1)
		amhevc_stop_f();
	else
		amhevc_stop();

	if (dec->stat & STAT_VDEC_RUN) {
		dec->stat &= ~STAT_VDEC_RUN;
	}

	if (dec->stat & STAT_TIMER_ARM) {
		del_timer_sync(&dec->timer);
		dec->stat &= ~STAT_TIMER_ARM;
	}
	if (vdec->is_scatter_input_mode) {
		scatter_input_wait_idle();
	} else {
		wait_hevc_search_done(dec);
	}
	if ((dec->front_back_mode == 0)
		&& (dec->avs3_dec.cur_pic != NULL)
		&& (!(dec->error_handle_policy & 0x4))) {

		int index = dec->cur_fb_idx_mmu;
		struct aml_buf *aml_buf = NULL;
		struct mmu_copy *mmu_copy = NULL;

		if (index != INVALID_IDX) {
			aml_buf = index_to_aml_buf(dec, index);
			mmu_copy = &dec->mmu_copy_array[aml_buf->fbc->index];

			if ((mmu_copy->mmu_copy_buf_start) &&
				(dec->avs3_dec.cur_pic->need_mmu_copy != 2) &&
				((!is_mmu_copy_enable()) || is_mmu_copy_dynamic_alloc_buffer())) {

				if (dec->bmmu_box)
					decoder_bmmu_box_free_idx(dec->bmmu_box,
						MMU_COPY_IDX(aml_buf->fbc->index));
				mmu_copy->mmu_copy_buf_start = 0;
				mmu_copy->mmu_copy_buf_size = 0;
			}
		}

		if (dec->avs3_dec.cur_pic->need_mmu_copy == 1) {
			dec->avs3_dec.cur_pic->used_4k_num = READ_VREG(HEVC_SAO_MMU_STATUS) >> 16;
			avs3_recycle_mmu_buf_tail(dec);
			error_handle_mmu_copy(dec, dec->avs3_dec.cur_pic);
			dec->cur_fb_idx_mmu = INVALID_IDX;
		}
	}

	if (dec->dec_result == DEC_RESULT_DONE)
		decoder_trace(dec->trace.decode_time_name, DECODER_WORKER_END, TRACE_PERFORMANCE_DETAIL);

	if (get_dbg_flag(dec) & AVS3_DBG_QOS_INFO) {
		avs3_print(dec, 0, "%s:frame_count %d, drop_frame_count %d, error_frame_count %d\n",
			__func__, dec->gvs->frame_count, dec->gvs->drop_frame_count, dec->gvs->error_frame_count);
		avs3_print(dec, 0, "i decoded_frames %d, lost_frames %d, concealed_frames %d\n",
			dec->gvs->i_decoded_frames, dec->gvs->i_lost_frames, dec->gvs->i_concealed_frames);
		avs3_print(dec, 0, "p decoded_frames %d, lost_frames %d, concealed_frames %d\n",
			dec->gvs->p_decoded_frames, dec->gvs->p_lost_frames, dec->gvs->p_concealed_frames);
		avs3_print(dec, 0, "b decoded_frames %d, lost_frames %d, concealed_frames %d\n",
			dec->gvs->b_decoded_frames, dec->gvs->b_lost_frames, dec->gvs->b_concealed_frames);
	}

	/* mark itself has all HW resource released and input released */
	if (vdec->parallel_dec ==1)
		vdec_core_finish_run(vdec, CORE_MASK_HEVC);
	else
		vdec_core_finish_run(vdec, CORE_MASK_VDEC_1 | CORE_MASK_HEVC);

	if (ctx->param_sets_from_ucode &&
		!dec->v4l_params_parsed)
		vdec_v4l_write_frame_sync(ctx);

	if (dec->vdec_cb)
		dec->vdec_cb(hw_to_vdec(dec), dec->vdec_cb_arg, CORE_MASK_HEVC);
}

static void avs3_work(struct work_struct *work)
{
	struct AVS3Decoder_s *dec = container_of(work,
		struct AVS3Decoder_s, work);

	avs3_work_implement(dec);
}

void get_mmu_copy_map(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic, u32 page_num)
{
	int i = 0;
	u32 *map = (u32 *)dec->frame_mmu_map_addr;
	u32 first_page = 0;
	u32 buffer_size = 0;
	int ret = 0;
	u32 start_time, end_time;
	int index = dec->cur_fb_idx_mmu;
	struct aml_buf *aml_buf = NULL;
	struct mmu_copy *mmu_copy = NULL;

	if (index != INVALID_IDX) {
		aml_buf = index_to_aml_buf(dec, index);
		mmu_copy = &dec->mmu_copy_array[aml_buf->fbc->index];
	} else {
		pic->need_mmu_copy = 0;
		avs3_print(dec, 0,
			"%s, dec->cur_fb_idx_mmu %d\n",
			__func__, dec->cur_fb_idx_mmu);
		return;
	}

	buffer_size = page_num * PAGE_SIZE;
	if (buffer_size > mmu_copy->mmu_copy_buf_size) {
		start_time = div64_u64(local_clock(), 1000);
		if (mmu_copy->mmu_copy_buf_start && dec->bmmu_box) {
			decoder_bmmu_box_free_idx(dec->bmmu_box,
				MMU_COPY_IDX(aml_buf->fbc->index));
			mmu_copy->mmu_copy_buf_size = 0;
		}

		ret = decoder_bmmu_box_alloc_buf_phy(dec->bmmu_box,
			MMU_COPY_IDX(aml_buf->fbc->index),
			buffer_size, DRIVER_NAME, &mmu_copy->mmu_copy_buf_start);
		if (ret < 0) {
			mmu_copy->mmu_copy_buf_start = 0;
			pic->need_mmu_copy = 0;
			avs3_print(dec, 0,
				"%s, size: %d, no mem fatal err\n",
				__func__, buffer_size);
			return ;
		}
		mmu_copy->mmu_copy_buf_size = buffer_size;

		end_time = div64_u64(local_clock(), 1000);
		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"%s, index %d mmu_copy_buf_start 0x%x, buffer_size: %d, cost time = %d\n",
			__func__, aml_buf->fbc->index, mmu_copy->mmu_copy_buf_start,
			buffer_size, end_time - start_time);
	}

	if (mmu_copy->mmu_copy_buf_start) {
		first_page = mmu_copy->mmu_copy_buf_start >> PAGE_SHIFT;
	} else {
		pic->need_mmu_copy = 0;
		avs3_print(dec, 0,
			"%s, pic->mmu_copy_buf_start is 0\n", __func__);
		return ;
	}

	for (i = 0; i < page_num - 1; i++) {
		map[i] = (mmu_copy->mmu_copy_buf_start + i * PAGE_SIZE) >> PAGE_SHIFT;

		if (map[i] > 0x100000) {
			if (mmu_copy->mmu_copy_buf_start && dec->bmmu_box) {
				decoder_bmmu_box_free_idx(dec->bmmu_box,
					MMU_COPY_IDX(aml_buf->fbc->index));
				mmu_copy->mmu_copy_buf_start = 0;
			}
			pic->need_mmu_copy = 0;
			avs3_print(dec, 0,
				"%s, map[%d]: %d is over 4G\n",
				__func__, i, map[i]);
			return ;
		}
	}

	for (i = page_num - 1; i < get_frame_mmu_map_size() / 4; i++) {
		map[i] = first_page;
	}
}

static void error_handle_mmu_copy(struct AVS3Decoder_s *dec, struct avs3_frame_s *pic)
{
	struct mmu_copy_params params;
	int x_location = 0;
	int y_location = 0;
	int lcu_size = dec->avs3_dec.lcu_size;
	int lcu_y = pic->decoded_lcu / dec->avs3_dec.lcu_x_num;
	u32 page_num = 0;
	u8 bit_depth = (u8)dec->avs3_dec.param.p.sqh_encoding_precision;

	bit_depth = (bit_depth == 2) ? 10 : 8;
	if (lcu_y > 1) {
		y_location = (lcu_y - 1) * lcu_size;
	}

	avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
		"decoded_lcu %d, lcu_size %d, lcu_y %d\n",
		pic->decoded_lcu, lcu_size, lcu_y);

	params.pic_w = dec->frame_width;
	params.pic_h = dec->frame_height;
	params.x_location = x_location;
	params.y_location = y_location;
	params.err_width = ALIGN((dec->frame_width - x_location), 64);
	params.err_height = ALIGN((dec->frame_height - y_location), 8);

	avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
		"Pic Size(%d, %d), Copy start pos(%d, %d), Copy Size(%d, %d)\n",
		params.pic_w, params.pic_h, params.x_location,
		params.y_location, params.err_width, params.err_height);

	page_num = avs3_mmu_page_num(dec, params.err_width,
		params.err_height, bit_depth == AVS3_BITS_10);

	get_mmu_copy_map(dec, pic, page_num);
	if (pic->need_mmu_copy == 0)
		return ;

	params.mmu_copy_map_phy_addr = dec->frame_mmu_map_phy_addr;
	params.mmu_copy_err_header_adr = pic->header_adr;
	params.mmu_copy_pre_header_adr = pic->mmu_copy_header_adr;

	mmu_copy_work(params);

	pic->need_mmu_copy = 0;
}

#ifdef NEW_FB_CODE
static void avs3_work_back_implement(struct AVS3Decoder_s *dec,
	struct vdec_s *vdec,int from)
{
	struct aml_vcodec_ctx *ctx = dec->v4l2_ctx;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	avs3_frame_t* pic = avs3_dec->next_be_decode_pic[avs3_dec->fb_rd_pos];

	avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
		"[BE] %s result %x\n", __func__, dec->dec_back_result);

	WRITE_VREG(HEVC_DEC_STATUS_DBE, AVS3_DEC_IDLE);
	if (dec->front_back_mode == 1)
		amhevc_stop_b();

	if (!vdec->back_pic_done && (dec->front_back_mode == 1)) {
		fb_hw_status_clear(false);
		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"%s, clear back, status 0x%x, status_back 0x%x\n",
			__func__, dec->dec_status, dec->dec_status_back);
	}

	if (dec->dec_back_result == DEC_BACK_RESULT_TIMEOUT) {

		mutex_lock(&dec->fb_mutex);
		if (pic->error_mark == 0) {
			dec->gvs->error_frame_count++;
			if (pic->slice_type == SLICE_I) {
				dec->gvs->i_concealed_frames++;
			} else if (pic->slice_type == SLICE_P) {
				dec->gvs->p_concealed_frames++;
			} else if (pic->slice_type == SLICE_B) {
				dec->gvs->b_concealed_frames++;
			}
		}
		mutex_unlock(&dec->fb_mutex);

		pic->error_mark = 1;
	}

	if ((pic != NULL)
		&& (!(dec->error_handle_policy & 0x4))) {
		int index = dec->cur_fb_idx_mmu;
		struct aml_buf *aml_buf = NULL;
		struct mmu_copy *mmu_copy = NULL;

		if (index != INVALID_IDX) {
			aml_buf = index_to_aml_buf(dec, index);
			mmu_copy = &dec->mmu_copy_array[aml_buf->fbc->index];

			if ((mmu_copy->mmu_copy_buf_start) &&
				(pic->need_mmu_copy != 2) &&
				((!is_mmu_copy_enable()) || is_mmu_copy_dynamic_alloc_buffer())) {

				if (dec->bmmu_box)
					decoder_bmmu_box_free_idx(dec->bmmu_box,
						MMU_COPY_IDX(aml_buf->fbc->index));
				mmu_copy->mmu_copy_buf_start = 0;
				mmu_copy->mmu_copy_buf_size = 0;
			}
		}

		if (pic->need_mmu_copy == 1) {
			pic->used_4k_num = READ_VREG(HEVC_SAO_MMU_STATUS) >> 16;
			pic->used_4k_num1 = READ_VREG(HEVC_SAO_MMU_STATUS_DBE1) >> 16;
			avs3_recycle_mmu_buf_tail(dec);

			error_handle_mmu_copy(dec, pic);
			dec->cur_fb_idx_mmu = INVALID_IDX;
		}
	}

	if (debug & AVS3_DBG_PRINT_PIC_LIST)
		print_pic_pool(avs3_dec, "before dec backend_ref");

	pic_backend_ref_operation(dec, pic, 0);

	if (debug & AVS3_DBG_PRINT_PIC_LIST)
		print_pic_pool(avs3_dec, "after dec backend_ref");

	if (without_display_mode == 0) {
		if (ctx->is_stream_off) {
			vavs3_vf_put(vavs3_vf_get(vdec), vdec);
		} else {
			v4l_submit_vframe(dec);
		}
	} else
		vavs3_vf_put(vavs3_vf_get(vdec), vdec);

	avs3_dec->backend_decoded_count++;

	mutex_lock(&dec->fb_mutex);
	avs3_dec->fb_rd_pos++;
	if (avs3_dec->fb_rd_pos >= dec->fb_ifbuf_num)
		avs3_dec->fb_rd_pos = 0;

	avs3_dec->wait_working_buf = 0;
	mutex_unlock(&dec->fb_mutex);

	avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
		"fb_wr_pos %d, set next fb_rd_pos %d, set wait_working_buf %d\n",
		avs3_dec->fb_wr_pos, avs3_dec->fb_rd_pos, avs3_dec->wait_working_buf);

	if (dec->stat & STAT_TIMER_BACK_ARM) {
		del_timer_sync(&dec->timer_back);
		dec->stat &= ~STAT_TIMER_BACK_ARM;
	}

	vdec_core_finish_run(vdec, CORE_MASK_HEVC_BACK);

	if (dec->vdec_back_cb)
		dec->vdec_back_cb(hw_to_vdec(dec), dec->vdec_back_cb_arg, CORE_MASK_HEVC_BACK);

}

static void avs3_work_back(struct work_struct *work)
{
	struct AVS3Decoder_s *dec = container_of(work, struct AVS3Decoder_s, work_back);
	struct vdec_s *vdec = hw_to_vdec(dec);

	avs3_work_back_implement(dec, vdec, 0);
}

static void avs3_timeout_work_back(struct work_struct *work)
{
	struct AVS3Decoder_s *dec = container_of(work, struct AVS3Decoder_s, timeout_work_back);
	struct vdec_s *vdec = hw_to_vdec(dec);

	if (work_pending(&dec->work_back))
		return;

	avs3_work_back_implement(dec, vdec, 1);
}
#endif

static int avs3_hw_ctx_restore(struct AVS3Decoder_s *dec)
{
	/* new to do ... */
	vavs3_prot_init(dec);
	return 0;
}

#ifdef NEW_FB_CODE
	/*run_ready_back*/
static unsigned long check_input_data(struct vdec_s *vdec, unsigned long mask)
{
	struct AVS3Decoder_s *dec =
		(struct AVS3Decoder_s *)vdec->private;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;

	if (fbdebug_flag & 0x1)
		return 0;

	if (((avs3_dec->fb_wr_pos != avs3_dec->fb_rd_pos) || avs3_dec->wait_working_buf) &&
		(dec->front_back_mode))
		return mask;
	else
		return 0;
}
#endif

static int avs3_recycle_frame_buffer(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	struct aml_buf *aml_buf;
	ulong flags;
	int i;
	int index;

	for (i = 0; i < avs3_dec->max_pb_size; ++i) {
		if ((avs3_dec->pic_pool[i].is_ref == 0) &&
			(avs3_dec->pic_pool[i].buf_cfg.bg_flag == 0) &&
#ifdef NEW_FRONT_BACK_CODE
			(avs3_dec->pic_pool[i].buf_cfg.backend_ref == 0) &&
#endif
			(avs3_dec->pic_pool[i].buf_cfg.vf_ref) &&
			(avs3_dec->pic_pool[i].buf_cfg.index != -1) &&
			(avs3_dec->pic_pool[i].buf_cfg.is_display == 1) &&
			(avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr)) {
			index = avs3_dec->pic_pool[i].buf_cfg.index;
			aml_buf = (struct aml_buf *)dec->m_BUF[index].v4l_ref_buf_addr;
			avs3_print(dec,
				PRINT_FLAG_VDEC_DETAIL, "%s idx %d index %d vf_ref %d "
				"index %d cma_alloc_addr = 0x%lx vf_put_count %d poc %d\n",
				__func__, i, index,
				avs3_dec->pic_pool[i].buf_cfg.vf_ref,
				avs3_dec->pic_pool[i].buf_cfg.index,
				avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr,
				atomic_read(&dec->vf_put_count),
				avs3_dec->pic_pool[i].buf_cfg.poc);

			aml_buf_put_ref(&ctx->bm, aml_buf);
			if (avs3_dec->pic_pool[i].buf_cfg.drop_flag)
				aml_buf_put_ref(&ctx->bm, aml_buf);

			if (ctx->no_fbc_output && avs3_dec->pic_pool[i].buf_cfg.vf_ref) {
				if (aml_buf->fbc->used[aml_buf->fbc->index] & 1) {
					decoder_mmu_box_free_idx(aml_buf->fbc->mmu,
						aml_buf->fbc->index);

					if (dec->front_back_mode)
						decoder_mmu_box_free_idx(aml_buf->fbc->mmu_1,
							aml_buf->fbc->index);

					aml_buf->fbc->used[aml_buf->fbc->index] &= ~0x1;
					avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
						"free mmu buffer frame idx %d afbc_index: %d, dma addr: 0x%lx\n",
						avs3_dec->pic_pool[i].buf_cfg.index,
						aml_buf->fbc->index,
						avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr);
				}
			}

			lock_buffer(dec, flags);

			/*
			 * There will no be multiple threads running in
			 * the same avs3_dec.
			 */
			/* coverity[thread1_overwrites_value_in_field] */
			avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr = 0;
			avs3_dec->pic_pool[i].buf_cfg.vf_ref = 0;
			avs3_dec->pic_pool[i].buf_cfg.is_display = 0;
#ifdef NEW_FRONT_BACK_CODE
			avs3_dec->pic_pool[i].buf_cfg.backend_ref = 0;
#endif
			dec->m_BUF[index].v4l_ref_buf_addr = 0;

			atomic_add(1, &dec->vf_put_count);

			unlock_buffer(dec, flags);

			break;
		}
	}

	return 0;
}

static bool is_available_buffer(struct AVS3Decoder_s *dec)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int i, free_count = 0;
	int free_slot = 0;

	/* Ignore the buffer available check until the head parse done. */
	if (!dec->v4l_params_parsed) {
		/*
		 * If a resolution change and eos are detected, decoding will
		 * wait until the first valid buffer queue in driver
		 * before scheduling continues.
		 */
		if (ctx->v4l_resolution_change) {
			if (dec->eos)
				return false;

			/* Wait for buffers ready. */
			if (!ctx->dst_queue_streaming)
				return false;
		} else {
			return true;
		}
	}

	/* Wait for the buffer number negotiation to complete. */
	if (dec->avs3_dec.max_pb_size == 0) {
		struct vdec_pic_info pic;

		vdec_v4l_get_pic_info(ctx, &pic);
		dec->avs3_dec.max_pb_size = pic.dpb_frames + pic.dpb_margin;

		if (dec->avs3_dec.max_pb_size == 0)
			return false;

		if (dec->avs3_dec.max_pb_size > MAX_BUF_NUM)
			dec->avs3_dec.max_pb_size = MAX_BUF_NUM;
		if (dec->avs3_dec.max_pb_size > FRAME_BUFFERS)
			dec->avs3_dec.max_pb_size = FRAME_BUFFERS;
	}

	avs3_recycle_frame_buffer(dec);

	free_slot = check_free_buf_count(dec);

	if (!free_slot) {
		avs3_print(dec,
			PRINT_FLAG_VDEC_DETAIL, "%s not enough free_slot %d!\n", __func__, free_slot);
		for (i = 0; i < avs3_dec->max_pb_size; ++i) {
			avs3_print(dec,
				PRINT_FLAG_VDEC_DETAIL, "%s idx %d bg_flag %d vf_ref %d "
				"used %d index %d backend_ref %d cma_alloc_addr = 0x%lx\n",
				__func__, i,
				avs3_dec->pic_pool[i].buf_cfg.bg_flag,
				avs3_dec->pic_pool[i].buf_cfg.vf_ref,
				avs3_dec->pic_pool[i].buf_cfg.used,
				avs3_dec->pic_pool[i].buf_cfg.index,
				avs3_dec->pic_pool[i].buf_cfg.backend_ref,
				avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr);
		}

		return false;
	}

	if (!dec->aml_buf && !aml_buf_empty(&ctx->bm)) {
		dec->aml_buf = aml_buf_get(&ctx->bm, BUF_USER_DEC, false);
		if (!dec->aml_buf) {
			return false;
		}

		dec->aml_buf->task->attach(dec->aml_buf->task, &task_dec_ops, hw_to_vdec(dec));
		dec->aml_buf->state = FB_ST_DECODER;
	}

	if (dec->aml_buf) {
		free_count++;
		free_count += aml_buf_ready_num(&ctx->bm);
		avs3_print(dec,
			PRINT_FLAG_VDEC_DETAIL, "%s get fb: 0x%lx fb idx: %d\n",
			__func__, dec->aml_buf, dec->aml_buf->index);
	}

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_1, free_count);

	return free_count >= dec->run_ready_min_buf_num ? true : false;
}

static unsigned long run_ready(struct vdec_s *vdec, unsigned long mask)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int tvp = vdec_secure(hw_to_vdec(dec)) ? CODEC_MM_FLAGS_TVP : 0;
	unsigned long ret = 0;
	unsigned int run_ready_case = 0;
	if ((fbdebug_flag & 0x2) &&
		dec->front_back_mode &&
		(dec->avs3_dec.cur_pic != NULL) &&
		(dec->avs3_dec.cur_pic->back_done_mark == 0) &&
		dec->next_again_flag == 0) {
		run_ready_case = 1;
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s case%d\n", __func__, run_ready_case);
		return 0;
	}

	if (debug & AVS3_DBG_PIC_LEAK_WAIT) {
		run_ready_case = 2;
		avs3_print(dec,
			PRINT_FLAG_VDEC_DETAIL, "%s case%d\n", __func__, run_ready_case);
		return ret;
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode && avs3_dec->wait_working_buf) {
		run_ready_case = 3;
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s case%d\n", __func__, run_ready_case);
		return 0xffffffff;
	}
#endif
	if (dec->eos) {
		run_ready_case = 4;
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s case%d\n", __func__, run_ready_case);
		return ret;
	}
	if (!dec->first_sc_checked) {
		int size = decoder_mmu_box_sc_check(ctx->bm.mmu, tvp);
#ifdef NEW_FB_CODE
		int size_1 = 0;
		if (dec->front_back_mode)
			size_1 = decoder_mmu_box_sc_check(ctx->bm.mmu_1, tvp);
#endif
		dec->first_sc_checked = 1;
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "vavs3 cached=%d  need_size=%d speed= %lld ms\n",
			size, (dec->need_cache_size >> PAGE_SHIFT),
			(get_jiffies_64() - dec->sc_start_time) * (1000/HZ));
	}

	if (dec->next_again_flag &&
		(!vdec_frame_based(vdec)) && !vdec->is_scatter_input_mode) {
		u32 parser_wr_ptr = STBUF_READ(&vdec->vbuf, get_wp);
		if (parser_wr_ptr >= dec->pre_parser_wr_ptr &&
			(parser_wr_ptr - dec->pre_parser_wr_ptr) < again_threshold) {
			int r = vdec_sync_input(vdec);
			run_ready_case = 5;
			avs3_print(dec,
			PRINT_FLAG_VDEC_DETAIL, "%s case%d buf lelvel:%x\n", __func__, run_ready_case, r);
			return PRE_LEVEL_NOT_ENOUGH;
		}
	}
	if ((dec->pic_list_init_flag == 0) ||
		get_free_buf_count(dec) >= dec->run_ready_min_buf_num) {
		ret = 1;
	} else {
		avs3_cleanup_useless_pic_buffer_in_pm(avs3_dec);
		if (get_free_buf_count(dec) >= dec->run_ready_min_buf_num) {
			ret = 1;
		} else {
			run_ready_case = 0;
		}
	}

#ifdef CONSTRAIN_MAX_BUF_NUM
	if (dec->pic_list_init_flag) {
		if (run_ready_max_vf_only_num > 0 &&
			get_vf_ref_only_buf_count(dec) >= run_ready_max_vf_only_num) {
			run_ready_case = 10;
			ret = 0;
		}
		if (run_ready_display_q_num > 0 &&
			kfifo_len(&dec->display_q) >= run_ready_display_q_num) {
			run_ready_case = 11;
			ret = 0;
		}

		/*if (run_ready_max_buf_num == 0xff &&
			get_used_buf_count(dec) >=
			dec->avs3_dec.ref_maxbuffer) {
			run_ready_case = 12;
			ret = 0;
		} else*/ if (run_ready_max_buf_num &&
			get_used_buf_count(dec) >=
			run_ready_max_buf_num) {
			run_ready_case = 13;
			ret = 0;
		}
	}
#endif

	ret = is_available_buffer(dec);

	if (ret)
		not_run_ready[dec->index] = 0;
	else {
		not_run_ready[dec->index]++;
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s case%d\n", __func__, run_ready_case);
	}

	if (vdec->parallel_dec == 1)
#ifdef NEW_FB_CODE
		return ret ? mask : mask & ~(CORE_MASK_HEVC);
#else
		return ret ? CORE_MASK_HEVC : 0;
#endif
	else
		return ret ? (CORE_MASK_VDEC_1 | CORE_MASK_HEVC) : 0;
}

#ifdef NEW_FB_CODE
static void run_back(struct vdec_s *vdec, void (*callback)(struct vdec_s *, void *, int), void *arg)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	int loadr = 0;
	int ret = 0;

	if (vdec->mc_back_loaded || dec->front_back_mode != 1) {
		/*firmware have load before,
			and not changes to another.
			ignore reload.
		*/
	} else {
		loadr = amhevc_vdec_loadmc_ex(VFORMAT_AVS3, vdec, "avs3_back", dec->fw_back->data);

		if (loadr < 0) {
			amhevc_disable();
			avs3_print(dec, 0, "AVS3: the %s back fw loading failed, err: %x\n",
				fw_tee_enabled() ? "TEE" : "local", loadr);
			dec->dec_back_result = DEC_BACK_RESULT_FORCE_EXIT;
			vdec_schedule_work(&dec->work_back);
			return;
		}

		//vdec->mc_back_loaded = 1;
		vdec->mc_back_type = VFORMAT_AVS3;
	}

	run_count_back[dec->index]++;
	dec->vdec_back_cb_arg = arg;
	dec->vdec_back_cb = callback;
	vdec->back_pic_done = false;
	//pr_err("run h265_HEVC_back_test\n");
	//vdec_post_task(h265_HEVC_back_test, hevc);

	ret = BackEnd_StartDecoding(dec);

	if (ret == 1) {
		dec->dec_back_result = DEC_BACK_RESULT_DONE;
		vdec_schedule_work(&dec->timeout_work_back);
	} else {
		mod_timer(&dec->timer_back, jiffies);
		vdec->hw_back_decode_start = local_clock();
		dec->stat |= STAT_TIMER_BACK_ARM;
		start_process_time_back(dec);
	}
}
#endif

static void run(struct vdec_s *vdec, unsigned long mask,
	void (*callback)(struct vdec_s *, void *, int), void *arg)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	int r;

#ifdef NEW_FB_CODE
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	/*simulation code: if (dec_status == AVS3_DEC_IDLE)*/
	avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s(mask = 0x%lx)\n", __func__, mask);
	if (dec->front_back_mode == 0 || (mask & CORE_MASK_HEVC)) {
#endif

	if (dec->v4l_params_parsed && !dec->init_set_dw_flag) {
		if (set_mmu_parm_config(dec)) {
			dec->dec_result = DEC_RESULT_AGAIN;
			vdec_schedule_work(&dec->work);
			avs3_print(dec, 0, "%s: error \n", __func__);
			return;
		}
		dec->init_set_dw_flag = 1;
	}
	if (debug & PRINT_FLAG_VDEC_STATUS)
		WRITE_VREG(HEVC_STREAM_CRC, 0);
	run_count[dec->index]++;
	dec->vdec_cb_arg = arg;
	dec->vdec_cb = callback;
	vdec->front_pic_done = false;

	decoder_trace(dec->trace.decode_time_name, DECODER_RUN_START, TRACE_PERFORMANCE_DETAIL);
	/* dec->chunk = vdec_prepare_input(vdec); */
#ifdef NEW_FRONT_BACK_CODE
	/*simulation code: if (dec_status == HEVC_DECPIC_DATA_DONE) {*/
	if (dec->front_back_mode) {
		avs3_print(dec, PRINT_FLAG_VDEC_STATUS,
			"Start FrontEnd Decoding %d\n", avs3_dec->frontend_decoded_count);
		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
			"copy loopbuf fr to next_bk[fb_wr_pos=%d]\n",avs3_dec->fb_wr_pos);
		copy_loopbufs_ptr(&avs3_dec->next_bk[avs3_dec->fb_wr_pos], &avs3_dec->fr);

		if (dec->front_back_mode == 1)
			amhevc_reset_f();
		else
			hevc_reset_core(vdec);
	} else
#endif
	{
		hevc_reset_core(vdec);
	}

	if (is_vdec_hevc_combine())
		WRITE_VREG(HEVC_CORE_ENABLE, 1);

	decoder_trace(dec->trace.decode_run_time_name, TRACE_RUN_LOADING_FW_START, TRACE_BASIC);
	if (vdec->mc_loaded) {
		/* firmware have load before,
		 * and not changes to another.
		 * ignore reload.
		 */
	} else {
#ifdef NEW_FB_CODE
		int loadr = 0;
		if (dec->front_back_mode == 1 || dec->front_back_mode == 3)
			loadr = amhevc_vdec_loadmc_ex(VFORMAT_AVS3, vdec, "avs3_front", dec->fw->data);
		else
#endif
		if (amhevc_loadmc_ex(vdec, "avs3_mmu", dec->fw->data) < 0) {
			vdec->mc_loaded = 0;
			amhevc_disable();
			avs3_print(dec, 0, "%s: Error amvdec_loadmc avs3_mmu fail \n", __func__);
			dec->dec_result = DEC_RESULT_FORCE_EXIT;
			vdec_schedule_work(&dec->work);
			return;
		}
		//vdec->mc_loaded = 1;
		vdec->mc_type = VFORMAT_AVS3;
	}
	decoder_trace(dec->trace.decode_run_time_name, TRACE_RUN_LOADING_FW_END, TRACE_BASIC);

	if (vdec_stream_based(vdec)) {
		dec->pre_parser_wr_ptr =
			STBUF_READ(&vdec->vbuf, get_wp);
		dec->next_again_flag = 0;
	}

	r = vdec_prepare_input(vdec, &dec->chunk);

	if (r < 0) {
		input_empty[dec->index]++;

		dec->dec_result = DEC_RESULT_AGAIN;

		avs3_print(dec, PRINT_FLAG_VDEC_DETAIL,
			"ammvdec_avs3: Insufficient data\n");

		vdec_schedule_work(&dec->work);
		return;
	}

	input_empty[dec->index] = 0;
	dec->dec_result = DEC_RESULT_NONE;
	if (debug)
		dec->start_shift_bytes = READ_VREG(HEVC_SHIFT_BYTE_COUNT);

	if (debug & PRINT_FLAG_VDEC_STATUS) {
		int ii;
		avs3_print(dec, 0,
			"%s (%d): size 0x%x (0x%x 0x%x) sum 0x%x (%x %x %x %x %x) bytes 0x%x",
			__func__,
			dec->frame_count, r,
			dec->chunk ? dec->chunk->size : 0,
			dec->chunk ? dec->chunk->offset : 0,
			dec->chunk ? ((vdec_frame_based(vdec) &&
			(debug & PRINT_FLAG_VDEC_STATUS)) ?
			get_data_check_sum(dec, r) : 0) : 0,
			READ_VREG(HEVC_STREAM_START_ADDR),
			READ_VREG(HEVC_STREAM_END_ADDR),
			READ_VREG(HEVC_STREAM_LEVEL),
			READ_VREG(HEVC_STREAM_WR_PTR),
			READ_VREG(HEVC_STREAM_RD_PTR),
			dec->start_shift_bytes);

		if (vdec_frame_based(vdec) && dec->chunk && !vdec_secure(vdec) && !vdec->is_scatter_input_mode) {

			u8 *data = NULL;
			if (!dec->chunk->block->is_mapped)
				data = codec_mm_vmap(dec->chunk->block->start + dec->chunk->offset, 8);
			else
				data = ((u8 *)dec->chunk->block->start_virt) + dec->chunk->offset;

			avs3_print_cont(dec, 0, "data adr %p:", data);
			for (ii = 0; ii < 8; ii++)
				avs3_print_cont(dec, 0, "%02x ", data[ii]);
			if (!dec->chunk->block->is_mapped)
				codec_mm_unmap_phyaddr(data);
		}
		avs3_print_cont(dec, 0, "\n");
	}

	decoder_trace(dec->trace.decode_run_time_name, TRACE_RUN_LOADING_RESTORE_START, TRACE_BASIC);
	/*
		HEVC_COMPATIBILITY
		bit[0/1] 1: open efficiency mode, 0: close efficiency mode
		bit[2] 1: no support rdma, 0: support rdma
	*/
	if (efficiency_mode) {
		WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) | (1<<1)));
	} else {
		WRITE_VREG(HEVC_COMPATIBILITY, (READ_VREG(HEVC_COMPATIBILITY) & (~(1<<1))));
	}
#ifdef NEW_FB_CODE
	if (dec->front_back_mode) {
		avs3_hw_init(dec, 1, 0);
		//config_decode_mode(dec);
		if (dec->front_back_mode == 1) {
			config_bufstate_front_hw(avs3_dec);
			if ((fbdebug_flag & 0x8) && (avs3_dec->frontend_decoded_count == 0))
				loop_buffer_fill_zero(dec);
		}
		WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_ACTION_DONE);
	} else
#endif
	if (avs3_hw_ctx_restore(dec) < 0) {
		vdec_schedule_work(&dec->work);
		return;
	}
	decoder_trace(dec->trace.decode_run_time_name, TRACE_RUN_LOADING_RESTORE_END, TRACE_BASIC);

	vdec_enable_input(vdec);
	//WRITE_VREG(HEVC_DEC_STATUS_REG, AVS3_SEARCH_NEW_PIC);

	if (vdec_frame_based(vdec) && dec->chunk) {
		if (debug & PRINT_FLAG_VDEC_DATA)
			dump_data(dec, dec->chunk->size);

		WRITE_VREG(HEVC_SHIFT_BYTE_COUNT, 0);
		r = dec->chunk->size + (dec->chunk->offset & (VDEC_FIFO_ALIGN - 1));
		if (vdec->mvfrm)
			vdec->mvfrm->frame_size = dec->chunk->size;
		ctx->current_timestamp = dec->chunk->timestamp;
	}

	WRITE_VREG(HEVC_DECODE_SIZE, r);
	WRITE_VREG(HEVC_DECODE_COUNT, dec->slice_idx);
	dec->init_flag = 1;
	dec->cur_idx = INVALID_IDX;

	start_process_time(dec);
	mod_timer(&dec->timer, jiffies);
	dec->stat |= STAT_TIMER_ARM;
	dec->stat |= STAT_ISR_REG;
	if (vdec->mvfrm)
		vdec->mvfrm->hw_decode_start = local_clock();
#ifdef NEW_FB_CODE
	if (dec->front_back_mode == 1) {
		vdec->hw_front_decode_start = local_clock();
		amhevc_start_f();
	} else
#endif
	amhevc_start();
	vdec_profile(hw_to_vdec(dec), VDEC_PROFILE_DECODER_START, CORE_MASK_HEVC);

	dec->stat |= STAT_VDEC_RUN;
	decoder_trace(dec->trace.decode_time_name, DECODER_RUN_END, TRACE_PERFORMANCE_DETAIL);
#ifdef NEW_FB_CODE
	}
	if (dec->front_back_mode &&
		(mask & CORE_MASK_HEVC_BACK)) {
		run_back(vdec, callback, arg);
	}
#endif
}

static void  avs3_decode_ctx_reset(struct AVS3Decoder_s *dec)
{
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	int i;

	for (i = 0; i < MAX_PB_SIZE; ++i) {
		avs3_dec->pic_pool[i].buf_cfg.vf_ref = 0;
		avs3_dec->pic_pool[i].buf_cfg.cma_alloc_addr = 0;
		avs3_dec->pic_pool[i].buf_cfg.index = i;
		avs3_dec->pic_pool[i].buf_cfg.BUF_index = i;
		avs3_dec->pic_pool[i].buf_cfg.backend_ref = 0;
		avs3_dec->pic_pool[i].buf_cfg.back_done_mark = 0;
		avs3_dec->pic_pool[i].buf_cfg.is_display = 0;
	}

	for (i = 0; i < BUF_FBC_NUM_MAX; i++) {
		if (dec->afbc_buf_table[i].used) {
			dec->afbc_buf_table[i].used = 0;
			dec->afbc_buf_table[i].POC = -257;
		}
	}

	for (i = 0; i < FRAME_BUFFERS; ++i) {
		dec->m_mv_BUF[i].used_flag = 0;
		dec->m_mv_BUF[i].used_pic_index = -1;
	}

	dec->init_flag		= 0;
	dec->first_sc_checked	= 0;
	dec->fatal_error		= 0;
	dec->show_frame_num	= 0;
	dec->process_busy	= 0;
	dec->process_state	= 0;
	dec->eos			= 0;
	dec->resolution_change = false;
	dec->aml_buf		= NULL;

	atomic_set(&dec->vf_pre_count, 0);
	atomic_set(&dec->vf_get_count, 0);
	atomic_set(&dec->vf_put_count, 0);
}

static void reset(struct vdec_s *vdec)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	int i;
	dec->reset_flag = true;
	cancel_work_sync(&dec->work);

	if (dec->stat & STAT_TIMER_ARM) {
		del_timer_sync(&dec->timer);
		dec->stat &= ~STAT_TIMER_ARM;
	}

	reset_process_time(dec);

	if (vdec->parallel_dec == 1) {
		for (i = 0; i < MAX_PB_SIZE; i++) {
			vdec->free_canvas_ex(dec->avs3_dec.pic_pool[i].buf_cfg.y_canvas_index, vdec->id);
			vdec->free_canvas_ex(dec->avs3_dec.pic_pool[i].buf_cfg.uv_canvas_index, vdec->id);
		}
	}

	if (!dec->resolution_change) {
		avs3_local_uninit(dec);
		set_mmu_parm_config(dec);
	}
	if (vavs3_local_init(dec) < 0) {
		avs3_print(dec, 0, "%s local_init failed \n", __func__);
	}

	avs3_decode_ctx_reset(dec);
	dec->reset_flag = false;
	avs3_print(dec, PRINT_FLAG_VDEC_DETAIL, "%s\n", __func__);
}

static irqreturn_t avs3_irq_cb(struct vdec_s *vdec, int irq)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	return vavs3_isr(0, dec);
}

static irqreturn_t avs3_threaded_irq_cb(struct vdec_s *vdec, int irq)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	irqreturn_t ret;
	//unsigned long flags;
	//lock_front_back(dec, flags);
	ret = vavs3_isr_thread_fn(0, dec);
	//unlock_front_back(dec, flags);
#ifdef USE_FRONT_ISR_HANDLE_FOR_BACK
	if ((dec->dec_status_back != AVS3_DEC_IDLE) ||
		READ_VREG(DEBUG_REG1_DBE)) {
		ret = vavs3_back_isr_thread_fn(dec);
	}
#endif
	return ret;
}

static void avs3_dump_state(struct vdec_s *vdec)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)vdec->private;
	int i;

	if (radr != 0) {
		if (rval != 0) {
			WRITE_VREG(radr, rval);
			avs3_print(dec, 0, "WRITE_VREG(%x,%x)\n", radr, rval);
		} else
			avs3_print(dec, 0, "READ_VREG(%x)=%x\n", radr, READ_VREG(radr));
		rval = 0;
		radr = 0;
		return;
	}

	avs3_print(dec, 0, "====== %s\n", __func__);
	avs3_print(dec, 0, "width/height (%d/%d), max_pb_size %d\n",
		dec->avs3_dec.img.width,
		dec->avs3_dec.img.height,
		dec->avs3_dec.max_pb_size);

	avs3_print(dec, 0,
		"front_back_mode (%d), is_framebase(%d), eos %d, dec_result 0x%x dec_frm %d disp_frm %d run %d not_run_ready %d input_empty %d\n",
		dec->front_back_mode,
		input_frame_based(vdec),
		dec->eos,
		dec->dec_result,
		decode_frame_count[dec->index],
		display_frame_count[dec->index],
		run_count[dec->index],
		not_run_ready[dec->index],
		input_empty[dec->index]);

	avs3_print(dec, 0,
		"%s, newq(%d/%d), dispq(%d/%d), vf prepare/get/put (%d/%d/%d), free_buf_count %d get_free_buf_count %d (min %d for run_ready)\n",
		__func__,
		kfifo_len(&dec->newframe_q),
		VF_POOL_SIZE,
		kfifo_len(&dec->display_q),
		VF_POOL_SIZE,
		dec->vf_pre_count,
		dec->vf_get_count,
		dec->vf_put_count,
		check_free_buf_count(dec),
		get_free_buf_count(dec),
		dec->run_ready_min_buf_num);

	print_pic_pool(&dec->avs3_dec, "");

	for (i = 0; i < FRAME_BUFFERS; i++) {
		avs3_print(dec, 0,
			"mv_Buf(%d) start_adr 0x%x size 0x%x used %d used_pic_index %d\n",
			i,
			dec->m_mv_BUF[i].start_adr,
			dec->m_mv_BUF[i].size,
			dec->m_mv_BUF[i].used_flag,
			dec->m_mv_BUF[i].used_pic_index);
	}

	avs3_print(dec, 0,
		"HEVC_DEC_STATUS_REG=0x%x\n",
		READ_VREG(HEVC_DEC_STATUS_REG));
	avs3_print(dec, 0,
		"HEVC_MPC_E=0x%x\n",
		READ_VREG(HEVC_MPC_E));
	avs3_print(dec, 0,
		"DECODE_MODE=0x%x\n",
		READ_VREG(DECODE_MODE));
	avs3_print(dec, 0,
		"NAL_SEARCH_CTL=0x%x\n",
		READ_VREG(NAL_SEARCH_CTL));
	avs3_print(dec, 0,
		"HEVC_PARSER_LCU_START=0x%x\n",
		READ_VREG(HEVC_PARSER_LCU_START));
	avs3_print(dec, 0,
		"HEVC_DECODE_SIZE=0x%x\n",
		READ_VREG(HEVC_DECODE_SIZE));
	avs3_print(dec, 0,
		"HEVC_SHIFT_BYTE_COUNT=0x%x\n",
		READ_VREG(HEVC_SHIFT_BYTE_COUNT));
	avs3_print(dec, 0,
		"HEVC_STREAM_START_ADDR=0x%x\n",
		READ_VREG(HEVC_STREAM_START_ADDR));
	avs3_print(dec, 0,
		"HEVC_STREAM_END_ADDR=0x%x\n",
		READ_VREG(HEVC_STREAM_END_ADDR));
	avs3_print(dec, 0,
		"HEVC_STREAM_LEVEL=0x%x\n",
		READ_VREG(HEVC_STREAM_LEVEL));
	avs3_print(dec, 0,
		"HEVC_STREAM_WR_PTR=0x%x\n",
		READ_VREG(HEVC_STREAM_WR_PTR));
	avs3_print(dec, 0,
		"HEVC_STREAM_RD_PTR=0x%x\n",
		READ_VREG(HEVC_STREAM_RD_PTR));
	avs3_print(dec, 0,
		"PARSER_VIDEO_RP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_rp));
	avs3_print(dec, 0,
		"PARSER_VIDEO_WP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_wp));

	if (input_frame_based(vdec) &&
		(debug & PRINT_FLAG_VDEC_DATA)) {
		int jj;
		if (dec->chunk && dec->chunk->block &&
			dec->chunk->size > 0) {
			u8 *data = NULL;
			if (!dec->chunk->block->is_mapped)
				data = codec_mm_vmap(dec->chunk->block->start + dec->chunk->offset, dec->chunk->size);
			else
				data = ((u8 *)dec->chunk->block->start_virt) + dec->chunk->offset;
			avs3_print(dec, 0, "frame data size 0x%x\n", dec->chunk->size);
			for (jj = 0; jj < dec->chunk->size; jj++) {
				if ((jj & 0xf) == 0)
					avs3_print(dec, 0, "%06x:", jj);
				avs3_print_cont(dec, 0, "%02x ", data[jj]);
				if (((jj + 1) & 0xf) == 0)
					avs3_print_cont(dec, 0, "\n");
			}
			avs3_print_cont(dec, 0, "\n");
			if (!dec->chunk->block->is_mapped)
				codec_mm_unmap_phyaddr(data);
		}
	}

	if (dec->front_back_mode == 1) {
		struct avs3_decoder *avs3_dec = &dec->avs3_dec;
		avs3_print(dec, 0,
			"[BE] dec_back_result 0x%x, frontend_decoded_count %d, backend_decoded_count %d, fb_wr_pos %d, fb_rd_pos %d, wait_working_buf %d\n",
			dec->dec_back_result,
			avs3_dec->frontend_decoded_count,
			avs3_dec->backend_decoded_count,
			avs3_dec->fb_wr_pos,
			avs3_dec->fb_rd_pos,
			avs3_dec->wait_working_buf);

		avs3_print(dec, 0,
			"[BE] HEVC_DEC_STATUS_DBE=0x%x\n",
			READ_VREG(HEVC_DEC_STATUS_DBE));
		avs3_print(dec, 0,
			"[BE] HEVC_MPC_E_DBE=0x%x\n",
			READ_VREG(HEVC_MPC_E_DBE));
		avs3_print(dec, 0,
			"[BE] HEVC_MPSR_DBE=0x%x\n",
			READ_VREG(HEVC_MPSR_DBE));
		avs3_print(dec, 0,
			"[BE] DEBUG_REG1_DBE=0x%x\n",
			READ_VREG(DEBUG_REG1_DBE));
		avs3_print(dec, 0,
			"[BE] DEBUG_REG2_DBE=0x%x\n",
			READ_VREG(DEBUG_REG2_DBE));
		print_loopbufs_adr_size(dec);
		print_loopbufs_ptr(dec, "fr", &avs3_dec->fr);
		print_loopbufs_ptr(dec, "bk", &avs3_dec->bk);
	}

	if (dump_phy_adr != 0 && dump_phy_size != 0) {
		dump_or_fill_phy_buffer(dec, dump_phy_adr, dump_phy_size, NULL, 2, NULL);
	}
	if (fbdebug_flag & 0x80000000) {
		dump_loop_buffer(dec, -1, 1);
		fbdebug_flag &= ~0x80000000;
	}
}

static void d_dump(struct AVS3Decoder_s *dec, dos_addr_t phy_adr, int size,
	struct file *fp, loff_t *wr_off, u32 * total_check_sum, u8 print_flag)
{
	u8 *vaddr;
	u32 check_sum = 0;
	vaddr = codec_mm_vmap(phy_adr, size);
	if (vaddr) {
		int i;
		if (total_check_sum == NULL) {
			for (i = 0; i < size; i++)
				vaddr[i] = 0;
			codec_mm_dma_flush(vaddr, size, DMA_TO_DEVICE);
		} else {
			codec_mm_dma_flush(vaddr, size, DMA_FROM_DEVICE);
			if (fp) {
				media_write(fp, vaddr, size, wr_off);
				for (i = 0; i < size; i++)
					check_sum += vaddr[i];
				*total_check_sum += check_sum;
			} else {
				for (i = 0; i < size; i++) {
					if (print_flag) {
						if ((i & 0xf) == 0)
							avs3_print(dec, 0, "%08x: ", phy_adr+i);
						avs3_print_cont(dec, 0, "%02x ", vaddr[i]);
					}
					check_sum += vaddr[i];
					if (print_flag) {
						if (((i + 1) & 0xf) == 0) {
							avs3_print_cont(dec, 0, "\n");
							avs3_print_flush(dec); //avs3_print(dec, 0, "\n");
						}
					}
				}
				*total_check_sum += check_sum;
				if (print_flag) {
					avs3_print_cont(dec, 0, "\n");
					avs3_print(dec, 0, "check_sum %08x, %08x\n", *total_check_sum, check_sum);
				}
			}
		}
		codec_mm_unmap_phyaddr(vaddr);
	} else {
		avs3_err(dec, 0, "%s codec_mm_vmap fail\n", __func__);
	}
}

static void dump_or_fill_phy_buffer(struct AVS3Decoder_s *dec, dos_addr_t dump_phy_adr, u32 dump_phy_size, char *file, u8 flag, char *mark)
{
	/*
		flag: 1, fill zero
		flag: 2, print data
	*/

	loff_t off = 0;
	int mode = O_CREAT | O_WRONLY | O_TRUNC;
	//char file[64];
	struct file *fp = NULL;

	int dump_size = 1024;
	int remain_size = dump_phy_size;
	dos_addr_t phy_adr = dump_phy_adr;
	u32 total_check_sum = 0;

	if (file) {
		fp = media_open(file, mode, 0666);
	}
	while (remain_size > 0) {
		if (flag == 1)
			d_dump(dec, phy_adr, dump_size, NULL, NULL, NULL, 0);
		else
			d_dump(dec, phy_adr, dump_size, fp, &off, &total_check_sum, flag == 2);

		remain_size -= dump_size;
		phy_adr += dump_size;
		if (remain_size < dump_size)
			dump_size = remain_size;
		//msleep(20);
	}
	if (fp) {
		media_close(fp, current->files);
	}
	if (flag == 1)
		avs3_print(dec, 0, "fill phy mem %s %x (size %x):\n", mark?mark:"", dump_phy_adr, dump_phy_size);
	else
		avs3_print(dec, 0, "dump phy mem %s %x (size %x) check_sum %x %s\n", mark?mark:"", dump_phy_adr, dump_phy_size, total_check_sum, file? file:"");
}

static int ammvdec_avs3_probe(struct platform_device *pdev)
{
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	int ret;
	int config_val;
	int i;
	struct vframe_content_light_level_s content_light_level;
	struct vframe_master_display_colour_s vf_dp;
	/*struct BUF_s BUF[MAX_BUF_NUM];*/
	struct AVS3Decoder_s *dec = NULL;
	static struct vframe_operations_s vf_tmp_ops;
	struct aml_vcodec_ctx *ctx = NULL;

	if (pdata == NULL) {
		pr_info("\nammvdec_avs3 memory resource undefined.\n");
		return -EFAULT;
	}

	pr_debug("%d: %s\n", pdata->id, __func__);

	if (!is_support_format(VFORMAT_AVS3)) {
		pr_info("%d: [ERR]: %s, chip id %d is not support avs3\n", pdata->id,
			__func__, get_cpu_major_id());
		return -1;
	}
	/*dec = (struct AVS3Decoder_s *)devm_kzalloc(&pdev->dev,
		sizeof(struct AVS3Decoder_s), GFP_KERNEL);*/
	memset(&vf_dp, 0, sizeof(struct vframe_master_display_colour_s));
	dec = vzalloc(sizeof(struct AVS3Decoder_s));
	if (dec == NULL) {
		pr_info("%d: [ERR]: ammvdec_avs3 device data allocation failed\n", pdata->id);
		return -ENOMEM;
	}

	dec->v4l2_ctx = pdata->private;
	pdata->private = dec;
	ctx = (struct aml_vcodec_ctx *)(dec->v4l2_ctx);
	ctx->vdec_recycle_dec_resource = avs3_recycle_dec_resource;
	pdata->dec_status = vavs3_dec_status;
#ifdef I_ONLY_SUPPORT
	pdata->set_trickmode = vavs3_set_trickmode;
#endif
	pdata->run_ready = run_ready;
	pdata->run = run;
	dec->avs3_dec.max_pb_size = MAX_PB_SIZE; //will reconfig later
#ifdef NEW_FB_CODE
	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) {
		dec->front_back_mode = front_back_mode;
		ctx->front_back_mode = front_back_mode;
	} else {
		dec->front_back_mode = 0;
		ctx->front_back_mode = 0;
	}
	dec->fb_ifbuf_num = fb_ifbuf_num;
	if (dec->fb_ifbuf_num > MAX_FB_IFBUF_NUM)
		dec->fb_ifbuf_num = MAX_FB_IFBUF_NUM;
	pdata->check_input_data = NULL;
	if (dec->front_back_mode) {
		pdata->check_input_data = check_input_data;
		pdata->back_irq_handler = avs3_back_irq_cb;
		pdata->back_threaded_irq_handler = avs3_back_threaded_irq_cb;
	}
#endif
	pdata->reset = reset;
	pdata->irq_handler = avs3_irq_cb;
	pdata->threaded_irq_handler = avs3_threaded_irq_cb;
	pdata->dump_state = avs3_dump_state;
	ctx->update_comp_info = update_comp_info;

	/*
	 * memcpy(&BUF[0], &dec->m_BUF[0], sizeof(struct BUF_s) * MAX_BUF_NUM);
	 * memset(dec, 0, sizeof(struct AVS3Decoder_s));
	 * memcpy(&dec->m_BUF[0], &BUF[0], sizeof(struct BUF_s) * MAX_BUF_NUM);
	 */

	dec->index = pdev->id;
	dec->m_ins_flag = 1;

	config_hevc_irq_num(dec);

	if (is_rdma_enable()) {
		dec->rdma_adr = decoder_dma_alloc_coherent(&dec->rdma_mem_handle, RDMA_SIZE, &dec->rdma_phy_adr, "AVS3_RDMA_BUF");
		for (i = 0; i < SCALELUT_DATA_WRITE_NUM; i++) {
			dec->rdma_adr[i * 4] = HEVC_IQIT_SCALELUT_WR_ADDR & 0xfff;
			dec->rdma_adr[i * 4 + 1] = i;
			dec->rdma_adr[i * 4 + 2] = HEVC_IQIT_SCALELUT_DATA & 0xfff;
			dec->rdma_adr[i * 4 + 3] = 0;
			if (i == SCALELUT_DATA_WRITE_NUM - 1) {
				dec->rdma_adr[i * 4 + 2] = (HEVC_IQIT_SCALELUT_DATA & 0xfff) | 0x20000;
			}
		}
	}

	snprintf(dec->trace.vdec_name, sizeof(dec->trace.vdec_name),
		"avs3-%d", dec->index);
	snprintf(dec->trace.pts_name, sizeof(dec->trace.pts_name),
		"%s-pts", dec->trace.vdec_name);
	snprintf(dec->trace.vf_get_name, sizeof(dec->trace.vf_get_name),
		"%s-vf_get", dec->trace.vdec_name);
	snprintf(dec->trace.vf_put_name, sizeof(dec->trace.vf_put_name),
		"%s-vf_put", dec->trace.vdec_name);
	snprintf(dec->trace.set_canvas0_addr, sizeof(dec->trace.set_canvas0_addr),
		"%s-set_canvas0_addr", dec->trace.vdec_name);
	snprintf(dec->trace.get_canvas0_addr, sizeof(dec->trace.get_canvas0_addr),
		"%s-get_canvas0_addr", dec->trace.vdec_name);
	snprintf(dec->trace.put_canvas0_addr, sizeof(dec->trace.put_canvas0_addr),
		"%s-put_canvas0_addr", dec->trace.vdec_name);
	snprintf(dec->trace.new_q_name, sizeof(dec->trace.new_q_name),
		"%s-newframe_q", dec->trace.vdec_name);
	snprintf(dec->trace.disp_q_name, sizeof(dec->trace.disp_q_name),
		"%s-dispframe_q", dec->trace.vdec_name);
	snprintf(dec->trace.decode_time_name, sizeof(dec->trace.decode_time_name),
		"decoder_time%d", pdev->id);
	snprintf(dec->trace.decode_run_time_name, sizeof(dec->trace.decode_run_time_name),
		"decoder_run_time%d", pdev->id);
	snprintf(dec->trace.decode_header_memory_time_name, sizeof(dec->trace.decode_header_memory_time_name),
		"decoder_header_time%d", pdev->id);
	snprintf(dec->trace.decode_work_time_name, sizeof(dec->trace.decode_work_time_name),
		"decoder_work_time%d", pdev->id);

	if (pdata->use_vfm_path) {
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			VFM_DEC_PROVIDER_NAME);
		dec->frameinfo_enable = 1;
	} else
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			MULTI_INSTANCE_PROVIDER_NAME ".%02x", pdev->id & 0xff);

	memcpy(&vf_tmp_ops, &vavs3_vf_provider, sizeof(struct vframe_operations_s));
	if (without_display_mode == 1) {
		vf_tmp_ops.get = NULL;
	}
	vf_provider_init(&pdata->vframe_provider, pdata->vf_provider_name,
		&vf_tmp_ops, dec);

	dec->provider_name = pdata->vf_provider_name;
	platform_set_drvdata(pdev, pdata);

	dec->platform_dev = pdev;
	dec->video_signal_type = 0;
	dec->video_ori_signal_type = 0;
	dec->error_handle_policy = error_handle_policy;
	dec->error_handle_mode = error_handle_mode;
	dec->lcu_percentage_threshold = lcu_percentage_threshold;
	init_completion(&dec->complete);

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_TXLX)
		dec->stat |= VP9_TRIGGER_FRAME_ENABLE;

	if ((debug & IGNORE_PARAM_FROM_CONFIG) == 0 && pdata->config_len) {
		/*use ptr config for double_write_mode, etc*/
		avs3_print(dec, 0, "pdata->config=%s\n", pdata->config);
		if (get_config_int(pdata->config, "avs3_double_write_mode",
				&config_val) == 0)
			dec->double_write_mode = config_val;
		else
			dec->double_write_mode = double_write_mode;

		if (get_config_int(pdata->config, "avs3_triple_write_mode",
			&config_val) == 0)
			dec->triple_write_mode = config_val;
		else
			dec->triple_write_mode = triple_write_mode;

		if (get_config_int(pdata->config, "parm_v4l_buffer_margin",
			&config_val) == 0)
			dec->dynamic_buf_margin = config_val;
		else
			dec->dynamic_buf_margin = 0;

		if (get_config_int(pdata->config, "sidebind_type",
				&config_val) == 0)
			dec->sidebind_type = config_val;

		if (get_config_int(pdata->config, "sidebind_channel_id",
				&config_val) == 0)
			dec->sidebind_channel_id = config_val;

		if (get_config_int(pdata->config, "parm_v4l_duration",
			&config_val) == 0)
			dec->v4l_duration = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_metadata_config_flag",
			&config_val) == 0) {
			dec->metadata_config_flag = config_val;
			if (config_val & VDEC_CFG_FLAG_DIS_ERR_POLICY) {
				dec->error_handle_policy = error_handle_policy & (~(1 << 2));
				avs3_print(dec, 0, "Error Frame Display\n");
			} else {
				dec->error_handle_policy = error_handle_policy | (1 << 2);
			}

			if (config_val & VDEC_CFG_FLAG_MMU_COPY_DISABLE) {
				dec->mmu_copy_disable = 1;
				avs3_print(dec, 0, "mmu_copy disable\n");
			}
		}

		if (get_config_int(pdata->config,
			"parm_v4l_error_handle_info", &config_val) == 0) {
			dec->lcu_percentage_threshold = config_val & 0xff;
		}

		if (get_config_int(pdata->config, "HDRStaticInfo",
				&vf_dp.present_flag) == 0
				&& vf_dp.present_flag == 1) {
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
			vf_dp.content_light_level = content_light_level;
			dec->video_signal_type = (1 << 29)
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/* color available */
					| (9 << 16)	/* 2020 */
					| (16 << 8)	/* 2084 */
					| (9 << 0);	/* 2020 */
		}
		dec->vf_dp = vf_dp;
	} else {
		/*dec->vavs3_amstream_dec_info.width = 0;
		dec->vavs3_amstream_dec_info.height = 0;
		dec->vavs3_amstream_dec_info.rate = 30;*/
		dec->double_write_mode = double_write_mode;
		dec->dynamic_buf_margin = dynamic_buf_num_margin;
	}
	video_signal_type = dec->video_signal_type;

	if (double_write_mode) {
		dec->double_write_mode = get_double_write_mode(dec);
	}

	if (!is_support_triple_write()) {
		if ((dec->triple_write_mode) || (triple_write_mode)) {
			triple_write_mode = 0;
			dec->triple_write_mode = 0;
			avs3_err(dec, 0, "%s warn: unsupport triple write mode, force disable\n", __func__);
		}
	}

	if (!is_support_p010_mode()) {
		if (is_dw_p010(dec)) {
			double_write_mode &= ~(1 <<16);
			dec->double_write_mode &= ~(1 <<16);
			avs3_err(dec, 0, "%s warn: unsupport dw p010 mode, force disable\n", __func__);
		}
		if (is_tw_p010(dec)) {
			triple_write_mode &= ~(1 <<16);
			dec->triple_write_mode &= ~(1 <<16);
			avs3_err(dec, 0, "%s warn: unsupport tw p010 mode, force disable\n", __func__);
		}
	}

	if (amvdec_avs3_mmu_init(dec) < 0) {
		avs3_err(dec, 0, "avs3 alloc bmmu box failed!!\n");
		/* devm_kfree(&pdev->dev, (void *)dec); */
		vfree((void *)dec);
		return -1;
	}
	dec->cma_alloc_count = PAGE_ALIGN(work_buf_size) / PAGE_SIZE;
	ret = decoder_bmmu_box_alloc_buf_phy(dec->bmmu_box, WORK_SPACE_BUF_ID,
			dec->cma_alloc_count * PAGE_SIZE, DRIVER_NAME,
			&dec->cma_alloc_addr);
	if (ret < 0) {
		uninit_mmu_buffers(dec);
		/* devm_kfree(&pdev->dev, (void *)dec); */
		vfree((void *)dec);
		return ret;
	}
	if (!vdec_secure(pdata))
		codec_mm_memset(dec->cma_alloc_addr, 0, dec->cma_alloc_count * PAGE_SIZE);

	dec->buf_start = dec->cma_alloc_addr;
	dec->buf_size = work_buf_size;

	dec->init_flag = 0;
	dec->first_sc_checked = 0;
	dec->fatal_error = 0;
	dec->show_frame_num = 0;
	dec->run_ready_min_buf_num = run_ready_min_buf_num;
	dec->init_set_dw_flag = 0;
	dec->mmu_enable = 0;
	dec->dw_mmu_enable = 0;
	if (debug) {
		avs3_print(dec, 0, "===AVS3 decoder mem resource 0x%lx size 0x%x\n",
				dec->buf_start,
				dec->buf_size);
	}

	if (error_handle_policy & 0x80000000)
		dec->error_handle_policy = error_handle_policy & 0x7fffffff;

	if (lcu_percentage_threshold)
		dec->lcu_percentage_threshold = lcu_percentage_threshold;

	dec->lcu_percentage_threshold = dec->lcu_percentage_threshold % 101;
	if (dec->lcu_percentage_threshold > 20) {
		dec->error_handle_policy &= ~(1 << 2);
	}

	avs3_print(dec, 0, "double_write_mode 0x%x, Correction: policy 0x%x mode %d lcu_percentage_threshold %d\n",
		dec->double_write_mode, dec->error_handle_policy,
		dec->error_handle_mode, dec->lcu_percentage_threshold);

	if (pdata->sys_info) {
		dec->vavs3_amstream_dec_info = *pdata->sys_info;
		dec->frame_width = dec->vavs3_amstream_dec_info.width;
		dec->frame_height = dec->vavs3_amstream_dec_info.height;
	} else {
		dec->vavs3_amstream_dec_info.width = 0;
		dec->vavs3_amstream_dec_info.height = 0;
		dec->vavs3_amstream_dec_info.rate = 30;
	}

	dec->endian = HEVC_CONFIG_LITTLE_ENDIAN;
	if (is_dw_p010(dec) || is_tw_p010(dec))
		dec->endian = HEVC_CONFIG_P010_LE;
	if (endian)
		dec->endian = endian;

	dec->cma_dev = pdata->cma_dev;
	if (vavs3_init(pdata) < 0) {
		avs3_err(dec, 0, "\namvdec_avs3 init failed.\n");
		avs3_local_uninit(dec);
		uninit_mmu_buffers(dec);
		/* devm_kfree(&pdev->dev, (void *)dec); */
		vfree((void *)dec);
		pdata->dec_status = NULL;
		return -ENODEV;
	}
	if (pdata->parallel_dec == 1) {
		//run only after pic_pool initialzied in vavs3_init()
		int i;
		for (i = 0; i < MAX_PB_SIZE; i++) {
			dec->avs3_dec.pic_pool[i].buf_cfg.y_canvas_index = -1;
			dec->avs3_dec.pic_pool[i].buf_cfg.uv_canvas_index = -1;
		}
	}
	spin_lock_init(&dec->buffer_lock);
	spin_lock_init(&dec->front_back_lock);
	mutex_init(&dec->slice_header_lock);
	vdec_set_prepare_level(pdata, start_decode_buf_level);
	hevc_source_changed(VFORMAT_AVS3,
			4096, 2048, 60);
	if (pdata->parallel_dec == 1) {
#ifdef NEW_FB_CODE
		if (dec->front_back_mode)
			vdec_core_request(pdata, CORE_MASK_HEVC | CORE_MASK_HEVC_BACK);
		else
#endif
		vdec_core_request(pdata, CORE_MASK_HEVC);
	} else {
		vdec_core_request(pdata, CORE_MASK_VDEC_1 | CORE_MASK_HEVC
				| CORE_MASK_COMBINE);
	}

#ifdef AUX_DATA_CRC
	vdec_aux_data_check_init(pdata);
#endif

	return 0;
}

static KV_INT_TO_VOID ammvdec_avs3_remove(struct platform_device *pdev)
{
	struct AVS3Decoder_s *dec = (struct AVS3Decoder_s *)
		(((struct vdec_s *)(platform_get_drvdata(pdev)))->private);
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	struct avs3_decoder *avs3_dec = &dec->avs3_dec;
	struct avs3_frame_s *pic;
	int i;

	if (debug)
		avs3_print(dec, 0, "amvdec_avs3_remove\n");

	vmavs3_stop(dec);

	if (pdata->parallel_dec == 1) {
#ifdef NEW_FB_CODE
		if (dec->front_back_mode)
			vdec_core_release(hw_to_vdec(dec), CORE_MASK_HEVC | CORE_MASK_HEVC_BACK);
		else
#endif
		vdec_core_release(hw_to_vdec(dec), CORE_MASK_HEVC);
	} else
		vdec_core_release(hw_to_vdec(dec), CORE_MASK_HEVC);

	vdec_set_status(hw_to_vdec(dec), VDEC_STATUS_DISCONNECTED);
	if (pdata->parallel_dec == 1) {
		for (i = 0; i < MAX_PB_SIZE; i++) {
			pdata->free_canvas_ex(dec->avs3_dec.pic_pool[i].buf_cfg.y_canvas_index, pdata->id);
			pdata->free_canvas_ex(dec->avs3_dec.pic_pool[i].buf_cfg.uv_canvas_index, pdata->id);
		}
	}

	for (i = 0; i < avs3_dec->max_pb_size; i++) {
		pic = &avs3_dec->pic_pool[i].buf_cfg;
		if (pic->used < 0)
			continue;

		release_cuva_data(pic);
	}

#ifdef DEBUG_PTS
	avs3_print(dec, 0, "pts missed %ld, pts hit %ld, duration %d\n",
			dec->pts_missed, dec->pts_hit, dec->frame_dur);
#endif
	if (is_rdma_enable())
		decoder_dma_free_coherent(dec->rdma_mem_handle, RDMA_SIZE, dec->rdma_adr, dec->rdma_phy_adr);

#ifdef AUX_DATA_CRC
	vdec_aux_data_check_exit(pdata);
#endif

	/* devm_kfree(&pdev->dev, (void *)dec); */
	vfree((void *)dec);
	return KV_RET_x_TO_VOID(0);
}

static struct platform_driver ammvdec_avs3_driver = {
	.probe = ammvdec_avs3_probe,
	.remove = ammvdec_avs3_remove,
#ifdef CONFIG_PM
	.suspend = amhevc_suspend,
	.resume = amhevc_resume,
	.shutdown = amhevc_shutdown,
#endif
	.driver = {
		.name = MULTI_DRIVER_NAME,
	}
};
#endif
//#ifndef FOR_S5
static struct mconfig avs3_configs[] = {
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
	MC_PU32("buf_alloc_width", &buf_alloc_width),
	MC_PU32("buf_alloc_height", &buf_alloc_height),
	MC_PU32("buf_alloc_depth", &buf_alloc_depth),
	MC_PU32("max_buf_num", &max_buf_num),
	MC_PU32("dynamic_buf_num_margin", &dynamic_buf_num_margin),
	MC_PU32("mem_map_mode", &mem_map_mode),
	MC_PU32("double_write_mode", &double_write_mode),
	MC_PU32("force_w_h", &force_w_h),
	MC_PU32("force_fps", &force_fps),
	MC_PU32("start_decode_buf_level", &start_decode_buf_level),
	MC_PU32("decode_timeout_val", &decode_timeout_val),
};
static struct mconfig_node avs3_node;
//#endif

static void set_debug_flag(const char *module, int debug_flags)
{
	debug = debug_flags;
}

static int __init amvdec_avs3_driver_init_module(void)
{
#ifdef AVS3_10B_MMU
	struct BuffInfo_s *p_buf_info;
	unsigned int bufspec_index = 0;
	if (force_bufspec) {
		bufspec_index = force_bufspec & 0xf;
		pr_info("force buffer spec %d\n", force_bufspec & 0xf);
	} else {
		if (hevc_is_support_4k()) {
			bufspec_index = 2;	/* 8k */
		} else
			bufspec_index = 0;/* 1080p */
	}
	p_buf_info = &amvavs3_workbuff_spec[bufspec_index];
	pr_info("%s bufspec_index = %d\n", __func__, bufspec_index);
	init_buff_spec(NULL, p_buf_info);
	work_buf_size =
		(p_buf_info->end_adr - p_buf_info->start_adr
			+ 0xffff) & (~0xffff);

	register_set_debug_flag_func(DEBUG_AMVDEC_AVS3_V4L, set_debug_flag);
#endif
	pr_debug("amvdec_avs3 module init\n");

#ifdef ERROR_HANDLE_DEBUG
	dbg_nal_skip_flag = 0;
	dbg_nal_skip_count = 0;
#endif
	udebug_flag = 0;
	step = 0;
	if (platform_driver_register(&ammvdec_avs3_driver))
		pr_err("failed to register ammvdec_avs3 driver\n");

	if (platform_driver_register(&amvdec_avs3_driver)) {
		pr_err("failed to register amvdec_avs3 driver\n");
		return -ENODEV;
	}

	vcodec_profile_register_v2("AVS3-V4L", VFORMAT_AVS3, 1);
	INIT_REG_NODE_CONFIGS("media.decoder", &avs3_node,
		"avs3_v4l", avs3_configs, CONFIG_FOR_RW);
	vcodec_feature_register(VFORMAT_AVS3, 1);

	return 0;
}

static void __exit amvdec_avs3_driver_remove_module(void)
{
	pr_debug("amvdec_avs3 module remove.\n");
	platform_driver_unregister(&ammvdec_avs3_driver);
	platform_driver_unregister(&amvdec_avs3_driver);
}

/****************************************/
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
static struct param_entry amvdec_avs3_v4l_params[] = {
	PARAM_UINT(frame_width),

	PARAM_UINT(frame_height),
	PARAM_UINT(debug),
	PARAM_UINT(debug_again),
	PARAM_UINT(radr),
	PARAM_UINT(rval),
	PARAM_UINT(pop_shorts),
	PARAM_UINT(dbg_cmd),
	PARAM_UINT(endian),
	PARAM_UINT(step),
	PARAM_UINT(i_only_flag),
	PARAM_UINT(error_handle_policy),
	PARAM_UINT(error_handle_mode),
	PARAM_UINT(lcu_percentage_threshold),
	PARAM_UINT(re_search_seq_threshold),
	PARAM_UINT(buf_alloc_width),
	PARAM_UINT(buf_alloc_height),
	PARAM_UINT(buf_alloc_depth),
	PARAM_UINT(over_decoder_shiftbytes),
	/*USE_BUF_BLOCK*/
	PARAM_UINT(max_buf_num),
	PARAM_UINT(dynamic_buf_num_margin),
#ifdef CONSTRAIN_MAX_BUF_NUM
	PARAM_UINT(run_ready_max_vf_only_num),
	PARAM_UINT(run_ready_display_q_num),
	PARAM_UINT(run_ready_max_buf_num),
#endif

	PARAM_UINT(run_ready_min_buf_num),
	PARAM_UINT(mem_map_mode),
	PARAM_UINT(double_write_mode),
#ifdef OW_TRIPLE_WRITE
	PARAM_UINT(triple_write_mode),
#endif
	PARAM_UINT(force_w_h),
	PARAM_UINT(force_fps),
	PARAM_INT(start_decode_buf_level),
	PARAM_UINT(decode_timeout_val),
	PARAM_UINT_ARRAY(decode_frame_count),
	PARAM_UINT_ARRAY(display_frame_count),
	PARAM_UINT_ARRAY(max_process_time),
	PARAM_UINT_ARRAY(run_count),
	PARAM_UINT_ARRAY(input_empty),
	PARAM_UINT_ARRAY(not_run_ready),

	PARAM_UINT(video_signal_type),
	PARAM_UINT(force_video_signal_type),
	PARAM_UINT(enable_force_video_signal_type),
	PARAM_UINT(force_bufspec),
	PARAM_UINT(fbdebug_flag),
	PARAM_UINT(udebug_flag),
	PARAM_UINT(udebug_pause_pos),
	PARAM_UINT(udebug_pause_val),
	PARAM_UINT(udebug_pause_decode_idx),
	PARAM_UINT(dump_phy_adr),
	PARAM_UINT(dump_phy_size),
	PARAM_UINT(again_threshold),
	PARAM_INT(force_disp_pic_index),
	PARAM_UINT(without_display_mode),
	PARAM_UINT(mv_buf_dynamic_alloc),
#ifdef NEW_FB_CODE
	PARAM_UINT(front_back_mode),
	PARAM_UINT(fb_ifbuf_num),
	PARAM_UINT(decode_timeout_val_back),
	PARAM_UINT(fast_timer_check_count),
	PARAM_UINT_ARRAY(max_process_time_back),
	PARAM_UINT(efficiency_mode),
#endif
	PARAM_UINT(trace_debug_mode),
	{ /* sentinel */ }
};
module_param_cb(params, &key_value_param_ops, &amvdec_avs3_v4l_params, 0644);
#endif

MEDIA_PARAM(frame_width, uint, 0664);
MODULE_PARM_DESC(frame_width, "\n amvdec_avs3 frame_width\n");

MEDIA_PARAM(frame_height, uint, 0664);
MODULE_PARM_DESC(frame_height, "\n amvdec_avs3 frame_height\n");

MEDIA_PARAM(debug, uint, 0664);
MODULE_PARM_DESC(debug, "\n amvdec_avs3 debug\n");

MEDIA_PARAM(debug_again, uint, 0664);
MODULE_PARM_DESC(debug_again, "\n amvdec_avs3 debug_again\n");

MEDIA_PARAM(radr, uint, 0664);
MODULE_PARM_DESC(radr, "\nradr\n");

MEDIA_PARAM(rval, uint, 0664);
MODULE_PARM_DESC(rval, "\nrval\n");

MEDIA_PARAM(pop_shorts, uint, 0664);
MODULE_PARM_DESC(pop_shorts, "\nrval\n");

MEDIA_PARAM(dbg_cmd, uint, 0664);
MODULE_PARM_DESC(dbg_cmd, "\ndbg_cmd\n");

MEDIA_PARAM(endian, uint, 0664);
MODULE_PARM_DESC(endian, "\nrval\n");

MEDIA_PARAM(used_dpb_size, uint, 0664);
MODULE_PARM_DESC(used_dpb_size, "\nrval\n");

MEDIA_PARAM(step, uint, 0664);
MODULE_PARM_DESC(step, "\n amvdec_avs3 step\n");

MEDIA_PARAM(i_only_flag, uint, 0664);
MODULE_PARM_DESC(i_only_flag, "\n amvdec_avs3 i_only_flag\n");

MEDIA_PARAM(error_handle_policy, uint, 0664);
MODULE_PARM_DESC(error_handle_policy, "\n amvdec_avs3 error_handle_policy\n");

MEDIA_PARAM(error_handle_mode, uint, 0664);
MODULE_PARM_DESC(error_handle_mode, "\n amvdec_avs3 error_handle_mode\n");

MEDIA_PARAM(lcu_percentage_threshold, uint, 0664);
MODULE_PARM_DESC(lcu_percentage_threshold, "\n amvdec_avs3 lcu_percentage_threshold\n");

MEDIA_PARAM(re_search_seq_threshold, uint, 0664);
MODULE_PARM_DESC(re_search_seq_threshold, "\n amvdec_avs3 re_search_seq_threshold\n");

MEDIA_PARAM(buf_alloc_width, uint, 0664);
MODULE_PARM_DESC(buf_alloc_width, "\n buf_alloc_width\n");

MEDIA_PARAM(buf_alloc_height, uint, 0664);
MODULE_PARM_DESC(buf_alloc_height, "\n buf_alloc_height\n");

MEDIA_PARAM(buf_alloc_depth, uint, 0664);
MODULE_PARM_DESC(buf_alloc_depth, "\n buf_alloc_depth\n");

MEDIA_PARAM(over_decoder_shiftbytes, uint, 0664);
MODULE_PARM_DESC(over_decoder_shiftbytes, "\n over_decoder_shiftbytes\n");

/*USE_BUF_BLOCK*/
MEDIA_PARAM(max_buf_num, uint, 0664);
MODULE_PARM_DESC(max_buf_num, "\n max_buf_num\n");

MEDIA_PARAM(dynamic_buf_num_margin, uint, 0664);
MODULE_PARM_DESC(dynamic_buf_num_margin, "\n dynamic_buf_num_margin\n");

#ifdef CONSTRAIN_MAX_BUF_NUM
MEDIA_PARAM(run_ready_max_vf_only_num, uint, 0664);
MODULE_PARM_DESC(run_ready_max_vf_only_num, "\n run_ready_max_vf_only_num\n");

MEDIA_PARAM(run_ready_display_q_num, uint, 0664);
MODULE_PARM_DESC(run_ready_display_q_num, "\n run_ready_display_q_num\n");

MEDIA_PARAM(run_ready_max_buf_num, uint, 0664);
MODULE_PARM_DESC(run_ready_max_buf_num, "\n run_ready_max_buf_num\n");
#endif

MEDIA_PARAM(run_ready_min_buf_num, uint, 0664);
MODULE_PARM_DESC(run_ready_min_buf_num, "\n run_ready_min_buf_num\n");

/**/

MEDIA_PARAM(mem_map_mode, uint, 0664);
MODULE_PARM_DESC(mem_map_mode, "\n mem_map_mode\n");

MEDIA_PARAM(double_write_mode, uint, 0664);
MODULE_PARM_DESC(double_write_mode, "\n double_write_mode\n");

MEDIA_PARAM(triple_write_mode, uint, 0664);
MODULE_PARM_DESC(triple_write_mode, "\n triple_write_mode\n");

MEDIA_PARAM(force_w_h, uint, 0664);
MODULE_PARM_DESC(force_w_h, "\n force_w_h\n");

MEDIA_PARAM(force_fps, uint, 0664);
MODULE_PARM_DESC(force_fps, "\n force_fps\n");

MEDIA_PARAM(start_decode_buf_level, int, 0664);
MODULE_PARM_DESC(start_decode_buf_level,
		"\n avs3 start_decode_buf_level\n");

MEDIA_PARAM(decode_timeout_val, uint, 0664);
MODULE_PARM_DESC(decode_timeout_val,
	"\n avs3 decode_timeout_val\n");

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

MEDIA_PARAM(video_signal_type, uint, 0664);
MODULE_PARM_DESC(video_signal_type, "\n amvdec_avs3 video_signal_type\n");

MEDIA_PARAM(force_video_signal_type, uint, 0664);
MODULE_PARM_DESC(force_video_signal_type, "\n amvdec_avs3 force_video_signal_type\n");

MEDIA_PARAM(enable_force_video_signal_type, uint, 0664);
MODULE_PARM_DESC(enable_force_video_signal_type, "\n amvdec_avs3 enable_force_video_signal_type\n");

MEDIA_PARAM(force_bufspec, uint, 0664);
MODULE_PARM_DESC(force_bufspec, "\n amvdec_avs3 force_bufspec\n");

MEDIA_PARAM(fbdebug_flag, uint, 0664);
MODULE_PARM_DESC(fbdebug_flag, "\n amvdec_avs3 fbdebug_flag\n");

MEDIA_PARAM(udebug_flag, uint, 0664);
MODULE_PARM_DESC(udebug_flag, "\n amvdec_avs3 udebug_flag\n");

MEDIA_PARAM(udebug_pause_pos, uint, 0664);
MODULE_PARM_DESC(udebug_pause_pos, "\n udebug_pause_pos\n");

MEDIA_PARAM(udebug_pause_val, uint, 0664);
MODULE_PARM_DESC(udebug_pause_val, "\n udebug_pause_val\n");

MEDIA_PARAM(udebug_pause_decode_idx, uint, 0664);
MODULE_PARM_DESC(udebug_pause_decode_idx, "\n udebug_pause_decode_idx\n");

MEDIA_PARAM(dump_phy_adr, uint, 0664);
MODULE_PARM_DESC(dump_phy_adr, "\n dump_phy_adr\n");

MEDIA_PARAM(dump_phy_size, uint, 0664);
MODULE_PARM_DESC(dump_phy_size, "\n dump_phy_size\n");

MEDIA_PARAM(again_threshold, uint, 0664);
MODULE_PARM_DESC(again_threshold, "\n again_threshold\n");

MEDIA_PARAM(force_disp_pic_index, int, 0664);
MODULE_PARM_DESC(force_disp_pic_index,
	"\n amvdec_avs3 force_disp_pic_index\n");

MEDIA_PARAM(without_display_mode, uint, 0664);
MODULE_PARM_DESC(without_display_mode, "\n without_display_mode\n");

MEDIA_PARAM(mv_buf_dynamic_alloc, uint, 0664);
MODULE_PARM_DESC(mv_buf_dynamic_alloc, "\n mv_buf_dynamic_alloc\n");

#ifdef NEW_FB_CODE
MEDIA_PARAM(front_back_mode, uint, 0664);
MODULE_PARM_DESC(front_back_mode, "\n amvdec_avs3 front_back_mode\n");

MEDIA_PARAM(fb_ifbuf_num, uint, 0664);
MODULE_PARM_DESC(fb_ifbuf_num, "\n amvdec_avs3 fb_ifbuf_num\n");

MEDIA_PARAM(decode_timeout_val_back, uint, 0664);
MODULE_PARM_DESC(decode_timeout_val_back,
	"\n amvdec_avs3 decode_timeout_val_back\n");

MEDIA_PARAM(fast_timer_check_count, uint, 0664);
MODULE_PARM_DESC(fast_timer_check_count,
	"\n amvdec_avs3 fast_timer_check_count\n");

MEDIA_PARAM_ARRAY(max_process_time_back, uint,
	&max_decode_instance_num, 0664);
#endif

MEDIA_PARAM(trace_debug_mode, uint, 0664);
MODULE_PARM_DESC(trace_debug_mode, "\n  trace_debug_mode\n");

#ifdef NEW_FB_CODE

MEDIA_PARAM(efficiency_mode, uint, 0664);
MODULE_PARM_DESC(efficiency_mode, "\n  efficiency_mode\n");
#endif

module_init(amvdec_avs3_driver_init_module);
module_exit(amvdec_avs3_driver_remove_module);

MODULE_DESCRIPTION("AMLOGIC avs3 Video Decoder Driver");
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Tim Yao <tim.yao@amlogic.com>");
