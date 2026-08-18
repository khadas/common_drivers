/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __GPU_AVBC_CORE_SYSFS_H__
#define __GPU_AVBC_CORE_SYSFS_H__

#include <linux/device.h>

int gpu_avbc_sysfs_init(struct device *parent);
void gpu_avbc_sysfs_exit(void);

#endif /* __GPU_AVBC_CORE_SYSFS_H__ */
