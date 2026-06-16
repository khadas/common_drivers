// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <drm/drm_modes.h>
#include <drm/drm_print.h>

#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_mode.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_dev.h>
#include "meson_drv.h"
#include "meson_tx_helper.h"

enum hdmi_color_depth bitdepth_to_colordepth(int bitdepth)
{
	enum hdmi_color_depth color_depth;

	switch (bitdepth) {
	case 6:
		color_depth = COLORDEPTH_18B;
		break;
	case 8:
		color_depth = COLORDEPTH_24B;
		break;
	case 10:
		color_depth = COLORDEPTH_30B;
		break;
	case 12:
		color_depth = COLORDEPTH_36B;
		break;
	case 16:
		color_depth = COLORDEPTH_48B;
		break;
	default:
		color_depth = COLORDEPTH_24B;
		break;
	}

	return color_depth;
}

int colordepth_to_bitdepth(enum hdmi_color_depth color_depth)
{
	int bitdepth;

	switch (color_depth) {
	case COLORDEPTH_18B:
		bitdepth = 6;
		break;
	case COLORDEPTH_24B:
		bitdepth = 8;
		break;
	case COLORDEPTH_30B:
		bitdepth = 10;
		break;
	case COLORDEPTH_36B:
		bitdepth = 12;
		break;
	case COLORDEPTH_48B:
		bitdepth = 16;
		break;
	default:
		bitdepth = 8;
		break;
	}

	return bitdepth;
}

void meson_connector_fill_mode_timing(struct drm_display_mode *mode,
				const struct tx_timing *timing, bool edid_vic)
{
	char *strp;

	DRM_DEBUG("%d %d %d %d %d %d %d %d\n",
		timing->h_active, timing->h_front, timing->h_sync, timing->h_total,
		timing->v_active, timing->v_front, timing->v_sync, timing->v_total);
	mode->type = DRM_MODE_TYPE_DRIVER;
	mode->clock = timing->pixel_freq;

	mode->hdisplay = timing->h_active;
	mode->hsync_start = timing->h_active + timing->h_front;
	mode->hsync_end = timing->h_active + timing->h_front + timing->h_sync;

	mode->htotal = timing->h_total;
	/* for 480i/576i, horizontal timing is repeated */
	if (timing->pixel_repetition_factor) {
		mode->flags |= DRM_MODE_FLAG_DBLSCAN;
		mode->hdisplay >>= 1;
		mode->hsync_start >>= 1;
		mode->hsync_end >>= 1;
		mode->htotal >>= 1;
		mode->clock >>= 1;
	}

	/*use hskew to distinguish whether it's qms mode or edid mode*/
	if (edid_vic)
		mode->hskew = 1;
	else
		mode->hskew = 0;

	mode->flags |= timing->h_pol ?
		DRM_MODE_FLAG_PHSYNC : DRM_MODE_FLAG_NHSYNC;
	mode->vdisplay = timing->v_active;
	mode->vsync_start = timing->v_active + timing->v_front;
	mode->vsync_end = timing->v_active + timing->v_front + timing->v_sync;
	mode->vtotal = timing->v_total;
	mode->vscan = 0;
	mode->flags |= timing->v_pol ?
		DRM_MODE_FLAG_PVSYNC : DRM_MODE_FLAG_NVSYNC;

	if (!timing->pi_mode)
		mode->flags |= DRM_MODE_FLAG_INTERLACE;

	if (timing->sname) {
		memcpy(mode->name, timing->sname,
				(strlen(timing->sname) < DRM_DISPLAY_MODE_LEN) ?
				strlen(timing->sname) : DRM_DISPLAY_MODE_LEN);
	} else if (timing->name) {
		memcpy(mode->name, timing->name,
				(strlen(timing->name) < DRM_DISPLAY_MODE_LEN) ?
				strlen(timing->name) : DRM_DISPLAY_MODE_LEN);
	} else {
		DRM_ERROR("timing has no name\n");
		sprintf(mode->name, "%ux%up%d", timing->h_active, timing->v_active,
			drm_mode_vrefresh(mode));
	}

	mode->name[DRM_DISPLAY_MODE_LEN - 1] = '\0';
	/* remove _4x3 suffix, in case misunderstand */
	strp = strstr(mode->name, "_4x3");
	if (strp)
		*strp = '\0';
}

void meson_drm_mode_build_tx_timing(struct drm_display_mode *mode,
				struct tx_timing *timing)
{
	if (!mode || !timing)
		return;

	timing->pixel_freq = mode->clock;

	timing->h_active = mode->hdisplay;
	timing->h_blank = mode->htotal - mode->hdisplay;
	timing->h_sync = mode->hsync_end - mode->hsync_start;
	timing->h_front = mode->hsync_start - timing->h_active;
	timing->h_total = mode->htotal;
	timing->v_active = mode->vdisplay;
	timing->v_blank = mode->vtotal - mode->vdisplay;
	timing->v_sync = mode->vsync_end - mode->vsync_start;
	timing->v_front = mode->vsync_start - timing->v_active;
	timing->v_total = mode->vtotal;

	timing->pi_mode = mode->flags & DRM_MODE_FLAG_INTERLACE ? 0 : 1;
	timing->h_pol = mode->flags & DRM_MODE_FLAG_PHSYNC ? 1 : 0;
	timing->v_pol = mode->flags & DRM_MODE_FLAG_PVSYNC ? 1 : 0;
	/* for 480i/576i, horizontal timing is repeated */
	if (mode->flags & DRM_MODE_FLAG_DBLSCAN) {
		timing->pixel_repetition_factor = 1;
		timing->h_active <<= 1;
		timing->h_total <<= 1;
		timing->h_blank <<= 1;
		timing->h_sync <<= 1;
		timing->h_front <<= 1;
		timing->pixel_freq <<= 1;
	}

	DRM_DEBUG("%d %d %d %d %d %d %d %d\n",
		timing->h_active, timing->h_front, timing->h_sync, timing->h_total,
		timing->v_active, timing->v_front, timing->v_sync, timing->v_total);
}

int meson_tx_mode_testattr_ioctl(struct drm_device *dev,
			void *data, struct drm_file *file_priv)
{
	struct drm_connector *connector;
	struct meson_tx_state *new_state;
	enum hdmi_colorspace cs;
	enum hdmi_color_depth cd;
	enum hdmi_quantization_range cr;
	struct drm_mode_test_attr *f = data;
	struct drm_display_mode *mode;
	struct drm_display_mode *found_mode = NULL;
	struct tx_timing *timing = NULL;
	struct drm_mode_object *mo;
	struct meson_tx_dev *base = NULL;
	struct meson_connector *mesonconn;
	int ret = 0;

	mo = drm_mode_object_find(dev, file_priv, f->conn_id, DRM_MODE_OBJECT_CONNECTOR);
	if (!mo)
		return -EINVAL;

	connector = obj_to_connector(mo);
	mesonconn = connector_to_meson_connector(connector);
	base = (struct meson_tx_dev *)(mesonconn->data);

	meson_tx_parse_color_attr(f->attr, &cs, &cd, &cr);

	new_state = kzalloc(sizeof(*new_state), GFP_KERNEL);
	if (!new_state) {
		ret = -ENOMEM;
		goto out_free_new_state;
	}

	timing = kzalloc(sizeof(*timing), GFP_KERNEL);
	if (!timing) {
		ret = -ENOMEM;
		goto out_free_timing;
	}

	list_for_each_entry(mode, &connector->modes, head) {
		if (strstr(f->modename, mode->name)) {
			found_mode = mode;
			break;
		}
	}

	new_state->sequence_id = meson_tx_get_hpd_hw_sequence_id(base);

	meson_drm_mode_build_tx_timing(found_mode, timing);
	meson_tx_format_para_init(base, timing, 0, cs, cd, 0, &new_state->para);

	if (!meson_tx_validate_mode(base, new_state))
		f->valid = 1;
	else
		f->valid = 0;

	DRM_DEBUG("mode: %s, attr: %s, %d\n", f->modename, f->attr, f->valid);

out_free_timing:
	kfree(timing);
out_free_new_state:
	kfree(new_state);

	drm_mode_object_put(mo);

	return ret;
}

void meson_drm_connector_event_init(struct meson_connector *mesonconn)
{
	int i;

	if (!mesonconn)
		return;

	spin_lock_init(&mesonconn->event_lock);
	for (i = 0; i < MESON_DRM_CONNECTOR_EVENT_MAX; i++)
		mesonconn->event_state[i] = MESON_DRM_CONNECTOR_EVENT_INVALID_STATE;
}

static bool meson_drm_connector_event_is_duplicated
	(struct drm_connector *connector, enum meson_drm_connector_event_type type,
	 int state)
{
	struct meson_connector *mesonconn = connector_to_meson_connector(connector);
	unsigned long flags;
	bool state_is_duplicated;

	if (type >= MESON_DRM_CONNECTOR_EVENT_MAX)
		return false;

	spin_lock_irqsave(&mesonconn->event_lock, flags);
	state_is_duplicated = mesonconn->event_state[type] == state;
	if (!state_is_duplicated)
		mesonconn->event_state[type] = state;
	spin_unlock_irqrestore(&mesonconn->event_lock, flags);

	return state_is_duplicated;
}

static int meson_drm_connector_hdcp_event_state(int type, int result)
{
	return (type << 16) | (result & 0xffff);
}

static const char *meson_drm_connector_hdcp_event_name(struct drm_connector *connector)
{
	struct meson_connector *mesonconn = connector_to_meson_connector(connector);
	int connector_type = mesonconn->connector_type;

	if (connector_type > DRM_MODE_MESON_CONNECTOR_HDMI_START &&
	    connector_type < DRM_MODE_MESON_CONNECTOR_HDMI_END)
		return "hdmitx";

	if (connector_type > DRM_MODE_CONNECTOR_MESON_TX_DP_START &&
	    connector_type < DRM_MODE_CONNECTOR_MESON_TX_DP_END)
		return "dptx";

	return "tx";
}

void meson_drm_kms_helper_hotplug_event(struct drm_connector *connector,
					int hpd_state)
{
	char event_string[64];
	char *envp[2];
	struct drm_device *dev = connector->dev;

	if (meson_drm_connector_event_is_duplicated(connector,
						    MESON_DRM_CONNECTOR_HPD_EVENT,
						    hpd_state)) {
		DRM_DEBUG("filter duplicated hotplug event for %s, hpd=%d\n",
			  connector->name, hpd_state);
		return;
	}

	memset(envp, 0, sizeof(envp));
	envp[0] = event_string;
	envp[1] = NULL;
	snprintf(event_string, sizeof(event_string),
				"HOTPLUG,CONNECTOR=%s,CONNECTOR_ID=%d,CONNECTOR_TYPE=%d",
				connector->name,
				connector->base.id,
				connector->connector_type);

	DRM_INFO("hotplug event for %s (id=%d, type=%d) (event=%s)\n",
				  connector->name,
				  connector->base.id,
				  connector->connector_type,
				  event_string);

	kobject_uevent_env(&dev->primary->kdev->kobj, KOBJ_CHANGE, envp);

	drm_client_dev_hotplug(dev);
}

void meson_drm_kms_helper_hdcp_event(struct drm_connector *connector,
				     int type, int result)
{
	char event_string[64];
	char *envp[2];
	struct drm_device *dev = connector->dev;
	const char *name = meson_drm_connector_hdcp_event_name(connector);
	int state = meson_drm_connector_hdcp_event_state(type, result);

	if (meson_drm_connector_event_is_duplicated(connector,
						    MESON_DRM_CONNECTOR_HDCP_EVENT,
						    state)) {
		DRM_DEBUG("filter duplicated %s hdcp event, mode=%d,result=%d\n",
			  name, type, result);
		return;
	}

	memset(envp, 0, sizeof(envp));
	envp[0] = event_string;
	envp[1] = NULL;
	snprintf(event_string, sizeof(event_string),
		 "%s hdcp uevent, connector_id=%d,mode=%d,result=%d",
		 name, connector->base.id, type, result);

	DRM_DEBUG("%s hdcp uevent, id=%d,mode=%d,result=%d\n",
		  name, connector->base.id, type, result);

	if (dev->primary && dev->primary->kdev)
		kobject_uevent_env(&dev->primary->kdev->kobj, KOBJ_CHANGE, envp);
}
