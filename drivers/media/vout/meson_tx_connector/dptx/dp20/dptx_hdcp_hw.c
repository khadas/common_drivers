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
#include "dptx20_reg.h"
#include "dpcd_reg.h"

void dptx_hdcp14_load_key_pre(struct hdcptx_common *hdcptx_comm)
{
	struct arm_smccc_res res = {0};

	arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP14_LOADKEY_PRE, 0, 0, 0, 0, 0, 0, &res);
}

bool dptx_get_hdcptx_result(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	struct arm_smccc_res res = {0};

	if (!hdcptx_comm)
		return false;
	if (hdcp_type == HDCP_VER_HDCP1X) {
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP14_RESULT, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (hdcp_type == HDCP_VER_HDCP2X && hdcptx_comm->chip_type != MESON_CPU_ID_S1A) {
		arm_smccc_smc(DPTX_HDCP_IOOPR, HDCP22_RESULT, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	}

	return false;
}

int dptx_get_hdcp_rx_ver(struct hdcptx_common *hdcptx_comm)
{
	int ret = 0;
	struct dptx_hw_common *hw_comm = NULL;
	u8 rx_cap[RX_CAPS_LEN] = {0};

	if (!hdcptx_comm || !hdcptx_comm->bind_hw_comm)
		return 0;

	hw_comm = hdcptx_comm->bind_hw_comm;
	ret = dptx_aux_read_dpcd(hw_comm->tx_aux, DP_HDCP_2_2_REG_RX_CAPS_OFFSET,
		rx_cap, RX_CAPS_LEN);
	if (ret != RX_CAPS_LEN) {
		DPTX_WARNING("rx_caps read length(%d) != 3, return default rx_ver\n", ret);
		return HDCP_VER_HDCP1X;
	}

	if ((rx_cap[0] & RXCAP_HDCP_CAPABLE) == RXCAP_HDCP_CAPABLE)
		return HDCP_VER_HDCP2X;
	else
		return HDCP_VER_HDCP1X;
}

u8 dptx_hdcp2x_get_state_st(struct dptx_hw_common *hw_comm)
{
	return dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_STATE_IVCTX);
}

void dptx_hdcp2_hw_enable_write(struct dptx_hw_common *hw_comm, bool enable)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP_ENABLE, enable);
}

static void dptx_hdcp2_hw_mode_write(struct dptx_hw_common *tx_comm, u32  val)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_MODE, val);
}

static void dptx_hdcp2_hw_repeater_write(struct dptx_hw_common *tx_comm, bool enable)
{
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_REPEATER, enable);
}

void dptx_hdcp2_hw_stream_cipher_write(struct dptx_hw_common *tx_comm, bool enable)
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

	wr_val = lc128[3] << 24 | lc128[2] << 16 | lc128[1] << 8 | lc128[0];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_31_0, wr_val);

	wr_val = lc128[7] << 24 | lc128[6] << 16 | lc128[5] << 8 | lc128[4];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_63_32, wr_val);

	wr_val = lc128[11] << 24 | lc128[10] << 16 | lc128[9] << 8 | lc128[8];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_95_64, wr_val);

	wr_val = lc128[15] << 24 | lc128[14] << 16 | lc128[13] << 8 | lc128[12];
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_HDCP_LC128_127_96, wr_val);
}

void hdcp2_cipher_enable(struct dptx_hw_common *tx_comm)
{
	/* enable HDCP transmit */
	dptx_hdcp2_hw_enable_write(tx_comm, true);
	/* enable stream cipher */
	dptx_hdcp2_hw_stream_cipher_write(tx_comm, true);
	/* reset scrambler for all VC channels */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DPTX20_FORCE_SCRAMBLER_RESET, 0xF);
}

static void dptx_hdcp2_rtx_rst(struct dptx_hw_common *hw_comm)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP_RTX_31_0, 0);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DPTX20_HDCP_RTX_63_32, 0);
}

void dptx_hdcp2_state_init(struct dptx_hw_common *tx_comm)
{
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
	dptx_hdcp2_hw_aes_input_write(tx_comm, 0x1);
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

void dptx_hdcp2_pa_core_init(struct dptx_hw_common *tx_comm)
{
	int i;

	/* bit[7] clock gate */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_DEBUG_CTRL2_IVCTX, 0x80);
	/* 0x8be  force HDP */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_CTL_1_IVCTX, 0x6);
	/* 0x826  general purpose input ctrl*/
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_GPCTL_IVCTX, 0xdb);
	/* 0x810  eclk divider selection, 0/1/2/4 for divider 2/4/8/16 */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP0_IVCTX, 0x2);
	/* base timer = Teclk * divider * 256 * (255 - TP1) = 9.3ms,
	 * Teclk is one XTAL peroiod: 1 / 24Mhz;
	 * TP2~TP15 are configured to default values per HDMI HDCP22 setting
	 * which stands for count of base timer for each step of hdcp22 auth;
	 * refer to register definition for details.
	 */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP1_IVCTX, 0x92);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP2_IVCTX, 0x1);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP3_IVCTX, 0x2a);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP4_IVCTX, 0x11);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP5_IVCTX, 0x64);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP6_IVCTX, 0x3);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP7_IVCTX, 0x9);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP8_IVCTX, 0x9);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP9_IVCTX, 0x11);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP10_IVCTX, 0x8);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP11_IVCTX, 0xa7);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP12_IVCTX, 0x7d);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP13_IVCTX, 0xd);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP14_IVCTX, 0xfa);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_TP15_IVCTX, 0);

	/* debug override: sysfs hdcp_tp <idx> <val>, take effect on every
	 * pa_core_init (reauth included). ref PD#SWPL-292818.
	 */
	for (i = 0; i < 16; i++) {
		if (tx_comm->hdcp_tp_override_mask & BIT(i))
			dptx20_reg_write(tx_comm, CORE_LEVEL,
				DP_CP2TX_TP0_IVCTX + i,
				tx_comm->hdcp_tp_override_val[i]);
	}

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
	/* soft reset */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX, 0xff);
	/* release */
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_HDCP2X_TX_SRST_IVCTX, 0x00);

	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_CTRL_1_IVCTX, 0xe1);
	dptx20_reg_write(tx_comm, CORE_LEVEL, DP_CP2TX_CTRL_1_IVCTX, 0xe0);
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
bool dptx_hdcptx22_topo_ctrl(struct dptx_hw_common *hw_comm, int cmd, int topo_type)
{
	struct arm_smccc_res res = {0};

	/* all DP chips support hdcp2x/topo */
	if (!hw_comm)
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

/* now only for SST mode, TODO for MST mode
 * refer to table 4-12 fo DP HDCP2 Spec for detail of Auth_Stream_Management format
 */
void dptx_hdcp2_stream_manage_process(struct dptx_hw_common *hw_comm,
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
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
		BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR_START);
	/* Smng VC PayloadID */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_RPT_SMNG_IN_IVCTX,
		(csm_msg->streamid_type >> 8) & 0xFF);
	/* [3] Write smng to buffer */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
		BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x0);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x0);
	/* write Type to buffer. */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_RPT_SMNG_IN_IVCTX,
		csm_msg->streamid_type & 0xFF);
	/* [3] Write smng to buffer */
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
		BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0x0);

	/* SW trigger smng send action */
	dptx_hdcp2x_rpt_smng_xfer_start(hw_comm);
}

bool dptx_hdcptx2_ds_rptr_capability(struct dptx_hw_common *hw_comm)
{
	if (dptx20_reg_read(hw_comm, CORE_LEVEL, DP_CP2TX_GEN_STATUS_IVCTX) &
		BIT_CP2TX_GEN_STATUS_RO_REPEATER)
		return true;
	else
		return false;
}

void dptx_hdcp2x_rpt_smng_xfer_start(struct dptx_hw_common *hw_comm)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX,
					 BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_XFER_START);
	dptx20_reg_write(hw_comm, CORE_LEVEL, DP_CP2TX_TX_CTRL_0_IVCTX, 0);
}

void dptx_hdcp2x_intr_enable(struct dptx_hw_common *hw_comm, struct dp_intr_t *pint, bool en)
{
	dptx20_reg_write(hw_comm, CORE_LEVEL, pint->intr_mask_reg,
				en ? pint->mask_data : 0);
}
