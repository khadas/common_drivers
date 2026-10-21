// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

//#define DEBUG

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
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/initval.h>
#include <sound/control.h>
#include <sound/soc.h>
#include <sound/pcm_params.h>
#include <sound/tlv.h>
#include <linux/workqueue.h>
#include <linux/wait.h>
#include <linux/amlogic/iomap.h>
#include <linux/clk-provider.h>
#include <linux/amlogic/cpu_version.h>
#include <linux/gpio.h>

#include <linux/amlogic/media/sound/hdmi_earc.h>

#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio.h>
#endif

#include "resample.h"
#include "ddr_mngr.h"
#include "earc_hw.h"
#include "audio_utils.h"
#include "earc.h"
#include "frhdmirx_hw.h"
#include "sharebuffer.h"
#include "spdif_hw.h"
#include "audio_uevent.h"
#include "audio_controller.h"
#include "hdmirx_arc_iomap.h"
#include "sound_init.h"
#include <linux/interrupt.h>

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
		defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
#include <linux/amlogic/media/frame_provider/tvin/tvin.h>
#endif

#define DRV_NAME "EARC"

#define EARCRX_DEFAULT_LATENCY 100

/* EARC modules mask, when set 1, means disable related module */
#define EARC_RX_DISABLE_MASK 0x2
#define EARC_TX_DISABLE_MASK 0x1

static DEFINE_MUTEX(earc_mutex);

u8 default_rx_cds[] = {
	0x01,/* Capabilities Data Structure Version = 0x1 */
	0x01,/* BLOCK_ID = 0x1, Selected CTA-861-G Descriptors */
	0x1E,/* PAYLOAD_LENGTH */
	/* Data Block Header Byte,
	 * Tag Code bit 5-7 = 0x1,
	 * Audio Data Block(include one or more Short Audio Descriptors)
	 * Length of following data block payload(in bytes) bit 0-4 = 0xc
	 */
	0x32,
	/* L-PCM: 32k, 44.1k, 48k, 8 channel, 16 20 24 bit */
	/* 0x0f, 0x07, 0x07,*/
	/* L-PCM: 32k, 44.1k, 48k, 88.2k, 96k, 176.4k, 192k, 8 channel, 16 20 24 bit */
	0x0f, 0x7f, 0x07,/* support 8 channel pcm */
	0x67, 0x04, 0x07,/* MAT */
	0x57, 0x04, 0x01,/* EAC3 */
	0x15, 0x07, 0x50,/* AC3 */
	0x3d, 0x1e, 0xc0,/* DTS */
	0x5f, 0x7e, 0x07,/* DTSHD */
	/* Data Block Header Byte,
	 * Tag Code bit 5-7 = 0x4,
	 * Speaker Allocation Data Block
	 * Length of following data block payload(in bytes) bit 0-4 = 0x3
	 */
	0x83,
	0x4f, 0x00, 0x00,/* RLC/RRC, BL/BR, FC, LFE, FL/FR */
	/* Data Block Header Byte,
	 * Tag Code bit 5-7 = 0x7,
	 * Use Extended Tag, Dolby Vendor-Specific Audio Data Block
	 * Length of following data block payload(in bytes) bit 0-4 = 0x6
	 */
	0xe6,
	0x11,/* Extended tag code = 0x11 */
	0x46,/* IEEE organizational unique identifier third two hex digits (0x46) */
	0xd0,/* IEEE organizational unique identifier second two hex digits (0xD0) */
	0x00,/* IEEE organizational unique identifier first two hex digits (0x00) */
	/* Dolby VSADB version bit 0-2 = 0, Version = 1.0
	 * Output configuration bit 4-6 = 0x7
	 * bit 4 = 1, Center speaker zone present
	 * bit 5 = 1, Surround speaker zone present
	 * bit 6 = 1, Height speaker zone present
	 * Headphone playback bit 7 = 0, Sink device not configured for headphone playback only
	 */
	0x70,
	/* Sink device capabilities
	 * bit 0 = 0, Refer to Dolby MAT Short Audio Descriptors
	 */
	0x00
};

/*
 * IEC958 controller(mixer) functions
 *
 *      Channel status get/put control
 *      User bit value get/put control
 *      Valid bit value get control
 *      DPLL lock status get control
 *      User bit sync mode selection control
 */
static int IEC958_info(struct snd_kcontrol *kcontrol, struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_IEC958;
	uinfo->count = 1;

	return 0;
}

#define SND_IEC958(xname, xhandler_get, xhandler_put) \
{                                          \
	.iface = SNDRV_CTL_ELEM_IFACE_PCM,   \
	.name = xname,           \
	.info = IEC958_info,      \
	.get = xhandler_get,     \
	.put = xhandler_put,     \
}

enum work_event {
	EVENT_NONE,
	EVENT_RX_ANA_AUTO_CAL = 0x1 << 0,
	EVENT_TX_ANA_AUTO_CAL = 0x1 << 1,
};

struct earc {
	struct aml_audio_controller *actrl;
	struct device *dev;

	struct clk *clk_rx_cmdc;
	struct clk *clk_rx_dmac;
	struct clk *clk_rx_cmdc_srcpll;
	struct clk *clk_rx_dmac_srcpll;
	struct clk *clk_tx_gate;
	struct clk *clk_tx_cmdc;
	struct clk *clk_tx_dmac;
	struct clk *clk_tx_cmdc_srcpll;
	struct clk *clk_tx_dmac_srcpll;
	/* for 44100hz samplerate */
	struct clk *clk_src_cd;

	struct regmap *tx_cmdc_map;
	struct regmap *tx_dmac_map;
	struct regmap *tx_top_map;
	struct regmap *rx_cmdc_map;
	struct regmap *rx_dmac_map;
	struct regmap *rx_top_map;

	struct gpio_desc *hdmitx_5v_desc;

	struct toddr *tddr;
	struct frddr *fddr;

	struct earc_chipinfo *chipinfo;

	/* channel map */
	struct snd_pcm_chmap *rx_chmap;
	struct snd_pcm_chmap *tx_chmap;

	struct snd_pcm_substream *substreams[2];

	/* do analog auto calibration when bootup */
	struct work_struct work;
	struct work_struct rx_dmac_int_work;
	struct work_struct rx_xrun_work;
	struct work_struct tx_hold_bus_work;
	struct work_struct earctx_reg_init_work;
#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
	struct delayed_work tx_resume_work;
#endif
	struct delayed_work send_uevent_work;
	struct delayed_work gain_disable_work;
	struct delayed_work rx_stable_work;
	struct delayed_work rx_pll_detect_work;
	struct delayed_work hdmitx_5v_work;
	struct delayed_work tx_mute_work;
	struct delayed_work cs_mute_work;

	struct samesource_info ss_info;

	struct timer_list rx_parity_timer;
	struct timer_list rx_detect_point_timer;

	spinlock_t rx_lock;  /* rx dmac clk lock */
	spinlock_t tx_lock;  /* tx dmac clk lock */

	/* Channel Allocation */
	unsigned int tx_cs_lpcm_ca;
	unsigned int rx_status0;
	unsigned int rx_status1;
	/* Standardization value by normal setting */
	unsigned int standard_tx_dmac;
	unsigned int standard_tx_freq;
	unsigned int rx_position_addr;

	int irq_earc_rx;
	int irq_earc_tx;
	/* freq for tx dmac clk */
	int tx_dmac_freq;
	int tx_heartbeat_state;
	int tx_stream_state;
	int same_src_on;
	/* ui earc/arc switch */
	int tx_ui_flag;
	/* earctx arc port id */
	int earctx_port;
	/* get from hdmirx */
	int earctx_5v;
	int suspend_clk_off;
	/* earc_rx_tx_disable_mask: bit0[tx_disable], bit1[rx_disable] */
	int earc_rx_tx_bit_dis_mask;
	/* ui earc/arc rx switch */
	int rx_ui_flag;
	/* get from hdmitx */
	int earcrx_5v;
	int tx_arc_status;
	int rx_cs_ready;
	int rx_state;
	int rx_pointer;
	int tx_mute_late;
	/* for hdmi rx special flow when reset hpd */
	int hpd_reset_special;

	/* audio codec type for tx */
	enum audio_coding_types tx_audio_coding_type;
	/* audio codec type for rx */
	enum audio_coding_types rx_audio_coding_type;
	/* audio codec type for tx by ui kcontrol setting */
	enum audio_coding_types ui_tx_audio_coding_type;
	/* audio codec type for recording tx setting */
	enum audio_coding_types last_tx_audio_coding_type;
	enum work_event event;
	enum sharebuffer_srcs samesource_sel;
	/*
	 * The device(eARC Rx) type, our chip is eARC Tx
	 * ATNDTYP_DISCNCT: For nothing device connected
	 * ATNDTYP_IDLE2: For CEC event to trigger ARC communication
	 * ATNDTYP_ARC: For CEC send ARC communication done to driver
	 * ATNDTYP_EARC: The device(eARC Rx) is eARC device
	 * ATNDTYP_EARC: The device is Connected with eARC module
	 */
	enum attend_type earctx_connected_device_type;

	u8 rx_cds_data[CDS_MAX_BYTES];
	u8 tx_cds_data[CDS_MAX_BYTES];
	u8 tx_latency;
	u8 bit_status_check;
	u8 rx_latency;

	/* whether dmac clock is on */
	bool rx_dmac_clk_on;
	bool tx_dmac_clk_on;
	bool rx_bootup_auto_cal;
	bool tx_bootup_auto_cal;
	/* mute in channel status */
	bool rx_cs_mute;
	bool tx_cs_mute;
	bool earctx_on;
	bool tx_earc_mode;
	bool tx_reset_hpd;
	bool tx_mute;
	bool resumed;
	/* stream ready to read the channel status and audio type */
	bool stream_stable;
	bool bch_err;
	bool rx_spdifin_mute;
	bool rx_parity_err;
	bool hold_bus_flag;
	bool shutdown;
	bool tx_d2a_enable;
	/* for suspend to disk (STD), once freeze done, any reset will be returned */
	bool tx_std_status;
	/* earc arc control init status for hpd detect */
	bool earctx_setup_done;
};

static struct earc *s_earc;

bool is_earc_spdif(void)
{
	return !!s_earc;
}

void  earc_mixer_enable(int enable)
{
	if (s_earc && s_earc->chipinfo)
		earc_mixer_source_enable(s_earc->tx_dmac_map, enable);
}

void  earc_fifo_reset(void)
{
	if (s_earc && s_earc->chipinfo)
		earc_mixer_fifo_rst(s_earc->tx_dmac_map);
}

bool get_earcrx_chnum_mult_mode(void)
{
	if (s_earc && s_earc->chipinfo)
		return s_earc->chipinfo->chnum_mult_mode;
	return false;
}

#define EARC_BUFFER_BYTES (512 * 1024 * 2)
#define EARC_RATES      (SNDRV_PCM_RATE_8000_192000)
#define EARC_FORMATS    (SNDRV_PCM_FMTBIT_S16_LE |\
			SNDRV_PCM_FMTBIT_S24_LE |\
			SNDRV_PCM_FMTBIT_S32_LE)

static const struct snd_pcm_hardware earc_hardware = {
	.info =
		SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID |
		SNDRV_PCM_INFO_INTERLEAVED |
		SNDRV_PCM_INFO_BLOCK_TRANSFER |
		SNDRV_PCM_INFO_PAUSE,

	.formats = EARC_FORMATS,

	.period_bytes_min = 64,
	.period_bytes_max = 128 * 1024,
	.periods_min = 2,
	.periods_max = 1024,
	.buffer_bytes_max = EARC_BUFFER_BYTES,

	.rate_min = 32000,
	.rate_max = 192000,
	.channels_min = 1,
	.channels_max = 32,
};

static void earc_clock_enable(void)
{
	struct earc *p_earc = s_earc;
	int ret = 0;

	if (!p_earc)
		return;

	if (!p_earc->chipinfo)
		return;

	if (p_earc->suspend_clk_off) {
		if (p_earc->chipinfo->tx_enable) {
			if (!IS_ERR_OR_NULL(p_earc->clk_tx_cmdc) &&
				!IS_ERR_OR_NULL(p_earc->clk_tx_cmdc_srcpll)) {
				ret = clk_set_parent(p_earc->clk_tx_cmdc, NULL);
				if (ret)
					dev_err(p_earc->dev, "Can't set clk_tx_cmdc parent as null\n");
				ret = clk_set_parent(p_earc->clk_tx_cmdc,
						p_earc->clk_tx_cmdc_srcpll);
				if (ret)
					dev_err(p_earc->dev, "Can't resume set clk_tx_cmdc parent clock\n");
			}
			if (!IS_ERR_OR_NULL(p_earc->clk_tx_dmac) &&
			    !IS_ERR_OR_NULL(p_earc->clk_tx_dmac_srcpll)) {
				unsigned long flags;
				ret = clk_set_parent(p_earc->clk_tx_dmac, NULL);
				if (ret)
					dev_err(p_earc->dev, "Can't set clk_tx_dmac parent as null\n");
				ret = clk_set_parent(p_earc->clk_tx_dmac,
						p_earc->clk_tx_dmac_srcpll);
				if (ret)
					dev_err(p_earc->dev, "Can't resume set clk_tx_dmac parent clock\n");
				ret = clk_prepare_enable(p_earc->clk_tx_dmac);
				if (ret)
					dev_err(p_earc->dev, "Can't resume enable earc clk_tx_dmac\n");

				spin_lock_irqsave(&p_earc->tx_lock, flags);
				p_earc->tx_dmac_clk_on = true;
				spin_unlock_irqrestore(&p_earc->tx_lock, flags);

				ret = clk_prepare_enable(p_earc->clk_tx_cmdc);
				if (ret)
					dev_err(p_earc->dev, "Can't resume enable earc clk_tx_cmdc\n");
			}
		}

		if (p_earc->chipinfo->rx_enable) {
			if (!IS_ERR_OR_NULL(p_earc->clk_rx_cmdc) &&
			    !IS_ERR_OR_NULL(p_earc->clk_rx_cmdc_srcpll)) {
				ret = clk_set_parent(p_earc->clk_rx_cmdc,
						p_earc->clk_rx_cmdc_srcpll);
				if (ret)
					dev_err(p_earc->dev, "Can't resume set clk_rx_cmdc parent clock\n");
			}
			if (!IS_ERR_OR_NULL(p_earc->clk_rx_dmac) &&
			    !IS_ERR_OR_NULL(p_earc->clk_rx_dmac_srcpll)) {
				ret = clk_set_parent(p_earc->clk_rx_dmac,
						p_earc->clk_rx_dmac_srcpll);
				if (ret)
					dev_err(p_earc->dev, "Can't resume set clk_rx_dmac parent clock\n");
				ret = clk_prepare_enable(p_earc->clk_rx_cmdc);
				if (ret)
					dev_err(p_earc->dev, "Can't resume enable earc clk_rx_cmdc\n");
				ret = clk_prepare_enable(p_earc->clk_rx_dmac);
				if (ret)
					dev_err(p_earc->dev, "Can't resume enable earc clk_rx_dmac\n");
				ret = clk_prepare_enable(p_earc->clk_rx_dmac_srcpll);
				if (ret)
					dev_err(p_earc->dev, "Can't resume enable earc clk_rx_dmac_srcpll\n");
			}
		}
	}
}

static void tx_hold_bus_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc,
					   tx_hold_bus_work);
	unsigned long flags;
	enum attend_type type;

	if (!p_earc->tx_cmdc_map)
		return;

	type = earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map);

	if (type != ATNDTYP_EARC)
		return;

	p_earc->hold_bus_flag = true;
	/* at lease 100ms by hdmi2.1 spec 9.5.2.5 */
	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on)
		earctx_dmac_mute_and_hold_bus(p_earc->tx_dmac_map, true);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

	msleep(260);

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on) {
		earctx_dmac_mute_and_hold_bus(p_earc->tx_dmac_map, false);
	}
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

	p_earc->hold_bus_flag = false;
	pr_info("earc tx hold bus and mute finish\n");
}

enum attend_type aml_get_earctx_connected_device_type(void)
{
	if (!s_earc)
		return -ENOTCONN;

	return s_earc->earctx_connected_device_type;
}

bool aml_get_earctx_reset_hpd(void)
{
	if (!s_earc)
		return 0;

	return s_earc->tx_reset_hpd;
}

static void earctx_reg_init_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, earctx_reg_init_work);
	bool st;

	mutex_lock(&earc_mutex);
	if (!p_earc->resumed)
		earc_clock_enable();
	st = p_earc->earctx_5v && p_earc->tx_ui_flag;
	if (!st) {
		/* set disconnect when cable plugout */
		p_earc->earctx_connected_device_type = ATNDTYP_DISCNCT;
		/* release earctx same source when cable plug out */
		aml_check_and_release_sharebuffer(NULL, EARCTX_DMAC);
		/* disable arc */
		if (p_earc->tx_cmdc_map)
			earctx_cmdc_arc_connect(p_earc->tx_cmdc_map, st);
		else
			pr_err("%s: tx_cmdc_map is NULL\n", __func__);
		/* clr set basic action when st == 0 */
		p_earc->earctx_setup_done = false;
	} else {
		/* set ATNDTYP_IDLE2 type as default when cable plugin */
		p_earc->earctx_connected_device_type = ATNDTYP_IDLE2;
		/* set basic action must be ready for hpd = high when st != 0 */
		p_earc->earctx_setup_done = true;
	}

	if (!p_earc->chipinfo) {
		mutex_unlock(&earc_mutex);
		return;
	}

	/* tx cmdc anlog init */
	earctx_cmdc_init(p_earc->tx_top_map, st, p_earc->chipinfo);
	/* synchronously record the d2a status by st after earctx_cmdc_init */
	p_earc->tx_d2a_enable = st;
	if (p_earc->tx_cmdc_map) {
		earctx_cmdc_earc_mode(p_earc->tx_cmdc_map, p_earc->tx_earc_mode);
		earctx_cmdc_hpd_detect(p_earc->tx_top_map,
				       p_earc->tx_cmdc_map,
				       p_earc->earctx_port, st);
	}
	mutex_unlock(&earc_mutex);
}

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
static void earctx_init(int earc_port, bool st)
{
	struct earc *p_earc = s_earc;

	p_earc->hold_bus_flag = false;
	schedule_work(&p_earc->earctx_reg_init_work);
	st = st && p_earc->tx_ui_flag;
	if (!st)
		schedule_delayed_work(&p_earc->send_uevent_work, 0);
	if (!p_earc->tx_bootup_auto_cal) {
		p_earc->tx_bootup_auto_cal = true;
		p_earc->event |= EVENT_TX_ANA_AUTO_CAL;
		schedule_work(&p_earc->work);
	}
	/* 5v in and arc mode when earctx_init, force to send idle2 event */
	if (st && !p_earc->tx_earc_mode)
		schedule_delayed_work(&p_earc->send_uevent_work, 0);
}

/* do basic setting with earc arc detect for hpd action*/
static void earctx_setup(struct earc *p_earc)
{
	bool st;

	mutex_lock(&earc_mutex);
	if (!p_earc->resumed)
		earc_clock_enable();
	st = p_earc->earctx_5v && p_earc->tx_ui_flag;
	if (!st) {
		/* set disconnect when cable plugout */
		p_earc->earctx_connected_device_type = ATNDTYP_DISCNCT;
		/* release earctx same source when cable plug out */
		aml_check_and_release_sharebuffer(NULL, EARCTX_DMAC);
		/* disable arc */
		if (!p_earc->tx_cmdc_map)
			dev_err(p_earc->dev, "tx_cmdc_map is NULL, skip arc connect\n");
		else
			earctx_cmdc_arc_connect(p_earc->tx_cmdc_map, st);
		/* set basic action must be ready for hpd = low or plugout when st == 0 */
		p_earc->earctx_setup_done = false;
		/* once st == 0, need reset to default status */
		p_earc->tx_arc_status = ATNDTYP_DISCNCT;
	} else {
		/* set ATNDTYP_IDLE2 type as default when cable plugin */
		p_earc->earctx_connected_device_type = ATNDTYP_IDLE2;
		/* set basic action must be ready for hpd = high when st != 0 */
		p_earc->earctx_setup_done = true;
	}

	if (!p_earc->chipinfo) {
		dev_err(p_earc->dev, "chipinfo is NULL, skip tx cmdc analog init\n");
		mutex_unlock(&earc_mutex);
		return;
	}

	/* tx cmdc anlog init */
	earctx_cmdc_init(p_earc->tx_top_map, st, p_earc->chipinfo);
	/* synchronously record the d2a status by st after earctx_cmdc_init */
	p_earc->tx_d2a_enable = st;
	if (!p_earc->tx_cmdc_map) {
		dev_err(p_earc->dev, "tx_cmdc_map is NULL, skip earc mode set\n");
	} else {
		earctx_cmdc_earc_mode(p_earc->tx_cmdc_map, p_earc->tx_earc_mode);
		earctx_cmdc_hpd_detect(p_earc->tx_top_map,
					p_earc->tx_cmdc_map,
					p_earc->earctx_port, st);
	}
	mutex_unlock(&earc_mutex);
}
#endif

/* reset hpd and wait hpd is high to response in hdmirx_callback */
static int earctx_discovery(struct earc *p_earc)
{
	unsigned long flags;

	if (!p_earc->earctx_5v) {
		dev_info(p_earc->dev, "cable is disconnect, no need set\n");
		return -1;
	}

	if (!p_earc->earctx_setup_done)
		return -1;

	/* first mute date before reset hpd */
	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on)
		earctx_dmac_mute(p_earc->tx_dmac_map, true);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
	if (!p_earc->tx_cmdc_map) {
		dev_err(p_earc->dev, "tx_cmdc_map is NULL\n");
		return -1;
	}

	if (p_earc->tx_earc_mode) {
		/* set arc initiated and arc_enable */
		earctx_cmdc_arc_connect(p_earc->tx_cmdc_map, false);
		/* set earc mode */
		earctx_cmdc_earc_mode(p_earc->tx_cmdc_map, true);
		p_earc->tx_reset_hpd = true;
		earctx_enable_d2a(p_earc->tx_top_map, true);
		p_earc->tx_d2a_enable = true;
	}
	rx_earc_hpd_cntl(); /* reset hpd */
#endif
	return 0;
}

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
		defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
static void enable_earctx_with_hpd_ctrl(void)
{
	struct earc *p_earc = s_earc;

	/* guard against s_earc being NULL before dereferencing its fields */
	if (!s_earc)
		return;

	earctx_enable_d2a(p_earc->tx_top_map, false);
	p_earc->tx_d2a_enable = false;
	/* set arc initiated and arc_enable */
	earctx_cmdc_arc_connect(p_earc->tx_cmdc_map, !p_earc->tx_earc_mode);
	/* set earc mode */
	earctx_cmdc_earc_mode(p_earc->tx_cmdc_map, p_earc->tx_earc_mode);
	/* for non-eARC, it need force to send idle2 event to cec */
	if ((earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map) == ATNDTYP_ARC ||
			earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map) == ATNDTYP_IDLE2))
		schedule_delayed_work(&p_earc->send_uevent_work, 0);
}
#endif

static void earcrx_init(bool st)
{
	struct earc *p_earc = s_earc;

	if (!p_earc || !p_earc->chipinfo)
		return;

	st = st && p_earc->rx_ui_flag;

	if (!p_earc->rx_bootup_auto_cal) {
		p_earc->rx_bootup_auto_cal = true;
		p_earc->event |= EVENT_RX_ANA_AUTO_CAL;
		schedule_work(&p_earc->work);
	}

	/* rx cmdc init */
	earcrx_cmdc_init(p_earc->rx_top_map,
			 st,
			 p_earc->chipinfo->rx_dmac_sync_int,
			 p_earc->chipinfo->rterm_on,
			 p_earc->chipinfo->rx_pll_new);

	earcrx_cmdc_set_int_mask(p_earc->rx_top_map, st);
	if (!st)
		p_earc->bch_err = false;

	earcrx_cmdc_arc_connect(p_earc->rx_cmdc_map, st);

	earcrx_cmdc_hpd_detect(p_earc->rx_cmdc_map, st);
}

static irqreturn_t earc_ddr_isr(int irq, void *data)
{
	struct snd_pcm_substream *substream =
		(struct snd_pcm_substream *)data;

	if (!snd_pcm_running(substream))
		return IRQ_HANDLED;

	snd_pcm_period_elapsed(substream);

	return IRQ_HANDLED;
}

static void earcrx_update_attend_event(struct earc *p_earc,
				       bool is_earc, bool state)
{
	if (state) {
		unsigned long flags;

		if (is_earc) {
			spin_lock_irqsave(&p_earc->rx_lock, flags);
			if (p_earc->rx_dmac_clk_on)
				earcrx_set_dmac_sync_ctrl(p_earc->rx_dmac_map, true, true);
			spin_unlock_irqrestore(&p_earc->rx_lock, flags);
			audio_send_uevent(p_earc->dev, EARCRX_ATNDTYP_EVENT, ATNDTYP_EARC);
		} else {
			spin_lock_irqsave(&p_earc->rx_lock, flags);
			if (p_earc->rx_dmac_clk_on)
				earcrx_set_dmac_sync_ctrl(p_earc->rx_dmac_map, false, true);
			spin_unlock_irqrestore(&p_earc->rx_lock, flags);
			audio_send_uevent(p_earc->dev, EARCRX_ATNDTYP_EVENT, ATNDTYP_ARC);
		}
	} else {
		audio_send_uevent(p_earc->dev, EARCRX_ATNDTYP_EVENT, ATNDTYP_DISCNCT);
	}
}

static void earcrx_pll_reset(struct earc *p_earc)
{
	int i = 0, count = 0;
	bool rx_pll_new = p_earc->chipinfo->rx_pll_new;

	earcrx_dmac_sync_int_enable(p_earc->rx_top_map, 0);
	earcrx_pll_refresh(p_earc->rx_top_map,
			   RST_BY_SELF,
			   true,
			   rx_pll_new);
	/* wait pll valid */
	usleep_range(350, 400);
	/* bit 31 is 1, and bit 30 is 0, then need reset pll */
	while (earcrx_get_pll_valid(p_earc->rx_top_map) &&
		!earcrx_get_pll_valid_auto(p_earc->rx_top_map)) {
		/* new arc in, add check bit29, then need reset pll */
		if (rx_pll_new &&
			earcrx_get_dmac_valid_auto(p_earc->rx_top_map))
			break;
		earcrx_pll_refresh(p_earc->rx_top_map,
					   RST_BY_SELF,
					   true,
					   rx_pll_new);
		dev_info(p_earc->dev, "refresh earcrx pll, i %d\n", i++);
		if (i >= 9) {
			dev_info(p_earc->dev,
				 "refresh earcrx pll failed\n");
			break;
		}
		usleep_range(350, 400);
	}

	/* there are 5 times continues bit 31 and bit 30 is 1 */
	i = 0;
	while (true) {
		if (earcrx_get_pll_valid(p_earc->rx_top_map) &&
		    earcrx_get_pll_valid_auto(p_earc->rx_top_map)) {
			i++;
		} else {
			i = 0;
			count++;
		}
		if (i >= 5 || count >= 2)
			break;
		usleep_range(45, 50);
	}

	i = 0;
	while (earcrx_dmac_get_irqs(p_earc->rx_top_map) & 0x10000000) {
		earcrx_dmac_sync_clr_irqs(p_earc->rx_top_map);
		i++;
		if (i > 5)
			break;
		usleep_range(45, 50);
	}

	earcrx_dmac_sync_int_enable(p_earc->rx_top_map, 1);
	dev_info(p_earc->dev, "earcrx pll %d, auto %d, pending is 0x%x\n",
		earcrx_get_pll_valid(p_earc->rx_top_map),
		earcrx_get_pll_valid_auto(p_earc->rx_top_map),
		earcrx_dmac_get_irqs(p_earc->rx_top_map));
}

static void valid_auto_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, rx_dmac_int_work);

	earcrx_pll_reset(p_earc);
}

static void earcrx_pll_detect(struct earc *p_earc)
{
	int i = 0, count = 0;
	int valid, valid_auto;

	/* max loop count is 10000 */
	while (i++ < 10000) {
		valid = earcrx_get_pll_valid(p_earc->rx_top_map);
		valid_auto = earcrx_get_pll_valid_auto(p_earc->rx_top_map);
		/* EARCRX_PLL_STAT0 bit 31 and bit 30 is 1, exit */
		if (valid && valid_auto)
			break;

		/* there are 2 times continues bit 31 is 0 and bit 30 is 1,
		 * set pll lock force.
		 */
		if (!valid && valid_auto &&
		    earcrx_div_afc_out(p_earc->rx_top_map) == 0x1f)
			count++;
		else
			count = 0;

		if (count >= 2)
			earcrx_pll_lock_force(p_earc->rx_top_map, true);

		usleep_range(450, 500);

		/* disable pll lock force after sometime(500us) */
		if (count >= 2) {
			earcrx_pll_lock_force(p_earc->rx_top_map, false);
			count = 0;
		}
	}
}

static void rx_pll_detect_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(to_delayed_work(p_work),
			struct earc, rx_pll_detect_work);

	earcrx_pll_detect(p_earc);
}

static irqreturn_t rx_handler(int irq, void *data)
{
	struct earc *p_earc = (struct earc *)data;
	unsigned int mask = earcrx_dmac_get_mask(p_earc->rx_top_map);

	p_earc->rx_status0 = earcrx_cdmc_get_irqs(p_earc->rx_top_map);
	if (p_earc->rx_status0)
		earcrx_cdmc_clr_irqs(p_earc->rx_top_map, p_earc->rx_status0);

	p_earc->rx_status1 = earcrx_dmac_get_irqs(p_earc->rx_top_map);
	p_earc->rx_status1 = p_earc->rx_status1 & mask;
	if (p_earc->rx_status1)
		earcrx_dmac_clr_irqs(p_earc->rx_top_map, p_earc->rx_status1);

	return IRQ_WAKE_THREAD;
}

static void rx_parity_restart_timer(struct earc *p_earc, int delay)
{
	mod_timer(&p_earc->rx_parity_timer, jiffies + msecs_to_jiffies(delay));
	dev_dbg(p_earc->dev, "rx_parity_timer restart, %d\n", delay);
}

static void rx_parity_stop_timer(struct earc *p_earc)
{
	del_timer_sync(&p_earc->rx_parity_timer);
	p_earc->rx_parity_err = false;
	dev_dbg(p_earc->dev, "rx_parity_timer stop\n");
}

static void rx_parity_timer_func(struct timer_list *t)
{
	struct earc *p_earc = from_timer(p_earc, t, rx_parity_timer);
	bool unmute_later = p_earc->rx_cs_mute || !p_earc->stream_stable;

	if (!unmute_later) {
		earcrx_spdifin_mute(p_earc->rx_dmac_map, false);
		p_earc->rx_spdifin_mute = false;
	}
	p_earc->rx_parity_err = false;
	dev_info(p_earc->dev, "rx_parity_timer func unmute later:%d, stable %d\n",
		unmute_later, p_earc->stream_stable);
}

static void earcrx_unstable_handle(struct earc *p_earc)
{
	earcrx_spdifin_mute(p_earc->rx_dmac_map, true);
	p_earc->rx_spdifin_mute = true;
	p_earc->rx_parity_err = true;
	if (!p_earc->chipinfo)
		return;
	earcrx_pll_refresh(p_earc->rx_top_map, RST_BY_SELF, true,
					p_earc->chipinfo->rx_pll_new);
	rx_parity_restart_timer(p_earc, 100);
}

static irqreturn_t earc_rx_isr(int irq, void *data)
{
	struct earc *p_earc = (struct earc *)data;
	unsigned long flags;

	if (p_earc->rx_status0 & INT_EARCRX_CMDC_TIMEOUT) {
		earcrx_update_attend_event(p_earc,
					   false, false);

		dev_info(p_earc->dev, "EARCRX_CMDC_TIMEOUT\n");
	}

	if (p_earc->rx_status0 & INT_EARCRX_CMDC_IDLE2) {
		earcrx_update_attend_event(p_earc,
					   false, true);

		dev_info(p_earc->dev, "EARCRX_CMDC_IDLE2\n");
	}
	if (p_earc->rx_status0 & INT_EARCRX_CMDC_IDLE1) {
		earcrx_update_attend_event(p_earc,
					   false, false);

		dev_info(p_earc->dev, "EARCRX_CMDC_IDLE1\n");
	}
	if (p_earc->rx_status0 & INT_EARCRX_CMDC_DISC2)
		dev_info(p_earc->dev, "EARCRX_CMDC_DISC2\n");
	if (p_earc->rx_status0 & INT_EARCRX_CMDC_DISC1)
		dev_info(p_earc->dev, "EARCRX_CMDC_DISC1\n");
	if (p_earc->rx_status0 & INT_EARCRX_CMDC_EARC) {
		if (p_earc->chipinfo && p_earc->chipinfo->rx_pll_new)
			schedule_delayed_work(&p_earc->rx_pll_detect_work, msecs_to_jiffies(50));

		p_earc->bit_status_check = 0x81;
		p_earc->rx_state = 0;
		earcrx_cmdc_set_cds(p_earc->rx_cmdc_map, p_earc->rx_cds_data);
		earcrx_update_attend_event(p_earc,
					   true, true);

		dev_info(p_earc->dev, "EARCRX_CMDC_EARC\n");
	}

	if (p_earc->rx_status0 & INT_EARCRX_CMDC_LOSTHB)
		dev_info(p_earc->dev, "EARCRX_CMDC_LOSTHB\n");

	if (p_earc->rx_status0 & INT_EARCRX_CMDC_STATUS_CH) {
		int rx_state = earcrx_cmdc_get_rx_stat_bits(p_earc->rx_cmdc_map);

		dev_info(p_earc->dev, "EARCRX_CMDC_STATUS_CH rx state: 0x%x, last state: 0x%x\n",
			rx_state, p_earc->rx_state);

		/*
		 * bit 3: CAP_CHNG
		 */
		if (p_earc->rx_state & (0x1 << 3) && !(rx_state & (0x1 << 3)))
			earcrx_cmdc_set_latency(p_earc->rx_cmdc_map, &p_earc->rx_latency);

		p_earc->rx_state = rx_state;

		if (p_earc->rx_status0 & INT_EARCRX_CMDC_HB_STATUS) {
			u8 status = earcrx_cmdc_get_tx_stat_bits(p_earc->rx_cmdc_map);

			/* bit 1: HDMI_HPD, bit 7: EARC_VALID */
			#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
			if (status == 0x81 && p_earc->bit_status_check == 0x80) {
				meson_tx_earc_hpd_process(CONN_HDMITX_AUDIO);
				dev_info(p_earc->dev, "hdmitx ext plugin handler\n");
			}
			#endif

			p_earc->bit_status_check = status;
		}

		dev_dbg(p_earc->dev, "EARCRX_CMDC_STATUS_CH\n");
	}

	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on) {
		if (p_earc->rx_status1 & INT_EARCRX_ANA_RST_C_EARCRX_DIV2_HOLD_SET)
			dev_info(p_earc->dev, "EARCRX_ANA_RST_C_EARCRX_DIV2_HOLD_SET\n");

		if (p_earc->rx_status1 & INT_EARCRX_ANA_RST_C_NEW_FORMAT_SET) {
			dev_info(p_earc->dev, "EARCRX_ANA_RST_C_NEW_FORMAT_SET\n");

			earcrx_pll_refresh(p_earc->rx_top_map,
					   RST_BY_SELF, true,
					   p_earc->chipinfo->rx_pll_new);
		}

		if (p_earc->rx_status1 & INT_EARCRX_ERR_CORRECT_C_BCHERR_INT_SET) {
			dev_dbg(p_earc->dev, "EARCRX_ERR_CORRECT_BCHERR\n");
			p_earc->bch_err = true;
		}
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_R_PARITY_ERR) {
			dev_info(p_earc->dev, "ARCRX_R_PARITY_ERR reset\n");
			earcrx_unstable_handle(p_earc);
		}

		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_C_CHST_MUTE_CLR) {
			mmio_update_bits(p_earc->rx_dmac_map, EARCRX_ERR_CORRECT_CTRL0,
				0x3,
				0x1); /* EARCRX_ERR_CORRECT_CTRL0 force mode enable */
			dev_info(p_earc->dev, "INT_ARCRX_BIPHASE_DECODE_C_CHST_MUTE_CLR\n");
		}
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_C_FIND_PAPB)
			dev_dbg(p_earc->dev, "ARCRX_C_FIND_PAPB\n");
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_C_VALID_CHANGE)
			dev_dbg(p_earc->dev, "ARCRX_C_VALID_CHANGE\n");
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_C_FIND_NONPCM2PCM)
			dev_dbg(p_earc->dev, "ARCRX_C_FIND_NONPCM2PCM\n");
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_C_PCPD_CHANGE)
			dev_dbg(p_earc->dev, "ARCRX_C_PCPD_CHANGE\n");
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_C_CH_STATUS_CHANGE) {
			int mute = earcrx_get_cs_mute(p_earc->rx_dmac_map);

			if (p_earc->rx_spdifin_mute != mute) {
				bool unmute_later = !mute &&
					(p_earc->rx_parity_err || !p_earc->stream_stable);

				if (!unmute_later) {
					earcrx_spdifin_mute(p_earc->rx_dmac_map, mute);
					p_earc->rx_spdifin_mute = mute;
				}
				dev_info(p_earc->dev, "ARCRX_C_CH_STATUS_CHANGE, unmute_later %d\n",
					unmute_later);
			}
			if (p_earc->rx_cs_mute != mute) {
				if (!mute) {
					/* EARCRX_ERR_CORRECT_CTRL0 force mode disable */
					mmio_update_bits(p_earc->rx_dmac_map,
						EARCRX_ERR_CORRECT_CTRL0,
						0x3,
						0x0);
				}
				p_earc->rx_cs_mute = mute;
				dev_info(p_earc->dev, "ARCRX_C_CH_STATUS_CHANGE, mute %d,\n", mute);
			}
		}
		if (p_earc->rx_status1 & INT_EARCRX_BIPHASE_DECODE_NEW_C_CH_STATUS_CHANGE)
			/* add new channel status change int for A9, maybe use for some case */
			dev_dbg(p_earc->dev, "INT_EARCRX_BIPHASE_DECODE_NEW_C_CH_STATUS_CHANGE with block size\n");
		if (p_earc->rx_status1 & INT_ARCRX_BIPHASE_DECODE_I_SAMPLE_MODE_CHANGE)
			dev_dbg(p_earc->dev, "ARCRX_I_SAMPLE_MODE_CHANGE\n");
		if (p_earc->chipinfo && p_earc->chipinfo->rx_dmac_sync_int &&
		    p_earc->rx_status1 & INT_EARCRX_DMAC_VALID_AUTO_NEG_INT_SET) {
			earcrx_dmac_sync_int_enable(p_earc->rx_top_map, 0);
			schedule_work(&p_earc->rx_dmac_int_work);
			dev_info(p_earc->dev, "%s EARCRX_DMAC_VALID_AUTO_NEG_INT_SET\n", __func__);
		} else if (p_earc->chipinfo->unstable_tick_sel &&
			   p_earc->rx_status1 & INT_EARCRX_DMAC_VALID_AUTO_NEG_INT_SET) {
			earcrx_dmac_sync_clr_irqs(p_earc->rx_top_map);
			dev_info(p_earc->dev, "%s unstable tick happen\n", __func__);
			earcrx_unstable_handle(p_earc);
		}
	}
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	return IRQ_HANDLED;
}

static void earctx_update_attend_event(struct earc *p_earc,
				       bool is_earc, bool state)
{
	unsigned long flags;
	bool send = false;

	if (p_earc->shutdown)
		return;
	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (state) {
		if (is_earc) {
			if (p_earc->tx_arc_status != ATNDTYP_EARC) {
				p_earc->earctx_connected_device_type = ATNDTYP_EARC;
				if (p_earc->tx_dmac_clk_on)
					earctx_compressed_enable(p_earc->tx_dmac_map,
						ATNDTYP_EARC, p_earc->tx_audio_coding_type, true);
				send = true;
				p_earc->tx_arc_status = ATNDTYP_EARC;
			}
		} else {
			/* if the connected device is earc, lost HB still is earc device */
			if (p_earc->earctx_connected_device_type != ATNDTYP_EARC)
				p_earc->earctx_connected_device_type = ATNDTYP_IDLE2;
			if (!p_earc->tx_cmdc_map) {
				spin_unlock_irqrestore(&p_earc->tx_lock, flags);
				return;
			}
			if ((earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map) == ATNDTYP_ARC) ||
			earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map) == ATNDTYP_IDLE2) {
				if (p_earc->tx_dmac_clk_on)
					earctx_compressed_enable(p_earc->tx_dmac_map,
						ATNDTYP_ARC, p_earc->tx_audio_coding_type, true);
				send = true;
				/* Always send IDLE2 to CEC when type is IDLE2 or ARC*/
				p_earc->tx_arc_status = ATNDTYP_IDLE2;
			}
		}
	} else {
		/* send uevent when first is disconnect status and it is't reset hpd by earc */
		if (p_earc->tx_arc_status != ATNDTYP_DISCNCT && !p_earc->tx_reset_hpd) {
			send = true;
			p_earc->tx_arc_status = ATNDTYP_DISCNCT;
			p_earc->earctx_connected_device_type  = ATNDTYP_DISCNCT;
		}
	}

	if (p_earc->tx_dmac_clk_on)
		/* chipinfo may be NULL on some platforms, guard before dereference */
		if (p_earc->chipinfo)
			earctx_dmac_force_mode(p_earc->tx_dmac_map, is_earc, true,
				p_earc->chipinfo->tx_pll_new);
	/* once ui disable earc, no need any event to cec */
	if (!p_earc->tx_ui_flag)
		send =  false;
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

	if (send) {
		dev_info(p_earc->dev, "send EARCTX_ARC_STATE=%d\n", p_earc->tx_arc_status);
		audio_send_uevent(p_earc->dev, EARCTX_ATNDTYP_EVENT, p_earc->tx_arc_status);
	}
}

static irqreturn_t earc_tx_isr(int irq, void *data)
{
	struct earc *p_earc = (struct earc *)data;
	unsigned int status0 = earctx_cdmc_get_irqs(p_earc->tx_top_map);

	if (status0)
		earctx_cdmc_clr_irqs(p_earc->tx_top_map, status0);

	if (status0 & INT_EARCTX_CMDC_EARC) {
		schedule_delayed_work(&p_earc->send_uevent_work, 0);
		p_earc->tx_reset_hpd = false;
		dev_info(p_earc->dev, "EARCTX_CMDC_EARC\n");
	}

	if (status0 & INT_EARCTX_CMDC_DISC1)
		dev_info(p_earc->dev, "EARCTX_CMDC_DISC1\n");
	if (status0 & INT_EARCTX_CMDC_DISC2)
		dev_info(p_earc->dev, "INT_EARCTX_CMDC_DISC2\n");
	if (status0 & INT_EARCTX_CMDC_STATUS_CH) {
		int state;

		if (!p_earc->tx_cmdc_map) {
			dev_info(p_earc->dev,
				 "EARCTX_CMDC_STATUS_CH with NULL tx_cmdc_map\n");
		} else {
			mutex_lock(&earc_mutex);
			if (!p_earc->resumed)
				earc_clock_enable();
			state = earctx_cmdc_get_tx_stat_bits(p_earc->tx_cmdc_map);

			dev_info(p_earc->dev,
				 "EARCTX_CMDC_STATUS_CH tx state: 0x%x, last state: 0x%x\n",
				 state, p_earc->tx_heartbeat_state);
			/*
			 * bit 1: tx_stat_chng_conf
			 * bit 2: tx_cap_chng_conf
			 */
			if ((p_earc->tx_heartbeat_state & (0x1 << 2) &&
			     !(state & (0x1 << 2))) ||
			    (p_earc->tx_heartbeat_state & (0x1 << 1) &&
			     !(state & (0x1 << 1)))) {
				earctx_cmdc_get_latency(p_earc->tx_cmdc_map,
							&p_earc->tx_latency);
				earctx_cmdc_get_cds(p_earc->tx_cmdc_map,
						    p_earc->tx_cds_data);
			}
			/* bit 5 is rx_cap_chng */
			if (p_earc->tx_heartbeat_state & (0x1 << 5))
				earctx_update_attend_event(p_earc, true, true);
			p_earc->tx_heartbeat_state = state;
			mutex_unlock(&earc_mutex);
		}
	}
	if (status0 & INT_EARCTX_CMDC_HB_STATUS)
		dev_dbg(p_earc->dev, "EARCTX_CMDC_HB_STATUS\n");
	if (status0 & INT_EARCTX_CMDC_LOSTHB)
		dev_info(p_earc->dev, "EARCTX_CMDC_LOSTHB\n");
	if (status0 & INT_EARCTX_CMDC_TIMEOUT) {
		dev_info(p_earc->dev, "EARCTX_CMDC_TIMEOUT\n");
		mutex_lock(&earc_mutex);
		if (!p_earc->resumed)
			earc_clock_enable();
		if (!p_earc->tx_cmdc_map) {
			mutex_unlock(&earc_mutex);
			return IRQ_HANDLED;
		}
		/* change to default ARC mode when timeout*/
		earctx_cmdc_arc_connect(p_earc->tx_cmdc_map, true);
		mutex_unlock(&earc_mutex);
		p_earc->tx_reset_hpd = false;
	}
	if (status0 & INT_EARCTX_CMDC_RECV_NACK)
		dev_dbg(p_earc->dev, "EARCTX_CMDC_RECV_NACK\n");
	if (status0 & INT_EARCTX_CMDC_RECV_NORSP)
		dev_dbg(p_earc->dev, "EARCTX_CMDC_RECV_NORSP\n");
	if (status0 & INT_EARCTX_CMDC_RECV_UNEXP)
		dev_info(p_earc->dev, "EARCTX_CMDC_RECV_UNEXP\n");
	if (status0 & INT_EARCTX_CMDC_IDLE1) {
		/* status maybe hpd low or plugout, for plugout has callback handle*/
		dev_info(p_earc->dev, "EARCTX_CMDC_IDLE1\n");
		mutex_lock(&earc_mutex);
		if (!p_earc->resumed)
			earc_clock_enable();
		/* only send eARC/ARC DISCONNECT when real plugout */
		if (!p_earc->tx_reset_hpd && !p_earc->earctx_5v)
			earctx_update_attend_event(p_earc, false, false);
		mutex_unlock(&earc_mutex);
	}
	if (status0 & INT_EARCTX_CMDC_IDLE2) {
		mutex_lock(&earc_mutex);
		if (!p_earc->resumed)
			earc_clock_enable();
		dev_info(p_earc->dev, "EARCTX_CMDC_IDLE2\n");
		/* send IDLE2 to CEC && must keep 5V plugin to avoid unstable plug status */
		if (!p_earc->tx_reset_hpd && p_earc->earctx_5v)
			earctx_update_attend_event(p_earc, false, true);
		mutex_unlock(&earc_mutex);
	}

	if (p_earc->tx_dmac_clk_on) {
		unsigned int status1 = earctx_dmac_get_irqs(p_earc->tx_top_map);

		if (status1)
			earctx_dmac_clr_irqs(p_earc->tx_top_map, status1);

		if (status1 & INT_EARCTX_FEM_C_HOLD_CLR) {
			mutex_lock(&earc_mutex);
			p_earc->hold_bus_flag = false;
			earctx_dmac_mute(p_earc->tx_dmac_map, true);
			/* always reset the timer calcation for workqueue */
			cancel_delayed_work(&p_earc->cs_mute_work);
			schedule_delayed_work(&p_earc->cs_mute_work,
						msecs_to_jiffies(500));
			mutex_unlock(&earc_mutex);
			dev_info(p_earc->dev, "EARCTX_FEM_C_HOLD_CLR\n");
		}
		if (status1 & INT_EARCTX_FEM_C_HOLD_START)
			dev_info(p_earc->dev, "EARCTX_FEM_C_HOLD_START\n");
		if (status1 & INT_EARCTX_ERRCORR_C_FIFO_THD_LESS_PASS)
			dev_dbg(p_earc->dev, "EARCTX_ECCFIFO_OVERFLOW\n");
		if (status1 & INT_EARCTX_ERRCORR_C_FIFO_OVERFLOW)
			dev_dbg(p_earc->dev, "EARCTX_ECC_FIFO_OVERFLOW\n");
		if (status1 & INT_EARCTX_ERRCORR_C_FIFO_EMPTY)
			dev_dbg(p_earc->dev, "EARCTX_ECC_FIFO_EMPTY\n");
	}

	return IRQ_HANDLED;
}

static int earc_open(struct snd_soc_component *component, struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct snd_soc_pcm_runtime *rtd = substream->private_data;
	struct snd_soc_dai *cpu_dai;
	struct device *dev;
	struct earc *p_earc;
	int ret = 0;

	if (!rtd || !rtd->dais)
		return -EINVAL;
	cpu_dai = snd_soc_rtd_to_cpu(rtd, 0);
	if (!cpu_dai || !cpu_dai->dev)
		return -EINVAL;
	dev = cpu_dai->dev;
	p_earc = (struct earc *)dev_get_drvdata(dev);
	if (!p_earc)
		return -EINVAL;

	snd_soc_set_runtime_hwparams(substream, &earc_hardware);
	snd_pcm_lib_preallocate_pages(substream, SNDRV_DMA_TYPE_DEV,
		dev, EARC_BUFFER_BYTES / 2, EARC_BUFFER_BYTES);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		/* select hdmirx arc source from earctx spdif */
		arc_earc_source_select(EARCTX_SPDIF_TO_HDMIRX);
		if (p_earc->same_src_on) {
			aml_check_and_release_sharebuffer(NULL, EARCTX_DMAC);
			earctx_enable(p_earc->tx_top_map,
				      p_earc->tx_cmdc_map,
				      p_earc->tx_dmac_map,
				      p_earc->tx_audio_coding_type,
				      false,
				      p_earc->chipinfo);
		}

		p_earc->fddr = aml_audio_register_frddr(dev,
			earc_ddr_isr, substream, false);
		if (!p_earc->fddr) {
			ret = -ENXIO;
			dev_err(dev, "failed to claim frddr\n");
			goto err_ddr;
		}
		p_earc->earctx_on = true;
		/* it is't same source case, so use the format by kcontrol setting */
		p_earc->tx_audio_coding_type = p_earc->ui_tx_audio_coding_type;
		p_earc->tx_stream_state = SNDRV_PCM_STATE_OPEN;
	} else {
		p_earc->rx_pointer = 0;
		p_earc->tddr = aml_audio_register_toddr(dev,
			earc_ddr_isr, substream, 0);
		if (!p_earc->tddr) {
			ret = -ENXIO;
			dev_err(dev, "failed to claim toddr\n");
			goto err_ddr;
		}
	}

	runtime->private_data = p_earc;

	return 0;
err_ddr:
	snd_pcm_lib_free_pages(substream);
	return ret;
}

static int earc_close(struct snd_soc_component *component, struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct earc *p_earc = runtime->private_data;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		p_earc->earctx_on = false;
		aml_audio_unregister_frddr(p_earc->dev, substream);
	} else {
		if (!p_earc->chipinfo->rx_pll_new)
			del_timer_sync(&p_earc->rx_detect_point_timer);
		aml_audio_unregister_toddr(p_earc->dev, substream, 0);
	}

	runtime->private_data = NULL;
	snd_pcm_lib_free_pages(substream);

	return 0;
}

static int earc_hw_params(struct snd_soc_component *component,
			struct snd_pcm_substream *substream,
			struct snd_pcm_hw_params *hw_params)
{
	return snd_pcm_lib_malloc_pages(substream,
			params_buffer_bytes(hw_params));
}

static int earc_hw_free(struct snd_soc_component *component, struct snd_pcm_substream *substream)
{
	/* runtime may be NULL if hw_free is called without hw_params */
	if (!substream->runtime)
		return 0;

	snd_pcm_lib_free_pages(substream);

	return 0;
}

static int earc_prepare(struct snd_soc_component *component, struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct earc *p_earc;
	unsigned int start_addr, end_addr, int_addr;
	unsigned int period, threshold;

	if (!runtime)
		return -EINVAL;

	p_earc = runtime->private_data;
	if (!p_earc)
		return -EINVAL;

	start_addr = runtime->dma_addr;
	end_addr = start_addr + runtime->dma_bytes - FIFO_BURST;
	period	 = frames_to_bytes(runtime, runtime->period_size);
	int_addr = period / FIFO_BURST;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		struct frddr *fr = p_earc->fddr;

		if (!fr) {
			pr_err("earc frddr is null\n");
			return -EINVAL;
		}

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
		struct toddr *to = p_earc->tddr;

		if (!p_earc->tddr)
			return -EINVAL;

		if (!to) {
			pr_err("earc toddr is null\n");
			return -EINVAL;
		}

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

static snd_pcm_uframes_t earc_pointer(struct snd_soc_component *component,
	struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct earc *p_earc;
	unsigned int addr, start_addr;
	snd_pcm_uframes_t frames;

	if (!runtime)
		return 0;
	p_earc = runtime->private_data;
	if (!p_earc)
		return 0;

	start_addr = runtime->dma_addr;
	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		if (!p_earc->fddr)
			return 0;
		addr = aml_frddr_get_position(p_earc->fddr);
	} else {
		if (!p_earc->tddr)
			return 0;

		addr = aml_toddr_get_position(p_earc->tddr);
		p_earc->rx_pointer = 1;
	}

	frames = bytes_to_frames(runtime, addr - start_addr);
	if (frames > runtime->buffer_size)
		frames = 0;

	return frames;
}

static int earc_mmap(struct snd_soc_component *component,
		struct snd_pcm_substream *substream,
		struct vm_area_struct *vma)
{
	return snd_pcm_lib_default_mmap(substream, vma);
}

static int earc_ioctl(struct snd_soc_component *component,
	struct snd_pcm_substream *substream,
	unsigned int cmd, void *arg)
{
	return snd_pcm_lib_ioctl(substream, cmd, arg);
}

static int earc_dai_prepare(struct snd_pcm_substream *substream,
	struct snd_soc_dai *cpu_dai)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct earc *p_earc = snd_soc_dai_get_drvdata(cpu_dai);
	unsigned int bit_depth = snd_pcm_format_width(runtime->format);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		struct frddr *fr = p_earc->fddr;
		enum frddr_dest dst = EARCTX_DMAC;
		unsigned int fifo_id;
		enum attend_type type = earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map);

		dev_info(p_earc->dev,
			"%s connected, Expected frddr dst:%s\n",
			(type == ATNDTYP_ARC) ? "ARC" : "eARC",
			frddr_src_get_str(dst));
		fifo_id = aml_frddr_get_fifo_id(fr);

		aml_frddr_set_format(fr,
				     runtime->channels,
				     runtime->rate,
				     bit_depth - 1,
				     spdifout_get_frddr_type(bit_depth));
		aml_frddr_select_dst(fr, dst);

		earctx_dmac_init(p_earc->tx_top_map,
				 p_earc->tx_dmac_map,
				 p_earc->chipinfo,
				 3,
				 0x10,
				 p_earc->tx_mute,
				 runtime->channels);
		earctx_dmac_set_format(p_earc->tx_dmac_map,
				       fr->fifo_id,
				       bit_depth - 1,
				       spdifout_get_frddr_type(bit_depth));
		earctx_set_cs_mute(p_earc->tx_dmac_map, p_earc->tx_cs_mute);

		p_earc->tx_stream_state = SNDRV_PCM_STATE_PREPARED;
	} else {
		struct toddr *to = p_earc->tddr;
		unsigned int msb = 0, lsb = 0, toddr_type = 0;
		unsigned int src = EARCRX_DMAC;
		struct toddr_fmt fmt;
		enum attend_type type =
			earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map);

		if (type == ATNDTYP_DISCNCT) {
			dev_err(p_earc->dev,
				"Neither eARC_RX or ARC_RX is attended!\n");
			return -ENOTCONN;
		}

		dev_info(p_earc->dev,
			"%s connected, Expected toddr src:%s\n",
			(type == ATNDTYP_ARC) ? "ARC" : "eARC",
			toddr_src_get_str(src));

		if (bit_depth == 32)
			toddr_type = 3;
		else if (bit_depth == 24)
			toddr_type = 4;
		else
			toddr_type = 0;

		msb = 28 - 1;
		lsb = (bit_depth == 16) ? 28 - bit_depth : 4;
		if (get_resample_version() >= T5_RESAMPLE &&
		    get_resample_source(RESAMPLE_A) == EARCRX_DMAC) {
			msb = 32 - 1;
			lsb = 32 - bit_depth;
		}

		fmt.type      = toddr_type;
		fmt.msb       = msb;
		fmt.lsb       = lsb;
		fmt.endian    = 0;
		fmt.bit_depth = bit_depth;
		fmt.ch_num    = runtime->channels;
		fmt.rate      = runtime->rate;

		aml_toddr_select_src(to, src);
		aml_toddr_set_format(to, &fmt);

		earcrx_dmac_init(p_earc->rx_top_map,
				 p_earc->rx_dmac_map,
				 p_earc->chipinfo->unstable_tick_sel,
				 p_earc->chipinfo->chnum_mult_mode,
				 fmt.ch_num);
		earcrx_arc_init(p_earc->rx_dmac_map, p_earc->chipinfo->rx_pcpd_hw_ecc_check);
	}

	return 0;
}

/* normal 1 audio clk src both for 44.1k and 48k */
static void earctx_set_dmac_freq_normal_1(struct earc *p_earc, unsigned int freq,  bool tune)
{
	unsigned int mpll_freq = freq *
		mpll2dmac_clk_ratio_by_type(p_earc->tx_audio_coding_type);

	/* make sure mpll_freq doesn't exceed MPLL max freq */
	while (mpll_freq > AML_MPLL_FREQ_MAX)
		mpll_freq = mpll_freq >> 1;

	dev_info(p_earc->dev, "%s, set src freq:%d\n", __func__, mpll_freq);
	/* same with tdm mpll */
	clk_set_rate(p_earc->clk_tx_dmac_srcpll, mpll_freq);
}

/* 2 audio clk src each for 44.1k and 48k */
static void earctx_set_dmac_freq_normal_2(struct earc *p_earc, unsigned int freq,  bool tune)
{
	int ret = 0;
	int ratio = 0;

	if (p_earc->standard_tx_freq % 8000 == 0) {
		ret = clk_set_parent(p_earc->clk_tx_dmac, p_earc->clk_tx_dmac_srcpll);
		if (ret)
			dev_warn(p_earc->dev, "can't set clk_tx_dmac parent srcpll clock\n");
		ratio = MPLL_HBR_FIXED_FREQ / p_earc->standard_tx_dmac;
		clk_set_rate(p_earc->clk_tx_dmac_srcpll, freq * ratio);
		if (p_earc->chipinfo->tx_pll_new) {
			earc_tx_clk_ana_sel(0);  /* use normal earctx_dmac_clk */
			new_earctx_hifi1_auto_cal(p_earc->tx_top_map, 0, 0);
		}
	} else if (p_earc->standard_tx_freq % 11025 == 0) {
		ret = clk_set_parent(p_earc->clk_tx_dmac, p_earc->clk_src_cd);
		if (ret)
			dev_warn(p_earc->dev, "can't set clk_tx_dmac parent cd clock\n");
		ratio = MPLL_CD_FIXED_FREQ / p_earc->standard_tx_dmac;
		clk_set_rate(p_earc->clk_src_cd, freq * ratio);
		if (p_earc->chipinfo->tx_pll_new) {
			earc_tx_clk_ana_sel(1);  /* use earctx_dmac_ana_clk */
			new_earctx_hifi1_auto_cal(p_earc->tx_top_map, ratio, 1);
		}
	} else {
		dev_warn(p_earc->dev, "unsupport clock rate %d\n",
			p_earc->standard_tx_freq);
	}
	dev_info(p_earc->dev, "%s, set src freq:%d\n", __func__, freq * ratio);
}

static void earctx_set_dmac_freq_normal(struct earc *p_earc, unsigned int freq,  bool tune)
{
	if (freq == 0) {
		dev_err(p_earc->dev, "%s(), clk 0 err\n", __func__);
		return;
	}

	if (IS_ERR_OR_NULL(p_earc->fddr)) {
		dev_err(p_earc->dev, "%s(), fddr is null\n", __func__);
		return;
	}

	if (IS_ERR_OR_NULL(p_earc->clk_src_cd))
		earctx_set_dmac_freq_normal_1(p_earc, freq, tune);
	else
		earctx_set_dmac_freq_normal_2(p_earc, freq, tune);

	p_earc->tx_dmac_freq = freq;
	if (!tune)
		clk_set_rate(p_earc->clk_tx_dmac, freq);

	dev_dbg(p_earc->dev,
		"%s, tune 0x%x p_earc->standard_tx_freq %d set freq:%d, get freq:%lu, get src freq:%lu, standard_tx_dmac %d\n",
		__func__, tune,
		p_earc->standard_tx_freq,
		freq,
		clk_get_rate(p_earc->clk_tx_dmac),
		clk_get_rate(p_earc->clk_tx_dmac_srcpll),
		p_earc->standard_tx_dmac);
}

static void earctx_set_dmac_freq(struct earc *p_earc, unsigned int freq,  bool tune)
{
	earctx_set_dmac_freq_normal(p_earc, freq, tune);
}

static void earctx_update_clk(struct earc *p_earc,
			      unsigned int channels,
			      unsigned int rate)
{
	unsigned int multi = audio_multi_clk(p_earc->tx_audio_coding_type);
	unsigned int freq = rate * 128 * EARC_DMAC_MUTIPLIER * multi;

	dev_info(p_earc->dev, "rate %d, set %dX normal dmac clk, p_earc->tx_dmac_freq:%d\n",
		rate, multi, p_earc->tx_dmac_freq);

	p_earc->standard_tx_dmac = freq;
	p_earc->standard_tx_freq = rate;

	/* Guard earctx_set_dmac_freq() when playback runtime is not ready. */
	if (p_earc->substreams[SNDRV_PCM_STREAM_PLAYBACK] &&
	    p_earc->substreams[SNDRV_PCM_STREAM_PLAYBACK]->runtime)
		earctx_set_dmac_freq(p_earc, freq, false);
}

int spdif_codec_to_earc_codec[][2] = {
	{AUD_CODEC_TYPE_STEREO_PCM, AUDIO_CODING_TYPE_STEREO_LPCM},
	{AUD_CODEC_TYPE_DTS_RAW_MODE, AUDIO_CODING_TYPE_DTS},
	{AUD_CODEC_TYPE_AC3, AUDIO_CODING_TYPE_AC3},
	{AUD_CODEC_TYPE_DTS, AUDIO_CODING_TYPE_DTS},
	{AUD_CODEC_TYPE_EAC3, AUDIO_CODING_TYPE_EAC3},
	{AUD_CODEC_TYPE_DTS_HD, AUDIO_CODING_TYPE_DTS_HD},
	{AUD_CODEC_TYPE_MULTI_LPCM, AUDIO_CODING_TYPE_MULTICH_2CH_LPCM},
	{AUD_CODEC_TYPE_TRUEHD, AUDIO_CODING_TYPE_MLP},
	{AUD_CODEC_TYPE_DTS_HD_MA, AUDIO_CODING_TYPE_DTS_HD_MA},
	{AUD_CODEC_TYPE_HSR_STEREO_PCM, AUDIO_CODING_TYPE_STEREO_LPCM},
	{AUD_CODEC_TYPE_AC3_LAYOUT_B, AUDIO_CODING_TYPE_AC3_LAYOUT_B},
	{AUD_CODEC_TYPE_OBA, AUDIO_CODING_TYPE_HBR_LPCM}

};

static int aml_earctx_set_audio_coding_type(enum audio_coding_types new_coding_type)
{
	struct frddr *fr;
	struct iec_cnsmr_cs cs_info = {0};
	int channels, rate;

	/*
	 * s_earc->chipinfo is guarded by IS_ERR_OR_NULL(s_earc->chipinfo)
	 * below before any use, so the reported null_field is a false positive.
	 */
	/* coverity[null_field:SUPPRESS] */
	if (!s_earc || IS_ERR_OR_NULL(s_earc->tx_cmdc_map) ||
	    IS_ERR_OR_NULL(s_earc->chipinfo) ||
	    IS_ERR_OR_NULL(s_earc->tx_dmac_map))
		return 0;

	fr = s_earc->fddr;
	/* Update dmac clk ? */
	if (s_earc->earctx_on) {
		if (!fr)
			return 0;
		channels = fr->channels;
		rate = fr->rate;
	} else {
		channels = s_earc->ss_info.channels;
		rate = s_earc->ss_info.rate;
	}

	if (!s_earc->tx_dmac_clk_on)
		return 0;

	dev_info(s_earc->dev, "tx audio coding type: 0x%02x\n", new_coding_type);

	/* Update Channel Status in runtime */
	iec_get_cnsmr_cs_info(&cs_info,
			      s_earc->tx_audio_coding_type,
			      channels,
			      rate);
	earctx_set_cs_info(s_earc->tx_dmac_map,
			   s_earc->tx_audio_coding_type,
			   &cs_info,
			   &s_earc->tx_cs_lpcm_ca);

	return 0;
}

int sharebuffer_earctx_prepare(struct snd_pcm_substream *substream,
	struct frddr *fr, enum aud_codec_types type, int lane_i2s)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	int bit_depth;
	int i;
	unsigned int chmask = 0, swap_masks = 0;
	int channels, rate;

	if (!runtime)
		return -EINVAL;
	bit_depth = snd_pcm_format_width(runtime->format);

	if (!s_earc)
		return -ENOTCONN;

	if (IS_ERR_OR_NULL(s_earc->clk_tx_dmac) || IS_ERR_OR_NULL(s_earc->clk_tx_dmac_srcpll))
		return -ENOTCONN;

	if (s_earc->tx_std_status || !s_earc->chipinfo)
		return -ENOTCONN;

	/* same source channels always 2 */
	s_earc->ss_info.channels =  2;
	s_earc->ss_info.rate = runtime->rate;
	s_earc->tx_audio_coding_type = spdif_codec_to_earc_codec[type][1];

	/* fddr may be unregistered concurrently with earc_close */
	if (s_earc->earctx_on && s_earc->fddr) {
		channels = s_earc->fddr->channels;
		rate = s_earc->fddr->rate;
	} else {
		channels = s_earc->ss_info.channels;
		rate = s_earc->ss_info.rate;
	}
	if (channels > 0 && rate > 0)
		earctx_update_clk(s_earc, channels, rate);

	for (i = 0; i < runtime->channels; i++)
		chmask |= (1 << i);
	swap_masks = (2 * lane_i2s) | (2 * lane_i2s + 1) << 4;
	earctx_dmac_init(s_earc->tx_top_map,
			 s_earc->tx_dmac_map,
			 s_earc->chipinfo,
			 chmask,
			 swap_masks,
			 s_earc->tx_mute,
			 s_earc->ss_info.channels);
	earctx_dmac_set_format(s_earc->tx_dmac_map,
			       fr->fifo_id,
			       bit_depth - 1,
			       spdifout_get_frddr_type(bit_depth));
	earctx_set_cs_mute(s_earc->tx_dmac_map, s_earc->tx_cs_mute);
	s_earc->same_src_on = 1;

	s_earc->tx_stream_state = SNDRV_PCM_STATE_PREPARED;

	return 0;
}

void aml_earctx_enable(bool enable)
{
	if (!s_earc || IS_ERR_OR_NULL(s_earc->chipinfo) ||
	    IS_ERR_OR_NULL(s_earc->tx_cmdc_map))
		return;

	if (s_earc->tx_dmac_clk_on) {
		if (enable) {
			s_earc->last_tx_audio_coding_type = s_earc->tx_audio_coding_type;
			aml_earctx_set_audio_coding_type(s_earc->tx_audio_coding_type);
		}
		/*
		 * IS_ERR_OR_NULL() above already returns when chipinfo or
		 * tx_cmdc_map is NULL or an error pointer. Coverity NULL_FIELD
		 * does not treat IS_ERR_OR_NULL() as a null check, so passing
		 * tx_cmdc_map into earctx_enable() is a false positive.
		 */
		/* coverity[null_field] */
		earctx_enable(s_earc->tx_top_map,
			s_earc->tx_cmdc_map,
			s_earc->tx_dmac_map,
			s_earc->tx_audio_coding_type,
			enable,
			s_earc->chipinfo);
		if (enable) {
			/* same source case unmute later 200ms as
			 * raw date may open later.
			 */
			if (s_earc->tx_mute_late)
				mod_delayed_work(system_wq, &s_earc->tx_mute_work,
						msecs_to_jiffies(s_earc->tx_mute_late));
			else
				mod_delayed_work(system_wq, &s_earc->tx_mute_work,
						msecs_to_jiffies(200));

			if (!s_earc->hold_bus_flag)
				schedule_work(&s_earc->tx_hold_bus_work);
			s_earc->tx_stream_state = SNDRV_PCM_STATE_RUNNING;
		} else {
			s_earc->tx_stream_state = SNDRV_PCM_STATE_DISCONNECTED;
		}
	}
}

static int earc_dai_trigger(struct snd_pcm_substream *substream, int cmd,
			       struct snd_soc_dai *cpu_dai)
{
	struct earc *p_earc = snd_soc_dai_get_drvdata(cpu_dai);

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			struct snd_pcm_runtime *runtime = substream->runtime;
			struct iec_cnsmr_cs cs_info = {0};

			dev_info(p_earc->dev, "eARC/ARC TX enable\n");

			aml_frddr_enable(p_earc->fddr, true);
			iec_get_cnsmr_cs_info(&cs_info,
				      p_earc->tx_audio_coding_type,
				      runtime->channels,
				      runtime->rate);
			earctx_set_cs_info(p_earc->tx_dmac_map,
				   p_earc->tx_audio_coding_type,
				   &cs_info,
				   &p_earc->tx_cs_lpcm_ca);
			earctx_enable(p_earc->tx_top_map,
				      p_earc->tx_cmdc_map,
				      p_earc->tx_dmac_map,
				      p_earc->tx_audio_coding_type,
				      true,
				      p_earc->chipinfo);
			if (p_earc->tx_mute_late) {
				mod_delayed_work(system_wq, &p_earc->tx_mute_work,
						msecs_to_jiffies(p_earc->tx_mute_late));
			} else {
				earctx_dmac_mute(p_earc->tx_dmac_map, p_earc->tx_mute);
			}
			if (!p_earc->hold_bus_flag)
				schedule_work(&p_earc->tx_hold_bus_work);
			p_earc->last_tx_audio_coding_type = p_earc->tx_audio_coding_type;
			p_earc->tx_stream_state = SNDRV_PCM_STATE_RUNNING;
		} else {
			dev_info(p_earc->dev, "eARC/ARC RX enable\n");

			aml_toddr_enable(p_earc->tddr, true);
			earcrx_enable(p_earc->rx_cmdc_map,
				      p_earc->rx_dmac_map,
				      true);
			p_earc->rx_cs_ready = true;
			schedule_delayed_work(&p_earc->rx_stable_work, msecs_to_jiffies(100));
			p_earc->rx_position_addr = 0;
			if (!p_earc->chipinfo->rx_pll_new)
				mod_timer(&p_earc->rx_detect_point_timer, jiffies);
		}
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			dev_info(p_earc->dev, "eARC/ARC TX disable\n");
			if (p_earc->tx_dmac_clk_on)
				earctx_enable(p_earc->tx_top_map,
					      p_earc->tx_cmdc_map,
					      p_earc->tx_dmac_map,
					      p_earc->tx_audio_coding_type,
					      false,
					      p_earc->chipinfo);
			else
				dev_info(p_earc->dev, "clk is disable\n");

			aml_frddr_enable(p_earc->fddr, false);
			p_earc->tx_stream_state = SNDRV_PCM_STATE_DISCONNECTED;
		} else {
			p_earc->rx_cs_ready = false;
			dev_info(p_earc->dev, "eARC/ARC RX disable\n");
			cancel_delayed_work(&p_earc->rx_stable_work);
			p_earc->stream_stable = false;
			earcrx_enable(p_earc->rx_cmdc_map,
				      p_earc->rx_dmac_map,
				      false);
			aml_toddr_enable(p_earc->tddr, false);
		}
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int earc_dai_hw_params(struct snd_pcm_substream *substream,
		struct snd_pcm_hw_params *params,
		struct snd_soc_dai *cpu_dai)
{
	struct earc *p_earc = snd_soc_dai_get_drvdata(cpu_dai);
	unsigned int channels = params_channels(params);
	unsigned int rate = params_rate(params);

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK)
		earctx_update_clk(p_earc, channels, rate);

	snd_soc_dai_set_sysclk(cpu_dai, substream->stream, rate, SND_SOC_CLOCK_OUT);

	return 0;
}

static int earc_dai_set_sysclk(struct snd_soc_dai *cpu_dai,
				int clk_id, unsigned int freq, int dir)
{
	struct earc *p_earc = snd_soc_dai_get_drvdata(cpu_dai);

	if (clk_id == 1) {
		/* RX */
		clk_set_rate(p_earc->clk_rx_dmac, 500000000);

		dev_info(p_earc->dev,
			"earc rx cmdc clk:%lu rx dmac clk:%lu\n",
			clk_get_rate(p_earc->clk_rx_cmdc),
			clk_get_rate(p_earc->clk_rx_dmac));
	}

	return 0;
}

static int earc_dai_startup(struct snd_pcm_substream *substream,
	struct snd_soc_dai *cpu_dai)
{
	struct earc *p_earc = snd_soc_dai_get_drvdata(cpu_dai);
	int ret;

	if (substream->stream == SNDRV_PCM_STREAM_CAPTURE) {
		unsigned long flags;

		if (IS_ERR_OR_NULL(p_earc->clk_rx_dmac) ||
		    IS_ERR_OR_NULL(p_earc->clk_rx_dmac_srcpll))
			return -ENOTCONN;
		/* rx dmac clk */
		ret = clk_prepare_enable(p_earc->clk_rx_dmac);
		if (ret) {
			dev_err(p_earc->dev, "Can't enable earc clk_rx_dmac: %d\n", ret);
			goto err;
		}
		spin_lock_irqsave(&p_earc->rx_lock, flags);
		p_earc->rx_dmac_clk_on = true;
		spin_unlock_irqrestore(&p_earc->rx_lock, flags);

		ret = clk_prepare_enable(p_earc->clk_rx_dmac_srcpll);
		if (ret) {
			dev_err(p_earc->dev, "Can't enable earc clk_rx_dmac_srcpll: %d\n", ret);
			goto err;
		}
		if (!p_earc->chipinfo->rx_pll_new)
			earcrx_pll_refresh(p_earc->rx_top_map, RST_BY_SELF, true,
			p_earc->chipinfo->rx_pll_new);

		timer_setup(&p_earc->rx_parity_timer, rx_parity_timer_func, 0);
	}

	p_earc->substreams[substream->stream] = substream;

	return 0;

err:
	dev_err(p_earc->dev, "failed enable clock\n");

	return -EINVAL;
}

static void earc_dai_shutdown(struct snd_pcm_substream *substream,
	struct snd_soc_dai *cpu_dai)
{
	struct earc *p_earc = snd_soc_dai_get_drvdata(cpu_dai);
	char *clk_name = (char *)__clk_get_name(p_earc->clk_tx_dmac_srcpll);

	if (((aml_return_chip_id() == CLK_NOTIFY_CHIP_ID) ||
		(aml_return_chip_id() == CLK_NOTIFY_CHIP_ID_T3X)) &&
		(p_earc->standard_tx_freq % 11025 == 0)) {
		if (!strcmp(__clk_get_name(clk_get_parent(p_earc->clk_tx_dmac)),
				__clk_get_name(p_earc->clk_tx_dmac_srcpll))) {
			if (!strcmp(clk_name, "hifi_pll")) {
				clk_set_rate(p_earc->clk_tx_dmac_srcpll, MPLL_HBR_FIXED_FREQ);
				dev_info(p_earc->dev, "restore to MPLL_HBR_FIXED_FREQ\n");
			}
		}
	}

	if (substream->stream == SNDRV_PCM_STREAM_CAPTURE) {
		if (!IS_ERR_OR_NULL(p_earc->clk_rx_dmac)) {
			unsigned long flags;
			rx_parity_stop_timer(p_earc);
			spin_lock_irqsave(&p_earc->rx_lock, flags);
			p_earc->rx_dmac_clk_on = false;
			spin_unlock_irqrestore(&p_earc->rx_lock, flags);
			clk_disable_unprepare(p_earc->clk_rx_dmac);
		}
		/*
		 * The dereference at the next line is already protected by the
		 * IS_ERR_OR_NULL(p_earc->clk_rx_dmac_srcpll) check above, so the
		 * reported pointer can never be NULL here. Coverity false positive.
		 */
		if (!IS_ERR_OR_NULL(p_earc->clk_rx_dmac_srcpll))
			clk_disable_unprepare(p_earc->clk_rx_dmac_srcpll);
	}

	p_earc->substreams[substream->stream] = NULL;
}

static struct snd_soc_dai_ops earc_dai_ops = {
	.prepare    = earc_dai_prepare,
	.trigger    = earc_dai_trigger,
	.hw_params  = earc_dai_hw_params,
	.set_sysclk = earc_dai_set_sysclk,
	.startup	= earc_dai_startup,
	.shutdown	= earc_dai_shutdown,
};

static struct snd_soc_pcm_stream pcm_stream = {
	.channels_min = 1,
	.channels_max = 32,
	.rates        = EARC_RATES,
	.formats      = EARC_FORMATS,
};

static struct snd_soc_dai_driver earc_dai[] = {
	{
		.name     = "EARC/ARC",
		.id       = 0,
		.ops    = &earc_dai_ops,
	},
};

static const char *const attended_type[] = {
	"DISCONNECT",
	"IDLE2",
	"eARC",
	"ARC",
	"5V_CNCT"
};

static int ss_prepare(struct snd_pcm_substream *substream,
			void *pfrddr,
			int samesource_sel,
			int lane_i2s,
			enum aud_codec_types type,
			int share_lvl,
			int separated)
{
	if (s_earc->earctx_on) {
		dev_dbg(s_earc->dev, "%s earctx priority\n", __func__);
		return 0;
	}
	dev_dbg(s_earc->dev, "%s() %d, lvl %d\n", __func__, __LINE__, share_lvl);

	sharebuffer_prepare(substream,
		pfrddr,
		samesource_sel,
		lane_i2s,
		type,
		share_lvl,
		separated);

	return 0;
}

static int ss_trigger(int cmd, int samesource_sel, bool reenable)
{
	if (s_earc->earctx_on) {
		dev_dbg(s_earc->dev, "%s earctx priority\n", __func__);
		return 0;
	}
	dev_dbg(s_earc->dev, "%s() ss %d\n", __func__, samesource_sel);
	sharebuffer_trigger(cmd, samesource_sel, reenable);

	return 0;
}

static int ss_free(struct snd_pcm_substream *substream,
	void *pfrddr, int samesource_sel, int share_lvl)
{
	if (s_earc->earctx_on) {
		dev_dbg(s_earc->dev, "%s earctx priority\n", __func__);
		return 0;
	}
	dev_info(s_earc->dev, "%s() samesrc %d, lvl %d\n",
		__func__, samesource_sel, share_lvl);
	s_earc->same_src_on = 0;
	if (aml_check_sharebuffer_valid(pfrddr, samesource_sel)) {
		unsigned long flags;

		/* first mute arc when release same source */
		spin_lock_irqsave(&s_earc->tx_lock, flags);
		if (s_earc->tx_dmac_clk_on)
			earctx_dmac_mute(s_earc->tx_dmac_map, true);
		spin_unlock_irqrestore(&s_earc->tx_lock, flags);
		sharebuffer_free(substream, pfrddr, samesource_sel, share_lvl);
	}
	return 0;
}

struct samesrc_ops earctx_ss_ops = {
	.prepare = ss_prepare,
	.trigger = ss_trigger,
	.hw_free = ss_free,
};

const struct soc_enum attended_type_enum =
	SOC_ENUM_SINGLE(SND_SOC_NOPM, 0, ARRAY_SIZE(attended_type),
			attended_type);

static int earcrx_get_attend_type(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum attend_type type;

	if (!component || !component->dev)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;
	type = earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map);
	ucontrol->value.integer.value[0] = type;

	return 0;
}

static int earcrx_set_attend_type(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum cmdc_st state;

	if (!component)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;
	state = earcrx_cmdc_get_state(p_earc->rx_cmdc_map);

	if (state != CMDC_ST_IDLE2)
		return 0;

	/* only support set cmdc from idle to ARC */

	return 0;
}

static int earcrx_arc_get_stable(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map)) {
		ucontrol->value.integer.value[0] = false;
		return 0;
	}

	ucontrol->value.integer.value[0] = !p_earc->rx_parity_err;

	return 0;
}

static int earcrx_arc_get_enable(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum attend_type type;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;

	type = earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map);
	ucontrol->value.integer.value[0] = (bool)(type == ATNDTYP_ARC);

	return 0;
}

static int earcrx_arc_set_enable(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;

	earcrx_cmdc_arc_connect(p_earc->rx_cmdc_map,
		(bool)ucontrol->value.integer.value[0]);

	return 0;
}

static int earctx_get_attend_type(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum attend_type type = ATNDTYP_DISCNCT;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	if (p_earc->tx_ui_flag)
		type = p_earc->earctx_connected_device_type;
	else
		type = ATNDTYP_DISCNCT;

	ucontrol->value.integer.value[0] = type;

	return 0;
}

static int earctx_set_attend_type(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum attend_type cec_attend_type;

	if (!component || !component->dev)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	cec_attend_type = ucontrol->value.integer.value[0];

	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	/* only support set cmdc from idle to ARC */
	if (cec_attend_type != ATNDTYP_ARC) {
		dev_info(p_earc->dev, "cec_attend_type err %d\n", cec_attend_type);
		return 0;
	}

	p_earc->earctx_connected_device_type = cec_attend_type;
	dev_info(p_earc->dev, "cec_attend_type  %d\n", cec_attend_type);

	return 0;
}

static int earcrx_get_latency(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum cmdc_st state;
	u8  val = 0;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;

	state = earcrx_cmdc_get_state(p_earc->rx_cmdc_map);
	if (state != CMDC_ST_EARC)
		return 0;

	earcrx_cmdc_get_latency(p_earc->rx_cmdc_map, &val);

	ucontrol->value.integer.value[0] = val;

	return 0;
}

static int earcrx_set_latency(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	u8 latency = ucontrol->value.integer.value[0];
	enum cmdc_st state;

	if (!component)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;

	p_earc->rx_latency = latency;

	state = earcrx_cmdc_get_state(p_earc->rx_cmdc_map);
	if (state != CMDC_ST_EARC)
		return 0;

	earcrx_cmdc_set_latency(p_earc->rx_cmdc_map, &latency);

	return 0;
}

static int earcrx_get_cds(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct soc_bytes_ext *bytes_ext;
	struct earc *p_earc;
	u8 *value = (u8 *)ucontrol->value.bytes.data;
	int i;

	if (!component || !component->dev)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	bytes_ext = (struct soc_bytes_ext *)kcontrol->private_value;

	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_top_map))
		return 0;

	for (i = 0; i < bytes_ext->max; i++)
		*value++ = p_earc->rx_cds_data[i];

	return 0;
}

static int earcrx_set_cds(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum cmdc_st state;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;

	memcpy(p_earc->rx_cds_data, ucontrol->value.bytes.data, CDS_MAX_BYTES);

	state = earcrx_cmdc_get_state(p_earc->rx_cmdc_map);
	if (state == CMDC_ST_EARC)
		earcrx_cmdc_set_cds(p_earc->rx_cmdc_map, p_earc->rx_cds_data);

	return 0;
}

static int earcrx_get_mute(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	unsigned long flags;
	int mute = 0;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_dmac_map))
		return 0;

	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on &&
	    earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map) == ATNDTYP_EARC)
		mute = earcrx_get_cs_mute(p_earc->rx_dmac_map);
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	ucontrol->value.integer.value[0] = mute;

	return 0;
}

static int earcrx_get_audio_coding_type(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum audio_coding_types coding_type = AUDIO_CODING_TYPE_UNDEFINED;
	enum attend_type type;
	unsigned long flags;
	int cs = 0;
	bool soft_ecc_pcpd_check = false;

	if (!component)
		return 0;

	/*
	 * component is checked for NULL at line 2378 ("if (!component)
	 * return 0;") before being dereferenced here, so the reported
	 * null_field on kcontrol->private_data is a false positive.
	 */
	/* coverity[null_field:SUPPRESS] */
	p_earc = dev_get_drvdata(component->dev);

	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
		return 0;

	if (!p_earc->rx_dmac_clk_on)
		return 0;

	if (!p_earc->chipinfo)
		return 0;

	type = earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map);
	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->stream_stable) {
		/*
		 * p_earc->chipinfo has already been checked for NULL at line
		 * 2280 ("if (!p_earc->chipinfo) return 0;") before this use.
		 */
		/* coverity[null_field:SUPPRESS] */
		if (!p_earc->chipinfo->rx_pcpd_hw_ecc_check && type == ATNDTYP_EARC)
			/* only eARC use soft ecc check before chip A9*/
			soft_ecc_pcpd_check = true;

		/* eARC mode && cs is 0, set undefine */
		if (type == ATNDTYP_EARC)
			cs = earcrx_get_cs_iec958(p_earc->rx_dmac_map, 0);

		if (type == ATNDTYP_ARC || cs)
			coding_type = earcrx_get_cs_fmt(p_earc->rx_dmac_map,
						soft_ecc_pcpd_check);
		else
			coding_type = AUDIO_CODING_TYPE_UNDEFINED;

	} else {
		coding_type = AUDIO_CODING_TYPE_UNDEFINED;
	}

	if (p_earc->bch_err) {
		if (coding_type == AUDIO_CODING_TYPE_PAUSE)
			coding_type = AUDIO_CODING_TYPE_AC3;
		else if (coding_type == AUDIO_CODING_TYPE_PAUSE_LAYOUT_B)
			coding_type = AUDIO_CODING_TYPE_AC3_LAYOUT_B;
	}

	if (coding_type == AUDIO_CODING_TYPE_UNDEFINED)
		earcrx_spdifin_mute(p_earc->rx_dmac_map, true);
	else if (p_earc->rx_audio_coding_type == AUDIO_CODING_TYPE_UNDEFINED &&
	    coding_type != AUDIO_CODING_TYPE_UNDEFINED)
		earcrx_spdifin_mute(p_earc->rx_dmac_map, false);
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	p_earc->rx_audio_coding_type = coding_type;
	ucontrol->value.integer.value[0] = coding_type;

	return 0;
}

static int earcrx_get_freq(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	/* Coverity 1328463: kcontrol->private_data (component) may be NULL, check before use */
	struct earc *p_earc;
	enum audio_coding_types coding_type = 0;
	enum attend_type type;
	int freq = 0;
	unsigned long flags;
	bool soft_ecc_pcpd_check = false;

	if (IS_ERR_OR_NULL(component) || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map) ||
	    IS_ERR_OR_NULL(p_earc->rx_dmac_map))
		return 0;
	if (!p_earc->rx_cs_ready || !p_earc->chipinfo)
		return 0;

	type = earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map);
	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on) {
		if (!p_earc->chipinfo->rx_pcpd_hw_ecc_check && type == ATNDTYP_EARC)
			/* only eARC use soft ecc check before chip A9*/
			soft_ecc_pcpd_check = true;

		coding_type = earcrx_get_cs_fmt(p_earc->rx_dmac_map, soft_ecc_pcpd_check);
		freq = earcrx_get_cs_freq(p_earc->rx_dmac_map, coding_type);
	}
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	ucontrol->value.integer.value[0] = freq;

	return 0;
}

static int earcrx_get_freq_by_pll(struct snd_kcontrol *kcontrol,
			struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int val = 0x7;
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map) ||
	    IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	/* Coverity 1328461: kcontrol->private_data may be NULL,
	 * guard component before dereferencing component->dev
	 */

	/* Coverity 1391222: tx_cmdc_map may be NULL, guard it like rx_cmdc_map */

	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on)
		val = earcrx_get_sample_rate(p_earc->rx_dmac_map);
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	if (val == 0x7)
		val = 0;
	else
		val += 1;

	ucontrol->value.integer.value[0] = val;

	return 0;
}

static int earcrx_get_word_length(struct snd_kcontrol *kcontrol,
			   struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);

	/*
	 * snd_kcontrol_chip() may return NULL when the control has no
	 * registered component, so guard the dereference of component->dev.
	 */
	struct earc *p_earc;
	unsigned long flags;
	int wlen = 0;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_dmac_map))
		return 0;

	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on)
		wlen = earcrx_get_cs_word_length(p_earc->rx_dmac_map);
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	ucontrol->value.integer.value[0] = wlen;

	return 0;
}

static int earctx_get_latency(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum cmdc_st state;
	u8 val = 0;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	/* coverity[null_field:SUPPRESS] */
	state = earctx_cmdc_get_state(p_earc->tx_cmdc_map);
	if (state != CMDC_ST_EARC)
		return 0;

	/* coverity[null_field:SUPPRESS] */
	earctx_cmdc_get_latency(p_earc->tx_cmdc_map, &val);

	ucontrol->value.integer.value[0] = val;

	return 0;
}

static int earctx_set_latency(struct snd_kcontrol *kcontrol,
			      struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	u8 latency = ucontrol->value.integer.value[0];
	enum cmdc_st state;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	/* coverity[null_field:SUPPRESS] */
	state = earctx_cmdc_get_state(p_earc->tx_cmdc_map);
	if (state != CMDC_ST_EARC)
		return 0;

	/* coverity[null_field:SUPPRESS] */
	earctx_cmdc_set_latency(p_earc->tx_cmdc_map, &latency);

	return 0;
}

static int earctx_get_cds(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	struct soc_bytes_ext *bytes_ext =
		(struct soc_bytes_ext *)kcontrol->private_value;
	u8 *value = (u8 *)ucontrol->value.bytes.data;
	enum cmdc_st state;
	u8 data[256];
	int i;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	state = earctx_cmdc_get_state(p_earc->tx_cmdc_map);
	if (state != CMDC_ST_EARC)
		return 0;

	earctx_cmdc_get_cds(p_earc->tx_cmdc_map, data);

	for (i = 0; i < bytes_ext->max; i++)
		*value++ = data[i];

	return 0;
}

static int earctx_get_audio_coding_type(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_top_map))
		return 0;

	ucontrol->value.integer.value[0] = p_earc->tx_audio_coding_type;

	return 0;
}

static int earctx_set_audio_coding_type(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	enum audio_coding_types new_coding_type = ucontrol->value.integer.value[0];

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || !p_earc->chipinfo ||
	    IS_ERR_OR_NULL(p_earc->tx_cmdc_map) ||
	    new_coding_type == p_earc->ui_tx_audio_coding_type)
		return 0;

	p_earc->ui_tx_audio_coding_type = new_coding_type;
	p_earc->tx_audio_coding_type = new_coding_type;
	return 0;
}

static int earctx_get_mute(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_top_map))
		return 0;

	ucontrol->value.integer.value[0] = p_earc->tx_cs_mute;

	return 0;
}

/*
 * eARC TX asserts the Channel Status Mute bit
 * to eARC RX before format change
 */
static int earctx_set_mute(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	bool mute = ucontrol->value.integer.value[0];
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_dmac_map))
		return 0;

	p_earc->tx_cs_mute = mute;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on)
		earctx_set_cs_mute(p_earc->tx_dmac_map, mute);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

	return 0;
}

static int earctx_get_d2a_enable(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	ucontrol->value.integer.value[0] = p_earc->tx_d2a_enable;

	return 0;
}

/*
 * eARC TX D2A Mute bit for case 11.1.17-5
 */
static int earctx_set_d2a_enable(struct snd_kcontrol *kcontrol,
		    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	bool enable = ucontrol->value.integer.value[0];
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	p_earc->tx_d2a_enable = enable;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_cmdc_map)
		earctx_enable_d2a(p_earc->tx_top_map, p_earc->tx_d2a_enable);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

	return 0;
}

static void earctx_set_earc_mode(struct earc *p_earc, bool earc_mode, bool tinymix)
{
	if (!p_earc->earctx_5v) {
		dev_info(p_earc->dev, "cable is disconnect, no need set\n");
		return;
	}

	/* make sure unmute dmac after reset hpd */
	mod_delayed_work(system_wq, &s_earc->tx_mute_work, msecs_to_jiffies(3000));

	/* eARC<->ARC mode, unmute later 600ms for fix pop */
	if (tinymix)
		p_earc->tx_mute_late = 600;
	earctx_discovery(p_earc);
}

static void hdmitx_5v_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, hdmitx_5v_work.work);

	gpiod_set_value(p_earc->hdmitx_5v_desc, 1);
}

static void earc_resume(void)
{
	struct earc *p_earc = s_earc;

	if (!p_earc)
		return;

	earc_clock_enable();

	if (!p_earc->chipinfo)
		return;

	if (!p_earc->hdmitx_5v_desc)
		return;

	if (p_earc->chipinfo->rx_enable) {
		/* keep 5v low for 300ms */
		gpiod_set_value(p_earc->hdmitx_5v_desc, 0);
		schedule_delayed_work(&p_earc->hdmitx_5v_work, msecs_to_jiffies(300));
	}
	if (!p_earc->chipinfo->tx_enable)
		return;

	dev_info(p_earc->dev, "%s arc_version %d, earc mode is %d\n",
		__func__, p_earc->chipinfo->arc_version, p_earc->tx_earc_mode);
	/* open bandgap, bit [1] = 0 */
	if (p_earc->chipinfo->arc_version == TM2_ARC)
		aml_hiubus_update_bits(HHI_HDMIRX_PHY_MISC2, 0x1 << 1, 0);
	else if (p_earc->chipinfo->arc_version == T7_ARC)
		hdmirx_arc_update_reg(HDMIRX_PHY_MISC2, 0x1 << 1, 0);

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
	schedule_delayed_work(&p_earc->tx_resume_work, 0);
#endif

	p_earc->resumed = true;
}

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
static void tx_resume_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, tx_resume_work.work);

	/* earc port, need reset for earc discovery when earc mode is on */
	if (!IS_ERR_OR_NULL(p_earc->tx_cmdc_map) && p_earc->tx_earc_mode && p_earc->tx_ui_flag) {
		if (p_earc->earctx_5v) {
			/* keep plugin with earctx_init to avoid power down for register lost */
			earctx_init(p_earc->earctx_port, true);
			earctx_set_earc_mode(p_earc, p_earc->tx_earc_mode, false);
		} else {
			/* cable is plugout, but 5v is on, that means
			 * the hdmirx callback is mistaked, so we neeed
			 * reset hpd, and then init earctx for earc disconnery.
			 */
			if (p_earc->earctx_port >= 0 &&
				(rx_get_hdmi5v_sts() & (0x1 << p_earc->earctx_port))) {
				dev_info(p_earc->dev, "earctx_port %d resume wait hpd to high\n",
								p_earc->earctx_port);
				earctx_setup(p_earc);
				earctx_discovery(p_earc);
			}
		}
	}
}
#endif

static int earctx_earc_mode_put(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int earc_mode = ucontrol->value.integer.value[0];

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		return 0;

	dev_info(p_earc->dev, "mode %d\n", earc_mode);
	p_earc->hold_bus_flag = false;
	p_earc->tx_mute_late = 0;
	p_earc->tx_earc_mode = earc_mode;
	/* for tx_ui_flag off, just save the setting if ui set mode */
	if (!p_earc->tx_ui_flag) {
		dev_info(p_earc->dev, "ui disable earc/arc, just save mode %d\n", earc_mode);
		return 0;
	}
	earctx_set_earc_mode(p_earc, earc_mode, true);

	return 0;
}

static int earctx_earc_mode_get(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	ucontrol->value.integer.value[0] = p_earc->tx_earc_mode;

	return 0;
}

static int earcrx_get_iec958(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	unsigned long flags;
	int cs = 0, i;

	if (!component)
		return 0;

	p_earc = dev_get_drvdata(component->dev);

	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_dmac_map))
		return 0;

	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on) {
		for (i = 0; i < 6; i++) {
			cs = earcrx_get_cs_iec958(p_earc->rx_dmac_map, i);

			ucontrol->value.iec958.status[i * 4] = (cs >> 0) & 0xff;
			ucontrol->value.iec958.status[i * 4 + 1] = (cs >> 8) & 0xff;
			ucontrol->value.iec958.status[i * 4 + 2] = (cs >> 16) & 0xff;
			ucontrol->value.iec958.status[i * 4 + 3] = (cs >> 24) & 0xff;
		}
	}
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	dev_info(p_earc->dev,
		"x get[AES0=%#x AES1=%#x AES2=%#x AES3=%#x]\n",
		ucontrol->value.iec958.status[0],
		ucontrol->value.iec958.status[1],
		ucontrol->value.iec958.status[2],
		ucontrol->value.iec958.status[3]
	);

	return 0;
}

static int earctx_get_iec958(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int cs;
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_dmac_map))
		return 0;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on) {
		cs = earctx_get_cs_iec958(p_earc->tx_dmac_map);

		ucontrol->value.iec958.status[0] = (cs >> 0) & 0xff;
		ucontrol->value.iec958.status[1] = (cs >> 8) & 0xff;
		ucontrol->value.iec958.status[2] = (cs >> 16) & 0xff;
		ucontrol->value.iec958.status[3] = (cs >> 24) & 0xff;

		dev_info(p_earc->dev,
			"x get[AES0=%#x AES1=%#x AES2=%#x AES3=%#x]\n",
			ucontrol->value.iec958.status[0],
			ucontrol->value.iec958.status[1],
			ucontrol->value.iec958.status[2],
			ucontrol->value.iec958.status[3]
		);
	}
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
	return 0;
}

static int earctx_set_iec958(struct snd_kcontrol *kcontrol,
			     struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int cs = 0;
	unsigned long flags;

	if (!component || !component->dev)
		return 0;

	p_earc = dev_get_drvdata(component->dev);

	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_dmac_map))
		return 0;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on) {
		cs |= ucontrol->value.iec958.status[0];
		cs |= ucontrol->value.iec958.status[1] << 8;
		cs |= ucontrol->value.iec958.status[2] << 16;
		cs |= ucontrol->value.iec958.status[3] << 24;

		earctx_set_cs_iec958(p_earc->tx_dmac_map, cs);

		dev_info(p_earc->dev,
			"x put [AES0=%#x AES1=%#x AES2=%#x AES3=%#x]\n",
			ucontrol->value.iec958.status[0],
			ucontrol->value.iec958.status[1],
			ucontrol->value.iec958.status[2],
			ucontrol->value.iec958.status[3]
			);
	}
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
	return 0;
}

static const struct snd_pcm_chmap_elem snd_pcm_chmaps[] = {
	{ .channels = 2,
	  .map = { SNDRV_CHMAP_FL, SNDRV_CHMAP_FR }
	},
	{ .channels = 3,
	  .map = { SNDRV_CHMAP_FL, SNDRV_CHMAP_FR,
		   SNDRV_CHMAP_LFE }
	},
	{ .channels = 6,
	  .map = { SNDRV_CHMAP_FL, SNDRV_CHMAP_FR,
		   SNDRV_CHMAP_RL, SNDRV_CHMAP_RR,
		   SNDRV_CHMAP_FC, SNDRV_CHMAP_LFE }
	},
	{ .channels = 8,
	  .map = { SNDRV_CHMAP_FL, SNDRV_CHMAP_FR,
		   SNDRV_CHMAP_RL, SNDRV_CHMAP_RR,
		   SNDRV_CHMAP_FC, SNDRV_CHMAP_LFE,
		   SNDRV_CHMAP_RLC, SNDRV_CHMAP_RRC }
	}
};

static bool support_chmap(enum audio_coding_types coding_type)
{
	if (coding_type == AUDIO_CODING_TYPE_STEREO_LPCM ||
	    coding_type == AUDIO_CODING_TYPE_MULTICH_2CH_LPCM ||
	    coding_type == AUDIO_CODING_TYPE_MULTICH_8CH_LPCM)
		return true;

	return false;
}

static int earcrx_get_ca(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	/*
	 * snd_kcontrol_chip() returns kcontrol->private_data, which is
	 * checked for NULL immediately below before any dereference,
	 * so the reported null_field is a false positive.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);

	struct earc *p_earc;
	enum audio_coding_types coding_type;
	unsigned long flags;
	bool soft_ecc_pcpd_check = false;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc || IS_ERR_OR_NULL(p_earc->rx_cmdc_map) || !p_earc->chipinfo) {
		ucontrol->value.integer.value[0] = 0xff;
		return 0;
	}
	if (!p_earc->rx_dmac_clk_on) {
		ucontrol->value.integer.value[0] = 0xff;
		return 0;
	}

	spin_lock_irqsave(&p_earc->rx_lock, flags);
	if (p_earc->rx_dmac_clk_on) {
		if (!p_earc->chipinfo->rx_pcpd_hw_ecc_check &&
			earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map) == ATNDTYP_EARC)
			/* only eARC use soft ecc check before chip A9 */
			soft_ecc_pcpd_check = true;
		coding_type = earcrx_get_cs_fmt(p_earc->rx_dmac_map,
					soft_ecc_pcpd_check);
		ucontrol->value.integer.value[0] =
			earcrx_get_cs_ca(p_earc->rx_dmac_map);
	} else {
		ucontrol->value.integer.value[0] = 0xff;
	}
	spin_unlock_irqrestore(&p_earc->rx_lock, flags);

	return 0;
}

static int earctx_get_ca(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component)
		return 0;

	p_earc = dev_get_drvdata(component->dev);

	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_top_map)) {
		ucontrol->value.integer.value[0] = 0xff;
		return 0;
	}

	if (support_chmap(p_earc->tx_audio_coding_type))
		ucontrol->value.integer.value[0] = p_earc->tx_cs_lpcm_ca;
	else
		ucontrol->value.integer.value[0] = 0xff;

	return 0;
}

static int earctx_set_ca(struct snd_kcontrol *kcontrol,
			    struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);

	struct earc *p_earc;
	int ca;
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	ca = ucontrol->value.integer.value[0];
	if (!p_earc || IS_ERR_OR_NULL(p_earc->tx_top_map))
		return 0;

	if (ca >= 0x32)
		return -EINVAL;

	p_earc->tx_cs_lpcm_ca = ca;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on) {
		if (!support_chmap(p_earc->tx_audio_coding_type))
			ca = 0;

		/* runtime, update to channel status */
		earctx_set_cs_ca(p_earc->tx_dmac_map, ca);
	}
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
	return 0;
}

static int earctx_clk_get(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	if (!IS_ERR_OR_NULL(p_earc->clk_tx_dmac)) {
		ucontrol->value.enumerated.item[0] =
				clk_get_rate(p_earc->clk_tx_dmac);
		p_earc->tx_dmac_freq = ucontrol->value.enumerated.item[0];
	}
	return 0;
}

static int earctx_clk_put(struct snd_kcontrol *kcontrol,
					struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int freq;
	int value = ucontrol->value.enumerated.item[0];

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;
	freq = p_earc->tx_dmac_freq;

	if (value > 2000000 || value < 0) {
		pr_err("Fine earctx dmac setting range(0~2000000), %d\n",
				value);
		return 0;
	}
	value = value - 1000000;
	freq += value;

	earctx_set_dmac_freq(p_earc, freq, true);
	return 0;
}

static int arc_get_ui_flag(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	ucontrol->value.integer.value[0] = p_earc->tx_ui_flag;

	return 0;
}

static int arc_set_ui_flag(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int new_flag = ucontrol->value.integer.value[0];

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	if (p_earc->tx_ui_flag == new_flag)
		return 0;

	p_earc->tx_ui_flag = new_flag;
#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
	if (p_earc->earctx_5v) {
		dev_info(p_earc->dev, "earctx_port %d set_ui wait hpd to high\n",
				p_earc->earctx_port);
		earctx_setup(p_earc);
		earctx_discovery(p_earc);
	}
#endif

	return 0;
}

static int arcrx_get_ui_flag(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	ucontrol->value.integer.value[0] = p_earc->rx_ui_flag;

	return 0;
}

static int arcrx_set_ui_flag(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	if (p_earc->rx_ui_flag == ucontrol->value.integer.value[0])
		return 0;
	p_earc->rx_ui_flag = ucontrol->value.integer.value[0];
	if (p_earc->earcrx_5v) {
		if (p_earc->rx_ui_flag) {
			/* keep 5v low for 300ms */
			gpiod_set_value(p_earc->hdmitx_5v_desc, 0);
			schedule_delayed_work(&p_earc->hdmitx_5v_work, msecs_to_jiffies(300));
		}
		earcrx_init(p_earc->rx_ui_flag);
		if (!p_earc->rx_ui_flag)
			earcrx_update_attend_event(p_earc, false, false);
	}

	return 0;
}

static int arc_spdifout_mute_get(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on)
		ucontrol->value.integer.value[0] = earctx_get_dmac_mute(p_earc->tx_dmac_map);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);

	return 0;
}

static void gain_disable_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, gain_disable_work.work);
	unsigned long flags;

	dev_info(p_earc->dev, "%s\n", __func__);
	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on)
		aml_earc_auto_gain_enable(p_earc->tx_dmac_map, 0xff);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
}

static int arc_spdifout_mute_put(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	unsigned long flags;

	if (!component || !component->dev)
		return 0;
	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	dev_info(p_earc->dev, "%s mute %ld\n", __func__, ucontrol->value.integer.value[0]);
	/* mute by set gain 0 as mute maybe have pop sound for some AVR */
	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on) {
		aml_earc_auto_gain_enable(p_earc->tx_dmac_map,
			!ucontrol->value.integer.value[0]);
	}
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
	schedule_delayed_work(&p_earc->gain_disable_work, msecs_to_jiffies(2000));

	return 0;
}

static int arc_spdifout_reg_mute_get(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;

	if (!component || !component->dev)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	if (!p_earc)
		return 0;

	ucontrol->value.integer.value[0] = p_earc->tx_mute;

	return 0;
}

static void tx_mute_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, tx_mute_work.work);
	unsigned long flags;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on && p_earc->tx_stream_state == SNDRV_PCM_STATE_RUNNING)
		earctx_dmac_mute(p_earc->tx_dmac_map, p_earc->tx_mute);
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
	p_earc->tx_mute_late = 0;
}

static void cs_mute_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, cs_mute_work.work);
	unsigned long flags;

	if (p_earc->shutdown)
		return;

	spin_lock_irqsave(&p_earc->tx_lock, flags);
	if (p_earc->tx_dmac_clk_on && p_earc->tx_stream_state == SNDRV_PCM_STATE_RUNNING) {
		earctx_set_cs_mute(p_earc->tx_dmac_map, true);
		earctx_dmac_mute(p_earc->tx_dmac_map, false);
		earctx_set_cs_mute(p_earc->tx_dmac_map, false);
	}
	/* only use tx_mute to keep user setting, and mute iec and dmac to avoid pop happen*/
	if (p_earc->tx_dmac_clk_on && p_earc->tx_mute) {
		earctx_set_cs_mute(p_earc->tx_dmac_map, true);
		earctx_dmac_mute(p_earc->tx_dmac_map, true);
	}
	spin_unlock_irqrestore(&p_earc->tx_lock, flags);
}

static int arc_spdifout_reg_mute_put(struct snd_kcontrol *kcontrol,
	struct snd_ctl_elem_value *ucontrol)
{
	struct snd_soc_component *component = snd_kcontrol_chip(kcontrol);
	struct earc *p_earc;
	int mute;
	unsigned long flags;

	if (!component)
		return 0;

	p_earc = dev_get_drvdata(component->dev);
	mute = ucontrol->value.integer.value[0];
	if (!p_earc)
		return 0;
	p_earc->tx_mute = mute;

	if (mute || p_earc->tx_audio_coding_type != AUDIO_CODING_TYPE_DTS) {
		spin_lock_irqsave(&p_earc->tx_lock, flags);
		/* set unmute when stream is running */
		if (p_earc->tx_dmac_clk_on && p_earc->tx_stream_state == SNDRV_PCM_STATE_RUNNING)
			earctx_dmac_mute(p_earc->tx_dmac_map, mute);
		spin_unlock_irqrestore(&p_earc->tx_lock, flags);
	} else {
		/* for avrs which don't support dts format, so can't send dts data.
		 * when spdif dual output dts when audio output devices is speaker,
		 * audio output devices switch  from speaker to arc, if the data
		 * format is still dts, then unmute it later and audio hal will
		 * change the output data format later.
		 */
		schedule_delayed_work(&p_earc->tx_mute_work, msecs_to_jiffies(30));
	}

	return 0;
}

static const struct snd_kcontrol_new earc_tx_controls[] = {
	SOC_ENUM_EXT("eARC_TX attended type",
		     attended_type_enum,
		     earctx_get_attend_type,
		     earctx_set_attend_type),

	SND_SOC_BYTES_EXT("eARC_TX Latency",
			  1,
			  earctx_get_latency,
			  earctx_set_latency),

	SND_SOC_BYTES_EXT("eARC_TX CDS",
			  CDS_MAX_BYTES,
			  earctx_get_cds,
			  NULL),

	SOC_ENUM_EXT("eARC_TX Audio Coding Type",
		     audio_coding_type_enum,
		     earctx_get_audio_coding_type,
		     earctx_set_audio_coding_type),

	SND_SOC_BYTES_EXT("eARC_TX Channel Allocation",
			  1,
			  earctx_get_ca,
			  earctx_set_ca),

	SOC_SINGLE_BOOL_EXT("eARC_TX CS Mute",
			    0,
			    earctx_get_mute,
			    earctx_set_mute),

	SOC_SINGLE_BOOL_EXT("eARC_TX eARC Mode",
			    0,
			    earctx_earc_mode_get,
			    earctx_earc_mode_put),

	SOC_SINGLE_EXT("eARC_TX CLK Fine Setting",
		       0, 0, 2000000, 0,
		       earctx_clk_get, earctx_clk_put),

	SOC_SINGLE_BOOL_EXT("ARC eARC TX enable",
			    0,
			    arc_get_ui_flag,
			    arc_set_ui_flag),

	SOC_SINGLE_BOOL_EXT("ARC eARC Spdifout Mute",
			    0,
			    arc_spdifout_mute_get,
			    arc_spdifout_mute_put),

	SOC_SINGLE_BOOL_EXT("ARC eARC Spdifout Reg Mute",
			    0,
			    arc_spdifout_reg_mute_get,
			    arc_spdifout_reg_mute_put),

	SND_IEC958(SNDRV_CTL_NAME_IEC958("", PLAYBACK, DEFAULT),
		   earctx_get_iec958,
		   earctx_set_iec958),

	SOC_SINGLE_BOOL_EXT("eARC_TX D2A Enable",
			    0,
			    earctx_get_d2a_enable,
			    earctx_set_d2a_enable)
};

static const struct snd_kcontrol_new earc_rx_controls[] = {
	SOC_SINGLE_BOOL_EXT("eARC RX ARC Switch",
			    0,
			    earcrx_arc_get_enable,
			    earcrx_arc_set_enable),

	SOC_ENUM_EXT("eARC_RX attended type",
		     attended_type_enum,
		     earcrx_get_attend_type,
		     earcrx_set_attend_type),

	SND_SOC_BYTES_EXT("eARC_RX Latency",
			  1,
			  earcrx_get_latency,
			  earcrx_set_latency),

	SND_SOC_BYTES_EXT("eARC_RX CDS",
			  CDS_MAX_BYTES,
			  earcrx_get_cds,
			  earcrx_set_cds),

	SOC_ENUM_EXT("eARC_RX Audio Coding Type",
		     audio_coding_type_enum,
		     earcrx_get_audio_coding_type,
		     NULL),

	SND_SOC_BYTES_EXT("eARC_RX Channel Allocation",
			  1,
			  earcrx_get_ca,
			  NULL),

	SOC_SINGLE_BOOL_EXT("eARC_RX CS Mute",
			    0,
			    earcrx_get_mute,
			    NULL),

	SOC_SINGLE_EXT("eARC_RX Audio Sample Frequency",
		       0, 0, 384000, 0,
		       earcrx_get_freq,
		       NULL),

	SOC_ENUM_EXT("eARC_RX Audio Sample Frequency by pll",
				spdifin_sample_rate_enum,
				earcrx_get_freq_by_pll,
				NULL),

	SOC_SINGLE_EXT("eARC_RX Audio Word Length",
		       0, 0, 32, 0,
		       earcrx_get_word_length,
		       NULL),

	SOC_SINGLE_BOOL_EXT("ARC eARC RX enable",
			    0,
			    arcrx_get_ui_flag,
			    arcrx_set_ui_flag),
	SOC_SINGLE_BOOL_EXT("eARC RX stable",
			    0,
			    earcrx_arc_get_stable,
			    NULL),

	/* Status channel controller */
	SND_IEC958(SNDRV_CTL_NAME_IEC958("", CAPTURE, DEFAULT),
		   earcrx_get_iec958,
		   NULL)
};

static int aml_component_earc_probe(struct snd_soc_component *component)
{
	int ret = 0;
	struct earc *p_earc;

	if (!component)
		return 0;
	p_earc = snd_soc_component_get_drvdata(component);
	if (!p_earc || !p_earc->chipinfo)
		return 0;

	if (p_earc->chipinfo->tx_enable) {
		ret = snd_soc_add_component_controls(component,
				earc_tx_controls,
				ARRAY_SIZE(earc_tx_controls));
		if (ret < 0)
			pr_err("%s, failed add snd earc tx controls\n",
				__func__);
	}

	if (p_earc->chipinfo->rx_enable) {
		ret = snd_soc_add_component_controls(component,
				earc_rx_controls,
				ARRAY_SIZE(earc_rx_controls));
		if (ret < 0)
			pr_err("%s, failed add snd earc rx controls\n",
				__func__);
	}

	return 0;
}

static const struct snd_soc_component_driver earc_component = {
	.name		= DRV_NAME,

	.probe = aml_component_earc_probe,
	.open      = earc_open,
	.close     = earc_close,
	.ioctl     = earc_ioctl,
	.hw_params = earc_hw_params,
	.hw_free   = earc_hw_free,
	.prepare   = earc_prepare,
	.pointer   = earc_pointer,
	.mmap      = earc_mmap,
};

struct earc_chipinfo sm1_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V1,
	.rx_dmac_sync_int = false,
	.ana_auto_cal = true,
	.rx_enable = true,
	.tx_enable = false,
};

struct earc_chipinfo tm2_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V1,
	.rx_dmac_sync_int = false,
	.ana_auto_cal = true,
	.rx_enable = true,
	.tx_enable = true,
	.arc_version = TM2_ARC,
};

struct earc_chipinfo tm2_revb_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = true,
	.ana_auto_cal = true,
	.rx_enable = true,
	.tx_enable = true,
	.arc_version = TM2_ARC,
};

struct earc_chipinfo sc2_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = true,
	.ana_auto_cal = true,
	.rx_enable = true,
	.tx_enable = false,
};

struct earc_chipinfo t7_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = true,
	.tx_enable = true,
	.arc_version = T7_ARC,
};

struct earc_chipinfo t7_earc_chipinfo_rx = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = true,
	.tx_enable = false,
	.arc_version = T7_ARC,
};

struct earc_chipinfo t7_earc_chipinfo_tx = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = false,
	.tx_enable = true,
	.arc_version = T7_ARC,
};

struct earc_chipinfo t3_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = false,
	.tx_enable = true,
	.arc_version = T7_ARC,
};

struct earc_chipinfo t5m_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = false,
	.tx_enable = true,
	.arc_version = T5M_ARC,
};

struct earc_chipinfo t3x_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = false,
	.tx_enable = true,
	.arc_version = T5M_ARC,
	.idr_trim_val = 0x14,
	.dmac_slew_con = 0x3,
};

struct earc_chipinfo s5_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = true,
	.tx_enable = false,
};

struct earc_chipinfo s7d_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = true,
	.tx_enable = false,
	.rx_pll_new = true,
};

struct earc_chipinfo t6w_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = false,
	.tx_enable = true,
	.arc_version = T5M_ARC,
	.tx_pll_new = true,
};

struct earc_chipinfo a9_earc_chipinfo = {
	.earc_spdifout_lane_mask = EARC_SPDIFOUT_LANE_MASK_V2,
	.rx_dmac_sync_int = false,
	.rterm_on = true,
	.chnum_mult_mode = true,
	.unstable_tick_sel = true,
	.rx_enable = true,
	.tx_enable = true,
	.arc_version = T5M_ARC,
	.tx_pll_new = true,
	.idr_trim_val = 0xc,
	.dmac_slew_con = 0x3,
	.rterm_trim_val = 0x11,
	.rx_pll_new = true,
	/* hw pcpd check after ecc, A9 for the first IP with HW ecc check */
	.rx_pcpd_hw_ecc_check = true,
};

static const struct of_device_id earc_device_id[] = {
	{
		.compatible = "amlogic, sm1-snd-earc",
		.data = &sm1_earc_chipinfo,
	},
	{
		.compatible = "amlogic, tm2-snd-earc",
		.data = &tm2_earc_chipinfo,
	},
	{
		.compatible = "amlogic, tm2-revb-snd-earc",
		.data = &tm2_revb_earc_chipinfo,
	},
	{
		.compatible = "amlogic, sc2-snd-earc",
		.data = &sc2_earc_chipinfo,
	},
	{
		/* enable both eARC TX and eARC RX */
		.compatible = "amlogic, t7-snd-earc",
		.data = &t7_earc_chipinfo,
	},
	{
		/* enable eARC RX only for soundbar */
		.compatible = "amlogic, t7-snd-earc-rx",
		.data = &t7_earc_chipinfo_rx,
	},
	{
		/* enable eARC TX only for BDS */
		.compatible = "amlogic, t7-snd-earc-tx",
		.data = &t7_earc_chipinfo_tx,
	},
	{
		.compatible = "amlogic, t3-snd-earc",
		.data = &t3_earc_chipinfo,
	},
	{
		.compatible = "amlogic, t5m-snd-earc",
		.data = &t5m_earc_chipinfo,
	},
	{
		.compatible = "amlogic, t3x-snd-earc",
		.data = &t3x_earc_chipinfo,
	},
	{
		.compatible = "amlogic, s5-snd-earc",
		.data = &s5_earc_chipinfo,
	},
	{
		.compatible = "amlogic, s7d-snd-earc",
		.data = &s7d_earc_chipinfo,
	},
	{
		.compatible = "amlogic, t6w-snd-earc",
		.data = &t6w_earc_chipinfo,
	},
	{
		.compatible = "amlogic, a9-snd-earc",
		.data = &a9_earc_chipinfo,
	},
	{}
};

MODULE_DEVICE_TABLE(of, earc_device_id);

#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
static void earc_hdmitx_hpdst(bool st)
{
	struct earc *p_earc = s_earc;

	if (!p_earc)
		return;
	dev_info(p_earc->dev, "HDMITX cable is %s\n",
		 st ? "plugin" : "plugout");

	if (p_earc->shutdown) {
		dev_info(p_earc->dev, "%s system entry shutdown, do nothing\n", __func__);
		return;
	}
	if (!p_earc->resumed)
		earc_clock_enable();

	p_earc->earcrx_5v = st;
	earcrx_init(st);
}
#endif
static int earcrx_cmdc_setup(struct earc *p_earc)
{
	int ret = 0;

	/* set cmdc clk */
	audiobus_update_bits(EE_AUDIO_CLK_GATE_EN1, 0x1 << 6, 0x1 << 6);
	if (!IS_ERR_OR_NULL(p_earc->clk_rx_cmdc)) {
		clk_set_rate(p_earc->clk_rx_cmdc, 10000000);

		ret = clk_prepare_enable(p_earc->clk_rx_cmdc);
		if (ret) {
			dev_err(p_earc->dev, "Can't enable earc clk_rx_cmdc\n");
			return ret;
		}
	}
	/* Default: arc arc_initiated */
	earcrx_cmdc_arc_connect(p_earc->rx_cmdc_map, true);

	return ret;
}

static void send_uevent_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, send_uevent_work.work);
	/* chipinfo may be NULL (only checked 4/54 times), guard before use */
	enum attend_type type;

	if (!p_earc->chipinfo) {
		pr_err("earc: chipinfo is NULL, skip send uevent\n");
		return;
	}
	if (!p_earc->tx_cmdc_map) {
		pr_err("earc: tx_cmdc_map is NULL, skip send uevent\n");
		return;
	}
	type = earctx_cmdc_get_attended_type(p_earc->tx_cmdc_map);

	if (p_earc->shutdown)
		return;
	mutex_lock(&earc_mutex);
	if (!p_earc->resumed)
		earc_clock_enable();
	if (type == ATNDTYP_ARC || type == ATNDTYP_IDLE2) {
		earctx_enable_d2a(p_earc->tx_top_map, true);
		earctx_update_attend_event(p_earc, false, true);
	} else if (type == ATNDTYP_DISCNCT) {
		earctx_update_attend_event(p_earc, false, false);
	} else if (type == ATNDTYP_EARC) {
		earctx_update_attend_event(p_earc, true, true);
	}
	mutex_unlock(&earc_mutex);
}

#ifdef CONFIG_AMLOGIC_MEDIA_TVIN_HDMI
void earc_hdmirx_hpdst(int earc_port, int st)
{
	struct earc *p_earc = s_earc;
	enum hpd_status_type hpd_type = st;

	if (!p_earc)
		return;

	if (p_earc->hpd_reset_special) {
		dev_info(p_earc->dev, "HDMIRX cable port:%d st %d\n", earc_port, st);

		/* st: 3, it is for before hpd flow
		 * st: 4, it is for after hpd flow
		 */
		if (hpd_type == HPD_STEP_ON) {
			earctx_set_for_hpd(p_earc->tx_top_map, p_earc->chipinfo, true);
			return;
		} else if (st == HPD_STEP_OFF) {
			earctx_set_for_hpd(p_earc->tx_top_map, p_earc->chipinfo, false);
			return;
		}
	}

#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
		defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
	if (hpd_type == HPD_HIGH) {
		if (!p_earc->earctx_5v)
			return;
		dev_info(p_earc->dev, "HDMIRX :%d st %d to HPD_HIGH\n", earc_port, st);
		if (!p_earc->tx_ui_flag)
			return;
		/* just change arc setting, default earc mode setting before earctx_discovery */
		if (!p_earc->tx_earc_mode)
			enable_earctx_with_hpd_ctrl();
		return;
	} else if (hpd_type == HPD_LOW) {
		dev_info(p_earc->dev, "HDMIRX :%d st %d to HPD_LOW\n", earc_port, st);
		return;
	}
#endif

	dev_info(p_earc->dev, "HDMIRX cable port:%d is %s\n",
		 earc_port,
		 st ? "plugin" : "plugout");
	p_earc->earctx_port = earc_port; /* get earc port id from hdmirx */
	p_earc->earctx_5v = st;
	p_earc->last_tx_audio_coding_type = AUDIO_CODING_TYPE_UNDEFINED;
	p_earc->tx_mute_late = 0;

	/* tx_cmdc_map may be NULL if earc probe failed, guard before use */
	if (!IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		earctx_init(earc_port, st);
}
#endif
static int earctx_cmdc_setup(struct earc *p_earc)
{
	int ret = 0;

	/* set cmdc clk */
	audiobus_update_bits(EE_AUDIO_CLK_GATE_EN1, 0x1 << 5, 0x1 << 5);
	if (!IS_ERR_OR_NULL(p_earc->clk_tx_cmdc)) {
		clk_set_rate(p_earc->clk_tx_cmdc, 10000000);

		ret = clk_prepare_enable(p_earc->clk_tx_cmdc);
		if (ret) {
			dev_err(p_earc->dev, "Can't enable earc clk_tx_cmdc\n");
			return ret;
		}
		/* new earc ip need enable hifi1 for all audio modules */
		if (IS_ERR_OR_NULL(p_earc->chipinfo))
			return -EINVAL;
		/*
		 * chipinfo is not NULL after IS_ERR_OR_NULL() returns.
		 * Coverity NULL_FIELD does not model that macro and still
		 * reports the chipinfo dereference below as a null deref.
		 */
		/* coverity[null_field] */
		if (p_earc->chipinfo->tx_pll_new)
			new_earctx_hifi1_control(p_earc->tx_top_map, 1);

		/* enable hifi1 clock for 44.1k */
		if (!IS_ERR_OR_NULL(p_earc->clk_tx_dmac) &&
		    !IS_ERR_OR_NULL(p_earc->clk_src_cd)) {
			clk_set_rate(p_earc->clk_src_cd, MPLL_CD_FIXED_FREQ);
			ret = clk_set_parent(p_earc->clk_tx_dmac, p_earc->clk_src_cd);
			if (ret) {
				dev_err(p_earc->dev, "Can't set clk_tx_dmac parent clk_src_cd\n");
				return ret;
			}
			clk_set_rate(p_earc->clk_tx_dmac, 28224000);
			ret = clk_prepare_enable(p_earc->clk_tx_dmac);
			if (ret) {
				dev_err(p_earc->dev, "Can't enable earc clk_tx_dmac 44.1k\n");
				return ret;
			}
		}
		/* dmac default 48k clock */
		if (!IS_ERR_OR_NULL(p_earc->clk_tx_dmac) &&
		    !IS_ERR_OR_NULL(p_earc->clk_tx_dmac_srcpll)) {
			clk_set_rate(p_earc->clk_tx_dmac_srcpll, MPLL_HBR_FIXED_FREQ);
			ret = clk_set_parent(p_earc->clk_tx_dmac, p_earc->clk_tx_dmac_srcpll);
			if (ret) {
				dev_err(p_earc->dev, "Can't set clk_tx_dmac parent clk_tx_dmac_srcpll\n");
				return ret;
			}
			clk_set_rate(p_earc->clk_tx_dmac, 30720000);

			ret = clk_prepare_enable(p_earc->clk_tx_dmac);
			if (ret) {
				dev_err(p_earc->dev, "Can't enable earc clk_tx_dmac 48k\n");
				return ret;
			}
		}
		p_earc->tx_dmac_clk_on = true;
		/*
		 * IS_ERR_OR_NULL() above already returns when chipinfo is
		 * NULL or an error pointer, and tx_pll_new was used after
		 * that. Coverity NULL_FIELD does not model that macro.
		 * Switch to force mode so data is consumed even when idle.
		 */
		/* coverity[null_field] */
		earctx_dmac_force_mode(p_earc->tx_dmac_map, false, true,
			p_earc->chipinfo->tx_pll_new);
	}
	/* Clear any pending interrupts to avoid race conditions */
	if (!IS_ERR_OR_NULL(p_earc->tx_top_map)) {
		earctx_cdmc_clr_irqs(p_earc->tx_top_map, 0xFFFFFFFF);
		earctx_dmac_clr_irqs(p_earc->tx_top_map, 0xFFFFFFFF);
	}
	/* Default: no time out to connect RX */
	if (!IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
		/*
		 * tx_cmdc_map is not NULL in this branch. Coverity NULL_FIELD
		 * does not treat IS_ERR_OR_NULL() as a null check and still
		 * reports the pointer passed to earctx_cmdc_set_timeout().
		 */
		/* coverity[null_field] */
		earctx_cmdc_set_timeout(p_earc->tx_cmdc_map, 1);
	/* Default: arc arc_initiated */
	if (!IS_ERR_OR_NULL(p_earc->tx_top_map))
		earctx_cmdc_int_mask(p_earc->tx_top_map);
	if (p_earc->chipinfo && p_earc->chipinfo->rterm_on &&
	    !IS_ERR_OR_NULL(p_earc->tx_top_map))
		earctx_enable_rterm_on(p_earc->tx_top_map);

	return ret;
}

static void earc_work_func(struct work_struct *work)
{
	struct earc *p_earc = container_of(work, struct earc, work);

	/* RX */
	if (!IS_ERR_OR_NULL(p_earc->rx_top_map) &&
	    !IS_ERR_OR_NULL(p_earc->chipinfo) &&
	    p_earc->chipinfo->ana_auto_cal &&
	    p_earc->event & EVENT_RX_ANA_AUTO_CAL) {
		p_earc->event &= ~EVENT_RX_ANA_AUTO_CAL;
		earcrx_ana_auto_cal(p_earc->rx_top_map);
	}

	/* TX */
	if (!IS_ERR_OR_NULL(p_earc->tx_top_map) &&
	    !IS_ERR_OR_NULL(p_earc->chipinfo) &&
	    p_earc->chipinfo->ana_auto_cal &&
	    p_earc->event & EVENT_TX_ANA_AUTO_CAL) {
		p_earc->event &= ~EVENT_TX_ANA_AUTO_CAL;
		earctx_ana_auto_cal(p_earc->tx_top_map);
	}
}

static void rx_stable_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(to_delayed_work(p_work),
			struct earc, rx_stable_work);
	int mute = earcrx_get_cs_mute(p_earc->rx_dmac_map);
	bool unmute_later = mute || p_earc->rx_parity_err;

	p_earc->stream_stable = true;
	if (!unmute_later) {
		earcrx_spdifin_mute(p_earc->rx_dmac_map, mute);
		p_earc->rx_spdifin_mute = mute;
	}
	dev_info(p_earc->dev, "earcrx stable update mute %d, stable %d\n",
		mute, p_earc->stream_stable);
}

static void rx_xrun_work_func(struct work_struct *p_work)
{
	struct earc *p_earc = container_of(p_work, struct earc, rx_xrun_work);

	if (!p_earc->chipinfo)
		return;

	earcrx_pll_refresh(p_earc->rx_top_map, RST_BY_SELF, true, p_earc->chipinfo->rx_pll_new);

	snd_pcm_stop_xrun(p_earc->substreams[SNDRV_PCM_STREAM_CAPTURE]);

	dev_info(p_earc->dev, "reset pll and trigger xrun\n");
}

static void earcrx_timer_func(struct timer_list *t)
{
	struct earc *p_earc = from_timer(p_earc, t, rx_detect_point_timer);
	unsigned long delay = msecs_to_jiffies(2000);
	unsigned int cur_addr;
	enum attend_type type;

	if (!p_earc->rx_pointer)
		goto exit;

	type = earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map);
	if (type == ATNDTYP_DISCNCT)
		goto exit;

	cur_addr = aml_toddr_get_position(p_earc->tddr);
	if (p_earc->rx_position_addr == cur_addr)
		schedule_work(&p_earc->rx_xrun_work);

	p_earc->rx_position_addr = cur_addr;

exit:
	mod_timer(&p_earc->rx_detect_point_timer, jiffies + delay);
}

static int earc_platform_probe(struct platform_device *pdev)
{
	struct device_node *node = pdev->dev.of_node;
	struct device_node *node_prt = NULL;
	struct platform_device *pdev_parent;
	struct device *dev = &pdev->dev;
	struct aml_audio_controller *actrl = NULL;
	struct earc *p_earc = NULL;
	int ret = 0, i;
	int ss = 0;

	p_earc = devm_kzalloc(dev, sizeof(struct earc), GFP_KERNEL);
	if (!p_earc)
		return -ENOMEM;

	ret = of_property_read_u32(dev->of_node, "samesource_sel", &ss);
	if (ret < 0)
		p_earc->samesource_sel = SHAREBUFFER_NONE;
	else
		p_earc->samesource_sel = ss;

	p_earc->dev = dev;
	dev_set_drvdata(dev, p_earc);

	p_earc->chipinfo = (struct earc_chipinfo *)of_device_get_match_data(dev);

	if (!p_earc->chipinfo) {
		dev_warn_once(dev, "check whether to update earc chipinfo\n");
		return -EINVAL;
	}

	/* get audio controller */
	node_prt = of_get_parent(node);
	if (!node_prt)
		return -ENXIO;

	pdev_parent = of_find_device_by_node(node_prt);
	of_node_put(node_prt);
	actrl = (struct aml_audio_controller *)platform_get_drvdata(pdev_parent);
	p_earc->actrl = actrl;

	p_earc->clk_src_cd = devm_clk_get(&pdev->dev, "clk_src_cd");
	if (IS_ERR_OR_NULL(p_earc->clk_src_cd))
		dev_info(&pdev->dev, "no clk_src_cd clock for 44k case\n");

	/* earc tx or rx module selection */
	ret = of_property_read_u32(node, "earc_rx_tx_bit_dis_mask",
		&p_earc->earc_rx_tx_bit_dis_mask);
	if (ret < 0) {
		p_earc->earc_rx_tx_bit_dis_mask = 0;
		dev_err(&pdev->dev, "Can't earc_rx_tx_bit_mask\n");
	}

	if (p_earc->earc_rx_tx_bit_dis_mask & EARC_TX_DISABLE_MASK)
		p_earc->chipinfo->tx_enable = false;

	if (p_earc->earc_rx_tx_bit_dis_mask & EARC_RX_DISABLE_MASK)
		p_earc->chipinfo->rx_enable = false;

	if (p_earc->chipinfo->rx_enable) {
		p_earc->rx_cmdc_map = regmap_resource(dev, "rx_cmdc");
		if (IS_ERR_OR_NULL(p_earc->rx_cmdc_map))
			dev_info(dev, "Can't get earcrx_cdmc regmap!!\n");

		p_earc->rx_dmac_map = regmap_resource(dev, "rx_dmac");
		if (IS_ERR_OR_NULL(p_earc->rx_dmac_map))
			dev_info(dev, "Can't get earcrx_dmac regmap!!\n");

		p_earc->rx_top_map = regmap_resource(dev, "rx_top");
		if (IS_ERR_OR_NULL(p_earc->rx_top_map))
			dev_info(dev, "Can't get earcrx_top regmap!!\n");

		spin_lock_init(&p_earc->rx_lock);
		p_earc->clk_rx_cmdc = devm_clk_get(&pdev->dev, "rx_cmdc");
		if (IS_ERR_OR_NULL(p_earc->clk_rx_cmdc))
			dev_info(&pdev->dev, "Can't get clk_rx_cmdc\n");

		p_earc->clk_rx_dmac = devm_clk_get(&pdev->dev, "rx_dmac");
		if (IS_ERR_OR_NULL(p_earc->clk_rx_dmac))
			dev_info(&pdev->dev, "Can't get clk_rx_dmac\n");

		p_earc->clk_rx_cmdc_srcpll = devm_clk_get(&pdev->dev, "rx_cmdc_srcpll");
		if (IS_ERR_OR_NULL(p_earc->clk_rx_cmdc_srcpll))
			dev_info(&pdev->dev, "Can't get clk_rx_cmdc_srcpll\n");

		p_earc->clk_rx_dmac_srcpll = devm_clk_get(&pdev->dev, "rx_dmac_srcpll");
		if (IS_ERR_OR_NULL(p_earc->clk_rx_dmac_srcpll))
			dev_info(&pdev->dev, "Can't get clk_rx_dmac_srcpll\n");

		if (!IS_ERR_OR_NULL(p_earc->clk_rx_cmdc) &&
		    !IS_ERR_OR_NULL(p_earc->clk_rx_cmdc_srcpll)) {
			ret = clk_set_parent(p_earc->clk_rx_cmdc, p_earc->clk_rx_cmdc_srcpll);
			if (ret) {
				dev_err(dev, "Can't set clk_rx_cmdc parent clock\n");
				return ret;
			}
		}
		if (!IS_ERR_OR_NULL(p_earc->clk_rx_dmac) &&
		    !IS_ERR_OR_NULL(p_earc->clk_rx_dmac_srcpll)) {
			ret = clk_set_parent(p_earc->clk_rx_dmac, p_earc->clk_rx_dmac_srcpll);
			if (ret) {
				dev_err(dev, "Can't set clk_rx_dmac parent clock\n");
				return ret;
			}
		}

		p_earc->hdmitx_5v_desc = gpiod_get(dev, "hdmitx_5v", GPIOF_OUT_INIT_HIGH);
		gpiod_direction_output(p_earc->hdmitx_5v_desc, GPIOF_OUT_INIT_HIGH);

		p_earc->irq_earc_rx =
			platform_get_irq_byname(pdev, "earc_rx");
		if (p_earc->irq_earc_rx < 0)
			dev_err(dev, "platform get irq earc_rx failed\n");
		else
			dev_info(dev, "%s, irq_earc_rx:%d\n", __func__, p_earc->irq_earc_rx);

		if (!p_earc->chipinfo->rx_pll_new)
			timer_setup(&p_earc->rx_detect_point_timer, earcrx_timer_func, 0);
		earc_dai[0].capture = pcm_stream;
	}

	if (p_earc->chipinfo->tx_enable) {
		p_earc->tx_cmdc_map = regmap_resource(dev, "tx_cmdc");
		if (IS_ERR_OR_NULL(p_earc->tx_cmdc_map))
			dev_info(dev, "Can't get earctx_cmdc regmap!!\n");

		p_earc->tx_dmac_map = regmap_resource(dev, "tx_dmac");
		if (IS_ERR_OR_NULL(p_earc->tx_dmac_map))
			dev_info(dev, "Can't get earctx_dmac regmap!!\n");

		p_earc->tx_top_map = regmap_resource(dev, "tx_top");
		if (IS_ERR_OR_NULL(p_earc->tx_top_map))
			dev_info(dev, "Can't get earctx_top regmap!!\n");

		spin_lock_init(&p_earc->tx_lock);
		p_earc->clk_tx_cmdc = devm_clk_get(&pdev->dev, "tx_cmdc");
		if (IS_ERR_OR_NULL(p_earc->clk_tx_cmdc))
			dev_info(&pdev->dev, "Check whether support eARC TX\n");

		p_earc->clk_tx_dmac = devm_clk_get(&pdev->dev, "tx_dmac");
		if (IS_ERR_OR_NULL(p_earc->clk_tx_dmac))
			dev_info(&pdev->dev, "Check whether support eARC TX\n");

		p_earc->clk_tx_cmdc_srcpll = devm_clk_get(&pdev->dev, "tx_cmdc_srcpll");
		if (IS_ERR_OR_NULL(p_earc->clk_tx_cmdc_srcpll))
			dev_info(&pdev->dev, "Check whether support eARC TX\n");

		p_earc->clk_tx_dmac_srcpll = devm_clk_get(&pdev->dev, "tx_dmac_srcpll");
		if (IS_ERR_OR_NULL(p_earc->clk_tx_dmac_srcpll))
			dev_info(&pdev->dev, "Check whether support eARC TX\n");

		if (!IS_ERR_OR_NULL(p_earc->clk_tx_cmdc) &&
		    !IS_ERR_OR_NULL(p_earc->clk_tx_cmdc_srcpll)) {
			ret = clk_set_parent(p_earc->clk_tx_cmdc, p_earc->clk_tx_cmdc_srcpll);
			if (ret) {
				dev_err(dev, "Can't set clk_tx_cmdc parent clock\n");
				return ret;
			}
		}

		p_earc->irq_earc_tx =
			platform_get_irq_byname(pdev, "earc_tx");
		if (p_earc->irq_earc_tx < 0)
			dev_err(dev, "platform get irq earc_tx failed\n");
		else
			dev_info(dev, "%s, irq_earc_tx:%d\n", __func__, p_earc->irq_earc_tx);
		earc_dai[0].playback = pcm_stream;
		p_earc->earctx_port = -1;

		ret = of_property_read_u32(node, "hpd-reset-special", &p_earc->hpd_reset_special);
		if (ret < 0)
			dev_dbg(&pdev->dev, "Can't retrieve hpd-reset-special\n");
	}

	ret = of_property_read_u32(node, "suspend-clk-off", &p_earc->suspend_clk_off);
	if (ret < 0)
		dev_err(&pdev->dev, "Can't retrieve suspend-clk-off\n");

	p_earc->resumed = true;
	ret = snd_soc_register_component(&pdev->dev,
				&earc_component,
				earc_dai,
				ARRAY_SIZE(earc_dai));
	if (ret) {
		dev_err(&pdev->dev, "snd_soc_register_component failed\n");
		return ret;
	}

	s_earc = p_earc;
	INIT_WORK(&p_earc->work, earc_work_func);

	if (!IS_ERR_OR_NULL(p_earc->tx_top_map)) {
		/* default is mute, need HDMI ARC Switch */
		p_earc->tx_mute = 1;
		p_earc->tx_earc_mode = true;
		p_earc->tx_ui_flag = 1;
		p_earc->earctx_setup_done = false;
		p_earc->last_tx_audio_coding_type = AUDIO_CODING_TYPE_UNDEFINED;
		earctx_cmdc_setup(p_earc);
		earctx_ss_ops.private = p_earc;
		register_samesrc_ops(SHAREBUFFER_EARCTX, &earctx_ss_ops);
#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
		INIT_DELAYED_WORK(&p_earc->tx_resume_work, tx_resume_work_func);
#endif
		INIT_DELAYED_WORK(&p_earc->send_uevent_work, send_uevent_work_func);
		INIT_WORK(&p_earc->tx_hold_bus_work, tx_hold_bus_work_func);
		INIT_WORK(&p_earc->earctx_reg_init_work, earctx_reg_init_work_func);
		INIT_DELAYED_WORK(&p_earc->gain_disable_work, gain_disable_work_func);
		INIT_DELAYED_WORK(&p_earc->tx_mute_work, tx_mute_work_func);
		INIT_DELAYED_WORK(&p_earc->cs_mute_work, cs_mute_work_func);

		ret = devm_request_threaded_irq(p_earc->dev,
					p_earc->irq_earc_tx,
					NULL,
					earc_tx_isr,
					IRQF_TRIGGER_HIGH | IRQF_ONESHOT | IRQF_NO_AUTOEN,
					"earc_tx",
					p_earc);
		if (ret) {
			dev_err(p_earc->dev, "failed to claim earc_tx %u\n", p_earc->irq_earc_tx);
			return ret;
		}
		enable_irq(p_earc->irq_earc_tx);
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN_HDMI
		register_earctx_callback(earc_hdmirx_hpdst);
#endif
	}

	if (!IS_ERR_OR_NULL(p_earc->rx_top_map)) {
		p_earc->rx_ui_flag = 1;
		earcrx_cmdc_setup(p_earc);
#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
		meson_tx_register_earc_hpd_cb(CONN_HDMITX_AUDIO, earc_hdmitx_hpdst);
#endif
		p_earc->rx_latency = EARCRX_DEFAULT_LATENCY;
		for (i = 0; i < sizeof(default_rx_cds) / sizeof(u8); i++)
			p_earc->rx_cds_data[i] = default_rx_cds[i];
		if (earcrx_cmdc_get_attended_type(p_earc->rx_cmdc_map) == ATNDTYP_EARC)
			earcrx_cmdc_set_cds(p_earc->rx_cmdc_map, p_earc->rx_cds_data);
		INIT_WORK(&p_earc->rx_dmac_int_work, valid_auto_work_func);
		INIT_WORK(&p_earc->rx_xrun_work, rx_xrun_work_func);
		INIT_DELAYED_WORK(&p_earc->rx_stable_work, rx_stable_work_func);
		INIT_DELAYED_WORK(&p_earc->rx_pll_detect_work, rx_pll_detect_work_func);
		INIT_DELAYED_WORK(&p_earc->hdmitx_5v_work, hdmitx_5v_work_func);
		/*
		 * p_earc->chipinfo has been validated at probe entry
		 * (line 3851: "if (!p_earc->chipinfo) return -EINVAL;"),
		 * so it can never be NULL here. Coverity false positive.
		 */
		/* coverity[null_field:SUPPRESS] */
		if (!p_earc->chipinfo->ana_auto_cal)
			earcrx_efuse_trim_set(p_earc->rx_top_map);

		ret = devm_request_threaded_irq(p_earc->dev,
					/* coverity[null_field:SUPPRESS] */
					p_earc->irq_earc_rx,
					rx_handler,
					earc_rx_isr,
					IRQF_TRIGGER_HIGH | IRQF_ONESHOT,
					"earc_rx",
					p_earc);
		if (ret) {
			dev_err(p_earc->dev, "failed to claim earc_rx %u\n", p_earc->irq_earc_rx);
			return ret;
		}
	}
	dev_err(dev, "registered eARC platform\n");

	return 0;
}

static void earc_platform_remove(struct platform_device *pdev)
{
#ifdef CONFIG_AMLOGIC_MESON_TX_AUDIO
	if (!IS_ERR_OR_NULL(s_earc->rx_top_map))
		meson_tx_unregister_earc_hpd_cb(CONN_HDMITX_AUDIO);
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN_HDMI
	if (!IS_ERR_OR_NULL(s_earc->tx_top_map))
		unregister_earctx_callback();
#endif
	s_earc = NULL;
	snd_soc_unregister_component(&pdev->dev);
}

static int earc_platform_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct earc *p_earc = dev_get_drvdata(&pdev->dev);

	if (!p_earc->resumed) {
		earc_resume();
		earctx_cmdc_setup(p_earc);
		/* power on d2a and bg for phy after cmdc clk setup */
		earctx_enable_d2a(p_earc->tx_top_map, true);
		earctx_enable_bandgap(p_earc->tx_top_map, true);
	}
	return 0;
}

static int earc_platform_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct earc *p_earc = dev_get_drvdata(&pdev->dev);

	if (!p_earc || !p_earc->chipinfo)
		return 0;

	if (p_earc->chipinfo->rx_enable) {
		/* disconnect when suspend */
		if (p_earc->earcrx_5v)
			earcrx_init(0);
		/* cancel delay work */
		cancel_delayed_work(&p_earc->rx_stable_work);
		cancel_delayed_work(&p_earc->rx_pll_detect_work);
		cancel_delayed_work(&p_earc->hdmitx_5v_work);
	}
	if (p_earc->chipinfo->tx_enable) {
#if (defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI ||\
	defined CONFIG_AMLOGIC_MEDIA_TVIN_HDMI_MODULE)
		cancel_delayed_work(&p_earc->tx_resume_work);
#endif
		cancel_delayed_work(&p_earc->send_uevent_work);
		cancel_delayed_work(&p_earc->gain_disable_work);
		cancel_delayed_work(&p_earc->tx_mute_work);
		cancel_delayed_work(&p_earc->cs_mute_work);
	}

	mutex_lock(&earc_mutex);
	/* power off d2a and bg for phy */
	earctx_enable_d2a(p_earc->tx_top_map, false);
	earctx_enable_bandgap(p_earc->tx_top_map, false);

	if (p_earc->suspend_clk_off) {
		if (p_earc->chipinfo->rx_enable) {
			if (!IS_ERR_OR_NULL(p_earc->clk_rx_cmdc)) {
				while (__clk_is_enabled(p_earc->clk_rx_cmdc))
					clk_disable_unprepare(p_earc->clk_rx_cmdc);
			}

			if (!IS_ERR_OR_NULL(p_earc->clk_rx_dmac)) {
				while (__clk_is_enabled(p_earc->clk_rx_dmac))
					clk_disable_unprepare(p_earc->clk_rx_dmac);
			}
		}

		if (p_earc->chipinfo->tx_enable) {
			if (!IS_ERR_OR_NULL(p_earc->clk_tx_cmdc)) {
				while (__clk_is_enabled(p_earc->clk_tx_cmdc))
					clk_disable_unprepare(p_earc->clk_tx_cmdc);
			}

			if (!IS_ERR_OR_NULL(p_earc->clk_tx_dmac)) {
				unsigned long flags;

				spin_lock_irqsave(&p_earc->tx_lock, flags);
				p_earc->tx_dmac_clk_on = false;
				spin_unlock_irqrestore(&p_earc->tx_lock, flags);
				while (__clk_is_enabled(p_earc->clk_tx_dmac))
					clk_disable_unprepare(p_earc->clk_tx_dmac);
			}
		}
	}

	p_earc->resumed = false;
	p_earc->last_tx_audio_coding_type = AUDIO_CODING_TYPE_UNDEFINED;
	mutex_unlock(&earc_mutex);

	return 0;
}

static int aml_earc_platform_restore(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct earc *p_earc = dev_get_drvdata(&pdev->dev);

	p_earc->tx_std_status = false;
	earc_platform_resume(dev);

	return 0;
}

static int aml_earc_platform_freeze(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct earc *p_earc = dev_get_drvdata(&pdev->dev);

	p_earc->tx_std_status = true;
	earc_platform_suspend(dev);

	return 0;
}

static const struct dev_pm_ops meson_earc_pm_ops = {
	/* use the same as suspend, because the restore
	 * will enable the clk and default setting
	 */
	.restore = aml_earc_platform_restore,
	.thaw = aml_earc_platform_restore,
	.freeze = aml_earc_platform_freeze,
	.suspend = earc_platform_suspend,
	.resume  = earc_platform_resume,
};

/*
 * Coverity null_field: p_earc->chipinfo may be NULL (only checked 4/54 times),
 * guard it before dereferencing its clk fields.
 */
static void earc_clk_disable_loop(struct device *dev, struct clk *clk, const char *clk_name)
{
	int count = 0;

	if (IS_ERR_OR_NULL(clk))
		return;

	if (!clk_name)
		clk_name = "earc";

	for (;;) {
		if (__clk_is_enabled(clk)) {
			clk_disable_unprepare(clk);
			count++;
		} else {
			break;
		}
		if (count > 100) {
			dev_info(dev, "too many %s clk cnt\n", clk_name);
			break;
		}
	}
}

static void earc_platform_shutdown(struct platform_device *pdev)
{
	struct earc *p_earc = dev_get_drvdata(&pdev->dev);

	if (!p_earc || !p_earc->chipinfo)
		return;

	p_earc->shutdown = true;
	/* power off d2a and bg for phy */
	earctx_enable_d2a(p_earc->tx_top_map, false);
	earctx_enable_bandgap(p_earc->tx_top_map, false);

	if (p_earc->chipinfo->tx_enable) {
		devm_free_irq(p_earc->dev, p_earc->irq_earc_tx, p_earc);
		earc_clk_disable_loop(&pdev->dev, p_earc->clk_tx_cmdc, "clk_tx_cmdc");
		earc_clk_disable_loop(&pdev->dev, p_earc->clk_tx_dmac, "clk_tx_dmac");
	}

	if (p_earc->chipinfo->rx_enable) {
		devm_free_irq(p_earc->dev, p_earc->irq_earc_rx, p_earc);
		rx_parity_stop_timer(p_earc);
		earc_clk_disable_loop(&pdev->dev, p_earc->clk_rx_cmdc, "clk_rx_cmdc");
		earc_clk_disable_loop(&pdev->dev, p_earc->clk_rx_dmac, "clk_rx_dmac");
	}
	dev_info(&pdev->dev, "%s:\n", __func__);
}

struct platform_driver earc_driver = {
	.driver = {
		.name           = DRV_NAME,
		.of_match_table = earc_device_id,
		.pm = &meson_earc_pm_ops,
	},
	.probe = earc_platform_probe,
	.remove = earc_platform_remove,
	.shutdown = earc_platform_shutdown,
};

int __init earc_init(void)
{
	return platform_driver_register(&earc_driver);
}

void __exit earc_exit(void)
{
	platform_driver_unregister(&earc_driver);
}

#ifndef MODULE
module_init(earc_init);
module_exit(earc_exit);
MODULE_AUTHOR("Amlogic, Inc.");
MODULE_DESCRIPTION("Amlogic eARC/ARC TX/RX ASoc driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("Platform:" DRV_NAME);
MODULE_DEVICE_TABLE(of, earc_device_id);
#endif
