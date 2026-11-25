// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/mutex.h>
#include <linux/amlogic/arm-smccc.h>
#include "meson_tx_hw_task.h"
#include "meson_tx_task_mgr.h"
#include "dptx_log.h"
#include "dptx_hw.h"
#include "dptx_hdcp_hw.h"

static bool dptx_get_hdcptx_lstore(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	struct arm_smccc_res res = {0};

	if (!hdcptx_comm)
		return false;

	if (hdcp_type == HDCP_VER_HDCP1X) {
		if (hdcptx_comm->efuse_dis_hdcp_tx14)
			return false;
		if (hdcptx_comm->hdcp_key_real_sts & BIT(0))
			return true;
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP14_KEY_READY, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (hdcp_type == HDCP_VER_HDCP2X) {
		if (hdcptx_comm->chip_type == MESON_CPU_ID_S1A || hdcptx_comm->efuse_dis_hdcp_tx22)
			return false;
		if (hdcptx_comm->hdcp_key_real_sts & BIT(1))
			return true;
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_KEY_READY, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	}
	return false;
}

static void dptx_hdcptx_key_load_response(void *inst_data)
{
	u8 hdcp_key_store = 0;
	void *cb_data = NULL;
	struct hdcptx_common *hdcptx_comm = (struct hdcptx_common *)inst_data;

	if (!hdcptx_comm)
		return;
	cb_data = hdcptx_comm->tx_hdcp_cb.data;
	if (dptx_get_hdcptx_lstore(hdcptx_comm, HDCP_VER_HDCP2X))
		hdcp_key_store |= BIT(1);
	if (dptx_get_hdcptx_lstore(hdcptx_comm, HDCP_VER_HDCP1X))
		hdcp_key_store |= BIT(0);
	/* only updated when TEE load key when bootup, no need lock protection */
	hdcptx_comm->hdcp_key_real_sts = hdcp_key_store;
	DPTX_HDCP_INFO("tee load hdcp key ready: 0x%x\n", hdcp_key_store);
	/*  notify hdcp key load ready to drm side */
	if (hdcptx_comm->tx_hdcp_cb.hdcp_notify) {
		hdcptx_comm->tx_hdcp_cb.hdcp_notify(cb_data,
			HDCP_KEY_UPDATE, HDCP_AUTH_UNKNOWN);
		DPTX_DEBUG("notify hdcp key load done to drm\n");
	}
}

static unsigned int dptx_get_rx_version(struct hdcptx_common *hdcptx_comm)
{
	unsigned int hdcprx_cap = 0;

	if (!hdcptx_comm) {
		DPTX_ERROR("get_rx_version NULL hdcptx_comm instance!");
		return 0;
	}

	if (hdcptx_comm->hdcp_mode == 0x1) {
		hdcprx_cap = HDCP_MODE14;
	} else if (dptx_get_hdcptx_lstore(hdcptx_comm, 2) &&
		(dptx_get_hdcp_rx_ver(hdcptx_comm) & HDCP_VER_HDCP2X)) {
		hdcptx_comm->dw_hdcp22_cap = 1;
		hdcprx_cap = HDCP_MODE22 | HDCP_MODE14;
	} else {
		hdcptx_comm->dw_hdcp22_cap = 0;
		hdcprx_cap = HDCP_MODE14;
	}
	return hdcprx_cap;
}

static struct hdcptx_tee_comm_ops hdcptx_tee_ops = {
	.hdcptx_key_load_response = dptx_hdcptx_key_load_response,
	.hdcptx_key_validate = NULL,
	.hdcptx_daemon_load_response = NULL,
	.hdcptx_daemon_get_hdcp_state = NULL,
	.hdcptx_daemon_poll_hdcp = NULL,
};

/*
 * when disable signal, should also disable hdcp
 * there are below cases need to disable hdcp:
 * 1.suspend, 2.before switch mode, 3.plug out
 * note disable hdcp mode should mutex with EDID
 * operation(plugin bottom half), which already
 * mutexed with above 3 operations
 */
static void dptx_disable_hdcp(void *hdcptx_instance)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)hdcptx_instance;
	struct hdcptx_common *hdcp_comm = NULL;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		DPTX_ERROR("NULL hdcptx_comm or NULL hdcp private instance\n");
		return;
	}

	hdcp_comm = p_hdcp->bind_hdcptx_comm;
	tx_task_mgr_cancel_task(p_hdcp->task_mgr, HDCP_AUTH_TASK, true);
	mutex_lock(&p_hdcp->hdcptx_auth_mutex);
	if (hdcp_comm->hdcp_mode != 0) {
		dptx_hdcp2x_disable(p_hdcp->dptx_hdcp22_inst);
		dptx_hdcp1x_auth_disable(p_hdcp->dptx_hdcp1x_inst);
		hdcp_comm->hdcp_mode = 0;
	}
	hdcp_comm->hdcp_fail_cnt = 0;
	mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
}

static u32 dptx_get_hdcptx_mode(void *hdcptx_instance)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)hdcptx_instance;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		DPTX_ERROR("NULL p_hdcp or NULL hdcp_comm instance\n");
		return 0;
	}

	return p_hdcp->bind_hdcptx_comm->hdcp_mode;
}

static void dptx_hdcp_auth_process(void *para)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)para;
	struct hdcptx_common *hdcptx_comm = NULL;
	struct dptx_hw_common *hw_comm = NULL;

	if (!p_hdcp) {
		DPTX_ERROR("NULL hdcp_private instance\n");
		return;
	}

	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	if (!hdcptx_comm) {
		DPTX_ERROR("NULL hdcptx_comm\n");
		return;
	}
	hw_comm = (struct dptx_hw_common *)hdcptx_comm->bind_hw_comm;
	if (!hw_comm || !hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp reauth");
		return;
	}
	DPTX_DEBUG_HDCP("hdcp_mode: %d, hdcptx_start_type: %d\n",
		hdcptx_comm->hdcp_mode, p_hdcp->hdcptx_start_type);
	/*
	 * lstore: 0 by default, 0x11/0x12 for debug usage
	 * 0: enable hdcp mode based on stored key and downstream hdcp cap
	 * priority: hdcp2.x > hdcp1.x
	 * 0x12: force hdcp2.x
	 * 0x11: force hdcp1.x
	 */
	mutex_lock(&p_hdcp->hdcptx_auth_mutex);
	if (hdcptx_comm->hdcp_mode != 0) {
		DPTX_WARNING("dptx hdcp %d already enabled, exit\n",
			hdcptx_comm->hdcp_mode);
		mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
		return;
	}
	/* read rx version only when no hdcp auth in progress */
	hdcptx_comm->dw_hdcp22_cap = !!(dptx_get_hdcp_rx_ver(hdcptx_comm) & HDCP_VER_HDCP2X);
	if (p_hdcp->hdcptx_start_type == HDCP_START_AUTO) {
		if (hdcptx_comm->hdcp_lstore == 0 ||
			((hdcptx_comm->hdcp_lstore & 0x3) == 0x3)) {
			if (dptx_get_hdcptx_lstore(hdcptx_comm, 2) &&
				hdcptx_comm->dw_hdcp22_cap) {
				hdcptx_comm->hdcp_mode = 2;
				dptx_hdcp2x_enable(p_hdcp->dptx_hdcp22_inst);
			} else if (dptx_get_hdcptx_lstore(hdcptx_comm, 1)) {
				hdcptx_comm->hdcp_mode = 1;
				dptx_hdcp1x_auth_enable(p_hdcp->dptx_hdcp1x_inst);
			} else {
				hdcptx_comm->hdcp_mode = 0;
			}
		} else if (hdcptx_comm->hdcp_lstore & 0x2) {
			if (dptx_get_hdcptx_lstore(hdcptx_comm, 2) &&
				hdcptx_comm->dw_hdcp22_cap) {
				hdcptx_comm->hdcp_mode = 2;
				dptx_hdcp2x_enable(p_hdcp->dptx_hdcp22_inst);
			} else {
				hdcptx_comm->hdcp_mode = 0;
			}
		} else if (hdcptx_comm->hdcp_lstore & 0x1) {
			if (dptx_get_hdcptx_lstore(hdcptx_comm, 1)) {
				hdcptx_comm->hdcp_mode = 1;
				dptx_hdcp1x_auth_enable(p_hdcp->dptx_hdcp1x_inst);
			} else {
				hdcptx_comm->hdcp_mode = 0;
			}
		} else {
			hdcptx_comm->hdcp_mode = 0;
			DPTX_INFO("not enable hdcp as no key stored\n");
		}
	} else {
		if (p_hdcp->hdcptx_start_type == HDCP_START_HDCP2X) {
			if (dptx_get_hdcptx_lstore(hdcptx_comm, 2)) {
				hdcptx_comm->hdcp_mode = 2;
				dptx_hdcp2x_enable(p_hdcp->dptx_hdcp22_inst);
			}
		} else if (p_hdcp->hdcptx_start_type == HDCP_START_HDCP1X) {
			if (dptx_get_hdcptx_lstore(hdcptx_comm, 1)) {
				hdcptx_comm->hdcp_mode = 1;
				dptx_hdcp1x_auth_enable(p_hdcp->dptx_hdcp1x_inst);
			}
		} else {
			hdcptx_comm->hdcp_mode = 0;
		}
	}
	mutex_unlock(&p_hdcp->hdcptx_auth_mutex);
}

/* only for debug, and no mutex needed */
static void dptx_hdcptx_debug_func(void *hdcptx_instance, const char *hdcp_buf)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)hdcptx_instance;
	struct hdcptx_common *hdcptx_comm = NULL;
	unsigned int val;
	char *token;
	const char *delim = " ";
	char *buf = NULL;
	char *buf_ori = NULL;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm || !hdcp_buf) {
		DPTX_ERROR("NULL hdcptx_comm or NULL hdcp_private instance\n");
		return;
	}
	buf = kstrdup(hdcp_buf, GFP_KERNEL);
	if (!buf) {
		DPTX_ERROR("dptx debug fail: no enough mem!\n");
		return;
	}
	buf_ori = buf;
	token = strsep(&buf, delim);
	if (!token)
		goto debug_exit;
	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	if (str_has_prefix(token, "hdcp_result")) {
		DPTX_INFO("hdcp filtered result: hdcp22: %d topo: %d, hdcp14: %d\n",
			dptx_get_hdcptx_result(hdcptx_comm, 2),
			dptx_hdcptx22_topo_ctrl(hdcptx_comm->bind_hw_comm, GET_HDCP22_TOPO, 0),
			dptx_get_hdcptx_result(hdcptx_comm, 1));
	} else if (str_has_prefix(token, "hdcp_load_key")) {
		dptx_hdcptx_key_load_response(hdcptx_comm);
	} else if (str_has_prefix(token, "ake_delay")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->ake_init_delay_ms = val;
		DPTX_INFO("hdcp22 ake init delay: %d ms\n", val);
	} else if (str_has_prefix(token, "type_pos")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->type_pos_after_ske = val;
		DPTX_INFO("set type_pos_after_ske: %d\n", val);
	} else if (str_has_prefix(token, "hdcp_type")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->hdcp_type = val;
		DPTX_INFO("set hdcp_type as: %d\n", val);
	} else if (str_has_prefix(token, "hdcp_enc_delay")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->hdcp_enc_delay_ms = val;
		DPTX_INFO("set hdcp_enc_delay as: %d ms\n", val);
	} else if (str_has_prefix(token, "hdcp_skip_enc")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->hdcp_skip_enc = !!val;
		DPTX_INFO("set hdcp_skip_enc as: %d\n", val);
	} else if (str_has_prefix(token, "enable_8051")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->enable_8051_intr_handle = !!val;
		DPTX_INFO("set enable_8051_intr_handle as: %d\n", val);
	} else if (str_has_prefix(token, "ignore_link_integrity")) {
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 10, &val) < 0)
			goto debug_exit;
		if (!p_hdcp->dptx_hdcp22_inst)
			goto debug_exit;
		p_hdcp->dptx_hdcp22_inst->ignore_link_integrity = !!val;
		DPTX_INFO("set ignore_link_integrity as: %d\n", val);
	} else if (str_has_prefix(token, "hdcp_tp")) {
		struct dptx_hw_common *hw_comm = hdcptx_comm->bind_hw_comm;
		unsigned int idx;

		token = strsep(&buf, delim);
		if (!hw_comm || !token)
			goto debug_exit;
		if (!strcmp(token, "clr")) {
			hw_comm->hdcp_tp_override_mask = 0;
			DPTX_INFO("clear all hdcp_tp overrides\n");
			goto debug_exit;
		}
		if (kstrtouint(token, 0, &idx) < 0 || idx > 15)
			goto debug_exit;
		token = strsep(&buf, delim);
		if (!token || kstrtouint(token, 0, &val) < 0)
			goto debug_exit;
		hw_comm->hdcp_tp_override_val[idx] = (u8)val;
		hw_comm->hdcp_tp_override_mask |= BIT(idx);
		DPTX_INFO("hdcp_tp[%d] override as 0x%x (takes effect on next auth)\n",
			idx, val);
	}

debug_exit:
	kfree(buf_ori);
}

static void dptx_hdcptx_enable(void *hdcptx_instance, int hdcp_type, unsigned long delay)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)hdcptx_instance;

	if (!p_hdcp) {
		DPTX_ERROR("NULL hdcp instance\n");
		return;
	}
	p_hdcp->hdcptx_start_type = hdcp_type;
	tx_task_mgr_queue_task(p_hdcp->task_mgr, HDCP_AUTH_TASK, delay);
}

static struct hdcptx_api dptx_hdcptx_api_init = {
	.get_hdcptx_lstore = dptx_get_hdcptx_lstore,
	.get_hdcptx_result = dptx_get_hdcptx_result,
	/* no need export topo_ctrl api outside */
	.hdcptx22_topo_ctrl = NULL,
	.hdcptx_reset_param = NULL,
	.hdcptx_enable = dptx_hdcptx_enable,
	.hdcptx_disable = dptx_disable_hdcp,
	.get_hdcprx_ver = dptx_get_hdcp_rx_ver,
	.get_hdcptx_mode = dptx_get_hdcptx_mode,
	.hdcptx_reauth_req = NULL,
	.hdcptx_debug = dptx_hdcptx_debug_func,
	.hdcptx14_get_bksv = NULL,
	.hdcptx14_load_key_pre = dptx_hdcp14_load_key_pre,
	.hdcptx_validate_key = NULL,
};

static void dptx_hdcptx_result_notify_drm(struct hdcptx_common *hdcptx_comm, int auth)
{
	void *cb_data = NULL;

	if (!hdcptx_comm) {
		DPTX_ERROR("dptx notify drm hdcp NULL hdcptx_comm instance!\n");
		return;
	}

	cb_data = hdcptx_comm->tx_hdcp_cb.data;
	if (hdcptx_comm->tx_hdcp_cb.hdcp_notify)
		hdcptx_comm->tx_hdcp_cb.hdcp_notify(cb_data,
			hdcptx_comm->hdcp_mode, auth);
}

int drm_dptx_common_register_hdcp_notify(struct dptx_common *tx_comm,
					   struct connector_hdcp_cb *cb)
{
	if (!tx_comm) {
		DPTX_ERROR("NULL tx_comm instance!\n");
		return -EINVAL;
	}

	if (!cb) {
		DPTX_ERROR("NULL callback!\n");
		return -EINVAL;
	}

	if (tx_comm->hdcptx_comm.tx_hdcp_cb.hdcp_notify)
		DPTX_ERROR("register hdcp notify again\n");

	tx_comm->hdcptx_comm.tx_hdcp_cb.hdcp_notify = cb->hdcp_notify;
	tx_comm->hdcptx_comm.tx_hdcp_cb.data = cb->data;

	return 0;
}
EXPORT_SYMBOL(drm_dptx_common_register_hdcp_notify);

static int dptx_authenticated;
MODULE_PARM_DESC(dptx_authenticated, "\n dptx_authenticated\n");
module_param(dptx_authenticated, int, 0444);

/* 40 * 200ms = 8s */
#define HDCP_AUTH_TIMEOUT (40)
/* hdcp monitor task, check hdcp auth status every 200ms */
static int dptx_hdcp_stat_monitor_task(void *data)
{
	struct dptx_hdcp_priv *hdcp_priv = (struct dptx_hdcp_priv *)data;
	struct hdcptx_common *hdcptx_comm = NULL;

	if (!hdcp_priv || !hdcp_priv->bind_hdcptx_comm) {
		DPTX_ERROR("dptx hdcp monitor NULL hdcptx_comm instance\n");
		return -1;
	}
	hdcptx_comm = hdcp_priv->bind_hdcptx_comm;
	while (!kthread_should_stop()) {
		dptx_authenticated = dptx_get_hdcptx_result(hdcptx_comm, hdcptx_comm->hdcp_mode);

		hdcptx_comm->hdcp_auth_result = dptx_authenticated;
		dptx_hdcptx_result_notify_drm(hdcptx_comm, dptx_authenticated);
		if (hdcptx_comm->auth_stat != dptx_authenticated) {
			hdcptx_comm->auth_stat = dptx_authenticated;
			DPTX_HDCP_INFO("mode %d, auth: %d\n",
				hdcptx_comm->hdcp_mode, hdcptx_comm->auth_stat);
			if (hdcptx_comm->auth_stat == 1) {
				hdcptx_comm->hdcp_fail_cnt = 0;
				hdcptx_comm->hdcp_mode_fallback_state =
						HDCP_FALLBACK_LOCKED;
			}
		}
		if (dptx_authenticated == 0 && hdcptx_comm->hdcp_mode == 2 &&
			hdcptx_comm->hdcp_mode_fallback_state == HDCP_FALLBACK_NONE) {
			hdcptx_comm->hdcp_fail_cnt++;
			if (hdcptx_comm->hdcp_fail_cnt > HDCP_AUTH_TIMEOUT) {
				/* disable hdcp2x before fallback to hdcp1x */
				dptx_disable_hdcp(hdcp_priv);
				DPTX_HDCP_INFO("fallback to hdcp14\n");
				dptx_hdcptx_enable(hdcp_priv, HDCP_START_HDCP1X, 0);
				hdcptx_comm->hdcp_fail_cnt = 0;
				hdcptx_comm->hdcp_mode_fallback_state =
					HDCP_FALLBACK_LOCKED;
			}
		}
		msleep_interruptible(200);
	}
	return 0;
}

/* bit1: hdcp22, bit0: hdcp1.4 */
unsigned int drm_dptx_common_get_tx_hdcp_cap(struct dptx_common *tx_comm)
{
	if (!tx_comm) {
		DPTX_ERROR("get_rx_version NULL tx_comm instance!");
		return 0;
	}

	if (tx_comm->hdcptx_comm.hdcp_lstore < 0x10) {
		tx_comm->hdcptx_comm.hdcp_lstore = 0;
		if (dptx_get_hdcptx_lstore(&tx_comm->hdcptx_comm, 1))
			tx_comm->hdcptx_comm.hdcp_lstore |= HDCP_MODE14;
		if (dptx_get_hdcptx_lstore(&tx_comm->hdcptx_comm, 2))
			tx_comm->hdcptx_comm.hdcp_lstore |= HDCP_MODE22;
	}

	DPTX_DEBUG("dptx hdcp lstore: [%d]\n", tx_comm->hdcptx_comm.hdcp_lstore);
	return tx_comm->hdcptx_comm.hdcp_lstore & (HDCP_MODE14 | HDCP_MODE22);
}
EXPORT_SYMBOL(drm_dptx_common_get_tx_hdcp_cap);

/* bit1: hdcp22, bit0: hdcp1.4 */
unsigned int drm_dptx_common_get_rx_hdcp_cap(struct dptx_common *tx_comm)
{
	unsigned int hdcprx_cap = 0;

	if (!tx_comm) {
		DPTX_ERROR("drm get rx hdcp cap: NULL tx_comm instance!\n");
		return 0;
	}

	hdcprx_cap = dptx_get_rx_version(&tx_comm->hdcptx_comm);
	DPTX_DEBUG("dptx get rx hdcp [%d]\n", hdcprx_cap);

	return hdcprx_cap;
}
EXPORT_SYMBOL(drm_dptx_common_get_rx_hdcp_cap);

static struct tx_task_info dptx_hdcp_task_infos[] = {
	{
		.name = "hdcp_auth_task",
		.fn = dptx_hdcp_auth_process,
		.type = HDCP_AUTH_TASK,
		.queue_type = TASK_QUEUE_HDCP_AUTH,
		.flag = TASK_FLAG_DELAY_WORK,
		.init_queue_name = "dptx_hdcp_auth",
		.queue_name = "dptx_hdcp_auth",
		.queue_flag = WQ_HIGHPRI | WQ_CPU_INTENSIVE,
	},
};

/* task init for dptx common */
static int dptx_hdcp_sw_task_init(struct dptx_hdcp_priv *p_hdcp)
{
	int i;
	int ret = 0;

	if (!p_hdcp) {
		DPTX_ERROR("NULL hdcp instance\n");
		return -EINVAL;
	}
	p_hdcp->task_mgr = tx_task_mgr_init();
	if (!p_hdcp->task_mgr) {
		DPTX_ERROR("hdcp task_mgr init fail\n");
		return -ENOMEM;
	}

	for (i = 0; i < ARRAY_SIZE(dptx_hdcp_task_infos); i++) {
		ret = tx_task_mgr_setup_task(p_hdcp->task_mgr,
			&dptx_hdcp_task_infos[i], p_hdcp);
		if (ret) {
			DPTX_ERROR("setup hdcp task[%s] failed\n", dptx_hdcp_task_infos[i].name);
			tx_task_mgr_release(p_hdcp->task_mgr);
			return -ENOMEM;
		}
	}
	return 0;
}

static void dptx_hdcp_sw_task_uninit(struct tx_task_manager *task_mgr)
{
	if (task_mgr)
		tx_task_mgr_release(task_mgr);
}

void *dptx20_hdcp_init(void *hdcp_data)
{
	struct dptx_hdcp_priv *p_hdcp = NULL;
	struct hdcptx_common *hdcptx_comm = (struct hdcptx_common *)hdcp_data;
	int ret = 0;

	if (!hdcptx_comm) {
		DPTX_ERROR("NULL hdcptx_comm instance\n");
		return NULL;
	}

	p_hdcp = kzalloc(sizeof(*p_hdcp), GFP_KERNEL);
	if (!p_hdcp) {
		DPTX_ERROR("no enough mem for hdcp private struct\n");
		return NULL;
	}

	DPTX_INFO("hdcp init\n");
	/* dp20 HW private data */
	p_hdcp->dptx_hdcp22_inst = dptx20_hdcp22_inst_init(hdcptx_comm);
	if (!p_hdcp->dptx_hdcp22_inst) {
		DPTX_ERROR("hdcp22 inst init fail\n");
		kfree(p_hdcp);
		return NULL;
	}
	/* init hdcp1x instance */
	p_hdcp->dptx_hdcp1x_inst = dptx20_hdcp1x_init(hdcptx_comm);
	if (!p_hdcp->dptx_hdcp1x_inst) {
		DPTX_ERROR("hdcp14 inst init fail\n");
		dptx20_hdcp22_inst_uninit(p_hdcp->dptx_hdcp22_inst);
		kfree(p_hdcp->dptx_hdcp22_inst);
		kfree(p_hdcp);
		return NULL;
	}

	ret = dptx_hdcp_sw_task_init(p_hdcp);
	if (ret < 0) {
		dptx_hdcp1x_uninit(p_hdcp->dptx_hdcp1x_inst);
		kfree(p_hdcp->dptx_hdcp1x_inst);
		dptx20_hdcp22_inst_uninit(p_hdcp->dptx_hdcp22_inst);
		kfree(p_hdcp->dptx_hdcp22_inst);
		kfree(p_hdcp);
		return NULL;
	}
	hdcptx_comm->hdcptx_api = &dptx_hdcptx_api_init;
	p_hdcp->bind_hdcptx_comm = hdcptx_comm;
	mutex_init(&p_hdcp->hdcptx_auth_mutex);
	hdcptx_comm->hdcptx_tee_dev.ops = &hdcptx_tee_ops;
	hdcptx_comm->hdcptx_tee_dev.inst_data = hdcptx_comm;
	hdcptx_comm->hdcptx_tee_dev.id = hdcptx_comm->connector_id;
	hdcptx_tee_comm_inst_reg(&hdcptx_comm->hdcptx_tee_dev);
	hdcptx_comm->task_hdcp = kthread_run(dptx_hdcp_stat_monitor_task,
		p_hdcp, "kthread_hdcp_dp");
	if (IS_ERR(hdcptx_comm->task_hdcp)) {
		hdcptx_comm->task_hdcp = NULL;
		hdcptx_tee_comm_inst_unreg(&hdcptx_comm->hdcptx_tee_dev);
		mutex_destroy(&p_hdcp->hdcptx_auth_mutex);
		hdcptx_comm->hdcptx_api = NULL;
		dptx_hdcp_sw_task_uninit(p_hdcp->task_mgr);
		dptx_hdcp1x_uninit(p_hdcp->dptx_hdcp1x_inst);
		kfree(p_hdcp->dptx_hdcp1x_inst);
		dptx20_hdcp22_inst_uninit(p_hdcp->dptx_hdcp22_inst);
		kfree(p_hdcp->dptx_hdcp22_inst);
		kfree(p_hdcp);
		return NULL;
	}

	return (void *)p_hdcp;
}

void dptx20_hdcp_uninit(void *hdcptx_instance)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)hdcptx_instance;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm) {
		DPTX_ERROR("NULL p_hdcp or NULL hdcptx_comm instance\n");
		return;
	}

	dptx_hdcp_enable_intr(p_hdcp->bind_hdcptx_comm->bind_hw_comm, false);
	hdcptx_tee_comm_inst_unreg(&p_hdcp->bind_hdcptx_comm->hdcptx_tee_dev);
	if (p_hdcp->bind_hdcptx_comm->task_hdcp)
		kthread_stop(p_hdcp->bind_hdcptx_comm->task_hdcp);
	p_hdcp->bind_hdcptx_comm->task_hdcp = NULL;
	dptx_disable_hdcp(p_hdcp);
	mutex_destroy(&p_hdcp->hdcptx_auth_mutex);
	p_hdcp->bind_hdcptx_comm->hdcptx_api = NULL;
	dptx_hdcp_sw_task_uninit(p_hdcp->task_mgr);
	dptx_hdcp1x_uninit(p_hdcp->dptx_hdcp1x_inst);
	kfree(p_hdcp->dptx_hdcp1x_inst);
	p_hdcp->dptx_hdcp1x_inst = NULL;
	dptx20_hdcp22_inst_uninit(p_hdcp->dptx_hdcp22_inst);
	kfree(p_hdcp->dptx_hdcp22_inst);
	p_hdcp->dptx_hdcp22_inst = NULL;
	kfree(p_hdcp);
}

