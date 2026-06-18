/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _MESON_TYPEC_CTRL_H__
#define _MESON_TYPEC_CTRL_H__

#if IS_ENABLED(CONFIG_ANDROID_VENDOR_HOOKS)
int __init tcpm_trace_bridge_init(void);
void __exit tcpm_trace_bridge_exit(void);
#else
static inline int __init tcpm_trace_bridge_init(void)
{
	return 0;
}

static inline void __exit tcpm_trace_bridge_exit(void)
{
}
#endif

#if IS_ENABLED(CONFIG_TYPEC_AW35615_WHOLE)
int __init meson_typec_aw35615_init(void);
void __exit meson_typec_aw35615_exit(void);
#else
static inline int __init meson_typec_aw35615_init(void)
{
	return 0;
}

static inline void __exit meson_typec_aw35615_exit(void)
{
}
#endif

#if IS_ENABLED(CONFIG_TYPEC_AW35615_TCPM)
int __init meson_typec_tcpci_aw35615_init(void);
void __exit meson_typec_tcpci_aw35615_exit(void);
#else
static inline int __init meson_typec_tcpci_aw35615_init(void)
{
	return 0;
}

static inline void __exit meson_typec_tcpci_aw35615_exit(void)
{
}
#endif

#if IS_ENABLED(CONFIG_TYPEC_HUSB311)
int __init meson_typec_husb311_init(void);
void __exit meson_typec_husb311_exit(void);
#else
static inline int __init meson_typec_husb311_init(void)
{
	return 0;
}

static inline void __exit meson_typec_husb311_exit(void)
{
}
#endif

#endif /* _MESON_TYPEC_CTRL_H__ */
