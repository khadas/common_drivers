/*
 * Copyright (C) 2017 Amlogic, Inc. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * Description:
 */


#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/debugfs.h>
#include <linux/moduleparam.h>
#include <linux/sched/clock.h>
#include <linux/proc_fs.h>
#include <trace/events/meson_atrace.h>
#include "vdec_profile.h"
#include "vdec.h"

#define PROFILE_REC_SIZE 40

#define VDEC_PROFILE_DIR "vdec_profile"
#define EVENT_NODE       "event"
#define TIME_STAT_NODE   "time_stat"

static DEFINE_MUTEX(vdec_profile_mutex);
static DEFINE_SPINLOCK(vdec_profile_spinlock);

static int rec_wp;
static bool rec_wrapped;
extern uint dec_time_stat_flag;
extern uint dec_time_stat_reset;
extern u32 fps60_high_bandwidth_ms;
extern u32 fps30_high_bandwidth_ms;

struct vdec_profile_debug_s {
	struct dentry *debugfs_dir;
	struct proc_dir_entry *procfs_dir;
};

static struct vdec_profile_debug_s vdec_profile_debug;

struct vdec_profile_time_stat_s {
	int time_6ms_less_cnt;
	int time_6_9ms_cnt;
	int time_9_12ms_cnt;
	int time_12_15ms_cnt;
	int time_15_18ms_cnt;
	int time_18_21ms_cnt;
	int time_21ms_up_cnt;
	u64 time_max_us;
	u64 time_total_us;
};

struct vdec_profile_statistics_s {
	bool status;
	u64 run_lasttimestamp;
	int run_cnt;
	u64 cb_lasttimestamp;
	int cb_cnt;
	u64 again_lasttimestamp;
	int again_cnt;
	int decoded_frame_cnt;
	u64 decode_first_us;
	u64 hw_lasttimestamp;
	int hw_cnt;
	u64 multi_us_sum;
	int multi_slice_cnt;
	u64 hidden_frame_us_sum;
	int unhidden_frame;
	u64 hw_time[16];
	u64 run2cb_time[16];
	int run2cb_print_flag;
	int hw_print_flag;
	u64 freeze_time_sum;
	int freeze_time_cnt;
	u64 freeze_hw_time_sum;
	int freeze_hw_time_cnt;
	struct vdec_profile_time_stat_s run2cb_time_stat;
	struct vdec_profile_time_stat_s decode_time_stat;
	struct vdec_profile_time_stat_s again_time_stat;
	struct vdec_profile_time_stat_s hw_time_stat;
	bool start_flag;
};

static struct vdec_profile_statistics_s statistics_s[MAX_INSTANCE_MUN];
static struct vdec_profile_statistics_s statistics_back_s[MAX_INSTANCE_MUN];

struct vdec_profile_rec_s {
	struct vdec_s *vdec;
	u64 timestamp;
	int event;
	int para1;
	int para2;
	int back_core_flag;
};

static struct vdec_profile_rec_s recs[PROFILE_REC_SIZE];
static const char *event_name[VDEC_PROFILE_MAX_EVENT] = {
	"run",
	"cb",
	"save_input",
	"check run ready",
	"run ready",
	"disconnect",
	"dec_work",
	"info",
	"decoded frame",
	"wait back core",
	"again",
	"decoder start",
	"decoder end"
};

static u64 get_us_time_system(void)
{
	return div64_u64(local_clock(), 1000);
}

static void vdec_profile_update_alloc_time(
	struct vdec_profile_time_stat_s *time_stat, u64 startus, u64 endus)
{
	u64 spend_time_us = endus - startus;

	if (spend_time_us > 0 && spend_time_us < 100000000) {
		if (spend_time_us < 6000)
			time_stat->time_6ms_less_cnt++;
		else if (spend_time_us < 9000)
			time_stat->time_6_9ms_cnt++;
		else if (spend_time_us < 12000)
			time_stat->time_9_12ms_cnt++;
		else if (spend_time_us < 15000)
			time_stat->time_12_15ms_cnt++;
		else if (spend_time_us < 18000)
			time_stat->time_15_18ms_cnt++;
		else if (spend_time_us < 21000)
			time_stat->time_18_21ms_cnt++;
		else
			time_stat->time_21ms_up_cnt++;
	}

	if (spend_time_us > time_stat->time_max_us)
		time_stat->time_max_us = spend_time_us;

	time_stat->time_total_us += spend_time_us;
}

static void vdec_profile_time_summary(struct vdec_s *vdec, int event, struct vdec_profile_statistics_s *statistics_s, int back_core_flag, u64 time)
{
	struct vdec_profile_statistics_s *time_stat = statistics_s;
	int i = 0,j = 0, frame_cnt = 0;
	u64 time_sum = 0, time_avg = 0, freeze_avg = 0;
	u64 *time_summary = NULL;
	u64 *freeze_time_sum = NULL;
	int *freeze_time_cnt = NULL;
	int *print_flag = NULL;


	if (!back_core_flag) {
		frame_cnt = (event == VDEC_PROFILE_DECODER_PIC_END) ? time_stat->hw_cnt : time_stat->cb_cnt;
		i = frame_cnt % rate_time_avg_cnt;
		if (event == VDEC_PROFILE_DECODER_PIC_END)
			time_stat->hw_time[i] = time;
		else
			time_stat->run2cb_time[i] = time;
		time_summary = (event == VDEC_PROFILE_DECODER_PIC_END) ? time_stat->hw_time : time_stat->run2cb_time;
		freeze_time_sum = (event == VDEC_PROFILE_DECODER_PIC_END) ? &time_stat->freeze_hw_time_sum : &time_stat->freeze_time_sum;
		freeze_time_cnt = (event == VDEC_PROFILE_DECODER_PIC_END) ? &time_stat->freeze_hw_time_cnt : &time_stat->freeze_time_cnt;
		print_flag = (event == VDEC_PROFILE_DECODER_PIC_END) ? &time_stat->hw_print_flag : &time_stat->run2cb_print_flag;
	} else {
		frame_cnt = (event == VDEC_PROFILE_DECODER_PIC_END) ? time_stat->hw_cnt : time_stat->cb_cnt;
		i = frame_cnt % rate_time_avg_cnt;
		if (event == VDEC_PROFILE_DECODER_PIC_END)
			time_stat->hw_time[i] = time;
		else
			time_stat->run2cb_time[i] = time;
		time_summary = (event == VDEC_PROFILE_DECODER_PIC_END) ? time_stat->hw_time : time_stat->run2cb_time;
		freeze_time_sum = (event == VDEC_PROFILE_DECODER_PIC_END) ? &time_stat->freeze_hw_time_sum : &time_stat->freeze_time_sum;
		freeze_time_cnt = (event == VDEC_PROFILE_DECODER_PIC_END) ? &time_stat->freeze_hw_time_cnt : &time_stat->freeze_time_cnt;
		print_flag = (event == VDEC_PROFILE_DECODER_PIC_END) ? &time_stat->hw_print_flag : &time_stat->run2cb_print_flag;
	}

	if (event == VDEC_PROFILE_DECODER_PIC_END || event == VDEC_PROFILE_EVENT_CB) {

		if (frame_cnt >= rate_time_avg_cnt) {
			for (j = 0; j < rate_time_avg_cnt; j++)
				time_sum += time_summary[j];
			time_avg = div_u64(time_sum, rate_time_avg_cnt);

			if (event == VDEC_PROFILE_EVENT_CB) {
				if (!back_core_flag)
					vdec->front_run2cb_time = time_avg;
				else
					vdec->back_run2cb_time = time_avg;
			}

			if ((vdec_get_debug() & VDEC_DBG_ENABLE_HW_TIME_DEBUG) ||
				(vdec_get_debug() & VDEC_DBG_ENABLE_TIME_DEBUG)) {
				if (time_avg >= rate_time_avg_threshold_hi && *print_flag == 0) {
					*print_flag = 0x1;
				}
				if (*print_flag == 0x2) {
					*freeze_time_sum += time;
					(*freeze_time_cnt)++;
					freeze_avg = div_u64(*freeze_time_sum, *freeze_time_cnt);
				}
				if (freeze_avg < rate_time_avg_threshold_lo && (*print_flag == 0x2))
					*print_flag = 0x4;

				if (*print_flag == 0x1) {
					pr_info("------------------------%s_start------------------------\n",
						(event == VDEC_PROFILE_DECODER_PIC_END) ? "hw" : "run2cb");
					pr_info("%s frame cnt %d %s overtime start \n", back_core_flag ? "back_core" : "front_core", frame_cnt - (rate_time_avg_cnt-1),
						(event == VDEC_PROFILE_DECODER_PIC_END) ? "hw" : "run2cb");
					*print_flag = 0x2;
				} else if (*print_flag == 0x2) {
					pr_info("%s %s_time_avg_16 is %llu us \n", back_core_flag ? "back_core" : "front_core",
						(event == VDEC_PROFILE_DECODER_PIC_END) ? "hw" : "run2cb", time_avg);
				} else if (*print_flag == 0x4) {
					pr_info("%s frame cnt %d overtime end, freeze avg %s time is %llu us freeze cnt %d\n",
						back_core_flag ? "back_core" : "front_core", frame_cnt, (event == VDEC_PROFILE_DECODER_PIC_END) ? "hw" : "run2cb", freeze_avg,
						*freeze_time_cnt + (rate_time_avg_cnt - 1));
					pr_info("----------------------------%s_end---------------------------\n",
						(event == VDEC_PROFILE_DECODER_PIC_END) ? "hw" : "run2cb");
					*print_flag = 0;
					*freeze_time_sum = 0;
					*freeze_time_cnt = 0;
				}
			}
		}
	}
}

static void vdec_profile_cal(struct vdec_s *vdec, int event, struct vdec_profile_statistics_s *statistics_s, int back_core_flag)
{
	struct vdec_profile_statistics_s *time_stat = NULL;
	u64 timestamp;

	time_stat = statistics_s;
	timestamp = get_us_time_system();

	if (time_stat->status == false) {
		time_stat->decode_first_us = timestamp;
		time_stat->status = true;
	}

	if (event == VDEC_PROFILE_DECODER_START) {
		if (!back_core_flag) {
			time_stat->hw_lasttimestamp = timestamp;
			time_stat->multi_slice_cnt++;
		} else {
			time_stat->hw_lasttimestamp = timestamp;
			time_stat->hw_cnt++;
		}
		time_stat->start_flag = true;
	} else if ((event == VDEC_PROFILE_DECODER_HEADER_END) && time_stat->start_flag) {
		time_stat->multi_us_sum += (timestamp - time_stat->hw_lasttimestamp);
		time_stat->hw_lasttimestamp = timestamp;
		time_stat->start_flag = false;
	} else if ((event == VDEC_PROFILE_DECODER_PIC_END) && time_stat->start_flag) {
		if (!back_core_flag) {
			time_stat->hw_cnt++;
			time_stat->multi_us_sum += (timestamp - time_stat->hw_lasttimestamp);
			time_stat->hw_time_stat.time_total_us += time_stat->multi_us_sum;
			if (vdec_get_debug() & VDEC_DBG_ENABLE_PRINT_TIME_DEBUG)
				pr_info("vdec_profile front hw time : %llu\n", time_stat->multi_us_sum);
			ATRACE_COUNTER(vdec->decode_hw_front_time_name, time_stat->multi_us_sum);
			ATRACE_COUNTER(vdec->decode_hw_front_spend_time_avg, div_u64(time_stat->hw_time_stat.time_total_us, time_stat->hw_cnt));
			vdec_profile_time_summary(vdec, event, time_stat, back_core_flag, time_stat->multi_us_sum);
			time_stat->multi_us_sum = 0;
			time_stat->multi_slice_cnt = 0;
		} else {
			vdec_profile_update_alloc_time(&time_stat->hw_time_stat, time_stat->hw_lasttimestamp, timestamp);
			if (vdec_get_debug() & VDEC_DBG_ENABLE_PRINT_TIME_DEBUG)
				pr_info("vdec_profile back hw time : %llu\n", timestamp - time_stat->hw_lasttimestamp);
			ATRACE_COUNTER(vdec->decode_hw_back_time_name, timestamp - time_stat->hw_lasttimestamp);
			ATRACE_COUNTER(vdec->decode_hw_back_spend_time_avg, div_u64(time_stat->hw_time_stat.time_total_us, time_stat->hw_cnt));
			vdec_profile_time_summary(vdec, event, time_stat, back_core_flag, timestamp - time_stat->hw_lasttimestamp);
		}
		time_stat->start_flag = false;
	}

	if (event == VDEC_PROFILE_EVENT_RUN) {
		time_stat->run_lasttimestamp = timestamp;
		time_stat->run_cnt++;
	} else if ((event == VDEC_PROFILE_EVENT_CB) && (time_stat->run_lasttimestamp != -1)) {
		u64 run2cb_time = 0;
		/*run2cb statistics*/
		vdec_profile_update_alloc_time(&time_stat->run2cb_time_stat, time_stat->run_lasttimestamp, timestamp);

		/*decode statistics*/
		if (time_stat->cb_cnt == 0)
			vdec_profile_update_alloc_time(&time_stat->decode_time_stat, time_stat->decode_first_us, timestamp);
		else
			vdec_profile_update_alloc_time(&time_stat->decode_time_stat, time_stat->cb_lasttimestamp, timestamp);

		time_stat->cb_lasttimestamp = timestamp;
		if (!back_core_flag) {
			if (time_stat->unhidden_frame == 1)
				time_stat->cb_cnt++;
		} else
			time_stat->cb_cnt++;

		if (!back_core_flag) {
			if (time_stat->unhidden_frame != 1) {

				time_stat->hidden_frame_us_sum += (timestamp - time_stat->run_lasttimestamp);
				time_stat->hw_time_stat.time_total_us += time_stat->hidden_frame_us_sum;
				time_stat->multi_us_sum = 0;
				time_stat->multi_slice_cnt = 0;
			} else {
				run2cb_time = (timestamp - time_stat->run_lasttimestamp) + time_stat->hidden_frame_us_sum;
				if (vdec_get_debug() & VDEC_DBG_ENABLE_PRINT_TIME_DEBUG)
					pr_info("vdec_profile front run2cb time : %llu\n", run2cb_time);
				ATRACE_COUNTER(vdec->dec_spend_time, run2cb_time);
				ATRACE_COUNTER(vdec->dec_spend_time_ave, div_u64(time_stat->run2cb_time_stat.time_total_us, time_stat->cb_cnt));
				vdec_profile_time_summary(vdec, event, time_stat, back_core_flag, run2cb_time);
				time_stat->hidden_frame_us_sum = 0;
			}
			time_stat->unhidden_frame = 0;
		} else {
			if (vdec_get_debug() & VDEC_DBG_ENABLE_PRINT_TIME_DEBUG)
				pr_info("vdec_profile back run2cb time : %llu\n", timestamp - time_stat->run_lasttimestamp);
			ATRACE_COUNTER(vdec->dec_back_spend_time, timestamp - time_stat->run_lasttimestamp);
			ATRACE_COUNTER(vdec->dec_back_spend_time_ave, div_u64(time_stat->run2cb_time_stat.time_total_us, time_stat->cb_cnt));
			vdec_profile_time_summary(vdec, event, time_stat, back_core_flag, timestamp - time_stat->run_lasttimestamp);
		}
	} else if (event == VDEC_PROFILE_DECODED_FRAME) {
		time_stat->decoded_frame_cnt++;
		time_stat->unhidden_frame = 1;
	} else if (event == VDEC_PROFILE_EVENT_AGAIN) {
		time_stat->again_cnt++;
		time_stat->run_cnt--;
		vdec_profile_update_alloc_time(&time_stat->again_time_stat, time_stat->run_lasttimestamp, timestamp);
		time_stat->run_lasttimestamp = -1;
		time_stat->multi_us_sum = 0;
		time_stat->multi_slice_cnt = 0;
	}
}


static void vdec_profile_statistics(struct vdec_s *vdec, int event, int mask)
{
	int i;
	ulong flags;

	if (vdec->id >= MAX_INSTANCE_MUN)
		return;

	if (event != VDEC_PROFILE_EVENT_RUN &&
			event != VDEC_PROFILE_EVENT_CB &&
			event != VDEC_PROFILE_DECODED_FRAME &&
			event != VDEC_PROFILE_EVENT_AGAIN &&
			event != VDEC_PROFILE_DECODER_START &&
			event != VDEC_PROFILE_DECODER_PIC_END &&
			event != VDEC_PROFILE_DECODER_HEADER_END)
		return;

	spin_lock_irqsave(&vdec_profile_spinlock, flags);

	if (dec_time_stat_reset == 1) {
		if (event != VDEC_PROFILE_EVENT_RUN) {
			spin_unlock_irqrestore(&vdec_profile_spinlock, flags);
			return;
		}
		for (i = 0; i < MAX_INSTANCE_MUN; i++)
			memset(&statistics_s[i], 0,
				sizeof(struct vdec_profile_statistics_s));

		for (i = 0; i < MAX_INSTANCE_MUN; i++)
			memset(&statistics_back_s[i], 0,
				sizeof(struct vdec_profile_statistics_s));
		dec_time_stat_reset = 0;
	}

	if (mask_front_core(mask))
		vdec_profile_cal(vdec, event, &statistics_s[vdec->id], 0);
	if (mask_back_core(mask))
		vdec_profile_cal(vdec, event, &statistics_back_s[vdec->id], 1);

	spin_unlock_irqrestore(&vdec_profile_spinlock, flags);
}


void vdec_profile_more(struct vdec_s *vdec, int event, int para1, int para2, int mask)
{
	u64 timestamp = get_us_time_system();
	ulong flags;

	if (event != VDEC_PROFILE_EVENT_RUN &&
			event != VDEC_PROFILE_EVENT_CB &&
			event != VDEC_PROFILE_EVENT_SAVE_INPUT &&
			event != VDEC_PROFILE_EVENT_CHK_RUN_READY &&
			event != VDEC_PROFILE_EVENT_RUN_READY &&
			event != VDEC_PROFILE_EVENT_DISCONNECT)
		return;

	spin_lock_irqsave(&vdec_profile_spinlock, flags);

	if (mask_front_core(mask)) {
		recs[rec_wp].vdec = vdec;
		recs[rec_wp].timestamp = timestamp;
		recs[rec_wp].event = event;
		recs[rec_wp].para1 = para1;
		recs[rec_wp].para2 = para2;
		recs[rec_wp].back_core_flag = 0;
		rec_wp++;
		if (rec_wp == PROFILE_REC_SIZE) {
			rec_wrapped = true;
			rec_wp = 0;
		}
	}

	if (mask_back_core(mask)) {
		recs[rec_wp].vdec = vdec;
		recs[rec_wp].timestamp = timestamp;
		recs[rec_wp].event = event;
		recs[rec_wp].para1 = para1;
		recs[rec_wp].para2 = para2;
		recs[rec_wp].back_core_flag = 1;
		rec_wp++;
		if (rec_wp == PROFILE_REC_SIZE) {
			rec_wrapped = true;
			rec_wp = 0;
		}
	}

	spin_unlock_irqrestore(&vdec_profile_spinlock, flags);
}
EXPORT_SYMBOL(vdec_profile_more);

void vdec_profile(struct vdec_s *vdec, int event, int mask)
{
	if (mask_front_core(mask))
		ATRACE_COUNTER(vdec->dec_event, event);

	if (mask_back_core(mask))
		ATRACE_COUNTER(vdec->dec_back_event, event);

	vdec_profile_more(vdec, event, 0 , 0, mask);
	if (dec_time_stat_flag == 1)
		vdec_profile_statistics(vdec, event, mask);
}
EXPORT_SYMBOL(vdec_profile);

void vdec_profile_flush(struct vdec_s *vdec)
{
	int i;

	if (vdec->id >= MAX_INSTANCE_MUN)
			return;

	mutex_lock(&vdec_profile_mutex);

	for (i = 0; i < PROFILE_REC_SIZE; i++) {
		if (recs[i].vdec == vdec)
			recs[i].vdec = NULL;
	}

	memset(&statistics_s[vdec->id], 0, sizeof(struct vdec_profile_statistics_s));

	memset(&statistics_back_s[vdec->id], 0, sizeof(struct vdec_profile_statistics_s));

	mutex_unlock(&vdec_profile_mutex);
}

int vdec_profile_set_high_bandwidth_mode(struct vdec_s *vdec, u32 w, u32 h,
	u32 duration)
{
	int ret = 0;

	if ((vdec->front_run2cb_time > fps60_high_bandwidth_ms * 1000UL)
		&& duration > 1500 && duration < 2000
		&& w > 1920 && h > 1080) {
		if (vdec_get_debug() & VDEC_DBG_ENABLE_PRINT_TIME_DEBUG)
			pr_info("set VFRAME_FLAG_HIGH_BANDWIDTH \n");
		ret = true;
	} else if ((vdec->front_run2cb_time > fps30_high_bandwidth_ms * 1000UL)
		&& w > 1920 && h > 1080) {
		if (vdec_get_debug() & VDEC_DBG_ENABLE_PRINT_TIME_DEBUG)
			pr_info("set VFRAME_FLAG_HIGH_BANDWIDTH \n");
		ret = true;
	}
	return ret;
}
EXPORT_SYMBOL(vdec_profile_set_high_bandwidth_mode);

static const char *event_str(int event)
{
	if (event < VDEC_PROFILE_MAX_EVENT)
		return event_name[event];

	return "INVALID";
}

static int vdec_profile_dbg_show(struct seq_file *m, void *v)
{
	int i, end;
	u64 base_timestamp;

	mutex_lock(&vdec_profile_mutex);

	if (rec_wrapped) {
		i = rec_wp;
		end = rec_wp;
	} else {
		i = 0;
		end = rec_wp;
	}

	base_timestamp = recs[i].timestamp;
	while (1) {
		if ((!rec_wrapped) && (i == end))
			break;

		if (recs[i].vdec) {
			if (!recs[i].back_core_flag) {
				seq_printf(m, "[%s:%d] \t%016llu us : %s (%d,%d)\n",
					vdec_device_name_str(recs[i].vdec),
					recs[i].vdec->id,
					recs[i].timestamp - base_timestamp,
					event_str(recs[i].event),
					recs[i].para1,
					recs[i].para2
					);
			} else {
				seq_printf(m, "[%s_bk:%d] \t%016llu us : %s (%d,%d)\n",
					vdec_device_name_str(recs[i].vdec),
					recs[i].vdec->id,
					recs[i].timestamp - base_timestamp,
					event_str(recs[i].event),
					recs[i].para1,
					recs[i].para2
					);
			}
		} else {
			seq_printf(m, "[%s:%d] \t%016llu us : %s (%d,%d)\n",
				"N/A",
				0,
				recs[i].timestamp - base_timestamp,
				event_str(recs[i].event),
				recs[i].para1,
				recs[i].para2
				);
		}
		if (++i == PROFILE_REC_SIZE)
			i = 0;

		if (rec_wrapped && (i == end))
			break;
	}

	mutex_unlock(&vdec_profile_mutex);

	return 0;
}

void print_stat_result(struct seq_file *m, struct vdec_profile_statistics_s *statistics_s, int i)
{
	seq_printf(m, "[%d]run_cnt:%d, decoded_frame_cnt:%d cb_cnt:%d\n\
				\t\t\ttime_total_us:%llu\n\
				\t\t\trun2cb time:\n\
				\t\t\ttime_max_us:%llu\n\
				\t\t\t[%d]run2cb ave_us:%llu\n\
				\t\t\t[%d]decoded_frame ave_us:%llu\n\
				\t\t\t[%d]dec_hw_spend_time ave_us:%llu\n\
				\t\t\ttime_6ms_less_cnt:%d\n\
				\t\t\ttime_6_9ms_cnt:%d\n\
				\t\t\ttime_9_12ms_cnt:%d\n\
				\t\t\ttime_12_15ms_cnt:%d\n\
				\t\t\ttime_15_18ms_cnt:%d\n\
				\t\t\ttime_18_21ms_cnt:%d\n\
				\t\t\ttime_21ms_up_cnt:%d\n\
				\t\t\tdecode time:\n\
				\t\t\ttime_total_us:%llu\n\
				\t\t\ttime_max_us:%llu\n\
				\t\t\t[%d]cb2cb ave_us:%llu\n\
				\t\t\ttime_6ms_less_cnt:%d\n\
				\t\t\ttime_6_9ms_cnt:%d\n\
				\t\t\ttime_9_12ms_cnt:%d\n\
				\t\t\ttime_12_15ms_cnt:%d\n\
				\t\t\ttime_15_18ms_cnt:%d\n\
				\t\t\ttime_18_21ms_cnt:%d\n\
				\t\t\ttime_21ms_up_cnt:%d\n",
				i,
				statistics_s->run_cnt,
				statistics_s->decoded_frame_cnt ? statistics_s->decoded_frame_cnt : statistics_s->run_cnt,
				statistics_s->cb_cnt,
				statistics_s->run2cb_time_stat.time_total_us,
				statistics_s->run2cb_time_stat.time_max_us,
				i,
				div_u64(statistics_s->run2cb_time_stat.time_total_us , statistics_s->cb_cnt),
				i,
				statistics_s->decoded_frame_cnt ?
						div_u64(statistics_s->run2cb_time_stat.time_total_us , statistics_s->decoded_frame_cnt) : div_u64(statistics_s->run2cb_time_stat.time_total_us , statistics_s->cb_cnt),
				i,
				div_u64(statistics_s->hw_time_stat.time_total_us, statistics_s->hw_cnt),
				statistics_s->run2cb_time_stat.time_6ms_less_cnt,
				statistics_s->run2cb_time_stat.time_6_9ms_cnt,
				statistics_s->run2cb_time_stat.time_9_12ms_cnt,
				statistics_s->run2cb_time_stat.time_12_15ms_cnt,
				statistics_s->run2cb_time_stat.time_15_18ms_cnt,
				statistics_s->run2cb_time_stat.time_18_21ms_cnt,
				statistics_s->run2cb_time_stat.time_21ms_up_cnt,
				statistics_s->decode_time_stat.time_total_us,
				statistics_s->decode_time_stat.time_max_us,
				i,
				div_u64(statistics_s->decode_time_stat.time_total_us , statistics_s->cb_cnt),
				statistics_s->decode_time_stat.time_6ms_less_cnt,
				statistics_s->decode_time_stat.time_6_9ms_cnt,
				statistics_s->decode_time_stat.time_9_12ms_cnt,
				statistics_s->decode_time_stat.time_12_15ms_cnt,
				statistics_s->decode_time_stat.time_15_18ms_cnt,
				statistics_s->decode_time_stat.time_18_21ms_cnt,
				statistics_s->decode_time_stat.time_21ms_up_cnt	);
	if (statistics_s->again_cnt) {
		seq_printf(m, "[%d]again_cnt:%d\n\
				\t\t\ttime_total_us:%llu\n\
				\t\t\tagain time:\n\
				\t\t\ttime_max_us:%llu\n\
				\t\t\t[%d]again ave_us:%llu\n\
				\t\t\ttime_6ms_less_cnt:%d\n\
				\t\t\ttime_6_9ms_cnt:%d\n\
				\t\t\ttime_9_12ms_cnt:%d\n\
				\t\t\ttime_12_15ms_cnt:%d\n\
				\t\t\ttime_15_18ms_cnt:%d\n\
				\t\t\ttime_18_21ms_cnt:%d\n\
				\t\t\ttime_21ms_up_cnt:%d\n",
				i,
				statistics_s->again_cnt,
				statistics_s->again_time_stat.time_total_us,
				statistics_s->again_time_stat.time_max_us,
				i,
				div_u64(statistics_s->again_time_stat.time_total_us , statistics_s->again_cnt),
				statistics_s->again_time_stat.time_6ms_less_cnt,
				statistics_s->again_time_stat.time_6_9ms_cnt,
				statistics_s->again_time_stat.time_9_12ms_cnt,
				statistics_s->again_time_stat.time_12_15ms_cnt,
				statistics_s->again_time_stat.time_15_18ms_cnt,
				statistics_s->again_time_stat.time_18_21ms_cnt,
				statistics_s->again_time_stat.time_21ms_up_cnt);
	}


}

static int time_stat_profile_dbg_show(struct seq_file *m, void *v)
{
	int i;

	mutex_lock(&vdec_profile_mutex);

	for (i = 0; i < MAX_INSTANCE_MUN; i++)
	{
		if (statistics_s[i].status == false)
			continue;
		seq_printf(m, "front core\n");
		print_stat_result(m, &statistics_s[i], i);

		if (statistics_back_s[i].status == false)
			continue;
		seq_printf(m, "back core\n");
		print_stat_result(m, &statistics_back_s[i], i);
	}

	mutex_unlock(&vdec_profile_mutex);

	return 0;
}

static int vdec_profile_dbg_open(struct inode *inode, struct file *file)
{
	return single_open(file, vdec_profile_dbg_show, NULL);
}

static int time_stat_profile_dbg_open(struct inode *inode, struct file *file)
{
	return single_open(file, time_stat_profile_dbg_show, NULL);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
static const struct proc_ops event_proc_fops = {
	.proc_open    = vdec_profile_dbg_open,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = seq_release,
};

static const struct proc_ops time_stat_proc_fops = {
	.proc_open    = time_stat_profile_dbg_open,
	.proc_read    = seq_read,
	.proc_lseek   = seq_lseek,
	.proc_release = seq_release,
};

static int vdec_profile_init_procfs(struct vdec_profile_debug_s *vdec_profile)
{
	struct proc_dir_entry *vdec_dir;

	vdec_dir = proc_mkdir(VDEC_PROFILE_DIR, NULL);
	if (!vdec_dir) {
		pr_err("failed to create /proc/%s\n", VDEC_PROFILE_DIR);
		return -1;
	}

	proc_create(EVENT_NODE, S_IRUSR, vdec_dir, &event_proc_fops);

	proc_create(TIME_STAT_NODE, S_IRUSR, vdec_dir, &time_stat_proc_fops);

	vdec_profile->procfs_dir = vdec_dir;

	return 0;
}
#endif

static const struct file_operations event_dbg_fops = {
	.open    = vdec_profile_dbg_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.release = single_release,
};

static const struct file_operations time_stat_dbg_fops = {
	.open    = time_stat_profile_dbg_open,
	.read    = seq_read,
	.llseek  = seq_lseek,
	.release = single_release,
};

static int vdec_profile_init_debugfs(struct vdec_profile_debug_s *vdec_profile)
{
	struct dentry *root, *event, *time_stat;

	root = debugfs_create_dir(VDEC_PROFILE_DIR, NULL);
	if (IS_ERR(root) || !root)
		goto err;

	event = debugfs_create_file(EVENT_NODE, S_IRUSR, root, NULL,
			&event_dbg_fops);
	if (!event)
		goto err_1;

	time_stat = debugfs_create_file(TIME_STAT_NODE, S_IRUSR, root, NULL,
			&time_stat_dbg_fops);
	if (!time_stat)
		goto err_2;

	vdec_profile->debugfs_dir = root;

	return 0;

err_2:
	debugfs_remove(event);
err_1:
	debugfs_remove(root);
err:
	pr_err("Can not create debugfs for vdec_profile\n");
	return 0;
}

int vdec_profile_init(void)
{
	struct vdec_profile_debug_s *vdec_profile = &vdec_profile_debug;

	memset(vdec_profile, 0, sizeof(*vdec_profile));

	vdec_profile_init_debugfs(vdec_profile);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
	vdec_profile_init_procfs(vdec_profile);
#endif

	mutex_init(&vdec_profile_mutex);

	return 0;
}
EXPORT_SYMBOL(vdec_profile_init);

void vdec_profile_exit(void)
{
	struct vdec_profile_debug_s *vdec_profile = &vdec_profile_debug;

	if (vdec_profile->debugfs_dir)
		debugfs_remove_recursive(vdec_profile->debugfs_dir);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 15, 0)
	if (vdec_profile->procfs_dir)
		proc_remove(vdec_profile->procfs_dir);
#endif
}
EXPORT_SYMBOL(vdec_profile_exit);

/*module_init(vdec_profile_init_debugfs);*/

