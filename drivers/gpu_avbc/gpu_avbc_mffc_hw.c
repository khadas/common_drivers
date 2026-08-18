// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/dma-buf.h>
#include <linux/mutex.h>
#include <linux/printk.h>
#include <linux/device.h>
#include <linux/export.h>
#include <linux/delay.h>

#include "gpu_avbc_internal.h"
#include "gpu_avbc_mffc_hw.h"

/* ====================== Global Hardware Device ====================== */

static struct gpu_avbc_mffc_hw_device *g_hw_dev;

/* Hardware capabilities - initialized at runtime from device tree */
static struct gpu_avbc_hw_caps g_mffc_hw_caps = {
	.name = "MFFC",
	.max_channels = GPU_AVBC_MAX_CHANNEL_DEFAULT, /* Updated by gpu_avbc_mffc_hw_init */
	.has_8bit_10bit_limit = true,
	.limit_mode = GPU_AVBC_LIMIT_MODE_BYPASS,
	.dynamic_enable_hw = false,
};

/* ====================== Hardware Reset Functions ====================== */

/**
 * gpu_avbc_mffc_hw_reset_hevc_ipp_top_cntl() - Reset HEVC IPP TOP control
 * V11: set 0x1A for different size support
 */
void gpu_avbc_mffc_hw_reset_hevc_ipp_top_cntl(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(1, GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_REG));
	writel(GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_INIT_V11_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_mcrcc_ctl() - Reset MCRCC control registers
 */
void gpu_avbc_mffc_hw_reset_mcrcc_ctl(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(0, GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MCRCC_CTL1_REG));
	writel(GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_RST_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_REG));
	writel(0, GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_mcrcc_perfmon_ctl() - Reset MCRCC perfmon control registers
 */
void gpu_avbc_mffc_hw_reset_mcrcc_perfmon_ctl(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_RST_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_REG));
	writel(0, GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_decomp_perfmon() - Reset decompression performance monitor
 */
void gpu_avbc_mffc_hw_reset_decomp_perfmon(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(GPU_AVBC_MCR_HEVCD_MPP_DECOMP_PERFMON_CTL_RST_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_DECOMP_PERFMON_CTL_REG));
	writel(0, GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_DECOMP_PERFMON_CTL_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_axiurg_ctl() - Reset AXI urgency control
 */
void gpu_avbc_mffc_hw_reset_axiurg_ctl(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_dyn_cache() - Reset dynamic cache
 */
void gpu_avbc_mffc_hw_reset_dyn_cache(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_decomp_ctl() - Reset decompression control
 */
void gpu_avbc_mffc_hw_reset_decomp_ctl(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_REG));
}

/**
 * gpu_avbc_mffc_hw_reset_lcu_config() - Reset LCU configuration
 */
void gpu_avbc_mffc_hw_reset_lcu_config(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	writel(GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_VALUE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_REG));
}

/**
 * gpu_avbc_mffc_hw_reset() - Full hardware reset
 *
 * Reset sequence based on Confluence documentation:
 * 1. Reset HEVC IPP TOP control (V11: 0x1A)
 * 2. Reset MCRCC
 * 3. Reset performance monitor
 * 4. Reset AXI urgency
 * 5. Reset dynamic cache (0x2B)
 * 6. Reset decomp control (0x10)
 * 7. Reset LCU config (0x40)
 */
void gpu_avbc_mffc_hw_reset(void)
{
	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;
	/* reset mcr and config as multi channel */
	gpu_avbc_mffc_hw_reset_hevc_ipp_top_cntl();
	/* init */
	gpu_avbc_mffc_hw_reset_mcrcc_ctl();
	gpu_avbc_mffc_hw_reset_decomp_ctl();
	/*reset hitrate pcont*/
	gpu_avbc_mffc_hw_reset_mcrcc_perfmon_ctl();
	gpu_avbc_mffc_hw_reset_decomp_perfmon();
	/* ctl */
	gpu_avbc_mffc_hw_reset_axiurg_ctl();
	gpu_avbc_mffc_hw_reset_dyn_cache();
	/* hitrate pcont */
	gpu_avbc_mffc_hw_reset_lcu_config();
	/* config bypass dummy */
	gpu_avbc_mffc_hw_set_bypass_dummy(GPU_AVBC_DUMMY_8BIT_Y,
		GPU_AVBC_DUMMY_8BIT_UV);
}

/* ====================== Hardware Control ====================== */

/**
 * gpu_avbc_mffc_hw_enable() - Enable/disable MCR hardware
 * @enable: true to enable, false to disable
 */
int gpu_avbc_mffc_hw_enable(bool enable)
{
	unsigned int timeout = 0;
	unsigned int timeout_delay = 0;

	if (!g_hw_dev || !g_hw_dev->mali_mcr_regs)
		return -EIO;

	while (gpu_hw_active_status()) {
		fsleep(GPU_ACTIVE_CHECK_DELAY_INTERVAL_US);
		timeout_delay += GPU_ACTIVE_CHECK_DELAY_INTERVAL_US;
		if (timeout_delay > GPU_ACTIVE_CHECK_DELAY_TIMEOUT_US)
			break;
	}

	if (timeout_delay > GPU_ACTIVE_CHECK_DELAY_TIMEOUT_US) {
		while (gpu_hw_active_status()) {
			usleep_range(GPU_ACTIVE_CHECK_SLEEP_INTERVAL_US,
				     2 * GPU_ACTIVE_CHECK_SLEEP_INTERVAL_US);
			timeout += 1;
			if (timeout > GPU_ACTIVE_CHECK_SLEEP_TIMEOUT_MS) {
				pr_info("wait gpu idle timeout(%d ms) before enable/disable MCR\n",
					GPU_ACTIVE_CHECK_SLEEP_TIMEOUT_MS);
				return -EIO;
			}
		}
	}

	if (enable)
		writel(GPU_AVBC_MALI_MCR_CTRL_ENABLE_BIT,
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CTRL_REG));
	else
		writel(0, GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CTRL_REG));
	if (timeout_delay <= GPU_ACTIVE_CHECK_DELAY_TIMEOUT_US)
		pr_info("wait gpu idle before enable/disable MCR use %d us,delay timeout limit is: %d us\n",
			timeout_delay, GPU_ACTIVE_CHECK_DELAY_TIMEOUT_US);
	else
		pr_info("wait gpu idle before enable/disable MCR use %d ms,sleep timeout limit is: %d ms\n",
			timeout, GPU_ACTIVE_CHECK_SLEEP_TIMEOUT_MS);
	return 0;
}

/**
 * gpu_avbc_mffc_hw_disable() - Disable MCR hardware
 * @deprecated: Use gpu_avbc_mffc_hw_enable(false) instead
 */
void gpu_avbc_mffc_hw_disable(void)
{
	gpu_avbc_mffc_hw_enable(false);
}

/* ====================== Hardware Access Helpers ====================== */

/**
 * gpu_avbc_mffc_hw_set_format() - Set channel format
 */
static void gpu_avbc_mffc_hw_set_format(int channel, int format)
{
	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	writel(GPU_AVBC_CHANNEL_INDEX(channel),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FORMAT_SELECT_REG));
	writel(format,
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FORMAT_VALUE_REG));
}

/**
 * gpu_avbc_mffc_hw_set_gpu_wxh() - Set GPU width x height
 */
static void gpu_avbc_mffc_hw_set_gpu_wxh(int channel, u32 width, u32 height)
{
	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	writel(GPU_AVBC_CHANNEL_INDEX(channel),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_GPU_WXH_SELECT_REG));
	writel(GPU_AVBC_PACK_WIDTH_HEIGHT(width, height),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_GPU_WXH_VALUE_REG));
}

/**
 * gpu_avbc_mffc_hw_set_gpu_avbc_wxh() - Set AVBC width x height
 */
static void gpu_avbc_mffc_hw_set_gpu_avbc_wxh(int channel, u32 width, u32 height)
{
	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	writel(GPU_AVBC_CHANNEL_INDEX(channel),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_GPU_AVBC_WXH_SELECT_REG));
	writel(GPU_AVBC_PACK_WIDTH_HEIGHT(width, height),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_GPU_AVBC_WXH_VALUE_REG));
}

/**
 * gpu_avbc_mffc_hw_set_fake_addr() - Set fake address for channel
 */
static void gpu_avbc_mffc_hw_set_fake_addr(int channel, dma_addr_t fake_addr)
{
	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	writel(GPU_AVBC_CHANNEL_INDEX(channel),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FAKE_ADDR_SELECT_REG));
	writel(GPU_AVBC_FAKE_ADDR_HIGH(fake_addr),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FAKE_ADDR_HIGH_REG));
	writel(GPU_AVBC_FAKE_ADDR_LOW(fake_addr),
	       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FAKE_ADDR_LOW_REG));
}

/**
 * gpu_avbc_mffc_hw_set_channel_addr() - Set AVBC address table entry with 64-bit support
 *
 * FIX: Handle 64-bit addresses properly:
 * 1. Write high 2 bits of address to GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG (0xfe01a060)
 * 2. Write low 32 bits to table using standard table write sequence
 *
 * According to hardware spec:
 * - 0xfe01a060[9:8]: avcc_header high 2bit
 * - Table write sequence for single channel:
 *   1. 0xfe01a180 set 0x2 | (channel_index << 8)
 *   2. Write 0xfe01a190
 *   3. 0xfe01a180 set 1
 */
static void gpu_avbc_mffc_hw_set_channel_addr(int channel, u64 addr)
{
	u32 reg_val;
	u32 addr_high_bits;
	u32 addr_low_32;

	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return;

	/* Extract high 2 bits (bits 33:32) for 64-bit address support */
	addr_high_bits = (addr >> 32) & 0x3;  /* Get bits 33:32 */
	addr_low_32 = (u32)addr;              /* Get low 32 bits */

	/* Write high 2 bits to GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG (0xfe01a060) */
	if (addr > 0xFFFFFFFFULL) {
		/* Read-modify-write to preserve other bits */
		reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev,
			GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG));
		reg_val &= ~GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_MASK;
		reg_val |= (addr_high_bits <<
			GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_SHIFT);
		writel(reg_val, GPU_AVBC_MCR_REG(g_hw_dev,
			GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG));
		pr_debug("64-bit address 0x%llx: high bits 0x%x written to 0x%x\n",
			 addr, addr_high_bits, reg_val);
	}

	/* Write low 32 bits to table using single channel write sequence */
	/* Step 1: Set table configuration with channel index */
	writel(GPU_AVBC_MCR_TBL_CONF_WRITE_INDEX | (GPU_AVBC_CHANNEL_INDEX(channel) << 8),
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR_REG));

	/* Step 2: Write table data (address shifted right by 5) */
	writel(GPU_AVBC_MCR_AVBC_ADDR_TO_TABLE_DATA(addr_low_32),
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_DATA_REG));

	/* Step 3: Enable write */
	writel(GPU_AVBC_MCR_TBL_CONF_WRITE_ENABLE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR_REG));
}

/**
 * gpu_avbc_mffc_hw_get_channel_addr() - Get AVBC address table entry for specific channel
 *
 * According to hardware spec for single channel read:
 * 1. 0xfe01a180 set (channel_index << 8)
 * 2. Read 0xfe01a190
 * 3. 0xfe01a180 set 1
 * 4. Read 0xfe01a060[9:8] for high 2 bits
 *
 * Returns: 64-bit AVBC address for the specified channel
 */
static u64 gpu_avbc_mffc_hw_get_channel_addr(int channel)
{
	u32 reg_val;
	u32 addr_low_32;
	u32 addr_high_bits;
	u64 addr;

	if (!g_hw_dev || !g_hw_dev->mcr_regs)
		return 0;

	/* Step 1: Set table configuration with channel index (without write index flag) */
	writel(GPU_AVBC_CHANNEL_INDEX(channel) << 8,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR_REG));

	/* Step 2: Read table data (address shifted right by 5) */
	addr_low_32 = readl(GPU_AVBC_MCR_REG(g_hw_dev,
			GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_DATA_REG));

	/* Step 3: Enable read */
	writel(GPU_AVBC_MCR_TBL_CONF_WRITE_ENABLE,
	       GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR_REG));

	/* Step 4: Read high 2 bits from GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG (0xfe01a060) */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG));
	addr_high_bits = (reg_val & GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_MASK) >>
			 GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_SHIFT;

	/* Reconstruct 64-bit address: low 32 bits are from table (shifted left by 5),
	 * high 2 bits (bits 33:32) are from addr_high_bits
	 */
	addr = ((u64)addr_low_32 << 5) | ((u64)addr_high_bits << 32);

	pr_debug("Read channel %d AVBC address: low 0x%08x, high bits 0x%x, full 0x%llx\n",
		 channel, addr_low_32, addr_high_bits, addr);

	return addr;
}

/**
 * gpu_avbc_mffc_hw_set_bit_depth() - Set channel bit depth
 */
static void gpu_avbc_mffc_hw_set_bit_depth(int format)
{
	u32 value = GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_8BIT_VALUE;

	if (format == GPU_AVBC_FORMAT_P010)
		value = GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_10BIT_VALUE;

	writel(value, GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_CONFIG_REG));
}

/**
 * gpu_avbc_mffc_hw_enable_channel() - Enable specific channel
 *
 * Uses read-modify-write pattern: read current value, set bit, write back.
 */
static void gpu_avbc_mffc_hw_enable_channel(int channel)
{
	u32 reg_val;
	void __iomem *reg_addr;

	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	if (GPU_AVBC_IS_CHANNEL_LOW(channel))
		reg_addr = GPU_AVBC_MALI_MCR_REG(g_hw_dev,
			GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_LOW_REG);
	else
		reg_addr = GPU_AVBC_MALI_MCR_REG(g_hw_dev,
			GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_HIGH_REG);

	if (!reg_addr)
		return;

	/* Read-modify-write */
	reg_val = readl(reg_addr);
	reg_val |= GPU_AVBC_CHANNEL_BIT(channel);
	writel(reg_val, reg_addr);
}

/**
 * gpu_avbc_mffc_hw_disable_channel() - Disable specific channel
 *
 * Uses read-modify-write pattern: read current value, clear bit, write back.
 */
static void gpu_avbc_mffc_hw_disable_channel(int channel)
{
	u32 reg_val;
	void __iomem *reg_addr;

	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	if (GPU_AVBC_IS_CHANNEL_LOW(channel))
		reg_addr = GPU_AVBC_MALI_MCR_REG(g_hw_dev,
			GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_LOW_REG);
	else
		reg_addr = GPU_AVBC_MALI_MCR_REG(g_hw_dev,
			GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_HIGH_REG);

	if (!reg_addr)
		return;

	/* Read-modify-write */
	reg_val = readl(reg_addr);
	reg_val &= ~GPU_AVBC_CHANNEL_BIT(channel);
	writel(reg_val, reg_addr);
}

/* ====================== Channel Operations ====================== */

/**
 * gpu_avbc_mffc_hw_bind_channel() - Bind and configure a hardware channel
 *
 * v3: First parameter is channel_id (core allocates channel before calling)
 *
 * Note: Channel state (width, height, etc.) is managed by
 * gpu_avbc_core.c in g_channels[]. This function only configures
 * hardware registers.
 */
int gpu_avbc_mffc_hw_bind_channel(int channel_id, int width, int height,
				 int width_avbc, int height_avbc,
				 dma_addr_t addr_avbc,
				 dma_addr_t fake_addr, int format)
{
	if (channel_id < 0 || channel_id >= g_hw_dev->mcr_max_channel) {
		pr_err("channel_id %d out of range (max=%d)\n",
		       channel_id, g_hw_dev->mcr_max_channel);
		return -EINVAL;
	}

	if (width <= 0 || height <= 0 || width_avbc <= 0 || height_avbc <= 0) {
		pr_err("invalid dimensions: %dx%d avbc %dx%d\n",
		       width, height, width_avbc, height_avbc);
		return -EINVAL;
	}

	if (format < 0 || format >= GPU_AVBC_FORMAT_MAX) {
		pr_err("invalid format %d\n", format);
		return -EINVAL;
	}

	/* Configure hardware registers only.
	 * Channel state is managed by core layer (g_channels[]).
	 */
	gpu_avbc_mffc_hw_set_format(channel_id, format);
	gpu_avbc_mffc_hw_set_gpu_wxh(channel_id, width, height);
	gpu_avbc_mffc_hw_set_gpu_avbc_wxh(channel_id, width_avbc, height_avbc);
	gpu_avbc_mffc_hw_set_fake_addr(channel_id, fake_addr);
	gpu_avbc_mffc_hw_set_channel_addr(channel_id, addr_avbc);
	gpu_avbc_mffc_hw_set_bit_depth(format);
	gpu_avbc_mffc_hw_enable_channel(channel_id);

	pr_info("configured channel %d: %dx%d avbc %dx%d addr 0x%llx fake 0x%llx format %d\n",
		channel_id, width, height, width_avbc, height_avbc,
		addr_avbc, fake_addr, format);

	return 0;
}

/**
 * gpu_avbc_mffc_hw_unbind_channel_by_index() - Unbind channel by index
 *
 * Note: Channel state cleanup is handled by core layer.
 * This function only disables hardware registers.
 */
void gpu_avbc_mffc_hw_unbind_channel_by_index(int channel_id)
{
	if (channel_id < 0 || channel_id >= g_hw_dev->mcr_max_channel) {
		pr_err("invalid channel id %d\n", channel_id);
		return;
	}

	gpu_avbc_mffc_hw_disable_channel(channel_id);
	gpu_avbc_mffc_hw_reset_channel(channel_id);

	pr_info("disabled hardware channel %d\n", channel_id);
}

/**
 * gpu_avbc_mffc_hw_update_channel_by_index() - Update channel configuration
 *
 * v3: Uses channel_id directly (not dmabuf lookup)
 *
 * Uses gpu_avbc_get_channel_ptr() to get current channel state
 * from core layer for width/height updates.
 */
int gpu_avbc_mffc_hw_update_channel_by_index(int channel_id,
					       enum gpu_avbc_config_type config,
					       union gpu_avbc_config_data value)
{
	struct gpu_avbc_channel *ch;

	if (channel_id < 0 || channel_id >= g_hw_dev->mcr_max_channel) {
		pr_err("invalid channel id %d\n", channel_id);
		return -EINVAL;
	}

	/* Get current channel state from core layer */
	ch = gpu_avbc_get_channel_ptr(channel_id);
	if (!ch) {
		pr_err("no channel state for id %d\n", channel_id);
		return -ENOENT;
	}

	switch (config) {
	case GPU_AVBC_CONFIG_WIDTH:
		gpu_avbc_mffc_hw_set_gpu_wxh(channel_id,
					     value.u32_val, ch->height);
		break;
	case GPU_AVBC_CONFIG_HEIGHT:
		gpu_avbc_mffc_hw_set_gpu_wxh(channel_id,
					     ch->width, value.u32_val);
		break;
	case GPU_AVBC_CONFIG_WIDTH_AVBC:
		gpu_avbc_mffc_hw_set_gpu_avbc_wxh(channel_id,
						  value.u32_val, ch->height_avbc);
		break;
	case GPU_AVBC_CONFIG_HEIGHT_AVBC:
		gpu_avbc_mffc_hw_set_gpu_avbc_wxh(channel_id,
						  ch->width_avbc, value.u32_val);
		break;
	case GPU_AVBC_CONFIG_ADDR:
		gpu_avbc_mffc_hw_set_channel_addr(channel_id, value.dma_addr);
		break;
	case GPU_AVBC_CONFIG_FORMAT:
		gpu_avbc_mffc_hw_set_format(channel_id, value.u32_val);
		gpu_avbc_mffc_hw_set_bit_depth(value.u32_val);
		break;
	default:
		pr_err("invalid config type %d\n", config);
		return -EINVAL;
	}

	pr_info("updated channel %d config %d\n", channel_id, config);
	return 0;
}

/**
 * gpu_avbc_mffc_hw_reset_channel() - Reset specific channel
 */
void gpu_avbc_mffc_hw_reset_channel(int channel_id)
{
	if (!g_hw_dev || channel_id >= g_hw_dev->mcr_max_channel)
		return;

	if (GPU_AVBC_IS_CHANNEL_LOW(channel_id))
		writel(GPU_AVBC_CHANNEL_BIT(channel_id),
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CHANNEL_RESET_LOW_REG));
	else
		writel(GPU_AVBC_CHANNEL_BIT(channel_id),
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CHANNEL_RESET_HIGH_REG));
}

/* ====================== Bypass Operations ====================== */

/**
 * gpu_avbc_mffc_hw_bypass_top() - Enable/disable top-level bypass (all channels)
 * @enable: true to enable bypass, false to disable
 */
void gpu_avbc_mffc_hw_bypass_top(bool enable)
{
	if (!g_hw_dev || !g_hw_dev->mali_mcr_regs)
		return;

	if (enable)
		writel(GPU_AVBC_MALI_MCR_TOP_BYPASS_ENABLE_BIT,
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_TOP_BYPASS_REG));
	else
		writel(0, GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_TOP_BYPASS_REG));
}

/**
 * gpu_avbc_mffc_hw_bypass_channel() - Enable/disable bypass for specific channel
 * @channel: Channel ID to bypass/unbypass
 * @enable: true to enable bypass, false to disable
 */
void gpu_avbc_mffc_hw_bypass_channel(int channel, bool enable)
{
	u32 reg_val;
	void __iomem *reg_addr;

	if (!g_hw_dev || channel >= g_hw_dev->mcr_max_channel)
		return;

	if (GPU_AVBC_IS_CHANNEL_LOW(channel))
		reg_addr = GPU_AVBC_MALI_MCR_REG(g_hw_dev,
			GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_LOW_REG);
	else
		reg_addr = GPU_AVBC_MALI_MCR_REG(g_hw_dev,
			GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_HIGH_REG);

	if (!reg_addr)
		return;

	/* Read-modify-write to set or clear the bypass bit */
	reg_val = readl(reg_addr);
	if (enable)
		reg_val |= GPU_AVBC_CHANNEL_BIT(channel);
	else
		reg_val &= ~GPU_AVBC_CHANNEL_BIT(channel);
	writel(reg_val, reg_addr);
}

/**
 * gpu_avbc_mffc_hw_set_bypass_dummy() - Set bypass dummy values
 */
void gpu_avbc_mffc_hw_set_bypass_dummy(u32 dummy_y, u32 dummy_uv)
{
	if (!g_hw_dev || !g_hw_dev->mali_mcr_regs)
		return;

	writel(dummy_y, GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_BYPASS_DUMMY_Y_REG));
	writel(dummy_uv, GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_BYPASS_DUMMY_UV_REG));
}

/**
 * gpu_avbc_mffc_hw_status() - check mffc enable status
 */
bool gpu_avbc_mffc_hw_status(void)
{
	u32 reg_val;
	bool status;

	if (!g_hw_dev || !g_hw_dev->mali_mcr_regs)
		return false;

	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CTRL_REG));
	status = !!(reg_val & GPU_AVBC_MALI_MCR_CTRL_ENABLE_BIT);

	return status;
}

static u32 (*get_gpu_reg_callback)(u32 reg);

void mffc_register_gpu_status_callback(u32 (*fn)(u32))
{
	get_gpu_reg_callback = fn;
}
EXPORT_SYMBOL_GPL(mffc_register_gpu_status_callback);

void mffc_unregister_gpu_status_callback(void)
{
	get_gpu_reg_callback = NULL;
}
EXPORT_SYMBOL_GPL(mffc_unregister_gpu_status_callback);

/**
 * gpu_hw_status() - check GPU active status
 */
bool gpu_hw_active_status(void)
{
	u32 reg_val;
	bool status = true;

	if (get_gpu_reg_callback) {
		reg_val = get_gpu_reg_callback(GPU_AVBC_MALI_STATUS);
		status = !!(reg_val & GPU_AVBC_MALI_STATUS_ACTIVE_BIT);
	}
	return status;
}

/* ====================== Fake Address Management ====================== */

/**
 * gpu_avbc_mffc_hw_alloc_fake_addr() - Allocate fake address
 * @size: Size of buffer to allocate fake address for (used for interval calculation)
 *
 * MFFC-specific implementation using bitmap-based allocation
 * Interval is calculated based on size parameter (aligned to 1MB)
 *
 * Returns: Allocated fake address
 */
dma_addr_t gpu_avbc_mffc_hw_alloc_fake_addr(size_t size)
{
	dma_addr_t base_addr, fake_addr;
	unsigned long start_bit, num_bits;
	int i, found;

	/* Determine base address based on architecture */
#ifdef CONFIG_ARM64
	base_addr = GPU_AVBC_FAKE_ADDR_BASE_ARM64;
#else
	base_addr = GPU_AVBC_FAKE_ADDR_BASE_ARM32;
#endif

	/* Calculate number of 1MB units needed */
	num_bits = (size + GPU_AVBC_FAKE_ADDR_UNIT_1MB - 1) / GPU_AVBC_FAKE_ADDR_UNIT_1MB;
	if (num_bits == 0)
		num_bits = 1; /* At least 1MB */

	if (num_bits > GPU_AVBC_FAKE_ADDR_UNIT_COUNT) {
		pr_err("requested size %zu requires %lu units, exceeds maximum %llu\n",
		       size, num_bits, GPU_AVBC_FAKE_ADDR_UNIT_COUNT);
		return 0;
	}

	/* Get hardware device */
	struct gpu_avbc_mffc_hw_device *hw_dev = gpu_avbc_mffc_hw_get_dev();

	if (!hw_dev) {
		pr_err("MFFC hardware not initialized\n");
		return 0;
	}

	/* Check if bitmap is initialized */
	if (!hw_dev->bitmap_initialized) {
		/* Initialize bitmap if not already done */
		size_t bitmap_size = BITS_TO_LONGS(GPU_AVBC_FAKE_ADDR_UNIT_COUNT) *
			sizeof(unsigned long);

		hw_dev->bitmap = kzalloc(bitmap_size, GFP_KERNEL);
		if (!hw_dev->bitmap)
			return 0;

		spin_lock_init(&hw_dev->bitmap_lock);
		hw_dev->bitmap_initialized = true;
		pr_info("MFFC bitmap fake address allocator initialized\n");
	}

	spin_lock(&hw_dev->bitmap_lock);

	/* Find contiguous free bits in bitmap */
	found = 0;
	start_bit = 0;
	for (i = 0; i <= GPU_AVBC_FAKE_ADDR_UNIT_COUNT - num_bits; i++) {
		if (!test_bit(i, hw_dev->bitmap)) {
			/* Check if we have enough contiguous free bits */
			int j;

			for (j = 1; j < num_bits; j++) {
				if (test_bit(i + j, hw_dev->bitmap))
					break;
			}
			if (j == num_bits) {
				/* Found enough contiguous free bits */
				start_bit = i;
				found = 1;
				break;
			}
			/* Skip ahead since we know bit i+j is set */
			i += j;
		}
	}

	if (!found) {
		spin_unlock(&hw_dev->bitmap_lock);
		pr_err("no contiguous %lu-unit space available in MFFC fake address bitmap\n",
		       num_bits);
		return 0;
	}

	/* Mark bits as allocated */
	for (i = 0; i < num_bits; i++)
		set_bit(start_bit + i, hw_dev->bitmap);

	spin_unlock(&hw_dev->bitmap_lock);

	/* Calculate fake address: base + start_bit * 1MB */
	fake_addr = base_addr + (start_bit * GPU_AVBC_FAKE_ADDR_UNIT_1MB);

	/* Create allocation record */
	struct fake_addr_allocation *alloc = kzalloc(sizeof(*alloc), GFP_KERNEL);

	if (!alloc) {
		/* Allocation record failed, rollback bitmap allocation */
		spin_lock(&hw_dev->bitmap_lock);
		for (i = 0; i < num_bits; i++)
			clear_bit(start_bit + i, hw_dev->bitmap);
		spin_unlock(&hw_dev->bitmap_lock);
		pr_err("failed to allocate record for fake addr 0x%llx\n", fake_addr);
		return 0;
	}

	/* Fill allocation record */
	alloc->fake_addr = fake_addr;
	alloc->size = size;
	alloc->start_bit = start_bit;
	alloc->num_bits = num_bits;
	INIT_LIST_HEAD(&alloc->list);

	/* Add to allocation list */
	spin_lock(&hw_dev->alloc_lock);
	list_add_tail(&alloc->list, &hw_dev->alloc_list);
	hw_dev->alloc_count++;
	spin_unlock(&hw_dev->alloc_lock);

	pr_debug("MFFC allocated fake addr 0x%llx size %zu (units %lu-%lu)\n",
		 fake_addr, size, start_bit, start_bit + num_bits - 1);

	return fake_addr;
}

/**
 * gpu_avbc_mffc_hw_free_fake_addr() - Free fake address
 * @fake_addr: Fake address to free
 */
void gpu_avbc_mffc_hw_free_fake_addr(dma_addr_t fake_addr)
{
	dma_addr_t base_addr;
	unsigned long unit_index;
	struct gpu_avbc_mffc_hw_device *hw_dev;
	struct fake_addr_allocation *alloc, *tmp;
	bool found = false;
	unsigned long i;

	/* Determine base address based on architecture */
#ifdef CONFIG_ARM64
	base_addr = GPU_AVBC_FAKE_ADDR_BASE_ARM64;
#else
	base_addr = GPU_AVBC_FAKE_ADDR_BASE_ARM32;
#endif

	/* Check if fake address is within our range */
	if (fake_addr < base_addr ||
	    fake_addr >= base_addr + GPU_AVBC_FAKE_ADDR_SIZE_2GB) {
		pr_warn("attempt to free fake addr 0x%llx outside MFFC range (0x%llx-0x%llx)\n",
			fake_addr, base_addr, base_addr + GPU_AVBC_FAKE_ADDR_SIZE_2GB - 1);
		return;
	}

	/* Calculate unit index */
	unit_index = (fake_addr - base_addr) / GPU_AVBC_FAKE_ADDR_UNIT_1MB;

	/* Get hardware device */
	hw_dev = gpu_avbc_mffc_hw_get_dev();
	if (!hw_dev) {
		pr_err("MFFC hardware not initialized\n");
		return;
	}

	/* Check if bitmap is initialized */
	if (!hw_dev->bitmap_initialized || !hw_dev->bitmap) {
		pr_warn("MFFC bitmap not initialized, cannot free fake addr 0x%llx\n",
			fake_addr);
		return;
	}

	/* First, try to find allocation record */
	spin_lock(&hw_dev->alloc_lock);
	list_for_each_entry_safe(alloc, tmp, &hw_dev->alloc_list, list) {
		if (alloc->fake_addr == fake_addr) {
			/* Found allocation record */
			found = true;

			/* Clear bits in bitmap */
			spin_lock(&hw_dev->bitmap_lock);
			for (i = 0; i < alloc->num_bits; i++)
				clear_bit(alloc->start_bit + i, hw_dev->bitmap);
			spin_unlock(&hw_dev->bitmap_lock);

			/* Remove from list and free */
			list_del(&alloc->list);
			hw_dev->alloc_count--;
			kfree(alloc);

			pr_info("MFFC freed fake addr 0x%llx (units %d-%d, size %zu)\n",
				fake_addr, alloc->start_bit,
				alloc->start_bit + alloc->num_bits - 1, alloc->size);
			break;
		}
	}
	spin_unlock(&hw_dev->alloc_lock);

	if (found)
		return;

	/* If no allocation record found, fallback to single-bit clearing */
	pr_warn("MFFC no allocation record found for fake addr 0x%llx, attempting single-bit cleanup\n",
		fake_addr);

	spin_lock(&hw_dev->bitmap_lock);

	/* Check if the bit is actually allocated */
	if (!test_bit(unit_index, hw_dev->bitmap)) {
		pr_warn("attempt to free unallocated fake addr 0x%llx (unit %lu)\n",
			fake_addr, unit_index);
		spin_unlock(&hw_dev->bitmap_lock);
		return;
	}

	/* Clear the bit */
	clear_bit(unit_index, hw_dev->bitmap);

	spin_unlock(&hw_dev->bitmap_lock);

	pr_info("MFFC fallback freed fake addr 0x%llx (unit %lu)\n", fake_addr, unit_index);
}

/**
 * gpu_avbc_mffc_hw_dump_allocations() - Dump all fake address allocations for debugging
 *
 * This function prints all active fake address allocations with detailed information
 * including fake address, size, and bitmap unit range.
 */
void gpu_avbc_mffc_hw_dump_allocations(void)
{
	struct gpu_avbc_mffc_hw_device *hw_dev = gpu_avbc_mffc_hw_get_dev();
	struct fake_addr_allocation *alloc;

	if (!hw_dev) {
		pr_err("MFFC hardware not initialized\n");
		return;
	}

	pr_info("=== GPU AVBC MFFC Fake Address Allocations Dump ===\n");
	pr_info("Total allocations: %d\n", hw_dev->alloc_count);

	spin_lock(&hw_dev->alloc_lock);
	if (list_empty(&hw_dev->alloc_list)) {
		pr_info("No active allocations\n");
	} else {
		list_for_each_entry(alloc, &hw_dev->alloc_list, list) {
			pr_info("  Fake Addr: 0x%llx, Size: %zu bytes, Units: %d-%d\n",
				alloc->fake_addr, alloc->size,
				alloc->start_bit, alloc->start_bit + alloc->num_bits - 1);
		}
	}
	spin_unlock(&hw_dev->alloc_lock);

	pr_info("=== End of Allocations Dump ===\n");
}

/* ====================== Hardware Init/Exit ====================== */

/**
 * gpu_avbc_mffc_hw_init() - Initialize MFFC hardware
 * @pdev: Platform device pointer (can be NULL for deferred initialization)
 *
 * Returns: Hardware device pointer or ERR_PTR on error
 *
 * v3: max_channels is read from device tree property
 *     "amlogic,mcr-max-channel". Falls back to default if not specified.
 *     Hardware capabilities (g_mffc_hw_caps.max_channels) are updated
 *     with the actual hardware value for proper channel limit checking.
 *
 * FIX: Handle NULL pdev for deferred initialization
 */
struct gpu_avbc_mffc_hw_device *gpu_avbc_mffc_hw_init(struct platform_device *pdev)
{
	struct device_node *node;
	struct gpu_avbc_mffc_hw_device *hw_dev;
	int ret;
	size_t bitmap_size;
	u32 dynamic_enable_value = 0;
	u32 hw_version = 0;

	/* If pdev is NULL, we cannot initialize hardware yet */
	if (!pdev) {
		pr_warn("MFFC hardware init deferred (no platform device)\n");
		return ERR_PTR(-EPROBE_DEFER);
	}

	node = pdev->dev.of_node;
	if (!node) {
		pr_err("No device tree node found\n");
		return ERR_PTR(-ENODEV);
	}

	hw_dev = devm_kzalloc(&pdev->dev, sizeof(*hw_dev), GFP_KERNEL);
	if (!hw_dev)
		return ERR_PTR(-ENOMEM);

	hw_dev->dev = &pdev->dev;

	/* Parse device tree - use devm_ioremap for automatic cleanup */
	hw_dev->mcr_regs = devm_of_iomap(&pdev->dev, node, 0, NULL);
	if (!hw_dev->mcr_regs) {
		pr_err("Failed to map MCR registers\n");
		return ERR_PTR(-ENOMEM);
	}

	hw_dev->mali_mcr_regs = devm_of_iomap(&pdev->dev, node, 1, NULL);
	if (!hw_dev->mali_mcr_regs) {
		pr_err("Failed to map Mali MCR registers\n");
		return ERR_PTR(-ENOMEM);
	}

	/* Read max_channels from device tree (hardware-specific) */
	ret = of_property_read_u32(node, "amlogic,mcr-max-channel",
				   &hw_dev->mcr_max_channel);
	if (ret) {
		pr_info("Using default max channels: %d\n",
			 GPU_AVBC_MAX_CHANNEL_DEFAULT);
		hw_dev->mcr_max_channel = GPU_AVBC_MAX_CHANNEL_DEFAULT;
	}

	/* Clamp to maximum supported */
	if (hw_dev->mcr_max_channel > GPU_AVBC_MAX_CHANNEL_DEFAULT) {
		pr_warn("max_channels %d exceeds maximum %d, clamping\n",
			 hw_dev->mcr_max_channel, GPU_AVBC_MAX_CHANNEL_DEFAULT);
		hw_dev->mcr_max_channel = GPU_AVBC_MAX_CHANNEL_DEFAULT;
	}

	/* Initialize bitmap */
	bitmap_size = BITS_TO_LONGS(GPU_AVBC_FAKE_ADDR_UNIT_COUNT) * sizeof(unsigned long);
	hw_dev->bitmap = kzalloc(bitmap_size, GFP_KERNEL);
	if (!hw_dev->bitmap) {
		pr_err("failed to allocate bitmap for fake address allocator\n");
		return 0;
	}
	spin_lock_init(&hw_dev->bitmap_lock);
	hw_dev->bitmap_initialized = true;
	pr_info("MFFC bitmap fake address allocator initialized\n");

	/* Initialize allocation record management */
	INIT_LIST_HEAD(&hw_dev->alloc_list);
	spin_lock_init(&hw_dev->alloc_lock);
	hw_dev->alloc_count = 0;
	pr_info("MFFC allocation record management initialized\n");

	/* Update global hardware capabilities with actual max_channels
	 * This ensures gpu_avbc_hw_register() gets the correct value
	 */
	g_mffc_hw_caps.max_channels = hw_dev->mcr_max_channel;

	/* Read max_channels from device tree (hardware-specific) */
	ret = of_property_read_u32(node, "amlogic,dynamic-enable-hw",
				   &dynamic_enable_value);
	if (ret)
		pr_info("dynamic_enable_hw disable\n");
	g_mffc_hw_caps.dynamic_enable_hw = !!dynamic_enable_value;

	/* Read hw_version from device tree (hardware-specific) */
	ret = of_property_read_u32(node, "hw_version",
				   &hw_version);
	if (ret)
		pr_info("no hw_version config\n");
	hw_dev->hw_version = hw_version;

	hw_dev->initialized = true;
	g_hw_dev = hw_dev;

	pr_info("MFFC hardware initialized: max_channels=%u hw version:%d\n",
		 hw_dev->mcr_max_channel, hw_version);

	return hw_dev;
}

/**
 * gpu_avbc_mffc_hw_exit() - Cleanup MFFC hardware
 * @dev: Hardware device pointer
 */
void gpu_avbc_mffc_hw_exit(struct gpu_avbc_mffc_hw_device *dev)
{
	struct fake_addr_allocation *alloc, *tmp;

	if (!dev)
		return;

	/* Clean up allocation records */
	spin_lock(&dev->alloc_lock);
	list_for_each_entry_safe(alloc, tmp, &dev->alloc_list, list) {
		list_del(&alloc->list);
		kfree(alloc);
	}
	dev->alloc_count = 0;
	spin_unlock(&dev->alloc_lock);

	/* free fake addr bitmap */
	kfree(dev->bitmap);
	dev->bitmap_initialized = false;

	dev->initialized = false;
	g_hw_dev = NULL;

	/* Disable hardware */
	gpu_avbc_mffc_hw_disable();

	/* No need to manually unmap registers - devm_of_iomap handles it */
	pr_info("MFFC hardware exited\n");
}

/**
 * gpu_avbc_mffc_hw_get_dev() - Get global hardware device pointer
 */
struct gpu_avbc_mffc_hw_device *gpu_avbc_mffc_hw_get_dev(void)
{
	return g_hw_dev;
}

/* ====================== Hardware Ops Registration ====================== */

/* MFFC hardware operations */
static struct gpu_avbc_hw_caps *gpu_avbc_mffc_get_caps(void)
{
	return &g_mffc_hw_caps;
}

/* Forward declarations for init/exit functions */
static int gpu_avbc_mffc_hw_ops_init(struct platform_device *pdev);
static void gpu_avbc_mffc_hw_ops_exit(void);

static const struct gpu_avbc_hw_ops gpu_avbc_mffc_hw_ops = {
	.name = "MFFC",
	.supported = NULL,
	.init = gpu_avbc_mffc_hw_ops_init,
	.exit = gpu_avbc_mffc_hw_ops_exit,
	.get_caps = gpu_avbc_mffc_get_caps,
	.reset = gpu_avbc_mffc_hw_reset,
	.hw_enable = gpu_avbc_mffc_hw_enable,
	.bypass_top = gpu_avbc_mffc_hw_bypass_top,
	.bypass_channel = gpu_avbc_mffc_hw_bypass_channel,
	.set_bypass_dummy = gpu_avbc_mffc_hw_set_bypass_dummy,
	.hw_status = gpu_avbc_mffc_hw_status,
	.bind_channel = gpu_avbc_mffc_hw_bind_channel,
	.unbind_channel_by_index = gpu_avbc_mffc_hw_unbind_channel_by_index,
	.update_channel_by_index = gpu_avbc_mffc_hw_update_channel_by_index,
	.reset_channel = gpu_avbc_mffc_hw_reset_channel,
	.alloc_fake_addr = gpu_avbc_mffc_hw_alloc_fake_addr,
	.free_fake_addr = gpu_avbc_mffc_hw_free_fake_addr,
	.dump_fake_addr = gpu_avbc_mffc_hw_dump_allocations,
	.dump_regs = gpu_avbc_mffc_hw_dump_regs,
};

/* Implementation of init/exit functions for hardware ops */
static int gpu_avbc_mffc_hw_ops_init(struct platform_device *pdev)
{
	struct gpu_avbc_mffc_hw_device *hw_dev;

	/* Call the actual hardware initialization */
	hw_dev = gpu_avbc_mffc_hw_init(pdev);
	if (IS_ERR(hw_dev))
		return PTR_ERR(hw_dev);

	return 0;
}

static void gpu_avbc_mffc_hw_ops_exit(void)
{
	/* Hardware cleanup is handled by platform driver remove */
}

/**
 * gpu_avbc_mffc_hw_dump_regs() - Dump all hardware registers for debugging
 *
 * This function prints all MCR and Mali MCR registers with detailed descriptions.
 * For channel-related registers, it prints each channel's register values separately.
 * Registers are grouped into two categories:
 * 1. MCR Registers (0xfe01axxx) - General hardware control
 * 2. Mali MCR Registers (0xfe01bxxx) - Channel-specific configuration
 */
void gpu_avbc_mffc_hw_dump_regs(void)
{
	int i;
	u32 reg_val;

	if (!g_hw_dev) {
		pr_err("Hardware not initialized\n");
		return;
	}

	pr_info("=== GPU AVBC MFFC Hardware Register Dump ===\n");
	pr_info("Hardware: %s, Max Channels: %d\n",
		g_mffc_hw_caps.name, g_hw_dev->mcr_max_channel);
	pr_info("\n");

	/* ====================== MCR Registers (0xfe01axxx) ====================== */
	pr_info("--- MCR Registers (0xfe01axxx) ---\n");

	/* HEVC IPP TOP Control Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_REG));
	pr_info("0x%04x: HEVC_IPP_TOP_CNTL = 0x%08x (V11 init value: 0x%08x)\n",
		GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_INIT_V11_VALUE);

	/* LCU Configuration Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_REG));
	pr_info("0x%04x: HEVC_IPP_TOP_LCUCONFIG = 0x%08x (expected: 0x%02x)\n",
		GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_VALUE);

	/* Bit Depth Configuration Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_CONFIG_REG));
	pr_info("0x%04x: HEVC_IPP_BITDEPTH_CONFIG = 0x%08x (8bit:0x%08x, 10bit:0x%08x)\n",
		GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_CONFIG_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_8BIT_VALUE,
		GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_10BIT_VALUE);

	/* AVBC Address High Bits Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG));
	pr_info("0x%04x: HEVCD_MPP_AVBC_ADDR_HIGH = 0x%08x (bits[9:8]=0x%x)\n",
		GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG, reg_val,
		(reg_val & GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_MASK) >>
		GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_SHIFT);

	/* Dynamic Cache Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_REG));
	pr_info("0x%04x: HEVC_IPP_DYN_CACHE = 0x%08x (expected: 0x%02x)\n",
		GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_VALUE);

	/* Decompression Control Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_REG));
	pr_info("0x%04x: HEVCD_MPP_DECOMP_CTL1 = 0x%08x (expected: 0x%02x)\n",
		GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_VALUE);

	/* AXI Urgency Control Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_REG));
	pr_info("0x%04x: HEVCD_MPP_DECOMP_AXIURG_CTL = 0x%08x (expected: 0x%08x)\n",
		GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_VALUE);

	/* MCRCC Control Register */
	reg_val = readl(GPU_AVBC_MCR_REG(g_hw_dev, GPU_AVBC_MCR_HEVCD_MCRCC_CTL1_REG));
	pr_info("0x%04x: HEVCD_MCRCC_CTL1 = 0x%08x (expected: 0x%08x)\n",
		GPU_AVBC_MCR_HEVCD_MCRCC_CTL1_REG, reg_val,
		GPU_AVBC_MCR_HEVCD_MCRCC_CTL1_VALUE);

	pr_info("\n");

	/* ====================== Mali MCR Registers (0xfe01bxxx) ====================== */
	pr_info("--- Mali MCR Registers (0xfe01bxxx) ---\n");

	/* Control Register */
	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CTRL_REG));
	pr_info("0x%04x: MALI_MCR_CTRL = 0x%08x (ENABLE=%d)\n",
		GPU_AVBC_MALI_MCR_CTRL_REG, reg_val,
		!!(reg_val & GPU_AVBC_MALI_MCR_CTRL_ENABLE_BIT));

	/* UV Swap Register */
	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_SWAP_UV_REG));
	pr_info("0x%04x: MALI_MCR_SWAP_UV = 0x%08x (NV21_SWAP=%d, P010_SWAP=%d, NV12_SWAP=%d)\n",
		GPU_AVBC_MALI_MCR_SWAP_UV_REG, reg_val,
		!!(reg_val & GPU_AVBC_MALI_MCR_NV21_SWAP_BIT),
		!!(reg_val & GPU_AVBC_MALI_MCR_P010_SWAP_BIT),
		!!(reg_val & GPU_AVBC_MALI_MCR_NV12_SWAP_BIT));

	/* Dummy Data Registers */
	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_SECURE_FAIL_DUMMY_REG));
	pr_info("0x%04x: SECURE_FAIL_DUMMY = 0x%08x\n",
		GPU_AVBC_MALI_MCR_SECURE_FAIL_DUMMY_REG, reg_val);

	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FAKE_MISS_DUMMY_REG));
	pr_info("0x%04x: FAKE_MISS_DUMMY = 0x%08x\n",
		GPU_AVBC_MALI_MCR_FAKE_MISS_DUMMY_REG, reg_val);

	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_BYPASS_DUMMY_Y_REG));
	pr_info("0x%04x: BYPASS_DUMMY_Y = 0x%08x\n",
		GPU_AVBC_MALI_MCR_BYPASS_DUMMY_Y_REG, reg_val);

	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_BYPASS_DUMMY_UV_REG));
	pr_info("0x%04x: BYPASS_DUMMY_UV = 0x%08x\n",
		GPU_AVBC_MALI_MCR_BYPASS_DUMMY_UV_REG, reg_val);

	/* Top Bypass Register */
	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_TOP_BYPASS_REG));
	pr_info("0x%04x: TOP_BYPASS = 0x%08x (ENABLE=%d)\n",
		GPU_AVBC_MALI_MCR_TOP_BYPASS_REG, reg_val,
		!!(reg_val & GPU_AVBC_MALI_MCR_TOP_BYPASS_ENABLE_BIT));

	/* Channel Enable Registers */
	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_LOW_REG));
	pr_info("0x%04x: CHANNEL_ENABLE_LOW = 0x%08x\n",
		GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_LOW_REG, reg_val);

	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_HIGH_REG));
	pr_info("0x%04x: CHANNEL_ENABLE_HIGH = 0x%08x\n",
		GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_HIGH_REG, reg_val);

	/* Channel Bypass Registers */
	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_LOW_REG));
	pr_info("0x%04x: CHANNEL_BYPASS_LOW = 0x%08x\n",
		GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_LOW_REG, reg_val);

	reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_HIGH_REG));
	pr_info("0x%04x: CHANNEL_BYPASS_HIGH = 0x%08x\n",
		GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_HIGH_REG, reg_val);

	pr_info("\n");

	/* ====================== Channel-Specific Registers ====================== */
	pr_info("--- Channel-Specific Registers ---\n");

	for (i = 0; i < g_hw_dev->mcr_max_channel; i++) {
		/* Select channel for value registers */
		writel(GPU_AVBC_CHANNEL_INDEX(i),
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_GPU_WXH_SELECT_REG));
		reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev,
				GPU_AVBC_MALI_MCR_GPU_WXH_VALUE_REG));
		pr_info("Channel %2d: GPU_WXH = 0x%08x (width=%u, height=%u)\n",
			i, reg_val, reg_val & 0xFFFF, reg_val >> 16);

		writel(GPU_AVBC_CHANNEL_INDEX(i),
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_GPU_AVBC_WXH_SELECT_REG));
		reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev,
				GPU_AVBC_MALI_MCR_GPU_AVBC_WXH_VALUE_REG));
		pr_info("Channel %2d: AVBC_WXH = 0x%08x (width=%u, height=%u)\n",
			i, reg_val, reg_val & 0xFFFF, reg_val >> 16);

		writel(GPU_AVBC_CHANNEL_INDEX(i),
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FORMAT_SELECT_REG));
		reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev,
				GPU_AVBC_MALI_MCR_FORMAT_VALUE_REG));
		pr_info("Channel %2d: FORMAT = 0x%08x\n", i, reg_val);

		writel(GPU_AVBC_CHANNEL_INDEX(i),
		       GPU_AVBC_MALI_MCR_REG(g_hw_dev, GPU_AVBC_MALI_MCR_FAKE_ADDR_SELECT_REG));
		reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev,
				GPU_AVBC_MALI_MCR_FAKE_ADDR_HIGH_REG));
		pr_info("Channel %2d: FAKE_ADDR_HIGH = 0x%08x\n", i, reg_val);
		reg_val = readl(GPU_AVBC_MALI_MCR_REG(g_hw_dev,
				GPU_AVBC_MALI_MCR_FAKE_ADDR_LOW_REG));
		pr_info("Channel %2d: FAKE_ADDR_LOW = 0x%08x\n", i, reg_val);

		/* Read AVBC address for this channel */
		if (g_hw_dev->mcr_regs) {
			u64 avbc_addr = gpu_avbc_mffc_hw_get_channel_addr(i);

			pr_info("Channel %2d: AVBC_ADDR = 0x%016llx\n", i, avbc_addr);
		}

		pr_info("\n");
	}

	pr_info("=== End of Register Dump ===\n");
}

/* Export for hardware registration by gpu_avbc_mffc.c */
const struct gpu_avbc_hw_ops *gpu_avbc_mffc_get_hw_ops(void)
{
	return &gpu_avbc_mffc_hw_ops;
}
