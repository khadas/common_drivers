// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2021 Amlogic, Inc. All rights reserved.
 */

#define __DVB_CORE__	/*ary 2018-1-31*/

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/pm_domain.h>
#include <linux/firmware.h>
#include <linux/err.h>	/*IS_ERR*/
#include <linux/clk.h>	/*clk tree*/
#include <linux/of_device.h>
#include <linux/of_reserved_mem.h>
#include <linux/of_irq.h>
#include <linux/interrupt.h>
#include <linux/crc32.h>

#ifdef ARC_700
#include <asm/arch/am_regs.h>
#else
/* #include <mach/am_regs.h> */
#endif
#include <linux/i2c.h>
#include <linux/gpio.h>

#include "aml_demod.h"
#include "demod_func.h"
#include "demod_dbg.h"
#include "amlfrontend.h"
#include "isdbt_frontend.h"
#include "isdbt_func.h"
#include <linux/amlogic/aml_dtvdemod.h>

#define ISDBT_TIME_CHECK_SIGNAL 400
#define ISDBT_RESET_IN_UNLOCK_TIMES 40
#define ISDBT_FSM_CHECK_SIGNAL 7

//isdb-t
unsigned int isdbt_check_signal_time = ISDBT_TIME_CHECK_SIGNAL;
unsigned int isdbt_reset_in_unlock_times = ISDBT_RESET_IN_UNLOCK_TIMES;
unsigned int isdbt_lock_continuous_cnt = 1;
unsigned int isdbt_lost_continuous_cnt = 10;

bool isdbt_cci_enable = true;

int dvbt_isdbt_read_ber(struct dvb_frontend *fe, u32 *ber)
{
	*ber = dvbt_isdbt_rd_reg((0xbf << 2)) & 0xffff;

	return 0;
}

int gxtv_demod_dvbt_isdbt_read_snr(struct dvb_frontend *fe, u16 *snr)
{
	struct aml_dtvdemod *demod = (struct aml_dtvdemod *)fe->demodulator_priv;

	*snr = demod->real_para.snr;

	PR_ISDBT("[id %d] snr %d dBx10\n", demod->id, *snr);

	return 0;
}

void isdbt_reset_demod(struct aml_dtvdemod *demod)
{
	dvbt_isdbt_wr_reg_new(0x02, 0x00800000);
	dvbt_isdbt_wr_reg_new(0x00, 0x00000000);
	dvbt_isdbt_wr_reg_new(0x0e, 0xffff);
	dvbt_isdbt_wr_reg_new(0x02, 0x11001a);
	msleep(20);
	dvbt_isdbt_wr_reg_new(0x02, dvbt_isdbt_rd_reg_new(0x02) | (1 << 0));
	dvbt_isdbt_wr_reg_new(0x02, dvbt_isdbt_rd_reg_new(0x02) | (1 << 24));

	if (demod_chip_after_eq(DTVDEMOD_HW_T6D)) {
		demod_set_top_frontend(demod, SYS_ISDBT);

		dvbt_isdbt_wr_reg(0x8 << 2, 0x00013000);//bypass ISDBT frontend
	}

	PR_ISDBT("do a isdbt reset\n");
}

static int isdbt_sfec_set_coderate(int cr)
{
	demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x182);
	switch (cr) {
	case 0:// 1/2
		dvbt_t2_wrb(0x53c, 0x41);
		break;
	case 1:// 2/3
		dvbt_t2_wrb(0x53c, 0x42);
		break;
	case 2:// 3/4
		dvbt_t2_wrb(0x53c, 0x44);
		break;
	case 3:// 5/6
		dvbt_t2_wrb(0x53c, 0x48);
		break;
	case 4:// 7/8
		dvbt_t2_wrb(0x53c, 0x60);
		break;
	default:
		break;
	}
	PR_ISDBT(" cr %d 0x53c 0x%x\n", cr, dvbt_t2_rdb(0x53c));
	demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);

	return 0;
}

int dvbt_isdbt_read_status(struct dvb_frontend *fe, enum fe_status *status, bool re_tune)
{
	struct aml_dtvdemod *demod = (struct aml_dtvdemod *)fe->demodulator_priv;
	unsigned char s = 0;
	unsigned int fsm = 0;
	s16 strength = 0;
	int lock = 0, snr10 = 0, layer = 0, cr = 0;
	static int has_signal;
	static int no_signal_cnt, unlock_cnt;
	int lock_continuous_cnt = isdbt_lock_continuous_cnt > 1 ? isdbt_lock_continuous_cnt : 1;
	int lost_continuous_cnt = isdbt_lost_continuous_cnt > 1 ? isdbt_lost_continuous_cnt : 1;
	int check_signal_time = isdbt_check_signal_time > 1 ? isdbt_check_signal_time :
		ISDBT_TIME_CHECK_SIGNAL;
	int reset_in_unlock_times = isdbt_reset_in_unlock_times > 0 ? isdbt_reset_in_unlock_times :
		ISDBT_RESET_IN_UNLOCK_TIMES;

	if (re_tune) {
		demod->time_start = jiffies_to_msecs(jiffies);
		*status = 0;
		demod->last_status = 0;
		has_signal = 0;
		no_signal_cnt = 0;
		unlock_cnt = 0;
		demod->last_lock = 0;

		return 0;
	}

	gxtv_demod_isdbt_read_signal_strength(fe, &strength);
	if (strength < THRD_TUNER_STRENGTH_ISDBT) {
		*status = FE_TIMEDOUT;

		PR_ISDBT("strength [%d] no signal(%d)\n",
				strength, THRD_TUNER_STRENGTH_ISDBT);

		if (!(no_signal_cnt++ % 20))
			isdbt_reset_demod(demod);

		unlock_cnt = 0;

		goto finish;
	}

	if (no_signal_cnt) {
		no_signal_cnt = 0;
		isdbt_reset_demod(demod);
	}

	demod->time_passed = jiffies_to_msecs(jiffies) - demod->time_start;
	fsm = dvbt_isdbt_rd_reg(0x2a << 2);
	if ((fsm & 0xF) >= ISDBT_FSM_CHECK_SIGNAL)
		has_signal = 1;

	if (demod_chip_after_eq(DTVDEMOD_HW_T6D) && isdbt_cci_enable) {
		if ((fsm & 0xF) >= 7 && !demod->cciflag) {
			//fsm CCI detect done, run CCI once
			demod->cciflag = true;
			isdbt_topfront_cci(5000);
		} else if ((fsm & 0xF) < 7 && demod->cciflag) {
			//reset, restart CCI
			demod->cciflag = false;
			front_write_reg(0x33, 0x80000000);
			front_write_reg(0x34, 0x80000000);
		}
	}

	snr10 = (((dvbt_isdbt_rd_reg((0x0a << 2))) >> 20) & 0x3ff) * 10 / 8;
	demod->real_para.snr = snr10;
	PR_ISDBT("fsm=0x%x, strength=%ddBm snr=%d dBx10, cci %d(flag %d), time_passed=%dms\n",
		fsm, strength, snr10, isdbt_cci_enable, demod->cciflag, demod->time_passed);

	PR_ISDBT("per=0x%x\n", demod_top_read_reg(0x40));
	if (demod_chip_after_eq(DTVDEMOD_HW_T6W) && isdbt_reuse_sfec) {
		//check layer
		if (fsm >= 0x9) {
			layer = isdbt_get_super_fec_layer();
			if (layer == DTV_ISDBT_LAYERA_FEC) {
				cr = (dvbt_isdbt_rd_reg(0x07 << 2) & 0x1c00000) >> 22;
				isdbt_sfec_set_coderate(cr);
			} else if (layer == DTV_ISDBT_LAYERB_FEC) {
				cr = (dvbt_isdbt_rd_reg(0x06 << 2) & 0x7000000) >> 24;
				isdbt_sfec_set_coderate(cr);
			} else if (layer == DTV_ISDBT_LAYERC_FEC) {
				cr = (dvbt_isdbt_rd_reg(0x06 << 2) & 0x3800) >> 11;
				isdbt_sfec_set_coderate(cr);
			}
		}
		//check lock
		demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x182);
		s = (dvbt_t2_rdb(0x53e) >> 3) & 1;
		demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);
	} else {
		s = dvbt_isdbt_rd_reg(0x0) >> 12 & 1;
	}
	if (s == 1) {
		lock = 1;
	} else if (demod->time_passed < check_signal_time ||
		(demod->time_passed < TIMEOUT_ISDBT && has_signal && demod->last_lock == 0)) {
		lock = 0;
	} else {
		lock = -1;
		if (!has_signal && demod->last_lock == 0) {
			demod->last_lock = -lost_continuous_cnt;
			*status = FE_TIMEDOUT;
			PR_ISDBT("not isdb-t signal\n");

			goto finish;
		}
	}

	//The status is updated only when the status continuously reaches the threshold of times
	if (lock < 0) {
		if (!(++unlock_cnt % reset_in_unlock_times))
			isdbt_reset_demod(demod);

		if (demod->last_lock >= 0) {
			demod->last_lock = -1;
			PR_ISDBT("lost signal first\n");
		} else if (demod->last_lock <= -lost_continuous_cnt) {
			demod->last_lock = -lost_continuous_cnt;
			PR_ISDBT("lost signal continue\n");
		} else {
			demod->last_lock--;
			PR_ISDBT("lost signal times:%d\n", demod->last_lock);
		}

		if (demod->last_lock <= -lost_continuous_cnt)
			*status = FE_TIMEDOUT;
		else
			*status = 0;
	} else if (lock > 0) {
		unlock_cnt = 0;

		if (demod->last_lock <= 0) {
			demod->last_lock = 1;
			PR_ISDBT("lock signal first\n");
		} else if (demod->last_lock >= lock_continuous_cnt) {
			demod->last_lock = lock_continuous_cnt;
			PR_ISDBT("lock signal continue\n");
		} else {
			demod->last_lock++;
			PR_ISDBT("lock signal times:%d\n", demod->last_lock);
		}

		if (demod->last_lock >= lock_continuous_cnt)
			*status = FE_LOCKED;
		else
			*status = 0;
	} else {
		*status = 0;
		PR_ISDBT("==> wait\n");
	}

finish:
	if (demod->last_status != *status && *status != 0)
		PR_INFO("!! >> %s << !!, freq=%d, time_passed=%dms\n", *status == FE_TIMEDOUT ?
			"UNLOCK" : "LOCK", fe->dtv_property_cache.frequency, demod->time_passed);
	demod->last_status = *status;

	return 0;
}

int dvbt_isdbt_tune(struct dvb_frontend *fe, bool re_tune,
	unsigned int mode_flags, unsigned int *delay, enum fe_status *status)
{
	/*
	 * It is safe to discard "params" here, as the DVB core will sync
	 * fe->dtv_property_cache with fepriv->parameters_in, where the
	 * DVBv3 params are stored. The only practical usage for it indicate
	 * that re-tuning is needed, e. g. (fepriv->state & FESTATE_RETUNE) is
	 * true.
	 */
	struct aml_dtvdemod *demod = (struct aml_dtvdemod *)fe->demodulator_priv;

	*delay = HZ / 20;

	if (re_tune) {
		PR_INFO("%s [id %d]: re_tune\n", __func__, demod->id);
		demod->en_detect = 1; /*fist set*/
		demod->cciflag = false;

		dvbt_isdbt_set_frontend(fe);
		dvbt_isdbt_read_status(fe, status, re_tune);
		return 0;
	}

	if (!demod->en_detect) {
		PR_DBGL("[id %d] isdbt not enable\n", demod->id);
		return 0;
	}

	/*polling*/
	dvbt_isdbt_read_status(fe, status, re_tune);
	if (*status == FE_LOCKED)
		isdbt_get_tmcc_info(NULL);

	return 0;
}

int gxtv_demod_isdbt_read_ucblocks(struct dvb_frontend *fe, u32 *ucblocks)
{
	*ucblocks = 0;
	return 0;
}

int gxtv_demod_isdbt_read_signal_strength(struct dvb_frontend *fe,
		s16 *strength)
{
	struct aml_dtvdemod *demod = (struct aml_dtvdemod *)fe->demodulator_priv;

	*strength = (s16)tuner_get_ch_power(fe);

	if (tuner_find_by_name(fe, "r842") ||
		tuner_find_by_name(fe, "r836") ||
		tuner_find_by_name(fe, "r850"))
		*strength += 7;
	else if (tuner_find_by_name(fe, "mxl661"))
		*strength += 3;

	PR_ISDBT("[id %d] strength %d dbm\n", demod->id, *strength);

	return 0;
}

int dvbt_isdbt_set_frontend(struct dvb_frontend *fe)
{
	struct dtv_frontend_properties *c = &fe->dtv_property_cache;
	/*struct aml_demod_sts demod_sts;*/
	struct aml_demod_dvbt param;
	struct aml_dtvdemod *demod = (struct aml_dtvdemod *)fe->demodulator_priv;
	struct amldtvdemod_device_s *devp = (struct amldtvdemod_device_s *)demod->priv;
	unsigned int front_0x38 = 0, front_0x39 = 0;
	unsigned int abus_en_dly = 0, dc_arb_enable = 0;
	int retry_count = 2;

	PR_INFO("%s [id %d]: delsys:%d, freq:%d, symbol_rate:%d, bw:%d, modul:%d, invert:%d\n",
			__func__, demod->id, c->delivery_system, c->frequency, c->symbol_rate,
			c->bandwidth_hz, c->modulation, c->inversion);

	if (c->bandwidth_hz != 6000000) {
		c->bandwidth_hz = 6000000;
		PR_INFO("fource use 6M BW\n");
	}

	/* bw == 0 : 8M*/
	/*       1 : 7M*/
	/*       2 : 6M*/
	/*       3 : 5M*/
	/* agc_mode == 0: single AGC*/
	/*             1: dual AGC*/
	memset(&param, 0, sizeof(param));
	param.ch_freq = c->frequency / 1000;
	param.bw = dtvdemod_convert_bandwidth(c->bandwidth_hz);
	param.agc_mode = 1;
	/*ISDBT or DVBT : 0 is QAM, 1 is DVBT, 2 is ISDBT,*/
	/* 3 is DTMB, 4 is ATSC */
	param.dat0 = 1;
	demod->last_lock = -1;
	demod->last_status = 0;

	if (demod_chip_eq(DTVDEMOD_HW_T5W) || demod_chip_eq(DTVDEMOD_HW_T3) ||
		demod_is_t5d_cpu(devp)) {
		dvbt_isdbt_wr_reg((0x2 << 2), 0x111021b);
		dvbt_isdbt_wr_reg((0x2 << 2), 0x011021b);
		dvbt_isdbt_wr_reg((0x2 << 2), 0x011001b);

		if (demod_chip_eq(DTVDEMOD_HW_T3) && is_meson_rev_b())
			t3_revb_set_ambus_state(false, false);

		if (demod_chip_eq(DTVDEMOD_HW_T5W))
			t5w_write_ambus_reg(0xe138, 0x1, 23, 1);
	} else if (demod_chip_after_eq(DTVDEMOD_HW_T5M)) {
		front_0x38 = front_read_reg(DEMOD_FRONT_REG38);
		front_0x39 = front_read_reg(DEMOD_FRONT_REG39);
		PR_INFO("before 0x38 %#x, 0x39 %#x\n",
				front_0x38, front_0x39);
		dc_arb_enable = front_0x39 & 0x40000000;
		if (dc_arb_enable) {
			//0x39[29], enable abus_en delay logic
			front_write_bits(DEMOD_FRONT_REG39, 0x1, 29, 1);
			//0x39[30], set dc_arb_enable = 0
			front_write_bits(DEMOD_FRONT_REG39, 0x0, 30, 1);

			//0x38[31], when read abus_en_dly = 0,
			//then continue the following flow of closing demod.
			front_0x38 = front_read_reg(DEMOD_FRONT_REG38);
			abus_en_dly = front_0x38 & 0x80000000;
			PR_INFO("after 0x38 %#x, abus_en_dly %#x\n",
					front_0x38, abus_en_dly);
			while (abus_en_dly && retry_count--) {
				msleep(20);
				abus_en_dly = front_read_reg(DEMOD_FRONT_REG38) & 0x80000000;
				PR_INFO("retry_count %d, 0x38 %#x\n", retry_count,
					front_read_reg(DEMOD_FRONT_REG38));
			}

			//0x39[29], disable abus_en delay logic
			front_write_bits(DEMOD_FRONT_REG39, 0x0, 29, 1);

			if (abus_en_dly) {
				PR_ERR("abus_en_dly ERROR!\n");

				abus_en_dly = front_read_reg(DEMOD_FRONT_REG38) & 0x80000000;
				PR_INFO("after disable abus_en_dly_en, abus_en_dly %#x\n",
						abus_en_dly);
			}
		}

		//0x39[30], set dc_arb_enable = 1
		front_write_bits(DEMOD_FRONT_REG39, 0x1, 30, 1);
	}

	tuner_set_params(fe);
	msleep(20);
	dvbt_isdbt_set_ch(demod, &param);

	if (demod_chip_eq(DTVDEMOD_HW_T5W))
		t5w_write_ambus_reg(0x3c4e, 0x0, 23, 1);

	return 0;
}

int gxtv_demod_isdbt_get_frontend(struct dvb_frontend *fe,
		struct dtv_frontend_properties *p)
{
	struct aml_dtvdemod *demod = (struct aml_dtvdemod *)fe->demodulator_priv;
	struct dtv_frontend_properties *c = &fe->dtv_property_cache;

	p->delivery_system = demod->last_delsys;
	p->frequency = c->frequency;

	PR_ATSC("isdbt get delsys %d,freq %d\n",
			p->delivery_system, p->frequency);

	return 0;
}

int dvbt_isdbt_init(struct aml_dtvdemod *demod)
{
	int ret = 0;
	struct aml_demod_sys sys;
	struct amldtvdemod_device_s *devp = (struct amldtvdemod_device_s *)demod->priv;
	struct ddemod_dig_clk_addr *dig_clk = &devp->data->dig_clk;

	PR_DBG("DVB-T/isdbt init\n");

	memset(&sys, 0, sizeof(sys));
	memset(&demod->demod_status, 0, sizeof(demod->demod_status));
	demod->last_status = 0;

	demod->demod_status.delsys = SYS_ISDBT;
	sys.adc_clk = ADC_CLK_24M;
	sys.demod_clk = DEMOD_CLK_60M;
	demod->demod_status.ch_if = DEMOD_5M_IF;
	demod->demod_status.adc_freq = sys.adc_clk;
	demod->demod_status.clk_freq = sys.demod_clk;

	if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
		if (demod_chip_after_eq(DTVDEMOD_HW_T6D)) {
			if (demod_chip_eq(DTVDEMOD_HW_T6W) && isdbt_reuse_sfec) {
				/* only t6w needs to config 180M */
				dd_hiu_reg_write(dig_clk->demod_clk_ctl_1, 0x700);
				dd_hiu_reg_write(dig_clk->demod_clk_ctl, 0x700);
			} else {
				dd_hiu_reg_write(dig_clk->demod_clk_ctl, 0x501);
			}
		} else {
			dd_hiu_reg_write(dig_clk->demod_clk_ctl, 0x507);
		}
	} else {
		dd_hiu_reg_write(dig_clk->demod_clk_ctl, 0x501);
	}

	ret = demod_set_sys(demod, &sys);

	return ret;
}
