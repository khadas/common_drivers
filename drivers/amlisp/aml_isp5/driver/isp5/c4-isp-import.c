// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include <linux/cleanup.h>
#include <linux/pm_runtime.h>

#include <media/v4l2-ctrls.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-mc.h>
#include <media/videobuf2-dma-contig.h>

#include "c4-isp-common.h"
#include "hw/c4-isp-hw.h"
#include "hw/c4-isp-regs.h"

static const struct c4_isp_cap_format_info imp_formats[] = {
	/* RAW10 */
	{
		.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		.fourcc = V4L2_PIX_FMT_SBGGR10,
		.num_planes = 2,
		.bpp[0] = 10,
		.bpp[1] = 10,
		.hdiv = 1,
		.vdiv = 1,
	}, {
		.code = MEDIA_BUS_FMT_SGBRG10_1X10,
		.fourcc = V4L2_PIX_FMT_SGBRG10,
		.num_planes = 2,
		.bpp[0] = 10,
		.bpp[1] = 10,
		.hdiv = 1,
		.vdiv = 1,
	}, {
		.code = MEDIA_BUS_FMT_SGRBG10_1X10,
		.fourcc = V4L2_PIX_FMT_SGRBG10,
		.num_planes = 2,
		.bpp[0] = 10,
		.bpp[1] = 10,
		.hdiv = 1,
		.vdiv = 1,
	}, {
		.code = MEDIA_BUS_FMT_SRGGB10_1X10,
		.fourcc = V4L2_PIX_FMT_SRGGB10,
		.num_planes = 2,
		.bpp[0] = 10,
		.bpp[1] = 10,
		.hdiv = 1,
		.vdiv = 1,
	},
	/* RAW12 */
	{
		.code = MEDIA_BUS_FMT_SBGGR12_1X12,
		.fourcc = V4L2_PIX_FMT_SBGGR12,
		.num_planes = 2,
		.bpp[0] = 12,
		.bpp[1] = 12,
		.hdiv = 1,
		.vdiv = 1,
	}, {
		.code = MEDIA_BUS_FMT_SGBRG12_1X12,
		.fourcc = V4L2_PIX_FMT_SGBRG12,
		.num_planes = 2,
		.bpp[0] = 12,
		.bpp[1] = 12,
		.hdiv = 1,
		.vdiv = 1,
	}, {
		.code = MEDIA_BUS_FMT_SGRBG12_1X12,
		.fourcc = V4L2_PIX_FMT_SGRBG12,
		.num_planes = 2,
		.bpp[0] = 12,
		.bpp[1] = 12,
		.hdiv = 1,
		.vdiv = 1,
	}, {
		.code = MEDIA_BUS_FMT_SRGGB12_1X12,
		.fourcc = V4L2_PIX_FMT_SRGGB12,
		.num_planes = 2,
		.bpp[0] = 12,
		.bpp[1] = 12,
		.hdiv = 1,
		.vdiv = 1,
	},
	/* YUV */
	{
		.code = MEDIA_BUS_FMT_UYVY8_2X8,
		.fourcc = V4L2_PIX_FMT_NV12M,
		.num_planes = 2,
		.bpp[0] = 8,
		.bpp[1] = 16,
		.hdiv = 2,
		.vdiv = 2,
	},
};

static const struct c4_isp_cap_format_info *c4_imp_find_fmt(u32 fourcc)
{
	for (unsigned int i = 0; i < ARRAY_SIZE(imp_formats); i++) {
		if (imp_formats[i].fourcc == fourcc)
			return &imp_formats[i];
	}

	return NULL;
}

static void c4_imp_try_fmt(struct v4l2_pix_format_mplane *pix_mp)
{
	const struct c4_isp_cap_format_info *fmt;
	struct v4l2_plane_pix_format *plane;

	fmt = c4_imp_find_fmt(pix_mp->pixelformat);
	if (!fmt)
		fmt = &imp_formats[0];

	pix_mp->width = clamp(pix_mp->width, C4_ISP_MIN_WIDTH,
			      C4_ISP_MAX_WIDTH);
	pix_mp->height = clamp(pix_mp->height, C4_ISP_MIN_HEIGHT,
			       C4_ISP_MAX_HEIGHT);
	pix_mp->pixelformat = fmt->fourcc;
	pix_mp->field = V4L2_FIELD_NONE;
	pix_mp->colorspace = V4L2_COLORSPACE_RAW;
	pix_mp->ycbcr_enc = V4L2_YCBCR_ENC_601;
	pix_mp->quantization = V4L2_QUANTIZATION_FULL_RANGE;

	pix_mp->num_planes = fmt->num_planes;
	memset(pix_mp->plane_fmt, 0, sizeof(pix_mp->plane_fmt));

	for (u32 i = 0; i < fmt->num_planes; i++) {
		unsigned int hdiv = (i == 0) ? 1 : fmt->hdiv;
		unsigned int vdiv = (i == 0) ? 1 : fmt->vdiv;

		plane = &pix_mp->plane_fmt[i];

		plane->bytesperline = DIV_ROUND_UP(pix_mp->width, hdiv) *
				      fmt->bpp[i] / BITS_PER_BYTE;
		plane->bytesperline = ALIGN(plane->bytesperline,
					    C4_ISP_WMIF_STRIDE_ALIGN_BYTES);
		plane->sizeimage = plane->bytesperline *
				   DIV_ROUND_UP(pix_mp->height, vdiv);
	}
}

static int c4_isp_imp_querycap(struct file *file, void *fh,
			       struct v4l2_capability *imp)
{
	strscpy(imp->driver, C4_ISP_DRIVER_NAME, sizeof(imp->driver));
	strscpy(imp->card, "AML C4 ISP5", sizeof(imp->card));

	return 0;
}

static int c4_isp_imp_enum_fmt(struct file *file, void *fh,
			       struct v4l2_fmtdesc *f)
{
	const struct c4_isp_cap_format_info *fmt;
	unsigned int index = 0;
	unsigned int i;

	if (!f->mbus_code) {
		if (f->index >= ARRAY_SIZE(imp_formats))
			return -EINVAL;

		fmt = &imp_formats[f->index];
		f->pixelformat = fmt->fourcc;
		f->mbus_code = fmt->code;
		return 0;
	}

	for (i = 0; i < ARRAY_SIZE(imp_formats); i++) {
		fmt = &imp_formats[i];
		if (f->mbus_code != fmt->code)
			continue;

		if (index++ == f->index) {
			f->pixelformat = imp_formats[i].fourcc;
			return 0;
		}
	}

	return -EINVAL;
}

static int c4_isp_imp_g_fmt_mplane(struct file *file, void *fh,
				   struct v4l2_format *f)
{
	struct c4_isp_capture *imp = video_drvdata(file);

	f->fmt.pix_mp = imp->format.pix_mp;

	return 0;
}

static int c4_isp_imp_s_fmt_mplane(struct file *file, void *fh,
				   struct v4l2_format *f)
{
	struct c4_isp_capture *imp = video_drvdata(file);

	c4_imp_try_fmt(&f->fmt.pix_mp);

	imp->format.pix_mp = f->fmt.pix_mp;
	imp->format.info = c4_imp_find_fmt(f->fmt.pix_mp.pixelformat);

	return 0;
}

static int c4_isp_imp_try_fmt_mplane(struct file *file, void *fh,
				     struct v4l2_format *f)
{
	c4_imp_try_fmt(&f->fmt.pix_mp);

	return 0;
}

static int c4_isp_imp_enum_frmsize(struct file *file, void *fh,
				   struct v4l2_frmsizeenum *fsize)
{
	const struct c4_isp_cap_format_info *fmt;

	if (fsize->index)
		return -EINVAL;

	fmt = c4_imp_find_fmt(fsize->pixel_format);
	if (!fmt)
		return -EINVAL;

	fsize->type = V4L2_FRMSIZE_TYPE_STEPWISE;
	fsize->stepwise.min_width = C4_ISP_MIN_WIDTH;
	fsize->stepwise.min_height = C4_ISP_MIN_HEIGHT;
	fsize->stepwise.max_width = C4_ISP_MAX_WIDTH;
	fsize->stepwise.max_height = C4_ISP_MAX_HEIGHT;
	fsize->stepwise.step_width = 2;
	fsize->stepwise.step_height = 2;

	return 0;
}

static const struct v4l2_ioctl_ops isp_imp_v4l2_ioctl_ops = {
	.vidioc_querycap		= c4_isp_imp_querycap,
	.vidioc_enum_fmt_vid_out	= c4_isp_imp_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane	= c4_isp_imp_g_fmt_mplane,
	.vidioc_s_fmt_vid_out_mplane	= c4_isp_imp_s_fmt_mplane,
	.vidioc_try_fmt_vid_out_mplane	= c4_isp_imp_try_fmt_mplane,
	.vidioc_reqbufs			= vb2_ioctl_reqbufs,
	.vidioc_querybuf		= vb2_ioctl_querybuf,
	.vidioc_qbuf			= vb2_ioctl_qbuf,
	.vidioc_expbuf			= vb2_ioctl_expbuf,
	.vidioc_dqbuf			= vb2_ioctl_dqbuf,
	.vidioc_prepare_buf		= vb2_ioctl_prepare_buf,
	.vidioc_create_bufs		= vb2_ioctl_create_bufs,
	.vidioc_streamon		= vb2_ioctl_streamon,
	.vidioc_streamoff		= vb2_ioctl_streamoff,
	.vidioc_enum_framesizes         = c4_isp_imp_enum_frmsize,
	.vidioc_subscribe_event		= v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event	= v4l2_event_unsubscribe,
};

static const struct v4l2_file_operations isp_imp_v4l2_fops = {
	.open = v4l2_fh_open,
	.release = vb2_fop_release,
	.poll = vb2_fop_poll,
	.unlocked_ioctl = video_ioctl2,
	.mmap = vb2_fop_mmap,
};

static int c4_isp_imp_vb2_queue_setup(struct vb2_queue *q,
				      unsigned int *num_buffers,
				      unsigned int *num_planes,
				      unsigned int sizes[],
				      struct device *alloc_devs[])
{
	struct c4_isp_capture *imp = vb2_get_drv_priv(q);
	const struct v4l2_pix_format_mplane *pix_mp = &imp->format.pix_mp;
	unsigned int i;

	if (*num_planes) {
		if (*num_planes != pix_mp->num_planes)
			return -EINVAL;

		for (i = 0; i < pix_mp->num_planes; i++)
			if (sizes[i] < pix_mp->plane_fmt[i].sizeimage)
				return -EINVAL;

		return 0;
	}

	*num_planes = pix_mp->num_planes;
	for (i = 0; i < pix_mp->num_planes; i++)
		sizes[i] = pix_mp->plane_fmt[i].sizeimage;

	return 0;
}

static void c4_isp_imp_vb2_buf_queue(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);
	struct c4_isp_cap_buffer *buf =
			container_of(v4l2_buf, struct c4_isp_cap_buffer, vb);
	struct c4_isp_capture *imp = vb2_get_drv_priv(vb->vb2_queue);

	scoped_guard(spinlock_irqsave, &imp->isp->thrd_info->buff_lock) {
		list_add_tail(&buf->list, &imp->isp->thrd_info->pending);
		reinit_completion(&imp->done);
	}

	wait_for_completion_timeout(&imp->done, msecs_to_jiffies(600));
}

static int c4_isp_imp_vb2_buf_prepare(struct vb2_buffer *vb)
{
	struct c4_isp_capture *imp = vb2_get_drv_priv(vb->vb2_queue);
	unsigned long size;

	for (unsigned int i = 0; i < imp->format.pix_mp.num_planes; i++) {
		size = imp->format.pix_mp.plane_fmt[i].sizeimage;
		if (vb2_plane_size(vb, i) < size) {
			dev_err(imp->isp->dev,
				"User buffer too small (%ld < %lu)\n",
				vb2_plane_size(vb, i), size);
			return -EINVAL;
		}

		vb2_set_plane_payload(vb, i, size);
	}

	return 0;
}

static int c4_isp_imp_vb2_buf_init(struct vb2_buffer *vb)
{
	struct c4_isp_capture *imp = vb2_get_drv_priv(vb->vb2_queue);
	struct vb2_v4l2_buffer *v4l2_buf = to_vb2_v4l2_buffer(vb);
	struct c4_isp_cap_buffer *buf =
		container_of(v4l2_buf, struct c4_isp_cap_buffer, vb);

	for (unsigned int i = 0; i < imp->format.pix_mp.num_planes; i++)
		buf->dma_addr[i] = vb2_dma_contig_plane_dma_addr(vb, i);

	return 0;
}

static void c4_isp_imp_vb2_stop_streaming(struct vb2_queue *q)
{
	struct c4_isp_capture *imp = vb2_get_drv_priv(q);
	struct c4_isp_thread_info *thrd_info = imp->isp->thrd_info;
	struct c4_isp_cap_buffer *buff;
	struct list_head *pos, *n;
	bool wait_inflight = false;

	scoped_guard(spinlock_irqsave, &thrd_info->buff_lock) {
		list_for_each_safe(pos, n, &thrd_info->pending) {
			buff = list_entry(pos, struct c4_isp_cap_buffer, list);
			if (buff->vb.vb2_buf.vb2_queue == q) {
				list_del(pos);
				vb2_buffer_done(&buff->vb.vb2_buf, VB2_BUF_STATE_ERROR);
			}
		}
		if (thrd_info->buff &&
		    thrd_info->buff->vb.vb2_buf.vb2_queue == q)
			wait_inflight = true;
	}
	if (wait_inflight)
		wait_for_completion_timeout(&imp->done, msecs_to_jiffies(600));

	dev_info(imp->isp->dev, "Import video device stop\n");
}

static const struct vb2_ops isp_imp_vb2_ops = {
	.queue_setup = c4_isp_imp_vb2_queue_setup,
	.buf_queue = c4_isp_imp_vb2_buf_queue,
	.buf_prepare = c4_isp_imp_vb2_buf_prepare,
	.buf_init = c4_isp_imp_vb2_buf_init,
	.wait_prepare = vb2_ops_wait_prepare,
	.wait_finish = vb2_ops_wait_finish,
	.stop_streaming = c4_isp_imp_vb2_stop_streaming,
};

int c4_isp_imp_register(struct c4_isp_device *isp)
{
	struct c4_isp_capture *imp = &isp->imp;
	struct video_device *vdev = &imp->vdev;
	struct vb2_queue *vb2_q = &imp->vb2_q;
	int ret;

	imp->id = 0;
	imp->rsz = NULL;
	imp->isp = isp;
	imp->format.pix_mp.width = C4_ISP_DEFAULT_WIDTH;
	imp->format.pix_mp.height = C4_ISP_DEFAULT_HEIGHT;
	imp->format.pix_mp.field = V4L2_FIELD_NONE;
	imp->format.pix_mp.pixelformat = V4L2_PIX_FMT_SRGGB12;
	imp->format.pix_mp.colorspace = V4L2_COLORSPACE_RAW;
	imp->format.pix_mp.quantization =V4L2_QUANTIZATION_FULL_RANGE;
	imp->format.info = c4_imp_find_fmt(imp->format.pix_mp.pixelformat);
	c4_imp_try_fmt(&imp->format.pix_mp);
	INIT_LIST_HEAD(&imp->pending);
	spin_lock_init(&imp->buff_lock);
	mutex_init(&imp->lock);
	init_completion(&imp->done);

	snprintf(vdev->name, sizeof(vdev->name), "c4-isp-imp");
	vdev->fops = &isp_imp_v4l2_fops;
	vdev->ioctl_ops = &isp_imp_v4l2_ioctl_ops;
	vdev->v4l2_dev = &imp->isp->v4l2_dev;
	vdev->lock = &imp->lock;
	vdev->minor = -1;
	vdev->queue = vb2_q;
	vdev->release = video_device_release_empty;
	vdev->device_caps = V4L2_CAP_VIDEO_OUTPUT_MPLANE |
			    V4L2_CAP_STREAMING | V4L2_CAP_IO_MC;
	vdev->vfl_dir = VFL_DIR_TX;
	video_set_drvdata(vdev, imp);

	vb2_q->drv_priv = imp;
	vb2_q->mem_ops = &vb2_dma_contig_memops;
	vb2_q->ops = &isp_imp_vb2_ops;
	vb2_q->type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	vb2_q->io_modes = VB2_DMABUF | VB2_MMAP;
	vb2_q->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	vb2_q->buf_struct_size = sizeof(struct c4_isp_cap_buffer);
	vb2_q->dev = imp->isp->dev;
	vb2_q->lock = &imp->lock;

	ret = vb2_queue_init(vb2_q);
	if (ret)
		goto err_destroy;

	imp->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&vdev->entity, 1, &imp->pad);
	if (ret)
		goto err_queue_release;

	ret = video_register_device(vdev, VFL_TYPE_VIDEO, C4_V4L2_VIDEO_BEGIN_NUM);
	if (ret) {
		dev_err(imp->isp->dev,
			"Failed to register %s: %d\n", vdev->name, ret);
		goto err_entity_cleanup;
	}

	return 0;

err_entity_cleanup:
	media_entity_cleanup(&vdev->entity);
err_queue_release:
	vb2_queue_release(vb2_q);
err_destroy:
	mutex_destroy(&imp->lock);
	return ret;
}

void c4_isp_imp_unregister(struct c4_isp_device *isp)
{
	struct c4_isp_capture *imp = &isp->imp;

	vb2_queue_release(&imp->vb2_q);
	media_entity_cleanup(&imp->vdev.entity);
	video_unregister_device(&imp->vdev);
	mutex_destroy(&imp->lock);
}
