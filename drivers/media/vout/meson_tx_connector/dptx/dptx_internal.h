/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_INTERNAL_H
#define __DPTX_INTERNAL_H

struct meson_tx_state;
struct tx_timing;

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
#include <linux/amlogic/pm.h>
int dptx_early_suspend(void *h);
int dptx_late_resume(void *h);
#endif

int dptx_hpd_plugout(struct meson_tx_dev *tx_dev);
int dptx_hpd_plugin(struct meson_tx_dev *tx_dev);
void dptx_remove_sysfs(struct meson_tx_dev *tx_dev);
int dptx_create_sysfs(struct meson_tx_dev *tx_dev);
bool dptx_validate_timing_with_basic_cs(struct meson_tx_dev *tx_base, struct tx_timing *timing);
int dptx_validate_tx_state_fmt_para(struct meson_tx_dev *tx_base,
	struct meson_tx_state *base_state);
int dptx_update_vic_with_edid(struct meson_tx_dev *tx_base,
	struct meson_tx_format_para *para);
int dptx_build_hw_format_para(struct meson_tx_dev *tx_base,
	struct meson_tx_format_para *para);
int dptx_calc_hw_fmt_para(struct meson_tx_dev *tx_base, struct meson_tx_format_para *sw_para,
	struct dptx_hw_fmt_para *hw_para);
enum hdmi_vic dptx_get_prefer_vic(struct meson_tx_dev *tx_base, enum hdmi_vic vic);

struct vinfo_s *dptx_get_current_vinfo(void *data);
void dptx_update_vinfo(struct dptx_common *tx_comm);
void dptx_reset_vinfo(struct vinfo_s *tx_vinfo);
void dptx_vout_init(struct dptx_common *tx_comm);
void dptx_vout_uninit(struct dptx_common *tx_comm);
struct dptx_common *dptx_get_edptx_inst(u8 idx);
int dptx_common_init(struct dptx_common *tx_comm, struct dptx_hw_common *hw_comm);
int dptx_common_uninit(struct dptx_common *tx_comm);
int edptx_set_phy_mode(struct dptx_common *tx_comm, u8 link_rate, u8 lane_count);
void dptx_resume_init(struct dptx_common *tx_comm);
int dptx_set_sink_power_status(struct dptx_common *tx_comm, bool power_on);
void dptx_resume_plug_handle(struct meson_tx_dev *tx_dev);
int edptx_set_vpu_if(struct dptx_hw_common *hw_comm, u8 hdmi_if_idx, u8 venc_idx);

#endif
