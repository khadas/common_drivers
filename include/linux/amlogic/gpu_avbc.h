/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __GPU_AVBC_H__
#define __GPU_AVBC_H__

#include <linux/types.h>
#include <linux/dma-buf.h>

/* ====================== Public Types ====================== */

/* Hardware type enumeration */
enum gpu_avbc_hw_type {
	GPU_AVBC_HW_MFFC = 0,
	GPU_AVBC_HW_VICP = 1,
	GPU_AVBC_HW_MAX,
};

/* Video format enumeration */
enum gpu_avbc_video_format {
	GPU_AVBC_FORMAT_NV21 = 0,
	GPU_AVBC_FORMAT_P010 = 1,
	GPU_AVBC_FORMAT_NV12 = 2,
	GPU_AVBC_FORMAT_MAX
};

/* Channel configuration type */
enum gpu_avbc_config_type {
	GPU_AVBC_CONFIG_WIDTH = 0,
	GPU_AVBC_CONFIG_HEIGHT = 1,
	GPU_AVBC_CONFIG_WIDTH_AVBC = 2,
	GPU_AVBC_CONFIG_HEIGHT_AVBC = 3,
	GPU_AVBC_CONFIG_ADDR = 4,
	GPU_AVBC_CONFIG_FORMAT = 5,
	GPU_AVBC_CONFIG_ENABLE = 6,
	GPU_AVBC_CONFIG_FAKE_ADDR = 7,  /* Internal: fake address for GPU access */
};

/* Configuration data union */
union gpu_avbc_config_data {
	u32 u32_val;
	u64 u64_val;
	dma_addr_t dma_addr;
};

/* ====================== Unified Channel Info (Public) ====================== */

/**
 * struct gpu_avbc_channel - Channel information
 *
 * Used for both internal channel state and debugging output.
 * This is the single unified channel structure.
 */
struct gpu_avbc_channel {
	bool active;                 /* Channel is active */
	bool bypass;                 /* Channel bypasses hardware (format conflict) */
	u32 width;                   /* GPU source width */
	u32 height;                  /* GPU source height */
	u32 width_avbc;              /* AVBC output width */
	u32 height_avbc;             /* AVBC output height */
	dma_addr_t avbc_addr;        /* AVBC memory address */
	dma_addr_t fake_addr;        /* Fake address for GPU access */
	u32 format;                  /* Video format (enum gpu_avbc_video_format) */
	struct dma_buf *dmabuf;      /* DMA buffer handle */
	enum gpu_avbc_hw_type hw_type; /* Hardware type used */
};

/* ====================== Unified Ops Structure (Public) ====================== */

/**
 * struct gpu_avbc_ops - Unified GPU AVBC operations
 *
 * This is the ONLY interface exported to UVM and other modules.
 * Hardware-specific details are hidden from callers.
 *
 * Get this structure by calling gpu_avbc_get_ops().
 */
struct gpu_avbc_ops {
	/* Hardware type */
	enum gpu_avbc_hw_type hw_type;

	/* Channel management */
	int (*bind_channel)(int width, int height, int width_avbc,
			   int height_avbc, dma_addr_t addr_avbc, struct dma_buf *dmabuf,
			   int format, dma_addr_t fake_addr);
	void (*unbind_channel)(struct dma_buf *dmabuf);

	/* Channel update configuration */
	int (*update_channel)(struct dma_buf *dmabuf,
			      enum gpu_avbc_config_type config,
			      union gpu_avbc_config_data value);

	/* Channel query */
	int (*query_channel)(struct dma_buf *dmabuf,
			     enum gpu_avbc_config_type config,
			     union gpu_avbc_config_data *value);

	/* Channel reset */
	void (*reset_channel)(struct dma_buf *dmabuf);

	/* Hardware control */
	void (*reset)(void);

	/* Hardware capability check */
	int (*is_hw_supported)(void);

	/* Fake address management */
	dma_addr_t (*alloc_fake_addr)(size_t size);
	void (*free_fake_addr)(dma_addr_t fake_addr);
};

/* ====================== Public API ====================== */

/**
 * gpu_avbc_get_ops() - Get unified GPU AVBC operations
 *
 * This is the ONLY exported function for UVM to use.
 * All other operations are accessed through the returned ops structure.
 *
 * Return: Pointer to gpu_avbc_ops on success, NULL if not available
 */
const struct gpu_avbc_ops *gpu_avbc_get_ops(void);

/* external api */
#if IS_ENABLED(CONFIG_AMLOGIC_UVM)
void uvm_register_gpu_avbc_callback(const struct gpu_avbc_ops *(*fn)(void));
void uvm_unregister_gpu_avbc_callback(void);
#endif

#endif /* __GPU_AVBC_H__ */

