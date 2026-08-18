// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/of.h>

#include "gpu_avbc_internal.h"

/* ====================== VICP Hardware Ops (Stub) ====================== */

/*
 * TODO: Implement VICP hardware operations
 *
 * When VICP hardware support is needed, implement the following:
 * 1. Define VICP register offsets and values
 * 2. Implement VICP-specific reset sequence
 * 3. Implement VICP channel management (add/delete/update/reset)
 * 4. Implement VICP fake address allocation
 * 5. Implement VICP bypass operations
 */

static struct gpu_avbc_hw_caps g_vicp_hw_caps = {
	.name = "VICP",
	.max_channels = GPU_AVBC_MAX_CHANNEL_DEFAULT,
	.has_8bit_10bit_limit = true,
	.limit_mode = GPU_AVBC_LIMIT_MODE_BYPASS,
};

static struct gpu_avbc_hw_caps *gpu_avbc_vicp_get_caps(void)
{
	return &g_vicp_hw_caps;
}

/*
 * TODO: Implement these VICP hardware functions:
 *
 * static int gpu_avbc_vicp_hw_ops_init(struct platform_device *pdev);
 * static void gpu_avbc_vicp_hw_ops_exit(void);
 * static void gpu_avbc_vicp_hw_reset(void);
 * static void gpu_avbc_vicp_hw_enable(void);
 * static void gpu_avbc_vicp_hw_disable(void);
 * static void gpu_avbc_vicp_hw_bypass_top(bool enable);
 * static void gpu_avbc_vicp_hw_bypass_channel(int channel, bool enable);
 * static void gpu_avbc_vicp_hw_set_bypass_dummy(u32 dummy_y, u32 dummy_uv);
 * static int gpu_avbc_vicp_hw_bind_channel(int channel_id, int width, int height,
 *                                         int width_avbc, int height_avbc,
 *                                         dma_addr_t addr_avbc,
 *                                         dma_addr_t fake_addr, int format);
 * static void gpu_avbc_vicp_hw_unbind_channel_by_index(int channel_id);
 * static int gpu_avbc_vicp_hw_update_channel_by_index(int channel_id, ...);
 * static void gpu_avbc_vicp_hw_reset_channel(int channel_id);
 * static u64 gpu_avbc_vicp_hw_alloc_fake_addr(int channel_id);
 */

static const struct gpu_avbc_hw_ops gpu_avbc_vicp_hw_ops = {
	.name = "VICP",
	.supported = NULL,	/* TODO: Implement VICP presence check */
	.init = NULL,		/* TODO: Implement VICP init */
	.exit = NULL,		/* TODO: Implement VICP exit */
	.get_caps = gpu_avbc_vicp_get_caps,
	.reset = NULL,		/* TODO: Implement VICP reset */
	.hw_enable = NULL,	/* TODO: Implement VICP hw_enable */
	.bypass_top = NULL,	/* TODO: Implement VICP bypass_top */
	.bypass_channel = NULL,	/* TODO: Implement VICP channel bypass */
	.set_bypass_dummy = NULL, /* TODO: Implement VICP bypass dummy */
	.hw_status = NULL, /* TODO: Implement VICP hw status */
	.bind_channel = NULL,	/* TODO: Implement VICP bind_channel */
	.unbind_channel_by_index = NULL, /* TODO: Implement VICP unbind */
	.update_channel_by_index = NULL, /* TODO: Implement VICP update */
	.reset_channel = NULL,	/* TODO: Implement VICP reset_channel */
	.alloc_fake_addr = NULL,	/* TODO: Implement VICP alloc_fake_addr */
	.free_fake_addr = NULL,	/* TODO: Implement VICP free_fake_addr */
	.dump_regs = NULL,	/* TODO: Implement VICP dump_regs */
};

/* Export for hardware registration by core */
const struct gpu_avbc_hw_ops *gpu_avbc_vicp_get_hw_ops(void)
{
	return &gpu_avbc_vicp_hw_ops;
}

/* ====================== Module Init/Exit Functions ====================== */

int gpu_avbc_vicp_init(void)
{
	pr_info("VICP driver loaded (stub - not implemented)\n");
	return 0;
}

void gpu_avbc_vicp_exit(void)
{
	pr_info("VICP driver unloaded\n");
}
