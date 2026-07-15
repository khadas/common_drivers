// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */
#include <linux/version.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/init.h>
#include <linux/list.h>
#include <linux/mutex.h>
#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio_ops.h>
#include <linux/amlogic/media/vout/meson_tx_audio/meson_tx_audio.h>
#include <linux/amlogic/media/vout/hdmitx_common/hdmitx.h>

/* list of tx audio connectors */
static LIST_HEAD(tx_conn_list);
static DEFINE_MUTEX(tx_conn_mutex);

enum meson_audio_sampsize aud_size_map(u32 bits)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(aud_size_map_ss); i++) {
		if (bits == aud_size_map_ss[i].sample_bits)
			return aud_size_map_ss[i].ss;
	}
	return SS_MAX;
}

enum meson_audio_fs aud_samp_rate_map(u32 rate)
{
	int i = 0;

	for (i = 0; i < ARRAY_SIZE(map_fs); i++) {
		if (map_fs[i].rate == rate)
			return map_fs[i].fs;
	}
	return FS_MAX;
}

/*
 * For better compliance of hdmi_tx_connector, we use the macro
 * CONFIG_AMLOGIC_HDMITX_DRIVER and if the id equals to CONN_HDMITX_AUDIO,
 * then here will call the old audio related APIs.
 * This will unify the interface for sound/audio driver, and only wrap
 * the new or old hdmitx behavior.
 */

int meson_tx_audio_register(struct meson_tx_audio *tx_aud, void *inst_data, int id)
{
	struct meson_tx_audio *tx_aud0;

	if (!tx_aud)
		return -EINVAL;
	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return 0;
#endif
	}

	mutex_lock(&tx_conn_mutex);
	list_for_each_entry(tx_aud0, &tx_conn_list, conn_list) {
		if (tx_aud0->id == tx_aud->id) {
			/* already register */
			mutex_unlock(&tx_conn_mutex);
			return -EEXIST;
		}
	}
	list_add_tail(&tx_aud->conn_list, &tx_conn_list);
	tx_aud->inst_data = inst_data;
	tx_aud->id = id;
	mutex_unlock(&tx_conn_mutex);
	return 0;
}
EXPORT_SYMBOL(meson_tx_audio_register);

int meson_tx_audio_unregister(int id)
{
	struct meson_tx_audio *tx_aud0 = NULL;

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return 0;
#endif
	}

	mutex_lock(&tx_conn_mutex);
	list_for_each_entry(tx_aud0, &tx_conn_list, conn_list) {
		if (tx_aud0->id == id) {
			tx_aud0->inst_data = NULL;
			tx_aud0->id = 0;
			list_del(&tx_aud0->conn_list);
			break;
		}
	}
	mutex_unlock(&tx_conn_mutex);
	return 0;
}
EXPORT_SYMBOL(meson_tx_audio_unregister);

int meson_tx_audio_register_hpd(int id, int (*get_connector_hpd_st)(void *inst_data))
{
	struct meson_tx_audio *tx_aud0;

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return 0;
#endif
	}

	mutex_lock(&tx_conn_mutex);
	list_for_each_entry(tx_aud0, &tx_conn_list, conn_list) {
		if (tx_aud0->id == id) {
			/* already register */
			tx_aud0->get_connector_hpd_st = get_connector_hpd_st;
			mutex_unlock(&tx_conn_mutex);
			return -EEXIST;
		}
	}
	mutex_unlock(&tx_conn_mutex);
	return 0;
}
EXPORT_SYMBOL(meson_tx_audio_register_hpd);

int meson_tx_audio_unregister_hpd(int id)
{
	struct meson_tx_audio *tx_aud0 = NULL;

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return 0;
#endif
	}

	mutex_lock(&tx_conn_mutex);
	list_for_each_entry(tx_aud0, &tx_conn_list, conn_list) {
		if (tx_aud0->id == id) {
			tx_aud0->get_connector_hpd_st = NULL;
			break;
		}
	}
	mutex_unlock(&tx_conn_mutex);
	return 0;
}
EXPORT_SYMBOL(meson_tx_audio_unregister_hpd);

static struct meson_tx_audio_ops *meson_tx_get_audio_ops(int id)
{
	struct meson_tx_audio *tx_aud0;

	list_for_each_entry(tx_aud0, &tx_conn_list, conn_list) {
		if (tx_aud0->id == id)
			return tx_aud0->ops;
	}
	return NULL;
}

struct meson_tx_audio *meson_tx_get_audio_tx(int id)
{
	struct meson_tx_audio *tx_aud0;

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return NULL;
#endif
	}

	list_for_each_entry(tx_aud0, &tx_conn_list, conn_list) {
		if (tx_aud0->id == id)
			return tx_aud0;
	}
	return NULL;
}
EXPORT_SYMBOL(meson_tx_get_audio_tx);

int meson_tx_register_earc_hpd_cb(int id, void (*hpd_callback)(bool hpd))
{
	struct meson_tx_audio *tx_aud = meson_tx_get_audio_tx(id);
	struct hdmitx_common *tx_comm;

	/* only valid for CONN_HDMITX_AUDIO */
	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		register_earcrx_callback(hpd_callback);
		return 0;
#endif
	}

	if (!tx_aud)
		return -EINVAL;

	tx_aud->hpd_callback = hpd_callback;
	tx_comm = (struct hdmitx_common *)tx_aud->inst_data;

	if (hpd_callback && tx_aud->get_connector_hpd_st &&
		tx_aud->get_connector_hpd_st(tx_comm))
		hpd_callback(true);

	return 0;
}
EXPORT_SYMBOL(meson_tx_register_earc_hpd_cb);

int meson_tx_unregister_earc_hpd_cb(int id)
{
	struct meson_tx_audio *tx_aud0 = meson_tx_get_audio_tx(id);

	/* only valid for CONN_HDMITX_AUDIO */
	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		unregister_earcrx_callback();
		return 0;
#endif
	}

	if (!tx_aud0)
		return -1;

	tx_aud0->hpd_callback = NULL;
	return 0;
}
EXPORT_SYMBOL(meson_tx_unregister_earc_hpd_cb);

int meson_tx_set_audio_mode(int id, unsigned long cmd, void *param)
{
	struct meson_tx_audio_ops *tx_aud = meson_tx_get_audio_ops(id);

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		aout_notifier_call_chain(cmd, param);
		return 0;
#endif
	}

	if (tx_aud && tx_aud->set_audio_mode) {
		tx_aud->set_audio_mode(id, cmd, param);
		return 0;
	}
	return -1;
}
EXPORT_SYMBOL(meson_tx_set_audio_mode);

void meson_tx_mute_audio(int id, unsigned int mute)
{
	struct meson_tx_audio_ops *tx_aud = meson_tx_get_audio_ops(id);

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		hdmitx_ext_set_audio_output(mute);
		return;
#endif
	}

	if (tx_aud && tx_aud->mute_audio)
		tx_aud->mute_audio(id, mute);
}
EXPORT_SYMBOL(meson_tx_mute_audio);

int meson_tx_get_audio_status(int id)
{
	int ret = -1;
	struct meson_tx_audio_ops *tx_aud = meson_tx_get_audio_ops(id);

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return hdmitx_ext_get_audio_status();
#endif
	}

	if (tx_aud && tx_aud->get_audio_status) {
		ret = tx_aud->get_audio_status(id);
		return ret;
	}

	return -1;
}
EXPORT_SYMBOL(meson_tx_get_audio_status);

void meson_tx_earc_hpd_process(int id)
{
	struct meson_tx_audio_ops *tx_aud = meson_tx_get_audio_ops(id);

	if (id == CONN_HDMITX_AUDIO) {
#ifdef CONFIG_AMLOGIC_HDMITX_DRIVER
		return hdmitx_ext_plugin_handler();
#endif
	}

	if (tx_aud && tx_aud->earc_hpd_process)
		tx_aud->earc_hpd_process(id);
}
EXPORT_SYMBOL(meson_tx_earc_hpd_process);
