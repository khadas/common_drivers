/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __HDCPTX_TEE_COMM_IF_H__
#define __HDCPTX_TEE_COMM_IF_H__

#include <drm/amlogic/meson_connector_dev.h>
#include <linux/poll.h>

/* interface for tee/hdcp_tx22 service to interact with dptx/hdmitx hdcp */
struct hdcptx_tee_comm_ops {
	/* notify hdcptx key load ready information to all connectors */
	void (*hdcptx_key_load_response)(void *inst_data);
	/* check hdcptx key is valid or not */
	int (*hdcptx_key_validate)(void *inst_data, u32 key_type);
	/* hdmitx20/hdcptx respond to hdcp_tx22 daemon load ready */
	void (*hdcptx_daemon_load_response)(void *inst_data);
	/* hdmitx20 hdcp_tx22 daemon get hdcp state */
	int (*hdcptx_daemon_get_hdcp_state)(void *inst_data);
	/* for hdmitx20 hdcp_tx22 poll if there's hdcp state change */
	unsigned int (*hdcptx_daemon_poll_hdcp)(void *inst_data,
		struct file *file, poll_table *wait);
};

struct hdcptx_tee_comm_dev {
	struct list_head conn_list;
	struct hdcptx_tee_comm_ops *ops;
	void *inst_data;
	/* hdcptx_connector_id */
	u32 id;
};

/* dptx/hdmitx hdcp instance register tee communication interface */
int hdcptx_tee_comm_inst_reg(struct hdcptx_tee_comm_dev *hdcptx_tee_dev);
void hdcptx_tee_comm_inst_unreg(struct hdcptx_tee_comm_dev *hdcptx_tee_dev);

#endif
