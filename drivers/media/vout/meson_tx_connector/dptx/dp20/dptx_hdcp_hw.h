/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_HDCP_HW_H__
#define __DPTX_HDCP_HW_H__

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/amlogic/media/vout/meson_tx_connector/hdmitx_common/hdmitx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_hdcp.h>
#include "dptx_hw.h"

#define DPTX_HDCP2_RXFIFO_LEN 0x460 // TODO
#define DPTX_HDCP2_RXFIFO_DAT 0x464 // TODO
#define MAX_FIFO_SIZE 600

#define DP_DDC_CMD_IVCTX             0x1009

#define DP_AON_CYP_CTL_IVCTX         0x1018

#define DP_HDCP_CTRL_IVCTX           0x120F

#define DP_RI_128_COMP_IVCTX         0x1224

#define DP_INTR2_SW_TPI_IVCTX        0x1265

#define DP_TPI_MISC_IVCTX            0x1607

#define DP_TPI_COPP_DATA1_IVCTX      0x1629

#define DP_TPI_COPP_DATA2_IVCTX      0x162A

#define DP_TPI_WR_BKSV_1_IVCTX       0x162B

#define DP_TPI_INTR_EN_IVCTX         0x163C

#define DP_TPI_INTR_ST0_IVCTX        0x163D

#define DP_TPI_KSV_FIFO_STAT_IVCTX   0x1641

#define DP_TPI_KSV_FIFO_FORW_IVCTX   0x1642

#define DP_TPI_BSTATUS1_IVCTX        0x1645

#define DP_TPI_DDC_MASTER_EN_IVCTX   0x16F8

// ------------------------------------------------------------
//   HDCP2 CORE
// ------------------------------------------------------------
#define DP_CP2TX_CTRL_0_IVCTX           0x1800
#define BIT_CP2TX_CTRL_0_RI_STRICT_MSG_CHK BIT(7)
#define BIT_CP2TX_CTRL_0_RI_IGNORE_HPD BIT(6)
#define BIT_CP2TX_CTRL_0_RI_KEEP_NSTRDKM BIT(5)
#define BIT_CP2TX_CTRL_0_RI_KEEP_KM_ON_HFAIL BIT(4)
#define BIT_CP2TX_CTRL_0_RI_WAIT_FIRST_V BIT(3)
#define BIT_CP2TX_CTRL_0_RI_SMNG_AUTO BIT(2)
#define BIT_CP2TX_CTRL_0_RI_DDC_SCL_RST_AUTO BIT(1)
#define BIT_CP2TX_CTRL_0_RI_DDC_SCL_RST_MAN BIT(0)

#define DP_CP2TX_CTRL_1_IVCTX           0x1801
#define DP_CP2TX_CTRL_2_IVCTX           0x1802
#define BIT_CP2TX_CTRL_2_RI_SEQNUMM_AUTO BIT(5)
#define BIT_CP2TX_CTRL_2_RI_CHK_SEQNUMV BIT(4)
#define BIT_CP2TX_CTRL_2_RI_CHK_RPT_EXCEED_FLAG BIT(3)
#define BIT_CP2TX_CTRL_2_RI_CUPD_HW BIT(2)
#define BIT_CP2TX_CTRL_2_RI_CUPD_START BIT(1)
#define BIT_CP2TX_CTRL_2_RI_CUPD_DONE BIT(0)

#define DP_CP2TX_INTR0_IVCTX            0x1803
#define BIT_CP2TX_INTR0_POLL_INTERVAL BIT(7)
#define BIT_CP2TX_INTR0_REAUTH_REQ BIT(6)
#define BIT_CP2TX_INTR0_CCHK_FAIL BIT(5)
#define BIT_CP2TX_INTR0_CCHK_DONE BIT(4)
#define BIT_CP2TX_INTR0_HASH_FAIL BIT(3)
#define BIT_CP2TX_INTR0_RPT_READY_CHANGE BIT(2)
#define BIT_CP2TX_INTR0_AUTH_FAIL BIT(1)
#define BIT_CP2TX_INTR0_AUTH_DONE BIT(0)

#define DP_CP2TX_INTR1_IVCTX            0x1804
#define BIT_CP2TX_INTR1_RO_GP3 BIT(7)
#define BIT_CP2TX_INTR1_RO_CERT_SENT_RCVD BIT(6)
#define BIT_CP2TX_INTR1_RO_RPT_SMNG_XFER_DONE BIT(5)
#define BIT_CP2TX_INTR1_RO_RPT_RCVID_XFER_DONE BIT(4)
#define BIT_CP2TX_INTR1_RO_SKE_SENT_RCVD BIT(3)
#define BIT_CP2TX_INTR1_RO_AKE_SEND_RVCD BIT(2)
#define BIT_CP2TX_INTR1_RPT_SMNG_CHANGED BIT(1)
#define BIT_CP2TX_INTR1_RPT_RCVID_CHANGED BIT(0)

#define DP_CP2TX_INTR2_IVCTX            0x1805
#define DP_CP2TX_INTR3_IVCTX            0x1806
#define DP_CP2TX_INTR0_MASK_IVCTX       0x1807
#define DP_CP2TX_INTR1_MASK_IVCTX       0x1808
#define DP_CP2TX_INTR2_MASK_IVCTX       0x1809
#define DP_CP2TX_INTR3_MASK_IVCTX       0x180a
#define DP_CP2TX_INTRSTATUS_IVCTX       0x180b
#define DP_CP2TX_AUTH_STAT_IVCTX        0x180c
#define DP_CP2TX_STATE_IVCTX            0x180d
#define DP_CP2TX_GEN_STATUS_IVCTX       0x180e
#define BIT_CP2TX_GEN_STATUS_RO_SKE_DONE BIT(4)
#define BIT_CP2TX_GEN_STATUS_RO_RPT_READY BIT(3)
#define BIT_CP2TX_GEN_STATUS_RO_REPEATER BIT(2)
#define BIT_CP2TX_GEN_STATUS_RO_HPD BIT(1)
#define BIT_CP2TX_GEN_STATUS_RO_PRG_SEL BIT(0)

#define DP_CP2TX_ROSC_BIST_IVCTX        0x180f
#define DP_CP2TX_TP0_IVCTX              0x1810
#define DP_CP2TX_TP1_IVCTX              0x1811
#define DP_CP2TX_TP2_IVCTX              0x1812
#define DP_CP2TX_TP3_IVCTX              0x1813
#define DP_CP2TX_TP4_IVCTX              0x1814
#define DP_CP2TX_TP5_IVCTX              0x1815
#define DP_CP2TX_TP6_IVCTX              0x1816
#define DP_CP2TX_TP7_IVCTX              0x1817
#define DP_CP2TX_TP8_IVCTX              0x1818
#define DP_CP2TX_TP9_IVCTX              0x1819
#define DP_CP2TX_TP10_IVCTX             0x181a
#define DP_CP2TX_TP11_IVCTX             0x181b
#define DP_CP2TX_TP12_IVCTX             0x181c
#define DP_CP2TX_TP13_IVCTX             0x181d
#define DP_CP2TX_TP14_IVCTX             0x181e
#define DP_CP2TX_TP15_IVCTX             0x181f
#define DP_CP2TX_GP_IN0_IVCTX           0x1820
#define DP_CP2TX_GP_IN1_IVCTX           0x1821
#define DP_CP2TX_GP_IN2_IVCTX           0x1822
#define DP_CP2TX_GP_IN3_IVCTX           0x1823
#define DP_CP2TX_GP_IN4_IVCTX           0x1824
#define DP_CP2TX_GP_IN5_IVCTX           0x1825
#define DP_CP2TX_GPCTL_IVCTX            0x1826
#define DP_CP2TX_GP_OUT0_IVCTX          0x1827
#define DP_CP2TX_GP_OUT1_IVCTX          0x1828
#define DP_CP2TX_GP_OUT2_IVCTX          0x1829
#define DP_CP2TX_GP_OUT3_IVCTX          0x182a
#define DP_CP2TX_GP_OUT4_IVCTX          0x182b
#define DP_CP2TX_GP_OUT5_IVCTX          0x182c
#define DP_CP2TX_RX_ID_CORE_0_IVCTX     0x182d
#define DP_CP2TX_RX_ID_CORE_1_IVCTX     0x182e
#define DP_CP2TX_RX_ID_CORE_2_IVCTX     0x182f
#define DP_CP2TX_RX_ID_CORE_3_IVCTX     0x1830
#define DP_CP2TX_RX_ID_CORE_4_IVCTX     0x1831
#define DP_CP2TX_RPT_DETAIL_IVCTX       0x1832
#define DP_CP2TX_RPT_SMNG_K_IVCTX       0x1833
#define DP_CP2TX_RPT_DEPTH_IVCTX        0x1834
#define DP_CP2TX_RPT_DEVCNT_IVCTX       0x1835
#define DP_CP2TX_SEQ_NUM_V_0_IVCTX      0x1836
#define DP_CP2TX_SEQ_NUM_V_1_IVCTX      0x1837
#define DP_CP2TX_SEQ_NUM_V_2_IVCTX      0x1838
#define DP_CP2TX_SEQ_NUM_M_0_IVCTX      0x1839
#define DP_CP2TX_SEQ_NUM_M_1_IVCTX      0x183a
#define DP_CP2TX_SEQ_NUM_M_2_IVCTX      0x183b
#define DP_CP2TX_IPT_CTR_7to0_IVCTX     0x183c
#define DP_CP2TX_IPT_CTR_15to8_IVCTX    0x183d
#define DP_CP2TX_AESCTL_IVCTX           0x183e
#define DP_CP2TX_TX_CTRL_0_IVCTX        0x1870
#define BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR_START BIT(4)
#define BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_WR BIT(3)
#define BIT_CP2TX_TX_CTRL_0_RI_RPT_SMNG_XFER_START BIT(2)
#define BIT_CP2TX_TX_CTRL_0_RI_RPT_RCVID_RD_START BIT(1)
#define BIT_CP2TX_TX_CTRL_0_RI_RPT_RCVID_RD BIT(0)

#define DP_CP2TX_TX_STATUS_IVCTX        0x1871
#define DP_CP2TX_TX_RPT_SMNG_IN_IVCTX   0x1872
#define DP_CP2TX_RPT_RCVID_OUT_IVCTX    0x1873
#define DP_CP2TX_CIPHER_CTL2_IVCTX      0x1874
#define DP_CP2TX_GP0_IVCTX              0x1875
#define DP_CP2TX_GP1_IVCTX              0x1876

//==================== HDCP2XWRAPPER_REG===============
#define             DP_HDCP2X_DEBUG_CTRL0_IVCTX    0x18a0
#define             DP_HDCP2X_DEBUG_CTRL1_IVCTX    0x18a1
#define             DP_HDCP2X_DEBUG_CTRL2_IVCTX    0x18a2
#define             DP_HDCP2X_DEBUG_CTRL3_IVCTX    0x18a3
#define             DP_HDCP2X_DEBUG_CTRL4_IVCTX    0x18a4
#define             DP_HDCP2X_DEBUG_STAT0_IVCTX    0x18a5
#define             DP_HDCP2X_DEBUG_STAT1_IVCTX    0x18a6
#define             DP_HDCP2X_DEBUG_STAT2_IVCTX    0x18a7
#define             DP_HDCP2X_DEBUG_STAT3_IVCTX    0x18a8
#define             DP_HDCP2X_DEBUG_STAT4_IVCTX    0x18a9
#define             DP_HDCP2X_DEBUG_STAT5_IVCTX    0x18aa
#define             DP_HDCP2X_DEBUG_STAT6_IVCTX    0x18ab
#define             DP_HDCP2X_DEBUG_STAT7_IVCTX    0x18ac
#define             DP_HDCP2X_DEBUG_STAT8_IVCTX    0x18ad
#define             DP_HDCP2X_DEBUG_STAT9_IVCTX    0x18ae
#define            DP_HDCP2X_DEBUG_STAT10_IVCTX    0x18af
#define            DP_HDCP2X_DEBUG_STAT11_IVCTX    0x18b0
#define            DP_HDCP2X_DEBUG_STAT12_IVCTX    0x18b1
#define            DP_HDCP2X_DEBUG_STAT13_IVCTX    0x18b2
#define            DP_HDCP2X_DEBUG_STAT14_IVCTX    0x18b3
#define            DP_HDCP2X_DEBUG_STAT15_IVCTX    0x18b4
#define                 DP_HDCP2X_TX_SRST_IVCTX    0x18b5
#define                 DP_HDCP2X_POLL_CS_IVCTX    0x18b6
#define      DP_HDCP2X_CUPD_START_ADDR_LO_IVCTX    0x18b7
#define      DP_HDCP2X_CUPD_START_ADDR_HI_IVCTX    0x18b8
#define DP_HDCP2X_CUPD_SIGN_START_ADDR_LO_IVCTX    0x18b9
#define DP_HDCP2X_CUPD_SIGN_START_ADDR_HI_IVCTX    0x18ba
#define   DP_HDCP2X_PRAM_SIGN_END_ADDR_LO_IVCTX    0x18bb
#define   DP_HDCP2X_CUPD_SIGN_END_ADDR_HI_IVCTX    0x18bc
#define                   DP_HDCP2X_CTL_0_IVCTX    0x18bd
#define                   DP_HDCP2X_CTL_1_IVCTX    0x18be
#define                   DP_HDCP2X_CTL_2_IVCTX    0x18bf
#define            DP_HDCP2X_CUPD_SIZE_LO_IVCTX    0x18c0
#define            DP_HDCP2X_CUPD_SIZE_HI_IVCTX    0x18c1
#define                 DP_HDCP2X_GEN_STA_IVCTX    0x18c2
#define               DP_HDCP2X_POLL_VAL0_IVCTX    0x18c3
#define               DP_HDCP2X_POLL_VAL1_IVCTX    0x18c4
#define                DP_HDCP2X_DDCM_STS_IVCTX    0x18c5
#define               DP_HDCP2X_ROSC_BIST_IVCTX    0x18c6
#define                DP_HDCP2_PRAM_DATA_IVCTX    0x18cf
#define            DP_HDCP2X_DEBUG_STAT16_IVCTX    0x18d0

enum hdcp_msgid {
	NULL_MSG = 1,
	AKE_INIT = 2,
	AKE_SEND_CERT = 3,
	AKE_NO_STORED_EKM = 4,
	AKE_STORED_EKM = 5,
	AKE_SEND_RRX = 6,
	AKE_SEND_H_PRIME = 7,
	AKE_SEND_PAIRING_INFO = 8,
	LC_INIT = 9,
	LC_SEND_L_PRIME = 10,
	SKE_SEND_EKS = 11,
	REP_AUTH_SEND_RXID_LIST = 12,
	REP_AUTH_SEND_ACK = 15,
	REP_AUTH_STREAM_MANAGE = 16,
	REP_AUTH_STREAM_READY = 17,
	REP_AUTH_WRITE_TYPE = 18,
	UNKNOWN_MSG_ID,
};

//below struct same as hdmitx
/* 1. interrupts struct */
struct dp_intr_t;
typedef void(*dp_intr_cb)(struct dp_intr_t *, void *);

struct dp_intr_t {
	const u32 intr_mask_reg;
	const u32 intr_st_reg;
	const u32 intr_clr_reg;
	const unsigned int intr_top_bit;
	u32 mask_data;
	u32 st_data;
	dp_intr_cb callback;
};

/* intr_array will be used for ISR quickly save status
 * note: the priority is in descending order
 */
struct dptx_intr {
	struct dp_intr_t cp2tx_intr0;
	struct dp_intr_t cp2tx_intr1;
	struct dp_intr_t cp2tx_intr2;
	struct dp_intr_t cp2tx_intr3;
};

struct hdcp_csm_t;
struct intr_t;

struct hdcp2x_csm {
	/* seq_num_m value, hdcp2x use only */
	u32 seq_num_m;
	/* streamid_type */
	u16 streamid_type;
};

/* for hdcp2x */
struct dptx_hdcp2x {
	/* dptx hdcp hw relate */
	/* 8051 send fifo except for smg and rpt_send_ack msg */
	u8 snd_fifo[MAX_FIFO_SIZE];
	/* 8051 send fifo specially for stream management msg */
	u8 snd_fifo_smg[MAX_FIFO_SIZE];
	/* 8051 send fifo specially for rpt_send_ack msg */
	u8 rpt_send_ack_fifo[MAX_FIFO_SIZE];
	u32 snd_fifo_len;
	u32 smg_fifo_len;
	u32 rpt_send_ack_fifo_len;

	/* dptx hdcp spec related */
	u8 rxstatus;
	/*
	 * bit[23:16] version
	 * bit[1]     hdcp_capable
	 * bit[0]     repeater
	 * per chapter2.15 of DP HDCP2.3 spec, DPCD address of HDCP is in big-endian,
	 * so rxcap[0] store Version, rxcap[2] store hdcp_capable & repeater
	 */
	u8 rxcap[RX_CAPS_LEN];
	/*
	 * bit[23:16] version, must set to 0x2
	 * bit[15:0]  reserved as 0
	 */
	u32 tx_cap;

	u8 rx_info[RX_INFO_SIZE];
	u32 rcv_list_len;
	u8 receiver_id_list[RCVID_LIST_SIZE];
	u8 stream_ready[STREAM_READY_SIZE];
	u8 ake_send_cert_fifo[AKE_SEND_CERT_FIFO];
	u8 h_prime_fifo[H_PRIME_SIZE];
	u8 ekhkm_fifo[EKHKM_SIZE];
	u8 l_prime_fifo[L_PRIME_SIZE];

	/* for irq */
	struct completion send_fifo_completion;
	struct completion send_smg_fifo_completion;
	struct completion pairing_available_completion;
	struct completion h_available_completion;
	struct completion ready_completion;

	/* for debug: delay after send ake_init and before read ake_send_cert;
	 * no delay by default
	 */
	u32 ake_init_delay_ms;
	/* true: set hdcp type after SKE_Send_EKS per CTS spec 1a-01-05
	 * false: set hdcp type after ake_init;
	 */
	bool type_pos_after_ske;
	/* refer to DP hdcp2.3 spec Figure 3-3 */
	u8 hdcp_type;
	/* hdcp encryption delay after auth done, per DP hdcp2.3 spec chapter2.4:
	 * HDCP Encryption may be enabled 200 ms after the transmission
	 * of the encrypted Session Key and Type value to the HDCP Receiver
	 * and at no time prior
	 */
	u32 hdcp_enc_delay_ms;
	bool hdcp_skip_enc;
	/* enable SW handler for 8051 hdcp22 interrupts */
	bool enable_8051_intr_handle;
	/* for debug only: ignore hdcp2x link integrity failure cp_irq */
	bool ignore_link_integrity;
	/* parameters for repeater content stream management */
	struct hdcp2x_csm csm_msg;
	struct delayed_work hdcp22_reauth_work;
	struct delayed_work hdcp22_rpt_work;
	struct dptx_hw_common *bind_hw_comm;
};

/* hdcp tx 1.x structure */
struct dptx_hdcp1x {
	/* key selection vector */
	u8 aksv[5];
	/* 64-bit pseudo-random number */
	u8 an[8];
	/* 56-bit value generated from bksv */
	/* u64 km; */
	/* receiver key selection vector (read from dpcd) */
	u8 bksv[5];
	/* M0 value (calculated with Ks and r0) */
	/* u64 m0; */
	/* HDCP status register (read from dpcd) */
	u8 bstatus;
	/* HDCP binfo register (read from dpcd) */
	u16 binfo;
	/* HDCP ainfo register */
	u8 ainfo;
	/* HDCP capabilities (read from dpcd) */
	u8 bcaps;
	/* r0 value, generated from km and the cipher block */
	u32 r0;
	/* r0-prime value (read from dpcd) */
	u16 r0_prime;
	/* device service IRQ */
	/* u8 dev_svc_irq; */
	/* ksv list head */
	u8 *ksv_lists;
	/* ksv list current position pointer */
	u8 *ksv_next;
	u8 blk_v[20];
	u8 blk_v_prime[20];

	/* timeout period for HW to create r0 */
	unsigned long intenal_r0_timeout_ms;
	/* timeout period for DPRX to trigger CP_IRQ and r0' available */
	u32 rx_r0_timeout_ms;
	/* for hdcp1.x repeater, READY for ksv list and V' */
	unsigned long rpt_ksv_list_rdy_timeout_ms;
	/* timeout period for HW to calculate SHA */
	unsigned long internal_sha_timeout_ms;

	/* hdcp1x enable/disable lock */
	struct mutex hdcp1x_lock;
	bool hdcp1x_en;
	/* for hdcp1.x work */
	struct workqueue_struct *hdcp_wq;
	struct delayed_work hdcp1x_reauth_work;
	/* r0' read/check process */
	struct delayed_work hdcp1x_r0_work;
	/* wait r0' CP_IRQ timeout handler */
	struct delayed_work hdcp1x_r0_timeout_work;
	/* KSV list/V' read/check handler */
	struct delayed_work hdcp1x_ksv_list_work;
	/* wait KSV_list READY CP_IRQ timeout handler */
	struct delayed_work hdcp1x_ksv_list_timeout_work;
	bool auth_result;

	struct dptx_hw_common *bind_hw_comm;
};

/* hw21 core private hdcp struct */
struct dptx_hdcp_priv {
	bool hdcptx_enabled;
	enum hdcptx_start_type_t hdcptx_start_type;

	/* hdcp stop & start should be mutexed */
	struct mutex hdcptx_auth_mutex;
	struct hdcptx_common *bind_hdcptx_comm;

	/* for dptx20 private task manager */
	struct tx_task_manager *task_mgr;

	struct dptx_hdcp2x *dptx_hdcp22_inst;
	struct dptx_hdcp1x *dptx_hdcp1x_inst;
};

/* dptx hdcp2x SW functions */
void dptx_hdcp2x_enable(struct dptx_hdcp2x *dp_hdcp22);
void dptx_hdcp2x_disable(struct dptx_hdcp2x *dp_hdcp22);
void dptx_hdcp2_send_fifo_intr_handler(struct dptx_hdcp_priv *p_hdcp);
void dptx_hdcp2x_cp_irq_handle(void *dp_hdcp_data, u8 rx_status);
struct dptx_hdcp2x *dptx20_hdcp22_inst_init(struct hdcptx_common *hdcptx_comm);
void dptx20_hdcp22_inst_uninit(struct dptx_hdcp2x *dp_hdcp);
void dptx_hdcp_enable_intr(struct dptx_hw_common *hw_comm, bool en);
void dptx_hdcp2x_process_intr(void *hdcptx_instance, u8 int_reg[]);
/* dptx hdcp2x HW function */
void dptx_hdcp2_hw_enable_write(struct dptx_hw_common *tx_comm, bool enable);
void dptx_hdcp2_hw_stream_cipher_write(struct dptx_hw_common *tx_comm, bool enable);
void hdcp2_cipher_enable(struct dptx_hw_common *tx_comm);
void dptx_hdcp2_stream_manage_process(struct dptx_hw_common *hw_comm,
		struct hdcp2x_csm *csm_msg);
bool dptx_hdcptx2_ds_rptr_capability(struct dptx_hw_common *hw_comm);
void dptx_hdcp2x_rpt_smng_xfer_start(struct dptx_hw_common *hw_comm);
/* Return value only meaningful for GET_HDCP22_TOPO; SET path always returns false. */
bool dptx_hdcptx22_topo_ctrl(struct dptx_hw_common *hw_comm, int cmd, int topo_type);
bool dptx_hdcptx2_auth_status(struct dptx_hw_common *hw_comm);
u8 dptx_hdcp2x_get_state_st(struct dptx_hw_common *hw_comm);
void dptx_hdcp2x_intr_enable(struct dptx_hw_common *hw_comm, struct dp_intr_t *pint, bool en);
void dptx_hdcp2_state_init(struct dptx_hw_common *tx_comm);
void dptx_hdcp2_pa_core_init(struct dptx_hw_common *tx_comm);

/* dptx hdcp1.x SW functions */
struct dptx_hdcp1x *dptx20_hdcp1x_init(struct hdcptx_common *hdcptx_comm);
void dptx_hdcp1x_uninit(struct dptx_hdcp1x *dptx_hdcp1x_inst);
void dptx_hdcp1x_auth_enable(struct dptx_hdcp1x *dptx_hdcp14);
void dptx_hdcp1x_auth_disable(struct dptx_hdcp1x *dptx_hdcp14);
void dptx_hdcp1x_cp_irq_handle(void *p_hdcp_data, u8 bstatus);
void dptx_hdcp14_load_key_pre(struct hdcptx_common *hdcptx_comm);

/* dptx hdcp top functions */
void *dptx20_hdcp_init(void *hdcp_data);
void dptx20_hdcp_uninit(void *hdcptx_instance);
int dptx_get_hdcp_rx_ver(struct hdcptx_common *hdcptx_comm);
bool dptx_get_hdcptx_result(struct hdcptx_common *hdcptx_comm, int hdcp_type);

#endif
