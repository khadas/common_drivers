/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_AUDIO_H__
#define __DPTX_AUDIO_H__

#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio_ops.h>
#include <linux/amlogic/media/vout/meson_tx_connector/cea861.h>

enum dptx_audio_interface {
	DP_AUDIO_IF_I2S         = 0x0,
	DP_AUDIO_IF_DMA_TDM     = 0x1,
	DP_AUDIO_IF_I2S_TDM     = 0x2,
	DP_AUDIO_IF_SPDIF       = 0x3,
};

enum dptx_audio_clk_mode {
	DP_AUDIO_CLK_ASYNC = 0x0,
	DP_AUDIO_CLK_SYNC = 0x1,
};

void dptx_audio_init(struct dptx_common *tx_comm);
void dptx_audio_hw_init(struct dptx_hw_common *hw_comm);
void dptx_set_audio(struct dptx_common *tx_comm);

#endif

