// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

/* Standard Linux Headers */
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/errno.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/poll.h>
#include <linux/workqueue.h>
#include <linux/time.h>
#include <linux/mm.h>
#include <asm/div64.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_fdt.h>
#include <linux/of_reserved_mem.h>
#include <linux/of_irq.h>
#include <linux/cma.h>
#include <linux/dma-buf.h>
#include <linux/scatterlist.h>
#include <linux/mm_types.h>
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <linux/dma-map-ops.h>
#include <linux/sched/clock.h>
#include <linux/ktime.h>
#include <linux/hrtimer.h>
/*#include <linux/amlogic/iomap.h>*/
/*#include <linux/amlogic/media/registers/register_map.h>*/
#include <linux/fdtable.h>
#include <linux/extcon.h>
/* Amlogic Headers */
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/vfm/vframe_provider.h>
#include <linux/amlogic/media/vfm/vframe_receiver.h>
#include <linux/amlogic/media/frame_sync/timestamp.h>
#include <linux/amlogic/media/frame_sync/tsync.h>
#include <linux/amlogic/media/frame_provider/tvin/tvin_v4l2.h>
#include <linux/amlogic/media/video_sink/video.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#ifdef CONFIG_AMLOGIC_LCD
#include "../../../vout/lcd/lcd_common.h"
#include <linux/amlogic/media/vout/lcd/lcd_vout.h>
#endif
#if IS_ENABLED(CONFIG_AMLOGIC_TEE)
#include <linux/amlogic/tee.h>
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
#include <linux/amlogic/media/vpu_secure/vpu_secure.h>
#endif
#include <linux/amlogic/media/vrr/vrr.h>
#include <linux/amlogic/media/dpss/frc_common_x.h>
/* Local Headers */
#include "../tvin_global.h"
#include "../hdmirx/hdmi_rx_drv_ext.h"
#include "../tvin_format_table.h"
#include "../tvin_frontend.h"
#include "../tvin_global.h"

#include "vdin_regs.h"
#include "vdin_drv.h"
#include "vdin_ctl.h"
#include "vdin_sm.h"
#include "vdin_vf.h"
#include "vdin_canvas.h"
#include "vdin_afbce.h"
#include "vdin_v4l2_dbg.h"
#include "vdin_hdr.h"
#include "vdin_v4l2_if.h"
#include "vdin_mem_scatter.h"

#include <linux/amlogic/gki_module.h>

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#else
#include <linux/amlogic/media/amdolbyvision/dolby_vision_ext.h>
#endif

#define VDIN_DRV_NAME		"vdin"
#define VDIN_DEV_NAME		"vdin"
#define VDIN_CLS_NAME		"vdin"
#define PROVIDER_NAME		"vdin"

#define VDIN_DV_NAME		"dv_vdin"

#define VDIN_PUT_INTERVAL (HZ / 100)   /* 10ms, #define HZ 100 */

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#define VDIN_SCALE_FACTOR 1000
#endif

static dev_t vdin_devno;
static struct class *vdin_class;
static unsigned int vdin_addr_offset[VDIN_MAX_DEVS] = {0, 0x80, 0x400};
static unsigned int vdin_addr_offset_afbc_a9[VDIN_MAX_DEVS] = {0, 0x50, 0x0};
static struct vdin_dev_s *vdin_devp[VDIN_MAX_DEVS];
static unsigned long mem_start, mem_end;
static unsigned int use_reserved_mem;

struct vdin_set_canvas_addr_s vdin_set_canvas_addr[VDIN_CANVAS_MAX_CNT];
struct vdin_set_canvas_addr_s vdin_set_canvas_addr_sub[VDIN_CANVAS_MAX_CNT];
static DECLARE_WAIT_QUEUE_HEAD(vframe_waitq);

static unsigned int phase_lock_flag;

unsigned int max_ignore_frame_cnt = 2;
unsigned int skip_frame_debug;

/* viu isr select:
 * enable viu_hw_irq for the bandwidth is enough on gxbb/gxtvbb and later ic(s)
 */
static bool de_fmt_flag;

static unsigned int g_disp_count;/* Multiple display */

u32 vdin_cfg_444_to_422_wmif_en;

bool vf_log_enable = true;
bool vf_log_fe = true;
bool vf_log_be = true;
unsigned int vf_list_dbg;
unsigned int vf_move_print_cnt;

struct param_entry vdin_params[] = {
	PARAM_BOOL(vf_log_enable),
	PARAM_BOOL(vf_log_fe),
	PARAM_BOOL(vf_log_be),
	PARAM_UINT(vf_list_dbg),
	PARAM_UINT(vf_move_print_cnt),
};

module_param_cb(debug_vdin, &key_value_param_ops, &vdin_params, 0644);

/* module_param(vrr_input_switch_frames, int, 0664);
 *MODULE_PARM_DESC(vrr_input_switch_frames,
 *		 "vrr input M_CONST switch <n> frames");
 */

/*
 * the check flag in vdin_isr
 * bit0:bypass stop check,bit1:bypass cyc check
 * bit2:bypass vsync check,bit3:bypass vga check
 */

int vdin_delay_num;
module_param(vdin_delay_num, int, 0664);
MODULE_PARM_DESC(vdin_delay_num, "vdin_delay_num vdin debug information");

unsigned int vdin_game_mode_dly = 3;
module_param(vdin_game_mode_dly, uint, 0664);
MODULE_PARM_DESC(vdin_game_mode_dly, "vdin_game_mode_dly");

static unsigned int panel_reverse;
struct vdin_hist_s vdin1_hist;

//for game frc mute
static struct hrtimer vdin_game_frc_hrtimer;

int irq_max_count;

enum tvin_force_color_range_e color_range_force = COLOR_RANGE_AUTO;

int vpu_dev_register_flag;
struct vpu_dev_s *vpu_dev_clk_gate;
struct vpu_dev_s *vpu_dev_mem_pd_vdin0;
struct vpu_dev_s *vpu_dev_mem_pd_vdin1;
struct vpu_dev_s *vpu_dev_mem_pd_afbce;
struct vdin_measure_ctl_s g_vdin_msr_ctl;

static void vdin_backup_histgram(struct vframe_s *vf, struct vdin_dev_s *devp);

char *vf_get_receiver_name(const char *provider_name);

static int vdin_get_video_reverse(char *str)
{
	unsigned char *ptr = str;
	if (strstr(ptr, "1"))
		panel_reverse = 1;
	return 0;
}
__setup("video_reverse=", vdin_get_video_reverse);

static const struct vframe_operations_s vdin_vf_ops = {
	.peek = vdin_vf_peek,
	.get  = vdin_vf_get,
	.put  = vdin_vf_put,
	.event_cb = vdin_event_cb,
	.vf_states = vdin_vf_states,
};

/*
 * not game mode vdin has one frame
 * delay this interface get vdin
 * whether has two frame delay
 * return
 *	0: vdin is one delay
 *	1: vdin is two delay
 */
int get_vdin_add_delay_num(void)
{
	if (vdin_delay_num)
		return 1;
	else
		return 0;
}
EXPORT_SYMBOL(get_vdin_add_delay_num);

unsigned int get_vdin_buffer_num(void)
{
	struct vdin_dev_s *vdin0_devp = vdin_devp[0];

	if (vdin0_devp)
		return vdin0_devp->frame_buff_num_bak;
	else
		return 0;
}
EXPORT_SYMBOL(get_vdin_buffer_num);

unsigned int get_vdin_buffer_num_frc(void)
{
	struct vdin_dev_s *vdin0_devp = vdin_devp[0];

	if (vdin0_devp)
		return vdin0_devp->frame_buff_num; //for frc game
	else
		return 0;
}
EXPORT_SYMBOL(get_vdin_buffer_num_frc);

unsigned int get_vdin_status(bool stop_en)
{
	unsigned int flags = 0;

	struct vdin_dev_s *vdin0_devp = vdin_devp[0];
	struct vdin_dev_s *vdin_sub_devp;/* sub port for t3x */
	struct vdin_dev_s *vdin_loopback_devp = NULL;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (is_meson_t3x_cpu()) {
		vdin_sub_devp = vdin_devp[1];
		vdin_loopback_devp = vdin_devp[2];
	} else {
		vdin_sub_devp = NULL;
		vdin_loopback_devp = vdin_devp[1];
	}
#else
	vdin_sub_devp = NULL;
	vdin_loopback_devp = vdin_devp[1];
#endif

	if (vdin0_devp) {
		mutex_lock(&vdin0_devp->fe_lock);
		if (vdin0_devp->flags & VDIN_FLAG_DEC_STARTED)
			flags |= (BIT0);
		//if (stop_en)
		//	vdin_self_stop_dec(vdin0_devp);
		mutex_unlock(&vdin0_devp->fe_lock);
	}

	if (vdin_loopback_devp) {
		mutex_lock(&vdin_loopback_devp->fe_lock);
		if (vdin_loopback_devp->flags & VDIN_FLAG_DEC_STARTED)
			flags |= (BIT1);
		if (stop_en)
			vdin_self_stop_dec(vdin_loopback_devp);
		mutex_unlock(&vdin_loopback_devp->fe_lock);
	}
	/* The second rx input on t3x */
	if (vdin_sub_devp) {
		mutex_lock(&vdin_sub_devp->fe_lock);
		if (vdin_sub_devp->flags & VDIN_FLAG_DEC_STARTED)
			flags |= (BIT2);
		//if (stop_en)
		//	vdin_self_stop_dec(vdin_sub_devp);
		mutex_unlock(&vdin_sub_devp->fe_lock);
	}

	return flags;
}
EXPORT_SYMBOL(get_vdin_status);

/* describe:
 *	hdmirx call this function update prop when package reception done
 *	this call after vdin_isr
 * return value:
 *	true: state change
 *	false: state not change
 */
void tvin_update_vdin_prop(u8 port_type, u8 pkt_type)
{
	int ret;
	struct tvin_state_machine_ops_s *sm_ops;
	struct vframe_s *update_wr_vf = NULL;
	struct vdin_dev_s *devp = NULL;
	ulong flags;

	if (port_type == TVIN_PORT_MAIN)
		devp = vdin_devp[0];
	else if (port_type == TVIN_PORT_SUB)
		devp = vdin_devp[1];
	else
		return;
	if (!devp || !devp->frontend || !devp->frontend->sm_ops)
		return;

	if (!IS_HDMI_SRC(devp->parm.port))
		return;

	if (devp->debug.bypass_update_prop)
		return;

	sm_ops = devp->frontend->sm_ops;

	spin_lock_irqsave(&devp->isr_lock, flags);
	switch (pkt_type) {
	case PKT_TYPE_SPD:
		if (sm_ops->get_spd_info)
			sm_ops->get_spd_info(devp->frontend, &devp->prop, devp->port_type);
		break;
	case PKT_TYPE_DRM:
		if (sm_ops->get_hdr_info)
			sm_ops->get_hdr_info(devp->frontend, &devp->prop, devp->port_type);
		break;
	default:
		if (sm_ops->get_sig_property)
			sm_ops->get_sig_property(devp->frontend, &devp->prop, devp->port_type);
		break;
	}

	/* T6X: sync HDMI up_sample bits on prop.up_sample_en change.
	 * get_sig_property() above refreshes devp->prop.up_sample_en every
	 * DE rise when state >= FSM_SIG_STABLE. vdin_set_top() only runs at
	 * vdin_start_dec(), so the bits would not be updated when PPS state
	 * changes after start_dec. Update them here on every change.
	 */
	if (devp->prop.up_sample_en != devp->pre_prop.up_sample_en) {
		vdin_configure_up_sample(devp);
		devp->pre_prop.up_sample_en = devp->prop.up_sample_en;
	}

	if (devp->mute_cnt) {
		devp->mute_cnt--;
		if (devp->mute_cnt == 0)
			set_video_mute(VDIN_MUTE_SET, false);
	}
	ret = vdin_package_done_check_state(devp);
	if (ret) {
		if (devp->game_mode & VDIN_GAME_MODE_1_2) {
			if ((ret & BIT1) && !devp->mute_cnt) {
				if (devp->debug.vdin_isr_monitor)
					pr_info("%s vdin%d,irq_cnt:%d,game:%d\n", __func__,
						devp->index, devp->irq_cnt, devp->game_mode);
				set_video_mute_vcbus(VDIN_MUTE_SET, true);
				set_video_mute(VDIN_MUTE_SET, true);
				devp->mute_cnt = devp->dts_config.vdin_mut_cnt;
			}
			vdin_pause_hw_write(devp, 0);
		}

		vdin_vf_skip_all_disp(devp->vfp);
		vdin_drop_frame_info(devp, "de start state chg");
	}

	if ((devp->debug.change_get_drm & CURRENT_FRAME_GET_PROP) &&
	    devp->last_wr_vfe && (devp->game_mode & VDIN_GAME_MODE_1 ||
	    devp->game_mode & VDIN_GAME_MODE_2)) {
		update_wr_vf = &devp->last_wr_vfe->vf;
		vdin_set_drm_data(devp, update_wr_vf);
		vdin_set_vframe_prop_info(update_wr_vf, devp);
		vdin_set_freesync_data(devp, update_wr_vf);
	}
	//if (sm_ops->hdmi_clr_pkts)
	//	sm_ops->hdmi_clr_pkts(devp->frontend, devp->port_type);
	spin_unlock_irqrestore(&devp->isr_lock, flags);

	if (devp->debug.vdin_isr_monitor & DBG_RX_UPDATE_VDIN_PROP && update_wr_vf)
		pr_info("%s: index:%d disp:%d game:%d\n",
			__func__, update_wr_vf->index,
			update_wr_vf->index_disp, devp->game_mode);
	else if (devp->debug.vdin_isr_monitor & DBG_RX_UPDATE_VDIN_PROP)
		pr_info("%s: game:%d\n", __func__, devp->game_mode);
}
EXPORT_SYMBOL(tvin_update_vdin_prop);

void tvin_notify_vdin_skip_frame(unsigned int drop_num, enum tvin_port_type_e port_type)
{
	struct vdin_dev_s *devp = port_type ? vdin_devp[1] : vdin_devp[0];

	if (!devp || !(devp->flags & VDIN_FLAG_ISR_EN))
		return;

	vdin_vf_skip_all_disp(devp->vfp);

	if (devp->game_mode & VDIN_GAME_MODE_2)
		vdin_pause_hw_write(devp, 0);

	devp->frame_drop_num = drop_num;
	vdin_drop_frame_info(devp, "tvin notify skip frame");
}
EXPORT_SYMBOL(tvin_notify_vdin_skip_frame);

bool tvin_get_game_mode_status(u8 port_type)
{
	struct vdin_dev_s *devp = port_type ? vdin_devp[1] : vdin_devp[0];

	if (!devp)
		return false;

	if (devp->game_mode)
		return true;
	else
		return false;
}
EXPORT_SYMBOL(tvin_get_game_mode_status);

/* vdin1 only: mark per-path validity when one frame period ends.*/
static void vdin_frame_valid(struct vdin_dev_s *devp, struct vf_entry *vfe)
{
	if (!vfe || devp->hw_core != VDIN_HW_CORE_LITE)
		return;

	vfe->mif_frame_valid = 0;
	vfe->afbce_frame_valid = 0;

	if (devp->vdin_irq_flag)
		return;

	if (devp->vd1_sts_afbce && !devp->vd1_afbce_pause)
		vfe->afbce_frame_valid = 1;

	if (vdin_dual_disp_mif_on(devp))
		vfe->mif_frame_valid = 1;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_BUFFER)
		pr_info("irq:%d vf:%d mif_v:%d afbce_v:%d ch1_hw:%d sw:%d phy:0x%lx\n",
			devp->irq_cnt, vfe->vf.index, vfe->mif_frame_valid, vfe->afbce_frame_valid,
			devp->local_var.vd1_ch1_hw_en, devp->vd1_para_io.sw,
			vfe->vf.canvas0_config[0].phy_addr);
}

/* A9 vdin1 mif path requires notifying the HWC of the current frame's security status. */
static void vdin_mif_secure(struct vdin_dev_s *devp, struct vf_entry *vfe)
{
	if (!vfe || devp->hw_core != VDIN_HW_CORE_LITE ||
	    devp->dtdata->hw_ver != VDIN_HW_A9)
		return;
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	vdin_get_secure_state(devp);
	vfe->mif_secure = devp->secure_video ? 1 : 0;
#endif
}

/* refresh vdin0 hdcp from hdmi frontend */
static void vdin_update_hdcp(struct vdin_dev_s *devp, struct vf_entry *vfe)
{
	struct vdin_dev_s *vdin0_devp = vdin_devp[0];

	if (IS_ERR_OR_NULL(vdin0_devp))
		return;

	if (IS_HDMI_SRC(vdin0_devp->parm.port) &&
	    (vdin0_devp->flags & VDIN_FLAG_DEC_STARTED))
		vfe->hdcp_sts = vdin0_devp->prop.hdcp_sts ? 1 : 0;
	else
		vfe->hdcp_sts = 0;
}

static void vdin_timer_func(struct timer_list *t)
{
	/*struct vdin_dev_s *devp = (struct vdin_dev_s *)arg;*/
	struct vdin_dev_s *devp = from_timer(devp, t, timer);

	/* state machine routine */
	tvin_smr(devp);
	/* add timer */
	devp->timer.expires = jiffies + VDIN_PUT_INTERVAL;
	add_timer(&devp->timer);
}

/* vdin0/1/2 share one measure clk,if not inuse,disable it */
static void vdin_measure_clk_ctl(struct vdin_dev_s *devp, bool on_off)
{
	mutex_lock(&g_vdin_msr_ctl.msr_lock);
	if (on_off) {
		if (!g_vdin_msr_ctl.is_clk_enabled && devp->msr_clk) {
			clk_prepare_enable(devp->msr_clk);
			g_vdin_msr_ctl.is_clk_enabled = true;
			pr_info("%s(vdin%d),msr clk enabled\n", __func__, devp->index);
		}
		g_vdin_msr_ctl.inuse |= (1 << devp->index);
	} else {
		g_vdin_msr_ctl.inuse &= ~(1 << devp->index);
	}
	if (devp->debug.vdin_dbg_en)
		pr_info("%s(vdin%d),on_off:%d,inuse=0x%x,msr:%d hz,clk_en:%d\n",
			__func__, devp->index, on_off, g_vdin_msr_ctl.inuse,
			devp->msr_clk_val, g_vdin_msr_ctl.is_clk_enabled);
	if (!g_vdin_msr_ctl.inuse && devp->msr_clk && g_vdin_msr_ctl.is_clk_enabled) {
		clk_disable_unprepare(devp->msr_clk);
		g_vdin_msr_ctl.is_clk_enabled = false;
		pr_info("%s(vdin%d), msr clk disabled\n", __func__, devp->index);
	}
	mutex_unlock(&g_vdin_msr_ctl.msr_lock);
}

/*
 * 1. find the corresponding frontend according to the port & save it.
 * 2. set default register, including:
 *		a. set default write canvas address.
 *		b. mux null input.
 *		c. set clock auto.
 *		a&b will enable hw work.
 * 3. call the callback function of the frontend to open.
 * 4. register provider.
 * 5. create timer for state machine.
 *
 * port: the port supported by frontend
 * index: the index of frontend
 * 0 success, otherwise failed
 */
int vdin_open_fe(enum tvin_port_e port, int index,  struct vdin_dev_s *devp)
{
	struct tvin_frontend_s *fe = tvin_get_frontend(port, index);
	int ret = 0;

	if (!fe) {
		pr_err("%s(%d): not supported port 0x%x\n",
		       __func__, devp->index, port);
		return -1;
	}

	devp->frontend = fe;
	devp->parm.port = port;

	devp->parm.info.status = TVIN_SIG_STATUS_NULL;
	/* clear color para*/
	memset(&devp->pre_prop, 0, sizeof(devp->pre_prop));
	 /* clear color para*/
	memset(&devp->prop, 0, sizeof(devp->prop));
	devp->prop.raw_color_fmt = TVIN_COLOR_FMT_MAX;

	if (devp->frontend->dec_ops && devp->frontend->dec_ops->open)
		ret = devp->frontend->dec_ops->open(devp->frontend,
			port, devp->port_type);
	/* check open status */
	if (ret)
		return 1;

	if (IS_HDMI_SRC(port) || IS_TVAFE_SRC(port)) {
		/* init vdin state machine */
		tvin_smr_init(devp);
		/* for 5.4 init_timer(&devp->timer);*/
		/*devp->timer.data = (ulong)devp;*/
		devp->timer.function = vdin_timer_func;
		devp->timer.expires = jiffies + VDIN_PUT_INTERVAL;
		add_timer(&devp->timer);
	}
	devp->flags |= VDIN_FLAG_DEC_OPENED;

	pr_info("%s port:0x%x ok\n", __func__, port);
	return 0;
}

/* 1. disable hw work, including:
 *		a. mux null input.
 *		b. set clock off.
 * 2. delete timer for state machine.
 * 3. unregister provider & notify receiver.
 * 4. call the callback function of the frontend to close.
 */
void vdin_close_fe(struct vdin_dev_s *devp)
{
	/* avoid null pointer oops */
	if (!devp) {
		pr_info("%s: null pointer\n", __func__);
		return;
	}

	if (IS_HDMI_SRC(devp->parm.port) || IS_TVAFE_SRC(devp->parm.port))
		del_timer_sync(&devp->timer);
	if (devp->frontend && devp->frontend->dec_ops->close) {
		devp->frontend->dec_ops->close(devp->frontend, devp->port_type);
		devp->frontend = NULL;
	}
	devp->parm.port = TVIN_PORT_NULL;
	devp->parm.info.fmt  = TVIN_SIG_FMT_NULL;
	devp->parm.info.status = TVIN_SIG_STATUS_NULL;

	devp->flags &= (~VDIN_FLAG_DEC_OPENED);

	devp->event_info.event_sts = TVIN_SIG_CHG_CLOSE_FE;
	vdin_send_event(devp, devp->event_info.event_sts);

	pr_info("%s ok\n", __func__);
}

void vdin_frame_lock_check(struct vdin_dev_s *devp, int state)
{
	struct vrr_notifier_data_s vrr_data;

	if (devp->hw_core == VDIN_HW_CORE_LITE || devp->work_mode == VDIN_WORK_MD_V4L)
		return;

	vrr_data.input_src = VRR_INPUT_TVIN;
	vrr_data.target_vfreq_num = devp->parm.info.fps;
	vrr_data.target_vfreq_den = 1;
	vrr_data.vrr_priority = vrr_instead_vlock();
	vrr_data.vrr_mode = devp->prop.vtem_data.vrr_en ||
			devp->prop.qms_plus_flag ||
			(vdin_check_is_spd_data(devp) &&
			(devp->prop.spd_data.data[5] >> 1 & 0x7));
	/* save vrr_mode status */
	devp->vrr_data.vrr_mode = vrr_data.vrr_mode;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VRR_DATA)
		pr_info("vdin%d,vrr_data:%d %d;vrr_mode:%d,game:%d,state:%d\n", devp->index,
			vrr_data.target_vfreq_num, vrr_data.vrr_priority, vrr_data.vrr_mode,
			devp->game_mode, state);

	if (state) {
		if (devp->game_mode) {
			aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_ON, &vrr_data);
			devp->vrr_data.frame_lock_vrr_en = vrr_data.vrr_mode ||
				vrr_data.vrr_priority;
		} else {
			if (devp->vrr_data.frame_lock_vrr_en) {
				aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_OFF, &vrr_data);
			}
			devp->vrr_data.frame_lock_vrr_en = false;
		}
	} else {
		if (devp->vrr_data.frame_lock_vrr_en) {
			aml_vrr_atomic_notifier_call_chain(FRAME_LOCK_EVENT_OFF, &vrr_data);
		}
		devp->vrr_data.frame_lock_vrr_en = false;
	}
}

#ifdef CONFIG_AMLOGIC_LCD
static enum hrtimer_restart vdin_game_frc_timer_callback(struct hrtimer *timer)
{
	// struct vdin_dev_s *devp =
	struct aml_lcd_drv_s *pdrv = aml_lcd_get_driver(0);

	if (!pdrv)
		return HRTIMER_NORESTART;

	lcd_mute_set(pdrv, 0);

	return HRTIMER_NORESTART;
}
#endif

/*set lcd mute for game frc*/
void game_frc_set_lcd_mute(struct vdin_dev_s *devp)
{
#ifdef CONFIG_AMLOGIC_LCD
	struct aml_lcd_drv_s *pdrv = aml_lcd_get_driver(0);

	if (!pdrv || !devp)
		return;
	// frc vpp mute
	lcd_mute_set(pdrv, 1);
	vdin_game_frc_hrtimer.function = vdin_game_frc_timer_callback;
	if (!devp->game_frc_mute_time)
		devp->game_frc_mute_time = 1100;
	hrtimer_start(&vdin_game_frc_hrtimer,
		ms_to_ktime(devp->game_frc_mute_time), HRTIMER_MODE_REL);
#endif
}

void vdin_game_frc_check(struct vdin_dev_s *devp, int state)
{
#ifdef CONFIG_AMLOGIC_MEDIA_DPSS
	struct game_frc_s frc_data;

	// if (!state)
		// if (devp->vdin_game_frc && devp->game_mode) {
			//notify close game frc
		frc_data.vdin_stop_dec = 0;
		vdin_game_frc_notify(&frc_data);
		// }
#endif
}

static inline void vdin_get_in_out_fps(struct vdin_dev_s *devp)
{
	unsigned int vinfo_out_fps = 0;
	const struct vinfo_s *vinfo = NULL;

	vinfo = get_current_vinfo();
	if (devp->dtdata->hw_ver >= VDIN_HW_T7 && IS_HDMI_SRC(devp->parm.port)) {
		/* get vin fps */
		if (devp->cycle != 0)
			devp->vdin_std_duration = DIV_ROUND_CLOSEST(devp->msr_clk_val, devp->cycle);
		else
			devp->vdin_std_duration = devp->parm.info.fps;
#ifdef CONFIG_AMLOGIC_VOUT_SERVE
		/* get vout fps */
		vinfo_out_fps = vout_frame_rate_measure(1);
#endif
		if (vinfo_out_fps != 0) {
			devp->vinfo_std_duration = vinfo_out_fps / 1000;
		} else {
			devp->vinfo_std_duration =
				vinfo->sync_duration_num / vinfo->sync_duration_den;
		}
	} else {
		devp->vdin_std_duration = devp->parm.info.fps;
		devp->vinfo_std_duration =
			vinfo->sync_duration_num / vinfo->sync_duration_den;
	}
	devp->vout_base_fps = vinfo->sync_duration_num / vinfo->sync_duration_den;
}

static void vdin_update_dbg_fr_ctl(struct vdin_dev_s *devp)
{
	const struct vinfo_s *vinfo;
	unsigned int vin_fps, vout_fps;

	if (!devp)
		return;

	if (vdin_is_vrr_state(devp) || devp->prop.vtem_data.qms_en ||
		devp->prop.qms_plus_flag) {
		devp->force_drop_ctl = 0;
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d fr_ctl: force_drop_ctl=0\n", devp->index);
		return;
	}

	if (devp->debug.dbg_fr_drop_ctl > 1) {
		devp->force_drop_ctl = devp->debug.dbg_fr_drop_ctl;
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d fr_ctl(manual): force_drop_ctl=%u\n",
				devp->index, devp->force_drop_ctl);
		return;
	}

	/* Direct HDMI capture must not be limited by the display refresh rate. */
	if (devp->work_mode == VDIN_WORK_MD_V4L &&
	    IS_HDMI_SRC(devp->parm.port)) {
		devp->force_drop_ctl = 0;
		return;
	}

	vdin_get_in_out_fps(devp);
	vinfo = get_current_vinfo();
	vin_fps = devp->prop.fps;
	/* Round the display rate: 59.94 Hz must not become 59 Hz. */
	vout_fps = DIV_ROUND_CLOSEST(vinfo->sync_duration_num,
				   vinfo->sync_duration_den);

	if (vin_fps <= 50 || !vout_fps || vin_fps <= vout_fps) {
		devp->force_drop_ctl = 0;
		return;
	}

	devp->force_drop_ctl = DIV_ROUND_UP(vin_fps, vout_fps);
	if (devp->debug.vdin_dbg_en)
		pr_info("vdin%d fr_ctl: vin=%u vout=%u force_drop_ctl=%u\n",
			devp->index, vin_fps, vout_fps, devp->force_drop_ctl);
}

static bool vdin_need_game_mode(struct vdin_dev_s *devp)
{
	if (devp->fmt_info_p->scan_mode != TVIN_SCAN_MODE_INTERLACED)
		return true;

	// 1080i maybe has game mode demand
	if ((devp->vdin_function_sel & VDIN_INTERLACE_GAME_MODE) &&
	    devp->fmt_info_p->scan_mode == TVIN_SCAN_MODE_INTERLACED &&
	    devp->fmt_info_p->v_active == 540) {
		if (devp->vdin_function_sel & VDIN_INTERLACE_DROP_BOTTOM)
			devp->interlace_drop_bottom = true;
		return true;
	} else {
		return false;
	}
}

static void vdin_game_mode_check(struct vdin_dev_s *devp)
{
	static int pre_game_frc_config;

	devp->vrr_frame_rate_min = vrr_check_frame_rate_min_hz();
	if (game_mode == 1 && vdin_need_game_mode(devp)) {
		vdin_get_in_out_fps(devp);
		if ((devp->vinfo_std_duration > (devp->vdin_std_duration + 2)) &&
			!devp->vdin_game_frc) {
			/* if vout fps greater than vin fps use mode0 */
			if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0) {
				devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_SWITCH_EN);
			} else {
				devp->game_mode = VDIN_GAME_MODE_0;
			}
		} else if (devp->parm.info.fps >= devp->vrr_frame_rate_min &&
			devp->parm.info.fps <= 144) {
			if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0) {
				devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_1 |
					VDIN_GAME_MODE_SWITCH_EN);
			} else {
				devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_1);
			}
		} else if ((devp->parm.info.fps >= VDIN_VRR_MIN_FRAME_RATE &&
			   devp->parm.info.fps < devp->vrr_frame_rate_min) &&
			   !devp->vdin_game_frc) {
			if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0) {
				devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_SWITCH_EN);
			} else {
				devp->game_mode = VDIN_GAME_MODE_0;
			}
		} else {
			devp->game_mode = VDIN_GAME_MODE_0;
		}
	} else if (game_mode == 2) {/*for debug force game mode*/
		devp->game_mode = (VDIN_GAME_MODE_0 | VDIN_GAME_MODE_1);
	} else if (game_mode == 3) {/*for debug force game mode*/
		devp->game_mode = (VDIN_GAME_MODE_0 | VDIN_GAME_MODE_2);
	} else if (game_mode == 4) {/*for debug force game mode*/
		devp->game_mode = VDIN_GAME_MODE_0;
	} else if (game_mode == 5) {/*for debug force game mode*/
		devp->game_mode = (VDIN_GAME_MODE_0 | VDIN_GAME_MODE_1 |
			VDIN_GAME_MODE_SWITCH_EN);
	} else {
		devp->game_mode = 0;
	}

	if (vdin_dv_not_game_mode(devp))
		devp->game_mode = 0;

	phase_lock_flag = 0;

	if (vdin_force_game_mode)
		devp->game_mode = vdin_force_game_mode;
	if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
		if (!vdin_is_dolby_signal_in(devp) && devp->game_mode &&
		    devp->vdin_game_frc_config)
			devp->vdin_game_frc = 1;
		else
			devp->vdin_game_frc = 0;
	}

	if (pre_game_frc_config != devp->vdin_game_frc_config) {
		game_frc_set_lcd_mute(devp); //mute
		pre_game_frc_config = devp->vdin_game_frc_config;
	}

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
		pr_info("%s:game_cfg=0x%x;cur:%#x,force_md:0x%x,fps:%d,vout:%d,frc:%d,frc_cfg:%d\n",
			__func__, game_mode, devp->game_mode,
			vdin_force_game_mode, devp->vdin_std_duration,
			devp->vinfo_std_duration, devp->vdin_game_frc, devp->vdin_game_frc_config);
}

static inline void vdin_game_mode_dynamic_check(struct vdin_dev_s *devp)
{
	if (!vdin_need_game_mode(devp))
		return;

	if (devp->vrr_data.vrr_mode &&
	    devp->vdin_std_duration >= VDIN_VRR_MIN_FRAME_RATE &&
	    (devp->vdin_std_duration < devp->vrr_frame_rate_min ||
	     devp->vout_base_fps > (devp->prop.fps + VDIN_VRR_MIN_FRAME_RATE))) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0)
			devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_SWITCH_EN);
		else
			devp->game_mode = VDIN_GAME_MODE_0;
	} else if (devp->vrr_data.vrr_mode &&
		   devp->vdin_std_duration >= devp->vrr_frame_rate_min) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0)
			devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_1 |
					VDIN_GAME_MODE_SWITCH_EN);
		else
			devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_1);
	} else if (devp->vdin_std_duration < VDIN_VRR_MIN_FRAME_RATE ||
		   (devp->vinfo_std_duration >
		    (devp->vdin_std_duration + 1) * 2)) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0) {
			devp->game_mode &= ~VDIN_GAME_MODE_1;
			devp->game_mode &= ~VDIN_GAME_MODE_2;
		} else {
			devp->game_mode &= ~VDIN_GAME_MODE_SWITCH_EN;
			devp->game_mode &= ~VDIN_GAME_MODE_1;
			devp->game_mode &= ~VDIN_GAME_MODE_2;
		}
	} else if (((devp->vdin_std_duration >= VDIN_VRR_MIN_FRAME_RATE &&
		    devp->vdin_std_duration < devp->vrr_frame_rate_min) ||
		   (devp->vinfo_std_duration >
		    (devp->vdin_std_duration + 2))) && !devp->vdin_game_frc) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0)
			devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_SWITCH_EN);
		else
			devp->game_mode = VDIN_GAME_MODE_0;
	} else {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && panel_reverse == 0)
			devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_1 |
					VDIN_GAME_MODE_SWITCH_EN);
		else
			devp->game_mode = (VDIN_GAME_MODE_0 |
					VDIN_GAME_MODE_1);
	}

	if (vdin_dv_not_game_mode(devp))
		devp->game_mode = 0;

	if (vdin_force_game_mode)
		devp->game_mode = vdin_force_game_mode;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
		pr_info("%s vrr_mode:%d,game cur(%#x)in fps:%d out fps:%d cycle:%#x\n",
			__func__, devp->vrr_data.vrr_mode, devp->game_mode,
			devp->vdin_std_duration, devp->vinfo_std_duration, devp->cycle);
}

void vdin_game_mode_reconfig(struct vdin_dev_s *devp)
{
	if (devp->debug.bypass_game_dyn_fmt)
		return;

	/* 444 in:game on,output 444,game off,output 422 */
	if (!vdin_is_444_input(devp->prop.color_format) ||
	   (!game_mode && vdin_is_convert_to_422(devp->format_convert)) ||
	   (game_mode && vdin_is_convert_to_444(devp->format_convert))) {
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
			pr_info("vdin%d,game:%d %d,color_format:%d\n", devp->index,
				game_mode, devp->game_mode, devp->prop.color_format);
		return;
	}

	if (devp->game_mode_chg == VDIN_GAME_MODE_CHK) {
		devp->flags |= VDIN_FLAG_DYN_RECONFIG;
		devp->game_mode_dly = devp->put_frame_cnt + vdin_game_mode_dly;
	}
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
		pr_info("vdin%d,game:%d,cvt:%d,flags:%#x\n",
			devp->index, devp->game_mode, devp->format_convert, devp->flags);
}

void vdin_dyn_fmt(struct vdin_dev_s *devp)
{
	if (devp->debug.bypass_game_dyn_fmt)
		return;

	if (!vdin_is_444_input(devp->prop.color_format)) {
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
			pr_info("vdin%d,game:%d,color_format:%d\n",
				devp->index, devp->game_mode, devp->prop.color_format);
		return;
	}

	if (!vdin_pc_mode) {
		devp->flags |= VDIN_FLAG_DYN_RECONFIG;
		devp->game_mode_dly = devp->put_frame_cnt + vdin_game_mode_dly;
	}
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
		pr_info("vdin%d,game:%d,cvt:%d,flags:%#x\n",
			devp->index, devp->game_mode, devp->format_convert, devp->flags);
}

/* game mode changed while vdin dec have started
 * game_mode,zero:OFF,non-zero:ON
 */
void vdin_game_mode_chg(struct vdin_dev_s *devp,
	unsigned int old_mode, unsigned int new_mode)
{
	ulong flags = 0;

	if (old_mode == new_mode)
		return;

	if (devp->flags & VDIN_FLAG_DEC_STARTED) {
		spin_lock_irqsave(&devp->isr_lock, flags);
		/* game_mode change */
		if (old_mode != new_mode)
			devp->game_mode_chg = VDIN_GAME_MODE_CHK;
		else
			devp->game_mode_chg = VDIN_GAME_MODE_UN_CHG;
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
			pr_info("%s;game,old:%d,new:%d,chg:%d;game cur:%#x\n",
				__func__, old_mode, new_mode,
				devp->game_mode_chg, devp->game_mode);
		game_mode = new_mode;
		vdin_game_mode_reconfig(devp);
		spin_unlock_irqrestore(&devp->isr_lock, flags);
	}
}

static bool vdin_is_vlock_locked(struct vdin_dev_s *devp)
{
	if (((vlock_get_phlock_flag() && vlock_get_vlock_flag()) || frame_lock_vrr_lock_status()) &&
		!devp->force_unlock)
		return true;
	else
		return false;
}

static void vdin_game_mode_transfer(struct vdin_dev_s *devp)
{
	unsigned int steps = 0;

	if (!devp->game_mode || devp->vdin_function_sel & VDIN_GAME_NOT_TANSFER)
		return;

	devp->vrr_frame_rate_min = vrr_check_frame_rate_min_hz();
	vdin_get_in_out_fps(devp);
	/*switch to game mode 2 from game mode 1,otherwise may appear blink*/
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1)) {
		if (devp->game_mode & VDIN_GAME_MODE_SWITCH_EN) {
			vdin_game_mode_dynamic_check(devp);
			/* make sure phase lock(5s) */
			if (devp->prop.fps && devp->parm.info.fps) /* vrr case */
				steps = max(1U, devp->parm.info.fps / devp->prop.fps);
			else
				steps = 1;
			if (vdin_is_vlock_locked(devp))
				phase_lock_flag += steps;
			else
				phase_lock_flag = 0;
			if ((phase_lock_flag >= devp->dts_config.game_mode_phlock_switch_frames &&
				!frame_lock_type_vrr_lock()) || (frame_lock_type_vrr_lock() &&
				phase_lock_flag >= devp->dts_config.game_mode_switch_frames)) {
				/* vrr mode vinfo_std_duration not correct so separate judgment */
				if (devp->vrr_data.vrr_mode &&
				    devp->vdin_std_duration >= VDIN_VRR_MIN_FRAME_RATE &&
					(devp->vin_base_fps <= 30 || devp->vout_base_fps >
						devp->vin_base_fps * 2)) {
					/* lcd not switch to input base fps */
					devp->game_mode = VDIN_GAME_MODE_0;
				} else if (devp->vrr_data.vrr_mode &&
					((devp->vdin_std_duration >= VDIN_VRR_MIN_FRAME_RATE &&
					devp->vdin_std_duration < devp->vrr_frame_rate_min) ||
					(devp->vout_base_fps > devp->vin_base_fps))) {
					/*1 to 2 need delay more than one vf*/
					devp->game_mode = (VDIN_GAME_MODE_0 |
						VDIN_GAME_MODE_1);
				} else if (devp->vrr_data.vrr_mode &&
					   devp->vdin_std_duration >= devp->vrr_frame_rate_min) {
					devp->game_mode = (VDIN_GAME_MODE_0 |
						VDIN_GAME_MODE_2);
				} else if (devp->vdin_std_duration < VDIN_VRR_MIN_FRAME_RATE ||
					   (devp->vinfo_std_duration >
					    (devp->vdin_std_duration + 1) * 2)) {
					devp->game_mode &= ~VDIN_GAME_MODE_1;
					devp->game_mode &= ~VDIN_GAME_MODE_2;
				} else if ((devp->vdin_std_duration >= VDIN_VRR_MIN_FRAME_RATE &&
					    devp->vdin_std_duration < devp->vrr_frame_rate_min) ||
					   (devp->vinfo_std_duration >
					    (devp->vdin_std_duration + 2) &&
					    !vrr_hdr_latency())) {
					devp->game_mode = (VDIN_GAME_MODE_0 |
						VDIN_GAME_MODE_1);
				} else {
					devp->game_mode = (VDIN_GAME_MODE_0 |
						VDIN_GAME_MODE_2);
				}
				phase_lock_flag = 0;
				if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
					pr_info("game 0x%x, lock:%d,%d. fps:%d %d\n",
						devp->game_mode, phase_lock_flag, steps,
						devp->vdin_std_duration,
						devp->vinfo_std_duration);
			}
		} else {
			/* if phase lock fail, exit game mode and re-entry
			 * after phase lock
			 */
			if (!vdin_is_vlock_locked(devp)) {
				if (phase_lock_flag++ >= 1) {
					vdin_game_mode_dynamic_check(devp);
					phase_lock_flag = 0;
					/* vlock need reset automatic,
					 * vlock will re-lock
					 */
				}
			} else if (vdin_is_vrr_state(devp) &&
				   !(devp->game_mode & VDIN_GAME_MODE_2)) {
				vdin_game_mode_dynamic_check(devp);
			}
		}
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
			pr_info("1-lock_cnt:%d, mode:%x in fps:%d out fps:%d.%d %d %d\n",
				phase_lock_flag, devp->game_mode,
				devp->vdin_std_duration, devp->vinfo_std_duration,
				vlock_get_phlock_flag(), vlock_get_vlock_flag(),
				frame_lock_vrr_lock_status());
	} else {
		if (devp->frame_cnt >= devp->dts_config.game_mode_switch_frames &&
		    (devp->game_mode & VDIN_GAME_MODE_SWITCH_EN)) {
			if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME) {
				pr_info("switch to game mode (0x%x-->0x5), frame_cnt=%d\n",
					devp->game_mode, devp->frame_cnt);
			}
			devp->game_mode = (VDIN_GAME_MODE_0 | VDIN_GAME_MODE_2);
		}
	}

	if (devp->prop.vtem_data.qms_en)
		devp->game_mode = (VDIN_GAME_MODE_0 | VDIN_GAME_MODE_SWITCH_EN);
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
		pr_info("%s game mode cur:0x%x\n", __func__, devp->game_mode);
}

static void vdin_handle_game_mode_chg(struct vdin_dev_s *devp)
{
	unsigned int game_mode_pre, tmp;

	game_mode_pre = devp->game_mode;

	if (devp->vdin_function_sel & VDIN_AUTO_GAME_MODE && !devp->vdin_game_frc) {
		tmp = vdin_is_auto_game_mode(devp);
		if (tmp != devp->auto_game_mode_val) {
			devp->auto_game_flag = true;
			devp->auto_game_mode_val = tmp;
			devp->game_mode_chg = VDIN_GAME_MODE_CHK;
			game_mode = tmp;
		}
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
			pr_info("1-%s game:%d,game mode cur:0x%x\n",
				__func__, game_mode, devp->game_mode);
	}

	if (devp->game_mode_chg == VDIN_GAME_MODE_CHK)
		vdin_game_mode_check(devp);

	vdin_game_mode_transfer(devp);
	if (game_mode_pre != devp->game_mode)
		vdin_frame_lock_check(devp, 1);

#ifdef CONFIG_AMLOGIC_MEDIA_DPSS
	if (devp->vdin_game_frc) {
		if (vdin_get_game_frc_lock_st())
			devp->game_mode |= VDIN_GAME_MODE_1;
		else
			devp->game_mode &= ~VDIN_GAME_MODE_1;
	}
#endif

	/* game mode 1/2 changed, send vf strategy needs to be changed,recycle unused vf */
	if ((game_mode_pre & VDIN_GAME_MODE_1_2) != (devp->game_mode & VDIN_GAME_MODE_1_2)) {
		if (devp->game_mode & VDIN_GAME_MODE_2) {
			if (devp->curr_wr_vfe && devp->curr_wr_vfe->status == VF_STATUS_WM) {
				if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
					pr_info("%s,cur->vf:%d\n", __func__,
						devp->curr_wr_vfe->vf.index);
				receiver_vf_put(&devp->curr_wr_vfe->vf, devp->vfp);
				//devp->curr_wr_vfe = NULL;
			}
		} else if (devp->game_mode & VDIN_GAME_MODE_1) {
			if (devp->curr_wr_vfe)
				devp->curr_wr_vfe->vf.flag |= VFRAME_FLAG_GAME_MODE;
		} else {
			//do nothing
		}
		if (devp->last_wr_vfe && devp->last_wr_vfe->status == VF_STATUS_WM) {
			if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
				pr_info("%s,last->vf:%d\n", __func__,
					devp->last_wr_vfe->vf.index);
			receiver_vf_put(&devp->last_wr_vfe->vf, devp->vfp);
		}
		devp->last_wr_vfe = NULL;
		devp->game_mode_dly = devp->put_frame_cnt + vdin_game_mode_dly;
	}
	devp->game_mode_chg = VDIN_GAME_MODE_UN_CHG;
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_GAME)
		pr_info("%s: game_mode,cfg=0x%x;pre:%#x,cur:%#x,force mode:0x%x,fps:%d,vout:%d\n",
			__func__, game_mode, game_mode_pre, devp->game_mode,
			vdin_force_game_mode, devp->vdin_std_duration,
			devp->vinfo_std_duration);
}

/* vdin_dmabuf_attach_vf */
static bool vdin_uvm_attach_active(struct vdin_dev_s *devp, struct vframe_s *vf)
{
	if (!devp || !vf)
		return false;

	return devp->dtdata->hw_ver == VDIN_HW_A9 &&
	       devp->hw_core == VDIN_HW_CORE_LITE &&
	       vf->index < VDIN_CANVAS_MAX_CNT &&
	       devp->vd1_sts_afbce;
}

static void vdin_uvm_sync_vf(struct vdin_dev_s *devp, struct vframe_s *vf)
{
	struct vdin_set_canvas_addr_s *cvs;
	struct file_private_data *private_data;

	if (!vdin_uvm_attach_active(devp, vf))
		return;

	cvs = &vdin_set_canvas_addr[vf->index];
	private_data = cvs->uvm_private_data;
	if (!private_data) {
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_BUFFER)
			pr_info("private_data null\n");
		return;
	}

	private_data->vf = *vf;
	private_data->vf_p = vf;
}

static void vdin_uvm_bind_vf(struct vdin_dev_s *devp, struct vframe_s *vf)
{
	struct vdin_set_canvas_addr_s *cvs;
	struct file_private_data *private_data;
	int ret = 0;

	if (!vdin_uvm_attach_active(devp, vf))
		return;

	cvs = &vdin_set_canvas_addr[vf->index];
	if (!cvs->dma_buffer)
		return;

	if (!dmabuf_is_uvm(cvs->dma_buffer)) {
		ret = -1;
		goto error;
	}

	if (!cvs->uvm_private_data) {
		private_data = v4lvideo_get_file_private_data(cvs->dma_buffer->file, 1);
		if (!private_data) {
			ret = -2;
			goto error;
		}
		cvs->uvm_private_data = private_data;
	}

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_BUFFER)
		pr_info("uvm_bind_vf%d,s_type:%#x %#x,depth:%#x\n",
			vf->index, vf->source_type, vf->type, vf->bitdepth);

	vdin_uvm_sync_vf(devp, vf);

	return;
error:
	pr_info("dma buffer attach vf failed,ret=%d\n", ret);
	return;
}

/*
 *based on the bellow parameters:
 *	a.h_active	(vf->width = devp->h_active)
 *	b.v_active	(vf->height = devp->v_active)
 *function: init vframe
 *1.set source type & mode
 *2.set source signal format
 *3.set pixel aspect ratio
 *4.set display ratio control
 *5.init slave vframe
 *6.set slave vf source type & mode
 */

static void vdin_vf_init(struct vdin_dev_s *devp)
{
	int i = 0;
	unsigned int chroma_id = 0, addr = 0, index = 0;
	struct vf_entry *master, *slave;
	struct vframe_s *vf;
	struct vf_pool *p = devp->vfp;
	enum tvin_scan_mode_e	scan_mode;
	unsigned int chroma_size = 0;
	unsigned int luma_size = 0;
	ulong phy_c_addr = 0;

	index = devp->index;
	/* const struct tvin_format_s *fmt_info = tvin_get_fmt_info(fmt); */
	if (devp->debug.vdin_dbg_en)
		pr_info("%s vdin.%d : (%d of %d);1-[%d %d]\n", __func__,
			index, p->size, p->max_size,
			devp->dv_is_not_std, devp->bypass_tunnel);

	for (i = 0; i < p->size; ++i) {
		master = vf_get_master(p, i);
		if (!master) {
			if (devp->debug.vdin_dbg_en)
				pr_info("vf_get_master = NULL\n");
			return;
		}
		master->flag = VF_FLAG_NORMAL_FRAME;
		vf = &master->vf;
		memset(vf, 0, sizeof(struct vframe_s));
		vf->index = i;
		if (devp->vf_mem_size_small) {
			vf->width = devp->h_shrink_out;
			vf->height = devp->v_shrink_out;
		} else {
			if (devp->debug.dbg_de_interlanced_ctl) {
				vf->width = devp->h_active;
				vf->height = devp->v_active / 2;
			} else {
				vf->width = devp->h_active;
				vf->height = devp->v_active;
			}
		}
		if (devp->game_mode != 0)
			vf->flag |= VFRAME_FLAG_GAME_MODE;
		if (devp->vdin_pc_mode)
			vf->flag |= VFRAME_FLAG_PC_MODE;
		if (devp->dv_is_not_std || devp->bypass_tunnel ||
			vdin_dv_is_hw5(devp) ||
			vdin_force_format_for_decontour(devp))
			vf->type_ext |= VIDTYPE_EXT_BYPASS_DETUNNEL;
		else
			vf->type_ext &= ~VIDTYPE_EXT_BYPASS_DETUNNEL;
		if (devp->is_422_12bit_enabled &&
			devp->afbce_valid && vdin_is_dolby_signal_in(devp))
			vf->type_ext |= VIDTYPE_EXT_DETUNNEL_ENABLED;
		if (devp->vdin_game_frc)
			vf->flag_ext |= VDIN_GAME_FRC_FLAG_EN;
		scan_mode = devp->fmt_info_p->scan_mode;
#ifndef VDIN_DYNAMIC_DURATION
		vf->duration = devp->fmt_info_p->duration;
#endif
		/* init canvas config */
		/* if output fmt is nv21 or nv12 ,
		 * use the two continuous canvas for one field
		 */
		if (vdin_is_convert_to_nv21(devp->format_convert)) {
			chroma_size = devp->canvas_w * devp->canvas_h / 2;
			luma_size = devp->canvas_w * devp->canvas_h;
			if (!devp->baddr_en) {
				chroma_id = (vdin_canvas_ids[index][(vf->index << 1) + 1]) << 8;
				addr = vdin_canvas_ids[index][vf->index << 1] | chroma_id;
			}
			vf->plane_num = 2;
		} else if (vdin_is_convert_to_422(devp->format_convert) &&
			(devp->dtdata->hw_ver == VDIN_HW_T6W ||
			devp->dtdata->hw_ver == VDIN_HW_T6X) &&
			devp->yuv422_2plane_en) {
			chroma_size = devp->canvas_w * devp->canvas_h;
			luma_size = devp->canvas_w * devp->canvas_h;
			if (!devp->baddr_en) {
				chroma_id = (vdin_canvas_ids[index][(vf->index << 1) + 1]) << 8;
				addr = vdin_canvas_ids[index][vf->index << 1] | chroma_id;
			}
			vf->plane_num = 2;
		} else {
			addr = vdin_canvas_ids[index][vf->index];
			vf->plane_num = 1;
		}
		if (devp->dtdata->hw_ver >= VDIN_HW_T7 &&
		    i < devp->canvas_max_num && devp->baddr_en) {
			/* use phy address */
			vf->canvas0Addr = (u32)-1;
			vf->canvas1Addr = (u32)-1;
			/*save phy address to vf*/

			vf->canvas0_config[0].phy_addr = devp->vf_mem_start[i];
			vf->canvas0_config[0].width = devp->canvas_w;
			vf->canvas0_config[0].height = devp->canvas_h;
			vf->canvas0_config[0].block_mode = 0;

			if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
				pr_info("vf canvas0 addr:%d paddr:0x%lx w:%d v:%d\n",
					addr,
					vf->canvas0_config[0].phy_addr,
					vf->canvas0_config[0].width,
					vf->canvas0_config[0].height);

			if (vf->plane_num == 2) {
				if (devp->work_mode == VDIN_WORK_MD_V4L &&
					devp->v4l2_fmt.fmt.pix_mp.num_planes == 2)
					phy_c_addr = devp->vf_mem_c_start[i];
				else
					phy_c_addr = devp->vf_mem_start[i] + luma_size;
				vf->canvas0_config[1].phy_addr = phy_c_addr;
				vf->canvas0_config[1].width = devp->canvas_w;
				vf->canvas0_config[1].height =
						devp->canvas_h / vf->plane_num;
				vf->canvas0_config[1].block_mode = 0;
				/*if (vdin_dbg_en)*/
				/*	pr_info("vf canvas0 addr:%d paddr:0x%x w:%d v:%d\n",*/
				/*		addr,*/
				/*		vf->canvas0_config[0].phy_addr,*/
				/*		vf->canvas0_config[0].width,*/
				/*		vf->canvas0_config[0].height);*/
			}
			master->phy_y_addr_bak = vf->canvas0_config[0].phy_addr;
			master->phy_c_addr_bak = vf->canvas0_config[1].phy_addr;
		} else {
			vf->canvas0Addr = addr;
			vf->canvas1Addr = addr;
		}
		devp->vf_canvas_id[i] = addr;

		/* init afbce config */
		if (devp->afbce_info) {
			vf->compHeadAddr = devp->afbce_info->fm_head_paddr[i];
			vf->compBodyAddr = devp->afbce_info->fm_body_paddr[i];
			vf->compWidth  = devp->h_active;
			vf->compHeight = devp->v_active;
		}
		if ((scan_mode == TVIN_SCAN_MODE_INTERLACED &&
		     (!(devp->parm.flag & TVIN_PARM_FLAG_2D_TO_3D) &&
		     devp->parm.info.fmt != TVIN_SIG_FMT_NULL)) ||
		     IS_TVAFE_ATV_SRC(devp->parm.port)) {
			vf->height <<= 1;
			vf->compHeight <<= 1;
		}
		/* keeper config */
		vf->mem_handle = devp->vf_codec_mem[i];
		/* set source type & mode */
		vdin_set_source_type(devp, vf);
		vdin_set_source_mode(devp, vf);
		/* set source signal format */
		vf->sig_fmt = devp->parm.info.fmt;
		/* set pixel aspect ratio */
		vdin_set_pixel_aspect_ratio(devp, vf);
		/*set display ratio control */
		vdin_set_display_ratio(devp, vf);
		if (IS_HDMI_SRC(devp->parm.port))
			vdin_set_hdmi_channel_id(devp, vf);
		vdin_set_source_bitdepth(devp, vf);
		vdin_set_lossy_param(devp, vf);
		vdin_uvm_bind_vf(devp, vf);
		/* init slave vframe */
		slave	= vf_get_slave(p, i);
		if (!slave)
			continue;
		slave->flag = master->flag;
		memset(&slave->vf, 0, sizeof(struct vframe_s));
		slave->vf.index   = vf->index;
		slave->vf.width   = vf->width;
		slave->vf.height	   = vf->height;
		slave->vf.duration    = vf->duration;
		slave->vf.ratio_control   = vf->ratio_control;
		slave->vf.canvas0Addr = vf->canvas0Addr;
		slave->vf.canvas1Addr = vf->canvas1Addr;
		/* set slave vf source type & mode */
		slave->vf.source_type = vf->source_type;
		slave->vf.source_mode = vf->source_mode;
		slave->vf.bitdepth = vf->bitdepth;
		if (devp->debug.vdin_dbg_en)
			pr_info("\t%2d: 0x%2x %ux%u, duration = %u;type(%#x,%#x)\n",
				vf->index, vf->canvas0Addr, vf->width,
				vf->height, vf->duration, vf->type, vf->type_ext);
	}
}

#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
__maybe_unused static void vdin_rdma_irq(void *arg)
{
	struct vdin_dev_s *devp = arg;
	int ret;

	ret = rdma_config(devp->rdma_handle,
			  (devp->rdma_enable & 1) ?
			  devp->rdma_irq : RDMA_TRIGGER_MANUAL);
	if (ret == 0)
		devp->flags_isr |= VDIN_FLAG_RDMA_DONE;
	else
		devp->flags_isr &= ~VDIN_FLAG_RDMA_DONE;

	devp->rdma_irq_cnt++;
	devp->rdma_undone_cnt = 0;
}
__maybe_unused static struct rdma_op_s vdin_rdma_op[VDIN_MAX_DEVS];

__maybe_unused static void vdin_rdma_read_irq(void *arg)
{
	struct vdin_dev_s *devp = arg;
	int ret;
	int read_rdma_trigger = RDMA_TRIGGER_VDIN0_INPUT;/* vdin vsync trigger */

	ret = rdma_config(devp->rdma_read_handle,
		read_rdma_trigger | RDMA_READ_MASK);
	if (ret == 0)
		devp->flags_isr |= VDIN_FLAG_RDMA_READ_DONE;
	else
		devp->flags_isr &= ~VDIN_FLAG_RDMA_READ_DONE;

	devp->rdma_read_irq_cnt++;
	devp->rdma_read_undone_cnt = 0;
}

__maybe_unused static struct rdma_op_s vdin_rdma_read_op;
#endif

void vdin_double_write_confirm(struct vdin_dev_s *devp)
{
	/* enable double write only afbce is supported */
	if (devp->double_wr_cfg && devp->afbce_valid) {
		devp->double_wr = 1;
	} else {
		devp->double_wr = 0;
		devp->afbce_valid = 0;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	/* CAN NOT use dw due to h shrink lose color when dv tunnel signal in */
	if (vdin_is_dolby_signal_in(devp) &&
		!(devp->vdin_function_sel & VDIN_AFBCE_DOLBY)) {
		/*if (devp->dtdata->hw_ver < VDIN_HW_T7)*/
		devp->double_wr = 0;
		devp->afbce_valid = 0;
		if (devp->debug.vdin_dbg_en)
			pr_info("dv in dw %d\n", devp->double_wr);
	}
#endif
	if (devp->double_wr && (devp->afbce_flag & VDIN_AFBCE_EN_422_12BIT) &&
		((vdin_is_dolby_signal_in(devp) &&
		!(vdin_dv_is_hw2(devp) || vdin_dv_is_hw5(devp)) &&
		(devp->afbc_format_convert == VDIN_FORMAT_CONVERT_YUV_YUV444 ||
		devp->afbc_format_convert == VDIN_FORMAT_CONVERT_RGB_RGB) &&
		!vdin_force_format_for_decontour(devp)) ||
		devp->debug.force_afbce_422_12bit == 2)) {
		devp->is_422_12bit_enabled = true;
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d,422_12bit_enabled\n", devp->index);
	} else {
		devp->is_422_12bit_enabled = false;
	}

	if (vdin_force_format_for_decontour(devp) && vdin_dv_is_sink_led(devp))
		devp->detunnel_enabled = true;
	else
		devp->detunnel_enabled = false;
}

static u32 vdin_is_delay_vfe2rd_list(struct vdin_dev_s *devp)
{
	if (devp->index == 0 && !game_mode &&
	    devp->work_mode != VDIN_WORK_MD_V4L) {
		return 1;
	} else {
		return 0;
	}
}

/* For DV HW5 on T3X/T6W only */
void vdin_dv_hw5_init(struct vdin_dev_s *devp)
{
	if ((!is_meson_t3x_cpu() && !is_meson_t6w_cpu() && !is_meson_t6x_cpu()) ||
		devp->work_mode == VDIN_WORK_MD_V4L)
		return;

	//not dv input,return
	if (!(vdin_is_dolby_signal_in(devp) &&
	    devp->index == devp->dv.dv_path_idx &&
	    !devp->dv_is_not_std))
		return;

	/* Debugging commands take priority */
	if (!devp->debug.dbg_dv_hw5) {
		devp->dv_hw5.hw5_ctl = 0xc;
		devp->dv_hw5.dw_out_w = 0;
		devp->dv_hw5.dw_out_h = 0;
		devp->dv_hw5.dw_dfmt = TVIN_YUV444;
		devp->afbce_flag |=
			(VDIN_AFBCE_EN_1080P | VDIN_AFBCE_EN_720P | VDIN_AFBCE_EN_SMALL);
		pr_info("t3x dv hw5 init %#x\n", devp->afbce_flag);
	}
	if ((devp->dtdata->hw_ver == VDIN_HW_T6W || devp->dtdata->hw_ver == VDIN_HW_T6X) &&
		vdin_dv_is_source_led(devp) && devp->dbg_force_one_buffer != 3)
		devp->dv_hw5.is_auto_mute_needed = true;
}

bool vdin_over_pixel_clock(unsigned short h, unsigned short v, unsigned short fps)
{
	unsigned long input_pixel_clock = (unsigned long)h * v * fps;

	return (input_pixel_clock > VDIN_LITE_CORE_MAX_PIXEL_CLOCK ||
		(h == 3840 && v == 1080 && fps >= 120));
}

static void vdin_is_crop_valid(struct vdin_dev_s *devp, struct vdin_parm_s  *para)
{
	if (para->crop[0] || para->crop[1] ||
		para->crop[2] || para->crop[3])
		devp->prop.loopback_crop_en = true;
	else
		devp->prop.loopback_crop_en = false;

	if (devp->prop.loopback_crop_en)
		pr_info("vdin%d crop_en=%d top=%d, left=%d, width=%d, height=%d\n",
			devp->index, devp->prop.loopback_crop_en,
			para->crop[0], para->crop[1],
			para->crop[2], para->crop[3]);
}

int vdin_crop_parm_adjust(struct vdin_dev_s *devp, struct vdin_parm_s  *para)
{
	u32	h_active, v_active;

	unsigned short	dest_h_active;
	unsigned short	dest_v_active;

	dest_h_active = rounddown(para->dest_h_active, devp->canvas_align);
	if (para->dest_h_active != dest_h_active)
		para->dest_h_active = dest_h_active;

	dest_v_active = rounddown(para->dest_v_active, 2);
	if (para->dest_v_active != dest_v_active)
		para->dest_v_active = dest_v_active;

	devp->dest_h_active = para->dest_h_active;
	devp->dest_v_active = para->dest_v_active;

	vdin_is_crop_valid(devp, para);

	if (devp->prop.loopback_crop_en) {
		devp->prop.hs = para->crop[1];
		devp->prop.he = para->h_active - para->crop[2] - para->crop[1];
		devp->prop.vs = para->crop[0];
		devp->prop.ve = para->v_active - para->crop[3] - para->crop[0];

		h_active = para->h_active - devp->prop.hs - devp->prop.he;
		v_active = para->v_active - devp->prop.vs - devp->prop.ve;

		if (h_active > devp->dest_h_active)
			devp->prop.scaling4w = devp->dest_h_active;
		else
			devp->prop.scaling4w = h_active;

		if (v_active > devp->dest_v_active)
			devp->prop.scaling4h = devp->dest_v_active;
		else
			devp->prop.scaling4h = v_active;
	} else {
		if (para->h_active > devp->dest_h_active)
			devp->prop.scaling4w = devp->dest_h_active;
		else
			devp->prop.scaling4w = para->h_active;

		if (para->v_active > devp->dest_v_active)
			devp->prop.scaling4h = devp->dest_v_active;
		else
			devp->prop.scaling4h = para->v_active;
	}

		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
			pr_info("crop=[%d %d %d %d], dest=[%dx%d], scale=[%dx%d]\n",
				devp->prop.hs, devp->prop.he, devp->prop.vs, devp->prop.ve,
				devp->dest_h_active, devp->dest_v_active,
				devp->prop.scaling4w, devp->prop.scaling4h);
	return 0;
}

bool vdin_support_axis_change(struct vdin_dev_s *devp)
{
	if ((devp->parm.port == TVIN_PORT_VIU1_WB0_VD1 ||
		devp->parm.port == TVIN_PORT_VIU2_VD1) &&
		devp->dts_config.dynamic_crop_en) {
		return true;
	} else {
		return false;
	}
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
int vdin_axis_parm_adjust(struct vdin_dev_s *devp, struct vdin_parm_s  *para)
{
	memset(devp->cur_axis, 0, sizeof(devp->cur_axis));
	memset(devp->last_axis, 0, sizeof(devp->last_axis));

	if (vdin_support_axis_change(devp) &&
		vdin_get_video_ready_state(devp->parm.port)) {
		if (devp->parm.port == TVIN_PORT_VIU1_WB0_VD1)
			get_vdx_real_axis(0, devp->cur_axis);
		else if (devp->parm.port == TVIN_PORT_VIU2_VD1)
			get_vdx_real_axis(1, devp->cur_axis);

		memcpy(devp->last_axis, devp->cur_axis, sizeof(devp->cur_axis));
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
			pr_info("vdin%d cur axis [%d %d %d %d], last axis [%d %d %d %d]\n",
				devp->index,
				devp->cur_axis[0], devp->cur_axis[1],
				devp->cur_axis[2], devp->cur_axis[3],
				devp->last_axis[0], devp->last_axis[1],
				devp->last_axis[2], devp->last_axis[3]);
	}

	return 0;
}

static bool vdin_is_axis_change(struct vdin_dev_s *devp)
{
	devp->prop.loopback_axis_en = false;

	if (vdin_support_axis_change(devp) &&
		vdin_get_video_ready_state(devp->parm.port)) {
		if (devp->parm.port == TVIN_PORT_VIU1_WB0_VD1)
			get_vdx_real_axis(0, devp->cur_axis);
		else if (devp->parm.port == TVIN_PORT_VIU2_VD1)
			get_vdx_real_axis(1, devp->cur_axis);

		if (devp->cur_axis[0] != devp->last_axis[0] ||
			devp->cur_axis[1] != devp->last_axis[1] ||
			devp->cur_axis[2] != devp->last_axis[2] ||
			devp->cur_axis[3] != devp->last_axis[3]) {
			devp->prop.loopback_axis_en = true;
		} else {
			devp->prop.loopback_axis_en = false;
		}
	}
	return devp->prop.loopback_axis_en;
}

static void vdin_set_axis_info(struct vdin_dev_s *devp)
{
	unsigned short video_w, video_h;
	unsigned short  pre_video_w, pre_video_h;
	unsigned short  scale_x, scale_y;
	bool over_pixel_clock = false;

	video_w = devp->cur_axis[2] - devp->cur_axis[0] + 1;
	video_h = devp->cur_axis[3] - devp->cur_axis[1] + 1;
	pre_video_w = devp->last_axis[2] - devp->last_axis[0] + 1;
	pre_video_h = devp->last_axis[3] - devp->last_axis[1] + 1;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
		pr_info("%s: hv_active from %dx%d to %dx%d\n",
			__func__,
			pre_video_w, pre_video_h,
			video_w, video_h);

	memcpy(devp->last_axis, devp->cur_axis, sizeof(devp->cur_axis));

	if (devp->dtdata->hw_ver == VDIN_HW_T6X &&
		devp->frontend && devp->frontend->sm_ops) {
		devp->prop.loopback_axis_en = false;
		devp->is_axis_changed = true;
		if (vdin_over_pixel_clock(video_w, video_h, devp->frame_rate))
			over_pixel_clock = true;
		else
			over_pixel_clock = false;
		if (!devp->input_over_pixel_clk && over_pixel_clock) {
			pr_info("vdin t6x does not support axis changes %d->%d\n",
				devp->input_over_pixel_clk, over_pixel_clock);
			devp->input_over_pixel_clk = over_pixel_clock;
			viu_check_pixel_clock(over_pixel_clock);
		}
		return;
	}

	if (devp->prop.hs || devp->prop.he ||
		devp->prop.vs || devp->prop.ve) {
		scale_x = (video_w * VDIN_SCALE_FACTOR) / pre_video_w;
		scale_y = (video_h * VDIN_SCALE_FACTOR) / pre_video_h;
		devp->prop.hs = (devp->prop.hs * scale_x) / VDIN_SCALE_FACTOR;
		devp->prop.he = (devp->prop.he * scale_x) / VDIN_SCALE_FACTOR;
		devp->prop.vs = (devp->prop.vs * scale_y) / VDIN_SCALE_FACTOR;
		devp->prop.ve = (devp->prop.ve * scale_y) / VDIN_SCALE_FACTOR;
	} else {
		devp->prop.hs = 0;
		devp->prop.he = 0;
		devp->prop.vs = 0;
		devp->prop.ve = 0;
	}

	devp->fmt_info_p->h_active = video_w;
	devp->fmt_info_p->v_active = video_h;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
		pr_info("%s: crop [%d %d %d %d]\n",
			__func__,
			devp->prop.hs, devp->prop.he,
			devp->prop.vs, devp->prop.ve);

	vdin_set_decimation(devp);
	vdin_set_cutwin(devp, 0);

	if (devp->h_active > devp->dest_h_active)
		devp->prop.scaling4w = devp->dest_h_active;
	else
		devp->prop.scaling4w = devp->h_active;

	if (devp->v_active > devp->dest_v_active)
		devp->prop.scaling4h = devp->dest_v_active;
	else
		devp->prop.scaling4h = devp->v_active;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
		pr_info("%s: %dx%d scale to %dx%d\n",
			__func__, devp->h_active, devp->v_active,
			devp->prop.scaling4w, devp->prop.scaling4h);

	vdin_set_hv_scale(devp);
	vdin_set_wr_ctl_lite(devp);
}
#endif

static void vdin_scale_and_cutwin_handle(struct vdin_dev_s *devp)
{
	u32 vdin0_max_w_h;
	u32 div_h = 1, div_v = 1;
	u32 h_active, v_active;
	u32 h_size = 0, v_size = 0;
	const struct vinfo_s *vinfo = NULL;

	if (!devp || !devp->fmt_info_p)
		return;

	vdin0_max_w_h = devp->dtdata->vdin0_max_w_h;

	if (devp->vdin_function_sel & VDIN_SACALE_4096_2_3840 &&
	    devp->parm.info.fmt == TVIN_SIG_FMT_HDMI_4096_2160_00HZ) {
		devp->prop.scaling4w = 3840;
		devp->prop.scaling4h = 2160;
	}

	h_active = devp->fmt_info_p->h_active /
			(devp->prop.decimation_ratio + 1);
	v_active = devp->fmt_info_p->v_active;

	vinfo = get_current_vinfo();
	if (vinfo && devp->hw_core == VDIN_HW_CORE_NORMAL &&
		devp->dtdata->hw_ver == VDIN_HW_T6X) {
		h_size = devp->vpp_notify_hv_size >> 16;
		v_size = devp->vpp_notify_hv_size & 0xffff;

		if (h_size && h_active >= h_size && !vdin_is_dolby_signal_in(devp))
			devp->prop.scaling4w = h_size;

		if (v_size && v_active >= v_size)
			devp->prop.scaling4h = v_size;
		else if (vinfo->ufr_mode && v_active > vinfo->height)
			devp->prop.scaling4h = vinfo->height;

		devp->cur_ufr_mode = vinfo->ufr_mode;
	}

	if (devp->dv_hw5.hw5_ctl) {
		if (!devp->dv_hw5.dw_out_w && !devp->dv_hw5.dw_out_h) {
			if (h_active > 1920 && v_active > 1080) {
				div_h = 4;
				div_v = 4;
			} else if (h_active > 960) {
				div_h = 2;
				div_v = 2;
			} else {
				div_h = 1;
				div_v = 1;
			}
		} else {
			div_h = devp->dv_hw5.dw_out_w ? devp->dv_hw5.dw_out_w : 2;
			div_v = devp->dv_hw5.dw_out_h ? devp->dv_hw5.dw_out_h : 2;
		}
		//if scaler in vdin_pp_top,aka scl_mode
		if (devp->dv_hw5.hw5_ctl & BIT0) {
			devp->prop.scaling4w = devp->fmt_info_p->h_active / div_h;
			devp->prop.scaling4h = devp->fmt_info_p->v_active / div_v;
		}
		devp->prop.dest_cfmt = devp->dv_hw5.dw_dfmt;
	}

	/* prevent display of resolution beyond specification */
	if (IS_HDMI_SRC(devp->parm.port) && vdin0_max_w_h) {
		if (devp->fmt_info_p->h_active > (vdin0_max_w_h >> 16))
			devp->prop.scaling4w = vdin0_max_w_h >> 16;
		if (devp->fmt_info_p->v_active > (vdin0_max_w_h & 0xffff))
			devp->prop.scaling4h = vdin0_max_w_h & 0xffff;
	}

	if (devp->flags & VDIN_FLAG_MANUAL_CONVERSION) {
		devp->prop.dest_cfmt = devp->debug.dest_cfmt;
		devp->prop.scaling4w = devp->debug.scaling4w;
		devp->prop.scaling4h = devp->debug.scaling4h;
	}

	if (devp->vdin_function_sel & VDIN_CUTWIN_4096_2_3840 &&
	    devp->parm.info.fmt == TVIN_SIG_FMT_HDMI_4096_2160_00HZ) {
		devp->prop.hs = 128;
		devp->prop.he = 128;
	}

	if (devp->debug.cutwin.hs || devp->debug.cutwin.he ||
	    devp->debug.cutwin.vs || devp->debug.cutwin.ve) {
		devp->prop.hs = devp->debug.cutwin.hs;
		devp->prop.he = devp->debug.cutwin.he;
		devp->prop.vs = devp->debug.cutwin.vs;
		devp->prop.ve = devp->debug.cutwin.ve;
	}
	if (devp->debug.vdin_dbg_en)
		pr_info("vdin%d %s %#x,%dx%d active:%ux%u.scaling:%dx%d\n",
			devp->index, __func__, vdin0_max_w_h,
			devp->fmt_info_p->h_active, devp->fmt_info_p->v_active,
			devp->h_active, devp->v_active,
			devp->prop.scaling4w, devp->prop.scaling4h);
}

/* Parameter initialization at startup phase should be placed here */
static void vdin_start_param_init(struct vdin_dev_s *devp)
{
	if (!devp->debug.dbg_dv_hw5)
		memset(&devp->dv_hw5, 0, sizeof(devp->dv_hw5));

	if (devp->debug.conversion)
		devp->flags |= VDIN_FLAG_MANUAL_CONVERSION;

	if (devp->debug.force_bypass_tunnel)
		devp->bypass_tunnel = true;
	else
		devp->bypass_tunnel = false;
	devp->debug.slt_test.vf_check_result = false;
	devp->debug.slt_test.vf_pass_cnt = 0;

	devp->irq_cnt = 0;
	devp->vpu_crash_cnt = 0;
	devp->rdma_irq_cnt = 0;
	devp->frame_cnt = 0;
	devp->put_frame_cnt = 0;
	phase_lock_flag = 0;
	/* vrr lock default:5 seconds */
	devp->dts_config.game_mode_switch_frames = devp->parm.info.fps ?
		devp->parm.info.fps * 5 : 10;
	/* vlock default:60 times */
	devp->dts_config.game_mode_phlock_switch_frames = 60;
	if (devp->debug.switch_frames) {
		devp->dts_config.game_mode_switch_frames = devp->debug.switch_frames;
		devp->dts_config.game_mode_phlock_switch_frames = devp->debug.switch_frames;
	}

	devp->ignore_frames = max_ignore_frame_cnt;
	if (devp->parm.info.fps)
		devp->vs_time_stamp = devp->msr_clk_val / devp->parm.info.fps;
	else
		devp->vs_time_stamp = sched_clock();
	devp->unreliable_vs_cnt = 0;
	devp->unreliable_vs_cnt_pre = 0;
	devp->unreliable_vs_idx = 0;
	devp->drop_hdr_set_sts = 3;
	devp->vdin_isr_drop = devp->vdin_isr_drop_num;
	if (devp->dv.dv_flag)
		color_range_force = COLOR_RANGE_AUTO;
	devp->game_mode_chg = VDIN_GAME_MODE_UN_CHG;
	devp->chg_drop_frame_cnt = 0;
	devp->vrr_on_add_cnt = 0;
	devp->vrr_off_add_cnt = 0;

	devp->force_drop_ctl = 0;
	devp->vdin_drop_ctl_cnt = 0;
	devp->dv.allm_chg_cnt = 0;
	devp->dv.allm1_chg_cnt = 0;
	devp->dv.update_axi_addr = false;
	devp->sg_chg_fps_cnt = 0;
	devp->af_num = VDIN_CANVAS_MAX_CNT;
	/* write vframe as default */
	devp->vframe_wr_en = 1;
	if (devp->dtdata->hw_ver == VDIN_HW_T3X &&
		devp->hw_core == VDIN_HW_CORE_LITE)
		devp->vframe_wr_en_pre = 0;
	else
		devp->vframe_wr_en_pre = 1;
	devp->keystone_vframe_ready = 0;
	devp->rdma_undone_cnt = 0;
	devp->h_skip_en = false;
	devp->v_skip_en = false;
	devp->game_mode_dly = 0;
	devp->chroma_size = 0;
	memset(&devp->stats, 0, sizeof(devp->stats));
	memset(&devp->local_var, 0, sizeof(devp->local_var));
	if (devp->afbce_info)
		memset(devp->afbce_info, 0, sizeof(struct vdin_afbce_s));
	devp->vf_mem_size = 0;
	if (devp->vd1_sts_afbce)
		devp->afbce_flag = 0xf1; //enable afbce
	else if (!devp->vd1_sts_afbce && devp->vd1_sts_mif)
		devp->afbce_flag = 0;
	else
		devp->afbce_flag = devp->dts_config.afbce_flag_cfg;

	if (devp->hw_core == VDIN_HW_CORE_LITE && devp->dtdata->hw_ver == VDIN_HW_T7)
		devp->vdin_drop_num = 1;
	else if (devp->hw_core == VDIN_HW_CORE_NORMAL && devp->parm.info.fps >= 120)
		devp->vdin_drop_num = 7;/* To avoid screen flickering after a self-restart */
	else
		devp->vdin_drop_num = VDIN_DROP_FRAME_NUM_DEF;

	if (devp->debug.vdin_drop_num)/* debug:overwrite the drop number */
		devp->vdin_drop_num = devp->debug.vdin_drop_num & (~DBG_DROP_FRAME_BIT_MASK);

	if (IS_HDMI_SRC(devp->parm.port) && devp->prop.vback < 4) {
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d: HDMI vbp < 4, set delay_line_num to 0.\n", devp->index);
		devp->delay_line_num = 0;
	} else {
		devp->delay_line_num = 2;
	}
}

bool vdin_get_video_ready_state(enum tvin_port_e port)
{
	bool video_ready;

	if ((get_video_enabled(0) &&
		(port == TVIN_PORT_VIU1_VIDEO ||
		port == TVIN_PORT_VIU1_WB0_VD1)) ||
		(get_video_enabled(1) &&
		port == TVIN_PORT_VIU2_VD1))
		video_ready = true;
	else
		video_ready = false;

	return video_ready;
}

unsigned int vdin_check_secure_write_error(struct vdin_dev_s *devp)
{
	if (!is_meson_s6_cpu() || devp->debug.bypass_secure_check)
		return 0;

	if ((devp->secure_en || devp->secure_video) &&
		!devp->mem_protected && !devp->set_canvas_manual && !devp->cfg_dma_buf)
		devp->pause_dec = 1;
	else
		devp->pause_dec = 0;

	return devp->pause_dec;
}

void vdin_get_secure_state(struct vdin_dev_s *devp)
{
	/* for vdin loopback, check secure states */
	switch (devp->parm.port) {
	case TVIN_PORT_VIU1_VIDEO:
	case TVIN_PORT_VIU1_WB0_VD1:
	case TVIN_PORT_VIU1_WB1_VD1:
		devp->secure_video = get_secure_state(VD1_OUT);
		break;

	case TVIN_PORT_VIU1_WB0_VD2:
	case TVIN_PORT_VIU1_WB1_VD2:
		devp->secure_video = get_secure_state(VD2_OUT);
		break;

	case TVIN_PORT_VIU1_WB0_OSD1:
	case TVIN_PORT_VIU1_WB1_OSD1:
		devp->secure_video = get_secure_state(OSD1_VPP_OUT);
		break;

	case TVIN_PORT_VIU1_WB0_OSD2:
	case TVIN_PORT_VIU1_WB1_OSD2:
		devp->secure_video = get_secure_state(OSD2_VPP_OUT);
		break;

	case TVIN_PORT_VIU1_WB0_POST_BLEND:
	case TVIN_PORT_VIU1_WB1_POST_BLEND:
	case TVIN_PORT_VIU1_WB0_VPP:
	case TVIN_PORT_VIU1_WB1_VPP:
	case TVIN_PORT_VIU2_ENCL:
	case TVIN_PORT_VIU2_ENCI:
	case TVIN_PORT_VIU2_ENCP:
		if (devp->dtdata->hw_ver == VDIN_HW_A9)
			/* Obtain the security status from vpp0 and set it for vdin1 mif */
			devp->secure_video = get_secure_state(VPP_OUT);
		else
			devp->secure_video = get_secure_state(POST_BLEND_OUT);
		break;

	default:
		devp->secure_video = 0;
		break;
	}

	if (devp->debug.invert_secure)
		devp->secure_video = devp->secure_video ^ devp->debug.invert_secure;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_SECURE)
		pr_info("secure:%d invert:%d\n",
			devp->secure_video, devp->debug.invert_secure);
}

static void vdin_set_pc_mode(struct vdin_dev_s *devp)
{
	unsigned int vdin_pc_mode_pre = devp->vdin_pc_mode;
	unsigned int vdin_pc_mode_now;

	if ((devp->vdin_function_sel & VDIN_AUTO_PC_MODE) &&
	    vdin_is_auto_pc_mode(devp) && !vdin_pc_mode)
		vdin_pc_mode_now = 1;
	else
		vdin_pc_mode_now = vdin_pc_mode;

	devp->vdin_pc_mode = vdin_pc_mode_now;

	if ((devp->flags & VDIN_FLAG_DEC_STARTED) &&
		vdin_pc_mode_pre != vdin_pc_mode_now) {
		/* set flag for changing pc mode dynamically in ISR */
		devp->flags |= VDIN_FLAG_DYN_RECONFIG;
	} //todo
}

void vdin_register_rdma_read(struct vdin_dev_s *devp)
{
	int ret = 0;

	if ((devp->dtdata->hw_ver == VDIN_HW_T6W || devp->dtdata->hw_ver == VDIN_HW_T6X) &&
		devp->rdma_read_handle > 0 &&
		devp->mem_type == VDIN_MEM_TYPE_SCT) {
		if (devp->debug.reg_addr)
			devp->reg_hnd.reg_addr = devp->debug.reg_addr;
		else
			devp->reg_hnd.reg_addr = VFCE_MIF_PLANE0_MMU_STA;
		ret = rdma_add_read_reg(devp->rdma_read_handle, &devp->reg_hnd);
		if (ret) {
			pr_err("vdin%d error: offset:%d,reg_addr:%#x,ret:%d\n", devp->index,
				devp->reg_hnd.offset, devp->reg_hnd.reg_addr, ret);
		}
		devp->flags_isr |= VDIN_FLAG_RDMA_READ_DONE;
	} else {
		devp->reg_hnd.reg_addr = 0;
		devp->flags_isr &= ~VDIN_FLAG_RDMA_READ_DONE;
	}
}

void vdin_unregister_rdma_read(struct vdin_dev_s *devp)
{
	unsigned int ret;

	if (devp->reg_hnd.reg_addr > 0) {
		ret = rdma_remove_read_reg(devp->rdma_read_handle, &devp->reg_hnd, 1);
		if (ret) {
			pr_err("vdin%d error: offset:%d,reg_addr:%#x,ret:%d\n", devp->index,
				devp->reg_hnd.offset, devp->reg_hnd.reg_addr, ret);
		}
	}
}

/*
 * 1. config canvas base on  canvas_config_mode
 *		0: canvas_config in driver probe
 *		1: start cofigure
 *		2: auto configure
 * 2. recalculate h_active and v_active, including:
 *		a. vdin_set_decimation.
 *		b. vdin_set_cut_win.
 *		c. vdin_set_hv_scale.
 * 3. enable hw work, including:
 *		a. mux null input.
 *		b. set clock auto.
 * 4. set all registers including:
 *		a. mux input.
 * 5. call the callback function of the frontend to start.
 * 6. enable irq .
 */
int vdin_start_dec(struct vdin_dev_s *devp)
{
	struct tvin_state_machine_ops_s *sm_ops;
	struct vf_entry *vfe;
	u32 sts;

	/* avoid null pointer oops */
	if (IS_ERR_OR_NULL(devp->fmt_info_p)) {
		pr_info("[vdin]%s null error.\n", __func__);
		return -1;
	}

	if (devp->index == 0 && devp->dtdata->vdin0_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return -1;
	}

	if (devp->index == 1 && devp->dtdata->vdin1_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return -1;
	}

	/* refuse start dec during suspend period,
	 * otherwise system will not go to suspend due to vdin clk on
	 */
	if (devp->flags & VDIN_FLAG_SUSPEND) {
		pr_info("err:[vdin.%d]%s when suspend.\n",
			devp->index, __func__);
		return -1;
	}
	vdin_start_param_init(devp);
	if (devp->frontend && devp->frontend->sm_ops) {
		sm_ops = devp->frontend->sm_ops;
		if (sm_ops->get_sig_property)
			sm_ops->get_sig_property(devp->frontend, &devp->prop, devp->port_type);

		if (cpu_after_eq(MESON_CPU_MAJOR_ID_GXTVBB))
			vdin_check_hdmi_hdr(devp);

		/* STREAMOFF clears properties while HDMI stays stable for V4L2. */
		if (devp->work_mode == VDIN_WORK_MD_V4L &&
		    IS_HDMI_SRC(devp->parm.port))
			vdin_update_prop(devp);
		pr_info("%s dv:%d hdr:%d allm:0x%x fps:%d sg_type:0x%x ratio:%d,vrr:%d,%d,%d\n",
			__func__,
			devp->dv.dv_flag, devp->prop.vdin_hdr_flag,
			devp->prop.latency.allm_mode, devp->prop.fps,
			devp->parm.info.signal_type,
			devp->parm.info.aspect_ratio,
			devp->vrr_data.vdin_vrr_en_flag,
			devp->prop.vtem_data.vrr_en,
			devp->prop.hdcp_sts);
		if ((!(devp->flags & VDIN_FLAG_V4L2_DEBUG) && devp->index) ||
			devp->work_mode == VDIN_WORK_MD_V4L)
			devp->parm.info.cfmt = devp->prop.color_format;
		if (devp->hw_core == VDIN_HW_CORE_NORMAL && devp->dts_config.secure_cfg) {
			if (devp->prop.hdcp_sts) {
				devp->secure_en = VDIN_SECURE_FLAGS;
				devp->local_var.cur_hdcp_sts = devp->prop.hdcp_sts;
			} else {
				devp->secure_en = VDIN_SECURE_OFF;
				devp->local_var.cur_hdcp_sts = 0;
			}
		}

		vdin_dv_hw5_init(devp);
		vdin_scale_and_cutwin_handle(devp);
	}
	/*gxbb/gxl/gxm use clkb as vdin clk,
	 *for clkb is low speed,which is enough for 1080p process,
	 *gxtvbb/txl use vpu clk for process 4k
	 *g12a use vpu clk for process 4K input buf can't output 4k
	 */
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	if (is_meson_gxl_cpu() || is_meson_gxm_cpu() || is_meson_gxbb_cpu() ||
	    is_meson_txhd_cpu())
		vdin_vpu_clk_gate_on_off(devp, 1);
		/*switch_vpu_clk_gate_vmod(VPU_VPU_CLKB, VPU_CLK_GATE_ON);*/
#endif
	/*enable clk*/
	vdin_clk_on_off(devp, true);
	vdin_sw_reset(devp);
	vdin_set_decimation(devp);
	vdin_set_default_regmap(devp);

	if (devp->dts_config.urgent_en && devp->hw_core == VDIN_HW_CORE_NORMAL)
		vdin_urgent_patch_resume(devp->addr_offset);

	if (vdin_dv_is_not_std_source_led(devp))
		devp->dv_is_not_std = true;

	if (devp->vdin_function_sel & VDIN_AUTO_GAME_MODE) {
		devp->auto_game_mode_val = vdin_is_auto_game_mode(devp);
		game_mode = devp->auto_game_mode_val;
		devp->auto_game_flag = true;
	}

	vdin_set_pc_mode(devp);

	vdin_game_mode_check(devp);
	vdin_get_format_convert(devp);
	devp->curr_wr_vfe = NULL;
	devp->frame_drop_num = 0;
	devp->vfp->skip_vf_num = devp->prop.skip_vf_num;
	if (devp->vfp->skip_vf_num >= VDIN_CANVAS_MAX_CNT)
		devp->vfp->skip_vf_num = 0;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/* check if need enable afbce */
	vdin_afbce_mode_init(devp);
#endif

	vdin_double_write_confirm(devp);
	vdin_set_double_write_regs(devp);

	//only mif config game_frc need 422_2plane,afrc default 422_2plane
	if (devp->vdin_game_frc && !devp->afbce_valid && !devp->double_wr)
		devp->yuv422_2plane_en |= (YUV422_2PLANE_EN << 0);
	else
		devp->yuv422_2plane_en &= ~(YUV422_2PLANE_EN << 0);

	if (de_fmt_flag == 1 &&
	    (devp->prop.vs != 0 ||
	    devp->prop.ve != 0 ||
	    devp->prop.hs != 0 ||
	    devp->prop.he != 0)) {
		devp->prop.vs = 0;
		devp->prop.ve = 0;
		devp->prop.hs = 0;
		devp->prop.he = 0;
		devp->prop.pre_vs = 0;
		devp->prop.pre_ve = 0;
		devp->prop.pre_hs = 0;
		devp->prop.pre_he = 0;
		pr_info("ioctl start dec,restore the cutwin param.\n");
	}
	vdin_set_cutwin(devp, 0);
	vdin_set_hv_scale(devp);
	vdin_dv_tunnel_set(devp);
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_GXTVBB))
		vdin_set_bitdepth(devp, 0);

	/* txl new add fix for hdmi switch resolution cause cpu holding */
	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_TXL)
		vdin_fix_nonstd_vsync(devp);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/* continuous or sct memory;should be located before vdin_set_to_vpp_parm */
	vdin_mem_init(devp);
#endif

	/* reverse/non-reverse write buffer */
	vdin_wr_reverse(devp, devp->parm.h_reverse, devp->parm.v_reverse);

#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	vdin_get_secure_state(devp);
	vdin_check_secure_write_error(devp);
#endif

#ifdef CONFIG_CMA
	vdin_cma_malloc_mode(devp);
	if (vdin_cma_alloc(devp))
		return -1;
	vdin_mem_memset(devp);
#endif

	/* h_active/v_active will be used by bellow calling */
	if (devp->dts_config.canvas_config_mode == 1)
		vdin_canvas_start_config(devp);
	else if (devp->dts_config.canvas_config_mode == 2)
		vdin_canvas_auto_config(devp);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/* After scatter tables are valid (vdin_sct_start); continuous gets maptable here too */
	if (devp->afbce_info && devp->afbce_valid) {
		vdin_afbce_maptable_init(devp);
		vdin_afbce_config(devp);
	}
#endif

	vdin_get_duration_by_fps(devp);
	vdin_update_dbg_fr_ctl(devp);
	devp->vfp->size = devp->vf_mem_max_cnt; /* canvas and afbce compatible */
	vf_pool_init(devp->vfp, devp->vfp->size);
	//vdin_game_mode_check(devp);
	vdin_frame_lock_check(devp, 1);
	vdin_vf_init(devp);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vdin_sct_start(devp)) { /*  request one scatter buffer before start */
		pr_err("vdin%d mem_type=%d,sct start failed!\n",
			devp->index, devp->mem_type);
		return -1;
	}
#endif

	/* screenshot stress test vdin1 hw crash addr need adjust config */
	vfe = provider_vf_peek(devp->vfp);
	if (vfe)
		vdin_frame_write_ctrl_set(devp, vfe, 0);
	else
		pr_info("vdin%d:peek first vframe fail\n", devp->index);

	/* config dolby mem base */
	if (devp->hw_core == VDIN_HW_CORE_NORMAL)
		vdin_dolby_addr_alloc(devp, devp->vfp->size);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vdin_is_dolby_signal_in(devp) &&
	    devp->index == devp->dv.dv_path_idx &&
	    !devp->dv_is_not_std) {
		/* config dolby vision */
		vdin_dolby_config(devp);
		#ifndef VDIN_BRINGUP_NO_VF
		if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
			vf_reg_provider(&devp->dv.dv_vf_provider);
			pr_info("vdin%d provider: dv reg\n", devp->index);
				vf_notify_receiver(VDIN_DV_NAME,
				VFRAME_EVENT_PROVIDER_START, NULL);
		}
		#endif
	} else {
#endif
		/*disable dv mdata write*/
		vdin_dolby_mdata_write_en(devp->addr_offset, 0);
		#ifndef VDIN_BRINGUP_NO_VF
		if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
			vf_reg_provider(&devp->vf_provider);
			pr_info("vdin%d provider: reg\n", devp->index);
			vf_notify_receiver(devp->name,
					   VFRAME_EVENT_PROVIDER_START, NULL);
		}
		#endif
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	}
#endif
	devp->dv.chg_cnt = 0;
	devp->prop.hdr_info.hdr_check_cnt = 0;
	devp->prop.hdr10p_info.hdr10p_check_cnt = 0;
	devp->vrr_data.vrr_chg_cnt = 0;
	devp->vrr_data.freesync_chg_cnt = 0;
	devp->last_wr_vfe = NULL;
	irq_max_count = 0;
	devp->vdin_drop_cnt = 0;
	/* devp->stamp_valid = false; */
	devp->stamp = 0;
	devp->cycle = 0;
	devp->h_cnt64 = 0;

	memset(&devp->parm.histgram[0], 0, sizeof(unsigned short) * 64);

	vdin_get_curr_field_type(devp);

	devp->curr_dv_flag = devp->dv.dv_flag;
	/* configure regs and enable hw */
	vdin_vpu_clk_mem_pd(devp, 1);
	/*switch_vpu_mem_pd_vmod(devp->addr_offset ? VPU_VIU_VDIN1 :*/
	/*		       VPU_VIU_VDIN0,*/
	/*		       VPU_MEM_POWER_ON);*/
	vdin_set_all_regs(devp);
	vdin_hw_enable(devp);
	vdin_set_dv_tunnel(devp);
	vdin_write_mif_or_afbce_init(devp);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_set_dsc_config_t3x(devp, true);
#endif
	//for debug
	vdin_dbg_access_reg(devp, 0);

	sts = vdin_is_delay_vfe2rd_list(devp);
	if (sts) {
		devp->vdin_delay_vfe2rd_list = vdin_delay_num;
	} else {
		devp->vdin_delay_vfe2rd_list = 0;
	}
	vdin_measure_clk_ctl(devp, true);

	if (!(devp->parm.flag & TVIN_PARM_FLAG_CAP) &&
	    devp->frontend &&
	    devp->frontend->dec_ops &&
	    devp->frontend->dec_ops->start &&
	    ((!IS_TVAFE_ATV_SRC(devp->parm.port)) ||
	     ((devp->flags & VDIN_FLAG_SNOW_FLAG) == 0)))
		devp->frontend->dec_ops->start(devp->frontend,
				devp->parm.info.fmt, devp->port_type);
	else
		pr_info("vdin%d not do frontend start flags=0x%x parm.flag=0x%x\n",
			devp->index, devp->flags, devp->parm.flag);

#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
	/*it is better put after all reg init*/
	if (devp->rdma_enable && devp->rdma_handle > 0) {
		devp->flags |= VDIN_FLAG_RDMA_ENABLE;
		devp->flags_isr |= VDIN_FLAG_RDMA_DONE;
	} else {
		pr_info("vdin%d rdma enable:%d handle:%d\n",
			devp->index, devp->rdma_enable, devp->rdma_handle);
	}
#endif
	vdin_set_to_vpp_parm(devp);
	vdin_register_rdma_read(devp);
	vrr_check_dec(1);

	if (devp->debug.vdin_dbg_en)
		pr_info("****[%s]ok!****\n", __func__);
#ifdef CONFIG_AM_TIMESYNC
	if (devp->parm.port != TVIN_PORT_VIU1) {
		/*disable audio&video sync used for libplayer*/
		tsync_set_enable(0);
		/* enable system_time */
		timestamp_pcrscr_enable(1);
		pr_info("****[%s]disable tysnc& enable system time!****\n",
			__func__);
	}
#endif
	if (devp->debug.vdin_time_en)
		pr_info("vdin.%d start time: %ums, run time:%ums.\n",
			devp->index, jiffies_to_msecs(jiffies),
			jiffies_to_msecs(jiffies) - devp->start_time);

	return 0;
}

void vdin_self_start_dec(struct vdin_dev_s *devp)
{
	int ret;

	if (devp->flags & VDIN_FLAG_DEC_STARTED) {
		pr_err("already flags\n");
		return;
	}

	if (devp->debug.vdin_dbg_en)
		pr_info("%s in\n", __func__);

	ret = vdin_start_dec(devp);
	if (ret) {
		pr_err("%s(%d) error, start dec fail\n",
			__func__, devp->index);
		return;
	}

	devp->flags |= VDIN_FLAG_DEC_STARTED;
	if (devp->parm.port != TVIN_PORT_VIU1 ||
	    devp->dts_config.viu_hw_irq != 0) {
		/*enable irq */
		enable_irq(devp->irq);
		devp->flags |= VDIN_FLAG_ISR_EN;
		vdin_calculate_isr_interval_value(devp); //init pre cur us value

		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) &&
		    devp->index == 0 && devp->vpu_crash_irq > 0)
			enable_irq(devp->vpu_crash_irq);

		if (devp->wr_done_irq > 0)
			enable_irq(devp->wr_done_irq);

		/* for t7 dv meta data */
		if (/*vdin_is_dv_signal_in(devp) &&*/
		    /*devp->index == devp->dv.dv_path_idx &&*/
		    devp->vdin2_meta_wr_done_irq > 0) {
			enable_irq(devp->vdin2_meta_wr_done_irq);
			pr_info("enable meta wt done irq %d\n",
				devp->vdin2_meta_wr_done_irq);
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("%s START_DEC vdin.%d enable_irq\n",
				__func__, devp->index);
	}

	if (devp->debug.vdin_dbg_en)
		pr_info("%s(%d) port %s, decode started ok flags=0x%x\n",
			__func__, devp->index,
			tvin_port_str(devp->parm.port), devp->flags);
}

void vdin_delay_n_vsync(struct vdin_dev_s *devp, unsigned int vsync_cnt)
{
	unsigned int delay_us;
	unsigned int fps = VDIN_VRR_MIN_FRAME_RATE;

	if (devp->hw_core == VDIN_HW_CORE_LITE)
		return;

	if (vdin_is_vrr_state(devp) && (devp->game_mode & VDIN_GAME_MODE_2))
		fps = VDIN_VRR_MIN_FRAME_RATE;/* The lowest fps in HW VRR */
	else if (devp->parm.info.fps)
		fps = devp->parm.info.fps;

	if (fps) {
		delay_us = (1000000 / fps) * vsync_cnt;
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d,delay_us:%d us\n", devp->index, delay_us);
		usleep_range(delay_us, delay_us + 1000);
	}
}

/*
 * 1. disable irq.
 * 2. disable hw work, including:
 *		a. mux null input.
 *		b. set clock off.
 * 3. reset default canvas
 * 4.call the callback function of the frontend to stop vdin.
 */
void vdin_stop_dec(struct vdin_dev_s *devp)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	int frm_done_timeout = 200;
	int i = 0;
#endif
	/* avoid null pointer oops */
	if (!devp) {
		pr_info("vdin err no frontend\n");
		return;
	}

	if (devp->index == 0 && devp->dtdata->vdin0_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return;
	}

	if (devp->index == 1 && devp->dtdata->vdin1_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return;
	}
	devp->msct_top.sct_stop_flag = true;

#ifdef CONFIG_CMA
	if (devp->cma_mem_alloc == 0 && devp->cma_config_en &&
		/* In vdin v4l2 mode,the process should goes down */
		devp->work_mode == VDIN_WORK_MD_NORMAL) {
		pr_info("%s:cma not alloc,don't need do others!\n", __func__);
		return;
	}
#endif

	vdin_game_frc_check(devp, 0);//check game frc status
	disable_irq(devp->irq);
	devp->flags &= (~VDIN_FLAG_ISR_EN);
	vdin_unregister_rdma_read(devp);
	vdin_delay_n_vsync(devp, 2);

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) && devp->index == 0 &&
	    devp->vpu_crash_irq > 0)
		disable_irq(devp->vpu_crash_irq);

	if (devp->wr_done_irq > 0)
		disable_irq(devp->wr_done_irq);

	if (devp->vdin2_meta_wr_done_irq > 0)
		disable_irq(devp->vdin2_meta_wr_done_irq);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/* waiting frm_end */
	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		while (i++ < frm_done_timeout) {
			if (vdin_write_done_check(devp))
				break;
			usleep_range(100, 105);
		}
		if (i >= frm_done_timeout) {
			pr_info("vdin.%d frm write done timeout\n",
				devp->index);
		}
	}
#endif
	vdin_pause_hw_write(devp, 0);
	vdin_disconnect_input(devp);

	if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
		if (devp->dv.dv_config && devp->index == devp->dv.dv_path_idx &&
		    !devp->dv_is_not_std) {
			devp->dv.dv_config = 0;
			vf_unreg_provider(&devp->dv.dv_vf_provider);
			pr_info("vdin%d provider: dv unreg\n", devp->index);
		} else {
			vf_unreg_provider(&devp->vf_provider);
			pr_info("vdin%d provider: unreg\n", devp->index);
		}
	}

	/* for wss value not clear when snow */
	if (IS_TVAFE_SRC(devp->parm.port) && devp->frontend &&
	    devp->frontend->sm_ops->frontend_clr_value)
		devp->frontend->sm_ops->frontend_clr_value(devp->frontend);

	vdin_dump_frames(devp);

	if ((devp->vdin_function_sel & VDIN_SELF_STOP_START) &&
		devp->self_stop_start) {
		pr_info("frc_game or linux system switch pc/game not need stop\n");
	} else {
		if (!(devp->flags & VDIN_FLAG_SUSPEND_STOP) &&
			!(devp->parm.flag & TVIN_PARM_FLAG_CAP) &&
			devp->frontend &&
			devp->frontend->dec_ops &&
			devp->frontend->dec_ops->stop &&
			((!IS_TVAFE_ATV_SRC(devp->parm.port)) ||
			((devp->flags & VDIN_FLAG_SNOW_FLAG) == 0)))
			devp->frontend->dec_ops->stop(devp->frontend,
				devp->parm.port, devp->port_type);
	}
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_set_dsc_config_t3x(devp, false);
#endif
	vdin_hw_close(devp);
	vdin_measure_clk_ctl(devp, false);
	/*only for vdin0*/
	if (devp->dts_config.urgent_en && devp->hw_core == VDIN_HW_CORE_NORMAL)
		vdin_urgent_patch_resume(devp->addr_offset);

	/* reset default canvas  */
	vdin_set_def_wr_canvas(devp);
	vdin_clk_on_off(devp, false);

	if (devp->dbg_stop_dec_delay) {
		usleep_range(devp->dbg_stop_dec_delay, devp->dbg_stop_dec_delay + 1000);
		pr_info("vdin%d,delay %u us before vdin_stop\n",
			devp->index, devp->dbg_stop_dec_delay);
	}
	vdin_dolby_addr_release(devp, devp->vfp->size);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/* only when stop vdin0, disable afbc; except for a9, a9 have vdin0/1 afbce */
	if ((cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && devp->hw_core == VDIN_HW_CORE_NORMAL) ||
	    devp->dtdata->hw_ver == VDIN_HW_A9)
		vdin_afbce_soft_reset(devp);

	vdin_mem_exit(devp);
#endif

#ifdef CONFIG_CMA
	vdin_cma_release(devp);
#endif
	/*switch_vpu_mem_pd_vmod(devp->addr_offset ? VPU_VIU_VDIN1 :*/
	/*		       VPU_VIU_VDIN0,*/
	/*		       VPU_MEM_POWER_DOWN);*/
	vdin_vpu_clk_mem_pd(devp, 0);
	//TBD: rdma_clear move to the below of disable_irq(devp->irq);
#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
	rdma_clear(devp->rdma_handle);
#endif
	if (devp->hw_core == VDIN_HW_CORE_LITE) {
		if (devp->flags & VDIN_FLAG_HIST_STARTED) {
			viuin_select_loopback_path();
			vdin1_hw_hist_on_off(devp, true);
		}
	}
	vdin_frame_lock_check(devp, 0);

	devp->flags &= (~VDIN_FLAG_RDMA_ENABLE);
	devp->ignore_frames = max_ignore_frame_cnt;
	devp->cycle = 0;
	/*reset csc_cfg in case it is enabled before switch out hdmi*/
	devp->csc_cfg = 0;
	devp->cut_window_cfg = 0;
	devp->frame_drop_num = 0;
	/*unreliable vsync interrupt check*/
	devp->unreliable_vs_cnt = 0;
	devp->unreliable_vs_cnt_pre = 0;
	devp->unreliable_vs_idx = 0;
	devp->prop.hdcp_sts = 0;
	devp->prop.macrovision_sts = 0;
	devp->vdin_stable_cnt = 0;
	devp->vdin_nosig_cnt = 0;
	devp->game_mode = 0;
	devp->game_mode_chg = VDIN_GAME_MODE_UN_CHG;
	devp->game_mode_dly = 0;
	devp->flags &= ~VDIN_FLAG_DYN_RECONFIG;
	devp->common_divisor = 0;
	devp->interlace_drop_bottom = 0;
	devp->is_need_re_cfg = false;
	devp->mem_protected = 0;
	if (devp->auto_game_flag) {//remove auto game mode
		game_mode = game_mode_cfg;
		devp->auto_game_flag = false;
	}

	devp->vdin_pc_mode = 0;
	devp->dv_is_not_std = false;
	devp->is_axis_changed = false;
	if (((devp->vdin_function_sel & VDIN_SELF_STOP_START) &&
		devp->self_stop_start) || devp->re_cfg) {
		devp->self_stop_start = false;
		devp->re_cfg = false;
		/* If the frontend has relevant content, it will be updated; if not, no update */
		memset(&devp->prop.emp_data, 0, sizeof(devp->prop.emp_data));
		memset(&devp->pre_prop.emp_data, 0, sizeof(devp->pre_prop.emp_data));
	} else {
		/* clear color para*/
		memset(&devp->pre_prop, 0, sizeof(devp->pre_prop));
		memset(&devp->prop, 0, sizeof(devp->prop));
		devp->prop.raw_color_fmt = TVIN_COLOR_FMT_MAX;
		devp->local_var.cur_hdcp_sts = 0;
	}
	devp->debug.slt_test.vf_check_result = false;
	devp->debug.slt_test.vf_pass_cnt = 0;
	vrr_check_dec(0);

	if (devp->debug.vdin_time_en)
		pr_info("vdin.%d stop time %ums,run time:%ums.\n",
			devp->index, jiffies_to_msecs(jiffies),
			jiffies_to_msecs(jiffies) - devp->start_time);

	if (devp->debug.vdin_dbg_en)
		pr_info("%s ok\n", __func__);
}

void vdin_self_stop_dec(struct vdin_dev_s *devp)
{
	if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
		if (devp->debug.vdin_dbg_en)
			pr_info("%s(%d) decoder in state stopped flags=0x%x\n",
				__func__, devp->index, devp->flags);
		return;
	}

	if (devp->debug.vdin_dbg_en)
		pr_info("%s in\n", __func__);

	devp->flags |= VDIN_FLAG_DEC_STOP_ISR;

	if (devp->flags & VDIN_FLAG_SUSPEND &&
		devp->set_canvas_manual)
		devp->flags |= VDIN_FLAG_SUSPEND_STOP;
	vdin_stop_dec(devp);

	/* keystone: close viuin and rebuild loopback path after vpp reset.*/
	if (devp->flags & VDIN_FLAG_SUSPEND_STOP) {
		if (devp->frontend && devp->frontend->dec_ops &&
		    devp->frontend->dec_ops->close)
			devp->frontend->dec_ops->close(devp->frontend,
						       devp->port_type);
		devp->flags &= ~VDIN_FLAG_DEC_OPENED;
		if (devp->fmt_info_p &&
		    devp->parm.info.fmt >= TVIN_SIG_FMT_MAX) {
			kfree(devp->fmt_info_p);//start_tvin_service kmalloc fmt_info_p
			devp->fmt_info_p = NULL;
		}
	}

	/* init flag */
	devp->flags &= ~VDIN_FLAG_DEC_STOP_ISR;
	/* devp->flags &= ~VDIN_FLAG_FORCE_UNSTABLE; */
	/* clear the flag of decode started */
	devp->flags &= (~VDIN_FLAG_DEC_STARTED);
}

bool vdin_need_hsize_align(unsigned int h, unsigned int v)
{
	unsigned long input_pixel_clock = 0;
	unsigned int fps = 0;
	const struct vinfo_s *vinfo = NULL;

	if (!is_meson_t6x_cpu())
		return false;

	vinfo = get_current_vinfo();
	fps = vinfo->std_duration;

	if (!fps)
		fps = vinfo->sync_duration_num / vinfo->sync_duration_den;

	input_pixel_clock = (unsigned long)h * v * fps;

	if (input_pixel_clock > VDIN_LITE_CORE_MAX_PIXEL_CLOCK)
		return true;
	else
		return false;
}
EXPORT_SYMBOL(vdin_need_hsize_align);

void vdin_loopback_port_adjust(struct vdin_dev_s *devp, struct vdin_parm_s  *para)
{
	struct video_input_info video_input_parms;

	memset(&video_input_parms, 0, sizeof(struct video_input_info));

	/* g12a/g12b/sm1 do not have wb0_vpp */
	if ((is_meson_g12a_cpu() || (is_meson_g12b_cpu()) ||
		is_meson_sm1_cpu()) && para->port == TVIN_PORT_VIU1_WB0_VPP) {
		pr_info("vdin%d force to use postblend\n", devp->index);
		para->port = TVIN_PORT_VIU1_WB0_POST_BLEND;
	}

	/* For chips before T7,only vpp0 + VIU2 ENCP/I/L */
	if (!cpu_after_eq(MESON_CPU_MAJOR_ID_T7) &&
		(para->port > TVIN_PORT_VIU2 && para->port < TVIN_PORT_VIU3_MAX)) {
		pr_info("vdin%d force to use viu2 encl\n", devp->index);
		para->port = TVIN_PORT_VIU2_ENCL;
	}

	if (is_meson_t6x_cpu()) {
		if (para->port == TVIN_PORT_VIU1_WB0_VD1 &&
			vdin_need_hsize_align(para->h_active, para->v_active) &&
			(para->h_active % 4)) {
			para->port = TVIN_PORT_VIU1_VIDEO;
			get_video_input_info(&video_input_parms);
			para->h_active = video_input_parms.width;
			para->v_active = video_input_parms.height;
			if (para->dest_h_active > para->h_active)
				para->dest_h_active = para->h_active;
			if (para->dest_v_active > para->v_active)
				para->dest_v_active = para->v_active;
			pr_info("vdin%d force to use preblend vd1 (%dx%d) skip(%d %d)\n",
				devp->index, para->h_active, para->v_active,
				video_input_parms.hscale_skip_count,
				video_input_parms.vscale_skip_count);
		}
	}
}

int vdin_loopback_parm_adjust(struct vdin_dev_s *devp, struct vdin_parm_s  *para)
{
	const struct vinfo_s *vinfo = NULL;
	struct video_input_info video_input_parms;
	bool is_need_h_skip = false;
	bool hw_t3x, hw_t6x;

	if (!devp || !para)
		return 0;

	hw_t3x = (devp->dtdata->hw_ver == VDIN_HW_T3X);
	hw_t6x = (devp->dtdata->hw_ver == VDIN_HW_T6X);

	if (!hw_t3x && !hw_t6x)
		return 0;

	devp->vinfo_over_pixel_clk = false;
	devp->input_over_pixel_clk = false;
	para->over_pixel_clock = false;

	memset(&video_input_parms, 0, sizeof(struct video_input_info));

	vinfo = get_current_vinfo();
	if (!vinfo) {
		pr_info("%s vinfo == NULL\n", __func__);
		return -1;
	}

	get_video_input_info(&video_input_parms);

	if (vdin_over_pixel_clock(vinfo->width, vinfo->height, vinfo->std_duration))
		devp->vinfo_over_pixel_clk = true;
	if (vdin_over_pixel_clock(para->h_active, para->v_active, para->frame_rate))
		devp->input_over_pixel_clk = true;

	if (devp->parm.port == TVIN_PORT_VIU1_VIDEO &&
		!video_input_parms.hscale_skip_count && video_input_parms.vscale_skip_count &&
		devp->vinfo_over_pixel_clk)
		is_need_h_skip = true;

	if ((hw_t3x && devp->vinfo_over_pixel_clk) ||
		(hw_t6x && (devp->input_over_pixel_clk || is_need_h_skip))) {
		para->over_pixel_clock = true;

		para->h_active = para->h_active >> 1;
		para->crop[1] = para->crop[1] >> 1;
		para->crop[2] = para->crop[2] >> 1;

		if (hw_t3x) {
			para->v_active = para->v_active >> 1;
			para->crop[0] = para->crop[0] >> 1;
			para->crop[3] = para->crop[3] >> 1;
		}

		if (para->dest_h_active > para->h_active)
			para->dest_h_active = para->h_active;
		if (para->dest_v_active > para->v_active)
			para->dest_v_active = para->v_active;

		if (para->dest_v_active > para->dest_h_active &&
			!(devp->flags & VDIN_FLAG_V4L2_DEBUG))
			para->dest_v_active = (para->dest_v_active >> 1);

		pr_info("%s vdin%d vinfo[%dx%d@%dHz %dppc] [%dx%d] -> [%dx%d]\n",
			__func__, devp->index,
			vinfo->width, vinfo->height, vinfo->std_duration, vinfo->cur_enc_ppc,
			para->h_active, para->v_active, para->dest_h_active, para->dest_v_active);
	}

	return 0;
}

/* Caller holds fe_lock; active V4L2 files retain ownership of the input. */
static int vdin_reclaim_v4l2(struct vdin_dev_s *devp,
			   enum tvin_port_e *capture_port)
{
	if (devp->v4l2_open_count)
		return -EBUSY;

	if (devp->work_mode == VDIN_WORK_MD_V4L &&
	    !(devp->flags & VDIN_FLAG_DEC_STARTED)) {
		*capture_port = devp->parm.port;
		if (devp->flags & VDIN_FLAG_DEC_OPENED)
			vdin_close_fe(devp);
		devp->work_mode = VDIN_WORK_MD_NORMAL;
	}
	return 0;
}

/*
 *config the vdin use default regmap
 *call vdin_start_dec to start vdin
 */
int start_tvin_service(int no, struct vdin_parm_s  *para)
{
	return vdin_start_service(no, para, false);
}
EXPORT_SYMBOL(start_tvin_service);

int vdin_start_service(int no, struct vdin_parm_s *para, bool v4l2)
{
	struct tvin_frontend_s *fe;
	int ret = 0;
	struct vdin_dev_s *devp = vdin_devp[no];
	struct vdin_dev_s *vdin0_devp = vdin_devp[0];
	enum tvin_sig_fmt_e fmt;
	enum tvin_port_e capture_port = TVIN_PORT_NULL;

#ifdef CONFIG_AMLOGIC_LCD
	struct aml_lcd_drv_s *pdrv = aml_lcd_get_driver(0);

	if (!pdrv)
		devp->is_lcd_mute = 0;
	else
		devp->is_lcd_mute = lcd_mute_state_get(pdrv);
#else
	devp->is_lcd_mute = 0;
#endif

	if (IS_ERR_OR_NULL(devp)) {
		pr_err("[vdin]%s vdin%d hasn't registered\n",
		       __func__, no);
		return -1;
	}

	if (para->frame_rate == 0) {
		pr_err("%s vdin%d frame_rate is zero\n", __func__, no);
		return -1;
	}

	mutex_lock(&devp->fe_lock);
	if (!v4l2) {
		ret = vdin_reclaim_v4l2(devp, &capture_port);
		if (ret) {
			mutex_unlock(&devp->fe_lock);
			return ret;
		}
	}

	devp->is_one_buffer = para->is_one_buffer;
	devp->support_secure = para->support_secure;

	if (!IS_ERR_OR_NULL(vdin0_devp)) {
		devp->matrix_pattern_mode = 0;
		/* check input content is protected */
		if ((vdin0_devp->flags & VDIN_FLAG_DEC_OPENED) &&
		    (vdin0_devp->flags & VDIN_FLAG_DEC_STARTED) &&
		    !devp->set_canvas_manual) {
			if ((vdin0_devp->prop.hdcp_sts || vdin0_devp->prop.macrovision_sts) &&
				!devp->mem_protected) {
				pr_err("hdmi or tvafe secure en, non-secure buffer\n");
				devp->matrix_pattern_mode = VDIN_SECURE_PATTERN;
			} else {
				pr_info("non-hdcp or hdcp with secure buffer.sts:%d, macrovision_sts:%d, protected:%d\n",
					vdin0_devp->prop.hdcp_sts, vdin0_devp->prop.macrovision_sts,
					devp->mem_protected);
				devp->matrix_pattern_mode = 0;
			}
		} else {
			devp->matrix_pattern_mode = 0;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin0 port:0x%x, flag:0x%x, hdcp sts:%d, macrovision_sts:%d, matrix:%d\n",
			       vdin0_devp->parm.port, vdin0_devp->flags, vdin0_devp->prop.hdcp_sts,
			       vdin0_devp->prop.macrovision_sts, devp->matrix_pattern_mode);
	}

	if (devp->set_canvas_manual) {
		devp->wr_endian = para->wr_endian;
		devp->input_swap = para->input_swap;
		devp->mem_protected = para->secure_memory_en ? 1 : 0;
	}
	vdin_loopback_port_adjust(devp, para);
	devp->parm.port = para->port;

	if (devp->parm.port == TVIN_PORT_VIU1_VIDEO)
		devp->flags |= VDIN_FLAG_V4L2_DEBUG;

	vdin_loopback_parm_adjust(devp, para);
	vdin_crop_parm_adjust(devp, para);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_axis_parm_adjust(devp, para);
#endif
	fmt = devp->parm.info.fmt;
	pr_info("start vdin%d,port:0x%x,fmt:%d %d %d;active:%dx%d,%dx%d;fr:%d;sm:%d\n",
		devp->index, para->port, para->cfmt, fmt,
		para->dfmt, para->dest_h_active, para->dest_v_active,
		para->h_active, para->v_active,
		para->frame_rate, para->scan_mode);
	if (devp->hw_core == VDIN_HW_CORE_LITE) {
		devp->parm.reserved |= para->reserved;

		/* for screen cap with panel reverse, vdin output non-reverse data */
		if (devp->hv_reverse_en && panel_reverse) {
			devp->parm.h_reverse = 1;
			devp->parm.v_reverse = 1;
			if (devp->debug.vdin_dbg_en)
				pr_info("panel_reverse = %d\n", panel_reverse);
		} else {
			devp->parm.h_reverse = 0;
			devp->parm.v_reverse = 0;
		}

		/*always update buf to avoid older data be captured*/
		if ((devp->parm.reserved & PARAM_STATE_SCREEN_CAP) ||
		    (devp->parm.reserved & PARAM_STATE_HISTGRAM))
			devp->flags |= VDIN_FLAG_FORCE_RECYCLE;
		else
			devp->flags &= ~VDIN_FLAG_FORCE_RECYCLE;
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin1 add reserved = 0x%lx;all reserved = 0x%x\n",
				para->reserved, devp->parm.reserved);
	}

	devp->start_time = jiffies_to_msecs(jiffies);
	if (devp->flags & VDIN_FLAG_DEC_STARTED) {
		pr_err("vdin%d %s: port 0x%x, decode started already.flags=0x%x\n",
		       devp->index, __func__, para->port, devp->flags);
		if ((devp->parm.reserved & PARAM_STATE_SCREEN_CAP) &&
			(devp->parm.reserved & PARAM_STATE_HISTGRAM) &&
			devp->hw_core == VDIN_HW_CORE_LITE) {
			mutex_unlock(&devp->fe_lock);
			return 0;
		} else {
			mutex_unlock(&devp->fe_lock);
			return -EBUSY;
		}
	}

	devp->parm.info.fmt = para->fmt;
	fmt = devp->parm.info.fmt;
	/* add for camera random resolution */
	if (para->fmt >= TVIN_SIG_FMT_MAX) {
		devp->fmt_info_p = kmalloc(sizeof(*devp->fmt_info_p),
					   GFP_KERNEL);
		if (!devp->fmt_info_p) {
			pr_err("[vdin]%s kmalloc error.\n", __func__);
			mutex_unlock(&devp->fe_lock);
			return -ENOMEM;
		}
		devp->fmt_info_p->hs_bp     = para->hs_bp;
		devp->fmt_info_p->vs_bp     = para->vs_bp;
		devp->fmt_info_p->hs_pol    = para->hsync_phase;
		devp->fmt_info_p->vs_pol    = para->vsync_phase;
		/*
		 * if ((para->h_active * para->v_active * para->frame_rate)
		 *	> devp->vdin_max_pixel_clk)
		 *	para->h_active >>= 1;
		 */
		devp->fmt_info_p->h_active  = para->h_active;
		devp->fmt_info_p->v_active  = para->v_active;

		devp->fmt_info_p->scan_mode = para->scan_mode;
		devp->fmt_info_p->duration  = 96000 / para->frame_rate;
		devp->fmt_info_p->pixel_clk = para->h_active *
				para->v_active * para->frame_rate;
		devp->fmt_info_p->pixel_clk /= 10000;
		devp->frame_rate = para->frame_rate;
	} else {
		devp->fmt_info_p = (struct tvin_format_s *)
				tvin_get_fmt_info(fmt);
	}
	if (!devp->fmt_info_p) {
		pr_err("%s(%d): error, fmt is null!!!\n", __func__, no);
		mutex_unlock(&devp->fe_lock);
		return -1;
	}

	if ((is_meson_gxbb_cpu()) && para->bt_path == BT_PATH_GPIO_B) {
		devp->bt_path = para->bt_path;
		fe = tvin_get_frontend(devp->parm.port, 1);
	} else {
		fe = tvin_get_frontend(devp->parm.port, 0);
	}

	if (fe) {
		fe->private_data = para;
		fe->port         = devp->parm.port;
		devp->frontend   = fe;

		if (fe->dec_ops->open && !(devp->flags & VDIN_FLAG_DEC_OPENED))
			fe->dec_ops->open(fe, fe->port, devp->port_type);
	} else {
		pr_err("%s(%d): not supported port 0x%x\n",
		       __func__, no, devp->parm.port);
		mutex_unlock(&devp->fe_lock);
		return -1;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_TVIN_HDMI
	if (IS_HDMI_SRC(capture_port))
		rx_update_edid_callback(capture_port, RX_EDID_DEFAULT);
#endif
	ret = vdin_start_dec(devp);
	if (ret) {
		pr_err("[vdin]%s kmalloc error.\n", __func__);
		mutex_unlock(&devp->fe_lock);
		return -1;
	}
	/* enable ddr writing */
	if (devp->hw_core == VDIN_HW_CORE_LITE) {
		vdin_resume_hw_write(devp, 0);
		usleep_range(4000, 5000);
	}

	devp->flags |= VDIN_FLAG_DEC_OPENED;
	devp->flags |= VDIN_FLAG_DEC_STARTED;

	/* vdin bist pattern */
	if (devp->parm.port == TVIN_PORT_VIU1_WB1_VDIN_BIST)
		vdin_set_bist_pattern(devp, 2);
	else
		vdin_set_bist_pattern(devp, 0);

	/* for vdin0 loopback, already request irq in open */
	if (devp->index == 0 && (devp->flags & VDIN_FLAG_ISR_REQ)) {
		free_irq(devp->irq, (void *)devp);
		devp->flags &= ~VDIN_FLAG_ISR_REQ;
	}
	if (devp->parm.port != TVIN_PORT_VIU1 || devp->dts_config.viu_hw_irq != 0) {
		if (!(devp->flags & VDIN_FLAG_ISR_REQ)) {
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
			ret = request_irq(devp->irq, vdin_v4l2_isr, IRQF_SHARED,
				devp->irq_name, (void *)devp);
#endif
			if (ret != 0) {
				pr_info("vdin_v4l2_isr request irq error.\n");
				mutex_unlock(&devp->fe_lock);
				return -1;
			}
			devp->flags |= VDIN_FLAG_ISR_REQ;
			disable_irq(devp->irq);
			devp->flags &= ~VDIN_FLAG_ISR_EN;
			if (devp->debug.vdin_dbg_en)
				pr_info("%s vdin.%d request_irq\n", __func__,
					devp->index);
		}

		if (!(devp->flags & VDIN_FLAG_ISR_EN)) {
			vdin_calculate_isr_interval_value(devp); //init pre cur us value
			if (devp->debug.vdin_dbg_en)
				pr_info("vdin.%d enable irq %d\n", devp->index,
					devp->irq);
			devp->flags |= VDIN_FLAG_ISR_EN;
			/*enable irq */
			enable_irq(devp->irq);
		}
	}
	if (devp->debug.vdin_dbg_en)
		pr_info("vdin%d %s flags=0x%x\n", devp->index, __func__, devp->flags);
	mutex_unlock(&devp->fe_lock);
	return 0;
}

void vdin_set_black_pattern(bool mute)
{
	struct vdin_dev_s *devp = vdin_devp[0];

	if (mute)
		devp->matrix_pattern_mode = 5;
	else
		devp->matrix_pattern_mode = 0;
	vdin_set_matrix_color(devp);
}
EXPORT_SYMBOL(vdin_set_black_pattern);

/*
 *call vdin_stop_dec to stop the frontend
 *close frontend
 *free the memory allocated in start tvin service
 */
int stop_tvin_service(int no)
{
	return vdin_stop_service(no, false);
}

int vdin_stop_service(int no, bool v4l2)
{
	int ret;
	struct vdin_dev_s *devp;
	unsigned int end_time;

	devp = vdin_devp[no];
	mutex_lock(&devp->fe_lock);
	if (!v4l2 && devp->v4l2_open_count) {
		mutex_unlock(&devp->fe_lock);
		return -EBUSY;
	}

	if ((devp->parm.reserved & PARAM_STATE_HISTGRAM) &&
	    (devp->parm.reserved & PARAM_STATE_SCREEN_CAP) &&
	    devp->hw_core == VDIN_HW_CORE_LITE) {
		pr_info("stop vdin v4l2 screencap.\n");
		devp->parm.reserved &= ~PARAM_STATE_SCREEN_CAP;
		mutex_unlock(&devp->fe_lock);
		return 0;
	}

	if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
		pr_err("vdin%d %s:decode hasn't started flags=0x%x\n",
			devp->index, __func__, devp->flags);
		mutex_unlock(&devp->fe_lock);
		return -EBUSY;
	}
	devp->matrix_pattern_mode = 0;
	if (devp->set_canvas_manual && devp->mem_protected)
		devp->mem_protected = 0;
	if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
		/*close fe*/
		if (devp->frontend && devp->frontend->dec_ops &&
			devp->frontend->dec_ops->close)
			devp->frontend->dec_ops->close(devp->frontend, devp->port_type);
	}
	vdin_stop_dec(devp);
	/*free the memory allocated in start tvin service*/
	if (devp->parm.info.fmt >= TVIN_SIG_FMT_MAX)
		kfree(devp->fmt_info_p);
/* #ifdef CONFIG_ARCH_MESON6 */
/* switch_mod_gate_by_name("vdin", 0); */
/* #endif */
	if (devp->parm.port == TVIN_PORT_VIU1_VIDEO)
		devp->flags &= (~VDIN_FLAG_V4L2_DEBUG);
	/* Keep the selected HDMI frontend ready for the next V4L2 stream. */
	if (devp->work_mode != VDIN_WORK_MD_V4L ||
	    !devp->v4l2_open_count || !IS_HDMI_SRC(devp->parm.port))
		devp->flags &= ~VDIN_FLAG_DEC_OPENED;
	devp->flags &= (~VDIN_FLAG_DEC_STARTED);
	if ((devp->parm.port != TVIN_PORT_VIU1 || devp->dts_config.viu_hw_irq != 0) &&
	    (devp->flags & VDIN_FLAG_ISR_REQ)) {
		free_irq(devp->irq, (void *)devp);

		if (devp->debug.vdin_dbg_en)
			pr_info("%s vdin.%d free_irq\n", __func__,
				devp->index);
		devp->flags &= (~VDIN_FLAG_ISR_REQ);
	}
	/* request isr back for non-v4l2/v4l2 mode switch dynamically */
	if (devp->work_mode == VDIN_WORK_MD_V4L &&
	    devp->index == 0 && (devp->flags & VDIN_FLAG_FS_OPENED) &&
	    !(devp->flags & VDIN_FLAG_ISR_REQ)) {
		/* request irq */
		if (devp->work_mode_simple)
			ret = request_irq(devp->irq, vdin_isr_simple, IRQF_SHARED,
					  devp->irq_name, (void *)devp);
		else
			ret = request_irq(devp->irq, vdin_isr, IRQF_SHARED,
					devp->irq_name, (void *)devp);
		if (ret) {
			pr_err("err:req vs irq fail\n");
		} else {
			disable_irq(devp->irq);
			devp->flags |= VDIN_FLAG_ISR_REQ;
			devp->flags &= ~VDIN_FLAG_ISR_EN;
		}
	}

	end_time = jiffies_to_msecs(jiffies);
	if (devp->debug.vdin_time_en)
		pr_info("[vdin]:vdin start time:%ums,stop time:%ums,run time:%u.\n",
			devp->start_time,
			end_time,
			end_time - devp->start_time);
	pr_info("vdin%d %s flags=0x%x\n", devp->index, __func__, devp->flags);
	mutex_unlock(&devp->fe_lock);
	return 0;
}

/*
 * dev_num: 0:vdin0 1:vdin1
 * port 0: capture_osd_plus_video = 0
 * port 1: capture_only_video
 */
int start_tvin_capture_ex(int dev_num, enum port_vpp_e port, struct vdin_parm_s  *para)
{
	unsigned int loop_port;

	if (!para) {
		pr_err("%s vdin%d port=0x%x,para == NULL!\n", __func__, dev_num, port);
		return -1;
	}
	if (dev_num >= VDIN_MAX_DEVS) {
		pr_err("%s error.vdin%d >= %d\n", __func__, dev_num, VDIN_MAX_DEVS);
		return -1;
	}

	if (port == PORT_VPP0_VIDEO_ONLY)		/* vpp0 */
		loop_port = TVIN_PORT_VIU1_WB0_VD1;
	else if (port == PORT_VPP0_OSD_VIDEO)
		loop_port = TVIN_PORT_VIU1_WB0_VPP;
	else if (port == PORT_VPP0_OSD_VIDEO_NO_PQ)
		loop_port = TVIN_PORT_VIU1_WB0_POST_BLEND;
	else if (port == PORT_VPP0_OSD1_ONLY)
		loop_port = TVIN_PORT_VIU1_WB0_OSD1;
	else if (port == PORT_VPP0_OSD2_ONLY)
		loop_port = TVIN_PORT_VIU1_WB0_OSD2;
	else if (port == PORT_VPP0_VIDEO_ONLY_NO_PQ)
		loop_port = TVIN_PORT_VIU1_VIDEO;
	else if (port == PORT_VPP1_VIDEO_ONLY)		/* vpp1 */
		loop_port = TVIN_PORT_VIU2_VD1;
	else if (port == PORT_VPP1_OSD_VIDEO)
		loop_port = TVIN_PORT_VIU2_VPP;
	else if (port == PORT_VPP1_OSD1_ONLY)
		loop_port = TVIN_PORT_VIU2_OSD1;
	else if (port == PORT_VPP2_VIDEO_ONLY)		/* vpp2 */
		loop_port = TVIN_PORT_VIU3_VD1;
	else if (port == PORT_VPP2_OSD_VIDEO)
		loop_port = TVIN_PORT_VIU3_VPP;
	else if (port == PORT_VPP2_OSD1_ONLY)
		loop_port = TVIN_PORT_VIU3_OSD1;
	else
		loop_port = para->port;

	para->port = loop_port;

	return start_tvin_service(dev_num, para);
}

void get_tvin_canvas_info(int *start, int *num)
{
	*start = vdin_canvas_ids[0][0];
	*num = vdin_devp[0]->canvas_max_num;
}
EXPORT_SYMBOL(get_tvin_canvas_info);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int vdin_ioctl_fe(int no, struct fe_arg_s *parm)
{
	struct vdin_dev_s *devp = vdin_devp[no];
	int ret = 0;

	if (IS_ERR_OR_NULL(devp)) {
		pr_err("[vdin]%s vdin%d hasn't registered or devp is NULL\n",
		       __func__, no);
		return -1;
	}
	if (devp->frontend &&
		devp->frontend->dec_ops &&
		devp->frontend->dec_ops->ioctl)
		ret = devp->frontend->dec_ops->ioctl(devp->frontend, parm->arg);
	else if (!devp->frontend) {
		devp->frontend = tvin_get_frontend(parm->port, parm->index);
		if (devp->frontend &&
			devp->frontend->dec_ops &&
			devp->frontend->dec_ops->ioctl)
			ret = devp->frontend->dec_ops->ioctl(devp->frontend,
					parm->arg);
	}
	return ret;
}

/*
 * if parm.port is TVIN_PORT_VIU1,call vdin_v4l2_isr
 *	vdin_v4l2_isr is used to the sample
 *	v4l2 application such as camera,viu
 */
static void vdin_rdma_isr(struct vdin_dev_s *devp)
{
	if (devp->parm.port == TVIN_PORT_VIU1)
		vdin_v4l2_isr(devp->irq, devp);
}

/*based on parameter
 *parm->cmd :
 *	VDIN_CMD_SET_CSC
 *	VDIN_CMD_SET_CM2
 *	VDIN_CMD_ISR
 *	VDIN_CMD_MPEGIN_START
 *	VDIN_CMD_GET_HISTGRAM
 *	VDIN_CMD_MPEGIN_STOP
 *	VDIN_CMD_FORCE_GO_FIELD
 */
static int vdin_func(int no, struct vdin_arg_s *arg)
{
	struct vdin_dev_s *devp = vdin_devp[no];
	int ret = 0;
	struct vdin_arg_s *parm = NULL;
	struct vframe_s *vf = NULL;

	parm = arg;
	if (IS_ERR_OR_NULL(devp)) {
		if (devp->debug.vdin_dbg_en)
			pr_err("[vdin]%s vdin%d hasn't registered,please register.\n",
			       __func__, no);
		return -1;
	} else if (!(devp->flags & VDIN_FLAG_DEC_STARTED) &&
		   (parm->cmd != VDIN_CMD_MPEGIN_START)) {
		return -1;
	}
	if (devp->debug.vdin_dbg_en)
		pr_info("[vdin_drv]%s vdin%d:parm->cmd : %d\n",
			__func__, no, parm->cmd);
	switch (parm->cmd) {
	/*adjust vdin1 matrix1 & matrix2 for isp to get histogram information*/
	case VDIN_CMD_SET_CSC:
		vdin_select_matrix(devp, parm->matrix_id, parm->color_convert);
		break;
	case VDIN_CMD_SET_CM2:
		vdin_set_cm2(devp->addr_offset, devp->h_active,
			     devp->v_active, parm->cm2, devp->dts_config.cm_enable);
		break;
	case VDIN_CMD_ISR:
		vdin_rdma_isr(devp);
		break;
	case VDIN_CMD_MPEGIN_START:
		devp->h_active = parm->h_active;
		devp->v_active = parm->v_active;
		/*switch_vpu_mem_pd_vmod(devp->addr_offset ? VPU_VIU_VDIN1 :*/
		/*		       VPU_VIU_VDIN0, VPU_MEM_POWER_ON);*/
		vdin_vpu_clk_mem_pd(devp, 1);
		vdin_set_mpegin(devp);
		pr_info("%s:VDIN_CMD_MPEGIN_START :h_active:%d,v_active:%d\n",
			__func__, devp->h_active, devp->v_active);
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
			devp->curr_wr_vfe = kmalloc(sizeof(*devp->curr_wr_vfe),
						    GFP_KERNEL);
			devp->flags |= VDIN_FLAG_DEC_STARTED;
		} else {
			pr_info("%s: VDIN_CMD_MPEGIN_START already !!\n",
				__func__);
		}
		break;
	case VDIN_CMD_GET_HISTGRAM:
		if (!devp->curr_wr_vfe) {
			if (devp->debug.vdin_dbg_en)
				pr_info("VDIN_CMD_GET_HISTGRAM:curr_wr_vfe is NULL !!!\n");
			break;
		}
		vdin_set_vframe_prop_info(&devp->curr_wr_vfe->vf, devp);
		vdin_backup_histgram(&devp->curr_wr_vfe->vf, devp);
		vf = (struct vframe_s *)parm->private;
		if (vf)
			memcpy(&vf->prop, &devp->curr_wr_vfe->vf.prop,
			       sizeof(struct vframe_prop_s));
		break;
	case VDIN_CMD_MPEGIN_STOP:
		if (devp->flags & VDIN_FLAG_DEC_STARTED) {
			pr_info("%s:warning:VDIN_CMD_MPEGIN_STOP\n",
				__func__);
			/*switch_vpu_mem_pd_vmod(devp->addr_offset ?*/
			/*		       VPU_VIU_VDIN1 :*/
			/*		       VPU_VIU_VDIN0,*/
			/*		       VPU_MEM_POWER_DOWN);*/
			vdin_vpu_clk_mem_pd(devp, 0);
			vdin_hw_disable(devp);
			kfree(devp->curr_wr_vfe);
			devp->curr_wr_vfe = NULL;
			devp->flags &= (~VDIN_FLAG_DEC_STARTED);
		} else {
			pr_info("%s:warning:VDIN_CMD_MPEGIN_STOP already\n",
				__func__);
		}
		break;
	case VDIN_CMD_FORCE_GO_FIELD:
		vdin_force_go_filed(devp);
		break;
	default:
		break;
	}
	return ret;
}

static struct vdin_v4l2_ops_s vdin_4v4l2_ops = {
	.start_tvin_service   = start_tvin_service,
	.stop_tvin_service    = stop_tvin_service,
	.get_tvin_canvas_info = get_tvin_canvas_info,
	.set_tvin_canvas_info = NULL,
	.tvin_fe_func         = vdin_ioctl_fe,
	.tvin_vdin_func	      = vdin_func,
	.start_tvin_service_ex = start_tvin_capture_ex,
};
#endif

/* call vdin_pause_dec to pause hw
 * type:
 *	1: pause mif
 *	2: pause afbce
 *	other value: pause mif and afbce
 */
void vdin_pause_dec(struct vdin_dev_s *devp, unsigned int type)
{
	if (type == 1)
		devp->debug.pause_mif_dec = true;
	else if (type == 2)
		devp->debug.pause_afbce_dec = true;
	else
		devp->pause_dec = 1;
}

/* call vdin_resume_dec to resume hw
 * type:
 *	1: resume mif
 *	2: resume afbce
 *	other value: resume mif and afbce
 */
void vdin_resume_dec(struct vdin_dev_s *devp, unsigned int type)
{
	if (type == 1)
		devp->debug.pause_mif_dec = false;
	else if (type == 2)
		devp->debug.pause_afbce_dec = false;
	else
		devp->pause_dec = 0;
}

/*register provider & notify receiver */
void vdin_vf_reg(struct vdin_dev_s *devp)
{
	if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
		vf_reg_provider(&devp->vf_provider);
		vf_notify_receiver(devp->name, VFRAME_EVENT_PROVIDER_START, NULL);
	}
}

/*unregister provider*/
void vdin_vf_unreg(struct vdin_dev_s *devp)
{
	vf_unreg_provider(&devp->vf_provider);
}

/*
 * set vframe_view base on parameters:
 * left_eye, right_eye, parm.info.trans_fmt
 * set view:
 * start_x, start_y, width, height
 */
inline void vdin_set_view(struct vdin_dev_s *devp, struct vframe_s *vf)
{
	struct vframe_view_s *left_eye, *right_eye;
	enum tvin_sig_fmt_e fmt = devp->parm.info.fmt;
	const struct tvin_format_s *fmt_info = tvin_get_fmt_info(fmt);

	if (!fmt_info) {
		pr_err("[tvafe..] %s: error,fmt is null!!!\n", __func__);
		return;
	}

	left_eye  = &vf->left_eye;
	right_eye = &vf->right_eye;

	memset(left_eye, 0, sizeof(struct vframe_view_s));
	memset(right_eye, 0, sizeof(struct vframe_view_s));

	switch (devp->parm.info.trans_fmt) {
	case TVIN_TFMT_3D_LRH_OLOR:
	case TVIN_TFMT_3D_LRH_OLER:
		left_eye->width  = devp->h_active >> 1;
		left_eye->height	  = devp->v_active;
		right_eye->start_x   = devp->h_active >> 1;
		right_eye->width	  = devp->h_active >> 1;
		right_eye->height	  = devp->v_active;
		break;
	case TVIN_TFMT_3D_TB:
		left_eye->width  = devp->h_active;
		left_eye->height	  = devp->v_active >> 1;
		right_eye->start_y   = devp->v_active >> 1;
		right_eye->width	  = devp->h_active;
		right_eye->height	  = devp->v_active >> 1;
		break;
	case TVIN_TFMT_3D_FP: {
		unsigned int vactive = 0;
		unsigned int vspace = 0;
		struct vf_entry *slave = NULL;

		vspace  = fmt_info->vs_front + fmt_info->vs_width +
				fmt_info->vs_bp;
		if (devp->parm.info.fmt ==
		    TVIN_SIG_FMT_HDMI_1920X1080I_50HZ_FRAME_PACKING ||
		    devp->parm.info.fmt ==
		    TVIN_SIG_FMT_HDMI_1920X1080I_60HZ_FRAME_PACKING) {
			vactive = (fmt_info->v_active - vspace -
					vspace - vspace + 1) >> 2;
			slave = vf_get_slave(devp->vfp, vf->index);
			if (!slave)
				break;
			slave->vf.left_eye.start_x  = 0;
			slave->vf.left_eye.start_y  = vactive + vspace +
					vactive + vspace - 1;
			slave->vf.left_eye.width	 = devp->h_active;
			slave->vf.left_eye.height	 = vactive;
			slave->vf.right_eye.start_x = 0;
			slave->vf.right_eye.start_y = vactive + vspace +
					vactive + vspace + vactive + vspace - 1;
			slave->vf.right_eye.width	 = devp->h_active;
			slave->vf.right_eye.height  = vactive;
		} else {
			vactive = (fmt_info->v_active - vspace) >> 1;
		}
		left_eye->width  = devp->h_active;
		left_eye->height	  = vactive;
		right_eye->start_y   = vactive + vspace;
		right_eye->width	  = devp->h_active;
		right_eye->height	  = vactive;
		break;
	}
	case TVIN_TFMT_3D_FA: {
		unsigned int vactive = 0;
		unsigned int vspace = 0;

		vspace = fmt_info->vs_front + fmt_info->vs_width +
				fmt_info->vs_bp;
		vactive = (fmt_info->v_active - vspace + 1) >> 1;
		left_eye->width	  = devp->h_active;
		left_eye->height	  = vactive;
		right_eye->start_y   = vactive + vspace;
		right_eye->width	  = devp->h_active;
		right_eye->height	  = vactive;
		break;
	}
	case TVIN_TFMT_3D_LA: {
		left_eye->width	  = devp->h_active;
		left_eye->height	  = (devp->v_active) >> 1;
		right_eye->width	  = devp->h_active;
		right_eye->height	  = (devp->v_active) >> 1;
		break;
	}
	default:
		break;
	}
}

/*function:
 *	get current field type
 *	set canvas addr
 *	disable hw when irq_max_count >= canvas_max_num
 */
irqreturn_t vdin_isr_simple(int irq, void *dev_id)
{
	struct vdin_dev_s *devp = (struct vdin_dev_s *)dev_id;
	struct tvin_decoder_ops_s *dec_ops;
	unsigned int last_field_type;

	if (irq_max_count >= devp->canvas_max_num) {
		vdin_hw_disable(devp);
		return IRQ_HANDLED;
	}

	last_field_type = devp->curr_field_type;
	vdin_get_curr_field_type(devp);

	if (devp->frontend) {
		dec_ops = devp->frontend->dec_ops;
		if (dec_ops->decode_isr(devp->frontend,
			vdin_get_meas_h_cnt64(devp->addr_offset), devp->port_type) == -1)
			return IRQ_HANDLED;
	}

	/* set canvas address */
	vdin_set_canvas_id(devp, devp->flags & VDIN_FLAG_RDMA_ENABLE, NULL);
	if (devp->debug.vdin_dbg_en)
		pr_info("%2d: canvas id %d, field type %s\n",
			irq_max_count,
			vdin_canvas_ids[devp->index][irq_max_count],
			((last_field_type & VIDTYPE_TYPEMASK) ==
			  VIDTYPE_INTERLACE_TOP ? "top" : "bottom"));

	irq_max_count++;
	if (irq_max_count >= VDIN_CANVAS_MAX_CNT)
		irq_max_count = 0;
	return IRQ_HANDLED;
}

static u64 func_div(u64 cur, u32 dividend)
{
	do_div(cur, dividend);
	return cur;
}

static void vdin_backup_histgram(struct vframe_s *vf, struct vdin_dev_s *devp)
{
	unsigned int i = 0;

	devp->parm.hist_pow = vf->prop.hist.hist_pow;
	devp->parm.luma_sum = vf->prop.hist.luma_sum;
	devp->parm.pixel_sum = vf->prop.hist.pixel_sum;
	for (i = 0; i < 64; i++)
		devp->parm.histgram[i] = vf->prop.hist.gamma[i];
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void vdin_hist_tgt(struct vdin_dev_s *devp, struct vframe_s *vf)
{
	int ave_luma;
	int pix_sum;
	ulong flags;
	unsigned int i = 0;

	spin_lock_irqsave(&devp->hist_lock, flags);
	vdin1_hist.sum    = vf->prop.hist.luma_sum;
	pix_sum = vf->prop.hist.pixel_sum;
	vdin1_hist.height = vf->prop.hist.height;
	vdin1_hist.width =  vf->prop.hist.width;

	if (vdin1_hist.height == 0 || vdin1_hist.width == 0) {
		spin_unlock_irqrestore(&devp->hist_lock, flags);
		return;
	}

	vdin1_hist.ave =
		div_u64(vdin1_hist.sum, (vdin1_hist.height * vdin1_hist.width));

	ave_luma = vdin1_hist.ave;
	ave_luma = (ave_luma - 16) < 0 ? 0 : (ave_luma - 16);
	vdin1_hist.ave = ave_luma * 255 / (235 - 16);
	if (vdin1_hist.ave > 255)
		vdin1_hist.ave = 255;

	for (i = 0; i < 64; i++)
		vdin1_hist.hist[i] = vf->prop.hist.gamma[i];

	spin_unlock_irqrestore(&devp->hist_lock, flags);
}
#endif

void vdin_drop_frame_info(struct vdin_dev_s *devp, char *info)
{
	if (skip_frame_debug)
		pr_info("vdin%d[%d %d]:irq_flag:%d %s [%d %d],WL:%d WR:%d RL:%d RM:%d(%d)\n",
			devp->index, devp->irq_cnt, devp->frame_cnt, devp->vdin_irq_flag, info,
			devp->irq_cnt, devp->frame_cnt, devp->vfp->wr_list_size,
			devp->vfp->wr_mode_size, devp->vfp->rd_list_size,
			devp->vfp->rd_mode_size, atomic_read(&devp->vfp->buffer_cnt));
}

/* 0:check pass;others:check fail */
int vdin_vs_duration_check(struct vdin_dev_s *devp)
{
	int ret = 0;
	int cur_time, diff_time;
	int temp;
	unsigned int input_fps;

	if (devp->index || devp->game_mode || !IS_HDMI_SRC(devp->parm.port) ||
	    vdin_is_auto_game_mode(devp) || devp->prop.vtem_data.qms_en ||
	    devp->prop.qms_plus_flag || vdin_is_vrr_state(devp))
		return ret;

	cur_time = devp->cycle;
	temp = cur_time - devp->vs_time_stamp;
	diff_time = abs(temp);

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VS)
		pr_info("isr:diff_time:%d, cycle:%d, fps:%d %d\n",
			diff_time, devp->cycle,
			devp->prop.fps, devp->parm.info.fps);
	input_fps = devp->parm.info.fps;

	/* In a duration 50M clk theory value */
	if (input_fps)
		devp->vs_time_stamp = devp->msr_clk_val / input_fps;
	else
		devp->vs_time_stamp = cur_time;

	if (diff_time > 0x186a0) {//jitter 2ms
		temp = diff_time;
		if (devp->unreliable_vs_idx >= 10)
			devp->unreliable_vs_idx = 0;
		devp->unreliable_vs_time[devp->unreliable_vs_idx] = temp;
		devp->unreliable_vs_idx++;
		ret = -1;
	}

	if (!(is_meson_t7_cpu() || is_meson_t3_cpu() || is_meson_t3x_cpu() ||
	     is_meson_t5w_cpu() || is_meson_t5m_cpu()) || (devp->hw_core == VDIN_HW_CORE_LITE))
		ret = 0;

	return ret;
}

/*
 * put one frame out
 * param: devp
 *	vfe
 * return:
 *	0:put one frame
 *	-1:recycled one frame
 */
int vdin_vframe_put_and_recycle(struct vdin_dev_s *devp, struct vf_entry *vfe,
				  enum vdin_vf_put_md work_md)
{
	int ret = 0;
	int ret_v4l = 0;
	enum vdin_vf_put_md md = work_md;
	struct vf_entry *vfe_tmp;

	/*for debug*/
	if (devp->debug.vdin_frame_work_mode == VDIN_VF_RECYCLE)
		md = VDIN_VF_RECYCLE;

	if (!vfe) {
		if (devp->debug.vdin_isr_monitor)
			pr_info("%s vdin%d,vfe == NULL!!!\n", __func__, devp->index);
		return -1;
	}
	/*skip policy process*/
	vdin_vf_disp_mode_update(vfe, devp->vfp);
	vdin_update_vf_flag(devp, vfe);
	vfe->vf.duration = devp->cur_duration;
	vdin_uvm_sync_vf(devp, &vfe->vf);

	/*force recycle one frame*/
	if (devp->frame_cnt < devp->vdin_drop_num || devp->vdin_irq_flag ||
		(vfe->flag & VF_FLAG_NEED_DROP)) {
		vfe->flag &= ~(VF_FLAG_NEED_DROP);
		receiver_vf_put(&vfe->vf, devp->vfp);
		ret = -1;
		vdin_drop_frame_info(devp, "need to drop frame");
	} else if (devp->chg_drop_frame_cnt > 0) {
		if (vfe)
			receiver_vf_put(&vfe->vf, devp->vfp);
		devp->chg_drop_frame_cnt--;
		ret = -1;
		vdin_drop_frame_info(devp, "chg_drop_frame_cnt");
	} else if (devp->force_drop_ctl > 1 && (devp->frame_cnt % devp->force_drop_ctl) != 0) {
		if (vfe)
			receiver_vf_put(&vfe->vf, devp->vfp);
		devp->vdin_drop_ctl_cnt++;
		ret = -1;
		vdin_drop_frame_info(devp, "frame control drop");
	} else if (md == VDIN_VF_RECYCLE) {
		vfe_tmp = receiver_vf_get(devp->vfp);
		if (vfe_tmp)
			receiver_vf_put(&vfe_tmp->vf, devp->vfp);

		if (vfe)
			receiver_vf_put(&vfe->vf, devp->vfp);
		ret = -1;
	} else if (vfe) {
		if (devp->vdin_delay_vfe2rd_list == 0) {
			devp->vfp->last_last_vfe = vfe;
		} else if (devp->vdin_delay_vfe2rd_list == 1 &&
		    !devp->vfp->last_last_vfe) {
			devp->vfp->last_last_vfe = vfe;
			return ret;
		} else if ((devp->vdin_delay_vfe2rd_list == 2) &&
			   (!devp->vfp->last_vfe ||
			   !devp->vfp->last_last_vfe)) {
			devp->vfp->last_last_vfe = devp->vfp->last_vfe;
			devp->vfp->last_vfe = vfe;
			return ret;
		}

		/*put one frame to receiver*/
		if (devp->work_mode == VDIN_WORK_MD_V4L) {
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
			ret_v4l = vdin_v4l2_if_isr(devp,
					&devp->vfp->last_last_vfe->vf);
			/*v4l put fail, need recycle vframe to write list*/
#endif
			if (ret_v4l) {
				receiver_vf_put(&devp->vfp->last_last_vfe->vf,
						devp->vfp);
				return -1;
			}
			devp->put_frame_cnt++;
		} else if (devp->debug.vdin_recycle_num) {
			/* debug for dump more mem or drop frame */
			receiver_vf_put(&devp->vfp->last_last_vfe->vf, devp->vfp);
			devp->put_frame_cnt++;
			devp->debug.vdin_recycle_num--;
		} else {
			provider_vf_put(devp->vfp->last_last_vfe, devp->vfp);
			devp->put_frame_cnt++;
		}

		devp->vfp->last_last_vfe->vf.ready_clock[1] = sched_clock();

		if (devp->debug.vdin_time_en)
			pr_info("vdin.%d put latency %lld us.first %lld us\n",
				devp->index,
			func_div(devp->vfp->last_last_vfe->vf.ready_clock[1],
				 1000),
			func_div(devp->vfp->last_last_vfe->vf.ready_clock[0],
				 1000));

		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
			pr_info("vdin%d cnt:%d vf(%px):%d sg_type:%#x %#x flag:%#x %#x;vrr:%d\n",
				devp->index, devp->irq_cnt,
				&devp->vfp->last_last_vfe->vf,
				devp->vfp->last_last_vfe->vf.index,
				devp->vfp->last_last_vfe->vf.signal_type,
				devp->vfp->last_last_vfe->vf.type,
				devp->vfp->last_last_vfe->flag,
				devp->vfp->last_last_vfe->vf.flag,
				devp->vfp->last_last_vfe->vf.vf_vrr_param.frc_get_vrr);
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
			pr_info("frm_irq:%d,fps:%d,dur:%u,disp:%d,wxh:[%d %d],canvas0_w:%d\n",
				devp->vfp->last_last_vfe->vf.frame_irq_cnt,
				devp->vfp->last_last_vfe->vf.fps,
				devp->vfp->last_last_vfe->vf.duration,
				devp->vfp->last_last_vfe->vf.index_disp,
				devp->vfp->last_last_vfe->vf.width,
				devp->vfp->last_last_vfe->vf.height,
				devp->vfp->last_last_vfe->vf.canvas0_config[0].width);

		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
			pr_info("mem_handle:%px,mem_handle_1:%px\n",
			devp->vfp->last_last_vfe->vf.mem_handle,
			devp->vfp->last_last_vfe->vf.mem_handle_1);
		if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
			#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			if (vdin_is_dolby_signal_in(devp) &&
			    devp->dv.dv_config)
				vf_notify_receiver(VDIN_DV_NAME,
						   VFRAME_EVENT_PROVIDER_VFRAME_READY,
						   NULL);
			else
			#endif
				vf_notify_receiver(devp->name,
						   VFRAME_EVENT_PROVIDER_VFRAME_READY,
						   NULL);
		}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
		/* debug:afbce compression ratio monitor start */
		if (devp->dbg_afbce_monitor)
			vdin_afbce_compression_ratio_monitor(devp,
				devp->vfp->last_last_vfe);
		/* debug:afbce compression ratio monitor end */
#endif

		if (devp->vdin_delay_vfe2rd_list == 1) {
			devp->vfp->last_last_vfe = vfe;
		} else if (devp->vdin_delay_vfe2rd_list == 2) {
			devp->vfp->last_last_vfe = devp->vfp->last_vfe;
			devp->vfp->last_vfe = vfe;
		}
	}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_sct_read_mmu_num(devp, vfe);
#endif

	return ret;
}

irqreturn_t vdin_write_done_isr(int irq, void *dev_id)
{
	struct vdin_dev_s *devp = (struct vdin_dev_s *)dev_id;

	devp->stats.wr_done_irq_cnt++;

	if (devp->dtdata->hw_ver == VDIN_HW_T6W || devp->dtdata->hw_ver == VDIN_HW_T6X)
		devp->afbce_mmu_num = rd(devp->addr_offset, VFCE_MIF_PLANE0_MMU_STA);

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_WRITE_DONE)
		pr_info("vdin%d,[%d %d]wr_done_irq_cnt:%d,MMU:%d\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			devp->stats.wr_done_irq_cnt, devp->afbce_mmu_num);

	return IRQ_HANDLED;
}

irqreturn_t vpu_crash_isr(int irq, void *dev_id)
{
	struct vdin_dev_s *devp = (struct vdin_dev_s *)dev_id;

	devp->vpu_crash_cnt++;
	pr_info("vpu crash happened:%d\n", devp->vpu_crash_cnt);
	return IRQ_HANDLED;
}

void vdin_frame_write_ctrl_set(struct vdin_dev_s *devp,
				struct vf_entry *vfe, bool rdma_en)
{
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
		pr_info("vdin%d,[%d %d],WL:%d WR:%d RL:%d RM:%d,next_vf:%d\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			devp->vfp->wr_list_size, devp->vfp->wr_mode_size,
			devp->vfp->rd_list_size, devp->vfp->rd_mode_size,
			!vfe ? -1 : vfe->vf.index);

	/* prepare for chroma canvas*/
	if (vfe->vf.plane_num == 2)
		vdin_set_chroma_canvas_id(devp, rdma_en, vfe);

	if (devp->dtdata->hw_ver >= VDIN_HW_T7)
		vdin_set_frame_mif_write_addr(devp, rdma_en, vfe);
	vdin_set_canvas_id(devp, rdma_en, vfe);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vdin_is_afbce_enabled(devp))
		vdin_afbce_set_next_frame(devp, rdma_en, vfe);
#endif
	if (devp->dv.update_axi_addr)
		vdin_config_amldolby_axi_addr(devp, vfe);

	devp->pause_dec_once = false;
}

void vdin_pause_hw_write(struct vdin_dev_s *devp, bool rdma_en)
{
	/* t6w/t6x cannot pause afbce in active area */
	if (((devp->dtdata->hw_ver == VDIN_HW_T6W || devp->dtdata->hw_ver == VDIN_HW_T6X) &&
		(devp->flags & VDIN_FLAG_ISR_EN) && !rdma_en) || devp->debug.force_pause_en)
		return;

	vdin_pause_mif_write(devp, rdma_en, true);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vdin_is_afbce_enabled(devp))
		vdin_pause_afbce_write(devp, rdma_en, true);
#endif
}

void vdin_resume_hw_write(struct vdin_dev_s *devp, bool rdma_en)
{
	vdin_pause_mif_write(devp, rdma_en, false);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vdin_is_afbce_enabled(devp))
		vdin_pause_afbce_write(devp, rdma_en, false);
#endif
}

static inline void vdin_dynamic_switch_vrr(struct vdin_dev_s *devp)
{
	bool is_freesync = 0, is_vrr = 0, is_qms_plus = 0;

	is_vrr = devp->prop.vtem_data.vrr_en;
	is_freesync = (vdin_check_is_spd_data(devp) &&
			(devp->prop.spd_data.data[5] >> 1 & 0x7));
	is_qms_plus = devp->prop.qms_plus_flag;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VRR_DATA)
		pr_info("vdin%d,vrr:%d %d %d;game:%#x,frame_lock_vrr_en:%d,%d %d\n",
			devp->index, is_vrr, is_freesync, is_qms_plus, devp->game_mode,
			devp->vrr_data.frame_lock_vrr_en,
			devp->vrr_on_add_cnt, devp->vrr_off_add_cnt);

	/* FRAME_LOCK_EVENT_OFF */
	if (!devp->vrr_data.frame_lock_vrr_en) {
		if ((is_vrr || is_freesync || is_qms_plus) && devp->game_mode) {
			devp->vrr_on_add_cnt++;
			devp->vrr_off_add_cnt = 0;
		} else {
			devp->vrr_on_add_cnt = 0;
		}
		if (devp->vrr_on_add_cnt > devp->dts_config.vdin_vrr_switch_cnt) {
			vdin_frame_lock_check(devp, 1);
			devp->vrr_on_add_cnt = 0;
			devp->vrr_off_add_cnt = 0;
		}
	} else {/* FRAME_LOCK_EVENT_ON */
		if (!(is_vrr || is_freesync || is_qms_plus)) {
			devp->vrr_off_add_cnt++;
			devp->vrr_on_add_cnt = 0;
		} else {
			devp->vrr_off_add_cnt = 0;
		}
		if (devp->vrr_off_add_cnt > devp->dts_config.vdin_vrr_switch_cnt) {
			vdin_frame_lock_check(devp, 1);
			devp->vrr_on_add_cnt = 0;
			devp->vrr_off_add_cnt = 0;
		}
	}
}

void vdin_update_vf_flag(struct vdin_dev_s *devp, struct vf_entry *vfe)
{
	if (devp->game_mode)
		vfe->vf.flag |= VFRAME_FLAG_GAME_MODE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_GAME_MODE;

	if (devp->vdin_pc_mode)
		vfe->vf.flag |= VFRAME_FLAG_PC_MODE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_PC_MODE;

	devp->vrr_data.cur_vrr_status = get_cur_vrr_status(devp);
	vfe->vf.vf_vrr_param.frc_get_vrr = devp->vrr_data.cur_vrr_status;
}

static void vdin_set_vfe_info(struct vdin_dev_s *devp, struct vf_entry *vfe)
{
	vfe->vf.type = devp->curr_field_type;
	vfe->vf.type_dw = devp->curr_field_type_dw;
	vfe->vf.type_original = vfe->vf.type;
	/* debug for video latency */
	vfe->vf.ready_jiffies64 = jiffies_64;
	vfe->vf.ready_clock[0] = sched_clock();
	vfe->vf.vf_vrr_param.vin_base_fps = devp->vin_base_fps;
	vfe->vf.vf_vrr_param.qms_en = devp->prop.vtem_data.qms_en;
	vfe->vf.vf_vrr_param.qms_plus_en = devp->prop.qms_plus_flag;
	vfe->vf.vf_vrr_param.qms_in_fps = devp->vdin_std_duration;
	vfe->vf.vf_vrr_param.frc_get_vrr = devp->vrr_data.cur_vrr_status;
	vfe->vf.vf_vrr_param.vrr_signal = devp->vrr_data.vrr_mode;
	vfe->vf.vf_vrr_param.game_frc = devp->vdin_game_frc;

	if (devp->game_mode)
		vfe->vf.flag |= VFRAME_FLAG_GAME_MODE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_GAME_MODE;

	if (devp->vdin_pc_mode)
		vfe->vf.flag |= VFRAME_FLAG_PC_MODE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_PC_MODE;

	if (devp->prop.latency.allm_mode && !vdin_dv_is_sink_led(devp))
		vfe->vf.flag |= VFRAME_FLAG_ALLM_MODE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_ALLM_MODE;

	if (devp->mem_type == VDIN_MEM_TYPE_SCT)
		vfe->vf.type_ext |= VIDTYPE_EXT_VDIN_SCATTER;
	else
		vfe->vf.type_ext &= ~VIDTYPE_EXT_VDIN_SCATTER;

	if (devp->is_vfce_en && vdin_is_afbce_enabled(devp))
		vfe->vf.type_ext |= VIDTYPE_EXT_AFRC_COMPRESS;
	else
		vfe->vf.type_ext &= ~VIDTYPE_EXT_AFRC_COMPRESS;

	/* Every vf should be updated after reconfiguration */
	if (vfe->flag & VF_FLAG_NEED_UPDATE) {
		vdin_vf_reinit(devp, vfe);
		vfe->flag &= ~VF_FLAG_NEED_UPDATE;
	}

	if (devp->vdin_game_frc)
		vfe->vf.flag_ext |= VDIN_GAME_FRC_FLAG_EN;
	else
		vfe->vf.flag_ext &= ~VDIN_GAME_FRC_FLAG_EN;

	if (devp->mem_protected)
		vfe->vf.flag |= VFRAME_FLAG_VIDEO_SECURE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_VIDEO_SECURE;

	vfe->vf.frame_irq_cnt = devp->irq_cnt;
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
		pr_info("vdin%d,vf:%d,frame_irq:%d,cnt:%d, , type_ext:0x%x\n", devp->index,
			vfe->vf.index, vfe->vf.frame_irq_cnt, devp->frame_cnt,
			vfe->vf.type_ext);
}

static bool vdin_is_input_valid(struct vdin_dev_s *devp)
{
	int h_diff_val, v_diff_val;
	unsigned int h_report, v_report, div = 1;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (is_meson_t3x_cpu())
		div = vdin_get_div_t3x(devp);
#endif
	h_report = vdin_get_active_h(devp);
	v_report = vdin_get_active_v(devp);
	h_diff_val = devp->h_active_org / div - devp->crop_h - h_report;
	v_diff_val = devp->v_active_org - devp->crop_v - v_report;

	if (devp->debug.vdin_isr_monitor  & VDIN_ISR_MONITOR_INPUT)
		pr_info("vdin%d,org[%d %d],report[%d %d],crop[%d %d],diff[%d %d]\n",
			devp->index, devp->h_active_org, devp->v_active_org,
			h_report, v_report, devp->crop_h, devp->crop_v,
			h_diff_val, v_diff_val);

	if (abs(h_diff_val) > devp->vdin_input_data_threshold ||
		abs(v_diff_val) > devp->vdin_input_data_threshold)
		return false;

	return true;
}

static bool vdin_isneed_pcs_reset(struct vdin_dev_s *devp)
{
	struct tvin_state_machine_ops_s *sm_ops = NULL;

	if (!IS_HDMI_SRC(devp->parm.port))
		return FALSE;

	if (devp->frontend)
		sm_ops = devp->frontend->sm_ops;

	if (!vdin_is_input_valid(devp)) {
		devp->err_active++;
		if (devp->err_active >= devp->report_size_abnormal_cnt) {
			if (sm_ops && sm_ops->hdmi_reset_pcs)
				sm_ops->hdmi_reset_pcs(devp->frontend, devp->port_type);
			else
				pr_err("hdmi_reset_pcs is NULL\n");
			devp->err_active = 0;
		}
		return TRUE;
	}
	devp->err_active = 0;
	return FALSE;
}

static void vdin_set_one_buffer_mode(struct vdin_dev_s *devp, struct vf_entry *next_wr_vfe)
{
	struct vf_entry *master = NULL;
	struct vframe_s *disp_vf = NULL;

	if (!next_wr_vfe)
		return;

	/* vrr lock,and game mode 2, enter one buffer mode */
	if ((devp->game_mode & VDIN_GAME_MODE_2) &&
		devp->dbg_force_one_buffer != 2  &&
		(frame_lock_type_vrr_lock() && devp->dbg_force_one_buffer) &&
		g_disp_count <= 1) {
		/* all vf will use this phy address of current next_wr_vfe */
		if (devp->af_num >= VDIN_CANVAS_MAX_CNT) {
			devp->af_num = next_wr_vfe->af_num;
			next_wr_vfe->flag |= VF_FLAG_ONE_BUFFER_MODE;
			next_wr_vfe->flag |= VF_FLAG_USED_ONE_BUFFER;
			return;
		}

		if (!(next_wr_vfe->flag & VF_FLAG_ONE_BUFFER_MODE)) {
			next_wr_vfe->flag |= VF_FLAG_ONE_BUFFER_MODE;
			master = vf_get_master(devp->vfp, devp->af_num);
			if (!master) {
				pr_err("ERR:vdin%d,af_num=%d\n",
					devp->index, devp->af_num);
				return;
			}
			/* mif:use address the first time enter one buffer mode */
			next_wr_vfe->vf.canvas0_config[0].phy_addr =
				master->vf.canvas0_config[0].phy_addr;
			next_wr_vfe->vf.canvas0_config[1].phy_addr =
				master->vf.canvas0_config[1].phy_addr;
			/* afbce:update address in vdin_afbce_set_next_frame */
		}
	} else {
		devp->af_num = VDIN_CANVAS_MAX_CNT;
		/* exiting one buffer mode, recovery to the initial phy address */
		if (next_wr_vfe->flag & VF_FLAG_ONE_BUFFER_MODE) {
			next_wr_vfe->flag &= (~VF_FLAG_ONE_BUFFER_MODE);
			/* mif */
			next_wr_vfe->vf.canvas0_config[0].phy_addr = next_wr_vfe->phy_y_addr_bak;
			next_wr_vfe->vf.canvas0_config[1].phy_addr = next_wr_vfe->phy_c_addr_bak;
			/* afbce:update address in vdin_afbce_set_next_frame */
		}
	}

	disp_vf = get_dispbuf(0);//VPP0
	if (!disp_vf)
		return;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF) {
		pr_info("vdin%d,[%d %d],disp:[%d,%#x,%#x,0x%lx],next_vf:[%d,%#x,%#x,%#x,0x%lx]\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			disp_vf->frame_irq_cnt, disp_vf->type, disp_vf->flag,
			disp_vf->canvas0_config[0].phy_addr,
			next_wr_vfe->vf.frame_irq_cnt, next_wr_vfe->vf.type,
			next_wr_vfe->vf.flag, next_wr_vfe->flag,
			next_wr_vfe->vf.canvas0_config[0].phy_addr);
	}

	if ((next_wr_vfe->flag & VF_FLAG_USED_ONE_BUFFER) &&
		devp->af_num == VDIN_CANVAS_MAX_CNT &&
		disp_vf->canvas0_config[0].phy_addr ==
			next_wr_vfe->vf.canvas0_config[0].phy_addr) {
		devp->pause_dec_once = true;
		next_wr_vfe->flag &= ~(VF_FLAG_USED_ONE_BUFFER);
		next_wr_vfe->flag |= VF_FLAG_NEED_DROP;
	}
}

static void vdin_handle_secure_content(struct vdin_dev_s *devp)
{
	struct vdin_dev_s *loopback_devp = NULL;
	unsigned int protect_mode;

	if (is_meson_t3x_cpu())
		loopback_devp = vdin_devp[2];
	else
		loopback_devp = vdin_devp[1];

	if (!loopback_devp)
		return;

	/* check input content is protected */
	if (devp->prop.hdcp_sts || devp->prop.macrovision_sts)
		protect_mode = VDIN_SECURE_PATTERN;
	else
		protect_mode = 0;
	if (protect_mode != devp->matrix_pattern_mode && !loopback_devp->mem_protected &&
		loopback_devp->set_canvas_manual &&
		(loopback_devp->flags & VDIN_FLAG_DEC_STARTED) &&
		devp->dtdata->hw_ver != VDIN_HW_A9) {
		devp->matrix_pattern_mode = protect_mode;
		vdin_set_matrix(devp);
	} else if (devp->matrix_pattern_mode && loopback_devp->set_canvas_manual &&
		!(loopback_devp->flags & VDIN_FLAG_DEC_STARTED)) {
		devp->matrix_pattern_mode = 0;
		vdin_set_matrix(devp);
	}
}

static void vdin_slt_test(struct vdin_dev_s *devp)
{
	u32 stable_cnt = 10;

	if (!devp->debug.slt_test.en)
		return;

	if (devp->vfp->last_last_vfe) {
		if (devp->debug.slt_test.vf_ori_crc) {
			stable_cnt = 10;
			if (devp->vfp->last_last_vfe->vf.crc == devp->debug.slt_test.vf_ori_crc)
				devp->debug.slt_test.vf_pass_cnt++;
			else
				devp->debug.slt_test.vf_pass_cnt = 0;
		} else {
			stable_cnt = 10;
			if (devp->debug.slt_test.vf_last_crc == devp->vfp->last_last_vfe->vf.crc)
				devp->debug.slt_test.vf_pass_cnt++;
			else
				devp->debug.slt_test.vf_pass_cnt = 0;

			devp->debug.slt_test.vf_last_crc = devp->vfp->last_last_vfe->vf.crc;
		}
	} else {
		devp->debug.slt_test.vf_pass_cnt = 0;
	}
	if (devp->debug.slt_test.vf_pass_cnt >= stable_cnt)
		devp->debug.slt_test.vf_check_result = true;
	else
		devp->debug.slt_test.vf_check_result = false;

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_INPUT &&
		devp->vfp->last_last_vfe)
		pr_info("vdin%d,crc=[%#x %#x],cnt=[%d %d]\n",
			devp->index, devp->debug.slt_test.vf_ori_crc,
			!devp->vfp->last_last_vfe ? 0xdeaddeaf : devp->vfp->last_last_vfe->vf.crc,
			devp->debug.slt_test.vf_pass_cnt, devp->debug.slt_test.vf_check_result);
}

static void vdin_set_crop(struct vdin_dev_s *devp, struct vf_entry *curr_wr_vfe)
{
	struct tvin_sig_property_s *prop;

	if (devp->debug.cutwin.en) {
		devp->prop.hs = devp->debug.cutwin.hs;
		devp->prop.he = devp->debug.cutwin.he;
		devp->prop.vs = devp->debug.cutwin.vs;
		devp->prop.ve = devp->debug.cutwin.ve;
		if (vdin_is_cut_win_changed(devp))
			devp->cut_window_cfg = 1;
	}

	if (!(devp->vdin_function_sel & VDIN_CROP_SEL)) {
		/* change cut window */
		if (devp->cut_window_cfg && devp->auto_cut_window_en) {
			prop = &devp->prop;
			if (prop->pre_vs || prop->pre_ve)
				devp->v_active += (prop->pre_vs + prop->pre_ve);
			if (prop->pre_hs || prop->pre_he)
				devp->h_active += (prop->pre_hs + prop->pre_he);
			vdin_set_cutwin(devp, 0);
			devp->cut_window_cfg = 0;
			/* the new configuration of wrmif will take effect in the next frame */
			devp->chg_drop_frame_cnt = 2;
		}
		if (devp->auto_cut_window_en && !vdin_is_afbce_enabled(devp))
			curr_wr_vfe->vf.width = devp->h_active;
	} else {
		if (devp->prop.hs || devp->prop.he || devp->prop.vs || devp->prop.ve)
			curr_wr_vfe->vf.src_crop.magic_code = SRC_CROP_MAGIC_CODE;
		else
			curr_wr_vfe->vf.src_crop.magic_code = 0;

		curr_wr_vfe->vf.src_crop.top = devp->prop.vs;
		curr_wr_vfe->vf.src_crop.bottom = devp->prop.ve;
		curr_wr_vfe->vf.src_crop.left = devp->prop.hs;
		curr_wr_vfe->vf.src_crop.right = devp->prop.he;
		if (!vdin_is_afbce_enabled(devp)) {
			curr_wr_vfe->vf.width  = devp->h_active - devp->prop.he;
			if (devp->fmt_info_p && devp->fmt_info_p->scan_mode ==
				TVIN_SCAN_MODE_INTERLACED)
				curr_wr_vfe->vf.height = (devp->v_active << 1) - devp->prop.ve;
			else
				curr_wr_vfe->vf.height = devp->v_active - devp->prop.ve;
		} else {
			curr_wr_vfe->vf.width  = devp->h_shrink_out - devp->prop.he;
			curr_wr_vfe->vf.height = devp->v_shrink_out - devp->prop.ve;
		}
		devp->prop.pre_vs = devp->prop.vs;
		devp->prop.pre_ve = devp->prop.ve;
		devp->prop.pre_hs = devp->prop.hs;
		devp->prop.pre_he = devp->prop.he;
	}
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
		pr_info("vdin%d,func:%#x,prop[%d %d %d %d],mc:%#x,[%d %d %d %d],wxh[%d %d]\n",
			devp->index, devp->vdin_function_sel,
			devp->prop.hs, devp->prop.he, devp->prop.vs, devp->prop.ve,
			curr_wr_vfe->vf.src_crop.magic_code,
			curr_wr_vfe->vf.src_crop.top, curr_wr_vfe->vf.src_crop.bottom,
			curr_wr_vfe->vf.src_crop.left, curr_wr_vfe->vf.src_crop.right,
			curr_wr_vfe->vf.width, curr_wr_vfe->vf.height);
}

static bool vdin_dyn_output_fmt(struct vdin_dev_s *devp)
{
	bool ret = false;

	if (devp->csc_cfg && !(devp->flags & VDIN_FLAG_DYN_RECONFIG)) {
		devp->flags |= VDIN_FLAG_DYN_RECONFIG;
		if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_CROP)
			pr_info("vdin%d,the csc_cfg has changed\n", devp->index);
	}

	if ((devp->flags & VDIN_FLAG_DYN_RECONFIG) && !devp->vdin_irq_flag) {
		if (!devp->force_malloc_yuv_422_to_444) {
			schedule_delayed_work(&devp->restart_dwork, 0);
			return ret;
		}
		if ((devp->game_mode & VDIN_GAME_MODE_2) && !devp->force_unlock) {
			devp->force_unlock = true;
			devp->game_mode_dly = devp->put_frame_cnt + vdin_game_mode_dly;
		}
		if (devp->put_frame_cnt >= devp->game_mode_dly) {
			vdin_get_format_convert(devp);
			if (devp->csc_cfg) {
				devp->pre_prop.color_format = devp->prop.color_format;
				devp->pre_prop.color_fmt_range = devp->prop.color_fmt_range;
				devp->csc_cfg = 0;
				vdin_set_matrix(devp);
			}
			vdin_set_bitdepth(devp, devp->flags & VDIN_FLAG_RDMA_ENABLE);
			vdin_cal_canvas_w(devp);
			vdin_set_wr_ctrl_vsync(devp, devp->addr_offset,
				devp->format_convert,
				devp->full_pack, devp->source_bitdepth,
				devp->flags & VDIN_FLAG_RDMA_ENABLE);
		#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
			if (vdin_is_afbce_enabled(devp))
				vdin_afbce_update(devp);
		#endif
			vdin_set_vf_reinit_flag(devp);
			if (devp->curr_wr_vfe)
				devp->curr_wr_vfe->flag |= VF_FLAG_NEED_DROP;
			devp->flags &= ~VDIN_FLAG_DYN_RECONFIG;
			devp->force_unlock = false;
			vdin_drop_frame_info(devp, "dyn dfmt chg");
			ret = true;
		}
	}

	return ret;
}

/*
 *VDIN_FLAG_RDMA_ENABLE=1
 *	provider_vf_put(devp->last_wr_vfe, devp->vfp);
 *VDIN_FLAG_RDMA_ENABLE=0
 *	provider_vf_put(curr_wr_vfe, devp->vfp);
 */
irqreturn_t vdin_isr(int irq, void *dev_id)
{
	ulong flags = 0, wr_list_flags = 0;
	struct vdin_dev_s *devp = (struct vdin_dev_s *)dev_id;
	enum tvin_sm_status_e state;
	struct vf_entry *next_wr_vfe = NULL;
	struct vf_entry *curr_wr_vfe = NULL;
	struct vframe_s *curr_wr_vf = NULL;
	unsigned int last_field_type;
	unsigned int last_dv_flag;
	struct tvin_decoder_ops_s *dec_ops;
	struct tvin_state_machine_ops_s *sm_ops;
	int vdin2nr = 0;
	unsigned int offset = 0, vf_drop_cnt = 0;
	enum tvin_trans_fmt trans_fmt;
	/*long long *clk_array;*/
	long long vlock_delay_jiffies, vlock_t1;
	enum vdin_vf_put_md put_md = VDIN_VF_PUT;
	int ret;

	if (!devp)
		return IRQ_HANDLED;

	devp->irq_cnt++;

	if (!(devp->flags & VDIN_FLAG_ISR_EN)) {
		vdin_drop_frame_info(devp, "VDIN_FLAG_ISR_EN");
		return IRQ_HANDLED;
	}

	if (devp->vdin_isr_drop) {
		devp->vdin_isr_drop--;
		vdin_drop_frame_info(devp, "drop debug");
		return IRQ_HANDLED;
	}

	if (!devp->frontend) {
		vdin_drop_frame_info(devp, "no frontend");
		return IRQ_HANDLED;
	}

	if (devp->dbg_force_stop_frame_num &&
		devp->frame_cnt > devp->dbg_force_stop_frame_num) {
		vdin_drop_frame_info(devp, "force stop");
		return IRQ_HANDLED;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (for_amdv_certification())
		vdin_set_crc_pulse(devp);
#endif

	sm_ops = devp->frontend->sm_ops;
	if (!sm_ops)
		return IRQ_HANDLED;

	if (sm_ops && sm_ops->get_sig_property) {
		if (devp->dts_config.vdin_get_prop_in_vs_en) {
			//sm_ops->get_sig_property(devp->frontend, &devp->prop, devp->port_type);
			vdin_get_base_fr(devp);
		}
		vdin_vs_proc_monitor(devp);
		if (devp->prop.vdin_hdr_flag &&
		    devp->prop.hdr_info.hdr_state == HDR_STATE_SET &&
		    devp->drop_hdr_set_sts) {
			devp->drop_hdr_set_sts--;
			vdin_drop_frame_info(devp, "hdr set status");
			return IRQ_HANDLED;
		}
		devp->drop_hdr_set_sts = 0;
	}

	if (vdin_check_cycle(devp)) {
		vdin_drop_frame_info(devp, "cycle error");
		vdin_pause_hw_write(devp, 0);
		return IRQ_HANDLED;
	}

	if (vdin_vs_duration_check(devp) < 0) {
		vdin_drop_frame_info(devp, "duration error");
		vdin_pause_hw_write(devp, 0);
		return IRQ_HANDLED;
	}

	if (devp->vdin_function_sel & VDIN_SET_PCS_RESET) {
		if (vdin_isneed_pcs_reset(devp)) {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_FAKE_IRQ;
			vdin_pause_hw_write(devp, 0);
			vdin_drop_frame_info(devp, "report active abnormal");
			return IRQ_HANDLED;
		}
	}

	vdin_handle_secure_content(devp);
	vdin_dynamic_switch_vrr(devp);

	/* ignore fake irq caused by sw reset*/
	if (devp->vdin_reset_flag) {
		devp->vdin_reset_flag = 0;
		devp->vdin_irq_flag = VDIN_IRQ_FLG_FAKE_IRQ;
		vdin_drop_frame_info(devp, "reset_flag");
		return IRQ_HANDLED;
	}

	vf_drop_cnt = devp->vdin_drop_cnt;
	offset = devp->addr_offset;
	vdin_set_mif_on_off(devp, devp->flags & VDIN_FLAG_RDMA_ENABLE);
	isr_log(devp->vfp);

	spin_lock_irqsave(&devp->isr_lock, flags);

	/* Check whether frame written done */
	if (devp->dts_config.chk_write_done_en && IS_HDMI_SRC(devp->parm.port)) {
		if (!vdin_write_done_check(devp)) {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_SKIP_FRAME;
			vdin_drop_frame_info(devp, "write done check");
			devp->vdin_drop_cnt++;
		}
	}

	if (devp->dv.chg_cnt ||
	    devp->vrr_data.vrr_chg_cnt ||
	    devp->prop.hdr_info.hdr_check_cnt ||
	    devp->prop.hdr10p_info.hdr10p_check_cnt) {
		if (devp->game_mode & VDIN_GAME_MODE_1_2) {
			vdin_pause_hw_write(devp, 0);
			devp->pause_dec_once = true;
		}
		vdin_drop_frame_info(devp, "dv or vrr allm chg");
		vdin_vf_skip_all_disp(devp->vfp);
		devp->vdin_drop_cnt++;
		devp->vdin_irq_flag = VDIN_IRQ_FLG_IGNORE_FRAME;
//		goto irq_handled;
	}

	if (devp->afbce_mode == 1) {
		/* no need reset mif under afbc mode */
		devp->vdin_reset_flag = 0;
	} else {
		/* W_VCBUS_BIT(VDIN_MISC_CTRL, 0, 0, 2); */
		devp->vdin_reset_flag = vdin_vsync_reset_mif(devp);
	}
	if ((devp->flags & VDIN_FLAG_DEC_STOP_ISR) &&
	    (!(devp->debug.vdin_isr_flag & VDIN_BYPASS_STOP_CHECK))) {
		vdin_hw_close(devp);
		devp->flags &= ~VDIN_FLAG_DEC_STOP_ISR;
		devp->vdin_irq_flag = VDIN_IRQ_FLG_IRQ_STOP;
		vdin_drop_frame_info(devp, "stop isr");
		goto irq_handled;
	}

	if (devp->pause_num > 0 && devp->frame_cnt >= devp->pause_num) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_BUFF_SKIP;
		vdin_drop_frame_info(devp, "pause hw");
		vdin_pause_dec(devp, 0);
	}

	if (devp->frame_drop_num) {
		devp->frame_drop_num--;
		if (devp->game_mode & VDIN_GAME_MODE_1_2)
			vdin_pause_hw_write(devp, 0);
		devp->vdin_irq_flag = VDIN_IRQ_FLG_DROP_FRAME;
		vdin_drop_frame_info(devp, "drop frame");
		devp->vdin_drop_cnt++;
		goto irq_handled;
	}
	state = tvin_get_sm_status(devp->index);
	if ((devp->parm.info.status != TVIN_SIG_STATUS_STABLE ||
		state != TVIN_SM_STATUS_STABLE) &&
		(!(devp->flags & VDIN_FLAG_SNOW_FLAG))) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_SIG_NOT_STABLE;
		vdin_drop_frame_info(devp, "sig not stable");
		devp->vdin_drop_cnt++;
		goto irq_handled;
	}
	vdin_handle_game_mode_chg(devp);

	if (!devp->curr_wr_vfe) {
		devp->curr_wr_vfe = provider_vf_get(devp->vfp);
		if (!devp->curr_wr_vfe) {
			if (devp->debug.vdin_isr_monitor)
				pr_err("error,vdin%d,curr_wr_vfe==NULL!\n", devp->index);
			goto irq_handled;
		}

		devp->curr_wr_vfe->vf.ready_jiffies64 = jiffies_64;
		devp->curr_wr_vfe->vf.ready_clock[0] = sched_clock();

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
		if (devp->afbce_mode == 1)
			vdin_afbce_set_next_frame(devp, (devp->flags &
						  VDIN_FLAG_RDMA_ENABLE),
						  devp->curr_wr_vfe);
#endif
		/* enable write ddr */
		vdin_resume_hw_write(devp, 0);
	}

	vdin_calculate_duration(devp);
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
		pr_info("vdin%d,[%d %d],WL:%d WR:%d RL:%d RM:%d,last_vf:%d,cur_vf:%d,dur:%d\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			devp->vfp->wr_list_size, devp->vfp->wr_mode_size,
			devp->vfp->rd_list_size, devp->vfp->rd_mode_size,
			!devp->last_wr_vfe ? -1 : devp->last_wr_vfe->vf.index,
			!devp->curr_wr_vfe ? -1 : devp->curr_wr_vfe->vf.index,
			devp->cur_duration);

	/* use RDMA and not game mode */
	if (devp->last_wr_vfe && (devp->flags & VDIN_FLAG_RDMA_ENABLE) &&
	    !(devp->game_mode & VDIN_GAME_MODE_1_2)) {
		/*dolby vision metadata process*/
		if (devp->dts_config.dv_mask & DV_UPDATE_DATA_MODE_DOLBY_WORK &&
		    devp->dv.dv_config) {
			/* prepare for dolby vision metadata addr */
			devp->dv.dv_cur_index = devp->last_wr_vfe->vf.index;
			devp->dv.dv_next_index = devp->curr_wr_vfe->vf.index;
			schedule_delayed_work(&devp->dv.dv_dwork,
				devp->dv_work_dolby);
		} else if (vdin_dv_is_visf_data(devp)) {
			vdin_dolby_buffer_update(devp,
						 devp->last_wr_vfe->vf.index);
			vdin_dolby_addr_update(devp, devp->curr_wr_vfe->vf.index,
				devp->flags & VDIN_FLAG_RDMA_ENABLE);
		} else {
			devp->dv.dv_crc_check = true;
		}

		if (devp->dv.low_latency != devp->vfp->low_latency)
			devp->vfp->low_latency = devp->dv.low_latency;

		memcpy(&devp->vfp->dv_vsif,
			&devp->dv.dv_vsif, sizeof(struct tvin_dv_vsif_s));
		/*dv mode always put vframe, if cec check, vpp set video mute*/
		if (devp->dts_config.dv_mask & DV_CRC_FORCE_TRUE)
			devp->last_wr_vfe->vf.dv_crc_sts = true;
		else if (devp->dts_config.dv_mask & DV_CRC_FORCE_FALSE)
			devp->last_wr_vfe->vf.dv_crc_sts = false;
		else
			devp->last_wr_vfe->vf.dv_crc_sts =
				devp->dv.dv_crc_check;

		vdin_get_crc_val(&devp->last_wr_vfe->vf, devp);
		vdin_vframe_put_and_recycle(devp, devp->last_wr_vfe, put_md);

		devp->last_wr_vfe = NULL;

		/* debug: force display to skip frame */
		if (devp->force_disp_skip_num &&
			devp->frame_cnt <= devp->force_disp_skip_num) {
			devp->vdin_drop_cnt++;
			vdin_drop_frame_info(devp, "force disp skip");
		}
		/* debug: end */
	}

	devp->h_cnt64 = vdin_get_meas_h_cnt64(offset);
	last_field_type = devp->curr_field_type;
	last_dv_flag = devp->curr_dv_flag;
	vdin_get_curr_field_type(devp);
	devp->curr_dv_flag = devp->dv.dv_flag;

	if (devp->vdin_function_sel & VDIN_ADJUST_VLOCK) {
		if (devp->duration) {
			vlock_delay_jiffies = func_div(96000, devp->duration);
			vlock_t1 = func_div(HZ, vlock_delay_jiffies);
			vlock_delay_jiffies = func_div(vlock_t1, 4);
		} else {
			vlock_delay_jiffies = msecs_to_jiffies(5);
		}
		schedule_delayed_work(&devp->vlock_dwork, vlock_delay_jiffies);
	}

	/* for 3D mode & interlaced format,
	 *  give up bottom field to avoid odd/even phase different
	 */
	trans_fmt = devp->parm.info.trans_fmt;
	if ((vdin_is_3d_interlace_signal(devp) || devp->interlace_drop_bottom) &&
	    ((last_field_type & VIDTYPE_INTERLACE_BOTTOM) ==
	     VIDTYPE_INTERLACE_BOTTOM)) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_FMT_TRANS_CHG;
		vdin_drop_frame_info(devp, "3d tran fmt or game interlace");
		goto irq_handled;
	}

	curr_wr_vfe = devp->curr_wr_vfe;
	curr_wr_vf  = &curr_wr_vfe->vf;
	vdin_calculate_duration(devp);

#ifdef CONFIG_AMLOGIC_LCD
	if (devp->debug.vdin_isr_monitor)
		pr_info("vdin%d,[%d %d],qms_en:%d,qms_plus:%d,cur_vf fps:%d\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			devp->prop.vtem_data.qms_en,
			devp->prop.qms_plus_flag, curr_wr_vf->fps);
	if (devp->prop.vtem_data.qms_en)
		lcd_set_sw_vrr_target_fr(0, curr_wr_vf->fps);
#endif

	next_wr_vfe = provider_vf_peek(devp->vfp);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/* change afbce mode */
	if (next_wr_vfe && devp->afbce_mode_pre != devp->afbce_mode)
		vdin_afbce_mode_update(devp);
#endif

	dec_ops = devp->frontend->dec_ops;
	if (!dec_ops || !dec_ops->decode_isr ||
	    dec_ops->decode_isr(devp->frontend, devp->h_cnt64, devp->port_type) == TVIN_BUF_SKIP) {
		if (devp->game_mode & VDIN_GAME_MODE_1_2)
			vdin_pause_hw_write(devp, devp->flags & VDIN_FLAG_RDMA_ENABLE);
		devp->vdin_irq_flag = VDIN_IRQ_FLG_BUFF_SKIP;
		vdin_drop_frame_info(devp, "buf skip flg");
		devp->vdin_drop_cnt++;
		goto irq_handled;
	}
	if (curr_wr_vf && IS_TVAFE_SRC(devp->parm.port))
		curr_wr_vf->phase = sm_ops->get_secam_phase(devp->frontend) ?
				VFRAME_PHASE_DB : VFRAME_PHASE_DR;

	if (devp->ignore_frames < max_ignore_frame_cnt) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_IGNORE_FRAME;
		vdin_drop_frame_info(devp, "ignore frame flag");
		devp->ignore_frames++;
		devp->vdin_drop_cnt++;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
		if (curr_wr_vfe && devp->afbce_mode == 1)
			vdin_afbce_set_next_frame(devp, (devp->flags &
						  VDIN_FLAG_RDMA_ENABLE),
						  curr_wr_vfe);
#endif

		goto irq_handled;
	}

	if (sm_ops->check_frame_skip &&
	    sm_ops->check_frame_skip(devp->frontend, devp->port_type)) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_SKIP_FRAME;
		vdin_drop_frame_info(devp, "skip frame flag");
		devp->vdin_drop_cnt++;
		if (devp->flags & VDIN_FLAG_RDMA_ENABLE)
			devp->ignore_frames = 0;
		goto irq_handled;
	}

	if (!next_wr_vfe) {
		/*add for force vdin buffer recycle*/
		if (devp->flags & VDIN_FLAG_FORCE_RECYCLE) {
			vdin_vframe_put_and_recycle(devp, next_wr_vfe,
						    VDIN_VF_RECYCLE);
		} else {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_NO_NEXT_FE;
			vdin_drop_frame_info(devp, "no next wr vfe-1");
			/* vdin_drop_cnt++; no need skip frame,only drop one */
			goto irq_handled;
		}
	}

	vdin_set_one_buffer_mode(devp, next_wr_vfe);

	if (devp->mem_type == VDIN_MEM_TYPE_SCT && next_wr_vfe) {
		spin_lock_irqsave(&devp->vfp->wr_lock, wr_list_flags);
		if (next_wr_vfe->sct_stat != VFRAME_SCT_STATE_FULL) {
			spin_unlock_irqrestore(&devp->vfp->wr_lock, wr_list_flags);
			devp->vdin_irq_flag = VDIN_IRQ_FLG_NO_NEXT_FE;
			vdin_drop_frame_info(devp, "sct no next wr vfe");
			goto irq_handled;
		}
		spin_unlock_irqrestore(&devp->vfp->wr_lock, wr_list_flags);
	}

	/* prepare for next input data */
	next_wr_vfe = provider_vf_get(devp->vfp);
	if (!next_wr_vfe) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_NO_NEXT_FE;
		vdin_drop_frame_info(devp, "no next wr vfe-2");
		/* vdin_drop_cnt++; no need skip frame,only drop one */
		goto irq_handled;
	}

	vdin_dyn_output_fmt(devp);

	if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		if (vdin_is_dolby_signal_in(devp) && devp->dv.dv_config)
			vdin2nr =
				vf_notify_receiver(VDIN_DV_NAME,
						   VFRAME_EVENT_PROVIDER_QUREY_VDIN2NR,
						   NULL);
		else
#endif
			vdin2nr =
				vf_notify_receiver(devp->name,
						   VFRAME_EVENT_PROVIDER_QUREY_VDIN2NR,
						   NULL);
	}
	/*if vdin-nr,di must get
	 * vdin current field type which di pre will read
	 */
	if (vdin2nr || (devp->flags & VDIN_FLAG_RDMA_ENABLE)) {
		curr_wr_vf->type = devp->curr_field_type;
		curr_wr_vf->dv_input = devp->curr_dv_flag;
	} else {
		curr_wr_vf->type = last_field_type;
		curr_wr_vf->dv_input = last_dv_flag;
	}
	curr_wr_vf->type_dw = devp->curr_field_type_dw;
	/* for 2D->3D mode or hdmi 3d mode& interlaced format,
	 *  fill-in as progressive format
	 */
	if (((devp->parm.flag & TVIN_PARM_FLAG_2D_TO_3D) ||
	     curr_wr_vf->trans_fmt) &&
	    (last_field_type & VIDTYPE_INTERLACE)) {
		curr_wr_vf->type &= ~VIDTYPE_INTERLACE_TOP;
		curr_wr_vf->type |=  VIDTYPE_PROGRESSIVE;
		curr_wr_vf->type |=  VIDTYPE_PRE_INTERLACE;
	}
	curr_wr_vf->type_original = curr_wr_vf->type;

	/* update prop value to vf; update prop is tvin_update_vdin_prop */
	vdin_set_drm_data(devp, curr_wr_vf);
	vdin_set_vframe_prop_info(curr_wr_vf, devp);
	vdin_set_freesync_data(devp, curr_wr_vf);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (for_amdv_certification()) {
		vdin_get_crc_val(curr_wr_vf, devp);
		/*pr_info("vdin_isr get vf %p, crc %x\n", curr_wr_vf, curr_wr_vf->crc);*/
	}
#endif
	vdin_backup_histgram(curr_wr_vf, devp);
	if (IS_HDMI_SRC(devp->parm.port)) {
		curr_wr_vf->trans_fmt = devp->parm.info.trans_fmt;
		vdin_set_view(devp, curr_wr_vf);
	}
	/*curr_wr_vf->duration = devp->duration;*/

	/* put for receiver
	 * ppmgr had handled master and slave vf by itself,
	 * vdin do not to declare them respectively
	 * ppmgr put the vf that included master vf and slave vf
	 */
	/*config height according to 3d mode dynamically*/
	if ((devp->fmt_info_p->scan_mode == TVIN_SCAN_MODE_INTERLACED &&
	     !(devp->parm.flag & TVIN_PARM_FLAG_2D_TO_3D) &&
	     devp->parm.info.fmt != TVIN_SIG_FMT_NULL) ||
	    IS_TVAFE_ATV_SRC(devp->parm.port)) {
		if (!vdin_is_afbce_enabled(devp))
			curr_wr_vf->height = devp->v_active << 1;
	} else {
		if (devp->vf_mem_size_small)
			curr_wr_vf->height = devp->v_shrink_out;
		else
			curr_wr_vf->height = devp->v_active;
	}
	/*new add for atv snow:avoid flick black on bottom when atv search*/
	if (IS_TVAFE_ATV_SRC(devp->parm.port) &&
	    (devp->flags & VDIN_FLAG_SNOW_FLAG))
		curr_wr_vf->height = 480;

	vdin_set_display_ratio(devp, curr_wr_vf);

	if ((devp->flags & VDIN_FLAG_RDMA_ENABLE) &&
	    !(devp->game_mode & VDIN_GAME_MODE_1)) {
		devp->last_wr_vfe = curr_wr_vfe;
	} else if (!(devp->game_mode & VDIN_GAME_MODE_2)) {
		if (devp->debug.change_get_drm & CURRENT_FRAME_GET_PROP)
			devp->last_wr_vfe = curr_wr_vfe;
		/*dolby vision metadata process*/
		if ((devp->dts_config.dv_mask & DV_UPDATE_DATA_MODE_DOLBY_WORK) &&
		    devp->dv.dv_config) {
			/* prepare for dolby vision metadata addr */
			devp->dv.dv_cur_index = curr_wr_vfe->vf.index;
			devp->dv.dv_next_index = next_wr_vfe->vf.index;
			schedule_delayed_work(&devp->dv.dv_dwork,
					      devp->dv_work_dolby);
		} else if (vdin_dv_is_visf_data(devp)) {
			vdin_dolby_buffer_update(devp, curr_wr_vfe->vf.index);
			vdin_dolby_addr_update(devp, next_wr_vfe->vf.index,
				devp->flags & VDIN_FLAG_RDMA_ENABLE);
		} else {
			devp->dv.dv_crc_check = true;
		}

		/*dv mode always put vframe, if cec check, vpp set video mute*/
		if (devp->dts_config.dv_mask & DV_CRC_FORCE_TRUE)
			curr_wr_vfe->vf.dv_crc_sts = true;
		else if (devp->dts_config.dv_mask & DV_CRC_FORCE_FALSE)
			curr_wr_vfe->vf.dv_crc_sts = false;
		else
			curr_wr_vfe->vf.dv_crc_sts =
				devp->dv.dv_crc_check;

		vdin_vframe_put_and_recycle(devp, curr_wr_vfe, put_md);
	}

	vdin_frame_write_ctrl_set(devp, next_wr_vfe,
		devp->flags & VDIN_FLAG_RDMA_ENABLE);

	devp->curr_wr_vfe = next_wr_vfe;
	vdin_set_vfe_info(devp, next_wr_vfe);
	vdin_set_crop(devp, curr_wr_vfe);

	if (!(devp->flags & VDIN_FLAG_RDMA_ENABLE) ||
	    (devp->game_mode & VDIN_GAME_MODE_1)) {
		if (devp->work_mode == VDIN_WORK_MD_NORMAL) {
			/* not RDMA, or game mode 1 */
			#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			if (vdin_is_dolby_signal_in(devp) &&
			    devp->dv.dv_config)
				vf_notify_receiver(VDIN_DV_NAME,
						   VFRAME_EVENT_PROVIDER_VFRAME_READY,
						   NULL);
			else
			#endif
				vf_notify_receiver(devp->name,
						   VFRAME_EVENT_PROVIDER_VFRAME_READY,
						   NULL);
		}
	} else if (devp->game_mode & VDIN_GAME_MODE_2) {
		/* game mode 2 */
		vdin_vframe_put_and_recycle(devp, next_wr_vfe, put_md);
	}
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
		pr_info("vdin%d,[%d %d]last_frame_idx:%d,cur_frame_idx:%d\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			devp->msct_top.last_frame_idx,
			devp->msct_top.cur_frame_idx);
	devp->msct_top.last_frame_idx = devp->msct_top.cur_frame_idx;
	devp->msct_top.cur_frame_idx = curr_wr_vf->index;

	devp->frame_cnt++;
	vdin_slt_test(devp);

irq_handled:
	//for debug
	vdin_dbg_access_reg(devp, 1);
	/*hdmi skip policy should adapt to all drop front vframe case*/
	if (vf_drop_cnt < devp->vdin_drop_cnt)
		vdin_vf_disp_mode_skip(devp->vfp);

	devp->vdin_irq_flag = 0;

	spin_unlock_irqrestore(&devp->isr_lock, flags);
#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
	if ((devp->flags & VDIN_FLAG_RDMA_ENABLE) &&
	    ((devp->flags_isr & VDIN_FLAG_RDMA_DONE) ||
	    devp->rdma_undone_cnt++ > VDIN_RDMA_UNDONE_MAX_CNT)) {
		ret = rdma_config(devp->rdma_handle,
				  (devp->rdma_enable & 1) ?
				  devp->rdma_irq : RDMA_TRIGGER_MANUAL);
		if (ret == 0)
			devp->flags_isr |= VDIN_FLAG_RDMA_DONE;
		else
			devp->flags_isr &= ~VDIN_FLAG_RDMA_DONE;
		devp->rdma_undone_cnt = 0;
		devp->stats.rdma_manual_cnt++;
	}
	if (devp->rdma_read_handle > 0 && ((devp->flags_isr & VDIN_FLAG_RDMA_READ_DONE) ||
	    devp->rdma_read_undone_cnt++ > VDIN_RDMA_UNDONE_MAX_CNT)) {
		ret = rdma_config(devp->rdma_read_handle,
			RDMA_TRIGGER_VDIN0_INPUT | RDMA_READ_MASK);
		if (ret == 0)
			devp->flags_isr |= VDIN_FLAG_RDMA_READ_DONE;
		else
			devp->flags_isr &= ~VDIN_FLAG_RDMA_READ_DONE;

		devp->rdma_read_undone_cnt = 0;
	}
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_sct_queue_work(devp);
#endif

	isr_log(devp->vfp);

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_BUFFER)
		pr_info("vdin.%d: frame_cnt:%d wr_list:%d wr_mode:%d rd_list:%d rd_mode:%d\n",
			devp->index, devp->frame_cnt, devp->vfp->wr_list_size,
			devp->vfp->wr_mode_size, devp->vfp->rd_list_size,
			devp->vfp->rd_mode_size);

	return IRQ_HANDLED;
}

/*
 * there are too much logic in vdin_isr which is useless in camera&viu
 * so vdin_v4l2_isr use to the sample v4l2 application such as camera,viu
 */
/*static unsigned short skip_ratio = 1;*/
/*module_param(skip_ratio, ushort, 0664);*/
/*MODULE_PARM_DESC(skip_ratio,*/
/*		 "\n vdin skip frame ratio 1/ratio will reserved.\n");*/

static struct vf_entry *check_vdin_read_list(struct vdin_dev_s *devp)
{
	struct vf_entry *vfe;

	vfe = receiver_vf_peek(devp->vfp);

	return vfe;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void vdin_set_vfe_type(struct vdin_dev_s *devp, struct vf_entry *vfe)
{
#ifdef CONFIG_AMLOGIC_LCD
	struct aml_lcd_drv_s *pdrv = aml_lcd_get_driver(0);

	if (!pdrv)
		devp->is_lcd_mute = 0;
	else
		devp->is_lcd_mute = lcd_mute_state_get(pdrv);
#else
	devp->is_lcd_mute = 0;
#endif

	if (devp->matrix_pattern_mode || devp->secure_video || devp->is_lcd_mute)
		vfe->vf.type_ext |= VIDTYPE_EXT_VDIN_HDCP;
	else
		vfe->vf.type_ext &= ~VIDTYPE_EXT_VDIN_HDCP;

	/* vdin1 afbce main buffer is secure uvm; vf keep secure flag */
	if (devp->secure_video ||
	    (devp->dtdata->hw_ver == VDIN_HW_A9 && devp->hw_core == VDIN_HW_CORE_LITE &&
	    devp->vd1_sts_afbce && devp->afbce_valid))
		vfe->vf.flag |= VFRAME_FLAG_VIDEO_SECURE;
	else
		vfe->vf.flag &= ~VFRAME_FLAG_VIDEO_SECURE;

	if (devp->is_axis_changed)
		vfe->vf.flag_ext |= VFRAME_FLAG_EXT_VDIN1_ERR_FRAME;
	else
		vfe->vf.flag_ext &= ~VFRAME_FLAG_EXT_VDIN1_ERR_FRAME;

	if (vdin_support_axis_change(devp)) {
		vfe->vf.width = devp->prop.scaling4w;
		vfe->vf.height = devp->prop.scaling4h;
	}

	vfe->vf.original_width = devp->h_active_org;
	vfe->vf.original_height = devp->v_active_org;
}

/* hdcp or macrovision state change,set or recovery vdin1 matrix */
static void vdin_v4l2_handle_secure_chg(struct vdin_dev_s *devp)
{
	struct vdin_dev_s *vdin0_devp = vdin_devp[0];
	unsigned int protect_mode = 0;

	if (vdin0_devp) { /* May not probe vdin0 */
		if (vdin0_devp->prop.hdcp_sts || vdin0_devp->prop.macrovision_sts)
			protect_mode = VDIN_SECURE_PATTERN;
		else
			protect_mode = 0;
		if (protect_mode != devp->matrix_pattern_mode && !devp->mem_protected &&
			!devp->set_canvas_manual &&
			(vdin0_devp->flags & VDIN_FLAG_DEC_OPENED) &&
			(vdin0_devp->flags & VDIN_FLAG_DEC_STARTED)) {
			devp->matrix_pattern_mode = protect_mode;
			pr_debug("vdin0:hdcp chg to %d, macrovision chg to %d, protect_mode:%d\n",
				vdin0_devp->prop.hdcp_sts, vdin0_devp->prop.macrovision_sts,
				protect_mode);
			vdin_set_matrix(devp);
		} else if (devp->matrix_pattern_mode &&
			(devp->matrix_pattern_mode == VDIN_SECURE_PATTERN) &&
			!(vdin0_devp->flags & VDIN_FLAG_DEC_STARTED)) {
			devp->matrix_pattern_mode = 0;
			pr_debug("set vdin1 matrix to normal\n");
			vdin_set_matrix(devp);
		}
	}
}

irqreturn_t vdin_v4l2_isr(int irq, void *dev_id)
{
	ulong flags;
	struct vdin_dev_s *devp = (struct vdin_dev_s *)dev_id;
	enum vdin_vf_put_md put_md = VDIN_VF_PUT;
	struct vf_entry *next_wr_vfe = NULL, *curr_wr_vfe = NULL;
	struct vframe_s *curr_wr_vf = NULL;
	unsigned int last_field_type, stamp;
	struct tvin_decoder_ops_s *dec_ops;
	struct tvin_state_machine_ops_s *sm_ops;
	int ret = 0;
	unsigned int offset;

	if (!devp)
		return IRQ_HANDLED;
	if (devp->vdin_reset_flag) {
		devp->vdin_reset_flag = 0;
		devp->vdin_irq_flag = VDIN_IRQ_FLG_FAKE_IRQ;
		vdin_drop_frame_info(devp, "reset_flag");
		return IRQ_HANDLED;
	}
	if (!(devp->flags & VDIN_FLAG_DEC_STARTED))
		return IRQ_HANDLED;

	isr_log(devp->vfp);
	devp->irq_cnt++;
	if (devp->vdin_isr_drop) {
		devp->vdin_isr_drop--;
		vdin_drop_frame_info(devp, "drop debug");
		return IRQ_HANDLED;
	}

	spin_lock_irqsave(&devp->isr_lock, flags);

	if (devp->frame_drop_num) {
		devp->frame_drop_num--;
		devp->vdin_irq_flag = VDIN_IRQ_FLG_DROP_FRAME;
		vdin_drop_frame_info(devp, "drop frame");
		goto irq_handled;
	}

	if (vdin_check_secure_write_error(devp)) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_SECURE_MD;
		vdin_drop_frame_info(devp, "secure video without secure buffer");
		goto irq_handled;
	}

	/* set CRC check pulse */
	vdin_set_crc_pulse(devp);
	if (vdin_is_afbce_enabled(devp) && devp->dtdata->hw_ver == VDIN_HW_A9)
		/* no need reset mif under afbc mode, only a9 have vdin1_afbce */
		devp->vdin_reset_flag = 0;
	else
		devp->vdin_reset_flag = vdin_vsync_reset_mif(devp);

	offset = devp->addr_offset;

	vdin_set_mif_on_off(devp, devp->flags & VDIN_FLAG_RDMA_ENABLE);

	if (devp)
		/* avoid null pointer oops */
		stamp  = vdin_get_meas_v_stamp(devp);

	vdin_v4l2_handle_secure_chg(devp);

	if (!devp->curr_wr_vfe) {
		devp->curr_wr_vfe = provider_vf_get(devp->vfp);

		devp->stamp = stamp;

		if (devp->curr_wr_vfe) {
			devp->curr_wr_vfe->vf.ready_jiffies64 = jiffies_64;
			devp->curr_wr_vfe->vf.ready_clock[0] = sched_clock();
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
			if (devp->curr_wr_vfe && vdin_is_afbce_enabled(devp))
				vdin_afbce_set_next_frame(devp, (devp->flags &
							  VDIN_FLAG_RDMA_ENABLE),
							  devp->curr_wr_vfe);
#endif
			/* enable write ddr */
			vdin_resume_hw_write(devp, 0);
			/*save the first field stamp*/
			if (devp->debug.vdin_dbg_en)
				pr_info("vdin%d devp->curr_wr_vfe is config.\n",
					devp->index);
		} else {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_NO_WR_FE;
			vdin_drop_frame_info(devp, "no wr vfe");
			goto irq_handled;
		}
	}

	if (!vdin_get_video_ready_state(devp->parm.port) &&
		vdin_support_axis_change(devp)) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_FAKE_IRQ;
		vdin_drop_frame_info(devp, "video no already");
		goto irq_handled;
	}

	if (vdin_is_axis_change(devp))
		vdin_set_axis_info(devp);

	/* Input validity check after write DDR is enabled */
	if (!vdin_is_input_valid(devp) &&
		!devp->debug.invalid_input_en &&
		!devp->set_canvas_manual &&
		!devp->is_lcd_mute) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_FAKE_IRQ;
		vdin_drop_frame_info(devp, "no data input");
		goto irq_handled;
	}

	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_VF)
		pr_info("vdin%d,[%d %d],WL:%d WR:%d RL:%d RM:%d,last_vf:%d,cur_vf:%d\n",
			devp->index, devp->irq_cnt, devp->frame_cnt,
			devp->vfp->wr_list_size, devp->vfp->wr_mode_size,
			devp->vfp->rd_list_size, devp->vfp->rd_mode_size,
			!devp->last_wr_vfe ? -1 : devp->last_wr_vfe->vf.index,
			!devp->curr_wr_vfe ? -1 : devp->curr_wr_vfe->vf.index);

	if (devp->prop.loopback_axis_en) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_DROP_FRAME;
		vdin_drop_frame_info(devp, "axis change drop frame");
		devp->prop.loopback_axis_en = false;
	}

	if (devp->dts_config.chk_write_done_en &&
		!devp->is_lcd_mute) {
		if (!vdin_write_done_check(devp)) {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_SKIP_FRAME;
			vdin_drop_frame_info(devp, "write done check");
		}
	}

	next_wr_vfe = provider_vf_peek(devp->vfp);
	if (devp->last_wr_vfe) {
		/*add for force vdin buffer recycle*/
		if (!next_wr_vfe &&
		    (devp->flags & VDIN_FLAG_FORCE_RECYCLE) &&
		    !devp->is_one_buffer)
			put_md = VDIN_VF_RECYCLE;
		else
			put_md = VDIN_VF_PUT;

		vdin_get_crc_val(&devp->last_wr_vfe->vf, devp);
		vdin_vframe_put_and_recycle(devp, devp->last_wr_vfe,
					    put_md);
		devp->last_wr_vfe = NULL;

		if (devp->set_canvas_manual == 1) {
			devp->keystone_vframe_ready = 1;
			wake_up_interruptible(&vframe_waitq);
		} else if (devp->work_mode != VDIN_WORK_MD_V4L) {
			vf_notify_receiver(devp->name,
					   VFRAME_EVENT_PROVIDER_VFRAME_READY,
					   NULL);
		}
	}

	/*check vs is valid base on the time during continuous vs*/
	vdin_check_cycle(devp);

	/* ignore invalid vs base on the continuous fields
	 * different cnt to void screen flicker
	 */

	last_field_type = devp->curr_field_type;
	vdin_get_curr_field_type(devp);

	curr_wr_vfe = devp->curr_wr_vfe;
	curr_wr_vf  = &curr_wr_vfe->vf;

	curr_wr_vf->type = last_field_type;
	curr_wr_vf->type_original = curr_wr_vf->type;

	vdin_update_hdcp(devp, curr_wr_vfe);
	vdin_mif_secure(devp, curr_wr_vfe);
	vdin_set_vfe_type(devp, curr_wr_vfe);
	vdin_set_vframe_prop_info(curr_wr_vf, devp);
	vdin_backup_histgram(curr_wr_vf, devp);
	vdin_hist_tgt(devp, curr_wr_vf);
	vdin_calculate_duration(devp);

	if (devp->frontend && devp->frontend->dec_ops) {
		dec_ops = devp->frontend->dec_ops;
		/*pass the histogram information to viu in frontend*/
		devp->frontend->private_data = &curr_wr_vf->prop;
		ret = dec_ops->decode_isr(devp->frontend, devp->h_cnt64, devp->port_type);
		if (ret == TVIN_BUF_SKIP) {
			if (devp->debug.vdin_dbg_en)
				pr_info("%s buffer(%u) skipped.\n",
					__func__, curr_wr_vf->index);
			goto irq_handled;
		/*if the current buffer is reserved,recycle tmp list,
		 * put current buffer to tmp list
		 */
		} else if (ret == TVIN_BUF_TMP) {
			recycle_tmp_vfs(devp->vfp);
			tmp_vf_put(curr_wr_vfe, devp->vfp);
			curr_wr_vfe = NULL;
			if (devp->debug.vdin_dbg_en)
				pr_info("vdin%d:%s curr_wr_vfe is null.\n",
					devp->index, __func__);
		/*function of capture end,the reserved is the best*/
		} else if (ret == TVIN_BUF_RECYCLE_TMP) {
			tmp_to_rd(devp->vfp);
			devp->vdin_irq_flag = VDIN_IRQ_FLG_SKIP_FRAME;
			vdin_drop_frame_info(devp, "TVIN_BUF_RECYCLE_TMP");
			goto irq_handled;
		}
	}
	/*check the skip frame*/
	if (devp->frontend && devp->frontend->sm_ops) {
		sm_ops = devp->frontend->sm_ops;
		if (sm_ops->check_frame_skip &&
			sm_ops->check_frame_skip(devp->frontend, devp->port_type)) {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_SKIP_FRAME;
			vdin_drop_frame_info(devp, "check frame skip");
			goto irq_handled;
		}
	}

	/* no buffer */
	if (!next_wr_vfe && !devp->is_one_buffer) {
		devp->vdin_irq_flag = VDIN_IRQ_FLG_NO_NEXT_FE;
		vdin_drop_frame_info(devp, "1-no next fe");
		goto irq_handled;
	}

	if (curr_wr_vfe) {
		curr_wr_vfe->flag |= VF_FLAG_NORMAL_FRAME;
		/* provider_vf_put(curr_wr_vfe, devp->vfp); */
		devp->last_wr_vfe = curr_wr_vfe;
	}

	/* prepare for next input data */
	next_wr_vfe = provider_vf_get(devp->vfp);

	if (!next_wr_vfe) {
		if (devp->is_one_buffer) {
			next_wr_vfe = curr_wr_vfe;
			if (!next_wr_vfe)
				goto irq_handled;
		} else {
			devp->vdin_irq_flag = VDIN_IRQ_FLG_NO_NEXT_FE;
			vdin_drop_frame_info(devp, "no next wr vfe");
			goto irq_handled;
		}
	}

	/* debug for video latency */
	next_wr_vfe->vf.ready_jiffies64 = jiffies_64;
	next_wr_vfe->vf.ready_clock[0] = sched_clock();

	vdin_frame_write_ctrl_set(devp, next_wr_vfe,
				  devp->flags & VDIN_FLAG_RDMA_ENABLE);
	devp->curr_wr_vfe = next_wr_vfe;
	vdin_frame_valid(devp, next_wr_vfe);

	if (devp->set_canvas_manual != 1 &&
	    devp->work_mode != VDIN_WORK_MD_V4L)
		vf_notify_receiver(devp->name,
			VFRAME_EVENT_PROVIDER_VFRAME_READY, NULL);

	devp->frame_cnt++;
	vdin_slt_test(devp);

irq_handled:
	//vdin_force_mif_ctl(devp, devp->flags & VDIN_FLAG_RDMA_ENABLE, true);
	vdin_dbg_access_reg(devp, 1);
	if (devp->local_var.vd1_ch1_stop_flag && devp->rdma_handle)
		rdma_write_reg_bits(devp->rdma_handle,
				    VDIN_LFIFO_CTRL + devp->addr_offset, 0,
				    CH1_OUT_EN_BIT, 1);
	devp->vdin_irq_flag = 0;
	spin_unlock_irqrestore(&devp->isr_lock, flags);
#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
	if ((devp->flags & VDIN_FLAG_RDMA_ENABLE) &&
	    (devp->flags_isr & VDIN_FLAG_RDMA_DONE)) {
		ret = rdma_config(devp->rdma_handle,
				  (devp->rdma_enable & 1) ?
				  devp->rdma_irq : RDMA_TRIGGER_MANUAL);
		if (ret == 0)
			devp->flags_isr |= VDIN_FLAG_RDMA_DONE;
		else
			devp->flags_isr &= ~VDIN_FLAG_RDMA_DONE;
	}
#endif
	isr_log(devp->vfp);

	return IRQ_HANDLED;
}
#endif

static void vdin_dv_dwork(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct vdin_dev_s *devp =
		container_of(dwork, struct vdin_dev_s, dv.dv_dwork);

	if (!devp || !devp->frontend) {
		pr_info("%s, dwork error !!!\n", __func__);
		return;
	}
	if (vdin_dv_is_visf_data(devp)) {
		vdin_dolby_buffer_update(devp, devp->dv.dv_cur_index);
		vdin_dolby_addr_update(devp, devp->dv.dv_next_index, 0);
	}

	cancel_delayed_work(&devp->dv.dv_dwork);
}

/*ensure vlock mux switch avoid vlock vsync region*/
static void vdin_vlock_dwork(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct vdin_dev_s *devp =
		container_of(dwork, struct vdin_dev_s, vlock_dwork);
#ifndef VDIN_BRINGUP_NO_VLOCK
	if (!devp || !devp->frontend || !devp->curr_wr_vfe) {
		pr_info("%s, dwork error !!!\n", __func__);
		return;
	}

	if (!(devp->flags & VDIN_FLAG_DEC_OPENED)) {
		cancel_delayed_work(&devp->vlock_dwork);
		return;
	}

	//vdin_vlock_input_sel(devp->curr_field_type,
	//		     devp->curr_wr_vfe->vf.source_type);
#endif
	cancel_delayed_work(&devp->vlock_dwork);
}

/*function:open device
 *	1.request irq to open device configure vdinx
 *	2.disable irq until vdin is configured completely
 */
static int vdin_open(struct inode *inode, struct file *file)
{
	struct vdin_dev_s *devp;
	int ret = 0;
	/* Get the per-device structure that contains this cdev */
	devp = container_of(inode->i_cdev, struct vdin_dev_s, cdev);
	file->private_data = devp;

	if (!devp)
		return -ENXIO;

	if (devp->index == 0 && devp->dtdata->vdin0_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return -ENXIO;
	}

	if (devp->index == 1 && devp->dtdata->vdin1_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return -ENXIO;
	}

	if (devp->index >= VDIN_MAX_DEVS)
		return -ENXIO;

	mutex_lock(&devp->fe_lock);
	/* A new legacy owner must not install another IRQ during V4L2 capture. */
	if (devp->v4l2_open_count && !(devp->flags & VDIN_FLAG_FS_OPENED)) {
		mutex_unlock(&devp->fe_lock);
		return -EBUSY;
	}
	devp->fs_open_cnt++;
	if (devp->flags & VDIN_FLAG_FS_OPENED) {
		if (devp->debug.vdin_dbg_en)
			pr_info("%s, device %s opened already\n",
				__func__, dev_name(devp->dev));
		mutex_unlock(&devp->fe_lock);
		return 0;
	}

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1))
		vdin_afbce_vpu_clk_mem_pd(devp, 1);
		/*switch_vpu_mem_pd_vmod(VPU_AFBCE, VPU_MEM_POWER_ON);*/

	devp->flags |= VDIN_FLAG_FS_OPENED;

	/* request irq */
	if (devp->work_mode_simple) {
		ret = request_irq(devp->irq, vdin_isr_simple, IRQF_SHARED,
				  devp->irq_name, (void *)devp);

		disable_irq(devp->irq);
		devp->flags |= VDIN_FLAG_ISR_REQ;
		devp->flags &= (~VDIN_FLAG_ISR_EN);
		if (devp->debug.vdin_dbg_en)
			pr_info("%s vdin.%d simple request_irq\n", __func__,
				devp->index);
	} else {
		if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
			ret = request_irq(devp->irq, vdin_isr, IRQF_SHARED,
					devp->irq_name, (void *)devp);

			if (ret)
				pr_err("err:req vs irq fail\n");
		}
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) && devp->index == 0 &&
		    devp->vpu_crash_irq > 0) {
			ret = request_irq(devp->vpu_crash_irq, vpu_crash_isr,
					   IRQF_SHARED,
					   devp->vpu_crash_irq_name,
					   (void *)devp);
			if (ret)
				pr_err("err:req crash_irq fail\n");
			else
				pr_info("vdin%d req crash irq %d\n",
					devp->index, devp->vpu_crash_irq);
		}
		if (devp->wr_done_irq > 0) {
			ret = request_irq(devp->wr_done_irq, vdin_write_done_isr,
					  IRQF_SHARED, devp->wr_done_irq_name,
					  (void *)devp);
			if (ret)
				pr_err("err:req wr_done_irq fail\n");
			else
				pr_info("vdin%d req wr_done irq %d\n", devp->index,
					devp->wr_done_irq);
		}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
		/* only for t7 meta data */
		if (devp->vdin2_meta_wr_done_irq > 0) {
			ret = request_irq(devp->vdin2_meta_wr_done_irq,
					  vdin_wrmif2_dv_meta_wr_done_isr,
					  IRQF_SHARED,
					  devp->vdin2_meta_wr_done_irq_name,
					  (void *)devp);
			if (ret)
				pr_err("err:req meta_wr_done_irq fail\n");
		}
#endif
	}

	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		devp->flags |= VDIN_FLAG_ISR_REQ;
		devp->flags &= (~VDIN_FLAG_ISR_EN);
		/*disable irq until vdin is configured completely*/
		disable_irq(devp->irq);
	}
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) && devp->index == 0 &&
	    devp->vpu_crash_irq > 0)
		disable_irq(devp->vpu_crash_irq);
	if (devp->wr_done_irq > 0)
		disable_irq(devp->wr_done_irq);
	if (devp->vdin2_meta_wr_done_irq > 0)
		disable_irq(devp->vdin2_meta_wr_done_irq);

	if (devp->debug.vdin_dbg_en)
		pr_info("%s vdin.%d disable_irq\n", __func__,
			devp->index);

	/* remove the hardware limit to vertical [0-max]*/
	/* WRITE_VCBUS_REG(VPP_PREBLEND_VD1_V_START_END, 0x00000fff); */
	if (devp->debug.vdin_dbg_en)
		pr_info("open device %s ok\n", dev_name(devp->dev));
	mutex_unlock(&devp->fe_lock);
	return ret;
}

/*function:
 *	close device
 *	a.vdin_stop_dec
 *	b.vdin_close_fe
 *	c.free irq
 */
static int vdin_release(struct inode *inode, struct file *file)
{
	struct vdin_dev_s *devp;

	if (!file->private_data)
		return -EINVAL;

	devp = file->private_data;

	if (devp->index == 0 && devp->dtdata->vdin0_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return 0;
	}

	if (devp->index == 1 && devp->dtdata->vdin1_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return 0;
	}

	mutex_lock(&devp->fe_lock);
	if (!(devp->flags & VDIN_FLAG_FS_OPENED)) {
		if (devp->debug.vdin_dbg_en)
			pr_info("%s, device %s not opened\n",
				__func__, dev_name(devp->dev));
		mutex_unlock(&devp->fe_lock);
		return 0;
	}

	devp->fs_open_cnt--;
	if (devp->fs_open_cnt) {
		pr_info("%s, device %s fs release(%d)\n",
				__func__, dev_name(devp->dev), devp->fs_open_cnt);
		mutex_unlock(&devp->fe_lock);
		return 0;
	}

	/* Keep file resources until V4L2's last close has stopped DMA. */
	if (devp->v4l2_open_count) {
		mutex_unlock(&devp->fe_lock);
		return 0;
	}
	if (devp->flags & VDIN_FLAG_DEC_STARTED) {
		devp->flags |= VDIN_FLAG_DEC_STOP_ISR;
		vdin_stop_dec(devp);
		/* init flag */
		devp->flags &= ~VDIN_FLAG_DEC_STOP_ISR;
		/* clear the flag of decode started */
		devp->flags &= (~VDIN_FLAG_DEC_STARTED);
	}
	if (devp->flags & VDIN_FLAG_DEC_OPENED)
		vdin_close_fe(devp);

	devp->flags &= (~VDIN_FLAG_SNOW_FLAG);

	vdin_release_file_resources(devp);

	file->private_data = NULL;

	/* reset the hardware limit to vertical [0-1079]  */
	/* WRITE_VCBUS_REG(VPP_PREBLEND_VD1_V_START_END, 0x00000437); */
	/*if (vdin_dbg_en)*/
	pr_info("vdin%d close device %s ok flags=0x%x\n", devp->index,
		dev_name(devp->dev),
		devp->flags);
	mutex_unlock(&devp->fe_lock);
	return 0;
}

/* Caller holds fe_lock. A last legacy close may be deferred by V4L2. */
void vdin_release_file_resources(struct vdin_dev_s *devp)
{
	if (devp->fs_open_cnt || devp->v4l2_open_count ||
	    !(devp->flags & VDIN_FLAG_FS_OPENED))
		return;

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TL1))
		vdin_afbce_vpu_clk_mem_pd(devp, 0);
	devp->flags &= ~VDIN_FLAG_FS_OPENED;

	/* free irq */
	if (devp->flags & VDIN_FLAG_ISR_REQ) {
		devp->flags &= (~VDIN_FLAG_ISR_REQ);
		free_irq(devp->irq, (void *)devp);
		if (devp->debug.vdin_dbg_en)
			pr_info("%s vdin.%d free vs irq:%d\n", __func__,
				devp->index, devp->irq);
	}

	if (!devp->work_mode_simple) {
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) && devp->index == 0 &&
		    devp->vpu_crash_irq > 0) {
			free_irq(devp->vpu_crash_irq, (void *)devp);
			if (devp->debug.vdin_dbg_en)
				pr_info("%s vdin.%d free crash irq\n", __func__,
					devp->index);
		}

		if (devp->wr_done_irq > 0) {
			free_irq(devp->wr_done_irq, (void *)devp);
			if (devp->debug.vdin_dbg_en)
				pr_info("%s vdin.%d free wr done irq\n", __func__,
					devp->index);
		}

		if (devp->vdin2_meta_wr_done_irq > 0) {
			free_irq(devp->vdin2_meta_wr_done_irq, (void *)devp);
			if (devp->debug.vdin_dbg_en)
				pr_info("%s vdin.%d free meta irq\n", __func__,
					devp->index);
		}
	}
}

static int vdin_cmd_check(struct vdin_dev_s *devp, unsigned int cmd)
{
	if (devp->debug.ignore_vdin_ioctl == 0xff ||
	    devp->debug.ignore_vdin_ioctl == _IOC_NR(cmd))
		return -EBUSY;

	/* Allow preview to reclaim an idle frontend prepared by S_INPUT. */
	if (cmd == TVIN_IOC_OPEN && !READ_ONCE(devp->v4l2_open_count) &&
	    !(devp->flags & VDIN_FLAG_DEC_STARTED))
		return 0;

	if (devp->work_mode == VDIN_WORK_MD_V4L &&
	   (devp->vdin_function_sel & VDIN_V4L2_IOCTL_CHK) &&
		!(cmd == TVIN_IOC_G_PARM          ||
		  cmd == TVIN_IOC_G_SIG_INFO      ||
		  cmd == TVIN_IOC_G_FRONTEND_INFO ||
		  cmd == TVIN_IOC_G_BUF_INFO      ||
		  cmd == TVIN_IOC_GET_COLOR_RANGE ||
		  cmd == TVIN_IOC_G_INPUT_TIMING  ||
		  cmd == TVIN_IOC_G_EVENT_INFO))
		return -EBUSY;

	return 0;
}

/*
 * prop.frame_rate is prop.fps-Hz (x100). When VTEM next_tfr is absent but QMS+M_const
 * is on, frame_rate assign to nextfr
 */
static bool vdin_qms_next_tfr_valid(u32 next_tfr)
{
	return next_tfr && next_tfr >= 23976 && next_tfr <= 120000;
}

static u32 vdin_qms_next_tfr_config(u32 fr_rate)
{
	if (fr_rate >= 2390 && fr_rate < 2400)
		return 23976;
	if (fr_rate >= 2990 && fr_rate < 3000)
		return 29970;
	if (fr_rate >= 4790 && fr_rate < 4800)
		return 47952;
	if (fr_rate >= 5990 && fr_rate < 6000)
		return 59940;
	if (fr_rate >= 11980 && fr_rate < 12000)
		return 119880;
	return fr_rate * 10;
}

/* vdin ioctl cmd:
 *	TVIN_IOC_OPEN /TVIN_IOC_CLOSE
 *	TVIN_IOC_START_DEC /TVIN_IOC_STOP_DEC
 *	TVIN_IOC_VF_REG /TVIN_IOC_VF_UNREG
 *	TVIN_IOC_G_SIG_INFO /TVIN_IOC_G_BUF_INFO
 *	TVIN_IOC_G_PARM
 *	TVIN_IOC_START_GET_BUF /TVIN_IOC_GET_BUF
 *	TVIN_IOC_PAUSE_DEC /TVIN_IOC_RESUME_DEC
 *	TVIN_IOC_FREEZE_VF /TVIN_IOC_UNFREEZE_VF
 *	TVIN_IOC_CALLMASTER_SET
 *	TVIN_IOC_SNOW_ON /TVIN_IOC_SNOW_OFF
 */
static long vdin_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	long ret = 0;
	int i;
	int callmaster_status = 0;
	struct vdin_dev_s *devp = NULL;
	void __user *argp = (void __user *)arg;
	struct vdin_parm_s param;
	struct vdin_hist_s vdin1_hist_temp;
	struct page *page;
	//struct vdin_set_canvas_s vdin_set_canvas[VDIN_CANVAS_MAX_CNT];
	struct vdin_set_canvas_s vdin_set_canvas;
	unsigned int sel_afbce = 0;
	struct vdin_set_canvas_addr_s *p_cvs = NULL;
	bool set_main = true;
	bool vd1_need_free = false; //free sub
	unsigned int idx = 0;
	unsigned int recovery_idx = 0;
	struct vdin_vrr_freesync_param_s vdin_vrr_status;
	struct vdin_qms_param_s vdin_qms_status;
	unsigned int tmp = 0;
	unsigned int vdin_need_mem_size = 0;
	u32 next_tfr = 0;
	struct dma_heap *heap = NULL;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	struct vdin_dump_buf_arg dump_arg;
	struct vdin_dump_afbc_buf_arg dump_afbc_arg;
	size_t written_bytes;
	void *kernel_buf;
	void *head_buf;
	void *table_buf;
	void *body_buf;
	void __user *user_head_ptr = NULL;
	void __user *user_table_ptr = NULL;
	void __user *user_body_ptr = NULL;
	void __user *user_buf = NULL;
#endif
	/* Get the per-device structure that contains this cdev */
	if (!file->private_data)
		return -EINVAL;

	devp = file->private_data;

	if (devp->index == 0 && devp->dtdata->vdin0_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return 0;
	}

	if (devp->index == 1 && devp->dtdata->vdin1_en == 0) {
		pr_err("%s vdin%d not enable\n", __func__, devp->index);
		return 0;
	}

	if (vdin_cmd_check(devp, cmd)) {
		pr_warn("vdin%d,ignore cmd:%#x %#x\n",
			devp->index, cmd, _IOC_NR(cmd));
		return -EBUSY;
	}

	if (devp->debug.vdin_dbg_en & VDIN_DBG_CNTL_IOCTL)
		pr_info("vdin%d cmd:0x%x %#x come in\n",
			devp->index, cmd, _IOC_NR(cmd));

	switch (cmd) {
	case TVIN_IOC_OPEN: {
		struct tvin_parm_s parm = {0};
		enum tvin_port_e capture_port = TVIN_PORT_NULL;

		mutex_lock(&devp->fe_lock);
		if (copy_from_user(&parm, argp, sizeof(struct tvin_parm_s))) {
			pr_err("TVIN_IOC_OPEN(%d) invalid parameter\n",
			       devp->index);
			ret = -EFAULT;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (devp->debug.vdin_time_en)
			pr_info("TVIN_IOC_OPEN %ums.\n",
				jiffies_to_msecs(jiffies));
		ret = vdin_reclaim_v4l2(devp, &capture_port);
		if (ret) {
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (devp->flags & VDIN_FLAG_DEC_OPENED) {
			pr_err("TVIN_IOC_OPEN(%d) port %s opend already\n",
			       parm.index, tvin_port_str(parm.port));
			ret = -EBUSY;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		devp->parm.index = parm.index;
		devp->parm.port  = parm.port;
		devp->unstable_flag = false;
		ret = vdin_open_fe(devp->parm.port, devp->parm.index, devp);
		if (ret) {
			pr_err("TVIN_IOC_OPEN(%d) failed to open port 0x%x\n",
			       devp->index, parm.port);
			ret = -EFAULT;
			mutex_unlock(&devp->fe_lock);
			break;
		}

#ifdef CONFIG_AMLOGIC_MEDIA_TVIN_HDMI
		if (IS_HDMI_SRC(capture_port))
			rx_update_edid_callback(capture_port, RX_EDID_DEFAULT);
#endif
		/*devp->flags |= VDIN_FLAG_DEC_OPENED;*/
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_OPEN(%d) port %s opened ok\n\n",
				parm.index,	tvin_port_str(devp->parm.port));
		mutex_unlock(&devp->fe_lock);
		break;
	}
	case TVIN_IOC_START_DEC: {
		struct tvin_parm_s parm = {0};
		enum tvin_sig_fmt_e fmt;

		mutex_lock(&devp->fe_lock);
		if (devp->v4l2_open_count) {
			ret = -EBUSY;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (copy_from_user(&parm, argp, sizeof(struct tvin_parm_s))) {
			pr_err("TVIN_IOC_START_DEC(%d) invalid parameter\n",
			       devp->index);
			ret = -EFAULT;
			mutex_unlock(&devp->fe_lock);
			break;
		}

		if (devp->flags & VDIN_FLAG_DEC_STARTED) {
			pr_err("TVIN_IOC_START_DEC(%d) port 0x%x, started already flags=0x%x\n",
			       parm.index, parm.port, devp->flags);
			ret = -EBUSY;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (devp->debug.vdin_time_en) {
			devp->start_time = jiffies_to_msecs(jiffies);
			pr_info("TVIN_IOC_START_DEC %ums.\n", devp->start_time);
		}
		if ((devp->parm.info.status != TVIN_SIG_STATUS_STABLE ||
		     devp->parm.info.fmt == TVIN_SIG_FMT_NULL) &&
		    !IS_TVAFE_ATV_SRC(devp->parm.port)) {
			pr_err("TVIN_IOC_START_DEC: port %s fmt:%s,start invalid\n",
			       tvin_port_str(devp->parm.port),
			       tvin_sig_fmt_str(parm.info.fmt));
			pr_err("	status: %s, fmt: %s\n",
			       tvin_sig_status_str(devp->parm.info.status),
			       tvin_sig_fmt_str(devp->parm.info.fmt));
			ret = -EPERM;
				mutex_unlock(&devp->fe_lock);
				break;
		}
		if (parm.info.fmt == TVIN_SIG_FMT_NULL) {
			if (IS_TVAFE_ATV_SRC(devp->parm.port)) {
				de_fmt_flag = 1;
				devp->parm.info.fmt = TVIN_SIG_FMT_CVBS_NTSC_M;
				fmt = devp->parm.info.fmt;
			} else {
				pr_err("port:%s,fmt null\n", tvin_port_str(devp->parm.port));
				ret = -EFAULT;
				mutex_unlock(&devp->fe_lock);
				break;
			}
		} else {
			de_fmt_flag = 0;
			devp->parm.info.fmt = parm.info.fmt;
			fmt = parm.info.fmt;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("port:0x%x, set fmt:0x%x\n", devp->parm.port, fmt);
		devp->fmt_info_p =
				(struct tvin_format_s *)tvin_get_fmt_info(fmt);
		if (!devp->fmt_info_p) {
			pr_err("TVIN_IOC_START_DEC(%d) error, fmt is null\n",
			       devp->index);
			ret = -EFAULT;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		devp->is_status_locked = true;
		ret = vdin_start_dec(devp);
		if (ret) {
			pr_err("TVIN_IOC_START_DEC(%d) error, start_dec fail\n",
			       devp->index);
			ret = -EFAULT;
			devp->is_status_locked = false;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		devp->flags |= VDIN_FLAG_DEC_STARTED;
		if (devp->parm.port != TVIN_PORT_VIU1 ||
		    devp->dts_config.viu_hw_irq != 0) {
			/*enable irq */
			enable_irq(devp->irq);
			devp->flags |= VDIN_FLAG_ISR_EN;
			vdin_calculate_isr_interval_value(devp); //init pre cur us value

			if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) &&
			    devp->index == 0 && devp->vpu_crash_irq > 0)
				enable_irq(devp->vpu_crash_irq);

			if (devp->wr_done_irq > 0)
				enable_irq(devp->wr_done_irq);

			/* for t7 dv meta data */
			if (/*vdin_is_dolby_signal_in(devp) &&*/
			    /*devp->index == devp->dv.dv_path_idx &&*/
			    devp->vdin2_meta_wr_done_irq > 0) {
				enable_irq(devp->vdin2_meta_wr_done_irq);
				pr_info("enable meta wt done irq %d\n",
					devp->vdin2_meta_wr_done_irq);
			}
			if (devp->debug.vdin_dbg_en)
				pr_info("%s START_DEC vdin.%d enable_irq(%d)\n",
					__func__, devp->index, devp->irq);
		}

		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_START_DEC(%d) port %s, decode started ok flags=0x%x\n",
				devp->index,
				tvin_port_str(devp->parm.port), devp->flags);
		devp->is_status_locked = false;
		mutex_unlock(&devp->fe_lock);
		break;
	}
	case TVIN_IOC_STOP_DEC:	{
		struct tvin_parm_s *parm = &devp->parm;

		mutex_lock(&devp->fe_lock);
		if (devp->v4l2_open_count) {
			ret = -EBUSY;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
			pr_err("TVIN_IOC_STOP_DEC(%d) decode haven't started flags=0x%x\n",
			       devp->index, devp->flags);
			ret = -EPERM;
			mutex_unlock(&devp->fe_lock);
			break;
		}

		if (devp->debug.vdin_time_en) {
			devp->start_time = jiffies_to_msecs(jiffies);
			pr_info("TVIN_IOC_STOP_DEC %ums.\n", devp->start_time);
		}

		devp->flags |= VDIN_FLAG_DEC_STOP_ISR;
		vdin_stop_dec(devp);
		/* init flag */
		devp->flags &= ~VDIN_FLAG_DEC_STOP_ISR;
		/* devp->flags &= ~VDIN_FLAG_FORCE_UNSTABLE; */
		/* clear the flag of decode started */
		devp->flags &= (~VDIN_FLAG_DEC_STARTED);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_STOP_DEC(%d) port %s, decode stop ok flags=0x%x\n",
				devp->index, tvin_port_str(parm->port), devp->flags);

		mutex_unlock(&devp->fe_lock);
		if (IS_HDMI_SRC(parm->port)) {
			reset_tvin_smr(devp->index);
			tvin_smr_init(devp);
			devp->parm.info.status = TVIN_SIG_STATUS_UNSTABLE;
		}
		break;
	}
	case TVIN_IOC_VF_REG:
		if ((devp->flags & VDIN_FLAG_DEC_REGISTERED)
				== VDIN_FLAG_DEC_REGISTERED) {
			pr_err("TVIN_IOC_VF_REG(%d) decoder is registered already\n",
			       devp->index);
			ret = -EINVAL;
			break;
		}
		devp->flags |= VDIN_FLAG_DEC_REGISTERED;
		vdin_vf_reg(devp);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_VF_REG(%d) ok\n\n", devp->index);
		break;
	case TVIN_IOC_VF_UNREG:
		if ((devp->flags & VDIN_FLAG_DEC_REGISTERED)
		    != VDIN_FLAG_DEC_REGISTERED) {
			pr_err("TVIN_IOC_VF_UNREG(%d) decoder isn't registered\n",
			       devp->index);
			ret = -EINVAL;
			break;
		}
		devp->flags &= (~VDIN_FLAG_DEC_REGISTERED);
		vdin_vf_unreg(devp);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_VF_REG(%d) ok\n\n", devp->index);
		break;
	case TVIN_IOC_CLOSE: {
		struct tvin_parm_s *parm = &devp->parm;
		enum tvin_port_e port = parm->port;

		mutex_lock(&devp->fe_lock);
		if (devp->v4l2_open_count) {
			ret = -EBUSY;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (!(devp->flags & VDIN_FLAG_DEC_OPENED)) {
			pr_err("TVIN_IOC_CLOSE(%d) you have not opened port\n",
			       devp->index);
			ret = -EPERM;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		if (devp->debug.vdin_time_en)
			pr_info("TVIN_IOC_CLOSE %ums.\n",
				jiffies_to_msecs(jiffies));
		vdin_close_fe(devp);
		/*devp->flags &= (~VDIN_FLAG_DEC_OPENED);*/
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_CLOSE(%d) port %s closed ok\n\n",
				parm->index,
				tvin_port_str(port));

		mutex_unlock(&devp->fe_lock);
		break;
	}
	case TVIN_IOC_S_PARM: {
		struct tvin_parm_s parm = {0};

		if (copy_from_user(&parm, argp, sizeof(struct tvin_parm_s))) {
			ret = -EFAULT;
			break;
		}
		devp->parm.flag = parm.flag;
		devp->parm.reserved = parm.reserved;
		break;
	}
	case TVIN_IOC_G_PARM: {
		struct tvin_parm_s parm;

		memcpy(&parm, &devp->parm, sizeof(struct tvin_parm_s));
		/* if (devp->flags & VDIN_FLAG_FORCE_UNSTABLE)
		 *		parm.info.status = TVIN_SIG_STATUS_UNSTABLE;
		 */
		if (copy_to_user(argp, &parm, sizeof(struct tvin_parm_s)))
			ret = -EFAULT;
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_G_PARM signal_type:%#x status:%#x\n",
				devp->parm.info.signal_type, devp->parm.info.status);
		break;
	}
	case TVIN_IOC_G_SIG_INFO: {
		struct tvin_info_s info;

		memset(&info, 0, sizeof(struct tvin_info_s));
		mutex_lock(&devp->fe_lock);
		/* if port is not opened, ignore this command */
		if (!(devp->flags & VDIN_FLAG_DEC_OPENED)) {
			ret = -EPERM;
			mutex_unlock(&devp->fe_lock);
			pr_info("vdin get info fail, DEC_OPENED\n");
			break;
		}
		memcpy(&info, &devp->parm.info, sizeof(struct tvin_info_s));
		if (info.status != TVIN_SIG_STATUS_STABLE)
			info.fps = 0;

		if (copy_to_user(argp, &info, sizeof(struct tvin_info_s)))
			ret = -EFAULT;

		if (devp->debug.vdin_dbg_en)
			pr_info("%s signal_type: 0x%x,status:0x%x,fr:%d ratio:%d\n",
				__func__, info.signal_type, info.status, info.fps,
				info.aspect_ratio);
		mutex_unlock(&devp->fe_lock);
		break;
	}
	case TVIN_IOC_G_MISC_INFO: {
		struct tvin_misc_info_s misc_info;

		memset(&misc_info, 0, sizeof(struct tvin_misc_info_s));
		mutex_lock(&devp->fe_lock);
		/* if port is not opened, ignore this command */
		if (!(devp->flags & VDIN_FLAG_DEC_OPENED)) {
			ret = -EPERM;
			mutex_unlock(&devp->fe_lock);
			pr_info("vdin get info fail, DEC_OPENED\n");
			break;
		}
		devp->misc_info.hdcp_sts = devp->prop.hdcp_sts;
		memcpy(&misc_info, &devp->misc_info, sizeof(struct tvin_misc_info_s));

		if (copy_to_user(argp, &misc_info, sizeof(struct tvin_misc_info_s)))
			ret = -EFAULT;

		if (devp->debug.vdin_dbg_en)
			pr_info("%s afd_info:%#x\n", __func__, misc_info.afd_info);
		mutex_unlock(&devp->fe_lock);
		break;
	}
	case TVIN_IOC_G_FRONTEND_INFO: {
		struct tvin_frontend_info_s info;

		mutex_lock(&devp->fe_lock);
		if (!devp || !devp->fmt_info_p ||
		    devp->parm.info.status != TVIN_SIG_STATUS_STABLE) {
			pr_err("get frontend failure vdin not stable(%d:%d)\n",
				!devp->fmt_info_p, devp->parm.info.status);
			ret = -EFAULT;
			mutex_unlock(&devp->fe_lock);
			break;
		}

		memset(&info, 0, sizeof(struct tvin_frontend_info_s));
		if (devp->prop.raw_color_fmt < TVIN_COLOR_FMT_MAX &&
		    devp->parm.info.cfmt != devp->prop.raw_color_fmt)
			info.cfmt = devp->prop.raw_color_fmt;
		else
			info.cfmt = devp->parm.info.cfmt;
		info.fps = devp->parm.info.fps;
		info.colordepth = devp->prop.colordepth;
		info.scan_mode = devp->fmt_info_p->scan_mode;
		info.height = devp->fmt_info_p->v_active;
		info.width = devp->fmt_info_p->h_active;
		if (copy_to_user(argp, &info,
				 sizeof(struct tvin_frontend_info_s)))
			ret = -EFAULT;
		mutex_unlock(&devp->fe_lock);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_G_FRONTEND_INFO(%d:%#x)\n",
				devp->index, devp->parm.info.fmt);
		break;
	}
	case TVIN_IOC_G_BUF_INFO: {
		if (!devp || !devp->vfp) {
			ret = -EFAULT;
			break;
		}
		struct tvin_buf_info_s buf_info;

		memset(&buf_info, 0, sizeof(buf_info));
		buf_info.buf_count	= devp->canvas_max_num;
		buf_info.buf_width	= devp->canvas_w;
		buf_info.buf_height = devp->canvas_h;
		buf_info.buf_size	= devp->canvas_max_size;
		buf_info.wr_list_size = devp->vfp->wr_list_size;
		if (copy_to_user(argp, &buf_info,
				 sizeof(struct tvin_buf_info_s)))
			ret = -EFAULT;
		break;
	}
	case TVIN_IOC_START_GET_BUF:
		if (!devp || !devp->vfp) {
			ret = -EFAULT;
			break;
		}
		devp->vfp->wr_next = devp->vfp->wr_list.next;
		break;
	case TVIN_IOC_GET_BUF: {
		struct tvin_video_buf_s tv_buf;
		struct vf_entry *vfe;

		if (!devp || !devp->vfp || !devp->vfp->wr_next || !devp->vfp->wr_next->next) {
			pr_info("not TVIN_IOC_START_GET_BUF wr_next is null\n");
			ret = -EFAULT;
			break;
		}

		memset(&tv_buf, 0, sizeof(tv_buf));
		vfe = list_entry(devp->vfp->wr_next, struct vf_entry, list);
		devp->vfp->wr_next = devp->vfp->wr_next->next;
		if (devp->vfp->wr_next != &devp->vfp->wr_list)
			tv_buf.index = vfe->vf.index;
		else
			tv_buf.index = -1;

		if (copy_to_user(argp, &tv_buf, sizeof(struct tvin_video_buf_s)))
			ret = -EFAULT;
		break;
	}
	case TVIN_IOC_PAUSE_DEC:
		vdin_pause_dec(devp, 0);
		break;
	case TVIN_IOC_RESUME_DEC:
		vdin_resume_dec(devp, 0);
		break;
	case TVIN_IOC_FREEZE_VF: {
		mutex_lock(&devp->fe_lock);
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
			pr_err("TVIN_IOC_FREEZE_BUF(%d) decode haven't started\n",
			       devp->index);
			ret = -EPERM;
			mutex_unlock(&devp->fe_lock);
			break;
		}

		if (devp->fmt_info_p->scan_mode == TVIN_SCAN_MODE_PROGRESSIVE)
			vdin_vf_freeze(devp->vfp, 1);
		else
			vdin_vf_freeze(devp->vfp, 2);
		mutex_unlock(&devp->fe_lock);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_FREEZE_VF(%d) ok\n\n", devp->index);
		break;
	}
	case TVIN_IOC_UNFREEZE_VF: {
		mutex_lock(&devp->fe_lock);
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
			pr_err("TVIN_IOC_FREEZE_BUF(%d) decode haven't started\n",
			       devp->index);
			ret = -EPERM;
			mutex_unlock(&devp->fe_lock);
			break;
		}
		vdin_vf_unfreeze(devp->vfp);
		mutex_unlock(&devp->fe_lock);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_UNFREEZE_VF(%d) ok\n\n", devp->index);
		break;
	}
	case TVIN_IOC_CALLMASTER_SET: {
		enum tvin_port_e port_call = TVIN_PORT_NULL;
		struct tvin_frontend_s *fe = NULL;
		/* struct vdin_dev_s *devp = dev_get_drvdata(dev); */
		if (copy_from_user(&port_call,
				   argp,
				   sizeof(enum tvin_port_e))) {
			ret = -EFAULT;
			break;
		}
		fe = tvin_get_frontend(port_call, 0);
		if (fe && fe->dec_ops && fe->dec_ops->callmaster_det) {
			/*call the frontend det function*/
			callmaster_status =
				fe->dec_ops->callmaster_det(port_call, fe);
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("[vdin.%d]:%s callmaster_status=%d,port_call=[%s]\n",
				devp->index, __func__,
				callmaster_status,
				tvin_port_str(port_call));
		break;
	}
	case TVIN_IOC_CALLMASTER_GET: {
		if (copy_to_user(argp, &callmaster_status, sizeof(int))) {
			ret = -EFAULT;
			break;
		}
		callmaster_status = 0;
		break;
	}
	case TVIN_IOC_SNOW_ON:
		devp->flags |= VDIN_FLAG_SNOW_FLAG;
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_SNOW_ON(%d) ok\n\n", devp->index);
		break;
	case TVIN_IOC_SNOW_OFF:
		devp->flags &= (~VDIN_FLAG_SNOW_FLAG);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_SNOW_OFF(%d) ok\n\n", devp->index);
		break;
	case TVIN_IOC_GAME_MODE: {
		if (copy_from_user(&tmp, argp, sizeof(unsigned int))) {
			ret = -EFAULT;
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_GAME_MODE(%d->%d) flags:%#x force:%d auto:%d,%d\n",
				game_mode, tmp, devp->flags, devp->debug.bypass_game_mode,
				devp->auto_game_flag, vdin_is_auto_game_mode(devp));

		if (devp->debug.bypass_game_mode)
			break;

		mutex_lock(&devp->fe_lock);
		if (game_mode != tmp)
			vdin_game_mode_chg(devp, game_mode, tmp);
		game_mode_cfg = tmp;
		game_mode = tmp;
		devp->auto_game_flag = false;
		mutex_unlock(&devp->fe_lock);
		if (!tmp && devp->vdin_game_frc)
			vdin_set_game_frc_on_off(devp, 0);
		break;
	}
	case TVIN_IOC_S_TUNER_ID:
		if (copy_from_user(&devp->tuner_id, argp, sizeof(int))) {
			ret = -EFAULT;
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_S_TUNER_ID(%d) done\n\n", devp->tuner_id);
		break;
	case TVIN_IOC_VRR_MODE:
		if (copy_from_user(&devp->vrr_mode, argp, sizeof(unsigned int))) {
			ret = -EFAULT;
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_VRR_MODE(%d) done\n\n", devp->vrr_mode);
		/* if (devp->vrr_mode) */
		//vdin_frame_lock_check(devp, 1);
		break;
	case TVIN_IOC_G_VRR_STATUS:
		vdin_vrr_status.cur_vrr_status = get_cur_vrr_status(devp);
		vdin_vrr_status.local_dimming_disable = 1;
		vdin_vrr_status.native_color_en = 0;
		vdin_vrr_status.tone_mapping_en = 0;

		if (copy_to_user(argp, &vdin_vrr_status,
					  sizeof(struct vdin_vrr_freesync_param_s))) {
			pr_info("vdin_vrr_status copy fail\n");
			ret = -EFAULT;
		} else {
			devp->vrr_data.cur_vrr_status = vdin_vrr_status.cur_vrr_status;
		}

		if (devp->debug.vdin_dbg_en)
			pr_info("VrrSta:%d LD_dis:%d NC_en:%d TM_en:%d vrr:%d %d %d %d\n",
				vdin_vrr_status.cur_vrr_status,
				vdin_vrr_status.local_dimming_disable,
				vdin_vrr_status.native_color_en,
				vdin_vrr_status.tone_mapping_en,
				devp->prop.vtem_data.vrr_en,
				devp->prop.spd_data.data[0],
				devp->prop.spd_data.data[5],
				devp->pre_prop.spd_data.data[5]);
		break;
	case TVIN_IOC_G_QMS_STATUS:
		memset(&vdin_qms_status, 0, sizeof(vdin_qms_status));
		next_tfr = devp->pre_prop.vtem_data.next_tfr;
		vdin_qms_status.qms_en = devp->pre_prop.vtem_data.qms_en;
		if (vdin_qms_status.qms_en && devp->pre_prop.vtem_data.m_const &&
		    vdin_qms_next_tfr_valid(next_tfr)) {
			vdin_qms_status.qms_fr = next_tfr;
		} else if (vdin_qms_status.qms_en && !next_tfr) {
			vdin_qms_status.qms_fr =
				vdin_qms_next_tfr_config(devp->prop.frame_rate);
		} else {
			vdin_qms_status.qms_en = 0;
		}
		vdin_qms_status.qms_base_fr = devp->parm.info.fps;
		vdin_qms_status.qms_plus_en = devp->prop.qms_plus_flag;

		if (copy_to_user(argp, &vdin_qms_status, sizeof(vdin_qms_status))) {
			pr_info("vdin_qms_status copy fail\n");
			ret = -EFAULT;
			break;
		}

		pr_info("vdin%d G_QMS qms_en:%d ntfr:%d qms_fr:%d qms+:%d fr:%d mc:%d\n",
			devp->index, vdin_qms_status.qms_en, next_tfr,
			vdin_qms_status.qms_fr, devp->prop.qms_plus_flag,
			devp->prop.frame_rate, devp->pre_prop.vtem_data.m_const);
		break;
	case TVIN_IOC_GET_COLOR_RANGE:
		if (copy_to_user(argp, &color_range_force,
				 sizeof(enum tvin_force_color_range_e))) {
			ret = -EFAULT;
			pr_info("TVIN_IOC_GET_COLOR_RANGE err\n\n");
			break;
		}
		pr_info("get color range-%d\n\n", color_range_force);
		break;
	case TVIN_IOC_SET_COLOR_RANGE:
		if (devp->dv.dv_flag) {
			ret = -EFAULT;
			pr_info("dv not support set color\n");
			break;
		}

		if (copy_from_user(&color_range_force, argp,
				   sizeof(enum tvin_force_color_range_e))) {
			ret = -EFAULT;
			pr_info("TVIN_IOC_SET_COLOR_RANGE err\n\n");
			break;
		}
		pr_info("force color range-%d\n\n", color_range_force);
		break;
	case TVIN_IOC_GET_LATENCY_MODE:
		if (devp->parm.info.status != TVIN_SIG_STATUS_STABLE)
			pr_info("get TVIN_IOC_GET_ALLM_MODE signal not stable\n");

		if (copy_to_user(argp, &devp->prop.latency,
				 sizeof(struct tvin_latency_s))) {
			ret = -EFAULT;
			pr_info("TVIN_IOC_GET_ALLM_MODE err\n\n");
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("allm mode-%d,IT=%d,CN=%d,fmm_flag=%d\n\n",
				devp->prop.latency.allm_mode,
				devp->prop.latency.it_content,
				devp->prop.latency.cn_type,
				devp->prop.latency.fmm_flag);
		break;
	case TVIN_IOC_G_FILMMAKER_MODE:
		if (devp->parm.info.status != TVIN_SIG_STATUS_STABLE)
			pr_info("get TVIN_IOC_GET_FILMMAKER_MODE signal not stable\n");

		if (copy_to_user(argp, &devp->prop.filmmaker,
				 sizeof(struct tvin_fmm_s))) {
			ret = -EFAULT;
			pr_info("TVIN_IOC_GET_FILMMAKER_MODE err\n\n");
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("fmm_flag:%d,fmm_vsif:%d,IT=%d,CN=%d,pkt=%d,%d,%d,%d,subtype:%d\n",
				devp->prop.filmmaker.fmm_avi_flag,
				devp->prop.filmmaker.fmm_vsif_flag,
				devp->prop.filmmaker.it_content,
				devp->prop.filmmaker.cn_type,
				devp->prop.filmmaker.fmm_data.pkt_type,
				devp->prop.filmmaker.fmm_data.visf_version,
				devp->prop.filmmaker.fmm_data.payload_length,
				devp->prop.filmmaker.fmm_data.content_type,
				devp->prop.filmmaker.fmm_data.content_subtype);
		break;
	case TVIN_IOC_G_IMAX_STATUS:
		if (devp->parm.info.status != TVIN_SIG_STATUS_STABLE)
			pr_info("get TVIN_IOC_G_IMAX_STATUS signal not stable\n");

		if (copy_to_user(argp, &devp->prop.imax_flag,
				 sizeof(devp->prop.imax_flag))) {
			ret = -EFAULT;
			pr_info("TVIN_IOC_G_IMAX_STATUS err\n\n");
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_G_IMAX_STATUS:%d\n", devp->prop.imax_flag);
		break;
	case TVIN_IOC_G_VDIN_START_HIST:
		if (devp->index == 0) {
			pr_info("TVIN_IOC_G_VDIN_START_HIST can't be used at vdin0\n");
			break;
		}

		if (devp->flags & VDIN_FLAG_SM_DISABLE ||
		    devp->flags & VDIN_FLAG_SUSPEND)
			break;

		mutex_lock(&devp->fe_lock);
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
			viuin_select_loopback_path();
			vdin1_hw_hist_on_off(devp, TRUE);
			//vdin_ioctl_get_hist(devp, &vdin1_hist_temp);
		}
		devp->flags |= VDIN_FLAG_HIST_STARTED;
		mutex_unlock(&devp->fe_lock);

		/* osd+video/only osd: vdin1 hist */
		if (devp->debug.vdin_dbg_en & DBG_VDIN1_HIST)
			pr_info("vdin1_hist start\n");
		break;
	case TVIN_IOC_G_VDIN_GET_HIST:
		if (devp->index == 0 || !(devp->flags & VDIN_FLAG_HIST_STARTED)) {
			pr_info("VDIN_GET_HIST can't be used at vdin0 or hist unopened\n");
			break;
		}

		vdin_ioctl_get_hist(devp, &vdin1_hist_temp);

		if (vdin1_hist_temp.height == 0 || vdin1_hist_temp.width == 0) {
			pr_err("vdin1_hist height or width == 0\n");
			ret = -EFAULT;
		} else if (copy_to_user(argp, &vdin1_hist_temp,
				      sizeof(struct vdin_hist_s))) {
			pr_info("vdin1_hist copy fail\n");
			ret = -EFAULT;
		}
		break;
	case TVIN_IOC_G_VDIN_STOP_HIST:
		if (devp->index == 0 || !(devp->flags & VDIN_FLAG_HIST_STARTED)) {
			pr_info("VDIN_STOP_HIST can't be used at vdin0 or hist unopened\n");
			break;
		}

		mutex_lock(&devp->fe_lock);
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
			viuin_clear_loopback_path();
			vdin1_hw_hist_on_off(devp, FALSE);
		}
		devp->flags &= ~VDIN_FLAG_HIST_STARTED;
		mutex_unlock(&devp->fe_lock);

		if (devp->debug.vdin_dbg_en & DBG_VDIN1_HIST)
			pr_info("vdin1_hist stop\n");
		break;
	case TVIN_IOC_S_VDIN_V4L2START:{
		struct vdin_v4l2_param_s vdin_v4l2_param;

		memset(&vdin_v4l2_param, 0, sizeof(vdin_v4l2_param));
		if (devp->index == 0) {
			pr_info("TVIN_IOC_S_VDIN_V4L2START can't be used at vdin0\n");
			break;
		}

		if (copy_from_user(&vdin_v4l2_param, argp,
				   sizeof(struct vdin_v4l2_param_s))) {
			pr_info("vdin_v4l2_param copy fail\n");
			return -EFAULT;
		}
		if (vdin_v4l2_param.fps == 0) {
			ret = -EFAULT;
			pr_err("TVIN_IOC_S_VDIN_V4L2START,fps should not be zero\n");
			break;
		}
		sel_afbce = vdin_v4l2_param.sel_afbce;
		if (devp->debug.vdin_dbg_en) {
			pr_info("width:%d height:%d dst_width:%d dst_height:%d sel_afbce:%d\n",
				vdin_v4l2_param.width, vdin_v4l2_param.height,
				vdin_v4l2_param.dst_width, vdin_v4l2_param.dst_height, sel_afbce);
			pr_info("fps:%d dst_fmt:%d endian:%d, swap:%d, mode:%d bit_dep:%d secure:%d\n",
				vdin_v4l2_param.fps, vdin_v4l2_param.dst_fmt,
				vdin_v4l2_param.wr_endian, vdin_v4l2_param.input_swap,
				vdin_v4l2_param.mode,
				vdin_v4l2_param.bit_dep, vdin_v4l2_param.secure_memory_en);
		}
		if (sel_afbce == 0 && !devp->vd1_sts_afbce) {
			devp->vd1_sts_mif = true;

			if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
				pr_info("start:enable mif as main\n");
		} else {
			if (sel_afbce == 1 && !devp->vd1_sts_mif) {
				memset(&devp->vd1_para_io, 0, sizeof(devp->vd1_para_io));
				devp->vd1_sts_afbce = true;
				devp->vd1_afbce_pause = false;
				devp->vd1_afbce_pause_io = false;
				if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
					pr_info("start:enable afbce as main\n");

			} else if (sel_afbce == 0 && devp->vd1_sts_afbce) {
				//set mif info only, do not start
				devp->vd1_para_io.x = vdin_v4l2_param.dst_width;
				devp->vd1_para_io.y = vdin_v4l2_param.dst_height;
				devp->vd1_para_io.bits = vdin_v4l2_param.bit_dep;
				devp->vd1_para_io.dst_fmt = vdin_v4l2_param.dst_fmt;
				devp->vd1_para_io.type =
					devp->curr_field_type &
					(~(VIDTYPE_COMPRESS | VIDTYPE_SCATTER));

				devp->canvas_h = devp->vd1_para_io.y;
				devp->canvas_active_w = devp->vd1_para_io.x *
					VDIN_YUV444_8BIT_PER_PIXEL_BYTE;
				devp->canvas_w = roundup(devp->canvas_active_w,
							 devp->canvas_align);
				devp->vd1_sts_mif = true;
				devp->local_var.vd1_ch1_hw_en = false;
				devp->vd1_para_io.sw = true;
				devp->vd1_para_s_update = true;
				pr_info("start:sub mif %dx%d cvs_w=%d cvs_h=%d sw:%d\n",
					devp->vd1_para_io.x, devp->vd1_para_io.y,
					devp->canvas_w, devp->canvas_h,
					devp->vd1_para_io.sw);
				break;
			} else if (sel_afbce == 1 && devp->vd1_sts_mif) {
				//do nothing:
				if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
					pr_info("have set mif, afbce can not act\n");
				break;
			}
		}

		memset(&param, 0, sizeof(struct vdin_parm_s));

		param.h_active = vdin_v4l2_param.width;
		param.v_active = vdin_v4l2_param.height;
		param.dest_h_active = vdin_v4l2_param.dst_width;
		param.dest_v_active = vdin_v4l2_param.dst_height;

		if (vdin_v4l2_param.mode == CAPTURE_VPP0_VIDEO_ONLY)		/* vpp0 */
			param.port = TVIN_PORT_VIU1_WB0_VD1;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP0_OSD_VIDEO)
			param.port = TVIN_PORT_VIU1_WB0_VPP;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP0_OSD_VIDEO_NO_PQ)
			param.port = TVIN_PORT_VIU1_WB0_POST_BLEND;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP0_OSD1_ONLY)
			param.port = TVIN_PORT_VIU1_WB0_OSD1;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP0_OSD2_ONLY)
			param.port = TVIN_PORT_VIU1_WB0_OSD2;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP0_VIDEO_ONLY_NO_PQ)
			param.port = TVIN_PORT_VIU1_VIDEO;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP1_VIDEO_ONLY)	/* vpp1 */
			param.port = TVIN_PORT_VIU2_VD1;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP1_OSD_VIDEO)
			param.port = TVIN_PORT_VIU2_VPP;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP1_OSD1_ONLY)
			param.port = TVIN_PORT_VIU2_OSD1;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP2_VIDEO_ONLY)	/* vpp2 */
			param.port = TVIN_PORT_VIU3_VD1;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP2_OSD_VIDEO)
			param.port = TVIN_PORT_VIU3_VPP;
		else if (vdin_v4l2_param.mode == CAPTURE_VPP2_OSD1_ONLY)
			param.port = TVIN_PORT_VIU3_OSD1;

		if (devp->debug.port != TVIN_PORT_NULL)
			param.port = devp->debug.port;

		param.frame_rate = vdin_v4l2_param.fps;
		param.cfmt = TVIN_YUV422;
		param.colordepth = vdin_v4l2_param.bit_dep;
		param.wr_endian = vdin_v4l2_param.wr_endian;
		param.input_swap = vdin_v4l2_param.input_swap;
		param.secure_memory_en = vdin_v4l2_param.secure_memory_en;
		if (devp->set_canvas_manual == 1)
			param.dfmt = vdin_v4l2_param.dst_fmt;
		else
			param.dfmt = TVIN_YUV422;

		if (devp->set_canvas_manual == 1) {
			if (!devp->debug.conversion) {
				devp->flags |= VDIN_FLAG_MANUAL_CONVERSION;
				devp->debug.dest_cfmt = param.dfmt;
				devp->debug.scaling4w = vdin_v4l2_param.dst_width;
				devp->debug.scaling4h = vdin_v4l2_param.dst_height;
			}
		} else {
			param.reserved |= PARAM_STATE_HISTGRAM;
			/* use 1280X720 for histgram*/
			if (vdin_v4l2_param.width > 1280 &&
				vdin_v4l2_param.height > 720) {
				devp->debug.scaling4w = 1280;
				devp->debug.scaling4h = 720;
				devp->debug.dest_cfmt = TVIN_YUV422;
				devp->flags |= VDIN_FLAG_MANUAL_CONVERSION;
			}
		}

		param.scan_mode = TVIN_SCAN_MODE_PROGRESSIVE;
		param.fmt = TVIN_SIG_FMT_MAX;
		//devp->flags |= VDIN_FLAG_V4L2_DEBUG;
		devp->hist_bar_enable = 1;
		memcpy(&devp->keystone_parm, &param, sizeof(param));
		start_tvin_service(devp->index, &param);
		break;
	}
	case TVIN_IOC_S_VDIN_V4L2STOP:
		if (devp->index == 0) {
			pr_info("TVIN_IOC_S_VDIN_V4L2STOP can't be used at vdin0\n");
			break;
		}
		if (copy_from_user(&sel_afbce, argp, sizeof(unsigned int)))
			return -EFAULT;

		if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
			pr_info("io-VDIN_V4L2STOP sel_afbce:%d\n", sel_afbce);

		if (devp->vd1_sts_afbce && !sel_afbce && devp->vd1_sts_mif) {
			//sub mif stop;
			//step 1: pause mif write:
			//step 2: wait last mif write end;
			//step 3: clear memory;

			//clear vfm addr:
			devp->local_var.vd1_ch1_stop_flag = true;
			vdin_sub_mif_stop(devp);
			vdin_sub_mif_mem_free(devp);
			devp->local_var.vd1_ch1_stop_flag = false;
			devp->vd1_sts_mif = false;
			if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
				pr_info("STOP sub mif\n");
			break;
		} else if (devp->vd1_sts_afbce && sel_afbce && devp->vd1_sts_mif) {
			//stop mif when mif exit, need stop mif first
			devp->local_var.vd1_ch1_stop_flag = true;
			vdin_sub_mif_stop(devp);
			vd1_need_free = true;
			if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
				pr_info("STOP sub mif fist then STOP afbce\n");
		} else {
			if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
				pr_info("stop: ? %d,%d,%d\n",
					devp->vd1_sts_afbce, sel_afbce, devp->vd1_sts_mif);
		}

		devp->parm.reserved &= ~PARAM_STATE_HISTGRAM;
		devp->flags &= (~VDIN_FLAG_FS_OPENED);
		devp->flags &= (~VDIN_FLAG_MANUAL_CONVERSION);
		stop_tvin_service(devp->index);

		/*release manual set dma-bufs*/
		if (devp->set_canvas_manual == 1) {
			for (i = 0; i < VDIN_CANVAS_MAX_CNT; i++) {
				if (vdin_set_canvas_addr[i].dma_buffer == 0)
					break;

				dma_buf_unmap_attachment(vdin_set_canvas_addr[i]
							 .dmabuf_attach,
							 vdin_set_canvas_addr[i]
							 .sg_table,
							 DMA_BIDIRECTIONAL);
				dma_buf_detach(vdin_set_canvas_addr[i].dma_buffer,
					       vdin_set_canvas_addr[i]
					       .dmabuf_attach);
				dma_buf_put(vdin_set_canvas_addr[i].dma_buffer);
			}
			memset(vdin_set_canvas_addr, 0,
			       sizeof(struct vdin_set_canvas_addr_s) *
			       VDIN_CANVAS_MAX_CNT);
			memset(devp->keystone_entry, 0,
			       sizeof(struct vf_entry *) * VDIN_CANVAS_MAX_CNT);
			devp->set_canvas_manual = 0;
			devp->hv_reverse_en = 0;
			memset(&devp->keystone_parm, 0, sizeof(devp->keystone_parm));
		}
		if (vd1_need_free) {
			vdin_sub_mif_mem_free(devp);
			devp->local_var.vd1_ch1_stop_flag = false;
		}
		devp->vd1_sts_mif = false;
		devp->vd1_sts_afbce = false;
		devp->vd1_afbce_pause = 0;
		devp->vd1_afbce_pause_io = 0;
		memset(&devp->vd1_para_io, 0, sizeof(devp->vd1_para_io));
		devp->vd1_para_s_update = 0;
		devp->afbce_flag = 0x0; //disable afbce
		break;
	case TVIN_IOC_G_VDIN_MEM_SIZE:
		mutex_lock(&devp->fe_lock);
		if ((devp->parm.info.status != TVIN_SIG_STATUS_STABLE ||
		     devp->parm.info.fmt == TVIN_SIG_FMT_NULL) ||
		     devp->hw_core == VDIN_HW_CORE_LITE ||
		     devp->parm.port == TVIN_PORT_MIPI) {
			pr_err("TVIN_IOC_G_VDIN_MEM_SIZE: port %s fmt:%s, vdin(%d) error\n",
			       tvin_port_str(devp->parm.port),
			       tvin_sig_fmt_str(devp->parm.info.fmt), devp->index);
			pr_err("	status: %s\n",
			       tvin_sig_status_str(devp->parm.info.status));
			ret = -EPERM;
		} else {
			devp->get_vdin_mem_size_flag = 1;
			vdin_need_mem_size = get_vdin_req_mem(devp) / 1024;
		}

		if (copy_to_user(argp, &vdin_need_mem_size,
				      sizeof(unsigned int))) {
			pr_info("vdin_need_mem_size copy fail\n");
			ret = -EFAULT;
		}
		mutex_unlock(&devp->fe_lock);
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_S_VDIN_MEM_SIZE(%d)KB\n", vdin_need_mem_size);
		break;
	case TVIN_IOC_S_CANVAS_ADDR:
		if (devp->index == 0) {
			pr_info("TVIN_IOC_S_CANVAS_ADDR vdin0\n");
			break;
		}
		mutex_lock(&devp->fe_lock);
		if (copy_from_user(&vdin_set_canvas, argp, sizeof(struct vdin_set_canvas_s))) {
			mutex_unlock(&devp->fe_lock);
			return -EFAULT;
		}

		if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
			pr_info("io-CANVAS_ADDR:%d-%d %d\n", vdin_set_canvas.sel_afbce,
			devp->vd1_sts_afbce, devp->vd1_sts_mif);

		if ((!devp->vd1_sts_afbce && !devp->vd1_sts_mif)) {
			// main mem:
			p_cvs = &vdin_set_canvas_addr[0];
			set_main = true;
		} else {
			// sub mem:
			p_cvs = &vdin_set_canvas_addr_sub[0];
			set_main = false;
		}
		memset(p_cvs, 0,
			sizeof(struct vdin_set_canvas_addr_s) * VDIN_CANVAS_MAX_CNT);
		if (set_main) {
			memset(devp->keystone_entry, 0,
				sizeof(struct vf_entry *) * VDIN_CANVAS_MAX_CNT);
		}

		for (i = 0; i < VDIN_CANVAS_MAX_CNT; i++) {
			/*when fd means, the canvas list reaches end*/
			if (vdin_set_canvas.fd[i] < 0)
				break;

			if (vdin_set_canvas.index[i] >= VDIN_CANVAS_MAX_CNT) {
				pr_err("vdin buf idx range (0 ~ %d), current idx is too big.\n ",
				       VDIN_CANVAS_MAX_CNT - 1);
				continue;
			}

			idx = vdin_set_canvas.index[i];
			if (idx < VDIN_CANVAS_MAX_CNT) {
				p_cvs[idx].fd = vdin_set_canvas.fd[i];
				p_cvs[idx].dma_buffer =
					dma_buf_get(vdin_set_canvas.fd[i]);
				if (dmabuf_is_uvm(p_cvs[idx].dma_buffer)) {
					heap = dma_heap_find(CODECMM_HEAP_NAME);
					if (!heap) {
						dma_buf_put(p_cvs[idx].dma_buffer);
						pr_err("heap-%d is NULL\n", idx);
						break;
					}
					p_cvs[idx].dmabuf_attach =
						dma_buf_attach(p_cvs[idx].dma_buffer,
						dma_heap_get_dev(heap));
				} else {
					p_cvs[idx].dmabuf_attach =
					dma_buf_attach(p_cvs[idx].dma_buffer, devp->dev);
				}

				p_cvs[idx].sg_table =
				dma_buf_map_attachment(p_cvs[idx].dmabuf_attach,
					DMA_BIDIRECTIONAL);

				page =
				sg_page(p_cvs[idx].sg_table->sgl);
				p_cvs[idx].paddr =
					PFN_PHYS(page_to_pfn(page));
				p_cvs[idx].size =
					p_cvs[idx].dma_buffer->size;
				if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
					pr_info("vdin%d CVS_ADDR[%d] addr=0x%lx len=0x%x fd=%d\n",
						devp->index, i,
						p_cvs[idx].paddr,
						p_cvs[idx].size, p_cvs[idx].fd);
			} else {
				pr_info("VDIN err canvas idx:%d\n", idx);
			}
#ifdef CONFIG_AMLOGIC_ENABLE_MEDIA_FILE
			__close_fd(current->files, vdinsetcanvas.fd[i]);
#endif
		}
		if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
			pr_info("set_main=%d,sts_main:%d,%d\n",
				set_main,
				devp->vd1_sts_afbce,
				devp->vd1_sts_mif);
		if (set_main) {
			devp->set_canvas_manual = 1;
			devp->hv_reverse_en = 1;
		} else {
			if (devp->vd1_sts_afbce)
				vdin_sub_mif_vf(devp);
		}
		mutex_unlock(&devp->fe_lock);
		break;
	case TVIN_IOC_S_VDIN1_AFBCE_PAUSE:
		if (devp->index == 0) {
			pr_info("AFBCE_PAUSE can't be used at vdin0\n");
			break;
		}
		if (copy_from_user(&sel_afbce, argp, sizeof(unsigned int)))
			return -EFAULT;

		if (devp->vd1_sts_afbce)
			devp->vd1_afbce_pause_io = sel_afbce;

		if (devp->debug.vdin_dbg_en & VDIN_DBG_VDIN1_DUAL_DISPLAY)
			pr_info("io-AFBCE_PAUSE: sw = %d %d\n",
				sel_afbce, devp->vd1_afbce_pause_io);
		break;
	case TVIN_IOC_S_CANVAS_RECOVERY:	// keystone
		if (devp->index == 0) {
			pr_info("TVIN_IOC_S_CANVAS_RECOVERY can't be used at vdin0\n");
			break;
		}

		if (copy_from_user(&recovery_idx, argp, sizeof(unsigned int))) {
			pr_info("TVIN_IOC_S_CANVAS_RECOVERY copy fail\n");
			return -EFAULT;
		}

		if (recovery_idx < VDIN_CANVAS_MAX_CNT &&
		    devp->keystone_entry[recovery_idx]) {
			receiver_vf_put(&devp->keystone_entry[recovery_idx]->vf,
					devp->vfp);
			devp->keystone_entry[recovery_idx] = NULL;
		} else {
			pr_err("[vdin.%d] idx %d RECOVERY error\n",
			       devp->index, recovery_idx);
		}
		break;
	case TVIN_IOC_S_PC_MODE:
		if (copy_from_user(&tmp, argp, sizeof(unsigned int))) {
			ret = -EFAULT;
			break;
		}

		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_S_PC_MODE(%d->%d) flags:%#x chg:%d\n",
				vdin_pc_mode, tmp, devp->flags,
				devp->debug.bypass_pc_mode);

		if (devp->debug.bypass_pc_mode)
			break;

		mutex_lock(&devp->fe_lock);
		if (vdin_pc_mode != tmp) {
			vdin_pc_mode = tmp;
			vdin_set_pc_mode(devp);
		}
		mutex_unlock(&devp->fe_lock);
		break;
	case TVIN_IOC_S_FRAME_WR_EN:
		if (copy_from_user(&devp->vframe_wr_en, argp,
				   sizeof(unsigned int))) {
			ret = -EFAULT;
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("%s wr vframe en: %d\n", __func__,
				devp->vframe_wr_en);
		break;
	case TVIN_IOC_G_INPUT_TIMING: {
	/* when signal is stable, tvserver can get timing info*/
		struct tvin_format_s info;
		enum tvin_sig_fmt_e fmt = devp->parm.info.fmt;

		mutex_lock(&devp->fe_lock);
		if (tvin_get_sm_status(devp->index) == TVIN_SM_STATUS_STABLE) {
			devp->fmt_info_p =
				(struct tvin_format_s *)tvin_get_fmt_info(fmt);
			if (!devp->fmt_info_p) {
				pr_err("vdin%d get timing error fmt is null\n",
				       devp->index);
				mutex_unlock(&devp->fe_lock);
				break;
			}
			memcpy(&info, devp->fmt_info_p,
			       sizeof(struct tvin_format_s));
			if (copy_to_user(argp, &info,
					 sizeof(struct tvin_format_s)))
				ret = -EFAULT;
		} else {
			pr_info("vdin%d G_INPUT_TIMING err, not stable\n",
				devp->index);
		}
		mutex_unlock(&devp->fe_lock);
		break;
	}
	case TVIN_IOC_G_EVENT_INFO:
		if (!(devp->flags & VDIN_FLAG_DEC_OPENED)) {
			ret = -EPERM;
			pr_info("vdin get event fail, DEC_OPENED\n");
			break;
		}
		if (copy_to_user(argp, &devp->pre_event_info,
				 sizeof(struct vdin_event_info)))
			ret = -EFAULT;

		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d TVIN_IOC_G_EVENT_INFO 0x%x\n",
				devp->index,
				devp->pre_event_info.event_sts);
		/*clear event info*/
		/*devp->pre_event_info.event_sts = 0;*/
		break;
	case TVIN_IOC_G_VDIN_STATUS:
		mutex_lock(&devp->fe_lock);
		if (copy_to_user(argp, &devp->flags, sizeof(unsigned int))) {
			mutex_unlock(&devp->fe_lock);
			ret = -EFAULT;
			pr_info("TVIN_IOC_G_VDIN_STATUS err\n\n");
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_G_VDIN_STATUS(%#x)\n", devp->flags);
		mutex_unlock(&devp->fe_lock);
		break;
	case TVIN_IOC_S_GAME_FRC_ON_OFF:
		if (copy_from_user(&tmp, argp, sizeof(unsigned int))) {
			ret = -EFAULT;
			break;
		}
		if (devp->debug.vdin_dbg_en)
			pr_info("TVIN_IOC_S_GAME_FRC_ON_OFF(cur:%d->%d)\n",
				devp->vdin_game_frc, tmp);
		if (devp->vdin_game_frc_config != tmp)
			game_frc_set_lcd_mute(devp); //mute
		devp->vdin_game_frc_config = tmp;
		if (devp->debug.bypass_game_frc || (tmp && !devp->game_mode && !game_mode_cfg) ||
		    (tmp && vdin_is_dolby_signal_in(devp)))
			break;
		if (devp->vdin_game_frc != tmp) {
			vdin_set_game_frc_on_off(devp, tmp);
			if (devp->debug.vdin_dbg_en)
				pr_info("(update_game_frc:%d,%d), game_frc_config:%d\n",
					devp->vdin_game_frc, tmp, devp->vdin_game_frc_config);
		}
		break;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	case TVIN_IOC_DUMP_BUF:
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED))
			return -EFAULT;
		if (copy_from_user(&dump_arg, (void __user *)arg, sizeof(dump_arg))) {
			mutex_unlock(&devp->fe_lock);
			return -EFAULT;
		}

		user_buf = (void __user *)(uintptr_t)dump_arg.user_buf;
		if (!access_ok(user_buf, dump_arg.written_bytes)) {
			mutex_unlock(&devp->fe_lock);
			return -EFAULT;
		}
		if (vdin_is_convert_to_nv21(devp->format_convert))
			kernel_buf = vmalloc(devp->canvas_h * devp->canvas_w * 3 / 2);
		else
			kernel_buf = vmalloc(devp->canvas_h * devp->canvas_w);
		if (!kernel_buf) {
			mutex_unlock(&devp->fe_lock);
			return -ENOMEM;
		}
		ret = vdin_dump_one_buf_mem_user(kernel_buf, devp, dump_arg.buf_num);

		if (ret < 0) {
			vfree(kernel_buf);
			mutex_unlock(&devp->fe_lock);
			return -EFAULT;
		}

		written_bytes = (size_t)ret;
		if (written_bytes > 0) {
			if (copy_to_user(user_buf, kernel_buf, written_bytes)) {
				vfree(kernel_buf);
				mutex_unlock(&devp->fe_lock);
				return -EFAULT;
			}
		}
		dump_arg.written_bytes = written_bytes;
		if (copy_to_user((void __user *)arg, &dump_arg, sizeof(dump_arg))) {
			vfree(kernel_buf);
			mutex_unlock(&devp->fe_lock);
			return -EFAULT;
		}
		vfree(kernel_buf);
		mutex_unlock(&devp->fe_lock);
		break;

	case TVIN_IOC_DUMP_AFBC_BUF:
		if (!(devp->flags & VDIN_FLAG_DEC_STARTED))
			return -EFAULT;
		mutex_lock(&devp->fe_lock);
		if (copy_from_user(&dump_afbc_arg, (void __user *)arg, sizeof(dump_afbc_arg))) {
			ret = -EFAULT;
			goto exit_unlock;
		}
		user_head_ptr = (void __user *)(uintptr_t)dump_afbc_arg.user_head_buf;
		user_table_ptr = (void __user *)(uintptr_t)dump_afbc_arg.user_table_buf;
		user_body_ptr = (void __user *)(uintptr_t)dump_afbc_arg.user_body_buf;
		if (!access_ok(user_head_ptr, devp->afbce_info->frame_head_size) ||
			!access_ok(user_table_ptr, devp->afbce_info->frame_table_size) ||
			!access_ok(user_body_ptr, devp->afbce_info->frame_body_size * 2)) {
			ret = -EFAULT;
			goto exit_unlock;
		}
		head_buf = vmalloc(devp->afbce_info->frame_head_size);
		table_buf = vmalloc(devp->afbce_info->frame_table_size);
		body_buf = vmalloc(devp->afbce_info->frame_body_size * 2);
		if (!head_buf || !table_buf || !body_buf) {
			pr_err("%s: Buffer allocation failed\n", __func__);
			ret = -ENOMEM;
			goto exit_free;
		}
		dump_afbc_arg.user_head_buf_size = devp->afbce_info->frame_head_size;
		dump_afbc_arg.user_table_buf_size = devp->afbce_info->frame_table_size;
		dump_afbc_arg.user_body_buf_size = devp->afbce_info->frame_body_size;
		vdin_dump_one_afbce_mem_user(head_buf, table_buf, body_buf, devp,
			dump_afbc_arg.buf_num);
		if (copy_to_user(user_head_ptr, head_buf,
			dump_afbc_arg.user_head_buf_size) ||
			copy_to_user(user_table_ptr, table_buf,
			dump_afbc_arg.user_table_buf_size) ||
			copy_to_user(user_body_ptr, body_buf,
			dump_afbc_arg.user_body_buf_size)) {
			pr_err("%s: Copy to user failed\n", __func__);
			ret = -EFAULT;
			goto exit_free;
		}
		if (copy_to_user((void __user *)arg, &dump_afbc_arg, sizeof(dump_afbc_arg))) {
			pr_err("%s: Final copy failed\n", __func__);
			ret = -EFAULT;
			goto exit_free;
		}
exit_free:
		vfree(head_buf);
		vfree(table_buf);
		vfree(body_buf);
exit_unlock:
		mutex_unlock(&devp->fe_lock);
		break;
#endif
	default:
		ret = -ENOIOCTLCMD;
	/* pr_info("%s %d is not supported command\n", __func__, cmd); */
		break;
	}
	return ret;
}

#ifdef CONFIG_COMPAT
static long vdin_compat_ioctl(struct file *file, unsigned int cmd,
			      unsigned long arg)
{
	long ret;

	arg = (unsigned long)compat_ptr(arg);
	ret = vdin_ioctl(file, cmd, arg);
	return ret;
}
#endif

/*based on parameters:
 *	mem_start, mem_size
 *	vm_pgoff, vm_page_prot
 */
static int vdin_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct vdin_dev_s *devp;
	unsigned long start, len, off;
	unsigned long pfn, size;

	if (!file->private_data)
		return -EINVAL;

	devp = file->private_data;

	if (vma->vm_pgoff > (~0UL >> PAGE_SHIFT))
		return -EINVAL;

	start = devp->mem_start & PAGE_MASK;
	len = PAGE_ALIGN((start & ~PAGE_MASK) + devp->mem_size);

	off = vma->vm_pgoff << PAGE_SHIFT;

	if ((vma->vm_end - vma->vm_start + off) > len)
		return -EINVAL;

	off += start;
	vma->vm_pgoff = off >> PAGE_SHIFT;

	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	vm_flags_set(vma, VM_IO | VM_DONTEXPAND | VM_DONTDUMP);

	size = vma->vm_end - vma->vm_start;
	pfn  = off >> PAGE_SHIFT;

	if (io_remap_pfn_range(vma, vma->vm_start, pfn, size,
			       vma->vm_page_prot))
		return -EAGAIN;

	return 0;
}

static unsigned int vdin_poll(struct file *file, poll_table *wait)
{
	struct vdin_dev_s *devp;
	unsigned int mask = 0;

	if (!file->private_data)
		return -EINVAL;

	devp = file->private_data;

	if ((devp->flags & VDIN_FLAG_FS_OPENED) == 0 &&
	    devp->set_canvas_manual != 1)
		return mask;

	if (devp->set_canvas_manual == 1) {
		if (check_vdin_read_list(devp)) {
			mask = (POLLIN | POLLRDNORM);
			return mask;
		}

		poll_wait(file, &vframe_waitq, wait);

		if (devp->keystone_vframe_ready == 1)
			mask = (POLLIN | POLLRDNORM);
	} else {
		poll_wait(file, &devp->queue, wait);
		mask = (POLLIN | POLLRDNORM);
	}

	return mask;
}

static ssize_t vdin_read(struct file *file, char __user *buf,
			 size_t count, loff_t *ppos)
{
	struct vdin_vf_info vf_info;
	long ret;
	struct vf_entry *vfe;
	struct vdin_dev_s *devp;

	if (!file->private_data)
		return -EINVAL;

	devp = file->private_data;

	/* currently only for keystone get buf use */
	if (devp->set_canvas_manual == 0)
		return 0;

	vfe = receiver_vf_peek(devp->vfp);
	if (!vfe)
		return 0;

	vfe = receiver_vf_get(devp->vfp);
	if (!vfe)
		return 0;

	/*index = report_canvas_index;*/
	vf_info.index = vfe->vf.index;
	vf_info.crc = vfe->vf.crc;
	if (devp->debug.vdin_isr_monitor & VDIN_ISR_MONITOR_BUFFER)
		pr_info("%s:ch[%d] idx[%d] %d, head:0x%lx canvas:0x%lx mif_v:%d afbce_v:%d\n",
			"vf__rd",
			devp->index, vfe->vf.index, vf_info.index,
			vfe->vf.compHeadAddr,
			vfe->vf.canvas0_config[0].phy_addr,
			vfe->mif_frame_valid, vfe->afbce_frame_valid);
	/* vdin get frame time */
	vf_info.ready_clock[0] = vfe->vf.ready_clock[0];

	/* vdin put frame time */
	vf_info.ready_clock[1] = vfe->vf.ready_clock[1];

	/* receiver get frame time */
	vf_info.ready_clock[2] = sched_clock();
	vf_info.vdin1_mif_secure_flag = vfe->mif_secure;
	vf_info.mif_frame_valid = vfe->mif_frame_valid;
	vf_info.afbce_frame_valid = vfe->afbce_frame_valid;
	vf_info.vdin_hdcp_flag = vfe->hdcp_sts;
	devp->keystone_entry[vf_info.index] = vfe;
	ret = copy_to_user(buf, (void *)(&vf_info),
			   sizeof(struct vdin_vf_info));
	if (ret) {
		pr_info("vdin_read copy_to_user error\n");
		return -1;
	}

	devp->keystone_vframe_ready = 0;

	return sizeof(struct vdin_vf_info);
}

static const struct file_operations vdin_fops = {
	.owner = THIS_MODULE,
	.open = vdin_open,
	.read = vdin_read,
	.release = vdin_release,
	.unlocked_ioctl = vdin_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = vdin_compat_ioctl,
#endif
	.mmap = vdin_mmap,
	.poll = vdin_poll,
};

static int vdin_add_cdev(struct cdev *cdevp,
			 const struct file_operations *fops,
			 int minor)
{
	int ret;
	dev_t devno = MKDEV(MAJOR(vdin_devno), minor);

	cdev_init(cdevp, fops);
	cdevp->owner = THIS_MODULE;
	ret = cdev_add(cdevp, devno, 1);
	if (ret)
		pr_err("%s: failed!!!\n", __func__);
	return ret;
}

static struct device *vdin_create_device(struct device *parent, int minor)
{
	dev_t devno = MKDEV(MAJOR(vdin_devno), minor);

	return device_create(vdin_class, parent, devno, NULL, "%s%d",
			VDIN_DEV_NAME, minor);
}

static void vdin_delete_device(int minor)
{
	dev_t devno = MKDEV(MAJOR(vdin_devno), minor);

	device_destroy(vdin_class, devno);
}

/* T3X:vdin0/vdin1 for video input,vdin2 for screen cap/screen recording/keystone
 * before T3X:vdin0 for video input,vdin1 for screen cap/screen recording/keystone
 */
struct vdin_dev_s *vdin_get_dev(unsigned int index)
{
	return vdin_devp[(index % VDIN_MAX_DEVS)];
}

void vdin_vpu_dev_register(struct vdin_dev_s *devp)
{
	if (vpu_dev_register_flag == 0) {
		vpu_dev_clk_gate = vpu_dev_register(VPU_VPU_CLKB, VDIN_DEV_NAME);
		vpu_dev_mem_pd_vdin0 = vpu_dev_register(VPU_VIU_VDIN0, VDIN_DEV_NAME);
		vpu_dev_mem_pd_vdin1 = vpu_dev_register(VPU_VIU_VDIN1, VDIN_DEV_NAME);
		vpu_dev_mem_pd_afbce = vpu_dev_register(VPU_AFBCE, VDIN_DEV_NAME);
		vpu_dev_register_flag = 1;
	}
}

void vdin_vpu_clk_gate_on_off(struct vdin_dev_s *devp, unsigned int on)
{
	if (on)
		vpu_dev_clk_gate_on(vpu_dev_clk_gate);
	else
		vpu_dev_clk_gate_off(vpu_dev_clk_gate);
}

void vdin_vpu_clk_mem_pd(struct vdin_dev_s *devp, unsigned int on)
{
	u32 offset = devp->addr_offset;

	if (on) {
		if (offset)
			vpu_dev_mem_power_on(vpu_dev_mem_pd_vdin1);
		else
			vpu_dev_mem_power_on(vpu_dev_mem_pd_vdin0);
	} else {
		if (offset)
			vpu_dev_mem_power_down(vpu_dev_mem_pd_vdin1);
		else
			vpu_dev_mem_power_down(vpu_dev_mem_pd_vdin0);
	}
}

void vdin_afbce_vpu_clk_mem_pd(struct vdin_dev_s *devp,
			       unsigned int on)
{
	if (on)
		vpu_dev_mem_power_on(vpu_dev_mem_pd_afbce);
	else
		vpu_dev_mem_power_down(vpu_dev_mem_pd_afbce);
}

static ssize_t vdin_param_show(struct device *dev,
			       struct device_attribute *attr,
			       char *buf)
{
	int len = 0;
	struct vdin_dev_s *devp;

	devp = dev_get_drvdata(dev);

	len += sprintf(buf + len, "422wmif_en = %d\n",
		       vdin_cfg_444_to_422_wmif_en);
	len += sprintf(buf + len, "vdin_dbg_en = %d\n",
		       devp->debug.vdin_dbg_en);

	return len;
}

static ssize_t vdin_param_store(struct device *dev,
				struct device_attribute *attr,
				const char *bu, size_t count)
{
	const char *delim = " ";
	char *token;
	char *cur = (char *)bu;
	u32 val = 0;
	struct vdin_dev_s *devp;

	devp = dev_get_drvdata(dev);

	token = strsep(&cur, delim);
	if (token && strncmp(token, "422wmif_en", 10) == 0) {
		/*get the next param*/
		token = strsep(&cur, delim);
		/*string to int*/
		if (!token || kstrtouint(token, 16, &val) < 0)
			return count;
		vdin_cfg_444_to_422_wmif_en = val;
	} else if (token && strncmp(token, "vdin_dbg_en", 11) == 0) {
		token = strsep(&cur, delim);
		if (!token || kstrtouint(token, 16, &val) < 0)
			return count;
		devp->debug.vdin_dbg_en = val;
	} else {
		pr_info("----cmd list----\n");
		pr_info("422wmif_en 0/1\n");
		pr_info("dv_de_scramble 0/1\n");
		pr_info("vdin_dbg_en 0/1\n");
	}

	return count;
}
static DEVICE_ATTR_RW(vdin_param);

int vdin_create_dev_class_files(struct device *dev)
{
	int ret = 0;

	ret = device_create_file(dev, &dev_attr_vdin_param);
	if (ret < 0) {
		ret = -1;
		goto error;
	}

	ret = vdin_create_debug_files(dev);
	if (ret < 0) {
		ret = -2;
		goto error;
	}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	ret = vdin_v4l2_create_device_files(dev);
	if (ret < 0) {
		ret = -3;
		goto error;
	}
#endif
	return ret;
error:
	pr_err("vdin create dev error:%d", ret);
	return ret;
}

void vdin_rm_dev_class_files(struct device *dev)
{
	device_remove_file(dev, &dev_attr_vdin_param);

	vdin_remove_debug_files(dev);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_v4l2_remove_device_files(dev);
#endif
}

static int vdin_dec_support(struct tvin_frontend_s *fe, enum tvin_port_e port)
{
	/*pr_info("%s\n", __func__);*/
	if (IS_HDMI_SRC(port))
		return 0;
	else
		return -1;
}

static int vdin_dec_open(struct tvin_frontend_s *fe, enum tvin_port_e main_port,
	enum tvin_port_type_e port_type)
{
	/*pr_info("%s\n", __func__);*/

	return 0;
}

static void vdin_dec_start(struct tvin_frontend_s *fe, enum tvin_sig_fmt_e fmt,
	enum tvin_port_type_e port_type)
{
	/*pr_info("%s\n", __func__);*/
}

static void vdin_dec_stop(struct tvin_frontend_s *fe, enum tvin_port_e port,
	enum tvin_port_type_e port_type)
{
	/*pr_info("%s\n", __func__);*/
}

static void vdin_dec_close(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type)
{
	/*pr_info("%s\n", __func__);*/
}

static int vdin_dec_isr(struct tvin_frontend_s *fe, unsigned int hcnt64,
	enum tvin_port_type_e port_type)
{
	/*pr_info("%s\n", __func__);*/
	return 0;
}

static bool vdin_set_sig_property(struct tvin_frontend_s *fe)
{
	struct vdin_dev_s *devp = container_of(fe, struct vdin_dev_s,
						vdin_frontend);
	struct tvin_state_machine_ops_s *sm_ops;

	if (!(devp->flags & VDIN_FLAG_ISR_EN) && devp->dts_config.vdin_get_prop_in_vs_en)
		return 1;

	if (!IS_HDMI_SRC(devp->parm.port))
		return 1;

	if (devp->frontend) {
		sm_ops = devp->frontend->sm_ops;
		if (sm_ops && sm_ops->get_sig_property &&
		    devp->vdin_get_prop_in_fe_en) {
			sm_ops->get_sig_property(devp->frontend, &devp->prop, devp->port_type);
			devp->dv.dv_flag = devp->prop.dolby_vision;
			devp->dv.low_latency = devp->prop.low_latency;
			devp->pre_prop.latency.allm_mode =
				devp->prop.latency.allm_mode;
			devp->prop.cnt++;
			if (devp->debug.vdin_isr_monitor)
				pr_info("%s dv:%d LL:%d hdr:%d allm:%d signal_type:0x%x\n",
					__func__, devp->dv.dv_flag,
					devp->dv.low_latency,
					devp->prop.vdin_hdr_flag,
					devp->prop.latency.allm_mode,
					devp->parm.info.signal_type);
		}
	}

	return 0;
}

int vdin_get_irq_from_dts(struct platform_device *pdev,
					struct vdin_dev_s *devp)
{
	struct resource *res;
	int ret;

	/* vdin vsync interrupt, first id is vsync int */
	devp->irq = of_irq_get_byname(pdev->dev.of_node, "vsync_int");
	if (devp->irq <= 0) {
		/* get irq from resource */
		res = platform_get_resource(pdev, IORESOURCE_IRQ, 0);
		if (!res) {
			pr_err("%s: can't get irq resource\n", __func__);
			ret = -ENXIO;
			return ret;
		}
		devp->irq = res->start;
	}

	snprintf(devp->irq_name, sizeof(devp->irq_name),
		 "vdin%d-irq", devp->index);

	/* get vpu crash irq number */
	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		devp->vpu_crash_irq =
			of_irq_get_byname(pdev->dev.of_node, "vpu_crash_int");
		snprintf(devp->vpu_crash_irq_name,
			 sizeof(devp->vpu_crash_irq_name),
			 "vpu_crash_int");
	}

	/*
	 *if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2) && devp->index == 0) {
	 *	res = platform_get_resource(pdev, IORESOURCE_IRQ, 1);
	 *	if (!res) {
	 *		pr_err("%s: can't get crash irq resource\n", __func__);
	 *		devp->vpu_crash_irq = 0;
	 *	} else {
	 *		devp->vpu_crash_irq = res->start;
	 *		snprintf(devp->vpu_crash_irq_name,
	 *			 sizeof(devp->vpu_crash_irq_name),
	 *			 "vpu-crash-irq");
	 *	}
	 *}
	 */

	/*get vdin write down irq number*/
	devp->wr_done_irq = of_irq_get_byname(pdev->dev.of_node, "write_done_int");
	if (devp->wr_done_irq <= 0) {
		/* get irq from resource */
		res = platform_get_resource(pdev, IORESOURCE_IRQ, 1);
		if (res)
			devp->wr_done_irq = res->start;
	}
	snprintf(devp->wr_done_irq_name,
		 sizeof(devp->wr_done_irq_name),
		 "vdin%d_wr_done", devp->index);

	/* only for t7 dv vdin2 meta write done irq*/
	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		devp->vdin2_meta_wr_done_irq =
			of_irq_get_byname(pdev->dev.of_node,
				       "mif2_meta_wr_done_int");
		snprintf(devp->vdin2_meta_wr_done_irq_name,
			 sizeof(devp->vdin2_meta_wr_done_irq_name),
			 "meta_wr_done_int");
	}
	pr_info("%s %s=%d,%s=%d,%s=%d,%s=%d\n", __func__,
		devp->irq_name, devp->irq,
		devp->vpu_crash_irq_name, devp->vpu_crash_irq,
		devp->wr_done_irq_name, devp->wr_done_irq,
		devp->vdin2_meta_wr_done_irq_name, devp->vdin2_meta_wr_done_irq);

	ret = of_property_read_u32(pdev->dev.of_node,
				   "rdma-irq", &devp->rdma_irq);
	if (ret) {
		pr_err("don't find match rdma irq, disable rdma\n");
		devp->rdma_irq = 0;
	}

	return 0;
}

static struct tvin_decoder_ops_s vdin_dec_ops = {
	.support            = vdin_dec_support,
	.open               = vdin_dec_open,
	.start              = vdin_dec_start,
	.stop               = vdin_dec_stop,
	.close              = vdin_dec_close,
	.decode_isr         = vdin_dec_isr,
};

static struct tvin_state_machine_ops_s vdin_sm_ops = {
	.vdin_set_property = vdin_set_sig_property,
};

static const struct match_data_s vdin_dt_xxx = {
	.name = "vdin",
	.hw_ver = VDIN_HW_ORG,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0xf00,	.vdin1_line_buff_size = 0xf00,
};

const struct match_data_s vdin_dt_g12a = {
	.name = "vdin",
	.hw_ver = VDIN_HW_ORG,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,		.vdin1_set_hdr = false,
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
const struct match_data_s vdin_dt_tl1 = {
	.name = "vdin",
	.hw_ver = VDIN_HW_ORG,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0xf00,	.vdin1_line_buff_size = 0xf00,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = false,
};
#endif

const struct match_data_s vdin_dt_g12b = {
	.name = "vdin",
	.hw_ver = VDIN_HW_ORG,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
};

const struct match_data_s vdin_dt_sm1 = {
	.name = "vdin",
	.hw_ver = VDIN_HW_ORG,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,		.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_tm2 = {
	.name = "vdin-tm2",
	.hw_ver = VDIN_HW_TM2,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/	.ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0xf00,	.vdin1_line_buff_size = 0xf00,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_tm2_ver_b = {
	.name = "vdin-tm2verb",
	.hw_ver = VDIN_HW_TM2_B,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/	.ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0xf00,	.vdin1_line_buff_size = 0xf00,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_sc2 = {
	.name = "vdin-sc2",
	.hw_ver = VDIN_HW_SC2,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/	.ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,		.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_t5 = {
	.name = "vdin-t5",
	.hw_ver = VDIN_HW_T5,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/	.ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0xf00,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_t5d = {
	.name = "vdin-t5d",
	.hw_ver = VDIN_HW_T5D,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/	.ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_2K_SIZE,	.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_t7 = {
	.name = "vdin-t7",
	.hw_ver = VDIN_HW_T7,
	.vdin0_en = 1,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/	.ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_s4 = {
	.name = "vdin-s4",
	.hw_ver = VDIN_HW_S4,
	.vdin0_en = 0,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,		.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_t3 = {
	.name = "vdin-t3",
	.hw_ver = VDIN_HW_T3,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x1000,  .vdin1_line_buff_size = 0x1000,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = false,
};
#endif

static const struct match_data_s vdin_dt_s4d = {
	.name = "vdin-s4d",
	.hw_ver = VDIN_HW_S4D,
	.vdin0_en = 0,			.vdin1_en = 1,
	.de_tunnel_tunnel = 0,		.ipt444_to_422_12bit = 0,
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,		.vdin1_set_hdr = true,
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static const struct match_data_s vdin_dt_t5w = {
	.name = "vdin-t5w",
	.hw_ver = VDIN_HW_T5W,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x1000,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_s5 = {
	.name = "vdin-s5",
	.hw_ver = VDIN_HW_S5,
	.vdin0_en = 0,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0,      .vdin1_line_buff_size = 0x1000,
	.vdin0_max_w_h = 0,		.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_t5m = {
	.name = "vdin-t5m",
	.hw_ver = VDIN_HW_T5M,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 1, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x1000,  .vdin1_line_buff_size = 0x780,
					.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_t3x = {
	.name = "vdin-t3x",
	.hw_ver = VDIN_HW_T3X,
	.vdin0_en = 1, .vdin1_en = 1,   .vdin2_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x800, .vdin1_line_buff_size = 0x800,
	.vdin2_line_buff_size = 0x800,
	.vdin0_set_hdr = false, .vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_txhd2 = {
	.name = "vdin-txhd2",
	.hw_ver = VDIN_HW_TXHD2,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_2K_SIZE,	.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_s7 = {
	.name = "vdin-s7",
	.hw_ver = VDIN_HW_S7,
	.vdin0_en = 0,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,	.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_s7d = {
	.name = "vdin-s7d",
	.hw_ver = VDIN_HW_S7D,
	.vdin0_en = 0,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = 0,	.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_s6 = {
	.name = "vdin-s6",
	.hw_ver = VDIN_HW_S6,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0xf00,	.vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = true,
};

static const struct match_data_s vdin_dt_t6d = {
	.name = "vdin-t6d",
	.hw_ver = VDIN_HW_T6D,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 0, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 0x780,  .vdin1_line_buff_size = 0x780,
	.vdin0_max_w_h = VDIN_2K_SIZE,	.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_t6w = {
	.name = "vdin-t6w",
	.hw_ver = VDIN_HW_T6W,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 1, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 4096,   .vdin1_line_buff_size = 4096,
					.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_t6x = {
	.name = "vdin-t6x",
	.hw_ver = VDIN_HW_T6X,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 1, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 4096,   .vdin1_line_buff_size = 4096,
					.vdin1_set_hdr = false,
};

static const struct match_data_s vdin_dt_a9 = {
	.name = "vdin-a9",
	.hw_ver = VDIN_HW_A9,
	.vdin0_en = 1,                  .vdin1_en = 1,
	.de_tunnel_tunnel = 1, /*0,1*/  .ipt444_to_422_12bit = 0, /*0,1*/
	.vdin0_line_buff_size = 4096,   .vdin1_line_buff_size = 4096,
	.vdin0_max_w_h = VDIN_4K_SIZE,	.vdin1_set_hdr = true,
};

#endif

static const struct of_device_id vdin_dt_match[] = {
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	{
		.compatible = "amlogic, vdin",
		.data = &vdin_dt_xxx,
	},
	{
		.compatible = "amlogic, vdin-g12a",
		.data = &vdin_dt_g12a,
	},
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	{
		.compatible = "amlogic, vdin-tl1",
		.data = &vdin_dt_tl1,
	},
#endif
	{
		.compatible = "amlogic, vdin-g12b",
		.data = &vdin_dt_g12b,
	},
	{
		.compatible = "amlogic, vdin-sm1",
		.data = &vdin_dt_sm1,
	},
	{
		.compatible = "amlogic, vdin-tm2",
		.data = &vdin_dt_tm2,
	},
	{
		.compatible = "amlogic, vdin-tm2verb",
		.data = &vdin_dt_tm2_ver_b,
	},
	{
		.compatible = "amlogic, vdin-sc2",
		.data = &vdin_dt_sc2,
	},
	{
		.compatible = "amlogic, vdin-t5",
		.data = &vdin_dt_t5,
	},
	{
		.compatible = "amlogic, vdin-t5d",
		.data = &vdin_dt_t5d,
	},
	{
		.compatible = "amlogic, vdin-t7",
		.data = &vdin_dt_t7,
	},
	{
		.compatible = "amlogic, vdin-s4",
		.data = &vdin_dt_s4,
	},
	{
		.compatible = "amlogic, vdin-t3",
		.data = &vdin_dt_t3,
	},
#endif
	{
		.compatible = "amlogic, vdin-s4d",
		.data = &vdin_dt_s4d,
	},
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	{
		.compatible = "amlogic, vdin-t5w",
		.data = &vdin_dt_t5w,
	},
	{
		.compatible = "amlogic, vdin-s5",
		.data = &vdin_dt_s5,
	},
	{
		.compatible = "amlogic, vdin-t5m",
		.data = &vdin_dt_t5m,
	},
	{
		.compatible = "amlogic, vdin-t3x",
		.data = &vdin_dt_t3x,
	},
	{
		.compatible = "amlogic, vdin-txhd2",
		.data = &vdin_dt_txhd2,
	},
	{
		.compatible = "amlogic, vdin-s7",
		.data = &vdin_dt_s7,
	},
	{
		.compatible = "amlogic, vdin-s7d",
		.data = &vdin_dt_s7d,
	},
	{
		.compatible = "amlogic, vdin-s6",
		.data = &vdin_dt_s6,
	},
	{
		.compatible = "amlogic, vdin-t6d",
		.data = &vdin_dt_t6d,
	},
	{
		.compatible = "amlogic, vdin-t6w",
		.data = &vdin_dt_t6w,
	},
	{
		.compatible = "amlogic, vdin-t6x",
		.data = &vdin_dt_t6x,
	},
	{
		.compatible = "amlogic, vdin-a9",
		.data = &vdin_dt_a9,
	},
#endif
	/* DO NOT remove to avoid scan error of KASAN */
	{}
};

static void vdin_restart_work(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct vdin_dev_s *devp =
		container_of(dwork, struct vdin_dev_s, restart_dwork);

	if (devp->vdin_function_sel & VDIN_DISABLE_AUTO_HDCP)
		return;
	mutex_lock(&devp->fe_lock);
	devp->self_stop_start = 1;
	vdin_self_stop_dec(devp);
	vdin_self_start_dec(devp);
	devp->self_stop_start = 0;
	mutex_unlock(&devp->fe_lock);

	pr_info("vdin%d restart end\n", devp->index);
}

void vdin_re_cfg_work(struct work_struct *work)
{
	unsigned int h_size = 0, v_size = 0;
	struct delayed_work *dwork = to_delayed_work(work);
	struct vdin_dev_s *devp =
		container_of(dwork, struct vdin_dev_s, re_cfg_dwork);

	mutex_lock(&devp->fe_lock);
	if (!(devp->flags & VDIN_FLAG_DEC_STARTED)) {
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d decoder in state stopped flags=0x%x\n",
				devp->index, devp->flags);
		mutex_unlock(&devp->fe_lock);
		return;
	}
	if (vdin_is_dolby_signal_in(devp))
		h_size = devp->h_active;
	else
		h_size = devp->vpp_notify_hv_size >> 16;
	v_size = devp->vpp_notify_hv_size & 0xffff;
	if ((devp->flags & VDIN_FLAG_DEC_STARTED) &&
		((h_size == devp->h_active && v_size == devp->v_active) ||
		devp->vpp_notify_hv_size == 0)) {
		if (devp->debug.vdin_dbg_en)
			pr_info("vdin%d The same v size flags=0x%x;notify_v:%#x\n",
				devp->index, devp->flags, devp->vpp_notify_hv_size);
		mutex_unlock(&devp->fe_lock);
		return;
	}
	devp->self_stop_start = 1;
	vdin_self_stop_dec(devp);
	vdin_self_start_dec(devp);
	devp->vpp_notify_hv_size = 0;
	if (!(devp->flags & VDIN_FLAG_MANUAL_CONVERSION))
		devp->prop.scaling4h = 0;
	devp->self_stop_start = 0;
	pr_info("vpp notify need to self start_dec\n");
	mutex_unlock(&devp->fe_lock);
}

static void vdin_event_work(struct work_struct *work)
{
	struct delayed_work *dwork = to_delayed_work(work);
	struct vdin_dev_s *devp =
		container_of(dwork, struct vdin_dev_s, event_dwork);
	enum tvin_sm_status_e signal_sts;
	unsigned int ret;
	#define VDIN_UEVENT_LEN 64
	char env[VDIN_UEVENT_LEN];
	char *envp[2];

	signal_sts = tvin_get_sm_status(devp->index);

	pr_info("vdin%d event sm_sts:0x%x event:0x%x\n", devp->index,
		signal_sts, devp->event_info.event_sts);
	devp->pre_event_info.event_sts = devp->event_info.event_sts;

	//if (signal_sts > TVIN_SM_STATUS_UNSTABLE) {
	//	extcon_set_state_sync(devp->extcon_event, EXTCON_DISP_VDIN, 0);
	//	extcon_set_state_sync(devp->extcon_event, EXTCON_DISP_VDIN, 1);
	//} else {
	//	extcon_set_state_sync(devp->extcon_event, EXTCON_DISP_VDIN, 1);
	//	extcon_set_state_sync(devp->extcon_event, EXTCON_DISP_VDIN, 0);
	//}

	memset(env, 0, sizeof(env));
	envp[0] = env;
	envp[1] = NULL;
	snprintf(env, VDIN_UEVENT_LEN, "vdin%d_extcon=0x%x-%d", devp->index,
		 devp->pre_event_info.event_sts, signal_sts);

	if (devp->index == 0)
		devp->dev->kobj.name = "vdin0event";
	else if (devp->index == 1)
		devp->dev->kobj.name = "vdin1event";
	else
		devp->dev->kobj.name = "vdin2event";

	ret = kobject_uevent_env(&devp->dev->kobj, KOBJ_CHANGE, envp);
}

/* add for loopback case, vpp notify vdin which HDR format use */
static int vdin_signal_notify_callback(struct notifier_block *block,
					unsigned long cmd, void *para)
{
	int index = 1;
	struct vd_signal_info_s *vd_signal = NULL;
	/* only for vdin loopback */
	struct vdin_dev_s *devp = NULL;
#ifdef VDIN_ENALBE_NOTIFY_SECURITY
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
	unsigned int i = 0;
#endif
#endif

	if (is_meson_t3x_cpu())
		index = 2;

	devp = vdin_get_dev(index);

	switch (cmd) {
	case VIDEO_SIGNAL_TYPE_CHANGED:
		vd_signal = para;

		if (!vd_signal)
			break;

		devp->tx_fmt = vd_signal->signal_type;
		devp->vd1_fmt = vd_signal->vd1_signal_type;

		if (devp->debug.vdin_dbg_en)
			pr_info("%s tx fmt:%d, vd1 fmt:%d\n",
				__func__, devp->tx_fmt, devp->vd1_fmt);
		break;
	case VIDEO_SECURE_TYPE_CHANGED:
#ifdef CONFIG_AMLOGIC_MEDIA_SECURITY
		vdin_get_secure_state(devp);
		#ifdef VDIN_ENALBE_NOTIFY_SECURITY
		/* vdin already started, set secure mode dynamically */
		if (devp->secure_en && !devp->mem_protected && !devp->set_canvas_manual) {
			vdin_set_mem_protect(devp, 1);
		} else if (!devp->secure_en && devp->mem_protected && !devp->set_canvas_manual) {
			/* buf already put out,should be exhausted */
			for (i = 0; i < devp->vf_mem_max_cnt; i++)
				vdin_vframe_put_and_recycle(devp, NULL,
							    VDIN_VF_RECYCLE);

			vdin_set_mem_protect(devp, 0);
		}
		#endif
#else
		if (devp->debug.vdin_dbg_en)
			pr_info("%s CONFIG_AMLOGIC_MEDIA_SECURITY is not defined\n", __func__);
#endif
		break;
	case VIDEO_HDMI_CH_COUNT_CHANGED:
		if (!para) {
			pr_warn("%s VIDEO_HDMI_CH_COUNT_CHANGED,para == NULL!\n", __func__);
			break;
		}
		g_disp_count = *(unsigned int *)para;
		if (devp->debug.vdin_dbg_en)
			pr_info("%s VIDEO_HDMI_CH_COUNT_CHANGED,disp_count = %d\n",
				__func__, g_disp_count);
		break;
	default:
		break;
	}

	return 0;
}

#ifdef CONFIG_AMLOGIC_VOUT_SERVE
static int vdin_get_vinfo_notify_callback(struct notifier_block *block,
	unsigned long event, void *para)
{
	struct vdin_dev_s *devp = vdin_get_dev(0);
	struct vdin_dev_s *devp_vdin1 = vdin_get_dev(1);
	const struct vinfo_s *vinfo = get_current_vinfo();

	if (event != VOUT_EVENT_MODE_CHANGE || !vinfo || !devp)
		return 0;

	if (devp->vdin_function_sel & VDIN_SELF_STOP_START &&
		devp->dtdata->hw_ver == VDIN_HW_T6X && devp->hw_core == VDIN_HW_CORE_NORMAL) {
		mutex_lock(&devp->fe_lock);
		if (devp->flags & VDIN_FLAG_DEC_STARTED &&
			vinfo && vinfo->ufr_mode != devp->cur_ufr_mode) {
			pr_info("vdin self start because vout mode change (%d -> %d) %dx%d\n",
				devp->cur_ufr_mode, vinfo->ufr_mode, vinfo->width, vinfo->height);
			devp->cur_ufr_mode = vinfo->ufr_mode;
			devp->prop.scaling4h = 0;
			devp->self_stop_start = 1;
			vdin_self_stop_dec(devp);
			vdin_self_start_dec(devp);
			devp->self_stop_start = 0;
		}
		mutex_unlock(&devp->fe_lock);
	}

	devp->vinfo_std_duration = vinfo->sync_duration_num / vinfo->sync_duration_den;
	devp->vrr_data.cur_vrr_status = get_cur_vrr_status(devp);

	vdin_dlg_update_hist_hv(vinfo->width, vinfo->height, devp->vinfo_std_duration);
	vdin_update_dbg_fr_ctl(devp);

	if (!devp_vdin1)
		return 0;

	if (devp_vdin1 && devp_vdin1->debug.vdin_dbg_en)
		pr_info("vdin%d,vinfo:%dx%d@%dHz,vrr:%d\n",
			devp->index, vinfo->width, vinfo->height, devp->vinfo_std_duration,
			devp->vrr_data.cur_vrr_status);
	if (devp_vdin1 && devp->dtdata->hw_ver == VDIN_HW_T3X)
		devp_vdin1->vinfo_std_duration = devp->vinfo_std_duration;

	return 0;
}

static struct notifier_block vdin_get_vinfo_notifier = {
	.notifier_call = vdin_get_vinfo_notify_callback,
};
#endif

static struct notifier_block vdin_signal_notifier = {
	.notifier_call = vdin_signal_notify_callback,
};

static void vdin_get_dts_config(struct vdin_dev_s *devp,
	struct platform_device *pdev)
{
	int ret = 0;

	devp->dts_config.urgent_en = of_property_read_bool(pdev->dev.of_node,
		"urgent_en");

	devp->dts_config.chk_write_done_en =
		of_property_read_bool(pdev->dev.of_node, "chk_wr_done_en");

	devp->dts_config.v4l_en =
		of_property_read_bool(pdev->dev.of_node, "v4l_support_en");

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2)) {
		devp->double_wr_cfg = of_property_read_bool(pdev->dev.of_node,
							     "double_write_en");
		devp->dts_config.secure_cfg = of_property_read_bool(pdev->dev.of_node,
							 "secure_cfg");
	}

	ret = of_property_read_u32(pdev->dev.of_node, "frame_buff_num",
				   &devp->frame_buff_num);
	if (ret)
		devp->frame_buff_num = 0;
	devp->frame_buff_num_bak = devp->frame_buff_num;

	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		ret = of_property_read_u32(pdev->dev.of_node, "vrr_mode_default",
					&devp->vrr_mode);
		if (ret)
			devp->vrr_mode = 1;
	}

	ret = of_property_read_u32(pdev->dev.of_node, "vdin_function_sel",
				   &devp->vdin_function_sel);
	if (ret)
		devp->vdin_function_sel = 0;

	ret = of_property_read_u32(pdev->dev.of_node, "lossy_mode",
				   &devp->cr_lossy_param.lossy_mode);
	if (ret)
		devp->cr_lossy_param.lossy_mode = 0;
	ret = of_property_read_u32(pdev->dev.of_node, "cr_lossy_ratio",
				   &devp->cr_lossy_param.cr_lossy_ratio);
	if (ret)
		devp->cr_lossy_param.cr_lossy_ratio = 50;//50%

	ret = of_property_read_u32(pdev->dev.of_node, "dv_mask",
				   &devp->dts_config.dv_mask);
	if (ret)
		devp->dts_config.dv_mask = (DV_BUF_START_RESET);

	//lossy default
	devp->cr_lossy_param.quant_diff_root_leave = 2;
	devp->cr_lossy_param.burst_length_add_en = 0;
	devp->cr_lossy_param.burst_length_add_value = 2;
	devp->cr_lossy_param.ofset_burst4_en = 0;

	devp->dts_config.dynamic_crop_en = true;

	//t6w default
	devp->cr_lossy_param.cr_lossy_target_byte = 32;
	devp->cr_lossy_param.mmu_en = 1;

	/* txhd2 keystone,0:vppout;1:postblend */
	devp->dts_config.keystone_sel = 0;
	devp->set_canvas_manual = 0;
	if (devp->dtdata->hw_ver < VDIN_HW_T7 || devp->dtdata->hw_ver == VDIN_HW_S4 ||
		devp->dtdata->hw_ver == VDIN_HW_S4D || devp->dtdata->hw_ver == VDIN_HW_TXHD2)
		devp->baddr_en = false;
	else
		devp->baddr_en = true;

	g_disp_count = 1;

	devp->dts_config.max_buf_num = VDIN_CANVAS_MAX_CNT;
	devp->dts_config.min_buf_num = VDIN_CANVAS_MIN_CNT;
	devp->dts_config.cm_enable = true;
	devp->dts_config.vdin_det_idle_wait = 100;
	devp->dts_config.vdin_get_prop_in_vs_en = true;
	devp->dts_config.vdin_get_prop_in_sm_en = true;
	devp->dts_config.canvas_config_mode = 2;
	devp->dts_config.viu_hw_irq = 1;
	devp->dts_config.vdin_vrr_switch_cnt = 3;
	devp->dts_config.sct_cache_size = 192;
	devp->dts_config.vdin_re_config = (RE_CONFIG_DV_EN | RE_CONFIG_HDR_EN);
	devp->dts_config.vdin_re_cfg_drop_cnt = 8;
	devp->dts_config.back_nosig_max_cnt = BACK_NOSIG_MAX_CNT;
	devp->dts_config.atv_unstable_in_cnt = 45;
	devp->dts_config.atv_unstable_out_cnt = 50;
	devp->dts_config.hdmi_unstable_out_cnt = 1;
	devp->dts_config.hdmi_stable_out_cnt = 1;
	devp->dts_config.atv_stable_out_cnt = 100;
	devp->dts_config.atv_stable_fmt_check_cnt = 10;
	devp->dts_config.atv_prestable_out_cnt = 50;
	devp->dts_config.other_stable_out_cnt = EXIT_STABLE_MAX_CNT;
	devp->dts_config.other_unstable_out_cnt = BACK_STABLE_MAX_CNT;
	devp->dts_config.other_unstable_in_cnt = UNSTABLE_MAX_CNT;
	devp->dts_config.nosig_in_cnt = NOSIG_MAX_CNT;
	devp->dts_config.nosig2_unstable_cnt = EXIT_NOSIG_MAX_CNT;
	devp->dts_config.vdin_dv_chg_cnt = 5;
	devp->dts_config.vdin_hdr_chg_cnt = 3;
	devp->dts_config.vdin_vrr_chg_cnt = VDIN_VRR_CHG_MAX_CNT;
	devp->dts_config.vdin_qms_chg_cnt = 2;
	/* The VFCE cannot complete the compression in time,so adds 2 lines of time */
	devp->delay_line_num = 2;
	/* Enable aspect ratio by default */
	devp->vdin_function_sel |= VDIN_SET_DISPLAY_RATIO;
	devp->dts_config.sct_remain_size = 2;/* Keep 2 pages to allocate the buffer faster.*/
	devp->dts_config.vdin_mut_cnt = 64;
	devp->dts_config.delay_work_ms = 50;//ms
	/* debug cmd */
	devp->debug.sm_debug_enable = VDIN_SM_LOG_L_1;
	devp->debug.dv_dbg_log_du = 60;
	devp->debug.vdin_frame_work_mode = VDIN_VF_PUT;
	devp->debug.sleep_time = 50;
	devp->debug.port = TVIN_PORT_NULL;
	devp->debug.matrix_sel = VDIN_SEL_MATRIX_MAX;
	//devp->debug.force_fmt_for_dct = true; /* Trunk is disabled by default */
}

static int vdin_drv_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct vdin_dev_s *devp;
	/*struct resource *res;*/
	unsigned int bit_mode = VDIN_WR_COLOR_DEPTH_8BIT;
	const struct of_device_id *of_id;
#if IS_ENABLED(CONFIG_AMLOGIC_TEE)
	unsigned int res = 0;
#endif

	/* const void *name; */
	/* int offset, size; */
	/* struct device_node *of_node = pdev->dev.of_node; */

	/* malloc vdev */
	devp = kzalloc(sizeof(*devp), GFP_KERNEL);
	if (!devp)
		goto fail_kzalloc_vdev;

	ret = of_property_read_u32(pdev->dev.of_node,
				   "vdin_id", &devp->index);
	if (ret) {
		pr_err("don't find vdin id.\n");
		goto fail_get_resource_irq;
	}
	ret = of_property_read_u32(pdev->dev.of_node,
				   "vdin_export_id", &devp->index_export);
	if (ret) {
		devp->index_export = devp->index;
		if (devp->index)
			devp->hw_core = VDIN_HW_CORE_LITE;
		else
			devp->hw_core = VDIN_HW_CORE_NORMAL;
	} else {
		if (devp->index == 0 || devp->index == 1)
			devp->hw_core = VDIN_HW_CORE_NORMAL;
		else
			devp->hw_core = VDIN_HW_CORE_LITE;
	}

	vdin_devp[devp->index] = devp;

	snprintf(devp->vdin_name, sizeof(devp->vdin_name), "vdin%d", devp->index);
	/* t7 three screen display RDMA not enough remove vdin1 rdma */
	devp->rdma_not_register = of_property_read_bool(pdev->dev.of_node,
					"rdma_not_register");

	/* create cdev and register with sysfs */
	ret = vdin_add_cdev(&devp->cdev, &vdin_fops, devp->index_export);
	if (ret)
		goto fail_add_cdev;

	devp->dev = vdin_create_device(&pdev->dev, devp->index);
	if (IS_ERR_OR_NULL(devp->dev)) {
		pr_err("vdin_create_device failed\n");
		ret = PTR_ERR(devp->dev);
		goto fail_create_device;
	}

	ret = vdin_create_dev_class_files(devp->dev);
	if (ret < 0)
		goto fail_create_dev_file;

	/*got the dt match data*/
	of_id = of_match_device(vdin_dt_match, &pdev->dev);
	if (!of_id) {
		pr_err("vdin%d of_match_device get fail\n", devp->index);
		goto fail_create_dev_file;
	}
	devp->dtdata = of_id->data;
#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
	vdin_rdma_op[devp->index].irq_cb = vdin_rdma_irq;
	vdin_rdma_op[devp->index].arg = devp;
	if (!devp->rdma_not_register)
		devp->rdma_handle = rdma_register(&vdin_rdma_op[devp->index],
						NULL, RDMA_TABLE_SIZE);
	else
		pr_info("vdin%d: rdma not register\n", devp->index);

	if ((devp->dtdata->hw_ver == VDIN_HW_T6W || devp->dtdata->hw_ver == VDIN_HW_T6X) &&
		devp->hw_core == VDIN_HW_CORE_NORMAL) {
		/* rdma read */
		vdin_rdma_read_op.irq_cb = vdin_rdma_read_irq;
		vdin_rdma_read_op.arg = devp;
		devp->rdma_read_handle = rdma_register(&vdin_rdma_read_op, NULL, RDMA_TABLE_SIZE);
		pr_info("vdin%d: rdma_read_handle:%d\n", devp->index, devp->rdma_read_handle);
	} else {
		devp->rdma_read_handle = -1;
	}
#endif

	/* vd1, vdin loop back use rev memory
	 * v4l2 use rev memory
	 */
	if (!(devp->cma_config_flag & MEM_ALLOC_FROM_CODEC)) {
		ret = of_reserved_mem_device_init(&pdev->dev);
		if (ret)
			pr_debug("vdin%d reserved_mem not defined\n", devp->index);
	}

#ifdef CONFIG_CMA
	if (!use_reserved_mem) {
		ret = of_property_read_u32(pdev->dev.of_node,
					   "flag_cma",
					   &devp->cma_config_flag);
		if (ret) {
			pr_err("match flag_cma failed\n");
			devp->cma_config_flag = 0;
		}
		devp->cma_config_flag_bak = devp->cma_config_flag;
		if (devp->cma_config_flag & 0x1) {
			ret = of_property_read_u32(pdev->dev.of_node,
						   "cma_size",
						   &devp->cma_mem_size);
			if (ret)
				pr_err("match cma_size failed\n");
			else
				devp->cma_mem_size *= SZ_1M;
		} else {
			devp->cma_mem_size =
				dma_get_cma_size_int_byte(&pdev->dev);
		}
		devp->this_pdev = pdev;
		devp->cma_mem_alloc = 0;
		devp->cma_config_en = 1;
	}
#endif

#if IS_ENABLED(CONFIG_AMLOGIC_TEE)
	devp->mem_ta_access = of_property_read_bool(pdev->dev.of_node,
							"mem_ta_access");

	devp->secure_type = TEE_MEM_TYPE_VDIN;

	if (devp->cma_mem_size && !devp->cma_config_flag &&
		devp->mem_ta_access) {
		devp->secure_mem_size = devp->cma_mem_size;
		devp->secure_mem_start = cma_get_base(dev_get_cma_area(&pdev->dev));

		res = tee_register_mem(devp->secure_type,
			devp->secure_mem_start,
			devp->secure_mem_size);
		if (res) {
			devp->mem_registered = 0;
			pr_err("vdin%d secure mem register error\n", devp->index);
		} else {
			devp->mem_registered = 1;
			devp->secure_handle = 0;
		}
	}
#endif

	use_reserved_mem = 0;
	/*use reserved mem*/
	if (devp->cma_config_en != 1) {
		devp->mem_start = mem_start;
		devp->mem_size = mem_end - mem_start + 1;
	}

	pdev->dev.dma_mask = &pdev->dev.coherent_dma_mask;
	if (dma_set_coherent_mask(&pdev->dev, DMA_BIT_MASK(36)) < 0)
		pr_info("dev set_coherent_mask fail\n");

	if (dma_set_mask(&pdev->dev, DMA_BIT_MASK(36)) < 0)
		pr_info("set dma mask fail\n");

	devp->dev->dma_mask = &devp->dev->coherent_dma_mask;
	if (dma_set_coherent_mask(devp->dev, DMA_BIT_MASK(36)) < 0)
		pr_info("dev set_coherent_mask fail\n");

	if (dma_set_mask(devp->dev, DMA_BIT_MASK(36)) < 0)
		pr_info("set dma mask fail\n");

	ret = vdin_get_irq_from_dts(pdev, devp);
	if (ret < 0)
		goto fail_get_resource_irq;

	/*set color_depth_mode*/
	ret = of_property_read_u32(pdev->dev.of_node,
				   "tv_bit_mode", &bit_mode);
	if (ret)
		pr_info("no bit mode found, set 8bit as default\n");

	devp->color_depth_support = bit_mode & 0xff;
	devp->color_depth_config = COLOR_DEEPS_AUTO;
	devp->color_depth_config_dw = COLOR_DEEPS_AUTO;

	/* bit8:use 8bit  at 4k_50/60hz_10bit*/
	/* bit9:use 10bit at 4k_50/60hz_10bit*/
	ret = (bit_mode >> 8) & 0xff;
	if (ret == 0)
		devp->output_color_depth = 0;
	else if (ret == 1)/*4k 10bit 8bit to video buffer*/
		devp->output_color_depth = VDIN_COLOR_DEEPS_8BIT;
	else if (ret == 2)/*4k 10bit 10bit to video buffer*/
		devp->output_color_depth = VDIN_COLOR_DEEPS_10BIT;

	devp->double_wr_10bit_sup = (bit_mode >> 10) & 0x1;

	if (devp->color_depth_support & VDIN_WR_COLOR_DEPTH_10BIT_FULL_PACK_MODE)
		devp->full_pack = VDIN_422_FULL_PK_EN;
	else
		devp->full_pack = VDIN_422_FULL_PK_DIS;
	if (devp->color_depth_support & VDIN_WR_COLOR_DEPTH_FORCE_MEM_YUV422_TO_YUV444)
		devp->force_malloc_yuv_422_to_444 = 1;
	else
		devp->force_malloc_yuv_422_to_444 = 0;

	/*set afbce config, a9 have vdin1 afbce*/
	if ((cpu_after_eq(MESON_CPU_MAJOR_ID_TL1) && devp->hw_core == VDIN_HW_CORE_NORMAL) ||
	     devp->dtdata->hw_ver == VDIN_HW_A9) {
		ret = of_property_read_u32(pdev->dev.of_node,
					   "afbce_bit_mode", &devp->dts_config.afbce_flag_cfg);
		if (ret)
			devp->dts_config.afbce_flag_cfg = 0;

		if (devp->dts_config.afbce_flag_cfg & 0x1 || devp->dtdata->hw_ver == VDIN_HW_A9) {
			devp->afbce_info =
				devm_kzalloc(devp->dev, sizeof(struct vdin_afbce_s), GFP_KERNEL);
			if (!devp->afbce_info)
				goto fail_kzalloc_vdev;
		}
		devp->afbce_flag = devp->dts_config.afbce_flag_cfg;

	/* config a9 dual 4k display debug */
		ret = of_property_read_u32(pdev->dev.of_node,
				   "vdin_dbg_mode", &devp->debug.vdin_dbg_en);

		if (ret)
			devp->debug.vdin_dbg_en = 0;
	}

	vdin_get_dts_config(devp, pdev);

	timer_setup(&devp->timer, vdin_timer_func, 0);
	/* init vdin parameters */
	devp->flags = VDIN_FLAG_NULL;
	mutex_init(&devp->fe_lock);
	mutex_init(&g_vdin_msr_ctl.msr_lock);
	spin_lock_init(&devp->isr_lock);
	spin_lock_init(&devp->hist_lock);
	init_completion(&devp->thd_completion);
	devp->frontend = NULL;
	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		/* reg tv in frontend */
		tvin_frontend_init(&devp->vdin_frontend,
				   &vdin_dec_ops,
				   &vdin_sm_ops,
				   VDIN_FRONTEND_IDX + devp->index_export);
		sprintf(devp->vdin_frontend.name, "%s", VDIN_DEV_NAME);
		if (tvin_reg_frontend(&devp->vdin_frontend) < 0)
			pr_info("vdin_frontend reg error!!!\n");
	}

	/* vdin_addr_offset */
	if (devp->index >= 1) {
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
		if (is_meson_gxbb_cpu())
			vdin_addr_offset[1] = 0x70;
		else if (is_meson_s5_cpu())
			vdin_addr_offset[1] = 0;
		else if (is_meson_t3x_cpu())
			vdin_addr_offset[devp->index] = 0x200 * devp->index;
		else
#endif
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
			vdin_addr_offset[1] = 0x100;
	}

	if (devp->set_canvas_manual)
		devp->hv_reverse_en = 0;
	else
		devp->hv_reverse_en = 1;

	devp->addr_offset = vdin_addr_offset[devp->index];
	devp->addr_offset_afbc_a9 = vdin_addr_offset_afbc_a9[devp->index];

	/*canvas align number*/
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
		get_cpu_type() != MESON_CPU_MAJOR_ID_S6)
		devp->canvas_align = 64;
	else
		devp->canvas_align = 32;
	/*mif reset patch for vdin wr ram bug on gxtvbb*/
	if (is_meson_gxtvbb_cpu())
		devp->enable_reset = 1;
	else
		devp->enable_reset = 0;
	/* 1: gxtvbb vdin out full range, */
	/* 0: >=txl vdin out limit range, */
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	if (get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB)
		devp->color_range_mode = 1;
	else
#endif
		devp->color_range_mode = 0;
	/* create vf pool */
	devp->vfp = vf_pool_alloc(VDIN_CANVAS_MAX_CNT);
	if (!devp->vfp) {
		pr_err("%s: vf_pool_alloc failed\n", __func__);
		goto fail_alloc_vf_pool;
	}
	devp->vfp->priv = (void *)devp;
	/* init vframe provider */
	/* @todo provider name */
	sprintf(devp->name, "%s%d", PROVIDER_NAME, devp->index_export);
	vf_provider_init(&devp->vf_provider, devp->name, &vdin_vf_ops, devp->vfp);

	vf_provider_init(&devp->dv.dv_vf_provider, VDIN_DV_NAME,
			 &vdin_vf_ops, devp->vfp);//lht todo:vdin1-->dv_vdin2
	/* @todo canvas_config_mode */
	if (devp->dts_config.canvas_config_mode == 0 || devp->dts_config.canvas_config_mode == 1)
		vdin_canvas_init(devp);

	/* set drvdata */
	dev_set_drvdata(devp->dev, devp);
	platform_set_drvdata(pdev, devp);

	/* set max pixel clk of vdin */
	vdin_set_config(devp);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/*probe v4l interface*/
	if (devp->dts_config.v4l_en)
		vdin_v4l2_probe(pdev, devp);
#endif

	/* vdin measure clock */
	if (is_meson_gxbb_cpu()) {
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		struct clk *clk;

		clk = clk_get(&pdev->dev, "xtal");
		devp->msr_clk = clk_get(&pdev->dev, "cts_vid_lock_clk");
		if (IS_ERR(clk) || IS_ERR(devp->msr_clk)) {
			clk = NULL;
			devp->msr_clk = NULL;
		} else {
			clk_set_parent(devp->msr_clk, clk);
			devp->msr_clk_val = clk_get_rate(devp->msr_clk);
		}
#endif
	} else {
		struct clk *fclk_div5;
		unsigned int clk_rate;

		fclk_div5 = clk_get(&pdev->dev, "fclk_div5");
		if (!IS_ERR(fclk_div5))
			clk_rate = clk_get_rate(fclk_div5);

		devp->msr_clk = clk_get(&pdev->dev, "cts_vdin_meas_clk");
		if (IS_ERR(devp->msr_clk)) {
			fclk_div5 = NULL;
			devp->msr_clk = NULL;
			devp->msr_clk_val = 50000000;
		} else {
			if (!IS_ERR(fclk_div5))
				clk_set_parent(devp->msr_clk, fclk_div5);
			if (is_meson_t3x_cpu() || is_meson_t6x_cpu()) {
				if (!clk_set_rate(devp->msr_clk, 100000000))
					devp->msr_clk_val = clk_get_rate(devp->msr_clk) / 2;
			} else {
				if (!clk_set_rate(devp->msr_clk, 50000000))
					devp->msr_clk_val = clk_get_rate(devp->msr_clk);
			}
		}
	}
	/* register vpu clk control interface */
	vdin_vpu_dev_register(devp);
#ifndef T3X_PXP_BRINGUP
	vdin_enable_module(devp, false);
#endif
	/*enable auto cut window for atv*/
	if (devp->hw_core == VDIN_HW_CORE_NORMAL) {
		devp->auto_cut_window_en = 1;
		#ifdef CONFIG_CMA
		devp->cma_mem_mode = 1;
		#endif
	}
	devp->rdma_enable = 1;
	/*set vdin_dev_s size*/
	devp->vdin_dev_ssize = sizeof(struct vdin_dev_s);
	devp->dts_config.canvas_config_mode = 2;
	devp->dv.dv_config = false;
	/* Game mode 2 use one buffer by default */
	devp->dbg_force_one_buffer = 1;
	/* Waitting for the last burst data written into ddr */
	devp->dbg_stop_dec_delay = 10000;
	devp->vdin_input_data_threshold = VDIN_INPUT_DATA_THRESHOLD;
	devp->report_size_abnormal_cnt = VDIN_RESET_PCS_CNT;
	devp->err_active = 0;
	devp->port_type = vdin_get_port_type(devp);

	INIT_DELAYED_WORK(&devp->dv.dv_dwork, vdin_dv_dwork);
	INIT_DELAYED_WORK(&devp->vlock_dwork, vdin_vlock_dwork);
	/*vdin event*/
	INIT_DELAYED_WORK(&devp->event_dwork, vdin_event_work);
	/* vdin restart */
	INIT_DELAYED_WORK(&devp->restart_dwork, vdin_restart_work);

	INIT_DELAYED_WORK(&devp->re_cfg_dwork, vdin_re_cfg_work);
	/*vdin_extcon_register(pdev, devp);*/
	/*init queue*/
	init_waitqueue_head(&devp->queue);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifndef T3X_PXP_BRINGUP
	vdin_mif_config_init(devp); /* 2019-0425 add, ensure mif/afbc bit */
#endif
#endif

	vdin_debugfs_init(devp);/*2018-07-18 add debugfs*/
	if (devp->hw_core == VDIN_HW_CORE_LITE)
		vd_signal_register_client(&vdin_signal_notifier);

	if (!devp->index)
		vout_register_client(&vdin_get_vinfo_notifier);

	pr_info("%s: vdin%d (hw_core=%d) probe ok\n", __func__, devp->index, devp->hw_core);
	return 0;

fail_alloc_vf_pool:
fail_get_resource_irq:
fail_create_dev_file:
	vdin_delete_device(devp->index);
fail_create_device:
	cdev_del(&devp->cdev);
fail_add_cdev:
	kfree(devp);
fail_kzalloc_vdev:
	return ret;
}

/*this function is used for removing driver
 *	free the vframe pool
 *	remove device files
 *	delete vdinx device
 *	free drvdata
 */
void vdin_drv_remove(struct platform_device *pdev)
{
	int ret;
	struct vdin_dev_s *devp;

	devp = platform_get_drvdata(pdev);

	if (!devp->index) {
		#ifdef CONFIG_AMLOGIC_VOUT_SERVE
		vout_unregister_client(&vdin_get_vinfo_notifier);
		#endif
	}
	ret = cancel_delayed_work(&devp->vlock_dwork);
	ret = cancel_delayed_work(&devp->event_dwork);
	ret = cancel_delayed_work(&devp->restart_dwork);
	ret = cancel_delayed_work(&devp->re_cfg_dwork);
#ifdef CONFIG_AMLOGIC_MEDIA_RDMA
	if (!devp->rdma_not_register)
		rdma_unregister(devp->rdma_handle);
	if (devp->rdma_read_handle > 0)
		rdma_unregister(devp->rdma_read_handle);
#endif
	mutex_destroy(&devp->fe_lock);

	vdin_debugfs_exit(devp);/*2018-07-18 add debugfs*/
	vf_pool_free(devp->vfp);
	vdin_rm_dev_class_files(devp->dev);
	vdin_delete_device(devp->index);
	cdev_del(&devp->cdev);
	vdin_devp[devp->index] = NULL;

	/* free drvdata */
	dev_set_drvdata(devp->dev, NULL);
	platform_set_drvdata(pdev, NULL);
	kfree(devp);
	pr_info("%s: driver removed ok\n", __func__);
}

#ifdef CONFIG_PM
struct cpumask vdin_irq_mask;
static int vdin_drv_suspend(struct platform_device *pdev, pm_message_t state)
{
	struct vdin_dev_s *devp;
	//struct irq_desc *desc;
	//const struct cpumask *mask;

	devp = platform_get_drvdata(pdev);

	//if (devp->irq) {
	//	desc = irq_to_desc((long)devp->irq);
	//	mask = desc->irq_data.common->affinity;
#ifdef CONFIG_GENERIC_PENDING_IRQ
	//	if (irqd_is_setaffinity_pending(&desc->irq_data))
	//		mask = desc->pending_mask;
#endif
	//cpumask_copy(&vdin_irq_mask, mask);
	//}
	devp->flags |= VDIN_FLAG_SUSPEND;
	vdin_self_stop_dec(devp);
	/*no need setting any regs*/
	/*vdin_enable_module(devp, false);*/

	/* disable clock of blackbar, histogram, histogram, line fifo1, matrix,
	 * hscaler, pre hscaler, clock0
	 */
	/* [15:14]  Disable blackbar clock      = 01/(auto, off, on, on) */
	/* [13:12]  Disable histogram clock     = 01/(auto, off, on, on) */
	/* [11:10]  Disable line fifo1 clock    = 01/(auto, off, on, on) */
	/* [ 9: 8]  Disable matrix clock        = 01/(auto, off, on, on) */
	/* [ 7: 6]  Disable hscaler clock       = 01/(auto, off, on, on) */
	/* [ 5: 4]  Disable pre hscaler clock   = 01/(auto, off, on, on) */
	/* [ 3: 2]  Disable clock0              = 01/(auto, off, on, on) */
	/* [    0]  Enable register clock       = 00/(auto, off!!!!!!!!) */
	/*switch_vpu_clk_gate_vmod(devp->addr_offset == 0
	 *? VPU_VIU_VDIN0 : VPU_VIU_VDIN1,
	 *VPU_CLK_GATE_OFF);
	 */
	if (devp->index && devp->set_canvas_manual == 1 &&
	    is_meson_t5d_cpu()) {
		wr_bits(devp->addr_offset, VDIN_COM_CTRL0, 0,
			VDIN_COMMON_INPUT_EN_BIT, VDIN_COMMON_INPUT_EN_WID);
		wr_bits(devp->addr_offset, VDIN_COM_CTRL0, 0,
			VDIN_SEL_BIT, VDIN_SEL_WID);
	}
	vdin_clk_on_off(devp, false);
	vdin_measure_clk_ctl(devp, false);

	pr_info("%s vdin-id:%d ok.\n", __func__, devp->index);
	return 0;
}

static int vdin_drv_resume(struct platform_device *pdev)
{
	struct vdin_dev_s *devp;

	devp = platform_get_drvdata(pdev);
	/*no need resume anything*/
	/*vdin_enable_module(devp, true);*/

	/* enable clock of blackbar, histogram, histogram, line fifo1, matrix,
	 * hscaler, pre hscaler, clock0
	 */
	/* [15:14]  Enable blackbar clock       = 00/(auto, off, on, on) */
	/* [13:12]  Enable histogram clock      = 00/(auto, off, on, on) */
	/* [11:10]  Enable line fifo1 clock     = 00/(auto, off, on, on) */
	/* [ 9: 8]  Enable matrix clock         = 00/(auto, off, on, on) */
	/* [ 7: 6]  Enable hscaler clock        = 00/(auto, off, on, on) */
	/* [ 5: 4]  Enable pre hscaler clock    = 00/(auto, off, on, on) */
	/* [ 3: 2]  Enable clock0               = 00/(auto, off, on, on) */
	/* [    0]  Enable register clock       = 00/(auto, off!!!!!!!!) */
	/*switch_vpu_clk_gate_vmod(devp->addr_offset == 0
	 *? VPU_VIU_VDIN0 : VPU_VIU_VDIN1,
	 *VPU_CLK_GATE_ON);
	 */
	devp->flags &= (~VDIN_FLAG_SUSPEND);

	vdin_dmc_ctrl(devp, true);

	if (devp->flags & VDIN_FLAG_SUSPEND_STOP) {
		start_tvin_service(devp->index, &devp->keystone_parm);
		devp->flags &= (~VDIN_FLAG_SUSPEND_STOP);
	}
	if (devp->index && devp->set_canvas_manual == 1 &&
	    is_meson_t5d_cpu()) {
		wr_bits(devp->addr_offset, VDIN_COM_CTRL0, 7,
			VDIN_SEL_BIT, VDIN_SEL_WID);
		wr_bits(devp->addr_offset, VDIN_COM_CTRL0, 1,
			VDIN_COMMON_INPUT_EN_BIT, VDIN_COMMON_INPUT_EN_WID);
	}
	vdin_clk_on_off(devp, true);
	vdin_measure_clk_ctl(devp, true);

	pr_info("%s id:%d ok.\n", __func__, devp->index);
	return 0;
}

__maybe_unused static int vdin_drv_pm_restore(struct device *dev)
{
	return 0;
}

static int vdin_drv_pm_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);

	return vdin_drv_suspend(pdev, PMSG_SUSPEND);
}

static int vdin_drv_pm_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);

	return vdin_drv_resume(pdev);
}

const struct dev_pm_ops vdin_drv_pm = {
	SET_SYSTEM_SLEEP_PM_OPS(vdin_drv_pm_suspend, vdin_drv_pm_resume)
};
#endif

static void vdin_drv_shutdown(struct platform_device *pdev)
{
	struct vdin_dev_s *devp;

	devp = platform_get_drvdata(pdev);

	mutex_lock(&devp->fe_lock);
	if (devp->flags & VDIN_FLAG_DEC_STARTED) {
		devp->flags |= VDIN_FLAG_DEC_STOP_ISR;
		vdin_stop_dec(devp);
		devp->flags &= (~VDIN_FLAG_DEC_STARTED);
		pr_info("VDIN(%d) decode stop ok at %s, flags=0x%x\n",
			devp->index, __func__, devp->flags);
	} else {
		pr_info("VDIN(%d) decode %s flags=0x%x\n",
			devp->index, __func__, devp->flags);
	}
	mutex_unlock(&devp->fe_lock);

	devp->flags |= VDIN_FLAG_SM_DISABLE;
	vdin_enable_module(devp, false);
	pr_info("%s ok.\n", __func__);
}

static struct platform_driver vdin_driver = {
	.probe		= vdin_drv_probe,
	.remove		= vdin_drv_remove,
#ifdef CONFIG_PM
	.suspend	= vdin_drv_suspend,
	.resume		= vdin_drv_resume,
#endif
	.shutdown	= vdin_drv_shutdown,
	.driver	= {
		.name	        = VDIN_DRV_NAME,
		.of_match_table = vdin_dt_match,
	#ifdef CONFIG_PM
		.pm		= &vdin_drv_pm,
	#endif
	}
};

/* extern int vdin_reg_v4l2(struct vdin_v4l2_ops_s *v4l2_ops); */
/* extern void vdin_unreg_v4l2(void); */
int __init vdin_drv_init(void)
{
	int ret = 0;

	ret = alloc_chrdev_region(&vdin_devno, 0, VDIN_MAX_DEVS, VDIN_DEV_NAME);
	if (ret < 0) {
		pr_err("%s: failed to allocate major number\n", __func__);
		goto fail_alloc_cdev_region;
	}
	pr_info("%s: start (ver: %s)\n", __func__, VDIN_VER);

	vdin_class = class_create(VDIN_CLS_NAME);
	if (IS_ERR_OR_NULL(vdin_class)) {
		ret = PTR_ERR(vdin_class);
		pr_err("%s: failed to create class or ret=NULL\n", __func__);
		goto fail_class_create;
	}
#ifdef DEBUG_SUPPORT
	ret = vdin_create_class_files(vdin_class);
	if (ret != 0) {
		pr_err("%s: failed to create class !!\n", __func__);
		goto fail_pdrv_register;
	}
#endif
	ret = platform_driver_register(&vdin_driver);

	if (ret != 0) {
		pr_err("%s: failed to register driver\n", __func__);
		goto fail_pdrv_register;
	}

	hrtimer_init(&vdin_game_frc_hrtimer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	/*register vdin for v4l2 interface*/
	if (vdin_reg_v4l2(&vdin_4v4l2_ops))
		pr_err("[vdin] %s: register vdin v4l2 error.\n", __func__);
#endif
	pr_info("%s: vdin driver init done\n", __func__);
	return 0;

fail_pdrv_register:
	class_destroy(vdin_class);
fail_class_create:
	unregister_chrdev_region(vdin_devno, VDIN_MAX_DEVS);
fail_alloc_cdev_region:
	return ret;
}

void __exit vdin_drv_exit(void)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	vdin_unregister_v4l2();
#endif
#ifdef DEBUG_SUPPORT
	vdin_remove_class_files(vdin_class);
#endif
	class_destroy(vdin_class);
	unregister_chrdev_region(vdin_devno, VDIN_MAX_DEVS);
	platform_driver_unregister(&vdin_driver);
	hrtimer_cancel(&vdin_game_frc_hrtimer);
}

static int vdin_mem_device_init(struct reserved_mem *rmem, struct device *dev)
{
	s32 ret = 0;

	if (!rmem) {
		pr_info("Can't get reverse mem!\n");
		ret = -EFAULT;
		return ret;
	}
	mem_start = rmem->base;
	mem_end = rmem->base + rmem->size - 1;
	if (rmem->size >= 0x1100000)
		use_reserved_mem = 1;
	pr_info("init vdin mem source 0x%lx->0x%lx use_reserved_mem:%d\n",
		mem_start, mem_end, use_reserved_mem);

	return 0;
}

static const struct reserved_mem_ops rmem_vdin_ops = {
	.device_init = vdin_mem_device_init,
};

static int __init vdin_mem_setup(struct reserved_mem *rmem)
{
	rmem->ops = &rmem_vdin_ops;
	pr_info("vdin share mem setup\n");
	return 0;
}

RESERVEDMEM_OF_DECLARE(vdin, "amlogic, vdin_memory", vdin_mem_setup);

//MODULE_VERSION(VDIN_VER);

//MODULE_DESCRIPTION("AMLOGIC VDIN Driver");
//MODULE_LICENSE("GPL");
//MODULE_AUTHOR("Xu Lin <lin.xu@amlogic.com>");
