// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include "dptx_log.h"
#include <dpcd_reg.h>
#include "dptx_hw.h"
#include "dptx20_reg.h"
#include "dptx_infoframe.h"
#include <linux/amlogic/media/vout/hdmitx_common/hdmitx.h>

#define AUDIO_EN_MASK_VALID   0x7f1 /* mask Valid bit */
#define AUDIO_EN_DEFAULT      0x7f9

static void dptx_audio_infoframe_send(struct dptx_hw_common *hw_comm)
{
	u8 vc_id;
	struct audio_infoframe *info = NULL;
	struct dptx_audio_config *aud_conf;

	if (!hw_comm)
		return;

	aud_conf = hw_comm->aud_conf;

	if (!aud_conf) {
		DPTX_ERROR("aud_conf is NULL\n");
		return;
	}

	vc_id = aud_conf->vc_id;

	info = kzalloc(sizeof(*info), GFP_KERNEL);
	if (!info) {
		DPTX_ERROR("Allocate mem fail!!!\n");
		return;
	}

	memset(info, 0, sizeof(*info));
	info->type = INFOFRAME_TYPE_AUDIO;
	info->channels = aud_conf->number_of_channels;
	info->version = 1;
	info->length = AUDIO_INFOFRAME_SIZE;
	/* Refer to Stream Header  */
	info->coding_type = AUDIO_CODING_TYPE_STREAM;
	info->sample_frequency = AUDIO_SAMPLE_FREQUENCY_STREAM;
	info->sample_size = AUDIO_SAMPLE_SIZE_STREAM;

	switch (aud_conf->type) {
	case CT_MAT:
	case CT_DTS_HD_MA:
		/* CC: 8ch, copy from hdmitx20 */
		/* info->channels = 7 + 1; */
		info->channel_allocation = 0x13;
		break;
	case CT_PCM:
		/* Refer to CEA861-D P90, only even channels */
		switch (aud_conf->number_of_channels) {
		case 2:
			info->channel_allocation = 0;
			break;
		case 4:
			info->channel_allocation = 0x3;
			break;
		case 6:
			info->channel_allocation = 0xb;
			break;
		case 8:
			info->channel_allocation = 0x13;
			break;
		default:
			break;
		}
		break;
	case CT_DTS:
	case CT_DTS_HD:
	default:
		info->channel_allocation = 0;
		break;
	}
	dptx_audio_infoframe_set(hw_comm, vc_id, info);
	kfree(info);
}

static void config_spdif_for(struct dptx_hw_common *hw_comm)
{
	u8 vc_id;
	u32 spdif_clock_count = 0;
	u32 sample_rate, divisor;
	struct dptx_audio_config *aud_conf;

	if (!hw_comm)
		return;

	aud_conf = hw_comm->aud_conf;
	if (!aud_conf) {
		DPTX_ERROR("aud_conf is NULL, skip spdif config\n");
		return;
	}

	vc_id = aud_conf->vc_id;
	sample_rate = aud_conf->sample_rate;

	divisor = 128 * sample_rate / 1000;
	/* divisor can not be zero */
	if (divisor)
		spdif_clock_count = 200 * 1000 / divisor;
	else
		DPTX_ERROR("Not right sample rate and divisor\n");
	DPTX_INFO("sample_rate=%d, divisor=%d, spdif_clock_count=%d\n",
			sample_rate, divisor, spdif_clock_count);
	dptx20_reg_write(hw_comm, CORE_LEVEL,
		dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_SPDIF_CLOCK_COUNT), spdif_clock_count);
}

static void config_tdmin_for_tdm(struct dptx_hw_common *hw_comm)
{
}

static void config_tdmin_for_i2s(struct dptx_hw_common *hw_comm)
{
}

static void dptx_audio_set_interface(struct dptx_hw_common *hw_comm)
{
	u8 vc_id;
	struct dptx_audio_config *aud_conf;
	u32 data = 0;

	if (!hw_comm)
		return;

	aud_conf = hw_comm->aud_conf;
	if (!aud_conf) {
		DPTX_ERROR("audio: aud_conf is NULL\n");
		return;
	}
	vc_id = aud_conf->vc_id;
	switch (aud_conf->audio_interface) {
	case DP_AUDIO_IF_I2S:
		dptx20_reg_write(hw_comm, CORE_LEVEL,
				dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_INPUT_SELECT), data);
		break;
	case DP_AUDIO_IF_SPDIF:
		data |= BIT(0);
		data |= BIT(1);
		if (aud_conf->number_of_channels == 8)
			data |= BIT(3);
		DPTX_INFO("audio: set_interface spdif data = %d\n", data);
		dptx20_reg_write(hw_comm, CORE_LEVEL,
				dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_INPUT_SELECT), data);
		config_spdif_for(hw_comm);
		break;
	case DP_AUDIO_IF_I2S_TDM:
		//for new feture
		config_tdmin_for_tdm(hw_comm);
		config_tdmin_for_i2s(hw_comm);
		break;
	default:
		DPTX_ERROR("audio: Not support audio interface mode\n");
		break;
	}
}

static void dptx_set_sdp_window(struct dptx_hw_common *hw_comm)
{
	u32 hblank = 0;
	u8 vc_id;
	u32 link_rate = 0;

	if (!hw_comm || !hw_comm->aud_conf || !hw_comm->aud_conf->timing)
		return;

	vc_id = hw_comm->aud_conf->vc_id;
	link_rate = hw_comm->aud_conf->link_rate;

	hblank = hw_comm->aud_conf->timing->h_blank;
	/* hblank need multiply 1000 and 100 for calculate */
	hblank = (hblank * 1000 * 100) / hw_comm->aud_conf->timing->pixel_freq;
	hblank = ((hblank * link_rate) / (40 * 100));

	/* multiply by 0.9 */
	hblank *= 900;
	hblank /= 1000;

	dptx20_reg_write(hw_comm, CORE_LEVEL,
		dptx20_hw_calc_mst_reg(vc_id, DPTX20_SRCX_SECONDARY_DATA_WINDOW), hblank);
	DPTX_DEBUG("%s[%d]hblank=%d\n", __func__, __LINE__, hblank);
}

static void dptx_audio_set_timing(struct dptx_hw_common *hw_comm)
{
	u8 vc_id;
	struct dptx_audio_config *aud_conf;

	if (!hw_comm || !hw_comm->aud_conf) {
		DPTX_ERROR("aud_conf is NULL\n");
		return;
	}

	aud_conf = hw_comm->aud_conf;
	vc_id = aud_conf->vc_id;

	/* one Audio Time-stamp every video frame */
	dptx20_reg_write(hw_comm, CORE_LEVEL,
		dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_TIMESTAMP_INTERVAL), 0);
	/* atuo mode, need't config m/n */
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_CLOCK_MODE), 0x0, 0, 1);
	if (aud_conf->audio_interface == DP_AUDIO_IF_SPDIF) {
		dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_CLOCK_MODE), 0x1, 20, 1);
		dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_CLOCK_MODE), 0x80, 8, 8);
	} else {
		dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_CLOCK_MODE), 0x0, 20, 1);
		dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_CLOCK_MODE), 0x0, 8, 8);
	}
}

static void dptx_audio_setup(struct dptx_hw_common *hw_comm)
{
	struct dptx_audio_config *aud_conf;
	u8 vc_id;
	u32 channel_map, number_of_channels;
	u8 data;
	u32 val;

	if (!hw_comm)
		return;

	aud_conf = hw_comm->aud_conf;
	/* aud_conf may be NULL before audio configuration, guard it */
	if (!aud_conf) {
		DPTX_ERROR("aud_conf is NULL, skip audio sdp enable\n");
		return;
	}
	vc_id = aud_conf->vc_id;
	channel_map = 0x87654321;
	number_of_channels = aud_conf->number_of_channels;

	dptx20_reg_write(hw_comm, CORE_LEVEL,
		dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_CHANNEL_COUNT), number_of_channels);
	dptx20_reg_write(hw_comm, CORE_LEVEL,
		dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_CHANNEL_MAP), channel_map);
	dptx_set_sdp_window(hw_comm);

	/* i2s need set channel status */
	if (aud_conf->audio_interface == DP_AUDIO_IF_I2S) {
		/*
		 * channel status byte0 bit[1]: i_source_format bit[3]
		 * channel status byte0 bit[5:3]: i_source_format bit[2:0]
		 * channel status byte2 bit[3:0]: i_source_format bit[7:4]
		 */
		data = 0;
		data |= (((aud_conf->status[0] >> 1) & 0x1) << 3);
		data |= ((aud_conf->status[0] >> 3) & 0x7);
		data |= ((aud_conf->status[2] & 0xf) << 4);
		dptx20_reg_write(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_CS_SOURCE_FORMAT), data);
		/* channel status byte1: category_code */
		data = aud_conf->status[1];
		dptx20_reg_write(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_CS_CATEGORY_CODE), data);
		/* channel status byte3: Sampling frequency, Clock accuracy */
		data = aud_conf->status[3];
		dptx20_reg_write(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_CS_FREQ_CLOCK_ACCURACY), data);
		/* channel status byte4: Word length, Original sampling frequency */
		data = aud_conf->status[4];
		dptx20_reg_write(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_CS_LENGTH_ORIG_FREQ), data);
		/*
		 * channel status byte0 bit[2]: i_copyright bit[0]
		 * channel status byte5 bit[1:0]: i_copyright bit[2:1]
		 */
		data = 0;
		data |= ((aud_conf->status[0] >> 2) & 0x1);
		data |= ((aud_conf->status[5] & 0x3) << 1);
		dptx20_reg_write(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_CS_COPYRIGHT), data);
	}
	dptx_audio_set_timing(hw_comm);

	if (aud_conf->dptx_policy & MESON_DPTX_CTS_MODE)
		val = AUDIO_EN_MASK_VALID;
	else
		val = AUDIO_EN_DEFAULT;
	dptx20_reg_write(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_ENABLE), val);

	/* bit2=1, audio data 32bit select MSB 24bit */
	dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_INPUT_SELECT), 0x1, 2, 1);
}

/*
 * audio_mute_op for audio mute/unmute dptx
 * flag:
 * 0x00		audio mute
 * 0x01		audio unmute
 */
void dptx_audio_mute(struct dptx_hw_common *hw_comm, bool flag)
{
	u8 vc_id;

	if (!hw_comm || !hw_comm->aud_conf)
		return;

	vc_id = hw_comm->aud_conf->vc_id;
	mutex_lock(&hw_comm->aud_mutex);
	if (flag == AUD_MUTE) {
		switch (hw_comm->mute_mode) {
		case PAYLOAD_MUTE:
			break;
		case ALL_MUTE:
		default:
			dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
				dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_ENABLE), 0x6, 0, 3);
			break;
		}
	} else {
		switch (hw_comm->mute_mode) {
		case PAYLOAD_MUTE:
			break;
		case ALL_MUTE:
		default:
			dptx20_set_reg_bits(hw_comm, CORE_LEVEL,
				dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_ENABLE), 0x1, 0, 3);
			break;
		}
	}
	DPTX_INFO("audio: state %s\n", flag == 0 ? "AUDIO_MUTE" : "AUDIO_UNMUTE");
	mutex_unlock(&hw_comm->aud_mutex);
}

void dptx_audio_set_mode(struct dptx_hw_common *hw_comm)
{
	u8 vc_id;

	if (!hw_comm || !hw_comm->aud_conf)
		return;

	vc_id = hw_comm->aud_conf->vc_id;
	dptx_audio_set_interface(hw_comm);
	dptx_audio_setup(hw_comm);
	dptx_audio_infoframe_send(hw_comm);
}

bool dptx_uboot_audio_en(struct dptx_hw_common *hw_comm)
{
	u8 vc_id;
	u32 en;

	if (!hw_comm || !hw_comm->aud_conf)
		return 0;

	vc_id = hw_comm->aud_conf->vc_id;
	en = dptx20_reg_read(hw_comm, CORE_LEVEL,
			dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_AUDIO_ENABLE));
	return !!(en & BIT(1));
}
