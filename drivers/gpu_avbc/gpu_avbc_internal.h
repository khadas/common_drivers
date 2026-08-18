/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __GPU_AVBC_INTERNAL_H__
#define __GPU_AVBC_INTERNAL_H__

#include <linux/amlogic/gpu_avbc.h>
#include <linux/platform_device.h>
#include <linux/mutex.h>
#include <linux/debugfs.h>
#include <linux/atomic.h>

/* ====================== Internal Structures ====================== */

/* Maximum number of hardware channels */
#define GPU_AVBC_MAX_CHANNEL_DEFAULT 64

/* Channel limitation mode for 8bit/10bit coexistence */
enum gpu_avbc_limit_mode {
	GPU_AVBC_LIMIT_MODE_BYPASS = 0,  /* New channel bypasses hardware */
	GPU_AVBC_LIMIT_MODE_ERROR = 1,   /* Report error on conflict */
};

/* Hardware capability and state */
struct gpu_avbc_hw_caps {
	const char *name;
	int max_channels;         /* Maximum channels supported by this hardware */
	bool has_8bit_10bit_limit; /* Hardware cannot mix 8bit and 10bit */
	enum gpu_avbc_limit_mode limit_mode; /* How to handle limitation */
	bool dynamic_enable_hw;     /* enable/disable hw dynamic */
};

/* ====================== Hardware Operations ====================== */

/**
 * struct gpu_avbc_hw_ops - Hardware-specific operations
 *
 * v3 Changes:
 * - add_channel: first param is channel_id (core allocates channel)
 * - update_channel renamed to update_channel_by_index (uses channel_id)
 * - delete_channel removed (use delete_channel_by_index)
 */
struct gpu_avbc_hw_ops {
	const char *name;

	/* Hardware capability check */
	int (*supported)(void);
	int (*init)(struct platform_device *pdev);
	void (*exit)(void);
	struct gpu_avbc_hw_caps *(*get_caps)(void);

	/* Hardware control */
	void (*reset)(void);
	int (*hw_enable)(bool enable);  /* Enable/disable hardware */
	void (*bypass_top)(bool enable);  /* Enable/disable top-level bypass */
	void (*bypass_channel)(int channel_id, bool enable);  /* Enable/disable channel bypass */
	void (*set_bypass_dummy)(u32 dummy_y, u32 dummy_uv);
	bool (*hw_status)(void); /* hardware status is enable or disable */

	/* Channel management - v3: uses channel_id directly */
	int (*bind_channel)(int channel_id, int width, int height, int width_avbc,
			   int height_avbc, dma_addr_t addr_avbc,
			   dma_addr_t fake_addr, int format);
	void (*unbind_channel_by_index)(int channel_id);
	int (*update_channel_by_index)(int channel_id,
				       enum gpu_avbc_config_type config,
				       union gpu_avbc_config_data value);
	void (*reset_channel)(int channel_id);

	/* Fake address management (hardware-specific implementation) */
	dma_addr_t (*alloc_fake_addr)(size_t size);
	void (*free_fake_addr)(dma_addr_t fake_addr);
	void (*dump_fake_addr)(void);

	/* Register dump for debugging */
	void (*dump_regs)(void);
};

/* ====================== Register Definitions ====================== */

#define GPU_AVBC_MALI_STATUS                          0x34
#define GPU_AVBC_MALI_STATUS_ACTIVE_BIT               BIT(0)
/* Mali MCR Registers (0xfe01bxxx) */
#define GPU_AVBC_MALI_MCR_CTRL_REG                    0x0000
#define GPU_AVBC_MALI_MCR_CTRL_ENABLE_BIT             BIT(0)

/* UV Swap Register */
#define GPU_AVBC_MALI_MCR_SWAP_UV_REG                 0x0008
#define GPU_AVBC_MALI_MCR_NV21_SWAP_BIT               BIT(0)
#define GPU_AVBC_MALI_MCR_P010_SWAP_BIT               BIT(1)
#define GPU_AVBC_MALI_MCR_NV12_SWAP_BIT               BIT(2)

/* Dummy Data Registers */
#define GPU_AVBC_MALI_MCR_SECURE_FAIL_DUMMY_REG      0x000c
#define GPU_AVBC_MALI_MCR_FAKE_MISS_DUMMY_REG        0x0010
#define GPU_AVBC_MALI_MCR_BYPASS_DUMMY_Y_REG         0x0014
#define GPU_AVBC_MALI_MCR_BYPASS_DUMMY_UV_REG        0x0018

/* Value Registers */
#define GPU_AVBC_MALI_MCR_GPU_WXH_VALUE_REG          0x0040
#define GPU_AVBC_MALI_MCR_GPU_AVBC_WXH_VALUE_REG     0x0044
#define GPU_AVBC_MALI_MCR_FORMAT_VALUE_REG           0x0048
#define GPU_AVBC_MALI_MCR_FAKE_ADDR_LOW_REG          0x004c
#define GPU_AVBC_MALI_MCR_FAKE_ADDR_HIGH_REG         0x0050

/* Channel Enable/Reset/Secure Registers */
#define GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_LOW_REG     0x0054
#define GPU_AVBC_MALI_MCR_CHANNEL_ENABLE_HIGH_REG    0x0058
#define GPU_AVBC_MALI_MCR_CHANNEL_RESET_LOW_REG      0x005c
#define GPU_AVBC_MALI_MCR_CHANNEL_RESET_HIGH_REG     0x0060
#define GPU_AVBC_MALI_MCR_CHANNEL_SECURE_LOW_REG     0x0064
#define GPU_AVBC_MALI_MCR_CHANNEL_SECURE_HIGH_REG    0x0068

/* Bypass Registers */
#define GPU_AVBC_MALI_MCR_TOP_BYPASS_REG             0x006c
#define GPU_AVBC_MALI_MCR_TOP_BYPASS_ENABLE_BIT      BIT(0)
#define GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_LOW_REG     0x0070
#define GPU_AVBC_MALI_MCR_CHANNEL_BYPASS_HIGH_REG    0x0074

/* Index Selection Registers */
#define GPU_AVBC_MALI_MCR_GPU_WXH_SELECT_REG         0x0080
#define GPU_AVBC_MALI_MCR_GPU_AVBC_WXH_SELECT_REG    0x0084
#define GPU_AVBC_MALI_MCR_FORMAT_SELECT_REG          0x0088
#define GPU_AVBC_MALI_MCR_FAKE_ADDR_SELECT_REG       0x008c

/* MCR Registers (0xfe01axxx) */
#define GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_REG          0x0000
#define GPU_AVBC_MCR_HEVCD_IPP_TOP_CNTL_INIT_V11_VALUE 0x0000001A

#define GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_REG     0x0018
#define GPU_AVBC_MCR_HEVCD_IPP_TOP_LCUCONFIG_VALUE   0x40

#define GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_CONFIG_REG   0x0030
#define GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_8BIT_VALUE   0x00000000
#define GPU_AVBC_MCR_HEVCD_IPP_BITDEPTH_10BIT_VALUE  0x0000000A

/* AVBC Address High Bits Register (0xfe01a060) */
#define GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_REG    0x0060
#define GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_MASK   0x00000300  /* Bits [9:8] */
#define GPU_AVBC_MCR_HEVCD_MPP_AVBC_ADDR_HIGH_SHIFT  8

#define GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_CONF_ADDR_REG 0x0180
#define GPU_AVBC_MCR_HEVCD_MPP_ANC2AXI_TBL_DATA_REG  0x0190

/* Table Configuration Values */
#define GPU_AVBC_MCR_TBL_CONF_WRITE_ENABLE           0x00000001
#define GPU_AVBC_MCR_TBL_CONF_WRITE_INDEX            0x00000002
#define GPU_AVBC_MCR_AVBC_ADDR_TO_TABLE_DATA(addr)   ((addr) >> 5)

#define GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_REG         0x028c
#define GPU_AVBC_MCR_HEVCD_IPP_DYN_CACHE_VALUE       0x2B

#define GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_REG       0x0308
#define GPU_AVBC_MCR_HEVCD_MPP_DECOMP_CTL1_VALUE     0x10

#define GPU_AVBC_MCR_HEVCD_MPP_DECOMP_PERFMON_CTL_REG 0x0314
#define GPU_AVBC_MCR_HEVCD_MPP_DECOMP_PERFMON_CTL_RST_VALUE 0x00000001

#define GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_REG 0x031c
#define GPU_AVBC_MCR_HEVCD_MPP_DECOMP_AXIURG_CTL_VALUE 0x4061018D

#define GPU_AVBC_MCR_HEVCD_MCRCC_CTL1_REG            0x03c0
#define GPU_AVBC_MCR_HEVCD_MCRCC_CTL1_VALUE          0x00000000

#define GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_REG     0x03cc
#define GPU_AVBC_MCR_HEVCD_MCRCC_PERFMON_CTL_RST_VALUE 0x00000001

/* Reset Control Registers */
#define GPU_AVBC_RESET4_N_REG                        0x2010
#define GPU_AVBC_RESET4_N_MALI_MCR_TOP_RESET_N_BIT   BIT(18)
#define GPU_AVBC_RESET4_N_MALI_AVBCD_APB_RESET_N_BIT BIT(17)
#define GPU_AVBC_RESET4_N_MALI_AVBCD_RESET_N_BIT     BIT(16)

/* ====================== Version Information ====================== */

#define GPU_AVBC_VERSION_MAJOR 2
#define GPU_AVBC_VERSION_MINOR 0
#define GPU_AVBC_VERSION_PATCH 0
#define GPU_AVBC_VERSION_STRING "2.0.0"

/* ====================== Helper Macros ====================== */

#ifndef BIT
#define BIT(n) (1U << (n))
#endif

#define GPU_AVBC_PACK_WIDTH_HEIGHT(width, height)    (((height) << 16) | (width))
#define GPU_AVBC_FAKE_ADDR_HIGH(addr)                (((addr) >> 32) & 0xFF)
#define GPU_AVBC_FAKE_ADDR_LOW(addr)                 ((addr) & 0xFFFFFFFF)
#define GPU_AVBC_CHANNEL_INDEX(channel)              ((channel) & 0x3F)
#define GPU_AVBC_CHANNEL_BIT(channel)                BIT((channel) & 0x1F)
#define GPU_AVBC_IS_CHANNEL_LOW(channel)             ((channel) < 32)

#define GPU_AVBC_MALI_MCR_MAX_WH        0xffff
#define GPU_AVBC_MALI_MCR_MAX_FAKE_ADDR 0xffffffffffULL

/* ARM64 bit34 for fake address (bit position 34 = 0x4_0000_0000) */
#define GPU_AVBC_ARM64_FAKE_BIT34_MASK  0x400000000ULL

/* ARM32 bit31 for fake address (bit position 31 = 0x8000_0000) */
#define GPU_AVBC_ARM32_FAKE_BIT31_MASK  0x80000000ULL

/* Format helpers */
#define GPU_AVBC_IS_8BIT_FORMAT(fmt)  ({ \
	typeof(fmt) _fmt = (fmt); \
	(_fmt == GPU_AVBC_FORMAT_NV21 || _fmt == GPU_AVBC_FORMAT_NV12); \
})
#define GPU_AVBC_IS_10BIT_FORMAT(fmt) ({ \
	typeof(fmt) _fmt = (fmt); \
	(_fmt == GPU_AVBC_FORMAT_P010); \
})

/* ====================== Fake Address Management ====================== */

/* Maximum number of software channels (can be larger than hardware channels) */
#define GPU_AVBC_MAX_SW_CHANNELS 256

/* Maximum number of fake address allocations */
#define GPU_AVBC_MAX_ALLOCATIONS 256

/* Software channel information */
struct gpu_avbc_sw_channel {
	int sw_channel_id;          /* Software channel ID */
	int hw_channel_id;          /* Mapped hardware channel ID (-1 if not mapped) */
	dma_addr_t fake_addr;       /* Allocated fake address */
	bool allocated;             /* Whether this software channel is allocated */
	bool fake_addr_allocated;   /* Whether fake address is allocated for this channel */
	struct dma_buf *dmabuf;     /* Associated DMA buffer (if any) */
};

/* Fake address allocation tracking */
struct gpu_avbc_fake_addr_allocation {
	dma_addr_t start_addr;      /* Starting fake address */
	size_t size;                /* Size in bytes */
	bool allocated;             /* Is this slot in use? */
	unsigned long start_bit;    /* Starting bitmap unit */
};

/* Fake address allocation state */
struct gpu_avbc_fake_addr_state {
	dma_addr_t debug_fake_addr; /* Debug mode: manually specified fake address */
	bool debug_mode;            /* Debug mode enabled */
	spinlock_t alloc_lock;      /* Lock for allocation array operations */
};

/* used internal */
extern struct mutex gpu_avbc_mutex;
extern enum gpu_avbc_hw_type g_active_hw_type;
extern int g_max_channels;
extern struct gpu_avbc_channel *g_channels;
extern struct gpu_avbc_hw_caps g_hw_caps[GPU_AVBC_HW_MAX];
extern struct gpu_avbc_hw_ops *g_hw_ops[GPU_AVBC_HW_MAX];

/* ====================== Internal Core API ====================== */

/* Hardware registration (internal use only) */
int gpu_avbc_hw_register(enum gpu_avbc_hw_type hw_type,
			 const struct gpu_avbc_hw_ops *ops);
void gpu_avbc_hw_unregister(enum gpu_avbc_hw_type hw_type);

/* Core init/exit */
int gpu_avbc_core_init(void);
void gpu_avbc_core_exit(void);

/* Forward declarations for external module init/exit functions */
int gpu_avbc_mffc_init(void);
void gpu_avbc_mffc_exit(void);
int gpu_avbc_vicp_init(void);
void gpu_avbc_vicp_exit(void);

/* Internal channel info functions (for debugging/sysfs) */
int gpu_avbc_get_channel(int channel_id, struct gpu_avbc_channel *ch);
int gpu_avbc_get_max_channels(void);

/* Get channel pointer for hardware layer access (called with mutex held) */
struct gpu_avbc_channel *gpu_avbc_get_channel_ptr(int channel_id);

/* Hardware capability access */
struct gpu_avbc_hw_caps *gpu_avbc_get_hw_caps(enum gpu_avbc_hw_type hw_type);

/* Sysfs interface */
/* Note: These functions are defined as static in gpu_avbc_core.c */
/* int gpu_avbc_sysfs_init(struct device *parent); */
/* void gpu_avbc_sysfs_exit(void); */

#endif /* __GPU_AVBC_INTERNAL_H__ */

