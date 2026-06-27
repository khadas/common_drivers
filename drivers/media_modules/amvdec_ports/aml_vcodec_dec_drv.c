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
#define DEBUG
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/of_device.h>
#include <linux/of.h>
#include <media/v4l2-event.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-dma-contig.h>
#include <linux/kthread.h>
#include <linux/compat.h>
#include <linux/version.h>
#include <media/v4l2-dev.h>

#include "aml_vcodec_drv.h"
#include "aml_vcodec_dec.h"
#include "aml_vcodec_util.h"
#include "aml_vcodec_vpp.h"
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
#include "aml_vcodec_avbc_wrapper.h"
#endif
#include "aml_vcodec_dec_infoserver.h"
#include "../frame_provider/decoder/utils/decoder_report.h"
#include "../frame_provider/decoder/utils/vdec.h"
#include "../common/media_utils/media_kernel_version.h"

#include <linux/file.h>
#include <linux/anon_inodes.h>

#define VDEC_HW_ACTIVE		0x10
#define VDEC_IRQ_CFG		0x11
#define VDEC_IRQ_CLR		0x10
#define VDEC_IRQ_CFG_REG	0xa4

#define V4LVIDEO_IOC_MAGIC  'I'
#define V4LVIDEO_IOCTL_ALLOC_FD				_IOW(V4LVIDEO_IOC_MAGIC, 0x02, int)
#define V4LVIDEO_IOCTL_CHECK_FD				_IOW(V4LVIDEO_IOC_MAGIC, 0x03, int)
#define V4LVIDEO_IOCTL_SET_CONFIG_PARAMS	_IOWR(V4LVIDEO_IOC_MAGIC, 0x04, struct v4l2_config_parm)
#define V4LVIDEO_IOCTL_GET_CONFIG_PARAMS	_IOWR(V4LVIDEO_IOC_MAGIC, 0x05, struct v4l2_config_parm)

bool param_sets_from_ucode = 1;
bool enable_drm_mode;
bool enable_use_cma_first;
extern void aml_vdec_pic_info_update(struct aml_vcodec_ctx *ctx);
char dump_path[32] = "/data";

u32 debug_mode;

static int fops_vcodec_open(struct file *file)
{
	struct aml_vcodec_dev *dev = video_drvdata(file);
	struct aml_vcodec_ctx *ctx = NULL;
	struct aml_v4l2_buf *aml_vb = NULL;
	struct vb2_queue *src_vq;
	int ret = 0;

	ctx = aml_media_mem_alloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;
	kref_init(&ctx->ctx_ref);

	aml_vb = aml_media_mem_alloc(sizeof(*aml_vb), GFP_KERNEL);
	if (!aml_vb) {
		aml_media_mem_free(ctx);
		return -ENOMEM;
	}

	ctx->meta_infos.meta_bufs = aml_media_mem_alloc(
								sizeof(struct meta_data) * V4L_CAP_BUFF_MAX,
								GFP_KERNEL);
	if (ctx->meta_infos.meta_bufs == NULL) {
		aml_media_mem_free(aml_vb);
		aml_media_mem_free(ctx);
		return -ENOMEM;
	}

	mutex_lock(&dev->dev_mutex);
	ctx->empty_flush_buf = aml_vb;
	/*
	* At initialization, id equals local_id.
	* When an instance ID is explicitly set by the upper layer,
	* only id is changed; local_id remains unchanged.
	*/
	ctx->local_id = dev->id_counter++;
	ctx->id = ctx->local_id;
	v4l2_fh_init(&ctx->fh, video_devdata(file));
	file->private_data = &ctx->fh;
	v4l2_fh_add(&ctx->fh);
	INIT_LIST_HEAD(&ctx->list);
	INIT_LIST_HEAD(&ctx->task_chain_pool);
	INIT_LIST_HEAD(&ctx->ubuf_que);
	dev->filp = file;
	ctx->dev = dev;
	init_waitqueue_head(&ctx->queue);
	mutex_init(&ctx->buff_done_lock);
	mutex_init(&ctx->state_lock);
	mutex_init(&ctx->comp_lock);
	mutex_init(&ctx->compressed_buf_info_lock);
	mutex_init(&ctx->ubuf_lock);
	mutex_init(&ctx->combine_lock);
	spin_lock_init(&ctx->slock);
	spin_lock_init(&ctx->es_wkr_slock);
	spin_lock_init(&ctx->input_splock);
	init_completion(&ctx->comp);
	init_waitqueue_head(&ctx->wq);
	init_waitqueue_head(&ctx->cap_wq);
	init_waitqueue_head(&ctx->post_done_wq);
	INIT_WORK(&ctx->es_wkr_out, dmabuff_recycle_worker);
	INIT_WORK(&ctx->avbcd_call_wkr, avbcd_call_worker);
	INIT_KFIFO(ctx->dmabuff_recycle);
	atomic_set(&ctx->vpp_cache_num, 0);
	atomic_set(&ctx->ge2d_cache_num, 0);
	mutex_init(&ctx->v4l_intf_lock);
	ctx->k_producer_session = NULL;

	ctx->post_to_upper_done = true;
	ctx->param_sets_from_ucode = param_sets_from_ucode ? 1 : 0;
	ctx->cache_input_buffer_num = 60;
	ctx->write_frames = 0;

	aml_es_mgr_init(ctx);

	if (enable_drm_mode) {
		ctx->is_drm_mode = true;
		ctx->param_sets_from_ucode = true;
	}

	ctx->type = AML_INST_DECODER;

	ret = aml_vcodec_dec_ctrls_setup(ctx);
	if (ret) {
		v4l_dbg(NULL, V4L_DEBUG_CODEC_ERROR,
			"Failed to setup vcodec controls, local_id:%d\n", ctx->local_id);
		goto err_ctrls_setup;
	}
	ctx->m2m_ctx = v4l2_m2m_ctx_init(dev->m2m_dev_dec, ctx,
		&aml_vcodec_dec_queue_init);
	if (IS_ERR((__force void *)ctx->m2m_ctx)) {
		ret = PTR_ERR((__force void *)ctx->m2m_ctx);
		v4l_dbg(NULL, V4L_DEBUG_CODEC_ERROR,
			"Failed to v4l2_m2m_ctx_init() (%d), local_id:%d\n", ret, ctx->local_id);
		goto err_m2m_ctx_init;
	}
	src_vq = v4l2_m2m_get_vq(ctx->m2m_ctx,
				V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE);
	ctx->output_thread_ready = true;
	ctx->empty_flush_buf->vb.vb2_buf.vb2_queue = src_vq;
	ctx->empty_flush_buf->lastframe = true;
	ctx->vdec_pic_info_update = aml_vdec_pic_info_update;
	ctx->cal_compress_buff_info = cal_compress_buff_info;
	ctx->fbc_transcode_and_set_vf = fbc_transcode_and_set_vf;
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	ctx->aml_avbc_decode = aml_avbc_decode;
#endif
	ctx->vdec_configure_update = aml_buf_configure_update;
	ctx->vdec_combine_buffer = aml_combine_free_uvm_dma_buffer;
	aml_vcodec_dec_set_default_params(ctx);
	ctx->is_stream_off = true;
	ctx->set_ext_buf_flg = false;

	aml_vcodec_dec_info_init(ctx);
	ctx->dec_intf.decinfo_event_report = aml_vcodec_decinfo_event_handler;

	ctx->aux_infos.dv_index = 0;
	ctx->aux_infos.sei_index = 0;
	mutex_init(&ctx->aux_infos.sei_lock);
	ctx->aux_infos.alloc_buffer = aml_alloc_buffer;
	ctx->aux_infos.free_buffer = aml_free_buffer;
	ctx->aux_infos.bind_sei_buffer = aml_bind_sei_buffer;
	ctx->aux_infos.bind_dv_buffer = aml_bind_dv_buffer;
	ctx->aux_infos.free_one_sei_buffer = aml_free_one_sei_buffer;
	ctx->aux_infos.bind_hdr10p_buffer = aml_bind_hdr10p_buffer;
	ctx->aux_infos.unbind_sei_buffer = aml_unbind_sei_buffer;
	ctx->aux_infos.reset_sei_buffer = aml_reset_sei_buffer;
	ctx->aux_infos.unbind_hdr10p_buffer = aml_unbind_hdr10p_buffer;
	ctx->aux_infos.bind_fgs_buffer = aml_bind_fgs_buffer;

	ret = aml_buf_mgr_init(&ctx->bm, "v4ldec-m2m", ctx->local_id, ctx);
	if (ret) {
		v4l_dbg(NULL, V4L_DEBUG_CODEC_ERROR,
			"Failed to init buffer manager.\n");
		goto err_buffer_manager;
	}

	ctx->capture_wq = alloc_ordered_workqueue("aml-cap-%d", WQ_HIGHPRI | WQ_MEM_RECLAIM, ctx->id);
	if (!ctx->capture_wq) {
		v4l_dbg(NULL, V4L_DEBUG_CODEC_ERROR,
			"Failed to create capture workqueue.\n");
		ret = -ENOMEM;
		goto err_capture_wq;
	}

	list_add(&ctx->list, &dev->ctx_list);

	ctx->dv_id = -1;

	mutex_unlock(&dev->dev_mutex);
	v4l_dbg(NULL, V4L_DEBUG_CODEC_BUFMGR, "%s local_id:%d decoder %lx\n",
		dev_name(&dev->plat_dev->dev), ctx->local_id, (ulong)ctx);

	return 0;

	/* Deinit when failure occurred */
err_capture_wq:
	aml_buf_mgr_release(&ctx->bm);
err_buffer_manager:
	err_m2m_ctx_init:
	v4l2_ctrl_handler_free(&ctx->ctrl_hdl);
err_ctrls_setup:
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	aml_media_mem_free(ctx->meta_infos.meta_bufs);
	aml_media_mem_free(ctx->empty_flush_buf);
	aml_media_mem_free(ctx);
	mutex_unlock(&dev->dev_mutex);

	return ret;
}

static int fops_vcodec_release(struct file *file)
{
	struct aml_vcodec_dev *dev = video_drvdata(file);
	struct aml_vcodec_ctx *ctx = fh_to_ctx(file->private_data);
	int id = ctx->id;

	v4l_dbg(ctx, V4L_DEBUG_CODEC_BUFMGR, "release decoder %lx\n", (ulong) ctx);
	mutex_lock(&dev->dev_mutex);
	wait_vcodec_ending(ctx);
	flush_workqueue(ctx->capture_wq);
	destroy_workqueue(ctx->capture_wq);
	ctx->capture_wq = NULL;
	vb2_queue_release(&ctx->m2m_ctx->cap_q_ctx.q);
	vb2_queue_release(&ctx->m2m_ctx->out_q_ctx.q);

#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	aml_avbc_wrapper_destroy(aml_avbc_get_wrapper());
#endif
	aml_vcodec_dec_info_deinit(ctx);
	aml_vcodec_dec_release(ctx);
#ifdef CONFIG_AMLOGIC_MEDIA_PROXY
	if (ctx->k_producer_session)
		media_proxy_produce_deinit(ctx->k_producer_session);
#endif
	v4l2_fh_del(&ctx->fh);
	v4l2_fh_exit(&ctx->fh);
	v4l2_ctrl_handler_free(&ctx->ctrl_hdl);

	list_del_init(&ctx->list);

	aml_media_mem_free(ctx->empty_flush_buf);
	aml_buf_mgr_release(&ctx->bm);
	aml_v4l_vpp_release_early(ctx);
	kref_put(&ctx->ctx_ref, aml_v4l_ctx_release);
	mutex_unlock(&dev->dev_mutex);
	release_prealloc_job(id);

	return 0;
}

static int v4l2video_file_release(struct inode *inode, struct file *file)
{
	v4l_dbg(0, V4L_DEBUG_CODEC_BUFMGR, "file: %lx, data: %lx\n",
		(ulong) file, (ulong) file->private_data);

	if (file->private_data)
		vdec_frame_buffer_release(file->private_data);

	return 0;
}

const struct file_operations v4l2_file_fops = {
	.release = v4l2video_file_release,
};

int v4l2_alloc_fd(int *fd)
{
	struct file *file = NULL;
	int file_fd = get_unused_fd_flags(O_CLOEXEC);

	if (file_fd < 0) {
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"get unused fd fail\n");
		return -ENODEV;
	}

	file = anon_inode_getfile("v4l2_meta_file", &v4l2_file_fops, NULL, 0);
	if (IS_ERR(file)) {
		put_unused_fd(file_fd);
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"anon_inode_getfile fail\n");
		return -ENODEV;
	}

	file->private_data =
		aml_media_mem_alloc(sizeof(struct file_private_data), GFP_KERNEL);
	if (!file->private_data) {
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"alloc priv data failed.\n");
		return -ENOMEM;
	}

	v4l_dbg(0, V4L_DEBUG_CODEC_BUFMGR, "fd %d, file %lx, data: %lx\n",
		file_fd, (ulong) file, (ulong) file->private_data);

	fd_install(file_fd, file);
	*fd = file_fd;

	return 0;
}

extern const struct file_operations v4l2_file_fops;
bool is_v4l2_buf_file(struct file *file)
{
	return file->f_op == &v4l2_file_fops;
}

int v4l2_check_fd(int fd)
{
	struct file *file;

	file = fget(fd);

	if (!file) {
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"fget fd %d fail!\n", fd);
		return -EBADF;
	}

	if (!is_v4l2_buf_file(file)) {
		fput(file);
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"is_v4l2_buf_file fail!\n");
		return -1;
	}

	fput(file);

	v4l_dbg(0, V4L_DEBUG_CODEC_EXINFO,
		"ioctl ok, comm %s, pid %d\n",
		 current->comm, current->pid);

	return 0;
}

int dmabuf_fd_install_data(int fd, void* data, u32 size)
{
	struct file *file;

	file = fget(fd);

	if (!file) {
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"fget fd %d fail!, comm %s, pid %d\n",
			fd, current->comm, current->pid);
		return -EBADF;
	}

	if (!is_v4l2_buf_file(file)) {
		fput(file);
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"the buf file checked fail!\n");
		return -EBADF;
	}

	memcpy(file->private_data, data, size);

	fput(file);

	return 0;
}

void* v4l_get_vf_handle(int fd)
{
	struct file *file;
	struct file_private_data *data = NULL;
	void *vf_handle = 0;

	file = fget(fd);

	if (!file) {
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"fget fd %d fail!, comm %s, pid %d\n",
			fd, current->comm, current->pid);
		return NULL;
	}

	if (!is_v4l2_buf_file(file)) {
		fput(file);
#if 0
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"the buf file checked fail!\n");
#endif
		return NULL;
	}

	data = (struct file_private_data*) file->private_data;
	if (data) {
		vf_handle = &data->vf;
		v4l_dbg(0, V4L_DEBUG_CODEC_BUFMGR, "file: %lx, data: %lx\n",
			(ulong) file, (ulong) data);
	}

	fput(file);

	return vf_handle;
}


static long v4l2_vcodec_ioctl(struct file *file,
			unsigned int cmd,
			ulong arg)
{
	long ret = 0;
	void __user *argp = (void __user *)arg;

	switch (cmd) {
	case V4LVIDEO_IOCTL_ALLOC_FD:
	{
		u32 v4lvideo_fd = 0;

		ret = v4l2_alloc_fd(&v4lvideo_fd);
		if (ret != 0)
			break;
		put_user(v4lvideo_fd, (u32 __user *)argp);
		v4l_dbg(0, V4L_DEBUG_CODEC_EXINFO,
			"V4LVIDEO_IOCTL_ALLOC_FD fd %d\n",
			v4lvideo_fd);
		break;
	}
	case V4LVIDEO_IOCTL_CHECK_FD:
	{
		u32 v4lvideo_fd = 0;

		get_user(v4lvideo_fd, (u32 __user *)argp);
		ret = v4l2_check_fd(v4lvideo_fd);
		if (ret != 0)
			break;
		v4l_dbg(0, V4L_DEBUG_CODEC_EXINFO,
			"V4LVIDEO_IOCTL_CHECK_FD fd %d\n",
			v4lvideo_fd);
		break;
	}
	case V4LVIDEO_IOCTL_SET_CONFIG_PARAMS:
	{
		struct aml_vcodec_ctx *ctx = NULL;

		if (is_v4l2_buf_file(file))
			break;

		ctx = fh_to_ctx(file->private_data);
		if (copy_from_user((void *)&ctx->config,
			(void *)argp, sizeof(ctx->config))) {
			v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
				"set config parm err\n");
			return -EFAULT;
		}
		break;
	}
	case V4LVIDEO_IOCTL_GET_CONFIG_PARAMS:
	{
		struct aml_vcodec_ctx *ctx = NULL;

		if (is_v4l2_buf_file(file))
			break;

		ctx = fh_to_ctx(file->private_data);
		if (copy_to_user((void *)argp,
			(void *)&ctx->config, sizeof(ctx->config))) {
			v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
				"get config parm err\n");
			return -EFAULT;
		}
		break;
	}
	default:
		return video_ioctl2(file, cmd, arg);
	}
	return ret;
}

#ifdef CONFIG_COMPAT
static long v4l2_compat_ioctl(struct file *file,
	unsigned int cmd, ulong arg)
{
	long ret = 0;

	ret = v4l2_vcodec_ioctl(file, cmd, (ulong)compat_ptr(arg));
	return ret;
}
#endif

static const struct v4l2_file_operations aml_vcodec_fops = {
	.owner		= THIS_MODULE,
	.open		= fops_vcodec_open,
	.release	= fops_vcodec_release,
	.poll		= v4l2_m2m_fop_poll,
	.unlocked_ioctl = v4l2_vcodec_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl32 = v4l2_compat_ioctl,
#endif
	.mmap		= v4l2_m2m_fop_mmap,
};

static ssize_t status_show_func(KV_CLASS_CONST struct class *cls,
	char *buf)
{
	struct aml_vcodec_dev *dev = container_of(cls,
		struct aml_vcodec_dev, v4ldec_class);
	struct aml_vcodec_ctx *ctx = NULL;
	char *pbuf = buf;

	mutex_lock(&dev->dev_mutex);

	if (list_empty(&dev->ctx_list)) {
		pbuf += sprintf(pbuf, "No v4ldec context.\n");
		goto out;
	}

	list_for_each_entry(ctx, &dev->ctx_list, list) {
		/* basic information. */
		pbuf += aml_vdec_basic_information(ctx, pbuf);

		/* buffers status. */
		pbuf += aml_buffer_status(ctx, pbuf);
		pbuf += dump_cma_and_sys_memsize(ctx, pbuf);
	}
out:
	mutex_unlock(&dev->dev_mutex);

	return pbuf - buf;
}

static ssize_t status_show(KV_CLASS_CONST struct class *cls,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	char *pbuf = buf;
	char *tmpbuf = NULL;
	char *ptmpbuf = NULL;
	uint32_t size = 0;
	u32 temp_buf_size = DEBUG_BUFF_SIZE * (vdec_get_core_nr() + 1);

	tmpbuf = vzalloc(temp_buf_size);
	if (!tmpbuf) {
		pr_err("failed alloc buf for status_show\n");
		return -ENOMEM;
	}
	ptmpbuf = tmpbuf;

	ptmpbuf += status_show_func(cls, ptmpbuf);

	size = ptmpbuf - tmpbuf;

	if (size > USER_BUFF_SIZE) {
		buff_show(size, tmpbuf, temp_buf_size);
		pr_info("cat v4ldec status size:%d\n", size);
	} else {
		pbuf += scnprintf(pbuf, USER_BUFF_SIZE, "%s\n", tmpbuf);
	}

	vfree(tmpbuf);

	return pbuf - buf;
}

ssize_t show_v4ldec_state(void *dev, char *buf) {
	struct aml_vcodec_dev *devptr = (struct aml_vcodec_dev *)dev;
	return status_show_func(&devptr->v4ldec_class, buf);
}
EXPORT_SYMBOL(show_v4ldec_state);

static ssize_t mmu_mem_info_show(KV_CLASS_CONST struct class *cls,
	KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	struct aml_vcodec_dev *dev = container_of(cls,
		struct aml_vcodec_dev, v4ldec_class);
	struct aml_vcodec_ctx *ctx = NULL;
	char *pbuf = buf;

	mutex_lock(&dev->dev_mutex);

	if (list_empty(&dev->ctx_list)) {
		pbuf += sprintf(pbuf, "No v4ldec context.\n");
		goto out;
	}

	list_for_each_entry(ctx, &dev->ctx_list, list) {
		pbuf += aml_compressed_info_show(ctx, pbuf);
	}
out:
	mutex_unlock(&dev->dev_mutex);

	return pbuf - buf;
}

static ssize_t dump_path_show(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr, char *buf)
{
	return snprintf(buf, sizeof(dump_path), "%s\n", dump_path);
}

static ssize_t dump_path_store(KV_CLASS_CONST struct class *class,
		KV_CLASS_ATTR_CONST struct class_attribute *attr,
		const char *buf, size_t size)
{
	ssize_t n;
	if (size > sizeof(dump_path))
		pr_err("path too long\n");
	n = snprintf(dump_path, sizeof(dump_path), "%s", buf);
	if (n > 0 && dump_path[n-1] == '\n') {
		dump_path[n-1] = 0;
		pr_info("dump path changed to %s\n", dump_path);
	}
	return size;
}

static CLASS_ATTR_RO(status);
static CLASS_ATTR_RO(mmu_mem_info);
static CLASS_ATTR_RW(dump_path);

static struct attribute *v4ldec_class_attrs[] = {
	&class_attr_status.attr,
	&class_attr_dump_path.attr,
	&class_attr_mmu_mem_info.attr,
	NULL
};

ATTRIBUTE_GROUPS(v4ldec_class);

static int aml_vcodec_probe(struct platform_device *pdev)
{
	struct aml_vcodec_dev *dev;
	struct video_device *vfd_dec;
	int ret = 0;

	dev = devm_kzalloc(&pdev->dev, sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;

	INIT_LIST_HEAD(&dev->ctx_list);
	dev->plat_dev = pdev;
	atomic_set(&dev->vpp_count, 0);

	mutex_init(&dev->dec_mutex);
	mutex_init(&dev->dev_mutex);
	spin_lock_init(&dev->irqlock);

	snprintf(dev->v4l2_dev.name, sizeof(dev->v4l2_dev.name), "%s",
		"[/AML_V4L2_VDEC]");

	ret = v4l2_device_register(&pdev->dev, &dev->v4l2_dev);
	if (ret) {
		dev_err(&pdev->dev, "v4l2_device_register err=%d\n", ret);
		goto err_res;
	}

	init_waitqueue_head(&dev->queue);

	vfd_dec = video_device_alloc();
	if (!vfd_dec) {
		dev_err(&pdev->dev, "Failed to allocate video device\n");
		ret = -ENOMEM;
		goto err_dec_alloc;
	}

	vfd_dec->fops		= &aml_vcodec_fops;
	vfd_dec->ioctl_ops	= &aml_vdec_ioctl_ops;
	vfd_dec->release	= video_device_release;
	vfd_dec->lock		= &dev->dev_mutex;
	vfd_dec->v4l2_dev	= &dev->v4l2_dev;
	vfd_dec->vfl_dir	= VFL_DIR_M2M;
	vfd_dec->device_caps	= V4L2_CAP_VIDEO_M2M_MPLANE |
					V4L2_CAP_STREAMING;

	snprintf(vfd_dec->name, sizeof(vfd_dec->name), "%s",
		AML_VCODEC_DEC_NAME);
	video_set_drvdata(vfd_dec, dev);
	dev->vfd_dec = vfd_dec;
	platform_set_drvdata(pdev, dev);

	dev->m2m_dev_dec = v4l2_m2m_init(&aml_vdec_m2m_ops);
	if (IS_ERR((__force void *)dev->m2m_dev_dec)) {
		dev_err(&pdev->dev, "Failed to init mem2mem dec device\n");
		ret = PTR_ERR((__force void *)dev->m2m_dev_dec);
		goto err_dec_mem_init;
	}

	dev->decode_workqueue =
		alloc_ordered_workqueue("dec-worker",
			__WQ_LEGACY | WQ_MEM_RECLAIM | WQ_HIGHPRI);
	if (!dev->decode_workqueue) {
		dev_err(&pdev->dev, "Failed to create decode workqueue\n");
		ret = -EINVAL;
		goto err_event_workq;
	}

	//dev_set_name(&vdev->dev, "%s%d", name_base, vdev->num);

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 15, 0)
	ret = video_register_device(vfd_dec, VFL_TYPE_GRABBER, 26);
#else
	ret = video_register_device(vfd_dec, VFL_TYPE_VIDEO, 26);
#endif
	if (ret) {
		dev_err(&pdev->dev, "Failed to register video device\n");
		goto err_dec_reg;
	}

	/*init class*/
	dev->v4ldec_class.name = "v4ldec";
#if LINUX_VERSION_CODE <= KERNEL_VERSION(6, 3, 13)
	dev->v4ldec_class.owner = THIS_MODULE;
#endif
	dev->v4ldec_class.class_groups = v4ldec_class_groups;
	ret = class_register(&dev->v4ldec_class);
	if (ret) {
		dev_err(&pdev->dev, "v4l dec class create fail.\n");
		goto err_reg_class;
	}

	ret = aml_canvas_cache_init(dev);
	if (ret) {
		dev_err(&pdev->dev, "v4l dec alloc canvas fail.\n");
		goto err_alloc_canvas;
	}
	register_dump_v4ldec_state_func(dev, show_v4ldec_state);
#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	register_amlogic_avbc_wrapper_fun(aml_avbc_decode);
#endif
	dev_info(&pdev->dev, "v4ldec registered as /dev/video%d\n", vfd_dec->num);

	return 0;

err_alloc_canvas:
	class_unregister(&dev->v4ldec_class);
err_reg_class:
	video_unregister_device(vfd_dec);
err_dec_reg:
	destroy_workqueue(dev->decode_workqueue);
err_event_workq:
	v4l2_m2m_release(dev->m2m_dev_dec);
err_dec_mem_init:
	video_device_release(vfd_dec);
err_dec_alloc:
	v4l2_device_unregister(&dev->v4l2_dev);
err_res:

	return ret;
}

static KV_INT_TO_VOID aml_vcodec_dec_remove(struct platform_device *pdev)
{
	struct aml_vcodec_dev *dev = platform_get_drvdata(pdev);

#if IS_ENABLED(CONFIG_AMLOGIC_MEDIA_WRAPPER)
	unregister_amlogic_avbc_wrapper_fun();
#endif
	flush_workqueue(dev->decode_workqueue);
	destroy_workqueue(dev->decode_workqueue);

	class_unregister(&dev->v4ldec_class);

	if (dev->m2m_dev_dec)
		v4l2_m2m_release(dev->m2m_dev_dec);

	if (dev->vfd_dec)
		video_unregister_device(dev->vfd_dec);

	v4l2_device_unregister(&dev->v4l2_dev);

	aml_canvas_cache_put(dev);

	dev_info(&pdev->dev, "v4ldec removed.\n");

	return KV_RET_x_TO_VOID(0);
}

static const struct of_device_id aml_vcodec_match[] = {
	{.compatible = "amlogic, vcodec-dec",},
	{},
};

MODULE_DEVICE_TABLE(of, aml_vcodec_match);

static struct platform_driver aml_vcodec_dec_driver = {
	.probe	= aml_vcodec_probe,
	.remove	= aml_vcodec_dec_remove,
	.driver	= {
		.name	= AML_VCODEC_DEC_NAME,
		.of_match_table = aml_vcodec_match,
	},
};

static void set_debug_flag(const char *module, int debug_flags)
{
	debug_mode = debug_flags;
}

static int __init amvdec_ports_init(void)
{
	v4l_dbg(0, V4L_DEBUG_CODEC_BUFMGR,
		"v4l dec module init\n");

	if (platform_driver_register(&aml_vcodec_dec_driver)) {
		pr_err("failed to register v4l dec driver\n");
		return -ENODEV;
	}

	register_set_debug_flag_func(DEBUG_AMVDEC_PORTS, set_debug_flag);
	return 0;
}

static void __exit amvdec_ports_exit(void)
{
	pr_info("v4l dec module exit\n");

	platform_driver_unregister(&aml_vcodec_dec_driver);
}

module_init(amvdec_ports_init);
module_exit(amvdec_ports_exit);

EXPORT_SYMBOL(enable_use_cma_first);
MEDIA_PARAM(enable_use_cma_first, bool, 0644);

EXPORT_SYMBOL(debug_mode);
MEDIA_PARAM(debug_mode, uint, 0644);

int t3x_tw_output;
EXPORT_SYMBOL(t3x_tw_output);
MEDIA_PARAM(t3x_tw_output, int, 0644);

u32 disable_vpp_dw_mmu;
EXPORT_SYMBOL(disable_vpp_dw_mmu);
MEDIA_PARAM(disable_vpp_dw_mmu, uint, 0644);

bool aml_set_vfm_enable;
EXPORT_SYMBOL(aml_set_vfm_enable);
MEDIA_PARAM(aml_set_vfm_enable, bool, 0644);

int aml_set_vfm_path;
EXPORT_SYMBOL(aml_set_vfm_path);
MEDIA_PARAM(aml_set_vfm_path, int, 0644);

bool aml_set_vdec_type_enable;
EXPORT_SYMBOL(aml_set_vdec_type_enable);
MEDIA_PARAM(aml_set_vdec_type_enable, bool, 0644);

int aml_set_vdec_type;
EXPORT_SYMBOL(aml_set_vdec_type);
MEDIA_PARAM(aml_set_vdec_type, int, 0644);

int vp9_need_prefix;
EXPORT_SYMBOL(vp9_need_prefix);
MEDIA_PARAM(vp9_need_prefix, int, 0644);

int av1_need_prefix;
EXPORT_SYMBOL(av1_need_prefix);
MEDIA_PARAM(av1_need_prefix, int, 0644);

bool multiplanar;
EXPORT_SYMBOL(multiplanar);
MEDIA_PARAM(multiplanar, bool, 0644);

int dump_capture_frame;
EXPORT_SYMBOL(dump_capture_frame);
MEDIA_PARAM(dump_capture_frame, int, 0644);

int dump_vpp_input;
EXPORT_SYMBOL(dump_vpp_input);
MEDIA_PARAM(dump_vpp_input, int, 0644);

int dump_ge2d_input;
EXPORT_SYMBOL(dump_ge2d_input);
MEDIA_PARAM(dump_ge2d_input, int, 0644);

int dump_output_frame;
EXPORT_SYMBOL(dump_output_frame);
MEDIA_PARAM(dump_output_frame, int, 0644);

u32 dump_output_start_position;
EXPORT_SYMBOL(dump_output_start_position);
MEDIA_PARAM(dump_output_start_position, uint, 0644);

EXPORT_SYMBOL(param_sets_from_ucode);
MEDIA_PARAM(param_sets_from_ucode, bool, 0644);

EXPORT_SYMBOL(enable_drm_mode);
MEDIA_PARAM(enable_drm_mode, bool, 0644);

#ifdef CONFIG_PREEMPT_RT
int bypass_vpp = 1;
#else
int bypass_vpp;
#endif
EXPORT_SYMBOL(bypass_vpp);
MEDIA_PARAM(bypass_vpp, int, 0644);

int force_nv12;
EXPORT_SYMBOL(force_nv12);
MEDIA_PARAM(force_nv12, int, 0644);

int bypass_ge2d;
EXPORT_SYMBOL(bypass_ge2d);
MEDIA_PARAM(bypass_ge2d, int, 0644);

int ge2d_mode;
EXPORT_SYMBOL(ge2d_mode);
MEDIA_PARAM(ge2d_mode, int, 0644);

int max_di_instance = 2;
EXPORT_SYMBOL(max_di_instance);
MEDIA_PARAM(max_di_instance, int, 0644);

int bypass_progressive = 1;
EXPORT_SYMBOL(bypass_progressive);
MEDIA_PARAM(bypass_progressive, int, 0644);

int force_di_permission;
EXPORT_SYMBOL(force_di_permission);
MEDIA_PARAM(force_di_permission, int, 0644);

bool support_mjpeg;
EXPORT_SYMBOL(support_mjpeg);
MEDIA_PARAM(support_mjpeg, bool, 0644);

bool support_format_I420;
EXPORT_SYMBOL(support_format_I420);
MEDIA_PARAM(support_format_I420, bool, 0644);

int force_enable_nr;
EXPORT_SYMBOL(force_enable_nr);
MEDIA_PARAM(force_enable_nr, int, 0644);

int force_enable_di_local_buffer;
EXPORT_SYMBOL(force_enable_di_local_buffer);
MEDIA_PARAM(force_enable_di_local_buffer, int, 0644);

int es_node_expand = 1;
EXPORT_SYMBOL(es_node_expand);
MEDIA_PARAM(es_node_expand, int, 0644);

int dump_es_output_frame;
EXPORT_SYMBOL(dump_es_output_frame);
MEDIA_PARAM(dump_es_output_frame, int, 0644);

int dump_avbcd_frame;
EXPORT_SYMBOL(dump_avbcd_frame);
MEDIA_PARAM(dump_avbcd_frame, int, 0644);

int ge2d_copy = 1;
EXPORT_SYMBOL(ge2d_copy);
MEDIA_PARAM(ge2d_copy, int, 0644);

int disable_avbcd;
EXPORT_SYMBOL(disable_avbcd);
MEDIA_PARAM(disable_avbcd, int, 0644);

int dec_i_frame_once;
EXPORT_SYMBOL(dec_i_frame_once);
MEDIA_PARAM(dec_i_frame_once, int, 0644);

int vpp_bypass_frames;
EXPORT_SYMBOL(vpp_bypass_frames);
MEDIA_PARAM(vpp_bypass_frames, int, 0644);

int bypass_nr_flag;
EXPORT_SYMBOL(bypass_nr_flag);
MEDIA_PARAM(bypass_nr_flag, int, 0644);

u32 trace_config = 0xffffffff;
EXPORT_SYMBOL(trace_config);
MEDIA_PARAM(trace_config, uint, 0644);

int enable_di_post;
EXPORT_SYMBOL(enable_di_post);
MEDIA_PARAM(enable_di_post, int, 0644);

int avbcd_work_mode = 2;
EXPORT_SYMBOL(avbcd_work_mode);
MEDIA_PARAM(avbcd_work_mode, int, 0644);

int crc_dump = 1;
MEDIA_PARAM(crc_dump, int, 0664);

u32 scatter_input_mode = 0;
EXPORT_SYMBOL(scatter_input_mode);
MEDIA_PARAM(scatter_input_mode, uint, 0644);

int scatter_prealloc_size = 0;
EXPORT_SYMBOL(scatter_prealloc_size);
MEDIA_PARAM(scatter_prealloc_size, int, 0644);

u32 disable_es_queue = 0;
EXPORT_SYMBOL(disable_es_queue);
MEDIA_PARAM(disable_es_queue, uint, 0644);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 12, 0)
static struct param_entry amvdec_ports_params[] = {
	PARAM_UINT(debug_mode),
	PARAM_INT(t3x_tw_output),
	PARAM_UINT(disable_vpp_dw_mmu),
	PARAM_BOOL(aml_set_vfm_enable),
	PARAM_INT(aml_set_vfm_path),
	PARAM_BOOL(aml_set_vdec_type_enable),
	PARAM_INT(aml_set_vdec_type),
	PARAM_INT(vp9_need_prefix),
	PARAM_INT(av1_need_prefix),
	PARAM_BOOL(multiplanar),
	PARAM_INT(dump_capture_frame),
	PARAM_INT(dump_vpp_input),
	PARAM_INT(dump_ge2d_input),
	PARAM_INT(dump_output_frame),
	PARAM_INT(dump_output_start_position),
	PARAM_BOOL(param_sets_from_ucode),
	PARAM_BOOL(enable_drm_mode),
	PARAM_INT(bypass_vpp),
	PARAM_INT(force_nv12),
	PARAM_INT(bypass_ge2d),
	PARAM_INT(ge2d_mode),
	PARAM_INT(disable_avbcd),
	PARAM_INT(max_di_instance),
	PARAM_INT(bypass_progressive),
	PARAM_INT(force_di_permission),
	PARAM_BOOL(support_mjpeg),
	PARAM_INT(support_format_I420),
	PARAM_INT(force_enable_nr),
	PARAM_INT(force_enable_di_local_buffer),
	PARAM_INT(es_node_expand),
	PARAM_INT(dump_es_output_frame),
	PARAM_INT(vpp_bypass_frames),
	PARAM_INT(bypass_nr_flag),
	PARAM_UINT(trace_config),
	PARAM_INT(enable_di_post),
	PARAM_INT(avbcd_work_mode),
	PARAM_INT(dec_i_frame_once),
	PARAM_INT(crc_dump),
	PARAM_INT(scatter_prealloc_size),
	PARAM_INT(ge2d_copy),
	PARAM_UINT(scatter_input_mode),
	PARAM_UINT(disable_es_queue),
	{ /* sentinel */ }
};
module_param_cb(amvdec_ports, &key_value_param_ops, &amvdec_ports_params, 0644);
#endif

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("AML video codec V4L2 decoder driver");

