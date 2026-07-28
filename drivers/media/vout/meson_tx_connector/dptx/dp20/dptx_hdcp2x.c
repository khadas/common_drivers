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

static void dptx_hdcp2msg_copy_to_fifo(struct dptx_hdcp2x *tx_hdcp, enum hdcp_msgid id)
{
	int i;
	struct dptx_hw_common *hw_comm = NULL;
	u8 to_fifo[MAX_FIFO_SIZE] = {0};
	u32 len = 0;

	if (!tx_hdcp || !tx_hdcp->bind_hw_comm) {
		DPTX_ERROR("hdcp2msg_to_fifo: hw_comm instance NULL\n");
		return;
	}

	hw_comm = tx_hdcp->bind_hw_comm;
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

	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP2_RCV_FIFO, id);
	for (i = 0; i < len; i++)
		dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP2_RCV_FIFO, to_fifo[i]);

	DPTX_DEBUG_HDCP("HDCP2 write data(msg_id: 0x%x) to rcv fifo end, length: %d\n", id, len);
}

static void dptx_hdcp2x_reauth_work(struct work_struct *work)
{
	struct dptx_hdcp2x *dptx_hdcp22_inst = container_of((struct delayed_work *)work,
		struct dptx_hdcp2x, hdcp22_reauth_work);
	struct dptx_hw_common *hw_comm = dptx_hdcp22_inst->bind_hw_comm;

	if (!hw_comm) {
		DPTX_ERROR("hdcp2x reauth: hw_comm NULL\n");
		return;
	}
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp reauth");
		return;
	}
	DPTX_INFO("hdcp2x restart auth\n");
	/* disable hdcp2x before reauth */
	dptx_hdcp2_hw_stream_cipher_write(hw_comm, false);
	dptx_hdcp2_hw_enable_write(hw_comm, false);
	/* re-init content stream manage parameters */
	dptx_hdcp22_inst->csm_msg.seq_num_m = 0;
	dptx_hdcp22_inst->csm_msg.streamid_type = 0;

	complete_all(&dptx_hdcp22_inst->send_fifo_completion);
	complete_all(&dptx_hdcp22_inst->pairing_available_completion);
	complete_all(&dptx_hdcp22_inst->h_available_completion);
	complete_all(&dptx_hdcp22_inst->ready_completion);
	/* re-start hdcp2x auth */
	dptx_hdcp2x_enable(dptx_hdcp22_inst);
}

/* read rx_info first, and then decide the read count */
static int dptx_hdcp2_msg_repeater_auth_send_receiver_id_list(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	u8 device_count = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		ret = -EINVAL;
		goto RPT_RCV_ID_LIST_ERROR;
	}
	hw_comm = dp_hdcp->bind_hw_comm;
	memset(dp_hdcp->receiver_id_list, 0, RCVID_LIST_SIZE);
	/* rx_info, seq_num_v, v, receiver id list */
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_RX_INFO_OFFSET,
				 dp_hdcp->receiver_id_list, RX_INFO_SIZE);

	if (ret != RX_INFO_SIZE) {
		/* DPTX_ERROR("read repeater RX_INFO fail, length: %d\n", ret); */
		ret = -EIO;
		goto RPT_RCV_ID_LIST_ERROR;
	}
	DPTX_DEBUG_HDCP("RX_INFO[0~1] = 0x%02x%02x\n",
		dp_hdcp->receiver_id_list[0], dp_hdcp->receiver_id_list[1]);

	device_count = ((dp_hdcp->receiver_id_list[0] & 0x1) << 4) +
		(dp_hdcp->receiver_id_list[1] >> 4);
	/* HDCP spec: max 31 downstream devices */
	if (device_count > HDCP2X_MAX_DEV ||
	    RX_INFO_SIZE + 3 + 16 + device_count * 5 > RCVID_LIST_SIZE ||
	    RX_INFO_SIZE + 3 + 16 + device_count * 5 > MAX_FIFO_SIZE) {
		DPTX_ERROR("invalid device_count %d\n", device_count);
		ret = -EINVAL;
		goto RPT_RCV_ID_LIST_ERROR;
	}
	dp_hdcp->rcv_list_len = 3 + 16 + device_count * 5;

	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_SEQ_NUM_V_OFFSET,
				dp_hdcp->receiver_id_list + RX_INFO_SIZE, dp_hdcp->rcv_list_len);
	if (ret != dp_hdcp->rcv_list_len) {
		/* DPTX_ERROR("read RPT_AUTH_SEND_RXID_LIST fail, length: %d\n", ret); */
		ret = -EIO;
		goto RPT_RCV_ID_LIST_ERROR;
	}
	DPTX_DEBUG_HDCP("read RPT_AUTH_SEND_RXID_LIST pass\n");
	dptx_hdcp2msg_copy_to_fifo(dp_hdcp, REP_AUTH_SEND_RXID_LIST);
	return 0;

RPT_RCV_ID_LIST_ERROR:
	DPTX_ERROR("rpt_auth_send_rcv_id_list error: %d\n", ret);
	return ret;
}

static int dptx_hdcp2_msg_repeater_auth_send_ack(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		ret = -EINVAL;
		goto RPT_AUTH_SEND_ACK_ERROR;
	}
	hw_comm = dp_hdcp->bind_hw_comm;

	if (dp_hdcp->rpt_send_ack_fifo[0] != REP_AUTH_SEND_ACK) {
		/* DPTX_ERROR("msg id[0x%x] not match REP_AUTH_SEND_ACK\n",
		 * tx_hdcp->rpt_send_ack_fifo[0]);
		 */
		ret = -EFAULT;
		goto RPT_AUTH_SEND_ACK_ERROR;
	}

	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_V_OFFSET,
					&dp_hdcp->rpt_send_ack_fifo[1],
					dp_hdcp->rpt_send_ack_fifo_len - 1);
	if (ret != dp_hdcp->rpt_send_ack_fifo_len - 1) {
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

static int dptx_hdcp2_msg_repeater_auth_stream_manage(struct dptx_hdcp2x *dp_hdcp)
{
	struct dptx_hw_common *hw_comm = NULL;
	int ret = 0;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		ret = -EINVAL;
		goto RPT_AUTH_STREAM_MANAGE_ERROR;
	}
	hw_comm = dp_hdcp->bind_hw_comm;
	if (dp_hdcp->snd_fifo_smg[0] != REP_AUTH_STREAM_MANAGE) {
		/* DPTX_ERROR("msg id[0x%x] not match STREAM_MANAGE\n",
		 * tx_hdcp->snd_fifo_smg[0]);
		 */
		ret = -EFAULT;
		goto RPT_AUTH_STREAM_MANAGE_ERROR;
	}

	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_SEQ_NUM_M_OFFSET,
					&dp_hdcp->snd_fifo_smg[1],
					dp_hdcp->smg_fifo_len - 1);
	if (ret != dp_hdcp->smg_fifo_len - 1) {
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

static int dptx_hdcp2_msg_repeater_auth_stream_ready(struct dptx_hdcp2x *dp_hdcp)
{
	struct dptx_hw_common *hw_comm = NULL;
	int ret = 0;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		ret = -EINVAL;
		goto RPT_AUTH_STREAM_READY_ERROR;
	}
	hw_comm = dp_hdcp->bind_hw_comm;

	memset(dp_hdcp->stream_ready, 0, STREAM_READY_SIZE);
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_M_PRIME_OFFSET,
				 dp_hdcp->stream_ready, STREAM_READY_SIZE);
	if (ret != STREAM_READY_SIZE) {
		/* DPTX_ERROR("read REP_AUTH_STREAM_READY fail, length: %d\n", ret); */
		ret =  -EINVAL;
		goto RPT_AUTH_STREAM_READY_ERROR;
	}

	DPTX_DEBUG_HDCP("read REP_AUTH_STREAM_READY pass\n");
	dptx_hdcp2msg_copy_to_fifo(dp_hdcp, REP_AUTH_STREAM_READY);
	return 0;

RPT_AUTH_STREAM_READY_ERROR:
	DPTX_ERROR("rpt_auth_stream_ready fail: %d\n", ret);
	return ret;
}

static void hdcp_timer_block_wait_ms(u32 ms)
{
	msleep_interruptible(ms);
}

static void dptx_hdcp2x_rpt_work(struct work_struct *work)
{
	int ret = 0;
	int stat = 0;
	struct dptx_hw_common *hw_comm = NULL;
	struct dptx_hdcp2x *dp_hdcp = container_of((struct delayed_work *)work,
		struct dptx_hdcp2x, hdcp22_rpt_work);

	hw_comm = dp_hdcp->bind_hw_comm;
	if (!hw_comm) {
		DPTX_ERROR("hw_comm instance NULL\n");
		return;
	}
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp2x_rpt_process\n");
		return;
	}

	/* for REP_AUTH_SEND_ACK */
	reinit_completion(&dp_hdcp->send_fifo_completion);
	/* for REP_AUTH_STREAM_MANAGE */
	reinit_completion(&dp_hdcp->send_smg_fifo_completion);

	ret = dptx_hdcp2_msg_repeater_auth_send_receiver_id_list(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 read rpt rcv_id list failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	stat = wait_for_completion_timeout(&dp_hdcp->send_fifo_completion,
		msecs_to_jiffies(200));
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_ERROR("dptx output disabled, exit rpt_auth_send_ack\n");
		return;
	}
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 REP_AUTH_SEND_ACK fifo time out\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	ret = dptx_hdcp2_msg_repeater_auth_send_ack(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth send ack failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	dptx_hdcp2_stream_manage_process(hw_comm, &dp_hdcp->csm_msg);
	stat = wait_for_completion_timeout(&dp_hdcp->send_smg_fifo_completion,
		msecs_to_jiffies(200));
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp2 CSM send\n");
		return;
	}
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 REP_AUTH_STREAM_MANAGE fifo timeout\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	ret = dptx_hdcp2_msg_repeater_auth_stream_manage(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth smg send failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	/* The RepeaterAuth_Stream Ready message must be available
	 * for the transmitter to start the read within 100ms from
	 * the time the transmitter finishes writing the
	 * RepeaterAuth_Stream_Manage message parameters to the HDCP
	 * Receiver i.e. after the last byte of StreamID_Type has been written.
	 */
	hdcp_timer_block_wait_ms(10);
	ret = dptx_hdcp2_msg_repeater_auth_stream_ready(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth stream ready read failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	/* update downstream topology per receiver_id_list */
	if ((dp_hdcp->receiver_id_list[1] & 0x3) == 0)
		dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 1);
	else
		dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 0);
	if (dp_hdcp->hdcp_skip_enc)
		return;
	/* wait and then enable hdcp encryption */
	if (dp_hdcp->hdcp_enc_delay_ms > 0)
		hdcp_timer_block_wait_ms(dp_hdcp->hdcp_enc_delay_ms);
	hdcp2_cipher_enable(hw_comm);
}

struct dptx_hdcp2x *dptx20_hdcp22_inst_init(struct hdcptx_common *hdcptx_comm)
{
	struct dptx_hdcp2x *dp_hdcp = NULL;

	if (!hdcptx_comm) {
		DPTX_ERROR("dptx_hdcp22 dptx_hdcp_priv NULL!\n");
		return NULL;
	}
	dp_hdcp = kzalloc(sizeof(*dp_hdcp), GFP_KERNEL);
	if (!dp_hdcp) {
		DPTX_ERROR("dptx_hdcp22 data alloc fail!\n");
		return NULL;
	}
	/* tx_cap must use the fixed value */
	dp_hdcp->tx_cap = 0x20000;
	dp_hdcp->hdcp_enc_delay_ms = 200;
	dp_hdcp->type_pos_after_ske = true;
	/* init parameters for content stream management */
	dp_hdcp->csm_msg.seq_num_m = 0;
	dp_hdcp->csm_msg.streamid_type = 0;
	/* for HDCP2X CTS 1A-09, need wait for TE prepare revoked CERT */
	dp_hdcp->ake_init_delay_ms = 10;
	/* for 1b-10: invalid M', need to use hash-fail intr to send new smg;
	 * for 1b-09: auth fail intr will come after seq_num_V rollover,
	 * but it's no necessary to use this fail intr to reauth as
	 * repeater_auth_send_ack send fifo will timeout, and will reauth
	 */
	dp_hdcp->enable_8051_intr_handle = true;
	dp_hdcp->bind_hw_comm = hdcptx_comm->bind_hw_comm;

	init_completion(&dp_hdcp->send_fifo_completion);
	init_completion(&dp_hdcp->send_smg_fifo_completion);
	init_completion(&dp_hdcp->pairing_available_completion);
	init_completion(&dp_hdcp->h_available_completion);
	init_completion(&dp_hdcp->ready_completion);
	INIT_DELAYED_WORK(&dp_hdcp->hdcp22_reauth_work, dptx_hdcp2x_reauth_work);
	INIT_DELAYED_WORK(&dp_hdcp->hdcp22_rpt_work, dptx_hdcp2x_rpt_work);
	return dp_hdcp;
}

/* the caller owns dp_hdcp and must kfree it. */
void dptx20_hdcp22_inst_uninit(struct dptx_hdcp2x *dp_hdcp)
{
	u8 max_loops = 3;

	if (!dp_hdcp)
		return;
	/* double confirm all work canceled */
	do {
		cancel_delayed_work_sync(&dp_hdcp->hdcp22_reauth_work);
		cancel_delayed_work_sync(&dp_hdcp->hdcp22_rpt_work);
		max_loops--;
	} while (max_loops > 0 &&
		(delayed_work_pending(&dp_hdcp->hdcp22_reauth_work) ||
		delayed_work_pending(&dp_hdcp->hdcp22_rpt_work)));
}

static int dptx_hdcp2_msg_read_rx_caps(struct dptx_hdcp2x *dp_hdcp)
{
	u8 rx_cap[RX_CAPS_LEN] = {0};
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET,
		rx_cap, RX_CAPS_LEN);
	if (ret != RX_CAPS_LEN) {
		memset(dp_hdcp->rxcap, 0x0, sizeof(dp_hdcp->rxcap));
		DPTX_INFO("warning: rx_caps read length(%d) != 3\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("Rx_Caps[0~2] = 0x%02x%02x%02x\n",
		rx_cap[0], rx_cap[1], rx_cap[2]);

	memcpy(dp_hdcp->rxcap, rx_cap, RX_CAPS_LEN);
	return 0;
}

static int dptx_hdcp2_msg_ake_init(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto AKE_INIT_FAIL;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	if (dp_hdcp->snd_fifo[0] != AKE_INIT) {
		/* DPTX_ERROR("msg id(%d) not match LC_INIT\n", tx_hdcp->snd_fifo[0]); */
		ret = -EINVAL;
		goto AKE_INIT_FAIL;
	}

	/* fifo need send start at byte1, and len - 1 */
	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_RTX_OFFSET,
		&dp_hdcp->snd_fifo[1], dp_hdcp->snd_fifo_len - 1);
	if (ret != dp_hdcp->snd_fifo_len - 1) {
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
static void dptx_set_hw_hdcp2_type(struct dptx_hw_common *hw_comm, int val)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP_RTX_63_32, val ? (1 << 24) : 0);
}

/* aux send dp hdcp type */
static int dptx_set_aux_hdcp2_type(struct dptx_hw_common *hw_comm, int val)
{
	int ret = 0;
	u8 data = !!val;

	if (!hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_STREAM_TYPE_OFFSET, &data, 1);
	if (ret != 1) {
		DPTX_ERROR("send Type fail, length: %d", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("send Type pass, length: %d", ret);

	return 0;
}

static int dptx_hdcp2_msg_write_type_value(struct dptx_hdcp2x *dp_hdcp)
{
	u8 hdcp_type = 0;
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}
	hdcp_type = dp_hdcp->hdcp_type;
	hw_comm = dp_hdcp->bind_hw_comm;

	/* skip type for repeater */
	if (dp_hdcp->rxcap[2] & RXCAP_REPEATER) {
		DPTX_INFO("skip Type for downstream repeater\n");
		return 0;
	}

	dptx_set_hw_hdcp2_type(hw_comm, hdcp_type);
	ret = dptx_set_aux_hdcp2_type(hw_comm, hdcp_type);
	return ret;
}

static int dptx_hdcp2_msg_ake_send_cert(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	memset(dp_hdcp->ake_send_cert_fifo, 0, AKE_SEND_CERT_FIFO);
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_CERT_RX_OFFSET,
				dp_hdcp->ake_send_cert_fifo, AKE_SEND_CERT_FIFO);
	if (ret != AKE_SEND_CERT_FIFO) {
		DPTX_ERROR("read AKE_SEND_CERT fail, ret:%d\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("AKE_SEND_CERT rcv_id: %02x%02x%02x%02x%02x\n",
		dp_hdcp->ake_send_cert_fifo[0],
		dp_hdcp->ake_send_cert_fifo[1],
		dp_hdcp->ake_send_cert_fifo[2],
		dp_hdcp->ake_send_cert_fifo[3],
		dp_hdcp->ake_send_cert_fifo[4]);
	/* refer to AKE_Send_Cert message in DP Spec, RX_CAPS offset: 530 */
	memcpy(dp_hdcp->rxcap, &dp_hdcp->ake_send_cert_fifo[530], RX_CAPS_LEN);
	dptx_hdcp2msg_copy_to_fifo(dp_hdcp, AKE_SEND_CERT);
	return 0;
}

static int dptx_hdcp2_msg_handle_stored_km(struct dptx_hdcp2x *dp_hdcp, u8 *type)
{
	u32 addr;
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	if (dp_hdcp->snd_fifo[0] == AKE_NO_STORED_EKM) {
		addr = DP_HDCP_2_2_REG_EKPUB_KM_OFFSET;
		*type = AKE_NO_STORED_EKM;
		DPTX_DEBUG_HDCP("send no_stored_km, length: %d\n", dp_hdcp->snd_fifo_len - 1);
	} else if (dp_hdcp->snd_fifo[0] == AKE_STORED_EKM) {
		addr = DP_HDCP_2_2_REG_EKH_KM_WR_OFFSET;
		*type = AKE_STORED_EKM;
		DPTX_DEBUG_HDCP("send stored_km, length: %d\n", dp_hdcp->snd_fifo_len - 1);
	} else {
		DPTX_ERROR("invalid AKE_NO_STORED_EKM / AKE_STORED_EKM msg id: 0x%x\n",
			dp_hdcp->snd_fifo[0]);
		return -EINVAL;
	}

	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, addr, &dp_hdcp->snd_fifo[1],
				dp_hdcp->snd_fifo_len - 1);

	if (ret != dp_hdcp->snd_fifo_len - 1) {
		DPTX_ERROR("send stored_km/no_stored_km fail, length: %d\n", ret);
		return -EIO;
	}

	return 0;
}

static int dptx_hdcp2_msg_ake_send_h_prime(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	memset(dp_hdcp->h_prime_fifo, 0, H_PRIME_SIZE);
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_HPRIME_OFFSET,
		dp_hdcp->h_prime_fifo, H_PRIME_SIZE);
	if (ret != H_PRIME_SIZE) {
		DPTX_ERROR("read h_prime fail, length: %d\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("read h_prime pass, length: %d\n", ret);
	dptx_hdcp2msg_copy_to_fifo(dp_hdcp, AKE_SEND_H_PRIME);

	return 0;
}

static int dptx_hdcp2_msg_ake_read_pairing_info(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return -EINVAL;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	memset(dp_hdcp->ekhkm_fifo, 0, EKHKM_SIZE);
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_EKH_KM_RD_OFFSET,
				 dp_hdcp->ekhkm_fifo, EKHKM_SIZE);
	if (ret != EKHKM_SIZE) {
		DPTX_ERROR("read AKE_Send_Paring_info fail, length: %d\n", ret);
		return -EIO;
	}
	DPTX_DEBUG_HDCP("read AKE_Send_Paring_info pass, length: %d\n", ret);
	dptx_hdcp2msg_copy_to_fifo(dp_hdcp, AKE_SEND_PAIRING_INFO);

	return 0;
}

static int dptx_hdcp2_msg_lc_init(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto LC_INIT_ERROR;
	}

	hw_comm = dp_hdcp->bind_hw_comm;
	if (dp_hdcp->snd_fifo[0] != LC_INIT) {
		/* DPTX_ERROR("msg id(%d) not match LC_INIT\n", tx_hdcp->snd_fifo[0]); */
		ret = -EFAULT;
		goto LC_INIT_ERROR;
	}

	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_RN_OFFSET,
				  &dp_hdcp->snd_fifo[1], dp_hdcp->snd_fifo_len - 1);
	if (ret != dp_hdcp->snd_fifo_len - 1) {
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

static int dptx_hdcp2_msg_lc_read_l_prime(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		/* DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n"); */
		ret = -EINVAL;
		goto LC_READ_L_PRIME_FAIL;
	}
	hw_comm = dp_hdcp->bind_hw_comm;

	memset(dp_hdcp->l_prime_fifo, 0, L_PRIME_SIZE);
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_L_PRIME_OFFSET,
				 dp_hdcp->l_prime_fifo, L_PRIME_SIZE);
	if (ret != L_PRIME_SIZE) {
		/* DPTX_ERROR("read LC_SEND_L_PRIME fail, length: %d\n", ret); */
		ret = -EIO;
		goto LC_READ_L_PRIME_FAIL;
	}
	DPTX_DEBUG_HDCP("read LC_SEND_L_PRIME pass\n");
	dptx_hdcp2msg_copy_to_fifo(dp_hdcp, LC_SEND_L_PRIME);
	return 0;

LC_READ_L_PRIME_FAIL:
	DPTX_ERROR("lc_read_l_prime fail: %d\n", ret);
	return ret;
}

static int dptx_hdcp2_msg_ske_send_eks(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		ret = -EINVAL;
		goto SKE_ERROR;
	}
	hw_comm = dp_hdcp->bind_hw_comm;
	if (dp_hdcp->snd_fifo[0] != SKE_SEND_EKS) {
		/* DPTX_ERROR("msg id[%d] not match SKE_SEND_EKS\n", tx_hdcp->snd_fifo[0]); */
		ret = -EFAULT;
		goto SKE_ERROR;
	}

	ret = dptx_aux_write_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_EDKEY_KS_OFFSET,
					&dp_hdcp->snd_fifo[1],
					dp_hdcp->snd_fifo_len - 1);
	if (ret != dp_hdcp->snd_fifo_len - 1) {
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

void dptx_hdcp2_send_fifo_intr_handler(struct dptx_hdcp_priv *p_hdcp)
{
	int i;
	struct dptx_hw_common *hw_comm = NULL;
	struct dptx_hdcp2x *dp_hdcp = NULL;

	if (!p_hdcp || !p_hdcp->dptx_hdcp22_inst)
		return;
	dp_hdcp = p_hdcp->dptx_hdcp22_inst;
	hw_comm = dp_hdcp->bind_hw_comm;
	if (!hw_comm) {
		DPTX_ERROR("hw_comm instance NULL\n");
		return;
	}

	memset(dp_hdcp->snd_fifo, 0, MAX_FIFO_SIZE);
	dp_hdcp->snd_fifo_len =
		(dptx20_reg_read(hw_comm, CORE_LEVEL, DPTX20_HDCP2_FIFO_STATUS) >> 16) & 0x3ff;

	if (dp_hdcp->snd_fifo_len == 0 || dp_hdcp->snd_fifo_len > MAX_FIFO_SIZE) {
		DPTX_WARNING("abnormal snd_fifo_len %d\n", dp_hdcp->snd_fifo_len);
		return;
	}
	DPTX_DEBUG_HDCP("send fifo len = %d\n", dp_hdcp->snd_fifo_len);
	for (i = 0; (i < dp_hdcp->snd_fifo_len) && (i < MAX_FIFO_SIZE); i++) {
		dp_hdcp->snd_fifo[i] = dptx20_reg_read(hw_comm, CORE_LEVEL, DPTX20_HDCP2_SND_FIFO);
		DPTX_DEBUG_HDCP("snd_fifo[%d] = 0x%x\n", i, dp_hdcp->snd_fifo[i]);
	}
	/* repeater_auth_send_ack and repeater_auth_stream_manage send FIFO interrupts
	 * come together, so need to save the message data in different buffer to prevent
	 * message be over-written
	 */
	if (dp_hdcp->snd_fifo[0] == 0x10) {
		dp_hdcp->smg_fifo_len = dp_hdcp->snd_fifo_len;
		memcpy(dp_hdcp->snd_fifo_smg, dp_hdcp->snd_fifo, dp_hdcp->snd_fifo_len);
		complete(&dp_hdcp->send_smg_fifo_completion);
		return;
	} else if (dp_hdcp->snd_fifo[0] == 0xf) {
		dp_hdcp->rpt_send_ack_fifo_len = dp_hdcp->snd_fifo_len;
		memcpy(dp_hdcp->rpt_send_ack_fifo, dp_hdcp->snd_fifo, dp_hdcp->snd_fifo_len);
	}
	complete(&dp_hdcp->send_fifo_completion);
}

/* for DP HDCP2X CTS 1b-10, need re-start csm msg when detect M' hash fail */
static void dptx_hdcp2x_rpt_smg_hash_fail_process(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	int stat = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}
	hw_comm = dp_hdcp->bind_hw_comm;

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort csm hash fail process\n");
		return;
	}

	/* for REP_AUTH_STREAM_MANAGE */
	reinit_completion(&dp_hdcp->send_smg_fifo_completion);
	dptx_hdcp2_stream_manage_process(hw_comm, &dp_hdcp->csm_msg);
	stat = wait_for_completion_timeout(&dp_hdcp->send_smg_fifo_completion,
		msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 REP_AUTH_STREAM_MANAGE fifo timeout\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	ret = dptx_hdcp2_msg_repeater_auth_stream_manage(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth smg send failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	/* The RepeaterAuth_Stream Ready message must be available
	 * for the transmitter to start the read within 100ms from
	 * the time the transmitter finishes writing the
	 * RepeaterAuth_Stream_Manage message parameters to the HDCP
	 * Receiver i.e. after the last byte of StreamID_Type has been written.
	 */
	hdcp_timer_block_wait_ms(10);
	ret = dptx_hdcp2_msg_repeater_auth_stream_ready(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 rpt auth stream ready read failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	/* if no hdcp1.x or hdcp2.0/2.1 legacy devices downstream,
	 * then set topo as 1, otherwise, set topo as 0.
	 * bit 1: HDCP2_LEGACY_DEVICE_DOWNSTREAM
	 * bit 0: HDCP1_DEVICE_DOWNSTREAM
	 */
	if ((dp_hdcp->receiver_id_list[1] & 0x3) == 0)
		dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 1);
	else
		dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 0);
	if (dp_hdcp->hdcp_skip_enc)
		return;
	/* wait and then enable hdcp encryption */
	if (dp_hdcp->hdcp_enc_delay_ms > 0)
		hdcp_timer_block_wait_ms(dp_hdcp->hdcp_enc_delay_ms);
	hdcp2_cipher_enable(hw_comm);
}

static void dptx_hdcp2_process(struct dptx_hdcp2x *dp_hdcp)
{
	int ret = 0;
	u8 store_type = 0;
	int stat = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}
	hw_comm = dp_hdcp->bind_hw_comm;
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp auth\n");
		return;
	}
	ret = dptx_hdcp2_msg_read_rx_caps(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("HDCP RX_CAPS read failed!\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	if ((dp_hdcp->rxcap[0] & RXCAP_HDCP_CAPABLE) == 0x0) {
		DPTX_WARNING("RX not support hdcp22, exit hdcp2x auth\n");
		return;
	}

	stat = wait_for_completion_timeout(&dp_hdcp->send_fifo_completion,
		msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 AKE_INIT fifo time out\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	ret = dptx_hdcp2_msg_ake_init(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 AKE_INIT send failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	/* for DP HDCP2X CTS 1A-03, should exit hdcp2x auth */
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort read Cert\n");
		return;
	}
	if (!dp_hdcp->type_pos_after_ske)
		dptx_hdcp2_msg_write_type_value(dp_hdcp);

	if (dp_hdcp->ake_init_delay_ms)
		msleep_interruptible(dp_hdcp->ake_init_delay_ms);
	/* for AKE_NO_STORED_EKM and AKE_STORED_EKM */
	reinit_completion(&dp_hdcp->send_fifo_completion);
	/* read AKE_SEND_CERT */
	ret = dptx_hdcp2_msg_ake_send_cert(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 AKE send cert failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	stat = wait_for_completion_timeout(&dp_hdcp->send_fifo_completion,
			msecs_to_jiffies(200));

	/* for DP HDCP2X 1a-03, should exit hdcp2x auth before send stored_km */
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort Km send\n");
		return;
	}
	/* for H_AVAILABLE */
	reinit_completion(&dp_hdcp->h_available_completion);
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 AKE_NO_STORED_EKM or AKE_STORED_EKM fifo time out\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	ret = dptx_hdcp2_msg_handle_stored_km(dp_hdcp, &store_type);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 stored_km/no_stored_km failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	/* DP HDCP2X CTS 1A-04, should exit hdcp2x auth */
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort hdcp auth\n");
		return;
	}

	/* wait irq 1s for no_stored_km; 200ms for stored_km */
	if (store_type == AKE_NO_STORED_EKM) {
		stat = wait_for_completion_timeout(&dp_hdcp->h_available_completion,
			msecs_to_jiffies(1000));
		/* for AKE_SEND_PAIRING_INFO */
		reinit_completion(&dp_hdcp->pairing_available_completion);
	} else if (store_type == AKE_STORED_EKM) {
		stat = wait_for_completion_timeout(&dp_hdcp->h_available_completion,
			msecs_to_jiffies(200));
	} else {
		DPTX_ERROR("wrong store_type for AKE_EKM\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort h_prime check\n");
		return;
	}

	/* for LC_INIT */
	reinit_completion(&dp_hdcp->send_fifo_completion);
	if (stat == 0) {
		DPTX_ERROR("wait RX_status H_AVAILABLE time out\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	ret = dptx_hdcp2_msg_ake_send_h_prime(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 ake_send_h_prime failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort hdcp pairing\n");
		return;
	}

	if (store_type == AKE_NO_STORED_EKM) {
		stat = wait_for_completion_timeout(&dp_hdcp->pairing_available_completion,
			msecs_to_jiffies(200));
		if (stat == 0) {
			DPTX_ERROR("wait PAIRING_AVAILABLE time out\n");
			schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
			return;
		}
		ret = dptx_hdcp2_msg_ake_read_pairing_info(dp_hdcp);
		if (ret < 0) {
			DPTX_ERROR("hdcp2 ake read pairing failed\n");
			schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
			return;
		}
	}

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort LC_INIT\n");
		return;
	}

	stat = wait_for_completion_timeout(&dp_hdcp->send_fifo_completion,
			msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 LC_INIT fifo time out\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	ret = dptx_hdcp2_msg_lc_init(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 lc init failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	/* DP HDCP2X CTS 1A-05, should exit hdcp2x auth */
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort l_prime check\n");
		return;
	}

	hdcp_timer_block_wait_ms(16);
	/* for SKE_SEND_EKS */
	reinit_completion(&dp_hdcp->send_fifo_completion);
	/* tx receiver LC_SEND_L_PRIME within 16ms from tx LC_INIT */
	ret = dptx_hdcp2_msg_lc_read_l_prime(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 lc read l_prime failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	/* DP HDCP2X CTS 1A-06, should exit hdcp2x auth */
	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, abort SKE_SEND_EKS\n");
		return;
	}

	stat = wait_for_completion_timeout(&dp_hdcp->send_fifo_completion,
			msecs_to_jiffies(200));
	if (stat == 0) {
		DPTX_ERROR("wait hdcp2 SKE_SEND_EKS fifo time out\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}
	/* for REP_AUTH_SEND_RXID_LIST */
	reinit_completion(&dp_hdcp->ready_completion);
	ret = dptx_hdcp2_msg_ske_send_eks(dp_hdcp);
	if (ret < 0) {
		DPTX_ERROR("hdcp2 ake send eks failed\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
		return;
	}

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_INFO("dptx output disabled, abort repeater check");
		return;
	}

	DPTX_DEBUG_HDCP("rx_cap repeater: %d\n", dp_hdcp->rxcap[2]);
	if (dp_hdcp->rxcap[2] & RXCAP_REPEATER) {
		stat = wait_for_completion_timeout(&dp_hdcp->ready_completion,
			msecs_to_jiffies(3000));

		if (stat == 0) {
			DPTX_ERROR("REP_AUTH_SEND_RXID_LIST rxstatus ready timeout\n");
			schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work, 0);
			return;
		}
	} else {
		if (dp_hdcp->type_pos_after_ske)
			dptx_hdcp2_msg_write_type_value(dp_hdcp);
		dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 1);
		if (dp_hdcp->hdcp_skip_enc)
			return;
		/* wait and then enable hdcp encryption */
		if (dp_hdcp->hdcp_enc_delay_ms > 0)
			hdcp_timer_block_wait_ms(dp_hdcp->hdcp_enc_delay_ms);
		hdcp2_cipher_enable(hw_comm);
	}
}

void dptx_hdcp2x_cp_irq_handle(void *dp_hdcp_data, u8 rx_status)
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)dp_hdcp_data;
	struct dptx_hdcp2x *dp_hdcp = NULL;

	if (!p_hdcp || !p_hdcp->dptx_hdcp22_inst)
		return;

	DPTX_DEBUG_HDCP("rx_status: 0x%x\n", rx_status);
	dp_hdcp = p_hdcp->dptx_hdcp22_inst;
	dp_hdcp->rxstatus = rx_status;

	/*
	 * When set to one, indicates that loss of
	 * cipher synchronization was detected at
	 * the HDCP Receiver during a link integrity check.
	 * This value must be reset by the HDCP Receiver on
	 * every new authentication request by the HDCP Transmitter
	 * as indicated by a write of the AKE_Init message.
	 */
	if (rx_status & DP_RXSTATUS_LINK_INTEGRITY_FAILURE) {
		DPTX_WARNING("HDCP2X RX_STATUS_LINK_INTEGRITY\n");
		if (dp_hdcp->ignore_link_integrity) {
			DPTX_DEBUG_HDCP("skip LINK_INTEGRITY_FAILURE process\n");
			return;
		}
		/* refer to DP HDCP2X CTS Spec Ref-1A-11 */
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work,
			msecs_to_jiffies(200));
	}

	/* When set to one, indicates that the upstream side
	 * of the HDCP Repeater has transitioned in to an
	 * unauthenticated state from State C5, when State C5 is
	 * implemented in parallel with State C8, or from State
	 * C6 (See Section 2.10.3). The HDCP Transmitter may
	 * initiate re-authentication with the HDCP Repeater.
	 * This value must be reset by the HDCP Receiver on
	 * every new authentication request by the HDCP Transmitter
	 * as indicated by a write of the AKE_Init message.
	 */
	if (rx_status & DP_RXSTATUS_REAUTH_REQ) {
		DPTX_WARNING("HDCP2X RX_STATUS_REAUTH_REQ\n");
		schedule_delayed_work(&dp_hdcp->hdcp22_reauth_work,
			msecs_to_jiffies(200));
	}

	/*
	 * When set to one, indicates that Ekh(km) is available
	 * for reading at the HDCP Receiver. This value must be
	 * reset by the HDCP Receiver as soon as Ekh(km)is read
	 * by the HDCP Transmitter.
	 *
	 * PAIRING_AVAILABLE and read AKE_Send_Pairing_Info,
	 * 200ms ready, 5ms read done
	 */
	if (rx_status & DP_RXSTATUS_PAIRING_AVAILABLE)
		complete(&dp_hdcp->pairing_available_completion);

	/* H_AVAILABLE read AKE_Send_H_prime, 1s ake_no_store_km,
	 * 200ms ake_store_km
	 */
	if (rx_status & DP_RXSTATUS_H_AVAILABLE)
		complete(&dp_hdcp->h_available_completion);

	/* READY */
	if (rx_status & DP_RXSTATUS_READY) {
		complete(&dp_hdcp->ready_completion);
		if (dp_hdcp->rxcap[2] & RXCAP_REPEATER)
			schedule_delayed_work(&dp_hdcp->hdcp22_rpt_work,
				msecs_to_jiffies(200));
		else
			DPTX_WARNING("not handle RX_status_ready CP_IRQ for sink device!\n");
	}
}

void dptx_hdcp2x_disable(struct dptx_hdcp2x *dp_hdcp)
{
	bool hdcp_work_scheduling = false;
	struct dptx_hw_common *hw_comm = NULL;
	bool reauth_pending = false;
	bool rpt_pending = false;
	u8 max_loops = 3;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm) {
		DPTX_ERROR("dptx_hdcp22 hw_comm NULL!\n");
		return;
	}
	hw_comm = dp_hdcp->bind_hw_comm;

	/* disable the intr first so no new hdcp22_*_work can be scheduled,
	 * then cancel pending works
	 */
	dptx_hdcp_enable_intr(hw_comm, false);
	/* cancel reauth and repeater work */
	do {
		reauth_pending = !cancel_delayed_work_sync(&dp_hdcp->hdcp22_reauth_work);
		rpt_pending = !cancel_delayed_work_sync(&dp_hdcp->hdcp22_rpt_work);
		hdcp_work_scheduling = reauth_pending || rpt_pending;
		max_loops--;
	} while (hdcp_work_scheduling && max_loops > 0);
	dptx_hdcp2_hw_stream_cipher_write(hw_comm, false);
	dptx_hdcp2_hw_enable_write(hw_comm, false);
	dptx_hdcptx22_topo_ctrl(hw_comm, SET_HDCP22_TOPO, 0);
}

void dptx_hdcp2x_enable(struct dptx_hdcp2x *dp_hdcp)
{
	struct dptx_hw_common *hw_comm = NULL;

	if (!dp_hdcp || !dp_hdcp->bind_hw_comm)
		return;
	hw_comm = dp_hdcp->bind_hw_comm;

	if (!hw_comm->dptx_hw_output_ready) {
		DPTX_WARNING("dptx output disabled, exit hdcp2x reauth");
		return;
	}
	DPTX_INFO("start hdcp22 auth\n");
	/* init completion everytime start hdcp22 */
	init_completion(&dp_hdcp->send_fifo_completion);
	init_completion(&dp_hdcp->pairing_available_completion);
	init_completion(&dp_hdcp->h_available_completion);
	init_completion(&dp_hdcp->ready_completion);

	/* clear send fifo */
	memset(dp_hdcp->snd_fifo, 0, sizeof(dp_hdcp->snd_fifo));
	memset(dp_hdcp->snd_fifo_smg, 0, sizeof(dp_hdcp->snd_fifo_smg));
	memset(dp_hdcp->rpt_send_ack_fifo, 0, sizeof(dp_hdcp->rpt_send_ack_fifo));
	/* re-init content stream manage parameters */
	dp_hdcp->csm_msg.seq_num_m = 0;
	dp_hdcp->csm_msg.streamid_type = 0;

	dptx_hdcp2_state_init(hw_comm);
	dptx_hdcp2_pa_core_init(hw_comm);
	/* enable hdcp2x 8051 intr before start hdcp2x auth */
	dptx_hdcp_enable_intr(hw_comm, true);
	dptx_hdcp2_process(dp_hdcp);
	DPTX_DEBUG_HDCP("hdcp22 auth finish\n");
}

const char *dptx_msg1_info[] = {
	"ro_rpt_rcvid_changed",
	"ro_rpt_smng_changed",
	"ro_ake_sent_rcvd",
	"ro_ske_sent_rcvd",
	"ro_rpt_rcvid_xfer_done",
	"ro_rpt_smng_xfer_done",
	"ro_cert_sent_rcvd",
	"ro_gp3",
};

const char *dptx_msg2_info[] = {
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
/* it's called in intr bottom half */
void dptx_hdcp2x_process_intr(void *hdcptx_instance, u8 int_reg[])
{
	struct dptx_hdcp_priv *p_hdcp = (struct dptx_hdcp_priv *)hdcptx_instance;
	struct hdcptx_common *hdcptx_comm = NULL;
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
	u8 cp2tx_state = 0;

	if (!p_hdcp || !p_hdcp->bind_hdcptx_comm ||
		!p_hdcp->dptx_hdcp22_inst ||
		!p_hdcp->dptx_hdcp22_inst->enable_8051_intr_handle)
		return;

	hdcptx_comm = p_hdcp->bind_hdcptx_comm;
	cp2tx_state = dptx_hdcp2x_get_state_st(hdcptx_comm->bind_hw_comm);

	DPTX_DEBUG_HDCP("0x%x 0x%x 0x%x 0x%x 0x%x\n", int_reg[0], int_reg[1],
		int_reg[2], int_reg[3], cp2tx_state);
	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_AUTH_DONE) {
		if (dptx_hdcptx2_auth_status(hdcptx_comm->bind_hw_comm)) {
			if (!dptx_hdcptx2_ds_rptr_capability(hdcptx_comm->bind_hw_comm))
				DPTX_HDCP_INFO("part 1 done\n");
			else
				DPTX_HDCP_INFO("hdcptx2: auth done\n");
		}
	}
	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_AUTH_FAIL)
		DPTX_WARNING("hdcp2x auth fail!\n");

	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_RPT_READY_CHANGE)
		DPTX_HDCP_INFO("hdcptx2: repeater ready\n");

	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_REAUTH_REQ)
		DPTX_HDCP_INFO("hdcptx2: reauth req from ds device\n");

	for (i = 0; i < 8; i++) {
		if (cp2tx_intr1_st & (1 << i))
			DPTX_HDCP_INFO("%s", dptx_msg1_info[i]);
	}
	for (i = 0; i < 8; i++) {
		if (cp2tx_intr2_st & (1 << i))
			DPTX_HDCP_INFO("%s", dptx_msg2_info[i]);
	}

	if (cp2tx_intr1_st & BIT_CP2TX_INTR1_RPT_RCVID_CHANGED)
		DPTX_HDCP_INFO("hdcptx2: rcv_id changed");

	if (cp2tx_intr1_st & BIT_CP2TX_INTR1_RO_SKE_SENT_RCVD)
		hdcptx_comm->smng_times = 0;

	if (cp2tx_intr0_st & BIT_CP2TX_INTR0_HASH_FAIL) {
		if (hdcptx_comm->smng_times < MAX_SMNG_TIMES) {
			hdcptx_comm->smng_times++;
			dptx_hdcp2x_rpt_smg_hash_fail_process(p_hdcp->dptx_hdcp22_inst);
			DPTX_HDCP_INFO("send smng_times %d\n", hdcptx_comm->smng_times);
		} else {
			hdcptx_comm->smng_times = 0;
		}
	}
}

