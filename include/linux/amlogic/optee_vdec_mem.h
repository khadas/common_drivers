/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __AMLOGIC_OPTEE_VDEC_MEM_H__
#define __AMLOGIC_OPTEE_VDEC_MEM_H__

#include <linux/types.h>

/**
 * struct optee_vdec_mem_ops - callback ops implemented by codec_mm
 *
 * Defined by the optee driver; codec_mm registers its implementation
 * via optee_register_vdec_mem_ops(). When the secmem TA requests
 * vdec es clear buffer alloc/free through RPC commands 105/106,
 * the optee driver calls back into these ops.
 *
 * @alloc:  allocate a clear buffer of "size" bytes from the vdec es cma
 *          pool. On success fills *paddr with the physical address.
 *          If clear_pagemap is true the kernel direct pte mapping of the
 *          allocated pages must be cleared after cache invalidated.
 * @free:   free a buffer previously allocated by @alloc.
 *          If restore_pagemap is true the kernel direct pte mapping must
 *          be restored before releasing the pages.
 * @backend_supported: return true when the vdec es cma pool backend
 *          is registered and ready to serve allocations.
 */
struct optee_vdec_mem_ops {
	int (*alloc)(u32 size, u64 *paddr, bool clear_pagemap);
	int (*free)(u64 paddr, u32 size, bool restore_pagemap);
	bool (*backend_supported)(void);
};

#if IS_REACHABLE(CONFIG_AMLOGIC_OPTEE)
int optee_register_vdec_mem_ops(const struct optee_vdec_mem_ops *ops);
/*
 * Unregister @ops. Waits for the alloc/free/backend_supported callbacks
 * in flight, so the caller may tear down its backend once this returns.
 */
void optee_unregister_vdec_mem_ops(const struct optee_vdec_mem_ops *ops);
#else
static inline int optee_register_vdec_mem_ops(const struct optee_vdec_mem_ops *ops)
{
	return -EOPNOTSUPP;
}

static inline void optee_unregister_vdec_mem_ops(const struct optee_vdec_mem_ops *ops)
{
}
#endif

#endif /* __AMLOGIC_OPTEE_VDEC_MEM_H__ */
