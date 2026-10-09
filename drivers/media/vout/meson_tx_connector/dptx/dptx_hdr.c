// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/mm.h>
#include <linux/major.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/cdev.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/reset.h>
#include <linux/compiler.h>
#include <linux/amlogic/arm-smccc.h>
#include <linux/bitops.h>
#include <linux/bug.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/string.h>
#include <linux/seq_file.h>

#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include "dptx_log.h"
#include "dptx_infoframe.h"
#include "dptx_hdr.h"

/* Need to be called in edid_spinlock */
static void dptx_set_sdr_pkt(struct dptx_common *tx_comm, u8 vc_id, struct drm_infoframe *info)
{
	struct dptx_hw_common *hw_comm = NULL;

	if (!tx_comm || !info) {
		DPTX_ERROR("hdr: [%s]: null tx_instance param\n", __func__);
		return;
	}

	hw_comm = tx_comm->hw_comm;
	if (!hw_comm) {
		DPTX_ERROR("hdr: [%s]: null hw_comm param\n", __func__);
		return;
	}

	if (tx_comm->hdr_transfer_feature == T_BT709 &&
			tx_comm->hdr_color_feature == C_BT709) {
		if (tx_comm->base.rxcap.hdr_info.hdr_support & 0x1) {
			/* edid supports SDR */
			DPTX_INFO("hdr: [%s]: send zero drm pkt\n", __func__);
			dptx_drm_infoframe_set(hw_comm, vc_id, info);
		} else {
			/* edid does not support SDR */
			DPTX_INFO("hdr: [%s]: disabled drm pkt\n", __func__);
			dptx_drm_infoframe_set(hw_comm, vc_id, NULL);
		}
	}
}

static int dptx_drm_infoframe_set_hdr_metadata(struct drm_infoframe *frame,
						struct master_display_info_s *data)
{
	int ret = 0;

	if (!frame || !data)
		return -EINVAL;

	ret = drm_infoframe_init(frame);
	if (ret < 0)
		return ret;

	frame->metadata_type = STATIC_METADATA_TYPE1;
	frame->display_primaries[0].x = data->primaries[0][0];
	frame->display_primaries[0].y = data->primaries[0][1];
	frame->display_primaries[1].x = data->primaries[1][0];
	frame->display_primaries[1].y = data->primaries[1][1];
	frame->display_primaries[2].x = data->primaries[2][0];
	frame->display_primaries[2].y = data->primaries[2][1];
	frame->white_point.x = data->white_point[0];
	frame->white_point.y = data->white_point[1];
	frame->max_display_mastering_luminance = data->luminance[0];
	frame->min_display_mastering_luminance = data->luminance[1];
	frame->max_cll = data->max_content;
	frame->max_fall = data->max_frame_average;

	return ret;
}

void dptx_set_drm_pkt(void *tx_instance, struct master_display_info_s *data)
{
	struct dptx_common *tx_comm = (struct dptx_common *)tx_instance;
	struct dptx_hw_common *hw_comm = NULL;
	struct rx_cap *prxcap = NULL;
	struct hdr_info *hdr_info = NULL;
	enum hdmi_hdr_transfer hdr_transfer_feature = T_UNKNOWN;
	enum hdmi_hdr_color hdr_color_feature = C_UNKNOWN;
	unsigned int colormetry = 0;
	enum hdr_mode hdr_mode = OTHER;
	struct drm_infoframe info = {};
	struct meson_tx_format_para *para = NULL;
	unsigned long flags = 0;

	if (!tx_comm) {
		DPTX_ERROR("hdr: [%s]: null tx_instance param\n", __func__);
		return;
	}

	hw_comm = tx_comm->hw_comm;
	if (!hw_comm) {
		DPTX_ERROR("hdr: [%s]: null hw_comm param\n", __func__);
		return;
	}

	spin_lock_irqsave(&tx_comm->edid_spinlock, flags);
	prxcap = &tx_comm->base.rxcap;
	hdr_info = &prxcap->hdr_info;
	para = &tx_comm->base.sw_fmt_para;

	DPTX_DEBUG_PACKET("%s[%d] vc_id = %d, hdr = %d, ready = %d\n",
			__func__, __LINE__, para->vc_id, tx_comm->base.rxcap.hdr_info.hdr_support,
			tx_comm->base.ready);
	if (data) {
		hdr_transfer_feature = (data->features >> 8) & 0xff;
		hdr_color_feature = (data->features >> 16) & 0xff;
		colormetry = (data->features >> 30) & 0x1;
	}

	if (!data || !tx_comm->base.rxcap.hdr_info.hdr_support) {
		dptx_drm_infoframe_set(hw_comm, para->vc_id, NULL);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_CLR_BT2020, para, NULL);
		tx_comm->hdr_transfer_feature = T_UNKNOWN;
		tx_comm->hdr_color_feature = C_UNKNOWN;
		tx_comm->colormetry = 0;
		DPTX_INFO("hdr: [%s]: disable drm pkt\n", __func__);
		spin_unlock_irqrestore(&tx_comm->edid_spinlock, flags);
		return;
	}

	if (!tx_comm->base.ready) {
		spin_unlock_irqrestore(&tx_comm->edid_spinlock, flags);
		return;
	}

	if (tx_comm->hdr_transfer_feature != hdr_transfer_feature ||
			tx_comm->hdr_color_feature != hdr_color_feature ||
			tx_comm->colormetry != colormetry) {
		tx_comm->hdr_transfer_feature = hdr_transfer_feature;
		tx_comm->hdr_color_feature = hdr_color_feature;
		tx_comm->colormetry = colormetry;
		DPTX_INFO("hdr: [%s]: tf = %d, cf = %d, colormetry = %d\n",
				    __func__, tx_comm->hdr_transfer_feature,
				    tx_comm->hdr_color_feature,
					tx_comm->colormetry);
		if (tx_comm->hdr_transfer_feature == T_SMPTE_ST_2084 &&
			tx_comm->hdr_color_feature == C_BT2020)
			DPTX_INFO("hdr: [%s]: SDR->DISPLAY_HDR\n", __func__);
		else if (tx_comm->hdr_transfer_feature == T_HLG &&
				 tx_comm->hdr_color_feature == C_BT2020)
			DPTX_INFO("hdr: [%s]: SDR->HLG\n", __func__);
	}

	/* int drm infoframe */
	dptx_drm_infoframe_set_hdr_metadata(&info, data);
	/* SDR */
	if (tx_comm->hdr_transfer_feature == T_BT709 &&
		tx_comm->hdr_color_feature == C_BT709) {
		hdr_mode = SDR_WITH_BT709;
	}
	/* HDR10 and (BT2020 or NON_STANDARD) */
	if (tx_comm->hdr_transfer_feature == T_SMPTE_ST_2084) {
		if (tx_comm->hdr_color_feature == C_BT2020)
			hdr_mode = HDR10_WITH_BT2020;
		else if (tx_comm->hdr_color_feature != C_BT2020)
			hdr_mode = HDR10_WITH_BT709;
	}
	/* HLG and BT2020 */
	if (tx_comm->hdr_color_feature == C_BT2020 &&
			(tx_comm->hdr_transfer_feature == T_BT2020_10 ||
			 tx_comm->hdr_transfer_feature == T_HLG))
		hdr_mode = HLG_WITH_BT2020;

	/* bt2020 + gamma transfer */
	if (tx_comm->hdr_transfer_feature == T_BT709 &&
			tx_comm->hdr_color_feature == C_BT2020)
		hdr_mode = SDR_WITH_BT2020;

	switch (hdr_mode) {
	case SDR_WITH_BT709:
		info.eotf = EOTF_TRADITIONAL_GAMMA_SDR;
		tx_comm->colormetry = 0;
		dptx_set_sdr_pkt(tx_comm, para->vc_id, &info);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_CLR_BT2020, para, NULL);
		break;
	case HDR10_WITH_BT2020:
		/* standard HDR SMPTE ST 2084 */
		info.eotf = EOTF_SMPTE_ST2084;
		dptx_drm_infoframe_set(hw_comm, para->vc_id, &info);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_SET_BT2020, para, NULL);
		break;
	case HDR10_WITH_BT709:
		/* non standard SMPTE ST 2084 */
		info.eotf = EOTF_SMPTE_ST2084;
		dptx_drm_infoframe_set(hw_comm, para->vc_id, &info);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_CLR_BT2020, para, NULL);
		break;
	case HLG_WITH_BT2020:
		/* HLG */
		info.eotf = EOTF_BT_2100_HLG;
		dptx_drm_infoframe_set(hw_comm, para->vc_id, &info);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_SET_BT2020, para, NULL);
		break;
	case SDR_WITH_BT2020:
		dptx_drm_infoframe_set(hw_comm, para->vc_id, NULL);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_SET_BT2020, para, NULL);
		break;
	default:
		/* other case */
		dptx_drm_infoframe_set(hw_comm, para->vc_id, NULL);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUX_PKT_CLR_BT2020, para, NULL);
		break;
	}

	spin_unlock_irqrestore(&tx_comm->edid_spinlock, flags);
}

void dptx_set_hdr10plus_pkt(void *tx_instance, struct hdr10plus_para *data)
{
	unsigned char hb[3] = {INFOFRAME_TYPE_VENDOR, 0x01, HDR10P_VSIF_SIZE};
	unsigned char db[28] = {0x00};
	struct dptx_common *tx_comm = (struct dptx_common *)tx_instance;
	struct dptx_hw_common *hw_comm = NULL;
	struct meson_tx_format_para *para = NULL;

	if (!tx_comm) {
		DPTX_ERROR("hdr: [%s]: null tx_instance param\n", __func__);
		return;
	}

	para = &tx_comm->base.sw_fmt_para;
	hw_comm = tx_comm->hw_comm;
	if (!hw_comm) {
		DPTX_ERROR("hdr: [%s]: null hw_comm param\n", __func__);
		return;
	}

	DPTX_DEBUG_PACKET("hdr: [%s]: [%d]\n", __func__, __LINE__);
	if (!data) {
		dptx_hdr10p_vsif_rawset(hw_comm, para->vc_id, NULL, NULL);
		pr_info_once("hdr: [%s]: HDR10PLUS->SDR\n", __func__);
		return;
	}

	/* if ready is 0, only can clear pkt */
	if (!tx_comm->base.ready)
		return;

	pr_info_once("hdr: [%s]: SDR->HDR10PLUS\n", __func__);
	db[1] = 0x8b;
	db[2] = 0x84;
	db[3] = 0x90;

	db[4] = ((data->application_version & 0x3) << 6) |
		((data->targeted_max_lum & 0x1f) << 1);
	db[5] = data->average_maxrgb;
	db[6] = data->distribution_values[0];
	db[7] = data->distribution_values[1];
	db[8] = data->distribution_values[2];
	db[9] = data->distribution_values[3];
	db[10] = data->distribution_values[4];
	db[11] = data->distribution_values[5];
	db[12] = data->distribution_values[6];
	db[13] = data->distribution_values[7];
	db[14] = data->distribution_values[8];
	db[15] = ((data->num_bezier_curve_anchors & 0xf) << 4) |
		((data->knee_point_x >> 6) & 0xf);
	db[16] = ((data->knee_point_x & 0x3f) << 2) |
		((data->knee_point_y >> 8) & 0x3);
	db[17] = data->knee_point_y & 0xff;
	db[18] = data->bezier_curve_anchors[0];
	db[19] = data->bezier_curve_anchors[1];
	db[20] = data->bezier_curve_anchors[2];
	db[21] = data->bezier_curve_anchors[3];
	db[22] = data->bezier_curve_anchors[4];
	db[23] = data->bezier_curve_anchors[5];
	db[24] = data->bezier_curve_anchors[6];
	db[25] = data->bezier_curve_anchors[7];
	db[26] = data->bezier_curve_anchors[8];
	db[27] = ((data->graphics_overlay_flag & 0x1) << 7) |
		((data->no_delay_flag & 0x1) << 6);

	dptx_hdr10p_vsif_rawset(hw_comm, para->vc_id, hb, db);
}

void dptx_enable_tx_packet(void *tx_instance, union tx_packet *data)
{
	struct dptx_common *tx_comm = (struct dptx_common *)tx_instance;

	if (!tx_comm || !data)
		return;

	DPTX_DEBUG_PACKET("hdr: [%s] [%d] type = %d\n", __func__, __LINE__, data->any.type);
	switch (data->any.type) {
	case DISPLAY_HDR:
		dptx_set_drm_pkt(tx_comm, &data->hdr.drm);
		break;
	case HDR10_PLUS:
		dptx_set_drm_pkt(tx_comm, &data->hdr10plus.drm);
		dptx_set_hdr10plus_pkt(tx_comm, &data->hdr10plus.vsif);
		break;
	default:
		break;
	}
};

void dptx_disable_tx_packet(void *tx_instance, union tx_packet *data)
{
	struct dptx_common *tx_comm = (struct dptx_common *)tx_instance;

	if (!tx_comm)
		return;

	DPTX_DEBUG_PACKET("hdr: [%s] [%d] type = %d\n", __func__, __LINE__, data->any.type);
	switch (data->any.type) {
	case DISPLAY_HDR:
		dptx_set_drm_pkt(tx_comm, NULL);
		break;
	case HDR10_PLUS:
		dptx_set_drm_pkt(tx_comm, NULL);
		dptx_set_hdr10plus_pkt(tx_comm, NULL);
		break;
	default:
		break;
	}

};
