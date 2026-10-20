// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/version.h>
#include <linux/string.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/mutex.h>
#include <linux/cdev.h>
#include <linux/uaccess.h>
#include <linux/timer.h>
#include <linux/delay.h>
#include <linux/major.h>
#include <linux/sched.h>
#include <linux/vmalloc.h>
#include <linux/types.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/platform_device.h>
#include <linux/moduleparam.h>
#include <linux/timer.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>
#include <linux/of_reserved_mem.h>
#include <linux/cma.h>
#include <linux/dma-map-ops.h>
#include <linux/dma-mapping.h>
#include <linux/dma-buf.h>
#include <linux/compat.h>
#include <linux/sched/clock.h>
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/vout/backlight/aml_ldim.h>
#include <linux/amlogic/media/vout/backlight/aml_bl.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include <linux/amlogic/media/vout/backlight/aml_bl_notify.h>
#include <linux/amlogic/media/vout/backlight/backlight.h>
#include <linux/amlogic/media/vout/lcd/lcd_vout.h>

#include <linux/amlogic/media/vout/panel_utils/aml_model.h>
#include <linux/amlogic/media/vout/backlight/ldim_fw.h>
// #include "../../lcd_common.h"
#include "ldim_drv.h"
#include "ldim_reg.h"
#include "ldim_dev_drv.h"
#include "abcon/ldim_abcon.h"
#include "../bl_regs.h"

#define AML_LDIM_DEV_NAME            "aml_ldim"

unsigned char ldim_debug_print;
unsigned char ldim_print_en;
unsigned int default_transmit_dly_cnt = 5;

struct ldim_dev_s {
	struct ldim_drv_data_s *data;

	struct vpu_dev_s *vpu_dev;
	struct cdev   cdev;
	struct device *dev;
	dev_t aml_ldim_devno;
	struct class *aml_ldim_clsp;
	struct cdev *aml_ldim_cdevp;
};

static unsigned char current_switch_cnt;
static struct ldim_dev_s ldim_dev;
static struct aml_ldim_driver_s ldim_driver;

static spinlock_t ldim_isr_lock;
static spinlock_t rdma_ldim_isr_lock;
static spinlock_t ldim_pwm_vs_isr_lock;

static int ldim_on_init(void);
static int ldim_power_on(void);
static int ldim_power_off(void);
static int ldim_set_level(unsigned int level);
static void ldim_test_ctrl(int flag);
static void ldim_ld_sel_ctrl(int flag);
static void ldim_pwm_vs_update(void);
static void ldim_config_print(void);

char *fw_pq;

static struct ldim_config_s ldim_config = {
	.hsize = 3840,
	.vsize = 2160,
	.seg_row = 1,
	.seg_col = 1,
	.bl_mode = 1,
	.dev_index = 0xff,
	.rgb = 0,
	.zone_num = 1,
};

static struct ldim_rmem_s ldim_rmem = {
	.flag = 0,
	.rsv_mem_paddr = 0,
	.rsv_mem_size = 0x100000,
};

static struct aml_ldim_driver_s ldim_driver = {
	.valid_flag = 0, /* default invalid, active when bl_ctrl_method=ldim */
	.static_pic_flag = 0,
	.vsync_change_flag = 0,
	.duty_update_flag = 0,
	.in_vsync_flag = 0,
	.transmit_div_en = 1,
	.transmit_div = 0,
	.transmit_div_status = 0,
	.bk_fw_sel = 0,
	.bl_update_pre = 0,
	.transmit_dly_cnt = 5,

	.init_on_flag = 0,
	.func_en = 1,
	.level_idx = 0,
	.peak_level = 0,
	.rgb_level = 0,
	.demo_mode = 0,
	.black_frm_en = 0,
	.ld_sel = 1,
	.func_bypass = 0,
	.dev_transmit_bypass = 0,
	.brightness_bypass = 1,
	.test_bl_en = 0,
	.test_bl_cnt = 30,
	.load_db_en = 1,
	.level_update = 0,
	.resolution_update = 0,
	.debug_ctrl = 0,

	.state = LDIM_STATE_LD_EN,
	.data_min = LD_DATA_MIN,
	.data_max = LD_DATA_MAX,
	.brightness_level = 0,
	.litgain = LD_DATA_MAX,
	.dbg_vs_cnt = 0,
	.irq_cnt = 0,
	.pwm_vs_irq_cnt = 0,
	.pwm_vs_irq_err_cnt = 0,
	.pwm_vs_irq_time_pre = 0,
	.arithmetic_time = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
	.xfer_time = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
	.fw_time = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
	.time_msr_en = 0,
	.level_curve = {{0, 100}, {1024, 1024}, {2048, 2048}, {3072, 3072}, {4095, 4095}},

	.pqdata = NULL,
	.data = NULL,
	.conf = &ldim_config,
	.dev_drv = NULL,

	.fw = NULL,
	.cus_fw = NULL,

	.test_matrix = NULL,
	.local_bl_matrix = NULL,
	.bl_matrix_cur = NULL,
	.bl_matrix_pre = NULL,

	.init = ldim_on_init,
	.power_on = ldim_power_on,
	.power_off = ldim_power_off,
	.set_level = ldim_set_level,
	.test_ctrl = ldim_test_ctrl,
	.ld_sel_ctrl = ldim_ld_sel_ctrl,
	.pwm_vs_update = ldim_pwm_vs_update,
	.config_print = ldim_config_print,
	.trig_param = {
		.spi_tbuf_size = 0,
		.spi_tx_clk = 0,
		.spi_tx_line_cost = 0,
		.spi_trig_line = 0,
		.cs2clk_delay_ns = 0,
		.ldc_trig_line = 0,
		.line_time_ns = 0,
		.line_total_cnt = 0,
		.lost_frame_cnt = 0,
		.ldc_trig_line_margin = 50,
		.over_total_flag = 0,
	},
};

struct aml_ldim_driver_s *aml_ldim_get_driver(void)
{
	return &ldim_driver;
}

void ldim_delay(int ms)
{
	if (ms > 0 && ms < 20)
		usleep_range(ms * 1000, ms * 1000 + 1);
	else if (ms > 20)
		msleep(ms);
}

static int ldim_on_init(void)
{
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);

	if (!bdrv)
		return -1;

	aml_ldim_interrupts_init();

	if (bdrv->state & BL_STATE_BL_ON) {
		ldim_driver.init_on_flag = 1;
		ldim_driver.level_update = 1;
		ldim_driver.state |= LDIM_STATE_POWER_ON;
	}

	lcd_resource_ready(bdrv->index, LCD_RES_BACKLIGHT, bdrv->bconf.index);

	return 0;
}

static int ldim_power_on(void)
{
	struct ldim_fw_s *fw = aml_ldim_get_fw();

	if (ldim_driver.init_on_flag) {
		LDIMPR("%s: already power on, exit\n", __func__);
		return 0;
	}
	LDIMPR("%s\n", __func__);

	if (fw && ldim_driver.dev_drv) {
		fw->fw_ctrl |= FW_CTRL_RESUME;
		if (ldim_driver.dev_drv->spi_conf.trig_mode == SPI_TRIG_LINE_N)
			ldim_wr_vcbus(VPP_INT_LINE_NUM, ldim_driver.dev_drv->spi_conf.vs2cs_delay);

		LDIMPR("%s: fw_resume\n", __func__);
	}

	ldim_trig_line_update(&ldim_driver);

	if (ldim_driver.dev_drv && ldim_driver.dev_drv->power_on)
		ldim_driver.dev_drv->power_on(&ldim_driver);

	ldim_driver.black_frm_en = 0;
	ldim_driver.level_update = 1;
	ldim_driver.state |= LDIM_STATE_POWER_ON;
	ldim_driver.transmit_dly_cnt = default_transmit_dly_cnt;

	/*init_on_flag should be set behind power_on*/
	ldim_driver.init_on_flag = 1;

	return 0;
}

static int ldim_power_off(void)
{
	struct ldim_fw_s *fw = aml_ldim_get_fw();

	if (ldim_driver.init_on_flag == 0) {
		LDIMPR("%s: already power off, exit\n", __func__);
		return 0;
	}
	LDIMPR("%s\n", __func__);

	if (fw && fw->fw_cmd)
		fw->fw_cmd(fw, CMD_PWROFF, NULL);

	ldim_driver.state &= ~LDIM_STATE_POWER_ON;
	ldim_driver.init_on_flag = 0;
	ldim_driver.state &= ~LDIM_STATE_TRANSMIT_EN;

	if (ldim_driver.dev_drv &&
		ldim_driver.dev_drv->dev_transmit_stop)
		ldim_driver.dev_drv->dev_transmit_stop();

	if (ldim_driver.dev_drv && ldim_driver.dev_drv->power_off)
		ldim_driver.dev_drv->power_off(&ldim_driver);

	return 0;
}

static unsigned int interpolate(unsigned int pdim,
				unsigned int x0,
				unsigned int y0,
				unsigned int x1,
				unsigned int y1)
{
	if (x0 == x1)
		return y0;

	return y0 + (pdim - x0) * (y1 - y0) / (x1 - x0);
}

static unsigned int ldim_level_curve_mapping(struct aml_ldim_driver_s *ldim_driver,
						unsigned int level)
{
	unsigned int x0, x1, y0, y1,
		 x2, y2, x3, y3, x4, y4;

	x0 = ldim_driver->level_curve[0][0];
	y0 = ldim_driver->level_curve[0][1];
	x1 = ldim_driver->level_curve[1][0];
	y1 = ldim_driver->level_curve[1][1];
	x2 = ldim_driver->level_curve[2][0];
	y2 = ldim_driver->level_curve[2][1];
	x3 = ldim_driver->level_curve[3][0];
	y3 = ldim_driver->level_curve[3][1];
	x4 = ldim_driver->level_curve[4][0];
	y4 = ldim_driver->level_curve[4][1];

	if (level <= x1)
		level = interpolate(level, x0, y0, x1, y1);
	else if (level <= x2)
		level = interpolate(level, x1, y1, x2, y2);
	else if (level <= x3)
		level = interpolate(level, x2, y2, x3, y3);
	else if (level <= x4)
		level = interpolate(level, x3, y3, x4, y4);

	return level;
}

static int ldim_set_level(unsigned int level)
{
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);
	struct ldim_dev_driver_s *dev_drv = ldim_driver.dev_drv;
	unsigned int level_max, level_min;

	if (ldim_driver.init_on_flag == 0) {
		LDIMWARN("%s: init_on_flag is 0\n", __func__);
		return -1;
	}

	if (!dev_drv) {
		LDIMERR("%s: dev_drv is null\n", __func__);
		return -1;
	}

	ldim_driver.brightness_level = level;

	level_max = bdrv->bconf.level_max;
	level_min = bdrv->bconf.level_min;

	level = ((level - level_min) * (ldim_driver.data_max - ldim_driver.data_min)) /
		(level_max - level_min) + ldim_driver.data_min;

	level = ldim_level_curve_mapping(&ldim_driver, level);

	if (dev_drv->brightness_mode) {
		dev_drv->dim_pdim = level;
	} else {
		level &= 0xfff;
		ldim_driver.litgain = (unsigned int)level;
		if (ldim_driver.fw && ldim_driver.fw->param)
			ldim_driver.fw->param->litgain = ldim_driver.litgain;
		ldim_driver.level_update = 1;
	}

	return 0;
}

static void ldim_test_ctrl(int flag)
{
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);

	if (!bdrv || !bdrv->data) {
		LDIMPR("%s: invalid bl driver data\n", __func__);
		return;
	}

	if (bdrv->data->chip_type >= BL_CHIP_T7)
		return;

	if (flag) /* when enable lcd bist pattern, bypass ldim function */
		ldim_driver.func_bypass = 1;
	else
		ldim_driver.func_bypass = 0;
	LDIMPR("%s: ldim_func_bypass = %d\n",
	       __func__, ldim_driver.func_bypass);
}

static void ldim_ld_sel_ctrl(int flag)
{
	LDIMPR("%s: ld_sel: %d\n", __func__, flag);
	if (flag) {
		ldim_driver.ld_sel = 1;
		ldim_driver.state |= LDIM_STATE_LD_EN;
	} else {
		ldim_driver.ld_sel = 0;
		ldim_driver.state &= ~LDIM_STATE_LD_EN;
	}

	if (ldim_driver.fw) {
		ldim_driver.fw->fw_ctrl &= ~FW_CTRL_LD_SEL;//bit 4
		if (ldim_driver.ld_sel)
			ldim_driver.fw->fw_ctrl |= FW_CTRL_LD_SEL;
	}
}

static void ldim_pwm_vs_update(void)
{
	if (ldim_driver.dev_drv && ldim_driver.dev_drv->pwm_vs_update)
		ldim_driver.dev_drv->pwm_vs_update(&ldim_driver);
}

static void ldim_config_print(void)
{
	if (ldim_driver.dev_drv && ldim_driver.dev_drv->config_print)
		ldim_driver.dev_drv->config_print(&ldim_driver);
}

static void ldim_fw_vsync_update(void)
{
	struct ldim_fw_s *fw = ldim_driver.fw;
	struct ldim_fw_param_s *param;

	if (!fw)
		return;
	if (!fw->param || !fw->param->conf)
		return;

	param = fw->param;
	if (param->conf->func_en != ldim_driver.func_en ||
		param->conf->hsize != ldim_driver.conf->hsize ||
		param->conf->vsize != ldim_driver.conf->vsize ||
		param->res_update != ldim_driver.resolution_update) {
		param->conf->func_en = ldim_driver.func_en;
		param->conf->hsize = ldim_driver.conf->hsize;
		param->conf->vsize = ldim_driver.conf->vsize;
		param->res_update = ldim_driver.resolution_update;

		if (fw->fw_info_update)
			fw->fw_info_update(ldim_driver.fw);

		ldim_driver.resolution_update = 0;
		fw->param->res_update = 0;
	}

	param->vsync_flag = ldim_driver.vsync_change_flag;
}

void ldim_trig_line_update(struct aml_ldim_driver_s *ldim_drv)
{
	struct b_disp_info d_info;
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);
	unsigned int spi_tbuf_size;
	unsigned int spi_tx_clk;
	unsigned int spi_tx_line_cost;
	unsigned int spi_trig_line;
	unsigned int cs2clk_delay_ns;
	unsigned int ldc_trig_line;
	unsigned int line_time_ns;
	unsigned int line_total_cnt;
	unsigned int tx_time_ns;
	unsigned int ldc_trig_line_margin;

	if (!bdrv || !ldim_drv->dev_drv)
		return;

	bl_display_info_acquire(bdrv, &d_info);
	ldim_drv->trig_param.line_time_ns = d_info.line_time_ns;
	ldim_drv->trig_param.line_total_cnt = d_info.v_period;

	spi_tbuf_size = ldim_drv->trig_param.spi_tbuf_size;
	spi_tx_clk = ldim_drv->trig_param.spi_tx_clk;
	spi_trig_line = ldim_drv->trig_param.spi_trig_line;
	cs2clk_delay_ns = ldim_drv->trig_param.cs2clk_delay_ns;
	line_time_ns = ldim_drv->trig_param.line_time_ns;
	line_total_cnt = ldim_drv->trig_param.line_total_cnt;
	ldc_trig_line_margin = ldim_drv->trig_param.ldc_trig_line_margin;

	if (line_time_ns == 0) {
		bl_display_info_acquire(bdrv, &d_info);
		line_time_ns = d_info.line_time_ns;
		ldim_drv->trig_param.line_time_ns = line_time_ns;
		if (line_time_ns == 0) {
			LDIMERR("line_time_ns is 0\n");
			return;
		}
	}

	if (spi_tx_clk == 0) {
		spi_tx_clk = ldim_drv->dev_drv->spi_conf.spi_info[0].max_speed_hz;
		ldim_drv->trig_param.spi_tx_clk = spi_tx_clk;
		if (spi_tx_clk == 0) {
			LDIMERR("spi_tx_clk is 0\n");
			return;
		}
	}

	// 9bits(1Byte + 1spi clk)
	if (ldim_drv->dev_drv->spi_conf.rx_en)
		tx_time_ns = bl_do_div((u64)spi_tbuf_size * 9U * 1000000000ULL, spi_tx_clk); //ns
	else
		tx_time_ns = bl_do_div((u64)spi_tbuf_size * 8U * 1000000000ULL, spi_tx_clk); //ns

	tx_time_ns += cs2clk_delay_ns;
	spi_tx_line_cost = tx_time_ns / line_time_ns;
	ldc_trig_line = spi_trig_line + spi_tx_line_cost + ldc_trig_line_margin;

	if (ldc_trig_line > line_total_cnt) {
		ldim_drv->trig_param.over_total_flag = 1;
		ldc_trig_line = ldc_trig_line - line_total_cnt;
	} else {
		ldim_drv->trig_param.over_total_flag = 0;
	}

	if (ldim_drv->data->ldc_chip_type == LDC_T6X)
		ldim_wr_vcbus_bits(0x5d9f, ldc_trig_line_margin, 0, 14);
		//LDC_REG_INTR_CTRL reg_hw_spi_intr_num

	ldim_drv->trig_param.ldc_trig_line = ldc_trig_line;
	ldim_drv->trig_param.spi_tx_line_cost = spi_tx_line_cost;

	LDIMPR("line_total_cnt=%u, ldc_trig_line=%u,\n"
		"spi_trig_line=%u, spi_tx_line_cost=%u, over_total_flag=%u\n",
		line_total_cnt, ldc_trig_line, spi_trig_line,
		spi_tx_line_cost, ldim_drv->trig_param.over_total_flag);
}

void ldim_vs_arithmetic(struct aml_ldim_driver_s *ldim_drv)
{
	unsigned int size = ldim_config.zone_num;
	struct ldim_fw_s *fw = ldim_drv->fw;
	struct ldim_fw_custom_s *cus_fw = ldim_drv->cus_fw;

	if (!fw || !fw->param || !fw->param->stts || !fw->bl_matrix)
		return;

	if (fw->fw_alg_frm)
		fw->fw_alg_frm(fw);

	if (ldim_drv->vs_wq)
		queue_work(ldim_drv->vs_wq, &ldim_drv->vs_work);

	memcpy(ldim_drv->local_bl_matrix, fw->bl_matrix, size * (sizeof(unsigned int)));

	if (!cus_fw || !cus_fw->bl_matrix || !cus_fw->fw_alg_frm || ldim_drv->debug_ctrl & 0x01)
		return;

	memcpy(cus_fw->bl_matrix, fw->bl_matrix, size * (sizeof(unsigned int)));
	cus_fw->fw_alg_frm(cus_fw);
	if (fw->fw_rmem_duty_set && cus_fw->comp_en)
		fw->fw_rmem_duty_set(cus_fw->bl_matrix);
	if (fw->fw_pq_set && cus_fw->pq_update && fw_pq) {
		fw->fw_pq_set(fw_pq);
		cus_fw->pq_update = 0;
	}
	memcpy(ldim_drv->local_bl_matrix, cus_fw->bl_matrix, size * (sizeof(unsigned int)));
}

/* ******************************************************
 * local dimming function
 * ******************************************************
 */
static void ldim_time_sort_save(unsigned long long *table,
				unsigned long long data)
{
	int i, j;

	for (i = 9; i >= 0; i--) {
		if (data > table[i]) {
			for (j = 0; j < i; j++)
				table[j] = table[j + 1];
			table[i] = data;
			break;
		}
	}
}

atomic_t ldim_inirq_flag = ATOMIC_INIT(0);
u8 ldim_isr_cpuid;

int is_in_ldim_vsync_isr(u8 cur_cpuid)
{
	if (ldim_isr_cpuid != cur_cpuid)
		return 0;
	if (atomic_read(&ldim_inirq_flag) > 0)
		return 1;
	else
		return 0;
}
EXPORT_SYMBOL(is_in_ldim_vsync_isr);

static irqreturn_t ldim_isr(int irq, void *dev_id)
{
	unsigned long long local_time[5];
	unsigned long flags;
	unsigned char frm_cnt;
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);
	struct b_disp_info d_info;
	struct ldim_dev_driver_s *dev_drv = ldim_driver.dev_drv;

	ldim_isr_cpuid = smp_processor_id();
	if (ldim_driver.valid_flag == 0)
		return IRQ_HANDLED;

	if (ldim_driver.init_on_flag == 0)
		return IRQ_HANDLED;

	if (!bdrv) {
		LDIMPR("%s: invalid bl driver\n", __func__);
		return IRQ_HANDLED;
	}

	if (!dev_drv)
		return IRQ_HANDLED;

	if (ldim_driver.time_msr_en)
		local_time[0] = sched_clock();

	ldim_driver.irq_cnt++;
	if (ldim_driver.irq_cnt > 0xfffffff)
		ldim_driver.irq_cnt = 0;

	bl_display_info_acquire(bdrv, &d_info);
	frm_cnt = (unsigned char)d_info.encl_frm_cnt;

	atomic_set(&ldim_inirq_flag, 1);

	spin_lock_irqsave(&ldim_isr_lock, flags);

	ldim_driver.in_vsync_flag = 1;

	if (ldim_driver.dbg_vs_cnt++ >= 300) /* for debug print */
		ldim_driver.dbg_vs_cnt = 0;

	ldim_fw_vsync_update();

	if (ldim_dev.data->vs_arithmetic)
		ldim_dev.data->vs_arithmetic(&ldim_driver);

	if (ldim_driver.time_msr_en) {
		local_time[3] = sched_clock();
		local_time[4] = local_time[3] - local_time[0];
		ldim_time_sort_save(ldim_driver.fw_time, local_time[4]);
	}

	if (ldim_driver.vs_brightness)
		ldim_driver.vs_brightness();

	ldim_driver.in_vsync_flag = 0;

	spin_unlock_irqrestore(&ldim_isr_lock, flags);
	atomic_set(&ldim_inirq_flag, 0);

	if (ldim_driver.data->ldc_chip_type == LDC_T6X)
		ldim_rdma_isr_process(NULL);

	if (ldim_driver.time_msr_en) {
		local_time[1] = sched_clock();
		local_time[2] = local_time[1] - local_time[0];
		ldim_time_sort_save(ldim_driver.arithmetic_time, local_time[2]);
		if (ldim_debug_print & LDIM_DBG_PR_VSYNC_ISR)
			LDIMPR("%s irq_cnt=%d, frm_cnt=%d time: %lld : %lld : %lld\n", __func__,
			ldim_driver.irq_cnt, frm_cnt, local_time[0], local_time[4], local_time[2]);
	}

	return IRQ_HANDLED;
}

static irqreturn_t ldim_pwm_vs_isr(int irq, void *dev_id)
{
	unsigned long flags;
	unsigned long long local_time, diff;
	struct ldim_dev_driver_s *dev_drv = ldim_driver.dev_drv;

	if (ldim_driver.valid_flag == 0)
		return IRQ_HANDLED;

	if (ldim_driver.init_on_flag == 0)
		return IRQ_HANDLED;

	if (!dev_drv || !ldim_driver.pwm_vs_brightness)
		return IRQ_HANDLED;

	ldim_spi_async_busy_proc();

	local_time = sched_clock();
	diff = local_time - ldim_driver.pwm_vs_irq_time_pre;
	ldim_driver.pwm_vs_irq_time_pre = local_time;

	if (dev_drv->ldim_pwm_config.pwm_port == BL_PWM_VS && diff < 3000000) {
		ldim_driver.pwm_vs_irq_err_cnt++;
		return IRQ_HANDLED;
	}

	ldim_driver.pwm_vs_irq_cnt++;
	if (ldim_driver.pwm_vs_irq_cnt > 0xfffffff)
		ldim_driver.pwm_vs_irq_cnt = 0;

	spin_lock_irqsave(&ldim_pwm_vs_isr_lock, flags);

	if (ldim_driver.pwm_vs_brightness)
		ldim_driver.pwm_vs_brightness();

	spin_unlock_irqrestore(&ldim_pwm_vs_isr_lock, flags);

	return IRQ_HANDLED;
}

//static  irqreturn_t ldim_hist_isr(int irq, void *dev_id)
//{
//	return IRQ_HANDLED;
//}

static void ldim_dev_fb_handle(void)
{
	struct ldim_dev_driver_s *dev_drv = ldim_driver.dev_drv;
	int ret;

	if (ldim_driver.dev_transmit_bypass)
		return;

	if (!dev_drv || !dev_drv->dev_fb_handle)
		return;

	ret = dev_drv->dev_fb_handle(&ldim_driver);
	if (ret) {
		/*force update for next vsync*/
		ldim_driver.level_update = 1;
	}
}

static void ldim_dev_transmit_div(void)
{
	struct ldim_dev_driver_s *dev_drv = ldim_driver.dev_drv;
	int fr = vout_frame_rate_measure(1); //1000 multi

	if (!dev_drv || !ldim_driver.fw)
		return;

	if (ldim_driver.transmit_div || fr > 185000) {
		ldim_driver.transmit_div_status = 1;
		if (ldim_config.rgb == 0) {
			if (ldim_driver.fw->param->fw_sel) {
				ldim_driver.bk_fw_sel = ldim_driver.fw->param->fw_sel;
				ldim_driver.fw->param->fw_sel = 0;
			}
		}
		if (ldim_driver.irq_cnt & 0x1) {
			if (dev_drv->dev_transmit_stop)
				dev_drv->dev_transmit_stop();
		} else {
			if (dev_drv->dev_transmit_start)
				dev_drv->dev_transmit_start();
		}
	} else if (ldim_driver.transmit_div_status) {
		ldim_driver.transmit_div_status = 0;
		if (ldim_config.rgb == 0)
			ldim_driver.fw->param->fw_sel = ldim_driver.bk_fw_sel;
		if (dev_drv->dev_transmit_start)
			dev_drv->dev_transmit_start();
	}
}

static void ldim_dev_transmit(int update_flag, unsigned int size)
{
	struct ldim_dev_driver_s *dev_drv = ldim_driver.dev_drv;
	int ret = 0;

	if (!dev_drv)
		return;

	if (ldim_driver.init_on_flag == 0)
		return;

	if (dev_drv->type == LDIM_DEV_TYPE_SPI &&
	    !dev_drv->spi_conf.spi_dev[0])
		return;

	if (!dev_drv->dev_transmit) {
		if (ldim_driver.dbg_vs_cnt == 0)
			LDIMERR("%s: dev_transmit is null\n", __func__);
		return;
	}

	if (ldim_driver.dev_transmit_bypass || ldim_driver.brightness_bypass ||
		ldim_driver.bl_update_pre) {
		if (ldim_driver.state & LDIM_STATE_TRANSMIT_EN) {
			if (dev_drv->dev_transmit_stop)
				ret = dev_drv->dev_transmit_stop();
			if (ret) {
				LDIMPR("dev_transmit_stop ret=%d, ldim_driver.state=0x%x\n",
					ret, ldim_driver.state);
				return;
			}
		}

		complete(&ldim_driver.bl_update_pre_done);
		ldim_driver.state &= ~LDIM_STATE_TRANSMIT_EN;
		return;
	} else if (((ldim_driver.state & LDIM_STATE_TRANSMIT_EN) == 0) &&
		(ldim_driver.transmit_dly_cnt == 0)) {
		if (dev_drv->dev_transmit_start)
			ret = dev_drv->dev_transmit_start();
		if (ret) {
			LDIMPR("dev_transmit_start ret=%d, ldim_driver.state=0x%x\n",
					ret, ldim_driver.state);
		} else {
			ldim_driver.state |= LDIM_STATE_TRANSMIT_EN;
		}
	}

	if (ldim_driver.transmit_dly_cnt) {
		ldim_driver.transmit_dly_cnt--;
		LDIMPR("transmit_dly_cnt=%d\n", ldim_driver.transmit_dly_cnt);
	}

	if (ldim_driver.transmit_div_en &&
		ldim_driver.transmit_dly_cnt == 0)
		ldim_dev_transmit_div();
	if (ldim_driver.transmit_div_status && (ldim_driver.irq_cnt & 0x1))
		return;

	if (ldim_driver.transmit_div_status && (ldim_driver.irq_cnt & 0x1))
		return;

	if (update_flag) {
		dev_drv->dev_transmit(&ldim_driver, ldim_driver.bl_matrix_cur, size);
		memcpy(ldim_driver.bl_matrix_pre, ldim_driver.bl_matrix_cur,
				(size * sizeof(unsigned int)));
	} else {
		if (dev_drv->dev_transmit_dummy)
			dev_drv->dev_transmit_dummy(&ldim_driver);
	}

	ldim_dev_fb_handle();
}

static void ldim_on_vs_brightness(void)
{
	unsigned long long local_time[3];
	unsigned int size, i;
	int update_flag = 0;

	if (ldim_driver.init_on_flag == 0)
		return;

	if (!ldim_driver.bl_matrix_cur)
		return;

	if (ldim_driver.func_bypass)
		return;

	if (ldim_driver.time_msr_en)
		local_time[0] = sched_clock();

	size = ldim_config.zone_num;

	if (ldim_driver.test_bl_en) {
		ldim_test_bl_run();
		memcpy(ldim_driver.bl_matrix_cur, ldim_driver.test_matrix,
		       (size * sizeof(unsigned int)));
	} else {
		if (ldim_driver.black_frm_en) {
			memset(ldim_driver.bl_matrix_cur, 0,
			       (size * sizeof(unsigned int)));
		} else {
			for (i = 0; i < size; i++) {
				ldim_driver.bl_matrix_cur[i] =
					(((ldim_driver.local_bl_matrix[i] * ldim_driver.litgain)
					+ (LD_DATA_MAX / 2)) >> LD_DATA_DEPTH);
			}
		}
	}

	if (ldim_driver.duty_update_flag & 0x01)
		update_flag = memcmp(ldim_driver.bl_matrix_cur, ldim_driver.bl_matrix_pre,
			     (size * sizeof(unsigned int)));
	else
		update_flag = 1;

	ldim_dev_transmit(update_flag, size);

	if (ldim_driver.time_msr_en) {
		local_time[1] = sched_clock();
		local_time[2] = local_time[1] - local_time[0];
		ldim_time_sort_save(ldim_driver.xfer_time, local_time[2]);
	}
}

/* ******************************************************
 * local dimming dummy function for virtual ldim dev
 * ******************************************************
 */
static int ldim_dev_add_virtual_driver(struct aml_ldim_driver_s *ldim_drv)
{
	LDIMPR("%s\n", __func__);
	ldim_drv->init();

	return 0;
}

/* ******************************************************/

static int ldim_open(struct inode *inode, struct file *file)
{
	struct ldim_dev_s *devp;
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);

	if (!bdrv) {
		LDIMERR("%s: bl driver is null\n", __func__);
		return -ENODEV;
	}

	if (bdrv->bconf.method != BL_CTRL_LOCAL_DIMMING)
		LDIMWARN("%s: bconf.method is not ldim!!\n", __func__);

	LDIMPR("%s\n", __func__);
	/* Get the per-device structure that contains this cdev */
	devp = container_of(inode->i_cdev, struct ldim_dev_s, cdev);
	file->private_data = devp;
	return 0;
}

static int ldim_release(struct inode *inode, struct file *file)
{
	LDIMPR("%s\n", __func__);
	file->private_data = NULL;
	return 0;
}

char aml_ldim_get_bbd_state(void)
{
	if (!ldim_driver.fw) {
		LDIMERR("fw is NULL\n");
		return 0;
	}
	return ldim_driver.fw->fw_state & 0x01;
}
EXPORT_SYMBOL(aml_ldim_get_bbd_state);

static long ldim_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	void __user *argp;
	int mcd_nr;
	unsigned char *buf, boost_en = 0, peak_level = 0;
	struct aml_ldim_bin_s ldim_buff;
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);
	unsigned int temp = 0;
	struct ldim_fw_s *fw = aml_ldim_get_fw();
	struct ldim_fw_param_s *param;
	unsigned int *bl_matrix;

	mcd_nr = _IOC_NR(cmd);

	LDIMPR("%s: cmd_dir = 0x%x, cmd_nr = 0x%x\n",
			__func__, _IOC_DIR(cmd), mcd_nr);

	if (!bdrv) {
		LDIMERR("%s: bdrv is null\n", __func__);
		return -1;
	}

	if (bdrv->bconf.ldim_flag == 0) {
		LDIMERR("%s: bconf.ldim_flag is 0 !!\n", __func__);
		return -1;
	}

	if (!ldim_driver.dev_drv) {
		LDIMERR("%s: ldim_driver.dev_drv is null!!\n", __func__);
		return -1;
	}

	/* dev_drv checked above, safe to dereference init_loaded here */
	if (ldim_driver.dev_drv->init_loaded == 0) {
		LDIMERR("%s: dev_drv->init_loaded == 0!!\n", __func__);
		return -1;
	}

	if (!fw) {
		LDIMERR("%s: ldim_driver.fw is null!!\n", __func__);
		return -1;
	}
	param = fw->param;
	if (!param) {
		LDIMERR("%s: fw->param is null!!\n", __func__);
		return -1;
	}

	argp = (void __user *)arg;
	if (fw->fw_cmd) {
		ret = fw->fw_cmd(fw, mcd_nr, argp);
		if (ret)
			return ret;
	}
	switch (mcd_nr) {
	case AML_LDIM_IOC_NR_SET_PQ_INIT:
		if (copy_from_user(&ldim_buff,
				   (void __user *)arg,
				   sizeof(struct aml_ldim_bin_s))) {
			LDIMERR("cp pq_init.bin fail\n");
			return -EFAULT;
		}
		argp = (void __user *)ldim_buff.ptr;
		LDIMPR("index =  0x%x, len=  0x%x\n", ldim_buff.index, ldim_buff.len);

		if (ldim_buff.len == 0 || ldim_buff.len > 0x400000) {
			LDIMERR("pq bin size = %d is invalid!!\n", ldim_buff.len);
			return -EFAULT;
		}

		ldim_driver.pqdata =  kcalloc(ldim_buff.len, sizeof(char), GFP_KERNEL);
		if (!ldim_driver.pqdata) {
			LDIMERR("alloc ldim_driver.pqdata buf fail\n");
			return -EFAULT;
		}

		if (copy_from_user(ldim_driver.pqdata, argp, ldim_buff.len)) {
			LDIMERR("cp pq_init.bin to buf fail\n");
			return -EFAULT;
		}

		param->pq_header = ldim_buff.index;
		param->pq_len = ldim_buff.len;
		param->pq = ldim_driver.pqdata;
		ldim_driver.state |= LDIM_STATE_PQ_INIT;
		break;
	case AML_LDIM_IOC_NR_GET_LEVEL_IDX:
		if (copy_to_user(argp, &ldim_driver.level_idx, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_LEVEL_IDX:
		if ((ldim_driver.state & LDIM_STATE_PQ_INIT) == 0) {
			LDIMPR("please set pq init first!!, do nothing!\n");
			return -EFAULT;
		}

		if (!ldim_driver.pqdata) {
			LDIMERR("ldim_driver.pqdata is null\n");
			return -EFAULT;
		}

		if (copy_from_user(&ldim_driver.level_idx, argp,
				   sizeof(unsigned char))) {
			ret = -EFAULT;
		}

		ldim_driver.fw->param->level = ldim_driver.level_idx;
		ldim_driver.brightness_bypass = 0;

		LDIMPR("%s level_idx=%d\n", __func__, ldim_driver.level_idx);
		break;
	case AML_LDIM_IOC_NR_GET_PEAK_LEVEL:
		if (copy_to_user(argp, &ldim_driver.peak_level, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_PEAK_LEVEL:
		if ((ldim_driver.state & LDIM_STATE_PQ_INIT) == 0) {
			LDIMPR("please set pq init first!!, do nothing!\n");
			return -EFAULT;
		}

		if (!ldim_driver.pqdata || !ldim_driver.fw->param ||
		    !ldim_driver.fw->param->ext_boost) {
			LDIMERR("ldim_driver.pqdata or ext_boost is null\n");
			return -EFAULT;
		}
		if ((ldim_driver.state & LDIM_STATE_PEAK_SUPPORT) == 0) {
			LDIMERR("peak is unsupported!\n");
			return -EFAULT;
		}

		if (copy_from_user(&peak_level, argp, sizeof(unsigned char)))
			ret = -EFAULT;
		if (peak_level >= ldim_driver.fw->param->ext_boost->peak) {
			LDIMERR("peak_level %d is out of lvl_num: %d\n",
				peak_level, ldim_driver.fw->param->ext_boost->peak);
			return -EFAULT;
		}

		ldim_driver.peak_level = peak_level;
		ldim_driver.fw->param->peak_level = peak_level;

		LDIMPR("peak_level=%d\n", ldim_driver.peak_level);
		break;
	case AML_LDIM_IOC_NR_GET_PEAK_SUPT:
		boost_en = (ldim_driver.state & LDIM_STATE_PEAK_SUPPORT) ? 1 : 0;
		if (copy_to_user(argp, &boost_en, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_GET_RGB_LEVEL:
		if (copy_to_user(argp, &ldim_driver.rgb_level, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_RGB_LEVEL:
		if ((ldim_driver.state & LDIM_STATE_PQ_INIT) == 0) {
			LDIMPR("please set pq init first!!, do nothing!\n");
			return -EFAULT;
		}

		if (!ldim_driver.pqdata) {
			LDIMERR("ldim_driver.pqdata is null\n");
			return -EFAULT;
		}

		if (copy_from_user(&ldim_driver.rgb_level, argp,
				   sizeof(unsigned char))) {
			ret = -EFAULT;
		}

		ldim_driver.fw->param->rgb_level = ldim_driver.rgb_level;

		LDIMPR("rgb_level=%d\n", ldim_driver.rgb_level);
		break;
	case AML_LDIM_IOC_NR_GET_MAX_LUM:
		if (!ldim_driver.fw->param->max_lum)
			return -EFAULT;

		if (copy_to_user(argp, ldim_driver.fw->param->max_lum, 256 * sizeof(unsigned int)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_GET_FUNC_EN:
		if (copy_to_user(argp, &ldim_driver.func_en, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_FUNC_EN:
		if (copy_from_user(&ldim_driver.func_en, argp,
				   sizeof(unsigned char))) {
			ret = -EFAULT;
		}
		LDIMPR("%s ldim_driver.func_en=%d!\n", __func__, ldim_driver.func_en);
		break;
	case AML_LDIM_IOC_NR_GET_REMAP_EN:
		if (!param->conf) {
			LDIMERR("%s: fw conf is null!!\n", __func__);
			return -EFAULT;
		}
		if (copy_to_user(argp, &param->conf->remap_en, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_REMAP_EN:
		if (!param->conf) {
			LDIMERR("%s: fw conf is null!!\n", __func__);
			return -EFAULT;
		}
		if (copy_from_user(&param->conf->remap_en, argp,
				   sizeof(unsigned char))) {
			ret = -EFAULT;
		}
		LDIMPR("%s remap_en=%d!\n", __func__, param->conf->remap_en);
		break;
	case AML_LDIM_IOC_NR_GET_DEMOMODE:
		if (copy_to_user(argp, &ldim_driver.demo_mode, sizeof(unsigned char)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_DEMOMODE:
		if (copy_from_user(&ldim_driver.demo_mode, argp,
				   sizeof(unsigned char))) {
			ret = -EFAULT;
		}
		LDIMPR("%s ldim_driver.demo_mode=%d!\n", __func__, ldim_driver.demo_mode);
		break;
	case AML_LDIM_IOC_NR_GET_ZONENUM:
		temp = (ldim_config.seg_col << 8) | ldim_config.seg_row;
		if (copy_to_user(argp, &temp, sizeof(unsigned int)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_GET_BL_MATRIX:
		temp = ldim_config.seg_col * ldim_config.seg_row;
		if (copy_to_user(argp, ldim_driver.bl_matrix_cur, temp * sizeof(unsigned int)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_GET_GLB_HIST:
		if (!param->stts || !param->stts->global_hist) {
			LDIMERR("%s fw->param->stts is null\n", __func__);
			return -EFAULT;
		}
		if (copy_to_user(argp, param->stts->global_hist, 64 * sizeof(unsigned int)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_REMAP_BL:
		temp = ldim_config.seg_col * ldim_config.seg_row;
		bl_matrix = vmalloc(temp * sizeof(unsigned int));
		if (!bl_matrix) {
			LDIMERR("%s vmalloc buf for receive blmatrix failed\n", __func__);
			vfree(bl_matrix);
			return -EFAULT;
		}
		if (copy_from_user(bl_matrix, argp, temp * sizeof(unsigned int))) {
			vfree(bl_matrix);
			return -EFAULT;
		}
		fw->fw_ctrl |= FW_CTRL_BYPASS_REMAP_BL;
		if (fw->fw_rmem_duty_set)
			fw->fw_rmem_duty_set(bl_matrix);
		vfree(bl_matrix);
		break;
	case AML_LDIM_IOC_NR_GET_BL_MAPPING_PATH:
		LDIMPR("get bl_mapping_path is(%s)\n", ldim_driver.dev_drv->bl_mapping_path);
		if (copy_to_user(argp, ldim_driver.dev_drv->bl_mapping_path,
				 0xff)) {
			ret = -EFAULT;
		}
		break;
	case AML_LDIM_IOC_NR_SET_BL_MAPPING:
		if (copy_from_user(&ldim_buff,
				   (void __user *)arg,
				   sizeof(struct aml_ldim_bin_s))) {
			LDIMERR("cp bl_mapping.bin fail\n");
			return -EFAULT;
		}
		argp = (void __user *)ldim_buff.ptr;
		LDIMPR("index =  0x%x, len=  0x%x\n", ldim_buff.index, ldim_buff.len);

		if (ldim_driver.dev_drv->type == LDIM_DEV_TYPE_ABCON) {
			if (ldim_buff.len > (4 * ldim_driver.dev_drv->zone_num)) {
				LDIMERR("bl_mapping_size = %d NOT match with zone_num!!!\n",
				ldim_buff.len);
				return -EFAULT;
			}
		} else {
			if (ldim_buff.len != (2 * ldim_driver.dev_drv->zone_num)) {
				LDIMERR("bl_mapping_size = %d NOT match with zone_num!!!\n",
				ldim_buff.len);
				return -EFAULT;
			}
		}
		buf = vmalloc(ldim_buff.len);
		if (!buf) {
			LDIMERR("%s vmalloc buf for receive bl mapping failed\n", __func__);
			vfree(buf);
			return -EFAULT;
		}
		if (copy_from_user((void *)buf, argp,
				   ldim_buff.len)) {
			LDIMERR("cp aml_ldim_bin_s to buf fail\n");
			vfree(buf);
			return -EFAULT;
		}

		if (!ldim_driver.dev_drv->bl_mapping) {
			LDIMERR("%s: dev_drv->bl_mapping is null\n", __func__);
			vfree(buf);
			return -EFAULT;
		}
		memset(ldim_driver.dev_drv->bl_mapping, 0, ldim_buff.len);
		memcpy(ldim_driver.dev_drv->bl_mapping, buf, ldim_buff.len);
#ifdef CONFIG_AMLOGIC_BL_LDIM_ABCON
		if (ldim_driver.dev_drv->type == LDIM_DEV_TYPE_ABCON)
			ldim_abcon_load_ch_mapping(ldim_driver.dev_drv, ldim_buff.len);
#endif
		LDIMPR("%s : write %d bytes zone_mapping done\n", __func__, ldim_buff.len);
		vfree(buf);
		break;
	case AML_LDIM_IOC_NR_GET_BL_PROFILE_PATH:
		LDIMPR("get profile_path is(%s)\n",
			ldim_driver.dev_drv->profile_path);
		if (copy_to_user(argp, ldim_driver.dev_drv->profile_path,
				 0xff)) {
			ret = -EFAULT;
		}
		break;
	case AML_LDIM_IOC_NR_SET_BL_PROFILE:
		if (copy_from_user(&ldim_buff,
				   (void __user *)arg,
				   sizeof(struct aml_ldim_bin_s))) {
			LDIMERR("cp profile.bin fail\n");
			return -EFAULT;
		}
		argp = (void __user *)ldim_buff.ptr;
		LDIMPR("index =  0x%x, len=  0x%x\n", ldim_buff.index, ldim_buff.len);
		if (ldim_buff.len == 0 || ldim_buff.len > 0x600000) {
			LDIMERR("profile bin size = %d is invalid!!\n", ldim_buff.len);
			return -EFAULT;
		}
		buf = vmalloc(ldim_buff.len);
		if (!buf) {
			LDIMERR("%s vmalloc buf for receive profile failed\n", __func__);
			vfree(buf);
			return -EFAULT;
		}
		if (copy_from_user((void *)buf, argp,
				   ldim_buff.len)) {
			LDIMERR("cp aml_ldim_bin_s to buf fail\n");
			vfree(buf);
			return -EFAULT;
		}
		if (ldim_driver.fw->fw_profile_set)
			ldim_driver.fw->fw_profile_set(buf, ldim_buff.len);
		vfree(buf);
		break;

	case AML_LDIM_IOC_NR_GET_BLK_FRM_EN:
		temp = (unsigned int)ldim_driver.black_frm_en;
		if (copy_to_user(argp, &temp, sizeof(unsigned int)))
			ret = -EFAULT;
		break;
	case AML_LDIM_IOC_NR_SET_BLK_FRM_EN:
		if (copy_from_user(&ldim_driver.black_frm_en, argp,
				   sizeof(unsigned char))) {
			ret = -EFAULT;
		}
		LDIMPR("%s ldim_driver.black_frm_en=%d!\n", __func__, ldim_driver.black_frm_en);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}

#ifdef CONFIG_COMPAT
static long ldim_compat_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	unsigned long ret;

	arg = (unsigned long)compat_ptr(arg);
	ret = ldim_ioctl(file, cmd, arg);
	return ret;
}
#endif

static const struct file_operations ldim_fops = {
	.owner          = THIS_MODULE,
	.open           = ldim_open,
	.release        = ldim_release,
	.unlocked_ioctl = ldim_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = ldim_compat_ioctl,
#endif
};

int aml_ldim_get_config_dts(struct device_node *child)
{
	unsigned int para[5];
	int ret;

	if (!child) {
		LDIMERR("child device_node is null\n");
		return -1;
	}

	/* get row & col from dts */
	ret = of_property_read_u32_array(child, "bl_ldim_zone_row_col", para, 2);
	if (ret) {
		ret = of_property_read_u32_array(child, "bl_ldim_region_row_col", para, 2);
		if (ret) {
			LDIMERR("failed to get bl_ldim_zone_row_col\n");
			goto aml_ldim_get_config_dts_next;
		}
	}
	ldim_config.seg_row = para[0];
	ldim_config.seg_col = para[1];
	ldim_config.zone_num = ldim_config.seg_row * ldim_config.seg_col;

aml_ldim_get_config_dts_next:
	/* get bl_mode from dts */
	ret = of_property_read_u32(child, "bl_ldim_mode", &para[0]);
	if (ret)
		LDIMERR("failed to get bl_ldim_mode\n");
	else
		ldim_config.bl_mode = (unsigned char)para[0];
	LDIMPR("get_config_dts: bl_zone row = %d, col = %d, bl_mode = %d\n",
		ldim_config.seg_row, ldim_config.seg_col, ldim_config.bl_mode);

	/* get ldim_dev_index from dts */
	ret = of_property_read_u32(child, "ldim_dev_index", &para[0]);
	if (ret)
		LDIMERR("failed to get ldim_dev_index\n");
	else
		ldim_config.dev_index = (unsigned char)para[0];
	if (ldim_config.dev_index < 0xff)
		LDIMPR("get ldim_dev_index = %d\n", ldim_config.dev_index);

	return 0;
}

int aml_ldim_get_config_json(void *mem)
{
	struct json_parse_s *jsp;
	struct json_s *parent;

	jsp = (struct json_parse_s *)mem;
	if (jsp->status != JSON_STATUS_OK) {
		LDIMERR("get_config_json: json not ready");
		return -1;
	}

	parent = json_path_to_node(jsp, jsp->root,  "/backlight/ldim_dev/basic_info");
	if (!parent) {
		LDIMERR("failed find /backlight/ldim_dev/basic_info");
		return -1;
	}
	ldim_config.rgb = json_get_obj_u32(jsp, parent, "rgb", 0);

	parent = json_get_object_child(jsp, parent, "row_col");
	if (!parent) {
		LDIMERR("failed find /backlight/ldim_dev/basic_info/row_col");
		return -1;
	}

	ldim_config.dev_index = 0;
	ldim_config.seg_row = json_get_arr_u32(jsp, parent, 0, 0);
	ldim_config.seg_col = json_get_arr_u32(jsp, parent, 1, 0);
	ldim_config.zone_num = ldim_config.seg_row * ldim_config.seg_col;
	if (ldim_config.rgb == 1)
		ldim_config.zone_num = ldim_config.zone_num * 3;
	else if (ldim_config.rgb == 2)
		ldim_config.zone_num = ldim_config.zone_num * 4;
	else if (ldim_config.rgb == 3)
		ldim_config.zone_num = ldim_config.zone_num * 6;

	LDIMPR("get_config_json: row:%d, col: %d, zone_num: %d, rgb:%d",
		ldim_config.seg_row, ldim_config.seg_col, ldim_config.zone_num, ldim_config.rgb);

	return 0;
}

int aml_ldim_get_config_ini(void *inip, void *psec)
{
	if (!inip || !psec)
		return -1;

	ldim_config.dev_index = 0;
	ldim_config.seg_row = lcd_ini_get_val(inip, psec, "bl_ldim_row", 0);
	ldim_config.seg_col = lcd_ini_get_val(inip, psec, "bl_ldim_col", 0);
	ldim_config.rgb = lcd_ini_get_val(inip, psec, "rgb", 0);
	ldim_config.zone_num = ldim_config.seg_row * ldim_config.seg_col;
	if (ldim_config.rgb == 1)
		ldim_config.zone_num = ldim_config.zone_num * 3;
	else if (ldim_config.rgb == 2)
		ldim_config.zone_num = ldim_config.zone_num * 4;
	else if (ldim_config.rgb == 3)
		ldim_config.zone_num = ldim_config.zone_num * 6;

	LDIMPR("get_config_ini: row:%d, col: %d, zone_num:%d, rgb:%d\n",
		ldim_config.seg_row, ldim_config.seg_col, ldim_config.zone_num, ldim_config.rgb);

	return 0;
}

void aml_ldim_rmem_info(void)
{
	pr_info("reserved mem info:\n"
		"mem_paddr = 0x%lx\n"
		"mem_vaddr = 0x%px\n"
		"mem_size  = 0x%x\n"
		"mem_flag  = %d\n\n",
		(unsigned long)ldim_rmem.rsv_mem_paddr,
		ldim_rmem.rsv_mem_vaddr,
		ldim_rmem.rsv_mem_size, ldim_rmem.flag);
}

void aml_ldim_vs_work(struct work_struct *work)
{
	if (ldim_driver.fw && ldim_driver.fw->fw_vs)
		ldim_driver.fw->fw_vs(ldim_driver.fw);
}

int aml_ldim_interrupts_init(void)
{
	if (!ldim_driver.dev_drv)
		return 0;

	if (ldim_driver.dev_drv->type == LDIM_DEV_TYPE_ABCON) {
		ldim_driver.vs_brightness = ldim_on_vs_brightness;
		ldim_driver.pwm_vs_brightness = NULL;
	} else if (ldim_driver.dev_drv->type == LDIM_DEV_TYPE_SPI) {
		switch (ldim_driver.dev_drv->spi_conf.trig_mode) {
		case SPI_ASYNC:
			ldim_driver.vs_brightness = NULL;
			ldim_driver.pwm_vs_brightness = ldim_on_vs_brightness;
			if (ldim_driver.ldim_pwm_vs_irq < 0) {
				LDIMERR("ldim_pwm_vs_irq resource error\n");
				return -1;
			}
			LDIMPR("ldim_pwm_vs_irq: %d\n", ldim_driver.ldim_pwm_vs_irq);
			if (request_irq(ldim_driver.ldim_pwm_vs_irq, ldim_pwm_vs_isr,
				IRQF_TRIGGER_FALLING, "ldim_pwm_vs", (void *)&ldim_driver)) {
				LDIMERR("can't request ldim_pwm_vs_irq(%d)\n",
					ldim_driver.ldim_pwm_vs_irq);
				return -1;
			}
			break;
		default:
			ldim_driver.vs_brightness = ldim_on_vs_brightness;
			ldim_driver.pwm_vs_brightness = NULL;
			break;
		}
	}

	ldim_driver.state |= LDIM_STATE_IRQ_RDY;

	return 0;
}

void aml_ldim_interrupts_free(void)
{
	if (!ldim_driver.dev_drv)
		return;

	if (ldim_driver.dev_drv->type == LDIM_DEV_TYPE_SPI) {
		switch (ldim_driver.dev_drv->spi_conf.trig_mode) {
		case SPI_ASYNC:
			if (ldim_driver.ldim_pwm_vs_irq > 0)
				free_irq(ldim_driver.ldim_pwm_vs_irq, (void *)&ldim_driver);
			break;
		default:
			break;
		}
	}
	ldim_driver.vs_brightness = NULL;
	ldim_driver.pwm_vs_brightness = NULL;

	ldim_driver.state &= ~LDIM_STATE_IRQ_RDY;
	LDIMPR("ldim_irq free\n");
}

static int aml_ldim_malloc(struct platform_device *pdev, struct ldim_drv_data_s *data)
{
	unsigned int zone_num = ldim_config.zone_num;
	unsigned int mem_size;
	int i, ret = 0;
	struct ldim_fw_s *fw = aml_ldim_get_fw();

	/* init reserved memory */
	ret = of_reserved_mem_device_init(&pdev->dev);
	if (ret)
		ldim_rmem.flag = 2; //system dma pool
	else
		ldim_rmem.flag = 1; //ldim own cma pool
	mem_size = ldim_rmem.rsv_mem_size;
	ldim_rmem.rsv_mem_vaddr = dma_alloc_coherent(&pdev->dev, mem_size,
				&ldim_rmem.rsv_mem_paddr, GFP_KERNEL);
	LDIMPR("ldc rsv_mem paddr: 0x%lx, vaddr: 0x%px, size: 0x%x, flag: %d\n",
			(unsigned long)ldim_rmem.rsv_mem_paddr,
			ldim_rmem.rsv_mem_vaddr,
			ldim_rmem.rsv_mem_size, ldim_rmem.flag);

	if (!ldim_rmem.rsv_mem_vaddr) {
		ldim_rmem.flag = 0;
		LDIMERR("ldc resv mem failed\n");
		return -1;
	}

	ldim_driver.local_bl_matrix = kcalloc(zone_num, sizeof(unsigned int),
					      GFP_KERNEL);
	if (!ldim_driver.local_bl_matrix)
		goto ldim_malloc_t7_err0;

	ldim_driver.bl_matrix_cur = kcalloc(zone_num, sizeof(unsigned int),
					    GFP_KERNEL);
	if (!ldim_driver.bl_matrix_cur)
		goto ldim_malloc_t7_err1;

	ldim_driver.bl_matrix_pre = kcalloc(zone_num, sizeof(unsigned int),
					    GFP_KERNEL);
	if (!ldim_driver.bl_matrix_pre)
		goto ldim_malloc_t7_err2;

	ldim_driver.test_matrix = kcalloc(zone_num, sizeof(unsigned int),
					  GFP_KERNEL);
	if (!ldim_driver.test_matrix)
		goto ldim_malloc_t7_err3;
	for (i = 0; i < zone_num; i++)
		ldim_driver.test_matrix[i] = 2048;

	if (fw && fw->param) {
		fw->param->pparam = kcalloc(FW_PPARAM_LEN, sizeof(int *), GFP_KERNEL);
		if (!fw->param->pparam)
			goto ldim_malloc_t7_err4;
		fw->param->max_lum = kcalloc(256, sizeof(unsigned int), GFP_KERNEL);
		if (!fw->param->max_lum)
			goto ldim_malloc_t7_err5;
	}

	return 0;

ldim_malloc_t7_err5:
	kfree(ldim_driver.fw->param->pparam);
ldim_malloc_t7_err4:
	kfree(ldim_driver.test_matrix);
ldim_malloc_t7_err3:
	kfree(ldim_driver.bl_matrix_pre);
ldim_malloc_t7_err2:
	kfree(ldim_driver.bl_matrix_cur);
ldim_malloc_t7_err1:
	kfree(ldim_driver.local_bl_matrix);
ldim_malloc_t7_err0:
	LDIMERR("%s failed\n", __func__);
	return -1;
}

static struct ldim_drv_data_s ldim_data_t7 = {
	.ldc_chip_type = LDC_T7,
	.rsv_mem_size = 0x100000,
	.h_zone_max = 48,
	.v_zone_max = 32,
	.total_zone_max = 1536,

	.vs_arithmetic = ldim_vs_arithmetic,
	.memory_init = aml_ldim_malloc,
	.drv_init = NULL,
	.func_ctrl = NULL,
};

static struct ldim_drv_data_s ldim_data_t3 = {
	.ldc_chip_type = LDC_T3,
	.rsv_mem_size = 0x100000,
	.h_zone_max = 48,
	.v_zone_max = 32,
	.total_zone_max = 1536,

	.vs_arithmetic = ldim_vs_arithmetic,
	.memory_init = aml_ldim_malloc,
	.drv_init = NULL,
	.func_ctrl = NULL,
};

static struct ldim_drv_data_s ldim_data_t5m = {
	.ldc_chip_type = LDC_T3,
	.rsv_mem_size = 0x100000,
	.h_zone_max = 48,
	.v_zone_max = 32,
	.total_zone_max = 1536,

	.vs_arithmetic = ldim_vs_arithmetic,
	.memory_init = aml_ldim_malloc,
	.drv_init = NULL,
	.func_ctrl = NULL,
};

static struct ldim_drv_data_s ldim_data_t3x = {
	.ldc_chip_type = LDC_T3X,
	.rsv_mem_size = 0x400000,
	.h_zone_max = 96,
	.v_zone_max = 64,
	.total_zone_max = 6144,

	.vs_arithmetic = ldim_vs_arithmetic,
	.memory_init = aml_ldim_malloc,
	.drv_init = NULL,
	.func_ctrl = NULL,
};

static struct ldim_drv_data_s ldim_data_t6w = {
	.ldc_chip_type = LDC_T6W,
	.rsv_mem_size = 0x200000,
	.h_zone_max = 32,
	.v_zone_max = 32,
	.total_zone_max = 1024,

	.vs_arithmetic = ldim_vs_arithmetic,
	.memory_init = aml_ldim_malloc,
	.drv_init = NULL,
	.func_ctrl = NULL,
};

static struct ldim_drv_data_s ldim_data_t6x = {
	.ldc_chip_type = LDC_T6X,
	.rsv_mem_size = 0x800000,
	.h_zone_max = 96,
	.v_zone_max = 64,
	.total_zone_max = 6144,

	.vs_arithmetic = ldim_vs_arithmetic,
	.memory_init = aml_ldim_malloc,
	.drv_init = NULL,
	.func_ctrl = NULL,
};

static int ldim_region_num_check(struct ldim_drv_data_s *data)
{
	unsigned short temp;

	if (!data) {
		LDIMERR("%s: data is NULL\n", __func__);
		return -1;
	}

	if (ldim_config.seg_row > data->v_zone_max) {
		LDIMERR("%s: blk row (%d) is out of support (%d)\n",
			__func__, ldim_config.seg_row, data->v_zone_max);
		return -1;
	}
	if (ldim_config.seg_col > data->h_zone_max) {
		LDIMERR("%s: blk col (%d) is out of support (%d)\n",
			__func__, ldim_config.seg_col, data->h_zone_max);
		return -1;
	}
	temp = ldim_config.seg_row * ldim_config.seg_col;
	if (temp > data->total_zone_max) {
		LDIMERR("%s: blk total region (%d) is out of support (%d)\n",
			__func__, temp, data->total_zone_max);
		return -1;
	}

	return 0;
}

int aml_ldim_probe(struct platform_device *pdev)
{
	int ret = 0;
	struct ldim_dev_s *devp = &ldim_dev;
	struct aml_bl_drv_s *bdrv = aml_bl_get_driver(0);
	struct ldim_fw_s *fw = aml_ldim_get_fw();
	struct ldim_fw_custom_s *fw_cus = aml_ldim_get_fw_cus();
	struct b_disp_info d_info;

	if (!bdrv || !fw)
		return -1;

	memset(devp, 0, (sizeof(struct ldim_dev_s)));

	if (bl_debug_print_flag & BL_DBG_PR_LDIM) {
		ldim_debug_print = 1;
		ldim_print_en = 1;
		fw->fw_ctrl |= FW_CTRL_FW_PRINT_EN;
	}

	switch (bdrv->data->chip_type) {
	case BL_CHIP_T7:
		devp->data = &ldim_data_t7;
		ldim_driver.data = &ldim_data_t7;
		break;
	case BL_CHIP_T3:
	case BL_CHIP_T5W:
		devp->data = &ldim_data_t3;
		ldim_driver.data = &ldim_data_t3;
		break;
	case BL_CHIP_T5M:
		devp->data = &ldim_data_t5m;
		ldim_driver.data = &ldim_data_t5m;
		break;
	case BL_CHIP_T3X:
		devp->data = &ldim_data_t3x;
		ldim_driver.data = &ldim_data_t3x;
		break;
	case BL_CHIP_T6W:
		devp->data = &ldim_data_t6w;
		ldim_driver.data = &ldim_data_t6w;
		break;
	case BL_CHIP_T6X:
		devp->data = &ldim_data_t6x;
		ldim_driver.data = &ldim_data_t6x;
		break;
	default:
		devp->data = NULL;
		LDIMERR("%s: don't support ldim for current chip\n", __func__);
		return -1;
	}
	ret = ldim_region_num_check(devp->data);
	if (ret)
		return -1;

	fw_pq = NULL;
	bl_display_info_acquire(bdrv, &d_info);
	ldim_config.hsize = d_info.h_active;
	ldim_config.vsize = d_info.v_active;
	ldim_driver.vsync_change_flag = d_info.frame_rate;
	ldim_rmem.rsv_mem_size = ldim_driver.data->rsv_mem_size;
	ldim_driver.resolution_update = 0;
	ldim_driver.in_vsync_flag = 0;
	ldim_driver.level_update = 0;
	ldim_driver.duty_update_flag = 0;
	ldim_driver.ld_sel = 1;
	ldim_driver.state |= LDIM_STATE_LD_EN;
	current_switch_cnt = 0;

	if (devp->data->memory_init) {
		ret = devp->data->memory_init(pdev, devp->data);
		if (ret) {
			LDIMERR("%s failed\n", __func__);
			goto err;
		}
	}

	ldim_driver.fw = fw;
	if (!fw->param) {
		LDIMERR("%s: fw param is null\n", __func__);
		ldim_driver.fw = NULL;
		goto err;
	}

	ldim_driver.fw->chip_type = devp->data->ldc_chip_type;
	ldim_driver.fw->param->conf->seg_row = ldim_config.seg_row;
	ldim_driver.fw->param->conf->seg_col = ldim_config.seg_col;
	ldim_driver.fw->param->vsync_flag = ldim_driver.vsync_change_flag;
	ldim_driver.fw->param->rmem = &ldim_rmem;
	ldim_driver.fw->valid = 1;
	ldim_driver.fw->param->rgb_mode = ldim_config.rgb;

	if (!fw_cus) {
		LDIMPR("%s: fw_cus is null\n", __func__);
	} else {
		LDIMPR("%s: fw_cus is exist\n", __func__);
		ldim_driver.cus_fw = fw_cus;
		ldim_driver.cus_fw->seg_row = ldim_config.seg_row;
		ldim_driver.cus_fw->seg_col = ldim_config.seg_col;
		ldim_driver.cus_fw->valid = 1;
		ldim_driver.cus_fw->pqdata = fw_pq;
		ldim_driver.cus_fw->comp_en = 0;
		ldim_driver.cus_fw->pq_update = 0;
	}

	ret = alloc_chrdev_region(&devp->aml_ldim_devno, 0, 1, AML_LDIM_DEVICE_NAME);
	if (ret < 0) {
		LDIMERR("failed to alloc major number\n");
		goto err;
	}

	devp->aml_ldim_clsp = class_create("aml_ldim");
	if (IS_ERR(devp->aml_ldim_clsp)) {
		ret = PTR_ERR(devp->aml_ldim_clsp);
		goto err1;
	}
	ret = aml_ldim_debug_probe(devp->aml_ldim_clsp);
	if (ret)
		goto err2;

	devp->aml_ldim_cdevp = kmalloc(sizeof(*devp->aml_ldim_cdevp), GFP_KERNEL);
	if (!devp->aml_ldim_cdevp) {
		ret = -ENOMEM;
		goto err3;
	}

	/* connect the file operations with cdev */
	cdev_init(devp->aml_ldim_cdevp, &ldim_fops);
	devp->aml_ldim_cdevp->owner = THIS_MODULE;

	/* connect the major/minor number to the cdev */
	ret = cdev_add(devp->aml_ldim_cdevp, devp->aml_ldim_devno, 1);
	if (ret) {
		LDIMERR("failed to add device\n");
		goto err4;
	}

	devp->dev = device_create(devp->aml_ldim_clsp, NULL,
		devp->aml_ldim_devno, NULL, AML_LDIM_CLASS_NAME);
	if (IS_ERR(devp->dev)) {
		ret = PTR_ERR(devp->dev);
		goto err5;
	}

	spin_lock_init(&ldim_isr_lock);
	spin_lock_init(&rdma_ldim_isr_lock);
	spin_lock_init(&ldim_pwm_vs_isr_lock);

	ldim_driver.ldim_vsync_irq = platform_get_irq_byname(pdev, "vsync");
	if (ldim_driver.ldim_vsync_irq == -ENXIO) {
		LDIMERR("ldim_vsync_irq resource error\n");
		goto err6;
	}
	LDIMPR("ldim_vsync_irq: %d\n", ldim_driver.ldim_vsync_irq);
	if (request_irq(ldim_driver.ldim_vsync_irq, ldim_isr, IRQF_SHARED,
		"ldim_vsync", (void *)&ldim_driver)) {
		LDIMERR("can't request ldim_vsync_irq(%d)\n",
			ldim_driver.ldim_vsync_irq);
	}

	//ldim_driver.ldim_hist_irq = platform_get_irq_byname(pdev, "ldim_hist");
	//if (ldim_driver.ldim_hist_irq == -ENXIO) {
	//	LDIMERR("ldim_hist_irq resource error\n");
	//} else {
	//	LDIMPR("ldim_hist_irq: %d\n", ldim_driver.ldim_hist_irq);
	//	if (request_irq(ldim_driver.ldim_hist_irq, ldim_hist_isr, IRQF_SHARED,
	//		"ldim_hist", (void *)&ldim_driver)) {
	//		LDIMERR("can't request ldim_hist_irq(%d)\n", ldim_driver.ldim_hist_irq);
	//	}
	//}

	ldim_driver.ldim_pwm_vs_irq = platform_get_irq_byname(pdev, "ldim_pwm_vs");

	init_completion(&ldim_driver.bl_update_pre_done);
	//init wq
	ldim_driver.vs_wq = alloc_workqueue("ld_vs_wq", WQ_CPU_INTENSIVE | WQ_UNBOUND, 0);
	if (!ldim_driver.vs_wq) {
		LDIMERR("ldim_driver.vs_wq alloc failed\n");
		goto err7;
	}

	INIT_WORK(&ldim_driver.vs_work, aml_ldim_vs_work);

	ldim_rdma_handle = 0;
	ldim_rdma_flag = 1;
	if (ldim_driver.data->ldc_chip_type == LDC_T6X)
		ldim_rdma_init(&ldim_driver);

	ldim_driver.valid_flag = 1;

	if (bdrv->bconf.method != BL_CTRL_LOCAL_DIMMING)
		ldim_dev_add_virtual_driver(&ldim_driver);

	ldim_pr("%s ok\n", __func__);
	return 0;

err7:
	free_irq(ldim_driver.ldim_vsync_irq, (void *)&ldim_driver);
err6:
	device_destroy(devp->aml_ldim_clsp, devp->aml_ldim_devno);
err5:
	cdev_del(&devp->cdev);
err4:
	kfree(devp->aml_ldim_cdevp);
err3:
	aml_ldim_debug_remove(devp->aml_ldim_clsp);
err2:
	class_destroy(devp->aml_ldim_clsp);
err1:
	unregister_chrdev_region(devp->aml_ldim_devno, 1);
err:
	return -ENODEV;
}

int aml_ldim_remove(void)
{
	struct ldim_dev_s *devp = &ldim_dev;

	aml_ldim_interrupts_free();
	if (ldim_driver.ldim_vsync_irq > 0)
		free_irq(ldim_driver.ldim_vsync_irq, (void *)&ldim_driver);

	kfree(ldim_driver.bl_matrix_cur);
	kfree(ldim_driver.test_matrix);
	kfree(ldim_driver.local_bl_matrix);
	kfree(ldim_driver.cus_fw->fw_param->param);

	if (devp->aml_ldim_cdevp)
		cdev_del(devp->aml_ldim_cdevp);
	kfree(devp->aml_ldim_cdevp);
	aml_ldim_debug_remove(devp->aml_ldim_clsp);
	class_destroy(devp->aml_ldim_clsp);
	unregister_chrdev_region(devp->aml_ldim_devno, 1);

	ldim_pr("%s ok\n", __func__);
	return 0;
}

static int __init ldim_buf_device_init(struct reserved_mem *rmem,
				       struct device *dev)
{
	return 0;
}

static const struct reserved_mem_ops ldim_buf_ops = {
	.device_init = ldim_buf_device_init,
};

static int __init ldim_buf_setup(struct reserved_mem *rmem)
{
	ldim_rmem.rsv_mem_paddr = rmem->base;
	ldim_rmem.rsv_mem_size = rmem->size;
	rmem->ops = &ldim_buf_ops;
	LDIMPR("Reserved memory: created buf at 0x%lx, size %ld MiB\n",
	       (unsigned long)rmem->base, (unsigned long)rmem->size / SZ_1M);
	return 0;
}

RESERVEDMEM_OF_DECLARE(buf, "amlogic, ldc-memory", ldim_buf_setup);
