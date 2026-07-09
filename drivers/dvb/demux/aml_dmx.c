// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/string.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/spinlock.h>
#include <linux/fcntl.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/kthread.h>
#include <linux/poll.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <linux/gpio.h>
#include <linux/string.h>
#include <linux/of.h>
#include <linux/vmalloc.h>
#include <linux/poll.h>
#include <linux/crc32.h>
#include <linux/uaccess.h>
#include <asm/div64.h>
#include <linux/jiffies.h>
#include "aml_dmx.h"
#include "sc2_demux/mem_desc.h"
#include "sc2_demux/ts_output.h"
#include "sc2_demux/ts_input.h"
#include "sc2_demux/ts_clone.h"
#include "sc2_demux/dvb_reg.h"
#include "sc2_demux/dma_buf_manage.h"
#include "sc2_demux/frontend.h"
#include "sw_demux/swdemux_internal.h"
#include "../aucpu/aml_aucpu.h"
#include "aml_dsc.h"
#include "dmx_log.h"
#include "aml_dvb.h"

#define dprint_i(fmt, args...)  \
	dprintk(LOG_ERROR, debug_dmx, fmt, ## args)
#define dprint(fmt, args...)   \
	dprintk(LOG_ERROR, debug_dmx, "dmx:" fmt, ## args)
#define pr_dbg(fmt, args...)   \
	dprintk(LOG_DBG, debug_dmx, "dmx:" fmt, ## args)

#define MAX_SEC_FEED_NUM 64
#define MAX_TS_FEED_NUM 64
#define MAX_FILTER_PER_SEC_FEED 32

#define DMX_STATE_FREE      0
#define DMX_STATE_ALLOCATED 1
#define DMX_STATE_SET       2
#define DMX_STATE_READY     3
#define DMX_STATE_GO        4

#define SWDMX_MAX_PID 0x1fff

#define TS_OUTPUT_CHAN_PES_BUF_SIZE		(3 * 188 * 1024)
#define TS_OUTPUT_CHAN_SEC_BUF_SIZE		(188 * 500)
#define TS_OUTPUT_CHAN_PTS_BUF_SIZE		(128 * 1024)
#define TS_OUTPUT_CHAN_PTS_SEC_BUF_SIZE		(128 * 1024)
#define TS_OUTPUT_CHAN_DVR_BUF_SIZE		(30 * 1024 * 188)
#define TS_OUTPUT_CHAN_TEMI_BUF_SIZE	(204 * 1024)

struct jiffies_pcr {
	u64 last_pcr;
	u64 last_time;
};

#define MAX_PCR_NUM			16
#define MAX_PCR_DIFF		100

//#define OPEN_REGISTER_NODE
struct dump_node {
	int sid;
	int pid;
	int dump_type;
	struct sw_demux_ts_feed *feed;
	struct list_head node;
};

struct dmx_adjust_mem_t {
	int dmx_id;
	int format;
	int pid;
	int mem_size;
	struct list_head node;
};

struct list_head dmx_adjust_mem_head;
//#define OPEN_REGISTER_NODE

static struct jiffies_pcr jiffies_pcr_record[MAX_PCR_NUM];
#define MAX_INPUT_NUM		32
static u8 record_input_sid[MAX_INPUT_NUM];

static int debug_dmx;
static int video_buf_size = (15 * 1024 * 1024); // TS_OUTPUT_CHAN_PES_BUF_SIZE;
static int audio_buf_size = (3 * 1024 * 1024); //TS_OUTPUT_CHAN_PES_BUF_SIZE;
static int pes_buf_size = TS_OUTPUT_CHAN_PES_BUF_SIZE;
static int sec_buf_size = TS_OUTPUT_CHAN_SEC_BUF_SIZE;
static int dvr_buf_size = TS_OUTPUT_CHAN_DVR_BUF_SIZE;
static int temi_buff_size = TS_OUTPUT_CHAN_TEMI_BUF_SIZE;
static int flow_control = 80;
static int local_sec_level = 2;
static int enable_w_mutex;
static unsigned int pack_len = 188;
static int check_ts_alignm = 1;
static int find_error_pack = 2;
static int cache_clear_time = 5000;

static int timer_cache_clear_wake_up;
static wait_queue_head_t cache_clear_wait_queue;
static struct timer_list cache_timer;
static struct task_struct *cache_clear_task;
static int cas_check_sync_enable;
static int multi_es_buf_switch;
static int multi_es_buf_scale = 50;
static int multi_es_buf_reduce_switch = 1;
static int multi_es_buf_reduce_scale = 40;
static int multi_es_buf_reduce_timeout = 10;
static int multi_es_buf0_size = 0x300000;
static int multi_es_buf1_size = 0x500000;

static int out_ts_elem_cb(struct out_elem *pout,
			  char *buf, int count, void *udata,
			  int req_len, int *req_ret);
static int _dmx_free_input_id(int id);
static int add_adjust_mem_item(int dmx_id, int format, int pid, int mem_size);
static int find_adjust_mem_item(int dmx_id, int format, int data);
static int del_adjust_mem_item(int dmx_id, int format, int pid);
static int recovery_dmx_input(struct aml_dmx *pdmx);
static int free_all_dmx_input(void);
static int trigger_cache_clear_timer(void);
static int _dmx_decode_info_64bits(struct dmx_demux *dmx, void *v_info);
static int _dmx_get_mem_info_64bits(struct dmx_demux *dmx, void *v_info);

static inline void _invert_mode(struct dmx_section_filter *filter)
{
	int i;

	for (i = 0; i < DMX_FILTER_SIZE; i++)
		filter->filter_mode[i] ^= 0xff;
}

static int _dmx_open(struct dmx_demux *demux)
{
	struct aml_dmx *pdmx = (struct aml_dmx *)demux->priv;

	if (pdmx->users >= MAX_SW_DEMUX_USERS)
		return -EUSERS;

	pdmx->users++;
	return 0;
}

static int _dmx_close(struct dmx_demux *demux)
{
	struct aml_dmx *pdmx = (struct aml_dmx *)demux->priv;

	if (pdmx->users == 0)
		return -ENODEV;

	pdmx->users--;

	if (pdmx->users == 0) {
		if (pdmx->sc2_input) {
			_dmx_free_input_id(pdmx->sc2_input->id);
			ts_input_close(pdmx->sc2_input);
			pdmx->sc2_input = NULL;
		}
	}
	//FIXME: release any unneeded resources if users==0
	return 0;
}

static int _dmx_init_input_id(void)
{
	struct aml_dvb *advb = aml_get_dvb_device();
	int i = 0;

	memset(&record_input_sid, 0, sizeof(record_input_sid));
	for (i = 0; i < FE_DEV_COUNT; i++) {
		if (advb->ts[i].ts_sid != -1 &&
			advb->ts[i].ts_sid < MAX_INPUT_NUM &&
			advb->ts[i].ts_sid >= 0x10)
			record_input_sid[advb->ts[i].ts_sid] = 1;
	}
	return 0;
}

static int _dmx_find_input_id(int id)
{
	int i = 0;

	if (id >= MAX_INPUT_NUM) {
		dprint("find input sid invalid, id:%d\n", id);
		return -1;
	}

	if (record_input_sid[id] == 0) {
		record_input_sid[id] = 1;
		return id;
	}
	/*find the reasonable id*/
	for (i = 0; i < MAX_INPUT_NUM; i++) {
		if (record_input_sid[i] == 0) {
			record_input_sid[i] = 1;
			return i;
		}
	}

	for (i = id - 1; i >= 0; i--) {
		if (record_input_sid[i] == 0) {
			record_input_sid[i] = 1;
			return i;
		}
	}
	dprint("can't find input sid, id:%d\n", id);
	return -1;
}

static int _dmx_free_input_id(int id)
{
	if (id >= MAX_INPUT_NUM) {
		dprint("find input sid invalid, id:%d\n", id);
		return -1;
	}
	record_input_sid[id] = 0;
	return 0;
}

static int _dmx_alloc_input(struct aml_dmx *pdmx)
{
	int id = 0;

	if (!pdmx->sc2_input) {
		id = _dmx_find_input_id(pdmx->id);
		if (id == -1) {
			dprint("%s find input fail\n", __func__);
			return -ENODEV;
		}
		pdmx->sc2_input = ts_input_open(id);
		if (!pdmx->sc2_input) {
			dprint("%s ts_input_open fail\n", __func__);
			return -ENODEV;
		}
		pdmx->sid = pdmx->sc2_input->id;
		dsc_set_sid(pdmx->id, pdmx->sid);
	}
	return 0;
}

static int _dmx_set_hw_source_ts_clone(struct dmx_demux *dmx, int hw_source)
{
	struct aml_dmx *pdmx = (struct aml_dmx *)dmx->priv;

	if (!pdmx->sc2_input && pdmx->used_feed_num)
		_dmx_alloc_input(pdmx);

	if (pdmx->hw_source != hw_source) {
		pr_dbg("%s org source:%d, change source:%d\n",
				__func__, pdmx->hw_source, hw_source);
		if (pdmx->used_feed_num &&
			pdmx->sc2_input &&
			abs(pdmx->hw_source - hw_source) != 64) {
			pr_dbg("%s feed num:%d\n", __func__, pdmx->used_feed_num);
			ts_clone_disconnect(pdmx->id, pdmx->hw_source, pdmx->sc2_input);
			ts_clone_connect(pdmx->id, hw_source, pdmx->sc2_input);
		}
		pdmx->hw_source = hw_source;
	}
	return 0;
}

static int check_data_pack_align(char *mem, int len, struct aml_dmx *pdmx)
{
	int left = len;
	int ops = 0;
	int total = 0;
	char *ops_mem = mem;
	char *next_ops_mem = mem;
	int ops_pack_len = 0;
	int next_pack = 0;
	int find_pack_len = 0;
	int try_count = 0;
	int try_total = 0;
	int pack_len_div = pack_len ? pack_len : 1;

	if (pack_len == 0)
		return len;

	while (left > pack_len) {
		if (*ops_mem == 0x47) {
			if (ops) {
				memmove(ops_mem - ops, ops_mem, left);
				ops_mem -= ops;
				next_ops_mem = ops_mem;
				ops = 0;
			}

			if (*next_ops_mem == 0x47 && ops_pack_len && ops_pack_len != pack_len) {
				try_count = 0;
				next_pack = pack_len;
				try_total = (left - 1) / pack_len_div > find_error_pack ?
						find_error_pack : (left - 1) / pack_len_div;

				find_pack_len = try_total * pack_len;
				while (try_count < try_total &&
					*(next_ops_mem + next_pack) == 0x47) {
					next_pack += pack_len;
					try_count++;
				}

				if (try_total && try_count == try_total) {
					memmove(ops_mem, ops_mem + ops_pack_len, left);
					ops_mem += find_pack_len;
					next_ops_mem = ops_mem;
					left -= find_pack_len;
					total += find_pack_len;
					ops_pack_len = 0;
					continue;
				}
			}

			if (!ops_pack_len) {
				try_count = 0;
				next_pack = pack_len;
				try_total = (left - 1) / pack_len_div > find_error_pack ?
						find_error_pack : (left - 1) / pack_len_div;

				find_pack_len = try_total * pack_len;
				while (try_count < try_total && *(ops_mem + next_pack) == 0x47) {
					next_pack += pack_len;
					try_count++;
				}

				if (try_total && try_count == try_total) {
					ops_mem += find_pack_len;
					next_ops_mem = ops_mem;
					left -= find_pack_len;
					total += find_pack_len;
					continue;
				}
			}

			if (ops_pack_len == pack_len) {
				ops_mem += pack_len;
				total += pack_len;
				ops_pack_len = 0;
				continue;
			}

			next_ops_mem++;
			ops_pack_len++;
			left--;
		} else {
			ops_mem++;
			left--;
			ops++;
		}
	}

	/*last ts packet, copy it*/
	if (*ops_mem == 0x47 && left == pack_len) {
		memmove(mem + total, ops_mem, left);
		total += pack_len;
		left -= pack_len;
	}

	if (left > 0 && left <= pack_len) {
		memcpy(pdmx->last_pack, ops_mem, left);
		pdmx->last_len = left;
	}

	if (left < 0 || left > pack_len)
		pr_err("%s last pack length=%d\n", __func__, left);

	/*can't find any ts packet, don't handle*/
	if (total == 0) {
		pdmx->last_len = 0;
		total = len;
	}
	return total;
}

static int _dmx_write_from_user(struct dmx_demux *demux,
				const char __user *buf, size_t count)
{
	struct aml_dmx *pdmx = (struct aml_dmx *)demux->priv;
	int ret = 0;
	int mode = 0;
	char *pmem_start;
	char *pmem_start_phys;
	int len = 0;
	unsigned int gfp_flags = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (pdmx->reset_init == 0 && pdmx->video_pid != -1 && pdmx->sc2_input) {
		ts_input_write_empty(pdmx->sc2_input, pdmx->video_pid);
		pdmx->reset_init = 1;
	}
	if (pdmx->reset_init_audio == 0 && pdmx->audio_pid != -1 && pdmx->sc2_input) {
		ts_input_write_empty(pdmx->sc2_input, pdmx->audio_pid);
		pdmx->reset_init_audio = 1;
	}
#endif
	if (mutex_lock_interruptible(pdmx->pmutex)) {
		dprint("%s line:%d\n", __func__, __LINE__);
		return -ERESTARTSYS;
	}
	ret = ts_output_check_flow_control(pdmx->id, flow_control);
	if (ret != 0) {
		mutex_unlock(pdmx->pmutex);
		pr_dbg("%s flow control ret:%d\n", __func__, ret);
		return ret;
	}
	mutex_unlock(pdmx->pmutex);

	if (enable_w_mutex) {
		if (mutex_lock_interruptible(pdmx->pmutex)) {
			dprint("%s line:%d\n", __func__, __LINE__);
			return -ERESTARTSYS;
		}
	}

	if (!pdmx->sc2_input)
		recovery_dmx_input(pdmx);

	if (!pdmx->sc2_input) {
		dprint("first set DMX_SET_INPUT to local\n");
		if (enable_w_mutex)
			mutex_unlock(pdmx->pmutex);
		return -1;
	}
	if (pdmx->source == INPUT_LOCAL_SEC)
		mode = 1;

	if (pdmx->input_len < (count + CACHE_ALIGNMENT_LEN)) {
		//free previous memory
		if (pdmx->input_mem) {
			dma_free_coherent(aml_get_device(),
				pdmx->input_len,
				(void *)pdmx->input_mem,
				pdmx->input_mem_phys);
			pdmx->input_len = 0;
		}
		//alloc new memory
		if ((get_dmx_version() >= 6) && (sizeof(unsigned long) == 8)) {
			gfp_flags = GFP_KERNEL;
			if (dma_set_mask_and_coherent(aml_get_device(), DMA_BIT_MASK(64)))
				dprint("%s dma_set_mask_and_coherent fail\n", __func__);
		} else {
			gfp_flags = GFP_KERNEL | GFP_DMA32;
		}
		pdmx->input_mem = (unsigned long)dma_alloc_coherent(aml_get_device(),
				(count + CACHE_ALIGNMENT_LEN), (dma_addr_t *)&pdmx->input_mem_phys,
				gfp_flags);
		if (!pdmx->input_mem) {
			dprint("can't alloc memory\n");
			if (enable_w_mutex)
				mutex_unlock(pdmx->pmutex);
			return -1;
		}
		pdmx->input_len = count + CACHE_ALIGNMENT_LEN;
		pr_dbg("%s pdmx->input_mem_phys:0x%lx\n", __func__, pdmx->input_mem_phys);
	}

	if (copy_from_user((char *)pdmx->input_mem + CACHE_ALIGNMENT_LEN, buf, count)) {
		dprint("copy_from user error\n");
		if (enable_w_mutex)
			mutex_unlock(pdmx->pmutex);
		return -EFAULT;
	}

	pmem_start = (char *)pdmx->input_mem + CACHE_ALIGNMENT_LEN;
	pmem_start_phys = (char *)pdmx->input_mem_phys + CACHE_ALIGNMENT_LEN;
	len = count;

	if (check_ts_alignm && !pdmx->last_pack) {
		pdmx->last_pack = kmalloc(CACHE_ALIGNMENT_LEN, GFP_KERNEL);
		if (!pdmx->last_pack) {
			dprint("kmalloc fail for ts alignm, disable ts alignm\n");
			check_ts_alignm = 0;
		}
	}
	/**/
	if (mode == 0 && check_ts_alignm && pdmx->last_len) {
		memcpy((void *)pdmx->input_mem + CACHE_ALIGNMENT_LEN - pdmx->last_len,
			pdmx->last_pack, pdmx->last_len);
		len += pdmx->last_len;
		pmem_start -= pdmx->last_len;
		pmem_start_phys -= pdmx->last_len;
		pdmx->last_len = 0;
	}
	if (mode == 0 && check_ts_alignm)
		len = check_data_pack_align((void *)pmem_start, len, pdmx);

	dma_sync_single_for_device(aml_get_device(),
		(dma_addr_t)pmem_start_phys, len, DMA_TO_DEVICE);

	if (advb->ts_clone == 0) {
		ret = ts_input_write(pdmx->sc2_input, pmem_start,
				pmem_start_phys, len, mode, pack_len);
		if (enable_w_mutex) {
			usleep_range(1000, 1500);
			mutex_unlock(pdmx->pmutex);
		}
	} else {
		ret = ts_clone_write(pdmx->id, pmem_start,
				pmem_start_phys, len, mode, pack_len);
	}
//	if (signal_pending(current))
//		return -EINTR;

	/*after alignm the len is different,
	 *so we return the size that customer transfer
	 */
	if (ret > 0)
		ret = count;
	return ret;
}

static struct sw_demux_sec_feed *_dmx_section_feed_alloc(struct aml_dmx *demux)
{
	struct sw_demux_sec_feed *d_node;

	d_node = kmalloc(sizeof(*d_node), GFP_KERNEL);
	if (!d_node)
		return NULL;
	memset(d_node, 0, sizeof(*d_node));
	d_node->state = DMX_STATE_ALLOCATED;

	list_add_tail(&d_node->node, &demux->section_feed_list);
	return d_node;
}

static struct sw_demux_ts_feed *_dmx_ts_feed_alloc(struct aml_dmx *demux)
{
	struct sw_demux_ts_feed *d_node;

	d_node = kmalloc(sizeof(*d_node), GFP_KERNEL);
	if (!d_node)
		return NULL;
	memset(d_node, 0, sizeof(*d_node));
	d_node->state = DMX_STATE_ALLOCATED;

	list_add_tail(&d_node->node, &demux->ts_feed_list);
	return d_node;
}

static struct sw_demux_sec_filter *_dmx_dmx_sec_filter_alloc(struct
							     sw_demux_sec_feed
							     * sec_feed)
{
	int i;

	for (i = 0; i < MAX_FILTER_PER_SEC_FEED; i++)
		if (sec_feed->filter[i].state == DMX_STATE_FREE)
			break;

	if (i == MAX_FILTER_PER_SEC_FEED)
		return NULL;

	sec_feed->filter[i].state = DMX_STATE_ALLOCATED;

	return &sec_feed->filter[i];
}

#ifdef DEBUG_DUMP
static void prdump(const char *m, const void *data, u32 len)
{
	if (m)
		dprint_i("%s:\n", m);
	if (data) {
		size_t i = 0;

		const unsigned char *c __attribute__ ((unused)) = data;
		while (len >= 16) {
			dprint_i("%02x %02x %02x %02x %02x %02x %02x %02x ",
				 c[i], c[i + 1], c[i + 2], c[i + 3],
				 c[i + 4], c[i + 5], c[i + 6], c[i + 7]);
			dprint_i("%02x %02x %02x %02x %02x %02x %02x %02x\n",
				 c[i + 8], c[i + 9], c[i + 10],
				 c[i + 11], c[i + 12], c[i + 13],
				 c[i + 14], c[i + 15]);
			len -= 16;
			i += 16;
		}
		while (len >= 8) {
			dprint_i("%02x %02x %02x %02x %02x %02x %02x %02x\n",
				 c[i], c[i + 1], c[i + 2], c[i + 3],
				 c[i + 4], c[i + 5], c[i + 6], c[i + 7]);
			len -= 8;
			i += 8;
		}
		while (len >= 4) {
			dprint_i("%02x %02x %02x %02x\n",
				 c[i], c[i + 1], c[i + 2], c[i + 3]);
			len -= 4;
			i += 4;
		}
		while (len >= 1) {
			dprint_i("%02x ", c[i]);
			len -= 1;
			i += 1;
		}
	}
}
#endif

static void _sec_cb(u8 *sec, int len, void *data)
{
	struct dmx_section_filter *source_filter =
	    (struct dmx_section_filter *)data;
	struct sw_demux_sec_feed *sec_feed = NULL;
	struct dmxdev_filter *dmxdevfilter = NULL;
	ssize_t free;

	if (!source_filter)
		return;
	sec_feed = (struct sw_demux_sec_feed *)source_filter->parent;
	dmxdevfilter = source_filter->priv;
	if (!sec_feed ||
		!dmxdevfilter ||
		!dmxdevfilter->dev) {
		dprint("%s filter release\n", __func__);
		return;
	}
	if (sec_feed->state != DMX_STATE_GO)
		return;

	spin_lock(&dmxdevfilter->dev->lock);
	free = dvb_ringbuffer_free(&dmxdevfilter->buffer);
	if (len > free) {
		pr_dbg("dvb-core: pid:0x%0x sec buffer isn't enough\n",
			sec_feed->pid);
		spin_unlock(&dmxdevfilter->dev->lock);
		return;
	}
	spin_unlock(&dmxdevfilter->dev->lock);

	if (sec_feed->sec_cb)
		sec_feed->sec_cb(sec, len, NULL, 0, source_filter, 0);
}

static int _ts_out_sec_cb(struct out_elem *pout, char *buf,
			  int count, void *udata, int req_len, int *req_ret)
{
	struct sw_demux_sec_feed *sec_feed = (struct sw_demux_sec_feed *)udata;
	struct aml_dmx *demux = NULL;
	int ret = 0;

//      dprint("%s\n", __func__);
#ifdef DEBUG_DUMP
	if (debug_dmx == 1) {
		pr_dbg("%s len:%d\n", __func__, count);
		prdump("org", buf, 4);
	}
#endif
	if (!sec_feed || !sec_feed->sec_feed.parent)
		return 0;

	demux = (struct aml_dmx *)sec_feed->sec_feed.parent->priv;
	if (sec_feed->state != DMX_STATE_GO)
		return 0;

//      if (mutex_lock_interruptible(demux->pmutex))
//              return 0;
	ret = swdmx_ts_parser_run(demux->tsp, buf, count);
//      mutex_unlock(demux->pmutex);
	return ret;
}

int _dmx_dump_input_cb(int sid, int pid, int type,
			char *buf, int len, void *v_head)
{
	struct dump_node *d_entry = NULL;
	struct dump_node *d_tmp = NULL;
	struct list_head *head = v_head;
	struct sw_demux_ts_feed	*sw_feed = NULL;

	list_for_each_entry_safe(d_entry, d_tmp, head, node) {
		if (d_entry->sid == sid &&
			d_entry->dump_type == type &&
			type == DMX_DUMP_INPUT_TYPE) {
			sw_feed = d_entry->feed;
			if (sw_feed->ts_cb)
				sw_feed->ts_cb(buf, len, NULL, 0, &d_entry->feed->ts_feed, NULL);
		}
	}

	return 0;
}

int _dmx_dump_es_cb(int sid, int pid, int type,
			char *buf, int len, void *v_head)
{
	struct dump_node *d_entry = NULL;
	struct dump_node *d_tmp = NULL;
	struct list_head *head = v_head;
	struct sw_demux_ts_feed	*sw_feed = NULL;

	list_for_each_entry_safe(d_entry, d_tmp, head, node) {
		if (d_entry->sid == sid &&
			d_entry->dump_type == type &&
			(d_entry->pid == pid || d_entry->pid == 0x1fff)) {
			sw_feed = d_entry->feed;
			if (sw_feed->ts_cb)
				sw_feed->ts_cb(buf, len, NULL, 0, &d_entry->feed->ts_feed, NULL);
		}  else if (d_entry->sid == sid &&
			d_entry->dump_type == DMX_DUMP_ES_TYPE &&
			(type == DMX_DUMP_ES_VIDEO_TYPE || type == DMX_DUMP_ES_AUDIO_TYPE) &&
			(d_entry->pid == pid || d_entry->pid == 0x1fff)) {
			sw_feed = d_entry->feed;
			if (sw_feed->ts_cb)
				sw_feed->ts_cb(buf, len, NULL, 0, &d_entry->feed->ts_feed, NULL);
		}
	}

	return 0;
}

int _dmx_dump_other_cb(int sid, int pid,
			int type, char *buf, int len, void *v_head)
{
	struct dump_node *d_entry = NULL;
	struct dump_node *d_tmp = NULL;
	struct list_head *head = v_head;
	struct sw_demux_ts_feed	*sw_feed = NULL;

	list_for_each_entry_safe(d_entry, d_tmp, head, node) {
		if (d_entry->sid == sid &&
			d_entry->dump_type == type &&
			type == DMX_DUMP_DVR_TYPE) {
			sw_feed = d_entry->feed;
			if (sw_feed->ts_cb)
				sw_feed->ts_cb(buf, len, NULL, 0, &d_entry->feed->ts_feed, NULL);
		} else if (d_entry->sid == sid &&
			d_entry->dump_type == type &&
			(d_entry->pid == pid || d_entry->pid == 0x1fff)) {
			sw_feed = d_entry->feed;
			if (sw_feed->ts_cb)
				sw_feed->ts_cb(buf, len, NULL, 0, &d_entry->feed->ts_feed, NULL);
		}
	}

	return 0;
}

static int pcr_type_to_index(enum dmx_ts_pes pes_type)
{
	int pcr_num = 0;

	if (pes_type == DMX_PES_PCR0)
		pcr_num = 0;
	else if (pes_type == DMX_PES_PCR1)
		pcr_num = 1;
	else if (pes_type == DMX_PES_PCR2)
		pcr_num = 2;
	else
		pcr_num = 3;

	return pcr_num;
}

static int _dmx_ts_feed_set(struct dmx_ts_feed *ts_feed, u16 pid, int ts_type,
			    enum dmx_ts_pes pes_type, ktime_t timeout)
{
	struct sw_demux_ts_feed *feed = (struct sw_demux_ts_feed *)ts_feed;
	struct aml_dmx *demux = (struct aml_dmx *)ts_feed->parent->priv;
	struct dmxdev_filter *filter = ts_feed->priv;
	int sid = 0;
	int format = 0;
	int pcr_num = 0;
	int sec_level = 0;
	enum content_type type = 0;
	int output_mode = 0;
	int mem_size = TS_OUTPUT_CHAN_PES_BUF_SIZE;
	int media_type = 0;
	int cb_id = 0;
	int pts_level = 0;
	int ret = 0;
	struct pid_node *node = NULL;
	int is_temi = 0;
	int is_temi_and_pcr = 0;
	int pcr_index = -1;
	struct dump_node *d_node = NULL;
	int dump_sid = 0;
	int dump_type = ((filter->params.pes.flags >> 16) & 0xff);
	int support_64bits = (filter->params.pes.flags & DMX_SUPPORT_64BITS) ? 1 : 0;

	feed->temi_index = -1;

	pr_dbg("%s dmx id:%d pid:0x%0x\n", __func__, demux->id, pid);
	pr_dbg("%s support_64bits:%d\n", __func__, support_64bits);
	if (pid > SWDMX_MAX_PID && pid != 0x2000)
		return -EINVAL;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	/*after clear dmx cache, it should recovery*/
	recovery_dmx_input(demux);

	if (pes_type == DMX_PES_OTHER && dump_type >= DMX_DUMP_DVR_TYPE &&
		dump_type <= DMX_DUMP_INPUT_TYPE) {
		dump_sid = ((filter->params.pes.flags >> 24) & 0xff);
		filter->params.pes.flags &= 0x0000ffff;
		if (dump_type == DMX_DUMP_TS_TYPE) {
			/* nothing to do */
		} else {
			d_node = kmalloc(sizeof(*d_node), GFP_KERNEL);
			if (!d_node) {
				mutex_unlock(demux->pmutex);
				pr_dbg("%s pid:0x%0x kmalloc fail\n", __func__, pid);
				return -ENOMEM;
			}

			memset(d_node, 0, sizeof(struct dump_node));
			INIT_LIST_HEAD(&d_node->node);

			d_node->feed = feed;
			d_node->sid = dump_sid;
			d_node->pid = pid & 0x1fff;
			d_node->dump_type = dump_type;
			feed->dump = d_node;

			if (d_node->dump_type == DMX_DUMP_INPUT_TYPE) {
				SC2_add_dump_cb(&d_node->node, _dmx_dump_input_cb);
			} else if (d_node->dump_type == DMX_DUMP_ES_TYPE ||
				d_node->dump_type == DMX_DUMP_ES_AUDIO_TYPE ||
				d_node->dump_type == DMX_DUMP_ES_VIDEO_TYPE) {
				ts_output_add_dump_cb(&d_node->node, d_node->dump_type,
							_dmx_dump_es_cb);
			} else {
				ts_output_add_dump_cb(&d_node->node, d_node->dump_type,
							_dmx_dump_other_cb);
			}

			feed->format = d_node->sid;
			feed->pid = pid & 0x1fff;
			feed->ts_type = ts_type;
			feed->pes_type = d_node->dump_type;
			feed->state = DMX_STATE_READY;
			feed->type = OTHER_TYPE;

			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x done\n", __func__, pid);
			return 0;
		}
	}

	if (ts_type & TS_DECODER) {
		if (pes_type >= DMX_PES_OTHER) {
			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x error parameters\n", __func__, pid);
			return -EINVAL;
		}
	}

	feed->pid = pid;
	feed->ts_type = ts_type;
	feed->pes_type = pes_type;
	feed->temi_index = -1;
	feed->state = DMX_STATE_READY;

//      feed->buffer_size = circular_buffer_size;
//      if (feed->buffer_size) {
//              feed->buffer = vmalloc(feed->buffer_size);
//              if (!feed->buffer) {
//                      mutex_unlock(&demux->mutex);
//                      return -ENOMEM;
//              }
//      }
	sid = demux->sid;

	if (get_dvb_loop_tsn()) {
		sid = sid >= 32 ? sid : (sid + 32);
		pr_dbg("%s tsn out loop, sid:%d\n", __func__, sid);
	}

	is_temi = (filter->params.pes.flags & DMX_TEMI_FLAGS) ? 1 : 0;
	pr_dbg("%s %d is_temi=%d\n", __func__, __LINE__, is_temi);
	if (!get_demux_feature(SUPPORT_TEMI) && is_temi == 1) {
		dprint("no support temi\n");
		mutex_unlock(demux->pmutex);
		return -EINVAL;
	}

	if (pes_type == DMX_PES_PCR0 ||
	    pes_type == DMX_PES_PCR1 ||
	    pes_type == DMX_PES_PCR2 || pes_type == DMX_PES_PCR3) {
		pr_dbg("%s PCR\n", __func__);
		pcr_num = pcr_type_to_index(pes_type);
		if (demux->pcr_index[pcr_num] != 0xffff) {
			dprint("pcr type %d exist, invalid parameter\n", pes_type);
			mutex_unlock(demux->pmutex);
			return -EINVAL;
		}

		if (is_temi == 1) {
			is_temi_and_pcr = 1;
			type = OTHER_TYPE;
			format = TEMI_FORMAT;
			feed->type = OTHER_TYPE;
			feed->format = TEMI_FORMAT;

			feed->ts_out_elem = ts_output_find_temi_pcr(sid, pid, &pcr_index,
									&feed->temi_index);
			pr_dbg("%s %d index=%d temi_index=%d\n", __func__, __LINE__, pcr_index,
										feed->temi_index);
			if (feed->ts_out_elem && pcr_index < MAX_PCR_NUM) {
				ret = ts_output_add_temi_pid(feed->ts_out_elem, feed->pid,
						demux->id, &cb_id, &feed->temi_index,
									PCR_TEMI_TYPE);
				if (ret) {
					dprint("%s add temi pid fail\n", __func__);
				} else {
					ret = ts_output_add_cb(feed->ts_out_elem,
							out_ts_elem_cb, feed,
							cb_id, format, 0, demux->id);
					if (ret)
						dprint("%s add temi call black fail\n", __func__);
					else
						feed->cb_id = cb_id;
				}

				demux->pcr_index[pcr_num] = pcr_index;
				feed->type = OTHER_TYPE;

				mutex_unlock(demux->pmutex);
				pr_dbg("%s pid:0x%0x done\n", __func__, pid);
				return 0;
			}

			feed->ts_out_elem = ts_output_open(sid, demux->id, format, type,
							media_type, output_mode, support_64bits);
			if (!feed->ts_out_elem) {
				dprint("%s open ts output fail\n", __func__);
				mutex_unlock(demux->pmutex);
				return -ENOSPC;
			}

			ret = ts_output_set_mem(feed->ts_out_elem,
							temi_buff_size, sec_level,
							TS_OUTPUT_CHAN_PTS_BUF_SIZE, pts_level);
			if (ret) {
				dprint("%s alloc ts output memory fail\n", __func__);
				ts_output_close(feed->ts_out_elem);
				mutex_unlock(demux->pmutex);
				return ret;
			}

			ret = ts_output_add_temi_pid(feed->ts_out_elem, feed->pid,
						demux->id, &cb_id, &feed->temi_index,
									PCR_TEMI_TYPE);
			if (ret) {
				dprint("%s add temi pid fail\n", __func__);
				ts_output_close(feed->ts_out_elem);
				mutex_unlock(demux->pmutex);
				return ret;
			}

			ret = ts_output_add_cb(feed->ts_out_elem, out_ts_elem_cb, feed,
							cb_id, format, 0, demux->id);
			if (ret) {
				dprint("%s add temi call black fail\n", __func__);
				ts_output_remove_pid(feed->ts_out_elem, feed->pid);
				ts_output_close(feed->ts_out_elem);
				mutex_unlock(demux->pmutex);
				return -ENOMEM;
			}

			demux->pcr_index[pcr_num] = feed->temi_index;

			feed->type = OTHER_TYPE;
			feed->cb_id = cb_id;

		} else {
			feed->ts_out_elem = ts_output_find_temi_pcr(sid, pid, &pcr_index, NULL);
			pr_dbg("%s %d index=%d\n", __func__, __LINE__, pcr_index);
			if (pcr_index < MAX_PCR_NUM) {
				demux->pcr_index[pcr_num] = pcr_index;

				feed->ts_out_elem = NULL;
				feed->type = OTHER_TYPE;
				mutex_unlock(demux->pmutex);
				pr_dbg("%s pid:0x%0x done\n", __func__, pid);
				return 0;
			}

			pcr_index = ts_output_alloc_pcr_temi_entry(pid, sid, PCR_TYPE);
			pr_dbg("%s %d pcr_index=%d\n", __func__, __LINE__, pcr_index);
			if (pcr_index >= MAX_PCR_NUM) {
				dprint("%s error pcr full\n", __func__);
				mutex_unlock(demux->pmutex);
				return -EXFULL;
			}

			demux->pcr_index[pcr_num] = pcr_index;

			ts_output_set_pcr(sid, pcr_index, pid);
			jiffies_pcr_record[pcr_index].last_pcr = 0;
			jiffies_pcr_record[pcr_index].last_time = 0;
			feed->type = OTHER_TYPE;
		}

		mutex_unlock(demux->pmutex);
		pr_dbg("%s pid:0x%0x done\n", __func__, pid);
		return 0;
	}

	if (is_temi == 1 && !is_temi_and_pcr) {
		type = OTHER_TYPE;
		format = TEMI_FORMAT;
		feed->type = OTHER_TYPE;
		feed->format = TEMI_FORMAT;

		feed->ts_out_elem = ts_output_find_temi_pcr(sid, pid, NULL, &feed->temi_index);
		pr_dbg("%s %d temi_index=%d\n", __func__, __LINE__, feed->temi_index);
		if (feed->ts_out_elem && feed->temi_index < MAX_PCR_NUM) {
			ret = ts_output_add_temi_pid(feed->ts_out_elem, feed->pid,
					demux->id, &cb_id, &feed->temi_index, TEMI_TYPE);

			ts_output_add_cb(feed->ts_out_elem, out_ts_elem_cb, feed,
						cb_id, format, 0, demux->id);
			feed->cb_id = cb_id;

			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x done\n", __func__, pid);
			return 0;
		}

		feed->ts_out_elem = ts_output_open(sid, demux->id, format, type,
						media_type, output_mode, support_64bits);
		if (!feed->ts_out_elem) {
			dprint("%s open ts output fail\n", __func__);
			mutex_unlock(demux->pmutex);
			return -ENOSPC;
		}

		ret = ts_output_set_mem(feed->ts_out_elem,
						temi_buff_size, sec_level,
						TS_OUTPUT_CHAN_PTS_BUF_SIZE, pts_level);
		if (ret) {
			dprint("%s alloc ts output memory fail\n", __func__);
			ts_output_close(feed->ts_out_elem);
			mutex_unlock(demux->pmutex);
			return ret;
		}

		ret = ts_output_add_temi_pid(feed->ts_out_elem, feed->pid,
					demux->id, &cb_id, &feed->temi_index, TEMI_TYPE);
		pr_dbg("%s %d temi_index=%d\n", __func__, __LINE__, feed->temi_index);
		if (ret) {
			dprint("%s add temi pid fail\n", __func__);
			ts_output_close(feed->ts_out_elem);
			mutex_unlock(demux->pmutex);
			return ret;
		}

		ret = ts_output_add_cb(feed->ts_out_elem, out_ts_elem_cb, feed,
			cb_id, format, 0, demux->id);
		if (ret) {
			dprint("%s add temi call black fail\n", __func__);
			ts_output_remove_pid(feed->ts_out_elem, feed->pid);
			ts_output_close(feed->ts_out_elem);
			mutex_unlock(demux->pmutex);
			return ret;
		}

		feed->cb_id = cb_id;
		mutex_unlock(demux->pmutex);
		pr_dbg("%s pid:0x%0x done\n", __func__, pid);
		return 0;
	}

	if (pes_type == DMX_PES_AUDIO0 ||
	    pes_type == DMX_PES_AUDIO1 ||
	    pes_type == DMX_PES_AUDIO2 || pes_type == DMX_PES_AUDIO3) {
		type = AUDIO_TYPE;
		mem_size = find_adjust_mem_item(demux->id, ES_FORMAT, pid);
		if (mem_size == -1)
			mem_size = audio_buf_size;
		media_type = (filter->params.pes.flags >>
		DMX_AUDIO_FORMAT_BIT) & 0xFF;
	} else if (pes_type == DMX_PES_VIDEO0 ||
		   pes_type == DMX_PES_VIDEO1 ||
		   pes_type == DMX_PES_VIDEO2 || pes_type == DMX_PES_VIDEO3) {
		type = VIDEO_TYPE;
		mem_size = find_adjust_mem_item(demux->id, ES_FORMAT, pid);
		if (mem_size == -1)
			mem_size = video_buf_size;
	} else if (pes_type == DMX_PES_SUBTITLE0 ||
		   pes_type == DMX_PES_SUBTITLE1 ||
		   pes_type == DMX_PES_SUBTITLE2 ||
		   pes_type == DMX_PES_SUBTITLE3) {
		type = SUB_TYPE;
		mem_size = find_adjust_mem_item(demux->id, PES_FORMAT, pid);
		if (mem_size == -1)
			mem_size = pes_buf_size;
		media_type = MEDIA_PES_SUB;
	} else if (pes_type == DMX_PES_TELETEXT0 ||
		   pes_type == DMX_PES_TELETEXT1 ||
		   pes_type == DMX_PES_TELETEXT2 ||
		   pes_type == DMX_PES_TELETEXT3) {
		type = TTX_TYPE;
		mem_size = find_adjust_mem_item(demux->id, PES_FORMAT, pid);
		if (mem_size == -1)
			mem_size = pes_buf_size;
		media_type = MEDIA_PES_SUB;
	} else {
		type = OTHER_TYPE;
		mem_size = find_adjust_mem_item(demux->id, PES_FORMAT, pid);
		if (mem_size == -1)
			mem_size = pes_buf_size;
	}
	if (filter->params.pes.flags & DMX_ES_OUTPUT) {
		format = ES_FORMAT;
		pr_dbg("%s ES_FORMAT\n", __func__);
		if (filter->params.pes.flags & DMX_OUTPUT_RAW_MODE) {
			output_mode = 1;
			pr_dbg("%s DMX_OUTPUT_RAW_MODE\n", __func__);
		}
	} else {
		if (filter->params.pes.output == DMX_OUT_TAP) {
			format = PES_FORMAT;
			pr_dbg("%s PES_FORMAT\n", __func__);
		} else {
			format = DVR_FORMAT;
			mem_size = find_adjust_mem_item(demux->id, DVR_FORMAT, 0);
			if (mem_size == -1)
				mem_size = dvr_buf_size;
			pr_dbg("%s DVR_FORMAT\n", __func__);
		}
	}

	if (dump_type == DMX_DUMP_TS_TYPE) {
		sid = dump_sid;
		format = DVR_FORMAT;
		mem_size = dvr_buf_size;
	}

	if (format == DVR_FORMAT) {
		node = kmalloc(sizeof(*node), GFP_KERNEL);
		if (!node) {
			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x kmalloc fail\n", __func__, pid);
			return -ENOMEM;
		}

		memset(node, 0, sizeof(struct pid_node));
		INIT_LIST_HEAD(&node->node);

		node->feed = ts_feed;
		node->pid = pid;

		list_add_tail(&node->node, &demux->pid_head);
	}

	sec_level = (filter->params.pes.flags >> 10) & 0x7;

	if (demux->source == INPUT_LOCAL_SEC && format != DVR_FORMAT)
		sec_level = local_sec_level;

	feed->type = type;
	feed->format = format;
	pr_dbg("%s sec_level:%d\n", __func__, sec_level);
	if (type != VIDEO_TYPE && sec_level != 0) {
		if (aml_aucpu_strm_get_load_firmware_status() != 0) {
			dprint("load aucpu firmware fail, don't use aucpu\n");
			sec_level = 0;
			pts_level = 0;
		} else {
			pts_level = sec_level;
		}
	} else {
		if (aml_aucpu_strm_get_load_firmware_status() != 0)
			pts_level = 0;
		else
			pts_level = sec_level;
	}

	if (format == DVR_FORMAT) {
		feed->ts_out_elem = ts_output_find_dvr(sid, demux->sec_dvr_size ? 1 : 0);
		if (feed->ts_out_elem) {
			pr_dbg("find same pid elem:0x%lx\n",
			       (unsigned long)(feed->ts_out_elem));
			demux->dvr_ts_output = feed->ts_out_elem;

			if (feed->pid == 0x2000) {
				ts_output_add_pid(feed->ts_out_elem, 0x1fff,
						0, demux->id, &cb_id);
				ts_output_add_pid(feed->ts_out_elem, feed->pid,
						0x1fff, demux->id, &cb_id);
			} else {
				ts_output_add_pid(feed->ts_out_elem, feed->pid,
						0, demux->id, &cb_id);
			}
			ts_output_add_cb(feed->ts_out_elem,
					 out_ts_elem_cb, feed, cb_id,
					 format, 0, demux->id);
			feed->cb_id = cb_id;
			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x done\n", __func__, pid);
			return 0;
		}
	} else if (format == PES_FORMAT) {
		feed->ts_out_elem = ts_output_find_same_pes_pid(sid, pid);
		if (feed->ts_out_elem) {
			pr_dbg("find pes same pid elem:0x%lx\n",
				(unsigned long)(feed->ts_out_elem));
			ts_output_add_cb(feed->ts_out_elem,
				out_ts_elem_cb, feed, demux->id,
				PES_FORMAT, 0, demux->id);
			feed->cb_id = demux->id;
			mutex_unlock(demux->pmutex);
			return 0;
		}
	}

	if (!get_demux_feature(SUPPORT_ES_HEADER_NEED_AUCPU))
		pts_level = 0;

	feed->ts_out_elem = ts_output_open(sid, demux->id, format,
		type, media_type, output_mode, support_64bits);
	if (feed->ts_out_elem) {
		if (format == DVR_FORMAT) {
			demux->dvr_ts_output = feed->ts_out_elem;
		}
		if (demux->sec_dvr_size != 0 && format == DVR_FORMAT) {
			ts_output_set_sec_mem(feed->ts_out_elem,
				demux->sec_dvr_buff, demux->sec_dvr_size);
			sec_level = 1;
		}
		if (sec_level != 0)
			ret = ts_output_set_mem(feed->ts_out_elem,
					mem_size, sec_level,
					TS_OUTPUT_CHAN_PTS_SEC_BUF_SIZE,
					pts_level);
		else
			ret = ts_output_set_mem(feed->ts_out_elem,
					mem_size, sec_level,
					TS_OUTPUT_CHAN_PTS_BUF_SIZE, pts_level);
		if (ret != 0) {
			ts_output_close(feed->ts_out_elem);
			feed->ts_out_elem = NULL;
			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x set mem fail\n", __func__, pid);
			return -ENOMEM;
		}
		if (feed->pid == 0x2000) {
			ret = ts_output_add_pid(feed->ts_out_elem, 0x1fff, 0,
					  demux->id, &cb_id);
			ret = ts_output_add_pid(feed->ts_out_elem, feed->pid, 0x1fff,
					  demux->id, &cb_id);
		} else {
			ret = ts_output_add_pid(feed->ts_out_elem, feed->pid, 0,
					  demux->id, &cb_id);
		}
		if (ret != 0) {
			ts_output_close(feed->ts_out_elem);
			feed->ts_out_elem = NULL;
			mutex_unlock(demux->pmutex);
			pr_dbg("%s pid:0x%0x add pid fail\n", __func__, pid);
			return -EBUSY;
		}
		ts_output_add_cb(feed->ts_out_elem, out_ts_elem_cb, feed,
			cb_id, format, 0, demux->id);
		feed->cb_id = cb_id;
	} else {
		dprint("%s error, no resource\n", __func__);
		mutex_unlock(demux->pmutex);
		return -ENOSPC;
	}

	if (feed->type == VIDEO_TYPE) {
		demux->video_pid = feed->pid;
		demux->reset_init = 0;
	}

	if (feed->type == AUDIO_TYPE) {
		demux->audio_pid = feed->pid;
		demux->reset_init_audio = 0;
	}

	mutex_unlock(demux->pmutex);
	pr_dbg("%s pid:0x%0x done\n", __func__, pid);
	return 0;
}

static int _dmx_ts_feed_start_filtering(struct dmx_ts_feed *ts_feed)
{
	struct sw_demux_ts_feed *feed = (struct sw_demux_ts_feed *)ts_feed;
	struct aml_dmx *demux = (struct aml_dmx *)ts_feed->parent->priv;
//      swdmx_tsfilter_params  tsfp;

	pr_dbg("%s\n", __func__);
	if (mutex_lock_interruptible(demux->pmutex)) {
		dprint("%s line:%d\n", __func__, __LINE__);
		return -ERESTARTSYS;
	}

	if (feed->state != DMX_STATE_READY || feed->type == NONE_TYPE) {
		mutex_unlock(demux->pmutex);
		return -EINVAL;
	}
//      tsfp.pid = feed->pid;
//      swdmx_ts_filter_set_params(feed->tsf, &tsfp);
//      swdmx_ts_filter_add_ts_packet_cb(feed->tsf, _ts_pkt_cb, ts_feed);

//      if (swdmx_ts_filter_enable(feed->tsf) != SWDMX_OK) {
//              mutex_unlock(demux->pmutex);
//              return -EINVAL;
//      }

	ts_feed->is_filtering = 1;
	feed->state = DMX_STATE_GO;
	mutex_unlock(demux->pmutex);

	return 0;
}

static int _dmx_ts_feed_stop_filtering(struct dmx_ts_feed *ts_feed)
{
	struct sw_demux_ts_feed *feed = (struct sw_demux_ts_feed *)ts_feed;
	struct aml_dmx *demux = (struct aml_dmx *)ts_feed->parent->priv;

	pr_dbg("%s\n", __func__);
	mutex_lock(demux->pmutex);

	if (feed->state < DMX_STATE_GO) {
		mutex_unlock(demux->pmutex);
		return -EINVAL;
	}

	ts_feed->is_filtering = 0;
	feed->state = DMX_STATE_ALLOCATED;
	mutex_unlock(demux->pmutex);

	return 0;
}

static int _dmx_section_feed_allocate_filter(struct dmx_section_feed *feed,
					     struct dmx_section_filter **filter)
{
	struct aml_dmx *demux = (struct aml_dmx *)feed->parent->priv;
	struct sw_demux_sec_filter *sec_filter;

	pr_dbg("%s enter\n", __func__);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	sec_filter = _dmx_dmx_sec_filter_alloc((struct sw_demux_sec_feed *)
					       feed);
	if (!sec_filter) {
		mutex_unlock(demux->pmutex);
		return -EBUSY;
	}
	sec_filter->secf = swdmx_demux_alloc_sec_filter(demux->swdmx);
	if (!sec_filter->secf) {
		sec_filter->state = DMX_STATE_FREE;
		mutex_unlock(demux->pmutex);
		return -EBUSY;
	}

	*filter = &sec_filter->section_filter;
	(*filter)->parent = feed;
//      (*filter)->priv = sec_filter;
	mutex_unlock(demux->pmutex);
	pr_dbg("%s exit\n", __func__);
	return 0;
}

static int _dmx_section_feed_set(struct dmx_section_feed *feed,
				 u16 pid, int check_crc)
{
	struct sw_demux_sec_feed *sec_feed = (struct sw_demux_sec_feed *)feed;
	struct aml_dmx *demux = (struct aml_dmx *)feed->parent->priv;

	pr_dbg("%s\n", __func__);

	if (pid >= SWDMX_MAX_PID)
		return -EINVAL;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	sec_feed->pid = pid;
	sec_feed->check_crc = check_crc;
	sec_feed->type = SEC_TYPE;
	sec_feed->state = DMX_STATE_READY;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_section_add_filter(struct sw_demux_sec_feed *sec_feed, int i)
{
	struct swdmx_secfilter_params params;
	struct dmx_section_filter *sec_filter;
	struct dmxdev_filter *filter;

	params.pid = sec_feed->pid;

	sec_filter = (struct dmx_section_filter *)
			&sec_feed->filter[i].section_filter;
	filter = (struct dmxdev_filter *)sec_filter->priv;
	params.crc32 = (filter->params.sec.flags & DMX_CHECK_CRC) ? 1 : 0;

	memmove(&sec_feed->filter[i].section_filter.filter_value[1],
	       &sec_feed->filter[i].section_filter.filter_value[3],
	       SWDMX_SEC_FILTER_LEN - 3);
	memmove(&sec_feed->filter[i].section_filter.filter_mask[1],
	       &sec_feed->filter[i].section_filter.filter_mask[3],
	       SWDMX_SEC_FILTER_LEN - 3);
	memmove(&sec_feed->filter[i].section_filter.filter_mode[1],
	       &sec_feed->filter[i].section_filter.filter_mode[3],
	       SWDMX_SEC_FILTER_LEN - 3);

	_invert_mode(&sec_feed->filter[i].section_filter);

	memcpy(params.value,
	       sec_feed->filter[i].section_filter.filter_value,
	       SWDMX_SEC_FILTER_LEN);
	memcpy(params.mask,
	       sec_feed->filter[i].section_filter.filter_mask,
	       SWDMX_SEC_FILTER_LEN);
	memcpy(params.mode,
	       sec_feed->filter[i].section_filter.filter_mode,
	       SWDMX_SEC_FILTER_LEN);

	if (swdmx_sec_filter_set_params(sec_feed->filter[i].secf,
					&params) != SWDMX_OK)
		return -1;

	swdmx_sec_filter_add_section_cb(sec_feed->filter[i].secf, _sec_cb,
					&sec_feed->filter[i].section_filter);

	pr_dbg("pid:0x%0x, i:%d, crc:%d\n", params.pid, i, params.crc32);
	if (swdmx_sec_filter_enable(sec_feed->filter[i].secf) != SWDMX_OK)
		return -1;
	return 0;
}

static int _dmx_section_feed_start_filtering(struct dmx_section_feed *feed)
{
	struct sw_demux_sec_feed *sec_feed = (struct sw_demux_sec_feed *)feed;
	struct aml_dmx *demux = (struct aml_dmx *)feed->parent->priv;
	int i = 0;
	int start_flag = 0;
	struct dmx_section_filter *sec_filter;
	struct dmxdev_filter *filter;
	int sec_level = 0;
	int sid = 0;
	int mem_size = 0;
	int cb_id = 0;
	int ret = 0;

	pr_dbg("%s dmx id:%d pid:0x%0x\n", __func__, demux->id, sec_feed->pid);
	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (feed->is_filtering) {
		mutex_unlock(demux->pmutex);
		return -EBUSY;
	}
	for (i = 0; i < MAX_FILTER_PER_SEC_FEED; i++) {
		if (sec_feed->filter[i].state == DMX_STATE_ALLOCATED) {
			if (_dmx_section_add_filter(sec_feed, i) != 0)
				continue;

			sec_feed->filter[i].state = DMX_STATE_GO;
			start_flag = 1;
		} else if (sec_feed->filter[i].state == DMX_STATE_READY) {
			if (swdmx_sec_filter_enable(sec_feed->filter[i].secf) !=
			    SWDMX_OK)
				continue;

			sec_feed->filter[i].state = DMX_STATE_GO;
			start_flag = 1;
		}
	}
	if (start_flag != 1) {
		dprint("%s fail\n", __func__);
		mutex_unlock(demux->pmutex);
		return -EBUSY;
	}

	sec_feed->state = DMX_STATE_GO;

	feed->is_filtering = 1;

	if (sec_feed->sec_out_elem) {
		pr_dbg("%s same pid has pid filter\n", __func__);
		mutex_unlock(demux->pmutex);
		return 0;
	}
	/*after clear dmx cache, it should recovery*/
	recovery_dmx_input(demux);

	sid = demux->sid;

	if (get_dvb_loop_tsn()) {
		sid = sid >= 32 ? sid : (sid + 32);
		pr_dbg("%s tsn out loop, sid:%d\n", __func__, sid);
	}

	if (sec_feed->sec_out_elem)
		pr_dbg("pid elem:0x%lx exist\n",
		       (unsigned long)(sec_feed->sec_out_elem));

	sec_feed->sec_out_elem = ts_output_find_same_section_pid(sid,
		sec_feed->pid);
	if (sec_feed->sec_out_elem) {
		pr_dbg("find same pid elem:0x%lx\n",
		       (unsigned long)(sec_feed->sec_out_elem));
		ts_output_add_cb(sec_feed->sec_out_elem,
				 _ts_out_sec_cb, sec_feed, demux->id,
				 SECTION_FORMAT, 1, demux->id);
		mutex_unlock(demux->pmutex);
		return 0;
	}
	/*find the section filter flags for sec_level*/
	for (i = 0; i < sec_feed->sec_filter_num; i++) {
		if (sec_feed->filter[i].state != DMX_STATE_FREE) {
			sec_filter = (struct dmx_section_filter *)
			&sec_feed->filter[i].section_filter;
			filter = (struct dmxdev_filter *)sec_filter->priv;

			sec_level = (filter->params.sec.flags >> 10) & 0x7;
			break;
		}
	}

	if (demux->source == INPUT_LOCAL_SEC)
		sec_level = local_sec_level;

	if (sec_level != 0) {
		if (aml_aucpu_strm_get_load_firmware_status() != 0) {
			dprint("load aucpu firmware fail, don't use aucpu\n");
			sec_level = 0;
		}
	}
	sec_feed->sec_out_elem = ts_output_open(sid, demux->id,
		SECTION_FORMAT, SEC_TYPE, MEDIA_TS_SYS, 0, 0);
	if (sec_feed->sec_out_elem) {
		mem_size = find_adjust_mem_item(demux->id, SECTION_FORMAT, sec_feed->pid);
		if (mem_size == -1)
			mem_size = sec_buf_size;
		ret = ts_output_set_mem(sec_feed->sec_out_elem,
				mem_size, sec_level, 0, 0);
		if (ret != 0) {
			ts_output_close(sec_feed->sec_out_elem);
			sec_feed->sec_out_elem = NULL;
			mutex_unlock(demux->pmutex);
			pr_dbg("%s dmx id:%d pid:0x%0x set mem fail\n",
				__func__, demux->id, sec_feed->pid);
			return -ENOMEM;
		}
		ret = ts_output_add_pid(sec_feed->sec_out_elem, sec_feed->pid, 0,
				  demux->id, &cb_id);
		if (ret != 0) {
			ts_output_close(sec_feed->sec_out_elem);
			sec_feed->sec_out_elem = NULL;
			mutex_unlock(demux->pmutex);
			pr_dbg("%s dmx id:%d pid:0x%0x add pid fail\n",
				__func__, demux->id, sec_feed->pid);
			return -EBUSY;
		}
		ts_output_add_cb(sec_feed->sec_out_elem,
				 _ts_out_sec_cb, sec_feed, cb_id,
				 SECTION_FORMAT, 1, demux->id);
	} else {
		dprint("%s error, no resource\n", __func__);
		mutex_unlock(demux->pmutex);
		return -ENOSPC;
	}
	pr_dbg("sec_out_elem:0x%lx\n", (unsigned long)(sec_feed->sec_out_elem));
	mutex_unlock(demux->pmutex);
	pr_dbg("%s dmx id:%d pid:0x%0x done\n", __func__, demux->id, sec_feed->pid);
	return 0;
}

static int _dmx_section_feed_stop_filtering(struct dmx_section_feed *feed)
{
	struct sw_demux_sec_feed *sec_feed = (struct sw_demux_sec_feed *)feed;
	struct aml_dmx *demux = (struct aml_dmx *)feed->parent->priv;
	int i = 0;
	int start_flag = 0;

	pr_dbg("%s dmx id:%d\n", __func__, demux->id);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (feed->is_filtering == 0) {
		mutex_unlock(demux->pmutex);
		return -EINVAL;
	}
	for (i = 0; i < MAX_FILTER_PER_SEC_FEED; i++) {
		if (sec_feed->filter[i].state == DMX_STATE_GO) {
			if (swdmx_sec_filter_disable(sec_feed->filter[i].secf)
			    != SWDMX_OK)
				continue;

			sec_feed->filter[i].state = DMX_STATE_READY;
			start_flag = 1;
		}
	}
	if (start_flag != 1) {
		dprint("%s no found start filter\n", __func__);
		mutex_unlock(demux->pmutex);
		return 0;
	}

	feed->is_filtering = 0;
	mutex_unlock(demux->pmutex);

	return 0;
}

static int _dmx_section_feed_release_filter(struct dmx_section_feed *feed,
					    struct dmx_section_filter *filter)
{
	struct sw_demux_sec_feed *sec_feed = (struct sw_demux_sec_feed *)feed;
	struct aml_dmx *demux = (struct aml_dmx *)feed->parent->priv;
	int i = 0;

	pr_dbg("%s dmx id:%d\n", __func__, demux->id);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (sec_feed->type != SEC_TYPE) {
		mutex_unlock(demux->pmutex);
		return -EINVAL;
	}
	for (i = 0; i < MAX_FILTER_PER_SEC_FEED; i++) {
		if (sec_feed->filter[i].state != DMX_STATE_FREE &&
		    &sec_feed->filter[i].section_filter == filter) {
			swdmx_sec_filter_free(sec_feed->filter[i].secf);
			sec_feed->filter[i].secf = NULL;
			memset(filter, 0, sizeof(struct dmx_section_filter));
			sec_feed->filter[i].state = DMX_STATE_FREE;
			break;
		}
	}

	mutex_unlock(demux->pmutex);

	return 0;
}

int check_dmx_filter_buff(struct dmx_ts_feed *feed, int req_len)
{
	struct dmxdev_filter *dmxdevfilter = feed->priv;
	ssize_t free;
	struct dvb_ringbuffer *buffer;

	if (!dmxdevfilter)
		return 0;
	spin_lock(&dmxdevfilter->dev->lock);
	if (dmxdevfilter->params.pes.output == DMX_OUT_DECODER) {
		spin_unlock(&dmxdevfilter->dev->lock);
		return 0;
	}

	if (dmxdevfilter->params.pes.output == DMX_OUT_TAP ||
		dmxdevfilter->params.pes.output == DMX_OUT_TSDEMUX_TAP)
		buffer = &dmxdevfilter->buffer;
	else
		buffer = &dmxdevfilter->dev->dvr_buffer;
	if (buffer->error) {
		spin_unlock(&dmxdevfilter->dev->lock);
		return 0;
	}
	free = dvb_ringbuffer_free(buffer);
	if (req_len > free) {
		pr_info("dvb-core: buffer isn't enough\n");
		spin_unlock(&dmxdevfilter->dev->lock);
		return 1;
	}
	spin_unlock(&dmxdevfilter->dev->lock);
	return 0;
}

static void dvr_filter_pid(const int pid, struct aml_dmx *demux,
							int req_len,  int *req_ret, u8 *p)
{
	struct swdmx_ts_parser *tsp = demux->tsp;
	struct pid_node *pos2 = NULL;
	struct pid_node *node_pid = NULL;

	list_for_each_entry_safe(node_pid, pos2, &demux->pid_head, node) {
		if ((node_pid->pid == pid || node_pid->pid == 0x2000) && node_pid->feed &&
				 ((struct sw_demux_ts_feed *)node_pid->feed)->ts_cb) {
			/*if found dvb-core buff isn't enough, return*/
			if (req_len && req_ret) {
				*req_ret = check_dmx_filter_buff(node_pid->feed,
										tsp->packet_size);
				if (*req_ret == 1)
					return;
			}
			((struct sw_demux_ts_feed *)node_pid->feed)->
								ts_cb(p, tsp->packet_size,
								NULL, 0, node_pid->feed, NULL);
			break;
		}
	}
}

static int out_ts_elem_cb(struct out_elem *pout, char *buf,
			  int count, void *udata, int req_len, int *req_ret)
{
	struct dmx_ts_feed *source_feed = (struct dmx_ts_feed *)udata;
	struct sw_demux_ts_feed *ts_feed = (struct sw_demux_ts_feed *)udata;
	struct aml_dmx *demux = NULL;
	struct swdmx_ts_parser *tsp = NULL;
	int sec_level = 0;
	struct dmxdev_filter *filter = NULL;
	u8 *p = buf;
	int left = count;
	int pid = 0;

	if (!ts_feed ||
		!ts_feed->ts_feed.parent ||
		!source_feed)
		return 0;

	demux = (struct aml_dmx *)ts_feed->ts_feed.parent->priv;
	tsp = demux->tsp;
	filter = source_feed->priv;
	if (ts_feed->state != DMX_STATE_GO)
		return 0;

	sec_level = (filter->params.pes.flags >> 10) & 0x7;
	if (ts_feed->format == DVR_FORMAT && !sec_level) {
		while (left >= tsp->packet_size) {
			if (*p == 0x47) {
				pid = ((p[1] & 0x1f) << 8) | p[2];
				dvr_filter_pid(pid, demux, req_len, req_ret, p);
				if (req_ret && *req_ret == 1)
					return 0;
				p += tsp->packet_size;
				left -= tsp->packet_size;
			} else {
				p++;
				left--;
			}
		}
		return count - left;

	} else {
			/*if found dvb-core buff isn't enough, return*/
		if (req_len && req_ret) {
			*req_ret = check_dmx_filter_buff(source_feed, req_len);
			if (*req_ret == 1)
				return 0;
		}

		if (ts_feed->ts_cb)
			ts_feed->ts_cb(buf, count, NULL, 0, source_feed, NULL);

		return count;
	}
}

static int _dmx_allocate_ts_feed(struct dmx_demux *dmx,
				 struct dmx_ts_feed **ts_feed,
				 dmx_ts_cb callback)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct sw_demux_ts_feed *feed;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	feed = _dmx_ts_feed_alloc(demux);
	if (!feed) {
		mutex_unlock(demux->pmutex);
		dprint("%s alloc fail\n", __func__);
		return -EBUSY;
	}

	feed->type = NONE_TYPE;
	feed->ts_cb = callback;
	feed->ts_out_elem = NULL;
	feed->pes_type = -1;
	feed->pid = -1;

	(*ts_feed) = &feed->ts_feed;
	(*ts_feed)->parent = dmx;
//      (*ts_feed)->priv = feed;
	(*ts_feed)->is_filtering = 0;
	(*ts_feed)->start_filtering = _dmx_ts_feed_start_filtering;
	(*ts_feed)->stop_filtering = _dmx_ts_feed_stop_filtering;
	(*ts_feed)->set = _dmx_ts_feed_set;
	demux->used_feed_num++;

	if (advb->ts_clone) {
		if (demux->used_feed_num == 1) {
			_dmx_alloc_input(demux);
			ts_clone_connect(demux->id, demux->hw_source, demux->sc2_input);
		}
	}

	mutex_unlock(demux->pmutex);

	return 0;
}

static int _dmx_release_ts_feed(struct dmx_demux *dmx,
				struct dmx_ts_feed *ts_feed)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct sw_demux_ts_feed *feed;
	int sid;
	int pcr_num = 0;
	int pcr_index = 0;
	int ret = 0;
	struct pid_node *entry = NULL;
	struct pid_node *tmp = NULL;
	struct aml_dvb *advb = aml_get_dvb_device();
	struct sw_demux_ts_feed *ts_entry = NULL;
	struct sw_demux_ts_feed *ts_tmp = NULL;

	if (!ts_feed)
		return 0;

	feed = (struct sw_demux_ts_feed *)ts_feed;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	pr_dbg("%s dmx id:%d pid:0x%0x\n", __func__, demux->id, feed->pid);

	if (feed->pes_type >= DMX_DUMP_DVR_TYPE) {
		if (feed->pes_type == DMX_DUMP_INPUT_TYPE) {
			SC2_add_dump_cb(&feed->dump->node, NULL);
			kfree(feed->dump);
			feed->dump = NULL;
		} else {
			ts_output_add_dump_cb(&feed->dump->node, feed->pes_type, NULL);
			kfree(feed->dump);
			feed->dump = NULL;
		}

		feed->state = DMX_STATE_FREE;

		mutex_unlock(demux->pmutex);
		return 0;
	}

	if (feed->type == VIDEO_TYPE) {
		demux->video_pid = -1;
		demux->reset_init = -1;
	}

	if (feed->type == AUDIO_TYPE) {
		demux->audio_pid = -1;
		demux->reset_init_audio = -1;
	}

	list_for_each_entry_safe(entry, tmp, &demux->pid_head, node) {
		if (feed->format == DVR_FORMAT && entry->pid == feed->pid) {
			list_del(&entry->node);
			kfree(entry);
		}
	}

	if (feed->ts_out_elem) {
		pr_dbg("%s pid:%d\n", __func__, feed->pid);
		if (feed->format == TEMI_FORMAT) {
			ts_output_add_remove_temi_pid(feed->ts_out_elem, feed->temi_index);
			feed->temi_index = -1;
		} else {
			ts_output_remove_pid(feed->ts_out_elem, feed->pid);
		}

		ts_output_remove_cb(feed->ts_out_elem,
				out_ts_elem_cb, feed, feed->cb_id, 0);
		if (feed->format == DVR_FORMAT) {
			if (feed->pid == 0x2000)
				ts_output_remove_pid(feed->ts_out_elem, 0x1fff);
			ret = ts_output_close(feed->ts_out_elem);
			if (ret == 0) {
				demux->dvr_ts_output = NULL;
				demux->sec_dvr_size = 0;
			}
		} else {
			ts_output_close(feed->ts_out_elem);
		}
	}

	switch (feed->pes_type) {
	case DMX_PES_PCR0:
	case DMX_PES_PCR1:
	case DMX_PES_PCR2:
	case DMX_PES_PCR3:
		sid = demux->sid;

		if (feed->pes_type == DMX_PES_PCR0)
			pcr_num = 0;
		else if (feed->pes_type == DMX_PES_PCR1)
			pcr_num = 1;
		else if (feed->pes_type == DMX_PES_PCR2)
			pcr_num = 2;
		else
			pcr_num = 3;

		pr_dbg("%s %d dmx_id=%d pcr_index=%d\n", __func__, __LINE__, demux->id,
								demux->pcr_index[pcr_num]);
		pcr_index = demux->pcr_index[pcr_num];
		if (pcr_index >= 0 && pcr_index < MAX_PCR_NUM) {
			ts_output_free_pcr_temi_entry(pcr_index, PCR_TYPE);
			ts_output_set_pcr(sid, pcr_index, -1);
			jiffies_pcr_record[pcr_index].last_pcr = 0;
			jiffies_pcr_record[pcr_index].last_time = 0;
			demux->pcr_index[pcr_num] = 0xffff;
		}
		break;
	default:
		break;
	}

	feed->state = DMX_STATE_FREE;
	feed->ts_out_elem = NULL;
	demux->used_feed_num--;

	list_for_each_entry_safe(ts_entry, ts_tmp, &demux->ts_feed_list, node) {
		if (ts_entry == feed) {
			list_del(&ts_entry->node);
			kfree(ts_entry);
		}
	}

	if (advb->ts_clone) {
		if (demux->used_feed_num == 0)
			ts_clone_disconnect(demux->id, demux->hw_source, demux->sc2_input);
	}
	if (!demux->used_feed_num)
		trigger_cache_clear_timer();

	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_allocate_section_feed(struct dmx_demux *dmx,
				      struct dmx_section_feed **feed,
				      dmx_section_cb callback)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct sw_demux_sec_feed *sec_feed;
	struct aml_dvb *advb = aml_get_dvb_device();
	int i;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	sec_feed = _dmx_section_feed_alloc(demux);
	if (!sec_feed) {
		mutex_unlock(demux->pmutex);
		return -EBUSY;
	}

	sec_feed->sec_filter_num = MAX_FILTER_PER_SEC_FEED;
	sec_feed->filter = vmalloc(sizeof(*sec_feed->filter) *
				   sec_feed->sec_filter_num);
	if (!sec_feed->filter) {
		sec_feed->state = DMX_STATE_FREE;
		mutex_unlock(demux->pmutex);
		return -EBUSY;
	}
	for (i = 0; i < sec_feed->sec_filter_num; i++)
		sec_feed->filter[i].state = DMX_STATE_FREE;

	sec_feed->sec_cb = callback;
	sec_feed->type = SEC_TYPE;

	(*feed) = &sec_feed->sec_feed;
	(*feed)->parent = dmx;
//      (*feed)->priv = sec_feed;
	(*feed)->is_filtering = 0;

	(*feed)->set = _dmx_section_feed_set;
	(*feed)->allocate_filter = _dmx_section_feed_allocate_filter;
	(*feed)->start_filtering = _dmx_section_feed_start_filtering;
	(*feed)->stop_filtering = _dmx_section_feed_stop_filtering;
	(*feed)->release_filter = _dmx_section_feed_release_filter;

	sec_feed->sec_out_elem = NULL;
	demux->used_feed_num++;

	if (advb->ts_clone) {
		if (demux->used_feed_num == 1) {
			_dmx_alloc_input(demux);
			ts_clone_connect(demux->id, demux->hw_source, demux->sc2_input);
		}
	}

	pr_dbg("%s\n", __func__);

	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_release_section_feed(struct dmx_demux *dmx,
				     struct dmx_section_feed *feed)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct sw_demux_sec_feed *sec_feed;
	struct aml_dvb *advb = aml_get_dvb_device();
	struct sw_demux_sec_feed *entry = NULL;
	struct sw_demux_sec_feed *tmp = NULL;

	sec_feed = (struct sw_demux_sec_feed *)feed;

	pr_dbg("%s pid:%d\n", __func__, sec_feed->pid);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (sec_feed->sec_out_elem) {
		ts_output_remove_pid(sec_feed->sec_out_elem, sec_feed->pid);
		ts_output_remove_cb(sec_feed->sec_out_elem, _ts_out_sec_cb,
				    sec_feed, sec_feed->cb_id, 1);
		ts_output_close(sec_feed->sec_out_elem);
	}

	sec_feed->state = DMX_STATE_FREE;
	sec_feed->sec_out_elem = NULL;

	if (sec_feed->filter)
		vfree(sec_feed->filter);

	list_for_each_entry_safe(entry, tmp, &demux->section_feed_list, node) {
		if (entry == sec_feed) {
			list_del(&entry->node);
			kfree(entry);
		}
	}

	demux->used_feed_num--;
	if (advb->ts_clone) {
		if (demux->used_feed_num == 0)
			ts_clone_disconnect(demux->id, demux->hw_source, demux->sc2_input);
	}

	if (!demux->used_feed_num)
		trigger_cache_clear_timer();

	mutex_unlock(demux->pmutex);
	pr_dbg("%s\n", __func__);
	return 0;
}

static int _dmx_add_frontend(struct dmx_demux *dmx,
			     struct dmx_frontend *frontend)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct list_head *head = &demux->frontend_list;

	list_add(&frontend->connectivity_list, head);

	return 0;
}

static int _dmx_remove_frontend(struct dmx_demux *dmx,
				struct dmx_frontend *frontend)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct list_head *pos, *n, *head = &demux->frontend_list;

	list_for_each_safe(pos, n, head) {
		if (DMX_FE_ENTRY(pos) == frontend) {
			list_del(pos);
			return 0;
		}
	}

	return -ENODEV;
}

static struct list_head *_dmx_get_frontends(struct dmx_demux *dmx)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

	if (list_empty(&demux->frontend_list))
		return NULL;

	return &demux->frontend_list;
}

static int _dmx_connect_frontend(struct dmx_demux *dmx,
				 struct dmx_frontend *frontend)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

	mutex_lock(demux->pmutex);

	if (dmx->frontend) {
		mutex_unlock(demux->pmutex);
		return -EINVAL;
	}
	demux->last_len = 0;
	dmx->frontend = frontend;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_disconnect_frontend(struct dmx_demux *dmx)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

	mutex_lock(demux->pmutex);

	dmx->frontend = NULL;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_get_pes_pids(struct dmx_demux *dmx, u16 *pids)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

	memcpy(pids, demux->pids, 5 * sizeof(u16));
	return 0;
}

int dmx_get_pcr(struct dmx_demux *dmx, unsigned int num, u64 *pcr)
{
	int ret = 0;
	int pcr_index = 0;
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

//      mutex_lock(demux->pmutex);
	if (num >= EACH_DMX_MAX_PCR_NUM) {
//              mutex_unlock(demux->pmutex);
		dprint("dmx id:%d, num:%d invalid\n", demux->id, num);
		return 0;
	}
	pcr_index = demux->pcr_index[num];
	if (pcr_index < 0 || pcr_index > MAX_PCR_NUM) {
//              mutex_unlock(demux->pmutex);
//		dprint("invalid pcr index:%d\n", pcr_index);
		return -1;
	}
	ret = ts_output_get_pcr(pcr_index, pcr);
	if (ret != 0) {
//              mutex_unlock(demux->pmutex);
		return -1;
	}
//      mutex_unlock(demux->pmutex);
	return 0;
}

int dmx_get_stc(struct dmx_demux *dmx, unsigned int num,
		u64 *stc, unsigned int *base)
{
	int ret = 0;
	u64 jiffes_90K = 0;
	u64 cur_pcr = 0;
	int pcr_diff = 0;
	int jiffes_diff = 0;
	int pcr_index = 0;
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

	mutex_lock(demux->pmutex);
//      pr_dbg("%s num:%d\n", __func__, num);
	*base = 1;
	jiffes_90K = jiffies_to_msecs(get_jiffies_64()) * 90;
	if (num >= EACH_DMX_MAX_PCR_NUM) {
		*stc = jiffes_90K;
		mutex_unlock(demux->pmutex);
		dprint("dmx id:%d, num:%d invalid\n", demux->id, num);
		return 0;
	}
	pcr_index = demux->pcr_index[num];
	if (pcr_index < 0 || pcr_index > MAX_PCR_NUM) {
		*stc = jiffes_90K;
		mutex_unlock(demux->pmutex);
		dprint("invalid pcr index:%d\n", pcr_index);
		return 0;
	}
	ret = ts_output_get_pcr(pcr_index, &cur_pcr);
//      pr_dbg("%s pcr:0x%llx, jiffes_90K:0x%llx\n",
//              __func__, cur_pcr, jiffes_90K);
	if (ret != 0) {
		*stc = jiffes_90K;
	} else {
//      pr_dbg("pcr %d last pcr:0x%llx, last time:0x%llx\n",
//              pcr_index, jiffies_pcr_record[pcr_index].last_pcr,
//              jiffies_pcr_record[pcr_index].last_time);
		if (jiffies_pcr_record[pcr_index].last_pcr == 0) {
			*stc = jiffes_90K;
			jiffies_pcr_record[pcr_index].last_pcr = cur_pcr;
			jiffies_pcr_record[pcr_index].last_time = jiffes_90K;
		} else {
			pcr_diff = cur_pcr -
			    jiffies_pcr_record[pcr_index].last_pcr;
			jiffes_diff = jiffes_90K -
			    jiffies_pcr_record[pcr_index].last_time;
//                      pr_dbg("pcr diff:0x%x, jiffes_diff:0x%x\n",
//                                      pcr_diff, jiffes_diff);
			if (jiffes_diff && (abs(pcr_diff) / jiffes_diff
					    > MAX_PCR_DIFF)) {
				jiffies_pcr_record[pcr_index].last_pcr =
				    cur_pcr;
				jiffies_pcr_record[pcr_index].last_time =
				    jiffes_90K;
				*stc = jiffes_90K;
			} else {
				if (jiffes_diff)
					*stc =
					    jiffies_pcr_record
					    [pcr_index].last_time +
					    pcr_diff / jiffes_diff *
					    jiffes_diff;
				else
					*stc = jiffes_90K;

				jiffies_pcr_record[pcr_index].last_pcr =
				    cur_pcr;
				jiffies_pcr_record[pcr_index].last_time =
				    jiffes_90K;
			}
		}
		pr_dbg("pcr %d last pcr:0x%llx, last time:0x%llx\n",
		       pcr_index, jiffies_pcr_record[pcr_index].last_pcr,
		       jiffies_pcr_record[pcr_index].last_time);
	}
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_set_input(struct dmx_demux *demux, int source)
{
	struct aml_dvb *advb = aml_get_dvb_device();
	struct aml_dmx *pdmx = (struct aml_dmx *)demux->priv;

	pr_dbg("%s local:%d, input:%d\n", __func__, pdmx->source, source);
//      if (pdmx->source == source)
//              return 0;
	if (mutex_lock_interruptible(pdmx->pmutex))
		return -ERESTARTSYS;
	if (source == INPUT_LOCAL || source == INPUT_LOCAL_SEC) {
		pr_dbg("%s local:%d\n", __func__, source);
	} else {
		pr_dbg("%s remote\n", __func__);
		if (advb->ts_clone == 0 && pdmx->sc2_input) {
			_dmx_free_input_id(pdmx->sc2_input->id);
			ts_input_close(pdmx->sc2_input);
			pdmx->sc2_input = NULL;
		}
	}
	pdmx->source = source;
	mutex_unlock(pdmx->pmutex);
	return 0;
}

int _dmx_get_ts_mem_info(struct dmx_demux *dmx,
			 void *v_feed, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct sw_demux_ts_feed *ts_feed = (struct sw_demux_ts_feed *)v_feed;
	struct dmx_mem_info *info = v_info;
	u64 dmx_buf_phy_start = 0;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;
	if (ts_feed && ts_feed->ts_out_elem) {
		ts_output_get_mem_info(ts_feed->ts_out_elem,
				       &info->dmx_total_size,
				       &dmx_buf_phy_start,
				       &info->dmx_free_size, &info->wp_offset,
				       &info->newest_pts);
		info->dmx_buf_phy_start = (u32)dmx_buf_phy_start;
	}
	mutex_unlock(demux->pmutex);
	return 0;
}

int _dmx_get_sec_mem_info(struct dmx_demux *dmx,
			  void *v_feed,
			  void *v_info)
{
	struct sw_demux_sec_feed *sec_feed;
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_mem_info *info = v_info;
	u64 dmx_buf_phy_start = 0;

	sec_feed = (struct sw_demux_sec_feed *)v_feed;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (sec_feed && sec_feed->sec_out_elem) {
		ts_output_get_mem_info(sec_feed->sec_out_elem,
				       &info->dmx_total_size,
				       &dmx_buf_phy_start,
				       &info->dmx_free_size, &info->wp_offset,
				       &info->newest_pts);
		info->dmx_buf_phy_start = (u32)dmx_buf_phy_start;
	}
	mutex_unlock(demux->pmutex);
	return 0;
}

int _dmx_get_mem_info(struct dmx_demux *dmx, void *v_info)
{
	struct filter_mem_info *pinfo;
	struct dmx_filter_mem_info *info = v_info;
	struct filter_mem_info_64bits *pinfo_64bits;
	struct dmx_filter_mem_info_64bits *pdmxinfo_64bits;
	int ret = 0;
	int i = 0;

	pdmxinfo_64bits = kmalloc(sizeof(*pdmxinfo_64bits), GFP_KERNEL);
	if (!pdmxinfo_64bits)
		return -ENOMEM;

	ret = _dmx_get_mem_info_64bits(dmx, pdmxinfo_64bits);
	if (!ret) {
		info->filter_num = pdmxinfo_64bits->filter_num;
		for (i = 0; i < 40; i++) {
			pinfo = &info->info[i];
			pinfo_64bits = &pdmxinfo_64bits->info[i];
			pinfo->type = pinfo_64bits->type;
			pinfo->pid = pinfo_64bits->pid;
			pinfo->filter_info.dmx_total_size =
				pinfo_64bits->filter_info.dmx_total_size;
			pinfo->filter_info.dmx_buf_phy_start =
				(u32)pinfo_64bits->filter_info.dmx_buf_phy_start;
			pinfo->filter_info.dmx_free_size =
				pinfo_64bits->filter_info.dmx_free_size;
			pinfo->filter_info.dvb_core_total_size =
				pinfo_64bits->filter_info.dvb_core_total_size;
			pinfo->filter_info.dvb_core_free_size =
				pinfo_64bits->filter_info.dvb_core_free_size;
			pinfo->filter_info.wp_offset =
				pinfo_64bits->filter_info.wp_offset;
			pinfo->filter_info.newest_pts =
				pinfo_64bits->filter_info.newest_pts;
		}
	}
	kfree(pdmxinfo_64bits);
	return ret;
}

static int _dmx_set_hw_source(struct dmx_demux *dmx, int hw_source)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct aml_dvb *advb = aml_get_dvb_device();

	pr_dbg("%s dmx%d source:%d\n", __func__, demux->id, hw_source);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (advb->ts_clone) {
		_dmx_set_hw_source_ts_clone(dmx, hw_source);
		if (demux->sc2_input && demux->sid != demux->sc2_input->id) {
			demux->sid = demux->sc2_input->id;
			dsc_set_sid(demux->id, demux->sid);
			ts_output_update_filter(demux->id, demux->sid);
		}
		mutex_unlock(demux->pmutex);
		return 0;
	}

	if (hw_source >= DMA_0 && hw_source <= DMA_7) {
		if (demux->hw_source != hw_source) {
			demux->sid = hw_source - DMA_0;
			ts_output_update_filter(demux->id, demux->sid);
			dsc_set_sid(demux->id, demux->sid);
		}
		advb->tsn_flag &= (~(1 << demux->id));
		if (!advb->tsn_flag)
			tsn_set_double_out(0);
	} else if (hw_source >= FRONTEND_TS0 && hw_source <= FRONTEND_TS7) {
		if (demux->hw_source != hw_source) {
			demux->ts_index = hw_source - FRONTEND_TS0;
			if (advb->ts[demux->ts_index].ts_sid != -1 &&
				advb->ts[demux->ts_index].ts_sid != demux->sid) {
				demux->sid = advb->ts[demux->ts_index].ts_sid;
				ts_output_update_filter(demux->id, demux->sid);
				dsc_set_sid(demux->id, demux->sid);
			}
			advb->tsn_flag &= (~(1 << demux->id));
			if (!advb->tsn_flag)
				tsn_set_double_out(0);
		}
	} else if (hw_source >= DMA_0_1 && hw_source <= DMA_7_1) {
		if (demux->hw_source != hw_source) {
			demux->sid = hw_source - DMA_0_1 + 0x20;
			ts_output_update_filter(demux->id, demux->sid);
			dsc_set_sid(demux->id, hw_source - DMA_0_1);
		}
		advb->tsn_flag |= (1 << demux->id);
		tsn_set_double_out(1);
	} else if (hw_source >= FRONTEND_TS0_1 && hw_source <= FRONTEND_TS7_1) {
		if (demux->hw_source != hw_source) {
			demux->ts_index = hw_source - FRONTEND_TS0_1;
			if (advb->ts[demux->ts_index].ts_sid != -1) {
				if (demux->sid !=
					(advb->ts[demux->ts_index].ts_sid ^ 0x20)) {
					demux->sid =
						advb->ts[demux->ts_index].ts_sid ^ 0x20;
					ts_output_update_filter(demux->id, demux->sid);
				}
				if (advb->dsc[demux->id]->sid !=
					advb->ts[demux->ts_index].ts_sid)
					dsc_set_sid(demux->id, advb->ts[demux->ts_index].ts_sid);
			}
			advb->tsn_flag |= (1 << demux->id);
			tsn_set_double_out(1);
		}
	}
	demux->hw_source = hw_source;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_get_hw_source(struct dmx_demux *dmx, int *hw_source)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;

	pr_dbg("%s dmx%d\n", __func__, demux->id);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	*hw_source = demux->hw_source;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_set_sec_mem(struct dmx_demux *dmx, void *v_sec_mem)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_sec_mem *sec_mem = v_sec_mem;

	pr_dbg("%s dmx%d\n", __func__, demux->id);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	demux->sec_dvr_buff = (u64)sec_mem->buff;
	demux->sec_dvr_size = sec_mem->size;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_get_dvr_mem(struct dmx_demux *dmx,
			void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	unsigned int total_mem = 0;
	u64 buf_phy_start = 0;
	unsigned int free_mem = 0;
	unsigned int wp_offset = 0;
	struct dvr_mem_info *info = v_info;

	pr_dbg("%s dmx%d\n", __func__, demux->id);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;
	if (demux->dvr_ts_output)
		ts_output_get_mem_info(demux->dvr_ts_output,
			   &total_mem,
			   &buf_phy_start,
			   &free_mem, &wp_offset, NULL);

	info->wp_offset = wp_offset;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_remap_pid(struct dmx_demux *dmx, u16 pids[2])
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	int pid = (short)pids[0];
	int pid_new = (short)pids[1];
	unsigned int sid;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	sid = demux->sid;

	ts_output_remap_pid(sid, pid, pid_new);

	mutex_unlock(demux->pmutex);

	return 0;
}

static int _dmx_decode_info(struct dmx_demux *dmx, void *v_info)
{
	struct decoder_mem_info *info = v_info;
	struct decoder_mem_info_64bits info_64bits;

	info_64bits.rp_phy = (u64)info->rp_phy;
	return _dmx_decode_info_64bits(dmx, &info_64bits);
}

static int _dmx_set_command(struct dmx_demux *dmx, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_set_command_info *info = v_info;
	int ret = 0;
	int format;
	int pid;
	int mem_size;
	unsigned int chan_id;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (info->command == DMX_CLEAR_CACHE) {
		free_all_dmx_input();
		ret = cache_clear();
		if (ret != 0)
			ret = -EFAULT;
	} else if (info->command == DMX_FILTER_HW_MEM_SIZE) {
		format = (info->reserved0 >> 16) & 0xffff;
		pid = info->reserved0 & 0xffff;
		mem_size = info->reserved1;

		if (mem_size == 0) {
			if (format == DVR_FORMAT)
				ret = del_adjust_mem_item(demux->id, DVR_FORMAT, 0);
			else
				ret = del_adjust_mem_item(demux->id, format, pid);
		} else {
			ret = add_adjust_mem_item(demux->id, format, pid, mem_size);
		}
		pr_dbg("%s dmx%d HW_MEM_SIZE, pid:%d, mem size:0x%0x ret:%d\n",
			__func__, demux->id, pid, mem_size, ret);
	} else if (info->command == DMX_FILTER_KEY_READY) {
		chan_id = info->reserved0;
		ts_output_cas_dsc_add(demux->id, chan_id, -1, 1);
	} else {
		pr_dbg("%s dmx%d fail\n",
			__func__, demux->id);
		ret = -EINVAL;
	}
	mutex_unlock(demux->pmutex);
	return ret;
}

static int _dmx_get_dma_buf_fd(struct dmx_demux *dmx, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_dma_buf_info *info = v_info;
	int res = -EFAULT;

	//pr_dbg("%s dmx%d\n", __func__, demux->id);
	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	res = dma_buf_get_fd(info, dmx);
	mutex_unlock(demux->pmutex);
	return res;
}

static int _dmx_get_dma_buf_info(struct dmx_demux *dmx, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_dma_buf_info *info = v_info;
	int res = -EFAULT;

	pr_dbg("%s dmx%d\n", __func__, demux->id);
	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	res = dma_buf_get_info(info);
	mutex_unlock(demux->pmutex);
	return res;
}

int _dmx_get_ts_mem_info_64bits(struct dmx_demux *dmx,
			 void *v_feed, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct sw_demux_ts_feed *ts_feed = (struct sw_demux_ts_feed *)v_feed;
	struct dmx_mem_info_64bits *info = v_info;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;
	if (ts_feed && ts_feed->ts_out_elem)
		ts_output_get_mem_info(ts_feed->ts_out_elem,
				       &info->dmx_total_size,
				       &info->dmx_buf_phy_start,
				       &info->dmx_free_size, &info->wp_offset,
				       &info->newest_pts);
	mutex_unlock(demux->pmutex);
	return 0;
}

int _dmx_get_sec_mem_info_64bits(struct dmx_demux *dmx,
			  void *v_feed,
			  void *v_info)
{
	struct sw_demux_sec_feed *sec_feed;
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_mem_info_64bits *info = v_info;

	sec_feed = (struct sw_demux_sec_feed *)v_feed;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	if (sec_feed && sec_feed->sec_out_elem)
		ts_output_get_mem_info(sec_feed->sec_out_elem,
				       &info->dmx_total_size,
				       &info->dmx_buf_phy_start,
				       &info->dmx_free_size, &info->wp_offset,
				       &info->newest_pts);
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_get_mem_info_64bits(struct dmx_demux *dmx, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	int filter_num = 0;
	int j = 0;
	int free_mem = 0;
	int total_mem = 0;
	u64 newest_pts = 0;
	struct sw_demux_ts_feed *ts_feed;
	struct sw_demux_sec_feed *section_feed;
	struct dmxdev_filter *filter;
	u64 buf_phy_start;
	unsigned int wp_offset;
	struct filter_mem_info_64bits *pinfo;
	struct dmx_filter_mem_info_64bits *info = v_info;
	struct sw_demux_sec_feed *entry = NULL;
	struct sw_demux_sec_feed *tmp = NULL;
	struct sw_demux_ts_feed *ts_entry = NULL;
	struct sw_demux_ts_feed *ts_tmp = NULL;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	list_for_each_entry_safe(ts_entry, ts_tmp, &demux->ts_feed_list, node) {
		if (ts_entry->state < DMX_STATE_ALLOCATED)
			continue;

		ts_feed = ts_entry;

		if (ts_feed->type == NONE_TYPE ||
			ts_feed->type == SEC_TYPE ||
			ts_feed->type == OTHER_TYPE)
			continue;

		filter = ts_feed->ts_feed.priv;

		free_mem = dvb_ringbuffer_free(&filter->buffer);
		total_mem = filter->buffer.size;

		pinfo = &info->info[filter_num];

		if (ts_feed->type == VIDEO_TYPE)
			pinfo->type = DMX_VIDEO_TYPE;
		else if (ts_feed->type == AUDIO_TYPE)
			pinfo->type = DMX_AUDIO_TYPE;
		else if (ts_feed->type == SUB_TYPE)
			pinfo->type = DMX_SUBTITLE_TYPE;
		else if (ts_feed->type == TTX_TYPE)
			pinfo->type = DMX_TELETEXT_TYPE;

		pinfo->pid = ts_feed->pid;
		pinfo->filter_info.dvb_core_free_size = free_mem;
		pinfo->filter_info.dvb_core_total_size = total_mem;

		free_mem = 0;
		total_mem = 0;
		buf_phy_start = 0;
		wp_offset = 0;
		newest_pts = 0;

		if (!ts_feed->ts_out_elem) {
			dprint("ts_out_elem is NULL\n");
			continue;
		}

		ts_output_get_mem_info(ts_feed->ts_out_elem,
			   &total_mem,
			   &buf_phy_start,
			   &free_mem, &wp_offset, &newest_pts);
		pinfo->filter_info.dmx_buf_phy_start = buf_phy_start;
		pinfo->filter_info.dmx_free_size = free_mem;
		pinfo->filter_info.dmx_total_size = total_mem;
		pinfo->filter_info.wp_offset = wp_offset;
		pinfo->filter_info.newest_pts = newest_pts;
		filter_num++;
	}

	list_for_each_entry_safe(entry, tmp, &demux->section_feed_list, node) {
		if (entry->state < DMX_STATE_ALLOCATED)
			continue;

		section_feed = entry;
		for (j = 0; j < section_feed->sec_filter_num; j++) {
			if (section_feed->filter[j].state != DMX_STATE_GO)
				continue;

			filter = section_feed->filter[j].section_filter.priv;
			free_mem = dvb_ringbuffer_free(&filter->buffer);
			total_mem = filter->buffer.size;

			pinfo = &info->info[filter_num];
			pinfo->type = DMX_SECTION_TYPE;
			pinfo->pid = section_feed->pid;
			pinfo->filter_info.dvb_core_free_size = free_mem;
			pinfo->filter_info.dvb_core_total_size = total_mem;

			free_mem = 0;
			total_mem = 0;
			buf_phy_start = 0;
			wp_offset = 0;

			if (!section_feed->sec_out_elem) {
				dprint("sec_out_elem is NULL\n");
				continue;
			}

			ts_output_get_mem_info(section_feed->sec_out_elem,
				   &total_mem,
				   &buf_phy_start,
				   &free_mem, &wp_offset, NULL);
			pinfo->filter_info.dmx_buf_phy_start = buf_phy_start;
			pinfo->filter_info.dmx_free_size = free_mem;
			pinfo->filter_info.dmx_total_size = total_mem;
			pinfo->filter_info.wp_offset = wp_offset;

			filter_num++;
		}
	}

	info->filter_num = filter_num;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_set_sec_mem_64bits(struct dmx_demux *dmx, void *v_sec_mem)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct dmx_sec_mem_64bits *sec_mem = v_sec_mem;

	pr_dbg("%s dmx%d\n", __func__, demux->id);

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	demux->sec_dvr_buff = sec_mem->buff;
	demux->sec_dvr_size = sec_mem->size;
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _dmx_decode_info_64bits(struct dmx_demux *dmx, void *v_info)
{
	struct aml_dmx *demux = (struct aml_dmx *)dmx->priv;
	struct decoder_mem_info_64bits *info = v_info;

	if (mutex_lock_interruptible(demux->pmutex))
		return -ERESTARTSYS;

	ts_output_set_decode_info(demux->sid, info);
	mutex_unlock(demux->pmutex);
	return 0;
}

static int _check_timer_cache_wakeup(void)
{
	if (timer_cache_clear_wake_up) {
		timer_cache_clear_wake_up = 0;
		return 1;
	}
	return 0;
}

static int _task_cache_clear_func(void *data)
{
	int timeout = 0;
	int i = 0;
	int flag = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	while (1) {
		flag = 0;
		timeout = wait_event_interruptible(cache_clear_wait_queue,
						     _check_timer_cache_wakeup());

		pr_dbg("cache clear start\n");
		if (mutex_lock_interruptible(&advb->mutex))
			continue;

		for (i = 0; i < DMX_DEV_COUNT; i++) {
			if (!advb->dmx[i])
				break;
			if (advb->dmx[i]->used_feed_num) {
				pr_dbg("cache clear start dmx:%d, feed_num:%d\n",
					i, advb->dmx[i]->used_feed_num);
				flag = 1;
				break;
			}
		}
		if (flag) {
			mutex_unlock(&advb->mutex);
			continue;
		}
		free_all_dmx_input();
		cache_clear();
		mutex_unlock(&advb->mutex);
	}
	return 0;
}

static void _timer_cache_clear_func(struct timer_list *timer)
{
	timer_cache_clear_wake_up = 1;
	wake_up_interruptible(&cache_clear_wait_queue);
	pr_dbg("trigger cache clear timeout:%d ms\n", cache_clear_time);
}

static int trigger_cache_clear_timer(void)
{
	int i = 0;
	int flag = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	for (i = 0; i < DMX_DEV_COUNT; i++) {
		if (!advb->dmx[i])
			break;
		if (advb->dmx[i]->used_feed_num) {
			flag = 1;
			break;
		}
	}
	if (flag) {
		pr_dbg("trigger cache clear fail, dmx using\n");
		return 0;
	}
	pr_dbg("trigger cache clear success\n");
	mod_timer(&cache_timer, jiffies + msecs_to_jiffies(cache_clear_time));
	return 0;
}

void dmx_init_hw(void)
{
	ts_output_init();
	ts_input_init();
	SC2_bufferid_init();
	_dmx_init_input_id();
	memset(jiffies_pcr_record, 0, sizeof(jiffies_pcr_record));
	INIT_LIST_HEAD(&dmx_adjust_mem_head);
	init_waitqueue_head(&cache_clear_wait_queue);
	timer_setup(&cache_timer, _timer_cache_clear_func, 0);

	cache_clear_task =
	    kthread_run(_task_cache_clear_func, (void *)NULL, "cache_clear_task");
	if (!cache_clear_task)
		dprint("create cache_clear_task fail\n");
}

int dmx_init(struct aml_dmx *pdmx, struct dvb_adapter *dvb_adapter)
{
	int ret;
	int i = 0;

	pdmx->dmx_ext.dmx.capabilities =
	    (DMX_TS_FILTERING | DMX_SECTION_FILTERING |
	     DMX_MEMORY_BASED_FILTERING);
	pdmx->dmx_ext.dmx.priv = pdmx;

	INIT_LIST_HEAD(&pdmx->ts_feed_list);
	INIT_LIST_HEAD(&pdmx->section_feed_list);

	INIT_LIST_HEAD(&pdmx->frontend_list);

	INIT_LIST_HEAD(&pdmx->pid_head);

	for (i = 0; i < DMX_PES_OTHER; i++)
		pdmx->pids[i] = 0xffff;

	for (i = 0; i < EACH_DMX_MAX_PCR_NUM; i++)
		pdmx->pcr_index[i] = 0xffff;

	pdmx->dmx_ext.dmx.open = _dmx_open;
	pdmx->dmx_ext.dmx.close = _dmx_close;
	pdmx->dmx_ext.dmx.write = _dmx_write_from_user;
	pdmx->dmx_ext.dmx.allocate_ts_feed = _dmx_allocate_ts_feed;
	pdmx->dmx_ext.dmx.release_ts_feed = _dmx_release_ts_feed;
	pdmx->dmx_ext.dmx.allocate_section_feed = _dmx_allocate_section_feed;
	pdmx->dmx_ext.dmx.release_section_feed = _dmx_release_section_feed;

	pdmx->dmx_ext.dmx.add_frontend = _dmx_add_frontend;
	pdmx->dmx_ext.dmx.remove_frontend = _dmx_remove_frontend;
	pdmx->dmx_ext.dmx.get_frontends = _dmx_get_frontends;
	pdmx->dmx_ext.dmx.connect_frontend = _dmx_connect_frontend;
	pdmx->dmx_ext.dmx.disconnect_frontend = _dmx_disconnect_frontend;
	pdmx->dmx_ext.dmx.get_pes_pids = _dmx_get_pes_pids;
	pdmx->dmx_ext.dmx.get_stc = dmx_get_stc;
	pdmx->dmx_ext.set_input = _dmx_set_input;
	pdmx->dmx_ext.get_sec_mem_info = _dmx_get_sec_mem_info;
	pdmx->dmx_ext.get_ts_mem_info = _dmx_get_ts_mem_info;
	pdmx->dmx_ext.set_hw_source = _dmx_set_hw_source;
	pdmx->dmx_ext.get_hw_source = _dmx_get_hw_source;
	pdmx->dmx_ext.get_dmx_mem_info = _dmx_get_mem_info;
	pdmx->dmx_ext.set_sec_mem = _dmx_set_sec_mem;
	pdmx->dmx_ext.get_dvr_mem = _dmx_get_dvr_mem;
	pdmx->dmx_ext.remap_pid = _dmx_remap_pid;
	pdmx->dmx_ext.decode_info = _dmx_decode_info;
	pdmx->dmx_ext.dmx_set_command = _dmx_set_command;
	pdmx->dmx_ext.get_dma_buf_fd = _dmx_get_dma_buf_fd;
	pdmx->dmx_ext.get_dma_buf_info = _dmx_get_dma_buf_info;
	pdmx->dmx_ext.get_sec_mem_info_64bits = _dmx_get_sec_mem_info_64bits;
	pdmx->dmx_ext.get_ts_mem_info_64bits = _dmx_get_ts_mem_info_64bits;
	pdmx->dmx_ext.get_dmx_mem_info_64bits = _dmx_get_mem_info_64bits;
	pdmx->dmx_ext.set_sec_mem_64bits = _dmx_set_sec_mem_64bits;
	pdmx->dmx_ext.decode_info_64bits = _dmx_decode_info_64bits;
	pdmx->dev.filternum = (MAX_TS_FEED_NUM + MAX_SEC_FEED_NUM);
	pdmx->dev.demux = &pdmx->dmx_ext.dmx;
	pdmx->dev.capabilities = DMXDEV_CAP_DUPLEX;
	ret = dvb_dmxdev_init(&pdmx->dev, dvb_adapter);
	if (ret < 0) {
		dprint("dvb_dmxdev_init failed: error %d\n", ret);
		return -1;
	}
	pdmx->dev.dvr_dvbdev->writers = MAX_SW_DEMUX_USERS;

	pdmx->mem_fe.source = DMX_MEMORY_FE;
	ret = pdmx->dmx_ext.dmx.add_frontend(&pdmx->dmx_ext.dmx, &pdmx->mem_fe);
	if (ret < 0) {
		dprint("dvb_dmxdev_init add frontend: error %d\n", ret);
		return -1;
	}
	pdmx->last_len = 0;
	if (pdmx->dmx_ext.dmx.frontend)
		pdmx->dmx_ext.dmx.frontend = &pdmx->mem_fe;
	pdmx->buf_warning_level = 60;
	pdmx->init = 1;
	pdmx->sec_dvr_size = 0;
	pdmx->reset_init = -1;
	pdmx->video_pid = -1;
	pdmx->reset_init_audio = -1;
	pdmx->audio_pid = -1;
//      dvb_net_init(dvb_adapter, &dmx->dvb_net, &pdmx->dmx);

	return 0;
}

int dmx_destroy(struct aml_dmx *pdmx)
{
	if (pdmx->init) {
		if (pdmx->sc2_input) {
			_dmx_free_input_id(pdmx->sc2_input->id);
			ts_input_close(pdmx->sc2_input);
			pdmx->sc2_input = NULL;
		}
		dvb_dmxdev_release(&pdmx->dev);
		pdmx->init = 0;
	}
	return 0;
}

#ifdef OPEN_REGISTER_NODE
static int reg_addr;

static ssize_t register_addr_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	int ret;

	ret = sprintf(buf, "%x\n", reg_addr);
	return ret;
}

static ssize_t register_addr_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	int addr = 0;
	/*addr = simple_strtol(buf, 0, 16); */
	long value = 0;

	if (kstrtol(buf, 0, &value) == 0)
		addr = (int)value;
	reg_addr = addr;
	return size;
}

static ssize_t register_value_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	int ret, value;

	value = READ_CBUS_REG(reg_addr);
	ret = sprintf(buf, "%x\n", value);
	return ret;
}

static ssize_t register_value_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	int value = 0;
	/*value = simple_strtol(buf, 0, 16); */
	long val = 0;

	if (kstrtol(buf, 0, &val) == 0)
		value = (int)val;
	WRITE_CBUS_REG(reg_addr, value);
	return size;
}
#endif

static ssize_t dump_register_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	sc2_dump_register();
	return 0;
}

static ssize_t dump_register_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	return size;
}

static void string_output(char *string, int type)
{
	if (type == 0)
		strcpy(string, "dmx:%d %s pid:0x%0x ... buffer total:0x%0x, avail:0x%0x\n");
	else if (type == 1)
		strcpy(string, "dmx:%d %s pid:0x%0x buffer total:0x%0x, avail:0x%0x\n");
	else if (type == 2)
		strcpy(string, "dmx:%d section pid:0x%0x buffer total:0x%0x, avail:0x%0x\n");
}

static int dump_filter_ringbuffer(char *buf)
{
	struct aml_dvb *advb = aml_get_dvb_device();
	int h, j;
	int r, total = 0;
	struct dmx_demux *dmx;
	struct aml_dmx *demux;
	struct sw_demux_ts_feed *ts_feed;
	struct sw_demux_sec_feed *section_feed;
	struct dmxdev_filter *filter;
	int dvr_exit = 0;
	char tmp_buf[255];
	ssize_t used_size, total_size;
	struct dvb_ringbuffer *buffer;
	char str_buf[255];
	struct sw_demux_sec_feed *entry = NULL;
	struct sw_demux_sec_feed *tmp = NULL;
	struct sw_demux_ts_feed *ts_entry = NULL;
	struct sw_demux_ts_feed *ts_tmp = NULL;

	r = sprintf(buf, "********ringbuffer********\n");
	buf += r;
	total += r;

	for (h = 0; h < DMX_DEV_COUNT; h++) {
		if (!advb->dmx[h])
			continue;

		if (!advb->dmx[h]->swdmx)
			continue;

	dmx = &advb->dmx[h]->dmx_ext.dmx;
	demux = (struct aml_dmx *)dmx->priv;
	dvr_exit = 0;

	list_for_each_entry_safe(ts_entry, ts_tmp, &demux->ts_feed_list, node) {
		if (ts_entry->state < DMX_STATE_GO)
			continue;

		memset(&tmp_buf, 0, sizeof(tmp_buf));
		strcpy(tmp_buf, "none");
		ts_feed = ts_entry;

		if (ts_feed->format == ES_FORMAT) {
			if (ts_feed->type == VIDEO_TYPE)
				strcpy(tmp_buf, "video");
			else
				strcpy(tmp_buf, "audio");
		} else if (ts_feed->format == PES_FORMAT) {
			strcpy(tmp_buf, "pes");
		} else if (ts_feed->format == DVR_FORMAT) {
			if (dvr_exit == 1)
				continue;

			strcpy(tmp_buf, "dvr");
			dvr_exit = 1;
		} else if (ts_feed->format == TEMI_FORMAT) {
			strcpy(tmp_buf, "temi");
		} else {
			if (ts_feed->pes_type == DMX_PES_PCR0 ||
			    ts_feed->pes_type == DMX_PES_PCR1 ||
			    ts_feed->pes_type == DMX_PES_PCR2 ||
			    ts_feed->pes_type == DMX_PES_PCR3)
				strcpy(tmp_buf, "pcr");
			else
				continue;
		}

		filter = ts_feed->ts_feed.priv;

		if (filter->params.pes.output == DMX_OUT_TAP ||
			filter->params.pes.output == DMX_OUT_TSDEMUX_TAP)
			buffer = &filter->buffer;
		else
			buffer = &filter->dev->dvr_buffer;

		used_size = dvb_ringbuffer_avail(buffer);
		total_size = buffer->size;

		memset(str_buf, 0, sizeof(str_buf));
		if (ts_feed->format == DVR_FORMAT) {
			string_output(str_buf, 0);
			r = sprintf(buf, str_buf, demux->id, tmp_buf,
				ts_feed->pid, total_size, used_size);
		} else {
			string_output(str_buf, 1);
			r = sprintf(buf, str_buf, demux->id, tmp_buf,
				ts_feed->pid, total_size, used_size);
		}

		buf += r;
		total += r;
	}

	list_for_each_entry_safe(entry, tmp, &demux->section_feed_list, node) {
		if (entry->state < DMX_STATE_ALLOCATED)
			continue;

		section_feed = entry;

		for (j = 0; j < section_feed->sec_filter_num; j++) {
			if (section_feed->filter[j].state != DMX_STATE_GO)
				continue;

			filter = section_feed->filter[j].section_filter.priv;
			used_size = dvb_ringbuffer_avail(&filter->buffer);
			total_size = filter->buffer.size;

			memset(str_buf, 0, sizeof(str_buf));
			string_output(str_buf, 2);
			r = sprintf(buf, str_buf, demux->id,
				section_feed->pid, total_size, used_size);
			buf += r;
			total += r;
		}
	}
	}
	return total;
}

static ssize_t dump_filter_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	ssize_t size;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	size = ts_output_dump_info(buf);
	mutex_unlock(&advb->mutex);
	return size;
}

static ssize_t dump_filter_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	return size;
}

static ssize_t dump_ringbuffer_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	ssize_t size;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	size = dump_filter_ringbuffer(buf);

	mutex_unlock(&advb->mutex);
	return size;
}

static ssize_t dump_ringbuffer_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	return size;
}

static int free_all_dmx_input(void)
{
	int i = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	for (i = 0; i < DMX_DEV_COUNT; i++) {
		if (!advb->dmx[i])
			break;
		if (!advb->dmx[i]->used_feed_num &&
			advb->dmx[i]->sc2_input) {
			_dmx_free_input_id(advb->dmx[i]->sc2_input->id);
			ts_input_close(advb->dmx[i]->sc2_input);
			advb->dmx[i]->sc2_input = NULL;
		}
	}
	return 0;
}

static int recovery_dmx_input(struct aml_dmx *pdmx)
{
	int id;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (!pdmx->sc2_input &&  (advb->ts_clone || pdmx->source != INPUT_DEMOD)) {
		id = _dmx_find_input_id(pdmx->id);
		if (id == -1) {
			dprint("%s find input fail\n", __func__);
			return -ENODEV;
		}
		pdmx->sc2_input = ts_input_open(id);
		if (!pdmx->sc2_input) {
			dprint("%s ts_input_open fail\n", __func__);
			return -ENODEV;
		}
		if (advb->ts_clone) {
			pdmx->sid = pdmx->sc2_input->id;
			/*keep dsc sid same with demux sid*/
			dsc_set_sid(pdmx->id, pdmx->sid);
		}
	}
	return 0;
}

static ssize_t cache_status_show(const struct class *class,
				const struct class_attribute *attr, char *buf)
{
	ssize_t size;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	size = cache_status_info(buf);
	mutex_unlock(&advb->mutex);
	return size;
}

static ssize_t cache_status_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	int cache0_count = 0;
	int cache1_count = 0;
	int ret = 0;

	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	dprint_i("%s\n", buf);
	if (!strncmp(buf, "clear", 5)) {
		free_all_dmx_input();
		cache_clear();
	} else if (!strncmp(buf, "adjust", 6)) {
		ret = sscanf(buf + 7, "%d %d", &cache0_count, &cache1_count);
		if (ret == 2 && cache0_count > 0 && cache1_count > 0)
			cache_adjust(cache0_count, cache1_count);
	}
	mutex_unlock(&advb->mutex);
	return size;
}

static ssize_t dump_av_level_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	struct aml_dvb *advb = aml_get_dvb_device();
	struct dmx_filter_mem_info_64bits *pinfo = NULL;
	int i = 0, h;
	int r, total = 0;
	struct filter_mem_info_64bits *fpinfo;

	for (h = 0; h < DMX_DEV_COUNT; h++) {
		if (!advb->dmx[h])
			continue;

		if (!advb->dmx[h]->swdmx)
			continue;

		if (!pinfo) {
			pinfo = kmalloc(sizeof(*pinfo), GFP_KERNEL);
			if (!pinfo) {
				dprint("%s kmalloc fail\n", __func__);
				continue;
			}
		}
		memset(pinfo, 0, sizeof(*pinfo));
		_dmx_get_mem_info_64bits(&advb->dmx[h]->dmx_ext.dmx, pinfo);
		for (i = 0; i < pinfo->filter_num; i++) {
			if (pinfo->info[i].type != DMX_VIDEO_TYPE &&
				pinfo->info[i].type != DMX_AUDIO_TYPE)
				continue;

			fpinfo = &pinfo->info[i];
			if (fpinfo->type == DMX_VIDEO_TYPE)
				r = sprintf(buf, "video info:\n");
			else
				r = sprintf(buf, "audio info:\n ");

			buf += r;
			total += r;

			r = sprintf(buf, "	pid:0x%0x\n", fpinfo->pid);
			buf += r;
			total += r;

			r = sprintf(buf,
					"	buf addr:0x%0llx\n",
					fpinfo->filter_info.dmx_buf_phy_start);
			buf += r;
			total += r;

			r = sprintf(buf,
					"	buf size:0x%0x\n",
					fpinfo->filter_info.dmx_total_size);
			buf += r;
			total += r;

			r = sprintf(buf,
					"	buf level:0x%0x\n",
					fpinfo->filter_info.dmx_total_size -
					fpinfo->filter_info.dmx_free_size);
			buf += r;
			total += r;

			r = sprintf(buf,
					"	buf space:0x%0x\n",
					fpinfo->filter_info.dmx_free_size);
			buf += r;
			total += r;

			r = sprintf(buf,
					"	buf wp:0x%0x\n",
					fpinfo->filter_info.wp_offset);
			buf += r;
			total += r;

			r = sprintf(buf,
				"	cache size:0x%0x\n",
				fpinfo->filter_info.dvb_core_total_size);
			buf += r;
			total += r;

			r = sprintf(buf,
				"	cache level:0x%0x\n",
				fpinfo->filter_info.dvb_core_total_size -
				fpinfo->filter_info.dvb_core_free_size);
			buf += r;
			total += r;

			r = sprintf(buf,
				"	cache space:0x%0x\n",
				fpinfo->filter_info.dvb_core_free_size);
			buf += r;
			total += r;
		}
	}
	kfree(pinfo);
	return total;
}

static ssize_t dmx_source_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	return dmx_setting_show(class, attr, buf);
}

static ssize_t dmx_source_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	int dmx_id = 1;
	char input_str[255];
	char hw_source_str[255];
	int s0;
	int hw_source = 0;
	struct aml_dvb *advb = aml_get_dvb_device();
	struct aml_dmx *demux;
	int input_source = 0;

	dprint_i("%s\n", buf);
	if (sscanf(buf, "%d %s %s", &dmx_id,
			(char *)&input_str[0], (char *)&hw_source_str[0]) < 0)
		goto error_handle;
	if (dmx_id > 9) {
		dprint_i("dmx_id:%d fail\n", dmx_id);
		return size;
	}
	demux = advb->dmx[dmx_id];
	if (!demux || !demux->init) {
		dprint_i("dmx_id:%d not init\n", dmx_id);
		return size;
	}
	dprint_i("%d %s %s\n", dmx_id, input_str, hw_source_str);
	if (!strncmp(&input_str[0], "local_sec", 9))
		input_source = INPUT_LOCAL_SEC;
	else if (!strncmp(&input_str[0], "local", 5))
		input_source = INPUT_LOCAL;
	else if (!strncmp(&input_str[0], "demod", 5))
		input_source = INPUT_DEMOD;
	else
		goto error_handle;

	if (!strncmp(&hw_source_str[0], "dma_", 4)) {
		s0 = hw_source_str[4] - 0x30;
		if (hw_source_str[5] == '_')
			hw_source = DMA_0_1 + s0;
		else
			hw_source = DMA_0 + s0;
	} else if (!strncmp(&hw_source_str[0], "ts_", 3)) {
		s0 = hw_source_str[3] - 0x30;
		if (hw_source_str[4] == '_')
			hw_source = FRONTEND_TS0_1 + s0;
		else
			hw_source = FRONTEND_TS0 + s0;
	} else {
		goto error_handle;
	}
	dprint_i("dmx%d input:%d source:%d\n",
		demux->id, input_source, hw_source);
	_dmx_set_input((struct dmx_demux *)demux, input_source);
	_dmx_set_hw_source((struct dmx_demux *)demux, hw_source);
	return size;
error_handle:
	dprint_i("should dmx_id local/local_sec/demod dma_x/dmx_x_1/ts_x/ts_x_1\n");
	return size;
}

static ssize_t ts_clone_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	int ret;
	int r = 0;
	int size = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	ret = sprintf(buf, "ts clone %d\n", advb->ts_clone);

	size = ts_output_dump_clone_info(buf + ret);

	r =  ts_clone_dump_info(buf + ret + size);
	return r + ret + size;
}

static ssize_t ts_clone_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	int ts_clone = 0;
	int cpu_type;
	int minor_type;

	struct aml_dvb *advb = aml_get_dvb_device();

	if (kstrtoint(buf, 0, &ts_clone)) {
		dprint_i("ts clone set error\n");
		return size;
	}
	cpu_type = get_cpu_type();
	if (cpu_type == MESON_CPU_MAJOR_ID_SC2) {
		minor_type = get_meson_cpu_version(MESON_CPU_VERSION_LVL_MINOR);
		if (minor_type != 0xd) {
			dprint_i("chip:sc2-%x not support ts clone\n", minor_type);
			return size;
		} else {
			tsn_source_force_set(INPUT_LOCAL);
		}
	} else {
		tsn_source_force_set(INPUT_DEMOD);
	}
	if (ts_clone != 1 && ts_clone != 0) {
		dprint_i("ts clone value error, value:%d\n", ts_clone);
		return size;
	}
	if (ts_clone == advb->ts_clone) {
		dprint_i("ts clone set same %d\n", ts_clone);
		return size;
	}

	if (ts_clone) {
		ts_clone_init();
		advb->ts_clone = 1;
	} else {
		ts_clone_destroy();
		advb->ts_clone = 0;
	}
	return size;
}

int ts_clone_probe(struct platform_device *pdev)
{
	char buf[32];
	int ret;
	u32 value = 0;

	memset(buf, 0, 32);
	snprintf(buf, sizeof(buf), "ts_clone");
	ret = of_property_read_u32(pdev->dev.of_node, buf, &value);
	if (!ret && value == 0) {
		pr_dbg("ts_clone disable\n");
	} else {
		pr_dbg("ts_clone enable\n");
		ts_clone_store(NULL,  NULL, "1", 1);
	}
	return 0;
}

static int add_adjust_mem_item(int dmx_id, int format, int pid, int mem_size)
{
	struct dmx_adjust_mem_t *adjust_mem_node;
	struct dmx_adjust_mem_t *tmp;

	//find node
	list_for_each_entry_safe(adjust_mem_node, tmp, &dmx_adjust_mem_head, node) {
		if (adjust_mem_node->dmx_id == dmx_id &&
			adjust_mem_node->format == format &&
			(adjust_mem_node->pid == pid || format == DVR_FORMAT)) {
			adjust_mem_node->mem_size = mem_size;
			return 0;
		}
	}
	adjust_mem_node = kmalloc(sizeof(*adjust_mem_node), GFP_KERNEL);
	if (!adjust_mem_node) {
		dprint("%s kmalloc fail\n", __func__);
		return -ENOMEM;
	}

	memset(adjust_mem_node, 0, sizeof(struct dmx_adjust_mem_t));
	adjust_mem_node->dmx_id = dmx_id;
	adjust_mem_node->format = format;
	adjust_mem_node->pid = pid;
	adjust_mem_node->mem_size = mem_size;
	INIT_LIST_HEAD(&adjust_mem_node->node);

	list_add_tail(&adjust_mem_node->node, &dmx_adjust_mem_head);
	return 0;
}

static int del_adjust_mem_item(int dmx_id, int format, int pid)
{
	struct dmx_adjust_mem_t *adjust_mem_node;
	struct dmx_adjust_mem_t *tmp;

	//find node
	list_for_each_entry_safe(adjust_mem_node, tmp, &dmx_adjust_mem_head, node) {
		if (adjust_mem_node->dmx_id == dmx_id &&
			adjust_mem_node->format == format &&
			(adjust_mem_node->pid == pid || format == DVR_FORMAT)) {
			list_del(&adjust_mem_node->node);
			kfree(adjust_mem_node);
			return 0;
		}
	}
	return -1;
}

static int print_adjust_mem_item(char *buf)
{
	int r, total = 0;

	struct dmx_adjust_mem_t *adjust_mem_node;
	struct dmx_adjust_mem_t *tmp;

	//find node
	list_for_each_entry_safe(adjust_mem_node, tmp, &dmx_adjust_mem_head, node) {
		if (adjust_mem_node->format == ES_FORMAT)
			r = sprintf(buf, "dmx:%d es pid:%d mem size:%d\n",
					adjust_mem_node->dmx_id,
					adjust_mem_node->pid, adjust_mem_node->mem_size);
		else if (adjust_mem_node->format == PES_FORMAT)
			r = sprintf(buf, "dmx:%d pes pid:%d mem size:%d\n",
					adjust_mem_node->dmx_id,
					adjust_mem_node->pid, adjust_mem_node->mem_size);
		else if (adjust_mem_node->format == SECTION_FORMAT)
			r = sprintf(buf, "dmx:%d section pid:%d mem size:%d\n",
					adjust_mem_node->dmx_id,
					adjust_mem_node->pid, adjust_mem_node->mem_size);
		else if (adjust_mem_node->format == DVR_FORMAT)
			r = sprintf(buf, "dvr %d mem size:%d\n",
					adjust_mem_node->dmx_id, adjust_mem_node->mem_size);
		else
			continue;
		buf += r;
		total += r;
	}
	return total;
}

static int find_adjust_mem_item(int dmx_id, int format, int pid)
{
	struct dmx_adjust_mem_t *adjust_mem_node;
	struct dmx_adjust_mem_t *tmp;

	//find node
	list_for_each_entry_safe(adjust_mem_node, tmp, &dmx_adjust_mem_head, node) {
		if (adjust_mem_node->dmx_id == dmx_id &&
			adjust_mem_node->format == format &&
			(adjust_mem_node->pid == pid || format == DVR_FORMAT)) {
			pr_dbg("dmx:%d, pid:%d, format:%d find mem size:%d\n",
					dmx_id, pid, format, adjust_mem_node->mem_size);
			return adjust_mem_node->mem_size;
		}
	}
	pr_dbg("dmx:%d, pid:%d, format:%d can't find buff\n", dmx_id, pid, format);
	return -1;
}

static ssize_t adjust_mem_show(const struct class *class,
				const struct class_attribute *attr, char *buf)
{
	ssize_t size;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	size = print_adjust_mem_item(buf);
	mutex_unlock(&advb->mutex);

	return size;
}

static ssize_t adjust_mem_store(const struct class *class,
				 const struct class_attribute *attr,
				 const char *buf, size_t size)
{
//	char tmp[255];
	int dmx_id;
	int mem_size = 0;
	int pid = 0;
	struct aml_dvb *advb = aml_get_dvb_device();
	int ret = 0;

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	dprint("%s\n", buf);
	if (!strncmp(buf, "dvr", 3)) {
		ret = sscanf(buf, "dvr %d %d", &dmx_id, &mem_size);
		dprint("dvr:%d, mem_size:%d\n", dmx_id, mem_size);
		if (ret == 2) {
			if (mem_size == 0) {
				del_adjust_mem_item(dmx_id, DVR_FORMAT, 0);
			} else {
				mem_size = mem_size / 188 * 188;
				add_adjust_mem_item(dmx_id, DVR_FORMAT, 0, mem_size);
			}
		}
	} else if (!strncmp(buf, "es", 2)) {
		ret = sscanf(buf, "es %d %d %d", &dmx_id, &pid, &mem_size);
		dprint("es dmx:%d pid:%d, mem_size:%d\n", dmx_id, pid, mem_size);
		if (ret == 3) {
			if (mem_size == 0)
				del_adjust_mem_item(dmx_id, ES_FORMAT, pid);
			else
				add_adjust_mem_item(dmx_id, ES_FORMAT, pid, mem_size);
		}
	} else if (!strncmp(buf, "pes", 3)) {
		ret = sscanf(buf, "pes %d %d %d", &dmx_id, &pid, &mem_size);
		dprint("pes dmx:%d pid:0x%0x, mem_size:0x%0x\n", dmx_id, pid, mem_size);
		if (ret == 3) {
			if (mem_size == 0)
				del_adjust_mem_item(dmx_id, PES_FORMAT, pid);
			else
				add_adjust_mem_item(dmx_id, PES_FORMAT, pid, mem_size);
		}
	} else if (!strncmp(buf, "section", 7)) {
		ret = sscanf(buf, "section %d %d %d", &dmx_id, &pid, &mem_size);
		dprint("section dmx:%d pid:0x%0x, mem_size:0x%0x\n", dmx_id, pid, mem_size);
		if (ret == 3) {
			if (mem_size == 0) {
				del_adjust_mem_item(dmx_id, SECTION_FORMAT, pid);
			} else {
				mem_size = mem_size / 188 * 188;
				add_adjust_mem_item(dmx_id, SECTION_FORMAT, pid, mem_size);
			}
		}
	} else {
		dprint("%s invalid\n", buf);
		dprint("dvr [dmx_id] [mem_size]\n");
		dprint("es [dmx_id] [pid] [mem_size]\n");
		dprint("pes [dmx_id] [pid] [mem_size]\n");
		dprint("section [dmx_id] [pid] [mem_size]\n");
	}
	mutex_unlock(&advb->mutex);
	return size;
}

static ssize_t dmx_params_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	int ret = 0, total = 0, param_value = 0, i = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	ret = sprintf(buf, "debug_dmx:%d\n", debug_dmx);
	total += ret;
	ret = sprintf(buf + total, "video_buf_size:%d\n", video_buf_size);
	total += ret;
	ret = sprintf(buf + total, "audio_buf_size:%d\n", audio_buf_size);
	total += ret;
	ret = sprintf(buf + total, "pes_buf_size:%d\n", pes_buf_size);
	total += ret;
	ret = sprintf(buf + total, "sec_buf_size:%d\n", sec_buf_size);
	total += ret;
	ret = sprintf(buf + total, "dvr_buf_size:%d\n", dvr_buf_size);
	total += ret;
	ret = sprintf(buf + total, "temi_buff_size:%d\n", temi_buff_size);
	total += ret;
	ret = sprintf(buf + total, "flow_control:%d\n", flow_control);
	total += ret;
	ret = sprintf(buf + total, "local_sec_level:%d\n", local_sec_level);
	total += ret;
	ret = sprintf(buf + total, "enable_w_mutex:%d\n", enable_w_mutex);
	total += ret;
	ret = sprintf(buf + total, "pack_len:%d\n", pack_len);
	total += ret;
	ret = sprintf(buf + total, "check_ts_alignm:%d\n", check_ts_alignm);
	total += ret;
	ret = sprintf(buf + total, "find_error_pack:%d\n", find_error_pack);
	total += ret;
	ret = sprintf(buf + total, "cache_clear_time:%d\n", cache_clear_time);
	total += ret;

	static const char * const ts_output_param_name[] = {"debug_ts_output", "drop_dup",
		"es_count_one_time", "debug_section", "audio_es_len_limit", "video_es_splice",
		"audio_es_splice", "ts_output_max_pid_num_per_sid", "debug_es_len"};
	for (i = 0; i < ARRAY_SIZE(ts_output_param_name); i++) {
		ts_output_debug(0, (char *)ts_output_param_name[i], &param_value);
		ret = sprintf(buf + total, "%s:%d\n", ts_output_param_name[i], param_value);
		total += ret;
	}

	static const char * const mem_desc_param_name[] = {"rch_sync_num", "dmc_keep_alive",
		"write_timeout_ms", "debug_mem_desc", "loop_desc", "pvr_memory_reserved"};
	for (i = 0; i < ARRAY_SIZE(mem_desc_param_name); i++) {
		mem_desc_debug(0, (char *)mem_desc_param_name[i], &param_value);
		ret = sprintf(buf + total, "%s:%d\n", mem_desc_param_name[i], param_value);
		total += ret;
	}

	dvb_reg_debug(0, "debug_rw", &param_value);
	ret = sprintf(buf + total, "debug_rw:%d\n", param_value);
	total += ret;
	sc2_control_debug(0, "debug_register", &param_value);
	ret = sprintf(buf + total, "debug_register:%d\n", param_value);
	total += ret;
	ts_clone_debug(0, "debug_ts_clone", &param_value);
	ret = sprintf(buf + total, "debug_ts_clone:%d\n", param_value);
	total += ret;
	ts_clone_debug(0, "clone_buf_size", &param_value);
	ret = sprintf(buf + total, "clone_buf_size:%d\n", param_value);
	total += ret;
	ts_input_debug(0, "debug_input", &param_value);
	ret = sprintf(buf + total, "debug_input:%d\n", param_value);
	total += ret;
	dmabuf_debug(0, "debug_dmabuf", &param_value);
	ret = sprintf(buf + total, "debug_dmabuf:%d\n", param_value);
	total += ret;

	mutex_unlock(&advb->mutex);
	return total;
}

static ssize_t dmx_params_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	char param_name[32];
	int param_value = 0, ret = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;

	ret = sscanf(buf, "%s %d", param_name, &param_value);
	if (ret != 2)
		goto error_handle;

	if (!strncmp(param_name, "debug_dmx", strlen("debug_dmx")))
		debug_dmx = param_value;
	else if (!strncmp(param_name, "video_buf_size", strlen("video_buf_size")))
		video_buf_size = param_value;
	else if (!strncmp(param_name, "audio_buf_size", strlen("audio_buf_size")))
		audio_buf_size = param_value;
	else if (!strncmp(param_name, "pes_buf_size", strlen("pes_buf_size")))
		pes_buf_size = param_value;
	else if (!strncmp(param_name, "sec_buf_size", strlen("sec_buf_size")))
		sec_buf_size = param_value;
	else if (!strncmp(param_name, "dvr_buf_size", strlen("dvr_buf_size")))
		dvr_buf_size = param_value;
	else if (!strncmp(param_name, "temi_buff_size", strlen("temi_buff_size")))
		temi_buff_size = param_value;
	else if (!strncmp(param_name, "flow_control", strlen("flow_control")))
		flow_control = param_value;
	else if (!strncmp(param_name, "local_sec_level", strlen("local_sec_level")))
		local_sec_level = param_value;
	else if (!strncmp(param_name, "enable_w_mutex", strlen("enable_w_mutex")))
		enable_w_mutex = param_value;
	else if (!strncmp(param_name, "pack_len", strlen("pack_len")))
		pack_len = param_value;
	else if (!strncmp(param_name, "check_ts_alignm", strlen("check_ts_alignm")))
		check_ts_alignm = param_value;
	else if (!strncmp(param_name, "find_error_pack", strlen("find_error_pack")))
		find_error_pack = param_value;
	else if (!strncmp(param_name, "cache_clear_time", strlen("cache_clear_time")))
		cache_clear_time = param_value;
	else if (!strncmp(param_name, "debug_ts_output", strlen("debug_ts_output")) ||
		!strncmp(param_name, "drop_dup", strlen("drop_dup")) ||
		!strncmp(param_name, "es_count_one_time", strlen("es_count_one_time")) ||
		!strncmp(param_name, "debug_section", strlen("debug_section")) ||
		!strncmp(param_name, "audio_es_len_limit", strlen("audio_es_len_limit")) ||
		!strncmp(param_name, "video_es_splice", strlen("video_es_splice")) ||
		!strncmp(param_name, "audio_es_splice", strlen("audio_es_splice")) ||
		!strncmp(param_name, "ts_output_max_pid_num_per_sid",
			strlen("ts_output_max_pid_num_per_sid")) ||
		!strncmp(param_name, "debug_es_len", strlen("debug_es_len")))
		ts_output_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "debug_mem_desc", strlen("debug_mem_desc")) ||
		!strncmp(param_name, "loop_desc", strlen("loop_desc")) ||
		!strncmp(param_name, "pvr_memory_reserved", strlen("pvr_memory_reserved")) ||
		!strncmp(param_name, "rch_sync_num", strlen("rch_sync_num")) ||
		!strncmp(param_name, "dmc_keep_alive", strlen("dmc_keep_alive")) ||
		!strncmp(param_name, "write_timeout_ms", strlen("write_timeout_ms")))
		mem_desc_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "debug_rw", strlen("debug_rw")))
		dvb_reg_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "debug_register", strlen("debug_register")))
		sc2_control_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "debug_ts_clone", strlen("debug_ts_clone")))
		ts_clone_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "clone_buf_size", strlen("clone_buf_size")))
		ts_clone_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "debug_input", strlen("debug_input")))
		ts_input_debug(1, param_name, &param_value);
	else if (!strncmp(param_name, "debug_dmabuf", strlen("debug_dmabuf")))
		dmabuf_debug(1, param_name, &param_value);
	else
		goto error_handle;

	dprint_i("%s\n", buf);
	mutex_unlock(&advb->mutex);
	return size;

error_handle:
	mutex_unlock(&advb->mutex);
	return -EINVAL;
}

static ssize_t cas_check_sync_show(const struct class *class,
			const struct class_attribute *attr,
			char *buf)
{
	int ret = 0;
	int size = 0;
	struct aml_dvb *advb = aml_get_dvb_device();

	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;
	ret = sprintf(buf, "cas_check_sync %d\n", cas_check_sync_enable);
	size = ts_output_dump_cas_sync(buf + ret);
	mutex_unlock(&advb->mutex);
	return ret + size;
}

static ssize_t cas_check_sync_store(const struct class *class,
			const struct class_attribute *attr,
			const char *buf, size_t size)
{
	struct aml_dvb *advb = aml_get_dvb_device();

	if (kstrtoint(buf, 0, &cas_check_sync_enable)) {
		dprint_i("cas_check_sync_enable set error\n");
		cas_check_sync_enable = 0;
		return size;
	}
	dprint("cas_check_sync_enable is %d\n", cas_check_sync_enable);
	if (mutex_lock_interruptible(&advb->mutex))
		return -ERESTARTSYS;
	ts_output_cas_sync_enable(cas_check_sync_enable);
	mutex_unlock(&advb->mutex);
	return size;
}

static ssize_t multi_es_buf_params_show(const struct class *class,
					const struct class_attribute *attr, char *buf)
{
	int ret;

	ret = sprintf(buf, "multi_es_buf_switch:%d\nmulti_es_buf_scale:%d\n"
		"multi_es_buf_reduce_switch:%d\n"
		"multi_es_buf_reduce_scale:%d\nmulti_es_buf_reduce_timeout:%d\n"
		"multi_es_buf0_size:%d\nmulti_es_buf1_size:%d\n",
		multi_es_buf_switch, multi_es_buf_scale, multi_es_buf_reduce_switch,
		multi_es_buf_reduce_scale, multi_es_buf_reduce_timeout,
		multi_es_buf0_size, multi_es_buf1_size);
	return ret;
}

static ssize_t multi_es_buf_params_store(const struct class *class,
					const struct class_attribute *attr,
					const char *buf, size_t size)
{
	struct aml_dvb *advb = aml_get_dvb_device();
	int value = -1;
	int ret;

	dprint("enter %s\n", buf);
	if (mutex_lock_interruptible(&advb->mutex)) {
		dprint("error!!! can't lock mutex\n");
		return -ERESTARTSYS;
	}

	if (get_dmx_version() < 6) {
		dprint("error!!! demux_version: %d\n", get_dmx_version());
		goto exit;
	}

	if (!strncmp(buf, "multi_es_buf_switch", strlen("multi_es_buf_switch"))) {
		ret = sscanf(buf, "multi_es_buf_switch %d", &value);
		if (value < 0 || value > 1)
			goto error_value;
		multi_es_buf_switch = value;
	} else if (!strncmp(buf, "multi_es_buf_scale", strlen("multi_es_buf_scale"))) {
		ret = sscanf(buf, "multi_es_buf_scale %d", &value);
		if (value <= 0 || value >= 100)
			goto error_value;
		multi_es_buf_scale = value;
	} else if (!strncmp(buf, "multi_es_buf_reduce_switch",
		strlen("multi_es_buf_reduce_switch"))) {
		ret = sscanf(buf, "multi_es_buf_reduce_switch %d", &value);
		if (value < 0 || value > 1)
			goto error_value;
		multi_es_buf_reduce_switch = value;
	} else if (!strncmp(buf, "multi_es_buf_reduce_scale",
		strlen("multi_es_buf_reduce_scale"))) {
		ret = sscanf(buf, "multi_es_buf_reduce_scale %d", &value);
		if (value <= 0 || value >= 100)
			goto error_value;
		multi_es_buf_reduce_scale = value;
	} else if (!strncmp(buf, "multi_es_buf_reduce_timeout",
		strlen("multi_es_buf_reduce_timeout"))) {
		ret = sscanf(buf, "multi_es_buf_reduce_timeout %d", &value);
		if (value <= 0)
			goto error_value;
		multi_es_buf_reduce_timeout = value;
	} else if (!strncmp(buf, "multi_es_buf0_size", strlen("multi_es_buf0_size"))) {
		ret = sscanf(buf, "multi_es_buf0_size %d", &value);
		if ((value + multi_es_buf1_size + DESC_RESERVED_SIZE >= video_buf_size) ||
			value <= DESC_RESERVED_SIZE)
			goto error_value;
		multi_es_buf0_size = value;
	} else if (!strncmp(buf, "multi_es_buf1_size", strlen("multi_es_buf1_size"))) {
		ret = sscanf(buf, "multi_es_buf1_size %d", &value);
		if ((value + multi_es_buf0_size + DESC_RESERVED_SIZE >= video_buf_size) ||
			value <= DESC_RESERVED_SIZE)
			goto error_value;
		multi_es_buf1_size = value;
	} else {
		dprint("error!!! %s\n", buf);
		goto exit;
	}
	dprint("successfully store value:%d\n", value);
	goto exit;

error_value:
	dprint("error!!! value:%d\n", value);
exit:
	mutex_unlock(&advb->mutex);
	return size;
}

int get_multi_es_buf_switch(void)
{
	return multi_es_buf_switch;
}

int get_multi_es_buf_scale(void)
{
	return multi_es_buf_scale;
}

int get_multi_es_buf_reduce_switch(void)
{
	return multi_es_buf_reduce_switch;
}

int get_multi_es_buf_reduce_scale(void)
{
	return multi_es_buf_reduce_scale;
}

int get_multi_es_buf_reduce_timeout(void)
{
	return multi_es_buf_reduce_timeout;
}

int get_multi_es_buf0_size(void)
{
	return multi_es_buf0_size;
}

int get_multi_es_buf1_size(void)
{
	return multi_es_buf1_size;
}

int get_video_buf_size(void)
{
	return video_buf_size;
}

#ifdef OPEN_REGISTER_NODE
static CLASS_ATTR_RW(register_addr);
static CLASS_ATTR_RW(register_value);
#endif
static CLASS_ATTR_RW(dump_register);
static CLASS_ATTR_RW(dump_filter);
static CLASS_ATTR_RO(dump_av_level);
static CLASS_ATTR_RW(cache_status);
static CLASS_ATTR_RW(dmx_source);
static CLASS_ATTR_RW(ts_clone);
static CLASS_ATTR_RW(dump_ringbuffer);
static CLASS_ATTR_RW(adjust_mem);
static CLASS_ATTR_RW(dmx_params);
static CLASS_ATTR_RW(alp_tlv);
static CLASS_ATTR_RW(cas_check_sync);
static CLASS_ATTR_RW(multi_es_buf_params);

static struct attribute *aml_dmx_class_attrs[] = {
#ifdef OPEN_REGISTER_NODE
	&class_attr_register_addr.attr,
	&class_attr_register_value.attr,
#endif
	&class_attr_dump_register.attr,
	&class_attr_dump_filter.attr,
	&class_attr_dump_av_level.attr,
	&class_attr_cache_status.attr,
	&class_attr_dmx_source.attr,
	&class_attr_ts_clone.attr,
	&class_attr_dump_ringbuffer.attr,
	&class_attr_adjust_mem.attr,
	&class_attr_dmx_params.attr,
	&class_attr_alp_tlv.attr,
	&class_attr_cas_check_sync.attr,
	&class_attr_multi_es_buf_params.attr,
	NULL
};

ATTRIBUTE_GROUPS(aml_dmx_class);

static struct class aml_dmx_class = {
	.name = "dmx",
	.class_groups = aml_dmx_class_groups,
};

int dmx_regist_dmx_class(void)
{
	if (class_register(&aml_dmx_class) < 0)
		dprint("register class error\n");
	return 0;
}

int dmx_unregist_dmx_class(void)
{
	class_unregister(&aml_dmx_class);
	return 0;
}
