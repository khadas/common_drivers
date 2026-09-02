// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include "meson_vpu_pipeline.h"
#include "meson_drv.h"

static inline void
vpu_pipeline_state_set(struct meson_vpu_block *pblk,
		       struct meson_vpu_block_state *state)
{
	u8 i;

	for (i = 0; i < pblk->avail_inputs; i++) {
		memcpy(&state->inputs[i], &pblk->inputs[i],
		       sizeof(struct meson_vpu_block_link));
	}
	for (i = 0; i < pblk->avail_outputs; i++) {
		memcpy(&state->outputs[i], &pblk->outputs[i],
		       sizeof(struct meson_vpu_block_link));
	}
	state->in_stack = 0;
	state->active = 1;
}

static struct drm_private_state *
meson_vpu_osd_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_osd_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void meson_vpu_osd_atomic_destroy_state(struct drm_private_obj *obj,
					       struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_osd_state *mvos = to_osd_state(mvbs);

	DRM_DEBUG("%s id=%d,index=%d\n",
		  mvbs->pblk->name, mvbs->pblk->id, mvbs->pblk->index);
	kfree(mvos);
}

static const struct drm_private_state_funcs meson_vpu_osd_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_osd_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_osd_atomic_destroy_state,
};

static int meson_vpu_osd_state_init(struct meson_drm *private,
				    struct meson_vpu_osd *osd)
{
	struct meson_vpu_osd_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &osd->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &osd->base.obj,
				    &state->base.obj,
				    &meson_vpu_osd_obj_funcs);

	return 0;
}

static struct drm_private_state *
meson_vpu_video_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_video_state *state;
	/*
	 * meson_vpu_video_state_init() registers the private object only after
	 * allocating its initial state. Atomic duplication runs while that
	 * object is registered and its current state is still owned by DRM.
	 */
	/* coverity[null_field:SUPPRESS] */
	struct meson_vpu_block_state *mvbs = priv_to_block_state(obj->state);
	struct meson_vpu_video_state *cur_state = to_video_state(mvbs);

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	memcpy(state, cur_state, sizeof(struct meson_vpu_video_state));
	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_video_atomic_destroy_state(struct drm_private_obj *obj,
				     struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_video_state *mvvs = to_video_state(mvbs);

	DRM_DEBUG("%s id=%d,index=%d\n",
		  mvbs->pblk->name, mvbs->pblk->id, mvbs->pblk->index);
	kfree(mvvs);
}

static const struct drm_private_state_funcs meson_vpu_video_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_video_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_video_atomic_destroy_state,
};

static int meson_vpu_video_state_init(struct meson_drm *private,
				      struct meson_vpu_video *video)
{
	struct meson_vpu_video_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &video->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &video->base.obj,
				    &state->base.obj,
				    &meson_vpu_video_obj_funcs);

	return 0;
}

static struct drm_private_state *
meson_vpu_afbc_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_afbc_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_afbc_atomic_destroy_state(struct drm_private_obj *obj,
				    struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_afbc_state *mvas = to_afbc_state(mvbs);

	kfree(mvas);
}

static const struct drm_private_state_funcs meson_vpu_afbc_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_afbc_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_afbc_atomic_destroy_state,
};

static int meson_vpu_afbc_state_init(struct meson_drm *private,
				     struct meson_vpu_afbc *afbc)
{
	struct meson_vpu_afbc_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &afbc->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &afbc->base.obj,
				    &state->base.obj,
				    &meson_vpu_afbc_obj_funcs);

	return 0;
}

/*afbc block state ops end
 */

/*scaler block state ops start
 */

static struct drm_private_state *
meson_vpu_scaler_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_scaler_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_scaler_atomic_destroy_state(struct drm_private_obj *obj,
				      struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_scaler_state *mvss = to_scaler_state(mvbs);

	kfree(mvss);
}

static const struct drm_private_state_funcs meson_vpu_scaler_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_scaler_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_scaler_atomic_destroy_state,
};

static int meson_vpu_scaler_state_init(struct meson_drm *private,
				       struct meson_vpu_scaler *scaler)
{
	struct meson_vpu_scaler_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &scaler->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &scaler->base.obj,
				    &state->base.obj,
				    &meson_vpu_scaler_obj_funcs);

	return 0;
}

static struct drm_private_state *
meson_vpu_osdblend_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_osdblend_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_osdblend_atomic_destroy_state(struct drm_private_obj *obj,
					struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_osdblend_state *mvos = to_osdblend_state(mvbs);

	kfree(mvos);
}

static const struct drm_private_state_funcs meson_vpu_osdblend_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_osdblend_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_osdblend_atomic_destroy_state,
};

static int meson_vpu_osdblend_state_init(struct meson_drm *private,
					 struct meson_vpu_osdblend *osdblend)
{
	struct meson_vpu_osdblend_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &osdblend->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &osdblend->base.obj,
				    &state->base.obj,
				    &meson_vpu_osdblend_obj_funcs);

	return 0;
}

static struct drm_private_state *
meson_vpu_hdr_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_hdr_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void meson_vpu_hdr_atomic_destroy_state(struct drm_private_obj *obj,
					       struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_hdr_state *mvhs = to_hdr_state(mvbs);

	kfree(mvhs);
}

static const struct drm_private_state_funcs meson_vpu_hdr_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_hdr_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_hdr_atomic_destroy_state,
};

static int meson_vpu_hdr_state_init(struct meson_drm *private,
				    struct meson_vpu_hdr *hdr)
{
	struct meson_vpu_hdr_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &hdr->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &hdr->base.obj,
				    &state->base.obj,
				    &meson_vpu_hdr_obj_funcs);

	return 0;
}

/*hdr block state ops end
 */

/*postblend block state ops start
 */

static struct drm_private_state *
meson_vpu_postblend_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_postblend_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_postblend_atomic_destroy_state(struct drm_private_obj *obj,
					 struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_postblend_state *mvas = to_postblend_state(mvbs);

	kfree(mvas);
}

static const struct drm_private_state_funcs meson_vpu_postblend_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_postblend_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_postblend_atomic_destroy_state,
};

static int
meson_vpu_postblend_state_init(struct meson_drm *private,
			       struct meson_vpu_postblend *postblend)
{
	struct meson_vpu_postblend_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &postblend->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &postblend->base.obj,
				    &state->base.obj,
				    &meson_vpu_postblend_obj_funcs);
	return 0;
}

/*postblend block state ops end
 */

/* slice2ppc */
static struct drm_private_state *
meson_vpu_slice2ppc_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_slice2ppc_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_slice2ppc_atomic_destroy_state(struct drm_private_obj *obj,
					 struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_slice2ppc_state *mvss = to_slice2ppc_state(mvbs);

	kfree(mvss);
}

static const struct drm_private_state_funcs meson_vpu_slice2ppc_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_slice2ppc_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_slice2ppc_atomic_destroy_state,
};

static int
meson_vpu_slice2ppc_state_init(struct meson_drm *private,
			       struct meson_vpu_slice2ppc *slice2ppc)
{
	struct meson_vpu_slice2ppc_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &slice2ppc->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &slice2ppc->base.obj,
				    &state->base.obj,
				    &meson_vpu_slice2ppc_obj_funcs);
	return 0;
}

/*slice2ppc block state ops end
 */

/* gfcd block */
static struct drm_private_state *
meson_vpu_gfcd_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_gfcd_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_gfcd_atomic_destroy_state(struct drm_private_obj *obj,
					 struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_gfcd_state *mvss = to_gfcd_state(mvbs);

	kfree(mvss);
}

static const struct drm_private_state_funcs meson_vpu_gfcd_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_gfcd_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_gfcd_atomic_destroy_state,
};

static int
meson_vpu_gfcd_state_init(struct meson_drm *private,
			       struct meson_vpu_gfcd *gfcd)
{
	struct meson_vpu_gfcd_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &gfcd->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &gfcd->base.obj,
				    &state->base.obj,
				    &meson_vpu_gfcd_obj_funcs);
	return 0;
}

/*gfcd block state ops end
 */

/* csc block */
static struct drm_private_state *
meson_vpu_csc_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_vpu_block *mvb;
	struct meson_vpu_csc_state *state;

	mvb = priv_to_block(obj);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	state->base.pblk = mvb;

	__drm_atomic_helper_private_obj_duplicate_state(obj, &state->base.obj);
	vpu_pipeline_state_set(mvb, &state->base);

	return &state->base.obj;
}

static void
meson_vpu_csc_atomic_destroy_state(struct drm_private_obj *obj,
					 struct drm_private_state *state)
{
	struct meson_vpu_block_state *mvbs = priv_to_block_state(state);
	struct meson_vpu_csc_state *mvcs = to_csc_state(mvbs);

	kfree(mvcs);
}

static const struct drm_private_state_funcs meson_vpu_csc_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_csc_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_csc_atomic_destroy_state,
};

static int
meson_vpu_csc_state_init(struct meson_drm *private,
			       struct meson_vpu_csc *csc)
{
	struct meson_vpu_csc_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->base.pblk = &csc->base;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &csc->base.obj,
				    &state->base.obj,
				    &meson_vpu_csc_obj_funcs);
	return 0;
}

/*csc block state ops end
 */

static struct drm_private_state *
meson_vpu_pipeline_atomic_duplicate_state(struct drm_private_obj *obj)
{
	int i;
	struct meson_vpu_osd_layer_info *info;
	struct meson_vpu_sub_pipeline_state *state;
	struct meson_vpu_sub_pipeline *sub_pipeline;
	struct meson_vpu_sub_pipeline_state *cur_state;

	if (!obj || !obj->state)
		return NULL;

	sub_pipeline = priv_to_sub_pipeline(obj);
	cur_state = priv_to_sub_pipeline_state(obj->state);

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	memcpy(state, cur_state, sizeof(struct meson_vpu_sub_pipeline_state));

	state->pipeline = sub_pipeline->pipeline;
	state->global_afbc = 0;
	state->vpp_scope_x = 0;
	state->vpp_scope_y = 0;
	state->osdblend_input_width_offset = 0;
	state->index = sub_pipeline->index;

	for (i = 0; i < MESON_MAX_SCALERS; i++) {
		state->scaler_param[i].global = 0;
		state->scaler_param[i].input_width_offset = 0;
		state->scaler_param[i].output_width_offset = 0;
	}

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (state->more_60 && i == OSD3_SLICE1) {
			info = &state->plane_info[i];
			info->enable = 0;
		}
		state->osd_scope_width_offset[i] = 0;
		state->plane_info[i].src_w_offset4hdr = 0;
	}

	return &state->obj;
}

static void
meson_vpu_pipeline_atomic_destroy_state(struct drm_private_obj *obj,
					struct drm_private_state *state)
{
	struct meson_vpu_sub_pipeline_state *mvps = priv_to_sub_pipeline_state(state);

	kfree(mvps);
}

static const struct drm_private_state_funcs meson_vpu_pipeline_obj_funcs = {
	.atomic_duplicate_state = meson_vpu_pipeline_atomic_duplicate_state,
	.atomic_destroy_state = meson_vpu_pipeline_atomic_destroy_state,
};

static int meson_vpu_pipeline_state_init(struct meson_drm *private,
					 struct meson_vpu_sub_pipeline *sub_pipeline)
{
	struct meson_vpu_sub_pipeline_state *state;

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->pipeline = sub_pipeline->pipeline;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &sub_pipeline->obj, &state->obj,
				    &meson_vpu_pipeline_obj_funcs);

	return 0;
}

/*video pipeline state ops start
 */

struct meson_video_sub_pipeline_state *
meson_video_pipeline_get_state(struct meson_video_sub_pipeline *video_pipe,
			     struct drm_atomic_state *state)
{
	struct drm_private_state *dps;

	dps = drm_atomic_get_private_obj_state(state, &video_pipe->obj);
	if (!IS_ERR(dps)) {
		dps->state = state;
		return priv_to_video_sub_pipe_state(dps);
	}

	if (PTR_ERR(dps) == -EDEADLK)
		return ERR_PTR(-EDEADLK);

	DRM_ERROR("video pipeline state ERROR (%ld)\n", PTR_ERR(dps));

	return NULL;
}

struct meson_video_sub_pipeline_state *
meson_video_pipeline_get_old_state(struct meson_video_sub_pipeline *video_pipe,
			     struct drm_atomic_state *state)
{
	struct drm_private_obj *obj;
	struct drm_private_state *old_obj_state;
	struct meson_video_sub_pipeline_state *mvps = NULL;
	int i;

	for_each_old_private_obj_in_state(state, obj, old_obj_state, i) {
		if (!old_obj_state)
			continue;

		mvps = priv_to_video_sub_pipe_state(old_obj_state);
		if (video_pipe == mvps->sub_pipe)
			return mvps;
	}

	return NULL;
}

struct meson_video_sub_pipeline_state *
meson_video_pipeline_get_new_state(struct meson_video_sub_pipeline *video_pipe,
			     struct drm_atomic_state *state)
{
	struct drm_private_state *dps;

	dps = drm_atomic_get_new_private_obj_state(state, &video_pipe->obj);
	if (dps) {
		dps->state = state;
		return priv_to_video_sub_pipe_state(dps);
	}

	return NULL;
}

static struct drm_private_state *
meson_video_pipeline_atomic_duplicate_state(struct drm_private_obj *obj)
{
	struct meson_video_sub_pipeline *sub_pipe;
	struct meson_video_sub_pipeline_state *state;
	struct meson_video_sub_pipeline_state *cur_state;

	if (!obj || !obj->state)
		return NULL;

	cur_state = priv_to_video_sub_pipe_state(obj->state);

	sub_pipe = priv_to_video_sub_pipe(obj);
	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return NULL;

	memcpy(state, cur_state, sizeof(struct meson_video_sub_pipeline_state));
	state->sub_pipe = sub_pipe;
	state->enable_blocks = 0;
	state->index = sub_pipe->index;

	return &state->obj;
}

static void
meson_video_pipeline_atomic_destroy_state(struct drm_private_obj *obj,
					struct drm_private_state *state)
{
	struct meson_video_sub_pipeline_state *mvps = priv_to_video_sub_pipe_state(state);

	kfree(mvps);
}

static const struct drm_private_state_funcs meson_video_pipeline_obj_funcs = {
	.atomic_duplicate_state = meson_video_pipeline_atomic_duplicate_state,
	.atomic_destroy_state = meson_video_pipeline_atomic_destroy_state,
};

static int meson_video_pipeline_state_init(struct meson_drm *private,
					 struct meson_vpu_pipeline *pipe, int index)
{
	struct meson_video_sub_pipeline_state *state;
	struct meson_video_sub_pipeline *sub_pipe = &pipe->video_subs[index];

	state = kzalloc(sizeof(*state), GFP_KERNEL);
	if (!state)
		return -ENOMEM;

	state->sub_pipe = sub_pipe;
	state->pipe = pipe;
	/*
	 * meson_vpu_block_state_init() checks private->drm at the common entry before
	 * calling this private-state initializer. The same private pointer is passed
	 * without changing its drm member.
	 */
	/* coverity[null_field:SUPPRESS] */
	drm_atomic_private_obj_init(private->drm, &sub_pipe->obj, &state->obj,
				    &meson_video_pipeline_obj_funcs);

	return 0;
}

/*video pipeline state ops start
 */

struct meson_vpu_block_state *
meson_vpu_block_get_state(struct meson_vpu_block *block,
			  struct drm_atomic_state *state)
{
	struct drm_private_state *dps;
	struct meson_vpu_block_state *mvbs;

	dps = drm_atomic_get_private_obj_state(state, &block->obj);
	if (!IS_ERR(dps)) {
		mvbs = priv_to_block_state(dps);
		return mvbs;
	} else {
		if (PTR_ERR(dps) == -EDEADLK)
			return ERR_PTR(-EDEADLK);

		DRM_ERROR("vpu block state ERROR (%ld)\n", PTR_ERR(dps));
	}

	return NULL;
}

struct meson_vpu_block_state *
meson_vpu_block_get_old_state(struct meson_vpu_block *mvb,
			struct drm_atomic_state *state)
{
	struct drm_private_obj *obj;
	struct drm_private_state *old_obj_state;
	struct meson_vpu_block_state *mvbs = NULL;
	int i;

	for_each_old_private_obj_in_state(state, obj, old_obj_state, i) {
		if (!old_obj_state)
			continue;

		mvbs = priv_to_block_state(old_obj_state);
		if (mvb == mvbs->pblk)
			return mvbs;
	}

	return NULL;
}

struct meson_vpu_block_state *
meson_vpu_block_get_new_state(struct meson_vpu_block *mvb,
			struct drm_atomic_state *state)
{
	struct drm_private_obj *obj;
	struct drm_private_state *new_obj_state;
	struct meson_vpu_block_state *mvbs = NULL;
	int i;

	for_each_new_private_obj_in_state(state, obj, new_obj_state, i) {
		if (!new_obj_state)
			continue;

		mvbs = priv_to_block_state(new_obj_state);
		if (mvb == mvbs->pblk)
			return mvbs;
	}

	return NULL;
}

struct meson_vpu_sub_pipeline_state *
meson_vpu_pipeline_get_state(struct meson_vpu_sub_pipeline *sub_pipeline,
			     struct drm_atomic_state *state)
{
	struct drm_private_state *dps;

	dps = drm_atomic_get_private_obj_state(state, &sub_pipeline->obj);
	if (!IS_ERR(dps)) {
		dps->state = state;
		return priv_to_sub_pipeline_state(dps);
	} else {
		if (PTR_ERR(dps) == -EDEADLK)
			return ERR_PTR(-EDEADLK);

		DRM_ERROR("vpu pipeline state ERROR (%ld)\n", PTR_ERR(dps));
	}

	return NULL;
}

struct meson_vpu_sub_pipeline_state *
meson_vpu_pipeline_get_old_state(struct meson_vpu_sub_pipeline *sub_pipeline,
			     struct drm_atomic_state *state)
{
	struct drm_private_state *dps = NULL;
	struct drm_private_obj *obj = &sub_pipeline->obj;
	int i;

	for (i = 0; i < state->num_private_objs; i++) {
		if (obj == state->private_objs[i].ptr) {
			dps = state->private_objs[i].old_state;
			if (dps) {
				dps->state = state;
				return priv_to_sub_pipeline_state(dps);
			}
		}
	}

	return NULL;
}

struct meson_vpu_sub_pipeline_state *
meson_vpu_pipeline_get_new_state(struct meson_vpu_sub_pipeline *sub_pipeline,
			     struct drm_atomic_state *state)
{
	struct drm_private_state *dps;

	dps = drm_atomic_get_new_private_obj_state(state, &sub_pipeline->obj);
	if (dps) {
		dps->state = state;
		return priv_to_sub_pipeline_state(dps);
	}

	return NULL;
}

int meson_vpu_block_state_init(struct meson_drm *private,
			       struct meson_vpu_pipeline *pipeline)
{
	int i, ret;

	if (!private || !private->drm || !private->pipeline || !pipeline)
		return -EINVAL;

	for (i = 0; i < pipeline->num_postblend; i++) {
		ret = meson_vpu_pipeline_state_init(private, pipeline->subs[i]);
		if (ret)
			return ret;
	}

	for (i = 0; i < MESON_MAX_OSDS; i++) {
		if (pipeline->osds[i]) {
			ret = meson_vpu_osd_state_init(private,
						       pipeline->osds[i]);
			if (ret)
				return ret;
		}
	}

	for (i = 0; i < pipeline->num_video; i++) {
		ret = meson_vpu_video_state_init(private, pipeline->video[i]);
		if (ret)
			return ret;
	}

	for (i = 0; i < pipeline->num_afbc_osds; i++) {
		ret = meson_vpu_afbc_state_init(private,
						pipeline->afbc_osds[i]);
		if (ret)
			return ret;
	}

	for (i = 0; i < MESON_MAX_SCALERS; i++) {
		if (pipeline->scalers[i]) {
			ret = meson_vpu_scaler_state_init(private,
						  pipeline->scalers[i]);
			if (ret)
				return ret;
		}
	}

	for (i = 0; i < MESON_MAX_OSDBLENDS; i++) {
		if (pipeline->osdblend[i]) {
			ret = meson_vpu_osdblend_state_init(private, pipeline->osdblend[i]);
			if (ret)
				return ret;
		}
	}

	if (ret)
		return ret;

	for (i = 0; i < MESON_MAX_HDRS; i++) {
		if (pipeline->hdrs[i]) {
			ret = meson_vpu_hdr_state_init(private, pipeline->hdrs[i]);
			if (ret)
				return ret;
		}
	}

	for (i = 0; i < pipeline->num_postblend; i++) {
		ret = meson_vpu_postblend_state_init(private,
				pipeline->postblends[i]);
		if (ret)
			return ret;
	}

	if (pipeline->slice2ppc) {
		ret = meson_vpu_slice2ppc_state_init(private, pipeline->slice2ppc);
		if (ret)
			return ret;
	}

	for (i = 0; i < pipeline->num_gfcd; i++) {
		if (pipeline->gfcd[i]) {
			ret = meson_vpu_gfcd_state_init(private, pipeline->gfcd[i]);
			if (ret)
				return ret;
		}
	}

	for (i = 0; i < private->pipeline->num_postblend; i++) {
		ret = meson_video_pipeline_state_init(private, pipeline, i);
		if (ret)
			return ret;
	}

	for (i = 0; i < pipeline->num_csc; i++) {
		if (pipeline->csc[i]) {
			ret = meson_vpu_csc_state_init(private, pipeline->csc[i]);
			if (ret)
				return ret;
		}
	}

	return 0;
}
