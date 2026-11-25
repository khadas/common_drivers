// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/kernel.h>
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
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/amlogic/arm-smccc.h>
#include "hdmitx_hw_platform.h"
#include "hdmitx_hw_core.h"
#include "hdmitx_hdcp.h"

static void hdcptx2_smng_auto(struct hdmitx_hw_common *hw_comm, bool en);

void hdmitx_hdcp14_loadkey_pre(struct hdcptx_common *hdcptx_comm)
{
	struct arm_smccc_res res;

	arm_smccc_smc(HDCPTX_IOOPR, HDCP14_LOADKEY_PRE, 0, 0, 0, 0, 0, 0, &res);
}

static bool hdmitx_ddc_bus_wait_free(struct hdmitx_hw_common *hw_comm)
{
	u8 tmo1 = 10;
	u8 tmo2 = 2;

	while (tmo2--) {
		tmo1 = 10;
		while (tmo1--) {
			if (!hdmi_ddc_busy_check(hw_comm))
				return true;
			usleep_range(1000, 2000);
		}
		hdmi_ddc_error_reset(hw_comm);
		usleep_range(1000, 2000);
	}
	return false;
}

bool hdcptx_ddc_check_busy(struct hdmitx_hw_common *hw_comm)
{
	enum ddc_err_t error = DDC_ERR_NONE;
	u8 time_out_ms = 7;

	usleep_range(2000, 3000);
	do {
		if (!hdmitx_ddc_bus_wait_free(hw_comm)) {
			error = DDC_ERR_BUSY;
			time_out_ms--;
			if (!time_out_ms)
				return false;
			usleep_range(2000, 3000);
		} else {
			error = DDC_ERR_NONE;
		}
	} while (error != DDC_ERR_NONE);
	return true;
}

bool hdcptx1_load_key(struct hdmitx_hw_common *hw_comm)
{
	struct arm_smccc_res res;

	// hdcptx14_load_key
	arm_smccc_smc(HDCPTX_IOOPR, HDCP14_LOADKEY, 0, 0, 0, 0, 0, 0, &res);

	return res.a0 == 1;
}

bool get_hdcptx_lstore(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	struct arm_smccc_res res;

	if (!hdcptx_comm)
		return 0;

	if (hdcp_type == HDCP_VER_HDCP1X) {
		if (hdcptx_comm->efuse_dis_hdcp_tx14)
			return 0;
		arm_smccc_smc(HDCPTX_IOOPR, HDCP14_KEY_READY, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (hdcp_type == HDCP_VER_HDCP2X) {
		if (hdcptx_comm->chip_type == MESON_CPU_ID_S1A || hdcptx_comm->efuse_dis_hdcp_tx22)
			return 0;
		arm_smccc_smc(HDCPTX_IOOPR, HDCP22_KEY_READY, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	}
	return 0;
}

bool get_hdcptx_result(struct hdcptx_common *hdcptx_comm, int hdcp_type)
{
	struct arm_smccc_res res;

	if (!hdcptx_comm)
		return 0;

	if (hdcp_type == HDCP_VER_HDCP1X) {
		arm_smccc_smc(HDCPTX_IOOPR, HDCP14_RESULT, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (hdcp_type == HDCP_VER_HDCP2X && hdcptx_comm->chip_type != MESON_CPU_ID_S1A) {
		arm_smccc_smc(HDCPTX_IOOPR, HDCP22_RESULT, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	}
	return 0;
}

/* cmd: 1: get. 2: set */
bool hdcptx22_topo_ctrl(struct hdcptx_common *hdcptx_comm, int cmd, int topo_type)
{
	struct arm_smccc_res res;

	if (!hdcptx_comm || hdcptx_comm->chip_type == MESON_CPU_ID_S1A)
		return false;
	if (cmd == GET_HDCP22_TOPO) {
		arm_smccc_smc(HDCPTX_IOOPR, HDCP22_GET_TOPO, 0, 0, 0, 0, 0, 0, &res);
		return res.a0 == 1;
	} else if (cmd == SET_HDCP22_TOPO) {
		HDMITX_INFO("%s: %d", __func__, topo_type);
		arm_smccc_smc(HDCPTX_IOOPR, HDCP22_SET_TOPO, topo_type, 0, 0, 0, 0, 0, &res);
	}
	return false;
}

void hdcptx_init_reg(struct hdmitx_hw_common *hw_comm)
{
	hdmitx21_set_bit(hw_comm, HDCP_CTRL_IVCTX, BIT(2), false);
	hdmitx21_set_bit(hw_comm, HDCP_CTRL_IVCTX, BIT(2), true);
	hdmitx21_wr_reg(hw_comm, CP2TX_TP1_IVCTX, 0x92);
	hdmitx21_wr_reg(hw_comm, TPI_MISC_IVCTX, 1);
	hdmitx21_set_bit(hw_comm, CP2TX_CTRL_2_IVCTX, BIT_CP2TX_CTRL_2_RI_SEQNUMM_AUTO, false);
	hdmitx21_wr_reg(hw_comm, RI_128_COMP_IVCTX, 0);
	hdcptx2_smng_auto(hw_comm, false);
}

void hdcptx2_nostrdkm_force(struct hdmitx_hw_common *hw_comm, bool en)
{
	hdmitx21_set_bit(hw_comm, CP2TX_CTRL_0_IVCTX, BIT_CP2TX_CTRL_0_RI_KEEP_NSTRDKM, en);
}

u8 hdcptx1_ds_cap_status_get(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, TPI_COPP_DATA1_IVCTX);
}

u16 hdcptx1_get_prime_ri(struct hdcptx_common *hdcptx_comm)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	return hdmitx21_rd_reg(hw_comm, RI_1_IVCTX) + (hdmitx21_rd_reg(hw_comm, RI_2_IVCTX) << 8);
}

void hdcptx1_ds_aksv_read(struct hdcptx_common *hdcptx_comm, u8 *p_aksv, u8 ksv_bytes)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	hdmitx21_seq_rd_reg(hw_comm, AKSV_1_IVCTX, p_aksv, ksv_bytes);
}

void hdcptx1_ds_bksv_read(struct hdcptx_common *hdcptx_comm, u8 *p_bksv, u8 ksv_bytes)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	hdmitx21_seq_rd_reg(hw_comm, TPI_WR_BKSV_1_IVCTX, p_bksv, ksv_bytes);
}

void hdcptx1_ds_an_read(struct hdcptx_common *hdcptx_comm, u8 *p_an, u8 an_bytes)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	hdmitx21_seq_rd_reg(hw_comm, AN1_IVCTX, p_an, an_bytes);
}

u8 hdcptx1_ksv_v_get(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, TPI_KSV_V_IVCTX);
}

u8 hdcptx1_auth_done_status(struct hdmitx_hw_common *hw_comm)
{
	return (hdmitx21_rd_reg(hw_comm, TPI_KSV_V_IVCTX) & 0xc0) == 0x80;
}

void hdcptx1_protection_enable(struct hdmitx_hw_common *hw_comm, bool en)
{
	if (en) {
		hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX,
				 BIT_TPI_COPP_DATA2_CANCEL_PROT_EN, false);
		hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX, (BIT_TPI_COPP_DATA2_COPP_PROTLEVEL |
			BIT_TPI_COPP_DATA2_DOUBLE_RI_CHECK |
			BIT_TPI_COPP_DATA2_INTER_RI_CHECK_EN |
			BIT_TPI_COPP_DATA2_KSV_FORWARD), true);
	} else {
		hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX, (BIT_TPI_COPP_DATA2_COPP_PROTLEVEL |
			BIT_TPI_COPP_DATA2_DOUBLE_RI_CHECK |
			BIT_TPI_COPP_DATA2_INTER_RI_CHECK_EN |
			BIT_TPI_COPP_DATA2_KSV_FORWARD), false);
			hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX,
				BIT_TPI_COPP_DATA2_CANCEL_PROT_EN, true);
	}
}

void hdcptx1_intermed_ri_check_enable(struct hdmitx_hw_common *hw_comm, bool en)
{
	hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX, BIT_TPI_COPP_DATA2_INTER_RI_CHECK_EN, en);
}

void hdcptx1_encryption_update(struct hdmitx_hw_common *hw_comm, bool en)
{
	hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX, BIT_TPI_COPP_DATA2_INTR_ENCRYPTION, !en);
}

void hdcptx1_auth_start(struct hdmitx_hw_common *hw_comm)
{
	hdmitx21_set_bit(hw_comm, LM_DDC_IVCTX, BIT_LM_DDC_SWTPIEN_B7, true);
	hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX, BIT_TPI_COPP_DATA2_CANCEL_PROT_EN, false);
	hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX,
		(BIT_TPI_COPP_DATA2_TPI_HDCP_PREP_EN |
		BIT_TPI_COPP_DATA2_DOUBLE_RI_CHECK |
		BIT_TPI_COPP_DATA2_INTER_RI_CHECK_EN |
		/* BIT_TPI_COPP_DATA2_KSV_FORWARD | */
		BIT_TPI_COPP_DATA2_COPP_PROTLEVEL), true);
	hdmitx21_set_bit(hw_comm, LM_DDC_IVCTX, BIT_LM_DDC_SWTPIEN_B7, false);
}

void hdcptx1_auth_stop(struct hdmitx_hw_common *hw_comm)
{
	hdmitx21_set_bit(hw_comm, TPI_COPP_DATA2_IVCTX,
		(BIT_TPI_COPP_DATA2_TPI_HDCP_PREP_EN | BIT_TPI_COPP_DATA2_COPP_PROTLEVEL), false);
}

u8 hdcptx1_copp_status_get(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, TPI_COPP_DATA1_IVCTX);
}

void hdcptx1_bcaps_get(struct hdmitx_hw_common *hw_comm, u8 *p_bcaps_status)
{
	*p_bcaps_status = hdmitx21_rd_reg(hw_comm, TPI_DS_BCAPS_IVCTX);
}

bool hdcptx1_ds_rptr_capability(struct hdmitx_hw_common *hw_comm)
{
	if (hdmitx21_rd_reg(hw_comm, TPI_COPP_DATA1_IVCTX) & BIT_TPI_COPP_DATA1_HDCP_REP)
		return true;
	else
		return false;
}

void hdcptx1_bstatus_get(struct hdcptx_common *hdcptx_comm, u8 *p_ds_bstatus)
{
	struct hdmitx_hw_common *hw_comm;

	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	hdmitx21_seq_rd_reg(hw_comm, TPI_BSTATUS1_IVCTX, p_ds_bstatus, 2);
}

void hdcptx1_get_ds_ksvlists(struct hdmitx_hw_common *hw_comm, u8 **p_ksv, u8 count)
{
	u16 bytes_to_read = 0;
	u16 fifo_byte_counter = 0;
	/*
	 * timeout for reading ds ksv list
	 * relate to i2c clk frequency
	 */
	u8 time_out = 200;
	u8 fifo_status = 0;
	int temp = 0;
	int i = 0;
	u32 fifo_byte;

	/* Clear hash done interrupt */
	hdmitx21_set_bit(hw_comm, INTR2_SW_TPI_IVCTX, BIT_INTR2_SW_HASH_DONE_B6, true);

	fifo_byte_counter = count * KSV_SIZE;
	while ((fifo_byte_counter != 0) && time_out--) {
		if (bytes_to_read != 0) {
			/* get ds bksv list from fifo */
			/* hdmitx21_fifo_read(TPI_KSV_FIFO_FORW_IVCTX, *p_ksv, bytes_to_read); */
			for (i = 0; i < bytes_to_read; i++) {
				fifo_byte = hdmitx21_rd_reg(hw_comm, TPI_KSV_FIFO_FORW_IVCTX);
				(*p_ksv)[i] = fifo_byte & 0xff;
				hdmitx21_wr_reg(hw_comm, TPI_KSV_FIFO_FORW_IVCTX, fifo_byte);
				/* printk("%02x\n", (*p_ksv)[i]); */
			}
			temp = temp + bytes_to_read;
			if ((temp % 64) == 0) {
				temp = 0;
				/* wait for hash done interrupt */
				while ((hdmitx21_rd_reg(hw_comm, INTR2_SW_TPI_IVCTX) & BIT(6)) == 0)
					;
				/* clear hash done interrupt */
				hdmitx21_set_bit(hw_comm, INTR2_SW_TPI_IVCTX,
					BIT_INTR2_SW_HASH_DONE_B6, true);
			}
			*p_ksv += bytes_to_read;
			fifo_byte_counter -= bytes_to_read;
		}
		fifo_status = hdmitx21_rd_reg(hw_comm, TPI_KSV_FIFO_STAT_IVCTX);
		bytes_to_read = fifo_status & BIT_TPI_KSV_FIFO_STAT_BYTES;
		/* printk("ksv_fifo_status: 0x%x\n", fifo_status); */
		mdelay(1);
	}
}

bool hdcptx2_ds_rptr_capability(struct hdmitx_hw_common *hw_comm)
{
	if (hdmitx21_rd_reg(hw_comm, CP2TX_GEN_STATUS_IVCTX) & BIT_CP2TX_GEN_STATUS_RO_REPEATER)
		return true;
	else
		return false;
}

void hdcptx2_encryption_update(struct hdmitx_hw_common *hw_comm, bool en)
{
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_0_IVCTX, BIT_HDCP2X_CTL_0_ENCRYPT_EN, en);
}

void hdcptx2_csm_send(struct hdmitx_hw_common *hw_comm, struct hdcp_csm_t *csm_msg)
{
	hdmitx21_wr_reg(hw_comm, CP2TX_RPT_SMNG_K_IVCTX, 1);
	hdmitx21_wr_reg(hw_comm, CP2TX_SEQ_NUM_M_0_IVCTX, (u8)(csm_msg->seq_num_m & 0xFF));
	hdmitx21_wr_reg(hw_comm, CP2TX_SEQ_NUM_M_1_IVCTX, (u8)((csm_msg->seq_num_m >> 8) & 0xff));
	hdmitx21_wr_reg(hw_comm, CP2TX_SEQ_NUM_M_2_IVCTX, (u8)((csm_msg->seq_num_m >> 16) & 0xff));
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR_START);
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, 0x00);
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_RPT_SMNG_IN_IVCTX, (u8)(csm_msg->streamid_type >> 8));
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR);
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, 0);
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_RPT_SMNG_IN_IVCTX, (u8)(csm_msg->streamid_type));
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR);
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, 0);
}

void hdcptx2_rpt_smng_xfer_start(struct hdmitx_hw_common *hw_comm)
{
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_XFER_START);
	hdmitx21_wr_reg(hw_comm, CP2TX_TX_CTRL_0_IVCTX, 0);
}

bool hdcptx2_auth_done_status(struct hdmitx_hw_common *hw_comm)
{
	u8 hdcp2_auth_status = hdmitx21_rd_reg(hw_comm, CP2TX_AUTH_STAT_IVCTX);
	u8 hdcp2_auth_state_status = hdmitx21_rd_reg(hw_comm, CP2TX_STATE_IVCTX);

	if (hdcp2_auth_status == 0x81 && hdcp2_auth_state_status == 0x2B)
		return true;
	else
		return false;
}

void hdcptx2_auth_stop(struct hdmitx_hw_common *hw_comm)
{
	u8 ddc_status;
	u8 count = 0;

	hdmitx21_wr_reg(hw_comm, HDCP2X_POLL_CS_IVCTX, 0x71);

	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_HPD_SW, false);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_HPD_OVR, true);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_REAUTH_SW, true);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_REAUTH_SW, false);

	do {
		ddc_status = hdmitx21_rd_reg(hw_comm, HDCP2X_DDC_STS_IVCTX);
		if ((ddc_status & BIT_REGTX0_HDCP2X_DDC_STS_CTL_CS_B3_B0) == false)
			break;
		count++;
		if ((ddc_status & BIT_REGTX0_HDCP2X_DDC_STS_CTL_CS_B3_B0) == 0x0E) {
			hdmitx21_set_bit(hw_comm, HDCP2X_CTL_0_IVCTX, BIT_HDCP2X_CTL_0_EN, false);
			hdmitx21_set_bit(hw_comm, TPI_DDC_MASTER_EN_IVCTX,
				BIT_TPI_DDC_MASTER_EN_HW_EN, true);
			hdmitx21_wr_reg(hw_comm, DDC_CMD_IVCTX, DDC_CMD_ABORT_TRANSACTION);
			usleep_range(2000, 3000);
			hdmitx21_set_bit(hw_comm, TPI_DDC_MASTER_EN_IVCTX,
				BIT_TPI_DDC_MASTER_EN_HW_EN, false);
			hdmitx21_set_bit(hw_comm, HDCP2X_CTL_0_IVCTX, BIT_HDCP2X_CTL_0_EN, true);
		}
		usleep_range(1000, 2000);
	} while (count < 5);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_0_IVCTX, BIT_HDCP2X_CTL_0_EN, false);
}

void hdcptx2_reauth_send(struct hdmitx_hw_common *hw_comm)
{
	hdmitx21_wr_reg(hw_comm, HDCP2X_POLL_CS_IVCTX, 0x70);  /* Enable Polling */
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_HPD_SW, true);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_REAUTH_SW, true);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_REAUTH_SW, false);

	hdmitx21_wr_reg(hw_comm, CP2TX_CTRL_1_IVCTX, 0x21);
	hdmitx21_wr_reg(hw_comm, CP2TX_CTRL_1_IVCTX, 0x20);
	/* hdmitx21_set_bit(hw_comm, AON_CYP_CTL_IVCTX, BIT(3), false); */
}

u8 hdcptx2_topology_get(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, CP2TX_RPT_DETAIL_IVCTX);
}

u8 hdcptx2_rpt_dev_cnt_get(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, CP2TX_RPT_DEVCNT_IVCTX);
}

u8 hdcptx2_rpt_depth_get(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, CP2TX_RPT_DEPTH_IVCTX);
}

void hdcptx2_ds_rpt_rcvid_list_read(struct hdmitx_hw_common *hw_comm, u8 *p_rpt_rcv_id,
				    u8 dev_count, u8 bytes_to_read)
{
	u8 i, j;

	hdmitx21_set_bit(hw_comm, CP2TX_TX_CTRL_0_IVCTX,
			 BIT_CP2TX_TX_CTRL_0_RI_RPT_RCVID_RD_START, true);
	hdmitx21_set_bit(hw_comm, CP2TX_TX_CTRL_0_IVCTX,
			 BIT_CP2TX_TX_CTRL_0_RI_RPT_RCVID_RD_START, false);

	for (j = 0; j < dev_count; j++) {
		for (i = 0; i < bytes_to_read; i++) {
			*p_rpt_rcv_id++ = hdmitx21_rd_reg(hw_comm, CP2TX_RPT_RCVID_OUT_IVCTX);
			hdmitx21_set_bit(hw_comm, CP2TX_TX_CTRL_0_IVCTX,
				BIT_CP2TX_TX_CTRL_0_RI_RPT_RCVID_RD, false);
			hdmitx21_set_bit(hw_comm, CP2TX_TX_CTRL_0_IVCTX,
				BIT_CP2TX_TX_CTRL_0_RI_RPT_RCVID_RD, true);
		}
	}
}

void hdcptx2_ds_rcv_id_read(struct hdmitx_hw_common *hw_comm, u8 *p_rcv_id)
{
	p_rcv_id[4] = hdmitx21_rd_reg(hw_comm, CP2TX_RX_ID_CORE_0_IVCTX);
	p_rcv_id[3] = hdmitx21_rd_reg(hw_comm, CP2TX_RX_ID_CORE_1_IVCTX);
	p_rcv_id[2] = hdmitx21_rd_reg(hw_comm, CP2TX_RX_ID_CORE_2_IVCTX);
	p_rcv_id[1] = hdmitx21_rd_reg(hw_comm, CP2TX_RX_ID_CORE_3_IVCTX);
	p_rcv_id[0] = hdmitx21_rd_reg(hw_comm, CP2TX_RX_ID_CORE_4_IVCTX);
}

void hdcptx2_src_auth_start(struct hdmitx_hw_common *hw_comm, u8 content_type)
{
	u32 reset_val = 0;

	if (content_type != 0 && content_type != 1)
		content_type = 0;

	/* reset hdcp2x logic and HW state machine */
	/* mostly, ddc bus is already free after previous stop
	 * operation, now double check
	 */
	if (!hdmitx_ddc_bus_wait_free(hw_comm))
		HDMITX_INFO("%s: reset during ddc busy!!\n", __func__);
	reset_val = hdmitx21_rd_reg(hw_comm, HDCP2X_TX_SRST_IVCTX);
	//hdmitx21_set_bit(hw_comm, HDCP2X_TX_SRST_IVCTX, BIT(5), true);
	hdmitx21_wr_reg(hw_comm, HDCP2X_TX_SRST_IVCTX, reset_val | 0x20);
	//hdmitx21_set_bit(hw_comm, HDCP2X_TX_SRST_IVCTX, BIT(5), false);
	hdmitx21_wr_reg(hw_comm, HDCP2X_TX_SRST_IVCTX, reset_val &  (~0x20));

	hdmitx21_set_bit(hw_comm, AON_CYP_CTL_IVCTX, BIT(3), true);
	hdmitx21_set_bit(hw_comm, AON_CYP_CTL_IVCTX, BIT(3), false);

	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_HPD_SW, true);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_1_IVCTX, BIT_HDCP2X_CTL_1_HPD_OVR, true);
	hdmitx21_wr_reg(hw_comm, CP2TX_GP_IN2_IVCTX,
		BIT_CP2TX_TIMEOUT_DISABLE_B2 | BIT_CP2TX_IGNORE_RXSTATUS_B0);
	hdmitx21_set_bit(hw_comm, HDCP2X_CTL_0_IVCTX,
		BIT_HDCP2X_CTL_0_EN | BIT_HDCP2X_CTL_0_ENCRYPT_EN, true);
}

static void hdcptx2_smng_auto(struct hdmitx_hw_common *hw_comm, bool en)
{
	hdmitx21_set_bit(hw_comm, CP2TX_CTRL_0_IVCTX, BIT_CP2TX_CTRL_0_RI_SMNG_AUTO, en);
}

u8 hdcp2x_get_state_st(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx21_rd_reg(hw_comm, CP2TX_STATE_IVCTX);
}

void hdcptx1_query_aksv(struct hdmitx_hw_common *hw_comm, struct hdcp_ksv_t *p_val)
{
	hdmitx21_seq_rd_reg(hw_comm, AKSV_1_IVCTX, p_val->b, KSV_SIZE);
}

static void hdcptx_ctrl_gate(struct hdmitx_hw_common *hw_comm, int hdcp_mode, bool en)
{
	if (hdcp_mode == 1) {
		hdmitx21_set_bit(hw_comm, HDMITX_TOP_CLK_GATE, BIT_HDMITX_TOP_CLK_GATE_HDCP1X, en);
		HDMITX_DEBUG("hdcp1x gate %d\n", en);
	} else if (hdcp_mode == 2) {
		hdmitx21_set_bit(hw_comm, HDMITX_TOP_CLK_GATE, BIT_HDMITX_TOP_CLK_GATE_HDCP2X, en);
		HDMITX_DEBUG("hdcp2x gate %d\n", en);
	} else if (hdcp_mode == 0) {
		hdmitx21_set_bit(hw_comm, HDMITX_TOP_CLK_GATE, BIT_HDMITX_TOP_CLK_GATE_HDCP1X, en);
		hdmitx21_set_bit(hw_comm, HDMITX_TOP_CLK_GATE, BIT_HDMITX_TOP_CLK_GATE_HDCP2X, en);
		HDMITX_DEBUG("hdcp gate %d\n", en);
	}
}

void hdmitx21_ctrl_hdcp_gate(struct hdmitx_hw_common *hw_comm, enum amhdmitx_chip_e chip_type,
			     int hdcp_mode, bool en)
{
	switch (chip_type) {
	case MESON_CPU_ID_S7:
	case MESON_CPU_ID_S7D:
	case MESON_CPU_ID_S6:
	case MESON_CPU_ID_A9:
		hdcptx_ctrl_gate(hw_comm, hdcp_mode, en);
		break;
	default:
		break;
	}
}

u32 hdmitx21_get_gate_status(struct hdmitx_hw_common *hw_comm)
{
	int status = 0;

	status = hdmitx21_rd_reg(hw_comm, HDMITX_TOP_CLK_GATE);
	return status;
}

void hdcptx_en_aes_dual_pipe(struct hdmitx_hw_common *hw_comm, bool en)
{
	hdmitx21_set_reg_bits(hw_comm, CP2TX_AESCTL_IVCTX, en ? 3 : 0, 2, 2);
}

void hdcptx_ddc_toggle_sw_tpi(struct hdmitx_hw_common *hw_comm)
{
	hdmitx21_set_bit(hw_comm, LM_DDC_IVCTX, BIT_LM_DDC_SWTPIEN_B7, true);
	hdmitx21_set_bit(hw_comm, LM_DDC_IVCTX, BIT_LM_DDC_SWTPIEN_B7, false);
}

int hdcptx_get_hdcprx_ver(struct hdcptx_common *hdcptx_comm)
{
	u8 cap_val = 0;
	int ret = 0;
	int i = 0;
	/* read hdcp version maximum times */
	int hdcp_ver_cnt = 2;
	struct hdmitx_hw_common *hw_comm;

	if (!hdcptx_comm) {
		HDMITX_ERROR("hdcptx_comm is NULL\n");
		return -EINVAL;
	}
	hw_comm = (struct hdmitx_hw_common *)hdcptx_comm->bind_hw_comm;
	/*
	 * it easily read fails under FRL mode as FRL ddc bus stall operation,
	 * so use hdmitx_ddcm_read() method instead
	 */
	/* hdmitx_ddc_read_1byte(hw_comm, DDC_HDCP_DEVICE_ADDR, REG_DDC_HDCP_VERSION, &cap_val); */
	if (hdcptx_comm->ddcm_read) {
		for (i = 0; i < hdcp_ver_cnt && cap_val != 0x04; i++) {
			ret = hdcptx_comm->ddcm_read(hw_comm, 0, DDC_HDCP_DEVICE_ADDR,
				REG_DDC_HDCP_VERSION, &cap_val, 1, TPI_DDC_CMD_SEQUENTIAL_READ);
			if (ret)
				HDMITX_WARNING("hdmitx: ddc read hdcp version failed\n");
			if (i > 1)
				HDMITX_DEBUG("hdmitx: read hdcp version retry %d time(s)\n", i - 1);
		}
	}

	if (cap_val == 0x04)
		return HDCP_VER_HDCP2X;
	else
		return HDCP_VER_HDCP1X;
}
