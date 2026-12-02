// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/kobject.h>
#include <linux/slab.h>

#include <drm/drm_connector.h>
#include <drm/drm_edid.h>
#include <drm/drm_modes.h>
#include <drm/drm_print.h>
#include <drm/drm_probe_helper.h>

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
	timing->h_back = mode->htotal - mode->hsync_end;
	timing->h_total = mode->htotal;
	timing->v_active = mode->vdisplay;
	timing->v_blank = mode->vtotal - mode->vdisplay;
	timing->v_sync = mode->vsync_end - mode->vsync_start;
	timing->v_front = mode->vsync_start - timing->v_active;
	timing->v_back = mode->vtotal - mode->vsync_end;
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
		timing->h_back <<= 1;
		timing->pixel_freq <<= 1;
	}

	DRM_DEBUG("%d %d %d %d %d %d %d %d\n",
		timing->h_active, timing->h_front, timing->h_sync, timing->h_total,
		timing->v_active, timing->v_front, timing->v_sync, timing->v_total);
}

/* Calculate the alternate clock for CEA modes, such as 60Hz and 59.94Hz. */
unsigned int meson_tx_cea_mode_alternate_clock(const struct drm_display_mode *cea_mode)
{
	unsigned int clock;

	if (!cea_mode)
		return 0;

	clock = cea_mode->clock;
	if (drm_mode_vrefresh(cea_mode) % 6 != 0)
		return clock;

	/*
	 * edid_cea_modes contains the 59.94Hz
	 * variant for 240 and 480 line modes,
	 * and the 60Hz variant otherwise.
	 */
	clock = DIV_ROUND_CLOSEST_ULL((u64)clock * 1000, 1001);

	return clock;
}

void meson_tx_add_alter_mode(struct drm_connector *connector,
			     struct drm_display_mode *mode)
{
	struct drm_display_mode *newmode;
	struct drm_device *dev;
	unsigned int clock2;
	int vrefresh;

	if (!connector || !mode)
		return;

	if (!drm_match_cea_mode(mode))
		return;

	clock2 = meson_tx_cea_mode_alternate_clock(mode);
	if (mode->clock == clock2)
		return;

	/*
	 * drm_connector_init() binds connector->dev. Only successfully initialized
	 * connectors reach this driver callback, and DRM keeps that device
	 * association until connector cleanup.
	 */
	/* coverity[null_field:SUPPRESS] */
	dev = connector->dev;
	newmode = drm_mode_duplicate(dev, mode);
	if (!newmode)
		return;

	newmode->clock = clock2;
	vrefresh = drm_mode_vrefresh(newmode);
	if (vrefresh < 1) {
		drm_mode_destroy(dev, newmode);
		return;
	}

	if (mode->vdisplay == 2160 && mode->hdisplay == 4096) {
		snprintf(newmode->name, DRM_DISPLAY_MODE_LEN, "smpte%dhz",
			 vrefresh - 1);
	} else {
		char *resolution_end = strrchr(newmode->name, 'p') ?:
			strrchr(newmode->name, 'i');

		if (resolution_end) {
			size_t remaining = DRM_DISPLAY_MODE_LEN -
				(resolution_end - newmode->name) - 1;

			snprintf(resolution_end + 1, remaining, "%dhz",
				 vrefresh - 1);
		}
	}

	drm_mode_probed_add(connector, newmode);
}

bool meson_tx_is_alter_mode(struct drm_display_mode *mode)
{
	const struct tx_timing *timing;
	struct drm_display_mode vic_mode = {0};
	u8 vic;

	if (!mode)
		return false;

	mode->hskew = 0;
	vic = drm_match_cea_mode(mode);
	if (!vic) {
		DRM_DEBUG_KMS("Invalid Modeline " DRM_MODE_FMT "\n", DRM_MODE_ARG(mode));
		return false;
	}

	timing = meson_tx_mode_vic_to_timing(vic);
	if (!timing) {
		DRM_ERROR("Get timing by vic [%d] failed.\n", vic);
		return false;
	}

	meson_connector_fill_mode_timing(&vic_mode, timing, false);
	DRM_DEBUG_KMS("vic-%d, name-%s, %s\n", vic, mode->name, vic_mode.name);

	if (drm_mode_vrefresh(mode) % 6 == 0 &&
	    meson_tx_cea_mode_alternate_clock(&vic_mode) == mode->clock) {
		strncpy(mode->name, vic_mode.name, DRM_DISPLAY_MODE_LEN);
		DRM_DEBUG_KMS("match alternate clock, vic-%d, name-%s\n",
			      vic, mode->name);
		return true;
	}

	return false;
}

int meson_tx_mode_testattr_ioctl(struct drm_device *dev,
			void *data, struct drm_file *file_priv)
{
	struct drm_connector *connector;
	struct meson_tx_state *new_state;
	enum hdmi_colorspace cs = 0;
	enum hdmi_color_depth cd = 0;
	enum hdmi_quantization_range cr = 0;
	struct drm_mode_test_attr *f = data;
	struct drm_display_mode *mode;
	struct drm_display_mode *found_mode = NULL;
	struct tx_timing *timing = NULL;
	struct drm_mode_object *mo;
	struct meson_tx_dev *base = NULL;
	struct meson_connector *mesonconn;
	int ret = 0;

	if (!memchr(f->modename, '\0', sizeof(f->modename)) ||
	    !memchr(f->attr, '\0', sizeof(f->attr)))
		return -EINVAL;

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

	new_state->sequence_id = meson_tx_get_hpd_hw_sequence_id(base);
	mutex_lock(&dev->mode_config.mutex);
	list_for_each_entry(mode, &connector->modes, head) {
		if (!strcmp(f->modename, mode->name)) {
			found_mode = mode;
			break;
		}
		/* Decorated vendor names can contain several shorter mode names. */
		if (strstr(f->modename, mode->name) &&
		    (!found_mode || strlen(mode->name) > strlen(found_mode->name)))
			found_mode = mode;
	}

	meson_drm_mode_build_tx_timing(found_mode, timing);
	mutex_unlock(&dev->mode_config.mutex);
	f->valid = timing->h_total &&
		   !meson_tx_format_para_init(base, timing, 0, cs, cd, 0, &new_state->para) &&
		   !meson_tx_validate_mode(base, new_state);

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

	/*
	 * The upstream spin_lock_init() macro intentionally discards the
	 * spinlock_check() result: it checks the pointer type at compile time. The
	 * macro still initializes the lock and its debug metadata.
	 */
	/* coverity[side_effect_free] */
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
	struct kobj_uevent_env *env;
	struct drm_device *dev = connector->dev;
	int ret = 0;

	if (!dev || !dev->primary || !dev->primary->kdev)
		return;

	if (meson_drm_connector_event_is_duplicated(connector,
						    MESON_DRM_CONNECTOR_HPD_EVENT,
						    hpd_state)) {
		DRM_DEBUG("filter duplicated hotplug event for %s, hpd=%d\n",
			  connector->name, hpd_state);
		return;
	}

	env = kzalloc(sizeof(*env), GFP_KERNEL);
	if (!env) {
		ret = -ENOMEM;
		goto out_notify;
	}

	ret = add_uevent_var(env, "HOTPLUG=1");
	if (ret)
		goto out_free_env;
	ret = add_uevent_var(env, "CONNECTOR=%s", connector->name);
	if (ret)
		goto out_free_env;
	ret = add_uevent_var(env, "CONNECTOR_ID=%u", connector->base.id);
	if (ret)
		goto out_free_env;
	ret = add_uevent_var(env, "CONNECTOR_TYPE=%d", connector->connector_type);
	if (ret)
		goto out_free_env;

	DRM_INFO("hotplug event for %s (id=%u, type=%d)\n",
		 connector->name, connector->base.id, connector->connector_type);

	ret = kobject_uevent_env(&dev->primary->kdev->kobj, KOBJ_CHANGE, env->envp);

out_free_env:
	kfree(env);
out_notify:
	if (ret)
		DRM_ERROR("failed to send hotplug event for %s: %d\n",
			  connector->name, ret);
	drm_client_dev_hotplug(dev);
}

void meson_drm_kms_helper_hdcp_event(struct drm_connector *connector,
				     int type, int result)
{
	char event_string[64];
	char *envp[2];
	struct drm_device *dev;
	const char *name;
	int state;

	if (!connector || !connector->dev)
		return;

	dev = connector->dev;
	name = meson_drm_connector_hdcp_event_name(connector);
	state = meson_drm_connector_hdcp_event_state(type, result);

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

static bool meson_is_modern_tx_connector(struct drm_connector *connector)
{
	if (!connector)
		return false;

	switch (connector->connector_type) {
#if IS_ENABLED(CONFIG_AMLOGIC_HDMITX_MODERN) || IS_ENABLED(CONFIG_AMLOGIC_HDMITX21_MODERN)
	case DRM_MODE_CONNECTOR_HDMIA:
	case DRM_MODE_CONNECTOR_HDMIB:
		return true;
#endif

#if IS_ENABLED(CONFIG_AMLOGIC_DRM_DP) || IS_ENABLED(CONFIG_AMLOGIC_DRM_EDP)
	case DRM_MODE_CONNECTOR_DisplayPort:
	case DRM_MODE_CONNECTOR_eDP:
		return true;
#endif

	default:
		return false;
	}
}

/**
 * meson_drm_tx_early_suspend - Dispatch early suspend to a modern TX connector
 * @connector: DRM connector to process
 * @meson_conn: Meson connector holding the TX device
 *
 * Return: true if the TX callback was invoked, regardless of its result;
 * false if no TX callback was invoked and the caller may use vout instead.
 */
bool meson_drm_tx_early_suspend(struct drm_connector *connector,
				struct meson_connector *meson_conn)
{
	if (!connector || !meson_conn)
		return false;

	if (!meson_is_modern_tx_connector(connector))
		return false;

	return meson_tx_early_suspend(meson_conn->data);
}

/**
 * meson_drm_tx_late_resume - Dispatch late resume to a modern TX connector
 * @connector: DRM connector to process
 * @meson_conn: Meson connector holding the TX device
 *
 * Return: true if the TX callback was invoked, regardless of its result;
 * false if no TX callback was invoked and the caller may use vout instead.
 */
bool meson_drm_tx_late_resume(struct drm_connector *connector,
				struct meson_connector *meson_conn)
{
	if (!connector || !meson_conn)
		return false;

	if (!meson_is_modern_tx_connector(connector))
		return false;

	return meson_tx_late_resume(meson_conn->data);
}
