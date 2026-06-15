/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __MESON_TX_AUDIO_OPS_H__
#define __MESON_TX_AUDIO_OPS_H__

#include <dt-bindings/display/meson-conn-ids.h>

struct meson_tx_audio_ops {
	int (*set_audio_mode)(int id, unsigned long cmd, void *param);
	void (*mute_audio)(int id, unsigned int mute);
	int (*get_audio_status)(int id);
	void (*earc_hpd_process)(int id);
};

struct meson_tx_audio {
	struct meson_tx_audio_ops *ops;
	void *inst_data;
	void (*hpd_callback)(bool hpd);
	int (*get_connector_hpd_st)(void *inst_data);
	struct list_head conn_list;
	/* defined in <dt-bindings/display/meson-conn-ids.h> */
	int id;
};

#if IS_ENABLED(CONFIG_AMLOGIC_MESON_TX_AUDIO)
/* for DPTX/HDMITx driver register */
int meson_tx_audio_register(struct meson_tx_audio *tx_aud, void *inst_data, int id);
int meson_tx_audio_unregister(int id);
struct meson_tx_audio *meson_tx_get_audio_tx(int id);
int meson_tx_audio_register_hpd(int id, int (*get_connector_hpd_st)(void *inst_data));
int meson_tx_audio_unregister_hpd(int id);
#else
static inline int meson_tx_audio_register(struct meson_tx_audio *tx_aud, void *inst_data, int id)
{
	return -1;
}

static inline int meson_tx_audio_unregister(int id)
{
	return -1;
}

static inline struct meson_tx_audio *meson_tx_get_audio_tx(int id)
{
	return NULL;
}

static inline int meson_tx_audio_register_hpd(int id, int (*get_connector_hpd_st)(void *inst_data))
{
	return -1;
}

static inline int meson_tx_audio_unregister_hpd(int id)
{
	return -1;
}
#endif
#endif
