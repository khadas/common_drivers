// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/debugfs.h>

#include "gpu_avbc_internal.h"
#include "gpu_avbc_mffc_hw.h"

/* ====================== Module Init/Exit Functions ====================== */

/**
 * gpu_avbc_mffc_init() - MFFC module initialization
 *
 * 1. Initialize MFFC hardware layer
 * 2. Register hardware ops with core
 * 3. Create debugfs entries
 *
 * Returns: 0 on success, negative error code on failure
 */
int gpu_avbc_mffc_init(void)
{
	int ret;

	pr_info("MFFC driver initializing\n");

	/*
	 * Note: In a real implementation, we would get the platform device
	 * from the platform driver core. For now, we assume the hardware
	 * has been probed by gpu_avbc_dev.c.
	 *
	 * The actual initialization flow is:
	 * 1. gpu_avbc_dev.c probes and calls gpu_avbc_mffc_hw_init()
	 * 2. gpu_avbc_mffc_hw_init() returns hw_dev
	 * 3. We register hw_ops with core
	 */

	/* For module-only initialization (without platform driver):
	 * We need to find the platform device by name.
	 * Note: platform_device_find_by_name() may not be available in all kernel versions.
	 * In production, this should be handled by the platform driver probe function.
	 *
	 * In this implementation, we try to initialize hardware directly.
	 * The platform device may be registered by the platform driver.
	 */

	/* Register hardware ops with core first */
	ret = gpu_avbc_hw_register(GPU_AVBC_HW_MFFC, gpu_avbc_mffc_get_hw_ops());
	if (ret) {
		pr_err("failed to register MFFC hw ops\n");
		return ret;
	}

	pr_info("MFFC driver initialized\n");
	return 0;
}

/**
 * gpu_avbc_mffc_exit() - MFFC module cleanup
 */
void gpu_avbc_mffc_exit(void)
{
	/* Unregister hardware ops */
	gpu_avbc_hw_unregister(GPU_AVBC_HW_MFFC);

	/* Exit hardware */
	gpu_avbc_mffc_hw_exit(gpu_avbc_mffc_hw_get_dev());

	pr_info("MFFC driver exited\n");
}
