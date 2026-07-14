/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_HELPER_H__
#define __MESON_TX_HELPER_H__

#include <linux/hdmi.h>
#include <linux/amlogic/media/vout/vinfo.h>
#include <drm/amlogic/meson_connector_dev.h>

struct tx_timing;
struct meson_connector;

struct tx_color_attr {
	enum hdmi_colorspace colorformat;
	int bitdepth;
};

enum hdmi_color_depth bitdepth_to_colordepth(int bitdepth);
int colordepth_to_bitdepth(enum hdmi_color_depth color_depth);
void meson_connector_fill_mode_timing(struct drm_display_mode *mode,
				const struct tx_timing *timing, bool edid_vic);
void meson_drm_mode_build_tx_timing(struct drm_display_mode *mode, struct tx_timing *timing);
unsigned int meson_tx_cea_mode_alternate_clock(const struct drm_display_mode *cea_mode);
void meson_tx_add_alter_mode(struct drm_connector *connector,
			     struct drm_display_mode *mode);
bool meson_tx_is_alter_mode(struct drm_display_mode *mode);
int meson_tx_mode_testattr_ioctl(struct drm_device *dev,
			void *data, struct drm_file *file_priv);
void meson_drm_connector_event_init(struct meson_connector *mesonconn);
void meson_drm_kms_helper_hotplug_event(struct drm_connector *connector,
					int hpd_state);
void meson_drm_kms_helper_hdcp_event(struct drm_connector *connector,
				     int type, int result);
int meson_dptx_dev_bind(struct drm_device *dr,
			int type, struct meson_connector_dev *intf);
int meson_dptx_dev_unbind(struct drm_device *drm,
			  int type, struct meson_connector_dev *intf);

int meson_edp_dev_bind(struct drm_device *drm,
		       int type, struct meson_connector_dev *intf);
int meson_edp_dev_unbind(struct drm_device *drm,
			 int type, struct meson_connector_dev *intf);

int meson_dptx_dev_bind(struct drm_device *drm,
			int type, struct meson_connector_dev *intf);
int meson_dptx_dev_unbind(struct drm_device *drm,
			  int type, struct meson_connector_dev *intf);

int meson_edp_dev_bind(struct drm_device *drm,
		       int type, struct meson_connector_dev *intf);
int meson_edp_dev_unbind(struct drm_device *drm,
			 int type, struct meson_connector_dev *intf);

#if IS_ENABLED(CONFIG_AMLOGIC_DRM_DP) || IS_ENABLED(CONFIG_AMLOGIC_DRM_EDP) || \
	!IS_ENABLED(CONFIG_AMLOGIC_DRM_CUT_HDMI_MODERN)
bool meson_drm_tx_early_suspend(struct drm_connector *connector,
				struct meson_connector *meson_conn);
bool meson_drm_tx_late_resume(struct drm_connector *connector,
				struct meson_connector *meson_conn);
#else
static inline bool meson_drm_tx_early_suspend(struct drm_connector *connector,
					struct meson_connector *meson_conn)
{
	return false;
}

static inline bool meson_drm_tx_late_resume(struct drm_connector *connector,
				      struct meson_connector *meson_conn)
{
	return false;
}
#endif

#endif
