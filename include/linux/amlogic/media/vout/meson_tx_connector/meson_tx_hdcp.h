/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_HDCP_H_
#define __MESON_TX_HDCP_H_

#include <linux/miscdevice.h>
#include <linux/amlogic/media/vout/hdcptx_tee_comm_if.h>

struct hdmitx_common;
struct hdmitx_hw_common;

enum hdcp_fallback_status {
	/*
	 * Default state:
	 * Initial state for HDCP 2.2 authentication.
	 * Failures in this state increment the failure counter.
	 */
	HDCP_FALLBACK_NONE = 0,

	/*
	 * Locked state:
	 * 1. HDCP 2.2 authentication succeeded. The system is locked into 2.2 mode,
	 * preventing future fallbacks even if later re-authentications fail.
	 * 2. HDCP 2.2 failed at first auth, and failure lasted over 8s.
	 * DRM has stopped 2.2 and forced HDCP 1.4.
	 */
	HDCP_FALLBACK_LOCKED = 1,
};

enum hdcp_state {
	HDCP_STATE_START = 0,
	HDCP_STATE_SUCCESS,
	HDCP_STATE_FAIL,
	HDCP_STATE_STOP,
	HDCP_STATE_DISCONNECT,
	HDCP_STATE_FORCE,
	HDCP_STATE_KEY_READY,
};

enum hdcptx_start_type_t {
	HDCP_START_NONE,
	HDCP_START_HDCP1X,
	HDCP_START_HDCP2X,
	HDCP_START_AUTO,
};

enum hdcp_ver_t {
	HDCP_VER_NONE,
	HDCP_VER_HDCP1X,
	HDCP_VER_HDCP2X,
};

enum hdcp22_topo_cmd_t {
	NONE_HDCP22_TOPO,
	GET_HDCP22_TOPO,
	SET_HDCP22_TOPO,
};

struct hdcptx_common;

struct hdcptx_api {
	bool (*get_hdcptx_lstore)(struct hdcptx_common *hdcptx_comm, int hdcp_type);
	bool (*get_hdcptx_result)(struct hdcptx_common *hdcptx_comm, int hdcp_type);
	bool (*hdcptx_get_auth_done_sts)(struct hdcptx_common *hdcptx_comm, u8 hdcp_mode);
	bool (*hdcptx22_topo_ctrl)(struct hdcptx_common *hdcptx_comm, int cmd, int topo_type);
	void (*hdcptx_reset_param)(void *hdcptx_instance);
	void (*hdcptx_enable)(void *hdcptx_instance, int hdcp_type, unsigned long delay);
	void (*hdcptx_disable)(void *hdcptx_instance);
	int (*get_hdcprx_ver)(struct hdcptx_common *hdcptx_comm);
	u32 (*get_hdcptx_mode)(void *hdcptx_instance);
	u8 (*hdcptx_reauth_req)(void *hdcptx_instance, u8 hdcp_version);
	void (*hdcptx_uninit)(void *hdcptx_instance);
	void (*hdcptx_debug)(void *hdcptx_instance, const char *buf);
	void (*hdcptx14_get_aksv)(struct hdcptx_common *hdcptx_comm, u8 *p_aksv, u8 b);
	void (*hdcptx14_get_an)(struct hdcptx_common *hdcptx_comm, u8 *p_an, u8 b);
	void (*hdcptx14_get_bstatus)(struct hdcptx_common *hdcptx_comm, u8 *p_bstatus);
	void (*hdcptx14_get_bksv)(struct hdcptx_common *hdcptx_comm, u8 *p_bksv, u8 b);
	u16 (*hdcptx14_get_ri)(struct hdcptx_common *hdcptx_comm);
	int (*hdcptx_validate_key)(struct hdcptx_common *hdcptx_comm, int hdcp_type);
	void (*hdcptx14_load_key_pre)(struct hdcptx_common *hdcptx_comm);
};

struct hdcptx_common {
	/* device which communicate with hdcp_tx22 daemon and tee_hdcp */
	struct hdcptx_tee_comm_dev hdcptx_tee_dev;
	/* hdcptx instance bound connector ID */
	u32 connector_id;

	/* current hdcp mode, 2: hdcp2.2, 1: hdcp1.4, 8: hdcp off */
	u8 hdcp_mode;
	u8 test_hdcp_mode;
	/* hdcp tx key status, note it may be changed for debug purpose */
	u32 hdcp_lstore;
	/* note it contains the actual loaded key status */
	u32 hdcp_key_real_sts;
	/* hdcp repeater enable, such as on T7 platform */
	bool hdcp_rpt_en;
	/* save the hdcp auth result in monitor task */
	int auth_stat;

	/* 1: downstream is repeater, 0: downstream is receiver */
	int hdcp_bcaps_repeater;
	/* downstream device hdcp2.2 capability */
	bool dw_hdcp22_cap;
	/* hdcp status check timer */
	struct task_struct *task_hdcp;

	/* indicate hdmitx output ready, sw/hw mode setting done */
	bool ready;
	/* if hdmitx is in suspend state. */
	bool suspend_flag;
	/* 1: connect; 0: disconnect */
	unsigned char hpd_state;

	bool efuse_dis_hdcp_tx22;	/* hdcptx22 */
	bool efuse_dis_hdcp_tx14;	/* s1a hdcptx14 */

	u32 chip_type;
	/* policy related */
	/* HWC to enable hdcp flow 1: for SNPS chip, 0: for hdmitx21 chip */
	bool hdcp_user;
	/* hdcp control level, 0: android, 1:drm driver, 2: linux app */
	u32 hdcp_ctl_lvl;
	/* not send hdcp fail uevent during filter period when hdcp off.
	 * only for special hdmitx21 project. if need to enable this feature,
	 * need to set need_filter_hdcp_off = 1 and configure
	 * the filter period by set filter_hdcp_off_period(second)
	 */
	bool need_filter_hdcp_off;
	u32 filter_hdcp_off_period;
	/*
	 * hdcp fail event method 2: don't stop-restart hdcp auth
	 * only for special project.
	 * when start play game movie, it will switch from
	 * DV STD to DV LL, hdcp will stop and restart after
	 * mode setting done.
	 * now provide an option: when DV STD <-> DV LL
	 * switch caused by game movie, systemcontrol write 1
	 * to not_restart_hdcp node before do mode switch, it
	 * means that this colorspace(mode) switch will only
	 * switch mode, but won't stop->restart hdcp action to
	 * prevent hdcp fail uevent sent to app.
	 * note:
	 * 1.not sure if it will always work on different TV.
	 * 2.after mode switch done, not_restart_hdcp will be self cleared
	 */
	bool not_restart_hdcp;
	/* linux/drm fallback */
	int hdcp_auth_result;
	/* HDCP 2.2 failure limit: 40 times (40*200ms=8s) */
	int hdcp_fail_cnt;
	/* Record the status of HDCP executing the fallback strategy */
	enum hdcp_fallback_status hdcp_mode_fallback_state;
	enum hdcp_state hdcp_state_mode;
	/* hdcp result callback for drm */
	struct connector_hdcp_cb tx_hdcp_cb;
	u32 hdcp_debug_delay;
	/* hdcp1.4 key only need to be loaded once when bootup/resume,
	 * set this flag true after hdcp1.4 key loaded
	 */
	bool hdcp14_key_loaded;

	/* content stream management hash fail retry times */
	u32 smng_times;
	/* diff hw20/hw21, for sysfs operation */
	void (*set_hdcp_mode)(struct hdmitx_common *tx_comm);
	int (*get_hdcp_ver)(struct hdmitx_common *tx_comm, char *buf, int len);
	int (*get_tx_hdcp_cap)(struct hdmitx_common *tx_comm);

	/* diff hw20/hw21, for linux/drm control */
	void (*drm_hdcp_init)(struct hdmitx_common *tx_comm);
	void (*drm_hdcp_exit)(struct hdmitx_common *tx_comm);
	void (*drm_hdcp_enable)(struct hdmitx_common *tx_comm, int hdcp_type);
	void (*drm_hdcp_disable)(struct hdmitx_common *tx_comm);
	void (*drm_hdcp_disconnect)(struct hdmitx_common *tx_comm);

	void *bind_tx_comm;		/* point to struct hdmitx_common or dptx_common */
	void *bind_hw_comm;		/* point to struct hdmitx_hw_common or dptx_hw_common */
	void *event_mgr;		/* point to struct hdmitx_event_mgr or dptx_event_mgr */
	void (*video_mute_op)(void *tx_hw, u32 flag, unsigned int path);
	void (*audio_mute_op)(void *tx_comm, u32 flag, unsigned int path);
	int (*avmute_op)(void *tx_comm, int mute_flag, int mute_path_hint);
	int (*send_event)(void *event_mgr, unsigned long state, void *arg);
	int (*validate_hdcp14_key)(void *tx_comm);
	int (*tmds_enable)(void *tx_comm);
	int (*tmds_disable)(void *tx_comm);
	bool (*ddcm_read)(struct hdmitx_hw_common *hw_comm, u8 seg_index, u8 slave_addr,
		u8 reg_addr, u8 *p_buf, u16 len, u8 read_cmd);
	bool (*ddcm_write)(struct hdmitx_hw_common *hw_comm, u8 seg_index, u8 slave_addr,
			   u8 reg_addr, u8 data);
	/* provided to external api */
	struct hdcptx_api *hdcptx_api;
	enum hdcptx_start_type_t hdcptx_start_type;
};

#endif
