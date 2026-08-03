// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/printk.h>
#include <linux/pinctrl/devinfo.h>
#include "hdmitx_reg_ops.h"
#include "hdmitx_txlx_reg.h"
#include "hdmitx_hw.h"

unsigned int hdmitx_get_format_txlx(struct hdmitx_hw_common *hw_comm)
{
	return hd_read_reg(hw_comm, P_ISA_DEBUG_REG0);
}

void hdmitx_set_format_txlx(struct hdmitx_hw_common *hw_comm, unsigned int val)
{
	return hd_write_reg(hw_comm, P_ISA_DEBUG_REG0, val);
}

/*
 * hdmitx apb reset
 * P_RESET0_REGISTER bit19 : hdmitx capb
 * P_RESET2_REGISTER bit15 : hdmi system reset
 * P_RESET2_REGISTER bit2 : hdmi tx
 */
void hdmitx_sys_reset_txlx(struct hdmitx_hw_common *hw_comm)
{
	hd_set_reg_bits(hw_comm, P_RESET0_REGISTER, 1, 19, 1);
	hd_set_reg_bits(hw_comm, P_RESET2_REGISTER, 1, 15, 1);
	hd_set_reg_bits(hw_comm, P_RESET2_REGISTER, 1,  2, 1);
}

/*
 * NAME		PAD		PINMUX		GPIO
 * HPD		GPIOH_1		reg0[23]	GPIO1[21]
 * SCL		GPIOH_2		reg0[22]	GPIO1[22[
 * SDA		GPIOH_3		reg0[21]	GPIO1[23]
 */

int hdmitx_hpd_hw_op_txlx(struct hdmitx_hw_common *hw_comm, enum hpd_op cmd)
{
	int ret = 0;

	struct hdmitx20_dev *hdev = get_hdmitx20_device();

	if (!(hdev->tx_comm.pdev)) {
		HDMITX_INFO("exit for null device of hdmitx!\n");
		return -ENODEV;
	}

	if (!(hdev->tx_comm.pdev->pins)) {
		HDMITX_INFO("exit for null pins of hdmitx device!\n");
		return -ENODEV;
	}

	if (!(hdev->tx_comm.pdev->pins->p)) {
		HDMITX_INFO("exit for null pinctrl of hdmitx device pins!\n");
		return -ENODEV;
	}

	switch (cmd) {
	case HPD_INIT_DISABLE_PULLUP:
		break;
	case HPD_INIT_SET_FILTER:
		hdmitx_wr_reg(hw_comm, HDMITX_TOP_HPD_FILTER,
			      ((0xa << 12) | (0xa0 << 0)));
		break;
	case HPD_IS_HPD_MUXED:
		ret = 1;
		break;
	case HPD_MUX_HPD:
		pinctrl_select_state(hdev->tx_comm.pdev->pins->p,
				     hdev->tx_comm.pinctrl_hpd);
		break;
	case HPD_UNMUX_HPD:
		break;
	case HPD_READ_HPD_GPIO:
		ret = hdmitx_rd_reg(hw_comm, HDMITX_DWC_PHY_STAT0) & (1 << 1);
		break;
	default:
		HDMITX_ERROR("error hpd cmd %d\n", cmd);
		break;
	}
	return ret;
}

int read_hpd_gpio_txlx(struct hdmitx_hw_common *hw_comm)
{
	return hdmitx_rd_reg(hw_comm, HDMITX_DWC_PHY_STAT0) & (1 << 1);
}

int hdmitx_ddc_hw_op_txlx(struct hdmitx_hw_common *hw_comm, enum ddc_op cmd)
{
	int ret = 0;
	struct hdmitx20_dev *hdev = get_hdmitx20_device();

	if (!(hdev->tx_comm.pdev)) {
		HDMITX_INFO("exit for null device of hdmitx!\n");
		return -ENODEV;
	}

	if (!(hdev->tx_comm.pdev->pins)) {
		HDMITX_INFO("exit for null pins of hdmitx device!\n");
		return -ENODEV;
	}

	if (!(hdev->tx_comm.pdev->pins->p)) {
		HDMITX_INFO("exit for null pinctrl of hdmitx device pins!\n");
		return -ENODEV;
	}

	switch (cmd) {
	case DDC_INIT_DISABLE_PULL_UP_DN:
		break;
	case DDC_MUX_DDC:
		pinctrl_select_state(hdev->tx_comm.pdev->pins->p,
				     hdev->tx_comm.pinctrl_ddc);
		break;
	default:
		HDMITX_ERROR("error ddc cmd %d\n", cmd);
	}
	return ret;
}
