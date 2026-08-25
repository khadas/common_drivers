/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __TVIN_DECODER_H
#define __TVIN_DECODER_H

/* Standard Linux Headers */
#include <linux/list.h>

/* Amlogic Headers */
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/frame_provider/tvin/tvin.h>

/* Local Headers */
#include "tvin_global.h"

struct tvin_frontend_s;

struct tvin_decoder_ops_s {
	/*
	 * check whether the port is supported.
	 * return 0 if not supported, return other if supported.
	 */
	struct module *owner;
	int (*support)(struct tvin_frontend_s *fe, enum tvin_port_e port);
	int (*open)(struct tvin_frontend_s *fe, enum tvin_port_e port,
		enum tvin_port_type_e port_type);
	void (*start)(struct tvin_frontend_s *fe, enum tvin_sig_fmt_e fmt,
		enum tvin_port_type_e port_type);
	void (*stop)(struct tvin_frontend_s *fe, enum tvin_port_e port,
		enum tvin_port_type_e port_type);
	void (*close)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	int (*decode_isr)(struct tvin_frontend_s *fe, unsigned int hcnt64,
		enum tvin_port_type_e port_type);
	int (*callmaster_det)(enum tvin_port_e port,
			      struct tvin_frontend_s *fe);
	int (*ioctl)(struct tvin_frontend_s *fe, void *args);
	int (*decode_tsk)(struct tvin_frontend_s *fe);
};

struct tvin_state_machine_ops_s {
	bool (*nosig)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	bool (*fmt_changed)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	enum tvin_sig_fmt_e (*get_fmt)(struct tvin_frontend_s *fe,
				       enum tvin_port_type_e port_type);
	void (*fmt_config)(struct tvin_frontend_s *fe);
	bool (*adc_cal)(struct tvin_frontend_s *fe);
	bool (*pll_lock)(struct tvin_frontend_s *fe);
	void (*get_sig_property)(struct tvin_frontend_s *fe,
				 struct tvin_sig_property_s *prop,
				 enum tvin_port_type_e port_type);
	void (*get_spd_info)(struct tvin_frontend_s *fe,
				 struct tvin_sig_property_s *prop, enum tvin_port_type_e port_type);
	void (*get_hdr_info)(struct tvin_frontend_s *fe,
				 struct tvin_sig_property_s *prop, enum tvin_port_type_e port_type);
	void (*vga_set_param)(struct tvafe_vga_parm_s *vga_parm,
			      struct tvin_frontend_s *fe);
	void (*vga_get_param)(struct tvafe_vga_parm_s *vga_parm,
			      struct tvin_frontend_s *fe);
	bool (*check_frame_skip)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	bool (*get_secam_phase)(struct tvin_frontend_s *fe);
	bool (*hdmi_dv_config)(bool en, struct tvin_frontend_s *fe,
		enum tvin_port_type_e port_type);
	bool (*hdmi_clr_vsync)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	bool (*vdin_set_property)(struct tvin_frontend_s *fe);
	void (*frontend_clr_value)(struct tvin_frontend_s *fe);
	void (*hdmi_reset_pcs)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	void (*hdmi_de_hactive)(bool en, struct tvin_frontend_s *fe,
		enum tvin_port_type_e port_type);
	void (*hdmi_de_vactive)(bool en, struct tvin_frontend_s *fe,
		enum tvin_port_type_e port_type);
	bool (*hdmi_clr_pkts)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
	bool (*hdmi_is_xbox_dev)(struct tvin_frontend_s *fe, enum tvin_port_type_e port_type);
};

struct tvin_frontend_s {
	int index; /* support multi-frontend of same decoder */
	char name[15]; /* just name of frontend, not port name or format name */
	int port; /* current port */
	struct tvin_decoder_ops_s *dec_ops;
	struct tvin_state_machine_ops_s *sm_ops;
	unsigned int flag;
	void *private_data;
	unsigned int reserved;
	struct list_head list;
};

enum hdmi_pkt_type_e {
	PKT_TYPE_SPD = 0x83,
	PKT_TYPE_DRM = 0x87,
	PKT_TYPE_OTHER,
};

#define VDIN_FRONTEND_IDX	0x10
#if IS_ENABLED(CONFIG_AMLOGIC_TVIN_USE_DEBUG_FILE)
int tvin_df_write(struct debug_file *df, void *buf,
	unsigned int want_size);
#endif
int tvin_frontend_init(struct tvin_frontend_s *fe,
		       struct tvin_decoder_ops_s *dec_ops,
		       struct tvin_state_machine_ops_s *sm_ops, int index);
int tvin_reg_frontend(struct tvin_frontend_s *fe);
void tvin_unreg_frontend(struct tvin_frontend_s *fe);
struct tvin_frontend_s *tvin_get_frontend(enum tvin_port_e port, int index);
struct tvin_decoder_ops_s *tvin_get_fe_ops(enum tvin_port_e port, int index);
struct tvin_state_machine_ops_s *tvin_get_sm_ops(enum tvin_port_e port,
						 int index);
void tvin_notify_vdin_skip_frame(unsigned int drop_num,  enum tvin_port_type_e port_type);
void tvin_update_vdin_prop(u8 port_type, u8 pkt_type);
bool tvin_get_game_mode_status(u8 port_type);
void viuin_select_loopback_path(void);
void viuin_clear_loopback_path(void);
void viu_check_pixel_clock(bool en);
void dsc_dec_en(bool on_off, struct hdmi_dsc_pps_data_s *pps_data);
void __weak dsc_dec_en(bool on_off, struct hdmi_dsc_pps_data_s *pps_data)
{
}

#endif
