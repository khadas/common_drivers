/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __HDMITX_HW_HDCP_H__
#define __HDMITX_HW_HDCP_H__

/* below functions are related to struct hdcptx_api and use hdcptx_common */
void hdmitx_hdcp14_loadkey_pre(struct hdcptx_common *hdcptx_common);
u16 hdcptx1_get_prime_ri(struct hdcptx_common *hdcptx_common);
void hdcptx1_ds_bksv_read(struct hdcptx_common *hdcptx_common, u8 *p_bksv, u8 ksv_bytes);
bool get_hdcptx_lstore(struct hdcptx_common *hdcptx_comm, int hdcp_type);
bool get_hdcptx_result(struct hdcptx_common *hdcptx_comm, int hdcp_type);
bool hdcptx22_topo_ctrl(struct hdcptx_common *hdcptx_comm, int cmd, int topo_type);
int hdcptx_get_hdcprx_ver(struct hdcptx_common *hdcptx_comm);
void hdcptx1_ds_an_read(struct hdcptx_common *hdcptx_comm, u8 *p_an, u8 an_bytes);
void hdcptx1_ds_aksv_read(struct hdcptx_common *hdcptx_comm, u8 *p_aksv, u8 ksv_bytes);
void hdcptx1_bstatus_get(struct hdcptx_common *hdcptx_comm, u8 *p_ds_bstatus);

/* below functions are internal api and use hdmitx_hw_common */
void hdcptx2_nostrdkm_force(struct hdmitx_hw_common *hw_comm, bool en);
bool hdcptx_ddc_check_busy(struct hdmitx_hw_common *hw_comm);
void hdcptx_init_reg(struct hdmitx_hw_common *hw_comm);
u8 hdcptx1_ds_cap_status_get(struct hdmitx_hw_common *hw_comm);
u8 hdcptx1_ksv_v_get(struct hdmitx_hw_common *hw_comm);
void hdcptx1_query_aksv(struct hdmitx_hw_common *hw_comm, struct hdcp_ksv_t *p_val);
void hdcptx1_protection_enable(struct hdmitx_hw_common *hw_comm, bool en);
void hdcptx1_intermed_ri_check_enable(struct hdmitx_hw_common *hw_comm, bool en);
void hdcptx1_encryption_update(struct hdmitx_hw_common *hw_comm, bool en);
void hdcptx1_auth_start(struct hdmitx_hw_common *hw_comm);
void hdcptx1_auth_stop(struct hdmitx_hw_common *hw_comm);
bool hdcptx1_auth_done_status(struct hdmitx_hw_common *hw_comm);
u8 hdcptx1_copp_status_get(struct hdmitx_hw_common *hw_comm);
void hdcptx1_bcaps_get(struct hdmitx_hw_common *hw_comm, u8 *p_bcaps_status);
bool hdcptx1_ds_rptr_capability(struct hdmitx_hw_common *hw_comm);
void hdcptx1_get_ds_ksvlists(struct hdmitx_hw_common *hw_comm, u8 **p_ksv, u8 count);
bool hdcptx1_load_key(struct hdmitx_hw_common *hw_comm);

bool hdcptx2_ds_rptr_capability(struct hdmitx_hw_common *hw_comm);
void hdcptx2_encryption_update(struct hdmitx_hw_common *hw_comm, bool en);
void hdcptx2_csm_send(struct hdmitx_hw_common *hw_comm, struct hdcp_csm_t *csm_msg);
void hdcptx2_rpt_smng_xfer_start(struct hdmitx_hw_common *hw_comm);
bool hdcptx2_auth_done_status(struct hdmitx_hw_common *hw_comm);
void hdcptx2_auth_stop(struct hdmitx_hw_common *hw_comm);
void hdcptx2_reauth_send(struct hdmitx_hw_common *hw_comm);
u8 hdcptx2_topology_get(struct hdmitx_hw_common *hw_comm);
u8 hdcptx2_rpt_dev_cnt_get(struct hdmitx_hw_common *hw_comm);
u8 hdcptx2_rpt_depth_get(struct hdmitx_hw_common *hw_comm);
void hdcptx2_ds_rpt_rcvid_list_read(struct hdmitx_hw_common *hw_comm, u8 *p_rpt_rcv_id,
				    u8 dev_count, u8 bytes_to_read);
void hdcptx2_ds_rcv_id_read(struct hdmitx_hw_common *hw_comm, u8 *p_rcv_id);
void hdcptx2_src_auth_start(struct hdmitx_hw_common *hw_comm, u8 content_type);
u8 hdcp2x_get_state_st(struct hdmitx_hw_common *hw_comm);
void hdcptx_en_aes_dual_pipe(struct hdmitx_hw_common *hw_comm, bool en);
void hdcptx_ddc_toggle_sw_tpi(struct hdmitx_hw_common *hw_comm);
/* hdcp clk gate related */
void hdmitx21_ctrl_hdcp_gate(struct hdmitx_hw_common *hw_comm, enum amhdmitx_chip_e chip_type,
			     int hdcp_mode, bool en);
u32 hdmitx21_get_gate_status(struct hdmitx_hw_common *hw_comm);

#endif
