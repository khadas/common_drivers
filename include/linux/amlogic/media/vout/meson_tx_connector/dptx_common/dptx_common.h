/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_COMMON_H
#define __DPTX_COMMON_H

#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_dev.h>
//todo dp and hdmitx move the same location
#include <linux/amlogic/media/vout/meson_tx_connector/hdmitx_common/hdmitx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_hdcp.h>

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
#include <linux/amlogic/pm.h>
#endif

#define MESON_DPTX_CTS_MODE	BIT(0)
#define MESON_DPTX_MIN_LR_LC	BIT(1)

#define MESON_DPTX_LT_POLICY_MASK	GENMASK(1, 0)
#define MESON_DPTX_LT_POLICY_P1		(GENMASK(1, 0) & MESON_DPTX_CTS_MODE)
#define MESON_DPTX_LT_POLICY_P2		(GENMASK(1, 0) & 0)
#define MESON_DPTX_LT_POLICY_P3		(GENMASK(1, 0) & MESON_DPTX_MIN_LR_LC)

struct dptx_hw_common;

struct meson_dp_aux_msg {
	unsigned int address;
	u8 request;
	u8 reply;
	void *buffer;
	size_t size;
};

struct meson_dp_aux {
	/**
	 * @name: user-visible name of this AUX channel and the
	 * I2C-over-AUX adapter.
	 *
	 * It's also used to specify the name of the I2C adapter. If set
	 * to %NULL, dev_name() of @dev will be used.
	 */
	const char *name;

	/**
	 * @hw_mutex: internal mutex used for locking transfers.
	 *
	 * Note that if the underlying hardware is shared among multiple
	 * channels, the driver needs to do additional locking to
	 * prevent concurrent access.
	 */
	struct mutex hw_mutex;

	/**
	 * @i2c_nack_count: Counts I2C NACKs, used for DP validation.
	 */
	unsigned int i2c_nack_count;
	/**
	 * @i2c_defer_count: Counts I2C DEFERs, used for DP validation.
	 */
	unsigned int i2c_defer_count;
};

enum timer_wait_type {
	TIMER_WAIT,
	TIMER_ISR,
	TIMER_REPEAT_ISR,
};

struct timer_config {
	u32 timer_type;
	enum timer_wait_type wait_type;
	u32 us; // timeout count in microseconds
	s32 repeater_times; // -1 means infinite times
	void (*callback)(void *cb_data);
	void *cb_data;
};

struct dptx_timer_handler {
	/* each timer has its own mutex */
	struct mutex timer_mutex;
	struct timer_config cfg;
};

struct meson_tx_phy;

/* dptx fresh rate/timing limitation, lane/link_rate limitation */
struct dptx_cap {
	u16 max_fresh_rate;
	u16 max_h_active;
	u16 max_v_active;
	u16 max_lane_count;
	u32 max_link_rate; /* unit: kHz, 5400000 is 5.4Gbps */
};

struct dp_debug_param {
	unsigned int avmute_frame;
};

struct meson_dptx_hdr {
	u32 hdr_transfer_feature;
	u32 hdr_color_feature;
	u32 colormetry;
	enum tx_packet_type dp_hdr_status;

	int hdr_mute_frame;
	/* hdr mute operation */
	unsigned char vid_mute_op;
	/* hdr format state */
	u32 hdmi_last_hdr_mode;

	struct dptx_common *bind_instance;
};

struct dptx_common {
	struct meson_tx_dev base;
	int drm_dptx_id;

	struct dptx_hw_common *hw_comm;
	struct link_train_t *link_train;
	struct notifier_block dpphy_to_core_nb;
	/* registered only for non-eDP cores (is_edp_core == false) */
	struct notifier_block reboot_nb;

	/* instance index */
	u32 dev_idx;
	/* true: eDP dedicated core, false: DP dedicated core */
	u32 is_edp_core;
	/* true: dp_core used for eDP, false: dp_core used for DP.
	 * for edp_core, this flag will be true.
	 */
	bool edp_usage;
	/* use external edptx driver to control HW core
	 * only valid when is_edp_core or edp_usage is true.
	 * true: dp_core/edp_core used by external edptx driver;
	 * false: dp_core/edp_core used by dptx driver
	 */
	bool ext_edptx_drv_en;
	/*
	 * bit[1:0] link rate and lane count policy for link train
	 *     0 1    P1, max lr, max lc, for CTS test
	 *     0 0    P2, min lr, max lc, for normal use
	 *     1 0    P3, min lr, min lc, the minimal total bw
	 */
	u32 meson_dptx_policy;

	struct dptx_aux *tx_aux;
	struct dptx_hw_fmt_para hw_fmt_para;
	/* link/sink status get after irq_hpd or hotplug */
	unsigned char link_sink_status[6];

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
	struct early_suspend es;
	bool es_registered;
#endif

	/* same as hdmitx hpcp */
	/* hdcp realted */
	struct hdcptx_common hdcptx_comm;
	/* hw private hdcp struct */
	void *hdcptx_priv;
	/* hdr */
	struct meson_dptx_hdr *hdr_state;
	u32 hdr_priority;
	/* edid hdr/dv cap lock, hdr/dv handle in irq, need spinlock */
	spinlock_t edid_spinlock;
	/* debug & log */
	struct dp_debug_param debug_param;
	struct proc_dir_entry *dptx_proc_dbgfs;
	struct proc_dir_entry *dptx_proc_dump;
	struct device_link *vpu_link;
};

#define to_dptx_common(x)	container_of(x, struct dptx_common, base)
#define conn_to_dptx_common(x) container_of(to_meson_tx_dev(x), struct dptx_common, base)

/* for drm */
int dptx_get_mode_list(struct dptx_common *tx_comm, struct tx_timing **timing_list);
void dptx_register_dev_to_txdev_xlate(struct meson_tx_dev *base,
		conn_dev_to_txdev convert);
bool dptx_common_get_hdcp_user_state(struct dptx_common *tx_comm);
bool dptx_common_get_ready_state(struct dptx_common *tx_comm);
const struct hdr_info *dptx_common_get_hdr_info_rx(struct dptx_common *tx_comm);
bool dptx_common_get_edid_valid_state(struct dptx_common *tx_comm);
bool dptx_common_edid_check_valid(struct dptx_common *tx_comm);
u32 dptx_common_get_vrr_cap(struct dptx_common *tx_comm);
bool dptx_common_edid_parse(struct dptx_common *tx_comm);
unsigned int dptx_common_get_content_types(struct dptx_common *tx_comm);
int dptx_common_get_hdr_status(struct dptx_common *tx_comm);
int dptx_get_hdr_priority(struct dptx_common *tx_comm, u32 *hdr_priority);
bool dptx_common_get_ready_state(struct dptx_common *tx_comm);

#define AVMUTE_PATH_1 0x80 //mute by avmute sysfs node
#define AVMUTE_PATH_2 0x40 //mute by upstream side request re-auth
#define AVMUTE_PATH_DRM 0x20 //called by drm;
#define AVMUTE_PATH_DPTX 0x10 //internal use
int dptx_common_avmute_locked(struct dptx_common *tx_comm,
	int mute_flag, int mute_path_hint);

unsigned int dptx_common_get_hdcp_mode(struct dptx_common *tx_comm);
unsigned int dptx_common_set_hdcp_mode(struct dptx_common *tx_comm, u8 hdcp_mode,
	enum hdcp_state hdcp_state);
unsigned int drm_dptx_common_get_tx_hdcp_cap(struct dptx_common *tx_comm);
unsigned int drm_dptx_common_get_rx_hdcp_cap(struct dptx_common *tx_comm);
int drm_dptx_common_register_hdcp_notify(struct dptx_common *tx_comm,
					   struct connector_hdcp_cb *cb);
int dptx_set_hdr_priority(struct dptx_common *tx_comm, u32 hdr_priority,
		struct hdr_info *hdr_info, struct dv_info *dv_info);
#endif
