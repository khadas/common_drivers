// SPDX-License-Identifier: (GPL-2.0-only OR MIT)
/*
 * Copyright (C) 2025 Amlogic, Inc. All rights reserved
 */

#include "c4-isp-common.h"
#include "hw/c4-isp-hw.h"
#include "hw/c4-isp-regs.h"

#define C4_ISP_RSZ_DEF_PAD_FMT		MEDIA_BUS_FMT_YUV10_1X30

static void c4_isp_rsz_cfg_crop(struct c4_isp_resizer *rsz,
				struct v4l2_mbus_framefmt *fmt,
				struct v4l2_rect *crop)
{
	enum c4_isp_resizer_ids id = rsz->id;
	struct c4_isp_pps_params *hsc = rsz->hsc;
	struct c4_isp_pps_params *vsc = rsz->vsc;

	if (fmt->width == crop->width) {
		hsc->crop_en[id] = false;
		hsc->crop_bgn[id] = 0;
		hsc->crop_end[id] = fmt->width - 1;
	} else {
		hsc->crop_en[id] = true;
		hsc->crop_bgn[id] = crop->left;
		hsc->crop_end[id] = crop->left + crop->width - 1;
	}

	if (fmt->height == crop->height) {
		vsc->crop_en[id] = false;
		vsc->crop_bgn[id] = 0;
		vsc->crop_end[id] = fmt->height - 1;
	} else {
		vsc->crop_en[id] = true;
		vsc->crop_bgn[id] = crop->top;
		vsc->crop_end[id] = crop->top + crop->height - 1;
	}

	c4_isp_disp_cfg_crop(rsz, crop);
}

static void c4_isp_rsz_calc_ratio(struct c4_isp_pps_params *pps,
				  enum c4_isp_resizer_ids id)
{
	u64 src_size = pps->src_size[id];
	u64 dst_size = pps->dst_size[id];

	pps->postsc_en[id] = src_size != dst_size ? 1 : 0;

	pps->postsc_integer_part[id] = div64_u64(src_size, dst_size);
	pps->postsc_fraction_part[id] = div64_u64(src_size << 24, dst_size)
					- (pps->postsc_integer_part[id] << 24);
	pps->postsc_phase_step[id] = pps->postsc_integer_part[id] << 24 |
				     pps->postsc_fraction_part[id];
}

static void c4_isp_rsz_cfg_shrk(struct c4_isp_resizer *rsz,
				struct v4l2_rect *src)
{
	enum c4_isp_resizer_ids id = rsz->id;
	u32 src_width = src->width;
	u32 src_height = src->height;
	u32 dst_width = rsz->dst_hsize;
	u32 dst_height = rsz->dst_vsize;
	u32 ram_depth = 0;
	int h_ratio_val;
	int h_shift = 0;
	int v_ratio_val;

	h_ratio_val = div64_u64(src_width, dst_width);

	if (h_ratio_val >= 16)
		h_shift = 4;
	else if (h_ratio_val >= 8)
		h_shift = 3;
	else if (h_ratio_val >= 4)
		h_shift = 2;
	else if (h_ratio_val >= 2)
		h_shift = 1;
	else
		h_shift = 0;

	v_ratio_val = div64_u64(src_height, dst_height);
	if (v_ratio_val > 16)
		v_ratio_val = 16;

	rsz->shrk_hratio = h_shift;
	rsz->shrk_vratio = v_ratio_val;
	rsz->shrk_en = (h_shift > 0) || (v_ratio_val > 1);

	if (id == C4_ISP_RSZ_0) {
		rsz->shrk_ram_ofst = 0;
	} else {
		for (int prev_id = id - 1; prev_id >= C4_ISP_RSZ_0; prev_id--) {
			struct c4_isp_resizer *prev_rsz = &rsz->isp->resizers[prev_id];
			if (prev_rsz->shrk_en && prev_rsz->shrk_vratio >= 2)
				ram_depth = DIV_ROUND_UP(prev_rsz->dst_hsize, 8);
			else
				ram_depth = 0;
			rsz->shrk_ram_ofst += ram_depth;
		}

	}

	if (rsz->shrk_ram_ofst > ISP_SHRK_RAM_TOTAL_MAX) {
		dev_err(rsz->isp->dev,
			"stream %d shrk_ram_ofst (%d) exceeds limit, disabling shrk\n",
			id, rsz->shrk_ram_ofst);
		rsz->shrk_en = false;
	}

	if (rsz->shrk_en)
		c4_isp_shrk_enable(rsz);
}

static void c4_isp_rsz_cfg_pps(struct c4_isp_resizer *rsz,
			       struct v4l2_rect *src)
{
	enum c4_isp_resizer_ids id = rsz->id;
	struct c4_isp_pps_params *hsc = rsz->hsc;
	struct c4_isp_pps_params *vsc = rsz->vsc;

	hsc->src_size[id] = src->width;
	hsc->dst_size[id] = rsz->shrk_hratio ?
			    rsz->dst_hsize << rsz->shrk_hratio : rsz->dst_hsize;
	hsc->shrk_ratio[id] = rsz->shrk_hratio;
	hsc->shrk_en[id] = rsz->shrk_en;
	hsc->postsc_tap_num[id] = 8;
	hsc->postsc_chrm_tap_num[id] = 4;

	c4_isp_rsz_calc_ratio(hsc, id);
	hsc->postsc_en[id] = hsc->postsc_en[id] ? DISP_SCALE_EN_HSC_EN :
						  DISP_SCALE_EN_HSC_DIS;

	vsc->src_size[id] = src->height;
	vsc->dst_size[id] = rsz->shrk_vratio > 1 ?
			    rsz->dst_vsize * rsz->shrk_vratio : rsz->dst_vsize;
	vsc->shrk_ratio[id] = rsz->shrk_vratio;
	vsc->shrk_en[id] = rsz->shrk_en;
	vsc->postsc_tap_num[id] = 4;
	vsc->postsc_chrm_tap_num[id] = vsc->postsc_tap_num[id];

	c4_isp_rsz_calc_ratio(vsc, id);
	vsc->postsc_en[id] = vsc->postsc_en[id] ? DISP_SCALE_EN_VSC_EN :
						  DISP_SCALE_EN_VSC_DIS;

	c4_isp_pps_enable(rsz);
}

static void c4_isp_rsz_start(struct c4_isp_resizer *rsz,
			     struct v4l2_subdev_state *state)
{
	struct v4l2_control control;
	struct v4l2_mbus_framefmt *sink_fmt;
	struct v4l2_rect *sink_crop;
	struct v4l2_rect *sink_cmps;

	sink_fmt = v4l2_subdev_state_get_format(state, C4_ISP_RSZ_PAD_SINK);
	sink_crop = v4l2_subdev_state_get_crop(state, C4_ISP_RSZ_PAD_SINK);
	sink_cmps = v4l2_subdev_state_get_compose(state, C4_ISP_RSZ_PAD_SINK);
	rsz->dst_hsize = sink_cmps->width;
	rsz->dst_vsize = sink_cmps->height;

	control.id = V4L2_CID_C4_ISP_OUTPUT_MODE;
	v4l2_g_ctrl(rsz->src_sd->ctrl_handler, &control);
	rsz->out_mode = control.value;

	if (rsz->isp->sc_pipe.start_count == 1) {
		memset(rsz->hsc, 0, sizeof(struct c4_isp_pps_params));
		memset(rsz->vsc, 0, sizeof(struct c4_isp_pps_params));
		c4_isp_disp_reset(rsz);
		c4_isp_disp_cfg_path_ispout(rsz, sink_fmt);
		c4_isp_pps_cfg_luma_coef(rsz);
		c4_isp_pps_cfg_chrm_coef(rsz);
	}

	c4_isp_rsz_cfg_crop(rsz, sink_fmt, sink_crop);
	c4_isp_rsz_cfg_shrk(rsz, sink_crop);
	c4_isp_rsz_cfg_pps(rsz, sink_crop);
	c4_isp_disp_cfg_out(rsz);
	c4_isp_disp_cfg_scan(rsz);
	c4_isp_disp_enable(rsz, false);

	rsz->streaming = true;
}

static void c4_isp_rsz_stop(struct c4_isp_resizer *rsz)
{
	c4_isp_disp_disable(rsz, false);
	c4_isp_pps_disable(rsz);

	rsz->streaming = false;
	rsz->shrk_en = false;
	rsz->shrk_ram_ofst = 0;
}

static int c4_isp_rsz_enable_streams(struct v4l2_subdev *sd,
				     struct v4l2_subdev_state *state,
				     u32 pad, u64 streams_mask)
{
	struct c4_isp_resizer *rsz = v4l2_get_subdevdata(sd);

	c4_isp_rsz_start(rsz, state);

	return v4l2_subdev_enable_streams(rsz->src_sd, rsz->src_pad, BIT(0));
}

static int c4_isp_rsz_disable_streams(struct v4l2_subdev *sd,
				      struct v4l2_subdev_state *state,
				      u32 pad, u64 streams_mask)
{
	struct c4_isp_resizer *rsz = v4l2_get_subdevdata(sd);

	c4_isp_rsz_stop(rsz);

	return v4l2_subdev_disable_streams(rsz->src_sd, rsz->src_pad, BIT(0));
}

static int c4_isp_rsz_enum_mbus_code(struct v4l2_subdev *sd,
				     struct v4l2_subdev_state *state,
				     struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;

	code->code = C4_ISP_RSZ_DEF_PAD_FMT;

	return 0;
}

static void c4_isp_rsz_set_sink_fmt(struct v4l2_subdev_state *state,
				    struct v4l2_subdev_format *format)
{
	struct v4l2_mbus_framefmt *sink_fmt;
	struct v4l2_mbus_framefmt *src_fmt;
	struct v4l2_rect *sink_crop;
	struct v4l2_rect *sink_cmps;

	sink_fmt = v4l2_subdev_state_get_format(state, format->pad);
	sink_crop = v4l2_subdev_state_get_crop(state, format->pad);
	sink_cmps = v4l2_subdev_state_get_compose(state, format->pad);
	src_fmt = v4l2_subdev_state_get_format(state, C4_ISP_RSZ_PAD_SOURCE);

	sink_fmt->code = C4_ISP_RSZ_DEF_PAD_FMT;
	sink_fmt->width = clamp_t(u32, format->format.width,
				  C4_ISP_MIN_WIDTH, C4_ISP_MAX_WIDTH);
	sink_fmt->height = clamp_t(u32, format->format.height,
				   C4_ISP_MIN_HEIGHT, C4_ISP_MAX_HEIGHT);
	sink_fmt->field = V4L2_FIELD_NONE;
	sink_fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	sink_fmt->colorspace = V4L2_COLORSPACE_SRGB;
	sink_fmt->xfer_func = V4L2_XFER_FUNC_SRGB;
	sink_fmt->quantization = V4L2_QUANTIZATION_LIM_RANGE;

	sink_crop->width = sink_fmt->width;
	sink_crop->height = sink_fmt->height;
	sink_crop->left = 0;
	sink_crop->top = 0;

	sink_cmps->width = sink_crop->width;
	sink_cmps->height = sink_crop->height;
	sink_cmps->left = 0;
	sink_cmps->top = 0;

	src_fmt->code = sink_fmt->code;
	src_fmt->width = sink_cmps->width;
	src_fmt->height = sink_cmps->height;

	format->format = *sink_fmt;
}

static void c4_isp_rsz_set_source_fmt(struct v4l2_subdev_state *state,
				      struct v4l2_subdev_format *format)
{
	struct v4l2_mbus_framefmt *src_fmt;
	struct v4l2_mbus_framefmt *sink_fmt;
	struct v4l2_rect *sink_cmps;

	src_fmt = v4l2_subdev_state_get_format(state, format->pad);
	sink_fmt = v4l2_subdev_state_get_format(state, C4_ISP_RSZ_PAD_SINK);
	sink_cmps = v4l2_subdev_state_get_compose(state, C4_ISP_RSZ_PAD_SINK);

	src_fmt->code = sink_fmt->code;
	src_fmt->width = sink_cmps->width;
	src_fmt->height = sink_cmps->height;
	src_fmt->field = V4L2_FIELD_NONE;
	src_fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;

	src_fmt->colorspace = V4L2_COLORSPACE_SRGB;
	src_fmt->xfer_func = V4L2_XFER_FUNC_SRGB;
	src_fmt->quantization = V4L2_QUANTIZATION_LIM_RANGE;

	format->format = *src_fmt;
}

static int c4_isp_rsz_set_fmt(struct v4l2_subdev *sd,
			      struct v4l2_subdev_state *state,
			      struct v4l2_subdev_format *format)
{
	if (format->pad == C4_ISP_RSZ_PAD_SINK)
		c4_isp_rsz_set_sink_fmt(state, format);
	else
		c4_isp_rsz_set_source_fmt(state, format);

	return 0;
}

static int c4_isp_rsz_get_selection(struct v4l2_subdev *sd,
				    struct v4l2_subdev_state *state,
				    struct v4l2_subdev_selection *sel)
{
	struct v4l2_mbus_framefmt *fmt;
	struct v4l2_rect *crop;
	struct v4l2_rect *cmps;

	if (sel->pad == C4_ISP_RSZ_PAD_SOURCE)
		return -EINVAL;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP_BOUNDS:
		fmt = v4l2_subdev_state_get_format(state, sel->pad);
		sel->r.width = fmt->width;
		sel->r.height = fmt->height;
		sel->r.left = 0;
		sel->r.top = 0;
		break;
	case V4L2_SEL_TGT_COMPOSE_BOUNDS:
		crop = v4l2_subdev_state_get_crop(state, sel->pad);
		sel->r.width = crop->width;
		sel->r.height = crop->height;
		sel->r.left = 0;
		sel->r.top = 0;
		break;
	case V4L2_SEL_TGT_CROP:
		crop = v4l2_subdev_state_get_crop(state, sel->pad);
		sel->r = *crop;
		break;
	case V4L2_SEL_TGT_COMPOSE:
		cmps = v4l2_subdev_state_get_compose(state, sel->pad);
		sel->r = *cmps;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int c4_isp_rsz_set_selection(struct v4l2_subdev *sd,
				    struct v4l2_subdev_state *state,
				    struct v4l2_subdev_selection *sel)
{
	struct v4l2_mbus_framefmt *fmt;
	struct v4l2_mbus_framefmt *src_fmt;
	struct v4l2_rect *crop;
	struct v4l2_rect *cmps;

	if (sel->pad == C4_ISP_RSZ_PAD_SOURCE)
		return -EINVAL;

	switch (sel->target) {
	case V4L2_SEL_TGT_CROP:
		fmt = v4l2_subdev_state_get_format(state, sel->pad);
		crop = v4l2_subdev_state_get_crop(state, sel->pad);
		cmps = v4l2_subdev_state_get_compose(state, sel->pad);
		src_fmt = v4l2_subdev_state_get_format(state,
						       C4_ISP_RSZ_PAD_SOURCE);

		sel->r.left = clamp_t(s32, sel->r.left, 0, fmt->width - 1);
		sel->r.top = clamp_t(s32, sel->r.top, 0, fmt->height - 1);
		sel->r.width = clamp(sel->r.width, C4_ISP_MIN_WIDTH,
				     fmt->width - sel->r.left);
		sel->r.height = clamp(sel->r.height, C4_ISP_MIN_HEIGHT,
				      fmt->height - sel->r.top);

		crop->width = ALIGN(sel->r.width, 2);
		crop->height = ALIGN(sel->r.height, 2);
		crop->left = sel->r.left;
		crop->top = sel->r.top;

		*cmps = *crop;

		src_fmt->code = fmt->code;
		src_fmt->width = cmps->width;
		src_fmt->height = cmps->height;

		sel->r = *crop;
		break;
	case V4L2_SEL_TGT_COMPOSE:
		crop = v4l2_subdev_state_get_crop(state, sel->pad);
		cmps = v4l2_subdev_state_get_compose(state, sel->pad);

		sel->r.left = 0;
		sel->r.top = 0;
		sel->r.width = clamp(sel->r.width, C4_ISP_MIN_WIDTH,
				     crop->width);
		sel->r.height = clamp(sel->r.height, C4_ISP_MIN_HEIGHT,
				      crop->height);

		cmps->width = ALIGN(sel->r.width, 2);
		cmps->height = ALIGN(sel->r.height, 2);
		cmps->left = sel->r.left;
		cmps->top = sel->r.top;

		sel->r = *cmps;

		fmt = v4l2_subdev_state_get_format(state,
						   C4_ISP_RSZ_PAD_SOURCE);
		fmt->width = cmps->width;
		fmt->height = cmps->height;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int c4_isp_rsz_init_state(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;
	struct v4l2_rect *crop;
	struct v4l2_rect *cmps;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_RSZ_PAD_SINK);
	fmt->width = C4_ISP_DEFAULT_WIDTH;
	fmt->height = C4_ISP_DEFAULT_HEIGHT;
	fmt->field = V4L2_FIELD_NONE;
	fmt->code = C4_ISP_RSZ_DEF_PAD_FMT;
	fmt->colorspace = V4L2_COLORSPACE_SRGB;
	fmt->xfer_func = V4L2_XFER_FUNC_SRGB;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->quantization = V4L2_QUANTIZATION_LIM_RANGE;

	crop = v4l2_subdev_state_get_crop(state, C4_ISP_RSZ_PAD_SINK);
	crop->width = C4_ISP_DEFAULT_WIDTH;
	crop->height = C4_ISP_DEFAULT_HEIGHT;
	crop->left = 0;
	crop->top = 0;

	cmps = v4l2_subdev_state_get_compose(state, C4_ISP_RSZ_PAD_SINK);
	cmps->width = C4_ISP_DEFAULT_WIDTH;
	cmps->height = C4_ISP_DEFAULT_HEIGHT;
	cmps->left = 0;
	cmps->top = 0;

	fmt = v4l2_subdev_state_get_format(state, C4_ISP_RSZ_PAD_SOURCE);
	fmt->width = cmps->width;
	fmt->height = cmps->height;
	fmt->field = V4L2_FIELD_NONE;
	fmt->code = C4_ISP_RSZ_DEF_PAD_FMT;
	fmt->colorspace = V4L2_COLORSPACE_SRGB;
	fmt->xfer_func = V4L2_XFER_FUNC_SRGB;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->quantization = V4L2_QUANTIZATION_LIM_RANGE;

	return 0;
}

static const struct v4l2_subdev_pad_ops c4_isp_rsz_pad_ops = {
	.enum_mbus_code = c4_isp_rsz_enum_mbus_code,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = c4_isp_rsz_set_fmt,
	.get_selection = c4_isp_rsz_get_selection,
	.set_selection = c4_isp_rsz_set_selection,
	.enable_streams = c4_isp_rsz_enable_streams,
	.disable_streams = c4_isp_rsz_disable_streams,
};

static const struct v4l2_subdev_ops c4_isp_rsz_subdev_ops = {
	.pad = &c4_isp_rsz_pad_ops,
};

static const struct v4l2_subdev_internal_ops c4_isp_rsz_internal_ops = {
	.init_state = c4_isp_rsz_init_state,
};

/* Media entity operations */
static const struct media_entity_operations c4_isp_rsz_entity_ops = {
	.link_validate = v4l2_subdev_link_validate,
};

static int c4_isp_rsz_register(struct c4_isp_resizer *rsz)
{
	struct v4l2_subdev *sd = &rsz->sd;
	int ret;

	v4l2_subdev_init(sd, &c4_isp_rsz_subdev_ops);
	sd->owner = THIS_MODULE;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->internal_ops = &c4_isp_rsz_internal_ops;
	snprintf(sd->name, sizeof(sd->name), "c4-isp-resizer%u", rsz->id);

	sd->entity.function = MEDIA_ENT_F_PROC_VIDEO_SCALER;
	sd->entity.ops = &c4_isp_rsz_entity_ops;

	sd->dev = rsz->isp->dev;
	v4l2_set_subdevdata(sd, rsz);

	rsz->pads[C4_ISP_RSZ_PAD_SINK].flags = MEDIA_PAD_FL_SINK;
	rsz->pads[C4_ISP_RSZ_PAD_SOURCE].flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, C4_ISP_RSZ_PAD_MAX,
				     rsz->pads);
	if (ret)
		return ret;

	ret = v4l2_subdev_init_finalize(sd);
	if (ret)
		goto err_entity_cleanup;

	ret = v4l2_device_register_subdev(&rsz->isp->v4l2_dev, sd);
	if (ret)
		goto err_subdev_cleanup;

	return 0;

err_subdev_cleanup:
	v4l2_subdev_cleanup(sd);
err_entity_cleanup:
	media_entity_cleanup(&sd->entity);
	return ret;
}

static void c4_isp_rsz_unregister(struct c4_isp_resizer *rsz)
{
	struct v4l2_subdev *sd = &rsz->sd;

	v4l2_device_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
}

int c4_isp_resizers_register(struct c4_isp_device *isp)
{
	int ret;

	for (u32 i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
		struct c4_isp_resizer *rsz = &isp->resizers[i];

		rsz->id = i;
		rsz->isp = isp;
		rsz->src_sd = &isp->core.sd;
		rsz->src_pad = C4_ISP_CORE_PAD_SOURCE_VIDEO_0 + i;
		rsz->hsc = &isp->hsc;
		rsz->vsc = &isp->vsc;

		ret = c4_isp_rsz_register(rsz);
		if (ret) {
			rsz->isp = NULL;
			c4_isp_resizers_unregister(isp);
			return ret;
		}
	}

	return 0;
}

void c4_isp_resizers_unregister(struct c4_isp_device *isp)
{
	for (u32 i = C4_ISP_RSZ_0; i < C4_ISP_RSZ_MAX; i++) {
		struct c4_isp_resizer *rsz = &isp->resizers[i];

		if (rsz->isp)
			c4_isp_rsz_unregister(rsz);
	}
}
