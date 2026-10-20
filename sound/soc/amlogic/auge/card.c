// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

//#define DEBUG
#include <linux/clk.h>
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/string.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <sound/jack.h>
#include <sound/soc.h>
#include <sound/soc-dai.h>
#include <sound/control.h>
#include <linux/gpio.h>
#include <linux/iio/consumer.h>
#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
#include <linux/amlogic/pm.h>
#endif
#include "card.h"
#include "jack_detect.h"

#include "effects.h"
#include "iomap.h"
#include "regs.h"
#include "misc.h"
#include "audio_uevent.h"
#include "audio_controller.h"
#include "tdm_hw.h"
#include "spdif_hw.h"
#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
#include <linux/amlogic/media/video_sink/video.h>
#endif
#include <linux/amlogic/gpiolib.h>
#include <linux/kthread.h>
#ifdef CONFIG_AMLOGIC_MODIFY
#include <linux/panic_notifier.h>
#include <linux/notifier.h>
#endif
#include "sound_init.h"
#include "pcm_status_sysfs.h"

/*the same as audio hal type define!*/
static const char * const audio_format[] = {
	"PCM",
	"DTS_EXPRESS",
	"DOLBY_DIGITAL",
	"DTS",
	"DOLBY_DIGITAL_PLUS",
	"DTS_HD",
	"MULTI_CHANNEL PCM",
	"DOLBY_TRUEHD",
	"DTS_HD_MA",
	"HIFI PCM",
	"DOLBY_AC4",
	"DOLBY_MAT",
	"DOLBY_DDP_ATMOS",
	"DOLBY_THD_ATMOS",
	"DOLBY_MAT_ATMOS",
	"DOLBY_AC4_ATMOS",
	"DTS_HP",
	"DOLBY_DDP_ATMOS_PROMPT_ON_ATMOS",
	"DOLBY_THD_ATMOS_PROMPT_ON_ATMOS",
	"DOLBY_MAT_ATMOS_PROMPT_ON_ATMOS",
	"DOLBY_AC4_ATMOS_PROMPT_ON_ATMOS",
	"AAC",
	"HEAAC",
	"DTSX",
	"MPEGH",
	"MPEGH_ASI_UPDATE",
	"MPEGH_CLOSE",
	"NOT_SUPPORT",
};

#ifdef CONFIG_AMLOGIC_AUDIO_CUT
static const char * const digital_mode[] = {
	"AML_HAL_PCM",
	"AML_HAL_DD",
	"AML_HAL_AUTO",
	"AML_HAL_BYPASS",
	"AML_HAL_DDP",
};

static const char * const audio_output[] = {
	"CVBS",
	"HDMI",
	"SPDIF",
};
#endif

enum hdmitx_src get_hdmitx_audio_src(struct snd_soc_card *card)
{
	struct aml_card_data *priv = aml_card_to_priv(card);

	return priv->hdmitx_src;
}

enum aud_codec_types get_i2s2hdmitx_audio_format(struct snd_soc_card *card)
{
	struct aml_card_data *priv = aml_card_to_priv(card);

	return priv->hdmi_audio_type;
}

int get_hdmitx_i2s_mask(struct snd_soc_card *card)
{
	struct aml_card_data *priv = aml_card_to_priv(card);

	return priv->i2s_to_hdmitx_mask;
}

#ifdef CONFIG_AMLOGIC_DPTX
enum aud_codec_types get_i2s2dptx_audio_format(struct snd_soc_card *card)
{
	struct aml_card_data *priv = aml_card_to_priv(card);

	return priv->hdmi_audio_type;
}

enum hdmitx_src get_dp_tx_audio_src(struct snd_soc_card *card)
{
	struct aml_card_data *priv = aml_card_to_priv(card);

	return priv->dp_tx_src;
}

int get_dptx_i2s_mask(struct snd_soc_card *card)
{
	struct aml_card_data *priv = aml_card_to_priv(card);

	return priv->i2s_to_dp_tx_mask;
}
#endif

static const struct soc_enum audio_hal_format_enum =
	SOC_ENUM_SINGLE(SND_SOC_NOPM, 0, ARRAY_SIZE(audio_format),
			audio_format);

#ifdef CONFIG_AMLOGIC_AUDIO_CUT
static const struct soc_enum audio_digital_mode_enum =
	SOC_ENUM_SINGLE(SND_SOC_NOPM, 0, ARRAY_SIZE(digital_mode),
			digital_mode);
static const struct soc_enum audio_output_select_enum =
	SOC_ENUM_SINGLE(SND_SOC_NOPM, 0, ARRAY_SIZE(audio_output),
			audio_output);
#endif

static int aml_audio_hal_format_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	ucontrol->value.integer.value[0] = p_aml_audio->hal_fmt;

	return 0;
}

static int aml_audio_hal_format_set_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;
	int hal_format = ucontrol->value.integer.value[0];
	struct snd_card *snd;

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	snd = card->snd_card;
	if (!snd)
		return 0;
	if (!p_aml_audio)
		return 0;
	audio_send_uevent(snd->ctl_dev, AUDIO_SPDIF_FMT_EVENT, hal_format);
	pr_debug("update audio atmos flag! audio_type = %d\n", hal_format);

	if (p_aml_audio->hal_fmt != hal_format)
		p_aml_audio->hal_fmt = hal_format;

	return 0;
}

#ifdef CONFIG_AMLOGIC_AUDIO_CUT
static int aml_audio_digital_mode_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	ucontrol->value.integer.value[0] = p_aml_audio->dgt_mod;

	return 0;
}

static int aml_audio_digital_mode_set_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;
	int digital_mode = ucontrol->value.integer.value[0];

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	pr_info("update audio digital mode! digital_mode = %d\n", digital_mode);

	if (p_aml_audio->dgt_mod != digital_mode)
		p_aml_audio->dgt_mod = digital_mode;

	return 0;
}

static int aml_audio_drc_control_get(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;

	ucontrol->value.integer.value[0] = p_aml_audio->drc_control;

	return 0;
}

static int aml_audio_drc_control_set(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;
	int drc_control = ucontrol->value.integer.value[0];

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	pr_debug("update audio drc mode! drc_control = %d.\n", drc_control);
	if (!p_aml_audio)
		return 0;

	if (p_aml_audio->drc_control != drc_control)
		p_aml_audio->drc_control = drc_control;

	return 0;
}

static int aml_audio_output_select_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	ucontrol->value.integer.value[0] = p_aml_audio->output_sel;

	return 0;
}

static int aml_audio_output_select_set_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;
	int audio_output = ucontrol->value.integer.value[0];

	if (!card)
		return 0;
	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	pr_debug("update audio output select! audio_output = %d.\n", audio_output);

	if (p_aml_audio->output_sel != audio_output)
		p_aml_audio->output_sel = audio_output;

	return 0;
}

#endif

static int aml_chip_id_get(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	(void)kcontrol;
	ucontrol->value.integer.value[0] = aml_return_chip_id();
	return 0;
}

#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
static int aml_media_video_delay_get_enum(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	(void)kcontrol;
	ucontrol->value.integer.value[0] = get_playback_delay_duration();
	return 0;
}
#endif

#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
static int i2s_to_hdmitx_format_get_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;
	ucontrol->value.enumerated.item[0] = card_data->hdmi_audio_type;
	return 0;
}

static int i2s_to_hdmitx_format_put_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;
	int index = ucontrol->value.enumerated.item[0];

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	if (index >= AUD_CODEC_TYPE_OBA) {
		pr_err("bad parameter for i2s2hdmitx format set: %d\n", index);
		return -EINVAL;
	}

	card_data->hdmi_audio_type = index;

	return 0;
}

static int i2s_to_hdmitx_mask_get_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	ucontrol->value.enumerated.item[0] = card_data->i2s_to_hdmitx_mask;
	return 0;
}

static int i2s_to_hdmitx_mask_put_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;
	int mask = ucontrol->value.enumerated.item[0];

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	card_data->i2s_to_hdmitx_mask = mask & 0xf;
	return 0;
}

static const char *const hdmitx_src_select[] = {"Spdif", "Spdif_b",
		"Tdm_A", "Tdm_B", "Tdm_C"};
static const struct soc_enum hdmitx_src_select_enum =
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(hdmitx_src_select), hdmitx_src_select);
static int hdmitx_src_select_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;
	ucontrol->value.enumerated.item[0] = card_data->hdmitx_src;
	return 0;
}

static int hdmitx_src_select_put_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;
	enum hdmitx_src src = ucontrol->value.enumerated.item[0];

	if (src >= HDMITX_SRC_NUM) {
		pr_err("inval hdmitx src: %d\n", src);
		return 0;
	}
	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	card_data->hdmitx_src = ucontrol->value.enumerated.item[0];

	return 0;
}
#endif

#ifdef CONFIG_AMLOGIC_DPTX
static int i2s_to_dptx_format_get_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	ucontrol->value.enumerated.item[0] = card_data->dp_audio_type;
	return 0;
}

static int i2s_to_dptx_format_put_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;
	int index = ucontrol->value.enumerated.item[0];

	if (index >= AUD_CODEC_TYPE_OBA) {
		pr_err("bad parameter for i2s2hdmitx format set: %d\n", index);
		return -EINVAL;
	}
	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	card_data->dp_audio_type = index;

	return 0;
}

static int i2s_to_dptx_mask_get_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	ucontrol->value.enumerated.item[0] = card_data->i2s_to_dp_tx_mask;
	return 0;
}

static int i2s_to_dptx_mask_put_enum(struct snd_kcontrol *kcontrol,
				struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;
	int mask = ucontrol->value.enumerated.item[0];

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	card_data->i2s_to_dp_tx_mask = mask & 0xf;
	return 0;
}

static const char *const dptx_src_select[] = {"Spdif", "Spdif_b",
		"Tdm_A", "Tdm_B", "Tdm_C"};

static const struct soc_enum dptx_src_select_enum =
	SOC_ENUM_SINGLE_EXT(ARRAY_SIZE(dptx_src_select), dptx_src_select);

static int dptx_src_select_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;

	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	ucontrol->value.enumerated.item[0] = card_data->dp_tx_src;
	return 0;
}

static int dptx_src_select_put_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *card_data;
	enum hdmitx_src src = ucontrol->value.enumerated.item[0];

	if (src >= HDMITX_SRC_NUM) {
		pr_err("inval hdmitx src: %d\n", src);
		return 0;
	}
	if (!card)
		return 0;
	card_data = snd_soc_card_get_drvdata(card);
	if (!card_data)
		return 0;

	card_data->dp_tx_src = ucontrol->value.enumerated.item[0];

	return 0;
}
#endif

static int aml_audio_hal_ai_sort_get_int(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;

	if (!card)
		return 0;

	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	ucontrol->value.integer.value[0] = p_aml_audio->ai_sort_ret;
	return 0;
}

static int aml_audio_hal_ai_sort_set_int(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *p_aml_audio;
	int value = ucontrol->value.integer.value[0];

	if (!card)
		return 0;

	p_aml_audio = snd_soc_card_get_drvdata(card);
	if (!p_aml_audio)
		return 0;
	audio_send_uevent(card->dev, AI_SOUND_MODE_EVENT, value);
	p_aml_audio->ai_sort_ret = value;
	return 0;
}

static const struct snd_kcontrol_new snd_user_controls[] = {
	SOC_ENUM_EXT("Audio HAL Format",
			audio_hal_format_enum,
			aml_audio_hal_format_get_enum,
			aml_audio_hal_format_set_enum),

#ifdef CONFIG_AMLOGIC_AUDIO_CUT
	SOC_ENUM_EXT("Audio Digital Mode",
			audio_digital_mode_enum,
			aml_audio_digital_mode_get_enum,
			aml_audio_digital_mode_set_enum),

	SOC_SINGLE_EXT("Audio DRC Control",
			0, 0, 6554402, 0,
			aml_audio_drc_control_get,
			aml_audio_drc_control_set),

	SOC_ENUM_EXT("Audio Output Select",
			audio_output_select_enum,
			aml_audio_output_select_get_enum,
			aml_audio_output_select_set_enum),
#endif

	SND_SOC_BYTES_EXT("AML chip id", 1,
			aml_chip_id_get, NULL),

#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
	SOC_SINGLE_EXT("Media Video Delay",
			0, 0, 0, 0,
			aml_media_video_delay_get_enum,
			NULL),
#endif
#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
	SOC_ENUM_EXT("HDMITX Audio Source Select",
			hdmitx_src_select_enum,
			hdmitx_src_select_get_enum,
			hdmitx_src_select_put_enum),
	SOC_ENUM_EXT("Audio I2S to HDMITX Format",
			aud_codec_type_enum,
			i2s_to_hdmitx_format_get_enum,
			i2s_to_hdmitx_format_put_enum),
	SOC_SINGLE_EXT("Audio I2S to HDMITX Mask",
			0, 0, 0xf, 0,
			i2s_to_hdmitx_mask_get_enum,
			i2s_to_hdmitx_mask_put_enum),
#endif
#ifdef CONFIG_AMLOGIC_DPTX
	SOC_ENUM_EXT("DPTX Audio Source Select",
			dptx_src_select_enum,
			dptx_src_select_get_enum,
			dptx_src_select_put_enum),
	SOC_ENUM_EXT("Audio I2S to DPTX Format",
			aud_codec_type_enum,
			i2s_to_dptx_format_get_enum,
			i2s_to_dptx_format_put_enum),
	SOC_SINGLE_EXT("Audio I2S to DPTX Mask",
			0, 0, 0xf, 0,
			i2s_to_dptx_mask_get_enum,
			i2s_to_dptx_mask_put_enum),

#endif
	SOC_SINGLE_EXT("AI Sort Result",
			0, 0, 0, 0,
			aml_audio_hal_ai_sort_get_int,
			aml_audio_hal_ai_sort_set_int),
};

static int aml_card_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *sdai;
	struct snd_soc_dai *cpu_dai;
	struct aml_card_data *priv;
	struct snd_soc_dai_link *dai_link;
	struct aml_dai_props *dai_props;
	unsigned int mclk = 0, mclk_fs = 0;
	int i = 0, ret = 0;

	if (!rtd || !rtd->dais) {
		pr_err("%s(), rtd is NULL\n", __func__);
		return -EINVAL;
	}

	cpu_dai = snd_soc_rtd_to_cpu(rtd, 0);
	priv = snd_soc_card_get_drvdata(rtd->card);
	if (!cpu_dai || !priv || !priv->snd_card.dai_link || !priv->dai_props)
		return -EINVAL;
	dai_link = aml_priv_to_link(priv, rtd->num);
	dai_props = aml_priv_to_props(priv, rtd->num);

	if (priv->mclk_fs)
		mclk_fs = priv->mclk_fs;
	else if (dai_props->mclk_fs)
		mclk_fs = dai_props->mclk_fs;
	mclk = mclk_fs *  params_rate(params);
	if (mclk_fs) {
		for_each_rtd_codec_dais(rtd, i, sdai) {
			ret = snd_soc_dai_set_sysclk(sdai, 0, mclk, SND_SOC_CLOCK_IN);
			if (ret && ret != -ENOTSUPP) {
				pr_err("%s(), codec dai set sysclk fail, ret = %d", __func__, ret);
				return ret;
			}
		}

		ret = snd_soc_dai_set_fmt(cpu_dai,
				snd_soc_daifmt_clock_provider_flipped(dai_link->dai_fmt));
		if (ret && ret != -ENOTSUPP) {
			pr_err("cpu_dai soc dai set fmt failed\n");
			return ret;
		}
	}

	return 0;
}

static struct snd_soc_ops aml_card_ops = {
	.hw_params  = aml_card_hw_params,
};

static int aml_card_dai_init(struct snd_soc_pcm_runtime *rtd)
{
	struct aml_card_data *priv = snd_soc_card_get_drvdata(rtd->card);
	struct snd_soc_dai *sdai;
	struct snd_soc_dai *cpu_dai = snd_soc_rtd_to_cpu(rtd, 0);
	struct aml_dai_props *dai_props = aml_priv_to_props(priv, rtd->num);
	bool idle_clk = false;
	int ret, i;
	static bool detect_status;

	/* enable dai-link mclk when CONTINUOUS clk setted */
	idle_clk = !!(rtd->dai_link->dai_fmt & SND_SOC_DAIFMT_CONT);

	for_each_rtd_codec_dais(rtd, i, sdai) {
		ret = aml_card_init_dai(sdai, &dai_props->codec_dai, idle_clk);
		if (ret < 0)
			return ret;
	}
	ret = aml_card_init_dai(cpu_dai, &dai_props->cpu_dai, idle_clk);
	if (ret < 0)
		return ret;

	if (!detect_status) {
		aml_card_init_all_jacks(&priv->snd_card, PREFIX);
		detect_status = true;
	}

	return 0;
}

static int aml_snd_soc_of_get_dai_link_codecs(struct device *dev,
				   struct device_node *of_node,
				   struct snd_soc_dai_link *dai_link)
{
	struct of_phandle_args args;
	struct snd_soc_dai_link_component *component, *real_component;
	char *name;
	int index, num_codecs, ret, success_codec = 0;

	name = "sound-dai";
	num_codecs = of_count_phandle_with_args(of_node, name,
						"#sound-dai-cells");
	if (num_codecs <= 0) {
		if (num_codecs == -ENOENT)
			dev_err(dev, "No 'sound-dai' property\n");
		else
			dev_err(dev, "Bad phandle in 'sound-dai'\n");
		return num_codecs;
	}
	component = devm_kcalloc(dev,
				 num_codecs, sizeof(*component),
				 GFP_KERNEL);
	if (!component)
		return -ENOMEM;
	dai_link->codecs = component;
	dai_link->num_codecs = num_codecs;
	real_component = component;

	for_each_link_codecs(dai_link, index, component) {
		ret = of_parse_phandle_with_args(of_node, name,
						 "#sound-dai-cells",
						 index, &args);
		if (ret)
			goto err;
		ret = snd_soc_get_dai_name(&args, &component->dai_name);
		if (ret >= 0) {
			real_component[success_codec].of_node = args.np;
			real_component[success_codec].dai_name = component->dai_name;
			success_codec++;
		}
	}

	dai_link->num_codecs = success_codec;

	if (dai_link->num_codecs < 2) {
		ret = -517;
		pr_err("multi_codec num_codecs:%d error\n", dai_link->num_codecs);
		goto err;
	}
	return 0;
err:
	snd_soc_of_put_dai_link_codecs(dai_link);
	dai_link->codecs = NULL;
	dai_link->num_codecs = 0;

	return ret;
}

static int aml_card_dai_link_of(struct device_node *node,
					struct aml_card_data *priv,
					int idx,
					bool is_top_level_node)
{
	struct device *dev = aml_priv_to_dev(priv);
	struct snd_soc_dai_link *dai_link = aml_priv_to_link(priv, idx);
	struct aml_dai_props *dai_props = aml_priv_to_props(priv, idx);
	struct aml_dai *cpu_dai = &dai_props->cpu_dai;
	struct aml_dai *codec_dai = &dai_props->codec_dai;
	struct device_node *cpu = NULL;
	struct device_node *plat = NULL;
	struct device_node *codec = NULL;
	char prop[128];
	char *prefix = "";
	int ret, single_cpu;

	if (!dai_link) {
		dev_err(dev, "%s: dai_link is NULL, idx:%d\n", __func__, idx);
		return -EINVAL;
	}

	/* For single DAI link & old style of DT node */
	if (is_top_level_node)
		prefix = PREFIX;

	snprintf(prop, sizeof(prop), "%scpu", prefix);
	cpu = of_get_child_by_name(node, prop);

	snprintf(prop, sizeof(prop), "%splat", prefix);
	plat = of_get_child_by_name(node, prop);

	snprintf(prop, sizeof(prop), "%scodec", prefix);
	codec = of_get_child_by_name(node, prop);

	if (!cpu || !codec) {
		ret = -EINVAL;
		dev_err(dev, "%s: Can't find %s DT node\n", __func__, prop);
		goto dai_link_of_err;
	}

	if (!dai_link->cpus) {
		ret = -EINVAL;
		dev_err(dev, "%s: dai_link cpus is NULL, idx:%d\n",
			__func__, idx);
		goto dai_link_of_err;
	}

	dai_link->cpus->of_node = of_parse_phandle(cpu, DAI, 0);
	if (!dai_link->cpus->of_node) {
		dev_err(dev, "error getting cpu phandle\n");
		return -EINVAL;
	}

	ret = aml_card_parse_daifmt(dev, node, codec,
					    prefix, &dai_link->dai_fmt);
	if (ret < 0) {
		dev_err(dev, "%s, dai fmt not found\n",
			__func__);
		goto dai_link_of_err;
	}
	ret = of_property_read_u32(node, "mclk-fs", &dai_props->mclk_fs);
	if (ret < 0)
		dai_props->mclk_fs = 0;

	ret = aml_card_parse_cpu(cpu, dai_link,
					 DAI, CELL, &single_cpu);
	if (ret < 0) {
		dev_err(dev, "%s, dai-link idx:%d, error getting cpu dai, ret %d\n",
				__func__, idx, ret);
		goto dai_link_of_err;
	}

	ret = of_property_read_u32(node, "multi_codec_overlay", &priv->multi_codec);
	if (ret < 0)
		priv->multi_codec = 0;
	else
		pr_info("multi_codec support:%d\n", priv->multi_codec);

	if (priv->multi_codec == 1)
		ret = aml_snd_soc_of_get_dai_link_codecs(dev, codec, dai_link);
	else
		ret = snd_soc_of_get_dai_link_codecs(dev, codec, dai_link);

	if (ret < 0) {
		dev_err(dev, "%s, error dai-link idx:%d, error getting codec dai, ret %d\n",
				__func__, idx, ret);
		goto dai_link_of_err;
	}

	ret = aml_card_parse_platform(plat, dai_link, DAI, CELL);
	if (ret < 0) {
		dev_err(dev, "%s, platform not found\n",
			__func__);

		goto dai_link_of_err;
	}

	ret = snd_soc_of_parse_tdm_slot(cpu,	&cpu_dai->tx_slot_mask,
						&cpu_dai->rx_slot_mask,
						&cpu_dai->slots,
						&cpu_dai->slot_width);
	if (ret < 0)
		goto dai_link_of_err;

	ret = snd_soc_of_parse_tdm_slot(codec,	&codec_dai->tx_slot_mask,
						&codec_dai->rx_slot_mask,
						&codec_dai->slots,
						&codec_dai->slot_width);
	if (ret < 0)
		goto dai_link_of_err;

	ret = aml_card_parse_codec_confs(codec, &priv->snd_card);
	if (ret < 0)
		goto dai_link_of_err;

	ret = aml_card_parse_clk_cpu(cpu, dai_link, cpu_dai);
	if (ret < 0)
		goto dai_link_of_err;

	ret = aml_card_canonicalize_dailink(dai_link);
	if (ret < 0)
		goto dai_link_of_err;

	/* sync with android audio hal, what's the link used for. */
	ret = of_property_read_string(node, "suffix-name", &dai_props->suffix_name);
	if (ret < 0)
		dev_info(dev, "%s, read suffix-name failed, %d\n", __func__, ret);

	if (dai_props->suffix_name)
		ret = aml_card_set_dailink_name(dev, dai_link,
						"%s-%s-%s",
						dai_link->cpus[0].dai_name,
						dai_link->codecs[0].dai_name,
						dai_props->suffix_name);
	else
		ret = aml_card_set_dailink_name(dev, dai_link,
						"%s-%s",
						dai_link->cpus[0].dai_name,
						dai_link->codecs[0].dai_name);
	if (ret < 0)
		goto dai_link_of_err;

	dai_link->ops = &aml_card_ops;
	dai_link->init = aml_card_dai_init;
	dai_link->nonatomic = 1;
	dev_dbg(dev, "\tname : %s\n", dai_link->stream_name);
	dev_dbg(dev, "\tformat : %04x\n", dai_link->dai_fmt);
	dev_dbg(dev, "\tcpu : %s / %d\n",
		dai_link->cpus[0].dai_name,
		dai_props->cpu_dai.sysclk);
	dev_dbg(dev, "\tcodec : %s / %d\n",
		dai_link->codecs[0].dai_name,
		dai_props->codec_dai.sysclk);

	aml_card_canonicalize_cpu(dai_link, single_cpu);

dai_link_of_err:
	of_node_put(cpu);
	of_node_put(codec);

	return ret;
}

static int aml_card_parse_aux_devs(struct device_node *node,
					   struct aml_card_data *priv)
{
	struct device *dev;
	struct device_node *aux_node;
	int i, n, len;

	if (!priv || !priv->snd_card.dev)
		return -EINVAL;
	dev = aml_priv_to_dev(priv);

	if (!of_find_property(node, PREFIX "aux-devs", &len))
		return 0;		/* Ok to have no aux-devs */

	n = len / sizeof(__be32);
	if (n <= 0)
		return -EINVAL;

	priv->snd_card.aux_dev = devm_kzalloc(dev,
			n * sizeof(*priv->snd_card.aux_dev), GFP_KERNEL);
	if (!priv->snd_card.aux_dev)
		return -ENOMEM;

	for (i = 0; i < n; i++) {
		aux_node = of_parse_phandle(node, PREFIX "aux-devs", i);
		if (!aux_node)
			return -EINVAL;
		priv->snd_card.aux_dev[i].dlc.of_node = aux_node;
	}

	priv->snd_card.num_aux_devs = n;
	return 0;
}

static int spk_mute_set(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *soc_card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *priv;
	bool mute = ucontrol->value.integer.value[0];

	if (!soc_card)
		return 0;
	priv = aml_card_to_priv(soc_card);
	if (!priv)
		return 0;
	priv->spk_mute_flag = mute;

	if (IS_ERR_OR_NULL(priv->spk_mute))
		return 0;

	gpiod_set_value(priv->spk_mute, mute);
	pr_info("%s: mute flag = %d\n", __func__, mute);

	return 0;
}

static int spk_mute_get(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *soc_card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *priv;

	if (!soc_card)
		return 0;
	priv = aml_card_to_priv(soc_card);
	if (!priv)
		return 0;

	if (IS_ERR_OR_NULL(priv->spk_mute))
		return 0;

	ucontrol->value.integer.value[0] = gpiod_get_value(priv->spk_mute);

	return 0;
}

static int hp_mute_set(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *soc_card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *priv;
	bool mute = ucontrol->value.integer.value[0];

	if (!soc_card)
		return 0;

	priv = aml_card_to_priv(soc_card);
	if (!priv)
		return 0;

	if (!IS_ERR_OR_NULL(priv->avout_mute_desc)) {
		gpiod_direction_output(priv->avout_mute_desc,
		mute ? GPIOF_OUT_INIT_LOW : GPIOF_OUT_INIT_HIGH);
	}
	priv->hp_mute_flag = mute;
	return 0;
}

static int hp_mute_get(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_card *soc_card = snd_kcontrol_chip(kcontrol);
	struct aml_card_data *priv;

	if (!soc_card)
		return 0;

	priv = aml_card_to_priv(soc_card);
	if (!priv)
		return 0;

	if (!IS_ERR_OR_NULL(priv->avout_mute_desc))
		ucontrol->value.integer.value[0] = gpiod_get_value(priv->avout_mute_desc) ? 0 : 1;

	return 0;
}

static const struct snd_kcontrol_new spk_controls[] = {
	SOC_SINGLE_BOOL_EXT("SPK mute", 0,
			    spk_mute_get,
			    spk_mute_set),
};

static const struct snd_kcontrol_new headphone_controls[] = {
	SOC_SINGLE_BOOL_EXT("HP mute", 0,
			    hp_mute_get,
			    hp_mute_set),
};

static int aml_card_parse_gpios(struct device_node *node,
					   struct aml_card_data *priv)
{
	struct device *dev;
	struct snd_soc_card *soc_card;
	unsigned int sleep_time = 500;
	unsigned int spk_mute_sleep_time = 200;
	int mute_value = 0, ret = 0;

	if (!priv || !priv->snd_card.dev)
		return -EINVAL;
	dev = aml_priv_to_dev(priv);
	soc_card = &priv->snd_card;

	if (IS_ERR_OR_NULL(priv->spk_mute)) {
		/*only first time */
		priv->spk_mute = devm_gpiod_get(dev, "spk_mute", GPIOD_ASIS);
		/*there are no spk gpio*/
		if (IS_ERR_OR_NULL(priv->spk_mute))
			goto avout;
		/* delay to depop the speaker noise */
		ret = of_property_read_u32(node,
			"spk_mute_sleep_time", &spk_mute_sleep_time);
		if (ret < 0)
			pr_warn("spk_mute not add delay\n");
		snd_soc_add_card_controls(soc_card, spk_controls,
					ARRAY_SIZE(spk_controls));
	}
	if (!IS_ERR_OR_NULL(priv->spk_mute)) {
		if (priv->spk_mute_flag || priv->spk_mute_enable)
			mute_value = 1;
		/*delay when unmute spk, to avoid dac pop nosie  */
		if (mute_value == 0)
			msleep(spk_mute_sleep_time);
		/*need check suspend exit after sleep, don't enable*/
		if (priv->suspend_flag && priv->spk_mute_enable == 0)
			mute_value = 1;
		gpiod_direction_output(priv->spk_mute, mute_value);
	}
avout:
	if (IS_ERR_OR_NULL(priv->avout_mute_desc)) {
		priv->avout_mute_desc = devm_gpiod_get(dev,
					"avout_mute", GPIOD_ASIS);
		if (IS_ERR_OR_NULL(priv->avout_mute_desc))
			return 0;
		snd_soc_add_card_controls(soc_card, headphone_controls,
					ARRAY_SIZE(headphone_controls));

	}
	if (!IS_ERR_OR_NULL(priv->avout_mute_desc)) {
		if (!priv->av_mute_enable) {
			if (!of_property_read_u32(node,
				"av_mute_sleep_time", &sleep_time))
				msleep(sleep_time);
			else
				msleep(900);
			if (!priv->suspend_flag && !priv->hp_mute_flag) {
				gpiod_direction_output(priv->avout_mute_desc,
					GPIOF_OUT_INIT_HIGH);
				pr_debug("av out enable status: %s\n",
					gpiod_get_value(priv->avout_mute_desc) ?
					"high" : "low");
			}
		} else {
			gpiod_direction_output(priv->avout_mute_desc,
				GPIOF_OUT_INIT_LOW);
			pr_info("av out status: %s\n",
				gpiod_get_value(priv->avout_mute_desc) ?
				"high" : "low");
		}
	}
	return 0;
}

static int aml_card_parse_of(struct device_node *node,
				     struct aml_card_data *priv)
{
	struct device *dev = aml_priv_to_dev(priv);
	struct device_node *dai_link;
	int ret;

	if (!node)
		return -EINVAL;

	dai_link = of_get_child_by_name(node, PREFIX "dai-link");

	/* The off-codec widgets */
	if (of_property_read_bool(node, PREFIX "widgets")) {
		ret = snd_soc_of_parse_audio_simple_widgets(&priv->snd_card,
					PREFIX "widgets");
		if (ret)
			goto card_parse_end;
	}

	/* DAPM routes */
	if (of_property_read_bool(node, PREFIX "routing")) {
		ret = snd_soc_of_parse_audio_routing(&priv->snd_card,
					PREFIX "routing");
		if (ret)
			goto card_parse_end;
	}

	/* Factor to mclk, used in hw_params() */
	ret = of_property_read_u32(node, PREFIX "mclk-fs", &priv->mclk_fs);
	if (ret < 0)
		priv->mclk_fs = 0;
	/* Single/Muti DAI link(s) & New style of DT node */
	if (dai_link) {
		struct device_node *np = NULL;
		int i = 0;

		for_each_child_of_node(node, np) {
			dev_dbg(dev, "\tlink %d:\n", i);
			ret = aml_card_dai_link_of(np, priv,
							   i, false);
			if (ret < 0) {
				dev_dbg(dev, "parse dai_link-%d fail\n", i);
				of_node_put(np);
				goto card_parse_end;
			}
			i++;
		}
	} else {
		/* For single DAI link & old style of DT node */
		ret = aml_card_dai_link_of(node, priv, 0, true);
		if (ret < 0)
			goto card_parse_end;
	}

	ret = aml_card_parse_card_name(&priv->snd_card, PREFIX);
	if (ret < 0)
		goto card_parse_end;

	ret = aml_card_parse_aux_devs(node, priv);

card_parse_end:
	of_node_put(dai_link);

	return ret;
}

static const struct of_device_id auge_of_match[] = {
	{
		.compatible = "amlogic, auge-sound-card",
	},
	{}
};
MODULE_DEVICE_TABLE(of, auge_of_match);

static int card_work_thread(void *data)
{
	struct aml_card_data *priv = data;
	struct device *dev = NULL;
	struct device_node *np = NULL;

	pr_debug("%s card thread start\n", __func__);

	if (!priv)
		return 0;

	dev = aml_priv_to_dev(priv);
	if (!dev) {
		pr_err("%s: card device is NULL\n", __func__);
		return 0;
	}
	np = dev->of_node;

	do {
		if (wait_event_interruptible(priv->wq,
						priv->gpio_set_flag == 1 ||
						 kthread_should_stop()) == 0) {
			if (!kthread_should_stop()) {
				aml_card_parse_gpios(np, priv);
				priv->gpio_set_flag = 0;
			}
		}
	} while (!kthread_should_stop());

	priv->suspend_flag = 0;

	pr_debug("%s card thread exit\n", __func__);

	return 0;
}

static int card_suspend_pre(struct snd_soc_card *card)
{
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);
	struct device *dev;
	struct device_node *np;

	if (!priv || !priv->snd_card.dev)
		return 0;
	dev = aml_priv_to_dev(priv);
	np = dev->of_node;

	priv->av_mute_enable = 1;
	priv->spk_mute_enable = 1;
	priv->suspend_flag = 1;
	if (priv->thread) {
		kthread_stop(priv->thread);
		priv->thread = NULL;
	}
	aml_card_parse_gpios(np, priv);
	priv->suspend_flag = 0;

	pr_info("it is card_pre_suspend\n");
	return 0;
}

static int card_resume_post(struct snd_soc_card *card)
{
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

	priv->av_mute_enable = 0;
	priv->spk_mute_enable = 0;
	pr_info("it is card_post_resume\n");

	priv->gpio_set_flag = 1;
	if (!priv->thread) {
		priv->thread =
			kthread_create(card_work_thread, priv,
					   "card_process_thread");
		if (IS_ERR(priv->thread)) {
			int err = PTR_ERR(priv->thread);

			priv->thread = NULL;
			pr_info("card : Creating thread failed\n");
			return err;
		}
		wake_up_process(priv->thread);
	}
	wake_up_interruptible(&priv->wq);

	return 0;
}

static irqreturn_t aml_audio_exception64_isr(int irq, void *dev_id)
{
	unsigned int intrpt_status0, intrpt_status1;

	intrpt_status0 = audiobus_read(EE_AUDIO_EXCEPTION_IRQ_STS0);
	intrpt_status1 = audiobus_read(EE_AUDIO_EXCEPTION_IRQ_STS1);

	/* clear irq bits immediately */
	audiobus_write(EE_AUDIO_EXCEPTION_IRQ_CLR0, intrpt_status0);
	audiobus_write(EE_AUDIO_EXCEPTION_IRQ_CLR1, intrpt_status1);

	pr_debug("0 - 31 exception status is 0x%x\n", intrpt_status0);
	pr_debug("32 - 63 exception status is 0x%x\n", intrpt_status1);

	/* TODO handle exception */

	return IRQ_HANDLED;
}

static int register_audio_exception64_isr(int irq_exception64)
{
	int ret = 0;

	/* open irq mask, default is close
	 * audiobus_write(EE_AUDIO_EXCEPTION_IRQ_MASK0, 0xfffdff3f);
	 * audiobus_write(EE_AUDIO_EXCEPTION_IRQ_MASK1, 0xffc3777f);

	 * set threshold value
	 * audiobus_write(EE_AUDIO_ARB_CTRL1, 0xffff);
	 * audiobus_write(EE_AUDIO_SPDIFIN_CTRL7, 0xffff);
	 */

	ret = request_irq(irq_exception64,
			  aml_audio_exception64_isr,
			  0,
			  "audio_exception64",
			  NULL);

	if (ret)
		pr_err("failed claim irq_exception64 %u, ret: %d\n", irq_exception64, ret);

	return ret;
}

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
static void aml_card_early_suspend(struct early_suspend *h)
{
	struct platform_device *pdev = h->param;

	if (pdev) {
		struct snd_soc_card *card = platform_get_drvdata(pdev);
		struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

		if (!priv->spk_mute_flag && !IS_ERR(priv->spk_mute))
			gpiod_set_value(priv->spk_mute, 1);

		if (!IS_ERR(priv->avout_mute_desc)) {
			gpiod_direction_output(priv->avout_mute_desc,
					GPIOF_OUT_INIT_LOW);
				pr_info("%s, av out status: %s\n",
					__func__,
					gpiod_get_value(priv->avout_mute_desc) ?
					"high" : "low");
		}
	}
}

static void aml_card_late_resume(struct early_suspend *h)
{
	struct platform_device *pdev = h->param;

	if (pdev) {
		struct snd_soc_card *card = platform_get_drvdata(pdev);
		struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

		if (!priv->spk_mute_flag && !IS_ERR(priv->spk_mute))
			gpiod_set_value(priv->spk_mute, 0);

		if (!IS_ERR(priv->avout_mute_desc)) {
			gpiod_direction_output(priv->avout_mute_desc,
				GPIOF_OUT_INIT_HIGH);
				pr_info("%s, av out status: %s\n",
					__func__,
					gpiod_get_value(priv->avout_mute_desc) ?
					"high" : "low");
		}
	}
}

static struct early_suspend card_early_suspend_handler = {
	.suspend = aml_card_early_suspend,
	.resume  = aml_card_late_resume,
};
#endif
#ifdef CONFIG_AMLOGIC_MODIFY
static int panic_notifier_to_audio(struct notifier_block *self,
				   unsigned long v, void *p)
{
	struct aml_card_data *priv = container_of(self, struct aml_card_data,
						   notifier);

	/*note: spk dts is mute flag*/
	if (!IS_ERR_OR_NULL(priv->spk_mute))
		gpiod_set_value(priv->spk_mute, 1);
	if (!IS_ERR_OR_NULL(priv->avout_mute_desc))
		gpiod_set_value(priv->avout_mute_desc,
			0);

	return NOTIFY_DONE;
}
#endif
static int aml_card_probe(struct platform_device *pdev)
{
	struct aml_card_data *priv;
	struct snd_soc_dai_link *dai_link;
	struct aml_dai_props *dai_props;
	struct device_node *np = pdev->dev.of_node;
	struct device *dev = &pdev->dev;
	int num, ret, i;

	/* Get the number of DAI links */
	if (np && of_get_child_by_name(np, PREFIX "dai-link"))
		num = of_get_child_count(np);
	else
		num = 1;

	/* Allocate the private data and the DAI link array */
	priv = devm_kzalloc(dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	dai_props = devm_kzalloc(dev, sizeof(*dai_props) * num, GFP_KERNEL);
	dai_link  = devm_kzalloc(dev, sizeof(*dai_link)  * num, GFP_KERNEL);
	if (!dai_props || !dai_link)
		return -ENOMEM;

	priv->dai_props			= dai_props;
	priv->dai_link			= dai_link;

	for (i = 0; i < num; i++) {
		dai_link[i].cpus		= &dai_props[i].cpus;
		dai_link[i].num_cpus		= 1;
		dai_link[i].codecs		= &dai_props[i].codecs;
		dai_link[i].num_codecs		= 1;
		dai_link[i].platforms		= &dai_props[i].platforms;
		dai_link[i].num_platforms	= 1;
	}

	/* Init snd_soc_card */
	priv->snd_card.owner		= THIS_MODULE;
	priv->snd_card.dev		= dev;
	priv->snd_card.dai_link		= priv->dai_link;
	priv->snd_card.num_links	= num;
	priv->snd_card.suspend_pre	= card_suspend_pre;
	priv->snd_card.resume_post	= card_resume_post;

	if (np && of_device_is_available(np)) {
		ret = aml_card_parse_of(np, priv);
		if (ret < 0) {
			dev_dbg(dev, "%s, aml_card_parse_of error %d %s\n",
				__func__,
				ret,
				(ret == -EPROBE_DEFER) ? "PROBE RETRY" : "");
			goto err;
		}
	} else {
		struct aml_card_info *cinfo;

		cinfo = dev->platform_data;
		if (!cinfo) {
			dev_err(dev, "no info for asoc-aml-card\n");
			return -EINVAL;
		}

		if (!cinfo->name ||
		    !cinfo->codec_dai.name ||
		    !cinfo->codec ||
		    !cinfo->platform ||
		    !cinfo->cpu_dai.name) {
			dev_err(dev, "insufficient aml_card_info settings\n");
			return -EINVAL;
		}

		priv->snd_card.name	=
				(cinfo->card) ? cinfo->card : cinfo->name;
		dai_link->name		= cinfo->name;
		dai_link->stream_name	= cinfo->name;
		dai_link->platforms[0].name	= cinfo->platform;
		dai_link->codecs[0].name	= cinfo->codec;
		dai_link->cpus[0].dai_name	= cinfo->cpu_dai.name;
		dai_link->codecs[0].dai_name = cinfo->codec_dai.name;
		dai_link->dai_fmt	= cinfo->daifmt;
		dai_link->init		= aml_card_dai_init;
		memcpy(&priv->dai_props->cpu_dai, &cinfo->cpu_dai,
		       sizeof(priv->dai_props->cpu_dai));
		memcpy(&priv->dai_props->codec_dai, &cinfo->codec_dai,
		       sizeof(priv->dai_props->codec_dai));
	}

	priv->irq_exception64 =
		platform_get_irq_byname(pdev, "audio_exception64");
	if (priv->irq_exception64 > 0)
		register_audio_exception64_isr(priv->irq_exception64);

	platform_set_drvdata(pdev, priv);
	snd_soc_card_set_drvdata(&priv->snd_card, priv);

	ret = devm_snd_soc_register_card(&pdev->dev, &priv->snd_card);
	if (ret < 0) {
		dev_err(dev, "failed to register sound card\n");
		goto err;
	}
	if (of_property_read_bool(np, "io-channel-names")) {
		priv->mic_ch = devm_iio_channel_get(dev, "mic_button");
		if (IS_ERR(priv->mic_ch)) {
			dev_err(dev, "sar adc can't get\n");
			return PTR_ERR(priv->mic_ch);
		}
	}
	if (priv->snd_card.snd_card) {
		ret = aml_pcm_status_sysfs_register_card(priv->snd_card.snd_card);
		if (ret < 0)
			dev_warn(dev, "failed to register pcm status sysfs: %d\n", ret);
	}
	/* Add controls */
	ret = aml_card_add_controls(&priv->snd_card);
	if (ret < 0) {
		dev_err(dev, "failed to register mixer kcontrols\n");
		goto err;
	}

#ifndef CONFIG_AMLOGIC_AUDIO_CUT
	card_add_effects_init(&priv->snd_card);
#endif

	for (int i = 0; i < JACK_DEV_NUM_MAX; i++) {
		if (priv->jack_devs[i].det_enable) {
			aml_card_jack_detect(&priv->snd_card);
			break;
		}
	}

	snd_soc_add_card_controls(&priv->snd_card, snd_user_controls,
				  ARRAY_SIZE(snd_user_controls));
#ifdef CONFIG_AMLOGIC_AUDIO_CUT
	priv->drc_control = 0x3; //RF mode
#endif
	priv->av_mute_enable = 0;
	priv->thread = NULL;
	priv->gpio_set_flag = 1;
	init_waitqueue_head(&priv->wq);

	if (!priv->thread) {
		priv->thread =
			kthread_create(card_work_thread, priv,
					   "card_process_thread");
		if (IS_ERR(priv->thread)) {
			int err = PTR_ERR(priv->thread);

			priv->thread = NULL;
			pr_info("card : Creating thread failed\n");
			return err;
		}
		wake_up_process(priv->thread);
	}
	wake_up_interruptible(&priv->wq);
#ifdef CONFIG_AMLOGIC_MODIFY
	priv->notifier.notifier_call = panic_notifier_to_audio;
	priv->notifier.priority = 200; /* ftrace_dump_on_oops panic notifier priority is 150 */
	atomic_notifier_chain_register(&panic_notifier_list,
				       &priv->notifier);
#endif
#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
	card_early_suspend_handler.param = pdev;
	register_early_suspend(&card_early_suspend_handler);
#endif

	return 0;
err:
	pr_err("%s error ret:%d\n", __func__, ret);
	aml_card_clean_reference(&priv->snd_card);

	return ret;
}

static void aml_card_remove(struct platform_device *pdev)
{
	struct snd_soc_card *card = platform_get_drvdata(pdev);
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

	if (card->snd_card)
		aml_pcm_status_sysfs_unregister_card(card->snd_card);

	aml_card_cleanup_jacks(card);

	if (priv->thread) {
		kthread_stop(priv->thread);
		priv->thread = NULL;
	}

	if (priv->irq_exception64 > 0)
		free_irq(priv->irq_exception64, NULL);

	aml_card_clean_reference(card);
}

static void aml_card_platform_shutdown(struct platform_device *pdev)
{
	struct snd_soc_card *card = platform_get_drvdata(pdev);
	struct aml_card_data *priv = snd_soc_card_get_drvdata(card);

	priv->av_mute_enable = 1;
	priv->spk_mute_enable = 1;
	aml_card_parse_gpios(pdev->dev.of_node, priv);

	if (priv->thread) {
		kthread_stop(priv->thread);
		priv->thread = NULL;
	}
}

static struct platform_driver aml_card = {
	.driver = {
		.name = "asoc-aml-card",
		.pm = &snd_soc_pm_ops,
		.of_match_table = auge_of_match,
#if IS_ENABLED(CONFIG_AMLOGIC_BOOT_TIME)
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
#endif
	},
	.probe = aml_card_probe,
	.remove = aml_card_remove,
	.shutdown = aml_card_platform_shutdown,
};

int __init aml_card_init(void)
{
	return platform_driver_register(&aml_card);
}

void __exit aml_card_exit(void)
{
	platform_driver_unregister(&aml_card);
}

#ifndef MODULE
module_init(aml_card_init);
module_exit(aml_card_exit);
MODULE_ALIAS("platform:asoc-aml-card");
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("ASoC aml Sound Card");
MODULE_AUTHOR("AMLogic, Inc.");
#endif
