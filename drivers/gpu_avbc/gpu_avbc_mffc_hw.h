/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __GPU_AVBC_MFFC_HW_H__
#define __GPU_AVBC_MFFC_HW_H__

#include "gpu_avbc_internal.h"
#include <linux/platform_device.h>

/* Constants for bitmap-based fake address allocation (scheme B) */
#define GPU_AVBC_FAKE_ADDR_BASE_ARM64  0x400000000ULL
#define GPU_AVBC_FAKE_ADDR_BASE_ARM32  0x800000000ULL
#define GPU_AVBC_FAKE_ADDR_SIZE_2GB    (2ULL * 1024 * 1024 * 1024)  /* 2GB */
#define GPU_AVBC_FAKE_ADDR_UNIT_1MB    (1ULL * 1024 * 1024)         /* 1MB */
#define GPU_AVBC_FAKE_ADDR_UNIT_COUNT  (GPU_AVBC_FAKE_ADDR_SIZE_2GB / \
					GPU_AVBC_FAKE_ADDR_UNIT_1MB)  /* 2048 */
#define GPU_AVBC_DUMMY_8BIT_Y 0x15151515
#define GPU_AVBC_DUMMY_8BIT_UV 0x80808080
#define GPU_AVBC_DUMMY_10BIT_Y 0x15001500
#define GPU_AVBC_DUMMY_10BIT_UV 0x80008000
#define GPU_ACTIVE_CHECK_SLEEP_TIMEOUT_MS 3000
#define GPU_ACTIVE_CHECK_SLEEP_INTERVAL_US 1000
#define GPU_ACTIVE_CHECK_DELAY_TIMEOUT_US 3000
#define GPU_ACTIVE_CHECK_DELAY_INTERVAL_US 20

/* Fake address allocation record structure */
struct fake_addr_allocation {
	struct list_head list;          /* Linked list node */
	dma_addr_t fake_addr;           /* Allocated fake address */
	size_t size;                    /* Allocation size */
	int start_bit;                  /* Start bit in bitmap */
	int num_bits;                   /* Number of allocated bits */
};

/* MFFC hardware device structure */
struct gpu_avbc_mffc_hw_device {
	void __iomem *mali_mcr_regs;    /* Mali MCR register base */
	void __iomem *mcr_regs;         /* MCR register base */
	u32 mcr_max_channel;            /* Maximum channels */
	struct device *dev;             /* Device pointer */
	bool initialized;               /* Hardware initialized flag */
	int hw_version;                 /* hardware version */

	/* Fake address bitmap management */
	unsigned long *bitmap;          /* Bitmap for fake address allocation */
	spinlock_t bitmap_lock;         /* Lock for bitmap operations */
	bool bitmap_initialized;        /* Bitmap initialization flag */

	/* Allocation record management */
	struct list_head alloc_list;    /* Linked list of allocations */
	spinlock_t alloc_lock;          /* Lock for allocation list operations */
	int alloc_count;                /* Current allocation count */
};

/* ====================== Hardware Init/Exit ====================== */

/**
 * gpu_avbc_mffc_hw_init() - Initialize MFFC hardware
 * @pdev: Platform device pointer
 *
 * Returns: Hardware device pointer or ERR_PTR on error
 */
struct gpu_avbc_mffc_hw_device *gpu_avbc_mffc_hw_init(struct platform_device *pdev);

/**
 * gpu_avbc_mffc_hw_exit() - Cleanup MFFC hardware
 * @dev: Hardware device pointer
 */
void gpu_avbc_mffc_hw_exit(struct gpu_avbc_mffc_hw_device *dev);

/**
 * gpu_avbc_mffc_hw_get_dev() - Get global hardware device pointer
 *
 * Returns: Hardware device pointer or NULL if not initialized
 */
struct gpu_avbc_mffc_hw_device *gpu_avbc_mffc_hw_get_dev(void);

/* ====================== Hardware Control ====================== */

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
 * 7. Reset to 8-bit depth
 * 8. Reset LCU config (0x40)
 * 9. Enable MCR
 */
void gpu_avbc_mffc_hw_reset(void);

/**
 * gpu_avbc_mffc_hw_enable() - Enable/disable MCR hardware
 * @enable: true to enable, false to disable
 */
int gpu_avbc_mffc_hw_enable(bool enable);

/**
 * gpu_avbc_mffc_hw_disable() - Disable MCR hardware
 * @deprecated: Use gpu_avbc_mffc_hw_enable(false) instead
 */
void gpu_avbc_mffc_hw_disable(void);

/* ====================== Channel Operations ====================== */

/**
 * gpu_avbc_mffc_hw_bind_channel() - Bind and configure a hardware channel
 * @channel_id: Channel ID (0 to max_channels-1)
 * @width: GPU source width
 * @height: GPU source height
 * @width_avbc: AVBC output width
 * @height_avbc: AVBC output height
 * @addr_avbc: AVBC memory address
 * @fake_addr: Fake address for GPU access
 * @format: Video format
 *
 * Returns: 0 on success, negative error code on failure
 */
int gpu_avbc_mffc_hw_bind_channel(int channel_id, int width, int height,
				 int width_avbc, int height_avbc,
				 dma_addr_t addr_avbc,
				 dma_addr_t fake_addr, int format);

/**
 * gpu_avbc_mffc_hw_unbind_channel_by_index() - Unbind channel by index
 * @channel_id: Channel ID to unbind
 */
void gpu_avbc_mffc_hw_unbind_channel_by_index(int channel_id);

/**
 * gpu_avbc_mffc_hw_update_channel_by_index() - Update channel configuration
 * @channel_id: Channel ID to update
 * @config: Configuration type
 * @value: Configuration value
 *
 * Returns: 0 on success, negative error code on failure
 */
int gpu_avbc_mffc_hw_update_channel_by_index(int channel_id,
					       enum gpu_avbc_config_type config,
					       union gpu_avbc_config_data value);

/**
 * gpu_avbc_mffc_hw_reset_channel() - Reset specific channel
 * @channel_id: Channel ID to reset
 */
void gpu_avbc_mffc_hw_reset_channel(int channel_id);

/* ====================== Bypass Operations ====================== */

/**
 * gpu_avbc_mffc_hw_bypass_top() - Enable/disable top-level bypass (all channels)
 * @enable: true to enable bypass, false to disable
 */
void gpu_avbc_mffc_hw_bypass_top(bool enable);

/**
 * gpu_avbc_mffc_hw_bypass_channel() - Enable/disable bypass for specific channel
 * @channel: Channel ID to bypass/unbypass
 * @enable: true to enable bypass, false to disable
 */
void gpu_avbc_mffc_hw_bypass_channel(int channel, bool enable);

/**
 * gpu_avbc_mffc_hw_set_bypass_dummy() - Set bypass dummy values
 * @dummy_y: Y component dummy value
 * @dummy_uv: UV component dummy value
 */
void gpu_avbc_mffc_hw_set_bypass_dummy(u32 dummy_y, u32 dummy_uv);

/**
 * gpu_avbc_mffc_hw_status() - MCR hardware status
 * Returns: true on hw enable, false on hw disable
 */
bool gpu_avbc_mffc_hw_status(void);

/**
 * gpu_hw_active_status() - GPU hardware status
 * Returns: true on hw running, false on hw idle
 */
bool gpu_hw_active_status(void);

/* ====================== Fake Address Management ====================== */

/**
 * gpu_avbc_mffc_hw_alloc_fake_addr() - Allocate fake address
 * @size: Size of buffer to allocate fake address for (used for interval calculation)
 *
 * Returns: Allocated fake address
 *
 * ARM64: 0x400000000 + start_bit * 1MB
 * ARM32: 0x800000000 + start_bit * 1MB
 * Uses bitmap-based allocation to find contiguous free 1MB units
 */
dma_addr_t gpu_avbc_mffc_hw_alloc_fake_addr(size_t size);

/**
 * gpu_avbc_mffc_hw_free_fake_addr() - Free fake address
 * @fake_addr: Fake address to free
 */
void gpu_avbc_mffc_hw_free_fake_addr(dma_addr_t fake_addr);

/* ====================== Register Access Helpers ====================== */

/* Register access macros */
#define GPU_AVBC_MALI_MCR_REG(hw_dev, offset) \
	({ \
		typeof(hw_dev) _hw_dev = (hw_dev); \
		_hw_dev->mali_mcr_regs ? (_hw_dev->mali_mcr_regs + (offset)) : NULL; \
	})

#define GPU_AVBC_MCR_REG(hw_dev, offset) \
	({ \
		typeof(hw_dev) _hw_dev = (hw_dev); \
		_hw_dev->mcr_regs ? (_hw_dev->mcr_regs + (offset)) : NULL; \
	})
/* ====================== Hardware Register Operations ====================== */

/* These are called internally by gpu_avbc_mffc_hw_reset() */
void gpu_avbc_mffc_hw_reset_hevc_ipp_top_cntl(void);
void gpu_avbc_mffc_hw_reset_mcrcc_ctl(void);
void gpu_avbc_mffc_hw_reset_mcrcc_perfmon_ctl(void);
void gpu_avbc_mffc_hw_reset_decomp_perfmon(void);
void gpu_avbc_mffc_hw_reset_axiurg_ctl(void);
void gpu_avbc_mffc_hw_reset_dyn_cache(void);
void gpu_avbc_mffc_hw_reset_decomp_ctl(void);
void gpu_avbc_mffc_hw_reset_lcu_config(void);

/**
 * gpu_avbc_mffc_hw_dump_regs() - Dump all hardware registers for debugging
 *
 * This function prints all MCR and Mali MCR registers with detailed descriptions.
 * For channel-related registers, it prints each channel's register values separately.
 * Registers are grouped into two categories:
 * 1. MCR Registers (0xfe01axxx) - General hardware control
 * 2. Mali MCR Registers (0xfe01bxxx) - Channel-specific configuration
 */
void gpu_avbc_mffc_hw_dump_regs(void);

/**
 * gpu_avbc_mffc_hw_dump_allocations() - Dump all fake address allocations
 *
 * This function prints all current fake address allocations with detailed information
 * including fake address, size, bitmap range, and channel ID.
 */
void gpu_avbc_mffc_hw_dump_allocations(void);

/**
 * gpu_avbc_mffc_get_hw_ops() - Get MFFC hardware operations
 *
 * Returns: Pointer to MFFC hardware operations structure
 */
const struct gpu_avbc_hw_ops *gpu_avbc_mffc_get_hw_ops(void);

#endif /* __GPU_AVBC_MFFC_HW_H__ */

