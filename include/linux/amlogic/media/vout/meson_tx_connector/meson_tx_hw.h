/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_HW_H
#define __MESON_TX_HW_H

#include <linux/types.h>
#include <linux/amlogic/media/vout/meson_tx_connector/phy/meson_tx_phy_core.h>
#include <linux/amlogic/media/vout/meson_tx_connector/clk/meson_tx_clk.h>

struct tx_timing;
struct meson_tx_dev;

struct reg_map {
	u32 phy_addr;
	u32 size;
	void __iomem *p;
};

struct tx_task_manager;

struct meson_hw_event_ops {
	int (*queue_event)(struct tx_task_manager *mgr, u32 type, u32 delay);
	int (*cancel_event)(struct tx_task_manager *mgr, u32 type, bool sync);
	struct tx_task_manager *data;
};

struct meson_tx_hw {
	int type;
	int (*init_tx_hw)(struct meson_tx_dev *tx_base, struct meson_tx_hw *tx_hw);
	int (*uninit_tx_hw)(struct meson_tx_dev *tx_base, struct meson_tx_hw *tx_hw);
	int (*hw_cntl)(struct meson_tx_hw *tx_hw, u32 cmd,
		void *input_argv, void *output_struct);

	struct meson_tx_log *tx_log;
	struct meson_tx_phy *tx_phy;
	/* tx phy configuration */
	struct meson_tx_phy_cfg_opts tx_phy_conf;
	struct meson_tx_clk *tx_clk;

	/* for HW queue event */
	struct meson_hw_event_ops *event_ops;

	/* for HW iomem access */
	struct reg_map *regs_region;

	/* for manual lane remap */
	s32 lane_remap;

	bool pxp_mode;
};

/* hdcp cmd for bl31, TODO: move to common path for hdmitx_connector/meson_tx_connector*/
#define DPTX_HDCP_IOOPR		0x820000ac
enum hdcptx_oprcmd {
	HDCP_DEFAULT,
	HDCP14_KEY_READY,
	/* only used by HDMITX to do 1.4 key CRC, DPTX do nothing */
	HDCP14_LOADKEY,
	HDCP14_RESULT,
	HDCP22_KEY_READY,
	/* not used */
	HDCP22_LOADKEY,
	HDCP22_RESULT,
	HDCP22_SET_TOPO,
	HDCP22_GET_TOPO,
	CONF_ENC_IDX, /* 0: get idx; 1: set idx */
	HDMITX_GET_RTERM, /* get the rterm value */
	CHECK_SPEC_EDID,

	/* below OPR only for DPTX */
	/* DPTX/HDMITX load key to OTP mem */
	HDCP14_LOADKEY_PRE,
	/* DPTX hdcp22 secure reg access */
	HDCP22_REG_READ,
	HDCP22_REG_WRITE,
};
bool soc_resolution_limited(const struct tx_timing *timing, u32 res_v);
bool soc_fresh_rate_limited(const struct tx_timing *timing, u32 vsync);

#endif
