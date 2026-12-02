// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>

#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_log.h>
#include "dptx_log.h"
#include "meson_tx_internal.h"
#include "dptx_internal.h"

static inline u32 link_rate_khz(enum dp_link_rate_e rate)
{
	return rate * 27000 * 10;
};

enum hdmi_vic dptx_get_prefer_vic(struct meson_tx_dev *tx_base, enum hdmi_vic vic)
{
	int i = 0;
	const struct {
		u32 mode_prefer_vic;
		u32 mode_alternate_vic;
	} vic_pairs[] = {
		{HDMI_7_720x480i60_16x9, HDMI_6_720x480i60_4x3},
		{HDMI_3_720x480p60_16x9, HDMI_2_720x480p60_4x3},
		{HDMI_22_720x576i50_16x9, HDMI_21_720x576i50_4x3},
		{HDMI_18_720x576p50_16x9, HDMI_17_720x576p50_4x3},
	};

	if (!tx_base) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return HDMI_0_UNKNOWN;
	}

	for (i = 0; i < ARRAY_SIZE(vic_pairs); i++) {
		if (vic_pairs[i].mode_alternate_vic == vic ||
		    vic_pairs[i].mode_prefer_vic == vic) {
			if (meson_tx_edid_validate_vic(&tx_base->rxcap,
						       vic_pairs[i].mode_prefer_vic))
				return vic_pairs[i].mode_prefer_vic;
			if (meson_tx_edid_validate_vic(&tx_base->rxcap,
						       vic_pairs[i].mode_alternate_vic))
				return vic_pairs[i].mode_alternate_vic;
			return HDMI_0_UNKNOWN;
		}
	}

	return vic;
}

int dptx_update_vic_with_edid(struct meson_tx_dev *tx_base,
	struct meson_tx_format_para *para)
{
	enum hdmi_vic prefer_vic = HDMI_0_UNKNOWN;
	enum hdmi_vic old_vic = HDMI_0_UNKNOWN;
	const struct tx_timing *timing = NULL;

	if (!tx_base || !para) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return -EINVAL;
	}

	old_vic = para->timing.vic;
	prefer_vic = dptx_get_prefer_vic(tx_base, old_vic);
	if (prefer_vic == HDMI_0_UNKNOWN || prefer_vic == old_vic)
		return 0;

	timing = meson_tx_mode_vic_to_timing(prefer_vic);
	if (!timing || timing->vic == HDMI_0_UNKNOWN) {
		DPTX_ERROR("%s: get timing for vic %d fail\n", __func__, prefer_vic);
		return -EINVAL;
	}

	para->timing.vic = prefer_vic;
	para->timing.h_pict = timing->h_pict;
	para->timing.v_pict = timing->v_pict;
	para->timing.h_pixel = timing->h_pixel;
	para->timing.v_pixel = timing->v_pixel;

	DPTX_DEBUG_EDID("%s: update vic %d to prefer vic %d\n",
		__func__, old_vic, prefer_vic);
	return 0;
}

/* check timing/refresh_rate and cs/cd support by SOC DPTX */
static bool dptx_check_tx_cap(struct meson_tx_hw *tx_hw, struct meson_tx_format_para *para,
				struct dptx_cap *tx_cap)
{
	struct tx_timing *timing = NULL;
	u32 max_refresh_rate;

	if (!tx_hw || !para || !tx_cap) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return false;
	}

	timing = &para->timing;
	if (!timing->vic &&
	    (timing->h_active > tx_cap->max_h_active || timing->v_active > tx_cap->max_v_active))
		return false;

	/*
	 * step1: check color space/depth cap of DPTX connector:
	 * color space support: 444, rgb, 422, 420
	 * color depth support: 6bit, 8bit, 10bit, 12bit
	 */
	if (para->cs != HDMI_COLORSPACE_RGB && para->cs != HDMI_COLORSPACE_YUV444 &&
		para->cs != HDMI_COLORSPACE_YUV422 && para->cs != HDMI_COLORSPACE_YUV420)
		return false;
	if (para->cd != COLORDEPTH_18B && para->cd != COLORDEPTH_24B &&
		para->cd != COLORDEPTH_30B && para->cd != COLORDEPTH_36B)
		return false;

	/*
	 * step2: check timing cap of DPTX connector:
	 * 1.check if there's any limitation of timing
	 * 2.check refresh rate is within cap of DPTX
	 */
	max_refresh_rate = tx_cap->max_fresh_rate;
	if (dptx_hw_cntl(tx_hw, PLATFORM_VALIDATE_CHECK, timing, &max_refresh_rate) != 0)
		return false;

	return true;
}

static bool dptx_has_edid_timing(struct meson_tx_dev *tx_base, const struct tx_timing *timing)
{
	struct dptx_common *tx_comm = to_dptx_common(tx_base);
	unsigned int i;

	if (tx_comm->edid_timings_sequence != tx_base->hw_sequence_id)
		return false;

	for (i = 0; i < tx_comm->num_edid_timings; i++) {
		const struct tx_timing *edid = &tx_comm->edid_timings[i];

		if (timing->pixel_freq == edid->pixel_freq && meson_tx_mode_compare(timing, edid))
			return true;
	}
	return false;
}

/* check timing/refresh_rate and cs/cd support by DP RX */
static bool dptx_check_rx_cap(struct meson_tx_dev *tx_base, struct tx_timing *timing,
	enum hdmi_colorspace cs, enum hdmi_color_depth cd, struct rx_cap *rx_cap)
{
	if (!tx_base || !timing || !rx_cap) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return false;
	}
	/* step1: check timing cap of RX EDID */
	if (!meson_tx_edid_validate_timing(timing, rx_cap) &&
	    !dptx_has_edid_timing(tx_base, timing))
		return false;
	/* step2: check if cs/cd under specific timing is supported by RX. */
	if (!meson_tx_edid_validate_color(tx_base, timing, cs, cd, rx_cap))
		return false;
	return true;
}

/*
 * check bandwidth of DP TX and RX.
 * Note: Disp_ID_V1.3 Table 4-51 of chapter 4.12 and chapter 1.8
 * In the case there is discrepancy between information in this block
 * and information contained within the interface configuration data (e.g.
 * DPCD for DisplayPort), the source shall use interface configuration data
 */
static bool dptx_check_bandwidth_cap(enum number_of_links lane_cnt, enum dp_link_rate_e link_rate,
	struct rx_cap *rx_cap, struct dpcd_cap *dpcd_cap, struct dptx_cap *tx_cap)
{
	struct display_id_cap *disp_cap = NULL;

	if (!rx_cap || !tx_cap)
		return false;

	/* step1: check bandwidth cap of TX */
	if (lane_cnt > tx_cap->max_lane_count || link_rate_khz(link_rate) > tx_cap->max_link_rate) {
		DPTX_DEBUG_EDID("lane_cnt = %d, tx-max_lc = %d\n",
				lane_cnt, tx_cap->max_lane_count);
		DPTX_DEBUG_EDID("link_rate = %d, tx-max_lr = %d\n",
				link_rate_khz(link_rate), tx_cap->max_link_rate);
		return false;
	}

	/* step2: check bandwidth cap of RX */
	disp_cap = &rx_cap->disp_id_cap;
	/* when displayID cap and DPCD */
	if (lane_cnt > disp_cap->display_interface.link.links) {
		DPTX_DEBUG_EDID("[%s]: lane count(%d) exceed rx cap(%d)\n",
			__func__, lane_cnt, disp_cap->display_interface.link.links);
		/* return false */
	}
	/* check max lane count and link rate in DPCD */
	if (lane_cnt > dpcd_cap->max_lane_count ||
		link_rate > dpcd_cap->max_link_rate) {
		DPTX_DEBUG_EDID("lane count/link_rate(%d %d) exceed rx cap(%d %d)\n",
			lane_cnt, link_rate, dpcd_cap->max_lane_count, dpcd_cap->max_link_rate);
		return false;
	}
	return true;
}

/*
 * validate mode of SW & HW format para, to see timing/cs+cd/bandwidth
 * supported by DP TX and RX
 */
static bool dptx_validate_fmt_para(struct meson_tx_dev *tx_base,
	struct meson_tx_format_para *sw_para, struct dptx_hw_fmt_para *hw_para)
{
	struct tx_timing *timing = NULL;

	if (!tx_base || !sw_para || !hw_para)
		return false;

	timing = &sw_para->timing;

	if (tx_base->pxp_mode || tx_base->fallback_mode) {
		DPTX_INFO("[%s]: bypass mode validation (pxp = %d fallback = %d)\n",
				__func__, tx_base->pxp_mode, tx_base->fallback_mode);
		return true;
	}

	/* step1: validate timing + cs/cd in rx_cap */
	if (!dptx_check_rx_cap(tx_base, timing, sw_para->cs, sw_para->cd, &tx_base->rxcap))
		return false;

	/* step2: validate timing + cs/cd in tx_cap. */
	if (!dptx_check_tx_cap(tx_base->tx_hw_base, sw_para, tx_base->tx_cap))
		return false;

	/* step3: validate bandwidth in tx/rx cap */
	if (!dptx_check_bandwidth_cap((enum number_of_links)hw_para->lane_count,
		hw_para->link_rate, &tx_base->rxcap, &tx_base->dpcd_cap, tx_base->tx_cap))
		return false;

	return true;
}

/*
 * currently drm pass format para within meson_tx_state
 * need to get hw fmt para and then do validate
 */
int dptx_validate_tx_state_fmt_para(struct meson_tx_dev *tx_base,
	struct meson_tx_state *base_state)
{
	bool is_valid;
	struct dptx_hw_fmt_para *hw_para;

	if (!tx_base || !base_state) {
		DPTX_ERROR("[%s]: invalid input param\n", __func__);
		return -EINVAL;
	}

	hw_para = &base_state->para.tx_hw_para.dptx_hw_para;
	is_valid = dptx_validate_fmt_para(tx_base, &base_state->para, hw_para);
	if (is_valid)
		return 0;
	else
		return -EINVAL;
}

/*
 * build format with current timing and basic cs/cd,
 * and check if it's supported by tx_cap/rx_cap.
 * Note it's similar as dptx_validate_fmt_para but
 * skip timing check in RX cap. it's only used for
 * get mode list api
 */
bool dptx_validate_timing_with_basic_cs(struct meson_tx_dev *tx_base, struct tx_timing *timing)
{
	struct meson_tx_format_para sw_para;
	struct dptx_hw_fmt_para *hw_para;
	enum hdmi_color_depth cd = COLORDEPTH_24B;
	enum hdmi_colorspace cs = HDMI_COLORSPACE_RGB;
	const enum hdmi_quantization_range cr = HDMI_QUANTIZATION_RANGE_FULL;

	if (!tx_base || !timing)
		return false;

	/*
	 * step1: validate cs/cd in rx_cap,
	 * note skip timing check as timing is selected in rx cap
	 */
	if (!meson_tx_edid_validate_color(tx_base, timing, cs, cd, &tx_base->rxcap))
		return false;

	/* build SW/HW format param */
	if (meson_tx_format_para_init(tx_base, timing, 0, cs, cd, cr, &sw_para))
		return false;
	hw_para = &sw_para.tx_hw_para.dptx_hw_para;

	/* step2: validate timing + cs/cd in tx_cap */
	if (!dptx_check_tx_cap(tx_base->tx_hw_base, &sw_para, tx_base->tx_cap))
		return false;

	/* step3: check linkrate and linkcount is valid */
	if (!((hw_para->lane_count >= DPTX_LANE_COUNT_1 &&
	       hw_para->lane_count < DPTX_LANE_COUNT_MAX) &&
	      (hw_para->link_rate >= DPTX_LINK_RATE_1P62GHZ &&
	       hw_para->link_rate < DPTX_LINK_RATE_MAX)))
		return false;

	/* step4: validate bandwidth in tx/rx cap */
	if (!dptx_check_bandwidth_cap((enum number_of_links)hw_para->lane_count,
		hw_para->link_rate, &tx_base->rxcap, &tx_base->dpcd_cap, tx_base->tx_cap))
		return false;

	return true;
}
EXPORT_SYMBOL(dptx_validate_timing_with_basic_cs);

