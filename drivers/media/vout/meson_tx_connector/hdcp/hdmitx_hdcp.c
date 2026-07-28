// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/module.h>
#include <linux/irq.h>
#include <linux/types.h>
#include <linux/input.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/mm.h>
#include <linux/major.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/cdev.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/spinlock_types.h>
#include <linux/extcon-provider.h>
#include "hdmitx_hdcp.h"
#include "hdmitx_hw_platform.h"
#include "hdmitx_audio.h"
#include "hdmi_rx_repeater.h"
#include "hdmitx_hw_hdcp.h"
#include "meson_tx_event_mgr.h"

#include <linux/amlogic/media/vout/meson_tx_connector/hdmitx_common/hdmitx_common.h>

#define TEE_HDCP_IOC_START _IOW('P', 0, int)
#define TEE_HDCP_IOC_VALIDATE_KEY _IOWR('P', 0x1, int)

/* notify delay in ms, for debug */
static int notify_delay_ms = 1;

static unsigned int delay_ms = 10;
unsigned long hdcp_reauth_dbg = 1;
unsigned long streamtype_dbg;
unsigned long en_fake_rcv_id;
/* static u8 fake_rcv_id[5] = {0x0}; */

/* avmute and wait a few ms for TV to take effect */
unsigned long avmute_ms = 30;

/*
 * for debug purpose, clear video mute and
 * wait a few ms before clear avmute
 */
unsigned long vid_mute_ms = 30;

static bool hdcptx_schedule_work(struct workqueue_struct *wq,
	struct hdcp_work *work, u32 delay_ms, u32 period_ms);
static bool hdcptx_stop_work(struct hdcp_work *work);
static bool hdcptx_stop_work_sync(struct hdcp_work *work);
static void hdcptx_update_failures(struct hdcptx21_core *p_hdcp, enum hdcp_fail_types_t types);
static bool hdcp1x_ds_ksv_fifo_ready(u8 intr_reg);
static void hdcp2x_auth_stop(struct hdcptx21_core *p_hdcp);
static void hdcptx_send_csm_msg(struct hdcptx21_core *p_hdcp);
static void hdcptx_reset(struct hdcptx21_core *p_hdcp);
static void hdcptx_get_ds_bksv_list(struct hdcptx21_core *p_hdcp);
static void hdcptx_get_ds_rcv_id(struct hdcptx21_core *p_hdcp);
static void hdcptx_update_csm(struct hdcptx21_core *p_hdcp);

/*
 * for hdcp repeater, downstream auth should be controlled
 * (started) by upstream side, and should not started
 * until upstream request, otherwise will cause most
 * of the cts items fail. for example:
 * when start hdcp1.4 3B-01b, hdmitx detects hpd reset-->
 * hdmitx read EDID and notify hdmirx to hpd reset-->
 * hdmitx set mode and enable hdcp1.4 auth-->
 * hdmirx side detect hdcp1.4 auth from TE source-->
 * hdmirx notify hdmitx side to re-auth-->
 * the first hdcp1.4 auth break and then restart-->
 * TE doesn't respond to this re-auth, timeout and fail.
 */
bool hdcptx_need_ctrl_by_upstream(bool hdcp_rpt_en)
{
	if (!hdcp_rpt_en)
		return false;

	if (!get_rx_active_sts())
		return false;
	return true;
}

void hdcptx_mode_set(struct hdcptx21_core *p_hdcp, unsigned int mode)
{
	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp private instance\n", __func__);
		return;
	}
	HDMITX_HDCP_INFO("%s[%d] %d\n", __func__, __LINE__, mode);

	if (mode == 0) {
		hdcptx_reset(p_hdcp);
		p_hdcp->hdcptx_enabled = 0;
		return;
	}

	if (mode != 1 && mode != 2)
		return;

	p_hdcp->hdcptx_enabled = 1;
	if (mode == 1)
		p_hdcp->req_hdcp_ver = HDCP_VER_HDCP1X;
	if (mode == 2)
		p_hdcp->req_hdcp_ver = HDCP_VER_HDCP2X;
	hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_hdcp_start, 1, 0);
}

static void hdcptx_enable_mode(struct hdcptx21_core *p_hdcp, int hdcp_type)
{
	struct hdcptx_common *hdcptx_comm = NULL;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp private instance\n", __func__);
		return;
	}
	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (hdcp_type == HDCP_START_NONE) {
		hdcptx_comm->hdcp_mode = 0x0;
		hdcptx_mode_set(p_hdcp, hdcp_type);
		hdmitx21_ctrl_hdcp_gate(hw_comm, hdcptx_comm->chip_type, 0, false);
	} else if (hdcp_type == HDCP_START_HDCP1X) {
		if (hdcptx_comm->efuse_dis_hdcp_tx14) {
			HDMITX_ERROR("warning, efuse disable hdcptx14\n");
			return;
		}
		hdcptx_comm->hdcp_mode = hdcp_type;
		hdcptx_mode_set(p_hdcp, hdcp_type);
		hdmitx21_ctrl_hdcp_gate(hw_comm, hdcptx_comm->chip_type, hdcp_type, true);
	} else if (hdcp_type == HDCP_START_HDCP2X) {
		if (hdcptx_comm->efuse_dis_hdcp_tx22) {
			HDMITX_ERROR("warning, efuse disable hdcptx22\n");
			return;
		}
		hdmitx21_ctrl_hdcp_gate(hw_comm, hdcptx_comm->chip_type, hdcp_type, true);
		hdcptx_comm->hdcp_mode = hdcp_type;
		hdcptx_mode_set(p_hdcp, hdcp_type);
	}
}

static void hdmitx21_enable_hdcp(struct hdcptx21_core *p_hdcp)
{
	struct hdcptx_common *hdcp_comm = NULL;
	struct hdmitx_common *tx_comm;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp_private instance\n", __func__);
		return;
	}
	hdcp_comm = p_hdcp->bind_hdcptx_comm;
	tx_comm = hdcp_comm->bind_tx_comm;
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (hdmitx_hw_cntl(tx_comm->tx_hw, PLATFORM_RXSENSE, NULL, NULL) == 0)
		hdmitx_current_status(tx_comm, TX_HDCP_DEVICE_NOT_READY_ERROR);
	/*
	 * lstore: 0 by default, 0x11/0x12 for debug usage
	 * 0: enable hdcp mode based on stored key and downstream hdcp cap
	 * priority: hdcp2.x > hdcp1.x
	 * 0x12: force hdcp2.x
	 * 0x11: force hdcp1.x
	 */
	mutex_lock(&p_hdcp->hdcptx_auth_mutex);
	if (p_hdcp->hdcptx_start_type == HDCP_START_AUTO) {
		if (hdcp_comm->hdcp_mode != 0) {
			HDMITX_HDCP_INFO("[%s] hdcp %d already enabled, exit\n",
				__func__, hdcp_comm->hdcp_mode);
			mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
			return;
		}
		/* 1.for tmds mode, get downstream hdcp22 capability just
		 * before hdcp auth as it will affect hdcp1.4 repeater
		 * cts 3a-02 if get hdcp version too early.
		 * 2.for FRL mode, get downstream hdcp22 capability after
		 * link training pass.
		 */
		if (!hdcp_comm->dw_hdcp22_cap) {
			if (hdcp_comm->hdcptx_api->get_hdcprx_ver(hdcp_comm) ==
				HDCP_VER_HDCP2X)
				hdcp_comm->dw_hdcp22_cap = true;
		}

		if (hdcp_comm->hdcp_lstore == 0) {
			if (get_hdcptx_lstore(p_hdcp->bind_hdcptx_comm, HDCP_VER_HDCP2X) &&
				hdcp_comm->dw_hdcp22_cap) {
				/* enable hdcp gate */
				hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type, 2, true);
				hdcp_comm->hdcp_mode = 2;
				hdcptx_mode_set(p_hdcp, 2);
			} else {
				if (p_hdcp->frl_rate > FRL_NONE &&
					p_hdcp->frl_rate < FRL_RATE_MAX) {
					hdcp_comm->hdcp_mode = 0;
					HDMITX_HDCP_INFO("[%s] not enable hdcp1x under FRL\n",
						__func__);
				} else if (get_hdcptx_lstore(hdcp_comm, HDCP_VER_HDCP1X)) {
					hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type,
						1, true);
					hdcp_comm->hdcp_mode = 1;
					hdcptx_mode_set(p_hdcp, 1);
				} else {
					hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type,
						0, false);
					hdcp_comm->hdcp_mode = 0;
				}
			}
		} else if (hdcp_comm->hdcp_lstore & 0x2) {
			if (get_hdcptx_lstore(p_hdcp->bind_hdcptx_comm, HDCP_VER_HDCP2X) &&
				hdcp_comm->dw_hdcp22_cap) {
				hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type,
					2, true);
				hdcp_comm->hdcp_mode = 2;
				hdcptx_mode_set(p_hdcp, 2);
			} else {
				hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type,
					0, false);
				hdcp_comm->hdcp_mode = 0;
			}
		} else if (hdcp_comm->hdcp_lstore & 0x1) {
			if (p_hdcp->frl_rate > FRL_NONE &&
				p_hdcp->frl_rate < FRL_RATE_MAX) {
				hdcp_comm->hdcp_mode = 0;
				HDMITX_HDCP_INFO("[%s] should not enable hdcp1.4 under FRL mode\n",
					__func__);
			} else if (get_hdcptx_lstore(hdcp_comm, HDCP_VER_HDCP1X)) {
				hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type, 1, true);
				hdcp_comm->hdcp_mode = 1;
				hdcptx_mode_set(p_hdcp, 1);
			} else {
				hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type, 0, false);
				hdcp_comm->hdcp_mode = 0;
			}
		} else {
			HDMITX_DEBUG_HDCP("debug: not enable hdcp as no key stored\n");
		}
	} else {
		/* for drm start hdcp or debug node */
		hdcptx_enable_mode(p_hdcp, p_hdcp->hdcptx_start_type);
	}
	mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
}

static void hdcptx_enable(void *hdcptx_instance, int hdcp_type, unsigned long delay)
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL hdcp instance\n", __func__);
		return;
	}
	p_hdcp->hdcptx_start_type = hdcp_type;
	schedule_delayed_work(&p_hdcp->work_start_hdcp, msecs_to_jiffies(delay));
}

/* use hdcptx_stop_work_sync outside of hdcp auth handlers */
static void hdcptx_cancel_works(struct hdcptx21_core *p_hdcp)
{
	u8 stop_work_max = 3;
	bool hdcp_work_scheduling = false;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp private instance\n", __func__);
		return;
	}
	/*
	 * two note points:
	 * 1.wait hdcp work stop finish in case there's asynchronous problem:
	 * for example: hdcp work stop is called, and then hdcp HW is disabled.
	 * if the hdcp work is not canceled in sync mode, it may be queued again
	 * after hdcp HW is disabled, and HDCP HW may be enabled again and
	 * cause some abnormal DDC issue.
	 * 2.one hdcp work may queue another work, such as hdcp_auth_fail_retry
	 * work will queue hdcp_rcv_auth and ddc_check_nak again, and hdcp_rcv_auth
	 * or ddc_check_nak may queue hdcp_auth_fail_retry work again. so need
	 * to double confirm all hdcp related work are disabled
	 */
	do {
		hdcp_work_scheduling = false;
		/*
		 * if work is pending in the queue, it means that it can be canceled
		 * cleanly and won't schedule other works, otherwise there may be
		 * two cases: 1. work is now under scheduling, 2.work is not queued
		 * but there's no kernel API to get whether it's case 1 or 2
		 * for case 1, it may schedule other new hdcp works, and need to cancel
		 * new works again. As delay works need time to schedule, so we assume
		 * that the new queued works can be canceled by twice stop work action.
		 */
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_hdcp_start))
			hdcp_work_scheduling = true;
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_hdcp_rcv_auth))
			hdcp_work_scheduling = true;
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_hdcp_rpt_auth))
			hdcp_work_scheduling = true;
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_hdcp_auth_fail_retry))
			hdcp_work_scheduling = true;
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_bksv_poll_done))
			hdcp_work_scheduling = true;
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_ddc_check_nak))
			hdcp_work_scheduling = true;
		if (!hdcptx_stop_work_sync(&p_hdcp->timer_update_csm))
			hdcp_work_scheduling = true;
	} while (--stop_work_max > 0 && hdcp_work_scheduling);
}

/*
 * when disable signal, should also disable hdcp
 * there are below cases need to disable hdcp:
 * 1.suspend, 2.before switch mode, 3.plug out
 * note disable hdcp mode should mutex with EDID
 * operation(plugin bottom half), which already
 * mutexed with above 3 operations
 */
static void hdmitx21_disable_hdcp(void *hdcptx_instance)
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;
	struct hdcptx_common *hdcp_comm = NULL;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp private instance\n", __func__);
		return;
	}
	hdcp_comm = p_hdcp->bind_hdcptx_comm;
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	mutex_lock(&p_hdcp->hdcptx_auth_mutex);
	cancel_delayed_work(&p_hdcp->work_up_hdcp_timeout);
	cancel_delayed_work(&p_hdcp->work_start_hdcp);
	if (hdcp_comm->hdcp_mode != 0) {
		hdcptx_cancel_works(p_hdcp);
		hdcptx_mode_set(p_hdcp, 0);
		/* need to update hdcp auth result */
		get_hdcptx_result(hdcp_comm, hdcp_comm->hdcp_mode);
		hdcp_comm->hdcp_mode = 0;
		mdelay(10);
		hdmitx21_ctrl_hdcp_gate(hw_comm, hdcp_comm->chip_type, 0, false);
	}
	hdcp_comm->hdcp_fail_cnt = 0;
	mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
}

static u32 hdmitx21_get_hdcptx_mode(void *hdcptx_instance)
{
	u32 hdcp_mode = 0;
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("NULL p_hdcp or NULL hdcp_comm instance\n");
		return hdcp_mode;
	}

	mutex_lock(&p_hdcp->hdcptx_auth_mutex);
	hdcp_mode = p_hdcp->bind_hdcptx_comm->hdcp_mode;
	mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
	return hdcp_mode;
}

/* KSV FIFO first byte indicator, not use b_cap ready bit */
static bool hdcp1x_ds_ksv_fifo_ready(u8 intr_reg)
{
	if (intr_reg & 0x08)
		return true;
	else
		return false;
}

static void hdcptx_update_state(struct hdcptx21_core *p_hdcp, enum hdcp_stat_t state)
{
	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	if (p_hdcp->hdcp_state != state || state == HDCP_STAT_NONE) {
		p_hdcp->hdcp_state = state;
		HDMITX_DEBUG_HDCP("%s[%d] %d\n", __func__, __LINE__, state);
	}
}

static void hdcp2x_reauth_start(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (!p_hdcp->reauth_ignored)
		hdcptx2_reauth_send(hw_comm);
}

static void hdcptx_topology_update(struct hdcptx21_core *p_hdcp)
{
	struct hdcp_topo_t *topo = &p_hdcp->hdcp_topology;
	struct hdcptx_common *hdcp_comm = NULL;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL hdcp_comm or NULL private_hdcp struct\n", __func__);
		return;
	}
	hdcp_comm = p_hdcp->bind_hdcptx_comm;
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;

	if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		if (p_hdcp->ds_repeater) {
			u8 topo_val;

			topo_val = hdcptx2_topology_get(hw_comm);
			/*
			 * should only add depth/count for repeater itself
			 * when propagate topology information to upstream side.
			 */
			topo->rp_depth = hdcptx2_rpt_depth_get(hw_comm);
			topo->dev_count = hdcptx2_rpt_dev_cnt_get(hw_comm);
			if (topo_val & 0x08 || topo->dev_count > HDCP2X_MAX_DEV)
				topo->max_devs_exceed = true;
			else
				topo->max_devs_exceed = false;
			if (topo_val & 0x04 || topo->rp_depth > HDCP2X_MAX_DEPTH)
				topo->max_cas_exceed = true;
			else
				topo->max_cas_exceed = false;
			topo->ds_hdcp2x_dev = (topo_val & 0x02) ? true : false;
			topo->ds_hdcp1x_dev = (topo_val & 0x01) ? true : false;

			if (topo->max_devs_exceed)
				topo->dev_count = HDCP2X_MAX_DEV;
			if (p_hdcp->hdcp_topology.max_cas_exceed)
				topo->rp_depth = HDCP2X_MAX_DEPTH;
		} else {
			topo->rp_depth = 1;
			topo->dev_count = 1;
			topo->max_devs_exceed = false;
			topo->max_cas_exceed = false;
			topo->ds_hdcp2x_dev = false;
			topo->ds_hdcp1x_dev = false;
		}
	} else if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
		if (p_hdcp->ds_repeater) {
			u8 bstatus[2];
			u8 max_devices = hdcp_comm->hdcp_rpt_en ?
				HDCP1X_MAX_TX_DEV_RPT : HDCP1X_MAX_TX_DEV_SRC;

			hdcptx1_bstatus_get(p_hdcp->bind_hdcptx_comm, bstatus);
			/*
			 * for 3C-II-06/07, the maximum cascade and device count actually
			 * not exceed the maximum, if we add depth/count for repeater itself
			 * here, it will exceed the maximum by wrong and will retry hdcp
			 * auth as topology error, hdcp1.4 repeater CTS 3C-II-06/07 will fail
			 * by this retry. should only add depth/count for repeater itself
			 * when propagate topology information to upstream side.
			 */
			topo->rp_depth = bstatus[1] & 0x07;
			topo->dev_count = bstatus[0] & 0x7F;
			if (bstatus[0] & 0x80 || topo->dev_count > max_devices)
				topo->max_devs_exceed = true;
			else
				topo->max_devs_exceed = false;
			if (bstatus[1] & 0x08 || topo->rp_depth > HDCP1X_MAX_DEPTH)
				topo->max_cas_exceed = true;
			else
				topo->max_cas_exceed = false;
			topo->ds_hdcp2x_dev = false;
			topo->ds_hdcp1x_dev = true;

			if (topo->max_devs_exceed)
				topo->dev_count = max_devices;
			if (topo->max_cas_exceed)
				topo->rp_depth = HDCP1X_MAX_DEPTH;
		} else {
			/* include the depth of repeater itself */
			topo->rp_depth = 1;
			topo->dev_count = 1;
			topo->max_devs_exceed = false;
			topo->max_cas_exceed = false;
			topo->ds_hdcp2x_dev = false;
			topo->ds_hdcp1x_dev = true;
			/* hdcptx1_ds_bksv_read(p_hdcp->p_ksv_lists, KSV_SIZE); */
		}
	}
}

static void hdcptx_encryption_update(struct hdcptx21_core *p_hdcp, bool en)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (p_hdcp->ds_auth) {
		p_hdcp->encryption_enabled = en;

		if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
			hdcptx1_encryption_update(hw_comm, en);
		} else if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
			hdcptx1_encryption_update(hw_comm, en);
			hdcptx2_encryption_update(hw_comm, en);
		}
	}
}

static void hdcptx_check_ds_csm_status(struct hdcptx21_core *p_hdcp)
{
	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	HDMITX_DEBUG_HDCP("%s[%d] ds_repeater %d  hdcp_type %d  csm_valid %d  content_type %d\n",
		__func__, __LINE__, p_hdcp->ds_repeater, p_hdcp->hdcp_type,
		p_hdcp->csm_valid, p_hdcp->content_type);
	if (p_hdcp->ds_repeater) {
		if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
			if (p_hdcp->csm_valid)
				hdcptx_send_csm_msg(p_hdcp);
		} else {
			hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
		}
	} else {
		if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
			hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
		} else {
			if (p_hdcp->csm_valid) {
				if (p_hdcp->content_type == HDCP_CONTENT_TYPE_1)
					hdcptx_update_failures(p_hdcp, HDCP_FAIL_CONTENT_TYPE);
				else if (p_hdcp->content_type == HDCP_CONTENT_TYPE_0)
					hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
				else
					hdcptx_update_failures(p_hdcp, HDCP_FAIL_CONTENT_TYPE);
			} else {
				hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
			}
		}
	}
}

static void hdcptx_authenticated_handle(struct hdcptx21_core *p_hdcp)
{
	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_common or NULL private_hdcp struct\n", __func__);
		return;
	}

	HDMITX_HDCP_INFO("part 1 done\n");
	if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
		hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
		p_hdcp->ds_auth = true;
		HDMITX_HDCP_INFO("1x AuthDone\n");
		p_hdcp->fail_type = HDCP_FAIL_NONE;
		hdcptx_encryption_update(p_hdcp, true);
		hdcptx_topology_update(p_hdcp);
		hdcptx_get_ds_bksv_list(p_hdcp);
		hdcptx_check_ds_csm_status(p_hdcp);
	} else if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
		p_hdcp->ds_auth = true;
		HDMITX_HDCP_INFO("2x AuthDone\n");
		p_hdcp->fail_type = HDCP_FAIL_NONE;
		hdcptx_encryption_update(p_hdcp, true);
		p_hdcp->ds_repeater = false;
		hdcptx_topology_update(p_hdcp);
		hdcptx_get_ds_rcv_id(p_hdcp);
		/* ds is hdcp2.2 TV */
		hdcptx22_topo_ctrl(p_hdcp->bind_hdcptx_comm,
			SET_HDCP22_TOPO, 1);
		hdcptx_check_ds_csm_status(p_hdcp);
	}
}

static bool hdcptx_query_ds_repeater(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return false;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X)
		return hdcptx2_ds_rptr_capability(hw_comm);
	else
		return hdcptx1_ds_rptr_capability(hw_comm);
}

static bool hdcptx_is_bksv_valid(struct hdcptx21_core *p_hdcp)
{
	u8 bksv[KSV_SIZE];
	u8 i, count = 0;
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx1_ds_bksv_read(p_hdcp->bind_hdcptx_comm, bksv, KSV_SIZE);

	for (i = 0; i < KSV_SIZE; i++) {
		while (bksv[i] != 0) {
			if (bksv[i] & 1)
				count++;
			bksv[i] >>= 1;
		}
	}
	return count == 20;
}

static void hdcp1x_check_bksv_done(struct hdcptx21_core *p_hdcp)
{
	u8 copp_data1;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	copp_data1 = hdcptx1_ds_cap_status_get(hw_comm);
	HDMITX_DEBUG_HDCP("%s copp_data1 0x%02x\n", __func__, copp_data1);

	if (copp_data1 & 0x02) {
		hdcptx_stop_work(&p_hdcp->timer_bksv_poll_done);
		hdcptx1_protection_enable(hw_comm, true);
		hdcptx1_intermed_ri_check_enable(hw_comm, 1);
	}
}

static void hdcptx_reset_ksv_fifo(struct hdcptx21_core *p_hdcp)
{
	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	p_hdcp->p_ksv_next = p_hdcp->p_ksv_lists;
}

static bool hdcptx_is_topology_correct(struct hdcptx21_core *p_hdcp)
{
	u8 max_depth = HDCP1X_MAX_DEPTH;
	u8 max_device_count;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_common or NULL private_hdcp struct\n", __func__);
		return false;
	}
	max_device_count = p_hdcp->bind_hdcptx_comm->hdcp_rpt_en ?
		HDCP1X_MAX_TX_DEV_RPT : HDCP1X_MAX_TX_DEV_SRC;

	if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		max_device_count = HDCP2X_MAX_DEV;
		max_depth = HDCP2X_MAX_DEPTH;
	}
	if (p_hdcp->hdcp_topology.max_devs_exceed || p_hdcp->hdcp_topology.max_cas_exceed)
		return false;

	return true;
}

static void hdcptx_get_ds_rcvid_lists(struct hdcptx21_core *p_hdcp, u8 count)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx2_ds_rpt_rcvid_list_read(hw_comm, p_hdcp->p_ksv_next, count, KSV_SIZE);
	p_hdcp->p_ksv_next += count * KSV_SIZE;
}

static void hdcptx_get_ds_rcv_id(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;
	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx2_ds_rcv_id_read(hw_comm, p_hdcp->p_ksv_next);
	p_hdcp->p_ksv_next += KSV_SIZE;
}

static void hdcptx_get_ds_bksv_list(struct hdcptx21_core *p_hdcp)
{
	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}
	hdcptx1_ds_bksv_read(p_hdcp->bind_hdcptx_comm, p_hdcp->p_ksv_next, KSV_SIZE);
	p_hdcp->p_ksv_next += KSV_SIZE;
}

static void hdcptx_assemble_ds_ksv_lists(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
		u8 ds_bstatus[2];
		u8 ds_count;
		u8 ds_depth;

		hdcptx1_bstatus_get(p_hdcp->bind_hdcptx_comm, ds_bstatus);
		ds_count = ds_bstatus[0] & 0x7F;
		ds_depth = ds_bstatus[1] & 0x07;
		hdcptx1_get_ds_ksvlists(hw_comm, &p_hdcp->p_ksv_next, ds_count);
		/*
		 * include the bksv of downstream repeater, add to the
		 * ksv list which will report to upstream
		 */
		hdcptx_get_ds_bksv_list(p_hdcp);
	} else if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		u8 dev_cnt = hdcptx2_rpt_dev_cnt_get(hw_comm);

		hdcptx_get_ds_rcvid_lists(p_hdcp, dev_cnt);
		hdcptx_get_ds_rcv_id(p_hdcp);
	}
}

static bool hdcptx_process_repeater_fail(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL private_hdcp struct\n", __func__);
		return false;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
		u8 ds_bstatus[2];

		hdcptx_get_ds_bksv_list(p_hdcp);

		hdcptx1_bstatus_get(p_hdcp->bind_hdcptx_comm, ds_bstatus);
		if ((ds_bstatus[0] & 0x80) || (ds_bstatus[1] & 0x08)) {
			hdcptx_update_failures(p_hdcp, HDCP_FAIL_TOPOLOGY);
			return false;
		}
		hdcptx_update_failures(p_hdcp, HDCP_FAIL_V);
	} else if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		u8 hdcp_topology;

		hdcp_topology = hdcptx2_topology_get(hw_comm);
		if ((hdcp_topology & 0x04) || (hdcp_topology & 0x08)) {
			hdcptx_update_failures(p_hdcp, HDCP_FAIL_TOPOLOGY);
			return false;
		}
		hdcptx_update_failures(p_hdcp, HDCP_FAIL_READY_TO);
	}
	return true;
}

static void hdcptx_rpt_ready_process(struct hdcptx21_core *p_hdcp, bool ksv_read_status)
{
	struct hdmitx_hw_common *hw_comm;
	bool hdcp_rpt_en;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL hdcp_comm or NULL private_hdcp struct\n", __func__);
		return;
	}
	hdcp_rpt_en = p_hdcp->bind_hdcptx_comm->hdcp_rpt_en;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
	hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
	if (!(p_hdcp->hdcp_state == HDCP_STAT_FAILED ||
	      p_hdcp->hdcp_state == HDCP_STAT_AUTH)) {
		if (!(p_hdcp->hdcp_state == HDCP_STAT_SUCCESS ||
		      p_hdcp->hdcp_state == HDCP_STAT_CSM)) {
			hdcptx_update_failures(p_hdcp, HDCP_FAIL_UNKNOWN);
			return;
		}
	}
	if (!ksv_read_status) {
		hdcptx_topology_update(p_hdcp);
		hdcptx_reset_ksv_fifo(p_hdcp);
		if (!hdcptx_process_repeater_fail(p_hdcp))
			return;
	} else {
		hdcptx_topology_update(p_hdcp);
		if (hdcptx_is_topology_correct(p_hdcp)) {
			hdcptx_assemble_ds_ksv_lists(p_hdcp);
			if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
				/*
				 * if no hdcp1.x or hdcp2.0 legacy devices
				 * downstream, then topo 1
				 */
				mutex_lock(&p_hdcp->stream_type_mutex);
				if (p_hdcp->hdcp_topology.ds_hdcp1x_dev == 0 &&
					p_hdcp->hdcp_topology.ds_hdcp2x_dev == 0) {
					hdcptx22_topo_ctrl(p_hdcp->bind_hdcptx_comm,
						SET_HDCP22_TOPO, 1);
					/* not care if currently in hdmirx channel or not */
					/* if (!hdcptx_need_ctrl_by_upstream(hdcp_rpt_en)) { */
						p_hdcp->csm_message.streamid_type = 1;
						HDMITX_HDCP_INFO("auth with streamid_type = 1\n");
					/* } */
				} else {
					hdcptx22_topo_ctrl(p_hdcp->bind_hdcptx_comm,
						SET_HDCP22_TOPO, 0);
					/*
					 * customer special process: if 4k output && downstream
					 * contain non-hdcp2.2 device, then set stream type 1.
					 * it will cause NTS fail.
					 */
					/* if (is_current_4k_format()) */
						/* p_hdcp->csm_message.streamid_type = 1; */
					/* else */
					p_hdcp->csm_message.streamid_type = 0;
				}
				/* need to propagate the stream type sent by upstream side */
				if (hdcptx_need_ctrl_by_upstream(hdcp_rpt_en)) {
					if (p_hdcp->saved_upstream_type & 0x10) {
						p_hdcp->csm_message.streamid_type =
							p_hdcp->saved_upstream_type & 0xf;
						p_hdcp->saved_upstream_type &= 0xf;
						HDMITX_HDCP_INFO("force upstream type: %d\n",
							p_hdcp->csm_message.streamid_type);
						/* need set to false, so that to re-send */
						p_hdcp->csm_updated = false;
						p_hdcp->csm_msg_sent = false;
					}
				}
				if (p_hdcp->csm_msg_sent) {
					hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
				} else {
					hdcptx_update_state(p_hdcp, HDCP_STAT_CSM);
					if (p_hdcp->csm_valid) {
						p_hdcp->csm_updated = true;
						hdcptx_send_csm_msg(p_hdcp);
						hdcptx2_rpt_smng_xfer_start(hw_comm);
						HDMITX_HDCP_INFO("hdcptx2: send stream type: %d\n",
							p_hdcp->csm_message.streamid_type);
					}
				}
				mutex_unlock(&p_hdcp->stream_type_mutex);
			}
		} else {
			hdcptx_assemble_ds_ksv_lists(p_hdcp);
			hdcptx_update_failures(p_hdcp, HDCP_FAIL_TOPOLOGY);
			return;
		}
	}
	p_hdcp->rpt_ready = true;
	HDMITX_HDCP_INFO("%s[%d] rpt_ready %d\n", __func__, __LINE__,
		p_hdcp->rpt_ready);
}

static void hdcptx_notify_rpt_info(struct work_struct *work)
{
	unsigned int ksv_bytes = 0;
	unsigned int i = 0;
	unsigned int j = 0;
	struct hdcptx21_core *p_hdcp = container_of((struct delayed_work *)work,
		struct hdcptx21_core, ksv_notify_wk);
	struct hdcp_topo_t *topo = &p_hdcp->hdcp_topology;
	/* hdcp_topo info transferred to upstream, 1.4 & 2.2 */
	struct hdcp_topo_s hdcp_topo;
	struct hdcptx_common *hdcp_comm = NULL;
	bool hdcp_rpt_en = false;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL hdcp_comm or NULL private_hdcp struct\n", __func__);
		return;
	}
	hdcp_comm = p_hdcp->bind_hdcptx_comm;
	hdcp_rpt_en = hdcp_comm->hdcp_rpt_en;
	/*
	 * note: need calculate the topo info for hdcp repeater
	 * here instead of in hdcptx_topology_update()
	 */
	if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		if (p_hdcp->ds_repeater) {
			/*
			 * include the count/depth of downstream repeater itself.
			 * the rcvid list of downstream repeater will be added to notify
			 * list in hdcptx_assemble_ds_ksv_lists()
			 */
			if (hdcptx_need_ctrl_by_upstream(hdcp_rpt_en)) {
				topo->rp_depth += 1;
				topo->dev_count += 1;
			}
			if (topo->dev_count > HDCP2X_MAX_DEV)
				topo->max_devs_exceed = true;
			if (topo->rp_depth > HDCP2X_MAX_DEPTH)
				topo->max_cas_exceed = true;

			if (topo->max_devs_exceed)
				topo->dev_count = HDCP2X_MAX_DEV;
			if (topo->max_cas_exceed)
				topo->rp_depth = HDCP2X_MAX_DEPTH;
		}
	} else if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X) {
		if (p_hdcp->ds_repeater) {
			u8 max_devices = hdcp_rpt_en ?
				HDCP1X_MAX_TX_DEV_RPT : HDCP1X_MAX_TX_DEV_SRC;
			/*
			 * include the count/depth of downstream repeater itself.
			 * the bksv of downstream repeater will be added to notify
			 * list in hdcptx_assemble_ds_ksv_lists()
			 */
			if (hdcptx_need_ctrl_by_upstream(hdcp_rpt_en)) {
				topo->rp_depth += 1;
				topo->dev_count += 1;
			}
			if (topo->dev_count > max_devices)
				topo->max_devs_exceed = true;
			if (topo->rp_depth > HDCP1X_MAX_DEPTH)
				topo->max_cas_exceed = true;

			if (topo->max_devs_exceed)
				topo->dev_count = max_devices;
			if (topo->max_cas_exceed)
				topo->rp_depth = HDCP1X_MAX_DEPTH;
		}
	}

	memset(&hdcp_topo, 0, sizeof(hdcp_topo));
	hdcp_topo.hdcp_ver = p_hdcp->hdcp_type;
	HDMITX_DEBUG_HDCP("hdcp_type: %d\n", p_hdcp->hdcp_type);
	hdcp_topo.depth = p_hdcp->hdcp_topology.rp_depth;
	hdcp_topo.dev_cnt = p_hdcp->hdcp_topology.dev_count;
	if (en_fake_rcv_id) {
		/* memcpy(p_hdcp->p_ksv_next, fake_rcv_id, ARRAY_SIZE(fake_rcv_id)); */
		/* p_hdcp->p_ksv_next += ARRAY_SIZE(fake_rcv_id); */
		/* hdcp_topo.dev_cnt += 1; */
	}
	hdcp_topo.max_cascade_exceeded = p_hdcp->hdcp_topology.max_cas_exceed;
	hdcp_topo.max_devs_exceeded = p_hdcp->hdcp_topology.max_devs_exceed;
	hdcp_topo.hdcp1_dev_ds = p_hdcp->hdcp_topology.ds_hdcp1x_dev;
	hdcp_topo.hdcp2_dev_ds = p_hdcp->hdcp_topology.ds_hdcp2x_dev;
	/* p_hdcp->p_ksv_next - p_hdcp->p_ksv_lists */
	ksv_bytes = hdcp_topo.dev_cnt * 5;
	ksv_bytes = ksv_bytes > ARRAY_SIZE(hdcp_topo.ksv_list) ?
		ARRAY_SIZE(hdcp_topo.ksv_list) : ksv_bytes;
	memcpy(hdcp_topo.ksv_list, p_hdcp->p_ksv_lists, ksv_bytes);
	HDMITX_DEBUG_HDCP("%s depth:[%d] cnt:[%d] ksv_bytes:[%d] max_cas: [%d], max_dev: [%d]\n",
		__func__, hdcp_topo.depth, hdcp_topo.dev_cnt, ksv_bytes,
		hdcp_topo.max_cascade_exceeded, hdcp_topo.max_devs_exceeded);
	for (i = 0; i < ksv_bytes / 5; i++) {
		HDMITX_DEBUG_HDCP("ksv list[%d]: ", i);
		for (j = 0; j < 5; j++)
			HDMITX_DEBUG_HDCP("%02x\n", hdcp_topo.ksv_list[5 * i + j]);
		HDMITX_DEBUG_HDCP("\n");
	}
	if (p_hdcp->bind_hdcptx_comm->send_event)
		p_hdcp->bind_hdcptx_comm->send_event(p_hdcp->bind_hdcptx_comm->event_mgr,
			TX_KSVLIST, &hdcp_topo);
}

static void hdcptx_req_reauth_whandler(struct work_struct *work)
{
	struct hdcptx21_core *p_hdcp = container_of((struct delayed_work *)work,
			struct hdcptx21_core, req_reauth_wk);
	struct hdcptx_common *hdcptx_comm = NULL;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_common or NULL private_hdcp struct\n", __func__);
		return;
	}
	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	/* once receive hdcp auth from upstream side, cancel timeout */
	cancel_delayed_work(&p_hdcp->work_up_hdcp_timeout);
	/* if signal not ready, means hdmitx is setting mode, delay 1S */
	/* note: for CTS, it should not delay */
	if (hdcptx_comm->suspend_flag) {
		HDMITX_HDCP_INFO("suspend, no need re-auth\n");
		return;
	}
	if (!hdcptx_comm->hpd_state) {
		HDMITX_HDCP_INFO("hdmitx hpd low, no need re-auth\n");
		return;
	}
	if (!hdcptx_comm->ready) {
		schedule_delayed_work(&p_hdcp->req_reauth_wk, msecs_to_jiffies(1000));
		HDMITX_HDCP_INFO("hdmitx signal not done, delay hdcp re-auth\n");
		return;
	}
	/* firstly need to disable current hdcp auth */
	/*
	 * set avmute, wait for sink side action, and then
	 * stop hdcp, at last clear avmute. to prevent TV
	 * display abnormal when detect signal from encryption
	 * to un-encryption.
	 * hdcp_reauth_dbg == 4 is only for debug purpose
	 */
	if (hdcp_reauth_dbg == 1) {
		/* before re-auth, do both video mute + avmute */
		if (hdcptx_comm->video_mute_op)
			hdcptx_comm->video_mute_op(hdcptx_comm->bind_hw_comm,
				0, VIDEO_MUTE_PATH_3);
		if (hdcptx_comm->avmute_op)
			hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
				SET_AVMUTE, AVMUTE_PATH_2);
		msleep_interruptible(avmute_ms);
		hdmitx21_disable_hdcp(p_hdcp);
		if (hdcptx_comm->video_mute_op)
			hdcptx_comm->video_mute_op(hdcptx_comm->bind_hw_comm,
				1, VIDEO_MUTE_PATH_3);
		/* msleep_interruptible(vid_mute_ms); */
		if (hdcptx_comm->avmute_op)
			hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
				CLR_AVMUTE, AVMUTE_PATH_2);
	} else if (hdcp_reauth_dbg == 4) {
		if (hdcptx_comm->hdcp_mode) {
			if (p_hdcp->req_reauth_ver == 0 ||
				p_hdcp->req_reauth_ver == hdcptx_comm->hdcp_mode) {
				HDMITX_HDCP_INFO("topology not changed, no need hdcp re-auth\n");
				schedule_delayed_work(&p_hdcp->ksv_notify_wk, 0);
				return;
			}
		}
		if (hdcptx_comm->video_mute_op)
			hdcptx_comm->video_mute_op(hdcptx_comm->bind_hw_comm,
				0, VIDEO_MUTE_PATH_3);
		mdelay(20);

		if (hdcptx_comm->avmute_op)
			hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
				SET_AVMUTE, AVMUTE_PATH_2);
		msleep_interruptible(avmute_ms);
		hdmitx21_disable_hdcp(p_hdcp);
		if (hdcptx_comm->video_mute_op)
			hdcptx_comm->video_mute_op(hdcptx_comm->bind_hw_comm,
				1, VIDEO_MUTE_PATH_3);
		msleep_interruptible(vid_mute_ms);
		if (hdcptx_comm->avmute_op)
			hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
				CLR_AVMUTE, AVMUTE_PATH_2);
	}
	if (p_hdcp->req_reauth_ver == 0) {
		/* auto mode, need to use ds hdcp version */
		hdmitx21_enable_hdcp(p_hdcp);
	} else if (p_hdcp->req_reauth_ver == 1) {
		/* force hdcp1.x mode */
		mutex_lock(&p_hdcp->hdcptx_auth_mutex);
		if (get_hdcptx_lstore(hdcptx_comm, HDCP_VER_HDCP1X)) {
			hdcptx_comm->hdcp_mode = 1;
			hdcptx_mode_set(p_hdcp, 1);
		} else {
			hdcptx_comm->hdcp_mode = 0;
		}
		mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
	} else if (p_hdcp->req_reauth_ver == 2) {
		/* force hdcp2.x mode */
		mutex_lock(&p_hdcp->hdcptx_auth_mutex);
		if (!hdcptx_comm->dw_hdcp22_cap) {
			if (hdcptx_comm->hdcptx_api->get_hdcprx_ver(hdcptx_comm) ==
				HDCP_VER_HDCP2X)
				hdcptx_comm->dw_hdcp22_cap = true;
		}
		if (get_hdcptx_lstore(hdcptx_comm, HDCP_VER_HDCP2X) &&
			hdcptx_comm->dw_hdcp22_cap) {
			hdcptx_comm->hdcp_mode = 2;
			hdcptx_mode_set(p_hdcp, 2);
		} else {
			hdcptx_comm->hdcp_mode = 0;
		}
		mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
	}
}

void hdmitx21_rst_stream_type(struct hdcptx21_core *p_hdcp)
{
	if (!p_hdcp)
		return;
	p_hdcp->csm_message.streamid_type = p_hdcp->def_stream_type;
}

static void hdcp_stream_mute_whandler(struct work_struct *work)
{
	struct hdcptx21_core *p_hdcp = container_of((struct delayed_work *)work,
		struct hdcptx21_core, stream_mute_wk);
	struct hdcptx_common *hdcptx_comm = NULL;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp_private instance\n", __func__);
		return;
	}
	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	/* not care race condition, use the last mute status */
	if (hdcptx_comm->video_mute_op)
		hdcptx_comm->video_mute_op(hdcptx_comm->bind_hw_comm,
			!p_hdcp->stream_mute, VIDEO_MUTE_PATH_2);
	if (hdcptx_comm->audio_mute_op)
		hdcptx_comm->audio_mute_op(hdcptx_comm->bind_tx_comm,
			!p_hdcp->stream_mute, AUDIO_MUTE_PATH_3);
}

/*
 * note that if hdcp is not enabled currently,
 * (as hdcp disabled somehow, e.g. hdmirx request
 * re-auth, but hdmitx suddenly disconnected),
 * should exit the propagate this time, just save
 * the stream type.
 */
static void hdmitx_propagate_stream_type(struct work_struct *work)
{
	struct hdcptx21_core *p_hdcp = container_of((struct delayed_work *)work,
		struct hdcptx21_core, stream_type_wk);
	u8 update_scene = 0;
	u8 upstream_type = 0;
	u8 cur_content_type = 0;
	bool ds_repeater = false;
	struct hdcptx_common *hdcp_comm = NULL;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL hdcp_comm or NULL hdcp_private instance\n", __func__);
		return;
	}
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcp_comm = p_hdcp->bind_hdcptx_comm;
	update_scene = p_hdcp->rx_update_flag & 0xf0;
	upstream_type = p_hdcp->rx_update_flag & 0xf;

	/* if signal not ready, should not propagate stream type */
	mutex_lock(&p_hdcp->stream_type_mutex);
	if (update_scene == STREAMTYPE_UPDATE) {
		/* update upstream type firstly */
		p_hdcp->saved_upstream_type = 0x10 | upstream_type;
		if (hdcp_comm->suspend_flag) {
			HDMITX_HDCP_INFO("%s, suspend, no need propagate stream type\n", __func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		if (!hdcp_comm->hpd_state) {
			HDMITX_HDCP_INFO("%s, hdmitx hpd low, no need propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		if (!hdcp_comm->ready) {
			HDMITX_HDCP_INFO("%s, hdmitx signal not done, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		/* make sure hdcp is enabled */
		if (hdmitx21_get_hdcptx_mode(p_hdcp) == 0) {
			HDMITX_HDCP_INFO("%s, hdcp disabled, no need propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		ds_repeater = hdcptx_query_ds_repeater(p_hdcp);
		if (!ds_repeater || p_hdcp->hdcp_type != HDCP_VER_HDCP2X) {
			HDMITX_HDCP_INFO("[%d] not propagate stream type, ds_rpt:%d, ds_hdcp:%d\n",
				update_scene, ds_repeater, p_hdcp->hdcp_type);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		/* if downstream connect repeater, then propagate stream id to downstream */
		cur_content_type = p_hdcp->csm_message.streamid_type & 0x00FF;
		/*
		 * if current stream type not consistent with upstream,
		 * re-auth with new stream type notified by upstream,
		 * hdcp re-auth version is req_reauth_ver
		 */
		if (upstream_type != cur_content_type) {
			p_hdcp->csm_message.streamid_type =
				(p_hdcp->csm_message.streamid_type & 0xFF00) |
				upstream_type;
			HDMITX_HDCP_INFO("case[%d] stream type change from %d to %d\n",
				update_scene, cur_content_type, upstream_type);
			if (p_hdcp->cont_smng_method == 0) {
				p_hdcp->csm_updated = true;
				hdcptx_update_csm(p_hdcp);
				hdcptx2_rpt_smng_xfer_start(hw_comm);
			} else if (p_hdcp->cont_smng_method == 1) {
				schedule_delayed_work(&p_hdcp->req_reauth_wk, 0);
			}
		}
	} else if (update_scene == UPSTREAM_INACTIVE) {
		/* update upstream type firstly */
		p_hdcp->saved_upstream_type = 0;
		if (hdcp_comm->suspend_flag) {
			HDMITX_HDCP_INFO("%s, exit hdmirx, suspend, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		if (!hdcp_comm->hpd_state) {
			HDMITX_HDCP_INFO("%s, exit hdmirx, hpd low, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		if (!hdcp_comm->ready) {
			HDMITX_HDCP_INFO("%s, exit hdmirx, tx unready, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}

		/*
		 * when switch from hdmirx channel to hdmitx home
		 * need to start hdcp auth if it's not enabled
		 */
		if (hdmitx21_get_hdcptx_mode(p_hdcp) == 0) {
			HDMITX_HDCP_INFO("%s, exit hdmirx, need to enable hdcp\n", __func__);
			hdmitx21_enable_hdcp(p_hdcp);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		ds_repeater = hdcptx_query_ds_repeater(p_hdcp);
		if (!ds_repeater || p_hdcp->hdcp_type != HDCP_VER_HDCP2X) {
			HDMITX_HDCP_INFO("[%d] not propagate stream type, ds_rpt:%d, ds_hdcp:%d\n",
				update_scene, ds_repeater, p_hdcp->hdcp_type);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		/*
		 * decide stream type to be sent according to
		 * downstream topology & current hdmitx mode
		 */
		if (p_hdcp->hdcp_topology.ds_hdcp1x_dev == 0 &&
			p_hdcp->hdcp_topology.ds_hdcp2x_dev == 0) {
			cur_content_type = 1;
		} else {
			/*
			 * customer special process: if 4k output && downstream
			 * contain non-hdcp2.2 device, then set stream type 1.
			 * it will cause NTS fail.
			 */
			/* if (is_current_4k_format()) */
				/* cur_content_type = 1; */
			/* else */
			cur_content_type = 0;
		}

		/*
		 * if current stream type not consistent with
		 * that to be sent, then send new stream management
		 */
		if ((p_hdcp->csm_message.streamid_type & 0xFF) != cur_content_type) {
			p_hdcp->csm_message.streamid_type =
				(p_hdcp->csm_message.streamid_type & 0xFF00) |
				cur_content_type;
			HDMITX_HDCP_INFO("case[%d] stream type change from %d to %d\n",
				update_scene, upstream_type, cur_content_type);
			if (p_hdcp->cont_smng_method == 0) {
				p_hdcp->csm_updated = true;
				hdcptx_update_csm(p_hdcp);
				hdcptx2_rpt_smng_xfer_start(hw_comm);
			} else if (p_hdcp->cont_smng_method == 1) {
				schedule_delayed_work(&p_hdcp->req_reauth_wk, 0);
			}
		}
	} else if (update_scene == UPSTREAM_ACTIVE) {
		/* update upstream type firstly */
		p_hdcp->saved_upstream_type = 0x10 | upstream_type;
		if (hdcp_comm->suspend_flag) {
			HDMITX_HDCP_INFO("%s, enter hdmirx, suspend, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		if (!hdcp_comm->hpd_state) {
			HDMITX_HDCP_INFO("%s, enter hdmirx, hpd low, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		if (!hdcp_comm->ready) {
			HDMITX_HDCP_INFO("%s, enter rx, tx unready, not propagate stream type\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}

		/* make sure hdcp is enabled */
		if (hdmitx21_get_hdcptx_mode(p_hdcp) == 0) {
			HDMITX_HDCP_INFO("%s, hdcp disabled, no need propagate stream type2\n",
				__func__);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		ds_repeater = hdcptx_query_ds_repeater(p_hdcp);
		if (!ds_repeater || p_hdcp->hdcp_type != HDCP_VER_HDCP2X) {
			HDMITX_HDCP_INFO("[%d] not propagate stream type, ds_rpt:%d, ds_hdcp:%d\n",
				update_scene, ds_repeater, p_hdcp->hdcp_type);
			mutex_unlock(&p_hdcp->stream_type_mutex);
			return;
		}
		cur_content_type = p_hdcp->csm_message.streamid_type & 0x00FF;
		/*
		 * if current stream type not consistent with upstream,
		 * re-auth with new stream type notified by upstream,
		 */
		if (upstream_type != cur_content_type) {
			p_hdcp->csm_message.streamid_type =
				(p_hdcp->csm_message.streamid_type & 0xFF00) |
				upstream_type;
			HDMITX_HDCP_INFO("case[%d] stream type change from %d to %d\n",
				update_scene, cur_content_type, upstream_type);
			if (p_hdcp->cont_smng_method == 0) {
				p_hdcp->csm_updated = true;
				hdcptx_update_csm(p_hdcp);
				hdcptx2_rpt_smng_xfer_start(hw_comm);
			} else {
				schedule_delayed_work(&p_hdcp->req_reauth_wk, 0);
			}
		}
	}
	mutex_unlock(&p_hdcp->stream_type_mutex);
}

/* note: it maybe used in timer */
static u8 hdcptx_reauth_request(void *hdcptx_priv, u8 hdcp_version)
{
	u8 upstream_type = 0;
	u8 update_scene = 0;
	struct hdcptx21_core *p_hdcp;

	if (!hdcptx_priv) {
		HDMITX_ERROR("%s NULL hdcp_private instance\n", __func__);
		return 0;
	}
	p_hdcp = hdcptx_priv;

	HDMITX_HDCP_INFO("%s[%d] hdcp_ver 0x%x\n", __func__, __LINE__, hdcp_version);

	/* bit7~4: smng type notify, bit3~0: hdcp ver, 0:auto, 1:hdcp14, 2:hdcp22 */
	p_hdcp->rx_update_flag = hdcp_version;
	update_scene = hdcp_version & 0xf0;
	if (update_scene == 0x0) {
		/* first re-auth */
		hdcp_version &= 0xF;
		if (hdcp_version != 0 &&
			hdcp_version != 1 &&
			hdcp_version != 2)
			return 0;

		/*
		 * unmute for stream type:
		 * there are some special source devices, firstly do
		 * hdcp2.2 auth with hdmirx side and stream type 1,
		 * if hdmitx side connect hdcp1.4 TV, will do
		 * video/audio mute to block content stream.
		 * but then the source device switch to hdcp1.4 auth,
		 * hdmitx side should clear the video/audio mute
		 * for this case.
		 */
		if (p_hdcp->stream_mute) {
			p_hdcp->stream_mute = false;
			schedule_delayed_work(&p_hdcp->stream_mute_wk, 0);
		}
		p_hdcp->req_reauth_ver = hdcp_version;
		/* recovery default streamid_type, by default stream type = 0 */
		/* hdmitx21_rst_stream_type(p_hdcp); */
		schedule_delayed_work(&p_hdcp->req_reauth_wk, 0);
	} else if (update_scene == STREAMTYPE_UPDATE) {
		/* step1: mute if necessary */
		upstream_type = hdcp_version & 0xF;
		if (upstream_type == 1) {
			if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X ||
				p_hdcp->hdcp_topology.ds_hdcp1x_dev ||
				p_hdcp->hdcp_topology.ds_hdcp2x_dev) {
				/* this mute operation should have the highest priority */
				p_hdcp->stream_mute = true;
				schedule_delayed_work(&p_hdcp->stream_mute_wk, 0);
				HDMITX_HDCP_INFO("block stream to ds as upstream type = 1\n");
			}
		} else {
			/* this unmute operation should have the lowest priority */
			p_hdcp->stream_mute = false;
			schedule_delayed_work(&p_hdcp->stream_mute_wk, 0);
			HDMITX_DEBUG_HDCP("non-block stream to ds as upstream type = 0\n");
		}
		/*
		 * streamtype_dbg:
		 * 0: if ds is hdcp22 repeater, then propagate stream type
		 * 1: force to not re-auth, for debug
		 */
		if (streamtype_dbg == 1)
			return 0;

		/* step2: propagate upstream type to downstream */
		schedule_delayed_work(&p_hdcp->stream_type_wk, 0);
	} else if (update_scene == UPSTREAM_INACTIVE) {
		/* step1: unmute */
		p_hdcp->stream_mute = false;
		schedule_delayed_work(&p_hdcp->stream_mute_wk, 0);
		HDMITX_DEBUG_HDCP("upstream source inactive now, unmute\n");
		/* step2: set stream type as NTS requirement */
		schedule_delayed_work(&p_hdcp->stream_type_wk, 0);
	} else if (update_scene == UPSTREAM_ACTIVE) {
		/* almost the same as that of STREAMTYPE_UPDATE */
		upstream_type = hdcp_version & 0xF;
		/*
		 * case1: hdmirx channel->home->back to hdmirx channel:
		 * hdmirx will notify without request reauth
		 * if previous stream type is 1 and downstream contains
		 * non-hdcp2.2 compliance devices, then mute again
		 * case2: hdmirx input source hotplug/switch input, hdmirx
		 * port will close->open: hdmirx will request reauth
		 */
		/* step1: mute if needed */
		if (upstream_type == 1) {
			if (p_hdcp->hdcp_type == HDCP_VER_HDCP1X ||
				p_hdcp->hdcp_topology.ds_hdcp1x_dev ||
				p_hdcp->hdcp_topology.ds_hdcp2x_dev) {
				/* this mute operation should have the highest priority */
				p_hdcp->stream_mute = true;
				schedule_delayed_work(&p_hdcp->stream_mute_wk, 0);
				HDMITX_DEBUG_HDCP("[2]block stream to ds as upstream type = 1\n");
			}
		} else {
			/*
			 * no need, UPSTREAM_INACTIVE/UPSTREAM_ACTIVE should be in pair
			 * except enter hdmirx input the first time(upstream_type = 0).
			 * and it's already unmute when notify UPSTREAM_INACTIVE
			 */
			/* this unmute operation should have the lowest priority */
			/* p_hdcp->stream_mute = false; */
			/* schedule_delayed_work(&p_hdcp->stream_mute_wk, 0); */
			/* pr_hdcp_info(L_2, "[2]non-block stream as upstream type = 0\n"); */
		}
		/* step2: propagate upstream type to downstream */
		schedule_delayed_work(&p_hdcp->stream_type_wk, 0);
	}
	return 1;
}

void hdcp1x_process_intr(void *hdcptx_instance, u8 intr_reg)
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;
	struct hdmitx_hw_common *hw_comm;
	u8 hdcp1xcoppst, hdcp1xauthintst;
	u16 prime_ri;
	u8 bcaps_status;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	/* 0x63d */
	hdcp1xauthintst = intr_reg;
	/* 0x629 */
	hdcp1xcoppst = hdcptx1_copp_status_get(hw_comm);
	/* 0x222 0x223 */
	prime_ri = hdcptx1_get_prime_ri(p_hdcp->bind_hdcptx_comm);
	HDMITX_DEBUG_HDCP("%s[%d] hdcp1xauthintst 0x%x hdcp1xcoppst 0x%x Ri 0x%x\n",
			__func__, __LINE__, hdcp1xauthintst, hdcp1xcoppst, prime_ri);
	if ((hdcp1xauthintst & BIT_TPI_INTR_ST0_BKSV_ERR) ||
		(hdcp1xauthintst & BIT_TPI_INTR_ST0_BKSV_BCAPS_ERR))
		hdcptx_update_failures(p_hdcp, HDCP_FAIL_BKSV_RXID);
	if (hdcp1xauthintst & BIT_TPI_INTR_ST0_BKSV_BCAPS_DONE) {
		p_hdcp->update_topology = false;
		p_hdcp->update_topo_state = false;
		hdcp1x_check_bksv_done(p_hdcp);
	}
	if (hdcp1xauthintst & BIT_TPI_INTR_ST0_REAUTH_RI_MISMATCH) {
		p_hdcp->ds_repeater = false;
		switch (hdcp1xcoppst & (0x80 | 0x40)) {
		case 0x00:
			break;
		case 0x40:
			/* first part done */
			if (!hdcptx_query_ds_repeater(p_hdcp)) {
				p_hdcp->ds_repeater = false;
				/* R0 == R0' */
				hdcptx_authenticated_handle(p_hdcp);
				/* ds is receiver case */
				schedule_delayed_work(&p_hdcp->ksv_notify_wk, 0);
			} else {
				p_hdcp->ds_repeater = true;
				p_hdcp->ds_auth = true;
				p_hdcp->update_topology = true;
				hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
				hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_hdcp_rpt_auth,
					HDCP_DS_KSVLIST_RETRY_TIMER, 0);
			}
			/* clear fail reason after passed */
			p_hdcp->fail_reason = HDCP_FAIL_NONE;
			break;
		case(0x80 | 0x40):
			/* second part done */
			hdcptx_encryption_update(p_hdcp, true);
			/* g_prot secure -- downstream is repeater */
			p_hdcp->ds_repeater = true;
			p_hdcp->hdcp14_second_part_pass = true;
			HDMITX_HDCP_INFO("%s[%d] ds_repeater %d  rpt_ready %d\n",
				__func__, __LINE__,
				p_hdcp->ds_repeater, p_hdcp->rpt_ready);
			if (p_hdcp->rpt_ready) {
				p_hdcp->update_topo_state = false;
				hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
				/*
				 * ds is repeater case
				 * if set upstream READY for ksv list even V' invalid,
				 * it will fail hdcp1.4 repeater CTS 3C-II-05.
				 * only can notify upstream to set READY after
				 * downstream side auth pass with downstream repeater
				 */
				schedule_delayed_work(&p_hdcp->ksv_notify_wk, 0);
			} else {
				p_hdcp->update_topo_state = true;
			}
			hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
			break;
		default:
			break;
		}
		switch (hdcptx1_ksv_v_get(hw_comm) & 0xc0) {
		case 0xc0:
			HDMITX_HDCP_INFO("hdcptx1: rx auth is pass and rx repeater auth begin\n");
			break;
		case 0x80:
			HDMITX_HDCP_INFO("hdcptx1: rx all auth is pass\n");
			break;
		case 0x40:
			HDMITX_HDCP_INFO("hdcptx1: rx auth is error\n");
			break;
		case 0x00:
		default:
			HDMITX_HDCP_INFO("hdcptx1: rx auth start again or ddc_gpu_tpi_granted\n");
			break;
		}
	}
	if (hdcp1xauthintst & BIT_TPI_INTR_ST0_REESTABLISH) {
		switch (hdcp1xcoppst & 0x30) {
		case 0x00:
		case 0x30:
			HDMITX_HDCP_INFO("hdcptx1: link normal or rsvd\n");
			break;
		case 0x10:
		case 0x20:
			HDMITX_HDCP_INFO("hdcptx1: link lost or reneg\n");
			hdcptx_update_failures(p_hdcp, (hdcp1xcoppst & 0x08));
			break;
		default:
			break;
		}
	}

	hdcptx1_bcaps_get(hw_comm, &bcaps_status);
	if (bcaps_status & 0x20) {
		hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
		hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
		hdcptx_topology_update(p_hdcp);
		if (!hdcptx_is_topology_correct(p_hdcp)) {
			hdcptx_update_failures(p_hdcp, HDCP_FAIL_TOPOLOGY);
			schedule_delayed_work(&p_hdcp->ksv_notify_wk, 0);
			return;
		}
	}

	if (hdcp1x_ds_ksv_fifo_ready(hdcp1xauthintst) || p_hdcp->hdcp14_second_part_pass) {
		if (p_hdcp->update_topology) {
			hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
			hdcptx_rpt_ready_process(p_hdcp, true);
			p_hdcp->update_topology = false;
			p_hdcp->update_topo_state = true;
			HDMITX_DEBUG_HDCP("%s[%d] update_topo_state %d\n", __func__,
				__LINE__, p_hdcp->update_topo_state);
			if (p_hdcp->update_topo_state) {
				p_hdcp->update_topo_state = false;
				hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
			}
			/*
			 * ds is repeater case, 1.only can notify upstream to set READY
			 * after second part succeed, otherwise 3C-II-05 will fail;
			 * 2.but for 1.4 repeater 3B-01b:Regular procedure With Repeater
			 * - DEVICE_COUNT=0, second part comes first before ksv fifo
			 * ready, here need to notify upstream side to update topo info
			 * 3.hdcp1.4 repeat 3C-II-06~09, still need to notify topo
			 * info to upstream side even if topo info exceed the maximum
			 */
			if (p_hdcp->hdcp14_second_part_pass ||
				p_hdcp->hdcp_topology.max_cas_exceed ||
				p_hdcp->hdcp_topology.max_devs_exceed)
				schedule_delayed_work(&p_hdcp->ksv_notify_wk, 0);
		}
	}
}

const char *msg1_info[] = {
	"ro_rpt_rcvid_changed",
	"ro_rpt_smng_changed",
	"ro_ake_sent_rcvd",
	"ro_ske_sent_rcvd",
	"ro_rpt_rcvid_xfer_done",
	"ro_rpt_smng_xfer_done",
	"ro_cert_sent_rcvd",
	"ro_gp3",
};

const char *msg2_info[] = {
	"ro_km_sent_rcvd",
	"ro_ekhkm_sent_rcvd",
	"ro_h_sent_rcvd",
	"ro_pair_sent_rcvd",
	"ro_lc_sent_rcvd",
	"ro_l_sent_rcvd",
	"ro_vack_sent_rcvd",
	"ro_mack_sent_rcvd",
};

#define MAX_SMNG_TIMES 15
void hdcp2x_process_intr(void *hdcptx_instance, u8 int_reg[])
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;
	int i;
	/* 0x803 auth status */
	u8 cp2tx_intr0_st = int_reg[0];
	/* 0x804 msg status */
	u8 cp2tx_intr1_st = int_reg[1];
	/* 0x805 */
	u8 cp2tx_intr2_st = int_reg[2];
	/* 0x806 */
	/* u8 cp2tx_intr3_st = int_reg[3]; */
	/* 0x80d */
	u8 cp2tx_state;
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	cp2tx_state = hdcp2x_get_state_st(hw_comm);
	HDMITX_DEBUG_HDCP("%s[%d] 0x%x 0x%x 0x%x 0x%x 0x%x\n", __func__, __LINE__,
		int_reg[0], int_reg[1], int_reg[2], int_reg[3], cp2tx_state);

	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_AUTH_DONE) {
		/* intr0 bit7 and bit0 needs to be 1, then start smng xfer */
		/* otherwise the 1B-09 will fail */
		/* if csm already update by upstream, don't transfer once more */
		/* mutex_lock(&p_hdcp->stream_type_mutex); */
		if ((cp2tx_intr0_st & BIT_CP2TX_INTR0_POLL_INTERVAL) &&
			p_hdcp->ds_repeater &&
			!p_hdcp->csm_updated) {
			p_hdcp->csm_updated = true;
			hdcptx_update_csm(p_hdcp);
			hdcptx2_rpt_smng_xfer_start(hw_comm);
		}
		/* mutex_unlock(&p_hdcp->stream_type_mutex); */
		if (hdcptx2_auth_status(hw_comm)) {
			if (!hdcptx_query_ds_repeater(p_hdcp)) {
				hdcptx_authenticated_handle(p_hdcp);
				/* ds is receiver case */
				schedule_delayed_work(&p_hdcp->ksv_notify_wk,
					msecs_to_jiffies(notify_delay_ms));
			} else {
				hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
				hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
				HDMITX_HDCP_INFO("hdcptx2: auth done\n");
			}
		}
		/* clear fail reason after passed */
		p_hdcp->fail_reason = HDCP_FAIL_NONE;
	}
	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_AUTH_FAIL) {
		hdcp2x_auth_stop(p_hdcp);
		hdcptx_update_failures(p_hdcp, p_hdcp->ds_repeater);
	}
	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_RPT_READY_CHANGE) {
		p_hdcp->ds_repeater = true;
		HDMITX_HDCP_INFO("hdcptx2: repeater ready\n");
	}
	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_REAUTH_REQ) {
		HDMITX_HDCP_INFO("hdcptx2: reauth req from ds device\n");
		/*
		 * need to re-init flag, so that to send stream type
		 * management message after re-auth done
		 */
		p_hdcp->csm_msg_sent = false;
		p_hdcp->csm_updated = false;
		p_hdcp->hdcp14_second_part_pass = false;
		/* reset ksv fifo pointer when re-auth */
		hdcptx_reset_ksv_fifo(p_hdcp);
		hdcp2x_reauth_start(p_hdcp);
		/* only needed on customer board for hdcp re-auth filter */
		/* hdcp_reauth_req = 1; */
	}

	for (i = 0; i < 8; i++) {
		if (cp2tx_intr1_st & (1 << i))
			HDMITX_HDCP_INFO("%s", msg1_info[i]);
	}
	for (i = 0; i < 8; i++) {
		if (cp2tx_intr2_st & (1 << i))
			HDMITX_HDCP_INFO("%s", msg2_info[i]);
	}

	if (cp2tx_intr1_st & BIT_CP2TX_INTR1_RPT_RCVID_CHANGED) {
		HDMITX_HDCP_INFO("hdcptx2: rcv_id changed");
		hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
		hdcptx_rpt_ready_process(p_hdcp, true);
		/* ds is repeater case */
		schedule_delayed_work(&p_hdcp->ksv_notify_wk, msecs_to_jiffies(notify_delay_ms));
	}
	/* BIT__HDCP2X_INTR0__AKE_SEND */
	if (cp2tx_intr1_st & BIT(2))
		p_hdcp->reauth_ignored = true;
	/* BIT__HDCP2X_INTR0__RPTR_SMNG_TRANS_DONE */
	if (cp2tx_intr1_st & BIT(5))
		hdcptx_update_state(p_hdcp, HDCP_STAT_SUCCESS);
	/* BIT__HDCP2X_INTR0__CERT_RECV */
	if (cp2tx_intr1_st & BIT(6))
		p_hdcp->reauth_ignored = false;

	/* BIT__HDCP2X_INTR0__SKE_SEND */
	if (cp2tx_intr1_st & BIT(3)) {
		p_hdcp->reauth_ignored = false;
		p_hdcp->smng_times = 0;
		if (hdcptx_query_ds_repeater(p_hdcp)) {
			/* down stream is a hdcp2.2 repeater */
			p_hdcp->ds_repeater = true;
			p_hdcp->ds_auth = true;
			hdcptx_encryption_update(p_hdcp, true);
			hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
			hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_hdcp_rpt_auth,
				HDCP_RCVIDLIST_CHECK_TIMER, 0);
			/* update csm later, after got repeater topo info */
			/* hdcptx_check_ds_csm_status(p_hdcp); */
		} else {
			p_hdcp->ds_repeater = false;
		}
	}
	/* if (cp2tx_intr3_st & BIT(4))
	 *	;
	 */
	if (cp2tx_intr0_st & BIT(3)) {
		if (p_hdcp->cont_smng_method == 0) {
			/*
			 * Samsung Frame TV can't handle single RepeaterAuth_Stream_Manage message
			 * ( with content stream type different with previous stream type), and will
			 * cause M' hash fail.
			 * CTS will fail when retry directly, so send the smng times, the max times
			 * is 15 for safe, about 10 times will pass
			 */
			if (p_hdcp->smng_times < MAX_SMNG_TIMES) {
				p_hdcp->smng_times++;
				p_hdcp->csm_updated = true;
				hdcptx_update_csm(p_hdcp);
				hdcptx2_rpt_smng_xfer_start(hw_comm);
				HDMITX_HDCP_INFO("send smng_times %d\n", p_hdcp->smng_times);
			} else {
				p_hdcp->smng_times = 0;
				HDMITX_HDCP_INFO("hdcptx2: M' hash fail, restart auth\n");
				schedule_delayed_work(&p_hdcp->req_reauth_wk,
						msecs_to_jiffies(1000));
			}
		} else {
			schedule_delayed_work(&p_hdcp->req_reauth_wk, 0);
		}
	}
}

static void hdcp1x_auth_start(struct hdcptx21_core *p_hdcp)
{
	bool key_valid;
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	HDMITX_DEBUG_HDCP("%s[%d]\n", __func__, __LINE__);
	p_hdcp->hdcp_type = HDCP_VER_HDCP1X;
	hdcptx_update_state(p_hdcp, HDCP_STAT_AUTH);
	hdcptx1_encryption_update(hw_comm, false);

	if (!p_hdcp->bind_hdcptx_comm->hdcp14_key_loaded) {
		key_valid = hdcptx1_load_key(hw_comm);
		if (!key_valid)
			HDMITX_ERROR("%s: hdcp1.4 key load failed!\n", __func__);
		else
			p_hdcp->bind_hdcptx_comm->hdcp14_key_loaded = true;
	} else {
		HDMITX_DEBUG("%s: hdcp1.4 key already loaded\n", __func__);
	}

	hdcptx1_auth_start(hw_comm);
	hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_bksv_poll_done,
		HDCP_BSKV_CHECK_TIMER, 0);
}

static void hdcp2x_auth_start(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;
	u8 content_type;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	p_hdcp->hdcp_type = HDCP_VER_HDCP2X;
	if (p_hdcp->content_type == HDCP_CONTENT_TYPE_0)
		content_type = 0;
	else if (p_hdcp->content_type == HDCP_CONTENT_TYPE_1)
		content_type = 1;
	else
		content_type = 0xFF;
	HDMITX_DEBUG_HDCP("%s[%d] content_type %d %d\n", __func__, __LINE__,
		p_hdcp->content_type, content_type);

	hdcptx2_src_auth_start(hw_comm, content_type);

	hdcp2x_reauth_start(p_hdcp);
	hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_ddc_check_nak, 100, 200);
	hdcptx_update_state(p_hdcp, HDCP_STAT_AUTH);
}

static enum hdcp_ver_t hdcp_check_ds_hdcp2ver(struct hdcptx21_core *p_hdcp)
{
	enum hdcp_ver_t hdcp_type = HDCP_VER_NONE;
	enum ddc_err_t ddc_err = DDC_ERR_NONE;
	u8 cap_val = 0;
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (p_hdcp->bind_hdcptx_comm && p_hdcp->bind_hdcptx_comm->ddcm_read) {
		ddc_err = p_hdcp->bind_hdcptx_comm->ddcm_read(hw_comm, 0, DDC_HDCP_DEVICE_ADDR,
							REG_DDC_HDCP_VERSION, &cap_val,
							1, TPI_DDC_CMD_SEQUENTIAL_READ);
		if (ddc_err)
			HDMITX_WARNING("hdmitx: ddc read hdcp version failed\n");
	}

	if (ddc_err == DDC_ERR_NONE) {
		if (cap_val == 0x04)
			hdcp_type = HDCP_VER_HDCP2X;
		else
			hdcp_type = HDCP_VER_HDCP1X;
	} else {
		hdcptx_update_failures(p_hdcp, HDCP_FAIL_DDC_NACK);
	}
	return hdcp_type;
}

static void hdcp1x_auth_stop(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx1_auth_stop(hw_comm);
	hdcptx1_protection_enable(hw_comm, false);
	hdcptx_ddc_toggle_sw_tpi(hw_comm);
}

static void hdcp2x_auth_stop(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL hdcp_private instance\n", __func__);
		return;
	}
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx_stop_work(&p_hdcp->timer_ddc_check_nak);
	/*
	 * should always stop auth, otherwise the hw DDC may be
	 * free currently but will transact later,
	 * if do AON_CYP_CTL bit3 reset(DDC Master) during
	 * DDC transaction may pull SCL low.
	 * ddc busy check will add delay for ddc free before
	 * ddc stop
	 */
	hdcptx_ddc_check_busy(hw_comm);
	hdcptx2_auth_stop(hw_comm);
}

static void hdcp_reset_hw(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcptx_init_reg(hw_comm);
	hdcp1x_auth_stop(p_hdcp);
	hdcp2x_auth_stop(p_hdcp);
}

static void hdcptx_send_csm_msg(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (p_hdcp->ds_repeater && p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		p_hdcp->csm_msg_sent = true;
		hdcptx2_csm_send(hw_comm, &p_hdcp->csm_message);
		p_hdcp->csm_message.seq_num_m++;
		if (p_hdcp->csm_message.seq_num_m > 0xFFFFFFUL)
			p_hdcp->csm_message.seq_num_m = 0;
		memcpy(&p_hdcp->prev_csm_message, &p_hdcp->csm_message, sizeof(struct hdcp_csm_t));
	}
	/* don't clear the stream type */
	/* hdmitx21_rst_stream_type(p_hdcp); */
}

static void hdcp2x_validate_csm_msg(struct hdcptx21_core *p_hdcp)
{
	u8 content_type = (u8)(p_hdcp->csm_message.streamid_type & 0x00FF);

	if (content_type == 0x00)
		p_hdcp->content_type = HDCP_CONTENT_TYPE_0;
	else if (content_type == 0x01)
		p_hdcp->content_type = HDCP_CONTENT_TYPE_1;
	else
		p_hdcp->content_type = HDCP_CONTENT_TYPE_NONE;

	if (p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
		if (!p_hdcp->rpt_ready)
			return;
		if (p_hdcp->ds_repeater)
			hdcptx_send_csm_msg(p_hdcp);
	}
}

static void hdcptx_update_csm(struct hdcptx21_core *p_hdcp)
{
	hdcp2x_validate_csm_msg(p_hdcp);
}

static void hdcptx_reset(struct hdcptx21_core *p_hdcp)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	/*!< attached is a repeater or not */
	p_hdcp->ds_repeater = false;
	p_hdcp->update_topology = false;
	p_hdcp->update_topo_state = false;
	p_hdcp->rpt_ready = false;
	p_hdcp->reauth_ignored = false;
	p_hdcp->csm_message.seq_num_m = 0;
	p_hdcp->hdcp_type = HDCP_VER_NONE;
	p_hdcp->hdcp_state = HDCP_STAT_NONE;
	p_hdcp->csm_valid = true;
	p_hdcp->csm_msg_sent = false;
	p_hdcp->csm_updated = false;
	p_hdcp->hdcp14_second_part_pass = false;
	/* recovery default streamid_type, by default stream type = 0 */
	hdmitx21_rst_stream_type(p_hdcp);

	hdcptx_stop_work(&p_hdcp->timer_hdcp_start);
	hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
	hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
	hdcptx_stop_work(&p_hdcp->timer_hdcp_auth_fail_retry);
	hdcptx_stop_work(&p_hdcp->timer_bksv_poll_done);
	hdcptx_stop_work(&p_hdcp->timer_ddc_check_nak);
	hdcptx_stop_work(&p_hdcp->timer_update_csm);

	hdcptx_reset_ksv_fifo(p_hdcp);
	p_hdcp->ds_auth = false;
	hdcp_reset_hw(p_hdcp);

	hdcptx2_encryption_update(hw_comm, false);
}

static bool hdcptx_schedule_work(struct workqueue_struct *wq, struct hdcp_work *work,
	u32 delay_ms, u32 period_ms)
{
	if (!wq || !work) {
		HDMITX_ERROR("%s NULL workqueue or NULL work\n", __func__);
		return false;
	}

	HDMITX_DEBUG_HDCP("hdcptx: schedule %s: delay %d ms  period %d ms\n",
		work->name, delay_ms, period_ms);

	work->delay_ms = 0;
	work->period_ms = period_ms;

	if (delay_ms == 0 && period_ms == 0) {
		cancel_delayed_work(&work->dwork);
		return 1;
	}

	if (delay_ms)
		return queue_delayed_work(wq, &work->dwork,
				msecs_to_jiffies(delay_ms));
	else
		return queue_delayed_work(wq, &work->dwork,
				msecs_to_jiffies(period_ms));
}

/*
 * return true if work was pending and canceled, false otherwise
 * can't use cancel_delayed_work_sync in hdcptx_reset, as it may
 * lead to dead wait, for example: hdcptx_check_update_whandler will
 * call hdcptx_reset(and then will call hdcptx_stop_work), as a result
 * hdcptx_check_update_whandler will never exit
 */
static bool hdcptx_stop_work(struct hdcp_work *work)
{
	bool ret = cancel_delayed_work(&work->dwork);

	HDMITX_DEBUG_HDCP("hdcptx: stop %s\n", work->name);
	return ret;
}

/* return true if work was pending, false otherwise */
static bool hdcptx_stop_work_sync(struct hdcp_work *work)
{
	bool ret = cancel_delayed_work_sync(&work->dwork);

	HDMITX_DEBUG_HDCP("hdcptx: stop %s in sync\n", work->name);
	return ret;
}

static void hdcptx_auth_start(struct hdcptx21_core *p_hdcp)
{
	enum hdcp_ver_t hdcp_mode;
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s NULL hdcp_private instance\n", __func__);
		return;
	}

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	hdcp_mode = p_hdcp->req_hdcp_ver;
	if (hdcp_mode != HDCP_VER_NONE) {
		hdcp_mode = p_hdcp->req_hdcp_ver;
		if (p_hdcp->hdcptx_enabled) {
			hdcptx_reset_ksv_fifo(p_hdcp);
			hdcp_enable_intr(1);
			hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_hdcp_rcv_auth,
				HDCP_STAGE1_RETRY_TIMER, 0);
			if (hdcp_mode == HDCP_VER_HDCP1X) {
				hdcptx_en_aes_dual_pipe(hw_comm, false);
				hdcp1x_auth_start(p_hdcp);
			} else if (hdcp_mode == HDCP_VER_HDCP2X) {
				if (p_hdcp->frl_rate == FRL_NONE)
					hdcptx_en_aes_dual_pipe(hw_comm, false);
				else
					hdcptx_en_aes_dual_pipe(hw_comm, true);
				hdcp2x_auth_start(p_hdcp);
			}
			hdcptx_schedule_work(p_hdcp->hdcp_wq,
				&p_hdcp->timer_ddc_check_nak, 100, 200);
		}
	}
}

static const char * const fail_string[] = {
	[HDCP_FAIL_NONE] = "none",
	[HDCP_FAIL_DDC_NACK] = "ddc_nack",
	[HDCP_FAIL_BKSV_RXID] = "bksv_rxid",
	[HDCP_FAIL_AUTH_FAIL] = "auth_fail",
	[HDCP_FAIL_READY_TO] = "ready_to",
	[HDCP_FAIL_V] = "v",
	[HDCP_FAIL_TOPOLOGY] = "topology",
	[HDCP_FAIL_RI] = "ri",
	[HDCP_FAIL_REAUTH_REQ] = "reauth_req",
	[HDCP_FAIL_CONTENT_TYPE] = "content_type",
	[HDCP_FAIL_AUTH_TIME_OUT] = "auth_time_out",
	[HDCP_FAIL_HASH] = "hash",
	[HDCP_FAIL_UNKNOWN] = "unknown",
};

static void hdcptx_update_failures(struct hdcptx21_core *p_hdcp, enum hdcp_fail_types_t types)
{
	if (types > HDCP_FAIL_UNKNOWN) {
		types = HDCP_FAIL_UNKNOWN;
		dump_stack();
	}
	if (p_hdcp->fail_reason != types) {
		struct hdcptx_common *comm = p_hdcp->bind_hdcptx_comm;

		/* if fail type is DDC_NAK, and then comes BKSV_RXID, don't print */
		if (p_hdcp->fail_reason == HDCP_FAIL_DDC_NACK ||
			p_hdcp->fail_reason == HDCP_FAIL_BKSV_RXID) {
			HDMITX_DEBUG_HDCP("%s[%d] types: %s\n", __func__, __LINE__,
				fail_string[types]);
		} else {
			HDMITX_HDCP_INFO("%s[%d] types: %s\n", __func__, __LINE__,
				fail_string[types]);
		}

		if (types == HDCP_FAIL_DDC_NACK && comm)
			hdmitx_current_status(comm->bind_tx_comm, TX_HDCP_I2C_ERROR);
		p_hdcp->fail_reason = types;
	} else {
		HDMITX_DEBUG_HDCP("%s[%d] types: %s\n", __func__, __LINE__,
			fail_string[types]);
	}
	hdcptx_stop_work(&p_hdcp->timer_hdcp_rcv_auth);
	hdcptx_stop_work(&p_hdcp->timer_hdcp_rpt_auth);
	if (p_hdcp->hdcptx_enabled) {
		if (types == HDCP_FAIL_CONTENT_TYPE) {
			p_hdcp->fail_type = types;
			hdcptx_update_state(p_hdcp, HDCP_STAT_FAILED);
		} else {
			p_hdcp->reauth_ignored = false;
			p_hdcp->fail_type = types;
			hdcptx_update_state(p_hdcp, HDCP_STAT_FAILED);
			hdcptx_reset_ksv_fifo(p_hdcp);
			hdcptx_schedule_work(p_hdcp->hdcp_wq, &p_hdcp->timer_hdcp_auth_fail_retry,
				HDCP_FAILED_RETRY_TIMER, 0);
		}
	}
}

/* hdcp receive/repeater share the same work handler */
static void hdcptx_check_ds_auth_whandler(struct work_struct *w)
{
	struct hdcp_work *work = container_of((struct delayed_work *)w,
		struct hdcp_work, dwork);
	struct hdcptx21_core *p_hdcp = NULL;

	if (!work) {
		HDMITX_ERROR("%s null work\n", __func__);
		return;
	}

	HDMITX_DEBUG_HDCP("%s[%d] period %d ms\n", __func__, __LINE__,
		work->period_ms);

	if (strcmp(work->name, "hdcp_rcv_auth") == 0)
		p_hdcp = container_of(work, struct hdcptx21_core, timer_hdcp_rcv_auth);
	else if (strcmp(work->name, "hdcp_rpt_auth") == 0)
		p_hdcp = container_of(work, struct hdcptx21_core, timer_hdcp_rpt_auth);
	if (!p_hdcp) {
		HDMITX_ERROR("%s null private_hdcp instance!\n", __func__);
		return;
	}

	hdcptx_update_failures(p_hdcp, HDCP_FAIL_AUTH_TIME_OUT);
	if (work->period_ms)
		queue_delayed_work(p_hdcp->hdcp_wq, &work->dwork, work->period_ms);
}

static void hdcptx_check_bksv_done_whandler(struct work_struct *w)
{
	u8 copp_data1;
	struct hdcp_work *work = container_of((struct delayed_work *)w,
		struct hdcp_work, dwork);
	struct hdcptx21_core *p_hdcp = container_of(work, struct hdcptx21_core,
		timer_bksv_poll_done);
	struct hdmitx_hw_common *hw_comm;

	if (!p_hdcp) {
		HDMITX_ERROR("%s null private_hdcp instance!\n", __func__);
		return;
	}
	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	HDMITX_DEBUG_HDCP("%s[%d] period %d ms\n", __func__, __LINE__,
		work->period_ms);
	copp_data1 = hdcptx1_ds_cap_status_get(hw_comm);

	if (copp_data1 & 0x02) {
		hdcptx_stop_work(work);
		if (hdcptx_is_bksv_valid(p_hdcp))
			hdcptx1_protection_enable(hw_comm, true);
		else
			hdcptx_update_failures(p_hdcp, HDCP_FAIL_BKSV_RXID);
	}
	if (work->period_ms)
		queue_delayed_work(p_hdcp->hdcp_wq, &work->dwork, work->period_ms);
}

static void hdcptx_check_update_whandler(struct work_struct *w)
{
	struct hdcp_work *work = container_of((struct delayed_work *)w,
		struct hdcp_work, dwork);
	struct hdcptx21_core *p_hdcp = container_of(work, struct hdcptx21_core,
		timer_hdcp_start);

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL hdcp_comm or NULL hdcp_private instance\n", __func__);
		return;
	}

	HDMITX_DEBUG_HDCP("%s [%s] period %d ms\n", __func__, work->name,
		work->period_ms);
	hdcptx_reset(p_hdcp);
	p_hdcp->fail_reason = HDCP_FAIL_NONE;
	if (hdcp_reauth_dbg == 2) {
		mdelay(delay_ms);
	} else if (hdcp_reauth_dbg == 3) {
		mdelay(delay_ms);
		hdcptx_reset(p_hdcp);
	}
	if (p_hdcp->hdcptx_enabled) {
		/* only read downstream hdcp version when hdcp2.2 is capable on source side */
		if (get_hdcptx_lstore(p_hdcp->bind_hdcptx_comm, HDCP_VER_HDCP2X))
			p_hdcp->hdcp_cap_ds = hdcp_check_ds_hdcp2ver(p_hdcp);
		else
			p_hdcp->hdcp_cap_ds = HDCP_VER_HDCP1X;
		if (p_hdcp->hdcp_cap_ds != HDCP_VER_NONE) {
			hdcptx_update_state(p_hdcp, HDCP_STAT_AUTH);
			hdcptx_auth_start(p_hdcp);
		}
	} else {
		hdcptx_update_state(p_hdcp, HDCP_STAT_NONE);
		p_hdcp->hdcp_cap_ds = HDCP_VER_NONE;
		p_hdcp->fail_type = HDCP_FAIL_NONE;
	}
	if (work->period_ms)
		queue_delayed_work(p_hdcp->hdcp_wq, &work->dwork, work->period_ms);
}

static void hdcp_ddc_check_nack_whandler(struct work_struct *w)
{
	static int cnt;
	struct hdcp_work *work = container_of((struct delayed_work *)w,
		struct hdcp_work, dwork);
	struct hdcptx21_core *p_hdcp = container_of(work, struct hdcptx21_core,
		timer_ddc_check_nak);
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)p_hdcp->bind_hdcptx_comm->bind_hw_comm;
	if (!p_hdcp) {
		HDMITX_ERROR("%s null private_hdcp instance!\n", __func__);
		return;
	}

	if (cnt % 128 == 0) {
		cnt++;
		HDMITX_DEBUG_HDCP("%s[%d] period %d ms\n", __func__, __LINE__,
			work->period_ms);
	}
	if (hdmi_ddc_status_check(hw_comm)) {
		p_hdcp->hdcp_cap_ds = HDCP_VER_NONE;
		hdcp2x_auth_stop(p_hdcp);
		hdcptx_update_failures(p_hdcp, HDCP_FAIL_DDC_NACK);
	}
	if (work->period_ms)
		queue_delayed_work(p_hdcp->hdcp_wq, &work->dwork, work->period_ms);
}

static void hdcp_check_auth_fail_retry_whandler(struct work_struct *w)
{
	struct hdcp_work *work = container_of((struct delayed_work *)w,
		struct hdcp_work, dwork);
	struct hdcptx21_core *p_hdcp = container_of(work, struct hdcptx21_core,
		timer_hdcp_auth_fail_retry);

	if (!p_hdcp) {
		HDMITX_ERROR("%s null private_hdcp instance!\n", __func__);
		return;
	}

	HDMITX_DEBUG_HDCP("%s[%d] period %d ms\n", __func__, __LINE__,
		work->period_ms);
	hdcptx_reset(p_hdcp);
	hdcptx_auth_start(p_hdcp);
	if (work->period_ms)
		queue_delayed_work(p_hdcp->hdcp_wq, &work->dwork, work->period_ms);
}

static void hdcptx_update_csm_whandler(struct work_struct *w)
{
	struct hdcp_work *work = container_of((struct delayed_work *)w,
		struct hdcp_work, dwork);
	struct hdcptx21_core *p_hdcp = container_of(work, struct hdcptx21_core,
		timer_update_csm);

	if (!p_hdcp) {
		HDMITX_ERROR("%s null private_hdcp instance!\n", __func__);
		return;
	}

	HDMITX_DEBUG_HDCP("%s[%d] period %d ms\n", __func__, __LINE__,
		work->period_ms);
	hdcptx_update_csm(p_hdcp);

	if (work->period_ms)
		queue_delayed_work(p_hdcp->hdcp_wq, &work->dwork, work->period_ms);
}

static void init_hdcp_works(struct hdcp_work *work,
	void (*workfunc)(struct work_struct *), const char *name)
{
	INIT_DELAYED_WORK(&work->dwork, workfunc);
	work->name = name;
}

static int hdmitx_validate_hdcp_key(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	int ret = 0;
	int set_mode_ret = 0;
	u32 hdcp14_gate_status = 0;
	struct hdmitx_hw_common *hw_comm;

	if (!hdcptx_comm) {
		HDMITX_ERROR("%s NULL hdcp_comm instance\n", __func__);
		return 0;
	}
	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	if (hdcp_type == HDCP_VER_HDCP2X) {
		/* consider hdcp2.2 key always valid if key length match */
		if (hdcptx22_topo_ctrl(hdcptx_comm, GET_HDCP22_TOPO, 0))
			ret = 1;
	} else if (hdcp_type == HDCP_VER_HDCP1X) {
		if (get_hdcptx_lstore(hdcptx_comm, HDCP_VER_HDCP1X)) {
			/* enable tmds clk */
			if (hdcptx_comm->tmds_enable)
				set_mode_ret = hdcptx_comm->tmds_enable(hdcptx_comm->bind_tx_comm);
			if (set_mode_ret < 0)
				return -1;
			/* enable hdcp1.4 gate if gate is disabled */
			if (hdcptx_comm->chip_type >= MESON_CPU_ID_S7) {
				hdcp14_gate_status =
					hdmitx21_get_gate_status(hw_comm) &
					BIT_HDMITX_TOP_CLK_GATE_HDCP1X;
				if (!hdcp14_gate_status)
					hdmitx21_ctrl_hdcp_gate(hw_comm, hdcptx_comm->chip_type,
								1, true);
			}
			/* load key into HW for crc check */
			ret = hdcptx1_load_key(hw_comm);
			/* recover disable tmds clk */
			if (set_mode_ret == 0) {
				if (hdcptx_comm->tmds_disable)
					hdcptx_comm->tmds_disable(hdcptx_comm->bind_tx_comm);
			}
			/* recover hdcp1.4 gate status */
			if (hdcptx_comm->chip_type >= MESON_CPU_ID_S7) {
				if (!hdcp14_gate_status)
					hdmitx21_ctrl_hdcp_gate(hw_comm, hdcptx_comm->chip_type,
						1, false);
			}
		}
	}
	return ret;
}

static void hdmitx_start_hdcp_handler(struct work_struct *work)
{
	struct hdcptx21_core *p_hdcp = container_of((struct delayed_work *)work,
		struct hdcptx21_core, work_start_hdcp);
	struct hdcptx_common *hdcptx_comm = NULL;
	unsigned long timeout_sec;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp_private instance\n", __func__);
		return;
	}
	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	hdcptx_comm->hdcp_fail_cnt = 0;

	if (hdcptx_need_ctrl_by_upstream(hdcptx_comm->hdcp_rpt_en)) {
		/* move is_passthrough_switch to p_hdcp */
		if (p_hdcp->is_passthrough_switch) {
			HDMITX_INFO("enable hdcp by passthrough switch mode\n");
			/* note: hdcp should only be started when hdmi signal ready */
			if (!hdcptx_comm->ready || !hdcptx_comm->hpd_state) {
				HDMITX_INFO("signal ready: %d, hpd_state: %d, eixt hdcp\n",
					hdcptx_comm->ready, hdcptx_comm->hpd_state);
				p_hdcp->is_passthrough_switch = 0;
				return;
			}
			if (hdcptx_comm->avmute_op)
				hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
					CLR_AVMUTE, 0);
			hdmitx21_enable_hdcp(p_hdcp);
		} else {
			/* for source->hdmirx->hdmitx->tv, plug on tv side */
			/*
			 * 1.for repeater CTS, only start hdcp by upstream side
			 * 2.however if upstream source side no signal output
			 * or never start hdcp auth with hdmirx(such as PC),
			 * then we add 5S timeout period, after 5S timeout,
			 * it means that no input source start hdcp auth with
			 * hdmirx, or "no signal" on hdmirx side, then hdmitx
			 * side will start hdcp auth itself.
			 * thus both 1/2 will be satisfied.
			 */
			HDMITX_INFO("hdcp should started by upstream, wait...\n");
			/* timeout period: hdcp1.4: 5S, hdcp2.2: 2S */
			if (hdcptx_comm->dw_hdcp22_cap)
				timeout_sec = 2;
			else
				timeout_sec = p_hdcp->up_hdcp_timeout_sec;
			schedule_delayed_work(&p_hdcp->work_up_hdcp_timeout,
					msecs_to_jiffies(timeout_sec * 1000));
		}
	} else {
		if (!hdcptx_comm->ready || !hdcptx_comm->hpd_state) {
			HDMITX_INFO("signal ready: %d, hpd_state: %d, eixt hdcp2\n",
				hdcptx_comm->ready, hdcptx_comm->hpd_state);
			p_hdcp->is_passthrough_switch = 0;
			return;
		}
		if (hdcptx_comm->avmute_op)
			hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
				CLR_AVMUTE, 0);
		hdmitx21_enable_hdcp(p_hdcp);
	}
	/* clear after start hdcp */
	p_hdcp->is_passthrough_switch = 0;
}

static void hdmitx_up_hdcp_timeout_handler(struct work_struct *work)
{
	struct hdcptx21_core *p_hdcp = container_of((struct delayed_work *)work,
		struct hdcptx21_core, work_up_hdcp_timeout);
	struct hdcptx_common *hdcptx_comm = NULL;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL tx_comm or NULL hdcp_private instance\n", __func__);
		return;
	}

	hdcptx_comm = p_hdcp->bind_hdcptx_comm;

	if (hdcptx_need_ctrl_by_upstream(hdcptx_comm->hdcp_rpt_en)) {
		HDMITX_INFO("enable hdcp as wait upstream hdcp timeout\n");
		/* note: hdcp should only be started when hdmi signal ready */
		if (!hdcptx_comm->ready || !hdcptx_comm->hpd_state) {
			HDMITX_INFO("signal ready: %d, hpd_state: %d, exit hdcp\n",
				hdcptx_comm->ready, hdcptx_comm->hpd_state);
			return;
		}
		if (hdcptx_comm->avmute_op)
			hdcptx_comm->avmute_op(hdcptx_comm->bind_tx_comm,
				CLR_AVMUTE, 0);
		hdmitx21_enable_hdcp(p_hdcp);
	} else {
		HDMITX_INFO("wait upstream hdcp timeout, but now not in hdmirx channel\n");
	}
}

/* action in suspend/plugout handler, should not be done when disable_module */
static void hdcptx_reset_param(void *hdcptx_instance)
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("NULL p_hdcp instance!\n", __func__);
		return;
	}

	hdmitx21_rst_stream_type(p_hdcp);
	p_hdcp->saved_upstream_type = 0;
	p_hdcp->rx_update_flag = 0;
	p_hdcp->is_passthrough_switch = 0;
	p_hdcp->bind_hdcptx_comm->dw_hdcp22_cap = false;
	/* clear audio/video mute flag of stream type */
	if (p_hdcp->bind_hdcptx_comm->video_mute_op)
		p_hdcp->bind_hdcptx_comm->video_mute_op(p_hdcp->bind_hdcptx_comm->bind_hw_comm,
			1, VIDEO_MUTE_PATH_2);
	if (p_hdcp->bind_hdcptx_comm->audio_mute_op)
		p_hdcp->bind_hdcptx_comm->audio_mute_op(p_hdcp->bind_hdcptx_comm->bind_tx_comm,
			1, AUDIO_MUTE_PATH_3);
}

static void hdcptx_debug_func(void *hdcptx_instance, const char *buf)
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;
	struct hdcptx_common *hdcptx_comm = NULL;
	int ret;
	unsigned long value;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("NULL p_hdcp instance!\n", __func__);
		return;
	}

	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	if (strncmp(buf, "reauth_dbg", 10) == 0) {
		ret = kstrtoul(buf + 10, 10, &value);
		hdcp_reauth_dbg = value;
		HDMITX_INFO("set hdcp_reauth_dbg :%lu\n", hdcp_reauth_dbg);
	} else if (strncmp(buf, "streamtype_dbg", 14) == 0) {
		ret = kstrtoul(buf + 14, 10, &value);
		streamtype_dbg = value;
		HDMITX_INFO("set streamtype_dbg :%lu\n", streamtype_dbg);
	} else if (strncmp(buf, "en_fake_rcv_id", 14) == 0) {
		ret = kstrtoul(buf + 14, 10, &value);
		en_fake_rcv_id = value;
		HDMITX_INFO("set en_fake_rcv_id :%lu\n", en_fake_rcv_id);
	} else if (strncmp(buf, "hdcp_timeout", 12) == 0) {
		ret = kstrtoul(buf + 12, 10, &value);
		if (p_hdcp)
			p_hdcp->up_hdcp_timeout_sec = value;
	} else if (strncmp(buf, "avmute_ms", 9) == 0) {
		ret = kstrtoul(buf + 9, 10, &value);
		avmute_ms = value;
		HDMITX_INFO("set avmute_ms :%lu\n", avmute_ms);
	} else if (strncmp(buf, "vid_mute_ms", 10) == 0) {
		ret = kstrtoul(buf + 10, 10, &value);
		vid_mute_ms = value;
		HDMITX_INFO("set vid_mute_ms :%lu\n", vid_mute_ms);
	} else if (strncmp(buf, "hdcp_result", 11) == 0) {
		HDMITX_INFO("hdcp filtered result: hdcp22: %d topo: %d, hdcp14: %d\n",
		get_hdcptx_result(hdcptx_comm, 2),
		hdcptx22_topo_ctrl(hdcptx_comm, GET_HDCP22_TOPO, 0),
		get_hdcptx_result(hdcptx_comm, 1));
	} else if (strncmp(buf, "propagate_stream_type", 21) == 0) {
		if (p_hdcp->ds_repeater && p_hdcp->hdcp_type == HDCP_VER_HDCP2X) {
			HDMITX_INFO("%d\n", p_hdcp->csm_message.streamid_type & 0xFF);
		} else {
			HDMITX_INFO("no stream type, as ds_repeater: %d, hdcp_type: %d\n",
				p_hdcp->ds_repeater, p_hdcp->hdcp_type);
		}
	} else if (strncmp(buf, "cont_smng_method", 16) == 0) {
		/*
		 * content stream management update method:
		 * when upstream side received new content stream
		 * management message, there're two method to
		 * update content stream type that propagated
		 * to downstream hdcp2.3 repeater:
		 * 0(default): only send content stream management
		 * message with new stream type to downstream
		 * 1: init new re-auth with downstream
		 */
		if (isdigit(buf[16])) {
			value = buf[16] - '0';
			HDMITX_INFO("set cont_smng_method as %d\n", value);
			p_hdcp->cont_smng_method = value;
		}
	}  else if (strncmp(buf, "def_stream_type", 15) == 0) {
		if (isdigit(buf[15])) {
			value = buf[15] - '0';
			HDMITX_INFO("set def_stream_type as %d\n", value);
			p_hdcp->def_stream_type = !!value;
		}
	} else if (strncmp(buf, "is_passthrough_switch", 21) == 0) {
		if (isdigit(buf[21])) {
			value = buf[21] - '0';
			HDMITX_INFO("set is_passthrough_switch as %d\n", value);
			p_hdcp->is_passthrough_switch = !!value;
		}
	} else if (strncmp(buf, "not_restart_hdcp", 16) == 0) {
		if (!p_hdcp)
			return;
		if (isdigit(buf[16])) {
			value = buf[16] - '0';
			HDMITX_INFO("set not_restart_hdcp as %d\n", value);
			hdcptx_comm->not_restart_hdcp = !!value;
		}
	} else if (strncmp(buf, "hdcp_delay", 10) == 0) {
		if (!p_hdcp)
			return;
		ret = kstrtoul(buf + 10, 10, &value);
		HDMITX_INFO("hdcp_delay :%d\n", value);
		hdcptx_comm->hdcp_debug_delay = value;
	} else if (strncmp(buf, "load_14key", 10) == 0) {
		HDMITX_INFO("hdcp1.4 key load result: %d\n",
			hdmitx_validate_hdcp_key(hdcptx_comm, 0x1));
	}
}

static int hdcp_communicate_open(struct inode *inode, struct file *file)
{
	struct hdcptx21_core *p_hdcp = container_of(file->private_data,
		struct hdcptx21_core, hdcp_misc_dev);

	file->private_data = p_hdcp;
	return 0;
}

static int hdcp_communicate_release(struct inode *inode, struct file *file)
{
	file->private_data = NULL;
	return 0;
}

static long hdcp_communicate_ioctl(struct file *file,
	unsigned int cmd,
	unsigned long arg)
{
	int ret;
	u8 hdcp_key_store = 0;
	int key_valid;
	int hdcp_key = 0;
	struct hdcptx21_core *p_hdcp = file->private_data;
	void __user *argp = (void __user *)arg;
	void *cb_data;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("%s NULL p_hdcp instance\n", __func__);
		return -EINVAL;
	}

	cb_data = p_hdcp->bind_hdcptx_comm->tx_hdcp_cb.data;

	switch (cmd) {
	case TEE_HDCP_IOC_START:
		/* notify by TEE, hdcp key ready */
		ret = 0;
		if (get_hdcptx_lstore(p_hdcp->bind_hdcptx_comm, HDCP_VER_HDCP2X))
			hdcp_key_store |= BIT(1);
		if (get_hdcptx_lstore(p_hdcp->bind_hdcptx_comm, HDCP_VER_HDCP1X))
			hdcp_key_store |= BIT(0);
		HDMITX_HDCP_INFO("tee load hdcp key ready: 0x%x\n", hdcp_key_store);
		/* notify hdcp key load ready to drm side */
		if (p_hdcp->bind_hdcptx_comm->tx_hdcp_cb.hdcp_notify) {
			p_hdcp->bind_hdcptx_comm->tx_hdcp_cb.hdcp_notify(cb_data,
				HDCP_KEY_UPDATE, HDCP_AUTH_UNKNOWN);
			HDMITX_DEBUG("notify hdcp key load done to drm\n");
		}
		break;
	case TEE_HDCP_IOC_VALIDATE_KEY:
		if (copy_from_user(&hdcp_key, argp, _IOC_SIZE(cmd)))
			return -EINVAL;
		/* 14/1: hdcp1.4 key, 22/2: hdcp2.2 key */
		if (hdcp_key == 14 || hdcp_key == 1)
			key_valid = hdmitx_validate_hdcp_key(p_hdcp->bind_hdcptx_comm, 0x1);
		else if (hdcp_key == 22 || hdcp_key == 2)
			key_valid = hdmitx_validate_hdcp_key(p_hdcp->bind_hdcptx_comm, 0x2);
		else
			key_valid = 0;
		HDMITX_HDCP_INFO("%ul key valid:%d\n", arg, key_valid);
		ret = copy_to_user((void __user *)arg, (void *)&key_valid, sizeof(key_valid));
		if (ret != 0)
			ret = -EFAULT;
		break;
	default:
		ret = -EPERM;
		break;
	}
	return ret;
}

static const struct file_operations hdcp_comm_file_operations = {
	.owner = THIS_MODULE,
	.open = hdcp_communicate_open,
	.release = hdcp_communicate_release,
	.unlocked_ioctl = hdcp_communicate_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = hdcp_communicate_ioctl,
#endif
};

static void hdmitx21_hdcp_uninit(void *hdcptx_instance);
static struct hdcptx_api hdcptx_api_init = {
	.get_hdcptx_lstore = get_hdcptx_lstore,
	.get_hdcptx_result = get_hdcptx_result,
	.hdcptx22_topo_ctrl = hdcptx22_topo_ctrl,
	.hdcptx_reset_param = hdcptx_reset_param,
	.hdcptx_enable = hdcptx_enable,
	.hdcptx_disable = hdmitx21_disable_hdcp,
	.get_hdcprx_ver = hdcptx_get_hdcprx_ver,
	.get_hdcptx_mode = hdmitx21_get_hdcptx_mode,
	.hdcptx_reauth_req = hdcptx_reauth_request,
	.hdcptx_uninit = hdmitx21_hdcp_uninit,
	.hdcptx_debug = hdcptx_debug_func,
	.hdcptx14_get_aksv = hdcptx1_ds_aksv_read,
	.hdcptx14_get_bksv = hdcptx1_ds_bksv_read,
	.hdcptx14_get_an = hdcptx1_ds_an_read,
	.hdcptx14_get_bstatus = hdcptx1_bstatus_get,
	.hdcptx14_get_ri = hdcptx1_get_prime_ri,
	.hdcptx_validate_key = hdmitx_validate_hdcp_key,
	.hdcptx14_load_key_pre = hdmitx_hdcp14_loadkey_pre,
};

void *hdmitx21_hdcp_init(void *hdcp_data)
{
	struct hdcptx21_core *p_hdcp = NULL;
	struct hdcptx_common *hdcptx_comm = (struct hdcptx_common *)hdcp_data;

	if (!hdcptx_comm) {
		HDMITX_ERROR("NULL tx_comm instance\n");
		return NULL;
	}
	p_hdcp = kzalloc(sizeof(*p_hdcp), GFP_KERNEL);
	if (!p_hdcp) {
		HDMITX_ERROR("%s no enough mem for hdcp private struct\n", __func__);
		return NULL;
	}

	HDMITX_DEBUG_HDCP("%s[%d]\n", __func__, __LINE__);
	/* hdcp private struct init */
	p_hdcp->bind_hdcptx_comm = hdcptx_comm;
	p_hdcp->hdcp_state = HDCP_STAT_NONE;
	p_hdcp->hdcp_type = HDCP_VER_NONE;
	p_hdcp->hdcp_cap_ds = HDCP_VER_NONE;
	p_hdcp->ds_auth = false;
	p_hdcp->ds_repeater = false;
	p_hdcp->fail_type = HDCP_FAIL_NONE;
	p_hdcp->fail_reason = HDCP_FAIL_NONE;
	p_hdcp->req_hdcp_ver = HDCP_VER_NONE;
	p_hdcp->reauth_ignored = false;
	p_hdcp->encryption_enabled = false;
	p_hdcp->content_type = HDCP_CONTENT_TYPE_0;
	p_hdcp->cont_smng_method = 0;
	/* for hdcp repeater */
	p_hdcp->def_stream_type = DEFAULT_STREAM_TYPE;
	p_hdcp->bind_hdcptx_comm->not_restart_hdcp = false;
	/* wait for upstream start hdcp auth 5S */
	p_hdcp->up_hdcp_timeout_sec = 5;
	p_hdcp->bind_hdcptx_comm->hdcptx_api = &hdcptx_api_init;

	hdmitx21_rst_stream_type(p_hdcp);

	p_hdcp->p_ksv_lists =
		kmalloc((HDCP1X_MAX_TX_DEV_SRC + 1) * sizeof(struct hdcp_ksv_t), GFP_KERNEL);

	/* hdcp related work, specific for auth flow in HW core */
	p_hdcp->hdcp_wq = alloc_workqueue(DEVICE_NAME, WQ_HIGHPRI | WQ_CPU_INTENSIVE, 0);
	init_hdcp_works(&p_hdcp->timer_hdcp_rcv_auth,
		hdcptx_check_ds_auth_whandler, "hdcp_rcv_auth");
	init_hdcp_works(&p_hdcp->timer_hdcp_rpt_auth,
		hdcptx_check_ds_auth_whandler, "hdcp_rpt_auth");
	init_hdcp_works(&p_hdcp->timer_bksv_poll_done,
		hdcptx_check_bksv_done_whandler, "bksv_poll_done");
	init_hdcp_works(&p_hdcp->timer_hdcp_start,
		hdcptx_check_update_whandler, "hdcp_start");
	init_hdcp_works(&p_hdcp->timer_ddc_check_nak,
		hdcp_ddc_check_nack_whandler, "ddc_check_nak");
	init_hdcp_works(&p_hdcp->timer_hdcp_auth_fail_retry,
		hdcp_check_auth_fail_retry_whandler, "hdcp_auth_fail_retry");
	init_hdcp_works(&p_hdcp->timer_update_csm, hdcptx_update_csm_whandler, "update_csm");
	INIT_DELAYED_WORK(&p_hdcp->ksv_notify_wk, hdcptx_notify_rpt_info);
	INIT_DELAYED_WORK(&p_hdcp->req_reauth_wk, hdcptx_req_reauth_whandler);
	INIT_DELAYED_WORK(&p_hdcp->stream_mute_wk, hdcp_stream_mute_whandler);
	INIT_DELAYED_WORK(&p_hdcp->stream_type_wk, hdmitx_propagate_stream_type);

	/* hdcp related work for start hdcp auth, scheduled in system workqueue */
	mutex_init(&p_hdcp->hdcptx_auth_mutex);
	INIT_DELAYED_WORK(&p_hdcp->work_start_hdcp, hdmitx_start_hdcp_handler);
	INIT_DELAYED_WORK(&p_hdcp->work_up_hdcp_timeout, hdmitx_up_hdcp_timeout_handler);
	mutex_init(&p_hdcp->stream_type_mutex);

	tee_comm_dev_reg(&p_hdcp->hdcp_misc_dev, &hdcp_comm_file_operations);

	return (void *)p_hdcp;
}

static void hdmitx21_hdcp_uninit(void *hdcptx_instance)
{
	struct hdcptx21_core *p_hdcp = (struct hdcptx21_core *)hdcptx_instance;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		HDMITX_ERROR("NULL p_hdcp or NULL hdcptx_comm instance\n");
		return;
	}
	tee_comm_dev_unreg(&p_hdcp->hdcp_misc_dev);
	hdmitx21_disable_hdcp(p_hdcp);
	destroy_workqueue(p_hdcp->hdcp_wq);
	kfree(p_hdcp->p_ksv_lists);
	kfree(p_hdcp);
}

