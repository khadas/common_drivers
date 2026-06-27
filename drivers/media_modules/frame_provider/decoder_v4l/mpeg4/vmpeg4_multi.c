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
#include <linux/timer.h>
#include <linux/kfifo.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/version.h>
#include <linux/amlogic/media/utils/amstream.h>
#include <linux/amlogic/media/frame_sync/ptsserv.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
#include <linux/amlogic/meson_uvm_allocator.h>
#else
#include <linux/amlogic/media/meson_uvm_allocator.h>
#endif
#include <uapi/linux/tee.h>
#include <linux/sched/clock.h>
#include <linux/amlogic/media/codec_mm/configs.h>
#include <media/v4l2-mem2mem.h>
#include "../../../stream_input/amports/amports_priv.h"
#include "../../../common/chips/decoder_cpu_ver_info.h"
#include "../../decoder/utils/amvdec.h"
#include "../../decoder/utils/vdec_input.h"
#include "../../decoder/utils/vdec.h"
#include "../../decoder/utils/firmware.h"
#include "../../decoder/utils/decoder_mmu_box.h"
#include "../../decoder/utils/decoder_bmmu_box.h"
#include "../../decoder/utils/firmware.h"
#include "../../decoder/utils/vdec_v4l2_buffer_ops.h"
#include "../../decoder/utils/config_parser.h"
#include "../../decoder/utils/vdec_feature.h"
#include "../../decoder/utils/aml_buf_helper.h"
#include "../../decoder/utils/vdec_profile.h"
#include "../../decoder/utils/scatter_input.h"
#define DRIVER_NAME "ammvdec_mpeg4_v4l"

#define MEM_NAME "codec_mmpeg4"

#define DEBUG_PTS

#define NV21
#define I_PICTURE   0
#define P_PICTURE   1
#define B_PICTURE   2
#define GET_PIC_TYPE(type) ("IPB####"[type&0x3])

#define ORI_BUFFER_START_ADDR   0x01000000
#define DEFAULT_MEM_SIZE	(32*SZ_1M)

#define INTERLACE_FLAG          0x80
#define TOP_FIELD_FIRST_FLAG    0x40

/* protocol registers */
#define MREG_REF0           AV_SCRATCH_1
#define MREG_REF1           AV_SCRATCH_2
#define MP4_PIC_RATIO       AV_SCRATCH_5
#define MP4_RATE            AV_SCRATCH_3
#define MP4_ERR_COUNT       AV_SCRATCH_6
#define MP4_PIC_WH          AV_SCRATCH_7
#define MREG_INPUT          AV_SCRATCH_8
#define MREG_BUFFEROUT      AV_SCRATCH_9
#define MP4_NOT_CODED_CNT   AV_SCRATCH_A
#define MP4_VOP_TIME_INC    AV_SCRATCH_B
#define MP4_OFFSET_REG      AV_SCRATCH_C
#define MP4_VOS_INFO        AV_SCRATCH_D
#define MP4_SYS_RATE        AV_SCRATCH_E
#define MEM_OFFSET_REG      AV_SCRATCH_F
#define MP4_PIC_INFO        AV_SCRATCH_H

#define PARC_FORBIDDEN              0
#define PARC_SQUARE                 1
#define PARC_CIF                    2
#define PARC_10_11                  3
#define PARC_16_11                  4
#define PARC_40_33                  5
#define PARC_RESERVED               6
/* values between 6 and 14 are reserved */
#define PARC_EXTENDED              15

#define VF_POOL_SIZE          64
#define DECODE_BUFFER_NUM_MAX 16
#define DECODE_BUFFER_NUM_DEF 3
#define PUT_INTERVAL        (HZ/100)
#define MAX_BMMU_BUFFER_NUM (DECODE_BUFFER_NUM_MAX + 1)
#define WORKSPACE_SIZE		(12*SZ_64K)
#define RP_WORKAROUND_SIZE  SZ_4K

#define CTX_LMEM_SWAP_OFFSET    0
#define CTX_QUANT_MATRIX_OFFSET 0x800
/* dcac buffer must align at 4k boundary */
#define CTX_DCAC_BUF_OFFSET     0x1000
#define CTX_DECBUF_OFFSET       (0x0c0000 + 0x1000)

#define RATE_DETECT_COUNT   5
#define DURATION_UNIT       96000
#define PTS_UNIT            90000
#define CHECK_INTERVAL        (HZ/100)

#define MPEG4_UNSUPPORT_FORMAT_FLAG        (1 << 17)

#define DUR2PTS(x) ((x) - ((x) >> 4))

/* 96000/(60fps* 2field) = 800, 96000/10fps = 9600 */
#define MPEG4_VALID_DUR(x) ((x < 9600) && (x > 799))

#define MAX_MPEG4_SUPPORT_SIZE (1920*1088)

#define DEC_RESULT_NONE     0
#define DEC_RESULT_DONE     1
#define DEC_RESULT_AGAIN    2
#define DEC_RESULT_ERROR    3
#define DEC_RESULT_FORCE_EXIT 4
#define DEC_RESULT_EOS		5
#define DEC_RESULT_UNFINISH	6
#define DEC_RESULT_ERROR_SIZE	7
#define DEC_RESULT_ERROR_DATA      	12

#define DEC_DECODE_TIMEOUT         0x21
#define DECODE_ID(hw) (hw_to_vdec(hw)->id)
#define DECODE_STOP_POS         AV_SCRATCH_K

#define INVALID_IDX 		(-1)  /* Invalid buffer index.*/
#define IS_4K_SIZE(w, h)  (((w) * (h)) > (1920*1088))

static u32 udebug_flag;

static struct vframe_s *vmpeg_vf_peek(void *);
static struct vframe_s *vmpeg_vf_get(void *);
static void vmpeg_vf_put(struct vframe_s *, void *);
static int vmpeg_vf_states(struct vframe_states *states, void *);
static int vmpeg_event_cb(int type, void *data, void *private_data);
static int notify_v4l_eos(struct vdec_s *vdec);

static int pre_decode_buf_level = 0x800;
static int start_decode_buf_level = 0x4000;
static int debug_enable;
static unsigned int radr;
static unsigned int rval;
/* 0x40bit = 8byte */
static unsigned int frmbase_cont_bitlevel = 0x40;
static unsigned int dynamic_buf_num_margin = 6;

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0)
static unsigned int max_decode_instance_num = MAX_INSTANCE_MUN;
#endif
static unsigned int max_process_time[MAX_INSTANCE_MUN];
static unsigned int decode_timeout_val = 200;

static u32 error_frame_skip_level = 1;
static int dirty_again_threshold = 100;

/*
error_proc_policy:
	bit[0] check dirty flag;
*/
static int error_proc_policy = 0x1;

static u32 without_display_mode;

//#undef pr_info
//#define pr_info pr_cont
unsigned int mpeg4_debug_mask = 0xff;
static u32 run_ready_min_buf_num = 1;


#define PRINT_FLAG_ERROR              0x0
#define PRINT_FLAG_RUN_FLOW           0X0001
#define PRINT_FLAG_TIMEINFO           0x0002
#define PRINT_FLAG_UCODE_DETAIL	      0x0004
#define PRINT_FLAG_VLD_DETAIL         0x0008
#define PRINT_FLAG_DEC_DETAIL         0x0010
#define PRINT_FLAG_BUFFER_DETAIL      0x0020
#define PRINT_FLAG_RESTORE            0x0040
#define PRINT_FRAME_NUM               0x0080
#define PRINT_FLAG_FORCE_DONE         0x0100
#define PRINT_FLAG_COUNTER            0X0200
#define PRINT_FRAMEBASE_DATA          0x0400
#define PRINT_FLAG_VDEC_STATUS        0x0800
#define PRINT_FLAG_TIMEOUT_STATUS     0x1000
#define PRINT_FLAG_V4L_DETAIL         0x8000
#define IGNORE_PARAM_FROM_CONFIG      0x8000000

struct pic_info_t {
	int index;
	u32 pic_type;
	u32 pic_info;
	u32 pts;
	u64 pts64;
	bool pts_valid;
	u32 duration;
	u32 repeat_cnt;
	ulong v4l_ref_buf_addr;
	ulong cma_alloc_addr;
	u32 hw_decode_time;
	u32 frame_size; // For frame base mode;
	u64 timestamp;
	u32 offset;
	u32 height;
	u32 width;
	bool error_mark;
	bool dropped_mark;
};

struct vdec_mpeg4_hw_s {
	spinlock_t lock;
	struct platform_device *platform_dev;

	DECLARE_KFIFO(newframe_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(display_q, struct vframe_s *, VF_POOL_SIZE);
	struct vframe_s vfpool[VF_POOL_SIZE];
	struct vframe_s vframe_dummy;
	s32 vfbuf_use[DECODE_BUFFER_NUM_MAX];
	s32 ref_use[DECODE_BUFFER_NUM_MAX];
	u32 frame_width;
	u32 frame_height;
	u32 frame_dur;
	u32 frame_prog;
	u32 curr_pic_offset;
	u32 bit_rate;
	u32 ctx_valid;
	u32 reg_vcop_ctrl_reg;
	u32 reg_pic_head_info;
	u32 reg_mpeg1_2_reg;
	u32 reg_slice_qp;
	u32 reg_mp4_pic_wh;
	u32 reg_mp4_rate;
	u32 reg_mb_info;
	u32 reg_dc_ac_ctrl;
	u32 reg_iqidct_control;
	u32 reg_resync_marker_length;
	u32 reg_rv_ai_mb_count;
	struct timer_list check_timer;
	u32 decode_timeout_count;
	u32 timeout_cnt;
	unsigned long int start_process_time;

	u32 last_vld_level;
	u8 init_flag;
	bool eos;
	void *mm_blk_handle;

	struct vframe_chunk_s *chunk;
	u32 chunk_offset;
	u32 chunk_size;
	u32 chunk_frame_count;
	u32 stat;
	dos_addr_t buf_start;
	u32 buf_size;

	u32 vmpeg4_ratio;
	u64 vmpeg4_ratio64;
	u32 rate_detect;
	u32 vmpeg4_rotation;
	u32 total_frame;
	u32 last_vop_time_inc;
	u32 last_duration;
	u32 last_anch_pts;
	u32 vop_time_inc_since_last_anch;
	u32 frame_num_since_last_anch;
	u64 last_anch_pts_us64;

	u32 last_pts;
	u64 last_pts64;
	u32 pts_hit;
	u32 pts_missed;
	u32 pts_i_hit;
	u32 pts_i_missed;
	struct pic_info_t pic[DECODE_BUFFER_NUM_MAX];
	u32 canvas_spec[DECODE_BUFFER_NUM_MAX];
#ifdef NV21
	struct canvas_config_s canvas_config[DECODE_BUFFER_NUM_MAX][2];
#else
	struct canvas_config_s canvas_config[DECODE_BUFFER_NUM_MAX][3];
#endif
	struct dec_sysinfo vmpeg4_amstream_dec_info;

	s32 refs[2];
	int dec_result;
	struct work_struct work;

	void (*vdec_cb)(struct vdec_s *, void *, int);
	void *vdec_cb_arg;
	u32 frame_num;
	u32 sys_mp4_rate;
	u32 run_count;
	u32	not_run_ready;
	u32 buffer_not_ready;
	u32	input_empty;
	atomic_t peek_num;
	atomic_t get_num;
	atomic_t put_num;
	u32 first_i_frame_ready;
	u32 drop_frame_count;
	u32 unstable_pts;
	u32 last_dec_pts;

	struct firmware_s *fw;
	struct vdec_info   gvs;
	u32 blkmode;
	bool is_used_v4l;
	void *v4l2_ctx;
	bool v4l_params_parsed;
	u32 buf_num;
	u32 dynamic_buf_num_margin;
	u32 i_only;
	int sidebind_type;
	int sidebind_channel_id;
	u32 res_ch_flag;
	u32 profile_idc;
	u32 level_idc;
	unsigned int i_decoded_frames;
	unsigned int i_lost_frames;
	unsigned int i_concealed_frames;
	unsigned int p_decoded_frames;
	unsigned int p_lost_frames;
	unsigned int p_concealed_frames;
	unsigned int b_decoded_frames;
	unsigned int b_lost_frames;
	unsigned int b_concealed_frames;
	int vdec_pg_enable_flag;
	struct aml_buf *aml_buf;
	char vdec_name[32];
	char pts_name[32];
	char new_q_name[32];
	char disp_q_name[32];
	u32 report_field;
	int cur_idx;
	bool process_busy;
	bool timeout;
	int dec_again_cnt;
	int last_dur;
	bool unsupport_format;
	u32 metadata_config_flag;
	u32 timeout_flag;
	vdec_spinlock_t timeout_lock;
};

enum print_mode {
	print_debug,
	print_info,
	print_err
};

#define DEBUG_PRINT_BUF 512

int debug_print(struct vdec_mpeg4_hw_s *hw, int debug_flag, enum print_mode mode, const char *fmt, ...)
{
	struct aml_vcodec_ctx *ctx = NULL;
	int index = -1;
	if (hw) {
		index = DECODE_ID(hw);
		ctx = hw->v4l2_ctx;
	}
	if (((debug_enable & debug_flag) &&
		((1 << index) & mpeg4_debug_mask))
		|| (debug_flag == PRINT_FLAG_ERROR)) {
		unsigned char *buf = kzalloc(DEBUG_PRINT_BUF, GFP_ATOMIC);
		int len = 0;
		va_list args;

		if (!buf)
			return 0;

		va_start(args, fmt);
		if (hw)
			len = sprintf(buf, "[%d]: %d: ", ctx->id, index);
		if (mode == print_err)
			len += sprintf(buf + len, "[ERR]: ");
		vsnprintf(buf + len, DEBUG_PRINT_BUF - len, fmt, args);
		if (mode == print_debug)
			pr_debug("%s", buf);
		else
			pr_info("%s", buf);
		va_end(args);
		kfree(buf);
	}
	return 0;
}

#define mmpeg4_debug_print(hw, flag, fmt, args...)					\
	do {									\
		debug_print(hw, flag, print_debug, fmt, ##args);	\
	} while (0)

#define mmpeg4_debug_info(hw, flag, fmt, args...) \
	do {									\
		debug_print(hw, flag, print_info, fmt, ##args);	\
	} while (0)

#define mmpeg4_debug_err(hw, flag, fmt, args...) \
	do {									\
		debug_print(hw, flag, print_err, fmt, ##args);	\
	} while (0)

int mmpeg4_print_cont(struct vdec_mpeg4_hw_s *hw, int debug_flag, const char *fmt, ...)
{
	int index = -1;
	if (hw) {
		index = DECODE_ID(hw);
	}
	if (((debug_enable & debug_flag) &&
		((1 << index) & mpeg4_debug_mask))
		|| (debug_flag == PRINT_FLAG_ERROR)) {
		unsigned char *buf = kzalloc(DEBUG_PRINT_BUF, GFP_ATOMIC);
		int len = 0;
		va_list args;

		if (!buf)
			return 0;

		va_start(args, fmt);
		vsnprintf(buf + len, DEBUG_PRINT_BUF - len, fmt, args);
		pr_cont("%s", buf);
		va_end(args);
		kfree(buf);
	}
	return 0;
}

static void vmpeg4_local_init(struct vdec_mpeg4_hw_s *hw);
static int vmpeg4_hw_ctx_restore(struct vdec_mpeg4_hw_s *hw);
static unsigned char
	get_data_check_sum(struct vdec_mpeg4_hw_s *hw, int size);
static void flush_output(struct vdec_mpeg4_hw_s * hw);
static int mpeg4_recycle_frame_buffer(struct vdec_mpeg4_hw_s *hw);
static void v4l_vmpeg4_collect_stream_info(struct vdec_s *vdec,
	struct vdec_mpeg4_hw_s *hw);

static void reset_process_time(struct vdec_mpeg4_hw_s *hw);

#define PROVIDER_NAME   "vdec.mpeg4"

static const struct vframe_operations_s vf_provider_ops = {
	.peek = vmpeg_vf_peek,
	.get = vmpeg_vf_get,
	.put = vmpeg_vf_put,
	.event_cb = vmpeg_event_cb,
	.vf_states = vmpeg_vf_states,
};

static unsigned char aspect_ratio_table[16] = {
	PARC_FORBIDDEN,
	PARC_SQUARE,
	PARC_CIF,
	PARC_10_11,
	PARC_16_11,
	PARC_40_33,
	PARC_RESERVED, PARC_RESERVED, PARC_RESERVED, PARC_RESERVED,
	PARC_RESERVED, PARC_RESERVED, PARC_RESERVED, PARC_RESERVED,
	PARC_RESERVED, PARC_EXTENDED
};

#define TIMEOUT_INIT 0
#define TIMEOUT_PROC 1
#define TIMEOUT_DONE 2

static inline ulong mpeg4_timeout_lock(struct vdec_mpeg4_hw_s *hw)
{
	ulong flags;

	vdec_spin_lock_irqsave(&hw->timeout_lock, flags);

	return flags;
}

static inline void mpeg4_timeout_unlock(struct vdec_mpeg4_hw_s *hw, ulong flags)
{
	vdec_spin_unlock_irqrestore(&hw->timeout_lock, flags);
}

static void mpeg4_put_video_frame(void *vdec_ctx, struct vframe_s *vf)
{
	vmpeg_vf_put(vf, vdec_ctx);
}

static void mpeg4_get_video_frame(void *vdec_ctx, struct vframe_s *vf)
{
	memcpy(vf, vmpeg_vf_get(vdec_ctx), sizeof(struct vframe_s));
}

static struct task_ops_s task_dec_ops = {
	.type		= TASK_TYPE_DEC,
	.get_vframe	= mpeg4_get_video_frame,
	.put_vframe	= mpeg4_put_video_frame,
};

static void config_canvas_hevc(struct vdec_mpeg4_hw_s *hw)
{
	uint data32 = 0, endian = 0;

	WRITE_VREG(HEVCD_MCRCC_CTL1, 0x2); // reset mcrcc

	// program canvas0
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0 << 1) | 0);
	data32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	data32 = data32 & 0xffff;
	data32 = data32 | (data32 << 16);
	WRITE_VREG(HEVCD_MCRCC_CTL2, data32);

	// program canvas1
	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (16 << 8) | (1 << 1) | 0);
	data32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
	data32 = data32 & 0xffff;
	data32 = data32 | (data32 << 16);
	WRITE_VREG(HEVCD_MCRCC_CTL3, data32);
	WRITE_VREG(HEVCD_MCRCC_CTL1, 0xff0); // enable mcrcc progressive-mode

	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x3f);
	// [5:4] -- address_format 00:linear 01:32x32 10:64x32
	data32 |= (hw->blkmode << 4);
	if (hw->blkmode == CANVAS_BLKMODE_LINEAR)
		endian = 7;
	data32 |= (1 << 3) | endian;
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);

	WRITE_VREG(HEVCD_IPP_DYN_CACHE, 0x2b); // enable new mcrcc
}

static int vmpeg4_v4l_alloc_buff_config_canvas(struct vdec_mpeg4_hw_s *hw, int i)
{
	u32 canvas;
	dos_addr_t decbuf_start = 0, decbuf_uv_start = 0;
	int decbuf_y_size = 0, decbuf_uv_size = 0;
	u32 canvas_width = 0, canvas_height = 0;
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct aml_buf *aml_buf = hw->aml_buf;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *sub0_buf, *sub1_buf;
	int j;

	if (!aml_buf) {
		mmpeg4_debug_err(hw, 0, "aml_buf is NULL!\n");
		return -1;
	}

	if (!hw->frame_width || !hw->frame_height) {
			struct vdec_pic_info pic = { 0 };
			vdec_v4l_get_pic_info(ctx, &pic);
			hw->frame_width = pic.visible_width;
			hw->frame_height = pic.visible_height;
			mmpeg4_debug_print(hw, 0,
				"[%d] set %d x %d from IF layer\n", ctx->id,
				hw->frame_width, hw->frame_height);
			if (hw->frame_width == 0 || hw->frame_height == 0)
				return -1;
	}

	hw->pic[i].v4l_ref_buf_addr = (ulong)aml_buf;
	hw->pic[i].cma_alloc_addr = aml_buf->planes[0].addr;
	if (aml_buf->num_planes == 1) {
		decbuf_start	= aml_buf->planes[0].addr;
		decbuf_y_size	= aml_buf->planes[0].offset;
		decbuf_uv_start	= decbuf_start + decbuf_y_size;
		decbuf_uv_size	= decbuf_y_size / 2;

		canvas_width	= vdec_width_align_force(hw->frame_width, hw->blkmode);
		canvas_height	= ALIGN(hw->frame_height, 64);
		aml_buf->planes[0].bytes_used = aml_buf->planes[0].length;
	} else if (aml_buf->num_planes == 2) {
		decbuf_start	= aml_buf->planes[0].addr;
		decbuf_y_size	= aml_buf->planes[0].length;
		decbuf_uv_start	= aml_buf->planes[1].addr;
		decbuf_uv_size	= aml_buf->planes[1].length;

		canvas_width	= vdec_width_align_force(hw->frame_width, hw->blkmode);
		canvas_height	= ALIGN(hw->frame_height, 64);
		aml_buf->planes[0].bytes_used = decbuf_y_size;
		aml_buf->planes[1].bytes_used = decbuf_uv_size;
	}

	for (j = 0; j < aml_buf->num_planes; j++) {
		if (aml_buf->sub_buf[0]) {
			sub0_buf = (struct aml_buf *)aml_buf->sub_buf[0];
			sub0_buf->planes[j].bytes_used = aml_buf->planes[j].bytes_used;
		}

		if (aml_buf->sub_buf[1]) {
			sub1_buf = (struct aml_buf *)aml_buf->sub_buf[1];
			sub1_buf->planes[j].bytes_used = aml_buf->planes[j].bytes_used;
		}
	}

	if (is_vdec_hevc_combine()) {
		// config fix stride
		WRITE_VREG(HEVCD_MCR_FIXSIZE_CFG, ((1 << 15) | canvas_width));
	}

	mmpeg4_debug_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), v4l ref buf addr: 0x%x\n",
		ctx->id, __func__, aml_buf);

	if (vdec->parallel_dec == 1) {
		u32 tmp;
		if (canvas_y(hw->canvas_spec[i]) == 0xff) {
			tmp = vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
			hw->canvas_spec[i] &= ~0xff;
			hw->canvas_spec[i] |= tmp;
		}
		if (canvas_u(hw->canvas_spec[i]) == 0xff) {
			tmp = vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
			hw->canvas_spec[i] &= ~(0xffff << 8);
			hw->canvas_spec[i] |= tmp << 8;
			hw->canvas_spec[i] |= tmp << 16;
		}
		canvas = hw->canvas_spec[i];
	} else {
		canvas = vdec->get_canvas(i, 2);
		hw->canvas_spec[i] = canvas;
	}

	hw->canvas_config[i][0].phy_addr = decbuf_start;
	hw->canvas_config[i][0].width = canvas_width;
	hw->canvas_config[i][0].height = canvas_height;
	hw->canvas_config[i][0].block_mode = hw->blkmode;
	if (hw->blkmode == CANVAS_BLKMODE_LINEAR)
		hw->canvas_config[i][0].endian = 7;
	else
		hw->canvas_config[i][0].endian = 0;
	config_cav_lut(canvas_y(canvas),
			&hw->canvas_config[i][0], VDEC_1);

	hw->canvas_config[i][1].phy_addr =
		decbuf_uv_start;
	hw->canvas_config[i][1].width = canvas_width;
	hw->canvas_config[i][1].height = (canvas_height >> 1);
	hw->canvas_config[i][1].block_mode = hw->blkmode;
	if (hw->blkmode == CANVAS_BLKMODE_LINEAR)
		hw->canvas_config[i][1].endian = 7;
	else
		hw->canvas_config[i][1].endian = 0;
	config_cav_lut(canvas_u(canvas),
			&hw->canvas_config[i][1], VDEC_1);

	if (aml_buf_is_dynamic_mode_inited(&ctx->bm))
		aml_buf_get_dmabuf_ref(&ctx->bm, hw->pic[i].cma_alloc_addr, true);
	aml_buf_get_ref(&ctx->bm, aml_buf);
	hw->aml_buf = NULL;

	if (is_vdec_hevc_combine()) {
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
			(canvas_y(canvas) << 8) | (1 << 1));
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
			hw->canvas_config[i][0].phy_addr >> 5);

		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
			(canvas_u(canvas) << 8) | (1 << 1));
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
			hw->canvas_config[i][1].phy_addr >> 5);

		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(canvas_y(canvas) << 7) | 1);
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
			(canvas_u(canvas) << 8) | canvas_y(canvas));
	}

	return 0;
}

static int find_free_buffer(struct vdec_mpeg4_hw_s *hw)
{
	int i;

	for (i = 0; i < hw->buf_num; i++) {
		if (hw->vfbuf_use[i] == 0 &&
			(hw->ref_use[i] == 0) &&
			!hw->pic[i].v4l_ref_buf_addr)
			break;
	}

	if (i >= hw->buf_num) {
		mmpeg4_debug_print(hw, 0,
			"[ERR]not find free buffer slot! buf_num %d\n",
			hw->buf_num);
		return -1;
	}

	if (vmpeg4_v4l_alloc_buff_config_canvas(hw, i))
		return -1;

	return i;
}

static int spec_to_index(struct vdec_mpeg4_hw_s *hw, u32 spec)
{
	int i;

	for (i = 0; i < hw->buf_num; i++) {
		if (hw->canvas_spec[i] == spec)
			return i;
	}

	return -1;
}

static void v4l_mpeg4_update_frame_info(struct vdec_mpeg4_hw_s *hw, struct vframe_s *vf,
	struct pic_info_t *pic)
{
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	struct dec_frame_info_s frm_info = {0};

	frm_info.frame_size = pic->frame_size;
	frm_info.offset = pic->offset;
	frm_info.type = pic->pic_type;
	frm_info.error_flag = pic->error_mark;
	frm_info.decode_time_cost = pic->hw_decode_time;
	frm_info.pic_height = hw->frame_height;
	frm_info.pic_width = hw->frame_width;
	frm_info.bitrate = hw->gvs.bit_rate;
	frm_info.status = hw->gvs.status;
	frm_info.ratio_control = hw->gvs.ratio_control;

	if (vf) {
		frm_info.ext_signal_type = vf->ext_signal_type;
		frm_info.vf_type = vf->type;
		frm_info.timestamp = vf->timestamp;
		frm_info.pts = vf->pts;
		frm_info.pts_us64 = vf->pts_us64;
		frm_info.signal_type = vf->signal_type;
	}
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_FRAME, &frm_info);
}

static void set_frame_info(struct vdec_mpeg4_hw_s *hw, struct vframe_s *vf,
			int buffer_index)
{
	int ar = 0;
	int endian_tmp;
	unsigned int num = 0;
	unsigned int den = 0;
	unsigned int pixel_ratio = READ_VREG(MP4_PIC_RATIO);

	if (hw->vmpeg4_ratio64 != 0) {
		num = hw->vmpeg4_ratio64>>32;
		den = hw->vmpeg4_ratio64 & 0xffffffff;
	} else {
		num = hw->vmpeg4_ratio>>16;
		den = hw->vmpeg4_ratio & 0xffff;

	}
	if ((num == 0) || (den == 0)) {
		num = 1;
		den = 1;
	}

	if (hw->vmpeg4_ratio == 0) {
		vf->ratio_control |= (0x90 << DISP_RATIO_ASPECT_RATIO_BIT);
		/* always stretch to 16:9 */
	} else if (pixel_ratio > 0x0f) {
		num = (pixel_ratio >> 8) *
			hw->frame_width * num;
		ar = div_u64((pixel_ratio & 0xff) *
			hw->frame_height * den * 0x100ULL +
			(num >> 1), num);
	} else {
		switch (aspect_ratio_table[pixel_ratio]) {
		case 0:
			num = hw->frame_width * num;
			ar = (hw->frame_height * den *
				0x100 + (num >> 1)) / num;
			break;
		case 1:
			num = vf->width * num;
			ar = (vf->height * den * 0x100 + (num >> 1)) / num;
			break;
		case 2:
			num = (vf->width * 12) * num;
			ar = (vf->height * den * 0x100 * 11 +
				  ((num) >> 1)) / num;
			break;
		case 3:
			num = (vf->width * 10) * num;
			ar = (vf->height * den * 0x100 * 11 + (num >> 1)) /
				num;
			break;
		case 4:
			num = (vf->width * 16) * num;
			ar = (vf->height * den * 0x100 * 11 + (num >> 1)) /
				num;
			break;
		case 5:
			num = (vf->width * 40) * num;
			ar = (vf->height * den * 0x100 * 33 + (num >> 1)) /
				num;
			break;
		default:
			num = vf->width * num;
			ar = (vf->height * den * 0x100 + (num >> 1)) / num;
			break;
		}
	}

	vf->sidebind_type = hw->sidebind_type;
	vf->sidebind_channel_id = hw->sidebind_channel_id;

	ar = min(ar, DISP_RATIO_ASPECT_RATIO_MAX);

	vf->signal_type = 0;
	vf->type_original = vf->type;
	vf->ratio_control = (ar << DISP_RATIO_ASPECT_RATIO_BIT);
	vf->canvas0Addr = vf->canvas1Addr = -1;
#ifdef NV21
	vf->plane_num = 2;
#else
	vf->plane_num = 3;
#endif
	vf->canvas0_config[0] = hw->canvas_config[buffer_index][0];
	vf->canvas0_config[1] = hw->canvas_config[buffer_index][1];
#ifndef NV21
	vf->canvas0_config[2] = hw->canvas_config[buffer_index][2];
#endif
	vf->canvas1_config[0] = hw->canvas_config[buffer_index][0];
	vf->canvas1_config[1] = hw->canvas_config[buffer_index][1];
#ifndef NV21
	vf->canvas1_config[2] = hw->canvas_config[buffer_index][2];
#endif

	if (is_cpu_t7()) {
		endian_tmp = (hw->blkmode == CANVAS_BLKMODE_LINEAR) ? 7 : 0;
	} else {
		endian_tmp = (hw->blkmode == CANVAS_BLKMODE_LINEAR) ? 0 : 7;
	}
	/* mpeg4 convert endian to match display */
	vf->canvas0_config[0].endian = endian_tmp;
	vf->canvas0_config[1].endian = endian_tmp;
	vf->canvas1_config[0].endian = endian_tmp;
	vf->canvas1_config[1].endian = endian_tmp;
#ifndef NV21
	vf->canvas0_config[2].endian = endian_tmp;
	vf->canvas1_config[2].endian = endian_tmp;
#endif
	vf->codec_vfmt = VFORMAT_MPEG4;
}

static inline void vmpeg4_save_hw_context(struct vdec_mpeg4_hw_s *hw)
{
	hw->reg_mpeg1_2_reg = READ_VREG(MPEG1_2_REG);
	hw->reg_vcop_ctrl_reg = READ_VREG(VCOP_CTRL_REG);
	hw->reg_pic_head_info = READ_VREG(PIC_HEAD_INFO);
	hw->reg_slice_qp = READ_VREG(SLICE_QP);
	hw->reg_mp4_pic_wh = READ_VREG(MP4_PIC_WH);
	hw->reg_mp4_rate = READ_VREG(MP4_RATE);
	hw->reg_mb_info = READ_VREG(MB_INFO);
	hw->reg_dc_ac_ctrl = READ_VREG(DC_AC_CTRL);
	hw->reg_iqidct_control = READ_VREG(IQIDCT_CONTROL);
	hw->reg_resync_marker_length = READ_VREG(RESYNC_MARKER_LENGTH);
	hw->reg_rv_ai_mb_count = READ_VREG(RV_AI_MB_COUNT);
}

static int update_ref(struct vdec_mpeg4_hw_s *hw, int index)
{
	//hw->vfbuf_use[index]++;
	hw->ref_use[index]++;

	if (hw->refs[1] == -1) {
		hw->refs[1] = index;
		/* first pic need output to show */
	} else if (hw->refs[0] == -1) {
		hw->refs[0] = hw->refs[1];
		hw->refs[1] = index;
		/* second pic do not output */
		index = -1;
	} else {
		//hw->vfbuf_use[hw->refs[0]]--;
		hw->ref_use[hw->refs[0]]--;
		hw->refs[0] = hw->refs[1];
		hw->refs[1] = index;
		index = hw->refs[0];
	}

	return index;
}

static bool error_frame_output(struct vdec_mpeg4_hw_s *hw, struct pic_info_t *pic)
{
	if (((error_frame_skip_level & 0x1) && (pic->error_mark)) ||
			(((hw->first_i_frame_ready == 0) || hw->i_only)
			&& (pic->pic_type != I_PICTURE)))
		 return false;

	return true;
}

static int prepare_display_buf(struct vdec_mpeg4_hw_s * hw,
	struct pic_info_t *pic)
{
	struct vframe_s *vf = NULL;
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct aml_vcodec_ctx * v4l2_ctx = hw->v4l2_ctx;
	struct aml_buf *aml_buf = NULL;
	ulong nv_order = VIDTYPE_VIU_NV21;
	int index = pic->index;
	bool pb_skip = false;
	unsigned long flags;
	int vf_dur = v4l2_ctx->duration;
	struct aml_buf *sub0_buf = NULL;
	struct aml_buf *sub1_buf = NULL;

	/* swap uv */
	if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12) ||
		(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12M))
		nv_order = VIDTYPE_VIU_NV12;
	if (vdec->prog_only ||
		(!v4l2_ctx->vpp_is_need && !v4l2_ctx->enable_di_post && !v4l2_ctx->ge2d_is_need))
		pic->pic_info &= ~INTERLACE_FLAG;

	if (hw->i_only)
		pb_skip = 1;

	if (hw->last_dur != pic->duration) {
		mmpeg4_debug_print(hw, PRINT_FLAG_DEC_DETAIL,
			"decoder duration change old: %d new: %d\n", hw->last_dur, pic->duration);
		hw->last_dur = pic->duration;
		v4l_vmpeg4_collect_stream_info(hw_to_vdec(hw), hw);
	}

	aml_buf = (struct aml_buf *)hw->pic[index].v4l_ref_buf_addr;
	if (!aml_buf) {
		mmpeg4_debug_err(hw, 0,
			"%s, aml_buf is null\n\n", __func__);
		return -1;
	}
	sub0_buf = (struct aml_buf *)aml_buf->sub_buf[0];
	sub1_buf = (struct aml_buf *)aml_buf->sub_buf[1];

	if (v4l2_ctx->enable_di_post &&
		(pic->pic_info & INTERLACE_FLAG) &&
		error_frame_output(hw, pic)) {
		if (!aml_buf_check_uvm_dma_recycled(&v4l2_ctx->bm, pic->cma_alloc_addr, sub1_buf->entry.key))
			aml_buf_put_free_dmabuf(&v4l2_ctx->bm, pic->cma_alloc_addr, sub1_buf->entry.key, false);
		aml_buf_set_unbind_dmabuf(&v4l2_ctx->bm, sub1_buf);
	}

	if (pic->pic_info & INTERLACE_FLAG) {
		if (kfifo_get(&hw->newframe_q, &vf) == 0) {
			mmpeg4_debug_err(hw, 0,
				"fatal error, no available buffer slot.");
			return -1;
		}

		vf->v4l_mem_handle = hw->pic[index].v4l_ref_buf_addr;
		vf->src_fmt.dv_id = v4l2_ctx->dv_id;
		vf->decoder_instid = v4l2_ctx->id;
		mmpeg4_debug_print(hw, PRINT_FLAG_V4L_DETAIL,
			"[%d] %s(), v4l mem handle: 0x%lx\n",
			((struct aml_vcodec_ctx *)(hw->v4l2_ctx))->id,
			__func__, vf->v4l_mem_handle);

		vf->index = pic->index;
		vf->width = pic->width;
		vf->height = pic->height;
		vf->bufWidth = 1920;
		vf->flag = 0;
		vf->orientation = hw->vmpeg4_rotation;
		vf->pts = pic->pts;
		vf->pts_us64 = pic->pts64;
		vf->timestamp = pic->timestamp;
		vf->dec_set_screen_mode = vdec->screen_mode;
		vf->duration = vf_dur ? vf_dur : pic->duration;
		if (vf->duration >= 1600 * 2)
			vf->duration = vf->duration >> 1;
		vf->duration_pulldown = 0;
		vf->type = (pic->pic_info & TOP_FIELD_FIRST_FLAG) ?
			VIDTYPE_INTERLACE_TOP : VIDTYPE_INTERLACE_BOTTOM;
#ifdef NV21
		vf->type |= nv_order;
#endif
		set_frame_info(hw, vf, pic->index);

		hw->vfbuf_use[pic->index]++;
		mmpeg4_debug_print(hw, PRINT_FLAG_TIMEINFO,
			"field0: pts %d, pts64 %lld, w %d, h %d, dur %d\n",
			vf->pts, vf->pts_us64, vf->width, vf->height, vf->duration);

		if (vdec_stream_based(vdec) && (!vdec->vbuf.use_ptsserv)) {
			vf->pts_us64 =
				(((u64)vf->duration << 32) &
				0xffffffff00000000) | pic->offset;
			vf->pts = 0;
		}
		if (!error_frame_output(hw, pic)) {
			hw->drop_frame_count++;
			v4l2_ctx->decoder_status_info.decoder_error_count++;
			vdec_v4l_post_error_event(v4l2_ctx, DECODER_WARNING_DATA_ERROR);
			if (pic->pic_type == I_PICTURE) {
				hw->i_lost_frames++;
			} else if (pic->pic_type == P_PICTURE) {
				hw->p_lost_frames++;
			} else if (pic->pic_type == B_PICTURE) {
				hw->b_lost_frames++;
			}

			pic->dropped_mark = true;
			vmpeg_vf_put(vf, vdec);
			spin_lock_irqsave(&hw->lock, flags);
			kfifo_put(&hw->newframe_q,
				(const struct vframe_s *)vf);
			spin_unlock_irqrestore(&hw->lock, flags);
			return 0;
		} else {
			vdec_vframe_ready(vdec, vf);
			kfifo_put(&hw->display_q, (const struct vframe_s *)vf);
			ATRACE_COUNTER(hw->pts_name, vf->timestamp);
			hw->frame_num++;
			if (pic->pic_type == I_PICTURE) {
				hw->i_decoded_frames++;
			} else if (pic->pic_type == P_PICTURE) {
				hw->p_decoded_frames++;
			} else if (pic->pic_type == B_PICTURE) {
				hw->b_decoded_frames++;
			}
			if (without_display_mode == 0) {
				if (v4l2_ctx->is_stream_off  && !(v4l2_ctx->enable_di_post  &&
					pic->pic_info & INTERLACE_FLAG)) {
					vmpeg_vf_put(vmpeg_vf_get(vdec), vdec);
				} else {
					if (v4l2_ctx->enable_di_post)
						v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
							aml_buf, vf);
					set_meta_data_to_vf(vf, UVM_META_DATA_VF_BASE_INFOS, v4l2_ctx);
					aml_buf_set_vframe(aml_buf, vf);
					aml_buf_done(&v4l2_ctx->bm, aml_buf, BUF_USER_DEC);
				}
			} else
				vmpeg_vf_put(vmpeg_vf_get(vdec), vdec);
		}

		if (kfifo_get(&hw->newframe_q, &vf) == 0) {
			mmpeg4_debug_err(hw, 0,
				"error, no available buf.\n");
			hw->dec_result = DEC_RESULT_ERROR;
			return -1;
		}

		vf->v4l_mem_handle
			= hw->pic[index].v4l_ref_buf_addr;
		vf->src_fmt.dv_id = v4l2_ctx->dv_id;
		vf->decoder_instid = v4l2_ctx->id;
		mmpeg4_debug_print(hw, PRINT_FLAG_V4L_DETAIL,
			"[%d] %s(), v4l mem handle: 0x%lx\n",
			((struct aml_vcodec_ctx *)(hw->v4l2_ctx))->id,
			__func__, vf->v4l_mem_handle);

		vf->index = pic->index;
		vf->width = pic->width;
		vf->height = pic->height;
		vf->bufWidth = 1920;
		vf->flag = 0;
		vf->orientation = hw->vmpeg4_rotation;
		vf->pts = 0;
		vf->pts_us64 = 0;
		vf->timestamp = pic->timestamp;
		if (v4l2_ctx->second_field_pts_mode) {
			vf->timestamp = 0;
		}

		vf->duration = vf_dur ? vf_dur : pic->duration;
		if (vf->duration >= 1600 * 2)
			vf->duration = vf->duration >> 1;
		vf->duration_pulldown = 0;
		vf->type = (pic->pic_info & TOP_FIELD_FIRST_FLAG) ?
			VIDTYPE_INTERLACE_BOTTOM : VIDTYPE_INTERLACE_TOP;
#ifdef NV21
		vf->type |= nv_order;
#endif
		set_frame_info(hw, vf, pic->index);

		hw->vfbuf_use[pic->index]++;
		mmpeg4_debug_print(hw, PRINT_FLAG_TIMEINFO,
			"filed1: pts %d, pts64 %lld, w %d, h %d, dur: %d\n",
			vf->pts, vf->pts_us64, vf->width, vf->height, vf->duration);

		if (vdec_stream_based(vdec) && (!vdec->vbuf.use_ptsserv)) {
			vf->pts_us64 = (u64)-1;
			vf->pts = 0;
		}
		if (!error_frame_output(hw, pic)) {
			hw->drop_frame_count++;
			v4l2_ctx->decoder_status_info.decoder_error_count++;
			vdec_v4l_post_error_event(v4l2_ctx, DECODER_WARNING_DATA_ERROR);
			if (pic->pic_type == I_PICTURE) {
				hw->i_lost_frames++;
			} else if (pic->pic_type == P_PICTURE) {
				hw->p_lost_frames++;
			} else if (pic->pic_type == B_PICTURE) {
				hw->b_lost_frames++;
			}
			pic->dropped_mark = true;
			vmpeg_vf_put(vf, vdec);
			spin_lock_irqsave(&hw->lock, flags);
			kfifo_put(&hw->newframe_q,
				(const struct vframe_s *)vf);
			spin_unlock_irqrestore(&hw->lock, flags);
		} else {
			decoder_do_frame_check(vdec, vf);
			vdec_vframe_ready(vdec, vf);
			kfifo_put(&hw->display_q,
				(const struct vframe_s *)vf);
			ATRACE_COUNTER(hw->pts_name, vf->timestamp);
			vdec->vdec_fps_detec(vdec->id);
			hw->frame_num++;
			if (pic->pic_type == I_PICTURE) {
				hw->i_decoded_frames++;
			} else if (pic->pic_type == P_PICTURE) {
				hw->p_decoded_frames++;
			} else if (pic->pic_type == B_PICTURE) {
				hw->b_decoded_frames++;
			}
			if (without_display_mode == 0) {
				if (v4l2_ctx->is_stream_off  && !(v4l2_ctx->enable_di_post  &&
					pic->pic_info & INTERLACE_FLAG)) {
					vmpeg_vf_put(vmpeg_vf_get(vdec), vdec);
				} else {
					if (sub0_buf)
						aml_buf = sub0_buf;
					if (v4l2_ctx->enable_di_post)
						v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
							aml_buf, vf);
					set_meta_data_to_vf(vf, UVM_META_DATA_VF_BASE_INFOS, v4l2_ctx);
					aml_buf_set_vframe(aml_buf, vf);
					aml_buf_done(&v4l2_ctx->bm, aml_buf, BUF_USER_DEC);
				}
			} else
				vmpeg_vf_put(vmpeg_vf_get(vdec), vdec);
		}
	} else {
		/* progressive */
		if (kfifo_get(&hw->newframe_q, &vf) == 0) {
			mmpeg4_debug_err(hw, 0,
				"error, no available buf\n");
			hw->dec_result = DEC_RESULT_ERROR;
			return -1;
		}

		vf->v4l_mem_handle
			= hw->pic[index].v4l_ref_buf_addr;
		aml_buf = (struct aml_buf *)vf->v4l_mem_handle;
		vf->src_fmt.dv_id = v4l2_ctx->dv_id;
		vf->decoder_instid = v4l2_ctx->id;
		mmpeg4_debug_print(hw, PRINT_FLAG_V4L_DETAIL,
			"[%d] %s(), v4l mem handle: 0x%lx\n",
			((struct aml_vcodec_ctx *)(hw->v4l2_ctx))->id,
			__func__, vf->v4l_mem_handle);

		vf->index = index;
		vf->width = hw->frame_width;
		vf->height = hw->frame_height;
		vf->bufWidth = 1920;
		vf->flag = 0;
		vf->orientation = hw->vmpeg4_rotation;
		vf->pts = pic->pts;
		vf->pts_us64 = pic->pts64;
		vf->timestamp = pic->timestamp;
		vf->duration = vf_dur ? vf_dur : pic->duration;
		vf->duration_pulldown = pic->repeat_cnt *
			pic->duration;
#ifdef NV21
		vf->type = VIDTYPE_PROGRESSIVE |
			VIDTYPE_VIU_FIELD | nv_order;
#else
		vf->type = VIDTYPE_PROGRESSIVE |
			VIDTYPE_VIU_FIELD;
#endif
		set_frame_info(hw, vf, index);

		hw->vfbuf_use[index]++;
		mmpeg4_debug_print(hw, PRINT_FLAG_TIMEINFO,
			"prog: pts %d, pts64 %lld, w %d, h %d, dur %d\n",
			vf->pts, vf->pts_us64, vf->width, vf->height, vf->duration);

		if (vdec_stream_based(vdec) && (!vdec->vbuf.use_ptsserv)) {
			vf->pts_us64 =
				(((u64)vf->duration << 32) &
				0xffffffff00000000) | pic->offset;
			vf->pts = 0;
		}
		if (!error_frame_output(hw, pic)) {
			hw->drop_frame_count++;
			if (pic->pic_type == I_PICTURE) {
				hw->i_lost_frames++;
			} else if (pic->pic_type == P_PICTURE) {
				hw->p_lost_frames++;
			} else if (pic->pic_type == B_PICTURE) {
				hw->b_lost_frames++;
			}
			pic->dropped_mark = true;
			vmpeg_vf_put(vf, vdec);
			spin_lock_irqsave(&hw->lock, flags);
			kfifo_put(&hw->newframe_q,
				(const struct vframe_s *)vf);
			spin_unlock_irqrestore(&hw->lock, flags);
		} else {
			struct vdec_info vinfo;

			decoder_do_frame_check(vdec, vf);
			vdec_vframe_ready(vdec, vf);
			if (v4l2_ctx->enable_di_post)
				v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
					aml_buf, vf);
			aml_buf_set_vframe(aml_buf, vf);
			kfifo_put(&hw->display_q, (const struct vframe_s *)vf);
			ATRACE_COUNTER(hw->pts_name, vf->timestamp);
			ATRACE_COUNTER(hw->new_q_name, kfifo_len(&hw->newframe_q));
			ATRACE_COUNTER(hw->disp_q_name, kfifo_len(&hw->display_q));
			vdec->vdec_fps_detec(vdec->id);
			hw->frame_num++;
			if (pic->pic_type == I_PICTURE) {
				hw->i_decoded_frames++;
			} else if (pic->pic_type == P_PICTURE) {
				hw->p_decoded_frames++;
			} else if (pic->pic_type == B_PICTURE) {
				hw->b_decoded_frames++;
			}
			vdec->dec_status(vdec, &vinfo);
			vdec_fill_vdec_frame(vdec, NULL,
				&vinfo, vf, pic->hw_decode_time);
			v4l_mpeg4_update_frame_info(hw, vf, pic);
			if (without_display_mode == 0) {
				if (v4l2_ctx->is_stream_off) {
					vmpeg_vf_put(vmpeg_vf_get(vdec), vdec);
				} else {
					set_meta_data_to_vf(vf, UVM_META_DATA_VF_BASE_INFOS, v4l2_ctx);
					vdec_tracing(&v4l2_ctx->vtr, VTRACE_DEC_PIC_0, aml_buf->index);
					aml_buf_done(&v4l2_ctx->bm, aml_buf, BUF_USER_DEC);
				}
			} else
				vmpeg_vf_put(vmpeg_vf_get(vdec), vdec);
		}

	}
	return 0;
}

static void vmpeg4_prepare_input(struct vdec_mpeg4_hw_s *hw)
{
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct vdec_input_s *input = &vdec->input;
	struct vframe_block_list_s *block = NULL;
	struct vframe_chunk_s *chunk = hw->chunk;
	int dummy;

	if (chunk == NULL)
		return;

	if (is_support_scatter_input())
		scatter_input_set_enable(vdec->is_scatter_input_mode);

	/* full reset to HW input */
	WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

	/* reset VLD fifo for all vdec */
	WRITE_VREG(DOS_SW_RESET0, (1<<5) | (1<<4) | (1<<3));
	WRITE_VREG(DOS_SW_RESET0, 0);

	WRITE_VREG(POWER_CTL_VLD, 1 << 4);

	/*
	 *setup HW decoder input buffer (VLD context)
	 * based on input->type and input->target
	 */
	if (input_frame_based(input)) {
		if (vdec->is_scatter_input_mode) {
			struct scatter_map_update_params param = {0};
			param.pack = chunk->scatter_input_data_package;
			param.offset = hw->chunk_offset;
			dummy = vdec->scatter_input_ctx->map_ops->scatter_input_write_data_to_device(vdec->scatter_input_ctx, &param);
			WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
			WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);
			WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
			WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
			SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
			SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

			SCATTER_SET_WP(HEVC_SCATTER_CONTROL, dummy);
			SET_VREG_MASK(HEVC_PARSER_INT_STATUS, 1 << 8); //disable map empty

			WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 3);
			WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);

			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL,
				(0x1 << 16) | (1<<10));
		} else {
			block = chunk->block;

			WRITE_VREG(VLD_MEM_VIFIFO_START_PTR, block->start);
			WRITE_VREG(VLD_MEM_VIFIFO_END_PTR, block->start +
					block->size - 8);
			WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
					round_down(block->start + hw->chunk_offset,
						VDEC_FIFO_ALIGN));

			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

			/* set to manual mode */
			WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
			WRITE_VREG(VLD_MEM_VIFIFO_RP,
					round_down(block->start + hw->chunk_offset,
						VDEC_FIFO_ALIGN));
			dummy = hw->chunk_offset + hw->chunk_size +
				VLD_PADDING_SIZE;
			if (dummy >= block->size)
				dummy -= block->size;
			WRITE_VREG(VLD_MEM_VIFIFO_WP,
				round_down(block->start + dummy,
					VDEC_FIFO_ALIGN));

			WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 3);
			WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);

			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL,
				(0x11 << 16) | (1<<10) | (7<<3));
		}
	}
}

static void v4l_vmpeg4_collect_stream_info(struct vdec_s *vdec,
	struct vdec_mpeg4_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	struct dec_stream_info_s *str_info = NULL;
	u32 vos_info = READ_VREG(MP4_VOS_INFO);
	int frame_width = READ_VREG(MP4_PIC_WH)>> 16;
	int frame_height = READ_VREG(MP4_PIC_WH) & 0xffff;
	int interlace = (READ_VREG(MP4_PIC_RATIO) & 0x80000000) >> 31;

	if (ctx == NULL) {
		mmpeg4_debug_err(hw, 0, "param invalid\n");
		return;
	}
	str_info = &ctx->dec_intf.dec_stream;

	snprintf(str_info->vdec_name, sizeof(str_info->vdec_name),
		"%s", DRIVER_NAME);

	str_info->vdec_type = input_frame_based(vdec);
	str_info->dual_core_flag = vdec_dual(vdec);
	str_info->is_secure = vdec_secure(vdec);
	str_info->profile_idc = vos_info >> 4 & 0xf;
	str_info->level_idc = vos_info & 0xf;
	str_info->filed_flag = interlace ? 1 : 0;
	str_info->frame_width = frame_width;
	str_info->frame_height = frame_height;
	str_info->crop_top = 0;
	str_info->crop_bottom = 0;
	str_info->crop_left= 0;
	str_info->crop_right = 0;
	str_info->double_write_mode = 0;
	str_info->ratio_size.dar_height = 0;
	str_info->ratio_size.dar_width = 0;
	str_info->ratio_size.sar_height = 0;
	str_info->ratio_size.sar_width = 0;
	str_info->error_handle_policy = error_proc_policy;
	str_info->bit_depth = 8;
	str_info->dpb_num = DECODE_BUFFER_NUM_DEF;
	str_info->margin_num = hw->dynamic_buf_num_margin;

	str_info->trick_mode = hw->i_only;
	str_info->frame_dur = hw->last_dur;
	if (hw->last_dur != 0)
		str_info->frame_rate = ((96000 * 10 / hw->last_dur) % 10) < 5 ?
				96000 / hw->last_dur : (96000 / hw->last_dur +1);
	else
		str_info->frame_rate = -1;
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_STREAM, NULL);
}

static int vmpeg4_get_ps_info(struct vdec_mpeg4_hw_s *hw, int width, int height, int interlace, struct aml_vdec_ps_infos *ps)
{
	ps->visible_width	= width;
	ps->visible_height	= height;

	ps->coded_width 	= vdec_width_align_force(width, hw->blkmode);
	ps->coded_height 	= ALIGN(height, 64);
	ps->dpb_size 		= hw->buf_num;
	ps->dpb_frames		= DECODE_BUFFER_NUM_DEF;
	ps->dpb_margin		= hw->dynamic_buf_num_margin;
	ps->field       	= interlace ? V4L2_FIELD_INTERLACED : V4L2_FIELD_NONE;

	return 0;
}

static int v4l_res_change(struct vdec_mpeg4_hw_s *hw, int width, int height, int interlace)
{
	struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	int ret = 0;

	if (ctx->param_sets_from_ucode &&
		hw->res_ch_flag == 0) {
		struct aml_vdec_ps_infos ps;

		if ((hw->frame_width != 0 &&
			hw->frame_height != 0) &&
			(hw->frame_width != width ||
			hw->frame_height != height)) {
			mmpeg4_debug_print(hw, 0,
				"v4l_res_change Pic Width/Height Change (%d,%d)=>(%d,%d)\n",
				hw->frame_width, hw->frame_height,
				width,
				height);
			vmpeg4_get_ps_info(hw, width, height, interlace, &ps);
			vdec_v4l_set_ps_infos(ctx, &ps);
			ctx->v4l_resolution_change = 1;
			vdec_v4l_res_ch_event(ctx);
			hw->v4l_params_parsed = false;
			hw->res_ch_flag = 1;
			flush_output(hw);
			vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, __LINE__);
			notify_v4l_eos(hw_to_vdec(hw));
			vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, 0);

			ret = 1;
		}
	}

	return ret;
}

static void check_ref_error(struct vdec_mpeg4_hw_s *hw, int index)
{
	struct pic_info_t *pic = NULL;
	int i = 0;

	pic = &hw->pic[index];

	if (pic->pic_type == B_PICTURE) {
		if ((hw->refs[0] < 0) || (hw->refs[0] >= hw->buf_num) ||
			(hw->refs[1] < 0) || (hw->refs[1] >= hw->buf_num)) {
			pic->error_mark = true;
			mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
				"mmpeg4: ref pic not exist, set cur pic error\n");
			return ;
		}

		for (i = 0; i < 2; i++) {
			if (hw->pic[hw->refs[i]].error_mark) {
				pic->error_mark = true;
				mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
					"mmpeg4: L%d ref error, set index %d error_mark\n", i, index);
				return ;
			}
		}
	}

	if (pic->pic_type == P_PICTURE) {
		if ((hw->refs[1] < 0) || (hw->refs[1] >= hw->buf_num)) {
			pic->error_mark = true;
			mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
				"mmpeg4: ref pic not exist, set cur pic error\n");
			return ;
		}

		if (hw->pic[hw->refs[1]].error_mark) {
			pic->error_mark = true;
			mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
				"mmpeg4: L0 ref error, set index %d error_mark\n", index);
		}
	}
	return ;
}

static void mpeg4_buf_ref_process_for_exception(struct vdec_mpeg4_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	s32 index = hw->cur_idx;
	struct aml_buf *aml_buf;

	if (index < 0) {
		mmpeg4_debug_err(hw, 0,
			"cur_idx is invalid!\n");
		return;
	}

	aml_buf = (struct aml_buf *)hw->pic[index].v4l_ref_buf_addr;
	if (aml_buf == NULL) {
		mmpeg4_debug_err(hw, 0,
			"fb is NULL!\n");
		return;
	}

	mmpeg4_debug_print(hw, PRINT_FLAG_BUFFER_DETAIL,
		"process_for_exception: dma addr(0x%lx)\n",
		hw->pic[index].cma_alloc_addr);

	aml_buf_put_ref(&ctx->bm, aml_buf);
	aml_buf_put_ref(&ctx->bm, aml_buf);

	if (ctx->enable_di_post && hw->report_field == V4L2_FIELD_INTERLACED)
		aml_buf_put_free_dmabuf(&ctx->bm, hw->pic[index].cma_alloc_addr, 0, true);

	hw->vfbuf_use[index] = 0;
	hw->ref_use[index] = 0;
	hw->pic[index].v4l_ref_buf_addr = 0;
	hw->pic[index].cma_alloc_addr = 0;
	hw->cur_idx = INVALID_IDX;
}

static irqreturn_t vmpeg4_isr_thread_handler(struct vdec_s *vdec, int irq)
{
	u32 reg;
	u32 picture_type;
	int index;
	u32 pts, offset = 0;
	u64 pts_us64 = 0;
	u32 frame_size, dec_w, dec_h;
	u32 time_increment_resolution, fixed_vop_rate, vop_time_inc, vos_info;
	u32 repeat_cnt, duration = 3200;
	struct pic_info_t *dec_pic, *disp_pic;
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)(vdec->private);
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *aml_buf;

	if (hw->eos)
		return IRQ_HANDLED;

	if (READ_VREG(MP4_PIC_INFO) == 1) {
		int frame_width = READ_VREG(MP4_PIC_WH)>> 16;
		int frame_height = READ_VREG(MP4_PIC_WH) & 0xffff;
		int interlace = (READ_VREG(MP4_PIC_RATIO) & 0x80000000) >> 31;
		mmpeg4_debug_print(hw, PRINT_FLAG_BUFFER_DETAIL,
			"interlace = %d\n", interlace);

		if (input_frame_based(vdec)) {
			if ((frame_width < 64) || (frame_height < 64) ||
				IS_4K_SIZE(frame_width, frame_height)) {
				mpeg4_buf_ref_process_for_exception(hw);
				if (vdec_frame_based(hw_to_vdec(hw)))
					vdec_v4l_post_error_frame_event(ctx);
				mmpeg4_debug_err(hw, 0, "is_oversize w:%d h:%d\n", frame_width, frame_height);
				hw->dec_result = DEC_RESULT_ERROR_DATA;
				vdec_schedule_work(&hw->work);
				return IRQ_HANDLED;
			}
		}

		if (!v4l_res_change(hw, frame_width, frame_height, interlace)) {
			struct aml_vcodec_ctx *ctx =
				(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
			if (ctx->param_sets_from_ucode && !hw->v4l_params_parsed) {
				struct aml_vdec_ps_infos ps;

				vmpeg4_get_ps_info(hw, frame_width, frame_height, interlace, &ps);
				hw->v4l_params_parsed = true;
				hw->report_field = interlace ? V4L2_FIELD_INTERLACED : V4L2_FIELD_NONE;
				vdec_v4l_set_ps_infos(ctx, &ps);
				ctx->decoder_status_info.frame_height = ps.visible_height;
				ctx->decoder_status_info.frame_width = ps.visible_width;
				v4l_vmpeg4_collect_stream_info(vdec, hw);
				ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_STATISTIC, NULL);
				hw->dec_result = DEC_RESULT_AGAIN;
				vdec_schedule_work(&hw->work);
			} else {
				struct vdec_pic_info pic = { 0 };

				vdec_v4l_get_pic_info(ctx, &pic);
				hw->buf_num = pic.dpb_frames +
					pic.dpb_margin;
				if (hw->buf_num > DECODE_BUFFER_NUM_MAX)
					hw->buf_num = DECODE_BUFFER_NUM_MAX;

				WRITE_VREG(MP4_PIC_INFO, 0);

				hw->res_ch_flag = 0;
			}
		} else {
			hw->dec_result = DEC_RESULT_AGAIN;
			vdec_schedule_work(&hw->work);
		}
		return IRQ_HANDLED;
	}

	if (!hw->v4l_params_parsed) {
		mpeg4_buf_ref_process_for_exception(hw);
		if (vdec_frame_based(hw_to_vdec(hw)))
			vdec_v4l_post_error_frame_event(ctx);
		mmpeg4_debug_print(hw, PRINT_FLAG_V4L_DETAIL,
			"The head was not found, can not to decode\n");
		hw->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&hw->work);
		return IRQ_HANDLED;
	}

	if (READ_VREG(AV_SCRATCH_M) != 0 &&
		(debug_enable & PRINT_FLAG_UCODE_DETAIL)) {
		mmpeg4_debug_print(hw, PRINT_FLAG_UCODE_DETAIL,
		"dbg %x: %x, level %x, wp %x, rp %x, cnt %x, shift cnt %x\n",
			READ_VREG(AV_SCRATCH_M), READ_VREG(AV_SCRATCH_N),
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP),
			READ_VREG(VIFF_BIT_CNT),
			get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_A9 ? READ_VREG(VDEC_SHIFT_COUNT) : 0);
		WRITE_VREG(AV_SCRATCH_M, 0);
		return IRQ_HANDLED;
	}
	reg = READ_VREG(MREG_BUFFEROUT);

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_2, reg);

	time_increment_resolution = READ_VREG(MP4_RATE);
	fixed_vop_rate = time_increment_resolution >> 16;
	time_increment_resolution &= 0xffff;
	if (time_increment_resolution > 0 &&
		fixed_vop_rate == 0)
		hw->sys_mp4_rate = time_increment_resolution;

	if (hw->vmpeg4_amstream_dec_info.rate == 0) {
		if ((fixed_vop_rate != 0) &&
			(time_increment_resolution != 0)) {
			hw->vmpeg4_amstream_dec_info.rate = fixed_vop_rate *
					DURATION_UNIT / time_increment_resolution;
		} else if (time_increment_resolution == 0
			&& hw->sys_mp4_rate > 0)
			time_increment_resolution = hw->sys_mp4_rate;
	}
	mmpeg4_debug_print(hw, PRINT_FLAG_DEC_DETAIL,
		"time_inc_res = %d, fixed_vop_rate = %d, rate = %d reg %d, cnt %x, shift cnt %x\n",
		time_increment_resolution, fixed_vop_rate,
		hw->vmpeg4_amstream_dec_info.rate, reg,
		READ_VREG(VIFF_BIT_CNT),
		get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_A9 ? READ_VREG(VDEC_SHIFT_COUNT) : 0);

	if (reg & MPEG4_UNSUPPORT_FORMAT_FLAG) {
		mmpeg4_debug_print(hw, PRINT_FLAG_ERROR, "Unsupport format\n");
		hw->unsupport_format = 1;
		hw->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&hw->work);
		vdec_v4l_post_error_event(hw->v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
		return IRQ_HANDLED;
	}

	if (reg == 2) {
		/* timeout when decoding next frame */

		/* for frame based case, insufficient result may happen
		 * at the beginning when only VOL head is available save
		 * HW context also, such as for the QTable from VCOP register
		 */
		mmpeg4_debug_print(hw, PRINT_FLAG_VLD_DETAIL,
			"%s, level %x, wp %x, rp %x, cnt %x vfifo_ctrl %x\n",
			__func__,
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP),
			READ_VREG(VIFF_BIT_CNT),
			READ_VREG(VLD_MEM_VIFIFO_CONTROL));

		mpeg4_buf_ref_process_for_exception(hw);

		if (vdec_frame_based(vdec)) {
			vdec_v4l_post_error_frame_event(ctx);
			vmpeg4_save_hw_context(hw);
			hw->dec_result = DEC_RESULT_DONE;
			vdec_schedule_work(&hw->work);
		} else {
			hw->dec_result = DEC_RESULT_AGAIN;
			vdec_schedule_work(&hw->work);
		}
		return IRQ_HANDLED;
	} else {
		vdec_profile(vdec, VDEC_PROFILE_DECODER_PIC_END, CORE_MASK_VDEC_1);
		vdec_profile(vdec, VDEC_PROFILE_DECODED_FRAME, CORE_MASK_VDEC_1);
		picture_type = (reg >> 3) & 7;
		repeat_cnt = READ_VREG(MP4_NOT_CODED_CNT);
		vop_time_inc = READ_VREG(MP4_VOP_TIME_INC);
		vos_info = READ_VREG(MP4_VOS_INFO);
		if ((vos_info & 0xff) &&
			(((vos_info >> 4) & 0xf) != hw->profile_idc ||
			(vos_info & 0xf) != hw->level_idc)) {
			hw->profile_idc = vos_info >> 4 & 0xf;
			hw->level_idc = vos_info & 0xf;
			vdec_set_profile_level(vdec, hw->profile_idc, hw->level_idc);
			mmpeg4_debug_print(hw, PRINT_FLAG_DEC_DETAIL,
				"profile_idc: %d  level_idc: %d\n",
				hw->profile_idc, hw->level_idc);
		}

		if (hw->chunk)
			hw->curr_pic_offset += hw->chunk->size;
		else
			hw->curr_pic_offset = READ_VREG(MP4_OFFSET_REG);

		hw->gvs.frame_dur = hw->frame_dur;
		vdec_count_info(&hw->gvs, 0, hw->curr_pic_offset);
		hw->bit_rate = hw->gvs.bit_rate;

		index = spec_to_index(hw, READ_VREG(REC_CANVAS_ADDR));
		if (index < 0) {
			mmpeg4_debug_print(hw, 0,
				"invalid buffer index %d. rec = %x\n",
				index, READ_VREG(REC_CANVAS_ADDR));
			mpeg4_buf_ref_process_for_exception(hw);
			if (vdec_frame_based(hw_to_vdec(hw)))
				vdec_v4l_post_error_frame_event(ctx);
			hw->dec_result = DEC_RESULT_ERROR;
			vdec_schedule_work(&hw->work);
			return IRQ_HANDLED;
		}

		aml_buf = (struct aml_buf *)hw->pic[index].v4l_ref_buf_addr;
		if ((ctx->vpp_is_need || ctx->enable_di_post || ctx->ge2d_is_need) &&
			hw->report_field == V4L2_FIELD_INTERLACED)
			aml_buf_get_ref(&ctx->bm, aml_buf);

		hw->dec_result = DEC_RESULT_DONE;
		dec_pic = &hw->pic[index];
		if (vdec->mvfrm) {
			dec_pic->frame_size = vdec->mvfrm->frame_size;
			dec_pic->hw_decode_time =
			local_clock() - vdec->mvfrm->hw_decode_start;
		}
		dec_pic->pts_valid = false;
		dec_pic->pts = 0;
		dec_pic->pts64 = 0;
		dec_pic->timestamp = 0;
		dec_pic->error_mark = 0;
		dec_pic->dropped_mark = 0;
		mmpeg4_debug_print(hw, PRINT_FLAG_BUFFER_DETAIL,
			"new pic: index=%d, used=%d, repeat=%d, time_inc=%d\n",
			index, hw->vfbuf_use[index], repeat_cnt, vop_time_inc);

		dec_w = READ_VREG(MP4_PIC_WH)>> 16;
		dec_h = READ_VREG(MP4_PIC_WH) & 0xffff;
		if (dec_w != 0) {
			hw->frame_width = dec_w;
			dec_pic->width = dec_w;
		}
		if (dec_h != 0) {
			hw->frame_height = dec_h;
			dec_pic->height = dec_h;
		}

		if ((dec_w == 0) || (dec_h == 0)) {
			dec_pic->error_mark = true;
			mmpeg4_debug_print(hw, 0,
				"warn:dec w(%d) or h(%d) is zero\n", dec_w, dec_h);
		}

		if (hw->metadata_config_flag & THUMBNAIL_MODE_FLAG) {
			int dec_res_available = -1;
			dec_res_available = check_dec_res_available(vdec, hw->chunk->size, dec_w, dec_h);
			if (dec_res_available != true) {
				mmpeg4_debug_print(hw, 0, "i_oversize, post unsupport\n");
				vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_UNSUPPORT);
				hw->dec_result = DEC_RESULT_DONE;
				vdec_schedule_work(&hw->work);
				return IRQ_HANDLED;
			}
		}

		hw->res_ch_flag = 0;

		if (hw->vmpeg4_amstream_dec_info.rate == 0) {
			if (vop_time_inc < hw->last_vop_time_inc) {
				duration = vop_time_inc +
					time_increment_resolution -
					hw->last_vop_time_inc;
			} else {
				duration = vop_time_inc -
					hw->last_vop_time_inc;
			}

			if (duration == hw->last_duration) {
				hw->rate_detect++;
				if ((hw->rate_detect >= RATE_DETECT_COUNT) &&
					(time_increment_resolution != 0)) {
					hw->vmpeg4_amstream_dec_info.rate =
						duration * DURATION_UNIT /
						time_increment_resolution;
					duration =
						hw->vmpeg4_amstream_dec_info.rate;
				}
			} else {
				hw->rate_detect = 0;
				hw->last_duration = duration;
			}
			if (MPEG4_VALID_DUR(duration)) {
				mmpeg4_debug_print(hw, PRINT_FLAG_TIMEINFO,
					"warn: duration %x, set 0\n", duration);
				duration = 0;
			}
		} else {
			duration = hw->vmpeg4_amstream_dec_info.rate;
		}

		/* frame mode with unstable pts */
		if (hw->unstable_pts && hw->chunk) {
			dec_pic->pts_valid = hw->chunk->pts_valid;
			dec_pic->pts = hw->chunk->pts;
			dec_pic->pts64 = hw->chunk->pts64;
			dec_pic->timestamp = hw->chunk->timestamp;
			if ((B_PICTURE == picture_type) ||
				(hw->last_dec_pts == dec_pic->pts))
				dec_pic->pts_valid = 0;

			hw->last_dec_pts = dec_pic->pts;
		} else if ((I_PICTURE == picture_type) ||
			(P_PICTURE == picture_type)) {
			offset = READ_VREG(MP4_OFFSET_REG);
			if (hw->chunk) {
				dec_pic->pts_valid = hw->chunk->pts_valid;
				dec_pic->pts = hw->chunk->pts;
				dec_pic->pts64 = hw->chunk->pts64;
				dec_pic->timestamp = hw->chunk->timestamp;
			} else {
				dec_pic->offset = offset;
				if ((vdec->vbuf.no_parser == 0) || (vdec->vbuf.use_ptsserv)) {
					if (pts_lookup_offset_us64(PTS_TYPE_VIDEO, offset,
						&pts, &frame_size, 3000, &pts_us64) == 0) {
						dec_pic->pts_valid = true;
						dec_pic->pts = pts;
						dec_pic->pts64 = pts_us64;
						hw->pts_hit++;
					} else {
						dec_pic->pts_valid = false;
						hw->pts_missed++;
					}
				}
			}
			mmpeg4_debug_print(hw, PRINT_FLAG_TIMEINFO,
				"%c, offset=0x%x, pts=0x%x(%d), index=%d, used=%d\n",
				GET_PIC_TYPE(picture_type), offset, dec_pic->pts,
				dec_pic->pts_valid, index, hw->vfbuf_use[index]);
		} else if (B_PICTURE == picture_type) {
			if (hw->chunk) {
				dec_pic->pts_valid = hw->chunk->pts_valid;
				dec_pic->pts = hw->chunk->pts;
				dec_pic->pts64 = hw->chunk->pts64;
				dec_pic->timestamp = hw->chunk->timestamp;
			}
		}

		dec_pic->index = index;
		dec_pic->pic_info = reg;
		dec_pic->pic_type = picture_type;
		dec_pic->duration = duration;
		hw->vfbuf_use[index] = 0;
		hw->ref_use[index] = 0;
		mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
			"mmpeg4: pic_num: %d, index %d, type %c, pts %x\n",
			hw->frame_num, index,
			GET_PIC_TYPE(picture_type),
			dec_pic->pts);

		check_ref_error(hw, index);

		/* buffer management */
		if ((picture_type == I_PICTURE) ||
			(picture_type == P_PICTURE)) {
			index = update_ref(hw, index);
		} else {
			/* drop B frame or disp immediately.
			 * depend on if there are two ref frames
			 */
			if (hw->refs[1] == -1) {
				mpeg4_buf_ref_process_for_exception(hw);
				if (vdec_frame_based(hw_to_vdec(hw)))
					vdec_v4l_post_error_frame_event(ctx);
				index = -1;
			}
		}

		mpeg4_recycle_frame_buffer(hw);
		vmpeg4_save_hw_context(hw);
		if (index < 0) {
			vdec_schedule_work(&hw->work);
			return IRQ_HANDLED;
		}
		disp_pic = &hw->pic[index];
		if ((hw->first_i_frame_ready == 0) &&
			(I_PICTURE == disp_pic->pic_type))
			hw->first_i_frame_ready = 1;

		mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
			"disp: index=%d, pts=%x(%d), used=%d, picout=%c(dec=%c)\n",
			index, disp_pic->pts, disp_pic->pts_valid,
			hw->vfbuf_use[index],
			GET_PIC_TYPE(disp_pic->pic_type),
			GET_PIC_TYPE(picture_type));

		if (disp_pic->pts_valid) {
			hw->last_anch_pts = disp_pic->pts;
			hw->last_anch_pts_us64 = disp_pic->pts64;
			hw->frame_num_since_last_anch = 0;
			hw->vop_time_inc_since_last_anch = 0;
		} else if (vdec_stream_based(vdec)) {
			disp_pic->pts = hw->last_anch_pts;
			disp_pic->pts64 = hw->last_anch_pts_us64;

			if ((time_increment_resolution != 0) &&
				(fixed_vop_rate == 0) &&
				(hw->vmpeg4_amstream_dec_info.rate == 0)) {
				/* variable PTS rate */
				/*bug on variable pts calc,
				 *do as dixed vop first if we
				 *have rate setting before.
				 */
				if (vop_time_inc > hw->last_vop_time_inc) {
					duration = vop_time_inc -
						hw->last_vop_time_inc;
				} else {
					duration = vop_time_inc +
						time_increment_resolution -
						hw->last_vop_time_inc;
				}

				hw->vop_time_inc_since_last_anch += duration;

				disp_pic->pts += hw->vop_time_inc_since_last_anch *
					PTS_UNIT / time_increment_resolution;
				disp_pic->pts64 += (hw->vop_time_inc_since_last_anch *
					PTS_UNIT / time_increment_resolution) *
					100 / 9;

				if (hw->vop_time_inc_since_last_anch >
					(1 << 14)) {
					/* avoid overflow */
					hw->last_anch_pts = disp_pic->pts;
					hw->last_anch_pts_us64 = disp_pic->pts64;
					hw->vop_time_inc_since_last_anch = 0;
				}
			} else {
				/* fixed VOP rate */
				hw->frame_num_since_last_anch++;
				disp_pic->pts += DUR2PTS(hw->frame_num_since_last_anch *
					hw->vmpeg4_amstream_dec_info.rate);
				disp_pic->pts64 += DUR2PTS(
					hw->frame_num_since_last_anch *
					hw->vmpeg4_amstream_dec_info.rate) * 100 / 9;

				if (hw->frame_num_since_last_anch > (1 << 15)) {
					/* avoid overflow */
					hw->last_anch_pts = disp_pic->pts;
					hw->last_anch_pts_us64 = disp_pic->pts64;
					hw->frame_num_since_last_anch = 0;
				}
			}
		} else if (hw->unstable_pts && hw->chunk &&
			MPEG4_VALID_DUR(duration)) {
			/* invalid pts calc */
			hw->frame_num_since_last_anch = hw->chunk_frame_count;
			disp_pic->pts = hw->last_anch_pts +
				DUR2PTS(hw->frame_num_since_last_anch *
				duration);
			disp_pic->pts64 = hw->last_anch_pts_us64 +
				DUR2PTS(hw->frame_num_since_last_anch *
				duration) * 100 / 9;

			if (hw->frame_num_since_last_anch > (1 << 15)) {
				/* avoid overflow */
				hw->last_anch_pts = disp_pic->pts;
				hw->last_anch_pts_us64 = disp_pic->pts64;
				hw->frame_num_since_last_anch = 0;
			} else
				disp_pic->pts_valid = 1;
		}

		if (vdec_frame_based(vdec) &&
			(hw->unstable_pts) &&
			MPEG4_VALID_DUR(duration)) {

			u32 threshold = DUR2PTS(duration) >> 3;

			if (disp_pic->pts <= (hw->last_pts + threshold)) {
				disp_pic->pts = hw->last_pts + DUR2PTS(duration);
				disp_pic->pts64 = hw->last_pts64 +
					(DUR2PTS(duration)*100/9);
			}
			if (!disp_pic->pts_valid) {
				disp_pic->pts = 0;
				disp_pic->pts64 = 0;
				disp_pic->timestamp = 0;
			}
		}
		mmpeg4_debug_print(hw, PRINT_FLAG_TIMEINFO,
			"disp: pic_type %c, pts %d(%lld), diff %d, cnt %d, disp_pic->timestamp %llu\n",
			GET_PIC_TYPE(disp_pic->pic_type),
			disp_pic->pts,
			disp_pic->pts64,
			disp_pic->pts - hw->last_pts,
			hw->chunk_frame_count,
			disp_pic->timestamp);
		hw->last_pts = disp_pic->pts;
		hw->last_pts64 = disp_pic->pts64;
		hw->frame_dur = duration;
		disp_pic->duration = duration;
		disp_pic->repeat_cnt = repeat_cnt;

		prepare_display_buf(hw, disp_pic);

		hw->total_frame += repeat_cnt + 1;
		hw->last_vop_time_inc = vop_time_inc;

		if (vdec_frame_based(vdec) &&
			(frmbase_cont_bitlevel != 0) &&
			(hw->first_i_frame_ready)) {
			u32 consume_byte, res_byte, bitcnt;

			bitcnt = READ_VREG(VIFF_BIT_CNT);
			res_byte = ((ALIGN(bitcnt, 8)) >> 3) + 4; //4: next start code

			if (hw->chunk_size > res_byte) {
				if (bitcnt > frmbase_cont_bitlevel) {
					consume_byte = hw->chunk_size - res_byte;

					mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
						"%s, size %d, consume %d, res %d\n", __func__,
						hw->chunk_size, consume_byte, res_byte);

					if (consume_byte > VDEC_FIFO_ALIGN) {
						consume_byte -= VDEC_FIFO_ALIGN;
						res_byte += VDEC_FIFO_ALIGN;
					}
					hw->chunk_offset += consume_byte;
					hw->chunk_size = res_byte;
					hw->dec_result = DEC_RESULT_UNFINISH;
					hw->chunk_frame_count++;
					hw->unstable_pts = 1;
				} else {
					hw->chunk_size = 0;
					hw->chunk_offset = 0;
				}
			} else {
				mmpeg4_debug_print(hw, PRINT_FLAG_ERROR,
					"error: bitbyte %d  hw->chunk_size %d\n", res_byte, hw->chunk_size);
				hw->chunk_size = 0;
				hw->chunk_offset = 0;
			}
		}
		vdec_schedule_work(&hw->work);
	}
	mmpeg4_debug_print(hw, PRINT_FRAME_NUM,
		"%s: frame num:%d\n", __func__, hw->frame_num);

	return IRQ_HANDLED;
}

static irqreturn_t vmpeg4_isr_thread_fn(struct vdec_s *vdec, int irq)
{
	irqreturn_t ret;
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)(vdec->private);

	ret = vmpeg4_isr_thread_handler(vdec, irq);

	hw->process_busy = false;

	return ret;
}

static irqreturn_t vmpeg4_isr(struct vdec_s *vdec, int irq)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)(vdec->private);
	ulong flags;

	flags = mpeg4_timeout_lock(hw);
	WRITE_VREG(ASSIST_MBOX1_CLR_REG, 1);
	reset_process_time(hw);
	if (hw->timeout_flag) {
		mpeg4_timeout_unlock(hw, flags);
		return IRQ_HANDLED;
	}
	mpeg4_timeout_unlock(hw, flags);

	if (hw->eos)
		return IRQ_HANDLED;

	if (hw->process_busy) {
		mmpeg4_debug_err(hw, 0, "%s process busy\n", __func__);
		return IRQ_HANDLED;
	}
	hw->process_busy = true;

	return IRQ_WAKE_THREAD;
}

static void flush_output(struct vdec_mpeg4_hw_s * hw)
{
	struct pic_info_t *pic;

	if (hw->refs[1] != -1 &&
		hw->ref_use[hw->refs[1]] > 0) {
		pic = &hw->pic[hw->refs[1]];
		prepare_display_buf(hw, pic);
	}
}

static bool is_available_buffer(struct vdec_mpeg4_hw_s *hw);

static int notify_v4l_eos(struct vdec_s *vdec)
{
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vframe_s *vf = &hw->vframe_dummy;
	struct aml_buf *aml_buf = NULL;
	int index = INVALID_IDX;
	ulong expires;

	expires = jiffies + msecs_to_jiffies(2000);
	while (!is_available_buffer(hw)) {
		if (ctx->is_stream_off) {
			pr_info("The capture is streamoff, no longer need eos.\n");
			return 0;
		}
		if (time_after(jiffies, expires)) {
			mmpeg4_debug_err(hw, 0,
				"[%d] MPEG4 isn't enough buff for notify eos.\n", ctx->id);
			return 0;
		}
		usleep_range(500, 1000);
	}

	index = find_free_buffer(hw);
	if (INVALID_IDX == index) {
		mmpeg4_debug_err(hw, 0,
			"[%d] MPEG4 EOS get free buff fail.\n", ctx->id);
		return 0;
	}

	aml_buf = (struct aml_buf *)
		hw->pic[index].v4l_ref_buf_addr;

	vf->type		|= VIDTYPE_V4L_EOS;
	vf->timestamp		= ULLONG_MAX;
	vf->v4l_mem_handle	= (ulong)aml_buf;
	vf->flag		= VFRAME_FLAG_EMPTY_FRAME_V4L;

	vdec_vframe_ready(vdec, vf);
	aml_buf_set_vframe(aml_buf, vf);
	kfifo_put(&hw->display_q, (const struct vframe_s *)vf);

	vdec_tracing(&ctx->vtr, VTRACE_DEC_PIC_0, aml_buf->index);
	aml_buf_done(&ctx->bm, aml_buf, BUF_USER_DEC);
	ATRACE_COUNTER(hw->pts_name, vf->timestamp);

	hw->eos = true;

	mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
		"[%d] mpeg4 EOS notify.\n", ctx->id);

	return 0;
}

static int check_dirty_data(struct vdec_s *vdec)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)(vdec->private);
	u32 wp, rp, level;

	rp = STBUF_READ(&vdec->vbuf, get_rp);
	wp = STBUF_READ(&vdec->vbuf, get_wp);

	if (wp > rp)
		level = wp - rp;
	else
		level = wp + vdec->input.size - rp ;

	if (level > (vdec->input.size / 2))
		hw->dec_again_cnt++;

	if (hw->dec_again_cnt > dirty_again_threshold) {
		mmpeg4_debug_print(hw, 0, "mpeg4 rp skip to 0x%x\n", rp);
		hw->dec_again_cnt = 0;
		return 1;
	}
	return 0;
}

static void vmpeg4_work(struct work_struct *work)
{
	struct vdec_mpeg4_hw_s *hw =
		container_of(work, struct vdec_mpeg4_hw_s, work);
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	if (hw->dec_result == DEC_RESULT_AGAIN) {
		vdec_profile(vdec, VDEC_PROFILE_EVENT_AGAIN, CORE_MASK_VDEC_1);
	}

	/* finished decoding one frame or error,
	 * notify vdec core to switch context
	 */
	mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
		"vmpeg4_work: result=%d,status=%d\n",
		hw->dec_result, hw_to_vdec(hw)->next_status);

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_3, hw->dec_result);

	if (hw->dec_result == DEC_RESULT_UNFINISH) {
		if (!hw->ctx_valid)
			hw->ctx_valid = 1;

	} else if (hw->dec_result == DEC_RESULT_DONE) {
		if (!hw->ctx_valid)
			hw->ctx_valid = 1;
		ctx->decoder_status_info.decoder_count++;

		if (hw->timeout) {
			mpeg4_buf_ref_process_for_exception(hw);
			if (vdec_frame_based(vdec))
				vdec_v4l_post_error_frame_event(ctx);
			hw->timeout = false;
		}
		if (vdec->input.swap_valid)
			hw->dec_again_cnt = 0;

		vdec_vframe_dirty(vdec, hw->chunk);
		hw->chunk = NULL;
	} else if (hw->dec_result == DEC_RESULT_AGAIN
		&& (vdec->next_status != VDEC_STATUS_DISCONNECTED)) {
		/*
			stream base: stream buf empty or timeout
			frame base: vdec_prepare_input fail
		*/
		if (!vdec_has_more_input(vdec)) {
			hw->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&hw->work);
			return;
		}

		if ((vdec_stream_based(vdec)) &&
			(error_proc_policy & 0x1) &&
			check_dirty_data(vdec)) {
			hw->dec_result = DEC_RESULT_DONE;
			vdec_schedule_work(&hw->work);
			return;
		}
	} else if (hw->dec_result == DEC_RESULT_FORCE_EXIT) {
		mmpeg4_debug_print(hw, PRINT_FLAG_ERROR,
			"%s: force exit\n", __func__);
		if (hw->stat & STAT_ISR_REG) {
			amvdec_stop();
			vdec_free_irq(VDEC_IRQ_1, (void *)hw);
			hw->stat &= ~STAT_ISR_REG;
		}
	} else if (hw->dec_result == DEC_RESULT_EOS) {
		if (hw->stat & STAT_VDEC_RUN) {
			amvdec_stop();
			hw->stat &= ~STAT_VDEC_RUN;
		}
		vdec_vframe_dirty(vdec, hw->chunk);
		hw->chunk = NULL;
		vdec_clean_input(vdec);
		flush_output(hw);
		vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, __LINE__);
		notify_v4l_eos(vdec);
		vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, 0);

		mmpeg4_debug_print(hw, 0,
			"%s: eos flushed, frame_num %d\n",
			__func__, hw->frame_num);
	} else if (hw->dec_result == DEC_RESULT_ERROR_SIZE) {
		if (!vdec_has_more_input(vdec)) {
			hw->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&hw->work);
			return;
		} else {
			vdec_vframe_dirty(vdec, hw->chunk);
			hw->chunk = NULL;
		}
	} else if (hw->dec_result == DEC_RESULT_ERROR_DATA) {
		vdec_vframe_dirty(vdec, hw->chunk);
		hw->chunk = NULL;
	}

	if (hw->stat & STAT_VDEC_RUN) {
		amvdec_stop();
		hw->stat &= ~STAT_VDEC_RUN;
	}
	/*disable mbox interrupt */
	WRITE_VREG(ASSIST_MBOX1_MASK, 0);
	del_timer_sync(&hw->check_timer);
	hw->stat &= ~STAT_TIMER_ARM;

	if (ctx->param_sets_from_ucode &&
		!hw->v4l_params_parsed)
		vdec_v4l_write_frame_sync(ctx);

	hw->timeout_flag = TIMEOUT_INIT;
	if (vdec->is_scatter_input_mode) {
		scatter_input_wait_idle();
	}
	/* mark itself has all HW resource released and input released */
	if (vdec->parallel_dec == 1)
		vdec_core_finish_run(vdec, CORE_MASK_VDEC_1);
	else
		vdec_core_finish_run(vdec, CORE_MASK_VDEC_1 | CORE_MASK_HEVC);

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_0, 0);

	if (hw->vdec_cb)
		hw->vdec_cb(vdec, hw->vdec_cb_arg, CORE_MASK_VDEC_1);
}

static struct vframe_s *vmpeg_vf_peek(void *op_arg)
{
	struct vframe_s *vf;
	struct vdec_s *vdec = op_arg;
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)vdec->private;

	if (!hw)
		return NULL;
	atomic_add(1, &hw->peek_num);
	if (kfifo_peek(&hw->display_q, &vf))
		return vf;

	return NULL;
}

static struct vframe_s *vmpeg_vf_get(void *op_arg)
{
	struct vframe_s *vf;
	struct vdec_s *vdec = op_arg;
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)vdec->private;
	ulong flags;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	if (kfifo_get(&hw->display_q, &vf)) {
		if (ctx->enable_di_post) {
			ctx->bm.get_bm_frm_cnt(&ctx->bm, vf);
			ctx->bm.frm_cnt++;
		} else
			vf->index_disp = atomic_read(&hw->get_num);
		atomic_add(1, &hw->get_num);
		ATRACE_COUNTER(hw->disp_q_name, kfifo_len(&hw->display_q));

		spin_lock_irqsave(&hw->lock, flags);
		kfifo_put(&hw->newframe_q, (const struct vframe_s *)vf);
		spin_unlock_irqrestore(&hw->lock, flags);
		ATRACE_COUNTER(hw->new_q_name, kfifo_len(&hw->newframe_q));

		return vf;
	}
	return NULL;
}

static int valid_vf_check(struct vframe_s *vf, struct vdec_mpeg4_hw_s *hw)
{
	int i;

	if (!vf || (vf->index == -1))
		return 0;

	for (i = 0; i < VF_POOL_SIZE; i++) {
		if (vf == &hw->vfpool[i])
			return 1;
	}

	return 0;
}

static void vmpeg_vf_put(struct vframe_s *vf, void *op_arg)
{
	struct vdec_s *vdec = op_arg;
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *aml_buf;

	if (!valid_vf_check(vf, hw)) {
		mmpeg4_debug_print(hw, PRINT_FLAG_ERROR,
			"invalid vf: %lx\n", (ulong)vf);
		return ;
	}

	//hw->vfbuf_use[vf->index]--;
	//atomic_add(1, &hw->put_num);
	mmpeg4_debug_print(hw, PRINT_FRAME_NUM,
		"%s: put num:%d\n",__func__, hw->put_num);
	mmpeg4_debug_print(hw, PRINT_FLAG_BUFFER_DETAIL,
		"index=%d, used=%d\n", vf->index, hw->vfbuf_use[vf->index]);
	ctx->current_timestamp = vf->timestamp;
	vdec_v4l_post_error_frame_event(ctx);
	aml_buf = (struct aml_buf *)vf->v4l_mem_handle;
	aml_buf_put_ref(&ctx->bm, aml_buf);
	vdec_up(vdec);
	return;
}

static int vmpeg_event_cb(int type, void *data, void *op_arg)
{
	struct vdec_s *vdec = op_arg;

	if (type & VFRAME_EVENT_RECEIVER_REQ_STATE) {
		struct provider_state_req_s *req =
			(struct provider_state_req_s *)data;
		if (req->req_type == REQ_STATE_SECURE)
			req->req_result[0] = vdec_secure(vdec);
		else
			req->req_result[0] = 0xffffffff;
	}

	return 0;
}

static int  vmpeg_vf_states(struct vframe_states *states, void *op_arg)
{
	unsigned long flags;
	struct vdec_s *vdec = op_arg;
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)vdec->private;

	spin_lock_irqsave(&hw->lock, flags);

	states->vf_pool_size = VF_POOL_SIZE;
	states->buf_free_num = kfifo_len(&hw->newframe_q);
	states->buf_avail_num = kfifo_len(&hw->display_q);
	states->buf_recycle_num = 0;

	spin_unlock_irqrestore(&hw->lock, flags);

	return 0;
}


static int dec_status(struct vdec_s *vdec, struct vdec_info *vstatus)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)vdec->private;
	struct aml_vcodec_ctx * v4l2_ctx = hw->v4l2_ctx;
	int vf_dur = v4l2_ctx->duration;

	if (!hw)
		return -1;

	vstatus->frame_width = hw->frame_width;
	vstatus->frame_height = hw->frame_height;
	vf_dur = vf_dur ? vf_dur : hw->frame_dur;
	if (0 != vf_dur)
		vstatus->frame_rate = 96000 / vf_dur;
	else
		vstatus->frame_rate = -1;
	vstatus->error_count = READ_VREG(MP4_ERR_COUNT);
	vstatus->status = hw->stat;
	vstatus->bit_rate = hw->bit_rate;
	vstatus->frame_dur = vf_dur ? vf_dur : hw->frame_dur;
	vstatus->error_frame_count = READ_VREG(MP4_ERR_COUNT);
	vstatus->drop_frame_count = hw->drop_frame_count;
	vstatus->frame_count =hw->frame_num;
	vstatus->i_decoded_frames = hw->i_decoded_frames;
	vstatus->i_lost_frames = hw->i_lost_frames;
	vstatus->i_concealed_frames = hw->i_concealed_frames;
	vstatus->p_decoded_frames = hw->p_decoded_frames;
	vstatus->p_lost_frames = hw->p_lost_frames;
	vstatus->p_concealed_frames = hw->p_concealed_frames;
	vstatus->b_decoded_frames = hw->b_decoded_frames;
	vstatus->b_lost_frames = hw->b_lost_frames;
	vstatus->b_concealed_frames = hw->b_concealed_frames;
	vdec->vdec_info_statistic.bit_depth = 8; //Only supports 8 bit
	vdec->vdec_info_statistic.is_interlace = hw->report_field == V4L2_FIELD_INTERLACED ? true : false;
	snprintf(vstatus->vdec_name, sizeof(vstatus->vdec_name),
			"%s", DRIVER_NAME);
	return 0;
}

/****************************************/
static int vmpeg4_workspace_init(struct vdec_mpeg4_hw_s *hw)
{
	int ret;
	void *buf = NULL;
	struct vdec_s *vdec = hw_to_vdec(hw);
	u32 buf_size;

	buf_size = WORKSPACE_SIZE;
	if (is_need_fix_streambuf_rp())
		buf_size += RP_WORKAROUND_SIZE;
	ret = decoder_bmmu_box_alloc_buf_phy(hw->mm_blk_handle,
		0,
		buf_size,
		DRIVER_NAME,
		&hw->buf_start);
	if (ret < 0) {
		mmpeg4_debug_err(hw, 0,
			"mpeg4 workspace alloc size %d failed.\n",
			buf_size);
		return ret;
	}

	/* notify ucode the buffer start address */
	if (!vdec_secure(vdec)) {
		buf = codec_mm_vmap(hw->buf_start, buf_size);
		if (buf) {
			memset(buf, 0, buf_size);
			codec_mm_dma_flush(buf, buf_size, DMA_TO_DEVICE);
			codec_mm_unmap_phyaddr(buf);
		}
	}

	WRITE_VREG(MEM_OFFSET_REG, hw->buf_start);

	return 0;
}

static void vmpeg4_dump_state(struct vdec_s *vdec)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)(vdec->private);
	u32 i;
	mmpeg4_debug_print(hw, 0,
		"====== %s\n", __func__);
	mmpeg4_debug_print(hw, 0,
		"width/height (%d/%d), i_frame:%d, buffer_not_ready %d, buf_num %d\n",
		hw->frame_width,
		hw->frame_height,
		hw->first_i_frame_ready,
		hw->buffer_not_ready,
		hw->buf_num
		);
	for (i = 0; i < hw->buf_num; i++) {
		mmpeg4_debug_print(hw, 0,
			"index %d, used %d ref %d\n",
			i, hw->vfbuf_use[i], hw->ref_use[i]);
	}

	mmpeg4_debug_print(hw, 0,
		"is_framebase(%d), eos %d, state 0x%x, dec_result 0x%x dec_frm %d\n",
		vdec_frame_based(vdec),
		hw->eos,
		hw->stat,
		hw->dec_result,
		hw->frame_num
		);
	mmpeg4_debug_print(hw, 0,
		"is_framebase(%d),  put_frm %d run %d not_run_ready %d input_empty %d,drop %d\n",
		vdec_frame_based(vdec),
		hw->put_num,
		hw->run_count,
		hw->not_run_ready,
		hw->input_empty,
		hw->drop_frame_count
		);

	mmpeg4_debug_print(hw, 0,
		"%s, newq(%d/%d), dispq(%d/%d) vf peek/get/put (%d/%d/%d)\n",
		__func__,
		kfifo_len(&hw->newframe_q), VF_POOL_SIZE,
		kfifo_len(&hw->display_q), VF_POOL_SIZE,
		hw->peek_num, hw->get_num, hw->put_num
	);
	mmpeg4_debug_print(hw, 0,
		"VIFF_BIT_CNT=0x%x\n",
		READ_VREG(VIFF_BIT_CNT));
	mmpeg4_debug_print(hw, 0,
		"VLD_MEM_VIFIFO_LEVEL=0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_LEVEL));
	mmpeg4_debug_print(hw, 0,
		"VLD_MEM_VIFIFO_WP=0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_WP));
	mmpeg4_debug_print(hw, 0,
		"VLD_MEM_VIFIFO_RP=0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_RP));
	mmpeg4_debug_print(hw, 0,
		"PARSER_VIDEO_RP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_rp));
	mmpeg4_debug_print(hw, 0,
		"PARSER_VIDEO_WP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_wp));

	if (vdec_frame_based(vdec) &&
		debug_enable & PRINT_FRAMEBASE_DATA) {
		int jj;
		if (hw->chunk && hw->chunk->block &&
			hw->chunk->size > 0) {
			u8 *data = NULL;

			if (!hw->chunk->block->is_mapped)
				data = codec_mm_vmap(hw->chunk->block->start +
					hw->chunk->offset, hw->chunk->size);
			else
				data = ((u8 *)hw->chunk->block->start_virt) +
					hw->chunk->offset;

			mmpeg4_debug_print(hw, 0,
				"frame data size 0x%x\n",
				hw->chunk->size);
			for (jj = 0; jj < hw->chunk->size; jj++) {
				if ((jj & 0xf) == 0)
					mmpeg4_debug_print(hw,
					PRINT_FRAMEBASE_DATA,
						"%06x:", jj);
				mmpeg4_print_cont(hw,
				PRINT_FRAMEBASE_DATA,
					"%02x ", data[jj]);
				if (((jj + 1) & 0xf) == 0)
					mmpeg4_print_cont(hw,
					PRINT_FRAMEBASE_DATA,
						"\n");
			}
			mmpeg4_print_cont(hw, PRINT_FRAMEBASE_DATA, "\n");
			if (!hw->chunk->block->is_mapped)
				codec_mm_unmap_phyaddr(data);
		}
	}
}

static void reset_process_time(struct vdec_mpeg4_hw_s *hw)
{
	if (hw->start_process_time) {
		unsigned process_time =
			1000 * (jiffies - hw->start_process_time) / HZ;
		hw->start_process_time = 0;
		if (process_time > max_process_time[DECODE_ID(hw)])
			max_process_time[DECODE_ID(hw)] = process_time;
	}
}
static void start_process_time(struct vdec_mpeg4_hw_s *hw)
{
	hw->decode_timeout_count = 2;
	hw->start_process_time = jiffies;
}

static void timeout_process(struct vdec_mpeg4_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	if (hw->process_busy) {
		mmpeg4_debug_err(hw, 0,"%s, process_busy\n", __func__);
		return;
	}

	if (work_pending(&hw->work) ||
		work_busy(&hw->work)) {
		mmpeg4_debug_err(hw, 0,"mpeg4 work on busy\n");
		return;
	}

	if (hw->stat & STAT_VDEC_RUN) {
		amvdec_stop();
		hw->stat &= ~STAT_VDEC_RUN;
	}

	mmpeg4_debug_print(hw, 0,
		"%s decoder timeout %d\n", __func__, hw->timeout_cnt);
	if (debug_enable && vdec_frame_based((hw_to_vdec(hw))) && !vdec_secure(hw_to_vdec(hw))) {
		if (hw->chunk) {
			mmpeg4_debug_print(hw, 0,
				"%s frame_num %d, chunk size 0x%x, chksum 0x%x\n",
				__func__,
				hw->frame_num,
				hw->chunk->size,
				get_data_check_sum(hw, hw->chunk->size));
		}
	}
	hw->timeout = true;
	hw->timeout_cnt++;
	/* timeout: data droped, frame_num inaccurate*/
	hw->frame_num++;
	vdec_v4l_post_error_event(ctx, DECODER_WARNING_DECODER_TIMEOUT);
	reset_process_time(hw);
	hw->first_i_frame_ready = 0;
	hw->dec_result = DEC_RESULT_DONE;
	vdec_schedule_work(&hw->work);
}


static void check_timer_func(struct timer_list *timer)
{
	struct vdec_mpeg4_hw_s *hw = container_of(timer,
		struct vdec_mpeg4_hw_s, check_timer);
	unsigned int timeout_val = decode_timeout_val;
	ulong flags;

	if (radr != 0) {
		if (rval != 0) {
			WRITE_VREG(radr, rval);
			mmpeg4_debug_print(hw, 0, "WRITE_VREG(%x,%x)\n", radr, rval);
		} else
			mmpeg4_debug_print(hw, 0, "READ_VREG(%x)=%x\n", radr, READ_VREG(radr));
		rval = 0;
		radr = 0;
	}

	flags = mpeg4_timeout_lock(hw);
	if (((debug_enable & PRINT_FLAG_TIMEOUT_STATUS) == 0) &&
		(timeout_val > 0) &&
		(hw->start_process_time > 0) &&
		((1000 * (jiffies - hw->start_process_time) / HZ)
			> timeout_val)) {
		if (hw->last_vld_level == READ_VREG(VLD_MEM_VIFIFO_LEVEL)) {
			if (hw->decode_timeout_count > 0)
				hw->decode_timeout_count--;
			if (hw->decode_timeout_count == 0)
				hw->timeout_flag = TIMEOUT_PROC;
		}
		hw->last_vld_level = READ_VREG(VLD_MEM_VIFIFO_LEVEL);
	}
	mpeg4_timeout_unlock(hw, flags);

	if (hw->timeout_flag == TIMEOUT_PROC) {
		timeout_process(hw);
		hw->timeout_flag = TIMEOUT_DONE;
	}

	mod_timer(&hw->check_timer, jiffies + CHECK_INTERVAL);
}

static int vmpeg4_hw_ctx_restore(struct vdec_mpeg4_hw_s *hw)
{
	int index;
	struct aml_vcodec_ctx * v4l2_ctx = hw->v4l2_ctx;
	int i;

	if (is_vdec_hevc_combine()) {
		u32 canvas_width = vdec_width_align_force(hw->frame_width, hw->blkmode);
		WRITE_VREG(HEVCD_IPP_TOP_CNTL, (0 << 1) | (1 << 0));
		WRITE_VREG(HEVCD_IPP_TOP_CNTL, (1 << 1) | (0 << 0));

		WRITE_VREG(HEVCD_MPP_VDEC_MCR_CTL, (1 << 4) | 1);
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 1 << 31);

		WRITE_VREG(HEVCD_IPP_TOP_FRMCONFIG,
			(ALIGN(hw->frame_height, 16) << 16 | ALIGN(hw->frame_width, 16)));
		WRITE_VREG(HEVCD_MCR_FIXSIZE_CFG, ((1 << 15) | canvas_width));
		SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 18);
	}

	if (!hw->init_flag)
		vmpeg4_workspace_init(hw);

	WRITE_VREG(MEM_OFFSET_REG, hw->buf_start);

	if (hw->v4l_params_parsed) {
		struct vdec_pic_info pic = { 0 };

		if (!hw->buf_num) {
			vdec_v4l_get_pic_info(v4l2_ctx, &pic);
			hw->buf_num = pic.dpb_frames +
				pic.dpb_margin;
			if (hw->buf_num > DECODE_BUFFER_NUM_MAX)
				hw->buf_num = DECODE_BUFFER_NUM_MAX;
		}

		index = find_free_buffer(hw);
		if ((index < 0) || (index >= hw->buf_num))
			return -1;

		hw->cur_idx = index;

		for (i = 0; i < hw->buf_num; i++) {
			if (hw->pic[i].v4l_ref_buf_addr) {
				config_cav_lut(canvas_y(hw->canvas_spec[i]),
					&hw->canvas_config[i][0], VDEC_1);
				config_cav_lut(canvas_u(hw->canvas_spec[i]),
					&hw->canvas_config[i][1], VDEC_1);

				if (is_vdec_hevc_combine()) {
					WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
						(canvas_y(hw->canvas_spec[i]) << 8) | (1 << 1));
					WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
						hw->canvas_config[i][0].phy_addr >> 5);

					WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
						(canvas_u(hw->canvas_spec[i]) << 8) | (1 << 1));
					WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
						hw->canvas_config[i][1].phy_addr >> 5);

					WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
						(canvas_y(hw->canvas_spec[i]) << 7) | 1);
					WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
						(canvas_u(hw->canvas_spec[i]) << 8) | canvas_y(hw->canvas_spec[i]));
				}
			}
		}

		if (is_vdec_hevc_combine()) {
			WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);
			config_canvas_hevc(hw);
		}

		/* prepare REF0 & REF1
		 * points to the past two IP buffers
		 * prepare REC_CANVAS_ADDR and ANC2_CANVAS_ADDR
		 * points to the output buffer
		 */
		if (hw->refs[0] == -1) {
			WRITE_VREG(MREG_REF0, (hw->refs[1] == -1) ? 0xffffffff :
						hw->canvas_spec[hw->refs[1]]);
		} else {
			WRITE_VREG(MREG_REF0, hw->canvas_spec[hw->refs[0]]);
		}
		WRITE_VREG(MREG_REF1, (hw->refs[1] == -1) ? 0xffffffff :
					hw->canvas_spec[hw->refs[1]]);
		if (index == 0xffffff) {
			WRITE_VREG(REC_CANVAS_ADDR, 0xffffff);
			WRITE_VREG(ANC2_CANVAS_ADDR, 0xffffff);
		} else {
			WRITE_VREG(REC_CANVAS_ADDR, hw->canvas_spec[index]);
			WRITE_VREG(ANC2_CANVAS_ADDR, hw->canvas_spec[index]);
		}

		mmpeg4_debug_print(hw, PRINT_FLAG_RESTORE,
			"restore ref0=0x%x, ref1=0x%x, rec=0x%x, ctx_valid=%d,index=%d\n",
			READ_VREG(MREG_REF0),
			READ_VREG(MREG_REF1),
			READ_VREG(REC_CANVAS_ADDR),
			hw->ctx_valid, index);
	}

	/* disable PSCALE for hardware sharing */
	WRITE_VREG(PSCALE_CTRL, 0);

	WRITE_VREG(MREG_BUFFEROUT, 0x10000);

	/* clear mailbox interrupt */
	WRITE_VREG(ASSIST_MBOX1_CLR_REG, 1);

	/* enable mailbox interrupt */
	WRITE_VREG(ASSIST_MBOX1_MASK, 1);

	/* clear repeat count */
	WRITE_VREG(MP4_NOT_CODED_CNT, 0);
	/* clear pic info */
	WRITE_VREG(MP4_PIC_INFO, 0);

#ifdef NV21
	SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 17);
#endif

	/* cbcr_merge_swap_en */
	if (is_cpu_t7()) {
		if ((v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21) ||
			(v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21M))
			CLEAR_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 16);
		else
			SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 16);
	} else {
		if ((v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21) ||
			(v4l2_ctx->q_data[AML_Q_DATA_DST].fmt->fourcc == V4L2_PIX_FMT_NV21M)) {
			SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 16);
			if (is_vdec_hevc_combine())
				SET_VREG_MASK(HEVCD_IPP_AXIIF_CONFIG, 1 << 12);
		} else {
			CLEAR_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 16);
			if (is_vdec_hevc_combine())
				CLEAR_VREG_MASK(HEVCD_IPP_AXIIF_CONFIG, 1 << 12);
		}
	}

	WRITE_VREG(MDEC_PIC_DC_THRESH, 0x404038aa);
	if (hw_to_vdec(hw)->is_scatter_input_mode) {
		u32 data32 = READ_VREG(HEVC_PARSER_INT_CONTROL);
		data32 = data32 |  // in scatter input mode, set to 0
			(1 << 22) |  // stream_fifo_empty_int_amrisc_enable
			//(1 << 21) |  // stream_map_empty_int_cpu_enable
			(1 << 7) |  // dec_done_int_amrisc_enable
			(0 << 4) |  // disable startcode interrupt when SCATTER_ENABLE
			(0 << 3) |  // startcode_found_int_amrisc_enable
			(1 << 2) |  // use parser_int_cpu_level instead of pulse to detect interrupt
			(1 << 0);    // parser_int_enable
		data32 &= ~(1 << 24);
		data32 &= ~(1 << 4);
		WRITE_VREG(HEVC_PARSER_INT_CONTROL, data32);
	}
	WRITE_VREG(MP4_PIC_WH, (hw->ctx_valid) ?
		hw->reg_mp4_pic_wh :
		((hw->frame_width << 16) | hw->frame_height));
	WRITE_VREG(MP4_SYS_RATE, hw->vmpeg4_amstream_dec_info.rate);

	if (hw->ctx_valid) {
		WRITE_VREG(DC_AC_CTRL, hw->reg_dc_ac_ctrl);
		WRITE_VREG(IQIDCT_CONTROL, hw->reg_iqidct_control);
		WRITE_VREG(RESYNC_MARKER_LENGTH, hw->reg_resync_marker_length);
		WRITE_VREG(RV_AI_MB_COUNT, hw->reg_rv_ai_mb_count);
	}
	WRITE_VREG(MPEG1_2_REG, (hw->ctx_valid) ? hw->reg_mpeg1_2_reg : 1);
	WRITE_VREG(VCOP_CTRL_REG, hw->reg_vcop_ctrl_reg);
	WRITE_VREG(PIC_HEAD_INFO, hw->reg_pic_head_info);
	WRITE_VREG(SLICE_QP, hw->reg_slice_qp);
	WRITE_VREG(MB_INFO, hw->reg_mb_info);

	if (vdec_frame_based(hw_to_vdec(hw)) && hw->chunk) {
		/* frame based input */
		WRITE_VREG(MREG_INPUT, (hw->chunk->offset & 7) | (1<<7) |
							(hw->ctx_valid<<6));
	} else {
		/* stream based input */
		WRITE_VREG(MREG_INPUT, (hw->ctx_valid<<6));
	}

	return 0;
}

static void vmpeg4_local_init(struct vdec_mpeg4_hw_s *hw)
{
	int i;
	int tvp_flag = vdec_secure(hw_to_vdec(hw)) ?
			CODEC_MM_FLAGS_TVP : 0;
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;

	hw->vmpeg4_ratio = hw->vmpeg4_amstream_dec_info.ratio;

	hw->vmpeg4_ratio64 = hw->vmpeg4_amstream_dec_info.ratio64;

	hw->vmpeg4_rotation =
		(((unsigned long)hw->vmpeg4_amstream_dec_info.param) >> 16) & 0xffff;
	hw->sys_mp4_rate = hw->vmpeg4_amstream_dec_info.rate;

	hw->frame_width = 0;
	hw->frame_height = 0;
	hw->frame_dur = 0;
	hw->frame_prog = 0;
	hw->unstable_pts =
	   (((unsigned long) hw->vmpeg4_amstream_dec_info.param & 0x40) >> 6);
	mmpeg4_debug_print(hw, 0,
		"param = 0x%x unstable_pts = %d\n",
		hw->vmpeg4_amstream_dec_info.param,
		hw->unstable_pts);
	hw->last_dec_pts = -1;

	hw->total_frame = 0;

	hw->last_anch_pts = 0;

	hw->last_anch_pts_us64 = 0;

	hw->last_vop_time_inc = hw->last_duration = 0;

	hw->vop_time_inc_since_last_anch = 0;
	hw->last_pts = 0;
	hw->last_pts64 = 0;
	hw->frame_num_since_last_anch = 0;
	hw->frame_num = 0;
	hw->run_count = 0;
	hw->not_run_ready = 0;
	hw->input_empty = 0;
	atomic_set(&hw->peek_num, 0);
	atomic_set(&hw->get_num, 0);
	atomic_set(&hw->put_num, 0);

	hw->pts_hit = hw->pts_missed = hw->pts_i_hit = hw->pts_i_missed = 0;
	hw->refs[0] = -1;
	hw->refs[1] = -1;
	hw->first_i_frame_ready = 0;
	hw->drop_frame_count = 0;
	hw->buffer_not_ready = 0;
	hw->init_flag = 0;
	hw->dec_result = DEC_RESULT_NONE;
	hw->timeout_cnt = 0;
	hw->timeout_flag = TIMEOUT_INIT;
	hw->cur_idx = INVALID_IDX;
	hw->process_busy = false;
	hw->dec_again_cnt = 0;

	for (i = 0; i < DECODE_BUFFER_NUM_MAX; i++) {
		hw->vfbuf_use[i] = 0;
		hw->ref_use[i] = 0;
	}

	INIT_KFIFO(hw->display_q);
	INIT_KFIFO(hw->newframe_q);

	for (i = 0; i < VF_POOL_SIZE; i++) {
		const struct vframe_s *vf = &hw->vfpool[i];

		hw->vfpool[i].index = DECODE_BUFFER_NUM_MAX;
		kfifo_put(&hw->newframe_q, (const struct vframe_s *)vf);
	}
	if (hw->mm_blk_handle) {
		decoder_bmmu_box_free(hw->mm_blk_handle);
		hw->mm_blk_handle = NULL;
	}
	hw->mm_blk_handle = decoder_bmmu_box_alloc_box(
			DRIVER_NAME,
			ctx->id,
			1,
			PAGE_SHIFT,
			CODEC_MM_FLAGS_CMA_CLEAR |
			CODEC_MM_FLAGS_FOR_VDECODER | tvp_flag,
			BMMU_ALLOC_FLAGS_WAIT);
	if (hw->mm_blk_handle) {
		vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_NO_MEM);
	}

	INIT_WORK(&hw->work, vmpeg4_work);
}

static s32 vmmpeg4_init(struct vdec_mpeg4_hw_s *hw)
{
	int trickmode_fffb = 0;
	int size = -1, fw_size = 0x1000 * 16;
	struct firmware_s *fw = NULL;
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;

	fw = fw_firmware_s_creat(fw_size);
	if (!fw)
		return -ENOMEM;

	if (hw->vmpeg4_amstream_dec_info.format ==
			VIDEO_DEC_FORMAT_MPEG4_5) {
		size = get_firmware_data(VIDEO_DEC_MPEG4_5_MULTI, fw->data);
		strncpy(fw->name, "mmpeg4_mc_5", sizeof(fw->name));
	} else if (hw->vmpeg4_amstream_dec_info.format ==
			VIDEO_DEC_FORMAT_H263) {
		size = get_firmware_data(VIDEO_DEC_H263_MULTI, fw->data);
		strncpy(fw->name, "mh263_mc", sizeof(fw->name));
	} else
		mmpeg4_debug_err(hw, 0, "unsupport mpeg4 sub format %d\n",
				hw->vmpeg4_amstream_dec_info.format);
	mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,"mmpeg4 get fw %s, size %x\n", fw->name, size);
	if (size < 0) {
		vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_FW_LOAD_ERROR);
		mmpeg4_debug_err(hw, 0, "get firmware failed.");
		vfree(fw);
		return -1;
	}

	fw->len = size;
	hw->fw = fw;

	query_video_status(0, &trickmode_fffb);

	mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS, "%s\n", __func__);

	timer_setup(&hw->check_timer, check_timer_func, 0);

	hw->check_timer.expires = jiffies + CHECK_INTERVAL;
	hw->stat |= STAT_TIMER_ARM;
	hw->eos = 0;
	WRITE_VREG(DECODE_STOP_POS, udebug_flag);

	vmpeg4_local_init(hw);
	wmb();

	return 0;
}

static int mpeg4_recycle_frame_buffer(struct vdec_mpeg4_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *aml_buf;
	ulong phy_addr;
	ulong flags;
	int i;

	for (i = 0; i < hw->buf_num; ++i) {
		if ((hw->vfbuf_use[i]) &&
			!(hw->ref_use[i]) &&
			hw->pic[i].v4l_ref_buf_addr){
			aml_buf = (struct aml_buf *)hw->pic[i].v4l_ref_buf_addr;
			mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s buf idx: %d dma addr: 0x%lx vf_ref %d\n",
				__func__, i, hw->pic[i].cma_alloc_addr,
				hw->vfbuf_use[i]);
			spin_lock_irqsave(&hw->lock, flags);
			/*
			 * There will no be multiple threads running in
			 * the same vdec_mpeg4_hw_s context.
			 */
			/* coverity[thread1_overwrites_value_in_field] */
			phy_addr = hw->pic[i].cma_alloc_addr;
			hw->pic[i].v4l_ref_buf_addr = 0;
			hw->pic[i].cma_alloc_addr = 0;
			while (hw->vfbuf_use[i]) {
				atomic_add(1, &hw->put_num);
				hw->vfbuf_use[i]--;
			}

			spin_unlock_irqrestore(&hw->lock, flags);

			if (ctx->enable_di_post  &&
				hw->report_field == V4L2_FIELD_INTERLACED) {
					aml_buf_put_free_dmabuf(&ctx->bm, phy_addr, 0, true);
					if (hw->pic[i].dropped_mark)
						aml_buf_put_ref(&ctx->bm, aml_buf);
					continue;
			}

			aml_buf_put_ref(&ctx->bm, aml_buf);

			break;
		}
	}

	return 0;
}

static bool is_available_buffer(struct vdec_mpeg4_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *sub_buf;
	int i, free_count = 0;
	int free_slot = 0;

	/* Ignore the buffer available check until the head parse done. */
	if (!hw->v4l_params_parsed) {
		/*
		 * If a resolution change and eos are detected, decoding will
		 * wait until the first valid buffer queue in driver
		 * before scheduling continues.
		 */
		if (ctx->v4l_resolution_change) {
			if (hw->eos)
				return false;

			/* Wait for buffers ready. */
			if (!ctx->dst_queue_streaming)
				return false;
		} else {
			return true;
		}
	}

	/* Wait for the buffer number negotiation to complete. */
	if (hw->buf_num == 0) {
		struct vdec_pic_info pic;

		vdec_v4l_get_pic_info(ctx, &pic);
		hw->buf_num = pic.dpb_frames + pic.dpb_margin;

		if (hw->buf_num == 0)
			return false;

		if (hw->buf_num > DECODE_BUFFER_NUM_MAX)
			hw->buf_num = DECODE_BUFFER_NUM_MAX;
	}

	if (aml_buf_dmabuf_slot_occupied(&ctx->bm))
		return false;

	mpeg4_recycle_frame_buffer(hw);

	for (i = 0; i < hw->buf_num; ++i) {
		mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s idx %d ref_count %d vf_ref %d cma_alloc_addr = 0x%lx\n",
		__func__, i, hw->ref_use[i],
		hw->vfbuf_use[i],
		hw->pic[i].v4l_ref_buf_addr);
		if ((hw->vfbuf_use[i] == 0) &&
			(hw->ref_use[i] == 0) &&
			!hw->pic[i].v4l_ref_buf_addr) {
			free_slot++;

			break;
		}
	}

	if (!free_slot) {
		mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s not enough free_slot %d!\n",
		__func__, free_slot);
		for (i = 0; i < hw->buf_num; ++i) {
			mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s idx %d ref_count %d vf_ref %d cma_alloc_addr = 0x%lx\n",
			__func__, i, hw->ref_use[i],
			hw->vfbuf_use[i],
			hw->pic[i].v4l_ref_buf_addr);
		}

		return false;
	}

	if (((hw->report_field & V4L2_FIELD_INTERLACED) &&
		atomic_read(&ctx->vpp_cache_num) > 1) ||
		atomic_read(&ctx->vpp_cache_num) >= MAX_VPP_BUFFER_CACHE_NUM ||
		atomic_read(&ctx->ge2d_cache_num) > 1) {
		mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s vpp or ge2d cache: %d/%d full!\n",
			__func__, atomic_read(&ctx->vpp_cache_num), atomic_read(&ctx->ge2d_cache_num));
		return false;
	}

	if (!hw->aml_buf && !aml_buf_empty(&ctx->bm)) {
		hw->aml_buf = aml_buf_get(&ctx->bm, BUF_USER_DEC, false);
		if (!hw->aml_buf) {
			return false;
		}
		hw->aml_buf->task->attach(hw->aml_buf->task, &task_dec_ops, hw_to_vdec(hw));
		hw->aml_buf->state = FB_ST_DECODER;
		if (hw->aml_buf->sub_buf[0]) {
			sub_buf = (struct aml_buf *)hw->aml_buf->sub_buf[0];
			sub_buf->task->attach(sub_buf->task, &task_dec_ops, hw_to_vdec(hw));
			sub_buf->state = FB_ST_DECODER;
		}
		if (hw->aml_buf->sub_buf[1]) {
			sub_buf = (struct aml_buf *)hw->aml_buf->sub_buf[1];
			sub_buf->task->attach(sub_buf->task, &task_dec_ops, hw_to_vdec(hw));
			sub_buf->state = FB_ST_DECODER;
		}
	}

	if (hw->aml_buf) {
		free_count++;
		free_count += aml_buf_ready_num(&ctx->bm);
		mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s get fb: 0x%lx fb idx: %d\n",
		__func__, hw->aml_buf, hw->aml_buf->index);
	}

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_1, free_count);

	return free_count >= run_ready_min_buf_num ? 1 : 0;
}

static unsigned long run_ready(struct vdec_s *vdec, unsigned long mask)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)vdec->private;
	int ret = 0;

	if (hw->eos)
		return 0;

	if (vdec_stream_based(vdec) && (hw->init_flag == 0)
		&& pre_decode_buf_level != 0) {
		u32 rp, wp, level;

		if (vdec->is_scatter_input_mode) {
			level = scatter_input_get_data_level(vdec->scatter_input_ctx,
						scatter_input_get_wp(vdec->scatter_input_ctx),
						scatter_input_get_shift_byte(vdec->scatter_input_ctx));
		} else {
			rp = STBUF_READ(&vdec->vbuf, get_rp);
			wp = STBUF_READ(&vdec->vbuf, get_wp);
			if (wp < rp)
				level = vdec->input.size + wp - rp;
			else
				level = wp - rp;
		}
		if (level < pre_decode_buf_level) {
			hw->not_run_ready++;
			return PRE_LEVEL_NOT_ENOUGH;
		}
	}

	ret = is_available_buffer(hw) ? CORE_MASK_VDEC_1 : 0;
	if (ret) {
		hw->not_run_ready = 0;
		hw->buffer_not_ready = 0;
	} else {
		hw->not_run_ready++;
		hw->buffer_not_ready = 1;
	}

	return ret;
}

static unsigned char get_data_check_sum
	(struct vdec_mpeg4_hw_s *hw, int size)
{
	int jj;
	int sum = 0;
	u8 *data = NULL;

	if (!hw->chunk->block->is_mapped)
		data = codec_mm_vmap(hw->chunk->block->start +
			hw->chunk->offset, size);
	else
		data = ((u8 *)hw->chunk->block->start_virt) +
			hw->chunk->offset;

	for (jj = 0; jj < size; jj++)
		sum += data[jj];

	if (!hw->chunk->block->is_mapped)
		codec_mm_unmap_phyaddr(data);
	return sum;
}

static void run(struct vdec_s *vdec, unsigned long mask,
		void (*callback)(struct vdec_s *, void *, int), void *arg)
{
	struct vdec_mpeg4_hw_s *hw = (struct vdec_mpeg4_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	int size = 0, ret = 0;
	if (!hw->vdec_pg_enable_flag) {
		hw->vdec_pg_enable_flag = 1;
		amvdec_enable();
	}
	hw->run_count++;
	hw->vdec_cb_arg = arg;
	hw->vdec_cb = callback;
	vdec_reset_core(vdec);
	if (is_vdec_hevc_combine()) {
		hevc_reset_core(vdec);
		WRITE_VREG(HEVC_CORE_ENABLE, 0);
	}

	if (vdec->mc_loaded) {
		/* firmware have load before,
		 * and not changes to another.
		 * ignore reload.
		 */
	} else {
		ret = amvdec_vdec_loadmc_buf_ex(VFORMAT_MPEG4,hw->fw->name, vdec,
			hw->fw->data, hw->fw->len);
		if (ret < 0) {
			mmpeg4_debug_err(hw, 0, "[%d] %s: the %s fw loading failed, err: %x\n", vdec->id,
				hw->fw->name, fw_tee_enabled() ? "TEE" : "local", ret);
			vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_FW_LOAD_ERROR);
			hw->dec_result = DEC_RESULT_FORCE_EXIT;
			vdec_schedule_work(&hw->work);
			return;
		}
		vdec->mc_loaded = 1;
		vdec->mc_type = VFORMAT_MPEG4;
	}

	if ((vdec_frame_based(vdec)) &&
		(hw->dec_result == DEC_RESULT_UNFINISH)) {
		vmpeg4_prepare_input(hw);
		size = hw->chunk_size;
	} else {
		size = vdec_prepare_input(vdec, &hw->chunk);
		if (size < 4) { /*less than start code size 00 00 01 xx*/
			hw->input_empty++;
			hw->dec_result = DEC_RESULT_ERROR_SIZE;
			vdec_schedule_work(&hw->work);
			return;
		}
		if ((vdec_frame_based(vdec)) &&
			(hw->chunk != NULL)) {
			hw->chunk_offset = hw->chunk->offset;
			hw->chunk_size = hw->chunk->size;
			hw->chunk_frame_count = 0;
		}
	}

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_0, size);

	if (vdec_frame_based(vdec) && !(vdec_secure(vdec) || vdec_dmabuf(vdec) || vdec->is_scatter_input_mode)) {
		/* HW needs padding (NAL start) for frame ending */
		char* tail = (char *)hw->chunk->block->start_virt;

		tail += hw->chunk->offset + hw->chunk->size;
		tail[0] = 0;
		tail[1] = 0;
		tail[2] = 1;
		tail[3] = 0xb6;
		codec_mm_dma_flush(tail, 4, DMA_TO_DEVICE);
	}
	if (vdec_frame_based(vdec) && !vdec_secure(vdec) && !vdec->is_scatter_input_mode &&
		(debug_enable & 0xc00)) {
		u8 *data = NULL;

		if (!hw->chunk->block->is_mapped)
			data = codec_mm_vmap(hw->chunk->block->start +
				hw->chunk_offset, size);
		else
			data = ((u8 *)hw->chunk->block->start_virt) +
				hw->chunk_offset;

		mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s: size 0x%x sum 0x%x %02x %02x %02x %02x %02x %02x .. %02x %02x %02x %02x\n",
			__func__, size, get_data_check_sum(hw, size),
			data[0], data[1], data[2], data[3],
			data[4], data[5], data[size - 4],
			data[size - 3],	data[size - 2],
			data[size - 1]);

		if (debug_enable & PRINT_FRAMEBASE_DATA) {
			int jj;

			for (jj = 0; jj < size; jj++) {
				if ((jj & 0xf) == 0)
					mmpeg4_debug_print(hw,
					PRINT_FRAMEBASE_DATA,
						"%06x:", jj);
				mmpeg4_print_cont(hw,
				PRINT_FRAMEBASE_DATA,
					"%02x ", data[jj]);
				if (((jj + 1) & 0xf) == 0)
					mmpeg4_print_cont(hw,
					PRINT_FRAMEBASE_DATA,
						"\n");
			}
			mmpeg4_print_cont(hw, PRINT_FRAMEBASE_DATA, "\n");
		}

		if (!hw->chunk->block->is_mapped)
			codec_mm_unmap_phyaddr(data);
	}

	mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
		"%s, size=%d, %x %x %x %x %x\n",
		__func__, size,
		READ_VREG(VLD_MEM_VIFIFO_LEVEL),
		READ_VREG(VLD_MEM_VIFIFO_WP),
		READ_VREG(VLD_MEM_VIFIFO_RP),
		STBUF_READ(&vdec->vbuf, get_rp),
		STBUF_READ(&vdec->vbuf, get_wp));

	if (hw->unsupport_format) {
		mmpeg4_debug_print(hw, PRINT_FLAG_ERROR,
			"%s, unsupport format, discard es data\n", __func__);
		hw->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&hw->work);
		return;
	}

	hw->dec_result = DEC_RESULT_NONE;
	if (vmpeg4_hw_ctx_restore(hw) < 0) {
		hw->dec_result = DEC_RESULT_ERROR;
		mmpeg4_debug_print(hw, 0,
			"amvdec_mpeg4: error HW context restore\n");
		vdec_schedule_work(&hw->work);
		return;
	}
	vdec_prefix_config(PREFIX_ADDR(hw->buf_start));
	WRITE_VREG(DECODE_STOP_POS, udebug_flag);
	if (vdec_frame_based(vdec)) {
		size = hw->chunk_size +
			(hw->chunk_offset & (VDEC_FIFO_ALIGN - 1));
		if (vdec->mvfrm)
			vdec->mvfrm->frame_size = hw->chunk->size;
		ctx->current_timestamp = hw->chunk->timestamp;
	}
	WRITE_VREG(VIFF_BIT_CNT, size * 8);
	hw->input_empty = 0;
	hw->last_vld_level = 0;
	start_process_time(hw);
	vdec_enable_input(vdec);
	/* wmb before ISR is handled */
	wmb();

	if (vdec->mvfrm)
		vdec->mvfrm->hw_decode_start = local_clock();
	amvdec_start();
	vdec_profile(vdec, VDEC_PROFILE_DECODER_START, CORE_MASK_VDEC_1);
	hw->stat |= STAT_VDEC_RUN;
	hw->stat |= STAT_TIMER_ARM;
	hw->init_flag = 1;
	mod_timer(&hw->check_timer, jiffies + CHECK_INTERVAL);
}

static int vmpeg4_stop(struct vdec_mpeg4_hw_s *hw)
{
	cancel_work_sync(&hw->work);

	if (hw->mm_blk_handle) {
			decoder_bmmu_box_free(hw->mm_blk_handle);
			hw->mm_blk_handle = NULL;
	}

	if (hw->stat & STAT_TIMER_ARM) {
		del_timer_sync(&hw->check_timer);
		hw->stat &= ~STAT_TIMER_ARM;
	}

	if (hw->fw) {
		vfree(hw->fw);
		hw->fw = NULL;
	}
	return 0;
}
static void reset(struct vdec_s *vdec)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)vdec->private;
	int i;

	hw->dec_result = DEC_RESULT_NONE;
	cancel_work_sync(&hw->work);
	reset_process_time(hw);

	for (i = 0; i < hw->buf_num; i++) {
		hw->pic[i].v4l_ref_buf_addr = 0;
		hw->pic[i].cma_alloc_addr = 0;
		hw->vfbuf_use[i] = 0;
		hw->ref_use[i] = 0;
	}

	INIT_KFIFO(hw->display_q);
	INIT_KFIFO(hw->newframe_q);

	for (i = 0; i < VF_POOL_SIZE; i++) {
		const struct vframe_s *vf = &hw->vfpool[i];

		memset((void *)vf, 0, sizeof(*vf));
		hw->vfpool[i].index = -1;
		kfifo_put(&hw->newframe_q, vf);
	}

	for (i = 0; i < DECODE_BUFFER_NUM_MAX; i++) {
		vdec->free_canvas_ex(canvas_y(hw->canvas_spec[i]), vdec->id);
		vdec->free_canvas_ex(canvas_u(hw->canvas_spec[i]), vdec->id);
		hw->canvas_spec[i] = 0xffffff;
	}

	hw->refs[0]		= -1;
	hw->refs[1]		= -1;
	hw->ctx_valid		= 0;
	hw->buf_num		= 0;
	hw->frame_width		= 0;
	hw->frame_height	= 0;
	hw->first_i_frame_ready = 0;
	hw->eos			= false;
	hw->aml_buf		= NULL;

	atomic_set(&hw->peek_num, 0);
	atomic_set(&hw->get_num, 0);
	atomic_set(&hw->put_num, 0);

	mmpeg4_debug_print(hw, PRINT_FLAG_VDEC_STATUS, "mpeg4: reset.\n");
}

static int vmpeg4_set_trickmode(struct vdec_s *vdec, unsigned long trickmode)
{
	struct vdec_mpeg4_hw_s *hw =
	(struct vdec_mpeg4_hw_s *)vdec->private;
	if (!hw)
		return 0;

	if (trickmode == TRICKMODE_I) {
		hw->i_only = 0x3;
		trickmode_i = 1;
	} else if (trickmode == TRICKMODE_NONE) {
		hw->i_only = 0x0;
		trickmode_i = 0;
	}
	return 0;
}

static int ammvdec_mpeg4_probe(struct platform_device *pdev)
{
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	struct vdec_mpeg4_hw_s *hw = NULL;
	int config_val = 0;

	if (pdata == NULL) {
		pr_debug("%d: [ERR]: %s memory resource undefined.\n", pdev->id, __func__);
		return -EFAULT;
	}

	hw = vzalloc(sizeof(struct vdec_mpeg4_hw_s));
	if (hw == NULL) {
		pr_debug("%d: [ERR]: amvdec_mpeg4 decoder driver alloc failed\n", pdev->id);
		return -ENOMEM;
	}

	/* the ctx from v4l2 driver. */
	hw->v4l2_ctx = pdata->private;

	pdata->private = hw;
	pdata->dec_status = dec_status;
	pdata->set_trickmode = vmpeg4_set_trickmode;
	pdata->run_ready = run_ready;
	pdata->run = run;
	pdata->reset = reset;
	pdata->irq_handler = vmpeg4_isr;
	pdata->threaded_irq_handler = vmpeg4_isr_thread_fn;
	pdata->dump_state = vmpeg4_dump_state;

	snprintf(hw->vdec_name, sizeof(hw->vdec_name),
		"mpeg4-%d", pdev->id);
	snprintf(hw->pts_name, sizeof(hw->pts_name),
		"%s-timestamp", hw->vdec_name);
	snprintf(hw->new_q_name, sizeof(hw->new_q_name),
		"%s-newframe_q", hw->vdec_name);
	snprintf(hw->disp_q_name, sizeof(hw->disp_q_name),
		"%s-dispframe_q", hw->vdec_name);

	if (pdata->use_vfm_path)
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			VFM_DEC_PROVIDER_NAME);
	else
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			PROVIDER_NAME ".%02x", pdev->id & 0xff);

	platform_set_drvdata(pdev, pdata);
	hw->platform_dev = pdev;

	if (pdata->parallel_dec == 1) {
		int i;
		for (i = 0; i < DECODE_BUFFER_NUM_MAX; i++)
			hw->canvas_spec[i] = 0xffffff;
	}

	hw->blkmode = pdata->canvas_mode;

	if (pdata->sys_info) {
		hw->vmpeg4_amstream_dec_info = *pdata->sys_info;
		if ((hw->vmpeg4_amstream_dec_info.height != 0) &&
			(hw->vmpeg4_amstream_dec_info.width >
			(MAX_MPEG4_SUPPORT_SIZE/hw->vmpeg4_amstream_dec_info.height))) {
			mmpeg4_debug_err(hw, 0, "ammvdec_mpeg4: oversize, unsupport: %d*%d\n",
				hw->vmpeg4_amstream_dec_info.width,
				hw->vmpeg4_amstream_dec_info.height);
			pdata->dec_status = NULL;
			vfree((void *)hw);
			hw = NULL;
			return -EFAULT;
		}
		mmpeg4_debug_print(hw, 0,
			"sysinfo: %d x %d, rate: %d\n",
			hw->vmpeg4_amstream_dec_info.width,
			hw->vmpeg4_amstream_dec_info.height,
			hw->vmpeg4_amstream_dec_info.rate);
	}
	if (((debug_enable & IGNORE_PARAM_FROM_CONFIG) == 0) && pdata->config_len) {
		mmpeg4_debug_print(hw, PRINT_FLAG_RUN_FLOW,
			 "pdata->config: %s\n", pdata->config);
		if (get_config_int(pdata->config, "parm_v4l_buffer_margin",
			&config_val) == 0)
			hw->dynamic_buf_num_margin = config_val;
		else
			hw->dynamic_buf_num_margin = dynamic_buf_num_margin;

		if (get_config_int(pdata->config, "sidebind_type",
				&config_val) == 0)
			hw->sidebind_type = config_val;

		if (get_config_int(pdata->config, "sidebind_channel_id",
				&config_val) == 0)
			hw->sidebind_channel_id = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_codec_enable",
			&config_val) == 0)
			hw->is_used_v4l = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_canvas_mem_mode",
			&config_val) == 0)
			hw->blkmode = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_metadata_config_flag",
			&config_val) == 0)
			hw->metadata_config_flag = config_val;

	} else
		hw->dynamic_buf_num_margin = dynamic_buf_num_margin;

	vf_provider_init(&pdata->vframe_provider,
		pdata->vf_provider_name, &vf_provider_ops, pdata);

	if (vmmpeg4_init(hw) < 0) {
		mmpeg4_debug_err(hw, 0, "%s init failed.\n", __func__);

		if (hw) {
			vfree((void *)hw);
			hw = NULL;
		}
		pdata->dec_status = NULL;
		return -ENODEV;
	}
	vdec_set_prepare_level(pdata, start_decode_buf_level);

	vdec_set_vframe_comm(pdata, DRIVER_NAME);

	if (pdata->parallel_dec == 1)
		vdec_core_request(pdata, CORE_MASK_VDEC_1);
	else {
		vdec_core_request(pdata, CORE_MASK_VDEC_1 | CORE_MASK_HEVC
				| CORE_MASK_COMBINE);
	}
	vdec_spin_lock_init(&hw->timeout_lock);

	mmpeg4_debug_print(hw, 0,
		"%s end.\n", __func__);
	return 0;
}

static KV_INT_TO_VOID ammvdec_mpeg4_remove(struct platform_device *pdev)
{
	struct vdec_mpeg4_hw_s *hw =
		(struct vdec_mpeg4_hw_s *)
		(((struct vdec_s *)(platform_get_drvdata(pdev)))->private);
	struct vdec_s *vdec = hw_to_vdec(hw);
	int i;

	vmpeg4_stop(hw);

	if (vdec->parallel_dec == 1)
		vdec_core_release(hw_to_vdec(hw), CORE_MASK_VDEC_1);
	else
		vdec_core_release(hw_to_vdec(hw), CORE_MASK_VDEC_1 | CORE_MASK_HEVC);
	vdec_set_status(hw_to_vdec(hw), VDEC_STATUS_DISCONNECTED);

	if (vdec->parallel_dec == 1) {
		for (i = 0; i < DECODE_BUFFER_NUM_MAX; i++) {
			vdec->free_canvas_ex(canvas_y(hw->canvas_spec[i]), vdec->id);
			vdec->free_canvas_ex(canvas_u(hw->canvas_spec[i]), vdec->id);
		}
	}

	mmpeg4_debug_print(hw, 0, "%s\n", __func__);
	vfree((void *)hw);
	hw = NULL;

	return KV_RET_x_TO_VOID(0);
}

/****************************************/

static struct platform_driver ammvdec_mpeg4_driver = {
	.probe = ammvdec_mpeg4_probe,
	.remove = ammvdec_mpeg4_remove,
#ifdef CONFIG_PM
	.suspend = amvdec_suspend,
	.resume = amvdec_resume,
	.shutdown = amvdec_shutdown,
#endif
	.driver = {
		.name = DRIVER_NAME,
	}
};

static void set_debug_flag(const char *module, int debug_flags)
{
	debug_enable = debug_flags;
}

static int __init ammvdec_mpeg4_driver_init_module(void)
{
	mmpeg4_debug_print(0, PRINT_FLAG_DEC_DETAIL,
		"%s \n", __func__);

	if (platform_driver_register(&ammvdec_mpeg4_driver)) {
		pr_err("failed to register ammvdec_mpeg4 driver\n");
		return -ENODEV;
	}

	vcodec_profile_register_v2("MPEG4-V4L", VFORMAT_MPEG4, 1);
	vcodec_feature_register(VFORMAT_MPEG4, 1);
	register_set_debug_flag_func(DEBUG_AMVDEC_MPEG4_V4L, set_debug_flag);

	return 0;
}

static void __exit ammvdec_mpeg4_driver_remove_module(void)
{
	pr_info("ammvdec_mpeg4 module remove.\n");

	platform_driver_unregister(&ammvdec_mpeg4_driver);
}

/****************************************/

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
static struct param_entry amvdec_mpeg4_v4l_params[] = {
	PARAM_UINT(debug_enable),
	PARAM_UINT(frmbase_cont_bitlevel),
	PARAM_UINT(dynamic_buf_num_margin),
	PARAM_UINT(radr),
	PARAM_UINT(rval),
	PARAM_INT(dirty_again_threshold),
	PARAM_UINT(error_proc_policy),
	PARAM_UINT(error_frame_skip_level),
	PARAM_UINT(decode_timeout_val),
	PARAM_UINT_ARRAY(max_process_time),
	PARAM_INT(pre_decode_buf_level),
	PARAM_INT(start_decode_buf_level),
	PARAM_UINT(udebug_flag),
	PARAM_UINT(without_display_mode),
	{ /* sentinel */ }
};
module_param_cb(params, &key_value_param_ops, &amvdec_mpeg4_v4l_params, 0644);
#endif

MEDIA_PARAM(debug_enable, uint, 0664);
MODULE_PARM_DESC(debug_enable,
		"\n ammvdec_mpeg4 debug enable\n");

MEDIA_PARAM(frmbase_cont_bitlevel, uint, 0664);
MODULE_PARM_DESC(frmbase_cont_bitlevel, "\nfrmbase_cont_bitlevel\n");

MEDIA_PARAM(dynamic_buf_num_margin, uint, 0664);
MODULE_PARM_DESC(dynamic_buf_num_margin, "\n dynamic_buf_num_margin\n");

MEDIA_PARAM(radr, uint, 0664);
MODULE_PARM_DESC(radr, "\nradr\n");

MEDIA_PARAM(rval, uint, 0664);
MODULE_PARM_DESC(rval, "\nrval\n");

MEDIA_PARAM(dirty_again_threshold, int, 0664);
MODULE_PARM_DESC(dirty_again_threshold, "\n ammvdec_mpeg4 dirty_again_threshold\n");

MEDIA_PARAM(error_proc_policy, uint, 0664);
MODULE_PARM_DESC(error_proc_policy, "\n ammvdec_mpeg4 error_proc_policy\n");

MEDIA_PARAM(error_frame_skip_level, uint, 0664);
MODULE_PARM_DESC(error_frame_skip_level, "\n ammvdec_mpeg4 error_frame_skip_level\n");

MEDIA_PARAM(decode_timeout_val, uint, 0664);
MODULE_PARM_DESC(decode_timeout_val, "\n ammvdec_mpeg4 decode_timeout_val\n");

MEDIA_PARAM_ARRAY(max_process_time, uint, &max_decode_instance_num, 0664);

MEDIA_PARAM(pre_decode_buf_level, int, 0664);
MODULE_PARM_DESC(pre_decode_buf_level,
		"\n ammvdec_mpeg4 pre_decode_buf_level\n");

MEDIA_PARAM(start_decode_buf_level, int, 0664);
MODULE_PARM_DESC(start_decode_buf_level,
		"\n ammvdec_mpeg4 start_decode_buf_level\n");

MEDIA_PARAM(udebug_flag, uint, 0664);
MODULE_PARM_DESC(udebug_flag, "\n ammvdec_mpeg4 udebug_flag\n");

MEDIA_PARAM(without_display_mode, uint, 0664);
MODULE_PARM_DESC(without_display_mode, "\n ammvdec_mpeg4 without_display_mode\n");

module_init(ammvdec_mpeg4_driver_init_module);
module_exit(ammvdec_mpeg4_driver_remove_module);

MODULE_DESCRIPTION("AMLOGIC MPEG4 Video Decoder Driver");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS(DMA_BUF);
MODULE_AUTHOR("Tim Yao <timyao@amlogic.com>");

