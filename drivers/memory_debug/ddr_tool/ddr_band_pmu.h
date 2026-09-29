/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef __DDR_BAND_PMU_H__
#define __DDR_BAND_PMU_H__

#include <linux/perf_event.h>
#include <linux/list.h>

struct ddr_bandwidth;
struct ddr_grant;

#define DDR_BW_PMU_EVENT_TYPE_TOTAL	0
#define DDR_BW_PMU_EVENT_TYPE_CH	1
#define DDR_BW_PMU_EVENT_TYPE_DMC_TOTAL	2
#define DDR_BW_PMU_EVENT_TYPE_DMC_CH	3
#define DDR_BW_PMU_EVENT_TYPE_MAX	4

/*
 * 1: event_read converts the byte delta to bandwidth rate (KB/s)
 *    with the real elapsed time of each read
 * 0: event->count only accumulates raw bytes
 */
#define DDR_BW_PMU_READ_RATE		1

#if DDR_BW_PMU_READ_RATE
#define DDR_BW_PMU_EVENT_UNIT		"KB/s"
#else
#define DDR_BW_PMU_EVENT_UNIT		"bytes"
#endif

/*
 * config encoding:
 *   config[31:24] = DMC index
 *   config[23:16] = EVENT_TYPE  (0=total, 1=channel)
 *   config[15:0]  = CHANNEL     (for type=CH)
 */
#define DDR_BW_PMU_CONFIG(dmc, type, ch) \
	(((u32)(dmc) << 24) | ((u32)(type) << 16) | ((ch) & 0xffff))
#define DDR_BW_PMU_CONFIG_DMC(c)	(((c) >> 24) & 0xff)
#define DDR_BW_PMU_CONFIG_TYPE(c)	(((c) >> 16) & 0xff)
#define DDR_BW_PMU_CONFIG_CH(c)		((c) & 0xffff)

struct ddr_bw_pmu_event {
	struct hlist_node	node;
	struct perf_event	*event;
	int			dmc;
	int			event_type;
	int			channel;
};

struct ddr_bw_pmu {
	struct pmu		pmu;
	struct hlist_node	node;		/* for CPU hotplug */
	struct ddr_bandwidth	*db;
	int			cpuhp_state;
	int			cpu;
	struct hlist_head	events;
	raw_spinlock_t		lock;
	struct ddr_grant	*dg_perf;
	struct attribute	**event_attrs;
	struct attribute_group	events_group;
	struct attribute_group	format_group;
	struct device_attribute	cpumask_attr;
	struct attribute	*cpumask_attrs[2];
	struct attribute_group	cpumask_group;
	const struct attribute_group *attr_groups[4];

	int			num_channels;
	int			num_dmcs;
};

static inline struct ddr_bw_pmu *to_ddr_bw_pmu(struct pmu *pmu)
{
	return container_of(pmu, struct ddr_bw_pmu, pmu);
}

#if IS_ENABLED(CONFIG_AMLOGIC_DDR_BANDWIDTH_PMU)
int  ddr_bw_pmu_init(struct ddr_bandwidth *db);
void ddr_bw_pmu_release(struct ddr_bandwidth *db);
void ddr_bw_pmu_reset_events(struct ddr_bandwidth *db);
#else
static inline int  ddr_bw_pmu_init(struct ddr_bandwidth *db)
{
	return 0;
}

static inline void ddr_bw_pmu_release(struct ddr_bandwidth *db)
{
}

static inline void ddr_bw_pmu_reset_events(struct ddr_bandwidth *db)
{
}
#endif

#endif /* __DDR_BAND_PMU_H__ */
