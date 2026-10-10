// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2021 Amlogic, Inc. All rights reserved.
 */

#include <linux/interrupt.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/kthread.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/of_fdt.h>
#include <linux/reset.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/pm_runtime.h>
#include <uapi/linux/sched/types.h>

/* Amlogic Headers */
#if IS_ENABLED(CONFIG_AMLOGIC_DDR_BANDWIDTH)
#include <linux/amlogic/aml_ddr_tool.h>
#endif
#include <linux/amlogic/media/canvas/canvas.h>
#include <linux/amlogic/media/canvas/canvas_mgr.h>
#include <linux/amlogic/media/ge2d/ge2d.h>
#include <linux/platform_device.h>
#ifdef CONFIG_AMLOGIC_ION
#include <linux/amlogic/media/dev_ion.h>
#endif

/* Local Headers */
#include "ge2dgen.h"
#include "ge2d_log.h"
#include "ge2d_io.h"
#include "ge2d_reg.h"
#include "ge2d_wq.h"
#include "ge2d_dmabuf.h"
#include "ge2d_tee.h"

#ifdef CONFIG_AMLOGIC_MEDIA_FB
#include "osd_io.h"
#include "osd_hw.h"
#endif

#define OSD1_CANVAS_INDEX 0x40
#define OSD2_CANVAS_INDEX 0x43
#define OSD3_CANVAS_INDEX 0x41
#define OSD4_CANVAS_INDEX 0x42
#define ALLOC_CANVAS_INDEX 0x44

#define GE2D_DUMP_REG        0x10
#define GE2D_NO_POWER_OFF_OP 0x8
#define GE2D_NO_POWER_ON_OP  0x4
#define GE2D_ONOFF_MODE_MAX_COUNT 32767

/* T6X: 0xfe035000 + offset */
#define    MDC_SYS_BASE_ADDR        0xfe035000
#define    MDC_AXI0_CHAN_STS        0x16c
#define    MDC_AXI1_CHAN_STS        0x17c
#define    MDC_AXI2_CHAN_STS        0x18c
#define    MDC_AXI3_CHAN_STS        0x19c
#define    MDC_AXI4_CHAN_STS        0x20c
#define    MDC_AXI5_CHAN_STS        0x21c
#define    MDC_AXI6_CHAN_STS        0x22c
#define    MDC_CHAN_REQ_CTRL        0x230

static struct ge2d_manager_s ge2d_manager;
static int ge2d_irq = -ENXIO;
static struct clk *ge2d_clk;
static int backup_init_regs = 1;
static DEFINE_MUTEX(dp_ctrl_mutex);
static DEFINE_SPINLOCK(clk_lock);
static int clk_counter;
static int clk_counter_running;
static struct timer_list clk_timer;
#define CLK_TIMER_MS (1000)
static DEFINE_MUTEX(clk_mutex);
struct work_struct clk_work;
static void __iomem *mdc_sys_reg;

static const int bpp_type_lut[] = {
#ifdef CONFIG_AMLOGIC_MEDIA_FB
	/* 16bit */
	COLOR_INDEX_16_655,	/* 0 */
	COLOR_INDEX_16_844,	/* 1 */
	COLOR_INDEX_16_6442,	/* 2 */
	COLOR_INDEX_16_4444_R,	/* 3 */
	COLOR_INDEX_16_565,		/* 4 */
	COLOR_INDEX_16_4444_A,	/* 5 */
	COLOR_INDEX_16_1555_A,	/* 6 */
	COLOR_INDEX_16_4642_R,	/* 7 */
	/* 24bit */
	COLOR_INDEX_24_RGB,	/* 0 */
	COLOR_INDEX_24_5658,	/* 1 */
	COLOR_INDEX_24_8565,	/* 2 */
	COLOR_INDEX_24_6666_R,	/* 3 */
	COLOR_INDEX_24_6666_A,	/* 4 */
	COLOR_INDEX_24_888_B,	/* 5 */
	0,
	0,
	/* 32bit */
	COLOR_INDEX_32_RGBA,	/* 0 */
	COLOR_INDEX_32_ARGB,	/* 1 */
	COLOR_INDEX_32_ABGR,	/* 2 */
	COLOR_INDEX_32_BGRA,	/* 3 */
	0, 0, 0, 0
#endif
};

static const int default_ge2d_color_lut[] = {
	0,
	0,
	0,/* BPP_TYPE_02_PAL4    = 2, */
	0,
	0,/* BPP_TYPE_04_PAL16   = 4, */
	0,
	0,
	0,
	0,/* BPP_TYPE_08_PAL256=8, */
	GE2D_FORMAT_S16_RGB_655,/* BPP_TYPE_16_655 =9, */
	GE2D_FORMAT_S16_RGB_844,/* BPP_TYPE_16_844 =10, */
	GE2D_FORMAT_S16_RGBA_6442,/* BPP_TYPE_16_6442 =11 , */
	GE2D_FORMAT_S16_RGBA_4444,/* BPP_TYPE_16_4444_R = 12, */
	GE2D_FORMAT_S16_RGBA_4642,/* BPP_TYPE_16_4642_R = 13, */
	GE2D_FORMAT_S16_ARGB_1555,/* BPP_TYPE_16_1555_A=14, */
	GE2D_FORMAT_S16_ARGB_4444,/* BPP_TYPE_16_4444_A = 15, */
	GE2D_FORMAT_S16_RGB_565,/* BPP_TYPE_16_565 =16, */
	0,
	0,
	GE2D_FORMAT_S24_ARGB_6666,/* BPP_TYPE_24_6666_A=19, */
	GE2D_FORMAT_S24_RGBA_6666,/* BPP_TYPE_24_6666_R=20, */
	GE2D_FORMAT_S24_ARGB_8565,/* BPP_TYPE_24_8565 =21, */
	GE2D_FORMAT_S24_RGBA_5658,/* BPP_TYPE_24_5658 = 22, */
	GE2D_FORMAT_S24_BGR,/* BPP_TYPE_24_888_B = 23, */
	GE2D_FORMAT_S24_RGB,/* BPP_TYPE_24_RGB = 24, */
	0,
	0,
	0,
	0,
	GE2D_FORMAT_S32_BGRA,/* BPP_TYPE_32_BGRA=29, */
	GE2D_FORMAT_S32_ABGR,/* BPP_TYPE_32_ABGR = 30, */
	GE2D_FORMAT_S32_RGBA,/* BPP_TYPE_32_RGBA=31, */
	GE2D_FORMAT_S32_ARGB,/* BPP_TYPE_32_ARGB=32, */
};

static int ge2d_buffer_get_phys(struct aml_dma_cfg *cfg,
				unsigned long *addr);
struct ge2d_canvas_cfg_s *ge2d_wq_get_canvas_cfg(struct ge2d_context_s *wq,
						 unsigned int data_type,
						 unsigned int plane_id);

static u32 ge2d_onoff_mode, ge2d_on_cnt, ge2d_off_cnt;

/* onoff_mode:
 * 0. on_counter means how many pixels will output before ge2d turns off.
 * 1. on_counter means how many clocks will ge2d turn on before ge2d turns off.
 *
 * on_cnt:   on counter, range (0, 32767].
 * off_cnt: off counter, range (0, 32767].
 */
int ge2d_set_onoff_mode(u32 onoff_mode, u32 on_cnt, u32 off_cnt)
{
	if ((onoff_mode != 0 && onoff_mode != 1) ||
	    on_cnt > GE2D_ONOFF_MODE_MAX_COUNT ||
	    off_cnt > GE2D_ONOFF_MODE_MAX_COUNT) {
		ge2d_log_err("%s out of range, %u %u %u\n",
			     __func__, onoff_mode, on_cnt, off_cnt);
		return -EINVAL;
	}
	mutex_lock(&dp_ctrl_mutex);
	ge2d_onoff_mode = onoff_mode;
	ge2d_on_cnt = on_cnt;
	ge2d_off_cnt = off_cnt;
	ge2d_log_dbg("%s, onoff_mode:%d on_cnt:%d off_cnt:%d\n",
		     __func__, onoff_mode, on_cnt, off_cnt);
	mutex_unlock(&dp_ctrl_mutex);

	return 0;
}
EXPORT_SYMBOL(ge2d_set_onoff_mode);

void ge2d_get_onoff_mode(u32 *onoff_mode, u32 *on_cnt, u32 *off_cnt)
{
	if (!onoff_mode || !on_cnt || !off_cnt) {
		ge2d_log_err("%s err, onoff_mode:%p on_cnt:%p off_cnt:%p\n",
			     __func__, onoff_mode, on_cnt, off_cnt);
		return;
	}

	*onoff_mode = ge2d_onoff_mode;
	*on_cnt = ge2d_on_cnt;
	*off_cnt = ge2d_off_cnt;
}
EXPORT_SYMBOL(ge2d_get_onoff_mode);

static void ge2d_pre_init(void)
{
	struct ge2d_gen_s ge2d_gen_cfg;

	ge2d_gen_cfg.interrupt_ctrl = 0x02;
	ge2d_gen_cfg.dp_on_cnt       = ge2d_on_cnt;
	ge2d_gen_cfg.dp_off_cnt      = ge2d_off_cnt;
	ge2d_gen_cfg.dp_onoff_mode   = ge2d_onoff_mode;
	ge2d_gen_cfg.vfmt_onoff_en   = 0;
	/*  fifo size control, 00: 512, 01: 256, 10: 128 11: 96 */
	ge2d_gen_cfg.fifo_size = 0;
	/* fifo burst control, 00: 24x64, 01: 32x64
	 * 10: 48x64, 11:64x64
	 */
	ge2d_gen_cfg.burst_ctrl = 0;

	/* bytes per-burst, 1: 64, 0: 32
	 * canvas hw supported, set 0
	 * no canvas hw, set 1
	 */
	if (!ge2d_meson_dev.canvas_status)
		ge2d_gen_cfg.bytes_per_burst = 0;
	else
		ge2d_gen_cfg.bytes_per_burst = 1;
	ge2d_set_gen(&ge2d_gen_cfg);

	if (ge2d_meson_dev.cmd_queue_mode && backup_init_regs) {
		ge2d_backup_initial_regs(backup_init_reg_vaddr);
		backup_init_regs = 0;
	}
}

void ge2d_runtime_pwr(int enable)
{
	int ret;
	struct device *dev = &ge2d_manager.pdev->dev;

	if (enable) {
		ret = pm_runtime_get_sync(dev);
		if (ret < 0)
			ge2d_log_err("runtime get power error\n");
	} else {
		pm_runtime_mark_last_busy(dev);
		pm_runtime_put_autosuspend(dev);
	}
}

static void ge2d_clk_set(bool enable)
{
	if (!ge2d_clk)
		return;
	mutex_lock(&clk_mutex);
	if (enable)
		clk_prepare_enable(ge2d_clk);
	else
		clk_disable_unprepare(ge2d_clk);
	mutex_unlock(&clk_mutex);
}

static void clk_work_func(struct work_struct *w)
{
	ge2d_clk_set(false);
}

static void clk_timer_expire(struct timer_list *t)
{
	unsigned long lock_flags;
	int state = 0;

	spin_lock_irqsave(&clk_lock, lock_flags);
	if (!clk_counter) {
		del_timer(t);
		/* might sleep, use work to process */
		schedule_work(&clk_work);
		state = 1;
		clk_counter_running = 0;
	} else {
		mod_timer(t, jiffies + msecs_to_jiffies(CLK_TIMER_MS));
	}
	ge2d_log_dbg("ge2d clk %s\n", state ? "off" : "delay");
	spin_unlock_irqrestore(&clk_lock, lock_flags);
}

static int ge2d_clk_config(bool enable)
{
	unsigned long lock_flags;
	bool turn_on = false;

	if (!ge2d_clk)
		return -1;

	spin_lock_irqsave(&clk_lock, lock_flags);
	if (enable)
		clk_counter++;
	else
		clk_counter--;

	if (clk_counter > 0 && !clk_counter_running) {
		clk_counter_running = 1;
		turn_on = true;
		ge2d_log_dbg("ge2d clk on\n");
		timer_setup(&clk_timer, clk_timer_expire, 0);
		clk_timer.expires = jiffies + msecs_to_jiffies(CLK_TIMER_MS);
		add_timer(&clk_timer);
	}

	if (clk_counter_running)
		mod_timer(&clk_timer, jiffies + msecs_to_jiffies(CLK_TIMER_MS));

	if (clk_counter < 0 || clk_counter > 1) {
		ge2d_log_err("clk_counter:%d is wrong\n", clk_counter);
		if (clk_counter < 0)
			clk_counter = 0;
		if (clk_counter > 1)
			clk_counter = 1;
	}
	spin_unlock_irqrestore(&clk_lock, lock_flags);

	if (turn_on)
		ge2d_clk_set(true);

	return 0;
}

static void ge2d_pwr_config(bool enable)
{
	int i, table_size;
	struct ge2d_ctrl_s tmp;
	struct ge2d_ctrl_s *power_table;

	if (ge2d_meson_dev.has_self_pwr) {
		if (enable) {
			power_table = ge2d_meson_dev.poweron_table->power_table;
			table_size = ge2d_meson_dev.poweron_table->table_size;
		} else {
			power_table =
				ge2d_meson_dev.poweroff_table->power_table;
			table_size = ge2d_meson_dev.poweroff_table->table_size;
		}

		for (i = 0; i < table_size; i++) {
			tmp = power_table[i];
			ge2d_set_pwr_tbl_bits(tmp.table_type, tmp.reg, tmp.val,
					      tmp.start, tmp.len);

			if (tmp.udelay > 0)
				udelay(tmp.udelay);
		}
	}

	ge2d_clk_config(enable);

	if (enable) {
		ge2d_soft_rst();
		ge2d_pre_init();
	}
}

static int get_queue_member_count(struct list_head *head)
{
	int member_count = 0;

	struct ge2d_queue_item_s *pitem;

	/*coverity[null_field] head is a valid list head, macro expansion misjudged*/
	list_for_each_entry(pitem, head, list) {
		member_count++;
		if (member_count > max_cmd_cnt) /* error has occurred */
			break;
	}

	return member_count;
}

ssize_t work_queue_status_show(const struct class *cla, const struct class_attribute *attr,
			       char *buf)
{
	struct ge2d_context_s *wq = ge2d_manager.current_wq;

	if (wq == 0)
		return 0;
	return snprintf(buf, 40, "cmd count in queue:%d\n",
			get_queue_member_count(&wq->work_queue));
}

ssize_t free_queue_status_show(const struct class *cla, const struct class_attribute *attr,
			       char *buf)
{
	struct ge2d_context_s *wq = ge2d_manager.current_wq;

	if (wq == 0)
		return 0;
	return snprintf(buf, 40, "free space :%d\n",
			get_queue_member_count(&wq->free_queue));
}

static void write_mdc_sys_reg(u32 reg, u32 val)
{
	if (mdc_sys_reg == 0) {
		ge2d_log_err("write(%x), err iomap\n", reg);
		return;
	}

	ge2d_log_dbg("write(%x) = %x\n", reg, val);

	writel(val, mdc_sys_reg + reg);
}

static u32 read_mdc_sys_reg(u32 reg)
{
	u32 val;

	if (mdc_sys_reg == 0) {
		ge2d_log_err("read(%x), err iomap\n", reg);
		return -1;
	}

	val = readl(mdc_sys_reg + reg);

	ge2d_log_dbg("read(%x) = %x\n", reg, val);

	return val;
}

int mdc_sys_wait_status(u32 reg, u32 mask, u32 exp_val)
{
	ulong timeout = jiffies + (HZ / 10);
	u32 val;

	if (mdc_sys_reg == 0) {
		ge2d_log_err("wait(%x), err iomap\n", reg);
		return 0;
	}
	val = read_mdc_sys_reg(reg);
	while (!((val & mask) == exp_val)) {
		if (time_after(jiffies, timeout)) {
			ge2d_log_err("wait timeout, reg %x, val %x, mask %x\n",
				     reg, val, mask);
			return -EBUSY;
		}
		val = read_mdc_sys_reg(reg);
	}

	return 0;
}

bool ge2d_is_busy(void)
{
	int reg = GE2D_STATUS0, bit = 0;

	if (ge2d_meson_dev.chip_type >= MESON_CPU_MAJOR_ID_S7D &&
		ge2d_meson_dev.chip_type != MESON_CPU_MAJOR_ID_C4) {
		reg = GE2D_STATUS2;
		bit = 3;
	}
	if (ge2d_meson_dev.chip_type == MESON_CPU_MAJOR_ID_T6X) {
		if (read_mdc_sys_reg(MDC_AXI2_CHAN_STS) & 0xffff0000)
			return true;
	}
	if (ge2d_reg_read(reg) & BIT(bit))
		return true;
	else
		return false;
}

static inline int work_queue_no_space(struct ge2d_context_s *queue)
{
	return list_empty(&queue->free_queue);
}

static void ge2d_dump_cmd(struct ge2d_cmd_s *cfg)
{
	ge2d_log_info("src1_x_start=%d,src1_y_start=%d\n",
		      cfg->src1_x_start, cfg->src1_y_start);
	ge2d_log_info("src1_x_end=%d,src1_y_end=%d\n",
		      cfg->src1_x_end, cfg->src1_y_end);
	ge2d_log_info("src1_x_rev=%d,src1_y_rev=%d\n",
		      cfg->src1_x_rev, cfg->src1_y_rev);
	ge2d_log_info("src1_fill_color_en=%d\n",
		      cfg->src1_fill_color_en);

	ge2d_log_info("src2_x_start=%d,src2_y_start=%d\n",
		      cfg->src2_x_start, cfg->src2_y_start);
	ge2d_log_info("src2_x_end=%d,src2_y_end=%d\n",
		      cfg->src2_x_end, cfg->src2_y_end);
	ge2d_log_info("src2_x_rev=%d,src2_y_rev=%d\n",
		      cfg->src2_x_rev, cfg->src2_y_rev);
	ge2d_log_info("src2_fill_color_en=%d\n",
		      cfg->src2_fill_color_en);

	ge2d_log_info("dst_x_start=%d,dst_y_start=%d\n",
		      cfg->dst_x_start, cfg->dst_y_start);
	ge2d_log_info("dst_x_end=%d,dst_y_end=%d\n",
		      cfg->dst_x_end, cfg->dst_y_end);
	ge2d_log_info("dst_x_rev=%d,dst_y_rev=%d\n",
		      cfg->dst_x_rev, cfg->dst_y_rev);
	ge2d_log_info("dst_xy_swap=%d\n",
		      cfg->dst_xy_swap);

	ge2d_log_info("color_blend_mode=0x%x\n",
		      cfg->color_blend_mode);
	ge2d_log_info("color_src_blend_factor=0x%x\n",
		      cfg->color_src_blend_factor);
	ge2d_log_info("color_dst_blend_factor=0x%x\n",
		      cfg->color_dst_blend_factor);
	ge2d_log_info("color_logic_op=0x%x\n",
		      cfg->color_logic_op);
	ge2d_log_info("alpha_blend_mode=0x%x\n",
		      cfg->alpha_blend_mode);
	ge2d_log_info("alpha_src_blend_factor=0x%x\n",
		      cfg->alpha_src_blend_factor);
	ge2d_log_info("alpha_src_blend_factor=0x%x\n",
		      cfg->alpha_dst_blend_factor);
	ge2d_log_info("alpha_logic_op=0x%x\n",
		      cfg->alpha_logic_op);

	ge2d_log_info("sc_prehsc_en=%d\n", cfg->sc_prehsc_en);
	ge2d_log_info("sc_prevsc_en=%d\n", cfg->sc_prevsc_en);
	ge2d_log_info("sc_hsc_en=%d\n", cfg->sc_hsc_en);
	ge2d_log_info("sc_vsc_en=%d\n", cfg->sc_vsc_en);
	ge2d_log_info("vsc_phase_step=%d\n", cfg->vsc_phase_step);
	ge2d_log_info("vsc_phase_slope=%d\n", cfg->vsc_phase_slope);
	ge2d_log_info("vsc_rpt_l0_num=%d\n", cfg->vsc_rpt_l0_num);
	ge2d_log_info("vsc_ini_phase=%d\n", cfg->vsc_ini_phase);
	ge2d_log_info("hsc_phase_step=%d\n", cfg->hsc_phase_step);
	ge2d_log_info("hsc_phase_slope=%d\n", cfg->hsc_phase_slope);
	ge2d_log_info("hsc_rpt_p0_num=%d\n", cfg->hsc_rpt_p0_num);
	ge2d_log_info("hsc_ini_phase=%d\n", cfg->hsc_ini_phase);
	ge2d_log_info("hsc_div_en=%d\n", cfg->hsc_div_en);
	ge2d_log_info("hsc_div_length=%d\n", cfg->hsc_div_length);
	ge2d_log_info("hsc_adv_num=%d\n", cfg->hsc_adv_num);
	ge2d_log_info("hsc_adv_phase=%d\n", cfg->hsc_adv_phase);
	ge2d_log_info("src1_cmult_asel=%d\n", cfg->src1_cmult_asel);
	ge2d_log_info("src2_cmult_asel=%d\n", cfg->src2_cmult_asel);

	ge2d_log_info("GE2D_STATUS0=0x%x\n", ge2d_reg_read(GE2D_STATUS0));
	ge2d_log_info("GE2D_STATUS1=0x%x\n", ge2d_reg_read(GE2D_STATUS1));
	ge2d_log_info("GE2D_STATUS2=0x%x\n", ge2d_reg_read(GE2D_STATUS2));

	if (ge2d_meson_dev.cmd_queue_mode)
		ge2d_log_info("frame:%d residual in the buffer\n",
			      ge2d_reg_read(GE2D_AXI2DMA_STATUS));

	dump_ge2d_regs();
	if (ge2d_meson_dev.chip_type == MESON_CPU_MAJOR_ID_T6X) {
		ge2d_log_info("MDC_AXI0_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI0_CHAN_STS));
		ge2d_log_info("MDC_AXI1_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI1_CHAN_STS));
		ge2d_log_info("MDC_AXI2_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI2_CHAN_STS));
		ge2d_log_info("MDC_AXI3_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI3_CHAN_STS));
		ge2d_log_info("MDC_AXI4_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI4_CHAN_STS));
		ge2d_log_info("MDC_AXI5_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI5_CHAN_STS));
		ge2d_log_info("MDC_AXI6_CHAN_STS=0x%x\n", read_mdc_sys_reg(MDC_AXI6_CHAN_STS));
	}
}

static void ge2d_set_canvas(struct ge2d_config_s *cfg)
{
	int i, index;
	int index_src = 0, index_src2 = 0, index_dst = 0;
	int canvas_set = 0;

	index = ALLOC_CANVAS_INDEX;
	for (i = 0; i < MAX_PLANE; i++) {
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
		/* fix RTL issue in SC2,
		 * if first plane canvas index >= 0x80,
		 * use ge2d reserved canvas to replace.
		 */
		if (i == 0 && (cfg->src1_data.canaddr & 0xff) >= 0x80 &&
		    ge2d_meson_dev.chip_type == MESON_CPU_MAJOR_ID_SC2 &&
		    !cfg->src_canvas_cfg[i].canvas_used) {
			struct canvas_s canvas = {0};

			canvas_read(cfg->src1_data.canaddr & 0xff, &canvas);
			cfg->src1_data.canaddr &= ~0xff;
			cfg->src1_data.canaddr |= index;

			canvas_config_ex(index++,
				      canvas.addr,
				      canvas.width,
				      canvas.height,
				      canvas.wrap,
				      canvas.blkmode,
				      canvas.endian);
		}
#endif

		if (cfg->src_canvas_cfg[i].canvas_used) {
			index_src |= index << (8 * i);
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
			canvas_config(index++,
				      cfg->src_canvas_cfg[i].phys_addr,
				      cfg->src_canvas_cfg[i].stride,
				      cfg->src_canvas_cfg[i].height,
				      CANVAS_ADDR_NOWRAP,
				      CANVAS_BLKMODE_LINEAR);
#endif
			cfg->src_canvas_cfg[i].canvas_used = 0;
			ge2d_log_dbg("src canvas: addr(%lx),stride(%d),height(%d)",
				     cfg->src_canvas_cfg[i].phys_addr,
				     cfg->src_canvas_cfg[i].stride,
				     cfg->src_canvas_cfg[i].height);
			canvas_set = 1;
		}
	}
	if (canvas_set) {
		cfg->src1_data.canaddr = index_src;
		ge2d_log_dbg("src canvas_index:%x\n", index_src);
		canvas_set = 0;
	}
	for (i = 0; i < MAX_PLANE; i++) {
		if (cfg->src2_canvas_cfg[i].canvas_used) {
			index_src2 |= index << (8 * i);
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
			canvas_config(index++,
				      cfg->src2_canvas_cfg[i].phys_addr,
				      cfg->src2_canvas_cfg[i].stride,
				      cfg->src2_canvas_cfg[i].height,
				      CANVAS_ADDR_NOWRAP,
				      CANVAS_BLKMODE_LINEAR);
#endif
			cfg->src2_canvas_cfg[i].canvas_used = 0;
			ge2d_log_dbg("src2 canvas: addr(%lx),stride(%d),height(%d)",
				     cfg->src2_canvas_cfg[i].phys_addr,
				     cfg->src2_canvas_cfg[i].stride,
				     cfg->src2_canvas_cfg[i].height);
			canvas_set = 1;
		}
	}
	if (canvas_set) {
		cfg->src2_dst_data.src2_canaddr = index_src2;
		ge2d_log_dbg("src2 canvas_index:%x\n", index_src2);
		canvas_set = 0;
	}

	for (i = 0; i < MAX_PLANE; i++) {
		if (cfg->dst_canvas_cfg[i].canvas_used) {
			index_dst |= index << (8 * i);
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
			canvas_config(index++,
				      cfg->dst_canvas_cfg[i].phys_addr,
				      cfg->dst_canvas_cfg[i].stride,
				      cfg->dst_canvas_cfg[i].height,
				      CANVAS_ADDR_NOWRAP,
				      CANVAS_BLKMODE_LINEAR);
#endif
			cfg->dst_canvas_cfg[i].canvas_used = 0;
			ge2d_log_dbg("dst canvas: addr(%lx),stride(%d),height(%d)",
				     cfg->dst_canvas_cfg[i].phys_addr,
				     cfg->dst_canvas_cfg[i].stride,
				     cfg->dst_canvas_cfg[i].height);
			canvas_set = 1;
		}
	}
	if (canvas_set) {
		cfg->src2_dst_data.dst_canaddr = index_dst;
		ge2d_log_dbg("dst canvas_index:%x\n", index_dst);
	}
}

static void ge2d_update_matrix(struct ge2d_queue_item_s *pitem)
{
	unsigned int format_src, format_src2, format_dst;
	struct ge2d_cmd_s *cmd;
	struct ge2d_config_s *config;
	struct ge2d_dp_gen_s *dp_gen_cfg;

	cmd = &pitem->cmd;
	config = &pitem->config;
	dp_gen_cfg = &config->dp_gen;

	format_src = config->src1_data.format_all;
	format_src2 = config->src2_dst_data.src2_format_all;
	format_dst = config->src2_dst_data.dst_format_all;

	/* dst signed mode */
	if (ge2d_meson_dev.dst_sign_mode &&
	    (format_dst & GE2D_EXT_MASK) == GE2D_DST_SIGN_MDOE)
		dp_gen_cfg->dst_signed_mode = 1;
	else
		dp_gen_cfg->dst_signed_mode = 0;

	if (ge2d_meson_dev.adv_matrix && cmd->cmd_op == IS_BLEND) {
		/* in blend case
		 * src & src2 should be transform to RGB first for ALU
		 * if output is YUV, dst matrix will be used
		 */
		if (format_src & GE2D_FORMAT_YUV) {
			/* src1: yuv2rgb */
			dp_gen_cfg->use_matrix_default =
				(format_src & GE2D_FORMAT_FULL_RANGE) ?
				MATRIX_FULL_RANGE_YCC_TO_RGB :
				MATRIX_YCC_TO_RGB;
			dp_gen_cfg->conv_matrix_en = 1;
		} else {
			dp_gen_cfg->use_matrix_default = 0;
			dp_gen_cfg->conv_matrix_en = 0;
		}

		if (format_src2 & GE2D_FORMAT_YUV) {
			/* src2: yuv2rgb */
			dp_gen_cfg->use_matrix_default_src2 =
				(format_src2 & GE2D_FORMAT_FULL_RANGE) ?
				MATRIX_FULL_RANGE_YCC_TO_RGB :
				MATRIX_YCC_TO_RGB;
			dp_gen_cfg->conv_matrix_en_src2 = 1;
		} else {
			dp_gen_cfg->use_matrix_default_src2 = 0;
			dp_gen_cfg->conv_matrix_en_src2 = 0;
		}

		if (format_dst & GE2D_FORMAT_YUV) {
			/* dst: rgb2yuv */
			dp_gen_cfg->use_matrix_default_dst =
				(format_dst & GE2D_FORMAT_FULL_RANGE) ?
				MATRIX_RGB_TO_FULL_RANGE_YCC :
				MATRIX_RGB_TO_YCC;
			dp_gen_cfg->use_matrix_default_dst |=
				((format_dst & GE2D_FORMAT_BT_STANDARD) ?
					MATRIX_BT_709 :
					MATRIX_BT_601);
			dp_gen_cfg->conv_matrix_en_dst = 1;
		} else {
			dp_gen_cfg->use_matrix_default_dst = 0;
			dp_gen_cfg->conv_matrix_en_dst = 0;
		}
	} else {
		/* not blend case, disable src2 matrix,
		 * use src matrix to convert format.
		 *
		 * if dst_sign_mode is supported and used,
		 * use dst matrix to convert to signed output,
		 * else disable dst matrix.
		 */
		dp_gen_cfg->use_matrix_default_src2 = 0;
		dp_gen_cfg->conv_matrix_en_src2 = 0;

		if (ge2d_meson_dev.dst_sign_mode &&
		    dp_gen_cfg->dst_signed_mode) {
			dp_gen_cfg->use_matrix_default_dst = MATRIX_SIGNED;
			dp_gen_cfg->conv_matrix_en_dst = 1;
		} else {
			dp_gen_cfg->use_matrix_default_dst = 0;
			dp_gen_cfg->conv_matrix_en_dst = 0;
		}

		/* if customized matrix is used
		 * skip internal matrix params, use external directly
		 */
		if ((format_src & GE2D_MATRIX_CUSTOM) ||
		    (format_dst & GE2D_MATRIX_CUSTOM)) {
			dp_gen_cfg->use_matrix_default = MATRIX_CUSTOM;
			dp_gen_cfg->conv_matrix_en = 1;
			return;
		}

		/* in fillrect case, disable src matrix
		 */
		if (cmd->cmd_op == IS_FILLRECT) {
			dp_gen_cfg->use_matrix_default = 0;
			dp_gen_cfg->conv_matrix_en = 0;
			return;
		}
		if ((format_src & GE2D_FORMAT_YUV) &&
		    ((format_dst & GE2D_FORMAT_YUV) == 0)) {
			/* src1: yuv2rgb */
			dp_gen_cfg->use_matrix_default =
				(format_src & GE2D_FORMAT_FULL_RANGE) ?
				MATRIX_FULL_RANGE_YCC_TO_RGB :
				MATRIX_YCC_TO_RGB;
			dp_gen_cfg->conv_matrix_en = 1;
		} else if (((format_src & GE2D_FORMAT_YUV) == 0) &&
			   (format_dst & GE2D_FORMAT_YUV)) {
			/* src1: rgb2yuv */
			dp_gen_cfg->use_matrix_default =
				(format_dst & GE2D_FORMAT_FULL_RANGE) ?
				MATRIX_RGB_TO_FULL_RANGE_YCC :
				MATRIX_RGB_TO_YCC;
			dp_gen_cfg->use_matrix_default |=
				((format_dst & GE2D_FORMAT_BT_STANDARD) ?
					MATRIX_BT_709 :
					MATRIX_BT_601);
			dp_gen_cfg->conv_matrix_en = 1;
		} else {
			dp_gen_cfg->use_matrix_default = 0;
			dp_gen_cfg->conv_matrix_en = 0;
		}
	}
}

static int is_cmd_queue(struct ge2d_queue_item_s *pitem)
{
	return pitem->flag.cmd_queue_mode;
}

static int is_cmd_queue_last_item(struct ge2d_queue_item_s *pitem)
{
	return pitem->flag.cmd_queue_last_item;
}

static int is_cmd_item_ready(struct ge2d_queue_item_s *pitem)
{
	return pitem->flag.cmd_queue_ready;
}

static void ge2d_process_cmd(struct ge2d_queue_item_s *pitem,
			     unsigned int reg_mask)
{
	struct ge2d_config_s *cfg;
	unsigned int mask = 0x1;
	unsigned int is_queue_item = is_queue(reg_mask);
	unsigned int queue_item_index = queue_index(reg_mask);

	/* do power on/off or hw cmd queue, all setting should be updated */
	if (ge2d_meson_dev.has_self_pwr || ge2d_meson_dev.cmd_queue_mode)
		pitem->config.update_flag = UPDATE_ALL;

	if (is_queue_item)
		init_cmd_queue_buf(queue_item_index);

	cfg = &pitem->config;

	ge2d_set_canvas(cfg);

	while (cfg->update_flag && mask <= UPDATE_SCALE_COEF) {
		/* we do not change */
		switch (cfg->update_flag & mask) {
		case UPDATE_SRC_DATA:
			ge2d_set_src1_data(&cfg->src1_data, reg_mask);
			break;
		case UPDATE_SRC_GEN:
			ge2d_set_src1_gen(&cfg->src1_gen, reg_mask);
			break;
		case UPDATE_DST_DATA:
			ge2d_set_src2_dst_data(&cfg->src2_dst_data, reg_mask);
			break;
		case UPDATE_DST_GEN:
			ge2d_set_src2_dst_gen(&cfg->src2_dst_gen,
					      &pitem->cmd, reg_mask);
			break;
		case UPDATE_DP_GEN:
			ge2d_update_matrix(pitem);
			ge2d_set_dp_gen(cfg, reg_mask);
			break;
		case UPDATE_SCALE_COEF:
			ge2d_set_src1_scale_coef(cfg->v_scale_coef_type,
						 cfg->h_scale_coef_type,
						 0); /* 0: set coef hw reg directly */
			break;
		}

		cfg->update_flag &= ~mask;
		mask = mask << 1;
	}

	pitem->cmd.hang_flag = 1;
	ge2d_set_cmd(&pitem->cmd, reg_mask);/* set START_FLAG in this func. */

	if (is_queue_item) {
		adjust_cmd_queue_buf(queue_item_index);
		/* disable irq when not the last one */
		switch_cmd_queue_irq(queue_item_index, 0);
	}
}

static struct list_head *ge2d_process_cmd_queue(struct ge2d_context_s *wq,
				  struct ge2d_queue_item_s *pitem)
{
	struct ge2d_queue_item_s *pitem_entry, *tmp;
	union ge2d_reg_bit_u convert = {.val = 0,};
	int queue_index = 0, i;
	struct list_head *ret = NULL;

	convert.reg_bit.is_queue = 1;

	/*coverity[null_field] pitem is a valid list entry, macro expansion misjudged*/
	list_for_each_entry_safe(pitem_entry, tmp, pitem->list.prev, list) {
		convert.reg_bit.queue_index = ++queue_index;
		ge2d_process_cmd(pitem_entry, convert.val);

		if (is_cmd_queue_last_item(pitem_entry)) {
			ret = &pitem_entry->list;
			goto start_process;
		}

		/* recycle the item to free_queue */
		spin_lock(&wq->lock);
		list_del(&pitem_entry->list);
		spin_unlock(&wq->lock);

		kfree(pitem_entry);
	}

start_process:
	/* enable irq for last item */
	switch_cmd_queue_irq(queue_index, 1);

	if ((ge2d_log_level & GE2D_LOG_DUMP_CMD_QUEUE_REGS) &&
	    ge2d_meson_dev.cmd_queue_mode) {
		for (i = 1; i <= queue_index; i++)
			dump_cmd_queue_regs(i);
	}

	/* start hardware process */
	start_cmd_queue_process(queue_index);

	return ret;
}

/* the last item ready means the whole cmd queue is ready */
static int is_cmd_queue_ready(struct ge2d_queue_item_s *pitem)
{
	struct ge2d_queue_item_s *pitem_entry;
	struct list_head head = {.next = &pitem->list, };

	/*coverity[null_field] head is initialized from pitem, macro expansion misjudged*/
	list_for_each_entry(pitem_entry, &head, list) {
		if (is_cmd_queue_last_item(pitem_entry) &&
		    is_cmd_item_ready(pitem_entry))
			return 1;
	}

	return 0;
}

static void do_timeout(struct ge2d_queue_item_s *pitem)
{
	u32 val;

	ge2d_dump_cmd(&pitem->cmd);
	if (ge2d_meson_dev.cmd_queue_mode) {
		ge2d_dma_reset();
		backup_init_regs = 1;
	}
	if (ge2d_meson_dev.chip_type == MESON_CPU_MAJOR_ID_T6X) {
		/* 1. Disable GE2D request enable in MDC.
		 * 2. Continue checking whether MDC_AXI2_CHAN_STS is all zeros
		 *    (loop until zero, and print a message if the retry limit is exceeded).
		 * 3. Perform a GE2D soft reset.
		 * 4. Re-enable GE2D request enable in MDC.
		 */
		val = read_mdc_sys_reg(MDC_CHAN_REQ_CTRL);
		val &= ~(1 << 2);   // bit2 set 0
		write_mdc_sys_reg(MDC_CHAN_REQ_CTRL, val);
		if (!mdc_sys_wait_status(MDC_AXI2_CHAN_STS, 0xffff0000, 0)) {
			ge2d_soft_rst();
			ge2d_pre_init();
		}
		val = read_mdc_sys_reg(MDC_CHAN_REQ_CTRL);
		val |= (1 << 2);   // bit2 set 1
		write_mdc_sys_reg(MDC_CHAN_REQ_CTRL, val);
	} else {
		ge2d_soft_rst();
		ge2d_pre_init();
	}
}

static void assign_tee_params(struct ge2d_queue_item_s *item,
			      struct ge2d_tee_queue_item_s *tee_pitem)
{
	struct ge2d_tee_config_s *tconfig;
	struct ge2d_config_s *config;
	int i;

	BUILD_BUG_ON(offsetofend(struct ge2d_cmd_s, alpha_logic_op) !=
		     offsetofend(struct ge2d_tee_cmd_s, alpha_logic_op));
	memcpy(&tee_pitem->cmd, &item->cmd,
	       offsetofend(struct ge2d_tee_cmd_s, alpha_logic_op));
	tee_pitem->cmd.cmd_op = item->cmd.cmd_op;

	tconfig = &tee_pitem->config;
	config = &item->config;
	/* src1_data */
	BUILD_BUG_ON(offsetofend(struct ge2d_src1_data_s, format_all) !=
		     offsetofend(struct ge2d_tee_src1_data_s, format_all));
	memcpy(&tconfig->src1_data, &config->src1_data,
	       offsetofend(struct ge2d_tee_src1_data_s, format_all));
	for (i = 0; i < MAX_PLANE; i++)
		tconfig->src1_data.phy_addr[i] = config->src1_data.phy_addr[i];
	memcpy(tconfig->src1_data.stride, &config->src1_data.stride,
	       sizeof(unsigned int) * MAX_PLANE);
	memcpy(tconfig->src1_data.stride_mode, &config->src1_data.stride_mode,
	       sizeof(unsigned int) * MAX_PLANE);
	/* src1_gen */
	memcpy(&tconfig->src1_gen, &config->src1_gen, sizeof(struct ge2d_src1_gen_s));
	/* src2_dst_data */
	BUILD_BUG_ON(offsetofend(struct ge2d_src2_dst_data_s, dst2_enable) !=
		     offsetofend(struct ge2d_tee_src2_dst_data_s, dst2_enable));
	memcpy(&tconfig->src2_dst_data, &config->src2_dst_data,
	       offsetofend(struct ge2d_tee_src2_dst_data_s, dst2_enable));
	for (i = 0; i < MAX_PLANE; i++)
		tconfig->src2_dst_data.src2_phyaddr[i] = config->src2_dst_data.src2_phyaddr[i];
	memcpy(tconfig->src2_dst_data.src2_stride, &config->src2_dst_data.src2_stride,
	       sizeof(unsigned int) * MAX_PLANE);
	memcpy(tconfig->src2_dst_data.src2_stride_mode, &config->src2_dst_data.src2_stride_mode,
	       sizeof(unsigned int) * MAX_PLANE);
	for (i = 0; i < MAX_PLANE; i++)
		tconfig->src2_dst_data.dst_phyaddr[i] = config->src2_dst_data.dst_phyaddr[i];
	memcpy(tconfig->src2_dst_data.dst_stride, &config->src2_dst_data.dst_stride,
	       sizeof(unsigned int) * MAX_PLANE);
	memcpy(tconfig->src2_dst_data.dst_stride_mode, &config->src2_dst_data.dst_stride_mode,
	       sizeof(unsigned int) * MAX_PLANE);
	tconfig->src2_dst_data.dst_rpt = config->src2_dst_data.dst_rpt;
	tconfig->src2_dst_data.dst_swap64bit = config->src2_dst_data.dst_swap64bit;
	/* src2_dst_gen */
	memcpy(&tconfig->src2_dst_gen, &config->src2_dst_gen, sizeof(struct ge2d_src2_dst_gen_s));
	/* dp_gen */
	memcpy(&tconfig->dp_gen, &config->dp_gen, sizeof(struct ge2d_dp_gen_s));
	/* others */
	tconfig->v_scale_coef_type = config->v_scale_coef_type;
	tconfig->h_scale_coef_type = config->h_scale_coef_type;
	tconfig->update_flag = config->update_flag;
	tconfig->matrix_custom = config->matrix_custom;
}

static void callback_processs(struct ge2d_context_s *context,
			      struct ge2d_tee_queue_item_s *param)
{
	ulong phys_addr = 0;
	unsigned int buf_size, uv_size;
	struct ge2d_src2_dst_data_s *dst_cfg = NULL;
	unsigned long dst_phyaddr[MAX_PLANE];
	unsigned int dst_stride[MAX_PLANE];
	unsigned int dst_stride_mode[MAX_PLANE];
	unsigned int dst_height[MAX_PLANE];
	unsigned int x_yc_ratio = 0, y_yc_ratio = 0, sep_en = 0;

	if (!context || !param) {
		ge2d_log_err("enhanced secure process, context:%p, param:%p\n",
			     context, param);
		return;
	}
	if (!context->callback) {
		ge2d_log_err("enhanced secure process, callback is NULL\n");
		return;
	}

	dst_cfg = ge2d_wq_get_dst_data(context);
	phys_addr = dst_cfg->dst_phyaddr[0];
	if (dst_cfg->dst_canaddr) {
		get_canvas_info(dst_cfg->dst_canaddr, dst_phyaddr,
				dst_stride, dst_stride_mode, dst_height);
		buf_size = dst_stride[0] * dst_height[0];
	} else {
		buf_size = dst_cfg->dst_stride[0] * dst_cfg->dst_height[0];
	}

	if ((dst_cfg->dst_format_all & GE2D_FORMAT_YUV)) {
		uv_size = buf_size;
		sep_en  = (dst_cfg->dst_format_all >> 2) & 1;
		x_yc_ratio  = (dst_cfg->dst_format_all >> 1) & 1;
		y_yc_ratio  = (dst_cfg->dst_format_all >> 0) & 1;
		if (sep_en) {
			if (x_yc_ratio)
				uv_size /= 2;
			if (y_yc_ratio)
				uv_size /= 2;
			buf_size += uv_size * 2;
		}
	}

	ge2d_log_dbg("enhanced secure process, phys_addr:0x%lx buf_size:%d",
		     phys_addr, buf_size);
	context->callback(param, sizeof(struct ge2d_tee_queue_item_s),
			  phys_addr, buf_size);
}

static int ge2d_process_work_queue(struct ge2d_context_s *wq)
{
	struct ge2d_queue_item_s *pitem;
	struct list_head  *head, *pos;
	int ret = 0;
	unsigned int block_mode;
	int timeout = 0, cmd_queue_mode, residual_cnt0, residual_cnt1;
	struct ge2d_tee_queue_item_s tee_pitem;

	if (!wq) {
		ge2d_log_err("wq is null\n");
		return ret;
	}
	head = &wq->work_queue;

	if (wq->ge2d_request_exit)
		goto exit;
	/*coverity[null_field] head is a valid list head, macro expansion misjudged*/
	pos = head->next;
	if (pos != head) { /* current work queue not empty. */
		if (wq != ge2d_manager.last_wq) { /* maybe */
			/* modify the first item . */
			pitem = (struct ge2d_queue_item_s *)pos;
			if (pitem) {
				pitem->config.update_flag = UPDATE_ALL;
			} else {
				ge2d_log_err("can't get pitem\n");
				ret = -1;
				goto  exit;
			}
		} else {
			/* modify the first item . */
			pitem = (struct ge2d_queue_item_s *)pos;
		}
	} else {
		ret = -1;
		goto  exit;
	}

	do {
		/* process a cmd or a cmd queue */
		/*coverity[null_field] pitem is a valid list entry from work queue*/
		pitem->time_start_process = ktime_get();
		cmd_queue_mode = is_cmd_queue(pitem);
		if (cmd_queue_mode && is_cmd_queue_ready(pitem)) {
			pos = ge2d_process_cmd_queue(wq, pitem);
			if (!pos)
				break;
			pitem = (struct ge2d_queue_item_s *)pos;
		} else {
			if (wq->config.mem_sec == AML_GE2D_SEC_ENHANCED) {
				assign_tee_params(pitem, &tee_pitem);
				callback_processs(wq, &tee_pitem);
			} else {
				ge2d_process_cmd(pitem, 0);
			}
		}
		/* remove item */
		block_mode = pitem->cmd.wait_done_flag;
		ge2d_log_dbg("block_mode:%d\n", block_mode);
		/* spin_lock(&wq->lock); */
		/* pos=pos->next; */
		/* list_move_tail(&pitem->list,&wq->free_queue); */
		/* spin_unlock(&wq->lock); */

		if (wq->config.mem_sec != AML_GE2D_SEC_ENHANCED) {
			if (!cmd_queue_mode) {
				while (ge2d_is_busy()) {
					timeout = wait_event_interruptible_timeout
						(ge2d_manager.event.cmd_complete,
						 !ge2d_is_busy(),
						 msecs_to_jiffies(1000));
					if (timeout == 0) {
						ge2d_log_err("ge2d timeout!!!\n");
						do_timeout(pitem);
						break;
					}
				}
			} else {
				while (!ge2d_queue_empty()) {
					residual_cnt0 = ge2d_queue_cnt();
					/* timeout value is checked below */
					// coverity[check_return:SUPPRESS]
					timeout = wait_event_interruptible_timeout
						(ge2d_manager.event.cmd_complete,
						 ge2d_queue_empty(),
						 msecs_to_jiffies(1000));
					residual_cnt1 = ge2d_queue_cnt();
					if (timeout == 0 &&
					    residual_cnt0 == residual_cnt1 &&
					    residual_cnt0 != 0) {
						ge2d_log_err("ge2d timeout!!!\n");
						do_timeout(pitem);
						break;
					}
				}
			}
		}
		if (ge2d_dump_reg_enable & GE2D_DUMP_REG) /* for debugging */
			ge2d_dump_cmd(&pitem->cmd);
		pitem->time_process_done = ktime_get();
		if (ge2d_log_level) {
			ktime_t diff_time;
			int time_ms_1 = 0, time_ms_2 = 0;

			diff_time = ktime_sub(pitem->time_start_process, pitem->time_add_queue);
			time_ms_1 = ktime_to_ms(diff_time);
			diff_time = ktime_sub(pitem->time_process_done, pitem->time_start_process);
			time_ms_2 = ktime_to_ms(diff_time);
			ge2d_log_dbg("item:%p ge2d process time (%d + %d)ms\n",
				pitem, time_ms_1, time_ms_2);
		}
		if (cmd_queue_mode)
			stop_cmd_queue_process();

		spin_lock(&wq->lock);
		/*coverity[null_field] pos is a valid list entry from work queue*/
		pos = pos->next;
		list_move_tail(&pitem->list, &wq->free_queue);
		spin_unlock(&wq->lock);
		/* if block mode (cmd) */
		if (block_mode) {
			pitem->cmd.wait_done_flag = 0;
			wake_up_interruptible(&wq->cmd_complete);
		}
		pitem = (struct ge2d_queue_item_s *)pos;
	} while (pos != head);

	ge2d_manager.last_wq = wq;
exit:
	mutex_lock(&ge2d_manager.event.destroy_lock);
	if (wq && wq->ge2d_request_exit)
		complete(&ge2d_manager.event.process_complete);
	if (wq)
		wq->ge2d_state = GE2D_STATE_IDLE;
	mutex_unlock(&ge2d_manager.event.destroy_lock);

	return ret;
}

static irqreturn_t ge2d_wq_handle(int irq_number, void *para)
{
	wake_up(&ge2d_manager.event.cmd_complete);
	return IRQ_HANDLED;
}

static void update_canvas_cfg(struct ge2d_canvas_cfg_s *canvas_cfg,
			    unsigned long phys_addr,
			    unsigned int stride,
			    unsigned int height)
{
	canvas_cfg->canvas_used = 1;
	canvas_cfg->phys_addr = phys_addr;
	canvas_cfg->stride = stride;
	canvas_cfg->height = height;
}

struct ge2d_canvas_cfg_s *ge2d_wq_get_canvas_cfg(struct ge2d_context_s *wq,
						 unsigned int data_type,
						 unsigned int plane_id)
{
	struct ge2d_canvas_cfg_s *canvas_cfg = NULL;

	switch (data_type) {
	case AML_GE2D_SRC:
		canvas_cfg = &wq->config.src_canvas_cfg[plane_id];
		break;
	case AML_GE2D_SRC2:
		canvas_cfg = &wq->config.src2_canvas_cfg[plane_id];
		break;
	case AML_GE2D_DST:
		canvas_cfg = &wq->config.dst_canvas_cfg[plane_id];
		break;
	default:
		ge2d_log_err("%s, wrong data_type\n", __func__);
		break;
	}
	return canvas_cfg;
}

struct ge2d_dma_cfg_s *ge2d_wq_get_dma_cfg(struct ge2d_context_s *wq,
					   unsigned int data_type,
					   unsigned int plane_id)
{
	struct ge2d_dma_cfg_s *dma_cfg = NULL;

	switch (data_type) {
	case AML_GE2D_SRC:
		dma_cfg = &wq->config.src_dma_cfg[plane_id];
		break;
	case AML_GE2D_SRC2:
		dma_cfg = &wq->config.src2_dma_cfg[plane_id];
		break;
	case AML_GE2D_DST:
		dma_cfg = &wq->config.dst_dma_cfg[plane_id];
		break;
	default:
		ge2d_log_err("%s, wrong data_type\n", __func__);
		break;
	}

	return dma_cfg;
}

struct ge2d_src1_data_s *ge2d_wq_get_src_data(struct ge2d_context_s *wq)
{
	return &wq->config.src1_data;
}

struct ge2d_src1_gen_s *ge2d_wq_get_src_gen(struct ge2d_context_s *wq)
{
	return &wq->config.src1_gen;
}

struct ge2d_src2_dst_data_s *ge2d_wq_get_dst_data(struct ge2d_context_s *wq)
{
	return &wq->config.src2_dst_data;
}

struct ge2d_src2_dst_gen_s *ge2d_wq_get_dst_gen(struct ge2d_context_s *wq)
{
	return &wq->config.src2_dst_gen;
}

struct ge2d_dp_gen_s *ge2d_wq_get_dp_gen(struct ge2d_context_s *wq)
{
	return &wq->config.dp_gen;
}

struct ge2d_cmd_s *ge2d_wq_get_cmd(struct ge2d_context_s *wq)
{
	return &wq->cmd;
}

void ge2d_wq_set_scale_coef(struct ge2d_context_s *wq,
			    unsigned int v_scale_coef_type,
			    unsigned int h_scale_coef_type)
{
	if (wq) {
		wq->config.v_scale_coef_type = v_scale_coef_type;
		wq->config.h_scale_coef_type = h_scale_coef_type;
		wq->config.update_flag |= UPDATE_SCALE_COEF;
	}
}

int ge2d_wq_add_work(struct ge2d_context_s *wq, int enqueue)
{
	struct ge2d_queue_item_s  *pitem;
	unsigned int block = 0;

	ge2d_log_dbg("add new work @@%s:%d\n", __func__, __LINE__);
	if (work_queue_no_space(wq)) {
		pitem = kzalloc(sizeof(*pitem), GFP_KERNEL);
		if (!pitem)
			goto error;
		spin_lock(&wq->lock);
		list_add_tail(&pitem->list, &wq->free_queue);
		spin_unlock(&wq->lock);
	}

	pitem = list_entry(wq->free_queue.next, struct ge2d_queue_item_s, list);
	if (IS_ERR_OR_NULL(pitem)) {
		ge2d_log_err("@@%s:%d, failed\n", __func__, __LINE__);
		goto error;
	}

	memcpy(&pitem->cmd, &wq->cmd, sizeof(struct ge2d_cmd_s));
	memset(&wq->cmd, 0, sizeof(struct ge2d_cmd_s));
	memcpy(&pitem->config, &wq->config, sizeof(struct ge2d_config_s));
	wq->config.update_flag = 0; /* reset config set flag */
	if (enqueue)
		pitem->flag.cmd_queue_mode = 1;
	else
		pitem->flag.cmd_queue_mode = 0;

	block = pitem->cmd.wait_done_flag;

	pitem->time_add_queue = ktime_get();
	spin_lock(&wq->lock);
	list_move_tail(&pitem->list, &wq->work_queue);
	spin_unlock(&wq->lock);
	ge2d_log_dbg("add new work ok\n");

	if (!enqueue) {
		/* only read not need lock */
		if (ge2d_manager.event.cmd_in_com.done == 0)
			complete(&ge2d_manager.event.cmd_in_com);/* new cmd come in */
		/* add block mode   if() */
		if (block) {
			wait_event_interruptible(wq->cmd_complete,
						 pitem->cmd.wait_done_flag == 0);
			/* interruptible_sleep_on(&wq->cmd_complete); */
		}
	}

	return 0;
error:
	return -1;
}

int post_queue_to_process(struct ge2d_context_s *wq, int block)
{
	struct ge2d_queue_item_s *pitem;

	ge2d_log_dbg("post a queue, start\n");

	pitem = list_last_entry(&wq->work_queue, struct ge2d_queue_item_s, list);
	if (IS_ERR_OR_NULL(pitem))
		goto error;

	pitem->flag.cmd_queue_last_item = 1;
	pitem->flag.cmd_queue_ready = 1;

	if (block)
		pitem->cmd.wait_done_flag = 1;

	if (ge2d_manager.event.cmd_in_com.done == 0)
		complete(&ge2d_manager.event.cmd_in_com);/* new cmd come in */

	if (block) {
		wait_event_interruptible(wq->cmd_complete,
					 pitem->cmd.wait_done_flag == 0);
	}
	ge2d_log_dbg("post a queue, done\n");

	return 0;
error:
	return -1;
}

static inline
struct ge2d_context_s *get_next_work_queue(struct ge2d_manager_s *manager)
{
	struct ge2d_context_s *pcontext;

	spin_lock(&ge2d_manager.event.sem_lock);
	/*coverity[null_field] process_queue is a valid list head, macro expansion misjudged*/
	list_for_each_entry(pcontext, &manager->process_queue, list) {
		/* not lock maybe delay to next time. */
		if (!list_empty(&pcontext->work_queue)) {
			/* move head . */
			list_move(&manager->process_queue, &pcontext->list);
			pcontext->ge2d_state = GE2D_STATE_RUNNING;
			ge2d_manager.current_wq = pcontext;
			spin_unlock(&ge2d_manager.event.sem_lock);
			return pcontext;
		}
	}
	ge2d_manager.current_wq = NULL;
	spin_unlock(&ge2d_manager.event.sem_lock);
	return NULL;
}

static int ge2d_monitor_thread(void *data)
{
	int ret;
	struct ge2d_manager_s *manager = (struct ge2d_manager_s *)data;
	struct ge2d_context_s *wq;
	struct sched_param param = {.sched_priority = 2};

	ret = sched_setscheduler_nocheck(current, SCHED_FIFO, &param);
	if (ret) {
		ge2d_log_err("could not set realtime priority (%d)\n", ret);
		return -1;
	}
	ge2d_log_info("ge2d workqueue monitor start\n");
	/* setup current_wq here. */
	while (ge2d_manager.process_queue_state != GE2D_PROCESS_QUEUE_STOP) {
		ret = wait_for_completion_interruptible(&manager->event.cmd_in_com);
		if (ret)
			ge2d_log_dbg("monitor wait interrupted %d\n", ret);

		if (!(ge2d_dump_reg_enable & GE2D_NO_POWER_ON_OP))
			ge2d_pwr_config(true);
		while ((wq = get_next_work_queue(manager)) != NULL)
			ge2d_process_work_queue(wq);
		if (!(ge2d_dump_reg_enable & GE2D_NO_POWER_OFF_OP))
			ge2d_pwr_config(false);
	}
	ge2d_log_info("exit %s\n", __func__);
	return 0;
}

static int ge2d_start_monitor(void)
{
	int ret = 0;

	ge2d_log_dbg("ge2d start monitor\n");
	ge2d_manager.process_queue_state = GE2D_PROCESS_QUEUE_START;
	ge2d_manager.ge2d_thread = kthread_run(ge2d_monitor_thread,
					       &ge2d_manager,
					       "ge2d_monitor");
	if (IS_ERR_OR_NULL(ge2d_manager.ge2d_thread)) {
		ret = PTR_ERR(ge2d_manager.ge2d_thread);
		ge2d_log_err("ge2d failed to start kthread (%d)\n", ret);
	}
	return ret;
}

static int ge2d_stop_monitor(void)
{
	ge2d_log_info("stop ge2d monitor thread\n");
	if (ge2d_manager.ge2d_thread) {
		ge2d_manager.process_queue_state = GE2D_PROCESS_QUEUE_STOP;
		kthread_stop(ge2d_manager.ge2d_thread);
		ge2d_manager.ge2d_thread = NULL;
	}
	return  0;
}

static inline int bpp(unsigned int format)
{
	switch (format & GE2D_BPP_MASK) {
	case GE2D_BPP_8BIT:
		return 8;
	case GE2D_BPP_16BIT:
		return 16;
	case GE2D_BPP_24BIT:
		if ((GE2D_COLOR_MAP_NV21 == (format & GE2D_COLOR_MAP_NV21)) ||
		    (GE2D_COLOR_MAP_NV12 == (format & GE2D_COLOR_MAP_NV12)))
			return 8;
		else if (GE2D_COLOR_MAP_P010 == (format & GE2D_COLOR_MAP_P010))
			return 16;
		return 24;
	case GE2D_BPP_32BIT:
	default:
		return 32;
	}
}

static int build_ge2d_config(struct ge2d_context_s *context,
			     struct config_para_s *cfg,
			     struct src_dst_para_s *src,
			     struct src_dst_para_s *dst)
{
	struct ge2d_canvas_cfg_s *canvas_cfg = NULL;
	int i;

	if (src) {
		src->xres = cfg->src_planes[0].w;
		src->yres = cfg->src_planes[0].h;
		src->ge2d_color_index = cfg->src_format;
		src->bpp = bpp(cfg->src_format);

		for (i = 0; i < MAX_PLANE; i++) {
			if (cfg->src_planes[0].addr) {
				if (ge2d_meson_dev.canvas_status == 1) {
					if (i == 0) {
						src->canvas_index = 0;
						src->phy_addr[0] =
							cfg->src_planes[0].addr;
						src->stride[0] =
							cfg->src_planes[0].w *
							src->bpp / 8;
					} else {
						ge2d_log_info("not support src_planes>1\n");
					}
				} else if (ge2d_meson_dev.canvas_status == 2) {
					src->canvas_index = 0;
					src->phy_addr[i] =
						cfg->src_planes[i].addr;
					src->stride[i] =
						cfg->src_planes[i].w *
						src->bpp / 8;
				} else {
					src->canvas_index = 0;
					canvas_cfg = ge2d_wq_get_canvas_cfg
						(context, AML_GE2D_SRC, i);
					if (!canvas_cfg)
						return -1;
					update_canvas_cfg
						(canvas_cfg,
						 cfg->src_planes[i].addr,
						 cfg->src_planes[i].w *
						 src->bpp / 8,
						 cfg->src_planes[i].h);
				}
			}
		}
	}
	if (dst) {
		dst->xres = cfg->dst_planes[0].w;
		dst->yres = cfg->dst_planes[0].h;
		dst->ge2d_color_index = cfg->dst_format;
		dst->bpp = bpp(cfg->dst_format);

		for (i = 0; i < MAX_PLANE; i++) {
			if (cfg->dst_planes[i].addr) {
				if (ge2d_meson_dev.canvas_status == 1) {
					if (i == 0) {
						dst->canvas_index = 0;
						dst->phy_addr[0] =
							cfg->dst_planes[0].addr;
						dst->stride[0] =
							cfg->dst_planes[0].w *
							dst->bpp / 8;
					} else {
						ge2d_log_info("not support dst_planes>1\n");
					}
				} else if (ge2d_meson_dev.canvas_status == 2) {
					dst->canvas_index = 0;
					dst->phy_addr[i] =
						cfg->dst_planes[i].addr;
					dst->stride[i] =
						cfg->dst_planes[i].w *
						dst->bpp / 8;
				} else {
					dst->canvas_index = 0;
					canvas_cfg = ge2d_wq_get_canvas_cfg
						(context, AML_GE2D_DST, i);
					if (!canvas_cfg)
						return -1;
					update_canvas_cfg
						(canvas_cfg,
						 cfg->dst_planes[i].addr,
						 cfg->dst_planes[i].w *
						 dst->bpp / 8,
						 cfg->dst_planes[i].h);
				}
			}
		}
	}
	return 0;
}

static int setup_display_property(struct src_dst_para_s *src_dst, int index)
{
#define REG_OFFSET (0x20)
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
	struct canvas_s canvas = {0};
#endif
	u32 cs_width = 0, cs_height = 0;
#ifdef CONFIG_AMLOGIC_MEDIA_FB
	ulong cs_addr = 0;
	unsigned	int	data32;
	unsigned	int	bpp;
	unsigned int	block_mode[] = {2, 4, 8, 16, 16, 32, 0, 24,
					0, 0, 0, 0, 0, 0, 0, 0};
#endif

	src_dst->canvas_index = index;
	if (ge2d_meson_dev.canvas_status == 0) {
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
		canvas_read(index, &canvas);
		cs_width = canvas.width;
		cs_height = canvas.height;
#else
		cs_width = 0;
		cs_height = 0;
#endif
	}
	index = (index == OSD1_CANVAS_INDEX ? 0 : 1);
	ge2d_log_dbg("osd%d ", index);
#ifdef CONFIG_AMLOGIC_MEDIA_FB
	data32 = VSYNCOSD_RD_MPEG_REG(VIU_OSD1_BLK0_CFG_W0 +
				      REG_OFFSET * index);
	src_dst->canvas_index = (data32 >> 16) & 0xff;
	if (ge2d_meson_dev.canvas_status) {
		src_dst->canvas_index = 0;
		osd_get_info(index, &cs_addr, &cs_width, &cs_height);
		src_dst->phy_addr[0] = cs_addr;
		src_dst->stride[0] = cs_width;
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
	} else {
		canvas_read(src_dst->canvas_index, &canvas);
		cs_width = canvas.width;
		cs_height = canvas.height;
	}
#else
	}
#endif
	index = (data32 >> 8) & 0xf;
	bpp = block_mode[index]; /* OSD_BLK_MODE[8..11] */
	ge2d_log_dbg("%d bpp\n", bpp);

	if (bpp < 16)
		return -1;

	src_dst->bpp = bpp;
	src_dst->xres = cs_width / (bpp >> 3);
	src_dst->yres = cs_height;
	if (index == 3) { /* yuv422 32bit for two pixel. */
		src_dst->ge2d_color_index =	GE2D_FORMAT_S16_YUV422;
	} else { /* for block mode=4,5,7 */
		/* color mode [2..5] */
		index = bpp - 16 + ((data32 >> 2) & 0xf);
		index = bpp_type_lut[index]; /* get color mode */
		/* get matched ge2d color mode. */
		src_dst->ge2d_color_index = default_ge2d_color_lut[index];

		if (src_dst->xres <= 0 ||
		    src_dst->yres <= 0 ||
		    src_dst->ge2d_color_index == 0)
			return -2;
	}
#endif
	return 0;
}

int ge2d_set_clut_table(struct ge2d_context_s *context, unsigned long args)
{
	struct ge2d_clut8_t *clut8_table_t;
	void __user *argp = (void __user *)args;
	u32 *data;
	int ret;

	clut8_table_t = kmalloc(sizeof(*clut8_table_t), GFP_KERNEL);
	if (!clut8_table_t)
		return -ENOMEM;

	ret = copy_from_user(clut8_table_t, (struct ge2d_clut8_t *)argp,
				 sizeof(struct ge2d_clut8_t));
	if (ret) {
		ge2d_log_dbg("ge2d error: clut8_data, copy_from_user fail\n");
		kfree(clut8_table_t);
		return -EFAULT;
	}

	if (clut8_table_t->count > 0 && clut8_table_t->count <= 256) {
		/* memory is allocated only once when running here. */
		if (!context->config.clut8_table.data) {
			data = kcalloc(256, sizeof(u32), GFP_KERNEL);
			if (!data) {
				kfree(clut8_table_t);
				return -ENOMEM;
			}
			context->config.clut8_table.data = data;
		}
		memcpy(context->config.clut8_table.data,
		       clut8_table_t->data, clut8_table_t->count * sizeof(u32));
		context->config.clut8_table.count = clut8_table_t->count;
	} else {
		ge2d_log_dbg("ge2d error: clut8_count, out of range\n");
		kfree(clut8_table_t);
		return -EINVAL;
	}

	kfree(clut8_table_t);
	return 0;
}

int ge2d_antiflicker_enable(struct ge2d_context_s *context,
			    unsigned long enable)
{
	/*
	 * antiflicker used in cvbs mode, if antiflicker is enabled,
	 * it represent that we want this feature be enabled for all ge2d work
	 */
	struct ge2d_context_s *pcontext;

	spin_lock(&ge2d_manager.event.sem_lock);
	/*coverity[null_field] process_queue is a valid list head, macro expansion misjudged*/
	list_for_each_entry(pcontext, &ge2d_manager.process_queue, list) {
		ge2dgen_antiflicker(pcontext, enable);
	}
	spin_unlock(&ge2d_manager.event.sem_lock);

	return 0;
}

int ge2d_context_config(struct ge2d_context_s *context,
			struct config_para_s *ge2d_config)
{
	struct src_dst_para_s src, dst, tmp;
	int type = ge2d_config->src_dst_type;

	ge2d_log_dbg(" ge2d init\n");
	memset(&src, 0, sizeof(struct src_dst_para_s));
	memset(&dst, 0, sizeof(struct src_dst_para_s));
	/* setup src and dst */
	switch (type) {
	case OSD0_OSD0:
	case OSD0_OSD1:
	case OSD1_OSD0:
	case ALLOC_OSD0:
		if (setup_display_property(&src, OSD1_CANVAS_INDEX) < 0)
			return -1;
		break;
	default:
		break;
	}
	switch (type) {
	case OSD0_OSD1:
	case OSD1_OSD1:
	case OSD1_OSD0:
	case ALLOC_OSD1:
		if (setup_display_property(&dst, OSD2_CANVAS_INDEX) < 0)
			return -1;
		break;
	case ALLOC_ALLOC:
	default:
		break;
	}
	ge2d_log_dbg("OSD ge2d type %d\n", type);
	switch (type) {
	case OSD0_OSD0:
		dst = src;
		break;
	case OSD0_OSD1:
		break;
	case OSD1_OSD1:
		src = dst;
		break;
	case OSD1_OSD0:
		tmp = src;
		src = dst;
		dst = tmp;
		break;
	case ALLOC_OSD0:
		dst = src;
		build_ge2d_config(context, ge2d_config, &src, NULL);
		break;
	case ALLOC_OSD1:
		build_ge2d_config(context, ge2d_config, &src, NULL);
		break;
	case ALLOC_ALLOC:
		build_ge2d_config(context, ge2d_config, &src, &dst);
		break;
	}
	if (src.bpp < 16 || dst.bpp < 16)
		ge2d_log_dbg("src dst bpp type, src=%d,dst=%d\n",
			     src.bpp, dst.bpp);

	/* next will config regs */
	ge2d_log_dbg("ge2d src.xres %d src.yres %d, dst.xres %d dst.yres %d\n",
		     src.xres, src.yres, dst.xres, dst.yres);
	ge2d_log_dbg("src_format: 0x%x, dst_format: 0x%x\n",
		     src.ge2d_color_index, dst.ge2d_color_index);

	ge2dgen_src(context, src.canvas_index,
		    src.ge2d_color_index,
		    src.phy_addr,
		    src.stride);
	ge2dgen_src_clip(context,
			 0, 0, src.xres, src.yres);
	ge2dgen_src2(context, dst.canvas_index,
		     dst.ge2d_color_index,
		     dst.phy_addr,
		     dst.stride);
	ge2dgen_src2_clip(context,
			  0, 0,  dst.xres, dst.yres);
	ge2dgen_const_color(context, ge2d_config->alu_const_color);
	ge2dgen_dst(context, dst.canvas_index,
		    dst.ge2d_color_index,
		    dst.phy_addr,
		    dst.stride);
	ge2dgen_dst_clip(context,
			 0, 0, dst.xres, dst.yres, DST_CLIP_MODE_INSIDE);
	return  0;
}

static int build_ge2d_addr_config(struct config_planes_s *plane,
				  unsigned int format,
				  unsigned long *addr,
				  unsigned int *stride)
{
	int ret = -1, i = 0;
	int bpp_value = bpp(format);

	bpp_value /= 8;
	ge2d_log_dbg("%s bpp_value=%d\n",
		     __func__, bpp_value);
	if (!plane)
		return ret;
	for (i = 0; i < MAX_PLANE; i++) {
		if (plane[i].addr) {
			addr[i] = plane[i].addr;
			stride[i] = plane[i].w * bpp_value;
			ret = 0;
		}
	}
	if (ge2d_meson_dev.canvas_status == 1) {
		/* not support multi-src_planes */
		if (plane[1].addr ||
		    plane[2].addr ||
		    plane[3].addr) {
			ge2d_log_info("ge2d not support NV21 mode\n");
			ret = -1;
		}
	}
	return ret;
}

static int build_ge2d_addr_config_ion(struct config_planes_ion_s *plane,
				      unsigned int format,
				      unsigned long *addr,
				      unsigned int *stride)
{
#ifdef CONFIG_AMLOGIC_ION_DEV
	int ret = -1, i = 0;
	int bpp_value = bpp(format);
	phys_addr_t addr_temp = 0;

	bpp_value /= 8;
	ge2d_log_dbg("%s bpp_value=%d\n",
		     __func__, bpp_value);
	if (!plane)
		return ret;
	for (i = 0; i < MAX_PLANE; i++) {
		if (plane[i].shared_fd > 0) {
			size_t len = 0;

			ret = meson_ion_share_fd_to_phys(plane[i].shared_fd,
							 &addr_temp, &len);
			if (ret != 0)
				return ret;
			plane[i].addr += addr_temp;
		} else if (plane[i].addr) {
			if (!i || !plane[0].addr)
				return -EINVAL;
			plane[i].addr += plane[0].addr;
		}
		if (plane[i].addr) {
			addr[i] = plane[i].addr;
			stride[i] = plane[i].w * bpp_value;
			ret = 0;
		}
	}
	if (ge2d_meson_dev.canvas_status == 1) {
		/* not support multi-src_planes */
		if (plane[1].addr ||
		    plane[2].addr ||
		    plane[3].addr) {
			ge2d_log_info("ge2d not support NV21 mode\n");
			ret = -1;
		}
	}
	return ret;
#else
	ge2d_log_err("Do not support ION\n");
	return -EOPNOTSUPP;
#endif
}

static int
build_ge2d_addr_config_dma(struct ge2d_context_s *context,
			   struct config_planes_ion_s *plane,
			   unsigned int format,
			   unsigned long *addr,
			   unsigned int *stride,
			   unsigned int *stride_custom,
			   unsigned int dir,
			   unsigned int data_type
			)
{
	int ret = -1, i = 0;
	int bpp_value = bpp(format);
	unsigned long addr_temp = 0;

	bpp_value /= 8;
	ge2d_log_dbg("%s bpp_value=%d\n", __func__, bpp_value);
	if (!plane)
		return ret;
	for (i = 0; i < MAX_PLANE; i++) {
		if (plane[i].shared_fd > 0) {
			struct ge2d_dma_cfg_s *cfg = NULL;
			struct aml_dma_cfg *dma_cfg = NULL;

			cfg = ge2d_wq_get_dma_cfg(context, data_type, i);
			if (!cfg)
				return -1;

			dma_cfg = kzalloc(sizeof(*dma_cfg), GFP_KERNEL);
			if (!dma_cfg)
				return ret;
			dma_cfg->fd = plane[i].shared_fd;
			dma_cfg->dev = &ge2d_manager.pdev->dev;
			dma_cfg->dir = dir;
			cfg->dma_cfg = dma_cfg;
			ret = ge2d_buffer_get_phys(dma_cfg, &addr_temp);
			if (ret != 0)
				return ret;
			kfree(dma_cfg);
			plane[i].addr += addr_temp;
		} else if (plane[i].shared_fd == DMA_FD_ATTACHED) {
			struct ge2d_dma_cfg_s *cfg = NULL;
			struct aml_dma_cfg *dma_cfg = NULL;

			cfg = ge2d_wq_get_dma_cfg(context, data_type, i);
			if (!cfg)
				return -1;
			if (!cfg->dma_cfg) {
				ge2d_log_err("%s, dma_cfg is null\n",
					     __func__);
				return -1;
			}

			dma_cfg = (struct aml_dma_cfg *)cfg->dma_cfg;
			if (!dma_cfg->sg || !dma_cfg->sg->sgl) {
				ge2d_log_err("%s, dma_cfg->sg is null\n",
					     __func__);
				return -1;
			}
			plane[i].addr += sg_phys(dma_cfg->sg->sgl);
		} else if (plane[i].addr) {
			if (!i || !plane[0].addr)
				return -EINVAL;
			plane[i].addr += plane[0].addr;
		}
		if (plane[i].addr) {
			addr[i] = plane[i].addr;
			if (format & GE2D_STRIDE_CUSTOM)
				stride[i] = stride_custom[i];
			else
				stride[i] = plane[i].w * bpp_value;
			ret = 0;
		}
	}
	if (ge2d_meson_dev.canvas_status == 1) {
		/* not support multi-src_planes */
		if (plane[1].addr ||
		    plane[2].addr ||
		    plane[3].addr) {
			ge2d_log_info("ge2d A113D not support NV21 mode\n");
			ret = -1;
		}
	}
	return ret;
}

static int build_ge2d_config_ex(struct ge2d_context_s *context,
				struct config_planes_s *plane,
				unsigned int format,
				unsigned int data_type)
{
	struct ge2d_canvas_cfg_s *canvas_cfg = NULL;
	int bpp_value = bpp(format);
	int ret = -1, i = 0;

	bpp_value /= 8;
	if (plane) {
		for (i = 0; i < MAX_PLANE; i++) {
			if (plane[i].addr) {
				canvas_cfg = ge2d_wq_get_canvas_cfg(context,
								    data_type,
								    i);
				if (!canvas_cfg)
					return -1;
				update_canvas_cfg(canvas_cfg,
						  plane[i].addr,
						  plane[i].w * bpp_value,
						  plane[i].h);
				ret = 0;
			}
		}
	}
	return ret;
}

static int build_ge2d_config_ex_ion(struct ge2d_context_s *context,
				    struct config_planes_ion_s *plane,
				    unsigned int format,
				    unsigned int data_type)
{
#ifdef CONFIG_AMLOGIC_ION_DEV
	struct ge2d_canvas_cfg_s *canvas_cfg = NULL;
	int bpp_value = bpp(format);
	int ret = -1, i;
	int canvas_set = 0;
	unsigned long addr;

	bpp_value /= 8;
	if (plane) {
		for (i = 0; i < MAX_PLANE; i++) {
			/* multi-src_planes */
			canvas_set = 0;
			if (plane[i].shared_fd > 0) {
				size_t len;

				ret = meson_ion_share_fd_to_phys
					(plane[i].shared_fd,
					 (phys_addr_t *)&addr,
					 &len);
				if (ret != 0)
					return ret;
				plane[i].addr += addr;
				canvas_set = 1;
			} else if (plane[i].addr) {
				if (!i || !plane[0].addr)
					return -EINVAL;
				plane[i].addr += plane[0].addr;
				canvas_set = 1;
			}
			if (canvas_set) {
				canvas_cfg = ge2d_wq_get_canvas_cfg(context,
								    data_type,
								    i);
				if (!canvas_cfg)
					return -1;
				update_canvas_cfg(canvas_cfg,
						  plane[i].addr,
						  plane[i].w * bpp_value,
						  plane[i].h);
				canvas_set = 0;
				ret = 0;
			}
		}
	}
	return ret;
#else
	ge2d_log_err("Do not support ION\n");
	return -EOPNOTSUPP;
#endif
}

static int build_ge2d_config_ex_dma(struct ge2d_context_s *context,
				    struct config_planes_ion_s *plane,
				unsigned int format,
				unsigned int *stride_custom,
				unsigned int dir,
				unsigned int data_type)
{
	struct ge2d_canvas_cfg_s *canvas_cfg = NULL;
	int bpp_value = bpp(format);
	int ret = -1, i;
	int canvas_set = 0;
	unsigned long addr;
	unsigned int stride;

	bpp_value /= 8;
	if (plane) {
		for (i = 0; i < MAX_PLANE; i++) {
			/* multi-src_planes */
			canvas_set = 0;
			if (plane[i].shared_fd > 0) {
				struct ge2d_dma_cfg_s *cfg = NULL;
				struct aml_dma_cfg *dma_cfg = NULL;

				cfg = ge2d_wq_get_dma_cfg(context,
							  data_type, i);
				if (!cfg)
					return -1;

				dma_cfg = kzalloc(sizeof(*dma_cfg), GFP_KERNEL);
				if (!dma_cfg)
					return ret;
				dma_cfg->fd = plane[i].shared_fd;
				dma_cfg->dev = &ge2d_manager.pdev->dev;
				dma_cfg->dir = dir;
				cfg->dma_cfg = dma_cfg;
				ret = ge2d_buffer_get_phys(dma_cfg, &addr);
				if (ret != 0)
					return ret;
				kfree(dma_cfg);
				plane[i].addr += addr;
				canvas_set = 1;
			}  else if (plane[i].shared_fd == DMA_FD_ATTACHED) {
				struct ge2d_dma_cfg_s *cfg = NULL;
				struct aml_dma_cfg *dma_cfg = NULL;

				cfg = ge2d_wq_get_dma_cfg(context,
							  data_type, i);
				if (!cfg)
					return -1;
				if (!cfg->dma_cfg) {
					ge2d_log_err("%s, dma_cfg is null\n",
						     __func__);
					return -1;
				}

				dma_cfg = (struct aml_dma_cfg *)cfg->dma_cfg;
				if (!dma_cfg->sg || !dma_cfg->sg->sgl) {
					ge2d_log_err("%s, dma_cfg->sg is null\n",
						     __func__);
					return -1;
				}
				plane[i].addr += sg_phys(dma_cfg->sg->sgl);
				canvas_set = 1;
				ret = 0;
			} else if (plane[i].addr) {
				if (!i || !plane[0].addr)
					return -EINVAL;
				plane[i].addr += plane[0].addr;
				canvas_set = 1;
			}
			if (canvas_set) {
				canvas_cfg = ge2d_wq_get_canvas_cfg(context,
								    data_type,
								    i);
				if (!canvas_cfg)
					return -1;

				if (format & GE2D_STRIDE_CUSTOM)
					stride = stride_custom[i];
				else
					stride = plane[i].w * bpp_value;

				update_canvas_cfg(canvas_cfg,
						  plane[i].addr,
						  stride,
						  plane[i].h);
				canvas_set = 0;
			}
		}
	}
	return ret;
}

int ge2d_context_config_ex(struct ge2d_context_s *context,
			   struct config_para_ex_s *ge2d_config)
{
	struct src_dst_para_s  tmp = {0};
	struct ge2d_src1_gen_s *src1_gen_cfg;
	struct ge2d_src2_dst_data_s *src2_dst_data_cfg;
	struct ge2d_src2_dst_gen_s *src2_dst_gen_cfg;
	struct ge2d_dp_gen_s *dp_gen_cfg;
	struct ge2d_cmd_s *ge2d_cmd_cfg;
	int top, left, width, height;
	unsigned long src_addr[MAX_PLANE] = {0};
	unsigned long src2_addr[MAX_PLANE] = {0};
	unsigned long dst_addr[MAX_PLANE] = {0};
	unsigned int src_stride[MAX_PLANE] = {0};
	unsigned int src2_stride[MAX_PLANE] = {0};
	unsigned int dst_stride[MAX_PLANE] = {0};
	int i;

	/* setup src and dst */
	switch (ge2d_config->src_para.mem_type) {
	case CANVAS_OSD0:
	case CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->src_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->src_para.canvas_index = tmp.canvas_index;
		ge2d_config->src_para.format = tmp.ge2d_color_index;
		src_addr[0] = tmp.phy_addr[0];
		src_stride[0] = tmp.stride[0];
		ge2d_log_dbg("ge2d: src1-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->src_para.mem_type - CANVAS_OSD0,
			     ge2d_config->src_para.format);

		top = ge2d_config->src_para.top;
		left = ge2d_config->src_para.left;
		width = ge2d_config->src_para.width;
		height = ge2d_config->src_para.height;
		if ((left + width > tmp.xres) ||
		    (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d src error: out of range\n");
			return -1;
		}
		ge2d_config->src_para.width = tmp.xres;
		ge2d_config->src_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     src_addr[0],
			src_stride[0],
			ge2d_config->src_para.format);
		break;
	case CANVAS_ALLOC:
		top = ge2d_config->src_para.top;
		left = ge2d_config->src_para.left;
		width = ge2d_config->src_para.width;
		height = ge2d_config->src_para.height;
		if ((left + width > ge2d_config->src_planes[0].w) ||
		    (top + height > ge2d_config->src_planes[0].h)) {
			ge2d_log_dbg("ge2d error: src alloc, out of range\n");
			return -1;
		}
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config
					(&ge2d_config->src_planes[0],
					 ge2d_config->src_para.format,
					 src_addr,
					 src_stride) < 0) {
				ge2d_log_err("%s ge2d src addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_log_dbg("ge2d alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     src_addr[0],
				src_stride[0],
				ge2d_config->src_para.format);
		} else {
			if (build_ge2d_config_ex(context,
						 &ge2d_config->src_planes[0],
						 ge2d_config->src_para.format,
						 AML_GE2D_SRC) < 0) {
				ge2d_log_err("%s ge2d src addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_config->src_para.canvas_index = 0;
			ge2d_log_dbg("ge2d src alloc,format:0x%x\n",
				     ge2d_config->src_para.format);
		}
		break;
	default:
		break;
	}

	switch (ge2d_config->src2_para.mem_type) {
	case  CANVAS_OSD0:
	case  CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->src2_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->src2_para.canvas_index = tmp.canvas_index;
		ge2d_config->src2_para.format = tmp.ge2d_color_index;
		src2_addr[0] = tmp.phy_addr[0];
		src2_stride[0] = tmp.stride[0];
		ge2d_log_dbg("ge2d: src2-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->src2_para.mem_type - CANVAS_OSD0,
			     ge2d_config->src2_para.format);

		top = ge2d_config->src2_para.top;
		left = ge2d_config->src2_para.left;
		width = ge2d_config->src2_para.width;
		height = ge2d_config->src2_para.height;
		if ((left + width > tmp.xres) || (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d error: src2: osd%d, out of range\n",
				     ge2d_config->src2_para.mem_type -
				     CANVAS_OSD0);
			return -1;
		}
		ge2d_config->src2_para.width = tmp.xres;
		ge2d_config->src2_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     src2_addr[0],
			src_stride[0],
			ge2d_config->src2_para.format);
		break;
	case  CANVAS_ALLOC:
		top = ge2d_config->src2_para.top;
		left = ge2d_config->src2_para.left;
		width = ge2d_config->src2_para.width;
		height = ge2d_config->src2_para.height;
		if ((left + width > ge2d_config->src2_planes[0].w) ||
		    (top + height > ge2d_config->src2_planes[0].h)) {
			ge2d_log_dbg("ge2d error: src2: alloc, out of range\n");
			return -1;
		}

		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config
					(&ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 src2_addr,
					 src2_stride) < 0) {
				ge2d_log_err("%s ge2d src2 addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_log_dbg("ge2d alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     src2_addr[0],
				src2_stride[0],
				ge2d_config->src2_para.format);
		} else {
			if (build_ge2d_config_ex
					(context,
					 &ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 AML_GE2D_SRC2) < 0) {
				ge2d_log_err("%s ge2d src2 addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_config->src2_para.canvas_index = 0;
			ge2d_log_dbg("ge2d src2 alloc,format:0x%x\n",
				     ge2d_config->src2_para.format);
		}
		break;
	default:
		break;
	}

	switch (ge2d_config->dst_para.mem_type) {
	case  CANVAS_OSD0:
	case  CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->dst_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->dst_para.canvas_index = tmp.canvas_index;
		ge2d_config->dst_para.format = tmp.ge2d_color_index;
		dst_addr[0] = tmp.phy_addr[0];
		dst_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: dst-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->dst_para.mem_type - CANVAS_OSD0,
			     ge2d_config->dst_para.format);

		top = ge2d_config->dst_para.top;
		left = ge2d_config->dst_para.left;
		width = ge2d_config->dst_para.width;
		height = ge2d_config->dst_para.height;
		if ((left + width > tmp.xres) || (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d error: dst: osd%d, out of range\n",
				     ge2d_config->dst_para.mem_type -
				     CANVAS_OSD0);
			return -1;
		}
		ge2d_config->dst_para.width = tmp.xres;
		ge2d_config->dst_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     dst_addr[0],
			dst_stride[0],
			ge2d_config->dst_para.format);
		break;
	case  CANVAS_ALLOC:
		top = ge2d_config->dst_para.top;
		left = ge2d_config->dst_para.left;
		width = ge2d_config->dst_para.width;
		height = ge2d_config->dst_para.height;
		if ((left + width > ge2d_config->dst_planes[0].w) ||
		    (top + height > ge2d_config->dst_planes[0].h)) {
			ge2d_log_dbg("ge2d error: dst: alloc, out of range\n");
			return -1;
		}

		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config
					(&ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 dst_addr,
					 dst_stride) < 0) {
				ge2d_log_err("%s ge2d dst addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_log_dbg("ge2d alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     dst_addr[0],
				dst_stride[0],
				ge2d_config->dst_para.format);
		} else {
			if (build_ge2d_config_ex
					(context,
					 &ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 AML_GE2D_DST) < 0) {
				ge2d_log_err("%s ge2d dst addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_config->dst_para.canvas_index = 0;
			ge2d_log_dbg("ge2d: dst alloc,format:0x%x\n",
				     ge2d_config->dst_para.format);
		}
		break;
	default:
		break;
	}

	if (ge2d_meson_dev.canvas_status) {
		if (ge2d_config->src_para.mem_type == CANVAS_TYPE_INVALID)
			build_ge2d_addr_config
					(&ge2d_config->src_planes[0],
					 ge2d_config->src_para.format,
					 src_addr,
					 src_stride);
		if (ge2d_config->src2_para.mem_type == CANVAS_TYPE_INVALID)
			build_ge2d_addr_config
					(&ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 src2_addr,
					 src2_stride);
		if (ge2d_config->dst_para.mem_type == CANVAS_TYPE_INVALID)
			build_ge2d_addr_config
					(&ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 dst_addr,
					 dst_stride);
	}

	ge2dgen_rendering_dir(context, ge2d_config->src_para.x_rev,
			      ge2d_config->src_para.y_rev,
			      ge2d_config->dst_para.x_rev,
			      ge2d_config->dst_para.y_rev,
			      ge2d_config->dst_xy_swap);
	ge2dgen_const_color(context, ge2d_config->alu_const_color);

	ge2dgen_src(context, ge2d_config->src_para.canvas_index,
		    ge2d_config->src_para.format,
		    src_addr,
		    src_stride);
	ge2dgen_src_clip(context, ge2d_config->src_para.left,
			 ge2d_config->src_para.top,
			 ge2d_config->src_para.width,
			 ge2d_config->src_para.height);
	ge2dgen_src_key(context, ge2d_config->src_key.key_enable,
			ge2d_config->src_key.key_color,
			ge2d_config->src_key.key_mask,
			ge2d_config->src_key.key_mode);
#ifdef CONFIG_GE2D_SRC2
	ge2dgent_src_gbalpha(context, ge2d_config->src1_gb_alpha,
			     ge2d_config->src2_gb_alpha);
#else
	ge2dgent_src_gbalpha(context, ge2d_config->src1_gb_alpha, 0);
#endif
	ge2dgen_src_color(context, ge2d_config->src_para.color);

	ge2dgen_src2(context, ge2d_config->src2_para.canvas_index,
		     ge2d_config->src2_para.format,
		     src2_addr,
		     src2_stride);
	ge2dgen_src2_clip(context, ge2d_config->src2_para.left,
			  ge2d_config->src2_para.top,
			  ge2d_config->src2_para.width,
			  ge2d_config->src2_para.height);

	ge2dgen_dst(context, ge2d_config->dst_para.canvas_index,
		    ge2d_config->dst_para.format,
		    dst_addr,
		    dst_stride);
	ge2dgen_dst_clip(context, ge2d_config->dst_para.left,
			 ge2d_config->dst_para.top,
			 ge2d_config->dst_para.width,
			 ge2d_config->dst_para.height,
			 DST_CLIP_MODE_INSIDE);

	src1_gen_cfg = ge2d_wq_get_src_gen(context);
	src1_gen_cfg->fill_mode = ge2d_config->src_para.fill_mode;
	src1_gen_cfg->chfmt_rpt_pix = 0;
	src1_gen_cfg->cvfmt_rpt_pix = 0;
	/* src1_gen_cfg->clipx_start_ex = 0; */
	/* src1_gen_cfg->clipx_end_ex = 1; */
	/* src1_gen_cfg->clipy_start_ex = 1; */
	/* src1_gen_cfg->clipy_end_ex = 1; */

	src2_dst_data_cfg = ge2d_wq_get_dst_data(context);
	src2_dst_data_cfg->src2_def_color = ge2d_config->src2_para.color;
	for (i = 0; i < MAX_PLANE; i++)
		src2_dst_data_cfg->dst_height[i] = ge2d_config->dst_planes[i].h;

	src2_dst_gen_cfg = ge2d_wq_get_dst_gen(context);
	src2_dst_gen_cfg->src2_fill_mode = ge2d_config->src2_para.fill_mode;

	dp_gen_cfg = ge2d_wq_get_dp_gen(context);

	dp_gen_cfg->src1_vsc_phase0_always_en =
		ge2d_config->src1_hsc_phase0_always_en;
	dp_gen_cfg->src1_hsc_phase0_always_en =
		ge2d_config->src1_vsc_phase0_always_en;
	if (context->config.v_scale_coef_type == FILTER_TYPE_GAU0 ||
	    context->config.v_scale_coef_type == FILTER_TYPE_GAU0_BOT ||
	    context->config.v_scale_coef_type == FILTER_TYPE_GAU1 ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU0 ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU0_BOT ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU1) {
		/* 1bit, 0: using minus, 1: using repeat data */
		dp_gen_cfg->src1_hsc_rpt_ctrl = ge2d_config->src1_hsc_rpt_ctrl;
		/* 1bit, 0: using minus  1: using repeat data */
		dp_gen_cfg->src1_vsc_rpt_ctrl = ge2d_config->src1_vsc_rpt_ctrl;
	} else {
		/* 1bit, 0: using minus, 1: using repeat data */
		dp_gen_cfg->src1_hsc_rpt_ctrl = 1;
		/* 1bit, 0: using minus  1: using repeat data */
		dp_gen_cfg->src1_vsc_rpt_ctrl = 1;
	}
	dp_gen_cfg->src1_gb_alpha = 0xff;
	dp_gen_cfg->src1_gb_alpha_en = 0;
#ifdef CONFIG_GE2D_SRC2
	dp_gen_cfg->src2_gb_alpha = 0xff;
	dp_gen_cfg->src2_gb_alpha_en = 0;
#endif
	dp_gen_cfg->src2_key_en = ge2d_config->src2_key.key_enable;
	dp_gen_cfg->src2_key_mode = ge2d_config->src2_key.key_mode;
	dp_gen_cfg->src2_key =   ge2d_config->src2_key.key_color;
	dp_gen_cfg->src2_key_mask = ge2d_config->src2_key.key_mask;

	dp_gen_cfg->bitmask_en = ge2d_config->bitmask_en;
	dp_gen_cfg->bitmask = ge2d_config->bitmask;
	dp_gen_cfg->bytemask_only = ge2d_config->bytemask_only;

	ge2d_cmd_cfg = ge2d_wq_get_cmd(context);

	ge2d_cmd_cfg->src1_fill_color_en = ge2d_config->src_para.fill_color_en;

	ge2d_cmd_cfg->src2_x_rev = ge2d_config->src2_para.x_rev;
	ge2d_cmd_cfg->src2_y_rev = ge2d_config->src2_para.y_rev;
	ge2d_cmd_cfg->src2_fill_color_en =
		ge2d_config->src2_para.fill_color_en;

	ge2d_cmd_cfg->vsc_phase_slope = ge2d_config->vsc_phase_slope;
	ge2d_cmd_cfg->vsc_ini_phase = ge2d_config->vf_init_phase;
	ge2d_cmd_cfg->vsc_phase_step = ge2d_config->vsc_start_phase_step;
	ge2d_cmd_cfg->vsc_rpt_l0_num = ge2d_config->vf_rpt_num;

	/* let internal decide */
	ge2d_cmd_cfg->hsc_phase_slope = ge2d_config->hsc_phase_slope;
	ge2d_cmd_cfg->hsc_ini_phase = ge2d_config->hf_init_phase;
	ge2d_cmd_cfg->hsc_phase_step = ge2d_config->hsc_start_phase_step;
	ge2d_cmd_cfg->hsc_rpt_p0_num = ge2d_config->hf_rpt_num;

	ge2d_cmd_cfg->src1_cmult_asel = 0;
	ge2d_cmd_cfg->src2_cmult_asel = 0;
	context->config.update_flag = UPDATE_ALL;
	/* context->config.src1_data.ddr_burst_size_y = 3; */
	/* context->config.src1_data.ddr_burst_size_cb = 3; */
	/* context->config.src1_data.ddr_burst_size_cr = 3; */
	/* context->config.src2_dst_data.ddr_burst_size= 3; */
	context->config.mem_sec = ge2d_config->mem_sec;

	return  0;
}
EXPORT_SYMBOL(ge2d_context_config_ex);

int ge2d_context_config_ex_ion(struct ge2d_context_s *context,
			       struct config_para_ex_ion_s *ge2d_config)
{
	struct src_dst_para_s  tmp = {0};
	struct ge2d_src1_gen_s *src1_gen_cfg;
	struct ge2d_src2_dst_data_s *src2_dst_data_cfg;
	struct ge2d_src2_dst_gen_s *src2_dst_gen_cfg;
	struct ge2d_dp_gen_s *dp_gen_cfg;
	struct ge2d_cmd_s *ge2d_cmd_cfg;
	int top, left, width, height;
	unsigned long src_addr[MAX_PLANE] = {0};
	unsigned long src2_addr[MAX_PLANE] = {0};
	unsigned long dst_addr[MAX_PLANE] = {0};
	unsigned int src_stride[MAX_PLANE] = {0};
	unsigned int src2_stride[MAX_PLANE] = {0};
	unsigned int dst_stride[MAX_PLANE] = {0};

	/* setup src and dst */
	switch (ge2d_config->src_para.mem_type) {
	case CANVAS_OSD0:
	case CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->src_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->src_para.canvas_index = tmp.canvas_index;
		ge2d_config->src_para.format = tmp.ge2d_color_index;
		src_addr[0] = tmp.phy_addr[0];
		src_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: src1-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->src_para.mem_type - CANVAS_OSD0,
			     ge2d_config->src_para.format);

		top = ge2d_config->src_para.top;
		left = ge2d_config->src_para.left;
		width = ge2d_config->src_para.width;
		height = ge2d_config->src_para.height;
		if ((left + width > tmp.xres) ||
		    (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d src error: out of range\n");
			return -1;
		}
		ge2d_config->src_para.width = tmp.xres;
		ge2d_config->src_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     src_addr[0],
			src_stride[0],
			ge2d_config->src_para.format);
		break;
	case CANVAS_ALLOC:
		top = ge2d_config->src_para.top;
		left = ge2d_config->src_para.left;
		width = ge2d_config->src_para.width;
		height = ge2d_config->src_para.height;
		if ((left + width > ge2d_config->src_planes[0].w) ||
		    (top + height > ge2d_config->src_planes[0].h)) {
			ge2d_log_dbg("ge2d error: src alloc, out of range\n");
			return -1;
		}
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config_ion
					(&ge2d_config->src_planes[0],
					 ge2d_config->src_para.format,
					 src_addr,
					 src_stride) < 0)
				return -1;
			ge2d_log_dbg("ge2d alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     src_addr[0],
				src_stride[0],
				ge2d_config->src_para.format);
		} else {
			if (build_ge2d_config_ex_ion
					(context,
					 &ge2d_config->src_planes[0],
					 ge2d_config->src_para.format,
					 AML_GE2D_SRC) < 0)
				return -1;
			ge2d_config->src_para.canvas_index = 0;
			ge2d_log_dbg("ge2d src alloc,format:0x%x\n",
				     ge2d_config->src_para.format);
		}
		break;
	default:
		break;
	}

	switch (ge2d_config->src2_para.mem_type) {
	case  CANVAS_OSD0:
	case  CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->src2_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->src2_para.canvas_index = tmp.canvas_index;
		ge2d_config->src2_para.format = tmp.ge2d_color_index;
		src2_addr[0] = tmp.phy_addr[0];
		src2_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: src2-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->src2_para.mem_type - CANVAS_OSD0,
			     ge2d_config->src2_para.format);

		top = ge2d_config->src2_para.top;
		left = ge2d_config->src2_para.left;
		width = ge2d_config->src2_para.width;
		height = ge2d_config->src2_para.height;
		if ((left + width > tmp.xres) || (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d error: src2: osd%d, out of range\n",
				     ge2d_config->src2_para.mem_type -
				     CANVAS_OSD0);
			return -1;
		}
		ge2d_config->src2_para.width = tmp.xres;
		ge2d_config->src2_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     src2_addr[0],
			src2_stride[0],
			ge2d_config->src2_para.format);
		break;
	case  CANVAS_ALLOC:
		top = ge2d_config->src2_para.top;
		left = ge2d_config->src2_para.left;
		width = ge2d_config->src2_para.width;
		height = ge2d_config->src2_para.height;
		if ((left + width > ge2d_config->src2_planes[0].w) ||
		    (top + height > ge2d_config->src2_planes[0].h)) {
			ge2d_log_dbg("ge2d error: src2: alloc, out of range\n");
			return -1;
		}
		/*if (ge2d_config->src2_planes[0].addr ==
		 *		ge2d_config->src_planes[0].addr)
		 *	index = ge2d_config->src_para.canvas_index;
		 * else
		 */
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config_ion
					(&ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 src2_addr,
					 src2_stride) < 0)
				return -1;
			ge2d_log_dbg("ge2d alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     src2_addr[0],
				src2_stride[0],
				ge2d_config->src2_para.format);
		} else {
			if (build_ge2d_config_ex_ion
					(context,
					 &ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 AML_GE2D_SRC2) < 0)
				return -1;
			ge2d_config->src2_para.canvas_index = 0;
			ge2d_log_dbg("ge2d src2 alloc,format:0x%x\n",
				     ge2d_config->src2_para.format);
		}
		break;
	default:
		break;
	}

	switch (ge2d_config->dst_para.mem_type) {
	case  CANVAS_OSD0:
	case  CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->dst_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->dst_para.canvas_index = tmp.canvas_index;
		ge2d_config->dst_para.format = tmp.ge2d_color_index;
		dst_addr[0] = tmp.phy_addr[0];
		dst_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: dst-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->dst_para.mem_type - CANVAS_OSD0,
			     ge2d_config->dst_para.format);

		top = ge2d_config->dst_para.top;
		left = ge2d_config->dst_para.left;
		width = ge2d_config->dst_para.width;
		height = ge2d_config->dst_para.height;
		if ((left + width > tmp.xres) || (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d error: dst: osd%d, out of range\n",
				     ge2d_config->dst_para.mem_type -
				     CANVAS_OSD0);
			return -1;
		}
		ge2d_config->dst_para.width = tmp.xres;
		ge2d_config->dst_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     dst_addr[0],
			dst_stride[0],
			ge2d_config->dst_para.format);
		break;
	case  CANVAS_ALLOC:
		top = ge2d_config->dst_para.top;
		left = ge2d_config->dst_para.left;
		width = ge2d_config->dst_para.width;
		height = ge2d_config->dst_para.height;
		if ((left + width > ge2d_config->dst_planes[0].w) ||
		    (top + height > ge2d_config->dst_planes[0].h)) {
			ge2d_log_dbg("ge2d error: dst: alloc, out of range\n");
			return -1;
		}
		/*if (ge2d_config->dst_planes[0].addr ==
		 *		ge2d_config->src_planes[0].addr)
		 *	index = ge2d_config->src_para.canvas_index;
		 * else if (ge2d_config->dst_planes[0].addr ==
		 *		ge2d_config->src2_planes[0].addr)
		 *	index = ge2d_config->src2_para.canvas_index;
		 * else
		 */
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config_ion
					(&ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 dst_addr,
					 dst_stride) < 0)
				return -1;
			ge2d_log_dbg("ge2d alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     dst_addr[0],
				dst_stride[0],
				ge2d_config->dst_para.format);
		} else {
			if (build_ge2d_config_ex_ion
					(context,
					 &ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 AML_GE2D_DST) < 0)
				return -1;
			ge2d_config->dst_para.canvas_index = 0;
			ge2d_log_dbg("ge2d: dst alloc,format:0x%x\n",
				     ge2d_config->dst_para.format);
		}
		break;
	default:
		break;
	}

	ge2dgen_rendering_dir(context, ge2d_config->src_para.x_rev,
			      ge2d_config->src_para.y_rev,
			      ge2d_config->dst_para.x_rev,
			      ge2d_config->dst_para.y_rev,
			      ge2d_config->dst_xy_swap);
	ge2dgen_const_color(context, ge2d_config->alu_const_color);

	ge2dgen_src(context, ge2d_config->src_para.canvas_index,
		    ge2d_config->src_para.format,
		    src_addr,
		    src_stride);
	ge2dgen_src_clip(context, ge2d_config->src_para.left,
			 ge2d_config->src_para.top,
			 ge2d_config->src_para.width,
			 ge2d_config->src_para.height);
	ge2dgen_src_key(context, ge2d_config->src_key.key_enable,
			ge2d_config->src_key.key_color,
			ge2d_config->src_key.key_mask,
			ge2d_config->src_key.key_mode);
#ifdef CONFIG_GE2D_SRC2
	ge2dgent_src_gbalpha(context, ge2d_config->src1_gb_alpha,
			     ge2d_config->src2_gb_alpha);
#else
	ge2dgent_src_gbalpha(context, ge2d_config->src1_gb_alpha, 0);
#endif
	ge2dgen_src_color(context, ge2d_config->src_para.color);

	ge2dgen_src2(context, ge2d_config->src2_para.canvas_index,
		     ge2d_config->src2_para.format,
		     src2_addr,
		     src2_stride);
	ge2dgen_src2_clip(context, ge2d_config->src2_para.left,
			  ge2d_config->src2_para.top,
			  ge2d_config->src2_para.width,
			  ge2d_config->src2_para.height);

	ge2dgen_dst(context, ge2d_config->dst_para.canvas_index,
		    ge2d_config->dst_para.format,
		    dst_addr,
		    dst_stride);
	ge2dgen_dst_clip(context, ge2d_config->dst_para.left,
			 ge2d_config->dst_para.top,
			 ge2d_config->dst_para.width,
			 ge2d_config->dst_para.height,
			 DST_CLIP_MODE_INSIDE);

	src1_gen_cfg = ge2d_wq_get_src_gen(context);
	src1_gen_cfg->fill_mode = ge2d_config->src_para.fill_mode;
	src1_gen_cfg->chfmt_rpt_pix = 0;
	src1_gen_cfg->cvfmt_rpt_pix = 0;
	/* src1_gen_cfg->clipx_start_ex = 0; */
	/* src1_gen_cfg->clipx_end_ex = 1; */
	/* src1_gen_cfg->clipy_start_ex = 1; */
	/* src1_gen_cfg->clipy_end_ex = 1; */

	src2_dst_data_cfg = ge2d_wq_get_dst_data(context);
	src2_dst_data_cfg->src2_def_color = ge2d_config->src2_para.color;

	src2_dst_gen_cfg = ge2d_wq_get_dst_gen(context);
	src2_dst_gen_cfg->src2_fill_mode = ge2d_config->src2_para.fill_mode;

	dp_gen_cfg = ge2d_wq_get_dp_gen(context);

	dp_gen_cfg->src1_vsc_phase0_always_en =
		ge2d_config->src1_hsc_phase0_always_en;
	dp_gen_cfg->src1_hsc_phase0_always_en =
		ge2d_config->src1_vsc_phase0_always_en;
	if (context->config.v_scale_coef_type == FILTER_TYPE_GAU0 ||
	    context->config.v_scale_coef_type == FILTER_TYPE_GAU0_BOT ||
	    context->config.v_scale_coef_type == FILTER_TYPE_GAU1 ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU0 ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU0_BOT ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU1) {
		/* 1bit, 0: using minus, 1: using repeat data */
		dp_gen_cfg->src1_hsc_rpt_ctrl = ge2d_config->src1_hsc_rpt_ctrl;
		/* 1bit, 0: using minus  1: using repeat data */
		dp_gen_cfg->src1_vsc_rpt_ctrl = ge2d_config->src1_vsc_rpt_ctrl;
	} else {
		/* 1bit, 0: using minus, 1: using repeat data */
		dp_gen_cfg->src1_hsc_rpt_ctrl = 1;
		/* 1bit, 0: using minus  1: using repeat data */
		dp_gen_cfg->src1_vsc_rpt_ctrl = 1;
	}
	dp_gen_cfg->src1_gb_alpha = ge2d_config->src1_gb_alpha & 0xff;
	dp_gen_cfg->src1_gb_alpha_en = ge2d_config->src1_gb_alpha_en & 1;
#ifdef CONFIG_GE2D_SRC2
	dp_gen_cfg->src2_gb_alpha = ge2d_config->src2_gb_alpha & 0xff;
	dp_gen_cfg->src2_gb_alpha_en = ge2d_config->src2_gb_alpha_en & 1;
#endif
	dp_gen_cfg->src2_key_en = ge2d_config->src2_key.key_enable;
	dp_gen_cfg->src2_key_mode = ge2d_config->src2_key.key_mode;
	dp_gen_cfg->src2_key =   ge2d_config->src2_key.key_color;
	dp_gen_cfg->src2_key_mask = ge2d_config->src2_key.key_mask;

	dp_gen_cfg->bitmask_en = ge2d_config->bitmask_en;
	dp_gen_cfg->bitmask = ge2d_config->bitmask;
	dp_gen_cfg->bytemask_only = ge2d_config->bytemask_only;

	ge2d_cmd_cfg = ge2d_wq_get_cmd(context);

	ge2d_cmd_cfg->src1_fill_color_en = ge2d_config->src_para.fill_color_en;

	ge2d_cmd_cfg->src2_x_rev = ge2d_config->src2_para.x_rev;
	ge2d_cmd_cfg->src2_y_rev = ge2d_config->src2_para.y_rev;
	ge2d_cmd_cfg->src2_fill_color_en =
		ge2d_config->src2_para.fill_color_en;
#ifdef CONFIG_GE2D_SRC2
	ge2d_cmd_cfg->src2_cmult_ad = ge2d_config->src2_cmult_ad;
#endif

	ge2d_cmd_cfg->vsc_phase_slope = ge2d_config->vsc_phase_slope;
	ge2d_cmd_cfg->vsc_ini_phase = ge2d_config->vf_init_phase;
	ge2d_cmd_cfg->vsc_phase_step = ge2d_config->vsc_start_phase_step;
	ge2d_cmd_cfg->vsc_rpt_l0_num = ge2d_config->vf_rpt_num;

	/* let internal decide */
	ge2d_cmd_cfg->hsc_phase_slope = ge2d_config->hsc_phase_slope;
	ge2d_cmd_cfg->hsc_ini_phase = ge2d_config->hf_init_phase;
	ge2d_cmd_cfg->hsc_phase_step = ge2d_config->hsc_start_phase_step;
	ge2d_cmd_cfg->hsc_rpt_p0_num = ge2d_config->hf_rpt_num;
	ge2d_cmd_cfg->src1_cmult_asel = ge2d_config->src1_cmult_asel;
	ge2d_cmd_cfg->src2_cmult_asel = ge2d_config->src2_cmult_asel;

	ge2d_cmd_cfg->src1_fmt = ge2d_config->src_para.format;
	ge2d_cmd_cfg->src2_fmt = ge2d_config->src2_para.format;
	ge2d_cmd_cfg->dst_fmt = ge2d_config->dst_para.format;

	context->config.update_flag = UPDATE_ALL;
	/* context->config.src1_data.ddr_burst_size_y = 3; */
	/* context->config.src1_data.ddr_burst_size_cb = 3; */
	/* context->config.src1_data.ddr_burst_size_cr = 3; */
	/* context->config.src2_dst_data.ddr_burst_size= 3; */

	return  0;
}

int ge2d_context_config_ex_mem(struct ge2d_context_s *context,
			       struct config_para_ex_memtype_s *ge2d_config_mem)
{
	struct src_dst_para_s  tmp = {0};
	struct ge2d_src1_gen_s *src1_gen_cfg;
	struct ge2d_src2_dst_data_s *src2_dst_data_cfg;
	struct ge2d_src2_dst_gen_s *src2_dst_gen_cfg;
	struct ge2d_dp_gen_s *dp_gen_cfg;
	struct ge2d_cmd_s *ge2d_cmd_cfg;
	int top, left, width, height;
	unsigned long src_addr[MAX_PLANE] = {0};
	unsigned long src2_addr[MAX_PLANE] = {0};
	unsigned long dst_addr[MAX_PLANE] = {0};
	unsigned int src_stride[MAX_PLANE] = {0};
	unsigned int src2_stride[MAX_PLANE] = {0};
	unsigned int dst_stride[MAX_PLANE] = {0};
	struct config_para_ex_ion_s *ge2d_config;
	unsigned int *stride_custom;

	ge2d_config = &ge2d_config_mem->_ge2d_config_ex;

	/* setup src and dst */
	switch (ge2d_config->src_para.mem_type) {
	case CANVAS_OSD0:
	case CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->src_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->src_para.canvas_index = tmp.canvas_index;
		ge2d_config->src_para.format = tmp.ge2d_color_index;
		src_addr[0] = tmp.phy_addr[0];
		src_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: src1-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->src_para.mem_type - CANVAS_OSD0,
			     ge2d_config->src_para.format);

		top = ge2d_config->src_para.top;
		left = ge2d_config->src_para.left;
		width = ge2d_config->src_para.width;
		height = ge2d_config->src_para.height;
		if ((left + width > tmp.xres) ||
		    (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d src error: out of range\n");
			return -1;
		}
		ge2d_config->src_para.width = tmp.xres;
		ge2d_config->src_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     src_addr[0],
			src_stride[0],
			ge2d_config->src_para.format);
		break;
	case CANVAS_ALLOC:
		top = ge2d_config->src_para.top;
		left = ge2d_config->src_para.left;
		width = ge2d_config->src_para.width;
		height = ge2d_config->src_para.height;
		if ((left + width > ge2d_config->src_planes[0].w) ||
		    (top + height > ge2d_config->src_planes[0].h)) {
			ge2d_log_dbg("ge2d error: src alloc, out of range\n");
			return -1;
		}
		stride_custom = ge2d_config_mem->stride_custom.src1_stride;
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config_dma
					(context,
					 &ge2d_config->src_planes[0],
					 ge2d_config->src_para.format,
					 src_addr,
					 src_stride,
					 stride_custom,
					 DMA_TO_DEVICE,
					 AML_GE2D_SRC) < 0) {
				ge2d_log_err("%s ge2d src addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_log_dbg("ge2d src dma alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     src_addr[0],
				     src_stride[0],
				     ge2d_config->src_para.format);
		} else {
			if (build_ge2d_config_ex_dma
					(context,
					 &ge2d_config->src_planes[0],
					 ge2d_config->src_para.format,
					 stride_custom,
					 DMA_TO_DEVICE,
					 AML_GE2D_SRC) < 0) {
				ge2d_log_err("%s ge2d src addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_config->src_para.canvas_index = 0;
			ge2d_log_dbg("ge2d dma alloc,format:0x%x\n",
				     ge2d_config->src_para.format);
		}
		break;
	default:
		break;
	}

	switch (ge2d_config->src2_para.mem_type) {
	case  CANVAS_OSD0:
	case  CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->src2_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->src2_para.canvas_index = tmp.canvas_index;
		ge2d_config->src2_para.format = tmp.ge2d_color_index;
		src2_addr[0] = tmp.phy_addr[0];
		src2_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: src2-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->src2_para.mem_type - CANVAS_OSD0,
			     ge2d_config->src2_para.format);

		top = ge2d_config->src2_para.top;
		left = ge2d_config->src2_para.left;
		width = ge2d_config->src2_para.width;
		height = ge2d_config->src2_para.height;
		if ((left + width > tmp.xres) || (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d error: src2: osd%d, out of range\n",
				     ge2d_config->src2_para.mem_type -
				     CANVAS_OSD0);
			return -1;
		}
		ge2d_config->src2_para.width = tmp.xres;
		ge2d_config->src2_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     src2_addr[0],
			src2_stride[0],
			ge2d_config->src2_para.format);
		break;
	case  CANVAS_ALLOC:
		top = ge2d_config->src2_para.top;
		left = ge2d_config->src2_para.left;
		width = ge2d_config->src2_para.width;
		height = ge2d_config->src2_para.height;
		if ((left + width > ge2d_config->src2_planes[0].w) ||
		    (top + height > ge2d_config->src2_planes[0].h)) {
			ge2d_log_dbg("ge2d error: src2: alloc, out of range\n");
			return -1;
		}
		/*if (ge2d_config->src2_planes[0].addr ==
		 *		ge2d_config->src_planes[0].addr)
		 *	index = ge2d_config->src_para.canvas_index;
		 * else
		 */
		stride_custom = ge2d_config_mem->stride_custom.src2_stride;
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config_dma
					(context,
					 &ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 src2_addr,
					 src2_stride,
					 stride_custom,
					 DMA_TO_DEVICE,
					 AML_GE2D_SRC2) < 0) {
				ge2d_log_err("%s ge2d src2 addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_log_dbg("ge2d src2 dma alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     src2_addr[0],
				     src2_stride[0],
				     ge2d_config->src2_para.format);
		} else {
			if (build_ge2d_config_ex_dma
					(context,
					 &ge2d_config->src2_planes[0],
					 ge2d_config->src2_para.format,
					 stride_custom,
					 DMA_TO_DEVICE,
					 AML_GE2D_SRC2) < 0) {
				ge2d_log_err("%s ge2d src2 addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_config->src2_para.canvas_index = 0;
			ge2d_log_dbg("ge2d src2 dma alloc,format:0x%x\n",
				     ge2d_config->src2_para.format);
		}
		break;
	default:
		break;
	}

	switch (ge2d_config->dst_para.mem_type) {
	case  CANVAS_OSD0:
	case  CANVAS_OSD1:
		if (setup_display_property
			(&tmp, ge2d_config->dst_para.mem_type == CANVAS_OSD0 ?
			 OSD1_CANVAS_INDEX : OSD2_CANVAS_INDEX) < 0)
			return -1;
		ge2d_config->dst_para.canvas_index = tmp.canvas_index;
		ge2d_config->dst_para.format = tmp.ge2d_color_index;
		dst_addr[0] = tmp.phy_addr[0];
		dst_stride[0] = tmp.stride[0];

		ge2d_log_dbg("ge2d: dst-->type: osd%d, format: 0x%x !!\n",
			     ge2d_config->dst_para.mem_type - CANVAS_OSD0,
			     ge2d_config->dst_para.format);

		top = ge2d_config->dst_para.top;
		left = ge2d_config->dst_para.left;
		width = ge2d_config->dst_para.width;
		height = ge2d_config->dst_para.height;
		if ((left + width > tmp.xres) || (top + height > tmp.yres)) {
			ge2d_log_dbg("ge2d error: dst: osd%d, out of range\n",
				     ge2d_config->dst_para.mem_type -
				     CANVAS_OSD0);
			return -1;
		}
		ge2d_config->dst_para.width = tmp.xres;
		ge2d_config->dst_para.height = tmp.yres;
		ge2d_log_dbg("ge2d osd phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
			     dst_addr[0],
			dst_stride[0],
			ge2d_config->dst_para.format);
		break;
	case  CANVAS_ALLOC:
		top = ge2d_config->dst_para.top;
		left = ge2d_config->dst_para.left;
		width = ge2d_config->dst_para.width;
		height = ge2d_config->dst_para.height;
		if ((left + width > ge2d_config->dst_planes[0].w) ||
		    (top + height > ge2d_config->dst_planes[0].h)) {
			ge2d_log_dbg("ge2d error: dst: alloc, out of range\n");
			return -1;
		}
		/*if (ge2d_config->dst_planes[0].addr ==
		 *		ge2d_config->src_planes[0].addr)
		 *	index = ge2d_config->src_para.canvas_index;
		 * else if (ge2d_config->dst_planes[0].addr ==
		 *		ge2d_config->src2_planes[0].addr)
		 *	index = ge2d_config->src2_para.canvas_index;
		 * else
		 */
		stride_custom = ge2d_config_mem->stride_custom.dst_stride;
		if (ge2d_meson_dev.canvas_status) {
			if (build_ge2d_addr_config_dma
					(context,
					 &ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 dst_addr,
					 dst_stride,
					 stride_custom,
					 DMA_FROM_DEVICE,
					 AML_GE2D_DST) < 0) {
				ge2d_log_err("%s ge2d dst addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_log_dbg("ge2d dst dma alloc phy_addr:0x%lx,stride=0x%x,format:0x%x\n",
				     dst_addr[0],
				     dst_stride[0],
				     ge2d_config->dst_para.format);
		} else {
			if (build_ge2d_config_ex_dma
					(context,
					 &ge2d_config->dst_planes[0],
					 ge2d_config->dst_para.format,
					 stride_custom,
					 DMA_FROM_DEVICE,
					 AML_GE2D_DST) < 0) {
				ge2d_log_err("%s ge2d dst addr config failed\n",
					     __func__);
				return -1;
			}
			ge2d_config->dst_para.canvas_index = 0;
			ge2d_log_dbg("ge2d: dst dma alloc,format:0x%x\n",
				     ge2d_config->dst_para.format);
		}
		break;
	default:
		break;
	}

	ge2dgen_rendering_dir(context, ge2d_config->src_para.x_rev,
			      ge2d_config->src_para.y_rev,
			      ge2d_config->dst_para.x_rev,
			      ge2d_config->dst_para.y_rev,
			      ge2d_config->dst_xy_swap);
	ge2dgen_const_color(context, ge2d_config->alu_const_color);

	ge2dgen_src(context, ge2d_config->src_para.canvas_index,
		    ge2d_config->src_para.format,
		    src_addr,
		    src_stride);
	ge2dgen_src_clip(context, ge2d_config->src_para.left,
			 ge2d_config->src_para.top,
			 ge2d_config->src_para.width,
			 ge2d_config->src_para.height);
	ge2dgen_src_key(context, ge2d_config->src_key.key_enable,
			ge2d_config->src_key.key_color,
			ge2d_config->src_key.key_mask,
			ge2d_config->src_key.key_mode);
#ifdef CONFIG_GE2D_SRC2
	ge2dgent_src_gbalpha(context, ge2d_config->src1_gb_alpha,
			     ge2d_config->src2_gb_alpha);
#else
	ge2dgent_src_gbalpha(context, ge2d_config->src1_gb_alpha, 0);
#endif
	ge2dgen_src_color(context, ge2d_config->src_para.color);

	ge2dgen_src2(context, ge2d_config->src2_para.canvas_index,
		     ge2d_config->src2_para.format,
		     src2_addr,
		     src2_stride);
	ge2dgen_src2_clip(context, ge2d_config->src2_para.left,
			  ge2d_config->src2_para.top,
			  ge2d_config->src2_para.width,
			  ge2d_config->src2_para.height);

	ge2dgen_dst(context, ge2d_config->dst_para.canvas_index,
		    ge2d_config->dst_para.format,
		    dst_addr,
		    dst_stride);
	ge2dgen_dst_clip(context, ge2d_config->dst_para.left,
			 ge2d_config->dst_para.top,
			 ge2d_config->dst_para.width,
			 ge2d_config->dst_para.height,
			 DST_CLIP_MODE_INSIDE);

	src1_gen_cfg = ge2d_wq_get_src_gen(context);
	src1_gen_cfg->fill_mode = ge2d_config->src_para.fill_mode;
	src1_gen_cfg->chfmt_rpt_pix = 0;
	src1_gen_cfg->cvfmt_rpt_pix = 0;
	/* src1_gen_cfg->clipx_start_ex = 0; */
	/* src1_gen_cfg->clipx_end_ex = 1; */
	/* src1_gen_cfg->clipy_start_ex = 1; */
	/* src1_gen_cfg->clipy_end_ex = 1; */

	src2_dst_data_cfg = ge2d_wq_get_dst_data(context);
	src2_dst_data_cfg->src2_def_color = ge2d_config->src2_para.color;

	src2_dst_gen_cfg = ge2d_wq_get_dst_gen(context);
	src2_dst_gen_cfg->src2_fill_mode = ge2d_config->src2_para.fill_mode;

	dp_gen_cfg = ge2d_wq_get_dp_gen(context);

	dp_gen_cfg->src1_vsc_phase0_always_en =
		ge2d_config->src1_hsc_phase0_always_en;
	dp_gen_cfg->src1_hsc_phase0_always_en =
		ge2d_config->src1_vsc_phase0_always_en;
	if (context->config.v_scale_coef_type == FILTER_TYPE_GAU0 ||
	    context->config.v_scale_coef_type == FILTER_TYPE_GAU0_BOT ||
	    context->config.v_scale_coef_type == FILTER_TYPE_GAU1 ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU0 ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU0_BOT ||
	    context->config.h_scale_coef_type == FILTER_TYPE_GAU1) {
		/* 1bit, 0: using minus, 1: using repeat data */
		dp_gen_cfg->src1_hsc_rpt_ctrl = ge2d_config->src1_hsc_rpt_ctrl;
		/* 1bit, 0: using minus  1: using repeat data */
		dp_gen_cfg->src1_vsc_rpt_ctrl = ge2d_config->src1_vsc_rpt_ctrl;
	} else {
		/* 1bit, 0: using minus, 1: using repeat data */
		dp_gen_cfg->src1_hsc_rpt_ctrl = 1;
		/* 1bit, 0: using minus  1: using repeat data */
		dp_gen_cfg->src1_vsc_rpt_ctrl = 1;
	}
	dp_gen_cfg->src1_gb_alpha = ge2d_config->src1_gb_alpha & 0xff;
	dp_gen_cfg->src1_gb_alpha_en = ge2d_config->src1_gb_alpha_en & 1;
#ifdef CONFIG_GE2D_SRC2
	dp_gen_cfg->src2_gb_alpha = ge2d_config->src2_gb_alpha & 0xff;
	dp_gen_cfg->src2_gb_alpha_en = ge2d_config->src2_gb_alpha_en & 1;
#endif
	dp_gen_cfg->src2_key_en = ge2d_config->src2_key.key_enable;
	dp_gen_cfg->src2_key_mode = ge2d_config->src2_key.key_mode;
	dp_gen_cfg->src2_key =   ge2d_config->src2_key.key_color;
	dp_gen_cfg->src2_key_mask = ge2d_config->src2_key.key_mask;

	dp_gen_cfg->bitmask_en = ge2d_config->bitmask_en;
	dp_gen_cfg->bitmask = ge2d_config->bitmask;
	dp_gen_cfg->bytemask_only = ge2d_config->bytemask_only;

	ge2d_cmd_cfg = ge2d_wq_get_cmd(context);

	ge2d_cmd_cfg->src1_fill_color_en = ge2d_config->src_para.fill_color_en;

	ge2d_cmd_cfg->src2_x_rev = ge2d_config->src2_para.x_rev;
	ge2d_cmd_cfg->src2_y_rev = ge2d_config->src2_para.y_rev;
	ge2d_cmd_cfg->src2_fill_color_en =
		ge2d_config->src2_para.fill_color_en;
#ifdef CONFIG_GE2D_SRC2
	ge2d_cmd_cfg->src2_cmult_ad = ge2d_config->src2_cmult_ad;
#endif

	ge2d_cmd_cfg->vsc_phase_slope = ge2d_config->vsc_phase_slope;
	ge2d_cmd_cfg->vsc_ini_phase = ge2d_config->vf_init_phase;
	ge2d_cmd_cfg->vsc_phase_step = ge2d_config->vsc_start_phase_step;
	ge2d_cmd_cfg->vsc_rpt_l0_num = ge2d_config->vf_rpt_num;

	/* let internal decide */
	ge2d_cmd_cfg->hsc_phase_slope = ge2d_config->hsc_phase_slope;
	ge2d_cmd_cfg->hsc_ini_phase = ge2d_config->hf_init_phase;
	ge2d_cmd_cfg->hsc_phase_step = ge2d_config->hsc_start_phase_step;
	ge2d_cmd_cfg->hsc_rpt_p0_num = ge2d_config->hf_rpt_num;
	ge2d_cmd_cfg->src1_cmult_asel = ge2d_config->src1_cmult_asel;
	ge2d_cmd_cfg->src2_cmult_asel = ge2d_config->src2_cmult_asel;
	context->config.update_flag = UPDATE_ALL;
	/* context->config.src1_data.ddr_burst_size_y = 3; */
	/* context->config.src1_data.ddr_burst_size_cb = 3; */
	/* context->config.src1_data.ddr_burst_size_cr = 3; */
	/* context->config.src2_dst_data.ddr_burst_size= 3; */
	memcpy(&context->config.matrix_custom, &ge2d_config_mem->matrix_custom,
	       sizeof(struct ge2d_matrix_s));
	return  0;
}

int ge2d_buffer_alloc(struct ge2d_dmabuf_req_s *ge2d_req_buf)
{
	struct device *dev;

	dev = &ge2d_manager.pdev->dev;
	return ge2d_dma_buffer_alloc(ge2d_manager.buffer,
		dev, ge2d_req_buf);
}

int ge2d_buffer_export(struct ge2d_dmabuf_exp_s *ge2d_exp_buf)
{
	return ge2d_dma_buffer_export(ge2d_manager.buffer, ge2d_exp_buf);
}

int ge2d_buffer_free(int index)
{
	return ge2d_dma_buffer_free(ge2d_manager.buffer, index);
}

void ge2d_buffer_dma_flush(int dma_fd)
{
	struct device *dev;

	dev = &ge2d_manager.pdev->dev;
	ge2d_dma_buffer_dma_flush(dev, dma_fd);
}

void ge2d_buffer_cache_flush(int dma_fd)
{
	struct device *dev;

	dev = &ge2d_manager.pdev->dev;
	ge2d_dma_buffer_cache_flush(dev, dma_fd);
}

static int ge2d_buffer_get_phys(struct aml_dma_cfg *cfg, unsigned long *addr)
{
	/*coverity[null_field] ge2d_manager.buffer is registered in probe*/
	return ge2d_dma_buffer_get_phys(ge2d_manager.buffer, cfg, addr);
}

int ge2d_ioctl_attach_dma_fd(struct ge2d_context_s *wq,
			     struct ge2d_dmabuf_attach_s *dma_attach)
{
	int ret = -1;
	enum dma_data_direction dir;
	int dma_fd, i;

	if (!dma_attach) {
		ge2d_log_err("dma_attach is null\n");
		return -EINVAL;
	}

	for (i = 0; i < MAX_PLANE; i++) {
		dma_fd = dma_attach->dma_fd[i];
		if (dma_fd > 0) {
			struct ge2d_dma_cfg_s *cfg = NULL;
			struct aml_dma_cfg *dma_cfg = NULL;

			cfg = ge2d_wq_get_dma_cfg(wq,
						  dma_attach->data_type, i);
			if (!cfg)
				return -1;
			cfg->dma_used[i] = 1;
			dma_cfg = kzalloc(sizeof(*dma_cfg), GFP_KERNEL);
			if (!dma_cfg) {
				ge2d_log_err("%s, kzalloc error\n", __func__);
				return ret;
			}
			cfg->dma_cfg = dma_cfg;

			switch (dma_attach->data_type) {
			case AML_GE2D_SRC:
				dir = DMA_TO_DEVICE;
				break;
			case AML_GE2D_SRC2:
				dir = DMA_TO_DEVICE;
				break;
			case AML_GE2D_DST:
				dir = DMA_FROM_DEVICE;
				break;
			default:
				ge2d_log_err("%s, data_type %d error\n",
					     __func__, dma_attach->data_type);
				dir = DMA_BIDIRECTIONAL;
				break;
			}
			dma_cfg->fd = dma_fd;
			dma_cfg->dev = &ge2d_manager.pdev->dev;
			dma_cfg->dir = dir;

			ret = ge2d_dma_buffer_map(dma_cfg);
			if (ret < 0) {
				kfree(dma_cfg);
				pr_err("gdc_dma_buffer_map failed i=%d\n", i);
				return ret;
			}
		}
	}

	return ret;
}

void ge2d_ioctl_detach_dma_fd(struct ge2d_context_s *wq,
			      enum ge2d_data_type_e data_type)
{
	int i;

	for (i = 0; i < MAX_PLANE; i++) {
		struct ge2d_dma_cfg_s *cfg = NULL;
		struct aml_dma_cfg *dma_cfg = NULL;

		cfg = ge2d_wq_get_dma_cfg(wq, data_type, i);
		if (!cfg)
			return;

		dma_cfg = cfg->dma_cfg;
		if (dma_cfg && cfg->dma_used[i]) {
			ge2d_dma_buffer_unmap(dma_cfg);

			cfg->dma_used[i] = 0;
			kfree(dma_cfg);
		}
	}
}

struct ge2d_context_s *create_ge2d_work_queue(void)
{
	struct ge2d_context_s *ge2d_work_queue;
	int  empty;

	if (!ge2d_manager.probe)
		return NULL;
	ge2d_work_queue = kzalloc(sizeof(*ge2d_work_queue), GFP_KERNEL);
	if (!ge2d_work_queue) {
		ge2d_log_err("can't create work queue\n");
		return NULL;
	}

	ge2d_work_queue->config.h_scale_coef_type = FILTER_TYPE_BILINEAR;
	ge2d_work_queue->config.v_scale_coef_type = FILTER_TYPE_BILINEAR;
	ge2d_work_queue->ge2d_request_exit = 0;

	INIT_LIST_HEAD(&ge2d_work_queue->work_queue);
	INIT_LIST_HEAD(&ge2d_work_queue->free_queue);
	init_waitqueue_head(&ge2d_work_queue->cmd_complete);
	/* ge2d_work_queue is from kzalloc, lock memory is zeroed;
	 * keep spin_lock_init for kernel convention
	 */
	/*coverity[useless_call]*/
	spin_lock_init(&ge2d_work_queue->lock);  /* for process lock. */
	/* put this process queue  into manager queue list. */
	/* maybe process queue is changing . */
	spin_lock(&ge2d_manager.event.sem_lock);
	empty = list_empty(&ge2d_manager.process_queue);
	list_add_tail(&ge2d_work_queue->list, &ge2d_manager.process_queue);
	spin_unlock(&ge2d_manager.event.sem_lock);
	return ge2d_work_queue; /* find it */
}
EXPORT_SYMBOL(create_ge2d_work_queue);

int  destroy_ge2d_work_queue(struct ge2d_context_s *ge2d_work_queue)
{
	struct ge2d_queue_item_s *pitem, *tmp;
	struct ge2d_context_s *ctx;
	struct list_head		*head;
	bool found = false;
	int timeout = 0;

	if (!ge2d_work_queue)
		return -EINVAL;

	spin_lock(&ge2d_manager.event.sem_lock);
	/*coverity[null_field] process_queue is a valid list head, macro expansion misjudged*/
	list_for_each_entry(ctx, &ge2d_manager.process_queue, list) {
		if (ctx == ge2d_work_queue) {
			found = true;
			break;
		}
	}

	if (!found) {
		/* already destroyed */
		spin_unlock(&ge2d_manager.event.sem_lock);
		ge2d_log_err("ge2d_work_queue %p already destroyed by %s\n",
			     ge2d_work_queue, current->comm);
		return 0;
	}

	list_del_init(&ge2d_work_queue->list);
	spin_unlock(&ge2d_manager.event.sem_lock);
	/* first detach it from the process queue,then delete it . */
	/* maybe process queue is changing .so we lock it. */

	mutex_lock(&ge2d_manager.event.destroy_lock);
	if (ge2d_manager.current_wq == ge2d_work_queue &&
	    ge2d_work_queue->ge2d_state == GE2D_STATE_RUNNING) {
		ge2d_work_queue->ge2d_request_exit = 1;
		mutex_unlock(&ge2d_manager.event.destroy_lock);
		timeout =
		  wait_for_completion_timeout(&ge2d_manager.event
					      .process_complete,
					      msecs_to_jiffies(2000));
		if (!timeout)
			ge2d_log_err("wait timeout\n");
		/* condition so complex ,simplify it . */
		ge2d_manager.last_wq = NULL;
	} else {
		mutex_unlock(&ge2d_manager.event.destroy_lock);
	}
	/* we can delete it safely. */

	head = &ge2d_work_queue->work_queue;
	/*coverity[null_field] head is a valid list head, macro expansion misjudged*/
	list_for_each_entry_safe(pitem, tmp, head, list) {
		/*coverity[null_field] pitem is a valid list entry*/
		list_del(&pitem->list);
		kfree(pitem);
	}
	head = &ge2d_work_queue->free_queue;
	/*coverity[null_field] head is a valid list head, macro expansion misjudged*/
	list_for_each_entry_safe(pitem, tmp, head, list) {
		/*coverity[null_field] pitem is a valid list entry*/
		list_del(&pitem->list);
		kfree(pitem);
	}
	/* release clut8 table memory */
	if (ge2d_work_queue->config.clut8_table.data &&
	    ge2d_work_queue->config.clut8_table.count)
		kfree(ge2d_work_queue->config.clut8_table.data);

	kfree(ge2d_work_queue);
	return 0;
}
EXPORT_SYMBOL(destroy_ge2d_work_queue);

int ge2d_irq_init(int irq)
{
	ge2d_manager.irq_num = request_irq(irq,
					   ge2d_wq_handle,
					   IRQF_SHARED,
					   "ge2d",
					   (void *)&ge2d_manager);
	if (ge2d_manager.irq_num < 0) {
		ge2d_log_err("ge2d request irq error\n");
		return -1;
	}

	return 0;
}

int ge2d_wq_init(struct platform_device *pdev, int irq, struct clk *clk)
{
	ge2d_manager.pdev = pdev;
	ge2d_irq = irq;
	ge2d_clk = clk;

	ge2d_log_dbg("ge2d: pdev=%p, irq=%d, clk=%p\n",
		     pdev, irq, clk);

#ifndef CONFIG_AMLOGIC_FREERTOS
	if (ge2d_irq_init(irq) < 0)
		return -1;
#endif

	/* prepare bottom half */
	/* ge2d_manager is a static struct, sem_lock memory is zeroed;
	 * keep spin_lock_init for kernel convention
	 */
	/*coverity[useless_call]*/
	spin_lock_init(&ge2d_manager.event.sem_lock);
	init_completion(&ge2d_manager.event.cmd_in_com);
	init_waitqueue_head(&ge2d_manager.event.cmd_complete);
	init_completion(&ge2d_manager.event.process_complete);
	spin_lock(&ge2d_manager.event.sem_lock);
	INIT_LIST_HEAD(&ge2d_manager.process_queue);
	spin_unlock(&ge2d_manager.event.sem_lock);
	mutex_init(&ge2d_manager.event.destroy_lock);
	ge2d_manager.last_wq = NULL;
	ge2d_manager.ge2d_thread = NULL;
	ge2d_manager.buffer = ge2d_dma_buffer_create();
	if (!ge2d_manager.buffer)
		return -1;

	INIT_WORK(&clk_work, clk_work_func);
	if (ge2d_start_monitor()) {
		ge2d_log_err("ge2d create thread error\n");
		return -1;
	}
	ge2d_manager.probe = 1;

	if (ge2d_meson_dev.chip_type == MESON_CPU_MAJOR_ID_T6X) {
		mdc_sys_reg = ioremap(MDC_SYS_BASE_ADDR, 0x2000);
		if (!mdc_sys_reg)
			ge2d_log_err("mdc_sys reg ioremap failed\n");
	}
	return 0;
}

int ge2d_wq_deinit(void)
{
	ge2d_stop_monitor();
	ge2d_log_info("deinit ge2d device\n");
	if (ge2d_manager.irq_num >= 0) {
		free_irq(ge2d_manager.irq_num, &ge2d_manager);
		ge2d_manager.irq_num = -1;
	}
	ge2d_irq = -1;
	clk_disable_unprepare(ge2d_clk);
	ge2d_dma_buffer_destroy(ge2d_manager.buffer);
	ge2d_manager.buffer = NULL;
	ge2d_manager.pdev = NULL;
	return  0;
}

/* GE2D DMC access callback func */
#if IS_ENABLED(CONFIG_AMLOGIC_DMC_DEV_ACCESS)
static int ge2d_port_id;
static char *ge2d_port_name = "GE2D";

void ge2d_fill_bytes(unsigned long addr, unsigned int size, char val)
{
	struct ge2d_context_s *context = NULL;
	struct config_para_ex_s ge2d_config;
	int canvas = 0;
	unsigned int w = size, h = 1;

	if (!addr || !size)
		return;

	ge2d_log_dbg("%s, addr:0x%lx size:%d val:0x%x\n",
		     __func__, addr, size, val);
	context = create_ge2d_work_queue();
	if (!context) {
		ge2d_log_err("%s error\n", __func__);
		return;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
	canvas = canvas_pool_map_alloc_canvas("ge2d_fill_bytes");
	if (canvas < 0) {
		ge2d_log_err("%s, alloc canvas error\n", __func__);
		goto release_context;
	}
	canvas_config(canvas, addr, w, h,
		      CANVAS_ADDR_NOWRAP,
		      CANVAS_BLKMODE_LINEAR);
#endif
	memset(&ge2d_config, 0, sizeof(struct config_para_ex_s));
	ge2d_config.alu_const_color = 0;
	ge2d_config.bitmask_en = 0;
	ge2d_config.src1_gb_alpha = 0;
	ge2d_config.dst_xy_swap = 0;
	ge2d_config.src_planes[0].addr = addr;
	ge2d_config.src_planes[0].w = w;
	ge2d_config.src_planes[0].h = h;
	ge2d_config.dst_planes[0].addr = addr;
	ge2d_config.dst_planes[0].w = w;
	ge2d_config.dst_planes[0].h = h;
	ge2d_config.src_key.key_enable = 0;
	ge2d_config.src_key.key_mask = 0;
	ge2d_config.src_key.key_mode = 0;
	ge2d_config.src_para.canvas_index = canvas;
	ge2d_config.src_para.mem_type = CANVAS_TYPE_INVALID;
	ge2d_config.src_para.format = GE2D_FORMAT_S8_Y;
	ge2d_config.src_para.fill_color_en = 0;
	ge2d_config.src_para.fill_mode = 0;
	ge2d_config.src_para.x_rev = 0;
	ge2d_config.src_para.y_rev = 0;
	ge2d_config.src_para.color = 0;
	ge2d_config.src_para.top = 0;
	ge2d_config.src_para.left = 0;
	ge2d_config.src_para.width = w;
	ge2d_config.src_para.height = h;
	ge2d_config.src2_para.mem_type = CANVAS_TYPE_INVALID;
	ge2d_config.dst_para.canvas_index = canvas;
	ge2d_config.dst_para.mem_type = CANVAS_TYPE_INVALID;
	ge2d_config.dst_para.format = GE2D_FORMAT_S8_Y;
	ge2d_config.dst_para.fill_color_en = 0;
	ge2d_config.dst_para.fill_mode = 0;
	ge2d_config.dst_para.x_rev = 0;
	ge2d_config.dst_para.y_rev = 0;
	ge2d_config.dst_para.color = 0;
	ge2d_config.dst_para.top = 0;
	ge2d_config.dst_para.left = 0;
	ge2d_config.dst_para.width = w;
	ge2d_config.dst_para.height = h;
	if (ge2d_context_config_ex(context, &ge2d_config) < 0) {
		ge2d_log_err("%s, ge2d config error\n", __func__);
		goto release_canvas;
	}
	fillrect(context, 0, 0, w, h, 0);

release_canvas:
#ifdef CONFIG_AMLOGIC_MEDIA_CANVAS
	canvas_pool_map_free_canvas(canvas);
release_context:
#endif
	destroy_ge2d_work_queue(context);
}

static int ge2d_dmc_access_notify(struct notifier_block *nb,
				 unsigned long id, void *data)
{
	unsigned long addr, size;
	struct dmc_dev_access_data *tmp = (struct dmc_dev_access_data *)data;

	if (ge2d_port_id == id) {
		addr = tmp->addr;
		size = tmp->size;
		ge2d_fill_bytes(addr, size, 0);
	}

	return 0;
}

static struct notifier_block ge2d_dmc_access_nb = {
	.notifier_call = ge2d_dmc_access_notify,
};

void dmc_ge2d_test_notifier(void)
{
	ge2d_port_id = register_dmc_dev_access_notifier(ge2d_port_name,
							&ge2d_dmc_access_nb);
}
#endif

