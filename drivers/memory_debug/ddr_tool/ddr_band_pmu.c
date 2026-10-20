// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/cpumask.h>
#include <linux/cpuhotplug.h>
#include <linux/perf_event.h>
#include <linux/device.h>
#include <linux/math64.h>
#include <linux/sched/clock.h>
#include <linux/time.h>

#include "ddr_bandwidth.h"
#include "ddr_band_pmu.h"

static ssize_t ddr_bw_pmu_event_sysfs_show(struct device *dev,
					   struct device_attribute *attr,
					   char *page)
{
	struct perf_pmu_events_attr *pmu_attr;

	pmu_attr = container_of(attr, struct perf_pmu_events_attr, attr);
	return sysfs_emit(page, "event=0x%llx\n", pmu_attr->id);
}

static struct attribute *ddr_bw_pmu_alloc_event_attr(const char *name, u64 id)
{
	struct perf_pmu_events_attr *pattr;

	pattr = kzalloc(sizeof(*pattr), GFP_KERNEL);
	if (!pattr)
		return NULL;

	sysfs_attr_init(&pattr->attr.attr);
	pattr->attr.attr.name = kstrdup_const(name, GFP_KERNEL);
	if (!pattr->attr.attr.name) {
		kfree(pattr);
		return NULL;
	}
	pattr->attr.attr.mode = 0444;
	pattr->attr.show = ddr_bw_pmu_event_sysfs_show;
	pattr->id = id;

	return &pattr->attr.attr;
}

static ssize_t ddr_bw_pmu_event_unit_show(struct device *dev,
					  struct device_attribute *attr,
					  char *page)
{
	return sysfs_emit(page, DDR_BW_PMU_EVENT_UNIT "\n");
}

static struct attribute *ddr_bw_pmu_alloc_event_unit_attr(const char *name)
{
	struct perf_pmu_events_attr *pattr;

	pattr = kzalloc(sizeof(*pattr), GFP_KERNEL);
	if (!pattr)
		return NULL;

	sysfs_attr_init(&pattr->attr.attr);
	pattr->attr.attr.name = kasprintf(GFP_KERNEL, "%s.unit", name);
	if (!pattr->attr.attr.name) {
		kfree(pattr);
		return NULL;
	}
	pattr->attr.attr.mode = 0444;
	pattr->attr.show = ddr_bw_pmu_event_unit_show;

	return &pattr->attr.attr;
}

PMU_FORMAT_ATTR(event, "config:0-31");
PMU_FORMAT_ATTR(type,  "config:16-23");
PMU_FORMAT_ATTR(dmc,   "config:24-31");

static ssize_t cpumask_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	struct pmu *pmu = dev_get_drvdata(dev);
	struct ddr_bw_pmu *bw_pmu = to_ddr_bw_pmu(pmu);

	return cpumap_print_to_pagebuf(true, buf, cpumask_of(bw_pmu->cpu));
}

static struct attribute *ddr_bw_pmu_format_attrs[] = {
	&format_attr_event.attr,
	&format_attr_type.attr,
	&format_attr_dmc.attr,
	NULL,
};

static int ddr_bw_pmu_init_event_attrs(struct ddr_bw_pmu *pmu)
{
	int nchan = pmu->num_channels;
	int ndmcs = pmu->num_dmcs;
	int asymmetric = pmu->db->soc_feature & DMC_ASYMMETRY;
	int nattrs;
	struct attribute **attrs;
	int i, d, idx;

	if (asymmetric)
		nattrs = ((1 + nchan) + ndmcs * (1 + nchan)) * 2;
	else
		nattrs = (1 + nchan) * 2;

	attrs = kcalloc(nattrs + 1, sizeof(*attrs), GFP_KERNEL);
	if (!attrs)
		return -ENOMEM;

	idx = 0;

	attrs[idx] = ddr_bw_pmu_alloc_event_attr("total",
		DDR_BW_PMU_CONFIG(0, DDR_BW_PMU_EVENT_TYPE_TOTAL, 0));
	if (!attrs[idx])
		goto err;
	idx++;

	attrs[idx] = ddr_bw_pmu_alloc_event_unit_attr("total");
	if (!attrs[idx])
		goto err;
	idx++;

	for (i = 0; i < nchan; i++) {
		char name[16];

		snprintf(name, sizeof(name), "ch%d", i);
		attrs[idx] = ddr_bw_pmu_alloc_event_attr(name,
			DDR_BW_PMU_CONFIG(0, DDR_BW_PMU_EVENT_TYPE_CH, i));
		if (!attrs[idx])
			goto err;
		idx++;

		attrs[idx] = ddr_bw_pmu_alloc_event_unit_attr(name);
		if (!attrs[idx])
			goto err;
		idx++;
	}

	if (asymmetric) {
		for (d = 0; d < ndmcs; d++) {
			char name[32];

			snprintf(name, sizeof(name), "dmc%d_total", d);
			attrs[idx] = ddr_bw_pmu_alloc_event_attr(name,
				DDR_BW_PMU_CONFIG(d, DDR_BW_PMU_EVENT_TYPE_DMC_TOTAL, 0));
			if (!attrs[idx])
				goto err;
			idx++;

			attrs[idx] = ddr_bw_pmu_alloc_event_unit_attr(name);
			if (!attrs[idx])
				goto err;
			idx++;

			for (i = 0; i < nchan; i++) {
				snprintf(name, sizeof(name), "dmc%d_ch%d", d, i);
				attrs[idx] = ddr_bw_pmu_alloc_event_attr(name,
					DDR_BW_PMU_CONFIG(d, DDR_BW_PMU_EVENT_TYPE_DMC_CH, i));
				if (!attrs[idx])
					goto err;
				idx++;

				attrs[idx] = ddr_bw_pmu_alloc_event_unit_attr(name);
				if (!attrs[idx])
					goto err;
				idx++;
			}
		}
	}

	pmu->event_attrs = attrs;
	return 0;

err:
	while (idx > 0) {
		idx--;
		if (attrs[idx]) {
			struct device_attribute *da =
				container_of(attrs[idx],
					     struct device_attribute, attr);
			struct perf_pmu_events_attr *pa =
				container_of(da,
					     struct perf_pmu_events_attr, attr);

			kfree_const(pa->attr.attr.name);
			kfree(pa);
		}
	}
	kfree(attrs);
	return -ENOMEM;
}

static void ddr_bw_pmu_free_event_attrs(struct ddr_bw_pmu *pmu)
{
	struct attribute **attrs;
	int i;

	attrs = pmu->event_attrs;
	if (!attrs)
		return;

	for (i = 0; attrs[i]; i++) {
		struct device_attribute *da =
			container_of(attrs[i], struct device_attribute, attr);
		struct perf_pmu_events_attr *pa =
			container_of(da, struct perf_pmu_events_attr, attr);

		kfree_const(pa->attr.attr.name);
		kfree(pa);
	}
	kfree(attrs);
	pmu->event_attrs = NULL;
}

static int ddr_bw_pmu_event_init(struct perf_event *event)
{
	struct ddr_bw_pmu *pmu = to_ddr_bw_pmu(event->pmu);
	int dmc, type, ch;

	if (!event->pmu || event->attr.type != event->pmu->type)
		return -ENOENT;

	if (is_sampling_event(event) || event->attach_state & PERF_ATTACH_TASK)
		return -EOPNOTSUPP;

	if (has_branch_stack(event))
		return -EOPNOTSUPP;

	dmc  = DDR_BW_PMU_CONFIG_DMC(event->attr.config);
	type = DDR_BW_PMU_CONFIG_TYPE(event->attr.config);
	ch   = DDR_BW_PMU_CONFIG_CH(event->attr.config);

	if (dmc >= pmu->num_dmcs)
		return -EINVAL;

	if (type >= DDR_BW_PMU_EVENT_TYPE_MAX)
		return -EINVAL;

	if ((type == DDR_BW_PMU_EVENT_TYPE_CH ||
	     type == DDR_BW_PMU_EVENT_TYPE_DMC_CH) &&
	    ch >= pmu->num_channels)
		return -EINVAL;

	if (event->cpu < 0)
		event->cpu = pmu->cpu;
	else if (!cpu_online(event->cpu))
		event->cpu = pmu->cpu;

	return 0;
}

static u64 ddr_bw_pmu_perf_bytes(struct ddr_bw_pmu *pmu,
				 int dmc, int type, int ch)
{
	struct ddr_bandwidth *db = pmu->db;
	u64 val = 0;

	if (type == DDR_BW_PMU_EVENT_TYPE_TOTAL) {
		val = db->perf_bytes;
	} else if (type == DDR_BW_PMU_EVENT_TYPE_CH && ch < pmu->num_channels) {
		val = db->perf_bytes_ch[ch];
	} else if (type == DDR_BW_PMU_EVENT_TYPE_DMC_TOTAL && dmc < pmu->num_dmcs) {
		val = db->data_extern[dmc].perf_bytes;
	} else if (type == DDR_BW_PMU_EVENT_TYPE_DMC_CH &&
		   dmc < pmu->num_dmcs && ch < pmu->num_channels) {
		val = db->data_extern[dmc].perf_bytes_ch[ch];
	}

	return val;
}

static u64 ddr_bw_pmu_grant_bytes(struct ddr_bw_pmu *pmu,
				  int dmc, int type, int ch,
				  struct ddr_grant *dg,
				  struct ddr_grant *dg_perf)
{
	u64 val = 0;

	if (type == DDR_BW_PMU_EVENT_TYPE_TOTAL) {
		val = dg->all_grant;
	} else if (type == DDR_BW_PMU_EVENT_TYPE_CH && ch < pmu->num_channels) {
		val = dg->channel_grant[ch];
	} else if (type == DDR_BW_PMU_EVENT_TYPE_DMC_TOTAL && dmc < pmu->num_dmcs) {
		val = dg_perf[dmc].all_grant;
	} else if (type == DDR_BW_PMU_EVENT_TYPE_DMC_CH &&
		   dmc < pmu->num_dmcs && ch < pmu->num_channels) {
		val = dg_perf[dmc].channel_grant[ch];
	}

	return val;
}

static void ddr_bw_pmu_event_read(struct perf_event *event)
{
	struct ddr_bw_pmu *pmu = to_ddr_bw_pmu(event->pmu);
	struct ddr_bandwidth *db = pmu->db;
	struct ddr_grant dg = {0};
	int dmc  = DDR_BW_PMU_CONFIG_DMC(event->attr.config);
	int type = DDR_BW_PMU_CONFIG_TYPE(event->attr.config);
	int ch   = DDR_BW_PMU_CONFIG_CH(event->attr.config);
	u64 val = 0, prev, grant = 0, pb1, pb2;
	int got;
#if DDR_BW_PMU_READ_RATE
	u64 now, delta, rate;
#endif
	unsigned long flags;

	raw_spin_lock_irqsave(&db->pmu_lock, flags);
	pb1 = ddr_bw_pmu_perf_bytes(pmu, dmc, type, ch);
	raw_spin_unlock_irqrestore(&db->pmu_lock, flags);

	/* skip if IRQ is handling */
	got = raw_spin_trylock_irqsave(&db->grant_lock, flags);
	if (got && db->ops && db->ops->read_grant) {
		db->ops->read_grant(db, &dg, pmu->dg_perf);
		grant = ddr_bw_pmu_grant_bytes(pmu, dmc, type, ch, &dg, pmu->dg_perf);
	}
	if (got)
		raw_spin_unlock_irqrestore(&db->grant_lock, flags);

	raw_spin_lock_irqsave(&db->pmu_lock, flags);
	pb2 = ddr_bw_pmu_perf_bytes(pmu, dmc, type, ch);
	/* skip grant if perf data update by irq */
	val = (pb1 == pb2) ? pb2 + grant : pb2;

	/* snapshot accumulated bytes, count only the delta of each read */
	prev = local64_xchg(&event->hw.prev_count, val);

#if DDR_BW_PMU_READ_RATE
	now = sched_clock();
	if (val <= prev) {
		local64_set(&event->hw.period_left, now);
	} else {
		delta = now - local64_read(&event->hw.period_left);
		rate = val - prev;

		local64_set(&event->hw.period_left, now);
		if (delta) {
			rate = mul_u64_u64_div_u64(rate, NSEC_PER_SEC, delta * 1024);
			local64_add(rate, &event->count);
		}
	}
#else
	if (val > prev)
		local64_add(val - prev, &event->count);
#endif
	raw_spin_unlock_irqrestore(&db->pmu_lock, flags);
}

static void ddr_bw_pmu_event_start(struct perf_event *event, int flags)
{
	struct ddr_bw_pmu *pmu = to_ddr_bw_pmu(event->pmu);
	struct ddr_bandwidth *db = pmu->db;
	struct ddr_grant dg = {0};
	int dmc  = DDR_BW_PMU_CONFIG_DMC(event->attr.config);
	int type = DDR_BW_PMU_CONFIG_TYPE(event->attr.config);
	int ch   = DDR_BW_PMU_CONFIG_CH(event->attr.config);
	u64 val = 0, grant = 0, pb1, pb2;
	int got;
	unsigned long pmu_flags;

	raw_spin_lock_irqsave(&db->pmu_lock, pmu_flags);
	pb1 = ddr_bw_pmu_perf_bytes(pmu, dmc, type, ch);
	raw_spin_unlock_irqrestore(&db->pmu_lock, pmu_flags);

	got = raw_spin_trylock_irqsave(&db->grant_lock, pmu_flags);
	if (got && db->ops && db->ops->read_grant) {
		db->ops->read_grant(db, &dg, pmu->dg_perf);
		grant = ddr_bw_pmu_grant_bytes(pmu, dmc, type, ch, &dg, pmu->dg_perf);
	}
	if (got)
		raw_spin_unlock_irqrestore(&db->grant_lock, pmu_flags);

	raw_spin_lock_irqsave(&db->pmu_lock, pmu_flags);
	pb2 = ddr_bw_pmu_perf_bytes(pmu, dmc, type, ch);
	val = (pb1 == pb2) ? pb2 + grant : pb2;
	local64_set(&event->hw.prev_count, val);
#if DDR_BW_PMU_READ_RATE
	local64_set(&event->hw.period_left, sched_clock());
#endif
	event->hw.state = 0;
	raw_spin_unlock_irqrestore(&db->pmu_lock, pmu_flags);
}

static void ddr_bw_pmu_event_stop(struct perf_event *event, int flags)
{
	struct ddr_bw_pmu *pmu = to_ddr_bw_pmu(event->pmu);
	struct ddr_bandwidth *db = pmu->db;
	unsigned long pmu_flags;

	if (flags & PERF_EF_UPDATE)
		ddr_bw_pmu_event_read(event);

	raw_spin_lock_irqsave(&db->pmu_lock, pmu_flags);
	event->hw.state |= PERF_HES_STOPPED;
	raw_spin_unlock_irqrestore(&db->pmu_lock, pmu_flags);
}

static int ddr_bw_pmu_event_add(struct perf_event *event, int flags)
{
	struct ddr_bw_pmu *pmu = to_ddr_bw_pmu(event->pmu);
	struct ddr_bw_pmu_event *pmu_event;

	pmu_event = kzalloc(sizeof(*pmu_event), GFP_KERNEL);
	if (!pmu_event)
		return -ENOMEM;

	pmu_event->event      = event;
	pmu_event->dmc        = DDR_BW_PMU_CONFIG_DMC(event->attr.config);
	pmu_event->event_type = DDR_BW_PMU_CONFIG_TYPE(event->attr.config);
	pmu_event->channel    = DDR_BW_PMU_CONFIG_CH(event->attr.config);

	raw_spin_lock(&pmu->lock);
	hlist_add_head(&pmu_event->node, &pmu->events);
	raw_spin_unlock(&pmu->lock);

	ddr_bw_pmu_event_start(event, flags);

	return 0;
}

static void ddr_bw_pmu_event_del(struct perf_event *event, int flags)
{
	struct ddr_bw_pmu *pmu = to_ddr_bw_pmu(event->pmu);
	struct ddr_bw_pmu_event *pmu_event;
	struct hlist_node *tmp;

	ddr_bw_pmu_event_stop(event, PERF_EF_UPDATE);

	raw_spin_lock(&pmu->lock);
	hlist_for_each_entry_safe(pmu_event, tmp, &pmu->events, node) {
		if (pmu_event->event == event) {
			hlist_del(&pmu_event->node);
			kfree(pmu_event);
			break;
		}
	}
	raw_spin_unlock(&pmu->lock);
}

void ddr_bw_pmu_reset_events(struct ddr_bandwidth *db)
{
	struct ddr_bw_pmu *pmu = db->pmu;
	struct ddr_bw_pmu_event *pmu_event;
	unsigned long pmu_flags;

	if (!pmu)
		return;

	raw_spin_lock_irqsave(&pmu->lock, pmu_flags);
	raw_spin_lock(&db->pmu_lock);
	hlist_for_each_entry(pmu_event, &pmu->events, node) {
		local64_set(&pmu_event->event->hw.prev_count, 0);
#if DDR_BW_PMU_READ_RATE
		local64_set(&pmu_event->event->hw.period_left, sched_clock());
#endif
	}
	raw_spin_unlock(&db->pmu_lock);
	raw_spin_unlock_irqrestore(&pmu->lock, pmu_flags);
}

static int ddr_bw_pmu_cpu_offline(unsigned int cpu, struct hlist_node *node)
{
	struct ddr_bw_pmu *pmu = hlist_entry_safe(node, struct ddr_bw_pmu, node);
	int target;

	if (!pmu || cpu != pmu->cpu)
		return 0;

	target = cpumask_any_but(cpu_online_mask, cpu);
	if (target >= nr_cpu_ids)
		return 0;

	perf_pmu_migrate_context(&pmu->pmu, cpu, target);
	pmu->cpu = target;
	return 0;
}

int ddr_bw_pmu_init(struct ddr_bandwidth *db)
{
	struct ddr_bw_pmu *pmu;
	int ret;

	pmu = kzalloc(sizeof(*pmu), GFP_KERNEL);
	if (!pmu)
		return -ENOMEM;

	pmu->db = db;
	pmu->cpu = raw_smp_processor_id();
	pmu->num_channels = db->channels;
	pmu->num_dmcs = db->dmc_number;

	pmu->dg_perf = kcalloc(MAX_DMC_NUM, sizeof(struct ddr_grant), GFP_KERNEL);
	if (!pmu->dg_perf) {
		ret = -ENOMEM;
		goto err_free_pmu;
	}

	raw_spin_lock_init(&pmu->lock);
	INIT_HLIST_HEAD(&pmu->events);

	ret = ddr_bw_pmu_init_event_attrs(pmu);
	if (ret)
		goto err_free_pmu;

	pmu->format_group.name = "format";
	pmu->format_group.attrs = ddr_bw_pmu_format_attrs;

	pmu->events_group.name = "events";
	pmu->events_group.attrs = pmu->event_attrs;

	sysfs_attr_init(&pmu->cpumask_attr.attr);
	pmu->cpumask_attr.attr.name = "cpumask";
	pmu->cpumask_attr.attr.mode = 0444;
	pmu->cpumask_attr.show = cpumask_show;
	pmu->cpumask_group.attrs = pmu->cpumask_attrs;
	pmu->cpumask_attrs[0] = &pmu->cpumask_attr.attr;
	pmu->cpumask_attrs[1] = NULL;

	pmu->attr_groups[0] = &pmu->format_group;
	pmu->attr_groups[1] = &pmu->events_group;
	pmu->attr_groups[2] = &pmu->cpumask_group;
	pmu->attr_groups[3] = NULL;

	pmu->pmu = (struct pmu){
		.task_ctx_nr = perf_invalid_context,
		.attr_groups = pmu->attr_groups,
		.event_init  = ddr_bw_pmu_event_init,
		.add         = ddr_bw_pmu_event_add,
		.del         = ddr_bw_pmu_event_del,
		.start       = ddr_bw_pmu_event_start,
		.stop        = ddr_bw_pmu_event_stop,
		.read        = ddr_bw_pmu_event_read,
	};

	ret = perf_pmu_register(&pmu->pmu, "ddr_bw", -1);
	if (ret)
		goto err_free_attrs;

	ret = cpuhp_setup_state_multi(CPUHP_AP_ONLINE_DYN, "ddr_bw_pmu",
						NULL, ddr_bw_pmu_cpu_offline);
	if (ret < 0)
		goto err_unregister_pmu;

	pmu->cpuhp_state = ret;

	ret = cpuhp_state_add_instance_nocalls(pmu->cpuhp_state, &pmu->node);
	if (ret)
		goto err_remove_multi_state;

	db->pmu = pmu;

	pr_info("ddr_bw PMU registered, %d dmcs, %d channels\n",
		pmu->num_dmcs, pmu->num_channels);

	return 0;

err_remove_multi_state:
	cpuhp_remove_multi_state(pmu->cpuhp_state);
err_unregister_pmu:
	perf_pmu_unregister(&pmu->pmu);
err_free_attrs:
	ddr_bw_pmu_free_event_attrs(pmu);
err_free_pmu:
	kfree(pmu->dg_perf);
	kfree(pmu);
	return ret;
}

void ddr_bw_pmu_release(struct ddr_bandwidth *db)
{
	struct ddr_bw_pmu *pmu = db->pmu;
	struct ddr_bw_pmu_event *pmu_event;
	struct hlist_node *tmp;

	if (!pmu)
		return;

	cpuhp_state_remove_instance_nocalls(pmu->cpuhp_state, &pmu->node);
	cpuhp_remove_multi_state(pmu->cpuhp_state);
	perf_pmu_unregister(&pmu->pmu);

	hlist_for_each_entry_safe(pmu_event, tmp, &pmu->events, node) {
		hlist_del(&pmu_event->node);
		kfree(pmu_event);
	}

	kfree(pmu->dg_perf);
	ddr_bw_pmu_free_event_attrs(pmu);
	kfree(pmu);
	db->pmu = NULL;
}

