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
#define HDCP2X_MAX_DEV     31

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
	enum meson_audio_type type;
	enum dptx_audio_interface audio_interface;
	/* AES/IEC958 channel status bits */
	unsigned char status[24];
	/* should same as dptx_common meson_dptx_policy */
	u32 dptx_policy;
};

struct dptx_hw_common {
	struct meson_tx_hw hw_base;
	enum meson_tx_dp_chip chip_type;

	/* irq id of dptx */
	u32 dptx_irq_id;
	u32 hdcp2tx_irq_id;
	u32 irq_dptx_vsync;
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

	u32 hdcp_auth_delay_ms;
	/* debug only: override CP2TX_TP0~15 in dptx_hdcp2_pa_core_init,
	 * bit n set = use hdcp_tp_override_val[n] instead of the default value
	 */
	u16 hdcp_tp_override_mask;
	u8 hdcp_tp_override_val[16];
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

	/* 0: venc0; 1: venc1 */
	u8 enc_idx;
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
