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
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/interrupt.h>
#include <linux/timer.h>
#include <linux/kfifo.h>
#include <linux/platform_device.h>
#include <linux/random.h>
#include <linux/amlogic/media/utils/amstream.h>
#include <linux/amlogic/media/frame_sync/ptsserv.h>
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/amlogic/media/utils/vformat.h>
#include <linux/amlogic/media/frame_sync/tsync.h>
#include <linux/workqueue.h>
#include <linux/dma-mapping.h>
#include <linux/atomic.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
#include <linux/dma-map-ops.h>
#else
#include <linux/dma-contiguous.h>
#endif
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <uapi/linux/tee.h>
#include <linux/sched/clock.h>
#include <linux/delay.h>
#include <linux/amlogic/media/codec_mm/configs.h>
#include <linux/uaccess.h>
#include <linux/crc32.h>
#include <media/v4l2-mem2mem.h>
#include "../../../stream_input/amports/amports_priv.h"
#include "../../decoder/utils/vdec_input.h"
#include "../../decoder/utils/vdec.h"
#include "../../decoder/utils/amvdec.h"
#include "vh264.h"
#include "../../../stream_input/amports/streambuf.h"
#include "../../decoder/utils/decoder_mmu_box.h"
#include "../../decoder/utils/decoder_bmmu_box.h"
#include "../../decoder/utils/firmware.h"
#include "../../decoder/utils/config_parser.h"
#include "../../../common/chips/decoder_cpu_ver_info.h"
#include "../../decoder/utils/vdec_v4l2_buffer_ops.h"
#include "../../decoder/utils/vdec_feature.h"
#include "h264_dpb.h"
#include "../../decoder/utils/aml_buf_helper.h"
#include "../../../amvdec_ports/aml_vcodec_ts.h"
#include "../../decoder/utils/decoder_dma_alloc.h"
#include "../../decoder/utils/vdec_profile.h"
#include "../../../common/register/register.h"
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
#include "../../../amvdec_ports/aml_vcodec_avbc_wrapper.h"
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0))
#include <linux/amlogic/meson_uvm_allocator.h>
#else
#include <linux/amlogic/media/meson_uvm_allocator.h>
#endif
#include "../../decoder/utils/scatter_input.h"
#define DETECT_WRONG_MULTI_SLICE

/*
to enable DV of frame mode
#define DOLBY_META_SUPPORT in ucode
*/

//#undef pr_info
//#define pr_info pr_cont
#define VDEC_DW
#define DEBUG_UCODE
#define MEM_NAME "codec_m264"
#define MULTI_INSTANCE_FRAMEWORK

#define DRIVER_NAME "ammvdec_h264_v4l"
#define DRIVER_HEADER_NAME "ammvdec_h264_header"

#define CHECK_INTERVAL        (HZ/100)

#define SEI_DATA_SIZE			(8*1024)

#define RATE_MEASURE_NUM 8
#define RATE_CORRECTION_THRESHOLD 5
#define RATE_2397_FPS  4004   /* 23.97 */
#define RATE_25_FPS  3840   /* 25 */
#define RATE_2997_FPS  3203   /* 29.97 */
#define RATE_5994_FPS  1601   /* 59.94 */
#define RATE_11988_FPS  801   /* 119.88 */
#define DUR2PTS(x) ((x)*90/96)
#define PTS2DUR(x) ((x)*96/90)
#define DUR2PTS_REM(x) (x*90 - DUR2PTS(x)*96)
#define FIX_FRAME_RATE_CHECK_IFRAME_NUM 2

#define FIX_FRAME_RATE_OFF                0
#define FIX_FRAME_RATE_ON                 1
#define FIX_FRAME_RATE_SMOOTH_CHECKING    2

#define DEC_CONTROL_FLAG_FORCE_2997_1080P_INTERLACE 0x0001
#define DEC_CONTROL_FLAG_FORCE_2500_576P_INTERLACE  0x0002
#define DEC_CONTROL_FLAG_FORCE_RATE_2397_FPS_FIX_FRAME_RATE  0x0010
#define DEC_CONTROL_FLAG_FORCE_RATE_2997_FPS_FIX_FRAME_RATE  0x0020

#define DECODE_ID(hw) (hw_to_vdec(hw)->id)

#define RATE_MEASURE_NUM 8
#define RATE_CORRECTION_THRESHOLD 5
#define RATE_24_FPS  4004	/* 23.97 */
#define RATE_25_FPS  3840	/* 25 */
#define DUR2PTS(x) ((x)*90/96)
#define PTS2DUR(x) ((x)*96/90)
#define DUR2PTS_REM(x) (x*90 - DUR2PTS(x)*96)
#define FIX_FRAME_RATE_CHECK_IDRFRAME_NUM 2

#define ALIGN_WIDTH(x) (ALIGN((x), 64))
#define ALIGN_HEIGHT(x) (ALIGN((x), 32))


#define CONSTRAIN_MAX_BUF_NUM

#define H264_MMU
#define VIDEO_SIGNAL_TYPE_AVAILABLE_MASK	0x20000000
#define INVALID_IDX -1  /* Invalid buffer index.*/

#define MMU_COMPRESS_HEADER_SIZE_1080P  0x10000
#define MMU_COMPRESS_HEADER_SIZE_4K  0x48000
#define MMU_COMPRESS_HEADER_SIZE_8K  0x120000

#define IS_4K_SIZE(w, h)  (((w) * (h)) > (1920*1088))

static int mmu_enable;
/*mmu do not support mbaff*/
static int force_enable_mmu = 0;
unsigned int h264_debug_flag; /* 0xa0000000; */
unsigned int h264_debug_mask = 0xff;
/*
 *h264_debug_cmd:
 *	0x1xx, force decoder id of xx to be disconnected
 */
unsigned int h264_debug_cmd;

static int ref_b_frame_error_max_count = 50;

static unsigned int dec_control =
	DEC_CONTROL_FLAG_FORCE_2997_1080P_INTERLACE |
	DEC_CONTROL_FLAG_FORCE_2500_576P_INTERLACE;

static unsigned int force_rate_streambase;
static unsigned int force_rate_framebase;
static unsigned int force_disp_bufspec_num;
static unsigned int fixed_frame_rate_mode;
static unsigned int error_recovery_mode_in;
static int start_decode_buf_level = 0x4000;
static int pre_decode_buf_level = 0x1000;
static int stream_mode_start_num = 4;
static unsigned int colocate_old_cal;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
/*to make reorder size difference of bl and el not too big*/
static unsigned int reorder_dpb_size_margin_dv = 16;
#endif
static unsigned int reorder_dpb_size_margin = 6;
static unsigned int reference_buf_margin = 4;

#ifdef CONSTRAIN_MAX_BUF_NUM
static u32 run_ready_max_vf_only_num;
static u32 run_ready_display_q_num;
	/*0: not check
	  0xff: mDPB.size
	  */
static u32 run_ready_max_buf_num = 0xff;
#endif

static u32 run_ready_min_buf_num = 2;
static u32 save_buffer = 1;
u32 fluster;

static unsigned int max_alloc_buf_count;
static unsigned int decode_timeout_val = 100;
static unsigned int errordata_timeout_val = 50;
static unsigned int get_data_timeout_val = 2000;
static u32 high_bandwidth_dynamic_enabled = 0;

/* H264_DATA_REQUEST does not work, disable it,
decode has error for data in none continuous address
*/
static unsigned int frame_max_data_packet;

static unsigned int radr;
static unsigned int rval;
static u32 endian = 0xff0;

/*
	udebug_flag:
	bit 0, enable ucode print
	bit 1, enable ucode detail print
	bit 3, disable ucode watchdog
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

static unsigned int disp_vframe_valve_level;

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 12, 0)
static unsigned int max_decode_instance_num = MAX_INSTANCE_MUN;
#endif
static unsigned int decode_frame_count[MAX_INSTANCE_MUN];
static unsigned int display_frame_count[MAX_INSTANCE_MUN];
static unsigned int max_process_time[MAX_INSTANCE_MUN];
static unsigned int max_get_frame_interval[MAX_INSTANCE_MUN];
static unsigned int run_count[MAX_INSTANCE_MUN];
static unsigned int input_empty[MAX_INSTANCE_MUN];
static unsigned int not_run_ready[MAX_INSTANCE_MUN];
static bool ref_frame_mark_flag[MAX_INSTANCE_MUN];

#define VDEC_CLOCK_ADJUST_FRAME 30
static unsigned int clk_adj_frame_count;

/*
 *bit[3:0]: 0, run ; 1, pause; 3, step
 *bit[4]: 1, schedule run
 */
static unsigned int step[MAX_INSTANCE_MUN];

#define AUX_BUF_ALIGN(adr) ((adr + 0xf) & (~0xf))
static u32 prefix_aux_buf_size = (16 * 1024);
static u32 suffix_aux_buf_size;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
static u32 dv_toggle_prov_name;

static u32 dolby_meta_with_el;
#endif

/*
	bit[8]
		0: use sys_info[bit 3]
		not 0:use i_only_flag[7:0]
			bit[7:0]:
				bit 0, 1: only display I picture;
				bit 1, 1: only decode I picture;
*/
static unsigned int i_only_flag;

/*
	error_proc_policy:
	bit[0] send_error_frame_flag;
		(valid when bit[31] is 1, otherwise use sysinfo)
	bit[1] do not decode if config_decode_buf() fail
	bit[2] force release buf if in deadlock
	bit[3] force sliding window ref_frames_in_buffer > num_ref_frames
	bit[4] check inactive of receiver
	bit[5] reset buffmgr if in deadlock
	bit[6] reset buffmgr if bufspec, collocate buf, pic alloc fail
	bit[7] reset buffmgr if dpb error

	bit[8] check total mbx/mby of decoded frame
	bit[9] check ERROR_STATUS_REG
	bit[10] check reference list
	bit[11] mark error if dpb error
	bit[12] i_only when error happen
	bit[13] 0: mark error according to last pic, 1: ignore mark error
	bit[14] 0: result done when timeout from ucode. 1: reset bufmgr when timeout.
	bit[15] 1: dpb_frame_count If the dpb_frame_count difference is large, it moves out of the DPB buffer.
	bit[16] 1: check slice header number.
	bit[17] 1: If the decoded Mb count is insufficient but greater than the threshold, it is considered the correct frame.
	bit[18] 1: time out status, store pic to dpb buffer.
	bit[19] 1: If a lot b frames are wrong consecutively, the DPB queue reset.
	bit[20] 1: fixed some error stream will lead to the diffusion of the error, resulting playback stuck.
	bit[21] 1: fixed DVB loop playback cause jetter issue.
	bit[22] 1: In streaming mode, support for discarding data.
	bit[23] 0: set error flag on frame number gap error and drop it, 1: ignore error.
	bit[24] 0: not output no_display frame, 1: output no_display frame.
	bit[25] 0: not output frames with errors exceeding 90%. 1: output.
	bit[26] 0: output frame from dpb when dpb full, 1: not output frame from dpb when dpb full
	bit[30] 1: Use driver error policy configuration and ignore the user space configuration
	bit[31] 1: Use bit0 to decide whether to output an error frame. In mosaic mode, need to set both bit31 and bit0 to 1.
*/
static unsigned int error_proc_policy = 0x3fCff6; /*0x1f14*/

static unsigned int v4l_error_policy = 0x813fCff7; //default

#define OUTPUT_ERROR_FRAME_FLAG 0x80000001

#define IS_DROP_MODE(hw) ((hw->error_proc_policy & OUTPUT_ERROR_FRAME_FLAG) == 0)
/*
	error_skip_count:
	bit[11:0] error skip frame count
	bit[15:12] error skip i picture count
*/
static unsigned int error_skip_count = (0x2 << 12) | 0x40;

static unsigned int force_sliding_margin;
/*
	bit[1:0]:
	0, start playing from any frame
	1, start playing from I frame
		bit[15:8]: the count of skip frames after first I
	2, start playing from second I frame (decode from the first I)
		bit[15:8]: the max count of skip frames after first I
	3, start playing from IDR
*/
static unsigned int first_i_policy = 1;

/*
	fast_output_enable:
	bit [0], output frame if there is IDR in list
	bit [1], output frame if the current poc is 1 big than the previous poc
	bit [2], if even poc only, output frame ifthe current poc
			is 2 big than the previous poc
	bit [3],  ip only
*/
static unsigned int fast_output_enable = H264_OUTPUT_MODE_NORMAL;

static unsigned int enable_itu_t35 = 1;

static unsigned int frmbase_cont_bitlevel = 0x40;

static unsigned int frmbase_cont_bitlevel2 = 0x1;

static unsigned int check_slice_num = 30;

static unsigned int mb_count_threshold = 0; /*percentage*/

static unsigned int enable_hw_timer = 1;

#ifdef SEND_PARAM_WITH_REG
static unsigned int disable_multi_slice_irq = 1;
#else
static unsigned int disable_multi_slice_irq = 0;
#endif

static unsigned int force_max_level_idc_52 = 0;

#define MH264_USERDATA_ENABLE

/* DOUBLE_WRITE_MODE is enabled only when NV21 8 bit output is needed */
/* hevc->double_write_mode:
	0, no double write
	1, 1:1 ratio
	2, (1/4):(1/4) ratio
	3, (1/4):(1/4) ratio, with both compressed frame included
	4, (1/2):(1/2) ratio
	0x10, double write only
	0x10000: vdec dw horizontal 1/2
	0x20000: vdec dw horizontal/vertical  1/2
*/
static u32 double_write_mode;
static u32 without_display_mode;

static int loop_playback_poc_threshold = 300;
static int poc_threshold = 50;
static int loop_times = 5;

//static u32 lookup_check_conut = 30;

/*
 *[3:0] 0: default use config from omx.
 *      1: force enable fence.
 *      2: disable fence.
 *[7:4] 0: fence use for driver.
 *      1: fence fd use for app.
 */
static u32 force_config_fence;

static u32 force_low_latency;

static u32 fence_drop_error_frame = 1;

static u32 fence_ignore_gap_error = 1;

/*
 * 0: default, trigger fence after picture done or after post buffer in work
 * 1: early trigger fence after post buffer in slice header done
 */
static u32 fence_early_trigger;

static u32 adjust_dpb_size = 13;

static u32 one_packet_multi_frames_multi_run = 1;

#define IS_VDEC_DW(hw)  (hw->double_write_mode >> 16 & 0xf)

static void vmh264_dump_state(struct vdec_s *vdec);
static void h264_recycle_dec_resource(void *priv, struct aml_buf *aml_buf);

#define is_in_parsing_state(status) \
		((status == H264_ACTION_SEARCH_HEAD) || \
			((status & 0xf0) == 0x80))

#define is_interlace(frame)	\
			((frame->frame &&\
			frame->top_field &&\
			frame->bottom_field &&\
			(!frame->frame->coded_frame)) || \
			(frame->frame && \
			 frame->frame->coded_frame && \
			 (!frame->frame->frame_mbs_only_flag) && \
			 frame->frame->structure == FRAME) || \
			 (frame->frame && ((frame->frame->pic_struct == PIC_TOP_BOT || \
			 frame->frame->pic_struct == PIC_BOT_TOP) || \
			 (frame->frame->pic_struct == PIC_TOP_BOT_TOP || \
			 frame->frame->pic_struct == PIC_BOT_TOP_BOT))))

#define is_multi_frames(hw) \
			((hw->frmbase_cont_flag &&\
			!one_packet_multi_frames_multi_run) || \
			(hw->multi_frame_unfinish &&\
			one_packet_multi_frames_multi_run))

static inline bool close_to(int a, int b, int m)
{
	return (abs(a - b) < m) ? true : false;
}

#define h264_alloc_hw_stru(dev, size, opt) vzalloc(size)
#define h264_free_hw_stru(dev, hw) vfree(hw)

#define NV21

/* 12M for L41 */
#define MAX_DPB_BUFF_SIZE       (12*1024*1024)
#define DEFAULT_MEM_SIZE        (32*1024*1024)
#define AVIL_DPB_BUFF_SIZE      0x01ec2000

#define DEF_BUF_START_ADDR			0x00000000
#define mem_sps_base				0x01c3c00
#define mem_pps_base				0x01cbc00
u32 V_BUF_ADDR_OFFSET = 0x200000 + 0x8000/* 32*0x400 */ + 0x20000/* 256*0x200 */ + 0x80;
#define DCAC_READ_MARGIN	(64 * 1024)
#define RP_WORKAROUND_SIZE  (2 * SZ_4K)

#define EXTEND_SAR                      0xff
#define BUFSPEC_POOL_SIZE		64
#define VF_POOL_SIZE        64
#define VF_POOL_NUM			2
#define MAX_VF_BUF_NUM          26
#define BMMU_MAX_BUFFERS	(BUFSPEC_POOL_SIZE + 3)
#define BMMU_REF_IDX	(BUFSPEC_POOL_SIZE)
#define BMMU_DPB_IDX	(BUFSPEC_POOL_SIZE + 1)
#define BMMU_EXTIF_IDX	(BUFSPEC_POOL_SIZE + 2)
#define EXTIF_BUF_SIZE   (0x10000 * 2)

#define HEADER_BUFFER_IDX(n) (n)
#define VF_BUFFER_IDX(n)	(n)


#define PUT_INTERVAL        (HZ/100)
#define NO_DISP_WD_COUNT    (3 * HZ / PUT_INTERVAL)

#define MMU_MAX_BUFFERS	BUFSPEC_POOL_SIZE
#define SWITCHING_STATE_OFF       0
#define SWITCHING_STATE_ON_CMD3   1
#define SWITCHING_STATE_ON_CMD1   2

#define SEI_HDR_FMM_MASK          0x00000010
#define SEI_HDR_IMAX_MASK         0x00000020

#define INCPTR(p) ptr_atomic_wrap_inc(&p)

#define SLICE_TYPE_I 2
#define SLICE_TYPE_P 5
#define SLICE_TYPE_B 6

#define AFD_BUF_LEN_MAX        16

struct buffer_spec_s {
	/*
	used:
	-1, none allocated
	0, allocated, free
	1, used by dpb
	2, in disp queue;
	3, in disp queue, isolated,
		do not use for dpb when vf_put;
	4, to release
	5, in disp queue, isolated (but not to release)
		do not use for dpb when vf_put;
	*/
	unsigned int used;
	unsigned int info0;
	unsigned int info1;
	unsigned int info2;
	dos_addr_t y_addr;
	dos_addr_t u_addr;
	dos_addr_t v_addr;

	int y_canvas_index;
	int u_canvas_index;
	int v_canvas_index;

#ifdef VDEC_DW
	dos_addr_t vdec_dw_y_addr;
	dos_addr_t vdec_dw_u_addr;
	dos_addr_t vdec_dw_v_addr;

	int vdec_dw_y_canvas_index;
	int vdec_dw_u_canvas_index;
	int vdec_dw_v_canvas_index;
#ifdef NV21
	struct canvas_config_s vdec_dw_canvas_config[2];
#else
	struct canvas_config_s vdec_dw_canvas_config[3];
#endif
#endif

#ifdef NV21
	struct canvas_config_s canvas_config[2];
#else
	struct canvas_config_s canvas_config[3];
#endif
	dos_addr_t cma_alloc_addr;
	dos_addr_t buf_adr;
#ifdef H264_MMU
	unsigned long alloc_header_addr;
#endif
	char *aux_data_buf;
	int aux_data_size;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	unsigned char dv_enhance_exist;
#endif
	int canvas_pos;
	int vf_ref;
	dos_addr_t dw_y_adr;
	dos_addr_t dw_u_v_adr;
	int fs_idx;
	int ctx_buf_idx;
	struct aml_buf *am_buf;
	bool buffer_attached;
	struct userdata_param_t ud_param[2];
	ulong idmabuf;
	u32 pic_field;
};

#define AUX_DATA_SIZE(pic) (hw->buffer_spec[pic->buf_spec_num].aux_data_size)
#define AUX_DATA_BUF(pic) (hw->buffer_spec[pic->buf_spec_num].aux_data_buf)
#define DEL_EXIST(h, p) (h->buffer_spec[p->buf_spec_num].dv_enhance_exist)


#define vdec_dw_spec2canvas(x)  \
	(((x)->vdec_dw_v_canvas_index << 16) | \
	 ((x)->vdec_dw_u_canvas_index << 8)  | \
	 ((x)->vdec_dw_y_canvas_index << 0))

#define spec2canvas(x)  \
	(((x)->v_canvas_index << 16) | \
	 ((x)->u_canvas_index << 8)  | \
	 ((x)->y_canvas_index << 0))

#define FRAME_INDEX(vf_index) (vf_index & 0xff)
#define BUFSPEC_INDEX(vf_index) ((vf_index >> 8) & 0xff)
#define VF_INDEX(frm_idx, bufspec_idx) (frm_idx | (bufspec_idx << 8))

static struct vframe_s *vh264_vf_peek(void *);
static struct vframe_s *vh264_vf_get(void *);
static void vh264_vf_put(struct vframe_s *, void *);
static int vh264_vf_states(struct vframe_states *states, void *);
static int vh264_event_cb(int type, void *data, void *private_data);
static void vh264_work(struct work_struct *work);
static void vh264_timeout_work(struct work_struct *work);
static void vh264_notify_work(struct work_struct *work);
#ifdef MH264_USERDATA_ENABLE
static void vmh264_wakeup_userdata_poll(struct vdec_s *vdec);
#endif

static const char vh264_dec_id[] = "vh264-dev";

#define PROVIDER_NAME "vdec.h264"

static const struct vframe_operations_s vf_provider_ops = {
	.peek = vh264_vf_peek,
	.get = vh264_vf_get,
	.put = vh264_vf_put,
	.event_cb = vh264_event_cb,
	.vf_states = vh264_vf_states,
};

#define DEC_RESULT_NONE             0
#define DEC_RESULT_DONE             1
#define DEC_RESULT_AGAIN            2
#define DEC_RESULT_CONFIG_PARAM     3
#define DEC_RESULT_GET_DATA         4
#define DEC_RESULT_GET_DATA_RETRY   5
#define DEC_RESULT_ERROR            6
#define DEC_RESULT_EOS              7
#define DEC_RESULT_FORCE_EXIT       8
#define DEC_RESULT_TIMEOUT			9
#define DEC_RESULT_NEED_MORE_BUFFER 10
#define DEC_RESULT_UNFINISH         11
#define DEC_RESULT_ERROR_DATA      	12

#define UCODE_IP_ONLY 2
#define UCODE_IP_ONLY_PARAM 1

#define MC_OFFSET_HEADER    0x0000
#define MC_OFFSET_DATA      0x1000
#define MC_OFFSET_MMCO      0x2000
#define MC_OFFSET_LIST      0x3000
#define MC_OFFSET_SLICE     0x4000
#define MC_OFFSET_MAIN      0x5000

#define MC_TOTAL_SIZE       ((20+16)*SZ_1K)
#define MC_SWAP_SIZE        (4*SZ_1K)
#define MODE_ERROR 0
#define MODE_FULL  1

#define DFS_HIGH_THRESHOLD 3

#define INIT_FLAG_REG       AV_SCRATCH_2
#define HEAD_PADDING_REG     AV_SCRATCH_3
#define UCODE_WATCHDOG_REG   AV_SCRATCH_7
#define LMEM_DUMP_ADR       AV_SCRATCH_L
#define DEBUG_REG1          AV_SCRATCH_M
#define DEBUG_REG2          AV_SCRATCH_N
#define FRAME_COUNTER_REG       AV_SCRATCH_I
#ifdef SEND_PARAM_WITH_REG
#define RPM_CMD_REG          AV_SCRATCH_A
#else
#define SLICE_COUNT          AV_SCRATCH_A
#endif
#define H264_DECODE_SIZE	AV_SCRATCH_E
#define H264_DECODE_MODE    AV_SCRATCH_4
#define H264_DECODE_SEQINFO	AV_SCRATCH_5
#define H264_AUX_ADR            AV_SCRATCH_C
#define H264_AUX_DATA_SIZE      AV_SCRATCH_H

#define H264_DECODE_INFO          M4_CONTROL_REG /* 0xc29 */
#define DPB_STATUS_REG       AV_SCRATCH_J
#define ERROR_STATUS_REG	AV_SCRATCH_9

#define DISABLE_MULTI_SLIEC_IRQ		(1 << 17)
	/*
	NAL_SEARCH_CTL: bit 0, enable itu_t35
	NAL_SEARCH_CTL: bit 1, enable mmu
	NAL_SEARCH_CTL: bit 2, detect frame_mbs_only_flag whether switch resolution
	NAL_SEARCH_CTL: bit 3, recover the correct sps pps
	NAL_SEARCH_CTL: bit 7-14,level_idc
	NAL_SEARCH_CTL: bit 15,bitstream_restriction_flag
	NAL_SEARCH_CTL: bit 16,enable_hw_timer
	NAL_SEARCH_CTL: bit 17,disable multi slice irq
	*/
#define NAL_SEARCH_CTL		AV_SCRATCH_9
#define MBY_MBX                 MB_MOTION_MODE /*0xc07*/

#define DECODE_MODE_SINGLE					0x0
#define DECODE_MODE_MULTI_FRAMEBASE			0x1
#define DECODE_MODE_MULTI_STREAMBASE		0x2
#define DECODE_MODE_MULTI_DVBAL				0x3
#define DECODE_MODE_MULTI_DVENL				0x4
static DEFINE_MUTEX(vmh264_mutex);
static DEFINE_MUTEX(reset_mutex);

#ifdef MH264_USERDATA_ENABLE
struct mh264_userdata_record_t {
	struct userdata_meta_info_t meta_info;
	u32 rec_start;
	u32 rec_len;
};

struct mh264_ud_record_wait_node_t {
	struct list_head list;
	struct mh264_userdata_record_t ud_record;
};
#define USERDATA_FIFO_NUM    256
#define MAX_FREE_USERDATA_NODES		5

struct mh264_userdata_info_t {
	struct mh264_userdata_record_t records[USERDATA_FIFO_NUM];
	u8 *data_buf;
	u8 *data_buf_end;
	u32 buf_len;
	u32 read_index;
	u32 write_index;
	u32 last_wp;
};
#endif

struct afbc_buf {
	ulong fb;
	int   used;
};

struct mh264_csd_main_info_t {
	u32 frame_width;
	u32 frame_height;
	u32 crop_right;
	u32 crop_bottom;
};

struct res_info {
	u32 param1;
	u32 param4;
	u32 dpb_size;
	u32 max_ref_size;
	u32 is_interlace;
};

struct vdec_h264_hw_s {
	spinlock_t lock;
	struct mutex bufspec_lock;
	int id;
	struct platform_device *platform_dev;
	dos_addr_t cma_alloc_addr;
	dos_addr_t collocate_cma_alloc_addr;

	u32 prefix_aux_size;
	u32 suffix_aux_size;
	void *aux_addr;
	dma_addr_t aux_phy_addr;

	/* buffer for store all sei data */
	void *sei_data_buf;
	u32 sei_data_len;
	bool sei_need_parse;

	/* buffer for storing one itu35 recored */
	void *sei_itu_data_buf;
	u32 sei_itu_data_len;

	/* recycle buffer for user data storing all itu35 records */
	void *sei_user_data_buffer;
	u32 sei_user_data_wp;

	struct StorablePicture *last_dec_picture;

	dos_addr_t lmem_phy_addr;
	dma_addr_t lmem_addr;

	void *bmmu_box;
#ifdef H264_MMU
	void *frame_mmu_map_addr;
	dma_addr_t frame_mmu_map_phy_addr;
	u32 hevc_cur_buf_idx;
	u32 losless_comp_body_size;
	u32 losless_comp_body_size_sao;
	u32 losless_comp_header_size;
	u32 mc_buffer_size_u_v;
	u32 mc_buffer_size_u_v_h;
	u32 is_idr_frame;
	u32 is_new_pic;
	u32 frame_done;
	u32 frame_busy;
	dos_addr_t extif_addr;
	int double_write_mode;
	int mmu_enable;
#endif

	DECLARE_KFIFO(newframe_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(display_q, struct vframe_s *, VF_POOL_SIZE);
	DECLARE_KFIFO(avbc_display_q, struct vframe_s *, VF_POOL_SIZE);

	struct mutex post_mutex;

	int cur_pool;
	struct vframe_s vfpool[VF_POOL_NUM][VF_POOL_SIZE];
	struct buffer_spec_s buffer_spec[BUFSPEC_POOL_SIZE];
	struct vframe_s switching_fense_vf;
	struct h264_dpb_stru dpb;
	u8 init_flag;
	u8 first_sc_checked;
	u8 has_i_frame;
	u8 config_bufmgr_done;
	u32 max_reference_size;
	u32 decode_pic_count;
	u32 reflist_error_count;
	int start_search_pos;
	u32 reg_iqidct_control;
	bool reg_iqidct_control_init_flag;
	u32 reg_vcop_ctrl_reg;
	u32 reg_rv_ai_mb_count;
	u32 vld_dec_control;
	struct vframe_s vframe_dummy;

	unsigned char buffer_empty_flag;
	u32 curr_pic_offset;
	u32 frame_width;
	u32 frame_height;
	u32 src_w;
	u32 src_h;
	u32 crop_top;
	u32 crop_bottom;
	u32 crop_left;
	u32 crop_right;
	u32 frame_dur;
	u32 frame_prog;
	u32 frame_packing_type;

	struct vframe_chunk_s *chunk;

	u32 stat;
	unsigned long buf_start;
	u32 buf_offset;
	u32 buf_size;
	u32 pts_outside;
	u32 sync_outside;
	u32 vh264_ratio;
	u32 vh264_rotation;
	u32 use_idr_framerate;

	u32 seq_info;
	u32 seq_info2;
	u32 seq_info3;
	u32 video_signal_from_vui; /*to do .. */
	u32 timing_info_present_flag;
	u32 fixed_frame_rate_flag;
	u32 bitstream_restriction_flag;
	u32 num_reorder_frames;
	u32 max_dec_frame_buffering;
	u32 iframe_count;
	u32 aspect_ratio_info;
	u32 num_units_in_tick;
	u32 time_scale;
	u32 h264_ar;
	bool h264_first_valid_pts_ready;
	u32 h264pts1;
	u32 h264pts2;
	u32 pts_duration;
	u32 h264_pts_count;
	u32 duration_from_pts_done;
	u32 pts_unstable;
	u32 unstable_pts;
	u32 last_checkout_pts;
	u32 max_refer_buf;

	s32 vh264_stream_switching_state;
	struct vframe_s *p_last_vf;
	u32 last_pts;
	u32 last_pts_remainder;
	u32 last_duration;
	u32 last_mb_width, last_mb_height;
	bool check_pts_discontinue;
	bool pts_discontinue;
	u32 wait_buffer_counter;
	u32 first_offset;
	u32 first_pts;
	u64 first_pts64;
	bool first_pts_cached;
	u64 last_pts64;

	uint error_recovery_mode;
	uint mb_total;
	uint mb_width;
	uint mb_height;
	uint mb_width_hevc;
	uint mb_height_hevc;

	uint i_only;
	int skip_frame_count;
	bool no_poc_reorder_flag;
	bool send_error_frame_flag;
	dma_addr_t mc_dma_handle;
	void *mc_cpu_addr;
	int vh264_reset;

	atomic_t vh264_active;

	struct dec_sysinfo vh264_amstream_dec_info;

	int dec_result;
	int multi_frame_unfinish; // for v4l res_change in one-packet of multi frames  and  next dirty frame post 0x22 or 0x12
	u32 timeout_processing;
	struct work_struct work;
	struct work_struct notify_work;
	struct work_struct timeout_work;
	void (*vdec_cb)(struct vdec_s *, void *, int);
	void *vdec_cb_arg;

	struct timer_list check_timer;

	unsigned int last_frame_time;
	atomic_t vf_pre_count;
	atomic_t vf_get_count;
	atomic_t vf_put_count;

	/* timeout handle */
	unsigned long int start_process_time;
	unsigned int last_mby_mbx;
	unsigned int last_vld_level;
	unsigned int decode_timeout_count;
	unsigned int timeout_num;
	unsigned int search_dataempty_num;
	unsigned int decode_timeout_num;
	unsigned int decode_dataempty_num;
	unsigned int buffer_empty_recover_num;

	unsigned get_data_count;
	unsigned get_data_start_time;

	/*log*/
	unsigned int packet_write_success_count;
	unsigned int packet_write_EAGAIN_count;
	unsigned int packet_write_ENOMEM_count;
	unsigned int packet_write_EFAULT_count;
	unsigned int total_read_size_pre;
	unsigned int total_read_size;
	unsigned int frame_count_pre;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	u8 switch_dvlayer_flag;
	u8 got_valid_nal;
#endif
	u8 eos;
	u8 data_flag;
	u32 no_error_count;
	u32 no_error_i_count;
	/* NODISP_FLAG */
	u8 dec_flag;

	u32 ucode_pause_pos;

	u8 reset_bufmgr_flag;
	u32 reset_bufmgr_count;
	ulong timeout;
	u32 timeout_flag;
	u32 cfg_param1;
	u32 cfg_param2;
	u32 cfg_param3;
	u32 cfg_param4;
	int valve_count;
	u8 next_again_flag;
	u32 pre_parser_wr_ptr;
	struct firmware_s *fw;
	struct firmware_s *fw_mmu;
#ifdef MH264_USERDATA_ENABLE
	/*user data*/
	struct mutex userdata_mutex;
	struct mh264_userdata_info_t userdata_info;
	struct mh264_userdata_record_t ud_record;
	int wait_for_udr_send;
#endif
	u32 no_mem_count;
	u32 canvas_mode;
	bool is_used_v4l;
	void *v4l2_ctx;
	bool v4l_params_parsed;
	bool dw_para_set_flag;
	u32 reg_g_status;
	struct mutex chunks_mutex;
	int need_cache_size;
	u64 sc_start_time;
	u8 frmbase_cont_flag;
	struct vframe_qos_s vframe_qos;
	int frameinfo_enable;
	bool first_head_check_flag;
	unsigned int height_aspect_ratio;
	unsigned int width_aspect_ratio;
	unsigned int first_i_policy;
	u32 reorder_dpb_size_margin;
	bool wait_reset_done_flag;
#ifdef DETECT_WRONG_MULTI_SLICE
	unsigned int multi_slice_pic_check_count;
	/* multi_slice_pic_flag:
		0, unknown;
		1, single slice;
		2, multi slice
	*/
	unsigned int multi_slice_pic_flag;
	unsigned int picture_slice_count;
	unsigned int cur_picture_slice_count;
	unsigned char force_slice_as_picture_flag;
	unsigned int last_picture_slice_count;
	unsigned int first_pre_frame_num;
#endif
	u32 res_ch_flag;
	u32 b_frame_error_count;
	struct vdec_info gvs;
	u32 kpi_first_i_comming;
	u32 kpi_first_i_decoded;
	int sidebind_type;
	int sidebind_channel_id;
	u32 low_latency_mode;
	int ip_field_error_count;
	int buffer_wrap[BUFSPEC_POOL_SIZE];
	int loop_flag;
	int loop_last_poc;
	bool enable_fence;
	int fence_usage;
	bool discard_dv_data;
	u32 metadata_config_flag;
	int vdec_pg_enable_flag;
	u32 save_reg_f;
	u32 start_bit_cnt;
	u32 right_frame_count;
	u32 wrong_frame_count;
	u32 error_frame_width;
	u32 error_frame_height;
	struct aml_buf *aml_buf;
	struct vdec_fence_vf_t fence_vf_s;
	struct mutex fence_mutex;
	u32 no_decoder_buffer_flag;
	u32 video_signal_type;
	u32 error_proc_policy;
	struct trace_decoder_name trace;
	bool high_bandwidth_flag;
	struct afbc_buf  afbc_buf_table[BUF_FBC_NUM_MAX];
	ulong lmem_phy_handle;
	ulong aux_mem_handle;
	ulong frame_mmu_map_handle;
	ulong mc_cpu_handle;
	struct mutex pic_mutex;
	u32 dpb_frames_bak;
	u32 dpb_margin_bak;
	bool reset_flags;
	u32 is_interlace;
	u8 bufmgr_err_flag;
	u32 chunk_size; // 1.chunk->size: one package data size.  2.chunk_size: the reserved(left) size of chunk->size, mainly for one-package-multi-frame.
	u32 chunk_offset;
	u32 consume_byte;
	u32 reserved_byte;
	u32 sei_present_flag;
	int v4l_duration;
	vdec_spinlock_t tlock;
	int last_dur;
	struct mh264_csd_main_info_t old_csd_info;
	u32 old_csd_info_check_count;
	unsigned long mask;
	u32 csd_error_flag;
	bool csd_restore_flag;
	u32 csd_restore_timeout_num;
	u32 mb_count_threshold;
	u32 stream_size;
	u32 status_report_count;  //for multi frames in once run isr status count
	u32 multi_frame_in_run;   //multi frames in once run flag
	enum FenceModeBufStatus fence_mode_buf_status;
	bool time_bandwidth_flag;
	struct res_info last_res_info;
	struct res_info report_res_info;
	u32 res_change_need_double_check;
	u32 csd_info_count;
	u32 field;
	u32 bForceInterlace;
	int overscan_info_present_flag;
	int overscan_appropriate_flag;
	bool unsupport_format;
	bool init_set_dw_flag;

	u8  afd_buf_bak[AFD_BUF_LEN_MAX];
	u32 afd_size_bak;
};

int dpb_debug(void *hw, int debug_flag, enum print_mode mode, const char *fmt, ...)
{
	struct vdec_h264_hw_s *hevc = (struct vdec_h264_hw_s *)hw;
	struct aml_vcodec_ctx *ctx = NULL;

	if (hevc == NULL ||
		((h264_debug_flag & debug_flag) &&
		((1 << hevc->id) & h264_debug_mask))
		|| (debug_flag == PRINT_FLAG_ERROR)) {
		unsigned char *buf = kzalloc(512, GFP_ATOMIC);
		int len = 0;
		va_list args;

		if (!buf)
			return 0;

		va_start(args, fmt);
		if (hevc) {
			ctx = hevc->v4l2_ctx;
			len = sprintf(buf, "[%d]: %d: ", ctx->id, hevc->id);
		}
		if (mode == print_err)
			len += sprintf(buf + len, "[ERR]: ");
		vsnprintf(buf + len, 512-len, fmt, args);
		if (mode == print_debug)
			pr_debug("%s", buf);
		else
			pr_info("%s", buf);
		va_end(args);
		kfree(buf);
	}
	return 0;
}

int dpb_print_cont(void *hw, int debug_flag, const char *fmt, ...)
{
	struct vdec_h264_hw_s *hevc = (struct vdec_h264_hw_s *)hw;
	if (hevc == NULL ||
		((h264_debug_flag & debug_flag) &&
		((1 << hevc->id) & h264_debug_mask))
		|| (debug_flag == PRINT_FLAG_ERROR)) {
		unsigned char *buf = kzalloc(512, GFP_ATOMIC);
		int len = 0;
		va_list args;

		if (!buf)
			return 0;

		va_start(args, fmt);
		vsnprintf(buf + len, 512-len, fmt, args);
		pr_cont("%s", buf);
		va_end(args);
		kfree(buf);
	}
	return 0;
}


#define TIMEOUT_INIT 0
#define TIMEOUT_PROC 1
#define TIMEOUT_DONE 2

static inline ulong h264_timeout_lock(struct vdec_h264_hw_s *hw)
{
	ulong flags;

	vdec_spin_lock_irqsave(&hw->tlock, flags);

	return flags;
}

static inline void h264_timeout_unlock(struct vdec_h264_hw_s *hw, ulong flags)
{
	vdec_spin_unlock_irqrestore(&hw->tlock, flags);
}

static u32 again_threshold;

static void timeout_process(struct vdec_h264_hw_s *hw);
static void dump_bufspec(struct vdec_h264_hw_s *hw, const char *caller);
static void h264_reconfig(struct vdec_h264_hw_s *hw);
static void h264_reset_bufmgr_v4l(struct vdec_s *vdec, int flush_flag, bool reset_flags);
static void vh264_local_init(struct vdec_h264_hw_s *hw, int flush_flag, bool is_reset);
static int vh264_hw_ctx_restore(struct vdec_h264_hw_s *hw);
static int vh264_stop(struct vdec_h264_hw_s *hw);
static s32 vh264_init(struct vdec_h264_hw_s *hw);
static void set_frame_info(struct vdec_h264_hw_s *hw, struct vframe_s *vf,
	u32 index);
#ifdef ERROR_HANDLE_TEST
static void h264_clear_dpb(struct vdec_h264_hw_s *hw);
#endif
static int h264_reset_frame_buffer(struct vdec_h264_hw_s *hw, bool reset_flags);
static void vh264_work_implement(struct vdec_h264_hw_s *hw,
	struct vdec_s *vdec, int from);
static void v4l_vmh264_collect_stream_info(struct vdec_s *vdec,
				struct vdec_h264_hw_s *hw, struct aml_vdec_ps_infos *ps);
static void vdec_fence_release(struct vdec_h264_hw_s *hw,
	struct vdec_sync *sync);
void print_pic_info(struct vdec_h264_hw_s *hw, const char *info,
			struct StorablePicture *pic,
			int slice_type);

#define		H265_PUT_SAO_4K_SET			0x03
#define		H265_ABORT_SAO_4K_SET			0x04
#define		H265_ABORT_SAO_4K_SET_DONE		0x05

#define		SYS_COMMAND			HEVC_ASSIST_SCRATCH_0
#define		H265_CHECK_AXI_INFO_BASE	HEVC_ASSIST_SCRATCH_8
#define		H265_SAO_4K_SET_BASE	HEVC_ASSIST_SCRATCH_9
#define		H265_SAO_4K_SET_COUNT	HEVC_ASSIST_SCRATCH_A

#define H265_DW_NO_SCALE
#define H265_MEM_MAP_MODE 0  /*0:linear 1:32x32 2:64x32*/
#define H265_LOSLESS_COMPRESS_MODE
#define MAX_FRAME_4K_NUM 0x1200
#define MAX_FRAME_8K_NUM ((MAX_FRAME_4K_NUM) * 4)
#define FRAME_MMU_MAP_SIZE  (MAX_FRAME_4K_NUM * 4)

/* 0:linear 1:32x32 2:64x32 ; m8baby test1902 */
static u32 mem_map_mode = H265_MEM_MAP_MODE;

#define MAX_SIZE_4K (4096 * 2304)
#define MAX_SIZE_2K (1920 * 1088)

u32 is_save_buffer_mode(void)
{
	return save_buffer;
}

u32 get_error_proc_policy(struct h264_dpb_stru *p_H264_Dpb)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)p_H264_Dpb->vdec->private;
	return hw->error_proc_policy;
}

static enum ResResult is_oversize(int w, int h)
{
	enum ResResult ret = RES_RET_NORMAL;

	ret = format_resolution_fatal_error(VFORMAT_H264, w, h);
	if (ret != RES_RET_NORMAL)
		return ret;

	if (w < 64 || h < 64)
		return RES_RET_ABNORMAL;

	return RES_RET_NORMAL;
}

void pic_mutex_lock(struct h264_dpb_stru *p_H264_Dpb)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)p_H264_Dpb->vdec->private;
	mutex_lock(&hw->pic_mutex);
}

void pic_mutex_unlock(struct h264_dpb_stru *p_H264_Dpb)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)p_H264_Dpb->vdec->private;
	mutex_unlock(&hw->pic_mutex);
}

static int is_crop_valid(struct vdec_h264_hw_s *hw, int mb_width, int mb_height, u32 param2, u32 *p_crop_right, u32 *p_crop_bottom)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int sub_width_c = 0, sub_height_c = 0;
	int frame_width = 0, frame_height = 0;
	unsigned int frame_mbs_only_flag;
	unsigned int chroma_format_idc;
	unsigned int crop_bottom, crop_right;
	hw->seq_info = param2;

	/*crop*/
	/* AV_SCRATCH_2
	   bit 15: frame_mbs_only_flag
	   bit 13-14: chroma_format_idc */
	frame_mbs_only_flag = (hw->seq_info >> 15) & 0x01;
	p_H264_Dpb->chroma_format_idc = (hw->seq_info >> 13) & 0x03;
	if (p_H264_Dpb->mSPS.profile_idc != 100 &&
		p_H264_Dpb->mSPS.profile_idc != 110 &&
		p_H264_Dpb->mSPS.profile_idc != 122 &&
		p_H264_Dpb->mSPS.profile_idc != 144) {
		p_H264_Dpb->chroma_format_idc = 1;
	}
	chroma_format_idc = p_H264_Dpb->chroma_format_idc;

	/* @AV_SCRATCH_6.31-16 =  (left  << 8 | right ) << 1
	   @AV_SCRATCH_6.15-0	=  (top << 8  | bottom ) <<
	   (2 - frame_mbs_only_flag) */

	switch (chroma_format_idc) {
		case 1:
			sub_width_c = 2;
			sub_height_c = 2;
			break;

		case 2:
			sub_width_c = 2;
			sub_height_c = 1;
			break;

		case 3:
			sub_width_c = 1;
			sub_height_c = 1;
			break;

		default:
			break;
	}

	if (chroma_format_idc == 0) {
		crop_right = p_H264_Dpb->frame_crop_right_offset;
		crop_bottom = p_H264_Dpb->frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);
	} else {
		crop_right = sub_width_c * p_H264_Dpb->frame_crop_right_offset;
		crop_bottom = sub_height_c * p_H264_Dpb->frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);
	}

	frame_width = mb_width << 4;
	frame_height = mb_height << 4;

	*p_crop_right = crop_right;
	*p_crop_bottom = crop_bottom;

	if (crop_right < 0 || crop_bottom < 0 || frame_width <= crop_right || frame_height <= crop_bottom) {
		dpb_print(hw, 0,
			"%s(), %d, invalid crop, crop_right:%d, crop_bottom:%d\n", __FUNCTION__, __LINE__, crop_right, crop_bottom);
		return false;
	}
	return true;
}

static enum ResResult is_base_csd_valid(struct vdec_h264_hw_s *hw, u32 param4)
{
	int profile_idc, level_idc, max_reference_size;
	u32 reg_val = param4;
	int max_support_level_idc;
	profile_idc = hw->dpb.mSPS.profile_idc;
	level_idc = reg_val & 0xff;
	max_reference_size = (reg_val >> 8) & 0xff;

	//firstly check error data with more data
	if (profile_idc < FREXT_CAVLC444 || profile_idc > STEREO_HIGH) {
		dpb_print(hw, 0,
			"%s, %d, invalid profile_idc, profile_idc:%d\n", __FUNCTION__, __LINE__, profile_idc);
		return RES_RET_ABNORMAL;
	}
	if (level_idc < 9 || level_idc > 62) {
		dpb_print(hw, 0,
			"%s, %d, invalid level_idc, level_idc:%d\n", __FUNCTION__, __LINE__, level_idc);
		return RES_RET_ABNORMAL;
	}
	if (max_reference_size < 0 || max_reference_size > 16) { // only I-frame in stream, the max_reference_size may be 0.
		dpb_print(hw, 0,
			"%s, %d, invalid max_reference_size, max_reference_size:%d\n", __FUNCTION__, __LINE__, max_reference_size);
		return RES_RET_ABNORMAL;
	}
	if ((hw->dpb.bit_depth_luma < 8 || hw->dpb.bit_depth_luma > 12) ||
		(hw->dpb.bit_depth_chroma < 8 || hw->dpb.bit_depth_chroma > 12)) {
		dpb_print(hw, 0,
			"%s, %d, invalid bit_depth, bit_depth_luma:%d, bit_depth_chroma:%d\n", __FUNCTION__, __LINE__, hw->dpb.bit_depth_luma, hw->dpb.bit_depth_chroma);
		return RES_RET_ABNORMAL;
	}

	//then check oversize data
	max_support_level_idc = force_max_level_idc_52 ? 52 : get_codec_support_level(VFORMAT_H264);
	if (level_idc > max_support_level_idc) {
		dpb_print(hw, 0,
			"%s, %d, unsupport oversize level_idc, level_idc:%d > max_level_idc:%d\n", __FUNCTION__, __LINE__, level_idc, max_support_level_idc);
		return RES_RET_OVERSIZE;
	}
	if (hw->dpb.bit_depth_luma != 8 || hw->dpb.bit_depth_chroma != 8) {
		dpb_print(hw, 0,
			"%s, %d, unsupport oversize bit_depth, bit_depth_luma:%d, bit_depth_chroma:%d\n", __FUNCTION__, __LINE__, hw->dpb.bit_depth_luma, hw->dpb.bit_depth_chroma);
		return RES_RET_OVERSIZE;
	}

	return RES_RET_NORMAL;
}

static enum ResResult is_csd_valid(struct vdec_h264_hw_s *hw, int mb_width, int mb_height, u32 param2, u32 param4) {
	struct vdec_s *vdec = hw_to_vdec(hw);
	int over_size = RES_RET_NORMAL;
	int crop_valid = 0;
	int base_csd_valid = RES_RET_NORMAL;
	struct mh264_csd_main_info_t curr_info;
	int check_count_thres_hold = vdec_stream_based(vdec) ?
		CSD_OVERSIZE_CHECK_COUNT_STREAM_MODE : CSD_OVERSIZE_CHECK_COUNT_FRAME_MODE;

	if (mb_width <= 0 || mb_height <= 0)
		return RES_RET_ABNORMAL;

	base_csd_valid = is_base_csd_valid(hw, param4);
	if (base_csd_valid != RES_RET_NORMAL)
		return base_csd_valid;
	curr_info.frame_width = mb_width << 4;
	curr_info.frame_height = mb_height << 4;
	over_size = is_oversize(curr_info.frame_width, curr_info.frame_height);
	crop_valid = is_crop_valid(hw, mb_width, mb_height, param2, &curr_info.crop_right, &curr_info.crop_bottom);

	if (!crop_valid)
		return RES_RET_ABNORMAL;

	if (over_size == RES_RET_NORMAL)
		return RES_RET_NORMAL;

	if (over_size == RES_RET_OVERSIZE) {
		if (hw->old_csd_info_check_count == 0) {
			hw->old_csd_info_check_count++;
			memcpy(&hw->old_csd_info, &curr_info, sizeof(struct mh264_csd_main_info_t));
		} else {
			if (!memcmp(&hw->old_csd_info, &curr_info, sizeof(struct mh264_csd_main_info_t)))
				hw->old_csd_info_check_count++;
			else {
				hw->old_csd_info_check_count = 1; // reset to 0+1
				memcpy(&hw->old_csd_info, &curr_info, sizeof(struct mh264_csd_main_info_t));
			}
		}

		if (hw->old_csd_info_check_count >= check_count_thres_hold)
			return RES_RET_OVERSIZE;

		return RES_RET_ABNORMAL;
	}

	return RES_RET_ABNORMAL;
}

static void vmh264_udc_fill_vpts(struct vdec_h264_hw_s *hw,
						int frame_type,
						u32 vpts,
						u64 vpts_64,
						u32 vpts_valid);
static int  compute_losless_comp_body_size(int width,
	int height, bool is_bit_depth_10);
static int  compute_losless_comp_header_size(int width, int height);

static int check_force_interlace(struct vdec_h264_hw_s *hw, int width, int height);


#if 0
static struct aml_buf *index_to_afbc_aml_buf(struct vdec_h264_hw_s *hw, int index)
{
	int i;
	for (i = 0; i < BUF_FBC_NUM_MAX; i++) {
		if (hw->buffer_spec[index].cma_alloc_addr
			== hw->afbc_buf_table[i].fb) {
			dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
				"cur fb idx mmu %d\n",
				i);
			break;
		}
	}

	return (struct aml_buf *)hw->afbc_buf_table[index].fb;
}
#endif

static struct aml_buf *index_to_afbc_aml_buf(struct vdec_h264_hw_s *hw, int index)
{
	return (struct aml_buf *)hw->buffer_spec[index].cma_alloc_addr;
}

static int get_double_write_mode(struct vdec_h264_hw_s *hw)
{
	u32 dw = 0x1;

	vdec_v4l_get_dw_mode(hw->v4l2_ctx, &dw);

	return dw;
}

static int hevc_alloc_mmu(struct vdec_h264_hw_s *hw,
			 int pic_idx,
			 u32 *mmu_index_adr)
{
	struct aml_buf *aml_buf = index_to_afbc_aml_buf(hw, pic_idx);

	if (get_double_write_mode(hw) == 0x10)
		return 0;

	return decoder_mmu_box_alloc_idx(
			aml_buf->fbc->mmu,
			aml_buf->fbc->index,
			aml_buf->fbc->frame_size,
			mmu_index_adr);
}

static int compute_losless_comp_body_size(int width,
					int height, bool is_bit_depth_10)
{
	int width_x64;
	int height_x32;
	int bsize;

	width_x64 = width + 63;
	width_x64 >>= 6;

	height_x32 = height + 31;
	height_x32 >>= 5;

#ifdef H264_MMU
	bsize = (is_bit_depth_10 ? 4096 : 3264) * width_x64*height_x32;
#else
	bsize = (is_bit_depth_10 ? 4096 : 3072) * width_x64*height_x32;
#endif
	return bsize;
}

static int compute_losless_comp_header_size(int width, int height)
{
	int width_x64;
	int width_x128;
	int height_x64;
	int hsize;

	width_x64 = width + 63;
	width_x64 >>= 6;

	width_x128 = width + 127;
	width_x128 >>= 7;

	height_x64 = height + 63;
	height_x64 >>= 6;

#ifdef H264_MMU
	hsize = 128*width_x64*height_x64;
#else
	hsize = 32*width_x128*height_x64;
#endif
	return  hsize;
}

static int get_dw_size(struct vdec_h264_hw_s *hw, u32 *pdw_buffer_size_u_v_h)
{
	int pic_width, pic_height;
	int lcu_size_log = 4;
	int lcu_size = 1 << lcu_size_log;
	int dw_buf_size;
	u32 dw_buffer_size_u_v;
	u32 dw_buffer_size_u_v_h;
	int dw_mode = get_double_write_mode(hw);

	pic_width = hw->src_w;
	pic_height = hw->src_h;

	if (dw_mode) {
		int pic_width_dw = pic_width /
			get_double_write_ratio(dw_mode);
		int pic_height_dw = pic_height /
			get_double_write_ratio(dw_mode);

		int pic_width_lcu_dw = (pic_width_dw % lcu_size) ?
			(pic_width_dw >> lcu_size_log) + 1 :
			pic_width_dw >> lcu_size_log;
		int pic_height_lcu_dw = (pic_height_dw % lcu_size) ?
			(pic_height_dw >> lcu_size_log) + 1 :
			pic_height_dw >> lcu_size_log;
		int lcu_total_dw = pic_width_lcu_dw * pic_height_lcu_dw;


		dw_buffer_size_u_v = ((lcu_total_dw << lcu_size_log) << lcu_size_log) >> 1;
		dw_buffer_size_u_v_h = (dw_buffer_size_u_v + 0xffff) >> 16;
		/*64k alignment*/
		dw_buf_size = ((dw_buffer_size_u_v_h << 16) * 3);
		*pdw_buffer_size_u_v_h = dw_buffer_size_u_v_h;
	} else {
		*pdw_buffer_size_u_v_h = 0;
		dw_buf_size = 0;
	}

	return dw_buf_size;
}

static void hevc_mcr_config_canv2axitbl(struct vdec_h264_hw_s *hw, int restore)
{
	int i, size;
	u32   canvas_addr;
	unsigned long maddr;
	int     num_buff = hw->dpb.mDPB.size;
	int dw_size = 0;
	u32 dw_buffer_size_u_v_h;
	int dw_mode =  get_double_write_mode(hw);

	canvas_addr = ANC0_CANVAS_ADDR;
	for (i = 0; i < num_buff; i++) {
		if (is_vdec_hevc_combine())
			WRITE_VREG((canvas_addr + i), (i << 1) | (i << 9) | (i << 17));
		else
			WRITE_VREG((canvas_addr + i), i | (i << 8) | (i << 16));
	}

	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x1 << 1) | (0x1 << 2));
	size = hw->losless_comp_body_size + hw->losless_comp_header_size;


	dw_size = get_dw_size(hw, &dw_buffer_size_u_v_h);
	size += dw_size;
	if (size > 0)
		size += 0x10000;

	dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
		"dw_buffer_size_u_v_h = %d, dw_size = 0x%x, size = 0x%x\n",
		dw_buffer_size_u_v_h, dw_size, size);

	dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
		"body_size = %d, header_size = %d, body_size_sao = %d\n",
				hw->losless_comp_body_size,
				hw->losless_comp_header_size,
				hw->losless_comp_body_size_sao);

	mutex_lock(&hw->bufspec_lock);
	for (i = 0; i < num_buff; i++) {

		maddr = hw->buffer_spec[i].alloc_header_addr;
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,  maddr >> 5);
		dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
			"%s : canvas: %d  axiaddr:%x size 0x%x\n",
			__func__, i, (u32)maddr, size);

		if (dw_mode) {
			hw->buffer_spec[i].dw_y_adr = hw->buffer_spec[i].y_addr;
			hw->buffer_spec[i].dw_u_v_adr = hw->buffer_spec[i].u_addr;
		}
	}
	mutex_unlock(&hw->bufspec_lock);

	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);

	WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR, (0 << 8) | (0<<1) | 1);
	for (i = 0; i < 32; i++)
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR, 0);
	return;
}

static void hevc_mcr_config_mc_ref(struct vdec_h264_hw_s *hw)
{
	u32 i;
	u32 ref_canv;
	struct Slice *pSlice = &(hw->dpb.mSlice);
	/*REFLIST[0]*/
	for (i = 0; i < (unsigned int)(pSlice->listXsize[0]); i++) {
		struct StorablePicture *ref = pSlice->listX[0][i];
		if (ref == NULL)
			return;
		WRITE_VREG(CURR_CANVAS_CTRL, ref->buf_spec_num<<24);
		if (is_vdec_hevc_combine())
			ref_canv = (READ_VREG(CURR_CANVAS_CTRL)&0xffffff) >> 1;
		else
			ref_canv = READ_VREG(CURR_CANVAS_CTRL)&0xffffff;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
					(ref->buf_spec_num & 0x3f) << 8);
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR, ref_canv);
	}
	/*REFLIST[1]*/
	for (i = 0; i < (unsigned int)(pSlice->listXsize[1]); i++) {
		struct StorablePicture *ref = pSlice->listX[1][i];
		if (ref == NULL)
			return;
		WRITE_VREG(CURR_CANVAS_CTRL, ref->buf_spec_num<<24);
		if (is_vdec_hevc_combine())
			ref_canv = (READ_VREG(CURR_CANVAS_CTRL)&0xffffff) >> 1;
		else
			ref_canv = READ_VREG(CURR_CANVAS_CTRL)&0xffffff;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
					(ref->buf_spec_num & 0x3f) << 8);
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR, ref_canv);
	}
	return;
}

static void hevc_mcr_config_mcrcc(struct vdec_h264_hw_s *hw)
{
	u32 rdata32;
	u32 rdata32_2;
	u32 slice_type;
	struct StorablePicture *ref;
	struct Slice *pSlice;
	slice_type = hw->dpb.mSlice.slice_type;
	pSlice = &(hw->dpb.mSlice);
	WRITE_VREG(HEVCD_MCRCC_CTL1, 0x2);
	if (slice_type == I_SLICE) {
		WRITE_VREG(HEVCD_MCRCC_CTL1, 0x0);
		return;
	}
	if (slice_type == B_SLICE) {
		ref = pSlice->listX[0][0];
		if (ref == NULL)
			return;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
				((ref->buf_spec_num & 0x3f) << 8));
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);

		ref = pSlice->listX[1][0];
		if (ref == NULL)
			return;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			((ref->buf_spec_num & 0x3f) << 8));
		rdata32_2 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32_2 = rdata32_2 & 0xffff;
		rdata32_2 = rdata32_2 | (rdata32_2 << 16);
		if (rdata32 == rdata32_2) {
			ref = pSlice->listX[1][1];
			if (ref == NULL)
				return;
			WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
				((ref->buf_spec_num & 0x3f) << 8));
			rdata32_2 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
			rdata32_2 = rdata32_2 & 0xffff;
			rdata32_2 = rdata32_2 | (rdata32_2 << 16);
		}
		WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32_2);
	} else { /*P-PIC*/
		ref = pSlice->listX[0][0];
		if (ref == NULL)
			return;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
				((ref->buf_spec_num & 0x3f) << 8));
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL2, rdata32);

		ref = pSlice->listX[0][1];
		if (ref == NULL)
			return;
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
				((ref->buf_spec_num & 0x3f) << 8));
		rdata32 = READ_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR);
		rdata32 = rdata32 & 0xffff;
		rdata32 = rdata32 | (rdata32 << 16);
		WRITE_VREG(HEVCD_MCRCC_CTL3, rdata32);
	}
	WRITE_VREG(HEVCD_MCRCC_CTL1, 0xff0);
	return;
}


static void hevc_mcr_sao_global_hw_init(struct vdec_h264_hw_s *hw,
		u32 width, u32 height) {
	u32 data32;
	u32 lcu_x_num, lcu_y_num;
	u32 lcu_total;
	u32 mc_buffer_size_u_v;
	u32 mc_buffer_size_u_v_h;
	int  dw_mode = get_double_write_mode(hw);
	struct aml_vcodec_ctx * v4l2_ctx = hw->v4l2_ctx;

	// width need to be round to 64 pixel -- case0260 1/10/2020
	lcu_x_num = (((width + 63) >> 6) << 2);
	lcu_y_num = (height + 15) >> 4;
	lcu_total = lcu_x_num * lcu_y_num;

	hw->mc_buffer_size_u_v = mc_buffer_size_u_v = lcu_total*16*16/2;
	hw->mc_buffer_size_u_v_h =
		mc_buffer_size_u_v_h = (mc_buffer_size_u_v + 0xffff)>>16;

	hw->losless_comp_body_size = 0;

	hw->losless_comp_body_size_sao =
			compute_losless_comp_body_size(width, height, 0);
	hw->losless_comp_header_size =
			compute_losless_comp_header_size(width, height);

	if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T6W) ||
		(get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_S6)) {
		WRITE_VREG(HEVCD_IPP_DYN_CACHE, 0x2b);
	}

	WRITE_VREG(HEVCD_IPP_TOP_CNTL, 0x1); /*sw reset ipp10b_top*/
	WRITE_VREG(HEVCD_IPP_TOP_CNTL, 0x0); /*sw reset ipp10b_top*/

	/* setup lcu_size = 16*/
	WRITE_VREG(HEVCD_IPP_TOP_LCUCONFIG, 16); /*set lcu size = 16*/
	/*pic_width/pic_height*/
	WRITE_VREG(HEVCD_IPP_TOP_FRMCONFIG,
		(height & 0xffff) << 16 | (width & 0xffff));
	/* bitdepth_luma = 8*/
	/* bitdepth_chroma = 8*/
	WRITE_VREG(HEVCD_IPP_BITDEPTH_CONFIG, 0x0);/*set bit-depth 8 */

#ifdef H265_LOSLESS_COMPRESS_MODE
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, (0x1 << 4));
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL2, 0x0);
#else
	WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 0x1 << 31);
#endif
	data32 = READ_VREG(HEVCD_IPP_AXIIF_CONFIG);
	data32 &= (~0x30);
	data32 |= (hw->canvas_mode << 4);
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);

	WRITE_VREG(HEVCD_MPP_DECOMP_CTL3,
			(0x80 << 20) | (0x80 << 10) | (0xff));

	WRITE_VREG(HEVCD_MPP_VDEC_MCR_CTL, 0x1 | (0x1 << 4));

	/*comfig vdec:h264:mdec to use hevc mcr/mcrcc/decomp*/
	WRITE_VREG(MDEC_PIC_DC_MUX_CTRL,
			READ_VREG(MDEC_PIC_DC_MUX_CTRL) | 0x1 << 31);
	/* ipp_enable*/
	WRITE_VREG(HEVCD_IPP_TOP_CNTL, 0x1 << 1);

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
		WRITE_VREG(HEVC_DBLK_CFG1, 0x2); // set ctusize==16
		WRITE_VREG(HEVC_DBLK_CFG2, ((height & 0xffff)<<16) | (width & 0xffff));
		if (dw_mode & 0x10)
			WRITE_VREG(HEVC_DBLK_CFGB, 0x40405603);
		else if (dw_mode)
			WRITE_VREG(HEVC_DBLK_CFGB, 0x40405703);
		else
			WRITE_VREG(HEVC_DBLK_CFGB, 0x40405503);
	}

	data32 = READ_VREG(HEVC_SAO_CTRL0);
	data32 &= (~0xf);
	data32 |= 0x4;
	WRITE_VREG(HEVC_SAO_CTRL0, data32);
	WRITE_VREG(HEVC_SAO_PIC_SIZE, (height & 0xffff) << 16 |
			(width & 0xffff));
	data32 = ((lcu_x_num-1) | (lcu_y_num-1) << 16);

	WRITE_VREG(HEVC_SAO_PIC_SIZE_LCU, data32);
	data32  =  (lcu_x_num  | lcu_y_num << 16);
	WRITE_VREG(HEVC_SAO_TILE_SIZE_LCU, data32);
	data32 = (mc_buffer_size_u_v_h << 16) << 1;
	WRITE_VREG(HEVC_SAO_Y_LENGTH, data32);
	data32 = (mc_buffer_size_u_v_h << 16);
	WRITE_VREG(HEVC_SAO_C_LENGTH, data32);

	data32 = READ_VREG(HEVC_SAO_CTRL1);
	data32 &= (~0x3000);
	data32 &= (~0xff0);
	data32 |= endian;	/* Big-Endian per 64-bit */

	/* swap uv */
	if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV21) ||
		(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV21M))
		data32 &= ~(1 << 8); /* NV21 */
	else
		data32 |= (1 << 8); /* NV12 */

	data32 &= (~(3 << 14));
	if (is_hevc_align32(hw->canvas_mode)) {
		data32 |= (1 << 14);
	} else {
		data32 |= (2 << 14); /* line align with 64*/
	}

	if (hw->mmu_enable && (dw_mode & 0x10))
		data32 |= ((hw->canvas_mode << 12) |1);
	else if (hw->mmu_enable && dw_mode)
		data32 |= ((hw->canvas_mode << 12));
	else
		data32 |= ((hw->canvas_mode << 12)|2);

	/*
	*  [31:24] ar_fifo1_axi_thread
	*  [23:16] ar_fifo0_axi_thread
	*  [15:14] axi_linealign, 0-16bytes, 1-32bytes, 2-64bytes
	*  [13:12] axi_aformat, 0-Linear, 1-32x32, 2-64x32
	*  [11:08] axi_lendian_C
	*  [07:04] axi_lendian_Y
	*  [3]	   reserved
	*  [2]	   clk_forceon
	*  [1]	   dw_disable:disable double write output
	*  [0]	   cm_disable:disable compress output
	*/
	WRITE_VREG(HEVC_SAO_CTRL1, data32);

#ifdef H265_DW_NO_SCALE
	WRITE_VREG(HEVC_SAO_CTRL5, READ_VREG(HEVC_SAO_CTRL5) & ~(0xff << 16));
	if (hw->mmu_enable && dw_mode) {
		data32 = READ_VREG(HEVC_SAO_CTRL5);
		data32 &= (~(0xff << 16));
		if (dw_mode == 2 ||
			dw_mode == 3)
			data32 |= (0xff<<16);
		else if (dw_mode == 4)
			data32 |= (0x33<<16);
		WRITE_VREG(HEVC_SAO_CTRL5, data32);
	}
#endif

#ifdef H265_LOSLESS_COMPRESS_MODE
	data32 = READ_VREG(HEVC_SAO_CTRL5);
	data32 |= (1<<9); /*8-bit smem-mode*/
	WRITE_VREG(HEVC_SAO_CTRL5, data32);

	WRITE_VREG(HEVC_CM_BODY_LENGTH, hw->losless_comp_body_size_sao);
	WRITE_VREG(HEVC_CM_HEADER_OFFSET, hw->losless_comp_body_size);
	WRITE_VREG(HEVC_CM_HEADER_LENGTH, hw->losless_comp_header_size);
#endif

#ifdef H265_LOSLESS_COMPRESS_MODE
	WRITE_VREG(HEVC_SAO_CTRL9, READ_VREG(HEVC_SAO_CTRL9) | (0x1 << 1));
	WRITE_VREG(HEVC_SAO_CTRL5, READ_VREG(HEVC_SAO_CTRL5) | (0x1 << 10));
#endif

	WRITE_VREG(HEVC_SAO_CTRL9, READ_VREG(HEVC_SAO_CTRL9) | 0x1 << 7);

	memset(hw->frame_mmu_map_addr, 0, FRAME_MMU_MAP_SIZE);

	WRITE_VREG(MDEC_EXTIF_CFG0, hw->extif_addr);
	WRITE_VREG(MDEC_EXTIF_CFG1, 0x80000000);
	return;
}

static void hevc_sao_set_slice_type(struct vdec_h264_hw_s *hw,
		u32 is_new_pic, u32 is_idr)
{
	hw->is_new_pic = is_new_pic;
	hw->is_idr_frame = is_idr;
	return;
}

#ifdef MCRCC_ENABLE

static int mcrcc_hit_rate;
static int mcrcc_bypass_rate;

static void mcrcc_perfcount_reset_mmu(struct vdec_h264_hw_s *hw)
{
	dpb_print(hw, DEBUG_CACHE_HIT_RATE, "[cache_util.c] Entered mcrcc_perfcount_reset_mmu...\n");
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)0x1);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)0x0);
}

static void mcrcc_get_hitrate_mmu(struct vdec_h264_hw_s *hw)
{
	unsigned   tmp;
	unsigned   raw_mcr_cnt;
	unsigned   hit_mcr_cnt;
	unsigned   byp_mcr_cnt_nchoutwin;
	unsigned   byp_mcr_cnt_nchcanv;
	unsigned   hit_mcr_0_cnt;
	unsigned   hit_mcr_1_cnt;
	int      hitrate;
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[cache_util.c] Entered mcrcc_get_hitrate_mmu...\n");

	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x0<<1));
	raw_mcr_cnt = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x1<<1));
	hit_mcr_cnt = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x2<<1));
	byp_mcr_cnt_nchoutwin = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x3<<1));
	byp_mcr_cnt_nchcanv = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);

	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] raw_mcr_cnt: %d\n",raw_mcr_cnt);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] hit_mcr_cnt: %d\n",hit_mcr_cnt);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] byp_mcr_cnt_nchoutwin: %d\n",byp_mcr_cnt_nchoutwin);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] byp_mcr_cnt_nchcanv: %d\n",byp_mcr_cnt_nchcanv);

	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x4<<1));
	tmp = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] miss_mcr_0_cnt: %d\n",tmp);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x5<<1));
	tmp = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] miss_mcr_1_cnt: %d\n",tmp);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x6<<1));
	hit_mcr_0_cnt = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] hit_mcr_0_cnt: %d\n",hit_mcr_0_cnt);
	WRITE_VREG(HEVCD_MCRCC_PERFMON_CTL, (unsigned int)(0x7<<1));
	hit_mcr_1_cnt = READ_VREG(HEVCD_MCRCC_PERFMON_DATA);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] hit_mcr_1_cnt: %d\n",hit_mcr_1_cnt);

	if (raw_mcr_cnt != 0) {
		hitrate = 100 * hit_mcr_0_cnt/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] CANV0_HIT_RATE : %.2f\%\n", hitrate);
		hitrate = 100 * hit_mcr_1_cnt/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] CANV1_HIT_RATE : %.2f\%\n", hitrate);
		hitrate = 100 * byp_mcr_cnt_nchcanv/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] NONCACH_CANV_BYP_RATE : %.2f\%\n", hitrate);
		hitrate = 100 * byp_mcr_cnt_nchoutwin/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] CACHE_OUTWIN_BYP_RATE : %.2f\%\n", hitrate);
	}

	if (raw_mcr_cnt != 0) {
		hitrate = 100 * hit_mcr_cnt/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] MCRCC_HIT_RATE : %.2f\% ( %d / %d )\n", hitrate, hit_mcr_cnt, raw_mcr_cnt);
		hitrate = 100 * (byp_mcr_cnt_nchoutwin + byp_mcr_cnt_nchcanv)/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] MCRCC_BYP_RATE : %.2f ( %d / %d )\%\n", hitrate, byp_mcr_cnt_nchoutwin+byp_mcr_cnt_nchcanv, raw_mcr_cnt);
	} else {
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] MCRCC_HIT_RATE : na\n");
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] MCRCC_BYP_RATE : na\n");
	}


	mcrcc_hit_rate = 100*hit_mcr_cnt/raw_mcr_cnt;
	mcrcc_bypass_rate = 100*(byp_mcr_cnt_nchoutwin + byp_mcr_cnt_nchcanv)/raw_mcr_cnt;
}

static void decomp_perfcount_reset_mmu(struct vdec_h264_hw_s *hw)
{
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[cache_util.c] Entered decomp_perfcount_reset_mmu...\n");
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)0x1);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)0x0);
}

static void decomp_get_hitrate_mmu(struct vdec_h264_hw_s *hw)
{
	unsigned raw_mcr_cnt;
	unsigned hit_mcr_cnt;
	int hitrate;
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[cache_util.c] Entered decomp_get_hitrate_mmu...\n");

	// INFO
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x0<<1));
	raw_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x1<<1));
	hit_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);

	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] hcache_raw_cnt_total: %d\n",raw_mcr_cnt);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] hcache_hit_cnt_total: %d\n",hit_mcr_cnt);

	if (raw_mcr_cnt != 0) {
		hitrate = 100 * hit_mcr_cnt/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] DECOMP_HCACHE_HIT_RATE : %.2f\%\n", hitrate);
	} else {
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] DECOMP_HCACHE_HIT_RATE : na\n");
	}
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x2<<1));
	raw_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x3<<1));
	hit_mcr_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);

	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] dcache_raw_cnt_total: %d\n",raw_mcr_cnt);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] dcache_hit_cnt_total: %d\n",hit_mcr_cnt);

	if (raw_mcr_cnt != 0) {
		hitrate = 100 * hit_mcr_cnt/raw_mcr_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] DECOMP_DCACHE_HIT_RATE : %.2f\%\n", hitrate);

		//hitrate = ((float)hit_mcr_cnt/(float)raw_mcr_cnt);
		//hitrate = (mcrcc_hit_rate + (mcrcc_bypass_rate * hitrate))*100;
		hitrate = mcrcc_hit_rate + (mcrcc_bypass_rate * hit_mcr_cnt/raw_mcr_cnt);
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] MCRCC_DECOMP_DCACHE_EFFECTIVE_HIT_RATE : %.2f\%\n", hitrate);
	} else {
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] DECOMP_DCACHE_HIT_RATE : na\n");
	}
}

static void decomp_get_comprate_mmu(struct vdec_h264_hw_s *hw)
{
	unsigned raw_ucomp_cnt;
	unsigned fast_comp_cnt;
	unsigned slow_comp_cnt;
	int comprate;

	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[cache_util.c] Entered decomp_get_comprate_mmu...\n");

	// INFO
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x4<<1));
	fast_comp_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x5<<1));
	slow_comp_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);
	WRITE_VREG(HEVCD_MPP_DECOMP_PERFMON_CTL, (unsigned int)(0x6<<1));
	raw_ucomp_cnt = READ_VREG(HEVCD_MPP_DECOMP_PERFMON_DATA);

	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] decomp_fast_comp_total: %d\n",fast_comp_cnt);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] decomp_slow_comp_total: %d\n",slow_comp_cnt);
	dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] decomp_raw_uncomp_total: %d\n",raw_ucomp_cnt);

	if (raw_ucomp_cnt != 0) {
		comprate = 100*(fast_comp_cnt + slow_comp_cnt)/raw_ucomp_cnt;
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] DECOMP_COMP_RATIO : %.2f\%\n", comprate);
	} else {
		dpb_print(hw, DEBUG_CACHE_HIT_RATE,"[MCRCC INFO] DECOMP_COMP_RATIO : na\n");
	}
}
#endif

static int hevc_sao_set_pic_buffer(struct vdec_h264_hw_s *hw,
			struct StorablePicture *pic) {
	u32 mc_y_adr;
	u32 mc_u_v_adr;
	u32 dw_y_adr;
	u32 dw_u_v_adr;
	u32 canvas_addr;
	int ret = 0;
	int  dw_mode = get_double_write_mode(hw);
	if (hw->is_new_pic != 1) {
		if (is_vdec_hevc_combine())
			WRITE_VREG(SYS_COMMAND, 0xff);
		return ret;
	}

#ifdef MCRCC_ENABLE
	if (pic->poc > 0) {
		mcrcc_get_hitrate_mmu(hw);
		decomp_get_hitrate_mmu(hw);
		decomp_get_comprate_mmu(hw);
	}
	mcrcc_perfcount_reset_mmu(hw);
	decomp_perfcount_reset_mmu(hw);
#endif

	if (hw->is_idr_frame) {
		/* William TBD */
		memset(hw->frame_mmu_map_addr, 0, FRAME_MMU_MAP_SIZE);
	}

	WRITE_VREG(CURR_CANVAS_CTRL, pic->buf_spec_num << 24);
	canvas_addr = READ_VREG(CURR_CANVAS_CTRL)&0xffffff;
	if (is_vdec_hevc_combine())
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x0 << 1) |
			(0x0 << 2) | ((canvas_addr & 0xff) << 7));
	else
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x0 << 1) |
			(0x0 << 2) | ((canvas_addr & 0xff) << 8));
	mc_y_adr = READ_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA) << 5;
	if (is_vdec_hevc_combine())
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x0 << 1) |
			(0x0 << 2) | (((canvas_addr >> 8) & 0xff) << 7));
	else
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x0 << 1) |
			(0x0 << 2) | (((canvas_addr >> 8) & 0xff) << 8));
	mc_u_v_adr = READ_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA) << 5;
	WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);


	if (dw_mode) {
		dw_y_adr = hw->buffer_spec[pic->buf_spec_num].dw_y_adr;
		dw_u_v_adr = hw->buffer_spec[pic->buf_spec_num].dw_u_v_adr;
	} else {
		dw_y_adr = 0;
		dw_u_v_adr = 0;
	}
#ifdef H265_LOSLESS_COMPRESS_MODE
	if (dw_mode)
		WRITE_VREG(HEVC_SAO_Y_START_ADDR, dw_y_adr);
	WRITE_VREG(HEVC_CM_BODY_START_ADDR, mc_y_adr);
#ifdef H264_MMU
	WRITE_VREG(HEVC_CM_HEADER_START_ADDR, mc_y_adr);
#else
	WRITE_VREG(HEVC_CM_HEADER_START_ADDR,
			(mc_y_adr + hw->losless_comp_body_size));
#endif
#else
	WRITE_VREG(HEVC_SAO_Y_START_ADDR, mc_y_adr);
#endif

#ifndef H265_LOSLESS_COMPRESS_MODE
	WRITE_VREG(HEVC_SAO_C_START_ADDR, mc_u_v_adr);
#else
	if (dw_mode)
		WRITE_VREG(HEVC_SAO_C_START_ADDR, dw_u_v_adr);
#endif

#ifndef LOSLESS_COMPRESS_MODE
	if (dw_mode) {
		WRITE_VREG(HEVC_SAO_Y_WPTR, mc_y_adr);
		WRITE_VREG(HEVC_SAO_C_WPTR, mc_u_v_adr);
	}
#else
	WRITE_VREG(HEVC_SAO_Y_WPTR, dw_y_adr);
	WRITE_VREG(HEVC_SAO_C_WPTR, dw_u_v_adr);
#endif

	ret = hevc_alloc_mmu(hw, pic->buf_spec_num, hw->frame_mmu_map_addr);
	if (ret != 0) {
		dpb_print(hw,
		PRINT_FLAG_MMU_DETAIL, "can't alloc need mmu1,idx %d ret =%d\n",
		pic->buf_spec_num, ret);
		return ret;
	}

	/*Reset SAO + Enable SAO slice_start*/
	if (hw->mmu_enable  && get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A)
		WRITE_VREG(HEVC_DBLK_CFG0, 0x1); // reset buffer32x4 in lpf for every picture
	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_A9) {
		WRITE_VREG(HEVC_SAO_INT_STATUS,
				READ_VREG(HEVC_SAO_INT_STATUS) | 0x1 << 28);
		WRITE_VREG(HEVC_SAO_INT_STATUS,
				READ_VREG(HEVC_SAO_INT_STATUS) | 0x1 << 31);
	}
	/*Send command to hevc-code to supply 4k buffers to sao*/

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_G12A) {
		WRITE_VREG(H265_SAO_4K_SET_BASE, (u32)hw->frame_mmu_map_phy_addr);
		WRITE_VREG(H265_SAO_4K_SET_COUNT, MAX_FRAME_4K_NUM);
	} else
		WRITE_VREG(HEVC_ASSIST_MMU_MAP_ADDR, (u32)hw->frame_mmu_map_phy_addr);
	WRITE_VREG(SYS_COMMAND, H265_PUT_SAO_4K_SET);
	hw->frame_busy = 1;

	return ret;
}

static void  hevc_set_unused_4k_buff_idx(struct vdec_h264_hw_s *hw,
		u32 buf_spec_num) {
	WRITE_VREG(CURR_CANVAS_CTRL, buf_spec_num<<24);
	if (is_vdec_hevc_combine())
		hw->hevc_cur_buf_idx = (READ_VREG(CURR_CANVAS_CTRL)&0xff) >> 1;
	else
		hw->hevc_cur_buf_idx = READ_VREG(CURR_CANVAS_CTRL)&0xff;
	dpb_print(hw,
		PRINT_FLAG_MMU_DETAIL, " %s  cur_buf_idx %d  buf_spec_num %d\n",
		__func__, hw->hevc_cur_buf_idx, buf_spec_num);
	return;
}

static bool vh264_is_mb_decode_complete(struct vdec_h264_hw_s *hw, int mb_count_threshold)
{
	bool ret = true;
	unsigned mby_mbx = READ_VREG(MBY_MBX);
	unsigned mb_total = (hw->seq_info2 >> 8) & 0xffff;
	unsigned mb_width = hw->seq_info2 & 0xff;
	unsigned decode_mb_count = 0;

	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	decode_mb_count = ((mby_mbx & 0xff) * mb_width + (((mby_mbx >> 8) & 0xff) + 1));
	if (decode_mb_count < mb_total * (100 - mb_count_threshold) / 100) {
		ret = false;
	}

	return ret;
}

static void  hevc_set_frame_done(struct vdec_h264_hw_s *hw)
{
	ulong timeout = jiffies + HZ / 10;

	if (hw->dpb.dec_dpb_status == H264_PIC_DATA_DONE &&
		vh264_is_mb_decode_complete(hw, 0)) {
		dpb_print(hw,
			PRINT_FLAG_MMU_DETAIL, "hevc_frame_done...set\n");
		while ((READ_VREG(HEVC_SAO_INT_STATUS) & 0x1) == 0) {
			if (time_after(jiffies, timeout)) {
				dpb_print(hw,
				PRINT_FLAG_MMU_DETAIL, " %s..timeout!\n", __func__);
				break;
			}
		}
		timeout = jiffies + HZ / 10;
		while (READ_VREG(HEVC_CM_CORE_STATUS) & 0x1) {
			if (time_after(jiffies, timeout)) {
				dpb_print(hw,
				PRINT_FLAG_MMU_DETAIL, " %s cm_core..timeout!\n", __func__);
				break;
			}
		}
	}
	WRITE_VREG(HEVC_SAO_INT_STATUS, 0x1);
	hw->frame_done = 1;
	return;
}

extern void buf_ref_process_for_exception(struct vdec_h264_hw_s *hw);

static void release_cur_decoding_buf(struct vdec_h264_hw_s *hw)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	mutex_lock(&hw->pic_mutex);
	if (p_H264_Dpb->mVideo.dec_picture) {
		buf_ref_process_for_exception(hw);
		release_picture(p_H264_Dpb,
			p_H264_Dpb->mVideo.dec_picture);
		p_H264_Dpb->mVideo.dec_picture->data_flag &= ~ERROR_FLAG;
		p_H264_Dpb->mVideo.dec_picture->data_flag &= ~NULL_FLAG;
		p_H264_Dpb->mVideo.dec_picture = NULL;
	}
	mutex_unlock(&hw->pic_mutex);
}

static void  hevc_sao_wait_done(struct vdec_h264_hw_s *hw)
{
	ulong timeout = jiffies + HZ;
	dpb_print(hw,
		PRINT_FLAG_MMU_DETAIL, "hevc_sao_wait_done...start\n");
	while ((READ_VREG(HEVC_SAO_INT_STATUS) >> 31)) {
		if (time_after(jiffies, timeout)) {
			dpb_print(hw,
			PRINT_FLAG_MMU_DETAIL,
			"hevc_sao_wait_done...wait timeout!\n");
			break;
		}
	}
	timeout = jiffies + HZ;
	if ((hw->frame_busy == 1) && (hw->frame_done == 1) ) {
		if (get_cpu_major_id() <  AM_MESON_CPU_MAJOR_ID_G12A) {
		WRITE_VREG(SYS_COMMAND, H265_ABORT_SAO_4K_SET);
			while ((READ_VREG(SYS_COMMAND) & 0xff) !=
					H265_ABORT_SAO_4K_SET_DONE) {
					if (time_after(jiffies, timeout)) {
						dpb_print(hw,PRINT_FLAG_MMU_DETAIL,
							"wait h265_abort_sao_4k_set_done timeout!\n");
						break;
					}
			}
		}
		if (!is_vdec_hevc_combine())
			amhevc_stop();
		hw->frame_busy = 0;
		hw->frame_done = 0;
		dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
			"sao wait done ,hevc stop!\n");
	}
	return;
}

static void buf_spec_init(struct vdec_h264_hw_s *hw, bool buffer_reset_flag)
{
	int i;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	mutex_lock(&hw->bufspec_lock);

	for (i = 0; i < VF_POOL_SIZE; i++) {
		struct vframe_s *vf = &hw->vfpool[hw->cur_pool][i];
		u32 ref_idx = BUFSPEC_INDEX(vf->index);
		if ((vf->index != -1) &&
			(hw->buffer_spec[ref_idx].vf_ref == 0) &&
			(hw->buffer_spec[ref_idx].used != -1)) {
			vf->index = -1;
		}
	}

	hw->cur_pool++;
	if (hw->cur_pool >= VF_POOL_NUM)
		hw->cur_pool = 0;

	for (i = 0; i < VF_POOL_SIZE; i++) {
		struct vframe_s *vf = &hw->vfpool[hw->cur_pool][i];
		u32 ref_idx = BUFSPEC_INDEX(vf->index);
		if ((vf->index != -1) &&
			(hw->buffer_spec[ref_idx].vf_ref == 0) &&
			(hw->buffer_spec[ref_idx].used != -1)) {
			vf->index = -1;
		}
	}
	/* buffers are alloced when error reset, v4l must find buffer by buffer_wrap[] */
	if (hw->reset_bufmgr_flag && buffer_reset_flag) {
		for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
			if (hw->buffer_spec[i].used == 1 || hw->buffer_spec[i].used == 2)
				hw->buffer_spec[i].used = 0;
			hw->buffer_spec[i].alloc_header_addr = 0;
		}
	} else {
		for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
			hw->buffer_spec[i].used = -1;
			hw->buffer_spec[i].canvas_pos = -1;
			hw->buffer_wrap[i] = -1;
			hw->buffer_spec[i].alloc_header_addr = 0;
		}
		if (ctx->avbcd_work_mode)
			aml_buf_reset_avbcd_buf(&ctx->bm);
	}

	if (dpb_is_debug(DECODE_ID(hw),
		PRINT_FLAG_DUMP_BUFSPEC))
		dump_bufspec(hw, __func__);
	mutex_unlock(&hw->bufspec_lock);
}


/*is active in buf management */
static unsigned char is_buf_spec_in_use(struct vdec_h264_hw_s *hw,
	int buf_spec_num)
{
	unsigned char ret = 0;
	if (hw->buffer_spec[buf_spec_num].used == 1 ||
		hw->buffer_spec[buf_spec_num].used == 2 ||
		hw->buffer_spec[buf_spec_num].used == 3 ||
		hw->buffer_spec[buf_spec_num].used == 5)
		ret = 1;
	return ret;
}

static unsigned char is_buf_spec_in_disp_q(struct vdec_h264_hw_s *hw,
	int buf_spec_num)
{
	unsigned char ret = 0;
	if (hw->buffer_spec[buf_spec_num].used == 2 ||
		hw->buffer_spec[buf_spec_num].used == 3 ||
		hw->buffer_spec[buf_spec_num].used == 5)
		ret = 1;
	return ret;
}

static void vh264_put_video_frame(void *vdec_ctx, struct vframe_s *vf)
{
	vh264_vf_put(vf, vdec_ctx);
}

static void vh264_get_video_frame(void *vdec_ctx, struct vframe_s *vf)
{
	memcpy(vf, vh264_vf_get(vdec_ctx), sizeof(struct vframe_s));
}

static struct task_ops_s task_dec_ops = {
	.type		= TASK_TYPE_DEC,
	.get_vframe	= vh264_get_video_frame,
	.put_vframe	= vh264_put_video_frame,
};

static int v4l_alloc_buf(struct vdec_h264_hw_s *hw, int idx)
{
	struct aml_vcodec_ctx *ctx = NULL;
	struct buffer_spec_s *bs = &hw->buffer_spec[idx];
	struct canvas_config_s *y_canvas_cfg = NULL;
	struct canvas_config_s *c_canvas_cfg = NULL;
	dos_addr_t y_addr = 0, c_addr = 0;
	int dw_ratio = get_double_write_ratio(get_double_write_mode(hw));
	struct aml_buf *sub0_buf, *sub1_buf;
	int j;

	if (!hw->aml_buf) {
		dpb_print(hw, 0,
			"%s aml_buf is NULL\n",
			__func__);
		return -1;
	}

	if (IS_ERR_OR_NULL(hw->v4l2_ctx)) {
		dpb_err(hw, 0, "the v4l context has err.\n");
		return -1;
	}

	ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), try alloc from v4l queue buf size: %d\n",
		ctx->id, __func__,
		(hw->mb_total << 8) + (hw->mb_total << 7));

	bs->cma_alloc_addr = (unsigned long)hw->aml_buf;
	bs->buf_adr = hw->aml_buf->planes[0].addr;
	if (hw->mmu_enable) {
		bs->alloc_header_addr = hw->aml_buf->fbc->haddr;
		if (!hw->afbc_buf_table[hw->aml_buf->fbc->index].used) {
			hw->afbc_buf_table[hw->aml_buf->fbc->index].fb =
				bs->cma_alloc_addr;
			dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
				"fb(afbc_index: %d) fb: 0x%lx\n",
				hw->aml_buf->fbc->index,
				bs->cma_alloc_addr);
		}
	}

	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), mmu enable:%d, aml_buf:%lx, haddr:%lx\n",
		ctx->id, __func__,
		hw->mmu_enable,
		bs->cma_alloc_addr,
		bs->alloc_header_addr);

	if (ctx->avbcd_work_mode)
		return 0;

	if (hw->aml_buf->num_planes == 1) {
		y_addr = hw->aml_buf->planes[0].addr;
		c_addr = hw->aml_buf->planes[0].addr + hw->aml_buf->planes[0].offset;
		hw->aml_buf->planes[0].bytes_used = hw->aml_buf->planes[0].length;
	} else if (hw->aml_buf->num_planes == 2) {
		y_addr = hw->aml_buf->planes[0].addr;
		c_addr = hw->aml_buf->planes[1].addr;
		hw->aml_buf->planes[0].bytes_used = hw->aml_buf->planes[0].length;
		hw->aml_buf->planes[1].bytes_used = hw->aml_buf->planes[1].length;
	}

	for (j = 0; j < hw->aml_buf->num_planes; j++) {
		if (hw->aml_buf->sub_buf[0]) {
			sub0_buf = (struct aml_buf *)hw->aml_buf->sub_buf[0];
			sub0_buf->planes[j].bytes_used = hw->aml_buf->planes[j].bytes_used;
		}

		if (hw->aml_buf->sub_buf[1]) {
			sub1_buf = (struct aml_buf *)hw->aml_buf->sub_buf[1];
			sub1_buf->planes[j].bytes_used = hw->aml_buf->planes[j].bytes_used;
		}
	}

	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), y_addr: %x, size: %u\n",
		ctx->id, __func__, y_addr, hw->aml_buf->planes[0].length);
	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), c_addr: %x, size: %u\n",
		ctx->id, __func__, c_addr, hw->aml_buf->planes[1].length);

	bs->y_addr = y_addr;
	bs->u_addr = c_addr;
	bs->v_addr = c_addr;

	y_canvas_cfg = &bs->canvas_config[0];
	c_canvas_cfg = &bs->canvas_config[1];

	y_canvas_cfg->phy_addr	= y_addr;

	y_canvas_cfg->width = vdec_width_align_force(hw->src_w / dw_ratio, hw->canvas_mode);
	y_canvas_cfg->height	= ALIGN(hw->src_h / dw_ratio, 32);
	y_canvas_cfg->block_mode = hw->canvas_mode;
	//aml_buf->planes[0].bytes_used = y_canvas_cfg->width * y_canvas_cfg->height;
	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), y_w: %d, y_h: %d\n", ctx->id, __func__,
		y_canvas_cfg->width,y_canvas_cfg->height);

	c_canvas_cfg->phy_addr	= c_addr;

	c_canvas_cfg->width = vdec_width_align_force(hw->src_w / dw_ratio, hw->canvas_mode);
	c_canvas_cfg->height	= ALIGN(hw->src_h / dw_ratio, 32);
	c_canvas_cfg->block_mode = hw->canvas_mode;
	//aml_buf->planes[1].bytes_used = c_canvas_cfg->width * c_canvas_cfg->height;
	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), c_w: %d, c_h: %d\n", ctx->id, __func__,
		c_canvas_cfg->width, c_canvas_cfg->height);

	dpb_print(hw, PRINT_FLAG_V4L_DETAIL,
		"[%d] %s(), alloc buf for bufspec%d\n", ctx->id, __func__, idx);

	return 0;
}

static void config_decode_canvas(struct vdec_h264_hw_s *hw, int i)
{
	int blkmode = hw->canvas_mode;
	int endian = 0;
	u32 align_w = vdec_width_align_force(hw->src_w, blkmode);

	if (blkmode == CANVAS_BLKMODE_LINEAR) {
		if ((h264_debug_flag & IGNORE_PARAM_FROM_CONFIG) == 0)
			endian = 7;
		else
			endian = 0;
	}

	endian = 7;

	config_cav_lut_ex(hw->buffer_spec[i].
		y_canvas_index,
		hw->buffer_spec[i].y_addr,
		align_w,
		hw->mb_height << 4,
		CANVAS_ADDR_NOWRAP,
		blkmode,
		endian,
		VDEC_1);

	if (is_vdec_hevc_combine()) {
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
			(hw->buffer_spec[i].y_canvas_index << 8) | (1 << 1));
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
			hw->buffer_spec[i].y_addr >> 5);
	} else {
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
			WRITE_VREG(VDEC_ASSIST_CANVAS_BLK32,
					(1 << 11) | /* canvas_blk32_wr */
					(blkmode << 10) | /* canvas_blk32*/
					 (1 << 8) | /* canvas_index_wr*/
					(hw->buffer_spec[i].y_canvas_index << 0) /* canvas index*/
					);
		}
	}

	config_cav_lut_ex(hw->buffer_spec[i].
		u_canvas_index,
		hw->buffer_spec[i].u_addr,
		align_w,
		hw->mb_height << 3,
		CANVAS_ADDR_NOWRAP,
		blkmode,
		endian,
		VDEC_1);

	if (is_vdec_hevc_combine()) {
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR,
			(hw->buffer_spec[i].u_canvas_index << 8) | (1 << 1));
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,
			hw->buffer_spec[i].u_addr >> 5);

		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_ACCCONFIG_ADDR,
			(hw->buffer_spec[i].y_canvas_index << 7) | 1);
		WRITE_VREG(HEVCD_MPP_ANC_CANVAS_DATA_ADDR,
			(hw->buffer_spec[i].u_canvas_index << 8) | hw->buffer_spec[i].y_canvas_index);
	} else {
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
			WRITE_VREG(VDEC_ASSIST_CANVAS_BLK32,
					(1 << 11) |
					(blkmode << 10) |
					 (1 << 8) |
					(hw->buffer_spec[i].u_canvas_index << 0));
		}
	}

	WRITE_VREG(ANC0_CANVAS_ADDR + hw->buffer_spec[i].canvas_pos,
		spec2canvas(&hw->buffer_spec[i]));

#ifdef  VDEC_DW
	if (!IS_VDEC_DW(hw))
		return;
	else {
		config_cav_lut_ex(hw->buffer_spec[i].
			vdec_dw_y_canvas_index,
			hw->buffer_spec[i].vdec_dw_canvas_config[0].phy_addr,
			hw->buffer_spec[i].vdec_dw_canvas_config[0].width,
			hw->buffer_spec[i].vdec_dw_canvas_config[0].height,
			CANVAS_ADDR_NOWRAP,
			blkmode,
			endian,
			VDEC_1);
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
			WRITE_VREG(VDEC_ASSIST_CANVAS_BLK32,
				(1 << 11) |
				(blkmode << 10) |
				(1 << 8) |
				(hw->buffer_spec[i].vdec_dw_y_canvas_index << 0));
		}

		config_cav_lut_ex(hw->buffer_spec[i].
			vdec_dw_u_canvas_index,
			hw->buffer_spec[i].vdec_dw_canvas_config[1].phy_addr,
			hw->buffer_spec[i].vdec_dw_canvas_config[1].width,
			hw->buffer_spec[i].vdec_dw_canvas_config[1].height,
			CANVAS_ADDR_NOWRAP,
			blkmode,
			endian,
			VDEC_1);
		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {
			WRITE_VREG(VDEC_ASSIST_CANVAS_BLK32,
				(1 << 11) |
				(blkmode << 10) |
				(1 << 8) |
				(hw->buffer_spec[i].vdec_dw_u_canvas_index << 0));
		}
	}
#endif
}

static void config_canvas_hevc(struct vdec_h264_hw_s *hw)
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
	data32 |= (hw->canvas_mode << 4);
	if (hw->canvas_mode == CANVAS_BLKMODE_LINEAR)
		endian = 7;
	data32 |= (1 << 3) | endian;
	WRITE_VREG(HEVCD_IPP_AXIIF_CONFIG, data32);

	WRITE_VREG(HEVCD_IPP_DYN_CACHE, 0x2b); // enable new mcrcc
}

static void config_decode_canvas_ex(struct vdec_h264_hw_s *hw, int i)
{
	u32 blkmode = hw->canvas_mode;
	int canvas_w;
	int canvas_h;
	int dw_mode = get_double_write_mode(hw);

	canvas_w = hw->src_w /
		get_double_write_ratio(dw_mode);
	canvas_h = hw->src_h /
		get_double_write_ratio(dw_mode);

	if (hw->canvas_mode == 0)
		canvas_w = ALIGN(canvas_w, 32);
	else
		canvas_w = ALIGN(canvas_w, 64);
	canvas_h = ALIGN(canvas_h, 32);

	config_cav_lut_ex(hw->buffer_spec[i].
		y_canvas_index,
		hw->buffer_spec[i].dw_y_adr,
		canvas_w,
		canvas_h,
		CANVAS_ADDR_NOWRAP,
		blkmode,
		7,
		VDEC_HEVC);

	config_cav_lut_ex(hw->buffer_spec[i].
		u_canvas_index,
		hw->buffer_spec[i].dw_u_v_adr,
		canvas_w,
		canvas_h,
		CANVAS_ADDR_NOWRAP,
		blkmode,
		7,
		VDEC_HEVC);
}

int v4l_get_free_buf_idx(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int pic_struct = -1, structure = -1;
	struct aml_vcodec_ctx * v4l = hw->v4l2_ctx;
	struct buffer_spec_s *pic = NULL;
	struct vdec_pic_info *picinfo = &v4l->picinfo;
	int i, idx = INVALID_IDX;
	p_H264_Dpb->cur_idx = INVALID_IDX;

	mutex_lock(&hw->bufspec_lock);
	for (i = 0; i < hw->dpb.mDPB.size; i++) {
		pic = &hw->buffer_spec[i];
		if ((!v4l->avbcd_work_mode && ((pic->used == 0 || pic->used == -1) &&
			pic->vf_ref == 0 &&
			!pic->cma_alloc_addr)) ||
			(v4l->avbcd_work_mode && hw->aml_buf &&
			(pic->am_buf == hw->aml_buf))) {
			if (v4l_alloc_buf(hw, i)) {
				mutex_unlock(&hw->bufspec_lock);
				return INVALID_IDX;
			}

			if (get_double_write_mode(hw))
				config_decode_canvas(hw, i);
			idx = i;
			p_H264_Dpb->cur_idx = idx;
			break;
		}
	}
	mutex_unlock(&hw->bufspec_lock);

	if (!hw->mmu_enable && is_vdec_hevc_combine()) {
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);
		config_canvas_hevc(hw);
	}

	if (idx != INVALID_IDX) {
		if (hw->mmu_enable && hw->config_bufmgr_done) {
			hevc_mcr_sao_global_hw_init(hw,
				(hw->mb_width << 4),
				(hw->mb_height << 4));
			hevc_mcr_config_canv2axitbl(hw, 1);
		}

		pic->used = 1;
	}

	if (idx < 0) {
		dpb_print(hw, 0, "%s fail\n", __func__);
		for (i = 0; i < hw->dpb.mDPB.size; i++) {
			pic = &hw->buffer_spec[i];

			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s spec idx: %d used: %d vf_ref: %d cma_alloc_addr: 0x%lx\n",
			__func__, i , pic->used, pic->vf_ref, pic->cma_alloc_addr);
		}
		vmh264_dump_state(vdec);
	} else {
		struct aml_buf *aml_buf =
			(struct aml_buf *)pic->cma_alloc_addr;

		if (hw->mmu_enable) {
			if (!hw->afbc_buf_table[aml_buf->fbc->index].used) {
				if (!vdec_secure(hw_to_vdec(hw)))
					vdec_mm_dma_flush(aml_buf->fbc->haddr,
							aml_buf->fbc->hsize);
				hw->afbc_buf_table[aml_buf->fbc->index].used = 1;
			}
		}

		aml_buf->state = FB_ST_DECODER;

		v4l->aux_infos.bind_sei_buffer(v4l, &pic->aux_data_buf,
			&pic->aux_data_size, &pic->ctx_buf_idx);

		aml_buf->sei_buf = pic->aux_data_buf;
		aml_buf->sei_size = pic->aux_data_size;
		aml_buf->sei_buf_idx = pic->ctx_buf_idx;

		if (!v4l->avbcd_work_mode) {
			if ((aml_buf_is_dynamic_mode_inited(&v4l->bm) ||
				v4l->vpp_is_need || v4l->ge2d_is_need) &&
				p_H264_Dpb->mVideo.dec_picture) {
				pic_struct = p_H264_Dpb->mVideo.dec_picture->pic_struct;
				structure = p_H264_Dpb->mVideo.dec_picture->structure;
				if (v4l->picinfo.field == V4L2_FIELD_INTERLACED) { //frame_mbs_only_flag
					aml_buf_get_ref(&v4l->bm, aml_buf);
				} else if (check_force_interlace(hw, hw->src_w, hw->src_h)) {
					aml_buf_get_ref(&v4l->bm, hw->aml_buf);
				}

				if ((pic_struct == PIC_TOP_BOT_TOP ||
					pic_struct == PIC_BOT_TOP_BOT) && (structure == FRAME)) {
					aml_buf_get_ref(&v4l->bm, aml_buf);
				}
			}

			aml_buf_get_ref(&v4l->bm, hw->aml_buf);
		}
		if (aml_buf_is_dynamic_mode_inited(&v4l->bm)) {
			aml_buf_get_dmabuf_ref(&v4l->bm, pic->buf_adr, true);
			if (aml_buf && aml_buf->dma && aml_buf->dma->dmabuf[PLANE_Y])
				pic->idmabuf = aml_buf->dma->dmabuf[PLANE_Y];
		}
		hw->aml_buf = NULL;
		pic->pic_field = picinfo->field;

		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s buf_spec_num %d cma_alloc_addr 0x%lx pic_struct %d, structure %d\n",
		__func__, idx, hw->buffer_spec[idx].cma_alloc_addr, pic_struct, structure);
	}

	return idx;
}

int release_buf_spec_num(struct vdec_s *vdec, int buf_spec_num)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s buf_spec_num %d used %d\n",
		__func__, buf_spec_num,
		buf_spec_num > 0 ? hw->buffer_spec[buf_spec_num].used : 0);
	if (buf_spec_num >= 0 &&
		buf_spec_num < BUFSPEC_POOL_SIZE
		) {
		mutex_lock(&hw->bufspec_lock);
		hw->buffer_spec[buf_spec_num].used = 0;
		mutex_unlock(&hw->bufspec_lock);
	}
	if (dpb_is_debug(DECODE_ID(hw),
		PRINT_FLAG_DUMP_BUFSPEC))
		dump_bufspec(hw, __func__);
	return 0;
}

void h264_mmu_box_free_idx_tail(struct vdec_h264_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	if (hw->mmu_enable
		&& hw->frame_busy && hw->frame_done) {
		long used_4k_num;
		hevc_sao_wait_done(hw);
		if (hw->hevc_cur_buf_idx != 0xffff) {
			used_4k_num = (READ_VREG(HEVC_SAO_MMU_STATUS) >> 16);
			if (used_4k_num >= 0) {
				struct aml_buf *aml_buf = index_to_afbc_aml_buf(hw, hw->hevc_cur_buf_idx);

				dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
					"release unused buf , used_4k_num %ld index %d\n",
					used_4k_num, hw->hevc_cur_buf_idx);

				ctx->cal_compress_buff_info(used_4k_num, ctx);
				hevc_mmu_dma_check(hw_to_vdec(hw));
				if (aml_buf) {
					decoder_mmu_box_free_idx_tail(aml_buf->fbc->mmu,
						aml_buf->fbc->index, used_4k_num);
				} else {
					dpb_print(hw, 0, "%s, aml buf null\n", __func__);
				}
				hw->hevc_cur_buf_idx = 0xffff;
			}
		}
	}
}

int h264_reset_frame_buffer(struct vdec_h264_hw_s *hw, bool reset_flags)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct buffer_spec_s *pic = NULL;
	struct aml_buf *aml_buf;
	int i;

	if (reset_flags && hw->aml_buf != NULL) {
		if (!ctx->avbcd_work_mode)
			aml_buf_put_ref(&ctx->bm, hw->aml_buf);
		hw->aml_buf = NULL;
	}

	for (i = 0; i < hw->dpb.mDPB.size; i++) {
		pic = &hw->buffer_spec[i];

		if (pic->cma_alloc_addr) {
			if (pic->idmabuf) {
				if (!reset_flags) {
					aml_buf_put_free_dmabuf(&ctx->bm, pic->buf_adr, 0, true);
					if (!pic->vf_ref) {
						aml_buf = (struct aml_buf *)pic->cma_alloc_addr;
						if ((hw->aml_buf != NULL) && (hw->aml_buf == aml_buf))
							continue;
						if (!ctx->avbcd_work_mode)
							aml_buf_put_ref(&ctx->bm, aml_buf);
					}
				}
				while (pic->vf_ref) {
					atomic_add(1, &hw->vf_put_count);
					pic->vf_ref--;
				}

				pic->cma_alloc_addr = 0;
				pic->buf_adr = 0;
				pic->used = 0;
				continue;
			}

			aml_buf = (struct aml_buf *)pic->cma_alloc_addr;
			if ((hw->aml_buf != NULL) && (hw->aml_buf == aml_buf))
				continue;

			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s buf idx: %d dma addr: 0x%lx vb idx: %d vf_ref %d\n",
				__func__, i, pic->cma_alloc_addr,
				aml_buf->index,
				pic->vf_ref);

			if (!ctx->avbcd_work_mode) {
				aml_buf_put_ref(&ctx->bm, aml_buf);

				if (!pic->vf_ref &&
					(!((pic->used == 2) || (pic->used == 3)
					|| (pic->used == 5)))) {
					aml_buf_put_ref(&ctx->bm, aml_buf);
					if (ctx->picinfo.field == V4L2_FIELD_INTERLACED)
						aml_buf_put_ref(&ctx->bm, aml_buf);
				}
			}

			while (pic->vf_ref) {
				atomic_add(1, &hw->vf_put_count);
				pic->vf_ref--;
			}

			pic->cma_alloc_addr = 0;
			pic->buf_adr = 0;
			pic->used = 0;
		}
	}

	return 0;
}

int recycle_frame_buffer(struct h264_dpb_stru *p_H264_Dpb, int buf_spec_num,
						int frame_index)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)p_H264_Dpb->vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *aml_buf = NULL;
	struct aml_buf_config config = { 0 };

	if (buf_spec_num < 0 || buf_spec_num >= BUFSPEC_POOL_SIZE)
		return 0;

	if (ctx->avbcd_work_mode)
		return 0;

	aml_buf = (struct aml_buf *)hw->buffer_spec[buf_spec_num].cma_alloc_addr;
	if (!aml_buf) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"fb(buf_spec_num: %d) has been recycled!\n",
		__func__, buf_spec_num);
		return 0;
	}
	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s buf_spec_num %d frame_index %d used %d cma_alloc_addr 0x%lx\n",
		__func__, buf_spec_num, frame_index,
		buf_spec_num > 0 ? hw->buffer_spec[buf_spec_num].used : 0,
	hw->buffer_spec[buf_spec_num].buf_adr);

	aml_buf_get_configure(&ctx->bm, &config);
	if (config.dynamic_mode) {
		aml_buf_put_free_dmabuf(&ctx->bm, hw->buffer_spec[buf_spec_num].buf_adr, 0, true);
		if (!p_H264_Dpb->mDPB.fs[frame_index]->show_frame)
			aml_buf_put_ref(&ctx->bm, aml_buf);
	} else
		aml_buf_put_ref(&ctx->bm, aml_buf);

	mutex_lock(&hw->bufspec_lock);
	while (hw->buffer_spec[buf_spec_num].vf_ref) {
		atomic_add(1, &hw->vf_put_count);
		hw->buffer_spec[buf_spec_num].vf_ref--;
	}
	hw->buffer_spec[buf_spec_num].used = 0;
	/*
	 * There will no be multiple threads running in
	 * the same vdec_h264_hw_s context.
	 */
	/* coverity[thread1_overwrites_value_in_field] */
	hw->buffer_spec[buf_spec_num].cma_alloc_addr = 0;
	hw->buffer_spec[buf_spec_num].buf_adr = 0;

	mutex_unlock(&hw->bufspec_lock);

	set_frame_output_flag(&hw->dpb, p_H264_Dpb->mDPB.fs[frame_index]->index);

	return 0;
}

#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
static void h264_avbc_done_cb(void *output)
{
	struct aml_avbc_buf *buf = container_of(output, struct aml_avbc_buf, output);
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(buf->ctx);
	struct vdec_s *vdec = ctx->ada_ctx->vdec;
	struct vdec_h264_hw_s *hw;
	struct aml_buf	*am_buf = buf->am_buf;
	int buf_spec_num;
	int frame_index;
	struct vframe_s *vf = buf->vf;

	if (ctx->is_stream_off)
		return;

	hw = (struct vdec_h264_hw_s *)vdec->private;

	am_buf->state = FB_ST_AVBCD;
	aml_buf_done(&ctx->bm, am_buf, BUF_USER_AVBCD);

	if (vf->type & VIDTYPE_V4L_EOS)
		return;

	decoder_do_frame_check(ctx->ada_ctx->vdec, vf);

	if (hw->enable_fence && vf->fence) {
		int ret, i;

		mutex_lock(&hw->fence_mutex);
		ret = dma_fence_get_status(vf->fence);
		if (ret == 0) {
			for (i = 0; i < VF_POOL_SIZE; i++) {
				if (hw->fence_vf_s.fence_vf[i] == NULL) {
					hw->fence_vf_s.fence_vf[i] = vf;
					hw->fence_vf_s.used_size++;
					mutex_unlock(&hw->fence_mutex);
					return;
				}
			}
		}
		mutex_unlock(&hw->fence_mutex);
	}

	buf_spec_num = BUFSPEC_INDEX(vf->index);
	if (hw->enable_fence)
		frame_index = hw->buffer_spec[buf_spec_num].fs_idx;
	else
		frame_index = FRAME_INDEX(vf->index);

	if (frame_index < 0 ||
		frame_index >= DPB_SIZE_MAX ||
		buf_spec_num < 0 ||
		buf_spec_num >= BUFSPEC_POOL_SIZE) {
		dpb_print(hw, 0,
			"%s vf index 0x%x error\n",
			__func__, vf->index);
		return;
	}
		/*get_buf_spec_idx_by_canvas_config(hw,
			&vf->canvas0_config[0]);*/

	if (hw->enable_fence && vf->fence) {
		vdec_fence_put(vf->fence);
		vf->fence = NULL;
	}

	mutex_lock(&hw->bufspec_lock);
	if (hw->buffer_spec[buf_spec_num].used == 2) {
		struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s %p(%d) to fs[%d], poc %d buf_spec_num %d used %d vf_ref %d ts:%llu\n",
		__func__, vf, vf->index, frame_index,
		p_H264_Dpb->mFrameStore[frame_index].poc,
		buf_spec_num,
		hw->buffer_spec[buf_spec_num].used,
		hw->buffer_spec[buf_spec_num].vf_ref,
		vf->timestamp);
		hw->buffer_spec[buf_spec_num].vf_ref--;
		if (hw->buffer_spec[buf_spec_num].vf_ref <= 0)
			set_frame_output_flag(&hw->dpb, frame_index);
	} else {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s %p isolated vf, buf_spec_num %d used %d vf_ref %d\n",
		__func__, vf, buf_spec_num,
		hw->buffer_spec[buf_spec_num].used,
		hw->buffer_spec[buf_spec_num].vf_ref);
		hw->buffer_spec[buf_spec_num].vf_ref--;
		if (hw->buffer_spec[buf_spec_num].vf_ref <= 0) {
			if (hw->buffer_spec[buf_spec_num].used == 3)
				hw->buffer_spec[buf_spec_num].used = 4;
			else if (hw->buffer_spec[buf_spec_num].used == 5)
				hw->buffer_spec[buf_spec_num].used = 0;
		}
		if (dpb_is_debug(DECODE_ID(hw),
			PRINT_FLAG_DUMP_BUFSPEC))
			dump_bufspec(hw, __func__);

	}

	atomic_add(1, &hw->vf_put_count);
	kfifo_put(&hw->newframe_q, (const struct vframe_s *)vf);
	ATRACE_COUNTER(hw->trace.new_q_name, kfifo_len(&hw->newframe_q));
	kfifo_put(&vdec->avbc_frame_q, buf);

	mutex_unlock(&hw->bufspec_lock);

	vdec_up(vdec);

	return;
}
#endif

static void h264_post_avbcd_task(struct vdec_h264_hw_s *hw)
{
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	struct avbc_output *out;
	struct avbc_input *in = &vdec->avbc_in;
	struct aml_buf *am_buf;
	struct aml_avbc_buf *buf = NULL;
	struct vframe_s *vf = NULL;
	struct aml_buf *dec_buf;
	ulong nv_order = VIDTYPE_VIU_NV21;
	int offset;
	int bitdepth = ctx->picinfo.bitdepth;
	int align_w = 64;
	int align_h = 64;

	mutex_lock(&hw->post_mutex);

	if (!ctx->avbcd_work_mode)
		goto out;

	if (!kfifo_peek(&hw->avbc_display_q, &vf))
		goto out;

	am_buf = aml_buf_get(&ctx->bm, BUF_USER_AVBCD, false);
	if (!am_buf) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS, "avbc no frame buffers!\n");
		goto out;
	}

	if (!kfifo_get(&vdec->avbc_frame_q, &buf)) {
		dpb_print(hw, 0,
			"fatal error, no available avbc slot.");
		goto out;
	}

	dec_buf = (struct aml_buf *)vf->v4l_mem_handle;

	if (bitdepth == 10) {
		vf->bitdepth = BITDEPTH_Y10 | BITDEPTH_U10 | BITDEPTH_V10;
		vf->canvas0_config[0].bit_depth = 1;
	} else
		vf->bitdepth = BITDEPTH_Y8 | BITDEPTH_U8 | BITDEPTH_V8;

	if ((ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12) ||
		(ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12M))
		nv_order = VIDTYPE_VIU_NV12;

	vf->type |= VIDTYPE_PROGRESSIVE | VIDTYPE_VIU_FIELD;
	vf->type |= nv_order;

	vf->canvas0Addr = vf->canvas1Addr = -1;
	vf->plane_num = 2;

	if (is_hevc_align32(0))
		align_w = 32;
	vf->canvas0_config[0].block_mode = hw->canvas_mode;
	vf->canvas0_config[0].endian = 0;
	vf->canvas0_config[1].block_mode = hw->canvas_mode;
	vf->canvas0_config[1].endian = 0;
	vf->canvas0_config[0].phy_addr = am_buf->planes[0].addr;
	vf->canvas0_config[0].width = ALIGN(vf->compWidth, align_w);
	vf->canvas0_config[0].height = vf->compHeight;
	vf->canvas0_config[1].width = ALIGN(vf->compWidth, align_w);
	vf->canvas0_config[1].height = vf->compHeight;
	if (vf->canvas0_config[0].block_mode == CANVAS_BLKMODE_LINEAR)
			vf->flag |= VFRAME_FLAG_VIDEO_LINEAR;

	offset = ALIGN(vf->compWidth, align_w) * ALIGN(vf->compHeight, align_h);
	if (bitdepth == 10)
		offset *= 2;
	if (am_buf->num_planes == 1)
		vf->canvas0_config[1].phy_addr =
			am_buf->planes[0].addr + offset;
	else
		vf->canvas0_config[1].phy_addr = am_buf->planes[1].addr;

	vf->canvas1_config[0] = vf->canvas0_config[0];
	vf->canvas1_config[1] = vf->canvas0_config[1];

	if (vf->type & VIDTYPE_COMPRESS)
		vf->type &= ~VIDTYPE_COMPRESS;
	if (vf->type & VIDTYPE_SCATTER)
		vf->type &= ~VIDTYPE_SCATTER;

	aml_buf_set_vframe(am_buf, vf);
	buf->vf = vf;
	buf->am_buf = am_buf;
	buf->ctx = ctx;

	in->img.data = vf->compHeadAddr;
	in->img.rect.width = vf->compWidth;
	in->img.rect.height = vf->compHeight;
	in->img.crop.top = vf->src_crop.top;
	in->img.crop.left = vf->src_crop.left;
	in->img.crop.bottom = vf->src_crop.bottom;
	in->img.crop.right = vf->src_crop.right;
	in->img.bitdep = vf->bitdepth & BITDEPTH_Y10 ? 10 : 8;
	in->img.format = AML_PIX_FMT_AVBC;

	out = &buf->output;
	if (ctx->avbcd_work_mode & AVBCD_SOFT_KERNEL_MODE) {
		out->img.mtype = AVBC_MEM_DMABUF;
		out->img.data = (ulong)buf->am_buf->vb->planes[0].dbuf;
	} else if (ctx->avbcd_work_mode & AVBCD_SOFT_USER_MODE) {
		out->img.mtype = AVBC_MEM_PHYADDR;
		out->img.data = (ulong)vb2_dma_contig_plane_dma_addr(buf->am_buf->vb, 0);
	} else {
		out->img.mtype = AVBC_MEM_DMABUF;
		out->img.data = vb2_dma_contig_plane_dma_addr(buf->am_buf->vb, 0);
	}

	out->img.rect.x = 0;
	out->img.rect.y = 0;
	out->img.rect.width = ALIGN(vf->compWidth, align_w);
	out->img.rect.height = ALIGN(vf->compHeight, align_h);
	out->img.size = offset * 3 / 2;
	out->img.bitdep = in->img.bitdep;
	out->img.format = (out->img.bitdep == 10) ? AML_PIX_FMT_P010 :
			((vf->type & VIDTYPE_VIU_NV12) ?
				AML_PIX_FMT_NV12 :
				AML_PIX_FMT_NV21);
	if (vf->type & VIDTYPE_V4L_EOS)
		in->img.data = 0;

	out->done_func = h264_avbc_done_cb;

	aml_buf_done(&ctx->bm, dec_buf, BUF_USER_DEC);

	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s: block mode 0x%x bit_depth_luma %d (vf %px header_addr 0x%lx y_addr 0x%lx wxh %d x %d bitdepth %d type 0x%lx index %d"
			" offset %d)\n",
			__func__, hw->canvas_mode, bitdepth, vf, (ulong)in->img.data, am_buf->planes[0].addr, in->img.rect.width, in->img.rect.height, in->img.bitdep,
			vf->type, vf->index, offset);

	ctx->aml_avbc_decode(out, in, AVBC_FLAG_IO_NON_BLOCKING);
out:
	mutex_unlock(&hw->post_mutex);
#endif
}

static void config_buf_specs(struct vdec_s *vdec)
{
	int i, j;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	int mode = IS_VDEC_DW(hw) ? 2 : 1;

	mutex_lock(&hw->bufspec_lock);
	for (i = 0, j = 0;
		j < hw->dpb.mDPB.size
		&& i < BUFSPEC_POOL_SIZE;
		i++) {
		int canvas;
		if (hw->buffer_spec[i].used != -1)
			continue;
		if (vdec->parallel_dec == 1) {
			if (hw->buffer_spec[i].y_canvas_index == -1)
				hw->buffer_spec[i].y_canvas_index = vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
			if (hw->buffer_spec[i].u_canvas_index == -1) {
				hw->buffer_spec[i].u_canvas_index = vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
				hw->buffer_spec[i].v_canvas_index = hw->buffer_spec[i].u_canvas_index;
			}
#ifdef VDEC_DW
			if (IS_VDEC_DW(hw)) {
				if (hw->buffer_spec[i].vdec_dw_y_canvas_index == -1)
					hw->buffer_spec[i].vdec_dw_y_canvas_index =
						vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
				if (hw->buffer_spec[i].vdec_dw_u_canvas_index == -1) {
					hw->buffer_spec[i].vdec_dw_u_canvas_index =
						vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
					hw->buffer_spec[i].vdec_dw_v_canvas_index =
						hw->buffer_spec[i].vdec_dw_u_canvas_index;
				}
			}
#endif
		} else {
			canvas = vdec->get_canvas(j * mode, 2);
			hw->buffer_spec[i].y_canvas_index = canvas_y(canvas);
			hw->buffer_spec[i].u_canvas_index = canvas_u(canvas);
			hw->buffer_spec[i].v_canvas_index = canvas_v(canvas);
			dpb_print(hw,
					PRINT_FLAG_DPB_DETAIL,
					"config canvas (%d) %x for bufspec %d\n",
				j, canvas, i);
#ifdef VDEC_DW
		  if (IS_VDEC_DW(hw)) {
			canvas = vdec->get_canvas(j * mode + 1, 2);
			hw->buffer_spec[i].vdec_dw_y_canvas_index = canvas_y(canvas);
			hw->buffer_spec[i].vdec_dw_u_canvas_index = canvas_u(canvas);
			hw->buffer_spec[i].vdec_dw_v_canvas_index = canvas_v(canvas);
			dpb_print(hw,
				PRINT_FLAG_DPB_DETAIL,
				"vdec_dw: config canvas (%d) %x for bufspec %d\n",
				j, canvas, i);
		  }
#endif
		}

		hw->buffer_spec[i].used = 0;
		hw->buffer_spec[i].canvas_pos = j;


		j++;
	}
	mutex_unlock(&hw->bufspec_lock);
}

static void config_buf_specs_ex(struct vdec_s *vdec)
{
	int i, j;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	int mode = IS_VDEC_DW(hw) ? 2 : 1;

	mutex_lock(&hw->bufspec_lock);
	for (i = 0, j = 0;
		j < hw->dpb.mDPB.size
		&& i < BUFSPEC_POOL_SIZE;
		i++) {
		int canvas = 0;
		if (hw->buffer_spec[i].used != -1)
			continue;
		if (vdec->parallel_dec == 1) {
			if (hw->buffer_spec[i].y_canvas_index == -1)
				hw->buffer_spec[i].y_canvas_index = vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
			if (hw->buffer_spec[i].u_canvas_index == -1) {
				hw->buffer_spec[i].u_canvas_index = vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
				hw->buffer_spec[i].v_canvas_index = hw->buffer_spec[i].u_canvas_index;
			}
#ifdef VDEC_DW
			if (IS_VDEC_DW(hw)) {
				if (hw->buffer_spec[i].vdec_dw_y_canvas_index == -1)
					hw->buffer_spec[i].vdec_dw_y_canvas_index =
						vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
				if (hw->buffer_spec[i].vdec_dw_u_canvas_index == -1) {
					hw->buffer_spec[i].vdec_dw_u_canvas_index =
						vdec->get_canvas_ex(CORE_MASK_VDEC_1, vdec->id);
					hw->buffer_spec[i].vdec_dw_v_canvas_index =
						hw->buffer_spec[i].vdec_dw_u_canvas_index;
				}
			}
#endif
		} else {
			canvas = vdec->get_canvas(j* mode, 2);
			hw->buffer_spec[i].y_canvas_index = canvas_y(canvas);
			hw->buffer_spec[i].u_canvas_index = canvas_u(canvas);
			hw->buffer_spec[i].v_canvas_index = canvas_v(canvas);

			dpb_print(hw,
					PRINT_FLAG_DPB_DETAIL,
					"config canvas (%d) %x for bufspec %d\n",
				j, canvas, i);
#ifdef VDEC_DW
			if (IS_VDEC_DW(hw)) {
				canvas = vdec->get_canvas(j*mode + 1, 2);
				hw->buffer_spec[i].vdec_dw_y_canvas_index = canvas_y(canvas);
				hw->buffer_spec[i].vdec_dw_u_canvas_index = canvas_u(canvas);
				hw->buffer_spec[i].vdec_dw_v_canvas_index = canvas_v(canvas);
				dpb_print(hw,
					PRINT_FLAG_DPB_DETAIL,
					"vdec_dw: config canvas (%d) %x for bufspec %d\n",
					j, canvas, i);
			}
#endif
		}

		hw->buffer_spec[i].used = 0;
		hw->buffer_spec[i].alloc_header_addr = 0;
		hw->buffer_spec[i].canvas_pos = j;

		j++;
	}
	mutex_unlock(&hw->bufspec_lock);
}


static void dealloc_buf_specs(struct vdec_h264_hw_s *hw,
	unsigned char release_all)
{
	int i;
	unsigned char dealloc_flag = 0;
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		if (hw->buffer_spec[i].used == 4 ||
			release_all) {
			dealloc_flag = 1;
			dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
				"%s buf_spec_num %d\n", __func__, i);
			mutex_lock(&hw->bufspec_lock);
			hw->buffer_spec[i].used = -1;
			hw->buffer_spec[i].alloc_header_addr = 0;
			if (release_all)
				hw->buffer_spec[i].vf_ref = 0;
			mutex_unlock(&hw->bufspec_lock);

			if (!hw->mmu_enable) {
				if (hw->buffer_spec[i].cma_alloc_addr) {
					mutex_lock(&hw->bufspec_lock);
					hw->buffer_spec[i].cma_alloc_addr = 0;
					hw->buffer_spec[i].buf_adr = 0;
					mutex_unlock(&hw->bufspec_lock);
				}
			}
		}
	}
	if (dealloc_flag && dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_DUMP_BUFSPEC))
		dump_bufspec(hw, __func__);
	return;
}

unsigned char is_there_free_buffer(struct vdec_s *vdec)
{
	int i;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx * ctx = hw->v4l2_ctx;
	int free_count = 0;
	int free_slot = 0;
	u32 run_ready_min_buf_num_active = run_ready_min_buf_num;

	if (one_packet_multi_frames_multi_run)
		run_ready_min_buf_num_active = 1;


	for (i = 0; i < hw->dpb.mDPB.size; i++) {
		if ((hw->buffer_spec[i].used == 0 || hw->buffer_spec[i].used == -1) &&
			hw->buffer_spec[i].vf_ref == 0 &&
			((!ctx->avbcd_work_mode && !hw->buffer_spec[i].cma_alloc_addr) ||
			ctx->avbcd_work_mode)){
			free_slot++;
			if (ctx->avbcd_work_mode)
				free_count = free_slot;
			if (free_slot >= run_ready_min_buf_num_active)
				break;
		}
	}

	if (free_slot < run_ready_min_buf_num_active) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s no free_slot %d\n",
		__func__, free_slot);
		return false;
	}

	free_count += aml_buf_ready_num(&ctx->bm);

	if (free_count < run_ready_min_buf_num_active) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s no buffer! free_count %d\n",
		__func__, free_count);
		return false;
	}


	return free_count >= run_ready_min_buf_num_active ? 1 : 0;
}

unsigned char have_free_buf_spec(struct vdec_s *vdec, bool buf_for_eos)
{
	int i;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx * ctx = hw->v4l2_ctx;

	struct h264_dpb_stru *dpb = &hw->dpb;
	struct aml_buf *sub_buf;
	int free_count = 0;
	int free_slot = 0;
	int found = 0;

	u32 run_ready_min_buf_num_active = run_ready_min_buf_num;

	if (one_packet_multi_frames_multi_run)
		run_ready_min_buf_num_active = 1;

	/* trigger to parse head data. */
	if (!hw->v4l_params_parsed && !buf_for_eos)
		return 1;

	bufmgr_h264_remove_unused_frame(dpb, 0);

	if ((!one_packet_multi_frames_multi_run && (dpb->mDPB.used_size >= dpb->mDPB.size - 1)) ||
		(one_packet_multi_frames_multi_run && (dpb->mDPB.used_size >= dpb->mDPB.size)))
		return 0;

	if (aml_buf_dmabuf_slot_occupied(&ctx->bm))
		return false;

	for (i = 0; i < hw->dpb.mDPB.size; i++) {
		if ((hw->buffer_spec[i].used == 0 || hw->buffer_spec[i].used == -1) &&
			hw->buffer_spec[i].vf_ref == 0 &&
			((!ctx->avbcd_work_mode && !hw->buffer_spec[i].cma_alloc_addr) ||
			ctx->avbcd_work_mode)){
			free_slot++;
			if (free_slot >= run_ready_min_buf_num_active)
				break;
		}
	}

	if (free_slot < run_ready_min_buf_num_active) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s no free_slot %d\n",
		__func__, free_slot);
		return false;
	}

	if (ctx->bm.config.avbcd_work_mode) {
		struct buffer_spec_s *pic = &hw->buffer_spec[i];

		if (ctx->state <= AML_STATE_INIT)
			goto out;
		free_count = free_slot;
		if (kfifo_len(&hw->avbc_display_q) > 1) {
			free_count = 0;
			goto out;
		}
		if (!hw->aml_buf) {
			if (!pic->buffer_attached) {
				pic->am_buf = aml_buf_alloc_avbcd_buf(&ctx->bm);
				pic->am_buf->task->attach(pic->am_buf->task, &task_dec_ops,  hw_to_vdec(hw));
				pic->am_buf->state = FB_ST_DECODER;
				pic->buffer_attached = true;
			}
			hw->aml_buf = pic->am_buf;
			dpb->avbcd_work_mode = ctx->avbcd_work_mode;
		} else
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s already got buf(%px, %d)!\n",
				__func__, pic->am_buf, pic->am_buf->index);

		goto out;
	}

	if ((ctx->picinfo.field == V4L2_FIELD_INTERLACED &&
		atomic_read(&ctx->vpp_cache_num) > 1) ||
		atomic_read(&ctx->vpp_cache_num) >= MAX_VPP_BUFFER_CACHE_NUM ||
		atomic_read(&ctx->ge2d_cache_num) > 1) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s vpp or ge2d cache: %d/%d full!\n",
			__func__, atomic_read(&ctx->vpp_cache_num), atomic_read(&ctx->ge2d_cache_num));

		return false;
	}

	if (!hw->aml_buf && !aml_buf_empty(&ctx->bm) &&
		aml_buf_ready_num(&ctx->bm) >= run_ready_min_buf_num_active) {
		hw->aml_buf = aml_buf_get(&ctx->bm, BUF_USER_DEC, false);
		if (!hw->aml_buf) {
			return 0;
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

out:
	if (hw->aml_buf) {
		free_count++;
		free_count += aml_buf_ready_num(&ctx->bm);
		found = 1;
	}

	if (free_count < run_ready_min_buf_num_active) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s no buffer! free_count %d\n",
		__func__, free_count);
	} else {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s get fb 0X%px free_count %d\n",
			__func__, hw->aml_buf, free_count);
	}

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_1, free_count);

	return found && free_count >= run_ready_min_buf_num_active ? 1 : 0;
}

static int get_buf_spec_by_canvas_pos(struct vdec_h264_hw_s *hw,
	int canvas_pos)
{
	int i;
	int j = 0;
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		if (hw->buffer_spec[i].canvas_pos >= 0) {
			if (j == canvas_pos)
				return i;
			j++;
		}
	}
	return -1;
}

static int check_force_interlace(struct vdec_h264_hw_s *hw, int width, int height)
{
	struct aml_vcodec_ctx * ctx = hw->v4l2_ctx;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int bForceInterlace = 0;
	/* no di in secure mode, disable force di */
	if (vdec_secure(hw_to_vdec(hw)))
		return 0;

	if (hw->i_only)
		return 0;

	if (!ctx->force_di_permission)
		return 0;

	if (hw->enable_fence)
		return 0;

	if ((dec_control & DEC_CONTROL_FLAG_FORCE_2997_1080P_INTERLACE)
		&& p_H264_Dpb->bitstream_restriction_flag
		&& (width == 1920)
		&& (height >= 1080)) {
		bForceInterlace = 1;
	}

	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s bForceInterlace %d, frame_width %d, frame_height %d, bitstream_restriction_flag %d\n",
		__func__, bForceInterlace, hw->src_w, hw->src_h, p_H264_Dpb->bitstream_restriction_flag);

	return bForceInterlace;
}

static void fill_frame_info(struct vdec_h264_hw_s *hw, struct FrameStore *frame)
{
	struct vframe_qos_s *vframe_qos = &hw->vframe_qos;

	if (frame->slice_type == I_SLICE)
		vframe_qos->type = 1;
	else if (frame->slice_type == P_SLICE)
		vframe_qos->type = 2;
	else if (frame->slice_type == B_SLICE)
		vframe_qos->type = 3;

	if (input_frame_based(hw_to_vdec(hw)))
		vframe_qos->size = frame->frame_size2;
	else
		vframe_qos->size = frame->frame_size;
	vframe_qos->pts = frame->pts64;

	vframe_qos->max_mv = frame->max_mv;
	vframe_qos->avg_mv = frame->avg_mv;
	vframe_qos->min_mv = frame->min_mv;

	vframe_qos->max_qp = frame->max_qp;
	vframe_qos->avg_qp = frame->avg_qp;
	vframe_qos->min_qp = frame->min_qp;

	vframe_qos->max_skip = frame->max_skip;
	vframe_qos->avg_skip = frame->avg_skip;
	vframe_qos->min_skip = frame->min_skip;

	vframe_qos->num++;
}

static void v4l_h264_update_frame_info(struct vdec_h264_hw_s *hw, struct FrameStore *frame,
	struct vframe_s *vf)
{
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	struct dec_frame_info_s frm_info = {0};

	memcpy(&(frm_info.qos), &(hw->vframe_qos), sizeof(struct vframe_qos_s));

	frm_info.frame_size = frame->frame_size;
	frm_info.num = frame->frame_num;
	frm_info.offset = hw->curr_pic_offset;
	frm_info.frame_poc = frame->poc;
	frm_info.type = frame->slice_type;
	frm_info.error_flag = (frame->data_flag & 0x10);
	frm_info.decode_time_cost = frame->hw_decode_time;
	frm_info.pic_height = hw->frame_height;
	frm_info.pic_width = hw->frame_width;
	frm_info.signal_type = hw->video_signal_type;
	frm_info.bitrate = hw->gvs.bit_rate;
	frm_info.status = hw->gvs.status;
	frm_info.ratio_control = hw->gvs.ratio_control;

	if (vf) {
		frm_info.ext_signal_type = vf->ext_signal_type;
		frm_info.vf_type = vf->type;
		frm_info.timestamp = vf->timestamp;
		frm_info.pts = vf->pts;
		frm_info.pts_us64 = vf->pts_us64;
	}
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_FRAME, &frm_info);
}

static int is_iframe(struct FrameStore *frame) {

	if (frame->frame && frame->frame->slice_type == I_SLICE) {
		return 1;
	}
	return 0;
}

static int post_prepare_process(struct vdec_s *vdec, struct FrameStore *frame)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	int buffer_index = frame->buf_spec_num;

	if (buffer_index < 0 || buffer_index >= BUFSPEC_POOL_SIZE) {
		dpb_print(hw, 0, "%s, buffer_index 0x%x is beyond range\n",
			__func__, buffer_index);
		return -1;
	}

	if (force_disp_bufspec_num & 0x100) {
		/*recycle directly*/
		if (hw->buffer_spec[frame->buf_spec_num].used != 3 &&
			hw->buffer_spec[frame->buf_spec_num].used != 5)
			set_frame_output_flag(&hw->dpb, frame->index);

		/*make pre_output not set*/
		return -1;
	}
	if (hw->error_proc_policy & 0x1000) {
		int error_skip_i_count = (error_skip_count >> 12) & 0xf;
		int error_skip_frame_count = error_skip_count & 0xfff;
		if (((hw->no_error_count < error_skip_frame_count)
			&& (error_skip_i_count == 0 ||
			hw->no_error_i_count < error_skip_i_count))
			&& (!(frame->data_flag & I_FLAG)))
			frame->data_flag |= ERROR_FLAG;
	}

	dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
		"%s, buffer_index 0x%x  frame_error %x  data_flag %x poc %d hw error %x hw error_proc_policy %x\n",
		__func__, buffer_index,
		frame->data_flag & ERROR_FLAG, frame->data_flag,
		frame->poc, hw->data_flag & ERROR_FLAG,
		hw->error_proc_policy);

	if (frame->frame == NULL &&
		((frame->is_used == 1 && frame->top_field)
		|| (frame->is_used == 2 && frame->bottom_field))) {
		if (hw->i_only) {
			if (frame->is_used == 1) {
				frame->offset_delimiter = frame->top_field->offset_delimiter;
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"%s   No bottom_field !!  frame_num %d  used %d\n",
					__func__, frame->frame_num, frame->is_used);
			}
			if (frame->is_used == 2) {
				frame->offset_delimiter = frame->bottom_field->offset_delimiter;
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"%s   No top_field !!  frame_num %d  used %d\n",
					__func__, frame->frame_num, frame->is_used);
			}
		}
		else {
			frame->data_flag |= ERROR_FLAG;
				dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
				"%s Error  frame_num %d  used %d\n",
				__func__, frame->frame_num, frame->is_used);
		}
	}

	/* SWPL-18973 96000/15=6400, less than 15fps check */
	if ((!hw->duration_from_pts_done) && (hw->frame_dur > 6400ULL)) {
		if ((check_force_interlace(hw, hw->src_w, hw->src_h) ||
			(aml_buf_is_dynamic_mode_inited(&ctx->bm) ||
			(ctx->vpp_is_need && (ctx->picinfo.field == V4L2_FIELD_INTERLACED)) ||
			ctx->ge2d_is_need)) &&
			(frame->slice_type == I_SLICE) &&
			(hw->pts_outside)) {
			if ((!hw->h264_pts_count) || (!hw->h264pts1)) {
				hw->h264pts1 = frame->pts;
				hw->h264_pts_count = 0;
			} else if (frame->pts > hw->h264pts1) {
				u32 calc_dur =
					PTS2DUR(frame->pts - hw->h264pts1);
				calc_dur = ((calc_dur/hw->h264_pts_count) << 1);
				if (hw->frame_dur < (calc_dur + 200) &&
					hw->frame_dur > (calc_dur - 200)) {
					hw->frame_dur >>= 1;
					vdec_schedule_work(&hw->notify_work);
					dpb_print(hw, 0,
						"correct frame_dur %d, calc_dur %d, count %d\n",
						hw->frame_dur, (calc_dur >> 1), hw->h264_pts_count);
					hw->duration_from_pts_done = 1;
					hw->h264_pts_count = 0;
				}
			}
		}
		hw->h264_pts_count++;
	}

	if (frame->data_flag & ERROR_FLAG) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
		vdec_count_info(&hw->gvs, 1, 0);
		if (frame->slice_type == I_SLICE) {
			hw->gvs.i_concealed_frames++;
		} else if (frame->slice_type == P_SLICE) {
			hw->gvs.p_concealed_frames++;
		} else if (frame->slice_type == B_SLICE) {
			hw->gvs.b_concealed_frames++;
		}
		if (!hw->send_error_frame_flag) {
			hw->gvs.drop_frame_count++;
			if (frame->slice_type == I_SLICE) {
				hw->gvs.i_lost_frames++;
			} else if (frame->slice_type == P_SLICE) {
				hw->gvs.p_lost_frames++;
			} else if (frame->slice_type == B_SLICE) {
				hw->gvs.b_lost_frames++;
			}
		}
		ctx->decoder_status_info.decoder_error_count++;
		vdec_v4l_post_error_event(ctx, DECODER_WARNING_DATA_ERROR);
	}

	if ((!hw->enable_fence) &&
		(((frame->data_flag & NODISP_FLAG) &&
		(!(hw->error_proc_policy & 0x1000000))) ||
		(frame->data_flag & NULL_FLAG) ||
		((!hw->send_error_frame_flag) &&
		(frame->data_flag & ERROR_FLAG)) ||
		((hw->i_only & 0x1) &&
		(!(frame->data_flag & I_FLAG))))) {
		frame->show_frame = false;
		return 0;
	}

	if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_DPB_DETAIL)) {
		dpb_print(hw, 0,
			"%s, fs[%d] poc %d, buf_spec_num %d\n",
			__func__, frame->index, frame->poc,
			frame->buf_spec_num);
		print_pic_info(hw, "predis_frm",
			frame->frame, -1);
		print_pic_info(hw, "predis_top",
			frame->top_field, -1);
		print_pic_info(hw, "predis_bot",
			frame->bottom_field, -1);
	}

	if ((!hw->enable_fence) && (frame->data_flag & NOOUTPUT_FLAG))
		frame->show_frame = false;
	else
		frame->show_frame = true;

	return 0;
}

static void put_vf_to_avbc_q(struct vdec_h264_hw_s *hw, struct vframe_s *vf)
{
	if (kfifo_get(&hw->display_q, &vf)) {
		kfifo_put(&hw->avbc_display_q, (const struct vframe_s *)vf);
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s(vf %px type %d index 0x%x) avbc_display_q %d ts %llu\n",
			__func__, vf, vf->type, vf->index,
			kfifo_len(&hw->avbc_display_q),
			vf->timestamp);
	}
}

static int post_video_frame(struct vdec_s *vdec, struct FrameStore *frame)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct vframe_s *vf = NULL;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int buffer_index = frame->buf_spec_num;
	struct aml_vcodec_ctx * v4l2_ctx = hw->v4l2_ctx;
	struct aml_buf *aml_buf = NULL;
	ulong nv_order = VIDTYPE_VIU_NV21;
	int bForceInterlace = 0;
	int vf_count = 1;
	int i;
	int ud_index;
	struct buffer_spec_s *pic = &hw->buffer_spec[buffer_index];
	u32 slice_type = 0;
	u32 offset = 0;
	int dw_mode = get_double_write_mode(hw);
	struct aml_buf *sub0_buf = NULL;
	struct aml_buf *sub1_buf = NULL;

	/* swap uv */
	if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12) ||
		(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12M))
		nv_order = VIDTYPE_VIU_NV12;

	if (!is_interlace(frame) || (pic->pic_field == V4L2_FIELD_NONE))
		vf_count = 1;
	else
		vf_count = 2;

	bForceInterlace = check_force_interlace(hw, hw->src_w, hw->src_h);
	if (aml_buf_is_dynamic_mode_inited(&v4l2_ctx->bm) ||
		(v4l2_ctx->vpp_is_need && (pic->pic_field == V4L2_FIELD_INTERLACED)) ||
		v4l2_ctx->ge2d_is_need) {
		bForceInterlace = 1;
	}
	if (bForceInterlace)
		vf_count = 2;

//di_post not support PIC_DOUBLE_FRAME and PIC_TRIPLE_FRAME
	if (frame->frame != NULL &&
			(frame->frame->pic_struct == PIC_TOP_BOT_TOP ||
			 frame->frame->pic_struct == PIC_BOT_TOP_BOT ||
			 ((frame->frame->pic_struct == PIC_TRIPLE_FRAME) && !v4l2_ctx->enable_di_post))) {
		vf_count = 3;
	}

	if (!hw->enable_fence)
		hw->buffer_spec[buffer_index].vf_ref = 0;
	fill_frame_info(hw, frame);

	if (((vdec->prog_only) || (!v4l2_ctx->vpp_is_need && !v4l2_ctx->enable_di_post && !v4l2_ctx->ge2d_is_need)))
		vf_count = 1;
	if (v4l2_ctx->vpp_is_need && (vf_count == 1) && (pic->pic_field != V4L2_FIELD_NONE)) {
		struct StorablePicture *valid_pic = frame->top_field ? frame->top_field : frame->bottom_field;

		aml_buf = (struct aml_buf *)hw->buffer_spec[buffer_index].cma_alloc_addr;
		if (aml_buf) {
			aml_buf_put_ref(&v4l2_ctx->bm, aml_buf);
			if (valid_pic) {
				int pic_struct = valid_pic->pic_struct;
				if (pic_struct == PIC_TOP_BOT_TOP || pic_struct == PIC_BOT_TOP_BOT)
					aml_buf_put_ref(&v4l2_ctx->bm, aml_buf);
			}

			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s the vf_count of interlace video is set as one.\n", __func__);
		}
	}

	aml_buf = (struct aml_buf *)hw->buffer_spec[buffer_index].cma_alloc_addr;
	if (!aml_buf) {
		dpb_print(hw, 0,
		"[ERR]: aml_buf(index: %d) is NULL!\n",
		buffer_index);

		return -1;
	}

	sub0_buf = (struct aml_buf *)aml_buf->sub_buf[0];
	sub1_buf = (struct aml_buf *)aml_buf->sub_buf[1];
	if (aml_buf_is_dynamic_mode_inited(&v4l2_ctx->bm)
		&& vf_count == 2 && frame->show_frame) {
		if (!aml_buf_check_uvm_dma_recycled(&v4l2_ctx->bm, (ulong)pic->buf_adr, (ulong)sub1_buf->entry.key))
			aml_buf_put_free_dmabuf(&v4l2_ctx->bm, pic->buf_adr, sub1_buf->entry.key, false);
		aml_buf_set_unbind_dmabuf(&v4l2_ctx->bm, sub1_buf);
	}

	for (i = 0; i < vf_count; i++) {
		if (kfifo_get(&hw->newframe_q, &vf) == 0 || vf == NULL) {
			dpb_print(hw, PRINT_FLAG_ERROR,
				"%s fatal error, no available buffer slot.\n", __func__);
			return -1;
		}
		vf->frame_type = 0;
		vf->duration_pulldown = 0;
		vf->src_fmt.dv_id = v4l2_ctx->dv_id;
		vf->decoder_instid = v4l2_ctx->id;
		if (!(is_iframe(frame)) && hw->unstable_pts) {
			vf->pts = 0;
			vf->pts_us64 = 0;
			vf->timestamp = 0;
			vf->index = VF_INDEX(frame->index, buffer_index);
		} else {
			if ((i == 0) && (vf_count == 2))
				vf->timestamp = frame->last_field_timestamp;
			else
				vf->timestamp = frame->timestamp;
			if ((pic->pic_field == V4L2_FIELD_INTERLACED) &&
				!v4l2_ctx->vpp_is_need && vf_count == 1 &&
				frame->last_field_timestamp != frame->timestamp) {
				if (input_frame_based(vdec) && IS_DROP_MODE(hw)) {
					v4l2_ctx->current_timestamp =
						frame->last_field_timestamp;
					vdec_v4l_post_error_frame_event(v4l2_ctx);
				}
			}
			vf->pts = frame->pts;
			vf->pts_us64 = frame->pts64;
			/*
			* If it’s a one-field-per-packet video, GST requires that
			* the second field uses the original PTS instead of setting it to 0.
			*/
			if ((i > 0) && v4l2_ctx->second_field_pts_mode) {
				if (!p_H264_Dpb->mVideo.dec_picture ||
					(p_H264_Dpb->mVideo.dec_picture->pic_struct != PIC_TOP &&
					p_H264_Dpb->mVideo.dec_picture->pic_struct != PIC_BOT)) {
					vf->timestamp = 0;
				}
			}

			vf->index = VF_INDEX(frame->index, buffer_index);
		}

		vf->v4l_mem_handle = hw->buffer_spec[buffer_index].cma_alloc_addr;

		if (hw->enable_fence) {
			/* fill fence information. */
			if (hw->fence_usage == FENCE_USE_FOR_DRIVER)
				vf->fence	= frame->fence;
		}

		if (hw->mmu_enable) {
			if (dw_mode & 0x10) {
				/* double write only */
				vf->compBodyAddr = 0;
				vf->compHeadAddr = 0;
			} else {
				/*head adr*/
				vf->compHeadAddr =
				hw->buffer_spec[buffer_index].alloc_header_addr;
				/*body adr*/
				vf->compBodyAddr = 0;
				vf->canvas0Addr = vf->canvas1Addr = 0;
			}

			vf->type = VIDTYPE_SCATTER;

			if (dw_mode) {
				vf->type |= VIDTYPE_PROGRESSIVE
					| VIDTYPE_VIU_FIELD;
				vf->type |= nv_order;
					vf->type |= VIDTYPE_COMPRESS;

				vf->canvas0Addr = vf->canvas1Addr = -1;
				vf->plane_num = 2;
				vf->canvas0_config[0] =
					hw->buffer_spec[buffer_index].
						canvas_config[0];
				vf->canvas0_config[1] =
					hw->buffer_spec[buffer_index].
						canvas_config[1];

				vf->canvas1_config[0] =
					hw->buffer_spec[buffer_index].
						canvas_config[0];
				vf->canvas1_config[1] =
					hw->buffer_spec[buffer_index].
						canvas_config[1];

			} else {
				vf->type |=
					VIDTYPE_COMPRESS | VIDTYPE_VIU_FIELD;
				vf->canvas0Addr = vf->canvas1Addr = 0;
			}

			vf->bitdepth =
				BITDEPTH_Y8 | BITDEPTH_U8 | BITDEPTH_V8;

			vf->compWidth = hw->src_w;
			vf->compHeight = hw->src_h;
		} else {
			vf->type = VIDTYPE_PROGRESSIVE | VIDTYPE_VIU_FIELD |
				nv_order;

			vf->canvas0Addr = vf->canvas1Addr =
			spec2canvas(&hw->buffer_spec[buffer_index]);
#ifdef VDEC_DW
			if ((get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T7) ||
				(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2)) {
				if (IS_VDEC_DW(hw))
					vf->canvas0Addr = vf->canvas1Addr =
						vdec_dw_spec2canvas(&hw->buffer_spec[buffer_index]);
			} else {
				if (IS_VDEC_DW(hw))
					vf->canvas0Addr = vf->canvas1Addr = -1;
			}
#endif

		}
		if (frame->data_flag & ERROR_FLAG ||
			frame->data_flag & NODISP_FLAG) {
			vf->frame_type |= V4L2_BUF_FLAG_ERROR;
			if (IS_DROP_MODE(hw)) {
				v4l2_ctx->current_timestamp = frame->last_field_timestamp;
				vdec_v4l_post_error_frame_event(hw->v4l2_ctx);
			}
		}

		vf->src_crop.magic_code = SRC_CROP_MAGIC_CODE;
		vf->src_crop.bottom = hw->crop_bottom;
		vf->src_crop.right = hw->crop_right;
		vf->src_crop.top = hw->crop_top;
		vf->src_crop.left = hw->crop_left;

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"original(%d, %d), crop(%d, %d), vf crop val(%d/%d/%d/%d)\n",
			hw->frame_width, hw->frame_height, hw->src_w, hw->src_h,
			vf->src_crop.top, vf->src_crop.bottom, vf->src_crop.left, vf->src_crop.right);

		set_frame_info(hw, vf, buffer_index);
		if (hw->discard_dv_data) {
			vf->discard_dv_data = true;
		}

		if (hw->mmu_enable && dw_mode) {
			vf->width = hw->frame_width /
				get_double_write_ratio(dw_mode);
			vf->height = hw->frame_height /
				get_double_write_ratio(dw_mode);
		}

		vf->flag = 0;
		if (frame->data_flag & I_FLAG)
			vf->flag |= VFRAME_FLAG_SYNCFRAME;
		if (frame->data_flag & ERROR_FLAG)
			vf->flag |= VFRAME_FLAG_ERROR_RECOVERY;

		if (hw->high_bandwidth_flag) {
			vf->flag |= VFRAME_FLAG_HIGH_BANDWIDTH;
		}
		if (hw->enable_fence) {
			vf->flag |= VFRAME_FLAG_GAME_MODE;
		}

		if (!hw->enable_fence) {
			hw->buffer_spec[buffer_index].used = 2;
			if (i == 0)
				hw->buffer_spec[buffer_index].vf_ref = vf_count;
		}

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s %d frame = %p top_field = %p bottom_field = %p\n", __func__, __LINE__, frame->frame,
			frame->top_field, frame->bottom_field);

		if (frame->frame != NULL) {
			dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
				"%s %d coded_frame = %d frame_mbs_only_flag = %d structure = %d\n", __func__, __LINE__,
				frame->frame->coded_frame, frame->frame->frame_mbs_only_flag, frame->frame->structure);
		}

		if ((pic->pic_field != V4L2_FIELD_NONE)
			&& ((bForceInterlace || (is_interlace(frame))
			|| (!p_H264_Dpb->mSPS.frame_mbs_only_flag)))) {
			vf->type =
				VIDTYPE_INTERLACE_FIRST |
				nv_order;

			if (frame->frame != NULL &&
				(frame->frame->pic_struct == PIC_TOP_BOT ||
				frame->frame->pic_struct == PIC_BOT_TOP  ||
				frame->frame->pic_struct == PIC_TOP_BOT_TOP ||
				frame->frame->pic_struct == PIC_BOT_TOP_BOT) &&
				frame->frame->coded_frame) {
				if (frame->frame != NULL && (frame->frame->pic_struct == PIC_TOP_BOT ||
					frame->frame->pic_struct == PIC_TOP_BOT_TOP)) {
				vf->type |= (i == 0 ?
					VIDTYPE_INTERLACE_TOP :
					i == 1?VIDTYPE_INTERLACE_BOTTOM :
					VIDTYPE_INTERLACE_TOP);
				} else if (frame->frame != NULL && (frame->frame->pic_struct == PIC_BOT_TOP ||
					frame->frame->pic_struct == PIC_BOT_TOP_BOT)) {
					vf->type |= (i == 0 ?
					VIDTYPE_INTERLACE_BOTTOM :
					i == 1?VIDTYPE_INTERLACE_TOP :
					VIDTYPE_INTERLACE_BOTTOM);
				}
			} else if (frame->top_field != NULL && frame->bottom_field != NULL) {/*top first*/
				if (frame->top_field->poc <= frame->bottom_field->poc)
					vf->type |= (i == 0 ?
						VIDTYPE_INTERLACE_TOP :
						VIDTYPE_INTERLACE_BOTTOM);
				else
					vf->type |= (i == 0 ?
						VIDTYPE_INTERLACE_BOTTOM :
						VIDTYPE_INTERLACE_TOP);
			} else if (frame->frame == NULL) {
				if (frame->top_field != NULL) {
					vf->type |= VIDTYPE_INTERLACE_TOP;
				} else {
					vf->type |= VIDTYPE_INTERLACE_BOTTOM;
				}
			} else {
				vf->type |= (i == 0 ?
					VIDTYPE_INTERLACE_TOP :
					VIDTYPE_INTERLACE_BOTTOM);
			}
			if (vf->duration >= 1600 * vf_count)
				vf->duration = vf->duration / vf_count;
			if (i >= 1) {
				vf->pts = 0;
				vf->pts_us64 = 0;
			}

			if (frame->frame) {
				dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
					"%s %d type = 0x%x pic_struct = %d pts = 0x%x pts_us64 = 0x%llx bForceInterlace = %d\n",
					__func__, __LINE__, vf->type, frame->frame->pic_struct,
					vf->pts, vf->pts_us64, bForceInterlace);
			}
		}else if (frame->frame != NULL &&
			 (frame->frame->pic_struct == PIC_DOUBLE_FRAME ||
			 frame->frame->pic_struct == PIC_TRIPLE_FRAME) && i >= 1){
			vf->pts = 0;
			vf->pts_us64 = 0;
		}

		if (hw->i_only) {
			if (vf_count == 1 && frame->is_used == 1 && frame->top_field
				&& frame->bottom_field == NULL && frame->frame == NULL) {
				vf->type =
					VIDTYPE_INTERLACE_FIRST |
					nv_order;
				vf->type |= VIDTYPE_INTERLACE_TOP;
				if (vf->duration >= 3200)
					vf->duration = vf->duration/2;
			}

			if (vf_count == 1 && frame->is_used == 2 && frame->bottom_field
				&& frame->top_field == NULL && frame->frame == NULL) {
				vf->type =
					VIDTYPE_INTERLACE_FIRST |
					nv_order;
				vf->type |= VIDTYPE_INTERLACE_BOTTOM;
				if (vf->duration >= 3200)
					vf->duration = vf->duration/2;
			}
		}

		if ((vf->type && VIDTYPE_INTERLACE != 0) &&
			(frame->bottom_field != NULL) &&
			(frame->top_field != NULL)) {
			if ((vf->type & VIDTYPE_INTERLACE_BOTTOM) == VIDTYPE_INTERLACE_BOTTOM) {
				slice_type = frame->bottom_field->slice_type;
				offset = frame->bottom_field->offset_delimiter;
			} else {
				slice_type = frame->top_field->slice_type;
				offset = frame->top_field->offset_delimiter;
			}
		} else {
			slice_type = frame->slice_type;
			offset = frame->offset_delimiter;
		}

		if (slice_type == I_SLICE) {
			vf->frame_type |= V4L2_BUF_FLAG_KEYFRAME;
		} else if (slice_type == P_SLICE) {
			vf->frame_type |= V4L2_BUF_FLAG_PFRAME;
		} else if (slice_type == B_SLICE) {
			vf->frame_type |= V4L2_BUF_FLAG_BFRAME;
		}

		vf->sar_width = hw->width_aspect_ratio;
		vf->sar_height = hw->height_aspect_ratio;
		vf->dec_set_screen_mode = vdec->screen_mode;

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s %d vf->sar_width:%d, hw->width_aspect_ratio:%d, vf->sar_height:%d, hw->height_aspect_ratio:%d\n",
			__func__, __LINE__, vf->sar_width, hw->width_aspect_ratio,
			vf->sar_height, hw->height_aspect_ratio);

		if (vdec_stream_based(vdec)) {
			/* lookup by decoder */
			u64 frame_type = 0;
			struct checkoutptsoffset pts_st;
			u64 dur_offset = (u64)vf->duration;

			if (slice_type == I_SLICE)
				frame_type = KEYFRAME_FLAG;
			else if (slice_type == P_SLICE)
				frame_type = PFRAME_FLAG;
			else
				frame_type = BFRAME_FLAG;
			if (i == 0) {
				dur_offset = ((dur_offset << 32 | (frame_type << PTS_US64_FRAME_TYPE_SHIFT)) & 0xffffffff00000000) | offset;
				if (!v4l2_ctx->pts_serves_ops->checkout(v4l2_ctx->ptsserver_id, dur_offset, &pts_st)) {
					vf->pts = pts_st.pts;
					vf->pts_us64 = pts_st.pts_64;
					vf->timestamp = pts_st.pts_64;
				} else {
					vf->pts = 0;
					vf->pts_us64 = 0;
					vf->timestamp = 0;
				}
			} else {
				dur_offset = -1;
				if (!v4l2_ctx->pts_serves_ops->checkout(v4l2_ctx->ptsserver_id, dur_offset, &pts_st)) {
					vf->pts = pts_st.pts;
					vf->pts_us64 = pts_st.pts_64;
					vf->timestamp = pts_st.pts_64;
				} else {
					vf->pts = 0;
					vf->pts_us64 = 0;
					vf->timestamp = 0;
				}
			}
		}

		atomic_add(1, &hw->vf_pre_count);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
		if (high_bandwidth_dynamic_enabled) {
			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,"vf duration = %d\n", vf->duration);
			if (hw->high_bandwidth_flag ||
				vdec_profile_set_high_bandwidth_mode(hw_to_vdec(hw),
				hw->src_w, hw->src_h, vf->duration)) {
				hw->high_bandwidth_flag = 1;
				vf->type_ext |= VIDTYPE_EXT_HIGH_BANDWIDTH;
			}
		}
#endif
		vdec_vframe_ready(hw_to_vdec(hw), vf);

		if (!frame->show_frame) {
			vh264_vf_put(vf, vdec);
			atomic_add(1, &hw->vf_get_count);
			frame->pre_output = 1;
			hw->buffer_spec[buffer_index].vf_ref = 0;
			kfifo_put(&hw->newframe_q, (const struct vframe_s *)vf);
			ATRACE_COUNTER(hw->trace.new_q_name, kfifo_len(&hw->newframe_q));
			continue;
		}

		vf->src_fmt.play_id = vdec->inst_cnt;
		vf->type_original = vf->type;
		if (i == 0) {
			struct vdec_s *pvdec;
			struct vdec_info vs;

			pvdec = hw_to_vdec(hw);
			memset(&vs, 0, sizeof(struct vdec_info));
			pvdec->dec_status(pvdec, &vs);
			if (!v4l2_ctx->avbcd_work_mode)
				decoder_do_frame_check(pvdec, vf);

			vdec_fill_vdec_frame(pvdec, &hw->vframe_qos, &vs, vf, frame->hw_decode_time);
			v4l_h264_update_frame_info(hw, frame, vf);

			dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"[%s:%d] i_decoded_frame = %d p_decoded_frame = %d b_decoded_frame = %d\n",
			__func__, __LINE__,vs.i_decoded_frames,vs.p_decoded_frames,vs.b_decoded_frames);
		}

		ud_index = i;
		if (frame->frame != NULL &&
			(frame->frame->pic_struct == PIC_TOP_BOT ||
			frame->frame->pic_struct == PIC_BOT_TOP||
			frame->frame->pic_struct == PIC_TOP_BOT_TOP ||
			frame->frame->pic_struct == PIC_BOT_TOP_BOT ||
			frame->frame->pic_struct == PIC_DOUBLE_FRAME ||
			frame->frame->pic_struct ==  PIC_TRIPLE_FRAME))
			ud_index = 0;

		vf->vf_ud_param.magic_code = UD_MAGIC_CODE;
		vf->vf_ud_param.ud_param = pic->ud_param[ud_index];

		/* fix AFD data loss due to frame drops after decoded frame output */
		if (pic->ud_param[ud_index].buf_len == 0) {
			if (pic->ud_param[ud_index].meta_info.poc_number == 0) {
				memset(hw->afd_buf_bak, 0, sizeof(hw->afd_buf_bak));
				hw->afd_size_bak = 0;
			} else if (hw->afd_size_bak) {
				if (vf->vf_ud_param.ud_param.pbuf_addr == NULL) {
					vf->vf_ud_param.ud_param.buf_len = 0;
					dpb_print(hw, PRINT_FLAG_UD_DETAIL, "SEI BUF NULL\n");
				} else {
					memcpy(vf->vf_ud_param.ud_param.pbuf_addr,
							hw->afd_buf_bak, hw->afd_size_bak);
					vf->vf_ud_param.ud_param.buf_len = hw->afd_size_bak;
				}
			}
		} else {
			if (pic->ud_param[ud_index].buf_len > AFD_BUF_LEN_MAX)
				hw->afd_size_bak = AFD_BUF_LEN_MAX;
			else
				hw->afd_size_bak = pic->ud_param[ud_index].buf_len;
			memcpy(hw->afd_buf_bak, pic->ud_param[ud_index].pbuf_addr, hw->afd_size_bak);
		}

		if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_UD_DETAIL))
		{
			struct userdata_param_t ud_param = pic->ud_param[ud_index];
			{
				int j = 0;
				u8 *pstart = (u8 *)ud_param.pbuf_addr;
				PR_INIT(128);
				dpb_print(hw, 0, "%s:userdata len %d. vdec %p video_id %d, ud_index %d\n",
					__func__,ud_param.buf_len, vdec, ud_param.instance_id, ud_index);

				for (j = 0; j < ud_param.buf_len; j++) {
					PR_FILL("%02x ", pstart[j]);
					if (((j + 1) & 0xf) == 0)
						PR_INFO(DECODE_ID(hw));
				}
				PR_INFO(DECODE_ID(hw));
			}
		}

		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s: vf %px index %d poc %d frame_type %d dur %d type %x pts %d(0x%x), pts64 %lld(0x%x) ts %llu(0x%x)\n",
			__func__, vf, vf->index, frame->poc, vf->frame_type, vf->duration, vf->type, vf->pts, vf->pts,
			vf->pts_us64, vf->pts_us64, vf->timestamp, vf->timestamp);

		kfifo_put(&hw->display_q, (const struct vframe_s *)vf);
		ATRACE_COUNTER(hw->trace.pts_name, vf->timestamp);
		ATRACE_COUNTER(hw->trace.disp_q_name, kfifo_len(&hw->display_q));
		ATRACE_COUNTER(hw->trace.new_q_name, kfifo_len(&hw->newframe_q));
		vdec->vdec_fps_detec(vdec->id);
#ifdef AUX_DATA_CRC
		if (hw->buffer_spec[buffer_index].aux_data_size)
			decoder_do_aux_data_check(vdec, hw->buffer_spec[buffer_index].aux_data_buf,
				hw->buffer_spec[buffer_index].aux_data_size, frame->poc);
#endif

		dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
			"aux_data_size:%d signal_type:0x%x ext_signal_type:0x%x inst_cnt:%d vf:%p\n",
			hw->buffer_spec[buffer_index].aux_data_size, hw->video_signal_type,
			vf->ext_signal_type, vdec->inst_cnt, vf);

		if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_SEI_DETAIL)) {
			int i = 0;
			PR_INIT(128);

			for (i = 0; i < hw->buffer_spec[buffer_index].aux_data_size; i++) {
				PR_FILL("%02x ", hw->buffer_spec[buffer_index].aux_data_buf[i]);
				if (((i + 1) & 0xf) == 0)
					PR_INFO(hw->id);
			}
			PR_INFO(hw->id);
		}

		if (hw->buffer_spec[buffer_index].aux_data_size) {
			if (!hw->discard_dv_data)
				v4l2_ctx->aux_infos.bind_dv_buffer(v4l2_ctx,
					&vf->src_fmt.comp_buf,
					&vf->src_fmt.md_buf);
			if (v4l2_ctx->enable_di_post) {
				v4l2_ctx->bm.get_bm_frm_cnt(&v4l2_ctx->bm, vf);
				dpb_print(hw, PRINT_FLAG_SEI_DETAIL, "%s dv frm_index update %d\n",
					__func__, vf->frame_index);
			}
			update_vframe_src_fmt(vf,
				hw->buffer_spec[buffer_index].aux_data_buf,
				hw->buffer_spec[buffer_index].aux_data_size,
				false, vdec->vf_provider_name, NULL);
		}

		if (v4l2_ctx->no_fbc_output &&
				(v4l2_ctx->picinfo.bitdepth != 0 &&
				v4l2_ctx->picinfo.bitdepth != 8))
				v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
					aml_buf, vf);

		if (without_display_mode == 0) {
			if (v4l2_ctx->is_stream_off && ((!v4l2_ctx->avbcd_work_mode &&
					!aml_buf_is_dynamic_mode_inited(&v4l2_ctx->bm)) ||
					(v4l2_ctx->avbcd_work_mode && atomic_read(&hw->vf_pre_count) > 1))) {
				vh264_vf_put(vh264_vf_get(vdec), vdec);
				frame->pre_output = 1;
			} else {
				set_meta_data_to_vf(vf, UVM_META_DATA_VF_BASE_INFOS, hw->v4l2_ctx);
				if (i && sub0_buf) {
					struct aml_buf *sub_buf =
							(i == 1) ? sub0_buf :
							sub1_buf;
					if (v4l2_ctx->enable_di_post &&
							!v4l2_ctx->avbcd_work_mode)
						v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
								sub_buf, vf);
					aml_buf_set_vframe(sub_buf, vf);
					vdec_tracing(&v4l2_ctx->vtr, VTRACE_DEC_PIC_0, sub_buf->index);
					if (v4l2_ctx->avbcd_work_mode) {
						put_vf_to_avbc_q(hw, vf);
						h264_post_avbcd_task(hw);
					} else
						aml_buf_done(&v4l2_ctx->bm, sub_buf, BUF_USER_DEC);
				} else {
					if (v4l2_ctx->enable_di_post &&
							!v4l2_ctx->avbcd_work_mode)
						v4l2_ctx->fbc_transcode_and_set_vf(v4l2_ctx,
								aml_buf, vf);
					aml_buf_set_vframe(aml_buf, vf);
					vdec_tracing(&v4l2_ctx->vtr, VTRACE_DEC_PIC_0, aml_buf->index);
					if (vdec->avbc_dump_enable && vf->compHeadAddr) {
						aml_buf_get_ref(&v4l2_ctx->bm, aml_buf);
						kfifo_put(&vdec->avbc_dump_q,
							(const struct vframe_s *)vf);
					}
					if (v4l2_ctx->avbcd_work_mode) {
						put_vf_to_avbc_q(hw, vf);
						h264_post_avbcd_task(hw);
					} else
						aml_buf_done(&v4l2_ctx->bm, aml_buf, BUF_USER_DEC);
				}
			}
		} else {
			vh264_vf_put(vh264_vf_get(vdec), vdec);
			frame->pre_output = 1;
		}
	}
	if (dpb_is_debug(DECODE_ID(hw),
		PRINT_FLAG_DUMP_BUFSPEC))
		dump_bufspec(hw, __func__);

	return 0;
}

int post_picture_early(struct vdec_s *vdec, int index)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct h264_dpb_stru *dpb_stru = &hw->dpb;
	struct FrameStore fs;
	u32 offset_lo, offset_hi;

	if (!hw->enable_fence)
		return 0;

	/* create fence for each buffers. */
	if (vdec_timeline_create_fence(vdec->sync))
		return -1;

	memset(&fs, 0, sizeof(fs));

	fs.buf_spec_num		= index;
	fs.fence		= vdec->sync->fence;
	fs.slice_type		= dpb_stru->mSlice.slice_type;
	fs.dpb_frame_count	= dpb_stru->dpb_frame_count;

	offset_lo = dpb_stru->dpb_param.l.data[OFFSET_DELIMITER_LO];
	offset_hi = dpb_stru->dpb_param.l.data[OFFSET_DELIMITER_HI];
	fs.offset_delimiter	= (offset_lo | offset_hi << 16);

	if (hw->chunk) {
		fs.pts		= hw->chunk->pts;
		fs.pts64	= hw->chunk->pts64;
		fs.timestamp	= hw->chunk->timestamp;
	}
	fs.show_frame = true;
	post_video_frame(vdec, &fs);
	hw->fence_mode_buf_status = FENCE_MODE_BUF_POSTED;

	display_frame_count[DECODE_ID(hw)]++;

	/* early trigger fence after post buffer in slice header done */
	if (fence_early_trigger) {
		/* notify signal to wake up wq of fence. */
		if (hw->enable_fence && (hw->fence_mode_buf_status == FENCE_MODE_BUF_POSTED) && vdec->sync->fence) {
			int ret = dma_fence_get_status(vdec->sync->fence);
			if (ret == 0) {
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"%s, early trigger fence (fence=%p)\n",
					__func__, vdec->sync->fence);
				vdec_timeline_increase(vdec->sync, 1);
				hw->fence_mode_buf_status = FENCE_MODE_BUF_SIGNALED;
			}
		}
	}

	return 0;
}

int prepare_display_buf(struct vdec_s *vdec, struct FrameStore *frame)
{
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	if (hw->enable_fence) {
		int i, j, used_size, ret, fence_ref;
		int signed_count = 0;
		struct vframe_s *signed_fence[VF_POOL_SIZE];
		struct aml_buf *buf;

		if (post_prepare_process(vdec, frame))
			return -1;

		if (!frame->show_frame)
			dpb_print(hw, 0, "do not display.\n");

		hw->buffer_spec[frame->buf_spec_num].used = 2;
		hw->buffer_spec[frame->buf_spec_num].vf_ref = 1;
		hw->buffer_spec[frame->buf_spec_num].fs_idx = frame->index;

		/* notify signal to wake up wq of fence. */
		if (hw->enable_fence && (hw->fence_mode_buf_status == FENCE_MODE_BUF_POSTED) && vdec->sync->fence) {
			int ret = dma_fence_get_status(vdec->sync->fence);
			if (ret == 0) {
				if (fence_drop_error_frame &&
					((hw->data_flag & ERROR_FLAG) ||
					(frame->data_flag & ERROR_FLAG) ||
					!frame->show_frame)) {
					vdec_fence_status_set(vdec->sync->fence, -1);
					dpb_print(hw, 0,
						"%s, enable_fence, hw->data_flag:0x%x, frame->data_flag:0x%x, frame->show_frame:%d, vdec_fence_status_set error.\n",
						__FUNCTION__, hw->data_flag, frame->data_flag, frame->show_frame);
				}
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"%s, trigger fence after picture done by default (fence=%p)\n",
					__func__,  vdec->sync->fence);
				vdec_timeline_increase(vdec->sync, 1);
				hw->fence_mode_buf_status = FENCE_MODE_BUF_SIGNALED;
			}
		}

		mutex_lock(&hw->fence_mutex);
		used_size = hw->fence_vf_s.used_size;
		if (used_size) {
			for (i = 0, j = 0; i < VF_POOL_SIZE && j < used_size; i++) {
				if (hw->fence_vf_s.fence_vf[i] != NULL) {

					dpb_print(hw, 0,
						"%s enable_fence, fence_vf[%d]:%p, fence_vf[%d]->fence:%p, used_size:%d\n",
						__func__, i, hw->fence_vf_s.fence_vf[i], i, hw->fence_vf_s.fence_vf[i]->fence, used_size);

					ret = dma_fence_get_status(hw->fence_vf_s.fence_vf[i]->fence);
					fence_ref = kref_read(&hw->fence_vf_s.fence_vf[i]->fence->refcount);
					if ((ret < 0) ||
						(ret == 1 && fence_ref != 2)) {
						signed_fence[signed_count] = hw->fence_vf_s.fence_vf[i];
						hw->fence_vf_s.fence_vf[i] = NULL;
						hw->fence_vf_s.used_size--;
						signed_count++;
					}
					j++;
				}
			}
		}
		mutex_unlock(&hw->fence_mutex);
		if (signed_count != 0) {
			for (i = 0; i < signed_count; i++) {
				if (!signed_fence[i])
					continue;
				buf = (struct aml_buf *)signed_fence[i]->v4l_mem_handle;

				dpb_print(hw, 0,
					"%s enable_fence, aml_buf_put_ref, then h264_recycle_dec_resource\n",
					__func__);

				aml_buf_put_ref(&ctx->bm , buf);

				h264_recycle_dec_resource(hw, buf);
				frame->pre_output = 1;
			}
		}

		return 0;
	}

	if (post_prepare_process(vdec, frame))
		return -1;

	if (post_video_frame(vdec, frame))
		return -1;

	display_frame_count[DECODE_ID(hw)]++;
	return 0;
}

int notify_v4l_eos(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vframe_s *vf = &hw->vframe_dummy;
	struct aml_buf *aml_buf = NULL;
	int index = INVALID_IDX;
	ulong expires;

	if (hw->eos) {
		expires = jiffies + msecs_to_jiffies(2000);
		while (!have_free_buf_spec(vdec, true)  || (ctx->avbcd_work_mode && aml_buf_empty(&ctx->bm))) {
			if (time_after(jiffies, expires)) {
				dpb_err(hw, 0, "[%d] H264 isn't enough buff for notify eos.\n", ctx->id);
				return 0;
			}
			usleep_range(500, 1000);
		}

		index = v4l_get_free_buf_idx(vdec);
		if (INVALID_IDX == index) {
			dpb_err(hw, 0, "[%d] H264 EOS get free buff fail.\n", ctx->id);
			return 0;
		}

		if (ctx->avbcd_work_mode)
			aml_buf = hw->buffer_spec[index].am_buf;
		else
			aml_buf = (struct aml_buf *)
				hw->buffer_spec[index].cma_alloc_addr;

		vf->type		|= VIDTYPE_V4L_EOS;
		vf->timestamp		= ULLONG_MAX;
		vf->flag		= VFRAME_FLAG_EMPTY_FRAME_V4L;
		vf->v4l_mem_handle	= (ulong)aml_buf;

		vdec_vframe_ready(vdec, vf);
		aml_buf_set_vframe(aml_buf, vf);
		kfifo_put(&hw->display_q, (const struct vframe_s *)vf);

		ATRACE_COUNTER(hw->trace.pts_name, vf->timestamp);

		vdec_tracing(&ctx->vtr, VTRACE_DEC_PIC_0, aml_buf->index);
		if (ctx->avbcd_work_mode) {
			put_vf_to_avbc_q(hw, vf);
			h264_post_avbcd_task(hw);
		} else
			aml_buf_done(&ctx->bm, aml_buf,BUF_USER_DEC);

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"[%d] H264 EOS notify.\n", ctx->id);
	}

	return 0;
}

/******************
 * Hardware config
 */
char *slice_type_name[] = {
	"P_SLICE ",
	"B_SLICE ",
	"I_SLICE ",
	"SP_SLICE",
	"SI_SLICE",
};

char *picture_structure_name[] = {
	"FRAME",
	"TOP_FIELD",
	"BOTTOM_FIELD"
};

void print_pic_info(struct vdec_h264_hw_s *hw, const char *info,
			struct StorablePicture *pic,
			int slice_type)
{
	if (pic)
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"%s: %s (original %s), %s, mb_aff_frame_flag %d  poc %d, pic_num %d, buf_spec_num %d data_flag 0x%x\n",
		info,
		picture_structure_name[pic->structure],
		pic->coded_frame ? "Frame" : "Field",
		(slice_type < 0 ||
		slice_type >= (sizeof(slice_type_name) / sizeof(slice_type_name[0]))) ? "" : slice_type_name[slice_type],
		pic->mb_aff_frame_flag,
		pic->poc,
		pic->pic_num,
		pic->buf_spec_num,
		pic->data_flag);
}

static void reset_process_time(struct vdec_h264_hw_s *hw)
{
	if (hw->start_process_time) {
//		unsigned process_time =
//			1000 * (jiffies - hw->start_process_time) / HZ;
		hw->start_process_time = 0;
//		if (process_time > max_process_time[DECODE_ID(hw)])
//			max_process_time[DECODE_ID(hw)] = process_time;
	}
}

static void start_process_time(struct vdec_h264_hw_s *hw)
{
	hw->decode_timeout_count = 10;
	hw->start_process_time = jiffies;
}

static void config_aux_buf(struct vdec_h264_hw_s *hw)
{
	WRITE_VREG(H264_AUX_ADR, hw->aux_phy_addr);
	WRITE_VREG(H264_AUX_DATA_SIZE,
		((hw->prefix_aux_size >> 4) << 16) |
		(hw->suffix_aux_size >> 4)
		);
}

/*
* dv_meta_flag: 1, dolby meta only; 2, not include dolby meta
*/
static void set_aux_data(struct vdec_h264_hw_s *hw,
	struct StorablePicture *pic, unsigned char suffix_flag,
	unsigned char dv_meta_flag, struct vdec_h264_hw_s *hw_b)
{
	int i;
	unsigned short *aux_adr;
	unsigned size_reg_val = READ_VREG(H264_AUX_DATA_SIZE);
	unsigned aux_count = 0;
	int aux_size = 0;
	struct vdec_h264_hw_s *hw_buf = hw_b ? hw_b : hw;
	if (pic == NULL || pic->buf_spec_num < 0 || pic->buf_spec_num >= BUFSPEC_POOL_SIZE
		|| (!is_buf_spec_in_use(hw, pic->buf_spec_num)))
		return;

	if (suffix_flag) {
		aux_adr = (unsigned short *)(hw_buf->aux_addr + hw_buf->prefix_aux_size);
		aux_count = ((size_reg_val & 0xffff) << 4) >> 1;
		aux_size = hw_buf->suffix_aux_size;
	} else {
		aux_adr = (unsigned short *)hw_buf->aux_addr;
		aux_count = ((size_reg_val >> 16) << 4) >> 1;
		aux_size = hw_buf->prefix_aux_size;
	}
	if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_SEI_DETAIL)) {
		dpb_print(hw, 0,
			"%s:poc %d old size %d count %d,suf %d dv_flag %d\n",
			__func__, pic->poc, AUX_DATA_SIZE(pic),
			aux_count, suffix_flag, dv_meta_flag);
	}
	if (aux_size > 0 && aux_count > 0) {
		int heads_size = 0;

		for (i = 0; i < aux_count; i++) {
			unsigned char tag = aux_adr[i] >> 8;
			if (tag != 0 && tag != 0xff) {
				if (dv_meta_flag == 0)
					heads_size += 8;
				else if (dv_meta_flag == 1 && tag == 0x1)
					heads_size += 8;
				else if (dv_meta_flag == 2 && tag != 0x1)
					heads_size += 8;
			}
		}

		if (AUX_DATA_BUF(pic)) {
			unsigned char valid_tag = 0;
			unsigned char *h =
				AUX_DATA_BUF(pic) +
				AUX_DATA_SIZE(pic);
			unsigned char *p = h + 8;
			int len = 0;
			int padding_len = 0;
			for (i = 0; i < aux_count; i += 4) {
				int ii;
				unsigned char tag = aux_adr[i + 3] >> 8;
				if (tag != 0 && tag != 0xff) {
					if (dv_meta_flag == 0)
						valid_tag = 1;
					else if (dv_meta_flag == 1 && tag == 0x1)
						valid_tag = 1;
					else if (dv_meta_flag == 2 && tag != 0x1)
						valid_tag = 1;
					else
						valid_tag = 0;
					if (valid_tag && len > 0) {
						AUX_DATA_SIZE(pic) += (len + 8);
						h[0] = (len >> 24) & 0xff;
						h[1] = (len >> 16) & 0xff;
						h[2] = (len >> 8) & 0xff;
						h[3] = (len >> 0) & 0xff;
						h[6] = (padding_len >> 8) & 0xff;
						h[7] = (padding_len) & 0xff;
						h += (len + 8);
						p += 8;
						len = 0;
						padding_len = 0;
					}
					if (valid_tag) {
						h[4] = tag;
						h[5] = 0;
						h[6] = 0;
						h[7] = 0;
					}
				}
				if (valid_tag) {
					for (ii = 0; ii < 4; ii++) {
						unsigned short aa = aux_adr[i + 3 - ii];
						*p = aa & 0xff;
						p++;
						len++;
					}
				}
			}
			if (len > 0) {
				AUX_DATA_SIZE(pic) += (len + 8);
				h[0] = (len >> 24) & 0xff;
				h[1] = (len >> 16) & 0xff;
				h[2] = (len >> 8) & 0xff;
				h[3] = (len >> 0) & 0xff;
				h[6] = (padding_len >> 8) & 0xff;
				h[7] = (padding_len) & 0xff;
			}
			if (dpb_is_debug(DECODE_ID(hw),
				PRINT_FLAG_SEI_DETAIL)) {
				dpb_print(hw, 0,
					"aux: (size %d) suffix_flag %d\n",
					AUX_DATA_SIZE(pic), suffix_flag);
				for (i = 0; i < AUX_DATA_SIZE(pic); i++) {
					if ((i & 0xf) == 0)
						dpb_print(hw, 0, "%02x ", AUX_DATA_BUF(pic)[i]);
					else
						dpb_print_cont(hw, 0, "%02x ", AUX_DATA_BUF(pic)[i]);
					if (((i + 1) & 0xf) == 0)
						dpb_print_cont(hw, 0, "\n");
				}
				dpb_print_cont(hw, 0, "\n");
			}
		}
	}

}

static void dump_aux_buf(struct vdec_h264_hw_s *hw)
{
	int i;
	unsigned short *aux_adr = (unsigned short *)hw->aux_addr;
	unsigned aux_size = (READ_VREG(H264_AUX_DATA_SIZE) >> 16) << 4;

	if (hw->prefix_aux_size > 0) {
		dpb_print(hw, 0, "prefix aux: (size %d)\n", aux_size);
		for (i = 0; i < (aux_size >> 1); i++) {
			if ((i & 0xf) == 0)
				dpb_print(hw, 0, "%04x ", *(aux_adr + i));
			else
				dpb_print_cont(hw, 0, "%04x ", *(aux_adr + i));
			if (((i + 1) & 0xf) == 0)
				dpb_print_cont(hw, 0, "\n");
		}
		dpb_print_cont(hw, 0, "\n");
	}
	if (hw->suffix_aux_size > 0) {
		aux_adr = (unsigned short *)(hw->aux_addr + hw->prefix_aux_size);
		aux_size = (READ_VREG(H264_AUX_DATA_SIZE) & 0xffff) << 4;
		dpb_print(hw,
			0, "suffix aux: (size %d)\n", aux_size);
		for (i = 0; i < (aux_size >> 1); i++) {
			if ((i & 0xf) == 0)
				dpb_print(hw, 0, "%04x ", *(aux_adr + i));
			else
				dpb_print_cont(hw, 0, "%04x ", *(aux_adr + i));
			if (((i + 1) & 0xf) == 0)
				dpb_print_cont(hw, 0, "\n");
		}
		dpb_print_cont(hw, 0, "\n");
	}
}

#ifdef VDEC_DW
struct vdec_dw_param_set{
	char dw_x_shrink_1st;
	char dw_x_shrink_2nd;
	char dw_x_shrink_3rd;
	char dw_y_shrink_1st;
	char dw_y_shrink_2nd;
	char dw_y_shrink_3rd;
	char dw_merge_8to16;
	char dw_merge_16to32;
	char dw_dma_blk_mode;
	char dw_bwsave_mode;
};

static void h264_vdec_dw_cfg(struct vdec_h264_hw_s *hw, int canvas_pos)
{
	u32 data32 = 0, stride = 0;
	struct vdec_dw_param_set *p = NULL;
	struct vdec_dw_param_set dw_param_set_pool[] = {
		/*x1, x2, x3, y1, y2, y3, m8t6, m16to32 */
		//{0, 0, 0, 0, 0, 0, 0, 0, 0, 1},	/* 1/1, 1/1 */
		{1, 0, 0, 0, 0, 0, 0, 0, 0, 1},		/* 1/2, 1/1 */
		{1, 0, 0, 1, 0, 0, 0, 0, 0, 1},		/* 1/2, 1/2 */
		//{1, 0, 0, 1, 1, 0, 0, 0, 0, 1},	/* 1/4, 1/2 */
		{2, 0, 1, 1, 3, 0, 0, 1, 0, 1},		/* 1/4, 1/4 */
		//{1, 1, 1, 0, 1, 1, 1, 1, 0, 1},	/*> 1080p 1/8, 1/4 */
		{1, 1, 1, 1, 1, 1, 1, 1, 0, 1},		/*> 1080p 1/8, 1/8 */
	};

	if (IS_VDEC_DW(hw))
		p = &dw_param_set_pool[__ffs(IS_VDEC_DW(hw))];
	else
		return;

	WRITE_VREG(MDEC_DOUBLEW_CFG3,
		hw->buffer_spec[canvas_pos].vdec_dw_y_addr); // luma start address
	WRITE_VREG(MDEC_DOUBLEW_CFG4,
		hw->buffer_spec[canvas_pos].vdec_dw_u_addr); // chroma start address

	stride = ALIGN_WIDTH((hw->mb_width << 4) / (IS_VDEC_DW(hw)));
	if ((IS_VDEC_DW(hw)) == 1)	//width 1/2
		stride >>= 1;
	data32 = (stride << 16) | stride;
	WRITE_VREG(MDEC_DOUBLEW_CFG5, data32); // chroma stride | luma stride

	data32 = 0;
	p->dw_dma_blk_mode = hw->canvas_mode;
	data32 |= ((p->dw_x_shrink_1st << 0 ) |     // 1st down-scale horizontal, 00:no-scale 01:1/2avg 10:left 11:right
		(p->dw_y_shrink_1st << 2 ) |     // 1st down-scale vertical,   00:no-scale 01:1/2avg 10:up   11:down
		(p->dw_x_shrink_2nd << 4 ) |     // 2nd down-scale horizontal, 00:no-scale 01:1/2avg 10:left 11:right
		(p->dw_y_shrink_2nd << 6 ) |     // 2nd down-scale vertical,   00:no-scale 01:1/2avg 10:up   11:down
		(p->dw_x_shrink_3rd << 8 ) |     // 3rd down-scale horizontal, 00:no-scale 01:1/2avg 10:left 11:right
		(p->dw_y_shrink_3rd << 10) |     // 3rd down-scale vertical,   00:no-scale 01:1/2avg 10:up   11:down
		(p->dw_merge_8to16 << 12 ) |     //  8->16 horizontal block merge for better ddr efficiency
		(p->dw_merge_16to32 << 13) |     // 16->32 horizontal block merge for better ddr efficiency
		(p->dw_dma_blk_mode << 14) |     // DMA block mode, 0:linear 1:32x32 2:64x32
#ifdef FOR_LPDDR4_EFFICIENCY
		(1 << 19) |
#endif
		(p->dw_bwsave_mode << 22));      // Save line buffers to save band width
	WRITE_VREG(MDEC_DOUBLEW_CFG1, data32); // add some special tests here

	data32 = 0;
	data32 |= (1 << 0) | (0 << 27);
	WRITE_VREG(MDEC_DOUBLEW_CFG0, data32); // Double Write Enable | source from dblk

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"vdec_double_write mode %d\n", IS_VDEC_DW(hw));
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"param {%d, %d, %d, %d, %d, %d, %d, %d, %d}\n",
		p->dw_x_shrink_1st,
		p->dw_y_shrink_1st,
		p->dw_x_shrink_2nd,
		p->dw_y_shrink_2nd,
		p->dw_x_shrink_3rd,
		p->dw_y_shrink_3rd,
		p->dw_merge_8to16,
		p->dw_merge_16to32,
		p->dw_dma_blk_mode);
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"cfg0,1,3,4,5 = {%x, %x, %x, %x, %x}\n",
		READ_VREG(MDEC_DOUBLEW_CFG0),
		READ_VREG(MDEC_DOUBLEW_CFG1),
		READ_VREG(MDEC_DOUBLEW_CFG3),
		READ_VREG(MDEC_DOUBLEW_CFG4),
		READ_VREG(MDEC_DOUBLEW_CFG5));
}
#endif

static void config_decode_mode(struct vdec_h264_hw_s *hw)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	struct vdec_s *vdec = hw_to_vdec(hw);
#endif
	if (input_frame_based(hw_to_vdec(hw)))
		WRITE_VREG(H264_DECODE_MODE,
			DECODE_MODE_MULTI_FRAMEBASE);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	else if (vdec->slave)
		WRITE_VREG(H264_DECODE_MODE,
			(hw->got_valid_nal << 8) |
			DECODE_MODE_MULTI_DVBAL);
	else if (vdec->master)
		WRITE_VREG(H264_DECODE_MODE,
			(hw->got_valid_nal << 8) |
			DECODE_MODE_MULTI_DVENL);
#endif
	else
		WRITE_VREG(H264_DECODE_MODE,
			DECODE_MODE_MULTI_STREAMBASE);
	WRITE_VREG(H264_DECODE_SEQINFO,
		hw->seq_info2);
	WRITE_VREG(HEAD_PADDING_REG, 0);

	if (hw->init_flag == 0)
		WRITE_VREG(INIT_FLAG_REG, 0);
	else
		WRITE_VREG(INIT_FLAG_REG, 1);
}

int config_decode_buf(struct vdec_h264_hw_s *hw, struct StorablePicture *pic)
{
	int ret = 0;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct Slice *pSlice = &(p_H264_Dpb->mSlice);
	unsigned int colocate_adr_offset;
	unsigned int val;
	struct StorablePicture *last_pic = hw->last_dec_picture;

#ifdef ONE_COLOCATE_BUF_PER_DECODE_BUF
	int colocate_buf_index;
#endif
#define H264_BUFFER_INFO_INDEX    PMV3_X /* 0xc24 */
#define H264_BUFFER_INFO_DATA   PMV2_X  /* 0xc22 */
#define H264_CURRENT_POC_IDX_RESET LAST_SLICE_MV_ADDR /* 0xc30 */
#define H264_CURRENT_POC          LAST_MVY /* 0xc32 shared with conceal MV */

#define H264_CO_MB_WR_ADDR        VLD_C38 /* 0xc38 */
/* bit 31:30 -- L1[0] picture coding structure,
 *	00 - top field,	01 - bottom field,
 *	10 - frame, 11 - mbaff frame
 *   bit 29 - L1[0] top/bot for B field picture , 0 - top, 1 - bot
 *   bit 28:0 h264_co_mb_mem_rd_addr[31:3]
 *	-- only used for B Picture Direct mode [2:0] will set to 3'b000
 */
#define H264_CO_MB_RD_ADDR        VLD_C39 /* 0xc39 */

/* bit 15 -- flush co_mb_data to DDR -- W-Only
 *   bit 14 -- h264_co_mb_mem_wr_addr write Enable -- W-Only
 *   bit 13 -- h264_co_mb_info_wr_ptr write Enable -- W-Only
 *   bit 9 -- soft_reset -- W-Only
 *   bit 8 -- upgent
 *   bit 7:2 -- h264_co_mb_mem_wr_addr
 *   bit 1:0 -- h264_co_mb_info_wr_ptr
 */
#define H264_CO_MB_RW_CTL         VLD_C3D /* 0xc3d */
	unsigned long canvas_adr;
	unsigned int ref_reg_val;
	unsigned int one_ref_cfg = 0;
	int h264_buffer_info_data_write_count;
	int i, j;
	unsigned int colocate_wr_adr;
	unsigned int colocate_rd_adr;
	unsigned char use_direct_8x8;
	int canvas_pos;

	if (pic->buf_spec_num < 0 || pic->buf_spec_num >= BUFSPEC_POOL_SIZE) {
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
				"%s: error pic->buf_spec_num %d \n",
				__func__, pic->buf_spec_num);
		return -1;
	}

	canvas_pos = hw->buffer_spec[pic->buf_spec_num].canvas_pos;
	if (canvas_pos < 0) {
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
				"%s: error canvas_pos %d \n",
				__func__, canvas_pos);
		return -1;
	}

	WRITE_VREG(H264_CURRENT_POC_IDX_RESET, 0);
	WRITE_VREG(H264_CURRENT_POC, pic->frame_poc);
	WRITE_VREG(H264_CURRENT_POC, pic->top_poc);
	WRITE_VREG(H264_CURRENT_POC, pic->bottom_poc);

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"%s: pic_num is %d, poc is %d (%d, %d, %d), buf_spec_num %d canvas_pos %d\n",
		__func__, pic->pic_num, pic->poc, pic->frame_poc,
		pic->top_poc, pic->bottom_poc, pic->buf_spec_num,
		canvas_pos);
	print_pic_info(hw, "cur", pic, pSlice->slice_type);

#ifdef VDEC_DW
	if ((get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T7) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2)) {
		if (IS_VDEC_DW(hw) && pic->mb_aff_frame_flag)
			WRITE_VREG(MDEC_DOUBLEW_CFG0,
				(READ_VREG(MDEC_DOUBLEW_CFG0) & (~(1 << 30))));
	}
#endif
	WRITE_VREG(CURR_CANVAS_CTRL, canvas_pos << 24);
	canvas_adr = READ_VREG(CURR_CANVAS_CTRL) & 0xffffff;

	if (!hw->mmu_enable) {
		WRITE_VREG(REC_CANVAS_ADDR, canvas_adr);
		WRITE_VREG(DBKR_CANVAS_ADDR, canvas_adr);
		WRITE_VREG(DBKW_CANVAS_ADDR, canvas_adr);
#ifdef VDEC_DW
		if ((get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T7) ||
			(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2)) {
			WRITE_VREG(MDEC_DOUBLEW_CFG1,
				(hw->buffer_spec[canvas_pos].vdec_dw_y_canvas_index |
				(hw->buffer_spec[canvas_pos].vdec_dw_u_canvas_index << 8)));
		} else {
				h264_vdec_dw_cfg(hw, canvas_pos);
		}
#endif
	} else {
		if (hevc_sao_set_pic_buffer(hw, pic) != 0)
			return -1;
	}

	if (pic->mb_aff_frame_flag)
		hw->buffer_spec[pic->buf_spec_num].info0 = 0xf4c0;
	else if (pic->structure == TOP_FIELD)
		hw->buffer_spec[pic->buf_spec_num].info0 = 0xf400;
	else if (pic->structure == BOTTOM_FIELD)
		hw->buffer_spec[pic->buf_spec_num].info0 = 0xf440;
	else
		hw->buffer_spec[pic->buf_spec_num].info0 = 0xf480;

	if (pic->bottom_poc < pic->top_poc)
		hw->buffer_spec[pic->buf_spec_num].info0 |= 0x100;

	hw->buffer_spec[pic->buf_spec_num].info1 = pic->top_poc;
	hw->buffer_spec[pic->buf_spec_num].info2 = pic->bottom_poc;
	WRITE_VREG(H264_BUFFER_INFO_INDEX, 16);

	for (j = 0; j < hw->dpb.mDPB.size; j++) {
		int long_term_flag;
		i = get_buf_spec_by_canvas_pos(hw, j);
		if (i < 0)
			break;
		long_term_flag =
			get_long_term_flag_by_buf_spec_num(p_H264_Dpb, i);
		if (long_term_flag > 0) {
			if (long_term_flag & 0x1)
				hw->buffer_spec[i].info0 |= (1 << 4);
			else
				hw->buffer_spec[i].info0 &= ~(1 << 4);

			if (long_term_flag & 0x2)
				hw->buffer_spec[i].info0 |= (1 << 5);
			else
				hw->buffer_spec[i].info0 &= ~(1 << 5);
		}

		if (i == pic->buf_spec_num)
			WRITE_VREG(H264_BUFFER_INFO_DATA,
				hw->buffer_spec[i].info0 | 0xf);
		else
			WRITE_VREG(H264_BUFFER_INFO_DATA,
				hw->buffer_spec[i].info0);
		WRITE_VREG(H264_BUFFER_INFO_DATA, hw->buffer_spec[i].info1);
		WRITE_VREG(H264_BUFFER_INFO_DATA, hw->buffer_spec[i].info2);
	}

	/* config reference buffer */
	if (hw->mmu_enable) {
		hevc_mcr_config_mc_ref(hw);
		hevc_mcr_config_mcrcc(hw);
	}

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"list0 size %d\n", pSlice->listXsize[0]);
	WRITE_VREG(H264_BUFFER_INFO_INDEX, 0);
	ref_reg_val = 0;
	j = 0;
	h264_buffer_info_data_write_count = 0;

	//disable this read cache when frame width <= 256 (16MBs)
	//IQIDCT_CONTROL, bit[16] dcac_dma_read_cache_disable
	if (hw->src_w <= 256) {
		SET_VREG_MASK(IQIDCT_CONTROL,(1 << 16)); // Disable DDR_BYTE64_CACHE
		if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A))
			WRITE_VREG(DCAC_DDR_BYTE64_CTL,
			(READ_VREG(DCAC_DDR_BYTE64_CTL) & (~0xf)) | 0xa);
	}
	else {
		CLEAR_VREG_MASK(IQIDCT_CONTROL,(1 << 16));
		if ((get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A))
			WRITE_VREG(DCAC_DDR_BYTE64_CTL,
			(READ_VREG(DCAC_DDR_BYTE64_CTL) & (~0xf)));
	}

	if (last_pic)
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
			"last_pic->data_flag %x   slice_type %x last_pic->slice_type %x\n",
				last_pic->data_flag, pSlice->slice_type, last_pic->slice_type);
	if (!hw->i_only && !(hw->error_proc_policy & 0x2000) &&
		last_pic && (last_pic->data_flag & ERROR_FLAG)
		&& (!(last_pic->slice_type == B_SLICE))
		&& (!(pSlice->slice_type == I_SLICE))) {
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
			"no i/idr error mark\n");
		hw->data_flag |= ERROR_FLAG;
		pic->data_flag |= ERROR_FLAG;
	}

	if ((pSlice->slice_type == NUM_SLICE_TYPES) &&
		(pSlice->listXsize[0] == 0) &&
		(pSlice->listXsize[1] == 0)) {
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
			"err slice type 5\n");
		hw->data_flag |= ERROR_FLAG;
		pic->data_flag |= ERROR_FLAG;
	}

	for (i = 0; i < (unsigned int)(pSlice->listXsize[0]); i++) {
		/*ref list 0 */
		struct StorablePicture *ref = pSlice->listX[0][i];
		unsigned int cfg;
		/* bit[6:5] - frame/field info,
		 * 01 - top, 10 - bottom, 11 - frame
		 */
	#ifdef ERROR_CHECK
		if (ref == NULL) {
			hw->data_flag |= ERROR_FLAG;
			pic->data_flag  |= ERROR_FLAG;
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, " ref list0 NULL\n");
			return -1;
		}
		if ((ref->data_flag & ERROR_FLAG) && ref_frame_mark_flag[DECODE_ID(hw)]) {
			hw->data_flag |= ERROR_FLAG;
			pic->data_flag |= ERROR_FLAG;
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, " ref error mark1 \n");
		}

		if (ref->data_flag & NOOUTPUT_FLAG) {
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, "not use ref\n");
			continue;
		}

		if (hw->error_proc_policy & 0x80000) {
			if (ref_b_frame_error_max_count &&
				ref->slice_type == B_SLICE) {
				if (ref->data_flag & ERROR_FLAG)
					hw->b_frame_error_count++;
				else
					hw->b_frame_error_count = 0;
				if (hw->b_frame_error_count > ref_b_frame_error_max_count) {
					hw->b_frame_error_count = 0;
					dpb_print(hw, 0,
						"error %d B frame, reset dpb buffer\n",
						ref_b_frame_error_max_count);
					return -1;
				}
			}
		}

		if (ref->buf_spec_num < 0 || ref->buf_spec_num >= BUFSPEC_POOL_SIZE) {
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
					"%s: error ref->buf_spec_num %d \n",
					__func__, ref->buf_spec_num);
			if (fluster)
				continue;
			else
				return -1;
		}

		if (ref->data_flag & NULL_FLAG)
			hw->data_flag |= NULL_FLAG;
#endif
		canvas_pos = hw->buffer_spec[ref->buf_spec_num].canvas_pos;

		if (ref->structure == TOP_FIELD)
			cfg = 0x1;
		else if (ref->structure == BOTTOM_FIELD)
			cfg = 0x2;
		else /* FRAME */
			cfg = 0x3;

		one_ref_cfg = (canvas_pos & 0x1f) | (cfg << 5);
		ref_reg_val <<= 8;
		ref_reg_val |= one_ref_cfg;
		j++;

		if (j == 4) {
			dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
				"H264_BUFFER_INFO_DATA: %x\n", ref_reg_val);
			WRITE_VREG(H264_BUFFER_INFO_DATA, ref_reg_val);
			h264_buffer_info_data_write_count++;
			j = 0;
		}
		print_pic_info(hw, "list0",
			pSlice->listX[0][i], -1);
	}
	if (j != 0) {
		while (j != 4) {
			ref_reg_val <<= 8;
			ref_reg_val |= one_ref_cfg;
			j++;
		}
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"H264_BUFFER_INFO_DATA: %x\n",
					ref_reg_val);
		WRITE_VREG(H264_BUFFER_INFO_DATA, ref_reg_val);
		h264_buffer_info_data_write_count++;
	}
	ref_reg_val = (one_ref_cfg << 24) | (one_ref_cfg<<16) |
		(one_ref_cfg << 8) | one_ref_cfg;
	for (i = h264_buffer_info_data_write_count; i < 8; i++)
		WRITE_VREG(H264_BUFFER_INFO_DATA, ref_reg_val);

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"list1 size %d\n", pSlice->listXsize[1]);
	WRITE_VREG(H264_BUFFER_INFO_INDEX, 8);
	ref_reg_val = 0;
	j = 0;

	for (i = 0; i < (unsigned int)(pSlice->listXsize[1]); i++) {
		/* ref list 0 */
		struct StorablePicture *ref = pSlice->listX[1][i];
		unsigned int cfg;
		/* bit[6:5] - frame/field info,
		 * 01 - top, 10 - bottom, 11 - frame
		 */

#ifdef ERROR_CHECK
		if (ref == NULL) {
			hw->data_flag |= ERROR_FLAG;
			pic->data_flag  |= ERROR_FLAG;
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, " ref error list1 NULL\n");
			return -2;
		}
		if ((ref->data_flag & ERROR_FLAG) && (ref_frame_mark_flag[DECODE_ID(hw)])) {
			pic->data_flag  |= ERROR_FLAG;
			hw->data_flag |= ERROR_FLAG;
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, " ref error mark2\n");
		}

		if (ref->data_flag & NOOUTPUT_FLAG) {
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, "not use ref\n");
			continue;
		}

		if (ref->data_flag & NULL_FLAG)
			hw->data_flag |= NULL_FLAG;
#endif
		canvas_pos = hw->buffer_spec[ref->buf_spec_num].canvas_pos;
		if (ref->structure == TOP_FIELD)
			cfg = 0x1;
		else if (ref->structure == BOTTOM_FIELD)
			cfg = 0x2;
		else /* FRAME */
			cfg = 0x3;
		one_ref_cfg = (canvas_pos & 0x1f) | (cfg << 5);
		ref_reg_val <<= 8;
		ref_reg_val |= one_ref_cfg;
		j++;

		if (j == 4) {
			dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
				"H264_BUFFER_INFO_DATA: %x\n", ref_reg_val);
			WRITE_VREG(H264_BUFFER_INFO_DATA, ref_reg_val);
			j = 0;
		}
		print_pic_info(hw, "list1",
			pSlice->listX[1][i], -1);
	}
	if (j != 0) {
		while (j != 4) {
			ref_reg_val <<= 8;
			ref_reg_val |= one_ref_cfg;
			j++;
		}
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"H264_BUFFER_INFO_DATA: %x\n", ref_reg_val);
		WRITE_VREG(H264_BUFFER_INFO_DATA, ref_reg_val);
	}

	if ((!(hw->low_latency_mode && hw->enable_fence)) && (pic->data_flag & ERROR_FLAG) && !(hw->send_error_frame_flag)) {
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
			" data_flag is ERROR_FLAG return\n");
		return -1;
	}

	/* configure co-locate buffer */
	while ((READ_VREG(H264_CO_MB_RW_CTL) >> 11) & 0x1);
	if ((pSlice->mode_8x8_flags & 0x4) &&
		(pSlice->mode_8x8_flags & 0x2))
		use_direct_8x8 = 1;
	else
		use_direct_8x8 = 0;

#ifndef ONE_COLOCATE_BUF_PER_DECODE_BUF
	colocate_adr_offset = ((pic->structure == FRAME && pic->mb_aff_frame_flag == 0)
		 ? 1 : 2) * 96;
	if (use_direct_8x8)
		colocate_adr_offset >>= 2;

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"colocate buf size of each mb 0x%x first_mb_in_slice 0x%x colocate_adr_offset 0x%x\n",
		colocate_adr_offset, pSlice->first_mb_in_slice,
		colocate_adr_offset * pSlice->first_mb_in_slice);

	colocate_adr_offset *= pSlice->first_mb_in_slice;

	if ((pic->colocated_buf_index >= 0) &&
		(pic->colocated_buf_index < p_H264_Dpb->colocated_buf_count)) {
		colocate_wr_adr = p_H264_Dpb->colocated_mv_addr_start +
			((p_H264_Dpb->colocated_buf_size *
			pic->colocated_buf_index)
			>> (use_direct_8x8 ? 2 : 0));
		if ((colocate_adr_offset > p_H264_Dpb->colocated_buf_size) ||
			((colocate_wr_adr + p_H264_Dpb->colocated_buf_size) > p_H264_Dpb->colocated_mv_addr_end)) {
			dpb_print(hw, PRINT_FLAG_ERROR,
				"Error, colocate buf is not enough, index is %d\n",
			pic->colocated_buf_index);
			ret = -3;
		}
		val = colocate_wr_adr + colocate_adr_offset;
		WRITE_VREG(H264_CO_MB_WR_ADDR, val);
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"WRITE_VREG(H264_CO_MB_WR_ADDR) = %x, first_mb_in_slice %x pic_structure %x  colocate_adr_offset %x mode_8x8_flags %x colocated_buf_size %x\n",
			val, pSlice->first_mb_in_slice, pic->structure,
			colocate_adr_offset, pSlice->mode_8x8_flags,
			p_H264_Dpb->colocated_buf_size);
	} else {
		WRITE_VREG(H264_CO_MB_WR_ADDR, 0xffffffff);
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"WRITE_VREG(H264_CO_MB_WR_ADDR) = 0xffffffff\n");
	}
#else
	colocate_buf_index = hw->buffer_spec[pic->buf_spec_num].canvas_pos;
	colocate_adr_offset =
	((pic->structure == FRAME && pic->mb_aff_frame_flag == 0) ? 1 : 2) * 96;
	if (use_direct_8x8)
		colocate_adr_offset >>= 2;

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"colocate buf size of each mb 0x%x first_mb_in_slice 0x%x colocate_adr_offset 0x%x\n",
		colocate_adr_offset, pSlice->first_mb_in_slice,
		colocate_adr_offset * pSlice->first_mb_in_slice);

	colocate_adr_offset *= pSlice->first_mb_in_slice;

	colocate_wr_adr = p_H264_Dpb->colocated_mv_addr_start +
		((p_H264_Dpb->colocated_buf_size * colocate_buf_index) >>
			(use_direct_8x8 ? 2 : 0));

	if ((colocate_wr_adr + p_H264_Dpb->colocated_buf_size) >
		p_H264_Dpb->colocated_mv_addr_end) {
		dpb_print(hw, PRINT_FLAG_ERROR,
		"Error, colocate buf is not enough, col buf index is %d\n",
				colocate_buf_index);
		ret = -4;
	}
	val = colocate_wr_adr + colocate_adr_offset;
	WRITE_VREG(H264_CO_MB_WR_ADDR, val);
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"WRITE_VREG(H264_CO_MB_WR_ADDR) = %x, first_mb_in_slice %x pic_structure %x colocate_adr_offset %x mode_8x8_flags %x colocated_buf_size %x\n",
		val, pSlice->first_mb_in_slice, pic->structure,
		colocate_adr_offset, pSlice->mode_8x8_flags,
		p_H264_Dpb->colocated_buf_size);
#endif
	if (pSlice->listXsize[1] > 0) {
		struct StorablePicture *colocate_pic = pSlice->listX[1][0];
		/* H264_CO_MB_RD_ADDR[bit 31:30],
		 * original picture structure of L1[0],
		 * 00 - top field, 01 - bottom field,
		 * 10 - frame, 11 - mbaff frame
		 */
		int l10_structure, cur_structure;
		int cur_colocate_ref_type;
		/* H264_CO_MB_RD_ADDR[bit 29], top/bot for B field picture,
		 * 0 - top, 1 - bot
		 */
		unsigned int val;
		unsigned int colocate_rd_adr_offset;
		unsigned int mby_mbx;
		unsigned int mby, mbx;
		unsigned int mb_width = hw->src_w >> 4;
#ifdef ERROR_CHECK
		if (colocate_pic == NULL) {
			hw->data_flag |= ERROR_FLAG;
			pic->data_flag |= ERROR_FLAG;
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, " colocate error pic NULL\n");
			return -5;
		}
		if (colocate_pic->data_flag & ERROR_FLAG) {
			pic->data_flag |= ERROR_FLAG;
			hw->data_flag |= ERROR_FLAG;
			dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG, " colocare ref error mark\n");
			}
		if (colocate_pic->data_flag & NULL_FLAG)
			hw->data_flag |= NULL_FLAG;
#endif

		if (colocate_pic->mb_aff_frame_flag)
			l10_structure = 3;
		else {
			if (colocate_pic->coded_frame)
				l10_structure = 2;
			else
				l10_structure =	(colocate_pic->structure ==
					BOTTOM_FIELD) ?	1 : 0;
		}

		//ALLEGRO_FIX, ported from single mode ucode
		mby_mbx = READ_VREG(MBY_MBX);
		mby = pSlice->first_mb_in_slice / mb_width;
		mbx = pSlice->first_mb_in_slice % mb_width;
		if (pic->mb_aff_frame_flag)
			cur_structure = 3;
		else {
			if (pic->coded_frame)
				cur_structure = 2;
			else
				cur_structure = (pic->structure ==
					BOTTOM_FIELD) ? 1 : 0;
		}
		if (cur_structure < 2) {
			//current_field_structure
			if (l10_structure != 2) {
				colocate_rd_adr_offset = pSlice->first_mb_in_slice << 1;
			} else {
				// field_ref_from_frame co_mv_rd_addr :
				// mby*2*mb_width + mbx
				colocate_rd_adr_offset = (mby << 1) * mb_width + mbx;
			}

		} else {
			//current_frame_structure
			if (l10_structure < 2) {
				//calculate_co_mv_offset_frame_ref_field:
				// frame_ref_from_field co_mv_rd_addr :
				// (mby/2*mb_width+mbx)*2
				if (cur_structure == 3)
					colocate_rd_adr_offset = (mby * mb_width + mbx) << 1;
				else
					colocate_rd_adr_offset = ((mby >> 1) * mb_width + mbx) << 1;
			} else if (cur_structure == 2) {
				colocate_rd_adr_offset = pSlice->first_mb_in_slice;
			} else {
				//mbaff frame case1196
				colocate_rd_adr_offset = pSlice->first_mb_in_slice << 1;
			}

		}

		colocate_rd_adr_offset *= 96;
		if (use_direct_8x8)
			colocate_rd_adr_offset >>= 2;

		if (colocate_old_cal)
			colocate_rd_adr_offset = colocate_adr_offset;
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"first_mb_in_slice 0x%x 0x%x 0x%x (MBY_MBX reg 0x%x) use_direct_8x8 %d cur %d (mb_aff_frame_flag %d, coded_frame %d structure %d) col %d (mb_aff_frame_flag %d, coded_frame %d structure %d) offset 0x%x rdoffset 0x%x\n",
				pSlice->first_mb_in_slice, mby, mbx, mby_mbx, use_direct_8x8,
				cur_structure, pic->mb_aff_frame_flag, pic->coded_frame, pic->structure,
				l10_structure, colocate_pic->mb_aff_frame_flag, colocate_pic->coded_frame, colocate_pic->structure,
				colocate_adr_offset,
				colocate_rd_adr_offset);

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			" CUR TMP DEBUG : mb_aff_frame_flag : %d, structure : %d coded_frame %d\n",
			pic->mb_aff_frame_flag,
			pic->structure,
			pic->coded_frame);
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			" COL TMP DEBUG : mb_aff_frame_flag : %d, structure : %d coded_frame %d\n",
			colocate_pic->mb_aff_frame_flag,
				colocate_pic->structure,
				colocate_pic->coded_frame);
		if (pic->structure == FRAME  || pic->mb_aff_frame_flag) {
			cur_colocate_ref_type =
				(abs(pic->poc - colocate_pic->top_poc)
				< abs(pic->poc -
				colocate_pic->bottom_poc)) ? 0 : 1;
		} else
			cur_colocate_ref_type =
				(colocate_pic->structure
					== BOTTOM_FIELD) ? 1 : 0;

#ifndef ONE_COLOCATE_BUF_PER_DECODE_BUF
		if ((colocate_pic->colocated_buf_index >= 0) &&
			(colocate_pic->colocated_buf_index <
				p_H264_Dpb->colocated_buf_count)) {
			colocate_rd_adr = p_H264_Dpb->colocated_mv_addr_start +
				((p_H264_Dpb->colocated_buf_size *
				colocate_pic->colocated_buf_index)
				>> (use_direct_8x8 ? 2 : 0));
			if ((colocate_rd_adr + p_H264_Dpb->colocated_buf_size) >
				p_H264_Dpb->colocated_mv_addr_end) {
				dpb_print(hw,
					PRINT_FLAG_ERROR,
				"Error, colocate buf is not enough, index is %d\n",
					colocate_pic->colocated_buf_index);
				ret = -6;
			}
			/* bit 31:30 -- L1[0] picture coding structure,
			 * 00 - top field, 01 - bottom field,
			 * 10 - frame, 11 - mbaff frame
			 * bit 29 - L1[0] top/bot for B field picture,
			 * 0 - top, 1 - bot
			 * bit 28:0 h264_co_mb_mem_rd_addr[31:3]
			 * -- only used for B Picture Direct mode
			 * [2:0] will set to 3'b000
			 */
			val = ((colocate_rd_adr+colocate_rd_adr_offset) >> 3) |
				(l10_structure << 30) |
				(cur_colocate_ref_type << 29);
			WRITE_VREG(H264_CO_MB_RD_ADDR, val);
			dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
				"co idx %d, WRITE_VREG(H264_CO_MB_RD_ADDR) = %x, addr %x L1(0) pic_structure %d mbaff %d\n",
				colocate_pic->colocated_buf_index,
				val, colocate_rd_adr + colocate_rd_adr_offset,
				colocate_pic->structure,
				colocate_pic->mb_aff_frame_flag);
		} else {
			dpb_print(hw, PRINT_FLAG_ERROR,
				"Error, reference pic has no colocated buf\n");
			ret = -7;
		}
#else
		colocate_buf_index =
			hw->buffer_spec[colocate_pic->buf_spec_num].canvas_pos;
		colocate_rd_adr = p_H264_Dpb->colocated_mv_addr_start +
			((p_H264_Dpb->colocated_buf_size *
				colocate_buf_index)
				>> (use_direct_8x8 ? 2 : 0));
		if ((colocate_rd_adr + p_H264_Dpb->colocated_buf_size) >
			p_H264_Dpb->colocated_mv_addr_end) {
			dpb_print(hw, PRINT_FLAG_ERROR,
				"Error, colocate buf is not enough, col buf index is %d\n",
				colocate_buf_index);
			ret = -8;
		}
		/* bit 31:30 -- L1[0] picture coding structure,
		 * 00 - top field, 01 - bottom field,
		 * 10 - frame, 11 - mbaff frame
		 * bit 29 - L1[0] top/bot for B field picture,
		 * 0 - top, 1 - bot
		 * bit 28:0 h264_co_mb_mem_rd_addr[31:3]
		 * -- only used for B Picture Direct mode
		 * [2:0] will set to 3'b000
		 */
		val = ((colocate_rd_adr+colocate_rd_adr_offset)>>3) |
			(l10_structure << 30) | (cur_colocate_ref_type << 29);
		WRITE_VREG(H264_CO_MB_RD_ADDR, val);
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"WRITE_VREG(H264_CO_MB_RD_ADDR) = %x, L1(0) pic_structure %d mbaff %d\n",
			val, colocate_pic->structure,
			colocate_pic->mb_aff_frame_flag);
#endif
	}
	return ret;
}

static int vh264_vf_states(struct vframe_states *states, void *op_arg)
{
	unsigned long flags;
	struct vdec_s *vdec = op_arg;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;

	spin_lock_irqsave(&hw->lock, flags);

	states->vf_pool_size = VF_POOL_SIZE;
	states->buf_free_num = kfifo_len(&hw->newframe_q);
	states->buf_avail_num = kfifo_len(&hw->display_q);

	spin_unlock_irqrestore(&hw->lock, flags);

	return 0;
}

static struct vframe_s *vh264_vf_peek(void *op_arg)
{
	struct vframe_s *vf[2] = {0, 0};
	struct vdec_s *vdec = op_arg;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;

	if (!hw)
		return NULL;

	if (force_disp_bufspec_num & 0x100) {
		if (force_disp_bufspec_num & 0x200)
			return NULL;
		return &hw->vframe_dummy;
	}

	if (kfifo_out_peek(&hw->display_q, (void *)&vf, 2)) {
		if (vf[1]) {
			vf[0]->next_vf_pts_valid = true;
			vf[0]->next_vf_pts = vf[1]->pts;
		} else
			vf[0]->next_vf_pts_valid = false;
		return vf[0];
	}

	return NULL;
}

static struct vframe_s *vh264_vf_get(void *op_arg)
{
	struct vframe_s *vf;
	struct vdec_s *vdec = op_arg;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx * v4l2_ctx = (struct aml_vcodec_ctx *)hw->v4l2_ctx;
	ulong nv_order = VIDTYPE_VIU_NV21;
	int dw_mode = get_double_write_mode(hw);

	if (!hw)
		return NULL;

	/* swap uv */
	if ((v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12) ||
		(v4l2_ctx->cap_pix_fmt == V4L2_PIX_FMT_NV12M))
		nv_order = VIDTYPE_VIU_NV12;

	if (force_disp_bufspec_num & 0x100) {
		int buffer_index = force_disp_bufspec_num & 0xff;
		if (force_disp_bufspec_num & 0x200)
			return NULL;

		vf = &hw->vframe_dummy;
		vf->duration_pulldown = 0;
		vf->pts = 0;
		vf->pts_us64 = 0;
		set_frame_info(hw, vf, buffer_index);
		vf->flag = 0;
		if (hw->mmu_enable) {
			if (dw_mode & 0x10) {
				/* double write only */
				vf->compBodyAddr = 0;
				vf->compHeadAddr = 0;
			} else {
				/*head adr*/
				vf->compHeadAddr =
				hw->buffer_spec[buffer_index].alloc_header_addr;
				/*body adr*/
				vf->compBodyAddr = 0;
				vf->canvas0Addr = vf->canvas1Addr = 0;
			}

			vf->type = VIDTYPE_SCATTER;

			if (dw_mode) {
				vf->type |= VIDTYPE_PROGRESSIVE
					| VIDTYPE_VIU_FIELD;
				vf->type |= nv_order;
				if (dw_mode == 3)
					vf->type |= VIDTYPE_COMPRESS;

				vf->canvas0Addr = vf->canvas1Addr = -1;
				vf->plane_num = 2;
				vf->canvas0_config[0] =
					hw->buffer_spec[buffer_index].
						canvas_config[0];
				vf->canvas0_config[1] =
					hw->buffer_spec[buffer_index].
						canvas_config[1];

				vf->canvas1_config[0] =
					hw->buffer_spec[buffer_index].
						canvas_config[0];
				vf->canvas1_config[1] =
					hw->buffer_spec[buffer_index].
						canvas_config[1];
			} else {
				vf->type |=
					VIDTYPE_COMPRESS | VIDTYPE_VIU_FIELD;
				vf->canvas0Addr = vf->canvas1Addr = 0;
			}
			vf->bitdepth =
				BITDEPTH_Y8 | BITDEPTH_U8 | BITDEPTH_V8;

			vf->compWidth = hw->src_w;
			vf->compHeight = hw->src_h;

			if (dw_mode) {
				vf->width = hw->frame_width /
					get_double_write_ratio(dw_mode);
				vf->height = hw->frame_height /
					get_double_write_ratio(dw_mode);
			}
		} else {
			vf->type = VIDTYPE_PROGRESSIVE | VIDTYPE_VIU_FIELD |
				nv_order;
			vf->canvas0Addr = vf->canvas1Addr =
			spec2canvas(&hw->buffer_spec[buffer_index]);
		}

		force_disp_bufspec_num |= 0x200;
		return vf;
	}

	if ((!v4l2_ctx->avbcd_work_mode && kfifo_get(&hw->display_q, &vf)) ||
		(v4l2_ctx->avbcd_work_mode && kfifo_get(&hw->avbc_display_q, &vf))) {
		int time = jiffies;
		unsigned int frame_interval =
			1000*(time - hw->last_frame_time)/HZ;
		struct vframe_s *next_vf = NULL;
		ATRACE_COUNTER(hw->trace.disp_q_name, kfifo_len(&hw->display_q));
		if (dpb_is_debug(DECODE_ID(hw),
			PRINT_FLAG_VDEC_DETAIL)) {
			struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
			int frame_index = FRAME_INDEX(vf->index);
			if (frame_index < 0 ||
					frame_index >= DPB_SIZE_MAX) {
				dpb_print(hw, 0,
						"%s vf %px index 0x%x error\n",
						__func__, vf, vf->index);
			} else {
				dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"%s buf_spec_num %d vf %px poc %d dur %d pts %d interval %dms, ts: %lld\n",
				__func__, BUFSPEC_INDEX(vf->index), vf,
				p_H264_Dpb->mFrameStore[frame_index].poc,
				vf->duration, vf->pts, frame_interval, vf->timestamp);
			}
		}
		if (hw->last_frame_time > 0) {
			if (frame_interval >
				max_get_frame_interval[DECODE_ID(hw)])
				max_get_frame_interval[DECODE_ID(hw)]
				= frame_interval;
		}
		hw->last_frame_time = time;
		if (!v4l2_ctx->enable_di_post) {
			vf->index_disp = atomic_read(&hw->vf_get_count);
			vf->frame_index = atomic_read(&hw->vf_get_count);
		} else {
			v4l2_ctx->bm.get_bm_frm_cnt(&v4l2_ctx->bm, vf);
			v4l2_ctx->bm.frm_cnt++;
		}
		atomic_add(1, &hw->vf_get_count);
		if (kfifo_peek(&hw->display_q, &next_vf) && next_vf) {
			vf->next_vf_pts_valid = true;
			vf->next_vf_pts = next_vf->pts;
		} else
			vf->next_vf_pts_valid = false;

		if (!v4l2_ctx->avbcd_work_mode)
			kfifo_put(&hw->newframe_q, (const struct vframe_s *)vf);
		ATRACE_COUNTER(hw->trace.new_q_name, kfifo_len(&hw->newframe_q));

		return vf;
	}

	return NULL;
}

static void h264_recycle_dec_resource(void *priv,
						struct aml_buf *aml_buf)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)priv;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vframe_s *vf = &aml_buf->vframe;
	int buf_spec_num;
	int frame_index;

	ctx->aux_infos.unbind_sei_buffer(ctx, &aml_buf->sei_buf,
			&aml_buf->sei_size, aml_buf->sei_buf_idx);

	if (hw->enable_fence && vf->fence) {
		int ret, i, fence_ref;

		mutex_lock(&hw->fence_mutex);
		ret = dma_fence_get_status(vf->fence);
		fence_ref = kref_read(&vf->fence->refcount);
		if ((ret == 0) ||
			(ret == 1 && fence_ref == 2)) {
			for (i = 0; i < VF_POOL_SIZE; i++) {
				if (hw->fence_vf_s.fence_vf[i] == NULL) {
					hw->fence_vf_s.fence_vf[i] = vf;
					hw->fence_vf_s.used_size++;

					dpb_print(hw, 0,
						"%s enable_fence, fence_vf[%d]:%p, fence_vf[%d]->fence:%p, used_size:%d, aml_buf_get_ref\n",
						__func__, i, hw->fence_vf_s.fence_vf[i], i, hw->fence_vf_s.fence_vf[i]->fence, hw->fence_vf_s.used_size);

					aml_buf_get_ref(&ctx->bm, aml_buf);

					mutex_unlock(&hw->fence_mutex);
					return;
				}
			}
		}
		mutex_unlock(&hw->fence_mutex);
	}

	buf_spec_num = BUFSPEC_INDEX(vf->index);
	if (hw->enable_fence)
		frame_index = hw->buffer_spec[buf_spec_num].fs_idx;
	else
		frame_index = FRAME_INDEX(vf->index);

	if (frame_index < 0 ||
		frame_index >= DPB_SIZE_MAX ||
		buf_spec_num < 0 ||
		buf_spec_num >= BUFSPEC_POOL_SIZE) {
		dpb_print(hw, 0,
			"%s vf index 0x%x error\n",
			__func__, vf->index);
		return;
	}

	if (hw->enable_fence && vf->fence) {
		vdec_fence_put(vf->fence);
		vf->fence = NULL;
	}

	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s buf_spec_num: %d dma addr:0x%lx fb idx: %d\n",
		__func__, buf_spec_num,
		hw->buffer_spec[buf_spec_num].buf_adr, aml_buf->index);

	return;
}

static void vh264_vf_put(struct vframe_s *vf, void *op_arg)
{
	struct vdec_s *vdec = op_arg;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct aml_buf *aml_buf;
	int buf_spec_num;
	int frame_index;

	if (vf == (&hw->vframe_dummy))
		return;

	if (!vf)
		return;

	if (vf->index == -1) {
		dpb_print(hw, 0,
			"Warning: %s vf %p invalid index\n",
			__func__, vf);
		return;
	}

	aml_buf = (struct aml_buf *)vf->v4l_mem_handle;

	if (input_frame_based(vdec)) {
		ctx->current_timestamp = vf->timestamp;
		vdec_v4l_post_error_frame_event(ctx);
	}

	if (!ctx->avbcd_work_mode) {
		aml_buf_put_ref(&ctx->bm, aml_buf);
		h264_recycle_dec_resource(hw, aml_buf);
	} else {
		if (hw->enable_fence && vf->fence) {
			int ret, i;

			mutex_lock(&hw->fence_mutex);
			ret = dma_fence_get_status(vf->fence);
			if (ret == 0) {
				for (i = 0; i < VF_POOL_SIZE; i++) {
					if (hw->fence_vf_s.fence_vf[i] == NULL) {
						hw->fence_vf_s.fence_vf[i] = vf;
						hw->fence_vf_s.used_size++;
						mutex_unlock(&hw->fence_mutex);
						return;
					}
				}
			}
			mutex_unlock(&hw->fence_mutex);
		}

		buf_spec_num = BUFSPEC_INDEX(vf->index);
		if (hw->enable_fence)
			frame_index = hw->buffer_spec[buf_spec_num].fs_idx;
		else
			frame_index = FRAME_INDEX(vf->index);

		if (frame_index < 0 ||
			frame_index >= DPB_SIZE_MAX ||
			buf_spec_num < 0 ||
			buf_spec_num >= BUFSPEC_POOL_SIZE) {
			dpb_print(hw, 0,
				"%s vf index 0x%x error\n",
				__func__, vf->index);
			return;
		}
			/*get_buf_spec_idx_by_canvas_config(hw,
				&vf->canvas0_config[0]);*/

		if (hw->enable_fence && vf->fence) {
			vdec_fence_put(vf->fence);
			vf->fence = NULL;
		}

		mutex_lock(&hw->bufspec_lock);
		if (hw->buffer_spec[buf_spec_num].used == 2) {
			struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s %p to fs[%d], poc %d buf_spec_num %d used %d vf_ref %d\n",
			__func__, vf, frame_index,
			p_H264_Dpb->mFrameStore[frame_index].poc,
			buf_spec_num,
			hw->buffer_spec[buf_spec_num].used,
			hw->buffer_spec[buf_spec_num].vf_ref);
			hw->buffer_spec[buf_spec_num].vf_ref--;
			if (hw->buffer_spec[buf_spec_num].vf_ref <= 0)
				set_frame_output_flag(&hw->dpb, frame_index);
		} else {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s %p isolated vf, buf_spec_num %d used %d vf_ref %d\n",
			__func__, vf, buf_spec_num,
			hw->buffer_spec[buf_spec_num].used,
			hw->buffer_spec[buf_spec_num].vf_ref);
			hw->buffer_spec[buf_spec_num].vf_ref--;
			if (hw->buffer_spec[buf_spec_num].vf_ref <= 0) {
				if (hw->buffer_spec[buf_spec_num].used == 3)
					hw->buffer_spec[buf_spec_num].used = 4;
				else if (hw->buffer_spec[buf_spec_num].used == 5)
					hw->buffer_spec[buf_spec_num].used = 0;
			}
			if (dpb_is_debug(DECODE_ID(hw),
				PRINT_FLAG_DUMP_BUFSPEC))
				dump_bufspec(hw, __func__);

		}

		atomic_add(1, &hw->vf_put_count);
		kfifo_put(&hw->newframe_q, (const struct vframe_s *)vf);

		mutex_unlock(&hw->bufspec_lock);
	}
	vdec_up(vdec);
	return;
}

struct mutex *vh264_get_bufspec_lock(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	if (hw)
		return (&hw->bufspec_lock);
	else
		return NULL;
}

static int vh264_event_cb(int type, void *data, void *op_arg)
{
	unsigned long flags;
	struct vdec_s *vdec = op_arg;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;

	if (type & VFRAME_EVENT_RECEIVER_GET_AUX_DATA) {
		struct provider_aux_req_s *req =
			(struct provider_aux_req_s *)data;
		int buf_spec_num;

		if (!req->vf) {
			req->aux_size = atomic_read(&hw->vf_put_count);
			return 0;
		}
		buf_spec_num = BUFSPEC_INDEX(req->vf->index);
		spin_lock_irqsave(&hw->lock, flags);
		req->aux_buf = NULL;
		req->aux_size = 0;
		if (buf_spec_num >= 0 &&
			buf_spec_num < BUFSPEC_POOL_SIZE &&
			is_buf_spec_in_disp_q(hw, buf_spec_num)
			) {
			req->aux_buf =
				hw->buffer_spec[buf_spec_num].aux_data_buf;
			req->aux_size =
				hw->buffer_spec[buf_spec_num].aux_data_size;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			req->dv_enhance_exist =
				hw->buffer_spec[buf_spec_num].dv_enhance_exist;
#else
			req->dv_enhance_exist = 0;
#endif
		}
		spin_unlock_irqrestore(&hw->lock, flags);

		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s(type 0x%x vf buf_spec_num 0x%x)=>size 0x%x\n",
			__func__, type, buf_spec_num, req->aux_size);
	} else if (type & VFRAME_EVENT_RECEIVER_REQ_STATE) {
		struct provider_state_req_s *req =
			(struct provider_state_req_s *)data;
		if (req->req_type == REQ_STATE_SECURE)
			req->req_result[0] = vdec_secure(vdec);
		else
			req->req_result[0] = 0xffffffff;
	}

	return 0;
}

static void set_frame_info(struct vdec_h264_hw_s *hw, struct vframe_s *vf,
				u32 index)
{
	int endian_tmp;
	struct canvas_config_s *p_canvas_config;
	u32 ar_tmp;
	int force_rate = input_frame_based(hw_to_vdec(hw)) ?
		force_rate_framebase : force_rate_streambase;
	dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"%s (%d,%d) dur %d, vf %p, index %d\n", __func__,
		hw->frame_width, hw->frame_height, hw->frame_dur, vf, index);

	/* signal_type */
	if (hw->video_signal_from_vui & VIDEO_SIGNAL_TYPE_AVAILABLE_MASK) {
		struct aml_vdec_hdr_infos hdr;
		struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

		vf->signal_type = hw->video_signal_from_vui;
		vf->ext_signal_type = 0;
		memset(&hdr, 0, sizeof(hdr));
		hdr.signal_type = hw->video_signal_from_vui;
		vdec_v4l_set_hdr_infos(ctx, &hdr);

		if (hw->sei_present_flag & SEI_HDR_FMM_MASK) {
			u32 data;
			data = vf->ext_signal_type;
			data = data & 0xFFFFFFFE;
			data = data | (1<<0);
			vf->ext_signal_type = data;
		}

		if (hw->sei_present_flag & SEI_HDR_IMAX_MASK) {
			u32 data;
			data = vf->ext_signal_type;
			data = data & 0xFFFFFFF7;
			data = data | (1<<3);
			vf->ext_signal_type = data;
		}
	} else {
		vf->signal_type = 0;
		vf->ext_signal_type = 0;
	}
	hw->video_signal_type = vf->signal_type;

	vf->width = hw->frame_width;
	vf->height = hw->frame_height;
	if (force_rate) {
		if (force_rate == -1)
			vf->duration = 0;
		else
			vf->duration = 96000/force_rate;
	} else {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
		int vf_dur = ctx->duration;

		vf->duration = vf_dur ? vf_dur : hw->frame_dur;
	}

	if (hw->last_dur != hw->frame_dur) {
		dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
			"decoder duration change old: %d new: %d\n", hw->last_dur, hw->frame_dur);
		hw->last_dur = hw->frame_dur;
		v4l_vmh264_collect_stream_info(hw_to_vdec(hw), hw, NULL);
	}

	if (hw->h264_ar == 0x3ff)
		ar_tmp = div_u64((256ULL * hw->frame_height * hw->height_aspect_ratio),
				(hw->frame_width * hw->width_aspect_ratio));
	else
		ar_tmp = hw->h264_ar;

	dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"ar_tmp %x hw->h264_ar: %x\n", ar_tmp, hw->h264_ar);

	vf->ratio_control =
		(min_t(u32,
			ar_tmp,
			DISP_RATIO_ASPECT_RATIO_MAX)) <<
		DISP_RATIO_ASPECT_RATIO_BIT;

	if (hw->overscan_info_present_flag &&
		!hw->overscan_appropriate_flag)
		vf->ratio_control |= DISP_RATIO_DISABLE_OVERSCAN;

	vf->orientation = hw->vh264_rotation;

	vf->sidebind_type = hw->sidebind_type;
	vf->sidebind_channel_id = hw->sidebind_channel_id;

	if (hw->mmu_enable)
		return;

	vf->canvas0Addr = vf->canvas1Addr = -1;
#ifdef NV21
	vf->plane_num = 2;
#else
	vf->plane_num = 3;
#endif

	if (IS_VDEC_DW(hw)) {
		if (IS_VDEC_DW(hw) == 1)
			vf->width = hw->frame_width / 2;
		else
			vf->width = (hw->frame_width / IS_VDEC_DW(hw));
		vf->height = (hw->frame_height / IS_VDEC_DW(hw));
		p_canvas_config = &hw->buffer_spec[index].vdec_dw_canvas_config[0];
	} else
		p_canvas_config = &hw->buffer_spec[index].canvas_config[0];

	vf->canvas0_config[0] = p_canvas_config[0];
	vf->canvas0_config[1] = p_canvas_config[1];
	vf->canvas1_config[0] = p_canvas_config[0];
	vf->canvas1_config[1] = p_canvas_config[1];
#ifndef NV21
	vf->canvas0_config[2] = p_canvas_config[2];
	vf->canvas1_config[2] = p_canvas_config[2];
#endif
	if (is_cpu_t7()) {
		endian_tmp = (hw->canvas_mode == CANVAS_BLKMODE_LINEAR) ? 7 : 0;
	} else {
		endian_tmp = (hw->canvas_mode == CANVAS_BLKMODE_LINEAR) ? 0 : 7;
	}
	vf->canvas0_config[0].endian = endian_tmp;
	vf->canvas0_config[1].endian = endian_tmp;
	vf->canvas1_config[0].endian = endian_tmp;
	vf->canvas1_config[1].endian = endian_tmp;
#ifndef NV21
	vf->canvas0_config[2].endian = endian_tmp;
	vf->canvas1_config[2].endian = endian_tmp;
#endif
	vf->codec_vfmt = VFORMAT_H264;
}

static void get_picture_qos_info(struct StorablePicture *picture)
{
	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_G12A) {
		unsigned char a[3];
		unsigned char i, j, t;
		unsigned long  data;

		get_random_bytes(&data, sizeof(unsigned long));
		if (picture->slice_type == I_SLICE)
			data = 0;
		/*
		 * The variable data is initialised in get_random_bytes
		 */
		/* coverity[uninit_use] */
		a[0] = data & 0xff;
		a[1] = (data >> 8) & 0xff;
		a[2] = (data >> 16) & 0xff;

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
		picture->max_mv = a[2];
		picture->avg_mv = a[1];
		picture->min_mv = a[0];

		get_random_bytes(&data, sizeof(unsigned long));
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
		picture->max_qp = a[2];
		picture->avg_qp = a[1];
		picture->min_qp = a[0];

		get_random_bytes(&data, sizeof(unsigned long));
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
		picture->max_skip = a[2];
		picture->avg_skip = a[1];
		picture->min_skip = a[0];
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

#ifdef DEBUG_QOS
		int pic_number = picture->poc;
#endif

		picture->max_mv = 0;
		picture->avg_mv = 0;
		picture->min_mv = 0;

		picture->max_skip = 0;
		picture->avg_skip = 0;
		picture->min_skip = 0;

		picture->max_qp = 0;
		picture->avg_qp = 0;
		picture->min_qp = 0;

		/* set rd_idx to 0 */
	    WRITE_VREG(VDEC_PIC_QUALITY_CTRL, 0);
	    blk88_y_count = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    if (blk88_y_count == 0) {
#ifdef DEBUG_QOS
			pr_info(" [Picture %d Quality] NO Data yet.\n",
				pic_number);
#endif
			/* reset all counts */
			WRITE_VREG(VDEC_PIC_QUALITY_CTRL, (1<<8));
			return;
	    }
		/* qp_y_sum */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] Y QP AVG : %d (%d/%d)\n",
			pic_number, rdata32/blk88_y_count,
			rdata32, blk88_y_count);
#endif
		picture->avg_qp = rdata32/blk88_y_count;
		/* intra_y_count */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] Y intra rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_y_count, '%', rdata32);
#endif
		/* skipped_y_count */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] Y skipped rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_y_count, '%', rdata32);
#endif
		picture->avg_skip = rdata32*100/blk88_y_count;
		/* coeff_non_zero_y_count */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] Y ZERO_Coeff rate : %d%c (%d)\n",
			pic_number, (100 - rdata32*100/(blk88_y_count*1)),
			'%', rdata32);
#endif
		/* blk66_c_count */
	    blk88_c_count = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    if (blk88_c_count == 0) {
#ifdef DEBUG_QOS
			pr_info(" [Picture %d Quality] NO Data yet.\n", pic_number);
#endif
			/* reset all counts */
			WRITE_VREG(VDEC_PIC_QUALITY_CTRL, (1<<8));
			return;
	    }
		/* qp_c_sum */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] C QP AVG : %d (%d/%d)\n",
			pic_number, rdata32/blk88_c_count,
			rdata32, blk88_c_count);
#endif
		/* intra_c_count */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] C intra rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_c_count, '%', rdata32);
#endif
		/* skipped_cu_c_count */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] C skipped rate : %d%c (%d)\n",
			pic_number, rdata32*100/blk88_c_count, '%', rdata32);
#endif
		/* coeff_non_zero_c_count */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] C ZERO_Coeff rate : %d%c (%d)\n",
			pic_number, (100 - rdata32*100/(blk88_c_count*1)),
			'%', rdata32);
#endif

		/* 1'h0, qp_c_max[6:0], 1'h0, qp_c_min[6:0],
		1'h0, qp_y_max[6:0], 1'h0, qp_y_min[6:0] */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] Y QP min : %d\n",
			pic_number, (rdata32>>0)&0xff);
#endif
		picture->min_qp = (rdata32>>0)&0xff;

#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] Y QP max : %d\n",
			pic_number, (rdata32>>8)&0xff);
#endif
		picture->max_qp = (rdata32>>8)&0xff;

#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] C QP min : %d\n",
			pic_number, (rdata32>>16)&0xff);
	    pr_info(" [Picture %d Quality] C QP max : %d\n",
			pic_number, (rdata32>>24)&0xff);
#endif

		/* blk22_mv_count */
	    blk22_mv_count = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    if (blk22_mv_count == 0) {
#ifdef DEBUG_QOS
			pr_info(" [Picture %d Quality] NO MV Data yet.\n",
				pic_number);
#endif
			/* reset all counts */
			WRITE_VREG(VDEC_PIC_QUALITY_CTRL, (1<<8));
			return;
	    }
		/* mvy_L1_count[39:32], mvx_L1_count[39:32],
		mvy_L0_count[39:32], mvx_L0_count[39:32] */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    /* should all be 0x00 or 0xff */
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] MV AVG High Bits: 0x%X\n",
			pic_number, rdata32);
#endif
	    mvx_L0_hi = ((rdata32>>0)&0xff);
	    mvy_L0_hi = ((rdata32>>8)&0xff);
	    mvx_L1_hi = ((rdata32>>16)&0xff);
	    mvy_L1_hi = ((rdata32>>24)&0xff);

		/* mvx_L0_count[31:0] */
	    rdata32_l = READ_VREG(VDEC_PIC_QUALITY_DATA);
		temp_value = mvx_L0_hi;
		temp_value = (temp_value << 32) | rdata32_l;

		if (mvx_L0_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;
		value = div_s64(value, blk22_mv_count);
#ifdef DEBUG_QOS
		pr_info(" [Picture %d Quality] MVX_L0 AVG : %d (%lld/%d)\n",
			pic_number, (int)(value),
			value, blk22_mv_count);
#endif
		picture->avg_mv = value;

		/* mvy_L0_count[31:0] */
	    rdata32_l = READ_VREG(VDEC_PIC_QUALITY_DATA);
		temp_value = mvy_L0_hi;
		temp_value = (temp_value << 32) | rdata32_l;

		if (mvy_L0_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] MVY_L0 AVG : %d (%lld/%d)\n",
			pic_number, rdata32_l/blk22_mv_count,
			value, blk22_mv_count);
#endif

		/* mvx_L1_count[31:0] */
	    rdata32_l = READ_VREG(VDEC_PIC_QUALITY_DATA);
		temp_value = mvx_L1_hi;
		temp_value = (temp_value << 32) | rdata32_l;
		if (mvx_L1_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] MVX_L1 AVG : %d (%lld/%d)\n",
			pic_number, rdata32_l/blk22_mv_count,
			value, blk22_mv_count);
#endif

		/* mvy_L1_count[31:0] */
	    rdata32_l = READ_VREG(VDEC_PIC_QUALITY_DATA);
		temp_value = mvy_L1_hi;
		temp_value = (temp_value << 32) | rdata32_l;
		if (mvy_L1_hi & 0x80)
			value = 0xFFFFFFF000000000 | temp_value;
		else
			value = temp_value;
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] MVY_L1 AVG : %d (%lld/%d)\n",
			pic_number, rdata32_l/blk22_mv_count,
			value, blk22_mv_count);
#endif

		/* {mvx_L0_max, mvx_L0_min} // format : {sign, abs[14:0]}  */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    mv_hi = (rdata32>>16)&0xffff;
	    if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] MVX_L0 MAX : %d\n",
			pic_number, mv_hi);
#endif
		picture->max_mv = mv_hi;

	    mv_lo = (rdata32>>0)&0xffff;
	    if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] MVX_L0 MIN : %d\n",
			pic_number, mv_lo);
#endif
		picture->min_mv = mv_lo;

#ifdef DEBUG_QOS
		/* {mvy_L0_max, mvy_L0_min} */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    mv_hi = (rdata32>>16)&0xffff;
	    if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;
	    pr_info(" [Picture %d Quality] MVY_L0 MAX : %d\n",
			pic_number, mv_hi);


	    mv_lo = (rdata32>>0)&0xffff;
	    if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

	    pr_info(" [Picture %d Quality] MVY_L0 MIN : %d\n",
			pic_number, mv_lo);


		/* {mvx_L1_max, mvx_L1_min} */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    mv_hi = (rdata32>>16)&0xffff;
	    if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;

	    pr_info(" [Picture %d Quality] MVX_L1 MAX : %d\n",
			pic_number, mv_hi);

	    mv_lo = (rdata32>>0)&0xffff;
	    if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

	    pr_info(" [Picture %d Quality] MVX_L1 MIN : %d\n",
			pic_number, mv_lo);

		/* {mvy_L1_max, mvy_L1_min} */
	    rdata32 = READ_VREG(VDEC_PIC_QUALITY_DATA);
	    mv_hi = (rdata32>>16)&0xffff;
	    if (mv_hi & 0x8000)
			mv_hi = 0x8000 - mv_hi;

	    pr_info(" [Picture %d Quality] MVY_L1 MAX : %d\n",
			pic_number, mv_hi);

	    mv_lo = (rdata32>>0)&0xffff;
	    if (mv_lo & 0x8000)
			mv_lo = 0x8000 - mv_lo;

	    pr_info(" [Picture %d Quality] MVY_L1 MIN : %d\n",
			pic_number, mv_lo);
#endif
		rdata32 = READ_VREG(VDEC_PIC_QUALITY_CTRL);
#ifdef DEBUG_QOS
	    pr_info(" [Picture %d Quality] After Read : VDEC_PIC_QUALITY_CTRL : 0x%x\n",
			pic_number, rdata32);
#endif
		/* reset all counts */
	    WRITE_VREG(VDEC_PIC_QUALITY_CTRL, (1<<8));
	}
}

static int get_dec_dpb_size(struct vdec_h264_hw_s *hw, int mb_width,
		int mb_height, int level_idc, int max_reference_size)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int pic_size = mb_width * mb_height * 384;
	int size = 0, size_vui;
	PR_INIT(256);

	switch (level_idc) {
	case 9:
		size = 152064;
		break;
	case 10:
		size = 152064;
		break;
	case 11:
		size = 345600;
		break;
	case 12:
		size = 912384;
		break;
	case 13:
		size = 912384;
		break;
	case 20:
		size = 912384;
		break;
	case 21:
		size = 1824768;
		break;
	case 22:
		size = 3110400;
		break;
	case 30:
		size = 3110400;
		break;
	case 31:
		size = 6912000;
		break;
	case 32:
		size = 7864320;
		break;
	case 40:
		size = 12582912;
		break;
	case 41:
		size = 12582912;
		break;
	case 42:
		size = 13369344;
		break;
	case 50:
		size = 42393600;
		break;
	case 51:
	case 52:
	default:
		size = 70778880;
		break;
	}

	size /= pic_size;
	size = imin(size, 16);
	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"level_idc = %d pic_size = %d size = %d\n", level_idc, pic_size, size);
	if (p_H264_Dpb->bitstream_restriction_flag) {
		if ((int)p_H264_Dpb->max_dec_frame_buffering > size) {
			PR_FILL("%d: max_dec_frame_buffering larger than MaxDpbSize.\n", DECODE_ID(hw));
		}
		size_vui = imax (1, p_H264_Dpb->max_dec_frame_buffering);
		if (size_vui < size) {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS, "Warning: max_dec_frame_buffering(%d) is less than DPB size(%d) calculated from Profile and Level.\n",
				size_vui, size);
		}
		if (p_H264_Dpb->num_reorder_frames > p_H264_Dpb->max_dec_frame_buffering) {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"num_reorder_frames:%d >max_dec_frame_buffering %d, set dpb_size to level_calc_based_size:%d\n",
				p_H264_Dpb->num_reorder_frames,  p_H264_Dpb->max_dec_frame_buffering, size);
			size_vui = size;
		}
		size = size_vui;
	} else {
		if (size < max_reference_size) {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"Warning: DPB size(%d) is less than max_reference_size(%d), so correct DPB size as max_reference_size\n", size, max_reference_size);
			size = max_reference_size;
		}
	}

	size += 1;	/* need one more buffer */
	if (!save_buffer)
		size += 1;

	if (!hw->discard_dv_data)  {
		size += 1;
		PR_FILL("%d: dv stream need one more buffer.\n", DECODE_ID(hw));
	}

	if (hw->dpb.dec_dpb_size != size)
		if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_VDEC_STATUS))
			PR_INFO(DECODE_ID(hw));

	return size;
}

static int get_dec_dpb_size_active(struct vdec_h264_hw_s *hw, u32 param1, u32 param4)
{
	int mb_width, mb_total;
	int mb_height = 0;
	int dec_dpb_size;
	int level_idc = param4 & 0xff;
	int max_reference_size = (param4 >> 8) & 0xff;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	mb_width = param1 & 0xff;
	mb_total = (param1 >> 8) & 0xffff;
	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	if (mb_width)
		mb_height = mb_total/mb_width;
	if (mb_width <= 0 || mb_height <= 0 ||
		is_oversize(mb_width << 4, mb_height << 4)) {
		dpb_print(hw, 0,
			"!!!wrong param1 0x%x mb_width/mb_height (0x%x/0x%x) %x\n",
			param1,
			mb_width,
			mb_height);
		hw->error_frame_width = mb_width << 4;
		hw->error_frame_height = mb_height << 4;
		vdec_v4l_post_error_event(ctx, DECODER_WARNING_DATA_ERROR);
		return -1;
	}
	hw->error_frame_width = 0;
	hw->error_frame_height = 0;

	dec_dpb_size = get_dec_dpb_size(hw , mb_width, mb_height, level_idc, max_reference_size);

	if (hw->no_poc_reorder_flag)
		dec_dpb_size = 1;

	return dec_dpb_size;
}

static void vh264_config_canvs_for_mmu(struct vdec_h264_hw_s *hw)
{
	int i, j;

	if (get_double_write_mode(hw)) {
		mutex_lock(&vmh264_mutex);
		if (hw->decode_pic_count == 0) {
			for (j = 0; j < hw->dpb.mDPB.size; j++) {
				i = get_buf_spec_by_canvas_pos(hw, j);
				if (i >= 0)
					config_decode_canvas_ex(hw, i);
			}
		}
		mutex_unlock(&vmh264_mutex);
	}
}

static u32  retrieve_filed_of_stream(struct vdec_h264_hw_s *hw, u32 param1, u32 param2)
{
	int mb_width, mb_total;
	int mb_height = 0;

	u32 frame_mbs_only_flag;
	u32 chroma_format_idc;
	u32 crop_bottom, crop_right;
	int sub_width_c = 0, sub_height_c = 0;
	u32 frame_width, frame_height;
	u32 field;


	mb_width = param1 & 0xff;
	mb_total = (param1 >> 8) & 0xffff;
	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	if (mb_width)
		mb_height = mb_total/mb_width;
	if (mb_width <= 0 || mb_height <= 0 ||
		is_oversize(mb_width << 4, mb_height << 4)) {
		dpb_print(hw, 0,
			"!!!wrong param1 0x%x mb_width/mb_height (0x%x/0x%x) %x\n",
			param1,
			mb_width,
			mb_height);
		hw->error_frame_width = mb_width << 4;
		hw->error_frame_height = mb_height << 4;
		return -1;
	}

	/*
	 * crop
	 * AV_SCRATCH_2
	 * bit 15: frame_mbs_only_flag
	 * bit 13-14: chroma_format_idc
	 */
	frame_mbs_only_flag = (param2 >> 15) & 0x01;
	if (hw->dpb.mSPS.profile_idc != 100 &&
		hw->dpb.mSPS.profile_idc != 110 &&
		hw->dpb.mSPS.profile_idc != 122 &&
		hw->dpb.mSPS.profile_idc != 144) {
		hw->dpb.chroma_format_idc = 1;
	}
	chroma_format_idc = hw->dpb.chroma_format_idc;

	/*
	 * AV_SCRATCH_6 bit 31-16 =  (left	<< 8 | right ) << 1
	 * AV_SCRATCH_6 bit 15-0 =	(top << 8  | bottom ) <<
	 *							(2 - frame_mbs_only_flag)
	 */
	switch (chroma_format_idc) {
		case 1:
			sub_width_c = 2;
			sub_height_c = 2;
			break;

		case 2:
			sub_width_c = 2;
			sub_height_c = 1;
			break;

		case 3:
			sub_width_c = 1;
			sub_height_c = 1;
			break;

		default:
			break;
	}

	if (chroma_format_idc == 0) {
		crop_right = hw->dpb.frame_crop_right_offset;
		crop_bottom = hw->dpb.frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);
	} else {
		crop_right = sub_width_c * hw->dpb.frame_crop_right_offset;
		crop_bottom = sub_height_c * hw->dpb.frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);
	}

	frame_width = mb_width << 4;
	frame_height = mb_height << 4;

	frame_width = frame_width - crop_right;
	frame_height = frame_height - crop_bottom;


	field = (!hw->is_interlace) && frame_mbs_only_flag ?
		V4L2_FIELD_NONE : V4L2_FIELD_INTERLACED;
	field = check_force_interlace(hw, frame_width, frame_height) ?
		V4L2_FIELD_INTERLACED : field;
	return field;
}

static int check_ip_change(struct vdec_h264_hw_s *hw, u32 param1, u32 param2)
{
	hw->seq_info = param2;
	return hw->field != V4L2_FIELD_ANY
			&&  hw->field != retrieve_filed_of_stream(hw, param1, param2);
}

static int vh264_set_params(struct vdec_h264_hw_s *hw,
	u32 param1, u32 param2, u32 param3, u32 param4, bool buffer_reset_flag, bool reset_flags)
{
	int i, j;
	int mb_width, mb_total;
	int max_reference_size, level_idc;
	int mb_height = 0;
	struct vdec_s *vdec = hw_to_vdec(hw);
	u32 seq_info2;
	u32 seq_info3;
	int ret = 0;
	int active_buffer_spec_num;
	unsigned int buf_size;
	unsigned int frame_mbs_only_flag;
	unsigned int chroma_format_idc;
	unsigned int crop_bottom, crop_right;
	unsigned int used_reorder_dpb_size_margin
		= hw->reorder_dpb_size_margin;
	u8 *colocate_vaddr = NULL;
	int dec_dpb_size_change = 0;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vdec_pic_info pic = {0};
	int ret_is_csd_valid = 0;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vdec->master || vdec->slave)
		used_reorder_dpb_size_margin =
			reorder_dpb_size_margin_dv;
#endif
	seq_info2 = param1;
	seq_info3 = param4;
	hw->seq_info = param2;

	mb_width = param3 & 0xfff;
	mb_total = (param3 >> 12) & 0xfffff;
	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	if (mb_width)
		mb_height = mb_total/mb_width;
	ret_is_csd_valid = is_csd_valid(hw, mb_width, mb_height, param2, param4);
	if (ret_is_csd_valid) {
		dpb_print(hw, 0,
			"!!!wrong seq_info2 0x%x mb_width/mb_height (0x%x/0x%x), ret:%d\n",
			seq_info2,
			mb_width,
			mb_height,
			ret_is_csd_valid);
			hw->error_frame_width = mb_width << 4;
			hw->error_frame_height = mb_height << 4;
		if (ret_is_csd_valid == RES_RET_OVERSIZE) {
			hw->stat |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
			vdec_v4l_post_error_event(hw->v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
		}
		return -1;
	}

	if ((hw->error_frame_width) && (hw->error_frame_height)) {
		//chroma_format_idc 0 means no CbCr, level_idc can't be 0 at same time
		if ((!param4) && (!param2)) {
			dpb_print(hw, 0,
				"error params after oversize\n");
			return -1;
		}
	}

	hw->error_frame_width = 0;
	hw->error_frame_height = 0;

	if (hw->dpb.dec_dpb_size != 0)
		dec_dpb_size_change = hw->dpb.dec_dpb_size!= get_dec_dpb_size_active(hw, param1, param4);

	if ((((seq_info2 != 0 &&
		(hw->last_res_info.param1 & 0xffffff) != (param1 & 0xffffff)) || dec_dpb_size_change ||
		check_ip_change(hw, param1, param2)) && hw->last_res_info.param1 != 0
		) && (!hw->res_ch_flag)) { /*picture size changed*/
		h264_reconfig(hw);
	} else {
		/*someting changes and not including dpb_size, width, height, ...*/
		struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
		u32 reg_val = param4;
		level_idc = reg_val & 0xff;
		p_H264_Dpb->mSPS.level_idc = level_idc;
		max_reference_size = (reg_val >> 8) & 0xff;
		p_H264_Dpb->max_num_ref_frames = max_reference_size;

		hw->cfg_param1 = param1;
		hw->cfg_param2 = param2;
		hw->cfg_param3 = param3;
		hw->cfg_param4 = param4;

		hw->seq_info2 = seq_info2;
		hw->seq_info3 = seq_info3;

		if (!reset_flags) {
			hw->dpb.reorder_output = max_reference_size;
			if (p_H264_Dpb->bitstream_restriction_flag &&
				p_H264_Dpb->num_reorder_frames <= p_H264_Dpb->max_dec_frame_buffering &&
				p_H264_Dpb->num_reorder_frames >= 0) {
				hw->dpb.reorder_output = hw->num_reorder_frames + 1;
				if ((hw->dpb.reorder_output == 1) &&
					(p_H264_Dpb->max_dec_frame_buffering > 1) &&
					(p_H264_Dpb->mSPS.profile_idc != BASELINE))
						hw->dpb.reorder_output++;
			}
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"restriction_flag=%d, max_dec_frame_buffering=%d, dec_dpb_size=%d num_reorder_frames %d used_reorder_dpb_size_margin %d\n",
				hw->bitstream_restriction_flag,
				hw->max_dec_frame_buffering,
				hw->dpb.dec_dpb_size,
				hw->num_reorder_frames,
				used_reorder_dpb_size_margin);
			/*hw->bForceInterlace is only updated when reporting a resolution switch event.*/
			if (hw->bForceInterlace &&
				(hw->is_interlace != hw->last_res_info.is_interlace) &&
				(hw->last_res_info.max_ref_size !=
				((param1 >> 24) & 0xf))) {
				flush_dpb(p_H264_Dpb);
				bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);
				update_ref_list(&p_H264_Dpb->mDPB);
			}
		}

		hw->max_reference_size =
			max_reference_size + reference_buf_margin;

		if (hw->max_reference_size > MAX_VF_BUF_NUM)
			hw->max_reference_size = MAX_VF_BUF_NUM;
		hw->dpb.max_reference_size = hw->max_reference_size;
	}

	if (hw->config_bufmgr_done == 0) {
		struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
		u32 reg_val;
		int sub_width_c = 0, sub_height_c = 0;

		hw->cfg_param1 = param1;
		hw->cfg_param2 = param2;
		hw->cfg_param3 = param3;
		hw->cfg_param4 = param4;

		hw->seq_info2 = seq_info2;
		hw->seq_info3 = seq_info3;
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"AV_SCRATCH_1 = %x, AV_SCRATCH_2 = %x, AV_SCRATCH_B: = %x\n",
			seq_info2, hw->seq_info, seq_info3);
		dpb_init_global(&hw->dpb,
			DECODE_ID(hw), 0, 0);

		p_H264_Dpb->poc_even_odd_flag = 0;
		p_H264_Dpb->poc_check_count = 0;
		p_H264_Dpb->fast_output_enable = fast_output_enable;
		/*mb_mv_byte = (seq_info2 & 0x80000000) ? 24 : 96;*/

		if ((hw->field == V4L2_FIELD_INTERLACED) &&
			hw->enable_fence) {
			vdec_fence_release(hw, vdec->sync);
			hw->enable_fence = 0;
			dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
				"field = %d, enable_fence, disable fence\n",
				hw->field);
		}

		if (hw->enable_fence)
			p_H264_Dpb->fast_output_enable = H264_OUTPUT_MODE_FAST;
		p_H264_Dpb->mSPS.profile_idc =
					 (p_H264_Dpb->dpb_param.l.data[PROFILE_IDC_MMCO] >> 8) & 0xff;

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s profile_idc %d\n", __func__, p_H264_Dpb->mSPS.profile_idc);

		/*crop*/
		/* AV_SCRATCH_2
		   bit 15: frame_mbs_only_flag
		   bit 13-14: chroma_format_idc */
		frame_mbs_only_flag = (hw->seq_info >> 15) & 0x01;
		p_H264_Dpb->chroma_format_idc = (hw->seq_info >> 13) & 0x03;

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
				"%s, %d chroma_format_idc %d\n",
				__func__, __LINE__, p_H264_Dpb->chroma_format_idc);
		if (p_H264_Dpb->mSPS.profile_idc != 100 &&
			p_H264_Dpb->mSPS.profile_idc != 110 &&
			p_H264_Dpb->mSPS.profile_idc != 122 &&
			p_H264_Dpb->mSPS.profile_idc != 144) {
			p_H264_Dpb->chroma_format_idc = 1;
		}
		chroma_format_idc = p_H264_Dpb->chroma_format_idc;

		/* @AV_SCRATCH_6.31-16 =  (left  << 8 | right ) << 1
		   @AV_SCRATCH_6.15-0   =  (top << 8  | bottom ) <<
		   (2 - frame_mbs_only_flag) */

		switch (chroma_format_idc) {
			case 1:
				sub_width_c = 2;
				sub_height_c = 2;
				break;

			case 2:
				sub_width_c = 2;
				sub_height_c = 1;
				break;

			case 3:
				sub_width_c = 1;
				sub_height_c = 1;
				break;

			default:
				break;
		}

		if (chroma_format_idc == 0) {
			crop_right = p_H264_Dpb->frame_crop_right_offset;
			crop_bottom = p_H264_Dpb->frame_crop_bottom_offset *
				(2 - frame_mbs_only_flag);
			hw->crop_right = crop_right;
			hw->crop_bottom = crop_bottom;
			hw->crop_left = p_H264_Dpb->frame_crop_left_offset;
			hw->crop_top = p_H264_Dpb->frame_crop_top_offset *
				(2 - frame_mbs_only_flag);
		} else {
			crop_right = sub_width_c * p_H264_Dpb->frame_crop_right_offset;
			crop_bottom = sub_height_c * p_H264_Dpb->frame_crop_bottom_offset *
				(2 - frame_mbs_only_flag);
			hw->crop_right = crop_right;
			hw->crop_bottom = crop_bottom;
			hw->crop_left = sub_width_c * p_H264_Dpb->frame_crop_left_offset;
			hw->crop_top = sub_height_c * p_H264_Dpb->frame_crop_top_offset *
				(2 - frame_mbs_only_flag);
		}

		p_H264_Dpb->mSPS.frame_mbs_only_flag = frame_mbs_only_flag;
		hw->frame_width = mb_width << 4;
		hw->frame_height = mb_height << 4;

		hw->src_w = hw->frame_width;
		hw->src_h = hw->frame_height;
		hw->crop_right = crop_right;
		hw->crop_bottom = crop_bottom;
		hw->frame_width = hw->frame_width - crop_right - hw->crop_left;
		hw->frame_height = hw->frame_height - crop_bottom - hw->crop_top;

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"chroma_format_idc = %d frame_mbs_only_flag %d, crop_bottom %d,  frame_height %d,\n",
			chroma_format_idc, frame_mbs_only_flag, crop_bottom, hw->frame_height);
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"mb_height %d,crop_right %d, frame_width %d, mb_width %d\n",
			mb_height, crop_right,
			hw->frame_width, mb_width);

		if ((hw->frame_height == 1088) &&
			((crop_right != 0) || (crop_bottom != 0) ||
				/* European DVB test requirement */
				(input_stream_based(vdec) && (!hw->crop_right &&
					!hw->crop_bottom && !hw->crop_left && !hw->crop_top)))) {
			hw->frame_height = 1080;
			hw->crop_bottom = 8;
		}

		reg_val = param4;
		level_idc = reg_val & 0xff;
		p_H264_Dpb->mSPS.level_idc = level_idc;
		max_reference_size = (reg_val >> 8) & 0xff;
		p_H264_Dpb->max_num_ref_frames = max_reference_size;
		if (!reset_flags) {
			hw->dpb.reorder_output = max_reference_size;
			hw->dpb.dec_dpb_size =
				get_dec_dpb_size(hw , mb_width, mb_height, level_idc, max_reference_size);
			if (p_H264_Dpb->bitstream_restriction_flag &&
				p_H264_Dpb->num_reorder_frames <= p_H264_Dpb->max_dec_frame_buffering &&
				p_H264_Dpb->num_reorder_frames >= 0) {
				hw->dpb.reorder_output = hw->num_reorder_frames + 1;
				if ((hw->dpb.reorder_output == 1) &&
					(p_H264_Dpb->max_dec_frame_buffering > 1) &&
					(p_H264_Dpb->mSPS.profile_idc != BASELINE))
						hw->dpb.reorder_output++;
			}
			dpb_print(hw, 0,
				"restriction_flag=%d, max_dec_frame_buffering=%d, dec_dpb_size=%d num_reorder_frames %d used_reorder_dpb_size_margin %d\n",
				hw->bitstream_restriction_flag,
				hw->max_dec_frame_buffering,
				hw->dpb.dec_dpb_size,
				hw->num_reorder_frames,
				used_reorder_dpb_size_margin);
		}
		hw->mb_width_hevc = mb_width;
		hw->mb_height_hevc = mb_height;
		if (!hw->mmu_enable) {
			mb_width = (mb_width+3) & 0xfffffffc;
			mb_height = (mb_height+3) & 0xfffffffc;
		}
		mb_total = mb_width * mb_height;
		hw->mb_width = mb_width;
		hw->mb_height = mb_height;
		hw->mb_total = mb_total;

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"mb height/widht/total: %x/%x/%x level_idc %x max_ref_num %x\n",
			mb_height, mb_width, mb_total,
			level_idc, max_reference_size);

		p_H264_Dpb->colocated_buf_size = mb_total * 96;

		hw->max_reference_size =
			max_reference_size + reference_buf_margin;

		if (hw->max_reference_size > MAX_VF_BUF_NUM)
			hw->max_reference_size = MAX_VF_BUF_NUM;
		hw->dpb.max_reference_size = hw->max_reference_size;

		vdec_v4l_get_pic_info(ctx, &pic);

		active_buffer_spec_num = pic.dpb_frames + pic.dpb_margin;
		if (!hw->res_ch_flag) {
			hw->dpb_frames_bak = pic.dpb_frames;
			hw->dpb_margin_bak = pic.dpb_margin;
		}
		hw->dpb.mDPB.size = active_buffer_spec_num;
		if (ctx->avbcd_work_mode)
			hw->dpb.mDPB.size = pic.dpb_frames;

		if (hw->no_poc_reorder_flag)
			hw->dpb.dec_dpb_size = 1;
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"%s active_buf_spec_num %d dec_dpb_size %d collocate_buf_num %d\n",
			__func__, active_buffer_spec_num,
			hw->dpb.dec_dpb_size,
			hw->max_reference_size);

		if (hw->kpi_first_i_comming == 0) {
			hw->kpi_first_i_comming = 1;
			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"[vdec_kpi][%s] First I frame coming.\n", __func__);
		}

		buf_size = (hw->mb_total << 8) + (hw->mb_total << 7);

		mutex_lock(&vmh264_mutex);
		if (!hw->mmu_enable) {
			if (!buffer_reset_flag)
				config_buf_specs(vdec);
			i = get_buf_spec_by_canvas_pos(hw, 0);

			if (i != -1) {
				dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
					"v4l: delay alloc the buffer.\n");
			}
		} else {
			if (!buffer_reset_flag) {
				if (get_double_write_mode(hw)) {
					config_buf_specs_ex(vdec);
				} else {
					mutex_lock(&hw->bufspec_lock);
					for (i = 0, j = 0; j < active_buffer_spec_num && i < BUFSPEC_POOL_SIZE;
						i++) {
						if (hw->buffer_spec[i].used != -1)
							continue;
						hw->buffer_spec[i].used = 0;
						hw->buffer_spec[i].alloc_header_addr = 0;
						hw->buffer_spec[i].canvas_pos = j;
						j++;
					}
					mutex_unlock(&hw->bufspec_lock);
				}
			}
		}
		mutex_unlock(&vmh264_mutex);
		if (dpb_is_debug(DECODE_ID(hw),
			PRINT_FLAG_DUMP_BUFSPEC))
			dump_bufspec(hw, __func__);

#ifdef ONE_COLOCATE_BUF_PER_DECODE_BUF
		buf_size = PAGE_ALIGN(
			p_H264_Dpb->colocated_buf_size *
					active_buffer_spec_num);
#else
		buf_size = PAGE_ALIGN(
			p_H264_Dpb->colocated_buf_size *
					hw->max_reference_size);
#endif

		if (decoder_bmmu_box_alloc_buf_phy(hw->bmmu_box, BMMU_REF_IDX,
			buf_size, DRIVER_NAME,
			&hw->collocate_cma_alloc_addr) < 0)
			return -1;
		if (!vdec_secure(vdec)) {
			/* clear for some mosaic problem after reset bufmgr */
			colocate_vaddr = codec_mm_vmap(hw->collocate_cma_alloc_addr, buf_size);
			if (colocate_vaddr != NULL) {
				memset(colocate_vaddr, 0, buf_size);
				codec_mm_dma_flush(colocate_vaddr, buf_size, DMA_TO_DEVICE);
				codec_mm_unmap_phyaddr(colocate_vaddr);
			}
		}

		hw->dpb.colocated_mv_addr_start =
			hw->collocate_cma_alloc_addr;
#ifdef ONE_COLOCATE_BUF_PER_DECODE_BUF
		hw->dpb.colocated_mv_addr_end  =
			hw->dpb.colocated_mv_addr_start +
			(p_H264_Dpb->colocated_buf_size *
			active_buffer_spec_num);
#else
		hw->dpb.colocated_mv_addr_end  =
			hw->dpb.colocated_mv_addr_start +
			(p_H264_Dpb->colocated_buf_size *
			hw->max_reference_size);
#endif
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"callocate cma, %lx, %x\n",
			hw->collocate_cma_alloc_addr,
			hw->dpb.colocated_mv_addr_start);

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"colocated_mv_addr_start %x colocated_mv_addr_end %x\n",
			hw->dpb.colocated_mv_addr_start,
			hw->dpb.colocated_mv_addr_end);
		if (hw->mmu_enable && !reset_flags) {
			vh264_config_canvs_for_mmu(hw);
		}

		hw->config_bufmgr_done = 1;

	/*end of  config_bufmgr_done */
	}

	return ret;
}

static void aspect_ratio_set(struct vdec_h264_hw_s *hw, u32 *out_frame_ar,
	u32 *out_sar_height, u32 *out_sar_width)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int aspect_ratio_info_present_flag, aspect_ratio_idc;
	u32 frame_ar, sar_height, sar_width;
	/*aspect ratio*/
	aspect_ratio_info_present_flag =
		p_H264_Dpb->vui_status & 0x1;
	aspect_ratio_idc = p_H264_Dpb->aspect_ratio_idc;

	if (aspect_ratio_info_present_flag) {
		if (aspect_ratio_idc == EXTEND_SAR) {
			frame_ar = 0x3ff;
			sar_height =
				p_H264_Dpb->aspect_ratio_sar_height;
			sar_width =
				p_H264_Dpb->aspect_ratio_sar_width;
		} else {
			switch (aspect_ratio_idc) {
			case 1:
				frame_ar = 0x3ff;
				sar_height = 1;
				sar_width = 1;
				break;
			case 2:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 12;
				break;
			case 3:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 10;
				break;
			case 4:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 16;
				break;
			case 5:
				frame_ar = 0x3ff;
				sar_height = 33;
				sar_width = 40;
				break;
			case 6:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 24;
				break;
			case 7:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 20;
				break;
			case 8:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 32;
				break;
			case 9:
				frame_ar = 0x3ff;
				sar_height = 33;
				sar_width = 80;
				break;
			case 10:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 18;
				break;
			case 11:
				frame_ar = 0x3ff;
				sar_height = 11;
				sar_width = 15;
				break;
			case 12:
				frame_ar = 0x3ff;
				sar_height = 33;
				sar_width = 64;
				break;
			case 13:
				frame_ar = 0x3ff;
				sar_height = 99;
				sar_width = 160;
				break;
			case 14:
				frame_ar = 0x3ff;
				sar_height = 3;
				sar_width = 4;
				break;
			case 15:
				frame_ar = 0x3ff;
				sar_height = 2;
				sar_width = 3;
				break;
			case 16:
				frame_ar = 0x3ff;
				sar_height = 1;
				sar_width = 2;
				break;
			default:
				if (hw->vh264_ratio >> 16) {
					frame_ar = (hw->frame_height *
						(hw->vh264_ratio & 0xffff) *
						0x100 +
						((hw->vh264_ratio >> 16) *
						 hw->frame_width / 2)) /
						((hw->vh264_ratio >> 16) *
						 hw->frame_width);
					sar_height = 1;
					sar_width = 1;
				} else {
					frame_ar = 0x3ff;
					sar_height = 1;
					sar_width = 1;
				}
				break;
			}
		}
	} else {
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"v264dec: aspect_ratio not available from source\n");
		if (hw->vh264_ratio >> 16) {
			/* high 16 bit is width, low 16 bit is height */
			frame_ar =
				((hw->vh264_ratio & 0xffff) *
					hw->frame_height * 0x100 +
				 (hw->vh264_ratio >> 16) *
				 hw->frame_width / 2) /
				((hw->vh264_ratio >> 16) *
					hw->frame_width);
			sar_height = 1;
			sar_width = 1;
		} else {
			frame_ar = 0x3ff;
			sar_height = 1;
			sar_width = 1;
		}
	}

	(*out_frame_ar) = frame_ar;
	(*out_sar_height) = sar_height;
	(*out_sar_width) = sar_width;

}

static void vui_config(struct vdec_h264_hw_s *hw)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;

	/*time*/
	hw->num_units_in_tick = p_H264_Dpb->num_units_in_tick;
	hw->time_scale = p_H264_Dpb->time_scale;
	hw->timing_info_present_flag = p_H264_Dpb->vui_status & 0x2;

	hw->bitstream_restriction_flag =
		p_H264_Dpb->bitstream_restriction_flag;
	hw->num_reorder_frames =
		p_H264_Dpb->num_reorder_frames;
	hw->max_dec_frame_buffering =
		p_H264_Dpb->max_dec_frame_buffering;

	dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"vui_config: pdb %d, %d, %d\n",
		p_H264_Dpb->bitstream_restriction_flag,
		p_H264_Dpb->num_reorder_frames,
		p_H264_Dpb->max_dec_frame_buffering);

	hw->fixed_frame_rate_flag = 0;
	if (hw->timing_info_present_flag) {
		hw->fixed_frame_rate_flag =
			p_H264_Dpb->fixed_frame_rate_flag;

		if (hw->num_units_in_tick != 0) {
			u32 frame_rate = hw->time_scale / hw->num_units_in_tick;
			u32 rem = hw->time_scale % hw->num_units_in_tick;

			if (rem == 0) {
				frame_rate = frame_rate / 2;
				hw->frame_dur = 96000 / frame_rate;
				dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
					"fixed_frame_rate_flag: %d, frame_dur:%d\n",
					hw->fixed_frame_rate_flag,
					hw->frame_dur);
			} else {
				if (frame_rate == 119) {
					hw->frame_dur = RATE_11988_FPS;
					if (hw->fixed_frame_rate_flag == 1)
						hw->frame_dur = RATE_5994_FPS;
				} else if (frame_rate == 59) {
					hw->frame_dur = RATE_5994_FPS;
					if (hw->fixed_frame_rate_flag == 1)
						hw->frame_dur = RATE_2997_FPS;
				} else if (frame_rate == 47) {
						hw->frame_dur = RATE_2397_FPS;
				} else if (frame_rate == 29) {
					hw->frame_dur = RATE_2997_FPS;
				} else if (frame_rate == 23) {
					hw->frame_dur = RATE_2397_FPS;
				}
			}
		}

		if (((hw->num_units_in_tick * 120) >= hw->time_scale &&
			((!hw->sync_outside) ||
				(!hw->frame_dur)))
			&& hw->num_units_in_tick && hw->time_scale) {
			if (hw->use_idr_framerate ||
				hw->fixed_frame_rate_flag ||
				!hw->frame_dur ||
				!hw->duration_from_pts_done) {
				u32 frame_dur_es =
					div_u64(96000ULL * 2 * hw->num_units_in_tick, hw->time_scale);
				if (hw->frame_dur != frame_dur_es) {
					hw->h264_first_valid_pts_ready = false;
					hw->h264pts1 = 0;
					hw->h264pts2 = 0;
					hw->h264_pts_count = 0;
					hw->duration_from_pts_done = 0;
					fixed_frame_rate_mode = FIX_FRAME_RATE_OFF;
					hw->pts_duration = 0;
					hw->frame_dur = frame_dur_es;
					if (!hw->fixed_frame_rate_flag && (p_H264_Dpb->mSPS.profile_idc != BASELINE)) {
						if (frame_dur_es == 7680)
							hw->frame_dur = frame_dur_es /2;
					}
					vdec_schedule_work(&hw->notify_work);
					dpb_print(hw,
						PRINT_FLAG_DEC_DETAIL,
						"frame_dur %d from timing_info\n",
						hw->frame_dur);
				}

				/*hack to avoid use ES frame duration when
				 *it's half of the rate from system info
				 * sometimes the encoder is given a wrong
				 * frame rate but the system side information
				 * is more reliable
				 *if ((frame_dur * 2) != frame_dur_es) {
				 *    frame_dur = frame_dur_es;
				 *}
				 */
			}
		}
	} else {
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"H.264: timing_info not present\n");
	}

	/*aspect ratio*/
	aspect_ratio_set(hw, &hw->h264_ar, &hw->height_aspect_ratio, &hw->width_aspect_ratio);

	if (hw->pts_unstable && (hw->fixed_frame_rate_flag == 0)) {
		if (((hw->frame_dur == RATE_2397_FPS)
		&& (dec_control
		& DEC_CONTROL_FLAG_FORCE_RATE_2397_FPS_FIX_FRAME_RATE))
			|| ((RATE_2997_FPS ==
			hw->frame_dur) &&
		(dec_control &
			DEC_CONTROL_FLAG_FORCE_RATE_2997_FPS_FIX_FRAME_RATE))) {
			dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
				"force fix frame rate\n");
			hw->fixed_frame_rate_flag = 0x40;
		}
	}
}

static void bufmgr_recover(struct vdec_h264_hw_s *hw)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;

	bufmgr_h264_remove_unused_frame(p_H264_Dpb, 2);
	if (hw->error_proc_policy & 0x20) {
		hw->reset_bufmgr_flag = 1;
	}
}

void bufmgr_force_recover(struct h264_dpb_stru *p_H264_Dpb)
{
	struct vdec_h264_hw_s *hw =
		container_of(p_H264_Dpb, struct vdec_h264_hw_s, dpb);

	dpb_print(hw, 0,	"call %s\n", __func__);

	bufmgr_h264_remove_unused_frame(p_H264_Dpb, 2);
	hw->reset_bufmgr_flag = 1;
}

#ifdef CONSTRAIN_MAX_BUF_NUM
static int get_vf_ref_only_buf_count(struct vdec_h264_hw_s *hw)
{
	int i;
	int count = 0;
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		if (is_buf_spec_in_disp_q(hw, i) &&
			hw->buffer_spec[i].vf_ref > 0)
			count++;
	}
	return count;
}

static int get_used_buf_count(struct vdec_h264_hw_s *hw)
{
	int i;
	int count = 0;
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		if (is_buf_spec_in_use(hw, i))
			count++;
	}
	return count;
}
#endif

static bool is_last_buffer_with_one_field(struct vdec_h264_hw_s *hw)
{
	int i = 0;
	int last = 0;
	if (hw->dpb.mDPB.used_size > 0 && (get_used_buf_count(hw) >= hw->dpb.dec_dpb_size)) {
		last = hw->dpb.mDPB.used_size-1;
		for (i = 0; i < hw->dpb.mDPB.used_size; i++) {
			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"%s hw->dpb.mDPB.fs[%d]->is_used:%d\n",  __func__, i, hw->dpb.mDPB.fs[i]->is_used);
		}
		if (hw->dpb.mDPB.fs[last]->is_used == 1 || hw->dpb.mDPB.fs[last]->is_used == 2) {
			return true;
		}
	}
	return false;
}

static bool is_buffer_available(struct vdec_s *vdec)
{
	bool buffer_available = 1;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)(vdec->private);
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct DecodedPictureBuffer *p_Dpb = &p_H264_Dpb->mDPB;
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
#endif
	if ((kfifo_len(&hw->newframe_q) <= 0) ||
	    ((hw->config_bufmgr_done) && (!is_there_free_buffer(vdec))) ||
	    ((p_H264_Dpb->mDPB.init_done) &&
	     ((!one_packet_multi_frames_multi_run &&
	     (p_H264_Dpb->mDPB.used_size >= (p_H264_Dpb->mDPB.size - 1))) ||
	     (one_packet_multi_frames_multi_run &&
	     (p_H264_Dpb->mDPB.used_size >= p_H264_Dpb->mDPB.size))) &&
	     (is_there_unused_frame_from_dpb(&p_H264_Dpb->mDPB) == 0))) {
		dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
		"%s, empty, newq(%d), free_spec(%d), initdon(%d), used_size(%d/%d), unused_fr_dpb(%d)\n",
		__func__,
		kfifo_len(&hw->newframe_q),
		is_there_free_buffer(vdec),
		p_H264_Dpb->mDPB.init_done,
		p_H264_Dpb->mDPB.used_size, p_H264_Dpb->mDPB.size,
		is_there_unused_frame_from_dpb(&p_H264_Dpb->mDPB)
		);
		buffer_available = 0;
		if (dpb_is_debug(DECODE_ID(hw),
			DEBUG_DISABLE_RUNREADY_RMBUF))
			return buffer_available;

		if ((hw->error_proc_policy & 0x4) &&
			(hw->error_proc_policy & 0x8)) {
			if ((kfifo_len(&hw->display_q) <= 0) &&
			((!one_packet_multi_frames_multi_run &&
			(p_H264_Dpb->mDPB.used_size >=
				(p_H264_Dpb->mDPB.size - 1))) ||
			(one_packet_multi_frames_multi_run &&
			(p_H264_Dpb->mDPB.used_size >=
				p_H264_Dpb->mDPB.size))) &&
				(p_Dpb->ref_frames_in_buffer >
				(imax(
				1, p_Dpb->num_ref_frames)
				- p_Dpb->ltref_frames_in_buffer +
				force_sliding_margin))){
				bufmgr_recover(hw);
			} else {
				bufmgr_h264_remove_unused_frame(p_H264_Dpb, 1);
			}
		} else if ((hw->error_proc_policy & 0x4) &&
			(kfifo_len(&hw->display_q) <= 0) &&
			(((!one_packet_multi_frames_multi_run &&
			(p_H264_Dpb->mDPB.used_size >=
				(p_H264_Dpb->mDPB.size - 1))) ||
			(one_packet_multi_frames_multi_run &&
			(p_H264_Dpb->mDPB.used_size >=
				p_H264_Dpb->mDPB.size))) ||
			(!is_there_free_buffer(vdec))) &&
			(hw->discard_dv_data)) {
			int ret = 0;
			/*int i;
			unsigned long flags;
			mutex_lock(&hw->bufspec_lock);

			for (i = 0; i < p_Dpb->used_size; i++) {
				if (p_Dpb->fs[i]->is_output && !is_used_for_reference(p_Dpb->fs[i])) {
					mutex_unlock(&hw->bufspec_lock);
					bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);
					return have_free_buf_spec(vdec, false);
				}
			}
			mutex_unlock(&hw->bufspec_lock);*/

			ret = bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);
			if (ret)
				return have_free_buf_spec(vdec, false);

			if (
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
			!ctx->avbcd_work_mode &&
#endif
				((p_H264_Dpb->mDPB.used_size >= p_H264_Dpb->dec_dpb_size) ||
				!check_num_ref(&p_H264_Dpb->mDPB)))
				bufmgr_recover(hw);

			/*if ((!one_packet_multi_frames_multi_run &&
					(p_H264_Dpb->mDPB.used_size >= (p_H264_Dpb->mDPB.size - 1))) ||
				(one_packet_multi_frames_multi_run &&
					(p_H264_Dpb->mDPB.used_size >= p_H264_Dpb->mDPB.size)) ||
				!check_num_ref(&p_H264_Dpb->mDPB)) {
				bufmgr_recover(hw);
			}
			bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);*/
		} else if ((hw->error_proc_policy & 0x8) &&
			(p_Dpb->ref_frames_in_buffer >
			(imax(
			1, p_Dpb->num_ref_frames)
			- p_Dpb->ltref_frames_in_buffer +
			force_sliding_margin)))
			bufmgr_recover(hw);
		else
			bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);

		if (hw->reset_bufmgr_flag == 1)
			hw->bufmgr_err_flag = 1;
	}

	if (hw->bufmgr_err_flag)
		return 1;
	else
		buffer_available = have_free_buf_spec(vdec, false);

	return buffer_available;
}

#define AUX_TAG_SEI				0x2

#define SEI_BUFFERING_PERIOD		0
#define SEI_PicTiming				1
#define SEI_USER_DATA				4
#define SEI_USER_DATA_UNREGISTER	5
#define SEI_RECOVERY_POINT			6

/*
 *************************************************************************
 * Function:Reads bits from the bitstream buffer
 * Input:
	byte buffer[]
		containing sei message data bits
	int totbitoffset
		bit offset from start of partition
	int bytecount
		total bytes in bitstream
	int numbits
		number of bits to read
 * Output:
	int *info
 * Return:
	-1: failed
	> 0: the count of bit read
 * Attention:
 *************************************************************************
 */
static int get_bits(unsigned char buffer[],
					int totbitoffset,
					int *info,
					int bytecount,
					int numbits)
{
	register int inf;
	long byteoffset;
	int bitoffset;

	int bitcounter = numbits;

	byteoffset = totbitoffset >> 3;
	bitoffset = 7 - (totbitoffset % 8);

	inf = 0;
	while (numbits) {
		inf <<= 1;
		inf |= (buffer[byteoffset] & (0x01 << bitoffset)) >> bitoffset;
		numbits--;
		bitoffset--;
		if (bitoffset < 0) {
			byteoffset++;
			bitoffset += 8;
			if (byteoffset > bytecount)
				return -1;
		}
	}

	*info = inf;


	return bitcounter;
}

static void store_sei_data(struct vdec_h264_hw_s *hw,
	u8 *p_sei, int payload_size)
{
	u8 *user_data_buf = NULL;
	int data_len = 0;
	int i, j;

	user_data_buf = hw->sei_itu_data_buf + hw->sei_itu_data_len;
	for (i = 0; i < payload_size; i += 8) {
		if (hw->sei_itu_data_len + i >= SEI_ITU_DATA_SIZE)
			break; /* Avoid out-of-bound writing */
		for (j = 0; j < 8; j++) {
			int index = i + 7 - j;

			if (index >= payload_size)
				user_data_buf[i + j] = 0;
			else
				user_data_buf[i + j] = p_sei[i + 7 - j];
		}
	}

	data_len = payload_size;
	if (payload_size % 8)
		data_len = ((payload_size + 8) >> 3) << 3;

	hw->sei_itu_data_len += data_len;
	if (hw->sei_itu_data_len >= SEI_ITU_DATA_SIZE)
		hw->sei_itu_data_len = SEI_ITU_DATA_SIZE;

	if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_SEI_DETAIL)) {
		dpb_print(hw, 0, "data_len %d, sei_itu_data_len %d\n",
				data_len, hw->sei_itu_data_len);

		for (i = 0; i < hw->sei_itu_data_len; i++) {
			if ((i & 0xf) == 0)
				dpb_print(hw, 0, "%02x ", ((u8 *)hw->sei_itu_data_buf)[i]);
			else
				dpb_print_cont(hw, 0, "%02x ", ((u8 *)hw->sei_itu_data_buf)[i]);
			if (((i + 1) & 0xf) == 0)
				dpb_print_cont(hw, 0, "\n");
		}
		dpb_print_cont(hw, 0, "\n");
	}

	hw->sei_need_parse = false;
}

static int parse_one_sei_record(struct vdec_h264_hw_s *hw,
							u8 *sei_data_buf,
							u8 *sei_data_buf_end,
							bool parse_ud_flag,
							struct buffer_spec_s *pic)
{
	int payload_type;
	int payload_size;
	u8 *p_sei;
	int temp = 0;
	int bit_offset;
	int read_size;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	const u8 uuid_and_flag_0[20] = {0xfa, 0x5e, 0xfe, 0x40, 0xa6, 0xaf, 0x11, 0xdd, 0xa6, 0x59, 0x00, 0x02, 0xa5, 0xd5, 0xc5, 0x1b, 0x44, 0x69, 0x76, 0x58};
	const u8 uuid_and_flag_1[20] = {0x68, 0x55, 0x98, 0x4e, 0x49, 0x9e, 0x45, 0xc5, 0x8e, 0x5b, 0xf2, 0x7b, 0xd1, 0xd4, 0xac, 0xe6, 0x44, 0x69, 0x76, 0x58};

	p_sei = sei_data_buf;
	read_size = 0;
	payload_type = 0;
	do {
		if (p_sei >= sei_data_buf_end)
			return read_size;

		payload_type += *p_sei;
		read_size++;
	} while (*p_sei++ == 255);


	payload_size = 0;
	do {
		if (p_sei >= sei_data_buf_end)
			return read_size;

		payload_size += *p_sei;
		read_size++;
	} while (*p_sei++ == 255);


	if (p_sei + payload_size > sei_data_buf_end) {
		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s: payload_type = %d, payload_size = %d is over\n",
			__func__, payload_type, payload_size);
		return read_size;
	}
	bit_offset = 0;

	if (payload_size <= 0) {
		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s warning: this is a null sei message for payload_type = %d\n",
			__func__, payload_type);
		return read_size;
	}
	p_H264_Dpb->vui_status = p_H264_Dpb->dpb_param.l.data[VUI_STATUS];
	switch (payload_type) {
	case SEI_BUFFERING_PERIOD:
		break;
	case SEI_PicTiming:
		if (p_H264_Dpb->vui_status & 0xc) {
			int cpb_removal_delay;
			int dpb_output_delay;
			u32 delay_len;

			delay_len = p_H264_Dpb->dpb_param.l.data[DELAY_LENGTH];
			cpb_removal_delay
				= (delay_len & 0x1F) + 1;
			dpb_output_delay
				= ((delay_len >> 5) & 0x1F) + 1;

			get_bits(p_sei, bit_offset,
				&temp, payload_size,
				dpb_output_delay+cpb_removal_delay);
			bit_offset += dpb_output_delay+cpb_removal_delay;
		}
		if (p_H264_Dpb->vui_status & 0x10) {
			get_bits(p_sei, bit_offset, &temp, payload_size, 4);
			bit_offset += 4;
			p_H264_Dpb->dpb_param.l.data[PICTURE_STRUCT] = temp;
		}
		break;
	case SEI_USER_DATA:
		if (enable_itu_t35 && parse_ud_flag) {
			int i;
			int data_len;
			u8 *user_data_buf;

			if (p_sei[0] == 0xB5
				&& p_sei[1] == 0x00
				&& p_sei[2] == 0x3D
				&& p_sei[3] == 0x01
				&& p_sei[4] == 0x00) {
				dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
								"FMM data: size %d, ", payload_size);
				hw->sei_present_flag |= SEI_HDR_FMM_MASK;

				store_sei_data(hw, p_sei, payload_size);
			} else if (p_sei[0] == 0xB5
				&& p_sei[1] == 0x58
				&& p_sei[2] == 0x43
				&& p_sei[3] == 0x00
				&& p_sei[4] == 0x00
				&& p_sei[5] == 0x01) {
				dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
								"IMAX data: size %d, ", payload_size);
				hw->sei_present_flag |= SEI_HDR_IMAX_MASK;

				store_sei_data(hw, p_sei, payload_size);
			} else if (
				(p_sei[0] == 0xB5 && p_sei[1] == 0x00 && p_sei[2] == 0x3A && p_sei[3] == 0x01) ||
				(p_sei[0] == 0xB5 && p_sei[1] == 0x00 && p_sei[2] == 0x3A && p_sei[3] == 0x00)) {
				if (pic) {
					dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
							"%s: size %d\n", __func__, pic->aux_data_size);
					#define SEI_DATA_HEADER     0x8
					#define AUX_TAG_SEI         0x2

					user_data_buf = pic->aux_data_buf + pic->aux_data_size;

					user_data_buf[0] = (payload_size >> 24) & 0xff;
					user_data_buf[1] = (payload_size >> 16) & 0xff;
					user_data_buf[2] = (payload_size >> 8) & 0xff;
					user_data_buf[3] = (payload_size >> 0) & 0xff;
					user_data_buf[4] = AUX_TAG_SEI;
					user_data_buf[5] = 0;
					user_data_buf[6] = 0;
					user_data_buf[7] = 0;

					user_data_buf = user_data_buf + SEI_DATA_HEADER;
					for (i = 0; i < payload_size; i++) {
						if (pic->aux_data_size + i >= SEI_ITU_DATA_SIZE)
							break; // Avoid out-of-bound writing
						user_data_buf[i] = p_sei[i];
					}

					data_len = payload_size + SEI_DATA_HEADER;
					if (data_len % 8)
						data_len = ((data_len + 8) >> 3) << 3;

					pic->aux_data_size += data_len;
					if (pic->aux_data_size >= SEI_ITU_DATA_SIZE)
						pic->aux_data_size = SEI_ITU_DATA_SIZE;

					if (dpb_is_debug(DECODE_ID(hw),
						PRINT_FLAG_SEI_DETAIL)) {
						dpb_print(hw, 0, "SL-HDR data size %d\n", pic->aux_data_size);
						for (i = 0; i < pic->aux_data_size; i++) {
							if ((i & 0xf) == 0)
								dpb_print(hw, 0, "%02x ", pic->aux_data_buf[i]);
							else
								dpb_print_cont(hw, 0, "%02x ", pic->aux_data_buf[i]);
							if (((i + 1) & 0xf) == 0)
								dpb_print_cont(
								hw,
									0, "\n");
						}
						dpb_print_cont(hw,
							0, "\n");
					}
					hw->sei_need_parse = false;
				}
			} else {
				dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
								"CC data: size %d, ", payload_size);

				store_sei_data(hw, p_sei, payload_size);
			}
		}
		break;
	case SEI_RECOVERY_POINT:
		p_H264_Dpb->dpb_param.l.data[RECOVERY_POINT] = 1;
		break;
	case SEI_USER_DATA_UNREGISTER:
		if (!memcmp(p_sei, uuid_and_flag_0, sizeof(uuid_and_flag_0)) ||
			!memcmp(p_sei, uuid_and_flag_1, sizeof(uuid_and_flag_1))) {
			dpb_print(hw, 0, "SEI payload_type %d\n", payload_type);
			dpb_print(hw, 0, "Unsupport format\n");
			hw->unsupport_format = 1;
		}
		break;
	}

	return read_size + payload_size;
}

static void parse_sei_data(struct vdec_h264_hw_s *hw,
							u8 *sei_data_buf,
							int len, bool parse_ud_flag,
							struct buffer_spec_s *pic)
{
	char *p_sei;
	char *p_sei_end;
	int parsed_size;
	int read_size;

	p_sei = sei_data_buf;
	p_sei_end = p_sei + len;
	parsed_size = 0;
	while (parsed_size < len) {
		read_size = parse_one_sei_record(hw, p_sei, p_sei_end, parse_ud_flag, pic);
		p_sei += read_size;
		parsed_size += read_size;
		if (*p_sei == 0x80) {
			p_sei++;
			parsed_size++;
		}
	}
}

static void check_decoded_pic_error(struct vdec_h264_hw_s *hw)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct StorablePicture *p = p_H264_Dpb->mVideo.dec_picture;
	unsigned mby_mbx = READ_VREG(MBY_MBX);
	unsigned mb_total = (hw->seq_info2 >> 8) & 0xffff;
	unsigned mb_width = hw->seq_info2 & 0xff;
	unsigned decode_mb_count;
	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	decode_mb_count = ((mby_mbx & 0xff) * mb_width +
		(((mby_mbx >> 8) & 0xff) + 1));
	if ((mby_mbx == 0) && (p_H264_Dpb->dec_dpb_status != H264_SLICE_HEAD_DONE)) {
		dpb_print(hw, 0,
			"mby_mbx is zero\n");
		return;
	}
	if (get_cur_slice_picture_struct(p_H264_Dpb) != FRAME)
		mb_total /= 2;

	if ((hw->error_proc_policy & 0x200) &&
		READ_VREG(ERROR_STATUS_REG) != 0) {
		p->data_flag |= ERROR_FLAG;
	}

	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"p->data_flag 0x%x, hw->data_flag 0x%x\n",
		p->data_flag, hw->data_flag);

	if ((hw->error_proc_policy & 0x20000)
		&&(hw->mb_count_threshold == 100)
		&& (p->data_flag & ERROR_FLAG)) {
		p->data_flag &= ~ERROR_FLAG;
		hw->data_flag &= ~ERROR_FLAG;
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"clean ERROR_FLAG, hw->data_flag 0x%x, p->data_flag 0x%x\n",
			p->data_flag, hw->data_flag);
	}

	if (hw->error_proc_policy & 0x100 && !(p->data_flag & ERROR_FLAG)) {
		if (decode_mb_count < mb_total) {
			p->data_flag |= ERROR_FLAG;
			if (((hw->error_proc_policy & 0x20000) &&
				decode_mb_count >= mb_total * (100 - hw->mb_count_threshold) / 100)) {
				p->data_flag &= ~ERROR_FLAG;
			}
		}
	}

	if (hw->send_error_frame_flag && (!(hw->error_proc_policy & (1 << 25)))) {
		if (decode_mb_count < mb_total * 10 / 100) {
			p->data_flag |= NOOUTPUT_FLAG;
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s: mb_total %d decoded mb_count %d data_flag 0x%x poc %d not output\n",
				__func__, mb_total, decode_mb_count, p->data_flag, p->poc);
		}
	}

	if (hw->error_proc_policy & 0x100000) {
		if ((p->data_flag & ERROR_FLAG) && (decode_mb_count < mb_total)) {
			if (hw->ip_field_error_count > 0)
				hw->ip_field_error_count = 0;
		}
	}

	if ((hw->error_proc_policy & 0x100000) &&
			hw->last_dec_picture &&
				(hw->last_dec_picture->slice_type == I_SLICE) &&
				(hw->dpb.mSlice.slice_type == P_SLICE)) {
		if ((p->data_flag & ERROR_FLAG) &&
				(decode_mb_count >= mb_total)) {
				hw->ip_field_error_count++;
				if (hw->ip_field_error_count == 4) {
					unsigned int i;
					struct DecodedPictureBuffer *p_Dpb = &p_H264_Dpb->mDPB;
					for (i = 0; i < p_Dpb->ref_frames_in_buffer; i++) {
						if (p_Dpb->fs_ref[i]->top_field)
							p_Dpb->fs_ref[i]->top_field->data_flag &= ~ERROR_FLAG;
						if (p_Dpb->fs_ref[i]->bottom_field)
							p_Dpb->fs_ref[i]->bottom_field->data_flag &= ~ERROR_FLAG;
						if (p_Dpb->fs_ref[i]->frame)
							p_Dpb->fs_ref[i]->frame->data_flag &= ~ERROR_FLAG;
					}
					hw->ip_field_error_count = 0;
					p->data_flag &= ~ERROR_FLAG;
					hw->data_flag &= ~ERROR_FLAG;
					dpb_print(hw, 0,
						"clear all ref frame error flag\n");
				}
		} else {
			if (hw->ip_field_error_count > 0)
				dpb_print(hw, 0,
					"clear error count %d\n", hw->ip_field_error_count);
			hw->ip_field_error_count = 0;
		}
	}

	if (p->data_flag & ERROR_FLAG) {
		dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
			"%s: decode error, seq_info2 0x%x, mby_mbx 0x%x, mb_total %d decoded mb_count %d ERROR_STATUS_REG 0x%x\n",
			__func__,
			hw->seq_info2,
			mby_mbx,
			mb_total,
			decode_mb_count,
			READ_VREG(ERROR_STATUS_REG)
			);
	}

#ifndef ONE_COLOCATE_BUF_PER_DECODE_BUF
	if (((p->data_flag & ERROR_FLAG) || (decode_mb_count < mb_total)) &&
		!vdec_secure(hw_to_vdec(hw))) {
		u8 *co_mb_vaddr = NULL;
		u32 offset, fill_len, buf_size;
		u32 co_mb_buf_size, co_mb_buf_wr;
		u32 co_mb_wr_addr, co_mb_wr_addr_start, co_mb_wr_addr_end;
		/* fill data mv is 0, blk mode 16x16 */
		u64 co_mb_fill_data = 0xe000800080000000;
		struct Slice *pSlice = &(p_H264_Dpb->mSlice);

		co_mb_wr_addr = READ_VREG(H264_CO_MB_WR_ADDR);
		if ((co_mb_wr_addr != 0xffffffff) &&
			(co_mb_wr_addr < p_H264_Dpb->colocated_mv_addr_end)) {
			if ((pSlice->mode_8x8_flags & 0x4) && (pSlice->mode_8x8_flags & 0x2))
				co_mb_buf_size = p_H264_Dpb->colocated_buf_size >> 2;
			else
				co_mb_buf_size = p_H264_Dpb->colocated_buf_size;

			co_mb_buf_wr = ALIGN(co_mb_wr_addr - p_H264_Dpb->colocated_mv_addr_start, 8);
			co_mb_wr_addr_start = p_H264_Dpb->colocated_mv_addr_start +
					(co_mb_buf_wr - (co_mb_buf_wr % co_mb_buf_size));
			co_mb_wr_addr_end = co_mb_wr_addr_start + co_mb_buf_size;

			if ((co_mb_wr_addr_start != co_mb_wr_addr) &&
				(co_mb_wr_addr < co_mb_wr_addr_end)) {
				buf_size = PAGE_ALIGN(p_H264_Dpb->colocated_buf_size * hw->max_reference_size);
				co_mb_vaddr = codec_mm_vmap(hw->collocate_cma_alloc_addr, buf_size);

				if (co_mb_vaddr != NULL) {
					fill_len = co_mb_wr_addr_end - co_mb_wr_addr;
					for (offset = 0; offset < fill_len; offset += 8)
						memcpy(&co_mb_vaddr[co_mb_buf_wr + offset], &co_mb_fill_data, 8);

					codec_mm_dma_flush(co_mb_vaddr, buf_size, DMA_TO_DEVICE);
					codec_mm_unmap_phyaddr(co_mb_vaddr);

					dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
						"%s: fill co_mb, co_mb_addr 0x%x, co_mb_buf_size 0x%x, fill_len 0x%x\n",
						__func__, co_mb_wr_addr, co_mb_buf_size, fill_len);
				}
			}
		}
	}
#endif
}

static int vh264_pic_done_proc(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)(vdec->private);
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int ret;
	int i;
	struct DecodedPictureBuffer *p_Dpb = &p_H264_Dpb->mDPB;

	if (vdec->mvfrm)
		vdec->mvfrm->hw_decode_time =
		local_clock() - vdec->mvfrm->hw_decode_start;

	if (p_H264_Dpb->dec_dpb_status != H264_DECODE_TIMEOUT &&
		input_frame_based(vdec) &&
			(!(hw->i_only & 0x2)) &&
			frmbase_cont_bitlevel != 0 &&
			READ_VREG(VIFF_BIT_CNT) >
			frmbase_cont_bitlevel) {
			/*handle the case: multi pictures in one packet*/
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s H264_PIC_DATA_DONE decode slice count %d, continue (bitcnt 0x%x)\n",
			__func__,
			hw->decode_pic_count,
			READ_VREG(VIFF_BIT_CNT));
			hw->frmbase_cont_flag = 1;
		} else
			hw->frmbase_cont_flag = 0;

		if (p_H264_Dpb->mVideo.dec_picture) {
			get_picture_qos_info(p_H264_Dpb->mVideo.dec_picture);
			hw->gvs.frame_dur = hw->frame_dur;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			if (p_H264_Dpb->mVideo.dec_picture->buf_spec_num >= 0 &&
				p_H264_Dpb->mVideo.dec_picture->buf_spec_num < BUFSPEC_POOL_SIZE) {
				DEL_EXIST(hw,
					p_H264_Dpb->mVideo.dec_picture) = 0;
				if (vdec->master) {
					struct vdec_h264_hw_s *hw_ba =
					(struct vdec_h264_hw_s *)
						vdec->master->private;
					if (hw_ba->last_dec_picture)
						DEL_EXIST(hw_ba,
							hw_ba->last_dec_picture)
							= 1;
				}
			}
#endif

			if (vdec_frame_based(vdec)) {
				mutex_lock(&hw->chunks_mutex);
				if (hw->chunk) {
					p_H264_Dpb->mVideo.dec_picture->pts =
						hw->chunk->pts;
					p_H264_Dpb->mVideo.dec_picture->pts64 =
						hw->chunk->pts64;
					p_H264_Dpb->mVideo.dec_picture->timestamp =
						hw->chunk->timestamp;
#ifdef MH264_USERDATA_ENABLE
					vmh264_udc_fill_vpts(hw,
						p_H264_Dpb->mSlice.slice_type,
						hw->chunk->pts, hw->chunk->pts64, 1);
#endif
					hw->curr_pic_offset += hw->chunk_size;
				}
				mutex_unlock(&hw->chunks_mutex);
				vdec_count_info(&hw->gvs, 0, hw->curr_pic_offset);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			} else if (vdec->master) {
				/*dv enhance layer,
				do not checkout pts*/
				struct StorablePicture *pic =
					p_H264_Dpb->mVideo.dec_picture;
				pic->pts = 0;
				pic->pts64 = 0;
#endif
			} else {
				struct StorablePicture *pic =
					p_H264_Dpb->mVideo.dec_picture;
				u32 offset = pic->offset_delimiter;
				struct checkoutptsoffset pts_st = {0};
				u64 dur_offset = hw->frame_dur;
				u32 vpts_valid = 0;
				u32 vpts = 0;
				u64 vpts_64 = 0;

				vdec_count_info(&hw->gvs, 0,offset);
				pic->pic_size = (hw->start_bit_cnt - READ_VREG(VIFF_BIT_CNT)) >> 3;

				dur_offset = ((dur_offset << 32) & 0xffffffff00000000) | offset;;
				if (!ctx->pts_serves_ops->cal_offset(ctx->ptsserver_id, dur_offset, &pts_st)) {
					vpts_valid = 1;
					vpts = pts_st.pts;
					vpts_64 = USERDATA_PTS64_TO_90K_V4L2(pts_st.pts_64);
				} else {
					vpts_valid = 0;
					vpts = 0;
					vpts_64 = 0;
				}

#ifdef MH264_USERDATA_ENABLE
				dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
						"%s: id = %x, offset: %x, vpts: 0x%x, vpts_64 %lld, vpts_valid %d\n",
						__func__, vdec->pts_server_id, offset, vpts, vpts_64, vpts_valid);

				vmh264_udc_fill_vpts(hw, p_H264_Dpb->mSlice.slice_type, vpts, vpts_64, vpts_valid);
#endif
			}

			check_decoded_pic_error(hw);

			if (p_H264_Dpb->dec_dpb_status == H264_PIC_DATA_DONE
				&& !(p_H264_Dpb->mVideo.dec_picture->data_flag & ERROR_FLAG)) {
				hw->csd_restore_flag = false;
				hw->csd_restore_timeout_num = 0;
			}

#ifdef ERROR_HANDLE_TEST
			if ((hw->data_flag & ERROR_FLAG)
				&& (hw->error_proc_policy & 0x80)) {
				release_cur_decoding_buf(hw);
				h264_clear_dpb(hw);
				hw->dec_flag = 0;
				hw->data_flag = 0;
				hw->skip_frame_count = 0;
				hw->has_i_frame = 0;
				hw->no_error_count = 0xfff;
				hw->no_error_i_count = 0xf;
			} else
#endif
			if (hw->error_proc_policy & 0x200000) {
				if (!hw->loop_flag) {
					for (i = 0; i < p_Dpb->used_size; i++) {
						if ((p_H264_Dpb->mVideo.dec_picture->poc + loop_playback_poc_threshold < p_Dpb->fs[i]->poc) &&
								!p_Dpb->fs[i]->is_output &&
								!p_Dpb->fs[i]->pre_output) {
							hw->loop_flag = 1;
							hw->loop_last_poc = p_H264_Dpb->mVideo.dec_picture->poc;
							break;
						}
					}
				} else {
					if ((p_H264_Dpb->mVideo.dec_picture->poc >= hw->loop_last_poc - poc_threshold) &&
						(p_H264_Dpb->mVideo.dec_picture->poc <= hw->loop_last_poc + poc_threshold)) {
						if (hw->loop_flag >= loop_times) {
							for (i = 0; i < p_Dpb->used_size; i++) {
								if ((hw->loop_last_poc + loop_playback_poc_threshold < p_Dpb->fs[i]->poc) &&
										!p_Dpb->fs[i]->is_output &&
										!p_Dpb->fs[i]->pre_output) {
									p_Dpb->fs[i]->is_output = 1;
									dpb_print(hw,
										PRINT_FLAG_DPB_DETAIL,
									"%s is_output %d pre_output %d buf_spec_num %d\n",
									p_Dpb->fs[i]->is_output, p_Dpb->fs[i]->pre_output,
									p_Dpb->fs[i]->buf_spec_num);
								}
							}
							hw->loop_flag = 0;
						} else
							hw->loop_flag++;
					} else
						hw->loop_flag = 0;
				}
			}
			p_H264_Dpb->wait_aux_data_flag = ((!hw->discard_dv_data) && (hw->frmbase_cont_flag));
			ret = store_picture_in_dpb(p_H264_Dpb,
				p_H264_Dpb->mVideo.dec_picture,
				hw->data_flag | hw->dec_flag |
				p_H264_Dpb->mVideo.dec_picture->data_flag);

			if (ret == -1) {
				release_cur_decoding_buf(hw);
				bufmgr_force_recover(p_H264_Dpb);
				return -1;
			} else if (ret == -2) {
				release_cur_decoding_buf(hw);
				return -2;
			} else {
			if (hw->data_flag & ERROR_FLAG) {
				hw->no_error_count = 0;
				hw->no_error_i_count = 0;
			} else {
				hw->no_error_count++;
				if (hw->data_flag & I_FLAG)
					hw->no_error_i_count++;
			}
			if (hw->mmu_enable)
				hevc_set_unused_4k_buff_idx(hw,
					p_H264_Dpb->mVideo.
						dec_picture->buf_spec_num);
			bufmgr_post(p_H264_Dpb);
				hw->last_dec_picture =
					p_H264_Dpb->mVideo.dec_picture;

			mutex_lock(&hw->pic_mutex);
			p_H264_Dpb->mVideo.dec_picture = NULL;
			mutex_unlock(&hw->pic_mutex);

			hw->has_i_frame = 1;
			if ((hw->mmu_enable) && (hw->dec_result != DEC_RESULT_TIMEOUT))
				hevc_set_frame_done(hw);
			hw->decode_pic_count++;
			p_H264_Dpb->poc_check_count++;
			p_H264_Dpb->decode_pic_count = hw->decode_pic_count;
			if (hw->skip_frame_count > 0) {
				/*skip n frame after first I */
				hw->skip_frame_count--;
				if (hw->skip_frame_count == 0)
					hw->dec_flag &= (~NODISP_FLAG);
			} else if (hw->skip_frame_count < -1) {
				/*skip n frame after first I until second I */
				hw->skip_frame_count++;
				if (hw->skip_frame_count == -1)
					hw->dec_flag &= (~NODISP_FLAG);
				}
			}
		}
		return 0;
}

void buf_ref_process_for_exception(struct vdec_h264_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct StorablePicture *dec_picture = hw->dpb.mVideo.dec_picture;

	struct DecodedPictureBuffer *p_Dpb = &hw->dpb.mDPB;
	struct vdec_s *vdec = hw_to_vdec(hw);

	if (dec_picture && (vdec_frame_based(vdec) ||
		(vdec_stream_based(vdec) && p_Dpb->need_put_ref))) {
		int buf_spec_num = hw->dpb.cur_idx;
		int pic_struct = dec_picture->pic_struct;
		int structure = dec_picture->structure;
		struct aml_buf *aml_buf;
		bool fence_mode_error_frame_buf_posted = false;
		struct FrameStore *fs = NULL;
		bool is_second_field_error = false;
		int i;

		/* Find FrameStore by buf_spec_num */
		for (i = 0; i < p_Dpb->used_size; i++) {
			if (p_Dpb->fs[i] && p_Dpb->fs[i]->buf_spec_num == buf_spec_num) {
				fs = p_Dpb->fs[i];
				break;
			}
		}

		/*
		 * Check if this is second field error in Interlace stream,
		 * structure is current field, fs is the other field of the same frame
		 */
		if (fs) {
			if ((structure == TOP_FIELD && fs->is_used == 2 && fs->bottom_field) ||
			    (structure == BOTTOM_FIELD && fs->is_used == 1 && fs->top_field)) {
				is_second_field_error = true;
				dpb_print(hw, 0,
					"%s: Second field error! DPB[%d] buf_spec_num=%d, "
					"first_field poc=%d, error_field structure=%d poc=%d, is_used=%d\n",
					__func__, i, buf_spec_num,
					fs->poc, structure, dec_picture->poc, fs->is_used);
			}
		} else {
			dpb_print(hw, 0,
				"%s: First field or FrameStore not found in DPB, buf_spec_num %d\n",
				__func__, buf_spec_num);
		}

		if (buf_spec_num == INVALID_IDX) {
			dpb_print(hw, 0,
				"[ERR]cur_idx is invalid!\n");
			return;
		}

		aml_buf = (struct aml_buf *)hw->buffer_spec[buf_spec_num].cma_alloc_addr;

		if (aml_buf == NULL) {
			dpb_print(hw, 0,
				"%s aml_buf is NULL! Buffer(%d) has been recycled!\n",
				__func__, buf_spec_num);
			return;
		}

		dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"process_for_exception: cma_alloc_addr 0x%lx, dma addr(0x%lx)\n",
				hw->buffer_spec[buf_spec_num].cma_alloc_addr, hw->buffer_spec[buf_spec_num].buf_adr);

		if (is_second_field_error) {
			dpb_print(hw, 0,
				"%s: Handling second field error, only release current field ref\n",
				__func__);

			aml_buf_put_ref(&ctx->bm, aml_buf);
			dpb_print(hw, 0,
				"%s: Keep buffer_spec[%d] and SEI binding for first field\n",
				__func__, buf_spec_num);
			hw->dpb.cur_idx = INVALID_IDX;
			return;
		}

		if (!ctx->avbcd_work_mode) {
			if (aml_buf_is_dynamic_mode_inited(&ctx->bm) ||
				ctx->vpp_is_need ||
				ctx->ge2d_is_need) {//frame_mbs_only_flag
				if (ctx->picinfo.field == V4L2_FIELD_INTERLACED) {
					aml_buf_put_ref(&ctx->bm, aml_buf);
				} else if (check_force_interlace(hw, hw->frame_width, hw->frame_height)) {
					aml_buf_put_ref(&ctx->bm, aml_buf);
				}

				if (((pic_struct == PIC_TOP_BOT_TOP || pic_struct == PIC_BOT_TOP_BOT)
					&& structure == FRAME))
					aml_buf_put_ref(&ctx->bm, aml_buf);
			}
		}

		dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
			"process_for_exception: cma_alloc_addr 0x%lx, dma addr(0x%lx)\n",
			hw->buffer_spec[buf_spec_num].cma_alloc_addr, hw->buffer_spec[buf_spec_num].buf_adr);

		if (hw->enable_fence && (hw->fence_mode_buf_status == FENCE_MODE_BUF_POSTED) && vdec->sync->fence) {
			int ret = dma_fence_get_status(vdec->sync->fence);
			if (ret == 0) {
				dpb_print(hw, 0,
					"%s, enable_fence, frame error and fence is not signaled, and buf posted, only aml_buf_put_ref once instead of remove from dpb.\n",
					__FUNCTION__);
				fence_mode_error_frame_buf_posted = true;
			}
		}

		if (fence_mode_error_frame_buf_posted == false)
			aml_buf_put_ref(&ctx->bm, aml_buf);

		if (aml_buf_is_dynamic_mode_inited(&ctx->bm))
			aml_buf_put_free_dmabuf(&ctx->bm, hw->buffer_spec[buf_spec_num].buf_adr, 0, true);

		if (!ctx->avbcd_work_mode) {
			aml_buf_put_ref(&ctx->bm, aml_buf);
			hw->buffer_spec[buf_spec_num].cma_alloc_addr = 0;
			hw->buffer_spec[buf_spec_num].buf_adr = 0;
		}

		hw->buffer_spec[buf_spec_num].used = 0;
		hw->dpb.cur_idx = INVALID_IDX;

		ctx->aux_infos.unbind_sei_buffer(ctx, &aml_buf->sei_buf,
						&aml_buf->sei_size, aml_buf->sei_buf_idx);
	}
}

void vh264_report_pts(struct vdec_h264_hw_s *hw)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	u32 offset_lo, offset_hi;
	u32 offset;
	struct checkoutptsoffset pts_st = {0};
	u64 dur_offset = hw->frame_dur;

	offset_lo  = p_H264_Dpb->dpb_param.l.data[OFFSET_DELIMITER_LO];
	offset_hi  = p_H264_Dpb->dpb_param.l.data[OFFSET_DELIMITER_HI];

	offset = offset_lo | offset_hi << 16;
	dur_offset = ((dur_offset << 32) & 0xffffffff00000000) | offset;;

	if (!ctx->pts_serves_ops->cal_offset(ctx->ptsserver_id, dur_offset, &pts_st)) {
		ctx->current_timestamp = pts_st.pts_64;
		dpb_print(hw, PRINT_FLAG_UCODE_EVT,
		"%s: pts cal_offset current pts:0x%x pts_64:%llx timestamp %llu\n",
		__func__, pts_st.pts, pts_st.pts_64, ctx->current_timestamp);
	} else {
		dpb_print(hw, 0, "pts cal_offset fail\n");
		ctx->current_timestamp = 0;
	}
	vdec_v4l_post_error_frame_event(ctx);
}

static bool h264_params_correct(struct vdec_h264_hw_s *hw, union param *param)
{
	int ret = 0, loglevel = 0;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	u32 seq_info2 = READ_VREG(AV_SCRATCH_1);
	u32 seq_info = READ_VREG(AV_SCRATCH_2);
	u32 param3 = READ_VREG(AV_SCRATCH_6);
	u32 param4 = READ_VREG(AV_SCRATCH_B);

	u32 bitstream_restriction_flag = (param->l.data[SPS_FLAGS2] >> 3) & 0x1;
	u32 num_reorder_frames = param->l.data[NUM_REORDER_FRAMES];
	u32 max_dec_frame_buffering = param->l.data[MAX_BUFFER_FRAME];

	//u32 chroma_format_idc = (param->l.data[MAX_REFERENCE_FRAME_NUM_IN_MEM] >> 8) & 0x3);
	u32 chroma_format_idc = (seq_info >> 13) & 0x03;
	u32 frame_mbs_only_flag = (seq_info >> 15) & 0x01;

	u32 frame_crop_left_offset = param->l.data[FRAME_CROP_LEFT_OFFSET];
	u32 frame_crop_right_offset = param->l.data[FRAME_CROP_RIGHT_OFFSET];
	u32 frame_crop_top_offset = param->l.data[FRAME_CROP_TOP_OFFSET];
	u32 frame_crop_bottom_offset = param->l.data[FRAME_CROP_BOTTOM_OFFSET];
	u32 profile_idc = (param->l.data[PROFILE_IDC_MMCO] >> 8) & 0xff;
	u32 bit_depth_luma = param->l.data[BIT_DEPTH_LUMA_MINUS8] + 8;
	u32 bit_depth_chroma = param->l.data[BIT_DEPTH_CHROMA_MINUS8] + 8;

	u32 mb_width = param3 & 0xfff;
	u32 mb_total = (param3 >> 12) & 0xfffff;
	u32 mb_height = 0;
	u32 frame_w = 0;
	u32 frame_h = 0;
	u32 visible_width = 0;
	u32 visible_height = 0;

	int sub_width_c = 0, sub_height_c = 0;
	int crop_bottom = 0, crop_right = 0, crop_left = 0, crop_top = 0;
	u32 level_idc = param4 & 0xff;
	u32 max_reference_size = (param4 >> 8) & 0xff;;

	if (profile_idc < FREXT_CAVLC444 || profile_idc > STEREO_HIGH) {
		ret = -1;
		goto param_view;
	}
	if (level_idc < 9 || level_idc > 62) {
		ret = -2;
		goto param_view;
	}
	if (max_reference_size < 0 || max_reference_size > 16) { // only I-frame in stream, the max_reference_size may be 0.
		ret = -3;
		goto param_view;
	}
	if (bitstream_restriction_flag) {
		if (max_dec_frame_buffering == 0 && num_reorder_frames > max_dec_frame_buffering) {
			// here just bypass params check, when stream syntax is wrong
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"syntax error, max_dec_frame_buffering:%u, num_reorder_frames:%u",
				max_dec_frame_buffering, num_reorder_frames);
		} else if (max_dec_frame_buffering > 16 || num_reorder_frames > max_dec_frame_buffering) {
			ret = -4;
			goto param_view;
		}
	}

	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	if (mb_width)
		mb_height = mb_total/mb_width;
	frame_w = mb_width << 4;
	frame_h = mb_height << 4;
	if (is_oversize(frame_w, frame_h) == RES_RET_ABNORMAL) {
		ret = -5;
		goto param_view;
	}

	/* crop check */
	if (profile_idc != 100 && profile_idc != 110 &&
		profile_idc != 122 && profile_idc != 144)
		chroma_format_idc = 1;
	switch (chroma_format_idc) {
		case 1:
			sub_width_c = 2;
			sub_height_c = 2;
			break;
		case 2:
			sub_width_c = 2;
			sub_height_c = 1;
			break;
		case 3:
			sub_width_c = 1;
			sub_height_c = 1;
			break;
		default:
			break;
	}
	if (chroma_format_idc == 0) {
		crop_right = frame_crop_right_offset;
		crop_bottom = frame_crop_bottom_offset * (2 - frame_mbs_only_flag);

		crop_left = frame_crop_left_offset;
		crop_top = frame_crop_top_offset * (2 - frame_mbs_only_flag);
	} else {
		crop_right = sub_width_c * frame_crop_right_offset;
		crop_bottom = sub_height_c * frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);

		crop_left = sub_width_c * frame_crop_left_offset;
		crop_top = sub_height_c * frame_crop_top_offset * (2 - frame_mbs_only_flag);
	}

	if (crop_right < 0 || crop_bottom < 0 || crop_left < 0 || crop_top < 0 ||
		((crop_left + crop_right) >= frame_w) ||
		((crop_top + crop_bottom) >= frame_h)) {
		ret = -6;
		goto param_view;
	}

	if ((bit_depth_luma < 8 || bit_depth_luma > 12) ||
			(bit_depth_chroma < 8 || bit_depth_chroma > 12)) {
		ret = -7;
		goto param_view;
	}

	loglevel = PRINT_FLAG_VDEC_STATUS;

	ctx->vdec_crop.timestamp = ctx->current_timestamp;
	visible_width = frame_w - crop_right - crop_left;
	visible_height = frame_h - crop_bottom - crop_top;

	if (ctx->vdec_crop.crop_top != crop_top ||
		ctx->vdec_crop.crop_left != crop_left ||
		ctx->vdec_crop.crop_right != crop_right ||
		ctx->vdec_crop.crop_bottom != crop_bottom ||
		ctx->vdec_crop.visible_width != visible_width ||
		ctx->vdec_crop.visible_height != visible_height) {
		ctx->vdec_crop.crop_top = crop_top;
		ctx->vdec_crop.crop_left = crop_left;
		ctx->vdec_crop.crop_right = crop_right;
		ctx->vdec_crop.crop_bottom = crop_bottom;
		dpb_print(hw, loglevel,
			"origin wxh(%d x %d), new wxh(%d x %d), ts:%llu\n",
			ctx->picinfo.visible_width, ctx->picinfo.visible_height,
			visible_width, visible_height, ctx->vdec_crop.timestamp);
		ctx->vdec_crop.visible_width = visible_width;
		ctx->vdec_crop.visible_height = visible_height;
		vdec_v4l_post_event(ctx, V4L2_EVENT_REPORT_CROP_INFO);
	}
param_view:
	dpb_print(hw, loglevel,
		"seq_info2: %x, seq_info %x, param3 %x, param4 %x. crop offset: top %d, bot %d, left %d, right %d\n",
		seq_info2, seq_info, param3, param4,
		frame_crop_top_offset, frame_crop_bottom_offset,
		frame_crop_left_offset, frame_crop_right_offset);

	dpb_print(hw, loglevel,
		"profile %x, level %x, max_ref %d, restrict %d(reorder %d, maxdecbuf %d), w_h(%d,%d), crop(%d, %d, %d, %d)\n",
		profile_idc, level_idc, max_reference_size,
		bitstream_restriction_flag, num_reorder_frames, max_dec_frame_buffering,
		frame_w, frame_h,
		crop_top, crop_bottom, crop_left, crop_right);

	if (ret < 0) {
		dpb_print(hw, 0, "%s, invalid!! ret %d\n", __func__, ret);
		return false;
	}

	return true;
}

#define VLD_RST_RANGE     (0xf << 0)
#define RESET_VLD_INI     BIT(0)
#define RESET_VLD_ERR     BIT(1)
#define RESET_VLD_DEC     BIT(2)

#define MC_RST_RANGE      (0xf << 4)
#define RESET_MC_INI      BIT(4)
#define RESET_MC_ERR      BIT(5)
#define RESET_MC_DEC      BIT(6)

#define DBLK_RST_RANGE    (0xf << 8)
#define RESET_DBLK_INI    BIT(8)
#define RESET_DBLK_ERR    BIT(9)
#define RESET_DBLK_DEC    BIT(10)

#define IQIDCT_RST_RANGE  (0xf << 12)
#define RESET_IQIDCT_INI  BIT(12)
#define RESET_IQIDCT_ERR  BIT(13)
#define RESET_IQIDCT_DEC  BIT(14)

#define PIC_DC_RST_RANGE  (0xf << 16)
#define RESET_PIC_DC_INI  BIT(16)
#define RESET_PIC_DC_ERR  BIT(17)
#define RESET_PIC_DC_DEC  BIT(18)

#define EXTIF_RST_RANGE (0xf << 20)

#define MMU_RST_RANGE   (0xf << 24)

#define nop_delay(n) do {nop_cnt = (n); while(nop_cnt--); } while (0)

static void h264_idle_axi_reset(struct vdec_h264_hw_s *hw, char *str, int reset_bit)
{
	int vcop_ctrl, iq_quant, iqidct_ctrl, rv_ai_mb_count;
	int ipic_mb_count, dcac_dma_ctrl, dcac_dma_buf_start, dcac_ddr_byte;
	int co_mb_adr, pwr_ctrl, mb_width;
	int nop_cnt;

	if (!is_vdec_hevc_combine())
		return;

	if (!reset_bit) {
		dpb_print(hw, 0, "%s in, no reset bit return\n", __func__);
		return;
	}

	dpb_print(hw, PRINT_FLAG_UCODE_EVT,
		"%s, %s, mby_mbx %x, rstbit 0x%x\n",
		__func__, str, READ_VREG(MBY_MBX), reset_bit);

	arb_ctrl_wait_idle(0);

	if (reset_bit & VLD_RST_RANGE) {
		co_mb_adr = READ_VREG(H264_CO_MB_WR_ADDR);
		pwr_ctrl = READ_VREG(POWER_CTL_VLD);
		mb_width = READ_VREG(MB_WIDTH);

		if (reset_bit & RESET_VLD_ERR) {
			WRITE_VREG(DOS_SW_RESET0, (1 << 4));

			WRITE_VREG(DOS_SW_RESET0, 0);

			READ_VREG(DOS_SW_RESET0);
			READ_VREG(DOS_SW_RESET0);
			READ_VREG(DOS_SW_RESET0);
			nop_delay(20);
		}

		WRITE_VREG(H264_CO_MB_WR_ADDR, co_mb_adr);
		WRITE_VREG(POWER_CTL_VLD, pwr_ctrl);
		WRITE_VREG(MB_WIDTH, mb_width);
	}

	if (reset_bit & IQIDCT_RST_RANGE) {
		vcop_ctrl = READ_VREG(VCOP_CTRL_REG);
		iq_quant  = READ_VREG(NON_I_QUANT_MATRIX);  //IQ_QUANT_USE_DEFAULT
		iqidct_ctrl = READ_VREG(IQIDCT_CONTROL);
		rv_ai_mb_count = READ_VREG(RV_AI_MB_COUNT);

		ipic_mb_count = READ_VREG(I_PIC_MB_COUNT_HW);
		dcac_dma_ctrl = READ_VREG(DCAC_DMA_HW_CTL);
		dcac_dma_buf_start = READ_VREG(DCAC_DMA_HW_BUFF_START);
		dcac_ddr_byte = READ_VREG(DCAC_DDR_BYTE64_CTL);

		/*reset 6: iqidct */
		WRITE_VREG(DOS_SW_RESET0, (1 << 6));
		WRITE_VREG(DOS_SW_RESET0, 0);

		READ_VREG(DOS_SW_RESET0);
		READ_VREG(DOS_SW_RESET0);
		READ_VREG(DOS_SW_RESET0);
		nop_delay(20);

		WRITE_VREG(VCOP_CTRL_REG, vcop_ctrl);
		WRITE_VREG(NON_I_QUANT_MATRIX, iq_quant);
		WRITE_VREG(IQIDCT_CONTROL, iqidct_ctrl);
		WRITE_VREG(RV_AI_MB_COUNT, rv_ai_mb_count);
		WRITE_VREG(I_PIC_MB_COUNT_HW, ipic_mb_count);
		WRITE_VREG(DCAC_DMA_HW_CTL, dcac_dma_ctrl | (0x3 << 29));
		WRITE_VREG(DCAC_DMA_HW_BUFF_START, dcac_dma_buf_start);
		WRITE_VREG(DCAC_DDR_BYTE64_CTL, dcac_ddr_byte);
	}

	if (reset_bit & MC_RST_RANGE) {
		if (reset_bit & RESET_MC_INI) {
			SET_VREG_MASK(MC_CTRL1, ((1 << 0) | (1 << 3)));   //flush
			nop_delay(10);
			CLEAR_VREG_MASK(MC_CTRL1, ((1 << 0) | (1 << 3)));
		} else if (reset_bit & RESET_MC_ERR) {
			SET_VREG_MASK(MC_CTRL1, ((1 << 0) | (1 << 2)));  //reset
			nop_delay(10);
			CLEAR_VREG_MASK(MC_CTRL1, ((1 << 0) | (1 << 2)));
		}
		nop_delay(10);
	}

	if (reset_bit & DBLK_RST_RANGE) {
		if (reset_bit & RESET_DBLK_INI) {
			WRITE_VREG(DBLK_RST, 0x7);
			nop_delay(10);
			WRITE_VREG(DBLK_RST, 0);
		} else if (reset_bit & RESET_DBLK_ERR) {
			WRITE_VREG(DBLK_RST, 0x17);
			nop_delay(10);
			WRITE_VREG(DBLK_RST, 0);
		}
		nop_delay(10);
	}

	if (reset_bit & PIC_DC_RST_RANGE) {
		if (reset_bit & RESET_PIC_DC_INI) {
			SET_VREG_MASK(MDEC_PIC_DC_CTRL, (0x3f << 24));
			nop_delay(10);
			CLEAR_VREG_MASK(MDEC_PIC_DC_CTRL, (0x3f << 24));

		} else if (reset_bit & RESET_PIC_DC_ERR) {

			dos_wait_status(MDEC_PIC_DC_STATUS, 0xffffff, 0);
			dos_wait_status(H264_CO_MB_RW_CTL, (3 << 10), 0);

			SET_VREG_MASK(MDEC_PIC_DC_CTRL, ((0x3f << 24) | (1 << 0)));
			nop_delay(10);
			CLEAR_VREG_MASK(MDEC_PIC_DC_CTRL, ((0x3f << 24) | (1 << 0)));
			nop_delay(10);
			WRITE_VREG_BITS(MDEC_PIC_DC_THRESH, 0x7f, 8, 8);
		}
	}

	if (reset_bit & EXTIF_RST_RANGE) {
		SET_VREG_MASK(MDEC_EXTIF_CFG1, 1 << 30);
		CLEAR_VREG_MASK(MDEC_EXTIF_CFG1, 1 << 30);
	}

	if (reset_bit & MMU_RST_RANGE) {
		/*
		 * 2: assist
		 * 3: parser
		 * 4: parser_state
		 * 8: dblk
		 * 10:wrrsp lmem
		 * 11:mcpu
		 * 12:ccpu
		 * 13:ddr
		 * 14:iqit
		 * 15:ipp
		 * 17:qdct
		 * 18:mpred
		 * 19:sao
		 * 24:hevc_afifo
		 * 26:rst_mmu_n
		 */
		WRITE_VREG(DOS_SW_RESET3,
			(1<<3)|(1<<4)|(1<<8)|(1<<10)|
			(1<<13)|(1<<14)|(1<<15)|
			(1<<17)|(1<<19)|(1<<24)|(1<<26));

		WRITE_VREG(DOS_SW_RESET3, 0);
	}

	nop_delay(20);
	arb_ctrl_wait_idle(1);
	nop_delay(200);
}

static int h264_reset_reinit_mmu(struct vdec_h264_hw_s *hw)
{
	if (!is_vdec_hevc_combine())
		return 0;

	if (!hw->mmu_enable) {
		h264_idle_axi_reset(hw, "reset_reinit non-mmu",
			RESET_IQIDCT_ERR | RESET_MC_ERR | RESET_DBLK_ERR | RESET_PIC_DC_ERR);
		return 0;
	}

	h264_idle_axi_reset(hw, "reset_reinit mmu",
		RESET_IQIDCT_ERR | RESET_MC_ERR | RESET_DBLK_ERR | RESET_PIC_DC_ERR |
		EXTIF_RST_RANGE | MMU_RST_RANGE);

	if (hw->config_bufmgr_done) {
		int num_buff = hw->dpb.mDPB.size;
		int i, j;
		unsigned long maddr;

		hevc_mcr_sao_global_hw_init(hw,
				(hw->mb_width << 4), (hw->mb_height << 4));

		for (i = 0; i < num_buff; i++) {
			if (is_vdec_hevc_combine())
				WRITE_VREG((ANC0_CANVAS_ADDR + i), (i << 1) | (i << 9) | (i << 17));
			else
				WRITE_VREG((ANC0_CANVAS_ADDR + i), i | (i << 8) | (i << 16));
		}
		WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, (0x1 << 1) | (0x1 << 2));

		for (j = 0; j < num_buff; j++) {
			i = get_buf_spec_by_canvas_pos(hw, j);
			if (i < 0)
				break;
			maddr = hw->buffer_spec[i].alloc_header_addr;
			WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_DATA,	maddr >> 5);
			dpb_print(hw, PRINT_FLAG_MMU_DETAIL,
				"%s : canvas: %d  axiaddr:%x\n",
				__func__, i, (u32)maddr);
		}

		hevc_mcr_config_canv2axitbl(hw, 1);
	}

	return 0;
}


static irqreturn_t vh264_isr_thread_fn(struct vdec_s *vdec, int irq)
{
	int i;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)(vdec->private);
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	unsigned int dec_dpb_status = p_H264_Dpb->dec_dpb_status;
	u32 debug_tag;

	if (dec_dpb_status == H264_SLICE_HEAD_DONE ||
		p_H264_Dpb->dec_dpb_status == H264_CONFIG_REQUEST) {
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_START);
	}
	else if (dec_dpb_status == H264_PIC_DATA_DONE) {
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_PIC_DONE_START);
	}
	else if (dec_dpb_status == H264_SEI_DATA_READY)
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_SEI_START);
	else if (dec_dpb_status == H264_AUX_DATA_READY)
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_AUX_START);

#ifndef SEND_PARAM_WITH_REG
	if (!disable_multi_slice_irq)
		hw->cur_picture_slice_count = READ_VREG(SLICE_COUNT);
#endif

	dpb_print(hw, PRINT_FLAG_UCODE_EVT,
			"%s DPB_STATUS_REG: 0x%x, run(%d) last_state (%x) ERROR_STATUS_REG 0x%x, sb (0x%x 0x%x 0x%x) bitcnt 0x%x mby_mbx 0x%x slice_count %d\n",
			__func__,
			p_H264_Dpb->dec_dpb_status,
			run_count[DECODE_ID(hw)],
			hw->dec_result,
			READ_VREG(ERROR_STATUS_REG),
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP),
			READ_VREG(VIFF_BIT_CNT),
			READ_VREG(MBY_MBX),
			hw->cur_picture_slice_count);

	if (is_vdec_hevc_combine()) {
		int reset_bit = 0;
		if ((dec_dpb_status & 0xff) == H264_DECODE_ERROR_RESET) {
			if (dec_dpb_status & 0x100)
				reset_bit |= RESET_VLD_ERR;
			if (dec_dpb_status & 0x200)
				reset_bit |= RESET_MC_ERR;
			if (dec_dpb_status & 0x400)
				reset_bit |= RESET_DBLK_ERR;
			if (dec_dpb_status & 0x800)
				reset_bit |= RESET_IQIDCT_ERR;
			if (dec_dpb_status & 0x1000)
				reset_bit |= RESET_PIC_DC_ERR;

			if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T6X) {
				dpb_print(hw, PRINT_FLAG_ERRORFLAG_DBG,
					"error reset, stop decoding\n");
				hw->dec_result = DEC_RESULT_DONE;
				buf_ref_process_for_exception(hw);
				if (input_frame_based(vdec))
					vdec_v4l_post_error_frame_event(ctx);
				else
					vh264_report_pts(hw);
				vdec_schedule_work(&hw->work);
			} else {
				h264_idle_axi_reset(hw, "error reset", reset_bit);
				WRITE_VREG(DPB_STATUS_REG, 0);
			}

			return IRQ_HANDLED;
		} else if ((dec_dpb_status & 0xff) == H264_DECODE_INI_RESET) {
			if (dec_dpb_status & 0x100)
				reset_bit |= RESET_VLD_INI;
			if (dec_dpb_status & 0x200)
				reset_bit |= RESET_MC_INI;
			if (dec_dpb_status & 0x400)
				reset_bit |= RESET_DBLK_INI;
			if (dec_dpb_status & 0x800)
				reset_bit |= RESET_IQIDCT_INI;
			if (dec_dpb_status & 0x1000)
				reset_bit |= RESET_PIC_DC_INI;

			h264_idle_axi_reset(hw, "init reset", reset_bit);

			WRITE_VREG(DPB_STATUS_REG, 0);
			return IRQ_HANDLED;
		}
	} else {
		if (dec_dpb_status & 0xff00) {
			dpb_print(hw, 0, "dec_dpb_status error %x\n", dec_dpb_status);
			WRITE_VREG(DPB_STATUS_REG, 0);
			return IRQ_HANDLED;
		}
	}

	if (dec_dpb_status == H264_CONFIG_REQUEST) {
		unsigned short *p = (unsigned short *)hw->lmem_addr;
		for (i = 0; i < (RPM_END-RPM_BEGIN); i += 4) {
			int ii;
			for (ii = 0; ii < 4; ii++) {
				p_H264_Dpb->dpb_param.l.data[i+ii] = p[i+3-ii];
				if (dpb_is_debug(DECODE_ID(hw), RRINT_FLAG_RPM)) {
					if (((i + ii) & 0xf) == 0)
						dpb_print(hw, RRINT_FLAG_RPM, "%04x:", i);
					dpb_print_cont(hw, RRINT_FLAG_RPM, "%04x ", p[i+3-ii]);
					if (((i + ii + 1) & 0xf) == 0)
						dpb_print_cont(hw, RRINT_FLAG_RPM, "\n");
				}
			}
		}
		dpb_print_cont(hw, RRINT_FLAG_RPM, "\n");

		if (!h264_params_correct(hw, &p_H264_Dpb->dpb_param)) {
			hw->csd_error_flag = 1;
			hw->csd_restore_flag = true;
			hw->reset_bufmgr_flag = 1;
			hw->init_flag = 0;
			hw->dec_result = DEC_RESULT_ERROR_DATA;
			vdec_schedule_work(&hw->work);
			return IRQ_HANDLED;
		}

		if (vdec_stream_based(vdec)) {
			hw->csd_info_count++;
		}

		if (p_H264_Dpb->bitstream_restriction_flag !=
			((p_H264_Dpb->dpb_param.l.data[SPS_FLAGS2] >> 3) & 0x1)) {
			dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
				"p_H264_Dpb->bitstream_restriction_flag 0x%x, new 0x%x\n",
				p_H264_Dpb->bitstream_restriction_flag, ((p_H264_Dpb->dpb_param.l.data[SPS_FLAGS2] >> 3) & 0x1));
		}
		p_H264_Dpb->bitstream_restriction_flag =
			(p_H264_Dpb->dpb_param.l.data[SPS_FLAGS2] >> 3) & 0x1;
		p_H264_Dpb->num_reorder_frames =
			p_H264_Dpb->dpb_param.l.data[NUM_REORDER_FRAMES];
		p_H264_Dpb->max_dec_frame_buffering =
			p_H264_Dpb->dpb_param.l.data[MAX_BUFFER_FRAME];

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"H264_CONFIG_REQUEST: pdb %d, %d, %d\n",
			p_H264_Dpb->bitstream_restriction_flag,
			p_H264_Dpb->num_reorder_frames,
			p_H264_Dpb->max_dec_frame_buffering);
		hw->num_reorder_frames =
			p_H264_Dpb->num_reorder_frames;
		hw->max_dec_frame_buffering =
			p_H264_Dpb->max_dec_frame_buffering;

		/*get pixelaspect*/
		p_H264_Dpb->vui_status = p_H264_Dpb->dpb_param.l.data[VUI_STATUS];
		p_H264_Dpb->aspect_ratio_idc =
			p_H264_Dpb->dpb_param.l.data[ASPECT_RATIO_IDC];
		p_H264_Dpb->aspect_ratio_sar_width =
			p_H264_Dpb->dpb_param.l.data[ASPECT_RATIO_SAR_WIDTH];
		p_H264_Dpb->aspect_ratio_sar_height =
			p_H264_Dpb->dpb_param.l.data[ASPECT_RATIO_SAR_HEIGHT];

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"vui_status %d aspect_ratio_idc %d aspect_ratio_sar_width %d aspect_ratio_sar_height %d\n",
			p_H264_Dpb->vui_status,
			p_H264_Dpb->aspect_ratio_idc,
			p_H264_Dpb->aspect_ratio_sar_width,
			p_H264_Dpb->aspect_ratio_sar_height);

		aspect_ratio_set(hw, &hw->h264_ar, &ctx->height_aspect_ratio,
						&ctx->width_aspect_ratio);

		/*timing*/
		p_H264_Dpb->fixed_frame_rate_flag = p_H264_Dpb->dpb_param.l.data[FIXED_FRAME_RATE_FLAG];
		p_H264_Dpb->num_units_in_tick = p_H264_Dpb->dpb_param.l.data[NUM_UNITS_IN_TICK] |
			(p_H264_Dpb->dpb_param.l.data[NUM_UNITS_IN_TICK + 1] << 16);
		p_H264_Dpb->time_scale = p_H264_Dpb->dpb_param.l.data[TIME_SCALE] |
			(p_H264_Dpb->dpb_param.l.data[TIME_SCALE + 1] << 16);

		vui_config(hw);

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s VUI info\n", __func__);

		p_H264_Dpb->mSPS.profile_idc = (p_H264_Dpb->dpb_param.l.data[PROFILE_IDC_MMCO] >> 8) & 0xff;
		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s profile_idc %d\n", __func__, p_H264_Dpb->mSPS.profile_idc);

		/*crop*/
		p_H264_Dpb->chroma_format_idc = (p_H264_Dpb->dpb_param.l.data[MAX_REFERENCE_FRAME_NUM_IN_MEM]>>8 & 0x3);
		p_H264_Dpb->frame_crop_left_offset = p_H264_Dpb->dpb_param.l.data[FRAME_CROP_LEFT_OFFSET];
		p_H264_Dpb->frame_crop_right_offset =  p_H264_Dpb->dpb_param.l.data[FRAME_CROP_RIGHT_OFFSET];
		p_H264_Dpb->frame_crop_top_offset = p_H264_Dpb->dpb_param.l.data[FRAME_CROP_TOP_OFFSET];
		p_H264_Dpb->frame_crop_bottom_offset = p_H264_Dpb->dpb_param.l.data[FRAME_CROP_BOTTOM_OFFSET];

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"%s chroma_format_idc %d crop offset: left %d right %d top %d bottom %d\n",
		__func__, p_H264_Dpb->chroma_format_idc,
		p_H264_Dpb->frame_crop_left_offset,
		p_H264_Dpb->frame_crop_right_offset,
		p_H264_Dpb->frame_crop_top_offset,
		p_H264_Dpb->frame_crop_bottom_offset);

		p_H264_Dpb->bit_depth_luma = p_H264_Dpb->dpb_param.l.data[BIT_DEPTH_LUMA_MINUS8] + 8;
		p_H264_Dpb->bit_depth_chroma = p_H264_Dpb->dpb_param.l.data[BIT_DEPTH_CHROMA_MINUS8] + 8;

		dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
			"%s bit_depth_luma %d bit_depth_chroma %d\n",
			__func__,
			p_H264_Dpb->bit_depth_luma,
			p_H264_Dpb->bit_depth_chroma);

		WRITE_VREG(DPB_STATUS_REG, H264_ACTION_CONFIG_DONE);
		hw->reg_iqidct_control = READ_VREG(IQIDCT_CONTROL);
		hw->reg_iqidct_control_init_flag = 1;
		hw->dec_result = DEC_RESULT_CONFIG_PARAM;
#ifdef DETECT_WRONG_MULTI_SLICE
		/*restart check count and set 'unknown'*/
		dpb_print(hw, PRINT_FLAG_UCODE_EVT,
		"%s MULTI_SLICE_DETECT (check_count %d slice_count %d cur_slice_count %d flag %d), H264_CONFIG_REQUEST => restart check\n",
		__func__,
		hw->multi_slice_pic_check_count,
		hw->picture_slice_count,
		hw->cur_picture_slice_count,
		hw->multi_slice_pic_flag);

		hw->multi_slice_pic_check_count = 0;
		hw->multi_slice_pic_flag = 0;
		hw->picture_slice_count = 0;
#endif
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_END);
		vdec_schedule_work(&hw->work);
	} else if (dec_dpb_status == H264_SLICE_HEAD_DONE) {
		u16 data_high;
		u16 data_low;
		u32 video_signal;

		int slice_header_process_status = 0;
		int I_flag;
		int frame_num_gap = 0;
		union param dpb_param_bak;
		int overscan_info_present_appropriate_flag = 0;
		unsigned short *p = (unsigned short *)hw->lmem_addr;
		unsigned mb_width = hw->seq_info2 & 0xff;
		unsigned int mb_total = (hw->seq_info2 >> 8) & 0xffff;
		unsigned short first_mb_in_slice;
		unsigned int decode_mb_count, mby_mbx;
		struct StorablePicture *pic = p_H264_Dpb->mVideo.dec_picture;
		int multi_header_error_frame_flag = 0;
		hw->frmbase_cont_flag = 0;

		if (hw->csd_restore_flag == true) {
			if (hw->csd_restore_timeout_num >= 5) {
				hw->dec_result = DEC_RESULT_ERROR_DATA;
				vdec_schedule_work(&hw->work);
				return IRQ_HANDLED;
			}
		}

		if ((pic != NULL) && (pic->mb_aff_frame_flag == 1))
			first_mb_in_slice = p[FIRST_MB_IN_SLICE + 3] * 2;
		else
			first_mb_in_slice = p[FIRST_MB_IN_SLICE + 3];

#ifdef DETECT_WRONG_MULTI_SLICE
		if (disable_multi_slice_irq)
			hw->cur_picture_slice_count++;

		if ((hw->error_proc_policy & 0x10000) &&
			(hw->cur_picture_slice_count > 1) &&
			(first_mb_in_slice == 0) &&
			(hw->multi_slice_pic_flag == 0))
				hw->multi_slice_pic_check_count = 0;

		if ((hw->error_proc_policy & 0x10000) &&
			(hw->cur_picture_slice_count > 1) &&
			((hw->multi_slice_pic_flag == 1) ||
			((hw->multi_slice_pic_flag == 0) && (first_mb_in_slice == 0)))) {

			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s MULTI_SLICE_DETECT (check_count %d slice_count %d cur_slice_count %d flag %d), WRONG_MULTI_SLICE detected, insert picture\n",
			__func__,
			hw->multi_slice_pic_check_count,
			hw->picture_slice_count,
			hw->cur_picture_slice_count,
			hw->multi_slice_pic_flag);

			mby_mbx = READ_VREG(MBY_MBX);
			decode_mb_count = ((mby_mbx & 0xff) * mb_width +
					(((mby_mbx >> 8) & 0xff) + 1));

			if (first_mb_in_slice == decode_mb_count &&
				first_mb_in_slice != 0) {
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s first_mb_in_slice = %d \n",
				__func__, first_mb_in_slice);

				hw->multi_slice_pic_flag = 0;
				hw->multi_slice_pic_check_count = 0;
			} else if (hw->cur_picture_slice_count > hw->last_picture_slice_count) {
				multi_header_error_frame_flag = 1;
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"multi_header_error_frame set, cnt = %d, rp %x\n",
					hw->status_report_count, READ_VREG(VLD_MEM_VIFIFO_RP));

				vh264_pic_done_proc(vdec);

				if (hw->status_report_count > 1) {
					hw->multi_frame_in_run = 1;
					hw->dec_result = DEC_RESULT_AGAIN;
					vdec_schedule_work(&hw->work);
					return IRQ_HANDLED;
				}

				if (!is_there_free_buffer(vdec)) {
					dpb_print(hw, PRINT_FLAG_VDEC_STATUS, "dpb full, wait buffer\n");
					p_H264_Dpb->mVideo.pre_frame_num = hw->first_pre_frame_num;
					hw->last_picture_slice_count = hw->cur_picture_slice_count;
					hw->no_decoder_buffer_flag = 1;
					hw->dec_result = DEC_RESULT_AGAIN;
					vdec_schedule_work(&hw->work);
					return IRQ_HANDLED;
				}
				h264_reset_reinit_mmu(hw);
			} else {
				mutex_lock(&hw->pic_mutex);
				if (p_H264_Dpb->mVideo.dec_picture) {
					if (p_H264_Dpb->mVideo.dec_picture->colocated_buf_index >= 0) {
						release_colocate_buf(p_H264_Dpb,
						p_H264_Dpb->mVideo.dec_picture->colocated_buf_index);
						p_H264_Dpb->mVideo.dec_picture->colocated_buf_index = -1;
					}
				}

				mutex_unlock(&hw->pic_mutex);
				release_cur_decoding_buf(hw);
			}

			if (input_stream_based(vdec) && !have_free_buf_spec(vdec, false)) {
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS, "next slice no free buf\n");
				p_H264_Dpb->mVideo.pre_frame_num = hw->first_pre_frame_num;
				hw->last_picture_slice_count = hw->cur_picture_slice_count;
				hw->no_decoder_buffer_flag = 1;
				hw->dec_result = DEC_RESULT_AGAIN;
				vdec_schedule_work(&hw->work);
				return IRQ_HANDLED;
			}
		}
#endif
		hw->reg_iqidct_control = READ_VREG(IQIDCT_CONTROL);
		hw->reg_iqidct_control_init_flag = 1;
		hw->reg_vcop_ctrl_reg = READ_VREG(VCOP_CTRL_REG);
		hw->reg_rv_ai_mb_count = READ_VREG(RV_AI_MB_COUNT);
		hw->vld_dec_control = READ_VREG(VLD_DECODE_CONTROL);
		if (input_frame_based(vdec) &&
			frmbase_cont_bitlevel2 != 0 &&
			READ_VREG(VIFF_BIT_CNT) <
			frmbase_cont_bitlevel2 &&
			hw->get_data_count >= 0x70000000) {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s H264_SLICE_HEAD_DONE with small bitcnt %d, goto empty_proc\n",
			__func__,
			READ_VREG(VIFF_BIT_CNT));

			goto empty_proc;
		}

#ifdef SEND_PARAM_WITH_REG
		for (i = 0; i < (RPM_END-RPM_BEGIN); i++) {
			unsigned int data32;
			do {
				data32 = READ_VREG(RPM_CMD_REG);
			} while ((data32&0x10000) == 0);
			p_H264_Dpb->dpb_param.l.data[i] = data32 & 0xffff;
			WRITE_VREG(RPM_CMD_REG, 0);
		}
#else
		dpb_param_bak = p_H264_Dpb->dpb_param;
		ATRACE_COUNTER(hw->trace.decode_header_time_name, TRACE_HEADER_RPM_START);
		for (i = 0; i < (RPM_VALUE_END-RPM_BEGIN); i += 4) {
			int ii;

			for (ii = 0; ii < 4; ii++) {
				p_H264_Dpb->dpb_param.l.data[i+ii] = p[i+3-ii];
				if (dpb_is_debug(DECODE_ID(hw), RRINT_FLAG_RPM)) {
					if (((i + ii) & 0xf) == 0)
						dpb_print(hw, RRINT_FLAG_RPM, "%04x:", i);
					dpb_print_cont(hw, RRINT_FLAG_RPM, "%04x ", p[i+3-ii]);
					if (((i + ii + 1) & 0xf) == 0)
						dpb_print_cont(hw, RRINT_FLAG_RPM, "\n");
				}
			}
		}
		dpb_print_cont(hw, RRINT_FLAG_RPM, "\n");
		ATRACE_COUNTER(hw->trace.decode_header_time_name, TRACE_HEADER_RPM_END);
#endif

		if (hw->metadata_config_flag & THUMBNAIL_MODE_FLAG) {
			int dec_res_available = -1;
			dec_res_available = check_dec_res_available(vdec, hw->chunk->size, mb_width * 16, mb_total/mb_width * 16);
			if (dec_res_available != true) {
				dpb_print(hw, 0, "i_oversize, post unsupport\n");
				hw->dec_result = DEC_RESULT_ERROR_DATA;
				vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_UNSUPPORT);
				vdec_schedule_work(&hw->work);
				return IRQ_HANDLED;
			}
		}

#ifdef DETECT_WRONG_MULTI_SLICE
		if (p_H264_Dpb->mVideo.dec_picture &&
				hw->multi_slice_pic_flag == 2 &&
				(dpb_param_bak.l.data[FIRST_MB_IN_SLICE] > p_H264_Dpb->dpb_param.l.data[FIRST_MB_IN_SLICE])) {
			dpb_print(hw, 0,
				"decode next pic, save before, SLICE_TYPE BAK %d, SLICE_TYPE %d, FIRST_MB_IN_SLICE BAK %d, FIRST_MB_IN_SLICE %d\n",
					dpb_param_bak.l.data[SLICE_TYPE], p_H264_Dpb->dpb_param.l.data[SLICE_TYPE],
					dpb_param_bak.l.data[FIRST_MB_IN_SLICE], p_H264_Dpb->dpb_param.l.data[FIRST_MB_IN_SLICE]);
			vh264_pic_done_proc(vdec);
		}
#endif

		data_low = p_H264_Dpb->dpb_param.l.data[VIDEO_SIGNAL_LOW];
		data_high = p_H264_Dpb->dpb_param.l.data[VIDEO_SIGNAL_HIGH];

		video_signal = (data_high << 16) | data_low;
		hw->video_signal_from_vui =
					((video_signal & 0xffff) << 8) |
					((video_signal & 0xff0000) >> 16) |
					((video_signal & 0x3f000000));

		overscan_info_present_appropriate_flag = p_H264_Dpb->dpb_param.l.data[OVERSCAN_INFO_PRESENT_APPROPRIATE_FLAG];
		if (overscan_info_present_appropriate_flag & OVERSCAN_INFO_ENABLE) {
			hw->overscan_info_present_flag = (overscan_info_present_appropriate_flag & OVERSCAN_INFO_PRESENT) >> 1;
			hw->overscan_appropriate_flag = overscan_info_present_appropriate_flag & OVERSCAN_APPROPRIATE;
		}

		/* When the matrix_coefficients, transfer_characteristics and colour_primaries
		 * syntax elements are absent, their values shall be presumed to be equal to 2
		 */
		if ((hw->video_signal_from_vui & 0x1000000) == 0) {
			hw->video_signal_from_vui = hw->video_signal_from_vui & 0xff000000;
			hw->video_signal_from_vui = hw->video_signal_from_vui | 0x20202;
		}

		if (ctx->signal_type_info.signal_type != hw->video_signal_from_vui) {
			ctx->signal_type_info.signal_type = hw->video_signal_from_vui;
			ctx->signal_type_info.timestamp = ctx->current_timestamp;
			vdec_v4l_post_event(ctx, V4L2_EVENT_REPORT_SIGNAL_TYPE);
		}

		if (hw->sei_need_parse == true) {
			parse_sei_data(hw, hw->sei_data_buf, hw->sei_data_len, true, NULL);
			if (hw->unsupport_format) {
				hw->dec_result = DEC_RESULT_ERROR_DATA;
				vdec_schedule_work(&hw->work);
				vdec_v4l_post_error_event(hw->v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
				return IRQ_HANDLED;
			}
		}

		if (hw->config_bufmgr_done == 0) {
			hw->dec_result = DEC_RESULT_DONE;
			if (input_frame_based(vdec)) {
				vdec_v4l_post_error_frame_event(ctx);
			} else {
				if (p_H264_Dpb) {
					u32 offset_lo, offset_hi;
					u32 offset;
					struct checkoutptsoffset pts_st;
					offset_lo  = p_H264_Dpb->dpb_param.l.data[OFFSET_DELIMITER_LO];
					offset_hi  = p_H264_Dpb->dpb_param.l.data[OFFSET_DELIMITER_HI];

					offset = offset_lo | offset_hi << 16;

					if (!ctx->pts_serves_ops->cal_offset(ctx->ptsserver_id, offset, &pts_st)) {
						ctx->current_timestamp = pts_st.pts_64;
						dpb_print(hw, PRINT_FLAG_UCODE_EVT, "pts cal_offset current pts:0x%x pts_64:%llx\n", pts_st.pts, pts_st.pts_64);
					} else {
						dpb_print(hw, 0, "pts cal_offset fail\n");
						ctx->current_timestamp = 0;
					}
					vdec_v4l_post_error_frame_event(ctx);
				} else {
					dpb_print(hw, 0, "p_H264_Dpb is null\n");
				}
			}

			vdec_schedule_work(&hw->work);
			dpb_print(hw,
				PRINT_FLAG_UCODE_EVT,
				"config_bufmgr not done, discard frame\n");
			return IRQ_HANDLED;
		} else if ((hw->first_i_policy & 0x3) != 0) {
			unsigned char is_i_slice =
				(p_H264_Dpb->dpb_param.l.data[SLICE_TYPE]
					== I_Slice)
				? 1 : 0;
			unsigned char is_idr =
			((p_H264_Dpb->dpb_param.dpb.NAL_info_mmco & 0x1f)
				== 5);
			if ((hw->first_i_policy & 0x3) == 0x3)
				is_i_slice = is_idr;
			if (!is_i_slice) {
				if (hw->has_i_frame == 0) {
					amvdec_stop();
					vdec->mc_loaded = 0;
					hw->dec_result = DEC_RESULT_DONE;
					if (input_frame_based(vdec))
						vdec_v4l_post_error_frame_event(ctx);
					else
						vh264_report_pts(hw);
					vdec_schedule_work(&hw->work);
					dpb_print(hw,
						PRINT_FLAG_UCODE_EVT,
						"has_i_frame is 0, discard none I(DR) frame silce_type %d is_idr %d\n", p_H264_Dpb->dpb_param.l.data[SLICE_TYPE], is_idr);
					return IRQ_HANDLED;
				}
			} else {
				if (hw->skip_frame_count < 0 || is_idr) {
					/* second I */
					hw->dec_flag &= (~NODISP_FLAG);
					hw->skip_frame_count = 0;
				}
				if (hw->has_i_frame == 0 &&
					(!is_idr)) {
					int skip_count =
						(hw->first_i_policy >> 8) & 0xff;
					/* first I (not IDR) */
					if ((hw->first_i_policy & 0x3) == 2)
						hw->skip_frame_count =
							-1 - skip_count;
					else
						hw->skip_frame_count =
							skip_count;
					if (hw->skip_frame_count != 0)
						hw->dec_flag |= NODISP_FLAG;
				}
			}
		}
		dpb_print(hw, PRINT_FLAG_UCODE_EVT,
			"current dpb index %d, poc %d, top/bot poc (%d,%d)\n",
			p_H264_Dpb->dpb_param.dpb.current_dpb_index,
			val(p_H264_Dpb->dpb_param.dpb.frame_pic_order_cnt),
			val(p_H264_Dpb->dpb_param.dpb.top_field_pic_order_cnt),
			val(p_H264_Dpb->dpb_param.dpb.top_field_pic_order_cnt));
		I_flag = (p_H264_Dpb->dpb_param.l.data[SLICE_TYPE] == I_Slice)
			? I_FLAG : 0;

		if (hw->i_only & 0x2)
			flush_dpb(p_H264_Dpb);

		if ((hw->i_only & 0x2) && (!(I_flag & I_FLAG))) {
				hw->data_flag = NULL_FLAG;
				goto pic_done_proc;
		}
		slice_header_process_status =
			h264_slice_header_process(p_H264_Dpb, &frame_num_gap);
		if (hw->mmu_enable)
			hevc_sao_set_slice_type(hw,
				slice_header_process_status,
					hw->dpb.mSlice.idr_flag);

		if (slice_header_process_status == -1) {
			if (!multi_header_error_frame_flag) {
				if (p_H264_Dpb->mVideo.dec_picture &&
					p_H264_Dpb->mVideo.dec_picture->buf_spec_num  != -1)
				buf_ref_process_for_exception(hw);
				if (input_frame_based(vdec))
					vdec_v4l_post_error_frame_event(ctx);
				else
					vh264_report_pts(hw);
			} else
				hw->dpb.cur_idx = INVALID_IDX;
			amvdec_stop();
			hw->dec_result = DEC_RESULT_DONE;
			vdec_schedule_work(&hw->work);
			return IRQ_HANDLED;
		}

		if (is_vdec_hevc_combine()) {
			if (slice_header_process_status == 1) {
				if (READ_VREG(MBY_MBX))
					h264_idle_axi_reset(hw, "new_pic_err",
						RESET_IQIDCT_ERR | RESET_MC_ERR | RESET_DBLK_ERR | RESET_PIC_DC_ERR);
				else
					h264_idle_axi_reset(hw, "new_pic",
						RESET_IQIDCT_INI | RESET_MC_INI | RESET_DBLK_INI);
			}
		}

		mutex_lock(&hw->pic_mutex);
		if (p_H264_Dpb->mVideo.dec_picture) {
			int cfg_ret = 0;
			bool field_pic_flag = false;
			unsigned mby_mbx = READ_VREG(MBY_MBX);
			struct StorablePicture *p =
				p_H264_Dpb->mVideo.dec_picture;

			if ((hw->sei_need_parse == true) && (p->buf_spec_num >= 0)) {
				parse_sei_data(hw, hw->sei_data_buf, hw->sei_data_len, true, &hw->buffer_spec[p->buf_spec_num]);
				if (hw->unsupport_format) {
					hw->dec_result = DEC_RESULT_ERROR_DATA;
					vdec_schedule_work(&hw->work);
					vdec_v4l_post_error_event(hw->v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
					return IRQ_HANDLED;
				}
			}

			if (slice_header_process_status == 1) {
				if (!p_H264_Dpb->mSPS.frame_mbs_only_flag) {
					field_pic_flag =
						(p_H264_Dpb->mSlice.structure == TOP_FIELD ||
						p_H264_Dpb->mSlice.structure == BOTTOM_FIELD) ?
						true : false;
				}

				vdec_set_profile_level(vdec, p_H264_Dpb->mSPS.profile_idc,
					p_H264_Dpb->mSPS.level_idc);

				if (!field_pic_flag && (((p_H264_Dpb->mSPS.profile_idc == BASELINE) &&
					(p_H264_Dpb->dec_dpb_size < 2)) ||
					(((unsigned long)(hw->vh264_amstream_dec_info
						.param)) & 0x8) || hw->low_latency_mode & 0x8)) {
					p_H264_Dpb->fast_output_enable =
					H264_OUTPUT_MODE_FAST;
				}
				else
					p_H264_Dpb->fast_output_enable
							= fast_output_enable;
				if (hw->enable_fence)
					p_H264_Dpb->fast_output_enable = H264_OUTPUT_MODE_FAST;

				hw->data_flag = I_flag;
				if ((p_H264_Dpb->dpb_param.dpb.NAL_info_mmco & 0x1f) == 5)
					hw->data_flag |= IDR_FLAG;
				if ((p_H264_Dpb->dpb_param.l.data[FIRST_MB_IN_SLICE]) && !mby_mbx) {
					p->data_flag |= ERROR_FLAG;
					dpb_print(hw,
						PRINT_FLAG_VDEC_STATUS,
						"one slice error in muulti-slice  first_mb 0x%x mby_mbx 0x%x  slice_type %d\n",
						p_H264_Dpb->dpb_param.l.
						data[FIRST_MB_IN_SLICE],
						READ_VREG(MBY_MBX),
						 p->slice_type);
				}
				dpb_print(hw,
				PRINT_FLAG_VDEC_STATUS,
				"==================> frame count %d to skip %d\n",
				hw->decode_pic_count+1,
				hw->skip_frame_count);
				} else if (hw->error_proc_policy & 0x100){
					unsigned decode_mb_count =
						((mby_mbx & 0xff) * hw->mb_width +
						(((mby_mbx >> 8) & 0xff) + 1));
					if (decode_mb_count <
						((p_H264_Dpb->dpb_param.l.data[FIRST_MB_IN_SLICE]) *
						(1 + p->mb_aff_frame_flag)) && decode_mb_count) {
						dpb_print(hw,
						PRINT_FLAG_VDEC_STATUS,
						"Error detect! first_mb 0x%x mby_mbx 0x%x decode_mb 0x%x\n",
						p_H264_Dpb->dpb_param.l.
						data[FIRST_MB_IN_SLICE],
						READ_VREG(MBY_MBX),
						decode_mb_count);
						p->data_flag |= ERROR_FLAG;
					}
				}

			if ((!I_flag && (frame_num_gap == FrameNumGap_Normal) && !p_H264_Dpb->long_term_reference_flag)
				|| (frame_num_gap == FrameNumGap_Loop)) {
				if (!(hw->error_proc_policy & 0x800000)) {
					if (fence_ignore_gap_error && hw->low_latency_mode && hw->enable_fence) {
						dpb_print(hw,
							PRINT_FLAG_VDEC_STATUS,
							"frame number gap %d error, but low_latency_mode(%d) enable_fence(%d), so not mark error frame\n",
							frame_num_gap, hw->low_latency_mode, hw->enable_fence);
					} else {
						hw->data_flag |= ERROR_FLAG;
						p_H264_Dpb->mVideo.dec_picture->data_flag |= ERROR_FLAG;
						dpb_print(hw, 0, "frame number gap %d error\n", frame_num_gap);
					}
				}
			}

			if (hw->error_proc_policy & 0x400) {
				int ret = dpb_check_ref_list_error(p_H264_Dpb);
				if (ret != 0) {
					hw->reflist_error_count ++;
					dpb_print(hw, 0,
						"reference list error %d frame count %d to skip %d reflist_error_count %d\n",
						ret,
						hw->decode_pic_count+1,
						hw->skip_frame_count,
						hw->reflist_error_count);

					p_H264_Dpb->mVideo.dec_picture->data_flag = NODISP_FLAG;
					if (((hw->error_proc_policy & 0x80)
						&& ((hw->dec_flag &
							NODISP_FLAG) == 0)) ||(hw->reflist_error_count > 50)) {
						mutex_unlock(&hw->pic_mutex);
						buf_ref_process_for_exception(hw);
						if (input_frame_based(vdec))
							vdec_v4l_post_error_frame_event(ctx);
						else
							vh264_report_pts(hw);
						hw->reset_bufmgr_flag = 1;
						hw->reflist_error_count = 0;
						amvdec_stop();
						vdec->mc_loaded = 0;
						hw->dec_result = DEC_RESULT_DONE;
						vdec_schedule_work(&hw->work);
						return IRQ_HANDLED;
					}
				} else
					hw->reflist_error_count = 0;
			}
			if ((hw->error_proc_policy & 0x800) && (!(hw->i_only & 0x2))
				&& p_H264_Dpb->dpb_error_flag != 0) {
				dpb_print(hw, 0,
					"dpb error %d\n",
					p_H264_Dpb->dpb_error_flag);
				hw->data_flag |= ERROR_FLAG;
				p_H264_Dpb->mVideo.dec_picture->data_flag |= ERROR_FLAG;
				if ((hw->error_proc_policy & 0x80) &&
					((hw->dec_flag & NODISP_FLAG) == 0)) {
					mutex_unlock(&hw->pic_mutex);
					buf_ref_process_for_exception(hw);
					if (input_frame_based(vdec))
						vdec_v4l_post_error_frame_event(ctx);
					else
						vh264_report_pts(hw);
					hw->reset_bufmgr_flag = 1;
					amvdec_stop();
					vdec->mc_loaded = 0;
					hw->dec_result = DEC_RESULT_DONE;
					vdec_schedule_work(&hw->work);
					return IRQ_HANDLED;
				}
			}
			ATRACE_COUNTER(hw->trace.decode_header_time_name, TRACE_HEADER_REGISTER_START);
			cfg_ret = config_decode_buf(hw, p_H264_Dpb->mVideo.dec_picture);
			ATRACE_COUNTER(hw->trace.decode_header_time_name, TRACE_HEADER_REGISTER_END);
			if (cfg_ret < 0) {
				dpb_print(hw, PRINT_FLAG_ERROR,
					"config_decode_buf fail (%d)\n",
					cfg_ret);
				if (hw->error_proc_policy & 0x2) {
					mutex_unlock(&hw->pic_mutex);
					if (input_frame_based(vdec))
						vdec_v4l_post_error_frame_event(ctx);
					else
						vh264_report_pts(hw);
					release_cur_decoding_buf(hw);
					hw->reset_bufmgr_flag = 1;
					hw->dec_result = DEC_RESULT_DONE;
					vdec_schedule_work(&hw->work);
					return IRQ_HANDLED;
				} else
					hw->data_flag |= ERROR_FLAG;
				p_H264_Dpb->mVideo.dec_picture->data_flag |= ERROR_FLAG;
			}
		}
		mutex_unlock(&hw->pic_mutex);
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_HEAD_END);

		if (slice_header_process_status == 1)
			WRITE_VREG(DPB_STATUS_REG, H264_ACTION_DECODE_NEWPIC);
		else
			WRITE_VREG(DPB_STATUS_REG, H264_ACTION_DECODE_SLICE);
		hw->last_mby_mbx = 0;
		hw->last_vld_level = 0;
		start_process_time(hw);
		vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_DECODER_START, CORE_MASK_VDEC_1);
	} else if (dec_dpb_status == H264_PIC_DATA_DONE
		||((dec_dpb_status == H264_DATA_REQUEST) && input_frame_based(vdec))) {
#ifdef DETECT_WRONG_MULTI_SLICE
				dpb_print(hw, PRINT_FLAG_UCODE_EVT,
				"%s MULTI_SLICE_DETECT (check_count %d slice_count %d cur_slice_count %d flag %d), H264_PIC_DATA_DONE\n",
				__func__,
				hw->multi_slice_pic_check_count,
				hw->picture_slice_count,
				hw->cur_picture_slice_count,
				hw->multi_slice_pic_flag);

				if (hw->multi_slice_pic_check_count < check_slice_num) {
					hw->multi_slice_pic_check_count++;
					if (hw->cur_picture_slice_count !=
						hw->picture_slice_count) {
						/*restart check count and set 'unknown'*/
						hw->multi_slice_pic_check_count = 0;
						hw->multi_slice_pic_flag = 0;
					}
					hw->picture_slice_count =
						hw->cur_picture_slice_count;
				} else if (hw->multi_slice_pic_check_count >= check_slice_num) {
					if (hw->picture_slice_count > 1)
						hw->multi_slice_pic_flag = 2;
					else
						hw->multi_slice_pic_flag = 1;
				}
#endif

pic_done_proc:
		if (dec_dpb_status == H264_PIC_DATA_DONE)
			vdec_profile(vdec, VDEC_PROFILE_DECODED_FRAME, CORE_MASK_VDEC_1);
		if ((dec_dpb_status == H264_SEARCH_BUFEMPTY) ||
			(dec_dpb_status == H264_DECODE_BUFEMPTY) ||
			(dec_dpb_status == H264_DECODE_TIMEOUT) ||
			(!is_multi_frames(hw) && (dec_dpb_status == H264_DATA_REQUEST) && input_frame_based(vdec))) {
			if (((hw->error_proc_policy & 0x20000) &&
				!vh264_is_mb_decode_complete(hw, hw->mb_count_threshold))) {
				hw->data_flag |= ERROR_FLAG;
				mutex_lock(&hw->pic_mutex);
				if (hw->dpb.mVideo.dec_picture)
					hw->dpb.mVideo.dec_picture->data_flag |= ERROR_FLAG;
				mutex_unlock(&hw->pic_mutex);

				dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
					"%s, mark err_frame\n", __func__);
			}

			if (hw->dpb.mVideo.dec_picture == NULL)
				vdec_v4l_post_error_frame_event(ctx);
		}
		if (dec_dpb_status == H264_DECODE_TIMEOUT &&
			hw->mmu_enable && !is_vdec_hevc_combine()) {
			amhevc_stop();
			CLEAR_VREG_MASK(VLD_MEM_VIFIFO_CONTROL, 1 << 1);
			hevc_reset_core(vdec);
		}
		vh264_pic_done_proc(vdec);

		if (hw->frmbase_cont_flag) {
			h264_mmu_box_free_idx_tail(hw);
			bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);
			if (one_packet_multi_frames_multi_run) {
				u32 bitcnt;

				/*do not DEC_RESULT_GET_DATA*/
				hw->get_data_count = 0x7fffffff;
				decode_frame_count[DECODE_ID(hw)]++;
				ctx->decoder_status_info.decoder_count++;
				if (p_H264_Dpb->mSlice.slice_type == I_SLICE) {
					hw->gvs.i_decoded_frames++;
				} else if (p_H264_Dpb->mSlice.slice_type == P_SLICE) {
					hw->gvs.p_decoded_frames++;
				} else if (p_H264_Dpb->mSlice.slice_type == B_SLICE) {
					hw->gvs.b_decoded_frames++;
				}

				bitcnt = READ_VREG(VIFF_BIT_CNT);
				hw->reserved_byte = bitcnt >> 3;
				hw->consume_byte = hw->chunk_size - hw->reserved_byte;

				dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
					"%s, size 0x%x, consume_byte 0x%x, reserved_byte 0x%x\n", __func__,
					hw->chunk_size, hw->consume_byte, hw->reserved_byte);
			} else {
				if (!have_free_buf_spec(vdec, false)) {
					hw->dec_result = DEC_RESULT_NEED_MORE_BUFFER;
					vdec_schedule_work(&hw->work);
					return IRQ_HANDLED;
				}
				/*do not DEC_RESULT_GET_DATA*/
				hw->get_data_count = 0x7fffffff;
				WRITE_VREG(DPB_STATUS_REG, H264_ACTION_SEARCH_HEAD);
				decode_frame_count[DECODE_ID(hw)]++;
				ctx->decoder_status_info.decoder_count++;

				if (p_H264_Dpb->mSlice.slice_type == I_SLICE) {
					hw->gvs.i_decoded_frames++;
				} else if (p_H264_Dpb->mSlice.slice_type == P_SLICE) {
					hw->gvs.p_decoded_frames++;
				} else if (p_H264_Dpb->mSlice.slice_type == B_SLICE) {
					hw->gvs.b_decoded_frames++;
				}
				start_process_time(hw);
				return IRQ_HANDLED;
			}
		}
		amvdec_stop();
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s %s decode slice count %d, out_crc:0x%x\n",
			__func__,
			(dec_dpb_status == H264_PIC_DATA_DONE) ?
			"H264_PIC_DATA_DONE" :
			(dec_dpb_status == H264_FIND_NEXT_PIC_NAL) ?
			"H264_FIND_NEXT_PIC_NAL" : "H264_FIND_NEXT_DVEL_NAL",
			hw->decode_pic_count, READ_VREG(MDEC_CRCW));
		if (hw->kpi_first_i_decoded == 0) {
			hw->kpi_first_i_decoded = 1;
			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"[vdec_kpi][%s] First I frame decoded.\n", __func__);
		}
		hw->dec_result = DEC_RESULT_DONE;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		if (vdec->slave &&
			dec_dpb_status == H264_FIND_NEXT_DVEL_NAL) {
			struct vdec_h264_hw_s *hw_el =
			 (struct vdec_h264_hw_s *)(vdec->slave->private);
			hw_el->got_valid_nal = 0;
			hw->switch_dvlayer_flag = 1;
		} else if (vdec->master &&
			dec_dpb_status == H264_FIND_NEXT_PIC_NAL) {
			struct vdec_h264_hw_s *hw_bl =
			 (struct vdec_h264_hw_s *)(vdec->master->private);
			hw_bl->got_valid_nal = 0;
			hw->switch_dvlayer_flag = 1;
		} else {
			hw->switch_dvlayer_flag = 0;
			hw->got_valid_nal = 1;
		}
#endif
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_EDN);

		hw->dec_result = DEC_RESULT_DONE;
		if (hw->frmbase_cont_flag && one_packet_multi_frames_multi_run) {
			hw->dec_result = DEC_RESULT_UNFINISH;
		}
		vh264_work_implement(hw, vdec, 0);
		return IRQ_HANDLED;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	} else if (
			(dec_dpb_status == H264_FIND_NEXT_PIC_NAL) ||
			(dec_dpb_status == H264_FIND_NEXT_DVEL_NAL)) {
		goto pic_done_proc;
#endif
	} else if (dec_dpb_status == H264_AUX_DATA_READY) {
		if (READ_VREG(H264_AUX_DATA_SIZE) != 0) {
			if (dpb_is_debug(DECODE_ID(hw),
				PRINT_FLAG_SEI_DETAIL))
				dump_aux_buf(hw);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			if (vdec_frame_based(vdec)) {
				if (hw->last_dec_picture)
					set_aux_data(hw, hw->last_dec_picture, 0, 0, NULL);
			} else if (vdec->dolby_meta_with_el || vdec->slave) {
				if (hw->last_dec_picture)
					set_aux_data(hw, hw->last_dec_picture, 0, 0, NULL);
			} else {
				if (vdec->master) {
						struct vdec_h264_hw_s *hw_bl =
						(struct vdec_h264_hw_s *)
						(vdec->master->private);
					if (hw_bl->last_dec_picture != NULL) {
						set_aux_data(hw_bl, hw_bl->last_dec_picture, 0, 1, hw);
					}
					set_aux_data(hw, hw->last_dec_picture, 0, 2, NULL);
				}
			}
#else
			if (hw->last_dec_picture)
				set_aux_data(hw, hw->last_dec_picture, 0, 0, NULL);
#endif
		}
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		hw->switch_dvlayer_flag = 0;
		hw->got_valid_nal = 1;
#endif
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s H264_AUX_DATA_READY\n", __func__);
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_EDN);
		hw->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&hw->work);
	} else if (
			(dec_dpb_status == H264_SEARCH_BUFEMPTY) ||
			(dec_dpb_status == H264_DECODE_BUFEMPTY) ||
			(dec_dpb_status == H264_DECODE_TIMEOUT)) {

			if (dec_dpb_status == H264_DECODE_TIMEOUT) {
				bool head_timeout_flag = 0;
				unsigned short *p = (unsigned short *)hw->lmem_addr;
				p_H264_Dpb->dpb_param.l.data[H264_HW_TIMER_STATUS] = p[H264_HW_TIMER_STATUS ^ 0x3];
				head_timeout_flag = p_H264_Dpb->dpb_param.l.data[H264_HW_TIMER_STATUS] & 0x1;

				dpb_print(hw,
					PRINT_FLAG_ERROR, "%s decoder timeout status:%s\n", __func__,
					head_timeout_flag ? "HEAD" :"PIC");
			}

			if ((hw->csd_restore_flag == true) && (dec_dpb_status == H264_DECODE_TIMEOUT))
				hw->csd_restore_timeout_num++;

empty_proc:
		if ((hw->error_proc_policy & 0x40000) &&
			((dec_dpb_status == H264_DECODE_TIMEOUT) ||
			((dec_dpb_status == H264_DECODE_BUFEMPTY) && input_frame_based(vdec)) ||
			(((!is_multi_frames(hw) && (dec_dpb_status == H264_SEARCH_BUFEMPTY)) && input_frame_based(vdec)))))
			goto pic_done_proc;
		if (!hw->frmbase_cont_flag)
			release_cur_decoding_buf(hw);
		else
			buf_ref_process_for_exception(hw);

		if (input_frame_based(vdec) ||
			(READ_VREG(VLD_MEM_VIFIFO_LEVEL) > 0x200)) {
			if (h264_debug_flag &
				DISABLE_ERROR_HANDLE) {
				dpb_print(hw,
				PRINT_FLAG_ERROR,
					"%s decoding error, level 0x%x\n",
					__func__,
					READ_VREG(VLD_MEM_VIFIFO_LEVEL));
				goto send_again;
			}
			amvdec_stop();
			vdec->mc_loaded = 0;
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s %s\n", __func__,
				(dec_dpb_status == H264_SEARCH_BUFEMPTY) ?
				"H264_SEARCH_BUFEMPTY" :
				(dec_dpb_status == H264_DECODE_BUFEMPTY) ?
				"H264_DECODE_BUFEMPTY" :
				(dec_dpb_status == H264_DECODE_TIMEOUT) ?
				"H264_DECODE_TIMEOUT" :
				"OTHER");
			hw->dec_result = DEC_RESULT_DONE;

			if (dec_dpb_status == H264_SEARCH_BUFEMPTY)
				hw->search_dataempty_num++;
			else if (dec_dpb_status == H264_DECODE_TIMEOUT) {
				hw->decode_timeout_num++;
				if (hw->error_proc_policy & 0x4000) {
					hw->data_flag |= ERROR_FLAG;
					if ((p_H264_Dpb->last_dpb_status == H264_DECODE_TIMEOUT) ||
						(p_H264_Dpb->last_dpb_status == H264_PIC_DATA_DONE) ||
						((p_H264_Dpb->last_dpb_status == H264_SLICE_HEAD_DONE) &&
						 (p_H264_Dpb->mSlice.slice_type != B_SLICE))) {
						 dpb_print(hw,
							PRINT_FLAG_ERROR, "%s last dpb status 0x%x need bugmgr reset \n",
							p_H264_Dpb->last_dpb_status, __func__);
							hw->reset_bufmgr_flag = 1;
					}
				}
			} else if (dec_dpb_status == H264_DECODE_BUFEMPTY)
				hw->decode_dataempty_num++;
			if (!hw->frmbase_cont_flag)
				hw->data_flag |= ERROR_FLAG;

			vdec_schedule_work(&hw->work);
		} else {
#ifdef DETECT_WRONG_MULTI_SLICE
			if (hw->error_proc_policy & 0x10000) {
				p_H264_Dpb->mVideo.pre_frame_num = hw->first_pre_frame_num;
			}
			hw->last_picture_slice_count = hw->cur_picture_slice_count;
			buf_ref_process_for_exception(hw);
#endif

			if ((dec_dpb_status == H264_SEARCH_BUFEMPTY) ||
				(dec_dpb_status == H264_DECODE_BUFEMPTY))
				hw->next_again_flag = 1;

send_again:
			hw->dec_result = DEC_RESULT_AGAIN;
			vdec_schedule_work(&hw->work);
		}
	} else if (dec_dpb_status == H264_DATA_REQUEST) {
		if (input_frame_based(vdec)) {
			dpb_print(hw,
			PRINT_FLAG_VDEC_STATUS,
			"%s H264_DATA_REQUEST (%d)\n",
			__func__, hw->get_data_count);
			hw->dec_result = DEC_RESULT_GET_DATA;
			hw->reg_iqidct_control = READ_VREG(IQIDCT_CONTROL);
			hw->reg_iqidct_control_init_flag = 1;
			hw->get_data_start_time = jiffies;
			hw->get_data_count++;
			if (hw->get_data_count >= frame_max_data_packet)
				goto empty_proc;
			buf_ref_process_for_exception(hw);
			if (input_frame_based(vdec))
				vdec_v4l_post_error_frame_event(ctx);
			vdec_schedule_work(&hw->work);
		} else
			goto empty_proc;
	} else if (dec_dpb_status == H264_DECODE_OVER_SIZE) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);

		vdec_v4l_post_error_event(ctx, DECODER_WARNING_DATA_ERROR);
		dpb_print(hw, 0,
			"vmh264 decode oversize !!\n");
		if (input_frame_based(vdec))
			vdec_v4l_post_error_frame_event(ctx);
		else
			vh264_report_pts(hw);
		release_cur_decoding_buf(hw);
		hw->data_flag |= ERROR_FLAG;
		hw->stat |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
		hw->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&hw->work);
		return IRQ_HANDLED;
	} else if (dec_dpb_status == H264_SEI_DATA_READY) {
		int aux_data_len;
		aux_data_len =
			(READ_VREG(H264_AUX_DATA_SIZE) >> 16) << 4;

		if (aux_data_len > SEI_DATA_SIZE) {
				dpb_print(hw, PRINT_FLAG_ERROR,
					"sei data size more than 4K: %d, discarded it\n",
					hw->sei_itu_data_len);
				hw->sei_itu_data_len = 0;
		}

		if (aux_data_len != 0) {
			u8 *trans_data_buf;
			u8 *sei_data_buf;
			u8 swap_byte;

			trans_data_buf = (u8 *)hw->aux_addr;

			dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
				"%s: sei data size: %d, aux_data_len: %d\n",
				__func__, hw->sei_data_len, aux_data_len);

			if (trans_data_buf[7] == AUX_TAG_SEI) {
				int left_len;
				unsigned short *p = (unsigned short *)hw->lmem_addr;
				unsigned short first_mb_in_slice;
				struct StorablePicture *pic = p_H264_Dpb->mVideo.dec_picture;

				if ((pic != NULL) && (pic->mb_aff_frame_flag == 1))
					first_mb_in_slice = p[FIRST_MB_IN_SLICE + 3] * 2;
				else
					first_mb_in_slice = p[FIRST_MB_IN_SLICE + 3];

				if ((first_mb_in_slice == 0) && (hw->sei_need_parse == false)) {
					hw->sei_data_len = 0;
					hw->sei_itu_data_len = 0;
				}

				sei_data_buf = (u8 *)hw->sei_data_buf
							+ hw->sei_data_len;
				left_len = SEI_DATA_SIZE - hw->sei_data_len;
				if (aux_data_len/2 <= left_len) {
					for (i = 0; i < aux_data_len/2; i++)
						sei_data_buf[i]
							= trans_data_buf[i*2];

					aux_data_len = aux_data_len >> 1;
					for (i = 0; i < aux_data_len; i = i+4) {
						swap_byte = sei_data_buf[i];
						sei_data_buf[i]
							= sei_data_buf[i+3];
						sei_data_buf[i+3] = swap_byte;

						swap_byte = sei_data_buf[i+1];
						sei_data_buf[i+1]
							= sei_data_buf[i+2];
						sei_data_buf[i+2] = swap_byte;
					}

					for (i = aux_data_len-1; i >= 0; i--)
						if (sei_data_buf[i] != 0)
							break;

					hw->sei_data_len += i+1;

					if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_SEI_DETAIL)) {
						u8 *tmp = hw->sei_data_buf;
						dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
							"%s: sei_data_len: %d, \n",	__func__, hw->sei_data_len);
						for (i = 0; i < hw->sei_data_len; i++) {
							if ((i & 0xf) == 0)
								dpb_print(hw, 0, "%02x ", tmp[i]);
							else
								dpb_print_cont(hw, 0, "%02x ", tmp[i]);
							if (((i + 1) & 0xf) == 0)
								dpb_print_cont(hw, 0, "\n");
						}
						dpb_print_cont(hw, 0, "\n");
					}
					hw->sei_need_parse = true;
				} else
					dpb_print(hw,
						PRINT_FLAG_ERROR,
						"sei data size %d and more than left space: %d, discarded it\n",
						hw->sei_itu_data_len,
						left_len);
			}
		}
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_THREAD_EDN);
		WRITE_VREG(DPB_STATUS_REG, H264_SEI_DATA_DONE);
		start_process_time(hw);
		return IRQ_HANDLED;
	}

	/* ucode debug */
	debug_tag = READ_VREG(DEBUG_REG1);
	if (debug_tag & 0x10000) {
		unsigned short *p = (unsigned short *)hw->lmem_addr;

		dpb_print(hw, 0,
			"LMEM<tag %x>:\n", debug_tag);
		for (i = 0; i < 0x400; i += 4) {
			int ii;
			if ((i & 0xf) == 0)
				dpb_print_cont(hw, 0,
					"%03x: ", i);
			for (ii = 0; ii < 4; ii++)
				dpb_print_cont(hw, 0,
					"%04x ", p[i+3-ii]);
			if (((i+ii) & 0xf) == 0)
				dpb_print_cont(hw, 0,
					"\n");
		}
		dpb_print_cont(hw, 0, "\n");
		if (((udebug_pause_pos & 0xffff)
			== (debug_tag & 0xffff)) &&
			(udebug_pause_decode_idx == 0 ||
			udebug_pause_decode_idx ==
			hw->decode_pic_count) &&
			(udebug_pause_val == 0 ||
			udebug_pause_val == READ_VREG(DEBUG_REG2))) {
			udebug_pause_pos &= 0xffff;
			hw->ucode_pause_pos = udebug_pause_pos;
		}
		else if (debug_tag & 0x20000)
			hw->ucode_pause_pos = 0xffffffff;
		if (!hw->ucode_pause_pos) {
			start_process_time(hw);
			WRITE_VREG(DEBUG_REG1, 0);
		}
	} else if (debug_tag != 0) {
		dpb_print(hw, PRINT_FLAG_UCODE_EVT,
			"dbg%x: %x\n", debug_tag,
			READ_VREG(DEBUG_REG2));
		if (((udebug_pause_pos & 0xffff)
			== (debug_tag & 0xffff)) &&
			(udebug_pause_decode_idx == 0 ||
			udebug_pause_decode_idx ==
			hw->decode_pic_count) &&
			(udebug_pause_val == 0 ||
			udebug_pause_val == READ_VREG(DEBUG_REG2))) {
			udebug_pause_pos &= 0xffff;
			hw->ucode_pause_pos = udebug_pause_pos;
		}
		if (!hw->ucode_pause_pos) {
			start_process_time(hw);
			WRITE_VREG(DEBUG_REG1, 0);
		}
	}
	/**/
	return IRQ_HANDLED;
}

static irqreturn_t vh264_isr(struct vdec_s *vdec, int irq)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)(vdec->private);
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	ulong flags;

	if (!hw)
		return IRQ_HANDLED;

	flags = h264_timeout_lock(hw);
	WRITE_VREG(ASSIST_MBOX1_CLR_REG, 1);

	reset_process_time(hw);

	if (hw->timeout_flag) {
		h264_timeout_unlock(hw, flags);
		return IRQ_HANDLED;
	}

	h264_timeout_unlock(hw, flags);

	if (hw->eos) {
		start_process_time(hw);
		return IRQ_HANDLED;
	}

	p_H264_Dpb->vdec = vdec;
	p_H264_Dpb->hw = hw;
	p_H264_Dpb->dec_dpb_status = READ_VREG(DPB_STATUS_REG);
	if (p_H264_Dpb->dec_dpb_status == H264_PIC_DATA_DONE) {
		vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_DECODER_PIC_END, CORE_MASK_VDEC_1);
	} else if (p_H264_Dpb->dec_dpb_status == H264_SLICE_HEAD_DONE) {
		vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_DECODER_HEADER_END, CORE_MASK_VDEC_1);
	}

	if (p_H264_Dpb->dec_dpb_status == H264_SLICE_HEAD_DONE ||
		p_H264_Dpb->dec_dpb_status == H264_CONFIG_REQUEST) {
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_HEAD_DONE);
	}
	else if (p_H264_Dpb->dec_dpb_status == H264_PIC_DATA_DONE) {
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_PIC_DONE);
	}
	else if (p_H264_Dpb->dec_dpb_status == H264_SEI_DATA_READY)
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_SEI_DONE);
	else if (p_H264_Dpb->dec_dpb_status == H264_AUX_DATA_READY)
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_AUX_DONE);

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_2, p_H264_Dpb->dec_dpb_status);

	if ((p_H264_Dpb->dec_dpb_status == H264_SLICE_HEAD_DONE) ||
		(p_H264_Dpb->dec_dpb_status == H264_AUX_DATA_READY) ||
		(p_H264_Dpb->dec_dpb_status == H264_SEI_DATA_READY) ||
		(p_H264_Dpb->dec_dpb_status == H264_CONFIG_REQUEST)) {
		if (hw->multi_frame_in_run) {
			if (hw->status_report_count) {
				hw->status_report_count--;

				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"dec_status 0x%x, multi_frame_in_run, count %d, rp %x\n",
					p_H264_Dpb->dec_dpb_status, hw->status_report_count, READ_VREG(VLD_MEM_VIFIFO_RP));

				if (hw->status_report_count) {
					if (p_H264_Dpb->dec_dpb_status == H264_CONFIG_REQUEST) { // not drop data when isr 0x11, because the slice header has been decoded partly
						WRITE_VREG(DPB_STATUS_REG, H264_ACTION_CONFIG_DONE);
						WRITE_VREG(AV_SCRATCH_0, (hw->max_reference_size<<24) |
							(hw->dpb.mDPB.size<<16) | (hw->dpb.mDPB.size<<8));
						start_process_time(hw);
						return IRQ_HANDLED;
					} else {
						hw->dec_result = DEC_RESULT_DONE;  //drop dec_again header data;
						vdec_schedule_work(&hw->work);
						return IRQ_HANDLED;
					}
				}
			}
			hw->multi_frame_in_run = 0;
		}
		hw->status_report_count++;   //cur slice need count after clr status_report_count to 0
	} else if (p_H264_Dpb->dec_dpb_status == H264_PIC_DATA_DONE ||
		p_H264_Dpb->dec_dpb_status == H264_DECODE_TIMEOUT ||
		p_H264_Dpb->dec_dpb_status == H264_SEARCH_BUFEMPTY ||
		p_H264_Dpb->dec_dpb_status == H264_DECODE_BUFEMPTY)
		hw->status_report_count = 0;

	if (p_H264_Dpb->dec_dpb_status == H264_WRRSP_REQUEST) {
		if (hw->mmu_enable)
			hevc_sao_wait_done(hw);
		WRITE_VREG(DPB_STATUS_REG, H264_WRRSP_DONE);
		start_process_time(hw);
		return IRQ_HANDLED;
	}
	ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_ISR_END);
	return IRQ_WAKE_THREAD;

}

static void timeout_process(struct vdec_h264_hw_s *hw)
{
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	hw->timeout_num++;

	dpb_print(hw,
		PRINT_FLAG_ERROR, "%s decoder timeout, pc 0x%x, status 0x%x\n",
		__func__, READ_VREG(MPC_E), READ_VREG(DPB_STATUS_REG));

	amvdec_stop();
	vdec->mc_loaded = 0;
	if (hw->mmu_enable && !is_vdec_hevc_combine()) {
		amhevc_stop();
	}
	vdec_v4l_post_error_event(ctx, DECODER_WARNING_DECODER_TIMEOUT);

	hw->dec_result = DEC_RESULT_TIMEOUT;
	hw->data_flag |= ERROR_FLAG;
	if (hw->error_proc_policy & 0x100000) {
		if (hw->ip_field_error_count > 0)
			hw->ip_field_error_count = 0;
	}

	if (hw->csd_restore_flag == true)
		hw->csd_restore_timeout_num++;

	vdec_schedule_work(&hw->timeout_work);
}

static void dump_bufspec(struct vdec_h264_hw_s *hw,
	const char *caller)
{
	int i;

	if (((h264_debug_flag & PRINT_FLAG_DUMP_BUFSPEC) == 0)
		&& strcmp(caller, "vmh264_dump_state"))
		return ;

	dpb_print(hw, 0, "%s in %s:\n", __func__, caller);
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		if (hw->buffer_spec[i].used == -1)
			continue;
#ifdef CONFIG_AM_VDEC_DV
		dpb_print(hw, 0,
			"bufspec (%d): used %d adr 0x%x(%lx) canvas(%d) vf_ref(%d) el_exist %d\n",
			i, hw->buffer_spec[i].used,
			hw->buffer_spec[i].buf_adr,
			hw->buffer_spec[i].cma_alloc_addr,
			hw->buffer_spec[i].canvas_pos,
			hw->buffer_spec[i].vf_ref,
			hw->buffer_spec[i].dv_enhance_exist
			);
#else
		dpb_print(hw, 0,
			"bufspec (%d): used %d adr 0x%x(%lx) canvas(%d) vf_ref(%d)\n",
			i, hw->buffer_spec[i].used,
			hw->buffer_spec[i].buf_adr,
			hw->buffer_spec[i].cma_alloc_addr,
			hw->buffer_spec[i].canvas_pos,
			hw->buffer_spec[i].vf_ref
			);
#endif
	}

}

static void vmh264_dump_state(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)(vdec->private);
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	dpb_print(hw, 0, "====== %s\n", __func__);
	dpb_print(hw, 0,
		"width/height (%d/%d), num_reorder_frames %d dec_dpb_size %d dpb size(bufspec count) %d max_reference_size(collocate count) %d i_only %d signal_type 0x%x send_err %d\n",
		hw->frame_width,
		hw->frame_height,
		hw->num_reorder_frames,
		hw->dpb.dec_dpb_size,
		hw->dpb.mDPB.size,
		hw->max_reference_size,
		hw->i_only,
		hw->video_signal_type,
		hw->send_error_frame_flag
		);

	dpb_print(hw, 0,
		"is_framebase(%d), eos %d, state 0x%x, dec_result 0x%x dec_frm %d disp_frm %d run %d not_run_ready %d input_empty %d bufmgr_reset_cnt %d error_frame_count = %d, drop_frame_count = %d\n",
		input_frame_based(vdec),
		hw->eos,
		hw->stat,
		hw->dec_result,
		decode_frame_count[DECODE_ID(hw)],
		display_frame_count[DECODE_ID(hw)],
		run_count[DECODE_ID(hw)],
		not_run_ready[DECODE_ID(hw)],
		input_empty[DECODE_ID(hw)],
		hw->reset_bufmgr_count,
		hw->gvs.error_frame_count,
		hw->gvs.drop_frame_count
		);

#ifdef DETECT_WRONG_MULTI_SLICE
		dpb_print(hw, 0,
		"MULTI_SLICE_DETECT (check_count %d slice_count %d cur_slice_count %d flag %d)\n",
		hw->multi_slice_pic_check_count,
		hw->picture_slice_count,
		hw->cur_picture_slice_count,
		hw->multi_slice_pic_flag);
#endif

	dpb_print(hw, 0,
	"%s, newq(%d/%d), dispq(%d/%d) vf prepare/get/put (%d/%d/%d), free_spec(%d), initdon(%d), used_size(%d/%d), unused_fr_dpb(%d)  fast_output_enable %x \n",
	__func__,
	kfifo_len(&hw->newframe_q),
	VF_POOL_SIZE,
	kfifo_len(&hw->display_q),
	VF_POOL_SIZE,
	hw->vf_pre_count,
	hw->vf_get_count,
	hw->vf_put_count,
	is_there_free_buffer(vdec),
	p_H264_Dpb->mDPB.init_done,
	p_H264_Dpb->mDPB.used_size, p_H264_Dpb->mDPB.size,
	is_there_unused_frame_from_dpb(&p_H264_Dpb->mDPB),
	p_H264_Dpb->fast_output_enable
	);

	dump_dpb(&p_H264_Dpb->mDPB, 1);
	dump_pic(p_H264_Dpb);
	dump_bufspec(hw, __func__);

	dpb_print(hw, 0,
		"DPB_STATUS_REG=0x%x\n",
		READ_VREG(DPB_STATUS_REG));
	dpb_print(hw, 0,
		"MPC_E=0x%x\n",
		READ_VREG(MPC_E));
	dpb_print(hw, 0,
		"H264_DECODE_MODE=0x%x\n",
		READ_VREG(H264_DECODE_MODE));
	dpb_print(hw, 0,
		"MBY_MBX=0x%x\n",
		READ_VREG(MBY_MBX));
	dpb_print(hw, 0,
		"H264_DECODE_SIZE=0x%x\n",
		READ_VREG(H264_DECODE_SIZE));
	dpb_print(hw, 0,
		"VIFF_BIT_CNT=0x%x\n",
		READ_VREG(VIFF_BIT_CNT));
	dpb_print(hw, 0,
		"VLD_MEM_VIFIFO_LEVEL=0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_LEVEL));
	dpb_print(hw, 0,
		"VLD_MEM_VIFIFO_WP=0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_WP));
	dpb_print(hw, 0,
		"VLD_MEM_VIFIFO_RP=0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_RP));
	dpb_print(hw, 0,
		"PARSER_VIDEO_RP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_rp));
	dpb_print(hw, 0,
		"PARSER_VIDEO_WP=0x%x\n",
		STBUF_READ(&vdec->vbuf, get_wp));

	if (input_frame_based(vdec) &&
		dpb_is_debug(DECODE_ID(hw), PRINT_FRAMEBASE_DATA)) {
		int jj;
		if (hw->chunk && hw->chunk->block &&
			hw->chunk_size > 0) {
			u8 *data = NULL;

			if (!hw->chunk->block->is_mapped)
				data = codec_mm_vmap(hw->chunk->block->start +
					hw->chunk_offset, hw->chunk_size);
			else
				data = ((u8 *)hw->chunk->block->start_virt)
					+ hw->chunk_offset;

			dpb_print(hw, 0,
				"frame data size 0x%x\n",
				hw->chunk_size);
			for (jj = 0; jj < hw->chunk_size; jj++) {
				if ((jj & 0xf) == 0)
					dpb_print(hw,
					PRINT_FRAMEBASE_DATA,
						"%06x:", jj);
				dpb_print_cont(hw,
				PRINT_FRAMEBASE_DATA,
					"%02x ", data[jj]);
				if (((jj + 1) & 0xf) == 0)
					dpb_print_cont(hw,
					PRINT_FRAMEBASE_DATA,
						"\n");
			}
			dpb_print_cont(hw, PRINT_FRAMEBASE_DATA, "\n");
			if (!hw->chunk->block->is_mapped)
				codec_mm_unmap_phyaddr(data);
		}
	}
}


static void check_timer_func(struct timer_list *timer)
{
	struct vdec_h264_hw_s *hw = container_of(timer,
		struct vdec_h264_hw_s, check_timer);
	int error_skip_frame_count = error_skip_count & 0xfff;
	unsigned int timeout_val = decode_timeout_val;
	ulong flags;

	if (timeout_val != 0 &&
		hw->no_error_count < error_skip_frame_count)
		timeout_val = errordata_timeout_val;
	if ((h264_debug_cmd & 0x100) != 0 &&
		DECODE_ID(hw) == (h264_debug_cmd & 0xff)) {
		hw->dec_result = DEC_RESULT_DONE;
		vdec_schedule_work(&hw->work);
		dpb_print(hw, 0, "vdec %d is forced to be disconnected\n",
			h264_debug_cmd & 0xff);
		h264_debug_cmd = 0;
		return;
	}
	if ((h264_debug_cmd & 0x200) != 0 &&
		DECODE_ID(hw) == (h264_debug_cmd & 0xff)) {
		dpb_print(hw, 0, "vdec %d is forced to reset bufmgr\n",
			h264_debug_cmd & 0xff);
		hw->reset_bufmgr_flag = 1;
		h264_debug_cmd = 0;
		return;
	}

	if (radr != 0) {
		if (rval != 0) {
			WRITE_VREG(radr, rval);
			dpb_print(hw, 0, "WRITE_VREG(%x,%x)\n", radr, rval);
		} else
			dpb_print(hw, 0, "READ_VREG(%x)=%x\n", radr, READ_VREG(radr));
		rval = 0;
		radr = 0;
	}

	flags = h264_timeout_lock(hw);
	if (((h264_debug_flag & DISABLE_ERROR_HANDLE) == 0) &&
		(timeout_val > 0) &&
		(hw->start_process_time > 0) &&
		((1000 * (jiffies - hw->start_process_time) / HZ)
			> timeout_val)
	) {
		u32 dpb_status = READ_VREG(DPB_STATUS_REG);
		u32 mby_mbx = READ_VREG(MBY_MBX);
		if ((dpb_status == H264_ACTION_DECODE_NEWPIC) ||
			(dpb_status == H264_ACTION_CONFIG_DONE) ||
			(dpb_status == H264_ACTION_DECODE_SLICE) ||
			(dpb_status == H264_SEI_DATA_DONE) ||
			(dpb_status == H264_STATE_SEARCH_HEAD) ||
			(dpb_status == H264_SLICE_HEAD_DONE) ||
			(dpb_status == H264_SEI_DATA_READY)) {
			if (h264_debug_flag & DEBUG_TIMEOUT_DEC_STAT)
				dpb_print(hw, 0, "%s dpb_status = 0x%x last_mby_mbx = %u mby_mbx = %u\n",
				__func__, dpb_status, hw->last_mby_mbx, mby_mbx);

			if (hw->last_mby_mbx == mby_mbx) {
				if (hw->decode_timeout_count > 0)
					hw->decode_timeout_count--;
				if (hw->decode_timeout_count == 0)
				{
					hw->timeout_flag = TIMEOUT_PROC;
				}
			} else
				start_process_time(hw);
		} else if (is_in_parsing_state(dpb_status)) {
			if (hw->last_vld_level ==
				READ_VREG(VLD_MEM_VIFIFO_LEVEL)) {
				if (hw->decode_timeout_count > 0)
					hw->decode_timeout_count--;
				if (hw->decode_timeout_count == 0)
				{
					hw->timeout_flag = TIMEOUT_PROC;
				}
			}
		}
		hw->last_vld_level =
			READ_VREG(VLD_MEM_VIFIFO_LEVEL);
		hw->last_mby_mbx = mby_mbx;
	}
	h264_timeout_unlock(hw, flags);

	if (hw->timeout_flag == TIMEOUT_PROC) {
		reset_process_time(hw);
		timeout_process(hw);
		hw->timeout_flag = TIMEOUT_DONE;
	}

	if ((hw->ucode_pause_pos != 0) &&
		(hw->ucode_pause_pos != 0xffffffff) &&
		udebug_pause_pos != hw->ucode_pause_pos) {
		hw->ucode_pause_pos = 0;
		WRITE_VREG(DEBUG_REG1, 0);
	}

	mod_timer(&hw->check_timer, jiffies + CHECK_INTERVAL);
}

static int dec_status(struct vdec_s *vdec, struct vdec_info *vstatus)
{
	u32 ar, ar_tmp;
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	int vf_dur = ctx->duration;

	if (!hw)
		return -1;

	vstatus->frame_width = hw->frame_width;
	vstatus->frame_height = hw->frame_height;
	if (hw->error_frame_width &&
		hw->error_frame_height) {
		vstatus->frame_width = hw->error_frame_width;
		vstatus->frame_height = hw->error_frame_height;
	}

	vf_dur = vf_dur ? vf_dur : hw->v4l_duration ? hw->v4l_duration : hw->frame_dur;
	if (vf_dur != 0) {
		vstatus->frame_dur = vf_dur;
		vstatus->frame_rate = 96000 / vf_dur;
	}
	else
		vstatus->frame_rate = -1;
	vstatus->error_count = hw->gvs.error_frame_count;
	vstatus->status = hw->stat;
	if (hw->h264_ar == 0x3ff)
		ar_tmp = div_u64((256ULL * hw->frame_height * hw->height_aspect_ratio),
				(hw->frame_width * hw->width_aspect_ratio));
	else
		ar_tmp = hw->h264_ar;
	ar = min_t(u32,
			ar_tmp,
			DISP_RATIO_ASPECT_RATIO_MAX);
	vstatus->ratio_control =
		ar << DISP_RATIO_ASPECT_RATIO_BIT;
	vstatus->bit_rate = hw->gvs.bit_rate;
	vstatus->error_frame_count = hw->gvs.error_frame_count;
	vstatus->drop_frame_count = hw->gvs.drop_frame_count;
	vstatus->frame_count = decode_frame_count[DECODE_ID(hw)];
	vstatus->i_decoded_frames = hw->gvs.i_decoded_frames;
	vstatus->i_lost_frames = hw->gvs.i_lost_frames;
	vstatus->i_concealed_frames = hw->gvs.i_concealed_frames;
	vstatus->p_decoded_frames = hw->gvs.p_decoded_frames;
	vstatus->p_lost_frames = hw->gvs.p_lost_frames;
	vstatus->p_concealed_frames = hw->gvs.p_concealed_frames;
	vstatus->b_decoded_frames = hw->gvs.b_decoded_frames;
	vstatus->b_lost_frames = hw->gvs.b_lost_frames;
	vstatus->b_concealed_frames = hw->gvs.b_concealed_frames;
	vdec->vdec_info_statistic.bit_depth = 8; //Only supports 8 bit
	vdec->vdec_info_statistic.is_interlace = hw->is_interlace;
	snprintf(vstatus->vdec_name, sizeof(vstatus->vdec_name),
		"%s-%02d", DRIVER_NAME, hw->id);

	return 0;
}

static int vh264_hw_ctx_restore(struct vdec_h264_hw_s *hw)
{
	int i, j;
	struct aml_vcodec_ctx * v4l2_ctx = hw->v4l2_ctx;
	hw->frmbase_cont_flag = 0;

	if (h264_debug_flag & 0x40000000) {
		/* if (1) */
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s, reset register\n", __func__);

		while (READ_VREG(DCAC_DMA_CTRL) & 0x8000)
			;
		while (READ_VREG(LMEM_DMA_CTRL) & 0x8000)
			;    /* reg address is 0x350 */


		WRITE_VREG(DOS_SW_RESET0, (1<<7) | (1<<6) | (1<<4));
		WRITE_VREG(DOS_SW_RESET0, 0);

		READ_VREG(DOS_SW_RESET0);
		READ_VREG(DOS_SW_RESET0);
		READ_VREG(DOS_SW_RESET0);

		WRITE_VREG(DOS_SW_RESET0, (1<<7) | (1<<6) | (1<<4));
		WRITE_VREG(DOS_SW_RESET0, 0);

		WRITE_VREG(DOS_SW_RESET0, (1<<9) | (1<<8));
		WRITE_VREG(DOS_SW_RESET0, 0);

		READ_VREG(DOS_SW_RESET0);
		READ_VREG(DOS_SW_RESET0);
		READ_VREG(DOS_SW_RESET0);

		WRITE_VREG(POWER_CTL_VLD,
			READ_VREG(POWER_CTL_VLD) | (0 << 10) |
				(1 << 9) | (1 << 6));
	} else {
		WRITE_VREG(POWER_CTL_VLD,
			READ_VREG(POWER_CTL_VLD) |
				(0 << 10) | (1 << 9) | (1 << 6));
	}
	/* disable PSCALE for hardware sharing */
	WRITE_VREG(PSCALE_CTRL, 0);

	/* clear mailbox interrupt */
	WRITE_VREG(ASSIST_MBOX1_CLR_REG, 1);

	/* enable mailbox interrupt */
	WRITE_VREG(ASSIST_MBOX1_MASK, 1);

#ifdef NV21
	SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1<<17);
#endif
	{
		struct vdec_s *vdec = hw_to_vdec(hw);
		if (vdec->is_scatter_input_mode) {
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
	}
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

	SET_VREG_MASK(MDEC_PIC_DC_CTRL, 0xbf << 24);
	CLEAR_VREG_MASK(MDEC_PIC_DC_CTRL, 0xbf << 24);

	CLEAR_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 31);
	if (hw->mmu_enable) {
		SET_VREG_MASK(MDEC_PIC_DC_MUX_CTRL, 1<<31);
		/* sw reset to extif hardware */
		SET_VREG_MASK(MDEC_EXTIF_CFG1, 1<<30);
		CLEAR_VREG_MASK(MDEC_EXTIF_CFG1, 1<<30);
	} else {
		CLEAR_VREG_MASK(MDEC_PIC_DC_MUX_CTRL, 1 << 31);
		WRITE_VREG(MDEC_EXTIF_CFG1, 0);
	}

	WRITE_VREG(MDEC_PIC_DC_THRESH, 0x404038aa);

#ifdef VDEC_DW
	if ((get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_T7) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2)) {
		if (IS_VDEC_DW(hw)) {
			u32 data = ((1   << 30) |(1   <<  0) |(1   <<  8));

			if (IS_VDEC_DW(hw) == 2)
				data |= (1   <<  9);
			WRITE_VREG(MDEC_DOUBLEW_CFG0, data); /* Double Write Enable*/
		}
	}
#endif
	if (hw->dpb.mDPB.size > 0) {
		WRITE_VREG(AV_SCRATCH_7, (hw->max_reference_size << 24) |
			(hw->dpb.mDPB.size << 16) |
			(hw->dpb.mDPB.size << 8));

		for (j = 0; j < hw->dpb.mDPB.size; j++) {
			i = get_buf_spec_by_canvas_pos(hw, j);
			if (i < 0)
				break;

			if (!hw->mmu_enable &&
				hw->buffer_spec[i].cma_alloc_addr)
				config_decode_canvas(hw, i);
			if (hw->mmu_enable && get_double_write_mode(hw))
				config_decode_canvas_ex(hw, i);
		}
		if (!hw->mmu_enable && is_vdec_hevc_combine()) {
			WRITE_VREG(HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR, 0x1);
			config_canvas_hevc(hw);
		}
	} else {
		WRITE_VREG(AV_SCRATCH_0, 0);
		WRITE_VREG(AV_SCRATCH_9, 0);
	}

	if (hw->init_flag == 0)
		WRITE_VREG(DPB_STATUS_REG, 0);
	else
		WRITE_VREG(DPB_STATUS_REG, H264_ACTION_DECODE_START);

	WRITE_VREG(FRAME_COUNTER_REG, hw->decode_pic_count);
	WRITE_VREG(AV_SCRATCH_8, hw->buf_offset);
	if (!fw_tee_enabled())
		WRITE_VREG(AV_SCRATCH_G, hw->mc_dma_handle);
	WRITE_VREG(AV_SCRATCH_F, (hw->save_reg_f & 0xffffffc3) |
		((error_recovery_mode_in & 0x1) << 4));

	CLEAR_VREG_MASK(AV_SCRATCH_F, 1 << 6);

	WRITE_VREG(LMEM_DUMP_ADR, (u32)hw->lmem_phy_addr);
	if (hw->mmu_enable)
		vdec_mmu_prefix_config(PREFIX_ADDR(hw->lmem_phy_addr));
	else
		vdec_prefix_config(PREFIX_ADDR(hw->lmem_phy_addr));


	WRITE_VREG(MDEC_PIC_DC_THRESH, 0x404038aa);

	WRITE_VREG(DEBUG_REG1, 0x1);//reuse in ucode_compatibility,//bit0:csd check
	WRITE_VREG(DEBUG_REG2, 0);

	/*Because CSD data is not found at playback start,
	  the IQIDCT_CONTROL register is not saved,
	  the initialized value 0x200 of IQIDCT_CONTROL is set*/
	if (hw->init_flag && (hw->reg_iqidct_control_init_flag == 0))
		WRITE_VREG(IQIDCT_CONTROL, 0x200);

	if (hw->reg_iqidct_control)
		WRITE_VREG(IQIDCT_CONTROL, hw->reg_iqidct_control);
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"IQIDCT_CONTROL = 0x%x, DEBUG_REG1 0x%x\n",
		READ_VREG(IQIDCT_CONTROL), READ_VREG(DEBUG_REG1));

	if (hw->reg_vcop_ctrl_reg)
		WRITE_VREG(VCOP_CTRL_REG, hw->reg_vcop_ctrl_reg);
	if (hw->vld_dec_control)
		WRITE_VREG(VLD_DECODE_CONTROL, hw->vld_dec_control);
	return 0;
}

static int vmh264_set_trickmode(struct vdec_s *vdec, unsigned long trickmode)
{
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)vdec->private;
	if (i_only_flag & 0x100)
		return 0;
	if (trickmode == TRICKMODE_I)
		hw->i_only = 0x3;
	else if (trickmode == TRICKMODE_NONE)
		hw->i_only = 0x0;
	return 0;
}

static unsigned char amvdec_enable_flag;
static void vh264_local_init(struct vdec_h264_hw_s *hw, int flush_flag, bool is_reset)
{
	int i;
	hw->init_flag = 0;
	hw->first_sc_checked= 0;
	hw->eos = 0;
	hw->valve_count = 0;
	if (!flush_flag)
		hw->config_bufmgr_done = 0;
	hw->start_process_time = 0;
	hw->has_i_frame = 0;
	hw->no_error_count = 0xfff;
	hw->no_error_i_count = 0xf;

	hw->dec_flag = 0;
	hw->data_flag = 0;
	hw->skip_frame_count = 0;
	hw->reg_iqidct_control = 0;
	hw->reg_iqidct_control_init_flag = 0;
	hw->reg_vcop_ctrl_reg = 0;
	hw->reg_rv_ai_mb_count = 0;
	hw->vld_dec_control = 0;
	hw->decode_timeout_count = 0;
	hw->no_mem_count = 0;
	hw->vh264_ratio = hw->vh264_amstream_dec_info.ratio;

	hw->vh264_rotation = (((unsigned long)
		hw->vh264_amstream_dec_info.param) >> 16) & 0xffff;

	hw->frame_prog = 0;
	if (!flush_flag) {
		hw->frame_width = hw->vh264_amstream_dec_info.width;
		hw->frame_height = hw->vh264_amstream_dec_info.height;
	}
	hw->frame_dur = hw->v4l_duration ? hw->v4l_duration :
		hw->vh264_amstream_dec_info.rate;
	hw->pts_outside = ((unsigned long)
			hw->vh264_amstream_dec_info.param) & 0x01;
	hw->sync_outside = ((unsigned long)
			hw->vh264_amstream_dec_info.param & 0x02) >> 1;
	hw->use_idr_framerate = ((unsigned long)
			hw->vh264_amstream_dec_info.param & 0x04) >> 2;
	hw->max_refer_buf = !(((unsigned long)
			hw->vh264_amstream_dec_info.param & 0x10) >> 4);
	if (hw->frame_dur < 96000/960) {
		/*more than 960fps,it should not be a correct value,
		 *give default 30fps
		 */
		hw->frame_dur = 96000/30;
	}

	hw->unstable_pts = (((unsigned long) hw->vh264_amstream_dec_info.param & 0x40) >> 6);

	hw->first_i_policy = first_i_policy;

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"H264 sysinfo: %dx%d duration=%d, pts_outside=%d\n",
		hw->frame_width, hw->frame_height, hw->frame_dur, hw->pts_outside);
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"sync_outside=%d, use_idr_framerate=%d, is_used_v4l: %d\n",
		hw->sync_outside, hw->use_idr_framerate, hw->is_used_v4l);

	if (i_only_flag & 0x100)
		hw->i_only = i_only_flag & 0xff;
	if (hw->i_only)
		hw->dpb.first_insert_frame = FirstInsertFrm_SKIPDONE;

	if ((unsigned long) hw->vh264_amstream_dec_info.param
		& 0x08)
		hw->no_poc_reorder_flag = 1;

	error_recovery_mode_in = 1; /*ucode control?*/
	if (hw->error_proc_policy & 0x80000000)
		hw->send_error_frame_flag = hw->error_proc_policy & 0x1;
	else if ((unsigned long) hw->vh264_amstream_dec_info.param & 0x20)
		hw->send_error_frame_flag = 0; /*Don't display mark err frames*/

	if (!is_reset) {
		INIT_KFIFO(hw->display_q);
		INIT_KFIFO(hw->newframe_q);
		INIT_KFIFO(hw->avbc_display_q);

		for (i = 0; i < VF_POOL_SIZE; i++) {
			const struct vframe_s *vf = &(hw->vfpool[hw->cur_pool][i]);
			hw->vfpool[hw->cur_pool][i].index = -1; /* VF_BUF_NUM; */
			hw->vfpool[hw->cur_pool][i].bufWidth = 1920;
			kfifo_put(&hw->newframe_q, vf);
		}
	}

	hw->duration_from_pts_done = 0;

	hw->p_last_vf = NULL;
	hw->vh264_stream_switching_state = SWITCHING_STATE_OFF;
	hw->hevc_cur_buf_idx = 0xffff;

	return;
}

static void ucode_copy(void *mc_cpu_addr, char *data)
{
	/*header*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_HEADER,
		data + 0x4000, MC_SWAP_SIZE);
	/*data*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_DATA,
		data + 0x2000, MC_SWAP_SIZE);
	/*mmco*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_MMCO,
		data + 0x6000, MC_SWAP_SIZE);
	/*list*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_LIST,
		data + 0x3000, MC_SWAP_SIZE);
	/*slice*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_SLICE,
		data + 0x5000, MC_SWAP_SIZE);
	/*main*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_MAIN,
		data, 0x2000);
	/*data*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_MAIN + 0x2000,
		data + 0x2000, 0x1000);
	/*slice*/
	memcpy((u8 *)mc_cpu_addr + MC_OFFSET_MAIN + 0x3000,
		data + 0x5000, 0x1000);
}

static s32 vh264_init(struct vdec_h264_hw_s *hw)
{
	int size = -1;
	int fw_size = 0x1000 * 16;
	struct firmware_s *fw = NULL;

	/* timer init */
	timer_setup(&hw->check_timer, check_timer_func, 0);
	hw->check_timer.expires = jiffies + CHECK_INTERVAL;

	hw->stat |= STAT_TIMER_ARM;
	hw->stat |= STAT_ISR_REG;

	mutex_init(&hw->chunks_mutex);
	mutex_init(&hw->post_mutex);
	vh264_local_init(hw, 0, false);
	INIT_WORK(&hw->work, vh264_work);
	INIT_WORK(&hw->notify_work, vh264_notify_work);
	INIT_WORK(&hw->timeout_work, vh264_timeout_work);

	fw = fw_firmware_s_creat(fw_size);
	if (!fw)
		return -ENOMEM;

	size = get_firmware_data(VIDEO_DEC_H264_MULTI, fw->data);
	if (size < 0) {
		dpb_err(hw, 0, "get firmware fail.\n");
		vfree(fw);
		return -1;
	}

	fw->len = size;
	hw->fw = fw;

	if (!fw_tee_enabled()) {
		/* -- ucode loading (amrisc and swap code) */
		hw->mc_cpu_addr =
			decoder_dma_alloc_coherent(&hw->mc_cpu_handle, MC_TOTAL_SIZE,
					&hw->mc_dma_handle, "H264_MC_CPU_BUF");
		if (!hw->mc_cpu_addr) {
			amvdec_enable_flag = false;
			amvdec_disable();
			hw->vdec_pg_enable_flag = 0;
			if (hw->mmu_enable)
				amhevc_disable();
			dpb_print(hw, 0, "vh264_init: Can not allocate mc memory.\n");
			return -ENOMEM;
		}

		ucode_copy(hw->mc_cpu_addr, fw->data);
	}

	hw->lmem_addr = (dma_addr_t)decoder_dma_alloc_coherent(&hw->lmem_phy_handle,
			PAGE_SIZE, (dma_addr_t *)&hw->lmem_phy_addr, "H264_LMEM_BUF");

	if (hw->lmem_addr == 0) {
		dpb_err(hw, 0, "%s: failed to alloc lmem buffer\n", __func__);
		return -1;
	}
	dpb_print(hw, 0, "%s, phy_addr=%lx vaddr=%p\n",
		__func__, hw->lmem_phy_addr, (void *)hw->lmem_addr);

	if (prefix_aux_buf_size > 0 ||
		suffix_aux_buf_size > 0) {
		u32 aux_buf_size;
		hw->prefix_aux_size = AUX_BUF_ALIGN(prefix_aux_buf_size);
		hw->suffix_aux_size = AUX_BUF_ALIGN(suffix_aux_buf_size);
		aux_buf_size = hw->prefix_aux_size + hw->suffix_aux_size;
		hw->aux_addr = decoder_dma_alloc_coherent(&hw->aux_mem_handle,
						  aux_buf_size, &hw->aux_phy_addr,
						  "H264_AUX_BUF");
		if (hw->aux_addr == NULL) {
			dpb_err(hw, 0, "%s: failed to alloc rpm buffer\n", __func__);
			return -1;
		}

		hw->sei_data_buf = kmalloc(SEI_DATA_SIZE, GFP_KERNEL);
		if (hw->sei_data_buf == NULL) {
			dpb_err(hw, 0, "%s: failed to alloc sei itu data buffer\n",
				__func__);
			return -1;
		}
		hw->sei_itu_data_buf = kmalloc(SEI_ITU_DATA_SIZE, GFP_KERNEL);
		if (hw->sei_itu_data_buf == NULL) {
			dpb_err(hw, 0, "%s: failed to alloc sei itu data buffer\n",
				__func__);
			decoder_dma_free_coherent(hw->aux_mem_handle,
				hw->prefix_aux_size + hw->suffix_aux_size, hw->aux_addr,
				hw->aux_phy_addr);
			hw->aux_addr = NULL;
			kfree(hw->sei_data_buf);
			hw->sei_data_buf = NULL;

			return -1;
		}

		if (NULL == hw->sei_user_data_buffer) {
			hw->sei_user_data_buffer = kmalloc(USER_DATA_SIZE,
								GFP_KERNEL);
			if (!hw->sei_user_data_buffer) {
				dpb_err(hw, 0, "%s: Can not allocate sei_data_buffer\n",
					   __func__);
				decoder_dma_free_coherent(hw->aux_mem_handle,
					hw->prefix_aux_size + hw->suffix_aux_size, hw->aux_addr,
					hw->aux_phy_addr);
				hw->aux_addr = NULL;
				kfree(hw->sei_data_buf);
				hw->sei_data_buf = NULL;
				kfree(hw->sei_itu_data_buf);
				hw->sei_itu_data_buf = NULL;

				return -1;
			}
			hw->sei_user_data_wp = 0;
		}
	}
	hw->stat |= STAT_MC_LOAD;

	/* add memory barrier */
	wmb();

	return 0;
}

static int vh264_stop(struct vdec_h264_hw_s *hw)
{
	if (hw->stat & STAT_VDEC_RUN) {
		amvdec_stop();
		if (hw->mmu_enable && !is_vdec_hevc_combine())
			amhevc_stop();
		hw->stat &= ~STAT_VDEC_RUN;
	}
#ifdef VDEC_DW
	WRITE_VREG(MDEC_DOUBLEW_CFG0, 0);
	WRITE_VREG(MDEC_DOUBLEW_CFG1, 0);
#endif
	cancel_work_sync(&hw->notify_work);
	cancel_work_sync(&hw->timeout_work);
	cancel_work_sync(&hw->work);

	if (hw->stat & STAT_MC_LOAD) {
		if (hw->mc_cpu_addr != NULL) {
			decoder_dma_free_coherent(hw->mc_cpu_handle,
					MC_TOTAL_SIZE, hw->mc_cpu_addr,
					hw->mc_dma_handle);
			hw->mc_cpu_addr = NULL;
		}
		if (hw->frame_mmu_map_addr != NULL) {
			decoder_dma_free_coherent(hw->frame_mmu_map_handle,
				FRAME_MMU_MAP_SIZE, hw->frame_mmu_map_addr,
					hw->frame_mmu_map_phy_addr);
			hw->frame_mmu_map_addr = NULL;
		}

	}
	if (hw->stat & STAT_ISR_REG) {
		vdec_free_irq(VDEC_IRQ_1, (void *)hw);
		hw->stat &= ~STAT_ISR_REG;
	}
	if (hw->lmem_addr) {
		decoder_dma_free_coherent(hw->lmem_phy_handle,
			PAGE_SIZE, (void *)hw->lmem_addr,
			hw->lmem_phy_addr);
		hw->lmem_addr = 0;
	}

	if (hw->aux_addr) {
		decoder_dma_free_coherent(hw->aux_mem_handle,
			hw->prefix_aux_size + hw->suffix_aux_size, hw->aux_addr,
			hw->aux_phy_addr);
		hw->aux_addr = NULL;
	}
	if (hw->sei_data_buf != NULL) {
		kfree(hw->sei_data_buf);
		hw->sei_data_buf = NULL;
	}
	if (hw->sei_itu_data_buf != NULL) {
		kfree(hw->sei_itu_data_buf);
		hw->sei_itu_data_buf = NULL;
	}
	if (hw->sei_user_data_buffer != NULL) {
		kfree(hw->sei_user_data_buffer);
		hw->sei_user_data_buffer = NULL;
	}

	vfree(hw->fw);
	hw->fw = NULL;

	if (hw->mmu_enable) {
		vfree(hw->fw_mmu);
		hw->fw_mmu = NULL;
	}

	hw->dw_para_set_flag = false;

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "%s\n", __func__);
	return 0;
}

static void wait_vmh264_search_done(struct vdec_h264_hw_s *hw)
{
	u32 vld_rp = READ_VREG(VLD_MEM_VIFIFO_RP);
	int count = 0;
	do {
		usleep_range(30, 30);
		if (vld_rp == READ_VREG(VLD_MEM_VIFIFO_RP))
			break;
		if (count > 2000) {
			dpb_print(hw,
			PRINT_FLAG_ERROR, "%s timeout count %d vld_rp 0x%x VLD_MEM_VIFIFO_RP 0x%x\n",
			 __func__, count, vld_rp, READ_VREG(VLD_MEM_VIFIFO_RP));
			break;
		} else
			vld_rp = READ_VREG(VLD_MEM_VIFIFO_RP);
		count++;
	} while (1);
}

static void vh264_notify_work(struct work_struct *work)
{
	return;
}

#ifdef MH264_USERDATA_ENABLE
static inline bool is_afd_data(char *p)
{
	/* DTG1 */
	return ((p[0] == 0xB5) && (p[1] == 0x00) && (p[2] == 0x31) &&
		(p[3] == 0x44) && (p[4] == 0x54) && (p[5] == 0x47) && (p[6] == 0x31));
}

static inline bool is_cc_data(char *p)
{
	/* GA94 */
	return ((p[0] == 0xB5) && (p[1] == 0x00) && (p[2] == 0x31) &&
		(p[3] == 0x47) && (p[4] == 0x41) && (p[5] == 0x39) && (p[6] == 0x34));
}

static void vmh264_reset_udr_mgr(struct vdec_h264_hw_s *hw)
{
	hw->wait_for_udr_send = 0;
	hw->sei_itu_data_len = 0;
	memset(&hw->ud_record, 0, sizeof(hw->ud_record));
}

static void vmh264_crate_userdata_manager(
						struct vdec_h264_hw_s *hw,
						u8 *userdata_buf,
						int buf_len)
{
	if (hw) {
		mutex_init(&hw->userdata_mutex);

		memset(&hw->userdata_info, 0,
			sizeof(struct mh264_userdata_info_t));
		hw->userdata_info.data_buf = userdata_buf;
		hw->userdata_info.buf_len = buf_len;
		hw->userdata_info.data_buf_end = userdata_buf + buf_len;

		vmh264_reset_udr_mgr(hw);
	}
}

static void vmh264_destroy_userdata_manager(struct vdec_h264_hw_s *hw)
{
	if (hw)
		memset(&hw->userdata_info,
			0, sizeof(struct mh264_userdata_info_t));
}

#ifdef DUMP_USERDATA_RECORD

#define MAX_USER_DATA_SIZE		3145728
static void *user_data_buf;
static unsigned char *pbuf_start;
static int total_len;
static int bskip;
static int n_userdata_id;

static void print_data(unsigned char *pdata,
						int len,
						unsigned int poc_number,
						unsigned int flag,
						unsigned int duration,
						unsigned int vpts,
						unsigned int vpts_valid,
						int rec_id)
{
	int nLeft;

	nLeft = len;

	pr_info("%d len = %d, flag = %d, vpts = 0x%x\n",
		rec_id,	len, flag, vpts);

	if (len == 96) {
		int i;
		nLeft = 72;
		while (nLeft >= 16) {
			pr_info("%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
				pdata[0], pdata[1], pdata[2], pdata[3],
				pdata[4], pdata[5], pdata[6], pdata[7],
				pdata[8], pdata[9], pdata[10], pdata[11],
				pdata[12], pdata[13], pdata[14], pdata[15]);
			nLeft -= 16;
			pdata += 16;
		}

		while (nLeft > 0) {
			pr_info("%02x %02x %02x %02x %02x %02x %02x %02x\n",
				pdata[0], pdata[1], pdata[2], pdata[3],
				pdata[4], pdata[5], pdata[6], pdata[7]);
			nLeft -= 8;
			pdata += 8;
		}

		i = 0;
		nLeft = 96-72;
		while (i < nLeft) {
			if (pdata[0] != 0) {
				pr_info("some data error\n");
				break;
			}
			pdata++;
			i++;
		}
	} else {
		while (nLeft >= 16) {
			pr_info("%02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
				pdata[0], pdata[1], pdata[2], pdata[3],
				pdata[4], pdata[5], pdata[6], pdata[7],
				pdata[8], pdata[9], pdata[10], pdata[11],
				pdata[12], pdata[13], pdata[14], pdata[15]);
			nLeft -= 16;
			pdata += 16;
		}


		while (nLeft > 0) {
			pr_info("%02x %02x %02x %02x %02x %02x %02x %02x\n",
				pdata[0], pdata[1], pdata[2], pdata[3],
				pdata[4], pdata[5], pdata[6], pdata[7]);
			nLeft -= 8;
			pdata += 8;
		}

	}
}

static void push_to_buf(struct vdec_h264_hw_s *hw,
					u8 *pdata, int len,
					struct userdata_meta_info_t *pmeta)
{
	u32 *pLen;
	int info_cnt;
	u8 *pbuf_end;

	if (!user_data_buf)
		return;

	if (bskip) {
		pr_info("over size, skip\n");
		return;
	}
	info_cnt = 0;
	pLen = (u32 *)pbuf_start;

	*pLen = len;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	*pLen = pmeta->poc_number;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	*pLen = pmeta->duration;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	*pLen = pmeta->flags;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	*pLen = pmeta->vpts;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	*pLen = pmeta->vpts_valid;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	*pLen = n_userdata_id;
	pbuf_start += sizeof(u32);
	info_cnt++;
	pLen++;

	pbuf_end = (u8 *)hw->sei_user_data_buffer + USER_DATA_SIZE;
	if (pdata + len > pbuf_end) {
		int first_section_len;

		first_section_len = pbuf_end - pdata;
		memcpy(pbuf_start, pdata, first_section_len);
		pdata = (u8 *)hw->sei_user_data_buffer;
		pbuf_start += first_section_len;
		memcpy(pbuf_start, pdata, len - first_section_len);
		pbuf_start += len - first_section_len;
	} else {
		memcpy(pbuf_start, pdata, len);
		pbuf_start += len;
	}

	total_len += len + info_cnt * sizeof(u32);
	if (total_len >= MAX_USER_DATA_SIZE-4096)
		bskip = 1;
}

static void dump_userdata_record(struct vdec_h264_hw_s *hw,
					struct mh264_userdata_record_t *record)
{
	if (record && hw) {
		u8 *pdata;

		pdata = hw->userdata_info.data_buf + record->rec_start;
		push_to_buf(hw, pdata, record->rec_len,  &record->meta_info);
		n_userdata_id++;
	}
}

static void show_user_data_buf(void)
{
	u8 *pbuf;
	int len;
	unsigned int flag;
	unsigned int duration;
	unsigned int vpts;
	unsigned int vpts_valid;
	unsigned int poc_number;
	int rec_id;

	pr_info("show user data buf\n");
	pbuf = user_data_buf;

	while (pbuf < pbuf_start) {
		u32 *pLen;

		pLen = (u32 *)pbuf;

		len = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		poc_number = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		duration = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		flag = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		vpts = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		vpts_valid = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		rec_id = *pLen;
		pLen++;
		pbuf += sizeof(u32);

		print_data(pbuf, len, poc_number, flag,
			duration, vpts,
			vpts_valid, rec_id);
		pbuf += len;
		msleep(30);
	}
}

static int vmh264_init_userdata_dump(void)
{
	user_data_buf = vmalloc(MAX_USER_DATA_SIZE);
	if (user_data_buf)
		return 1;
	else
		return 0;
}

static void vmh264_dump_userdata(void)
{
	if (user_data_buf) {
		show_user_data_buf();
		vfree(user_data_buf);
		user_data_buf = NULL;
	}
}

static void vmh264_reset_user_data_buf(void)
{
	total_len = 0;
	pbuf_start = user_data_buf;
	bskip = 0;
	n_userdata_id = 0;
}
#endif

static void v4l_vmh264_fill_userdata(struct vdec_h264_hw_s *hw,
	struct h264_dpb_stru *p_H264_Dpb, u8 *sei_data_buf, u32 data_len, struct userdata_meta_info_t *meta_info)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct sei_usd_param_s usd_rep;
	u8 *tmp_buf = NULL;
	int i, j;

	if (data_len <= 0 || data_len > SEI_ITU_DATA_SIZE) {
		dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
			"%s, Size(%d) of the sei packet not support\n", __func__);
		return;
	}

	memset(&usd_rep, 0, sizeof(struct sei_usd_param_s));
	tmp_buf = (u8 *)vzalloc(SEI_ITU_DATA_SIZE);
	if (tmp_buf == NULL) {
		dpb_print(hw, PRINT_FLAG_SEI_DETAIL,
			"%s, Alloc buf for SEI out fail\n", __func__);
		return;
	}

	for (i = 0; i < data_len; i += 8) {
		for (j = 0; j < 8; j++) {
			int index = i + 7 - j;

			if (index >= data_len)
				tmp_buf[i + j] = 0;
			else
				tmp_buf[i + j] = sei_data_buf[index];
		}
	}

	usd_rep.data_size = data_len;
	usd_rep.v_addr = (u64)((uintptr_t)tmp_buf);
	if (dpb_is_debug(DECODE_ID(hw), PRINT_FLAG_SEI_DETAIL)) {
		dpb_print(hw, 0, "%s: data_len %d\n", __func__, data_len);
		for (i = 0; i < data_len; i++) {
			if ((i & 0xf) == 0)
				dpb_print(hw, 0, "%02x ", (BYTE_PTR_CONVERT(usd_rep.v_addr))[i]);
			else
				dpb_print_cont(hw, 0, "%02x ", (BYTE_PTR_CONVERT(usd_rep.v_addr))[i]);
			if (((i + 1) & 0xf) == 0)
				dpb_print_cont(hw, 0, "\n");
		}
		dpb_print_cont(hw, 0, "\n");
	}

	usd_rep.meta_data.timestamp = p_H264_Dpb->mVideo.dec_picture->timestamp;
	usd_rep.meta_data.poc_number = meta_info->poc_number;
	usd_rep.meta_data.video_format = VFORMAT_H264;
	usd_rep.meta_data.vpts = meta_info->vpts;
	usd_rep.meta_data.vpts_64 = meta_info->vpts_64;
	usd_rep.meta_data.vpts_valid = meta_info->vpts_valid;
	usd_rep.meta_data.pic_struct = (meta_info->flags >> 12) & 0x3;
	usd_rep.meta_data.frame_type = (meta_info->flags >> 7) & 0x7;
	usd_rep.meta_data.duration = meta_info->duration;
	dpb_print(hw, PRINT_FLAG_SEI_DETAIL, "%s: poc %d vpts 0x%x, vpts_64 %lld\n",
			__func__, usd_rep.meta_data.poc_number, usd_rep.meta_data.vpts,
			usd_rep.meta_data.vpts_64);

	if (kfifo_is_full(&ctx->dec_intf.ud_done)) {
		dpb_print(hw, PRINT_FLAG_SEI_DETAIL, "%s, ud fifo is full\n", __func__);
		vfree(tmp_buf);
		return;
	}

	usd_rep.meta_data.records_in_que = kfifo_len(&ctx->dec_intf.ud_done) + 1; /* +1 : current one's */
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_USERDATA, &usd_rep);
	dpb_print(hw, PRINT_FLAG_SEI_DETAIL,	"%s, ud ready event report\n", __func__);
}

static void vmh264_udc_fill_vpts(struct vdec_h264_hw_s *hw,
						int frame_type,
						u32 vpts,
						u64 vpts_64,
						u32 vpts_valid)
{
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;

	unsigned char *pdata;
	u8 *pmax_sei_data_buffer;
	u8 *sei_data_buf;
	int i;
	int wp;
	int data_length;
	struct mh264_userdata_record_t *p_userdata_rec;
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct StorablePicture *p = p_H264_Dpb->mVideo.dec_picture;
	u32 index;

#ifdef MH264_USERDATA_ENABLE
	struct userdata_meta_info_t meta_info;
	memset(&meta_info, 0, sizeof(meta_info));
	meta_info.duration = hw->frame_dur;
	meta_info.flags |= (VFORMAT_H264 << 3);
	meta_info.vpts = vpts;
	meta_info.vpts_64 = vpts_64;
	meta_info.vpts_valid = vpts_valid;
	meta_info.poc_number = p_H264_Dpb->mVideo.dec_picture->poc;
	meta_info.flags |= p_H264_Dpb->mVideo.dec_picture->pic_struct << 12;
	if (p_H264_Dpb->mSlice.slice_type == I_SLICE)
		meta_info.flags |= USERDATA_I_SLICE;
	else if (p_H264_Dpb->mSlice.slice_type == P_SLICE)
		meta_info.flags |= USERDATA_P_SLICE;
	else if (p_H264_Dpb->mSlice.slice_type == B_SLICE)
		meta_info.flags |= USERDATA_B_SLICE;
#endif

	if ((get_cur_slice_picture_struct(p_H264_Dpb) == FRAME)
			|| (get_cur_slice_picture_struct(p_H264_Dpb) == TOP_FIELD))
		index = 0;
	else
		index = 1;

	if (p != NULL && p->buf_spec_num >= 0) {
		struct buffer_spec_s *pic = &hw->buffer_spec[p->buf_spec_num];
		struct userdata_param_t *ud_param = &(pic->ud_param[index]);
		char *user_data_buf;
		u32 size = pic->aux_data_size + index * SEI_ITU_DATA_SIZE;
		user_data_buf = pic->aux_data_buf + size;
		ud_param->pbuf_addr = NULL;

		dpb_print(hw, PRINT_FLAG_UD_DETAIL,
				"%s: size %d/%d, index %d, sei_itu_data_len %d\n",
				__func__, pic->aux_data_size, size, index, hw->sei_itu_data_len);

		if ((size < SEI_BUF_SIZE) && (pic->aux_data_buf != NULL)) {
			memset(user_data_buf, 0, SEI_ITU_DATA_SIZE);
			if (hw->sei_itu_data_len < SEI_ITU_DATA_SIZE &&
				(hw->sei_itu_data_len > 0)) {
				memcpy(user_data_buf, hw->sei_itu_data_buf,
					hw->sei_itu_data_len);
				ud_param->buf_len = hw->sei_itu_data_len;
				ud_param->pbuf_addr = user_data_buf;
			} else {
				ud_param->buf_len = 0;
				dpb_print(hw, PRINT_FLAG_UD_DETAIL,
					"set sei data len(%d) to 0\n", hw->sei_itu_data_len);
			}
		} else {
			pic->ud_param[index].buf_len = 0;
			dpb_print(hw, PRINT_FLAG_UD_DETAIL,
					"set sei data len(%d) to 0, size(%d)\n", hw->sei_itu_data_len, size);
		}
		ud_param->instance_id = vdec->afd_video_id;
		ud_param->meta_info.duration = hw->frame_dur;
		ud_param->meta_info.flags = (VFORMAT_H264 << 3);
		ud_param->meta_info.poc_number =
			p_H264_Dpb->mVideo.dec_picture->poc;
		ud_param->meta_info.flags |=
			p_H264_Dpb->mVideo.dec_picture->pic_struct << 12;
		ud_param->meta_info.vpts = vpts;
		ud_param->meta_info.vpts_64 = vpts_64;
		ud_param->meta_info.vpts_valid = vpts_valid;
	}

	if (hw->sei_itu_data_len <= 0) {
		struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
		ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_NO_USERDATA, NULL);
		return;
	}

#ifdef AUX_DATA_CRC
	decoder_do_aux_data_check(vdec, hw->sei_itu_data_buf,
			hw->sei_itu_data_len, p_H264_Dpb->mVideo.dec_picture->poc);
#endif


	v4l_vmh264_fill_userdata(hw, p_H264_Dpb, (u8 *)hw->sei_itu_data_buf,
		hw->sei_itu_data_len, &meta_info);

	pdata = (u8 *)hw->sei_user_data_buffer + hw->sei_user_data_wp;
	pmax_sei_data_buffer = (u8 *)hw->sei_user_data_buffer + USER_DATA_SIZE;
	sei_data_buf = (u8 *)hw->sei_itu_data_buf;
	for (i = 0; i < hw->sei_itu_data_len; i++) {
		*pdata++ = sei_data_buf[i];
		if (pdata >= pmax_sei_data_buffer)
			pdata = (u8 *)hw->sei_user_data_buffer;
	}

	hw->sei_user_data_wp = (hw->sei_user_data_wp
		+ hw->sei_itu_data_len) % USER_DATA_SIZE;

#ifdef MH264_USERDATA_ENABLE
	wp = hw->sei_user_data_wp;

	if (hw->sei_user_data_wp > hw->userdata_info.last_wp)
		data_length = wp - hw->userdata_info.last_wp;
	else
		data_length = wp + hw->userdata_info.buf_len
			- hw->userdata_info.last_wp;

	if (data_length & 0x7)
		data_length = (((data_length + 8) >> 3) << 3);

	p_userdata_rec = &hw->ud_record;
	p_userdata_rec->meta_info = meta_info;
	p_userdata_rec->rec_start = hw->userdata_info.last_wp;
	p_userdata_rec->rec_len = data_length;
	hw->userdata_info.last_wp = wp;

	mutex_lock(&hw->userdata_mutex);

	hw->userdata_info.records[hw->userdata_info.write_index]
		= hw->ud_record;

	hw->userdata_info.write_index++;
	if (hw->userdata_info.write_index >= USERDATA_FIFO_NUM)
		hw->userdata_info.write_index = 0;
	dpb_print(hw, PRINT_FLAG_SEI_DETAIL, "%s: poc %d, rec_len %d, vpts %llu, vpts_valid %d, write_index %d\n",
		__func__, hw->ud_record.meta_info.poc_number, p_userdata_rec->rec_len, hw->ud_record.meta_info.vpts,
		hw->ud_record.meta_info.vpts_valid, hw->userdata_info.write_index);

	mutex_unlock(&hw->userdata_mutex);

#ifdef DUMP_USERDATA_RECORD
	dump_userdata_record(hw, &hw->ud_record);
#endif
	vdec_wakeup_userdata_poll(hw_to_vdec(hw));
#endif

	hw->sei_itu_data_len = 0;
}

static int vmh264_user_data_read(struct vdec_s *vdec,
	struct userdata_param_t *puserdata_para)
{
	struct vdec_h264_hw_s *hw = NULL;
	int rec_ri, rec_wi;
	int rec_len;
	u8 *rec_data_start;
	u8 *pdest_buf;
	struct mh264_userdata_record_t *p_userdata_rec;
	u32 data_size;
	u32 res;
	int copy_ok = 1;

	hw = (struct vdec_h264_hw_s *)vdec->private;

	pdest_buf = puserdata_para->pbuf_addr;

	mutex_lock(&hw->userdata_mutex);

	rec_ri = hw->userdata_info.read_index;
	rec_wi = hw->userdata_info.write_index;

	if (rec_ri == rec_wi) {
		mutex_unlock(&hw->userdata_mutex);
		return 0;
	}

	p_userdata_rec = hw->userdata_info.records + rec_ri;

	rec_len = p_userdata_rec->rec_len;
	rec_data_start = p_userdata_rec->rec_start + hw->userdata_info.data_buf;
	dpb_print(hw, PRINT_FLAG_SEI_DETAIL, "%s:poc %d, rec_len %d, vpts %llu, vpts_valid %d, (ri/wi) %d/%d\n",
		__func__, p_userdata_rec->meta_info.poc_number, rec_len,
		p_userdata_rec->meta_info.vpts, p_userdata_rec->meta_info.vpts_valid, rec_ri, rec_wi);
	if (rec_len <= puserdata_para->buf_len) {
		/* dvb user data buffer is enought to
		copy the whole recored. */
		data_size = rec_len;
		if (rec_data_start + data_size
			> hw->userdata_info.data_buf_end) {
			int first_section_len;

			first_section_len = hw->userdata_info.buf_len -
				p_userdata_rec->rec_start;
			res = (u32)copy_to_user((void *)pdest_buf,
							(void *)rec_data_start,
							first_section_len);
			if (res) {
				dpb_print(hw, 0, "p1 read not end res=%d, request=%d\n",
					res, first_section_len);
				copy_ok = 0;

				p_userdata_rec->rec_len -=
					first_section_len - res;
				p_userdata_rec->rec_start +=
					first_section_len - res;
				puserdata_para->data_size =
					first_section_len - res;
			} else {
				res = (u32)copy_to_user(
					(void *)(pdest_buf+first_section_len),
					(void *)hw->userdata_info.data_buf,
					data_size - first_section_len);
				if (res) {
					dpb_print(hw, 0, "p2 read not end res=%d, request=%d\n",
						res, data_size);
					copy_ok = 0;
				}
				p_userdata_rec->rec_len -=
					data_size - res;
				p_userdata_rec->rec_start =
					data_size - first_section_len - res;
				puserdata_para->data_size =
					data_size - res;
			}
		} else {
			res = (u32)copy_to_user((void *)pdest_buf,
							(void *)rec_data_start,
							data_size);
			if (res) {
				dpb_print(hw, 0, "p3 read not end res=%d, request=%d\n",
					res, data_size);
				copy_ok = 0;
			}
			p_userdata_rec->rec_len -= data_size - res;
			p_userdata_rec->rec_start += data_size - res;
			puserdata_para->data_size = data_size - res;
		}

		if (copy_ok) {
			hw->userdata_info.read_index++;
			if (hw->userdata_info.read_index >= USERDATA_FIFO_NUM)
				hw->userdata_info.read_index = 0;
		}
	} else {
		/* dvb user data buffer is not enought
		to copy the whole recored. */
		data_size = puserdata_para->buf_len;
		if (rec_data_start + data_size
			> hw->userdata_info.data_buf_end) {
			int first_section_len;

			first_section_len = hw->userdata_info.buf_len -
				p_userdata_rec->rec_start;
			res = (u32)copy_to_user((void *)pdest_buf,
						(void *)rec_data_start,
						first_section_len);
			if (res) {
				dpb_print(hw, 0, "p4 read not end res=%d, request=%d\n",
					res, first_section_len);
				copy_ok = 0;
				p_userdata_rec->rec_len -=
					first_section_len - res;
				p_userdata_rec->rec_start +=
					first_section_len - res;
				puserdata_para->data_size =
					first_section_len - res;
			} else {
				/* first secton copy is ok*/
				res = (u32)copy_to_user(
					(void *)(pdest_buf+first_section_len),
					(void *)hw->userdata_info.data_buf,
					data_size - first_section_len);
				if (res) {
					dpb_print(hw, 0, "p5 read not end res=%d, request=%d\n",
						res,
						data_size - first_section_len);
					copy_ok = 0;
				}

				p_userdata_rec->rec_len -=
					data_size - res;
				p_userdata_rec->rec_start =
					data_size - first_section_len - res;
				puserdata_para->data_size =
					data_size - res;
			}
		} else {
			res = (u32)copy_to_user((void *)pdest_buf,
							(void *)rec_data_start,
							data_size);
			if (res) {
				dpb_print(hw, 0, "p6 read not end res=%d, request=%d\n",
					res, data_size);
				copy_ok = 0;
			}

			p_userdata_rec->rec_len -= data_size - res;
			p_userdata_rec->rec_start += data_size - res;
			puserdata_para->data_size = data_size - res;
		}

		if (copy_ok) {
			hw->userdata_info.read_index++;
			if (hw->userdata_info.read_index >= USERDATA_FIFO_NUM)
				hw->userdata_info.read_index = 0;
		}

	}
	puserdata_para->meta_info = p_userdata_rec->meta_info;

	if (hw->userdata_info.read_index <= hw->userdata_info.write_index)
		puserdata_para->meta_info.records_in_que =
			hw->userdata_info.write_index -
			hw->userdata_info.read_index;
	else
		puserdata_para->meta_info.records_in_que =
			hw->userdata_info.write_index +
			USERDATA_FIFO_NUM -
			hw->userdata_info.read_index;

	puserdata_para->version = USERDATA_VERSION;

	mutex_unlock(&hw->userdata_mutex);

	return 1;
}

static void vmh264_reset_userdata_fifo(struct vdec_s *vdec, int bInit)
{
	struct vdec_h264_hw_s *hw = NULL;

	hw = (struct vdec_h264_hw_s *)vdec->private;

	if (hw) {
		mutex_lock(&hw->userdata_mutex);
		dpb_print(hw, 0, "vmh264_reset_userdata_fifo: bInit: %d, ri: %d, wi: %d\n",
			bInit,
			hw->userdata_info.read_index,
			hw->userdata_info.write_index);
		hw->userdata_info.read_index = 0;
		hw->userdata_info.write_index = 0;

		if (bInit)
			hw->userdata_info.last_wp = 0;
		mutex_unlock(&hw->userdata_mutex);
	}
}

static void vmh264_wakeup_userdata_poll(struct vdec_s *vdec)
{
	amstream_wakeup_userdata_poll(vdec);
}

#endif

bool is_over_interlace_size(int w, int h, int size)
{
	if (h != 0 && (w > size / h))
		return true;

	return false;
}

int set_mmu_config(struct vdec_h264_hw_s *hw, struct vdec_s *vdec)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	hw->mmu_enable = 1;

	vdec->low_power_clk_on =
		low_power_clk_on_get(VFORMAT_H264, hw->mmu_enable);
	vdec->low_power_clk_off =
		low_power_clk_off_get(VFORMAT_H264, hw->mmu_enable);

	{
		hw->canvas_mode = CANVAS_BLKMODE_LINEAR;
		hw->double_write_mode &= 0xffff;
		if ((get_cpu_type() >= MESON_CPU_MAJOR_ID_TXLX) &&
			!is_vdec_hevc_combine()) {
			vdec_poweron(VDEC_HEVC);
		}
	}

	{
		u32 extif_size = EXTIF_BUF_SIZE;
		if (get_cpu_major_id() >=  AM_MESON_CPU_MAJOR_ID_G12A)
			extif_size <<= 1;
		if (decoder_bmmu_box_alloc_buf_phy(hw->bmmu_box, BMMU_EXTIF_IDX,
			extif_size, DRIVER_NAME, &hw->extif_addr) < 0) {
			h264_free_hw_stru(&vdec->dev, (void *)hw);
			vdec->dec_status = NULL;
			vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_NO_MEM);
			return -ENOMEM;
		}
	}

	{
		hw->frame_mmu_map_addr =
			decoder_dma_alloc_coherent(&hw->frame_mmu_map_handle,
				FRAME_MMU_MAP_SIZE, &hw->frame_mmu_map_phy_addr, "H264_MMU_BUF");
		if (hw->frame_mmu_map_addr == NULL) {
			dpb_err(hw, 0, "%s: failed to alloc count_buffer\n", __func__);
			return -ENOMEM;
		}
	}

	{
		int fw_mmu_size = 0x1000 * 16;
		struct firmware_s *fw_mmu = fw_firmware_s_creat(fw_mmu_size);
		int size;
		if (!fw_mmu)
			return -ENOMEM;

		size = get_firmware_data(VIDEO_DEC_H264_MULTI_MMU, fw_mmu->data);
		if (size < 0) {
			dpb_err(hw, 0, "get mmu fw fail.\n");
			vfree(fw_mmu);
			return -ENOMEM;
		}

		fw_mmu->len = size;
		hw->fw_mmu = fw_mmu;

		if (is_vdec_hevc_combine() && !fw_tee_enabled() && hw->mc_cpu_addr) {
			/* -- ucode loading (amrisc and swap code) */
			ucode_copy(hw->mc_cpu_addr, hw->fw_mmu->data);
		}
	}

	hevc_source_changed(VFORMAT_HEVC, 3840, 2160, 60);

	return 0;
}

static int clear_mmu_config(struct vdec_h264_hw_s *hw, struct vdec_s *vdec)
{
	hw->mmu_enable = 0;

	vdec->low_power_clk_on =
		low_power_clk_on_get(VFORMAT_H264, hw->mmu_enable);
	vdec->low_power_clk_off =
		low_power_clk_off_get(VFORMAT_H264, hw->mmu_enable);

	if (!is_vdec_hevc_combine()) {
		amhevc_stop();
		hevc_reset_core(vdec);
	}

	if (is_cpu_t7() && hw->enable_fence) {
		hw->canvas_mode = CANVAS_BLKMODE_32X32;
	}

	if ((get_cpu_type() >= MESON_CPU_MAJOR_ID_TXLX) &&
		!is_vdec_hevc_combine()) {
		vdec_poweroff(VDEC_HEVC);
	}


	if (hw->extif_addr) {
		decoder_bmmu_box_free_idx(hw->bmmu_box,BMMU_EXTIF_IDX);
	}

	if (hw->frame_mmu_map_addr != NULL) {
		decoder_dma_free_coherent(hw->frame_mmu_map_handle,
			FRAME_MMU_MAP_SIZE, hw->frame_mmu_map_addr,
				hw->frame_mmu_map_phy_addr);
		hw->frame_mmu_map_addr = NULL;
	}

	if (hw->fw_mmu) {
		vfree(hw->fw_mmu);
		hw->fw_mmu = NULL;
	}

	if (is_vdec_hevc_combine() && !fw_tee_enabled() && hw->mc_cpu_addr) {
		/* -- ucode loading (amrisc and swap code) */
		ucode_copy(hw->mc_cpu_addr, hw->fw->data);
	}

	vdec_source_changed(VFORMAT_H264, 3840, 2160, 60);

	if (!is_vdec_hevc_combine()) {
		vdec_core_release(vdec, hw->mask);
		hw->mask = CORE_MASK_VDEC_1;
		vdec_core_request(vdec, hw->mask);

		if (is_support_dual_core())
			vdec_core_finish_run(vdec, CORE_MASK_HEVC | CORE_MASK_HEVC_BACK);
		else
			vdec_core_finish_run(vdec, CORE_MASK_HEVC);
	}

	return 0;
}

static void v4l_vmh264_collect_stream_info(struct vdec_s *vdec,
	struct vdec_h264_hw_s *hw, struct aml_vdec_ps_infos *ps)
{
	struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;
	struct dec_stream_info_s *str_info = NULL;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;

	if (ctx == NULL) {
		dpb_print(hw, 0, "param invalid\n");
		return;
	}
	str_info = &ctx->dec_intf.dec_stream;

	snprintf(str_info->vdec_name, sizeof(str_info->vdec_name),
		"%s", DRIVER_NAME);

	str_info->vdec_type = input_frame_based(vdec);
	str_info->dual_core_flag = vdec_dual(vdec);
	str_info->is_secure = vdec_secure(vdec);
	str_info->profile_idc = p_H264_Dpb->mSPS.profile_idc;
	str_info->level_idc = p_H264_Dpb->mSPS.level_idc;
	str_info->frame_height = hw->frame_height;
	str_info->frame_width = hw->frame_width;
	str_info->crop_top = 0;
	str_info->crop_bottom = hw->crop_bottom;
	str_info->crop_left= 0;
	str_info->crop_right = hw->crop_right;
	str_info->double_write_mode = hw->double_write_mode;
	str_info->error_handle_policy = hw->error_proc_policy;
	str_info->bit_depth = 8;
	str_info->fence_enable = hw->enable_fence;
	if (ps != NULL) {
		str_info->filed_flag = (ps->field == V4L2_FIELD_NONE) ? 0 : 1;
		str_info->dpb_num = ps->dpb_frames;
		str_info->margin_num = ps->dpb_margin;
	}

	str_info->ratio_size.sar_width = hw->width_aspect_ratio;
	str_info->ratio_size.sar_height = hw->height_aspect_ratio;
	str_info->ratio_size.dar_width = -1;
	str_info->ratio_size.dar_height = -1;
	str_info->trick_mode = hw->i_only;
	str_info->frame_dur = hw->last_dur;
	if (str_info->frame_dur != 0)
		str_info->frame_rate = ((96000 * 10 / str_info->frame_dur) % 10) < 5 ?
				96000 / str_info->frame_dur : (96000 / str_info->frame_dur +1);
	else
		str_info->frame_rate = -1;
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"%s, str_info->ratio_size.sar_width:%d, str_info->ratio_size.sar_height:%d, str_info->frame_rate:%d, str_info->frame_height:%d, str_info->frame_width:%d\n",
		__func__,
		str_info->ratio_size.sar_width, str_info->ratio_size.sar_height, str_info->frame_rate,
		str_info->frame_height, str_info->frame_width);
	ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_STREAM, NULL);
}

static int set_double_write_config(struct vdec_h264_hw_s *hw, int field)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vdec_s *vdec = hw_to_vdec(hw);

	hw->double_write_mode = get_double_write_mode(hw);
	if ((hw->double_write_mode != DM_YUV_ONLY) && (!hw->dw_para_set_flag)) {
		if (field == V4L2_FIELD_INTERLACED) {
			struct aml_vdec_cfg_infos cfg_info = { 0 };
			if (!is_vdec_hevc_combine()) {
				vdec_core_release(vdec, hw->mask);
				hw->mask = CORE_MASK_VDEC_1;
				vdec_core_request(vdec, hw->mask);

				if (is_support_dual_core())
					vdec_core_finish_run(vdec, CORE_MASK_HEVC | CORE_MASK_HEVC_BACK);
				else
					vdec_core_finish_run(vdec, CORE_MASK_HEVC);
			}
			hw->double_write_mode = DM_YUV_ONLY;
			dpb_print(hw, 0, "h264 interlace video force to change dw as 0x10\n");
			vdec_v4l_get_cfg_infos(ctx, &cfg_info);
			cfg_info.double_write_mode = DM_YUV_ONLY;
			vdec_v4l_set_cfg_infos(ctx, &cfg_info);
		}
	}

	if (!ctx->v4l_resolution_change && (field == V4L2_FIELD_INTERLACED) &&
		hw->dw_para_set_flag &&
		hw->mmu_enable) {
		struct aml_vdec_cfg_infos cfg_info = { 0 };
		hw->double_write_mode = DM_YUV_ONLY;
		dpb_print(hw, 0, "h264 interlace, mmu force disable\n");
		vdec_v4l_get_cfg_infos(ctx, &cfg_info);
		cfg_info.double_write_mode = DM_YUV_ONLY;
		vdec_v4l_set_cfg_infos(ctx, &cfg_info);
	}

	if (ctx->avbcd_work_mode && hw->double_write_mode != DM_AVBC_ONLY) {
		struct aml_vdec_cfg_infos cfg_info = { 0 };

		hw->double_write_mode = DM_AVBC_ONLY;
		dpb_print(hw, 0, "avbc mode double_write_mode %d\n", hw->double_write_mode);
		vdec_v4l_get_cfg_infos(ctx, &cfg_info);
		cfg_info.double_write_mode = DM_AVBC_ONLY;
		vdec_v4l_set_cfg_infos(ctx, &cfg_info);
	}

	return 0;
}

static int set_mmu_parm_config(struct vdec_h264_hw_s *hw)
{
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct vdec_s *vdec = hw_to_vdec(hw);

	hw->double_write_mode = get_double_write_mode(hw);
	if ((hw->double_write_mode != DM_YUV_ONLY) && (!hw->dw_para_set_flag)) {
		if (set_mmu_config(hw, vdec)) {
			dpb_print(hw, 0, "h264 set mmu config fail\n");
			return -1;
		}
		dpb_print(hw, 0, "h264 set mmu config ok\n");
		hw->dw_para_set_flag = true;
	} else if (!ctx->v4l_resolution_change && hw->dw_para_set_flag) {
		if (hw->mmu_enable) {
			if (hw->double_write_mode == DM_YUV_ONLY) {
				clear_mmu_config(hw, vdec);
				hw->dw_para_set_flag = false;
				dpb_print(hw, 0,
					"h264 progressive been set yuv only, force disable mmu\n");
			}
		} else {
			if (hw->double_write_mode != DM_YUV_ONLY) {
				if (set_mmu_config(hw, vdec)) {
					dpb_print(hw, 0, "h264 set mmu config fail\n");
					return -1;
				}
				dpb_print(hw, 0, "follow new dw,h264 set mmu config ok\n");
			}
		}
	}

	if (ctx->avbcd_work_mode && hw->double_write_mode != DM_AVBC_ONLY) {
		if (!hw->mmu_enable) {
			set_mmu_config(hw, vdec);
			vdec_core_release(vdec, hw->mask);
			hw->mask = CORE_MASK_VDEC_1 | CORE_MASK_HEVC | CORE_MASK_COMBINE;
			vdec_core_request(vdec, hw->mask);
		}
	}

	dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"%s mmu_enable %d double_write_mode 0x%x\n",
		__func__, hw->mmu_enable, hw->double_write_mode);
	return 0;
}

static int vmh264_get_ps_info(struct vdec_h264_hw_s *hw,
	u32 param1, u32 param2, u32 param3, u32 param4,
	struct aml_vdec_ps_infos *ps, u32 force_dps_size)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	struct vdec_s *vdec = hw_to_vdec(hw);
#endif
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct vdec_pic_info pic = {0};
	int mb_width, mb_total;
	int mb_height = 0;
	int active_buffer_spec_num, dec_dpb_size;
	int max_reference_size ,level_idc;
	u32 frame_mbs_only_flag;
	u32 chroma_format_idc;
	u32 crop_bottom, crop_right, crop_left, crop_top;
	int sub_width_c = 0, sub_height_c = 0;
	u32 frame_width, frame_height;
	u32 used_reorder_dpb_size_margin
		= hw->reorder_dpb_size_margin;
	int interlace_size = 1920 * 1088;

	level_idc = param4 & 0xff;
	max_reference_size = (param4 >> 8) & 0xff;
	hw->dpb.mSPS.level_idc = level_idc;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vdec->master || vdec->slave)
		used_reorder_dpb_size_margin =
			reorder_dpb_size_margin_dv;
#endif
	mb_width = param1 & 0xff;
	mb_total = (param1 >> 8) & 0xffff;
	if (!mb_width && mb_total) /*for 4k2k*/
		mb_width = 256;
	if (mb_width)
		mb_height = mb_total/mb_width;
	if (mb_width <= 0 || mb_height <= 0 ||
		is_oversize(mb_width << 4, mb_height << 4)) {
		dpb_print(hw, 0,
			"!!!wrong param1 0x%x mb_width/mb_height (0x%x/0x%x) %x\n",
			param1,
			mb_width,
			mb_height);
		hw->error_frame_width = mb_width << 4;
		hw->error_frame_height = mb_height << 4;
		return -1;
	}
	hw->error_frame_width = 0;
	hw->error_frame_height = 0;

	if (force_dps_size)
		dec_dpb_size = force_dps_size;
	else
		dec_dpb_size = get_dec_dpb_size(hw , mb_width, mb_height, level_idc, max_reference_size);

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"v4l restriction:%d, max buffering:%d, DPB size:(%d,%d) , reorder frames:%d, margin:%d\n",
		p_H264_Dpb->bitstream_restriction_flag,
		hw->max_dec_frame_buffering,
		dec_dpb_size,
		force_dps_size,
		hw->num_reorder_frames,
		used_reorder_dpb_size_margin);

	active_buffer_spec_num =
		dec_dpb_size
		+ used_reorder_dpb_size_margin;

	if (active_buffer_spec_num > MAX_VF_BUF_NUM) {
		active_buffer_spec_num = MAX_VF_BUF_NUM;
		dec_dpb_size = active_buffer_spec_num
			- used_reorder_dpb_size_margin;
	}

	hw->dpb.mDPB.size = active_buffer_spec_num;

	if (hw->no_poc_reorder_flag)
		dec_dpb_size = 1;

	dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"%s profile_idc %d, chroma_format_idc %d\n", __func__, hw->dpb.mSPS.profile_idc, hw->dpb.chroma_format_idc);

	/*
	 * crop
	 * AV_SCRATCH_2
	 * bit 15: frame_mbs_only_flag
	 * bit 13-14: chroma_format_idc
	 */
	hw->seq_info = param2;
	frame_mbs_only_flag = (hw->seq_info >> 15) & 0x01;
	if (hw->dpb.mSPS.profile_idc != 100 &&
		hw->dpb.mSPS.profile_idc != 110 &&
		hw->dpb.mSPS.profile_idc != 122 &&
		hw->dpb.mSPS.profile_idc != 144) {
		hw->dpb.chroma_format_idc = 1;
	}
	chroma_format_idc = hw->dpb.chroma_format_idc;

	/*
	 * AV_SCRATCH_6 bit 31-16 =  (left  << 8 | right ) << 1
	 * AV_SCRATCH_6 bit 15-0 =  (top << 8  | bottom ) <<
	 *                          (2 - frame_mbs_only_flag)
	 */
	switch (chroma_format_idc) {
		case 1:
			sub_width_c = 2;
			sub_height_c = 2;
			break;

		case 2:
			sub_width_c = 2;
			sub_height_c = 1;
			break;

		case 3:
			sub_width_c = 1;
			sub_height_c = 1;
			break;

		default:
			break;
	}

	if (chroma_format_idc == 0) {
		crop_right = hw->dpb.frame_crop_right_offset;
		crop_bottom = hw->dpb.frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);

		crop_left = hw->dpb.frame_crop_left_offset;
		crop_top = hw->dpb.frame_crop_top_offset * (2 - frame_mbs_only_flag);
	} else {
		crop_right = sub_width_c * hw->dpb.frame_crop_right_offset;
		crop_bottom = sub_height_c * hw->dpb.frame_crop_bottom_offset *
			(2 - frame_mbs_only_flag);

		crop_left = sub_width_c * hw->dpb.frame_crop_left_offset;
		crop_top = sub_height_c * hw->dpb.frame_crop_top_offset * (2 - frame_mbs_only_flag);
	}

	frame_width = mb_width << 4;
	frame_height = mb_height << 4;

	hw->double_write_mode = get_double_write_mode(hw);
	hw->bForceInterlace	= check_force_interlace(hw, frame_width, frame_height);
	ps->profile 		= level_idc;
	ps->ref_frames 		= max_reference_size;
	ps->mb_width 		= mb_width;
	ps->mb_height 		= mb_height;
	ps->visible_width	= frame_width - crop_right - crop_left;
	ps->visible_height	= frame_height - crop_bottom - crop_top;
	ps->coded_width		= vdec_width_align_force(frame_width, hw->canvas_mode);  //ALIGN(mb_width << 4, 64);
	ps->coded_height	= ALIGN(mb_height << 4, 64);
	/* +1 for two frames in one packet */
	ps->dpb_frames		= one_packet_multi_frames_multi_run ? dec_dpb_size : dec_dpb_size + 1;
	ps->dpb_margin		= used_reorder_dpb_size_margin;
	ps->dpb_size		= active_buffer_spec_num;
	ps->field = (!hw->is_interlace) && frame_mbs_only_flag ?
		V4L2_FIELD_NONE : V4L2_FIELD_INTERLACED;
	ps->field = hw->bForceInterlace ? V4L2_FIELD_INTERLACED : ps->field;
	ps->bitdepth = hw->dpb.bit_depth_luma;

	set_double_write_config(hw, ps->field);
	if (hw->init_set_dw_flag)
		set_mmu_parm_config(hw);

	/*
	 * 4K H264 interlace(MBAFF) streams require conversion field
	 * VDEC use V4L2_FIELD_NONE
	 * upper layer use V4L2_FIELD_INTERLACED
	 */
	ctx->force_report_interlace = false;
	if (is_cpu_t7() && ((ps->field == V4L2_FIELD_INTERLACED) &&
		is_over_interlace_size(ps->coded_width, ps->coded_height, interlace_size))) {
		ps->field = V4L2_FIELD_NONE;
		ctx->force_report_interlace = true;
		dpb_print(hw, 0,"%s force_report_interlace %d\n",
			__func__, ctx->force_report_interlace);
	}

	dpb_print(hw, PRINT_FLAG_DPB_DETAIL,
		"%s mmu_enable %d double_write_mode 0x%x\n",
		__func__, hw->mmu_enable, hw->double_write_mode);

	/* update reoder and margin num. */
	if (hw->res_ch_flag) {
		vdec_v4l_get_pic_info(ctx, &pic);
		ps->dpb_frames = pic.dpb_frames;
		ps->dpb_margin = pic.dpb_margin;
		hw->dpb_frames_bak = pic.dpb_frames;
		hw->dpb_margin_bak = pic.dpb_margin;
	}

	if ((hw->dpb.max_dec_frame_buffering < 16) &&
		(ps->dpb_frames >= 16) && (ps->coded_width > 1280) &&
		(ps->coded_height > 768)) {
		if (ps->field == V4L2_FIELD_NONE) {
			ps->dpb_frames = adjust_dpb_size;
		} else {
			ps->dpb_frames = adjust_dpb_size - 2;
		}
	}

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
		"Res:%dx%d, DPB size:%d, margin:%d, scan:%s\n",
		ps->visible_width, ps->visible_height,
		ps->dpb_frames, ps->dpb_margin,
		(ps->field == V4L2_FIELD_NONE) ? "P" : "I");

	return 0;
}

static int h264_mmu_page_num(int w, int h, bool is_bit_depth_10)
{
	int picture_size;
	int cur_mmu_4k_number, max_frame_num;

	picture_size = compute_losless_comp_body_size(w, h, is_bit_depth_10);
	cur_mmu_4k_number = ((picture_size + (PAGE_SIZE - 1)) >> PAGE_SHIFT);

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_SM1)
		max_frame_num = MAX_FRAME_8K_NUM;
	else
		max_frame_num = MAX_FRAME_4K_NUM;

	if (cur_mmu_4k_number > max_frame_num) {
		pr_err("over max !! cur_mmu_4k_number 0x%x width %d height %d\n",
			cur_mmu_4k_number, w, h);
		return -1;
	}

	return cur_mmu_4k_number;
}

static int h264_max_mmu_buf_size(int max_w, int max_h)
{
	int buf_size = 64;

	if ((max_w * max_h) > 0 &&
		(max_w * max_h) <= 1920*1088) {
		buf_size = 24;
	}
	return buf_size;
}

static int h264_get_header_size(int w, int h)
{
	w = ALIGN(w, 64);
	h = ALIGN(h, 64);

	if (IS_4K_SIZE(w, h))
		return MMU_COMPRESS_HEADER_SIZE_4K;

	return MMU_COMPRESS_HEADER_SIZE_1080P;
}

static void h264_get_comp_buf_info(struct aml_vdec_ps_infos *ps,
		struct vdec_comp_buf_info *info)
{
	int w = ps->mb_width << 4;
	int h = ps->mb_height << 4;

	info->max_size = h264_max_mmu_buf_size(w, h);
	info->header_size = h264_get_header_size(w,h);
	info->frame_buffer_size = h264_mmu_page_num(w, h, 0);

	pr_info("h264 get comp info: %d %d %d\n",
		info->max_size, info->header_size, info->frame_buffer_size);

	return;
}

static void h264_set_comp_info(struct aml_vcodec_ctx *ctx, struct aml_vdec_ps_infos *ps)
{
	struct vdec_comp_buf_info info;

	h264_get_comp_buf_info(ps, &info);
	vdec_v4l_set_comp_buf_info(ctx, &info);

	return;
}

static void h264_recycle_fence_vf(struct vdec_h264_hw_s *hw)
{
	if (hw->enable_fence) {
		mutex_lock(&hw->fence_mutex);
		vdec_recycle_fence_vf(&hw->fence_vf_s);
		mutex_unlock(&hw->fence_mutex);
	}
}

static void update_comp_info(struct aml_vcodec_ctx *ctx, void *hw)
{
	struct vdec_h264_hw_s *hw_s = (struct vdec_h264_hw_s *)hw;
	struct vdec_comp_buf_info info = { 0 };
	int w = ctx->picinfo.visible_width;
	int h = ctx->picinfo.visible_height;

	if (!w || !h) {
		dpb_err(hw_s, 0, "current comp_info w and h is 0\n");
		return;
	}
	dpb_print(hw_s, 0, "h264 update comp info\n");
	info.max_size = h264_max_mmu_buf_size(w, h);
	info.header_size = h264_get_header_size(w,h);
	info.frame_buffer_size = h264_mmu_page_num(w, h, 0);
	vdec_v4l_set_comp_buf_info(ctx, &info);
}

static int v4l_res_change(struct vdec_h264_hw_s *hw,
	u32 param1, u32 param2, u32 param3, u32 param4)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int ret = 0;
	int dec_dpb_size_change = 0;
	u32 dec_dpb_size;

	if (hw->dpb.dec_dpb_size != 0) {
		dec_dpb_size = get_dec_dpb_size_active(hw, param1, param4);
		dec_dpb_size_change = hw->dpb.dec_dpb_size!= dec_dpb_size;
	}

	if (ctx->param_sets_from_ucode &&
			hw->res_ch_flag == 0) {
		if (((param1 != 0 &&
			(hw->last_res_info.param1 & 0xffffff) != (param1 & 0xffffff)) || dec_dpb_size_change ||
			check_ip_change(hw, param1, param2)) && hw->last_res_info.param1 != 0) { /*picture size changed*/
			struct aml_vdec_ps_infos ps = {0};
			dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
				"h264 res_change\n");
			hw->report_res_info.param1 = param1;
			hw->report_res_info.param4 = param4;
			hw->report_res_info.dpb_size = dec_dpb_size;
			hw->res_change_need_double_check = 1;
			release_cur_decoding_buf(hw);
			ctx->v4l_resolution_change = 1;
			if (vmh264_get_ps_info(hw, param1,
				param2, param3, param4, &ps, 0) < 0) {
				dpb_print(hw, 0,
					"set parameters error\n");
			}
			hw->v4l_params_parsed = false;
			vdec_v4l_set_ps_infos(ctx, &ps);
			if (get_double_write_mode(hw) != 0x10) {
				h264_set_comp_info(ctx, &ps);
			}
			vdec_v4l_res_ch_event(ctx);
			hw->res_ch_flag = 1;
			if (hw->csd_info_count > 1) {
				hw->multi_frame_in_run = 1;
			}
			ctx->v4l_reqbuff_flag = false;
			amvdec_stop();
			if (hw->mmu_enable && !is_vdec_hevc_combine())
				amhevc_stop();
			hw->eos = 1;
			flush_dpb(p_H264_Dpb);
			vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, __LINE__);
			notify_v4l_eos(hw_to_vdec(hw));
			vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, 0);

			h264_recycle_fence_vf(hw); /*in buffer manager, recycle fence vf when res change*/

			ret = 1;
		}
	}

	return ret;
}

static bool v4l_resolution_double_check(struct vdec_h264_hw_s *hw,
	u32 param1, u32 param2, u32 param3, u32 param4)
{
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	u32 size_for_check = 0;
	u32 last_dpb_size = hw->dpb.dec_dpb_size;
	bool ret = false;

	if (hw->res_change_need_double_check) {
		if (hw->dpb.dec_dpb_size != 0)
			size_for_check = get_dec_dpb_size_active(hw, param1, param4);

		if (!ctx->v4l_reqbuff_flag) {
			hw->res_ch_flag = 0;
		} else if (ctx->v4l_reqbuff_flag &&
			((param1 != 0 &&
			hw->report_res_info.param1 != 0 &&
			(hw->report_res_info.param1 & 0x80ffffff) != (param1 & 0x80ffffff)) ||
			(size_for_check != 0 && hw->report_res_info.dpb_size != 0 &&
			(size_for_check != hw->report_res_info.dpb_size)))) {
			hw->res_ch_flag = 0;
			hw->dpb.dec_dpb_size = hw->report_res_info.dpb_size;
			hw->last_res_info.param1 = hw->report_res_info.param1;
			hw->last_res_info.param4 = hw->report_res_info.param4;
			hw->field = retrieve_filed_of_stream(hw, param1, param2);
		} else {
			ret = true;
		}

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"%s %s! reqbuff:%d flag:%d report:(param1:0x%x, param4:0x%x, dpb:%d), frame:(param1:0x%x, param4:0x%x, dpb:%d) last:(param1:0x%x, param4:0x%x, dpb:%d)\n",
			__func__, ret ? "pass" : "fail", ctx->v4l_reqbuff_flag, hw->res_ch_flag,
			hw->report_res_info.param1, hw->report_res_info.param4, hw->report_res_info.dpb_size,
			param1, param4, size_for_check,
			hw->last_res_info.param1, hw->report_res_info.param4, last_dpb_size);

		hw->res_change_need_double_check = 0;
	} else {
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "%s pass!\n", __func__);
		ret = true;
	}

	if (ret == false) {
		struct aml_vdec_ps_infos ps;
		if (vmh264_get_ps_info(hw, hw->last_res_info.param1, param2,
			param3, hw->last_res_info.param4, &ps, hw->dpb.dec_dpb_size) < 0) {
			dpb_print(hw, 0,
				"set parameters error\n");
		}
		if (hw->double_write_mode != 0x10) {
			h264_set_comp_info(ctx, &ps);
		}
		/*notice the v4l2 codec.*/
		vdec_v4l_set_ps_infos(ctx, &ps);
		vdec_v4l_res_ch_event(ctx);
		aml_buf_update_planes(&ctx->bm);
		if (!ctx->v4l_reqbuff_flag && ctx->resolution_event_done)
			vdec_v4l_post_event(ctx, V4L2_EVENT_RES_CHANGE_CLEAR);
	}

	ctx->resolution_event_done = false;
	return ret;
}

static void vh264_work_implement(struct vdec_h264_hw_s *hw,
	struct vdec_s *vdec, int from)
{
	/* finished decoding one frame or error,
	 * notify vdec core to switch context
	 */
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	if (hw->dec_result == DEC_RESULT_DONE) {
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_WORKER_START);
	} else if (hw->dec_result == DEC_RESULT_AGAIN) {
		vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_EVENT_AGAIN, CORE_MASK_VDEC_1);
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_WORKER_AGAIN);
	}
	dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
		"%s dec_result %d %x %x %x\n",
		__func__,
		hw->dec_result,
		READ_VREG(VLD_MEM_VIFIFO_LEVEL),
		READ_VREG(VLD_MEM_VIFIFO_WP),
		READ_VREG(VLD_MEM_VIFIFO_RP));

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_3, hw->dec_result);

	if (hw->enable_fence && (hw->fence_mode_buf_status == FENCE_MODE_BUF_POSTED) && vdec->sync->fence) {
		int ret = dma_fence_get_status(vdec->sync->fence);
		if (ret == 0) {
			/* notify signal to wake up wq of fence. */
			if (fence_drop_error_frame) {
				vdec_fence_status_set(vdec->sync->fence, -1);
				dpb_print(hw, 0,
					"%s, enable_fence, vdec_fence_status_set error.\n",
					__FUNCTION__);
			}
			dpb_print(hw, 0,
				"%s, enable_fence, frame error and fence is not signaled, signal once.\n",
				__FUNCTION__);
			vdec_timeline_increase(vdec->sync, 1);
			hw->fence_mode_buf_status = FENCE_MODE_BUF_SIGNALED;
		}
	}

	if (!hw->mmu_enable) {
		mutex_lock(&vmh264_mutex);
		dealloc_buf_specs(hw, 0);
		mutex_unlock(&vmh264_mutex);
	}
	hw->save_reg_f = READ_VREG(AV_SCRATCH_F);
	hw->dpb.last_dpb_status = hw->dpb.dec_dpb_status;
	if (hw->dec_result == DEC_RESULT_CONFIG_PARAM) {
		u32 param1 = READ_VREG(AV_SCRATCH_1);
		u32 param2 = READ_VREG(AV_SCRATCH_2);
		u32 param3 = READ_VREG(AV_SCRATCH_6);
		u32 param4 = READ_VREG(AV_SCRATCH_B);
		u8 *trans_data_buf = (u8 *)hw->aux_addr;
		int mb_width = 0;
		int mb_total = 0;
		int mb_height = 0;
		int frame_width = 0;
		int frame_height = 0;
		int ret_is_csd_valid = 0;
		mb_width = param3 & 0xfff;
		mb_total = (param3 >> 12) & 0xfffff;
		if (!mb_width && mb_total) /*for 4k2k*/
			mb_width = 256;
		if (mb_width)
			mb_height = mb_total / mb_width;
		frame_width = mb_width << 4;
		frame_height = mb_height << 4;

		ret_is_csd_valid = is_csd_valid(hw, mb_width, mb_height, param2, param4);
		if (ret_is_csd_valid != RES_RET_NORMAL) {
			dpb_print(hw, 0,
				"!!!wrong csd info mb_width/mb_height (0x%x/0x%x), w:%d h:%d, ret:%d\n",
				mb_width,
				mb_height,
				frame_width,
				frame_height,
				ret_is_csd_valid);
			if (ret_is_csd_valid == RES_RET_OVERSIZE) {
				hw->stat |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
				vdec_v4l_post_error_event(hw->v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
			}
			hw->init_flag = 0;

			hw->csd_error_flag = 1;
			hw->csd_restore_flag = true;
			hw->reset_bufmgr_flag = 1;
			hw->dec_result = DEC_RESULT_ERROR_DATA;
			vdec_schedule_work(&hw->work);
			return;
		}

		if (trans_data_buf[7] == AUX_TAG_SEI) {
			int pic_struct;

			if (hw->sei_need_parse == true) {
				parse_sei_data(hw, hw->sei_data_buf, hw->sei_data_len, false, NULL);
				if (hw->unsupport_format) {
					hw->dec_result = DEC_RESULT_ERROR_DATA;
					vdec_schedule_work(&hw->work);
					vdec_v4l_post_error_event(hw->v4l2_ctx, DECODER_EMERGENCY_UNSUPPORT);
					return;
				}
			}
			pic_struct = p_H264_Dpb->dpb_param.l.data[PICTURE_STRUCT];
			hw->is_interlace = ((pic_struct == PIC_TOP) || (pic_struct == PIC_BOT) ||
				(pic_struct == PIC_TOP_BOT) || (pic_struct == PIC_BOT_TOP) ||
				(pic_struct == PIC_TOP_BOT_TOP) || (pic_struct == PIC_BOT_TOP_BOT)) ?  1: 0;
			dpb_print(hw,
					PRINT_FLAG_UCODE_EVT,
					"pic_struct %d is_interlace %d\n", pic_struct,
					hw->is_interlace);
		}

		if (ctx->param_sets_from_ucode) {
			if (!v4l_res_change(hw, param1, param2, param3, param4)) {
				if (!hw->v4l_params_parsed) {
					struct aml_vdec_ps_infos ps = {0};

					dpb_print(hw,
						PRINT_FLAG_DEC_DETAIL,
						"h264 parsered csd data\n");

					if (v4l_resolution_double_check(hw, param1, param2, param3, param4)) {
						if (vmh264_get_ps_info(hw,
							param1, param2,
							param3, param4, &ps, 0) < 0) {
							dpb_print(hw, 0,
								"set parameters error\n");
							if (vdec_stream_based(vdec)) {
								vh264_report_pts(hw);
								hw->dec_result = DEC_RESULT_DONE;
								vdec_schedule_work(&hw->work);
								return;
							}
						}

						hw->v4l_params_parsed = true;
						ctx->decoder_status_info.frame_height = ps.visible_height;
						ctx->decoder_status_info.frame_width = ps.visible_width;
						if (get_double_write_mode(hw) != 0x10) {
							h264_set_comp_info(ctx, &ps);
						}
						vdec_v4l_set_ps_infos(ctx, &ps);
						ctx->dec_intf.decinfo_event_report(ctx, AML_DECINFO_EVENT_STATISTIC, NULL);

						hw->frame_width = ps.visible_width;
						hw->frame_height = ps.visible_height;
						v4l_vmh264_collect_stream_info(vdec, hw, &ps);
						if (hw->res_ch_flag) {
							hw->res_ch_flag = 0;
							dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "%s %d param1:%px param2:%px param3:%px param4:%px\n",
								__func__, __LINE__, param1, param2, param3, param4);
							if (vh264_set_params(hw, param1,
								param2, param3, param4, false, false) < 0) {
								hw->init_flag = 0;

								hw->csd_error_flag = 1;
								hw->csd_restore_flag = true;
								hw->reset_bufmgr_flag = 1;
								dpb_print(hw, 0, "set parameters error0, init_flag: %u, csd_error_flag %d\n",
										hw->init_flag, hw->csd_error_flag);;
								hw->dec_result = DEC_RESULT_ERROR_DATA;
								vdec_schedule_work(&hw->work);
								return;
							}
							hw->csd_error_flag = 0;
							hw->csd_restore_flag = false;
							hw->csd_restore_timeout_num = 0;
						}
						hw->last_res_info.param1 = param1;
						hw->last_res_info.param4 = param4;
						hw->field = retrieve_filed_of_stream(hw, param1, param2);
						hw->last_res_info.max_ref_size = (param1 >> 24) & 0xf;
						hw->last_res_info.is_interlace = hw->is_interlace;
					}
					amvdec_stop();
					if (hw->mmu_enable && !is_vdec_hevc_combine()) {
						amhevc_stop();
					}
					ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_WORKER_START);
				} else {
					hw->res_ch_flag = 0;
					if (vh264_set_params(hw, param1,
						param2, param3, param4, false, false) < 0) {
						hw->init_flag = 0;

						hw->csd_error_flag = 1;
						hw->csd_restore_flag = true;
						hw->reset_bufmgr_flag = 1;
						dpb_print(hw, 0, "set parameters error1, init_flag: %u, csd_error_flag %d\n",
									hw->init_flag, hw->csd_error_flag);
						hw->dec_result = DEC_RESULT_ERROR_DATA;
						vdec_schedule_work(&hw->work);
						return;
					}

					hw->csd_error_flag = 0;
					hw->csd_restore_flag = false;
					hw->csd_restore_timeout_num = 0;
					hw->last_res_info.max_ref_size = (param1 >> 24) & 0xf;
					hw->last_res_info.is_interlace = hw->is_interlace;

					WRITE_VREG(AV_SCRATCH_0, (hw->max_reference_size<<24) |
						(hw->dpb.mDPB.size<<16) |
						(hw->dpb.mDPB.size<<8));
					start_process_time(hw);
					vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_DECODER_START, CORE_MASK_VDEC_1);
					return;
				}
			}
		} else {
			if (vh264_set_params(hw, param1,
				param2, param3, param4, false, false) < 0) {
				hw->init_flag = 0;

				hw->csd_error_flag = 1;
				hw->csd_restore_flag = true;
				hw->reset_bufmgr_flag = 1;
				dpb_print(hw, 0, "set parameters error2, init_flag: %u, csd_error_flag %d\n",
							hw->init_flag, hw->csd_error_flag);

				hw->dec_result = DEC_RESULT_ERROR_DATA;
				vdec_schedule_work(&hw->work);
				return;
			}

			hw->csd_error_flag = 0;
			hw->csd_restore_flag = false;
			hw->csd_restore_timeout_num = 0;
			hw->last_res_info.max_ref_size = (param1 >> 24) & 0xf;
			hw->last_res_info.is_interlace = hw->is_interlace;

			WRITE_VREG(AV_SCRATCH_0, (hw->max_reference_size<<24) |
				(hw->dpb.mDPB.size<<16) |
				(hw->dpb.mDPB.size<<8));
			start_process_time(hw);
			vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_DECODER_START, CORE_MASK_VDEC_1);
			return;
		}
	} else
	if (((hw->dec_result == DEC_RESULT_GET_DATA) ||
		(hw->dec_result == DEC_RESULT_GET_DATA_RETRY))
		&& (hw_to_vdec(hw)->next_status !=
		VDEC_STATUS_DISCONNECTED)) {
		if (!vdec_has_more_input(vdec)) {
			hw->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&hw->work);
			return;
		}

		if (hw->dec_result == DEC_RESULT_GET_DATA) {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s DEC_RESULT_GET_DATA %x %x %x\n",
				__func__,
				READ_VREG(VLD_MEM_VIFIFO_LEVEL),
				READ_VREG(VLD_MEM_VIFIFO_WP),
				READ_VREG(VLD_MEM_VIFIFO_RP));
			mutex_lock(&hw->chunks_mutex);
			vdec_vframe_dirty(vdec, hw->chunk);
			hw->chunk = NULL;
			mutex_unlock(&hw->chunks_mutex);
			if (ctx->es_free)
				ctx->es_free(ctx, vdec->vbuf.buf_rp);
			if (ctx->scatter_es_free)
				ctx->scatter_es_free(ctx);
			vdec_clean_input(vdec);
			hw->multi_frame_unfinish = 0;
		}
		if ((hw->dec_result == DEC_RESULT_GET_DATA_RETRY) &&
			((1000 * (jiffies - hw->get_data_start_time) / HZ)
			> get_data_timeout_val)) {
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s DEC_RESULT_GET_DATA_RETRY timeout\n",
				__func__);
			goto result_done;
		}
		if (is_buffer_available(vdec)) {
			int r;
			int decode_size;
			r = vdec_prepare_input(vdec, &hw->chunk);
			if (r < 0 && (hw_to_vdec(hw)->next_status !=
						VDEC_STATUS_DISCONNECTED)) {
				hw->dec_result = DEC_RESULT_GET_DATA_RETRY;

				dpb_print(hw,
					PRINT_FLAG_VDEC_DETAIL,
					"vdec_prepare_input: Insufficient data\n");
				vdec_schedule_work(&hw->work);
				return;
			}
			hw->chunk_offset = hw->chunk->offset;
			hw->chunk_size = hw->chunk->size;
			WRITE_VREG(AV_SCRATCH_1, 0);
			hw->dec_result = DEC_RESULT_NONE;
			dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
				"%s: chunk size 0x%x\n", __func__, hw->chunk_size);

			if (dpb_is_debug(DECODE_ID(hw),
				PRINT_FRAMEBASE_DATA)) {
				int jj;
				u8 *data = NULL;

				if (!hw->chunk->block->is_mapped)
					data = codec_mm_vmap(
						hw->chunk->block->start +
						hw->chunk_offset, r);
				else
					data = ((u8 *)
						hw->chunk->block->start_virt)
						+ hw->chunk_offset;

				for (jj = 0; jj < r; jj++) {
					if ((jj & 0xf) == 0)
						dpb_print(hw,
						PRINT_FRAMEBASE_DATA,
							"%06x:", jj);
					dpb_print_cont(hw,
					PRINT_FRAMEBASE_DATA,
						"%02x ", data[jj]);
					if (((jj + 1) & 0xf) == 0)
						dpb_print_cont(hw,
						PRINT_FRAMEBASE_DATA,
							"\n");
				}
				dpb_print_cont(hw, PRINT_FRAMEBASE_DATA, "\n");
				if (!hw->chunk->block->is_mapped)
					codec_mm_unmap_phyaddr(data);
			}
			WRITE_VREG(POWER_CTL_VLD,
				READ_VREG(POWER_CTL_VLD) |
					(0 << 10) | (1 << 9) | (1 << 6));
			WRITE_VREG(H264_DECODE_INFO, (1<<13));
			decode_size = hw->chunk_size +
				(hw->chunk_offset & (VDEC_FIFO_ALIGN - 1));
			WRITE_VREG(H264_DECODE_SIZE, decode_size);
			WRITE_VREG(VIFF_BIT_CNT, decode_size * 8);
			vdec_enable_input(vdec);

			WRITE_VREG(DPB_STATUS_REG, H264_ACTION_SEARCH_HEAD);
			start_process_time(hw);
		} else{
			if (hw_to_vdec(hw)->next_status
				!=	VDEC_STATUS_DISCONNECTED) {
				hw->dec_result = DEC_RESULT_GET_DATA_RETRY;
				vdec_schedule_work(&hw->work);
			}
		}
		return;
	} else if (hw->dec_result == DEC_RESULT_DONE ||
		hw->dec_result == DEC_RESULT_TIMEOUT) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
		if (hw->dec_result == DEC_RESULT_TIMEOUT && hw->mmu_enable) {
			hevc_sao_wait_done(hw);
		}

		if ((hw->dec_result == DEC_RESULT_TIMEOUT) &&
				!hw->i_only && (hw->error_proc_policy & 0x2)) {
			struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
			hw->data_flag |= ERROR_FLAG;
			dpb_print(hw, 0,
				"%s, decode timeout store in dpb\n", __func__);
			if (p_H264_Dpb->mVideo.dec_picture != NULL) {
				hw->dpb.mVideo.dec_picture->data_flag |= ERROR_FLAG;
				dpb_print(hw, 0,
				"%s, dec_picture->data_flag %d hw->data_flag %d\n", __func__, hw->data_flag,
				hw->dpb.mVideo.dec_picture->data_flag);
			}
			vh264_pic_done_proc(vdec);

		}
result_done:
		{
			if (hw->error_proc_policy & 0x8000) {
				struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
				int i;
				struct DecodedPictureBuffer *p_Dpb = &p_H264_Dpb->mDPB;

				for (i = 0; i < p_Dpb->used_size; i++) {
					int i_flag = p_Dpb->fs[i]->bottom_field || p_Dpb->fs[i]->top_field;
					int threshold = (i_flag || (hw->max_reference_size >= 12)) ? ((50 + p_Dpb->used_size) * 2)  : 50 + p_Dpb->used_size;
					if ((p_Dpb->fs[i]->dpb_frame_count + threshold
							< p_H264_Dpb->dpb_frame_count) &&
						p_Dpb->fs[i]->is_reference &&
						!p_Dpb->fs[i]->is_long_term &&
						p_Dpb->fs[i]->is_output) {
						dpb_print(hw,
							0,
							"unmark reference dpb_frame_count difference large in dpb\n");
						unmark_for_reference(p_Dpb, p_Dpb->fs[i]);
						update_ref_list(p_Dpb);
					}
				}
			}
		}

		h264_mmu_box_free_idx_tail(hw);
		/*
		 * The variable ctx points to hw->v4l2_ctx.
		 */
		/* coverity[uninit_use] */
		ctx->decoder_status_info.decoder_count++;
		decode_frame_count[DECODE_ID(hw)]++;

		if (hw->dpb.mSlice.slice_type == I_SLICE) {
			hw->gvs.i_decoded_frames++;
		} else if (hw->dpb.mSlice.slice_type == P_SLICE) {
			hw->gvs.p_decoded_frames++;
		} else if (hw->dpb.mSlice.slice_type == B_SLICE) {
			hw->gvs.b_decoded_frames++;
		}
		amvdec_stop();

		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s dec_result %d %x %x %x\n",
			__func__,
			hw->dec_result,
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP));
		mutex_lock(&hw->chunks_mutex);
		vdec_vframe_dirty(hw_to_vdec(hw), hw->chunk);
		if (hw->dpb.dec_dpb_status == H264_PIC_DATA_DONE) {
			u32 size;
			if (vdec_frame_based(vdec)) {
				size = hw->chunk_size - (READ_VREG(VIFF_BIT_CNT) >> 3);
				if (size == 0)
					vdec_code_rate(vdec, hw->chunk_size);
				else
					vdec_code_rate(vdec, size);
			} else if (vdec_stream_based(vdec)) {
				size = hw->stream_size - (READ_VREG(VIFF_BIT_CNT) >> 3);
				if (size == 0)
					vdec_code_rate(vdec, hw->stream_size);
				else
					vdec_code_rate(vdec, size);
			}
		}
		hw->chunk = NULL;
		mutex_unlock(&hw->chunks_mutex);
		if (ctx->es_free)
			ctx->es_free(ctx, vdec->vbuf.buf_rp);
		if (ctx->scatter_es_free)
			ctx->scatter_es_free(ctx);
		hw->multi_frame_unfinish = 0;
	} else if (hw->dec_result == DEC_RESULT_AGAIN) {
		/*
			stream base: stream buf empty or timeout
			frame base: vdec_prepare_input fail
		*/
		if (!vdec_has_more_input(vdec) && (hw_to_vdec(hw)->next_status !=
			VDEC_STATUS_DISCONNECTED) && (hw->no_decoder_buffer_flag == 0)) {
			hw->dec_result = DEC_RESULT_EOS;
			vdec_schedule_work(&hw->work);
			return;
		}
		amvdec_stop();
		if (hw->mmu_enable && !is_vdec_hevc_combine())
			amhevc_stop();
		hw->no_decoder_buffer_flag = 0;
	} else if (hw->dec_result == DEC_RESULT_EOS) {
		struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s: end of stream\n", __func__);
		amvdec_stop();
		if (hw->mmu_enable && !is_vdec_hevc_combine())
			amhevc_stop();
		hw->eos = 1;
		flush_dpb(p_H264_Dpb);

		vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, __LINE__);
		notify_v4l_eos(hw_to_vdec(hw));
		vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_4, 0);

		mutex_lock(&hw->chunks_mutex);
		vdec_vframe_dirty(hw_to_vdec(hw), hw->chunk);
		hw->chunk = NULL;
		mutex_unlock(&hw->chunks_mutex);
		if (ctx->es_free)
			ctx->es_free(ctx, vdec->vbuf.buf_rp);
		if (ctx->scatter_es_free)
			ctx->scatter_es_free(ctx);
		vdec_clean_input(vdec);
		hw->multi_frame_unfinish = 0;
	} else if (hw->dec_result == DEC_RESULT_FORCE_EXIT) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s: force exit\n", __func__);
		amvdec_stop();
		if (hw->mmu_enable && !is_vdec_hevc_combine())
			amhevc_stop();
		if (hw->stat & STAT_ISR_REG) {
			vdec_free_irq(VDEC_IRQ_1, (void *)hw);
			hw->stat &= ~STAT_ISR_REG;
		}
	} else if (hw->dec_result == DEC_RESULT_NEED_MORE_BUFFER) {
		struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
		bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);
		if (!is_buffer_available(vdec)) {
			if (vdec->next_status == VDEC_STATUS_DISCONNECTED)
				hw->dec_result = DEC_RESULT_AGAIN;
			else
				hw->dec_result = DEC_RESULT_NEED_MORE_BUFFER;

			vdec_schedule_work(&hw->work);
		} else {
			if (hw->bufmgr_err_flag) {
				hw->dec_result = DEC_RESULT_ERROR_DATA;
				vdec_schedule_work(&hw->work);
			}
			hw->get_data_count = 0x7fffffff;
			WRITE_VREG(DPB_STATUS_REG, H264_ACTION_SEARCH_HEAD);
			decode_frame_count[DECODE_ID(hw)]++;
			ctx->decoder_status_info.decoder_count++;

			if (p_H264_Dpb->mSlice.slice_type == I_SLICE) {
				hw->gvs.i_decoded_frames++;
			} else if (p_H264_Dpb->mSlice.slice_type == P_SLICE) {
				hw->gvs.p_decoded_frames++;
			} else if (p_H264_Dpb->mSlice.slice_type == B_SLICE) {
				hw->gvs.b_decoded_frames++;
			}
			start_process_time(hw);
		}
		return;
	} else if (hw->dec_result == DEC_RESULT_ERROR_DATA) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s dec_result %d %x %x %x\n",
			__func__,
			hw->dec_result,
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP));

		if (input_frame_based(vdec))
			vdec_v4l_post_error_frame_event(ctx);
		else
			vh264_report_pts(hw);

		amvdec_stop();
		if (hw->mmu_enable && !is_vdec_hevc_combine())
			amhevc_stop();
		mutex_lock(&hw->chunks_mutex);
		vdec_vframe_dirty(hw_to_vdec(hw), hw->chunk);
		hw->chunk = NULL;
		mutex_unlock(&hw->chunks_mutex);
		if (ctx->es_free)
			ctx->es_free(ctx, vdec->vbuf.buf_rp);
		if (ctx->scatter_es_free)
			ctx->scatter_es_free(ctx);
		hw->multi_frame_unfinish = 0;
	} else if (hw->dec_result == DEC_RESULT_UNFINISH) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s, DEC_RESULT_UNFINISH\n", __func__);
		amvdec_stop();
		if (hw->dpb.dec_dpb_status == H264_PIC_DATA_DONE) {
			u32 size;
			if (vdec_frame_based(vdec)) {
				size = hw->chunk_size - (READ_VREG(VIFF_BIT_CNT) >> 3);
				if (size == 0)
					vdec_code_rate(vdec, hw->chunk_size);
				else
					vdec_code_rate(vdec, size);
			} else if (vdec_stream_based(vdec)) {
				size = hw->stream_size - (READ_VREG(VIFF_BIT_CNT) >> 3);
				if (size == 0)
					vdec_code_rate(vdec, hw->stream_size);
				else
					vdec_code_rate(vdec, size);
			}
		}

		{
			if (hw->error_proc_policy & 0x8000) {
				struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
				int i;
				struct DecodedPictureBuffer *p_Dpb = &p_H264_Dpb->mDPB;

				for (i = 0; i < p_Dpb->used_size; i++) {
					int i_flag = p_Dpb->fs[i]->bottom_field || p_Dpb->fs[i]->top_field;
					int threshold = (i_flag || (hw->max_reference_size >= 12)) ? ((50 + p_Dpb->used_size) * 2)  : 50 + p_Dpb->used_size;
					if ((p_Dpb->fs[i]->dpb_frame_count + threshold
							< p_H264_Dpb->dpb_frame_count) &&
						p_Dpb->fs[i]->is_reference &&
						!p_Dpb->fs[i]->is_long_term &&
						p_Dpb->fs[i]->is_output) {
						dpb_print(hw,
							0,
							"unmark reference dpb_frame_count difference large in dpb\n");
						unmark_for_reference(p_Dpb, p_Dpb->fs[i]);
						update_ref_list(p_Dpb);
					}
				}
			}
		}

		h264_mmu_box_free_idx_tail(hw);

		hw->multi_frame_unfinish = 1;
	}

	if (p_H264_Dpb->mVideo.dec_picture) {
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS, "%s, release decoded picture\n", __func__);
		release_cur_decoding_buf(hw);
	}

	if (hw->stat & STAT_VDEC_RUN) {
		hw->stat &= ~STAT_VDEC_RUN;
	}
	/*disable mbox interrupt */
	WRITE_VREG(ASSIST_MBOX1_MASK, 0);
	del_timer_sync(&hw->check_timer);
	hw->stat &= ~STAT_TIMER_ARM;
#ifdef DETECT_WRONG_MULTI_SLICE
	if (hw->dec_result != DEC_RESULT_AGAIN)
		hw->last_picture_slice_count = 0;
#endif
	ATRACE_COUNTER(hw->trace.decode_work_time_name, TRACE_WORK_WAIT_SEARCH_DONE_START);
	if (vdec->is_scatter_input_mode) {
		scatter_input_wait_idle();
	} else {
		wait_vmh264_search_done(hw);
	}
	ATRACE_COUNTER(hw->trace.decode_work_time_name, TRACE_WORK_WAIT_SEARCH_DONE_END);
	/* mark itself has all HW resource released and input released */
	if (is_use_dcac_dma_hw()) {
		WRITE_VREG(DCAC_DMA_HW_CTL_CFG, 0);
	}

	/* reset vdec assist for continue timeout when mmu enabled */
	if (is_vdec_hevc_combine() && hw->mmu_enable && (hw->dec_result == DEC_RESULT_TIMEOUT)) {
		CLEAR_VREG_MASK(VLD_MEM_VIFIFO_CONTROL, 1 << 1);
		arb_ctrl_wait_idle(0);
		WRITE_VREG(DOS_SW_RESET0, (1 << 2));
		WRITE_VREG(DOS_SW_RESET0, 0);
		arb_ctrl_wait_idle(1);

		WRITE_VREG_BITS(DOS_GCLK_EN0, 0x3ff, 0, 10);
		WRITE_VREG(GCLK_EN, 0x3ff);
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (hw->switch_dvlayer_flag) {
		if (vdec->slave)
			vdec_set_next_sched(vdec, vdec->slave);
		else if (vdec->master)
			vdec_set_next_sched(vdec, vdec->master);
	} else if (vdec->slave || vdec->master)
		vdec_set_next_sched(vdec, vdec);
#endif

	if (from == 1) {
		/* This is a timeout work */
		if (work_pending(&hw->work)) {
			/*
			 * The vh264_work arrives at the last second,
			 * give it a chance to handle the scenario.
			 */
			return;
		}
	}

	if (hw->dec_result == DEC_RESULT_DONE || hw->dec_result == DEC_RESULT_CONFIG_PARAM) {
		ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_WORKER_END);
	}

	if (vdec->avbc_dump_enable) {
		struct vframe_s *vf = NULL;
		struct aml_buf *aml_buf = NULL;
		while (kfifo_get(&vdec->avbc_dump_q, &vf)) {
			if (vf) {
				aml_buf = (struct aml_buf *)vf->v4l_mem_handle;
				decoder_do_avbc_check(vdec, vf);
				aml_buf_put_ref(&ctx->bm, aml_buf);
				dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
					"%s:avbc dump buf_index:%d aml_buf:0x%x\n",
					__func__, BUFSPEC_INDEX(vf->index), aml_buf);
			} else {
				dpb_print(hw, 0,
					"%s:avbc dump err vf:0x%x\n", __func__, vf);
			}
		}
	}

	hw->timeout_flag = TIMEOUT_INIT;
	/* mark itself has all HW resource released and input released */
	vdec_core_finish_run(vdec, hw->mask & (~CORE_MASK_COMBINE));

	if (ctx->param_sets_from_ucode &&
		!hw->v4l_params_parsed)
		vdec_v4l_write_frame_sync(ctx);


	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_0, 0);

	if (from == 1)
		hw->timeout_processing = 0;

	if (hw->vdec_cb)
		hw->vdec_cb(hw_to_vdec(hw), hw->vdec_cb_arg, CORE_MASK_VDEC_1);
}


static void vh264_work(struct work_struct *work)
{
	struct vdec_h264_hw_s *hw = container_of(work,
		struct vdec_h264_hw_s, work);
	struct vdec_s *vdec = hw_to_vdec(hw);

	vh264_work_implement(hw, vdec, 0);
}


static void vh264_timeout_work(struct work_struct *work)
{
	struct vdec_h264_hw_s *hw = container_of(work,
		struct vdec_h264_hw_s, timeout_work);
	struct vdec_s *vdec = hw_to_vdec(hw);
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	hw->timeout_processing = 1;
	if (vdec_frame_based(vdec) &&
		(hw->i_only || !(hw->error_proc_policy & 0x2))) {
		buf_ref_process_for_exception(hw);
		vdec_v4l_post_error_frame_event(ctx);
	}
	vh264_work_implement(hw, vdec, 1);
}

static unsigned long run_ready(struct vdec_s *vdec, unsigned long mask)
{
	bool ret = 0;
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)vdec->private;
	struct aml_vcodec_ctx *ctx =
		(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	int tvp = vdec_secure(hw_to_vdec(hw)) ?
		CODEC_MM_FLAGS_TVP : 0;

	if (hw->timeout_processing &&
	    (work_pending(&hw->work) || work_busy(&hw->work) ||
	    work_pending(&hw->timeout_work) || work_busy(&hw->timeout_work))) {
		dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
			  "h264 work pending, not ready for run.\n");
		return 0;
	}
	hw->timeout_processing = 0;
	if (!hw->first_sc_checked && hw->mmu_enable) {
		int size = decoder_mmu_box_sc_check(ctx->bm.mmu, tvp);
		hw->first_sc_checked =1;
		dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
			"vmh264 cached=%d  need_size=%d speed= %lld ms\n",
			size, (ctx->comp_info.max_size >> PAGE_SHIFT),
			(get_jiffies_64() - hw->sc_start_time) * (1000/HZ));
	}

	if (vdec_stream_based(vdec) && (hw->init_flag == 0)
		&& pre_decode_buf_level != 0) {
		u32 rp, wp, level;
		if ( vdec->is_scatter_input_mode) {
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
		if (level < pre_decode_buf_level)
			return PRE_LEVEL_NOT_ENOUGH;
	}

#ifndef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vdec->master)
		return 0;
#endif
	if (hw->eos)
		return 0;

	if (hw->stat & DECODER_FATAL_ERROR_NO_MEM)
		return 0;

	if (disp_vframe_valve_level &&
		kfifo_len(&hw->display_q) >=
		disp_vframe_valve_level) {
		hw->valve_count--;
		if (hw->valve_count <= 0)
			hw->valve_count = 2;
		else
			return 0;
	}
	if (hw->next_again_flag &&
		(!vdec_frame_based(vdec))  && !vdec->is_scatter_input_mode) {
		u32 parser_wr_ptr = STBUF_READ(&vdec->vbuf, get_wp);
		if (parser_wr_ptr >= hw->pre_parser_wr_ptr &&
			(parser_wr_ptr - hw->pre_parser_wr_ptr) <
			again_threshold) {
			int r = vdec_sync_input(vdec);
				dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
					"%s buf level:%x\n",  __func__, r);
			return 0;
		}

		if ((is_support_no_parser()) && (hw->pre_parser_wr_ptr != 0) &&
			(parser_wr_ptr == hw->pre_parser_wr_ptr) && !vdec->input.eos) {
				dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
					"%s no stream data!\n",  __func__);
				return PRE_LEVEL_NOT_ENOUGH;
		}
	}

	if (h264_debug_flag & 0x20000000) {
		ret = 1;
	} else {
		if (is_last_buffer_with_one_field(hw)) {
			ret = 1;
			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"%s, %d, is_last_buffer_with_one_field, ret:%d\n",  __func__, __LINE__, ret);
		} else
			ret = is_buffer_available(vdec);
	}

#ifdef CONSTRAIN_MAX_BUF_NUM
	if (ret && (hw->dpb.mDPB.size > 0)) { /*make sure initialized*/
		if (run_ready_max_vf_only_num > 0 &&
			get_vf_ref_only_buf_count(hw) >=
			run_ready_max_vf_only_num
			)
			ret = 0;
		if (run_ready_display_q_num > 0 &&
			kfifo_len(&hw->display_q) >=
			run_ready_display_q_num)
			ret = 0;
		/*avoid more buffers consumed when
		switching resolution*/
		if (run_ready_max_buf_num == 0xff &&
			get_used_buf_count(hw) >
			hw->dpb.mDPB.size)
			ret = 0;
		else if (run_ready_max_buf_num &&
			get_used_buf_count(hw) >=
			run_ready_max_buf_num)
			ret = 0;
		if (ret == 0) {
			bufmgr_h264_remove_unused_frame(&hw->dpb, 0);
			if (is_last_buffer_with_one_field(hw)) {
				ret = 1;
				dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
					"%s, %d, is_last_buffer_with_one_field, ret:%d\n",	__func__, __LINE__, ret);
			} else
				ret = is_buffer_available(vdec);
		}
	}
#endif

	if (hw->v4l_params_parsed) {
		if (is_last_buffer_with_one_field(hw))
			ret = 1;
		else if (is_buffer_available(vdec))
			ret = 1;
		else
			ret = 0;
	} else {
		if (ctx->v4l_resolution_change)
			ret = 0;
	}

	if (ret)
		not_run_ready[DECODE_ID(hw)] = 0;
	else
		not_run_ready[DECODE_ID(hw)]++;
	if (vdec->parallel_dec == 1) {
		if (hw->mmu_enable == 0 && hw->double_write_mode == DM_YUV_ONLY)
			return ret ? (CORE_MASK_VDEC_1) : 0;
		else {
			if (is_support_dual_core())
				return ret ? (CORE_MASK_VDEC_1 | CORE_MASK_HEVC | CORE_MASK_HEVC_BACK) : 0;
			else
				return ret ? (CORE_MASK_VDEC_1 | CORE_MASK_HEVC) : 0;
		}
	} else
		return ret ? (CORE_MASK_VDEC_1 | CORE_MASK_HEVC) : 0;
}

static unsigned char get_data_check_sum
	(struct vdec_h264_hw_s *hw, int size)
{
	int jj;
	struct vdec_s *vdec = hw_to_vdec(hw);
	int sum = 0;
	u8 *data = NULL;

	if (vdec->is_scatter_input_mode) {
		return scatter_input_crc32_sum(hw->chunk->scatter_input_data_package->sgt, size);
	}

	if (!hw->chunk->block->is_mapped)
		data = codec_mm_vmap(hw->chunk->block->start +
			hw->chunk_offset, size);
	else
		data = ((u8 *)hw->chunk->block->start_virt)
			+ hw->chunk_offset;

	for (jj = 0; jj < size; jj++)
		sum += data[jj];

	if (!hw->chunk->block->is_mapped)
		codec_mm_unmap_phyaddr(data);
	return sum;
}

static void run(struct vdec_s *vdec, unsigned long mask,
	void (*callback)(struct vdec_s *, void *, int), void *arg)
{
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)vdec->private;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	int size, ret = -1;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)hw->v4l2_ctx;

	if (hw->v4l_params_parsed && !hw->init_set_dw_flag) {
		set_double_write_config(hw, hw->field);
		if (set_mmu_parm_config(hw)) {
			hw->dec_result = DEC_RESULT_AGAIN;
			vdec_schedule_work(&hw->work);
			dpb_print(hw, 0, "%s: error \n", __func__);
			return;
		}
		hw->init_set_dw_flag = true;
	}

	if (!hw->vdec_pg_enable_flag) {
		hw->vdec_pg_enable_flag = 1;
		amvdec_enable();
		if (hw->mmu_enable)
			amhevc_enable();
	}
	ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_RUN_START);

	run_count[DECODE_ID(hw)]++;
	vdec_reset_core(vdec);
	if (hw->mmu_enable || is_vdec_hevc_combine())
		hevc_reset_core(vdec);

	hw->vdec_cb_arg = arg;
	hw->vdec_cb = callback;

	if (is_vdec_hevc_combine())
		WRITE_VREG(HEVC_CORE_ENABLE, 0);

	if (vdec->mc_loaded) {
		/* firmware have load before,
		 * and not changes to another.
		 * ignore reload.
		 */
		WRITE_VREG(AV_SCRATCH_G, hw->reg_g_status);
	} else {
		ATRACE_COUNTER(hw->trace.decode_run_time_name, TRACE_RUN_LOADING_FW_START);
		if (!hw->mmu_enable || !is_vdec_hevc_combine()) {
			ret = amvdec_vdec_loadmc_ex(VFORMAT_H264, "mh264", vdec, hw->fw->data);
			if (ret < 0) {
				amvdec_enable_flag = false;
				amvdec_disable();
				hw->vdec_pg_enable_flag = 0;
				dpb_print(hw, PRINT_FLAG_ERROR,
					"MH264 the %s fw loading failed, err: %x\n",
					fw_tee_enabled() ? "TEE" : "local", ret);
				hw->dec_result = DEC_RESULT_FORCE_EXIT;
				vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_FW_LOAD_ERROR);
				vdec_schedule_work(&hw->work);
				return;
			}
			vdec->mc_type  = VFORMAT_H264;
		}
		if (hw->mmu_enable) {
			ret = amhevc_loadmc_ex(vdec, "mh264_mmu", hw->fw_mmu->data);
			if (ret < 0) {
				amvdec_enable_flag = false;
				amhevc_disable();
				dpb_print(hw, PRINT_FLAG_ERROR,
					"MH264_MMU the %s fw loading failed, err: %x\n",
					fw_tee_enabled() ? "TEE" : "local", ret);
				hw->dec_result = DEC_RESULT_FORCE_EXIT;
				vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_FW_LOAD_ERROR);
				vdec_schedule_work(&hw->work);
				return;
			}
			vdec->mc_type = ((1 << 16) | VFORMAT_H264);
		}
		vdec->mc_loaded = 0;
		hw->reg_g_status = READ_VREG(AV_SCRATCH_G);
		ATRACE_COUNTER(hw->trace.decode_run_time_name, TRACE_RUN_LOADING_FW_END);
	}

#ifdef DETECT_WRONG_MULTI_SLICE
	hw->cur_picture_slice_count = 0;
#endif

	hw->fence_mode_buf_status = FENCE_MODE_BUF_IDLE;

	if (kfifo_len(&hw->display_q) > VF_POOL_SIZE) {
		hw->reset_bufmgr_flag = 1;
		dpb_print(hw, 0,
			"kfifo len:%d invalid, need bufmgr reset\n",
			kfifo_len(&hw->display_q));
	}

	if (vdec_stream_based(vdec)) {
		hw->pre_parser_wr_ptr =
			STBUF_READ(&vdec->vbuf, get_wp);
		hw->next_again_flag = 0;
		if (!hw->multi_frame_in_run)
			hw->status_report_count = 0;
		hw->csd_info_count = 0;
	}

	if (hw->reset_bufmgr_flag ||
		((hw->error_proc_policy & 0x40) &&
		p_H264_Dpb->buf_alloc_fail)) {
		if (p_H264_Dpb->buf_alloc_fail)
			hw->reset_bufmgr_flag = 1;

		h264_reset_bufmgr_v4l(vdec, 1, false);
		//flag must clear after reset for v4l buf_spec_init use
		hw->reset_bufmgr_flag = 0;
		//flag must clear after reset especially for no isr 0x1 after run
		p_H264_Dpb->buf_alloc_fail = 0;

		if (hw->bufmgr_err_flag) {
			hw->bufmgr_err_flag = 0;
			hw->dec_result = DEC_RESULT_NONE;
			vdec_schedule_work(&hw->work);
			return;
		}
	}

	if (h264_debug_cmd & 0xf000) {
		if (((h264_debug_cmd >> 12) & 0xf)
			== (DECODE_ID(hw) + 1)) {
			h264_reconfig(hw);
			h264_debug_cmd &= (~0xf000);
		}
	}
	/* hw->chunk = vdec_prepare_input(vdec); */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vdec->slave || vdec->master)
		vdec_set_flag(vdec, VDEC_FLAG_SELF_INPUT_CONTEXT);
#endif

	if ((vdec_frame_based(vdec)) &&
		(hw->multi_frame_unfinish)) {
		u32 data_invalid = 0;
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"%s: DEC_RESULT_UNFINISH, before, chunk_offset:0x%x, chunk_size:0x%x, consume_byte:0x%x, reserved:0x%x, reserved*8:0x%x\n",
			__func__,
			hw->chunk_offset,
			hw->chunk_size,
			hw->consume_byte,
			hw->reserved_byte,
			hw->reserved_byte*8);

		data_invalid = vdec_offset_prepare_input(vdec, hw->consume_byte, hw->chunk_offset, hw->chunk_size);
		hw->chunk_offset = (hw->chunk_offset + hw->consume_byte) - data_invalid;
		hw->chunk_size = (hw->chunk_size - hw->consume_byte) + data_invalid;

		dpb_print(hw, PRINT_FLAG_DEC_DETAIL,
			"%s: DEC_RESULT_UNFINISH, after, chunk_offset:0x%x, chunk_size:0x%x, data_invalid:0x%x\n",
			__func__,
			hw->chunk_offset,
			hw->chunk_size,
			data_invalid);
		size = hw->chunk_size;
		hw->consume_byte = 0; // must reset to 0, avoid res change 3 times run with different data size.
		WRITE_VREG(AV_SCRATCH_1, hw->reserved_byte*8); // reuse the register AV_SCRATCH_1 to store the reserved bit_cnt for one packet multi-frame
	} else {
		size = vdec_prepare_input(vdec, &hw->chunk);
		if ((size < 0) ||
			(input_frame_based(vdec) && hw->chunk == NULL)) {
			input_empty[DECODE_ID(hw)]++;
			hw->dec_result = DEC_RESULT_AGAIN;

			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
				"vdec_prepare_input: Insufficient data\n");

			vdec_schedule_work(&hw->work);
			return;
		}
		if ((vdec_frame_based(vdec)) &&
			(hw->chunk != NULL)) {
			hw->chunk_offset = hw->chunk->offset;
			hw->chunk_size = hw->chunk->size;
		}
		if (vdec_stream_based(vdec))
			hw->stream_size = size;
		WRITE_VREG(AV_SCRATCH_1, 0); // reuse the register AV_SCRATCH_1 to store the reserved bit_cnt for one packet multi-frame
	}

	vdec_tracing(&ctx->vtr, VTRACE_DEC_ST_0, size);
	input_empty[DECODE_ID(hw)] = 0;

	if (!hw->multi_frame_unfinish) {
		hw->get_data_count = 0;
	}

#if 0
	pr_info("VLD_MEM_VIFIFO_LEVEL = 0x%x, rp = 0x%x, wp = 0x%x\n",
		READ_VREG(VLD_MEM_VIFIFO_LEVEL),
		READ_VREG(VLD_MEM_VIFIFO_RP),
		READ_VREG(VLD_MEM_VIFIFO_WP));
#endif

	if (input_frame_based(vdec) && !(vdec_secure(vdec)) && !vdec->is_scatter_input_mode) {
		u8 *data = NULL;

		if (!hw->chunk->block->is_mapped)
			data = codec_mm_vmap(hw->chunk->block->start +
				hw->chunk_offset, size);
		else
			data = ((u8 *)hw->chunk->block->start_virt)
				+ hw->chunk_offset;

		if (dpb_is_debug(DECODE_ID(hw),
			PRINT_FLAG_VDEC_STATUS)
			) {
			dpb_print(hw, 0,
			"%s: size 0x%x sum 0x%x %02x %02x %02x %02x %02x %02x .. %02x %02x %02x %02x\n",
			__func__, size, get_data_check_sum(hw, size),
			data[0], data[1], data[2], data[3],
			data[4], data[5], data[size - 4],
			data[size - 3],	data[size - 2],
			data[size - 1]);
		}
		if (hw->multi_frame_unfinish) {
			dpb_print(hw, PRINT_FLAG_VDEC_DETAIL,
			"DEC_RESULT_UNFINISH %s: %x %x %x %x %x size 0x%x\n",
			__func__,
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP),
			STBUF_READ(&vdec->vbuf, get_rp),
			STBUF_READ(&vdec->vbuf, get_wp),
			size);
		}
		if (dpb_is_debug(DECODE_ID(hw),
			PRINT_FRAMEBASE_DATA)
			) {
			int jj;

			for (jj = 0; jj < size; jj++) {
				if ((jj & 0xf) == 0)
					dpb_print(hw,
					PRINT_FRAMEBASE_DATA,
						"%06x:", jj);
				dpb_print_cont(hw,
				PRINT_FRAMEBASE_DATA,
					"%02x ", data[jj]);
				if (((jj + 1) & 0xf) == 0)
					dpb_print_cont(hw,
					PRINT_FRAMEBASE_DATA,
						"\n");
			}
			dpb_print_cont(hw, PRINT_FRAMEBASE_DATA, "\n");
		}

		if (!hw->chunk->block->is_mapped)
			codec_mm_unmap_phyaddr(data);
	} else
		dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
			"%s: %x %x %x %x %x size 0x%x\n",
			__func__,
			READ_VREG(VLD_MEM_VIFIFO_LEVEL),
			READ_VREG(VLD_MEM_VIFIFO_WP),
			READ_VREG(VLD_MEM_VIFIFO_RP),
			STBUF_READ(&vdec->vbuf, get_rp),
			STBUF_READ(&vdec->vbuf, get_wp),
			size);

	if (hw->unsupport_format) {
		dpb_print(hw, PRINT_FLAG_ERROR,
			"%s, unsupport format, discard es data\n", __func__);
		hw->dec_result = DEC_RESULT_ERROR_DATA;
		vdec_schedule_work(&hw->work);
		return;
	}

	hw->dec_result = DEC_RESULT_NONE;
	hw->timeout_flag = TIMEOUT_INIT;
	start_process_time(hw);

	ATRACE_COUNTER(hw->trace.decode_run_time_name, TRACE_RUN_LOADING_RESTORE_START);

	vmh264_reset_udr_mgr(hw);

	if (vh264_hw_ctx_restore(hw) < 0) {
		vdec_schedule_work(&hw->work);
		return;
	}
	if (hw->error_proc_policy & 0x10000) {
		hw->first_pre_frame_num = p_H264_Dpb->mVideo.pre_frame_num;
	}
	if (input_frame_based(vdec)) {
		int decode_size = 0;

		decode_size = hw->chunk_size +
			(hw->chunk_offset & (VDEC_FIFO_ALIGN - 1));

		WRITE_VREG(H264_DECODE_INFO, (1<<13));
		WRITE_VREG(H264_DECODE_SIZE, decode_size);
		WRITE_VREG(VIFF_BIT_CNT, decode_size * 8);
		if (vdec->mvfrm)
			vdec->mvfrm->frame_size = hw->chunk_size;
		ctx->current_timestamp = hw->chunk->timestamp;
	} else {
		if (size <= 0)
			size = 0x7fffffff; /*error happen*/
		WRITE_VREG(H264_DECODE_INFO, (1<<13));
		WRITE_VREG(H264_DECODE_SIZE, size);
		WRITE_VREG(VIFF_BIT_CNT, size * 8);
		hw->start_bit_cnt = size * 8;
	}
	config_aux_buf(hw);
	config_decode_mode(hw);
	vdec_enable_input(vdec);
	if (enable_hw_timer)
		WRITE_VREG(NAL_SEARCH_CTL, 1 << 16);
	else
		WRITE_VREG(NAL_SEARCH_CTL, 0);

	if (disable_multi_slice_irq)
		WRITE_VREG(NAL_SEARCH_CTL, READ_VREG(NAL_SEARCH_CTL) | DISABLE_MULTI_SLIEC_IRQ);

	WRITE_VREG(MDEC_EXTIF_CFG2, READ_VREG(MDEC_EXTIF_CFG2) | 0x20);
	dpb_print(hw, PRINT_FLAG_VDEC_STATUS, "set MDEC_EXTIF_CFG2 bit 5\n");

	hw->sei_data_len = 0;
	hw->sei_itu_data_len = 0;
	hw->sei_need_parse = false;
	if (enable_itu_t35)
		WRITE_VREG(NAL_SEARCH_CTL, READ_VREG(NAL_SEARCH_CTL) | 0x1);
	if (!hw->init_flag) {
		if (hw->mmu_enable)
			WRITE_VREG(NAL_SEARCH_CTL,
					READ_VREG(NAL_SEARCH_CTL) | 0x2);
		else
			WRITE_VREG(NAL_SEARCH_CTL,
					READ_VREG(NAL_SEARCH_CTL) & (~0x2));
	}

	WRITE_VREG(NAL_SEARCH_CTL, READ_VREG(NAL_SEARCH_CTL) | (1 << 2) |
				(hw->bitstream_restriction_flag << 15) | ((hw->seq_info3 & 0xff) << 7) |
				((hw->csd_error_flag & 0x1) << 3));
	hw->csd_error_flag = 0;

	if ((hw->mmu_enable) && (is_support_dual_core())) {
		WRITE_VREG(HEVC_ASSIST_FB_CTL,
			READ_VREG(HEVC_ASSIST_FB_CTL) & (~(1 << 8)));
	}

	WRITE_VREG(AV_SCRATCH_K, udebug_flag);

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_G12A) {

		if (hw->mmu_enable)
			SET_VREG_MASK(VDEC_ASSIST_MMC_CTRL1, 1 << 3);
		else
			CLEAR_VREG_MASK(VDEC_ASSIST_MMC_CTRL1, 1 << 3);
	}
	if (hw->i_only)
		hw->dpb.first_insert_frame = FirstInsertFrm_SKIPDONE;
	if (vdec->mvfrm)
		vdec->mvfrm->hw_decode_start = local_clock();

	if (!hw->mmu_enable && is_vdec_hevc_combine()) {
		WRITE_VREG(HEVCD_IPP_TOP_CNTL, (0 << 1) | (1 << 0));
		WRITE_VREG(HEVCD_IPP_TOP_CNTL, (1 << 1) | (0 << 0));

		WRITE_VREG(HEVCD_MPP_VDEC_MCR_CTL, (1 << 4) | 1);
		WRITE_VREG(HEVCD_MPP_DECOMP_CTL1, 1 << 31);
		WRITE_VREG(HEVCD_IPP_TOP_FRMCONFIG,
			((hw->mb_height_hevc << 4) & 0xffff) << 16 |
			((hw->mb_width_hevc << 4) & 0xffff));

		// config fix stride
		WRITE_VREG(HEVCD_MCR_FIXSIZE_CFG, ((1 << 15) | (hw->mb_width << 4)));

		SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 18);
	}

	ATRACE_COUNTER(hw->trace.decode_run_time_name, TRACE_RUN_LOADING_RESTORE_END);
	hw->stat |= STAT_TIMER_ARM;
	mod_timer(&hw->check_timer, jiffies + CHECK_INTERVAL);

	vdec_profile(hw_to_vdec(hw), VDEC_PROFILE_DECODER_START, CORE_MASK_VDEC_1);
	SET_VREG_MASK(MDEC_PIC_DC_CTRL, 1 << 4);
	amvdec_start();
	if (hw->mmu_enable /*&& !hw->frame_busy && !hw->frame_done*/) {
		WRITE_VREG(SYS_COMMAND, 0x0);
		if (!is_vdec_hevc_combine())
			amhevc_start();
	}

	/* if (hw->init_flag) { */
		WRITE_VREG(DPB_STATUS_REG, H264_ACTION_SEARCH_HEAD);
	/* } */

	hw->init_flag = 1;
	ATRACE_COUNTER(hw->trace.decode_time_name, DECODER_RUN_END);
}

static void post_avbcd_task(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	h264_post_avbcd_task(hw);
}

static void clear_refer_bufs(struct vdec_h264_hw_s *hw)
{
	int i;

	mutex_lock(&hw->bufspec_lock);
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		hw->buffer_spec[i].used = -1;
		hw->buffer_spec[i].cma_alloc_addr = 0;
		hw->buffer_spec[i].buf_adr = 0;
		hw->buffer_spec[i].alloc_header_addr = 0;
	}
	hw->aml_buf = NULL;
	mutex_unlock(&hw->bufspec_lock);

	INIT_KFIFO(hw->display_q);
	INIT_KFIFO(hw->newframe_q);
	INIT_KFIFO(hw->avbc_display_q);

	for (i = 0; i < VF_POOL_SIZE; i++) {
		const struct vframe_s *vf = &(hw->vfpool[hw->cur_pool][i]);
		hw->vfpool[hw->cur_pool][i].index = -1; /* VF_BUF_NUM; */
		hw->vfpool[hw->cur_pool][i].bufWidth = 1920;
		kfifo_put(&hw->newframe_q, vf);
	}
}

static void reset(struct vdec_s *vdec)
{
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)vdec->private;
	int i;

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "vmh264 reset\n");

	cancel_work_sync(&hw->work);
	cancel_work_sync(&hw->notify_work);

	if (hw->stat & STAT_TIMER_ARM) {
		del_timer_sync(&hw->check_timer);
		hw->stat &= ~STAT_TIMER_ARM;
	}
	hw->eos = 0;
	hw->decode_pic_count = 0;
	hw->dec_result = DEC_RESULT_NONE;
	hw->multi_frame_unfinish = 0;
	hw->timeout_flag = TIMEOUT_INIT;

	reset_process_time(hw);
	h264_reset_bufmgr_v4l(vdec, 0, true);
	clear_refer_bufs(hw);

	for (i = 0; i < BUF_FBC_NUM_MAX; i++) {
		if (hw->afbc_buf_table[i].used)
			hw->afbc_buf_table[i].used = 0;
	}

	atomic_set(&hw->vf_pre_count, 0);
	atomic_set(&hw->vf_get_count, 0);
	atomic_set(&hw->vf_put_count, 0);

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "%s\n", __func__);
}

static void h264_reconfig(struct vdec_h264_hw_s *hw)
{
	int i;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	struct vdec_s *vdec = hw_to_vdec(hw);
	ulong timeout = jiffies;

	dpb_print(hw, 0, "%s\n", __func__);
	/* after calling flush_dpb() and bufmgr_h264_remove_unused_frame(),
		all buffers are in display queue (used == 2),
			or free (used == 0)
	*/
	if (dpb_is_debug(DECODE_ID(hw),
		PRINT_FLAG_DUMP_BUFSPEC))
		dump_bufspec(hw, "pre h264_reconfig");

	if (p_H264_Dpb->mVideo.dec_picture) {
		if (p_H264_Dpb->mVideo.dec_picture->colocated_buf_index >= 0) {
			release_colocate_buf(p_H264_Dpb,
			p_H264_Dpb->mVideo.dec_picture->colocated_buf_index);
			p_H264_Dpb->mVideo.dec_picture->colocated_buf_index = -1;
		}
		release_cur_decoding_buf(hw);
	}

	flush_dpb(p_H264_Dpb);
	bufmgr_h264_remove_unused_frame(p_H264_Dpb, 0);

	if (hw->collocate_cma_alloc_addr) {
		timeout = jiffies + HZ/20;
		while ((READ_VREG(H264_CO_MB_RW_CTL) >> 11) & 0x1) {
			if (time_after(jiffies, timeout)) {
				dpb_print(hw, 0, "wait co mb timeout\n\n");
				break;
			}
		}
		decoder_bmmu_box_free_idx(
			hw->bmmu_box,
			BMMU_REF_IDX);
		hw->collocate_cma_alloc_addr = 0;
		hw->dpb.colocated_mv_addr_start = 0;
		hw->dpb.colocated_mv_addr_end = 0;
	}
	mutex_lock(&hw->bufspec_lock);
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		if (vdec->parallel_dec == 1) {
			vdec->free_canvas_ex(hw->buffer_spec[i].y_canvas_index, vdec->id);
			vdec->free_canvas_ex(hw->buffer_spec[i].u_canvas_index, vdec->id);
			vdec->free_canvas_ex(hw->buffer_spec[i].v_canvas_index, vdec->id);
			hw->buffer_spec[i].y_canvas_index = -1;
			hw->buffer_spec[i].u_canvas_index = -1;
			hw->buffer_spec[i].v_canvas_index = -1;
#ifdef VDEC_DW
			if (IS_VDEC_DW(hw)) {
				vdec->free_canvas_ex(hw->buffer_spec[i].vdec_dw_y_canvas_index, vdec->id);
				vdec->free_canvas_ex(hw->buffer_spec[i].vdec_dw_u_canvas_index, vdec->id);
				vdec->free_canvas_ex(hw->buffer_spec[i].vdec_dw_v_canvas_index, vdec->id);
				hw->buffer_spec[i].vdec_dw_y_canvas_index = -1;
				hw->buffer_spec[i].vdec_dw_u_canvas_index = -1;
				hw->buffer_spec[i].vdec_dw_v_canvas_index = -1;
#endif
			}
		}
		/*make sure buffers not put back to bufmgr when
			vf_put is called*/
		if (hw->buffer_spec[i].used == 2)
			hw->buffer_spec[i].used = 3;

		/* ready to release "free buffers" */
		if (hw->buffer_spec[i].used == 0)
			hw->buffer_spec[i].used = 4;

		hw->buffer_spec[i].canvas_pos = -1;

		if (hw->buffer_spec[i].used == 4 &&
			hw->buffer_spec[i].vf_ref != 0 &&
			hw->buffer_spec[i].cma_alloc_addr) {
			hw->buffer_spec[i].used = 3;
		}
	}
	mutex_unlock(&hw->bufspec_lock);
	hw->has_i_frame = 0;
	hw->config_bufmgr_done = 0;

	mutex_lock(&vmh264_mutex);
	dealloc_buf_specs(hw, 1);
	mutex_unlock(&vmh264_mutex);

	if (dpb_is_debug(DECODE_ID(hw),
		PRINT_FLAG_DUMP_BUFSPEC))
		dump_bufspec(hw, "after h264_reconfig");
}

#ifdef ERROR_HANDLE_TEST
static void h264_clear_dpb(struct vdec_h264_hw_s *hw)
{
	int i;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;
	dpb_print(hw, PRINT_FLAG_VDEC_STATUS,
		"%s\n", __func__);
	remove_dpb_pictures(p_H264_Dpb);
	for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
		/*make sure buffers not put back to bufmgr when
			vf_put is called*/
		if (hw->buffer_spec[i].used == 2)
			hw->buffer_spec[i].used = 5;
	}

}
#endif

static void reset_dpb_init(struct h264_dpb_stru *p_H264_Dpb,
	int id, int actual_dpb_size, int max_reference_size)
{
	int i;

	memset(&p_H264_Dpb->mDPB, 0, sizeof(struct DecodedPictureBuffer));

	for (i = 0; i < DPB_SIZE_MAX; i++) {
		memset(&(p_H264_Dpb->mFrameStore[i]), 0,
			sizeof(struct FrameStore));
	}

	for (i = 0; i < MAX_PIC_BUF_NUM; i++) {
		memset(&(p_H264_Dpb->m_PIC[i]), 0,
			sizeof(struct StorablePicture));
		p_H264_Dpb->m_PIC[i].index = i;
	}

	p_H264_Dpb->mDPB.size = actual_dpb_size;
	p_H264_Dpb->max_reference_size = max_reference_size;
	p_H264_Dpb->poc_even_odd_flag = 0;
}

static void h264_reset_bufmgr_v4l(struct vdec_s *vdec, int flush_flag, bool reset_flags)
{
	struct vdec_h264_hw_s *hw = (struct vdec_h264_hw_s *)vdec->private;
	struct h264_dpb_stru *p_H264_Dpb = &hw->dpb;

	mutex_lock(&reset_mutex);
	dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "%s frame count %d to skip %d\n",
		__func__, hw->decode_pic_count+1,
	hw->skip_frame_count);

	/* If the caller is from reset, then we don't call flush_dbp */
	if (flush_flag)
		flush_dpb(&hw->dpb);

	h264_reset_frame_buffer(hw, reset_flags);

	buf_spec_init(hw, true);

	vh264_local_init(hw, flush_flag, true);

	if (flush_flag) {
		reset_dpb_init(&hw->dpb,
			DECODE_ID(hw), p_H264_Dpb->mDPB.size, p_H264_Dpb->max_reference_size);
	} else {
		if (vh264_set_params(hw,
			hw->cfg_param1,
			hw->cfg_param2,
			hw->cfg_param3,
			hw->cfg_param4, hw->reset_bufmgr_flag, reset_flags) < 0)
			hw->stat |= DECODER_FATAL_ERROR_SIZE_OVERFLOW;
		else
			hw->stat &= (~DECODER_FATAL_ERROR_SIZE_OVERFLOW);
	}

	p_H264_Dpb->first_insert_frame = FirstInsertFrm_RESET;
	p_H264_Dpb->poc_even_odd_flag  = 0;
	p_H264_Dpb->poc_check_count = 0;
	if (hw->stat & DECODER_FATAL_ERROR_SIZE_OVERFLOW)
		hw->init_flag = 0;
	else
		hw->init_flag = 1;

	hw->reset_bufmgr_count++;
	mutex_unlock(&reset_mutex);
}

int ammvdec_h264_bmmu_init(struct vdec_h264_hw_s *hw)
{
	int ret = -1;
	int tvp_flag = vdec_secure(hw_to_vdec(hw)) ? CODEC_MM_FLAGS_TVP : 0;
	struct aml_vcodec_ctx *ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);

	dpb_print(hw, 0, "ammvdec_h264_bmmu_init tvp = 0x%x\n", tvp_flag);
	hw->sc_start_time = get_jiffies_64();

	if (!hw->bmmu_box) {
		hw->bmmu_box = decoder_bmmu_box_alloc_box(
			DRIVER_NAME,
			ctx->id,
			BMMU_MAX_BUFFERS,
			PAGE_SHIFT,
			CODEC_MM_FLAGS_CMA_CLEAR |
			CODEC_MM_FLAGS_FOR_VDECODER |
			tvp_flag,
			BMMU_ALLOC_FLAGS_WAIT);
		if (hw->bmmu_box)
			ret = 0;
	}
	return ret;
}
int ammvdec_h264_mmu_release(struct vdec_h264_hw_s *hw)
{
	if (hw->bmmu_box) {
		decoder_bmmu_box_free(hw->bmmu_box);
		hw->bmmu_box = NULL;
	}
	return 0;
}

static int ammvdec_h264_probe(struct platform_device *pdev)
{
	struct vdec_s *pdata = *(struct vdec_s **)pdev->dev.platform_data;
	struct vdec_h264_hw_s *hw = NULL;
	char *tmpbuf;
	int config_val;
	struct aml_vcodec_ctx *ctx = NULL;
	unsigned int align_2n = 16;

	if (pdata == NULL) {
		pr_info("%d: [ERR]: ammvdec_h264 memory resource undefined.\n", pdev->id);
		return -EFAULT;
	}

	hw = (struct vdec_h264_hw_s *)h264_alloc_hw_stru(&pdev->dev,
		sizeof(struct vdec_h264_hw_s), GFP_KERNEL);
	if (hw == NULL) {
		pr_info("%d: [ERR]: ammvdec_h264 device data allocation failed\n", pdev->id);
		return -ENOMEM;
	}
	hw->id = pdev->id;
	hw->platform_dev = pdev;
	hw->dpb.vdec = (struct vdec_s *)pdev;
	mutex_init(&hw->bufspec_lock);

	snprintf(hw->trace.vdec_name, sizeof(hw->trace.vdec_name),
		"h264-%d", hw->id);
	snprintf(hw->trace.pts_name, sizeof(hw->trace.pts_name),
		"%s-timestamp", hw->trace.vdec_name);
	snprintf(hw->trace.new_q_name, sizeof(hw->trace.new_q_name),
		"%s-newframe_q", hw->trace.vdec_name);
	snprintf(hw->trace.disp_q_name, sizeof(hw->trace.disp_q_name),
		"%s-dispframe_q", hw->trace.vdec_name);
	snprintf(hw->trace.decode_time_name, sizeof(hw->trace.decode_time_name),
		"decoder_time%d", pdev->id);
	snprintf(hw->trace.decode_run_time_name, sizeof(hw->trace.decode_run_time_name),
		"decoder_run_time%d", pdev->id);
	snprintf(hw->trace.decode_header_time_name, sizeof(hw->trace.decode_header_time_name),
		"decoder_header_time%d", pdev->id);
	snprintf(hw->trace.decode_work_time_name, sizeof(hw->trace.decode_work_time_name),
		"decoder_work_time%d", pdev->id);

	/* the ctx from v4l2 driver. */
	hw->v4l2_ctx = pdata->private;
	ctx = (struct aml_vcodec_ctx *)(hw->v4l2_ctx);
	if (!ctx->avbcd_work_mode)
		ctx->vdec_recycle_dec_resource = h264_recycle_dec_resource;
	ctx->v4l_reqbuff_flag = true;
	ctx->update_comp_info = update_comp_info;
	platform_set_drvdata(pdev, pdata);

	hw->mmu_enable = 0;
	hw->init_set_dw_flag = 0;
	hw->first_head_check_flag = 0;
	hw->dw_para_set_flag = false;
	hw->csd_restore_flag = false;
	hw->csd_restore_timeout_num = 0;

	hw->error_proc_policy = error_proc_policy;
	hw->mb_count_threshold = mb_count_threshold;

	if (pdata->sys_info)
		hw->vh264_amstream_dec_info = *pdata->sys_info;

	if (pdata->config_len) {
		dpb_print(hw, 0, "pdata->config=%s\n", pdata->config);
		/*use ptr config for double_write_mode, etc*/
		if (get_config_int(pdata->config,
			"mh264_double_write_mode", &config_val) == 0)
			hw->double_write_mode = config_val;
		else
			hw->double_write_mode = double_write_mode;

		if (get_config_int(pdata->config,
			"parm_v4l_codec_enable",
			&config_val) == 0)
			hw->is_used_v4l = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_buffer_margin",
			&config_val) == 0)
			hw->reorder_dpb_size_margin = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_canvas_mem_mode",
			&config_val) == 0)
			hw->canvas_mode = config_val;
		if (get_config_int(pdata->config,
			"parm_v4l_low_latency_mode",
			&config_val) == 0) {
			hw->low_latency_mode = (config_val & 1) ? 0x8:0;
			hw->enable_fence = (config_val & 2) ? 1 : 0;
		}
		if (get_config_int(pdata->config, "sidebind_type",
				&config_val) == 0)
			hw->sidebind_type = config_val;

		if (get_config_int(pdata->config, "sidebind_channel_id",
				&config_val) == 0)
			hw->sidebind_channel_id = config_val;

		if (get_config_int(pdata->config,
			"parm_enable_fence",
			&config_val) == 0)
			hw->enable_fence = config_val;

		if (get_config_int(pdata->config,
			"parm_fence_usage",
			&config_val) == 0)
			hw->fence_usage = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_duration",
			&config_val) == 0)
			hw->v4l_duration = config_val;

		if (get_config_int(pdata->config,
			"parm_v4l_metadata_config_flag",
			&config_val) == 0) {
			hw->metadata_config_flag = config_val;
			hw->high_bandwidth_flag = hw->metadata_config_flag & VDEC_CFG_FLAG_HIGH_BANDWIDTH;
			hw->discard_dv_data = hw->metadata_config_flag & VDEC_CFG_FLAG_DV_NEGATIVE;
			if (config_val & VDEC_CFG_FLAG_DIS_ERR_POLICY) {
				hw->error_proc_policy = v4l_error_policy; //default
			} else {
				hw->error_proc_policy = error_proc_policy;
			}
		} else {
			hw->discard_dv_data = 1; //default
		}

		if (get_config_int(pdata->config,
			"parm_v4l_error_handle_info", &config_val) == 0) {
			hw->mb_count_threshold = config_val & 0xff;
		}

		if (hw->discard_dv_data)
		dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "discard dv data\n");
	} else {
		hw->double_write_mode = double_write_mode;
	}

	if (error_proc_policy & 0x40000000)
		hw->error_proc_policy = error_proc_policy;

	if (mb_count_threshold)
		hw->mb_count_threshold = mb_count_threshold;
	hw->mb_count_threshold = hw->mb_count_threshold % 101;

	dpb_print(hw, 0,
		"%s error_proc_policy 0x%x mb_count_threshold %d\n",
		__func__, hw->error_proc_policy, hw->mb_count_threshold);

	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5)
		hw->double_write_mode = 3;

	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5)
		force_enable_mmu = 1;

	if (ammvdec_h264_bmmu_init(hw)) {
		h264_free_hw_stru(&pdev->dev, (void *)hw);
		dpb_err(hw, 0, "\nammvdec_h264 bmmu alloc failed!\n");
		return -ENOMEM;
	}

	if (force_config_fence) {
		hw->enable_fence = true;
		hw->fence_usage = (force_config_fence >> 4) & 0xf;
		if (force_config_fence & 0x2)
			hw->enable_fence = false;
		dpb_print(hw, 0,
			"enable fence: %d, fence usage: %d\n",
			hw->enable_fence, hw->fence_usage);
	}

	if (force_low_latency) {
		hw->low_latency_mode = 0x8;
		dpb_print(hw, 0,
			"low_latency_mode: %d\n",
			hw->low_latency_mode);
	}

	if (hw->v4l2_ctx != NULL) {
		struct aml_vcodec_ctx *ctx = hw->v4l2_ctx;

		ctx->aux_infos.alloc_buffer(ctx, SEI_TYPE);

		if (!hw->discard_dv_data)
			ctx->aux_infos.alloc_buffer(ctx, DV_TYPE);
	}

	if (is_cpu_t7() && hw->enable_fence) {
		hw->canvas_mode = CANVAS_BLKMODE_32X32;
	}

	if (pdata->parallel_dec == 1) {
		int i;
		for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
			hw->buffer_spec[i].y_canvas_index = -1;
			hw->buffer_spec[i].u_canvas_index = -1;
			hw->buffer_spec[i].v_canvas_index = -1;
#ifdef VDEC_DW
			if (IS_VDEC_DW(hw)) {
				hw->buffer_spec[i].vdec_dw_y_canvas_index = -1;
				hw->buffer_spec[i].vdec_dw_u_canvas_index = -1;
				hw->buffer_spec[i].vdec_dw_v_canvas_index = -1;
			}
#endif
		}
	}

	pdata->private = hw;
	pdata->dec_status = dec_status;
	pdata->set_trickmode = vmh264_set_trickmode;
	pdata->run_ready = run_ready;
	pdata->run = run;
	pdata->post_avbcd_task = post_avbcd_task;
	pdata->reset = reset;
	pdata->irq_handler = vh264_isr;
	pdata->threaded_irq_handler = vh264_isr_thread_fn;
	pdata->dump_state = vmh264_dump_state;

#ifdef MH264_USERDATA_ENABLE
	pdata->wakeup_userdata_poll = vmh264_wakeup_userdata_poll;
	pdata->user_data_read = vmh264_user_data_read;
	pdata->reset_userdata_fifo = vmh264_reset_userdata_fifo;
#else
	pdata->wakeup_userdata_poll = NULL;
	pdata->user_data_read = NULL;
	pdata->reset_userdata_fifo = NULL;
#endif
	if (pdata->use_vfm_path) {
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			VFM_DEC_PROVIDER_NAME);
		hw->frameinfo_enable = 1;
	}
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	else if (vdec_dual(pdata)) {
		if (dv_toggle_prov_name) /*debug purpose*/
			snprintf(pdata->vf_provider_name,
			VDEC_PROVIDER_NAME_SIZE,
				(pdata->master) ? VFM_DEC_DVBL_PROVIDER_NAME :
				VFM_DEC_DVEL_PROVIDER_NAME);
		else
			snprintf(pdata->vf_provider_name,
			VDEC_PROVIDER_NAME_SIZE,
				(pdata->master) ? VFM_DEC_DVEL_PROVIDER_NAME :
				VFM_DEC_DVBL_PROVIDER_NAME);
	}
#endif
	else
		snprintf(pdata->vf_provider_name, VDEC_PROVIDER_NAME_SIZE,
			PROVIDER_NAME ".%02x", pdev->id & 0xff);

	platform_set_drvdata(pdev, pdata);

	buf_spec_init(hw, false);

	hw->platform_dev = pdev;

#ifdef DUMP_USERDATA_RECORD
	vmh264_init_userdata_dump();
	vmh264_reset_user_data_buf();
#endif
	if (decoder_bmmu_box_alloc_idx_wait(hw->bmmu_box, BMMU_DPB_IDX,
		is_need_fix_streambuf_rp() ?
		(V_BUF_ADDR_OFFSET + RP_WORKAROUND_SIZE) : V_BUF_ADDR_OFFSET,
		align_2n, -1, BMMU_ALLOC_FLAGS_WAIT) < 0) {
		h264_free_hw_stru(&pdev->dev, (void *)hw);
		pdata->dec_status = NULL;
		vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_NO_MEM);
		return -ENOMEM;
	}

	hw->cma_alloc_addr = decoder_bmmu_box_get_phy_addr(
		hw->bmmu_box, BMMU_DPB_IDX);
	hw->buf_offset = hw->cma_alloc_addr - DEF_BUF_START_ADDR +
			DCAC_READ_MARGIN;

	if (!vdec_secure(pdata)) {
		/*init internal buf*/
		tmpbuf = (char *)codec_mm_phys_to_virt(hw->cma_alloc_addr);
		if (tmpbuf) {
			memset(tmpbuf, 0, V_BUF_ADDR_OFFSET);
			codec_mm_dma_flush(tmpbuf,
				V_BUF_ADDR_OFFSET,
				DMA_TO_DEVICE);
		} else {
			tmpbuf = codec_mm_vmap(hw->cma_alloc_addr,
				V_BUF_ADDR_OFFSET);
			if (tmpbuf) {
				memset(tmpbuf, 0, V_BUF_ADDR_OFFSET);
				codec_mm_dma_flush(tmpbuf,
					V_BUF_ADDR_OFFSET,
					DMA_TO_DEVICE);
				codec_mm_unmap_phyaddr(tmpbuf);
			}
		}
	}

	dpb_print(hw, PRINT_FLAG_DEC_DETAIL, "ammvdec_h264 mem-addr=%lx,buff_offset=%x,buf_start=%lx\n",
		pdata->mem_start, hw->buf_offset, hw->cma_alloc_addr);

	vdec_source_changed(VFORMAT_H264, 3840, 2160, 60);

	if (vh264_init(hw) < 0) {
		dpb_err(hw, 0, "\nammvdec_h264 init failed.\n");
		ammvdec_h264_mmu_release(hw);
		h264_free_hw_stru(&pdev->dev, (void *)hw);
		pdata->dec_status = NULL;
		vdec_v4l_post_error_event(ctx, DECODER_EMERGENCY_NO_MEM);
		return -ENODEV;
	}
#ifdef MH264_USERDATA_ENABLE
	vmh264_crate_userdata_manager(hw,
			hw->sei_user_data_buffer,
			USER_DATA_SIZE);
#endif

#ifdef AUX_DATA_CRC
	vdec_aux_data_check_init(pdata);
#endif

	vdec_set_prepare_level(pdata, start_decode_buf_level);
	if (pdata->parallel_dec == 1) {
		if (hw->double_write_mode == DM_YUV_ONLY)
			hw->mask = CORE_MASK_VDEC_1;
		else {
			if (is_support_dual_core())
				hw->mask = CORE_MASK_VDEC_1 | CORE_MASK_HEVC
					| CORE_MASK_HEVC_BACK | CORE_MASK_COMBINE;
			else
				hw->mask = CORE_MASK_VDEC_1 | CORE_MASK_HEVC | CORE_MASK_COMBINE;
		}
	} else
		hw->mask = CORE_MASK_VDEC_1 | CORE_MASK_HEVC | CORE_MASK_COMBINE;
	vdec_core_request(pdata, hw->mask);

	atomic_set(&hw->vh264_active, 1);
	vdec_set_vframe_comm(pdata, DRIVER_NAME);
	display_frame_count[DECODE_ID(hw)] = 0;
	decode_frame_count[DECODE_ID(hw)] = 0;
	hw->dpb.without_display_mode = without_display_mode;
	mutex_init(&hw->fence_mutex);
	mutex_init(&hw->pic_mutex);
	vdec_spin_lock_init(&hw->tlock);
	if (hw->enable_fence) {
		struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(hw->v4l2_ctx);
		pdata->sync = vdec_sync_get();
		if (!pdata->sync) {
			dpb_print(hw, 0, "alloc fence timeline error\n");
			ammvdec_h264_mmu_release(hw);
			h264_free_hw_stru(&pdev->dev, (void *)hw);
			pdata->dec_status = NULL;
			return -ENODEV;
		}
		ctx->sync = pdata->sync;
		pdata->sync->usage = hw->fence_usage;
		/* creat timeline. */
		vdec_timeline_create(pdata->sync, DRIVER_NAME);
		vdec_timeline_get(pdata->sync);
	}

	return 0;
}

static void vdec_fence_release(struct vdec_h264_hw_s *hw,
			       struct vdec_sync *sync)
{
	ulong expires;

	/* clear display pool. */
	clear_refer_bufs(hw);

	/* notify signal to wake up all fences. */
	vdec_timeline_increase(sync, VF_POOL_SIZE);

	expires = jiffies + msecs_to_jiffies(2000);
	while (!check_objs_all_signaled(sync)) {
		if (time_after(jiffies, expires)) {
			dpb_err(hw, 0, "wait fence signaled timeout.\n");
			break;
		}
	}

	dpb_print(hw, 0, "fence start release\n");

	/* decreases refcnt of timeline. */
	vdec_timeline_put(sync);
}

static KV_INT_TO_VOID ammvdec_h264_remove(struct platform_device *pdev)
{
	struct vdec_h264_hw_s *hw =
		(struct vdec_h264_hw_s *)
		(((struct vdec_s *)(platform_get_drvdata(pdev)))->private);
	int i;

	struct vdec_s *vdec = hw_to_vdec(hw);

	atomic_set(&hw->vh264_active, 0);

	if (hw->stat & STAT_TIMER_ARM) {
		del_timer_sync(&hw->check_timer);
		hw->stat &= ~STAT_TIMER_ARM;
	}

	vh264_stop(hw);
#ifdef MH264_USERDATA_ENABLE
#ifdef DUMP_USERDATA_RECORD
	vmh264_dump_userdata();
#endif
	vmh264_destroy_userdata_manager(hw);
#endif

#ifdef AUX_DATA_CRC
	vdec_aux_data_check_exit(vdec);
#endif

	atomic_set(&hw->vh264_active, 0);
	vdec_core_release(hw_to_vdec(hw), hw->mask);

	vdec_set_status(hw_to_vdec(hw), VDEC_STATUS_DISCONNECTED);
	if (vdec->parallel_dec == 1) {
		for (i = 0; i < BUFSPEC_POOL_SIZE; i++) {
			vdec->free_canvas_ex(hw->buffer_spec[i].y_canvas_index, vdec->id);
			vdec->free_canvas_ex(hw->buffer_spec[i].u_canvas_index, vdec->id);
			vdec->free_canvas_ex(hw->buffer_spec[i].v_canvas_index, vdec->id);
			if (IS_VDEC_DW(hw)) {
				vdec->free_canvas_ex(hw->buffer_spec[i].vdec_dw_y_canvas_index, vdec->id);
				vdec->free_canvas_ex(hw->buffer_spec[i].vdec_dw_u_canvas_index, vdec->id);
				vdec->free_canvas_ex(hw->buffer_spec[i].vdec_dw_v_canvas_index, vdec->id);
			}
		}
	}

	if (hw->enable_fence)
		vdec_fence_release(hw, vdec->sync);

	if (hw->mmu_enable && !is_vdec_hevc_combine()) {
		vdec_poweroff(VDEC_HEVC);
	}

	ammvdec_h264_mmu_release(hw);
	h264_free_hw_stru(&pdev->dev, (void *)hw);
	clk_adj_frame_count = 0;

	return KV_RET_x_TO_VOID(0);
}

static struct platform_driver ammvdec_h264_driver = {
	.probe = ammvdec_h264_probe,
	.remove = ammvdec_h264_remove,
#ifdef CONFIG_PM
	.suspend = amvdec_suspend,
	.resume = amvdec_resume,
	.shutdown = amvdec_shutdown,
#endif
	.driver = {
		.name = DRIVER_NAME,
	}
};

#ifndef PXP_DEBUG
static struct mconfig hm264_configs[] = {
	MC_PU32("h264_debug_flag", &h264_debug_flag),
	MC_PI32("start_decode_buf_level", &start_decode_buf_level),
	MC_PU32("fixed_frame_rate_mode", &fixed_frame_rate_mode),
	MC_PU32("decode_timeout_val", &decode_timeout_val),
	MC_PU32("reorder_dpb_size_margin", &reorder_dpb_size_margin),
	MC_PU32("reference_buf_margin", &reference_buf_margin),
	MC_PU32("radr", &radr),
	MC_PU32("rval", &rval),
	MC_PU32("h264_debug_mask", &h264_debug_mask),
	MC_PU32("h264_debug_cmd", &h264_debug_cmd),
	MC_PI32("force_rate_streambase", &force_rate_streambase),
	MC_PI32("dec_control", &dec_control),
	MC_PI32("force_rate_framebase", &force_rate_framebase),
	MC_PI32("force_disp_bufspec_num", &force_disp_bufspec_num),
	MC_PU32("prefix_aux_buf_size", &prefix_aux_buf_size),
	MC_PU32("suffix_aux_buf_size", &suffix_aux_buf_size),
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	MC_PU32("reorder_dpb_size_margin_dv", &reorder_dpb_size_margin_dv),
	MC_PU32("dv_toggle_prov_name", &dv_toggle_prov_name),
	MC_PU32("dolby_meta_with_el", &dolby_meta_with_el),
#endif
	MC_PU32("i_only_flag", &i_only_flag),
	MC_PU32("force_rate_streambase", &force_rate_streambase),
};
static struct mconfig_node hm264_node;

static void set_debug_flag(const char *module, int debug_flags)
{
	h264_debug_flag = debug_flags;
}
#endif

static int __init ammvdec_h264_driver_init_module(void)
{
	dpb_print(0, PRINT_FLAG_DEC_DETAIL,
		"ammvdec_h264 module init\n");

	if (platform_driver_register(&ammvdec_h264_driver)) {
		pr_info("failed to register ammvdec_h264 driver\n");
		return -ENODEV;
	}

#ifndef PXP_DEBUG
	register_set_debug_flag_func(DEBUG_AMVDEC_H264_V4L, set_debug_flag);
	vcodec_profile_register_v2("H.264-V4L", VFORMAT_H264, 1);
	INIT_REG_NODE_CONFIGS("media.decoder", &hm264_node,
		"mh264-v4l", hm264_configs, CONFIG_FOR_RW);
	vcodec_feature_register(VFORMAT_H264, 1);
#endif

	memset(ref_frame_mark_flag, 1 , sizeof(ref_frame_mark_flag));

	return 0;
}

static void __exit ammvdec_h264_driver_remove_module(void)
{
	pr_info("ammvdec_h264 module remove.\n");

	platform_driver_unregister(&ammvdec_h264_driver);
}

/****************************************/
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
static struct param_entry amvdec_h264_v4l_params[] = {

	PARAM_UINT(h264_debug_flag),
	PARAM_INT(start_decode_buf_level),
	PARAM_INT(pre_decode_buf_level),
	PARAM_UINT(fixed_frame_rate_mode),
	PARAM_UINT(decode_timeout_val),
	PARAM_UINT(errordata_timeout_val),
	PARAM_UINT(get_data_timeout_val),
	PARAM_UINT(frame_max_data_packet),
	PARAM_UINT(reorder_dpb_size_margin),
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	PARAM_UINT(reorder_dpb_size_margin_dv),
	PARAM_UINT(dv_toggle_prov_name),
	PARAM_UINT(dolby_meta_with_el),
#endif
	PARAM_UINT(reference_buf_margin),
#ifdef CONSTRAIN_MAX_BUF_NUM
	PARAM_UINT(run_ready_max_vf_only_num),
	PARAM_UINT(run_ready_display_q_num),
	PARAM_UINT(run_ready_max_buf_num),
#endif
	PARAM_UINT(radr),
	PARAM_UINT(rval),
	PARAM_UINT(h264_debug_mask),
	PARAM_UINT(h264_debug_cmd),
	PARAM_INT(force_rate_streambase),
	PARAM_INT(dec_control),
	PARAM_INT(force_rate_framebase),
	PARAM_INT(force_disp_bufspec_num),
	PARAM_INT(V_BUF_ADDR_OFFSET),
	PARAM_UINT(prefix_aux_buf_size),
	PARAM_UINT(suffix_aux_buf_size),
	PARAM_UINT(fast_output_enable),
	PARAM_UINT(error_proc_policy),
	PARAM_UINT(v4l_error_policy),
	PARAM_UINT(error_skip_count),
	PARAM_UINT(force_sliding_margin),
	PARAM_UINT(i_only_flag),
	PARAM_UINT(first_i_policy),
	PARAM_UINT(frmbase_cont_bitlevel),
	PARAM_UINT(frmbase_cont_bitlevel2),
	PARAM_UINT(udebug_flag),
	PARAM_UINT(udebug_pause_pos),
	PARAM_UINT(udebug_pause_val),
	PARAM_UINT(udebug_pause_decode_idx),
	PARAM_UINT(max_alloc_buf_count),
	PARAM_UINT(enable_itu_t35),
	PARAM_UINT(endian),
	PARAM_UINT(mmu_enable),
	PARAM_UINT(force_enable_mmu),
	PARAM_UINT(again_threshold),
	PARAM_UINT(stream_mode_start_num),
	PARAM_UINT(colocate_old_cal),
	PARAM_UINT_ARRAY(decode_frame_count),
	PARAM_UINT_ARRAY(display_frame_count),
	PARAM_UINT_ARRAY(max_process_time),
	PARAM_UINT_ARRAY(run_count),
	PARAM_UINT_ARRAY(not_run_ready),
	PARAM_UINT_ARRAY(input_empty),
	PARAM_UINT_ARRAY(max_get_frame_interval),
	PARAM_UINT_ARRAY(step),
	PARAM_UINT_ARRAY(ref_frame_mark_flag),
	PARAM_UINT(disp_vframe_valve_level),
	PARAM_UINT(double_write_mode),
	PARAM_UINT(mem_map_mode),
	PARAM_UINT(without_display_mode),
	PARAM_UINT(check_slice_num),
	PARAM_UINT(mb_count_threshold),
	PARAM_INT(loop_playback_poc_threshold),
	PARAM_INT(poc_threshold),
	PARAM_INT(loop_times),
	PARAM_UINT(force_config_fence),
	PARAM_UINT(force_low_latency),
	PARAM_UINT(fence_drop_error_frame),
	PARAM_UINT(fence_ignore_gap_error),
	PARAM_UINT(fence_early_trigger),
	PARAM_UINT(adjust_dpb_size),
	PARAM_UINT(one_packet_multi_frames_multi_run),
	PARAM_UINT(high_bandwidth_dynamic_enabled),
	PARAM_UINT(save_buffer),
	PARAM_UINT(enable_hw_timer),
	PARAM_UINT(disable_multi_slice_irq),
	PARAM_UINT(force_max_level_idc_52),
	PARAM_UINT(fluster),
	{ /* sentinel */ }
};
module_param_cb(params, &key_value_param_ops, &amvdec_h264_v4l_params, 0644);
#endif

MEDIA_PARAM(h264_debug_flag, uint, 0664);
MODULE_PARM_DESC(h264_debug_flag, "\n ammvdec_h264 h264_debug_flag\n");

MEDIA_PARAM(start_decode_buf_level, int, 0664);
MODULE_PARM_DESC(start_decode_buf_level,
		"\n ammvdec_h264 start_decode_buf_level\n");

MEDIA_PARAM(pre_decode_buf_level, int, 0664);
MODULE_PARM_DESC(pre_decode_buf_level, "\n ammvdec_h264 pre_decode_buf_level\n");

MEDIA_PARAM(fixed_frame_rate_mode, uint, 0664);
MODULE_PARM_DESC(fixed_frame_rate_mode, "\namvdec_h264 fixed_frame_rate_mode\n");

MEDIA_PARAM(decode_timeout_val, uint, 0664);
MODULE_PARM_DESC(decode_timeout_val, "\n amvdec_h264 decode_timeout_val\n");

MEDIA_PARAM(errordata_timeout_val, uint, 0664);
MODULE_PARM_DESC(errordata_timeout_val, "\n amvdec_h264 errordata_timeout_val\n");

MEDIA_PARAM(get_data_timeout_val, uint, 0664);
MODULE_PARM_DESC(get_data_timeout_val, "\n amvdec_h264 get_data_timeout_val\n");

MEDIA_PARAM(frame_max_data_packet, uint, 0664);
MODULE_PARM_DESC(frame_max_data_packet, "\n amvdec_h264 frame_max_data_packet\n");

MEDIA_PARAM(reorder_dpb_size_margin, uint, 0664);
MODULE_PARM_DESC(reorder_dpb_size_margin, "\n ammvdec_h264 reorder_dpb_size_margin\n");

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
MEDIA_PARAM(reorder_dpb_size_margin_dv, uint, 0664);
MODULE_PARM_DESC(reorder_dpb_size_margin_dv,
	"\n ammvdec_h264 reorder_dpb_size_margin_dv\n");

MEDIA_PARAM(dv_toggle_prov_name, uint, 0664);
MODULE_PARM_DESC(dv_toggle_prov_name, "\n dv_toggle_prov_name\n");

MEDIA_PARAM(dolby_meta_with_el, uint, 0664);
MODULE_PARM_DESC(dolby_meta_with_el, "\n dolby_meta_with_el\n");
#endif

MEDIA_PARAM(reference_buf_margin, uint, 0664);
MODULE_PARM_DESC(reference_buf_margin, "\n ammvdec_h264 reference_buf_margin\n");

#ifdef CONSTRAIN_MAX_BUF_NUM
MEDIA_PARAM(run_ready_max_vf_only_num, uint, 0664);
MODULE_PARM_DESC(run_ready_max_vf_only_num, "\n run_ready_max_vf_only_num\n");

MEDIA_PARAM(run_ready_display_q_num, uint, 0664);
MODULE_PARM_DESC(run_ready_display_q_num, "\n run_ready_display_q_num\n");

MEDIA_PARAM(run_ready_max_buf_num, uint, 0664);
MODULE_PARM_DESC(run_ready_max_buf_num, "\n run_ready_max_buf_num\n");
#endif

MEDIA_PARAM(radr, uint, 0664);
MODULE_PARM_DESC(radr, "\nradr\n");

MEDIA_PARAM(rval, uint, 0664);
MODULE_PARM_DESC(rval, "\nrval\n");

MEDIA_PARAM(h264_debug_mask, uint, 0664);
MODULE_PARM_DESC(h264_debug_mask, "\n amvdec_h264 h264_debug_mask\n");

MEDIA_PARAM(h264_debug_cmd, uint, 0664);
MODULE_PARM_DESC(h264_debug_cmd, "\n amvdec_h264 h264_debug_cmd\n");

MEDIA_PARAM(force_rate_streambase, int, 0664);
MODULE_PARM_DESC(force_rate_streambase, "\n amvdec_h264 force_rate_streambase\n");

MEDIA_PARAM(dec_control, int, 0664);
MODULE_PARM_DESC(dec_control, "\n amvdec_h264 dec_control\n");

MEDIA_PARAM(force_rate_framebase, int, 0664);
MODULE_PARM_DESC(force_rate_framebase, "\n amvdec_h264 force_rate_framebase\n");

MEDIA_PARAM(force_disp_bufspec_num, int, 0664);
MODULE_PARM_DESC(force_disp_bufspec_num, "\n amvdec_h264 force_disp_bufspec_num\n");

MEDIA_PARAM(V_BUF_ADDR_OFFSET, int, 0664);
MODULE_PARM_DESC(V_BUF_ADDR_OFFSET, "\n amvdec_h264 V_BUF_ADDR_OFFSET\n");

MEDIA_PARAM(prefix_aux_buf_size, uint, 0664);
MODULE_PARM_DESC(prefix_aux_buf_size, "\n prefix_aux_buf_size\n");

MEDIA_PARAM(suffix_aux_buf_size, uint, 0664);
MODULE_PARM_DESC(suffix_aux_buf_size, "\n suffix_aux_buf_size\n");

MEDIA_PARAM(fast_output_enable, uint, 0664);
MODULE_PARM_DESC(fast_output_enable, "\n amvdec_h264 fast_output_enable\n");

MEDIA_PARAM(error_proc_policy, uint, 0664);
MODULE_PARM_DESC(error_proc_policy, "\n amvdec_h264 error_proc_policy\n");

MEDIA_PARAM(v4l_error_policy, uint, 0664);
MODULE_PARM_DESC(v4l_error_policy, "\n amvdec_h264 v4l_error_policy\n");


MEDIA_PARAM(error_skip_count, uint, 0664);
MODULE_PARM_DESC(error_skip_count, "\n amvdec_h264 error_skip_count\n");

MEDIA_PARAM(force_sliding_margin, uint, 0664);
MODULE_PARM_DESC(force_sliding_margin, "\n amvdec_h264 force_sliding_margin\n");

MEDIA_PARAM(i_only_flag, uint, 0664);
MODULE_PARM_DESC(i_only_flag, "\n amvdec_h264 i_only_flag\n");

MEDIA_PARAM(first_i_policy, uint, 0664);
MODULE_PARM_DESC(first_i_policy, "\n amvdec_h264 first_i_policy\n");

MEDIA_PARAM(frmbase_cont_bitlevel, uint, 0664);
MODULE_PARM_DESC(frmbase_cont_bitlevel,
	"\n amvdec_h264 frmbase_cont_bitlevel\n");

MEDIA_PARAM(frmbase_cont_bitlevel2, uint, 0664);
MODULE_PARM_DESC(frmbase_cont_bitlevel2,
	"\n amvdec_h264 frmbase_cont_bitlevel\n");

MEDIA_PARAM(udebug_flag, uint, 0664);
MODULE_PARM_DESC(udebug_flag, "\n amvdec_mh264 udebug_flag\n");

MEDIA_PARAM(udebug_pause_pos, uint, 0664);
MODULE_PARM_DESC(udebug_pause_pos, "\n udebug_pause_pos\n");

MEDIA_PARAM(udebug_pause_val, uint, 0664);
MODULE_PARM_DESC(udebug_pause_val, "\n udebug_pause_val\n");

MEDIA_PARAM(udebug_pause_decode_idx, uint, 0664);
MODULE_PARM_DESC(udebug_pause_decode_idx, "\n udebug_pause_decode_idx\n");

MEDIA_PARAM(max_alloc_buf_count, uint, 0664);
MODULE_PARM_DESC(max_alloc_buf_count, "\n amvdec_h264 max_alloc_buf_count\n");

MEDIA_PARAM(enable_itu_t35, uint, 0664);
MODULE_PARM_DESC(enable_itu_t35, "\n amvdec_h264 enable_itu_t35\n");

MEDIA_PARAM(endian, uint, 0664);
MODULE_PARM_DESC(endian, "\nrval\n");

MEDIA_PARAM(mmu_enable, uint, 0664);
MODULE_PARM_DESC(mmu_enable, "\n mmu_enable\n");

MEDIA_PARAM(force_enable_mmu, uint, 0664);
MODULE_PARM_DESC(force_enable_mmu, "\n force_enable_mmu\n");

MEDIA_PARAM(again_threshold, uint, 0664);
MODULE_PARM_DESC(again_threshold, "\n again_threshold\n");

MEDIA_PARAM(stream_mode_start_num, uint, 0664);
MODULE_PARM_DESC(stream_mode_start_num, "\n stream_mode_start_num\n");

MEDIA_PARAM(colocate_old_cal, uint, 0664);
MODULE_PARM_DESC(colocate_old_cal, "\n amvdec_mh264 colocate_old_cal\n");

MEDIA_PARAM_ARRAY(decode_frame_count, uint, &max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(display_frame_count, uint, &max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(max_process_time, uint, &max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(run_count, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(not_run_ready, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(input_empty, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(max_get_frame_interval, uint,
	&max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(step, uint, &max_decode_instance_num, 0664);

MEDIA_PARAM_ARRAY(ref_frame_mark_flag, bool, &max_decode_instance_num, 0664);

MEDIA_PARAM(disp_vframe_valve_level, uint, 0664);
MODULE_PARM_DESC(disp_vframe_valve_level, "\n disp_vframe_valve_level\n");

MEDIA_PARAM(double_write_mode, uint, 0664);
MODULE_PARM_DESC(double_write_mode, "\n double_write_mode\n");

MEDIA_PARAM(mem_map_mode, uint, 0664);
MODULE_PARM_DESC(mem_map_mode, "\n mem_map_mode\n");

MEDIA_PARAM(without_display_mode, uint, 0664);
MODULE_PARM_DESC(without_display_mode, "\n without_display_mode\n");

MEDIA_PARAM(check_slice_num, uint, 0664);
MODULE_PARM_DESC(check_slice_num, "\n check_slice_num\n");

MEDIA_PARAM(mb_count_threshold, uint, 0664);
MODULE_PARM_DESC(mb_count_threshold, "\n mb_count_threshold\n");

MEDIA_PARAM(loop_playback_poc_threshold, int, 0664);
MODULE_PARM_DESC(loop_playback_poc_threshold, "\n loop_playback_poc_threshold\n");

MEDIA_PARAM(poc_threshold, int, 0664);
MODULE_PARM_DESC(poc_threshold, "\n poc_threshold\n");

MEDIA_PARAM(loop_times, int, 0664);
MODULE_PARM_DESC(loop_times, "\n loop_times\n");

MEDIA_PARAM(force_config_fence, uint, 0664);
MODULE_PARM_DESC(force_config_fence, "\n force enable fence\n");

MEDIA_PARAM(force_low_latency, uint, 0664);
MODULE_PARM_DESC(force_low_latency, "\n force low latency\n");

MEDIA_PARAM(fence_drop_error_frame, uint, 0664);
MODULE_PARM_DESC(fence_drop_error_frame, "\n fence drop error frame\n");

MEDIA_PARAM(fence_ignore_gap_error, uint, 0664);
MODULE_PARM_DESC(fence_ignore_gap_error, "\n fence ignore gap error\n");

MEDIA_PARAM(fence_early_trigger, uint, 0664);
MODULE_PARM_DESC(fence_early_trigger, "\n fence early trigger\n");

MEDIA_PARAM(adjust_dpb_size, uint, 0664);
MODULE_PARM_DESC(adjust_dpb_size, "\n adjust dpb size\n");

MEDIA_PARAM(one_packet_multi_frames_multi_run, uint, 0664);
MODULE_PARM_DESC(one_packet_multi_frames_multi_run, "\n one_packet_multi_frames_multi_run\n");

MEDIA_PARAM(high_bandwidth_dynamic_enabled, uint, 0664);
MODULE_PARM_DESC(high_bandwidth_dynamic_enabled, "\n amvdec_h264 high_bandwidth_dynamic_enabled\n");

MEDIA_PARAM(save_buffer, uint, 0664);
MODULE_PARM_DESC(save_buffer, "\n save_buffer\n");

module_param(enable_hw_timer, uint, 0664);
MODULE_PARM_DESC(enable_hw_timer, "\n enable_hw_timer\n");

module_param(disable_multi_slice_irq, uint, 0664);
MODULE_PARM_DESC(disable_multi_slice_irq, "\n disable_multi_slice_irq\n");

module_param(force_max_level_idc_52, uint, 0664);
MODULE_PARM_DESC(force_max_level_idc_52, "\n force_max_level_idc_52\n");

MEDIA_PARAM(fluster, uint, 0664);
MODULE_PARM_DESC(fluster, "\n fluster\n");

module_init(ammvdec_h264_driver_init_module);
module_exit(ammvdec_h264_driver_remove_module);

MODULE_DESCRIPTION("AMLOGIC H264 Video Decoder Driver");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS(DMA_BUF);
