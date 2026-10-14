/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef _ZRAM_DRV_H_
#define _ZRAM_DRV_H_

#include <linux/rwsem.h>
#include <linux/zsmalloc.h>
#include <linux/crypto.h>

#include "zcomp.h"

#define SECTORS_PER_PAGE_SHIFT	(PAGE_SHIFT - SECTOR_SHIFT)
#define SECTORS_PER_PAGE	(1 << SECTORS_PER_PAGE_SHIFT)
#define ZRAM_LOGICAL_BLOCK_SHIFT 12
#define ZRAM_LOGICAL_BLOCK_SIZE	(1 << ZRAM_LOGICAL_BLOCK_SHIFT)
#define ZRAM_SECTOR_PER_LOGICAL_BLOCK	\
	(1 << (ZRAM_LOGICAL_BLOCK_SHIFT - SECTOR_SHIFT))


/*
 * ZRAM is mainly used for memory efficiency so we want to keep memory
 * footprint small and thus squeeze size and zram pageflags into a flags
 * member. The lower ZRAM_FLAG_SHIFT bits is for object size (excluding
 * header), which cannot be larger than PAGE_SIZE (requiring PAGE_SHIFT
 * bits), the higher bits are for zram_pageflags.
 *
 * We use BUILD_BUG_ON() to make sure that zram pageflags don't overflow.
 */
#define ZRAM_FLAG_SHIFT (PAGE_SHIFT + 1)

/* Only 2 bits are allowed for comp priority index */
#define ZRAM_COMP_PRIORITY_MASK	0x3

/* Flags for zram pages (table[page_no].flags) */
enum zram_pageflags {
	ZRAM_SAME = ZRAM_FLAG_SHIFT,	/* Page consists the same element */
	ZRAM_WB,	/* page is stored on backing_device */
	ZRAM_UNDER_WB,	/* page is under writeback */
	ZRAM_HUGE,	/* Incompressible page */
	ZRAM_IDLE,	/* not accessed page since last idle marking */
	ZRAM_INCOMPRESSIBLE, /* none of the algorithms could compress it */

	ZRAM_COMP_PRIORITY_BIT1, /* First bit of comp priority index */
	ZRAM_COMP_PRIORITY_BIT2, /* Second bit of comp priority index */

	__NR_ZRAM_PAGEFLAGS,
};

/*-- Data structures */

#ifdef CONFIG_AMLOGIC_ZSM

#if PAGE_SHIFT == 12
#define ZS_OBJ_HASH_BITS	10
#define ZS_HEAD_HASH_TABLES	8
#elif PAGE_SHIFT == 14
#define ZS_OBJ_HASH_BITS	9
#define ZS_HEAD_HASH_TABLES	8
#else
#error unsupported PAGE_SHIFT
#endif
#define ZS_OBJ_HASH_SIZE	(1 << ZS_OBJ_HASH_BITS)
#define ZS_OBJ_HASH_MASK	(ZS_OBJ_HASH_SIZE - 1)
#define ZS_OBJ_HASH_MAGIC	0xC0000001


#if PAGE_SHIFT == 12
#define ZS_HIDX_MASK		(0x7ffU << 21)
#elif PAGE_SHIFT == 14
#define ZS_HIDX_MASK		(0x1ffU << 23)
#endif

struct zs_dup_object {
	struct zs_dup_object *next;	/* single list to save storage */
	unsigned long handle;
	unsigned int hash;
	struct {
		unsigned size   : 15;  /* size of this object, 15 bits for 16KB page size*/
		unsigned refcnt : 17;  /* reference count */
	};
};
#endif

/* Allocated for each disk page */
struct zram_table_entry {
	union {
		unsigned long handle;
		unsigned long element;
	};
#ifdef CONFIG_AMLOGIC_ZSM
	union {
		struct {
		#if PAGE_SHIFT == 12
			unsigned int size : 13;	/* 13 bit for  4 page size */
			unsigned int _flg :  8;	/* high flags */
			unsigned int hidx : 11;	/* for hash table index */
		#else
			unsigned int size : 15;	/* 15 bit for 16 page size */
			unsigned int _flg :  8;	/* high flags */
			unsigned int hidx :  9;	/* for hash table index */
		#endif
		};
		unsigned int flags;
	};
#else
	unsigned int flags;
#endif
	spinlock_t lock;
#ifdef CONFIG_AMLOGIC_ZRAM_TRACK_ENTRY_ACTIME
	ktime_t ac_time;
#endif
};

struct zram_stats {
	atomic64_t compr_data_size;	/* compressed size of pages stored */
	atomic64_t failed_reads;	/* can happen when memory is too low */
	atomic64_t failed_writes;	/* can happen when memory is too low */
	atomic64_t notify_free;	/* no. of swap slot free notifications */
	atomic64_t same_pages;		/* no. of same element filled pages */
	atomic64_t huge_pages;		/* no. of huge pages */
	atomic64_t huge_pages_since;	/* no. of huge pages since zram set up */
	atomic64_t pages_stored;	/* no. of pages currently stored */
	atomic_long_t max_used_pages;	/* no. of maximum pages stored */
	atomic64_t writestall;		/* no. of write slow paths */
	atomic64_t miss_free;		/* no. of missed free */
#ifdef	CONFIG_AMLOGIC_ZRAM_WRITEBACK
	atomic64_t bd_count;		/* no. of pages in backing device */
	atomic64_t bd_reads;		/* no. of reads from backing device */
	atomic64_t bd_writes;		/* no. of writes from backing device */
#endif
};

#ifdef CONFIG_AMLOGIC_ZRAM_MULTI_COMP
#define ZRAM_PRIMARY_COMP	0U
#define ZRAM_SECONDARY_COMP	1U
#define ZRAM_MAX_COMPS	4U
#else
#define ZRAM_PRIMARY_COMP	0U
#define ZRAM_SECONDARY_COMP	0U
#define ZRAM_MAX_COMPS	1U
#endif

struct zram {
	struct zram_table_entry *table;
	struct zs_pool *mem_pool;
	struct zcomp *comps[ZRAM_MAX_COMPS];
	struct zcomp_params params[ZRAM_MAX_COMPS];
	struct gendisk *disk;
	/* Prevent concurrent execution of device init */
	struct rw_semaphore init_lock;
	/*
	 * the number of pages zram can consume for storing compressed data
	 */
	unsigned long limit_pages;

	struct zram_stats stats;
	/*
	 * This is the limit on amount of *uncompressed* worth of data
	 * we can store in a disk.
	 */
	u64 disksize;	/* bytes */
	const char *comp_algs[ZRAM_MAX_COMPS];
	s8 num_active_comps;
	/*
	 * zram is claimed so open request will be failed
	 */
	bool claim; /* Protected by disk->open_mutex */
#ifdef CONFIG_AMLOGIC_ZRAM_WRITEBACK
	struct file *backing_dev;
	spinlock_t wb_limit_lock;
	bool wb_limit_enable;
	u64 bd_wb_limit;
	struct block_device *bdev;
	unsigned long *bitmap;
	unsigned long nr_pages;
#endif
#ifdef CONFIG_AMLOGIC_ZRAM_MEMORY_TRACKING
	struct dentry *debugfs_dir;
#endif
	atomic_t pp_in_progress;
#ifdef CONFIG_AMLOGIC_ZSM
	struct kmem_cache *zsobj_cachep;
	/* split to ZS_HEAD_HASH_TABLES for saving search time */
	struct zs_dup_object *hash_list[ZS_HEAD_HASH_TABLES];
	atomic_t merged_size;
	atomic_t merged_objects;
	atomic_t total_zs_obj;
	atomic_t random_objects;	/* can't be compressed */
	atomic_t dup_alloc_fail;	/* dup obj record alloc failed */
	spinlock_t dedup_lock[ZS_HEAD_HASH_TABLES];
#endif
};
#endif
