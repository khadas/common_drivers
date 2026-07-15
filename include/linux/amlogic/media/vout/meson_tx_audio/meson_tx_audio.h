/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_AUDIO_H__
#define __MESON_TX_AUDIO_H__
#include <dt-bindings/display/meson-conn-ids.h>
#include <linux/amlogic/media/sound/aout_notify.h>
#include <linux/amlogic/media/sound/hdmi_earc.h>

#define DTS_HD_MA               (0x1 << 8)
#define CT_DOLBY_D              CT_DD_P

/*
 * Sampling Freq Fs:
 * 0 - Refer to Stream Header;
 * 1 - 32KHz;
 * 2 - 44.1KHz;
 * 3 - 48KHz;
 * 4 - 88.2KHz...
 */
enum meson_audio_fs {
	FS_REFER_TO_STREAM = 0,
	FS_32K = 1,
	FS_44K1 = 2,
	FS_48K = 3,
	FS_88K2 = 4,
	FS_96K = 5,
	FS_176K4 = 6,
	FS_192K = 7,
	FS_768K = 8,
	FS_MAX,
};

/* HDMI Audio Parameters */
/* Refer to CEA-861-D Page 88 */
enum meson_audio_type {
	CT_REFER_TO_STREAM = 0,
	CT_PCM,
	/* DD */
	CT_AC_3,
	CT_MPEG1,
	CT_MP3,
	CT_MPEG2,
	CT_AAC,
	CT_DTS,
	CT_ATRAC,
	CT_ONE_BIT_AUDIO,
	/* DD+ */
	CT_DD_P,
	CT_DTS_HD,
	/* TrueHD */
	CT_MAT,
	CT_DST,
	CT_WMA,
	/* Audio Coding Extension Type */
	CT_CXT = 0xf,
	CT_DTS_HD_MA = CT_DTS_HD + (DTS_HD_MA),
	CT_MAX,
	/* prepare for audio mode switching */
	CT_PREPARE,
};

enum meson_audio_chnnum {
	CC_REFER_TO_STREAM = 0,
	CC_2CH,
	CC_3CH,
	CC_4CH,
	CC_5CH,
	CC_6CH,
	CC_7CH,
	CC_8CH,
	CC_MAX_CH
};

enum meson_audio_sampsize {
	SS_REFER_TO_STREAM = 0,
	SS_16BITS,
	SS_20BITS,
	SS_24BITS,
	SS_MAX
};

enum meson_audio_source_if {
	AUD_SRC_IF_SPDIF = 0,
	AUD_SRC_IF_I2S,
	/* for T7 only */
	AUD_SRC_IF_TDM,
};

/* should sync with sound/soc */
struct aud_para {
	/* when prepare is true, mute tx audio sample */
	bool prepare;

	/*
	 * below parameters will be compared with the previous setting
	 * if different, then call audio HW setting
	 */
	enum meson_audio_type type;
	enum meson_audio_fs rate;
	enum meson_audio_sampsize size;
	enum meson_audio_chnnum chs;
	u8 i2s_ch_mask;
	/* 0: spdif 1: i2s */
	enum meson_audio_source_if aud_src_if;

	/* AES/IEC958 channel status bits */
	unsigned char status[24];
	/*
	 * aud_output_i2s_ch: bit[3:0] ch_msk  bit[7:4] ch_num
	 * configure for I2S: 8ch in, 2ch out
	 * 0: default setting  1:ch0/1  2:ch2/3  3:ch4/5  4:ch6/7
	 */
	u8 aud_output_i2s_ch;
	bool fifo_rst;
	/* 0, off; 1, on */
	bool aud_output_en;
	bool aud_notify_update;
};

struct rate_map_fs {
	unsigned int rate;
	enum meson_audio_fs fs;
};

static const struct rate_map_fs map_fs[] = {
	{0, FS_REFER_TO_STREAM},
	{32000, FS_32K},
	{44100, FS_44K1},
	{48000, FS_48K},
	{88200, FS_88K2},
	{96000, FS_96K},
	{176400, FS_176K4},
	{192000, FS_192K},
};

struct size_map {
	unsigned int sample_bits;
	enum meson_audio_sampsize ss;
};

static const struct size_map aud_size_map_ss[] = {
	{0,	 SS_REFER_TO_STREAM},
	{16,	SS_16BITS},
	{20,	SS_20BITS},
	{24,	SS_24BITS},
	/* max is 24bits */
	{32,	SS_24BITS},
};

enum meson_audio_fs aud_samp_rate_map(u32 rate);
enum meson_audio_sampsize aud_size_map(u32 bits);

#if IS_ENABLED(CONFIG_AMLOGIC_MESON_TX_AUDIO)
/* for eARC driver register */
int meson_tx_register_earc_hpd_cb(int id, void (*hpd_callback)(bool hpd));
int meson_tx_unregister_earc_hpd_cb(int id);
/* for sound/audio driver to unfiy the ops API */
int meson_tx_set_audio_mode(int id, unsigned long cmd, void *param);
void meson_tx_mute_audio(int id, unsigned int mute);
int meson_tx_get_audio_status(int id);
void meson_tx_earc_hpd_process(int id);
#else
static inline int meson_tx_register_earc_hpd_cb(int id, void (*hpd_callback)(bool hpd))
{
	return -1;
}

static inline int meson_tx_unregister_earc_hpd_cb(int id)
{
	return -1;
}

static inline int meson_tx_set_audio_mode(int id, unsigned long cmd, void *param)
{
	return -1;
}

static inline void meson_tx_mute_audio(int id, unsigned int mute)
{
}

static inline int meson_tx_get_audio_status(int id)
{
	return -1;
}

static inline void meson_tx_earc_hpd_process(int id)
{
}

#endif
#endif
