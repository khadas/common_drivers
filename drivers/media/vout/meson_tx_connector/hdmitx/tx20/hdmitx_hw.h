/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __HDMI_TX20_HW_H
#define __HDMI_TX20_HW_H

#include <linux/wait.h>
#include <linux/clk.h>
#include <linux/cdev.h>
#include <linux/clk-provider.h>
#include <linux/device.h>
#include <linux/pinctrl/consumer.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/vrr/vrr.h>
#include <drm/amlogic/meson_connector_dev.h>
#include <linux/miscdevice.h>
#include <linux/amlogic/media/vout/meson_tx_connector/hdmitx_common/hdmitx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/hdmitx_common/hdmitx_hw_common.h>
#include <linux/amlogic/media/vout/hdmi_tx_repeater.h>
#include <linux/amlogic/media/vout/meson_tx_connector/hdmitx_common/hdmitx_types.h>
#include "../hdmitx_log.h"
#include "hdmitx_ddc.h"
#include "hdmitx_reg.h"

struct hdmitx20_hw {
	struct hdmitx_hw_common *base;
};

struct hdmitx20_dev {
	struct hdmitx_common tx_comm;
	struct hdmitx_hw_common hw_comm;

	struct hdmitx20_hw tx20_hw;
	unsigned char hdcp_max_exceed_state;
	unsigned int hdcp_max_exceed_cnt;
	unsigned int max_exceed;
	struct timer_list hdcp_timer;

	int hdcp_hpd_stick;	/* 1 not init & reset at plugout */
	struct delayed_work work_do_hdcp;
};

struct hdmitx20_hw *get_hdmitx20_hw_instance(void);
struct hdmitx20_dev *get_hdmitx20_device(void);

int hdmitx_hdcp_opr(struct hdmitx_hw_common *hw_comm, unsigned int val);

int hdmitx_hpd_hw_op(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd);

int hdmitx_hpd_hw_op_gxbb(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd);
int read_hpd_gpio_gxbb(struct hdmitx_hw_common *hw_comm);
int hdmitx_ddc_hw_op_gxbb(struct hdmitx_hw_common *hw_comm, enum ddc_op cmd);

int hdmitx_hpd_hw_op_gxtvbb(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd);
int read_hpd_gpio_gxtvbb(struct hdmitx_hw_common *hw_comm);
int hdmitx_ddc_hw_op_gxtvbb(struct hdmitx_hw_common *hw_comm, enum ddc_op cmd);

int hdmitx_hpd_hw_op_gxl(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd);
int read_hpd_gpio_gxl(struct hdmitx_hw_common *hw_comm);
int hdmitx_ddc_hw_op_gxl(struct hdmitx_hw_common *hw_comm, enum ddc_op cmd);
void set_gxl_hpll_clk_out(struct hdmitx_hw_common *hw_comm,
			  unsigned int frac_rate, unsigned int clk);
void set_hpll_sspll_gxl(struct hdmitx_hw_common *hw_comm, enum hdmi_vic vic);
void set_hpll_sspll_g12a(struct hdmitx_hw_common *hw_comm, enum hdmi_vic vic);

void set_hpll_od1_gxl(struct hdmitx_hw_common *hw_comm, unsigned int div);
void set_hpll_od2_gxl(struct hdmitx_hw_common *hw_comm, unsigned int div);
void set_hpll_od3_gxl(struct hdmitx_hw_common *hw_comm, unsigned int div);

void set_g12a_hpll_clk_out(struct hdmitx_hw_common *hw_comm, unsigned int frac_rate,
			   unsigned int clk);
void set_hpll_od1_g12a(struct hdmitx_hw_common *hw_comm, unsigned int div);
void set_hpll_od2_g12a(struct hdmitx_hw_common *hw_comm, unsigned int div);
void set_hpll_od3_g12a(struct hdmitx_hw_common *hw_comm, unsigned int div);
int hdmitx_hpd_hw_op_g12a(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd);

int read_hpd_gpio_txlx(struct hdmitx_hw_common *hw_comm);
int hdmitx_hpd_hw_op_txlx(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd);
int hdmitx_ddc_hw_op_txlx(struct hdmitx_hw_common *hw_comm, enum ddc_op cmd);
unsigned int hdmitx_get_format_txlx(struct hdmitx_hw_common *hw_comm);
void hdmitx_set_format_txlx(struct hdmitx_hw_common *hw_comm, unsigned int val);
void hdmitx_sys_reset_txlx(struct hdmitx_hw_common *hw_comm);

void hdmitx_phy_band_gap_en_tm2(struct hdmitx_hw_common *hw_comm);
void hdmitx_phy_band_gap_en_g12(struct hdmitx_hw_common *hw_comm);
void hdmitx_phy_band_gap_en_sc2(struct hdmitx_hw_common *hw_comm);

void set_phy_by_mode_g12(struct hdmitx_hw_common *hw_comm, unsigned int mode);
void set_phy_by_mode_tm2(struct hdmitx_hw_common *hw_comm, unsigned int mode);
void set_phy_by_mode_sm1(struct hdmitx_hw_common *hw_comm, unsigned int mode);
void set_phy_by_mode_sc2(struct hdmitx_hw_common *hw_comm, unsigned int mode);
void set_phy_by_mode_gxl(struct hdmitx_hw_common *hw_comm, unsigned int mode);
void set_phy_by_mode_gxbb(struct hdmitx_hw_common *hw_comm, unsigned int mode);

void hdmitx_sys_reset_sc2(struct hdmitx_hw_common *hw_comm);

void set_sc2_hpll_clk_out(struct hdmitx_hw_common *hw_comm, unsigned int frac_rate,
			  unsigned int clk);
void set_hpll_od1_sc2(struct hdmitx_hw_common *hw_comm, unsigned int div);
void set_hpll_od2_sc2(struct hdmitx_hw_common *hw_comm, unsigned int div);
void set_hpll_od3_sc2(struct hdmitx_hw_common *hw_comm, unsigned int div);

void set_hpll_sspll_sc2(struct hdmitx_hw_common *hw_comm, enum hdmi_vic vic);

/* if 4k can support Y420, return 1.
 * when current cs == 420, and vic can support 420,
 * current output is 4k420 mode.
 */
bool is_hdmi4k_support_420(enum hdmi_vic vic);

void set_vmode_enc_hw(struct hdmitx20_dev *hdev);
#endif
