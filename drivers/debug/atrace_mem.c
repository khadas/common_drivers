// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/kprobes.h>
#include <linux/sched/clock.h>
#include <linux/mm.h>
#include <linux/pgtable.h>
#include <linux/seq_file.h>
#include <linux/cma.h>
#include <cma.h>
#include <trace/events/kmem.h>

#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/hugetlb.h>
#include <linux/mman.h>
#include <linux/mmzone.h>
#include <linux/proc_fs.h>
#include <linux/percpu.h>
#include <linux/seq_file.h>
#include <linux/swap.h>
#include <linux/vmstat.h>
#include <linux/atomic.h>
#include <linux/vmalloc.h>
#include <linux/sysrq.h>

#include <trace/hooks/mm.h>
#define KERNEL_ATRACE_TAG KERNEL_ATRACE_TAG_MEMORY
#include <trace/events/meson_atrace.h>

static unsigned long long_fault_thresh = 100000000; //100ms
module_param(long_fault_thresh, ulong, 0644);

static unsigned long long_fault_dump;
module_param(long_fault_dump, ulong, 0644);

static unsigned long long_alloc_thresh_ms = 200;
module_param(long_alloc_thresh_ms, ulong, 0644);

#ifdef CONFIG_AMLOGIC_CMA
static unsigned long long_cma_alloc_thresh = 1000000000; //1000ms
module_param(long_cma_alloc_thresh, ulong, 0644);

static unsigned long long_cma_alloc_dump;
module_param(long_cma_alloc_dump, ulong, 0644);
#endif

static int pte_fault_full_name;
module_param(pte_fault_full_name, int, 0644);

void (*aml_si_swapinfo)(struct sysinfo *val);

#define FILENAME_LEN 256

#ifdef CONFIG_KPROBES
static struct kprobe kp_si_swapinfo = {
	.symbol_name = "si_swapinfo",
};
#else
extern int (*aml_cma_alloc_begin)(void *data, struct cma *cma, unsigned long count);
extern int (*aml_cma_alloc_end)(void *data, struct cma *cma, unsigned long count);
extern int (*aml_handle_mm_fault_begin)(void *data, struct vm_area_struct *vma, unsigned long address);
extern int (*aml_handle_mm_fault_end)(void *data, struct vm_area_struct *vma, unsigned long address);
#endif

static const char *parse_name(struct vm_area_struct *vma, char *buf)
{
	struct file *file = vma->vm_file;

	if (!file)
		return "";

	if (pte_fault_full_name) {
		char *p = d_path(&file->f_path, buf, FILENAME_LEN);

		if (!IS_ERR(p)) {
			mangle_path(buf, p, "\n");
			return buf;
		}
	} else {
		const char *p = file->f_path.dentry->d_iname;
		size_t i;

		for (i = 0; i < sizeof(file->f_path.dentry->d_iname); i++) {
			if (p[i] < 33 || p[i] > 126)
				break;
			buf[i] = p[i];
		}
		buf[i] = '\0';
		return buf;
	}

	return "";
}

#ifdef CONFIG_KPROBES
static int handle_mm_fault_begin(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	unsigned long long *start_time = (unsigned long long *)ri->data;
	char buf[512];
	char filename[FILENAME_LEN];

#ifdef CONFIG_ARM64
	struct vm_area_struct *vma = (struct vm_area_struct *)regs->regs[0];
	unsigned long address = (unsigned long)regs->regs[1];
#endif
#ifdef CONFIG_ARM
	struct vm_area_struct *vma = (struct vm_area_struct *)regs->ARM_r0;
	unsigned long address = (unsigned long)regs->ARM_r1;
#endif
#else
static int handle_mm_fault_begin(void *data, struct vm_area_struct *vma, unsigned long address)
{
	unsigned long long *start_time = (unsigned long long *)data;
	char buf[512];
	char filename[FILENAME_LEN];
#endif
	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return 0;
	*start_time = sched_clock();

	if (vma_is_anonymous(vma)) {
		sprintf(buf, "pte_fault_anon:%lx", address);
		ATRACE_BEGIN_TASK(buf);
	} else  {
		snprintf(buf, sizeof(buf), "pte_fault_file:%s:%lx",
			parse_name(vma, filename), address);
		ATRACE_BEGIN_TASK(buf);
	}
	return 0;
}

#ifdef CONFIG_KPROBES
static int handle_mm_fault_end(struct kretprobe_instance *ri, struct pt_regs *regs)
#else
static int handle_mm_fault_end(void *data, struct vm_area_struct *vma, unsigned long address)
#endif
{
	unsigned long long delta;
	char buf[256];
#ifdef CONFIG_KPROBES
	delta = sched_clock() - *(unsigned long long *)ri->data;
#else
	delta = sched_clock() - *(unsigned long long *)data;
#endif
	if (delta > long_fault_thresh) {
		pr_err("%s/%d long_fault:%lluns\n", current->comm, current->pid, delta);

		if (long_fault_dump)
			dump_stack();
	}

	sprintf(buf, "handle_mm_fault:%llu", delta);
	ATRACE_END_NAME_TASK(buf);
	return 0;
}

#ifdef CONFIG_KPROBES
static struct kretprobe krp_handle_mm_fault = {
	.kp.symbol_name		= "handle_mm_fault",
	.entry_handler		= handle_mm_fault_begin,
	.handler		= handle_mm_fault_end,
	.data_size		= sizeof(unsigned long long),
	.maxactive		= 100,
};
#endif

static void aml_android_vh_alloc_pages_entry(void *data, gfp_t *gfp, unsigned int order,
		int preferred_nid, nodemask_t *nodemask)
{
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return;

	sprintf(buf, "alloc_pages:order:%u,gfp:%x", order, *gfp);
	ATRACE_BEGIN_TASK(buf);
}

static void aml_mm_page_alloc(void *data, struct page *page, unsigned int order,
		gfp_t gfp_flags, int migratetype)
{
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return;

	sprintf(buf, "alloc_pages_end:order:%u,flags:%x,mtype:%d", order, gfp_flags, migratetype);
	ATRACE_END_NAME_TASK(buf);
}

#ifdef CONFIG_AMLOGIC_CMA
#ifdef CONFIG_KPROBES
struct cma_alloc_data {
	unsigned long long start_time;
	unsigned long count;
};

static int cma_alloc_begin(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct cma_alloc_data *data = (struct cma_alloc_data *)ri->data;
	char buf[256];
#ifdef CONFIG_ARM64
	struct cma *cma = (struct cma *)regs->regs[0];
	unsigned long count = (unsigned long)regs->regs[1];
#endif
#ifdef CONFIG_ARM
	struct cma *cma = (struct cma *)regs->ARM_r0;
	unsigned long count = (unsigned long)regs->ARM_r1;
#endif

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return 0;

	data->start_time = sched_clock();
	data->count = count;

	sprintf(buf, "cma_alloc:%s,count:%lu", cma->name, count);
	ATRACE_BEGIN_TASK(buf);

	return 0;
}

static int cma_alloc_end(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct cma_alloc_data *data = (struct cma_alloc_data *)ri->data;
	unsigned long long delta;
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return 0;

	delta = sched_clock() - data->start_time;

	if (delta > long_cma_alloc_thresh) {
		pr_err("%s/%d long_cma_alloc:%lluns\n", current->comm, current->pid, delta);

		if (long_cma_alloc_dump)
			dump_stack();
	}

	sprintf(buf, "cma_alloc_time:%llu,count:%lu", delta, data->count);
	ATRACE_END_NAME_TASK(buf);

	return 0;
}

static struct kretprobe krp_cma_alloc = {
	.kp.symbol_name		= "cma_alloc",
	.entry_handler		= cma_alloc_begin,
	.handler		= cma_alloc_end,
	.data_size		= sizeof(struct cma_alloc_data),
	.maxactive		= 100,
};

#else //disable kprobes
static int cma_alloc_begin(void *data, struct cma *cma, unsigned long count)
{
	unsigned long long *start_time = (unsigned long long *)data;
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return 0;

	*start_time = sched_clock();

	sprintf(buf, "cma_alloc:%s,count:%lu", cma->name, count);
	ATRACE_BEGIN_TASK(buf);

	return 0;
}

static int cma_alloc_end(void *data, struct cma *cma, unsigned long count)
{
	unsigned long long delta;
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return 0;

	delta = sched_clock() - *(unsigned long long *)data;

	if (delta > long_cma_alloc_thresh) {
		pr_err("%s/%d long_cma_alloc:%lluns\n", current->comm, current->pid, delta);

		if (long_cma_alloc_dump)
			dump_stack();
	}

	sprintf(buf, "cma_alloc_time:%llu,count:%lu", delta, count);
	ATRACE_END_NAME_TASK(buf);

	return 0;
}
#endif
#else
/* called in aml_cma.ko */
void cma_alloc_trace_start(char *name, unsigned long count)
{
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return;

	sprintf(buf, "cma_alloc:%s,count:%lu", name, count);
	ATRACE_BEGIN_TASK(buf);
}
EXPORT_SYMBOL(cma_alloc_trace_start);

void cma_alloc_trace_end(char *name, unsigned long count, struct page *page)
{
	char buf[256];

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return;

	sprintf(buf, "cma_alloc:%s,count:%lu,pfn:%lx",
		name, count, page ? page_to_pfn(page) : -1UL);
	ATRACE_END_NAME_TASK(buf);
}
EXPORT_SYMBOL(cma_alloc_trace_end);
#endif

static struct delayed_work trace_meminfo_work;
static int trace_meminfo_period = 8;
module_param(trace_meminfo_period, int, 0644);

static void trace_meminfo(struct work_struct *work)
{
	struct sysinfo i;
	long cached;
	long available;
	unsigned long pages[NR_LRU_LISTS];
	unsigned long sreclaimable, sunreclaim;
	int lru;

	if (!get_atrace_tag_enabled(KERNEL_ATRACE_TAG))
		return;

	si_meminfo(&i);
	if (aml_si_swapinfo)
		aml_si_swapinfo(&i);

	cached = global_node_page_state(NR_FILE_PAGES) - total_swapcache_pages() - i.bufferram;
	if (cached < 0)
		cached = 0;

	for (lru = LRU_BASE; lru < NR_LRU_LISTS; lru++)
		pages[lru] = global_node_page_state(NR_LRU_BASE + lru);

	available = si_mem_available();
	sreclaimable = global_node_page_state_pages(NR_SLAB_RECLAIMABLE_B);
	sunreclaim = global_node_page_state_pages(NR_SLAB_UNRECLAIMABLE_B);

	ATRACE_COUNTER("MemFree:	", i.freeram * 4);
	ATRACE_COUNTER("CmaFree:	", global_zone_page_state(NR_FREE_CMA_PAGES) * 4);
	ATRACE_COUNTER("RealFree:       ",
			(i.freeram - global_zone_page_state(NR_FREE_CMA_PAGES)) * 4);
	ATRACE_COUNTER("Buffers:	", i.bufferram * 4);
	ATRACE_COUNTER("Cached:	 ", cached * 4);
	ATRACE_COUNTER("Anon:	   ", pages[LRU_ACTIVE_ANON] + pages[LRU_INACTIVE_ANON]);
	ATRACE_COUNTER("Active(anon):   ", pages[LRU_ACTIVE_ANON] * 4);
	ATRACE_COUNTER("Inactive(anon): ", pages[LRU_INACTIVE_ANON] * 4);
	ATRACE_COUNTER("File:	   ", pages[LRU_ACTIVE_FILE] + pages[LRU_INACTIVE_FILE]);
	ATRACE_COUNTER("Active(file):   ", pages[LRU_ACTIVE_FILE] * 4);
	ATRACE_COUNTER("Inactive(file): ", pages[LRU_INACTIVE_FILE] * 4);
	ATRACE_COUNTER("Unevictable:    ", pages[LRU_UNEVICTABLE] * 4);
	ATRACE_COUNTER("Mlocked:	", global_zone_page_state(NR_MLOCK) * 4);

#ifdef CONFIG_HIGHMEM
	ATRACE_COUNTER("HighTotal:      ", i.totalhigh * 4);
	ATRACE_COUNTER("HighFree:       ", i.freehigh * 4);
	ATRACE_COUNTER("LowTotal:       ", (i.totalram - i.totalhigh) * 4);
	ATRACE_COUNTER("LowFree:	", (i.freeram - i.freehigh) * 4);
#endif

	ATRACE_COUNTER("SwapTotal:      ", i.totalswap * 4);
	ATRACE_COUNTER("SwapFree:       ", i.freeswap * 4);
	ATRACE_COUNTER("Dirty:	  ", global_node_page_state(NR_FILE_DIRTY) * 4);
	ATRACE_COUNTER("Writeback:      ", global_node_page_state(NR_WRITEBACK) * 4);
	ATRACE_COUNTER("AnonPages:      ", global_node_page_state(NR_ANON_MAPPED) * 4);
	ATRACE_COUNTER("Mapped:	 ", global_node_page_state(NR_FILE_MAPPED) * 4);
	ATRACE_COUNTER("Shmem:	  ", i.sharedram * 4);
	ATRACE_COUNTER("KReclaimable:   ",
			(sreclaimable + global_node_page_state(NR_KERNEL_MISC_RECLAIMABLE)) * 4);
	ATRACE_COUNTER("Slab:	   ", (sreclaimable + sunreclaim) * 4);
	ATRACE_COUNTER("SReclaimable:   ", sreclaimable * 4);
	ATRACE_COUNTER("SUnreclaim:     ", sunreclaim * 4);
	ATRACE_COUNTER("KernelStack:    ", global_node_page_state(NR_KERNEL_STACK_KB) * 4);
#ifdef CONFIG_SHADOW_CALL_STACK
	ATRACE_COUNTER("ShadowCallStack:", global_node_page_state(NR_KERNEL_SCS_KB) * 4);
#endif
	ATRACE_COUNTER("PageTables:     ", global_node_page_state(NR_PAGETABLE) * 4);

	schedule_delayed_work(&trace_meminfo_work, msecs_to_jiffies(trace_meminfo_period));
}

int atrace_mem_init(void)
{
	int ret;
	static int initialized;

	if (initialized) {
		schedule_delayed_work(&trace_meminfo_work, msecs_to_jiffies(trace_meminfo_period));
		return 0;
	}

	initialized = 1;
#ifdef CONFIG_KPROBES
	ret = register_kretprobe(&krp_handle_mm_fault);
	if (ret < 0)
		pr_err("register_kretprobe:krp_handle_mm_fault failed, %d\n", ret);

	ret = register_kprobe(&kp_si_swapinfo);
	if (ret < 0) {
		pr_err("register_kprobe:kp_si_swapinfo failed, %d\n", ret);
		aml_si_swapinfo = NULL;
	} else {
		aml_si_swapinfo = (void (*)(struct sysinfo *val))kp_si_swapinfo.addr;
	}
#else
	aml_si_swapinfo = (void (*)(struct sysinfo *val))kallsyms_lookup_name("si_swapinfo");
	aml_handle_mm_fault_begin = handle_mm_fault_begin;
	aml_handle_mm_fault_end = handle_mm_fault_end;
#endif
	ret = register_trace_mm_page_alloc(aml_mm_page_alloc, NULL);
	if (ret < 0)
		pr_err("register_trace_mm_page_alloc failed, %d\n", ret);

	ret = register_trace_android_vh_alloc_pages_entry(aml_android_vh_alloc_pages_entry, NULL);
	if (ret < 0)
		pr_err("register_trace_android_vh_alloc_pages_entry failed, %d\n", ret);

#ifdef CONFIG_AMLOGIC_CMA
#ifdef CONFIG_KPROBES
	ret = register_kretprobe(&krp_cma_alloc);
	if (ret < 0)
		pr_err("register_kretprobe:krp_cma_alloc failed, %d\n", ret);
#else
	aml_cma_alloc_begin = cma_alloc_begin;
	aml_cma_alloc_end = cma_alloc_end;
#endif
#endif

	INIT_DELAYED_WORK(&trace_meminfo_work, trace_meminfo);
	schedule_delayed_work(&trace_meminfo_work, msecs_to_jiffies(trace_meminfo_period));

	return 0;
}
