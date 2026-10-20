// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <sound/pcm.h>
#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio.h>
#include <linux/amlogic/media/vout/hdmitx_common/hdmitx.h>
#include <linux/amlogic/media/sound/aout_notify.h>

#include "sharebuffer.h"
#include "ddr_mngr.h"
#include "spdif.h"
#include "spdif_hw.h"
#include "earc.h"
#include "card.h"

struct samesrc_ops *samesrc_ops_table[SHAREBUFFER_SRC_NUM];

struct samesrc_ops *get_samesrc_ops(enum sharebuffer_srcs src)
{
	/* src is enum, but could be negative if cast from invalid value */
	if (src < 0 || src >= SHAREBUFFER_SRC_NUM)
		return NULL;

	return samesrc_ops_table[src];
}

int register_samesrc_ops(enum sharebuffer_srcs src, struct samesrc_ops *ops)
{
	/* enum may hold negative value, guard against underrun too */
	if (src < 0 || src >= SHAREBUFFER_SRC_NUM)
		return -EINVAL;

	samesrc_ops_table[src] = ops;
	return 0;
}

static int sharebuffer_spdifout_prepare(struct snd_pcm_substream *substream,
	struct frddr *fr, int spdif_id, int lane_i2s,
	enum aud_codec_types type, int separated)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	int bit_depth;
	struct iec958_chsts chsts = {0};
	struct aud_para aud_param;
	unsigned int l_src = 0;
	unsigned int cp_src = 0;
	unsigned int region_type = 0;

	if (!rtd) {
		pr_err("%s rtd is NULL\n", __func__);
		return -EINVAL;
	}

	pr_info("%s  get_hdmitx_audio_src(rtd->card):%d  spdif_id:%d\n", __func__,
		get_hdmitx_audio_src(rtd->card), spdif_id);
	/* switch TDM/mat to TDM/pcm, need to inform hdmitx to do prepare/reset action. */
	if (get_hdmitx_audio_src(rtd->card) == spdif_id) {
		/* to call hdmitx_audio_notify_callback of hdmitx_audio.c */
		notify_hdmitx_to_prepare(CONN_HDMITX_AUDIO);
	}
#ifdef CONFIG_AMLOGIC_DPTX
	if (get_dp_tx_audio_src(rtd->card) == spdif_id) {
		/* to call hdmitx_audio_notify_callback of hdmitx_audio.c */
		notify_hdmitx_to_prepare(CONN_DPTX_AUDIO_0);
	}
#endif
	memset(&aud_param, 0, sizeof(aud_param));

	if (!runtime) {
		pr_err("%s runtime is NULL\n", __func__);
		return -EINVAL;
	}

	bit_depth = snd_pcm_format_width(runtime->format);

	spdifout_samesource_set(spdif_id,
				aml_frddr_get_fifo_id(fr),
				bit_depth,
				runtime->channels,
				true,
				lane_i2s);

	l_src = get_spdif_source_l_config(spdif_id);
	cp_src = get_spdif_source_cp_config(spdif_id);
	region_type = get_spdif_region_type_config(spdif_id);
	/* check and set channel status */
	iec_get_channel_status_info(&chsts,
				    type, runtime->rate,
				    bit_depth,
				    l_src,
				    cp_src,
				    region_type);
	spdif_set_channel_status_info(&chsts, spdif_id);
	spdif_set_validity(0, spdif_id);

	/* for samesource case, always 2ch substream to hdmitx */
	aud_param.aud_src_if = AUD_SRC_IF_SPDIF;
	aud_param.rate = runtime->rate;
	aud_param.size = runtime->sample_bits;
	aud_param.chs = 2;
	aud_param.i2s_ch_mask = 0x1;

	/* notify hdmitx audio */
	if (get_hdmitx_audio_src(rtd->card) == spdif_id) {
		if (separated)
			enable_spdif_to_hdmitx_clk(true);
		enable_spdif_to_hdmitx_dat(false);
#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
		meson_tx_set_audio_mode(CONN_HDMITX_AUDIO, AOUT_EVENT_IEC_60958_PCM, &aud_param);
#endif
		enable_spdif_to_hdmitx_dat(true);
	}
#ifdef CONFIG_AMLOGIC_DPTX
	/* notify hdmitx audio */
	if (get_dp_tx_audio_src(rtd->card) == spdif_id) {
		if (separated)
			enable_spdif_to_dptx_clk(true);
		enable_spdif_to_dptx_dat(false);
#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
		meson_tx_set_audio_mode(CONN_DPTX_AUDIO_0, AOUT_EVENT_IEC_60958_PCM, &aud_param);
#endif
		enable_spdif_to_dptx_dat(true);
	}
#endif
	return 0;
}

static int sharebuffer_spdifout_free(struct snd_pcm_substream *substream,
	struct frddr *fr, int spdif_id)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	int bit_depth;

	if (!runtime) {
		pr_err("%s: runtime is NULL\n", __func__);
		return 0;
	}

	bit_depth = snd_pcm_format_width(runtime->format);

	/* spdif b is always on */
	if (spdif_id != 1)
		spdifout_samesource_set
			(spdif_id, aml_frddr_get_fifo_id(fr),
			 bit_depth, runtime->channels, false, 0);

	return 0;
}

static void sharebuffer_enable(int sel, bool enable, bool reenable)
{
	if (sel < SHAREBUFFER_TDMA) {
		pr_err("Not support same source\n");
		return;
	} else if (sel <= SHAREBUFFER_TDMC) {
		// TODO: same with tdm
	} else if (sel <= SHAREBUFFER_SPDIFB) {
		/* same source with spdif a/b */
		aml_spdifout_enable(sel - 3, enable, reenable);
	} else if (sel == SHAREBUFFER_EARCTX) {
#ifndef CONFIG_AMLOGIC_AUDIO_CUT
		aml_earctx_enable(enable);
#endif
	}
}

int sharebuffer_prepare(struct snd_pcm_substream *substream,
			void *pfrddr, int samesource_sel,
			int lane_i2s, enum aud_codec_types type, int share_lvl, int separated)
{
	struct frddr *fr = (struct frddr *)pfrddr;

	/* each module prepare, clocks and controls */
	if (samesource_sel < SHAREBUFFER_TDMA) {
		pr_err("Not support same source\n");
		return -EINVAL;
	} else if (samesource_sel <= SHAREBUFFER_TDMC) {
		// TODO: same with tdm
	} else if (samesource_sel <= SHAREBUFFER_SPDIFB) {
		/* same source with spdif a/b */
		sharebuffer_spdifout_prepare
		(substream, fr, samesource_sel - 3, lane_i2s, type, separated);
	} else if (samesource_sel == SHAREBUFFER_EARCTX) {
#ifndef CONFIG_AMLOGIC_AUDIO_CUT
		sharebuffer_earctx_prepare(substream, fr, type, lane_i2s);
#endif
	}

	/* frddr, share buffer, src_sel1 */
	aml_frddr_select_dst_ss(fr, samesource_sel, share_lvl, true);
	samesrc_ops_table[samesource_sel]->fr = fr;
	samesrc_ops_table[samesource_sel]->share_lvl = share_lvl;

	return 0;
}

int sharebuffer_free(struct snd_pcm_substream *substream,
	void *pfrddr, int samesource_sel, int share_lvl)
{
	struct frddr *fr = (struct frddr *)pfrddr;

	/* each module prepare, clocks and controls */
	if (samesource_sel < SHAREBUFFER_TDMA) {
		pr_err("Not support same source\n");
		return -EINVAL;
	} else if (samesource_sel <= SHAREBUFFER_TDMC) {
		// TODO: same with tdm
	} else if (samesource_sel <= SHAREBUFFER_SPDIFB) {
		/* same source with spdif a/b */
		sharebuffer_spdifout_free(substream, fr, samesource_sel - 3);
	} else if (samesource_sel == SHAREBUFFER_EARCTX) {
		//TODO: earxtx free
	}

	/* frddr, share buffer, src_sel1 */
	aml_frddr_select_dst_ss(fr, samesource_sel, share_lvl, false);

	return 0;
}

int sharebuffer_trigger(int cmd, int samesource_sel, bool reenable)
{
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		sharebuffer_enable(samesource_sel, true, reenable);
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		sharebuffer_enable(samesource_sel, false, reenable);
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

void sharebuffer_get_mclk_fs_ratio(int samesource_sel,
	int *pll_mclk_ratio, int *mclk_fs_ratio)
{
	if (samesource_sel < SHAREBUFFER_TDMA) {
		pr_err("Not support same source\n");
	} else if (samesource_sel <= SHAREBUFFER_TDMC) {
		// TODO: same with tdm
	} else if (samesource_sel <= SHAREBUFFER_SPDIFB) {
		/* spdif a/b */
		*pll_mclk_ratio = 4;
		*mclk_fs_ratio = 128;
	} else if (samesource_sel == SHAREBUFFER_EARCTX) {
		//TODO: earxtx
	}
}
