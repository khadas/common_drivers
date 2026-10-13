// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include "define.h"
#include "dpss_lib.h"

static DEFINE_SPINLOCK(display_tag_lock);
static struct display_tag_ctrl_s display_tag_ctrl;

void vpu_initqueue(struct Vpu_queue *queue)
{
	// queue->front = 0;
	///queue->rear = 0;
	memset(queue, 0x0, sizeof(struct Vpu_queue));
}
EXPORT_SYMBOL(vpu_initqueue);

bool vpu_is_queue_empty(struct Vpu_queue *queue)
{
	return queue->front == queue->rear;
}
EXPORT_SYMBOL(vpu_is_queue_empty);

bool vpu_enqueue(struct Vpu_queue *queue, int value)
{
	if ((queue->rear + 1) % QUEEN_NUM == queue->front) {
		//stimulus_printf("Queue is full\n");
		return 0;
	}
	queue->data[queue->rear] = value;
	queue->rear = (queue->rear + 1) % QUEEN_NUM;
	//dbg_h2("enqueue : value=%0x,",value);
	//dbg_h2("rear:%x\n",queue->rear);
	return 1;
}
EXPORT_SYMBOL(vpu_enqueue);

bool vpu_dequeue(struct Vpu_queue *queue, int *value, int *empty)
{
	if (vpu_is_queue_empty(queue)) {
		// stimulus_printf("Queue is empty\n");
		*empty = 1;
		return 0;
	}
	*value = queue->data[queue->front];
	queue->front = (queue->front + 1) % QUEEN_NUM;
	//dbg_h2("dequeue : value=%0x,",*value);
	//fpga_fifo_printf("front:%x\n",queue->front);
	return 1;
}
EXPORT_SYMBOL(vpu_dequeue);

void display_init_queue(struct display_queue *queue)
{
	memset(queue, 0x0, sizeof(struct display_queue));
}

static struct display_tuple_s *display_tag_find_locked(u32 tag)
{
	struct display_tuple_s *tuple;

	if (tag == DPSS_DISPLAY_TAG_INVALID)
		return NULL;

	tuple = &display_tag_ctrl.tuples[tag % DPSS_DISPLAY_TUPLE_NUM];
	if (tuple->tag == tag)
		return tuple;

	return NULL;
}

void display_tag_reset(void)
{
	unsigned long flags;

	spin_lock_irqsave(&display_tag_lock, flags);
	memset(&display_tag_ctrl, 0, sizeof(display_tag_ctrl));
	spin_unlock_irqrestore(&display_tag_lock, flags);
}

u32 display_tag_prepare(struct display_buffer_info_s *info)
{
	struct display_tuple_s *tuple;
	struct display_tuple_s *old_pending;
	unsigned long flags;
	u32 tag;

	spin_lock_irqsave(&display_tag_lock, flags);

	old_pending = display_tag_find_locked(display_tag_ctrl.pending_seq);
	if (display_tag_ctrl.pending_valid && old_pending &&
	    old_pending->state == DISPLAY_TUPLE_PENDING)
		old_pending->state = DISPLAY_TUPLE_STALE;

	display_tag_ctrl.next_seq++;
	if (display_tag_ctrl.next_seq == DPSS_DISPLAY_TAG_INVALID)
		display_tag_ctrl.next_seq = 1;

	tag = display_tag_ctrl.next_seq;
	tuple = &display_tag_ctrl.tuples[tag % DPSS_DISPLAY_TUPLE_NUM];

	memset(tuple, 0, sizeof(*tuple));
	tuple->tag = tag;
	tuple->state = DISPLAY_TUPLE_PENDING;

	display_tag_ctrl.pending_seq = tag;
	display_tag_ctrl.pending_valid = 1;

	spin_unlock_irqrestore(&display_tag_lock, flags);

	info->cfg_tag = tag;

	return tag;
}

void display_tag_mark_boundary(u8 slot_idx)
{
	struct display_buffer_info_s *info = &display_buf_q.data[slot_idx];
	unsigned long flags;
	u32 tag;

	spin_lock_irqsave(&display_tag_lock, flags);
	tag = display_tag_ctrl.active_valid ?
	      display_tag_ctrl.active_seq : DPSS_DISPLAY_TAG_INVALID;
	spin_unlock_irqrestore(&display_tag_lock, flags);

	if (tag != DPSS_DISPLAY_TAG_INVALID && info->cfg_tag == 0) {
		info->cfg_tag = tag;
		pr_frc(1, "tag_bnd: slot=%u cfg=%u\n", slot_idx, tag);
	}
}

void display_tag_confirm(u32 tag)
{
	struct display_tuple_s *tuple;
	unsigned long flags;
	s32 seq_diff;
	u32 act_snap;
	u8 was_pending;
	u8 was_first;
	u8 i;
	const char *res = "ok";

	spin_lock_irqsave(&display_tag_lock, flags);

	if (tag == DPSS_DISPLAY_TAG_INVALID) {
		res = "zero";
		goto unlock;
	}

	tuple = display_tag_find_locked(tag);
	if (!tuple) {
		res = "unk";
		goto unlock;
	}

	seq_diff = display_tag_ctrl.active_valid ?
		   (s32)(tag - display_tag_ctrl.active_seq) : 1;
	if (seq_diff == 0) {
		res = "rep";
		goto unlock;
	}
	if (seq_diff < 0) {
		res = "stale";
		goto unlock;
	}
	if (tuple->state != DISPLAY_TUPLE_PENDING &&
	    tuple->state != DISPLAY_TUPLE_STALE) {
		res = "unk";
		goto unlock;
	}
	was_pending = (tuple->state == DISPLAY_TUPLE_PENDING);

	if (seq_diff > 1)
		res = was_pending ? "jump" : "sjump";
	else
		res = was_pending ? "ok" : "sok";

	was_first = !display_tag_ctrl.active_valid;
	tuple->state = DISPLAY_TUPLE_ACTIVE;
	display_tag_ctrl.active_seq = tag;
	display_tag_ctrl.active_valid = 1;
	if (was_pending)
		display_tag_ctrl.pending_valid = 0;
	if (was_first) {
		for (i = 0; i < DPSS_QUEEN_NUM; i++) {
			if (display_buf_q.data[i].cfg_tag == 0)
				display_buf_q.data[i].cfg_tag = tag;
		}
	}

unlock:
	act_snap = display_tag_ctrl.active_seq;
	spin_unlock_irqrestore(&display_tag_lock, flags);

	pr_frc(1, "tag_cf: raw=%u %s act=%u\n", tag, res, act_snap);
}

bool mc_release_allow(u8 drop_idx)
{
	struct display_buffer_info_s *info = &display_buf_q.data[drop_idx];
	struct display_tuple_s *tuple;
	unsigned long flags;
	bool allow = false;
	u32 act, cfg_tag;
	u8 act_v, buf_id;
	const char *why = "ok";

	buf_id = info->p;
	cfg_tag = info->cfg_tag;

	spin_lock_irqsave(&display_tag_lock, flags);

	act = display_tag_ctrl.active_seq;
	act_v = display_tag_ctrl.active_valid;

	if (display_buf_q.disp_idx == drop_idx) {
		why = "bnd";
		goto unlock;
	}

	tuple = display_tag_find_locked(act);
	if (!act_v || !tuple || tuple->state != DISPLAY_TUPLE_ACTIVE) {
		why = "inv";
		goto unlock;
	}

	if (cfg_tag == DPSS_DISPLAY_TAG_INVALID ||
	    (s32)(act - cfg_tag) <= 0) {
		why = "gen";
		goto unlock;
	}

	allow = true;

unlock:
	spin_unlock_irqrestore(&display_tag_lock, flags);

	pr_frc(1, "tag_rls: p=%u cfg=%u act=%u -> %s\n",
	       buf_id, cfg_tag, act, why);

	return allow;
}

u8 get_dst_buf_cnt(struct display_queue *queue)
{
	u8 drop_index = queue->drop_idx;
	u8 inp_index = queue->inp_idx;

	if (inp_index < drop_index)
		inp_index += DPSS_QUEEN_NUM;

	return inp_index - drop_index;
}

//0:drop_index
//1:disp_idx
//2:mc_index
//3:inp_index
void display_queue_use_last(struct display_queue *queue, u8 sel)
{
	u8 *index;

	if (!queue)
		return;

	index = sel == 0 ? &queue->drop_idx : sel == 1 ? &queue->disp_idx : sel == 2 ?
			&queue->mc_idx : &queue->inp_idx;
	if (*index == 0 || *index >= DPSS_QUEEN_NUM)
		*index = DPSS_QUEEN_NUM - 1;
	else
		(*index)--;
}

