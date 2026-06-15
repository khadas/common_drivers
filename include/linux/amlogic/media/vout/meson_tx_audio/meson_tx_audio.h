/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_AUDIO_H__
#define __MESON_TX_AUDIO_H__
#include <dt-bindings/display/meson-conn-ids.h>
#include <linux/amlogic/media/sound/aout_notify.h>
#include <linux/amlogic/media/sound/hdmi_earc.h>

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
