// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_edid.h>
#include <linux/amlogic/clk_measure.h>
#include "dptx_dump.h"

/* dump VENC registers */
static int dump_regs_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------Bus Regs dump--------\n");
	/* Add more contents here */
	return 0;
}

static int dump_bus_regs_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_regs_show, inode->i_private);
}

static const struct proc_ops dump_bus_reg_pops = {
	.proc_open = dump_bus_regs_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump dp phy and pll status and registers */
static int dump_dp_phy_pll_show(struct seq_file *s, void *p)
{
	struct dptx_common *tx_comm = s->private;
	struct meson_tx_hw *tx_hw = &tx_comm->hw_comm->hw_base;

	seq_puts(s, "\n--------DPTx phy dump--------\n");
	meson_tx_phy_dump_reg(tx_hw->tx_phy, s);

	return 0;
}

static int dump_dp_phy_pll_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dp_phy_pll_show, inode->i_private);
}

static const struct proc_ops dump_dp_phy_pll_reg_pops = {
	.proc_open = dump_dp_phy_pll_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* SPD buffer is WO type, parse the SW packets */
static int dump_dptxpkt_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------DPTx packet information--------\n");
	/* Add more contents here */

	return 0;
}

static int dump_dptxpkt_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dptxpkt_show, inode->i_private);
}

static const struct proc_ops dump_dptxpkt_pops = {
	.proc_open = dump_dptxpkt_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump DPTX HW registers */
static int dump_dptxreg_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------DPTx Regs dump--------\n");
	/* Add more contents here */

	return 0;
}

static int dump_dptxreg_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dptxreg_show, inode->i_private);
}

static const struct proc_ops dump_dptxreg_pops = {
	.proc_open = dump_dptxreg_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

struct dp_clkmsr {
	int idx;
	const char *name;
};

static const struct dp_clkmsr clkmsr_a9[] = {
	{0, "cts_sys_clk"},
	{1, "cts_axi_clk"},
	{49, "hdmi_vx1_pix_clk"},
	{50, "vid_pll_div_clk_out"},
	{51, "cts_enc0_if_clk"},
	{52, "cts_enc1_clk"},
	{53, "cts_enc0_clk"},
	{56, "vid_pll1_div_clk_out"},
	{61, "cts_vpu_clk"},
	{62, "cts_vpu_clkb"},
	{63, "cts_vpu_clkb_tmp"},
	{66, "cts_vapbclk"},
	{117, "aux_clk_o"},
	{130, "cts_dptx_apb2_clk"},
	{131, "cts_dptx_aud_clk"},
	{138, "pixel0_pll_clkout"},
	{139, "pixel1_pll_clkout"},
	{143, "audio_todptx_mclk"},
	{144, "dptx_lnk_clk"},
	{145, "edptx_lnk_clk_tx"},
};

/* dump dp clocks' measurement */
static int dump_clkmsr_show(struct seq_file *s, void *p)
{
	int i = 0;
	int len = ARRAY_SIZE(clkmsr_a9);
	int value = 0;

	seq_puts(s, "\n--------DPTx clock measurement--------\n");
	for (i = 0; i < len; i++) {
		value = meson_clk_measure(clkmsr_a9[i].idx);
		seq_printf(s, "[%d] %s %d\n", clkmsr_a9[i].idx, clkmsr_a9[i].name, value);
	}

	return 0;
}

static int dump_clkmsr_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_clkmsr_show, inode->i_private);
}

static const struct proc_ops dump_clkmsr_pops = {
	.proc_open = dump_clkmsr_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump dptx basic config */
static int dump_dptx_basic_config_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------DPTx basic config information--------\n");
	/* Add more contents here */

	return 0;
}

static int dump_dptx_basic_config_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dptx_basic_config_show, inode->i_private);
}

static const struct proc_ops dump_dptx_basic_config_pops = {
	.proc_open = dump_dptx_basic_config_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump DPRx Raw Edid data */
static int dump_dprx_edid_show(struct seq_file *s, void *p)
{
	char *buf = NULL;
	int len;
	struct dptx_common *tx_comm = s->private;

	seq_puts(s, "\n--------DPRx Raw EDID data--------\n");
	len = 2048;
	buf = kzalloc(len,  GFP_KERNEL);
	if (!buf) {
		seq_puts(s, "dp edid show kzalloc failed\n");
		return -1;
	}
	meson_tx_show_rawedid(tx_comm->base.edid_buf, buf, len);
	seq_printf(s, buf);
	kfree(buf);
	return 0;
}

static int dump_dprx_edid_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dprx_edid_show, inode->i_private);
}

static const struct proc_ops dump_dprx_edid_pops = {
	.proc_open = dump_dprx_edid_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump edid parsing */
static int dump_dprx_edid_parsing_show(struct seq_file *s, void *p)
{
	char *buf = NULL;
	int len;
	struct dptx_common *tx_comm = s->private;

	seq_puts(s, "\n--------DPRx EDID parsing--------\n");
	len = 2048;
	buf = kzalloc(len, GFP_KERNEL);
	if (!buf) {
		seq_puts(s, "dp edid parsing kzalloc failed\n");
		return -1;
	}
	meson_tx_edid_print_rx_cap(&tx_comm->base.rxcap, buf, len);
	seq_printf(s, buf);
	kfree(buf);

	return 0;
}

static int dump_dprx_edid_parsing_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dprx_edid_parsing_show, inode->i_private);
}

static const struct proc_ops dump_dprx_edid_parsing_pops = {
	.proc_open = dump_dprx_edid_parsing_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump dprx DPCD data */
static int dump_dprx_dpcd_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------DPRx Raw DPCD data--------\n");
	/* Add more contents here */

	return 0;
}

static int dump_dprx_dpcd_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dprx_dpcd_show, inode->i_private);
}

static const struct proc_ops dump_dprx_dpcd_pops = {
	.proc_open = dump_dprx_dpcd_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump the parse of DPCD data*/
static int dump_dprx_dpcd_parsing_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------DPRx DPCD parsing--------\n");
	/* Add more contents here */

	return 0;
}

static int dump_dprx_dpcd_parsing_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dprx_dpcd_parsing_show, inode->i_private);
}

static const struct proc_ops dump_dprx_dpcd_parsing_pops = {
	.proc_open = dump_dprx_dpcd_parsing_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump all above dptx status */
static int dptx_dump_show(struct seq_file *s, void *v)
{
	dump_regs_show(s, v);
	dump_dp_phy_pll_show(s, v);
	dump_dptxpkt_show(s, v);
	dump_dptxreg_show(s, v);
	dump_clkmsr_show(s, v);
	dump_dptx_basic_config_show(s, v);
	dump_dprx_edid_show(s, v);
	dump_dprx_edid_parsing_show(s, v);
	dump_dprx_dpcd_show(s, v);
	dump_dprx_dpcd_parsing_show(s, v);
	return 0;
}

static int dump_dptx_open(struct inode *inode, struct file *file)
{
	return single_open(file, dptx_dump_show, inode->i_private);
}

static const struct proc_ops dump_dptx_pops = {
	.proc_open = dump_dptx_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

static struct dptx_dbg_files_s dptx_dbg_files[] = {
	{"bus_reg", S_IFREG | 0444, &dump_bus_reg_pops},
	{"phy_pll_reg", S_IFREG | 0444,	&dump_dp_phy_pll_reg_pops},
	{"dppkt_info", S_IFREG | 0444, &dump_dptxpkt_pops},
	{"clks", S_IFREG | 0444, &dump_clkmsr_pops},
	{"output_info", S_IFREG | 0444,	&dump_dptx_basic_config_pops},
	{"dptx_reg", S_IFREG | 0444, &dump_dptxreg_pops},
	{"rawedid", S_IFREG | 0444, &dump_dprx_edid_pops},
	{"edid_parsing", S_IFREG | 0444, &dump_dprx_edid_parsing_pops},
	{"rawdpcd", S_IFREG | 0444, &dump_dprx_dpcd_pops},
	{"dpcd_parsing", S_IFREG | 0444, &dump_dprx_dpcd_parsing_pops},
	{"dptx_dump", S_IFREG | 0444, &dump_dptx_pops},
};

struct dptx_dbg_files_s *dptx20_get_dbg_files_s(void)
{
	return dptx_dbg_files;
}

int dptx20_get_dbg_files_count(void)
{
	return ARRAY_SIZE(dptx_dbg_files);
}
