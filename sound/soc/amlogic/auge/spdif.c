// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

//#define  DEBUG
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/platform_device.h>
#include <linux/init.h>
#include <linux/errno.h>
#include <linux/ioctl.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/clk.h>
#include <linux/extcon-provider.h>
#include <linux/pinctrl/consumer.h>
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/initval.h>
#include <sound/control.h>
#include <sound/soc.h>
#include <sound/pcm_params.h>
#include <sound/asoundef.h>
#include <linux/clk-provider.h>
#include <linux/regulator/consumer.h>
#include <linux/amlogic/pm.h>
#include <linux/clk-provider.h>
#include <linux/amlogic/cpu_version.h>

#include "ddr_mngr.h"
#include "spdif_hw.h"
#include "resample.h"
#include "resample_hw.h"
#include "spdif.h"
#include "spdif_match_table.h"
#include "sharebuffer.h"
#include "iec_info.h"
#include "audio_utils.h"
#include "card.h"
#include "audio_controller.h"
#include "audio_uevent.h"
#include "sound_init.h"

#define DRV_NAME "snd_spdif"

/* for debug */
/*#define __SPDIFIN_INSERT_CHNUM__*/

struct aml_spdif *spdif_priv[2];

static int aml_dai_set_spdif_sysclk(struct snd_soc_dai *cpu_dai,
				int clk_id, unsigned int freq, int dir);

static void aml_set_spdifclk(struct aml_spdif *p_spdif, int freq, bool tune);

enum SPDIF_SRC {
	SPDIFIN_PAD = 0,
	SPDIFOUT,
	NOAP,
	HDMIRX
};

struct aml_spdif {
	struct pinctrl *pin_ctl;
	struct aml_audio_controller *actrl;
	struct device *dev;
	struct clk *gate_spdifin;
	struct clk *gate_spdifout;
	struct clk *sysclk;
	struct notifier_block clk_nb;
	/* for 44100hz samplerate */
	struct clk *clk_src_cd;
	struct clk *fixed_clk;
	struct clk *clk_spdifin;
	struct clk *clk_spdifout;
	unsigned int sysclk_freq;
	/* bclk src selection */
	int irq_spdifin;
	struct toddr *tddr;
	struct frddr *fddr;

	unsigned int id;
	struct spdif_chipinfo *chipinfo;
	unsigned int clk_cont; /* CONTINUOUS CLOCK */

	int last_sample_rate_mode;
	/* last value for pc, pd */
	int pc_last;
	int pd_last;

	/* output audio codec type */
	enum aud_codec_types codec_type;

	/* mixer control vals */
	bool mute;
	bool pinmux_mute;
	int spdif_soft_mute;
	enum SPDIF_SRC spdifin_src;
	int clk_tuning_enable;
	bool spdifout_on;
	int same_src_on;
	int in_err_cnt;
	/* share buffer with module */
	enum sharebuffer_srcs samesource_sel;
	unsigned int l_src;
	unsigned int cp_src;
	unsigned int region_type;
	unsigned int syssrc_clk_rate;
	struct regulator *regulator_vcc3v3;
	struct regulator *regulator_vcc5v;
	int suspend_clk_off;
	int is_arc;
	bool earc_use_48k;
	/* Standardization value by normal setting */
	unsigned int standard_sysclk;

	/* stream ready to read audio type */
	bool rx_stable;
	struct delayed_work rx_stable_dwork;
	struct delayed_work mute_work;
};

unsigned int get_spdif_source_l_config(int id)
{
	return spdif_priv[id]->l_src;
}

unsigned int get_spdif_source_cp_config(int id)
{
	return spdif_priv[id]->cp_src;
}

unsigned int get_spdif_region_type_config(int id)
{
	return spdif_priv[id]->region_type;
}

#define to_aml_spdif(x)   container_of(x, struct aml_spdif, clk_nb)
#define SPDIF_BUFFER_BYTES (512 * 1024 * 2)
static const struct snd_pcm_hardware aml_spdif_hardware = {
	.info =
		SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID |
		SNDRV_PCM_INFO_INTERLEAVED |
	    SNDRV_PCM_INFO_BLOCK_TRANSFER | SNDRV_PCM_INFO_PAUSE,
	.formats =
	    SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S24_LE |
	    SNDRV_PCM_FMTBIT_S32_LE,

	.period_bytes_min = 64,
	.period_bytes_max = 128 * 1024,
	.periods_min = 2,
	.periods_max = 1024,
	.buffer_bytes_max = SPDIF_BUFFER_BYTES,

	.rate_min = 8000,
	.rate_max = 192000,
	.channels_min = 2,
	.channels_max = 32,
};

void aml_spdifout_enable(int spdif_id, bool is_enable, bool reenable)
{
	struct aml_spdif *p_spdif = spdif_priv[spdif_id];
	int spdif_reg_mute = 0;

	if (!is_enable)
		aml_spdifout_mute_without_actrl(p_spdif->id, false, true);

	spdifout_enable(spdif_id, is_enable, reenable);

	if (is_enable) {
		udelay(9);
		if (p_spdif->spdif_soft_mute)
			spdif_reg_mute =  p_spdif->mute;
		aml_spdifout_mute_without_actrl(p_spdif->id, true, spdif_reg_mute);
	}
}

static void aml_spdif_out_reset(unsigned int spdif_id)
{
	if (spdif_priv[spdif_id]->spdifout_on)
		return;

	aml_audio_reset(spdif_priv[spdif_id]->chipinfo->out_reset_reg_offset,
		spdif_priv[spdif_id]->chipinfo->out_reset_reg_shift,
		false);
}

static void spdif_sharebuffer_prepare(struct snd_pcm_substream *substream,
	struct aml_spdif *p_spdif)
{
	bool valid;
	struct samesrc_ops *ops = NULL;
	struct clk *clk;

	if (!p_spdif->fddr)
		return;

	valid = aml_check_sharebuffer_valid(p_spdif->fddr,
			p_spdif->samesource_sel);
	clk = p_spdif->sysclk;

	if (!valid)
		return;

	ops = get_samesrc_ops(p_spdif->samesource_sel);
	if (ops) {
		if (ops->prepare && p_spdif->chipinfo)
			ops->prepare(substream,
				p_spdif->fddr,
				p_spdif->samesource_sel,
				0,
				p_spdif->codec_type,
				1,
				p_spdif->chipinfo->separate_tohdmitx_en
				);
		if ((p_spdif->standard_sysclk % 11025 == 0) &&
			!IS_ERR(p_spdif->clk_src_cd)) {
			pr_debug("%s() %d, samesource 44k\n", __func__, __LINE__);
			clk = p_spdif->clk_src_cd;
		}
		if (ops->set_clks)
			ops->set_clks(p_spdif->samesource_sel,
				clk,
				p_spdif->sysclk_freq, 1);
	}
}

static void spdif_sharebuffer_trigger(struct aml_spdif *p_spdif,
	int channels, int cmd)
{
	bool valid;
	struct samesrc_ops *ops = NULL;

	if (!p_spdif->fddr)
		return;

	valid = aml_check_sharebuffer_valid(p_spdif->fddr,
			p_spdif->samesource_sel);

	if (!valid)
		return;

	ops = get_samesrc_ops(p_spdif->samesource_sel);
	if (ops && ops->trigger) {
		int reenable = 0;

		if (channels > 2)
			reenable = 1;
		ops->trigger(cmd,
			p_spdif->samesource_sel,
			reenable);
	}
}

static void spdif_sharebuffer_mute(struct aml_spdif *p_spdif, bool mute)
{
	bool valid;
	struct samesrc_ops *ops = NULL;

	if (!p_spdif->fddr)
		return;

	valid = aml_check_sharebuffer_valid(p_spdif->fddr,
			p_spdif->samesource_sel);

	if (!valid)
		return;

	ops = get_samesrc_ops(p_spdif->samesource_sel);
	if (ops && ops->mute)
		ops->mute(p_spdif->samesource_sel, mute);
}

static void spdif_sharebuffer_free(struct aml_spdif *p_spdif,
	struct snd_pcm_substream *substream)
{
	bool valid;
	struct samesrc_ops *ops = NULL;

	if (!p_spdif->fddr)
		return;

	valid = aml_check_sharebuffer_valid(p_spdif->fddr,
			p_spdif->samesource_sel);

	if (!valid)
		return;

	ops = get_samesrc_ops(p_spdif->samesource_sel);
	if (ops && ops->hw_free) {
		ops->hw_free(substream,
			p_spdif->fddr, p_spdif->samesource_sel, 1);
	}
}

static int ss_prepare(struct snd_pcm_substream *substream,
			void *pfrddr,
			int samesource_sel,
			int lane_i2s,
			enum aud_codec_types type,
			int share_lvl,
			int separated)
{
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct samesrc_ops *ops = NULL;
	int spdif_id = -1;
	struct aml_spdif *p_spdif;

	if (!rtd)
		return -EINVAL;

	ops = get_samesrc_ops(samesource_sel);
	if (ops && ops->private) {
		p_spdif = ops->private;
		if (p_spdif->spdifout_on)
			return 0;
		/* first mute hw for pop, unmute it when trigger start */
		aml_spdif_out_mute(p_spdif->actrl, p_spdif->id, true);
	}

	pr_debug("%s() %d, lvl %d\n", __func__, __LINE__, share_lvl);
	if (samesource_sel >= SHAREBUFFER_SPDIFA &&
	    samesource_sel <= SHAREBUFFER_SPDIFB) {
		spdif_id = samesource_sel - SHAREBUFFER_SPDIFA;
	}

	if (get_hdmitx_audio_src(rtd->card) == spdif_id) {
		pr_info("hdmitx src switch to spdif %d\n", spdif_id);
		set_spdif_to_hdmitx_id(spdif_id);
	}
#ifdef CONFIG_AMLOGIC_DPTX
	if (get_dp_tx_audio_src(rtd->card) == spdif_id) {
		pr_info("hdmitx src switch to spdif %d\n", spdif_id);
		set_spdif_to_dptx_id(spdif_id);
	}
#endif
	sharebuffer_prepare(substream,
		pfrddr,
		samesource_sel,
		lane_i2s,
		type,
		share_lvl,
		separated);

	if (ops && ops->private) {
		p_spdif = ops->private;

		p_spdif->same_src_on = 1;
		if (p_spdif->samesource_sel != SHAREBUFFER_NONE &&
		    get_samesrc_ops(p_spdif->samesource_sel) &&
		    get_samesrc_ops(p_spdif->samesource_sel)->prepare) {
			share_lvl++;
			get_samesrc_ops(p_spdif->samesource_sel)->prepare(substream,
				pfrddr,
				p_spdif->samesource_sel,
				lane_i2s,
				type,
				share_lvl,
				separated);
		}
	}

	return 0;
}

static int ss_set_clk(int samesource_sel,
		struct clk *clk_src, int rate, int same)
{
	struct samesrc_ops *ops = NULL;
	struct aml_spdif *p_spdif;

	ops = get_samesrc_ops(samesource_sel);
	if (ops && ops->private) {
		p_spdif = ops->private;
		if (p_spdif->spdifout_on)
			return 0;
	}

	spdif_set_audio_clk(samesource_sel - 3,
		clk_src,
		rate, same, false);

	if (ops && ops->private) {
		p_spdif = ops->private;

		if (p_spdif->samesource_sel != SHAREBUFFER_NONE &&
		    get_samesrc_ops(p_spdif->samesource_sel) &&
		    get_samesrc_ops(p_spdif->samesource_sel)->set_clks) {
			ops = get_samesrc_ops(p_spdif->samesource_sel);
			/* coverity[null_field:SUPPRESS] */
			ops->set_clks(p_spdif->samesource_sel,
				clk_src,
				rate, 1);
		}
	}

	return 0;
}

static int ss_free(struct snd_pcm_substream *substream,
	void *pfrddr, int samesource_sel, int share_lvl)
{
	struct samesrc_ops *ops = NULL;
	struct aml_spdif *p_spdif;

	ops = get_samesrc_ops(samesource_sel);
	if (ops && ops->private) {
		p_spdif = ops->private;
		if (p_spdif->spdifout_on)
			return 0;
	}

	pr_info("%s() samesrc %d, lvl %d\n",
		__func__, samesource_sel, share_lvl);
	if (aml_check_sharebuffer_valid(pfrddr,
			samesource_sel)) {
		sharebuffer_free(substream,
			pfrddr, samesource_sel, share_lvl);
	}

	if (ops && ops->private) {
		p_spdif = ops->private;

		p_spdif->same_src_on = 0;
		if (p_spdif->samesource_sel != SHAREBUFFER_NONE &&
		    get_samesrc_ops(p_spdif->samesource_sel) &&
		    get_samesrc_ops(p_spdif->samesource_sel)->hw_free) {
			share_lvl++;
			get_samesrc_ops(p_spdif->samesource_sel)->hw_free(substream,
				pfrddr,
				p_spdif->samesource_sel,
				share_lvl);
		}
	}

	return 0;
}

static int ss_trigger(int cmd, int samesource_sel, bool reenable)
{
	struct samesrc_ops *ops = NULL;
	struct aml_spdif *p_spdif;

	ops = get_samesrc_ops(samesource_sel);
	if (ops && ops->private) {
		p_spdif = ops->private;
		if (p_spdif->spdifout_on)
			return 0;
	}
	pr_debug("%s() ss %d\n", __func__, samesource_sel);
	sharebuffer_trigger(cmd,
		samesource_sel, reenable);

	if (ops && ops->private) {
		p_spdif = ops->private;

		if (p_spdif->samesource_sel != SHAREBUFFER_NONE &&
		    get_samesrc_ops(p_spdif->samesource_sel) &&
		    get_samesrc_ops(p_spdif->samesource_sel)->trigger) {
			get_samesrc_ops(p_spdif->samesource_sel)->trigger(cmd,
				p_spdif->samesource_sel,
				reenable);
		}
	}

	return 0;
}

static void ss_mute(int samesource_sel, bool mute)
{
	struct samesrc_ops *ops = NULL;
	int spdif_reg_mute = mute;
	struct aml_spdif *p_spdif;

	ops = get_samesrc_ops(samesource_sel);
	if (ops && ops->private) {
		p_spdif = ops->private;
		if (p_spdif->spdifout_on)
			return;
	}

	pr_debug("%s() %d, mute %d, id %d\n", __func__, __LINE__,
		mute, samesource_sel - 3);

	if (ops && ops->private) {
		p_spdif = ops->private;
		if (p_spdif->spdif_soft_mute)
			spdif_reg_mute =  p_spdif->mute;
		aml_spdifout_mute_without_actrl(samesource_sel - 3, !mute, spdif_reg_mute);

		if (p_spdif->samesource_sel != SHAREBUFFER_NONE &&
		    get_samesrc_ops(p_spdif->samesource_sel) &&
		    get_samesrc_ops(p_spdif->samesource_sel)->mute) {
			get_samesrc_ops(p_spdif->samesource_sel)->mute(p_spdif->samesource_sel,
				mute);
		}
	}
}

struct samesrc_ops spdifa_ss_ops = {
	.prepare = ss_prepare,
	.trigger = ss_trigger,
	.hw_free = ss_free,
	.set_clks = ss_set_clk,
	.mute	 = ss_mute,
	.reset	 = aml_spdif_out_reset,
};

struct samesrc_ops spdifb_ss_ops = {
	.prepare = ss_prepare,
	.trigger = ss_trigger,
	.hw_free = ss_free,
	.set_clks = ss_set_clk,
	.mute    = ss_mute,
	.reset	 = aml_spdif_out_reset,
};

int spdifout_get_lane_mask_version(int id)
{
	int ret = SPDIFOUT_LANE_MASK_V1;

	if (spdif_priv[id] && spdif_priv[id]->chipinfo)
		ret = spdif_priv[id]->chipinfo->spdifout_lane_mask;

	return ret;
}

unsigned int spdif_get_codec(int id)
{
	if (id < 0 || id > 1)
		id = 0;

	if (spdif_priv[id])
		return spdif_priv[id]->codec_type;
	return 0;
}

static int spdifin_samplerate_get_enum(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	int val = spdifin_get_sample_rate();

	if (val == 0x7)
		val = 0;
	else
		val += 1;

	ucontrol->value.integer.value[0] = val;

	return 0;
}

static const struct soc_enum spdif_audio_type_enum =
	SOC_ENUM_SINGLE(SND_SOC_NOPM, 0, ARRAY_SIZE(audio_type_texts),
			audio_type_texts);

static int spdifin_check_audio_type(void)
{
	int total_num = sizeof(type_texts) / sizeof(struct spdif_audio_info);
	int pc = spdifin_get_audio_type();
	int audio_type = 0;
	int i;
	bool is_raw = spdifin_get_ch_status0to31() & IEC958_AES0_NONAUDIO;

	/*
	 * Raw->pcm case, the HW Pc & Pd would keep the value.
	 * So we need check channel status first.
	 * If it's non-pcm audio, then get the audio type from Pc reg.
	 */
	if (!is_raw)
		return 0;

	/* loop from 1 to skip 0 which is LPCM */
	for (i = 1; i < total_num; i++) {
		if (pc == type_texts[i].pc) {
			audio_type = type_texts[i].aud_type;
			break;
		}
	}

	return audio_type;
}

static int spdifin_audio_type_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component;
	struct aml_spdif *p_spdif;

	component = snd_kcontrol_chip(kcontrol);
	if (!component)
		return -EINVAL;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -EINVAL;

	if (p_spdif->rx_stable)
		ucontrol->value.enumerated.item[0] = spdifin_check_audio_type();
	else
		ucontrol->value.enumerated.item[0] = ARRAY_SIZE(audio_type_texts) - 1;

	return 0;
}

static int aml_spdif_platform_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct aml_spdif *p_spdif = dev_get_drvdata(&pdev->dev);
	struct pinctrl_state *pstate = NULL;
	int stream = SNDRV_PCM_STREAM_PLAYBACK;

	if ((p_spdif->chipinfo && p_spdif->chipinfo->regulator) ||
	    (p_spdif->suspend_clk_off && !is_pm_s2idle_mode())) {
		/* warning:parent clk already close */
		if (__clk_is_enabled(clk_get_parent(p_spdif->clk_spdifout))) {
			if (!IS_ERR(p_spdif->clk_spdifout)) {
				while (__clk_is_enabled(p_spdif->clk_spdifout))
					clk_disable_unprepare(p_spdif->clk_spdifout);
			}
		}

		if (!IS_ERR(p_spdif->clk_spdifin)) {
			while (__clk_is_enabled(p_spdif->clk_spdifin))
				clk_disable_unprepare(p_spdif->clk_spdifin);
		}

		if (!IS_ERR_OR_NULL(p_spdif->regulator_vcc5v))
			regulator_disable(p_spdif->regulator_vcc5v);
		if (!IS_ERR_OR_NULL(p_spdif->regulator_vcc3v3))
			regulator_disable(p_spdif->regulator_vcc3v3);
	}

	if (!IS_ERR_OR_NULL(p_spdif->pin_ctl)) {
		pstate = pinctrl_lookup_state(p_spdif->pin_ctl, "spdif_pins_mute");
		if (!IS_ERR_OR_NULL(pstate))
			pinctrl_select_state(p_spdif->pin_ctl, pstate);
	}
	aml_spdif_enable(p_spdif->actrl, stream, p_spdif->id, false);


	pr_debug("%s is mute\n", __func__);
	return 0;
}

static int aml_spdif_platform_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct aml_spdif *p_spdif = dev_get_drvdata(&pdev->dev);
	struct pinctrl_state *state = NULL;
	int stream = SNDRV_PCM_STREAM_PLAYBACK;
	int ret = 0;

	if ((p_spdif->chipinfo && p_spdif->chipinfo->regulator) ||
	    (p_spdif->suspend_clk_off && !is_pm_s2idle_mode())) {
		if (!IS_ERR(p_spdif->clk_spdifout)) {
			ret = clk_set_parent(p_spdif->clk_spdifout, NULL);
			if (ret)
				dev_warn(&pdev->dev, "Can't set spdif clk_spdifout parent as null\n");
			ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->sysclk);
			if (ret)
				dev_warn(&pdev->dev, "Can't set spdif clk_spdifout parent\n");
			clk_prepare_enable(p_spdif->clk_spdifout);
		}

		if (!IS_ERR(p_spdif->clk_spdifin)) {
			ret = clk_set_parent(p_spdif->clk_spdifin, NULL);
			if (ret)
				dev_warn(&pdev->dev, "Can't set spdif clk_spdifout parent as null\n");
			ret = clk_set_parent(p_spdif->clk_spdifin, p_spdif->fixed_clk);
			if (ret)
				dev_warn(&pdev->dev, "Can't set spdif clk_spdifout parent\n");
			clk_prepare_enable(p_spdif->clk_spdifin);
		}
		aml_set_spdifclk(p_spdif, p_spdif->sysclk_freq, false);

		if (!IS_ERR_OR_NULL(p_spdif->regulator_vcc5v))
			ret = regulator_enable(p_spdif->regulator_vcc5v);
		if (ret)
			dev_err(&pdev->dev, "regulator spdif5v enable failed:   %d\n", ret);

		if (!IS_ERR_OR_NULL(p_spdif->regulator_vcc3v3))
			ret = regulator_enable(p_spdif->regulator_vcc3v3);
		if (ret)
			dev_err(&pdev->dev, "regulator spdif3v3 enable failed:   %d\n", ret);
	}

	/* if use soft mute, must restore the spdif function */
	if (!IS_ERR_OR_NULL(p_spdif->pin_ctl) && (p_spdif->spdif_soft_mute || !p_spdif->mute)) {
		state = pinctrl_lookup_state
		(p_spdif->pin_ctl, "spdif_pins");
		if (!IS_ERR_OR_NULL(state))
			pinctrl_select_state(p_spdif->pin_ctl, state);
	}

	aml_spdif_enable(p_spdif->actrl, stream, p_spdif->id, true);

	pr_debug("%s is unmute\n", __func__);

	return 0;
}

static void aml_spdif_platform_shutdown(struct platform_device *pdev)
{
	struct aml_spdif *p_spdif = dev_get_drvdata(&pdev->dev);
	struct pinctrl_state *pstate = NULL;
	int stream = SNDRV_PCM_STREAM_PLAYBACK;
	int ret = 0;

	if (!IS_ERR_OR_NULL(p_spdif->pin_ctl)) {
		pstate = pinctrl_lookup_state
		(p_spdif->pin_ctl, "spdif_pins_mute");
		if (!IS_ERR_OR_NULL(pstate))
			pinctrl_select_state(p_spdif->pin_ctl, pstate);
	}
	aml_spdif_enable(p_spdif->actrl, stream, p_spdif->id, false);

	if (!IS_ERR_OR_NULL(p_spdif->regulator_vcc5v))
		regulator_disable(p_spdif->regulator_vcc5v);
	if (!IS_ERR_OR_NULL(p_spdif->regulator_vcc3v3))
		regulator_disable(p_spdif->regulator_vcc3v3);
	if ((!IS_ERR(p_spdif->sysclk)) && ((aml_return_chip_id() == CLK_NOTIFY_CHIP_ID) ||
		(aml_return_chip_id() == CLK_NOTIFY_CHIP_ID_T3X))) {
		if (p_spdif->id == 0) {
			ret = clk_notifier_unregister(p_spdif->sysclk, &p_spdif->clk_nb);
			if (ret)
				return;
		}
	}
	if (!IS_ERR_OR_NULL(p_spdif->clk_spdifout)) {
		int count = 0;

		for (;;) {
			if (__clk_is_enabled(p_spdif->clk_spdifout)) {
				clk_disable_unprepare(p_spdif->clk_spdifout);
				count++;
			} else {
				break;
			}
			if (count > 100) {
				dev_info(&pdev->dev, "too many clk_spdifout cnt\n");
				break;
			}
		}
	}
}

static int spdif_format_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component;
	struct aml_spdif *p_spdif;

	component = snd_kcontrol_chip(kcontrol);
	if (!component)
		return -1;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -1;

	ucontrol->value.enumerated.item[0] = p_spdif->codec_type;

	return 0;
}

static int spdif_format_set_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component;
	struct aml_spdif *p_spdif;
	int index = ucontrol->value.enumerated.item[0];

	component = snd_kcontrol_chip(kcontrol);
	if (!component)
		return -1;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -1;

	if (index >= 10) {
		pr_err("bad parameter for spdif format set\n");
		return -1;
	}
	p_spdif->codec_type = index;

	return 0;
}

static int aml_audio_get_spdif_mute(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	ucontrol->value.integer.value[0] = p_spdif->mute;

	return 0;
}

static void mute_work_func(struct work_struct *p_work)
{
	struct aml_spdif *p_spdif = container_of(to_delayed_work(p_work),
			struct aml_spdif, mute_work);

	if (aml_spdif_out_get_mute(p_spdif->actrl, p_spdif->id) != p_spdif->mute)
		aml_spdif_out_mute(p_spdif->actrl, p_spdif->id, p_spdif->mute);
}

static void aml_spdif_pinmux_mute(struct aml_spdif *p_spdif, bool pinmux_mute)
{
	struct pinctrl_state *state = NULL;

	if (pinmux_mute) {
		state = pinctrl_lookup_state(p_spdif->pin_ctl, "spdif_pins_mute");
		if (!IS_ERR_OR_NULL(state))
			pinctrl_select_state(p_spdif->pin_ctl, state);
	} else {
		state = pinctrl_lookup_state(p_spdif->pin_ctl, "spdif_pins");
		if (!IS_ERR_OR_NULL(state))
			pinctrl_select_state(p_spdif->pin_ctl, state);
	}
	p_spdif->pinmux_mute = pinmux_mute;
}

static int aml_audio_get_spdif_pinmux_mute(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	ucontrol->value.integer.value[0] = p_spdif->pinmux_mute;
	return 0;
}

static int aml_audio_set_spdif_pinmux_mute(struct snd_kcontrol *kcontrol,
				    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	bool pinmux_mute = !!ucontrol->value.integer.value[0];

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	if (IS_ERR_OR_NULL(p_spdif->pin_ctl)) {
		pr_err("%s(), no pinctrl", __func__);
		return 0;
	}
	aml_spdif_pinmux_mute(p_spdif, pinmux_mute);
	return 0;
}

static int aml_audio_set_spdif_mute(struct snd_kcontrol *kcontrol,
				    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	bool mute = !!ucontrol->value.integer.value[0];

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	if (!p_spdif->spdif_soft_mute) {
		if (IS_ERR_OR_NULL(p_spdif->pin_ctl)) {
			pr_err("%s(), no pinctrl", __func__);
			return 0;
		}
		aml_spdif_pinmux_mute(p_spdif, mute);
	} else {
		if (!p_spdif->is_arc || mute || p_spdif->codec_type != AUD_CODEC_TYPE_DTS) {
			if (aml_spdif_out_get_mute(p_spdif->actrl, p_spdif->id) != mute)
				aml_spdif_out_mute(p_spdif->actrl, p_spdif->id, mute);
		} else {
			/* for avrs which don't support dts format, so can't send dts data.
			 * when spdif dual output dts when audio output devices is speaker,
			 * audio output devices switch  from speaker to arc, if the data
			 * format is still dts, then unmute it later and audio hal will
			 * change the output data format later.
			 */
			schedule_delayed_work(&p_spdif->mute_work, msecs_to_jiffies(30));
		}
	}

	p_spdif->mute = mute;

	return 0;
}

static const char *const spdifin_src_texts[] = {
	"spdifin pad", "spdifout", "N/A", "HDMIRX"
};

const struct soc_enum spdifin_src_enum =
	SOC_ENUM_SINGLE(SND_SOC_NOPM, 0, ARRAY_SIZE(spdifin_src_texts),
	spdifin_src_texts);

static int spdifin_source_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	ucontrol->value.enumerated.item[0] = p_spdif->spdifin_src;

	return 0;
}

static int spdifin_source_set_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	int src = ucontrol->value.enumerated.item[0];

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	if (src > 3) {
		pr_err("bad parameter for spdifin src set\n");
		return -1;
	}
	spdifin_set_src(src);
	p_spdif->spdifin_src = src;

	return 0;
}

int spdif_set_audio_clk(int id, struct clk *clk_src,
		int rate, int same, bool tune)
{
	int ret = 0;

	if (spdif_priv[id]->spdifout_on && same) {
		pr_debug("spdif priority");
		return 0;
	}

	if (rate == 0)
		return 0;

	ret = clk_set_parent(spdif_priv[id]->clk_spdifout, clk_src);
	if (ret)
		pr_err("%s Can't set clk_spdifout parent\n", __func__);

	if (!tune)
		clk_set_rate(spdif_priv[id]->clk_spdifout, rate);

	ret = clk_prepare_enable(spdif_priv[id]->clk_spdifout);

	if (ret) {
		pr_err("%s Can't enable clk_spdifout clock, ret %d\n",
		__func__, ret);
	}
	return 0;
}

static int spdif_clk_get(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component;
	struct aml_spdif *p_spdif;

	component = snd_kcontrol_chip(kcontrol);
	if (!component)
		return -EINVAL;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -EINVAL;

	ucontrol->value.enumerated.item[0] =
			clk_get_rate(p_spdif->clk_spdifout);
	return 0;
}

static int spdif_clk_set(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	int sysclk;
	int value;

	if (!component)
		return -EINVAL;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -EINVAL;

	sysclk = p_spdif->sysclk_freq;
	value = ucontrol->value.enumerated.item[0];

	if (value > 2000000 || value < 0) {
		pr_err("Fine spdif sysclk setting range(0~2000000), %d\n",
				value);
		return 0;
	}
	value = value - 1000000;
	sysclk += value;

	aml_set_spdifclk(p_spdif, sysclk, true);

	return 0;
}

static int spdif_get_cs(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	int id;

	if (!component)
		return -EINVAL;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -EINVAL;

	id = p_spdif->id;

	ucontrol->value.integer.value[0] = spdif_get_channel_status0(id);
	return 0;
}

#define SPDIF_CS_L_SRC          0x1
#define SPDIF_CS_CP_SRC         0x4
#define SPDIF_CS_REGION_SRC     0x2

/*
 * func: set spdif channels status
 * kcontrol value: lower 16 bits are config masks, higher 16 bits are
 * corrisponding config value.
 */
static int spdif_set_cs(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component;
	struct aml_spdif *p_spdif;
	int value = ucontrol->value.integer.value[0];
	int mask = value & 0xffff;
	int val = value >> 16;
	int status0;

	component = snd_kcontrol_chip(kcontrol);
	if (!component)
		return -EINVAL;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -EINVAL;

	status0 = spdif_get_channel_status0(p_spdif->id);

	/* L src bit */
	if (mask & SPDIF_CS_L_SRC) {
		if (val & SPDIF_CS_L_SRC) {
			status0 |= (IEC958_AES1_CON_ORIGINAL << 8);
			p_spdif->l_src = 1;
		} else {
			status0 &= ~(IEC958_AES1_CON_ORIGINAL << 8);
			p_spdif->l_src = 0;
		}
	}
	if (mask & SPDIF_CS_CP_SRC) {
		if (val & SPDIF_CS_CP_SRC) {
			status0 |= SPDIF_CS_CP_SRC;
			p_spdif->cp_src = 1;
		} else {
			status0 &= ~SPDIF_CS_CP_SRC;
			p_spdif->cp_src = 0;
		}
	}
	if (mask & SPDIF_CS_REGION_SRC) {
		status0 &= ~(IEC958_AES1_CON_CATEGORY << 8);//clear category codes
		switch (val) {
		case 0:
			p_spdif->region_type = IEC958_AES1_CON_DAB_USA;
			break;
		case 1:
			p_spdif->region_type = IEC958_AES1_CON_DAB_EUROPE;
			break;
		case 2:
			p_spdif->region_type = IEC958_AES1_CON_DAB_JAPAN;
			break;
		default:
			p_spdif->region_type = IEC958_AES1_CON_SOFTWARE;
			break;
		}
		status0 |= (p_spdif->region_type << 8);
	}
	pr_info("%s(), status0=%#x\n", __func__, status0);
	spdif_set_channel_status0(p_spdif->id, status0);
	return 0;
}

static int spdif_channel_status_get(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	struct soc_mixer_control *mc = (struct soc_mixer_control *)kcontrol->private_value;
	unsigned int val;

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;
	if (!mc) {
		pr_err("%s: mc is NULL\n", __func__);
		return -EINVAL;
	}

	val = spdif_get_channel_status_n(p_spdif->id, mc->reg);
	ucontrol->value.integer.value[0] = val;
	return 0;
}

static int spdif_channel_status_set(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	struct soc_mixer_control *mc = (struct soc_mixer_control *)kcontrol->private_value;

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;
	if (!mc) {
		pr_err("%s: mc is NULL\n", __func__);
		return -EINVAL;
	}

	spdif_set_channel_status_n(p_spdif->id, mc->reg, (int)ucontrol->value.integer.value[0]);

	return 0;
}

static const struct snd_kcontrol_new snd_spdif_controls[] = {
	SOC_ENUM_EXT("SPDIFIN audio samplerate",
				spdifin_sample_rate_enum,
				spdifin_samplerate_get_enum,
				NULL),

	SOC_ENUM_EXT("SPDIFIN Audio Type",
				spdif_audio_type_enum,
				spdifin_audio_type_get_enum,
				NULL),

	SOC_ENUM_EXT("Audio spdif format",
				aud_codec_type_enum,
				spdif_format_get_enum,
				spdif_format_set_enum),

	SOC_SINGLE_BOOL_EXT("Audio spdif mute",
				0, aml_audio_get_spdif_mute,
				aml_audio_set_spdif_mute),

	SOC_ENUM_EXT("Audio spdifin source",
				spdifin_src_enum,
				spdifin_source_get_enum,
				spdifin_source_set_enum),

#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
	SOC_SINGLE_BOOL_EXT("Audio hdmi-out mute",
				0, aml_get_hdmi_out_audio,
				aml_set_hdmi_out_audio),
#endif

	SOC_SINGLE_EXT("spdif out channel status",
				0, 0, 0xffffffff, 0,
				spdif_get_cs,
				spdif_set_cs),
	SOC_SINGLE_EXT("spdif out ch2 status",
				2, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("spdif out ch3 status",
				3, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("spdif out ch4 status",
				4, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("spdif out ch5 status",
				5, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("SPDIF CLK Fine Setting",
				0, 0, 2000000, 0,
				spdif_clk_get,
				spdif_clk_set),
	SOC_SINGLE_BOOL_EXT("Audio spdif pinmux mute",
				0, aml_audio_get_spdif_pinmux_mute,
				aml_audio_set_spdif_pinmux_mute),
};

static int spdif_b_format_get_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component;
	struct aml_spdif *p_spdif;

	component = snd_kcontrol_chip(kcontrol);
	if (!component)
		return -EINVAL;

	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return -EINVAL;

	ucontrol->value.enumerated.item[0] = p_spdif->codec_type;
	return 0;
}

static int spdif_b_format_set_enum(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct aml_spdif *p_spdif;
	int index = ucontrol->value.enumerated.item[0];

	if (!component)
		return 0;
	p_spdif = snd_soc_component_get_drvdata(component);
	if (!p_spdif)
		return 0;

	if (index > HIGH_SR_STEREO_LPCM) {
		pr_err("bad parameter for spdif format set\n");
		return -1;
	}
	p_spdif->codec_type = index;
	return 0;
}

static const struct snd_kcontrol_new snd_spdif_b_controls[] = {
	SOC_SINGLE_BOOL_EXT("Audio spdif_b mute",
				0, aml_audio_get_spdif_mute,
				aml_audio_set_spdif_mute),
	SOC_ENUM_EXT("Audio spdif_b format",
				aud_codec_type_enum,
				spdif_b_format_get_enum,
				spdif_b_format_set_enum),
	SOC_SINGLE_EXT("SPDIF_B CLK Fine Setting",
				0, 0, 2000000, 0,
				spdif_clk_get, spdif_clk_set),
	SOC_SINGLE_EXT("spdif_b out channel status",
				0, 0, 0xffffffff, 0,
				spdif_get_cs,
				spdif_set_cs),
	SOC_SINGLE_EXT("spdif_b out ch2 status",
				2, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("spdif_b out ch3 status",
				3, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("spdif_b out ch4 status",
				4, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_EXT("spdif_b out ch5 status",
				5, 0, 0xffffffff, 0,
				spdif_channel_status_get,
				spdif_channel_status_set),
	SOC_SINGLE_BOOL_EXT("Audio spdif_b pinmux mute",
				0, aml_audio_get_spdif_pinmux_mute,
				aml_audio_set_spdif_pinmux_mute),
};

#define SPDIFIN_ERR_CNT 100
static void spdifin_status_event(struct aml_spdif *p_spdif)
{
	int intrpt_status;

	if (!p_spdif)
		return;

	if (!p_spdif->chipinfo)
		return;

	/* interrupt status, check and clear by reg_clk_interrupt */
	intrpt_status = aml_spdifin_status_check(p_spdif->actrl);

	/* clear irq bits immediately */
	aml_spdifin_clr_irq(p_spdif->actrl,
			p_spdif->chipinfo->clr_irq_all_bits,
			intrpt_status & 0xff);

	if (intrpt_status & 0x1)
		pr_info("over flow!!\n");
	if (intrpt_status & 0x2)
		pr_info("parity error\n");

	if (intrpt_status & 0x4) {
		int mode = (intrpt_status >> 28) & 0x7;

		pr_debug("sample rate, mode:%x\n", mode);
		if (mode == 0x7 || (((intrpt_status >> 18) & 0x3ff) == 0x3ff)) {
			p_spdif->in_err_cnt++;
			if (p_spdif->in_err_cnt > SPDIFIN_ERR_CNT) {
				pr_err("Not detect sample rate, spdifin may be disconnected\n");
				p_spdif->in_err_cnt = 0;
			}
			audio_send_uevent(p_spdif->dev, SPDIFIN_NEW_SAMPLE_RATE_EVENT, 0);
		} else if (mode >= 0) {
			if (p_spdif->last_sample_rate_mode != mode) {
				pr_info("Event: 28, new sample rate:%s\n",
					spdifin_samplerate[mode + 1]);
				audio_send_uevent(p_spdif->dev, SPDIFIN_NEW_SAMPLE_RATE_EVENT, 1);
			}
		}
		p_spdif->last_sample_rate_mode = mode;

	}

	if (p_spdif->chipinfo->pcpd_separated) {
		if (intrpt_status & 0x8) {
			pr_debug("Pc changed, try to read spdifin audio type\n");
			audio_send_uevent(p_spdif->dev, SPDIFIN_NEW_AUDIO_TYPE_EVENT, 1);
		}
		if (intrpt_status & 0x10)
			pr_debug("Pd changed\n");
	} else {
		if (intrpt_status & 0x8)
			pr_debug("CH status changed\n");

		if (intrpt_status & 0x10) {
			int val = spdifin_get_ch_status0to31();
			int pc_v = (val >> 16) & 0xffff;
			int pd_v = val & 0xffff;

			if (pc_v != p_spdif->pc_last) {
				p_spdif->pc_last = pc_v;
				pr_info("Pc changed\n");
			}
			if (pd_v != p_spdif->pd_last) {
				p_spdif->pd_last = pd_v;
				pr_info("Pd changed\n");
			}
		}
	}

	if (intrpt_status & 0x20) {
		pr_info("nonpcm to pcm\n");
		audio_send_uevent(p_spdif->dev, SPDIFIN_NEW_AUDIO_TYPE_EVENT, 0);
	}

	if (intrpt_status & 0x40) {
		pr_info("valid changed, valid is %d\n", (intrpt_status >> 31) & 0x1);
		audio_send_uevent(p_spdif->dev,
			SPDIFIN_NEW_VALID_EVENT, (intrpt_status >> 31) & 0x1);
	}
}

static irqreturn_t aml_spdif_ddr_isr(int irq, void *devid)
{
	struct snd_pcm_substream *substream =
		(struct snd_pcm_substream *)devid;

	if (!snd_pcm_running(substream))
		return IRQ_HANDLED;

	snd_pcm_period_elapsed(substream);

	return IRQ_HANDLED;
}

/* detect PCM/RAW and sample changes by the source */
static irqreturn_t aml_spdifin_status_isr(int irq, void *devid)
{
	struct aml_spdif *p_spdif = (struct aml_spdif *)devid;

	spdifin_status_event(p_spdif);

	return IRQ_HANDLED;
}

static int release_spdif_same_src(struct aml_spdif *p_spdif,
		struct snd_pcm_substream *substream)
{
	int samesource_sel = p_spdif->id + SHAREBUFFER_SPDIFA;
	struct samesrc_ops *ops = get_samesrc_ops(samesource_sel);

	if (!ops || !ops->fr || !ops->hw_free)
		return 0;

	pr_info("%s(), %d src sel %d\n", __func__, __LINE__, samesource_sel);
	ops->hw_free(substream, ops->fr, samesource_sel, ops->share_lvl);

	return 0;
}

static irqreturn_t aml_spdifin_isr(int irq, void *devid)
{
	(void)devid;
	return IRQ_WAKE_THREAD;
}

static int aml_spdif_open(struct snd_soc_component *component,
			  struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct device *dev = snd_soc_rtd_to_cpu(rtd, 0)->dev;
	struct aml_spdif *p_spdif = (struct aml_spdif *)
		snd_soc_dai_get_drvdata(snd_soc_rtd_to_cpu(rtd, 0));
	int ret = 0;

	snd_soc_set_runtime_hwparams(substream, &aml_spdif_hardware);
	snd_pcm_lib_preallocate_pages(substream, SNDRV_DMA_TYPE_DEV,
		dev, SPDIF_BUFFER_BYTES / 2, SPDIF_BUFFER_BYTES);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		/* first mute hw for pop, unmute it when trigger start */
		aml_spdif_out_mute(p_spdif->actrl, p_spdif->id, true);
		if (p_spdif->same_src_on)
			release_spdif_same_src(p_spdif, substream);

		p_spdif->spdifout_on = true;

		p_spdif->fddr = aml_audio_register_frddr(dev,
			aml_spdif_ddr_isr, substream, false);
		if (!p_spdif->fddr) {
			ret = -ENXIO;
			dev_err(dev, "failed to claim from ddr\n");
			goto err_ddr;
		}
	} else {
		p_spdif->tddr = aml_audio_register_toddr(dev,
			aml_spdif_ddr_isr, substream, 0);
		if (!p_spdif->tddr) {
			ret = -ENXIO;
			dev_err(dev, "failed to claim to ddr\n");
			goto err_ddr;
		}

		ret = request_threaded_irq(p_spdif->irq_spdifin, aml_spdifin_isr,
				aml_spdifin_status_isr, 0, "irq_spdifin",
				p_spdif);
		if (ret) {
			dev_err(dev, "failed to claim irq_spdifin %u, ret: %d\n",
						p_spdif->irq_spdifin, ret);
			goto err_irq;
		}
		/* spdifin interrupt need time, now default is 100ms, it will record failed.*/
		substream->wait_time = 1000;
	}

	runtime->private_data = p_spdif;

	return 0;

err_irq:
	aml_audio_unregister_toddr(p_spdif->dev, substream, 0);
err_ddr:
	snd_pcm_lib_free_pages(substream);
	return ret;
}

static int aml_spdif_close(struct snd_soc_component *component,
			   struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct aml_spdif *p_spdif;

	if (!runtime || !runtime->private_data)
		return 0;

	p_spdif = runtime->private_data;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		p_spdif->spdifout_on = false;
		aml_audio_unregister_frddr(p_spdif->dev, substream);
	} else {
		aml_audio_unregister_toddr(p_spdif->dev, substream, 0);
		free_irq(p_spdif->irq_spdifin, p_spdif);

		if (p_spdif->id == 0) {
			audio_send_uevent(p_spdif->dev, SPDIFIN_NEW_SAMPLE_RATE_EVENT, 0);
			audio_send_uevent(p_spdif->dev, SPDIFIN_NEW_AUDIO_TYPE_EVENT, 0);
		}
	}

	runtime->private_data = NULL;
	snd_pcm_lib_free_pages(substream);

	return 0;
}

static int aml_spdif_hw_params(struct snd_soc_component *component,
			       struct snd_pcm_substream *substream,
			       struct snd_pcm_hw_params *hw_params)
{
	return snd_pcm_lib_malloc_pages(substream,
					params_buffer_bytes(hw_params));
}

static int aml_spdif_hw_free(struct snd_soc_component *component,
			     struct snd_pcm_substream *substream)
{
	snd_pcm_lib_free_pages(substream);

	return 0;
}

static int aml_spdif_prepare(struct snd_soc_component *component,
			     struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;

	struct aml_spdif *p_spdif;
	unsigned int start_addr, end_addr, int_addr;
	unsigned int period, threshold;

	if (!runtime) {
		pr_err("spdif: runtime is NULL\n");
		return -EINVAL;
	}
	p_spdif = runtime->private_data;
	if (!runtime->private_data) {
		pr_err("spdif: runtime private_data is NULL\n");
		return -EINVAL;
	}

	start_addr = runtime->dma_addr;
	end_addr = start_addr + runtime->dma_bytes - FIFO_BURST;
	period	 = frames_to_bytes(runtime, runtime->period_size);
	int_addr = period / FIFO_BURST;
	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		struct frddr *fr;

		if (!p_spdif->fddr) {
			pr_err("spdif: fddr is NULL\n");
			return -EINVAL;
		}
		fr = p_spdif->fddr;

		/*
		 * Contrast minimum of period and fifo depth,
		 * and set the value as half.
		 */
		threshold = min(period, fr->chipinfo->fifo_depth);
		threshold /= 2;
		/* Use all the fifo */
		aml_frddr_set_fifos(fr, fr->chipinfo->fifo_depth, threshold);

		aml_frddr_set_buf(fr, start_addr, end_addr);
		aml_frddr_set_intrpt(fr, int_addr);
	} else {
		struct toddr *to;

		if (!p_spdif->tddr) {
			pr_err("spdif: tddr is NULL\n");
			return -EINVAL;
		}
		to = p_spdif->tddr;

		/*
		 * Contrast minimum of period and fifo depth,
		 * and set the value as half.
		 */
		threshold = min(period, to->chipinfo->fifo_depth);
		threshold /= 2;
		aml_toddr_set_fifos(to, threshold);

		aml_toddr_set_buf(to, start_addr, end_addr);
		aml_toddr_set_intrpt(to, int_addr);
	}

	return 0;
}

static snd_pcm_uframes_t aml_spdif_pointer(struct snd_soc_component *component,
					   struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct aml_spdif *p_spdif;
	unsigned int addr, start_addr;
	snd_pcm_uframes_t frames;

	if (!runtime)
		return 0;

	p_spdif = runtime->private_data;
	if (!p_spdif)
		return 0;

	start_addr = runtime->dma_addr;
	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		if (!p_spdif->fddr)
			return 0;
		addr = aml_frddr_get_position(p_spdif->fddr);
	} else {
		if (!p_spdif->tddr)
			return 0;
		addr = aml_toddr_get_position(p_spdif->tddr);
	}

	frames = bytes_to_frames(runtime, addr - start_addr);
	if (frames > runtime->buffer_size)
		frames = 0;

	return frames;
}

static int aml_spdif_mmap(struct snd_soc_component *component,
			  struct snd_pcm_substream *substream,
			  struct vm_area_struct *vma)
{
	return snd_pcm_lib_default_mmap(substream, vma);
}

static int aml_spdif_ioctl(struct snd_soc_component *component,
			   struct snd_pcm_substream *substream,
			   unsigned int cmd, void *arg)
{
	return snd_pcm_lib_ioctl(substream, cmd, arg);
}

static int aml_spdif_new(struct snd_soc_component *component, struct snd_soc_pcm_runtime *rtd)
{
	struct aml_spdif *p_spdif;

	p_spdif = (struct aml_spdif *)dev_get_drvdata(snd_soc_rtd_to_cpu(rtd, 0)->dev);

	pr_debug("%s spdif_%s, clk continuous:%d\n",
		__func__,
		(p_spdif->id == 0) ? "a" : "b",
		p_spdif->clk_cont);

	/* keep frddr when probe, after spdif_frddr_init done
	 * frddr can be released, and spdif outputs zero data
	 * without frddr used.
	 */
	if (p_spdif->clk_cont)
		spdifout_play_with_zerodata_free(p_spdif->id);

	return 0;
}

static int aml_dai_spdif_startup(struct snd_pcm_substream *substream,
	struct snd_soc_dai *cpu_dai)
{
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);
	int ret;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		/* enable clock gate */
		ret = clk_prepare_enable(p_spdif->gate_spdifout);

		/* clock parent */
		ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->sysclk);
		if (ret) {
			pr_err("Can't set clk_spdifout parent clock\n");
			ret = PTR_ERR(p_spdif->clk_spdifout);
			goto err;
		}

		/* enable clock */
		ret = clk_prepare_enable(p_spdif->sysclk);
		if (ret) {
			pr_err("Can't enable pcm sysclk clock: %d\n", ret);
			goto err;
		}
		ret = clk_prepare_enable(p_spdif->clk_spdifout);
		if (ret) {
			pr_err("Can't enable pcm clk_spdifout clock: %d\n",
				ret);
			goto err;
		}
	} else {
		/* enable clock gate */
		ret = clk_prepare_enable(p_spdif->gate_spdifin);

		/* clock parent */
		ret = clk_set_parent(p_spdif->clk_spdifin, p_spdif->fixed_clk);
		if (ret) {
			pr_err("Can't set clk_spdifin parent clock\n");
			ret = PTR_ERR(p_spdif->clk_spdifin);
			goto err;
		}

		/* enable clock */
		ret = clk_prepare_enable(p_spdif->fixed_clk);
		if (ret) {
			pr_err("Can't enable pcm fixed_clk clock: %d\n", ret);
			goto err;
		}
		ret = clk_prepare_enable(p_spdif->clk_spdifin);
		if (ret) {
			pr_err("Can't enable pcm clk_spdifin clock: %d\n", ret);
			goto err;
		}
	}

	return 0;
err:
	pr_err("failed enable clock\n");
	return -EINVAL;
}

static void aml_dai_spdif_shutdown(struct snd_pcm_substream *substream,
	struct snd_soc_dai *cpu_dai)
{
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);
	char *clk_name = (char *)__clk_get_name(p_spdif->sysclk);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		if (!clk_name)
			return;
		if (p_spdif->standard_sysclk % 11025 == 0) {
			if (!strcmp(__clk_get_name(clk_get_parent(p_spdif->clk_spdifout)),
					__clk_get_name(p_spdif->sysclk))) {
				if (!strcmp(clk_name, "hifi_pll"))
					clk_set_rate(p_spdif->sysclk, MPLL_HBR_FIXED_FREQ);
			}
		}
		/* disable clock */
		clk_disable_unprepare(p_spdif->sysclk);
		clk_disable_unprepare(p_spdif->clk_spdifout);
	}
}

static int aml_dai_spdif_prepare(struct snd_pcm_substream *substream,
	struct snd_soc_dai *cpu_dai)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);
	unsigned int bit_depth = 0;
	unsigned int fifo_id = 0;
	int separated = 0;

	if (!runtime || !rtd || !p_spdif)
		return -EINVAL;

	bit_depth = snd_pcm_format_width(runtime->format);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		struct frddr *fr;
		enum frddr_dest dst;
		struct iec958_chsts chsts;
		unsigned int l_src = 0;
		unsigned int cp_src = 0;
		unsigned int region_type = 0;

		if (!p_spdif->fddr)
			return -EINVAL;

		fr = p_spdif->fddr;
		switch (p_spdif->id) {
		case 0:
			dst = SPDIFOUT_A;
			break;
		case 1:
			dst = SPDIFOUT_B;
			break;
		default:
			dev_err(p_spdif->dev, "invalid id: %d\n", p_spdif->id);
			return -EINVAL;
		}

		fifo_id = aml_frddr_get_fifo_id(fr);
		aml_frddr_set_format(fr,
			runtime->channels,
			runtime->rate,
			bit_depth - 1,
			spdifout_get_frddr_type(bit_depth));
		aml_frddr_select_dst(fr, dst);

		l_src = get_spdif_source_l_config(p_spdif->id);
		cp_src = get_spdif_source_cp_config(p_spdif->id);
		region_type = get_spdif_region_type_config(p_spdif->id);
		/* check channel status info, and set them */
		iec_get_channel_status_info(&chsts,
					    p_spdif->codec_type,
					    runtime->rate,
					    bit_depth,
					    l_src,
					    cp_src,
					    region_type);
		spdif_set_channel_status_info(&chsts, p_spdif->id);
		if (codec_is_raw(p_spdif->codec_type))
			spdif_set_validity(1, p_spdif->id);
		else
			spdif_set_validity(0, p_spdif->id);

		/* TOHDMITX_CTRL0
		 * Both spdif_a/spdif_b would notify to hdmitx
		 */
		if (get_hdmitx_audio_src(rtd->card) == p_spdif->id) {
			if (p_spdif->chipinfo)
				separated = p_spdif->chipinfo->separate_tohdmitx_en;
			if (separated)
				enable_spdif_to_hdmitx_clk(true);
			enable_spdif_to_hdmitx_dat(false);
			notify_hdmitx_to_prepare(CONN_HDMITX_AUDIO);
			set_spdif_to_hdmitx_id(p_spdif->id);
		}

#ifdef CONFIG_AMLOGIC_DPTX
		if (get_dp_tx_audio_src(rtd->card) == p_spdif->id) {
			if (p_spdif->chipinfo)
				separated = p_spdif->chipinfo->separate_tohdmitx_en;
			if (separated)
				enable_spdif_to_dptx_clk(true);
			enable_spdif_to_dptx_dat(false);
			/*todo*/
			notify_hdmitx_to_prepare(CONN_DPTX_AUDIO_0);
			set_spdif_to_dptx_id(p_spdif->id);
		}
#endif
		if (p_spdif->codec_type == AUD_CODEC_TYPE_TRUEHD ||
		    p_spdif->codec_type == AUD_CODEC_TYPE_DTS_HD) {
			aml_spdif_enable(p_spdif->actrl,
				substream->stream, p_spdif->id, false);
			if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
				spdif_sharebuffer_trigger(p_spdif, runtime->channels,
							  SNDRV_PCM_TRIGGER_STOP);
		}

		if (get_hdmitx_audio_src(rtd->card) == p_spdif->id) {
			/* notify to hdmitx */
			spdif_notify_to_hdmitx(substream, p_spdif->codec_type, CONN_HDMITX_AUDIO);
			enable_spdif_to_hdmitx_dat(true);
		}
#ifdef CONFIG_AMLOGIC_DPTX
		if (get_dp_tx_audio_src(rtd->card) == p_spdif->id) {
			/* notify to dptx */
			spdif_notify_to_hdmitx(substream, p_spdif->codec_type, CONN_DPTX_AUDIO_0);
			enable_spdif_to_dptx_dat(true);
		}

#endif
		if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
			spdif_sharebuffer_prepare(substream, p_spdif);
	} else {
		struct toddr *to;
		struct toddr_fmt fmt;
		unsigned int msb, lsb, toddr_type;

		if (!p_spdif->tddr)
			return -EINVAL;

		to = p_spdif->tddr;
		switch (bit_depth) {
		case 8:
		case 16:
			toddr_type = 0;
			break;
		case 24:
			toddr_type = 4;
			break;
		case 32:
			toddr_type = 3;
			break;
		default:
			dev_err(p_spdif->dev,
				"runtime format invalid bit_depth: %d\n",
				bit_depth);
			return -EINVAL;
		}

		msb = 28 - 1;
		lsb = (bit_depth <= 24) ? 28 - bit_depth : 4;
#ifndef CONFIG_AMLOGIC_AUDIO_CUT
		if (get_resample_version() >= T5_RESAMPLE &&
		    (get_resample_source(RESAMPLE_A) == SPDIFIN ||
			get_resample_source(RESAMPLE_C) == SPDIFIN)) {
			msb = 31;
			lsb = 32 - bit_depth;
		}
#endif
		// to ddr spdifin
		fmt.type       = toddr_type;
		fmt.msb        = msb;
		fmt.lsb        = lsb;
		fmt.endian     = 0;
		fmt.bit_depth  = bit_depth;
		fmt.ch_num     = runtime->channels;
		fmt.rate       = runtime->rate;
		aml_toddr_select_src(to, SPDIFIN);
		aml_toddr_set_format(to, &fmt);
#ifdef __SPDIFIN_INSERT_CHNUM__
		aml_toddr_insert_chanum(to);
#endif
	}

	aml_spdif_fifo_ctrl(p_spdif->actrl, bit_depth,
			substream->stream, p_spdif->id, fifo_id);

#ifdef __SPDIFIN_INSERT_CHNUM__
	if (substream->stream == SNDRV_PCM_STREAM_CAPTURE)
		aml_spdifin_chnum_en(p_spdif->actrl,
			p_spdif->id, true);
#endif

	return 0;
}

static int aml_dai_spdif_trigger(struct snd_pcm_substream *substream, int cmd,
			       struct snd_soc_dai *cpu_dai)
{
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);
	struct snd_pcm_runtime *runtime = substream->runtime;
	int spdif_reg_mute = 0;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		/* reset fifo */
		aml_spdif_fifo_reset(p_spdif->actrl,
			substream->stream,
			p_spdif->id);

		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			if (!p_spdif->fddr)
				return -EINVAL;

			dev_dbg(substream->pcm->card->dev,
				 "S/PDIF[%d] Playback enable\n",
				 p_spdif->id);
			aml_spdif_enable(p_spdif->actrl,
			    substream->stream, p_spdif->id, true);
			if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
				spdif_sharebuffer_trigger(p_spdif, runtime->channels, cmd);

			aml_frddr_enable(p_spdif->fddr, 1);
			udelay(100);
			if (p_spdif->spdif_soft_mute)
				spdif_reg_mute =  p_spdif->mute;
			aml_spdifout_mute_without_actrl(p_spdif->id, true, spdif_reg_mute);
			if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
				spdif_sharebuffer_mute(p_spdif, false);
		} else {
			if (!p_spdif->tddr)
				return -EINVAL;

			dev_dbg(substream->pcm->card->dev,
				 "S/PDIF[%d] Capture enable\n",
				 p_spdif->id);
			aml_toddr_enable(p_spdif->tddr, 1);
			aml_spdif_enable(p_spdif->actrl,
			    substream->stream, p_spdif->id, true);
			if (p_spdif->id == 0)
				schedule_delayed_work(&p_spdif->rx_stable_dwork,
					msecs_to_jiffies(200));
		}

		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			if (!p_spdif->fddr)
				return -EINVAL;

			dev_dbg(substream->pcm->card->dev,
				 "S/PDIF[%d] Playback disable\n",
				 p_spdif->id);
			/* first send trigger msg to samesource module */
			if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
				spdif_sharebuffer_trigger(p_spdif, runtime->channels, cmd);
			/* continuous-clock, spdif out is not disable,
			 * only mute, ensure spdif outputs zero data.
			 */
			if (p_spdif->clk_cont) {
				aml_spdifout_mute_without_actrl(p_spdif->id, false, true);
				if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
					spdif_sharebuffer_mute(p_spdif, true);
			} else {
				aml_spdif_enable(p_spdif->actrl,
					substream->stream, p_spdif->id, false);
				if (p_spdif->samesource_sel != SHAREBUFFER_NONE)
					spdif_sharebuffer_trigger(p_spdif, runtime->channels, cmd);
			}

			if (p_spdif->chipinfo && p_spdif->chipinfo->async_fifo)
				aml_frddr_check(p_spdif->fddr);
			aml_frddr_enable(p_spdif->fddr, 0);
		} else {
			bool toddr_stopped = false;

			if (!p_spdif->tddr)
				return -EINVAL;

			if (p_spdif->id == 0) {
				cancel_delayed_work(&p_spdif->rx_stable_dwork);
				p_spdif->rx_stable = false;
			}
			aml_spdif_enable(p_spdif->actrl,
					substream->stream, p_spdif->id, false);
			dev_dbg(substream->pcm->card->dev,
				 "S/PDIF[%d] Capture disable\n",
				 p_spdif->id);

			toddr_stopped = aml_toddr_burst_finished(p_spdif->tddr);
			if (toddr_stopped)
				aml_toddr_enable(p_spdif->tddr, false);
			else
				pr_err("%s(), toddr may be stuck\n", __func__);
		}

		break;
	default:
		return -EINVAL;
	}

	return 0;
}
static int aml_dai_spdif_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params,
				struct snd_soc_dai *cpu_dai)
{
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);
	unsigned int rate = params_rate(params);
	int ret = 0;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		rate *= 128;
		snd_soc_dai_set_sysclk(cpu_dai,
				0, rate, SND_SOC_CLOCK_OUT);
	} else {
		clk_set_rate(p_spdif->clk_spdifin, 500000000);
	}

	return ret;
}

static int aml_dai_spdif_hw_free(struct snd_pcm_substream *substream,
				struct snd_soc_dai *cpu_dai)
{
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK &&
	    p_spdif->samesource_sel != SHAREBUFFER_NONE)
		spdif_sharebuffer_free(p_spdif, substream);

	return 0;
}

static void aml_set_spdifclk_s4(struct aml_spdif *p_spdif,
		int freq, bool tune)
{
	bool force_mpll = is_force_mpll_clk();

	if (freq == 0) {
		dev_err(p_spdif->dev, "%s(), clk 0 err\n", __func__);
		return;
	}

	pr_info("%s: spdif_id %d, force_mpll = %d, freq = %d\n",
		__func__, p_spdif->id, force_mpll, freq);
	if (IS_ERR(p_spdif->clk_src_cd)) {
		pr_err("%s: please make sure S4 DTS support 2 clk source\n", __func__);
		return;
	}

	if (force_mpll) {
		int ratio = 0;

		if (p_spdif->standard_sysclk % 8000 == 0) {
			ratio = MPLL_HBR_FIXED_FREQ / p_spdif->standard_sysclk;
		} else if (p_spdif->standard_sysclk % 11025 == 0) {
			ratio = MPLL_CD_FIXED_FREQ / p_spdif->standard_sysclk;
		} else {
			dev_warn(p_spdif->dev, "unsupport clock rate %d\n",
				p_spdif->standard_sysclk);
			return;
		}

		clk_set_rate(p_spdif->clk_src_cd, freq * ratio);
		spdif_set_audio_clk(p_spdif->id,
			p_spdif->clk_src_cd,
			freq, 0, tune);
	} else {
		if (p_spdif->standard_sysclk % 8000 == 0) {
			if (p_spdif->syssrc_clk_rate)
				clk_set_rate(p_spdif->sysclk, p_spdif->syssrc_clk_rate);
			else
				pr_warn("%s(), DTS miss hifi clk rate config", __func__);

			spdif_set_audio_clk(p_spdif->id,
				p_spdif->sysclk,
				freq, 0, tune);
		} else if (p_spdif->standard_sysclk % 11025 == 0) {
			clk_set_rate(p_spdif->clk_src_cd, MPLL_CD_FIXED_FREQ);

			spdif_set_audio_clk(p_spdif->id,
				p_spdif->clk_src_cd,
				freq, 0, tune);
		} else {
			dev_warn(p_spdif->dev, "unsupport clock rate %d\n",
				p_spdif->standard_sysclk);
		}
	}
}

/* normal 1 audio clk src both for 44.1k and 48k */
static void aml_set_spdifclk_1(struct aml_spdif *p_spdif, int freq, bool tune)
{
	unsigned int mpll_freq = 0;

	if (freq == 0) {
		dev_err(p_spdif->dev, "%s(), clk 0 err\n", __func__);
		return;
	}

	pr_info("%s: spdif_id %d, freq = %d\n", __func__, p_spdif->id, freq);

	if (freq) {
		char *clk_name = (char *)__clk_get_name(p_spdif->sysclk);

		if (!clk_name)
			return;
		mpll_freq = freq *
				mpll2sys_clk_ratio_by_type(p_spdif->codec_type);
		/* make sure mpll_freq doesn't exceed MPLL max freq */
		while (mpll_freq > AML_MPLL_FREQ_MAX)
			mpll_freq = mpll_freq >> 1;

		if (!strcmp(__clk_get_name(clk_get_parent(p_spdif->clk_spdifout)), clk_name) &&
			(!strcmp(clk_name, "hifi_pll") || !strcmp(clk_name, "t5_hifi_pll"))
			) {
			if (p_spdif->syssrc_clk_rate)
				clk_set_rate(p_spdif->sysclk,
					p_spdif->syssrc_clk_rate);
			else
				clk_set_rate(p_spdif->sysclk, 1806336 * 1000);
		} else {
			clk_set_rate(p_spdif->sysclk, mpll_freq);
		}
		/*
		 * clk_set_rate(p_spdif->clk_spdifout, p_spdif->sysclk_freq);
		 */
		spdif_set_audio_clk(p_spdif->id,
			p_spdif->sysclk,
			freq, 0, tune);
		pr_debug("\t set spdifout clk:%d, mpll:%d\n",
			freq,
			mpll_freq);
		pr_debug("\t get spdifout clk:%lu, mpll:%lu\n",
			clk_get_rate(p_spdif->clk_spdifout),
			clk_get_rate(p_spdif->sysclk));
	}
}

/* 2 audio clk src each for 44.1k and 48k */
static void aml_set_spdifclk_2(struct aml_spdif *p_spdif, int freq, bool tune)
{
	int ratio = 0;

	if (freq == 0) {
		dev_err(p_spdif->dev, "%s(), clk 0 err\n", __func__);
		return;
	}

	if (p_spdif->standard_sysclk % 8000 == 0) {
		if ((aml_return_chip_id() != CLK_NOTIFY_CHIP_ID)  &&
			(aml_return_chip_id() != CLK_NOTIFY_CHIP_ID_T3X)) {
			ratio = MPLL_HBR_FIXED_FREQ / p_spdif->standard_sysclk;
			clk_set_rate(p_spdif->sysclk, freq * ratio);
			spdif_set_audio_clk(p_spdif->id,
				p_spdif->sysclk,
				freq, 0, tune);
		} else {
			if (p_spdif->earc_use_48k) {
				ratio = MPLL_HBR_FIXED_FREQ / p_spdif->standard_sysclk;
				clk_set_rate(p_spdif->sysclk, freq * ratio);
				spdif_set_audio_clk(p_spdif->id,
					p_spdif->sysclk,
					freq, 0, tune);
			} else {
				ratio = MPLL_HBR_FIXED_FREQ / p_spdif->standard_sysclk;
				clk_set_rate(p_spdif->clk_src_cd, freq * ratio);
				spdif_set_audio_clk(p_spdif->id,
					p_spdif->clk_src_cd,
					freq, 0, tune);
			}
		}
	} else if (p_spdif->standard_sysclk % 11025 == 0) {
		if ((aml_return_chip_id() != CLK_NOTIFY_CHIP_ID) &&
			(aml_return_chip_id() != CLK_NOTIFY_CHIP_ID_T3X)) {
			ratio = MPLL_CD_FIXED_FREQ / p_spdif->standard_sysclk;
			clk_set_rate(p_spdif->clk_src_cd, freq * ratio);
			spdif_set_audio_clk(p_spdif->id,
				p_spdif->clk_src_cd,
				freq, 0, tune);
		} else {
			if (p_spdif->earc_use_48k) {
				ratio = MPLL_CD_FIXED_FREQ / p_spdif->standard_sysclk;
				clk_set_rate(p_spdif->clk_src_cd, freq * ratio);
				spdif_set_audio_clk(p_spdif->id,
					p_spdif->clk_src_cd,
					freq, 0, tune);
			} else {
				ratio = MPLL_CD_FIXED_FREQ / p_spdif->standard_sysclk;
				clk_set_rate(p_spdif->sysclk, freq * ratio);
				spdif_set_audio_clk(p_spdif->id,
					p_spdif->sysclk,
					freq, 0, tune);
			}
		}
	} else {
		dev_warn(p_spdif->dev, "unsupport clock rate %d\n", p_spdif->standard_sysclk);
	}
}

static void aml_set_spdifclk_normal(struct aml_spdif *p_spdif,
		int freq, bool tune)
{
	if (IS_ERR(p_spdif->clk_src_cd))
		aml_set_spdifclk_1(p_spdif, freq, tune);
	else
		aml_set_spdifclk_2(p_spdif, freq, tune);
}

static void aml_set_spdifclk(struct aml_spdif *p_spdif, int freq, bool tune)
{
	char *clk_name = (char *)__clk_get_name(p_spdif->sysclk);

	if (!clk_name)
		return;
	/* S4: audio share HIFI clk with EMMC, need special method */
	if (get_cpu_type() == MESON_CPU_MAJOR_ID_S4 && !strcmp(clk_name, "hifi_pll"))
		aml_set_spdifclk_s4(p_spdif, freq, tune);
	else
		aml_set_spdifclk_normal(p_spdif, freq, tune);
}

static int aml_dai_set_spdif_sysclk(struct snd_soc_dai *cpu_dai,
				int clk_id, unsigned int freq, int dir)
{
	struct aml_spdif *p_spdif = snd_soc_dai_get_drvdata(cpu_dai);

	if (raw_is_4x_clk(p_spdif->codec_type)) {
		pr_debug("set 4x audio clk for 958\n");
		freq *= 4;
	} else {
		pr_debug("%s() set normal 512 fs /4 fs\n", __func__);
	}

	p_spdif->sysclk_freq = freq;
	p_spdif->standard_sysclk = freq;
	aml_set_spdifclk(p_spdif, freq, false);

	return 0;
}

static const struct snd_soc_dai_ops aml_dai_spdif_ops = {
	.startup = aml_dai_spdif_startup,
	.shutdown = aml_dai_spdif_shutdown,
	.prepare = aml_dai_spdif_prepare,
	.trigger = aml_dai_spdif_trigger,
	.hw_params = aml_dai_spdif_hw_params,
	.hw_free   = aml_dai_spdif_hw_free,
	.set_sysclk = aml_dai_set_spdif_sysclk,
};

#define AML_DAI_SPDIF_RATES	(SNDRV_PCM_RATE_8000_192000)
#define AML_DAI_SPDIF_FORMATS	(SNDRV_PCM_FMTBIT_S16_LE |\
				 SNDRV_PCM_FMTBIT_S24_LE |\
				 SNDRV_PCM_FMTBIT_S32_LE)

static struct snd_soc_dai_driver aml_spdif_dai[] = {
	{
		.name = "SPDIF",
		.id = 1,
		.playback = {
		      .channels_min = 1,
		      .channels_max = 2,
		      .rates = AML_DAI_SPDIF_RATES,
		      .formats = AML_DAI_SPDIF_FORMATS,
		},
		.capture = {
		     .channels_min = 1,
		     .channels_max = 2,
		     .rates = AML_DAI_SPDIF_RATES,
		     .formats = AML_DAI_SPDIF_FORMATS,
		},
		.ops = &aml_dai_spdif_ops,
	},
	{
		.name = "SPDIF-B",
		.id = 2,
		.playback = {
			  .channels_min = 1,
			  .channels_max = 2,
			  .rates = AML_DAI_SPDIF_RATES,
			  .formats = AML_DAI_SPDIF_FORMATS,
		},
		.ops = &aml_dai_spdif_ops,
	}
};

static const struct snd_soc_component_driver aml_spdif_component[] = {
	{
		.name		= "SPDIF",
		.controls		= snd_spdif_controls,
		.num_controls	= ARRAY_SIZE(snd_spdif_controls),

		.pcm_construct  = aml_spdif_new,

		.open         = aml_spdif_open,
		.close        = aml_spdif_close,
		.ioctl        = aml_spdif_ioctl,
		.hw_params    = aml_spdif_hw_params,
		.hw_free      = aml_spdif_hw_free,
		.prepare      = aml_spdif_prepare,
		.pointer      = aml_spdif_pointer,
		.mmap         = aml_spdif_mmap,
	},
	{
		.name		= "SPDIF-B",
		.controls		= snd_spdif_b_controls,
		.num_controls	= ARRAY_SIZE(snd_spdif_b_controls),

		.pcm_construct  = aml_spdif_new,

		.open         = aml_spdif_open,
		.close        = aml_spdif_close,
		.ioctl        = aml_spdif_ioctl,
		.hw_params    = aml_spdif_hw_params,
		.hw_free      = aml_spdif_hw_free,
		.prepare      = aml_spdif_prepare,
		.pointer      = aml_spdif_pointer,
		.mmap         = aml_spdif_mmap,
	}
};

static int aml_spdif_clock_notifier(struct notifier_block *nb,
		unsigned long event, void *data)
{
	struct clk_notifier_data *ndata = data;
	struct aml_spdif *p_spdif = to_aml_spdif(nb);
	int ret = 0;

	switch (event) {
	case PRE_RATE_CHANGE:
		if (abs(ndata->old_rate - ndata->new_rate) < THRESHOLD_HIFI1)
			break;
		pr_info("%s() PRE_RATE_CHANGE clk rate %lu->%lu\n",
			__func__, ndata->old_rate, ndata->new_rate);

		if ((abs(ndata->old_rate - MPLL_CD_FIXED_FREQ) < THRESHOLD_HIFI1) &&
			(abs(ndata->new_rate - MPLL_HBR_FIXED_FREQ) < THRESHOLD_HIFI0)) {
			p_spdif->earc_use_48k = true;
			if (p_spdif->standard_sysclk &&
				(p_spdif->standard_sysclk % 8000 == 0)) {
				ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->sysclk);
				if (ret)
					dev_warn(p_spdif->dev, "can't set p_spdif parent clock\n");
			} else if (p_spdif->standard_sysclk &&
					  (p_spdif->standard_sysclk % 11025 == 0)) {
				ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->clk_src_cd);
				if (ret)
					dev_warn(p_spdif->dev, "can't set p_spdif parent cd clock\n");
			}
		} else if ((abs(ndata->old_rate - MPLL_HBR_FIXED_FREQ) < THRESHOLD_HIFI0) &&
				(abs(ndata->new_rate - MPLL_CD_FIXED_FREQ) < THRESHOLD_HIFI1)) {
			p_spdif->earc_use_48k = false;
			if (p_spdif->standard_sysclk &&
				(p_spdif->standard_sysclk % 8000 == 0)) {
				ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->clk_src_cd);
				if (ret)
					dev_warn(p_spdif->dev, "can't set spdif parent cd clock\n");
			} else if (p_spdif->standard_sysclk &&
				(p_spdif->standard_sysclk % 11025 == 0)) {
				ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->sysclk);
				if (ret)
					dev_warn(p_spdif->dev, "can't set p_spdif parent clock\n");
			}
		}
		break;
	case POST_RATE_CHANGE:
		if (abs(ndata->old_rate - ndata->new_rate) < THRESHOLD_HIFI1)
			break;
		pr_info("%s() POST_RATE_CHANGE clk rate %lu->%lu\n",
			__func__, ndata->old_rate, ndata->new_rate);

		if ((abs(ndata->old_rate - MPLL_CD_FIXED_FREQ) < THRESHOLD_HIFI1) &&
			(abs(ndata->new_rate - MPLL_HBR_FIXED_FREQ) < THRESHOLD_HIFI0)) {
			p_spdif->earc_use_48k = true;
			if (p_spdif->standard_sysclk &&
				(p_spdif->standard_sysclk % 8000 == 0)) {
				clk_set_rate(p_spdif->clk_spdifout, p_spdif->standard_sysclk);
			} else if (p_spdif->standard_sysclk &&
					  (p_spdif->standard_sysclk % 11025 == 0)) {
				clk_set_rate(p_spdif->clk_src_cd, MPLL_CD_FIXED_FREQ);
			}
		} else if ((abs(ndata->old_rate - MPLL_HBR_FIXED_FREQ) < THRESHOLD_HIFI0) &&
			(abs(ndata->new_rate - MPLL_CD_FIXED_FREQ) < THRESHOLD_HIFI1)) {
			p_spdif->earc_use_48k = false;
			if (p_spdif->standard_sysclk &&
				(p_spdif->standard_sysclk % 8000 == 0)) {
				clk_set_rate(p_spdif->clk_src_cd, MPLL_HBR_FIXED_FREQ);
			} else if (p_spdif->standard_sysclk &&
							(p_spdif->standard_sysclk % 11025 == 0)) {
				clk_set_rate(p_spdif->clk_spdifout, p_spdif->standard_sysclk);
			}
		}
		break;
	default:
		break;
	}
	return NOTIFY_DONE;
}

static int aml_spdif_parse_of(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct aml_spdif *p_spdif = dev_get_drvdata(dev);
	int ret = 0, ss = 0;

	ret = of_property_read_u32(dev->of_node, "src-clk-freq",
				   &p_spdif->syssrc_clk_rate);
	if (ret < 0)
		p_spdif->syssrc_clk_rate = 0;
	else
		pr_debug("%s sys-src clk rate from dts:%d\n",
			__func__, p_spdif->syssrc_clk_rate);

	ret = of_property_read_u32(dev->of_node, "samesource_sel",
			&ss);
	if (ret < 0)
		p_spdif->samesource_sel = SHAREBUFFER_NONE;
	else
		p_spdif->samesource_sel = ss;

	ret = of_property_read_u32(dev->of_node, "spdif_soft_mute",
			&p_spdif->spdif_soft_mute);
	if (ret < 0) {
		p_spdif->spdif_soft_mute = 0;
	} else {
		p_spdif->spdif_soft_mute = 1;
		pr_info("%s spdif-[%d] use soft mute for spdif out\n", __func__, p_spdif->id);
	}

	/* clock for spdif in */
	if (p_spdif->id == 0) {
		/* clock gate */
		p_spdif->gate_spdifin = devm_clk_get(dev, "gate_spdifin");
		if (IS_ERR(p_spdif->gate_spdifin)) {
			dev_err(dev, "Can't get spdifin gate\n");
		}
		/* pll */
		p_spdif->fixed_clk = devm_clk_get(dev, "fixed_clk");
		if (IS_ERR(p_spdif->fixed_clk)) {
			dev_err(dev, "Can't retrieve fixed_clk\n");

		}
		/* spdif in clk */
		p_spdif->clk_spdifin = devm_clk_get(dev, "clk_spdifin");
		if (IS_ERR(p_spdif->clk_spdifin)) {
			dev_err(dev, "Can't retrieve spdifin clock\n");
		}
		if (!IS_ERR(p_spdif->fixed_clk) && !IS_ERR(p_spdif->clk_spdifin)) {
			ret = clk_set_parent(p_spdif->clk_spdifin, p_spdif->fixed_clk);
			if (ret) {
				dev_err(dev,
					"Can't set clk_spdifin parent clock\n");
				ret = PTR_ERR(p_spdif->clk_spdifin);
				return ret;
			}
		}
		/* irqs */
		p_spdif->irq_spdifin =
			platform_get_irq_byname(pdev, "irq_spdifin");
		if (p_spdif->irq_spdifin < 0)
			dev_err(dev, "platform_get_irq_byname failed\n");

		spdifa_ss_ops.private = p_spdif;
		register_samesrc_ops(SHAREBUFFER_SPDIFA, &spdifa_ss_ops);
	} else {
		spdifb_ss_ops.private = p_spdif;
		register_samesrc_ops(SHAREBUFFER_SPDIFB, &spdifb_ss_ops);
	}

	p_spdif->pin_ctl = devm_pinctrl_get_select(dev, "spdif_pins");
	if (IS_ERR(p_spdif->pin_ctl))
		dev_dbg(dev, "spdif %d has no pinctrl!\n", p_spdif->id);

	/* clock for spdif out */
	/* clock gate */
	if (p_spdif->chipinfo && !p_spdif->chipinfo->only_capture) {
		p_spdif->gate_spdifout = devm_clk_get(dev, "gate_spdifout");
		if (IS_ERR(p_spdif->gate_spdifout)) {
			dev_err(dev, "Can't get spdifout gate\n");
			return PTR_ERR(p_spdif->gate_spdifout);
		}
		/* pll */
		p_spdif->sysclk = devm_clk_get(dev, "sysclk");
		if (IS_ERR(p_spdif->sysclk)) {
			dev_err(dev, "Can't retrieve sysclk clock\n");
			return PTR_ERR(p_spdif->sysclk);
		}
		/* spdif out clock */
		p_spdif->clk_spdifout = devm_clk_get(dev, "clk_spdifout");
		if (IS_ERR(p_spdif->clk_spdifout)) {
			dev_err(dev, "Can't retrieve spdifout clock\n");
			return PTR_ERR(p_spdif->clk_spdifout);
		}
	}
	if ((!IS_ERR(p_spdif->sysclk)) && ((aml_return_chip_id() == CLK_NOTIFY_CHIP_ID) ||
		(aml_return_chip_id() == CLK_NOTIFY_CHIP_ID_T3X))) {
		if (p_spdif->id == 0) {
			p_spdif->clk_nb.notifier_call = aml_spdif_clock_notifier;
			ret = clk_notifier_register(p_spdif->sysclk, &p_spdif->clk_nb);
			p_spdif->earc_use_48k = true;
			if (ret)
				dev_err(&pdev->dev, "unable to register clock notifier\n");
		}
	}

	p_spdif->clk_src_cd = devm_clk_get(&pdev->dev, "clk_src_cd");
	if (IS_ERR(p_spdif->clk_src_cd))
		dev_warn(&pdev->dev, "no clk_src_cd clock for 44k case\n");

	ret = of_property_read_u32(pdev->dev.of_node,
				"clk_tuning_enable",
				&p_spdif->clk_tuning_enable);
	if (ret < 0)
		p_spdif->clk_tuning_enable = 0;
	else
		pr_debug("Spdif id %d tuning clk enable:%d\n",
			p_spdif->id, p_spdif->clk_tuning_enable);

	return 0;
}

static void rx_stable_dwork_func(struct work_struct *p_work)
{
	struct aml_spdif *p_spdif = container_of(to_delayed_work(p_work),
			struct aml_spdif, rx_stable_dwork);

	p_spdif->rx_stable = true;
}

static int aml_spdif_platform_probe(struct platform_device *pdev)
{
	struct device_node *node = pdev->dev.of_node;
	struct device_node *node_prt = NULL;
	struct platform_device *pdev_parent;
	struct device *dev = &pdev->dev;
	struct aml_audio_controller *actrl = NULL;
	struct aml_spdif *aml_spdif = NULL;
	struct spdif_chipinfo *p_spdif_chipinfo;
	int ret = 0;

	aml_spdif = devm_kzalloc(dev, sizeof(struct aml_spdif), GFP_KERNEL);
	if (!aml_spdif)
		return -ENOMEM;

	aml_spdif->dev = dev;
	dev_set_drvdata(dev, aml_spdif);

	/* match data */
	p_spdif_chipinfo = (struct spdif_chipinfo *)
		of_device_get_match_data(dev);
	if (p_spdif_chipinfo) {
		aml_spdif->id = p_spdif_chipinfo->id;
		/* for spdif output zero data, clk be continuous,
		 * and keep silence when no valid data
		 */
		aml_spdif->clk_cont = 1;

		aml_spdif->chipinfo = p_spdif_chipinfo;

		if (p_spdif_chipinfo->sample_mode_filter_en)
			aml_spdifin_sample_mode_filter_en();
	} else {
		dev_warn_once(dev,
			"check whether to update spdif chipinfo\n");
	}

	pr_debug("%s, spdif ID = %u\n", __func__, aml_spdif->id);

	if (aml_spdif->chipinfo->regulator) {
		aml_spdif->regulator_vcc3v3 = devm_regulator_get(dev, "spdif3v3");
		ret = PTR_ERR_OR_ZERO(aml_spdif->regulator_vcc3v3);
		if (ret) {
			if (ret == -EPROBE_DEFER) {
				dev_err(&pdev->dev, "regulator spdif3v3 not ready, retry\n");
				return ret;
			}
			dev_err(&pdev->dev, "failed in regulator spdif3v3 %ld\n",
				PTR_ERR(aml_spdif->regulator_vcc3v3));
			aml_spdif->regulator_vcc3v3 = NULL;
		} else {
			ret = regulator_enable(aml_spdif->regulator_vcc3v3);
			if (ret) {
				dev_err(&pdev->dev,
					"regulator spdif3v3 enable failed:   %d\n", ret);
				aml_spdif->regulator_vcc3v3 = NULL;
			}
		}
		aml_spdif->regulator_vcc5v = devm_regulator_get(dev, "spdif5v");
		ret = PTR_ERR_OR_ZERO(aml_spdif->regulator_vcc5v);
		if (ret) {
			if (ret == -EPROBE_DEFER) {
				dev_err(&pdev->dev, "regulator spdif5v not ready, retry\n");
				return ret;
			}
			dev_err(&pdev->dev, "failed in regulator spdif5v %ld\n",
				PTR_ERR(aml_spdif->regulator_vcc5v));
			aml_spdif->regulator_vcc5v = NULL;
		} else {
			ret = regulator_enable(aml_spdif->regulator_vcc5v);
			if (ret) {
				dev_err(&pdev->dev,
					"regulator spdif5v enable failed:   %d\n", ret);
				aml_spdif->regulator_vcc5v = NULL;
			}
		}
	}

	ret = of_property_read_u32(node, "suspend-clk-off",
			&aml_spdif->suspend_clk_off);
	if (ret < 0)
		dev_err(&pdev->dev, "Can't retrieve suspend-clk-off\n");

	ret = of_property_read_u32(node, "is_arc", &aml_spdif->is_arc);
	if (ret < 0)
		dev_dbg(&pdev->dev, "Can't retrieve is_arc\n");

	/* get audio controller */
	node_prt = of_get_parent(node);
	if (!node_prt)
		return -ENXIO;

	pdev_parent = of_find_device_by_node(node_prt);
	of_node_put(node_prt);
	actrl = (struct aml_audio_controller *)
				platform_get_drvdata(pdev_parent);
	aml_spdif->actrl = actrl;

	ret = aml_spdif_parse_of(pdev);
	if (ret)
		return -EINVAL;

	ret = devm_snd_soc_register_component(dev,
			&aml_spdif_component[aml_spdif->id],
			&aml_spdif_dai[aml_spdif->id], 1);
	if (ret) {
		dev_err(dev, "devm_snd_soc_register_component failed\n");
		return ret;
	}
	spdif_priv[aml_spdif->id] = aml_spdif;
	if (aml_spdif->is_arc)
		INIT_DELAYED_WORK(&aml_spdif->mute_work, mute_work_func);
	if (aml_spdif->id == 0)
		INIT_DELAYED_WORK(&aml_spdif->rx_stable_dwork, rx_stable_dwork_func);

	return 0;
}

static int aml_spdif_platform_restore(struct device *dev)
{
	aml_spdif_platform_resume(dev);
	return 0;
}

static int aml_spdif_platform_freeze(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct aml_spdif *p_spdif = dev_get_drvdata(&pdev->dev);
	struct pinctrl_state *pstate = NULL;
	int stream = SNDRV_PCM_STREAM_PLAYBACK;

	int ret = 0;

	aml_spdif_enable(p_spdif->actrl, stream, p_spdif->id, false);

	if (p_spdif->suspend_clk_off) {
		/* warning:parent clk already close */
		if (__clk_is_enabled(clk_get_parent(p_spdif->clk_spdifout))) {
			if (!IS_ERR(p_spdif->clk_spdifout)) {
				while (__clk_is_enabled(p_spdif->clk_spdifout))
					clk_disable_unprepare(p_spdif->clk_spdifout);
			}
		}
		if (!IS_ERR(p_spdif->clk_spdifin)) {
			while (__clk_is_enabled(p_spdif->clk_spdifin))
				clk_disable_unprepare(p_spdif->clk_spdifin);
		}
		if (!IS_ERR(p_spdif->clk_spdifout) && !IS_ERR(p_spdif->clk_src_cd)) {
			ret = clk_set_parent(p_spdif->clk_spdifout, p_spdif->clk_src_cd);
			if (ret)
				dev_warn(&pdev->dev, "Can't set spdif clk_spdifout parent\n");
		}

		if (!IS_ERR(p_spdif->clk_spdifin) && !IS_ERR(p_spdif->clk_src_cd)) {
			ret = clk_set_parent(p_spdif->clk_spdifin, p_spdif->clk_src_cd);
			if (ret)
				dev_warn(&pdev->dev, "Can't set spdif clk_spdifout parent\n");
		}
	}

	if (!IS_ERR_OR_NULL(p_spdif->pin_ctl)) {
		pstate = pinctrl_lookup_state(p_spdif->pin_ctl, "spdif_pins_mute");
		if (!IS_ERR_OR_NULL(pstate))
			pinctrl_select_state(p_spdif->pin_ctl, pstate);
	}

	return 0;
}

static const struct dev_pm_ops meson_spdif_pm_ops = {
	.restore = aml_spdif_platform_restore,
	.thaw = aml_spdif_platform_restore,
	.freeze = aml_spdif_platform_freeze,
	.suspend = aml_spdif_platform_suspend,
	.resume  = aml_spdif_platform_resume,
};

struct platform_driver aml_spdif_driver = {
	.driver = {
		.name = DRV_NAME,
		.of_match_table = aml_spdif_device_id,
		.pm = &meson_spdif_pm_ops,
	},
	.probe = aml_spdif_platform_probe,
	.shutdown = aml_spdif_platform_shutdown,
};

int __init spdif_init(void)
{
	return platform_driver_register(&aml_spdif_driver);
}

void __exit spdif_exit(void)
{
	platform_driver_unregister(&aml_spdif_driver);
}

#ifndef MODULE
module_init(spdif_init);
module_exit(spdif_exit);
MODULE_AUTHOR("Amlogic, Inc.");
MODULE_DESCRIPTION("Amlogic S/PDIF ASoc driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
MODULE_DEVICE_TABLE(of, aml_spdif_device_id);
#endif
