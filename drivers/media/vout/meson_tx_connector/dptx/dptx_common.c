// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/vmalloc.h>
#include <linux/delay.h>

#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_hw_opcode.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_audio.h>
#include <linux/delay.h>
#include <linux/amlogic/cpu_version.h>

#include "dptx_infoframe.h"
#include "meson_tx_internal.h"
#include "meson_tx_event_mgr.h"
#include "dptx_log.h"
#include "dptx_internal.h"
#include "dptx_aux_helper.h"
#include "dptx_link.h"
#include "dpcd_reg.h"
#include "meson_tx_task_mgr.h"
#include "dptx_timer.h"
#include "dptx_gtc.h"
#include "dptx_hw_opcode.h"
#include "dptx_hdr.h"

static struct vout_device_s dptx_vdev = {
	.enable_tx_packet = dptx_enable_tx_packet,
	.disable_tx_packet = dptx_disable_tx_packet,
};

/* parse DPCD cap per DP1.4 spec chapter2.9.32 */
static void dptx_cap_parse(u8 *dpcd_buf, struct dpcd_cap *tx_dpcd_cap)
{
	if (!dpcd_buf || !tx_dpcd_cap) {
		DPTX_INFO("dptx cap parse: buf NULL\n");
		return;
	}

	tx_dpcd_cap->dpcd_ver = (dpcd_buf[0] >> 0x4);
	tx_dpcd_cap->max_link_rate = dpcd_buf[1];
	tx_dpcd_cap->max_lane_count = dpcd_buf[2] & 0x1F;
}

static void dptx_read_edid_data_with_retry(struct dptx_aux *tx_aux, u8 *edid_buf, int len,
		int connector_type)
{
	int i;
	int ret = 0;

	for (i = 0; i < EDID_READ_MAX_RETRY; i++) {
		ret = dptx_aux_read_edid_data(tx_aux, edid_buf, len);
		if (ret < 0)
			DPTX_INFO("read edid failed\n");
		else
			break;
	}
	if (ret >= 0)
		meson_tx_edid_raw_data_print(edid_buf, connector_type);
}

static void dptx_set_hpd_over(struct meson_tx_dev *tx_dev, bool plug)
{
	u8 hpd_over = 0;

	if (!tx_dev || !tx_dev->tx_hw_base)
		return;
	/* bit[1] hpd_over enable, bit[0] write 0/1 value to hpd */
	hpd_over = BIT(1) | (plug ? BIT(0) : 0);
	/* set hpd_over for bl31/bl32 get hpd status */
	if (dptx_hw_cntl(tx_dev->tx_hw_base, DP_HPD_OVER, &hpd_over, NULL))
		DPTX_ERROR("set hpd_over failed\n");
}

static void dptx_plugin_linktrain(struct meson_tx_dev *tx_dev)
{
	struct dptx_common *tx_comm;
	struct meson_tx_hw *tx_hw_base;
	struct meson_tx_phy_cfg_opts *phy_conf;
	struct dptx_hw_fmt_para *hw_para;
	u8 lr;
	u8 lc;
	struct dptx_cap *tx_cap;
	enum dp_lane_count_e tx_max_lc;
	enum dp_link_rate_e tx_max_lr;
	enum dp_lane_count_e rx_dpcd_max_lc;
	enum dp_link_rate_e rx_dpcd_max_lr;

	if (!tx_dev)
		return;
	tx_comm = to_dptx_common(tx_dev);
	tx_hw_base = tx_comm->base.tx_hw_base;
	if (!tx_hw_base)
		return;
	tx_cap = (struct dptx_cap *)tx_dev->tx_cap;
	if (!tx_cap)
		return;
	tx_max_lc = tx_cap->max_lane_count;
	tx_max_lr = tx_cap->max_link_rate / DP_RATE_ENUM_VALUE_RATIO;
	rx_dpcd_max_lc = tx_dev->dpcd_buf[DP_MAX_LANE_COUNT] & DP_MAX_LANE_COUNT_MASK;
	rx_dpcd_max_lr = tx_dev->dpcd_buf[DP_MAX_LINK_RATE];

	phy_conf = &tx_hw_base->tx_phy_conf;
	hw_para = &tx_dev->sw_fmt_para.tx_hw_para.dptx_hw_para;

	lr = max(min(rx_dpcd_max_lr, tx_max_lr), DPTX_LINK_RATE_1P62GHZ);
	lc = max(min(rx_dpcd_max_lc, tx_max_lc), DPTX_LANE_COUNT_1);
	phy_conf->dp_ops.link_rate = DP_RATE_ENUM_TO_PHYRATE(lr);
	phy_conf->dp_ops.lanes = lc;
	phy_conf->dp_ops.ssc = !!(tx_dev->dpcd_buf[DP_MAX_DOWNSPREAD] & DP_SUP_MAX_DOWNSPREAD);

	hw_para->link_rate = lr;
	hw_para->lane_count = lc;
	if (dptx_link_training(tx_comm) != 0)
		DPTX_ERROR("link training failed during dp test\n");
}

/*
 * Per dp1.4a spec chapter 5.1.4:
 * The Source device shall respond to Hot Plug event/Hot Re-plug
 * event by first reading DPCD Link/Sink Device Status registers
 * at DPCD Addresses 00200h through 00205h or DPCD Addresses
 * 02002h through 0200Fh. If the link is unstable or lost, the
 * Source device then reads the DPCD Receiver Capabilities registers
 * at DPCD Addresses 00000h through 0000Fh to determine
 * the appropriate information needed to train the link.
 * The Source device shall then initiate Link Training.
 */
int dptx_hpd_plugin(struct meson_tx_dev *tx_dev)
{
	struct dptx_common *tx_comm = to_dptx_common(tx_dev);
	int ret = 0;
	u8 dpcd_ver = 0;

	DPTX_INFO("%s %px\n", __func__, tx_dev);

	dptx_set_hpd_over(tx_dev, true);
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_DPCD_REV, &dpcd_ver, 1);
	if (ret < 0)
		DPTX_INFO("read dpcd ver error: 0x%x\n", ret);

	/* no power management operation with older dpcd rev */
	if (!tx_comm->is_edp_core && dpcd_ver > DP_DPCD_REV_12)
		dptx_set_sink_power_status(tx_comm, 1);

	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_SINK_COUNT,
			tx_comm->link_sink_status,
			sizeof(tx_comm->link_sink_status));
	if (ret < 0)
		DPTX_ERROR("read dpcd link/sink status failed:%d\n", ret);

	/* for old DPCD Rev 12 or less, read dpcd caps first 12 bytes */
	ret = dptx_aux_read_dpcd_caps(tx_comm->tx_aux,
		tx_dev->dpcd_buf, dpcd_ver > DP_DPCD_REV_12 ? sizeof(tx_dev->dpcd_buf) : 12);
	if (ret < 0)
		DPTX_INFO("read dpcd cap failed\n");
	else
		dptx_cap_parse(tx_dev->dpcd_buf, &tx_dev->dpcd_cap);

	dptx_plugin_linktrain(tx_dev);

	if (tx_dev->forced_edid) {
		DPTX_INFO("using fixed edid\n");
		return 0;
	}

	dptx_read_edid_data_with_retry(tx_comm->tx_aux, tx_dev->edid_buf,
				sizeof(tx_dev->edid_buf), tx_comm->base.conn_dev.connector_type);

	return 0;
}

/* hpd plugout/plugin are called within lock in meson_tx_dev.c */
int dptx_hpd_plugout(struct meson_tx_dev *tx_dev)
{
	u8 en = 0;
	struct dptx_common *tx_comm = NULL;
	struct meson_tx_hw *tx_hw_base;

	if (!tx_dev)
		return -EINVAL;

	tx_hw_base = tx_dev->tx_hw_base;
	if (!tx_hw_base)
		return -EINVAL;
	DPTX_INFO("%s %px\n", __func__, tx_dev);

	tx_comm = container_of(tx_dev, struct dptx_common, base);
	if (!tx_comm->hw_comm)
		return -EINVAL;

	dptx_set_hpd_over(tx_dev, false);
	/* DP V1.4a chapter5.1.4, disable the Main-Link as a power-saving measure */
	meson_tx_phy_power_off(tx_hw_base->tx_phy);
	memset(&tx_hw_base->tx_phy_conf, 0, sizeof(tx_hw_base->tx_phy_conf));
	/* disable core output
	 * disable the input/output of vc_id channel
	 * TODO: for MST, need disable all channel
	 */
	en = (0x0 << 0) | (tx_dev->sw_fmt_para.vc_id << 4);
	dptx_hw_cntl(tx_hw_base, DP_TRANSMITTER_OUTPUT_EN, &en, NULL);

	/* clear vinfo */
	dptx_reset_vinfo(&tx_comm->base.tx_vinfo);
	tx_comm->hw_comm->dptx_hw_output_ready = false;
	if (tx_comm->hdcptx_comm.hdcptx_api && tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable)
		tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable(tx_comm->hdcptx_priv);
	tx_comm->base.ready = false;
	tx_comm->base.fallback_mode = false;
	/* clear hdr packet */
	meson_tx_hdr_disable(tx_comm->hdr_state);
	return 0;
}

/* dptx core reg is cleared after suspend, need to recover the value before suspend */
void dptx_resume_plug_handle(struct meson_tx_dev *tx_dev)
{
	if (!tx_dev || !tx_dev->tx_hw_base)
		return;
	mutex_lock(&tx_dev->set_mode_mutex);
	dptx_set_hpd_over(tx_dev, tx_dev->hpd_state);
	mutex_unlock(&tx_dev->set_mode_mutex);
}

int dptx_set_sink_power_status(struct dptx_common *tx_comm, bool power_on)
{
	u8 set_power_state = DP_SET_POWER_D3;
	u8 sink_power_status = 0;
	int err;

	if (!tx_comm) {
		DPTX_ERROR("tx_comm is NULL\n");
		return -EINVAL;
	}

	if (power_on)
		set_power_state = DP_SET_POWER_D0;
	err = dptx_aux_write_dpcd(tx_comm->tx_aux, DP_SET_POWER, &set_power_state, 1);
	if (err < 0)
		DPTX_DEBUG_AUX("write set_power error\n");
	usleep_range(1000, 1200);
	err = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_SET_POWER, &sink_power_status, 1);
	if (err < 0)
		DPTX_DEBUG_AUX("read set_power error\n");

	return sink_power_status;
}

/* Remove duplicate timing parameters and update the timing count */
static void dptx_remove_duplicates_timing(struct tx_timing *timing, int *count)
{
	int new_count = 0;
	int i;
	int duplicate = 0;

	if (!timing || !count || *count <= 1)
		return;

	for (i = 0; i < *count; i++) {
		duplicate = 0;
		for (int j = 0; j < new_count; j++) {
			if (meson_tx_mode_compare(&timing[i], &timing[j])) {
				duplicate = 1;
				break;
			}
		}
		if (!duplicate) {
			if (new_count != i)
				timing[new_count] = timing[i];
			new_count++;
		}
	}
	*count = new_count;
}

/*
 * Note: timing list memory need to be freed after DRM get mode list
 */
int dptx_get_mode_list(struct dptx_common *tx_comm, struct tx_timing **timing_list)
{
	struct rx_cap *prxcap = NULL;
	struct display_id_cap *disp_id_cap = NULL;
	int *edid_vics = NULL;
	const struct tx_timing *edid_timing;
	struct tx_timing *display_id_timing = NULL;
	struct tx_timing *vesa_dtd_timing = NULL;
	u32 i = 0;
	int count = 0;
	enum hdmi_vic vic;
	enum hdmi_vic prefer_vic = HDMI_0_UNKNOWN;
	int len = 0;
	int vic_count = 0;
	struct tx_timing *dptx_timings = NULL;

	if (!tx_comm || !timing_list) {
		DPTX_ERROR("%s: invalid param\n", __func__);
		return -EINVAL;
	}

	mutex_lock(&tx_comm->base.valid_mode_mutex);
	disp_id_cap = &tx_comm->base.rxcap.disp_id_cap;
	prxcap = &tx_comm->base.rxcap;

	vic_count = prxcap->video_cap.vic_count + prxcap->vesa_timing_count;
	if (vic_count > 0) {
		edid_vics = vzalloc(vic_count * sizeof(u32));
		if (!edid_vics) {
			DPTX_ERROR("edid_vics alloc fail\n");
			goto out;
		}
	}

	len = disp_id_cap->timing_count + vic_count + prxcap->dtd_vesa_timing_count +
		disp_id_cap->video_cap.vic_count;
	if (len <= 0) {
		DPTX_ERROR("No valid timings found, len is %d\n", len);
		goto out;
	}

	dptx_timings = vzalloc(len * sizeof(struct tx_timing));
	if (!dptx_timings) {
		DPTX_ERROR("dptx_timing alloc fail\n");
		goto out;
	}

	/* step1: only select VIC which is supported in EDID */
	/* copy edid vic list */
	/* edid_vics is only allocated when vic_count > 0, check it before memcpy */
	if (edid_vics && prxcap->video_cap.vic_count > 0)
		memcpy(edid_vics, prxcap->video_cap.vic, sizeof(u32) * prxcap->video_cap.vic_count);
	if (edid_vics && prxcap->vesa_timing_count > 0)
		memcpy(&edid_vics[prxcap->video_cap.vic_count], prxcap->vesa_timing,
			sizeof(u32) * prxcap->vesa_timing_count);

	/* edid_vics is only allocated when vic_count > 0, guard the loop */
	for (i = 0; edid_vics && i < vic_count; i++) {
		vic = edid_vics[i];
		if (vic == HDMI_0_UNKNOWN)
			continue;

		prefer_vic = dptx_get_prefer_vic(&tx_comm->base, vic);
		if (prefer_vic != vic) {
			DPTX_DEBUG_EDID("%s: prefer vic:%d exist, ignore vic:%d\n",
				__func__, prefer_vic, vic);
			continue;
		}
		edid_timing = meson_tx_mode_vic_to_timing(vic);
		if (!edid_timing) {
			DPTX_INFO("%s: vic[%d] not found in edid timing list.\n", __func__, vic);
			continue;
		}
		/* always treat timing supported under pxp */
		if (!tx_comm->base.pxp_mode &&
				!dptx_validate_timing_with_basic_cs(&tx_comm->base,
					(struct tx_timing *)edid_timing))
			continue;
		memcpy(&dptx_timings[count++], edid_timing, sizeof(*edid_timing));
	}

	/* step2: filter supported VESA timings from EDID DTDs */
	for (i = 0; i < prxcap->dtd_vesa_timing_count; i++) {
		vesa_dtd_timing = &prxcap->dtd_vesa_timing[i];
		/* always treat timing supported under pxp */
		if (!tx_comm->base.pxp_mode &&
			!dptx_validate_timing_with_basic_cs(&tx_comm->base, vesa_dtd_timing))
			continue;
		memcpy(&dptx_timings[count++], vesa_dtd_timing,
			 sizeof(*vesa_dtd_timing));
	}

	/* step3: filter supported timings and VICs in Display_ID */
	if (disp_id_cap->timing) {
		for (i = 0; i < disp_id_cap->timing_count; i++) {
			display_id_timing =
				&disp_id_cap->timing[i / BLK_TIMING_CNT][i % BLK_TIMING_CNT];
			/* always treat timing supported under pxp */
			if (!tx_comm->base.pxp_mode &&
				!dptx_validate_timing_with_basic_cs(&tx_comm->base,
					display_id_timing))
				continue;
			memcpy(&dptx_timings[count++], display_id_timing,
					sizeof(*display_id_timing));
		}
	}
	for (i = 0; i < disp_id_cap->video_cap.vic_count; i++) {
		vic = disp_id_cap->video_cap.vic[i];
		if (vic == HDMI_0_UNKNOWN)
			continue;

		prefer_vic = dptx_get_prefer_vic(&tx_comm->base, vic);
		if (prefer_vic != vic) {
			DPTX_DEBUG_EDID("%s: prefer vic:%d exist, ignore vic:%d\n",
				__func__, prefer_vic, vic);
			continue;
		}
		edid_timing = meson_tx_mode_vic_to_timing(vic);
		if (!edid_timing) {
			DPTX_DEBUG_EDID("%s: DisplayID vic[%d] not found in timing list.\n",
				__func__, vic);
			continue;
		}
		/* always treat timing supported under pxp */
		if (!tx_comm->base.pxp_mode &&
				!dptx_validate_timing_with_basic_cs(&tx_comm->base,
					(struct tx_timing *)edid_timing))
			continue;
		memcpy(&dptx_timings[count++], edid_timing, sizeof(*edid_timing));
	}
	/* remove duplicate timings */
	dptx_remove_duplicates_timing(dptx_timings, &count);

out:
	vfree(edid_vics);
	if (count == 0) {
		vfree(dptx_timings);
		*timing_list = NULL;
	} else {
		*timing_list = dptx_timings;
	}
	mutex_unlock(&tx_comm->base.valid_mode_mutex);
	return count;
}
EXPORT_SYMBOL(dptx_get_mode_list);

/* map from enum type to actual bits per color component */
u8 dptx_get_mapped_bpc(color_depth_t cd)
{
	u8 bit_depth = 0;

	switch (cd) {
	case COLORDEPTH_18B:
		bit_depth = 6;
		break;
	case COLORDEPTH_24B:
		bit_depth = 8;
		break;
	case COLORDEPTH_30B:
		bit_depth = 10;
		break;
	case COLORDEPTH_36B:
		bit_depth = 12;
		break;
	case COLORDEPTH_42B:
		bit_depth = 14;
		break;
	case COLORDEPTH_48B:
		bit_depth = 16;
		break;
	default:
		DPTX_ERROR("%s cd[%d] not find mapped bit_depth\n", __func__, cd);
		bit_depth = 8;
		break;
	}
	return bit_depth;
}

/*
 * Function: dptx_calc_bpp
 * calculate the bits per pixel from color format and depth
 */
u32 dptx_calc_bpp(enum colorimetry_format color, u8 colordepth)
{
	u8 base_bpp[COLORIMETRY_FORMAT_MAX] = {
		[COLORIMETRY_FORMAT_RGB] = 24,
		[COLORIMETRY_FORMAT_YUV444] = 24,
		[COLORIMETRY_FORMAT_YUV422] = 16,
		[COLORIMETRY_FORMAT_YUV420] = 12,
		[COLORIMETRY_FORMAT_Y_ONLY] = 8,
		[COLORIMETRY_FORMAT_RAW] = 8,
	};

	if (color >= COLORIMETRY_FORMAT_MAX) {
		DPTX_ERROR("[%s]: invalid input color format(%d)\n", __func__, color);
		return base_bpp[COLORIMETRY_FORMAT_RGB] * colordepth / 8;
	}
	return base_bpp[color] * colordepth / 8;
}

/* color component(R/G/B, Y/Cb/Cr) count per pixel */
u8 dptx_get_color_component_cnt(enum colorimetry_format color)
{
	u8 color_component[COLORIMETRY_FORMAT_MAX] = {
		[COLORIMETRY_FORMAT_RGB] = 3,
		[COLORIMETRY_FORMAT_YUV444] = 3,
		[COLORIMETRY_FORMAT_YUV422] = 2,
		[COLORIMETRY_FORMAT_YUV420] = 3,
		[COLORIMETRY_FORMAT_Y_ONLY] = 1,
		[COLORIMETRY_FORMAT_RAW] = 1,
	};

	if (color >= COLORIMETRY_FORMAT_MAX) {
		DPTX_ERROR("[%s]: invalid input color format(%d)\n", __func__, color);
		return color_component[COLORIMETRY_FORMAT_RGB];
	}
	return color_component[color];
}

bool dptx_common_get_hdcp_user_state(struct dptx_common *tx_comm)
{
	if (!tx_comm) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return false;
	}
	return tx_comm->hdcptx_comm.hdcp_user;
}
EXPORT_SYMBOL(dptx_common_get_hdcp_user_state);

int dptx_get_hdrinfo_rx(struct dptx_common *tx_comm, struct hdr_info *hdrinfo)
{
	struct rx_cap *prxcap = &tx_comm->base.rxcap;

	memcpy(hdrinfo, &prxcap->hdr_info, sizeof(struct hdr_info));
	hdrinfo->colorimetry_support = prxcap->colorimetry_data;

	return 0;
}

const struct hdr_info *dptx_common_get_hdr_info_rx(struct dptx_common *tx_comm)
{
	static struct hdr_info hdrinfo;

	if (!tx_comm) {
		DPTX_ERROR("%s: invalid param\n", __func__);
		return NULL;
	}
	dptx_get_hdrinfo_rx(tx_comm, &hdrinfo);
	return &hdrinfo;
}
EXPORT_SYMBOL(dptx_common_get_hdr_info_rx);

bool dptx_common_get_edid_valid_state(struct dptx_common *tx_comm)
{
	if (!tx_comm) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return false;
	}
	return tx_comm->base.rxcap.edid_parsing;
}
EXPORT_SYMBOL(dptx_common_get_edid_valid_state);

bool dptx_common_edid_parse(struct dptx_common *tx_comm)
{
	if (!tx_comm)
		return false;

	tx_comm->base.fallback_mode = false;
	tx_comm->base.rxcap.edid_parsing = meson_tx_edid_check_valid(&tx_comm->base.rxcap,
		tx_comm->base.edid_buf, tx_comm->base.conn_dev.connector_type);
	if (tx_comm->base.rxcap.edid_parsing) {
		meson_tx_edid_parse(&tx_comm->base.rxcap, tx_comm->base.edid_buf,
			tx_comm->base.conn_dev.connector_type);
		meson_tx_edid_audio_parse(&tx_comm->base.rxcap, tx_comm->base.edid_buf,
				tx_comm->base.conn_dev.connector_type);
	} else {
		struct rx_cap *prxcap = &tx_comm->base.rxcap;

		/*
		 * for DPTX, if no available timing in CTA
		 * block/displayID, then set default VESA timing
		 */
		if (prxcap->video_cap.vic_count == 0 &&
			prxcap->vesa_timing_count == 0 &&
			prxcap->disp_id_cap.timing_count == 0) {
			prxcap->video_cap.vic_count = 1;
			prxcap->video_cap.vic[0] = HDMI_1_640x480p60_4x3;
			tx_comm->base.fallback_mode = true;
			DPTX_INFO("fallback mode to 640x480p60hz\n");
		}
	}
	return true;
}
EXPORT_SYMBOL(dptx_common_edid_parse);

int dptx_common_get_hdr_status(struct dptx_common *tx_comm)
{
	if (!tx_comm)
		return -EINVAL;

	/* todo:hdr module development */
	return 6;
}
EXPORT_SYMBOL(dptx_common_get_hdr_status);

unsigned int dptx_common_get_content_types(struct dptx_common *tx_comm)
{
	unsigned int types = 1 << DRM_MODE_CONTENT_TYPE_NO_DATA;/*NONE DATA*/
	struct rx_cap *prxcap = NULL;

	if (!tx_comm) {
		DPTX_ERROR("%s: invalid param\n", __func__);
		return -EINVAL;
	}
	prxcap = &tx_comm->base.rxcap;
	if (prxcap->cnc0)
		types |= 1 << DRM_MODE_CONTENT_TYPE_GRAPHICS;
	if (prxcap->cnc1)
		types |= 1 << DRM_MODE_CONTENT_TYPE_PHOTO;
	if (prxcap->cnc2)
		types |= 1 << DRM_MODE_CONTENT_TYPE_CINEMA;
	if (prxcap->cnc3)
		types |= 1 << DRM_MODE_CONTENT_TYPE_GAME;

	return types;
}
EXPORT_SYMBOL(dptx_common_get_content_types);

bool dptx_common_get_ready_state(struct dptx_common *tx_comm)
{
	if (!tx_comm) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return false;
	}
	return tx_comm->base.ready;
}
EXPORT_SYMBOL(dptx_common_get_ready_state);

/* index is hdmi 1.4 vic in vsif, value is hdmi2.0 vic */
static const u32 dptx14_4k_vics[] = {
	/* 0 - dummy */
	0,
	/* 1 - 3840x2160@30Hz */
	95,
	/* 2 - 3840x2160@25Hz */
	94,
	/* 3 - 3840x2160@24Hz */
	93,
	/* 4 - 4096x2160@24Hz (SMPTE) */
	98,
};

/*
 * HDMI 1.4 introduces the 4 types of 4K resolutions
 * 3840x2160@30/25/24Hz and 4096x2160@24Hz
 * but no corresponding CEA-861-D VIC.
 * so it uses VSIF.hdmi_vic as 1/2/3/4 to represent 4 types
 * In CEA-861-F, here assigns the VIC 95/94/93/98 later
 * this function converts 861-F 4k vic to VSIF.hdmi_vic
 */
u32 dptx_edid_get_hdmi14_4k_vic(u32 vic)
{
	u32 ret = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(dptx14_4k_vics); i++) {
		if (vic == dptx14_4k_vics[i]) {
			ret = i;
			break;
		}
	}

	return ret;
}

u32 dptx_common_get_vrr_cap(struct dptx_common *tx_comm)
{
	struct rx_cap *prxcap = NULL;
	u32 vrr_cap = 0;

	if (!tx_comm) {
		DPTX_ERROR("%s: invalid param\n", __func__);
		return 0;
	}
	prxcap = &tx_comm->base.rxcap;

	if (prxcap->qms || prxcap->vrr_max || prxcap->vrr_min) {
		vrr_cap |= prxcap->qms ? QMS_VRR_SUP : 0;
		vrr_cap |= prxcap->vrr_min ? GAMING_VRR_SUP : 0;
		DPTX_DEBUG("%s get vrr cap : %d\n", __func__, vrr_cap);
		return vrr_cap;
	}

	return 0;
}
EXPORT_SYMBOL(dptx_common_get_vrr_cap);

int dptx_common_avmute_locked(struct dptx_common *tx_comm,
	int mute_flag, int mute_path_hint)
{
	static DEFINE_MUTEX(avmute_mutex);
	static unsigned int global_avmute_mask;
	unsigned int mute_us = 0;
	unsigned int avmute_frame = 0;
	u32 arg = 0;
	struct meson_tx_dev *tx_dev = NULL;

	if (!tx_comm || !tx_comm->hw_comm) {
		DPTX_ERROR("%s: invalid param\n", __func__);
		return -EINVAL;
	}
	tx_dev = &tx_comm->base;
	avmute_frame = tx_comm->debug_param.avmute_frame;
	mute_us =
		avmute_frame * meson_tx_mode_get_frame_duration(&tx_dev->sw_fmt_para.timing);
	mutex_lock(&avmute_mutex);
	if (mute_flag == SET_AVMUTE) {
		global_avmute_mask |= mute_path_hint;
		DPTX_DEBUG("%s: AVMUTE path=0x%x\n", __func__, mute_path_hint);
		arg = SET_AVMUTE;
		dptx_hw_cntl(tx_dev->tx_hw_base, AUX_PKT_CONFIG_AVMUTE, (void *)&arg, NULL);
	} else if (mute_flag == CLR_AVMUTE) {
		global_avmute_mask &= ~mute_path_hint;
		/* unmute only if none of the paths are muted */
		if (global_avmute_mask == 0) {
			DPTX_DEBUG("%s: AV UNMUTE path=0x%x\n", __func__, mute_path_hint);
			arg = CLR_AVMUTE;
			dptx_hw_cntl(tx_dev->tx_hw_base, AUX_PKT_CONFIG_AVMUTE, (void *)&arg, NULL);
		}
	} else if (mute_flag == OFF_AVMUTE) {
		arg = OFF_AVMUTE;
		dptx_hw_cntl(tx_dev->tx_hw_base, AUX_PKT_CONFIG_AVMUTE, (void *)&arg, NULL);
	}
	if (mute_flag == SET_AVMUTE) {
		if (tx_comm->debug_param.avmute_frame > 0)
			msleep(mute_us / 1000);
		else if (mute_path_hint == AVMUTE_PATH_DPTX)
			msleep(100);
	}

	mutex_unlock(&avmute_mutex);

	return 0;
}
EXPORT_SYMBOL(dptx_common_avmute_locked);

static void disable_dv_info(struct dv_info *des)
{
	if (!des)
		return;

	memset(des, 0, sizeof(*des));
}

static void disable_hdr10_info(struct hdr_info *des)
{
	if (!des)
		return;

	des->hdr_support &= ~BIT(2);
	des->static_metadata_type1 = 0;
	des->lumi_max = 0;
	des->lumi_avg = 0;
	des->lumi_min = 0;
	des->lumi_peak = 0;
	des->ldim_support = 0;
}

/* hdr10plus */
static void disable_hdr10p_info(struct hdr10_plus_info *des)
{
	if (!des)
		return;

	memset(des, 0, sizeof(*des));
}

static void disable_hlg_info(struct hdr_info *des)
{
	if (!des)
		return;

	des->hdr_support &= ~BIT(3);
}

static void enable_all_hdr_info(struct dptx_common *tx_comm, struct rx_cap *prxcap,
		struct hdr_info *hdr_info, struct dv_info *dv_info)
{
	struct meson_tx_format_para *para = NULL;

	if (!tx_comm || !prxcap || !hdr_info || !dv_info)
		return;

	para = &tx_comm->base.sw_fmt_para;

	memcpy(hdr_info, &prxcap->hdr_info, sizeof(prxcap->hdr_info));
	memcpy(dv_info, &prxcap->dv_info, sizeof(prxcap->dv_info));

	if (para->cd <= COLORDEPTH_24B)
		memset(hdr_info, 0, sizeof(struct hdr_info));
}

static void update_hdr_strategy_linux(struct dptx_common *tx_comm, struct hdr_info *hdr_info,
		struct dv_info *dv_info, u32 strategy)
{
	struct rx_cap *prxcap;

	if (!tx_comm || !hdr_info || !dv_info)
		return;

	prxcap = &tx_comm->base.rxcap;
	/* init hdr_info and dv_info */
	enable_all_hdr_info(tx_comm, prxcap, hdr_info, dv_info);

	switch (strategy) {
	case 1:
		disable_dv_info(dv_info);
		break;
	case 2:
		disable_dv_info(dv_info);
		disable_hdr10_info(hdr_info);
		disable_hdr10p_info(&hdr_info->hdr10plus_info);
		disable_hlg_info(hdr_info);
		break;
	default:
		break;
	}
}

static void update_hdr_strategy_android(struct dptx_common *tx_comm, struct hdr_info *hdr_info,
		struct dv_info *dv_info, u32 strategy)
{
	struct rx_cap *prxcap;

	if (!tx_comm || !hdr_info || !dv_info)
		return;

	prxcap = &tx_comm->base.rxcap;
	/* init hdr_info and dv_info */
	enable_all_hdr_info(tx_comm, prxcap, hdr_info, dv_info);

	/* bit4: 1 disable dv  0 enable dv */
	if (strategy & BIT(4))
		disable_dv_info(dv_info);
	/* bit5: 1 disable hdr10/hdr10+   0 enable hdr10/hdr10+ */
	if (strategy & BIT(5)) {
		disable_hdr10_info(hdr_info);
		disable_hdr10p_info(&hdr_info->hdr10plus_info);
	}
	/* bit6: 1 disable hlg   0 enable hlg */
	if (strategy & BIT(6))
		disable_hlg_info(hdr_info);
}

/*
 * hdr_priority definition:
 *   strategy_linux: bit[3:0]
 *       0: original cap
 *       1: disable DV cap
 *       2: disable DV and hdr cap
 *   strategy_android:
 *       bit4: 1: disable dv  0:enable dv
 *       bit5: 1: disable hdr10/hdr10+  0: enable hdr10/hdr10+
 *       bit6: 1: disable hlg  0: enable hlg
 *   bit28-bit31 choose strategy: bit[31:28]
 *       0: strategy_linux
 *       1: strategy_android
 */
int dptx_set_hdr_priority(struct dptx_common *tx_comm, u32 hdr_priority,
		struct hdr_info *hdr_info, struct dv_info *dv_info)
{
	u32 choose = 0;
	u32 strategy = 0;
	unsigned long flags = 0;

	if (!hdr_info || !dv_info || !tx_comm) {
		DPTX_ERROR("%s: invalid parameter\n", __func__);
		return -EINVAL;
	}

	spin_lock_irqsave(&tx_comm->edid_spinlock, flags);
	tx_comm->hdr_priority = hdr_priority;
	/* choose strategy: bit[31:28] */
	choose = (tx_comm->hdr_priority >> 28) & 0xf;
	switch (choose) {
	case 0:
		strategy = tx_comm->hdr_priority & 0xf;
		update_hdr_strategy_linux(tx_comm, hdr_info, dv_info, strategy);
		break;
	case 1:
		strategy = tx_comm->hdr_priority & 0xf0;
		update_hdr_strategy_android(tx_comm, hdr_info, dv_info, strategy);
		break;
	default:
		break;
	}
	spin_unlock_irqrestore(&tx_comm->edid_spinlock, flags);

	return 0;
}
EXPORT_SYMBOL(dptx_set_hdr_priority);

int dptx_get_hdr_priority(struct dptx_common *tx_comm, u32 *hdr_priority)
{
	if (!tx_comm || !hdr_priority) {
		DPTX_ERROR("%s fail\n", __func__);
		return -EINVAL;
	}
	*hdr_priority = tx_comm->hdr_priority;
	return 0;
}
EXPORT_SYMBOL(dptx_get_hdr_priority);

/* return pixel clk(bits per second) with specific cs/cd */
static u32 calc_video_fmt_bw(u32 pixel_clk, enum colorimetry_format cs, color_depth_t cd)
{
	return pixel_clk * dptx_calc_bpp(cs, dptx_get_mapped_bpc(cd));
}

static bool find_min_linkrate_lanecount(u32 bw_calc,
	enum dp_link_rate_e max_lr, enum dp_lane_count_e max_lc,
	enum dp_link_rate_e *rate, enum dp_lane_count_e *count)
{
	int lr, lc;
	int idx_lr = -1, idx_lc = -1;
	int i;

	static const u32 bw_total[4][3] = {
		{1620000, 1620000 * 2, 1620000 * 4},
		{2700000, 2700000 * 2, 2700000 * 4},
		{5400000, 5400000 * 2, 5400000 * 4},
		{8100000, 8100000 * 2, 8100000 * 4},
	};
	static const int map_to_lr[4] = {
		[0] = DPTX_LINK_RATE_1P62GHZ,
		[1] = DPTX_LINK_RATE_2P70GHZ,
		[2] = DPTX_LINK_RATE_5P40GHZ,
		[3] = DPTX_LINK_RATE_8P10GHZ,
	};
	static const int map_to_lc[3] = {
		[0] = DPTX_LANE_COUNT_1,
		[1] = DPTX_LANE_COUNT_2,
		[2] = DPTX_LANE_COUNT_4,
	};

	/* convert max_lr/max_lc to bw_total[][] index */
	for (i = 0; i < ARRAY_SIZE(map_to_lr); i++) {
		if (map_to_lr[i] == max_lr) {
			idx_lr = i;
			break;
		}
	}
	for (i = 0; i < ARRAY_SIZE(map_to_lc); i++) {
		if (map_to_lc[i] == max_lc) {
			idx_lc = i;
			break;
		}
	}
	if (idx_lr == -1 || idx_lc == -1)
		return false;

	/* try to find the minimal linkrate and lane count*/
	for (lr = 0; lr < ARRAY_SIZE(map_to_lr) && lr < idx_lr + 1; lr++) {
		for (lc = 0; lc < ARRAY_SIZE(map_to_lc) && lc < idx_lc + 1; lc++) {
			if (bw_calc <= bw_total[lr][lc]) {
				*rate = map_to_lr[lr];
				*count = map_to_lc[lc];
				return true;
			}
		}
	}

	return false;
}

static bool dptx_rate_count_select_policy(u32 policy_mode, u32 video_bw,
	const enum dp_link_rate_e tx_max_lr, enum dp_lane_count_e tx_max_lc,
	enum dp_link_rate_e rx_dpcd_max_lr, enum dp_lane_count_e rx_dpcd_max_lc,
	enum dp_link_rate_e *lr, enum dp_lane_count_e *lc)
{
	enum dp_link_rate_e rate = DPTX_LINK_RATE_1P62GHZ;
	enum dp_lane_count_e count = DPTX_LANE_COUNT_1;
	enum dp_link_rate_e eff_lr;
	enum dp_lane_count_e eff_lc;
	bool ret = false;

	if (!lr || !lc)
		return false;

	if (is_meson_a9_cpu() && is_meson_rev_a())
		tx_max_lc = DPTX_LANE_COUNT_1;

	eff_lr = max(min(tx_max_lr, rx_dpcd_max_lr), DPTX_LINK_RATE_1P62GHZ);
	eff_lc = max(min(tx_max_lc, rx_dpcd_max_lc), DPTX_LANE_COUNT_1);

	switch (policy_mode) {
	case MESON_DPTX_LT_POLICY_P1:
		rate = eff_lr;
		count = eff_lc;
		ret = true;
		break;
	case MESON_DPTX_LT_POLICY_P3:
		ret = find_min_linkrate_lanecount(video_bw, eff_lr, eff_lc, &rate, &count);
		break;
	case MESON_DPTX_LT_POLICY_P2:
	default:
		/* for normal case, choose low rate firstly, then count as max */
		ret = find_min_linkrate_lanecount(video_bw, eff_lr, eff_lc, &rate, &count);
		count = eff_lc;
		break;
	}
	*lr = rate;
	*lc = count;

	return ret;
}

/* calculate HW format para from sw para, such as tmds_clk, lane_count/link_rate */
int dptx_calc_hw_fmt_para(struct meson_tx_dev *tx_base, struct meson_tx_format_para *sw_para,
	struct dptx_hw_fmt_para *hw_para)
{
	u32 bandwidth;
	struct tx_timing *t;
	enum dp_link_rate_e rate = DPTX_LINK_RATE_1P62GHZ;
	enum dp_lane_count_e count = DPTX_LANE_COUNT_1;
	struct dptx_common *tx_comm;
	struct dptx_cap *tx_cap;
	bool ret = false;

	if (!tx_base || !sw_para || !hw_para) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return -EINVAL;
	}

	tx_comm = to_dptx_common(tx_base);
	t = &sw_para->timing;
	tx_cap = (struct dptx_cap *)tx_base->tx_cap;
	if (!tx_cap) {
		DPTX_ERROR("[%s]: invalid tx_cap\n", __func__);
		return -EINVAL;
	}

	/* calculate the current resolution bandwidth with colorspace and depth */
	bandwidth = calc_video_fmt_bw(t->pixel_freq, (enum colorimetry_format)sw_para->cs,
		sw_para->cd);
	/* if use 128b132b coding will cost 0.30%, bandwidth = bandwidth * 33 / 32; */
	/* 8b10b coding will cost 20% */
	bandwidth *= 10;
	bandwidth /= 8;

	/* downspread overhead 0.5% */
	bandwidth += bandwidth / 199;
	/* FEC overhead 0.5% */
	bandwidth += bandwidth * 3 / 256;

	hw_para->total_bandwidth = bandwidth;
	ret = dptx_rate_count_select_policy(tx_comm->meson_dptx_policy & MESON_DPTX_LT_POLICY_MASK,
		hw_para->total_bandwidth,
		DP_GBPS_TO_RATE_ENUM(tx_cap->max_link_rate),
		tx_cap->max_lane_count,
		tx_base->dpcd_buf[DP_MAX_LINK_RATE],
		tx_base->dpcd_buf[DP_MAX_LANE_COUNT] & DP_MAX_LANE_COUNT_MASK,
		&rate, &count);

	if (!ret || (bandwidth > (rate * DP_RATE_ENUM_VALUE_RATIO * count)))  {
		hw_para->link_rate = DPTX_LINK_RATE_UNKNOWN;
		hw_para->lane_count = DPTX_LANE_COUNT_UNKNOWN;
		DPTX_DEBUG_VINFO("invalid select or too high bandwidth %d %s cs %d cd %d\n",
			bandwidth, sw_para->name, sw_para->cs, sw_para->cd);
		return -1;
	}

	DPTX_DEBUG_VINFO("bandwidth: %s cs %d cd %d bandwidth %dkHz Rate %d Count %d\n",
		sw_para->name, sw_para->cs, sw_para->cd, bandwidth, rate, count);

	if (!tx_comm->link_train) {
		DPTX_ERROR("[%s]: link_train is null\n", __func__);
		return -EINVAL;
	}

	/* use force link rate and lane count if it's enabled */
	if (tx_comm->link_train->force_lr >= DPTX_LINK_RATE_1P62GHZ &&
		tx_comm->link_train->force_lr < DPTX_LINK_RATE_MAX)
		hw_para->link_rate = tx_comm->link_train->force_lr;
	else
		hw_para->link_rate = rate;
	if (tx_comm->link_train->force_lc >= DPTX_LANE_COUNT_1 &&
		tx_comm->link_train->force_lc < DPTX_LANE_COUNT_MAX)
		hw_para->lane_count = tx_comm->link_train->force_lc;
	else
		hw_para->lane_count = count;

	DPTX_DEBUG_VINFO("finial use bandwidth %dkHz Rate %d Count %d\n",
		bandwidth, hw_para->link_rate, hw_para->lane_count);

	return 0;
}

int dptx_build_hw_format_para(struct meson_tx_dev *tx_base,
	struct meson_tx_format_para *para)
{
	int ret = 0;

	if (!tx_base || !para) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return -EINVAL;
	}

	ret = dptx_update_vic_with_edid(tx_base, para);
	if (ret < 0)
		return ret;

	return dptx_calc_hw_fmt_para(tx_base, para, &para->tx_hw_para.dptx_hw_para);
}

static int dptx_pre_mode_enable(struct meson_tx_dev *tx_dev, struct meson_tx_format_para *para)
{
	if (!tx_dev->tx_hw_base || !para)
		return -EINVAL;

	return dptx_hw_cntl(tx_dev->tx_hw_base, MODE_FLOW_PRE_ENABLE_MODE, para, NULL);
}

static int dptx_hw_fmt_para_to_phy_conf(struct dptx_hw_fmt_para *hw_para,
					struct meson_tx_phy_cfg_opts *phy_conf)
{
	if (!hw_para || !phy_conf)
		return -EINVAL;
	/* note: in the dp_ops, here need to multiple 10 */
	phy_conf->dp_ops.link_rate = DP_RATE_ENUM_TO_PHYRATE(hw_para->link_rate);
	phy_conf->dp_ops.lanes = hw_para->lane_count;
	return 0;
}

/*
 * The full link training contains two parts:
 *   1. the related pll/phy setting
 *   2. the aux dpcd interaction
 */
int dptx_link_training(struct dptx_common *tx_comm)
{
	int ret = -EINVAL;
	struct meson_tx_dev *tx_dev;
	struct meson_tx_hw *tx_hw_base;
	u8 i = 0;
	u32 ssc_en = 0;
	u32 final_bw = 0;
	bool rate_raised = false;
	struct meson_tx_phy_cfg_opts *ops;
	struct link_train_t *link_train;
	struct dptx_hw_fmt_para *hw_para;

	if (WARN_ON(!tx_comm))
		return ret;

	link_train = tx_comm->link_train;
	if (!link_train)
		return ret;

	mutex_lock(&link_train->link_train_mutex);
	tx_dev = &tx_comm->base;
	tx_hw_base = tx_dev->tx_hw_base;
	if (!tx_hw_base) {
		mutex_unlock(&link_train->link_train_mutex);
		return ret;
	}
	hw_para = &tx_dev->sw_fmt_para.tx_hw_para.dptx_hw_para;
retrain:
	/* eDP has its phy setting, here is only for dptx phy configure */
	if (tx_hw_base->tx_phy) {
		memset(&tx_hw_base->tx_phy_conf, 0,
			sizeof(tx_hw_base->tx_phy_conf));
		dptx_hw_fmt_para_to_phy_conf(hw_para, &tx_hw_base->tx_phy_conf);

		/* check the parameters of tx_hw_base->tx_phy_conf is valid or not */
		ret = meson_tx_phy_validate(tx_hw_base->tx_phy, PHY_DP, &tx_hw_base->tx_phy_conf);
		if (ret < 0) {
			DPTX_ERROR("Need check the phy parameters\n");
			dump_stack();
			mutex_unlock(&link_train->link_train_mutex);
			return -EINVAL;
		}
		ops = &tx_hw_base->tx_phy_conf;
		ssc_en = !!(tx_dev->dpcd_buf[DP_MAX_DOWNSPREAD] & DP_SUP_MAX_DOWNSPREAD);
		if (tx_hw_base->tx_phy_conf.force_ssc)
			ssc_en = ops->dp_ops.ssc;
		ops->dp_ops.ssc = ssc_en;
		pr_info("dptx %s[%d] lr %d lc %d ssc %d\n", __func__, __LINE__,
			ops->dp_ops.link_rate, ops->dp_ops.lanes, ssc_en);
		meson_tx_phy_set_mode(tx_hw_base->tx_phy, PHY_DP, &tx_hw_base->tx_phy_conf);
	}
	for (i = 0; i <= link_train->lt_retry_cnt; i++) {
		ret = dptx_aux_link_training(link_train);

		final_bw = DP_RATE_ENUM_VALUE_RATIO *
			   link_train->link_cfg->curr.link_rate *
			   link_train->link_cfg->curr.lane_count;

		if (ret == 0 && hw_para->total_bandwidth < final_bw)
			break;

		/* let phy and sink settle before next training retry */
		if (i < link_train->lt_retry_cnt)
			mdelay(10);
	}

	/*
	 * Trained, but on a link that cannot carry the mode.
	 *
	 * A receiver whose upper lanes never train leaves the ladder at
	 * "requested rate x 2 lanes", because the rate comes from a policy
	 * that assumed four lanes.  Measured on a Type-C unit: the EDID read
	 * trained at 5400 x 2, the 1080p60 mode set asked for 1620 x 4, the
	 * ladder came back 1620 x 2 = 3.24 Gbps against the 4.53 Gbps that
	 * mode needs, and the transmitter underflowed for as long as the
	 * mode stayed up - a black panel with a link that reported "pass".
	 *
	 * Keep the lane count that did train and ask for the fastest rate
	 * both ends allow, then train once more: 5400 x 2 is 10.8 Gbps, more
	 * than twice what the mode needs, and it is the combination this
	 * receiver already proved during the EDID read.
	 */
	if (!rate_raised && ret == 0 && final_bw &&
	    hw_para->total_bandwidth > final_bw) {
		u8 lanes = link_train->link_cfg->curr.lane_count;
		u8 curr = link_train->link_cfg->curr.link_rate;
		u8 top = tx_dev->dpcd_buf[DP_MAX_LINK_RATE];

		if (tx_dev->tx_cap) {
			struct dptx_cap *cap = (struct dptx_cap *)tx_dev->tx_cap;
			u32 cap_rate = cap->max_link_rate;
			u32 dpcd_rate = DP_RATE_ENUM_VALUE_RATIO * top;

			if (cap_rate && cap_rate < dpcd_rate)
				top = cap_rate / DP_RATE_ENUM_VALUE_RATIO;
		}
		/*
		 * Start the second round at the fastest rate both ends
		 * allow: the ladder below this point knows how to step
		 * down (link rate first, then lane count), so asking for
		 * more than the receiver can take costs one retry inside
		 * training, not a failed mode set.
		 */
		if (top > curr && lanes) {
			DPTX_INFO("link %ux%u %ukbps, need %u, retry %#x\n",
				  (unsigned int)curr, (unsigned int)lanes,
				  final_bw, hw_para->total_bandwidth, top);
			hw_para->link_rate = top;
			hw_para->lane_count = lanes;
			rate_raised = true;
			goto retrain;
		}
	}

	/*
	 * After link training is complete, the SDP packets must be reset.
	 * Otherwise, SDP packets will be lost
	 */
	dptx_hw_cntl(tx_hw_base, AUX_PKT_RESET_SDP, NULL, NULL);
	mutex_unlock(&link_train->link_train_mutex);
	return ret;
}

/* only used by edp panel set dp combo phy when dp core is used for eDP */
int edptx_set_phy_mode(struct dptx_common *tx_comm, u8 link_rate, u8 lane_count)
{
	int ret = 0;
	struct meson_tx_phy *tx_phy = NULL;
	struct meson_tx_phy_cfg_opts tx_phy_conf;

	if (!tx_comm || !tx_comm->edp_usage || !tx_comm->base.tx_hw_base)
		return -EINVAL;

	tx_phy = tx_comm->base.tx_hw_base->tx_phy;
	if (!tx_comm->is_edp_core && tx_phy) {
		/* only for dp comb phy, use default ssc/flip/pin_state */
		memset(&tx_phy_conf, 0,	sizeof(tx_phy_conf));

		tx_phy_conf.dp_ops.link_rate = DP_RATE_ENUM_TO_PHYRATE(link_rate);
		tx_phy_conf.dp_ops.lanes = lane_count;
		tx_phy_conf.dp_ops.ssc = 0;

		tx_phy->usb_dp_state.flip = TYPEC_ORIENTATION_NORMAL;
		tx_phy->usb_dp_state.pin_state = TYPEC_DP_STATE_E;

		/* check the parameters of tx_hw_base->tx_phy_conf is valid or not */
		ret = meson_tx_phy_validate(tx_phy, PHY_DP, &tx_phy_conf);
		if (ret < 0)
			return -EINVAL;

		meson_tx_phy_set_mode(tx_phy, PHY_DP, &tx_phy_conf);
	} else {
		DPTX_WARNING("should use edptx combo phy!\n");
	}
	return 0;
}

static int dptx_mode_enable(struct meson_tx_dev *tx_dev, struct meson_tx_format_para *para)
{
	struct dptx_common *tx_comm = NULL;
	struct meson_tx_clk *tx_clk = NULL;
	int ret = -EINVAL;
	u8 j = 0, k = 0;
	struct meson_tx_hw *tx_hw_base;
	/* retry mode set for M42DE in case sink_status(205h) not in sync */
	u8 sink_status_retry_max = 10;
	u8 dptx_mode_enable_retry_max = 10;

	if (!tx_dev || !para)
		return ret;
	/* skip core & phy setting */
	if (tx_dev->skip_phy_setting)
		return ret;

	if (!tx_dev->tx_hw_base)
		return ret;

	tx_comm = to_dptx_common(tx_dev);
	tx_clk = tx_dev->tx_hw_base->tx_clk;
	tx_hw_base = tx_dev->tx_hw_base;

mode_enable_retry:
	ret = dptx_link_training(tx_comm);
	if (ret != 0) {
		/* ignore link training fail under pxp mode */
		DPTX_ERROR("%s link training failed\n", __func__);
	} else {
		/* update the link rate/lane count as they may be
		 * changed after link training
		 */
		dptx_update_link_fmt_para(tx_comm, para);
	}
	DPTX_INFO("%s update link rate:0x%x, lane count:0x%x\n",
		__func__, para->tx_hw_para.dptx_hw_para.link_rate,
		para->tx_hw_para.dptx_hw_para.lane_count);

	dptx_hw_cntl(tx_dev->tx_hw_base, MODE_FLOW_ENABLE_MODE, para, NULL);
	/* switch video and need set audio */
	dptx_set_audio(tx_comm);

	for (j = 0; j < sink_status_retry_max; j++) {
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_SINK_COUNT,
			tx_comm->link_sink_status,
			sizeof(tx_comm->link_sink_status));
		if (ret < 0)
			continue;
		DPTX_DEBUG_VIDEO("sink status: 0x%02x%02x%02x%02x%02x%02x\n",
			tx_comm->link_sink_status[0],
			tx_comm->link_sink_status[1],
			tx_comm->link_sink_status[2],
			tx_comm->link_sink_status[3],
			tx_comm->link_sink_status[4],
			tx_comm->link_sink_status[5]);
		if ((tx_comm->link_sink_status[5] & DP_RECEIVE_PORT_0_STATUS) ==
			DP_RECEIVE_PORT_0_STATUS)
			break;
		msleep_interruptible(10);
	}
	if (j >= sink_status_retry_max) {
		j = 0;
		if (k < dptx_mode_enable_retry_max) {
			k++;
			goto mode_enable_retry;
		}
	}
	/*
	 * In the DPTx mode setting, the link training may failed by Branch devices intentionally.
	 * After the legacy devices attached, and generate the hpd_irq, then training success.
	 * So here must ignore the return -1 and keep the remaining complete setup process.
	 */
	if (k >= dptx_mode_enable_retry_max)
		DPTX_ERROR("sink status not in sync, mode enable fail!\n");
		/* return -1; */
	return 0;
}

static int dptx_post_mode_enable(struct meson_tx_dev *tx_dev, struct meson_tx_format_para *para)
{
	struct dptx_common *tx_comm = NULL;

	if (!tx_dev || !para)
		return -EINVAL;
	tx_comm = to_dptx_common(tx_dev);
	if (!tx_comm || !tx_comm->hw_comm)
		return -EINVAL;
	/*
	 * attach vinfo, if hdr_cap and dv_cap change, the HDR/DV module will
	 * call the packet sending function, need to set ready flag to 1 first
	 */
	tx_comm->base.ready = true;
	tx_comm->hw_comm->dptx_hw_output_ready = true;
	if (tx_comm->hdcptx_comm.hdcptx_api &&
		tx_comm->hdcptx_comm.hdcptx_api->hdcptx_enable)
		tx_comm->hdcptx_comm.hdcptx_api->hdcptx_enable(tx_comm->hdcptx_priv,
			tx_comm->hdcptx_comm.hdcptx_start_type,
			tx_comm->hw_comm->hdcp_auth_delay_ms);
	dptx_update_vinfo(tx_comm);

	return 0;
}

unsigned int dptx_common_get_hdcp_mode(struct dptx_common *tx_comm)
{
	unsigned int hdcp_mode_flag = 0;

	if (tx_comm->hdcptx_comm.hdcp_mode) {
		hdcp_mode_flag |= tx_comm->hdcptx_comm.hdcp_mode;
		if (tx_comm->hdcptx_comm.hdcp_auth_result == HDCP_AUTH_OK)
			hdcp_mode_flag |= 1 << 3;
		else if (tx_comm->hdcptx_comm.hdcp_auth_result == HDCP_AUTH_FAIL)
			hdcp_mode_flag |= 0 << 3;
	} else {
		return 0;
	}
	return hdcp_mode_flag;
}
EXPORT_SYMBOL(dptx_common_get_hdcp_mode);

unsigned int dptx_common_set_hdcp_mode(struct dptx_common *tx_comm, u8 hdcp_mode,
			enum hdcp_state hdcp_state)
{
	struct hdcptx_common *hdcptx_comm = NULL;

	if (!tx_comm) {
		DPTX_ERROR("NULL tx_comm instance\n");
		return -EINVAL;
	}

	DPTX_INFO("set hdcp_mode: %d, hdcp_state:%d\n", hdcp_mode, hdcp_state);
	hdcptx_comm = &tx_comm->hdcptx_comm;

	if ((hdcp_mode & HDCP_MODE22) && (hdcp_mode & HDCP_MODE14))
		hdcptx_comm->hdcptx_start_type = HDCP_START_AUTO;
	else if (hdcp_mode & HDCP_MODE22)
		hdcptx_comm->hdcptx_start_type = HDCP_START_HDCP2X;
	else if (hdcp_mode & HDCP_MODE14)
		hdcptx_comm->hdcptx_start_type = HDCP_START_HDCP1X;
	else
		hdcptx_comm->hdcptx_start_type = HDCP_START_NONE;

	if (hdcptx_comm->hdcptx_start_type == HDCP_START_AUTO)
		hdcptx_comm->hdcp_mode_fallback_state = HDCP_FALLBACK_NONE;
	else
		hdcptx_comm->hdcp_mode_fallback_state = HDCP_FALLBACK_LOCKED;

	if (hdcp_state == HDCP_STATE_FORCE || hdcp_state == HDCP_STATE_KEY_READY) {
		if (hdcptx_comm->hdcptx_api &&
			hdcptx_comm->hdcptx_api->hdcptx_disable)
			hdcptx_comm->hdcptx_api->hdcptx_disable(tx_comm->hdcptx_priv);
		switch (hdcptx_comm->hdcptx_start_type) {
		case HDCP_START_HDCP2X:
		case HDCP_START_HDCP1X:
		case HDCP_START_AUTO:
			if (hdcptx_comm->hdcptx_api &&
				hdcptx_comm->hdcptx_api->hdcptx_enable)
				hdcptx_comm->hdcptx_api->hdcptx_enable(tx_comm->hdcptx_priv,
					hdcptx_comm->hdcptx_start_type, 0);
			break;
		case HDCP_START_NONE:
			break;
		default:
			DPTX_DEBUG("%s don't use hdcp_state:%d\n", __func__, hdcp_state);
			break;
		}
	}

	return 0;
}
EXPORT_SYMBOL(dptx_common_set_hdcp_mode);

#define MAX_DPCD_DUMP_SIZE 256

/*
 * dump_raw_dpcd function is used for checking DPCD values
 */
static void dump_raw_dpcd(u8 *buf, u8 len, u32 addr)
{
	u32 i, pos;
	char tmp_buf[MAX_DPCD_DUMP_SIZE] = {0};
	int ret = 0;

	if (!buf)
		return;

	for (i = 0, pos = 0; i < len; i++) {
		if (!buf[i])
			continue;
		ret = snprintf(tmp_buf + pos, MAX_DPCD_DUMP_SIZE - pos, "[%05x] %02x\n",
				addr + i, buf[i]);
		if (ret < 0 || ret >= MAX_DPCD_DUMP_SIZE - pos)
			goto next;

		pos += ret;
	}
next:
	pr_info("%s", tmp_buf);
}

static void dptx_phy_automated_test(struct dptx_common *tx_comm)
{
	struct meson_tx_hw *tx_hw_base;
	struct meson_tx_phy_cfg_opts *phy_conf;
	u8 dpcd_buf218[DP_TEST_LANE_COUNT - DP_TEST_REQUEST + 1] = {0};
	u8 dpcd_buf248[1] = {0};
	u8 dpcd_buf250[DP_TEST_80BIT_PTTN_AUXCH_CTRL - DP_TEST_80BIT_CUSTOM_PATTERN_7_0 + 1] = {0};
	u8 dpcd_buf206[2] = {0};
	u8 dpcd_tmp;
	u8 lr;
	u8 lc;
	u32 phy_test_pattern = 0;
	u8 temp;
	int ret;

	if (!tx_comm || !tx_comm->hw_comm || !tx_comm->link_train)
		return;
	tx_hw_base = tx_comm->base.tx_hw_base;
	if (!tx_hw_base)
		return;
	phy_conf = &tx_hw_base->tx_phy_conf;
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_TEST_REQUEST, dpcd_buf218,
			sizeof(dpcd_buf218));
	if (ret < 0)
		return;

	dump_raw_dpcd(dpcd_buf218, sizeof(dpcd_buf218), DP_TEST_REQUEST);
	DPTX_DEBUG_AUX("TEST_REQUEST: %#x\n", dpcd_buf218[0]);

	if (!(dpcd_buf218[0] & (DP_TEST_LINK_TRAINING | DP_TEST_LINK_PHY_TEST_PATTERN))) {
		dpcd_tmp = DP_TEST_NAK;
		dptx_aux_write_dpcd(tx_comm->tx_aux, DP_TEST_RESPONSE, &dpcd_tmp, 1);
		DPTX_DEBUG_AUX("DP_TEST_NAK\n");
		return;
	}
	dptx_hw_cntl(&tx_comm->hw_comm->hw_base, LINKCONF_INIT_TRAIN_PATTERN,
				     NULL, NULL);
	dpcd_tmp = DP_TEST_ACK;
	dptx_aux_write_dpcd(tx_comm->tx_aux, DP_TEST_RESPONSE, &dpcd_tmp, 1);
	DPTX_DEBUG_AUX("DP_TEST_ACK\n");

	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_MAX_DOWNSPREAD, &dpcd_tmp, 1);
	if (ret < 0)
		return;

	/* Do not call dptx_rate_count_select_policy() due to TE's direct TEST value */
	lr = dpcd_buf218[DP_TEST_LINK_RATE - DP_TEST_REQUEST];
	lc = dpcd_buf218[DP_TEST_LANE_COUNT - DP_TEST_REQUEST] & DP_MAX_LANE_COUNT_MASK;
	tx_comm->link_train->force_lr = lr;
	phy_conf->dp_ops.link_rate = DP_RATE_ENUM_TO_PHYRATE(lr);
	tx_comm->link_train->force_lc = lc;
	phy_conf->dp_ops.lanes = lc;
	phy_conf->dp_ops.ssc = !!(dpcd_tmp & DP_SUP_MAX_DOWNSPREAD);

	if (dpcd_buf218[0] & DP_TEST_LINK_TRAINING) {
		struct meson_tx_dev *tx_dev = &tx_comm->base;
		struct dptx_hw_fmt_para *hw_para = &tx_dev->sw_fmt_para.tx_hw_para.dptx_hw_para;

		DPTX_DEBUG_AUX("DP_TEST_LINK_TRAINING\n");
		/* assign current auto test lr/lc then link training */
		hw_para->link_rate = lr;
		hw_para->lane_count = lc;
		if (dptx_link_training(tx_comm) != 0)
			DPTX_ERROR("link training failed during dp test\n");
		/* ensure sw_fmt_para matches the automated test timing before post-enable */
		dptx_hw_cntl(tx_dev->tx_hw_base, MODE_FLOW_HPD_IRQ_ENABLE_MODE,
			     &tx_dev->sw_fmt_para, NULL);
	}

	if (dpcd_buf218[0] & DP_TEST_LINK_PHY_TEST_PATTERN) {
		meson_tx_phy_set_mode(tx_hw_base->tx_phy, PHY_DP, phy_conf);
		DPTX_DEBUG_AUX("DP_TEST_LINK_PHY_TEST_PATTERN\n");
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_ADJUST_REQUEST_LANE0_1, dpcd_buf206,
				   sizeof(dpcd_buf206));
		if (ret < 0)
			return;
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_PHY_TEST_PATTERN, dpcd_buf248,
				   sizeof(dpcd_buf248));
		if (ret < 0)
			return;
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_TEST_80BIT_CUSTOM_PATTERN_7_0,
				dpcd_buf250, sizeof(dpcd_buf250));
		if (ret < 0)
			return;
		dump_raw_dpcd(dpcd_buf206, sizeof(dpcd_buf206), DP_ADJUST_REQUEST_LANE0_1);
		dump_raw_dpcd(dpcd_buf248, sizeof(dpcd_buf248), DP_PHY_TEST_PATTERN);
		dump_raw_dpcd(dpcd_buf250, sizeof(dpcd_buf250), DP_TEST_80BIT_CUSTOM_PATTERN_7_0);
		phy_conf->dp_ops.voltage[0] = dpcd_buf206[0] & 0x3;
		phy_conf->dp_ops.voltage[1] = (dpcd_buf206[0] >> 4) & 0x3;
		phy_conf->dp_ops.voltage[2] = dpcd_buf206[1] & 0x3;
		phy_conf->dp_ops.voltage[3] = (dpcd_buf206[1] >> 4) & 0x3;
		phy_conf->dp_ops.pre[0] = (dpcd_buf206[0] >> 2) & 0x3;
		phy_conf->dp_ops.pre[1] = (dpcd_buf206[0] >> 6) & 0x3;
		phy_conf->dp_ops.pre[2] = (dpcd_buf206[1] >> 2) & 0x3;
		phy_conf->dp_ops.pre[3] = (dpcd_buf206[1] >> 6) & 0x3;
		meson_tx_phy_configure(tx_hw_base->tx_phy, phy_conf);
		if (lc == 1)
			phy_test_pattern = dpcd_buf248[0];
		if (lc == 2)
			phy_test_pattern = (dpcd_buf248[0] << 8) | dpcd_buf248[0];
		if (lc == 4)
			phy_test_pattern = (dpcd_buf248[0] << 24) | (dpcd_buf248[0] << 16) |
					   (dpcd_buf248[0] << 8) | dpcd_buf248[0];
		temp = dpcd_buf250[DP_TEST_80BIT_AUX_CH_CAP - DP_TEST_80BIT_CUSTOM_PATTERN_7_0];
		if (temp & DP_TEST_80BIT_AUX_CH_CAP_SUP) {
			u32 cust_80bit[3];

			DPTX_DEBUG_AUX("DP_TEST_80BIT_AUX_CH_CAP_SUP\n");
			cust_80bit[0] = dpcd_buf250[3] | dpcd_buf250[2] | dpcd_buf250[1] |
					dpcd_buf250[0];
			cust_80bit[1] = dpcd_buf250[7] | dpcd_buf250[6] | dpcd_buf250[5] |
					dpcd_buf250[4];
			cust_80bit[2] = dpcd_buf250[9] | dpcd_buf250[8];
			temp = dpcd_buf250[DP_TEST_80BIT_PTTN_AUXCH_CTRL -
				DP_TEST_80BIT_CUSTOM_PATTERN_7_0];
			dpcd_tmp = DP_TEST_80BIT_PTTN_AUXCH_CTRL_EN |
				   (temp & DP_TEST_DURATION_CTRL);
			dptx_aux_write_dpcd(tx_comm->tx_aux, DP_TEST_80BIT_PTTN_AUXCH_CTRL,
					    &dpcd_tmp, 1);
			dptx_hw_cntl(&tx_comm->hw_comm->hw_base, LINKCONF_SET_TRAIN_QUAL_PATTERN,
				     &phy_test_pattern, cust_80bit);
		} else {
			dptx_hw_cntl(&tx_comm->hw_comm->hw_base, LINKCONF_SET_TRAIN_QUAL_PATTERN,
				     &phy_test_pattern, NULL);
		}
	}
	/* clear force_lr/lc in the end of the automated test */
	tx_comm->link_train->force_lr = 0;
	tx_comm->link_train->force_lc = 0;
}

struct meson_tx_helper_ops dptx_common_helper_ops = {
	.create_sysfs	= dptx_create_sysfs,
	.remove_sysfs	= dptx_remove_sysfs,
	.hpd_plugin		= dptx_hpd_plugin,
	.hpd_plugout	= dptx_hpd_plugout,
	.validate_fmt_para	= dptx_validate_tx_state_fmt_para,
	.build_hw_fmt_para	= dptx_build_hw_format_para,
	.pre_mode_enable	= dptx_pre_mode_enable,
	.mode_enable		= dptx_mode_enable,
	.post_mode_enable	= dptx_post_mode_enable,
#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
	.early_suspend = dptx_early_suspend,
	.late_resume = dptx_late_resume,
#endif
};

/* check lanes status with different 1, 2, or 4 lanes */
static bool check_lanes_status(u8 lane10_st, u8 lane32_st, u8 lane_align_st, u32 lanes)
{
	u8 mask = 0;

	if (lanes == 0 || lanes == 3 || lanes > 4) {
		DPTX_ERROR("invalid lanes %d\n", lanes);
		return false;
	}

	if ((lane_align_st & DP_INTERLANE_ALIGN_DONE) != DP_INTERLANE_ALIGN_DONE)
		return false;
	if ((lane10_st & DP_CHANNEL_EQ_BITS) != DP_CHANNEL_EQ_BITS)
		return false;
	if (lanes >= 2 && (((lane10_st >> 4) & DP_CHANNEL_EQ_BITS) != DP_CHANNEL_EQ_BITS))
		return false;
	mask = (DP_CHANNEL_EQ_BITS << 4) | DP_CHANNEL_EQ_BITS;
	if (lanes == 4 && ((lane32_st & mask) != mask))
		return false;

	return true;
}

/* hpd_irq interrupt bottom handler */
static void dptx_irq_hpd_process(void *para)
{
	struct dptx_common *tx_comm = (struct dptx_common *)para;
	ssize_t ret = 0;
	/* 00200h~00205h */
	u8 link_sink_status_buf[6] = {0};
	/* 02002h~020011h */
	u8 dprx_esi_buf[16] = {0};
	u8 sink_count = 0;
	u8 rx_status = 0;
	/* hdcp1.x */
	u8 bstatus = 0;
	u8 dfp_present = 0;
	u8 is_tmds_dfp = 0;
	u8 dfp_count = 0;

	if (!tx_comm || !tx_comm->hw_comm) {
		DPTX_ERROR("irq_hpd: NULL tx_comm/hw_comm pointer\n");
		return;
	}

	/*
	 * 1.per DisplayPort Standard v1.4a chapter5.1.4,
	 * The Source device shall respond to an IRQ_HPD pulse by
	 * starting to read the registers located at DPCD Addresses
	 * 00200h through 00205h -or- DPCD Addresses 02002h through
	 * 0200Fh, by way of AUX read transactions within 100ms of
	 * the HPD signal's rising edge.
	 *
	 * 2. TODO for MST case:
	 * Per Table2-170: An MST upstream device shall use 02002h
	 * through 0200Fh instead of the Link/Sink Device Status field
	 * registers, starting from DPCD Address 00200h.
	 */
	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_SINK_COUNT, link_sink_status_buf,
		sizeof(link_sink_status_buf));
	if (ret < 0) {
		DPTX_ERROR("%s link/sink device status read ret:%d\n", __func__, ret);
		return;
	}

	ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_SINK_COUNT_ESI, dprx_esi_buf,
		sizeof(dprx_esi_buf));
	if (ret < 0) {
		DPTX_ERROR("%s DPRX Event Status Indicator read ret:%d\n", __func__, ret);
		return;
	}

	/* cp_irq */
	if (link_sink_status_buf[1] & DP_CP_IRQ) {
		if (tx_comm->hdcptx_comm.hdcp_mode == 1) {
			/* refer to DP HDCP1.1 spec chapter2.7 step1~8 */
			ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_AUX_HDCP_BSTATUS,
				&bstatus, 1);
			if (ret != 1) {
				DPTX_ERROR("bstatus read ret:%d\n", ret);
				return;
			}
			dptx_hw_cntl(&tx_comm->hw_comm->hw_base,
				DP_HDCP1X_CP_IRQ_HANDLE, tx_comm->hdcptx_priv, &bstatus);
		} else if (tx_comm->hdcptx_comm.hdcp_mode == 2) {
			ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_HDCP_2_2_REG_RXSTATUS_OFFSET,
					 &rx_status, sizeof(rx_status));
			if (ret < 0) {
				DPTX_ERROR("rx_status read ret: %d\n", ret);
				return;
			}
			dptx_hw_cntl(&tx_comm->hw_comm->hw_base,
				DP_HDCP2X_CP_IRQ_HANDLE, tx_comm->hdcptx_priv, &rx_status);
		} else {
			DPTX_INFO("should ignore CP_IRQ as hdcp_mode: %d\n",
				tx_comm->hdcptx_comm.hdcp_mode);
		}
	}

	/* DEVICE_SERVICE_IRQ_VECTOR: 00201h */
	if (link_sink_status_buf[1] & DP_DOWN_REP_MSG_RDY) {
		/* TODO for MST
		 * per chapter 2.11.4.1.3 of dp1.4a, the Sideband DOWN_REP_MSG is read from
		 * the MST DP RX DOWN_REP DPCD locations. The DPTX device shall clear the
		 * DOWN_REP_MSG_RDY bit to 0 when reading of the message is complete
		 */
		DPTX_DEBUG_AUX("hpd irq for MST DOWN_REP_MSG_RDY\n");
	}
	if (link_sink_status_buf[1] & DP_UP_REQ_MSG_RDY) {
		/* TODO for MST
		 * per chapter 2.11.4.1.4 of dp1.4a, the Sideband UP_REQ_MSG is read from
		 * the MST DP RX UP_REQ DPCD locations. The MST DPTX device shall clear the
		 * UP_REQ_MSG_RDY bit to 0 when reading of the message is complete.
		 */
		DPTX_DEBUG_AUX("hpd irq for MST UP_REQ_MSG_RDY\n");
	}

	/* DEVICE_SERVICE_IRQ_VECTOR: 00201h */
	if (link_sink_status_buf[1] & DP_SINK_SPECIFIC_IRQ)
		DPTX_DEBUG_AUX("%s sink Device-specific IRQ, ignore\n", __func__);

	/* LANE_ALIGN_STATUS_UPDATED 0x00204h
	 * refer to chapter 5.3.3.1 of dp1.4a spec and Table 2-163
	 */
	if (link_sink_status_buf[4] & DP_DOWNSTREAM_PORT_STATUS_CHANGED) {
		unsigned char *dpcd_buf = tx_comm->base.dpcd_buf;
		struct meson_tx_dev *tx_dev = &tx_comm->base;

		/* SINK_COUNT: 0x00200h, bit7,5:0 */
		sink_count = (link_sink_status_buf[0] >> 7) << 6 |
			(link_sink_status_buf[0] & 0x3f);
		dfp_present = dpcd_buf[DP_DOWNSTREAMPORT_PRESENT] & DP_DWN_STRM_PORT_PRESENT;
		if (!(dpcd_buf[DP_DOWNSTREAMPORT_PRESENT] & DP_DETAILED_CAP_INFO_AVAILABLE)) {
			is_tmds_dfp = dpcd_buf[DP_DOWNSTREAMPORT_PRESENT] &
				      DP_DWN_STRM_PORT_TYPE_MASK;
			if (is_tmds_dfp == DP_DWN_STRM_PORT_TYPE_TMDS)
				is_tmds_dfp = 1;
			else
				is_tmds_dfp = 0;
		}
		dfp_count = dpcd_buf[DP_DOWN_STREAM_PORT_COUNT] & DP_PORT_COUNT_MASK;
		if (sink_count == 1 && dfp_present && is_tmds_dfp && dfp_count) {
			dptx_read_edid_data_with_retry(tx_comm->tx_aux, tx_dev->edid_buf,
				sizeof(tx_dev->edid_buf), tx_comm->base.conn_dev.connector_type);
		}

		DPTX_INFO("DOWNSTREAM_PORT_STATUS_CHANGED\n");
	}
	if (link_sink_status_buf[4] & DP_LINK_STATUS_UPDATED) {
		u8 rx_lane_st[6] = {0};
		int i;
		u32 lt_lanes = 1;

		DPTX_DEBUG_VIDEO("LINK_STATUS_UPDATED\n");
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_LANE0_1_STATUS, &rx_lane_st,
					 sizeof(rx_lane_st));
		if (ret < 0) {
			DPTX_ERROR("dpcd read lane status failed: %d\n", ret);
		} else {
			for (i = 0; i < sizeof(rx_lane_st); i++)
				DPTX_DEBUG_AUX("DPCD[0x%05x] = 0x%x", DP_LANE0_1_STATUS + i,
					  rx_lane_st[i]);
		}
		/* 205h: Sink device is in synchronization. */
		if (sink_count == 1 && dfp_present && is_tmds_dfp && dfp_count)
			goto next;

		/* if hdcp is already enabled, then check PORT_0_STATUS */
		if (tx_comm->hdcptx_comm.hdcp_mode && (rx_lane_st[3] & DP_RECEIVE_PORT_0_STATUS))
			return;
next:
		/* disable hdcp->re-training->enable hdcp */
		if (tx_comm->hdcptx_comm.hdcptx_api &&
			tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable)
			tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable(tx_comm->hdcptx_priv);
		/* if rx loses training, then need re-training */
		dptx_hw_cntl(tx_comm->base.tx_hw_base, LINKCONF_GET_LANE_COUNT, NULL, &lt_lanes);
		if (!check_lanes_status(rx_lane_st[0], rx_lane_st[1], rx_lane_st[2], lt_lanes)) {
			if (tx_comm->base.ready && !(link_sink_status_buf[1] &
			    DP_AUTOMATED_TEST_REQUEST)) {
				ret = dptx_link_training(tx_comm);
				if (ret != 0)
					DPTX_ERROR("irq_hpd: link retraining failed\n");
			}
		} else {
			if (tx_comm->hdcptx_comm.hdcptx_api &&
				tx_comm->hdcptx_comm.hdcptx_api->hdcptx_enable)
				tx_comm->hdcptx_comm.hdcptx_api->hdcptx_enable(tx_comm->hdcptx_priv,
					tx_comm->hdcptx_comm.hdcptx_start_type, 200);
		}
	}

	/* DEVICE_SERVICE_IRQ_VECTOR_ESI1: 02004 */
	if (dprx_esi_buf[2] & DP_RX_GTC_MSTR_REQ_STATUS_CHANGE) {
		/* Table 2-170 of dp1.4a spec */
		dptx_gtc_stop(tx_comm);
		DPTX_INFO("RX gtc master request change\n");
	}
	if (dprx_esi_buf[2] & DP_LOCK_ACQUISITION_REQUEST) {
		/* Table 2-170 of dp1.4a spec */
		dptx_gtc_stop(tx_comm);
		DPTX_INFO("RX lock acquisition request\n");
		dptx_gtc_start(tx_comm);
	}

	if (dprx_esi_buf[2] & BIT(2)) {
		/* Table 2-170 of dp1.4a spec */
		DPTX_DEBUG_AUX("%s CEC-Tunneling-over-AUX status changed.\n", __func__);
	}

	/* LINK_SERVICE_IRQ_VECTOR_ESI0: 02005h */
	if (dprx_esi_buf[3] & BIT(0)) {
		DPTX_INFO("hpd irq for RX_CAP_CHANGED\n");
		/*
		 * refer to Table 2-170, Upstream device shall read the Receiver
		 * Capability filed(00000h throuth 000ffh)
		 */
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_DPCD_REV, tx_comm->base.dpcd_buf,
			sizeof(tx_comm->base.dpcd_buf));
		if (ret < 0) {
			DPTX_ERROR("%s link/sink device status read ret:%d\n", __func__, ret);
			return;
		}
		/*
		 * TODO: need to do re-training.
		 * whether need to notify system to change mode?
		 */
	}
	if (dprx_esi_buf[3] & BIT(1)) {
		DPTX_INFO("%s LINK_STATUS_CHANGED\n", __func__);
		/*
		 * per Table 2-170, Upstream device shall read the
		 * Link/Sink Device Status field (DPCD Addresses
		 * 00200h through 002FFh.
		 * Note: spec do not say other actions besides DPCD read
		 */
		ret = dptx_aux_read_dpcd(tx_comm->tx_aux, DP_DPCD_REV, tx_comm->base.dpcd_buf,
			sizeof(tx_comm->base.dpcd_buf));
		if (ret < 0) {
			DPTX_ERROR("%s link/sink device status read ret:%d\n", __func__, ret);
			return;
		}
	}
	if (dprx_esi_buf[3] & BIT(2)) {
		/*
		 * TODO
		 * per Table 2-170, Upstream Source device shall
		 * re-check the Stream Status with the
		 * QUERY_STREAM_ENCRYPTION_STATUS message.
		 */
		DPTX_DEBUG_AUX("hpd irq for STREAM_STATUS_CHANGED\n");
	}
	if (dprx_esi_buf[3] & BIT(3)) {
		/*
		 * TODO
		 * per Table 2-170, Upstream DP device shall read
		 * the DP-to-HDMI protocol converter's downstream
		 * HDMI link status registers.
		 */
		DPTX_DEBUG_AUX("hpd irq for HDMI_LINK_STATUS_CHANGED\n");
	}
	if (dprx_esi_buf[3] & BIT(4)) {
		/* TODO, per Table 2-170, write 1 to l clear this bit in DPRX */
		DPTX_DEBUG_AUX("hpd irq for CONNECTED_OFF_ENTRY_REQUESTED\n");
	}

	/* DSC_STATUS: 0020Fh and 02011h */
	if (dprx_esi_buf[15] & BIT(0)) {
		/* TODO, per Table 2-163, Sticky until cleared by a write of 1 */
		DPTX_DEBUG_AUX("hpd irq for DSC RC Buffer Under-run\n");
	}
	if (dprx_esi_buf[15] & BIT(1))
		/* TODO, per Table 2-163, Sticky until cleared by a write of 1 */
		DPTX_DEBUG_AUX("hpd irq for DSC RC Buffer Overflow\n");

	if (dprx_esi_buf[15] & BIT(2)) {
		/* TODO, per Table 2-163, Sticky until cleared by a write of 1 */
		DPTX_DEBUG_AUX("hpd irq for DSC Chunk Length mismatch with PPS\n");
	}

	/* Automated test request from TE */
	if (link_sink_status_buf[1] & DP_AUTOMATED_TEST_REQUEST)
		dptx_phy_automated_test(tx_comm);
}

static struct tx_task_info dptx_common_task_infos[] = {
	{
		.name = "irq_hpd_task",
		.fn = dptx_irq_hpd_process,
		.type = IRQ_HPD_TASK,
		.queue_type = TASK_QUEUE_HPD_IRQ,
		.flag = TASK_FLAG_DELAY_WORK,
		.init_queue_name = "irq_hpd",
		.queue_name = "irq_hpd",
		.queue_flag = WQ_HIGHPRI | WQ_CPU_INTENSIVE,
	}
};

/* task init for dptx common */
static int dptx_common_task_init(struct dptx_common *tx_comm)
{
	int i;
	int ret = 0;

	if (!tx_comm || !tx_comm->base.task_mgr) {
		DPTX_ERROR("%s NULL tx_comm pointer\n", __func__);
		return -EINVAL;
	}

	for (i = 0; i < ARRAY_SIZE(dptx_common_task_infos); i++) {
		scnprintf(dptx_common_task_infos[i].queue_name,
				sizeof(dptx_common_task_infos[i].queue_name),
				"dptx%d_%s", tx_comm->dev_idx,
				dptx_common_task_infos[i].init_queue_name);
		ret = tx_task_mgr_setup_task(tx_comm->base.task_mgr,
			&dptx_common_task_infos[i], tx_comm);
		if (ret)
			DPTX_CORE_ERROR(tx_comm->base.tx_log.driver_tag,
					"%s setup task[%s] failed\n",
				__func__, dptx_common_task_infos[i].name);
	}
	return 0;
}

int dptx_common_init(struct dptx_common *tx_comm, struct dptx_hw_common *hw_comm)
{
	struct meson_tx_dev *tx_dev = NULL;
	int ret = 0;

	if (!tx_comm || !hw_comm || !tx_comm->hw_comm) {
		DPTX_ERROR("%s: invalid input pointer\n", __func__);
		return -EINVAL;
	}
	tx_dev = &tx_comm->base;
	/* init connector_type */
	tx_comm->base.conn_dev.connector_type =
		((tx_comm->is_edp_core || tx_comm->edp_usage) ? DRM_MODE_CONNECTOR_MESON_TX_EDP_A :
		DRM_MODE_CONNECTOR_MESON_TX_DP_A)
		+ tx_comm->base.enc_idx;
	tx_comm->drm_dptx_id = tx_comm->base.conn_dev.connector_type;

	tx_dev->tx_log.debug = __dptx_debug;
	/* meson_tx_dev common init */
	meson_tx_dev_init(tx_dev, &hw_comm->hw_base, &dptx_common_helper_ops);
	mutex_init(&tx_dev->set_mode_mutex);
	mutex_init(&tx_dev->valid_mode_mutex);

	/*
	 * spin_lock_init() is the required lock initializer; the internal
	 * spinlock_check() is only used by the macro for debug validation and
	 * its return value is intentionally unused, so this is a false positive.
	 */
	/* coverity[useless_call:SUPPRESS] */
	spin_lock_init(&tx_comm->edid_spinlock);
	/* for eDPTX, register vout server by external edptx driver */
	if (!tx_comm->is_edp_core && !tx_comm->edp_usage) {
		tx_dev->tx_vinfo.vout_device = &dptx_vdev;
		tx_dev->tx_vinfo.vout_device->tx_instance = tx_comm;
	}
	/* init the timers' mutex */
	dptx_timer_init(hw_comm);
	/* dptx aux init */
	tx_comm->tx_aux = dptx_aux_init(hw_comm);
	tx_comm->base.ready = false;
	tx_comm->hdcptx_comm.hdcp_user = 0;
	if (!tx_comm->tx_aux)
		return -ENOMEM;

	/* pass aux instance to HW side for aux access during mode set */
	tx_comm->hw_comm->tx_aux = tx_comm->tx_aux;
	tx_comm->link_train = dptx_link_train_init(tx_comm);
	if (!tx_comm->link_train)
		return -ENOMEM;
	hw_comm->is_edp_core = tx_comm->is_edp_core;
	hw_comm->edp_usage = tx_comm->edp_usage;
	hw_comm->ext_edptx_ctrl_en = tx_comm->ext_edptx_drv_en;
	hw_comm->hw_base.lane_remap = -1;

	/* dptx vout init */
	dptx_vout_init(tx_comm);
	/* dptx common event/task init */
	ret = dptx_common_task_init(tx_comm);
	if (ret < 0)
		return ret;

	hw_comm->sdp_buf = kzalloc(sizeof(*hw_comm->sdp_buf), GFP_KERNEL);
	if (!hw_comm->sdp_buf)
		return -ENOMEM;

	if (!tx_comm->is_edp_core && !tx_comm->edp_usage) {
		tx_comm->hdr_state = meson_tx_hdr_create(tx_comm);
		if (!tx_comm->hdr_state)
			return -ENOMEM;
	}

	return 0;
}

int dptx_common_uninit(struct dptx_common *tx_comm)
{
	if (!tx_comm || !tx_comm->hw_comm)
		return -EINVAL;

	if (!tx_comm->is_edp_core && !tx_comm->edp_usage)
		meson_tx_hdr_destroy(tx_comm->hdr_state);

	kfree(tx_comm->hw_comm->sdp_buf);
	dptx_vout_uninit(tx_comm);
	dptx_link_train_uninit(tx_comm->link_train);
	kfree(tx_comm->base.tx_cap);
	tx_comm->base.tx_cap = NULL;
	kfree(tx_comm->tx_aux);
	tx_comm->tx_aux = NULL;
	dptx_timer_uninit(tx_comm->hw_comm);
	meson_tx_tracer_destroy(tx_comm->base.tx_tracer);
	meson_tx_event_mgr_destroy(tx_comm->base.event_mgr);
	meson_tx_dev_release(&tx_comm->base);
	return 0;
}
