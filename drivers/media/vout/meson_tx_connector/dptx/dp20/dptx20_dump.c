// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_hw_common.h>
#include <linux/amlogic/media/vout/meson_tx_connector/meson_tx_edid.h>
#include <linux/amlogic/clk_measure.h>
#include "dptx_dump.h"
#include "dptx_aux_helper.h"
#include "dpcd_reg.h"
#include <linux/amlogic/media/vout/meson_tx_connector/cea861.h>
#include "dptx_infoframe.h"
#include "dptx20_reg.h"
#include "dptx_hw.h"
#include "dptx20_platform_reg.h"
#include "dptx_hw_opcode.h"
#include "dptx_version.h"

#define DPCD_PARSE_BUF_SIZE 4096
#define EDID_BUF_SIZE 4096

static u32 dptx_phy_addr(struct dptx_hw_common *hw_comm, u32 addr)
{
	u32 index;
	u32 offset;

	index = addr >> BASE_REG_OFFSET;
	offset = addr & (((1 << BASE_REG_OFFSET) - 1));

	return (hw_comm->hw_base.regs_region[index].phy_addr + offset);
}

static void dump32(struct seq_file *s, u32 start, u32 end)
{
	u32 value = 0;
	struct dptx_common *tx_comm = s->private;

	if (!tx_comm || !tx_comm->hw_comm) {
		seq_puts(s, "tx_comm or hw_comm is NULL\n");
		return;
	}

	for (; start <= end; start += 4) {
		value = dptx20_rd_plt_reg(tx_comm->hw_comm, start);
		seq_printf(s, "[0x%08x] = 0x%08x\n",
				dptx_phy_addr(tx_comm->hw_comm, start), value);
	}
}

/* dump VENC registers */
static int dump_regs_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------Bus Regs dump--------\n");
	/*
	 * PWR_CTRL
	 * 0xFE00C000 + (0x001d << 2) = 0xFE00C074
	 * 0xFE00C000 + (0x0025 << 2) = 0xFE00C094
	 */
	dump32(s, PWRCTRL_MEM_PD13, PWRCTRL_MEM_PD13);
	dump32(s, PWRCTRL_MEM_PD21, PWRCTRL_MEM_PD21);

	/*
	 * CLK_CTRL
	 * 0xFE000000 + (0x0030 << 2) - 0xFE000000 + (0x0038 << 2)
	 */
	dump32(s, CLKCTRL_VID_CLK_CTRL, CLKCTRL_HDMI_CLK_CTRL);
	/* 0xFE000000 + (0x00de << 2) = 0xFE000378 */
	dump32(s, CLKCTRL_DPTX_CLK_CTRL, CLKCTRL_DPTX_CLK_CTRL);

	/*
	 * VPU_CTRL
	 * 0xFF500000 + (0x271a << 2) = 0xFF509c68
	 */
	dump32(s, VPU_VIU_VENC_MUX_CTRL, VPU_VIU_VENC_MUX_CTRL);
	/* 0xFF500000 + (0x2786 << 2) - 0xFF500000 + (0x282d << 2) */
	dump32(s, VPU_DISP_VIU0_CTRL, VPU_HDMI_MATRIX_EN_CTRL);
	/*
	 * VPU_HDMI_IF1
	 * The register has an offset of 0x200
	 */
	/* 0xFF500000 + (0x2800 << 2) + 0x200 */
	dump32(s, VPU_HDMI_SETTING + 0x200, VPU_HDMI_SETTING + 0x200);
	/* 0xFF500000 + (0x2802 << 2) + 0x200 */
	dump32(s, VPU_HDMI_FMT_CTRL + 0x200, VPU_HDMI_FMT_CTRL + 0x200);
	/* 0xFF500000 + (0x281c << 2) + 0x200 */
	dump32(s, VPU_HDMI_DITH_CNTL + 0x200, VPU_HDMI_DITH_CNTL + 0x200);

	/*
	 * PAD_CTRL
	 * 0xFE004000 + (0x000b << 2) = 0xFE00402c
	 */
	dump32(s, PADCTRL_PIN_MUX_REGB, PADCTRL_PIN_MUX_REGB);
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
	/*
	 * s->private may be NULL (e.g. when the proc file is opened before
	 * single_open() associates private data), so guard before use.
	 */
	struct dptx_common *tx_comm = s->private;
	struct meson_tx_hw *tx_hw;

	if (!tx_comm || !tx_comm->hw_comm)
		return 0;

	tx_hw = &tx_comm->hw_comm->hw_base;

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
	struct dptx_common *tx_comm = s->private;
	int i, j;
	u8 body[DP_INFOFRAME_TOTAL_SZ] = {0};
	bool pkt_enable = false;
	u32 reg;
	u32 val;
	u8 vc_id;

	if (!tx_comm || !tx_comm->hw_comm)
		return 0;

	vc_id = tx_comm->base.sw_fmt_para.vc_id;

	seq_puts(s, "\n--------DPTx packet information--------\n");
	seq_puts(s, "infoframe[0]-vsif\n");
	seq_puts(s, "infoframe[1]-avi infoframe\n");
	seq_puts(s, "infoframe[2]-spd infoframe\n");
	seq_puts(s, "infoframe[3]-hdr10plus vsif\n");
	seq_puts(s, "infoframe[4]-audio infoframe\n");
	seq_puts(s, "infoframe[5]-vsc\n");
	seq_puts(s, "infoframe[6]-drm infoframe\n\n");
	for (i = 0; i < SDP_BUFFER_MAX_NUM; i++) {
		/* get hardware packet enable status bit */
		if (i < DP_REG_BIT_WIDTH) {
			reg = dptx20_hw_calc_mst_reg(vc_id, DPTX20_SECX_INFOFRAME_ENABLE);
			val = dptx20_reg_read(tx_comm->hw_comm, CORE_LEVEL, reg);
			pkt_enable = !!(val & BIT(i));
		} else {
			reg = dptx20_hw_calc_mst_reg(vc_id, TR_DPTX_SECX_INFOFRAME_ENABLE1);
			val = dptx20_reg_read(tx_comm->hw_comm, CORE_LEVEL, reg);
			pkt_enable = !!(val & BIT(i - DP_REG_BIT_WIDTH));
		}
		seq_printf(s, "dump dp vc_id[%d] infoframe[%d] %s\n", vc_id, i,
				pkt_enable ? "enable" : "disable");
		if (tx_comm->hw_comm->sdp_buf) {
			memcpy(body, &tx_comm->hw_comm->sdp_buf->vc[vc_id].sdp[i],
					DP_INFOFRAME_TOTAL_SZ);
			for (j = 0; j < DP_INFOFRAME_TOTAL_SZ; j += 9)
				seq_printf(s, "%02x%02x%02x%02x%02x%02x%02x%02x%02x\n",
						body[j + 0], body[j + 1], body[j + 2],
						body[j + 3], body[j + 4], body[j + 5],
						body[j + 6], body[j + 7], body[j + 8]);
		}
	}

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

static void dump_core(struct seq_file *s, u32 start, u32 end)
{
	u32 value = 0;
	struct dptx_common *tx_comm = s->private;

	if (!tx_comm || !tx_comm->hw_comm) {
		seq_puts(s, "tx_comm or hw_comm is NULL\n");
		return;
	}

	for (; start <= end; start += 4) {
		value = dptx20_reg_read(tx_comm->hw_comm, CORE_LEVEL, start);
		seq_printf(s, "[0x%08x] = 0x%08x\n", start, value);
	}
}

/*
 * Dump DPTX HW registers
 *
 * Link Configuration Registers (0x000 - 0x038)
 * Transmitter Core Control Registers (0x080 - 0x0c0)
 * Aux Channel Interface Registers (0x100 - 0x160)
 * PHY Configuration and Status Registers (0x280)
 * HDCP Configuration Registers (0x400 - 0x4f4)
 * Multistream Transport Registers (0x500 - 0x52c)
 * DSC Support Settings Registers (0x700 - 0x714)
 * SST/MST Source 0 Settings Registers (0x800 - 0x814)
 * Main Stream Attributes Registers (0x820 - 0x894)
 * SST/MST Source 0 Secondary Channel Registers (0x900 - 0x988)
 * SST/MST Source 0 eDP CRC (0x990 - 0x99c)
 * SST/MST Source 0 Panel Self-Refresh (0x9a0 - 0x9ac)
 * SST/MST Source 0 Panel Self-Refresh 2 (0x9b0 - 0x9f4)
 * MST Source 1 (0xa00 - 0xbf4)
 */
static int dump_dptxreg_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------DPTx Regs dump--------\n");
	/* 0x000 - 0x038 */
	dump_core(s, DPTX20_LINK_BW_SET, DPTX20_CUSTOM_80BIT_PATTERN_79_64);
	/* 0x080 */
	dump_core(s, DPTX20_TRANSMITTER_ENABLE, DPTX20_TRANSMITTER_ENABLE);
	/* 0x090 - 0x09c */
	dump_core(s, DPTX20_SOFT_RESET, DPTX20_HPD_OVER);
	/* 0x0c0 */
	dump_core(s, DPTX20_FORCE_SCRAMBLER_RESET, DPTX20_FORCE_SCRAMBLER_RESET);
	/* 0x0f8 - 0x160 */
	dump_core(s, DPTX20_CORE_FEATURES, DPTX20_LPM_TIMER);
	/* 0x280 */
	dump_core(s, DPTX20_PHY_STATUS, DPTX20_PHY_STATUS);
	/* 0x400 - 0x4f4 */
	dump_core(s, DPTX20_HDCP_ENABLE, DPTX20_HDCP_CONTENT_CONFIG);
	/* 0x500 - 0x52c */
	dump_core(s, DPTX20_MST_ENABLE, DPTX20_MST_LANE_CT_ENABLE);
	/* 0x700 - 0x714 */
	dump_core(s, DPTX20_DSC_COMPRESSION_ENABLE, DPTX20_DSC_PPS_SDP_CONTROL);
	/* 0x800 - 0x894 dp only */
	dump_core(s, DPTX20_SRCX_VIDEO_STREAM_ENABLE, TR_DPTX_SRCX_VID_INTR_TH);
	/* 0x900 - 0x9f4 dp only */
	dump_core(s, DPTX20_SECX_AUDIO_ENABLE, DPTX20_SRCX_EDP_CRC_COUNT);
	/* 0xa00 - 0xa94 dp bds */
	dump_core(s, DPTX20_SRCX_VIDEO_STREAM_ENABLE + DPTX20_MST_SRC1,
			TR_DPTX_SRCX_VID_INTR_TH + DPTX20_MST_SRC1);
	/* 0xb00 - 0xbf4 dp bds */
	dump_core(s, DPTX20_SECX_AUDIO_ENABLE + DPTX20_MST_SRC1,
			DPTX20_SRCX_EDP_CRC_COUNT + DPTX20_MST_SRC1);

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

/* all the name match with meson-clk-msr/measure_summary */
static const struct dp_clkmsr clkmsr_a9[] = {
	{0, "cts_sys_clk"},
	{1, "cts_axi_clk"},
	{49, "hdmi_vx1_pix_clk"},
	{50, "vid_pll_div_clk_out"},
	{51, "cts_enc0_if_clk"},
	{52, "enc1"},
	{53, "enc0"},
	{56, "vid_pll1_div_clk_out"},
	{59, "hdmitx_pixel"},
	{61, "vpu"},
	{62, "vpu_clkb"},
	{63, "vpu_clkb_tmp"},
	{66, "vapb"},
	{83, "hdmitx1_pixel"},
	{84, "hdmitx1_fe"},
	{88, "htx_aes_clk"},
	{117, "aux_clk_o"},
	{130, "dptx_apb2"},
	{131, "dptx_aud"},
	{132, "audio_todptx_bclk"},
	{133, "audio_txhdmitx_bclk"},
	{134, "audio_txhdmitx_mclk"},
	{135, "audio_txhdmitx_spdif_clk"},
	{138, "pixel0_pll_clkout"},
	{139, "pixel1_pll_clkout"},
	{142, "audio_todptx_spdif_clk"},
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
	struct dptx_common *tx_comm = s->private;
	struct meson_tx_dev *tx_dev;
	u8 *conf;
	struct tx_timing *timing = NULL;

	if (!tx_comm)
		return -EINVAL;

	tx_dev = &tx_comm->base;
	seq_puts(s, "\n--------DPTx basic config information--------\n");
	seq_printf(s, "hpd: %d\n", tx_dev->hpd_state);
	seq_printf(s, "is_edp: %d\n", tx_comm->is_edp_core);
	seq_printf(s, "ready: %d\n", tx_dev->ready);
	seq_printf(s, "suspend_flag: %d\n", tx_dev->suspend_flag);

	seq_puts(s, "\n******dp video config******\n");
	seq_printf(s, "display_mode: %s\n", tx_dev->sw_fmt_para.name);
	seq_puts(s, "attr:");
	switch (tx_dev->sw_fmt_para.cs) {
	case HDMI_COLORSPACE_RGB:
		conf = "RGB";
		break;
	case HDMI_COLORSPACE_YUV422:
		conf = "422";
		break;
	case HDMI_COLORSPACE_YUV444:
		conf = "444";
		break;
	case HDMI_COLORSPACE_YUV420:
		conf = "420";
		break;
	default:
		conf = "reserved";
		break;
	}
	seq_printf(s, "%s,", conf);

	switch (tx_dev->sw_fmt_para.cd) {
	case COLORDEPTH_18B:
		conf = "6bit";
		break;
	case COLORDEPTH_24B:
		conf = "8bit";
		break;
	case COLORDEPTH_30B:
		conf = "10bit";
		break;
	case COLORDEPTH_36B:
		conf = "12bit";
		break;
	case COLORDEPTH_42B:
		conf = "14bit";
		break;
	case COLORDEPTH_48B:
		conf = "16bit";
		break;
	default:
		conf = "reserved";
		break;
	}
	seq_printf(s, "%s\n", conf);
	seq_printf(s, "hdr_priority: 0x%x\n", tx_comm->hdr_priority);
	seq_puts(s, "hdr_status:");
	switch (tx_comm->hdr_state->dp_hdr_status) {
	case HDR10:
	case DISPLAY_HDR:
		seq_puts(s, "DISPLAY_HDR");
		break;
	case HDR10_PLUS:
		seq_puts(s, "HDR10_PLUS");
		break;
	default:
		seq_puts(s, "SDR");
		break;
	}
	seq_puts(s, "\n");

	timing = &tx_dev->sw_fmt_para.timing;
	seq_puts(s, "\n***current timing param***\n");
	seq_printf(s, "vic: %d\n", timing->vic);
	if (timing->name)
		seq_printf(s, "name: %s\n", timing->name);
	if (timing->sname)
		seq_printf(s, "sname: %s\n", timing->sname);
	seq_printf(s, "pi_mode: %c\n", timing->pi_mode ? 'P' : 'I');
	seq_printf(s, "h/v_freq: %d/%d\n", timing->h_freq, timing->v_freq);
	seq_printf(s, "pixel_freq: %d\n", timing->pixel_freq);
	seq_printf(s, "h_total: %d\n", timing->h_total);
	seq_printf(s, "h_blank: %d\n", timing->h_blank);
	seq_printf(s, "h_front: %d\n", timing->h_front);
	seq_printf(s, "h_sync: %d\n", timing->h_sync);
	seq_printf(s, "h_back: %d\n", timing->h_back);
	seq_printf(s, "h_active: %d\n", timing->h_active);
	seq_printf(s, "v_total: %d\n", timing->v_total);
	seq_printf(s, "v_blank: %d\n", timing->v_blank);
	seq_printf(s, "v_front: %d\n", timing->v_front);
	seq_printf(s, "v_sync: %d\n", timing->v_sync);
	seq_printf(s, "v_back: %d\n", timing->v_back);
	seq_printf(s, "v_active: %d\n", timing->v_active);
	seq_printf(s, "v_sync_ln: %d\n", timing->v_sync_ln);
	seq_printf(s, "h/v_pol: %d/%d\n", timing->h_pol, timing->v_pol);
	seq_printf(s, "h/v_pict: %d/%d\n", timing->h_pict, timing->v_pict);
	seq_printf(s, "h/v_pixel: %d/%d\n", timing->h_pixel, timing->v_pixel);

	seq_puts(s, "\n******hdcp******\n");
	seq_printf(s, "tx_hdcp_lstore = 0x%x\n", tx_comm->hdcptx_comm.hdcp_lstore);
	seq_printf(s, "tx_hdcp_key_real_store = 0x%x\n", tx_comm->hdcptx_comm.hdcp_key_real_sts);
	seq_printf(s, "dw_hdcp22_cap = %d\n", tx_comm->hdcptx_comm.dw_hdcp22_cap);
	seq_puts(s, "hdcp mode: ");
	switch (tx_comm->hdcptx_comm.hdcp_mode) {
	case 1:
		seq_puts(s, "14");
		break;
	case 2:
		seq_puts(s, "22");
		break;
	default:
		seq_puts(s, "off");
		break;
	}
	seq_puts(s, "\n");

	seq_puts(s, "\n***dts_config_data***\n");
	seq_printf(s, "pxp_mode: %d\n\r", tx_dev->pxp_mode);
	seq_printf(s, "enc_idx: %d\n", tx_dev->enc_idx);
	seq_printf(s, "clk_idx: %d\n", tx_dev->clk_idx);
	seq_printf(s, "dev_idx: %d\n", tx_comm->dev_idx);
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
	int len = EDID_BUF_SIZE;
	struct dptx_common *tx_comm = s->private;

	if (!tx_comm) {
		pr_err("%s: tx_comm is NULL\n", __func__);
		return -EINVAL;
	}

	seq_puts(s, "\n--------DPRx Raw EDID data--------\n");
	buf = kzalloc(len,  GFP_KERNEL);
	if (!buf) {
		seq_puts(s, "dp edid show kzalloc failed\n");
		return -1;
	}
	meson_tx_show_rawedid(tx_comm->base.edid_buf, buf,
			tx_comm->base.conn_dev.connector_type, len);
	seq_printf(s, "%s", buf);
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
	int len = EDID_BUF_SIZE;
	struct dptx_common *tx_comm = s->private;

	if (!tx_comm) {
		seq_puts(s, "dp edid parsing tx_comm is NULL\n");
		return -EINVAL;
	}

	seq_puts(s, "\n--------DPRx EDID parsing--------\n");
	buf = kzalloc(len, GFP_KERNEL);
	if (!buf) {
		seq_puts(s, "dp edid parsing kzalloc failed\n");
		return -1;
	}
	meson_tx_edid_print_rx_cap(&tx_comm->base.rxcap, buf, len);
	seq_printf(s, "%s", buf);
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

/* dump dispayid parsing */
static int dump_dprx_displayid_parsing_show(struct seq_file *s, void *p)
{
	char *buf = NULL;
	int len = EDID_BUF_SIZE;
	struct dptx_common *tx_comm = s->private;

	if (!tx_comm) {
		seq_puts(s, "dp displayid parsing tx_comm is null\n");
		return -1;
	}

	seq_puts(s, "\n--------DPRx DisplayID parsing--------\n");
	buf = kzalloc(len, GFP_KERNEL);
	if (!buf) {
		seq_puts(s, "dp displayid parsing kzalloc failed\n");
		return -1;
	}
	meson_tx_displayid_print_rx_cap(&tx_comm->base.rxcap.disp_id_cap, buf, len);
	seq_printf(s, "%s", buf);
	kfree(buf);

	return 0;
}

static int dump_dprx_displayid_parsing_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dprx_displayid_parsing_show, inode->i_private);
}

static const struct proc_ops dump_dprx_displayid_parsing_pops = {
	.proc_open = dump_dprx_displayid_parsing_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump dprx DPCD data */
static int dump_dprx_dpcd_show(struct seq_file *s, void *p)
{
	struct dptx_common *tx_comm = s->private;
	int cnt = 0;

	if (!tx_comm)
		return -EINVAL;

	seq_puts(s, "\n--------DPRx Raw DPCD Data--------\n");
	for (cnt = 0; cnt < ARRAY_SIZE(tx_comm->base.dpcd_buf); cnt++)
		seq_printf(s, "aux[%d] = 0x%x\n", cnt, tx_comm->base.dpcd_buf[cnt]);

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

/*
 * DPCD Register descriptor
 * @addr: dpcd reg addr
 * @name: dpcd reg name
 * @min_rev: Supports the initial DPCD version of this register (e.g., 0x12 represents 1.2).
 * @max_rev: Supports the end of the DPCD version for this register (0xFF represents unlimited).
 * @decode: The decoding function receives the dpcd raw data pointer, the current register value,
 * and the output buffer
 */
struct dpcd_reg_desc {
	u16 addr;
	const char *name;
	u8 min_rev;
	u8 max_rev;
	const char *(*decode)(const u8 *dpcd, u8 value, char *buf, size_t len);
};

/* Get the version string based on dpcd[0] */
static const char *dpcd_version_str(u8 rev)
{
	switch (rev) {
	case DP_DPCD_REV_10:
		return "1.0";
	case DP_DPCD_REV_11:
		return "1.1";
	case DP_DPCD_REV_12:
		return "1.2";
	case DP_DPCD_REV_13:
		return "1.3";
	case DP_DPCD_REV_14:
		return "1.4";
	default:
		return "Unknown";
	}
}

/* 0x000: DPCD_REV */
static const char *decode_dpcd_rev(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	snprintf(buf, len, "DPCD %s", dpcd_version_str(value));
	return buf;
}

/* 0x001: MAX_LINK_RATE */
static const char *decode_max_link_rate(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	u8 rev = dpcd[DP_DPCD_REV];

	switch (value) {
	case DP_LINK_BW_1_62:
		snprintf(buf, len, "1.62 Gbps (RBR)");
		break;
	case DP_LINK_BW_2_7:
		snprintf(buf, len, "2.70 Gbps (HBR)");
		break;
	case DP_LINK_BW_5_4:
		snprintf(buf, len, "5.40 Gbps (HBR2)");
		break;
	case DP_LINK_BW_8_1:
		/* HBR3 is only valid in DPCD version 1.3 and above */
		if (rev >= DP_DPCD_REV_13)
			snprintf(buf, len, "8.10 Gbps (HBR3)");
		else
			snprintf(buf, len, "Reserved (0x%02x) for DPCD %s",
					value, dpcd_version_str(rev));
		break;
	case DP_LINK_RATE_TABLE:
		snprintf(buf, len, "eDP Rate Table (eDP only)");
		break;
	default:
		snprintf(buf, len, "Unknown (0x%02x)", value);
		break;
	}
	return buf;
}

/* 0x002: MAX_LANE_COUNT */
static const char *decode_max_lane_count(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	u8 lane_count = value & DP_MAX_LANE_COUNT_MASK;
	bool enhanced = !!(value & DP_ENHANCED_FRAME_CAP);
	/* DPCD 1.2+ */
	bool tps3 = !!(value & DP_TPS3_SUPPORTED);
	u8 rev = dpcd[DP_DPCD_REV];

	snprintf(buf, len, "%d lanes%s%s",
			lane_count,
			enhanced ? ", Enhanced Framing" : "",
			(rev >= DP_DPCD_REV_12 && tps3) ? ", TPS3 supported" : "");
	return buf;
}

/* 0x003: DP_MAX_DOWNSPREAD */
static const char *decode_max_downspread(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	bool supported = !!(value & DP_SUP_MAX_DOWNSPREAD);
	bool tps4 = !!(value & DP_TPS4_SUPPORTED);

	snprintf(buf, len, "0.005 Downspread %s%s",
			supported ? "Supported" : "Not Supported",
			tps4 ? ", TPS4 supported" : "");
	return buf;
}

/* 0x004: DP_NORP */
static const char *decode_norp(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	u8 num_rec_ports = value & DP_NOPR_MASK;
	bool dp_5v_pwr_cap = !!(value & DP_5V_DP_PWR_CAP);
	bool dp_12v_pwr_cap = !!(value & DP_12V_DP_PWR_CAP);
	bool dp_18v_pwr_cap = !!(value & DP_18V_DP_PWR_CAP);

	snprintf(buf, len, "Number of Receiver Ports%s%s%s%s", num_rec_ports ? ">=2" : "=1",
			dp_5v_pwr_cap ? ", SUPPORT_5V_PWR_CAP" : "",
			dp_12v_pwr_cap ? ", SUPPORT_12V_PWR_CAP" : "",
			dp_18v_pwr_cap ? ", SUPPORT 18V_PWR_CAP" : "");
	return buf;
}

/* 0x005: DP_DOWNSTREAMPORT_PRESENT */
static const char *decode_downstream_port_present(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	bool present = !!(value & DP_DWN_STRM_PORT_PRESENT);
	u8 port_type = (value & DP_DWN_STRM_PORT_TYPE_MASK);
	bool format_conversion = !!(value & DP_FORMAT_CONVERSION);
	bool dfp_cap = !!(value & DP_DETAILED_CAP_INFO_AVAILABLE);
	const char *type_str;

	switch (port_type) {
	case DP_DWN_STRM_PORT_TYPE_DP:
		type_str = "DP";
		break;
	case DP_DWN_STRM_PORT_TYPE_ANALOG:
		type_str = "Analog/VGA/DVI-I";
		break;
	case DP_DWN_STRM_PORT_TYPE_TMDS:
		type_str = "DVI/HDMI/DP++";
		break;
	case DP_DWN_STRM_PORT_TYPE_OTHER:
		type_str = "Others";
		break;
	default:
		type_str = "Unknown";
		break;
	}

	snprintf(buf, len, "Present=%d, Type=%s, Format_Conversion=%d, %s",
			present, type_str, format_conversion,
			dfp_cap ? "DFP Cap 4 bytes per port" : "DFP Cap 1 bytes per port");
	return buf;
}

/* 0x006: DP_MAIN_LINK_CHANNEL_CODING */
static const char *decode_main_link_channel_coding(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	bool support = !!(value & DP_CAP_ANSI_8B10B);

	snprintf(buf, len, "ANSI 8B/10B %s ", support ? "Supported" : "Not Supported");
	return buf;
}

/* 0x007: DP_DOWN_STREAM_PORT_COUNT */
static const char *decode_downstream_port_count(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	u8 count = value & DP_PORT_COUNT_MASK;
	bool oui_supported = !!(value & DP_OUI_SUPPORT);

	snprintf(buf, len, "Port Count=%d, OUI=%d", count, oui_supported);
	return buf;
}

/* 0x008: DP_RECEIVE_PORT_0_CAP_0 */
static const char *decode_receive_port0_cap0(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	bool local_edid = !!(value & DP_LOCAL_EDID_PRESENT);
	bool associated = !!(value & DP_ASSOCIATED_TO_PRECEDING_PORT);

	snprintf(buf, len, "Local EDID=%d, Associated=%d", local_edid, associated);
	return buf;
}

/* 0x009: DP_RECEIVE_PORT_0_CAP_1 */
static const char *decode_receive_port0_cap1(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	snprintf(buf, len, "Buffer Size (0x%02X)", (value + 1) * 32);
	return buf;
}

/* 0x00A: DP_RECEIVE_PORT_1_CAP_0 */
static const char *decode_receive_port1_cap0(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	snprintf(buf, len, "Reserved (0x%02X)", value);
	return buf;
}

/* 0x00B: DP_RECEIVE_PORT_1_CAP_1 */
static const char *decode_receive_port1_cap1(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	snprintf(buf, len, "Reserved (0x%02X)", value);
	return buf;
}

/* 0x00C: DP_I2C_SPEED_CAP */
static const char *decode_i2c_speed_cap(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	const char *cap_str;

	switch (value) {
	case DP_I2C_SPEED_1K:
		cap_str = "1Kbps";
		break;
	case DP_I2C_SPEED_5K:
		cap_str = "5Kbps";
		break;
	case DP_I2C_SPEED_10K:
		cap_str = "10Kbps";
		break;
	case DP_I2C_SPEED_100K:
		cap_str = "100Kbps";
		break;
	case DP_I2C_SPEED_400K:
		cap_str = "400Kbps";
		break;
	case DP_I2C_SPEED_1M:
		cap_str = "1Mbps";
		break;
	default:
		cap_str = "Reserved";
		break;
	}
	snprintf(buf, len, "I2C Speed Capability: %s", cap_str);
	return buf;
}

/* 0x00D: DP_EDID_CONFIGURATION */
static const char *decode_edid_configuration(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	snprintf(buf, len, "Reserved (0x%02X)", value);
	return buf;
}

/* 0x00E: DP_TRAINING_AUX_RD_INTERVAL */
static const char *decode_training_aux_rd_interval(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	u8 interval = value & DP_TRAINING_AUX_RD_MASK;
	bool extended = !!(value & DP_EXTENDED_RECEIVER_CAP_FIELD_PRESENT);

	snprintf(buf, len, "Interval=%d, Extended Cap=%d",
			interval, extended);
	return buf;
}

/* 0x00F: DP_ADAPTER_CAP */
static const char *decode_adapter_cap(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	bool force_load = !!(value & DP_FORCE_LOAD_SENSE_CAP);
	bool alternate_i2c = !!(value & DP_ALTERNATE_I2C_PATTERN_CAP);

	snprintf(buf, len, "Force Load Sense=%d, Alternate I2C=%d",
			force_load, alternate_i2c);
	return buf;
}

/* 0x021: DP_MSTM_CAP */
static const char *decode_mstm_cap(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	bool mst = !!(value & DP_MST_CAP);

	snprintf(buf, len, "MST Support=%d", mst);
	return buf;
}

/* 0x080: DP_DOWNSTREAM_PORT_0 */
static const char *decode_dfp0_cap(const u8 *dpcd, u8 value, char *buf, size_t len)
{
	u8 dfpx_type = value & DP_DS_PORT_TYPE_MASK;
	bool dpfx_hpd = !!(value & DP_DS_PORT_HPD);
	const char *type_str;

	switch (dfpx_type) {
	case DP_DS_PORT_TYPE_DP:
		type_str = "DisplayPort";
		break;
	case DP_DS_PORT_TYPE_VGA:
		type_str = "Analog VGA";
		break;
	case DP_DS_PORT_TYPE_DVI:
		type_str = "DVI";
		break;
	case DP_DS_PORT_TYPE_HDMI:
		type_str = "HDMI";
		break;
	case DP_DS_PORT_TYPE_NON_EDID:
		type_str = "Others";
		break;
	case DP_DS_PORT_TYPE_WIRELESS:
		type_str = "Wireless";
		break;
	default:
		type_str = "Reserved";
		break;
	}

	snprintf(buf, len, "DFPX_Type is %s, %s", type_str,
			dpfx_hpd ? "DFP is HPD-aware" : "DFP is not HPD-aware");
	return buf;
}

static const struct dpcd_reg_desc dpcd_regs[] = {
	/* Receiver Capability (0x000 - 0x00F) */
	{ DP_DPCD_REV, "DPCD_REV", 0x10, 0xFF, decode_dpcd_rev },
	{ DP_MAX_LINK_RATE, "MAX_LINK_RATE", 0x10, 0xFF, decode_max_link_rate },
	{ DP_MAX_LANE_COUNT, "MAX_LANE_COUNT", 0x10, 0xFF, decode_max_lane_count },
	{ DP_MAX_DOWNSPREAD, "MAX_DOWNSPREAD", 0x10, 0xFF, decode_max_downspread },
	{ DP_NORP, "NORP", 0x10, 0xFF, decode_norp },
	{ DP_DOWNSTREAMPORT_PRESENT, "DOWNSTREAM_PORT_PRESENT", 0x10, 0xFF,
			decode_downstream_port_present },
	{ DP_MAIN_LINK_CHANNEL_CODING, "MAIN_LINK_CHANNEL_CODING", 0x10, 0xFF,
			decode_main_link_channel_coding },
	{ DP_DOWN_STREAM_PORT_COUNT, "DOWN_STREAM_PORT_COUNT", 0x10, 0xFF,
			decode_downstream_port_count },
	{ DP_RECEIVE_PORT_0_CAP_0, "RECEIVE_PORT0_CAP0", 0x10, 0xFF,
			decode_receive_port0_cap0 },
	{ DP_RECEIVE_PORT_0_BUFFER_SIZE, "RECEIVE_PORT0_CAP1", 0x10, 0xFF,
			decode_receive_port0_cap1 },
	{ DP_RECEIVE_PORT_1_CAP_0, "RECEIVE_PORT1_CAP0", 0x10, 0xFF,
			decode_receive_port1_cap0 },
	{ DP_RECEIVE_PORT_1_BUFFER_SIZE, "RECEIVE_PORT1_CAP1", 0x10, 0xFF,
			decode_receive_port1_cap1 },
	{ DP_I2C_SPEED_CAP, "I2C_SPEED_CAP", 0x10, 0xFF, decode_i2c_speed_cap },
	{ DP_EDP_CONFIGURATION_CAP, "EDID_CONFIGURATION", 0x10, 0xFF,
			decode_edid_configuration },
	{ DP_TRAINING_AUX_RD_INTERVAL, "TRAINING_AUX_RD_INTERVAL", 0x10, 0xFF,
			decode_training_aux_rd_interval },
	{ DP_ADAPTER_CAP, "ADAPTER_CAP", 0x10, 0xFF, decode_adapter_cap },
	/* Receiver Capability (0x021) */
	{ DP_MSTM_CAP, "MSTM_CAP", 0x10, 0xFF, decode_mstm_cap },
	/* Receiver Capability (0x080) */
	{ DP_DOWNSTREAM_PORT_0, "DP_DOWNSTREAM_PORT_0", 0x10, 0xFF, decode_dfp0_cap },
};

static int dpcd_parse_to_buf(const u8 *dpcd, size_t size, char *buf, size_t buf_len)
{
	const struct dpcd_reg_desc *desc;
	const char *str;
	u8 rev;
	int total = 0;
	int i;

	if (!dpcd || !buf || !buf_len || size < 1)
		return -EINVAL;

	rev = dpcd[DP_DPCD_REV];
	total += snprintf(buf + total, buf_len - total,
					"======= DPCD Dump (Version %s, rev=0x%02X) =======\n",
					dpcd_version_str(rev), rev);

	/* Ensure have at least 64 bytes remaining for the final line and safety margin */
	for (i = 0; i < ARRAY_SIZE(dpcd_regs) && total < (int)buf_len - 64; i++) {
		char decode_buf[256];

		desc = &dpcd_regs[i];
		if (rev < desc->min_rev || rev > desc->max_rev)
			continue;
		/* Check if register address is within buffer range */
		if (desc->addr >= size) {
			total += snprintf(buf + total, buf_len - total,
					"0x%04X  %-24s  <out of range>\n",
					desc->addr, desc->name);
			continue;
		}

		if (desc->decode) {
			str = desc->decode(dpcd, dpcd[desc->addr], decode_buf, sizeof(decode_buf));
		} else {
			snprintf(decode_buf, sizeof(decode_buf), "0x%02X", dpcd[desc->addr]);
			str = decode_buf;
		}

		total += snprintf(buf + total, buf_len - total,
				"0x%04X  %-24s  0x%02X  %s\n",
				desc->addr, desc->name, dpcd[desc->addr], str);
	}

	total += snprintf(buf + total, buf_len - total,
			"=================================================\n");
	return total;
}

/* dump the parse of DPCD data*/
static int dump_dprx_dpcd_parsing_show(struct seq_file *s, void *p)
{
	char *buf = NULL;
	int len = DPCD_PARSE_BUF_SIZE;
	struct dptx_common *tx_comm = s->private;
	int ret;

	/*
	 * tx_comm is already checked for NULL here before any dereference,
	 * which protects the later access of tx_comm->base.dpcd_buf.
	 */
	if (!tx_comm)
		return -EINVAL;

	buf = kzalloc(len, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	seq_puts(s, "\n--------DPRx DPCD parsing--------\n");

	ret = dpcd_parse_to_buf(tx_comm->base.dpcd_buf, sizeof(tx_comm->base.dpcd_buf), buf, len);
	if (ret > 0)
		seq_printf(s, "%s", buf);

	kfree(buf);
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

static int decode_dptx_hw(struct seq_file *s, struct dptx_hw_status_st *hw_st)
{
	u32 value = 0;
	struct dptx_common *tx_comm = NULL;

	if (!s || !hw_st)
		return -EINVAL;

	tx_comm = s->private;
	if (!tx_comm || !tx_comm->hw_comm)
		return -EINVAL;

	value = dptx20_reg_read(tx_comm->hw_comm, CORE_LEVEL, hw_st->hw_reg_addr);
	seq_printf(s, "[0x%03x]=0x%08x %s\n", hw_st->hw_reg_addr, value, hw_st->hw_reg_name + 7);
	hw_st->decode_dptx_reg(s, value);
	seq_puts(s, "\n");

	return 0;
}

static void decode_dptx_bw_set(struct seq_file *s, u32 reg_val)
{
	char *msg;

	switch (reg_val) {
	case 0x06:
		msg = "1.62";
		break;
	case 0x0A:
		msg = "2.7";
		break;
	case 0x14:
		msg = "5.4";
		break;
	case 0x1E:
		msg = "8.1";
		break;
	default:
		msg = "";
		break;
	}
	seq_printf(s, "  %sGpbs\n", msg);
}

static void decode_dptx_lane_count_set(struct seq_file *s, u32 reg_val)
{
	char *msg;

	switch (reg_val) {
	case 1:
		msg = "1";
		break;
	case 2:
		msg = "2";
		break;
	case 4:
		msg = "4";
		break;
	default:
		msg = "";
		break;
	}
	seq_printf(s, "  %s lane%s\n", msg, reg_val > 1 ? "s" : "");
}

static void decode_dptx_lane_remap(struct seq_file *s, u32 reg_val)
{
	if (reg_val == 0) {
		seq_puts(s, "  direct mapping\n");
		return;
	}
	if (reg_val & BIT(19))
		seq_puts(s, "  invert lane3\n");
	if (reg_val & BIT(18))
		seq_puts(s, "  invert lane2\n");
	if (reg_val & BIT(17))
		seq_puts(s, "  invert lane1\n");
	if (reg_val & BIT(16))
		seq_puts(s, "  invert lane0\n");
	if (reg_val & BIT(8)) {
		seq_puts(s, "  remap enable\n");
		seq_printf(s, "  internal lane%lu to PHY lane3\n", (reg_val & GENMASK(7, 6)) >> 6);
		seq_printf(s, "  internal lane%lu to PHY lane2\n", (reg_val & GENMASK(5, 4)) >> 4);
		seq_printf(s, "  internal lane%lu to PHY lane1\n", (reg_val & GENMASK(3, 2)) >> 2);
		seq_printf(s, "  internal lane%lu to PHY lane0\n", (reg_val & GENMASK(1, 0)) >> 0);
	}
}

static void decode_dptx_transmit_en(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  output enable: %d\n", reg_val);
}

static void decode_dptx_hpd_over(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  hpd_over: %d\n", !!(reg_val & BIT(1)));
	if (reg_val & BIT(1))
		seq_printf(s, "  hpd_force: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_hpd_input_st(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  hpd_input: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_mst_en(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  mst enable: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_mst_active(struct seq_file *s, u32 reg_val)
{
	if (reg_val & GENMASK(3, 0)) {
		seq_puts(s, "  input stream ");
		if (reg_val & BIT(3))
			seq_puts(s, "3");
		if (reg_val & BIT(2))
			seq_puts(s, "2");
		if (reg_val & BIT(1))
			seq_puts(s, "1");
		if (reg_val & BIT(0))
			seq_puts(s, "-");
		seq_puts(s, " active\n");
	}
}

static void decode_dptx_vstream_en(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  video stream enable: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_secstream_en(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  secondary packets enable: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_src_input_st(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  oddeven: %d\n", !!(reg_val & BIT(3)));
	seq_printf(s, "  display en: %d\n", !!(reg_val & BIT(2)));
	seq_printf(s, "  hsync: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  vsync: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_msa_htotal(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA htotal: %d\n", reg_val);
}

static void decode_dptx_msa_vtotal(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA vtotal: %d\n", reg_val);
}

static void decode_dptx_msa_pol(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA vsync pol: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  MSA hsync pol: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_msa_hsw(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA hsync width: %d\n", reg_val);
}

static void decode_dptx_msa_vsw(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA vsync width: %d\n", reg_val);
}

static void decode_dptx_msa_hres(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA hactive: %d\n", reg_val);
}

static void decode_dptx_msa_vres(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA vactive: %d\n", reg_val);
}

static void decode_dptx_msa_hstart(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA hsync+hback: %d\n", reg_val);
}

static void decode_dptx_msa_vstart(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  MSA vsync+vback: %d\n", reg_val);
}

static void decode_dptx_tu_config(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  frac_symbols: 0x%lx\n", (reg_val & GENMASK(27, 24)) >> 24);
	seq_printf(s, "  symbols per tu: 0x%lx\n", (reg_val & GENMASK(22, 16)) >> 16);
	seq_printf(s, "  transfer unit size: 0x%lx\n", (reg_val & GENMASK(6, 2)) >> 2);
}

static void decode_dptx_usr_ctrl(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  error status toggle: %d\n", !!(reg_val & BIT(3)));
	seq_printf(s, "  bypass no video delay: %d\n", !!(reg_val & BIT(2)));
	seq_printf(s, "  user stream enable no vsync: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  user spare mode enable: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_fifo_st(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  fifo overflow: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  fifo error: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_framing_st(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  data underflow: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  vbi timing error: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_audio_en(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  audio mute: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  audio packet enable: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_audio_input_sel(struct seq_file *s, u32 reg_val)
{
	char *msg;

	switch (reg_val & GENMASK(1, 0)) {
	case 0:
		msg = "i2s";
		break;
	case 1:
		msg = "dma";
		break;
	case 2:
		msg = "apb host write";
		break;
	case 3:
	default:
		msg = "spdif";
		break;
	}

	seq_printf(s, "  audio source select: %s\n", msg);
}

static void decode_dptx_audio_fifo_overflow(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  audio fifo overflow: %d\n", !!(reg_val & BIT(0)));
}

static void decode_dptx_packet_count(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  count of secondary packets: %d\n", reg_val);
}

static void decode_dptx_spdif_st(struct seq_file *s, u32 reg_val)
{
	seq_printf(s, "  SPDIF input lane 3 status: %d\n", !!(reg_val & BIT(3)));
	seq_printf(s, "  SPDIF input lane 2 status: %d\n", !!(reg_val & BIT(2)));
	seq_printf(s, "  SPDIF input lane 1 status: %d\n", !!(reg_val & BIT(1)));
	seq_printf(s, "  SPDIF input lane 0 status: %d\n", !!(reg_val & BIT(0)));
}

static int dump_dptx_hw_status_show(struct seq_file *s, void *p)
{
	int i;
	struct dptx_common *tx_comm = s->private;
	struct dptx_hw_status_st hw_st[] = {
		{REG_ADDR_STR(DPTX20_LINK_BW_SET), decode_dptx_bw_set},
		{REG_ADDR_STR(DPTX20_LANE_COUNT_SET), decode_dptx_lane_count_set},
		{REG_ADDR_STR(DPTX20_LANE_REMAP), decode_dptx_lane_remap},
		{REG_ADDR_STR(DPTX20_TRANSMITTER_ENABLE), decode_dptx_transmit_en},
		{REG_ADDR_STR(DPTX20_HPD_OVER), decode_dptx_hpd_over},
		{REG_ADDR_STR(DPTX20_HPD_INPUT_STATE), decode_dptx_hpd_input_st},
		{REG_ADDR_STR(DPTX20_MST_ENABLE), decode_dptx_mst_en},
		{REG_ADDR_STR(DPTX20_MST_ACTIVE), decode_dptx_mst_active},
		{REG_ADDR_STR(DPTX20_SRCX_VIDEO_STREAM_ENABLE), decode_dptx_vstream_en},
		{REG_ADDR_STR(DPTX20_SRCX_SECONDARY_STREAM_ENABLE), decode_dptx_secstream_en},
		{REG_ADDR_STR(DPTX20_SRCX_INPUT_STATUS), decode_dptx_src_input_st},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_HTOTAL), decode_dptx_msa_htotal},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_VTOTAL), decode_dptx_msa_vtotal},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_POLARITY), decode_dptx_msa_pol},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_HSWIDTH), decode_dptx_msa_hsw},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_VSWIDTH), decode_dptx_msa_vsw},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_HRES), decode_dptx_msa_hres},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_VRES), decode_dptx_msa_vres},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_HSTART), decode_dptx_msa_hstart},
		{REG_ADDR_STR(DPTX20_SRCX_MAIN_STREAM_VSTART), decode_dptx_msa_vstart},
		{REG_ADDR_STR(DPTX20_SRCX_TU_CONFIG), decode_dptx_tu_config},
		{REG_ADDR_STR(DPTX20_SRCX_USER_SYNC_POLARITY), decode_dptx_src_input_st},
		{REG_ADDR_STR(DPTX20_SRCX_USER_CONTROL), decode_dptx_usr_ctrl},
		{REG_ADDR_STR(DPTX20_SRCX_USER_FIFO_STATUS), decode_dptx_fifo_st},
		{REG_ADDR_STR(DPTX20_SRCX_FRAMING_STATUS), decode_dptx_framing_st},
		{REG_ADDR_STR(DPTX20_SECX_AUDIO_ENABLE), decode_dptx_audio_en},
		{REG_ADDR_STR(DPTX20_SECX_INPUT_SELECT), decode_dptx_audio_input_sel},
		{REG_ADDR_STR(DPTX20_SECX_AUDIO_FIFO_OVERFLOW), decode_dptx_audio_fifo_overflow},
		{REG_ADDR_STR(DPTX20_SECX_PACKET_COUNT), decode_dptx_packet_count},
		{REG_ADDR_STR(DPTX20_SECX_SPDIF_STATUS_READBACK), decode_dptx_spdif_st},
		{REG_ADDR2_STR(DPTX20_SRCX_VIDEO_STREAM_ENABLE), decode_dptx_vstream_en},
		{REG_ADDR2_STR(DPTX20_SRCX_SECONDARY_STREAM_ENABLE), decode_dptx_secstream_en},
		{REG_ADDR2_STR(DPTX20_SRCX_INPUT_STATUS), decode_dptx_src_input_st},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_HTOTAL), decode_dptx_msa_htotal},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_VTOTAL), decode_dptx_msa_vtotal},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_POLARITY), decode_dptx_msa_pol},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_HSWIDTH), decode_dptx_msa_hsw},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_VSWIDTH), decode_dptx_msa_vsw},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_HRES), decode_dptx_msa_hres},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_VRES), decode_dptx_msa_vres},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_HSTART), decode_dptx_msa_hstart},
		{REG_ADDR2_STR(DPTX20_SRCX_MAIN_STREAM_VSTART), decode_dptx_msa_vstart},
		{REG_ADDR2_STR(DPTX20_SRCX_TU_CONFIG), decode_dptx_tu_config},
		{REG_ADDR2_STR(DPTX20_SRCX_USER_SYNC_POLARITY), decode_dptx_src_input_st},
		{REG_ADDR2_STR(DPTX20_SRCX_USER_CONTROL), decode_dptx_usr_ctrl},
		{REG_ADDR2_STR(DPTX20_SRCX_USER_FIFO_STATUS), decode_dptx_fifo_st},
		{REG_ADDR2_STR(DPTX20_SRCX_FRAMING_STATUS), decode_dptx_framing_st},
		{REG_ADDR2_STR(DPTX20_SECX_AUDIO_ENABLE), decode_dptx_audio_en},
		{REG_ADDR2_STR(DPTX20_SECX_INPUT_SELECT), decode_dptx_audio_input_sel},
		{REG_ADDR2_STR(DPTX20_SECX_AUDIO_FIFO_OVERFLOW), decode_dptx_audio_fifo_overflow},
		{REG_ADDR2_STR(DPTX20_SECX_PACKET_COUNT), decode_dptx_packet_count},
		{REG_ADDR2_STR(DPTX20_SECX_SPDIF_STATUS_READBACK), decode_dptx_spdif_st},

	};

	if (WARN_ON(!tx_comm) || WARN_ON(!tx_comm->hw_comm))
		return -EINVAL;

	for (i = 0; i < ARRAY_SIZE(hw_st); i++)
		decode_dptx_hw(s, &hw_st[i]);

	return 0;
}

static int dump_dptx_hw_status_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dptx_hw_status_show, inode->i_private);
}

static const struct proc_ops dump_dptx_hw_status_pops = {
	.proc_open = dump_dptx_hw_status_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

static int dump_dptx_version_show(struct seq_file *s, void *p)
{
	seq_puts(s, "\n--------dptx version--------\n");
	seq_printf(s, "%s\n", GET_DPTX_VER());

	return 0;
}

static int dump_dptx_version_open(struct inode *inode, struct file *file)
{
	return single_open(file, dump_dptx_version_show, inode->i_private);
}

static const struct proc_ops dump_dptx_version_pops = {
	.proc_open = dump_dptx_version_open,
	.proc_read = seq_read,
	.proc_release = single_release,
};

/* dump all above dptx status */
static int dptx_dump_show(struct seq_file *s, void *v)
{
	dump_dptx_version_show(s, v);
	dump_regs_show(s, v);
	dump_dp_phy_pll_show(s, v);
	dump_dptxpkt_show(s, v);
	dump_dptxreg_show(s, v);
	dump_clkmsr_show(s, v);
	dump_dptx_basic_config_show(s, v);
	dump_dprx_edid_show(s, v);
	dump_dprx_edid_parsing_show(s, v);
	dump_dprx_displayid_parsing_show(s, v);
	dump_dprx_dpcd_show(s, v);
	dump_dprx_dpcd_parsing_show(s, v);
	dump_dptx_hw_status_show(s, v);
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
	{"displayid_parsing", S_IFREG | 0444, &dump_dprx_displayid_parsing_pops},
	{"rawdpcd", S_IFREG | 0444, &dump_dprx_dpcd_pops},
	{"dpcd_parsing", S_IFREG | 0444, &dump_dprx_dpcd_parsing_pops},
	{"hw_status", S_IFREG | 0444, &dump_dptx_hw_status_pops},
	{"dptx_version", S_IFREG | 0444, &dump_dptx_version_pops},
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
