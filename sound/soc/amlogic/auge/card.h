/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __AML_CARD_H_
#define __AML_CARD_H_

#include <sound/soc.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include "jack_detect.h"
#include "card_utils.h"
#include "../common/iec_info.h"

enum hdmitx_src {
	HDMITX_SRC_SPDIF,
	HDMITX_SRC_SPDIF_B,
	HDMITX_SRC_TDM_A,
	HDMITX_SRC_TDM_B,
	HDMITX_SRC_TDM_C,
	HDMITX_SRC_NUM
};

/*the same as "AUDIO HAL FORMAT" in audiohal*/
enum audio_hal_format {
	TYPE_PCM = 0,
	TYPE_DTS_EXPRESS = 1,
	TYPE_AC3 = 2,
	TYPE_DTS = 3,
	TYPE_EAC3 = 4,
	TYPE_DTS_HD = 5,
	TYPE_MULTI_PCM = 6,
	TYPE_TRUE_HD = 7,
	TYPE_DTS_HD_MA = 8,
	TYPE_PCM_HIGH_SR = 9,
	TYPE_AC4 = 10,
	TYPE_MAT = 11,
	TYPE_DDP_ATMOS = 12,
	TYPE_TRUE_HD_ATMOS = 13,
	TYPE_MAT_ATMOS = 14,
	TYPE_AC4_ATMOS = 15,
	TYPE_DTS_HP = 16,
	TYPE_DDP_ATMOS_PROMPT_ON_ATMOS = 17,
	TYPE_TRUE_HD_ATMOS_PROMPT_ON_ATMOS = 18,
	TYPE_MAT_ATMOS_PROMPT_ON_ATMOS = 19,
	TYPE_AC4_ATMOS_PROMPT_ON_ATMOS = 20,
	TYPE_AAC  = 21,
	TYPE_HEAAC = 22,
	TYPE_DTSX = 23,
	TYPE_MPEGH = 24,
	TYPE_MPEGH_ASI_UPDATE = 25,
	TYPE_MPEGH_CLOSE = 26,
	TYPE_NOT_SUPPORT = 27,
};

#ifdef CONFIG_AMLOGIC_AUDIO_CUT
enum audio_digital_mode {
	AML_HAL_PCM = 0,
	AML_HAL_DD = 1,
	AML_HAL_AUTO = 2,
	AML_HAL_BYPASS = 3,
	AML_HAL_DDP = 4,
};

enum audio_output_select {
	CVBS_OUTPUT = 0,
	HDMI_OUTPUT = 1,
	SPDIF_OUTPUT = 2,
};
#endif

#define aml_priv_to_dev(priv) ((priv)->snd_card.dev)
#define aml_priv_to_link(priv, i) ((priv)->snd_card.dai_link + (i))
#define aml_priv_to_props(priv, i) ((priv)->dai_props + (i))
#define aml_card_to_priv(card) container_of(card, struct aml_card_data, snd_card)

#define DAI	"sound-dai"
#define CELL	"#sound-dai-cells"
#define PREFIX	"aml-audio-card,"

struct aml_dai_props {
	const char *suffix_name;
	struct aml_dai cpu_dai;
	struct aml_dai codec_dai;

	struct snd_soc_dai_link_component cpus;
	struct snd_soc_dai_link_component codecs;
	struct snd_soc_dai_link_component platforms;
	unsigned int mclk_fs;
};

struct aml_card_data {
	struct snd_soc_card snd_card;
	struct aml_dai_props *dai_props;
	unsigned int mclk_fs;
	struct snd_soc_dai_link *dai_link;
	struct gpio_desc *spk_mute;
	bool spk_mute_flag;
	struct gpio_desc *avout_mute_desc;

	struct jack_dev_item jack_devs[JACK_DEV_NUM_MAX];
	struct timer_list timer;
	struct work_struct work;

	struct work_struct init_work;
	bool av_mute_enable;
	int irq_exception64;
	enum audio_hal_format hal_fmt;
	enum aud_codec_types hdmi_audio_type;
	enum hdmitx_src hdmitx_src;
	int i2s_to_hdmitx_mask;
#ifdef CONFIG_AMLOGIC_DPTX
	enum aud_codec_types dp_audio_type;
	enum hdmitx_src dp_tx_src;
	int i2s_to_dp_tx_mask;
#endif

	int ai_sort_ret;
#ifdef CONFIG_AMLOGIC_AUDIO_CUT
	enum audio_digital_mode dgt_mod;
	int drc_control;
	enum audio_output_select output_sel;
#endif
	struct task_struct *thread;
	int gpio_set_flag;
	int multi_codec;
	wait_queue_head_t wq;
	int suspend_flag;
	bool spk_mute_enable;
	int hp_mute_flag;
#ifdef CONFIG_AMLOGIC_MODIFY
	struct notifier_block notifier;
#endif
	struct iio_channel *mic_ch;

};

struct aml_card_info {
	const char *name;
	const char *card;
	const char *codec;
	const char *platform;

	unsigned int daifmt;
	struct aml_dai cpu_dai;
	struct aml_dai codec_dai;
};

enum hdmitx_src get_hdmitx_audio_src(struct snd_soc_card *card);
enum aud_codec_types get_i2s2hdmitx_audio_format(struct snd_soc_card *card);
int get_hdmitx_i2s_mask(struct snd_soc_card *card);
#ifdef CONFIG_AMLOGIC_DPTX
enum aud_codec_types get_i2s2dptx_audio_format(struct snd_soc_card *card);
enum hdmitx_src get_dp_tx_audio_src(struct snd_soc_card *card);
int get_dptx_i2s_mask(struct snd_soc_card *card);
#endif
#endif /* __AML_CARD_H_ */
