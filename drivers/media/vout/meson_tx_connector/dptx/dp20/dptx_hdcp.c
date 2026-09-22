// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/delay.h>
#include <linux/jiffies.h>
#include "dptx20_reg.h"
#include "dptx_log.h"
#include "dptx_aux_helper.h"
#include "dptx_hw.h"
#include "dptx_hdcp_hw.h"
#include "dpcd_reg.h"
#include "dptx_hw_opcode.h"

static void dptx_hdcptx_result_notify_drm(struct dptx_common *tx_comm, int auth)
{
	void *cb_data = NULL;

	if (!tx_comm) {
		DPTX_ERROR("dptx notify drm hdcp NULL tx_comm instance!\n");
		return;
	}

	cb_data = tx_comm->hdcptx_comm.tx_hdcp_cb.data;
	if (tx_comm->hdcptx_comm.tx_hdcp_cb.hdcp_notify)
		tx_comm->hdcptx_comm.tx_hdcp_cb.hdcp_notify(cb_data,
			tx_comm->hdcptx_comm.hdcp_mode, auth);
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
int dptx_hdcp_stat_monitor_task(void *data)
{
	static int auth_stat;
	struct dptx_common *tx_comm = (struct dptx_common *)data;
	struct meson_tx_hw *hw_base = NULL;
	u8 en;
	int ret = 0;

	if (!tx_comm) {
		DPTX_ERROR("dptx hdcp monitor NULL tx_comm instance\n");
		return -1;
	}
	hw_base = &tx_comm->hw_comm->hw_base;

	//TODO: tracer
	while (!kthread_should_stop()) {
		dptx_authenticated = hw_base->hw_cntl(hw_base, DP_HDCP_GET_AUTH_RESULT,
					tx_comm, NULL);

		tx_comm->hdcptx_comm.hdcp_auth_result = dptx_authenticated;
		dptx_hdcptx_result_notify_drm(tx_comm, dptx_authenticated);
		if (auth_stat != dptx_authenticated) {
			auth_stat = dptx_authenticated;
			DPTX_HDCP_INFO("mode %d, auth: %d\n",
				tx_comm->hdcptx_comm.hdcp_mode, auth_stat);
			if (auth_stat == 1) {
				tx_comm->hdcptx_comm.hdcp_fail_cnt = 0;
				tx_comm->hdcptx_comm.hdcp_mode_fallback_state =
						HDCP_FALLBACK_LOCKED;
			}
		}
		if (dptx_authenticated == 0 && tx_comm->hdcptx_comm.hdcp_mode == 2 &&
			tx_comm->hdcptx_comm.hdcp_mode_fallback_state == HDCP_FALLBACK_NONE) {
			tx_comm->hdcptx_comm.hdcp_fail_cnt++;
			if (tx_comm->hdcptx_comm.hdcp_fail_cnt > HDCP_AUTH_TIMEOUT) {
				/* disable hdcp2x before fallback to hdcp1x */
				ret = hw_base->hw_cntl(hw_base, DP_HDCP2X_AUTH_DISABLE,
					tx_comm, NULL);
				if (ret)
					DPTX_ERROR("hdcp2x auth disable fail, ret %d\n", ret);
				tx_comm->hdcptx_comm.hdcp_mode = HDCP_MODE14;
				tx_comm->hdcptx_comm.hdcptx_start_type = HDCP_START_HDCP1X;
				en = 1;
				DPTX_HDCP_INFO("fallback to hdcp14\n");
				hw_base->hw_cntl(hw_base, DP_HDCP1X_AUTH_EN, &en, NULL);
				tx_comm->hdcptx_comm.hdcp_fail_cnt = 0;
				tx_comm->hdcptx_comm.hdcp_mode_fallback_state =
					HDCP_FALLBACK_LOCKED;
			}
		}
		msleep_interruptible(200);
	}
	return 0;
}

static unsigned int dptx_get_rx_version(struct dptx_common *tx_comm)
{
	unsigned int hdcprx_cap = 0;
	struct meson_tx_hw *hw_base = NULL;

	if (!tx_comm) {
		DPTX_ERROR("get_rx_version NULL tx_comm instance!");
		return 0;
	}
	hw_base = &tx_comm->hw_comm->hw_base;
	/*
	 * 1.if TX don't have HDCP22 key, skip RX hdcp22 ver.
	 * 2.note that during hdcp1.4 authentication, read hdcp version
	 * of connected TV set(capable of hdcp2.2) may cause TV
	 * switch its hdcp mode, and flash screen. should not
	 * read hdcp version of sink during hdcp1.4 authentication.
	 * if hdcp1.4 authentication currently, force return hdcp1.4
	 */
	if (tx_comm->hdcptx_comm.hdcp_mode == 0x1) {
		hdcprx_cap = HDCP_MODE14;
	} else if (dptx_hw_cntl(hw_base, DP_HDCP_22_LSTORE, tx_comm, NULL) &&
		dptx_hw_cntl(hw_base, DP_HDCP_22_GET_RX_VER, tx_comm, NULL)) {
		/* load hdcp22 key and rx support hdcp22 version */
		tx_comm->hdcptx_comm.dw_hdcp22_cap = 1;
		hdcprx_cap = HDCP_MODE22 | HDCP_MODE14;
	} else {
		/* must assume RX support HDCP14, otherwise affect 1A-03 */
		tx_comm->hdcptx_comm.dw_hdcp22_cap = 0;
		hdcprx_cap = HDCP_MODE14;
	}
	return hdcprx_cap;
}

/* bit1: hdcp22, bit0: hdcp1.4 */
unsigned int drm_dptx_common_get_tx_hdcp_cap(struct dptx_common *tx_comm)
{
	struct meson_tx_hw *hw_base = NULL;

	if (!tx_comm) {
		DPTX_ERROR("get_rx_version NULL tx_comm instance!");
		return 0;
	}
	hw_base = &tx_comm->hw_comm->hw_base;

	if (tx_comm->hdcptx_comm.hdcp_lstore < 0x10) {
		tx_comm->hdcptx_comm.hdcp_lstore = 0;
		if (dptx_hw_cntl(hw_base, DP_HDCP_14_LSTORE, tx_comm, NULL))
			tx_comm->hdcptx_comm.hdcp_lstore |= HDCP_MODE14;
		if (dptx_hw_cntl(hw_base, DP_HDCP_22_LSTORE, tx_comm, NULL))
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

	hdcprx_cap = dptx_get_rx_version(tx_comm);
	DPTX_DEBUG("dptx get rx hdcp [%d]\n", hdcprx_cap);

	return hdcprx_cap;
}
EXPORT_SYMBOL(drm_dptx_common_get_rx_hdcp_cap);

static void dptx_hdcp2msg_copy_to_fifo(struct dptx_hw_common *tx_comm, enum hdcp_msgid id)
{
	int i;
	struct dptx_hdcp *tx_hdcp = NULL;
	u8 to_fifo[MAX_FIFO_SIZE] = {0};
	u32 len = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("hdcp2msg_to_fifo:s hw_comm instance NULL\n");
		return;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	switch (id) {
	case AKE_SEND_CERT:
		len = AKE_SEND_CERT_FIFO;
		for (i = 0; i < len; i++)
			to_fifo[i] = tx_hdcp->ake_send_cert_fifo[i];
		break;
	case AKE_SEND_H_PRIME:
		len = H_PRIME_SIZE;
		for (i = 0; i < len; i++)
			to_fifo[i] = tx_hdcp->h_prime_fifo[i];
		break;
	case AKE_SEND_PAIRING_INFO:
		len = EKHKM_SIZE;
		for (i = 0; i < len; i++)
			to_fifo[i] = tx_hdcp->ekhkm_fifo[i];
		break;
	case LC_SEND_L_PRIME:
		len = L_PRIME_SIZE;
		for (i = 0; i < len; i++)
			to_fifo[i] = tx_hdcp->l_prime_fifo[i];
		break;
	case REP_AUTH_SEND_RXID_LIST:
		len = RX_INFO_SIZE + tx_hdcp->rcv_list_len;
		for (i = 0; i < len; i++) {
			to_fifo[i] = tx_hdcp->receiver_id_list[i];
			/* DPTX_DEBUG_HDCP("rcv_id_list[%d] = 0x%x\n", i, to_fifo[i]); */
		}
		break;
	case REP_AUTH_STREAM_READY:
		len = STREAM_READY_SIZE;
		for (i = 0; i < len; i++)
			to_fifo[i] = tx_hdcp->stream_ready[i];
		break;
	default:
		DPTX_ERROR("wrong msg_id(%d), skip copy to fifo\n", id);
		return;
	}

	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP2_RCV_FIFO, id);
	for (i = 0; i < len; i++)
		dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP2_RCV_FIFO, to_fifo[i]);

	DPTX_DEBUG_HDCP("HDCP2 write data(msg_id: 0x%x) to rcv fifo end, length: %d\n", id, len);
}

static void dptx_hdcp2_hw_enable_write(struct dptx_hw_common *tx_comm, bool enable)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_ENABLE, enable);
}

static void dptx_hdcp2_hw_mode_write(struct dptx_hw_common *tx_comm, u32  val)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_MODE, val);
}

static void dptx_hdcp2_hw_repeater_write(struct dptx_hw_common *tx_comm, bool enable)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_REPEATER, enable);
}

static void dptx_hdcp2_hw_stream_cipher_write(struct dptx_hw_common *tx_comm, bool enable)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_STREAM_CIPHER_ENABLE, enable);
}

static void dptx_hdcp2_hw_aes_input_write(struct dptx_hw_common *tx_comm, u32 input_id)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_AES_INPUT_SELECT, (input_id & 0x07));
}

static void dptx_hdcp2_hw_aes_ctr_reset(struct dptx_hw_common *tx_comm)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_AES_COUNTER_RESET, 1);
}

static void dptx_hdcp2_hw_lc128_write(struct dptx_hw_common *tx_comm)
{
	u32 wr_val;
	/* from spec: use fixed value */
	u8 lc128[128] = {0xB5, 0xD8, 0xE9, 0xAB, 0x5F, 0x8A, 0xFE, 0xCA,
		0x38, 0x55, 0xB1, 0xA5, 0x1E, 0xC9, 0xBC, 0x0F};

	if (!tx_comm) {
		DPTX_ERROR("lc128 write: hw_comm instance NULL\n");
		return;
	}

	wr_val = lc128[3] << 24 | lc128[2] << 16 | lc128[1] << 8 | lc128[0];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_31_0, wr_val);

	wr_val = lc128[7] << 24 | lc128[6] << 16 | lc128[5] << 8 | lc128[4];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_63_32, wr_val);

	wr_val = lc128[11] << 24 | lc128[10] << 16 | lc128[9] << 8 | lc128[8];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_95_64, wr_val);

	wr_val = lc128[15] << 24 | lc128[14] << 16 | lc128[13] << 8 | lc128[12];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_127_96, wr_val);
}

static void dptx_hdcp2_rtx_rst(struct dptx_hw_common *hw_comm)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP_RTX_31_0, 0);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP_RTX_63_32, 0);
}

static void dptx_hdcp2_state_init(struct dptx_hw_common *tx_comm)
{
	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("hdcp22_state_init: hw_comm instance NULL\n");
		return;
	}

	/* hardware init */
	/* Disable HDCP to reset the internal state machines to the default state. */
	dptx_hdcp2_hw_enable_write(tx_comm, false);
	/* rtx register is shared by hdcp1x/hdcp2x, should be reset before hdcp2x auth */
	dptx_hdcp2_rtx_rst(tx_comm);
	/* Select HDCP 2.x mode */
	dptx_hdcp2_hw_mode_write(tx_comm, 2);
	/* Enable (0x01) or disable (0x00) repeater mode as required */
	dptx_hdcp2_hw_repeater_write(tx_comm, false);
	/* Disable the stream cipher */
	dptx_hdcp2_hw_stream_cipher_write(tx_comm, false);
	/* AES input select set to cipher mode */
	dptx_hdcp2_hw_aes_input_write(tx_comm, true);
	/* Issue a reset to the AES counter */
	dptx_hdcp2_hw_aes_ctr_reset(tx_comm);
	/* Enable HDCP */
	dptx_hdcp2_hw_enable_write(tx_comm, true);
	/* Set the lc128 value */
	dptx_hdcp2_hw_lc128_write(tx_comm);
	/* bit[2] lvp enc cfg;bit[1] use hw ks */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_CIPHER_CONTROL, (0x1 << 2) | (0x1 << 1));
	/* bit[7] ks_update_en;bit[1] snd_done_auto */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP2_CFG, 0x82);
	/* bit[0] hpd */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP2_HPD_CFG, 0x1);
}

static void dptx_hdcp2_pa_core_init(struct dptx_hw_common *tx_comm)
{
	/* bit[7] clock gate */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_DEBUG_CTRL2_IVCTX, 0x80);
	/* 0x8be  force HDP */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, 0x6);
	/* 0x826  general purpose input ctrl*/
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GPCTL_IVCTX, 0xdb);
	/* 0x810  eclk divider selection */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP0_IVCTX, 0x1);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP1_IVCTX, 0x92);
	/* restart wait time (default 1=12ms) */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP2_IVCTX, 0x1);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP3_IVCTX, 0x32);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP4_IVCTX, 0x14);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP5_IVCTX, 0x32);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP6_IVCTX, 0x16);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP7_IVCTX, 0xFF);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP8_IVCTX, 0x9);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP9_IVCTX, 0x14);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP10_IVCTX, 0x0);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP11_IVCTX, 0xc8);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP12_IVCTX, 0x0);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP13_IVCTX, 0xd);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP14_IVCTX, 0xfa);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP15_IVCTX, 0x0);

	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GP_IN0_IVCTX, 0x0);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GP_IN1_IVCTX, 0x0);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GP_IN2_IVCTX, 0x0);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GP_IN3_IVCTX, 0x0);

	/* set bit2 to 0 to disable stream management auto send */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_CTRL_0_IVCTX, 0x9a);
	/* set bit5 to 0 to disable seq_num_V increase automatically */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_CTRL_2_IVCTX, 0x1c);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_POLL_VAL0_IVCTX, 0xa);
	/* dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_INTR0_MASK_IVCTX, 0x3); */

	/* 0x8bd  [0] reg_hdcp2x_en */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_CTL_0_IVCTX, 0x1);
	/* 0x8bd  mux */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GP0_IVCTX, 0x1);
	/* softreset */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX, 0xff);
	/* release */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX, 0x00);

	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_CTRL_1_IVCTX, 0xe1);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_CTRL_1_IVCTX, 0xe0);
}

static void dptx20_hdcp22_reauth_work(struct work_struct *work)
{
	struct dptx_hw_common *hw_comm = container_of((struct delayed_work *)work,
		struct dptx_hw_common, reauth_work);

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp reauth");
		return;
	}
	DPTX_INFO("hdcp2x restart auth\n");
	/* disable hdcp2x before reauth */
	dptx_hdcp2_hw_stream_cipher_write(hw_comm, false);
	dptx_hdcp2_hw_enable_write(hw_comm, false);
	/* re-init content stream manage parameters */
	hw_comm->dp_hdcp->csm_msg.seq_num_m = 0;
	hw_comm->dp_hdcp->csm_msg.streamid_type = 0;

	complete_all(&hw_comm->dp_hdcp->send_fifo_completion);
	complete_all(&hw_comm->dp_hdcp->pairing_available_completion);
	complete_all(&hw_comm->dp_hdcp->h_available_completion);
	complete_all(&hw_comm->dp_hdcp->ready_completion);
	/* re-start hdcp2x auth */
	dptx_hdcp2x_enable(hw_comm);
}

void dptx20_hdcp2x_reauth(void *para)
{
	struct dptx_hw_common *hw_comm = (struct dptx_hw_common *)para;

	if (!hw_comm)
		return;
	schedule_delayed_work(&hw_comm->reauth_work, 0);
}

int dptx20_hdcp22_stack_init(struct dptx_hw_common *hw_comm)
{
	if (!hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}
	hw_comm->dp_hdcp = kzalloc(sizeof(*hw_comm->dp_hdcp), GFP_KERNEL);
	if (!hw_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 data alloc fail!\n");
		return -ENOMEM;
	}
	/* tx_cap must use the fixed value */
	hw_comm->dp_hdcp->tx_cap = 0x20000;
	hw_comm->dp_hdcp->hdcp_enc_delay_ms = 200;
	hw_comm->dp_hdcp->type_pos_after_ske = true;
	/* init parameters for content stream management */
	hw_comm->dp_hdcp->csm_msg.seq_num_m = 0;
	hw_comm->dp_hdcp->csm_msg.streamid_type = 0;
	/* for HDCP2X CTS 1A-09, need wait for TE prepare revoked CERT */
	hw_comm->dp_hdcp->ake_init_delay_ms = 10;
	/* for 1b-10: invalid M', need to use hash-fail intr to send new smg;
	 * for 1b-09: auth fail intr will come after seq_num_V rollover,
	 * but it's no necessary to use this fail intr to reauth as
	 * repeater_auth_send_ack send fifo will timeout, and will reauth
	 */
	hw_comm->dp_hdcp->enable_8051_intr_handle = true;

	init_completion(&hw_comm->dp_hdcp->send_fifo_completion);
	init_completion(&hw_comm->dp_hdcp->send_smg_fifo_completion);
	init_completion(&hw_comm->dp_hdcp->pairing_available_completion);
	init_completion(&hw_comm->dp_hdcp->h_available_completion);
	init_completion(&hw_comm->dp_hdcp->ready_completion);
	INIT_DELAYED_WORK(&hw_comm->reauth_work, dptx20_hdcp22_reauth_work);
	return 0;
}

/* TODO: return hdcp22 capable flag */
int dptx_hdcp2_msg_read_rx_caps(struct dptx_hw_common *tx_comm)
{
	u8 rx_cap[RX_CAPS_LEN] = {0};
	int ret = 0;
	struct dptx_hdcp *tx_hdcp = NULL;

	if (!tx_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET,
		rx_cap, RX_CAPS_LEN);
	if (ret != RX_CAPS_LEN) {
		memset(tx_comm->dp_hdcp->rxcap, 0x0, sizeof(tx_comm->dp_hdcp->rxcap));
		DPTX_INFO("warning: rx_caps read length(%d) != 3\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("Rx_Caps[0~2] = 0x%02x%02x%02x\n",
		rx_cap[0], rx_cap[1], rx_cap[2]);

	memcpy(tx_comm->dp_hdcp->rxcap, rx_cap, RX_CAPS_LEN);
	return 0;
}

static int dptx_hdcp2_msg_ake_init(struct dptx_hw_common *tx_comm)
{
	int ret = 0;
	struct dptx_hdcp *tx_hdcp = NULL;

	if (!tx_comm) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto AKE_INIT_FAIL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	if (tx_hdcp->snd_fifo[0] != AKE_INIT) {
		/* DPTX_ERROR("msg id(%d) not match LC_INIT\n", tx_hdcp->snd_fifo[0]); */
		ret = -EINVAL;
		goto AKE_INIT_FAIL;
	}

	/* fifo need send start at byte1, and len - 1 */
	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_RTX_OFFSET,
		&tx_hdcp->snd_fifo[1], tx_hdcp->snd_fifo_len - 1);
	if (ret != tx_hdcp->snd_fifo_len - 1) {
		/* DPTX_ERROR("send AKE_INIT length abnormal: %d", ret); */
		ret = -EIO;
		goto AKE_INIT_FAIL;
	}
	DPTX_DEBUG_HDCP("send AKE_INIT pass\n");
	return 0;

AKE_INIT_FAIL:
	DPTX_ERROR("AKE_INIT msg error: %d\n", ret);
	return ret;
}

/* config dp hdcp hw type as 1 */
static void dptx_set_hw_hdcp2_type(struct dptx_hw_common *tx_comm, int val)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_RTX_63_32, val ? (1 << 24) : 0);
}

/* aux send dp hdcp type */
static int dptx_set_aux_hdcp2_type(struct dptx_hw_common *tx_comm, int val)
{
	int ret = 0;
	u8 data = !!val;

	if (!tx_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_STREAM_TYPE_OFFSET, &data, 1);
	if (ret != 1) {
		DPTX_ERROR("send Type fail, length: %d", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("send Type pass, length: %d", ret);

	return 0;
}

static int dptx_hdcp2_msg_write_type_value(struct dptx_hw_common *tx_comm)
{
	u8 hdcp_type = 0;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}
	hdcp_type = tx_comm->dp_hdcp->hdcp_type;

	/* skip type for repeater */
	if (tx_comm->dp_hdcp->rxcap[2] & RXCAP_REPEATER) {
		DPTX_INFO("skip Type for downstream repeater\n");
		return 0;
	}

	dptx_set_hw_hdcp2_type(tx_comm, hdcp_type);
	ret = dptx_set_aux_hdcp2_type(tx_comm, hdcp_type);
	return ret;
}

static int dptx_hdcp2_msg_ake_send_cert(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->ake_send_cert_fifo, 0, AKE_SEND_CERT_FIFO);
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_CERT_RX_OFFSET,
				tx_hdcp->ake_send_cert_fifo, AKE_SEND_CERT_FIFO);
	if (ret != AKE_SEND_CERT_FIFO) {
		DPTX_ERROR("read AKE_SEND_CERT fail, ret:%d\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("AKE_SEND_CERT rcv_id: %02x%02x%02x%02x%02x\n",
		tx_hdcp->ake_send_cert_fifo[0],
		tx_hdcp->ake_send_cert_fifo[1],
		tx_hdcp->ake_send_cert_fifo[2],
		tx_hdcp->ake_send_cert_fifo[3],
		tx_hdcp->ake_send_cert_fifo[4]);
	/* refer to AKE_Send_Cert message in DP Spec, RX_CAPS offset: 530 */
	memcpy(tx_hdcp->rxcap, &tx_hdcp->ake_send_cert_fifo[530], RX_CAPS_LEN);
	dptx_hdcp2msg_copy_to_fifo(tx_comm, AKE_SEND_CERT);
	return 0;
}

static int dptx_hdcp2_msg_handle_stored_km(struct dptx_hw_common *tx_comm, u8 *type)
{
	u32 addr;
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp)  {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	if (tx_hdcp->snd_fifo[0] == AKE_NO_STORED_EKM) {
		addr = DP_HDCP_2_2_REG_EKPUB_KM_OFFSET;
		*type = AKE_NO_STORED_EKM;
		DPTX_DEBUG_HDCP("send no_stored_km, length: %d\n", tx_hdcp->snd_fifo_len - 1);
	} else if (tx_hdcp->snd_fifo[0] == AKE_STORED_EKM) {
		addr = DP_HDCP_2_2_REG_EKH_KM_WR_OFFSET;
		*type = AKE_STORED_EKM;
		DPTX_DEBUG_HDCP("send stored_km, length: %d\n", tx_hdcp->snd_fifo_len - 1);
	} else {
		DPTX_ERROR("invalid AKE_NO_STORED_EKM / AKE_STORED_EKM msg id: 0x%x\n",
			tx_hdcp->snd_fifo[0]);
		return -EINVAL;
	}

	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, addr, &tx_hdcp->snd_fifo[1],
				tx_hdcp->snd_fifo_len - 1);

	if (ret != tx_hdcp->snd_fifo_len - 1) {
		DPTX_ERROR("send stored_km/no_stored_km fail, length: %d\n", ret);
		return -EIO;
	}

	return 0;
}

static int dptx_hdcp2_msg_ake_send_h_prime(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->h_prime_fifo, 0, H_PRIME_SIZE);
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_HPRIME_OFFSET,
		tx_hdcp->h_prime_fifo, H_PRIME_SIZE);
	if (ret != H_PRIME_SIZE) {
		DPTX_ERROR("read h_prime fail, length: %d\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("read h_prime pass, length: %d\n", ret);
	dptx_hdcp2msg_copy_to_fifo(tx_comm, AKE_SEND_H_PRIME);

	return 0;
}

static int dptx_hdcp2_msg_ake_read_pairing_info(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->ekhkm_fifo, 0, EKHKM_SIZE);
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_EKH_KM_RD_OFFSET,
				 tx_hdcp->ekhkm_fifo, EKHKM_SIZE);
	if (ret != EKHKM_SIZE) {
		DPTX_ERROR("read AKE_Send_Paring_info fail, length: %d\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("read AKE_Send_Paring_info pass, length: %d\n", ret);
	dptx_hdcp2msg_copy_to_fifo(tx_comm, AKE_SEND_PAIRING_INFO);

	return 0;
}

static int dptx_hdcp2_msg_lc_init(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto LC_INIT_ERROR;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	if (tx_hdcp->snd_fifo[0] != LC_INIT) {
		/* DPTX_ERROR("msg id(%d) not match LC_INIT\n", tx_hdcp->snd_fifo[0]); */
		ret = -EFAULT;
		goto LC_INIT_ERROR;
	}

	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_RN_OFFSET,
				  &tx_hdcp->snd_fifo[1], tx_hdcp->snd_fifo_len - 1);
	if (ret != tx_hdcp->snd_fifo_len - 1) {
		/* DPTX_ERROR("send LC_INIT fail, length: %d\n", ret); */
		ret = -EIO;
		goto LC_INIT_ERROR;
	}
	DPTX_DEBUG_HDCP("send LC_INIT pass\n");
	return 0;

LC_INIT_ERROR:
	DPTX_ERROR("LC_INIT error: %d\n", ret);
	return ret;
}

/* TODO: timer */
static void hdcp_timer_block_wait_ms(u32 ms)
{
	msleep_interruptible(ms);
}

static int dptx_hdcp2_msg_lc_read_l_prime(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto LC_READ_L_PRIME_FAIL;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->l_prime_fifo, 0, L_PRIME_SIZE);
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_L_PRIME_OFFSET,
				 tx_hdcp->l_prime_fifo, L_PRIME_SIZE);
	if (ret != L_PRIME_SIZE) {
		/* DPTX_ERROR("read LC_SEND_L_PRIME fail, length: %d\n", ret); */
		ret = -EIO;
		goto LC_READ_L_PRIME_FAIL;
	}
	DPTX_DEBUG_HDCP("read LC_SEND_L_PRIME pass\n");
	dptx_hdcp2msg_copy_to_fifo(tx_comm, LC_SEND_L_PRIME);
	return 0;

LC_READ_L_PRIME_FAIL:
	DPTX_ERROR("lc_read_l_prime fail: %d\n", ret);
	return ret;
}

static int dptx_hdcp2_msg_ske_send_eks(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto SKE_ERROR;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	if (tx_hdcp->snd_fifo[0] != SKE_SEND_EKS) {
		/* DPTX_ERROR("msg id[%d] not match SKE_SEND_EKS\n", tx_hdcp->snd_fifo[0]); */
		ret = -EFAULT;
		goto SKE_ERROR;
	}

	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_EDKEY_KS_OFFSET,
					&tx_hdcp->snd_fifo[1],
					tx_hdcp->snd_fifo_len - 1);
	if (ret != tx_hdcp->snd_fifo_len - 1) {
		/* DPTX_ERROR("send SKE_SEND_EKS fail, length: %d\n", ret); */
		ret = -EIO;
		goto SKE_ERROR;
	}
	DPTX_DEBUG_HDCP("send SKE_SEND_EKS pass\n");
	return 0;

SKE_ERROR:
	DPTX_ERROR("send SKE_SEND_EKS fail: %d\n", ret);
	return ret;
}

static void dptx_hdcp2x_rpt_smng_xfer_start(struct dptx_hw_common *hw_comm)
{
	/* SW trigger stream management message send */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x4);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0);
}

/* now only for SST mode, TODO for MST mode
 * refer to table 4-12 fo DP HDCP2 Spec for detail of Auth_Stream_Management format
 */
static void dptx_hdcp2_stream_manage_process(struct dptx_hw_common *hw_comm,
	struct hdcp2x_csm *csm_msg)
{
	if (!hw_comm || !csm_msg) {
		DPTX_ERROR("null hw_comm or csm msg!\n");
		return;
	}
	/* k = 1 */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_RPT_SMNG_K_IVCTX, 0x01);
	DPTX_DEBUG_HDCP("send CSM seq_num_m: %d\n", csm_msg->seq_num_m);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_SEQ_NUM_M_0_IVCTX,
		csm_msg->seq_num_m & 0xFF);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_SEQ_NUM_M_1_IVCTX,
		(csm_msg->seq_num_m >> 8) & 0xff);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_SEQ_NUM_M_2_IVCTX,
		(csm_msg->seq_num_m >> 16) & 0xff);
	/* increase seq_num_m after each send, and reset to 0 after maximum num */
	csm_msg->seq_num_m++;
	if (csm_msg->seq_num_m > 0xFFFFFFUL)
		csm_msg->seq_num_m = 0;
	/* VC PayloadID0 =0x00 */
	/* [4] Write start to clear rd_ptr */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x10);
	/* Smng VC PayloadID */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_RPT_SMNG_IN_IVCTX,
		(csm_msg->streamid_type >> 8) & 0xFF);
	/* [3] Write smng to buffer */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x8);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x0);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x0);
	/* write Type to buffer. */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_RPT_SMNG_IN_IVCTX,
		csm_msg->streamid_type & 0xFF);
	/* [3] Write smng to buffer */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x8);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x0);

	/* SW trigger smng send action */
	dptx_hdcp2x_rpt_smng_xfer_start(hw_comm);
}

/* read rx_info first, and then decide the read count */
static int dptx_hdcp2_msg_repeater_auth_send_receiver_id_list(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;
	u8 device_count = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto RPT_RCV_ID_LIST_ERROR;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->receiver_id_list, 0, RCVID_LIST_SIZE);
	/* rxinfo, seq_num_v, v, receiver id list */
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_RXINFO_OFFSET,
				 tx_hdcp->receiver_id_list, RX_INFO_SIZE);

	if (ret != RX_INFO_SIZE) {
		/* DPTX_ERROR("read repeater RX_INFO fail, length: %d\n", ret); */
		ret = -EIO;
		goto RPT_RCV_ID_LIST_ERROR;
	}
	DPTX_DEBUG_HDCP("RX_INFO[0~1] = 0x%02x%02x\n",
		tx_hdcp->receiver_id_list[0], tx_hdcp->receiver_id_list[1]);

	device_count = ((tx_hdcp->receiver_id_list[0] & 0x1) << 4) +
		(tx_hdcp->receiver_id_list[1] >> 4);
	tx_hdcp->rcv_list_len = 3 + 16 + device_count * 5;

	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_SEQ_NUM_V_OFFSET,
				 tx_hdcp->receiver_id_list + RX_INFO_SIZE, tx_hdcp->rcv_list_len);
	if (ret != tx_hdcp->rcv_list_len) {
		/* DPTX_ERROR("read RPT_AUTH_SEND_RXID_LIST fail, length: %d\n", ret); */
		ret = -EIO;
		goto RPT_RCV_ID_LIST_ERROR;
	}
	DPTX_DEBUG_HDCP("read RPT_AUTH_SEND_RXID_LIST pass\n");
	dptx_hdcp2msg_copy_to_fifo(tx_comm, REP_AUTH_SEND_RXID_LIST);
	return 0;

RPT_RCV_ID_LIST_ERROR:
	DPTX_ERROR("rpt_auth_send_rcv_id_list error: %d\n", ret);
	return ret;
}

static int dptx_hdcp2_msg_repeater_auth_send_ack(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto RPT_AUTH_SEND_ACK_ERROR;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	if (tx_hdcp->rpt_send_ack_fifo[0] != REP_AUTH_SEND_ACK) {
		/* DPTX_ERROR("msg id[0x%x] not match REP_AUTH_SEND_ACK\n",
		 * tx_hdcp->rpt_send_ack_fifo[0]);
		 */
		ret = -EFAULT;
		goto RPT_AUTH_SEND_ACK_ERROR;
	}

	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_V_OFFSET,
					&tx_hdcp->rpt_send_ack_fifo[1],
					tx_hdcp->rpt_send_ack_fifo_len - 1);
	if (ret != tx_hdcp->rpt_send_ack_fifo_len - 1) {
		/* DPTX_ERROR("write REP_AUTH_SEND_ACK fail, length: %d\n", ret); */
		ret = -EIO;
		goto RPT_AUTH_SEND_ACK_ERROR;
	}
	DPTX_DEBUG_HDCP("write REP_AUTH_SEND_ACK pass\n");
	return 0;

RPT_AUTH_SEND_ACK_ERROR:
	DPTX_ERROR("rpt_auth_send_ack error: %d\n", ret);
	return ret;
}

static int dptx_hdcp2_msg_repeater_auth_stream_manage(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto RPT_AUTH_STREAM_MANAGE_ERROR;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	if (tx_hdcp->snd_fifo_smg[0] != REP_AUTH_STREAM_MANAGE) {
		/* DPTX_ERROR("msg id[0x%x] not match STREAM_MANAGE\n",
		 * tx_hdcp->snd_fifo_smg[0]);
		 */
		ret = -EFAULT;
		goto RPT_AUTH_STREAM_MANAGE_ERROR;
	}

	ret = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_SEQ_NUM_M_OFFSET,
					&tx_hdcp->snd_fifo_smg[1],
					tx_hdcp->smg_fifo_len - 1);
	if (ret != tx_hdcp->smg_fifo_len - 1) {
		/* DPTX_ERROR("write rpt_stream_manage fail, length:%d\n", ret); */
		ret = -EIO;
		goto RPT_AUTH_STREAM_MANAGE_ERROR;
	}
	DPTX_DEBUG_HDCP("write rpt_stream_manage pass\n");
	return 0;

RPT_AUTH_STREAM_MANAGE_ERROR:
	DPTX_ERROR("rpt_auth_stream_management fail: %d\n", ret);
	return ret;
}

static int dptx_hdcp2_msg_repeater_auth_stream_ready(struct dptx_hw_common *tx_comm)
{
	struct dptx_hdcp *tx_hdcp = NULL;
	int ret = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto RPT_AUTH_STREAM_READY_ERROR;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->stream_ready, 0, STREAM_READY_SIZE);
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_M_PRIME_OFFSET,
				 tx_hdcp->stream_ready, STREAM_READY_SIZE);
	if (ret != STREAM_READY_SIZE) {
		/* DPTX_ERROR("read REP_AUTH_STREAM_READY fail, length: %d\n", ret); */
		ret =  -EINVAL;
		goto RPT_AUTH_STREAM_READY_ERROR;
	}

	DPTX_DEBUG_HDCP("read REP_AUTH_STREAM_READY pass\n");
	dptx_hdcp2msg_copy_to_fifo(tx_comm, REP_AUTH_STREAM_READY);
	return 0;

RPT_AUTH_STREAM_READY_ERROR:
	DPTX_ERROR("rpt_auth_stream_ready fail: %d\n", ret);
	return ret;
}

static void hdcp2_cipher_enable(struct dptx_hw_common *tx_comm)
{
	/* enable HDCP transmit */
	dptx_hdcp2_hw_enable_write(tx_comm, true);
	/* enable stream cipher */
	dptx_hdcp2_hw_stream_cipher_write(tx_comm, true);
	/* reset scrambler for all VC channels */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_FORCE_SCRAMBLER_RESET, 0xF);
}

void dptx_hdcp2_send_fifo_intr_handler(struct dptx_hw_common *tx_comm)
{
	int i;
	struct dptx_hdcp *tx_hdcp = NULL;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}

	tx_hdcp = tx_comm->dp_hdcp;
	memset(tx_hdcp->snd_fifo, 0, MAX_FIFO_SIZE);
	tx_hdcp->snd_fifo_len =
		(dptx20_reg_read(tx_comm, CORE_LEVEL, DPTX20_HDCP2_FIFO_STATUS) >> 16) & 0x3ff;

	DPTX_DEBUG_HDCP("send fifo len = %d\n", tx_hdcp->snd_fifo_len);
	for (i = 0; (i < tx_hdcp->snd_fifo_len) && (i < MAX_FIFO_SIZE); i++) {
		tx_hdcp->snd_fifo[i] = dptx20_reg_read(tx_comm, CORE_LEVEL, DPTX20_HDCP2_SND_FIFO);
		DPTX_DEBUG_HDCP("snd_fifo[%d] = 0x%x\n", i, tx_hdcp->snd_fifo[i]);
	}
	/* repeater_auth_send_ack and repeater_auth_stream_manage send FIFO interrupts
	 * come together, so need to save the message data in different buffer to prevent
	 * message be over-written
	 */
	if (tx_hdcp->snd_fifo[0] == 0x10) {
		tx_hdcp->smg_fifo_len = tx_hdcp->snd_fifo_len;
		memcpy(tx_hdcp->snd_fifo_smg, tx_hdcp->snd_fifo, tx_hdcp->snd_fifo_len);
		complete(&tx_hdcp->send_smg_fifo_completion);
		return;
	} else if (tx_hdcp->snd_fifo[0] == 0xf) {
		tx_hdcp->rpt_send_ack_fifo_len = tx_hdcp->snd_fifo_len;
		memcpy(tx_hdcp->rpt_send_ack_fifo, tx_hdcp->snd_fifo, tx_hdcp->snd_fifo_len);
	}
	complete(&tx_hdcp->send_fifo_completion);
}

/* for DP HDCP2X CTS 1b-10, need re-start csm msg when detect M' hash fail */
void dptx_hdcp2x_rpt_smg_hash_fail_process(void *para)
{
	int ret = 0;
	struct dptx_hdcp *dp_hdcp = NULL;
	int stat = 0;

	struct dptx_hw_common *hw_comm = (struct dptx_hw_common *)para;

	if (!hw_comm || !hw_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort csm hash fail process\n");
		return;
	}
	dp_hdcp = hw_comm->dp_hdcp;

	/* for REP_AUTH_STREAM_MANAGE */
	reinit_completion(&dp_hdcp->send_smg_fifo_completion);
	dptx_hdcp2_stream_manage_process(hw_comm, &hw_comm->dp_hdcp->csm_msg);
	stat = wait_for_completion_timeout(&dp_hdcp->send_smg_fifo_completion,
		msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 REP_AUTH_STREAM_MANAGE fifo timeout\n");
		schedule_delayed_work(&hw_comm->reauth_work, 0);
		return;
	}

	ret = dptx_hdcp2_msg_repeater_auth_stream_manage(hw_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth smg send failed\n");
		schedule_delayed_work(&hw_comm->reauth_work, 0);
		return;
	}

	/* The RepeaterAuth_Stream Ready message must be available
	 * for the transmitter to start the read within 100ms from
	 * the time the transmitter finishes writing the
	 * RepeaterAuth_Stream_Manage message parameters to the HDCP
	 * Receiver i.e. after the last byte of StreamID_Type has been written.
	 */
	hdcp_timer_block_wait_ms(10);
	ret = dptx_hdcp2_msg_repeater_auth_stream_ready(hw_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth stream ready read failed\n");
		schedule_delayed_work(&hw_comm->reauth_work, 0);
		return;
	}
	if (dp_hdcp->hdcp_skip_enc)
		return;
	/* wait and then enable hdcp encryption */
	if (dp_hdcp->hdcp_enc_delay_ms > 0)
		hdcp_timer_block_wait_ms(dp_hdcp->hdcp_enc_delay_ms);
	hdcp2_cipher_enable(hw_comm);
}

void dptx_hdcp2x_rpt_process(struct dptx_hw_common *tx_comm)
{
	int ret = 0;
	struct dptx_hdcp *tx_hdcp = NULL;
	int stat = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}

	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp2x_rpt_process\n");
		return;
	}
	tx_hdcp = tx_comm->dp_hdcp;

	/* for REP_AUTH_SEND_ACK */
	reinit_completion(&tx_hdcp->send_fifo_completion);
	/* for REP_AUTH_STREAM_MANAGE */
	reinit_completion(&tx_hdcp->send_smg_fifo_completion);

	ret = dptx_hdcp2_msg_repeater_auth_send_receiver_id_list(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 read rpt rcv_id list failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	stat = wait_for_completion_timeout(&tx_hdcp->send_fifo_completion,
		msecs_to_jiffies(200));
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_ERROR("dptx output disabled, exit rpt_auth_send_ack\n");
		return;
	}
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 REP_AUTH_SEND_ACK fifo time out\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	ret = dptx_hdcp2_msg_repeater_auth_send_ack(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth send ack failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	dptx_hdcp2_stream_manage_process(tx_comm, &tx_comm->dp_hdcp->csm_msg);
	stat = wait_for_completion_timeout(&tx_hdcp->send_smg_fifo_completion,
		msecs_to_jiffies(200));
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp2 CSM send\n");
		return;
	}
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 REP_AUTH_STREAM_MANAGE fifo timeout\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	ret = dptx_hdcp2_msg_repeater_auth_stream_manage(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth smg send failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	/* The RepeaterAuth_Stream Ready message must be available
	 * for the transmitter to start the read within 100ms from
	 * the time the transmitter finishes writing the
	 * RepeaterAuth_Stream_Manage message parameters to the HDCP
	 * Receiver i.e. after the last byte of StreamID_Type has been written.
	 */
	hdcp_timer_block_wait_ms(10);
	ret = dptx_hdcp2_msg_repeater_auth_stream_ready(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth stream ready read failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}
	/* if no hdcp1.x or hdcp2.0/2.1 legacy devices downstream,
	 * then set topo as 1, otherwise, set topo as 0.
	 * bit 1: HDCP2_LEGACY_DEVICE_DOWNSTREAM
	 * bit 0: HDCP1_DEVICE_DOWNSTREAM
	 */
	if ((tx_hdcp->receiver_id_list[1] & 0x3) == 0)
		dptx_hdcptx22_topo_ctrl(tx_comm, SET_HDCP22_TOPO, 1);
	else
		dptx_hdcptx22_topo_ctrl(tx_comm, SET_HDCP22_TOPO, 0);
	if (tx_comm->dp_hdcp->hdcp_skip_enc)
		return;
	/* wait and then enable hdcp encryption */
	if (tx_comm->dp_hdcp->hdcp_enc_delay_ms > 0)
		hdcp_timer_block_wait_ms(tx_comm->dp_hdcp->hdcp_enc_delay_ms);
	hdcp2_cipher_enable(tx_comm);
}

static void dptx_hdcp2_process(struct dptx_hw_common *tx_comm)
{
	int ret = 0;
	struct dptx_hdcp *tx_hdcp = NULL;
	u8 store_type = 0;
	int stat = 0;

	if (!tx_comm || !tx_comm->dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}

	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp auth\n");
		return;
	}
	tx_hdcp = tx_comm->dp_hdcp;
	ret = dptx_hdcp2_msg_read_rx_caps(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("HDCP RX_CAPS read failed!\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	if ((tx_hdcp->rxcap[0] & RXCAP_HDCP_CAPABLE) == 0x0) {
		DPTX_WARNING("RX not support hdcp22, exit hdcp2x auth\n");
		return;
	}

	stat = wait_for_completion_timeout(&tx_hdcp->send_fifo_completion,
		msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 AKE_INIT fifo time out\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	} else {
		ret = dptx_hdcp2_msg_ake_init(tx_comm);
		if (ret < 0) {
			DPTX_ERROR("hdcp2 AKE_INIT send failed\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
	}

	/* for DP HDCP2X CTS 1A-03, should exit hdcp2x auth */
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort read Cert\n");
		return;
	}
	if (!tx_comm->dp_hdcp->type_pos_after_ske)
		dptx_hdcp2_msg_write_type_value(tx_comm);

	if (tx_comm->dp_hdcp->ake_init_delay_ms)
		msleep_interruptible(tx_comm->dp_hdcp->ake_init_delay_ms);
	/* for AKE_NO_STORED_EKM and AKE_STORED_EKM */
	reinit_completion(&tx_hdcp->send_fifo_completion);
	/* read AKE_SEND_CERT */
	ret = dptx_hdcp2_msg_ake_send_cert(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 AKE send cert failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	stat = wait_for_completion_timeout(&tx_hdcp->send_fifo_completion,
			msecs_to_jiffies(200));

	/* for DP HDCP2X 1a-03, should exit hdcp2x auth before send stored_km */
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort Km send\n");
		return;
	}
	/* for H_AVAILABLE */
	reinit_completion(&tx_hdcp->h_available_completion);
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 AKE_NO_STORED_EKM or AKE_STORED_EKM fifo time out\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	} else {
		ret = dptx_hdcp2_msg_handle_stored_km(tx_comm, &store_type);
		if (ret < 0) {
			DPTX_ERROR("hdcp2 stored_km/no_stored_km failed\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
	}

	/* DP HDCP2X CTS 1A-04, should exit hdcp2x auth */
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort hdcp auth\n");
		return;
	}

	/* wait irq 1s for no_stored_km; 200ms for stored_km */
	if (store_type == AKE_NO_STORED_EKM) {
		stat = wait_for_completion_timeout(&tx_hdcp->h_available_completion,
			msecs_to_jiffies(1000));
		/* for AKE_SEND_PAIRING_INFO */
		reinit_completion(&tx_hdcp->pairing_available_completion);
	} else if (store_type == AKE_STORED_EKM) {
		stat = wait_for_completion_timeout(&tx_hdcp->h_available_completion,
			msecs_to_jiffies(200));
	} else {
		DPTX_ERROR("wrong store_type for AKE_EKM\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort h_prime check\n");
		return;
	}

	/* for LC_INIT */
	reinit_completion(&tx_hdcp->send_fifo_completion);
	if (stat == 0) {
		DPTX_ERROR("wait RX_status H_AVAILABLE time out\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	} else {
		ret = dptx_hdcp2_msg_ake_send_h_prime(tx_comm);
		if (ret < 0) {
			DPTX_ERROR("hdcp2 ake_send_h_prime failed\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
	}

	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort hdcp pairing\n");
		return;
	}

	if (store_type == AKE_NO_STORED_EKM) {
		stat = wait_for_completion_timeout(&tx_hdcp->pairing_available_completion,
			msecs_to_jiffies(200));
		if (stat == 0) {
			DPTX_ERROR("wait PAIRING_AVAILABLE time out\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
		ret = dptx_hdcp2_msg_ake_read_pairing_info(tx_comm);
		if (ret < 0) {
			DPTX_ERROR("hdcp2 ake read pairing failed\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
	}

	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort LC_INIT\n");
		return;
	}

	stat = wait_for_completion_timeout(&tx_hdcp->send_fifo_completion,
			msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 LC_INIT fifo time out\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	} else {
		ret = dptx_hdcp2_msg_lc_init(tx_comm);
		if (ret < 0) {
			DPTX_ERROR("hdcp2 lc init failed\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
	}
	/* DP HDCP2X CTS 1A-05, should exit hdcp2x auth */
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort l_prime check\n");
		return;
	}

	hdcp_timer_block_wait_ms(16);
	/* for SKE_SEND_EKS */
	reinit_completion(&tx_hdcp->send_fifo_completion);
	/* tx receiver LC_SEND_L_PRIME within 16ms from tx LC_INIT */
	ret = dptx_hdcp2_msg_lc_read_l_prime(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 lc read l_prime failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	/* DP HDCP2X CTS 1A-06, should exit hdcp2x auth */
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort SKE_SEND_EKS\n");
		return;
	}

	stat = wait_for_completion_timeout(&tx_hdcp->send_fifo_completion,
			msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 SKE_SEND_EKS fifo time out\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}
	/* for REP_AUTH_SEND_RXID_LIST */
	reinit_completion(&tx_hdcp->ready_completion);
	ret = dptx_hdcp2_msg_ske_send_eks(tx_comm);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 ake send eks failed\n");
		schedule_delayed_work(&tx_comm->reauth_work, 0);
		return;
	}

	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_INFO("dptx output disabled, abort repeater check");
		return;
	}

	DPTX_DEBUG_HDCP("rx_cap repeater: %d\n", tx_hdcp->rxcap[2]);
	if (tx_hdcp->rxcap[2] & RXCAP_REPEATER) {
		stat = wait_for_completion_timeout(&tx_hdcp->ready_completion,
			msecs_to_jiffies(3000));

		if (stat == 0) {
			DPTX_ERROR("REP_AUTH_SEND_RXID_LIST rxstatus ready timeout\n");
			schedule_delayed_work(&tx_comm->reauth_work, 0);
			return;
		}
	} else {
		if (tx_comm->dp_hdcp->type_pos_after_ske)
			dptx_hdcp2_msg_write_type_value(tx_comm);
		dptx_hdcptx22_topo_ctrl(tx_comm, SET_HDCP22_TOPO, 1);
		if (tx_comm->dp_hdcp->hdcp_skip_enc)
			return;
		/* wait and then enable hdcp encryption */
		if (tx_comm->dp_hdcp->hdcp_enc_delay_ms > 0)
			hdcp_timer_block_wait_ms(tx_comm->dp_hdcp->hdcp_enc_delay_ms);
		hdcp2_cipher_enable(tx_comm);
	}
}

void dptx_hdcp2x_disable(struct dptx_hw_common *hw_comm)
{
	u8 stop_work_max = 3;
	bool hdcp_work_scheduling = false;

	if (!hw_comm)
		return;
	/* cancel reauth work */
	do {
		if (!cancel_delayed_work_sync(&hw_comm->reauth_work))
			hdcp_work_scheduling = true;
		else
			hdcp_work_scheduling = false;
	} while (--stop_work_max > 0 && hdcp_work_scheduling);

	/* disable hdcp */
	dptx_hdcp_enable_intr(hw_comm, false);
	dptx_hdcp2_hw_stream_cipher_write(hw_comm, false);
	dptx_hdcp2_hw_enable_write(hw_comm, false);
	dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 0);
}

void dptx_hdcp2x_enable(struct dptx_hw_common *tx_comm)
{
	if (!tx_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp2x reauth");
		return;
	}
	DPTX_INFO("start hdcp22 auth\n");
	/* init completion everytime start hdcp22 */
	init_completion(&tx_comm->dp_hdcp->send_fifo_completion);
	init_completion(&tx_comm->dp_hdcp->pairing_available_completion);
	init_completion(&tx_comm->dp_hdcp->h_available_completion);
	init_completion(&tx_comm->dp_hdcp->ready_completion);

	/* clear send fifo */
	memset(tx_comm->dp_hdcp->snd_fifo, 0, sizeof(tx_comm->dp_hdcp->snd_fifo));
	memset(tx_comm->dp_hdcp->snd_fifo_smg, 0, sizeof(tx_comm->dp_hdcp->snd_fifo_smg));
	memset(tx_comm->dp_hdcp->rpt_send_ack_fifo, 0, sizeof(tx_comm->dp_hdcp->rpt_send_ack_fifo));
	/* re-init content stream manage parameters */
	tx_comm->dp_hdcp->csm_msg.seq_num_m = 0;
	tx_comm->dp_hdcp->csm_msg.streamid_type = 0;

	dptx_hdcp2_state_init(tx_comm);
	dptx_hdcp2_pa_core_init(tx_comm);
	dptx_hdcp_enable_intr(tx_comm, true);
	dptx_hdcp2_process(tx_comm);
	DPTX_DEBUG_HDCP("hdcp22 auth finish\n");
}
