// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

/*
 * vdec es cma backend: TEE secmem allocates secure ES buffers from the
 * dedicated "linux,vdec_es_cma" CMA region via the OP-TEE RPC vdec_mem
 * ops. Split out of codec_mm.c; codec_mm.c only calls the hooks of
 * codec_mm_vdec_es_priv.h.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/types.h>
#include <linux/errno.h>
#include <linux/err.h>
#include <linux/string.h>
#include <linux/sizes.h>
#include <linux/time64.h>
#include <linux/cma.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/list.h>
#include <linux/math64.h>
#include <linux/genalloc.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/sched.h>
#include <linux/sched/task.h>
#include <linux/sched/clock.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>

#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <linux/amlogic/optee_vdec_mem.h>
#define KERNEL_ATRACE_TAG KERNEL_ATRACE_TAG_CODEC_MM
#include <trace/events/meson_atrace.h>
#include <linux/amlogic/aml_cma.h>

#include "codec_mm_priv.h"
#include "codec_mm_common.h"
#include "codec_mm_compact_priv.h"
#include "codec_mm_vdec_es_priv.h"

#ifdef VDEC_ES_CMA_BACKEND_EN
#if IS_ENABLED(CONFIG_AMLOGIC_TEE)
#include <linux/amlogic/tee.h>
#else
/* no tee driver: the stub is defined in codec_mm.c */
#define TEE_MEM_TYPE_STREAM_INPUT	0x4
u32 tee_register_mem(u32 type, phys_addr_t pa, size_t size);
#endif

static inline u64 codec_mm_get_current_us(void)
{
	return div64_u64(local_clock(), 1000);
}

static struct cma *vdec_es_cma_pool;
static bool vdec_es_cma_backend_en;
static bool vdec_es_cma_mmu_op_en;
/* reversed mode: dts "vdec_es_cma_revered" > 0. The whole pool is
 * cma_alloc'ed once at init and handed out from gen_pool afterwards,
 * so the region is never lent to the buddy allocator and per-alloc
 * migration cannot fail on pinned pages.
 */
static bool vdec_es_cma_reversed;
static struct gen_pool *vdec_es_cma_genpool;
static struct page *vdec_es_cma_reserved_pages;
static unsigned long vdec_es_cma_reserved_count;
/* statistics below are updated under es_cma_track_lock */
static u32 vdec_es_cma_buffer_used;
static unsigned long vdec_es_cma_pages_alloced;
static u32 es_cma_alloc_cnt;
static u32 es_cma_free_cnt;
static u32 es_cma_alloc_fail_cnt;
static u64 es_cma_alloc_fail_total_us;
static u64 es_cma_alloc_max_us;
static u64 es_cma_alloc_total_us;
static u64 es_cma_free_max_us;
static u64 es_cma_free_total_us;
static u64 es_cma_pagemap_load_us;
static u64 es_cma_tee_restore_us;
static u64 es_cma_pagemap_load_max_us;
static u64 es_cma_tee_restore_max_us;
/* preparation: the reusable pool is usually busy at probe time (buddy
 * lends the pages out early after boot), so the reversed lock-down and
 * the full pagemap are established by the "vdec_es_prep" kthread that
 * probe starts, with bounded retries. It never runs on the alloc path,
 * which may be a TEE RPC issued under g_secure_pool_mutex.
 */
static bool vdec_es_cma_reversed_requested;
static bool vdec_es_cma_pagemap_done;
static struct task_struct *vdec_es_cma_prep_task;
static bool vdec_es_cma_prep_done;
/* set while prep_finish() is draining the kthread: the pointer is
 * already cleared, but the thread may still run one last round, so
 * the idle retry must not start a concurrent prep_round
 */
static bool vdec_es_cma_prep_stopping;
static DEFINE_MUTEX(vdec_es_cma_prep_lock);
static DECLARE_WAIT_QUEUE_HEAD(vdec_es_cma_prep_wq);
/* woken when vdec_es_cma_prep_stopping is cleared */
static DECLARE_WAIT_QUEUE_HEAD(vdec_es_cma_prep_stop_wq);
/* preparation statistics, shown in the codec_mm dump */
static u32 es_cma_prep_rounds;
static u32 es_cma_prep_fail_rounds;
/* reversed requested but not reached by the first alloc: one more try
 * each time the last per-alloc cma buffer is freed
 */
static void vdec_es_cma_idle_retry_fn(struct work_struct *work);
static DECLARE_WORK(vdec_es_cma_idle_work, vdec_es_cma_idle_retry_fn);
static u32 es_cma_idle_retry_cnt;
static u32 es_cma_idle_retry_ok;
/* live allocation ledger: one node per active buffer, allocated before
 * the buffer itself so that recording can never fail. A free that does
 * not match a node is rejected: it protects gen_pool_free() (BUG_ON on
 * an unallocated range) and cma_release() from double or bogus frees.
 */
struct vdec_es_cma_alloc_info {
	u64 paddr;
	u32 size;
	u32 pid;
	u32 tgid;
	char comm[TASK_COMM_LEN];
	u32 alloc_sec;
	/* the linear map was cleared at alloc: the free must restore it */
	bool cleared;
};

struct vdec_es_cma_track_node {
	struct list_head list;
	struct vdec_es_cma_alloc_info info;
};

static LIST_HEAD(es_cma_track_list);
static u32 es_cma_track_cnt;
static u32 es_cma_track_alloc_total;
static u32 es_cma_track_free_total;
static DEFINE_SPINLOCK(es_cma_track_lock);
static int vdec_es_cma_setup_full_pagemap(unsigned long pfn,
					  unsigned long count);
static void vdec_es_cma_prep_finish(void);

#define VDEC_ES_CMA_NAME "linux,vdec_es_cma"

static int codec_mm_vdec_es_cma_match(struct cma *cma, void *data)
{
	const char *name = cma_get_name(cma);

	if (name && !strcmp(name, VDEC_ES_CMA_NAME)) {
		vdec_es_cma_pool = cma;
		vdec_es_cma_pages_alloced = 0;
		return 1;
	}

	return 0;
}

/*
 * Whether this build can rebuild the linear map of the pool: the same
 * branches as codec_mm_setup_full_pagemap(). Cached at init in
 * vdec_es_cma_pagemap_need.
 */
static bool vdec_es_cma_pagemap_needed(void)
{
#if IS_MODULE(CONFIG_AMLOGIC_MEDIA_MODULE) && !IS_ENABLED(CONFIG_DEBUG_SPINLOCK)
	return (int)codec_mm_get_property_from_dts("random_access") > 0;
#elif IS_BUILTIN(CONFIG_AMLOGIC_MEDIA_MODULE) && defined(CONFIG_ARM64)
	return true;
#else
	/*
	 * media=m + DEBUG_SPINLOCK=y: the kallsyms-based path is compiled
	 * out by the module/DEBUG_SPINLOCK guard, and &init_mm is not
	 * exported for module use, so no full pagemap can be installed.
	 */
	return false;
#endif
}

/*
 * Rebuild the linear map of the pool as page-granular ptes so that
 * cma_mmu_op() can clear / restore single buffers later. The block
 * mapping is torn down before the ptes are installed, so the caller
 * must own every page of [pfn, pfn + count) while this runs.
 * vdec_es_cma_mmu_op_en is only set once the ptes are installed.
 */
static int vdec_es_cma_setup_full_pagemap(unsigned long pfn,
					  unsigned long count)
{
	int ret;

	if (!vdec_es_cma_pagemap_needed()) {
		WRITE_ONCE(vdec_es_cma_mmu_op_en, false);
		return 0;
	}

	ret = codec_mm_setup_full_pagemap(pfn, count);
	WRITE_ONCE(vdec_es_cma_mmu_op_en, !ret);
	return ret;
}

static bool vdec_es_cma_pagemap_need;

/* caller owns the whole pool and nobody can allocate from it */
static void vdec_es_cma_pagemap_build_held(unsigned long pfn,
					   unsigned long count)
{
	u64 startus = codec_mm_get_current_us();

	if (vdec_es_cma_setup_full_pagemap(pfn, count)) {
		WRITE_ONCE(vdec_es_cma_mmu_op_en, false);
		pr_err("%s: full pagemap failed, mmu op disabled\n", __func__);
	}
	WRITE_ONCE(vdec_es_cma_pagemap_done, true);
	es_cma_pagemap_load_us = codec_mm_get_current_us() - startus;
	if (es_cma_pagemap_load_us > es_cma_pagemap_load_max_us)
		es_cma_pagemap_load_max_us = es_cma_pagemap_load_us;
}

/* cma_alloc() on the es pool, serialized against its compaction */
static struct page *vdec_es_cma_alloc_pages(unsigned long count)
{
	struct page *page;

	codec_mm_es_compact_lock();
	range_conflict_check_wait(vdec_es_cma_pool, count, 0);
	page = cma_alloc(vdec_es_cma_pool, count, 0,
			 GFP_KERNEL | __GFP_NOWARN);
	codec_mm_es_compact_unlock();

	return page;
}

/*
 * Unlocked release: the caller either holds vdec_es_cma_prep_lock (the
 * idle retry path), or no concurrent reader can reach the genpool (the
 * setup error path runs before vdec_es_cma_reversed is published, and
 * the module exit path runs after the last reader is gone). The
 * preparation kthread itself never takes vdec_es_cma_prep_lock.
 */
static void vdec_es_cma_reversed_release_locked(void)
{
	/* pairs with smp_load_acquire on the alloc/dump/free readers */
	smp_store_release(&vdec_es_cma_reversed, false);
	if (vdec_es_cma_genpool) {
		gen_pool_destroy(vdec_es_cma_genpool);
		vdec_es_cma_genpool = NULL;
	}
	if (vdec_es_cma_reserved_pages) {
		cma_release(vdec_es_cma_pool, vdec_es_cma_reserved_pages,
			    vdec_es_cma_reserved_count);
		vdec_es_cma_reserved_pages = NULL;
	}
}

static void vdec_es_cma_reversed_release(void)
{
	mutex_lock(&vdec_es_cma_prep_lock);
	vdec_es_cma_reversed_release_locked();
	mutex_unlock(&vdec_es_cma_prep_lock);
}

/*
 * reversed mode: take the whole pool out of buddy's reach once, then
 * hand out ranges from gen_pool. Allocation becomes O(1) with no
 * migration, so the pinned-page EBUSY failures of the per-alloc path
 * cannot happen. The pool is not published here: the caller builds
 * the full pagemap first and then sets vdec_es_cma_reversed.
 */
static int vdec_es_cma_reversed_setup(void)
{
	phys_addr_t base = cma_get_base(vdec_es_cma_pool);
	unsigned long count = cma_get_size(vdec_es_cma_pool) >> PAGE_SHIFT;
	int ret;

	/* gen_pool stores phys addresses in unsigned long: reject a pool
	 * above 4GB on 32-bit kernels (even LPAE, where phys_addr_t is
	 * 64-bit but unsigned long stays 32-bit), instead of silently
	 * truncating in gen_pool_add_virt/gen_pool_alloc.
	 */
	if (!IS_ENABLED(CONFIG_64BIT) && IS_ENABLED(CONFIG_PHYS_ADDR_T_64BIT) &&
	    upper_32_bits(base)) {
		pr_err("%s: pool %pa above 4GB not supported\n",
		       __func__, &base);
		return -EINVAL;
	}
	/* gen_pool_alloc() returns 0 on failure: a pool at pa 0 would
	 * make its first range look like an allocation failure
	 */
	if (!base) {
		pr_err("%s: pool at pa 0 not supported\n", __func__);
		return -EINVAL;
	}

	vdec_es_cma_reserved_pages = vdec_es_cma_alloc_pages(count);
	if (!vdec_es_cma_reserved_pages) {
		/* expected while the pool is busy: retried, rate limited */
		pr_info_ratelimited("%s: reserve whole pool %lu pages failed\n",
				    __func__, count);
		return -ENOMEM;
	}
	vdec_es_cma_reserved_count = count;

	/* first use of every range: drop the dirty lines buddy left in
	 * the pool. Afterwards the pages only cycle inside this backend,
	 * and the clean of the free path leaves no dirty line behind.
	 */
	codec_mm_inval_cache((dma_addr_t)base, count << PAGE_SHIFT);

	vdec_es_cma_genpool = gen_pool_create(PAGE_SHIFT, -1);
	if (!vdec_es_cma_genpool) {
		ret = -ENOMEM;
		goto err;
	}

	ret = gen_pool_add_virt(vdec_es_cma_genpool, (unsigned long)base,
				(unsigned long)base, count << PAGE_SHIFT, -1);
	if (ret)
		goto err;

	return 0;

err:
	/* unlocked: reversed was never published, so there are no
	 * genpool readers, and the callers of this error path either
	 * hold prep_lock (idle retry) or run lock-free (kthread);
	 * taking the lock here would self-deadlock the former.
	 */
	vdec_es_cma_reversed_release_locked();
	return ret;
}

/*
 * One preparation round. Returns 0 when nothing is left to do,
 * -EBUSY when the pool could not be held and another round is needed.
 * Called by the vdec_es_prep kthread before the first alloc, then by
 * the idle retry work once the kthread is stopped: never both at once.
 */
static int vdec_es_cma_prep_round(void)
{
	struct cma *pool = vdec_es_cma_pool;
	unsigned long total = cma_get_size(pool) >> PAGE_SHIFT;
	unsigned long pfn = cma_get_base(pool) >> PAGE_SHIFT;
	struct page *page;
	int ret;

	if (!vdec_es_cma_pagemap_need)
		/* nothing to map: publish completion to readers */
		WRITE_ONCE(vdec_es_cma_pagemap_done, true);

	if (READ_ONCE(vdec_es_cma_reversed_requested) && !vdec_es_cma_reversed) {
		ret = vdec_es_cma_reversed_setup();
		if (ret == -EINVAL) {
			/* permanent (pool above 4GB on 32-bit, or at pa 0) */
			WRITE_ONCE(vdec_es_cma_reversed_requested, false);
			pr_err("vdec es cma: reversed mode unsupported, per-alloc cma\n");
		}
		if (ret)
			return -EBUSY;

		/* whole pool held and unpublished: safe to rewrite the map */
		if (!vdec_es_cma_pagemap_done)
			vdec_es_cma_pagemap_build_held(pfn, total);
		/* pairs with smp_load_acquire on the alloc/free/dump readers */
		smp_store_release(&vdec_es_cma_reversed, true);
		return 0;
	}

	if (!vdec_es_cma_pagemap_done) {
		/* hold the whole pool while its linear map is rewritten */
		page = vdec_es_cma_alloc_pages(total);
		if (!page)
			return -EBUSY;
		vdec_es_cma_pagemap_build_held(pfn, total);
		cma_release(pool, page, total);
	}

	return 0;
}

/*
 * Retry schedule of the vdec_es_prep kthread, tunable as one array:
 * up to sched[3] rounds, the first sched[1] of them sched[0] ms apart
 * (catch the pool idle early after boot), then sched[2] ms apart.
 */
#define VDEC_ES_CMA_PREP_FAST_MS	1000
#define VDEC_ES_CMA_PREP_FAST_ROUNDS	10
#define VDEC_ES_CMA_PREP_SLOW_MS	5000
#define VDEC_ES_CMA_PREP_MAX_ROUNDS	30
#define VDEC_ES_CMA_PREP_SCHED_NUM	4

static uint vdec_es_cma_prep_sched[VDEC_ES_CMA_PREP_SCHED_NUM] = {
	VDEC_ES_CMA_PREP_FAST_MS,	/* [0]: fast interval ms */
	VDEC_ES_CMA_PREP_FAST_ROUNDS,	/* [1]: rounds at fast interval */
	VDEC_ES_CMA_PREP_SLOW_MS,	/* [2]: slow interval ms */
	VDEC_ES_CMA_PREP_MAX_ROUNDS,	/* [3]: max total rounds */
};
module_param_array(vdec_es_cma_prep_sched, uint, NULL, 0644);

/*
 * Started by probe. Exits when the preparation succeeds, when the
 * rounds are exhausted, or when the first allocation stops it: the
 * mode (reversed or per-alloc cma) is then fixed for this boot.
 */
static int vdec_es_cma_prep_thread(void *data)
{
	u32 max_rounds = clamp_t(u32, READ_ONCE(vdec_es_cma_prep_sched[3]),
				 1, 1000);
	u32 interval_ms;
	int ret = -EBUSY;

	/*
	 * Not freezable on purpose: the first allocation stops this thread
	 * with kthread_stop(), which would block until thaw if the thread
	 * sat in the refrigerator (e.g. an allocation on the resume path).
	 */
	while (!kthread_should_stop() && es_cma_prep_rounds < max_rounds) {
		ret = vdec_es_cma_prep_round();
		es_cma_prep_rounds++;
		if (!ret)
			break;
		es_cma_prep_fail_rounds++;
		if (es_cma_prep_rounds >= max_rounds)
			break;	/* no pointless last sleep */

		if (es_cma_prep_rounds < READ_ONCE(vdec_es_cma_prep_sched[1]))
			interval_ms = READ_ONCE(vdec_es_cma_prep_sched[0]);
		else
			interval_ms = READ_ONCE(vdec_es_cma_prep_sched[2]);
		interval_ms = clamp_t(u32, interval_ms, 100, 60000);

		/* Return value intentionally ignored: the wait is only a pacing
		 * sleep between prep rounds; wake-up reason is re-derived from
		 * kthread_should_stop()/es_cma_prep_rounds at the loop head.
		 */
		(void)wait_event_interruptible_timeout(vdec_es_cma_prep_wq,
						       kthread_should_stop(),
						       msecs_to_jiffies(interval_ms));
	}
	WRITE_ONCE(vdec_es_cma_prep_done, true);

	if (ret)
		pr_err("%s: %s after %u rounds, per-alloc cma mode\n", __func__,
		       kthread_should_stop() ? "stopped by first alloc" : "gave up",
		       es_cma_prep_rounds);
	else
		pr_info("%s: done in %u rounds, %s mode, mmu_op:%d\n", __func__,
			es_cma_prep_rounds,
			vdec_es_cma_reversed ? "reversed" : "per-alloc cma",
			READ_ONCE(vdec_es_cma_mmu_op_en));
	return ret;
}

/*
 * First allocation (or module exit): stop the preparation and fix the
 * mode. The lock is not held across kthread_stop(): the round in
 * progress may take long (whole-pool cma_alloc with migration), and
 * the dump and reversed alloc/free paths would stall behind it.
 * kthread_stop() waits for that round, and every other caller waits
 * for the claimer below, so no allocation proceeds before a reversed
 * lock-down is either fully published or not started at all.
 */
static void vdec_es_cma_prep_finish(void)
{
	struct task_struct *task;
	bool backend_en;

	mutex_lock(&vdec_es_cma_prep_lock);
	task = vdec_es_cma_prep_task;
	if (task) {
		/* claim the stop first: a concurrent finish() must not retry */
		WRITE_ONCE(vdec_es_cma_prep_task, NULL);
		/* the pointer is gone but the thread is still alive until
		 * kthread_stop() returns: keep the idle retry out so it
		 * cannot race a prep_round with the draining thread
		 */
		WRITE_ONCE(vdec_es_cma_prep_stopping, true);
	}
	/* pairs with the release in codec_mm_vdec_es_init() */
	backend_en = smp_load_acquire(&vdec_es_cma_backend_en);
	mutex_unlock(&vdec_es_cma_prep_lock);

	if (!task) {
		/* another caller is stopping the thread: wait for its round */
		if (READ_ONCE(vdec_es_cma_prep_stopping))
			wait_event(vdec_es_cma_prep_stop_wq,
				   !READ_ONCE(vdec_es_cma_prep_stopping));
		return;
	}

	kthread_stop(task);
	put_task_struct(task);
	/* the thread is dead: the idle retry may run again */
	mutex_lock(&vdec_es_cma_prep_lock);
	WRITE_ONCE(vdec_es_cma_prep_stopping, false);
	mutex_unlock(&vdec_es_cma_prep_lock);
	wake_up_all(&vdec_es_cma_prep_stop_wq);
	/* not on the probe error path: no backend, no mode */
	if (backend_en)
		pr_info("vdec es cma: %s mode fixed, prep rounds:%u fail:%u\n",
			/* pairs with smp_store_release in prep_round */
			smp_load_acquire(&vdec_es_cma_reversed) ?
			"reversed" : "per-alloc cma",
			es_cma_prep_rounds, es_cma_prep_fail_rounds);
}

/* idle retries after the first alloc; 0 means no limit */
#define VDEC_ES_CMA_IDLE_RETRY_MAX	10
static uint vdec_es_cma_idle_retry_max = VDEC_ES_CMA_IDLE_RETRY_MAX;
module_param(vdec_es_cma_idle_retry_max, uint, 0644);
static bool vdec_es_cma_exiting;

/*
 * The preparation stopped at the first alloc without reaching what was
 * needed (reversed mode, or the full pagemap), and retry budget is left.
 */
static bool vdec_es_cma_idle_retry_wanted(void)
{
	uint max = READ_ONCE(vdec_es_cma_idle_retry_max);

	if (READ_ONCE(vdec_es_cma_exiting))
		return false;
	if (max && READ_ONCE(es_cma_idle_retry_cnt) >= max)
		return false;
	if (READ_ONCE(vdec_es_cma_prep_task))
		return false;
	if (READ_ONCE(vdec_es_cma_prep_stopping))
		return false;
	return (READ_ONCE(vdec_es_cma_reversed_requested) &&
		/* pairs with smp_store_release in prep_round */
		!smp_load_acquire(&vdec_es_cma_reversed)) ||
	       !READ_ONCE(vdec_es_cma_pagemap_done);
}

/*
 * The last per-alloc cma buffer was freed while the preparation is
 * unfinished: try it once more (reversed lock-down, else full pagemap).
 * It runs in a freezable work, not on the free path (which may be a
 * TEE RPC under g_secure_pool_mutex). Both need the whole pool, so it
 * can only succeed while no buffer is alive: if an allocation wins the
 * race the attempt fails and the pool stays as is until the next idle.
 */
static void vdec_es_cma_idle_retry_fn(struct work_struct *work)
{
	mutex_lock(&vdec_es_cma_prep_lock);
	/* wanted() rechecks "exiting" under this lock: a free that
	 * passed its check before module exit set the flag, or that
	 * queued the work after cancel_work_sync(), is stopped here;
	 * the lock also serializes against the release in exit.
	 */
	if (vdec_es_cma_idle_retry_wanted()) {
		WRITE_ONCE(es_cma_idle_retry_cnt, es_cma_idle_retry_cnt + 1);
		if (!vdec_es_cma_prep_round()) {
			es_cma_idle_retry_ok++;
			pr_info("vdec es cma: pool idle, %s ready (try %u)\n",
				/* pairs with smp_store_release in prep_round */
				smp_load_acquire(&vdec_es_cma_reversed) ?
				"reversed mode" : "full pagemap",
				es_cma_idle_retry_cnt);
		} else {
			/* may repeat at every playback end: rate limited */
			pr_info_ratelimited("vdec es cma: pool idle, still busy, stay cma (try %u)\n",
					    es_cma_idle_retry_cnt);
		}
	}
	mutex_unlock(&vdec_es_cma_prep_lock);
}

/* the node is allocated by the caller beforehand: this cannot fail */
static void vdec_es_cma_track_add(struct vdec_es_cma_track_node *node,
				  u64 paddr, u32 size, unsigned long count,
				  bool cleared, u64 spendus)
{
	struct vdec_es_cma_alloc_info *info = &node->info;

	info->paddr = paddr;
	info->size = size;
	info->cleared = cleared;
	info->pid = current->pid;
	info->tgid = current->tgid;
	/* full-size copy of the always-NUL-terminated current->comm:
	 * reading own task->comm needs no task_lock, and the fixed-size
	 * memcpy keeps the pad bytes without sized_strscpy arithmetic.
	 */
	memcpy(info->comm, current->comm, TASK_COMM_LEN);
	info->alloc_sec = (u32)(jiffies / HZ);

	spin_lock(&es_cma_track_lock);
	list_add_tail(&node->list, &es_cma_track_list);
	es_cma_track_cnt++;
	es_cma_track_alloc_total++;
	vdec_es_cma_buffer_used++;
	vdec_es_cma_pages_alloced += count;
	es_cma_alloc_cnt++;
	es_cma_alloc_total_us += spendus;
	if (spendus > es_cma_alloc_max_us)
		es_cma_alloc_max_us = spendus;
	spin_unlock(&es_cma_track_lock);
}

/* unlink the node of a live buffer; NULL means a double or bogus free */
static struct vdec_es_cma_track_node *vdec_es_cma_track_take(u64 paddr,
							      u32 size)
{
	struct vdec_es_cma_track_node *node, *found = NULL;

	spin_lock(&es_cma_track_lock);
	list_for_each_entry(node, &es_cma_track_list, list) {
		if (node->info.paddr == paddr &&
		    PAGE_ALIGN(node->info.size) == PAGE_ALIGN(size)) {
			list_del(&node->list);
			es_cma_track_cnt--;
			es_cma_track_free_total++;
			found = node;
			break;
		}
	}
	spin_unlock(&es_cma_track_lock);

	return found;
}

/* returns the number of es buffers still alive */
static u32 vdec_es_cma_stat_free(unsigned long count, u64 spendus)
{
	u32 used;

	spin_lock(&es_cma_track_lock);
	used = --vdec_es_cma_buffer_used;
	vdec_es_cma_pages_alloced -= count;
	es_cma_free_cnt++;
	es_cma_free_total_us += spendus;
	if (spendus > es_cma_free_max_us)
		es_cma_free_max_us = spendus;
	spin_unlock(&es_cma_track_lock);

	return used;
}

static void vdec_es_cma_stat_fail(u64 spendus)
{
	spin_lock(&es_cma_track_lock);
	es_cma_alloc_fail_cnt++;
	es_cma_alloc_fail_total_us += spendus;
	spin_unlock(&es_cma_track_lock);
}

/*
 * When cma_alloc fails due to buddy-borrowed pages inside the pool
 * (migrate EBUSY), give the compaction thread (which also scans this
 * pool) a chance to push them out, then retry. The whole retry is
 * bounded by VDEC_ES_CMA_RETRY_TOTAL_MS: the TEE RPC caller may hold
 * g_secure_pool_mutex and occupies an OP-TEE thread meanwhile.
 */
#define VDEC_ES_CMA_RETRY_MAX		10
#define VDEC_ES_CMA_RETRY_MS		200
#define VDEC_ES_CMA_RETRY_TOTAL_MS	3000
static int vdec_es_cma_retry_max = VDEC_ES_CMA_RETRY_MAX;
module_param(vdec_es_cma_retry_max, int, 0644);
static int vdec_es_cma_retry_ms = VDEC_ES_CMA_RETRY_MS;
module_param(vdec_es_cma_retry_ms, int, 0644);

/*
 * Clear the linear map of a fresh buffer when asked and supported;
 * *cleared tells whether the free must restore it.
 */
static int vdec_es_cma_clear_pagemap(struct page *page, unsigned long count,
				     bool clear_pagemap, bool *cleared)
{
	*cleared = false;
	if (!clear_pagemap || !READ_ONCE(vdec_es_cma_mmu_op_en))
		return 0;

	if (cma_mmu_op(page, count, false)) {
		cma_mmu_op(page, count, true);
		return -EINVAL;
	}
	*cleared = true;
	return 0;
}

/* reversed mode: one gen_pool allocation, no migration, no retry */
static int vdec_es_cma_alloc_reversed(unsigned long count,
				      bool clear_pagemap, phys_addr_t *pa,
				      bool *cleared)
{
	unsigned long offset;
	struct page *page;

	offset = gen_pool_alloc(vdec_es_cma_genpool, count << PAGE_SHIFT);
	if (!offset) {
		pr_err("%s: gen_pool alloc %lu pages failed\n",
		       __func__, count);
		return -ENOMEM;
	}

	page = pfn_to_page(__phys_to_pfn(offset));
	if (vdec_es_cma_clear_pagemap(page, count, clear_pagemap, cleared)) {
		gen_pool_free(vdec_es_cma_genpool, offset, count << PAGE_SHIFT);
		pr_err("%s, clear pagemap failed, pa:%lx\n", __func__, offset);
		return -EINVAL;
	}

	*pa = offset;
	return 0;
}

/* legacy mode: per-alloc cma_alloc, -ENOMEM means "retry may help" */
static int vdec_es_cma_alloc_legacy(unsigned long count,
				    bool clear_pagemap, phys_addr_t *pa,
				    bool *cleared)
{
	struct page *page;

	page = vdec_es_cma_alloc_pages(count);
	if (!page)
		return -ENOMEM;

	/* the pages come back from buddy with the dirty lines its users
	 * left: a late eviction would overwrite what the TEE or decoder
	 * writes by DMA. Drop them before the clear, while the map exists.
	 */
	codec_mm_inval_cache((dma_addr_t)page_to_phys(page),
			     count << PAGE_SHIFT);

	if (vdec_es_cma_clear_pagemap(page, count, clear_pagemap, cleared)) {
		cma_release(vdec_es_cma_pool, page, count);
		pr_err("%s, clear pagemap failed, pa:%llx\n",
		       __func__, (u64)((phys_addr_t)page_to_pfn(page) << PAGE_SHIFT));
		return -EINVAL;
	}

	*pa = page_to_phys(page);
	return 0;
}

static int vdec_es_cma_alloc_common(u32 size, u64 *paddr,
				    bool clear_pagemap, bool retry)
{
	struct vdec_es_cma_track_node *node;
	unsigned long count;
	phys_addr_t pa = 0;
	bool cleared = false;
	u64 startus, deadline;
	int retry_max, retry_ms, i, ret = -ENOMEM;

	/* PAGE_ALIGN() of a u32 wraps to 0 above U32_MAX - PAGE_SIZE + 1 */
	if (!paddr || !size || size > U32_MAX - PAGE_SIZE + 1)
		return -EINVAL;
	if (!vdec_es_cma_pool)
		return -EINVAL;
	/* module exit: the pool is about to be torn down */
	if (READ_ONCE(vdec_es_cma_exiting))
		return -ENODEV;

	count = PAGE_ALIGN(size) >> PAGE_SHIFT;
	/* larger than the whole pool: no retry can help, fail at once */
	if (count > cma_get_size(vdec_es_cma_pool) >> PAGE_SHIFT)
		return -ENOMEM;

	/* the first allocation fixes the mode: stop the preparation,
	 * or wait for the caller that is stopping it
	 */
	if (unlikely(READ_ONCE(vdec_es_cma_prep_task) ||
		     READ_ONCE(vdec_es_cma_prep_stopping)))
		vdec_es_cma_prep_finish();

	node = kmalloc(sizeof(*node), GFP_KERNEL);
	if (!node)
		return -ENOMEM;

	retry_max = retry ?
		clamp_t(int, READ_ONCE(vdec_es_cma_retry_max), 0, 20) : 0;
	retry_ms = clamp_t(int, READ_ONCE(vdec_es_cma_retry_ms), 10, 1000);

	ATRACE_ASYNC_BEGIN("vdec_es_cma_alloc", size);
	startus = codec_mm_get_current_us();
	deadline = startus + VDEC_ES_CMA_RETRY_TOTAL_MS * USEC_PER_MSEC;

	for (i = 0; ; i++) {
		/* pairs with smp_store_release in prep_round */
		if (smp_load_acquire(&vdec_es_cma_reversed)) {
			mutex_lock(&vdec_es_cma_prep_lock);
			if (vdec_es_cma_genpool)
				ret = vdec_es_cma_alloc_reversed(count,
								 clear_pagemap,
								 &pa, &cleared);
			else
				ret = -EINVAL;
			mutex_unlock(&vdec_es_cma_prep_lock);
			break;
		}
		ret = vdec_es_cma_alloc_legacy(count, clear_pagemap, &pa,
					       &cleared);
		if (ret != -ENOMEM || i >= retry_max ||
		    codec_mm_get_current_us() >= deadline)
			break;
		pr_info("%s: cma_alloc %lu pages failed, retry %d\n",
			__func__, count, i + 1);
		msleep(retry_ms);
	}

	if (ret) {
		vdec_es_cma_stat_fail(codec_mm_get_current_us() - startus);
		if (ret == -ENOMEM && retry)
			pr_err("%s: cma_alloc %lu pages failed after %d retries\n",
			       __func__, count, i);
		kfree(node);
		ATRACE_ASYNC_END("vdec_es_cma_alloc", size);
		return ret;
	}

	*paddr = pa;
	vdec_es_cma_track_add(node, pa, size, count, cleared,
			      codec_mm_get_current_us() - startus);
	ATRACE_ASYNC_END("vdec_es_cma_alloc", size);
	return 0;
}

/* TEE RPC entry: bounded retry, may clear the linear map */
int codec_mm_vdec_es_cma_alloc(u32 size, u64 *paddr, bool clear_pagemap)
{
	return vdec_es_cma_alloc_common(size, paddr, clear_pagemap, true);
}

/* callers with their own fallback: a single attempt, no retry */
int codec_mm_vdec_es_cma_try_alloc(u32 size, u64 *paddr)
{
	return vdec_es_cma_alloc_common(size, paddr, false, false);
}

int codec_mm_vdec_es_cma_free(u64 paddr, u32 size, bool restore_pagemap)
{
	struct vdec_es_cma_track_node *node;
	unsigned long count;
	u64 base, cma_size, len;
	struct page *page;
	u64 startus;
	u32 used;

	ATRACE_ASYNC_BEGIN("vdec_es_cma_free", size);
	/* same size rules as the alloc: an unaligned size is rounded up */
	if (!vdec_es_cma_pool || !paddr || !size ||
	    size > U32_MAX - PAGE_SIZE + 1)
		goto err;

	if (!PAGE_ALIGNED(paddr))
		goto err;

	count = PAGE_ALIGN(size) >> PAGE_SHIFT;
	len = (u64)count << PAGE_SHIFT;
	base = cma_get_base(vdec_es_cma_pool);
	cma_size = cma_get_size(vdec_es_cma_pool);
	/* written so that paddr + len cannot wrap */
	if (paddr < base || paddr - base > cma_size ||
	    len > cma_size - (paddr - base))
		goto err;

	/* validate ownership before touching the pagemap or the pool */
	node = vdec_es_cma_track_take(paddr, size);
	if (!node)
		goto err;

	/* restore what the alloc actually cleared, whatever the caller says */
	page = pfn_to_page(__phys_to_pfn(paddr));
	if (node->info.cleared) {
		if (!restore_pagemap)
			pr_warn_ratelimited("%s: pa:%llx cleared at alloc, restoring anyway\n",
					    __func__, paddr);
		cma_mmu_op(page, count, true);
	}

	/* write back what the CPU wrote (the clear_es scrub): an
	 * invalidation would discard the zeroes. No dirty line is left
	 * for a late eviction over the next owner's DMA, and the clean
	 * lines that stay never write back. The map was restored above,
	 * cache maintenance by VA needs it.
	 */
	codec_mm_clean_cache((dma_addr_t)paddr, count << PAGE_SHIFT);

	startus = codec_mm_get_current_us();
	/*
	 * pairs with smp_store_release in prep_round; the mutex below
	 * also serializes against vdec_es_cma_reversed_release().
	 */
	if (smp_load_acquire(&vdec_es_cma_reversed)) {
		mutex_lock(&vdec_es_cma_prep_lock);
		if (vdec_es_cma_genpool)
			gen_pool_free(vdec_es_cma_genpool,
				      (unsigned long)paddr,
				      count << PAGE_SHIFT);
		else
			WARN_ON(1);
		mutex_unlock(&vdec_es_cma_prep_lock);
	} else {
		WARN_ON(!cma_release(vdec_es_cma_pool, page, count));
	}
	used = vdec_es_cma_stat_free(count,
				     codec_mm_get_current_us() - startus);
	kfree(node);
	/* last cma buffer gone: give the unfinished preparation a chance */
	if (!used && vdec_es_cma_idle_retry_wanted())
		queue_work(system_freezable_wq, &vdec_es_cma_idle_work);
	ATRACE_ASYNC_END("vdec_es_cma_free", size);
	return 0;

err:
	ATRACE_ASYNC_END("vdec_es_cma_free", size);
	pr_err("%s, paddr:%llx size:%u\n", __func__, paddr, size);
	return -EINVAL;
}

static const struct optee_vdec_mem_ops codec_mm_vdec_mem_ops = {
	.alloc = codec_mm_vdec_es_cma_alloc,
	.free = codec_mm_vdec_es_cma_free,
	.backend_supported = codec_mm_vdec_es_cma_backend_supported,
};

struct cma *codec_mm_get_vdec_es_cma_pool(void)
{
	return READ_ONCE(vdec_es_cma_pool);
}

bool codec_mm_vdec_es_cma_backend_supported(void)
{
	/* pairs with the release in codec_mm_vdec_es_init() */
	return smp_load_acquire(&vdec_es_cma_backend_en);
}

void codec_mm_vdec_es_init(void)
{
	struct task_struct *task = NULL;
	phys_addr_t base;

	/* the secure vdec reserved region takes precedence */
	if (codec_mm_secure_vdec_max_addr())
		return;

	/* already set up (probe run again): keep the backend as it is */
	if (vdec_es_cma_pool)
		return;

	vdec_es_cma_backend_en = false;

	cma_for_each_area(codec_mm_vdec_es_cma_match, NULL);
	if (!vdec_es_cma_pool)
		return;

	base = cma_get_base(vdec_es_cma_pool);

	/* dts "vdec_es_cma_revered" > 0: reserve the whole pool once and
	 * serve per-alloc requests from gen_pool. The getter returns u32,
	 * so a missing property (-EINVAL) would look like a huge positive
	 * value: reinterpret as int first.
	 */
	if ((int)codec_mm_get_property_from_dts("vdec_es_cma_revered") > 0)
		vdec_es_cma_reversed_requested = true;
	vdec_es_cma_pagemap_need = vdec_es_cma_pagemap_needed();
	if (!vdec_es_cma_pagemap_need)
		WRITE_ONCE(vdec_es_cma_pagemap_done, true);

	/* The reversed lock-down and the full pagemap both need the whole
	 * pool; the vdec_es_prep kthread prepares them in the background
	 * until the first allocation, which then fixes the mode. Until
	 * the pagemap is built, vdec_es_cma_mmu_op_en stays false and
	 * callers skip cma_mmu_op. The thread is published and woken
	 * before the backend is registered: no allocation can miss it,
	 * and "task" is never touched once the ops are registered, since
	 * the first allocation may then stop and drop it at any time.
	 */
	if (vdec_es_cma_reversed_requested || vdec_es_cma_pagemap_need) {
		task = kthread_create(vdec_es_cma_prep_thread, NULL,
				      "vdec_es_prep");
		if (IS_ERR(task)) {
			pr_err("vdec es cma: prep thread failed %ld, per-alloc cma mode\n",
			       PTR_ERR(task));
			task = NULL;
		} else {
			/* kept until prep_finish(): the thread may exit first */
			get_task_struct(task);
			WRITE_ONCE(vdec_es_cma_prep_task, task);
			wake_up_process(task);
		}
	}

	if (tee_register_mem(TEE_MEM_TYPE_STREAM_INPUT,
			     base, cma_get_size(vdec_es_cma_pool)))
		goto err;

	if (optee_register_vdec_mem_ops(&codec_mm_vdec_mem_ops))
		goto err;

	/* release: whoever sees the backend enabled also sees prep_task */
	smp_store_release(&vdec_es_cma_backend_en, true);
	pr_info("register vdec es cma %pa size %lu, prep %s\n",
		&base, cma_get_size(vdec_es_cma_pool),
		task ? "started" :
		(vdec_es_cma_reversed_requested || vdec_es_cma_pagemap_need) ?
		"failed" : "not needed");
	return;

err:
	vdec_es_cma_prep_finish();
	/* the thread may have reserved the whole pool before it stopped */
	vdec_es_cma_reversed_release();
	WRITE_ONCE(vdec_es_cma_pool, NULL);
}

int codec_mm_vdec_es_dump_size(void)
{
	int size;

	/* a track line is ~71 chars, codec_mm_get_string_offset() adds PREFIX_MAX
	 * per line plus the LOG_LINE_MAX padding: budget 160 + PREFIX_MAX.
	 * The count may still grow before the dump, so codec_mm_vdec_es_dump()
	 * also stops early when the buffer is nearly full.
	 */
	spin_lock(&es_cma_track_lock);
	size = (es_cma_track_cnt + 12) * (160 + PREFIX_MAX);
	spin_unlock(&es_cma_track_lock);

	return size;
}

/*
 * The VDEC_ES_CMA part of the codec_mm dump, appended at pbuf with the
 * same line accounting as dump_mem_infos(). Returns the advanced pbuf.
 */
char *codec_mm_vdec_es_dump(char *pbuf, int buf_size, int *tsize,
			    int *buf_len)
{
	struct vdec_es_cma_alloc_info *snap = NULL;
	int s = 0;

	if (!pbuf || buf_size <= 0 || !tsize || !buf_len)
		return pbuf;

	if (vdec_es_cma_pool) {
		struct vdec_es_cma_track_node *node;
		u32 snap_max, track_cnt, j;
		u32 used_cnt, alloc_cnt, alloc_fail_cnt;
		u32 free_cnt;
		u64 alloc_total_us, alloc_max_us, alloc_fail_total_us;
		u64 free_total_us, free_max_us;
		bool track_more = false;
		unsigned long es_used;
		unsigned long pool_size = cma_get_size(vdec_es_cma_pool);
		unsigned long used_kb, free_kb;
		long long counter_free_kb;

		spin_lock(&es_cma_track_lock);
		es_used = vdec_es_cma_pages_alloced;
		used_cnt = vdec_es_cma_buffer_used;
		alloc_cnt = es_cma_alloc_cnt;
		alloc_total_us = es_cma_alloc_total_us;
		alloc_max_us = es_cma_alloc_max_us;
		alloc_fail_cnt = es_cma_alloc_fail_cnt;
		alloc_fail_total_us = es_cma_alloc_fail_total_us;
		free_cnt = es_cma_free_cnt;
		free_total_us = es_cma_free_total_us;
		free_max_us = es_cma_free_max_us;
		spin_unlock(&es_cma_track_lock);

		used_kb = (es_used << PAGE_SHIFT) / SZ_1K;
		/* signed: a drift of the counter above the pool size (the
		 * mismatch this cross-check exists to expose) must print
		 * as a negative, not wrap into a huge unsigned value
		 */
		counter_free_kb = (long long)(pool_size / SZ_1K) - used_kb;
		/* pairs with smp_store_release in vdec_es_cma_prep_round() */
		if (smp_load_acquire(&vdec_es_cma_reversed)) {
			/* read back from gen_pool bitmap: cross-check
			 * against the pages_alloced counter to expose
			 * any alloc/free size mismatch drift. Locked:
			 * the release path destroys the genpool under
			 * the same mutex.
			 */
			mutex_lock(&vdec_es_cma_prep_lock);
			free_kb = vdec_es_cma_genpool ?
				  gen_pool_avail(vdec_es_cma_genpool) / SZ_1K :
				  counter_free_kb;
			mutex_unlock(&vdec_es_cma_prep_lock);
			s = snprintf(pbuf, buf_size - *tsize,
				"\tVDEC_ES_CMA pool size:%lu KB,alloced:%lu KB,free:%lu KB(genpool avail),free(counter):%lld KB\n",
				pool_size / SZ_1K, used_kb, free_kb,
				counter_free_kb);
		} else {
			s = snprintf(pbuf, buf_size - *tsize,
				"\tVDEC_ES_CMA pool size:%lu KB,alloced:%lu KB,free:%lld KB\n",
				pool_size / SZ_1K, used_kb, counter_free_kb);
		}
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		s = snprintf(pbuf, buf_size - *tsize,
				"\tVDEC_ES_CMA buffer used:%u\n",
				used_cnt);
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		s = snprintf(pbuf, buf_size - *tsize,
			"\tVDEC_ES_CMA alloc cnt:%u,total:%llu us,max:%llu us,avg:%llu us\n",
			alloc_cnt, alloc_total_us,
			alloc_max_us,
			alloc_cnt ?
			div_u64(alloc_total_us, alloc_cnt) : 0);
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		s = snprintf(pbuf, buf_size - *tsize,
			"\tVDEC_ES_CMA alloc fail cnt:%u,total:%llu us\n",
			alloc_fail_cnt, alloc_fail_total_us);
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		s = snprintf(pbuf, buf_size - *tsize,
			"\tVDEC_ES_CMA free cnt:%u,total:%llu us,max:%llu us,avg:%llu us\n",
			free_cnt, free_total_us,
			free_max_us,
			free_cnt ?
			div_u64(free_total_us, free_cnt) : 0);
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		s = snprintf(pbuf, buf_size - *tsize,
			"\tVDEC_ES_CMA pagemap load spend:%llu us,max:%llu us,tee restore spend:%llu us,max:%llu us\n",
			es_cma_pagemap_load_us, es_cma_pagemap_load_max_us,
			es_cma_tee_restore_us,
			es_cma_tee_restore_max_us);
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		s = snprintf(pbuf, buf_size - *tsize,
			"\tVDEC_ES_CMA mode:%s(dts:%s) prep:%s rounds:%u fail:%u idle_retry:%u ok:%u mmu_op:%d\n",
		/* pairs with smp_store_release in vdec_es_cma_prep_round() */
		smp_load_acquire(&vdec_es_cma_reversed) ?
			"reversed" : "cma",
		READ_ONCE(vdec_es_cma_reversed_requested) ? "reversed" : "cma",
			READ_ONCE(vdec_es_cma_prep_task) ?
		(READ_ONCE(vdec_es_cma_prep_done) ? "finished" : "running") :
		"finished",
			es_cma_prep_rounds, es_cma_prep_fail_rounds,
			es_cma_idle_retry_cnt, es_cma_idle_retry_ok,
			READ_ONCE(vdec_es_cma_mmu_op_en));
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);

		/*
		 * snapshot the tracks so the spinlock is never held across
		 * the snprintf calls of the print loop below: the copy is
		 * O(n) memcpy only. The size is read under the lock and
		 * the allocation happens outside it; if the count grows
		 * beyond the snapshot meanwhile, the dump marks **NOT END**
		 * instead of looping forever.
		 */
		spin_lock(&es_cma_track_lock);
		snap_max = es_cma_track_cnt + 16;
		spin_unlock(&es_cma_track_lock);
		snap = kvmalloc_array(snap_max, sizeof(*snap), GFP_KERNEL);
		spin_lock(&es_cma_track_lock);
		track_more = es_cma_track_cnt > snap_max;
		track_cnt = min_t(u32, es_cma_track_cnt, snap_max);
		if (snap) {
			j = 0;
			list_for_each_entry(node, &es_cma_track_list, list) {
				if (j >= track_cnt)
					break;
				snap[j++] = node->info;
			}
		}
		spin_unlock(&es_cma_track_lock);

		/* printing, like the snapshot above, stays outside the
		 * spinlock: only the header numbers were read under it
		 */
		s = snprintf(pbuf, buf_size - *tsize,
			"\tVDEC_ES_CMA tracks: alloc_total:%u free_total:%u active:%u\n",
			es_cma_track_alloc_total, es_cma_track_free_total,
			track_cnt);
		pbuf += codec_mm_get_string_offset(buf_len, tsize, s);

		if (!snap) {
			u32 cnt;

			/* out of memory: keep the dump functional */
			spin_lock(&es_cma_track_lock);
			cnt = es_cma_track_cnt;
			spin_unlock(&es_cma_track_lock);
			track_more = cnt > 0;
			track_cnt = 0;
		}
		if (track_cnt) {
			s = snprintf(pbuf, buf_size - *tsize,
				"\t  idx paddr        size(KB)   pid  tgid  comm               age(s)\n");
			pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		}
		for (j = 0; j < track_cnt; j++) {
			const struct vdec_es_cma_alloc_info *info = &snap[j];

			/* the count may have grown since the size estimate */
			if (*tsize > buf_size - LOG_LINE_MAX) {
				track_more = true;
				break;
			}
			s = snprintf(pbuf, buf_size - *tsize,
				"\t%5u 0x%010llx   %8u  %5u %5u  %-16s %8u\n",
				j, (unsigned long long)info->paddr,
				info->size >> 10,
				info->pid, info->tgid, info->comm,
				(u32)(jiffies / HZ) - info->alloc_sec);
			pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		}
		if (track_more) {
			s = snprintf(pbuf, buf_size - *tsize,
				     "\n\t\t**NOT END**\n");
			pbuf += codec_mm_get_string_offset(buf_len, tsize, s);
		}
	}

	kvfree(snap);
	return pbuf;
}

int codec_mm_vdec_es_restore(void)
{
	int ret = 0;

	/* TEE loses the region registration across suspend: re-register
	 * the vdec es cma pool. The full pagemap is not rebuilt: the
	 * hibernation image restores the kernel page tables, and
	 * rebuilding would leak the pte tables dropped by pmd_clear()
	 * and remap TEE buffers still alive.
	 */
	if (!codec_mm_secure_vdec_max_addr() && vdec_es_cma_backend_en &&
	    vdec_es_cma_pool) {
		phys_addr_t es_base = cma_get_base(vdec_es_cma_pool);
		ulong es_size = cma_get_size(vdec_es_cma_pool);
		u64 startus = codec_mm_get_current_us();

		ret = tee_register_mem(TEE_MEM_TYPE_STREAM_INPUT,
				       es_base, es_size);
		es_cma_tee_restore_us = codec_mm_get_current_us() - startus;
		if (es_cma_tee_restore_us > es_cma_tee_restore_max_us)
			es_cma_tee_restore_max_us = es_cma_tee_restore_us;
		if (ret)
			pr_err("restore vdec es cma %pa size %lu failed\n",
			       &es_base, es_size);
	}

	return ret;
}

void codec_mm_vdec_es_exit(void)
{
	struct vdec_es_cma_track_node *node, *tmp;
	LIST_HEAD(leftover);
	u32 used;

	/* no TEE request reaches the ops once this returns, and the ones
	 * in flight are done: the ops live in this module
	 */
	optee_unregister_vdec_mem_ops(&codec_mm_vdec_mem_ops);
	/* pairs with the acquire in backend_supported() and prep_finish() */
	smp_store_release(&vdec_es_cma_backend_en, false);
	/* refuse new allocations, and stop frees from queueing another
	 * idle retry after the cancel
	 */
	WRITE_ONCE(vdec_es_cma_exiting, true);
	/* the preparation kthread or an idle retry may still be running */
	vdec_es_cma_prep_finish();
	cancel_work_sync(&vdec_es_cma_idle_work);
	spin_lock(&es_cma_track_lock);
	used = vdec_es_cma_buffer_used;
	list_splice_init(&es_cma_track_list, &leftover);
	es_cma_track_cnt = 0;
	spin_unlock(&es_cma_track_lock);
	list_for_each_entry_safe(node, tmp, &leftover, list) {
		list_del(&node->list);
		kfree(node);
	}
	if (used) {
		/* the TEE may still use them: returning the pool to buddy
		 * would hand out secure memory, and gen_pool_destroy()
		 * BUG()s on outstanding ranges. Leak the reservation.
		 */
		pr_warn("vdec es cma: %u buffers still alive at exit, pool kept reserved\n",
			used);
		return;
	}
	/* no buffer and no caller left: drop the reversed-mode reservation */
	vdec_es_cma_reversed_release();
}

#else
int codec_mm_vdec_es_cma_alloc(u32 size, u64 *paddr, bool clear_pagemap)
{
	(void)size;
	(void)paddr;
	(void)clear_pagemap;
	return -EINVAL;
}

int codec_mm_vdec_es_cma_try_alloc(u32 size, u64 *paddr)
{
	(void)size;
	(void)paddr;
	return -EINVAL;
}

int codec_mm_vdec_es_cma_free(u64 paddr, u32 size, bool restore_pagemap)
{
	(void)paddr;
	(void)size;
	(void)restore_pagemap;
	return -EINVAL;
}

bool codec_mm_vdec_es_cma_backend_supported(void)
{
	return false;
}
#endif
