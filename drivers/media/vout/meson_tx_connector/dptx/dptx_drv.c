// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/component.h>
#include <linux/vmalloc.h>
#include <linux/of_address.h>
#include <linux/notifier.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_audio.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_log.h>
#include <drm/amlogic/meson_drm_bind.h>
#include <linux/reboot.h>

#include "meson_tx_internal.h"
#include "meson_tx_event_mgr.h"
#include "dptx_log.h"
#include "dptx_internal.h"
#include "dptx_hw_opcode.h"
#include "dp20/dptx_hdcp_hw.h"
#include "meson_tx_hw_task.h"
#include "dptx_dump.h"
#include "dptx_infoframe.h"
#include "dptx_version.h"
#include "dptx_hdr.h"
#include "dp20/dptx_hw.h"

#define DEVICE_NAME_DP "dptx"
#define DPTX_DEV_COUNT 2
struct dptx_common *global_tx_comm[DPTX_DEV_COUNT] = {NULL};

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
int dptx_early_suspend(void *h)
{
	struct meson_tx_dev *tx_dev = (struct meson_tx_dev *)h;
	struct dptx_common *tx_comm = conn_to_dptx_common(&tx_dev->conn_dev);
	u8 en = 0;

	if (!tx_comm || !tx_comm->base.tx_hw_base || !tx_comm->hw_comm) {
		DPTX_ERROR("early suspend tx_comm is NULL\n");
		return -EINVAL;
	}

	DPTX_DEBUG("early suspend %s\n",
		tx_comm && tx_comm->base.dev ? dev_name(tx_comm->base.dev) : "");
	/* disable phy and core output */
	meson_tx_phy_power_off(tx_comm->base.tx_hw_base->tx_phy);
	memset(&tx_comm->base.tx_hw_base->tx_phy_conf, 0,
		sizeof(tx_comm->base.tx_hw_base->tx_phy_conf));
	/*
	 * disable the input/output of vc_id channel
	 * TODO: for MST, need disable all channel
	 */
	en = (0x0 << 0) | (tx_comm->base.sw_fmt_para.vc_id << 4);
	dptx_hw_cntl(tx_comm->base.tx_hw_base, DP_TRANSMITTER_OUTPUT_EN, &en, NULL);
	/* clear vinfo */
	dptx_reset_vinfo(&tx_comm->base.tx_vinfo);

	tx_comm->hw_comm->dptx_hw_output_ready = false;
	if (tx_comm->hdcptx_comm.hdcptx_api && tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable)
		tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable(tx_comm->hdcptx_priv);
	tx_comm->base.ready = false;
	/* clear hdr packet */
	meson_tx_hdr_disable(tx_comm->hdr_state);
	meson_tx_event_mgr_send_uevent(tx_comm->base.event_mgr,
		TX_HDCPPWR_EVENT, MESON_TX_SUSPEND, false);
	return 0;
}

int dptx_late_resume(void *h)
{
	struct meson_tx_dev *tx_dev = (struct meson_tx_dev *)h;
	struct dptx_common *tx_comm = conn_to_dptx_common(&tx_dev->conn_dev);

	if (!tx_comm) {
		DPTX_ERROR("late resume tx_comm is NULL\n");
		return -EINVAL;
	}

	meson_tx_event_mgr_send_uevent(tx_comm->base.event_mgr,
		TX_HDCPPWR_EVENT, MESON_TX_WAKEUP, false);

	DPTX_DEBUG("late resume %s\n",
		tx_comm && tx_comm->base.dev ? dev_name(tx_comm->base.dev) : "");
	return 0;
}
#endif

#ifdef CONFIG_PM
static int dptx_pm_suspend(struct device *dev)
{
	struct dptx_common *tx_comm = NULL;

	if (!dev)
		return -ENODEV;
	tx_comm = dev_get_drvdata(dev);
	if (!tx_comm) {
		DPTX_ERROR("suspend fail, tx_comm NULL\n");
		return -EINVAL;
	}
	DPTX_DEBUG("%s pm suspend\n", dev_name(dev));
	if (!tx_comm->is_edp_core)
		dptx_set_sink_power_status(tx_comm, 0);

	return 0;
}

static int dptx_pm_resume(struct device *dev)
{
	struct dptx_common *tx_comm = NULL;

	if (!dev)
		return -ENODEV;
	tx_comm = dev_get_drvdata(dev);
	if (!tx_comm) {
		DPTX_ERROR("resume fail, tx_comm NULL\n");
		return -EINVAL;
	}
	DPTX_DEBUG("%s pm resume\n", dev_name(dev));
	dptx_resume_init(tx_comm);

	if (!tx_comm->is_edp_core) {
		dptx_resume_plug_handle(&tx_comm->base);
		dptx_set_sink_power_status(tx_comm, 1);
		/* deep suspend/resume scene need load key to mem for hdcp14 */
		dptx_hw_cntl(tx_comm->base.tx_hw_base, HDCP_LOADKEY_PRE, tx_comm, NULL);
	}

	return 0;
}

static int dptx_pm_restore(struct device *dev)
{
	return 0;
}

const struct dev_pm_ops dptx_pm = {
	.suspend	= dptx_pm_suspend,
	.resume		= dptx_pm_resume,
	/* no application for now */
	.restore    = dptx_pm_restore,
};
#endif

static int dptx_bind_drm(struct device *dev, struct device *master,
			   void *data)
{
	int ret = 0;
	struct dptx_common *tx_common = dev_get_drvdata(dev);
	struct meson_drm_bound_data *bound_data = data;

	if (!tx_common) {
		DPTX_ERROR("no drvdata\n");
		return -1;
	}

	/* external edptx driver enabled, use external edptx driver bind ops */
	if ((tx_common->is_edp_core || tx_common->edp_usage) && tx_common->ext_edptx_drv_en)
		return -1;

	if (bound_data->connector_component_bind) {
		ret = bound_data->connector_component_bind(bound_data->drm,
			tx_common->drm_dptx_id, &tx_common->base.conn_dev);
		DPTX_INFO("bind dptx_id[%d] result: %d\n", tx_common->drm_dptx_id, ret);
	} else {
		DPTX_INFO("no bind func from drm.\n");
	}

	return 0;
}

static void dptx_unbind_drm(struct device *dev, struct device *master,
			      void *data)
{
	struct dptx_common *tx_common = dev_get_drvdata(dev);
	struct meson_drm_bound_data *bound_data = data;

	if (!tx_common) {
		DPTX_ERROR("no drvdata\n");
		return;
	}

	/* external edptx driver enabled, use external edptx driver unbind ops */
	if ((tx_common->is_edp_core || tx_common->edp_usage) && tx_common->ext_edptx_drv_en)
		return;

	if (bound_data->connector_component_unbind) {
		bound_data->connector_component_unbind(bound_data->drm, tx_common->drm_dptx_id,
			&tx_common->base.conn_dev);
		DPTX_INFO("%s success\n", __func__);
	} else {
		DPTX_INFO("no unbind func.\n");
	}
}

/*drm component bind ops*/
static const struct component_ops dptx_bind_ops = {
	.bind	= dptx_bind_drm,
	.unbind	= dptx_unbind_drm,
};

static u32 get_dt_node_u32(struct device_node *np, const char *name, u32 fallback)
{
	u32 val = 0;

	if (of_property_read_u32(np, name, &val))
		return fallback;

	return val;
}

static int dptx_get_dt_info(struct platform_device *pdev,
	struct dptx_common *tx_comm, struct dptx_hw_common *hw_comm)
{
	u32 irq_index;
	struct device_node *np = NULL;
	struct dptx_cap *tx_cap = NULL;
	struct reg_map *regions = NULL;
	struct meson_tx_dev *tx_dev = NULL;
	const char *driver_tag = NULL;

	if (!tx_comm || !hw_comm)
		return -1;

	if (!pdev || !pdev->dev.of_node)
		return -1;

	np = pdev->dev.of_node;
	tx_dev = &tx_comm->base;
	driver_tag = tx_dev->tx_log.driver_tag;

	tx_comm->dev_idx = get_dt_node_u32(np, "dev_index", 0);
	if (tx_comm->dev_idx >= DPTX_DEV_COUNT) {
		DPTX_CORE_ERROR(driver_tag,
			"%s: index %d exceed maximum count\n", __func__, tx_comm->dev_idx);
		return -1;
	}
	hw_comm->dev_idx = tx_comm->dev_idx;

	tx_dev->pxp_mode = !!get_dt_node_u32(np, "pxp_mode", 0);
	hw_comm->hw_base.pxp_mode = tx_dev->pxp_mode;
	DPTX_CORE_INFO(driver_tag, "%s: pxp_mode:%d\n", __func__, tx_dev->pxp_mode);

	tx_comm->edp_usage = !!get_dt_node_u32(np, "edp_usage", 0);

	/* edptx core control by external edptx drv by default */
	tx_comm->ext_edptx_drv_en = !!get_dt_node_u32(np, "ext_edptx_en", 1);

	tx_comm->meson_dptx_policy = get_dt_node_u32(np, "meson_dptx_policy", 0);

	tx_dev->enc_idx = get_dt_node_u32(np, "enc_idx", 0);
	DPTX_CORE_INFO(driver_tag, "%s: enc_idx %d\n", __func__, tx_dev->enc_idx);
	hw_comm->enc_idx = tx_dev->enc_idx;
	tx_dev->clk_idx = get_dt_node_u32(np, "clk_source_idx", tx_dev->enc_idx);
	DPTX_CORE_INFO(driver_tag, "%s: clk_idx %d\n", __func__, tx_dev->clk_idx);

	if (tx_comm->is_edp_core == 0) {
		irq_index = platform_get_irq_byname(pdev, "apb_dp_int");
		if (irq_index == -ENXIO) {
			DPTX_CORE_ERROR(driver_tag, "%s: apb_dp_int not found\n", __func__);
			return -ENXIO;
		}
		hw_comm->dptx_irq_id = irq_index;
		irq_index = platform_get_irq_byname(pdev, "hdcp2tx_intr");
		if (irq_index == -ENXIO) {
			DPTX_CORE_ERROR(driver_tag, "%s: hdcp2tx_intr not found\n", __func__);
			return -ENXIO;
			// TODO temp mark, otherwise no /sys/class/drm/[CARD]
		}
		hw_comm->hdcp2tx_irq_id = irq_index;
	} else {
		irq_index = platform_get_irq_byname(pdev, "apb_int_edptx");
		if (irq_index == -ENXIO) {
			DPTX_CORE_ERROR(driver_tag, "%s: apb_int_edptx not found\n", __func__);
			return -ENXIO;
		}
		hw_comm->dptx_irq_id = irq_index;
	}

	if (!tx_comm->is_edp_core) {
		/*
		 * When configured as different VENCs, the corresponding vsync interrupt
		 * needs to be registered.
		 *
		 * viu1->venc0->enc_idx0->viu1_vsync
		 * viu2->venc1->enc_idx1->viu2_vsync
		 * viu3->venc2->enc_idx2->viu3_vsync
		 */
		if (tx_comm->base.enc_idx == 2) {
			irq_index = platform_get_irq_byname(pdev, "viu3_vsync");
			if (irq_index == -ENXIO) {
				DPTX_CORE_ERROR("%s: dptx vsync3 irq No not found\n", __func__);
				return -ENXIO;
			}
			hw_comm->irq_dptx_vsync = irq_index;
		} else if (tx_comm->base.enc_idx == 1) {
			irq_index = platform_get_irq_byname(pdev, "viu2_vsync");
			if (irq_index == -ENXIO) {
				DPTX_CORE_ERROR("%s: dptx vsync2 irq No not found\n", __func__);
				return -ENXIO;
			}
			hw_comm->irq_dptx_vsync = irq_index;
		} else if (tx_comm->base.enc_idx == 0) {
			irq_index = platform_get_irq_byname(pdev, "viu1_vsync");
			if (irq_index == -ENXIO) {
				DPTX_CORE_ERROR("%s: dptx vsync1 irq No not found\n", __func__);
				return -ENXIO;
			}
			hw_comm->irq_dptx_vsync = irq_index;
		} else {
			DPTX_CORE_ERROR("%s: dptx enc_idx is an invalid value\n", __func__);
		}
		DPTX_INFO("irq_dptx_vsync = %d\n", hw_comm->irq_dptx_vsync);
	}

	// to simplify the error handling, put memory allocation at last
	regions = kzalloc(sizeof(*regions) * REG_IDX_MAX, GFP_KERNEL);
	if (!regions)
		return -ENOMEM;

	/* get the core, vpu, ana, ... etc address from dts */
	for (int i = 0; i < REG_IDX_MAX; i++) {
		struct resource res = {0};
		struct reg_map *reg_map = &regions[i];

		if (of_address_to_resource(np, i, &res)) {
			DPTX_CORE_ERROR(driver_tag, "get regbase %d failed\n", i);
			kfree(regions);
			return -ENODEV;
		}

		reg_map->phy_addr = res.start;
		reg_map->size = resource_size(&res);
		reg_map->p = devm_ioremap(&pdev->dev, res.start, resource_size(&res));
		if (IS_ERR(reg_map->p)) {
			DPTX_CORE_ERROR(driver_tag, "ioremap regbase %d failed\n", i);
			kfree(regions);
			return -ENOMEM;
		}

		DPTX_DEBUG(driver_tag, "Mapped Addr: 0x%x\n", res.start);
	}

	tx_cap = kzalloc(sizeof(*tx_cap), GFP_KERNEL);
	if (!tx_cap) {
		kfree(regions);
		return -ENOMEM;
	}
	hw_comm->hw_base.regs_region = regions;
	/* unit: khz, 5.4Gbps = 5400000 */
	tx_cap->max_link_rate = get_dt_node_u32(np, "max_link_rate", 5400000);
	tx_cap->max_lane_count = get_dt_node_u32(np, "max_lane_count", 4);
	tx_cap->max_fresh_rate = get_dt_node_u32(np, "max_fresh_rate", 60);
	tx_cap->max_h_active = get_dt_node_u32(np, "max_h_active", 3840);
	tx_cap->max_v_active = get_dt_node_u32(np, "max_v_active", 2160);
	tx_dev->tx_cap = tx_cap;

	return 0;
}

static struct meson_tx_phy *meson_tx_probe_phy(struct device *dev, struct meson_tx_hw *tx_hw)
{
	struct platform_device *phy_pdev;
	struct device_node *phy_node;
	struct meson_tx_phy *tx_phy = NULL;

	phy_node = of_parse_phandle(dev->of_node, "tx_phy", 0);
	if (!phy_node) {
		dev_err(dev, "cannot find phy device\n");
		return NULL;
	}

	phy_pdev = of_find_device_by_node(phy_node);
	if (phy_pdev)
		tx_phy = platform_get_drvdata(phy_pdev);

	of_node_put(phy_node);

	if (!phy_pdev) {
		dev_err(dev, "%s: phy driver is not ready\n", __func__);
		return NULL;
	}
	if (!tx_phy) {
		put_device(&phy_pdev->dev);
		dev_err(dev, "%s: phy driver is not ready\n", __func__);
		return NULL;
	}

	return tx_phy;
}

static struct meson_tx_clk *meson_tx_probe_clk(struct device *dev)
{
	struct platform_device *clk_pdev;
	struct device_node *clk_node;
	struct meson_tx_clk *tx_clk = NULL;

	clk_node = of_parse_phandle(dev->of_node, "tx_clk", 0);
	if (!clk_node) {
		dev_err(dev, "cannot find tx_clk node\n");
		return NULL;
	}

	clk_pdev = of_find_device_by_node(clk_node);
	if (clk_pdev)
		tx_clk = platform_get_drvdata(clk_pdev);
	of_node_put(clk_node);

	if (!clk_pdev) {
		dev_err(dev, "%s: tx_clk driver is not ready\n", __func__);
		return NULL;
	}
	if (!tx_clk) {
		put_device(&clk_pdev->dev);
		dev_err(dev, "%s: tx_clk driver is not ready\n", __func__);
		return NULL;
	}

	return tx_clk;
}

static void dptx_hdcp_init(struct dptx_common *tx_comm)
{
	dptx_hw_cntl(tx_comm->base.tx_hw_base, DP_HDCP_INIT, tx_comm, NULL);
}

static void dptx_hdcp_uninit(struct dptx_common *tx_comm)
{
	dptx_hw_cntl(tx_comm->base.tx_hw_base, DP_HDCP_UNINIT, tx_comm, NULL);
}

/*
 * reboot notifier: disable tx phy output before drm shutdown tears
 * down venc, to avoid a garbage window on the sink.
 * (mirror of hdmitx_reboot_notifier)
 */
static int dptx_reboot_notifier(struct notifier_block *nb,
				unsigned long action, void *data)
{
	struct dptx_common *tx_comm =
		container_of(nb, struct dptx_common, reboot_nb);
	struct meson_tx_dev *tx_dev = &tx_comm->base;
	u8 en = 0;

	if (!tx_dev->tx_hw_base || !tx_comm->hw_comm) {
		DPTX_ERROR("%s: tx_hw_base or hw_comm is NULL\n", __func__);
		return NOTIFY_DONE;
	}
	if (!tx_dev->ready)
		return NOTIFY_OK;

	/* disable phy and core output */
	meson_tx_phy_power_off(tx_dev->tx_hw_base->tx_phy);
	memset(&tx_dev->tx_hw_base->tx_phy_conf, 0,
		sizeof(tx_dev->tx_hw_base->tx_phy_conf));
	en = (0x0 << 0) | (tx_dev->sw_fmt_para.vc_id << 4);
	dptx_hw_cntl(tx_dev->tx_hw_base, DP_TRANSMITTER_OUTPUT_EN, &en, NULL);

	tx_comm->hw_comm->dptx_hw_output_ready = false;
	if (tx_comm->hdcptx_comm.hdcptx_api &&
	    tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable)
		tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable(tx_comm->hdcptx_priv);
	tx_dev->ready = false;

	/* clear vinfo */
	dptx_reset_vinfo(&tx_comm->base.tx_vinfo);

	/* clear hdr packet */
	meson_tx_hdr_disable(tx_comm->hdr_state);

	return NOTIFY_OK;
}

static int dpphy_to_core_notifier(struct notifier_block *nb,
				  unsigned long action, void *data)
{
	struct dptx_common *tx_comm = container_of(nb, struct dptx_common, dpphy_to_core_nb);
	struct meson_hw_event_ops *event_ops = NULL;
	u32 args = 0;
	u32 flip = 0;
	u32 pin_d = 0;
	struct typec_dp_state usb_dp_state = {0};

	if (!tx_comm->hw_comm)
		return NOTIFY_DONE;

	event_ops = tx_comm->hw_comm->hw_base.event_ops;
	if (!event_ops) {
		DPTX_INFO("event_ops is null\n");
		return NOTIFY_DONE;
	}

	switch (action) {
	case MESON_TX_CONN_DPPHY_HPD_PLUGIN:
		if (tx_comm->hw_comm->hpd_lock) {
			DPTX_INFO("hpd locked\n");
			return NOTIFY_OK;
		}
		/* HPD rising */
		event_ops->queue_event(event_ops->data, HPD_PLUGIN,
			tx_comm->hw_comm->hpd_in_filter_ms);
		break;
	case MESON_TX_CONN_DPPHY_HPD_PLUGOUT:
		if (tx_comm->hw_comm->hpd_lock) {
			DPTX_INFO("hpd locked\n");
			return NOTIFY_OK;
		}
		/* HPD falling */
		event_ops->cancel_event(event_ops->data, HPD_PLUGIN, false);
		event_ops->queue_event(event_ops->data, HPD_PLUGOUT, 0);
		break;
	case MESON_TX_CONN_DPPHY_HPD_IRQ:
		event_ops->queue_event(event_ops->data, IRQ_HPD_TASK, 0);
		break;
	case MESON_TX_CONN_DPPHY_LANE_REMAP:
		usb_dp_state = *(struct typec_dp_state *)data;
		if (usb_dp_state.flip == TYPEC_ORIENTATION_REVERSE)
			flip = 1;
		if (usb_dp_state.pin_state == TYPEC_DP_STATE_D)
			pin_d = 1;
		args = (flip << 8) | (pin_d & 0xf);
		dptx_hw_cntl(tx_comm->base.tx_hw_base, DP_LINK_LANE_REMAP, (void *)&args, NULL);
		break;
	default:
		return NOTIFY_DONE;
	}

	return NOTIFY_OK;
}

static void dptx_add_dependency_on_vpu(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	struct platform_device *vpu_pdev;
	struct device *vpu_dev;
	struct device_link *link;
	struct dptx_common *tx_comm = dev_get_drvdata(&pdev->dev);
	struct device_node *vpu_np;

	vpu_np = of_parse_phandle(np, "vpu", 0);
	if (!vpu_np) {
		dev_err(&pdev->dev, "failed to parse vpu phandle\n");
		return;
	}

	vpu_pdev = of_find_device_by_node(vpu_np);
	of_node_put(vpu_np);
	if (!vpu_pdev) {
		dev_err(&pdev->dev, "vpu device not probed yet\n");
		return;
	}

	vpu_dev = &vpu_pdev->dev;
	link = device_link_add(&pdev->dev, vpu_dev, DL_FLAG_STATELESS);
	if (link)
		tx_comm->vpu_link = link;
	else
		dev_warn(&pdev->dev, "device_link_add FAILED: consumer=%s supplier=%s\n",
			dev_name(&pdev->dev), dev_name(vpu_dev));
	put_device(&vpu_pdev->dev);
}

static int dptx_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct dptx_common *tx_comm;
	struct meson_tx_hw *tx_hw;
	const struct meson_tx_plat_data *plat_data;
	struct device *device = &pdev->dev;
	struct meson_tx_dev *tx_dev = NULL;
	struct meson_tx_phy *tx_phy;
	struct meson_tx_clk *tx_clk;

	DPTX_INFO("%s\n", GET_DPTX_VER());
	/* get config from device tree match */
	plat_data = of_device_get_match_data(device);
	if (!plat_data)
		return -ENOMEM;

	tx_hw = plat_data->alloc_tx_hw();
	if (!tx_hw)
		return -ENOMEM;

	tx_comm = kzalloc(sizeof(*tx_comm), GFP_KERNEL);
	if (!tx_comm) {
		ret = -ENOMEM;
		goto dptx_common_alloc_fail;
	}
	tx_comm->is_edp_core = plat_data->is_edp_core;
	tx_comm->base.pdev = device;
	tx_comm->hw_comm = to_dptx_hw_common(tx_hw);
	tx_hw->lane_remap = -1;
	tx_comm->hw_comm->chip_type = plat_data->chip_type;
	/* init dev_name */
	tx_dev = &tx_comm->base;
	tx_dev->tx_log.driver_tag = dev_name(&pdev->dev);

	/* get config from dts */
	ret = dptx_get_dt_info(pdev, tx_comm, tx_comm->hw_comm);
	if (ret < 0)
		goto dptx_get_dt_info_fail;

	/* dptx common init */
	ret = dptx_common_init(tx_comm, tx_comm->hw_comm);
	if (ret < 0)
		goto dptx_common_init_fail;

	/* dptx probe phy */
	if (!tx_comm->is_edp_core) {
		tx_phy = meson_tx_probe_phy(device, tx_hw);
		if (!tx_phy) {
			ret = -ENODEV;
			goto meson_tx_probe_phy_fail;
		}
		/* dptx tx hw setup tx_phy */
		meson_tx_hw_setup_phy(tx_hw, tx_phy);
	}

	tx_clk = meson_tx_probe_clk(device);
	if (!tx_clk) {
		ret = -ENODEV;
		goto meson_tx_probe_clk_fail;
	}
	meson_tx_hw_setup_clk(tx_hw, tx_clk);
	meson_tx_clk_init(tx_dev, tx_clk);

	ret = tx_hw->init_tx_hw(tx_dev, tx_hw);
	if (ret < 0)
		goto dptx_init_tx_hw_fail;
	if (!tx_comm->is_edp_core) {
		dptx_hdcp_init(tx_comm);
		dptx_audio_init(tx_comm);
	}
	dev_set_drvdata(device, tx_comm);

	/* eDP doesn't have typeC connector, so only DPTx needs the notifier */
	if (!tx_comm->is_edp_core) {
		tx_comm->dpphy_to_core_nb.notifier_call = dpphy_to_core_notifier;
		meson_tx_dpphy_register_notify(&tx_comm->dpphy_to_core_nb);
		tx_comm->reboot_nb.notifier_call = dptx_reboot_notifier;
		ret = register_reboot_notifier(&tx_comm->reboot_nb);
		if (ret) {
			DPTX_ERROR("register reboot notifier failed %d\n", ret);
			tx_comm->reboot_nb.notifier_call = NULL;
		}
	}

	component_add(device, &dptx_bind_ops);
	global_tx_comm[tx_comm->dev_idx] = tx_comm;

	DPTX_CORE_INFO(tx_dev->tx_log.driver_tag,
			"%s for dev_index[%d]\n", __func__, tx_comm->dev_idx);
	ret = dptx_common_procfs_init(tx_comm);
	DPTX_CORE_INFO(tx_dev->tx_log.driver_tag, "create procfs %s\n",
		       ret >= 0 ? "successfully" : "failed");
	dptx_add_dependency_on_vpu(pdev);

	return 0;

dptx_init_tx_hw_fail:
	if (tx_hw->uninit_tx_hw)
		tx_hw->uninit_tx_hw(tx_dev, tx_hw);
meson_tx_probe_clk_fail:
meson_tx_probe_phy_fail:
	dptx_common_uninit(tx_comm);
dptx_common_init_fail:
dptx_get_dt_info_fail:
	kfree(tx_comm);
dptx_common_alloc_fail:
	if (plat_data->free_tx_hw)
		plat_data->free_tx_hw(tx_hw);

	return ret;
}

static void dptx_remove(struct platform_device *pdev)
{
	const struct meson_tx_plat_data *plat_data;
	struct device *device = &pdev->dev;
	struct dptx_common *tx_comm;
	struct meson_tx_hw *tx_hw_base;

	tx_comm = dev_get_drvdata(device);
	if (!tx_comm)
		return;
	/* get config from device tree match */
	plat_data = of_device_get_match_data(&pdev->dev);

	if (!plat_data)
		return;
	tx_hw_base = tx_comm->base.tx_hw_base;
	if (!tx_hw_base)
		return;
	/* unregister the global async notifier first */
	if (tx_comm->reboot_nb.notifier_call)
		unregister_reboot_notifier(&tx_comm->reboot_nb);
	if (tx_comm->vpu_link)
		device_link_del(tx_comm->vpu_link);
	dptx_common_procfs_destroy(tx_comm);
	meson_tx_dpphy_unregister_notify(&tx_comm->dpphy_to_core_nb);
	component_del(device, &dptx_bind_ops);
	if (tx_comm->hw_comm)
		meson_tx_phy_exit(tx_comm->hw_comm->hw_base.tx_phy);
	dev_set_drvdata(device, NULL);
	if (!tx_comm->is_edp_core)
		dptx_hdcp_uninit(tx_comm);
	dptx_common_uninit(tx_comm);
	if (tx_hw_base->uninit_tx_hw)
		tx_hw_base->uninit_tx_hw(&tx_comm->base, tx_hw_base);
	if (plat_data->free_tx_hw)
		plat_data->free_tx_hw(tx_hw_base);

	DPTX_INFO("%s for dev_index[%d]\n", __func__, tx_comm->dev_idx);
	kfree(tx_comm);
}

static void dptx_shutdown(struct platform_device *pdev)
{
	struct dptx_common *tx_comm = dev_get_drvdata(&pdev->dev);

	if (!tx_comm || !tx_comm->base.tx_hw_base || !tx_comm->hw_comm) {
		DPTX_ERROR("%s: drvdata/tx_hw_base/hw_comm is NULL\n", __func__);
		return;
	}

	/* disable all interrupts */
	dptx_isr_disable(tx_comm->hw_comm, 0xFFFFFFFF);
	if (tx_comm->hdcptx_comm.hdcptx_api &&
	    tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable)
		tx_comm->hdcptx_comm.hdcptx_api->hdcptx_disable(tx_comm->hdcptx_priv);
	meson_tx_dev_release(&tx_comm->base);
}

/* only for external eDPTX driver. dptx core and
 * edptx core may be both used for edptx,
 * so use idx to get the corresponding edptx
 * instance in such case, or get the first edptx
 * instance if dptx core is not used for edptx.
 */
struct dptx_common *dptx_get_edptx_inst(u8 idx)
{
	u8 i = 0;
	struct dptx_common *tx_comm = NULL;

	if (idx >= DPTX_DEV_COUNT)
		return NULL;

	/* find the edptx with index in instance list */
	if (global_tx_comm[idx] &&
		(global_tx_comm[idx]->is_edp_core ||
		 global_tx_comm[idx]->edp_usage))
		return global_tx_comm[idx];

	/* find the first edptx in instance list */
	for (i = 0; i < DPTX_DEV_COUNT; i++) {
		if (global_tx_comm[i] && (global_tx_comm[i]->is_edp_core ||
			global_tx_comm[i]->edp_usage)) {
			tx_comm	= global_tx_comm[i];
			break;
		}
	}

	return tx_comm;
}

static struct meson_tx_plat_data dptx_plat_data_a9 = {
	.alloc_tx_hw	= dptx20_alloc_tx_hw,
	.free_tx_hw		= dptx20_free_tx_hw,
	.is_edp_core		= 0,
	.chip_type		= MESON_DP_CHIP_ID_A9,
};

static struct meson_tx_plat_data edp_plat_data_a9 = {
	.alloc_tx_hw	= dptx20_alloc_tx_hw,
	.free_tx_hw		= dptx20_free_tx_hw,
	.is_edp_core		= 1,
	.chip_type		= MESON_DP_CHIP_ID_A9,
};

static const struct of_device_id dptx_of_match[] = {
	{
		.compatible	= "amlogic, dptx-t7c",
		.data		= &dptx_plat_data_a9,
	},
	{
		.compatible	= "amlogic, dptx-a9",
		.data		= &dptx_plat_data_a9,
	},
	{
		.compatible	= "amlogic, dptx-core-a9",
		.data		= &edp_plat_data_a9,
	},
	{},
};

static struct platform_driver dptx_driver = {
	.probe	 = dptx_probe,
	.remove	 = dptx_remove,
	.shutdown = dptx_shutdown,
	.driver	 = {
		.name = DEVICE_NAME_DP,
		.owner	= THIS_MODULE,
		.of_match_table = of_match_ptr(dptx_of_match),
#ifdef CONFIG_PM
		.pm = &dptx_pm,
#endif
	}
};

int  __init dptx_init(void)
{
	return platform_driver_register(&dptx_driver);
}

void __exit dptx_exit(void)
{
	DPTX_INFO("%s\n", __func__);
	platform_driver_unregister(&dptx_driver);
}

