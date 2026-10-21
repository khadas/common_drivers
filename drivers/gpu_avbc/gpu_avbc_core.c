// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <linux/dma-buf.h>
#include <linux/debugfs.h>
#include <linux/atomic.h>
#include <linux/device.h>
#include <linux/export.h>
#include <linux/of.h>

#include "gpu_avbc_internal.h"
#include "gpu_avbc_core_debug.h"
#include "gpu_avbc_core_sysfs.h"

/* ====================== Global State ====================== */

/* Channel array - dynamically allocated based on hardware capabilities */
struct gpu_avbc_channel *g_channels;
int g_max_channels;

/* Hardware ops array */
struct gpu_avbc_hw_ops *g_hw_ops[GPU_AVBC_HW_MAX];
struct gpu_avbc_hw_caps g_hw_caps[GPU_AVBC_HW_MAX];

/* Currently active hardware type */
enum gpu_avbc_hw_type g_active_hw_type = GPU_AVBC_HW_MAX;

/* Mutex for protecting global state */
struct mutex gpu_avbc_mutex; /*used for global state*/

/* ====================== Channel Management ====================== */

/**
 * gpu_avbc_find_channel_by_dmabuf() - Find channel by DMA buffer
 * @dmabuf: DMA buffer to search for
 *
 * Returns: Channel ID or -ENOENT
 */
static int gpu_avbc_find_channel_by_dmabuf(struct dma_buf *dmabuf)
{
	int i;

	if (!dmabuf)
		return -EINVAL;

	for (i = 0; i < g_max_channels; i++) {
		if (g_channels[i].dmabuf == dmabuf && g_channels[i].active)
			return i;
	}

	return -ENOENT;
}

/**
 * gpu_avbc_get_free_channel() - Get a free channel slot
 *
 * Returns: Free channel ID or -ENOSPC
 */
static int gpu_avbc_get_free_channel(void)
{
	int i;

	for (i = 0; i < g_max_channels; i++) {
		if (!g_channels[i].active) {
			g_channels[i].active = true;
			g_channels[i].bypass = false;
			return i;
		}
	}

	return -ENOSPC;
}

/**
 * gpu_avbc_check_format_limit() - Check 8bit/10bit format coexistence
 * @format: New channel format
 * @bypass: Output flag indicating if channel should bypass hardware
 *
 * Returns: 0 on success, -EPERM if format conflict and limit_mode is ERROR
 */
static int gpu_avbc_check_format_limit(int format, bool *bypass)
{
	struct gpu_avbc_hw_caps *caps;
	bool is_8bit, is_10bit;
	int i;

	if (!bypass)
		return -EINVAL;

	*bypass = false;

	/* Only check if hardware has this limitation */
	if (g_active_hw_type == GPU_AVBC_HW_MAX)
		return 0;

	caps = &g_hw_caps[g_active_hw_type];
	if (!caps->has_8bit_10bit_limit)
		return 0;

	is_8bit = GPU_AVBC_IS_8BIT_FORMAT(format);
	is_10bit = GPU_AVBC_IS_10BIT_FORMAT(format);

	if (!is_8bit && !is_10bit)
		return 0;

	/* Check if there's a conflicting format already active */
	for (i = 0; i < g_max_channels; i++) {
		if (g_channels[i].active && !g_channels[i].bypass) {
			if (is_8bit && GPU_AVBC_IS_10BIT_FORMAT(g_channels[i].format)) {
				if (caps->limit_mode == GPU_AVBC_LIMIT_MODE_ERROR)
					return -EPERM;
				*bypass = true;
				return 0;
			}
			if (is_10bit && GPU_AVBC_IS_8BIT_FORMAT(g_channels[i].format)) {
				if (caps->limit_mode == GPU_AVBC_LIMIT_MODE_ERROR)
					return -EPERM;
				*bypass = true;
				return 0;
			}
		}
	}

	return 0;
}

static bool channels_active(void)
{
	int i;
	bool active = false;

	/* active channels scan */
	for (i = 0; i < g_max_channels; i++) {
		if (g_channels && g_channels[i].active) {
			active = true;
			break;
		}
	}
	return active;
}

/* ====================== Unified Ops Implementation ====================== */

/**
 * gpu_avbc_unified_bind_channel() - Unified add_channel implementation
 *
 * v3: Core allocates channel_id first, then passes to hardware layer
 * FIX: Check format limits BEFORE allocating channel to avoid affecting format check
 * v4: Added fake_addr parameter for external fake address allocation
 */
static int gpu_avbc_unified_bind_channel(int width, int height, int width_avbc,
					int height_avbc, dma_addr_t addr_avbc,
					struct dma_buf *dmabuf, int format,
					dma_addr_t fake_addr)
{
	struct gpu_avbc_hw_ops *hw_ops;
	int channel_id;
	int ret;
	bool bypass;

	if (!dmabuf) {
		pr_err("dmabuf is NULL\n");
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

	mutex_lock(&gpu_avbc_mutex);

	/* Check if dmabuf already has a channel */
	channel_id = gpu_avbc_find_channel_by_dmabuf(dmabuf);
	if (channel_id >= 0) {
		pr_info("dmabuf %px already on channel %d\n",
			dmabuf, channel_id);
		goto out_unlock;
	}

	/* Check format coexistence limits BEFORE allocating channel */
	ret = gpu_avbc_check_format_limit(format, &bypass);
	if (ret < 0) {
		pr_err("format conflict: %d (limit_mode=error)\n",
		       format);
		mutex_unlock(&gpu_avbc_mutex);
		return ret;
	}

	/* Get free channel slot */
	channel_id = gpu_avbc_get_free_channel();
	if (channel_id < 0) {
		pr_err("no free channels available\n");
		mutex_unlock(&gpu_avbc_mutex);
		return -ENOSPC;
	}

	/* Get active hardware ops */
	hw_ops = g_hw_ops[g_active_hw_type];
	if (!hw_ops) {
		pr_err("no active hardware\n");
		g_channels[channel_id].active = false;
		mutex_unlock(&gpu_avbc_mutex);
		return -ENODEV;
	}

	/* Handle bypass mode */
	if (bypass) {
		pr_warn("channel %d bypassing hardware (format conflict)\n",
			channel_id);
		g_channels[channel_id].active = false;
		mutex_unlock(&gpu_avbc_mutex);
		return -EINVAL;
	}

	/* Store channel info */
	g_channels[channel_id].fake_addr = fake_addr;
	g_channels[channel_id].width = width;
	g_channels[channel_id].height = height;
	g_channels[channel_id].width_avbc = width_avbc;
	g_channels[channel_id].height_avbc = height_avbc;
	g_channels[channel_id].avbc_addr = addr_avbc;
	g_channels[channel_id].format = format;
	g_channels[channel_id].dmabuf = dmabuf;
	g_channels[channel_id].hw_type = g_active_hw_type;

	if (g_hw_caps[g_active_hw_type].dynamic_enable_hw &&
	    !hw_ops->hw_status()) {
		pr_info("first channel bind,reset and enable hw\n");
		hw_ops->reset();
		ret = hw_ops->hw_enable(true);
		if (ret < 0) {
			pr_err("hw enable failed: %d\n", ret);
			g_channels[channel_id].active = false;
			mutex_unlock(&gpu_avbc_mutex);
			return ret;
		}
	}

	/* Configure hardware (if not bypassing) */
	ret = hw_ops->bind_channel(channel_id, width, height,
			  width_avbc, height_avbc,
			  addr_avbc,
			  g_channels[channel_id].fake_addr,
			  format);
	if (ret < 0) {
		pr_err("hw bind_channel failed: %d\n", ret);
		g_channels[channel_id].active = false;
		mutex_unlock(&gpu_avbc_mutex);
		return ret;
	}

out_unlock:
	mutex_unlock(&gpu_avbc_mutex);
	return channel_id;
}

/**
 * gpu_avbc_unified_unbind_channel() - Unified delete_channel by dmabuf
 */
static void gpu_avbc_unified_unbind_channel(struct dma_buf *dmabuf)
{
	struct gpu_avbc_hw_ops *hw_ops;
	int channel_id;

	if (!dmabuf)
		return;

	mutex_lock(&gpu_avbc_mutex);

	channel_id = gpu_avbc_find_channel_by_dmabuf(dmabuf);
	if (channel_id < 0) {
		pr_err("no channel found for dmabuf %px\n", dmabuf);
		mutex_unlock(&gpu_avbc_mutex);
		return;
	}

	hw_ops = g_hw_ops[g_active_hw_type];
	if (hw_ops && !g_channels[channel_id].bypass) {
		/* Unbind hardware channel */
		hw_ops->unbind_channel_by_index(channel_id);
	}

	g_channels[channel_id].active = false;
	g_channels[channel_id].dmabuf = NULL;
	g_channels[channel_id].bypass = false;
	g_channels[channel_id].fake_addr = 0;

	if (hw_ops &&
	    g_hw_caps[g_active_hw_type].dynamic_enable_hw &&
	    !channels_active() && hw_ops->hw_status()) {
		pr_info("last channel unbind,disable hw\n");
		hw_ops->hw_enable(false);
	}

	mutex_unlock(&gpu_avbc_mutex);
}

/**
 * gpu_avbc_unified_update_channel() - Unified update_channel by dmabuf
 *
 * v3: Core looks up channel_id by dmabuf, then calls hw_ops->update_channel_by_index
 * FIX: Keep mutex locked while updating hardware to prevent race conditions
 */
static int gpu_avbc_unified_update_channel(struct dma_buf *dmabuf,
					   enum gpu_avbc_config_type config,
					   union gpu_avbc_config_data value)
{
	struct gpu_avbc_hw_ops *hw_ops;
	int channel_id;
	int ret;

	if (!dmabuf)
		return -EINVAL;

	mutex_lock(&gpu_avbc_mutex);

	channel_id = gpu_avbc_find_channel_by_dmabuf(dmabuf);
	if (channel_id < 0) {
		pr_err("no channel found for dmabuf %px\n", dmabuf);
		mutex_unlock(&gpu_avbc_mutex);
		return -ENOENT;
	}

	if (g_channels[channel_id].bypass) {
		pr_warn("channel %d is bypassed, update ignored\n",
			channel_id);
		mutex_unlock(&gpu_avbc_mutex);
		return 0;
	}

	hw_ops = g_hw_ops[g_active_hw_type];
	if (!hw_ops) {
		mutex_unlock(&gpu_avbc_mutex);
		return -ENODEV;
	}

	/* Update local state */
	switch (config) {
	case GPU_AVBC_CONFIG_WIDTH:
		g_channels[channel_id].width = value.u32_val;
		break;
	case GPU_AVBC_CONFIG_HEIGHT:
		g_channels[channel_id].height = value.u32_val;
		break;
	case GPU_AVBC_CONFIG_WIDTH_AVBC:
		g_channels[channel_id].width_avbc = value.u32_val;
		break;
	case GPU_AVBC_CONFIG_HEIGHT_AVBC:
		g_channels[channel_id].height_avbc = value.u32_val;
		break;
	case GPU_AVBC_CONFIG_ADDR:
		g_channels[channel_id].avbc_addr = value.dma_addr;
		break;
	case GPU_AVBC_CONFIG_FORMAT:
		g_channels[channel_id].format = value.u32_val;
		break;
	default:
		pr_err("invalid config type %d\n", config);
		mutex_unlock(&gpu_avbc_mutex);
		return -EINVAL;
	}

	/* Update hardware while mutex is still held */
	ret = hw_ops->update_channel_by_index(channel_id, config, value);
	mutex_unlock(&gpu_avbc_mutex);
	return ret;
}

/**
 * gpu_avbc_unified_query_channel() - Unified query_channel by dmabuf
 *
 * Query channel information by dmabuf pointer.
 */
static int gpu_avbc_unified_query_channel(struct dma_buf *dmabuf,
					  enum gpu_avbc_config_type config,
					  union gpu_avbc_config_data *value)
{
	int channel_id;

	if (!dmabuf || !value)
		return -EINVAL;

	mutex_lock(&gpu_avbc_mutex);

	channel_id = gpu_avbc_find_channel_by_dmabuf(dmabuf);
	if (channel_id < 0) {
		pr_err("no channel found for dmabuf %px\n", dmabuf);
		mutex_unlock(&gpu_avbc_mutex);
		return -ENOENT;
	}

	/* Query local state */
	switch (config) {
	case GPU_AVBC_CONFIG_WIDTH:
		value->u32_val = g_channels[channel_id].width;
		break;
	case GPU_AVBC_CONFIG_HEIGHT:
		value->u32_val = g_channels[channel_id].height;
		break;
	case GPU_AVBC_CONFIG_WIDTH_AVBC:
		value->u32_val = g_channels[channel_id].width_avbc;
		break;
	case GPU_AVBC_CONFIG_HEIGHT_AVBC:
		value->u32_val = g_channels[channel_id].height_avbc;
		break;
	case GPU_AVBC_CONFIG_ADDR:
		value->dma_addr = g_channels[channel_id].avbc_addr;
		break;
	case GPU_AVBC_CONFIG_FORMAT:
		value->u32_val = g_channels[channel_id].format;
		break;
	case GPU_AVBC_CONFIG_FAKE_ADDR:
		value->dma_addr = g_channels[channel_id].fake_addr;
		break;
	default:
		pr_err("invalid config type %d for query\n", config);
		mutex_unlock(&gpu_avbc_mutex);
		return -EINVAL;
	}

	mutex_unlock(&gpu_avbc_mutex);
	return 0;
}

/**
 * gpu_avbc_unified_reset_channel() - Reset specific channel
 */
static void gpu_avbc_unified_reset_channel(struct dma_buf *dmabuf)
{
	struct gpu_avbc_hw_ops *hw_ops;
	int channel_id;

	mutex_lock(&gpu_avbc_mutex);

	channel_id = gpu_avbc_find_channel_by_dmabuf(dmabuf);

	if (channel_id < 0 || channel_id >= g_max_channels) {
		pr_err("invalid channel id %d\n", channel_id);
		mutex_unlock(&gpu_avbc_mutex);
		return;
	}

	if (!g_channels[channel_id].active) {
		pr_err("channel %d not active\n", channel_id);
		mutex_unlock(&gpu_avbc_mutex);
		return;
	}

	hw_ops = g_hw_ops[g_active_hw_type];
	if (hw_ops && !g_channels[channel_id].bypass)
		hw_ops->reset_channel(channel_id);

	mutex_unlock(&gpu_avbc_mutex);
}

/**
 * gpu_avbc_unified_reset() - Reset all hardware
 */
static void gpu_avbc_unified_reset(void)
{
	struct gpu_avbc_hw_ops *hw_ops;

	hw_ops = g_hw_ops[g_active_hw_type];
	if (!hw_ops) {
		pr_err("no active hardware\n");
		return;
	}

	mutex_lock(&gpu_avbc_mutex);
	hw_ops->reset();
	mutex_unlock(&gpu_avbc_mutex);
}

/**
 * gpu_avbc_unified_is_hw_supported() - Check if hardware is supported
 */
static int gpu_avbc_unified_is_hw_supported(void)
{
	if (g_active_hw_type == GPU_AVBC_HW_MAX)
		return -ENODEV;

	return 0;
}

/* ====================== Fake Address Management Implementation ====================== */
/**
 * gpu_avbc_unified_alloc_fake_addr() - Unified fake address allocation
 * @size: Size of buffer to allocate fake address for (used for interval calculation)
 *
 * External interface for fake address allocation
 * Delegates to hardware layer implementation
 */
static dma_addr_t gpu_avbc_unified_alloc_fake_addr(size_t size)
{
	dma_addr_t fake_addr = 0;
	struct gpu_avbc_hw_ops *hw_ops;

	mutex_lock(&gpu_avbc_mutex);

	/* Get hardware ops */
	hw_ops = g_hw_ops[g_active_hw_type];
	if (!hw_ops || !hw_ops->alloc_fake_addr) {
		pr_err("no hardware available or alloc_fake_addr not implemented\n");
		fake_addr = 0;
		goto out;
	}

	/* Allocate fake address from hardware layer */
	fake_addr = hw_ops->alloc_fake_addr(size);

out:
	mutex_unlock(&gpu_avbc_mutex);
	return fake_addr;
}

/**
 * gpu_avbc_unified_free_fake_addr() - Free fake address
 * @fake_addr: Fake address to free
 *
 * Unified interface for freeing fake addresses.
 * Delegates to hardware layer implementation.
 */
static void gpu_avbc_unified_free_fake_addr(dma_addr_t fake_addr)
{
	struct gpu_avbc_hw_ops *hw_ops;

	if (!fake_addr)
		return;

	mutex_lock(&gpu_avbc_mutex);

	/* Get hardware ops */
	hw_ops = g_hw_ops[g_active_hw_type];
	if (!hw_ops || !hw_ops->free_fake_addr) {
		pr_err("no hardware available or free_fake_addr not implemented\n");
		mutex_unlock(&gpu_avbc_mutex);
		return;
	}

	/* Free fake address through hardware layer */
	hw_ops->free_fake_addr(fake_addr);

	mutex_unlock(&gpu_avbc_mutex);
}

/* ====================== Unified Ops Structure ====================== */

static struct gpu_avbc_ops gpu_avbc_unified_ops = {
	.hw_type = GPU_AVBC_HW_MAX, /* Updated when hardware is selected */
	.bind_channel = gpu_avbc_unified_bind_channel,
	.unbind_channel = gpu_avbc_unified_unbind_channel,
	.update_channel = gpu_avbc_unified_update_channel,
	.query_channel = gpu_avbc_unified_query_channel,
	.reset_channel = gpu_avbc_unified_reset_channel,
	.reset = gpu_avbc_unified_reset,
	.is_hw_supported = gpu_avbc_unified_is_hw_supported,
	.alloc_fake_addr = gpu_avbc_unified_alloc_fake_addr,
	.free_fake_addr = gpu_avbc_unified_free_fake_addr,
};

/* ====================== Public API ====================== */

/**
 * gpu_avbc_get_ops() - Get unified GPU AVBC operations
 *
 * This is the ONLY exported function for external modules.
 */
const struct gpu_avbc_ops *gpu_avbc_get_ops(void)
{
	if (g_active_hw_type == GPU_AVBC_HW_MAX) {
		pr_err("no hardware available\n");
		return NULL;
	}

	return &gpu_avbc_unified_ops;
}
EXPORT_SYMBOL(gpu_avbc_get_ops);

/* ====================== Hardware Registration ====================== */

/**
 * gpu_avbc_hw_register() - Register hardware ops
 * @hw_type: Hardware type
 * @ops: Hardware operations
 *
 * Returns: 0 on success, negative error code on failure
 */
int gpu_avbc_hw_register(enum gpu_avbc_hw_type hw_type,
			 const struct gpu_avbc_hw_ops *ops)
{
	if (hw_type >= GPU_AVBC_HW_MAX || !ops)
		return -EINVAL;

	/* Check for required hardware operations */
	if (!ops->bind_channel || !ops->unbind_channel_by_index ||
	    !ops->update_channel_by_index || !ops->reset_channel ||
	    !ops->reset || !ops->alloc_fake_addr) {
		pr_err("hardware %d missing required operations\n", hw_type);
		return -EINVAL;
	}

	mutex_lock(&gpu_avbc_mutex);

	if (g_hw_ops[hw_type]) {
		pr_warn("hardware %d already registered\n", hw_type);
		mutex_unlock(&gpu_avbc_mutex);
		return -EBUSY;
	}
	g_hw_ops[hw_type] = (struct gpu_avbc_hw_ops *)ops;

	/* Select this hardware if no other is active */
	if (g_active_hw_type == GPU_AVBC_HW_MAX) {
		g_active_hw_type = hw_type;
		gpu_avbc_unified_ops.hw_type = hw_type;
		pr_info("selected hardware: %s\n", ops->name);
	}

	mutex_unlock(&gpu_avbc_mutex);
	return 0;
}

/**
 * gpu_avbc_hw_unregister() - Unregister hardware ops
 * @hw_type: Hardware type
 */
void gpu_avbc_hw_unregister(enum gpu_avbc_hw_type hw_type)
{
	if (hw_type >= GPU_AVBC_HW_MAX)
		return;

	mutex_lock(&gpu_avbc_mutex);

	if (!g_hw_ops[hw_type]) {
		mutex_unlock(&gpu_avbc_mutex);
		return;
	}

	/* Don't unregister if it's the active hardware */
	if (g_active_hw_type == hw_type) {
		pr_warn("cannot unregister active hardware\n");
		mutex_unlock(&gpu_avbc_mutex);
		return;
	}
	pr_info("unregistered hardware: %s\n",
		g_hw_ops[hw_type] ? g_hw_ops[hw_type]->name : "unknown");
	g_hw_ops[hw_type] = NULL;
	mutex_unlock(&gpu_avbc_mutex);
}

/* ====================== Internal API ====================== */

/**
 * gpu_avbc_get_channel() - Get channel info (for debugging)
 * @channel_id: Channel ID
 * @ch: Output channel info
 *
 * Returns: 0 on success, -EINVAL on error
 */
int gpu_avbc_get_channel(int channel_id, struct gpu_avbc_channel *ch)
{
	if (channel_id < 0 || channel_id >= g_max_channels || !ch)
		return -EINVAL;

	memcpy(ch, &g_channels[channel_id], sizeof(*ch));
	return 0;
}

/**
 * gpu_avbc_get_channel_ptr() - Get pointer to channel struct
 * @channel_id: Channel ID
 *
 * Returns: Pointer to channel struct or NULL if invalid
 *
 * Used by hardware layers to access channel state for updates.
 * No mutex protection - caller must hold gpu_avbc_mutex.
 */
struct gpu_avbc_channel *gpu_avbc_get_channel_ptr(int channel_id)
{
	if (channel_id < 0 || channel_id >= g_max_channels)
		return NULL;

	return &g_channels[channel_id];
}

/**
 * gpu_avbc_get_max_channels() - Get maximum channel count
 */
int gpu_avbc_get_max_channels(void)
{
	return g_max_channels;
}

/**
 * gpu_avbc_get_hw_caps() - Get hardware capabilities
 * @hw_type: Hardware type
 *
 * Returns: Pointer to hardware capabilities or NULL
 */
struct gpu_avbc_hw_caps *gpu_avbc_get_hw_caps(enum gpu_avbc_hw_type hw_type)
{
	if (hw_type >= GPU_AVBC_HW_MAX)
		return NULL;

	return &g_hw_caps[hw_type];
}

/* ====================== Core Init/Exit ====================== */
/**
 * gpu_avbc_core_init() - Initialize GPU AVBC core
 */
int gpu_avbc_core_init(void)
{
	int i;
	int ret;

	pr_info("core initializing\n");

	mutex_init(&gpu_avbc_mutex);

	/* Initialize hardware caps with default values */
	for (i = 0; i < GPU_AVBC_HW_MAX; i++) {
		g_hw_caps[i].max_channels = GPU_AVBC_MAX_CHANNEL_DEFAULT;
		g_hw_caps[i].has_8bit_10bit_limit = true;
		g_hw_caps[i].limit_mode = GPU_AVBC_LIMIT_MODE_BYPASS;
		g_hw_caps[i].dynamic_enable_hw = false;
	}

	/* Initialize debugfs */
	gpu_avbc_init_debugfs();

	/* Initialize MFFC hardware module FIRST */
	if (g_active_hw_type == GPU_AVBC_HW_MFFC) {
		ret = gpu_avbc_mffc_init();
		if (ret) {
			pr_err("failed to init MFFC module: %d\n", ret);
			goto err_init;
		}
	} else if (g_active_hw_type == GPU_AVBC_HW_VICP) {
		/* Initialize VICP hardware module (stub) */
		ret = gpu_avbc_vicp_init();
		if (ret) {
			pr_err("failed to init VICP module: %d\n", ret);
			goto err_init;
		}
	}

	pr_info("core initialized\n");
	return 0;

err_init:
	gpu_avbc_exit_debugfs();
	return ret;
}

/**
 * gpu_avbc_core_exit() - Cleanup GPU AVBC core
 */
void gpu_avbc_core_exit(void)
{
	if (g_active_hw_type == GPU_AVBC_HW_VICP)
		gpu_avbc_vicp_exit();
	else if (g_active_hw_type == GPU_AVBC_HW_MFFC)
		gpu_avbc_mffc_exit();
	else
		return;
	gpu_avbc_exit_debugfs();

	/* Free dynamically allocated channel array */
	kfree(g_channels);
	g_channels = NULL;
	g_max_channels = 0;

	pr_info("core exited\n");
}

/* ====================== Platform Driver ====================== */
static int gpu_avbc_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	int ret;
	struct device_node *node = dev->of_node;

	pr_info("probing platform device\n");

	/* Read max_channels from device tree (hardware-specific) */
	ret = of_property_read_u32(node, "hw_type",
				   &g_active_hw_type);
	if (ret || g_active_hw_type >= GPU_AVBC_HW_MAX) {
		pr_info("no valid hw type\n");
		return ret;
	}
	/* core init */
	gpu_avbc_core_init();
	/* Initialize sysfs */
	ret = gpu_avbc_sysfs_init(dev);
	if (ret) {
		pr_err("failed to init sysfs\n");
		return ret;
	}

	/*
	 * Note: Hardware initialization is handled by the hardware-specific
	 * driver modules (gpu_avbc_mffc.c, gpu_avbc_vicp.c).
	 *
	 * The initialization flow is:
	 * 1. gpu_avbc_core.c initializes core (channel array, debugfs)
	 * 2. gpu_avbc_mffc.c initializes MFFC hardware and registers ops
	 * 3. gpu_avbc_dev.c creates sysfs interface
	 *
	 * FIX: Call hardware init functions if they were deferred
	 */
	if (g_active_hw_type != GPU_AVBC_HW_MAX) {
		struct gpu_avbc_hw_ops *hw_ops = g_hw_ops[g_active_hw_type];

		if (hw_ops && hw_ops->init) {
			ret = hw_ops->init(pdev);
			if (ret) {
				pr_warn("hardware init failed: %d\n", ret);
				/* Continue anyway - hardware may already be initialized */
			} else {
				pr_info("hardware initialized via platform driver\n");
			}
		}
		/* Get hardware capabilities */
		if (hw_ops && hw_ops->get_caps) {
			struct gpu_avbc_hw_caps *caps;
			int max_channels;
			int i;

			caps = hw_ops->get_caps();
			if (caps) {
				memcpy(&g_hw_caps[g_active_hw_type], caps, sizeof(*caps));
				max_channels = caps->max_channels;
				/* Allocate channel array if not already allocated */
				if (!g_channels && max_channels > 0) {
					g_channels = kcalloc(max_channels,
						sizeof(struct gpu_avbc_channel), GFP_KERNEL);
					if (!g_channels) {
						g_hw_ops[g_active_hw_type] = NULL;
						mutex_unlock(&gpu_avbc_mutex);
						return -ENOMEM;
					}
					g_max_channels = max_channels;
					/* Initialize channel array */
					for (i = 0; i < g_max_channels; i++) {
						g_channels[i].active = false;
						g_channels[i].bypass = false;
						g_channels[i].dmabuf = NULL;
					}
					pr_info("allocated %d channels\n",
						g_max_channels);
				}
			}
		}
	}
	#if IS_ENABLED(CONFIG_AMLOGIC_UVM)
	uvm_register_gpu_avbc_callback(gpu_avbc_get_ops);
	#endif

	return 0;
}

static void gpu_avbc_remove(struct platform_device *pdev)
{
	pr_info("removing platform device\n");
	#if IS_ENABLED(CONFIG_AMLOGIC_UVM)
	uvm_unregister_gpu_avbc_callback();
	#endif

	gpu_avbc_sysfs_exit();
	gpu_avbc_core_exit();
}

static const struct of_device_id gpu_avbc_of_match[] = {
	{ .compatible = "amlogic,gpu-avbc", },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, gpu_avbc_of_match);

static struct platform_driver gpu_avbc_driver = {
	.probe = gpu_avbc_probe,
	.remove = gpu_avbc_remove,
	.driver = {
		.name = "amlogic-gpu-avbc",
		.of_match_table = gpu_avbc_of_match,
	},
};

static int gpu_avbc_dev_init(void)
{
	return platform_driver_register(&gpu_avbc_driver);
}

static void gpu_avbc_dev_exit(void)
{
	platform_driver_unregister(&gpu_avbc_driver);
	pr_info("platform driver exited\n");
}

/* ====================== Module Init/Exit ====================== */

static int __init gpu_avbc_driver_init(void)
{
	return gpu_avbc_dev_init();
}

static void __exit gpu_avbc_driver_exit(void)
{
	gpu_avbc_dev_exit();
}

module_init(gpu_avbc_driver_init);
module_exit(gpu_avbc_driver_exit);

MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("Amlogic");
MODULE_DESCRIPTION("GPU AVBC Driver v2 - Unified GPU AVBC for Amlogic SoCs");
