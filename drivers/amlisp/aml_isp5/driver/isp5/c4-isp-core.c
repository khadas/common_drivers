// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2024 Amlogic, Inc. All rights reserved
 */

#include <linux/cleanup.h>

#include <media/v4l2-event.h>

#include "c4-isp-common.h"
#include "hw/c4-isp-hw.h"
#include "hw/c4-isp-regs.h"

#define C4_ISP_CORE_SUBDEV_NAME		"c4-isp-core"

#define C4_ISP_PHASE_OFFSET_0		0
#define C4_ISP_PHASE_OFFSET_1		1
#define C4_ISP_PHASE_OFFSET_NONE	0xff

#define C4_ISP_YUV420_PLNAE0_TARGET	44
#define C4_ISP_YUV420_PLNAE1_TARGET	28
#define C4_ISP_NR_RAW_PLANE0_TARGET	40
#define C4_ISP_NR_RAW_PLANE1_TARGET	56
#define C4_ISP_IPP_RAW_PLANE0_TARGET	40
#define C4_ISP_IPP_RAW_PLANE1_TARGET	48

#define C4_ISP_CORE_DEF_SINK_PAD_FMT	MEDIA_BUS_FMT_SRGGB10_1X10
#define C4_ISP_CORE_DEF_SRC_PAD_FMT	MEDIA_BUS_FMT_YUV10_1X30

static const struct c4_isp_core_format_info c4_isp_core_fmts[] = {
	/* RAW formats */
	{
		.code		= MEDIA_BUS_FMT_SBGGR10_1X10,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_0,
		.yofst		= C4_ISP_PHASE_OFFSET_1,
		.bpp		= 10,
		.bayer_x_ofst	= 0,
		.bayer_y_ofst	= 1,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_ON,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_EN,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_RG,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_R16X4,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SGBRG10_1X10,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_1,
		.yofst		= C4_ISP_PHASE_OFFSET_1,
		.bpp		= 10,
		.bayer_x_ofst	= 1,
		.bayer_y_ofst	= 1,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_ON,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_EN,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SGRBG10_1X10,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_0,
		.yofst		= C4_ISP_PHASE_OFFSET_0,
		.bpp		= 10,
		.bayer_x_ofst	= 0,
		.bayer_y_ofst	= 0,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_ON,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_EN,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SRGGB10_1X10,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_1,
		.yofst		= C4_ISP_PHASE_OFFSET_0,
		.bpp		= 10,
		.bayer_x_ofst	= 1,
		.bayer_y_ofst	= 0,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_ON,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_EN,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_RG,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_R16X4,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SBGGR12_1X12,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_0,
		.yofst		= C4_ISP_PHASE_OFFSET_1,
		.bpp		= 12,
		.bayer_x_ofst	= 0,
		.bayer_y_ofst	= 1,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_ON,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_EN,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_RG,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_R16X4,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SGBRG12_1X12,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_1,
		.yofst		= C4_ISP_PHASE_OFFSET_1,
		.bpp		= 12,
		.bayer_x_ofst	= 1,
		.bayer_y_ofst	= 1,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_ON,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_EN,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SGRBG12_1X12,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_0,
		.yofst		= C4_ISP_PHASE_OFFSET_0,
		.bpp		= 12,
		.bayer_x_ofst	= 0,
		.bayer_y_ofst	= 0,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_ON,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_EN,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG,
		.is_raw		= true,
	}, {
		.code		= MEDIA_BUS_FMT_SRGGB12_1X12,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_RAW),
		.xofst		= C4_ISP_PHASE_OFFSET_1,
		.yofst		= C4_ISP_PHASE_OFFSET_0,
		.bpp		= 12,
		.bayer_x_ofst	= 1,
		.bayer_y_ofst	= 0,
		.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF,
		.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_ON,
		.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
		.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_EN,
		.pixel_type0	= VFCE_AFRCE_CORE_PIXEL_TYPE_0_RG,
		.pixel_type1	= VFCE_AFRCE_CORE_PIXEL_TYPE_1_R16X4,
		.is_raw		= true,
	},
	/* YUV formats */
	{
		.code		= MEDIA_BUS_FMT_YUV10_1X30,
		.pads		= BIT(C4_ISP_CORE_PAD_SOURCE_VIDEO_0) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_VIDEO_1) |
				  BIT(C4_ISP_CORE_PAD_SOURCE_VIDEO_2),
		.xofst		= C4_ISP_PHASE_OFFSET_NONE,
		.yofst		= C4_ISP_PHASE_OFFSET_NONE,
		.is_raw		= false,
	}, {
		.code		= MEDIA_BUS_FMT_UYVY8_2X8,
		.pads		= BIT(C4_ISP_CORE_PAD_SINK_VIDEO),
		.xofst		= C4_ISP_PHASE_OFFSET_NONE,
		.yofst		= C4_ISP_PHASE_OFFSET_NONE,
		.bpp		= 8,
		.is_raw		= false,
	},
};

static const struct c4_isp_core_format_info
*core_find_format_by_code(u32 code, u32 pad)
{
	for (unsigned int i = 0; i < ARRAY_SIZE(c4_isp_core_fmts); i++) {
		const struct c4_isp_core_format_info *info =
			&c4_isp_core_fmts[i];

		if (info->code == code && info->pads & BIT(pad))
			return info;
	}

	return NULL;
}

static const struct c4_isp_core_format_info
*core_find_format_by_index(u32 index, u32 pad)
{
	for (unsigned int i = 0; i < ARRAY_SIZE(c4_isp_core_fmts); i++) {
		const struct c4_isp_core_format_info *info =
			&c4_isp_core_fmts[i];

		if (!(info->pads & BIT(pad)))
			continue;

		if (!index)
			return info;

		index--;
	}

	return NULL;
}

static int c4_isp_core_alloc_buffer(struct c4_isp_core *core,
				    struct c4_isp_core_buffer *buffer,
				    size_t size)
{
	INIT_LIST_HEAD(&buffer->waiting);
	INIT_LIST_HEAD(&buffer->done);
	spin_lock_init(&buffer->lock);
	buffer->cur_buff = NULL;
	buffer->done_buff = NULL;

	for (unsigned int i = 0; i < ARRAY_SIZE(buffer->buff); i++) {
		buffer->buff[i].size = size;
		buffer->buff[i].vaddr = dma_alloc_attrs(core->isp->dev, buffer->buff[i].size,
							&buffer->buff[i].dma_addr, GFP_KERNEL,
							DMA_ATTR_NO_KERNEL_MAPPING);
		if (buffer->buff[i].vaddr) {
			if (i % 2)
				list_add_tail(&buffer->buff[i].list, &buffer->done);
			else
				list_add_tail(&buffer->buff[i].list, &buffer->waiting);
		} else {
			return -ENOMEM;
		}
	}

	return 0;
}

static void c4_isp_core_free_buffer(struct c4_isp_core *core,
				    struct c4_isp_core_buffer *buffer)
{
	for (unsigned int i = 0; i < ARRAY_SIZE(buffer->buff); i++)
		if (buffer->buff[i].vaddr) {
			dma_free_attrs(core->isp->dev, buffer->buff[i].size,
				       buffer->buff[i].vaddr, buffer->buff[i].dma_addr,
				       DMA_ATTR_NO_KERNEL_MAPPING);
			buffer->buff[i].vaddr = NULL;
			buffer->buff[i].dma_addr = 0;
			buffer->buff[i].size = 0;
		}
}

static int c4_isp_core_get_waiting_buff(struct c4_isp_core_buffer *buffer)
{
	guard(spinlock_irqsave)(&buffer->lock);

	buffer->cur_buff = list_first_entry_or_null(&buffer->waiting,
						    struct c4_isp_data_buffer, list);
	if (!buffer->cur_buff)
		return -EINVAL;

	list_del(&buffer->cur_buff->list);

	return 0;
}

static void c4_isp_core_put_done_buff(struct c4_isp_core_buffer *buffer)
{
	guard(spinlock_irqsave)(&buffer->lock);

	list_add_tail(&buffer->cur_buff->list, &buffer->done);
}

static int c4_isp_core_get_done_buff(struct c4_isp_core_buffer *buffer)
{
	guard(spinlock_irqsave)(&buffer->lock);

	buffer->done_buff = list_first_entry_or_null(&buffer->done,
						     struct c4_isp_data_buffer, list);
	if (!buffer->done_buff)
		return -EINVAL;

	list_del(&buffer->done_buff->list);

	return 0;
}

static void c4_isp_core_put_waiting_buff(struct c4_isp_core_buffer *buffer)
{
	guard(spinlock_irqsave)(&buffer->lock);

	list_add_tail(&buffer->done_buff->list, &buffer->waiting);
}

static int c4_isp_core_ippraw0_alloc_buffer(struct c4_isp_core *core,
					   struct v4l2_mbus_framefmt *fmt)
{
	struct c4_isp_core_cfg_info *cfg_info = &core->cfg_info;
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_buffer *ipp_raw = &core->ipp_raw0;
	u32 height;
	size_t size;

	if (cfg_info->work_mode == C4_ISP_ALLSCAN_MODE ||
	    cfg_info->work_mode == C4_ISP_SCANTILE_MODE) {
		if (hwlk->hwlk2_en)
			height = hwlk->mipi_buf_size;
		else
			height = fmt->height;
	} else if (cfg_info->work_mode == C4_ISP_ALLTILE_MODE) {
		if (hwlk->hwlk0_en)
			height = cfg_info->img_mode == C4_ISP_IMAGE_SDR ?
				 hwlk->tile_vsizex2 : hwlk->tile_buf_vsize;
		else
			height = fmt->height;
	} else {
		return -EINVAL;
	}

	size = DIV_ROUND_UP(fmt->width, 32) * DIV_ROUND_UP(height, 4) *
	       (C4_ISP_IPP_RAW_PLANE0_TARGET + C4_ISP_IPP_RAW_PLANE1_TARGET);

	ipp_raw->buff[0].size = size;
	ipp_raw->buff[0].vaddr = dma_alloc_attrs(core->isp->dev, ipp_raw->buff[0].size,
						 &ipp_raw->buff[0].dma_addr, GFP_KERNEL,
						 DMA_ATTR_NO_KERNEL_MAPPING);
	if (ipp_raw->buff[0].vaddr) {
		ipp_raw->cur_buff = &ipp_raw->buff[0];
	} else {
		dev_err(core->isp->dev, "Failed to alloc IPP RAW0 buffer\n");
		ipp_raw->cur_buff = NULL;
		return -ENOMEM;
	}

	return 0;
}

static int c4_isp_core_ippraw1_alloc_buffer(struct c4_isp_core *core,
					    struct v4l2_mbus_framefmt *fmt,
					    const struct c4_isp_core_format_info *info)
{
	struct c4_isp_core_cfg_info *cfg_info = &core->cfg_info;
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_buffer *ipp_raw = &core->ipp_raw1;
	size_t size;
	u32 height;

	if (cfg_info->work_mode == C4_ISP_ALLTILE_MODE &&
	    cfg_info->img_mode == C4_ISP_IMAGE_HDR)
		height = hwlk->tile_vsizex2;
	else
		height = fmt->height;

	if (core->cfg_info.rawtnr_en) {
		size = ALIGN(fmt->width * info->bpp / BITS_PER_BYTE,
			     C4_ISP_WMIF_STRIDE_ALIGN_BYTES);
		size = size * height;
	} else {
		size = DIV_ROUND_UP(fmt->width, 32) * DIV_ROUND_UP(height, 4) *
		       (C4_ISP_IPP_RAW_PLANE0_TARGET + C4_ISP_IPP_RAW_PLANE1_TARGET);
	}

	ipp_raw->buff[0].size = size;
	ipp_raw->buff[0].vaddr = dma_alloc_attrs(core->isp->dev, ipp_raw->buff[0].size,
						 &ipp_raw->buff[0].dma_addr, GFP_KERNEL,
						 DMA_ATTR_NO_KERNEL_MAPPING);
	if (ipp_raw->buff[0].vaddr) {
		ipp_raw->cur_buff = &ipp_raw->buff[0];
	} else {
		ipp_raw->cur_buff = NULL;
		dev_err(core->isp->dev, "Failed to alloc IPP RAW1 buffer\n");
		return -ENOMEM;
	}

	return 0;
}

static void c4_isp_core_ippraw_free_buffer(struct c4_isp_core *core,
					   struct c4_isp_core_buffer *ipp_raw)
{
	if (!ipp_raw->buff[0].vaddr)
		return;

	dma_free_attrs(core->isp->dev, ipp_raw->buff[0].size,
		       ipp_raw->buff[0].vaddr, ipp_raw->buff[0].dma_addr,
		       DMA_ATTR_NO_KERNEL_MAPPING);

	ipp_raw->buff[0].vaddr = NULL;
	ipp_raw->buff[0].dma_addr = 0;
	ipp_raw->buff[0].size = 0;
}

static int c4_isp_core_feraw_alloc_buffer(struct c4_isp_core *core,
					  struct v4l2_mbus_framefmt *fmt)
{
	size_t size;
	int ret;

	size = DIV_ROUND_UP(fmt->width, 32) * DIV_ROUND_UP(fmt->height, 4) *
	       (C4_ISP_NR_RAW_PLANE0_TARGET + C4_ISP_NR_RAW_PLANE1_TARGET);
	core->fe_raw.offset = 0;
	ret = c4_isp_core_alloc_buffer(core, &core->fe_raw, size);
	if (ret) {
		dev_err(core->isp->dev, "Failed to alloc FE raw buffer: %d\n", ret);
		goto err_fe_raw_free_buffer;
	}

	return 0;

err_fe_raw_free_buffer:
	c4_isp_core_free_buffer(core, &core->fe_raw);
	return ret;
}

static void c4_isp_core_feraw_free_buffer(struct c4_isp_core *core)
{
	c4_isp_core_free_buffer(core, &core->fe_raw);
}

static int c4_isp_core_rawtnr_alloc_buffer(struct c4_isp_core *core,
					   struct v4l2_mbus_framefmt *fmt)
{
	size_t size;
	int ret;

	size = ALIGN(DIV_ROUND_UP(fmt->width, 8), C4_ISP_WMIF_STRIDE_ALIGN_BYTES);
	size *= DIV_ROUND_UP(fmt->height, 4) * 2;
	core->bnr_alp.offset = 0;
	ret = c4_isp_core_alloc_buffer(core, &core->bnr_alp, size);
	if (ret) {
		dev_err(core->isp->dev, "Failed to alloc bnr alp buffer: %d\n", ret);
		goto err_bnr_alp_free_buffer;
	}

	return 0;

err_bnr_alp_free_buffer:
	c4_isp_core_free_buffer(core, &core->bnr_alp);
	return ret;
}

static void c4_isp_core_rawtnr_free_buffer(struct c4_isp_core *core)
{
	c4_isp_core_free_buffer(core, &core->bnr_alp);
}

static int c4_isp_core_yuvtnr_alloc_buffer(struct c4_isp_core *core,
					   struct v4l2_mbus_framefmt *fmt)
{
	size_t size;
	int ret;

	size = ALIGN(DIV_ROUND_UP(fmt->width, 4), C4_ISP_WMIF_STRIDE_ALIGN_BYTES) * DIV_ROUND_UP(fmt->height, 4) * 2;
	core->bnr_mn.offset = 0;
	ret = c4_isp_core_alloc_buffer(core, &core->bnr_mn, size);
	if (ret) {
		dev_err(core->isp->dev, "Failed to alloc bnr ds4 buffer: %d\n", ret);
		goto err_bnr_ds4_free_buffer;
	}

	size = DIV_ROUND_UP(fmt->width, 16) * C4_ISP_YUV420_PLNAE0_TARGET * 10 / 8;
	size = ALIGN(size, C4_ISP_WMIF_STRIDE_ALIGN_BYTES) * DIV_ROUND_UP(fmt->height, 4);
	core->yuvnr_body.offset = size;
	size += ALIGN(DIV_ROUND_UP(fmt->width, 16) * C4_ISP_YUV420_PLNAE1_TARGET * 10 / 8, 64) *  DIV_ROUND_UP(fmt->height, 8);
	ret = c4_isp_core_alloc_buffer(core, &core->yuvnr_body, size);
	if (ret) {
		dev_err(core->isp->dev, "Failed to alloc yuvnr body buffer: %d\n", ret);
		goto err_yuvnr_body_free_buffer;
	}

	size = ALIGN(DIV_ROUND_UP(fmt->width, 8), C4_ISP_WMIF_STRIDE_ALIGN_BYTES) * DIV_ROUND_UP(fmt->height, 8) * 2;
	core->yuvnr_alp.offset = 0;
	ret = c4_isp_core_alloc_buffer(core, &core->yuvnr_alp, size);
	if (ret) {
		dev_err(core->isp->dev, "Failed to alloc yuvnr alpha buffer: %d\n", ret);
		goto err_yuvnr_alp_free_buffer;
	}

	return 0;

err_yuvnr_alp_free_buffer:
	c4_isp_core_free_buffer(core, &core->yuvnr_alp);
err_yuvnr_body_free_buffer:
	c4_isp_core_free_buffer(core, &core->yuvnr_body);
err_bnr_ds4_free_buffer:
	c4_isp_core_free_buffer(core, &core->bnr_mn);
	return ret;
}

static void c4_isp_core_yuvtnr_free_buffer(struct c4_isp_core *core)
{
	c4_isp_core_free_buffer(core, &core->yuvnr_alp);
	c4_isp_core_free_buffer(core, &core->yuvnr_body);
	c4_isp_core_free_buffer(core, &core->bnr_mn);
}

static int c4_isp_core_cfg_tile(struct c4_isp_device *isp,
				struct v4l2_mbus_framefmt *fmt)
{
	struct c4_isp_tile_info tile_info = { 0 };
	int ret;

	c4_isp_init_core_tile(isp, fmt);

	ret = c4_isp_calc_sys_tile(isp);
	if (ret) {
		dev_err(isp->dev, "Failed to calc pipe tile\n");
		return ret;
	}

	if (isp->core_tile.mode == ISP_TOP_TILE_CTRL0_TILE_MODE_AVERAGE)
		c4_isp_calc_avg_core_tile(isp, fmt);

	c4_isp_get_tile_info(isp, &tile_info);
	isp->core_tile.hnum = tile_info.hnum;
	isp->core_tile.vnum = tile_info.vnum;

	c4_isp_cfg_sys_tile(isp);

	c4_isp_febe_cfg_tile_crop(isp, 1, false);
	c4_isp_febe_cfg_tile_crop(isp, 2, false);

	return 0;
}

static void c4_isp_core_cfg_be2mif(struct c4_isp_core *core,
				   struct v4l2_subdev_state *state)
{
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_core_format_info fmt_info = { 0 };
	struct v4l2_mbus_framefmt *fmt;

	if (core->cfg_info.out_mode != C4_ISP_OUTPUT_MIF)
		return;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);

	vfce.id = C4_ISP_VFCE_3;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	fmt_info.bpp = 8;
	vfce.info = &fmt_info;
	vfce.body_addr_0 = ISP_BADDR_SCOUT0;
	vfce.wr_ldf_vsize = 0;
	vfce.wr_ldf_en = false;
	c4_isp_vfce_cfg_wmif_uncomp(core->isp, &vfce, C4_ISP_PLANE_Y);

	vfce.id = C4_ISP_VFCE_3;
	vfce.hsize = fmt->width >> 1;
	vfce.vsize = fmt->height;
	fmt_info.bpp = 16;
	vfce.info = &fmt_info;
	vfce.body_addr_0 = ISP_BADDR_SCOUT0 + ISP_FRM_STEP_Y8;
	vfce.wr_ldf_vsize = 0;
	vfce.wr_ldf_en = false;
	c4_isp_vfce_cfg_wmif_uncomp(core->isp, &vfce, C4_ISP_PLANE_UV);
}

static int c4_isp_core_raw2ddr_enable(struct c4_isp_core *core,
				      struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_core_format_info fmt_info = { 0 };
	const struct c4_isp_core_format_info *info;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	info = core_find_format_by_code(fmt->code, C4_ISP_CORE_PAD_SINK_VIDEO);
	fmt_info = *info;

	core->cfg_info.fe2be_link = true;

	core->isp->sending = true;

	c4_isp_top_cfg_allscan_sdr_ctrl(core->isp);
	c4_isp_top_cfg_output_mode(core->isp);

	vfce.id = C4_ISP_VFCE_0;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	/* Only for display */
	fmt_info.bpp = 8;
	vfce.info = &fmt_info;
	vfce.body_addr_0 = ISP_BADDR_SCOUT0;
	vfce.wr_ldf_vsize = 0;
	vfce.wr_ldf_en = false;
	c4_isp_vfce_cfg_wmif_uncomp(core->isp, &vfce, C4_ISP_PLANE_Y);

	c4_isp_hw_link_raw2ddr(core->isp, fmt);

	c4_isp_febe_cfg_allscan_sdr(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, false);
	c4_isp_intf_cfg_raw2ddr_dpth(core->isp); // LKK test
	c4_isp_intf_cfg_ram_ofst(core->isp);

	dev_info(core->isp->dev, "Configure raw2ddr mode\n");

	return 0;
}

static void c4_isp_core_allscan_cfg_nr(struct c4_isp_core *core,
				       struct v4l2_mbus_framefmt *fmt,
				       const struct c4_isp_core_format_info *info)
{
	struct c4_isp_pyr_wmif_params wmif = { 0 };
	struct c4_isp_lite_rmif_params rmif = { 0 };
	struct c4_isp_alp_wmif_params alp_wmif = { 0 };
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };
	struct c4_isp_core_format_info yuv_info = { 0 };
	u32 ram_offset_mode;

	/* Ds pre write*/
	c4_isp_core_get_waiting_buff(&core->bnr_mn);

	wmif.id = C4_ISP_BNR_WMIF;
	wmif.chnl = C4_ISP_PYR_WMIF_CHNL_0;
	wmif.enable = IDWMIF_CFG_0_EN;
	wmif.src_hsize = (fmt->width + 3) / 4;
	wmif.src_vsize = 1;
	wmif.src_bits = 16;
	wmif.addr = core->bnr_mn.cur_buff->dma_addr;
	c4_isp_febe_cfg_bnr_wmif(core->isp, &wmif);

	/* Ds pre read */
	c4_isp_core_get_done_buff(&core->bnr_mn);

	rmif.id = C4_ISP_LITE_RMIF_3;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 4);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_mn.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* YUV NR ctrl */
	c4_isp_febe_cfg_yuvtnr_ctrl(core->isp);

	/* Init YUV info */
	yuv_info.bpp = 10;
	yuv_info.pixel_type0 = VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4;
	yuv_info.pixel_type1 = VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG;
	yuv_info.bayer_x_ofst = 0;
	yuv_info.bayer_y_ofst = 0;
	yuv_info.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF;
	yuv_info.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF;
	yuv_info.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
	yuv_info.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,

	/* Compress YUV */
	c4_isp_core_get_waiting_buff(&core->yuvnr_body);

	if (core->cfg_info.img_mode == C4_ISP_IMAGE_SDR)
		ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_REG;
	else
		ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;

	vfce.id = C4_ISP_VFCE_2;
	vfce.info = &yuv_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.block_mode = VFCE_AFRCE_INPUT_CTRL_BLOCK_MODE_32X2;
	vfce.target_byte0 = C4_ISP_YUV420_PLNAE0_TARGET;
	vfce.target_byte1 = C4_ISP_YUV420_PLNAE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = ram_offset_mode;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = core->isp->fpga_env ? 33 : 17;
	vfce.body_buf_ofst0 = core->isp->fpga_env ? 128 : 64;
	vfce.body_buf_ofst1 = core->isp->fpga_env ? 192 : 96;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->yuvnr_body.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->yuvnr_body.cur_buff->dma_addr + core->yuvnr_body.offset;
	c4_isp_vfce_cfg_yuv420_comp(core->isp, &vfce);

	/* Decompress YUV */
	c4_isp_core_get_done_buff(&core->yuvnr_body);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.info = &yuv_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.afrc_block_mode = VFCD_AFRC0_PARAM_BLOCK_MODE_2X32;
	vfcd.luma_comp_target = C4_ISP_YUV420_PLNAE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_YUV420_PLNAE1_TARGET;
	vfcd.pad_dumy_data = 512;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = core->isp->fpga_env ? 32 : 16;
	vfcd.blk_line_num = 2;
	vfcd.tile_max_hsize = ALIGN(vfcd.hsize, 64);
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->yuvnr_body.done_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = core->yuvnr_body.done_buff->dma_addr + core->yuvnr_body.offset;
	c4_isp_vfcd_cfg_yuv420_decomp(core->isp, &vfcd);

	/* YUVNR alpha write */
	c4_isp_core_get_waiting_buff(&core->yuvnr_alp);

	alp_wmif.enable = ISP_WMIF_CTRL1_EN;
	alp_wmif.src_bits = 16;
	alp_wmif.src_hsize = DIV_ROUND_UP(fmt->width, 8);
	alp_wmif.src_vsize = DIV_ROUND_UP(fmt->height, 8);
	alp_wmif.bits_mode = ISP_WMIF_CTRL5_BITS_MODE_16BITS;
	alp_wmif.pack_mode = ISP_WMIF_CTRL5_PACK_MODE_1X;
	alp_wmif.base_addr = core->yuvnr_alp.cur_buff->dma_addr;
	c4_isp_febe_cfg_alp_wmif(core->isp, &alp_wmif);

	/* YUVNR alpha read */
	c4_isp_core_get_done_buff(&core->yuvnr_alp);

	rmif.id = C4_ISP_LITE_RMIF_4;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 8);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->yuvnr_alp.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);
}

static void c4_isp_core_allscan_sdr(struct c4_isp_core *core)
{
	c4_isp_top_cfg_allscan_sdr_ctrl(core->isp);
	c4_isp_febe_cfg_allscan_sdr(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, false);
	c4_isp_intf_cfg_allscan_sdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);
}

static void c4_isp_core_allscan_hdr(struct c4_isp_core *core,
				    struct v4l2_mbus_framefmt *fmt,
				    const struct c4_isp_core_format_info *info)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	fmt_info.bpp = 12;

	c4_isp_febe_cfg_hdr(core->isp, fmt);
	c4_isp_top_cfg_allscan_hdr_ctrl(core->isp);
	c4_isp_febe_cfg_allscan_hdr(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, false);
	c4_isp_intf_cfg_allscan_hdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	vfce.id = C4_ISP_VFCE_0;
	vfce.info = &fmt_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.target_byte0 = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfce.target_byte1 = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_EN;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = 128;
	vfce.body_buf_ofst0 = 0;
	vfce.body_buf_ofst1 = 64;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.wr_ldf_vsize = hwlk->mipi_buf_size;
	vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST;
	vfce.wr_ldf_en = hwlk->hwlk2_en;
	c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

	vfcd.id = C4_ISP_VFCD_0;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
	vfcd.pad_dumy_data = 2048;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = ALIGN(vfcd.hsize, 64);
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->ipp_raw0.cur_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = hwlk->mipi_buf_size;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
	vfcd.rd_ldf_en = hwlk->hwlk2_en;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
}

static int c4_isp_core_allscan_cfg_mode(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	struct c4_isp_tile_cfg *core_tile = &core->isp->core_tile;
	int ret;

	core_tile->mode = ISP_TOP_TILE_CTRL0_TILE_MODE_SCANLINE;
	core_tile->hsize = fmt->width;
	core_tile->vsize = fmt->height;
	core_tile->hnum = 1;
	core_tile->vnum = 1;

	c4_isp_calc_hwlk_info(core->isp, fmt);
	c4_isp_top_cfg_output_mode(core->isp);

	if (core->cfg_info.img_mode == C4_ISP_IMAGE_SDR) {
		c4_isp_core_allscan_sdr(core);
	} else {
		ret = c4_isp_core_ippraw0_alloc_buffer(core, fmt);
		if (ret)
			return ret;

		c4_isp_core_allscan_hdr(core, fmt, info);
	}

	if (core->cfg_info.yuvtnr_en) {
		ret = c4_isp_core_yuvtnr_alloc_buffer(core, fmt);
		if (ret) {
			c4_isp_core_ippraw_free_buffer(core, &core->ipp_raw0);
			return ret;
		}

		c4_isp_core_allscan_cfg_nr(core, fmt, info);
	}

	return 0;
}

static int c4_isp_core_allscan_enable(struct c4_isp_core *core,
				      struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	const struct c4_isp_core_format_info *info;
	int ret;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	info = core_find_format_by_code(fmt->code, C4_ISP_CORE_PAD_SINK_VIDEO);

	core->cfg_info.fe2be_link = true; // Fixed true
	core->cfg_info.rawtnr_en = false; // Fixed false
	core->cfg_info.yuvtnr_en = true;
	core->cfg_info.lcge_en = true;

	core->isp->hwlk.hwlk0_en = false;
	core->isp->hwlk.hwlk1_en = false;
	core->isp->hwlk.hwlk2_en = false;

	core->isp->sending = true; // Used for interrupt

	c4_isp_febe_cfg_fe2be_link(core->isp, core->cfg_info.fe2be_link);
	c4_isp_febe_cfg_frm_sync(core->isp, true);
	c4_isp_febe_cfg_size(core->isp, fmt);
	c4_isp_febe_cfg_phs_ofst(core->isp, info);
	c4_isp_top_cfg_phs_ofst(core->isp, info);

	ret = c4_isp_core_allscan_cfg_mode(core, fmt, info);
	if (ret)
		return ret;

	c4_isp_hw_link_allscan(core->isp, fmt); // Fixed here
	c4_isp_febe_allscan_start(core->isp);

	dev_info(core->isp->dev, "Configure allscan mode: image mode %u\n",
		 core->cfg_info.img_mode);

	return 0;
}

static void c4_isp_core_allscan_nr_isr(struct c4_isp_core *core)
{
	if (!core->cfg_info.yuvtnr_en)
		return;

	c4_isp_core_put_done_buff(&core->bnr_mn);
	c4_isp_core_put_waiting_buff(&core->bnr_mn);
	c4_isp_core_get_waiting_buff(&core->bnr_mn);
	c4_isp_core_get_done_buff(&core->bnr_mn);

	c4_isp_core_put_done_buff(&core->yuvnr_body);
	c4_isp_core_put_waiting_buff(&core->yuvnr_body);
	c4_isp_core_get_waiting_buff(&core->yuvnr_body);
	c4_isp_core_get_done_buff(&core->yuvnr_body);

	c4_isp_core_put_done_buff(&core->yuvnr_alp);
	c4_isp_core_put_waiting_buff(&core->yuvnr_alp);
	c4_isp_core_get_waiting_buff(&core->yuvnr_alp);
	c4_isp_core_get_done_buff(&core->yuvnr_alp);

	c4_isp_febe_cfg_allscan_nr_buff(core->isp);
}

static int c4_isp_core_scantile_alloc_feraw_buffer(struct c4_isp_core *core,
						    struct v4l2_mbus_framefmt *fmt)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_buffer *fe_raw = &core->fe_raw;
	size_t size;

	if (hwlk->hwlk0_en) {
		size = DIV_ROUND_UP(fmt->width, 32) * DIV_ROUND_UP(hwlk->fe_buf_size, 4) *
		      (C4_ISP_NR_RAW_PLANE0_TARGET + C4_ISP_NR_RAW_PLANE1_TARGET);

		fe_raw->buff[0].size = size;
		fe_raw->buff[0].vaddr = dma_alloc_attrs(core->isp->dev, fe_raw->buff[0].size,
							&fe_raw->buff[0].dma_addr, GFP_KERNEL,
							DMA_ATTR_NO_KERNEL_MAPPING);
		if (fe_raw->buff[0].vaddr) {
			fe_raw->cur_buff = &fe_raw->buff[0];
		} else {
			dev_err(core->isp->dev, "Failed to alloc FE RAW0 buffer\n");
			fe_raw->cur_buff = NULL;
			return -ENOMEM;
		}
	} else {
		return c4_isp_core_feraw_alloc_buffer(core, fmt);
	}

	return 0;
}

static void c4_isp_core_scantile_free_feraw_buffer(struct c4_isp_core *core)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_buffer *fe_raw = &core->fe_raw;

	if (hwlk->hwlk0_en && fe_raw->buff[0].vaddr) {
		dma_free_attrs(core->isp->dev, fe_raw->buff[0].size,
			       fe_raw->buff[0].vaddr, fe_raw->buff[0].dma_addr,
			       DMA_ATTR_NO_KERNEL_MAPPING);

		fe_raw->buff[0].vaddr = NULL;
		fe_raw->buff[0].dma_addr = 0;
		fe_raw->buff[0].size = 0;
	} else {
		c4_isp_core_feraw_free_buffer(core);
	}
}

static void c4_isp_core_scantile_cfg_rawtnr(struct c4_isp_core *core,
					    struct v4l2_mbus_framefmt *fmt,
					    const struct c4_isp_core_format_info *info)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_pyr_wmif_params wmif = { 0 };
	struct c4_isp_lite_rmif_params rmif = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	/* Rawtnr alpha write */
	c4_isp_core_get_waiting_buff(&core->bnr_alp);

	wmif.id = C4_ISP_BNR_WMIF;
	wmif.chnl = C4_ISP_PYR_WMIF_CHNL_1;
	wmif.enable = IDWMIF_CFG_0_EN;
	wmif.src_hsize = (fmt->width + 6) / 8;
	wmif.src_vsize = 1;
	wmif.src_bits = 16;
	wmif.addr = core->bnr_alp.cur_buff->dma_addr;
	c4_isp_febe_cfg_bnr_wmif(core->isp, &wmif);

	/* Rawtnr alpha read */
	c4_isp_core_get_done_buff(&core->bnr_alp);

	rmif.id = C4_ISP_LITE_RMIF_0;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = (fmt->width + 6) / 8;
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_alp.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* Lcge read rawtnr alpha */
	rmif.id = C4_ISP_LITE_RMIF_1;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = (fmt->width + 6) / 8;
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_alp.cur_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* Rawtnr pre read */
	fmt_info.bpp = 12;
	vfcd.id = C4_ISP_VFCD_1;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_NR_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_NR_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
	vfcd.pad_dumy_data = 512;
	vfcd.head_ram_ofst = core->isp->fpga_env ? 32 : 16;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = ALIGN(vfcd.hsize, 64);
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = hwlk->hwlk0_en ? core->fe_raw.cur_buff->dma_addr :
						    core->fe_raw.done_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = hwlk->fe_buf_size;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
	vfcd.rd_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
}

static void c4_isp_core_scantile_cfg_yuvtnr(struct c4_isp_core *core,
					    struct v4l2_mbus_framefmt *fmt,
					    const struct c4_isp_core_format_info *info)
{
	struct c4_isp_pyr_wmif_params wmif = { 0 };
	struct c4_isp_lite_rmif_params rmif = { 0 };
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };
	struct c4_isp_alp_wmif_params alp_wmif = { 0 };
	struct c4_isp_core_format_info yuv_info = { 0 };

	c4_isp_core_get_waiting_buff(&core->bnr_mn);

	/* Ds cur write */
	wmif.id = C4_ISP_BNR_WMIF;
	wmif.chnl = C4_ISP_PYR_WMIF_CHNL_0;
	wmif.enable = IDWMIF_CFG_0_EN;
	wmif.src_hsize = (fmt->width + 3) / 4;
	wmif.src_vsize = 1;
	wmif.src_bits = 16;
	wmif.addr = core->bnr_mn.cur_buff->dma_addr;
	c4_isp_febe_cfg_bnr_wmif(core->isp, &wmif);

	/* Ds cur read */
	rmif.id = C4_ISP_LITE_RMIF_2;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 4);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_mn.cur_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* Ds pre read */
	c4_isp_core_get_done_buff(&core->bnr_mn);

	rmif.id = C4_ISP_LITE_RMIF_3;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 4);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_mn.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* YUV NR ctrl */
	c4_isp_febe_cfg_yuvtnr_ctrl(core->isp);

	/* Init YUV info */
	yuv_info.bpp = 10;
	yuv_info.pixel_type0 = VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4;
	yuv_info.pixel_type1 = VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG;
	yuv_info.bayer_x_ofst = 0;
	yuv_info.bayer_y_ofst = 0;
	yuv_info.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF;
	yuv_info.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF;
	yuv_info.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
	yuv_info.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,

	/* Compress YUV */
	c4_isp_core_get_waiting_buff(&core->yuvnr_body);

	vfce.id = C4_ISP_VFCE_2;
	vfce.info = &yuv_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	/* 2: allscan mode 1: other mode */
	vfce.block_mode = VFCE_AFRCE_INPUT_CTRL_BLOCK_MODE_8X2;
	vfce.target_byte0 = C4_ISP_YUV420_PLNAE0_TARGET;
	vfce.target_byte1 = C4_ISP_YUV420_PLNAE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = core->isp->fpga_env ? 33 : 17;
	vfce.body_buf_ofst0 = core->isp->fpga_env ? 128 : 64;
	vfce.body_buf_ofst1 = core->isp->fpga_env ? 192 : 96;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->yuvnr_body.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->yuvnr_body.cur_buff->dma_addr + core->yuvnr_body.offset;
	c4_isp_vfce_cfg_yuv420_comp(core->isp, &vfce);

	/* Decompress YUV */
	c4_isp_core_get_done_buff(&core->yuvnr_body);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.info = &yuv_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.afrc_block_mode = VFCD_AFRC0_PARAM_BLOCK_MODE_4X16;
	vfcd.luma_comp_target = C4_ISP_YUV420_PLNAE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_YUV420_PLNAE1_TARGET;
	vfcd.pad_dumy_data = 512;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = core->isp->fpga_env ? 32 : 16;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = 1088 + 32;
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->yuvnr_body.done_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = core->yuvnr_body.done_buff->dma_addr + core->yuvnr_body.offset;
	c4_isp_vfcd_cfg_yuv420_decomp(core->isp, &vfcd);

	/* YUV alpha write */
	c4_isp_core_get_waiting_buff(&core->yuvnr_alp);

	alp_wmif.enable = ISP_WMIF_CTRL1_EN;
	alp_wmif.src_bits = 16;
	alp_wmif.src_hsize = DIV_ROUND_UP(fmt->width, 8);
	alp_wmif.src_vsize = DIV_ROUND_UP(fmt->height, 8);
	alp_wmif.bits_mode = ISP_WMIF_CTRL5_BITS_MODE_16BITS;
	alp_wmif.pack_mode = ISP_WMIF_CTRL5_PACK_MODE_1X;
	alp_wmif.base_addr = core->yuvnr_alp.cur_buff->dma_addr;
	c4_isp_febe_cfg_alp_wmif(core->isp, &alp_wmif);

	/* YUV alpha read */
	c4_isp_core_get_done_buff(&core->yuvnr_alp);

	rmif.id = C4_ISP_LITE_RMIF_4;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 8);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->yuvnr_alp.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);
}

static void c4_isp_core_scantile_cfg_sdr(struct c4_isp_core *core)
{
	c4_isp_top_cfg_scantile_sdr_ctrl(core->isp);
	c4_isp_febe_cfg_scantile_sdr(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, true);
	c4_isp_intf_cfg_scantile_sdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);
}

static void c4_isp_core_scantile_cfg_hdr(struct c4_isp_core *core,
					 struct v4l2_mbus_framefmt *fmt,
					 const struct c4_isp_core_format_info *info)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	fmt_info.bpp = 12;

	c4_isp_febe_cfg_hdr(core->isp, fmt);
	c4_isp_top_cfg_scantile_hdr_ctrl(core->isp);
	c4_isp_febe_cfg_scantile_hdr(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, true);
	c4_isp_intf_cfg_scantile_hdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	vfce.id = C4_ISP_VFCE_0;
	vfce.info = &fmt_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.target_byte0 = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfce.target_byte1 = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_EN;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = 128;
	vfce.body_buf_ofst0 = 0;
	vfce.body_buf_ofst1 = 64;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.wr_ldf_vsize = hwlk->mipi_buf_size;
	vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST;
	vfce.wr_ldf_en = hwlk->hwlk2_en;
	c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

	vfcd.id = C4_ISP_VFCD_0;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
	vfcd.pad_dumy_data = 2048;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = ALIGN(vfcd.hsize, 64);
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->ipp_raw0.cur_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = hwlk->mipi_buf_size;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
	vfcd.rd_ldf_en = hwlk->hwlk2_en;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
}

static void c4_isp_core_scantile_cfg_fe2be(struct c4_isp_core *core,
					   struct v4l2_mbus_framefmt *fmt,
					   const struct c4_isp_core_format_info *info)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	if (!hwlk->hwlk0_en) {
		c4_isp_core_get_waiting_buff(&core->fe_raw);
		c4_isp_core_get_done_buff(&core->fe_raw);
	}

	vfce.id = C4_ISP_VFCE_1;
	fmt_info.bpp = 12;
	vfce.info = &fmt_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.target_byte0 = C4_ISP_NR_RAW_PLANE0_TARGET;
	vfce.target_byte1 = C4_ISP_NR_RAW_PLANE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_C;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_C;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_EN;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = 128;
	vfce.body_buf_ofst0 = 0;
	vfce.body_buf_ofst1 = 64;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->fe_raw.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->fe_raw.cur_buff->dma_addr;
	vfce.wr_ldf_vsize = hwlk->fe_buf_size;
	vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST;
	vfce.wr_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

	vfcd.id = C4_ISP_VFCD_4;
	fmt_info.bpp = 12;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_NR_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_NR_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
	vfcd.pad_dumy_data = 2048;
	vfcd.head_ram_ofst = core->isp->fpga_env ? 0 : 32;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = 1088 + 32;
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->fe_raw.cur_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = hwlk->fe_buf_size;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
	vfcd.rd_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
}

static int c4_isp_core_scantile_cfg_mode(struct c4_isp_core *core,
					 struct v4l2_mbus_framefmt *fmt,
					 const struct c4_isp_core_format_info *info)
{
	int ret;

	c4_isp_core_cfg_tile(core->isp, fmt);
	c4_isp_calc_hwlk_info(core->isp, fmt);
	c4_isp_top_cfg_output_mode(core->isp);

	if (core->cfg_info.img_mode == C4_ISP_IMAGE_SDR) {
		c4_isp_core_scantile_cfg_sdr(core);
	} else {
		ret = c4_isp_core_ippraw0_alloc_buffer(core, fmt);
		if (ret)
			return ret;

		c4_isp_core_scantile_cfg_hdr(core, fmt, info);
	}

	ret = c4_isp_core_scantile_alloc_feraw_buffer(core, fmt);
	if (ret)
		goto err_ipp_raw0_free_buffer;

	c4_isp_core_scantile_cfg_fe2be(core, fmt, info);

	if (core->cfg_info.rawtnr_en) {
		ret = c4_isp_core_rawtnr_alloc_buffer(core, fmt);
		if (ret)
			goto err_scantile_free_feraw_buffer;

		c4_isp_core_scantile_cfg_rawtnr(core, fmt, info);
	}

	if (core->cfg_info.yuvtnr_en) {
		ret = c4_isp_core_yuvtnr_alloc_buffer(core, fmt);
		if (ret)
			goto err_rawtnr_free_buffer;

		c4_isp_core_scantile_cfg_yuvtnr(core, fmt, info);
	}

	return 0;

err_rawtnr_free_buffer:
	c4_isp_core_rawtnr_free_buffer(core);
err_scantile_free_feraw_buffer:
	c4_isp_core_scantile_free_feraw_buffer(core);
err_ipp_raw0_free_buffer:
	c4_isp_core_ippraw_free_buffer(core, &core->ipp_raw0);
	return ret;
}

static int c4_isp_core_scantile_enable(struct c4_isp_core *core,
				       struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	const struct c4_isp_core_format_info *info;
	struct c4_isp_tile_info tile_info = { 0 };
	int ret;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	info = core_find_format_by_code(fmt->code, C4_ISP_CORE_PAD_SINK_VIDEO);

	core->cfg_info.fe2be_link = false; // Fixed false
	core->cfg_info.rawtnr_en = true;
	core->cfg_info.yuvtnr_en = true;
	core->cfg_info.lcge_en = true;

	core->isp->hwlk.hwlk0_en = true;
	core->isp->hwlk.hwlk1_en = false;
	core->isp->hwlk.hwlk2_en = true;

	core->isp->sending = true; // Used for interrupt

	c4_isp_febe_cfg_fe2be_link(core->isp, core->cfg_info.fe2be_link);
	c4_isp_febe_cfg_frm_sync(core->isp, true);
	c4_isp_febe_cfg_size(core->isp, fmt);
	c4_isp_febe_cfg_phs_ofst(core->isp, info);
	c4_isp_top_cfg_phs_ofst(core->isp, info);

	ret = c4_isp_core_scantile_cfg_mode(core, fmt, info);
	if (ret)
		return ret;

	c4_isp_get_tile_info(core->isp, &tile_info);
	c4_isp_febe_fanr_cfg_ovlp(core->isp, &core->cfg_info, &tile_info);

	c4_isp_hw_link_scantile(core->isp, fmt);
	c4_isp_febe_scantile_start(core->isp);

	dev_info(core->isp->dev, "Configure scantile mode: image mode %u\n",
		 core->cfg_info.img_mode);

	return 0;
}

static void c4_isp_core_scantile_nr_isr(struct c4_isp_core *core)
{
	if (!core->isp->hwlk.hwlk0_en) {
		c4_isp_core_put_done_buff(&core->fe_raw);
		c4_isp_core_put_waiting_buff(&core->fe_raw);
		c4_isp_core_get_waiting_buff(&core->fe_raw);
		c4_isp_core_get_done_buff(&core->fe_raw);
	}

	c4_isp_febe_cfg_scantile_fe_raw_buff(core->isp);

	if (core->cfg_info.rawtnr_en) {
		c4_isp_core_put_done_buff(&core->bnr_alp);
		c4_isp_core_put_waiting_buff(&core->bnr_alp);
		c4_isp_core_get_waiting_buff(&core->bnr_alp);
		c4_isp_core_get_done_buff(&core->bnr_alp);

		c4_isp_febe_cfg_scantile_rawtnr_buff(core->isp);
	}

	if (core->cfg_info.yuvtnr_en) {
		c4_isp_core_put_done_buff(&core->bnr_mn);
		c4_isp_core_put_waiting_buff(&core->bnr_mn);
		c4_isp_core_get_waiting_buff(&core->bnr_mn);
		c4_isp_core_get_done_buff(&core->bnr_mn);

		c4_isp_core_put_done_buff(&core->yuvnr_body);
		c4_isp_core_put_waiting_buff(&core->yuvnr_body);
		c4_isp_core_get_waiting_buff(&core->yuvnr_body);
		c4_isp_core_get_done_buff(&core->yuvnr_body);

		c4_isp_core_put_done_buff(&core->yuvnr_alp);
		c4_isp_core_put_waiting_buff(&core->yuvnr_alp);
		c4_isp_core_get_waiting_buff(&core->yuvnr_alp);
		c4_isp_core_get_done_buff(&core->yuvnr_alp);

		c4_isp_febe_cfg_scantile_yuvtnr_buff(core->isp);
	}
}

static void c4_isp_core_alltile_cfg_rawtnr(struct c4_isp_core *core,
					   struct v4l2_mbus_framefmt *fmt,
					   const struct c4_isp_core_format_info *info)
{
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_pyr_wmif_params wmif = { 0 };
	struct c4_isp_lite_rmif_params rmif = { 0 };
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	/* Rawtnr alpha write  */
	c4_isp_core_get_waiting_buff(&core->bnr_alp);

	wmif.id = C4_ISP_BNR_WMIF;
	wmif.chnl = C4_ISP_PYR_WMIF_CHNL_1;
	wmif.enable = IDWMIF_CFG_0_EN;
	wmif.src_hsize = (fmt->width + 6) / 8;
	wmif.src_vsize = 1;
	wmif.src_bits = 16;
	wmif.addr = core->bnr_alp.cur_buff->dma_addr;
	c4_isp_febe_cfg_bnr_wmif(core->isp, &wmif);

	/* Rawtnr alpha read */
	c4_isp_core_get_done_buff(&core->bnr_alp);

	rmif.id = C4_ISP_LITE_RMIF_0;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = (fmt->width + 6) / 8;
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_alp.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* Rawtnr ref write */
	c4_isp_core_get_waiting_buff(&core->fe_raw);

	fmt_info.bpp = 12;
	vfce.id = C4_ISP_VFCE_1;
	vfce.info = &fmt_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.target_byte0 = C4_ISP_NR_RAW_PLANE0_TARGET;
	vfce.target_byte1 = C4_ISP_NR_RAW_PLANE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_C;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_C;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_DIS;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = 128;
	vfce.body_buf_ofst0 = 0;
	vfce.body_buf_ofst1 = 64;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->fe_raw.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->fe_raw.cur_buff->dma_addr;
	vfce.wr_ldf_vsize = 0;
	vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST;
	vfce.wr_ldf_en = false;
	c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

	/* Rawtnr ref read */
	c4_isp_core_get_done_buff(&core->fe_raw);

	fmt_info.bpp = 12;
	vfcd.id = C4_ISP_VFCD_1;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_NR_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_NR_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_DIS;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_DIS;
	vfcd.pad_dumy_data = 512;
	vfcd.head_ram_ofst = core->isp->fpga_env ? 32 : 16;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = 1088 + 32;
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->fe_raw.done_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = 0;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
	vfcd.rd_ldf_en = false;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
}

static void c4_isp_core_alltile_cfg_yuvtnr(struct c4_isp_core *core,
					   struct v4l2_mbus_framefmt *fmt,
					   const struct c4_isp_core_format_info *info)
{
	struct c4_isp_pyr_wmif_params wmif = { 0 };
	struct c4_isp_lite_rmif_params rmif = { 0 };
	struct c4_isp_alp_wmif_params alp_wmif = { 0 };
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };
	struct c4_isp_core_format_info yuv_info = { 0 };

	c4_isp_febe_cfg_yuvtnr_ctrl(core->isp);

	/* Initial YUV format information */
	yuv_info.bpp = 10;
	yuv_info.pixel_type0 = VFCE_AFRCE_CORE_PIXEL_TYPE_0_R16X4;
	yuv_info.pixel_type1 = VFCE_AFRCE_CORE_PIXEL_TYPE_1_RG;
	yuv_info.bayer_x_ofst = 0;
	yuv_info.bayer_y_ofst = 0;
	yuv_info.vfce_grgb_comb_en0 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_0_OFF;
	yuv_info.vfce_grgb_comb_en1 = VFCE_AFRCE_INPUT_CTRL_RAW_COMBIN_EN_1_OFF;
	yuv_info.vfcd_grgb_comb_en0 = VFCD_AFRC0_CTRL_GRGB_COMB_DIS,
	yuv_info.vfcd_grgb_comb_en1 = VFCD_AFRC1_CTRL_GRGB_COMB_DIS,

	/* Compress YUV */
	c4_isp_core_get_waiting_buff(&core->yuvnr_body);

	vfce.id = C4_ISP_VFCE_2;
	vfce.info = &yuv_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	/* 2: allscan mode 1: other mode */
	vfce.block_mode = VFCE_AFRCE_INPUT_CTRL_BLOCK_MODE_8X2;
	vfce.target_byte0 = C4_ISP_YUV420_PLNAE0_TARGET;
	vfce.target_byte1 = C4_ISP_YUV420_PLNAE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = core->isp->fpga_env ? 33 : 17;
	vfce.body_buf_ofst0 = core->isp->fpga_env ? 128 : 64;
	vfce.body_buf_ofst1 = core->isp->fpga_env ? 192 : 96;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->yuvnr_body.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->yuvnr_body.cur_buff->dma_addr + core->yuvnr_body.offset;
	c4_isp_vfce_cfg_yuv420_comp(core->isp, &vfce);

	/* Decompress YUV */
	c4_isp_core_get_done_buff(&core->yuvnr_body);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.info = &yuv_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.afrc_block_mode = VFCD_AFRC0_PARAM_BLOCK_MODE_4X16;
	vfcd.luma_comp_target = C4_ISP_YUV420_PLNAE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_YUV420_PLNAE1_TARGET;
	vfcd.pad_dumy_data = 512;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = core->isp->fpga_env ? 32 : 16;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = 1088 + 32;
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->yuvnr_body.done_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = core->yuvnr_body.done_buff->dma_addr + core->yuvnr_body.offset;
	c4_isp_vfcd_cfg_yuv420_decomp(core->isp, &vfcd);

	/* Ds pre write */
	c4_isp_core_get_waiting_buff(&core->bnr_mn);

	wmif.id = C4_ISP_BNR_WMIF;
	wmif.chnl = C4_ISP_PYR_WMIF_CHNL_0;
	wmif.enable = IDWMIF_CFG_0_EN;
	wmif.src_hsize = (fmt->width + 3) / 4;
	wmif.src_vsize = 1;
	wmif.src_bits = 16;
	wmif.addr = core->bnr_mn.cur_buff->dma_addr;
	c4_isp_febe_cfg_bnr_wmif(core->isp, &wmif);

	/* Ds pre read */
	c4_isp_core_get_done_buff(&core->bnr_mn);

	rmif.id = C4_ISP_LITE_RMIF_3;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 4);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->bnr_mn.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);

	/* YUVTNR alpha write */
	c4_isp_core_get_waiting_buff(&core->yuvnr_alp);

	alp_wmif.enable = ISP_WMIF_CTRL1_EN;
	alp_wmif.src_bits = 16;
	alp_wmif.src_hsize = DIV_ROUND_UP(fmt->width, 8);
	alp_wmif.src_vsize = DIV_ROUND_UP(fmt->height, 8);
	alp_wmif.bits_mode = ISP_WMIF_CTRL5_BITS_MODE_16BITS;
	alp_wmif.pack_mode = ISP_WMIF_CTRL5_PACK_MODE_1X;
	alp_wmif.base_addr = core->yuvnr_alp.cur_buff->dma_addr;
	c4_isp_febe_cfg_alp_wmif(core->isp, &alp_wmif);

	/* YUVTNR alpha read */
	c4_isp_core_get_done_buff(&core->yuvnr_alp);

	rmif.id = C4_ISP_LITE_RMIF_4;
	rmif.enable = LITE_MIF0_RMIF_CTRL1_MIF0_EN;
	rmif.src_hsize = DIV_ROUND_UP(fmt->width, 8);
	rmif.src_bits = 16;
	rmif.luma_only = LITE_RMIF_TOP_CTRL_LUMA_ONLY_EN;
	rmif.fmt_mode = LITE_RMIF_TOP_CTRL_FMT_MODE_444;
	rmif.bubble = LITE_MIF0_RMIF_CTRL2_BUBBLE_0;
	rmif.pack_mode = LITE_MIF0_RMIF_CTRL5_PACK_MODE_2X;
	rmif.bits_mode = LITE_MIF0_RMIF_CTRL5_BITS_MODE_16B;
	rmif.addr = core->yuvnr_alp.done_buff->dma_addr;
	c4_isp_febe_cfg_lite_rmif(core->isp, &rmif);
}

static void c4_isp_core_alltile_cfg_sdr(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	c4_isp_top_cfg_alltile_sdr_ctrl(core->isp);
	c4_isp_febe_cfg_alltile_sdr(core->isp);
	c4_isp_intf_cfg_alltile_sdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	fmt_info.bpp = 12;

	vfce.id = C4_ISP_VFCE_0;
	vfce.info = &fmt_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.target_byte0 = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfce.target_byte1 = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_EN;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = 128;
	vfce.body_buf_ofst0 = 0;
	vfce.body_buf_ofst1 = 64;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.wr_ldf_vsize = hwlk->tile_vsizex2;
	vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST;
	vfce.wr_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

	vfcd.id = C4_ISP_VFCD_0;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
	vfcd.pad_dumy_data = 2048;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = 1088 + 32;
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->ipp_raw0.cur_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = hwlk->tile_vsizex2;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
	vfcd.rd_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
}

static void c4_isp_core_alltile_cfg_hdr(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	struct c4_isp_hwlink_info *hwlk = &core->isp->hwlk;
	struct c4_isp_core_format_info fmt_info = *info;
	struct c4_isp_vfce_params vfce = { 0 };
	struct c4_isp_pyr_wmif_params wmif = { 0 };
	struct c4_isp_vfcd_params vfcd = { 0 };

	fmt_info.bpp = 12;

	c4_isp_febe_cfg_hdr(core->isp, fmt);
	c4_isp_top_cfg_alltile_hdr_ctrl(core->isp);
	c4_isp_febe_cfg_alltile_hdr(core->isp);
	c4_isp_intf_cfg_alltile_hdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	vfce.id = C4_ISP_VFCE_0;
	vfce.info = &fmt_info;
	vfce.hsize = fmt->width;
	vfce.vsize = fmt->height;
	vfce.target_byte0 = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfce.target_byte1 = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_Y;
	vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_Y;
	vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
	vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_EN;
	vfce.head_buf_ofst0 = 0;
	vfce.head_buf_ofst1 = 128;
	vfce.body_buf_ofst0 = 0;
	vfce.body_buf_ofst1 = 64;
	vfce.head_addr_0 = 0;
	vfce.body_addr_0 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.head_addr_1 = 0;
	vfce.body_addr_1 = core->ipp_raw0.cur_buff->dma_addr;
	vfce.wr_ldf_vsize = hwlk->tile_buf_vsize;
	vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_LOOP_INI;
	vfce.wr_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

	vfcd.id = C4_ISP_VFCD_0;
	vfcd.info = &fmt_info;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.luma_comp_target = C4_ISP_IPP_RAW_PLANE0_TARGET;
	vfcd.chrm_comp_target = C4_ISP_IPP_RAW_PLANE1_TARGET;
	vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
	vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
	vfcd.pad_dumy_data = 2048;
	vfcd.head_ram_ofst = 0;
	vfcd.head_ram_ofst1 = 0;
	vfcd.blk_line_num = 4;
	vfcd.tile_max_hsize = 1088 + 32;
	vfcd.luma_head_base_addr = 0;
	vfcd.luma_body_base_addr = core->ipp_raw0.cur_buff->dma_addr;
	vfcd.chrm_head_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = hwlk->tile_buf_vsize;
	vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_REG;
	vfcd.rd_ldf_en = hwlk->hwlk0_en;
	c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);

	if (core->cfg_info.rawtnr_en) {
		if (core->isp->info->id == C4_ISP_VIRT_0 ||
		    core->isp->info->id == C4_ISP_VIRT_1) {
			wmif.id = C4_ISP_USER1_WMIF;
			c4_isp_intf_cfg_force_other(core->isp, 1, true);
		} else {
			wmif.id = C4_ISP_USER3_WMIF;
			c4_isp_intf_cfg_force_other(core->isp, 3, true);
		}

		wmif.chnl = C4_ISP_PYR_WMIF_CHNL_1;
		wmif.enable = IDWMIF_CFG_0_EN;
		wmif.src_hsize = fmt->width;
		wmif.src_vsize = fmt->height;
		wmif.src_bits = info->bpp;
		wmif.ldf_vsize = hwlk->tile_vsizex2;
		wmif.ldf_en = hwlk->hwlk0_en;
		wmif.addr = core->ipp_raw1.cur_buff->dma_addr;
		c4_isp_febe_cfg_user_wmif_fmt(core->isp, &wmif);
		c4_isp_febe_cfg_user_wmif_buff(core->isp, &wmif);
		c4_isp_febe_user_wmif_enable(core->isp, &wmif);

		vfcd.id = C4_ISP_VFCD_4;
		vfcd.hsize = fmt->width;
		vfcd.vsize = fmt->height;
		vfcd.info = info;
		vfcd.luma_body_base_addr = core->ipp_raw1.cur_buff->dma_addr;
		vfcd.rd_ldf_vsize = hwlk->tile_vsizex2;
		vfcd.rd_ldf_en = hwlk->hwlk0_en;
		c4_isp_vfcd_cfg_raw_rmif(core->isp, &vfcd);
	} else {
		vfce.id = C4_ISP_VFCE_1;
		vfce.info = &fmt_info;
		vfce.hsize = fmt->width;
		vfce.vsize = fmt->height;
		vfce.target_byte0 = C4_ISP_IPP_RAW_PLANE0_TARGET;
		vfce.target_byte1 = C4_ISP_IPP_RAW_PLANE1_TARGET;
		vfce.bayer_input_plane = VFCE_CHNL0_MODE_BAYER_INPUT_PLANE_FROM_C;
		vfce.frame_ctrl_plane = VFCE_CHNL0_MODE_FRM_CTRL_PLANE_USE_C;
		vfce.ram_offset_mode = VFCE_TOP0_CTRL_1_RAM_OFFSET_MODE_DEFAULT;
		vfce.raw_data_csc_en = VFCE_AFRCE_INPUT_CTRL_RAW_DATA_CSC_EN;
		vfce.head_buf_ofst0 = 0;
		vfce.head_buf_ofst1 = 128;
		vfce.body_buf_ofst0 = 0;
		vfce.body_buf_ofst1 = 64;
		vfce.head_addr_0 = 0;
		vfce.body_addr_0 = core->ipp_raw1.cur_buff->dma_addr;
		vfce.head_addr_1 = 0;
		vfce.body_addr_1 = core->ipp_raw1.cur_buff->dma_addr;
		vfce.wr_ldf_vsize = hwlk->tile_vsizex2;
		vfce.wr_loop_sync = VFCE_MIF_PLANE0_MODE_LOOP_SYNC_FRM_VOFST;
		vfce.wr_ldf_en = hwlk->hwlk0_en;
		c4_isp_vfce_cfg_raw_comp(core->isp, &vfce);

		vfcd.id = C4_ISP_VFCD_1;
		vfcd.info = &fmt_info;
		vfcd.hsize = fmt->width;
		vfcd.vsize = fmt->height;
		vfcd.luma_comp_target = C4_ISP_IPP_RAW_PLANE0_TARGET;
		vfcd.chrm_comp_target = C4_ISP_IPP_RAW_PLANE1_TARGET;
		vfcd.afrc0_raw_csc_en = VFCD_AFRC0_RAW_CSC_CTRL_CSC_EN;
		vfcd.afrc1_raw_csc_en = VFCD_AFRC1_RAW_CSC_CTRL_CSC_EN;
		vfcd.pad_dumy_data = 512;
		vfcd.head_ram_ofst = core->isp->fpga_env ? 32 : 16;
		vfcd.head_ram_ofst1 = 0;
		vfcd.blk_line_num = 4;
		vfcd.tile_max_hsize = 1088 + 32;
		vfcd.luma_head_base_addr = 0;
		vfcd.luma_body_base_addr = core->ipp_raw1.cur_buff->dma_addr;
		vfcd.chrm_head_base_addr = 0;
		vfcd.chrm_body_base_addr = 0;
		vfcd.rd_ldf_vsize = hwlk->tile_vsizex2;
		vfcd.rd_loop_vofst = VFCD_MIF1_URGENT_LOOP_VOFST_SEL_PORT;
		vfcd.rd_ldf_en = hwlk->hwlk0_en;
		c4_isp_vfcd_cfg_raw_decomp(core->isp, &vfcd);
	}
}

static int c4_isp_core_alltile_cfg_mode(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	int ret;

	c4_isp_core_cfg_tile(core->isp, fmt);
	c4_isp_calc_hwlk_info(core->isp, fmt);
	c4_isp_top_cfg_output_mode(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, core->cfg_info.rawtnr_en);

	ret = c4_isp_core_ippraw0_alloc_buffer(core, fmt);
	if (ret)
		return ret;

	if (core->cfg_info.img_mode == C4_ISP_IMAGE_SDR) {
		c4_isp_core_alltile_cfg_sdr(core, fmt, info);
	} else {
		ret = c4_isp_core_ippraw1_alloc_buffer(core, fmt, info);
		if (ret)
			goto err_ipp_raw0_free_buffer;

		c4_isp_core_alltile_cfg_hdr(core, fmt, info);
	}

	if (core->cfg_info.rawtnr_en) {
		ret = c4_isp_core_feraw_alloc_buffer(core, fmt);
		if (ret)
			goto err_ipp_raw1_free_buffer;

		ret = c4_isp_core_rawtnr_alloc_buffer(core, fmt);
		if (ret)
			goto err_feraw_free_buffer;

		c4_isp_core_alltile_cfg_rawtnr(core, fmt, info);
	}

	if (core->cfg_info.yuvtnr_en) {
		ret = c4_isp_core_yuvtnr_alloc_buffer(core, fmt);
		if (ret)
			goto err_rawtnr_free_buffer;

		c4_isp_core_alltile_cfg_yuvtnr(core, fmt, info);
	}

	return 0;

err_rawtnr_free_buffer:
	c4_isp_core_rawtnr_free_buffer(core);
err_feraw_free_buffer:
	c4_isp_core_feraw_free_buffer(core);
err_ipp_raw1_free_buffer:
	c4_isp_core_ippraw_free_buffer(core, &core->ipp_raw1);
err_ipp_raw0_free_buffer:
	c4_isp_core_ippraw_free_buffer(core, &core->ipp_raw0);
	return ret;
}

static int c4_isp_core_alltile_enable(struct c4_isp_core *core,
				      struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	struct c4_isp_tile_info tile_info = { 0 };
	const struct c4_isp_core_format_info *info;
	int ret;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	info = core_find_format_by_code(fmt->code, C4_ISP_CORE_PAD_SINK_VIDEO);

	core->cfg_info.fe2be_link = true; // Fixed true
	core->cfg_info.rawtnr_en = true;
	core->cfg_info.yuvtnr_en = true;
	core->cfg_info.lcge_en = true;

	core->isp->hwlk.hwlk0_en = true;
	core->isp->hwlk.hwlk1_en = false;
	core->isp->hwlk.hwlk2_en = true;

	core->isp->sending = true; // Used for interrupt

	c4_isp_febe_cfg_fe2be_link(core->isp, core->cfg_info.fe2be_link);
	c4_isp_febe_cfg_frm_sync(core->isp, true);
	c4_isp_febe_cfg_size(core->isp, fmt);
	c4_isp_febe_cfg_phs_ofst(core->isp, info);
	c4_isp_top_cfg_phs_ofst(core->isp, info);

	ret = c4_isp_core_alltile_cfg_mode(core, fmt, info);
	if (ret)
		return ret;

	c4_isp_get_tile_info(core->isp, &tile_info);
	c4_isp_febe_fanr_cfg_ovlp(core->isp, &core->cfg_info, &tile_info);

	c4_isp_hw_link_alltile(core->isp, fmt);
	c4_isp_febe_alltile_start(core->isp);

	dev_info(core->isp->dev, "Configure alltile mode: image mode %u\n",
		 core->cfg_info.img_mode);

	return 0;
}

static void c4_isp_core_alltile_nr_isr(struct c4_isp_core *core)
{
	if (core->cfg_info.rawtnr_en) {
		c4_isp_core_put_done_buff(&core->fe_raw);
		c4_isp_core_put_waiting_buff(&core->fe_raw);
		c4_isp_core_get_waiting_buff(&core->fe_raw);
		c4_isp_core_get_done_buff(&core->fe_raw);

		c4_isp_core_put_done_buff(&core->bnr_alp);
		c4_isp_core_put_waiting_buff(&core->bnr_alp);
		c4_isp_core_get_waiting_buff(&core->bnr_alp);
		c4_isp_core_get_done_buff(&core->bnr_alp);

		c4_isp_febe_cfg_alltile_rawtnr_buff(core->isp);
	}

	if (core->cfg_info.yuvtnr_en) {
		c4_isp_core_put_done_buff(&core->bnr_mn);
		c4_isp_core_put_waiting_buff(&core->bnr_mn);
		c4_isp_core_get_waiting_buff(&core->bnr_mn);
		c4_isp_core_get_done_buff(&core->bnr_mn);

		c4_isp_core_put_done_buff(&core->yuvnr_body);
		c4_isp_core_put_waiting_buff(&core->yuvnr_body);
		c4_isp_core_get_waiting_buff(&core->yuvnr_body);
		c4_isp_core_get_done_buff(&core->yuvnr_body);

		c4_isp_core_put_done_buff(&core->yuvnr_alp);
		c4_isp_core_put_waiting_buff(&core->yuvnr_alp);
		c4_isp_core_get_waiting_buff(&core->yuvnr_alp);
		c4_isp_core_get_done_buff(&core->yuvnr_alp);

		c4_isp_febe_cfg_alltile_yuvtnr_buff(core->isp);
	}
}

static void c4_isp_core_offtile_cfg_sdr(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	struct c4_isp_vfcd_params vfcd = { 0 };

	c4_isp_top_cfg_alltile_sdr_ctrl(core->isp);
	c4_isp_febe_cfg_alltile_sdr(core->isp);
	c4_isp_intf_cfg_offtile_sdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	vfcd.id = C4_ISP_VFCD_0;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.info = info;
	vfcd.luma_body_base_addr = 0;
	vfcd.rd_ldf_vsize = 0;
	vfcd.rd_ldf_en = false;
	c4_isp_vfcd_cfg_raw_rmif(core->isp, &vfcd);
}

static void c4_isp_core_offtile_cfg_hdr(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	struct c4_isp_vfcd_params vfcd = { 0 };

	c4_isp_febe_cfg_hdr(core->isp, fmt);
	c4_isp_top_cfg_alltile_hdr_ctrl(core->isp);
	c4_isp_febe_cfg_alltile_hdr(core->isp);
	c4_isp_intf_cfg_offtile_hdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	vfcd.id = C4_ISP_VFCD_0;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.info = info;
	vfcd.luma_body_base_addr = 0;
	vfcd.rd_ldf_vsize = 0;
	vfcd.rd_ldf_en = false;
	c4_isp_vfcd_cfg_raw_rmif(core->isp, &vfcd);

	if (core->cfg_info.rawtnr_en) {
		vfcd.id = C4_ISP_VFCD_4;
		vfcd.hsize = fmt->width;
		vfcd.vsize = fmt->height;
		vfcd.info = info;
		vfcd.luma_body_base_addr = 0;
		vfcd.rd_ldf_vsize = 0;
		vfcd.rd_ldf_en = false;
		c4_isp_vfcd_cfg_raw_rmif(core->isp, &vfcd);
	} else {
		vfcd.id = C4_ISP_VFCD_1;
		vfcd.hsize = fmt->width;
		vfcd.vsize = fmt->height;
		vfcd.info = info;
		vfcd.luma_body_base_addr = 0;
		vfcd.rd_ldf_vsize = 0;
		vfcd.rd_ldf_en = false;
		c4_isp_vfcd_cfg_raw_rmif(core->isp, &vfcd);
	}
}

static int c4_isp_core_offtile_cfg_mode(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	int ret;

	c4_isp_core_cfg_tile(core->isp, fmt);
	c4_isp_calc_hwlk_info(core->isp, fmt);
	c4_isp_top_cfg_output_mode(core->isp);
	c4_isp_febe_cfg_fe2ddr_link(core->isp, core->cfg_info.rawtnr_en);

	if (core->cfg_info.img_mode == C4_ISP_IMAGE_SDR)
		c4_isp_core_offtile_cfg_sdr(core, fmt, info);
	else
		c4_isp_core_offtile_cfg_hdr(core, fmt, info);

	if (core->cfg_info.rawtnr_en) {
		ret = c4_isp_core_feraw_alloc_buffer(core, fmt);
		if (ret)
			return ret;

		ret = c4_isp_core_rawtnr_alloc_buffer(core, fmt);
		if (ret)
			goto err_feraw_free_buffer;

		c4_isp_core_alltile_cfg_rawtnr(core, fmt, info);
	}

	if (core->cfg_info.yuvtnr_en) {
		ret = c4_isp_core_yuvtnr_alloc_buffer(core, fmt);
		if (ret)
			goto err_rawtnr_free_buffer;

		c4_isp_core_alltile_cfg_yuvtnr(core, fmt, info);
	}

	return 0;

err_rawtnr_free_buffer:
	c4_isp_core_rawtnr_free_buffer(core);
err_feraw_free_buffer:
	c4_isp_core_feraw_free_buffer(core);
	return ret;
}

static int c4_isp_core_offtile_enable(struct c4_isp_core *core,
				      struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	struct c4_isp_tile_info tile_info = { 0 };
	const struct c4_isp_core_format_info *info;
	int ret;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	info = core_find_format_by_code(fmt->code, C4_ISP_CORE_PAD_SINK_VIDEO);

	if (core->cfg_info.work_mode == C4_ISP_OFFTILE_MODE) {
		core->cfg_info.fe2be_link = true; // Fixed true
		core->cfg_info.rawtnr_en = true;
		core->cfg_info.yuvtnr_en = true;
		core->cfg_info.lcge_en = true;

		core->isp->hwlk.hwlk0_en = false;
		core->isp->hwlk.hwlk1_en = false;
		core->isp->hwlk.hwlk2_en = false;
	} else {
		core->cfg_info.fe2be_link = true; // Fixed true
		core->cfg_info.rawtnr_en = false;
		core->cfg_info.yuvtnr_en = false;
		core->cfg_info.lcge_en = false;

		core->isp->hwlk.hwlk0_en = false;
		core->isp->hwlk.hwlk1_en = false;
		core->isp->hwlk.hwlk2_en = false;
	}

	core->isp->sending = false; // Used for interrupt

	c4_isp_febe_cfg_fe2be_link(core->isp, core->cfg_info.fe2be_link);
	c4_isp_febe_cfg_frm_sync(core->isp, false);
	c4_isp_febe_cfg_size(core->isp, fmt);
	c4_isp_febe_cfg_phs_ofst(core->isp, info);
	c4_isp_top_cfg_phs_ofst(core->isp, info);

	ret = c4_isp_core_offtile_cfg_mode(core, fmt, info);
	if (ret)
		return ret;

	c4_isp_get_tile_info(core->isp, &tile_info);
	c4_isp_febe_fanr_cfg_ovlp(core->isp, &core->cfg_info, &tile_info);

	c4_isp_hw_link_alltile(core->isp, fmt);
	c4_isp_febe_alltile_start(core->isp);

	if (core->cfg_info.work_mode == C4_ISP_OFFHUGE_MODE)
		c4_isp_febe_cfg_line_tile(core->isp);

	ret = c4_isp_offline_thread_start(core->isp);
	if (ret) {
		dev_err(core->isp->dev, "Failed to start thread\n");
		return ret;
	}

	dev_info(core->isp->dev, "Configure offtile mode: image mode %u\n",
		 core->cfg_info.img_mode);

	return 0;
}

static void c4_isp_core_offpost_cfg_sdr(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	struct c4_isp_vfcd_params vfcd = { 0 };

	c4_isp_top_cfg_allscan_sdr_ctrl(core->isp);
	c4_isp_febe_cfg_offpost_sdr(core->isp);
	c4_isp_intf_cfg_allscan_sdr_dpth(core->isp);
	c4_isp_intf_cfg_ram_ofst(core->isp);

	vfcd.id = C4_ISP_VFCD_2;
	vfcd.hsize = fmt->width;
	vfcd.vsize = fmt->height;
	vfcd.info = info;
	vfcd.luma_body_base_addr = 0;
	vfcd.chrm_body_base_addr = 0;
	vfcd.rd_ldf_vsize = 0;
	vfcd.rd_ldf_en = false;
	c4_isp_vfcd_cfg_nv12_rmif(core->isp, &vfcd);
}

static int c4_isp_core_offpost_cfg_mode(struct c4_isp_core *core,
					struct v4l2_mbus_framefmt *fmt,
					const struct c4_isp_core_format_info *info)
{
	if (core->cfg_info.img_mode != C4_ISP_IMAGE_SDR) {
		dev_err(core->isp->dev, "Invalid image mode for offpost\n");
		return -EINVAL;
	}

	c4_isp_calc_hwlk_info(core->isp, fmt);
	c4_isp_top_cfg_output_mode(core->isp);
	c4_isp_febe_cfg_yuvnr_post(core->isp);

	c4_isp_core_offpost_cfg_sdr(core, fmt, info);

	return 0;
}

static int c4_isp_core_offpost_enable(struct c4_isp_core *core,
				      struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	const struct c4_isp_core_format_info *info;
	int ret;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	info = core_find_format_by_code(fmt->code, C4_ISP_CORE_PAD_SINK_VIDEO);

	core->cfg_info.fe2be_link = false; // Fixed false
	core->cfg_info.rawtnr_en = false;
	core->cfg_info.yuvtnr_en = false;
	core->cfg_info.lcge_en = false;

	core->isp->hwlk.hwlk0_en = false;
	core->isp->hwlk.hwlk1_en = false;
	core->isp->hwlk.hwlk2_en = false;

	core->isp->sending = false; // Used for interrupt

	c4_isp_febe_cfg_fe2be_link(core->isp, core->cfg_info.fe2be_link);
	c4_isp_febe_cfg_frm_sync(core->isp, false);
	c4_isp_febe_cfg_size(core->isp, fmt);
	c4_isp_febe_cfg_phs_ofst(core->isp, info);
	c4_isp_top_cfg_phs_ofst(core->isp, info);

	ret = c4_isp_core_offpost_cfg_mode(core, fmt, info);
	if (ret)
		return ret;

	c4_isp_hw_link_allscan(core->isp, fmt);
	c4_isp_febe_offpost_start(core->isp);

	ret = c4_isp_offline_thread_start(core->isp);
	if (ret) {
		dev_err(core->isp->dev, "Failed to start thread\n");
		return ret;
	}

	dev_info(core->isp->dev, "Configure offpost mode: image mode %u\n",
		 core->cfg_info.img_mode);

	return 0;
}

static void c4_isp_core_init_force_other(struct c4_isp_core *core)
{
	u8 ipp_id = core->isp->info->id;
	u8 ipp_mux_id = (ipp_id == 0 || ipp_id == 1) ? 0 : 2;

	c4_isp_intf_cfg_force_other(core->isp, ipp_mux_id, false);
	c4_isp_intf_cfg_force_other(core->isp, ipp_mux_id + 1, false);
}

static void c4_isp_core_apply_rdma_en(struct c4_isp_core *core)
{
	if (core->cfg_info.work_mode == C4_ISP_OFFTILE_MODE ||
	    core->cfg_info.work_mode == C4_ISP_OFFHUGE_MODE)
		core->isp->rdma_en = core->isp->rdma_alloc_en;
	else
		core->isp->rdma_en = false;

	dev_info(core->isp->dev, "apply rdma_en %u work_mode %u rdma_alloc_en %u\n",
		 core->isp->rdma_en, core->cfg_info.work_mode,
		 core->isp->rdma_alloc_en);
}

static int c4_isp_core_enable(struct c4_isp_core *core, struct v4l2_subdev_state *state)
{
	struct c4_isp_core_cfg_info *cfg_info = &core->cfg_info;
	int ret;

	/* Only for single camera mode */
	if ((cfg_info->work_mode != C4_ISP_OFFTILE_MODE &&
	     cfg_info->work_mode != C4_ISP_OFFPOST_MODE &&
	     cfg_info->work_mode != C4_ISP_OFFHUGE_MODE) ||
	    !core->isp->rdma_en) {
		c4_isp_top_cfg_core_reset(core->isp);
		c4_isp_core_init_force_other(core);

		dev_info(core->isp->dev, "Rest ISP core\n");
	}

	c4_isp_febe_params_pre_cfg(core->isp);

	if (cfg_info->work_mode == C4_ISP_RAW2DDR_MODE)
		ret = c4_isp_core_raw2ddr_enable(core, state);
	else if (cfg_info->work_mode == C4_ISP_ALLSCAN_MODE)
		ret = c4_isp_core_allscan_enable(core, state);
	else if (cfg_info->work_mode == C4_ISP_SCANTILE_MODE)
		ret = c4_isp_core_scantile_enable(core, state);
	else if (cfg_info->work_mode == C4_ISP_ALLTILE_MODE)
		ret = c4_isp_core_alltile_enable(core, state);
	else if (cfg_info->work_mode == C4_ISP_OFFTILE_MODE ||
		 cfg_info->work_mode == C4_ISP_OFFHUGE_MODE)
		ret = c4_isp_core_offtile_enable(core, state);
	else if (cfg_info->work_mode == C4_ISP_OFFPOST_MODE)
		ret = c4_isp_core_offpost_enable(core, state);
	else
		return -EINVAL;

	c4_isp_febe_cfg_nr_dpath(core->isp);
	c4_isp_febe_cfg_nr_enable(core->isp);

	c4_isp_top_cfg_fe_done(core->isp);
	c4_isp_top_cfg_be_done(core->isp);
	c4_isp_top_cfg_opp_done(core->isp);
	c4_isp_top_cfg_febe_undone(core->isp, false);

	c4_isp_core_cfg_be2mif(core, state);

	return 0;
}

static void c4_isp_core_disable(struct c4_isp_core *core)
{
	if (core->cfg_info.work_mode == C4_ISP_OFFTILE_MODE ||
	    core->cfg_info.work_mode == C4_ISP_OFFPOST_MODE ||
	    core->cfg_info.work_mode == C4_ISP_OFFHUGE_MODE)
		c4_isp_offline_thread_stop(core->isp);

	c4_isp_febe_stop(core->isp);

	c4_isp_febe_cfg_nr_disable(core->isp);

	if (core->cfg_info.yuvtnr_en)
		c4_isp_core_yuvtnr_free_buffer(core);

	if (core->cfg_info.rawtnr_en)
		c4_isp_core_rawtnr_free_buffer(core);

	c4_isp_core_ippraw_free_buffer(core, &core->ipp_raw0);
	c4_isp_core_ippraw_free_buffer(core, &core->ipp_raw1);
	c4_isp_core_feraw_free_buffer(core);

	core->cfg_info.fe2be_link = false;
	core->cfg_info.rawtnr_en = false;
	core->cfg_info.yuvtnr_en = false;
	core->cfg_info.lcge_en = false;
}

static bool c4_isp_core_streams_ready(struct c4_isp_core *core)
{
	unsigned int n_links = 0;
	struct media_link *link;

	core->start_count++;

	for_each_media_entity_data_link(&core->sd.entity, link) {
		if ((link->source->index == C4_ISP_CORE_PAD_SOURCE_VIDEO_0 ||
		     link->source->index == C4_ISP_CORE_PAD_SOURCE_VIDEO_1 ||
		     link->source->index == C4_ISP_CORE_PAD_SOURCE_VIDEO_2 ||
		     link->source->index == C4_ISP_CORE_PAD_SOURCE_VIDEO_3 ||
		     link->source->index == C4_ISP_CORE_PAD_SOURCE_RAW) &&
		    link->flags == MEDIA_LNK_FL_ENABLED)
			n_links++;
	}

	return n_links == core->start_count;
}

static int c4_isp_core_enable_streams(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      u32 pad, u64 streams_mask)
{
	struct c4_isp_core *core = v4l2_get_subdevdata(sd);
	struct media_pad *sink_pad;
	struct v4l2_subdev *src_sd;
	int ret;

	if (!c4_isp_core_streams_ready(core))
		return 0;

	core->isp->be_frm_seq = 0;

	ret = c4_isp_core_enable(core, state);
	if (ret) {
		core->start_count--;
		dev_err(core->isp->dev, "Failed to enable core: %d\n", ret);
		return ret;
	}

	sink_pad = &core->pads[C4_ISP_CORE_PAD_SINK_VIDEO];
	core->src_pad = media_pad_remote_pad_unique(sink_pad);
	if (IS_ERR(core->src_pad)) {
		core->start_count--;
		c4_isp_core_disable(core);
		dev_dbg(core->isp->dev,
			"Failed to get source pad for ISP core\n");
		return -EPIPE;
	}

	if (is_media_entity_v4l2_video_device(core->src_pad->entity))
		return 0;

	src_sd = media_entity_to_v4l2_subdev(core->src_pad->entity);

	ret = v4l2_subdev_enable_streams(src_sd, core->src_pad->index, BIT(0));
	if (ret) {
		core->start_count--;
		c4_isp_core_disable(core);
		return ret;
	}

	return 0;
}

static int c4_isp_core_disable_streams(struct v4l2_subdev *sd,
				       struct v4l2_subdev_state *state,
				       u32 pad, u64 streams_mask)
{
	struct c4_isp_core *core = v4l2_get_subdevdata(sd);
	struct v4l2_subdev *src_sd;

	core->start_count--;

	if (core->start_count)
		return 0;

	c4_isp_core_disable(core);

	if (core->src_pad &&
	    is_media_entity_v4l2_subdev(core->src_pad->entity)) {
		src_sd = media_entity_to_v4l2_subdev(core->src_pad->entity);
		v4l2_subdev_disable_streams(src_sd, core->src_pad->index, BIT(0));
	}
	core->src_pad = NULL;

	return 0;
}

static int c4_isp_core_enum_mbus_code(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      struct v4l2_subdev_mbus_code_enum *code)
{
	const struct c4_isp_core_format_info *info;

	switch (code->pad) {
	case C4_ISP_CORE_PAD_SINK_VIDEO:
	case C4_ISP_CORE_PAD_SOURCE_RAW:
	case C4_ISP_CORE_PAD_SOURCE_VIDEO_0:
	case C4_ISP_CORE_PAD_SOURCE_VIDEO_1:
	case C4_ISP_CORE_PAD_SOURCE_VIDEO_2:
		info = core_find_format_by_index(code->index, code->pad);
		if (!info)
			return -EINVAL;

		code->code = info->code;

		break;
	case C4_ISP_CORE_PAD_SINK_PARAMS:
	case C4_ISP_CORE_PAD_SOURCE_STATS:
		if (code->index)
			return -EINVAL;

		code->code = MEDIA_BUS_FMT_METADATA_FIXED;

		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static void c4_isp_core_set_sink_fmt(struct v4l2_subdev_state *state,
				     struct v4l2_subdev_format *format)
{
	struct v4l2_mbus_framefmt *sink_fmt;
	struct v4l2_mbus_framefmt *src_fmt;
	const struct c4_isp_core_format_info *isp_fmt;

	sink_fmt = v4l2_subdev_state_get_format(state, format->pad);

	isp_fmt = core_find_format_by_code(format->format.code, format->pad);
	if (!isp_fmt)
		sink_fmt->code = C4_ISP_CORE_DEF_SINK_PAD_FMT;
	else
		sink_fmt->code = format->format.code;

	sink_fmt->width = clamp_t(u32, format->format.width,
				  C4_ISP_MIN_WIDTH, C4_ISP_MAX_WIDTH);
	sink_fmt->height = clamp_t(u32, format->format.height,
				   C4_ISP_MIN_HEIGHT, C4_ISP_MAX_HEIGHT);
	sink_fmt->field = V4L2_FIELD_NONE;
	sink_fmt->colorspace = V4L2_COLORSPACE_RAW;
	sink_fmt->xfer_func = V4L2_XFER_FUNC_NONE;
	sink_fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	sink_fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;

	for (unsigned int i = C4_ISP_CORE_PAD_SOURCE_VIDEO_0;
	     i < C4_ISP_CORE_PAD_MAX; i++) {
		src_fmt = v4l2_subdev_state_get_format(state, i);

		src_fmt->width  = sink_fmt->width;
		src_fmt->height = sink_fmt->height;
	}

	format->format = *sink_fmt;
}

static void c4_isp_core_set_source_fmt(struct v4l2_subdev_state *state,
				       struct v4l2_subdev_format *format)
{
	const struct c4_isp_core_format_info *isp_fmt;
	struct v4l2_mbus_framefmt *src_fmt;
	struct v4l2_mbus_framefmt *sink_fmt;

	sink_fmt = v4l2_subdev_state_get_format(state,
						C4_ISP_CORE_PAD_SINK_VIDEO);
	src_fmt = v4l2_subdev_state_get_format(state, format->pad);

	isp_fmt = core_find_format_by_code(format->format.code, format->pad);
	if (!isp_fmt)
		src_fmt->code = C4_ISP_CORE_DEF_SRC_PAD_FMT;
	else
		src_fmt->code = format->format.code;

	src_fmt->width = sink_fmt->width;
	src_fmt->height = sink_fmt->height;
	src_fmt->field = V4L2_FIELD_NONE;
	src_fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;

	if (isp_fmt && isp_fmt->is_raw) {
		src_fmt->colorspace = V4L2_COLORSPACE_RAW;
		src_fmt->xfer_func = V4L2_XFER_FUNC_NONE;
		src_fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;
	} else {
		src_fmt->colorspace = V4L2_COLORSPACE_SRGB;
		src_fmt->xfer_func = V4L2_XFER_FUNC_SRGB;
		src_fmt->quantization = V4L2_QUANTIZATION_LIM_RANGE;
	}

	format->format = *src_fmt;
}

static int c4_isp_core_set_fmt(struct v4l2_subdev *sd,
			       struct v4l2_subdev_state *state,
			       struct v4l2_subdev_format *format)
{
	struct c4_isp_core *core = v4l2_get_subdevdata(sd);

	c4_isp_core_apply_rdma_en(core);

	if (format->pad == C4_ISP_CORE_PAD_SINK_VIDEO)
		c4_isp_core_set_sink_fmt(state, format);
	else if (format->pad == C4_ISP_CORE_PAD_SOURCE_VIDEO_0 ||
		 format->pad == C4_ISP_CORE_PAD_SOURCE_VIDEO_1 ||
		 format->pad == C4_ISP_CORE_PAD_SOURCE_VIDEO_2 ||
		 format->pad == C4_ISP_CORE_PAD_SOURCE_RAW)
		c4_isp_core_set_source_fmt(state, format);
	else
		format->format =
			*v4l2_subdev_state_get_format(state, format->pad);

	return 0;
}

static int c4_isp_core_init_state(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;

	/* Video sink pad */
	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_VIDEO);
	fmt->width = C4_ISP_DEFAULT_WIDTH;
	fmt->height = C4_ISP_DEFAULT_HEIGHT;
	fmt->field = V4L2_FIELD_NONE;
	fmt->code = C4_ISP_CORE_DEF_SINK_PAD_FMT;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	fmt->xfer_func = V4L2_XFER_FUNC_NONE;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;

	/* Video source raw pad */
	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SOURCE_RAW);
	fmt->width = C4_ISP_DEFAULT_WIDTH;
	fmt->height = C4_ISP_DEFAULT_HEIGHT;
	fmt->field = V4L2_FIELD_NONE;
	fmt->code = C4_ISP_CORE_DEF_SINK_PAD_FMT;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	fmt->xfer_func = V4L2_XFER_FUNC_NONE;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;

	/* Video source yuv pad */
	for (unsigned int i = C4_ISP_CORE_PAD_SOURCE_VIDEO_0;
	     i < C4_ISP_CORE_PAD_MAX; i++) {
		fmt = v4l2_subdev_state_get_format(state, i);
		fmt->width = C4_ISP_DEFAULT_WIDTH;
		fmt->height = C4_ISP_DEFAULT_HEIGHT;
		fmt->field = V4L2_FIELD_NONE;
		fmt->code = C4_ISP_CORE_DEF_SRC_PAD_FMT;
		fmt->colorspace = V4L2_COLORSPACE_SRGB;
		fmt->xfer_func = V4L2_XFER_FUNC_SRGB;
		fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
		fmt->quantization = V4L2_QUANTIZATION_LIM_RANGE;
	}

	/* Parameters pad */
	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SINK_PARAMS);
	fmt->width = 0;
	fmt->height = 0;
	fmt->field = V4L2_FIELD_NONE;
	fmt->code = MEDIA_BUS_FMT_METADATA_FIXED;

	/* Statistics pad */
	fmt = v4l2_subdev_state_get_format(state, C4_ISP_CORE_PAD_SOURCE_STATS);
	fmt->width = 0;
	fmt->height = 0;
	fmt->field = V4L2_FIELD_NONE;
	fmt->code = MEDIA_BUS_FMT_METADATA_FIXED;

	return 0;
}

static int c4_isp_core_subscribe_event(struct v4l2_subdev *sd,
				       struct v4l2_fh *fh,
				       struct v4l2_event_subscription *sub)
{
	if (sub->type != V4L2_EVENT_FRAME_SYNC)
		return -EINVAL;

	/* V4L2_EVENT_FRAME_SYNC doesn't need id, so should set 0 */
	if (sub->id != 0)
		return -EINVAL;

	return v4l2_event_subscribe(fh, sub, 0, NULL);
}

static const struct v4l2_subdev_pad_ops c4_isp_core_pad_ops = {
	.enum_mbus_code = c4_isp_core_enum_mbus_code,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = c4_isp_core_set_fmt,
	.enable_streams = c4_isp_core_enable_streams,
	.disable_streams = c4_isp_core_disable_streams,
};

static const struct v4l2_subdev_core_ops c4_isp_core_core_ops = {
	.subscribe_event = c4_isp_core_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_ops c4_isp_core_subdev_ops = {
	.core = &c4_isp_core_core_ops,
	.pad = &c4_isp_core_pad_ops,
};

static const struct v4l2_subdev_internal_ops c4_isp_core_internal_ops = {
	.init_state = c4_isp_core_init_state,
};

static int c4_isp_core_vdev_link_validate(struct media_link *link)
{
	struct video_device *vdev =
		media_entity_to_video_device(link->source->entity);
	struct v4l2_subdev *sd =
		media_entity_to_v4l2_subdev(link->sink->entity);
	struct c4_isp_core *core = v4l2_get_subdevdata(sd);
	struct c4_isp_capture *cap = video_get_drvdata(vdev);
	struct v4l2_subdev_format sink_fmt = {
		.which = V4L2_SUBDEV_FORMAT_ACTIVE,
		.pad = link->source->index,
	};
	int ret;

	ret = v4l2_subdev_call_state_active(sd, pad, get_fmt, &sink_fmt);
	if (ret)
		return ret;

	if (sink_fmt.format.width != cap->format.pix_mp.width ||
	    sink_fmt.format.height != cap->format.pix_mp.height ||
	    sink_fmt.format.code != cap->format.info->code) {
		dev_err(core->isp->dev,
			"link %s: %u -> %s: %u not valid: 0x%04x/%ux%u not match 0x%04x/%ux%u\n",
			link->source->entity->name, link->source->index,
			link->sink->entity->name, link->sink->index,
			cap->format.info->code, cap->format.pix_mp.width,
			cap->format.pix_mp.height, sink_fmt.format.code,
			sink_fmt.format.width, sink_fmt.format.height);

		return -EPIPE;
	}

	return 0;
}

static int c4_isp_core_link_validate(struct media_link *link)
{
	int ret;

	if (link->sink->index == C4_ISP_CORE_PAD_SINK_PARAMS)
		return 0;

	if (is_media_entity_v4l2_subdev(link->source->entity))
		ret = v4l2_subdev_link_validate(link);
	else
		ret = c4_isp_core_vdev_link_validate(link);

	return ret;
}

/* Media entity operations */
static const struct media_entity_operations c4_isp_core_entity_ops = {
	.link_validate = c4_isp_core_link_validate,
};

static int c4_isp_core_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct c4_isp_core *core = container_of(ctrl->handler,
						struct c4_isp_core, ctrls);

	switch (ctrl->id) {
	case V4L2_CID_C4_ISP_WORK_MODE:
		core->cfg_info.work_mode = ctrl->val;
		c4_isp_core_apply_rdma_en(core);
		break;
	case V4L2_CID_C4_ISP_IMAGE_MODE:
		core->cfg_info.img_mode = ctrl->val;
		break;
	case V4L2_CID_C4_ISP_OUTPUT_MODE:
		core->cfg_info.out_mode = ctrl->val;
		break;
	case V4L2_CID_C4_ISP_OUTPUT_FPS:
		core->cfg_info.out_fps = ctrl->val;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static const struct v4l2_ctrl_ops c4_isp_core_ctrl_ops = {
	.s_ctrl = c4_isp_core_set_ctrl,
};

static const struct v4l2_ctrl_config c4_isp_core_work_mode_cfg = {
	.ops = &c4_isp_core_ctrl_ops,
	.id = V4L2_CID_C4_ISP_WORK_MODE,
	.name = "C4 ISP5 work mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = C4_ISP_RAW2DDR_MODE,
	.max = C4_ISP_WORK_MODE_MAX,
	.step = 1,
	.def = C4_ISP_ALLSCAN_MODE,
};

static const struct v4l2_ctrl_config c4_isp_core_image_mode_cfg = {
	.ops = &c4_isp_core_ctrl_ops,
	.id = V4L2_CID_C4_ISP_IMAGE_MODE,
	.name = "C4 ISP5 image mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = C4_ISP_IMAGE_SDR,
	.max = C4_ISP_IMAGE_MAX - 1,
	.step = 1,
	.def = C4_ISP_IMAGE_SDR,
};

static const struct v4l2_ctrl_config c4_isp_core_output_mode_cfg = {
	.ops = &c4_isp_core_ctrl_ops,
	.id = V4L2_CID_C4_ISP_OUTPUT_MODE,
	.name = "C4 ISP5 output mode",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = C4_ISP_OUTPUT_ALL_OFF,
	.max = C4_ISP_OUTPUT_MAX - 1,
	.step = 1,
	.def = C4_ISP_OUTPUT_OPP,
};

static const struct v4l2_ctrl_config c4_isp_core_output_fps_cfg = {
	.ops = &c4_isp_core_ctrl_ops,
	.id = V4L2_CID_C4_ISP_OUTPUT_FPS,
	.name = "C4 ISP5 output fps",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = 1,
	.max = 360,
	.step = 1,
	.def = 30,
};

static int c4_isp_core_ctrl_init(struct c4_isp_core *core)
{
	struct v4l2_ctrl *ctrl;

	core->cfg_info.work_mode = C4_ISP_ALLSCAN_MODE;
	core->cfg_info.img_mode = C4_ISP_IMAGE_SDR;
	core->cfg_info.out_mode = C4_ISP_OUTPUT_OPP;
	core->cfg_info.out_fps = 30;

	v4l2_ctrl_handler_init(&core->ctrls, 4);

	ctrl = v4l2_ctrl_new_custom(&core->ctrls, &c4_isp_core_work_mode_cfg, NULL);
	if (!ctrl) {
		dev_err(core->isp->dev, "Failed to set mode cfg ctrl\n");
		return -EINVAL;
	}

	ctrl = v4l2_ctrl_new_custom(&core->ctrls, &c4_isp_core_image_mode_cfg, NULL);
	if (!ctrl) {
		dev_err(core->isp->dev, "Failed to set hdr cfg ctrl\n");
		return -EINVAL;
	}

	ctrl = v4l2_ctrl_new_custom(&core->ctrls, &c4_isp_core_output_mode_cfg, NULL);
	if (!ctrl) {
		dev_err(core->isp->dev, "Failed to set output cfg ctrl\n");
		return -EINVAL;
	}

	ctrl = v4l2_ctrl_new_custom(&core->ctrls, &c4_isp_core_output_fps_cfg, NULL);
	if (!ctrl) {
		dev_err(core->isp->dev, "Failed to set output fps cfg ctrl\n");
		return -EINVAL;
	}

	core->sd.ctrl_handler = &core->ctrls;

	return 0;
}

static void c4_isp_core_ctrl_deinit(struct c4_isp_core *core)
{
	v4l2_ctrl_handler_free(&core->ctrls);
}

void c4_isp_core_queue_sof(struct c4_isp_device *isp)
{
	struct v4l2_event event = {
		.type = V4L2_EVENT_FRAME_SYNC,
	};

	event.u.frame_sync.frame_sequence = isp->be_frm_seq;
	v4l2_event_queue(isp->core.sd.devnode, &event);
}

int c4_isp_core_register(struct c4_isp_device *isp)
{
	struct c4_isp_core *core = &isp->core;
	struct v4l2_subdev *sd = &core->sd;
	int ret;

	v4l2_subdev_init(sd, &c4_isp_core_subdev_ops);
	sd->owner = THIS_MODULE;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	sd->internal_ops = &c4_isp_core_internal_ops;
	snprintf(sd->name, sizeof(sd->name), "%s", C4_ISP_CORE_SUBDEV_NAME);

	sd->entity.function = MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;
	sd->entity.ops = &c4_isp_core_entity_ops;

	core->start_count = 0;
	core->isp = isp;
	sd->dev = isp->dev;
	v4l2_set_subdevdata(sd, core);

	core->pads[C4_ISP_CORE_PAD_SINK_VIDEO].flags = MEDIA_PAD_FL_SINK;
	core->pads[C4_ISP_CORE_PAD_SINK_PARAMS].flags = MEDIA_PAD_FL_SINK;
	core->pads[C4_ISP_CORE_PAD_SOURCE_STATS].flags = MEDIA_PAD_FL_SOURCE;
	core->pads[C4_ISP_CORE_PAD_SOURCE_RAW].flags = MEDIA_PAD_FL_SOURCE;
	core->pads[C4_ISP_CORE_PAD_SOURCE_VIDEO_0].flags = MEDIA_PAD_FL_SOURCE;
	core->pads[C4_ISP_CORE_PAD_SOURCE_VIDEO_1].flags = MEDIA_PAD_FL_SOURCE;
	core->pads[C4_ISP_CORE_PAD_SOURCE_VIDEO_2].flags = MEDIA_PAD_FL_SOURCE;
	core->pads[C4_ISP_CORE_PAD_SOURCE_VIDEO_3].flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, C4_ISP_CORE_PAD_MAX,
				     core->pads);
	if (ret)
		return ret;

	ret = c4_isp_core_ctrl_init(core);
	if (ret)
		goto err_entity_cleanup;

	ret = v4l2_subdev_init_finalize(sd);
	if (ret)
		goto err_ctrl_deinit;

	ret = v4l2_device_register_subdev(&isp->v4l2_dev, sd);
	if (ret)
		goto err_subdev_cleanup;

	return 0;

err_subdev_cleanup:
	v4l2_subdev_cleanup(sd);
err_ctrl_deinit:
	c4_isp_core_ctrl_deinit(core);
err_entity_cleanup:
	media_entity_cleanup(&sd->entity);
	return ret;
}

void c4_isp_core_unregister(struct c4_isp_device *isp)
{
	struct c4_isp_core *core = &isp->core;
	struct v4l2_subdev *sd = &core->sd;

	v4l2_device_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	c4_isp_core_ctrl_deinit(core);
	media_entity_cleanup(&sd->entity);
}

void c4_isp_core_nr_isr(struct c4_isp_device *isp)
{
	struct c4_isp_core *core = &isp->core;

	if (isp->be_frm_seq < 4)
		c4_isp_febe_cfg_nr_dpath(isp);

	switch (core->cfg_info.work_mode) {
	case C4_ISP_ALLSCAN_MODE:
		c4_isp_core_allscan_nr_isr(core);
		break;
	case C4_ISP_SCANTILE_MODE:
		c4_isp_core_scantile_nr_isr(core);
		break;
	case C4_ISP_ALLTILE_MODE:
	case C4_ISP_OFFTILE_MODE:
	case C4_ISP_OFFHUGE_MODE:
		c4_isp_core_alltile_nr_isr(core);
		break;
	default:
		break;
	}
}
