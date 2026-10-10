// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2021 Amlogic, Inc. All rights reserved.
 */

#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/string.h>
#include <linux/dma-mapping.h>
#include <linux/amlogic/aml_dtvdemod.h>
#include <linux/amlogic/aml_ddr_tool.h>

#include "demod_func.h"
#include "amlfrontend.h"
#include "demod_dbg.h"
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
#include "dvbt_func.h"
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
#include "dvbs.h"
#include "dvbs_diseqc.h"
#endif
#include "aml_demod.h"

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
#include "dtmb_func.h"

static unsigned int dtmb_mode;
#endif

#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
static unsigned int atsc_mode_para;
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
#include "isdbt_func.h"
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC
#include "dvbc_frontend.h"
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
#include "atsc_frontend.h"
#endif

static unsigned long demod_dmc_id;
static unsigned int demod_ddr_addr;
unsigned int demod_ddr_size;
unsigned int testbus_addr = 0x1000;
unsigned int testbus_width = 9;
unsigned int testbus_vld = 0x100000;
unsigned int testbus_read_only;
unsigned char testbus_test_mode;

#define DEMOD_COMMON_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(demod_ddr_size, uint)	\
	DEMOD_ATTR_ADD(testbus_addr, uint)	\
	DEMOD_ATTR_ADD(testbus_width, uint)	\
	DEMOD_ATTR_ADD(testbus_vld, uint)	\
	DEMOD_ATTR_ADD(testbus_read_only, uint)	\
	DEMOD_ATTR_ADD(testbus_test_mode, unchar)	\
	DEMOD_ATTR_ADD(cma_mem_size, uint)	\
	DEMOD_ATTR_ADD(front_agc_target, uint)

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
#define DEMOD_ISDBT_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(isdbt_check_signal_time, uint)	\
	DEMOD_ATTR_ADD(isdbt_reset_in_unlock_times, uint)	\
	DEMOD_ATTR_ADD(isdbt_lock_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(isdbt_lost_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(isdbt_reuse_sfec, bool)	\
	DEMOD_ATTR_ADD(isdbt_sfec_mode, uint)	\
	DEMOD_ATTR_ADD(isdbt_sfec_layer, uint)	\
	DEMOD_ATTR_ADD(isdbt_cci_enable, bool)
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
#define DEMOD_DTMB_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(dtmb_check_signal_time, uint)	\
	DEMOD_ATTR_ADD(dtmb_lock_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(dtmb_lost_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(demod_enable_performance, bool)	\
	DEMOD_ATTR_ADD(demod_sync_count, int)	\
	DEMOD_ATTR_ADD(demod_sync_delay_time, int)	\
	DEMOD_ATTR_ADD(demod_timeout, int)	\
	DEMOD_ATTR_ADD(dtmb_new_driver, unchar)	\
	DEMOD_ATTR_ADD(dtmb_cci_enable, bool)	\
	DEMOD_ATTR_ADD(DTMB_RST_TH1, uint)	\
	DEMOD_ATTR_ADD(DTMB_RST_TH2, uint)	\
	DEMOD_ATTR_ADD(DTMB_RST_ST, uint)
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
#define DEMOD_ATSC_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(std_lock_timeout, uint)	\
	DEMOD_ATTR_ADD(atsc_agc_target, unchar)	\
	DEMOD_ATTR_ADD(atsc_t_lock_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(atsc_t_lost_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(atsc_check_signal_time, uint)	\
	DEMOD_ATTR_ADD(atsc_check_rst, unchar)	\
	DEMOD_ATTR_ADD(atsc_check_fsm, unchar)	\
	DEMOD_ATTR_ADD(atsc_t_cfo_quality_limit, uint)	\
	DEMOD_ATTR_ADD(atsc_t_0x50_times_limit, uint)	\
	DEMOD_ATTR_ADD(atsc_thread_enable, bool)	\
	DEMOD_ATTR_ADD(ar_enable, bool)	\
	DEMOD_ATTR_ADD(cci_enable, bool)	\
	DEMOD_ATTR_ADD(cfo_count, int)	\
	DEMOD_ATTR_ADD(field_test_version, int)	\
	DEMOD_ATTR_ADD(cfo_times, int)
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
#define DEMOD_DVBT_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(dvbt_reset_per_times, uint)	\
	DEMOD_ATTR_ADD(dvbt2_0x2a1c, unchar)	\
	DEMOD_ATTR_ADD(dvbtx_auto_check_times, unchar)	\
	DEMOD_ATTR_ADD(t2_0x2a48_delay, uint)	\
	DEMOD_ATTR_ADD(t2_snr_threshold, uint)	\
	DEMOD_ATTR_ADD(jita_det_enable, bool)	\
	DEMOD_ATTR_ADD(dvbt2_agc_target1, unchar)	\
	DEMOD_ATTR_ADD(dvbt2_agc_target2, unchar)	\
	DEMOD_ATTR_ADD(dvbtx_auto, unchar)	\
	DEMOD_ATTR_ADD(dvbt2_common_plp_skip, bool)	\
	DEMOD_ATTR_ADD(dvbt2_mplp_retune, bool)	\
	DEMOD_ATTR_ADD(t2_top_agc_enable, bool)	\
	DEMOD_ATTR_ADD(t2_lock_snr_l, uint)	\
	DEMOD_ATTR_ADD(t2_lock_snr_h, uint)	\
	DEMOD_ATTR_ADD(dvbt_front_0x21, uint)	\
	DEMOD_ATTR_ADD(dvbt2_front_0x21, uint)
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
#define DEMOD_DVBS_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(dvbs_iq_swap, unchar)	\
	DEMOD_ATTR_ADD(blind_agc2bandwidth, uint)	\
	DEMOD_ATTR_ADD(blind_agc2bandwidth_RDA, uint)	\
	DEMOD_ATTR_ADD(blind_bw_min, uint)	\
	DEMOD_ATTR_ADD(blind_pow_th, uint)	\
	DEMOD_ATTR_ADD(BLIND_POW_TH1, uint)	\
	DEMOD_ATTR_ADD(BLIND_BW_MIN, uint)	\
	DEMOD_ATTR_ADD(BLIND_CENT_BW, uint)	\
	DEMOD_ATTR_ADD(BLIND_CENT_BW_RDA, uint)	\
	DEMOD_ATTR_ADD(BLIND_CENT_TH, uint)	\
	DEMOD_ATTR_ADD(lnb_high_voltage, int)	\
	DEMOD_ATTR_ADD(blind_scan_new, unchar)	\
	DEMOD_ATTR_ADD(dvbs_blind_spectrum_invert, unchar)	\
	DEMOD_ATTR_ADD(BLIND_SR_TH, uint)	\
	DEMOD_ATTR_ADD(BLIND_SR_UP_DVBS, uint)	\
	DEMOD_ATTR_ADD(BLIND_SR_LOW_DVBS, uint)	\
	DEMOD_ATTR_ADD(BLIND_SR_RT_UP_DVBS, uint)	\
	DEMOD_ATTR_ADD(BLIND_SR_RT_LOW_DVBS, uint)	\
	DEMOD_ATTR_ADD(BLIND_TIM, uint)	\
	DEMOD_ATTR_ADD(BLIND_TIM1, uint)	\
	DEMOD_ATTR_ADD(BLIND_TIM2, uint)	\
	DEMOD_ATTR_ADD(BLIND_TUNER_BW_ON, bool)	\
	DEMOD_ATTR_ADD(BLIND_TUNER_BW_RANGE, uint)	\
	DEMOD_ATTR_ADD(diseqc_out_invert, uint)	\
	DEMOD_ATTR_ADD(dvbs_agc_target, unchar) \
	DEMOD_ATTR_ADD(en_spectrum_detect, unchar) \
	DEMOD_ATTR_ADD(blind_agc2bandwidth1, uint) \
	DEMOD_ATTR_ADD(blind_agc2bandwidth2, uint) \
	DEMOD_ATTR_ADD(blind_agc2bandwidth_RDA1, uint) \
	DEMOD_ATTR_ADD(blind_agc2bandwidth_RDA2, uint) \
	DEMOD_ATTR_ADD(BLIND_POW_TH1_UNICABLE, uint) \
	DEMOD_ATTR_ADD(BLIND_FALL_POW_TH1, uint) \
	DEMOD_ATTR_ADD(BLIND_FALL_POW_TH2, uint) \
	DEMOD_ATTR_ADD(BLIND_FALL_POW_TH3, uint) \
	DEMOD_ATTR_ADD(BLIND_ERROR_POW_TH1, uint) \
	DEMOD_ATTR_ADD(BLIND_ERROR_POW_TH2, uint) \
	DEMOD_ATTR_ADD(BLIND_ERROR_POW_TH3, uint) \
	DEMOD_ATTR_ADD(BLIND_SEARCH_BW_DVBS, uint) \
	DEMOD_ATTR_ADD(BLIND_SEARCH_BW_UNICABLE, uint) \
	DEMOD_ATTR_ADD(BLIND_BOUNDARY_INDEX1, unchar) \
	DEMOD_ATTR_ADD(BLIND_BOUNDARY_INDEX2, unchar) \
	DEMOD_ATTR_ADD(BLIND_FREQ_OFT_WAY, uint) \
	DEMOD_ATTR_ADD(BLIND_SR_OFT_WAY, uint) \
	DEMOD_ATTR_ADD(BLIND_SR_OFT_STEP, uint) \
	DEMOD_ATTR_ADD(BLIND_SR_OFT, uint) \
	DEMOD_ATTR_ADD(BLIND_FREQ_OFT_STEP, uint) \
	DEMOD_ATTR_ADD(BLIND_FREQ_OFT, uint) \
	DEMOD_ATTR_ADD(BLIND_TUNER_BW, uint) \
	DEMOD_ATTR_ADD(BLIND_BW_RANGE, uint) \
	DEMOD_ATTR_ADD(BLIND_BW_OFFSET, uint) \
	DEMOD_ATTR_ADD(BLIND_MID_INDEX, unchar) \
	DEMOD_ATTR_ADD(BLIND_BOUNDARY_OFFSET, unchar)
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
#define DEMOD_J83B_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(auto_search_std, uint)	\
	DEMOD_ATTR_ADD(dvb_j83b_count, int)	\
	DEMOD_ATTR_ADD(dvbc_agc_target, unchar)	\
	DEMOD_ATTR_ADD(j83b_agc_target, unchar)	\
	DEMOD_ATTR_ADD(j83b_lock_cnt, int)
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC
#define DEMOD_DVBC_ATTR_DEFINE()	\
	DEMOD_ATTR_ADD(dvbc_lock_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(dvbc_lost_continuous_cnt, uint)	\
	DEMOD_ATTR_ADD(dvbc_qam_try_cnt, uint)	\
	DEMOD_ATTR_ADD(dvbc_check_agc_time, uint)	\
	DEMOD_ATTR_ADD(blind_spectrum_invert, unchar)	\
	DEMOD_ATTR_ADD(dvbc_new_driver, unchar)	\
	DEMOD_ATTR_ADD(dvbs_agc_target, unchar)	\
	DEMOD_ATTR_ADD(dvbc_agc_target, unchar)	\
	DEMOD_ATTR_ADD(j83b_agc_target, unchar)
#endif

static void get_chip_name(struct amldtvdemod_device_s *devp, char *str)
{
	switch (devp->data->hw_ver) {
	case DTVDEMOD_HW_ORG:
		strscpy(str, "ORG", 4);
		break;

	case DTVDEMOD_HW_TXLX:
		strscpy(str, "TXLX", 5);
		break;

	case DTVDEMOD_HW_SM1:
		strscpy(str, "SM1", 4);
		break;

	case DTVDEMOD_HW_TL1:
		strscpy(str, "TL1", 4);
		break;

	case DTVDEMOD_HW_TM2:
		strscpy(str, "TM2", 4);
		break;

	case DTVDEMOD_HW_TM2_B:
		strscpy(str, "TM2_B", 6);
		break;

	case DTVDEMOD_HW_T5:
		strscpy(str, "T5", 3);
		break;

	case DTVDEMOD_HW_T5D:
		strscpy(str, "T5D", 4);
		break;

	case DTVDEMOD_HW_T5D_B:
		strscpy(str, "T5D_B", 6);
		break;

	case DTVDEMOD_HW_S4:
		strscpy(str, "S4", 3);
		break;

	case DTVDEMOD_HW_T3:
		strscpy(str, "T3", 3);
		break;

	case DTVDEMOD_HW_S4D:
		strscpy(str, "S4D", 4);
		break;

	case DTVDEMOD_HW_T5W:
		strscpy(str, "T5W", 4);
		break;

	case DTVDEMOD_HW_T5M:
		strscpy(str, "T5M", 4);
		break;

	case DTVDEMOD_HW_T3X:
		strscpy(str, "T3X", 4);
		break;

	case DTVDEMOD_HW_TXHD2:
		strscpy(str, "TXHD2", 6);
		break;

	case DTVDEMOD_HW_S1A:
		strscpy(str, "S1A", 4);
		break;

	case DTVDEMOD_HW_T6D:
		strscpy(str, "T6D", 4);
		break;
	case DTVDEMOD_HW_T6W:
		strscpy(str, "T6W", 4);
		break;
	case DTVDEMOD_HW_T6X:
		strscpy(str, "T6X", 4);
		break;
	default:
		strscpy(str, "UNKNOWN", 8);
		break;
	}
}

static void seq_dump_regs(struct seq_file *seq)
{
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL;
	unsigned int reg_start;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
	unsigned int polling_en = 1;
#endif

	if (demod_chip_after_eq(DTVDEMOD_HW_TL1)) {
		seq_puts(seq, "demod top start\n");
		for (reg_start = 0; reg_start <= 0xc; reg_start += 4)
			seq_printf(seq, "[0x%x]=0x%x\n", reg_start, demod_top_read_reg(reg_start));

		if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
			seq_printf(seq, "[0x10]=0x%x\n", demod_top_read_reg(DEMOD_TOP_CFG_REG_4));
			demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);
		}

		seq_puts(seq, "demod front start\n");
		for (reg_start = 0x20; reg_start <= 0x68; reg_start++)
			seq_printf(seq, "[0x%x]=0x%x\n", reg_start, front_read_reg(reg_start));
	}

	list_for_each_entry(demod, &devp->demod_list, list) {
		seq_printf(seq, "demod regs [id %d]:\n", demod->id);
		switch (demod->last_delsys) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
		case SYS_ATSC:
		case SYS_ATSCMH:
			if (demod_chip_eq(DTVDEMOD_HW_TXLX)) {
				for (reg_start = 0; reg_start <= 0xfff; reg_start++)
					seq_printf(seq, "[0x%x] = 0x%x\n",
						   reg_start, atsc_read_reg(reg_start));
			} else if (demod_chip_after_eq(DTVDEMOD_HW_TL1)) {
				for (reg_start = 0x0; reg_start <= 0xff; reg_start++)
					seq_printf(seq, "[0x%x] = 0x%x\n",
						   reg_start, atsc_read_reg_v4(reg_start));
			}
			break;
#endif
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
		case SYS_DVBC_ANNEX_A:
		case SYS_DVBC_ANNEX_C:
		case SYS_DVBC_ANNEX_B:
			seq_puts(seq, "dvbc/j83b start\n");
			if (demod_chip_after_eq(DTVDEMOD_HW_TL1)) {
				for (reg_start = 0; reg_start <= 0xff; reg_start++)
					seq_printf(seq, "[0x%x] = 0x%x\n",
						   reg_start, qam_read_reg(demod, reg_start));
			}
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		case SYS_DVBT:
		case SYS_DVBT2:
			polling_en = devp->demod_thread;
			devp->demod_thread = 0;
			demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x182);

			if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
				for (reg_start = 0x0; reg_start <= 0xf4; reg_start++)
					seq_printf(seq, "[0x%x] = 0x%x\n",
						   reg_start, dvbt_t2_rdb(reg_start));

				for (reg_start = 0x538; reg_start <= 0xfff; reg_start++)
					seq_printf(seq, "[0x%x] = 0x%x\n",
						   reg_start, dvbt_t2_rdb(reg_start));

				/* TODO: flash weak signal during dump the following regs */
				//for (reg_start = 0x1500; reg_start <= 0x3776; reg_start++)
					//seq_printf(seq, "[0x%x] = 0x%x\n",
						   //reg_start, dvbt_t2_rdb(reg_start));
			}

			if (demod->last_delsys == SYS_DVBT2 && demod_is_t5d_cpu(devp))
				demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);

			devp->demod_thread = polling_en;
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
		case SYS_DTMB:
			for (reg_start = 0x0; reg_start <= 0xff; reg_start++)
				seq_printf(seq, "[0x%x] = 0x%x\n",
					   reg_start, dtmb_read_reg(reg_start));
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
		case SYS_ISDBT:
			for (reg_start = 0x0; reg_start <= 0xff; reg_start++)
				seq_printf(seq, "[0x%x] = 0x%x\n",
					   reg_start, dvbt_isdbt_rd_reg_new(reg_start));
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
		case SYS_DVBS:
		case SYS_DVBS2:
			for (reg_start = 0x0; reg_start <= 0xfbf; reg_start++)
				seq_printf(seq, "[0x%x] = 0x%x\n",
					   reg_start, dvbs_rd_byte(reg_start));
			break;
#endif
		default:
			seq_puts(seq, "current mode is unknown\n");
			break;
		}
	}

	seq_puts(seq, "\n");
}

static void seq_dump_status(struct seq_file *seq)
{
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
	int agc_if_gain[3];
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
	unsigned int ser;
	int snr, lock_status;
#endif
	int strength = 0;
	char chip_name[30];
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	struct aml_demod_sts demod_sts;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
	unsigned int polling_en = 1;
#endif

	seq_printf(seq, "version:%s\n", DTVDEMOD_VER);
	seq_printf(seq, "AMLDTVDEMOD_VER:%s\nAMLDTVDEMOD_T2_FW_VER:%s\n",
		AMLDTVDEMOD_VER, AMLDTVDEMOD_T2_FW_VER);
	get_chip_name(devp, chip_name);
	seq_printf(seq, "chip: %d, %s\n", devp->data->hw_ver, chip_name);
	seq_printf(seq, "demod_thread: %d\n", devp->demod_thread);

	list_for_each_entry(demod, &devp->demod_list, list) {
		seq_printf(seq, "demod [id %d]:\n", demod->id);
		strength = tuner_get_ch_power(&demod->frontend);
		seq_printf(seq, "cur delsys: %s\n", dtvdemod_get_cur_delsys(demod->last_delsys));
		seq_printf(seq, "freq: %d\n", demod->freq);

		switch (demod->last_delsys) {
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
		case SYS_DVBC_ANNEX_A:
		case SYS_DVBC_ANNEX_C:
		case SYS_DVBC_ANNEX_B:
			dvbc_status(demod, &demod_sts, seq);
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
		case SYS_DTMB:
			dtmb_information(seq);
			if (strength <= -56) {
				dtmb_read_agc(DTMB_D9_IF_GAIN, &agc_if_gain[0]);
				strength = dtmb_get_power_strength(agc_if_gain[0]);
			}
			break;
#endif
		case SYS_ISDBT:
			break;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
		case SYS_ATSC:
		case SYS_ATSCMH:
			if (demod->atsc_mode != VSB_8)
				return;

			snr = atsc_read_snr();
			seq_printf(seq, "snr: %d\n", snr);

			if (demod_chip_after_eq(DTVDEMOD_HW_TL1))
				lock_status = dtvdemod_get_atsc_lock_sts(demod);
			else
				lock_status = atsc_read_reg(0x0980);

			seq_printf(seq, "lock: %d\n", lock_status);

			ser = atsc_read_ser();
			seq_printf(seq, "ser: %d\n", ser);
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		case SYS_DVBT:
			dvbt_info(demod, seq);
			break;

		case SYS_DVBT2:
			polling_en = devp->demod_thread;
			devp->demod_thread = 0;
			demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x182);
			dvbt2_info(demod, seq);

			if (demod_is_t5d_cpu(devp))
				demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);

			devp->demod_thread = polling_en;
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
		case SYS_DVBS:
		case SYS_DVBS2:
			seq_printf(seq, "lock: %d\n", (dvbs_rd_byte(0x160) >> 3) & 0x1);
			dvbs_check_status(seq);
			break;
#endif
		default:
			break;
		}

		seq_printf(seq, "tuner strength: %d, 0x%x\n", strength, strength);
	}
}

static int demod_dump_info_show(struct seq_file *seq, void *v)
{
	seq_dump_status(seq);
	seq_dump_regs(seq);

	return 0;
}

static int demod_version_info_show(struct seq_file *seq, void *v)
{
	seq_printf(seq, "AMLDTVDEMOD_VER:%s\nAMLDTVDEMOD_T2_FW_VER:%s\n",
		AMLDTVDEMOD_VER, AMLDTVDEMOD_T2_FW_VER);
	return 0;
}

#define DEFINE_SHOW_DEMOD(__name) \
static int __name ## _open(struct inode *inode, struct file *file)	\
{ \
	return single_open(file, __name ## _show, inode->i_private);	\
} \
									\
static const struct file_operations __name ## _fops = {			\
	.owner = THIS_MODULE,		\
	.open = __name ## _open,	\
	.read = seq_read,		\
	.llseek = seq_lseek,		\
	.release = single_release,	\
}

/* cat /sys/kernel/debug/demod/dump_info */
DEFINE_SHOW_DEMOD(demod_dump_info);
/* cat /sys/kernel/debug/demod/version_info */
DEFINE_SHOW_DEMOD(demod_version_info);

static struct demod_debugfs_files_t demod_debug_files[] = {
	{"dump_info", S_IFREG | 0644, &demod_dump_info_fops},
	{"version_info", S_IFREG | 0644, &demod_version_info_fops},
};

static void dtv_dmd_parse_param(char *buf_orig, char **parm)
{
	char *ps, *token;
	char delim1[3] = " ";
	char delim2[2] = "\n";
	unsigned int n = 0;

	ps = buf_orig;
	strcat(delim1, delim2);
	while (1) {
		token = strsep(&ps, delim1);
		if (!token)
			break;
		if (*token == '\0')
			continue;
		parm[n++] = token;
	}
}

static void wait_capture(int cap_cur_addr, int depth_MB, int start)
{
	unsigned long readfirst;
	unsigned long tmp;
	int time_out;
	unsigned long last = 0x1000000;

	time_out = 0;
	tmp = depth_MB << 20;

	/* 10 seconds time out */
	while (tmp && (time_out < 500)) {
		time_out = time_out + 1;
		usleep_range(1000, 2000);
		readfirst = front_read_reg(cap_cur_addr);
		PR_INFO("%s: cap_cur_addr:0x%lx", __func__, readfirst);
		if (last > readfirst)
			tmp = 0;
		else
			last = readfirst;

		usleep_range(100000, 200000);
	}
}

unsigned int capture_adc_data_mass(void)
{
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	int testbus_addr, width, vld;
	unsigned int tb_start, tb_depth;
	unsigned int start_addr = 0;

	/* capture point: common fe */
	testbus_addr = 0x1000;
	tb_depth = 10;
	/* sample bit width */
	width = 9;
	vld = 0x100000;

	/* enable arb */
	front_write_bits(0x39, 1, 30, 1);
	/* enable mask p2 */
	front_write_bits(0x3a, 1, 10, 1);
	/* Stop cap */
	front_write_bits(0x3a, 1, 12, 1);
	/* testbus addr */
	front_write_bits(0x39, testbus_addr, 0, 16);

	/* disable test_mode */
	front_write_bits(0x3a, 0, 13, 1);
	start_addr = devp->mem_start;

	/* 16M for T2 working use */
	start_addr += (16 * SZ_1M);
	front_write_reg(0x3c, start_addr);
	front_write_reg(0x3d, start_addr + ((CAP_SIZE + 2) << 20));
	tb_depth = CAP_SIZE + 2;
	/* set testbus width */
	front_write_bits(0x3a, width, 0, 5);
	/* collect by system clk */
	front_write_reg(0x3b, vld);
	/* disable mask p2 */
	front_write_bits(0x3a, 0, 10, 1);
	front_write_bits(0x39, 0, 31, 1);
	front_write_bits(0x39, 1, 31, 1);
	/* go tb */
	front_write_bits(0x3a, 0, 12, 1);
	wait_capture(0x3f, tb_depth, start_addr);
	/* stop tb */
	/* front_write_bits(0x3a, 1, 12, 1); */
	tb_start = front_read_reg(0x3f);

	return tb_start;
}

int write_usb_mass(struct dtvdemod_capture_s *cap, unsigned int read_start)
{
#ifdef DEMOD_KERNEL_WR
	int count;
	unsigned int i, memsize, y, block_size;
	int times;
	struct file *filp = NULL;
	loff_t pos = 0;
	void *buf = NULL;
	char *parm;
	mm_segment_t old_fs = get_fs();

	parm = cap->cap_dev_name;

	memsize = CAP_SIZE << 20;
	set_fs(KERNEL_DS);
	filp = filp_open(parm, O_RDWR | O_CREAT, 0666);
	if (IS_ERR(filp))
		return -1;

	buf =	phys_to_virt(read_start);
	times = memsize / PER_WR;
	block_size = PER_WR;

	for (i = 0; i < cap->cap_size; i++) {
		while (front_read_reg(0x3f) <= (read_start + memsize * 3 / 4))
			usleep_range(5000, 5001);

		for (y = 0; y < times; y++) {
			count = vfs_write(filp, buf + y * PER_WR, block_size, &pos);
			if (count <= 0)
				pr_info("block_size is %d, 0x%lx, count is %d\n", block_size,
					y * PER_WR, count);
			usleep_range(5000, 5001);
		}
	}

	vfs_fsync(filp, 0);
	filp_close(filp, NULL);
	set_fs(old_fs);

	/* stop tb */
	front_write_bits(0x3a, 1, 12, 1);
#endif
	return 0;
}

#ifdef DEMOD_KERNEL_WR
static u8 *demod_vmap(ulong addr, u32 size)
{
	u8 *vaddr = NULL;
	struct page **pages = NULL;
	u32 i, npages, offset = 0;
	ulong phys, page_start;
	/*pgprot_t pgprot = pgprot_noncached(PAGE_KERNEL);*/
	pgprot_t pgprot = PAGE_KERNEL;

	if (!PageHighMem(phys_to_page(addr)))
		return phys_to_virt(addr);

	offset = offset_in_page(addr);
	page_start = addr - offset;
	npages = DIV_ROUND_UP(size + offset, PAGE_SIZE);

	pages = kmalloc_array(npages, sizeof(struct page *), GFP_KERNEL);
	if (!pages)
		return NULL;

	for (i = 0; i < npages; i++) {
		phys = page_start + i * PAGE_SIZE;
		pages[i] = pfn_to_page(phys >> PAGE_SHIFT);
	}

	vaddr = vmap(pages, npages, VM_MAP, pgprot);
	if (!vaddr) {
		pr_err("the phy(%lx) vmaped fail, size: %d\n",
		       page_start, npages << PAGE_SHIFT);
		kfree(pages);
		return NULL;
	}

	kfree(pages);
	pr_info("[demod vmap] %s, pa(%lx) to va(%p), size: %d\n",
		__func__, page_start, vaddr, npages << PAGE_SHIFT);

	return vaddr + offset;
}
#endif

#ifdef DEMOD_KERNEL_WR
static void demod_unmap_phyaddr(u8 *vaddr)
{
	void *addr = (void *)(PAGE_MASK & (ulong)vaddr);

	if (is_vmalloc_or_module_addr(vaddr)) {
		vunmap(addr);
		PR_INFO("%s:%p\n", __func__, vaddr);
	}
}
#endif

#ifdef DEMOD_KERNEL_WR
static void demod_dma_flush(void *vaddr, int size, enum dma_data_direction dir)
{
	ulong phy_addr;
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();

	if (unlikely(!devp)) {
		PR_ERR("%s:devp NULL\n", __func__);
		return;
	}

	if (is_vmalloc_or_module_addr(vaddr)) {
		phy_addr = page_to_phys(vmalloc_to_page(vaddr))
			+ offset_in_page(vaddr);
		if (phy_addr && PageHighMem(phys_to_page(phy_addr))) {
			dma_sync_single_for_device(&devp->this_pdev->dev,
						   phy_addr, size, dir);
		}
		return;
	}
}
#endif

static int read_memory_to_file(char *path, unsigned int start_addr,
				unsigned int size)
{
#ifdef DEMOD_KERNEL_WR
	struct file *filp = NULL;
	loff_t pos = 0;
	void *buf = NULL;
	mm_segment_t old_fs = get_fs();

	if (!start_addr) {
		PR_ERR("start addr NULL\n");
		return -1;
	}

	if (unlikely(!path)) {
		PR_ERR("capture path NULL\n");
		return -2;
	}

	PR_INFO("capture data path:%s,addr:0x%x,size:%dM\n",
		path, start_addr, size / SZ_1M);

	set_fs(KERNEL_DS);
	filp = filp_open(path, O_RDWR | O_CREAT, 0666);

	buf = demod_vmap(start_addr, size);
	if (!buf) {
		PR_ERR("buf NULL\n");
		return -1;
	} else {
		PR_INFO("%s: buf:%p", __func__, buf);
	}

	demod_dma_flush(buf, size, DMA_FROM_DEVICE);
	vfs_write(filp, buf, size, &pos);
	demod_unmap_phyaddr(buf);
	vfs_fsync(filp, 0);
	filp_close(filp, NULL);
	set_fs(old_fs);
#endif
	return 0;
}

unsigned int capture_adc_data_once(char *path, unsigned int capture_mode,
		unsigned int test_mode, struct demod_priv *p_demod_priv)
{
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	int addr = 0, width = 0, vld = 0;
	unsigned int tb_start = 0, tb_depth = 0;
	unsigned int start_addr = 0;
	unsigned int top_saved = 0, polling_en = 0;
	//struct dvb_frontend *fe;
	struct aml_dtvdemod *demod = NULL, *tmp = NULL;
	unsigned int offset = 0, size = 0;

	if (unlikely(!devp)) {
		PR_ERR("%s:devp NULL\n", __func__);
		return -1;
	}

	list_for_each_entry(tmp, &devp->demod_list, list) {
		if (tmp->id == 0) {
			demod = tmp;
			//fe = &demod->frontend;
			break;
		}
	}

	if (unlikely(!demod)) {
		PR_ERR("%s:demod NULL\n", __func__);
		return -1;
	}

	PR_INFO("%s:[path]%s,[cap_mode]%d\n", __func__, path, capture_mode);
	switch (capture_mode) {
	case 0: /* common fe */
		if (demod_chip_eq(DTVDEMOD_HW_S4D) ||
			demod_chip_eq(DTVDEMOD_HW_S4) ||
			demod_chip_eq(DTVDEMOD_HW_S1A)) {
			addr = 0x101b;
			//tb_depth = 10;
			/* sample bit width */
			width = 19;
			vld = 0x100000;
		} else if (demod_chip_after_eq(DTVDEMOD_HW_T6X)) {
			addr = 0x1000;
			width = 11;
			vld = 0x100000;
		} else {
			addr = 0x1000;
			//tb_depth = 10;
			/* sample bit width */
			width = 9;
			vld = 0x100000;
		}
		break;

	case 3: /* ts stream */
		addr = 0x3000;
		//tb_depth = 100;
		/* sample bit width */
		width = 7;
		vld = 0x10000;
		break;

	case 4: /* T/T2 */
		addr = 0x1000;
		//tb_depth = 10;
		/* sample bit width */
		width = 11;
		vld = 0x100000;
		break;

	case 5: /* S/S2 */
		if (demod_chip_eq(DTVDEMOD_HW_S4D) ||
			demod_chip_eq(DTVDEMOD_HW_S4) ||
			demod_chip_eq(DTVDEMOD_HW_S1A) ||
			demod_chip_after_eq(DTVDEMOD_HW_T6X)) {
			addr = 0x101b;
			//tb_depth = 10;
			/* sample bit width */
			width = 19;
			vld = 0x100000;
		} else {
			addr = 0x1012;
			//tb_depth = 10;
			/* sample bit width */
			width = 19;
			vld = 0x100000;
		}
		break;

	case 6: /* diseqc in */
		addr = 0x1000;
		//tb_depth = 10;
		/* sample bit width */
		width = 9;
		vld = 0x100000;
		break;

	case 7: /* user define */
		addr = testbus_addr;
		//tb_depth = 10;
		/* sample bit width */
		width = testbus_width;
		vld = testbus_vld;
		break;

	default: /* common fe */
		addr = 0x1000;
		//tb_depth = 10;
		/* sample bit width */
		width = 9;
		vld = 0x100000;
		break;
	}

	PR_INFO("%s:testbus addr:0x%x,width:%d,vld:0x%x,read_only:%d\n",
			__func__, addr, width, vld, testbus_read_only);

	if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
		polling_en = devp->demod_thread;
		devp->demod_thread = 0;
		top_saved = demod_top_read_reg(DEMOD_TOP_CFG_REG_4);
		demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);
	}
	msleep(3000);
	/* enable arb */
	front_write_bits(0x39, 1, 30, 1);
	/* enable mask p2 */
	front_write_bits(0x3a, 1, 10, 1);
	/* Stop cap */
	front_write_bits(0x3a, 1, 12, 1);

	//tb_capture_en 0x39[28]: disable capture data to ddr enable
	if (demod_chip_after_eq(DTVDEMOD_HW_T5M))
		front_write_bits(0x39, 0, 28, 1);

	/* testbus addr */
	front_write_bits(0x39, addr, 0, 16);

	/* disable test_mode */
	if (test_mode || testbus_test_mode)
		front_write_bits(0x3a, 1, 13, 1);
	else
		front_write_bits(0x3a, 0, 13, 1);

	if (!demod_ddr_addr)
		start_addr = devp->mem_start;
	else
		start_addr = demod_ddr_addr;

	switch (demod->last_delsys) {
	case SYS_DTMB:
	case SYS_ISDBT:
		offset = 8 * SZ_1M;
		break;

	case SYS_DVBC_ANNEX_A:
	case SYS_DVBC_ANNEX_C:
	case SYS_ATSC:
	case SYS_ATSCMH:
	case SYS_DVBC_ANNEX_B:
	case SYS_DVBT:
	case SYS_DVBS:
	case SYS_DVBS2:
		offset = 0 * SZ_1M;
		break;

	case SYS_DVBT2:
		offset = 16 * SZ_1M;
		break;

	default:
		offset = 16 * SZ_1M;
		PR_ERR("unknown delsys\n");
		break;
	}

	if (!demod_ddr_size) {
		size = devp->mem_size - offset;
	} else {
		if (demod_ddr_size < devp->mem_size - offset)
			size = demod_ddr_size * SZ_1M;
		else
			size = devp->mem_size - offset;
	}

	PR_INFO("%s:capture_mode:%d,test_mode:%d,start_addr:0x%x,offset:%dM,size:%dM\n",
			__func__, capture_mode, test_mode || testbus_test_mode,
			start_addr, offset / SZ_1M, size / SZ_1M);

	start_addr += offset;
	front_write_reg(0x3c, start_addr);
	front_write_reg(0x3d, start_addr + size);
	tb_depth = size / SZ_1M;
	/* set testbus width */
	front_write_bits(0x3a, width, 0, 5);

	/* sel adc 10bit */
	if (width == 9)
		demod_top_write_bits(DEMOD_TOP_REGC, 0, 8, 1);
	else if (width == 11)/* sel adc 12bit */
		demod_top_write_bits(DEMOD_TOP_REGC, 1, 8, 1);

	/* collect by system clk */
	front_write_reg(0x3b, vld);
	/* disable mask p2 */
	if (!testbus_read_only) {
		front_write_bits(0x3a, 0, 10, 1);
		front_write_bits(0x39, 0, 31, 1);
		front_write_bits(0x39, 1, 31, 1);

		//tb_capture_en 0x39[28]: capture data to ddr enable
		if (demod_chip_after_eq(DTVDEMOD_HW_T5M))
			front_write_bits(0x39, 1, 28, 1);

		/* go tb */
		front_write_bits(0x3a, 0, 12, 1);
		wait_capture(0x3f, tb_depth, start_addr);
	}

	/* stop tb */
	front_write_bits(0x3a, 1, 12, 1);
	if (demod_chip_after_eq(DTVDEMOD_HW_T5M))
		front_write_bits(0x39, 0, 28, 1);

	tb_start = front_read_reg(0x3f);
	PR_INFO("%s: tb_start: %#x", __func__, tb_start);
	if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
		demod_top_write_reg(DEMOD_TOP_CFG_REG_4, top_saved);
		devp->demod_thread = polling_en;
	}

	if (p_demod_priv)
		p_demod_priv->size = size;

	if (!testbus_read_only) {
		read_memory_to_file(path, tb_start, size);
		if (p_demod_priv)
			p_demod_priv->data = tb_start;
	} else {
		read_memory_to_file(path, start_addr, size);
		if (p_demod_priv)
			p_demod_priv->data = start_addr;
	}

	return 0;
}

unsigned int clear_ddr_bus_data(struct aml_dtvdemod *demod)
{
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	int testbus_addr = 0, width = 0, vld = 0;
	unsigned int tb_start = 0, tb_depth = 0;
	unsigned int start_addr = 0;
	unsigned int top_saved = 0, polling_en = 0;
	unsigned int offset = 0, size = 0;

	testbus_addr = 0x1000;
	width = 9;
	vld = 0x100000;

	if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
		polling_en = devp->demod_thread;
		devp->demod_thread = 0;
		top_saved = demod_top_read_reg(DEMOD_TOP_CFG_REG_4);
		demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);
	}
	/* enable arb */
	front_write_bits(0x39, 1, 30, 1);
	/* enable mask p2 */
	front_write_bits(0x3a, 1, 10, 1);
	/* Stop cap */
	front_write_bits(0x3a, 1, 12, 1);

	//tb_capture_en 0x39[28]: disable capture data to ddr enable
	if (demod_chip_after_eq(DTVDEMOD_HW_T5M))
		front_write_bits(0x39, 0, 28, 1);

	/* testbus addr */
	front_write_bits(0x39, testbus_addr, 0, 16);

	/* enable test_mode */
	front_write_bits(0x3a, 1, 13, 1);
	start_addr = devp->mem_start;

	offset = 0 * SZ_1M;

	size = (1 * 1024) - offset;
	start_addr += offset;
	front_write_reg(0x3c, start_addr);
	front_write_reg(0x3d, start_addr + size);
	tb_depth = size / SZ_1M;
	/* set testbus width */
	front_write_bits(0x3a, width, 0, 5);

	/* sel adc 10bit */
	demod_top_write_bits(DEMOD_TOP_REGC, 0, 8, 1);

	/* collect by system clk */
	front_write_reg(0x3b, vld);
	/* disable mask p2 */
	front_write_bits(0x3a, 0, 10, 1);
	front_write_bits(0x39, 0, 31, 1);
	front_write_bits(0x39, 1, 31, 1);

	//tb_capture_en 0x39[28]: enable capture data to ddr enable
	if (demod_chip_after_eq(DTVDEMOD_HW_T5M))
		front_write_bits(0x39, 1, 28, 1);

	/* go tb */
	front_write_bits(0x3a, 0, 12, 1);

	wait_capture(0x3f, tb_depth, start_addr);

	//tb_capture_en 0x39[28]: disable capture data to ddr enable
	if (demod_chip_after_eq(DTVDEMOD_HW_T5M))
		front_write_bits(0x39, 0, 28, 1);

	/* stop tb */
	front_write_bits(0x3a, 1, 12, 1);
	tb_start = front_read_reg(0x3f);

	if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
		demod_top_write_reg(DEMOD_TOP_CFG_REG_4, top_saved);
		devp->demod_thread = polling_en;
	}

	PR_DBGL("%s ok\n", __func__);

	return 0;
}

static void dbg_ic_cfg_addr(struct amldtvdemod_device_s *devp)
{
	char *name_reg[ES_MAP_ADDR_NUM] = {
		"demod",
		"iohiu",
		"aobus",
		"reset",
	};
	struct ss_reg_phy *preg = &devp->reg_p[0];
	struct ss_reg_vt *regv = &devp->reg_v[0];
	int i = 0;

	PR_INFO("top:0x%x\n", devp->data->regoff.off_demod_top);
	PR_INFO("dvbc:0x%x\n", devp->data->regoff.off_dvbc);
	PR_INFO("dtmb:0x%x\n", devp->data->regoff.off_dtmb);
	PR_INFO("dvbt/isdbt:0x%x\n", devp->data->regoff.off_dvbt_isdbt);
	PR_INFO("isdbt:0x%x\n", devp->data->regoff.off_isdbt);
	PR_INFO("atsc:0x%x\n", devp->data->regoff.off_atsc);
	PR_INFO("front:0x%x\n", devp->data->regoff.off_front);
	PR_INFO("dvbt/t2:0x%x\n", devp->data->regoff.off_dvbt_t2);

	for (i = 0; i < ES_MAP_ADDR_NUM; i++)
		PR_INFO("%s:phy_addr=0x%x size=0x%x vir_addr=0x%p\n",
			name_reg[i], preg[i].phy_addr, preg[i].size, regv[i].v);
}

static void info_show(void)
{
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
	int agc_if_gain[3];
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
	int snr, lock_status;
	unsigned int ser;
#endif
	int strength = 0;
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct dtv_frontend_properties *c = NULL;
	struct aml_dtvdemod *demod = NULL;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
	unsigned int debug_mode = aml_demod_debug;
	int fw_ver = 0;
#endif
	char chip_name[30];
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	struct aml_demod_sts demod_sts;
#endif

	PR_INFO("DTV DEMOD state:\n");
	PR_INFO("demod_thread: %d\n", devp->demod_thread);
	get_chip_name(devp, chip_name);
	PR_INFO("hw version chip: %d, %s\n", devp->data->hw_ver, chip_name);
	PR_INFO("version: %s-%s\n", AMLDTVDEMOD_VER, DTVDEMOD_VER);
	dbg_ic_cfg_addr(devp);

	PR_INFO("agc_pin_direction: %d\n", devp->agc_direction);

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	PR_INFO("iq_swap: %d\n", dvbs_get_iq_swap());

	aml_diseqc_status(&devp->diseqc);
#endif
	list_for_each_entry(demod, &devp->demod_list, list) {
		strength = tuner_get_ch_power(&demod->frontend);

		c = &demod->frontend.dtv_property_cache;

		PR_INFO("demod [id %d]: 0x%p\n", demod->id, demod);
		PR_INFO("current delsys: %s\n", dtvdemod_get_cur_delsys(demod->last_delsys));
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		if (c->delivery_system == SYS_DVBT2) {
			if (demod_chip_after_eq(DTVDEMOD_HW_T3))
				fw_ver = dvbt_t2_rdb(0x48);
			PR_INFO("T2 FW ver: V%d.%s\n", fw_ver, AMLDTVDEMOD_T2_FW_VER);
		}
#endif
		PR_INFO("delsys:%d, freq:%d, sr:%d, bw:%d, modul:%d, invert:%d\n",
				c->delivery_system, c->frequency, c->symbol_rate,
				c->bandwidth_hz, c->modulation, c->inversion);

		switch (demod->last_delsys) {
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
		case SYS_DVBC_ANNEX_A:
		case SYS_DVBC_ANNEX_C:
		case SYS_DVBC_ANNEX_B:
			dvbc_status(demod, &demod_sts, NULL);
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
		case SYS_DTMB:
			dtmb_information(NULL);
			if (strength <= -56) {
				dtmb_read_agc(DTMB_D9_IF_GAIN, &agc_if_gain[0]);
				strength = dtmb_get_power_strength(agc_if_gain[0]);
			}
			break;
#endif
		case SYS_ISDBT:
			break;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
		case SYS_ATSC:
		case SYS_ATSCMH:
			if (demod->atsc_mode != VSB_8)
				return;

			snr = atsc_read_snr();
			PR_INFO("snr: %d\n", snr);

			if (demod_chip_after_eq(DTVDEMOD_HW_TL1))
				lock_status = dtvdemod_get_atsc_lock_sts(demod);
			else
				lock_status = atsc_read_reg(0x0980);

			PR_INFO("lock: %d\n", lock_status);

			ser = atsc_read_ser();
			PR_INFO("ser: %d\n", ser);
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		case SYS_DVBT:
			aml_demod_debug |= DBG_DVBT;
			dvbt_info(demod, NULL);
			aml_demod_debug = debug_mode;
			break;

		case SYS_DVBT2:
			aml_demod_debug |= DBG_DVBT;
			devp->demod_thread = 0;
			demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x182);
			dvbt2_info(demod, NULL);
			if (demod_is_t5d_cpu(devp))
				demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);

			devp->demod_thread = 1;
			aml_demod_debug = debug_mode;
			break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
		case SYS_DVBS:
		case SYS_DVBS2:
			PR_INFO("lock: %d\n", (dvbs_rd_byte(0x160) >> 3) & 0x1);
			dvbs_check_status(NULL);
			break;
#endif
		default:
			break;
		}

		PR_INFO("tuner strength: %d, 0x%x\n", strength, strength);
	}
}

static void dump_regs(struct aml_dtvdemod *demod)
{
	enum fe_delivery_system delsys = demod->last_delsys;
	unsigned int reg_start;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
	struct amldtvdemod_device_s *devp = (struct amldtvdemod_device_s *)demod->priv;
	unsigned int polling_en = 1;
#endif

	if (demod_chip_after_eq(DTVDEMOD_HW_TL1)) {
		pr_info("top start\n");
		for (reg_start = 0; reg_start <= 0xc; reg_start += 4)
			pr_info("[0x%x]=0x%x\n", reg_start, demod_top_read_reg(reg_start));
		pr_info("top end\n\n");

		pr_info("front start\n");
		for (reg_start = 0x20; reg_start <= 0x68; reg_start++)
			pr_info("[0x%x]=0x%x\n", reg_start, front_read_reg(reg_start));
		pr_info("front end\n\n");
	}

	switch (delsys) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
	case SYS_ATSC:
	case SYS_ATSCMH:
		pr_info("atsc start\n");
		if (demod_chip_eq(DTVDEMOD_HW_TXLX)) {
			for (reg_start = 0; reg_start <= 0xfff; reg_start++)
				pr_info("[0x%x]=x%x\n", reg_start, atsc_read_reg(reg_start));
		} else if (demod_chip_after_eq(DTVDEMOD_HW_TL1)) {
			for (reg_start = 0; reg_start <= 0xff; reg_start++)
				pr_info("[0x%x]=0x%x\n", reg_start, atsc_read_reg_v4(reg_start));
		}
		pr_info("atsc end\n");
		break;
#endif
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	case SYS_DVBC_ANNEX_A:
	case SYS_DVBC_ANNEX_C:
	case SYS_DVBC_ANNEX_B:
		pr_info("dvbc/j83b start\n");
		if (demod_chip_after_eq(DTVDEMOD_HW_TL1)) {
			for (reg_start = 0; reg_start <= 0xff; reg_start++)
				pr_info("[0x%x]=0x%x\n", reg_start,
						qam_read_reg(demod, reg_start));
		}
		pr_info("dvbc/j83b end\n");
		break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
	case SYS_DVBT:
	case SYS_DVBT2:
		pr_info("dvbt/t2 start\n");
		if (demod->last_delsys == SYS_DVBT2) {
			polling_en = devp->demod_thread;
			devp->demod_thread = 0;
			demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x182);
		}

		if (demod_chip_after_eq(DTVDEMOD_HW_T5D)) {
			for (reg_start = 0x0; reg_start <= 0xf4; reg_start++)
				pr_info("[0x%x]=0x%x\n", reg_start, dvbt_t2_rdb(reg_start));

			for (reg_start = 0x538; reg_start <= 0xfff; reg_start++)
				pr_info("[0x%x]=0x%x\n", reg_start, dvbt_t2_rdb(reg_start));

			for (reg_start = 0x1500; reg_start <= 0x3776; reg_start++)
				pr_info("[0x%x]=0x%x\n", reg_start, dvbt_t2_rdb(reg_start));
		}

		if (demod->last_delsys == SYS_DVBT2) {
			if (demod_is_t5d_cpu(devp))
				demod_top_write_reg(DEMOD_TOP_CFG_REG_4, 0x0);

			devp->demod_thread = polling_en;
		}
		pr_info("dvbt/t2 end\n");
		break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
	case SYS_DTMB:
		pr_info("dtmb start\n");
		for (reg_start = 0x0; reg_start <= 0xff; reg_start++)
			pr_info("[0x%x]=0x%x\n", reg_start, dtmb_read_reg(reg_start));

		pr_info("dtmb end\n");
		break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
	case SYS_ISDBT:
		pr_info("isdbt start\n");
		for (reg_start = 0x0; reg_start <= 0xff; reg_start++)
			pr_info("[0x%x]=0x%x\n", reg_start, dvbt_isdbt_rd_reg_new(reg_start));

		pr_info("isdbt end\n");
		break;
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	case SYS_DVBS:
	case SYS_DVBS2:
		pr_info("dvbs start\n");
		for (reg_start = 0x0; reg_start <= 0xfbf; reg_start++)
			pr_info("[0x%x]=0x%x\n", reg_start, dvbs_rd_byte(reg_start));

		pr_info("dvbs end\n");
		break;
#endif
	default:
		break;
	}
}

static ssize_t attr_store(const struct class *cls, const struct class_attribute *attr,
		const char *buf, size_t count)
{
	char *buf_orig, *parm[47] = {NULL};
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL, *tmp = NULL;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
	struct isdbt_tmcc_info tmcc_info;
#endif
	unsigned int capture_start = 0;
	unsigned int val = 0;
	unsigned int addr = 0;
	int ret = 0, s_val = 0;
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	unsigned int i;
#endif
	static struct dvb_frontend *fe;
	struct demod_config config;
	struct dtv_property tvp;
	unsigned int delay;
	enum fe_status sts;
	unsigned int cap_mode = 0, test_mode = 0;

	if (!buf)
		return count;

	buf_orig = kstrdup(buf, GFP_KERNEL);
	dtv_dmd_parse_param(buf_orig, (char **)&parm);

	list_for_each_entry(tmp, &devp->demod_list, list) {
		if (tmp->id == 0) {
			demod = tmp;
			fe = &demod->frontend;
			break;
		}
	}

	if (!demod) {
		fe = aml_dtvdm_attach(&config);
		if (!fe) {
			pr_err("fe NULL\n");
		} else {
			list_for_each_entry(tmp, &devp->demod_list, list) {
				if (tmp->id == 0) {
					demod = tmp;
					fe = &demod->frontend;
					break;
				}
			}
		}
	}

	if (!demod || !parm[0])
		goto fail_exec_cmd;

	if (parm[1]) {
		ret = kstrtouint(parm[1], 0, &val);
		if (ret)
			pr_err("parm[1] error %d\n", ret);
	}

	if (!strcmp(parm[0], "symb_rate")) {
		demod->symbol_rate_manu = val;
	} else if (!strcmp(parm[0], "symb_rate_en")) {
		demod->symb_rate_en = val;
	} else if (!strcmp(parm[0], "capture_mass")) {
		if (parm[1] && (strlen(parm[1]) < CAP_NAME_LEN)) /* path/name of ssd */
			strcpy(devp->capture_para.cap_dev_name, parm[1]);
		else
			goto fail_exec_cmd;

		if (parm[2] && (kstrtouint(parm[2], 10, &val) == 0)) /* capture size */
			devp->capture_para.cap_size = val;
		else
			goto fail_exec_cmd;

		capture_start = capture_adc_data_mass();
		write_usb_mass(&devp->capture_para, capture_start);
	} else if (!strcmp(parm[0], "capture_once")) {
		if (!parm[1]) {
			PR_ERR("%s:capture_once, no path para\n", __func__);
			goto fail_exec_cmd;
		}

		if (parm[2] && kstrtouint(parm[2], 10, &cap_mode) == 0) {
			if (parm[3] && kstrtouint(parm[3], 10, &test_mode) == 0)
				capture_adc_data_once(parm[1], cap_mode, test_mode, NULL);
			else
				capture_adc_data_once(parm[1], cap_mode, 0, NULL);
		} else {
			capture_adc_data_once(parm[1], 0, 0, NULL);
		}
	} else if (!strcmp(parm[0], "state")) {
		info_show();
	} else if (!strcmp(parm[0], "delsys")) {
		tvp.cmd = DTV_DELIVERY_SYSTEM;

		/* ref include/uapi/linux/dvb/frontend.h */
		if (val) {
			tvp.u.data = val;
			fe->dtv_property_cache.delivery_system = val;
		} else {
			tvp.u.data = SYS_DTMB;
			fe->dtv_property_cache.delivery_system = SYS_DTMB;
		}

		/* ref include/uapi/linux/dvb/frontend.h */
		if (parm[2] && (kstrtouint(parm[2], 10, &val)) == 0)
			fe->dtv_property_cache.frequency = val;
		else
			fe->dtv_property_cache.frequency = 88000000;

		if (parm[3] && (kstrtouint(parm[3], 10, &val)) == 0)
			fe->dtv_property_cache.symbol_rate = val;
		else
			fe->dtv_property_cache.symbol_rate = 0;

		if (parm[4] && (kstrtouint(parm[4], 10, &val)) == 0)
			fe->dtv_property_cache.bandwidth_hz = val;
		else
			fe->dtv_property_cache.bandwidth_hz = 8000000;

		if (parm[5] && (kstrtouint(parm[5], 10, &val)) == 0)
			fe->dtv_property_cache.modulation = val;
		else
			fe->dtv_property_cache.modulation = QAM_AUTO;

		if (fe->dtv_property_cache.delivery_system == SYS_DVBS ||
			fe->dtv_property_cache.delivery_system == SYS_DVBS2)
			fe->dtv_property_cache.frequency = fe->dtv_property_cache.frequency / 1000;

		if (fe->ops.init && demod->last_delsys == SYS_UNDEFINED)
			fe->ops.init(fe);
		if (fe->ops.set_property)
			fe->ops.set_property(fe, &tvp);
		if (fe->ops.tune)
			fe->ops.tune(fe, true, 0, &delay, &sts);
	} else if (!strcmp(parm[0], "tune")) {
		if (fe->ops.tune)
			fe->ops.tune(fe, val, 0, &delay, &sts);
	} else if (!strcmp(parm[0], "retune")) {
		if (fe->ops.tune)
			fe->ops.tune(fe, true, 0, &delay, &sts);
	} else if (!strcmp(parm[0], "stop_wr")) {
		devp->stop_reg_wr = val;
	} else if (!strcmp(parm[0], "timeout_atsc")) {
		demod->timeout_atsc_ms = val;
	} else if (!strcmp(parm[0], "timeout_dvbt")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		demod->timeout_dvbt_ms = val;
#endif
	} else if (!strcmp(parm[0], "timeout_dvbs")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
		demod->timeout_dvbs_ms = val;
#endif
	} else if (!strcmp(parm[0], "timeout_dvbc")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC
		demod->timeout_dvbc_ms = val;
#endif
	} else if (!strcmp(parm[0], "dump_reg")) {
		dump_regs(demod);
	} else if (!strcmp(parm[0], "get_plp")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		dvbt2_get_plp_dbg();
#endif
	} else if (!strcmp(parm[0], "set_plp")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		dvbt2_set_plpid(val);
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	} else if (!strcmp(parm[0], "lnb_sel")) {
		aml_diseqc_set_voltage(fe, (enum fe_sec_voltage)val);
	} else if (!strcmp(parm[0], "diseqc_reg")) {
		demod_dump_reg_diseqc();
	} else if (!strcmp(parm[0], "diseqc_dbg")) {
		aml_diseqc_dbg_en(val);
	} else if (!strcmp(parm[0], "diseqc_sts")) {
		aml_diseqc_status(&devp->diseqc);
	} else if (!strcmp(parm[0], "diseqc_cmd")) {
		diseqc_cmd_bypass = val;
	} else if (!strcmp(parm[0], "diseqc_burston")) {
		sendburst_on = val;
	} else if (!strcmp(parm[0], "diseqc_burstsa")) {
		aml_diseqc_toneburst_sa();
	} else if (!strcmp(parm[0], "diseqc_burstsb")) {
		aml_diseqc_toneburst_sb();
	} else if (!strcmp(parm[0], "diseqc_toneon")) {
		aml_diseqc_tone_on(&devp->diseqc, val);
#endif
	} else if (!strcmp(parm[0], "monitor")) {
		devp->print_on = val;
	} else if (!strcmp(parm[0], "strength_limit")) {
		if (parm[1] && (kstrtoint(parm[1], 10, &s_val)) == 0)
			devp->tuner_strength_limit = s_val;
	} else if (!strcmp(parm[0], "debug_on")) {
		devp->debug_on = val;
	} else if (!strcmp(parm[0], "dvbc_sel")) {
		demod->dvbc_sel = val;
	} else if (!strcmp(parm[0], "dvbsw")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			dvbs_wr_byte(addr, val);
			PR_INFO("dvbs wr addr:0x%x, val:0x%x\n", addr, val);
		}
	} else if (!strcmp(parm[0], "dvbsr")) {
		addr = val;
		val = dvbs_rd_byte(addr);
		PR_INFO("dvds rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "dvbsd")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			for (i = addr; i < (addr + val); i++)
				PR_INFO("dvds rd addr:0x%x, val:0x%x\n",
					i, dvbs_rd_byte(i));
		}
#endif
	} else if (!strcmp(parm[0], "dvbtr")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		addr = val;
		val = dvbt_t2_rdb(addr);
		PR_INFO("dvdt rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "dvbtw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			dvbt_t2_wrb(addr, val);
			PR_INFO("dvbt wr addr:0x%x, val:0x%x\n", addr, val);
		}
#endif
	} else if (!strcmp(parm[0], "topr")) {
		addr = val;
		val = demod_top_read_reg(addr);
		PR_INFO("top rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "topw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			demod_top_write_reg(addr, val);
			PR_INFO("top wr addr:0x%x, val:0x%x\n", addr, val);
		}
	} else if (!strcmp(parm[0], "frontr")) {
		addr = val;
		val = front_read_reg(addr);
		PR_INFO("front rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "frontw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			front_write_reg(addr, val);
			PR_INFO("front wr addr:0x%x, val:0x%x\n", addr, val);
		}
	} else if (!strcmp(parm[0], "atscr")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
		addr = val;
		val = atsc_read_reg_v4(addr);
		PR_INFO("atsc rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "atscw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			atsc_write_reg_v4(addr, val);
			PR_INFO("atsc wr addr:0x%x, val:0x%x\n", addr, val);
		}
#endif
	} else if (!strcmp(parm[0], "dvbcr")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC
		addr = val;
		val = qam_read_reg(demod, addr);
		PR_INFO("dvbc rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "dvbcw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			qam_write_reg(demod, addr, val);
			PR_INFO("dvbc wr addr:0x%x, val:0x%x\n", addr, val);
		}
#endif
	} else if (!strcmp(parm[0], "dtmbr")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
		addr = val;
		val = dtmb_read_reg(addr);
		PR_INFO("dtmb rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "dtmbw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			dtmb_write_reg(addr, val);
			PR_INFO("dtmb wr addr:0x%x, val:0x%x\n", addr, val);
		}
#endif
	} else if (!strcmp(parm[0], "isdbtr")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
		addr = val;
		val = dvbt_isdbt_rd_reg_new(addr);
		PR_INFO("isdbt rd addr:0x%x, val:0x%x\n", addr, val);
	} else if (!strcmp(parm[0], "isdbtw")) {
		addr = val;
		if (parm[2] && (kstrtouint(parm[2], 16, &val)) == 0) {
			dvbt_isdbt_wr_reg_new(addr, val);
			PR_INFO("isdbt wr addr:0x%x, val:0x%x\n", addr, val);
		}
#endif
	} else if (!strcmp(parm[0], "demod_thread")) {
		devp->demod_thread = val;
	} else if (!strcmp(parm[0], "demod_id")) {
		demod_id = val;
	} else if (!strcmp(parm[0], "blind_stop")) {
		devp->blind_scan_stop = val;
	} else if (!strcmp(parm[0], "blind_scan")) {
		if (!devp->blind_scan_stop) {
			PR_INFO("blind_scan already started\n");
		} else {
			PR_INFO("DTV_START_BLIND_SCAN\n");
			devp->blind_min_fre = 48000000;
			devp->blind_max_fre = 859000000;
			devp->blind_scan_stop = 0;
			schedule_work(&devp->blind_scan_work);
		}
	} else if (!strcmp(parm[0], "cr_val")) {
		devp->atsc_cr_step_size_dbg = val;
		PR_INFO("set atsc cr val 0x%x\n", devp->atsc_cr_step_size_dbg);
	} else if (!strcmp(parm[0], "ci_mode")) {
		if (demod->demod_status.delsys == SYS_DVBC_ANNEX_A) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC
			if (val == 0) {
				qam_write_bits(demod, 0x11, 0x90, 24, 8);
				demod->ci_mode = 0;
			} else if (val == 1) {
				qam_write_bits(demod, 0x11, 0x00, 24, 8);
				demod->ci_mode = 1;
			}
			PR_INFO("ic card set mode %d\n", val);
#endif
		} else {
			PR_INFO("not dvbc mode\n");
		}
	} else if (!strcmp(parm[0], "blind_min")) {
		devp->blind_debug_min_frc = val;
		PR_INFO("set blind frec min %d\n", devp->blind_debug_min_frc);
	} else if (!strcmp(parm[0], "blind_max")) {
		devp->blind_debug_max_frc = val;
		PR_INFO("set blind frec max %d\n", devp->blind_debug_max_frc);
	} else if (!strcmp(parm[0], "timeout_ddr_leave")) {
		demod->timeout_ddr_leave = val;
	} else if (!strcmp(parm[0], "register_dmc")) {
		demod_dmc_notifier();
	} else if (!strcmp(parm[0], "tmcc")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
		isdbt_get_tmcc_info(&tmcc_info);
#endif
	} else if (!strcmp(parm[0], "reload_fw")) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
		val = write_riscv_ram();
		PR_INFO("download t2 fw:%d\n", val);
#endif
	} else if (!strcmp(parm[0], "clear_ddr_bus")) {
		clear_ddr_bus_data(demod);
	} else if (!strcmp(parm[0], "priority")) {
#if IS_ENABLED(CONFIG_AMLOGIC_DDR_BANDWIDTH)
		set_demod_priority(val);
#endif
	}
	DEMOD_COMMON_ATTR_DEFINE()
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ISDBT
	DEMOD_ISDBT_ATTR_DEFINE()
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
	DEMOD_DTMB_ATTR_DEFINE()
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
	DEMOD_ATSC_ATTR_DEFINE()
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBT
	DEMOD_DVBT_ATTR_DEFINE()
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	DEMOD_DVBS_ATTR_DEFINE()
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	DEMOD_J83B_ATTR_DEFINE()
#endif
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBC
	DEMOD_DVBC_ATTR_DEFINE()
#endif
	else if (!strcmp(parm[0], "demod_dbg")) {
		aml_demod_debug = val;
	} else {
		PR_INFO("invalid cmd: %s\n", parm[0]);
	}

fail_exec_cmd:
	kfree(buf_orig);

	return count;
}

static ssize_t attr_show(const struct class *cls,
		const struct class_attribute *attr, char *buf)
{
	/* struct amldtvdemod_device_s *devp = dev_get_drvdata(dev); */
	ssize_t len = 0;

	len += sprintf(buf + len, "\nDTV Demod Usage:\n");
	len += sprintf(buf + len, "echo [CMD] > /sys/class/dtvdemod/attr\n");
	len += sprintf(buf + len, "CMD:\n");
	len += sprintf(buf + len, "\tdemod_dbg [val]\n");
	len += sprintf(buf + len, "\tsymb_rate [val]\n");
	len += sprintf(buf + len, "\tsymb_rate_en [val]\n");
	len += sprintf(buf + len, "\tstate\n");
	len += sprintf(buf + len, "\tdelsys [deliver_system] [frequency_hz] [symbol_rate_bps] [bw_hz] [modulation]\n");
	len += sprintf(buf + len, "\ttune [val]\n");
	len += sprintf(buf + len, "\tfrontw|topw|dvbsw|atscw|dvbcw|dvbtw [addr] [val]\n");
	len += sprintf(buf + len, "\tfrontr|topr|dvbsr|atscr|dvbcr|dvbtr [addr]\n");
	len += sprintf(buf + len, "\tdvbsd [addr] [len]\n");
	len += sprintf(buf + len, "\tlnb_sel [val]\n");
	len += sprintf(buf + len, "\tdiseqc_reg\n");
	len += sprintf(buf + len, "\tdiseqc_dbg [val]\n");
	len += sprintf(buf + len, "\tdiseqc_sts\n");
	len += sprintf(buf + len, "\tdiseqc_cmd [val]\n");
	len += sprintf(buf + len, "\tdiseqc_burston [val]\n");
	len += sprintf(buf + len, "\tdiseqc_burstsa\n");
	len += sprintf(buf + len, "\tdiseqc_burstsb\n");
	len += sprintf(buf + len, "\tdiseqc_toneon [val]\n");
	//len += sprintf(buf + len, "\tcapture_once /data/hcap_XXX.bin [mode]\n");
	//len += sprintf(buf + len,
	//"\t\tmode: 0 - others adc(default); 3 - ts, 4 - t/t2 adc; 5 - s/s2 adc.\n");

	return len;
}

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
static ssize_t dtmb_para_show(const struct class *cls,
		const struct class_attribute *attr, char *buf)
{
	int snr = 0, lock_status = 0, bch = 0, agc_if_gain[3] = { 0 };
	int strength = 0;
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL, *tmp = NULL;

	list_for_each_entry(tmp, &devp->demod_list, list) {
		if (tmp->id == 0) {
			demod = tmp;
			break;
		}
	}

	if (!demod)
		return 0;

	if (dtmb_mode == DTMB_READ_STRENGTH) {
		strength = tuner_get_ch_power(&demod->frontend);
		if (strength <= -56) {
			dtmb_read_agc(DTMB_D9_IF_GAIN, &agc_if_gain[0]);
			strength = dtmb_get_power_strength(agc_if_gain[0]);
		}
		return sprintf(buf, "strength %d\n", strength);
	} else if (dtmb_mode == DTMB_READ_SNR) {
		/*snr = dtmb_read_reg(DTMB_TOP_FEC_LOCK_SNR) & 0x3fff;*/
		snr = dtmb_reg_r_che_snr();
		snr = dtmb_convert_snr(snr);
		return sprintf(buf, "snr %d\n", snr);
	} else if (dtmb_mode == DTMB_READ_LOCK) {
		lock_status = dtmb_reg_r_fec_lock();
		return sprintf(buf, "lock_status %d\n", lock_status);
	} else if (dtmb_mode == DTMB_READ_BCH) {
		bch = dtmb_reg_r_bch();
		return sprintf(buf, "bch %d\n", bch);
	} else {
		return sprintf(buf, "dtmb can't match mode\n");
	}

	return 0;
}

static ssize_t dtmb_para_store(const struct class *cls, const struct class_attribute *attr,
		const char *buf, size_t count)
{
	if (buf[0] == '0')
		dtmb_mode = DTMB_READ_STRENGTH;
	else if (buf[0] == '1')
		dtmb_mode = DTMB_READ_SNR;
	else if (buf[0] == '2')
		dtmb_mode = DTMB_READ_LOCK;
	else if (buf[0] == '3')
		dtmb_mode = DTMB_READ_BCH;
	else
		PR_INFO("invalid cmd\n");

	return count;
}
#endif

#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
static ssize_t atsc_para_show(const struct class *cls,
		const struct class_attribute *attr, char *buf)
{
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
	int snr, lock_status;
	unsigned int ck;
#endif
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	unsigned int ser;
	int strength = 0;
#endif
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL, *tmp = NULL;

	list_for_each_entry(tmp, &devp->demod_list, list) {
		if (tmp->id == 0) {
			demod = tmp;
			break;
		}
	}

	if (!demod)
		return 0;

	if (demod->atsc_mode == QAM_64 || demod->atsc_mode == QAM_256 ||
		demod->atsc_mode == QAM_AUTO) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
		if (atsc_mode_para == ATSC_READ_STRENGTH) {
			strength = tuner_get_ch_power(&demod->frontend);
			return sprintf(buf, "strength %d\n", strength);
		} else if (atsc_mode_para == ATSC_READ_SER) {
			ser = (unsigned int)dvbc_get_per(demod);
			return sprintf(buf, "ser %d\n", ser);
		} else if (atsc_mode_para == ATSC_READ_FREQ) {
			return sprintf(buf, "freq %d\n", demod->freq);
		} else {
			return sprintf(buf, "atsc can't match mode\n");
		}
#endif
	} else if (demod->atsc_mode == VSB_8) {
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC
		if (atsc_mode_para == ATSC_READ_STRENGTH) {
			strength = tuner_get_ch_power(&demod->frontend);
			return sprintf(buf, "strength %d\n", strength);
		} else if (atsc_mode_para == ATSC_READ_SNR) {
			snr = atsc_read_snr();
			return sprintf(buf, "snr %d\n", snr);
		} else if (atsc_mode_para == ATSC_READ_LOCK) {
			lock_status = atsc_read_reg(0x0980);
			return sprintf(buf, "lock_status %x\n", lock_status);
		} else if (atsc_mode_para == ATSC_READ_SER) {
			ser = atsc_read_ser();
			return sprintf(buf, "ser %d\n", ser);
		} else if (atsc_mode_para == ATSC_READ_FREQ) {
			return sprintf(buf, "freq %d\n", demod->freq);
		} else if (atsc_mode_para == ATSC_READ_CK) {
			ck = atsc_read_ck();
			return sprintf(buf, "ck=0x%x lock=%d\n", ck, demod->last_status);
		} else {
			return sprintf(buf, "atsc can't match mode\n");
		}
#endif
	} else {
		return sprintf(buf, "atsc can't match mode.\n");
	}

	return 0;
}

static ssize_t atsc_para_store(const struct class *cls, const struct class_attribute *attr,
		const char *buf, size_t count)
{
	if (buf[0] == '0')
		atsc_mode_para = ATSC_READ_STRENGTH;
	else if (buf[0] == '1')
		atsc_mode_para = ATSC_READ_SNR;
	else if (buf[0] == '2')
		atsc_mode_para = ATSC_READ_LOCK;
	else if (buf[0] == '3')
		atsc_mode_para = ATSC_READ_SER;
	else if (buf[0] == '4')
		atsc_mode_para = ATSC_READ_FREQ;
	else if (buf[0] == '5')
		atsc_mode_para = ATSC_READ_CK;
	else
		PR_INFO("invalid cmd\n");

	return count;
}
#endif

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
static ssize_t diseq_cmd_store(const struct class *cla, const struct class_attribute *attr,
		const char *bu, size_t count)
{
	int tmpbuf[20] = {};
	int i;
	int cnt;
	struct dvb_diseqc_master_cmd cmd;
	/*int ret;*/
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL, *tmp = NULL;
	struct dvb_frontend *fe;

	if (unlikely(!devp)) {
		PR_ERR("%s:devp is NULL\n", __func__);
		return -1;
	}

	list_for_each_entry(tmp, &devp->demod_list, list) {
		if (tmp->id == 0) {
			demod = tmp;
			fe = &demod->frontend;
			break;
		}
	}

	if (unlikely(!demod)) {
		PR_ERR("demod NULL\n");
		return -1;
	}

	cnt = sscanf(bu, "%x %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x",
		    &tmpbuf[0], &tmpbuf[1], &tmpbuf[2], &tmpbuf[3],
		    &tmpbuf[4], &tmpbuf[5], &tmpbuf[6], &tmpbuf[7],
		    &tmpbuf[8], &tmpbuf[9], &tmpbuf[10], &tmpbuf[11],
		    &tmpbuf[12], &tmpbuf[13], &tmpbuf[14], &tmpbuf[15]);
	if (cnt < 0)
		return -EINVAL;
	if (cnt > 6)
		cnt = 6;

	for (i = 0; i < cnt; i++) {
		cmd.msg[i] = (char)tmpbuf[i];
		PR_INFO("0x%x\n", cmd.msg[i]);
	}
	cmd.msg_len = cnt;
	/* send diseqc msg */
	aml_diseqc_send_master_cmd(fe, &cmd);

	return count;
}

static ssize_t diseq_cmd_show(const struct class *cla,
	const struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "diseq_cmd debug interface\n");
}

static CLASS_ATTR_RW(diseq_cmd);
#endif
static CLASS_ATTR_RW(attr);
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
static CLASS_ATTR_RW(dtmb_para);
#endif
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
static CLASS_ATTR_RW(atsc_para);
#endif

int dtvdemod_create_class_files(struct class *clsp)
{
	int ret = 0;

#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
	ret = class_create_file(clsp, &class_attr_dtmb_para);
#endif
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	ret |= class_create_file(clsp, &class_attr_atsc_para);
#endif
	ret |= class_create_file(clsp, &class_attr_attr);
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	ret |= class_create_file(clsp, &class_attr_diseq_cmd);
#endif
	return ret;
}

void dtvdemod_remove_class_files(struct class *clsp)
{
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DTMB
	class_remove_file(clsp, &class_attr_dtmb_para);
#endif
#if defined CONFIG_AMLOGIC_DEMOD_SUPPORT_ATSC || defined CONFIG_AMLOGIC_DEMOD_SUPPORT_J83B
	class_remove_file(clsp, &class_attr_atsc_para);
#endif
	class_remove_file(clsp, &class_attr_attr);
#ifdef CONFIG_AMLOGIC_DEMOD_SUPPORT_DVBS
	class_remove_file(clsp, &class_attr_diseq_cmd);
#endif
}

void aml_demod_dbg_init(void)
{
	struct dentry *root_entry = dtvdemod_get_dev()->demod_root;
	struct dentry *entry;
	unsigned int i;

	root_entry = debugfs_create_dir("demod", NULL);
	if (!root_entry) {
		PR_INFO("Can't create debugfs dir\n");
		return;
	}

	for (i = 0; i < ARRAY_SIZE(demod_debug_files); i++) {
		entry = debugfs_create_file(demod_debug_files[i].name,
			demod_debug_files[i].mode,
			root_entry, NULL,
			demod_debug_files[i].fops);
		if (!entry)
			PR_INFO("Can't create debugfs file\n");
	}
}

void aml_demod_dbg_exit(void)
{
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct dentry *root_entry;

	if (unlikely(!devp)) {
		PR_ERR("devp NULL\n");
		return;
	}

	root_entry = devp->demod_root;

	if (root_entry)
		debugfs_remove_recursive(root_entry);
}

#if IS_ENABLED(CONFIG_AMLOGIC_DMC_DEV_ACCESS)
static int demod_dmc_dev_access_notify(struct notifier_block *nb, unsigned long id, void *data)
{
	struct dmc_dev_access_data *dmc = (struct dmc_dev_access_data *)data;
	struct amldtvdemod_device_s *devp = dtvdemod_get_dev();
	struct aml_dtvdemod *demod = NULL, *tmp = NULL;

	if (unlikely(!devp)) {
		PR_ERR("devp NULL\n");

		return 0;
	}

	list_for_each_entry(tmp, &devp->demod_list, list) {
		if (tmp->id == 0) {
			demod = tmp;
			break;
		}
	}

	if (!demod || demod->last_delsys == SYS_UNDEFINED) {
		PR_ERR("demod not work\n");

		return 0;
	}

	if (demod_dmc_id == id) {
		PR_ERR("id (%ld) == demod_dmc_id (%ld).\n", id, demod_dmc_id);

		demod_ddr_addr = dmc->addr;
		demod_ddr_size = dmc->size;

		capture_adc_data_once("/data/hdcp_dump.bin", 3, 0, NULL);

		demod_ddr_addr = 0;
		demod_ddr_size = 0;
	}

	return 0;
}

static struct notifier_block demod_dmc_dev_access_nb = {
	.notifier_call = demod_dmc_dev_access_notify,
};
#endif

void demod_dmc_notifier(void)
{
	demod_dmc_id = 0;

#if IS_ENABLED(CONFIG_AMLOGIC_DMC_DEV_ACCESS)
	if (demod_chip_eq(DTVDEMOD_HW_T5W))
		demod_dmc_id = register_dmc_dev_access_notifier("DEVICE0",
				&demod_dmc_dev_access_nb);
	else if (demod_chip_eq(DTVDEMOD_HW_T3))
		demod_dmc_id = register_dmc_dev_access_notifier("DEMOD",
				&demod_dmc_dev_access_nb);
	else
		demod_dmc_id = register_dmc_dev_access_notifier("DEVICE",
				&demod_dmc_dev_access_nb);
#endif
}
