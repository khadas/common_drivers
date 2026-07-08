/*
 * Copyright (C) 2019-2024 Amlogic, Inc. All rights reserved.
 *
 * All information contained herein is Amlogic confidential.
 *
 * This software is provided to you pursuant to Software License Agreement
 * (SLA) with Amlogic Inc ("Amlogic"). This software may be used
 * only in accordance with the terms of this agreement.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification is strictly prohibited without prior written permission
 * from Amlogic.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/clk.h>

#include "aml_c4_connection.h"

//#define ENABLE_CLK

#ifdef MODULE
module_param(camera_id, uint, 0664);
MODULE_PARM_DESC(camera_id, "\n choose path\n");
#endif

static int isp_power_on(int index, struct isp_info_t *isp_dev)
{
#ifdef ENABLE_CLK
	int rtn = 0;

	switch (index) {
	case 0:
	case 1:
		clk_set_rate(isp_dev->isp_clk, 400000000);
		break;
	case 2:
	case 3:
		clk_set_rate(isp_dev->isp_clk, 200000000);
		break;
	default:
		dev_err(isp_dev->dev, "Error to set ISP-%d clk rate\n", index);
		break;
	}

	rtn = clk_prepare_enable(isp_dev->isp_clk);
	if (rtn)
		dev_err(isp_dev->dev, "Error to enable isp_clk\n");

	rtn = clk_prepare_enable(isp_dev->csi_clk);
	if (rtn)
		dev_err(isp_dev->dev, "Error to enable csi_clk\n");

	rtn = clk_prepare_enable(isp_dev->dewarp_clk);
	if (rtn)
		dev_err(isp_dev->dev, "Error to enable dewarp_clk\n");

	return rtn;
#else
	return 0;
#endif
}

static void isp_power_off(struct isp_info_t *isp_dev)
{
#ifdef ENABLE_CLK
	clk_disable_unprepare(isp_dev->dewarp_clk);
	clk_disable_unprepare(isp_dev->isp_clk);
	clk_disable_unprepare(isp_dev->csi_clk);
#endif
}

static void __iomem *get_pipeline_info(int index, char *name)
{
	struct device_node *node;
	struct platform_device *pdev;
	struct clk *csi_clk = NULL, *isp_clk = NULL, *dewarp_clk = NULL;
	struct device *dev;
	struct resource *res = NULL;

	node = of_find_node_by_name(NULL, name);
	if (!node) {
		pr_err("control: [%d] of_find_node_by_name(NULL, \"%s\") failed\n", index, name);
		return NULL;
	}

	pdev = of_find_device_by_node(node);
	of_node_put(node);
	if (!pdev) {
		pr_err("control: [%d] of_find_device_by_node(\"%s\") failed (no platform_device)\n",
		       index, name);
		return NULL;
	}

	dev = &pdev->dev;
	dev_info[index].dev = dev;

#ifdef ENABLE_CLK
	csi_clk = devm_clk_get(dev, "mipi_csi_clk");
	if (IS_ERR(csi_clk)) {
		dev_err(dev, "control: [%d] devm_clk_get(mipi_csi_clk) failed: %ld\n",
			index, PTR_ERR(csi_clk));
		return NULL;
	}
	dev_info[index].csi_clk = csi_clk;

	isp_clk = devm_clk_get(dev, "mipi_isp_clk");
	if (IS_ERR(isp_clk)) {
		dev_err(dev, "control: [%d] devm_clk_get(mipi_isp_clk) failed: %ld\n",
			index, PTR_ERR(isp_clk));
		return NULL;
	}
	dev_info[index].isp_clk = isp_clk;

	dewarp_clk = devm_clk_get(dev, "isp_dewarp_clk");
	if (IS_ERR(dewarp_clk)) {
		dev_err(dev, "control: [%d] devm_clk_get(isp_dewarp_clk) failed: %ld\n",
			index, PTR_ERR(dewarp_clk));
		return NULL;
	}
	dev_info[index].dewarp_clk = dewarp_clk;
#endif

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		dev_warn(dev, "control: [%d] platform_get_resource(MEM,0) missing (optional for fixed ioremap)\n",
			 index);

	dev_info[index].isp_base = ioremap(ISP_REG_CORE_BASE, ISP_REG_CORE_LEN);
	if (!dev_info[index].isp_base) {
		dev_err(dev, "control: [%d] ioremap isp core %#lx sz %#x failed\n",
			index, (unsigned long)ISP_REG_CORE_BASE, ISP_REG_CORE_LEN);
		return NULL;
	}

	dev_info[index].disp_base = ioremap(ISP_REG_DISP_BASE, ISP_REG_DISP_LEN);
	if (!dev_info[index].disp_base) {
		dev_err(dev, "control: [%d] ioremap disp %#lx sz %#x failed\n",
			index, (unsigned long)ISP_REG_DISP_BASE, ISP_REG_DISP_LEN);
		return NULL;
	}

	dev_info[index].mipi_base = ioremap(MIPI_BASE_BASE, MIPI_REG_LEN);
	if (!dev_info[index].mipi_base) {
		dev_err(dev, "control: [%d] ioremap mipi %#lx sz %#x failed\n",
			index, (unsigned long)MIPI_BASE_BASE, MIPI_REG_LEN);
		return NULL;
	}

	return dev_info[index].isp_base;
}

static int __init aml_init_connect(void)
{
	int i = 0;
	/* Node *name* in DTS is "isp-virt0" (hyphen), not label "isp_virt0:" */
	char name[32];

	for (i = 0; i < 1; i++) {
		snprintf(name, sizeof(name), "isp-virt%d", i);
		if (!get_pipeline_info(i, name))
			return -EINVAL;
		if (isp_power_on(i, dev_info + i))
			return -EIO;
	}

	if (dev_info[camera_id].isp_base)
		p_hw_base = dev_info[camera_id].isp_base;
	else
		return -EINVAL;

	ctrl_queue_state = 0;
	isp_fw_connections_thread = kthread_run(connection_thread, NULL, "isp_connection");
	if (IS_ERR(isp_fw_connections_thread))
		return PTR_ERR(isp_fw_connections_thread);

	return 0;
}

static void __exit aml_deinit_connect(void)
{
	int i = 0;

	ctrl_queue_state = 1;
	if (isp_fw_connections_thread) {
		kthread_stop(isp_fw_connections_thread);
		isp_fw_connections_thread = NULL;
	}

	for (i = 0; i < 1; i++) {
		if (dev_info[i].isp_base) {
			iounmap(dev_info[i].isp_base);
			dev_info[i].isp_base = NULL;
		}
		if (dev_info[i].disp_base) {
			iounmap(dev_info[i].disp_base);
			dev_info[i].disp_base = NULL;
		}
		if (dev_info[i].mipi_base) {
			iounmap(dev_info[i].mipi_base);
			dev_info[i].mipi_base = NULL;
		}
		isp_power_off(dev_info + i);
	}

	p_hw_base = NULL;
}

module_init(aml_init_connect);
module_exit(aml_deinit_connect);

MODULE_AUTHOR("Amlogic");
MODULE_DESCRIPTION("Amlogic ISP tuning driver (C4 init)");
/* Must match include/linux/license.h (GPL-2.0-only is not whitelisted for EXPORT_SYMBOL_GPL) */
MODULE_LICENSE("GPL v2");
MODULE_VERSION("1.0");
