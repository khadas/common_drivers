/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_FORMAT_PARA_H__
#define __MESON_TX_FORMAT_PARA_H__

#include <linux/hdmi.h>

#include <linux/amlogic/media/vout/vinfo.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_mode.h>
#include <linux/amlogic/media/vout/meson_tx_connector/cea861.h>

/*
 * hdmi frl rate, from hdmi spec
 */
enum frl_rate_enum {
	FRL_NONE = 0,
	FRL_3G3L = 1,
	FRL_6G3L = 2,
	FRL_6G4L = 3,
	FRL_8G4L = 4,
	FRL_10G4L = 5,
	FRL_12G4L = 6,
	FRL_RATE_MAX = 7,
};

/*
 * dp link rate, from dp spec
 */
enum dp_link_rate_e {
	DPTX_LINK_RATE_UNKNOWN = -1,
	DPTX_LINK_RATE_1P62GHZ = 0x06,
	DPTX_LINK_RATE_2P70GHZ = 0x0a,
	DPTX_LINK_RATE_5P40GHZ = 0x14,
	DPTX_LINK_RATE_8P10GHZ = 0x1e,
	DPTX_LINK_RATE_MAX,
};

/* use DP_RATE_ENUM_VALUE_RATIO to convert enum rate to value
 * Maximum link rate of Main-Link lanes = Value × 0.27Gbps/lane
 * converted unit: Mbps (e.g. enum 6 -> 1620)
 */
#define DP_RATE_ENUM_VALUE_RATIO  270000
/* convert link rate enum to legacy link clock unit (e.g. 1P62 GHZ -> 1620 Mbps) */
#define DP_RATE_ENUM_TO_PHYRATE(r) ((r) * (DP_RATE_ENUM_VALUE_RATIO / 1000))
/* convert link rate value (same scale as DP_RATE_ENUM_VALUE_RATIO, e.g. 1620000 -> 0x06) */
#define DP_GBPS_TO_RATE_ENUM(r) ((enum dp_link_rate_e)((r) / (DP_RATE_ENUM_VALUE_RATIO)))

/*
 * dp lane count, from dp spec
 */
enum dp_lane_count_e {
	DPTX_LANE_COUNT_UNKNOWN = -1,
	DPTX_LANE_COUNT_1 = 1,
	DPTX_LANE_COUNT_2 = 2,
	DPTX_LANE_COUNT_4 = 4,
	DPTX_LANE_COUNT_MAX,
};

/**
 * enum dptx_colorimetry - drm DP Colorimetry formats
 *
 * This enum is used to indicate DP VSC SDP Colorimetry formats.
 * It is based on DP 1.4 spec [Table 2-117: VSC SDP Payload for DB16 through
 * DB18] and a name of enum member follows enum drm_colorimetry definition.
 *
 * @DPTX_COLORIMETRY_DEFAULT: sRGB (IEC 61966-2-1) or
 *                          ITU-R BT.601 colorimetry format
 * @DPTX_COLORIMETRY_RGB_WIDE_FIXED: RGB wide gamut fixed point colorimetry format
 * @DPTX_COLORIMETRY_BT709_YCC: ITU-R BT.709 colorimetry format
 * @DPTX_COLORIMETRY_RGB_WIDE_FLOAT: RGB wide gamut floating point
 *                                 (scRGB (IEC 61966-2-2)) colorimetry format
 * @DPTX_COLORIMETRY_XVYCC_601: xvYCC601 colorimetry format
 * @DPTX_COLORIMETRY_OPRGB: OpRGB colorimetry format
 * @DPTX_COLORIMETRY_XVYCC_709: xvYCC709 colorimetry format
 * @DPTX_COLORIMETRY_DCI_P3_RGB: DCI-P3 (SMPTE RP 431-2) colorimetry format
 * @DPTX_COLORIMETRY_SYCC_601: sYCC601 colorimetry format
 * @DPTX_COLORIMETRY_RGB_CUSTOM: RGB Custom Color Profile colorimetry format
 * @DPTX_COLORIMETRY_OPYCC_601: opYCC601 colorimetry format
 * @DPTX_COLORIMETRY_BT2020_RGB: ITU-R BT.2020 R' G' B' colorimetry format
 * @DPTX_COLORIMETRY_BT2020_CYCC: ITU-R BT.2020 Y'c C'bc C'rc colorimetry format
 * @DPTX_COLORIMETRY_BT2020_YCC: ITU-R BT.2020 Y' C'b C'r colorimetry format
 */
enum dptx_colorimetry {
	DPTX_COLORIMETRY_DEFAULT = 0,
	DPTX_COLORIMETRY_RGB_WIDE_FIXED = 0x1,
	DPTX_COLORIMETRY_BT709_YCC = 0x1,
	DPTX_COLORIMETRY_RGB_WIDE_FLOAT = 0x2,
	DPTX_COLORIMETRY_XVYCC_601 = 0x2,
	DPTX_COLORIMETRY_OPRGB = 0x3,
	DPTX_COLORIMETRY_XVYCC_709 = 0x3,
	DPTX_COLORIMETRY_DCI_P3_RGB = 0x4,
	DPTX_COLORIMETRY_SYCC_601 = 0x4,
	DPTX_COLORIMETRY_RGB_CUSTOM = 0x5,
	DPTX_COLORIMETRY_OPYCC_601 = 0x5,
	DPTX_COLORIMETRY_BT2020_RGB = 0x6,
	DPTX_COLORIMETRY_BT2020_CYCC = 0x6,
	DPTX_COLORIMETRY_BT2020_YCC = 0x7,
};

/**
 * enum dptx_dynamic_range - drm DP Dynamic Range
 *
 * This enum is used to indicate DP VSC SDP Dynamic Range.
 * It is based on DP 1.4 spec [Table 2-117: VSC SDP Payload for DB16 through
 * DB18]
 *
 * @DPTX_DYNAMIC_RANGE_VESA: VESA range
 * @DPTX_DYNAMIC_RANGE_CTA: CTA range
 */
enum dptx_dynamic_range {
	DPTX_DYNAMIC_RANGE_VESA = 0,
	DPTX_DYNAMIC_RANGE_CTA = 1,
};

/* HW format param calculated from primary SW format param */
struct dptx_hw_fmt_para {
	u32 total_bandwidth;
	enum dp_link_rate_e link_rate;
	enum dp_lane_count_e lane_count;
	u8 dsc_en;
};

/*
 * hw related format param, set in calc_format_para() func
 */
struct hdmitx_hw_fmt_para {
	enum hdmi_vic vic;
	u32 scrambler_en:1;
	u32 tmds_clk_div40:1;
	/* Unit: 1000 */
	u32 tmds_clk;
	u8 dsc_en;
	enum frl_rate_enum frl_rate;
};

/*
 * below members for both dptx/hdmitx
 */
struct meson_tx_format_para {
	/*
	 * from timing name or sname, for debug print
	 */
	unsigned char name[32];
	struct tx_timing timing;

	/* cd8, cd10 or cd12 */
	enum hdmi_color_depth cd;
	/* 0/1/2/3: rgb/422/444/420 */
	enum hdmi_colorspace cs;
	/* limit, full */
	enum hdmi_quantization_range cr;
	/* 1: cta range; 0: vesa range */
	enum dptx_dynamic_range cta_range;
	enum dptx_colorimetry colorimetry;
	u32 frac_mode;
	/*
	 * video source virtual channel, used for MST index
	 */
	u8 vc_id;
	/*
	 * enc->vpu_hdmi_if->hdmi/dp_core
	 * bit[3:0]: venc_idx, bit[7:4]: hdmi_if_idx, other bits for future
	 */
	u32 vid_clk_path;

	union {
		struct dptx_hw_fmt_para dptx_hw_para;
		struct hdmitx_hw_fmt_para hdmitx_hw_para;
	} tx_hw_para;
};

enum venc_bist_type {
	VENC_BIST_PTTN_OFF = 0,
	VENC_BIST_PTTN_BLACK,
	VENC_BIST_PTTN_WHITE,
	VENC_BIST_PTTN_RED,
	VENC_BIST_PTTN_GREEN,
	VENC_BIST_PTTN_BLUE,
	VENC_BIST_PTTN_LINE,
	VENC_BIST_PTTN_DOT,
	VENC_BIST_PTTN_COLORBAR,
	/* new adding in S5 */
	VENC_BIST_PTTN_CROSSING,
	/* new adding in A9 */
	VENC_BIST_PTTN_GRAY,
	VENC_BIST_PTTN_WINDOW,
	VENC_BIST_PTTN_MAX,
};

/*
 * BIST: built-in self test video pattern
 * bist_name: colorbar, red, green, blue, black, white, line, dot, x, gray
 */
struct video_bist_format_para {
	enum venc_bist_type bist_type;
	/* 0: encp; 1: encl */
	u8 enc_sel;
};

#endif
