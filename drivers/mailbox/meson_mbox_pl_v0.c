// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/err.h>
#include <linux/export.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include <linux/mailbox_controller.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/mailbox_client.h>
#include <linux/uaccess.h>
#include <linux/fs.h>
#include <linux/of_device.h>
#include <linux/amlogic/aml_mbox.h>
#include <dt-bindings/mailbox/sm1-mbox.h>
#include <dt-bindings/mailbox/g12b-mbox.h>
#include <dt-bindings/mailbox/g12a-mbox.h>
#include <dt-bindings/mailbox/tm2-mbox.h>
#include "meson_mbox_pl.h"
#include "meson_mbox_comm.h"

#define DRIVER_NAME     "meson_mbox_pl_old"

#define MBOX_SYNC_HEAD_SIZE  0x8
#define MBOX_ASYNC_HEAD_SIZE 0x10
#define MBOX_PAYLOAD_SIZE    0x80
#define ASYNC	1
#define SYNC	2

struct mbox_cmd_v0 {
	u32 cmd:16;
	u32 rsvd0:4;
	u32 size:9;
	u32 rsvd1:3;
};

union mbox_stat_v0 {
	u32 set_cmd;
	struct mbox_cmd_v0 mbox_cmd_v0;
};

static int mbox_transfer_data(struct mbox_chan *mbox_chan, void *data)
{
	struct aml_mbox_chan *aml_chan = mbox_chan->con_priv;
	struct aml_mbox_data *aml_data = data;
	union mbox_stat_v0 mbox_stat;
	struct mbox_cmd_v0 *mbox_cmd = &mbox_stat.mbox_cmd_v0;

	if (!aml_chan) {
		pr_err("xfer data: aml_chan NULL\n");
		return -ENXIO;
	}

	if (!mbox_chan->cl || !mbox_chan->cl->dev) {
		pr_err("xfer data: cl or dev NULL\n");
		return -ENXIO;
	}

	mbox_cmd->cmd = aml_data->cmd;

	if (!aml_chan->tx_chan) {
		dev_err(mbox_chan->cl->dev, "mbox channel is not tx channel\n");
		return -ENXIO;
	}
	if (aml_data->txsize > MBOX_DATA_SIZE) {
		dev_err(mbox_chan->cl->dev, "size %d > %d\n",
			aml_data->txsize, MBOX_DATA_SIZE);
		return -EINVAL;
	}
	mbox_cmd->size = aml_data->txsize;

	if (aml_data->txbuf && aml_chan->mbox_wr_addr)
		memcpy_toio(aml_chan->mbox_wr_addr,
			    aml_data->txbuf, aml_data->txsize);
	aml_chan->tx_complete = &mbox_chan->tx_complete;
	if (aml_chan->mbox_fset_addr)
		writel(mbox_stat.set_cmd, aml_chan->mbox_fset_addr);
	return 0;
}

static int mbox_startup(struct mbox_chan *mbox_chan)
{
	return 0;
}

static void mbox_shutdown(struct mbox_chan *mbox_chan)
{
}

static bool mbox_last_tx_done(struct mbox_chan *mbox_chan)
{
	struct aml_mbox_chan *aml_chan;

	aml_chan = mbox_chan->con_priv;
	if (!aml_chan || !aml_chan->mbox_fsts_addr) {
		pr_err("mbox channel con_priv or fsts_addr is NULL\n");
		return false;
	}
	return !readl(aml_chan->mbox_fsts_addr);
}

static struct mbox_chan_ops mbox_pl_ops = {
	.send_data = mbox_transfer_data,
	.startup = mbox_startup,
	.shutdown = mbox_shutdown,
	.last_tx_done = mbox_last_tx_done,
};

static int mbox_chan_id_map(struct device *dev, int drvid)
{
	struct mbox_domain_data *domain_data;
	const struct mbox_domain *mbox_domains;
	int idx;
	int chan_nums;

	domain_data = dev_get_drvdata(dev);
	if (!domain_data) {
		dev_err(dev, "%s: domain_data is NULL\n", __func__);
		return -ENXIO;
	}

	mbox_domains = domain_data->mbox_domains;
	if (!mbox_domains) {
		dev_err(dev, "%s: mbox_domains is NULL\n", __func__);
		return -ENXIO;
	}

	chan_nums = domain_data->domain_counts;
	if (chan_nums <= 0) {
		dev_err(dev, "%s: chan_nums invalid\n", __func__);
		return -EINVAL;
	}

	for (idx = 0; idx < chan_nums; idx++) {
		if (drvid == mbox_domains[idx].drvid)
			break;
	}

	if (idx == chan_nums)
		return -EINVAL;

	return idx;
}

static struct mbox_chan *mbox_chan_xlate(struct mbox_controller *mbox,
		    const struct of_phandle_args *sp)
{
	struct device *dev = mbox->dev;
	int drv_id = sp->args[0];
	int chan_id;

	if (!dev)
		return ERR_PTR(-ENODEV);

	if (drv_id > MBOX_ID_MAX) {
		dev_err(dev, "mbox driver id %d exceed maximum id\n", drv_id);
		return ERR_PTR(-EINVAL);
	}

	if (!mbox->chans) {
		dev_err(dev, "mbox controller chans array is NULL\n");
		return ERR_PTR(-ENXIO);
	}

	chan_id = mbox_chan_id_map(dev, drv_id);
	if (chan_id < 0 || chan_id >= mbox->num_chans) {
		dev_err(dev, "failed to get mbox chan id from drv id %d\n",
				drv_id);
		return ERR_PTR(-EINVAL);
	}

	dev_dbg(dev, "chan xlate, drv_id = %d, chan_id = %d\n",
			drv_id, chan_id);

	return &mbox->chans[chan_id];
}

static irqreturn_t mbox_irq_handler(int irq, void *p)
{
	struct aml_mbox_chan *aml_chan = p;
	struct mbox_chan *mbox_chan;
	struct aml_mbox_data *aml_data;
	union mbox_stat mbox_stat;
	unsigned long flags;

	pr_debug("%s %x\n", __func__, irq);
	if (!aml_chan->tx_complete) {
		pr_err("%s: tx_complete is NULL\n", __func__);
		return IRQ_NONE;
	}

	mbox_chan = container_of(aml_chan->tx_complete, struct mbox_chan, tx_complete);
	if (!mbox_chan) {
		pr_err("%s: mbox_chan is NULL\n", __func__);
		return IRQ_NONE;
	}

	if (!aml_chan->mbox_fsts_addr || !aml_chan->mbox_rd_addr ||
			!aml_chan->mbox_fclr_addr) {
		pr_err("%s: chan MMIO addr is NULL\n", __func__);
		return IRQ_NONE;
	}

	spin_lock_irqsave(&mbox_chan->lock, flags);
	mbox_stat.set_cmd = readl(aml_chan->mbox_fsts_addr);
	if (mbox_stat.set_cmd && irq == aml_chan->mbox_irq) {
		aml_data = mbox_chan->active_req;
		if (aml_data && aml_data->rxbuf && aml_data->rxsize > 0)
			memcpy_fromio(aml_data->rxbuf, aml_chan->mbox_rd_addr + 4,
				      aml_data->rxsize);
	}

	writel(~0, aml_chan->mbox_fclr_addr);
	spin_unlock_irqrestore(&mbox_chan->lock, flags);
	mbox_chan_txdone(mbox_chan, 0);
	return IRQ_HANDLED;
}

static int mbox_pl_parse_dt(struct platform_device *pdev, struct aml_chan_priv *priv)
{
	struct aml_mbox_chan *aml_chan;
	struct device *dev = &pdev->dev;
	const char *dir;
	u32 mbox_nums = 0;
	int idx = 0;
	int err = 0;

	err = of_property_read_u32(dev->of_node,
				   "mbox-nums", &mbox_nums);
	if (err) {
		dev_dbg(dev, "failed to get mbox num %d\n", err);
		return -ENXIO;
	}
	priv->mbox_nums = mbox_nums;
	aml_chan = devm_kzalloc(dev, sizeof(*aml_chan) * mbox_nums, GFP_KERNEL);
	if (!aml_chan)
		return -ENOMEM;
	for (idx = 0; idx < mbox_nums; idx++) {
		err = of_property_read_string_index(dev->of_node, "mbox-tx", idx, &dir);
		if (!err && !strncmp(dir, "tx", 2))
			aml_chan[idx].tx_chan = true;
		else
			aml_chan[idx].tx_chan = false;
		err = of_property_read_u32_index(dev->of_node, "mboxids",
						 idx, &aml_chan[idx].mboxid);
		if (err) {
			dev_dbg(dev, "mboxids define error\n");
			return err;
		}
		aml_chan[idx].mbox_irq = platform_get_irq(pdev, idx);
		pr_debug("%s %x\n", __func__, aml_chan[idx].mbox_irq);
		aml_chan[idx].mbox_wr_addr = devm_platform_ioremap_resource(pdev, idx * 5 + 0);
		if (IS_ERR_OR_NULL(aml_chan[idx].mbox_wr_addr))
			return PTR_ERR(aml_chan[idx].mbox_wr_addr);

		aml_chan[idx].mbox_rd_addr = devm_platform_ioremap_resource(pdev, idx * 5 + 1);
		if (IS_ERR_OR_NULL(aml_chan[idx].mbox_rd_addr))
			return PTR_ERR(aml_chan[idx].mbox_rd_addr);

		aml_chan[idx].mbox_fset_addr = devm_platform_ioremap_resource(pdev, idx * 5 + 2);
		if (IS_ERR(aml_chan[idx].mbox_fset_addr))
			return PTR_ERR(aml_chan[idx].mbox_fset_addr);

		aml_chan[idx].mbox_fclr_addr = devm_platform_ioremap_resource(pdev, idx * 5 + 3);
		if (IS_ERR(aml_chan[idx].mbox_fclr_addr))
			return PTR_ERR(aml_chan[idx].mbox_fclr_addr);

		aml_chan[idx].mbox_fsts_addr = devm_platform_ioremap_resource(pdev, idx * 5 + 4);
		if (IS_ERR(aml_chan[idx].mbox_fsts_addr))
			return PTR_ERR(aml_chan[idx].mbox_fsts_addr);

		err = of_property_read_u32_index(dev->of_node, "mbox-dests",
				idx, &aml_chan[idx].dest);
		if (err)
			return -ENXIO;

		mutex_init(&aml_chan[idx].mutex);
		aml_chan[idx].tx_complete = NULL;
	}
	priv->aml_chan = aml_chan;
	return 0;
}

static int mbox_pl_probe(struct platform_device *pdev)
{
	struct mbox_chan *mbox_chans;
	struct device *dev = &pdev->dev;
	struct aml_mbox_chan *aml_chan;
	struct mbox_controller *mbox_cons;
	const struct mbox_domain_data *match;
	struct mbox_domain_data *domain_data;
	const struct mbox_domain *mbox_domains;
	struct aml_chan_priv aml_priv;
	u32 mboxid = 0;
	u32 mbox_nums;
	int err = 0;
	int idx0 = 0;
	int idx1 = 0;

	dev_dbg(dev, "mbox pl probe\n");

	err = mbox_pl_parse_dt(pdev, &aml_priv);
	if (err) {
		dev_dbg(dev, "mbox parse dt fail\n");
		return err;
	}
	aml_chan = aml_priv.aml_chan;
	mbox_nums = aml_priv.mbox_nums;

	match = of_device_get_match_data(&pdev->dev);
	if (!match) {
		dev_dbg(&pdev->dev, "failed to get match data\n");
		return -ENODEV;
	}

	mbox_domains = match->mbox_domains;
	domain_data = devm_kzalloc(dev, sizeof(*domain_data), GFP_KERNEL);
	if (!domain_data)
		return -ENOMEM;
	domain_data->mbox_domains = match->mbox_domains;
	domain_data->domain_counts = match->domain_counts;

	mbox_chans = devm_kzalloc(dev, sizeof(*mbox_chans) * match->domain_counts, GFP_KERNEL);
	if (!mbox_chans)
		return -ENOMEM;

	for (idx0 = 0; idx0 < match->domain_counts; idx0++) {
		mboxid = mbox_domains[idx0].mboxid;
		for (idx1 = 0; idx1 < mbox_nums; idx1++) {
			if (mboxid == aml_chan[idx1].mboxid) {
				mbox_chans[idx0].con_priv = &aml_chan[idx1];
				if (!aml_chan[idx1].tx_chan)
					aml_chan[idx1].tx_complete = &mbox_chans[idx0].tx_complete;
				break;
			}
		}
	}
	mbox_cons = devm_kzalloc(dev, sizeof(*mbox_cons), GFP_KERNEL);
	if (!mbox_cons)
		return -ENOMEM;

	mbox_cons->of_xlate = mbox_chan_xlate;
	mbox_cons->chans = mbox_chans;
	mbox_cons->num_chans = match->domain_counts;
	mbox_cons->txdone_irq = true;
	mbox_cons->ops = &mbox_pl_ops;
	mbox_cons->dev = dev;
	platform_set_drvdata(pdev, domain_data);
	err = devm_mbox_controller_register(dev, mbox_cons);
	if (err) {
		dev_err(dev, "failed to register mailbox controller\n");
		return err;
	}

	for (idx0 = 0; idx0 < mbox_nums; idx0++) {
		aml_chan[idx0].mbox = mbox_cons;
		err = request_threaded_irq(aml_chan[idx0].mbox_irq, mbox_irq_handler,
				NULL, IRQF_ONESHOT | IRQF_NO_SUSPEND,
				DRIVER_NAME, &aml_chan[idx0]);
		if (err) {
			dev_dbg(dev, "request irq error %x\n",
					aml_chan[idx0].mbox_irq);
			return err;
		}
	}
	dev_dbg(dev, "pl mbox init done\n");
	return 0;
}

static void mbox_pl_remove(struct platform_device *pdev)
{
	platform_set_drvdata(pdev, NULL);
}

const struct mbox_domain sm1_mbox_domains[] = {
	MBOX_DOMAIN(SM1_REE2AO0, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO1, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO2, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO3, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO4, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO5, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO6, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO7, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO8, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO9, SM1_MBOX_REE2AO, 0),
	MBOX_DOMAIN(SM1_REE2AO10, SM1_MBOX_REE2AO, 0),
};

static struct mbox_domain_data sm1_mbox_domains_data __initdata = {
	.mbox_domains = sm1_mbox_domains,
	.domain_counts = ARRAY_SIZE(sm1_mbox_domains),
};

const struct mbox_domain g12b_mbox_domains[] = {
	MBOX_DOMAIN(G12B_REE2AO0, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO1, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO2, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO3, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO4, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO5, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO6, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO7, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO8, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO9, G12B_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12B_REE2AO10, G12B_MBOX_REE2AO, 0),
};

static struct mbox_domain_data g12b_mbox_domains_data __initdata = {
	.mbox_domains = g12b_mbox_domains,
	.domain_counts = ARRAY_SIZE(g12b_mbox_domains),
};

const struct mbox_domain g12a_mbox_domains_pl0[] = {
	MBOX_DOMAIN(G12A_REE2AO0, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO1, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO2, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO3, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO4, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO5, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO6, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO7, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO8, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO9, G12A_MBOX_REE2AO, 0),
	MBOX_DOMAIN(G12A_REE2AO10, G12A_MBOX_REE2AO, 0),
};

static struct mbox_domain_data g12a_mbox_domains_data __initdata = {
	.mbox_domains = g12a_mbox_domains_pl0,
	.domain_counts = ARRAY_SIZE(g12a_mbox_domains_pl0),
};

const struct mbox_domain tm2_mbox_domains_pl0[] = {
	MBOX_DOMAIN(TM2_REE2AO0, TM2_MBOX_REE2AO_HIGH, 0),
	MBOX_DOMAIN(TM2_REE2AO1, TM2_MBOX_REE2AO_HIGH, 0),
	MBOX_DOMAIN(TM2_REE2AO2, TM2_MBOX_REE2AO_HIGH, 0),
	MBOX_DOMAIN(TM2_REE2AO3, TM2_MBOX_REE2AO_HIGH, 0),
	MBOX_DOMAIN(TM2_REE2AO4, TM2_MBOX_REE2AO_LOW, 0),
	MBOX_DOMAIN(TM2_REE2AO5, TM2_MBOX_REE2AO_LOW, 0),
	MBOX_DOMAIN(TM2_REE2AO6, TM2_MBOX_REE2AO_LOW, 0),
};

static struct mbox_domain_data tm2_mbox_domains_data __initdata = {
	.mbox_domains = tm2_mbox_domains_pl0,
	.domain_counts = ARRAY_SIZE(tm2_mbox_domains_pl0),
};

static const struct of_device_id mbox_of_match[] = {
	{
		.compatible = "amlogic, sm1-mbox-pl-old",
		.data = &sm1_mbox_domains_data,
	},
	{
		.compatible = "amlogic, g12b-mbox-pl-old",
		.data = &g12b_mbox_domains_data,
	},
	{
		.compatible = "amlogic, g12a-mbox-pl-old",
		.data = &g12a_mbox_domains_data,
	},
	{
		.compatible = "amlogic, tm2-mbox-pl-old",
		.data = &tm2_mbox_domains_data,
	},
	{}
};

static struct platform_driver mbox_pl_driver = {
	.probe  = mbox_pl_probe,
	.remove = mbox_pl_remove,
	.driver = {
		.owner = THIS_MODULE,
		.name  = DRIVER_NAME,
		.of_match_table = mbox_of_match,
	},
};

int __init mbox_pl_v0_init(void)
{
	return platform_driver_register(&mbox_pl_driver);
}

void __exit mbox_pl_v0_exit(void)
{
	platform_driver_unregister(&mbox_pl_driver);
}
