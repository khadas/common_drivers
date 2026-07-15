/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __HDMITX_H
#define __HDMITX_H

/* for notify to cec/hdmirx */
#define HDMITX_PLUG             1
#define HDMITX_UNPLUG           2
#define HDMITX_PHY_ADDR_VALID   3
#define HDMITX_KSVLIST          4
#define DTS_HD_TYPE_MASK        0xff00

/* Source Physical Address */
struct vsdb_phyaddr {
	unsigned char a:4;
	unsigned char b:4;
	unsigned char c:4;
	unsigned char d:4;
	unsigned char valid;
};

/*
 * HDMI TX output enable, such as ACRPacket/AudInfo/AudSample
 * enable: 1, normal output; 0: disable output
 */
void hdmitx_ext_set_audio_output(int enable);

/*
 * return Audio output status
 * 1: normal output status; 0: output disabled
 */
int hdmitx_ext_get_audio_status(void);

/* for eARC audio call */
void hdmitx_ext_plugin_handler(void);

/* cec and hdmirx */
int hdmitx_ext_get_hpd_state(void);
struct vsdb_phyaddr *hdmitx_get_phy_addr(void);
int hdmitx_event_notifier_regist(struct notifier_block *nb);
int hdmitx_event_notifier_unregist(struct notifier_block *nb);

/* amdv */
void setup_attr(const char *buf);

#endif
