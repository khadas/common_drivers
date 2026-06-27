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

#include "vdec_rt.h"
#define DEBUG
#include <linux/kernel.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/platform_device.h>
#include <linux/uaccess.h>
#include <linux/semaphore.h>
#include <linux/sched/rt.h>
#include <linux/interrupt.h>
#include <linux/vmalloc.h>
#include <linux/amlogic/media/utils/vformat.h>
#include <linux/amlogic/iomap.h>
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
//#include <linux/amlogic/media/video_sink/ionvideo_ext.h>
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
#include <linux/amlogic/media/video_sink/v4lvideo_ext.h>
#endif
#include <linux/amlogic/media/vfm/vfm_ext.h>
#include <linux/sched/clock.h>
#include <uapi/linux/sched/types.h>
#include <linux/signal.h>
/*for VDEC_DEBUG_SUPPORT*/
#include <linux/time.h>
#include "../../../stream_input/amports/streambuf.h"
#include "vdec.h"
#include "vdec_trace.h"
#include "../../../common/media_utils/media_utils.h"
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
#include "vdec_profile.h"
#endif
#include <linux/sched/clock.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/libfdt_env.h>
#include <linux/of_reserved_mem.h>
#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
#include <linux/dma-map-ops.h>
#else
#include <linux/dma-contiguous.h>
#endif
#include <linux/cma.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include "../../../stream_input/amports/amports_priv.h"

#include <linux/amlogic/media/utils/amports_config.h>
#include "../utils/amvdec.h"
#include "vdec_input.h"

#include "../../../common/media_clock/clk/clk.h"
#include <linux/reset.h>
#include <linux/amlogic/media/registers/cpu_version.h>
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <linux/amlogic/media/codec_mm/configs.h>
#include <linux/amlogic/media/frame_sync/ptsserv.h>
#include "../../../common/chips/decoder_cpu_ver_info.h"
#include "frame_check.h"
#include "vdec_canvas_utils.h"
#include "../../../amvdec_ports/aml_vcodec_drv.h"
#include "../../../common/media_utils/media_utils.h"
#include "../../../media_sync/pts_server/pts_server_core.h"
#include "scatter_input.h"
#ifdef DDK_DEFINE
#include "vdec_version.h"
#endif
#include "decoder_report.h"

#ifdef CONFIG_AMLOGIC_IONVIDEO
#include <linux/amlogic/media/video_sink/ionvideo_ext.h>
#else
int ionvideo_assign_map(char **receiver_name, int *inst)
{
	return -1;
}
#endif

#ifdef CONFIG_AMLOGIC_BUF_MANAGER
#include <linux/amlogic/media/video_processor/di_proc_buf_mgr.h>
#endif

//#if IS_ENABLED(CONFIG_AMLOGIC_TEE) || IS_ENABLED(CONFIG_AMLOGIC_TEE_MODULE)
#include <linux/amlogic/tee.h>
//#endif

//#include <dt-bindings/power/sc2-pd.h>
//#include <linux/amlogic/pwr_ctrl.h>
#include <linux/of_device.h>
#include <linux/reset.h>
#include "vdec_power_ctrl.h"
#include <linux/amlogic/media/frame_sync/timestamp.h>
#include "firmware.h"
#include "debug/dos_axi_monitor.h"
#include "vdec_dw.h"

/* resourcemanage */
#include "vdec_res/vdec_res.h"
#include <linux/amlogic/media/resource_mgr/resourcemanage.h>

static DEFINE_MUTEX(vdec_mutex);

#define MC_SIZE (4096 * 4)
#define CMA_ALLOC_SIZE SZ_64M
#define MEM_NAME "vdec_prealloc"
static int inited_vcodec_num;
#define jiffies_ms div64_u64(get_jiffies_64() * 1000, HZ)
static int poweron_clock_level;
static int debug_vdetect = 0;
static int keep_vdec_mem;
static unsigned int debug_trace_num = 16 * 20;
static int step_mode;
static unsigned int clk_config;

#define MAX_PRIORITY 100

unsigned int fc_debug;
unsigned int size_yuv_buf;
unsigned int aux_enable;
unsigned int checksum_enable;
unsigned int checksum_start_count;
char checksum_info[128] = "checksum info";
char checksum_filename[128] = "checksum";
u32 force_no_head_mode;

u32 vdec_ge2d_debug = 0;
uint dec_time_stat_flag;
uint dec_time_stat_reset;
u32 fps60_high_bandwidth_ms = 13;
u32 fps30_high_bandwidth_ms = 33;
u32 enable_scatter_input_feature = 0;
/*
0x1 : enable rdma
0x2 : check rdma result
*/
static int rdma_mode = 0x1;

static int one_pack_multi_f_set_align_size = 0;

/*
 * 0x1  : sched_priority to MAX_RT_PRIO -1.
 * 0x2  : always reload firmware.
 * 0x4  : vdec canvas debug enable
 * 0x100: enable vdec fence.
 * 0x400: enable run2cb time (Currently using)
 * 0x4000: enable hw time    (Currently using)
 * 0x8000: enable ddr BW     (Currently using)
 * 0x10000: enable print decoder time
 */
#define VDEC_DBG_SCHED_PRIO	(0x1)
#define VDEC_DBG_ALWAYS_LOAD_FW	(0x2)
#define VDEC_DBG_CANVAS_STATUS	(0x4)
#define VDEC_DBG_ENABLE_FENCE	(0x100)
#define VDEC_DBG_DUAL_CORE_DEBUG	(0x200)
#define VDEC_DBG_STUCK_STATE_DEBUG (0x800)
#define VDEC_DBG_ENABLE_CODE_RATE_DEBUG (0x1000)
#define VDEC_DBG_AUTO_CLK_GATE_DISABLE (0x2000)
#define VDEC_DBG_DDR_BW_DEBUG (0x8000)
#define VDEC_DBG_DISABLE_PRIORITY (0x10000)

#define FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_0 (27)
#define FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_1 (28)

#define FRAME_BASE_PATH_DI_V4LVIDEO_0 (29)
#define FRAME_BASE_PATH_DI_V4LVIDEO_1 (30)
#define FRAME_BASE_PATH_DI_V4LVIDEO_2 (31)

static u32 debug = VDEC_DBG_ALWAYS_LOAD_FW;
static u32 mc_lazy_load = 1;

static bool use_t5d_driver = false;
void use_t5d_driver_set(bool value)
{
	use_t5d_driver = value;
}
EXPORT_SYMBOL(use_t5d_driver_set);

u32 vdec_get_debug(void)
{
	return debug;
}
EXPORT_SYMBOL(vdec_get_debug);

static int dump_es_enable;
bool is_es_dump_enabled(int id)
{
	return (dump_es_enable & (1 << id));
}
EXPORT_SYMBOL(is_es_dump_enabled);

int hevc_max_reset_count;
EXPORT_SYMBOL(hevc_max_reset_count);

int no_powerdown;
EXPORT_SYMBOL(no_powerdown);
static int parallel_decode = 1;
static int fps_detection;
static int fps_clear;
static bool prog_only;

static int force_nosecure_even_drm;
static int disable_switch_single_to_mult;

static VDEC_DEFINE_SPINLOCK(vdec_spinlock);

#define HEVC_TEST_LIMIT 100
#define GXBB_REV_A_MINOR 0xA

#define PRINT_FRAME_INFO 1
#define DISABLE_FRAME_INFO 2

#define RESET7_REGISTER_LEVEL 0x1127
#define P_RESETCTRL_RESET5_LEVEL 0x15
#define P_RESETCTRL_RESET6_LEVEL 0x16

#define str(a) #a
#define xstr(a) str(a)

static int frameinfo_flag = 0;
static int v4lvideo_add_di = 1;
static int v4lvideo_add_ppmgr = 0;
static int max_di_instance = 2;
static int max_supported_di_instance = 4;
static int mediasync_add_di = 1;
static int mediasync_add_amlvideo2 = 0;
static unsigned int iframe_size_threshold = (1536 * 1024);

//static int path_debug = 0;

static int enable_mvdec_info = 1;

int decode_underflow = 0;
u32 debug_meta;
int rate_time_avg_cnt = 16;
int frame_fps = 60;
int code_rate_avg_threshold_hi = 130;
int rate_time_avg_threshold_hi = 16700;
int rate_time_avg_threshold_lo = 16700;

/*
 *[3:0]  0: s6 use DMC.
 *       1: s6 use HEVC path monitor.
 *[7:4]  Configure the DMC VDEC PORT.
 *[11:8] Configure the DMC HEVC PORT.
 */
u32 decoder_bw_config = 0x321;

static int mmu_copy_enable = 1;
static int mmu_copy_dynamic_alloc_buffer = 0;

static bool is_vdec_dual_core_mode(struct vdec_s *vdec);

static bool is_post_task_busy(struct vdec_s *vdec);
static void clear_mc_loaded_info(void);
st_userdata userdata;

struct am_reg {
	char *name;
	int offset;
};

struct vdec_isr_context_s {
	int index;
	int irq;
	irq_handler_t dev_isr;
	irq_handler_t dev_threaded_isr;
	void *dev_id;
	struct vdec_s *vdec;
};

struct decode_fps_s {
	u32 frame_count;
	u64 start_timestamp;
	u64 last_timestamp;
	u32 fps;
};

struct vdec_core_s {
	struct list_head connected_vdec_list;
	spinlock_t lock;
	spinlock_t canvas_lock;
	spinlock_t fps_lock;
	struct ida ida;
	atomic_t vdec_nr;
	struct vdec_s *vfm_vdec;
	struct vdec_s *active_vdec;
	struct vdec_s *active_hevc;
	struct vdec_s *active_hevc_back;
	struct vdec_s *hint_fr_vdec;
	struct platform_device *vdec_core_platform_device;
	struct device *cma_dev;
	struct semaphore sem;
	struct task_struct *thread;
	struct workqueue_struct *vdec_core_wq;
	struct reset_control *hevc_reset;

	unsigned long sched_mask;
	struct vdec_isr_context_s isr_context[VDEC_IRQ_MAX];
	int power_ref_count[VDEC_MAX];
	struct vdec_s *last_vdec;
	struct vdec_s *last_hevc;
	struct vdec_s *last_hevc_back;
	int parallel_dec;
	unsigned long power_ref_mask;
	int vdec_combine_flag;
	struct decode_fps_s decode_fps[MAX_INSTANCE_MUN];
	unsigned long stream_buff_flag;
	struct power_manager_s *pm;
	u32 vdec_resource_status;
	struct post_task_mgr_s post;
	u32 inst_cnt;
	unsigned long run_flag;
	int vf_duration;
	struct vdec_s *last_run_vdec;
	bool decoder_mmu_copy_flag;
	u32 vdec_cnt;
	u32 hevc_cnt;
	u32 hevcb_cnt;
	bool enable_sched_priority;
	int max_priority;
	u32 play_cnt;
	u32 avbcd_cnt;
	ulong hevc_mc_swap_addr;
	bool ucode_loaded;
	struct loaded_mc_info_s load_mc[2];
};

struct prefix_s {
	u64 stream_prefix;
	u64 bmmu_prefix;
	u64 dma_prefix;
	u32 scatter_input_prefix;
};
struct prefix_s g_prefix;

static struct vdec_core_s *vdec_core;

vdec_frame_rate_event_func frame_rate_notify = NULL;

void vdec_frame_rate_uevent(int dur)
{
	if (frame_rate_notify == NULL)
		return;

	if (unlikely(in_interrupt()))
		return;

	if (debug & VDEC_DBG_DETAIL_INFO)
		pr_info("vdec_frame_rate_uevent %d\n", dur);

	frame_rate_notify(dur);
}
EXPORT_SYMBOL(vdec_frame_rate_uevent);

void vdec_set_vf_dur(int dur)
{
	if (debug & VDEC_DBG_DETAIL_INFO)
		pr_info("vdec_set_vf_dur %d\n", dur);

	if (vdec_core)
		vdec_core->vf_duration = dur;
}
EXPORT_SYMBOL(vdec_set_vf_dur);

int vdec_get_vf_dur(void)
{
	if (vdec_core)
		return vdec_core->vf_duration;

	return 0;
}
EXPORT_SYMBOL(vdec_get_vf_dur);

u32 count_ones(u32 n)
{
	u32 count = 0;

	while (n) {
		n &= n - 1;
		count += 1;
	}
	return count;
}
EXPORT_SYMBOL(count_ones);

static u32 get_play_cnt(void)
{
	return vdec_core->play_cnt;
}

void register_frame_rate_uevent_func(vdec_frame_rate_event_func func)
{
	frame_rate_notify = func;
}
EXPORT_SYMBOL(register_frame_rate_uevent_func);

static const char * const vdec_status_string[] = {
	"VDEC_STATUS_UNINITIALIZED",
	"VDEC_STATUS_DISCONNECTED",
	"VDEC_STATUS_CONNECTED",
	"VDEC_STATUS_ACTIVE"
};
/*
bit [29] enable steam mode dv multi;
bit [28] enable print
bit [23:16] etc
bit [15:12]
	none 0 and not 0x1: force single
	none 0 and 0x1: force multi
bit [8]
	1: force dual
bit [3]
	1: use mavs for single mode
bit [2]
	1: force vfm path for frame mode
bit [1]
	1: force esparser auto mode
bit [0]
	1: disable audo manual mode ??
*/

static int debugflags;

static char vfm_path[VDEC_MAP_NAME_SIZE] = {"disable"};
static const char vfm_path_node[][VDEC_MAP_NAME_SIZE] =
{
	"video_render.0",
	"video_render.1",
	"amvideo",
	"videopip",
	"deinterlace",
	"dimulti.1",
	"amlvideo",
	"aml_video.1",
	"amlvideo2.0",
	"amlvideo2.1",
	"ppmgr",
	"ionvideo",
	"ionvideo.1",
	"ionvideo.2",
	"ionvideo.3",
	"ionvideo.4",
	"ionvideo.5",
	"ionvideo.6",
	"ionvideo.7",
	"ionvideo.8",
	"videosync.0",
	"v4lvideo.0",
	"v4lvideo.1",
	"v4lvideo.2",
	"v4lvideo.3",
	"v4lvideo.4",
	"v4lvideo.5",
	"v4lvideo.6",
	"v4lvideo.7",
	"v4lvideo.8",
	"fake-amvideo",
	"disable",
	"reserved",
};

int vdec_get_debug_flags(void)
{
	return debugflags;
}
EXPORT_SYMBOL(vdec_get_debug_flags);

void VDEC_PRINT_FUN_LINENO(const char *fun, int line)
{
	if (debugflags & 0x10000000)
		pr_info("%s, %d\n", fun, line);
}
EXPORT_SYMBOL(VDEC_PRINT_FUN_LINENO);

unsigned char is_mult_inc(unsigned int type)
{
	unsigned char ret = 0;
	if (vdec_get_debug_flags() & 0xf000)
		ret = (vdec_get_debug_flags() & 0x1000)
			? 1 : 0;
	else if (type & PORT_TYPE_DECODER_SCHED)
		ret = 1;
	return ret;
}
EXPORT_SYMBOL(is_mult_inc);

bool is_support_interlace_avbc(void)
{
	enum AM_MESON_CPU_MAJOR_ID cpu_major_id = get_cpu_major_id();

	if (cpu_major_id < AM_MESON_CPU_MAJOR_ID_TM2)
		return false;
	if (cpu_major_id == AM_MESON_CPU_MAJOR_ID_T5D ||
		cpu_major_id == AM_MESON_CPU_MAJOR_ID_GXLX3 ||
		cpu_major_id == AM_MESON_CPU_MAJOR_ID_TXHD2 ||
		cpu_major_id == AM_MESON_CPU_MAJOR_ID_T6D)
		return false;

	return true;
}
EXPORT_SYMBOL(is_support_interlace_avbc);

static const bool cores_with_input[VDEC_MAX] = {
	true,   /* VDEC_1 */
	false,  /* VDEC_HCODEC */
	false,  /* VDEC_2 */
	true,   /* VDEC_HEVC / VDEC_HEVC_FRONT */
	false,  /* VDEC_HEVC_BACK */
	false,  /* VDEC_WAVE  */
	true,  /* VDEC_AVBCD_SOFT */
};

static const bool cores_used[VDEC_MAX] = {
	true,   /* VDEC_1 */
	false,  /* VDEC_HCODEC */
	false,  /* VDEC_2 */
	true,   /* VDEC_HEVC / VDEC_HEVC_FRONT */
	true,  /* VDEC_HEVC_BACK */
	false, /* VDEC_WAVE  */
	true,  /* VDEC_AVBCD_SOFT */
};

static const int cores_int[VDEC_MAX] = {
	VDEC_IRQ_1,
	VDEC_IRQ_2,
	VDEC_IRQ_0,
	VDEC_IRQ_0,
	VDEC_IRQ_HEVC_BACK
};

static struct vdec_data_core_s vdec_data_core;

static void vdec_data_core_init(void)
{
	spin_lock_init(&vdec_data_core.vdec_data_lock);
}

int vdec_data_get_index(ulong data, struct vdec_data_buf_s *vdata_buf)
{
	struct vdec_data_info_s *vdata = (struct vdec_data_info_s *)data;
	int i = 0;

	for (i = 0; i < VDEC_DATA_NUM; i++) {
		struct vdec_data_s *pdata = &vdata->data[i];

		if ((atomic_read(&pdata->use_count) == 0) &&
			(pdata->alloc_flag == 2)) {
			if ((pdata->user_buf_size < vdata_buf->user_buf_size) ||
				(pdata->hdr10p_buf_size < vdata_buf->hdr10p_buf_size) ||
				(pdata->aux_buf_size < vdata_buf->aux_buf_size)) {

				if (pdata->user_data_buf != NULL) {
					kfree(pdata->user_data_buf);
					pdata->user_data_buf = NULL;
				}
				if (pdata->hdr10p_data_buf != NULL) {
					kfree(pdata->hdr10p_data_buf);
					pdata->hdr10p_data_buf = NULL;
				}
				if (pdata->aux_data_buf != NULL) {
					vfree(pdata->aux_data_buf);
					pdata->aux_data_buf = NULL;
				}
				pdata->alloc_flag = 0;
			} else {
				pdata->alloc_flag = 1;
				return i;
			}
		}

		if ((atomic_read(&pdata->use_count) == 0) &&
			(pdata->alloc_flag == 0)) {
			if (vdata_buf->alloc_policy & ALLOC_USER_BUF) {
				pdata->user_data_buf = kzalloc(vdata_buf->user_buf_size, GFP_KERNEL);
				if (pdata->user_data_buf == NULL) {
					pr_debug("alloc %dth userdata failed\n", i);
					return -1;
				}
				pdata->user_buf_size = vdata_buf->user_buf_size;
			}
			if (vdata_buf->alloc_policy & ALLOC_HDR10P_BUF) {
				pdata->hdr10p_data_buf = kzalloc(vdata_buf->hdr10p_buf_size, GFP_KERNEL);
				if (pdata->hdr10p_data_buf == NULL) {
					pr_debug("alloc %dth hdr10p failed\n", i);
					return -1;
				}
				pdata->hdr10p_buf_size = vdata_buf->hdr10p_buf_size;
			}
			if (vdata_buf->alloc_policy & ALLOC_AUX_BUF) {
				pdata->aux_data_buf = vzalloc(vdata_buf->aux_buf_size);
				if (pdata->aux_data_buf == NULL) {
					pr_debug("alloc %dth aux failed\n", i);
					return -1;
				}
				pdata->aux_buf_size = vdata_buf->aux_buf_size;
			}
			pdata->alloc_flag = 1;

			return i;
		}
	}
	pr_err("index to large > VDEC_DATA_NUM\n");
	return -1;
}
EXPORT_SYMBOL(vdec_data_get_index);

void vdec_data_buffer_count_increase(ulong data, int index, int cb_index)
{
	struct vdec_data_info_s *vdata = (struct vdec_data_info_s *)data;

	if (atomic_read(&vdata->data[index].use_count) == 0)
		atomic_inc(&vdata->buffer_count);
	atomic_inc(&vdata->data[index].use_count);

	vdata->release_callback[cb_index].private_data = (void *)&vdata->data[index];
}
EXPORT_SYMBOL(vdec_data_buffer_count_increase);

struct vdec_data_info_s *vdec_data_get(void)
{
	int i, j;
	struct vdec_data_core_s *core = &vdec_data_core;
	ulong flags;

	spin_lock_irqsave(&core->vdec_data_lock, flags);
	for (i = 0; i < VDEC_DATA_MAX_INSTANCE_NUM; i++) {
		if (atomic_read(&core->vdata[i].use_flag) == 0) {
			atomic_set(&core->vdata[i].use_flag, 1);
			for (j = 0; j < VDEC_DATA_NUM; j++) {
				core->vdata[i].release_callback[j].func = vdec_data_release;
				core->vdata[i].data[j].private_vdata = (void *)&core->vdata[i];
			}
			spin_unlock_irqrestore(&core->vdec_data_lock, flags);
			pr_debug("%s: get %dth vdata %p ok\n", __func__, i, &core->vdata[i]);
			return &core->vdata[i];
		}
	}
	spin_unlock_irqrestore(&core->vdec_data_lock, flags);
	return 0;
}
EXPORT_SYMBOL(vdec_data_get);

void vdec_data_release(struct codec_mm_s *mm, struct codec_mm_cb_s *cb)
{
	u32 i;
	struct vdec_data_s *data = (struct vdec_data_s *)cb->private_data;
	struct vdec_data_info_s *vdata = (struct vdec_data_info_s *)data->private_vdata;

	atomic_dec(&data->use_count);
	if (atomic_read(&data->use_count) == 0) {
		atomic_dec(&vdata->buffer_count);
		data->alloc_flag = 2;
	}

	if (atomic_read(&vdata->buffer_count) == 0) {
		for (i = 0; i < VDEC_DATA_NUM; i++) {
			struct vdec_data_s *rel_data = &vdata->data[i];

			if (rel_data->user_data_buf != NULL) {
				kfree(rel_data->user_data_buf);
				rel_data->user_data_buf = NULL;
			}
			if (rel_data->hdr10p_data_buf != NULL) {
				kfree(rel_data->hdr10p_data_buf);
				rel_data->hdr10p_data_buf = NULL;
			}
			if (rel_data->aux_data_buf != NULL) {
				vfree(rel_data->aux_data_buf);
				rel_data->aux_data_buf = NULL;
			}
			rel_data->alloc_flag = 0;
		}
		atomic_set(&vdata->use_flag, 0);
		pr_debug("%s:release vdata %p\n", __func__, vdata);
	}

	return ;
}
EXPORT_SYMBOL(vdec_data_release);

#ifdef DEBUG_PORT

vdec_dbg_export vdec_dbg_export_func;
EXPORT_SYMBOL(vdec_dbg_export_func);

void vdec_debug_port_register(vdec_dbg_export func)
{
	vdec_dbg_export_func = func;
}
EXPORT_SYMBOL(vdec_debug_port_register);

void vdec_debug_port_unregister(void)
{
	vdec_dbg_export_func = NULL;
}
EXPORT_SYMBOL(vdec_debug_port_unregister);

int vdec_dbg_phys_write(const ulong src, u32 size,
	int vdec_id, const char *file_name_fmt, ...)
{
	char *file;
	va_list args;
	int ret = 0;

	if (vdec_dbg_export_func) {
		file = vzalloc(64);
		if (file) {
			va_start(args, file_name_fmt);
			vsnprintf(file, 64, file_name_fmt, args);
			va_end(args);
			/* export with phys addr */
			ret = vdec_dbg_export_func(file, (void *)src, size, 1, vdec_id);
			vfree(file);
		}
	}

	return ret;
}
EXPORT_SYMBOL(vdec_dbg_phys_write);

int vdec_dbg_virt_write(const void *src, u32 size,
	int vdec_id, const char *file_name_fmt, ...)
{
	char *file;
	va_list args;
	int ret = 0;

	if (vdec_dbg_export_func) {
		file = vzalloc(64);
		if (file) {
			va_start(args, file_name_fmt);
			vsnprintf(file, 64, file_name_fmt, args);
			va_end(args);
			/* export with virt addr */
			ret = vdec_dbg_export_func(file, src, size, 0, vdec_id);
			vfree(file);
		}
	}

	return ret;
}
EXPORT_SYMBOL(vdec_dbg_virt_write);
#endif

unsigned long vdec_canvas_lock(void)
{
	unsigned long flags;
	spin_lock_irqsave(&vdec_core->canvas_lock, flags);

	return flags;
}

void vdec_canvas_unlock(unsigned long flags)
{
	spin_unlock_irqrestore(&vdec_core->canvas_lock, flags);
}

unsigned long vdec_fps_lock(struct vdec_core_s *core)
{
	unsigned long flags;
	spin_lock_irqsave(&core->fps_lock, flags);

	return flags;
}

void vdec_fps_unlock(struct vdec_core_s *core, unsigned long flags)
{
	spin_unlock_irqrestore(&core->fps_lock, flags);
}

unsigned long vdec_core_lock(struct vdec_core_s *core)
{
	unsigned long flags;

	spin_lock_irqsave(&core->lock, flags);

	return flags;
}

void vdec_core_unlock(struct vdec_core_s *core, unsigned long flags)
{
	spin_unlock_irqrestore(&core->lock, flags);
}

unsigned long vdec_power_lock(struct vdec_s *vdec)
{
	unsigned long flags;

	spin_lock_irqsave(&vdec->power_lock, flags);

	return flags;
}
EXPORT_SYMBOL(vdec_power_lock);

void vdec_power_unlock(struct vdec_s *vdec, unsigned long flags)
{
	spin_unlock_irqrestore(&vdec->power_lock, flags);
}
EXPORT_SYMBOL(vdec_power_unlock);

void vdec_up(struct vdec_s *vdec)
{
	struct vdec_core_s *core = vdec_core;

	if (debug & 8)
		pr_info("vdec_up, id:%d\n", vdec->id);
	up(&core->sem);
}
EXPORT_SYMBOL(vdec_up);

static u64 vdec_get_us_time_system(void)
{
	return div64_u64(local_clock(), 1000);
}

static void vdec_fps_clear(int id)
{
	if (id >= MAX_INSTANCE_MUN)
		return;

	vdec_core->decode_fps[id].frame_count = 0;
	vdec_core->decode_fps[id].start_timestamp = 0;
	vdec_core->decode_fps[id].last_timestamp = 0;
	vdec_core->decode_fps[id].fps = 0;
}

static void vdec_fps_clearall(void)
{
	int i;

	for (i = 0; i < MAX_INSTANCE_MUN; i++) {
		vdec_core->decode_fps[i].frame_count = 0;
		vdec_core->decode_fps[i].start_timestamp = 0;
		vdec_core->decode_fps[i].last_timestamp = 0;
		vdec_core->decode_fps[i].fps = 0;
	}
}

static void vdec_fps_detec(int id)
{
	unsigned long flags;

	if (fps_detection == 0)
		return;

	if (id >= MAX_INSTANCE_MUN)
		return;

	flags = vdec_fps_lock(vdec_core);

	if (fps_clear == 1) {
		vdec_fps_clearall();
		fps_clear = 0;
	}

	vdec_core->decode_fps[id].frame_count++;
	if (vdec_core->decode_fps[id].frame_count == 1) {
		vdec_core->decode_fps[id].start_timestamp =
			vdec_get_us_time_system();
		vdec_core->decode_fps[id].last_timestamp =
			vdec_core->decode_fps[id].start_timestamp;
	} else {
		vdec_core->decode_fps[id].last_timestamp =
			vdec_get_us_time_system();
		vdec_core->decode_fps[id].fps =
				(u32)div_u64(((u64)(vdec_core->decode_fps[id].frame_count) *
					10000000000),
					(vdec_core->decode_fps[id].last_timestamp -
					vdec_core->decode_fps[id].start_timestamp));
	}
	vdec_fps_unlock(vdec_core, flags);
}

static void vdec_dmc_pipeline_reset(void)
{
	/*
	 * bit15: vdec_piple
	 * bit14: hevc_dmc_piple
	 * bit13: hevcf_dmc_pipl
	 * bit12: wave420_dmc_pipl
	 * bit11: hcodec_dmc_pipl
	 */

	WRITE_RESET_REG(RESET7_REGISTER,
		(1 << 15) | (1 << 14) | (1 << 13) |
		(1 << 12) | (1 << 11));
}

static void vdec_stop_armrisc(int hw)
{
	ulong timeout = jiffies + HZ;

	if (hw == VDEC_INPUT_TARGET_VLD) {
		WRITE_VREG(MPSR, 0);
		WRITE_VREG(CPSR, 0);

		while (READ_VREG(IMEM_DMA_CTRL) & 0x8000) {
			if (time_after(jiffies, timeout))
				break;
		}

		timeout = jiffies + HZ;
		while (READ_VREG(LMEM_DMA_CTRL) & 0x8000) {
			if (time_after(jiffies, timeout))
				break;
		}
	} else if (hw == VDEC_INPUT_TARGET_HEVC) {
		WRITE_VREG(HEVC_MPSR, 0);
		WRITE_VREG(HEVC_CPSR, 0);

		while (READ_VREG(HEVC_IMEM_DMA_CTRL) & 0x8000) {
			if (time_after(jiffies, timeout))
				break;
		}

		timeout = jiffies + HZ/10;
		while (READ_VREG(HEVC_LMEM_DMA_CTRL) & 0x8000) {
			if (time_after(jiffies, timeout))
				break;
		}
	}
}

static void vdec_dbus_ctrl(bool enable)
{
	if (enable) {
		WRITE_VREG(VDEC_ASSIST_DBUS_DISABLE, 0);
	} else {
		u32 nop_cnt = 200;
		WRITE_VREG(VDEC_ASSIST_DBUS_DISABLE, 0xffff);
		while (READ_VREG(VDEC_ASSIST_DBUS_DISABLE) != 0xffff);
		while (nop_cnt--);
	}
}

static int hevcb_dual_core_status_wait(void)
{
	ulong timeout;
	u32 core1_st, core2_st;

	timeout = jiffies + HZ/10;
	do {
		core1_st = READ_VREG(HEVC_ASSIST_AXI_STATUS_DBE0_LO);
		core2_st = READ_VREG(HEVC_ASSIST_AXI_STATUS_DBE1_LO);

		//idle_mask ((1 << 15) | (1 << 11)) = 0x8800
		if ((core1_st & 0x8800) && (core2_st & 0x8800))
			break;
		if (time_after(jiffies, timeout)) {
			pr_err("%s back timeout %x, %x\n", __func__, core1_st, core2_st);
			return -1;
		}
	} while (1);

	return 0;
}

void hevc_arb_ctrl_front_or_back(bool enable, bool front_flag)
{
	u32 nop_cnt = 200;

	if (enable) {
		if (front_flag) {
			CLEAR_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 6));
		} else {
			CLEAR_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 14)); //enable front/back arbiter
		}
	} else {
		if (front_flag) {
			/* front disable */
			SET_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 6)); // disable front arbiter

			dos_wait_status(HEVC_ASSIST_AXI_STATUS_DFE_LO, ((1 << 15) | (1 << 11)), 1);

			dos_wait_status(HEVC_ASSIST_AFIFO_CTRL, (1 << 26), 0);
		} else {
			/* back disable */
			SET_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 14)); // disable back arbiter

			hevcb_dual_core_status_wait();

			dos_wait_status(HEVC_ASSIST_AFIFO_CTRL, (0x1b << 27), 0);
		}

		while (nop_cnt--);
	}
}
EXPORT_SYMBOL(hevc_arb_ctrl_front_or_back);

static void hevc_arb_ctrl(bool enable)
{
	u32 f_st, b_st, mask, nop_cnt = 200;

	if (enable) {
		//enable front/back arbiter
		if (is_hevc_fb_bus_ctrl()) {
			CLEAR_VREG_MASK(HEVC_ASSIST_AXI_CTRL, ((1 << 6) | (1 << 14)));
		} else {
			CLEAR_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 6));
		}
	} else {
		if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) {
			f_st = HEVC_ASSIST_AXI_STATUS_DFE_LO;
			b_st = HEVC_ASSIST_AXI_STATUS_FB_LO;
		 } else {
			f_st = HEVC_ASSIST_AXI_STATUS;
			b_st = HEVC_ASSIST_AXI_STATUS2_LO;
		 }

		// disable front arbiter
		SET_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 6));

		dos_wait_status(f_st, ((1 << 15) | (1 << 11)), 1);

		if (is_hevc_fb_bus_ctrl()) {
			// disable back arbiter
			SET_VREG_MASK(HEVC_ASSIST_AXI_CTRL, (1 << 14));

			dos_wait_status(b_st, ((1 << 15) | (1 << 11)), 1);
		}

		mask = get_hevc_bus_idle_mask();
		if (mask)
			dos_wait_status(HEVC_ASSIST_AFIFO_CTRL, mask, 0);

		while (nop_cnt--);
	}
}

static void dec_dmc_port_ctrl(bool dmc_on, u32 target)
{
	unsigned long flags;
	unsigned int sts_reg_addr = DMC_CHAN_STS;
	unsigned int mask = 0;
	unsigned int cpu_type = get_cpu_major_id();

	if (target == VDEC_INPUT_TARGET_VLD) {
		if ((cpu_type == AM_MESON_CPU_MAJOR_ID_S7) ||
			(cpu_type == AM_MESON_CPU_MAJOR_ID_S7D) ||
			(cpu_type == AM_MESON_CPU_MAJOR_ID_S6)) {
			mask = (1 << 8);
		} else {
			mask = (1 << 13);	/*bit13: DOS VDEC interface*/
			if (cpu_type >= AM_MESON_CPU_MAJOR_ID_G12A)
				mask = (1 << 21);
		}
	} else if (target == VDEC_INPUT_TARGET_HEVC) {
		if ((cpu_type == AM_MESON_CPU_MAJOR_ID_S7) ||
			(cpu_type == AM_MESON_CPU_MAJOR_ID_S7D)) {
			mask = (1 << 7);
		} else if  (cpu_type == AM_MESON_CPU_MAJOR_ID_S6) {
			mask = (1 << 6) | (1 << 7);
		} else {
			mask = (1 << 4); /*hevc*/
			if ((cpu_type >= AM_MESON_CPU_MAJOR_ID_G12A) &&
				(cpu_type != AM_MESON_CPU_MAJOR_ID_T5W) &&
				(cpu_type != AM_MESON_CPU_MAJOR_ID_TXHD2) &&
				(cpu_type != AM_MESON_CPU_MAJOR_ID_S1A) &&
				(cpu_type != AM_MESON_CPU_MAJOR_ID_T6D))
				mask |= (1 << 8); /*hevcb */
		}
	}

	if (!mask) {
		pr_info("debug dmc ctrl return\n");
		return;
	}

	if (dmc_on) {
		/* dmc async on request */
		vdec_spin_lock_irqsave(&vdec_spinlock, flags);

		codec_dmcbus_write(DMC_REQ_CTRL,
			codec_dmcbus_read(DMC_REQ_CTRL) | mask);

		vdec_spin_unlock_irqrestore(&vdec_spinlock, flags);
	} else {
		/* dmc async off request */
		vdec_spin_lock_irqsave(&vdec_spinlock, flags);

		codec_dmcbus_write(DMC_REQ_CTRL,
			codec_dmcbus_read(DMC_REQ_CTRL) & ~mask);

		vdec_spin_unlock_irqrestore(&vdec_spinlock, flags);

		switch (cpu_type) {
		case AM_MESON_CPU_MAJOR_ID_S4:
		case AM_MESON_CPU_MAJOR_ID_S4D:
		case AM_MESON_CPU_MAJOR_ID_T5W:
			sts_reg_addr = S4_DMC_CHAN_STS;
			break;
		case AM_MESON_CPU_MAJOR_ID_T5:
		case AM_MESON_CPU_MAJOR_ID_T5D:
		case AM_MESON_CPU_MAJOR_ID_TXHD2:
			sts_reg_addr = T5_DMC_CHAN_STS;
			break;
		case AM_MESON_CPU_MAJOR_ID_SC2:
			sts_reg_addr = TM2_REVB_DMC_CHAN_STS;
			break;
		case AM_MESON_CPU_MAJOR_ID_TM2:
			if (is_cpu_meson_revb())
				sts_reg_addr = TM2_REVB_DMC_CHAN_STS;
			else
				sts_reg_addr = DMC_CHAN_STS;
			break;
		case AM_MESON_CPU_MAJOR_ID_S1A:
			sts_reg_addr = 0xb7;
			break;
		case AM_MESON_CPU_MAJOR_ID_S7:
			sts_reg_addr = 0xcc;
			break;
		case AM_MESON_CPU_MAJOR_ID_S7D:
		case AM_MESON_CPU_MAJOR_ID_T6D:
			sts_reg_addr = 0xcf;
			break;
		case AM_MESON_CPU_MAJOR_ID_S6:
			sts_reg_addr = 0xd8;
			break;
		default:
			sts_reg_addr = DMC_CHAN_STS;
			break;
		}
		while (!(codec_dmcbus_read(sts_reg_addr)
				& mask))
				;
	}
}

void arb_ctrl_wait_idle(int enable)
{
	int mask, val;

	if (enable) {
		CLEAR_VREG_MASK(HEVC_ASSIST_AXI_CTRL, ((1 << 6 ) | (1 << 14) | (1 << 22)));

		if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T6X) {
			val = read_sysctrl_reg(SYSCTRL_AXI_PIPE_CTRL0);
			write_sysctrl_reg(SYSCTRL_AXI_PIPE_CTRL0, val | (1 << 6));
		}
	} else {
		SET_VREG_MASK(HEVC_ASSIST_AXI_CTRL, ((1 << 6 ) | (1 << 14) | (1 << 22)));

		if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_C5) {
			dos_wait_status(HEVC_ASSIST_AXI_CTRL, (1 << 31), 1);
		} else {
			dos_wait_status(HEVC_ASSIST_AXI_STATUS_DFE_LO, ((1 << 11) | (1 << 15)), 1);

			mask = get_hevc_bus_idle_mask();
			if (mask)
				dos_wait_status(HEVC_ASSIST_AFIFO_CTRL, mask, 0);

			if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T6X) {
				val = read_sysctrl_reg(SYSCTRL_AXI_PIPE_CTRL0);
				write_sysctrl_reg(SYSCTRL_AXI_PIPE_CTRL0, val & ~(1 << 6));

				sysctrl_wait_status(SYSCTRL_AXI_PIPE_CTRL0, (1 << 7), 1);
			}
		}
	}
}
EXPORT_SYMBOL(arb_ctrl_wait_idle);

static void dec_pipeline_idle_ctrl(struct vdec_s *vdec,
	int target, bool enable)
{
	if (is_vdec_hevc_combine()) {
		arb_ctrl_wait_idle(enable);
	} else {
		if (target == VDEC_INPUT_TARGET_VLD) {
			if (is_vdec_bus_ctrl()) {
				vdec_dbus_ctrl(enable);
				return;
			}
		} else if (target == VDEC_INPUT_TARGET_HEVC) {
			if (is_hevc_bus_ctrl()) {
				hevc_arb_ctrl(enable);
				return;
			}
		}
		dec_dmc_port_ctrl(enable, target);
	}
}

#ifdef NEW_FB_CODE
/* clear unfinished hw status */
void fb_hw_status_clear(bool is_front)
{
	u32 reg_val;

	if (is_front) {
		/* front end clr */
		reg_val = READ_VREG(HEVC_ASSIST_FB_W_CTL);
		reg_val &= (~0x3);
		WRITE_VREG(HEVC_ASSIST_FB_W_CTL, reg_val);

		WRITE_VREG(HEVC_ASSIST_FB_PIC_CLR, 1);
	} else {
		/* back end clr */
		reg_val = READ_VREG(HEVC_ASSIST_FB_R_CTL);
		reg_val &= ~(0x3);
		WRITE_VREG(HEVC_ASSIST_FB_R_CTL, reg_val);

		reg_val = READ_VREG(HEVC_ASSIST_FB_R_CTL1);
		reg_val &= ~(0x3);
		WRITE_VREG(HEVC_ASSIST_FB_R_CTL1, reg_val);

		WRITE_VREG(HEVC_ASSIST_FB_PIC_CLR, 2);
	}
}
EXPORT_SYMBOL(fb_hw_status_clear);
#endif

void vdec_disable_DMC(struct vdec_s *vdec)
{
	/*close first,then wait pedding end,timing suggestion from vlsi*/
	struct vdec_input_s *input = &vdec->input;

	/* need to stop armrisc. */
	if (!IS_ERR_OR_NULL(vdec->dev))
		vdec_stop_armrisc(input->target);

	if (is_vdec_hevc_combine()) {
		arb_ctrl_wait_idle(0);
	} else {
		if (input->target == VDEC_INPUT_TARGET_VLD) {
			if (is_vdec_bus_ctrl()) {
				if (!vdec_on(VDEC_1))
					return;
				vdec_dbus_ctrl(0);
				return;
			}
		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
			if (is_hevc_bus_ctrl()) {
				if (!vdec_on(VDEC_HEVC))
					return;
				if (is_vdec_dual_core_mode(vdec)) {
					hevc_arb_ctrl_front_or_back(0, 1);
					hevc_arb_ctrl_front_or_back(0, 0);
				} else
					hevc_arb_ctrl(0);	//check dbe1 when loaded backcore ucode
				return;
			}
		}
		dec_dmc_port_ctrl(0, input->target);
	}

	if (debug & VDEC_DBG_DETAIL_INFO)
		pr_debug("%s input->target= 0x%x\n", __func__, input->target);
}

static void vdec_enable_DMC(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;

	if (is_vdec_hevc_combine()) {
		arb_ctrl_wait_idle(1);
	} else {

		if (input->target == VDEC_INPUT_TARGET_VLD) {
			if (is_vdec_bus_ctrl()) {
				vdec_dbus_ctrl(1);
				return;
			}
		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
			if (is_hevc_bus_ctrl()) {
				hevc_arb_ctrl(1);
				return;
			}
		}

		/*must to be reset the dmc pipeline if it's g12b.*/
		if (get_cpu_type() == AM_MESON_CPU_MAJOR_ID_G12B)
			vdec_dmc_pipeline_reset();

		dec_dmc_port_ctrl(1, input->target);
	}

	pr_debug("%s input->target= 0x%x\n", __func__, input->target);
}

static inline void stream_prefix_set(ulong prefix)
{
	g_prefix.stream_prefix = prefix;
}

inline u64 stream_prefix_get(void)
{
	return g_prefix.stream_prefix;
}
EXPORT_SYMBOL(stream_prefix_get);

inline static void scatter_input_prefix_set(ulong prefix)
{
	g_prefix.scatter_input_prefix = prefix;
}

inline u32 scatter_input_prefix_get(void)
{
	return g_prefix.scatter_input_prefix;
}
EXPORT_SYMBOL(scatter_input_prefix_get);

void hevc_prefix_config(int dma_prefix, int bmmu_prefix)
{
	int prefix;
	int stream_prefix = PREFIX_ADDR(stream_prefix_get());
	int scatter_input_prefix = scatter_input_prefix_get();
	if (!is_support_34bit_mode())
		return;

	prefix = dma_prefix & 0x3;

	if (is_vdec_hevc_combine()) {
		/*
		 * HEVC_ASSIST_AXIADDR_PREFIX
		 * bit[23:22] dma wr
		 * bit[21:20] dma rd
		 * bit[19:18] stream wr
		 * bit[17:16] stream rd
		 * bit[11:10] vcpu lmem
		 * bit[9:8]   vcpu imem
		 */
		WRITE_VREG(HEVC_ASSIST_AXIADDR_PREFIX,
					(prefix << 10) |
					(stream_prefix << 16) |
					(stream_prefix << 18) |
					(prefix << 20) |
					(prefix << 22) |
					(scatter_input_prefix << 24));

		prefix = bmmu_prefix & 0x3;

		/*
		 * HEVCD_IPP_AXIADDR_PREFIX
		 * bit[9:8] comp
		 * bit[5:4] nv21
		 * bit[1:0] intra
		 */
		WRITE_VREG(HEVCD_IPP_AXIADDR_PREFIX,
					(prefix << 0) |
					(prefix << 4) |
					(prefix << 8));

		/*
		 * HEVC_MPRED_CTRL11
		 * bit[5:4] abv
		 * bit[3:2] col
		 * bit[1:0] cm_ptr
		 */
		WRITE_VREG(HEVC_MPRED_CTRL11,
					(prefix << 0) |
					(prefix << 2) |
					(prefix << 4));

		/*
		 * HEVC_DBLK_PREFIX
		 * bit[11:10] aps
		 * bit[9:8]   upscl
		 * bit[7:6]   cdef
		 * bit[5:4]   adp
		 * bit[3:2]   xio
		 * bit[1:0]   cpi
		 */
		WRITE_VREG(HEVC_DBLK_PREFIX,
					(prefix << 0) |
					(prefix << 2) |
					(prefix << 4) |
					(prefix << 6) |
					(prefix << 8) |
					(prefix << 10));

		/*
		 * HEVC_OW_AXIADDR_PREFIX
		 * bit[29:28] vinfo_addr(DWCM)
		 * bit[25:24] mmu_dma_baddr(DWCM)
		 * bit[21:20] header_addr(AFBC)
		 * bit[17:16] vinfo_addr(AFBC)
		 * bit[13:12] mmu_dma_baddr(AFBC)
		 * bit[9:8]   fgs_table_start_addr
		 * bit[5:4]   dw_vh_addr
		 * bit[1:0]   nv21_addr
		 */
		WRITE_VREG(HEVC_OW_AXIADDR_PREFIX,
					(prefix << 0) |
					(prefix << 4) |
					(prefix << 12) |
					(prefix << 16) |
					(prefix << 20));
	} else {
		/*
		 * HEVC_ASSIST_AXIADDR_PREFIX
		 * bit[21:20] ipp_intralbuf_axiaddr_prefix
		 * bit[19:18] awaddr_axi_dma_prefix
		 * bit[17:16] araddr_axi_dma_prefix
		 * bit[15:14] awaddr_axi_stream_prefix
		 * bit[13:12] araddr_axi_stream_prefix
		 * bit[11:10] awaddr_axi_fb_prefix
		 * bit[9:8]  araddr_axi_fb_prefix
		 * bit[7:6]  vcpu_lmem_dma_prefix
		 * bit[5:4]  vcpu_imem_dma_prefix
		 * bit[3:2]  fb_wr_mmu_map_addr_prefix
		 * bit[1:0]	 fb_rd_mmu_map_addr_prefix
		 */
		WRITE_VREG(HEVC_ASSIST_AXIADDR_PREFIX,
						(prefix << 0) |
						(prefix << 2) |
						(prefix << 6) |
						(prefix << 8) |
						(prefix << 10) |
						(stream_prefix << 12) |
						(stream_prefix << 14) |
						(prefix << 16) |
						(prefix << 18) |
						(prefix << 20) |
						(scatter_input_prefix << 24));

		prefix = bmmu_prefix & 0x3;
		/*
		 * HEVC_MPRED_CTRL11
		 * bit[5:4] abv_prefix
		 * bit[3:2] col_prefix
		 * bit[1:0] cm_ptr_prefix
		 */
		WRITE_VREG(HEVC_MPRED_CTRL11,
						(prefix << 0) |
						(prefix << 2) |
						(prefix << 4));
		/*
		 * HEVC_OW_AXIADDR_PREFIX
		 * bit[1:0]    nv21
		 * bit[5:4]    dw_vbh
		 * bit[9:8]    fgs_table
		 * bit[13:12]  mmu_dma_baddr  (afbc)
		 * bit[17:16]  vinfo_addr     (afbc)
		 * bit[21:20]  header_addr    (afbc)
		 * bit[25:24]  mmu_dma_baddr  (dw cm)
		 * bit[29:28]  vinfo_addr     (dw cm)
		 */
		WRITE_VREG(HEVC_OW_AXIADDR_PREFIX,
						(prefix << 0) | //nv21
						(prefix << 4) |
						(prefix << 12) |
						(prefix << 16) |
						(prefix << 20));
		WRITE_VREG(HEVC_DBLK_PREFIX,
						(prefix << 0) |
						(prefix << 2) |
						(prefix << 4) |
						(prefix << 6) |
						(prefix << 8));
		WRITE_VREG(HEVCD_IPP_AXIADDR_PREFIX,
						(prefix << 0) |
						(prefix << 4) |
						(prefix << 8));
	}
}
EXPORT_SYMBOL(hevc_prefix_config);

void vdec_prefix_config(u32 prefix)
{
	int stream_prefix = PREFIX_ADDR(stream_prefix_get());

	if (!is_support_34bit_mode())
		return;

	prefix &= 0x3;

	if (is_vdec_hevc_combine()) {
		/*
		 * AXI_ADDR_34
		 * bit[21:20] pscale wr/rd
		 * bit[19:18] dblkr rd
		 * bit[17:16] dc dw wr
		 * bit[15:14] dc2 wr
		 * bit[13:12] extif wr/rd
		 * bit[11:10] ost wr/rd
		 * bit[9:8]   mc wr
		 * bit[7:6]   iqidct wr/rd
		 * bit[5:4]   co mb wr/rd
		 * bit[3:2]   h264 top wr/rd
		 * bit[1:0]   vld wr/rd
		 */
		WRITE_VREG(AXI_ADDR_34,
					(stream_prefix << 0) |
					(prefix << 2) |
					(prefix << 4) |
					(prefix << 6) |
					(prefix << 8) |
					(prefix << 10) |
					(prefix << 12) |
					(prefix << 14) |
					(prefix << 16) |
					(prefix << 18) |
					(prefix << 20));
		hevc_prefix_config(prefix, prefix);
	} else {
		/*
		 * DOS VDEC AXI ID:
		 * 0x00: VLD
		 * 0x04: DCAC
		 * 0x08: PSC
		 * 0x0c: PIC_DC
		 * 0x10: Amrisc IMEM
		 * 0x14: Amrisc LMEM
		 * 0x19: CO_MB
		 * 0x1c: DOubleWrite
		 * 0x20: PIC_DC2 (mpeg2/mepg4)
		 * 0x21: PIC_DC2 (h264)
		 * 0x24: H264TOP
		 * 0x28: MC_MBBOT
		 * 0x2c~0x2f: EXTIF BUF0~BUF3 Write
		 * 0x30~0x33: EXTIF BUF0~BUF3 Read
		 */
		WRITE_VREG(VDEC_AXI34_CONFIG_0,
						(stream_prefix << 14) | (0x00 << 8));
		WRITE_VREG(VDEC_AXI34_CONFIG_1,
						(prefix << 14) | (0x08 << 8) |
						(prefix <<  6) | (0x04 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_2,
						(prefix << 14) | (0x14 << 8) |
						(prefix <<  6) | (0x0c << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_3,
						(prefix << 14) | (0x1c << 8) |
						(prefix <<  6) | (0x19 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_4,
						(prefix << 14) | (0x24 << 8) |
						(prefix <<  6) | (0x21 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_5,
						(0 << 14) | (0x10 << 8) |     // IMEM 0x10
						(prefix <<  6) | (0x28 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_6,
						(prefix << 14) | (0x2d << 8) |
						(prefix <<  6) | (0x2c << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_7,
						(prefix << 14) | (0x20 << 8) |
						(prefix <<  6) | (0x2e << 0));
	}
}
EXPORT_SYMBOL(vdec_prefix_config);

void vdec_mmu_prefix_config(u32 prefix)
{
	int stream_prefix = PREFIX_ADDR(stream_prefix_get());
	int scatter_input_prefix = scatter_input_prefix_get();
	if (!is_support_34bit_mode())
		return;

	prefix &= 0x3;

	if (is_vdec_hevc_combine()) {
		/*
		 * AXI_ADDR_34
		 * bit[21:20] pscale wr/rd
		 * bit[19:18] dblkr rd
		 * bit[17:16] dc dw wr
		 * bit[15:14] dc2 wr
		 * bit[13:12] extif wr/rd
		 * bit[11:10] ost wr/rd
		 * bit[9:8]   mc wr
		 * bit[7:6]   iqidct wr/rd
		 * bit[5:4]   co mb wr/rd
		 * bit[3:2]   h264 top wr/rd
		 * bit[1:0]   vld wr/rd
		 */
		WRITE_VREG(AXI_ADDR_34,
					(stream_prefix << 0) |
					(prefix << 2) |
					(prefix << 4) |
					(prefix << 6) |
					(prefix << 8) |
					(prefix << 10) |
					(prefix << 12) |
					(prefix << 14) |
					(prefix << 16) |
					(prefix << 18) |
					(prefix << 20));
		hevc_prefix_config(prefix, prefix);
	} else {
		WRITE_VREG(VDEC_AXI34_CONFIG_0,
						(stream_prefix << 14) | (0x00 << 8));
		WRITE_VREG(VDEC_AXI34_CONFIG_1,
						(prefix << 14) | (0x0c << 8) |
						(prefix <<  6) | (0x04 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_2,
						(prefix << 14) | (0x19 << 8) |
						(prefix <<  6) | (0x14 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_3,
						(prefix << 14) | (0x28 << 8) |
						(prefix <<  6) | (0x24 << 0));

		/*extif*/
		WRITE_VREG(VDEC_AXI34_CONFIG_4,
						(prefix << 14) | (0x2d << 8) |
						(prefix <<  6) | (0x2c << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_5,
						(prefix << 14) | (0x2f << 8) |
						(prefix <<  6) | (0x2e << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_6,
						(prefix << 14) | (0x31 << 8) |
						(prefix <<  6) | (0x30 << 0));
		WRITE_VREG(VDEC_AXI34_CONFIG_7,
						(prefix << 14) | (0x33 << 8) |
						(prefix <<  6) | (0x32 << 0));

		WRITE_VREG(HEVC_ASSIST_AXIADDR_PREFIX,
						(prefix << 0) |
						(prefix << 2) |
						(prefix << 6) |
						(prefix << 8) |
						(prefix << 10) |
						(stream_prefix << 12) |
						(stream_prefix << 14) |
						(prefix << 16) |
						(prefix << 18) |
						(prefix << 20) |
						(scatter_input_prefix << 24));
		WRITE_VREG(HEVC_MPRED_CTRL11,
						(prefix << 0) |
						(prefix << 2) |
						(prefix << 4));
		WRITE_VREG(HEVC_OW_AXIADDR_PREFIX,
						(prefix << 0) | //nv21
						(prefix << 4) |
						(prefix << 12) |
						(prefix << 16) |
						(prefix << 20));
		WRITE_VREG(HEVC_DBLK_PREFIX,
						(prefix << 0) |
						(prefix << 2) |
						(prefix << 4) |
						(prefix << 6) |
						(prefix << 8));
		WRITE_VREG(HEVCD_IPP_AXIADDR_PREFIX,
						(prefix << 0) |
						(prefix << 4) |
						(prefix << 8));
	}
}
EXPORT_SYMBOL(vdec_mmu_prefix_config);

void stream_prefix_config(u32 prefix, u32 target)
{
	if (!is_support_34bit_mode())
		return;

	prefix &= 0x3;
	stream_prefix_set((u64)prefix << 32);

	if (target == VDEC_INPUT_TARGET_VLD) {
		if (is_vdec_hevc_combine())
			SET_VREG_MASK(AXI_ADDR_34, (prefix << 0));
		else
			SET_VREG_MASK(VDEC_AXI34_CONFIG_0, (prefix << 14) | (0 << 8));
	} else if (target == VDEC_INPUT_TARGET_HEVC) {
		if (is_vdec_hevc_combine())
			SET_VREG_MASK(HEVC_ASSIST_AXIADDR_PREFIX, (prefix << 16) | (prefix << 18));
		else
			SET_VREG_MASK(HEVC_ASSIST_AXIADDR_PREFIX, (prefix << 12) | (prefix << 14));
	} else {
		pr_err("[%s]error, invalid target:%d\n", __func__, target);
	}
}
EXPORT_SYMBOL(stream_prefix_config);

#if 0
static int vdec_get_hw_type(int value)
{
	if (is_core_hevc_fmt(value))
		return CORE_MASK_HEVC;
	else if (is_core_vdec_fmt(value))
		return CORE_MASK_VDEC_1;
	else if (value == VFORMAT_H264_ENC ||
		value == VFORMAT_JPEG_ENC)
		return CORE_MASK_HCODEC;
	else
		return -1;
}
#endif

static void vdec_save_active_hw(struct vdec_s *vdec, unsigned long mask)
{
	if (mask & CORE_MASK_VDEC_1) {
		vdec_core->active_vdec = vdec;
	}

	if (mask & CORE_MASK_HEVC) {
		vdec_core->active_hevc = vdec;
	}

	if (mask & CORE_MASK_HEVC_BACK) {
		vdec_core->active_hevc_back = vdec;
	}

	if (mask & CORE_MASK_AVBCD_SOFT) {
		vdec_core->active_vdec = vdec;
	}
}

static void vdec_update_buff_status(void)
{
	struct vdec_core_s *core = vdec_core;
	struct vdec_s *vdec;

	core->stream_buff_flag = 0;
	list_for_each_entry(vdec, &core->connected_vdec_list, list) {
		struct vdec_input_s *input = &vdec->input;
		if (input_stream_based(input)) {
			if (!vdec->vbuf.ext_buf_addr)
				core->stream_buff_flag |= vdec->core_mask;
		}
		/* slave el pre_decode_level wp update */
		if ((is_support_no_parser()) && (vdec->slave)) {
			STBUF_WRITE(&vdec->slave->vbuf, set_wp,
				STBUF_READ(&vdec->vbuf, get_wp));
		}
	}
}

#if 0
void vdec_update_streambuff_status(void)
{
	struct vdec_core_s *core = vdec_core;
	struct vdec_s *vdec;

	/* check streaming prepare level threshold if not EOS */
	list_for_each_entry(vdec, &core->connected_vdec_list, list) {
		struct vdec_input_s *input = &vdec->input;
		if (input && input_stream_based(input) && !input->eos &&
			(vdec->need_more_data & VDEC_NEED_MORE_DATA)) {
			u32 rp, wp, level;

			rp = STBUF_READ(&vdec->vbuf, get_rp);
			wp = STBUF_READ(&vdec->vbuf, get_wp);
			if (wp < rp)
				level = input->size + wp - rp;
			else
				level = wp - rp;
			if ((level < input->prepare_level) &&
				(pts_get_rec_num(PTS_TYPE_VIDEO,
					vdec->input.total_rd_count) < 2)) {
				break;
			} else if (level > input->prepare_level) {
				vdec->need_more_data &= ~VDEC_NEED_MORE_DATA;
				if (debug & 8)
					pr_info("vdec_flush_streambuff_status up\n");
				vdec_up(vdec);
			}
			break;
		}
	}
}
EXPORT_SYMBOL(vdec_update_streambuff_status);
#endif

int vdec_status(struct vdec_s *vdec, struct vdec_info_statistic_s *vstat)
{
	if (vdec && vdec->dec_status &&
		((vdec->status == VDEC_STATUS_CONNECTED ||
		vdec->status == VDEC_STATUS_ACTIVE)))
		return vdec->dec_status(vdec, &vstat->vstatus);
	else if (vdec)
		vstat->vstatus.status = (is_support_format(vdec->format) ? 0 :
						DECODER_FATAL_ERROR_UNSUPPORT_FORMAT);

	return 0;
}
EXPORT_SYMBOL(vdec_status);

int vdec_set_trickmode(struct vdec_s *vdec, unsigned long trickmode)
{
	int r;

	if (!vdec)
		return -1;

	if (vdec->set_trickmode) {
		r = vdec->set_trickmode(vdec, trickmode);

		if ((r == 0) && (vdec->slave) && (vdec->slave->set_trickmode))
			r = vdec->slave->set_trickmode(vdec->slave,
				trickmode);
		return r;
	}

	return -1;
}
EXPORT_SYMBOL(vdec_set_trickmode);

void vdec_set_mmu_copy_flag(bool need_copy)
{
	vdec_core->decoder_mmu_copy_flag = need_copy;
}
EXPORT_SYMBOL(vdec_set_mmu_copy_flag);

int vdec_set_isreset(struct vdec_s *vdec, int isreset)
{
	vdec->is_reset = isreset;
	pr_debug("is_reset=%d\n", isreset);
	if (vdec->set_isreset)
		return vdec->set_isreset(vdec, isreset);
	return 0;
}
EXPORT_SYMBOL(vdec_set_isreset);

int vdec_set_dv_metawithel(struct vdec_s *vdec, int isdvmetawithel)
{
	vdec->dolby_meta_with_el = isdvmetawithel;
	pr_info("isdvmetawithel=%d\n", isdvmetawithel);
	return 0;
}
EXPORT_SYMBOL(vdec_set_dv_metawithel);

void vdec_set_no_powerdown(int flag)
{
	no_powerdown = flag;
	pr_info("no_powerdown=%d\n", no_powerdown);
	return;
}
EXPORT_SYMBOL(vdec_set_no_powerdown);

/*
error == 0, frame_count++
error == 1, error frame++
other, not statistic count info
*/
void  vdec_count_info(struct vdec_info *vs, unsigned int err,
	unsigned int offset)
{
	if (!vs)
		return;

	if (err == 1)
		vs->error_frame_count++;

	if (offset) {
		if (0 == vs->frame_count) {
			vs->offset = 0;
			vs->samp_cnt = 0;
		}
		vs->frame_data = offset > vs->total_data ?
			offset - vs->total_data : vs->total_data - offset;
		vs->total_data = offset;
		if (vs->samp_cnt < 96000 * 2) { /* 2s */
			if (0 == vs->samp_cnt)
				vs->offset = offset;
			vs->samp_cnt += vs->frame_dur;
		} else {
			if (offset > vs->offset)
				vs->bit_rate = (offset - vs->offset) / 2;
			vs->samp_cnt = 0;
		}
	}
	if (err == 0)
		vs->frame_count++;

	/* pr_info("size : %u, offset : %u, dur : %u, cnt : %u\n",
		vs->offset,offset,vs->frame_dur,vs->samp_cnt); */
	return;
}
EXPORT_SYMBOL(vdec_count_info);

/*
 * clk_config:
 *0:default
 *1:no gp0_pll;
 *2:always used gp0_pll;
 *>=10:fixed n M clk;
 *== 100 , 100M clks;
 */
unsigned int get_vdec_clk_config_settings(void)
{
	return clk_config;
}
void update_vdec_clk_config_settings(unsigned int config)
{
	clk_config = config;
}
EXPORT_SYMBOL(update_vdec_clk_config_settings);

struct device *get_codec_cma_device(void)
{
	return vdec_core->cma_dev;
}

int vdec_get_core_nr(void)
{
	return (int)atomic_read(&vdec_core->vdec_nr);
}
EXPORT_SYMBOL(vdec_get_core_nr);

bool vdec_has_single_mode(void)
{
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;

	flags = vdec_core_lock(core);

	list_for_each_entry(vdec, &core->connected_vdec_list, list) {
		if (vdec_single(vdec)) {
			vdec_core_unlock(core, flags);
			return true;
		}
	}
	vdec_core_unlock(core, flags);

	return false;
}
EXPORT_SYMBOL(vdec_has_single_mode);

#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
static const char * const vdec_device_name[] = {
	"amvdec_mpeg12",     "ammvdec_mpeg12",
	"amvdec_mpeg4",      "ammvdec_mpeg4",
	"amvdec_h264",       "ammvdec_h264",
	"amvdec_mjpeg",      "ammvdec_mjpeg",
	"amvdec_real",       "ammvdec_real",
	"amjpegdec",         "ammjpegdec",
	"amvdec_vc1",        "ammvdec_vc1",
	"amvdec_avs",        "ammvdec_avs",
	"amvdec_yuv",        "ammvdec_yuv",
	"amvdec_h264mvc",    "ammvdec_h264mvc",
	"amvdec_h264_4k2k",  "ammvdec_h264_4k2k",
	"amvdec_h265",       "ammvdec_h265",
	"amvenc_avc",        "amvenc_avc",
	"jpegenc",           "jpegenc",
	"amvdec_vp9",        "ammvdec_vp9",
	"amvdec_avs2",       "ammvdec_avs2",
	"amvdec_av1",        "ammvdec_av1",
	"amvdec_avs3",       "ammvdec_avs3",
	"amvdec_h266",       "ammvdec_h266",
	"amvdec_avbcd",      "ammvdec_avbcd",
};


#else

static const char * const vdec_device_name[] = {
	"amvdec_mpeg12",
	"amvdec_mpeg4",
	"amvdec_h264",
	"amvdec_mjpeg",
	"amvdec_real",
	"amjpegdec",
	"amvdec_vc1",
	"amvdec_avs",
	"amvdec_yuv",
	"amvdec_h264mvc",
	"amvdec_h264_4k2k",
	"amvdec_h265",
	"amvenc_avc",
	"jpegenc",
	"amvdec_vp9",
	"amvdec_avs2",
	"amvdec_av1",
	"amvdec_avs3",
	"amvdec_h266",
};

#endif

/*
 * Only support time sliced decoding for frame based input,
 * so legacy decoder can exist with time sliced decoder.
 */
static const char *get_dev_name(bool use_legacy_vdec, int format)
{
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	if (use_legacy_vdec && (debugflags & 0x8) == 0)
		return vdec_device_name[format * 2];
	else
		return vdec_device_name[format * 2 + 1];
#else
	return vdec_device_name[format];
#endif
}

#ifdef VDEC_DEBUG_SUPPORT
static u64 get_current_clk(void)
{
	/*struct timespec xtime = current_kernel_time();
	u64 usec = xtime.tv_sec * 1000000;
	usec += xtime.tv_nsec / 1000;
	*/
	u64 usec = sched_clock();
	return usec;
}

static void inc_profi_count(unsigned long mask, u32 *count)
{
	enum vdec_type_e type;

	for (type = VDEC_1; type < VDEC_MAX; type++) {
		if (mask & (1 << type))
			count[type]++;
	}
}

static void update_profi_clk_run(struct vdec_s *vdec,
	unsigned long mask, u64 clk)
{
	enum vdec_type_e type;

	for (type = VDEC_1; type < VDEC_MAX; type++) {
		if (mask & (1 << type)) {
			vdec->start_run_clk[type] = clk;
			if (vdec->profile_start_clk[type] == 0)
				vdec->profile_start_clk[type] = clk;
			vdec->total_clk[type] = clk
				- vdec->profile_start_clk[type];
			/*pr_info("set start_run_clk %ld\n",
			vdec->start_run_clk);*/

		}
	}
}

static void update_profi_clk_stop(struct vdec_s *vdec,
	unsigned long mask, u64 clk)
{
	enum vdec_type_e type;

	for (type = VDEC_1; type < VDEC_MAX; type++) {
		if (mask & (1 << type)) {
			if (vdec->start_run_clk[type] == 0)
				pr_info("error, start_run_clk[%d] not set\n", type);

			/*pr_info("update run_clk type %d, %ld, %ld, %ld\n",
				type,
				clk,
				vdec->start_run_clk[type],
				vdec->run_clk[type]);*/
			vdec->run_clk[type] +=
				(clk - vdec->start_run_clk[type]);
		}
	}
}

#endif

int vdec_set_decinfo(struct vdec_s *vdec, struct dec_sysinfo *p)
{
	if (access_ok(p, sizeof(struct dec_sysinfo))) {
		if (copy_from_user((void *)&vdec->sys_info_store, (void *)p,
			sizeof(struct dec_sysinfo)))
			return -EFAULT;
	} else {
		memcpy(&vdec->sys_info_store, p, sizeof(struct dec_sysinfo));
	}

	/* force switch to mult instance if supports this profile. */
	if ((vdec->type == VDEC_TYPE_SINGLE) &&
		!disable_switch_single_to_mult) {
		const char *str = NULL;
		char fmt[16] = {0};

		str = strchr(get_dev_name(false, vdec->format), '_');
		if (!str)
			return -1;

		sprintf(fmt, "m%s", ++str);
		if (is_support_profile(fmt) &&
			vdec->sys_info->format != VIDEO_DEC_FORMAT_H263 &&
			vdec->format != VFORMAT_AV1)
			vdec->type = VDEC_TYPE_STREAM_PARSER;
	}

	return 0;
}
EXPORT_SYMBOL(vdec_set_decinfo);

/* construct vdec structure */
struct vdec_s *vdec_create(struct stream_port_s *port,
			struct vdec_s *master, int inst_id)
{
	struct vdec_s *vdec;
	int type = VDEC_TYPE_SINGLE;
	int id;
	if (is_mult_inc(port->type))
		type = (port->type & PORT_TYPE_FRAME) ?
			VDEC_TYPE_FRAME_BLOCK :
			VDEC_TYPE_STREAM_PARSER;

	id = ida_simple_get(&vdec_core->ida,
			0, MAX_INSTANCE_MUN, GFP_KERNEL);
	if (id < 0) {
		pr_info("vdec_create request id failed!ret =%d\n", id);
		return NULL;
	}
	vdec = vzalloc(sizeof(struct vdec_s));

	/* TBD */
	if (vdec) {
		vdec->magic = 0x43454456;
		vdec->id = -1;
		vdec->type = type;
		vdec->port = port;
		vdec->sys_info = &vdec->sys_info_store;

		INIT_LIST_HEAD(&vdec->list);

		init_waitqueue_head(&vdec->idle_wait);

		atomic_inc(&vdec_core->vdec_nr);
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
		if (port->vformat != VFORMAT_AVBCD)
			v4lvideo_dec_count_increase();
#endif
		vdec->id = id;
		vdec->video_id = 0xffffffff;
		if (-1 != inst_id)
			vdec->resman_ssid = inst_id;
		vdec->sync_id = 0;
		vdec_input_init(&vdec->input, vdec);
		vdec->input.vdec_up = vdec_up;
		if (master) {
			vdec->master = master;
			master->slave = vdec;
			master->sched = 1;
		}
		if (enable_mvdec_info) {
			vdec->mvfrm = (struct vdec_frames_s *)
				vzalloc(sizeof(struct vdec_frames_s));
			if (!vdec->mvfrm)
				pr_err("vzalloc: vdec_frames_s failed\n");
		}
		vdec->mediasync_vfm_dev_id = 0;
	}
	spin_lock_init(&vdec->power_lock);

	pr_info("vdec_create instance %p, total %d, PM: %s\n", vdec,
		atomic_read(&vdec_core->vdec_nr),
		get_pm_name(vdec_core->pm->pm_type));

	//trace_vdec_create(vdec); /*DEBUG_TMP*/

	return vdec;
}
EXPORT_SYMBOL(vdec_create);

int vdec_set_format(struct vdec_s *vdec, int format)
{
	vdec->format = format;
	vdec->port_flag |= PORT_FLAG_VFORMAT;

	if (vdec->slave) {
		vdec->slave->format = format;
		vdec->slave->port_flag |= PORT_FLAG_VFORMAT;
	}

	//trace_vdec_set_format(vdec, format);/*DEBUG_TMP*/

	return 0;
}
EXPORT_SYMBOL(vdec_set_format);

int vdec_set_pts(struct vdec_s *vdec, u32 pts)
{
	vdec->pts = pts;
	vdec->pts64 = div64_u64((u64)pts * 100, 9);
	vdec->pts_valid = true;
	//trace_vdec_set_pts(vdec, (u64)pts);/*DEBUG_TMP*/
	return 0;
}
EXPORT_SYMBOL(vdec_set_pts);

void vdec_set_timestamp(struct vdec_s *vdec, u64 timestamp)
{
	vdec->timestamp = timestamp;
	vdec->timestamp_valid = true;
}
EXPORT_SYMBOL(vdec_set_timestamp);

static void vdec_core_set_sched_priority_flag(void)
{
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;
	int inst_cnt = 0;
	int priority_cnt = 0;

	flags = vdec_core_lock(vdec_core);
	list_for_each_entry(vdec,
		&core->connected_vdec_list, list) {
		inst_cnt++;
		if (vdec->sched_priority) {
			priority_cnt++;
			if (vdec_core->max_priority < vdec->sched_priority)
				vdec_core->max_priority = vdec->sched_priority;
		}
	}

	if (inst_cnt == (inst_cnt - priority_cnt)) {
		vdec_core->enable_sched_priority = false;
		vdec_core->max_priority = 0;
	} else {
		vdec_core->enable_sched_priority = true;
	}
	vdec_core_unlock(vdec_core, flags);

	if (debug & 0x8)
		pr_info("%s: set enable_sched_priority is %d\n",
			__func__, vdec_core->enable_sched_priority);
}

void vdec_set_sched_priority(int vdec_id, char priority)
{
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;

	if (debug & VDEC_DBG_DISABLE_PRIORITY)
		return ;

	if (list_empty(&core->connected_vdec_list)) {
		pr_info("%s:no vdec\n", __func__);
		return;
	} else {
		flags = vdec_core_lock(vdec_core);
		list_for_each_entry(vdec,
			&core->connected_vdec_list, list) {
			if ((vdec->id == vdec_id) && (priority >= 0)
				&& (priority <= MAX_PRIORITY)) {
				vdec->sched_priority = priority;
				pr_info("%s: set vdec id %d priority is %d\n",
					__func__, vdec->id, priority);
			}
		}
		vdec_core_unlock(vdec_core, flags);
		vdec_core_set_sched_priority_flag();
	}
}
EXPORT_SYMBOL(vdec_set_sched_priority);

void vdec_set_metadata(struct vdec_s *vdec, ulong meta_ptr)
{
	char *tmp_buf = NULL;
	u32 size = 0;

	if (!meta_ptr)
		return;

	tmp_buf = aml_media_mem_alloc(VDEC_META_DATA_MAX_SIZE + SIGNAL_TYPE_DATA_SIZE + 4, GFP_KERNEL);
	if (!tmp_buf) {
		pr_err("%s:aml_media_mem_alloc 4096+4 fail\n", __func__);
		return;
	}
	memcpy(tmp_buf, (void *)meta_ptr, VDEC_META_DATA_MAX_SIZE + SIGNAL_TYPE_DATA_SIZE + 4);

	size = tmp_buf[0] + (tmp_buf[1] << 8) +
		(tmp_buf[2] << 16) + (tmp_buf[3] << 24);

	if ((size > 0) && (size <= VDEC_META_DATA_MAX_SIZE)) {
		memcpy(vdec->hdr10p_data_buf, tmp_buf + 4, size);
		vdec->hdr10p_data_size = size;
		vdec->hdr10p_data_valid = true;
	}

	if (tmp_buf[VDEC_META_DATA_MAX_SIZE + 4] != 0 ||
		tmp_buf[VDEC_META_DATA_MAX_SIZE + 4 + 1] != 0 ||
		tmp_buf[VDEC_META_DATA_MAX_SIZE + 4 + 2] != 0 ||
		tmp_buf[VDEC_META_DATA_MAX_SIZE + 4 + 3] != 0) {
		memcpy(vdec->signal_type_data_buf,
			tmp_buf + VDEC_META_DATA_MAX_SIZE + 4, SIGNAL_TYPE_DATA_SIZE);
		if (debug & VDEC_DBG_DETAIL_INFO)
			pr_info("%s [0]%x, [1]%x, [2]%x, [3]%x\n", __func__,
			vdec->signal_type_data_buf[0],
			vdec->signal_type_data_buf[1],
			vdec->signal_type_data_buf[2],
			vdec->signal_type_data_buf[3]);
		vdec->signal_type_data_valid = true;
	}

	kvfree(tmp_buf);
}
EXPORT_SYMBOL(vdec_set_metadata);

void vdec_set_input_underrun(struct vdec_s *vdec, bool set)
{
	vdec->input_underrun = set;
}
EXPORT_SYMBOL(vdec_set_input_underrun);

int vdec_set_pts64(struct vdec_s *vdec, u64 pts64)
{
	vdec->pts64 = pts64;
	vdec->pts = (u32)div64_u64(pts64 * 9, 100);
	vdec->pts_valid = true;

	//trace_vdec_set_pts64(vdec, pts64);/*DEBUG_TMP*/
	return 0;
}
EXPORT_SYMBOL(vdec_set_pts64);

int vdec_get_status(struct vdec_s *vdec)
{
	return vdec->status;
}
EXPORT_SYMBOL(vdec_get_status);

int vdec_get_frame_num(struct vdec_s *vdec)
{
	return vdec->input.have_frame_num;
}
EXPORT_SYMBOL(vdec_get_frame_num);

void vdec_set_status(struct vdec_s *vdec, int status)
{
	//trace_vdec_set_status(vdec, status);/*DEBUG_TMP*/
	vdec->status = status;
}
EXPORT_SYMBOL(vdec_set_status);

void vdec_set_next_status(struct vdec_s *vdec, int status)
{
	//trace_vdec_set_next_status(vdec, status);/*DEBUG_TMP*/
	vdec->next_status = status;
}
EXPORT_SYMBOL(vdec_set_next_status);

int vdec_set_video_path(struct vdec_s *vdec, int video_path)
{
	vdec->frame_base_video_path = video_path;
	return 0;
}
EXPORT_SYMBOL(vdec_set_video_path);

int vdec_set_receive_id(struct vdec_s *vdec, int receive_id)
{
	vdec->vf_receiver_inst = receive_id;
	return 0;
}
EXPORT_SYMBOL(vdec_set_receive_id);


int vdec_set_medaisync_vfm_dev_id(struct vdec_s *vdec, int medaisync_vfm_dev_id)
{
	vdec->mediasync_vfm_dev_id = medaisync_vfm_dev_id;
	return 0;
}
EXPORT_SYMBOL(vdec_set_medaisync_vfm_dev_id);


/* add frame data to input chain */
int vdec_write_vframe(struct vdec_s *vdec, const char *buf,
			size_t count, chunk_free free, void* priv, char *head_metadata)
{
	return vdec_input_add_frame(&vdec->input, buf, count, free, priv, head_metadata);
}
EXPORT_SYMBOL(vdec_write_vframe);

int vdec_write_vframe_with_dma(struct vdec_s *vdec,
	ulong addr, size_t count, u32 handle, chunk_free free, void* priv, char *head_metadata)
{
	return vdec_input_add_frame_with_dma(&vdec->input,
		addr, count, handle, free, priv, head_metadata);
}
EXPORT_SYMBOL(vdec_write_vframe_with_dma);

/* add a work queue thread for vdec*/
void vdec_schedule_work(struct work_struct *work)
{
	if (vdec_core->vdec_core_wq)
		queue_work(vdec_core->vdec_core_wq, work);
	else
		schedule_work(work);
}
EXPORT_SYMBOL(vdec_schedule_work);

static struct vdec_s *vdec_get_associate(struct vdec_s *vdec)
{
	if (vdec->master)
		return vdec->master;
	else if (vdec->slave)
		return vdec->slave;
	return NULL;
}

static void vdec_sync_input_read(struct vdec_s *vdec)
{
	if (!vdec_stream_based(vdec))
		return;

	if (vdec_dual(vdec)) {
		u32 me, other;
		if (vdec->input.target == VDEC_INPUT_TARGET_VLD) {
			me = READ_VREG(VLD_MEM_VIFIFO_WRAP_COUNT);
			other =
				vdec_get_associate(vdec)->input.stream_cookie;
			if (me > other)
				return;
			else if (me == other) {
				me = READ_VREG(VLD_MEM_VIFIFO_RP);
				other =
				vdec_get_associate(vdec)->input.swap_rp;
				if (me > other) {
					STBUF_WRITE(&vdec->vbuf, set_rp,
						vdec_get_associate(vdec)->input.swap_rp);
					return;
				}
			}

			STBUF_WRITE(&vdec->vbuf, set_rp,
				READ_VREG(VLD_MEM_VIFIFO_RP));
		} else if (vdec->input.target == VDEC_INPUT_TARGET_HEVC) {
			me = READ_VREG(HEVC_SHIFT_BYTE_COUNT);
			if (((me & 0x80000000) == 0) &&
				(vdec->input.streaming_rp & 0x80000000))
				me += 1ULL << 32;
			other = vdec_get_associate(vdec)->input.streaming_rp;
			if (me > other) {
				STBUF_WRITE(&vdec->vbuf, set_rp,
					vdec_get_associate(vdec)->input.swap_rp);
				return;
			}

			STBUF_WRITE(&vdec->vbuf, set_rp,
				READ_VREG(HEVC_STREAM_RD_PTR));
		}
	} else if (vdec->input.target == VDEC_INPUT_TARGET_VLD) {
		if (vdec->is_scatter_input_mode) {
			scatter_input_set_shift_byte(vdec->scatter_input_ctx, READ_VREG(VDEC_SHIFT_COUNT));
		} else {
			STBUF_WRITE(&vdec->vbuf, set_rp, READ_VREG(VLD_MEM_VIFIFO_RP));
		}
	} else if (vdec->input.target == VDEC_INPUT_TARGET_HEVC) {
		if (vdec->is_scatter_input_mode) {
			scatter_input_set_shift_byte(vdec->scatter_input_ctx, READ_VREG(HEVC_SHIFT_BYTE_COUNT));
		} else {
			STBUF_WRITE(&vdec->vbuf, set_rp, READ_VREG(HEVC_STREAM_RD_PTR));
		}
	}
}

static void vdec_sync_input_write(struct vdec_s *vdec)
{
	if (!vdec_stream_based(vdec))
		return;

	if (vdec->input.target == VDEC_INPUT_TARGET_VLD) {
		if (is_support_no_parser()) {
			if (!vdec->master) {
				if (vdec->is_scatter_input_mode) {
					uint32_t wp = scatter_input_get_wp(vdec->scatter_input_ctx);
					if (vdec->vbuf.no_parser) {
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					}
					SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
					SCATTER_SET_WP(HEVC_SCATTER_CONTROL, wp);
				} else {
					WRITE_VREG(VLD_MEM_VIFIFO_WP, STBUF_READ(&vdec->vbuf, get_wp));
				}
			} else {
				if (vdec->is_scatter_input_mode) {
					uint32_t wp = scatter_input_get_wp(vdec->scatter_input_ctx);
					if (vdec->vbuf.no_parser) {
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					}
					SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
					SCATTER_SET_WP(HEVC_SCATTER_CONTROL, wp);
				} else {
					STBUF_WRITE(&vdec->vbuf, set_wp, STBUF_READ(&vdec->master->vbuf, get_wp));
				}
			}
		} else {
			WRITE_VREG(VLD_MEM_VIFIFO_WP,
				STBUF_READ(&vdec->vbuf, get_wp));
		}
	} else if (vdec->input.target == VDEC_INPUT_TARGET_HEVC) {
		if (is_support_no_parser()) {
				if (!vdec->master) {
					if (vdec->is_scatter_input_mode) {
					uint32_t wp = scatter_input_get_wp(vdec->scatter_input_ctx);
					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
					SCATTER_SET_WP(HEVC_SCATTER_CONTROL, wp);
				} else{
					WRITE_VREG(HEVC_STREAM_WR_PTR, STBUF_READ(&vdec->vbuf, get_wp));
				}
			} else {
				STBUF_WRITE(&vdec->vbuf, set_wp,
					STBUF_READ(&vdec->master->vbuf, get_wp));
			}
		} else {
			if (vdec->is_scatter_input_mode) {
				uint32_t wp = scatter_input_get_wp(vdec->scatter_input_ctx);
				if (vdec->vbuf.no_parser)
					SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
				SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
				SCATTER_SET_WP(HEVC_SCATTER_CONTROL, wp);
			} else {
				WRITE_VREG(HEVC_STREAM_WR_PTR, STBUF_READ(&vdec->vbuf, get_wp));
			}
		}
	}
}

void vdec_stream_skip_data(struct vdec_s *vdec, int skip_size)
{
	u32 rp_set;
	struct vdec_input_s *input = &vdec->input;
	dos_addr_t rp = 0, wp = 0, level;

	rp = STBUF_READ(&vdec->vbuf, get_rp);
	wp = STBUF_READ(&vdec->vbuf, get_wp);

	if (wp > rp)
		level = wp - rp;
	else
		level = wp + vdec->input.size - rp ;

	if (level <= skip_size) {
		pr_err("skip size is error, buffer level = 0x%lx, skip size = 0x%x\n", level, skip_size);
		return;
	}

	if (wp >= rp) {
		rp_set = rp + skip_size;
	}
	else if ((rp + skip_size) < (input->start + input->size)) {
		rp_set = rp + skip_size;
	} else {
		rp_set = rp + skip_size - input->size;
		input->stream_cookie++;
	}

	if (vdec->format == VFORMAT_H264)
		SET_VREG_MASK(POWER_CTL_VLD,
			(1 << 9));

	WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

	/* restore read side */
	WRITE_VREG(VLD_MEM_SWAP_ADDR,
		input->swap_page_phys);
	WRITE_VREG(VLD_MEM_SWAP_CTL, 1);

	while (READ_VREG(VLD_MEM_SWAP_CTL) & (1<<7))
		;
	WRITE_VREG(VLD_MEM_SWAP_CTL, 0);

	WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
		rp_set);
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);
	STBUF_WRITE(&vdec->vbuf, set_rp,
		rp_set);
	WRITE_VREG(VLD_MEM_SWAP_ADDR,
		input->swap_page_phys);
	WRITE_VREG(VLD_MEM_SWAP_CTL, 3);
	while (READ_VREG(VLD_MEM_SWAP_CTL) & (1<<7))
		;
	WRITE_VREG(VLD_MEM_SWAP_CTL, 0);
}
EXPORT_SYMBOL(vdec_stream_skip_data);

bool check_dec_res_available(struct vdec_s *vdec, int i_size, int w, int h)
{
	unsigned int format = vdec->format;
	unsigned int priority = vdec->sched_priority;
	int has_higher_priority = 0;
	struct vdec_core_s *core = vdec_core;
	struct vdec_s *tmp = vdec;
	unsigned long flags;

	mutex_lock(&vdec_mutex);
	flags = vdec_core_lock(core);
	list_for_each_entry(tmp, &core->connected_vdec_list, list) {
		if (tmp->sched_priority < priority) {
			has_higher_priority = 1;
			break;
		}
	}
	vdec_core_unlock(core, flags);
	mutex_unlock(&vdec_mutex);
	if (has_higher_priority == 0)
		return true;

	if (((format == VFORMAT_JPEG) && (w * h >= RESOLUTION_8K)) ||
		(i_size >= iframe_size_threshold)) {
		return false;
	}

	return true;
}
EXPORT_SYMBOL(check_dec_res_available);

/*
 *get next frame from input chain
 */
/*
 *THE VLD_FIFO is 512 bytes and Video buffer level
 * empty interrupt is set to 0x80 bytes threshold
 */
#define VLD_PADDING_SIZE 1024
#define HEVC_PADDING_SIZE (1024*16)
int vdec_prepare_input(struct vdec_s *vdec, struct vframe_chunk_s **p)
{
	struct vdec_input_s *input = &vdec->input;
	struct vframe_chunk_s *chunk = NULL;
	struct vframe_block_list_s *block = NULL;
	int dummy;

	/* full reset to HW input */
	if (input->target == VDEC_INPUT_TARGET_VLD) {
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

		/* reset VLD fifo for all vdec */
		WRITE_VREG(DOS_SW_RESET0, (1<<5) | (1<<4) | (1<<3));
		WRITE_VREG(DOS_SW_RESET0, 0);
		if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_SC2)
			dummy = READ_RESET_REG(RESET0_REGISTER);

		if (vdec->is_scatter_input_mode) {
			//reset HEVC core to verify swap function in vdec core
			WRITE_VREG(DOS_SW_RESET3,
				(1<<3)|(1<<4)|(1<<5)| // parser | parser_state | x
				(1<<6)|(1<<7)|(1<<8)|(1<<9)| // x | x | dblk | x
				(1<<10)|(1<<11)|(1<<12)|(1<<14)| // x | vcpu | x | iqit
				(1<<15)|(1<<17)|(1<<18)| // ipp / qdct / mpred
				(1<<19)  // ow
			);
			WRITE_VREG(DOS_SW_RESET3, 0);
			// the follow function used in pxp, and pxp test pass
			//hevc_mcr_sao_global_hw_init(pic_width, pic_height, 0);
		}
		WRITE_VREG(POWER_CTL_VLD, 1 << 4);
	} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
#if 0
		/*move to driver*/
		if (input_frame_based(input))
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
		WRITE_VREG(DOS_SW_RESET3,
			(1<<3)|(1<<4)|(1<<8)|(1<<11)|(1<<12)|(1<<14)|(1<<15)|
			(1<<17)|(1<<18)|(1<<19));
		WRITE_VREG(DOS_SW_RESET3, 0);
#endif
	}

	//hw_axi_monitor_config();

	if (vdec->is_scatter_input_mode) {
		scatter_input_set_prefix(vdec->scatter_input_ctx);
		scatter_input_prefix_set(scatter_input_get_prefix(vdec->scatter_input_ctx));
		//SET_VREG_MASK(HEVC_PARSER_INT_STATUS, 1 << 8); //disable map empty
	} else {
		scatter_input_prefix_set(0);
	}
	if (is_support_scatter_input())
		scatter_input_set_enable(vdec->is_scatter_input_mode);

	/*
	 *setup HW decoder input buffer (VLD context)
	 * based on input->type and input->target
	 */
	if (input_frame_based(input)) {
		chunk = vdec_input_next_chunk(&vdec->input);

		if (chunk == NULL) {
			*p = NULL;
			return -1;
		}

		block = chunk->block;

		if (vdec->is_scatter_input_mode) {
			stream_prefix_config(0, input->target);
		} else {
			stream_prefix_config(PREFIX_ADDR(block->start) , input->target);
		}

		if (input->target == VDEC_INPUT_TARGET_VLD) {
			if (vdec->is_scatter_input_mode) {

				struct scatter_map_update_params param = {0};
				param.pack = chunk->scatter_input_data_package;
				param.offset = 0;
				vdec->scatter_input_ctx->map_ops->scatter_input_write_data_to_device(vdec->scatter_input_ctx, &param);
				WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);
				WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
				SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);


				scatter_input_add_hw_padding_if_need(vdec->scatter_input_ctx);
				SCATTER_SET_WP(HEVC_SCATTER_CONTROL, chunk->scatter_input_data_package->map_item_count);
				SET_VREG_MASK(HEVC_PARSER_INT_STATUS, 1 << 8); //disable map empty

				WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 3);
				WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, (0x1 << 16) | (1<<10));
			} else {
				WRITE_VREG(VLD_MEM_VIFIFO_START_PTR, block->start);
				WRITE_VREG(VLD_MEM_VIFIFO_END_PTR, block->start +
						block->size - 8);
				WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
						round_down(block->start + chunk->offset,
							VDEC_FIFO_ALIGN));

				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

				/* set to manual mode */
				WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
				WRITE_VREG(VLD_MEM_VIFIFO_RP,
						round_down(block->start + chunk->offset,
							VDEC_FIFO_ALIGN));
				dummy = chunk->offset + chunk->size +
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

		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
			/* set endian */
			SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
			if (vdec->is_scatter_input_mode) {
				struct scatter_map_update_params param = {0};
				param.pack = chunk->scatter_input_data_package;
				param.offset = 0;
				vdec->scatter_input_ctx->map_ops->scatter_input_write_data_to_device(vdec->scatter_input_ctx, &param);
				WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);
				WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				scatter_input_add_hw_padding_if_need(vdec->scatter_input_ctx);
				SCATTER_SET_WP(HEVC_SCATTER_CONTROL, chunk->scatter_input_data_package->map_item_count);
				SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
				SET_VREG_MASK(HEVC_PARSER_INT_STATUS, 1 << 8); //disable map empty
			} else {
				WRITE_VREG(HEVC_STREAM_START_ADDR, block->start);
				WRITE_VREG(HEVC_STREAM_END_ADDR, block->start +
						block->size);
				WRITE_VREG(HEVC_STREAM_RD_PTR, block->start +
						chunk->offset);
				dummy = chunk->offset + chunk->size +
						HEVC_PADDING_SIZE;
				if (dummy >= block->size)
					dummy -= block->size;
				WRITE_VREG(HEVC_STREAM_WR_PTR,
					round_down(block->start + dummy,
						VDEC_FIFO_ALIGN));
			}

		}
#ifdef DEBUG_PORT
		if (is_es_dump_enabled(vdec->id)) {
			if (vdec->is_scatter_input_mode) {
				scatter_input_frame_mode_dump_data(vdec->scatter_input_ctx,
					chunk->scatter_input_data_package, get_play_cnt());
			} else {
				if (input->last_wp != (block->start + chunk->offset)) {
					char *size_addr = vzalloc(64);
					if (size_addr) {
						snprintf(size_addr, 64, "%d\n", chunk->size);
						vdec_dbg_virt_write(size_addr, strlen(size_addr), vdec->id,
							"%d_%d_%d.sz", vdec->id, vdec->format, get_play_cnt());
						vfree(size_addr);
						size_addr = NULL;
					}
					vdec_dbg_phys_write((block->start + chunk->offset),
						chunk->size, vdec->id, "%d_%d_%d_dump.es",
						vdec->id, vdec->format, get_play_cnt());
				}
			}
		}
		if (vdec->is_scatter_input_mode) {
			scatter_input_set_last_dump_wp(vdec->scatter_input_ctx,
				chunk->scatter_input_data_package->map_idx);
		} else {
			input->last_wp = block->start + chunk->offset;
		}

#endif
		*p = chunk;
		return chunk->size;

	} else {
		/* stream based */
		dos_addr_t rp = 0, wp = 0, first_set_rp = 0;
		int fifo_len = 0, size;
		bool swap_valid = input->swap_valid;
		dos_addr_t swap_page_phys = input->swap_page_phys;
		__u64 shift_byte = 0;

		if (vdec->is_scatter_input_mode) {
			stream_prefix_config(0, input->target);
		} else {
			stream_prefix_config(PREFIX_ADDR(input->start) , input->target);
		}

		if (vdec_dual(vdec) &&
			((vdec->flag & VDEC_FLAG_SELF_INPUT_CONTEXT) == 0)) {
			/* keep using previous input context */
			struct vdec_s *master = (vdec->slave) ?
				vdec : vdec->master;
		    if (master->input.last_swap_slave) {
				swap_valid = master->slave->input.swap_valid;
				swap_page_phys =
					master->slave->input.swap_page_phys;
			} else {
				swap_valid = master->input.swap_valid;
				swap_page_phys = master->input.swap_page_phys;
			}
		}

		if (swap_valid) {
			if (input->target == VDEC_INPUT_TARGET_VLD) {
				if (vdec->is_scatter_input_mode) {
					if (vdec->format == VFORMAT_H264)
						SET_VREG_MASK(POWER_CTL_VLD,
							(1 << 9));

					SET_VREG_MASK(HEVC_STREAM_CONTROL, 1);
					CLEAR_VREG_MASK(HEVC_SCATTER_MANUAL_CONTROL, 1 << 31);

					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

					/* restore read side */
					WRITE_VREG(VLD_MEM_SWAP_ADDR,
						swap_page_phys);
					WRITE_VREG(VLD_MEM_SWAP_CTL, 1);

					dos_wait_status(VLD_MEM_SWAP_CTL, (1<<7), 0);
					WRITE_VREG(VLD_MEM_SWAP_CTL, 0);

					SET_VREG_MASK(HEVC_SCATTER_MANUAL_CONTROL, 1 << 31);

					/* restore wrap count */
					WRITE_VREG(VLD_MEM_VIFIFO_WRAP_COUNT,
						input->stream_cookie);

					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, (0x1 << 16) | (1<<10));
					fifo_len = READ_VREG(HEVC_SCATTER_MAP_FIFO_LEVEL) & 0x3fff;

					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28);
					/* sync with front end */
					vdec_sync_input_read(vdec);
					vdec_sync_input_write(vdec);
					shift_byte = scatter_input_get_shift_byte(vdec->scatter_input_ctx);
					wp = scatter_input_get_wp(vdec->scatter_input_ctx);
				} else {
					if (vdec->format == VFORMAT_H264)
					SET_VREG_MASK(POWER_CTL_VLD,
						(1 << 9));

					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

					/* restore read side */
					WRITE_VREG(VLD_MEM_SWAP_ADDR,
						swap_page_phys);
					WRITE_VREG(VLD_MEM_SWAP_CTL, 1);

					dos_wait_status(VLD_MEM_SWAP_CTL, (1<<7), 0);
					WRITE_VREG(VLD_MEM_SWAP_CTL, 0);

					/* restore wrap count */
					WRITE_VREG(VLD_MEM_VIFIFO_WRAP_COUNT,
						input->stream_cookie);

					rp = READ_VREG(VLD_MEM_VIFIFO_RP);
					fifo_len = READ_VREG(VLD_MEM_VIFIFO_LEVEL);

					/* enable */
					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL,
						(0x11 << 16) | (1<<10));

					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(VLD_MEM_VIFIFO_CONTROL,
							7 << 3);

					/* sync with front end */
					vdec_sync_input_read(vdec);
					vdec_sync_input_write(vdec);

					wp = READ_VREG(VLD_MEM_VIFIFO_WP);
				}
			} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
					SET_VREG_MASK(HEVC_STREAM_CONTROL, 1);
					if (vdec->is_scatter_input_mode) {
						CLEAR_VREG_MASK(HEVC_SCATTER_MANUAL_CONTROL, 1 << 31);
					}
					/* restore read side */
					WRITE_VREG(HEVC_STREAM_SWAP_ADDR,
						swap_page_phys);
					WRITE_VREG(HEVC_STREAM_SWAP_CTRL, 1);

					/* swap busy ands wap wrrsp*/
					dos_wait_status(HEVC_STREAM_SWAP_CTRL, ((1<<7) | (0xff << 24)), 0);
					WRITE_VREG(HEVC_STREAM_SWAP_CTRL, 0);
					if (vdec->is_scatter_input_mode) {
						SET_VREG_MASK(HEVC_SCATTER_MANUAL_CONTROL, 1 << 31);
					}
					/* restore stream offset */
					WRITE_VREG(HEVC_SHIFT_BYTE_COUNT,
						input->stream_cookie);

					rp = READ_VREG(HEVC_STREAM_RD_PTR);
					fifo_len = (READ_VREG(HEVC_STREAM_FIFO_CTL)
							>> 16) & 0x7f;


					/* enable */
					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					if (vdec->is_scatter_input_mode)
						SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian

					/* sync with front end */
					vdec_sync_input_read(vdec);
					vdec_sync_input_write(vdec);
					if (vdec->is_scatter_input_mode) {
						shift_byte = scatter_input_get_shift_byte(vdec->scatter_input_ctx);
						wp = scatter_input_get_wp(vdec->scatter_input_ctx);
					} else {
						wp = READ_VREG(HEVC_STREAM_WR_PTR);
					}
					/*pr_info("vdec: restore context\r\n");*/
				}

		} else {
			if (vdec->vbuf.ext_buf_addr)
				first_set_rp = STBUF_READ(&vdec->vbuf, get_rp);
			else {
				if (vdec->discard_start_data_flag)
					first_set_rp = STBUF_READ(&vdec->vbuf, get_rp);
				else
					first_set_rp = input->start;
			}
			if (input->target == VDEC_INPUT_TARGET_VLD) {
				if (vdec->is_scatter_input_mode) {
					u32 scatter_wp = 0;
					WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
					WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);

					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

					scatter_wp = scatter_input_get_wp(vdec->scatter_input_ctx);
					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, (0x1 << 16) | (1<<10));

					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
					SCATTER_SET_WP(HEVC_SCATTER_CONTROL, scatter_wp);
					WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
					WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
					fifo_len = READ_VREG(HEVC_SCATTER_MAP_FIFO_LEVEL) & 0x3fff;
					shift_byte = scatter_input_get_shift_byte(vdec->scatter_input_ctx);
					wp = scatter_input_get_wp(vdec->scatter_input_ctx);
				} else {
					WRITE_VREG(VLD_MEM_VIFIFO_START_PTR,
					input->start);
					WRITE_VREG(VLD_MEM_VIFIFO_END_PTR,
						input->start + input->size - 8);
					WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
						first_set_rp);

					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

					/* set to manual mode */
					WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
					WRITE_VREG(VLD_MEM_VIFIFO_RP, first_set_rp);
					WRITE_VREG(VLD_MEM_VIFIFO_WP,
						STBUF_READ(&vdec->vbuf, get_wp));
					rp = READ_VREG(VLD_MEM_VIFIFO_RP);

					/* enable */
					WRITE_VREG(VLD_MEM_VIFIFO_CONTROL,
						(0x11 << 16) | (1<<10));
					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(VLD_MEM_VIFIFO_CONTROL,
							7 << 3);

					wp = READ_VREG(VLD_MEM_VIFIFO_WP);
				}
			} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
				if (vdec->is_scatter_input_mode) {
					WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
					WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);
					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
					SCATTER_SET_WP(HEVC_SCATTER_CONTROL,scatter_input_get_wp(vdec->scatter_input_ctx));
					WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
					WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
					fifo_len = READ_VREG(HEVC_SCATTER_MAP_FIFO_LEVEL) & 0x3fff;
					shift_byte = scatter_input_get_shift_byte(vdec->scatter_input_ctx);
					wp = scatter_input_get_wp(vdec->scatter_input_ctx);
				} else {
					WRITE_VREG(HEVC_STREAM_START_ADDR, input->start);
					WRITE_VREG(HEVC_STREAM_END_ADDR, input->start + input->size);
					WRITE_VREG(HEVC_STREAM_RD_PTR, first_set_rp);
					WRITE_VREG(HEVC_STREAM_WR_PTR, STBUF_READ(&vdec->vbuf, get_wp));
					rp = READ_VREG(HEVC_STREAM_RD_PTR);
					wp = READ_VREG(HEVC_STREAM_WR_PTR);
					fifo_len = (READ_VREG(HEVC_STREAM_FIFO_CTL) >> 16) & 0x7f;
					if (vdec->vbuf.no_parser)
						SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
					/* enable */
				}
			}
		}
		*p = NULL;
		if (vdec->is_scatter_input_mode) {
			size = scatter_input_get_data_level(vdec->scatter_input_ctx,
				SCATTER_GET_WP(HEVC_SCATTER_CONTROL), shift_byte);
			if (size < 0) {
				size = 0;
				pr_info("%s error size: 0 HEVC_SCATTER_CONTROL:0x%x\n",
					__func__, READ_VREG(HEVC_SCATTER_CONTROL));
			}
		} else {
			if (wp >= rp)
				size = wp - rp + fifo_len;
			else
				size = wp + input->size - rp + fifo_len;
			if (size < 0) {
				pr_info("%s error: input->size %x wp %lx rp %lx fifo_len %x => size %x\r\n",
					__func__, input->size, wp, rp, fifo_len, size);
				size = 0;
			}
		}
#ifdef DEBUG_PORT
		if (is_es_dump_enabled(vdec->id)) {
			if (vdec->is_scatter_input_mode) {
				scatter_input_stream_mode_dump_data(vdec->scatter_input_ctx, wp, get_play_cnt());
			} else {
				if (wp >= input->last_wp) {
				vdec_dbg_phys_write(input->last_wp,
					wp - input->last_wp, vdec->id,
					"%d_%d_%d_dump.es", vdec->id, vdec->format, get_play_cnt());
				} else {
					vdec_dbg_phys_write(input->last_wp,
						(vdec->vbuf.buf_start + vdec->vbuf.buf_size - input->last_wp), vdec->id,
						"%d_%d_%d_dump.es", vdec->id, vdec->format, get_play_cnt());

					vdec_dbg_phys_write(vdec->vbuf.buf_start,
						wp - vdec->vbuf.buf_start, vdec->id,
						"%d_%d_%d_dump.es", vdec->id, vdec->format, get_play_cnt());
				}
			}
		}
#endif
		if (vdec->is_scatter_input_mode) {
			scatter_input_set_last_dump_wp(vdec->scatter_input_ctx, wp);
		} else {
			input->last_wp = wp;
		}

		ATRACE_COUNTER(vdec->stream_buffer_level, size);

		if (is_need_fix_streambuf_rp()) {
			if (input_stream_based(input)) {
				if (swap_valid) {
					if (input->target == VDEC_INPUT_TARGET_VLD) {
						wp = READ_VREG(VLD_MEM_VIFIFO_WP);
						if (wp <= (vdec->input.start + 8))
							return -1;
					}
				}
			}
		}

		return size;
	}
}
EXPORT_SYMBOL(vdec_prepare_input);

u32 vdec_offset_prepare_input(struct vdec_s *vdec, u32 consume_byte, u32 data_offset, u32 data_size)
{
	struct vdec_input_s *input = &vdec->input;
	u32 res_byte, header_offset, header_data_size, data_invalid = 0;

	res_byte = data_size - consume_byte;
	header_offset = data_offset;
	header_data_size = data_size;
	data_offset += consume_byte;
	data_size = res_byte;
	if (is_support_scatter_input())
		scatter_input_set_enable(vdec->is_scatter_input_mode);

	if (input->target == VDEC_INPUT_TARGET_VLD) {
		if (vdec_get_debug_flags() & 0x10000000)
			pr_info("%s one_pack_multi_f_set_align_size:0x%x\n",
				__func__, one_pack_multi_f_set_align_size);

		data_invalid = data_offset - round_down(data_offset, 0x40) + one_pack_multi_f_set_align_size;
		if (data_invalid < 2) //fix dv cosunme more 1~2 byte, ensure contain start code
			data_invalid += 0x40;

		data_offset = data_offset - data_invalid;
		data_size = data_size + data_invalid;

		if (data_offset < header_offset) {
			data_invalid = consume_byte;
			data_offset = header_offset;
			data_size = header_data_size;
		}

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
			struct vframe_chunk_s *chunk = vdec_input_next_chunk(&vdec->input);
			struct vframe_block_list_s *block = NULL;
			int dummy;
			if (vdec->is_scatter_input_mode) {
				struct scatter_map_update_params param = {0};
				param.pack = chunk->scatter_input_data_package;
				param.offset = data_offset;
				dummy = vdec->scatter_input_ctx->map_ops->scatter_input_write_data_to_device(vdec->scatter_input_ctx, &param);
				WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);
				WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
				SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

				scatter_input_add_hw_padding_if_need(vdec->scatter_input_ctx);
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
						round_down(block->start + data_offset,
							VDEC_FIFO_ALIGN));

				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
				WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

				/* set to manual mode */
				WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
				WRITE_VREG(VLD_MEM_VIFIFO_RP,
						round_down(block->start + data_offset,
							VDEC_FIFO_ALIGN));
				dummy = data_offset + data_size +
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
	} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
		data_invalid = data_offset - round_down(data_offset, 0x40);
		/* Fix consuming 1~2 more bytes; ensure start code is included */
		if (data_invalid < 2) {
			data_invalid += 0x40;
			if (data_invalid > data_offset)
				data_invalid = data_offset;
		}

		data_offset -= data_invalid;
		data_size += data_invalid;

		if (data_offset < header_offset) {
			data_invalid = consume_byte;
			data_offset = header_offset;
			data_size = header_data_size;
		}

		if (input_frame_based(input)) {
			struct vframe_chunk_s *chunk = vdec_input_next_chunk(&vdec->input);
			struct vframe_block_list_s *block = NULL;
			int dummy;
			//u32 data32;
			if (vdec->is_scatter_input_mode) {
				struct scatter_map_update_params param = {0};
				param.pack = chunk->scatter_input_data_package;
				param.offset = data_offset;
				dummy = vdec->scatter_input_ctx->map_ops->scatter_input_write_data_to_device(vdec->scatter_input_ctx, &param);
				WRITE_VREG(HEVC_STREAM_START_ADDR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_END_ADDR, vdec->scatter_input_ctx->map_start_phy_addr + SCATTER_INPUT_MAP_SIZE);
				WRITE_VREG(HEVC_STREAM_RD_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				WRITE_VREG(HEVC_STREAM_WR_PTR, vdec->scatter_input_ctx->map_start_phy_addr);
				scatter_input_add_hw_padding_if_need(vdec->scatter_input_ctx);
				if (vdec->vbuf.no_parser)
					SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
				SET_VREG_MASK(HEVC_SCATTER_CONTROL, 7 << 28); //scatter endian
				SCATTER_SET_WP(HEVC_SCATTER_CONTROL, dummy);
				SET_VREG_MASK(HEVC_PARSER_INT_STATUS, 1 << 8); //disable map empty
			} else {
				block = chunk->block;
				WRITE_VREG(HEVC_STREAM_START_ADDR, block->start);
				WRITE_VREG(HEVC_STREAM_END_ADDR, block->start +
						block->size);
				WRITE_VREG(HEVC_STREAM_RD_PTR, block->start +
						data_offset);
				dummy = data_offset + data_size +
						HEVC_PADDING_SIZE;
				if (dummy >= block->size)
					dummy -= block->size;
				WRITE_VREG(HEVC_STREAM_WR_PTR,
					round_down(block->start + dummy,
						VDEC_FIFO_ALIGN));
			}
			/* set endian */
			SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
		}
	}
	return data_invalid;
}
EXPORT_SYMBOL(vdec_offset_prepare_input);

void vdec_enable_input(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;

	if (vdec->status != VDEC_STATUS_ACTIVE)
		return;

	if (input->target == VDEC_INPUT_TARGET_VLD) {
		if (vdec->is_scatter_input_mode) {
			u32 data32 = READ_VREG(HEVC_STREAM_CONTROL);
			data32 = data32 |
						(0xf << 25) | // arwlen_axi_max
						(1 << 0) // stream_fetch_enable
						;
			WRITE_VREG(HEVC_STREAM_CONTROL, data32);
		}
		SET_VREG_MASK(VLD_MEM_VIFIFO_CONTROL, (1<<2) | (1<<1));
	}
	else if (input->target == VDEC_INPUT_TARGET_HEVC) {
		if (vdec_stream_based(vdec)) {
			if (vdec->vbuf.no_parser)
				/*set endian for non-parser mode. */
				SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
			else
				CLEAR_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);
		} else
			SET_VREG_MASK(HEVC_STREAM_CONTROL, 7 << 4);

		SET_VREG_MASK(HEVC_STREAM_FIFO_CTL, (1 << 29));

		SET_VREG_MASK(HEVC_STREAM_CONTROL, 1);
	}
}
EXPORT_SYMBOL(vdec_enable_input);

int vdec_set_input_buffer(struct vdec_s *vdec, dos_addr_t start, u32 size)
{
	int r = vdec_input_set_buffer(&vdec->input, start, size);

	if (r)
		return r;

	if (vdec->slave)
		r = vdec_input_set_buffer(&vdec->slave->input, start, size);

	return r;
}
EXPORT_SYMBOL(vdec_set_input_buffer);

/*
 * vdec_eos returns the possibility that there are
 * more input can be used by decoder through vdec_prepare_input
 * Note: this function should be called prior to vdec_vframe_dirty
 * by decoder driver to determine if EOS happens for stream based
 * decoding when there is no sufficient data for a frame
 */
bool vdec_has_more_input(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;

	if (!input->eos)
		return true;

	if (input_frame_based(input))
		return vdec_input_next_input_chunk(input) != NULL;
	else {
		if (vdec->is_scatter_input_mode) {
			return SCATTER_GET_WP(HEVC_SCATTER_CONTROL) != scatter_input_get_wp(vdec->scatter_input_ctx);
		} else {
			dos_addr_t wp = 0;
			if (input->target == VDEC_INPUT_TARGET_VLD) {
				wp = READ_VREG(VLD_MEM_VIFIFO_WP) | PREFIX_ADDR_MASK(stream_prefix_get());
				return wp != STBUF_READ(&vdec->vbuf, get_wp);
			} else {
				wp = READ_VREG(HEVC_STREAM_WR_PTR) | PREFIX_ADDR_MASK(stream_prefix_get());
				return (wp & ~0x3) != (STBUF_READ(&vdec->vbuf, get_wp) & ~0x3);
			}
		}
	}
}
EXPORT_SYMBOL(vdec_has_more_input);

void vdec_set_prepare_level(struct vdec_s *vdec, int level)
{
	vdec->input.prepare_level = level;
}
EXPORT_SYMBOL(vdec_set_prepare_level);

void vdec_set_flag(struct vdec_s *vdec, u32 flag)
{
	vdec->flag = flag;
}
EXPORT_SYMBOL(vdec_set_flag);

void vdec_set_eos(struct vdec_s *vdec, bool eos)
{
	struct vdec_core_s *core = vdec_core;

	vdec->input.eos = eos;

	if (vdec->slave)
		vdec->slave->input.eos = eos;
	up(&core->sem);
}
EXPORT_SYMBOL(vdec_set_eos);

#ifdef VDEC_DEBUG_SUPPORT
void vdec_set_step_mode(void)
{
	step_mode = 0x1ff;
}
EXPORT_SYMBOL(vdec_set_step_mode);
#endif

void vdec_set_next_sched(struct vdec_s *vdec, struct vdec_s *next_vdec)
{
	if (vdec && next_vdec) {
		vdec->sched = 0;
		next_vdec->sched = 1;
	}
}
EXPORT_SYMBOL(vdec_set_next_sched);

/*
 * Swap Context:       S0     S1     S2     S3     S4
 * Sample sequence:  M     S      M      M      S
 * Master Context:     S0     S0     S2     S3     S3
 * Slave context:      NA     S1     S1     S2     S4
 *                                          ^
 *                                          ^
 *                                          ^
 *                                    the tricky part
 * If there are back to back decoding of master or slave
 * then the context of the counter part should be updated
 * with current decoder. In this example, S1 should be
 * updated to S2.
 * This is done by swap the swap_page and related info
 * between two layers.
 */
static void vdec_borrow_input_context(struct vdec_s *vdec)
{
	struct page *swap_page;
	unsigned long swap_page_phys;
	struct vdec_input_s *me;
	struct vdec_input_s *other;

	if (!vdec_dual(vdec))
		return;

	me = &vdec->input;
	other = &vdec_get_associate(vdec)->input;

	/* swap the swap_context, borrow counter part's
	 * swap context storage and update all related info.
	 * After vdec_vframe_dirty, vdec_save_input_context
	 * will be called to update current vdec's
	 * swap context
	 */
	swap_page = other->swap_page;
	other->swap_page = me->swap_page;
	me->swap_page = swap_page;

	swap_page_phys = other->swap_page_phys;
	other->swap_page_phys = me->swap_page_phys;
	me->swap_page_phys = swap_page_phys;

	other->swap_rp = me->swap_rp;
	other->streaming_rp = me->streaming_rp;
	other->stream_cookie = me->stream_cookie;
	other->swap_valid = me->swap_valid;
}

void vdec_vframe_dirty(struct vdec_s *vdec, struct vframe_chunk_s *chunk)
{
	if (chunk) {
		chunk->flag |= VFRAME_CHUNK_FLAG_CONSUMED;
		vdec->input.last_wp = 0;
	}
	if (vdec_stream_based(vdec)) {
		vdec->input.swap_needed = true;

		if (vdec_dual(vdec)) {
			vdec_get_associate(vdec)->input.dirty_count = 0;
			vdec->input.dirty_count++;
			if (vdec->input.dirty_count > 1) {
				vdec->input.dirty_count = 1;
				vdec_borrow_input_context(vdec);
			}
		}

		/* for stream based mode, we update read and write pointer
		 * also in case decoder wants to keep working on decoding
		 * for more frames while input front end has more data
		 */
		vdec_sync_input_read(vdec);
		vdec_sync_input_write(vdec);

		vdec->need_more_data |= VDEC_NEED_MORE_DATA_DIRTY;
		vdec->need_more_data &= ~VDEC_NEED_MORE_DATA;

		vdec_set_input_underrun(vdec, false);
	}
}
EXPORT_SYMBOL(vdec_vframe_dirty);

#define FIXED_POINT_SCALE (1024 * 1024)
#define FIXED_POINT_SCALE_LOG2 20
#define FLOAT_TO_FIXED(x) ((int)((x) * FIXED_POINT_SCALE))
#define FIXED_TO_FLOAT(x) ((float)(x) / FIXED_POINT_SCALE)

static void vdec_get_ddr_bandwidth(struct vdec_s *vdec)
{
	if (is_support_bandwidth_msr() && (decoder_bw_config & 0xf)) {
		if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S6) &&
			vdec->format < VFORMAT_HEVC) {
			u64 db_port[24] = {0}, bw_sum = 0, bandwidth_data = 0;
			int i;
			const char* db_port_name[3] = {
				"HEVC_B",
				"HEVC_F",
				"VDEC"
			};

			aml_get_all_channel_grant(db_port);

			for (i = 0; i < 3; i++) {
				if (db_port[i+6] - vdec->last_bw[i] < 0)
					bandwidth_data = db_port[i+6] + U64_MAX -vdec->last_bw[i];
				else
					bandwidth_data = db_port[i+6] - vdec->last_bw[i];
				bw_sum += bandwidth_data;
				if (vdec_get_debug() & VDEC_DBG_DDR_BW_DEBUG)
					pr_info("vdec ddr_bandwidth %s bw  %llu \n", db_port_name[i], bandwidth_data);
				vdec->last_bw[i] = db_port[i+6];
			}

			ATRACE_COUNTER(vdec->bandwidth_name, bw_sum);
		} else {
			u32 req_count, ddr3_count, ddr4_count;
			u32 ddr4_amend_wf_counte, ddr4_amend_wb_counte, ddr4_amend_counter, scale;

			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0); // Disable monitor and set rd_idx to 0
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0x12 << 4);
			req_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0x13<<4);
			ddr3_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0x14<<4);
			ddr4_count = READ_VREG(HEVC_PATH_MONITOR_DATA);
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0x15<<4);
			ddr4_amend_wf_counte = READ_VREG(HEVC_PATH_MONITOR_DATA);
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0x16<<4);
			ddr4_amend_wb_counte = READ_VREG(HEVC_PATH_MONITOR_DATA);
			ddr4_amend_counter = ddr4_amend_wf_counte + ddr4_amend_wb_counte;
			if (ddr4_count < 70000)
				scale = 0;
			else
				scale = (ddr4_count * FLOAT_TO_FIXED(0.000001)) + FLOAT_TO_FIXED(16.884);
			ddr4_count = ddr4_count + ((ddr4_amend_counter * scale) >> FIXED_POINT_SCALE_LOG2);
			if (vdec_get_debug() & VDEC_DBG_DDR_BW_DEBUG)
				pr_info("vdec ddr_bandwidth req_count_total %u ddr3_count_total %u ddr4_count_total %u ddr4_amend_wf_counte %u ddr4_amend_wb_counte %u ddr4_count_total_scale %u\n",
					req_count, ddr3_count, ddr4_count, ddr4_amend_wf_counte, ddr4_amend_wb_counte, ddr4_count);

			ATRACE_COUNTER(vdec->bandwidth_name, req_count);
		}
	} else {
		u64 db_port[24] = {0}, bw_sum = 0;
		int i;
		int port_vdec = ((decoder_bw_config >> 4) & 0xf);
		int port_hevc = ((decoder_bw_config >> 8) & 0xf);
		const char* db_port_name[3] = {
			"HEVC_B",
			"HEVC_F",
			"VDEC"
		};

		aml_get_all_channel_grant(db_port);

		if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S6) {
			u64 bandwidth_data;
			for (i = 0; i < 3; i++) {
				if (db_port[i+6] - vdec->last_bw[i] < 0)
					bandwidth_data = db_port[i+6] + U64_MAX -vdec->last_bw[i];
				else
					bandwidth_data = db_port[i+6] - vdec->last_bw[i];
				bw_sum += bandwidth_data;
				if (vdec_get_debug() & VDEC_DBG_DDR_BW_DEBUG)
					pr_info("vdec ddr_bandwidth %s bw  %llu \n", db_port_name[i], bandwidth_data);
				vdec->last_bw[i] = db_port[i+6];
			}
		} else {
			u64 vdec_bandwidth_data = 0, hevc_bandwidth_data = 0;
			if (db_port[port_hevc] - vdec->last_bw[port_hevc] < 0)
				hevc_bandwidth_data = db_port[port_hevc] + U64_MAX - vdec->last_bw[port_hevc];
			else
				hevc_bandwidth_data = db_port[port_hevc] - vdec->last_bw[port_hevc];

			if (db_port[port_vdec] - vdec->last_bw[port_vdec] < 0)
				vdec_bandwidth_data = db_port[port_vdec] + U64_MAX - vdec->last_bw[port_vdec];
			else
				vdec_bandwidth_data = db_port[port_vdec] - vdec->last_bw[port_vdec];

			if (vdec_get_debug() & VDEC_DBG_DDR_BW_DEBUG)
				pr_info("vdec ddr_bandwidth vdec core bw %llu, hevc core bw %llu \n",
					vdec_bandwidth_data, hevc_bandwidth_data);
			bw_sum = vdec_bandwidth_data + hevc_bandwidth_data;
			vdec->last_bw[port_vdec] = db_port[port_vdec];
			vdec->last_bw[port_hevc] = db_port[port_hevc];
		}

		ATRACE_COUNTER(vdec->bandwidth_name, bw_sum);
	}
}

void vdec_code_rate(struct vdec_s *vdec, uint32_t size)
{
	int i = 0;

	i = vdec->decoded_count % rate_time_avg_cnt;
	vdec->code_rate[i] = size*8*frame_fps >> 20;
	if (vdec_get_debug() & VDEC_DBG_ENABLE_CODE_RATE_DEBUG) {
		if (vdec->code_rate[i] > code_rate_avg_threshold_hi)
			pr_info("%s frame cnt %d ,size %d, code_rate %llu Mbps", __func__, vdec->decoded_count, size, vdec->code_rate[i]);
	}
	ATRACE_COUNTER(vdec->frame_size, size);
	ATRACE_COUNTER(vdec->frame_code_rate_name, vdec->code_rate[i]);

	vdec_get_ddr_bandwidth(vdec);

	vdec->decoded_count++;
}
EXPORT_SYMBOL(vdec_code_rate);

bool vdec_need_more_data(struct vdec_s *vdec)
{
	if (vdec_stream_based(vdec))
		return vdec->need_more_data & VDEC_NEED_MORE_DATA;

	return false;
}
EXPORT_SYMBOL(vdec_need_more_data);

u64 vdec_get_stream_size(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;
	u64 total_rd_count_last = 0;
	u64 stream_size = 0;

	if (input_stream_based(input)) {
		total_rd_count_last = vdec->input.total_rd_count;

		if (input->target == VDEC_INPUT_TARGET_VLD) {
			vdec->input.stream_cookie =
				READ_VREG(VLD_MEM_VIFIFO_WRAP_COUNT);
			vdec->input.swap_rp =
				READ_VREG(VLD_MEM_VIFIFO_RP);
			vdec->input.total_rd_count =
				(u64)vdec->input.stream_cookie *
				vdec->input.size + vdec->input.swap_rp -
				READ_VREG(VLD_MEM_VIFIFO_BYTES_AVAIL);
		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {

			vdec->input.stream_cookie =
				READ_VREG(HEVC_SHIFT_BYTE_COUNT);
			vdec->input.swap_rp =
				READ_VREG(HEVC_STREAM_RD_PTR);
			if (((vdec->input.stream_cookie & 0x80000000) == 0) &&
				(vdec->input.streaming_rp & 0x80000000))
				vdec->input.streaming_rp += 1ULL << 32;
			vdec->input.streaming_rp &= 0xffffffffULL << 32;
			vdec->input.streaming_rp |= vdec->input.stream_cookie;
			vdec->input.total_rd_count = vdec->input.streaming_rp;
		}

		stream_size = vdec->input.total_rd_count - total_rd_count_last;
	}
	return stream_size;
}
EXPORT_SYMBOL(vdec_get_stream_size);

static void vdec_low_power_clk_on_cm(struct vdec_s *vdec)
{
	if (vdec->low_power_clk_on)
		vdec->low_power_clk_on();
	if (vdec->is_scatter_input_mode)
		scatter_input_low_power_clk_on();
}

static void vdec_low_power_clock_off(struct vdec_s *vdec)
{
	if (vdec->next_status == VDEC_STATUS_DISCONNECTED)
		return;

	/* private clock off */
	if (vdec->low_power_clk_off) {
		if (is_vdec_hevc_combine())
			arb_ctrl_wait_idle(0);
		vdec->low_power_clk_off();
	}
}

void vdec_save_input_context(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;
	u64 total_rd_count_last = 0;
	ulong timeout = 0;

#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	vdec_profile(vdec, VDEC_PROFILE_EVENT_SAVE_INPUT, 0);
#endif

	if (vdec->next_status == VDEC_STATUS_DISCONNECTED) {
		pr_debug("%s, disconnecting\n", __func__);
		return;
	}

	if (input->target == VDEC_INPUT_TARGET_VLD)
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1<<15);

	if (vdec->is_scatter_input_mode)
		CLEAR_VREG_MASK(HEVC_SCATTER_MANUAL_CONTROL, 1 << 31);

	if (input_stream_based(input) && (input->swap_needed)) {
		total_rd_count_last = vdec->input.total_rd_count;
		if (input->target == VDEC_INPUT_TARGET_VLD) {
			WRITE_VREG(VLD_MEM_SWAP_ADDR,
				input->swap_page_phys);
			WRITE_VREG(VLD_MEM_SWAP_CTL, 3);
			timeout = jiffies + HZ/2;
			while (READ_VREG(VLD_MEM_SWAP_CTL) & (1<<7)) {
				if (time_after(jiffies, timeout)) {
					pr_err("%s timeout, swap ctrl 0x%x\n",
						__func__, READ_VREG(VLD_MEM_SWAP_CTL));
					break;
				}
			};
			WRITE_VREG(VLD_MEM_SWAP_CTL, 0);
			vdec->input.stream_cookie =
				READ_VREG(VLD_MEM_VIFIFO_WRAP_COUNT);
			vdec->input.swap_rp =
				READ_VREG(VLD_MEM_VIFIFO_RP);
			vdec->input.total_rd_count =
				(u64)vdec->input.stream_cookie *
				vdec->input.size + vdec->input.swap_rp -
				READ_VREG(VLD_MEM_VIFIFO_BYTES_AVAIL);
		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
			WRITE_VREG(HEVC_STREAM_SWAP_ADDR,
				input->swap_page_phys);
			WRITE_VREG(HEVC_STREAM_SWAP_CTRL, 3);

			/* swap busy ands wap wrrsp*/
			timeout = jiffies + HZ/2;
			while (READ_VREG(HEVC_STREAM_SWAP_CTRL) & ((1<<7) | (0xff << 24))) {
				if (time_after(jiffies, timeout)) {
					pr_err("%s timeout, hevc ctrl 0x%x\n",
						__func__, READ_VREG(HEVC_STREAM_SWAP_CTRL));
					break;
				}
			};
			WRITE_VREG(HEVC_STREAM_SWAP_CTRL, 0);

			vdec->input.stream_cookie =
				READ_VREG(HEVC_SHIFT_BYTE_COUNT);
			vdec->input.swap_rp =
				READ_VREG(HEVC_STREAM_RD_PTR);
			if (((vdec->input.stream_cookie & 0x80000000) == 0) &&
				(vdec->input.streaming_rp & 0x80000000))
				vdec->input.streaming_rp += 1ULL << 32;
			vdec->input.streaming_rp &= 0xffffffffULL << 32;
			vdec->input.streaming_rp |= vdec->input.stream_cookie;
			vdec->input.total_rd_count = vdec->input.streaming_rp;
			if ((vdec->core_mask & CORE_MASK_HEVC_BACK) == 0)
				dec_pipeline_idle_ctrl(vdec, VDEC_INPUT_TARGET_HEVC, 0);
		}

		input->swap_valid = true;
		input->swap_needed = false;
		/*pr_info("vdec: save context\r\n");*/

		vdec_sync_input_read(vdec);

		if (vdec_dual(vdec)) {
			struct vdec_s *master = (vdec->slave) ?
				vdec : vdec->master;
			master->input.last_swap_slave = (master->slave == vdec);
			/* pr_info("master->input.last_swap_slave = %d\n",
				master->input.last_swap_slave); */
		}
		vdec_low_power_clock_off(vdec);
	}
}
EXPORT_SYMBOL(vdec_save_input_context);

void vdec_clean_input(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;

	while (!list_empty(&input->vframe_chunk_list)) {
		struct vframe_chunk_s *chunk =
			vdec_input_next_chunk(input);
		if (chunk && (chunk->flag & VFRAME_CHUNK_FLAG_CONSUMED))
			vdec_input_release_chunk(input, chunk);
		else
			break;
	}
	vdec_save_input_context(vdec);
}
EXPORT_SYMBOL(vdec_clean_input);


static int vdec_input_read_restore(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;

	if (!vdec_stream_based(vdec))
		return 0;

	if (!input->swap_valid) {
		if (input->target == VDEC_INPUT_TARGET_VLD) {
			WRITE_VREG(VLD_MEM_VIFIFO_START_PTR,
				input->start);
			WRITE_VREG(VLD_MEM_VIFIFO_END_PTR,
				input->start + input->size - 8);
			WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
				input->start);
			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
			WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

			/* set to manual mode */
			WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
			WRITE_VREG(VLD_MEM_VIFIFO_RP, input->start);
		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
				WRITE_VREG(HEVC_STREAM_START_ADDR,
					input->start);
				WRITE_VREG(HEVC_STREAM_END_ADDR,
					input->start + input->size);
				WRITE_VREG(HEVC_STREAM_RD_PTR,
					input->start);
		}
		return 0;
	}
	if (input->target == VDEC_INPUT_TARGET_VLD) {
		/* restore read side */
		WRITE_VREG(VLD_MEM_SWAP_ADDR,
			input->swap_page_phys);

		/*swap active*/
		WRITE_VREG(VLD_MEM_SWAP_CTL, 1);

		/*wait swap busy*/
		while (READ_VREG(VLD_MEM_SWAP_CTL) & (1<<7))
			;

		WRITE_VREG(VLD_MEM_SWAP_CTL, 0);
	} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
		/* restore read side */
		WRITE_VREG(HEVC_STREAM_SWAP_ADDR,
			input->swap_page_phys);
		WRITE_VREG(HEVC_STREAM_SWAP_CTRL, 1);

		/* swap busy ands wap wrrsp*/
		while (READ_VREG(HEVC_STREAM_SWAP_CTRL) & ((1<<7) | (0xff << 24)))
			;

		WRITE_VREG(HEVC_STREAM_SWAP_CTRL, 0);
	}

	return 0;
}


int vdec_sync_input(struct vdec_s *vdec)
{
	struct vdec_input_s *input = &vdec->input;
	u32 rp = 0, wp = 0, fifo_len = 0;
	int size;

	vdec_input_read_restore(vdec);
	vdec_sync_input_read(vdec);
	vdec_sync_input_write(vdec);
	if (input->target == VDEC_INPUT_TARGET_VLD) {
		rp = READ_VREG(VLD_MEM_VIFIFO_RP);
		wp = READ_VREG(VLD_MEM_VIFIFO_WP);

	} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
		rp = READ_VREG(HEVC_STREAM_RD_PTR);
		wp = READ_VREG(HEVC_STREAM_WR_PTR);
		fifo_len = (READ_VREG(HEVC_STREAM_FIFO_CTL)
				>> 16) & 0x7f;
	}
	if (wp >= rp)
		size = wp - rp + fifo_len;
	else
		size = wp + input->size - rp + fifo_len;
	if (size < 0) {
		pr_info("%s error: input->size %x wp %x rp %x fifo_len %x => size %x\r\n",
			__func__, input->size, wp, rp, fifo_len, size);
		size = 0;
	}
	return size;

}
EXPORT_SYMBOL(vdec_sync_input);

const char *vdec_status_str(struct vdec_s *vdec)
{
	if (vdec->status < 0)
		return "INVALID";
	return vdec->status < ARRAY_SIZE(vdec_status_string) ?
		vdec_status_string[vdec->status] : "INVALID";
}

const char *vdec_type_str(struct vdec_s *vdec)
{
	switch (vdec->type) {
	case VDEC_TYPE_SINGLE:
		return "VDEC_TYPE_SINGLE";
	case VDEC_TYPE_STREAM_PARSER:
		return "VDEC_TYPE_STREAM_PARSER";
	case VDEC_TYPE_FRAME_BLOCK:
		return "VDEC_TYPE_FRAME_BLOCK";
	case VDEC_TYPE_FRAME_CIRCULAR:
		return "VDEC_TYPE_FRAME_CIRCULAR";
	default:
		return "VDEC_TYPE_INVALID";
	}
}

const char *vdec_device_name_str(struct vdec_s *vdec)
{
	return vdec_device_name[vdec->format * 2 + 1];
}
EXPORT_SYMBOL(vdec_device_name_str);

void walk_vdec_core_list(char *s)
{
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;

	pr_info("%s --->\n", s);

	flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list)) {
		pr_info("connected vdec list empty\n");
	} else {
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			pr_info("\tvdec (%p), status = %s\n", vdec,
				vdec_status_str(vdec));
		}
	}

	vdec_core_unlock(vdec_core, flags);
}
EXPORT_SYMBOL(walk_vdec_core_list);

/* insert vdec to vdec_core for scheduling,
 * for dual running decoders, connect/disconnect always runs in pairs
 */
int vdec_connect(struct vdec_s *vdec)
{
	unsigned long flags;

	//trace_vdec_connect(vdec);/*DEBUG_TMP*/

	if (vdec->status != VDEC_STATUS_DISCONNECTED)
		return 0;

	vdec_set_status(vdec, VDEC_STATUS_CONNECTED);
	vdec_set_next_status(vdec, VDEC_STATUS_CONNECTED);

	init_completion(&vdec->inactive_done);

	if (vdec->slave) {
		vdec_set_status(vdec->slave, VDEC_STATUS_CONNECTED);
		vdec_set_next_status(vdec->slave, VDEC_STATUS_CONNECTED);

		init_completion(&vdec->slave->inactive_done);
	}

	mutex_lock(&vdec_mutex);
	flags = vdec_core_lock(vdec_core);

	list_add_tail(&vdec->list, &vdec_core->connected_vdec_list);

	if (vdec->slave) {
		list_add_tail(&vdec->slave->list,
			&vdec_core->connected_vdec_list);
	}

	if (vdec->format != VFORMAT_AVBCD)
		vdec_core->play_cnt++;

	vdec_core_unlock(vdec_core, flags);
	mutex_unlock(&vdec_mutex);

	if (dump_es_enable)
		pr_info("%s, play_cnt %d\n",
			__func__, vdec_core->play_cnt);

	up(&vdec_core->sem);

	return 0;
}
EXPORT_SYMBOL(vdec_connect);

/* remove vdec from vdec_core scheduling */
int vdec_disconnect(struct vdec_s *vdec)
{
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	vdec_profile(vdec, VDEC_PROFILE_EVENT_DISCONNECT, 0);
#endif
	//trace_vdec_disconnect(vdec);/*DEBUG_TMP*/

	if ((vdec->status != VDEC_STATUS_CONNECTED) &&
		(vdec->status != VDEC_STATUS_ACTIVE)) {
		return 0;
	}
	pr_info("%s, set next status disconnect, vdec %p\n", __func__, vdec);
	mutex_lock(&vdec_mutex);
	/*
	 *when a vdec is under the management of scheduler
	 * the status change will only be from vdec_core_thread
	 */
	vdec_set_next_status(vdec, VDEC_STATUS_DISCONNECTED);

	if (vdec->slave)
		vdec_set_next_status(vdec->slave, VDEC_STATUS_DISCONNECTED);
	else if (vdec->master)
		vdec_set_next_status(vdec->master, VDEC_STATUS_DISCONNECTED);
	mutex_unlock(&vdec_mutex);
	up(&vdec_core->sem);

	if(!wait_for_completion_timeout(&vdec->inactive_done,
		msecs_to_jiffies(2000)))
		goto discon_timeout;

	if (vdec->slave) {
		if(!wait_for_completion_timeout(&vdec->slave->inactive_done,
			msecs_to_jiffies(2000)))
			goto discon_timeout;
	} else if (vdec->master) {
		if(!wait_for_completion_timeout(&vdec->master->inactive_done,
			msecs_to_jiffies(2000)))
			goto discon_timeout;
	}

	return 0;
discon_timeout:
	pr_err("%s timeout!!! status: 0x%x\n", __func__, vdec->status);
	if (vdec->status == VDEC_STATUS_ACTIVE) {
		if (vdec->input.target == VDEC_INPUT_TARGET_VLD) {
			amvdec_stop();
			WRITE_VREG(ASSIST_MBOX1_MASK, 0);
			vdec_free_irq(VDEC_IRQ_1, NULL);
		} else if (vdec->input.target == VDEC_INPUT_TARGET_HEVC) {
			if (vdec->core_mask & CORE_MASK_HEVC_BACK) {
				amhevc_stop_b();
				amhevc_stop_f();
				WRITE_VREG(EE_ASSIST_MBOX0_MASK, 0);
				WRITE_VREG(HEVC_ASSIST_MBOX0_MASK, 0);
			} else {
				amhevc_stop();
				WRITE_VREG(HEVC_ASSIST_MBOX0_MASK, 0);
				vdec_free_irq(VDEC_IRQ_0, NULL);
			}
		}
	}
	pr_info("%s end\n", __func__);
	return 0;
}
EXPORT_SYMBOL(vdec_disconnect);

/* release vdec structure */
int vdec_destroy(struct vdec_s *vdec)
{
	//trace_vdec_destroy(vdec);/*DEBUG_TMP*/

	vdec_input_release(&vdec->input, true);

#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	vdec_profile_flush(vdec);
#endif
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
	if (!vdec->avbc_mode)
		v4lvideo_dec_count_decrease();
#endif
	ida_simple_remove(&vdec_core->ida, vdec->id);
	if (vdec->mvfrm)
		vfree(vdec->mvfrm);

	if (vdec->is_scatter_input_mode && vdec->scatter_input_ctx) {
		scatter_input_destroy(vdec->scatter_input_ctx);
		vfree(vdec->scatter_input_ctx);
	}

	vfree(vdec);

	atomic_dec(&vdec_core->vdec_nr);

	return 0;
}
EXPORT_SYMBOL(vdec_destroy);

static bool is_tunnel_pipeline(u32 pl)
{
	return ((pl & BIT(FRAME_BASE_PATH_DTV_TUNNEL_MODE)) ||
		(pl & BIT(FRAME_BASE_PATH_AMLVIDEO_AMVIDEO)) ||
		(pl & BIT(FRAME_BASE_PATH_DTV_AMLVIDEO_AMVIDEO))) ?
		true : false;
}

static bool is_nontunnel_pipeline(u32 pl)
{
	return (pl & BIT(FRAME_BASE_PATH_DI_V4LVIDEO)) ? true : false;
}

static bool is_tunnel_multi_pipeline(u32 pl)
{
	return (pl & BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE)) ? true : false;
}

static bool is_v4lvideo_already_used(u32 pre, int vf_receiver_inst)
{
	if (vf_receiver_inst == 0) {
		if (pre & BIT(FRAME_BASE_PATH_DI_V4LVIDEO_0)) {
			return true;
		}
	} else if (vf_receiver_inst == 1) {
		if (pre & BIT(FRAME_BASE_PATH_DI_V4LVIDEO_1)) {
			return true;
		}
	} else if (vf_receiver_inst == 2) {
		if (pre & BIT(FRAME_BASE_PATH_DI_V4LVIDEO_2)) {
			return true;
		}
	}
	return false;
}

static bool is_mediasync_already_used(u32 pre,  int mediasync_inst)
{
	if (mediasync_inst == 0) {
		if (pre & BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_0)) {
			return true;
		}
	} else if (mediasync_inst == 1) {
		if (pre & BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_1)) {
			return true;
		}
	}
	return false;
}

static bool is_res_locked(u32 pre, u32 cur, int vf_receiver_inst, int mediasync_inst)
{
	if (is_tunnel_pipeline(pre)) {
		if (is_tunnel_pipeline(cur)) {
			return true;
		}
	} else if (is_nontunnel_pipeline(cur)) {
		if (is_v4lvideo_already_used(pre,vf_receiver_inst)) {
			return true;
		}
	} else if (is_tunnel_multi_pipeline(cur)) {
		if (is_mediasync_already_used(pre,mediasync_inst)) {
			return true;
		}
	}
	return false;
}

int vdec_resource_checking(struct vdec_s *vdec)
{
	/*
	 * If it is the single instance that the pipeline of DTV used,
	 * then have to check that the resources which is belong tunnel
	 * pipeline these are being released.
	 */
	ulong expires = jiffies + msecs_to_jiffies(2000);

	while (is_res_locked(vdec_core->vdec_resource_status,
		BIT(vdec->frame_base_video_path),
		vdec->vf_receiver_inst,
		vdec->mediasync_vfm_dev_id)) {
		if (time_after(jiffies, expires)) {
			pr_err("wait vdec resource timeout.\n");
			return -EBUSY;
		}
		schedule();
	}

	return 0;
}
EXPORT_SYMBOL(vdec_resource_checking);

int vdec_init_stbuf_info(struct vdec_s *vdec)
{
	int r = 0;
	/* stream buffer init. */
	if (vdec->vbuf.ops && !vdec->master) {
		r = vdec->vbuf.ops->init(&vdec->vbuf, vdec);
		if (r) {
			pr_err("stream buffer init err (%d)\n", r);

			mutex_lock(&vdec_mutex);
			inited_vcodec_num--;
			mutex_unlock(&vdec_mutex);

			return r;
		}

		if (vdec->slave) {
			/*
			 * "const ulong reg_base" in "struct stream_buf_s vbuf"
			 * is normal to write reg_base here.
			 */
			/* coverity[store_writes_const_field] */
			memcpy(&vdec->slave->vbuf, &vdec->vbuf,
				sizeof(vdec->vbuf));
		}
	}

	return r;
}
EXPORT_SYMBOL(vdec_init_stbuf_info);

int vdec_avbc_frame_pool_create(struct vdec_s *vdec)
{
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	int i;
	int ret;

	INIT_KFIFO(vdec->avbc_frame_q);
	ret = kfifo_alloc(&vdec->avbc_frame_q, AVBCD_FRAME_SIZE, GFP_KERNEL);
	if (ret) {
		pr_err("alloc avbc_frame_q fifo fail.\n");
		return -EINVAL;
	}

	vdec->avbcpool = vzalloc(AVBCD_FRAME_SIZE * sizeof(*vdec->avbcpool));
	if (!vdec->avbcpool) {
		pr_err("alloc avbcpool fail.\n");
		kfifo_free(&vdec->avbc_frame_q);
		return -EINVAL;
	}

	for (i = 0 ; i < AVBCD_FRAME_SIZE ; i++) {
		kfifo_put(&vdec->avbc_frame_q, &vdec->avbcpool[i]);
	}
#endif

	return 0;
}

void vdec_avbc_frame_pool_release(struct vdec_s *vdec)
{
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	if (vdec->avbcpool) {
		vfree(vdec->avbcpool);
		kfifo_free(&vdec->avbc_frame_q);
	}
#endif
}

static void check_di_proc(void)
{
#ifdef CONFIG_AMLOGIC_BUF_MANAGER
	if (get_di_proc_enable())
		v4lvideo_add_di = 0;
	else
		v4lvideo_add_di = 1;
#endif
}

/*
 *register vdec_device
 * create output, vfm or create ionvideo output
 */
s32 vdec_init(struct vdec_s *vdec, int is_4k, bool is_v4l)
{
	int r = 0;
	struct vdec_s *p = vdec;
	const char *pdev_name;
	char dev_name[32] = {0};
	int id = PLATFORM_DEVID_AUTO;/*if have used my self*/
	int max_di_count = max_di_instance;
	bool single_dmx_new_ptsserv = false;
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
	char postprocess_name[64] = {0};
#endif

	if (vdec_stream_based(vdec))
		max_di_count = max_supported_di_instance;
	vdec->is_v4l = is_v4l ? 1 : 0;
	dec_time_stat_reset = 1;
	if (is_res_locked(vdec_core->vdec_resource_status,
		BIT(vdec->frame_base_video_path),
		vdec->vf_receiver_inst,
		vdec->mediasync_vfm_dev_id))
		return -EBUSY;

	if (!is_support_format(vdec->format)) {
		pr_err("%s, unsupport format %d\n", __func__, vdec->format);
		return -EINVAL;
	}

	//pr_err("%s [pid=%d,tgid=%d]\n", __func__, current->pid, current->tgid);
	pdev_name = get_dev_name(vdec_single(vdec), vdec->format);
	if (pdev_name == NULL)
		return -ENODEV;

	if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5D) &&
		(vdec->format == VFORMAT_AV1) &&
		use_t5d_driver) {
		snprintf(dev_name, sizeof(dev_name),
			"%s%s", pdev_name, is_v4l ? "_t5d_v4l": "");
	} else {
		if (((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) ||
			(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3X)) &&
			(vdec->format == VFORMAT_HEVC ||
				vdec->format == VFORMAT_AVS2 ||
				vdec->format == VFORMAT_VP9 ||
				vdec->format == VFORMAT_AV1)) {
			snprintf(dev_name, sizeof(dev_name), "%s%s",
				pdev_name, (is_v4l)?"_fb_v4l" : "_fb");
		} else {
			snprintf(dev_name, sizeof(dev_name),
				"%s%s", pdev_name, is_v4l ? "_v4l": "");
		}
	}

	pr_info("vdec_init, dev_name:%s, vdec_type=%s, format: %d, total: %d, is_scatter_input:%d\n",
		dev_name, vdec_type_str(vdec), vdec->format,atomic_read(&vdec_core->vdec_nr),
		vdec->is_scatter_input_mode);

	snprintf(vdec->name, sizeof(vdec->name),
		 "vdec-%d", vdec->id);
	snprintf(vdec->dec_spend_time, sizeof(vdec->dec_spend_time),
		 "dec_spend_time-%d", vdec->id);
	snprintf(vdec->dec_spend_time_ave, sizeof(vdec->dec_spend_time_ave),
		 "dec_spend_time_ave-%d", vdec->id);

	snprintf(vdec->dec_back_spend_time, sizeof(vdec->dec_back_spend_time),
		 "dec_back_spend_time-%d", vdec->id);
	snprintf(vdec->dec_back_spend_time_ave, sizeof(vdec->dec_back_spend_time_ave),
		 "dec_back_spend_time_ave-%d", vdec->id);

	snprintf(vdec->dec_event, sizeof(vdec->dec_event),
		 "0.vdec_event-%d", vdec->id);

	snprintf(vdec->dec_back_event, sizeof(vdec->dec_back_event),
		 "%s-dec_back_event", vdec->name);

	snprintf(vdec->stream_buffer_level, sizeof(vdec->stream_buffer_level),
		 "0.stream_buffer_level-%d", vdec->id);

	snprintf(vdec->frame_size, sizeof(vdec->frame_size),
			 "frame_size-%d", vdec->id);
	snprintf(vdec->frame_code_rate_name, sizeof(vdec->frame_code_rate_name),
			 "frame_code_rate-%d", vdec->id);

	snprintf(vdec->decode_hw_front_time_name, sizeof(vdec->decode_hw_front_time_name),
		"decode_%s_time-%d", is_support_dual_core()?"hw_front":"hw", vdec->id);
	snprintf(vdec->decode_hw_back_time_name, sizeof(vdec->decode_hw_back_time_name),
		"decode_hw_back_time-%d", vdec->id);

	snprintf(vdec->decode_hw_front_spend_time_avg, sizeof(vdec->decode_hw_front_spend_time_avg),
			"decode_%s_spend_time_avg-%d", is_support_dual_core()?"hw_front":"hw", vdec->id);
	snprintf(vdec->decode_hw_back_spend_time_avg, sizeof(vdec->decode_hw_back_spend_time_avg),
		"decode_hw_back_spend_time_avg-%d", vdec->id);
	snprintf(vdec->bandwidth_name, sizeof(vdec->bandwidth_name),
		"vdec_total_bandwidth-%d", vdec->id);
	snprintf(vdec->vdec_stuck_state_name, sizeof(vdec->vdec_stuck_state_name),
		"vdec_stuck_state-%d", vdec->id);
	/*
	 *todo: VFM patch control should be configurable,
	 * for now all stream based input uses default VFM path.
	 */
	if (!is_support_no_parser()) {
		if (vdec_stream_based(vdec) && !vdec_dual(vdec)) {
			if (vdec_core->vfm_vdec == NULL) {
				pr_debug("vdec_init set vfm decoder %p\n", vdec);
				vdec_core->vfm_vdec = vdec;
			} else {
				pr_info("vdec_init vfm path busy.\n");
				return -EBUSY;
			}
		}
	}

	mutex_lock(&vdec_mutex);
	inited_vcodec_num++;
	mutex_unlock(&vdec_mutex);

	vdec_input_set_type(&vdec->input, vdec->type,
			(is_core_hevc_fmt(vdec->format)) ?
				VDEC_INPUT_TARGET_HEVC :
				VDEC_INPUT_TARGET_VLD);

	p->parallel_dec = parallel_decode;
	vdec_core->parallel_dec = parallel_decode;

#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	if (vdec->avbc_mode & (AVBCD_SOFT_KERNEL_MODE | AVBCD_SOFT_USER_MODE | AVBCD_VICP_MODE))
		goto skip;
	else {
		r = vdec_avbc_frame_pool_create(vdec);
		if (r < 0) {
			pr_err("fail to create avbc frame pool!\n");
			return r;
		}
	}
#endif
	/* low power clk config function get */
	vdec->low_power_clk_on = low_power_clk_on_get(vdec->format, 0);
	vdec->low_power_clk_off = low_power_clk_off_get(vdec->format, 0);

	if (vdec_single(vdec) || (vdec_get_debug_flags() & 0x2) ||
		(get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_G12B)) {
		pr_info("enable low power clock for single mode\n");
		vdec_low_power_clk_on_cm(vdec);
		vdec_enable_DMC(vdec);
	}
	p->cma_dev = vdec_core->cma_dev;

	r = vdec_canvas_port_register(vdec);
	if (r < 0) {
		pr_err("fail to register vdec canvas port\n");
		goto error;
	}

	p->vdec_fps_detec = vdec_fps_detec;
	/* todo */
	if (!vdec_dual(vdec)) {
		p->use_vfm_path =
			is_support_no_parser() ?
			vdec_single(vdec) :
			vdec_stream_based(vdec);
	}

	if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5D ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2 ||
		get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_G12A) &&
		(vdec->frame_base_video_path == FRAME_BASE_PATH_DI_V4LVIDEO ||
		vdec->frame_base_video_path == FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE)) {
		single_dmx_new_ptsserv = true;
		p->use_vfm_path = 0;
	}

	if (debugflags & (1 << 29))
		p->is_stream_mode_dv_multi = true;
	else
		p->is_stream_mode_dv_multi = false;

	if (debugflags & 0x4)
		p->use_vfm_path = 1;
	/* vdec_dev_reg.flag = 0; */
	if (vdec->id >= 0)
		id = vdec->id;

	p->prog_only = prog_only;
	vdec->canvas_mode = (vdec->format == VFORMAT_VC1 || !is_v4l) ?
		CANVAS_BLKMODE_32X32 : CANVAS_BLKMODE_LINEAR;
#ifdef FRAME_CHECK
	vdec_frame_check_init(vdec);
	INIT_KFIFO(vdec->avbc_dump_q);
#endif

	/* stream buffer init. */
	if ((!is_v4l && vdec->vbuf.ops && !vdec->master) ||
		(vdec_stream_based(vdec) && is_v4l && (vdec->format == VFORMAT_VC1))) {
		if (vdec_init_stbuf_info(vdec) != 0)
			goto error;
	}

	p->dev = platform_device_register_data(
				&vdec_core->vdec_core_platform_device->dev,
				dev_name,
				id,
				&p, sizeof(struct vdec_s *));

	if (IS_ERR(p->dev)) {
		r = PTR_ERR(p->dev);
		pr_err("vdec: Decoder device %s register failed (%d)\n",
			dev_name, r);

		mutex_lock(&vdec_mutex);
		inited_vcodec_num--;
		mutex_unlock(&vdec_mutex);

		goto error;
	} else if (!p->dev->dev.driver) {
		pr_info("vdec: Decoder device %s driver probe failed.\n",
			dev_name);
		r = -ENODEV;

		goto error;
	}

	if ((p->type == VDEC_TYPE_FRAME_BLOCK) && (p->run == NULL)) {
		r = -ENODEV;
		pr_err("vdec: Decoder device not handled (%s)\n", dev_name);

		mutex_lock(&vdec_mutex);
		inited_vcodec_num--;
		mutex_unlock(&vdec_mutex);

		goto error1;
	}

	if (p->use_vfm_path) {
		vdec->vf_receiver_inst = -1;
		vdec->vfm_map_id[0] = 0;
	} else if (!vdec_dual(vdec) && !vdec->disable_vfm) {
		/* create IONVIDEO instance and connect decoder's
		 * vf_provider interface to it
		 */
		if (!is_support_no_parser() && !single_dmx_new_ptsserv) {
			if (p->type != VDEC_TYPE_FRAME_BLOCK) {
				r = -ENODEV;
				pr_err("vdec: Incorrect decoder type\n");

				mutex_lock(&vdec_mutex);
				inited_vcodec_num--;
				mutex_unlock(&vdec_mutex);

				goto error1;
			}
		}

		if (strncmp("disable", vfm_path, strlen("disable"))) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name, vfm_path);
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path == FRAME_BASE_PATH_IONVIDEO) {
#if 1
			r = ionvideo_assign_map(&vdec->vf_receiver_name,
					&vdec->vf_receiver_inst);
#else
			/*
			 * temporarily just use decoder instance ID as iondriver ID
			 * to solve OMX iondriver instance number check time sequence
			 * only the limitation is we can NOT mix different video
			 * decoders since same ID will be used for different decoder
			 * formats.
			 */
			vdec->vf_receiver_inst = p->dev->id;
			r = ionvideo_assign_map(&vdec->vf_receiver_name,
					&vdec->vf_receiver_inst);
#endif
			if (r < 0) {
				pr_err("IonVideo frame receiver allocation failed.\n");

				mutex_lock(&vdec_mutex);
				inited_vcodec_num--;
				mutex_unlock(&vdec_mutex);

				goto error1;
			}
#ifdef CONFIG_AMLOGIC_IONVIDEO
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				vdec->vf_receiver_name);
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
#endif
		} else if (p->frame_base_video_path ==
				FRAME_BASE_PATH_AMLVIDEO_AMVIDEO) {
			if (vdec_secure(vdec)) {
				snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
					"%s %s", vdec->vf_provider_name,
					"amlvideo amvideo");
			} else {
				if (debug_vdetect)
					snprintf(vdec->vfm_map_chain,
						 VDEC_MAP_NAME_SIZE,
						 "%s vdetect.0 %s",
						 vdec->vf_provider_name,
						 "amlvideo ppmgr deinterlace amvideo");
				else
					snprintf(vdec->vfm_map_chain,
						 VDEC_MAP_NAME_SIZE, "%s %s",
						 vdec->vf_provider_name,
						 "amlvideo ppmgr deinterlace amvideo");
			}
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path ==
				FRAME_BASE_PATH_AMLVIDEO1_AMVIDEO2) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				"aml_video.1 videosync.0 videopip");
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path == FRAME_BASE_PATH_V4L_OSD) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				vdec->vf_receiver_name);
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path == FRAME_BASE_PATH_TUNNEL_MODE) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				"amvideo");
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path == FRAME_BASE_PATH_PIP_TUNNEL_MODE) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				"videosync.0 videopip");
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path == FRAME_BASE_PATH_V4L_VIDEO) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s %s", vdec->vf_provider_name,
				vdec->vf_receiver_name, "amvideo");
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path ==
				FRAME_BASE_PATH_DI_V4LVIDEO) {
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			r = v4lvideo_assign_map(&vdec->vf_receiver_name,
					&vdec->vf_receiver_inst);
#else
			r = -1;
#endif
			 if (r < 0) {
				pr_err("V4lVideo frame receiver allocation failed.\n");
				mutex_lock(&vdec_mutex);
				inited_vcodec_num--;
				mutex_unlock(&vdec_mutex);
				goto error1;
			}
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			if (v4lvideo_add_ppmgr)
				snprintf(postprocess_name, sizeof(postprocess_name),
					"%s ", "ppmgr");
			if (debug_vdetect && (vdec->vf_receiver_inst == 0))
				snprintf(postprocess_name + strlen(postprocess_name), sizeof(postprocess_name),
					 "%s ", "vdetect.0");
			check_di_proc();
			/* 8K remove di */
			if ((vdec->sys_info->width * vdec->sys_info->height > (4096 * 2304))
				|| (!v4lvideo_add_di))
				snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
					"%s %s%s", vdec->vf_provider_name,
					postprocess_name,
					vdec->vf_receiver_name);
			else {
				if ((vdec->vf_receiver_inst == 0)
					&& (max_di_count > 0))
					if (max_di_count == 1)
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s %s%s %s", vdec->vf_provider_name,
							postprocess_name,
							"deinterlace",
							vdec->vf_receiver_name);
					else
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s %s%s %s", vdec->vf_provider_name,
							postprocess_name,
							"dimulti.1",
							vdec->vf_receiver_name);
				else if ((vdec->vf_receiver_inst <
					  max_di_count) &&
					  (vdec->vf_receiver_inst == 1))
					snprintf(vdec->vfm_map_chain,
						 VDEC_MAP_NAME_SIZE,
						 "%s %s %s",
						 vdec->vf_provider_name,
						 "deinterlace",
						 vdec->vf_receiver_name);
				else if (vdec->vf_receiver_inst <
					 max_di_count)
					snprintf(vdec->vfm_map_chain,
						 VDEC_MAP_NAME_SIZE,
						 "%s %s%d %s",
						 vdec->vf_provider_name,
						 "dimulti.",
						 vdec->vf_receiver_inst,
						 vdec->vf_receiver_name);
				else
					snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
						"%s %s", vdec->vf_provider_name,
						vdec->vf_receiver_name);
			}
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
#endif
		} else if (p->frame_base_video_path ==
				FRAME_BASE_PATH_V4LVIDEO) {
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			r = v4lvideo_assign_map(&vdec->vf_receiver_name,
					&vdec->vf_receiver_inst);
#else
			r = -1;
#endif
			if (r < 0) {
				pr_err("V4lVideo frame receiver allocation failed.\n");
				mutex_lock(&vdec_mutex);
				inited_vcodec_num--;
				mutex_unlock(&vdec_mutex);
				goto error1;
			}
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				vdec->vf_receiver_name);
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
#endif
		} else if (p->frame_base_video_path ==
			FRAME_BASE_PATH_DTV_TUNNEL_MODE) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s deinterlace %s", vdec->vf_provider_name,
				"amvideo");
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path ==
			FRAME_BASE_PATH_AMLVIDEO_FENCE) {
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
				"%s %s", vdec->vf_provider_name,
				"amlvideo amvideo");
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path ==
			FRAME_BASE_PATH_V4LVIDEO_FENCE) {
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			r = v4lvideo_assign_map(&vdec->vf_receiver_name,
					&vdec->vf_receiver_inst);
#else
			r = -1;
#endif
			if (r < 0) {
				pr_err("V4lVideo frame receiver allocation failed.\n");
				mutex_lock(&vdec_mutex);
				inited_vcodec_num--;
				mutex_unlock(&vdec_mutex);
				goto error1;
			}
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
					"%s %s", vdec->vf_provider_name,
					vdec->vf_receiver_name);
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
					"vdec-map-%d", vdec->id);
#endif
		} else if (p->frame_base_video_path ==
			FRAME_BASE_PATH_DTV_AMLVIDEO_AMVIDEO) {
			snprintf(vdec->vfm_map_chain,
				 VDEC_MAP_NAME_SIZE, "%s %s",
				 vdec->vf_provider_name,
#ifdef CONFIG_AMLOGIC_V4L_VIDEO
				 "amlvideo deinterlace amvideo");
#else
				 "deinterlace amvideo");
#endif
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
				"vdec-map-%d", vdec->id);
		} else if (p->frame_base_video_path ==
			FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE) {
			if (vdec->mediasync_vfm_dev_id == 0) {
				if (mediasync_add_di) {
					if (mediasync_add_amlvideo2)
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s amlvideo2.0 deinterlace mediasync.0 amvideo",
							vdec->vf_provider_name);
					else
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s deinterlace mediasync.0 amvideo",
							vdec->vf_provider_name);
				} else {
					if (mediasync_add_amlvideo2)
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s amlvideo2.0 mediasync.0 amvideo",
							vdec->vf_provider_name);
					else
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s mediasync.0 amvideo",
							vdec->vf_provider_name);
				}
			}else if (vdec->mediasync_vfm_dev_id == 1) {
				if (mediasync_add_di) {
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s dimulti.1 mediasync.1 videopip",
							vdec->vf_provider_name);
				} else {
						snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
							"%s mediasync.1 videopip",
							vdec->vf_provider_name);
				}
			}
			snprintf(vdec->vfm_map_id, VDEC_MAP_NAME_SIZE,
					"vdec-map-%d", vdec->id);
		}

		if (vfm_map_add(vdec->vfm_map_id,
					vdec->vfm_map_chain) < 0) {
			r = -ENOMEM;
			pr_err("Decoder pipeline map creation failed %s.\n",
				vdec->vfm_map_id);
			vdec->vfm_map_id[0] = 0;

			mutex_lock(&vdec_mutex);
			inited_vcodec_num--;
			mutex_unlock(&vdec_mutex);

			goto error1;
		}

		pr_debug("vfm map %s created\n", vdec->vfm_map_id);

		/*
		 *assume IONVIDEO driver already have a few vframe_receiver
		 * registered.
		 * 1. Call iondriver function to allocate a IONVIDEO path and
		 *    provide receiver's name and receiver op.
		 * 2. Get decoder driver's provider name from driver instance
		 * 3. vfm_map_add(name, "<decoder provider name>
		 *    <iondriver receiver name>"), e.g.
		 *    vfm_map_add("vdec_ion_map_0", "mpeg4_0 iondriver_1");
		 * 4. vf_reg_provider and vf_reg_receiver
		 * Note: the decoder provider's op uses vdec as op_arg
		 *       the iondriver receiver's op uses iondev device as
		 *       op_arg
		 */

	}

	if (vdec->slave != NULL) {
		if (p->frame_base_video_path == FRAME_BASE_PATH_V4LVIDEO_AMLVIDEO) {
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			r = v4lvideo_assign_map(&vdec->vf_receiver_name,
					&vdec->vf_receiver_inst);
#else
			r = -1;
#endif
			if (r < 0) {
				pr_err("V4lVideo frame receiver allocation failed.\n");
				mutex_lock(&vdec_mutex);
				inited_vcodec_num--;
				mutex_unlock(&vdec_mutex);
				goto error1;
			}
#ifdef CONFIG_AMLOGIC_V4L_VIDEO3
			snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
					"%s %s", vdec->vf_provider_name,
					vdec->vf_receiver_name);
#endif
			vfm_map_remove("dvblpath");
			vfm_map_add("dvblpath", vdec->vfm_map_chain);
		} else if (p->frame_base_video_path ==
			FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE) {
			if (vdec->mediasync_vfm_dev_id == 0) {
				snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
						"dvbldec mediasync.0 amvideo");
				vfm_map_remove("dvblpath");
				vfm_map_add("dvblpath", vdec->vfm_map_chain);
			} else if (vdec->mediasync_vfm_dev_id == 1) {
				snprintf(vdec->vfm_map_chain, VDEC_MAP_NAME_SIZE,
						"dvbldec2 mediasync.1 videopip");
				vfm_map_remove("dvblpath2");
				vfm_map_add("dvblpath2", vdec->vfm_map_chain);
			}
		}
	}

#ifndef PXP_DEBUG
	if (!vdec_single(vdec) && !vdec->disable_vfm) {
		vf_reg_provider(&p->vframe_provider);

		vf_notify_receiver(p->vf_provider_name,
			VFRAME_EVENT_PROVIDER_START,
			vdec);

		if (vdec_core->hint_fr_vdec == NULL)
			vdec_core->hint_fr_vdec = vdec;

		if (vdec_core->hint_fr_vdec == vdec) {
			if (p->sys_info->rate != 0) {
				if (!vdec->is_reset) {
					vf_notify_receiver(p->vf_provider_name,
						VFRAME_EVENT_PROVIDER_FR_HINT,
						(void *)
						((unsigned long)
						p->sys_info->rate));
					vdec->fr_hint_state = VDEC_HINTED;
				}
			} else {
				vdec->fr_hint_state = VDEC_NEED_HINT;
			}
		}
	}
#endif
	if (vdec_single(vdec) && !vdec_secure(vdec) && !is_support_secure_remap()) {
		if (!is_support_no_parser())
			tee_config_device_state_lock(DMC_DEV_ID_PARSER, 0);
		tee_config_device_state_lock(DMC_DEV_ID_VDEC, 0);
	}
	p->dolby_meta_with_el = 0;

#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
skip:
#endif
	if (debug & VDEC_DBG_DETAIL_INFO)
		pr_debug("vdec_init, vf_provider_name = %s\n", p->vf_provider_name);

	mutex_lock(&vdec_mutex);
	vdec_core->vdec_resource_status |= BIT(p->frame_base_video_path);
	if (p->frame_base_video_path == FRAME_BASE_PATH_DI_V4LVIDEO) {
		if (p->vf_receiver_inst == 0) {
			vdec_core->vdec_resource_status |= BIT(FRAME_BASE_PATH_DI_V4LVIDEO_0);
		} else if (p->vf_receiver_inst == 1) {
			vdec_core->vdec_resource_status |= BIT(FRAME_BASE_PATH_DI_V4LVIDEO_1);
		} else if (p->vf_receiver_inst == 2) {
			vdec_core->vdec_resource_status |= BIT(FRAME_BASE_PATH_DI_V4LVIDEO_2);
		}
	} else if (p->frame_base_video_path == FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE) {
		if (p->mediasync_vfm_dev_id == 0) {
			vdec_core->vdec_resource_status |= BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_0);
		} else if (p->mediasync_vfm_dev_id == 1) {
			vdec_core->vdec_resource_status |= BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_1);
		}
	}

	if (vdec_dual(vdec) && (!(vdec->port->type & PORT_TYPE_FRAME))) {
		//DV stream mode
		if (vdec->slave)
			vdec_core->inst_cnt++;
	} else {
		//DV frame mode
		vdec_core->inst_cnt++;
	}
	vdec->inst_cnt = vdec_core->inst_cnt;
	mutex_unlock(&vdec_mutex);
	if (debug & VDEC_DBG_DETAIL_INFO)
		pr_debug("vdec_init, inst_cnt = %d, port type 0x%x\n", vdec->inst_cnt, vdec->port->type);

	vdec_input_prepare_bufs(/*prepared buffer for fast playing.*/
		&vdec->input,
		vdec->sys_info->width,
		vdec->sys_info->height);
	/* vdec is now ready to be active */
	vdec_set_status(vdec, VDEC_STATUS_DISCONNECTED);
	return 0;

error1:
	platform_device_unregister(vdec->dev);

error:
#ifdef CONFIG_AMLOGIC_MEDIA_WRAPPER
	if (!(vdec->avbc_mode & (AVBCD_SOFT_KERNEL_MODE | AVBCD_SOFT_USER_MODE | AVBCD_VICP_MODE)))
		vdec_avbc_frame_pool_release(vdec);
#endif

	return r;
}
EXPORT_SYMBOL(vdec_init);

/*
 *Remove the vdec after timeout happens both in vdec_disconnect
 *and platform_device_unregister. Then after, we can release the vdec.
 */
static void vdec_connect_list_force_clear(struct vdec_core_s *core, struct vdec_s *v_ref)
{
	struct vdec_s *vdec, *tmp;
	unsigned long flags;

	mutex_lock(&vdec_mutex);
	flags = vdec_core_lock(core);

	list_for_each_entry_safe(vdec, tmp,
		&core->connected_vdec_list, list) {
		if ((vdec->status == VDEC_STATUS_DISCONNECTED) &&
		    (vdec == v_ref)) {
		    pr_err("%s, vdec = %p, active vdec = %p\n",
				__func__, vdec, core->active_vdec);
			if (v_ref->sched_mask)
				core->sched_mask &= ~v_ref->sched_mask;
			if (core->active_vdec == v_ref)
				core->active_vdec = NULL;
			if (core->active_hevc == v_ref)
				core->active_hevc = NULL;
			if (core->active_hevc_back == v_ref)
				core->active_hevc_back = NULL;
			if (core->last_vdec == v_ref)
				core->last_vdec = NULL;
			if (core->last_hevc == v_ref)
				core->last_hevc = NULL;
			if (core->last_hevc_back == v_ref)
				core->last_hevc_back = NULL;
			if (core->last_run_vdec == v_ref)
				core->last_run_vdec = NULL;
			list_del(&vdec->list);
		}
	}

	vdec_core_unlock(core, flags);
	mutex_unlock(&vdec_mutex);

}

st_userdata *get_vdec_userdata_ctx(void)
{
	return &userdata;
}
EXPORT_SYMBOL(get_vdec_userdata_ctx);

static void vdec_userdata_ctx_release(struct vdec_s *vdec)
{
	int i;
	st_userdata *userdata = get_vdec_userdata_ctx();

	mutex_lock(&userdata->mutex);

	for (i = 0; i < MAX_USERDATA_CHANNEL_NUM; i++) {
		if (userdata->used[i] == 1 && vdec->video_id != 0xffffffff &&
			userdata->id[i] == vdec->video_id) {
			if (vdec_get_debug_flags() & 0x10000000)
				pr_info("ctx_release i: %d userdata.id %d\n",
				i, userdata->id[i]);
			userdata->ready_flag[i] = 0;
			userdata->id[i] = -1;
			userdata->used[i] = 0;
		}
	}

	for (i = 0; i < MAX_USERDATA_CHANNEL_NUM; i++) {
		if (userdata->used[i] == 1)
			break;
	}

	if (i >= MAX_USERDATA_CHANNEL_NUM)
		userdata->set_id_flag = 0;

	mutex_unlock(&userdata->mutex);

	return;
}

static bool is_vdec_dual_core_mode(struct vdec_s *vdec)
{
	if (((vdec->core_mask & CORE_MASK_COMBINE) == 0) &&
		(vdec->core_mask & CORE_MASK_HEVC_BACK))
		return true;
	else
		return false;
}

static bool vdec_inactive_core_reset(struct vdec_s * vdec)
{
	struct vdec_core_s *core = vdec_core;
	int idle_mask;

	mutex_lock(&vdec_mutex);
	idle_mask = vdec->core_mask & (~core->sched_mask);

	if (idle_mask) {
		if ((idle_mask & CORE_MASK_VDEC_1)
			&& (vdec_core->power_ref_count[VDEC_1])) {
				vdec_reset_core(vdec);
		}
		if (vdec_core->power_ref_count[VDEC_HEVC]) {
			if (is_support_dual_core() && is_vdec_dual_core_mode(vdec)) {
				if (idle_mask & CORE_MASK_HEVC_FRONT)
					amhevc_reset_f();

				if (idle_mask & CORE_MASK_HEVC_BACK)
					amhevc_reset_b();
			} else {
				if (idle_mask & CORE_MASK_HEVC)
					hevc_reset_core(vdec);
			}
		}
	}
	mutex_unlock(&vdec_mutex);

	usleep_range(10, 20);

	return false;
}

/* vdec_create/init/release/destroy are applied to both dual running decoders
 */
void vdec_release(struct vdec_s *vdec)
{
	u32 wcount = 0;

	//trace_vdec_release(vdec);/*DEBUG_TMP*/
#ifdef VDEC_DEBUG_SUPPORT
	if (step_mode) {
		pr_info("VDEC_DEBUG: in step_mode, wait release\n");
		while (step_mode)
			udelay(10);
		pr_info("VDEC_DEBUG: step_mode is clear\n");
	}
#endif
	/* When release, userspace systemctl need this duration 0 event */
	vdec_frame_rate_uevent(0);
	vdec_disconnect(vdec);

#ifndef PXP_DEBUG
	if (!vdec->disable_vfm && vdec->vframe_provider.name) {
		if (!vdec_single(vdec)) {
			if (vdec_core->hint_fr_vdec == vdec
			&& vdec->fr_hint_state == VDEC_HINTED)
				vf_notify_receiver(
					vdec->vf_provider_name,
					VFRAME_EVENT_PROVIDER_FR_END_HINT,
					NULL);
			vdec->fr_hint_state = VDEC_NO_NEED_HINT;
		}
		vf_unreg_provider(&vdec->vframe_provider);
	}
#endif
	if (vdec_core->vfm_vdec == vdec)
		vdec_core->vfm_vdec = NULL;

	if (vdec_core->hint_fr_vdec == vdec)
		vdec_core->hint_fr_vdec = NULL;

	if (vdec->vf_receiver_inst >= 0) {
		if (vdec->vfm_map_id[0]) {
			vfm_map_remove(vdec->vfm_map_id);
			vdec->vfm_map_id[0] = 0;
		}
	}

	while ((vdec->irq_cnt > vdec->irq_thread_cnt) || (is_post_task_busy(vdec))) {
		/*
		 * Wait at most 2000 ms.
		 * In suspend scenario, the system may disable thread_fn,
		 * thus can NOT always waiting the thread_fn happen
		 */
		if (++wcount > 1000)
			break;
		if ((wcount & 0xff) == 0)
			pr_debug("%s timeout %d, vdec[%px]: %lld > %lld, task busy %d\n",__func__, wcount,
				vdec, vdec->irq_cnt, vdec->irq_thread_cnt, is_post_task_busy(vdec));
		usleep_range(1000, 2000);
	}

	vdec_fps_clear(vdec->id);

	vdec_inactive_core_reset(vdec);

	if (atomic_read(&vdec_core->vdec_nr) == 1) {
		vdec_disable_DMC(vdec);
		vdec_set_vf_dur(0);
		vdec_set_mmu_copy_flag(false);
		vdec_core->enable_sched_priority = false;
		clear_mc_loaded_info();
	}

	platform_device_unregister(vdec->dev);
#ifdef FRAME_CHECK
	vdec_frame_check_exit(vdec);
#endif

	/*Check if the vdec still in connected list, if yes, delete it*/
	vdec_connect_list_force_clear(vdec_core, vdec);

	if (vdec->vbuf.ops && !vdec->master)
		vdec->vbuf.ops->release(&vdec->vbuf);

	vdec_userdata_ctx_release(vdec);

	vdec_avbc_frame_pool_release(vdec);

	pr_info("vdec_release instance %p, total %d\n", vdec,
		atomic_read(&vdec_core->vdec_nr));

	mutex_lock(&vdec_mutex);
	if (vdec->frame_base_video_path == FRAME_BASE_PATH_DI_V4LVIDEO) {
		if (vdec->vf_receiver_inst == 0) {
			vdec_core->vdec_resource_status &= ~BIT(FRAME_BASE_PATH_DI_V4LVIDEO_0);
		} else if (vdec->vf_receiver_inst == 1) {
			vdec_core->vdec_resource_status &= ~BIT(FRAME_BASE_PATH_DI_V4LVIDEO_1);
		} else if (vdec->vf_receiver_inst == 2) {
			vdec_core->vdec_resource_status &= ~BIT(FRAME_BASE_PATH_DI_V4LVIDEO_2);
		}
	} else if (vdec->frame_base_video_path == FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE) {
		if (vdec->mediasync_vfm_dev_id == 0) {
			vdec_core->vdec_resource_status &= ~BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_0);
		} else if (vdec->mediasync_vfm_dev_id == 1) {
			vdec_core->vdec_resource_status &= ~BIT(FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_1);
		}
	}
	vdec_core->vdec_resource_status &= ~BIT(vdec->frame_base_video_path);
	mutex_unlock(&vdec_mutex);
	vdec_destroy(vdec);

	mutex_lock(&vdec_mutex);
	inited_vcodec_num--;
	mutex_unlock(&vdec_mutex);

}
EXPORT_SYMBOL(vdec_release);

/* For dual running decoders, vdec_reset is only called with master vdec.
 */
int vdec_reset(struct vdec_s *vdec)
{
	//trace_vdec_reset(vdec); /*DEBUG_TMP*/

	vdec_disconnect(vdec);

	if (!vdec->disable_vfm) {
		if (vdec->vframe_provider.name)
			vf_unreg_provider(&vdec->vframe_provider);

		if ((vdec->slave) && (vdec->slave->vframe_provider.name))
			vf_unreg_provider(&vdec->slave->vframe_provider);
	}

	if (vdec->reset) {
		vdec->reset(vdec);
		if (vdec->slave)
			vdec->slave->reset(vdec->slave);
	}
	dec_time_stat_reset = 1;
	vdec->mc_loaded = 0;/*clear for reload firmware*/
	vdec_input_release(&vdec->input, false);

	vdec_input_init(&vdec->input, vdec);

	vdec_input_prepare_bufs(&vdec->input, vdec->sys_info->width,
		vdec->sys_info->height);

	if (!vdec->disable_vfm) {
		vf_reg_provider(&vdec->vframe_provider);
		vf_notify_receiver(vdec->vf_provider_name,
				VFRAME_EVENT_PROVIDER_START, vdec);

		if (vdec->slave) {
			vf_reg_provider(&vdec->slave->vframe_provider);
			vf_notify_receiver(vdec->slave->vf_provider_name,
				VFRAME_EVENT_PROVIDER_START, vdec->slave);
			vdec->slave->mc_loaded = 0;/*clear for reload firmware*/
		}
	}

	vdec_connect(vdec);

	return 0;
}
EXPORT_SYMBOL(vdec_reset);

int vdec_v4l2_reset(struct vdec_s *vdec, int flag)
{
	if (flag != 2) {
		vdec->reset_input_flag = true;
		if (!vdec->disable_vfm) {
			if (vdec->vframe_provider.name)
				vf_unreg_provider(&vdec->vframe_provider);

			if ((vdec->slave) && (vdec->slave->vframe_provider.name))
				vf_unreg_provider(&vdec->slave->vframe_provider);
		}

		if (vdec->reset) {
			vdec->reset(vdec);
			if (vdec->slave)
				vdec->slave->reset(vdec->slave);
		}
		dec_time_stat_reset = 1;
		vdec->mc_loaded = 0;/*clear for reload firmware*/

		if (vdec_stream_based(vdec) && vdec->format == VFORMAT_VC1) {
			if (vdec->vbuf.ops)
				vdec->vbuf.ops->reset(&vdec->vbuf);

			return 0;
		}

		if (input_stream_based(&vdec->input)) {
			vdec->input.swap_valid = false;
			vdec->input.swap_needed = false;
			if (vdec->vbuf.ops)
				vdec->vbuf.ops->release(&vdec->vbuf);
			pr_info("%s: get_wp %lx, get_rp %lx, buf_start %lx\n", __func__,
				vdec->vbuf.buf_wp, vdec->vbuf.buf_rp, vdec->vbuf.buf_start);
		}

		vdec_input_release(&vdec->input, false);

		vdec_input_init(&vdec->input, vdec);

		vdec_input_prepare_bufs(&vdec->input, vdec->sys_info->width,
			vdec->sys_info->height);

		if (!vdec->disable_vfm) {
			vf_reg_provider(&vdec->vframe_provider);
			vf_notify_receiver(vdec->vf_provider_name,
					VFRAME_EVENT_PROVIDER_START, vdec);

			if (vdec->slave) {
				vf_reg_provider(&vdec->slave->vframe_provider);
				vf_notify_receiver(vdec->slave->vf_provider_name,
					VFRAME_EVENT_PROVIDER_START, vdec->slave);
				vdec->slave->mc_loaded = 0;/*clear for reload firmware*/
			}
		}
	} else {
		vdec->reset_input_flag = false;
		if (vdec->reset) {
			vdec->reset(vdec);
			if (vdec->slave)
				vdec->slave->reset(vdec->slave);
		}
	}

	return 0;
}
EXPORT_SYMBOL(vdec_v4l2_reset);

void vdec_free_cmabuf(void)
{
	mutex_lock(&vdec_mutex);

	/*if (inited_vcodec_num > 0) {
		mutex_unlock(&vdec_mutex);
		return;
	}*/
	mutex_unlock(&vdec_mutex);
}

void vdec_core_request(struct vdec_s *vdec, unsigned long mask)
{
	unsigned long flags = 0;

	vdec->core_mask |= mask;

	if (vdec->slave)
		vdec->slave->core_mask |= mask;
	if (vdec_core->parallel_dec == 1) {
		flags = vdec_core_lock(vdec_core);
		if (mask & CORE_MASK_VDEC_1)
			vdec_core->vdec_cnt++;
		if (mask & CORE_MASK_HEVC)
			vdec_core->hevc_cnt++;
		if (mask & CORE_MASK_HEVC_BACK)
			vdec_core->hevcb_cnt++;
		if (mask & CORE_MASK_COMBINE)
			vdec_core->vdec_combine_flag++;
		if (mask & CORE_MASK_AVBCD_SOFT)
			vdec_core->avbcd_cnt++;

		vdec_core->power_ref_mask |= (vdec->core_mask & (~CORE_MASK_COMBINE));
		vdec_core_unlock(vdec_core, flags);
		if (debug & 0x8)
			pr_info("%s: vdec_combine_flag %d\n",
				__func__, vdec_core->vdec_combine_flag);
	}

}
EXPORT_SYMBOL(vdec_core_request);

int vdec_core_release(struct vdec_s *vdec, unsigned long mask)
{
	unsigned long flags = 0;

	vdec->core_mask &= ~mask;

	if (vdec->slave)
		vdec->slave->core_mask &= ~mask;
	if (vdec_core->parallel_dec == 1) {
		flags = vdec_core_lock(vdec_core);
		if (mask & CORE_MASK_VDEC_1)
			vdec_core->vdec_cnt--;
		if (mask & CORE_MASK_HEVC)
			vdec_core->hevc_cnt--;
		if (mask & CORE_MASK_HEVC_BACK)
			vdec_core->hevcb_cnt--;
		if (mask & CORE_MASK_AVBCD_SOFT)
			vdec_core->avbcd_cnt--;

		if (vdec_core->vdec_cnt == 0)
			vdec_core->power_ref_mask &= (~CORE_MASK_VDEC_1);
		if (vdec_core->hevc_cnt == 0)
			vdec_core->power_ref_mask &= (~CORE_MASK_HEVC);
		if (vdec_core->hevcb_cnt == 0)
			vdec_core->power_ref_mask &= (~CORE_MASK_HEVC_BACK);
		if (vdec_core->avbcd_cnt == 0)
			vdec_core->power_ref_mask &= (~CORE_MASK_AVBCD_SOFT);

		if (mask & CORE_MASK_COMBINE)
			vdec_core->vdec_combine_flag--;
		vdec_core_unlock(vdec_core, flags);
		if (debug & 0x8)
			pr_info("%s: vdec_combine_flag %d\n",
				__func__, vdec_core->vdec_combine_flag);
	}
	return 0;
}
EXPORT_SYMBOL(vdec_core_release);

bool vdec_core_with_input(unsigned long mask)
{
	enum vdec_type_e type;

	for (type = VDEC_1; type < VDEC_MAX; type++) {
		if ((mask & (1 << type)) && cores_with_input[type])
			return true;
	}

	return false;
}

bool vdec_core_with_back_core(unsigned long mask)
{
	enum vdec_type_e type;

	for (type = VDEC_1; type < VDEC_MAX; type++) {
		if ((mask & (1 << type)) && !cores_with_input[type])
			return true;
	}

	return false;
}

void vdec_core_finish_run(struct vdec_s *vdec, unsigned long mask)
{
	unsigned long i;
	unsigned long t = mask;

	mutex_lock(&vdec_mutex);

	if (vdec_frame_based(vdec))
		vdec_low_power_clock_off(vdec);

	while (t) {
		i = __ffs(t);
		clear_bit(i, &vdec->active_mask);
		t &= ~(1 << i);
	}

	if (vdec->active_mask == 0) {
		vdec_set_status(vdec, VDEC_STATUS_CONNECTED);
		wake_up_interruptible(&vdec->idle_wait);
	}

	mutex_unlock(&vdec_mutex);
}
EXPORT_SYMBOL(vdec_core_finish_run);
/*
 * find what core resources are available for vdec
 */
static unsigned long vdec_schedule_mask(struct vdec_s *vdec,
	unsigned long active_mask)
{
	unsigned long mask = vdec->core_mask &
		~CORE_MASK_COMBINE;

	if (vdec->core_mask & CORE_MASK_COMBINE) {
		/* combined cores must be granted together */
		if ((mask & ~active_mask) == mask)
			return mask;
		else
			return 0;
	} else {
		if ((vdec_core->vdec_combine_flag != 0) && (active_mask != 0)) {
			return 0;
		} else {
			return mask & ~vdec->sched_mask & ~active_mask;
		}
	}
}

/*
 *Decoder callback
 * Each decoder instance uses this callback to notify status change, e.g. when
 * decoder finished using HW resource.
 * a sample callback from decoder's driver is following:
 *
 *        if (hw->vdec_cb) {
 *            vdec_set_next_status(vdec, VDEC_STATUS_CONNECTED);
 *            hw->vdec_cb(vdec, hw->vdec_cb_arg);
 *        }
 */
static void vdec_callback(struct vdec_s *vdec, void *data, int mask)
{
	struct vdec_core_s *core = (struct vdec_core_s *)data;

#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	vdec_profile(vdec, VDEC_PROFILE_EVENT_CB, mask);
#endif
	if (debug & 0x8)
		pr_info("%s:%d mask = 0x%x\n", __func__, vdec->id, mask);

	up(&core->sem);
}

static irqreturn_t vdec_isr(int irq, void *dev_id)
{
	struct vdec_isr_context_s *c =
		(struct vdec_isr_context_s *)dev_id;
	struct vdec_s *vdec = vdec_core->last_vdec;
	irqreturn_t ret = IRQ_HANDLED;

	if (vdec_core->parallel_dec == 1) {
		if (irq == vdec_core->isr_context[VDEC_IRQ_0].irq)
			vdec = vdec_core->active_hevc;
		else if (irq == vdec_core->isr_context[VDEC_IRQ_1].irq)
			vdec = vdec_core->active_vdec;
		else if (irq == vdec_core->isr_context[ASSIST_MAILBOX_IRQ0].irq)
			vdec = vdec_core->active_hevc_back;
		else
			vdec = NULL;
	}

	if (c->dev_isr) {
		ret = c->dev_isr(irq, c->dev_id);
		goto isr_done;
	}

	if ((c != &vdec_core->isr_context[VDEC_IRQ_0]) &&
	    (c != &vdec_core->isr_context[VDEC_IRQ_1]) &&
	    (c != &vdec_core->isr_context[ASSIST_MAILBOX_IRQ0])) {
#if 0
		pr_warn("vdec interrupt w/o a valid receiver\n");
#endif
		goto isr_done;
	}

	if (!vdec) {
#if 0
		pr_warn("vdec interrupt w/o an active instance running. core = %p\n",
			core);
#endif
		goto isr_done;
	}

	if ((c == &vdec_core->isr_context[VDEC_IRQ_0]) ||
	    (c == &vdec_core->isr_context[VDEC_IRQ_1])) {
		if (!vdec->irq_handler) {
#if 0
			pr_warn("vdec instance has no irq handle.\n");
#endif
			goto  isr_done;
		}

		ret = vdec->irq_handler(vdec, c->index);
	} else if (c == &vdec_core->isr_context[ASSIST_MAILBOX_IRQ0]) {
		if (!vdec->back_irq_handler) {
			goto  isr_done;
		}

		ret = vdec->back_irq_handler(vdec, c->index);
	}
isr_done:
	if (vdec && ret == IRQ_WAKE_THREAD) {
		if (irq == vdec_core->isr_context[VDEC_IRQ_0].irq)
			vdec->irq_cnt++;
		else if (irq == vdec_core->isr_context[VDEC_IRQ_1].irq)
			vdec->irq_cnt++;
		else if (irq == vdec_core->isr_context[ASSIST_MAILBOX_IRQ0].irq)
			vdec->back_irq_cnt++;
	}

	return ret;
}

static irqreturn_t vdec_thread_isr(int irq, void *dev_id)
{
	struct vdec_isr_context_s *c =
		(struct vdec_isr_context_s *)dev_id;
	struct vdec_s *vdec = vdec_core->last_vdec;
	irqreturn_t ret = IRQ_HANDLED;

	if (vdec_core->parallel_dec == 1) {
		if (irq == vdec_core->isr_context[VDEC_IRQ_0].irq)
			vdec = vdec_core->active_hevc;
		else if (irq == vdec_core->isr_context[VDEC_IRQ_1].irq)
			vdec = vdec_core->active_vdec;
		else if (irq == vdec_core->isr_context[ASSIST_MAILBOX_IRQ0].irq)
			vdec = vdec_core->active_hevc_back;
		else
			vdec = NULL;
	}

	if (c->dev_threaded_isr) {
		ret = c->dev_threaded_isr(irq, c->dev_id);
		goto thread_isr_done;
	}
	if (!vdec)
		goto thread_isr_done;

	if ((c == &vdec_core->isr_context[VDEC_IRQ_0]) ||
		(c == &vdec_core->isr_context[VDEC_IRQ_1])) {
		if (!vdec->threaded_irq_handler)
			goto thread_isr_done;
		ret = vdec->threaded_irq_handler(vdec, c->index);
	} else if (c == &vdec_core->isr_context[ASSIST_MAILBOX_IRQ0]) {
		if (!vdec->back_threaded_irq_handler)
			goto thread_isr_done;
		ret = vdec->back_threaded_irq_handler(vdec, c->index);
	}
thread_isr_done:
	if (vdec) {
		if (irq == vdec_core->isr_context[VDEC_IRQ_0].irq)
			vdec->irq_thread_cnt++;
		else if (irq == vdec_core->isr_context[VDEC_IRQ_1].irq)
			vdec->irq_thread_cnt++;
		else if (irq == vdec_core->isr_context[ASSIST_MAILBOX_IRQ0].irq)
			vdec->back_irq_thread_cnt++;
	}
	return ret;
}

static irqreturn_t scatter_map_empty_isr(int irq, void *dev_id)
{
	u32 data32 = READ_VREG(HEVC_SCATTER_CONTROL);
	u32 map_wp = SCATTER_GET_WP(HEVC_SCATTER_CONTROL);
	u32 map_rp = SCATTER_GET_RP(HEVC_SCATTER_CONTROL);
	u32 parser_status = READ_VREG(HEVC_PARSER_INT_STATUS);
	u32 map_empty_status = (parser_status & (1 << 8));
	if ((data32 & 0x1) && map_empty_status) {
		WRITE_VREG(HEVC_PARSER_INT_STATUS, map_empty_status); //disable map empty interrupt
		pr_info("%s in SCATTER_CONTROL:0x%x, PARSER_INT_STATUS:(old 0x%x, new 0x%x) map_wp:%d map_rp:%d\n",
			__func__, data32, parser_status, READ_VREG(HEVC_PARSER_INT_STATUS), map_wp, map_rp);
	}

	return IRQ_HANDLED;
}

static irqreturn_t axi_monitor_isr(int irq, void *dev_id)
{
	return dec_axi_monitor_isr();
}

int vdec_check_rec_num_enough(struct vdec_s *vdec) {

	if (vdec->vbuf.use_ptsserv == SINGLE_PTS_SERVER_DECODER_LOOKUP) {
		return (pts_get_rec_num(PTS_TYPE_VIDEO,
					vdec->input.total_rd_count) >= 2);
	} else {
		u64 total_rd_count = vdec->input.total_rd_count;

		if (vdec->input.target == VDEC_INPUT_TARGET_VLD) {
			//total_rd_count -= vdec->input.start;
			/*just like use ptsserv, alway return true*/
			return 1;
		}
		if ((get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T5D ||
			get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_TXHD2 ||
			get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_G12A) &&
			(vdec->frame_base_video_path == FRAME_BASE_PATH_DI_V4LVIDEO ||
			vdec->frame_base_video_path == FRAME_BASE_PATH_DTV_TUNNEL_MEDIASYNC_MODE)) {
			return ptsserver_check_rec_num_enough((vdec->pts_server_id & 0xff), total_rd_count);
		} else {
			if ((total_rd_count >= vdec->vbuf.last_offset[0]) &&
				(total_rd_count - vdec->vbuf.last_offset[0] < 0x80000000))
				return 0;
			else if ((total_rd_count >= vdec->vbuf.last_offset[1]) &&
				(total_rd_count - vdec->vbuf.last_offset[1] < 0x80000000))
				return 0;
			return 1;
		}
	}
}

unsigned long vdec_ready_to_run(struct vdec_s *vdec, unsigned long mask)
{
	unsigned long ready_mask = 0;
	struct vdec_input_s *input = &vdec->input;
	unsigned long input_data_mask = 0;
	struct vdec_core_s *core = vdec_core;
	bool check_run_ready = true;

	if (vdec->shutdown_flag) {
		usleep_range(100000, 200000);
		return false;
	}

#ifdef VDEC_DEBUG_SUPPORT
	inc_profi_count(mask, vdec->ready_to_run_count);
#endif

	if (debug & 0x8)
		pr_info("%s:%d start, mask = 0x%lx\n", __func__, vdec->id, mask);

	if (vdec->next_status == VDEC_STATUS_DISCONNECTED)
		return 0;

	if ((vdec->status != VDEC_STATUS_CONNECTED) &&
		(vdec->status != VDEC_STATUS_ACTIVE) && (vdec->next_status != VDEC_STATUS_DISCONNECTED))
		return 0;

	/* Wait the matching irq_thread finished */
	if (((mask == CORE_MASK_VDEC_1) || (mask == CORE_MASK_HEVC)) &&
		(vdec->irq_cnt > vdec->irq_thread_cnt)) {
		core->run_flag |= DECODER_ON_PROCESS;
		goto error_handle;
	} else if ((mask == CORE_MASK_HEVC_BACK) &&
		(vdec->back_irq_cnt > vdec->back_irq_thread_cnt)) {
		core->run_flag |= DECODER_ON_PROCESS;
		goto error_handle;
	} else if ((vdec->irq_cnt > vdec->irq_thread_cnt) &&
		(vdec->back_irq_cnt > vdec->back_irq_thread_cnt)) {
		core->run_flag |= DECODER_ON_PROCESS;
		goto error_handle;
	}

	if (!vdec->run_ready) {
		core->run_flag |= VDEC_NOT_READY;
		goto error_handle;
	}

	/* when crc32 error, block at error frame */
	if (vdec->vfc.err_crc_block) {
		core->run_flag |= VDEC_NOT_READY;
		goto error_handle;
	}

	if ((vdec->slave || vdec->master) &&
		(vdec->sched == 0)) {
		goto error_handle;
	}
#ifdef VDEC_DEBUG_SUPPORT
	inc_profi_count(mask, vdec->check_count);
#endif

	if (vdec->post_avbcd_task)
		vdec->post_avbcd_task(vdec);

	if (vdec_core_with_back_core(mask) &&
		(!(vdec->core_mask & CORE_MASK_COMBINE))) {
		if (vdec->check_input_data)
			input_data_mask = vdec->check_input_data(vdec, mask);
		if (debug & 0x8)
			pr_info("%s:%d input_data_mask 0x%lx ready_mask = 0x%lx, mask = 0x%lx\n",
				__func__, vdec->id, input_data_mask, ready_mask, mask);
		if (input_data_mask) {
			ready_mask |= mask_back_core(mask);
		}
	}

	if (vdec_core_with_input(mask)) {
		/* check frame based input underrun */
		if ((input  && !input->eos && input_frame_based(input)
			&& (!vdec_input_next_chunk(input)))) {
#ifdef VDEC_DEBUG_SUPPORT
			inc_profi_count(mask & (~ready_mask), vdec->input_underrun_count);
#endif
			if (ready_mask)
				check_run_ready = false;
			else
				return false;
		}

		/* check streaming prepare level threshold if not EOS */
		if (input && input_stream_based(input) && !input->eos) {
			u32 rp, wp, level;
			if (vdec->is_scatter_input_mode) {
				level = scatter_input_get_data_level(vdec->scatter_input_ctx,
							scatter_input_get_wp(vdec->scatter_input_ctx),
							scatter_input_get_shift_byte(vdec->scatter_input_ctx));
			} else {
				rp = STBUF_READ(&vdec->vbuf, get_rp);
				wp = STBUF_READ(&vdec->vbuf, get_wp);
				if (wp < rp)
					level = input->size + wp - rp;
				else
					level = wp - rp;
			}
			if (debug & 0x8)
				pr_info("%s:%d level 0x%x ready_mask = 0x%lx, mask = 0x%lx\n",
					__func__, vdec->id, level, ready_mask, mask);

			if (level == 0) {
				vdec->need_more_data |= VDEC_NEED_MORE_DATA;
				if (ready_mask)
					check_run_ready = false;
				else
					return false;
			}
			if (!vdec->is_scatter_input_mode) {
				if ((level < input->prepare_level) &&
					!vdec_check_rec_num_enough(vdec)) {
					vdec->need_more_data |= VDEC_NEED_MORE_DATA;
#ifdef VDEC_DEBUG_SUPPORT
					inc_profi_count(mask & (~ready_mask), vdec->input_underrun_count);
					if (step_mode & 0x200) {
						if ((step_mode & 0xff) == vdec->id) {
							step_mode |= 0xff;
							return mask;
						}
					}
#endif
					if (ready_mask)
						check_run_ready = false;
					else
						return false;

				} else if (level > input->prepare_level)
					vdec->need_more_data &= ~VDEC_NEED_MORE_DATA;
			}
		}
	}

	if (step_mode) {
		if ((step_mode & 0xff) != vdec->id)
			return 0;
		step_mode |= 0xff; /*VDEC_DEBUG_SUPPORT*/
	}

	if (debug & 0x8)
		pr_info("%s:%d ready_mask = 0x%lx, mask = 0x%lx, check_run_ready %d\n",
			__func__, vdec->id, ready_mask, mask, check_run_ready);

	if (vdec_frame_based(vdec)) {
		int vdec_stuck_state = VDEC_NORMAL;
		char * vdec_stuck_state_name[] = {
			"VDEC_NORMAL",      "VDEC_FRONT_SLOW",
			"VDEC_BACK_SLOW",   "VDEC_NO_INPUT"
		};
		if ((mask == CORE_MASK_HEVC || mask == CORE_MASK_VDEC_1) &&
			!(check_run_ready && vdec->input.have_frame_num == 0)) {
			if (vdec->front_run2cb_time > rate_time_avg_threshold_hi && vdec->back_irq_cnt != 0) {
				vdec_stuck_state = VDEC_FRONT_SLOW;
			}
			if (vdec->front_run2cb_time > rate_time_avg_threshold_hi && vdec->back_irq_cnt == 0)
				vdec_stuck_state = VDEC_FRONT_SLOW;
		} else if (mask == CORE_MASK_HEVC_BACK &&
			vdec->back_run2cb_time > rate_time_avg_threshold_hi) {
			vdec_stuck_state = VDEC_BACK_SLOW;
		} else if (check_run_ready &&
			vdec->input.have_frame_num == 0) {
			vdec_stuck_state = VDEC_NO_INPUT;
		}
		if (vdec_get_debug() & VDEC_DBG_STUCK_STATE_DEBUG) {
			if (vdec_stuck_state != VDEC_NORMAL)
				pr_info("The reason for the lag is %s", vdec_stuck_state_name[vdec_stuck_state]);
		}
		ATRACE_COUNTER(vdec->vdec_stuck_state_name, vdec_stuck_state);
	}
	/*step_mode &= ~0xff; not work for id of 0, removed*/

	//if (mask & ~CORE_MASK_HEVC_BACK)
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	vdec_profile(vdec, VDEC_PROFILE_EVENT_CHK_RUN_READY, mask);
#endif
	if ((mask & ~CORE_MASK_HEVC_BACK) && check_run_ready) {
		unsigned long tmp_mask = 0;
		tmp_mask = vdec->run_ready(vdec, (mask & ~CORE_MASK_HEVC_BACK));
		if (debug & 0x8)
			pr_info("%s:%d run_ready tmp_mask = 0x%lx\n",
				__func__, vdec->id, tmp_mask);
		if (tmp_mask == 0xffffffff) {
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
			vdec_profile(vdec, VDEC_PROFILE_EVENT_WAIT_BACK_CORE, mask);
#endif
			tmp_mask = 0;
		} else if (tmp_mask == PRE_LEVEL_NOT_ENOUGH) {
			tmp_mask = 0;
			vdec->need_more_data |= VDEC_NEED_MORE_DATA;
		}
		ready_mask |= tmp_mask & mask;
	}
	if ((debug & VDEC_DBG_DUAL_CORE_DEBUG) &&
		(!(vdec->core_mask & CORE_MASK_COMBINE))) {
		if (core->sched_mask & (CORE_MASK_HEVC_BACK | CORE_MASK_HEVC))
			ready_mask = 0;
		if (ready_mask == (CORE_MASK_HEVC_BACK | CORE_MASK_HEVC))
			ready_mask = CORE_MASK_HEVC_BACK;
	}

	if (!(vdec->core_mask & CORE_MASK_COMBINE) && (core->vdec_combine_flag != 0)) {
		if ((ready_mask & CORE_MASK_HEVC_BACK) && (ready_mask & CORE_MASK_HEVC)) {
			ready_mask &= CORE_MASK_HEVC_BACK;
		}
	}

#ifdef VDEC_DEBUG_SUPPORT
	if (ready_mask != mask)
		inc_profi_count(ready_mask ^ mask, vdec->not_run_ready_count);
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
	if (ready_mask)
		vdec_profile(vdec, VDEC_PROFILE_EVENT_RUN_READY, ready_mask);
#endif
	if (debug & 0x8)
		pr_info("%s:%d ready_mask = 0x%lx, mask = 0x%lx, core->stream_buff_flag 0x%lx\n",
			__func__, vdec->id, ready_mask, mask, core->stream_buff_flag);

	vdec_low_power_clk_on_cm(vdec);

	return ready_mask;
error_handle:
	return 0;
}

/* bridge on/off vdec's interrupt processing to vdec core */
static void vdec_route_interrupt(struct vdec_s *vdec, unsigned long mask,
	bool enable)
{
	enum vdec_type_e type;

	for (type = VDEC_1; type < VDEC_MAX; type++) {
		if (mask & (1 << type)) {
			struct vdec_isr_context_s *c =
				&vdec_core->isr_context[cores_int[type]];
			if (enable)
				c->vdec = vdec;
			else if (c->vdec == vdec)
				c->vdec = NULL;
		}
	}
}

/*
 * Set up secure protection for each decoder instance running.
 * Note: The operation from REE side only resets memory access
 * to a default policy and even a non_secure type will still be
 * changed to secure type automatically when secure source is
 * detected inside TEE.
 * Perform need_more_data checking and set flag is decoder
 * is not consuming data.
 */
#define DMC_DEV_TYPE_NON_SECURE        0
#define DMC_DEV_TYPE_SECURE            1

void vdec_prepare_run(struct vdec_s *vdec, unsigned long mask)
{
	struct vdec_input_s *input = &vdec->input;
	int secure = (vdec_secure(vdec)) ? DMC_DEV_TYPE_SECURE :
			DMC_DEV_TYPE_NON_SECURE;
	bool front_back_mode = is_vdec_dual_core_mode(vdec);

	vdec_route_interrupt(vdec, mask, true);

	if (!is_support_secure_remap()) {
		if (vdec_stream_based(vdec) && !vdec_secure(vdec))
			tee_config_device_state_lock(DMC_DEV_ID_PARSER, 0);

		if (input->target == VDEC_INPUT_TARGET_VLD) {
			tee_config_device_state_lock(DMC_DEV_ID_VDEC, secure);

			if (is_support_dual_core()) {
				if (mask & CORE_MASK_HEVC_BACK)
					tee_config_device_state_lock(DMC_DEV_ID_HEVC_B, secure);
			} else {
				if (mask & CORE_MASK_HEVC)
					tee_config_device_state_lock(DMC_DEV_ID_HEVC, secure);
			}
		} else if (input->target == VDEC_INPUT_TARGET_HEVC) {
			if (is_support_dual_core()) {
				if (mask & CORE_MASK_HEVC) {
					tee_config_device_state_lock(DMC_DEV_ID_HEVC, secure);
					if (!front_back_mode)
						tee_config_device_state_lock(DMC_DEV_ID_HEVC_B, secure);
				}
				if (mask & CORE_MASK_HEVC_BACK)
					tee_config_device_state_lock(DMC_DEV_ID_HEVC_B, secure);
			} else {
				if (mask & CORE_MASK_HEVC)
					tee_config_device_state_lock(DMC_DEV_ID_HEVC, secure);
			}
		}
	}

	if (!vdec_core_with_input(mask))
		return;

	if (vdec_stream_based(vdec) &&
		((vdec->need_more_data & VDEC_NEED_MORE_DATA_RUN) &&
		(vdec->need_more_data & VDEC_NEED_MORE_DATA_DIRTY) == 0)) {
		vdec->need_more_data |= VDEC_NEED_MORE_DATA;
	}

	vdec->need_more_data |= VDEC_NEED_MORE_DATA_RUN;
	vdec->need_more_data &= ~VDEC_NEED_MORE_DATA_DIRTY;
}

static struct vdec_s * vdec_get_last_vdec(int format)
{
	if (vdec_core->vdec_combine_flag > 0)
		return vdec_core->last_run_vdec;

	if (format == VDEC_1)
		return vdec_core->last_vdec;
	else if (format == VDEC_HEVC)
		return vdec_core->last_hevc;
	else if (format == VDEC_HEVCB)
		return vdec_core->last_hevc_back;
	else
		return NULL;
}

static void check_core_run_flag(void)
{
	struct vdec_core_s *core = vdec_core;

	if ((core->run_flag & DECODER_ON_PROCESS) ||
		(core->run_flag & VDEC_NOT_READY)) {
		if (debug & 8)
			pr_info("vdec_up, vdec_core\n");
		up(&core->sem);
	}
}

static void vdec_set_last_vdec(struct vdec_s *vdec, int format)
{
	struct vdec_s *tmp_vdec = vdec_core->last_run_vdec;

	if (format == VDEC_1)
		vdec_core->last_vdec = vdec;
	else if (format == VDEC_HEVC)
		vdec_core->last_hevc = vdec;
	else if (format == VDEC_HEVCB)
		vdec_core->last_hevc_back = vdec;

	vdec_core->last_run_vdec = vdec;
	if (!(vdec->core_mask & CORE_MASK_COMBINE) && (vdec_core->vdec_combine_flag != 0)
		&& (format == VDEC_HEVCB)) {
		vdec_core->last_run_vdec = tmp_vdec;
	}
}

/* struct vdec_core_shread manages all decoder instance in active list. When
 * a vdec is added into the active list, it can onlt be in two status:
 * VDEC_STATUS_CONNECTED(the decoder does not own HW resource and ready to run)
 * VDEC_STATUS_ACTIVE(the decoder owns HW resources and is running).
 * Removing a decoder from active list is only performed within core thread.
 * Adding a decoder into active list is performed from user thread.
 */
static int vdec_core_thread(void *data)
{
	struct vdec_core_s *core = (struct vdec_core_s *)data;
	struct sched_param param = {.sched_priority = MAX_RT_PRIO/2};
	unsigned long flags;
	int i;
	u64 thread_start_timestamp = 0;
	u64 run_start_timestamp = 0;
	int priority = 0;

	sched_setscheduler(current, SCHED_FIFO, &param);

	allow_signal(SIGTERM);

	while (down_interruptible(&core->sem) == 0) {
		struct vdec_s *vdec, *tmp, *worker;
		unsigned long sched_mask = 0;
		LIST_HEAD(disconnecting_list);
		ATRACE_COUNTER("0.vdec_thread", 1);
		if (kthread_should_stop())
			break;
		mutex_lock(&vdec_mutex);

		thread_start_timestamp = vdec_get_us_time_system();
		if (debug & 0x8)
			pr_info("%s:vdec_thread start\n", __func__);

		vdec_core->run_flag = 0;

		/* clean up previous active vdec's input */
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			unsigned long mask = vdec->sched_mask &
				(vdec->active_mask ^ vdec->sched_mask);

			vdec_route_interrupt(vdec, mask, false);

#ifdef VDEC_DEBUG_SUPPORT
			update_profi_clk_stop(vdec, mask, get_current_clk());
#endif
			/*
			 * If decoder released some core resources (mask), then
			 * check if these core resources are associated
			 * with any input side and do input clean up accordingly
			 */
			if (vdec_core_with_input(mask)) {
				struct vdec_input_s *input = &vdec->input;
				while (!list_empty(
					&input->vframe_chunk_list)) {
					struct vframe_chunk_s *chunk =
						vdec_input_next_chunk(input);
					if (chunk && (chunk->flag &
						VFRAME_CHUNK_FLAG_CONSUMED))
						vdec_input_release_chunk(input,
							chunk);
					else
						break;
				}

				vdec_save_input_context(vdec);
			}

			vdec->sched_mask &= ~mask;
			core->sched_mask &= ~mask;
			if (debug & 0x8)
				pr_info("%s:%d mask 0x%lx, vdec sched_mask 0x%lx, core sched_mask 0x%lx\n",
					__func__, vdec->id, mask, vdec->sched_mask, core->sched_mask);
		}
		vdec_update_buff_status();
		/*
		 *todo:
		 * this is the case when the decoder is in active mode and
		 * the system side wants to stop it. Currently we rely on
		 * the decoder instance to go back to VDEC_STATUS_CONNECTED
		 * from VDEC_STATUS_ACTIVE by its own. However, if for some
		 * reason the decoder can not exist by itself (dead decoding
		 * or whatever), then we may have to add another vdec API
		 * to kill the vdec and release its HW resource and make it
		 * become inactive again.
		 * if ((core->active_vdec) &&
		 * (core->active_vdec->status == VDEC_STATUS_DISCONNECTED)) {
		 * }
		 */

		/* check disconnected decoders */
		flags = vdec_core_lock(vdec_core);
		list_for_each_entry_safe(vdec, tmp,
			&core->connected_vdec_list, list) {
			if ((vdec->status == VDEC_STATUS_CONNECTED) &&
			    (vdec->next_status == VDEC_STATUS_DISCONNECTED)) {
				if (core->parallel_dec == 1) {
					if (vdec_core->active_hevc == vdec)
						vdec_core->active_hevc = NULL;
					if (vdec_core->active_vdec == vdec)
						vdec_core->active_vdec = NULL;
					if (vdec_core->active_hevc_back == vdec)
						vdec_core->active_hevc_back = NULL;
					if (vdec_core->last_run_vdec == vdec)
						vdec_core->last_run_vdec = NULL;
				}
				if (core->last_vdec == vdec)
					core->last_vdec = NULL;
				if (core->last_hevc == vdec)
					core->last_hevc = NULL;
				if (core->last_hevc_back == vdec)
					core->last_hevc_back = NULL;
				if (core->last_run_vdec == vdec)
					core->last_run_vdec = NULL;
				list_move(&vdec->list, &disconnecting_list);
			}
		}
		vdec_core_unlock(vdec_core, flags);
		mutex_unlock(&vdec_mutex);

		for (priority = 0; priority <= vdec_core->max_priority; priority++) {
			for (i = VDEC_MAX - 1; i >= VDEC_1; i--) {
				if (debug & 0x8)
					pr_info("%s:i:%d core sched_mask 0x%lx\n",
						__func__, i, core->sched_mask);
				if (!cores_used[i] || (core->sched_mask & (1 << i))) {
					vdec = NULL;
					continue;
				}

				/* elect next vdec to be scheduled */
				if (core->vdec_combine_flag != 0)
					vdec = core->last_run_vdec;
				else
					vdec = vdec_get_last_vdec(i);
				if (vdec) {
					mutex_lock(&vdec_mutex);
					vdec = list_entry(vdec->list.next, struct vdec_s, list);
					list_for_each_entry_from(vdec, &core->connected_vdec_list, list) {
						sched_mask = vdec_schedule_mask(vdec, core->sched_mask);

						if (core->vdec_combine_flag == 0)
							sched_mask &= (1 << i);

						if (debug & 0x8)
							pr_info("%s id:%d vdec sched_mask 0x%lx, sched_mask 0x%lx\n",
								__func__, vdec->id, vdec->sched_mask, sched_mask);

						if (!(sched_mask))
							continue;

						sched_mask = vdec_ready_to_run(vdec, sched_mask);
						if (sched_mask) {
							if (!vdec_core->enable_sched_priority ||
								vdec->sched_priority == priority) {
								break;
							} else
								continue;
						}
					}
					mutex_unlock(&vdec_mutex);
					if (&vdec->list == &core->connected_vdec_list) {
						vdec = NULL;
					}

					if (vdec)
						break;
				}

				if (!vdec) {
					mutex_lock(&vdec_mutex);

					/* search from beginning */
					list_for_each_entry(vdec, &core->connected_vdec_list, list) {
						struct vdec_s *last_vdec;
						sched_mask = vdec_schedule_mask(vdec, core->sched_mask);

						if (core->vdec_combine_flag == 0)
							sched_mask &= (1 << i);

						if (debug & 0x8)
							pr_info("%s id:%d vdec sched_mask 0x%lx, sched_mask 0x%lx\n",
								__func__, vdec->id, vdec->sched_mask, sched_mask);

						if (core->vdec_combine_flag != 0)
							last_vdec = core->last_run_vdec;
						else
							last_vdec = vdec_get_last_vdec(i);

						if ((vdec == last_vdec) &&
							(vdec_core->enable_sched_priority == 0)) {
							if (!sched_mask) {
								vdec = NULL;
								break;
							}

							sched_mask = vdec_ready_to_run(vdec, sched_mask);
							if (!sched_mask) {
								vdec = NULL;
							}
							break;
						}

						if (!sched_mask)
							continue;

						sched_mask = vdec_ready_to_run(vdec, sched_mask);
						if (sched_mask) {
							if (!vdec_core->enable_sched_priority ||
								vdec->sched_priority == priority) {
								break;
							} else
								continue;
						}
					}
					mutex_unlock(&vdec_mutex);

					if (&vdec->list == &core->connected_vdec_list) {
						vdec = NULL;
					}

					if (vdec)
						break;
				}
			}

			if (vdec)
				break;
		}

		worker = vdec;

		if (vdec) {
			unsigned long mask = sched_mask;
			unsigned long i;

			/* setting active_mask should be atomic.
			 * it can be modified by decoder driver callbacks.
			 */
			mutex_lock(&vdec_mutex);
			while (sched_mask) {
				i = __ffs(sched_mask);
				set_bit(i, &vdec->active_mask);
				vdec_set_last_vdec(vdec, i);
				sched_mask &= ~(1 << i);
			}

			/* vdec's sched_mask is only set from core thread */
			vdec->sched_mask |= mask;
			if (debug & 2) {
				vdec->mc_loaded = 0;/*alway reload firmware*/
				vdec->mc_back_loaded = 0;
			}
			vdec_set_status(vdec, VDEC_STATUS_ACTIVE);

			//mutex with inactive core reset
			core->sched_mask |= mask;
			mutex_unlock(&vdec_mutex);

			if (core->parallel_dec == 1)
				vdec_save_active_hw(vdec, mask);
#ifdef CONFIG_AMLOGIC_MEDIA_MULTI_DEC
			vdec_profile(vdec, VDEC_PROFILE_EVENT_RUN, mask);
#endif
			vdec_prepare_run(vdec, mask);
#ifdef VDEC_DEBUG_SUPPORT
			inc_profi_count(mask, vdec->run_count);
			update_profi_clk_run(vdec, mask, get_current_clk());
#endif
			ATRACE_COUNTER("0.vdec_run_id", vdec->id);
			ATRACE_COUNTER("0.vdec_run_mask", mask);
			run_start_timestamp = vdec_get_us_time_system();
			vdec->run(vdec, mask, vdec_callback, core);
			if (debug & 0x8)
				pr_info("%s:vdec_thread run id:%d, mask 0x%lx core sched_mask 0x%lx, time %lld, power_ref_mask 0x%lx\n", __func__, vdec->id, mask,
					core->sched_mask, vdec_get_us_time_system() - run_start_timestamp, core->power_ref_mask);
			ATRACE_COUNTER("0.vdec_thread_thread_time", vdec_get_us_time_system() - run_start_timestamp);

			/* we have some cores scheduled, keep working until
			 * all vdecs are checked with no cores to schedule
			 */
			if (core->parallel_dec == 1) {
				if (vdec_core->vdec_combine_flag == 0)
					up(&core->sem);
			} else
				up(&core->sem);
		}

		/* remove disconnected decoder from active list */
		list_for_each_entry_safe(vdec, tmp, &disconnecting_list, list) {
			list_del(&vdec->list);
			vdec_set_status(vdec, VDEC_STATUS_DISCONNECTED);
			/*core->last_vdec = NULL;*/
			complete(&vdec->inactive_done);
		}

		/* if there is no new work scheduled and nothing
		 * is running, sleep 20ms
		 */
		if (core->parallel_dec == 1) {
			unsigned long tmp_flag = core->stream_buff_flag & (~CORE_MASK_COMBINE);
			unsigned long rem_mask = core->sched_mask ^ core->power_ref_mask;
			bool comb_flag = (core->stream_buff_flag & CORE_MASK_COMBINE) ? true : false;

			if ((!worker) &&
				(atomic_read(&vdec_core->vdec_nr) > 0) &&
				(rem_mask != CORE_MASK_HEVC_BACK) &&
				(((!comb_flag) && (tmp_flag & rem_mask)) ||
				(comb_flag && (rem_mask == tmp_flag)))) {
				ATRACE_COUNTER("0.vdec_sleep", 1);
				usleep_range(1000, 2000);
				up(&core->sem);
				ATRACE_COUNTER("0.vdec_sleep", 0);
			}
		} else if ((!worker) && (!core->sched_mask) && (atomic_read(&vdec_core->vdec_nr) > 0)) {
			usleep_range(1000, 2000);
			up(&core->sem);
		}
		if (debug & 0x8)
			pr_info("%s:vdec_thread end, run_flag %ld, time %lld\n", __func__, core->run_flag,
				vdec_get_us_time_system() - thread_start_timestamp);
		ATRACE_COUNTER("0.vdec_thread_thread_time", vdec_get_us_time_system() - thread_start_timestamp);

		if ((!worker) && (core->run_flag != 0)) {
			check_core_run_flag();
		}

		ATRACE_COUNTER("0.vdec_thread", 0);
	}

	return 0;
}

#if 1				/* MESON_CPU_TYPE >= MESON_CPU_TYPE_MESON8 */
void vdec_power_reset(void)
{
	/* enable vdec1 isolation */
	WRITE_AOREG(AO_RTI_GEN_PWR_ISO0,
		READ_AOREG(AO_RTI_GEN_PWR_ISO0) | 0xc0);
	/* power off vdec1 memories */
	WRITE_VREG(DOS_MEM_PD_VDEC, 0xffffffffUL);
	/* vdec1 power off */
	WRITE_AOREG(AO_RTI_GEN_PWR_SLEEP0,
		READ_AOREG(AO_RTI_GEN_PWR_SLEEP0) | 0xc);

	if (has_vdec2()) {
		/* enable vdec2 isolation */
		WRITE_AOREG(AO_RTI_GEN_PWR_ISO0,
			READ_AOREG(AO_RTI_GEN_PWR_ISO0) | 0x300);
		/* power off vdec2 memories */
		WRITE_VREG(DOS_MEM_PD_VDEC2, 0xffffffffUL);
		/* vdec2 power off */
		WRITE_AOREG(AO_RTI_GEN_PWR_SLEEP0,
			READ_AOREG(AO_RTI_GEN_PWR_SLEEP0) | 0x30);
	}

	if (has_hdec()) {
		/* enable hcodec isolation */
		WRITE_AOREG(AO_RTI_GEN_PWR_ISO0,
			READ_AOREG(AO_RTI_GEN_PWR_ISO0) | 0x30);
		/* power off hcodec memories */
		WRITE_VREG(DOS_MEM_PD_HCODEC, 0xffffffffUL);
		/* hcodec power off */
		WRITE_AOREG(AO_RTI_GEN_PWR_SLEEP0,
			READ_AOREG(AO_RTI_GEN_PWR_SLEEP0) | 3);
	}

	if (has_hevc_vdec()) {
		/* enable hevc isolation */
		WRITE_AOREG(AO_RTI_GEN_PWR_ISO0,
			READ_AOREG(AO_RTI_GEN_PWR_ISO0) | 0xc00);
		/* power off hevc memories */
		WRITE_VREG(DOS_MEM_PD_HEVC, 0xffffffffUL);
		/* hevc power off */
		WRITE_AOREG(AO_RTI_GEN_PWR_SLEEP0,
			READ_AOREG(AO_RTI_GEN_PWR_SLEEP0) | 0xc0);
	}
}
EXPORT_SYMBOL(vdec_power_reset);

static void vdec_hw_reg_init(enum vdec_type_e core)
{
	if (core == VDEC_HEVC)
		hevcd_mpp_tbl_data_init();
}

void vdec_poweron(enum vdec_type_e core)
{
	if (core >= VDEC_MAX)
		return;

	if (is_vdec_hevc_combine() && (core == VDEC_1)) {
		core = VDEC_HEVC;
	}

	mutex_lock(&vdec_mutex);

	vdec_core->power_ref_count[core]++;
	if (vdec_core->power_ref_count[core] > 1) {
		mutex_unlock(&vdec_mutex);
		return;
	}

	if (vdec_on(core)) {
		mutex_unlock(&vdec_mutex);
		return;
	}

	vdec_core->pm->power_on(vdec_core->cma_dev, core);

	vdec_hw_reg_init(core);

	mutex_unlock(&vdec_mutex);
}
EXPORT_SYMBOL(vdec_poweron);

void vdec_poweroff(enum vdec_type_e core)
{
	if (core >= VDEC_MAX)
		return;

	if (is_vdec_hevc_combine() && (core == VDEC_1)) {
		core = VDEC_HEVC;
	}

	mutex_lock(&vdec_mutex);
	if (vdec_core->power_ref_count[core] == 0) {
		mutex_unlock(&vdec_mutex);
		return;
	}

	vdec_core->power_ref_count[core]--;
	if (vdec_core->power_ref_count[core] > 0) {
		mutex_unlock(&vdec_mutex);
		return;
	}

	vdec_core->pm->power_off(vdec_core->cma_dev, core);

	mutex_unlock(&vdec_mutex);
}
EXPORT_SYMBOL(vdec_poweroff);

bool vdec_on(enum vdec_type_e core)
{
	if (is_vdec_hevc_combine() && (core == VDEC_1)) {
		core = VDEC_HEVC;
	}
	return vdec_core->pm->power_state(vdec_core->cma_dev, core);
}
EXPORT_SYMBOL(vdec_on);

#elif 0				/* MESON_CPU_TYPE >= MESON_CPU_TYPE_MESON6TVD */
void vdec_poweron(enum vdec_type_e core)
{
	ulong flags;

	spin_lock_irqsave(&lock, flags);

	if (core == VDEC_1) {
		/* vdec1 soft reset */
		WRITE_VREG(DOS_SW_RESET0, 0xfffffffc);
		WRITE_VREG(DOS_SW_RESET0, 0);
		/* enable vdec1 clock */
		vdec_clock_enable();
		/* reset DOS top registers */
		WRITE_VREG(DOS_VDEC_MCRCC_STALL_CTRL, 0);
	} else if (core == VDEC_2) {
		/* vdec2 soft reset */
		WRITE_VREG(DOS_SW_RESET2, 0xffffffff);
		WRITE_VREG(DOS_SW_RESET2, 0);
		/* enable vdec2 clock */
		vdec2_clock_enable();
		/* reset DOS top registers */
		WRITE_VREG(DOS_VDEC2_MCRCC_STALL_CTRL, 0);
	} else if (core == VDEC_HCODEC) {
		/* hcodec soft reset */
		WRITE_VREG(DOS_SW_RESET1, 0xffffffff);
		WRITE_VREG(DOS_SW_RESET1, 0);
		/* enable hcodec clock */
		hcodec_clock_enable();
	}

	spin_unlock_irqrestore(&lock, flags);
}

void vdec_poweroff(enum vdec_type_e core)
{
	ulong flags;

	spin_lock_irqsave(&lock, flags);

	if (core == VDEC_1) {
		/* disable vdec1 clock */
		vdec_clock_off();
	} else if (core == VDEC_2) {
		/* disable vdec2 clock */
		vdec2_clock_off();
	} else if (core == VDEC_HCODEC) {
		/* disable hcodec clock */
		hcodec_clock_off();
	}

	spin_unlock_irqrestore(&lock, flags);
}

bool vdec_on(enum vdec_type_e core)
{
	bool ret = false;

	if (core == VDEC_1) {
		if (READ_HHI_REG(HHI_VDEC_CLK_CNTL) & 0x100)
			ret = true;
	} else if (core == VDEC_2) {
		if (READ_HHI_REG(HHI_VDEC2_CLK_CNTL) & 0x100)
			ret = true;
	} else if (core == VDEC_HCODEC) {
		if (READ_HHI_REG(HHI_VDEC_CLK_CNTL) & 0x1000000)
			ret = true;
	}

	return ret;
}
#endif

int vdec_source_changed(int format, int width, int height, int fps)
{
	/* todo: add level routines for clock adjustment per chips */
	int ret = -1;
	static int on_setting;

	if (on_setting > 0)
		return ret;/*on changing clk,ignore this change*/

	if (vdec_source_get(VDEC_1) == width * height * fps)
		return ret;


	on_setting = 1;
	ret = vdec_source_changed_for_clk_set(format, width, height, fps);
	if (debug & VDEC_DBG_DETAIL_INFO)
		pr_debug("vdec1 video changed to %d x %d %d fps clk->%dMHZ\n",
			width, height, fps, vdec_clk_get(VDEC_1));
	on_setting = 0;
	return ret;

}
EXPORT_SYMBOL(vdec_source_changed);

void vdec_reset_core(struct vdec_s *vdec)
{
	dec_pipeline_idle_ctrl(vdec, VDEC_INPUT_TARGET_VLD, 0);

	/*
	 * 2: assist
	 * 3: vld_reset
	 * 4: vld_part_reset
	 * 5: vfifo reset
	 * 6: iqidct
	 * 7: mc
	 * 8: dblk
	 * 9: pic_dc
	 * 10: psc
	 * 11: mcpu
	 * 12: ccpu
	 * 13: ddr
	 * 14: afifo
	 */
	WRITE_VREG(DOS_SW_RESET0, (1<<3)|(1<<4)|(1<<5)|(1<<6)|(1<<7)|(1<<8)|(1<<9));
	WRITE_VREG(DOS_SW_RESET0, 0);

	// clear mmu config
	if ((vdec && (vdec->core_mask & CORE_MASK_HEVC) == 0) ||
		is_vdec_hevc_combine()) {
		CLEAR_VREG_MASK(VDEC_ASSIST_MMC_CTRL1, 1 << 3);
		CLEAR_VREG_MASK(MDEC_PIC_DC_MUX_CTRL, 1 << 31);
		WRITE_VREG(MDEC_EXTIF_CFG1, 0);
	}

	dec_pipeline_idle_ctrl(vdec, VDEC_INPUT_TARGET_VLD, 1);
}
EXPORT_SYMBOL(vdec_reset_core);

void hevc_mmu_dma_check(struct vdec_s *vdec)
{
	ulong timeout;
	u32 data;
	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_G12A)
		return;
	timeout = jiffies + HZ/100;
	while (1) {
		data  = READ_VREG(HEVC_CM_CORE_STATUS);
		if ((data & 0x1) == 0)
			break;
		if (time_after(jiffies, timeout)) {
			if (debug & 0x10)
				pr_info(" %s sao mmu dma idle\n", __func__);
			break;
		}
	}
	/*disable sao mmu dma */
	CLEAR_VREG_MASK(HEVC_SAO_MMU_DMA_CTRL, 1 << 0);
	timeout = jiffies + HZ/100;
	while (1) {
		data  = READ_VREG(HEVC_SAO_MMU_DMA_STATUS);
		if ((data & 0x1))
			break;
		if (time_after(jiffies, timeout)) {
			if (debug & 0x10)
				pr_err("%s sao mmu dma timeout, num_buf_used = 0x%x\n",
				__func__, (READ_VREG(HEVC_SAO_MMU_STATUS) >> 16));
			break;
		}
	}
}
EXPORT_SYMBOL(hevc_mmu_dma_check);

static void hevc_auto_clk_gate_disable(void)
{
	/* hevc top auto-cg disable */
	WRITE_VREG(HEVC_ASSIST_AUTO_CG_DISABLE, 0xffffffff);

	/* hevc parser auto-cg disable */
	WRITE_VREG(HEVC_PARSER_CORE_CONTROL,
			READ_VREG(HEVC_PARSER_CORE_CONTROL) | 0xffffc000);

	/* hevc mpred auto-cg disable */
	WRITE_VREG(HEVC_MPRED_CTRL1,
			READ_VREG(HEVC_MPRED_CTRL1) | 0x1000000);
	/*WRITE_VREG(HEVC_MPRED_CTRL9,
			READ_VREG(HEVC_MPRED_CTRL9) | 0xfff0000);*/
	//Need to modify the HEVC_MPRED_REF_NUM register in ucode

	/* hevc iqit auto-cg disable */
	WRITE_VREG(HEVC_IQIT_CLK_RST_CTRL, (1 << 2));

	/* hevc ipp auto-cg disable */
	WRITE_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG,
			READ_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG) | 0x4003ff00);

	/* hevc mpp auto-cg disable */
	WRITE_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG,
			READ_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG) | 0xa00000ff);
	WRITE_VREG(HEVCD_MPP_SUB_DYNCLKGATE_CONFIG, 0xffffffff);

	/* hevc mcr auto-cg disable */
	WRITE_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG,
			READ_VREG(HEVCD_IPP_DYNCLKGATE_CONFIG) | 0x17f00000);

	/* hevc lpf auto-cg disable */
	WRITE_VREG(HEVC_DBLK_CFGC,
			READ_VREG(HEVC_DBLK_CFGC) | 0xffff0000);

	/* hevc ow auto-cg disable */
	WRITE_VREG(HEVC_SAO_CTRL1,
			READ_VREG(HEVC_SAO_CTRL1) | 0x20000000);
}

void hevc_reset_core(struct vdec_s *vdec)
{
	int cpu_type = get_cpu_major_id();

	WRITE_VREG(HEVC_STREAM_CONTROL, 0);

	dec_pipeline_idle_ctrl(vdec, VDEC_INPUT_TARGET_HEVC, 0);

	if (vdec == NULL || input_frame_based(vdec))
		WRITE_VREG(HEVC_STREAM_CONTROL, 0);

	WRITE_VREG(HEVC_SAO_MMU_RESET_CTRL,
			READ_VREG(HEVC_SAO_MMU_RESET_CTRL) | 1);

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
		(1<<3)|(1<<4)|(1<<8)|(1<<10)|(1<<11)|
		(1<<12)|(1<<13)|(1<<14)|(1<<15)|
		(1<<17)|(1<<18)|(1<<19)|(1<<24)|(1<<26));
	WRITE_VREG(DOS_SW_RESET3, 0);

	dos_wait_status(HEVC_WRRSP_LMEM, 0xfff, 0);

	WRITE_VREG(HEVC_SAO_MMU_RESET_CTRL,
			READ_VREG(HEVC_SAO_MMU_RESET_CTRL) & (~1));

	if (cpu_type == AM_MESON_CPU_MAJOR_ID_TL1 && is_meson_rev_b())
		cpu_type = AM_MESON_CPU_MAJOR_ID_G12B;

	if (cpu_type >= AM_MESON_CPU_MAJOR_ID_T6X) {
		reset_control_assert(vdec_core->hevc_reset);
		reset_control_deassert(vdec_core->hevc_reset);
	} else {
		switch (cpu_type) {
		case AM_MESON_CPU_MAJOR_ID_G12B:
			WRITE_RESET_REG((RESET7_REGISTER_LEVEL),
					READ_RESET_REG(RESET7_REGISTER_LEVEL) & (~((1<<13)|(1<<14))));
			WRITE_RESET_REG((RESET7_REGISTER_LEVEL),
					READ_RESET_REG((RESET7_REGISTER_LEVEL)) | ((1<<13)|(1<<14)));
			break;
		case AM_MESON_CPU_MAJOR_ID_G12A:
		case AM_MESON_CPU_MAJOR_ID_SM1:
		case AM_MESON_CPU_MAJOR_ID_TL1:
		case AM_MESON_CPU_MAJOR_ID_TM2:
		case AM_MESON_CPU_MAJOR_ID_T5:
		case AM_MESON_CPU_MAJOR_ID_T5D:
		case AM_MESON_CPU_MAJOR_ID_T5W:
		case AM_MESON_CPU_MAJOR_ID_TXHD2:
			WRITE_RESET_REG((RESET7_REGISTER_LEVEL),
					READ_RESET_REG(RESET7_REGISTER_LEVEL) & (~((1<<13))));
			WRITE_RESET_REG((RESET7_REGISTER_LEVEL),
					READ_RESET_REG((RESET7_REGISTER_LEVEL)) | ((1<<13)));
			break;
		case AM_MESON_CPU_MAJOR_ID_SC2:
		case AM_MESON_CPU_MAJOR_ID_S4:
		case AM_MESON_CPU_MAJOR_ID_S4D:
			WRITE_RESET_REG(P_RESETCTRL_RESET5_LEVEL,
					READ_RESET_REG(P_RESETCTRL_RESET5_LEVEL) & (~((1<<1)|(1<<12)|(1<<13))));
			WRITE_RESET_REG(P_RESETCTRL_RESET5_LEVEL,
					READ_RESET_REG(P_RESETCTRL_RESET5_LEVEL) | ((1<<1)|(1<<12)|(1<<13)));
			break;
		case AM_MESON_CPU_MAJOR_ID_T5M:
		case AM_MESON_CPU_MAJOR_ID_T6D:
			WRITE_RESET_REG((P_RESETCTRL_RESET6_LEVEL),
					READ_RESET_REG(P_RESETCTRL_RESET6_LEVEL) & (~(1<<1)));
			WRITE_RESET_REG((P_RESETCTRL_RESET6_LEVEL),
					READ_RESET_REG((P_RESETCTRL_RESET6_LEVEL)) | (1<<1));
			break;
		case AM_MESON_CPU_MAJOR_ID_S7:
		case AM_MESON_CPU_MAJOR_ID_S7D:
		case AM_MESON_CPU_MAJOR_ID_S6:
			WRITE_RESET_REG(P_RESETCTRL_RESET5_LEVEL,
					READ_RESET_REG(P_RESETCTRL_RESET5_LEVEL) & (~(1<<12)));
			WRITE_RESET_REG(P_RESETCTRL_RESET5_LEVEL,
					READ_RESET_REG(P_RESETCTRL_RESET5_LEVEL) | (1<<12));
			break;
		case AM_MESON_CPU_MAJOR_ID_S1A:
			WRITE_RESET_REG(P_RESETCTRL_RESET5_LEVEL,
					READ_RESET_REG(P_RESETCTRL_RESET5_LEVEL) & (~((1<<1)|(1<<5))));
			WRITE_RESET_REG(P_RESETCTRL_RESET5_LEVEL,
					READ_RESET_REG(P_RESETCTRL_RESET5_LEVEL) | ((1<<1)|(1<<5)));
			break;
		case AM_MESON_CPU_MAJOR_ID_GXLX4:
		case AM_MESON_CPU_MAJOR_ID_T6W:
			reset_control_assert(vdec_core->hevc_reset);
			reset_control_deassert(vdec_core->hevc_reset);
			break;
		default:
#if 0
	//todo
			if (is_use_std_reset_if())
				pr_warn("warn: no inited reset ctrl interface\n");
#endif
			break;
		}
	}
	dec_pipeline_idle_ctrl(vdec, VDEC_INPUT_TARGET_HEVC, 1);

	vdec_low_power_clk_on_cm(vdec);
	if (vdec_get_debug() & VDEC_DBG_AUTO_CLK_GATE_DISABLE) {
		hevc_auto_clk_gate_disable();
	}
	hw_axi_monitor_config();
}
EXPORT_SYMBOL(hevc_reset_core);

int vdec2_source_changed(int format, int width, int height, int fps)
{
	int ret = -1;
	static int on_setting;

	if (has_vdec2()) {
		/* todo: add level routines for clock adjustment per chips */
		if (on_setting != 0)
			return ret;/*on changing clk,ignore this change*/

		if (vdec_source_get(VDEC_2) == width * height * fps)
			return ret;

		on_setting = 1;
		ret = vdec_source_changed_for_clk_set(format,
					width, height, fps);
		pr_debug("vdec2 video changed to %d x %d %d fps clk->%dMHZ\n",
			width, height, fps, vdec_clk_get(VDEC_2));
		on_setting = 0;
		return ret;
	}
	return 0;
}
EXPORT_SYMBOL(vdec2_source_changed);

int hevc_source_changed(int format, int width, int height, int fps)
{
	/* todo: add level routines for clock adjustment per chips */
	int ret = -1;
	static int on_setting;

	if (on_setting != 0)
		return ret;/*on changing clk,ignore this change*/

	if (vdec_source_get(VDEC_HEVC) == width * height * fps)
		return ret;

	on_setting = 1;
	ret = vdec_source_changed_for_clk_set(format, width, height, fps);
	pr_debug("hevc video changed to %d x %d %d fps clk->%dMHZ\n",
			width, height, fps, vdec_clk_get(VDEC_HEVC));
	on_setting = 0;

	return ret;
}
EXPORT_SYMBOL(hevc_source_changed);

static struct am_reg am_risc[] = {
	{"MSP", 0x300},
	{"MPSR", 0x301},
	{"MCPU_INT_BASE", 0x302},
	{"MCPU_INTR_GRP", 0x303},
	{"MCPU_INTR_MSK", 0x304},
	{"MCPU_INTR_REQ", 0x305},
	{"MPC-P", 0x306},
	{"MPC-D", 0x307},
	{"MPC_E", 0x308},
	{"MPC_W", 0x309},
	{"CSP", 0x320},
	{"CPSR", 0x321},
	{"CCPU_INT_BASE", 0x322},
	{"CCPU_INTR_GRP", 0x323},
	{"CCPU_INTR_MSK", 0x324},
	{"CCPU_INTR_REQ", 0x325},
	{"CPC-P", 0x326},
	{"CPC-D", 0x327},
	{"CPC_E", 0x328},
	{"CPC_W", 0x329},
	{"AV_SCRATCH_0", 0x09c0},
	{"AV_SCRATCH_1", 0x09c1},
	{"AV_SCRATCH_2", 0x09c2},
	{"AV_SCRATCH_3", 0x09c3},
	{"AV_SCRATCH_4", 0x09c4},
	{"AV_SCRATCH_5", 0x09c5},
	{"AV_SCRATCH_6", 0x09c6},
	{"AV_SCRATCH_7", 0x09c7},
	{"AV_SCRATCH_8", 0x09c8},
	{"AV_SCRATCH_9", 0x09c9},
	{"AV_SCRATCH_A", 0x09ca},
	{"AV_SCRATCH_B", 0x09cb},
	{"AV_SCRATCH_C", 0x09cc},
	{"AV_SCRATCH_D", 0x09cd},
	{"AV_SCRATCH_E", 0x09ce},
	{"AV_SCRATCH_F", 0x09cf},
	{"AV_SCRATCH_G", 0x09d0},
	{"AV_SCRATCH_H", 0x09d1},
	{"AV_SCRATCH_I", 0x09d2},
	{"AV_SCRATCH_J", 0x09d3},
	{"AV_SCRATCH_K", 0x09d4},
	{"AV_SCRATCH_L", 0x09d5},
	{"AV_SCRATCH_M", 0x09d6},
	{"AV_SCRATCH_N", 0x09d7},
};

static ssize_t amrisc_regs_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	struct am_reg *regs = am_risc;
	int rsize = sizeof(am_risc) / sizeof(struct am_reg);
	int i;
	unsigned int val;
	ssize_t ret;

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M8) {
		mutex_lock(&vdec_mutex);
		if (!vdec_on(VDEC_1)) {
			mutex_unlock(&vdec_mutex);
			pbuf += sprintf(pbuf, "amrisc is power off\n");
			ret = pbuf - buf;
			return ret;
		}
	} else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M6) {
		/*TODO:M6 define */
		/*
		 *  switch_mod_gate_by_type(MOD_VDEC, 1);
		 */
		amports_switch_gate("vdec", 1);
	}
	pbuf += sprintf(pbuf, "amrisc registers show:\n");
	for (i = 0; i < rsize; i++) {
		val = READ_VREG(regs[i].offset);
		pbuf += sprintf(pbuf, "%s(%#x)\t:%#x(%d)\n",
				regs[i].name, regs[i].offset, val, val);
	}
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M8)
		mutex_unlock(&vdec_mutex);
	else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M6) {
		/*TODO:M6 define */
		/*
		 *  switch_mod_gate_by_type(MOD_VDEC, 0);
		 */
		amports_switch_gate("vdec", 0);
	}
	ret = pbuf - buf;
	return ret;
}

static ssize_t dump_trace_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	int i;
	char *pbuf = buf;
	ssize_t ret;
	u16 *trace_buf = kmalloc(debug_trace_num * 2, GFP_KERNEL);

	if (!trace_buf) {
		pbuf += sprintf(pbuf, "No Memory bug\n");
		ret = pbuf - buf;
		return ret;
	}
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M8) {
		mutex_lock(&vdec_mutex);
		if (!vdec_on(VDEC_1)) {
			mutex_unlock(&vdec_mutex);
			kfree(trace_buf);
			pbuf += sprintf(pbuf, "amrisc is power off\n");
			ret = pbuf - buf;
			return ret;
		}
	} else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M6) {
		/*TODO:M6 define */
		/*
		 *  switch_mod_gate_by_type(MOD_VDEC, 1);
		 */
		amports_switch_gate("vdec", 1);
	}
	pr_info("dump trace steps:%d start\n", debug_trace_num);
	i = 0;
	while (i <= debug_trace_num - 16) {
		trace_buf[i] = READ_VREG(MPC_E);
		trace_buf[i + 1] = READ_VREG(MPC_E);
		trace_buf[i + 2] = READ_VREG(MPC_E);
		trace_buf[i + 3] = READ_VREG(MPC_E);
		trace_buf[i + 4] = READ_VREG(MPC_E);
		trace_buf[i + 5] = READ_VREG(MPC_E);
		trace_buf[i + 6] = READ_VREG(MPC_E);
		trace_buf[i + 7] = READ_VREG(MPC_E);
		trace_buf[i + 8] = READ_VREG(MPC_E);
		trace_buf[i + 9] = READ_VREG(MPC_E);
		trace_buf[i + 10] = READ_VREG(MPC_E);
		trace_buf[i + 11] = READ_VREG(MPC_E);
		trace_buf[i + 12] = READ_VREG(MPC_E);
		trace_buf[i + 13] = READ_VREG(MPC_E);
		trace_buf[i + 14] = READ_VREG(MPC_E);
		trace_buf[i + 15] = READ_VREG(MPC_E);
		i += 16;
	};
	pr_info("dump trace steps:%d finished\n", debug_trace_num);
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M8)
		mutex_unlock(&vdec_mutex);
	else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M6) {
		/*TODO:M6 define */
		/*
		 *  switch_mod_gate_by_type(MOD_VDEC, 0);
		 */
		amports_switch_gate("vdec", 0);
	}
	for (i = 0; i < debug_trace_num; i++) {
		if (i % 4 == 0) {
			if (i % 16 == 0)
				pbuf += sprintf(pbuf, "\n");
			else if (i % 8 == 0)
				pbuf += sprintf(pbuf, "  ");
			else	/* 4 */
				pbuf += sprintf(pbuf, " ");
		}
		pbuf += sprintf(pbuf, "%04x:", trace_buf[i]);
	}
	while (i < debug_trace_num)
		;
	kfree(trace_buf);
	pbuf += sprintf(pbuf, "\n");
	ret = pbuf - buf;
	return ret;
}

static ssize_t clock_level_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	size_t ret;

	pbuf += sprintf(pbuf, "%dMHZ\n", vdec_clk_get(VDEC_1));

	if (has_vdec2())
		pbuf += sprintf(pbuf, "%dMHZ\n", vdec_clk_get(VDEC_2));

	if (has_hevc_vdec())
		pbuf += sprintf(pbuf, "%dMHZ\n", vdec_clk_get(VDEC_HEVC));

	ret = pbuf - buf;
	return ret;
}

static ssize_t enable_mvdec_info_show(KV_CLASS_CONST struct class *cla,
				  KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", enable_mvdec_info);
}

static ssize_t enable_mvdec_info_store(KV_CLASS_CONST struct class *cla,
				   KV_CLASS_ATTR_CONST struct class_attribute *attr,
				   const char *buf, size_t count)
{
	int r;
	int val;

	r = kstrtoint(buf, 0, &val);
	if (r < 0)
		return -EINVAL;
	enable_mvdec_info = val;

	return count;
}
static ssize_t poweron_clock_level_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)
{
	unsigned int val;
	ssize_t ret;

	/*ret = sscanf(buf, "%d", &val);*/
	ret = kstrtoint(buf, 0, &val);

	if (ret != 0)
		return -EINVAL;
	poweron_clock_level = val;
	return size;
}

static ssize_t poweron_clock_level_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", poweron_clock_level);
}

/*
 *if keep_vdec_mem == 1
 *always don't release
 *vdec 64 memory for fast play.
 */
static ssize_t keep_vdec_mem_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)
{
	unsigned int val;
	ssize_t ret;

	/*ret = sscanf(buf, "%d", &val);*/
	ret = kstrtoint(buf, 0, &val);
	if (ret != 0)
		return -EINVAL;
	keep_vdec_mem = val;
	return size;
}

static ssize_t keep_vdec_mem_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", keep_vdec_mem);
}

#ifdef VDEC_DEBUG_SUPPORT
static ssize_t debug_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)
{
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;

	unsigned id;
	unsigned val;
	ssize_t ret;
	char cbuf[32];

	cbuf[0] = 0;
	ret = sscanf(buf, "%s %x %x", cbuf, &id, &val);
	/*pr_info(
	"%s(%s)=>ret %ld: %s, %x, %x\n",
	__func__, buf, ret, cbuf, id, val);*/
	if (strcmp(cbuf, "schedule") == 0) {
		pr_info("VDEC_DEBUG: force schedule\n");
		up(&core->sem);
	} else if (strcmp(cbuf, "power_off") == 0) {
		pr_info("VDEC_DEBUG: power off core %d\n", id);
		vdec_poweroff(id);
		amports_switch_gate("vdec", 0);
	} else if (strcmp(cbuf, "power_on") == 0) {
		pr_info("VDEC_DEBUG: power_on core %d\n", id);
		amports_switch_gate("vdec", 1);
		vdec_poweron(id);
	} else if (strcmp(cbuf, "wr") == 0) {
		pr_info("VDEC_DEBUG: WRITE_VREG(0x%x, 0x%x)\n",
			id, val);
		WRITE_VREG(id, val);
	} else if (strcmp(cbuf, "rd") == 0) {
		pr_info("VDEC_DEBUG: READ_VREG(0x%x) = 0x%x\n",
			id, READ_VREG(id));
	} else if (strcmp(cbuf, "read_hevc_clk_reg") == 0) {
		pr_info(
			"VDEC_DEBUG: HHI_VDEC4_CLK_CNTL = 0x%x, HHI_VDEC2_CLK_CNTL = 0x%x\n",
			READ_HHI_REG(HHI_VDEC4_CLK_CNTL),
			READ_HHI_REG(HHI_VDEC2_CLK_CNTL));
	} else if (strcmp(cbuf, "no_interlace") == 0) {
		prog_only ^= 1;
		pr_info("set prog only %d, %s output\n",
			prog_only, prog_only?"force one filed only":"interlace");
	} else if (strcmp(cbuf, "priority") == 0) {
		vdec_set_sched_priority(id, val);
	}

	flags = vdec_core_lock(vdec_core);

	list_for_each_entry(vdec,
		&core->connected_vdec_list, list) {
		pr_info("vdec: status %d, id %d\n", vdec->status, vdec->id);
		if (((vdec->status == VDEC_STATUS_CONNECTED
			|| vdec->status == VDEC_STATUS_ACTIVE)) &&
			(vdec->id == id)) {
				/*to add*/
				break;
		}
	}
	vdec_core_unlock(vdec_core, flags);
	return size;
}

static ssize_t debug_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags = vdec_core_lock(vdec_core);
	u64 tmp;

	pbuf += sprintf(pbuf,
		"============== help:\n");
	pbuf += sprintf(pbuf,
		"'echo xxx > debug' usuage:\n");
	pbuf += sprintf(pbuf,
		"schedule - trigger schedule thread to run\n");
	pbuf += sprintf(pbuf,
		"power_off core_num - call vdec_poweroff(core_num)\n");
	pbuf += sprintf(pbuf,
		"power_on core_num - call vdec_poweron(core_num)\n");
	pbuf += sprintf(pbuf,
		"wr adr val - call WRITE_VREG(adr, val)\n");
	pbuf += sprintf(pbuf,
		"rd adr - call READ_VREG(adr)\n");
	pbuf += sprintf(pbuf,
		"read_hevc_clk_reg - read HHI register for hevc clk\n");
	pbuf += sprintf(pbuf,
		"no_interlace - force v4l no_interlace output. %d\n", prog_only);
	pbuf += sprintf(pbuf,
		"priority - set schedule priority to vdec\n");
	pbuf += sprintf(pbuf,
		"===================\n");

	pbuf += sprintf(pbuf,
		"name(core)\tready_to_run_count\tschedule_count\trun_count\tinput_underrun\tdecbuf_not_ready\trun_time\n");
	list_for_each_entry(vdec,
		&core->connected_vdec_list, list) {
		enum vdec_type_e type;
		if ((vdec->status == VDEC_STATUS_CONNECTED
			|| vdec->status == VDEC_STATUS_ACTIVE)) {
		for (type = VDEC_1; type < VDEC_MAX; type++) {
			if (vdec->core_mask & (1 << type)) {
				pbuf += sprintf(pbuf, "%s(%d):",
					vdec->vf_provider_name, type);
				pbuf += sprintf(pbuf, "\t%d\t",
					vdec->ready_to_run_count[type]);
				pbuf += sprintf(pbuf, "\t%d\t",
					vdec->check_count[type]);
				pbuf += sprintf(pbuf, "\t%d\t",
					vdec->run_count[type]);
				pbuf += sprintf(pbuf, "\t%d\t",
					vdec->input_underrun_count[type]);
				pbuf += sprintf(pbuf, "\t%d\t",
					vdec->not_run_ready_count[type]);
				tmp = vdec->run_clk[type] * 100;
				do_div(tmp, vdec->total_clk[type]);
				pbuf += sprintf(pbuf,
					"\t%d%%\n",
					vdec->total_clk[type] == 0 ? 0 :
					(u32)tmp);
			}
		}
	  }
	}

	vdec_core_unlock(vdec_core, flags);
	return pbuf - buf;

}

ssize_t dump_vdec_debug(char *buf) {
	return debug_show(NULL, NULL, buf);
}
#endif

#ifdef PXP_DEBUG
static unsigned int pxp_buf_alloc_size = 0;
static void *pxp_buf_addr = NULL;
static ulong pxp_buf_phy_addr = 0;
static ulong pxp_buf_mem_handle = 0;

static ssize_t pxp_buf_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)
{
	ssize_t ret;
	char cbuf[32];
	unsigned val;

	cbuf[0] = 0;
	ret = sscanf(buf, "%s %x", cbuf, &val);
	/*pr_info(
	"%s(%s)=>ret %ld: %s, %x, %x\n",
	__func__, buf, ret, cbuf, id, val);*/
	if (strcmp(cbuf, "alloc") == 0) {
		if (pxp_buf_addr) {
			codec_mm_dma_free_coherent(pxp_buf_mem_handle);
			pxp_buf_addr = NULL;
			pxp_buf_alloc_size = 0;
			pxp_buf_phy_addr = 0;
		}
		pxp_buf_alloc_size = PAGE_ALIGN(val);
		if (pxp_buf_alloc_size>0) {
			pxp_buf_addr = codec_mm_dma_alloc_coherent(&pxp_buf_mem_handle,
				&pxp_buf_phy_addr, pxp_buf_alloc_size, "pxp_buf");
			if (!pxp_buf_addr) {
				pr_err("%s: failed to alloc pxp_buf buf\n", __func__);
				pxp_buf_alloc_size = 0;
				return size;
			}
		}
		pr_info("alloc pxp_buf (phy adr 0x%lx, size 0x%x)\n",
			pxp_buf_phy_addr, pxp_buf_alloc_size);

	} else if (strcmp(cbuf, "free") == 0) {
		if (pxp_buf_addr) {
			codec_mm_dma_free_coherent(pxp_buf_mem_handle);
			pxp_buf_addr = NULL;
		}
		pxp_buf_alloc_size = 0;
	} else if (strcmp(cbuf, "fill") == 0) {
		memset(pxp_buf_addr, val&0xff, pxp_buf_alloc_size);
	} else if (strcmp(cbuf, "info") == 0) {
		pr_info("pxp_buf_alloc_size = 0x%x\n", pxp_buf_alloc_size);
		pr_info("pxp_buf_addr = 0x%p\n", pxp_buf_addr);
		pr_info("pxp_buf_phy_addr = 0x%lx\n", pxp_buf_phy_addr);
	} else if (strcmp(cbuf, "show") == 0) {
		unsigned char* ptr = (unsigned char *)pxp_buf_addr;
		pr_info("0x%x: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
			val, ptr[val+0], ptr[val+1], ptr[val+2], ptr[val+3], ptr[val+4], ptr[val+5], ptr[val+6], ptr[val+7],
			ptr[val+8], ptr[val+9], ptr[val+10], ptr[val+11], ptr[val+12], ptr[val+13], ptr[val+14], ptr[val+15]
			);
	} else if (strcmp(cbuf, "save") == 0) {
		unsigned file_size = 0;
		struct file* fp;
		loff_t pos = 0;
		unsigned int wr_size;
		char path[32];
		sscanf(buf, "%s %s %d", cbuf, path, &file_size);
		if (file_size == 0)
			file_size = pxp_buf_alloc_size;
		fp = media_open(path, O_CREAT | O_WRONLY | O_TRUNC, 0666);
		if (IS_ERR(fp)) {
			fp = NULL;
			pr_info("open %s failed\n", path);
		} else {
			wr_size = media_write(fp,
					pxp_buf_addr,
					file_size, &pos);
			pr_info("write %d to %s\n", wr_size, path);
			media_close(fp, current->files);
		}
	} else {
		pr_info("command examples:\n");
		pr_info("echo info\n");
		pr_info("echo alloc a0 (size: hex)\n");
		pr_info("echo free\n");
		pr_info("echo show 10 (offset: hex)\n");
		pr_info("echo fill a5\n");
		pr_info("echo save /streams/aa.tar.gz 512 (size: decimal\n");
	}
	return size;
}

static ssize_t pxp_buf_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	return 0;
}
#endif


int show_stream_buffer_status(char *buf,
	int (*callback) (struct stream_buf_s *, char *))
{
	char *pbuf = buf;
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	u64 flags = vdec_core_lock(vdec_core);

	list_for_each_entry(vdec,
		&core->connected_vdec_list, list) {
		if ((vdec->status == VDEC_STATUS_CONNECTED
			|| vdec->status == VDEC_STATUS_ACTIVE)) {
			if (vdec_frame_based(vdec))
				continue;
			pbuf += callback(&vdec->vbuf, pbuf);
		}
	}
	vdec_core_unlock(vdec_core, flags);

	return pbuf - buf;
}
EXPORT_SYMBOL(show_stream_buffer_status);

static ssize_t vdec_vfm_path_store(KV_CLASS_CONST struct class *class,
		 KV_CLASS_ATTR_CONST struct class_attribute *attr,
		 const char *buf, size_t count)
{
	char *buf_dup, *ps, *token;
	char str[VDEC_MAP_NAME_SIZE] = "\0";
	bool found = false;
	int i;

	if (strlen(buf) >= VDEC_MAP_NAME_SIZE) {
		pr_info("parameter is overflow\n");
		return -1;
	}

	buf_dup = kstrdup(buf, GFP_KERNEL);
	ps = buf_dup;
	while (1) {
		token = strsep(&ps, "\n ");
		if (token == NULL)
			break;
		if (*token == '\0')
			continue;

		for (i = 0; strcmp("reserved", vfm_path_node[i]) != 0; i++) {
			if (!strncmp (vfm_path_node[i], token, strlen(vfm_path_node[i]))) {
			        break;
			}
		}

		if (strcmp("reserved", vfm_path_node[i]) == 0 ||
			strncmp("help", buf, strlen("help")) == 0) {
			if (strncmp("help", buf, strlen("help")) != 0) {
				pr_info("warning! Input parameter is invalid. set failed!\n");
			}
			pr_info("\nusage for example: \n");
			pr_info("echo help > /sys/class/vdec/vfm_path \n");
			pr_info("echo disable > /sys/class/vdec/vfm_path \n");
			pr_info("echo amlvideo ppmgr amvideo > /sys/class/vdec/vfm_path \n");
			found = false;

			break;
		} else {
			strcat(str, vfm_path_node[i]);
			strcat(str, " ");
			found = true;
		}
	}

	if (found == true) {
		memset(vfm_path, 0, sizeof(vfm_path));
		strncpy(vfm_path, str, strlen(str));
		vfm_path[VDEC_MAP_NAME_SIZE - 1] = '\0';
		pr_info("cfg path success: decoder %s\n", vfm_path);
	}
	kfree(buf_dup);

	return count;
}

static ssize_t vdec_vfm_path_show(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	int len = 0;
	int i;
	len += sprintf(buf + len, "cfg vfm path: decoder %s\n", vfm_path);
	len += sprintf(buf + len, "\nvfm path node list: \n");
	for (i = 0; strcmp("reserved", vfm_path_node[i]) != 0; i++) {
		len += sprintf(buf + len, "\t%s \n", vfm_path_node[i]);
	}

	return len;
}

/*irq num as same as .dts*/
/*
 *	interrupts = <0 3 1
 *		0 23 1
 *		0 32 1
 *		0 43 1
 *		0 44 1
 *		0 45 1>;
 *	interrupt-names = "vsync",
 *		"demux",
 *		"parser",
 *		"mailbox_0",
 *		"mailbox_1",
 *		"mailbox_2";
 */
s32 vdec_request_threaded_irq(enum vdec_irq_num num,
			irq_handler_t handler,
			irq_handler_t thread_fn,
			unsigned long irqflags,
			const char *devname, void *dev)
{
	s32 res_irq;
	s32 ret = 0;

	if (num >= VDEC_IRQ_MAX) {
		pr_err("[%s] request irq error, irq num too big!", __func__);
		return -EINVAL;
	}

	if (vdec_core->isr_context[num].irq < 0) {
		res_irq = platform_get_irq(
			vdec_core->vdec_core_platform_device, num);
		if (res_irq < 0) {
			pr_err("[%s] get irq error!", __func__);
			return -EINVAL;
		}

		vdec_core->isr_context[num].irq = res_irq;
		vdec_core->isr_context[num].dev_isr = handler;
		vdec_core->isr_context[num].dev_threaded_isr = thread_fn;
		vdec_core->isr_context[num].dev_id = dev;

		if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_T3X) {
			if (num_online_cpus() > 1)
				irq_set_affinity_hint(res_irq, cpumask_of(1));
		} else {
			irq_set_affinity_hint(res_irq, get_cpu_mask(num_online_cpus()));
		}
		ret = request_threaded_irq(res_irq,
			vdec_isr,
			vdec_thread_isr,
			(thread_fn) ? IRQF_ONESHOT : irqflags,
			devname,
			&vdec_core->isr_context[num]);

		if (ret) {
			vdec_core->isr_context[num].irq = -1;
			vdec_core->isr_context[num].dev_isr = NULL;
			vdec_core->isr_context[num].dev_threaded_isr = NULL;
			vdec_core->isr_context[num].dev_id = NULL;

			pr_err("vdec irq register error for %s.\n", devname);
			return -EIO;
		}
	} else {
		vdec_core->isr_context[num].dev_isr = handler;
		vdec_core->isr_context[num].dev_threaded_isr = thread_fn;
		vdec_core->isr_context[num].dev_id = dev;
	}

	return ret;
}
EXPORT_SYMBOL(vdec_request_threaded_irq);

s32 vdec_request_irq(enum vdec_irq_num num, irq_handler_t handler,
				const char *devname, void *dev)
{
	pr_debug("vdec_request_irq %p, %s\n", handler, devname);

	return vdec_request_threaded_irq(num,
		handler,
		NULL,/*no thread_fn*/
		IRQF_SHARED,
		devname,
		dev);
}
EXPORT_SYMBOL(vdec_request_irq);

void vdec_free_irq(enum vdec_irq_num num, void *dev)
{
	if (num >= VDEC_IRQ_MAX) {
		pr_err("[%s] request irq error, irq num too big!", __func__);
		return;
	}
	/*
	 *assume amrisc is stopped already and there is no mailbox interrupt
	 * when we reset pointers here.
	 */
	vdec_core->isr_context[num].dev_isr = NULL;
	vdec_core->isr_context[num].dev_threaded_isr = NULL;
	vdec_core->isr_context[num].dev_id = NULL;
	synchronize_irq(vdec_core->isr_context[num].irq);
}
EXPORT_SYMBOL(vdec_free_irq);

void vdec_sync_irq(enum vdec_irq_num num)
{
#if 0
	if (!vdec)
		return;
	if (vdec->input.target == VDEC_INPUT_TARGET_HEVC)
		synchronize_irq(vdec_core->isr_context[VDEC_IRQ_0].irq);
	else (vdec->input.target == VDEC_INPUT_TARGET_VLD)
		synchronize_irq(vdec_core->isr_context[VDEC_IRQ_1].irq);
#endif
	synchronize_irq(vdec_core->isr_context[num].irq);
}
EXPORT_SYMBOL(vdec_sync_irq);

struct vdec_s *vdec_get_default_vdec_for_userdata(void)
{
	struct vdec_s *vdec;
	struct vdec_s *ret_vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;
	int id;

	flags = vdec_core_lock(vdec_core);

	id = 0x10000000;
	ret_vdec = NULL;
	if (!list_empty(&core->connected_vdec_list)) {
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			if (vdec->id < id) {
				id = vdec->id;
				ret_vdec = vdec;
			}
		}
	}

	vdec_core_unlock(vdec_core, flags);

	return ret_vdec;
}
EXPORT_SYMBOL(vdec_get_default_vdec_for_userdata);

struct vdec_s *vdec_get_vdec_by_video_id(int video_id)
{
	struct vdec_s *vdec;
	struct vdec_s *ret_vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;

	flags = vdec_core_lock(vdec_core);

	ret_vdec = NULL;
	if (!list_empty(&core->connected_vdec_list)) {
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			if (vdec->video_id == video_id) {
				ret_vdec = vdec;
				break;
			}
		}
	}

	vdec_core_unlock(vdec_core, flags);

	return ret_vdec;
}
EXPORT_SYMBOL(vdec_get_vdec_by_video_id);

struct vdec_s *vdec_get_vdec_by_id(int vdec_id)
{
	struct vdec_s *vdec;
	struct vdec_s *ret_vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags;

	flags = vdec_core_lock(vdec_core);

	ret_vdec = NULL;
	if (!list_empty(&core->connected_vdec_list)) {
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			if (vdec->id == vdec_id) {
				ret_vdec = vdec;
				break;
			}
		}
	}

	vdec_core_unlock(vdec_core, flags);

	return ret_vdec;
}
EXPORT_SYMBOL(vdec_get_vdec_by_id);


int vdec_read_user_data(struct vdec_s *vdec,
			struct userdata_param_t *p_userdata_param)
{
	int ret = 0;

	if (!vdec)
		vdec = vdec_get_default_vdec_for_userdata();

	if (vdec) {
		if (vdec->user_data_read)
			ret = vdec->user_data_read(vdec, p_userdata_param);
	}
	return ret;
}
EXPORT_SYMBOL(vdec_read_user_data);

int vdec_wakeup_userdata_poll(struct vdec_s *vdec)
{
	if (vdec) {
		if (vdec->wakeup_userdata_poll)
			vdec->wakeup_userdata_poll(vdec);
	}

	return 0;
}
EXPORT_SYMBOL(vdec_wakeup_userdata_poll);

void vdec_reset_userdata_fifo(struct vdec_s *vdec, int bInit)
{
	if (!vdec)
		vdec = vdec_get_default_vdec_for_userdata();

	if (vdec) {
		if (vdec->reset_userdata_fifo)
			vdec->reset_userdata_fifo(vdec, bInit);
	}
}
EXPORT_SYMBOL(vdec_reset_userdata_fifo);

void vdec_set_profile_level(struct vdec_s *vdec, u32 profile_idc, u32 level_idc)
{
	if (vdec) {
		vdec->profile_idc = profile_idc;
		vdec->level_idc = level_idc;
	}
}
EXPORT_SYMBOL(vdec_set_profile_level);

int query_decoder_resource(struct resman_cb_param_any_t q)
{
	int total_pages = 0;
	if (q.type == RESMAN_CB_PARAM_EST)
	{
		if (q.sub_type == RESMAN_MEM_USAGE_MIN)
			total_pages = query_min_memory_func(&q.v.est);
		else if (q.sub_type == RESMAN_MEM_USAGE_EXPECTED)
			total_pages = query_expected_memory_func(&q.v.est);
	} else if (q.type == RESMAN_CB_PARAM_DEC_STATUS) {
		total_pages = query_current_memory_func(&q.v.dst);
	} else
		pr_err("unsupport query type %d, subtype %d\n",
			q.type, q.sub_type);

	return (total_pages << PAGE_SHIFT);
}
EXPORT_SYMBOL(query_decoder_resource);

static int dump_mode;
static ssize_t dump_risc_mem_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)/*set*/
{
	unsigned int val;
	ssize_t ret;
	char dump_mode_str[4] = "PRL";

	/*ret = sscanf(buf, "%d", &val);*/
	ret = kstrtoint(buf, 0, &val);

	if (ret != 0)
		return -EINVAL;
	dump_mode = val & 0x3;
	pr_info("set dump mode to %d,%c_mem\n",
		dump_mode, dump_mode_str[dump_mode]);
	return size;
}
static u32 read_amrisc_reg(int reg)
{
	WRITE_VREG(0x31b, reg);
	return READ_VREG(0x31c);
}

static void dump_pmem(void)
{
	int i;

	WRITE_VREG(0x301, 0x8000);
	WRITE_VREG(0x31d, 0);
	pr_info("start dump amrisc pmem of risc\n");
	for (i = 0; i < 0xfff; i++) {
		/*same as .o format*/
		pr_info("%08x // 0x%04x:\n", read_amrisc_reg(i), i);
	}
}

static void dump_lmem(void)
{
	int i;

	WRITE_VREG(0x301, 0x8000);
	WRITE_VREG(0x31d, 2);
	pr_info("start dump amrisc lmem\n");
	for (i = 0; i < 0x3ff; i++) {
		/*same as */
		pr_info("[%04x] = 0x%08x:\n", i, read_amrisc_reg(i));
	}
}

static ssize_t dump_risc_mem_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	int ret;

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M8) {
		mutex_lock(&vdec_mutex);
		if (!vdec_on(VDEC_1)) {
			mutex_unlock(&vdec_mutex);
			pbuf += sprintf(pbuf, "amrisc is power off\n");
			ret = pbuf - buf;
			return ret;
		}
	} else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M6) {
		/*TODO:M6 define */
		/*
		 *  switch_mod_gate_by_type(MOD_VDEC, 1);
		 */
		amports_switch_gate("vdec", 1);
	}
	/*start do**/
	switch (dump_mode) {
	case 0:
		dump_pmem();
		break;
	case 2:
		dump_lmem();
		break;
	default:
		break;
	}

	/*done*/
	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M8)
		mutex_unlock(&vdec_mutex);
	else if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_M6) {
		/*TODO:M6 define */
		/*
		 *  switch_mod_gate_by_type(MOD_VDEC, 0);
		 */
		amports_switch_gate("vdec", 0);
	}
	return sprintf(buf, "done\n");
}

static ssize_t core_show(KV_CLASS_CONST struct class *class, KV_CLASS_ATTR_CONST struct class_attribute *attr,
			char *buf)
{
	struct vdec_core_s *core = vdec_core;
	char *pbuf = buf;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list))
		pbuf += sprintf(pbuf, "connected vdec list empty\n");
	else {
		struct vdec_s *vdec;

		pbuf += sprintf(pbuf,
			" Core: last_sched %p, sched_mask %lx, vdec_combine_flag %d, enable_sched_priority %d\n",
			core->last_vdec,
			core->sched_mask,
			core->vdec_combine_flag,
			core->enable_sched_priority);

		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			pbuf += sprintf(pbuf,
				"\tvdec.%d (%p (%s%s)), status = %s,\ttype = %s, \tactive_mask = %lx, sched_priority = %d\n",
				vdec->id,
				vdec,
				vdec_device_name[vdec->format * 2],
				(vdec->is_v4l == 1) ? "_v4l" : "",
				vdec_status_str(vdec),
				vdec_type_str(vdec),
				vdec->active_mask,
				vdec->sched_priority
			);
		}
	}

	vdec_core_unlock(vdec_core, flags);
	return pbuf - buf;
}

ssize_t dump_vdec_core(char *buf) {
	return core_show(NULL, NULL, buf);
}

static ssize_t vdec_status_show(KV_CLASS_CONST struct class *class,
			KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	struct vdec_s *vdec;
	struct vdec_info_statistic_s vs;
	unsigned char vdec_num = 0;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list)) {
		pbuf += sprintf(pbuf, "No vdec.\n");
		goto out;
	}

	list_for_each_entry(vdec, &core->connected_vdec_list, list) {
		if ((vdec->status == VDEC_STATUS_CONNECTED
			|| vdec->status == VDEC_STATUS_ACTIVE)) {
			memset(&vs, 0, sizeof(vs));
			if (vdec_status(vdec, &vs)) {
				pbuf += sprintf(pbuf, "err.\n");
				goto out;
			}
			pbuf += sprintf(pbuf,
				"vdec channel %u statistics:\n",
				vdec_num);
			pbuf += sprintf(pbuf,
				"%13s : %s\n", "device name",
				vs.vstatus.vdec_name);
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "frame width",
				vs.vstatus.frame_width);
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "frame height",
				vs.vstatus.frame_height);
			pbuf += sprintf(pbuf,
				"%13s : %u %s\n", "frame rate",
				vs.vstatus.frame_rate, "fps");
			pbuf += sprintf(pbuf,
				"%13s : %u %s\n", "bit rate",
				vs.vstatus.bit_rate / 1024 * 8, "kbps");
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "status",
				vs.vstatus.status);
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "frame dur",
				vs.vstatus.frame_dur);
			pbuf += sprintf(pbuf,
				"%13s : %u %s\n", "frame data",
				vs.vstatus.frame_data / 1024, "KB");
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "frame count",
				vs.vstatus.frame_count);
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "drop count",
				vs.vstatus.drop_frame_count);
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "fra err count",
				vs.vstatus.error_frame_count);
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "hw err count",
				vs.vstatus.error_count);
			pbuf += sprintf(pbuf,
				"%13s : %llu %s\n", "total data",
				vs.vstatus.total_data / 1024, "KB");
			pbuf += sprintf(pbuf,
				"%13s : %x\n", "ratio_control",
				vs.vstatus.ratio_control);
			pbuf += sprintf(pbuf,
				"%13s : %x\n", "dv_flag",
				vs.vstatus.status&DECODER_REPORT_DV_FLAG ? 1 : 0);
			pbuf += sprintf(pbuf,
				"%13s : %s\n", "is_secure",
				vdec_secure(vdec) ? "yes" : "no");
			pbuf += sprintf(pbuf,
				"%13s : %s\n", "scan_type",
				vdec->vdec_info_statistic.is_interlace ? "interlaced" : "progressive");
			pbuf += sprintf(pbuf,
				"%13s : %u\n", "bitdepth",
				vdec->vdec_info_statistic.bit_depth);
			vdec_num++;
		}
	}
out:
	vdec_core_unlock(vdec_core, flags);
	return pbuf - buf;
}

static ssize_t dump_vdec_blocks_show(KV_CLASS_CONST struct class *class,
			KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	struct vdec_core_s *core = vdec_core;
	char *pbuf = buf;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list))
		pbuf += sprintf(pbuf, "connected vdec list empty\n");
	else {
		struct vdec_s *vdec;
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			pbuf += vdec_input_dump_blocks(&vdec->input,
				pbuf, PAGE_SIZE - (pbuf - buf));
		}
	}
	vdec_core_unlock(vdec_core, flags);

	return pbuf - buf;
}

ssize_t dump_vdec_blocks(char *buf) {
	return dump_vdec_blocks_show(NULL, NULL, buf);
}

static ssize_t dump_vdec_chunks_show_func(char *buf, int size)
{
	struct vdec_core_s *core = vdec_core;
	char *pbuf = buf;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list))
		pbuf += sprintf(pbuf, "connected vdec list empty\n");
	else {
		struct vdec_s *vdec;
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			pbuf += vdec_input_dump_chunks(vdec->id, &vdec->input,
				pbuf, size - (pbuf - buf));
		}
	}
	vdec_core_unlock(vdec_core, flags);

	return pbuf - buf;
}
static ssize_t dump_vdec_chunks_show(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	char *tmpbuf = NULL;
	char *ptmpbuf = NULL;
	uint32_t size = 0;
	u32 temp_buf_size = DEBUG_BUFF_SIZE * (vdec_get_core_nr() + 1);

	tmpbuf = vzalloc(temp_buf_size);
	if (!tmpbuf) {
		pr_err("failed alloc buf for status_show\n");
		return -ENOMEM;
	}
	ptmpbuf = tmpbuf;

	ptmpbuf += dump_vdec_chunks_show_func(ptmpbuf, temp_buf_size);

	size = ptmpbuf - tmpbuf;

	if (size > USER_BUFF_SIZE) {
		buff_show(size, tmpbuf, temp_buf_size);
		pr_info("cat vdec chunks size:%d\n", size);
	} else {
		pbuf += scnprintf(pbuf, USER_BUFF_SIZE, "%s\n", tmpbuf);
	}

	vfree(tmpbuf);

	return pbuf - buf;
}

ssize_t dump_vdec_chunks(char *buf, int size)
{
	return dump_vdec_chunks_show_func(buf, size);
}

static ssize_t dump_path_monitor_show(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf) {
	char *pbuf = buf;
	int i = 0;
	int j = 0;
	uint32_t mnt_data[0x35] = {0};
	uint32_t mnt_idx[3] = {0xd, 0x55, 0x56};
	const char* mnt_name[0x35] = {
		"clk_count", //0x00
		"parser_iqit_tx_count", //0x01
		"parser_iqit_wt_count", //0x02
		"iqit_ipp_tx_count", //0x03
		"iqit_ipp_wt_count", //0x04
		"dblk_ipp_tx_count", //0x05
		"dblk_ipp_wt_count", //0x06
		"dblk_ow_tx_count", //0x07
		"dblk_ow_wt_count", //0x08
		"ddr_tx_count", //0x09
		"ddr_wt_count", //0x0a
		"ipm_tx_count", //0x0b
		"ipm_wt_count", //0x0c
		"signal_level", //0x0d
		"cmd_tx_count", //0x0e
		"cmd_wt_count", //0x0f
		"mpred_submv_tx_count", //0x10
		"mpred_submv_wt_count", //0x11
		"req_count_total", //0x12
		"ddr3_count_total", //0x13
		"ddr4_count_total", //0x14
		"ddr4_amend_wf_count", //0x15
		"ddr4_amend_wb_count", //0x16
		"mpp_ipp_tx_count", //0x17
		"mpp_ipp_wt_count", //0x18
		"mc_mcr_tx_count", //0x19
		"mc_mcr_wt_count", //0x1a
		"mc_mcr_cmd_tx_count", //0x1b
		"mc_mcr_cmd_wt_count", //0x1c
		"mc_dblk_tx_count", //0x1d
		"mc_dblk_wt_count", //0x1e
		"mc_tn_tx_count", //0x1f
		"mc_tn_wt_count", //0x20
		"idct_pscale_tx_count", //0x21
		"idct_pscale_wt_count", //0x22
		"mc_picdc_cmd_tx_count", //0x23
		"mc_picdc_cmd_wt_count", //0x24
		"vld_mc_cmd_tx_count", //0x25
		"vld_mc_cmd_wt_count", //0x26
		"vld_dblk_cmd_tx_count", //0x27
		"vld_dblk_cmd_wt_count", //0x28
		"vld_iqdict_cmd_tx_count", //0x29
		"vld_iqdict_cmd_wt_count", //0x2a
		"dblk_extif_tx_count", //0x2b
		"dblk_extif_wt_count", //0x2c
		"dblk_picdc_tx_count", //0x2d
		"dblk_picdc_wt_count", //0x2e
		"extif_lpf_tx_count", //0x2f
		"extif_lpf_wt_count", //0x30
		"lpf_mcr_cmd_tx_count", //0x31
		"lpf_mcr_cmd_wt_count", //0x32
		"mcr_lpf_tx_count", //0x33
		"mcr_lpf_wt_count", //0x34
	};
	const char* signal_level_type[96] = {
		"parser_iqit_valid", //bit 0
		"iqit_ipp_valid", //bit 1
		"dblk_ipp_valid", //bit 2
		"dblk_ow_valid", //bit 3
		"awvalid_axi_hs_b", //bit 4
		"wvalid_axi_hs_b", //bit 5
		"arvalid_axi_hs_b", //bit 6
		"rvalid_axi_hs_b", //bit 7
		"dblk_puinfo_valid", //bit 8
		"dblk_tuinfo_valid", //bit 9
		"imp_valid_imp", //bit 10
		"reserve_bit_11", //bit 11
		"reserve_bit_12", //bit 12
		"reserve_bit_13", //bit 13
		"reserve_bit_14", //bit 14
		"reserve_bit_15", //bit 15
		"parser_iqit_ready", //bit 16
		"iqit_ipp_ready", //bit 17
		"dblk_ipp_ready", //bit 18
		"dblk_ow_ready", //bit 19
		"awready_axi_hs_b", //bit 20
		"wready_axi_hs_b", //bit 21
		"arready_axi_hs_b", //bit 22
		"rready_axi_hs_b", //bit 23
		"dblk_puinfo_ready", //bit 24
		"dblk_tuinfo_ready", //bit 25
		"imp_rdy_imp", //bit 26
		"reserve_bit_27", //bit 27
		"reserve_bit_28", //bit 28
		"reserve_bit_29", //bit 29
		"reserve_bit_30", //bit 30
		"reserve_bit_31", //bit 31

		"dcm_frm_mcr_rbdat_cbcr_valid", //bit 0
		"dcm_frm_mcr_rbdat_y_valid", //bit 1
		"dcm_frm_ref_pack_cmd_valid", //bit 2
		"dcm_frm_mcr_valid", //bit 3
		"mcr_fld_rbdat_valid", //bit 4
		"fld_mcr_valid", //bit 5
		"mdec_mcr_valid", //bit 6
		"ipp_iqit_tuinfo_valid", //bit 7
		"mpptop_imp_valid", //bit 8
		"mpptop_dblk_mpp_cmd_valid", //bit 9
		"avl_parser_gmWmMat_valid", //bit 10
		"avl_delta_lf_fifo_valid", //bit 11
		"avl_restoration_fifo_valid", //bit 12
		"avl_cdef_fifo_valid", //bit 13
		"alf_vld_parser", //bit 14
		"sao_vld_parser", //bit 15
		"dcm_frm_mcr_rbdat_cbcr_rdy", //bit 16
		"dcm_frm_mcr_rbdat_y_rdy", //bit 17
		"dcm_frm_ref_pack_cmd_rdy", //bit 18
		"dcm_frm_mcr_rdy", //bit 19
		"mcr_fld_rbdat_rdy", //bit 20
		"fld_mcr_rdy", //bit 21
		"mdec_mcr_rdy", //bit 22
		"ipp_iqit_tuinfo_rdy", //bit 23
		"mpptop_imp_rdy", //bit 24
		"mpptop_dblk_mpp_cmd_rdy", //bit 25
		"avl_parser_gmWmMat_ready", //bit 26
		"avl_delta_lf_fifo_ready", //bit 27
		"avl_restoration_fifo_ready", //bit 28
		"avl_cdef_fifo_ready", //bit 29
		"alf_rdy_parser", //bit 30
		"sao_rdy_parser", //bit 31

		"recon_r_valid", //bit 0
		"recon_a_valid", //bit 1
		"mcr_req", //bit 2
		"mpp_ipp_inter2_valid", //bit 3
		"mpp_ipp_inter_valid", //bit 4
		"mpred_parser_req", //bit 5
		"mpred_parser_req", //bit 6
		"mpred_submv_valid", //bit 7
		"reserve_bit_8", //bit 8
		"reserve_bit_9", //bit 9
		"reserve_bit_10", //bit 10
		"reserve_bit_11", //bit 11
		"reserve_bit_12", //bit 12
		"reserve_bit_13", //bit 13
		"reserve_bit_14", //bit 14
		"reserve_bit_15", //bit 15
		"recon_r_ready", //bit 16
		"recon_a_ready", //bit 17
		"mcr_ack", //bit 18
		"mpp_ipp_inter2_ready", //bit 19
		"mpp_ipp_inter_ready", //bit 20
		"mpred_parser_ack", //bit 21
		"mpred_parser_ack", //bit 22
		"mpred_submv_ready", //bit 23
		"reserve_bit_24", //bit 24
		"reserve_bit_25", //bit 25
		"reserve_bit_26", //bit 26
		"reserve_bit_27", //bit 27
		"reserve_bit_28", //bit 28
		"reserve_bit_29", //bit 29
		"reserve_bit_30", //bit 30
		"reserve_bit_31", //bit 31
	};

	if (is_support_path_monitor()) {
		if (is_vdec_hevc_combine()) {
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0); // Disable monitor and set rd_idx to 0
			for (i = 0; i <= 2; i++) {
				WRITE_VREG(HEVC_PATH_MONITOR_CTRL, mnt_idx[i] << 4);
				mnt_data[i] = READ_VREG(HEVC_PATH_MONITOR_DATA);
			}
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 1); // Enable monitor and set rd_idx to 0

			for (i = 0; i <= 2; i++) {
				printk("%-27s: mnt_idx:0x%02x : 0x%x\n", mnt_name[0xd], mnt_idx[i], mnt_data[i]);
				printk("---------------signal_level---------------\n");
				for (j = 0; j < 32; j++) {
					printk("%-27s: level_bit_%02d : %d\n",
						signal_level_type[i*32 + j], j, (mnt_data[i] & (1 << j)) ? 1 : 0);
				}
				printk("------------------------------------------\n");
			}
		} else {
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 0); // Disable monitor and set rd_idx to 0
			for (i = 0; i <= 0x34; i++)
				mnt_data[i] = READ_VREG(HEVC_PATH_MONITOR_DATA);
			WRITE_VREG(HEVC_PATH_MONITOR_CTRL, 1); // Enable monitor and set rd_idx to 0

			for (i = 0; i <= 0x34; i++) {
				pbuf += sprintf(pbuf, "%-24s: mnt_idx:0x%02x : 0x%x\n", mnt_name[i], i, mnt_data[i]);
				if (i == 0xd) {
					pbuf += sprintf(pbuf, "---------------signal_level---------------\n");
					for (j = 0; j < 32; j++) {
						pbuf += sprintf(pbuf, "%-24s: level_bit_%02d : %d\n",
							signal_level_type[j], j, (mnt_data[i] & (1 << j)) ? 1 : 0);
					}
					pbuf += sprintf(pbuf, "------------------------------------------\n");
				}
			}
		}
	} else {
		pbuf += sprintf(pbuf, "Dump monitor is not supported\n");
	}

	return pbuf - buf;
}

static ssize_t dump_decoder_state_show(KV_CLASS_CONST struct class *class,
			KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	struct vdec_s *vdec;
	struct vdec_core_s *core = vdec_core;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list)) {
		pbuf += sprintf(pbuf, "No vdec.\n");
	} else {
		list_for_each_entry(vdec,
			&core->connected_vdec_list, list) {
			if ((vdec->status == VDEC_STATUS_CONNECTED
				|| vdec->status == VDEC_STATUS_ACTIVE)
				&& vdec->dump_state)
					vdec->dump_state(vdec);
		}
	}
	vdec_core_unlock(vdec_core, flags);

	return pbuf - buf;
}

ssize_t dump_decoder_state(char *buf) {
	return dump_decoder_state_show(NULL, NULL, buf);
}

static ssize_t dump_fps_show(KV_CLASS_CONST struct class *class,
			KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	struct vdec_core_s *core = vdec_core;
	int i;

	unsigned long flags = vdec_fps_lock(vdec_core);
	for (i = 0; i < MAX_INSTANCE_MUN; i++)
		pbuf += sprintf(pbuf, "%d ", core->decode_fps[i].fps);

	pbuf += sprintf(pbuf, "\n");
	vdec_fps_unlock(vdec_core, flags);

	return pbuf - buf;
}

static ssize_t version_show(KV_CLASS_CONST struct class *class,
			KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;

#ifdef DECODER_VERSION
	pbuf += sprintf(pbuf, "DECODER VERSION: V" xstr(DECODER_VERSION) "\n");
#else
#ifdef RELEASED_VERSION
		pbuf += sprintf(pbuf, "Due to project compilation environment problems,\
the current decoder version could not be detected,\
Please Use The DECODER BASE Version for traceability\n");
		pbuf += sprintf(pbuf, "DECODER BASE Version: " xstr(RELEASED_VERSION) "\n");
#endif
#endif

#ifdef UCODE_VERSION
		pbuf += sprintf(pbuf, "UCODE VERSION: V" xstr(UCODE_VERSION) "\n");
#endif

	return pbuf - buf;
}

static char * parser_h264_profile(char *pbuf, struct vdec_s *vdec)
{
	switch (vdec->profile_idc) {
		case 66:
			pbuf += sprintf(pbuf, "%d: Baseline Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 77:
			pbuf += sprintf(pbuf, "%d: Main Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 88:
			pbuf += sprintf(pbuf, "%d: Extended Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 100:
			pbuf += sprintf(pbuf, "%d: High Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 110:
			pbuf += sprintf(pbuf, "%d: High 10 Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		default:
			pbuf += sprintf(pbuf, "%d: Not Support Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
	}

	return pbuf;
}

static char * parser_mpeg2_profile(char *pbuf, struct vdec_s *vdec)
{
	switch (vdec->profile_idc) {
		case 5:
			pbuf += sprintf(pbuf, "%d: Simple Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 4:
			pbuf += sprintf(pbuf, "%d: Main Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 3:
			pbuf += sprintf(pbuf, "%d: SNR Scalable Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 2:
			pbuf += sprintf(pbuf, "%d: Airspace Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 1:
			pbuf += sprintf(pbuf, "%d: High Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		default:
			pbuf += sprintf(pbuf, "%d: Not Support Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
	}
	return pbuf;
}

static char * parser_mpeg4_profile(char *pbuf, struct vdec_s *vdec)
{
	switch (vdec->profile_idc) {
		case 0:
			pbuf += sprintf(pbuf, "%d: Simple Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 1:
			pbuf += sprintf(pbuf, "%d: Simple Scalable Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 2:
			pbuf += sprintf(pbuf, "%d: Core Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 3:
			pbuf += sprintf(pbuf, "%d: Main Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 4:
			pbuf += sprintf(pbuf, "%d: N-bit Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 5:
			pbuf += sprintf(pbuf, "%d: Scalable Texture Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 6:
			if (vdec->profile_idc == 1 || vdec->profile_idc == 2)
				pbuf += sprintf(pbuf, "%d: Simple Face Animation Profile(%u)\n",
				vdec->id, vdec->profile_idc);
			else
				pbuf += sprintf(pbuf, "%d: Simple FBA Profile(%u)\n",
				vdec->id, vdec->profile_idc);
			break;
		case 7:
			pbuf += sprintf(pbuf, "%d: Basic Animated Texture Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 8:
			pbuf += sprintf(pbuf, "%d: Hybrid Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 9:
			pbuf += sprintf(pbuf, "%d: Advanced Real Time Simple Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 10:
			pbuf += sprintf(pbuf, "%d: Core Scalable Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 11:
			pbuf += sprintf(pbuf, "%d: Advanced Coding Efficiency Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 12:
			pbuf += sprintf(pbuf, "%d: Advanced Core Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 13:
			pbuf += sprintf(pbuf, "%d: Advanced Scalable Texture Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		case 14:
		case 15:
			pbuf += sprintf(pbuf, "%d: Advanced Simple Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
		default:
			pbuf += sprintf(pbuf, "%d: Not Support Profile(%u)\n",
			vdec->id, vdec->profile_idc);
			break;
	}

	return pbuf;
}

static ssize_t profile_idc_show(KV_CLASS_CONST struct class *class, KV_CLASS_ATTR_CONST struct class_attribute *attr,
			char *buf)
{
	struct vdec_core_s *core = vdec_core;
	char *pbuf = buf;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list))
		pbuf += sprintf(pbuf, "connected vdec list empty\n");
	else {
		struct vdec_s *vdec;
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			if (vdec->format == 0) {
				pbuf = parser_mpeg2_profile(pbuf, vdec);
			} else if (vdec->format == 1) {
				pbuf = parser_mpeg4_profile(pbuf, vdec);
			} else if (vdec->format == 2) {
				pbuf = parser_h264_profile(pbuf, vdec);
			} else {
				pbuf += sprintf(pbuf,
				"%d: Not Support\n", vdec->id);
			}
		}
	}

	vdec_core_unlock(vdec_core, flags);
	return pbuf - buf;
}

static char * parser_h264_level(char *pbuf, struct vdec_s *vdec)
{

	pbuf += sprintf(pbuf, "%d: Level %d.%d(%u)\n",
			vdec->id, vdec->level_idc/10, vdec->level_idc%10, vdec->level_idc);

	return pbuf;
}

static char * parser_mpeg2_level(char *pbuf, struct vdec_s *vdec)
{
	switch (vdec->level_idc) {
		case 10:
			pbuf += sprintf(pbuf, "%d: Low Level(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 8:
			pbuf += sprintf(pbuf, "%d: Main Level(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 6:
			pbuf += sprintf(pbuf, "%d: High 1440 Level(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 4:
			pbuf += sprintf(pbuf, "%d: High Level(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		default:
			pbuf += sprintf(pbuf, "%d: Not Support Level(%u)\n",
			vdec->id, vdec->level_idc);
			break;
	}

	return pbuf;
}

static char * parser_mpeg4_level(char *pbuf, struct vdec_s *vdec)
{
	switch (vdec->level_idc) {
		case 1:
			pbuf += sprintf(pbuf, "%d: Level 1(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 2:
			pbuf += sprintf(pbuf, "%d: Level 2(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 3:
			pbuf += sprintf(pbuf, "%d: Level 3(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 4:
			pbuf += sprintf(pbuf, "%d: Level 4(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		case 5:
			pbuf += sprintf(pbuf, "%d: Level 5(%u)\n",
			vdec->id, vdec->level_idc);
			break;
		default:
			pbuf += sprintf(pbuf, "%d: Not Support Level(%u)\n",
			vdec->id, vdec->level_idc);
			break;
	}

	return pbuf;
}

static ssize_t level_idc_show(KV_CLASS_CONST struct class *class, KV_CLASS_ATTR_CONST struct class_attribute *attr,
			char *buf)
{
	struct vdec_core_s *core = vdec_core;
	char *pbuf = buf;
	unsigned long flags = vdec_core_lock(vdec_core);

	if (list_empty(&core->connected_vdec_list))
		pbuf += sprintf(pbuf, "connected vdec list empty\n");
	else {
		struct vdec_s *vdec;
		list_for_each_entry(vdec, &core->connected_vdec_list, list) {
			if (vdec->format == 0) {
				pbuf = parser_mpeg2_level(pbuf, vdec);
			} else if (vdec->format == 1) {
				pbuf = parser_mpeg4_level(pbuf, vdec);
			} else if (vdec->format == 2) {
				pbuf = parser_h264_level(pbuf, vdec);
			} else {
				pbuf += sprintf(pbuf,
				"%d: Not Support\n", vdec->id);
			}
		}
	}

	vdec_core_unlock(vdec_core, flags);
	return pbuf - buf;
}

static ssize_t dos_dev_info_show(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	pbuf += sprintf(pbuf, "chip id: 0x%x\n", get_cpu_major_id());

	pr_dos_infos();   //dos_info_debug();

	return pbuf - buf;
}

static ssize_t axi_monitor_show(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	return show_dos_axi_monitor_config(buf);
}

static ssize_t axi_monitor_store(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr,
	const char *buf, size_t size)/*set*/
{
	axi_monitor_config_setup(buf, size);

	return size;
}

ssize_t dump_es_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)
{
	int ret = -1;
	int on_off, id;

	ret = sscanf(buf, "%d %d", &id, &on_off);
	if (ret < 0) {
		pr_info("%s, parse failed\n", buf);
		return size;
	}
	if (id >= MAX_INSTANCE_MUN) {
		pr_info("%d out of max vdec id\n", id);
		return size;
	}
	if (on_off)
		dump_es_enable |= (1 << id);
	else
		dump_es_enable &= ~(1 << id);

	pr_info("set vdec.%d instance es dump %s\n",
		id, on_off ? "enable":"disable");

	return size;
}

ssize_t dump_es_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	int i;
	char *pbuf = buf;

	for (i = 0; i < MAX_INSTANCE_MUN; i++) {
		pbuf += sprintf(pbuf,
			"vdec.%d\t dump: %s\n", i,
			(dump_es_enable & (0x01 << i))?"enabled":"--");
	}
	pbuf += sprintf(pbuf,
		"\nUsage:\techo [id]  [1:on/0:off] > dump_es\n\n");

	return pbuf - buf;
}

static ssize_t dos_dw_info_show(KV_CLASS_CONST struct class *class,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	pr_dw_infos();

	return 0;
}

static CLASS_ATTR_RO(amrisc_regs);
static CLASS_ATTR_RO(dump_trace);
static CLASS_ATTR_RO(clock_level);
static CLASS_ATTR_RW(poweron_clock_level);
static CLASS_ATTR_RW(dump_risc_mem);
static CLASS_ATTR_RW(keep_vdec_mem);
static CLASS_ATTR_RW(enable_mvdec_info);
static CLASS_ATTR_RO(core);
static CLASS_ATTR_RO(vdec_status);
static CLASS_ATTR_RO(dump_vdec_blocks);
static CLASS_ATTR_RO(dump_vdec_chunks);
static CLASS_ATTR_RO(dump_decoder_state);
static CLASS_ATTR_RO(dump_path_monitor);
#ifdef VDEC_DEBUG_SUPPORT
static CLASS_ATTR_RW(debug);
#endif
#ifdef PXP_DEBUG
static CLASS_ATTR_RW(pxp_buf);
#endif
static CLASS_ATTR_RW(vdec_vfm_path);
#ifdef FRAME_CHECK
static CLASS_ATTR_RW(dump_yuv);
static CLASS_ATTR_RW(dump_avbc);
static CLASS_ATTR_RW(frame_check);
#endif
#ifdef AUX_DATA_CRC
static CLASS_ATTR_RW(aux_check);
#endif
static CLASS_ATTR_RO(dump_fps);
static CLASS_ATTR_RO(profile_idc);
static CLASS_ATTR_RO(level_idc);
static CLASS_ATTR_RO(version);
static CLASS_ATTR_RO(dos_dev_info);
static CLASS_ATTR_RW(axi_monitor);
static CLASS_ATTR_RW(dump_es);
static CLASS_ATTR_RO(dos_dw_info);

static struct attribute *vdec_class_attrs[] = {
	&class_attr_amrisc_regs.attr,
	&class_attr_dump_trace.attr,
	&class_attr_clock_level.attr,
	&class_attr_poweron_clock_level.attr,
	&class_attr_dump_risc_mem.attr,
	&class_attr_keep_vdec_mem.attr,
	&class_attr_enable_mvdec_info.attr,
	&class_attr_core.attr,
	&class_attr_vdec_status.attr,
	&class_attr_dump_vdec_blocks.attr,
	&class_attr_dump_vdec_chunks.attr,
	&class_attr_dump_decoder_state.attr,
	&class_attr_dump_path_monitor.attr,
#ifdef VDEC_DEBUG_SUPPORT
	&class_attr_debug.attr,
#endif
#ifdef PXP_DEBUG
	&class_attr_pxp_buf.attr,
#endif
	&class_attr_vdec_vfm_path.attr,
#ifdef FRAME_CHECK
	&class_attr_dump_yuv.attr,
	&class_attr_dump_avbc.attr,
	&class_attr_frame_check.attr,
#endif
#ifdef AUX_DATA_CRC
	&class_attr_aux_check.attr,
#endif
	&class_attr_dump_fps.attr,
	&class_attr_profile_idc.attr,
	&class_attr_level_idc.attr,
	&class_attr_version.attr,
	&class_attr_dos_dev_info.attr,
	&class_attr_axi_monitor.attr,
	&class_attr_dump_es.attr,
	&class_attr_dos_dw_info.attr,
	NULL
};

ATTRIBUTE_GROUPS(vdec_class);

static struct class vdec_class = {
	.name = "vdec",
	.class_groups = vdec_class_groups,
};

struct device *get_vdec_device(void)
{
	return &vdec_core->vdec_core_platform_device->dev;
}
EXPORT_SYMBOL(get_vdec_device);

static int vdec_post_task_recycle(void *args)
{
	struct post_task_mgr_s *post =
		(struct post_task_mgr_s *)args;

	while (post->running &&
		down_interruptible(&post->sem) == 0) {
		if (kthread_should_stop())
			break;
		mutex_lock(&post->mutex);
		if (!list_empty(&post->task_recycle)) {
			struct vdec_post_task_parms_s *parms, *tmp;
			list_for_each_entry_safe(parms, tmp, &post->task_recycle, recycle) {
				if (parms->scheduled) {
					list_del(&parms->recycle);
					kthread_stop(parms->task);
					kfree(parms);
					parms = NULL;
				}
			}
		}
		mutex_unlock(&post->mutex);
	}

	return 0;
}

static bool is_post_task_busy(struct vdec_s *vdec)
{
	struct vdec_post_task_parms_s *parms;
	struct post_task_mgr_s *post = &vdec_core->post;

	mutex_lock(&post->mutex);
	if (list_empty(&post->task_recycle)) {
		mutex_unlock(&post->mutex);
		return false;
	}

	list_for_each_entry(parms, &post->task_recycle, recycle) {
		if (parms->ins == vdec) {
			mutex_unlock(&post->mutex);
			pr_info("%s, vdec %px, %d\n", __func__, vdec, vdec->id);
			return true;
		}
	}
	mutex_unlock(&post->mutex);

	return false;
}

static void vdec_post_task_exit(void)
{
	struct post_task_mgr_s *post = &vdec_core->post;

	post->running = false;
	up(&post->sem);

	kthread_stop(post->task);
}

static int vdec_post_task_init(void)
{
	struct post_task_mgr_s *post = &vdec_core->post;

	sema_init(&post->sem, 0);
	INIT_LIST_HEAD(&post->task_recycle);
	mutex_init(&post->mutex);
	post->running = true;

	post->task = kthread_run(vdec_post_task_recycle,
		post, "task-post-daemon-thread");
	if (IS_ERR(post->task)) {
		pr_err("%s, creat task post daemon thread failed %ld\n",
			__func__, PTR_ERR(post->task));
		return PTR_ERR(post->task);
	}

	return 0;
}

static int vdec_post_handler(void *args)
{
	struct vdec_post_task_parms_s *parms =
		(struct vdec_post_task_parms_s *) args;
	struct post_task_mgr_s *post = &vdec_core->post;

	complete(&parms->park);

	/* process client task. */
	parms->func(parms->private);
	parms->scheduled = 1;
	up(&post->sem);

	while (!kthread_should_stop()) {
		set_current_state(TASK_INTERRUPTIBLE);
		usleep_range(1000, 2000);
	}

	return 0;
}

int vdec_post_task(struct vdec_s *ins, post_task_handler func, void *args)
{
	struct vdec_post_task_parms_s *parms;
	struct post_task_mgr_s *post = &vdec_core->post;

	parms = kzalloc(sizeof(*parms), GFP_KERNEL);
	if (parms == NULL)
		return -ENOMEM;

	parms->func	= func;
	parms->private	= args;
	parms->ins      = ins;
	init_completion(&parms->park);
	parms->scheduled = 0;
	parms->task	= kthread_run(vdec_post_handler,
				parms, "task-post-thread");
	if (IS_ERR(parms->task)) {
		pr_err("%s, creat task post thread failed %ld\n",
			__func__, PTR_ERR(parms->task));
		kfree(parms);
		return -1;
	}
#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 15, 0)
	if (!__kthread_should_park(parms->task))
		wait_for_completion(&parms->park);
#endif

	mutex_lock(&post->mutex);
	/* add to list for resource recycle in post daemon kthread */
	list_add_tail(&parms->recycle, &post->task_recycle);
	mutex_unlock(&post->mutex);

	return 0;
}
EXPORT_SYMBOL(vdec_post_task);

void vdec_mm_dma_flush(ulong phys, u32 size)
{
	void *buf = NULL;

	buf = codec_mm_vmap(phys, size);
	if (!buf) {
		pr_err("%s fail!\n", __func__);
		return;
	}

	codec_mm_dma_flush(buf,
		size, DMA_FROM_DEVICE);
	codec_mm_unmap_phyaddr(buf);

	return;
}
EXPORT_SYMBOL(vdec_mm_dma_flush);

static int vdec_probe(struct platform_device *pdev)
{
	s32 i, r;

	vdec_core = (struct vdec_core_s *)devm_kzalloc(&pdev->dev,
			sizeof(struct vdec_core_s), GFP_KERNEL);
	if (vdec_core == NULL) {
		pr_err("vdec core allocation failed.\n");
		return -ENOMEM;
	}

	atomic_set(&vdec_core->vdec_nr, 0);
	sema_init(&vdec_core->sem, 1);

	r = class_register(&vdec_class);
	if (r) {
		pr_info("vdec class create fail.\n");
		return r;
	}

	vdec_core->vdec_core_platform_device = pdev;

	platform_set_drvdata(pdev, vdec_core);

	for (i = 0; i < VDEC_IRQ_MAX; i++) {
		vdec_core->isr_context[i].index = i;
		vdec_core->isr_context[i].irq = -1;
	}

	r = vdec_request_threaded_irq(VDEC_IRQ_0, NULL, NULL,
		IRQF_ONESHOT, "vdec-0", NULL);
	if (r < 0) {
		pr_err("vdec interrupt request failed\n");
		return r;
	}

	r = vdec_request_threaded_irq(VDEC_IRQ_1, NULL, NULL,
		IRQF_ONESHOT, "vdec-1", NULL);
	if (r < 0) {
		pr_err("vdec interrupt request failed\n");
		return r;
	}
#if 0
	if (get_cpu_major_id() >= MESON_CPU_MAJOR_ID_G12A) {
		r = vdec_request_threaded_irq(VDEC_IRQ_HEVC_BACK, NULL, NULL,
			IRQF_ONESHOT, "vdec-hevc_back", NULL);
		if (r < 0) {
			pr_err("vdec interrupt request failed\n");
			return r;
		}
	}
#endif
#ifdef NEW_FB_CODE
	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5) {
		r = vdec_request_threaded_irq(ASSIST_MAILBOX_IRQ0, NULL, NULL,
			IRQF_ONESHOT, "vdec-assist-mailbox-0", NULL);
		if (r < 0) {
			pr_err("vdec interrupt request failed\n");
			return r;
		}
	}
#endif

	if (get_cpu_major_id() >= AM_MESON_CPU_MAJOR_ID_T6X) {
		vdec_request_threaded_irq(VIFF_EMPTY,
			scatter_map_empty_isr, NULL, IRQF_ONESHOT, "scatter_map_empty", NULL);

		vdec_request_threaded_irq(AXI_MONITOR,
			axi_monitor_isr, NULL, IRQF_ONESHOT, "dos_axi_monitor", NULL);
	}

	r = of_reserved_mem_device_init(&pdev->dev);
	if (r == 0)
		pr_info("vdec_probe done\n");

	vdec_core->cma_dev = &pdev->dev;

	if (get_cpu_major_id() < AM_MESON_CPU_MAJOR_ID_M8) {
		/* default to 250MHz */
		vdec_clock_hi_enable();
	}

	if (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_GXBB) {
		/* set vdec dmc request to urgent */
		WRITE_DMCREG(DMC_AM5_CHAN_CTRL, 0x3f203cf);
	}
	INIT_LIST_HEAD(&vdec_core->connected_vdec_list);
	spin_lock_init(&vdec_core->lock);
	spin_lock_init(&vdec_core->canvas_lock);
	spin_lock_init(&vdec_core->fps_lock);
	ida_init(&vdec_core->ida);
	vdec_core->thread = kthread_run(vdec_core_thread, vdec_core,
					"vdec-core");

	vdec_core->vdec_core_wq = alloc_ordered_workqueue("%s",__WQ_LEGACY |
		WQ_MEM_RECLAIM |WQ_HIGHPRI/*high priority*/, "vdec-work");
	/*work queue priority lower than vdec-core.*/

	vdec_post_task_init();

	vdec_data_core_init();
	resman_register_query_ops_by_name("vdec", query_decoder_resource);

	vdec_dos_dw_mode_init();

	/* power manager init. */
	vdec_core->pm = (struct power_manager_s *)
		of_device_get_match_data(&pdev->dev);
	if (vdec_core->pm->init) {
		r = vdec_core->pm->init(&pdev->dev);
		if (r) {
			pr_err("vdec power manager init failed\n");
			return r;
		}
		if (debug & VDEC_DBG_DETAIL_INFO)
			pr_debug("vdec power init success!\n");
	}

	if (is_use_std_reset_if()) {
		vdec_core->hevc_reset = devm_reset_control_get(&pdev->dev, "hevcf_dmc_pipel");
		if (IS_ERR_OR_NULL(vdec_core->hevc_reset)) {
			pr_err("get reset control hevcf_dmc_pipel failed\n");
		}
	}

	axi_monitor_start("dmc_mon_res");
	clear_mc_loaded_info();
	return 0;
}

static KV_INT_TO_VOID vdec_remove(struct platform_device *pdev)
{
	int i;

	for (i = 0; i < VDEC_IRQ_MAX; i++) {
		if (vdec_core->isr_context[i].irq >= 0) {
			free_irq(vdec_core->isr_context[i].irq,
				&vdec_core->isr_context[i]);
			vdec_core->isr_context[i].irq = -1;
			vdec_core->isr_context[i].dev_isr = NULL;
			vdec_core->isr_context[i].dev_threaded_isr = NULL;
			vdec_core->isr_context[i].dev_id = NULL;
		}
	}

	vdec_post_task_exit();

	kthread_stop(vdec_core->thread);

	destroy_workqueue(vdec_core->vdec_core_wq);

	if (vdec_core->pm->release)
		vdec_core->pm->release(&pdev->dev);

	class_unregister(&vdec_class);

	return KV_RET_x_TO_VOID(0);
}

static struct mconfig vdec_configs[] = {
	MC_PU32("debug_trace_num", &debug_trace_num),
	MC_PI32("hevc_max_reset_count", &hevc_max_reset_count),
	MC_PU32("clk_config", &clk_config),
	MC_PI32("step_mode", &step_mode),
	MC_PI32("poweron_clock_level", &poweron_clock_level),
};
static struct mconfig_node vdec_node;

extern const struct of_device_id amlogic_vdec_matches[];

static struct platform_driver vdec_driver = {
	.probe = vdec_probe,
	.remove = vdec_remove,
	.driver = {
		.name = "vdec",
		.of_match_table = amlogic_vdec_matches,
	}
};

static struct codec_profile_t amvdec_common_profile = {
	.name = "vdec_common",
	.profile = "vdec"
};

static struct codec_profile_t amvdec_input_profile = {
	.name = "vdec_input",
	.profile = "drm_framemode"
};

int vdec_module_init(void)
{
	if (platform_driver_register(&vdec_driver)) {
		pr_info("failed to register vdec module\n");
		return -ENODEV;
	}
	INIT_REG_NODE_CONFIGS("media.decoder", &vdec_node,
		"vdec", vdec_configs, CONFIG_FOR_RW);
	vcodec_profile_register(&amvdec_common_profile);

	vcodec_profile_register(&amvdec_input_profile);

	return 0;
}
EXPORT_SYMBOL(vdec_module_init);

void vdec_module_exit(void)
{
	platform_driver_unregister(&vdec_driver);
}
EXPORT_SYMBOL(vdec_module_exit);

#if 0
static int __init vdec_module_init(void)
{
	if (platform_driver_register(&vdec_driver)) {
		pr_info("failed to register vdec module\n");
		return -ENODEV;
	}
	INIT_REG_NODE_CONFIGS("media.decoder", &vdec_node,
		"vdec", vdec_configs, CONFIG_FOR_RW);
	return 0;
}

static void __exit vdec_module_exit(void)
{
	platform_driver_unregister(&vdec_driver);
}
#endif

static int vdec_mem_device_init(struct reserved_mem *rmem, struct device *dev)
{
	vdec_core->cma_dev = dev;

	return 0;
}

static const struct reserved_mem_ops rmem_vdec_ops = {
	.device_init = vdec_mem_device_init,
};

static int __init vdec_mem_setup(struct reserved_mem *rmem)
{
	rmem->ops = &rmem_vdec_ops;
	pr_info("vdec: reserved mem setup\n");

	return 0;
}


void vdec_set_vframe_comm(struct vdec_s *vdec, char *n)
{
	struct vdec_frames_s *mvfrm = vdec->mvfrm;

	if (!mvfrm)
		return;

	mvfrm->comm.vdec_id = vdec->id;

	snprintf(mvfrm->comm.vdec_name, sizeof(mvfrm->comm.vdec_name)-1,
		"%s", n);
	mvfrm->comm.vdec_type = vdec->type;
}
EXPORT_SYMBOL(vdec_set_vframe_comm);

u32 diff_pts(u32 a, u32 b)
{
	if (!a || !b)
		return 0;
	else
		return abs(a - b);
}

/*
 * We only use the first 5 frames to calc duration.
 * The fifo[0]~fifo[4] means the frame 0 to frame 4.
 * we start to calculate the duration from frame 1.
 * And the caller guarantees that slot > 0.
 */
static void cal_dur_from_pts(struct vdec_s *vdec, u32 slot)
{
#define DURATION_THRESHOLD 10
	static u32 must_send = 0, ready = 0;
	u32 old = 0, cur, diff;
	struct vframe_counter_s *fifo = vdec->mvfrm->fifo_buf;

	if (vdec->mvfrm->wr == 1) {
		ready = 0;
		must_send = 0;
	}

	if (must_send == 2)
		return ;

	if (ready)
		++must_send;

	if ((vdec->format != VFORMAT_H264 && vdec->format != VFORMAT_HEVC) ||
	    !fifo[slot].pts) {
		if (fifo[slot].frame_dur != ready) {
			if (must_send)
				ready = (ready + fifo[slot].frame_dur) / 2;
			else
				ready = fifo[slot].frame_dur;
			pr_debug("%s inner driver dur%u \n",__func__, ready);
		}
		goto end_handle;
	}

	if (slot == 1) {
		cur = diff_pts(fifo[1].pts, fifo[0].pts);
	} else {
		old = diff_pts(fifo[slot - 1].pts, fifo[slot - 2].pts);
		cur = diff_pts(fifo[slot].pts, fifo[slot - 1].pts);
	}

	diff = abs(cur - old);
	if (diff > DURATION_THRESHOLD) {
		u32 dur, cur2;

		cur2 = (cur << 4) / 15;
		diff = abs(cur2 - fifo[slot].frame_dur);
		if (fifo[slot].frame_dur == 3600)
			dur = cur2;
		else if (diff < DURATION_THRESHOLD || diff > fifo[slot].frame_dur)
			dur = fifo[slot].frame_dur;
		else
			dur = cur2;

		if (ready == dur)
			goto end_handle;

		if (must_send)
			ready = (ready + dur) / 2;
		else
			ready = dur;
		pr_debug("%s vstatus %u dur%u -> %u, revised %u\n",__func__,fifo[slot].frame_dur, cur,cur2, dur);
		if (diff > 10 && slot >= 2)
			pr_debug("wr=%u,slot=%u pts %u, %u, %u\n",vdec->mvfrm->wr,slot,
				fifo[slot].pts, fifo[slot-1].pts,fifo[slot-2].pts);
	}

end_handle:
	if (must_send) {
		++must_send;
		vdec_frame_rate_uevent(ready);
	}
}

void vdec_fill_vdec_frame(struct vdec_s *vdec, struct vframe_qos_s *vframe_qos,
				struct vdec_info *vinfo,struct vframe_s *vf,
				u32 hw_dec_time)
{
#define MINIMUM_FRAMES 5
	u32 i;
	struct vframe_counter_s *fifo_buf;
	struct vdec_frames_s *mvfrm = vdec->mvfrm;

	if (!mvfrm)
		return;
	fifo_buf = mvfrm->fifo_buf;

	/* assume fps==60,mv->wr max value can support system running 828 days,
	 this is enough for us */
	i = mvfrm->wr & (NUM_FRAME_VDEC-1); //find the slot num in fifo_buf
	mvfrm->fifo_buf[i].decode_time_cost = hw_dec_time;
	if (vframe_qos)
		memcpy(&fifo_buf[i].qos, vframe_qos, sizeof(struct vframe_qos_s));
	if (vinfo) {
		memcpy(&fifo_buf[i].normal_info, &vinfo->normal_info,
		        sizeof(fifo_buf[i].normal_info));
		/*copy for ipb report*/
		memcpy(&fifo_buf[i].ipb, &vinfo->ipb,
		        sizeof(vinfo->ipb));
		fifo_buf[i].av_resynch_counter = timestamp_avsync_counter_get();
	}
	if (vf) {
		fifo_buf[i].vf_type = vf->type;
		fifo_buf[i].signal_type = vf->signal_type;
		fifo_buf[i].pts = vf->pts;
		fifo_buf[i].pts_us64 = vf->pts_us64;

		/* Calculate the duration from pts */
		if (!vdec->is_v4l && (mvfrm->wr < MINIMUM_FRAMES && mvfrm->wr > 0))
			cal_dur_from_pts(vdec, i);
	}
	mvfrm->wr++;
}
EXPORT_SYMBOL(vdec_fill_vdec_frame);

void vdec_vframe_ready(struct vdec_s *vdec, struct vframe_s *vf) {
	if (vdec_secure(vdec)) {
		vf->flag |= VFRAME_FLAG_VIDEO_SECURE;
	} else {
		vf->flag &= ~VFRAME_FLAG_VIDEO_SECURE;
	}
	vf->syncid = vdec->sync_id;
}
EXPORT_SYMBOL(vdec_vframe_ready);

void set_meta_data_to_vf(struct vframe_s *vf, u32 type, void *v4l2_ctx)
{
	struct aml_vcodec_ctx *ctx =
			(struct aml_vcodec_ctx *)(v4l2_ctx);
	struct aml_meta_head_s		head = { 0 };
	struct aml_vf_base_info_s	vfb_infos = { 0 };

	if ((ctx == NULL) || (vf == NULL))
		return ;

	if (vf->meta_data_buf == NULL) {
		vf->meta_data_buf = ctx->meta_infos.meta_bufs[ctx->meta_infos.index].buf;
		ctx->meta_infos.index = (ctx->meta_infos.index + 1) % V4L_CAP_BUFF_MAX;
	}

	switch (type) {
	case UVM_META_DATA_VF_BASE_INFOS:
		if ((vf->meta_data_size + sizeof(struct aml_vf_base_info_s) + AML_META_HEAD_SIZE) <= VDEC_META_DATA_SIZE) {
			head.magic = META_DATA_MAGIC;
			head.type = UVM_META_DATA_VF_BASE_INFOS;
			head.data_size = sizeof(struct aml_vf_base_info_s);

			memcpy(vf->meta_data_buf + vf->meta_data_size,
				&head, AML_META_HEAD_SIZE);
			vf->meta_data_size += AML_META_HEAD_SIZE;

			vfb_infos.width = vf->width;
			vfb_infos.height = vf->height;
			vfb_infos.duration = vf->duration;
			vfb_infos.frame_type = vf->frame_type;
			vfb_infos.type = vf->type;

			memcpy(vf->meta_data_buf + vf->meta_data_size,
				&vfb_infos, sizeof(struct aml_vf_base_info_s));
			vf->meta_data_size += sizeof(struct aml_vf_base_info_s);

			if (debug_meta) {
				pr_debug("vf->meta_data_size = %d\n", vf->meta_data_size);
				pr_debug("vf:width:%d height:%d duration:%d frame_type:%d type:%d\n",
					vfb_infos.width, vfb_infos.height, vfb_infos.duration,
					vfb_infos.frame_type, vfb_infos.type);
			}
		}
		break;
	case UVM_META_DATA_HDR10P_DATA:
		if ((vf->meta_data_size + vf->hdr10p_data_size + AML_META_HEAD_SIZE) <= VDEC_META_DATA_MAX_SIZE) {
			head.magic = META_DATA_MAGIC;
			head.type = UVM_META_DATA_HDR10P_DATA;
			head.data_size = vf->hdr10p_data_size;

			memcpy(vf->meta_data_buf + vf->meta_data_size,
				&head, AML_META_HEAD_SIZE);
			vf->meta_data_size += AML_META_HEAD_SIZE;

			memcpy(vf->meta_data_buf + vf->meta_data_size,
				vf->hdr10p_data_buf, vf->hdr10p_data_size);
			vf->meta_data_size += vf->hdr10p_data_size;

			if (debug_meta) {
				pr_debug("vf->meta_data_size = %d\n", vf->meta_data_size);
				pr_debug("vf->hdr10p_data_size = %d\n", vf->hdr10p_data_size);
			}
		}
		break;
	default:
		break;
	}
}
EXPORT_SYMBOL(set_meta_data_to_vf);

/* In this function,if we use copy_to_user, we may encounter sleep,
which may block the vdec_fill_vdec_frame,this is not acceptable.
So, we should use a tmp buffer(passed by caller) to get the content */
u32  vdec_get_frame_vdec(struct vdec_s *vdec,  struct vframe_counter_s *tmpbuf)
{
	u32 toread = 0;
	u32 slot_rd;
	struct vframe_counter_s *fifo_buf = NULL;
	struct vdec_frames_s *mvfrm = NULL;

	/*
	switch (version) {
	case version_1:
		f1();
	case version_2:
		f2();
	default:
		break;
	}
	*/

	if (!vdec)
		return 0;
	mvfrm = vdec->mvfrm;
	if (!mvfrm)
		return 0;

	fifo_buf = &mvfrm->fifo_buf[0];

	toread = mvfrm->wr - mvfrm->rd;
	if (toread) {
		if (toread >= NUM_FRAME_VDEC - QOS_FRAME_NUM) {
			/* round the fifo_buf length happens, give QOS_FRAME_NUM for buffer */
			mvfrm->rd = mvfrm->wr - (NUM_FRAME_VDEC - QOS_FRAME_NUM);
		}

		if (toread >= QOS_FRAME_NUM) {
			toread = QOS_FRAME_NUM; //by default, we use this num
		}

		slot_rd = mvfrm->rd &( NUM_FRAME_VDEC-1); //In this case it equals to x%y
		if (slot_rd + toread <= NUM_FRAME_VDEC) {
			memcpy(tmpbuf, &fifo_buf[slot_rd], toread*sizeof(struct vframe_counter_s));
		} else {
			u32 exeed;
			exeed = slot_rd + toread - NUM_FRAME_VDEC;
			memcpy(tmpbuf, &fifo_buf[slot_rd], (NUM_FRAME_VDEC - slot_rd)*sizeof(struct vframe_counter_s));
			memcpy(&tmpbuf[NUM_FRAME_VDEC-slot_rd], &fifo_buf[0], exeed*sizeof(struct vframe_counter_s));
		}

		mvfrm->rd += toread;
	}
	return toread;
}
EXPORT_SYMBOL(vdec_get_frame_vdec);

int get_double_write_ratio(int dw_mode)
{
	int ratio = 1;

	if ((dw_mode == 2) ||
			(dw_mode == 3))
		ratio = 4;
	else if ((dw_mode == 4) ||
				(dw_mode == 5))
		ratio = 2;
	else if ((dw_mode == 8) ||
		(dw_mode == 9))
		ratio = 8;
	return ratio;
}
EXPORT_SYMBOL(get_double_write_ratio);

void vdec_set_vld_wp(struct vdec_s *vdec, u32 wp)
{
	if (vdec_single(vdec)) {
		WRITE_VREG(VLD_MEM_VIFIFO_WP, wp);
	}
}
EXPORT_SYMBOL(vdec_set_vld_wp);

void vdec_config_vld_reg(struct vdec_s *vdec, dos_addr_t addr, u32 size)
{
	if (vdec_single(vdec)) {
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);
		/* reset VLD before setting all pointers */
		WRITE_VREG(VLD_MEM_VIFIFO_WRAP_COUNT, 0);
		/*TODO: only > m6*/
		WRITE_VREG(DOS_SW_RESET0, (1 << 4));
		WRITE_VREG(DOS_SW_RESET0, 0);


		WRITE_VREG(POWER_CTL_VLD, 1 << 4);

		WRITE_VREG(VLD_MEM_VIFIFO_START_PTR,
		       addr);
		WRITE_VREG(VLD_MEM_VIFIFO_END_PTR,
		       addr + size - 8);
		WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
		       addr);

		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

		/* set to manual mode */
		WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
		WRITE_VREG(VLD_MEM_VIFIFO_WP, addr);

		WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 3);
		WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);

		/* enable */
		WRITE_VREG(VLD_MEM_VIFIFO_CONTROL,
			(0x11 << 16) | (1<<10) | (1 << 1) | (1 << 2));
		SET_VREG_MASK(VLD_MEM_VIFIFO_CONTROL,
			7 << 3);
	}
}
EXPORT_SYMBOL(vdec_config_vld_reg);

void vdec_reset_vld_stbuf(struct vdec_s *vdec)
{
	WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);
	/* reset VLD before setting all pointers */
	WRITE_VREG(VLD_MEM_VIFIFO_WRAP_COUNT, 0);
	/*TODO: only > m6*/
	WRITE_VREG(DOS_SW_RESET0, (1 << 4));
	WRITE_VREG(DOS_SW_RESET0, 0);


	WRITE_VREG(POWER_CTL_VLD, 1 << 4);

	WRITE_VREG(VLD_MEM_VIFIFO_START_PTR,
		vdec->vbuf.buf_start);
	WRITE_VREG(VLD_MEM_VIFIFO_END_PTR,
		vdec->vbuf.buf_start +
		vdec->vbuf.buf_size - 8);
	WRITE_VREG(VLD_MEM_VIFIFO_CURR_PTR,
		vdec->vbuf.buf_start);

	WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 1);
	WRITE_VREG(VLD_MEM_VIFIFO_CONTROL, 0);

	/* set to manual mode */
	WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);
	WRITE_VREG(VLD_MEM_VIFIFO_WP, vdec->vbuf.buf_start);

	WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 3);
	WRITE_VREG(VLD_MEM_VIFIFO_BUF_CNTL, 2);

	/* enable */
	WRITE_VREG(VLD_MEM_VIFIFO_CONTROL,
		(0x11 << 16) | (1<<10) | (1 << 1) | (1 << 2));
	SET_VREG_MASK(VLD_MEM_VIFIFO_CONTROL,
		7 << 3);

	pr_info("%s: reset stbuf finish.\n", __func__);
}
EXPORT_SYMBOL(vdec_reset_vld_stbuf);

int is_mmu_copy_enable(void)
{
	if (mmu_copy_enable && (atomic_read(&vdec_core->vdec_nr) == 1)
		&& vdec_core->decoder_mmu_copy_flag
		&& (get_cpu_major_id() == AM_MESON_CPU_MAJOR_ID_S5))
		return 1;
	else
		return 0;
}
EXPORT_SYMBOL(is_mmu_copy_enable);

int is_mmu_copy_dynamic_alloc_buffer(void)
{
	return mmu_copy_dynamic_alloc_buffer;
}
EXPORT_SYMBOL(is_mmu_copy_dynamic_alloc_buffer);

void mmu_copy_work(struct mmu_copy_params params)
{
	uint32_t rdata_copy = 0x00000000;
	u32 start_time, end_time, cost_time;
	ulong timeout = 0;
	u32 data;

	start_time = vdec_get_us_time_system();
	WRITE_VREG(COPY_SEL, 0x00000001);

	/*disable sao mmu dma */
	CLEAR_VREG_MASK(HEVC_SAO_MMU_DMA_CTRL, 1 << 0);
	timeout = jiffies + HZ / 100;
	while (1) {
		data  = READ_VREG(HEVC_SAO_MMU_DMA_STATUS);
		if ((data & 0x1))
			break;
		if (time_after(jiffies, timeout)) {
			pr_err("%s sao mmu dma timeout, num_buf_used = 0x%x\n",
				__func__, (READ_VREG(HEVC_SAO_MMU_STATUS)));
			break;
		}
	}

	WRITE_VREG(HEVC_SAO_MMU_RESET_CTRL, 0x00000001);
	WRITE_VREG(HEVC_SAO_MMU_RESET_CTRL, 0x00000000);
	WRITE_VREG(HEVC_SAO_MMU_DMA_CTRL, params.mmu_copy_map_phy_addr | 1);

	WRITE_VREG(COPY_REG_R0, params.mmu_copy_pre_header_adr);
	WRITE_VREG(COPY_REG_R1, params.mmu_copy_err_header_adr);
	WRITE_VREG(COPY_REG_R3, (params.pic_w << 16) | params.pic_h);
	WRITE_VREG(COPY_REG_R4, params.x_location << 16 | params.y_location);

	WRITE_VREG(COPY_REG_R5, (1 << 30) | (params.err_width << 15) | params.err_height);
	while ((rdata_copy & (0x80000000)) != 0x80000000) {
		rdata_copy = READ_VREG(COPY_REG_R5);
	}
	WRITE_VREG(COPY_REG_R5, 0x00000000);
	end_time = vdec_get_us_time_system();
	cost_time = end_time - start_time;

	pr_debug("Copy Complete, pic = %d * %d, err = %d * %d,  cost time = %d!\n",
		params.pic_w, params.pic_h, params.err_width, params.err_height, cost_time);
}
EXPORT_SYMBOL(mmu_copy_work);

static void check_rdma_result(int num)
{
	int i, wr,rd,data;
	int flag = 1;
	for (i = 0; i < num; i++) {
		wr = READ_VREG(HEVC_IQIT_SCALELUT_WR_ADDR);
		rd = READ_VREG(HEVC_IQIT_SCALELUT_RD_ADDR);
		data = READ_VREG(HEVC_IQIT_SCALELUT_DATA);
		if (wr != (num & 0x3ff)) {
			pr_info("--->HEVC_IQIT_SCALELUT_WR_ADDR = 0x%x\n", wr);
			flag = 0;
			break;
		}
		if (rd != i) {
			pr_info("--->HEVC_IQIT_SCALELUT_RD_ADDR = 0x%x\n", rd);
			flag = 0;
			break;
		}

		if (data != 0) {
			pr_info("--->HEVC_IQIT_SCALELUT_DATA = 0x%x\n", data);
			flag = 0;
			break;
		}
	}
	if (flag == 0)
		pr_info("-->%d--rdma flail\n", i);
	else
		pr_info("rdma ok\n");
	return;

}

int is_rdma_enable(void)
{
	if (rdma_mode && is_support_rdma())
		return 1;
	else
		return 0;
}
EXPORT_SYMBOL(is_rdma_enable);

void rdma_front_end_wrok(dma_addr_t ddr_phy_addr, u32 size)
{
	ulong expires;

	WRITE_VREG(HEVC_RDMA_F_CTRL,
		(0X0 << 7) | //axi id
		(0X7 << 3) | //axi length
		(0X0 << 2) | //rdma force cg en
		(0X1 << 1)); //rdma path en
	WRITE_VREG(HEVC_RDMA_F_START_ADDR, ddr_phy_addr); //rdma start address
	WRITE_VREG(HEVC_RDMA_F_END_ADDR,   ddr_phy_addr + 0xff); //rdma end address
	WRITE_VREG(HEVC_RDMA_F_STATUS0,    0X1); //trigger rdma start to work

	expires = jiffies + msecs_to_jiffies(2000);
	while (1) {
		if ((READ_VREG(HEVC_RDMA_F_STATUS0) & 0x1) == 0) {
			//pr_info("rdma front_end done\n");
			break;
		}
		if (time_after(jiffies, expires)) {
			pr_info("wait rdma done timeout\n");
			break;
		}
	}

	if (rdma_mode & 0x2)
		check_rdma_result(SCALELUT_DATA_WRITE_NUM);

	return;
}
EXPORT_SYMBOL(rdma_front_end_wrok);

void rdma_back_end_work(dma_addr_t back_ddr_phy_addr, u32 size)
{
	ulong expires;

	WRITE_VREG(HEVC_RDMA_B_CTRL,
		(0X0 << 7) | //axi id
		(0X7 << 3) | //axi length
		(0X0 << 2) | //rdma force cg en
		(0X1 << 1)); //rdma path en
	WRITE_VREG(HEVC_RDMA_B_START_ADDR, back_ddr_phy_addr); //rdma start address
	WRITE_VREG(HEVC_RDMA_B_END_ADDR,   back_ddr_phy_addr + size -1); //rdma end address
	WRITE_VREG(HEVC_RDMA_B_STATUS0,    0X1); //trigger rdma start to work

	expires = jiffies + msecs_to_jiffies(2000);
	while (1) {
		if ((READ_VREG(HEVC_RDMA_B_STATUS0) & 0x1) == 0) {
			//pr_info("rdma back_end done\n");
			break;
		}
		if (time_after(jiffies, expires)) {
			pr_info("wait rdma done timeout\n");
			break;
		}
	}
	if (rdma_mode & 0x2)
		check_rdma_result(SCALELUT_DATA_WRITE_NUM);

	return;
}
EXPORT_SYMBOL(rdma_back_end_work);

struct firmware_s *fw_firmware_s_creat(int fw_size)
{
	struct firmware_s *fw = NULL;

	fw = vmalloc(sizeof(struct firmware_s) + fw_size);
	if (!fw) {
		return NULL;
	}
	fw->data = (char *)(fw + 1);

	return fw;
}
EXPORT_SYMBOL(fw_firmware_s_creat);

void vdec_recycle_fence_vf(struct vdec_fence_vf_t *fence_vf_s)
{
	int i, j, used_size;
	used_size = fence_vf_s->used_size;
	if (used_size) {
		for (i = 0, j = 0; i < FENCE_VF_POOL_SIZE && j < used_size; i++) {
			if (fence_vf_s->fence_vf[i] != NULL) {

				if (vdec_get_debug() & VDEC_DBG_ENABLE_FENCE)
					pr_info("%s enable_fence, recycle fence_vf[%d]:%p, used_size:%d\n",
						__func__, i, fence_vf_s->fence_vf[i], used_size);

				fence_vf_s->fence_vf[i] = NULL;
				fence_vf_s->used_size--;
			}
			j++;
		}
	}
	return;
}
EXPORT_SYMBOL(vdec_recycle_fence_vf);

bool is_mc_loaded(int format, const char* name, bool is_secure)
{
	int check_slot = 0;

	if (!mc_lazy_load) {
		clear_mc_loaded_info();
		return false;
	}
	if (!name) {
		switch (format)
		{
		case VFORMAT_AVS2:
			name = "VFORMAT_AVS2";
			break;
		case VFORMAT_VP9:
			name = "VFORMAT_VP9";
			break;
		case VFORMAT_HEVC:
		case VFORMAT_AVBCD:
			name = "VFORMAT_HEVC";
			break;
		default:
			break;
		}
	}
	if (strstr(name, "back") != NULL) {
		check_slot = 1; // check slot 1(back) mc loaed;
	} else if (!is_vdec_hevc_combine() && format == VFORMAT_H264 && strcmp(name, "mh264_mmu")) {
		check_slot = 1;// check slot 1(mh264_mmu) mc loaed;
	}
	vdec_core->ucode_loaded =   !strcmp(vdec_core->load_mc[check_slot].name, name)
				&& vdec_core->load_mc[check_slot].format == format
				&&  vdec_core->load_mc[check_slot].is_secure == is_secure;
	return vdec_core->ucode_loaded;
}
EXPORT_SYMBOL(is_mc_loaded);

bool is_ucode_change(void)
{
	return !vdec_core->ucode_loaded;
}
EXPORT_SYMBOL(is_ucode_change);
ulong vdec_get_hevc_swap_addr(void)
{
	return vdec_core->hevc_mc_swap_addr;
}
EXPORT_SYMBOL(vdec_get_hevc_swap_addr);

void vdec_set_hevc_swap_addr(ulong addr)
{
	vdec_core->hevc_mc_swap_addr = addr;
}
EXPORT_SYMBOL(vdec_set_hevc_swap_addr);

void clear_mc_loaded_info(void)
{
	int i = 0;
	for (i = 0; i < 2; ++i) {
		vdec_core->load_mc[i].name[0] = '\0';
		vdec_core->load_mc[i].format = VFORMAT_MAX;
		vdec_core->load_mc[i].is_secure = false;
	}
	vdec_core->hevc_mc_swap_addr = 0;
	vdec_core->ucode_loaded = false;
}

void save_loaded_mc_info(int format, const char* name, bool is_secure)
{
	int cur_slot = 0;

	if (!mc_lazy_load) {
		return;
	}

	if (format != vdec_core->load_mc[0].format) {
		clear_mc_loaded_info();
	}
	if (!name) {
		switch (format)
		{
		case VFORMAT_AVS2:
			name = "VFORMAT_AVS2";
			break;
		case VFORMAT_VP9:
			name = "VFORMAT_VP9";
			break;
		case VFORMAT_HEVC:
		case VFORMAT_AVBCD:
			name = "VFORMAT_HEVC";
			break;
		default:
			break;
		}
	}
	if (strstr(name, "back") != NULL) {
		cur_slot = 1;
	} else if (!is_vdec_hevc_combine() && format == VFORMAT_H264 && !strcmp(name, "mh264_mmu")) {
		cur_slot = 1;
	}
	vdec_core->load_mc[cur_slot].format = format;
	strncpy(vdec_core->load_mc[cur_slot].name, name, LOADED_MC_NAME_LEN - 1);
}
EXPORT_SYMBOL(save_loaded_mc_info);

RESERVEDMEM_OF_DECLARE(vdec, "amlogic, vdec-memory", vdec_mem_setup);
/*
uint force_hevc_clock_cntl;
EXPORT_SYMBOL(force_hevc_clock_cntl);

module_param(force_hevc_clock_cntl, uint, 0664);
*/
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
module_param_string(checksum_info, checksum_info, 128, 0664);
MODULE_PARM_DESC(checksum_info, "\n checksum_info\n");

module_param_string(checksum_filename, checksum_filename, 128, 0664);
MODULE_PARM_DESC(checksum_filename, "\n checksum_filename\n");
static struct param_entry decoder_common_params[] = {
	PARAM_UINT(debug),
	PARAM_UINT(debug_trace_num),
	PARAM_INT(hevc_max_reset_count),
	PARAM_UINT(clk_config),
	PARAM_INT(step_mode),
	PARAM_INT(debugflags),
	PARAM_INT(parallel_decode),
	PARAM_INT(fps_detection),
	PARAM_INT(fps_clear),
	PARAM_INT(force_nosecure_even_drm),
	PARAM_INT(disable_switch_single_to_mult),
	PARAM_UINT(debug_meta),
	PARAM_UINT(dec_time_stat_flag),
	PARAM_UINT(dec_time_stat_reset),
	PARAM_UINT(fps30_high_bandwidth_ms),
	PARAM_UINT(fps60_high_bandwidth_ms),
	PARAM_UINT(force_no_head_mode),
	PARAM_INT(frameinfo_flag),
	PARAM_INT(v4lvideo_add_di),
	PARAM_INT(v4lvideo_add_ppmgr),
	PARAM_BOOL(use_t5d_driver),
	PARAM_INT(max_di_instance),
	PARAM_INT(max_supported_di_instance),
	PARAM_INT(debug_vdetect),
	PARAM_INT(rdma_mode),
	PARAM_UINT(mmu_copy_enable),
	PARAM_UINT(mmu_copy_dynamic_alloc_buffer),
	PARAM_UINT(one_pack_multi_f_set_align_size),
	PARAM_UINT(rate_time_avg_cnt),
	PARAM_UINT(frame_fps),
	PARAM_UINT(code_rate_avg_threshold_hi),
	PARAM_UINT(rate_time_avg_threshold_hi),
	PARAM_UINT(rate_time_avg_threshold_lo),
	PARAM_UINT(mediasync_add_di),
	PARAM_UINT(decoder_bw_config),
	PARAM_UINT(mediasync_add_amlvideo2),
	PARAM_UINT(fc_debug),
	PARAM_UINT(aux_enable),
	PARAM_UINT(size_yuv_buf),
	PARAM_UINT(checksum_start_count),
	PARAM_UINT(checksum_enable),
	PARAM_INT(vdec_ge2d_debug),
	PARAM_UINT(iframe_size_threshold),
	PARAM_UINT(enable_scatter_input_feature),
	PARAM_UINT(mc_lazy_load),
	{ /* sentinel */ }
};
module_param_cb(params, &key_value_param_ops, &decoder_common_params, 0644);
#endif
MEDIA_PARAM(mc_lazy_load, uint, 0664);
MEDIA_PARAM(debug, uint, 0664);
MEDIA_PARAM(debug_trace_num, uint, 0664);
MEDIA_PARAM(hevc_max_reset_count, int, 0664);
MEDIA_PARAM(clk_config, uint, 0664);
MEDIA_PARAM(step_mode, int, 0664);
MEDIA_PARAM(debugflags, int, 0664);
MEDIA_PARAM(parallel_decode, int, 0664);
MEDIA_PARAM(fps_detection, int, 0664);
MEDIA_PARAM(fps_clear, int, 0664);
MEDIA_PARAM(force_nosecure_even_drm, int, 0664);
MEDIA_PARAM(disable_switch_single_to_mult, int, 0664);
MEDIA_PARAM(debug_meta, uint, 0664);
MEDIA_PARAM(dec_time_stat_flag, uint, 0664);
MEDIA_PARAM(dec_time_stat_reset, uint, 0664);
MEDIA_PARAM(fps30_high_bandwidth_ms, uint, 0664);
MEDIA_PARAM(fps60_high_bandwidth_ms, uint, 0664);
MEDIA_PARAM(force_no_head_mode, uint, 0664);
MEDIA_PARAM(enable_scatter_input_feature, uint, 0664);

MEDIA_PARAM(frameinfo_flag, int, 0664);
MODULE_PARM_DESC(frameinfo_flag, "\n frameinfo_flag\n");
MEDIA_PARAM(v4lvideo_add_di, int, 0664);
MODULE_PARM_DESC(v4lvideo_add_di, "\n v4lvideo_add_di\n");
MEDIA_PARAM(v4lvideo_add_ppmgr, int, 0664);
MODULE_PARM_DESC(v4lvideo_add_ppmgr, "\n v4lvideo_add_ppmgr\n");
MEDIA_PARAM(use_t5d_driver, bool, 0664);
MODULE_PARM_DESC(use_t5d_driver, "\n use_t5d_driver\n");
MEDIA_PARAM(max_di_instance, int, 0664);
MODULE_PARM_DESC(max_di_instance, "\n max_di_instance\n");
MEDIA_PARAM(max_supported_di_instance, int, 0664);
MODULE_PARM_DESC(max_supported_di_instance, "\n max_supported_di_instance\n");
MEDIA_PARAM(debug_vdetect, int, 0664);
MODULE_PARM_DESC(debug_vdetect, "\n debug_vdetect\n");
MEDIA_PARAM(rdma_mode, int, 0664);
MODULE_PARM_DESC(rdma_mode, "\n rdma_enable\n");

MEDIA_PARAM(mmu_copy_enable, uint, 0664);
MODULE_PARM_DESC(mmu_copy_enable, "\n mmu_copy_enable\n");

MEDIA_PARAM(mmu_copy_dynamic_alloc_buffer, uint, 0664);
MODULE_PARM_DESC(mmu_copy_dynamic_alloc_buffer, "\n mmu_copy_dynamic_alloc_buffer\n");

MEDIA_PARAM(one_pack_multi_f_set_align_size, uint, 0664);
MODULE_PARM_DESC(one_pack_multi_f_set_align_size, "\n ammvdec_mpeg12 one_pack_multi_f_set_align_size\n");

MEDIA_PARAM(rate_time_avg_cnt, uint, 0664);
MODULE_PARM_DESC(rate_time_avg_cnt, "\n rate_time_avg_cnt\n");

MEDIA_PARAM(frame_fps, uint, 0664);
MODULE_PARM_DESC(frame_fps, "\n frame_fps\n");

MEDIA_PARAM(code_rate_avg_threshold_hi, uint, 0664);
MODULE_PARM_DESC(code_rate_avg_threshold_hi, "\n code_rate_avg_threshold_hi\n");

MEDIA_PARAM(rate_time_avg_threshold_hi, uint, 0664);
MODULE_PARM_DESC(rate_time_avg_threshold_hi, "\n rate_time_avg_threshold_hi\n");

MEDIA_PARAM(rate_time_avg_threshold_lo, uint, 0664);
MODULE_PARM_DESC(rate_time_avg_threshold_lo, "\n rate_time_avg_threshold_lo\n");

MEDIA_PARAM(mediasync_add_di, uint, 0664);
MODULE_PARM_DESC(mediasync_add_di, "\n mediasync_add_di\n");

MEDIA_PARAM(decoder_bw_config, uint, 0664);
MODULE_PARM_DESC(decoder_bw_config, "\n decoder_bw_config\n");

MEDIA_PARAM(mediasync_add_amlvideo2, uint, 0664);
MODULE_PARM_DESC(mediasync_add_amlvideo2, "\n mediasync_add_amlvideo2\n");

MEDIA_PARAM(fc_debug, uint, 0664);
MODULE_PARM_DESC(fc_debug, "\n frame check debug\n");

MEDIA_PARAM(aux_enable, uint, 0664);
MODULE_PARM_DESC(aux_enable, "\n aux data check debug\n");

MEDIA_PARAM(size_yuv_buf, uint, 0664);
MODULE_PARM_DESC(size_yuv_buf, "\n size_yuv_buf\n");

MEDIA_PARAM(checksum_start_count, uint, 0664);
MODULE_PARM_DESC(checksum_start_count, "\n checksum_start_count\n");

MEDIA_PARAM(checksum_enable, uint, 0664);
MODULE_PARM_DESC(checksum_enable, "\n checksum_enable\n");

MEDIA_PARAM(vdec_ge2d_debug, int, 0664);
MODULE_PARM_DESC(vdec_ge2d_debug, "\n vdec_ge2d_debug\n");

MEDIA_PARAM(iframe_size_threshold, uint, 0664);
MODULE_PARM_DESC(iframe_size_threshold, "\n iframe_size_threshold\n");

/*
*module_init(vdec_module_init);
*module_exit(vdec_module_exit);
*/
#define CREATE_TRACE_POINTS
#include "vdec_trace.h"
MODULE_DESCRIPTION("AMLOGIC vdec driver");
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Tim Yao <timyao@amlogic.com>");
