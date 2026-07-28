// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/delay.h>
#include <linux/amlogic/arm-smccc.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include "dptx_log.h"
#include "dptx_aux_helper.h"
#include "dptx_hw.h"
#include "dptx_hdcp_hw.h"
#include "../../hdcp/hdmitx_hdcp.h"

void dptx_hdcp14_loadkey_pre(struct hdcptx_common *hdcptx_comm)
{
	struct arm_smccc_res res;

	arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP14_LOADKEY_PRE, 0, 0, 0, 0, 0, 0, &res);
}

bool dptx_get_hdcptx_result(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	struct arm_smccc_res res;

	if (!hdcptx_comm)
		return 0;
	if (hdcp_type == HDCP_VER_HDCP2X && hdcptx_comm->chip_type != MESON_CPU_ID_S1A) {
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_RESULT, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	}

	DPTX_INFO("only dptx hdcp22 use the api get result\n");
	return 0;
}

int dptx_get_hdcp_rx_ver(struct hdcptx_common *hdcptx_comm)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;

	if (!hdcptx_comm || !hdcptx_comm->bind_hw_comm) {
		DPTX_ERROR("hdcptx_comm is NULL\n");
		return -EINVAL;
	}

	hw_comm = hdcptx_comm->bind_hw_comm;

	/* TODO: maybe no need aux read, maybe use the sw value */
	ret = dptx_hdcp2_msg_read_rx_caps(hdcptx_comm->bind_hw_comm);
	if (ret < 0)
		DPTX_ERROR("get rx version fail:%d\n", ret);

	if ((hw_comm->dp_hdcp->rxcap[0] & RXCAP_HDCP_CAPABLE) == RXCAP_HDCP_CAPABLE)
		return HDCP_VER_HDCP2X;
	else
		return HDCP_VER_HDCP1X;
}

/* TODO: removed */
bool dptx_hdcptx_ddc_check_busy(void)
{
	return true;
}

void dptx_hdcptx_en_aes_dual_pipe(struct dptx_hw_common *hw_comm, bool en)
{
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_CP2TX_AESCTL_IVCTX, en ? 3 : 0,
						BIT_CP2TX_AESCTL_RI_AES_DUALPIPE_OVR, 2);
}

static void dptx_hdcptx2_smng_auto(struct dptx_hw_common *hw_comm, bool en)
{
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_CP2TX_CTRL_0_IVCTX, en,
						BIT_CP2TX_CTRL_0_RI_SMNG_AUTO, 1);
}

void dptx_hdcptx_init_reg(struct dptx_hw_common *hw_comm)
{
	/* dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP_CTRL_IVCTX, false, BIT(2), 1); */
	/* dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP_CTRL_IVCTX, true, BIT(2), 1); */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TP1_IVCTX, 0x92);

	/* dptx20_reg_write(hw_comm, CORE_LEVEL, DP_TPI_MISC_IVCTX, 0x1); */

	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_CP2TX_CTRL_2_IVCTX, false,
						BIT_CP2TX_CTRL_2_RI_SEQNUMM_AUTO, 1);

	/* dptx20_reg_write(hw_comm, CORE_LEVEL, DP_RI_128_COMP_IVCTX, 0x0); */
	dptx_hdcptx2_smng_auto(hw_comm, false);
}

u8 dptx_hdmi_ddc_status_check(void)
{
	bool check_failed = false;
	//u8 ddc_status;

	//ddc_status = hdmitx21_rd_reg(DDC_STATUS_IVCTX);
	//if (ddc_status & (BIT_DDC_STATUS_BUSLOW | BIT_DDC_STATUS_NACK)) {
	//	hdmitx21_wr_reg(DDC_STATUS_IVCTX, 0x00);
	//	check_failed = true;
	//}

	return check_failed;
}

u8 dptx_hdcptx2_rpt_dev_cnt_get(struct dptx_hw_common *hw_comm)
{
	return dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_RPT_DEVCNT_IVCTX);
}

u8 dptx_hdcptx2_topology_get(struct dptx_hw_common *hw_comm)
{
	return dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_RPT_DETAIL_IVCTX);
}

u8 dptx_hdcptx2_rpt_depth_get(struct dptx_hw_common *hw_comm)
{
	return dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_RPT_DEPTH_IVCTX);
}

void dptx_hdcptx2_ds_rpt_rcvid_list_read(struct dptx_hw_common *hw_comm, u8 *p_rpt_rcv_id,
				u8 dev_count, u8 bytes_to_read)
{
}

void dptx_hdcptx2_ds_rcv_id_read(struct dptx_hw_common *hw_comm, u8 *p_rcv_id)
{
}

u8 dptx_hdcp2x_get_state_st(struct dptx_hw_common *hw_comm)
{
	return dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_STATE_IVCTX);
}

bool dptx_hdcptx2_auth_status(struct dptx_hw_common *hw_comm)
{
	u8 hdcp2_auth_status = dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_AUTH_STAT_IVCTX);
	u8 hdcp2_auth_state_status = dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_STATE_IVCTX);

	if (hdcp2_auth_status == 0x81 && hdcp2_auth_state_status == 0x2B)
		return true;
	else
		return false;
}

/* cmd: 1: get. 2: set */
bool dptx_hdcptx22_topo_ctrl(struct hdcptx_common *hdcptx_comm, int cmd, int topo_type)
{
	struct arm_smccc_res res;

	if (!hdcptx_comm || hdcptx_comm->chip_type == MESON_CPU_ID_S1A)
		return false;
	if (cmd == GET_HDCP22_TOPO) {
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_GET_TOPO, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (cmd == SET_HDCP22_TOPO) {
		DPTX_INFO("hdcptx22_topo_ctrl: %d\n", topo_type);
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_SET_TOPO, topo_type, 0, 0, 0, 0, 0, &res);
	}
	return false;
}

void dptx_hdcptx2_csm_send(struct dptx_hw_common *hw_comm, struct hdcp_csm_t *csm_msg)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_RPT_SMNG_K_IVCTX, 1);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_SEQ_NUM_M_0_IVCTX,
					(u8)(csm_msg->seq_num_m & 0xff));
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_SEQ_NUM_M_1_IVCTX,
					(u8)((csm_msg->seq_num_m >> 8) & 0xff));
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_SEQ_NUM_M_2_IVCTX,
					(u8)((csm_msg->seq_num_m >> 16) & 0xff));
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
					BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR_START);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x00);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_RPT_SMNG_IN_IVCTX,
					(u8)(csm_msg->streamid_type >> 8));
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
					BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_RPT_SMNG_IN_IVCTX,
					(u8)(csm_msg->streamid_type));
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
					BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0);
}

bool dptx_hdcptx2_ds_rptr_capability(struct dptx_hw_common *hw_comm)
{
	if (dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_GEN_STATUS_IVCTX) &
		BIT_CP2TX_GEN_STATUS_RO_REPEATER)
		return true;
	else
		return false;
}

void dptx_hdcptx2_rpt_smng_xfer_start(struct dptx_hw_common *hw_comm)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
					 BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_XFER_START);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0);
}

void dptx_hdcptx2_encryption_update(struct dptx_hw_common *hw_comm, bool en)
{
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_0_IVCTX, en,
						BIT_HDCP2X_CTL_0_ENCRYPT_EN, 1);
}

//todo need confirm with vlsi
void dptx_hdcptx2_auth_stop(struct dptx_hw_common *hw_comm)
{
	u8 ddc_status;
	u8 count = 0;

	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_HDCP2X_POLL_CS_IVCTX, 0x71);

	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, false,
						BIT_HDCP2X_CTL_1_HPD_SW, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, true,
						BIT_HDCP2X_CTL_1_HPD_OVR, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, true,
						BIT_HDCP2X_CTL_1_REAUTH_SW, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, false,
						BIT_HDCP2X_CTL_1_REAUTH_SW, 1);

	//TODO
	do {
		ddc_status = dptx20_reg_read(hw_comm, CORE_LEVEL, DP_HDCP2X_DDCM_STS_IVCTX);
		if ((ddc_status & BIT_REGTX0_HDCP2X_DDC_STS_CTL_CS_B3_B0) == false)
			break;
		count++;
		if ((ddc_status & BIT_REGTX0_HDCP2X_DDC_STS_CTL_CS_B3_B0) == 0x0E) {
			dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_0_IVCTX, false,
								BIT_HDCP2X_CTL_0_EN, 1);

			/* dptx20_set_reg_bits(hw_comm, CORE_LEVEL, */
							/* DP_TPI_DDC_MASTER_EN_IVCTX, true, */
							/* BIT_TPI_DDC_MASTER_EN_HW_EN, 1); */
			/* dptx20_reg_write(hw_comm, CORE_LEVEL, DP_DDC_CMD_IVCTX, */
						/* DDC_CMD_ABORT_TRANSACTION); */
			/* usleep_range(2000, 3000); */
			/* dptx20_set_reg_bits(hw_comm, CORE_LEVEL, */
						/* DP_TPI_DDC_MASTER_EN_IVCTX, false, */
						/* BIT_TPI_DDC_MASTER_EN_HW_EN, 1); */
			/* dptx20_set_reg_bits(hw_comm, CORE_LEVEL, */
						/* DP_HDCP2X_CTL_0_IVCTX, true, */
						/* BIT_HDCP2X_CTL_0_EN, 1); */
		}
		usleep_range(1000, 2000);
	} while (count < 5);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_0_IVCTX, false,
						BIT_HDCP2X_CTL_0_EN, 1);
}

void dptx_hdcptx2_src_auth_start(struct dptx_hw_common *hw_comm, u8 content_type)
{
	u32 reset_val = 0;

	if (content_type != 0 && content_type != 1)
		content_type = 0;

	/* reset hdcp2x logic and HW state machine */
	/* mostly, ddc bus is already free after previous stop
	 * operation, now double check
	 */
	/* if (!hdmitx_ddc_bus_wait_free()) */
		/* HDMITX_INFO("%s: reset during ddc busy!!\n", __func__); */

	reset_val = dptx20_reg_read(hw_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX, reset_val | 0x20);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX, reset_val | (~0x20));

	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_AON_CYP_CTL_IVCTX, true, BIT(3), 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_AON_CYP_CTL_IVCTX, false, BIT(3), 1);

	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, true,
						BIT_HDCP2X_CTL_1_HPD_SW, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, true,
						BIT_HDCP2X_CTL_1_HPD_OVR, 1);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_GP_IN2_IVCTX,
				BIT_CP2TX_TIMEOUT_DISABLE_B2 | BIT_CP2TX_IGNORE_RXSTATUS_B0);
	//todo need confirm with vlsi, hdmi set bit7/0 same time
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_0_IVCTX, true,
						BIT_HDCP2X_CTL_0_EN, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_0_IVCTX, true,
						BIT_HDCP2X_CTL_0_ENCRYPT_EN, 1);
	//hdmitx21_set_bit(HDCP2X_CTL_0_IVCTX,
	//	BIT_HDCP2X_CTL_0_EN | BIT_HDCP2X_CTL_0_ENCRYPT_EN, true);
}

//todo need confirm with vlsi
void dptx_hdcptx2_reauth_send(struct dptx_hw_common *hw_comm)
{
	/* Enable Polling */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_HDCP2X_POLL_CS_IVCTX, 0x70);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, true,
							BIT_HDCP2X_CTL_1_HPD_SW, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, true,
							BIT_HDCP2X_CTL_1_REAUTH_SW, 1);
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, false,
							BIT_HDCP2X_CTL_1_REAUTH_SW, 1);

	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_CTRL_1_IVCTX, 0x21);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_CTRL_1_IVCTX, 0x20);
}

/* TODO: removed */
void dptx_ctrl_hdcp_gate(struct hdcptx_common *hdcptx_comm, int hdcp_mode, bool en)
{
}

bool dptx_get_hdcptx_lstore(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	struct arm_smccc_res res;

	if (!hdcptx_comm)
		return 0;

	if (hdcp_type == HDCP_VER_HDCP1X) {
		if (hdcptx_comm->efuse_dis_hdcp_tx14)
			return 0;
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP14_KEY_READY, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (hdcp_type == HDCP_VER_HDCP2X) {
		if (hdcptx_comm->chip_type == MESON_CPU_ID_S1A || hdcptx_comm->efuse_dis_hdcp_tx22)
			return 0;
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_KEY_READY, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	}
	return 0;
}

bool dptx_hdcptx1_load_key(void)
{
	return false;
}

void dptx_hdcptx1_encryption_update(struct dptx_hw_common *hw_comm, bool en)
{
}

void dptx_hdcptx1_auth_start(void)
{
}

bool dptx_hdcptx1_ds_rptr_capability(struct dptx_hw_common *hw_comm)
{
	return false;
}

u8 dptx_hdcptx1_ds_cap_status_get(struct dptx_hw_common *hw_comm)
{
	return 0;
}

void dptx_hdcptx1_bstatus_get(struct dptx_hw_common *hw_comm, u8 *p_ds_bstatus)
{
}

void dptx_hdcptx1_get_ds_ksvlists(struct dptx_hw_common *hw_comm, u8 **p_ksv, u8 count)
{
}

void dptx_hdcptx1_ds_bksv_read(struct hdcptx_common *hdcptx_comm, u8 *p_bksv, u8 b)
{
}

void dptx_hdcptx1_protection_enable(struct dptx_hw_common *hw_comm, bool en)
{
}

void _dptx_intr_enable(struct dptx_hw_common *hw_comm, struct dp_intr_t *pint, bool en)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, pint->intr_mask_reg,
				en ? pint->mask_data : 0);
}
