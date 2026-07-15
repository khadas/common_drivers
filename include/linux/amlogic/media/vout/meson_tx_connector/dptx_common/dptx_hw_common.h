/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_HW_COMMON_H
#define __DPTX_HW_COMMON_H

#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_hw.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_audio.h>

#define MAX_FIFO_SIZE      600

/* rx_info: 2, seq_num_v: 3, v: 16, receiver id list: 5 * device_count,
 * the max device_count is 31, so the maximum rcv_id_list length is 176
 */
#define RCVID_LIST_SIZE    176
#define RX_INFO_SIZE       2
#define STREAM_READY_SIZE  32
#define AKE_SEND_CERT_FIFO   533
#define H_PRIME_SIZE       32
#define EKHKM_SIZE         16
#define L_PRIME_SIZE        32
#define RX_CAPS_LEN        3

// 0: HW 0   AUX 0   OK
// 1: HW 1   AUX 0
// 2: HW 0   AUX 1
// 3: HW 1   AUX 1   OK
#define TYPE_TEST_PATTERN 3

/* HDCP2.3 RXCAP */
#define RXCAP_REPEATER		BIT(0)
#define RXCAP_HDCP_CAPABLE		BIT(1)

/* chip type */
enum meson_tx_dp_chip {
	MESON_DP_CHIP_ID_A9,
	MESON_DP_CHIP_ID_A10,
};

/* dptx audio mute mode */
enum aud_mute_mode {
	ALL_MUTE,
	PAYLOAD_MUTE,
};

struct dptx_timer_manager {
	u32 timers_num;
	struct dptx_timer_handler *handlers;
};

struct dptx_aux;
struct dptx_aux_msg;
struct dptx_sdp_buf;

struct hdcp2x_csm {
	/* seq_num_m value, hdcp2x use only */
	u32 seq_num_m;
	/* streamid_type */
	u16 streamid_type;
};

/* for hdcp2x */
struct dptx_hdcp {
	/* dptx hdcp hw releate */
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
	/* parameters for repeater content stream management */
	struct hdcp2x_csm csm_msg;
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
	u8 *ksv_lists;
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

struct dptx_audio_config {
	/* need to get the current timing information for SDP window calculation */
	const struct tx_timing *timing;
	/* index of the selected audio source */
	int vc_id;
	/* configured link rate */
	u32 link_rate;
	/* selected sample rate */
	u32 sample_rate;
	/* number of audio channels requested */
	u32 number_of_channels;
	/* selected clock mode */
	u32 clock_mode;
	u32 maud;
	u32 naud;
	u32 ats_interval;
	enum meson_audio_type type;
	enum dptx_audio_interface audio_interface;
	/* AES/IEC958 channel status bits */
	unsigned char status[24];
};

struct dptx_hw_common {
	struct meson_tx_hw hw_base;
	enum meson_tx_dp_chip chip_type;

	/* irq id of dptx */
	u32 dptx_irq_id;
	u32 hdcp2tx_irq_id;
	/* wait timer before hpd plugin handle */
	u32 hpd_in_filter_ms;

	/* instance index */
	u32 dev_idx;

	/* core ID/revision */
	u32 core_info;
	bool mst_en;
	bool fec_en;
	u8 psr_en;
	bool hpd_lock;
	/* the spinlock for secondary data packet */
	spinlock_t sdp_lock;

	/* point to aux instance in dptx_common, as it's needed in
	 * mst config during HW mode set
	 */
	struct dptx_aux *tx_aux;
	/* transfers a message representing a single AUX transaction.
	 * Upon success, the implementation should return the number
	 * of payload bytes that were transferred, or a negative
	 * error-code on failure.
	 *
	 * The function must only modify the reply field of
	 * the dptx_aux_msg structure.
	 */
	ssize_t (*aux_transfer)(struct dptx_hw_common *tx_comm, struct dptx_aux_msg *msg);
	struct dptx_timer_manager *timer_manager;
	struct dptx_sdp_buf *sdp_buf;

	/* true: eDP dedicated core, false: DP dedicated core */
	u32 is_edp_core;
	/* true: dp_core used for eDP, false: dp_core used for DP.
	 * for edp_core, this flag will be true.
	 */
	bool edp_usage;
	/* use external edptx driver to control HW edp/dp core */
	bool ext_edptx_ctrl_en;
	/* bit which set to 1 will not trigger intr */
	u32 edptx_intr_mask;
	/* hpd intr state for edptx core */
	u32 edptx_hpd_intr_state;
	/* for link training debug */
	u8 force_tps_pattern;
	/* DP1.4 chapter2.2.3 stream clk and link symbol clk share the same reference clk */
	bool vid_clk_sync_mode;

	/* dptx20 hdcp data, TODO, rename struct to dptx20_hdcp_data */
	struct dptx_hdcp *dp_hdcp;
	struct dptx_hdcp1x *dptx_hdcp1x_inst;
	struct delayed_work reauth_work;
	u32 hdcp_auth_delay_ms;
	/* HW output ready status for HDCP */
	bool dptx_hw_output_ready;
	/* dp reg spinlock */
	spinlock_t reg_spinlock;

	/*
	 * Firstly aud_conf will be built in dptx_build_hw_format_para(), such as link
	 * rate, video format. Then after audio mode setting, built the aud_conf again,
	 * such as audio sample rate, audio interface, ... etc.
	 * and this will be used for audio hw setting
	 */
	struct dptx_audio_config *aud_conf;
	enum aud_mute_mode mute_mode;
	/* mutex for audio */
	struct mutex aud_mutex;
};

struct dptx_ops {
	struct dptx_dbg_files_s *(*get_dbg_files)(void);
	int (*get_dbg_files_count)(void);
};

#define to_dptx_hw_common(x)	container_of(x, struct dptx_hw_common, hw_base)

int dptx_hw_cntl(struct meson_tx_hw *tx_hw, u32 cmd,
	void *input_argv, void *output_struct);

/***** dptx20 hw api*****/
struct meson_tx_hw *dptx20_alloc_tx_hw(void);
void dptx20_free_tx_hw(struct meson_tx_hw *tx_hw);

#endif
