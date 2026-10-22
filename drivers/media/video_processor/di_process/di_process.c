// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/amlogic/major.h>
#include <linux/platform_device.h>
#include <linux/of_platform.h>
#include <linux/of.h>
#include <linux/sysfs.h>
#include <linux/time.h>
#include <linux/uaccess.h>
#include <linux/file.h>
#include <uapi/linux/sched/types.h>
#include <linux/amlogic/meson_uvm_core.h>
#include <linux/sched/clock.h>
#include <linux/sync_file.h>
#include <linux/delay.h>
#include <linux/videodev2.h>
#include <linux/vmalloc.h>
#include <linux/amlogic/aml_sync_api.h>
#include <linux/compat.h>
#include <linux/of.h>
#include <linux/amlogic/cpu_version.h>

#include "di_process.h"
#include "di_proc_file.h"

#define DI_PROCESS_DEVICE_NAME   "di_process-dev"
#define WAIT_THREAD_STOPPED_TIMEOUT 20
#define WAIT_READY_Q_TIMEOUT 100
#define MAX_RECEIVE_WAIT_TIME 15  /*15ms*/
#define DI_INSTANCE_COUNT 2

#define BACKEND_PRELINK_MEM		10
#define BACKEND_POSTLINK_MEM	28
#define BACKEND_NORMAL_MEM		38
#define BACKEND_4K_NONLINK_MEM		72
#define BACKEND_4K_PRELINK_MEM		62
#define BACKEND_DECOUNTER_MEM		16

static u32 di_process_instance_num = DI_INSTANCE_COUNT;
static u32 print_flag[DI_INSTANCE_COUNT];
static u32 total_get_count;
static u32 total_put_count;
static u32 total_src_get_count;
static u32 total_src_put_count;
u32 total_fill_count;
static u32 total_fill_done_count;
static u32 total_empty_count;
static u32 total_empty_done_count;
static void *timeline[DI_INSTANCE_COUNT];
static u32 cur_streamline_val[DI_INSTANCE_COUNT];
static u32 q_dropped = 1;
static u32 di_pre_buf_count = 4;
static u32 di_post_buf_count = 4;
static u32 di_pre_buf_count_postlink = 7;
static u32 compression_ratio_limit;
static u32 di_rotate_enable;
static u32 di_rotate[DI_INSTANCE_COUNT];
static u32 di_force_rotate;
static int di_keep_memory;
u32 dp_buf_mgr_print_flag;
static u32 pause_frame_count = 5;
static u32 send_frame_on_pause;

static DEFINE_MUTEX(di_process_mutex);

static int dp_print(int index, int debug_flag, const char *fmt, ...)
{
	if (index >= DI_INSTANCE_COUNT || index < 0)
		return -1;

	if ((print_flag[index] & debug_flag) ||
	    debug_flag == PRINT_ERROR) {
		unsigned char buf[256];
		int len = 0;
		va_list args;

		va_start(args, fmt);
		len = sprintf(buf, "dp:[%d]", index);
		vsnprintf(buf + len, 256 - len, fmt, args);
		if (debug_flag == PRINT_ERROR)
			pr_err("%s", buf);
		else
			pr_info("%s", buf);
		va_end(args);
	}
	return 0;
}

static struct di_process_port_s ports[] = {
	{
		.name = "di_process.0",
		.index = 0,
		.open_count = 0,
	},
	{
		.name = "di_process.1",
		.index = 1,
		.open_count = 0,
	},
	{
		.name = "di_process.2",
		.index = 2,
		.open_count = 0,
	},
};

static void dp_timeline_create(int index)
{
	const char *tl_name = "dp_timeline_0";

	if (index == 0)
		tl_name = "dp_timeline_0";
	else if (index == 1)
		tl_name = "dp_timeline_1";

	cur_streamline_val[index] = 0;
	timeline[index] = aml_sync_create_timeline(tl_name);
	dp_print(index, PRINT_FENCE,
		 "timeline create tlName =%s, timeline=%p\n",
		 tl_name, timeline[index]);
}

static int dp_timeline_create_fence(struct di_process_dev *dev)
{
	int out_fence_fd = -1;
	u32 pt_val = 0;

	pt_val = cur_streamline_val[dev->index] + 1;
	dp_print(dev->index, PRINT_FENCE, "creat fence: pt_val %d", pt_val);

	out_fence_fd = aml_sync_create_fence(timeline[dev->index], pt_val);
	if (out_fence_fd >= 0) {
		cur_streamline_val[dev->index]++;
		dev->fence_creat_count++;
	} else {
		dp_print(dev->index, PRINT_ERROR,
			 "create fence returned %d", out_fence_fd);
	}
	return out_fence_fd;
}

static void dp_timeline_increase(struct di_process_dev *dev,
				    unsigned int value)
{
	aml_sync_inc_timeline(timeline[dev->index], value);
	dev->fence_release_count += value;
	dp_print(dev->index, PRINT_FENCE,
		"release fence: fen_creat_cnt=%lld,fen_release_cnt=%lld\n",
		dev->fence_creat_count,
		dev->fence_release_count);
}

static struct file_private_data *dp_get_file_private(struct di_process_dev *dev,
						      struct file *file_vf)
{
	struct file_private_data *file_private_data;
	struct uvm_hook_mod *uhmod;

	if (!file_vf) {
		dp_print(dev->index, PRINT_ERROR, "%s: NULL param.\n", __func__);
		return NULL;
	}

	if (is_v4lvideo_buf_file(file_vf)) {
		file_private_data = (struct file_private_data *)(file_vf->private_data);
	} else {
		uhmod = uvm_get_hook_mod((struct dma_buf *)(file_vf->private_data),
			VF_PROCESS_V4LVIDEO);
		if (!uhmod) {
			dp_print(dev->index, PRINT_ERROR, "hook mod is NULL\n");
			file_private_data =  NULL;
		} else {
			file_private_data = uhmod->arg;
			uvm_put_hook_mod((struct dma_buf *)(file_vf->private_data),
				VF_PROCESS_V4LVIDEO);
		}
	}

	if (IS_ERR_OR_NULL(file_private_data))
		dp_print(dev->index, PRINT_ERROR, "dma file file_private_data is NULL\n");
	else
		dp_print(dev->index, PRINT_OTHER, "%s: file_private_data is %px.\n",
			__func__, file_private_data);

	return file_private_data;
}

static struct vframe_s *get_vf_from_file(struct di_process_dev *dev,
					 struct file *file_vf)
{
	struct vframe_s *vf = NULL;
	bool is_dec_vf = false;
	bool is_v4l_vf = false;
	struct file_private_data *file_private_data = NULL;

	if (IS_ERR_OR_NULL(dev) || IS_ERR_OR_NULL(file_vf)) {
		dp_print(dev->index, PRINT_ERROR,
			"%s: invalid param.\n",
			__func__);
		return vf;
	}

	is_dec_vf = is_valid_mod_type(file_vf->private_data, VF_SRC_DECODER);
	is_v4l_vf = is_valid_mod_type(file_vf->private_data, VF_PROCESS_V4LVIDEO);

	if (is_dec_vf) {
		dp_print(dev->index, PRINT_OTHER, "vf is from decoder\n");
		vf =
		dmabuf_get_vframe((struct dma_buf *)(file_vf->private_data));
		if (!vf) {
			dp_print(dev->index, PRINT_ERROR, "vf is NULL.\n");
			return vf;
		}

		dp_print(dev->index, PRINT_OTHER,
			"vframe_type = 0x%x, vframe_flag = 0x%x.\n",
			vf->type,
			vf->flag);
		dmabuf_put_vframe((struct dma_buf *)(file_vf->private_data));
		if (vf->frame_index == 0 && vf->index_disp != 0)
			vf->frame_index = vf->index_disp;
	} else if (is_v4l_vf) {
		dp_print(dev->index, PRINT_MORE, "vf is from v4lvideo\n");
		file_private_data = dp_get_file_private(dev, file_vf);
		if (!file_private_data)
			dp_print(dev->index, PRINT_ERROR,
				 "invalid fd: no uvm, no v4lvideo!!\n");
		else
			vf = &file_private_data->vf;
	}
	return vf;
}

static void video_wait_decode_fence(struct di_process_dev *dev,
				    struct vframe_s *vf)
{
	if (vf && vf->fence) {
		u64 timestamp = local_clock();
		s32 ret = dma_fence_wait_timeout(vf->fence, false, 2000);

		dp_print(dev->index, PRINT_FENCE,
			 "%s, fence %lx, state: %d, wait cost time: %lld ns\n",
			 __func__, (ulong)vf->fence, ret,
			 local_clock() - timestamp);
		vf->fence = NULL;
	} else {
		dp_print(dev->index, PRINT_MORE,
			 "decoder fence is NULL\n");
	}
}

int get_di_process_need_mem(int width, int height, int source_type)
{
	bool prelink_enable = 0, postlink_enable = 0, enable_4k_input = 0, decounter_enable = 0;
	bool nr_enable = 0;
	int di_need_mem = 0;
	int di_still_need_mem = 0;
	int cpu_type = 0;

	prelink_enable = dim_get_pre_link();
	postlink_enable = dim_get_post_link();

	cpu_type = get_cpu_type();
	if (cpu_type == MESON_CPU_MAJOR_ID_T3 ||
		cpu_type == MESON_CPU_MAJOR_ID_T3X ||
		cpu_type == MESON_CPU_MAJOR_ID_T5M ||
		cpu_type == MESON_CPU_MAJOR_ID_T5W ||
		cpu_type == MESON_CPU_MAJOR_ID_T5)
		decounter_enable = true;

	if (cpu_type == MESON_CPU_MAJOR_ID_TXHD ||
		cpu_type == MESON_CPU_MAJOR_ID_T5 ||
		cpu_type == MESON_CPU_MAJOR_ID_T5D ||
		cpu_type == MESON_CPU_MAJOR_ID_T7 ||
		cpu_type == MESON_CPU_MAJOR_ID_T5W ||
		cpu_type == MESON_CPU_MAJOR_ID_S5 ||
		cpu_type == MESON_CPU_MAJOR_ID_T5M ||
		cpu_type == MESON_CPU_MAJOR_ID_T3X ||
		cpu_type == MESON_CPU_MAJOR_ID_TXHD2 ||
		cpu_type == MESON_CPU_MAJOR_ID_T6D)
		nr_enable = true;

	if (width > 1920 && height > 1080)
		enable_4k_input = 1;
	if (enable_4k_input == 0) {
		if (source_type == 0) {
			if (!nr_enable)
				di_need_mem = 0;
			else if (prelink_enable)
				di_need_mem = BACKEND_PRELINK_MEM;
			else
				di_need_mem = BACKEND_NORMAL_MEM;
		} else {
			if (postlink_enable)
				di_need_mem = BACKEND_POSTLINK_MEM;
			else
				di_need_mem = BACKEND_NORMAL_MEM;
		}
		if (decounter_enable)
			di_need_mem += BACKEND_DECOUNTER_MEM;
	} else {
		if (source_type == 0) {
			if (!nr_enable)
				di_need_mem = 0;
			else if (prelink_enable)
				di_need_mem = BACKEND_4K_PRELINK_MEM;
			else
				di_need_mem = BACKEND_4K_NONLINK_MEM;
		} else {
			di_need_mem = 0;
		}
	}

	di_still_need_mem = di_need_mem - di_keep_memory;

	di_keep_memory = di_need_mem;
	pr_info("dp: get di backend mem:%d still need: %d\n",
		di_need_mem, di_still_need_mem);

	return di_still_need_mem;
}
EXPORT_SYMBOL(get_di_process_need_mem);

static struct file *dp_get_file_ext(struct di_process_dev *dev, struct file *file_vf)
{
	if (!file_vf) {
		dp_print(dev->index, PRINT_ERROR, "%s: NULL param.\n", __func__);
		return NULL;
	}

	get_file(file_vf);
	dp_print(dev->index, PRINT_OTHER, "%s:get_file=%px, file_count=%ld\n",
		__func__, file_vf, file_count(file_vf));
	total_get_count++;
	total_src_get_count++;
	dev->fget_count++;

	dp_print(dev->index, PRINT_OTHER, "%s:fget_count=%lld.\n",
		__func__, dev->fget_count);
	return file_vf;
}

static struct file *dp_get_file(struct di_process_dev *dev, int fd)
{
	struct file *file_vf = NULL;

	file_vf = fget(fd);
	if (!file_vf) {
		dp_print(dev->index, PRINT_ERROR, "fget fd fail\n");
		return NULL;
	}

	dp_print(dev->index, PRINT_OTHER, "%s:get_file=%px, file_count=%ld\n",
		__func__, file_vf, file_count(file_vf));
	total_get_count++;
	total_src_get_count++;
	dev->fget_count++;

	dp_print(dev->index, PRINT_OTHER, "%s:fget_count=%lld.\n",
		__func__, dev->fget_count);
	return file_vf;
}

void dp_put_file_ext(int dev_index, struct file *file_vf)
{
	if (!file_vf) {
		pr_err("file is NULL!!!\n");
		return;
	}

	dp_print(dev_index, PRINT_OTHER, "%s:put_file=%px, file_count=%ld\n",
		__func__, file_vf, file_count(file_vf));

	fput(file_vf);
	total_put_count++;
	total_src_put_count++;
}
EXPORT_SYMBOL(dp_put_file_ext);

static void dp_put_file(struct di_process_dev *dev, struct file *file_vf)
{
	if (!file_vf) {
		pr_err("file is NULL!!!\n");
		return;
	}

	dp_put_file_ext(dev->index, file_vf);
	dev->fput_count++;
	dp_print(dev->index, PRINT_OTHER, "%s:fput_count=%lld.\n",
		__func__, dev->fput_count);
}

static int init_dummy_vf_param(struct di_process_dev *dev, struct vframe_s *src_vf)
{
	struct userdata_param_t *userdata = NULL;
	u32 sei_size = 0;
	char *sei_ptr = NULL;
	char *temp = NULL;

	if (!dev || !src_vf) {
		pr_err("%s: param is invalid.\n", __func__);
		return -EINVAL;
	}

	//hdr10p_data
	if (src_vf->hdr10p_data_size > 0 &&
		src_vf->hdr10p_data_size <= 128 &&
		src_vf->hdr10p_data_buf) {
		temp = kmalloc(src_vf->hdr10p_data_size, GFP_KERNEL);
		if (temp) {
			memset(temp, 0, src_vf->hdr10p_data_size);
			memcpy(temp, src_vf->hdr10p_data_buf, src_vf->hdr10p_data_size);
			dev->dummy_vf.hdr10p_data_size = src_vf->hdr10p_data_size;
			dev->dummy_vf.hdr10p_data_buf = temp;
		} else {
			dp_print(dev->index, PRINT_ERROR, "alloc hdr10+ failed.\n");
			dev->dummy_vf.hdr10p_data_size = 0;
			dev->dummy_vf.hdr10p_data_buf = NULL;
		}
	} else {
		dp_print(dev->index, PRINT_ERROR, "no hdr10+ data.\n");
		dev->dummy_vf.hdr10p_data_size = 0;
		dev->dummy_vf.hdr10p_data_buf = NULL;
	}

	//meta_data
	if (src_vf->src_fmt.sei_magic_code == SEI_MAGIC_CODE) {
		sei_ptr = (char *)get_sei_from_src_fmt(src_vf, &sei_size);
		if (sei_ptr && sei_size) {
			temp = kmalloc(sei_size, GFP_KERNEL);
			if (temp) {
				memset(temp, 0, sei_size);
				memcpy(temp, sei_ptr, sei_size);
				dev->dummy_vf.src_fmt.sei_size = sei_size;
				dev->dummy_vf.src_fmt.sei_ptr = temp;
			} else {
				dp_print(dev->index, PRINT_ERROR, "alloc meta failed.\n");
				dev->dummy_vf.src_fmt.sei_size = 0;
				dev->dummy_vf.src_fmt.sei_ptr = NULL;
				dev->dummy_vf.src_fmt.sei_magic_code = 0;
			}
		} else {
			dp_print(dev->index, PRINT_ERROR, "invalid meta_data.\n");
			dev->dummy_vf.src_fmt.sei_size = 0;
			dev->dummy_vf.src_fmt.sei_ptr = NULL;
			dev->dummy_vf.src_fmt.sei_magic_code = 0;
		}
	} else {
		dp_print(dev->index, PRINT_ERROR, "no meta_data.\n");
		dev->dummy_vf.src_fmt.sei_size = 0;
		dev->dummy_vf.src_fmt.sei_ptr = NULL;
		dev->dummy_vf.src_fmt.sei_magic_code = 0;
	}

	//user_data
	if (is_ud_param_valid(src_vf->vf_ud_param)) {
		dp_print(dev->index, PRINT_OTHER, "has ud\n");
		userdata = &src_vf->vf_ud_param.ud_param;
		if (userdata->pbuf_addr &&
			userdata->buf_len > 0 &&
			userdata->buf_len <= VF_UD_MAX_SIZE) {
			temp = kmalloc(userdata->buf_len, GFP_KERNEL);
			if (temp) {
				memset(temp, 0, userdata->buf_len);
				memcpy(temp, userdata->pbuf_addr, userdata->buf_len);
				dev->dummy_vf.vf_ud_param.ud_param.pbuf_addr = temp;
			} else {
				dp_print(dev->index, PRINT_ERROR, "alloc ud failed.\n");
				dev->dummy_vf.vf_ud_param.magic_code = 0;
				dev->dummy_vf.vf_ud_param.ud_param.pbuf_addr = NULL;
			}
		} else {
			dp_print(dev->index, PRINT_ERROR, "invalid ud param.\n");
			dev->dummy_vf.vf_ud_param.magic_code = 0;
			dev->dummy_vf.vf_ud_param.ud_param.pbuf_addr = NULL;
		}
	} else {
		dp_print(dev->index, PRINT_ERROR, "no ud.\n");
		dev->dummy_vf.vf_ud_param.magic_code = 0;
		dev->dummy_vf.vf_ud_param.ud_param.pbuf_addr = NULL;
	}

	return 0;
}

static int uninit_dummy_vf_param(struct di_process_dev *dev)
{
	if (!dev) {
		pr_err("%s: param is invalid.\n", __func__);
		return -EINVAL;
	}

	dp_print(dev->index, PRINT_OTHER, "free dummy frame alloc buf.\n");
	kfree(dev->dummy_vf.hdr10p_data_buf);
	dev->dummy_vf.hdr10p_data_buf = NULL;

	kfree(dev->dummy_vf.src_fmt.sei_ptr);
	dev->dummy_vf.src_fmt.sei_ptr = NULL;

	kfree(dev->dummy_vf.vf_ud_param.ud_param.pbuf_addr);
	dev->dummy_vf.vf_ud_param.ud_param.pbuf_addr = NULL;

	return 0;
}

int get_received_frame_free_index(struct di_process_dev *dev)
{
	int i = 0;
	int j = 0;

	while (1) {
		for (i = 0; i < DIPR_POOL_SIZE; i++) {
			if (!atomic_read(&dev->received_frame[i].on_use))
				break;
		}
		if (i == DIPR_POOL_SIZE) {
			j++;
			if (j > WAIT_READY_Q_TIMEOUT) {
				dp_print(dev->index, PRINT_ERROR,
					"receive_q is full, wait timeout!\n");
				return -1;
			}
			usleep_range(1000 * MAX_RECEIVE_WAIT_TIME,
				     1000 * (MAX_RECEIVE_WAIT_TIME + 1));
			dp_print(dev->index, PRINT_ERROR,
				"receive_q is full!!! need wait =%d\n", j);
			continue;
		} else {
			break;
		}
	}
	return i;
}

int get_di_out_buf_free_index(struct di_process_dev *dev)
{
	int i = 0;
	int j = 0;

	while (1) {
		for (i = 0; i < DIPR_POOL_SIZE; i++) {
			if (!atomic_read(&dev->di_out_buf[i].on_use))
				break;
		}
		if (i == DIPR_POOL_SIZE) {
			j++;
			if (j > WAIT_READY_Q_TIMEOUT) {
				dp_print(dev->index, PRINT_ERROR,
					"di_out_buf is full, wait timeout!\n");
				return -1;
			}
			usleep_range(1000 * MAX_RECEIVE_WAIT_TIME,
				     1000 * (MAX_RECEIVE_WAIT_TIME + 1));
			dp_print(dev->index, PRINT_ERROR,
				"di_out_buf is full!!! need wait =%d\n", j);
			continue;
		} else {
			break;
		}
	}
	return i;
}

static void pop_di_out_q(struct di_process_dev *dev, struct di_buffer *di_buf)
{
	struct di_out_buf_t *di_out_buf = NULL;
	int i = 0;

	mutex_lock(&dev->mutex_di_out);
	i = kfifo_len(&dev->di_out_q);
	while (i > 0) {
		if (kfifo_get(&dev->di_out_q, &di_out_buf)) {
			if (di_buf == di_out_buf->di_buf) {
				atomic_set(&di_out_buf->on_use, false);
				break;
			}
			if (!kfifo_put(&dev->di_out_q, di_out_buf))
				dp_print(dev->index, PRINT_ERROR, "di_out_q is full!\n");
		}
		i--;
	}
	mutex_unlock(&dev->mutex_di_out);
	if (i == 0)
		dp_print(dev->index, PRINT_ERROR, "not find di_buf in di_out_q\n");
}

static int check_dropped(struct di_process_dev *dev, struct uvm_di_mgr_t *uvm_di_mgr,
	struct vframe_s *vf)
{
	int index_diff = 0;
	struct dp_buf_mgr_t *buf_mgr;

	if (uvm_di_mgr) {
		buf_mgr = uvm_di_mgr->buf_mgr;
	} else {
		dp_print(dev->index, PRINT_ERROR, "uvm_di_mgr is NULL.\n");
		return 0;
	}

	if (dev->last_dec_type != buf_mgr->dec_type ||
		dev->last_instance_id != buf_mgr->instance_id ||
		dev->last_buf_mgr_reset_id != buf_mgr->reset_id) {
		dp_print(dev->index, PRINT_OTHER, "dec instance changed\n");

		dev->last_dec_type = buf_mgr->dec_type;
		dev->last_instance_id = buf_mgr->instance_id;
		dev->last_buf_mgr_reset_id = buf_mgr->reset_id;
		dev->last_frame_index = vf->frame_index;
	} else {
		index_diff = vf->frame_index - dev->last_frame_index;

		dev->last_dec_type = buf_mgr->dec_type;
		dev->last_instance_id = buf_mgr->instance_id;
		dev->last_buf_mgr_reset_id = buf_mgr->reset_id;
		dev->last_frame_index = vf->frame_index;
		return index_diff - 1;
	}
	return 0;
}

static int queue_input_to_di(struct di_process_dev *dev, struct vframe_s *vf,
	bool dropped, struct file *src_file, bool dummy, u32 pq_option_val)
{
	struct di_buffer *di_buf = NULL;
	int ret;

	if (!kfifo_get(&dev->di_input_free_q, &di_buf)) {
		dp_print(dev->index, PRINT_ERROR, "get di_input_free_q err !!!\n");
		return -1;
	}

	di_buf->vf = vf;
	di_buf->flag = 0;
	di_buf->caller_mng.queued = true;
	di_buf->caller_mng.dropped = dropped;
	di_buf->caller_mng.dummy = dummy;
	di_buf->caller_mng.src_file = src_file;
	di_buf->caller_mng.pq_option_flag = pq_option_val;

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, magic_code=0x%x, ud_addr=%p, ud_len=%d.\n",
		__func__,
		vf->frame_index,
		vf->vf_ud_param.magic_code,
		vf->vf_ud_param.ud_param.pbuf_addr,
		vf->vf_ud_param.ud_param.buf_len);

	if (vf->type & VIDTYPE_FORCE_SIGN_IP_JOINT) {
		vf->type &= ~VIDTYPE_FORCE_SIGN_IP_JOINT;
		dp_print(dev->index, PRINT_OTHER, "rm IP_JOINT type\n");
	}

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, queued=%d, dropped=%d, dummy=%d, pq_option=0x%x, file:%px.\n",
		__func__,
		vf->frame_index,
		di_buf->caller_mng.queued,
		di_buf->caller_mng.dropped,
		di_buf->caller_mng.dummy,
		di_buf->caller_mng.pq_option_flag,
		di_buf->caller_mng.src_file);

	ret = di_empty_input_buffer(dev->di_index, di_buf);
	if (ret != 0) {
		di_buf->caller_mng.queued = false;
		dp_print(dev->index, PRINT_ERROR,
			"%s err: ret=%d, di_index=%d\n", __func__, ret, dev->di_index);
		return ret;
	}
	dev->empty_count++;
	total_empty_count++;

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, empty_count = %lld, %d\n",
		__func__,
		vf->frame_index,
		dev->empty_count,
		total_empty_count);

	return 0;
}

static enum DI_ERRORTYPE queue_outbuf_to_di(struct di_process_dev *dev, struct di_buffer *di_buf)
{
	enum DI_ERRORTYPE ret = 0;

	ret = di_fill_output_buffer(dev->di_index, di_buf);

	dev->fill_count++;
	total_fill_count++;
	dp_print(dev->index, PRINT_OTHER, "qbuf done: fill_count=%lld, total_fill_count=%d\n",
		dev->fill_count, total_fill_count);
	return ret;
}

static void di_process_task(struct di_process_dev *dev)
{
	struct vframe_s *vf = NULL;
	struct file *file_vf = NULL;
	struct received_frame_t *received_frame = NULL;
	struct uvm_di_mgr_t *uvm_di_mgr = NULL;
	int drop_count;
	bool is_i_frame;
	struct vframe_s *vf_1;
	struct vframe_s *vf_2;
	struct file *file_1 = NULL;
	struct file *file_2 = NULL;
	int ret;
	struct di_buffer *di_buf;
	bool need_q_drop = true;
	int need_process_count;
	bool dummy;
	u32 pq_option = 0;

	if (!kfifo_peek(&dev->di_input_free_q, &di_buf)) {
		dp_print(dev->index, PRINT_ERROR, "di_input_free_q empty\n");
		usleep_range(2000, 3000);
		return;
	}

	if (!kfifo_get(&dev->receive_q, &received_frame)) {
		dp_print(dev->index, PRINT_ERROR, "task: get frame failed\n");
		usleep_range(2000, 3000);
		return;
	}

	if (IS_ERR_OR_NULL(received_frame)) {
		dp_print(dev->index, PRINT_ERROR,
			 "task: get received_frames is NULL\n");
		return;
	}

	file_vf = received_frame->file_vf;
	vf = received_frame->vf;
	dummy = received_frame->dummy;
	pq_option = received_frame->pq_option_val;
	if (!vf) {
		dp_print(dev->index, PRINT_ERROR, "%s:vf is NULL\n", __func__);
		return;
	}

	if (!file_vf && !dummy)
		dp_print(dev->index, PRINT_ERROR, "file_vf is NULL\n");

	is_i_frame = vf->type & VIDTYPE_INTERLACE_TOP;

	if (dummy) {
		drop_count = 0;
	} else {
		uvm_di_mgr = get_uvm_di_mgr(file_vf);
		drop_count = check_dropped(dev, uvm_di_mgr, vf);
	}

	need_process_count = DIPR_POOL_SIZE - kfifo_len(&dev->di_input_free_q);
	dp_print(dev->index, PRINT_OTHER, "need_process_count %d\n", need_process_count);
	if (need_process_count > 2) {
		need_q_drop = false;
		dp_print(dev->index, PRINT_OTHER, "too many buf need process, so not q_drop\n");
	}

	if (is_i_frame && drop_count && q_dropped && need_q_drop) {
		dp_print(dev->index, PRINT_OTHER, "drop count %d\n", drop_count);
		buf_mgr_file_lock(uvm_di_mgr);
		ret = di_get_ref_vf(file_vf, &vf_1, &vf_2, &file_1, &file_2);
		if (ret)
			dp_print(dev->index, PRINT_ERROR, "di_get_ref_vf failed.\n");

		/*err frame not to di*/
		if (vf_1 && (vf_1->frame_type & V4L2_BUF_FLAG_ERROR)) {
			dp_print(dev->index, PRINT_OTHER, "vf_1 is error frame, skip\n");
			vf_1 = NULL;
			file_1 = NULL;
		}
		if (vf_2 && (vf_2->frame_type & V4L2_BUF_FLAG_ERROR)) {
			dp_print(dev->index, PRINT_OTHER, "vf_2 is error frame, skip\n");
			vf_2 = NULL;
			file_2 = NULL;
		}

		/*this time file_1 or file_2 has been free, it will panic when get file*/
		if (drop_count == 1) {
			if (vf_1 && file_1) {
				get_file(file_1);
				buf_mgr_file_unlock(uvm_di_mgr);
				video_wait_decode_fence(dev, vf_1);
				ret = queue_input_to_di(dev, vf_1, true, file_1, false, pq_option);
				if (ret != 0)
					fput(file_1);
			} else {
				buf_mgr_file_unlock(uvm_di_mgr);
				dp_print(dev->index, PRINT_ERROR, "drop 1 but not find ref\n");
			}
		} else if (drop_count == 2) {
			if (vf_1 && vf_2 && file_1 && file_2) {
				get_file(file_1);
				get_file(file_2);
				buf_mgr_file_unlock(uvm_di_mgr);
				video_wait_decode_fence(dev, vf_2);
				ret = queue_input_to_di(dev, vf_2, true, file_2, false, pq_option);
				if (ret != 0)
					fput(file_1);
				video_wait_decode_fence(dev, vf_1);
				ret = queue_input_to_di(dev, vf_1, true, file_1, false, pq_option);
				if (ret != 0)
					fput(file_2);
			} else if (vf_1 && file_1 && (!vf_2 || !file_2)) {
				get_file(file_1);
				buf_mgr_file_unlock(uvm_di_mgr);
				video_wait_decode_fence(dev, vf_1);
				ret = queue_input_to_di(dev, vf_1, true, file_1, false, pq_option);
				if (ret != 0)
					fput(file_1);
			} else {
				buf_mgr_file_unlock(uvm_di_mgr);
				dp_print(dev->index, PRINT_ERROR, "drop 2 but not find ref\n");
			}
		} else {
			buf_mgr_file_unlock(uvm_di_mgr);
			dp_print(dev->index, PRINT_OTHER, "drop too many frame\n");
		}
	}

	received_frame->file_vf = NULL;
	received_frame->vf = NULL;
	received_frame->dummy = false;
	received_frame->pq_option_val = 0;
	atomic_set(&received_frame->on_use, false);

	if (!dummy) {
		video_wait_decode_fence(dev, vf);
		ret = queue_input_to_di(dev, vf, false, file_vf, false, pq_option);
		if (ret)
			di_processed_checkin_cancel(file_vf, dev->index);
	} else {
		queue_input_to_di(dev, vf, true, file_vf, true, pq_option);
	}
}

static void queue_repeat_frame_to_di(struct di_process_dev *dev)
{
	int ret = 0;
	struct vframe_s *vf = NULL;
	struct file *file = NULL;
	bool vf_from_player = true;

	if (!dev || !dev->inited || !dev->last_file || !send_frame_on_pause)
		return;

	file = dev->last_file;
	get_file(file);
	vf = get_vf_from_file(dev, file);
	if (!vf) {
		dp_print(dev->index, PRINT_OTHER, "fd no vf, bypass\n");
		fput(file);
		return;
	}

	if (vf->source_type == VFRAME_SOURCE_TYPE_HDMI ||
		vf->source_type == VFRAME_SOURCE_TYPE_CVBS ||
		vf->source_type == VFRAME_SOURCE_TYPE_TUNER ||
		vf->source_type == VFRAME_SOURCE_TYPE_DTV)
		vf_from_player = false;

	if (vf->type & VIDTYPE_INTERLACE || !vf_from_player) {
		fput(file);
		return;
	}

	dp_print(dev->index, PRINT_OTHER, "%s, vf:%px, type_ext:0x%x, dpss_flag:0x%x.\n",
		__func__, vf, vf->type_ext, vf->dpss_flg);

	vf->type_ext |= VIDTYPE_EXT_PAUSE_FRAME;
	ret = queue_input_to_di(dev, vf, true, file, false, 0);
	if (ret != 0) {
		dp_print(dev->index, PRINT_ERROR, "queue repeat frame failed.\n");
		fput(file);
	}

	dev->q_repeat_frame_done = true;
}

static void di_process_wait_event(struct di_process_dev *dev)
{
	wait_event_interruptible_timeout(dev->wq,
					 kfifo_len(&dev->receive_q) > 0 ||
					 dev->thread_need_stop ||
					 dev->need_queue_frame,
					 msecs_to_jiffies(5000));
}

static int di_process_thread(void *data)
{
	struct di_process_dev *dev = data;

	dp_print(dev->index, PRINT_OTHER, "thread: started\n");

	dev->thread_stopped = 0;
	while (1) {
		if (kthread_should_stop())
			break;

		if (kfifo_len(&dev->receive_q) == 0)
			di_process_wait_event(dev);

		if (kthread_should_stop())
			break;

		if (kfifo_len(&dev->receive_q) > 0)
			di_process_task(dev);

		if (READ_ONCE(dev->need_queue_frame)) {
			queue_repeat_frame_to_di(dev);
			WRITE_ONCE(dev->need_queue_frame, false);
		}
	}
	dev->thread_stopped = 1;
	dp_print(dev->index, PRINT_OTHER, "thread: exit\n");
	return 0;
}

/*empty done and fill done when di internal bypass*/
int process_di_done_buf(struct di_process_dev *dev, struct di_buffer *buf, bool is_emptydone)
{
	int ret = 0;

	if (buf->caller_mng.dummy)
		uninit_dummy_vf_param(dev);

	if (!kfifo_put(&dev->di_input_free_q, buf))
		dp_print(dev->index, PRINT_ERROR, "%s: put di_input_free_q fail\n", __func__);

	buf->caller_mng.queued = false;

	if (!buf->caller_mng.dropped) {
		ret = di_processed_checkin_channel(buf->caller_mng.src_file, dev->index);
		if (ret)
			dp_print(dev->index, PRINT_ERROR, "%s: processed_checkin fail\n", __func__);

		if (is_emptydone) {
			dp_put_file(dev, buf->caller_mng.src_file);
		} else {
			/*bypass and di vf include dec vf, need put dec file after displayed*/
			if ((buf->flag & DI_FLAG_BUF_BY_PASS) ||
			   (buf->vf->flag & VFRAME_FLAG_DOUBLE_FRAM) ||
			   ((buf->vf->type & VIDTYPE_DI_PW) && (buf->vf->type & VIDTYPE_COMPRESS)))
				dp_print(dev->index, PRINT_OTHER,
					"need use DW vf, not put %px.\n",
					buf->caller_mng.src_file);
			else
				dp_put_file(dev, buf->caller_mng.src_file);
		}
	}

	return ret;
}

enum DI_ERRORTYPE dp_empty_input_done(struct di_buffer *buf)
{
	struct di_process_dev *dev = NULL;
	int ret;

	if (!buf) {
		pr_err("%s: di_buffer is NULL\n", __func__);
		return 0;
	}

	dev = (struct di_process_dev *)(buf->caller_data);
	if (!dev) {
		pr_err("%s: dev is NULL\n", __func__);
		return 0;
	}

	dp_print(dev->index, PRINT_OTHER, "%s: buf->flag: 0x%x.\n", __func__, buf->flag);
	if (buf->flag & DI_FLAG_EOS)
		dp_print(dev->index, PRINT_ERROR, "%s: eos\n", __func__);

	if (buf->flag & DI_FLAG_BUF_BY_PASS) {
		dp_print(dev->index, PRINT_OTHER, "%s: di driver bypass\n", __func__);
		return 0;
	}

	if (!buf->vf) {
		dp_print(dev->index, PRINT_ERROR, "%s: vf is NULL\n", __func__);
		return 0;
	}

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, queued=%d, dropped=%d, dummy=%d,file:%px.\n",
		__func__,
		buf->vf->frame_index,
		buf->caller_mng.queued,
		buf->caller_mng.dropped,
		buf->caller_mng.dummy,
		buf->caller_mng.src_file);

	if (buf->caller_mng.dropped && !buf->caller_mng.dummy) {
		dp_print(dev->index, PRINT_OTHER, "%s: fput drop file %px\n",
			__func__, buf->caller_mng.src_file);
		fput(buf->caller_mng.src_file);
	}

	dev->empty_done_count++;
	total_empty_done_count++;

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, empty_done_count=%lld, total_empty_done_count=%d\n",
		__func__,
		buf->vf->frame_index,
		dev->empty_done_count,
		total_empty_done_count);

	ret = process_di_done_buf(dev, buf, true);

	return ret;
}

enum DI_ERRORTYPE dp_fill_output_done(struct di_buffer *buf)
{
	struct di_process_dev *dev = NULL;
	struct dma_buf *dmabuf;
	struct file_private_data *private_data = NULL;
	bool di_bypass = false;
	struct vframe_s *dec_vf = NULL;
	int di_out_index;
	enum DI_ERRORTYPE ret = 0;

	if (!buf) {
		pr_err("%s: di_buffer is NULL\n", __func__);
		return 0;
	}

	dev = (struct di_process_dev *)(buf->caller_data);
	if (!dev) {
		pr_err("%s: dev is NULL\n", __func__);
		return 0;
	}

	if (!buf->vf) {
		dp_print(dev->index, PRINT_ERROR, "%s: vf is NULL\n", __func__);
		return 0;
	}

	if (buf->flag & DI_FLAG_EOS)
		dp_print(dev->index, PRINT_ERROR, "%s: eos\n", __func__);

	if (buf->flag & DI_FLAG_BUF_BY_PASS) {
		di_bypass = true;
		dp_print(dev->index, PRINT_OTHER, "%s: di bypass\n", __func__);
	} else {
		dev->fill_done_count++;
		total_fill_done_count++;
	}

	if (!dev->first_out)
		dp_print(dev->index, PRINT_OTHER, "%s: DI output first frame\n", __func__);

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, queued=%d, dropped=%d, dummy=%d,file:%px.\n",
		__func__,
		buf->vf->frame_index,
		buf->caller_mng.queued,
		buf->caller_mng.dropped,
		buf->caller_mng.dummy,
		buf->caller_mng.src_file);

	if (buf->caller_mng.dummy) {
		dev->first_out = true;
		dp_print(dev->index, PRINT_OTHER, "dummy frame out\n");
	} else {
		if (di_bypass)
			dev->di_module_bypass = true;
		else
			dev->di_module_bypass = false;

	}

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, flag=%x, type=%x, fill_done_count =%lld, %d\n",
		__func__,
		buf->vf->frame_index,
		buf->flag,
		buf->vf->type,
		dev->fill_done_count,
		total_fill_done_count);

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, magic_code=0x%x, ud_addr=%p, ud_len=%d.\n",
		__func__,
		buf->vf->frame_index,
		buf->vf->vf_ud_param.magic_code,
		buf->vf->vf_ud_param.ud_param.pbuf_addr,
		buf->vf->vf_ud_param.ud_param.buf_len);

	if (buf->caller_mng.dropped) {
		dp_print(dev->index, PRINT_OTHER, "%s:dropped\n", __func__);
		if (di_bypass) {
			if (!buf->caller_mng.dummy)
				fput(buf->caller_mng.src_file);
			process_di_done_buf(dev, buf, false);
		} else {
			ret = queue_outbuf_to_di(dev, buf);
			if (ret == DI_ERR_INDEX_NOT_ACTIVE) {
				dp_print(dev->index, PRINT_OTHER,
					"%s:recycle failed, release\n", __func__);
			#ifdef CONFIG_AMLOGIC_MEDIA_DEINTERLACE
				di_release_keep_buf(buf);
			#endif
			}
		}
		return 0;
	}

	if (!kfifo_get(&dev->file_wait_q, &dmabuf)) {
		dp_print(dev->index, PRINT_ERROR, "get file wait fail!!!\n");
		return -EINVAL;
	}
	private_data = v4lvideo_get_file_private_data(dmabuf->file, false);
	if (!private_data) {
		dp_print(dev->index, PRINT_ERROR, "%s:private_data is null\n", __func__);
		return 0;
	}
	dp_print(dev->index, PRINT_OTHER,
		"%s: dmabuf =%px, dmabuf->file =%px, private_data =%px, di_buffer=%px\n",
		__func__,
		dmabuf,
		dmabuf->file,
		private_data, buf);

	private_data->vf = *buf->vf;
	private_data->vf_p = (struct vframe_s *)buf;

	if ((buf->vf->type & VIDTYPE_DI_PW) && (buf->vf->type & VIDTYPE_COMPRESS)) {
		dp_print(dev->index, PRINT_OTHER, "need use dec vf.\n");
		private_data->vf.canvas0_config[0].phy_addr = 0;
		dec_vf = get_vf_from_file(dev, buf->caller_mng.src_file);
		if (dec_vf) {
			private_data->vf_ext = *dec_vf;
			private_data->vf_ext_p = dec_vf;
			private_data->vf.vf_ext = &private_data->vf_ext;
			private_data->vf.flag |= VFRAME_FLAG_DOUBLE_FRAM;
		} else {
			dp_print(dev->index, PRINT_ERROR, "%s: decoder buf is NULL.\n", __func__);
		}
	}

	if (di_bypass)
		private_data->flag = V4LVIDEO_FLAG_DI_BYPASS;
	else
		private_data->flag = V4LVIDEO_FLAG_DI_V3;
	private_data->private2 = (void *)buf;
	private_data->is_keep = true;

	if (di_bypass) {
		process_di_done_buf(dev, buf, false);
	} else {
		dp_print(dev->index, PRINT_OTHER, "%s:rotate=%d.\n", __func__, dev->di_do_rotate);
		if (dev->di_do_rotate)
			private_data->vf.type_ext |= VIDTYPE_EXT_DI_DO_ROTATE;
		/*not bypass and di vf include dec vf, need get dec file*/
		dp_print(dev->index, PRINT_OTHER,
			"%s: has dec vf, vf=%px, file=%px\n",
			__func__, buf->vf, buf->caller_mng.src_file);
		if ((buf->vf->flag & VFRAME_FLAG_DOUBLE_FRAM) ||
			((buf->vf->type & VIDTYPE_DI_PW) && (buf->vf->type & VIDTYPE_COMPRESS))) {
			dp_get_file_ext(dev, buf->caller_mng.src_file);
			update_di_process_state(buf->caller_mng.src_file);
		} else {
			dp_print(dev->index, PRINT_OTHER, "no dw vf.\n");
		}

		di_out_index = get_di_out_buf_free_index(dev);
		atomic_set(&dev->di_out_buf[di_out_index].on_use, true);
		dev->di_out_buf[di_out_index].di_buf = buf;
		dev->di_out_buf[di_out_index].private_data = private_data;
		mutex_lock(&dev->mutex_di_out);
		if (!kfifo_put(&dev->di_out_q, &dev->di_out_buf[di_out_index]))
			dp_print(dev->index, PRINT_ERROR, "put di_out_q fail\n");
		mutex_unlock(&dev->mutex_di_out);
	}

	dp_timeline_increase(dev, 1);
	return 0;
}

static void file_q_init(struct di_process_dev *dev)
{
	int i;
	struct dma_buf *dmabuf;

	INIT_KFIFO(dev->file_wait_q);
	kfifo_reset(&dev->file_wait_q);

	INIT_KFIFO(dev->file_free_q);
	kfifo_reset(&dev->file_free_q);

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		dmabuf = uvm_alloc_dmabuf(SZ_4K, 0, 0);
		if (!dmabuf_is_uvm(dmabuf))
			dp_print(dev->index, PRINT_ERROR, "dmabuf is not uvm\n");
		dp_print(dev->index, PRINT_OTHER, "dmabuf is uvm:dmabuf=%px\n", dmabuf);

		dev->out_dmabuf[i] = dmabuf;
		if (!kfifo_put(&dev->file_free_q, dev->out_dmabuf[i]))
			dp_print(dev->index, PRINT_ERROR,
				"file_free_q put fail\n");
	}
}

static void file_q_uninit(struct di_process_dev *dev)
{
	int i;

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		if (dev->out_dmabuf[i])
			dma_buf_put(dev->out_dmabuf[i]);
		else
			dp_print(dev->index, PRINT_ERROR, "unreg: dmabuf is NULL\n");
		dev->out_dmabuf[i] = NULL;
	}
}

static void di_input_free_q_init(struct di_process_dev *dev)
{
	int i = 0;

	INIT_KFIFO(dev->di_input_free_q);
	kfifo_reset(&dev->di_input_free_q);

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		dev->di_input[i].caller_data = (void *)dev;
		dev->di_input[i].caller_mng.dropped = false;
		dev->di_input[i].caller_mng.dummy = false;
		dev->di_input[i].caller_mng.queued = false;
		dev->di_input[i].caller_mng.src_file = NULL;
		//dev->di_input[i].index = i;
		kfifo_put(&dev->di_input_free_q, &dev->di_input[i]);
	}
}

static void receive_q_init(struct di_process_dev *dev)
{
	int i = 0;

	INIT_KFIFO(dev->receive_q);
	kfifo_reset(&dev->receive_q);

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		dev->received_frame[i].index = i;
		dev->received_frame[i].file_vf = NULL;
		atomic_set(&dev->received_frame[i].on_use, false);
	}
}

static void receive_q_uninit(struct di_process_dev *dev)
{
	int i = 0;
	struct received_frame_t *received_frame = NULL;

	dp_print(dev->index, PRINT_OTHER, "unit receive_q len=%d\n",
		 kfifo_len(&dev->receive_q));
	while (kfifo_len(&dev->receive_q) > 0) {
		if (kfifo_get(&dev->receive_q, &received_frame)) {
			if (!received_frame->dummy && received_frame->file_vf)
				di_processed_checkin_cancel(received_frame->file_vf, dev->index);
			dp_put_file(dev, received_frame->file_vf);
		}
	}

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		atomic_set(&dev->received_frame[i].on_use, false);
		dev->received_frame[i].file_vf = NULL;
	}
}

static void di_out_q_init(struct di_process_dev *dev)
{
	int i = 0;

	mutex_lock(&dev->mutex_di_out);
	INIT_KFIFO(dev->di_out_q);
	kfifo_reset(&dev->di_out_q);

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		dev->di_out_buf[i].index = i;
		dev->di_out_buf[i].di_buf = NULL;
		atomic_set(&dev->di_out_buf[i].on_use, false);
	}
	mutex_unlock(&dev->mutex_di_out);
}

static void di_out_q_uninit(struct di_process_dev *dev)
{
	int i = 0;
	struct di_out_buf_t *di_out_buf = NULL;
	struct vframe_s *vf;
	int keep_id;

	mutex_lock(&dev->mutex_di_out);
	dp_print(dev->index, PRINT_OTHER, "unit di_out_q len=%d\n",
		 kfifo_len(&dev->di_out_q));
	while (kfifo_len(&dev->di_out_q) > 0) {
		if (kfifo_get(&dev->di_out_q, &di_out_buf)) {
			vf = di_out_buf->di_buf->vf;
			if (vf && vf->di_flag && IS_DI_PSTLINK(vf->di_flag)) {
				keep_id = codec_mm_keeper_mask_keep_mem(vf->mem_handle,
					MEM_TYPE_CODEC_MM);
				if (keep_id > 0) {
					dp_print(dev->index, PRINT_OTHER,
						"keep ok id=%d, mem_handle=%px\n",
						keep_id, vf->mem_handle);
					di_out_buf->private_data->keep_id = keep_id;
				} else {
					dp_print(dev->index, PRINT_ERROR,
						"keep fail id=%d\n", keep_id);
				}
			}
		}
	}

	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		dev->di_out_buf[i].index = i;
		dev->di_out_buf[i].di_buf = NULL;
		atomic_set(&dev->di_out_buf[i].on_use, false);
	}
	mutex_unlock(&dev->mutex_di_out);
}

static int di_process_init(struct di_process_dev *dev)
{
	dev->di_index = -1;

	dev->di_parm.work_mode = WORK_MODE_PRE_POST;
	dev->di_parm.buffer_mode = BUFFER_MODE_ALLOC_BUF;
	dev->di_parm.output_format = DI_OUTPUT_BY_DI_DEFINE;
	dev->di_parm.ops.empty_input_done = dp_empty_input_done;
	dev->di_parm.ops.fill_output_done = dp_fill_output_done;
	dev->di_parm.caller_data = (void *)dev;
	dev->di_parm.buffer_keep = 1;

	if (di_rotate[dev->index] == DI_BACKEND_TRANSFORM_90) {
		dev->di_parm.work_mode = WORK_MODE_ROTATION;
		dev->di_do_rotate = 1;
	} else if (di_rotate[dev->index] == DI_BACKEND_TRANSFORM_270) {
		dev->di_parm.work_mode = WORK_MODE_ROTATION_270;
		dev->di_do_rotate = 1;
	}

	dev->di_index = di_create_instance(dev->di_parm);
	if (dev->di_index < 0) {
		dp_print(dev->index, PRINT_ERROR,
			  "creat di fail, di_index=%d\n",
			  dev->di_index);
		return dev->di_index;
	}
	dev->di_is_tvp = false;
	dp_print(dev->index, PRINT_OTHER,
		  "%s: di_index = %d\n", __func__, dev->di_index);

	if (di_set_buffer_num(di_post_buf_count, di_pre_buf_count) < 0)
		dp_print(dev->index, PRINT_ERROR, "%s: set DI buf num failed.\n", __func__);

	dev->inited = true;
	dev->fput_count = 0;
	dev->fget_count = 0;
	dev->empty_count = 0;
	dev->fill_count = 0;
	dev->empty_done_count = 0;
	dev->fill_done_count = 0;
	dev->fence_creat_count = 0;
	dev->fence_release_count = 0;

	dev->last_dec_type = DEC_TYPE_MAX;
	dev->last_instance_id = 0xFFFFFFFF;
	dev->last_buf_mgr_reset_id = 0xFFFFFFFF;
	dev->last_frame_index = 0xFFFFFFFF;
	dev->last_vf.type = 0;
	dev->di_module_bypass = false;
	dev->first_out = false;
	dev->q_dummy_frame_done = false;
	dev->last_frame_bypass = true;
	dev->cur_is_i = false;
	dev->last_buf_mgr = NULL;
	dev->last_file = NULL;
	dev->last_vsync_frame_index = 0;
	dev->same_vsync_cnt = 0;
	dev->q_repeat_frame_done = false;
	dev->need_queue_frame = false;

	receive_q_init(dev);
	di_input_free_q_init(dev);
	file_q_init(dev);
	di_out_q_init(dev);

	return 0;
}

static int di_process_uninit(struct di_process_dev *dev)
{
	int ret = 0;
	int i = 0;
	struct di_buffer *buf;

	dev->inited = false;

	di_out_q_uninit(dev);

	if (dev->di_index >= 0) {
		ret = di_destroy_instance(dev->di_index);
		if (ret != 0)
			dp_print(dev->index, PRINT_ERROR,
				  "destroy di fail, di_index=%d\n",
				  dev->di_index);
		dev->di_index = -1;
	}

	receive_q_uninit(dev);
	file_q_uninit(dev);

	/*input buffer in di side need fput file*/
	for (i = 0; i < DIPR_POOL_SIZE; i++) {
		buf = &dev->di_input[i];
		if (buf->caller_mng.queued) {
			dp_print(dev->index, PRINT_OTHER,
				  "%s frame_index=%d\n", __func__, buf->vf->frame_index);
			if (!buf->caller_mng.dropped) {
				ret = di_processed_checkin_channel(buf->caller_mng.src_file,
					dev->index);
				if (ret != 0)
					dp_print(dev->index, PRINT_ERROR,
						" uninit not empty done buf failed.\n");
			}
			dp_put_file(dev, buf->caller_mng.src_file);
			if (buf->caller_mng.dummy)
				uninit_dummy_vf_param(dev);

			if (!kfifo_put(&dev->di_input_free_q, buf))
				dp_print(dev->index, PRINT_ERROR,
				"%s: put di_input_free_q fail\n", __func__);

			buf->caller_mng.queued = false;
		}
	}

	di_keep_memory = 0;
	if (dev->fget_count != dev->fput_count)
		dp_print(dev->index, PRINT_OTHER,
			  "file leak!!!, fget_count=%lld, fput_count=%lld\n",
			  dev->fget_count, dev->fput_count);

	if (dev->fence_creat_count != dev->fence_release_count) {
		dp_print(dev->index, PRINT_ERROR,
			"fence_creat_count =%lld, fence_release_count=%lld\n",
			dev->fence_creat_count, dev->fence_release_count);
		dp_timeline_increase(dev, dev->fence_creat_count
				- dev->fence_release_count);
	}

	dp_print(dev->index, PRINT_OTHER,
		  "fill_done/fill: cur: %lld/%lld, total: %d/%d\n",
		  dev->fill_done_count, dev->fill_count,
		  total_fill_done_count, total_fill_count);

	return ret;
}

static int di_process_set_tvp(struct di_process_dev *dev, bool is_tvp)
{
	int ret = 0;

	if (is_tvp)
		dev->di_parm.output_format |= DI_OUTPUT_TVP;
	else
		dev->di_parm.output_format &= ~DI_OUTPUT_TVP;

	if (dev->di_index >= 0) {
		ret = di_destroy_instance(dev->di_index);
		if (ret != 0)
			dp_print(dev->index, PRINT_ERROR,
				  "destroy di fail, di_index=%d\n",
				  dev->di_index);
	}

	dev->di_index = di_create_instance(dev->di_parm);
	if (dev->di_index < 0) {
		dp_print(dev->index, PRINT_ERROR,
			  "creat di fail, di_index=%d\n",
			  dev->di_index);
		return dev->di_index;
	}
	dev->di_is_tvp = is_tvp;
	return 0;
}

static bool check_vf_compression_ratio(struct di_process_dev *dev, struct vframe_s *vf)
{
	bool ret = false;
	int src_size = 0, estimated_size = 0;

	if (!dev || !vf) {
		pr_err("%s: param is invalid.\n", __func__);
		return ret;
	}

	if (!(vf->type & VIDTYPE_COMPRESS)) {
		dp_print(dev->index, PRINT_OTHER, "not compress, no need check.\n");
		return false;
	}

	if (vf->type & VIDTYPE_VIU_422)
		src_size = vf->compWidth * vf->compHeight * 8 * 2;
	else if (vf->type & VIDTYPE_VIU_444)
		src_size = vf->compWidth * vf->compHeight * 8 * 3;
	else//default or 420
		src_size = vf->compWidth * vf->compHeight * 8 * 3 / 2;

	if (vf->bitdepth & BITDEPTH_Y10)
		src_size = src_size / 10;
	else
		src_size = src_size / 8;

	dp_print(dev->index, PRINT_OTHER,
		"scatter_size:%d, src_size:%d, compression_ratio:%d.\n",
		vf->scatter_mem_size, src_size, compression_ratio_limit);

	estimated_size = src_size * compression_ratio_limit / 100;
	if (vf->scatter_mem_size < estimated_size)
		ret = true;
	else
		ret = false;

	return ret;
}

static bool is_amdv_signal(struct vframe_s *vf)
{
	bool ret = false;

	if (IS_ERR_OR_NULL(vf)) {
		pr_err("%s: NULL param.\n", __func__);
		return ret;
	}

	if (vf->signal_type & (1 << 30))
		ret = true;

	return ret;
}

static bool check_need_do_di(struct di_process_dev *dev, struct vframe_s *vf)
{
	bool need_do_di = true;

	if (!dev || !vf) {
		pr_err("%s: param is invalid.\n", __func__);
		return need_do_di;
	}

	/*dv input no need do di*/
	if (is_amdv_signal(vf)) {
		dp_print(dev->index, PRINT_OTHER, "dv input, no need do di.\n");
		need_do_di = false;
	}

	/*over compression ratio*/
	if (check_vf_compression_ratio(dev, vf)) {
		dp_print(dev->index, PRINT_OTHER, "over compression ratio, bypass di.\n");
		need_do_di = false;
	}

	/*lcevc no need do di*/
	if (vf->type_ext & VIDTYPE_EXT_LCEVC) {
		dp_print(dev->index, PRINT_OTHER, "lcevc mode,no need do di.\n");
		need_do_di = false;
	}

	/*game mode no need do di*/
	if (vf->flag & VFRAME_FLAG_GAME_MODE) {
		dp_print(dev->index, PRINT_OTHER, "game mode,no need do di.\n");
		need_do_di = false;
	}

	/*low latency mode no need do di*/
	if (vf->fence) {
		dp_print(dev->index, PRINT_OTHER, "low latency mode,no need do di.\n");
		need_do_di = false;
	}

	if (is_meson_a9_cpu()  && !(vf->type & VIDTYPE_INTERLACE) &&
		(dev->transform == 4 || dev->transform == 7)) {
		dp_print(dev->index, PRINT_OTHER, "a9 p rotate source, no need do di.\n");
		need_do_di = false;
	}

	return need_do_di;
}

static int di_process_set_frame(struct di_process_dev *dev, struct frame_info_t *frame_info)
{
	int i;
	struct file *file_vf = NULL;
	struct vframe_s *vf;
	struct dma_buf *dmabuf;
	int out_fd;
	int out_fence_fd;
	struct file_private_data *private_data = NULL;
	u32 is_repeat = false;
	u32 frame_index = 0;
	u32 max_width_new = 0, max_width_last = 0;
	bool ip_switch = false, tvp_switch = false;
	bool need_do_dummy = false;
	struct dp_buf_mgr_t *cur_buf_mgr;
	struct timeval time1;
	int ret = 0;
	bool is_pause_frame = false;
	bool vf_from_player = true;

	if (!dev || !frame_info) {
		pr_err("%s: param is invalid.\n", __func__);
		return -EINVAL;
	}

	if (!dev->inited) {
		dp_print(dev->index, PRINT_ERROR,
			 "set_frame but not inited\n");
		return -EINVAL;
	}

	file_vf = dp_get_file(dev, frame_info->in_fd);
	if (!file_vf) {
		dp_print(dev->index, PRINT_ERROR,
			 "%s: fd is invalid!!!\n", __func__);
		return -EINVAL;
	}

	/*need add: check file has vf, if not return bypass*/
	vf = get_vf_from_file(dev, file_vf);
	if (!vf) {
		dp_print(dev->index, PRINT_OTHER, "fd no vf, bypass\n");
		dp_put_file(dev, file_vf);
		return -EINVAL;
	}

	do_gettimeofday(&time1);
	vf->display_recv_times = (u64)time1.tv_sec * 1000 + time1.tv_usec / 1000;

	if (di_force_rotate)
		frame_info->transform = di_force_rotate;

	dp_print(dev->index, PRINT_OTHER,
		"%s: len=%d, fd=%d, frame_index=%d, file_vf=%px, file_count=%ld, private_flag=%x\n",
		__func__,
		kfifo_len(&dev->receive_q),
		frame_info->in_fd,
		vf->frame_index,
		file_vf,
		file_count(file_vf),
		frame_info->private_flag);

	cur_buf_mgr = get_buf_mgr(file_vf);
	if (!dev->last_buf_mgr) {
		dev->last_buf_mgr = cur_buf_mgr;
		dp_print(dev->index, PRINT_OTHER,
			"%s: new stream is on, first frame is set\n",
			__func__);
	} else if (cur_buf_mgr != dev->last_buf_mgr) {
		dev->last_buf_mgr = cur_buf_mgr;
		dp_print(dev->index, PRINT_OTHER,
			"%s: stream changed, need notify processor\n",
			__func__);
		ret = 3;
	}
	if (di_rotate_enable && (vf->type & VIDTYPE_COMPRESS) &&
		di_rotate[dev->index] != frame_info->transform) {
		switch (frame_info->transform) {
		case DI_BACKEND_TRANSFORM_90:
			di_rotate[dev->index] = DI_BACKEND_TRANSFORM_90;
			break;
		case DI_BACKEND_TRANSFORM_270:
			di_rotate[dev->index] = DI_BACKEND_TRANSFORM_270;
			break;
		default:
			di_rotate[dev->index] = 0;
			break;
		}
		dp_print(dev->index, PRINT_ERROR,
			"%s: di need do rotate %d,need reset!!!\n",
			__func__, di_rotate[dev->index]);
		dp_put_file(dev, file_vf);
		return 2;
	}

	dev->transform = frame_info->transform;
	if (!check_need_do_di(dev, vf)) {
		if (!dev->last_frame_bypass && dev->last_vf.type) {
			dp_print(dev->index, PRINT_OTHER, "no bypass to bypass.\n");
			dev->last_vf.type = 0;
			dp_put_file(dev, file_vf);
			return 1;
		}
		frame_info->out_fd = -1;
		frame_info->out_fence_fd = -1;
		frame_info->is_i = vf->type & VIDTYPE_INTERLACE;
		frame_info->frame_index = vf->frame_index;
		frame_info->need_bypass = true;
		dev->last_file = file_vf;

		dp_put_file(dev, file_vf);
		return ret;
	}

	/*vf need check tvp switch*/
	if (dev->last_vf.type == 0) {
		if ((vf->flag & VFRAME_FLAG_VIDEO_SECURE) && !dev->di_is_tvp) {
			dp_print(dev->index, PRINT_OTHER, "need reinit to tvp.\n");
			di_process_set_tvp(dev, true);
		} else if (!(vf->flag & VFRAME_FLAG_VIDEO_SECURE) && dev->di_is_tvp) {
			dp_print(dev->index, PRINT_OTHER, "need reinit to non-tvp.\n");
			di_process_set_tvp(dev, false);
		}
	} else {
		if ((vf->flag & VFRAME_FLAG_VIDEO_SECURE) && !dev->di_is_tvp) {
			dp_print(dev->index, PRINT_ERROR, "need up layer reinit to tvp.\n");
			tvp_switch = true;
		} else if (!(vf->flag & VFRAME_FLAG_VIDEO_SECURE) && dev->di_is_tvp) {
			dp_print(dev->index, PRINT_ERROR, "need up layer reinit to non-tvp.\n");
			tvp_switch = true;
		} else {
			tvp_switch = false;
		}

		/*need check I/P switch*/
		if ((vf->type & VIDTYPE_INTERLACE) && !dev->cur_is_i) {
			dp_print(dev->index, PRINT_ERROR, "need up layer reinit to I.\n");
			ip_switch = true;
		} else if (!(vf->type & VIDTYPE_INTERLACE) && dev->cur_is_i) {
			dp_print(dev->index, PRINT_ERROR, "need up layer reinit to P.\n");
			ip_switch = true;
		} else {
			ip_switch = false;
		}

		if (tvp_switch || ip_switch) {
			dev->last_vf.type = 0;
			dp_put_file(dev, file_vf);
			return 1;
		}
	}

	if (vf->type & VIDTYPE_INTERLACE)
		dev->cur_is_i = true;
	else
		dev->cur_is_i = false;

	if (vf->flag & VFRAME_FLAG_VIDEO_SECURE)
		frame_info->is_tvp = true;
	else
		frame_info->is_tvp = false;

	dp_print(dev->index, PRINT_OTHER,
		"frame_index=%d,type=0x%x,flag=0x%x,compWidth=%d,compHeight=%d,width=%d,height=%d.\n",
		vf->frame_index, vf->type, vf->flag, vf->compWidth, vf->compHeight, vf->width,
		vf->height);

	dp_print(dev->index, PRINT_OTHER,
		"%s: frame_index=%d, magic_code=0x%x, ud_addr=%p, ud_len=%d.\n",
		__func__,
		vf->frame_index,
		vf->vf_ud_param.magic_code,
		vf->vf_ud_param.ud_param.pbuf_addr,
		vf->vf_ud_param.ud_param.buf_len);

	/*1080p->1080i; 4k->1080i*/
	max_width_new = vf->compWidth >= vf->width ? vf->compWidth : vf->width;
	max_width_last = dev->last_vf.compWidth >= dev->last_vf.width
		? dev->last_vf.compWidth : dev->last_vf.width;
	if (!(dev->last_vf.type & VIDTYPE_INTERLACE) && (vf->type & VIDTYPE_INTERLACE)) {
		dp_print(dev->index, PRINT_OTHER, "fmt change\n");
		need_do_dummy = true;
	}

	if (!dim_get_pre_link() &&
		((max_width_last <= 1920 && max_width_new > 1920) ||
		(max_width_last > 1920 && max_width_new <= 1920))) {
		dp_print(dev->index, PRINT_OTHER, "input size change\n");
		need_do_dummy = true;
	}

	if (dev->first_out && need_do_dummy) {
		dev->first_out = false;
		dev->q_dummy_frame_done = false;
	}

	frame_index = vf->frame_index;
	dev->last_vf = *vf;

	if (!dev->first_out) {
		dp_print(dev->index, PRINT_OTHER, "dummy frame has not been output yet.\n");
		dev->last_frame_bypass = true;
		if (dev->q_dummy_frame_done) {
			frame_info->out_fd = -1;
			frame_info->out_fence_fd = -1;
			frame_info->is_i = vf->type & VIDTYPE_INTERLACE;
			frame_info->frame_index = vf->frame_index;
			frame_info->need_bypass = true;
			dev->last_file = file_vf;

			dp_print(dev->index, PRINT_OTHER, "dummy has done, need bypass\n");
			vf->type_ext |= VIDTYPE_EXT_DI_BACKEND_DUMMY;
			dp_put_file(dev, file_vf);
			return 0;
		}
		if (vf->type & VIDTYPE_INTERLACE && dim_get_post_link()) {
			dp_print(dev->index, PRINT_OTHER, "reset di buf count %d, %d\n",
				di_pre_buf_count_postlink, di_post_buf_count);
			if (di_set_buffer_num(di_post_buf_count, di_pre_buf_count_postlink) < 0)
				dp_print(dev->index, PRINT_ERROR, "set DI buf count failed\n");
		}
		dp_print(dev->index, PRINT_OTHER, "q dummy vf to DI\n");
		i = get_received_frame_free_index(dev);

		memcpy(&dev->dummy_vf, vf, sizeof(struct vframe_s));
		dev->received_frame[i].file_vf = NULL;
		dev->received_frame[i].vf = &dev->dummy_vf;
		dev->received_frame[i].dummy = true;

		dev->dummy_vf.decontour_pre = NULL;
		init_dummy_vf_param(dev, vf);

		atomic_set(&dev->received_frame[i].on_use, true);

		if (!kfifo_put(&dev->receive_q, &dev->received_frame[i]))
			dp_print(dev->index, PRINT_ERROR, "put ready fail\n");

		wake_up_interruptible(&dev->wq);

		if (vf->type & VIDTYPE_INTERLACE) {
			dp_print(dev->index, PRINT_OTHER, "q dummy second vf to DI\n");

			i = get_received_frame_free_index(dev);

			memcpy(&dev->dummy_vf1, vf, sizeof(struct vframe_s));
			dev->dummy_vf1.hdr10p_data_size = 0;
			dev->dummy_vf1.hdr10p_data_buf = NULL;
			dev->dummy_vf1.meta_data_size = 0;
			dev->dummy_vf1.meta_data_buf = NULL;
			dev->dummy_vf1.vf_ud_param.magic_code = 0;
			dev->dummy_vf1.src_fmt.sei_magic_code = 0;

			if (dim_get_post_link() || dim_get_pre_link()) {
				dev->dummy_vf1.type &= ~0x2;
			} else {
				dev->dummy_vf1.type &= ~VIDTYPE_TYPEMASK;
				dev->dummy_vf1.height >>= 1;
			}

			dev->dummy_vf1.compHeight >>= 1;
			dev->received_frame[i].file_vf = NULL;
			dev->received_frame[i].vf = &dev->dummy_vf1;
			dev->received_frame[i].dummy = true;

			atomic_set(&dev->received_frame[i].on_use, true);
			if (!kfifo_put(&dev->receive_q, &dev->received_frame[i]))
				dp_print(dev->index, PRINT_ERROR, "put ready fail\n");
			wake_up_interruptible(&dev->wq);
		}

		dev->q_dummy_frame_done = true;

		frame_info->out_fd = -1;
		frame_info->out_fence_fd = -1;
		frame_info->is_i = vf->type & VIDTYPE_INTERLACE;
		frame_info->frame_index = vf->frame_index;
		frame_info->need_bypass = true;
		dev->last_file = file_vf;
		vf->type_ext |= VIDTYPE_EXT_DI_BACKEND_DUMMY;
		dp_put_file(dev, file_vf);
		return 0;
	}

	if (vf->source_type == VFRAME_SOURCE_TYPE_DTV ||
		vf->source_type == VFRAME_SOURCE_TYPE_HDMI ||
		vf->source_type == VFRAME_SOURCE_TYPE_CVBS ||
		vf->source_type == VFRAME_SOURCE_TYPE_TUNER)
		vf_from_player = false;

	if (frame_info->private_flag && !dev->cur_is_i && vf_from_player && send_frame_on_pause) {
		dp_print(dev->index, PRINT_OTHER, "video pause, need update frame.\n");
		is_pause_frame = true;
	}

	if (dev->last_file == file_vf && !is_pause_frame) {
		if (dev->last_frame_bypass) {
			dp_print(dev->index, PRINT_OTHER, "repeat:last bypass, continue bypass\n");
			frame_info->out_fd = -1;
			frame_info->out_fence_fd = -1;
			frame_info->is_i = vf->type & VIDTYPE_INTERLACE;
			frame_info->frame_index = vf->frame_index;
			frame_info->need_bypass = true;
			dev->last_file = file_vf;

			dp_put_file(dev, file_vf);
			return 0;
		}

		dp_put_file(dev, file_vf);
		dmabuf = dev->last_dmabuf;
		dp_print(dev->index, PRINT_OTHER, "repeat frame\n");
		is_repeat = true;
		out_fence_fd = -1;
	} else {
		if (dev->di_module_bypass && vf->type & VIDTYPE_INTERLACE) {
			frame_info->out_fd = -1;
			frame_info->out_fence_fd = -1;
			frame_info->is_i = vf->type & VIDTYPE_INTERLACE;
			frame_info->frame_index = vf->frame_index;
			frame_info->need_bypass = true;
			dev->last_file = file_vf;

			dp_print(dev->index, PRINT_OTHER, "di bypass.\n");
			vf->type_ext &= ~VIDTYPE_EXT_DI_BACKEND_DUMMY;
			dp_put_file(dev, file_vf);
			return 0;
		}

		i = get_received_frame_free_index(dev);
		if (!kfifo_get(&dev->file_free_q, &dmabuf)) {
			dp_print(dev->index, PRINT_ERROR, "peek free dma_buf fail!!!\n");
			dp_put_file(dev, file_vf);
			return -EINVAL;
		}

		private_data = di_proc_get_file_private_data(dmabuf->file, true);
		if (!private_data) {
			dp_print(dev->index, PRINT_ERROR, "%s: get private_data fail.\n", __func__);
			dp_put_file(dev, file_vf);
			return -EINVAL;
		}

		/* Register only real input frames, before publishing to receive_q. */
		if (buf_mgr_register_di_channel(file_vf, dev->index)) {
			dp_print(dev->index, PRINT_ERROR, "register DI channel failed\n");
			kfifo_put(&dev->file_free_q, dmabuf);
			dp_put_file(dev, file_vf);
			return -EINVAL;
		}

		if (is_pause_frame)
			vf->type_ext |= VIDTYPE_EXT_PAUSE_FRAME;
		private_data->vf_p = NULL;
		private_data->vf.frame_index = vf->frame_index;
		private_data->vf.index_disp = vf->index_disp;
		private_data->vf.type_original = vf->type_original;
		private_data->vf.type = vf->type_original;
		private_data->vf.source_type = vf->source_type;
		private_data->vf.width = vf->width;
		private_data->vf.height = vf->height;
		private_data->vf.compWidth = vf->compWidth;
		private_data->vf.compHeight = vf->compHeight;
		private_data->file = file_vf;
		frame_index = vf->frame_index;

		out_fence_fd = dp_timeline_create_fence(dev);

		if (!kfifo_put(&dev->file_wait_q, dmabuf))
			dp_print(dev->index, PRINT_ERROR, "put file_wait fail\n");

		dev->received_frame[i].file_vf = file_vf;
		dev->received_frame[i].vf = vf;
		dev->received_frame[i].dummy = false;
		dev->received_frame[i].pq_option_val = frame_info->private_flag;

		atomic_set(&dev->received_frame[i].on_use, true);

		if (!kfifo_put(&dev->receive_q, &dev->received_frame[i]))
			dp_print(dev->index, PRINT_ERROR, "put ready fail\n");

		wake_up_interruptible(&dev->wq);
	}

	frame_info->out_fence_fd = out_fence_fd;

	out_fd = get_unused_fd_flags(O_CLOEXEC);
	if (out_fd < 0) {
		dp_print(dev->index, PRINT_ERROR, "not fd!!!\n");
		return -ENOMEM;
	}
	fd_install(out_fd, dmabuf->file);

	dma_buf_get(out_fd);
	frame_info->out_fd = out_fd;
	frame_info->is_repeat = is_repeat;
	frame_info->is_i = vf->type & VIDTYPE_INTERLACE;
	frame_info->frame_index = frame_index;

	dp_print(dev->index, PRINT_OTHER,
		"%s done: dmabuf =%px, dmabuf->file=%px, out_fd=%d, out_fence_fd =%d, is_i=%d\n",
		__func__, dmabuf, dmabuf->file, out_fd, out_fence_fd, frame_info->is_i);

	dev->last_file = file_vf;
	dev->last_dmabuf = dmabuf;
	dev->last_frame_bypass = false;

	return ret;
}

static int di_process_q_output(struct di_process_dev *dev, u32 fd)
{
	struct file *file_vf = NULL;
	struct di_buffer *di_p = NULL;
	struct file_private_data *private_data = NULL;
	struct dma_buf *dmabuf;
	struct vframe_s *vf;
	int frame_index = -1;
	bool need_put_dw = false;
	enum DI_ERRORTYPE ret = 0;

	file_vf = fget(fd);
	if (!file_vf) {
		dp_print(dev->index, PRINT_ERROR, "%s: fd invalid!!!\n", __func__);
		return 0;
	}
	if (!file_vf->private_data) {
		dp_print(dev->index, PRINT_ERROR, "%s: private_data NULL\n", __func__);
		return 0;
	}
	total_get_count++;
	dp_print(dev->index, PRINT_OTHER,
		"%s: fd=%d, file_vf=%px, file_vf->private_data=%px\n",
		__func__, fd, file_vf, file_vf->private_data);

	private_data = di_proc_get_file_private_data(file_vf, false);
	if (!private_data || !private_data->vf_p) {
		dp_print(dev->index, PRINT_ERROR,
			"%s: private_data null, put file=%px.\n",
			__func__, file_vf);
		fput(file_vf);
		total_put_count++;
		return 0;
	}
	/*if di bypass, not need queue di_buffer to di, it is input di_buffer*/
	if (private_data->flag & V4LVIDEO_FLAG_DI_V3) {
		dp_print(dev->index, PRINT_OTHER,
			"%s: no bypss need put file=%px.\n",
			__func__, private_data->file);
		di_p = (struct di_buffer *)(private_data->vf_p);
		/*di vf has dec vf, need put dec file*/
		if (di_p->vf) {
			/*decoder vf maybe free, so should not to use vf struct*/
			if (di_p->vf->flag & VFRAME_FLAG_DOUBLE_FRAM) {
				need_put_dw = true;
				vf = di_p->vf->vf_ext;
			} else if ((di_p->vf->type & VIDTYPE_DI_PW) &&
				(di_p->vf->type & VIDTYPE_COMPRESS)) {
				need_put_dw = true;
				vf = private_data->vf_ext_p;
			} else {
				need_put_dw = false;
				vf = NULL;
			}

			if (need_put_dw) {
				if (vf && private_data->file) {
					frame_index = vf->frame_index;
					dp_put_file(dev, private_data->file);
				} else {
					dp_print(dev->index, PRINT_ERROR,
						"%s: has dec vf, but vf/file is null vf=%px.\n",
						__func__, vf);
				}
				private_data->file = NULL;
			}
		}
		ret = queue_outbuf_to_di(dev, di_p);
		if (ret != DI_ERR_NONE)
			dp_print(dev->index, PRINT_ERROR,
				"%s: queue_outbuf failed:%x.\n",
				__func__, ret);
		pop_di_out_q(dev, di_p);
	} else if (private_data->flag & V4LVIDEO_FLAG_DI_BYPASS) {
		/*di bypass, need put dec file*/
		/*decoder vf maybe free, so should not to use vf struct*/
		vf = (struct vframe_s *)(private_data->vf_p);
		dp_print(dev->index, PRINT_OTHER,
			"%s: bypss need put file=%px.\n",
			__func__, private_data->file);
		if (vf && private_data->file) {
			frame_index = vf->frame_index;
			dp_put_file(dev, private_data->file);
		} else {
			dp_print(dev->index, PRINT_ERROR,
				"%s: di bypass, but dec vf/file is null vf=%px.\n",
				__func__, vf);
		}
		private_data->file = NULL;
	}

	dp_print(dev->index, PRINT_OTHER, "%s: di_buffer =%px, frame_index=%d.\n",
		__func__, di_p, frame_index);
	private_data->vf_p = NULL;
	private_data->is_keep = false;
	dmabuf = (struct dma_buf *)file_vf->private_data;
	if (!kfifo_put(&dev->file_free_q, dmabuf))
		dp_print(dev->index, PRINT_ERROR, "%s: file_free_q put fail\n", __func__);
	fput(file_vf);
	total_put_count++;
	return 0;
}

void vsync_notify_di_process(u8 layer_id,
	u32 vsync_pts_inc_scale, u32 vsync_pts_inc_scale_base)
{
	struct di_process_dev *dev = NULL;
	struct di_process_port_s *port = NULL;

	if (layer_id >= ARRAY_SIZE(ports))
		return;

	port = &ports[layer_id];
	if (port)
		dev = port->process_dev;

	if (!dev || !dev->inited)
		return;

	if (dev->last_vsync_frame_index == dev->last_frame_index && dev->same_vsync_cnt < U32_MAX) {
		dev->same_vsync_cnt++;
	} else {
		dev->same_vsync_cnt = 0;
		dev->q_repeat_frame_done = false;
		dev->last_vsync_frame_index = dev->last_frame_index;
	}

	if (dev->same_vsync_cnt > pause_frame_count && !dev->q_repeat_frame_done) {
		WRITE_ONCE(dev->need_queue_frame, true);
		wake_up_interruptible(&dev->wq);
	}
}
EXPORT_SYMBOL(vsync_notify_di_process);

static long di_process_ioctl(struct file *file,
				 unsigned int cmd, ulong arg)
{
	long ret = 0;
	void __user *argp = (void __user *)arg;
	struct frame_info_t frame_info;
	struct di_process_dev *dev = (struct di_process_dev *)file->private_data;
	int fd;

	switch (cmd) {
	case DI_PROCESS_IOCTL_INIT:
		ret = di_process_init(dev);
		break;
	case DI_PROCESS_IOCTL_UNINIT:
		ret = di_process_uninit(dev);
		break;
	case DI_PROCESS_IOCTL_SET_FRAME:
		if (copy_from_user(&frame_info, argp, sizeof(frame_info)) != 0)
			return -EFAULT;
		ret = di_process_set_frame(dev, &frame_info);
		if (ret != 0 && ret != 3)
			return ret;
		if (copy_to_user(argp, &frame_info, sizeof(struct frame_info_t)) != 0)
			return -EFAULT;
		break;
	case DI_PROCESS_IOCTL_Q_OUTPUT:
		if (copy_from_user(&fd, argp, sizeof(u32)) == 0)
			ret = di_process_q_output(dev, fd);
		else
			ret = -EFAULT;
		break;
	case DI_PROCESS_IOCTL_GET_ENABLE:
#ifdef CONFIG_AMLOGIC_BUF_MANAGER
		ret = get_di_proc_enable();
#else
		ret = 0;
#endif
		break;
	default:
		return -EINVAL;
	}
	return ret;
}

#ifdef CONFIG_COMPAT
static long di_process_compat_ioctl(struct file *file, unsigned int cmd,
					ulong arg)
{
	long ret = 0;

	ret = di_process_ioctl(file, cmd, (ulong)compat_ptr(arg));
	return ret;
}
#endif

static int di_process_open(struct inode *inode, struct file *file)
{
	struct di_process_dev *dev;
	struct di_process_port_s *port;
	int index;
	struct sched_param param = {.sched_priority = 2};

	index = iminor(inode);
	pr_info("%s iminor(inode) =%d\n", __func__, index);
	if (index >= DI_INSTANCE_COUNT)
		return -ENODEV;

	port = &ports[index];

	mutex_lock(&di_process_mutex);

	if (port->open_count > 0) {
		mutex_unlock(&di_process_mutex);
		pr_err("di_process: instance %d is already opened",
		       port->index);
		return -EBUSY;
	}

	dev = vmalloc(sizeof(*dev));
	if (!dev) {
		mutex_unlock(&di_process_mutex);
		pr_err("di_process: instance %d alloc dev failed",
		       port->index);
		return -ENOMEM;
	}
	memset(dev, 0, sizeof(struct di_process_dev));

	dev->port = port;
	file->private_data = dev;
	dev->index = port->index;
	port->open_count++;
	port->process_dev = dev;
	mutex_unlock(&di_process_mutex);

	dev->thread_need_stop = false;
	init_waitqueue_head(&dev->wq);
	mutex_init(&dev->mutex_di_out);
	dev->kthread = kthread_create(di_process_thread, dev, dev->port->name);
	if (IS_ERR(dev->kthread)) {
		pr_err("di_process_thread creat failed\n");
		return -ENOMEM;
	}

	if (sched_setscheduler_nocheck(dev->kthread, SCHED_FIFO, &param))
		dp_print(dev->index, PRINT_ERROR, "Could not set realtime priority.\n");

	wake_up_process(dev->kthread);

	return 0;
}

static int di_process_release(struct inode *inode, struct file *file)
{
	struct di_process_dev *dev = file->private_data;
	struct di_process_port_s *port = dev->port;
	int ret = 0, i = 0;

	pr_info("di process release\n");

	if (iminor(inode) >= di_process_instance_num)
		return -ENODEV;

	if (dev->kthread) {
		dev->thread_need_stop = true;
		kthread_stop(dev->kthread);
		wake_up_interruptible(&dev->wq);
		dev->kthread = NULL;
		dev->thread_need_stop = false;
	}

	while (1) {
		i++;
		if (dev->thread_stopped)
			break;
		usleep_range(9000, 10000);
		if (i > WAIT_THREAD_STOPPED_TIMEOUT) {
			pr_err("wait thread timeout\n");
			break;
		}
	}

	if (dev->inited) {
		dp_print(dev->index, PRINT_ERROR,
			"no uninit before close, so need uninit first\n");
		ret = di_process_uninit(dev);
		if (ret != 0)
			pr_err("%s, disable fail\n", __func__);
	}

	mutex_lock(&di_process_mutex);
	port->open_count--;
	port->process_dev = NULL;
	mutex_unlock(&di_process_mutex);

	vfree(dev);
	return 0;
}

static const struct file_operations di_process_fops = {
	.owner = THIS_MODULE,
	.open = di_process_open,
	.release = di_process_release,
	.unlocked_ioctl = di_process_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = di_process_compat_ioctl,
#endif
	.poll = NULL,
};

static int di_parse_param(char *buf_orig, char **parm)
{
	char *ps, *token;
	unsigned int n = 0;
	char delim1[3] = " ";
	char delim2[2] = "\n";

	ps = buf_orig;
	strcat(delim1, delim2);
	while (1) {
		token = strsep(&ps, delim1);
		if (!token)
			break;
		if (*token == '\0')
			continue;
		parm[n++] = token;
	}

	return n;
}

static ssize_t print_flag_show(const struct class *cla,
			       const struct class_attribute *attr,
			       char *buf)
{
	return snprintf(buf, 80,
			"current print_flag is 0x%x 0x%x.\n",
			print_flag[0],
			print_flag[1]);
}

static ssize_t print_flag_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long index, val;
	char *buf_orig, *parm[8] = {NULL};
	int num = 0;

	if (!buf)
		return count;

	buf_orig = kstrdup(buf, GFP_KERNEL);
	num = di_parse_param(buf_orig, (char **)&parm);
	if (num == 1) {
		if (kstrtol(parm[0], 16, &val) < 0) {
			kfree(buf_orig);
			return -EINVAL;
		}
		print_flag[0] = val;
		print_flag[1] = val;
	} else if (num == 2) {
		if (kstrtol(parm[0], 10, &index) < 0 || kstrtol(parm[1], 16, &val) < 0) {
			kfree(buf_orig);
			return -EINVAL;
		}

		if (index >= DI_INSTANCE_COUNT || index < 0) {
			kfree(buf_orig);
			return -EINVAL;
		}

		print_flag[index] = val;
	} else {
		pr_info("ERROR invalid param!\n");
	}

	kfree(buf_orig);

	return count;
}

static ssize_t total_get_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_get_count);
}

static ssize_t total_put_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_put_count);
}

static ssize_t total_src_get_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_src_get_count);
}

static ssize_t total_src_put_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_src_put_count);
}

static ssize_t total_fill_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_fill_count);
}

static ssize_t total_fill_done_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_fill_done_count);
}

static ssize_t total_empty_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_empty_count);
}

static ssize_t total_empty_done_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", total_empty_done_count);
}

static ssize_t buf_mgr_print_flag_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
#ifdef CONFIG_AMLOGIC_BUF_MANAGER
	return sprintf(buf, "%d\n", dp_buf_mgr_print_flag);
#else
	return sprintf(buf, "%d\n", 0);
#endif
}

static ssize_t buf_mgr_print_flag_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
#ifdef CONFIG_AMLOGIC_BUF_MANAGER
	set_buf_mgr_print_flag(tmp);
#endif
	dp_buf_mgr_print_flag = tmp;
	return count;
}

static ssize_t di_proc_enable_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
#ifdef CONFIG_AMLOGIC_BUF_MANAGER
	return sprintf(buf, "%d\n", get_di_proc_enable());
#else
	return sprintf(buf, "%d\n", 0);
#endif
}

static ssize_t di_proc_enable_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
#ifdef CONFIG_AMLOGIC_BUF_MANAGER
	set_di_proc_enable(tmp);
#endif
	return count;
}

static ssize_t q_dropped_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", q_dropped);
}

static ssize_t q_dropped_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	q_dropped = tmp;
	return count;
}

static ssize_t di_pre_buf_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", di_pre_buf_count);
}

static ssize_t di_pre_buf_count_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	di_pre_buf_count = tmp;
	return count;
}

static ssize_t di_post_buf_count_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", di_post_buf_count);
}

static ssize_t di_post_buf_count_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	di_post_buf_count = tmp;
	return count;
}

static ssize_t di_pre_buf_count_postlink_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", di_pre_buf_count_postlink);
}

static ssize_t di_pre_buf_count_postlink_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	di_pre_buf_count_postlink = tmp;
	return count;
}

static ssize_t compression_ratio_limit_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", compression_ratio_limit);
}

static ssize_t compression_ratio_limit_store(const struct class *cla,

				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	compression_ratio_limit = tmp;
	return count;
}

static ssize_t di_force_rotate_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", di_force_rotate);
}

static ssize_t di_force_rotate_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	di_force_rotate = tmp;
	return count;
}

static ssize_t pause_frame_count_show(const struct class *class,
	const struct class_attribute *attr, char *buf)
{
	int len = 0;

	len = sprintf(buf + len, "pause_frame_count is 0x%x.\n", pause_frame_count);

	return len;
}

static ssize_t pause_frame_count_store(const struct class *class,
	const struct class_attribute *attr, const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0)
		return ret;

	pause_frame_count = tmp;
	return count;
}

static ssize_t send_frame_on_pause_show(const struct class *cla,
	const struct class_attribute *attr, char *buf)
{
	int len = 0;

	len = sprintf(buf + len, "send_frame_on_pause is %d.\n", send_frame_on_pause);

	return len;
}

static ssize_t send_frame_on_pause_store(const struct class *cla,
	const struct class_attribute *attr, const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0)
		return ret;

	send_frame_on_pause = tmp;
	return count;
}

static ssize_t di_rotate_enable_show(const struct class *class,
				      const struct class_attribute *attr,
				      char *buf)
{
	return sprintf(buf, "%d\n", di_rotate_enable);
}

static ssize_t di_rotate_enable_store(const struct class *cla,
				const struct class_attribute *attr,
				const char *buf, size_t count)
{
	long tmp;
	int ret;

	ret = kstrtol(buf, 0, &tmp);
	if (ret != 0) {
		pr_info("ERROR converting %s to long int!\n", buf);
		return ret;
	}
	di_rotate_enable = tmp;
	return count;
}

static CLASS_ATTR_RW(print_flag);
static CLASS_ATTR_RO(total_get_count);
static CLASS_ATTR_RO(total_put_count);
static CLASS_ATTR_RO(total_src_get_count);
static CLASS_ATTR_RO(total_src_put_count);
static CLASS_ATTR_RO(total_fill_count);
static CLASS_ATTR_RO(total_fill_done_count);
static CLASS_ATTR_RO(total_empty_count);
static CLASS_ATTR_RO(total_empty_done_count);
static CLASS_ATTR_RW(buf_mgr_print_flag);
static CLASS_ATTR_RW(di_proc_enable);
static CLASS_ATTR_RW(q_dropped);
static CLASS_ATTR_RW(di_pre_buf_count);
static CLASS_ATTR_RW(di_post_buf_count);
static CLASS_ATTR_RW(di_pre_buf_count_postlink);
static CLASS_ATTR_RW(compression_ratio_limit);
static CLASS_ATTR_RW(di_force_rotate);
static CLASS_ATTR_RW(pause_frame_count);
static CLASS_ATTR_RW(send_frame_on_pause);
static CLASS_ATTR_RW(di_rotate_enable);

static struct attribute *di_process_class_attrs[] = {
	&class_attr_print_flag.attr,
	&class_attr_total_get_count.attr,
	&class_attr_total_put_count.attr,
	&class_attr_total_src_get_count.attr,
	&class_attr_total_src_put_count.attr,
	&class_attr_total_fill_count.attr,
	&class_attr_total_fill_done_count.attr,
	&class_attr_total_empty_count.attr,
	&class_attr_total_empty_done_count.attr,
	&class_attr_buf_mgr_print_flag.attr,
	&class_attr_di_proc_enable.attr,
	&class_attr_q_dropped.attr,
	&class_attr_di_pre_buf_count.attr,
	&class_attr_di_post_buf_count.attr,
	&class_attr_di_pre_buf_count_postlink.attr,
	&class_attr_compression_ratio_limit.attr,
	&class_attr_di_force_rotate.attr,
	&class_attr_pause_frame_count.attr,
	&class_attr_send_frame_on_pause.attr,
	&class_attr_di_rotate_enable.attr,
	NULL
};

ATTRIBUTE_GROUPS(di_process_class);

static struct class di_process_class = {
	.name = "di_process",
	.class_groups = di_process_class_groups,
};

static const struct of_device_id amlogic_di_process_dt_match[] = {
	{.compatible = "amlogic, di_process",
	},
	{},
};

static int di_process_probe(struct platform_device *pdev)
{
	int ret = 0;
	int i = 0;
	struct di_process_port_s *st;
	int di_backend_support = 0;

	pr_debug("di process probe\n");
	/*need read from dts*/

	ret = class_register(&di_process_class);
	if (ret < 0)
		return ret;
	ret = register_chrdev(DI_PROCESS_MAJOR,
			      "di_process", &di_process_fops);
	if (ret < 0) {
		pr_err("Can't allocate major for di_process device\n");
		goto error1;
	}
	if (!of_property_read_u32(pdev->dev.of_node, "di_backend_support_en",
				&di_backend_support)) {
		if (di_backend_support)
			set_di_proc_enable(1);
	}

	for (st = &ports[0], i = 0;
	     i < di_process_instance_num; i++, st++) {
		pr_debug("%s:ports[i].name=%s, i=%d\n", __func__,
		       ports[i].name, i);
		st->pdev = &pdev->dev;
		st->class_dev = device_create(&di_process_class, NULL,
					      MKDEV(DI_PROCESS_MAJOR, i),
					      NULL, ports[i].name);
		dp_timeline_create(i);
	}
	pr_debug("%s num=%d\n", __func__, di_process_instance_num);
	return ret;

error1:
	pr_err("%s error\n", __func__);
	unregister_chrdev(DI_PROCESS_MAJOR, "di_process");
	class_unregister(&di_process_class);
	return ret;
}

static void di_process_remove(struct platform_device *pdev)
{
	int i;
	struct di_process_port_s *st;

	for (st = &ports[0], i = 0;
	     i < di_process_instance_num; i++, st++)
		device_destroy(&di_process_class,
			       MKDEV(DI_PROCESS_MAJOR, i));

	unregister_chrdev(DI_PROCESS_MAJOR, DI_PROCESS_DEVICE_NAME);
	class_destroy(&di_process_class);
};

static struct platform_driver di_process_driver = {
	.probe = di_process_probe,
	.remove = di_process_remove,
	.driver = {
		.owner = THIS_MODULE,
		.name = "di_process",
		.of_match_table = amlogic_di_process_dt_match,
	}
};

int __init di_process_module_init(void)
{
	pr_debug("di process module init\n");
	if (platform_driver_register(&di_process_driver)) {
		pr_err("failed to register di_process module\n");
		return -ENODEV;
	}
	return 0;
}

void __exit di_process_module_exit(void)
{
	platform_driver_unregister(&di_process_driver);
}

//MODULE_DESCRIPTION("Video Technology Magazine di_process Capture Boad");
//MODULE_AUTHOR("Amlogic, Jintao Xu<jintao.xu@amlogic.com>");
//MODULE_LICENSE("GPL");
//MODULE_VERSION(DI_PROCESS_VERSION);

