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
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/timer.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/dma-buf.h>
#include <linux/amlogic/media/codec_mm/codec_mm.h>
#include <linux/amlogic/media/codec_mm/dmabuf_manage.h>
#include <uapi/linux/swab.h>
#include "../vdec_drv_if.h"
#include "../aml_vcodec_util.h"
#include "../aml_vcodec_dec.h"
#include "../aml_vcodec_drv.h"
#include "../aml_vcodec_adapt.h"
#include "../vdec_drv_base.h"
#include "aml_vp9_parser.h"
#include "vdec_vp9_trigger.h"
#include "../utils/common.h"

#define KERNEL_ATRACE_TAG KERNEL_ATRACE_TAG_V4L2
#include <trace/events/meson_atrace.h>

#define PREFIX_SIZE	(16)

#define NAL_TYPE(value)				((value) & 0x1F)
#define HEADER_BUFFER_SIZE			(32 * 1024)
#define SYNC_CODE				(0x498342)

extern int vp9_need_prefix;
bool need_trigger;
int dump_cnt = 0;

/**
 * struct vp9_fb - vp9 decode frame buffer information
 * @vdec_fb_va  : virtual address of struct vdec_fb
 * @y_fb_dma    : dma address of Y frame buffer (luma)
 * @c_fb_dma    : dma address of C frame buffer (chroma)
 * @poc         : picture order count of frame buffer
 * @reserved    : for 8 bytes alignment
 */
struct vp9_fb {
	uint64_t vdec_fb_va;
	uint64_t y_fb_dma;
	uint64_t c_fb_dma;
	int32_t poc;
	uint32_t reserved;
};

/**
 * struct vdec_vp9_dec_info - decode information
 * @dpb_sz		: decoding picture buffer size
 * @resolution_changed  : resolution change happen
 * @reserved		: for 8 bytes alignment
 * @bs_dma		: Input bit-stream buffer dma address
 * @y_fb_dma		: Y frame buffer dma address
 * @c_fb_dma		: C frame buffer dma address
 * @vdec_fb_va		: VDEC frame buffer struct virtual address
 */
struct vdec_vp9_dec_info {
	uint32_t dpb_sz;
	uint32_t resolution_changed;
	uint32_t reserved;
	uint64_t bs_dma;
	uint64_t y_fb_dma;
	uint64_t c_fb_dma;
	uint64_t vdec_fb_va;
};

/**
 * struct vdec_vp9_vsi - shared memory for decode information exchange
 *                        between VPU and Host.
 *                        The memory is allocated by VPU then mapping to Host
 *                        in vpu_dec_init() and freed in vpu_dec_deinit()
 *                        by VPU.
 *                        AP-W/R : AP is writer/reader on this item
 *                        VPU-W/R: VPU is write/reader on this item
 * @hdr_buf      : Header parsing buffer (AP-W, VPU-R)
 * @list_free    : free frame buffer ring list (AP-W/R, VPU-W)
 * @list_disp    : display frame buffer ring list (AP-R, VPU-W)
 * @dec          : decode information (AP-R, VPU-W)
 * @pic          : picture information (AP-R, VPU-W)
 * @crop         : crop information (AP-R, VPU-W)
 */
struct vdec_vp9_vsi {
	char *header_buf;
	int sps_size;
	int pps_size;
	int sei_size;
	int head_offset;
	struct vdec_vp9_dec_info dec;
	struct vdec_pic_info pic;
	struct vdec_pic_info cur_pic;
	struct v4l2_rect crop;
	bool is_combine;
	int nalu_pos;
	struct vp9_param_sets ps;
};

/**
 * struct vdec_vp9_inst - vp9 decoder instance
 * @num_nalu : how many nalus be decoded
 * @ctx      : point to aml_vcodec_ctx
 * @vsi      : VPU shared information
 */
struct vdec_vp9_inst {
	unsigned int num_nalu;
	struct aml_vcodec_ctx *ctx;
	struct aml_vdec_adapt vdec;
	struct vdec_vp9_vsi *vsi;
	struct aml_dec_params parms;
	struct completion comp;
	struct vdec_comp_buf_info comp_info;
};

static int vdec_write_nalu(struct vdec_vp9_inst *inst,
	u8 *buf, u32 size, u64 ts, ulong meta_ptr, chunk_free free);
static int parser_head_metadata_with_dma(struct aml_vdec_adapt *ada_ctx,
	ulong addr, u32 count, u64 timestamp, u32 handle,
	chunk_free free, void* priv, ulong meta_ptr, bool scatter_input);

static void get_pic_info(struct vdec_vp9_inst *inst,
			 struct vdec_pic_info *pic)
{
	*pic = inst->vsi->pic;

	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_EXINFO,
		"pic(%d, %d), buf(%d, %d)\n",
		 pic->visible_width, pic->visible_height,
		 pic->coded_width, pic->coded_height);
}

static void get_crop_info(struct vdec_vp9_inst *inst, struct v4l2_rect *cr)
{
	cr->left = inst->vsi->crop.left;
	cr->top = inst->vsi->crop.top;
	cr->width = inst->vsi->crop.width;
	cr->height = inst->vsi->crop.height;

	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_EXINFO,
		"l=%d, t=%d, w=%d, h=%d\n",
		 cr->left, cr->top, cr->width, cr->height);
}

static void get_dpb_size(struct vdec_vp9_inst *inst, unsigned int *dpb_sz)
{
	*dpb_sz = inst->vsi->dec.dpb_sz;
	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_EXINFO, "sz=%d\n", *dpb_sz);
}

static u32 vdec_config_default_parms(u8 *parm)
{
	u8 *pbuf = parm;

	pbuf += sprintf(pbuf, "parm_v4l_codec_enable:1;");
	pbuf += sprintf(pbuf, "parm_v4l_buffer_margin:7;");
	pbuf += sprintf(pbuf, "vp9_double_write_mode:1;");
	pbuf += sprintf(pbuf, "vp9_buf_width:1920;");
	pbuf += sprintf(pbuf, "vp9_buf_height:1088;");
	pbuf += sprintf(pbuf, "vp9_max_pic_w:4096;");
	pbuf += sprintf(pbuf, "vp9_max_pic_h:2304;");
	pbuf += sprintf(pbuf, "save_buffer_mode:0;");
	pbuf += sprintf(pbuf, "no_head:0;");
	pbuf += sprintf(pbuf, "parm_v4l_canvas_mem_mode:0;");
	pbuf += sprintf(pbuf, "parm_v4l_canvas_mem_endian:0;");

	return parm - pbuf;
}

static void vdec_parser_parms(struct vdec_vp9_inst *inst)
{
	struct aml_vcodec_ctx *ctx = inst->ctx;

	v4l_dbg(ctx, V4L_DEBUG_CODEC_EXINFO,
		"%s:parms_status = 0x%x, present_flag = %d, hdr.signal_type 0x%x\n",
		__func__, ctx->config.parm.dec.parms_status,
		ctx->config.parm.dec.hdr.color_parms.present_flag, ctx->config.parm.dec.hdr.signal_type);
	if (ctx->config.parm.dec.parms_status &
		V4L2_CONFIG_PARM_DECODE_CFGINFO) {
		u8 *pbuf = ctx->config.buf;

		pbuf += sprintf(pbuf, "parm_v4l_codec_enable:1;");
		pbuf += sprintf(pbuf, "parm_v4l_buffer_margin:%d;",
			ctx->config.parm.dec.cfg.ref_buf_margin);
		pbuf += sprintf(pbuf, "vp9_double_write_mode:%d;",
			ctx->config.parm.dec.cfg.double_write_mode);
		pbuf += sprintf(pbuf, "vp9_triple_write_mode:%d;",
			ctx->config.parm.dec.cfg.triple_write_mode);
		pbuf += sprintf(pbuf, "vp9_buf_width:%d;",
			ctx->config.parm.dec.cfg.init_width);
		pbuf += sprintf(pbuf, "vp9_buf_height:%d;",
			ctx->config.parm.dec.cfg.init_height);
		pbuf += sprintf(pbuf, "save_buffer_mode:0;");
		pbuf += sprintf(pbuf, "parm_v4l_canvas_mem_mode:%d;",
			ctx->config.parm.dec.cfg.canvas_mem_mode);
		pbuf += sprintf(pbuf, "parm_v4l_canvas_mem_endian:%d;",
			ctx->config.parm.dec.cfg.canvas_mem_endian);
		pbuf += sprintf(pbuf, "parm_v4l_low_latency_mode:%d;",
			ctx->config.parm.dec.cfg.low_latency_mode);
		pbuf += sprintf(pbuf, "parm_v4l_metadata_config_flag:%d;",
			ctx->config.parm.dec.cfg.metadata_config_flag);
		pbuf += sprintf(pbuf, "parm_v4l_duration:%d;",
			ctx->config.parm.dec.cfg.duration);
		ctx->config.length = pbuf - ctx->config.buf;
	} else {
		ctx->config.parm.dec.cfg.double_write_mode = 1;
		ctx->config.parm.dec.cfg.ref_buf_margin = 7;
		ctx->config.length = vdec_config_default_parms(ctx->config.buf);
	}

	if (ctx->config.parm.dec.parms_status &
		V4L2_CONFIG_PARM_DECODE_HDRINFO) {
		u8 *pbuf = ctx->config.buf + ctx->config.length;
		if (ctx->config.parm.dec.hdr.color_parms.present_flag) {
			pbuf += sprintf(pbuf, "HDRStaticInfo:%d;", 1);
			pbuf += sprintf(pbuf, "signal_type:%d;",
				ctx->config.parm.dec.hdr.signal_type);
			pbuf += sprintf(pbuf, "mG.x:%d;",
				ctx->config.parm.dec.hdr.color_parms.primaries[0][0]);
			pbuf += sprintf(pbuf, "mG.y:%d;",
				ctx->config.parm.dec.hdr.color_parms.primaries[0][1]);
			pbuf += sprintf(pbuf, "mB.x:%d;",
				ctx->config.parm.dec.hdr.color_parms.primaries[1][0]);
			pbuf += sprintf(pbuf, "mB.y:%d;",
				ctx->config.parm.dec.hdr.color_parms.primaries[1][1]);
			pbuf += sprintf(pbuf, "mR.x:%d;",
				ctx->config.parm.dec.hdr.color_parms.primaries[2][0]);
			pbuf += sprintf(pbuf, "mR.y:%d;",
				ctx->config.parm.dec.hdr.color_parms.primaries[2][1]);
			pbuf += sprintf(pbuf, "mW.x:%d;",
				ctx->config.parm.dec.hdr.color_parms.white_point[0]);
			pbuf += sprintf(pbuf, "mW.y:%d;",
				ctx->config.parm.dec.hdr.color_parms.white_point[1]);
			pbuf += sprintf(pbuf, "mMaxDL:%d;",
				ctx->config.parm.dec.hdr.color_parms.luminance[0] * 10000);
			pbuf += sprintf(pbuf, "mMinDL:%d;",
				ctx->config.parm.dec.hdr.color_parms.luminance[1]);
			pbuf += sprintf(pbuf, "mMaxCLL:%d;",
				ctx->config.parm.dec.hdr.color_parms.content_light_level.max_content);
			pbuf += sprintf(pbuf, "mMaxFALL:%d;",
				ctx->config.parm.dec.hdr.color_parms.content_light_level.max_pic_average);
		}else {
			pbuf += sprintf(pbuf, "signal_type:%d;",
				ctx->config.parm.dec.hdr.signal_type);
		}
			ctx->config.length	= pbuf - ctx->config.buf;
			inst->parms.hdr		= ctx->config.parm.dec.hdr;
			inst->parms.parms_status |= V4L2_CONFIG_PARM_DECODE_HDRINFO;
	}
	v4l_dbg(ctx, V4L_DEBUG_CODEC_EXINFO,
		"config.buf = %s, ctx->config.length %d\n", ctx->config.buf, ctx->config.length);

	inst->vdec.config	= ctx->config;
	inst->parms.cfg		= ctx->config.parm.dec.cfg;

	inst->parms.parms_status |= V4L2_CONFIG_PARM_DECODE_CFGINFO;
}

static int vdec_vp9_init(struct aml_vcodec_ctx *ctx, unsigned long *h_vdec)
{
	struct vdec_vp9_inst *inst = NULL;
	int ret = -1;

	inst = aml_media_mem_alloc(sizeof(*inst), GFP_KERNEL);
	if (!inst)
		return -ENOMEM;

	inst->vdec.frm_name	= "VP9";
	inst->vdec.video_type	= VFORMAT_VP9;
	inst->vdec.filp		= ctx->dev->filp;
	inst->vdec.ctx		= ctx;
	inst->ctx		= ctx;

	vdec_parser_parms(inst);

	/* set play mode.*/
	if (ctx->is_drm_mode)
		inst->vdec.port.flag |= PORT_FLAG_DRM;
	if (ctx->output_dma_mode)
		inst->vdec.port.flag |= PORT_FLAG_DMABUF;

	/* to enable vp9 hw.*/
	inst->vdec.port.type	= PORT_TYPE_HEVC;

	/* probe info from the stream */
	inst->vsi = aml_media_mem_alloc(sizeof(struct vdec_vp9_vsi), GFP_KERNEL);
	if (!inst->vsi) {
		ret = -ENOMEM;
		goto err;
	}

	/* alloc the header buffer to be used cache sps or spp etc.*/
	inst->vsi->header_buf = vzalloc(HEADER_BUFFER_SIZE);
	if (!inst->vsi->header_buf) {
		ret = -ENOMEM;
		goto err;
	}

	init_completion(&inst->comp);

	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_PROT,
		"vp9 Instance >> %lx\n", (ulong) inst);

	ctx->ada_ctx	= &inst->vdec;
	*h_vdec		= (unsigned long)inst;

	/* init decoder. */
	ret = video_decoder_init(&inst->vdec);
	if (ret) {
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"vdec_vp9 init err=%d\n", ret);
		goto err;
	}

	return 0;
err:
	if (inst && inst->vsi && inst->vsi->header_buf)
		vfree(inst->vsi->header_buf);
	if (inst && inst->vsi)
		aml_media_mem_free(inst->vsi);
	if (inst)
		aml_media_mem_free(inst);
	*h_vdec = 0;

	return ret;
}

#if 0
static int refer_buffer_num(int level_idc, int poc_cnt,
	int mb_width, int mb_height)
{
	return 20;
}
#endif

static int parse_stream_ucode(struct vdec_vp9_inst *inst, u8 *buf,
		u32 size, u64 timestamp, ulong meta_ptr)
{
	int ret = 0;

	ret = vdec_write_nalu(inst, buf, size, timestamp, meta_ptr,
				vdec_vframe_input_free);
	if (ret < 0) {
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"write frame data failed. err: %d\n", ret);
		return ret;
	}

	/* wait ucode parse ending. */
	wait_for_completion_timeout(&inst->comp,
		msecs_to_jiffies(1000));

	return inst->vsi->pic.dpb_frames ? 0 : -1;
}

static int parse_stream_ucode_dma(struct vdec_vp9_inst *inst,
	ulong buf, u32 size, u64 timestamp, u32 handle, ulong meta_ptr)
{
	int ret = 0;
	struct aml_vdec_adapt *vdec = &inst->vdec;

	ret = parser_head_metadata_with_dma(vdec, buf, size, timestamp, handle,
		vdec_vframe_input_free, inst->ctx, meta_ptr, false);
	if (ret < 0) {
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"write frame data failed. err: %d\n", ret);
		return ret;
	}

	/* wait ucode parse ending. */
	wait_for_completion_timeout(&inst->comp,
		msecs_to_jiffies(1000));

	return inst->vsi->pic.dpb_frames ? 0 : -1;
}

static int parse_stream_cpu(struct vdec_vp9_inst *inst, u8 *buf, u32 size)
{
	int ret = 0;
	struct vp9_param_sets *ps = NULL;

	ps = aml_media_mem_alloc(sizeof(struct vp9_param_sets), GFP_KERNEL);
	if (ps == NULL)
		return -ENOMEM;

	ret = vp9_decode_extradata_ps(buf, size, ps);
	if (ret) {
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"parse extra data failed. err: %d\n", ret);
		goto out;
	}

	if (ps->head_parsed)
		//fill_vdec_params(inst, &ps->ctx);

	ret = ps->head_parsed ? 0 : -1;
out:
	kvfree(ps);

	return ret;
}

static int vdec_vp9_probe(unsigned long h_vdec,
	struct aml_vcodec_mem *bs)
{
	struct vdec_vp9_inst *inst =
		(struct vdec_vp9_inst *)h_vdec;
	u8 *buf = (u8 *)bs->vaddr;
	u32 size = bs->size;
	int ret = 0;

	if (inst->ctx->output_dma_mode) {
		if (bs->model == VB2_MEMORY_MMAP) {
			struct aml_video_stream *s =
				(struct aml_video_stream *) buf;

			if ((s->magic != AML_VIDEO_MAGIC) &&
				(s->type != V4L_STREAM_TYPE_MATEDATA))
				return -1;

			if (inst->ctx->param_sets_from_ucode) {
				ret = parse_stream_ucode(inst, s->data,
					s->len, bs->timestamp, 0);
			} else {
				ret = parse_stream_cpu(inst, s->data, s->len);
			}
		} else if (bs->model == VB2_MEMORY_DMABUF ||
			bs->model == VB2_MEMORY_USERPTR) {
			if (inst->ctx->is_scatter_input_mode) {
				ret = parse_stream_ucode_dma(inst, (ulong)buf, size,
						bs->timestamp, BUFF_IDX(bs, bs->index), bs->meta_ptr);
			}else {
				ret = parse_stream_ucode_dma(inst, bs->addr, size,
						bs->timestamp, BUFF_IDX(bs, bs->index), bs->meta_ptr);
			}
		}
	}else if (inst->ctx->is_scatter_input_mode) {
		ret = parse_stream_ucode_dma(inst, (ulong)buf, size,
				bs->timestamp, BUFF_IDX(bs, bs->index), bs->meta_ptr);
	} else {
		if (inst->ctx->param_sets_from_ucode) {
			ret = parse_stream_ucode(inst, buf, size, bs->timestamp, bs->meta_ptr);
		} else {
			ret = parse_stream_cpu(inst, buf, size);
		}
	}

	inst->vsi->cur_pic = inst->vsi->pic;

	return ret;
}

static void vdec_vp9_deinit(unsigned long h_vdec)
{
	struct vdec_vp9_inst *inst = (struct vdec_vp9_inst *)h_vdec;
	struct aml_vcodec_ctx *ctx = inst->ctx;

	video_decoder_release(&inst->vdec);

	if (inst->vsi && inst->vsi->header_buf)
		vfree(inst->vsi->header_buf);

	if (inst->vsi)
		aml_media_mem_free(inst->vsi);

	aml_media_mem_free(inst);

	ctx->drv_handle = 0;

	need_trigger = false;
	dump_cnt = 0;
}

static void add_prefix_data(struct vp9_superframe_split *s,
	u8 **out, u32 *out_size)
{
	int i;
	u8 *p = NULL;
	u32 length;

	length = s->size + s->nb_frames * PREFIX_SIZE;
	if (!length)
		return;
	p = vzalloc(length);
	if (!p) {
		v4l_dbg(0, V4L_DEBUG_CODEC_ERROR,
			"alloc size %d failed.\n" ,length);
		return;
	}

	memcpy(p, s->data, s->size);
	p += s->size;

	for (i = s->nb_frames; i > 0; i--) {
		u32 frame_size = s->sizes[i - 1];
		u8 *prefix = NULL;

		p -= frame_size;
		memmove(p + PREFIX_SIZE * i, p, frame_size);
		prefix = p + PREFIX_SIZE * (i - 1);

		/*add amlogic frame headers.*/
		frame_size += 16;
		prefix[0]  = (frame_size >> 24) & 0xff;
		prefix[1]  = (frame_size >> 16) & 0xff;
		prefix[2]  = (frame_size >> 8 ) & 0xff;
		prefix[3]  = (frame_size >> 0 ) & 0xff;
		prefix[4]  = ((frame_size >> 24) & 0xff) ^ 0xff;
		prefix[5]  = ((frame_size >> 16) & 0xff) ^ 0xff;
		prefix[6]  = ((frame_size >> 8 ) & 0xff) ^ 0xff;
		prefix[7]  = ((frame_size >> 0 ) & 0xff) ^ 0xff;
		prefix[8]  = 0;
		prefix[9]  = 0;
		prefix[10] = 0;
		prefix[11] = 1;
		prefix[12] = 'A';
		prefix[13] = 'M';
		prefix[14] = 'L';
		prefix[15] = 'V';
		frame_size -= 16;
	}

	*out = p;
	*out_size = length;
}

#ifndef CONFIG_AMLOGIC_MEDIA_V4L_SOFTWARE_PARSER
static int vp9_superframe_split_filter(struct vp9_superframe_split *s,
	int *superframe_len)
{
	int i, j, ret, marker;
	bool is_superframe = false;
	int *prefix = (int *)s->data;

	if (!s->data)
		return -1;

#define AML_PREFIX ('V' << 24 | 'L' << 16 | 'M' << 8 | 'A')
	if (prefix[3] == AML_PREFIX) {
		s->prefix_size = 16;
		/*pr_info("the frame data has beed added header\n");*/
	}

	marker = s->data[s->data_size - 1];
	if ((marker & 0xe0) == 0xc0) {
		int length_size = 1 + ((marker >> 3) & 0x3);
		int   nb_frames = 1 + (marker & 0x7);
		int    idx_size = 2 + nb_frames * length_size;

		*superframe_len = idx_size;
		if (s->data_size >= idx_size &&
			s->data[s->data_size - idx_size] == marker) {
			s64 total_size = 0;
			int idx = s->data_size + 1 - idx_size;

			for (i = 0; i < nb_frames; i++) {
				int frame_size = 0;
				for (j = 0; j < length_size; j++)
					frame_size |= s->data[idx++] << (j * 8);

				total_size += frame_size;
				if (frame_size < 0 ||
					total_size > s->data_size - idx_size) {
					v4l_dbg(0, V4L_DEBUG_CODEC_ERROR, "Invalid frame size in a sframe: %d\n",
						frame_size);
					ret = -EINVAL;
					goto fail;
				}
				s->sizes[i] = frame_size;
			}

			s->nb_frames	     = nb_frames;
			s->size 	     = total_size;
			s->next_frame	     = 0;
			s->next_frame_offset = 0;
			is_superframe	     = true;
		}
	}else {
		s->nb_frames = 1;
		s->sizes[0]  = s->data_size;
		s->size      = s->data_size;
	}

	/*pr_info("sframe: %d, frames: %d, IN: %x, OUT: %x\n",
		is_superframe, s->nb_frames,
		s->data_size, s->size);*/

	/* parse uncompressed header. */
	if (is_superframe) {
		/* bitstream profile. */
		/* frame type. (intra or inter) */
		/* colorspace descriptor */
		/* ... */

		v4l_dbg(0, V4L_DEBUG_CODEC_PARSER, "the frame is a superframe.\n");
	}

	/*pr_err("in: %x, %d, out: %x, sizes %d,%d,%d,%d,%d,%d,%d,%d\n",
		s->data_size,
		s->nb_frames,
		s->size,
		s->sizes[0],
		s->sizes[1],
		s->sizes[2],
		s->sizes[3],
		s->sizes[4],
		s->sizes[5],
		s->sizes[6],
		s->sizes[7]);*/

	return 0;
fail:
	return ret;
}
static int vp9_superframe_split_filter_sg(struct vp9_superframe_split *s, int *superframe_len)
{
	struct sg_table* sgt = (struct sg_table*)s->data;
	char* buf = vmalloc(s->data_size);
	int ret = 0;
	if (sg_copy_to_buffer(sgt->sgl, sgt->nents, buf, s->data_size) <= 0 ) {
		pr_err("%s, copy err\n", __func__);
		vfree(buf);
		return -1;
	}
	s->data = buf;
	ret = vp9_superframe_split_filter(s, superframe_len);
	vfree(buf);
	return ret;
}
#endif

static void trigger_decoder(struct aml_vdec_adapt *vdec, chunk_free free)
{
	int i, ret;
	u32 frame_size = 0;
	u8 *p = vp9_trigger_header;

	for (i = 0; i < ARRAY_SIZE(vp9_trigger_framesize); i++) {
		frame_size = vp9_trigger_framesize[i];
		ret = vdec_vframe_write(vdec, p,
			frame_size, 0, 0, free, NULL);
		v4l_dbg(vdec->ctx, V4L_DEBUG_CODEC_ERROR,
			"write trigger frame %d\n", ret);
		p += frame_size;
	}
}

static int parser_head_metadata_with_dma(struct aml_vdec_adapt *ada_ctx,
	ulong addr, u32 count, u64 timestamp, u32 handle,
	chunk_free free, void* priv, ulong meta_ptr, bool scatter_input)
{
	int ret = -1;
	struct aml_vcodec_ctx *ctx = ada_ctx->ctx;
	bool is_no_head_mode = ctx->config.parm.dec.cfg.low_latency_mode & 8;
	struct vp9_superframe_split s = {0};
	void *stbuf_vaddr = NULL;
	int superframe_len = 0;
	int header_len = 0;
	u8 *metadata = NULL;
	u32 meta_size = VDEC_META_DATA_SIZE;
	int i = 0;

	if (is_no_head_mode) {
		if (ctx->is_drm_mode) {
			metadata = aml_media_mem_alloc(VDEC_META_DATA_SIZE, GFP_KERNEL);
			if (!metadata) {
				v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR,
					"alloc size %d failed.\n", VDEC_META_DATA_SIZE);
				return -1;
			}
			ret = dmabuf_manage_vp9_probe_metadata(addr, count, metadata, &meta_size);
			if (ret) {
				v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR,
					"dmabuf_manage_vp9_probe_metadata failed.\n");
			}

			if (metadata) {
				int i = 0;
				u32 buf_size = metadata[0] << 24 |
					metadata[1] << 16 |
					metadata[2] << 8 |
					metadata[3];
				u32 superframes_count = 0;
				u32 superframes_size = 0;
				if (buf_size >= 8 &&
					buf_size <= VDEC_META_DATA_SIZE) { //Meta data min size 8
					superframes_count = metadata[4] << 24 |
						metadata[5] << 16 |
						metadata[6] << 8 |
						metadata[7];
					if (buf_size == superframes_count * 4 + 8) {
						for (i = 0; i < superframes_count; i ++) {
							//Reverse storage, Superframes_size[0] represents the last frame size
							superframes_size += metadata[buf_size - 1 - i * 4] |
								metadata[buf_size - 2 - i * 4] << 8 |
								metadata[buf_size - 3 - i * 4] << 16 |
								metadata[buf_size - 4 - i * 4] << 24;
						}
					}

					if (count > superframes_size) {
						v4l_dbg(ctx, V4L_DEBUG_CODEC_INPUT,
							"size:%d superframe_len:%d nb_frames:%d\n", superframes_size, count - superframes_size, count);
						count = superframes_size;
					} else {
						v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR, "super frame data buf_size:%d\n", buf_size);
						for (i = 0; i < buf_size / 4; i ++) {
							v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR,
								"0x%x 0x%x 0x%x 0x%x\n",
								metadata[i * 4], metadata[i * 4 + 1], metadata[i * 4 + 2], metadata[i * 4 + 3]);
						}
					}
				}
			}

			ret = vdec_vframe_write_with_dma(ada_ctx, addr, count, timestamp,
				handle, free, priv, metadata, meta_ptr);

			if (ctx->signal_type_update) {
				aml_vdec_dispatch_event(ctx, V4L2_EVENT_REPORT_SIGNAL_TYPE);
				ctx->signal_type_update = 0;
			}
			kvfree(metadata);
		} else {
			if (scatter_input) {
				s.data = (void*)addr;
				s.data_size = count;
				ret = vp9_superframe_split_filter_sg(&s, &superframe_len);
				if (ret) {
					v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR, "parse frames failed.\n");
					return ret;
				}
			} else {
				stbuf_vaddr = codec_mm_vmap(addr, count);
				if (stbuf_vaddr) {
					s.data = stbuf_vaddr;
					s.data_size = count;
					ret = vp9_superframe_split_filter(&s, &superframe_len);
					codec_mm_unmap_phyaddr(stbuf_vaddr);
					if (ret) {
						v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR, "parse frames failed.\n");
						return ret;
					}
				} else {
					v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR, "es buffer (%lx, %u) vmap fail\n", addr, count);
					return ret;
				}
			}

			if (s.nb_frames > 1) {
				metadata = aml_media_mem_alloc(VDEC_META_DATA_SIZE, GFP_KERNEL);
				if (!metadata) {
					v4l_dbg(ctx, V4L_DEBUG_CODEC_ERROR,
						"alloc size %d failed.\n", VDEC_META_DATA_SIZE);
					return -1;
				}
				header_len = 8 + s.nb_frames * 4;
				metadata[0] = (header_len >> 24) & 0xFF;
				metadata[1] = (header_len >> 16) & 0xFF;
				metadata[2] = (header_len >> 8) & 0xFF;
				metadata[3] = header_len & 0xFF;
				metadata[4] = (s.nb_frames >> 24) & 0xFF;
				metadata[5] = (s.nb_frames >> 16) & 0xFF;
				metadata[6] = (s.nb_frames >> 8) & 0xFF;
				metadata[7] = s.nb_frames & 0xFF;

				for (i = 0; i < s.nb_frames; i++) {
					metadata[8 + i * 4] = (s.sizes[i] >> 24) & 0xFF;
					metadata[9 + i * 4] = (s.sizes[i] >> 16) & 0xFF;
					metadata[10 + i * 4] = (s.sizes[i] >> 8) & 0xFF;
					metadata[11 + i * 4] = s.sizes[i] & 0xFF;
				}
			}
			v4l_dbg(ctx, V4L_DEBUG_CODEC_INPUT,
				"size:%d superframe_len:%d nb_frames:%d, scatter_input:%d\n", s.nb_frames, superframe_len, count, scatter_input);
			ret = vdec_vframe_write_with_dma(ada_ctx, addr, count - superframe_len, timestamp,
				handle, free, priv, metadata, meta_ptr);
			if (ctx->signal_type_update) {
				aml_vdec_dispatch_event(ctx, V4L2_EVENT_REPORT_SIGNAL_TYPE);
				ctx->signal_type_update = 0;
			}
			kvfree(metadata);
		}
	} else {
		ret = vdec_vframe_write_with_dma(ada_ctx, addr, count, timestamp,
			handle, free, priv, metadata, meta_ptr);
		if (ctx->signal_type_update) {
			aml_vdec_dispatch_event(ctx, V4L2_EVENT_REPORT_SIGNAL_TYPE);
			ctx->signal_type_update = 0;
		}
	}

	return ret;
}

static int vdec_write_nalu(struct vdec_vp9_inst *inst,
	u8 *buf, u32 size, u64 ts, ulong meta_ptr, chunk_free free)
{
	int ret = 0;
	struct aml_vdec_adapt *vdec = &inst->vdec;
	struct vp9_superframe_split s;
	u8 *data = NULL;
	u32 length = 0;
	int header_len = 0;
	int superframe_len = 0;
	bool need_prefix = vp9_need_prefix;
	bool is_no_head_mode = inst->ctx->config.parm.dec.cfg.low_latency_mode & 8;
	u8 *head_metadata = NULL;
	int i;

	memset(&s, 0, sizeof(s));

	/*trigger.*/
	if (0 && !need_trigger) {
		trigger_decoder(vdec, free);
		need_trigger = true;
	}

	if (need_prefix || is_no_head_mode) {
		/*parse superframe.*/
		s.data = buf;
		s.data_size = size;
		ret = vp9_superframe_split_filter(&s, &superframe_len);
		if (ret) {
			v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
				"parse frames failed.\n");
			return ret;
		}
		if (is_no_head_mode) {
			if (s.nb_frames > 1) {
				head_metadata = aml_media_mem_alloc(VDEC_META_DATA_SIZE, GFP_KERNEL);
				if (!head_metadata) {
					v4l_dbg(vdec->ctx, V4L_DEBUG_CODEC_ERROR,
						"alloc size %d failed.\n", VDEC_META_DATA_SIZE);
					return -1;
				}
				header_len = 8 + s.nb_frames * 4;
				head_metadata[0] = (header_len >> 24) & 0xFF;
				head_metadata[1] = (header_len >> 16) & 0xFF;
				head_metadata[2] = (header_len >> 8) & 0xFF;
				head_metadata[3] = header_len & 0xFF;
				head_metadata[4] = (s.nb_frames >> 24) & 0xFF;
				head_metadata[5] = (s.nb_frames >> 16) & 0xFF;
				head_metadata[6] = (s.nb_frames >> 8) & 0xFF;
				head_metadata[7] = s.nb_frames & 0xFF;

				for (i = 0; i < s.nb_frames; i++) {
					head_metadata[8 + i * 4] = (s.sizes[i] >> 24) & 0xFF;
					head_metadata[9 + i * 4] = (s.sizes[i] >> 16) & 0xFF;
					head_metadata[10 + i * 4] = (s.sizes[i] >> 8) & 0xFF;
					head_metadata[11 + i * 4] = s.sizes[i] & 0xFF;
				}
			}
			v4l_dbg(vdec->ctx, V4L_DEBUG_CODEC_INPUT,
				"size:%d superframe_len:%d nb_frames:%d\n", size, superframe_len, s.nb_frames);
			ret = vdec_vframe_write(vdec, buf, size - superframe_len, ts, 0, free, head_metadata);
			kvfree(head_metadata);
		} else {
			/*add headers.*/
			add_prefix_data(&s, &data, &length);
			ret = vdec_vframe_write(vdec, data, length, ts, 0, free, NULL);
			vfree(data);
		}
	} else {
		ret = vdec_vframe_write(vdec, buf, size, ts, meta_ptr, free, NULL);
	}

	return ret;
}

static bool monitor_res_change(struct vdec_vp9_inst *inst, u8 *buf, u32 size)
{
	int ret = -1;
	u8 *p = buf;
	int len = size;
	u32 synccode = vp9_need_prefix ?
		((p[1] << 16) | (p[2] << 8) | p[3]) :
		((p[17] << 16) | (p[18] << 8) | p[19]);

	if (synccode == SYNC_CODE) {
		ret = parse_stream_cpu(inst, p, len);
		if (!ret && (inst->vsi->cur_pic.coded_width !=
			inst->vsi->pic.coded_width ||
			inst->vsi->cur_pic.coded_height !=
			inst->vsi->pic.coded_height)) {
			inst->vsi->cur_pic = inst->vsi->pic;
			return true;
		}
	}

	return false;
}

static int vdec_vp9_decode(unsigned long h_vdec,
			   struct aml_vcodec_mem *bs, bool *res_chg)
{
	struct vdec_vp9_inst *inst = (struct vdec_vp9_inst *)h_vdec;
	struct aml_vdec_adapt *vdec = &inst->vdec;
	u8 *buf = (u8 *) bs->vaddr;
	u32 size = bs->size;
	int ret = -1;

	if (bs == NULL)
		return -1;

	if (vdec_input_full(vdec)) {
		return -EAGAIN;
	}

	if (inst->ctx->output_dma_mode) {
		if (bs->model == VB2_MEMORY_MMAP) {
			struct aml_video_stream *s =
				(struct aml_video_stream *) buf;

			if (s->magic != AML_VIDEO_MAGIC)
				return -1;

			if (!inst->ctx->param_sets_from_ucode &&
				(s->type == V4L_STREAM_TYPE_MATEDATA)) {
				if ((*res_chg = monitor_res_change(inst,
					s->data, s->len)))
				return 0;
			}

			ret = vdec_vframe_write(vdec,
				s->data,
				s->len,
				bs->timestamp,
				0,
				vdec_vframe_input_free, NULL);
		} else if (bs->model == VB2_MEMORY_DMABUF ||
			bs->model == VB2_MEMORY_USERPTR) {
			if (inst->ctx->is_scatter_input_mode) {
				ret = parser_head_metadata_with_dma(vdec,
				(ulong)buf, size, bs->timestamp,
				BUFF_IDX(bs, bs->index),
				vdec_vframe_input_free, inst->ctx, bs->meta_ptr, true);
			} else {
				ret = parser_head_metadata_with_dma(vdec,
				bs->addr, size, bs->timestamp,
				BUFF_IDX(bs, bs->index),
				vdec_vframe_input_free, inst->ctx, bs->meta_ptr, false);
			}
		}
	} else if (inst->ctx->is_scatter_input_mode) {
		ret = parser_head_metadata_with_dma(vdec, (ulong)buf, size, bs->timestamp,
				BUFF_IDX(bs, bs->index), vdec_vframe_input_free, inst->ctx, bs->meta_ptr, true);
	} else {
		/*checked whether the resolution changes.*/
		if ((!inst->ctx->param_sets_from_ucode) &&
			(*res_chg = monitor_res_change(inst, buf, size)))
			return 0;
		ret = vdec_write_nalu(inst, buf, size, bs->timestamp,
				bs->meta_ptr, vdec_vframe_input_free);
	}

	return ret;
}

 static void get_param_config_info(struct vdec_vp9_inst *inst,
	struct aml_dec_params *parms)
 {
	 if (inst->parms.parms_status & V4L2_CONFIG_PARM_DECODE_CFGINFO)
		 parms->cfg = inst->parms.cfg;
	 if (inst->parms.parms_status & V4L2_CONFIG_PARM_DECODE_PSINFO)
		 parms->ps = inst->parms.ps;
	 if (inst->parms.parms_status & V4L2_CONFIG_PARM_DECODE_HDRINFO)
		 parms->hdr = inst->parms.hdr;
	 if (inst->parms.parms_status & V4L2_CONFIG_PARM_DECODE_CNTINFO)
		 parms->cnt = inst->parms.cnt;

	 parms->parms_status |= inst->parms.parms_status;

	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_EXINFO,
		"parms status: %u\n", parms->parms_status);
 }

static void get_param_comp_buf_info(struct vdec_vp9_inst *inst,
		struct vdec_comp_buf_info *params)
{
	memcpy(params, &inst->comp_info, sizeof(*params));
}

static int vdec_vp9_get_param(unsigned long h_vdec,
			       enum vdec_get_param_type type, void *out)
{
	int ret = 0;
	struct vdec_vp9_inst *inst = (struct vdec_vp9_inst *)h_vdec;
	struct aml_vdec_adapt *vdec = &inst->vdec;

	if (!inst) {
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"the vp9 inst of dec is invalid.\n");
		return -1;
	}

	switch (type) {
	case GET_PARAM_PIC_INFO:
		get_pic_info(inst, out);
		break;

	case GET_PARAM_DPB_SIZE:
		get_dpb_size(inst, out);
		break;

	case GET_PARAM_CROP_INFO:
		get_crop_info(inst, out);
		break;

	case GET_PARAM_CONFIG_INFO:
		get_param_config_info(inst, out);
		break;

	case GET_PARAM_DW_MODE:
	case GET_PARAM_TW_MODE:
	{
		u32 *mode = out;
		u32 m = (type == GET_PARAM_DW_MODE) ?
			inst->parms.cfg.double_write_mode :
			inst->parms.cfg.triple_write_mode;
		int w = inst->vsi->pic.coded_width;
		int h = inst->vsi->pic.coded_height;

		*mode = vdec_get_dec_mode(w, h, m);
		break;
	}

	case GET_PARAM_COMP_BUF_INFO:
		get_param_comp_buf_info(inst, out);
		break;

	case GET_PARAM_DECODER_STATUS:
	{
		int *mode = out;
		*mode = vdec_get_decoder_buffer_status(vdec);
		break;
	}

	default:
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"invalid get parameter type=%d\n", type);
		ret = -EINVAL;
	}

	return ret;
}

static void set_param_write_sync(struct vdec_vp9_inst *inst)
{
	complete(&inst->comp);
}

static void set_param_ps_info(struct vdec_vp9_inst *inst,
	struct aml_vdec_ps_infos *ps)
{
	struct vdec_pic_info *pic = &inst->vsi->pic;
	struct vdec_vp9_dec_info *dec = &inst->vsi->dec;
	struct v4l2_rect *rect = &inst->vsi->crop;
	int dw = inst->parms.cfg.double_write_mode;
	int tw = inst->parms.cfg.triple_write_mode;

	/* fill visible area size that be used for EGL. */
	pic->visible_width	= ps->visible_width;
	pic->visible_height	= ps->visible_height;

	/* calc visible ares. */
	rect->left		= 0;
	rect->top		= 0;
	rect->width		= pic->visible_width;
	rect->height		= pic->visible_height;

	/* config canvas size that be used for decoder. */
	pic->coded_width	= ps->coded_width;
	pic->coded_height	= ps->coded_height;

	pic->y_len_sz		= vdec_get_plane_size(pic->coded_width, pic->coded_height, dw, 64,
		is_hevc_align32(0) ? 32 : 64);
	pic->c_len_sz		= pic->y_len_sz >> 1;

	/* calc DPB size */
	pic->dpb_frames		= ps->dpb_frames;
	pic->dpb_margin		= ps->dpb_margin;
	pic->vpp_margin		= ps->dpb_margin;
	dec->dpb_sz		= ps->dpb_size;
	pic->field		= ps->field;
	pic->bitdepth		= ps->bitdepth;

	if (tw) {
		pic->y_len_sz_tw	= vdec_get_plane_size(pic->coded_width, pic->coded_height, tw, 64, 64);
		pic->c_len_sz_tw	= pic->y_len_sz_tw >> 1;
	}

	inst->parms.ps 	= *ps;
	inst->parms.parms_status |=
		V4L2_CONFIG_PARM_DECODE_PSINFO;

	/*wake up*/
	complete(&inst->comp);

	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_PRINFO,
		"Parse from ucode, visible(%d x %d), coded(%d x %d), bitdepth(%d), DW/TW(%x, %x)\n",
		pic->visible_width, pic->visible_height,
		pic->coded_width, pic->coded_height, ps->bitdepth, dw, tw);
}

static void set_param_comp_buf_info(struct vdec_vp9_inst *inst,
		struct vdec_comp_buf_info *info)
{
	memcpy(&inst->comp_info, info, sizeof(*info));
}

static void set_param_hdr_info(struct vdec_vp9_inst *inst,
	struct aml_vdec_hdr_infos *hdr)
{
	if ((inst->parms.parms_status &
		V4L2_CONFIG_PARM_DECODE_HDRINFO)) {
		inst->parms.hdr = *hdr;
		inst->parms.parms_status |=
			V4L2_CONFIG_PARM_DECODE_HDRINFO;
		aml_vdec_dispatch_event(inst->ctx,
			V4L2_EVENT_SRC_CH_HDRINFO);
		inst->ctx->dec_intf.decinfo_event_report(inst->ctx, AML_DECINFO_EVENT_HDR10, hdr);
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_PROT,
			"VP9 set HDR infos\n");
	}
}

static void set_param_post_event(struct vdec_vp9_inst *inst, u32 *event, struct set_param_info *param)
{
	aml_vdec_dispatch_event(inst->ctx, *event);
	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_PROT,
		"VP9 post event: %d, fun: %s, %d\n",
		param->event, param->function, param->line);
}

static void set_pic_info(struct vdec_vp9_inst *inst,
	struct vdec_pic_info *pic)
{
	inst->vsi->pic = *pic;
}

static void set_cfg_info(struct vdec_vp9_inst *inst,
	struct aml_vdec_cfg_infos *new_cfg)
{
	struct vdec_pic_info *pic = &inst->vsi->pic;
	struct aml_vdec_cfg_infos *old_cfg = &inst->parms.cfg;
	u32 dw_new = new_cfg->double_write_mode;
	u32 tw_new = new_cfg->triple_write_mode;

	if (!memcmp(old_cfg, new_cfg, sizeof(*old_cfg)))
		return;

	v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_BUFMGR,
		"%s, DW:(%x -> %x), TW:(%x -> %x)\n",
		__func__,
		old_cfg->double_write_mode,
		new_cfg->double_write_mode,
		old_cfg->triple_write_mode,
		new_cfg->triple_write_mode);

	if (old_cfg->double_write_mode != dw_new) {
		pic->y_len_sz		= vdec_get_plane_size(pic->coded_width, pic->coded_height, dw_new, 64,
			is_hevc_align32(0) ? 32 : 64);
		pic->c_len_sz		= pic->y_len_sz >> 1;
	}

	if (old_cfg->triple_write_mode != tw_new) {
		pic->y_len_sz_tw	= vdec_get_plane_size(pic->coded_width, pic->coded_height, tw_new, 64, 64);
		pic->c_len_sz_tw	= pic->y_len_sz_tw >> 1;
	}

	*old_cfg = *new_cfg;
}

static int vdec_vp9_set_param(unsigned long h_vdec,
	enum vdec_set_param_type type, void *in, struct set_param_info *param)
{
	int ret = 0;
	struct vdec_vp9_inst *inst = (struct vdec_vp9_inst *)h_vdec;

	if (!inst) {
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"the vp9 inst of dec is invalid.\n");
		return -1;
	}

	switch (type) {
	case SET_PARAM_WRITE_FRAME_SYNC:
		set_param_write_sync(inst);
		break;

	case SET_PARAM_PS_INFO:
		set_param_ps_info(inst, in);
		break;

	case SET_PARAM_COMP_BUF_INFO:
		set_param_comp_buf_info(inst, in);
		break;

	case SET_PARAM_HDR_INFO:
		set_param_hdr_info(inst, in);
		break;

	case SET_PARAM_POST_EVENT:
		set_param_post_event(inst, in, param);
		break;

	case SET_PARAM_PIC_INFO:
		set_pic_info(inst, in);
		break;

	case SET_PARAM_CFG_INFO:
		set_cfg_info(inst, in);
		break;

	default:
		v4l_dbg(inst->ctx, V4L_DEBUG_CODEC_ERROR,
			"invalid set parameter type=%d\n", type);
		ret = -EINVAL;
	}

	return ret;
}

static struct vdec_common_if vdec_vp9_if = {
	.init		= vdec_vp9_init,
	.probe		= vdec_vp9_probe,
	.decode		= vdec_vp9_decode,
	.get_param	= vdec_vp9_get_param,
	.set_param	= vdec_vp9_set_param,
	.deinit		= vdec_vp9_deinit,
};

struct vdec_common_if *get_vp9_dec_comm_if(void);

struct vdec_common_if *get_vp9_dec_comm_if(void)
{
	return &vdec_vp9_if;
}

