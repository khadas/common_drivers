// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/mm.h>
#include <linux/sched.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/dma-mapping.h>
#include <linux/delay.h>
#include <linux/of_gpio.h>
#include <linux/amlogic/usbtype.h>
#include <linux/reset.h>
#include <linux/platform_device.h>
#include <linux/amlogic/usb-v2.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>

#include "dwc_otg_cil.h"
#include "dwc_otg_core_if.h"
#include "dwc_otg_pcd.h"
#include "../../bc/amlogic-bc.h"
#include "../../cc/amlogic-cc.h"
#include "../phy_meson_usb/phy-meson-usb.h"

/*
 * M chip USB clock setting
 */

struct clk_reset {
	struct clk *usb_reset_usb_general;
	struct clk *usb_reset_usb;
	struct clk *usb_reset_usb_to_ddr;
};

struct clk_reset p_clk_reset[4];

static void set_device_mode_v2(struct platform_device *pdev,
				unsigned long reg_addr, int controller_type)
{
	struct u2p_aml_regs_v2 u2p_aml_regs;
	struct usb_aml_regs_v2 usb_aml_regs;
	union u2p_r0_v2 reg0;
	union usb_r0_v2 r0 = {.d32 = 0};
	union usb_r1_v2 r1 = {.d32 = 0};
	union usb_r4_v2 r4 = {.d32 = 0};

	force_disable_xhci_port_a();

	u2p_aml_regs.u2p_r_v2[0] = (void __iomem	*)
				((unsigned long)reg_addr + PHY_REGISTER_SIZE);
	usb_aml_regs.usb_r_v2[0] = (void __iomem *)
				((unsigned long)reg_addr + 4 * PHY_REGISTER_SIZE
				+ 4 * 0);
	usb_aml_regs.usb_r_v2[1] = (void __iomem *)
				((unsigned long)reg_addr + 4 * PHY_REGISTER_SIZE
				+ 4 * 1);
	usb_aml_regs.usb_r_v2[4] = (void __iomem *)
				((unsigned long)reg_addr + 4 * PHY_REGISTER_SIZE
				+ 4 * 4);
	r0.d32 = readl(usb_aml_regs.usb_r_v2[0]);
	r0.b.u2d_act = 1;
	r0.b.u2d_ss_scaledown_mode = 0;
	writel(r0.d32, usb_aml_regs.usb_r_v2[0]);

	r4.d32 = readl(usb_aml_regs.usb_r_v2[4]);
	r4.b.p21_SLEEPM0 = 0x1;
	writel(r4.d32, usb_aml_regs.usb_r_v2[4]);

	if (controller_type != USB_OTG) {
		r1.d32 = readl(usb_aml_regs.usb_r_v2[1]);
		r1.b.u3h_host_u2_port_disable = 0x2;
		writel(r1.d32, usb_aml_regs.usb_r_v2[1]);
	}

	reg0.d32 = readl(u2p_aml_regs.u2p_r_v2[0]);
	reg0.b.host_device = 0;
	reg0.b.POR = 0;
	writel(reg0.d32, u2p_aml_regs.u2p_r_v2[0]);

	amlogic_bc_init();
	amlogic_cc_init();
}

int clk_enable_usb_v2(struct platform_device *pdev,
			const char *s_clock_name, unsigned long usb_peri_reg,
			int controller_type, bool phy_cfg)
{
	struct clk *usb_reset;

	usb_reset = devm_clk_get(&pdev->dev, "usb_general");
	clk_prepare_enable(usb_reset);
	p_clk_reset[pdev->id].usb_reset_usb_general = usb_reset;
	usb_reset = devm_clk_get(&pdev->dev, "usb1");
	clk_prepare_enable(usb_reset);
	p_clk_reset[pdev->id].usb_reset_usb_to_ddr = usb_reset;
	if (phy_cfg)
		set_device_mode_v2(pdev, usb_peri_reg, controller_type);
	return 0;
}

void clk_disable_usb_v2(struct platform_device *pdev,
				const char *s_clock_name,
				unsigned long usb_peri_reg)
{
	struct clk *usb_reset;

	usb_reset = p_clk_reset[pdev->id].usb_reset_usb_general;
	clk_disable_unprepare(usb_reset);
	usb_reset = p_clk_reset[pdev->id].usb_reset_usb_to_ddr;
	clk_disable_unprepare(usb_reset);
}

int clk_resume_usb_v2(struct platform_device *pdev,
			const char *s_clock_name,
			unsigned long usb_peri_reg)
{
	struct clk *usb_reset;

	if (pdev->id == 0) {
		usb_reset = p_clk_reset[pdev->id].usb_reset_usb_general;
		clk_prepare_enable(usb_reset);
		usb_reset = p_clk_reset[pdev->id].usb_reset_usb_to_ddr;
		clk_prepare_enable(usb_reset);
	} else if (pdev->id == 1) {
		usb_reset = p_clk_reset[pdev->id].usb_reset_usb_general;
		clk_prepare_enable(usb_reset);
		usb_reset = p_clk_reset[pdev->id].usb_reset_usb_to_ddr;
		clk_prepare_enable(usb_reset);
	} else {
		dev_err(&pdev->dev, "bad usb clk name.\n");
		return -1;
	}

	dmb(4);

	return 0;
}

int clk_enable_usb(struct platform_device *pdev, const char *s_clock_name,
		unsigned long usb_peri_reg, const char *cpu_type,
		int controller_type, bool phy_cfg)
{
	int ret = 0;

	if (!pdev)
		return -1;

	if (!strcmp(cpu_type, V2))
		ret = clk_enable_usb_v2(pdev,
				s_clock_name, usb_peri_reg, controller_type, phy_cfg);

	/*add other cpu type's usb clock enable*/

	return ret;
}
EXPORT_SYMBOL(clk_enable_usb);

int clk_disable_usb(struct platform_device *pdev, const char *s_clock_name,
		unsigned long usb_peri_reg,
		const char *cpu_type)
{
	if (!pdev)
		return -1;

	if (!strcmp(cpu_type, V2))
		clk_disable_usb_v2(pdev,
			s_clock_name, usb_peri_reg);

	dmb(4);
	return 0;
}
EXPORT_SYMBOL(clk_disable_usb);

int clk_resume_usb(struct platform_device *pdev, const char *s_clock_name,
		unsigned long usb_peri_reg,
		const char *cpu_type)
{
	int ret = 0;

	if (!pdev)
		return -1;

	if (!strcmp(cpu_type, V2))
		ret = clk_resume_usb_v2(pdev,
			s_clock_name, usb_peri_reg);

	/*add other cpu type's usb clock enable*/

	return ret;
}
EXPORT_SYMBOL(clk_resume_usb);

int clk_suspend_usb(struct platform_device *pdev, const char *s_clock_name,
		unsigned long usb_peri_reg,
		const char *cpu_type)
{
	if (!pdev)
		return -1;

	if (!strcmp(cpu_type, V2))
		clk_disable_usb_v2(pdev,
			s_clock_name, usb_peri_reg);

	dmb(4);
	return 0;
}
EXPORT_SYMBOL(clk_suspend_usb);

int dwc_otg_phy_get_mode(dwc_otg_core_if_t *core_if)
{
	int ret = 0;

	if (core_if->phy_port) {
		ret = phy_validate(core_if->phy_port, PHY_MODE_USB_DEVICE, 0, NULL);
	} else if (core_if->phy_interface != 1) {
		if (core_if->phy_otg == 1)
			ret = aml_new_otg_get_mode();
		else
			ret = aml_new_usb_get_mode();
	}

	return ret;
}

void dwc_otg_phy_tuning(dwc_otg_core_if_t *core_if, int tune)
{
	struct meson_uphy_configure_opts opts;

	if (core_if->phy_port) {
		opts.cfg_tune = 1;
		opts.tune = 1;
		/* phy_configure might sleep. */
		if (core_if->phy_port->ops && core_if->phy_port->ops->configure)
			core_if->phy_port->ops->configure(core_if->phy_port,
					(union phy_configure_opts *)(void *)&opts);
	} else {
		set_usb_phy_device_tuning(1, tune);
	}
}

void dwc_otg_phy_register_notifier(dwc_otg_device_t *otg_dev)
{
	if (!otg_dev->core_if)
		return;
	otg_dev->nb.notifier_call = dwc_usb_change;
	if (otg_dev->core_if->phy_port) {
#ifdef CONFIG_MESON_USBPHY
		meson_uphy_rtmux_otg_register_notifier(&otg_dev->nb);
#endif
	} else if (otg_dev->core_if->phy_interface != 1) {
#ifdef CONFIG_AMLOGIC_USB3PHY
		if (otg_dev->core_if->phy_otg == 1)
			aml_new_otg_register_notifier(&otg_dev->nb);
		else
			aml_new_usb_v2_register_notifier(&otg_dev->nb);
#endif
	}
};

void dwc_otg_phy_unregister_notifier(dwc_otg_device_t *otg_dev)
{
	if (!otg_dev->core_if)
		return;
	if (otg_dev->core_if->phy_port) {
#ifdef CONFIG_MESON_USBPHY
		meson_uphy_rtmux_otg_unregister_notifier(&otg_dev->nb);
#endif
	} else if (otg_dev->core_if->phy_interface != 1) {
#ifdef CONFIG_AMLOGIC_USB3PHY
		if (otg_dev->core_if->phy_otg == 1)
			aml_new_otg_unregister_notifier(&otg_dev->nb);
		else
			aml_new_usb_v2_unregister_notifier(&otg_dev->nb);
#endif
	}
};

