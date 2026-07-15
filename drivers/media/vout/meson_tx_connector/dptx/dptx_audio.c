// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/soundcard.h>
#include <linux/mutex.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/initval.h>
#include <sound/control.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_audio.h>
#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio_ops.h>
#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio.h>
#include "dptx_log.h"
#include "meson_tx_event_mgr.h"
#include "dptx_link.h"

static void dptx_audio_get_mn(struct dptx_common *tx_comm)
{
	u32 maud;
	u32 naud;
	u32 ats_interval;
	u32 lookup_code;
	u8 clk_mode;
	struct dptx_audio_config *aud_conf;
	struct aud_para *aud_para;
	u64 tmp;

	if (!tx_comm || !tx_comm->hw_comm)
		return;
	aud_conf = tx_comm->hw_comm->aud_conf;
	aud_para = tx_comm->base.aud_param;
	clk_mode = (aud_conf->clock_mode == 1) ? 0 : 1;

	if (!clk_mode) {
		switch (aud_para->rate) {
		case FS_32K:
			maud = 1024;
			break;
		case FS_44K1:
			maud = 784;
			break;
		case FS_48K:
			maud = 512;
			break;
		case FS_96K:
			maud = 1024;
			break;
		case FS_192K:
			maud = 2048;
			break;
		case FS_768K:
			maud = (aud_conf->link_rate == 1620) ? 318145 : 190887;
			break;
		default:
			DPTX_ERROR("audio: Not right aud_para rate\n");
			maud = 512;
			break;
		}
		lookup_code = (aud_conf->link_rate * 100) + (aud_conf->sample_rate / 1000);
		DPTX_DEBUG("audio: get MN lookup_code = %d\n", lookup_code);
		switch (lookup_code) {
		case 270048:
			naud = 5625;
			break;
		case 162048:
			naud = 3375;
			break;
		case 540048:
			naud = 2812;
			break;
		case 270044:
			naud = 9375;
			break;
		case 162044:
			naud = 5625;
			break;
		case 540044:
			naud = 18750;
			break;
		case 270032:
			naud = 16875;
			break;
		case 162032:
			naud = 10125;
			break;
		case 540032:
			naud = 33750;
			break;
		case 270096:
			naud = 5625;
			break;
		case 270192:
			naud = 5625;
			break;
		case 162096:
			naud = 3375;
			break;
		case 540096:
			naud = 2812;
			break;
		case 270384:
			naud = 65536;
			break;
		case 162384:
			naud = 65536;
			break;
		case 540384:
			naud = 131027;
			break;
		case 270768:
			naud = 131027;
			break;
		case 162768:
			naud = 131072;
			break;
		case 540768:
			naud = 262144;
			break;
		default:
			DPTX_ERROR("audio: Not right lookup_code\n");
			naud = 5625;
			break;
		}
		ats_interval = 0;
	} else {
		tmp = (u64)aud_conf->sample_rate * 512 * 32768;
		maud = div_u64(tmp, aud_conf->link_rate * 100);
		naud = 32768;
		ats_interval = 32768 / (aud_conf->link_rate);
	}
	aud_conf->maud = maud;
	aud_conf->naud = naud;
	aud_conf->ats_interval = ats_interval;
	DPTX_INFO("audio: maud=%d, naud=%d, ats_interval=%d\n", maud, naud, ats_interval);
}

/* here will build the necessary audio config data, such as link rate */
static int dptx_common_update_aud_conf(struct dptx_common *tx_comm,
	struct meson_tx_format_para *para)
{
	struct dptx_audio_config *aud_conf;
	struct aud_para *aud_para;

	if (!tx_comm || !para)
		return -EINVAL;

	aud_conf = tx_comm->hw_comm->aud_conf;
	aud_para = tx_comm->base.aud_param;

	/* dptx audio interface */
	if (aud_para->aud_src_if == 1)
		aud_conf->audio_interface = DP_AUDIO_IF_I2S;
	else
		aud_conf->audio_interface = DP_AUDIO_IF_SPDIF;

	/* dptx audio number_of_channels*/
	aud_conf->number_of_channels = aud_para->chs;

	if (!tx_comm->link_train || !tx_comm->link_train->link_cfg)
		return -EINVAL;
	/* dptx audio link rate */
	aud_conf->link_rate = tx_comm->link_train->link_cfg->curr.link_rate * 270;
	DPTX_INFO("audio: link_rate=%d\n",  aud_conf->link_rate);

	/* dptx audio M/N */
	dptx_audio_get_mn(tx_comm);

	aud_conf->timing = &para->timing;
	aud_conf->vc_id = para->vc_id;
	aud_conf->type = aud_para->type;
	memcpy(aud_conf->status, aud_para->status, sizeof(aud_para->status));
	return 0;
}

static int dptx_set_audio_mode(int id, unsigned long cmd, void *para)
{
	struct dptx_common *tx_comm;
	struct meson_tx_audio *tx_aud;
	struct aud_para *aud_param = (struct aud_para *)para;
	u32 arg;
	int ret;
	enum meson_audio_fs n_rate;
	enum meson_audio_sampsize n_size;
	int i;

	if (id != CONN_DPTX_AUDIO_0)
		return -1;

	/* step1, get audio para */
	tx_aud = meson_tx_get_audio_tx(id);
	if (!tx_aud) {
		DPTX_INFO("audio: Failed to get audio tx for id %d\n", id);
		return -1;
	}
	tx_comm = (struct dptx_common *)tx_aud->inst_data;
	if (!tx_comm) {
		DPTX_INFO("audio: Invalid inst_data in audio tx\n");
		return -1;
	}

	if (aud_param->prepare) {
		arg = DISABLE_AUDIO_ACR;
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_ACR_CTRL, (void *)&arg, NULL);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_PREPARE, NULL, NULL);
		aud_param->type = CT_PREPARE;
		DPTX_INFO("audio: prepare\n");
		return 0;
	}
	DPTX_INFO("audio: type:%lu rate:%d size:%d chs:%d i2s_ch_mask:%d aud_src_if:%d\n",
		cmd, aud_param->rate, aud_param->size, aud_param->chs,
		aud_param->i2s_ch_mask, aud_param->aud_src_if);
	n_rate = aud_samp_rate_map(aud_param->rate);
	n_size = aud_size_map(aud_param->size);
	tx_comm->base.aud_param->rate = n_rate;
	tx_comm->base.aud_param->type = cmd;
	tx_comm->base.aud_param->size = n_size;
	tx_comm->base.aud_param->chs = aud_param->chs;
	tx_comm->base.aud_param->aud_src_if = aud_param->aud_src_if;
	tx_comm->base.aud_param->i2s_ch_mask = aud_param->i2s_ch_mask;
	/* channel status */
	memcpy(tx_comm->base.aud_param->status, aud_param->status, sizeof(aud_param->status));
	for (i = 0; i < 5; i++)
		DPTX_DEBUG("audio: channel status[%d] = 0x%x\n", i, aud_param->status[i]);

	/* step2, build hw para with audio para */
	/* dptx audio sample rate: hw config use rate like 48000 */
	tx_comm->hw_comm->aud_conf->sample_rate = aud_param->rate;
	ret = dptx_common_update_aud_conf(tx_comm, &tx_comm->base.sw_fmt_para);
	if (ret < 0) {
		DPTX_ERROR("audio: build format para fail!!!\n");
		return 0;
	}

	/* step3, hw config with hw para */
	dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_SET_MODE, NULL, NULL);
	meson_tx_tracer_write_event(tx_comm->base.tx_tracer, TX_AUDIO_MODE_SETTING);

	/* setp4, enable/disable audio */
	dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_MUTE_OP,
			(void *)&tx_comm->base.aud_param->aud_output_en, NULL);
	return 0;
}

static void dptx_mute_audio(int id, unsigned int flag)
{
	struct meson_tx_audio *tx_aud;
	struct dptx_common *tx_comm;

	if (id != CONN_DPTX_AUDIO_0)
		return;

	tx_aud = meson_tx_get_audio_tx(id);
	if (!tx_aud) {
		DPTX_ERROR("audio: mute_audio fail!!!\n");
		return;
	}
	tx_comm = (struct dptx_common *)tx_aud->inst_data;

	dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_MUTE_OP, (void *)&flag, NULL);
	/* note the audio mute status */
	tx_comm->base.aud_param->aud_output_en = !!flag;
}

/* use sw value */
static int dptx_get_audio_status(int id)
{
	struct meson_tx_audio *tx_aud;
	struct dptx_common *tx_comm;

	if (id != CONN_DPTX_AUDIO_0)
		return -1;

	tx_aud = meson_tx_get_audio_tx(id);
	if (!tx_aud) {
		DPTX_ERROR("audio: get audio status fail!!!\n");
		return 0;
	}
	tx_comm = (struct dptx_common *)tx_aud->inst_data;
	DPTX_INFO("audio: get status = %d\n", tx_comm->base.aud_param->aud_output_en);

	return !!tx_comm->base.aud_param->aud_output_en;
}

static struct meson_tx_audio_ops dptx_aud_ops = {
	.set_audio_mode = dptx_set_audio_mode,
	.mute_audio = dptx_mute_audio,
	.get_audio_status = dptx_get_audio_status,
};

void dptx_audio_init(struct dptx_common *tx_comm)
{
	bool audio_en;

	if (!tx_comm || !tx_comm->hw_comm)
		return;

	tx_comm->base.tx_aud = kmalloc(sizeof(*tx_comm->base.tx_aud), GFP_KERNEL);
	if (!tx_comm->base.tx_aud) {
		DPTX_ERROR("audio: malloc base.tx_aud memory failed\n");
		goto err_tx_aud;
	}
	memset(tx_comm->base.tx_aud, 0, sizeof(*tx_comm->base.tx_aud));

	tx_comm->base.aud_param = kmalloc(sizeof(*tx_comm->base.aud_param), GFP_KERNEL);
	if (!tx_comm->base.aud_param) {
		DPTX_ERROR("audio: malloc base.aud_param memory failed\n");
		goto err_aud_param;
	}
	memset(tx_comm->base.aud_param, 0, sizeof(*tx_comm->base.aud_param));

	tx_comm->hw_comm->aud_conf = kmalloc(sizeof(*tx_comm->hw_comm->aud_conf), GFP_KERNEL);
	if (!tx_comm->hw_comm->aud_conf) {
		DPTX_ERROR("audio: malloc hw_comm->aud_conf memory failed\n");
		goto err_aud_conf;
	}
	memset(tx_comm->hw_comm->aud_conf, 0, sizeof(*tx_comm->hw_comm->aud_conf));

	tx_comm->base.tx_aud->ops = &dptx_aud_ops;
	meson_tx_audio_register(tx_comm->base.tx_aud, tx_comm, CONN_DPTX_AUDIO_0);
	mutex_init(&tx_comm->hw_comm->aud_mutex);
	/* default use audio mute mode ALL_MUTE */
	tx_comm->hw_comm->mute_mode = ALL_MUTE;
	/* default use audio clk mode 0 */
	tx_comm->hw_comm->aud_conf->clock_mode = 0;
	dptx_audio_hw_init(tx_comm->hw_comm);

	/*default 48k pcm 2ch mode */
	audio_en = dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_GET_UBOOT_ST, NULL, NULL);
	if (audio_en) {
		tx_comm->base.aud_param->rate = FS_48K;
		tx_comm->base.aud_param->type = CT_PCM;
		tx_comm->base.aud_param->size = SS_16BITS;
		tx_comm->base.aud_param->chs = 2;
	}
	tx_comm->base.aud_param->aud_src_if = 1;
	/* default audio clock  ON */
	tx_comm->base.aud_param->aud_output_en = 1;
	DPTX_INFO("audio: dptx audio init\n");
	return;

err_aud_conf:
	kfree(tx_comm->base.aud_param);
err_aud_param:
	kfree(tx_comm->base.tx_aud);
err_tx_aud:
	return;
}

/* only dptx set video mode and use the api */
void dptx_set_audio(struct dptx_common *tx_comm)
{
	int ret;

	/* step2, build hw para with audio para */
	ret = dptx_common_update_aud_conf(tx_comm, &tx_comm->base.sw_fmt_para);
	if (ret < 0) {
		DPTX_ERROR("audio: build format para fail!!!\n");
		return;
	}

	/* step3, hw config with hw para */
	dptx_hw_cntl(tx_comm->base.tx_hw_base, AUDIO_SET_MODE, NULL, NULL);
	DPTX_INFO("audio: switch video and set dptx audio\n");
}
