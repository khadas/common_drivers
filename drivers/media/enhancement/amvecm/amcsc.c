// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/* Standard Linux headers */
#include <linux/types.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/debugfs.h>
#include <linux/uaccess.h>

#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/video_common.h>
#include <linux/amlogic/media/amvecm/amvecm.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include "arch/vpp_regs.h"
#ifdef CONFIG_AMLOGIC_MEDIA_TVIN
#include "../../vin/tvin/tvin_global.h"
#endif
#include "arch/vpp_hdr_regs.h"
#include "arch/hdr_curve.h"
#include <linux/amlogic/media/amvecm/cuva_alg.h>

/* use osd rdma reg w/r */
#include "../../osd/osd_rdma.h"
#endif

#include "amcsc.h"
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#include "amcsc_pip.h"
#include "set_hdr2_v0.h"
#include "s5_set_hdr2_v0.h"
#include "amve.h"

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#include <linux/amlogic/media/amdolbyvision/dolby_vision.h>
#else
#include <linux/amlogic/media/amdolbyvision/dolby_vision_ext.h>
#endif
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_PRIME_SL
#include <linux/amlogic/media/amprime_sl/prime_sl.h>
#endif
#include <linux/amlogic/media/video_sink/video_signal_notify.h>
#include <linux/amlogic/media/video_sink/video.h>
#include "hdr/am_hdr10_plus.h"
#include "hdr/am_hdr10_plus_ootf.h"
#include "hdr/gamut_convert.h"
#include "hdr/am_hdr10_tm.h"
#include "reg_helper.h"
#include <linux/amlogic/gki_module.h>
#include "color/ai_color.h"
#include "hdr/am_cuva_hdr_tm.h"
#include <linux/amlogic/media/vout/hdmitx_common/hdmitx_common.h>
#include "hdr/am_hdr_sbtm.h"
#include <linux/amlogic/media/di/dpss_interface.h>
#include "am_dma_ctrl.h"
#include "arch/vpp_regs.h"
#include "hdr/am_hdr10_tmo_fw.h"

uint debug_csc;
static int cur_mvc_type[VD_PATH_MAX];
static int cur_rgb_type[VD_PATH_MAX];
static int rgb_type_proc[VD_PATH_MAX];
static int cur_primesl_type[VD_PATH_MAX];
static int cur_vf_src_type[VD_PATH_MAX];
#define FORCE_RGB_PROCESS 1

uint hdr_hist_select;
/*used for TV color gamut to panel*/
uint gamut_conv_enable;
uint osd_gamut_conv_type;/*0:off, 1:bt709, 2:dci-p3, 3:bt2020*/
uint gamut_mapping0_en;
uint gamut_mapping1_en;
uint drv_gamut0_en = 1;
uint drv_gamut1_en = 1;
int gamut_dma_case = 1;

int pri_hdr;
int set_dummy_flag = 1;
int last_out_range = 10;
unsigned int last_signal_range;

static uint pre_gamut_conv_en;
static uint pre_gamut_mapping1_en;
static unsigned int pre_max_output_lum_sdr;
#endif
signed int vd1_contrast_offset;

signed int saturation_offset;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static bool cur_hdmi_out_fmt;

unsigned int muxio_ready_flag;
unsigned int muxio_de_link_mode;
unsigned int muxio_de_link_status = 1;
unsigned int muxio_link_delay_num;
unsigned int muxio_link_delay_cnt;

unsigned int pre_dpss_mode;
unsigned int dpss_mode;
enum hdr_type_e cur_dpss_src_format;
int cur_vf_src_type_dpss;
unsigned int cur_signal_type_dpss = 0xffffffff;

static unsigned int pre_flag_lc_evc;
unsigned int osd_csc_update_dpss;

#endif
bool limit_8bit_hdr10 = true;
struct hdr_cap_info_s hdr_cap_info;
int cur_vinfo_out_range = 0xff;
int cur_vinfo_out_cs = 0xff;

/*hdr------------------------------------*/
void hdr_osd_off(enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	enum hdr_process_sel cur_hdr_process[3];

	cur_hdr_process[0] =
		hdr_func(OSD1_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	cur_hdr_process[1] =
		hdr_func(OSD2_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	cur_hdr_process[2] =
		hdr_func(OSD3_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	pr_csc(8, "am_vecm: module=OSDn_HDR, process=HDR_BYPASS(%d, %d, %d, %d)\n",
	       HDR_BYPASS, cur_hdr_process[0], cur_hdr_process[1], cur_hdr_process[2]);
#endif
}

void hdr_osd2_off(enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	enum hdr_process_sel cur_hdr_process;

	cur_hdr_process =
		hdr_func(OSD2_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	pr_csc(8, "am_vecm: module=OSD2_HDR, process=HDR_BYPASS(%d, %d)\n",
	       HDR_BYPASS, cur_hdr_process);
#endif
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
void hdr_osd3_off(enum vpp_index_e vpp_index)
{
	enum hdr_process_sel cur_hdr_process;

	cur_hdr_process =
		hdr_func(OSD3_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	pr_csc(8, "am_vecm: module=OSD3_HDR, process=HDR_BYPASS(%d, %d)\n",
	       HDR_BYPASS, cur_hdr_process);
}
#endif

void hdr_vd1_off(enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	enum hdr_process_sel cur_hdr_process;
	int silce_mode = 1;

	if (is_meson_s5_cpu())
		silce_mode = 4;/*bypass 4 vd1 slice no matter vd1 slice num*/
	else if (is_meson_t3x_cpu())
		silce_mode = 2;

	if (silce_mode == VD1_1SLICE) {
		cur_hdr_process =
			hdr_func(VD1_HDR, HDR_BYPASS,
				NULL, NULL, vpp_index);
	} else if (silce_mode == VD1_2SLICE) {
		cur_hdr_process =
			hdr_func(VD1_HDR, HDR_BYPASS,
				NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE1, HDR_BYPASS,
				NULL, NULL, vpp_index);
	} else if (silce_mode == VD1_4SLICE) {
		cur_hdr_process =
			hdr_func(VD1_HDR, HDR_BYPASS,
				NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE1, HDR_BYPASS,
				NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE2, HDR_BYPASS,
				NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE3, HDR_BYPASS,
				NULL, NULL, vpp_index);
	}
	pr_csc(8, "am_vecm: module=VD1_HDR, process=HDR_BYPASS(%d, %d)\n",
		HDR_BYPASS, cur_hdr_process);
#endif
}

void hdr_vd2_off(enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	enum hdr_process_sel cur_hdr_process;

	cur_hdr_process =
		hdr_func(VD2_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	pr_csc(8, "am_vecm: module=VD2_HDR, process=HDR_BYPASS(%d, %d)\n",
	       HDR_BYPASS, cur_hdr_process);
#endif
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
void hdr_vd3_off(enum vpp_index_e vpp_index)
{
	enum hdr_process_sel cur_hdr_process;

	cur_hdr_process =
		hdr_func(VD3_HDR, HDR_BYPASS,
			 NULL, NULL, vpp_index);
	pr_csc(8, "am_vecm: module=VD3_HDR, process=HDR_BYPASS(%d, %d)\n",
	       HDR_BYPASS, cur_hdr_process);
}
#endif

void hdr_vd1_iptmap(enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	enum hdr_process_sel cur_hdr_process = HDR_BYPASS;
	int s5_silce_mode = get_s5_slice_mode();

	if (s5_silce_mode == VD1_1SLICE) {
		cur_hdr_process =
			hdr_func(VD1_HDR, IPT_MAP,
				 NULL, NULL, vpp_index);
	} else if (s5_silce_mode == VD1_2SLICE) {
		cur_hdr_process =
			hdr_func(VD1_HDR, IPT_MAP,
				 NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE1, IPT_MAP,
				 NULL, NULL, vpp_index);
	} else if (s5_silce_mode == VD1_4SLICE) {
		cur_hdr_process =
			hdr_func(VD1_HDR, IPT_MAP,
				 NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE1, IPT_MAP,
				 NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE2, IPT_MAP,
				 NULL, NULL, vpp_index);
		cur_hdr_process =
			hdr_func(S5_VD1_SLICE3, IPT_MAP,
				 NULL, NULL, vpp_index);
	}
	pr_csc(8, "module=VD1_HDR, process=IPT_MAP(%d, %d)\n",
	       IPT_MAP, cur_hdr_process);
#endif
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static struct hdr_data_t *phdr;

struct hdr_data_t *hdr_get_data(void)
{
	return phdr;
}

int is_hdr_cfg_osd_100(void)
{
	int ret = 0;

	if (phdr) {
		if (phdr->hdr_cfg.en_osd_lut_100)
			ret = phdr->hdr_cfg.en_osd_lut_100;
	}

	return ret;
}

void hdr_set_cfg_osd_100(int val)
{
	if (val > 0)
		phdr->hdr_cfg.en_osd_lut_100 = val;
	else
		phdr->hdr_cfg.en_osd_lut_100 = 0;
}

static ssize_t read_file_hdr_cfgosd(struct file *file, char __user *userbuf,
				    size_t count, loff_t *ppos)
{
	char buf[20];
	ssize_t len;

	len = snprintf(buf, 20, "%d\n", phdr->hdr_cfg.en_osd_lut_100);
	return simple_read_from_buffer(userbuf, count, ppos, buf, len);
}

static ssize_t write_file_hdr_cfgosd(struct file *file,
				     const char __user *userbuf,
				     size_t count, loff_t *ppos)
{
	int val = 0;
	char buf[20];
	int ret = 0;
	int cont2;

	cont2 = min_t(size_t, count, (sizeof(buf) - 1));

	/* copy_from_user() has correct logic and built-in checks.*/
	if (copy_from_user(buf, userbuf, cont2))
		return -EFAULT;
	buf[cont2] = 0;
	/* coverity[tainted_data] */
	ret = kstrtoint(buf, 0, &val);
	if (ret != 0) {
		pr_info("cfg_en_osd_100 do nothing!\n");
		return -EINVAL;
	}

	hdr_set_cfg_osd_100(val);

	pr_info("HDR: en_osd_lut_100: %d\n", phdr->hdr_cfg.en_osd_lut_100);

	return count;
}

static const struct file_operations file_ops_hdr_cfgosd = {
	.open		= simple_open,
	.read		= read_file_hdr_cfgosd,
	.write		= write_file_hdr_cfgosd,
};

struct hdr_debugfs_files_t {
	const char *name;
	const umode_t mode;
	const struct file_operations *fops;
};

static struct hdr_debugfs_files_t hdr_debugfs_files[] = {
	{"cfg_en_osd_100", S_IFREG | 0644, &file_ops_hdr_cfgosd},

};

static void hdr_debugfs_init(void)
{
	int i;
	struct dentry *ent;

	if (!phdr)
		return;

	if (phdr->dbg_root)
		return;

	/* Passing NULL as the second argument of debugfs_create_dir() is valid.
	 * Besides, phdr->dbg_root has been checked: return if it is NULL;
	 * otherwise the code proceeds
	 */
	/* coverity[var_deref_model] */
	phdr->dbg_root = debugfs_create_dir("hdr", NULL);
	if (!phdr->dbg_root) {
		pr_err("can't create debugfs dir hdr\n");
		return;
	}

	for (i = 0; i < ARRAY_SIZE(hdr_debugfs_files); i++) {
		ent =
		debugfs_create_file(hdr_debugfs_files[i].name,
				    hdr_debugfs_files[i].mode,
				    phdr->dbg_root, NULL,
				    hdr_debugfs_files[i].fops);
		if (!ent)
			pr_err("debugfs create failed\n");
	}
}

static void hdr_debugfs_exit(void)
{
	if (phdr && phdr->dbg_root)
		debugfs_remove(phdr->dbg_root);
}

void hdr_init(struct hdr_data_t *phdr_data)
{
	if (phdr_data) {
		phdr = phdr_data;
	} else {
		phdr = NULL;
		pr_err("%s failed\n", __func__);
		return;
	}

	hdr_debugfs_init();
}

void hdr_exit(void)
{
	hdr_debugfs_exit();
}

/*-----------------------------------------*/
static void vpp_set_mtx_en_read(void);
static void vpp_set_mtx_en_write(void);
#endif

struct hdr_osd_reg_s hdr_osd_reg = {
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	0x00000001, /* VIU_OSD1_MATRIX_CTRL 0x1a90 */
	0x00ba0273, /* VIU_OSD1_MATRIX_COEF00_01 0x1a91 */
	0x003f1f9a, /* VIU_OSD1_MATRIX_COEF02_10 0x1a92 */
	0x1ea801c0, /* VIU_OSD1_MATRIX_COEF11_12 0x1a93 */
	0x01c01e6a, /* VIU_OSD1_MATRIX_COEF20_21 0x1a94 */
	0x00000000, /* VIU_OSD1_MATRIX_COLMOD_COEF42 0x1a95 */
	0x00400200, /* VIU_OSD1_MATRIX_OFFSET0_1 0x1a96 */
	0x00000200, /* VIU_OSD1_MATRIX_PRE_OFFSET2 0x1a97 */
	0x00000000, /* VIU_OSD1_MATRIX_PRE_OFFSET0_1 0x1a98 */
	0x00000000, /* VIU_OSD1_MATRIX_PRE_OFFSET2 0x1a99 */
	0x1fd80000, /* VIU_OSD1_MATRIX_COEF22_30 0x1a9d */
	0x00000000, /* VIU_OSD1_MATRIX_COEF31_32 0x1a9e */
	0x00000000, /* VIU_OSD1_MATRIX_COEF40_41 0x1a9f */
	0x00000000, /* VIU_OSD1_EOTF_CTL 0x1ad4 */
	0x08000000, /* VIU_OSD1_EOTF_COEF00_01 0x1ad5 */
	0x00000000, /* VIU_OSD1_EOTF_COEF02_10 0x1ad6 */
	0x08000000, /* VIU_OSD1_EOTF_COEF11_12 0x1ad7 */
	0x00000000, /* VIU_OSD1_EOTF_COEF20_21 0x1ad8 */
	0x08000001, /* VIU_OSD1_EOTF_COEF22_RS 0x1ad9 */
	0x0,        /* VIU_OSD1_EOTF_3X3_OFST_0 0x1aa0 */
	0x0,        /* VIU_OSD1_EOTF_3X3_OFST_1 0x1aa1 */
	0x01c00000, /* VIU_OSD1_OETF_CTL 0x1adc */
	{
		/* eotf table */
		{ /* r map */
			0x0000, 0x0200, 0x0400, 0x0600, 0x0800, 0x0a00,
			0x0c00, 0x0e00, 0x1000, 0x1200, 0x1400, 0x1600,
			0x1800, 0x1a00, 0x1c00, 0x1e00, 0x2000, 0x2200,
			0x2400, 0x2600, 0x2800, 0x2a00, 0x2c00, 0x2e00,
			0x3000, 0x3200, 0x3400, 0x3600, 0x3800, 0x3a00,
			0x3c00, 0x3e00, 0x4000
		},
		{ /* g map */
			0x0000, 0x0200, 0x0400, 0x0600, 0x0800, 0x0a00,
			0x0c00, 0x0e00, 0x1000, 0x1200, 0x1400, 0x1600,
			0x1800, 0x1a00, 0x1c00, 0x1e00, 0x2000, 0x2200,
			0x2400, 0x2600, 0x2800, 0x2a00, 0x2c00, 0x2e00,
			0x3000, 0x3200, 0x3400, 0x3600, 0x3800, 0x3a00,
			0x3c00, 0x3e00, 0x4000
		},
		{ /* b map */
			0x0000, 0x0200, 0x0400, 0x0600, 0x0800, 0x0a00,
			0x0c00, 0x0e00, 0x1000, 0x1200, 0x1400, 0x1600,
			0x1800, 0x1a00, 0x1c00, 0x1e00, 0x2000, 0x2200,
			0x2400, 0x2600, 0x2800, 0x2a00, 0x2c00, 0x2e00,
			0x3000, 0x3200, 0x3400, 0x3600, 0x3800, 0x3a00,
			0x3c00, 0x3e00, 0x4000
		},
		/* oetf table */
		{ /* or map */
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000
		},
		{ /* og map */
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000
		},
		{ /* ob map */
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000,
			0x0000, 0x0000, 0x0000, 0x0000, 0x0000
		}
	},
	-1 /* shadow mode */
#endif
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#define HDR_VERSION   "----gxl_20180830---hdrv2_20200106-----\n"

static struct vframe_s *dbg_vf[VD_PATH_MAX] = {NULL, NULL};
struct master_display_info_s dbg_hdr_send;
static struct hdr_info receiver_hdr_info[HDR_VOUT_MAX];
union tx_packet dbg_pkt_data;

/* extra hdr process code, updated per signal change */
static u32 hdr_ex;
int print_lut_mtx;

/* bit 0: enable csc */
/* bit 1: enable osd csc */
/* bit 2: enable video csc */
/* bit 4: csc delay one frame */
uint csc_en = 0x7;

/* white balance adjust */
static bool cur_eye_protect_mode;

static int wb_val[10] = {
	0, /* wb enable */
	0, /* -1024~1023, r_pre_offset */
	0, /* -1024~1023, g_pre_offset */
	0, /* -1024~1023, b_pre_offset */
	1024, /* 0~2047, r_gain */
	1024, /* 0~2047, g_gain */
	1024, /* 0~2047, b_gain */
	0, /* -1024~1023, r_post_offset */
	0, /* -1024~1023, g_post_offset */
	0  /* -1024~1023, b_post_offset */
};

static enum vframe_source_type_e pre_src_type[VD_PATH_MAX] = {
	VFRAME_SOURCE_TYPE_COMP,
	VFRAME_SOURCE_TYPE_COMP,
	VFRAME_SOURCE_TYPE_COMP
};

static uint hdmi_csc_type = 0xffff;
#endif

uint cur_csc_type[VD_PATH_MAX] = {0xffff, 0xffff, 0xffff};

/* Android U force mode: hdr_policy = 4 */
/* 0: follow sink, 1: follow source, 2: debug, 0xff: bootup default value */
/* by default follow source to match default sdr_mode*/
uint hdr_policy;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static uint cur_hdr_policy = 0xff;
#endif
module_param(hdr_policy, uint, 0664);
MODULE_PARM_DESC(hdr_policy, "\n current hdr_policy\n");

unsigned int hdr_policy_bak;

/* 0: source: use src meta */
/* 1: Auto: 601/709=709 P3/2020=P3 */
/* 2: Native: 601/709=off P3/2020=2020 */
uint primary_policy;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static uint cur_primary_policy;

int boot_hdr_policy(char *str)
{
	if (strncmp("1", str, 1) == 0) {
		hdr_policy = 1; /*follow source*/
		pr_debug("boot hdr_policy: 1\n");
	} else if (strncmp("0", str, 1) == 0) {
		hdr_policy = 0; /*follow sink*/
		pr_debug("boot hdr_policy: 0\n");
	} else if (strncmp("2", str, 1) == 0) {
		hdr_policy = 2; /*force policy for vivid*/
		pr_debug("boot hdr_policy: 2\n");
	} else if (strncmp("4", str, 1) == 0) {
		hdr_policy = 4; /*force policy for u*/
		pr_debug("boot hdr_policy: 4\n");
	}
	return 1;
}
__setup("hdr_policy=", boot_hdr_policy);

int boot_hdr_debug(char *str)
{
	u32 cur_debug_csc = 0;

	if (strncmp("4", str, 1) == 0) {
		/* print more csc/dv log and disable flush hdr */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		debug_dolby = 0x103;
#endif
		debug_csc = 0xf;
		disable_flush_flag = 0xffffffff;
		cur_debug_csc = 4;
	} else if (strncmp("3", str, 1) == 0) {
		/* print more csc/dv log */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		debug_dolby = 0x103;
#endif
		debug_csc = 0xf;
		cur_debug_csc = 3;
	} else if (strncmp("2", str, 1) == 0) {
		/* only print csc/dv trigger status */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		debug_dolby = 0x100;
#endif
		debug_csc = 0xc;
		cur_debug_csc = 2;
	} else if (strncmp("1", str, 1) == 0) {
		/* only disable flush hdr core */
		disable_flush_flag = 0xffffffff;
		cur_debug_csc = 1;
	}
	if (cur_debug_csc)
		pr_info("enable hdr_debug: %d\n", cur_debug_csc);
	return 1;
}
__setup("hdr_debug=", boot_hdr_debug);
#endif

/* when get_hdr_policy() == 0 */
/* enum output_format_e */
/*	BT709 = 1,				*/
/*	BT2020 = 2,				*/
/*	BT2020_PQ = 3,			*/
/*	BT2020_PQ_DYNAMIC = 4,	*/
/*	BT2020_HLG = 5,			*/
/*	BT2100_IPT = 6			*/
/*	BT_BYPASS = 7			*/
/* BT2020 = 2: 2020 + gamma not support in hdmi now */
uint force_output; /* 0: no force */
module_param(force_output, uint, 0664);
MODULE_PARM_DESC(force_output, "\n current force_output\n");

int boot_hdr_force_mode(char *str)
{
	if (strncmp("3", str, 1) == 0) {
		force_output = 3; /*force hdr10*/
		pr_debug("boot output format: hdr10\n");
	} else if (strncmp("5", str, 1) == 0) {
		force_output = 5; /*force hlg*/
		pr_debug("boot output format: hlg\n");
	}
	return 1;
}
__setup("hdr_force_mode=", boot_hdr_force_mode);

int get_primary_policy(void)
{
	return primary_policy;
}
EXPORT_SYMBOL(get_primary_policy);

int get_hdr_policy(void)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	int dv_policy = 0;
	int dv_mode = 0;

	if (is_amdv_enable()) {
		/* sync hdr_policy with dolby_vision_policy */
		/* get current dolby_vision_mode */
		dv_policy = get_amdv_policy();
		dv_mode = get_amdv_target_mode();
		if (dv_mode != AMDV_OUTPUT_MODE_BYPASS) {
			/* use dv policy when dv is not bypassed */
			return dv_policy;
		}
	}
#endif
#endif
	return hdr_policy;
}
EXPORT_SYMBOL(get_hdr_policy);

void set_hdr_policy(int policy)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (is_amdv_enable())
		set_amdv_policy(policy);
	#endif
	hdr_policy = policy;
#endif
}
EXPORT_SYMBOL(set_hdr_policy);

void set_cur_hdr_policy(uint policy)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	cur_hdr_policy = policy;
#endif
}
EXPORT_SYMBOL(set_cur_hdr_policy);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
enum output_format_e get_force_output(void)
{
	return force_output;
}
EXPORT_SYMBOL(get_force_output);
#endif

void set_force_output(enum output_format_e output)
{
	force_output = output;
}
EXPORT_SYMBOL(set_force_output);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/* cuva_mode
 * 0: not cuva spicial mode, use for iptv to set no-cuva mode
 * 1: monitor, set 1 when cuva tv support monitor
 * 2: receiver, set 2 when cuva tv support receiver
 * 3: auto, default mode, means depend on sink support
 */
uint cuva_mode = 3;
module_param(cuva_mode, uint, 0664);
MODULE_PARM_DESC(cuva_mode, "\n set cuva_mode\n");

unsigned int tx_cuva_mode;
unsigned int cuva_dbg_mode;

enum cuva_mode_type_e get_cuva_mode(void)
{
	return cuva_mode;
}
EXPORT_SYMBOL(get_cuva_mode);

uint hdr_mode = 2; /* 0: hdr->hdr, 1:hdr->sdr, 2:auto */
module_param(hdr_mode, uint, 0664);
MODULE_PARM_DESC(hdr_mode, "\n set hdr_mode\n");

/* 0:hdr->hdr, 1:hdr->sdr, 2:hdr->hlg, 3:hdr->cuva */
/* 4:hdr->cuva_hlg*/
uint hdr_process_mode[VD_PATH_MAX];
uint cur_hdr_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};

/* 0:bypass, 1:hdr10p->hdr, 2:hdr10p->sdr, 3:hdr10p->hlg */
/* 4:hdr10p->cuva, 5:hdr10p->cuva_hlg*/
uint hdr10_plus_process_mode[VD_PATH_MAX];
uint cur_hdr10_plus_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};

/* 0:hlg->hlg, 1:hlg->sdr 2:hlg->hdr, 3:hlg->cuva*/
/* 4:hdr->cuva_hlg*/
uint hlg_process_mode[VD_PATH_MAX];
uint cur_hlg_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};

/* 0: bypass, 1:hlgp->hdr, 2:hlgp->sdr, 3:hdr10p->hlg */
/* 4:hlgp->cuva, 5:hlgp->cuva_hlg*/
uint hlg_plus_process_mode[VD_PATH_MAX];
uint cur_hlg_plus_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};
/* 0:bypass, 1:cuva->sdr, 2:cuva->hdr, 3:cuva->hlg */
/* 4:cuva->hdr10p, 5:cuva->cuva_hlg*/
uint cuva_hdr_process_mode[VD_PATH_MAX];
uint cur_cuva_hdr_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};

/* 0:bypass, 1:cuva_hlg->sdr, 2:cuva_hlg->hdr, 3:cuva_hlg->hlg */
/* 4:cuva_hlg->hdr, 5:cuva_hlg->cuva*/
uint cuva_hlg_process_mode[VD_PATH_MAX];
uint cur_cuva_hlg_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};

/* 0: tx don't support hdr10+, 1: tx support hdr10+*/
uint tx_hdr10_plus_support[HDR_VOUT_MAX];

static uint force_pure_hlg[VD_PATH_MAX];

uint sdr_mode; /* 0: sdr->sdr, 1:sdr->hdr, 2:auto */
static uint cur_sdr_mode;
module_param(sdr_mode, uint, 0664);
MODULE_PARM_DESC(sdr_mode, "\n set sdr_mode\n");

/* 0: sdr->sdr, 1:sdr->hdr, 2:sdr->hlg, 3:sdr->cuva, 4:sdr->cuva_hlg*/
uint sdr_process_mode[VD_PATH_MAX];
uint cur_sdr_process_mode[VD_PATH_MAX] = {PROC_OFF, PROC_OFF, PROC_OFF};

#ifndef CONFIG_AMLOGIC_REMOVE_OLD
static int sdr_saturation_offset = 20; /* 0: sdr->sdr, 1:sdr->hdr */
#endif

uint force_csc_type = 0xff;

static uint cur_hdr_support[VD_PATH_MAX];
static uint cur_colorimetry_support[VD_PATH_MAX];
static uint cur_hlg_support[VD_PATH_MAX];
static uint cur_color_fmt[VD_PATH_MAX];

uint range_control;/*range_control 0:limit 1:full*/

/* bit 0: use source primary,*/
/* bit 1: use display primary,*/
/* bit 2: adjust contrast according to source lumin,*/
/* bit 3: adjust saturation according to source lumin */
/* bit 4: convert HLG to HDR if sink not supprot HLG but HDR */
uint hdr_flag = (1 << 0) | (1 << 1) | (0 << 2) | (0 << 3) | (1 << 4);
#endif

/* 0: off, 1: normal, 2: bypass */
static int video_process_status[VD_PATH_MAX] = {2, 2, 2, 2, 2};

void set_hdr_module_status(enum vd_path_e vd_path, int status)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	video_process_status[vd_path] = status;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	pr_csc(4, "%d: set video_process_status[VD%d] = %d, dv %s %s %d\n",
	       __LINE__,

	       vd_path + 1, status,
	       is_amdv_enable() ? "en" : "",
	       is_amdv_on() ? "on" : "",
	       get_dv_support_info());
#else
	pr_csc(4, "%d: set video_process_status[VD%d] = %d\n",
	       __LINE__,
	       vd_path + 1, status);
#endif
#endif
}
EXPORT_SYMBOL(set_hdr_module_status);

/* for t7 vd2 hdmi tx mode change*/
unsigned int vout2_change_flag;

void set_vout2_change(unsigned int flag)
{
	vout2_change_flag = flag;
}
EXPORT_SYMBOL(set_vout2_change);

unsigned int get_vout2_change(void)
{
	return vout2_change_flag;
}
EXPORT_SYMBOL(get_vout2_change);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#define PROC_FLAG_FORCE_PROCESS 1
static uint video_process_flags[VD_PATH_MAX];

uint rdma_flag =
	(1 << VPP_MATRIX_OSD) |
	(1 << VPP_MATRIX_VD1) |
	(1 << VPP_MATRIX_VD2) |
	(1 << VPP_MATRIX_POST) |
	(1 << VPP_MATRIX_XVYCC);

#define MAX_KNEE_SETTING 35

int lut_289_en = 1;

/*for gxtvbb(968), only 289 point lut for hdr curve set */
/*default for 350nit panel*/
unsigned int lut_289_mapping[LUT_289_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0x9, 0xa, 0xb, 0xd, 0xe, 0x10, 0x11, 0x12,
	  0x14, 0x15, 0x17, 0x18, 0x1a, 0x1c, 0x1d, 0x1f,
	  0x20, 0x22, 0x24, 0x26, 0x27, 0x29, 0x2b, 0x2d,
	 0x2f,  0x31,  0x33,  0x35,  0x37,  0x39,  0x3b,  0x3d,
	 0x40,  0x42,  0x44,  0x46,  0x49,  0x4b,  0x4e,  0x50,
	 0x53,  0x55,  0x58,  0x5a,  0x5d,  0x60,  0x62,  0x65,
	 0x68,  0x6b,  0x6e,  0x71,  0x74,  0x77,  0x7a,  0x7e,
	 0x81,  0x84,  0x87,  0x8b,  0x8e,  0x92,  0x95,  0x99,
	 0x9d,  0xa1,  0xa4,  0xa8,  0xac,  0xb0,  0xb4,  0xb8,
	 0xbc,  0xc1,  0xc5,  0xc9,  0xce,  0xd2,  0xd7,  0xdc,
	 0xe0,  0xe5,  0xea,  0xef,  0xf4,  0xf9,  0xfe,  0x104,
	 0x109,  0x10e,  0x114,  0x11a,  0x11f,  0x125,  0x12b,  0x131,
	 0x137,  0x13d,  0x143,  0x14a,  0x150,  0x156,  0x15d,  0x164,
	 0x16b,  0x172,  0x179,  0x180,  0x187,  0x18e,  0x196,  0x19d,
	 0x1a5,  0x1ad,  0x1b5,  0x1bd,  0x1c5,  0x1cd,  0x1d6,  0x1de,
	 0x1e7,  0x1f0,  0x1f9,  0x202,  0x20b,  0x214,  0x21e,  0x227,
	 0x231,  0x23b,  0x245,  0x24f,  0x25a,  0x264,  0x26f,  0x27a,
	 0x285,  0x290,  0x29c,  0x2a7,  0x2b3,  0x2bf,  0x2cb,  0x2d7,
	 0x2e3,  0x2f0,  0x2fd,  0x30a,  0x317,  0x325,  0x332,  0x33e,
	 0x34a,  0x356,  0x362,  0x36d,  0x377,  0x381,  0x38b,  0x394,
	 0x39c,  0x3a4,  0x3ac,  0x3b3,  0x3ba,  0x3c1,  0x3c7,  0x3cd,
	 0x3d2,  0x3d7,  0x3db,  0x3df,  0x3e3,  0x3e6,  0x3e9,  0x3ec,
	 0x3ef,  0x3f1,  0x3f3,  0x3f5,  0x3f6,  0x3f7,  0x3f8,  0x3f9,
	 0x3fa,  0x3fa,  0x3fb,  0x3fb,  0x3fb,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,  0x3fc,
	 0x3fc, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff,
	0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff,
	0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff,
	0x3ff
};

int knee_factor; /* 0 ~ 256, 128 = 0.5 */
int knee_interpolation_mode = 1; /* 0: linear, 1: cubic */

#define NUM_MATRIX_PARAM 16
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
static uint customer_matrix_param[NUM_MATRIX_PARAM] = {
	0, 0, 0,
	0x0d49, 0x1b4d, 0x1f6b,
	0x1f01, 0x0910, 0x1fef,
	0x1fdb, 0x1f32, 0x08f3,
	0, 0, 0,
	1
};

static bool customer_matrix_en = true;
#endif

#define INORM	50000
#define BL		16

static u32 bt709_primaries[3][2] = {
	{0.30 * INORM + 0.5, 0.60 * INORM + 0.5},	/* G */
	{0.15 * INORM + 0.5, 0.06 * INORM + 0.5},	/* B */
	{0.64 * INORM + 0.5, 0.33 * INORM + 0.5},	/* R */
};

static u32 bt709_white_point[2] = {
	0.3127 * INORM + 0.5, 0.3290 * INORM + 0.5
};

static u32 bt2020_primaries[3][2] = {
	{0.17 * INORM + 0.5, 0.797 * INORM + 0.5},	/* G */
	{0.131 * INORM + 0.5, 0.046 * INORM + 0.5},	/* B */
	{0.708 * INORM + 0.5, 0.292 * INORM + 0.5},	/* R */
};

static u32 bt2020_white_point[2] = {
	0.3127 * INORM + 0.5, 0.3290 * INORM + 0.5
};

/* 0: off, 1: on */
static int customer_master_display_en;
static uint customer_master_display_param[12] = {
	0.17 * INORM + 0.5, 0.797 * INORM + 0.5,      /* G */
	0.131 * INORM + 0.5, 0.046 * INORM + 0.5,     /* B */
	0.708 * INORM + 0.5, 0.292 * INORM + 0.5,     /* R */
	0.3127 * INORM + 0.5, 0.3290 * INORM + 0.5,   /* W */
	5000 * 10000, 50,
	/* man/min lumin */
	5000, 50
	/* content lumin and frame average */
};

int force_customer_panel_lumin;

static int pre_customer_panel_lumin = 380;
int customer_panel_lumin = 380;
int customer_hdr_clipping;

/* 0: off, 1: on */
static int customer_hdmi_display_en;
static uint customer_hdmi_display_param[14] = {
	9, /* color primary = bt2020 */
	16, /* characteristic = st2084 */
	0.17 * INORM + 0.5, 0.797 * INORM + 0.5,      /* G */
	0.131 * INORM + 0.5, 0.046 * INORM + 0.5,     /* B */
	0.708 * INORM + 0.5, 0.292 * INORM + 0.5,     /* R */
	0.3127 * INORM + 0.5, 0.3290 * INORM + 0.5,   /* W */
	9997 * 10000, 0,
	/* man/min lumin */
	5000, 50
	/* content lumin and frame average */
};

/* sat offset when > 1200 and <= 1200 */
static uint extra_sat_lut[2] = {16, 32};

/* norm to 128 as 1, LUT can be changed */
static uint extra_con_lut[5] = {144, 136, 132, 130, 128};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT

static uint clip(uint y, uint ymin, uint ymax)
{
	return (y > ymax) ? ymax : ((y < ymin) ? ymin : y);
}
#endif
static const int coef[] = {
	  0,   256,     0,     0, /* phase 0  */
	 -2,   256,     2,     0, /* phase 1  */
	 -4,   256,     4,     0, /* phase 2  */
	 -5,   254,     7,     0, /* phase 3  */
	 -7,   254,    10,    -1, /* phase 4  */
	 -8,   252,    13,    -1, /* phase 5  */
	-10,   251,    16,    -1, /* phase 6  */
	-11,   249,    19,    -1, /* phase 7  */
	-12,   247,    23,    -2, /* phase 8  */
	-13,   244,    27,    -2, /* phase 9  */
	-14,   242,    31,    -3, /* phase 10 */
	-15,   239,    35,    -3, /* phase 11 */
	-16,   236,    40,    -4, /* phase 12 */
	-17,   233,    44,    -4, /* phase 13 */
	-17,   229,    49,    -5, /* phase 14 */
	-18,   226,    53,    -5, /* phase 15 */
	-18,   222,    58,    -6, /* phase 16 */
	-18,   218,    63,    -7, /* phase 17 */
	-19,   214,    68,    -7, /* phase 18 */
	-19,   210,    73,    -8, /* phase 19 */
	-19,   205,    79,    -9, /* phase 20 */
	-19,   201,    83,    -9, /* phase 21 */
	-19,   196,    89,   -10, /* phase 22 */
	-19,   191,    94,   -10, /* phase 23 */
	-19,   186,   100,   -11, /* phase 24 */
	-18,   181,   105,   -12, /* phase 25 */
	-18,   176,   111,   -13, /* phase 26 */
	-18,   171,   116,   -13, /* phase 27 */
	-18,   166,   122,   -14, /* phase 28 */
	-17,   160,   127,   -14, /* phase 28 */
	-17,   155,   133,   -15, /* phase 30 */
	-16,   149,   138,   -15, /* phase 31 */
	-16,   144,   144,   -16  /* phase 32 */
};

int cubic_interpolation(int y0, int y1, int y2, int y3, int mu)
{
	int c0, c1, c2, c3;
	int d0, d1, d2, d3;

	if (mu <= 32) {
		c0 = coef[(mu << 2) + 0];
		c1 = coef[(mu << 2) + 1];
		c2 = coef[(mu << 2) + 2];
		c3 = coef[(mu << 2) + 3];
		d0 = y0; d1 = y1; d2 = y2; d3 = y3;
	} else {
		c0 = coef[((64 - mu) << 2) + 0];
		c1 = coef[((64 - mu) << 2) + 1];
		c2 = coef[((64 - mu) << 2) + 2];
		c3 = coef[((64 - mu) << 2) + 3];
		d0 = y3; d1 = y2; d2 = y1; d3 = y0;
	}
	return (d0 * c0 + d1 * c1 + d2 * c2 + d3 * c3 + 128) >> 8;
}

static int knee_lut_on;
static int cur_knee_factor = -1;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void load_knee_lut(int on)
{
	int i, j, k, mu;
	int value, addr_tmp, data_temp;
	int final_knee_setting[MAX_KNEE_SETTING] = {0};
	int *plist;

	plist = final_knee_setting;

	if (cur_knee_factor != knee_factor && !lut_289_en && (on)) {
		pr_csc(1, "Knee_factor changed from %d to %d\n",
		       cur_knee_factor, knee_factor);
		for (i = 0; i < MAX_KNEE_SETTING; i++) {
			plist[i] =
				plist[i] + (((plist[i]
				- plist[i]) * knee_factor) >> 8);
			if (plist[i] > 0x3ff)
				plist[i] = 0x3ff;
			else if (plist[i] < 0)
				plist[i] = 0;
		}
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_CTL, 0x0);
		for (j = 0; j < 3; j++) {
			addr_tmp = XVYCC_LUT_R_ADDR_PORT + 2 * j;
			data_temp = XVYCC_LUT_R_DATA_PORT + 2 * j;
			for (i = 0; i < 16; i++) {
				VSYNC_WRITE_VPP_REG(addr_tmp, i);
				value = plist[0]
					+ (((plist[1]
					- plist[0]) * i) >> 4);
				value = clip(value, 0, 0x3ff);
				VSYNC_WRITE_VPP_REG(data_temp, value);
				if (j == 0)
					pr_csc(1,
					       "xvycc_lut[%1d][%3d] = 0x%03x\n",
					       j, i, value);
			}
			for (i = 16; i < 272; i++) {
				mu = ((i - 16) & 0x7) << 3;
				k = 1 + ((i - 16) >> 3);
				VSYNC_WRITE_VPP_REG(addr_tmp, i);
				if (knee_interpolation_mode == 0)
					value = plist[k]
						+ (((plist[k + 1]
						- plist[k])
						* ((i - 16) & 0x7)) >> 3);
				else
					value =
					cubic_interpolation(plist[k - 1],
							    plist[k],
							    plist[k + 1],
							    plist[k + 2],
							    mu);
				value = clip(value, 0, 0x3ff);
				VSYNC_WRITE_VPP_REG(data_temp, value);
				if (j == 0)
					pr_csc(1,
					       "xvycc_lut[%1d][%3d] = 0x%03x\n",
					       j, i, value);
			}
			for (i = 272; i < 289; i++) {
				k = MAX_KNEE_SETTING - 2;
				VSYNC_WRITE_VPP_REG(addr_tmp, i);
				value = plist[k]
					+ (((plist[k + 1]
					- plist[k])
					* (i - 272)) >> 4);
				value = clip(value, 0, 0x3ff);
				VSYNC_WRITE_VPP_REG(data_temp, value);
				if (j == 0)
					pr_csc(1,
					       "xvycc_lut[%1d][%3d] = 0x%03x\n",
					       j, i, value);
			}
		}
		cur_knee_factor = knee_factor;
	}

	if (cur_knee_factor != knee_factor && lut_289_en && on) {
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_CTL, 0x0);
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_R_ADDR_PORT, 0);
		for (i = 0; i < LUT_289_SIZE; i++)
			VSYNC_WRITE_VPP_REG(XVYCC_LUT_R_DATA_PORT,
					    lut_289_mapping[i]);
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_R_ADDR_PORT + 2, 0);
		for (i = 0; i < LUT_289_SIZE; i++)
			VSYNC_WRITE_VPP_REG(XVYCC_LUT_R_DATA_PORT + 2,
					    lut_289_mapping[i]);
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_R_ADDR_PORT + 4, 0);
		for (i = 0; i < LUT_289_SIZE; i++)
			VSYNC_WRITE_VPP_REG(XVYCC_LUT_R_DATA_PORT + 4,
					    lut_289_mapping[i]);
		cur_knee_factor = knee_factor;
	}

	if (on) {
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_CTL, 0x7f);
		knee_lut_on = 1;
	} else {
		VSYNC_WRITE_VPP_REG(XVYCC_LUT_CTL, 0x0f);
		knee_lut_on = 0;
	}
}
#endif

/***************************** gxl hdr ****************************/
/* 16 for [-2048, 0), 32 for [0, 1024), 17 for [1024, 2048) */
#define EOTF_INV_LUT_NEG2048_SIZE 16
#define EOTF_INV_LUT_SIZE 32
#define EOTF_INV_LUT_1024_SIZE 17

#define INVLUT_SDR2HDR 0x1
#define INVLUT_HLG 0x2
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static unsigned int int_lut_sel[] = {0};
#endif

static int invlut_y_neg[EOTF_INV_LUT_NEG2048_SIZE] = {
	-2048, -1920, -1792, -1664,
	-1536, -1408, -1280, -1152,
	-1024, -896, -768, -640,
	-512, -384, -256, -128
};

static unsigned int invlut_y[EOTF_INV_LUT_SIZE] = {
	0, 32, 64, 96, 128, 160, 192, 224,
	256, 288, 320, 352, 384, 416, 448, 480,
	512, 544, 576, 608, 640, 672, 704, 736,
	768, 800, 832, 864, 896, 928, 960, 992
};

static unsigned int invlut_y_1024[EOTF_INV_LUT_1024_SIZE] = {
	1024, 1088, 1152, 1216,
	1280, 1344, 1408, 1472,
	1536, 1600, 1664, 1728,
	1792, 1856, 1920, 1984,
	2047
};

static unsigned int invlut_hlg_y[EOTF_INV_LUT_SIZE] = {
	    0, 14, 28, 48, 69, 91, 114, 138,
	  163, 188, 215, 241, 269, 297, 325, 354,
	  383, 415, 450, 490, 535, 579, 622, 663,
	  705, 745, 786, 826, 866, 905, 945, 985
};

#define EOTF_LUT_SIZE 33
static unsigned int osd_eotf_r_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

static unsigned int osd_eotf_g_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

static unsigned int osd_eotf_b_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

static unsigned int video_eotf_r_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

static unsigned int video_eotf_g_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

static unsigned int video_eotf_b_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

#define EOTF_COEFF_NORM(a) ((int)((((a) * 4096.0) + 1) / 2))
#define EOTF_COEFF_SIZE 10
#define EOTF_COEFF_RIGHTSHIFT 1
static int osd_eotf_coeff[EOTF_COEFF_SIZE] = {
	EOTF_COEFF_NORM(1.0), EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(0.0),
	EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(1.0), EOTF_COEFF_NORM(0.0),
	EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(1.0),
	EOTF_COEFF_RIGHTSHIFT /* right shift */
};

static int video_eotf_coeff[EOTF_COEFF_SIZE] = {
	EOTF_COEFF_NORM(1.0), EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(0.0),
	EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(1.0), EOTF_COEFF_NORM(0.0),
	EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(0.0), EOTF_COEFF_NORM(1.0),
	EOTF_COEFF_RIGHTSHIFT /* right shift */
};

static unsigned int reload_mtx;
unsigned int reload_lut;

/******************** osd oetf **************/
static unsigned int osd_oetf_r_mapping[OSD_OETF_LUT_SIZE] = {
		0, 4, 8, 12,
		16, 20, 24, 28,
		31, 62, 93, 124,
		155, 186, 217, 248,
		279, 310, 341, 372,
		403, 434, 465, 496,
		527, 558, 589, 620,
		651, 682, 713, 744,
		775, 806, 837, 868,
		899, 930, 961, 992,
		1023
};

static unsigned int osd_oetf_g_mapping[OSD_OETF_LUT_SIZE] = {
		0, 4, 8, 12,
		16, 20, 24, 28,
		31, 62, 93, 124,
		155, 186, 217, 248,
		279, 310, 341, 372,
		403, 434, 465, 496,
		527, 558, 589, 620,
		651, 682, 713, 744,
		775, 806, 837, 868,
		899, 930, 961, 992,
		1023
};

static unsigned int osd_oetf_b_mapping[OSD_OETF_LUT_SIZE] = {
		0, 4, 8, 12,
		16, 20, 24, 28,
		31, 62, 93, 124,
		155, 186, 217, 248,
		279, 310, 341, 372,
		403, 434, 465, 496,
		527, 558, 589, 620,
		651, 682, 713, 744,
		775, 806, 837, 868,
		899, 930, 961, 992,
		1023
};

/************ video oetf ***************/
#define VIDEO_OETF_LUT_SIZE 289
static unsigned int video_oetf_r_mapping[VIDEO_OETF_LUT_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	   4,    8,   12,   16,   20,   24,   28,   32,
	  36,   40,   44,   48,   52,   56,   60,   64,
	  68,   72,   76,   80,   84,   88,   92,   96,
	 100,  104,  108,  112,  116,  120,  124,  128,
	 132,  136,  140,  144,  148,  152,  156,  160,
	 164,  168,  172,  176,  180,  184,  188,  192,
	 196,  200,  204,  208,  212,  216,  220,  224,
	 228,  232,  236,  240,  244,  248,  252,  256,
	 260,  264,  268,  272,  276,  280,  284,  288,
	 292,  296,  300,  304,  308,  312,  316,  320,
	 324,  328,  332,  336,  340,  344,  348,  352,
	 356,  360,  364,  368,  372,  376,  380,  384,
	 388,  392,  396,  400,  404,  408,  412,  416,
	 420,  424,  428,  432,  436,  440,  444,  448,
	 452,  456,  460,  464,  468,  472,  476,  480,
	 484,  488,  492,  496,  500,  504,  508,  512,
	 516,  520,  524,  528,  532,  536,  540,  544,
	 548,  552,  556,  560,  564,  568,  572,  576,
	 580,  584,  588,  592,  596,  600,  604,  608,
	 612,  616,  620,  624,  628,  632,  636,  640,
	 644,  648,  652,  656,  660,  664,  668,  672,
	 676,  680,  684,  688,  692,  696,  700,  704,
	 708,  712,  716,  720,  724,  728,  732,  736,
	 740,  744,  748,  752,  756,  760,  764,  768,
	 772,  776,  780,  784,  788,  792,  796,  800,
	 804,  808,  812,  816,  820,  824,  828,  832,
	 836,  840,  844,  848,  852,  856,  860,  864,
	 868,  872,  876,  880,  884,  888,  892,  896,
	 900,  904,  908,  912,  916,  920,  924,  928,
	 932,  936,  940,  944,  948,  952,  956,  960,
	 964,  968,  972,  976,  980,  984,  988,  992,
	 996, 1000, 1004, 1008, 1012, 1016, 1020, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023
};

static unsigned int video_oetf_g_mapping[VIDEO_OETF_LUT_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	   4,    8,   12,   16,   20,   24,   28,   32,
	  36,   40,   44,   48,   52,   56,   60,   64,
	  68,   72,   76,   80,   84,   88,   92,   96,
	 100,  104,  108,  112,  116,  120,  124,  128,
	 132,  136,  140,  144,  148,  152,  156,  160,
	 164,  168,  172,  176,  180,  184,  188,  192,
	 196,  200,  204,  208,  212,  216,  220,  224,
	 228,  232,  236,  240,  244,  248,  252,  256,
	 260,  264,  268,  272,  276,  280,  284,  288,
	 292,  296,  300,  304,  308,  312,  316,  320,
	 324,  328,  332,  336,  340,  344,  348,  352,
	 356,  360,  364,  368,  372,  376,  380,  384,
	 388,  392,  396,  400,  404,  408,  412,  416,
	 420,  424,  428,  432,  436,  440,  444,  448,
	 452,  456,  460,  464,  468,  472,  476,  480,
	 484,  488,  492,  496,  500,  504,  508,  512,
	 516,  520,  524,  528,  532,  536,  540,  544,
	 548,  552,  556,  560,  564,  568,  572,  576,
	 580,  584,  588,  592,  596,  600,  604,  608,
	 612,  616,  620,  624,  628,  632,  636,  640,
	 644,  648,  652,  656,  660,  664,  668,  672,
	 676,  680,  684,  688,  692,  696,  700,  704,
	 708,  712,  716,  720,  724,  728,  732,  736,
	 740,  744,  748,  752,  756,  760,  764,  768,
	 772,  776,  780,  784,  788,  792,  796,  800,
	 804,  808,  812,  816,  820,  824,  828,  832,
	 836,  840,  844,  848,  852,  856,  860,  864,
	 868,  872,  876,  880,  884,  888,  892,  896,
	 900,  904,  908,  912,  916,  920,  924,  928,
	 932,  936,  940,  944,  948,  952,  956,  960,
	 964,  968,  972,  976,  980,  984,  988,  992,
	 996, 1000, 1004, 1008, 1012, 1016, 1020, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023
};

static unsigned int video_oetf_b_mapping[VIDEO_OETF_LUT_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	   4,    8,   12,   16,   20,   24,   28,   32,
	  36,   40,   44,   48,   52,   56,   60,   64,
	  68,   72,   76,   80,   84,   88,   92,   96,
	 100,  104,  108,  112,  116,  120,  124,  128,
	 132,  136,  140,  144,  148,  152,  156,  160,
	 164,  168,  172,  176,  180,  184,  188,  192,
	 196,  200,  204,  208,  212,  216,  220,  224,
	 228,  232,  236,  240,  244,  248,  252,  256,
	 260,  264,  268,  272,  276,  280,  284,  288,
	 292,  296,  300,  304,  308,  312,  316,  320,
	 324,  328,  332,  336,  340,  344,  348,  352,
	 356,  360,  364,  368,  372,  376,  380,  384,
	 388,  392,  396,  400,  404,  408,  412,  416,
	 420,  424,  428,  432,  436,  440,  444,  448,
	 452,  456,  460,  464,  468,  472,  476,  480,
	 484,  488,  492,  496,  500,  504,  508,  512,
	 516,  520,  524,  528,  532,  536,  540,  544,
	 548,  552,  556,  560,  564,  568,  572,  576,
	 580,  584,  588,  592,  596,  600,  604,  608,
	 612,  616,  620,  624,  628,  632,  636,  640,
	 644,  648,  652,  656,  660,  664,  668,  672,
	 676,  680,  684,  688,  692,  696,  700,  704,
	 708,  712,  716,  720,  724,  728,  732,  736,
	 740,  744,  748,  752,  756,  760,  764,  768,
	 772,  776,  780,  784,  788,  792,  796,  800,
	 804,  808,  812,  816,  820,  824,  828,  832,
	 836,  840,  844,  848,  852,  856,  860,  864,
	 868,  872,  876,  880,  884,  888,  892,  896,
	 900,  904,  908,  912,  916,  920,  924,  928,
	 932,  936,  940,  944,  948,  952,  956,  960,
	 964,  968,  972,  976,  980,  984,  988,  992,
	 996, 1000, 1004, 1008, 1012, 1016, 1020, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023
};

#define COEFF_NORM(a) ((int)((((a) * 2048.0) + 1) / 2))
#define MATRIX_5x3_COEF_SIZE 24

/******* osd1 matrix0 *******/
/* default rgb to yuv_limit */
static int osd_matrix_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(0.2126),	COEFF_NORM(0.7152),	COEFF_NORM(0.0722),
	COEFF_NORM(-0.11457),	COEFF_NORM(-0.38543),	COEFF_NORM(0.5),
	COEFF_NORM(0.5),	COEFF_NORM(-0.45415),	COEFF_NORM(-0.045847),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int vd1_matrix_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(1.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(0.0),	COEFF_NORM(1.0),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int vd2_matrix_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(1.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(0.0),	COEFF_NORM(1.0),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int post_matrix_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(1.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(0.0),	COEFF_NORM(1.0),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int xvycc_matrix_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(1.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(0.0),	COEFF_NORM(1.0),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static unsigned int mtx_en_mux;
static unsigned int reload_mtx;
unsigned int reload_lut;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int RGB709_to_YUV709_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(0.2126),	COEFF_NORM(0.7152),	COEFF_NORM(0.0722),
	COEFF_NORM(-0.114572),	COEFF_NORM(-0.385428),	COEFF_NORM(0.5),
	COEFF_NORM(0.5),	COEFF_NORM(-0.454153),	COEFF_NORM(-0.045847),
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	0, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};
#endif

static int RGB709_to_YUV709l_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(0.181873),	COEFF_NORM(0.611831),	COEFF_NORM(0.061765),
	COEFF_NORM(-0.100251),	COEFF_NORM(-0.337249),	COEFF_NORM(0.437500),
	COEFF_NORM(0.437500),	COEFF_NORM(-0.397384),	COEFF_NORM(-0.040116),
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int RGB2020_to_YUV2020l_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(0.224732),	COEFF_NORM(0.580008),	COEFF_NORM(0.050729),
	COEFF_NORM(-0.122176),	COEFF_NORM(-0.315324),	COEFF_NORM(0.437500),
	COEFF_NORM(0.437500),	COEFF_NORM(-0.402312),	COEFF_NORM(-0.035188),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV709f_to_YUV709l_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, -512, -512, /* pre offset */
	COEFF_NORM(0.859),	COEFF_NORM(0),	COEFF_NORM(0),
	COEFF_NORM(0),	COEFF_NORM(0.878),	COEFF_NORM(0),
	COEFF_NORM(0),	COEFF_NORM(0),	COEFF_NORM(0.878),
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV709l_to_YUV709f_coeff[MATRIX_5x3_COEF_SIZE] = {
	64, -512, -512, /* pre offset */
	COEFF_NORM(1.16895),	COEFF_NORM(0),	COEFF_NORM(0),
	COEFF_NORM(0),	COEFF_NORM(1.14286),	COEFF_NORM(0),
	COEFF_NORM(0),	COEFF_NORM(0),	COEFF_NORM(1.14286),
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	0, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};
#endif

static int YUV709l_to_RGB709_coeff[MATRIX_5x3_COEF_SIZE] = {
	-64, -512, -512, /* pre offset */
	COEFF_NORM(1.16895),	COEFF_NORM(0.00000),	COEFF_NORM(1.79977),
	COEFF_NORM(1.16895),	COEFF_NORM(-0.21408),	COEFF_NORM(-0.53500),
	COEFF_NORM(1.16895),	COEFF_NORM(2.12069),	COEFF_NORM(0.00000),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int YUV709l_to_YUV2020_coeff[MATRIX_5x3_COEF_SIZE] = {
	-64, -512, -512, /* pre offset */
	0x400,	0x1fe4,	0x2b,
	0,	0x39f,	0x1fe5,
	0x0,	0xc,	0x321,
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV709f_to_RGB709_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, -512, -512, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.00000),	COEFF_NORM(1.575),
	COEFF_NORM(1.0),	COEFF_NORM(-0.187),	COEFF_NORM(-0.468),
	COEFF_NORM(1.0),	COEFF_NORM(1.856),	COEFF_NORM(0.00000),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV601l_to_YUV709l_coeff[MATRIX_5x3_COEF_SIZE] = {
	-64, -512, -512, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(-0.115),	COEFF_NORM(-0.207),
	COEFF_NORM(0),	COEFF_NORM(1.018),	COEFF_NORM(0.114),
	COEFF_NORM(0),	COEFF_NORM(0.075),	COEFF_NORM(1.025),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV601f_to_YUV709f_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, -512, -512, /* pre offset */
	COEFF_NORM(1.00000),	COEFF_NORM(-0.118),	COEFF_NORM(-0.212),
	COEFF_NORM(0.00000),	COEFF_NORM(1.018),	COEFF_NORM(0.114),
	COEFF_NORM(0.00000),	COEFF_NORM(0.075),	COEFF_NORM(1.025),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV709l_to_YUV601l_coeff[MATRIX_5x3_COEF_SIZE] = {
	-64, -512, -512, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.1),	COEFF_NORM(0.192),
	COEFF_NORM(0),	COEFF_NORM(0.990),	COEFF_NORM(-0.110),
	COEFF_NORM(0),	COEFF_NORM(-0.072),	COEFF_NORM(0.984),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV601l_to_YUV709f_coeff[MATRIX_5x3_COEF_SIZE] = {
	-64, -512, -512, /* pre offset */
	COEFF_NORM(1.164),	COEFF_NORM(-0.134),	COEFF_NORM(-0.241),
	COEFF_NORM(0),	COEFF_NORM(1.160),	COEFF_NORM(-0.129),
	COEFF_NORM(0),	COEFF_NORM(-0.085),	COEFF_NORM(1.167),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

static int YUV601f_to_YUV709l_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, -512, -512, /* pre offset */
	COEFF_NORM(0.859),	COEFF_NORM(-0.101),	COEFF_NORM(-0.182),
	COEFF_NORM(0),	COEFF_NORM(0.894),	COEFF_NORM(-0.100),
	COEFF_NORM(0),	COEFF_NORM(-0.066),	COEFF_NORM(0.900),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};
#endif

static int bypass_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(1.0),	COEFF_NORM(0.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(1.0),	COEFF_NORM(0.0),
	COEFF_NORM(0.0),	COEFF_NORM(0.0),	COEFF_NORM(1.0),
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/*  eotf matrix: bypass */
static int eotf_bypass_coeff[EOTF_COEFF_SIZE] = {
	EOTF_COEFF_NORM(1.0),	EOTF_COEFF_NORM(0.0),	EOTF_COEFF_NORM(0.0),
	EOTF_COEFF_NORM(0.0),	EOTF_COEFF_NORM(1.0),	EOTF_COEFF_NORM(0.0),
	EOTF_COEFF_NORM(0.0),	EOTF_COEFF_NORM(0.0),	EOTF_COEFF_NORM(1.0),
	EOTF_COEFF_RIGHTSHIFT /* right shift */
};

static int eotf_RGB709_to_RGB2020_coeff[EOTF_COEFF_SIZE] = {
	EOTF_COEFF_NORM(0.627441),	EOTF_COEFF_NORM(0.329285),
	EOTF_COEFF_NORM(0.043274),
	EOTF_COEFF_NORM(0.069092),	EOTF_COEFF_NORM(0.919556),
	EOTF_COEFF_NORM(0.011322),
	EOTF_COEFF_NORM(0.016418),	EOTF_COEFF_NORM(0.088058),
	EOTF_COEFF_NORM(0.895554),
	EOTF_COEFF_RIGHTSHIFT /* right shift */
};

/* post matrix: YUV2020 limit to RGB2020 */
static int YUV2020l_to_RGB2020_coeff[MATRIX_5x3_COEF_SIZE] = {
	-64, -512, -512, /* pre offset */
	COEFF_NORM(1.16895),	COEFF_NORM(0.00000),	COEFF_NORM(1.68526),
	COEFF_NORM(1.16895),	COEFF_NORM(-0.18806),	COEFF_NORM(-0.65298),
	COEFF_NORM(1.16895),	COEFF_NORM(2.15017),	COEFF_NORM(0.00000),
	0, 0, 0, /* 30/31/32 */
	0, 0, 0, /* 40/41/42 */
	0, 0, 0, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

/* eotf lut: linear */
static unsigned int eotf_33_linear_mapping[EOTF_LUT_SIZE] = {
	0x0000,	0x0200,	0x0400, 0x0600,
	0x0800, 0x0a00, 0x0c00, 0x0e00,
	0x1000, 0x1200, 0x1400, 0x1600,
	0x1800, 0x1a00, 0x1c00, 0x1e00,
	0x2000, 0x2200, 0x2400, 0x2600,
	0x2800, 0x2a00, 0x2c00, 0x2e00,
	0x3000, 0x3200, 0x3400, 0x3600,
	0x3800, 0x3a00, 0x3c00, 0x3e00,
	0x4000
};

/* osd oetf lut: linear */
static unsigned int oetf_41_linear_mapping[OSD_OETF_LUT_SIZE] = {
		0, 4, 8, 12,
		16, 20, 24, 28,
		31, 62, 93, 124,
		155, 186, 217, 248,
		279, 310, 341, 372,
		403, 434, 465, 496,
		527, 558, 589, 620,
		651, 682, 713, 744,
		775, 806, 837, 868,
		899, 930, 961, 992,
		1023
};
#endif

/* following array generated from model, do not edit */
int video_lut_switch;

/* gamma=2.200000 lumin=500 boost=0.075000 */
static unsigned int display_scale_factor =
	(unsigned int)((((1.000000) * 4096.0) + 1) / 2);

static unsigned int eotf_33_2084_mapping[EOTF_LUT_SIZE] = {
	    0,     3,     6,    11,    18,    27,    40,    58,
	   84,   119,   169,   237,   329,   455,   636,   881,
	 1209,  1648,  2234,  3014,  4050,  5425,  7251,  9673,
	12889, 13773, 14513, 15117, 15594, 15951, 16196, 16338,
	16383
};

static unsigned int oetf_289_gamma22_mapping[VIDEO_OETF_LUT_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,  125,  171,  206,  235,  259,  281,  302,
	 321,  339,  356,  371,  386,  401,  414,  427,
	 440,  453,  465,  476,  488,  498,  509,  519,
	 529,  539,  549,  558,  568,  577,  586,  595,
	 603,  612,  620,  628,  637,  645,  652,  660,
	 668,  675,  683,  690,  697,  705,  712,  719,
	 726,  733,  740,  748,  755,  763,  771,  778,
	 786,  793,  801,  808,  814,  821,  827,  832,
	 837,  842,  846,  849,  852,  854,  856,  858,
	 860,  862,  864,  866,  867,  869,  871,  873,
	 875,  877,  879,  880,  882,  884,  886,  887,
	 889,  891,  893,  894,  896,  898,  899,  901,
	 902,  904,  906,  907,  909,  910,  912,  914,
	 915,  917,  918,  920,  921,  923,  924,  925,
	 927,  928,  930,  931,  933,  934,  935,  937,
	 938,  939,  941,  942,  943,  945,  946,  947,
	 948,  950,  951,  952,  953,  954,  956,  957,
	 958,  959,  960,  961,  962,  963,  965,  966,
	 967,  968,  969,  970,  971,  972,  973,  974,
	 975,  976,  977,  978,  979,  980,  981,  981,
	 982,  983,  984,  985,  986,  987,  987,  988,
	 989,  990,  991,  991,  992,  993,  994,  995,
	 995,  996,  997,  997,  998,  999,  999, 1000,
	1001, 1001, 1002, 1003, 1003, 1004, 1004, 1005,
	1006, 1006, 1007, 1007, 1008, 1008, 1009, 1009,
	1010, 1010, 1011, 1011, 1012, 1012, 1012, 1013,
	1013, 1014, 1014, 1015, 1015, 1015, 1016, 1016,
	1016, 1017, 1017, 1017, 1018, 1018, 1018, 1019,
	1019, 1019, 1019, 1020, 1020, 1020, 1020, 1020,
	1021, 1021, 1021, 1021, 1021, 1022, 1022, 1022,
	1022, 1022, 1022, 1022, 1022, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023
};

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/* osd eotf lut: 709 */
static unsigned int osd_eotf_33_709_mapping[EOTF_LUT_SIZE] = {
	    0,   512,  1024,  1536,  2048,  2560,  3072,  3584,
	 4096,  4608,  5120,  5632,  6144,  6656,  7168,  7680,
	 8192,  8704,  9216,  9728, 10240, 10752, 11264, 11776,
	12288, 12800, 13312, 13824, 14336, 14848, 15360, 15872,
	16383
};

/* osd oetf lut: 2084 */
static unsigned int osd_oetf_41_2084_mapping[OSD_OETF_LUT_SIZE] = {
	   0,   21,   43,   64,   79,   90,  101,  111,
	 120,  174,  208,  233,  277,  313,  344,  372,
	 398,  420,  440,  459,  476,  492,  507,  522,
	 536,  549,  561,  574,  585,  596,  606,  616,
	 624,  632,  642,  661,  684,  706,  727,  749,
	1023
};

/* osd eotf lut: 709 from  */
static unsigned int osd_eotf_33_709_mapping_100[EOTF_LUT_SIZE] = {
	    0,     8,    37,    90,   169,   276,   412,   579,
	  776,  1006,  1268,  1564,  1894,  2258,  2658,  3094,
	 3566,  4075,  4621,  5204,  5826,  6486,  7185,  7923,
	 8701,  9518, 10376, 11274, 12213, 13194, 14215, 15279,
	16384
};

/* osd oetf lut: 2084 from  */
static unsigned int osd_oetf_41_2084_mapping_100[OSD_OETF_LUT_SIZE] = {
	   0,  110,  141,  162,  178,  191,  203,  212,
	 221,  270,  302,  325,  344,  360,  374,  386,
	 396,  406,  415,  423,  431,  438,  445,  451,
	 457,  462,  468,  473,  478,  482,  487,  491,
	 495,  499,  503,  507,  510,  514,  517,  520,
	 523
};

static unsigned int osd_eotf_33_709_mapping_290[EOTF_LUT_SIZE] = {
	    0,     8,    37,    90,   169,   276,   412,   579,
	  776,  1006,  1268,  1564,  1894,  2258,  2658,  3094,
	 3566,  4075,  4621,  5204,  5826,  6486,  7185,  7923,
	 8701,  9518, 10376, 11274, 12213, 13194, 14215, 15279,
	16384
};

/* osd oetf lut: 2084 from  */
static unsigned int osd_oetf_41_2084_mapping_290[OSD_OETF_LUT_SIZE] = {
	   0,  141,  178,  203,  221,  236,  249,  260,
	 270,  325,  360,  386,  406,  423,  438,  451,
	 462,  473,  482,  491,  499,  507,  514,  520,
	 527,  532,  538,  543,  548,  553,  558,  562,
	 567,  571,  575,  579,  583,  586,  590,  593,
	 596
};

static unsigned int osd_eotf_33_709_mapping_330[EOTF_LUT_SIZE] = {
	    0,     8,    37,    90,   169,   276,   412,   579,
	  776,  1006,  1268,  1564,  1894,  2258,  2658,  3094,
	 3566,  4075,  4621,  5204,  5826,  6486,  7185,  7923,
	 8701,  9518, 10376, 11274, 12213, 13194, 14215, 15279,
	16384
};

/* osd oetf lut: 2084 from  */
static unsigned int osd_oetf_41_2084_mapping_330[OSD_OETF_LUT_SIZE] = {
	   0,  166,  207,  233,  254,  270,  284,  296,
	 307,  366,  402,  429,  451,  469,  484,  498,
	 509,  520,  530,  539,  547,  555,  562,  569,
	 576,  582,  588,  593,  598,  603,  608,  613,
	 617,  621,  625,  629,  633,  637,  640,  644,
	 647
};

/* osd eotf lut: sdr->hlg */
static unsigned int osd_eotf_33_sdr2hlg_mapping[EOTF_LUT_SIZE] = {
	    0,   512,  1024,  1536,  2048,  2560,  3072,  3584,
	 4096,  4608,  5120,  5632,  6144,  6656,  7168,  7680,
	 8192,  8704,  9216,  9728, 10240, 10752, 11264, 11776,
	12288, 12800, 13312, 13824, 14336, 14848, 15360, 15872,
	16383
};

/* osd oetf lut:  sdr->hlg */
static unsigned int osd_oetf_41_sdr2hlg_mapping[OSD_OETF_LUT_SIZE] = {
	   0,   23,   36,   43,   49,   54,   59,   64,
	  69,   96,  127,  172,  218,  267,  316,  365,
	 415,  468,  519,  567,  607,  643,  676,  706,
	 733,  758,  782,  805,  826,  847,  866,  885,
	 903,  920,  936,  951,  965,  980,  994, 1009,
	1023
};

/* sdr eotf lut: 709 */
static unsigned int eotf_33_sdr_709_mapping[EOTF_LUT_SIZE] = {
	    0,   512,  1024,  1536,  2048,  2560,  3072,  3584,
	 4096,  4608,  5120,  5632,  6144,  6656,  7168,  7680,
	 8192,  8704,  9216,  9728, 10240, 10752, 11264, 11776,
	12288, 12800, 13312, 13824, 14336, 14848, 15360, 15872,
	16383
};

/* sdr oetf lut: 2084 */
static unsigned int oetf_sdr_2084_mapping[VIDEO_OETF_LUT_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,   32,   55,   72,   85,   96,  106,  115,
	 124,  132,  140,  147,  154,  160,  166,  171,
	 176,  181,  186,  190,  194,  198,  204,  208,
	 211,  215,  218,  221,  224,  227,  230,  233,
	 239,  245,  252,  257,  263,  268,  274,  279,
	 283,  288,  292,  296,  302,  306,  310,  315,
	 319,  323,  326,  331,  334,  339,  342,  346,
	 350,  354,  357,  361,  365,  368,  372,  376,
	 379,  382,  386,  389,  392,  396,  399,  402,
	 405,  408,  411,  413,  416,  419,  422,  424,
	 427,  429,  432,  434,  437,  439,  442,  444,
	 446,  449,  451,  454,  456,  459,  461,  463,
	 465,  468,  470,  472,  474,  476,  478,  481,
	 483,  485,  487,  489,  491,  493,  495,  497,
	 499,  501,  503,  505,  507,  509,  511,  513,
	 515,  516,  518,  520,  522,  524,  526,  527,
	 529,  531,  533,  535,  536,  538,  540,  541,
	 543,  545,  546,  548,  550,  551,  553,  555,
	 556,  558,  559,  561,  562,  564,  566,  567,
	 569,  570,  572,  573,  575,  576,  578,  579,
	 580,  582,  584,  585,  586,  588,  589,  591,
	 592,  594,  595,  596,  598,  599,  600,  602,
	 603,  604,  606,  607,  608,  609,  611,  612,
	 613,  615,  616,  617,  618,  619,  620,  621,
	 622,  623,  624,  625,  626,  627,  628,  629,
	 630,  631,  632,  634,  635,  636,  637,  638,
	 640,  641,  642,  644,  646,  648,  651,  654,
	 657,  661,  664,  666,  670,  672,  676,  678,
	 681,  684,  687,  690,  692,  695,  698,  701,
	 704,  706,  709,  712,  715,  718,  720,  723,
	 726,  729,  731,  734,  737,  740,  743,  746,
	 748,  751,  754,  758,  763,  772,  797,  833,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023
};
/* end of array generated from model */

/*HLG eotf and oetf curve*/
static unsigned int eotf_33_hlg_mapping[EOTF_LUT_SIZE] = {
	    0,     5,    21,    48,    85,   133,   192,   261,
	  341,   432,   533,   645,   768,   901,  1045,  1200,
	 1365,  1552,  1774,  2038,  2353,  2729,  3175,  3707,
	 4341,  5096,  5995,  7065,  8340,  9858, 11666, 13819,
	16383
};

static unsigned int oetf_289_2084_mapping[VIDEO_OETF_LUT_SIZE] = {
	   0,    0,    0,    0,    0,    0,    0,    0,
	   0,    0,    0,    0,    0,    0,    0,    0,
	0, 249, 301, 335, 360, 379, 396, 410,
	423, 434, 444, 453, 462, 470, 477, 484,
	491, 497, 502, 508, 513, 518, 523, 528,
	532, 536, 540, 544, 548, 552, 555, 559,
	562, 565, 568, 571, 574, 577, 580, 583,
	586, 588, 591, 593, 596, 598, 601, 603,
	605, 607, 609, 612, 614, 616, 618, 620,
	622, 624, 625, 627, 629, 631, 633, 634,
	636, 638, 640, 641, 643, 644, 646, 647,
	649, 651, 652, 653, 655, 656, 658, 659,
	661, 662, 663, 665, 666, 667, 668, 670,
	671, 672, 673, 675, 676, 677, 678, 679,
	681, 682, 683, 684, 685, 686, 687, 688,
	689, 690, 691, 692, 694, 695, 696, 697,
	698, 699, 699, 700, 701, 702, 703, 704,
	705, 706, 707, 708, 709, 710, 711, 711,
	712, 713, 714, 715, 716, 717, 717, 718,
	719, 720, 721, 721, 722, 723, 724, 725,
	725, 726, 727, 728, 728, 729, 730, 731,
	731, 732, 733, 734, 734, 735, 736, 736,
	737, 738, 738, 739, 740, 741, 741, 742,
	743, 743, 744, 744, 745, 746, 746, 747,
	748, 748, 749, 750, 750, 751, 751, 752,
	753, 753, 754, 754, 755, 756, 756, 757,
	757, 758, 759, 759, 760, 760, 761, 761,
	762, 762, 763, 764, 764, 765, 765, 766,
	766, 767, 767, 768, 768, 769, 769, 770,
	771, 771, 772, 772, 773, 773, 774, 774,
	775, 775, 776, 776, 777, 777, 778, 778,
	778, 779, 779, 780, 780, 781, 781, 782,
	782, 783, 783, 784, 784, 785, 785, 785,
	786, 786, 787, 787, 788, 788, 789, 789,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023
};
#endif

static int dvll_RGB_to_YUV709l_coeff[MATRIX_5x3_COEF_SIZE] = {
	0, 0, 0, /* pre offset */
	COEFF_NORM(0.181873), COEFF_NORM(0.611831), COEFF_NORM(0.061765),
	COEFF_NORM(-0.100251), COEFF_NORM(-0.337249), COEFF_NORM(0.437500),
	COEFF_NORM(0.437500), COEFF_NORM(-0.397384), COEFF_NORM(-0.040116),
	0, 0, 0, /* 10'/11'/12' */
	0, 0, 0, /* 20'/21'/22' */
	64, 512, 512, /* offset */
	0, 0, 0 /* mode, right_shift, clip_en */
};

/*static unsigned int oetf_289_709_mapping[VIDEO_OETF_LUT_SIZE] = {*/
/*	   0,    0,    0,    0,    0,    0,    0,    0,*/
/*	   0,    0,    0,    0,    0,    0,    0,    0,*/
/*	   0,   17,   35,   52,   70,   84,  100,  114,*/
/*	 127,  140,  151,  163,  173,  183,  193,  202,*/
/*	 211,  220,  228,  236,  244,  252,  259,  266,*/
/*	 274,  280,  287,  294,  300,  307,  313,  319,*/
/*	 325,  331,  337,  343,  349,  354,  360,  365,*/
/*	 371,  376,  381,  386,  391,  396,  401,  406,*/
/*	 411,  416,  421,  425,  430,  435,  439,  444,*/
/*	 448,  453,  457,  461,  466,  470,  474,  478,*/
/*	 482,  486,  491,  495,  499,  503,  506,  510,*/
/*	 514,  518,  522,  526,  530,  533,  537,  541,*/
/*	 544,  548,  552,  555,  559,  562,  566,  569,*/
/*	 573,  576,  580,  583,  586,  590,  593,  597,*/
/*	 600,  603,  606,  610,  613,  616,  619,  623,*/
/*	 626,  629,  632,  635,  638,  641,  644,  647,*/
/*	 651,  654,  657,  660,  663,  666,  668,  671,*/
/*	 674,  677,  680,  683,  686,  689,  692,  695,*/
/*	 697,  700,  703,  706,  709,  711,  714,  717,*/
/*	 720,  722,  725,  728,  730,  733,  736,  738,*/
/*	 741,  744,  746,  749,  752,  754,  757,  759,*/
/*	 762,  765,  767,  770,  772,  775,  777,  780,*/
/*	 782,  785,  787,  790,  792,  795,  797,  800,*/
/*	 802,  804,  807,  809,  812,  814,  817,  819,*/
/*	 821,  824,  826,  828,  831,  833,  835,  838,*/
/*	 840,  842,  845,  847,  849,  852,  854,  856,*/
/*	 858,  861,  863,  865,  867,  870,  872,  874,*/
/*	 876,  878,  881,  883,  885,  887,  889,  892,*/
/*	 894,  896,  898,  900,  902,  905,  907,  909,*/
/*	 911,  913,  915,  917,  919,  922,  924,  926,*/
/*	 928,  930,  932,  934,  936,  938,  940,  942,*/
/*	 944,  946,  948,  950,  952,  954,  956,  958,*/
/*	 960,  962,  964,  966,  968,  970,  972,  974,*/
/*	 976,  978,  980,  982,  984,  986,  988,  990,*/
/*	 992,  994,  996,  998, 1000, 1002, 1004, 1006,*/
/*	1008, 1010, 1012, 1014, 1016, 1018, 1020, 1022,*/
/*	1023*/
/*};*/
/*end HLG eotf and oetf curve*/

#define SIGN(a) (((a) < 0) ? "-" : "+")
#define DECI(a) ((a) / 1024)
#define FRAC(a) ({ \
	typeof(a) _a = a; \
	((((_a) >= 0) ? \
	((_a) & 0x3ff) : ((~(_a) + 1) & 0x3ff)) * 10000 / 1024); })

const char matrix_name[7][16] = {
	"OSD",
	"VD1",
	"POST",
	"XVYCC",
	"EOTF",
	"OSD_EOTF",
	"VD2"
};

static void print_vpp_matrix(int m_select, int *s, int on)
{
	unsigned int size;

	if (!s)
		return;
	if (m_select == VPP_MATRIX_OSD)
		size = MATRIX_5x3_COEF_SIZE;
	else if (m_select == VPP_MATRIX_POST)
		size = MATRIX_5x3_COEF_SIZE;
	else if (m_select == VPP_MATRIX_VD1)
		size = MATRIX_5x3_COEF_SIZE;
	else if (m_select == VPP_MATRIX_VD2)
		size = MATRIX_5x3_COEF_SIZE;
	else if (m_select == VPP_MATRIX_XVYCC)
		size = MATRIX_5x3_COEF_SIZE;
	else if (m_select == VPP_MATRIX_EOTF)
		size = EOTF_COEFF_SIZE;
	else if (m_select == VPP_MATRIX_OSD_EOTF)
		size = EOTF_COEFF_SIZE;
	else
		return;

	pr_csc(1, "%s matrix %s:\n", matrix_name[m_select],
	       on ? "on" : "off");

	if (size == MATRIX_5x3_COEF_SIZE) {
		pr_csc(1,
		       "\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
		       SIGN(s[0]), DECI(s[0]), FRAC(s[0]),
		       SIGN(s[3]), DECI(s[3]), FRAC(s[3]),
		       SIGN(s[4]), DECI(s[4]), FRAC(s[4]),
		       SIGN(s[5]), DECI(s[5]), FRAC(s[5]),
		       SIGN(s[18]), DECI(s[18]), FRAC(s[18]));
		pr_csc(1,
		       "\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
		       SIGN(s[1]), DECI(s[1]), FRAC(s[1]),
		       SIGN(s[6]), DECI(s[6]), FRAC(s[6]),
		       SIGN(s[7]), DECI(s[7]), FRAC(s[7]),
		       SIGN(s[8]), DECI(s[8]), FRAC(s[8]),
		       SIGN(s[19]), DECI(s[19]), FRAC(s[19]));
		pr_csc(1,
		       "\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
		       SIGN(s[2]), DECI(s[2]), FRAC(s[2]),
		       SIGN(s[9]), DECI(s[9]), FRAC(s[9]),
		       SIGN(s[10]), DECI(s[10]), FRAC(s[10]),
		       SIGN(s[11]), DECI(s[11]), FRAC(s[11]),
		       SIGN(s[20]), DECI(s[20]), FRAC(s[20]));
		if (s[21]) {
			pr_csc(1, "\t\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
			       SIGN(s[12]), DECI(s[12]), FRAC(s[12]),
			       SIGN(s[13]), DECI(s[13]), FRAC(s[13]),
			       SIGN(s[14]), DECI(s[14]), FRAC(s[14]));
			pr_csc(1, "\t\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
			       SIGN(s[15]), DECI(s[15]), FRAC(s[15]),
			       SIGN(s[16]), DECI(s[16]), FRAC(s[16]),
			       SIGN(s[17]), DECI(s[17]), FRAC(s[17]));
		}
		if (s[22])
			pr_csc(1, "\tright shift=%d\n", s[22]);
	} else {
		pr_csc(1, "\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
		       SIGN(s[0]), DECI(s[0]), FRAC(s[0]),
		       SIGN(s[1]), DECI(s[1]), FRAC(s[1]),
		       SIGN(s[2]), DECI(s[2]), FRAC(s[2]));
		pr_csc(1, "\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
		       SIGN(s[3]), DECI(s[3]), FRAC(s[3]),
		       SIGN(s[4]), DECI(s[4]), FRAC(s[4]),
		       SIGN(s[5]), DECI(s[5]), FRAC(s[5]));
		pr_csc(1, "\t%s%1d.%04d\t%s%1d.%04d\t%s%1d.%04d\n",
		       SIGN(s[6]), DECI(s[6]), FRAC(s[6]),
		       SIGN(s[7]), DECI(s[7]), FRAC(s[7]),
		       SIGN(s[8]), DECI(s[8]), FRAC(s[8]));
		if (s[9])
			pr_csc(1, "\tright shift=%d\n", s[9]);
	}
	pr_csc(1, "\n");
}

static int *cur_osd_mtx = RGB709_to_YUV709l_coeff;
static int *cur_post_mtx = bypass_coeff;
static int *cur_vd1_mtx = bypass_coeff;
static int cur_vd1_on = CSC_OFF;
static int cur_post_on = CSC_OFF;

void set_vpp_matrix(int m_select, int *s, int on)
{
	int *m = NULL;
	int size = 0;
	int i, reg_value, addr, val;

	if (debug_csc && print_lut_mtx)
		print_vpp_matrix(m_select, s, on);
	if (m_select == VPP_MATRIX_OSD) {
		m = osd_matrix_coeff;
		size = MATRIX_5x3_COEF_SIZE;
		cur_osd_mtx = s;
	} else if (m_select == VPP_MATRIX_POST)	{
		m = post_matrix_coeff;
		size = MATRIX_5x3_COEF_SIZE;
		cur_post_mtx = s;
		cur_post_on = on;
	} else if (m_select == VPP_MATRIX_VD1) {
		m = vd1_matrix_coeff;
		size = MATRIX_5x3_COEF_SIZE;
		cur_vd1_mtx = s;
		cur_vd1_on = on;
	} else if (m_select == VPP_MATRIX_VD2) {
		m = vd2_matrix_coeff;
		size = MATRIX_5x3_COEF_SIZE;
	} else if (m_select == VPP_MATRIX_XVYCC) {
		m = xvycc_matrix_coeff;
		size = MATRIX_5x3_COEF_SIZE;
	} else if (m_select == VPP_MATRIX_EOTF) {
		m = video_eotf_coeff;
		size = EOTF_COEFF_SIZE;
	} else if (m_select == VPP_MATRIX_OSD_EOTF) {
		m = osd_eotf_coeff;
		size = EOTF_COEFF_SIZE;
	} else {
		return;
	}

	if (s)
		for (i = 0; i < size; i++)
			m[i] = s[i];
	else
		reload_mtx &= ~(1 << m_select);

	reg_value = READ_VPP_REG(VPP_MATRIX_CTRL);

	if (m_select == VPP_MATRIX_OSD) {
		/* osd matrix, VPP_MATRIX_0 */
		if (!is_meson_txlx_cpu() &&
		    !is_meson_gxlx_cpu() &&
		    !is_meson_txhd_cpu()) {
			/* not enable latched */
			hdr_osd_reg.viu_osd1_matrix_pre_offset0_1 =
				((m[0] & 0xfff) << 16) | (m[1] & 0xfff);
			hdr_osd_reg.viu_osd1_matrix_pre_offset2 =
				m[2] & 0xfff;
			hdr_osd_reg.viu_osd1_matrix_coef00_01 =
				((m[3] & 0x1fff) << 16) | (m[4] & 0x1fff);
			hdr_osd_reg.viu_osd1_matrix_coef02_10 =
				((m[5] & 0x1fff) << 16) | (m[6] & 0x1fff);
			hdr_osd_reg.viu_osd1_matrix_coef11_12 =
				((m[7] & 0x1fff) << 16) | (m[8] & 0x1fff);
			hdr_osd_reg.viu_osd1_matrix_coef20_21 =
				((m[9] & 0x1fff) << 16) | (m[10] & 0x1fff);
			if (m[21]) {
				hdr_osd_reg.viu_osd1_matrix_coef22_30 =
					((m[11] & 0x1fff) << 16) |
					(m[12] & 0x1fff);
				hdr_osd_reg.viu_osd1_matrix_coef31_32 =
					((m[13] & 0x1fff) << 16) |
					(m[14] & 0x1fff);
				hdr_osd_reg.viu_osd1_matrix_coef40_41 =
					((m[15] & 0x1fff) << 16) |
					(m[16] & 0x1fff);
				hdr_osd_reg.viu_osd1_matrix_colmod_coef42 =
					m[17] & 0x1fff;
			} else {
				hdr_osd_reg.viu_osd1_matrix_coef22_30 =
					(m[11] & 0x1fff) << 16;
			}
			hdr_osd_reg.viu_osd1_matrix_offset0_1 =
				((m[18] & 0xfff) << 16) | (m[19] & 0xfff);
			hdr_osd_reg.viu_osd1_matrix_offset2 =
				m[20] & 0xfff;

			hdr_osd_reg.viu_osd1_matrix_colmod_coef42 &= 0x3ff8ffff;
			hdr_osd_reg.viu_osd1_matrix_colmod_coef42 |=
				(m[21] << 30) | (m[22] << 16);

			/* 23 reserved for clipping control */
			hdr_osd_reg.viu_osd1_matrix_ctrl &= 0xfffffffc;
			hdr_osd_reg.viu_osd1_matrix_ctrl |= on;
		} else {
			/* move the matrix from osd to vpp in txlx */
			m = osd_matrix_coeff;
			if (is_meson_gxlx_cpu()) {
				if (on) {
					/*VSYNC_WRITE_VPP_REG_BITS(*/
					/*VPP_MATRIX_CTRL,*/
					/*4, 8, 3);*/
					addr = VIU_OSD1_MATRIX_PRE_OFFSET0_1;
					val = ((m[0] & 0xfff) << 16) |
						(m[1] & 0xfff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_PRE_OFFSET2;
					val = m[2] & 0xfff;
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_COEF00_01;
					val = ((m[3] & 0x1fff) << 16)
						| (m[4] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_COEF02_10;
					val = ((m[5] & 0x1fff) << 16)
						| (m[6] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_COEF11_12;
					val = ((m[7] & 0x1fff) << 16)
						| (m[8] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_COEF20_21;
					val = ((m[9] & 0x1fff) << 16)
						| (m[10] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_COLMOD_COEF42;
					val = m[11] & 0x1fff;
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_OFFSET0_1;
					val = ((m[18] & 0xfff) << 16)
						| (m[19] & 0xfff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VIU_OSD1_MATRIX_OFFSET2;
					val = m[20] & 0xfff;
					VSYNC_WRITE_VPP_REG(addr, val);
				}
				/*VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,*/
				/*on, 7, 1);*/
				addr = VIU_OSD1_MATRIX_CTRL;
				VSYNC_WRITE_VPP_REG_BITS(addr, on, 0, 1);
			} else {
				if (on) {
					/*VSYNC_WRITE_VPP_REG_BITS(*/
					/*VPP_MATRIX_CTRL,*/
					/*4, 8, 3);*/
					reg_value = (reg_value &
						    (~(7 << 8))) |
						    (4 << 8);
					addr = VPP_MATRIX_CTRL;
					VSYNC_WRITE_VPP_REG(addr, reg_value);
					addr = VPP_MATRIX_PRE_OFFSET0_1;
					val = ((m[0] & 0xfff) << 16) |
						(m[1] & 0xfff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VPP_MATRIX_PRE_OFFSET2;
					val = m[2] & 0xfff;
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VPP_MATRIX_COEF00_01;
					val = ((m[3] & 0x1fff) << 16)
						| (m[4] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VPP_MATRIX_COEF02_10;
					val = ((m[5] & 0x1fff) << 16)
						| (m[6] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VPP_MATRIX_COEF11_12;
					val = ((m[7] & 0x1fff) << 16)
						| (m[8] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VPP_MATRIX_COEF20_21;
					val = ((m[9] & 0x1fff) << 16)
						| (m[10] & 0x1fff);
					VSYNC_WRITE_VPP_REG(addr, val);
					addr = VPP_MATRIX_COEF22;
					val = m[11] & 0x1fff;
					VSYNC_WRITE_VPP_REG(addr, val);
					if (m[21]) {
						addr = VPP_MATRIX_COEF13_14;
						val = ((m[12] & 0x1fff) << 16)
							| (m[13] & 0x1fff);
						VSYNC_WRITE_VPP_REG(addr, val);
						addr = VPP_MATRIX_COEF15_25;
						val = ((m[14] & 0x1fff) << 16)
							| (m[17] & 0x1fff);
						VSYNC_WRITE_VPP_REG(addr, val);
						addr = VPP_MATRIX_COEF23_24;
						val = ((m[15] & 0x1fff) << 16)
							| (m[16] & 0x1fff);
						VSYNC_WRITE_VPP_REG(addr, val);
					}
					if (is_meson_txhd_cpu()) {
						addr = VPP_MATRIX_OFFSET0_1;
						val = (m[18] >> 2) & 0xfff;
						val = val << 16;
						val |= (m[19] >> 2) & 0xfff;
						VSYNC_WRITE_VPP_REG(addr, val);
						addr = VPP_MATRIX_OFFSET2;
						val = (m[20] >> 2) & 0xfff;
						VSYNC_WRITE_VPP_REG(addr, val);
					} else {
						addr = VPP_MATRIX_OFFSET0_1;
						val = ((m[18] & 0xfff) << 16)
							| (m[19] & 0xfff);
						VSYNC_WRITE_VPP_REG(addr, val);
						addr = VPP_MATRIX_OFFSET2;
						val = m[20] & 0xfff;
						VSYNC_WRITE_VPP_REG(addr, val);
					}

					addr = VPP_MATRIX_CLIP;
					VSYNC_WRITE_VPP_REG_BITS(addr,
								 m[21], 3, 2);
					addr = VPP_MATRIX_CLIP;
					VSYNC_WRITE_VPP_REG_BITS(addr,
								 m[22], 5, 3);
				}
				/*VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,*/
				/*on, 7, 1);*/
				if (on)
					mtx_en_mux |= OSD1_MTX_EN_MASK;
				else
					mtx_en_mux &= ~OSD1_MTX_EN_MASK;
			}
		}
	} else if (m_select == VPP_MATRIX_EOTF) {
		/* eotf matrix, VPP_MATRIX_EOTF */
		/* enable latched */
		for (i = 0; i < 5; i++)
			VSYNC_WRITE_VPP_REG(VIU_EOTF_CTL + i + 1,
					    ((m[i * 2] & 0x1fff) << 16) |
					  (m[i * 2 + 1] & 0x1fff));
		if (is_meson_txlx_cpu() ||
		    is_meson_gxlx_cpu() ||
		    is_meson_txhd_cpu()) {
			VSYNC_WRITE_VPP_REG(VIU_EOTF_CTL + 8, 0);
			VSYNC_WRITE_VPP_REG(VIU_EOTF_CTL + 9, 0);
		}
		WRITE_VPP_REG_BITS(VIU_EOTF_CTL, on, 30, 1);
		WRITE_VPP_REG_BITS(VIU_EOTF_CTL, on, 31, 1);
	} else if (m_select == VPP_MATRIX_OSD_EOTF) {
		/* osd eotf matrix, VPP_MATRIX_OSD_EOTF */
		if (!is_meson_txlx_cpu() &&
		    !is_meson_gxlx_cpu() &&
		    !is_meson_txhd_cpu()) {
			/* enable latched */
			hdr_osd_reg.viu_osd1_eotf_coef00_01 =
				((m[0 * 2] & 0x1fff) << 16)
				| (m[0 * 2 + 1] & 0x1fff);

			hdr_osd_reg.viu_osd1_eotf_coef02_10 =
				((m[1 * 2] & 0x1fff) << 16)
				| (m[1 * 2 + 1] & 0x1fff);

			hdr_osd_reg.viu_osd1_eotf_coef11_12 =
				((m[2 * 2] & 0x1fff) << 16)
				| (m[2 * 2 + 1] & 0x1fff);

			hdr_osd_reg.viu_osd1_eotf_coef20_21 =
				((m[3 * 2] & 0x1fff) << 16)
				| (m[3 * 2 + 1] & 0x1fff);
			hdr_osd_reg.viu_osd1_eotf_coef22_rs =
				((m[4 * 2] & 0x1fff) << 16)
				| (m[4 * 2 + 1] & 0x1fff);

			hdr_osd_reg.viu_osd1_eotf_ctl &= 0x3fffffff;
			hdr_osd_reg.viu_osd1_eotf_ctl |=
				(on << 30) | (on << 31);
		} else {
			/* latch enable */
			WRITE_VPP_REG_BITS(VIU_OSD1_EOTF_CTL, 1, 26, 1);
			if (on) {
				VSYNC_WRITE_VPP_REG(VIU_OSD1_EOTF_COEF00_01,
						    ((m[0 * 2] & 0x1fff) << 16) |
						  (m[0 * 2 + 1] & 0x1fff));
				VSYNC_WRITE_VPP_REG(VIU_OSD1_EOTF_COEF02_10,
						    ((m[1 * 2] & 0x1fff) << 16) |
						  (m[1 * 2 + 1] & 0x1fff));
				VSYNC_WRITE_VPP_REG(VIU_OSD1_EOTF_COEF11_12,
						    ((m[2 * 2] & 0x1fff) << 16) |
						  (m[2 * 2 + 1] & 0x1fff));
				VSYNC_WRITE_VPP_REG(VIU_OSD1_EOTF_COEF20_21,
						    ((m[3 * 2] & 0x1fff) << 16) |
						  (m[3 * 2 + 1] & 0x1fff));
				VSYNC_WRITE_VPP_REG(VIU_OSD1_EOTF_COEF22_RS,
						    ((m[4 * 2] & 0x1fff) << 16) |
						  (m[4 * 2 + 1] & 0x1fff));
			}
			WRITE_VPP_REG_BITS(VIU_OSD1_EOTF_CTL,
					   (on | (on << 1)), 30, 2);
		}
	} else {
		/* vd1 matrix, VPP_MATRIX_1 */
		/* post matrix, VPP_MATRIX_2 */
		/* xvycc matrix, VPP_MATRIX_3 */
		/* vd2 matrix, VPP_MATRIX_6 */
		if (m_select == VPP_MATRIX_POST) {
			/* post matrix */
			m = post_matrix_coeff;
			if (rdma_flag & (1 << m_select)) {
				/* set bit for disable latched */
				WRITE_VPP_REG_BITS(VPP_XVYCC_MISC, 0, 14, 1);
				if (on)
					mtx_en_mux |= POST_MTX_EN_MASK;
				else
					mtx_en_mux &= ~POST_MTX_EN_MASK;
			} else {
				WRITE_VPP_REG_BITS(VPP_XVYCC_MISC, 1, 14, 1);
				WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL, on, 0, 1);
			}

			if (on) {
				if (rdma_flag & (1 << m_select)) {
					/*VSYNC_WRITE_VPP_REG_BITS(*/
					/*VPP_MATRIX_CTRL, 0, 8, 3);*/
					val = (reg_value & (~(7 << 8)))
						| (0 << 8);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL,
							    val);
				} else {
					WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,
							   0, 8, 3);
				}
			}
		} else if (m_select == VPP_MATRIX_VD1) {
			/* vd1 matrix, latched */
			m = vd1_matrix_coeff;
			if (rdma_flag & (1 << m_select)) {
				/* set bit for disable latched */
				WRITE_VPP_REG_BITS(VPP_XVYCC_MISC, 0, 9, 1);
				/*WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,*/
				/*on, 5, 1);*/
				if (on)
					mtx_en_mux |= VD1_MTX_EN_MASK;
				else
					mtx_en_mux &= ~VD1_MTX_EN_MASK;
			} else {
				/* set bit for enable latched */
				WRITE_VPP_REG_BITS(VPP_XVYCC_MISC, 1, 9, 1);
				WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL, on, 5, 1);
			}
			if (on) {
				if (rdma_flag & (1 << m_select)) {
					/*VSYNC_WRITE_VPP_REG_BITS(*/
					/*VPP_MATRIX_CTRL, 1, 8, 3);*/
					val = (reg_value & (~(7 << 8)))
						| (1 << 8);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL,
							    val);
				} else {
					WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,
							   1, 8, 3);
				}
			}
		} else if (m_select == VPP_MATRIX_VD2) {
			/* vd2 matrix, not latched */
			m = vd2_matrix_coeff;
			if (rdma_flag & (1 << m_select)) {
				if (on)
					mtx_en_mux |= VD2_MTX_EN_MASK;
				else
					mtx_en_mux &= ~VD2_MTX_EN_MASK;
			} else {
				WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL, on, 4, 1);
			}
			if (on) {
				if (rdma_flag & (1 << m_select)) {
					/*VSYNC_WRITE_VPP_REG_BITS(*/
					/*VPP_MATRIX_CTRL, 2, 8, 3);*/
					val = (reg_value & (~(7 << 8)))
						| (2 << 8);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL,
							    val);
				} else {
					WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,
							   2, 8, 3);
				}
			}
		} else if (m_select == VPP_MATRIX_XVYCC) {
			/* xvycc matrix, not latched */
			m = xvycc_matrix_coeff;

			if (on) {
				if (rdma_flag & (1 << m_select)) {
					mtx_en_mux |= XVY_MTX_EN_MASK;
					val = (reg_value & (~(7 << 8)))
							| (3 << 8);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL,
							    val);
				} else {
					WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,
							   on, 6, 1);
					WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,
							   3, 8, 3);
				}
			} else {
				if (rdma_flag & (1 << m_select)) {
					mtx_en_mux &= ~XVY_MTX_EN_MASK;
				} else {
					WRITE_VPP_REG_BITS(VPP_MATRIX_CTRL,
							   on, 6, 1);
				}
			}
		}
		if (on) {
			if (rdma_flag & (1 << m_select)) {
				val = ((m[0] & 0xfff) << 16)
					| (m[1] & 0xfff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET0_1,
						    val);
				val = m[2] & 0xfff;
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET2,
						    val);
				val = ((m[3] & 0x1fff) << 16)
					| (m[4] & 0x1fff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01,
						    val);
				val = ((m[5] & 0x1fff) << 16)
					| (m[6] & 0x1fff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10,
						    val);
				val = ((m[7] & 0x1fff) << 16)
					| (m[8] & 0x1fff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12,
						    val);
				val = ((m[9] & 0x1fff) << 16)
					| (m[10] & 0x1fff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21,
						    val);
				val = m[11] & 0x1fff;
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22,
						    val);
				if (m[21]) {
					val = ((m[12] & 0x1fff) << 16)
						| (m[13] & 0x1fff);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF13_14,
							    val);
					val = ((m[14] & 0x1fff) << 16)
						| (m[17] & 0x1fff);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF15_25,
							    val);
					val = ((m[15] & 0x1fff) << 16)
						| (m[16] & 0x1fff);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF23_24,
							    val);
				}
				if (is_meson_txhd_cpu() &&
				    m_select == VPP_MATRIX_XVYCC) {
					val = (((m[18] >> 2) & 0xfff) << 16)
						| ((m[19] >> 2) & 0xfff);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1,
							    val);
					val = (m[20] >> 2) & 0xfff;
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2,
							    val);
				} else {
					val = ((m[18] & 0xfff) << 16)
						| (m[19] & 0xfff);
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1,
							    val);
					val = m[20] & 0xfff;
					VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2,
							    val);
				}
				VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP,
							 m[21], 3, 2);
				VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP,
							 m[22], 5, 3);
			} else {
				val = ((m[0] & 0xfff) << 16)
					| (m[1] & 0xfff);
				WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET0_1,
					      val);
				val = m[2] & 0xfff;
				WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET2,
					      val);
				val = ((m[3] & 0x1fff) << 16)
					| (m[4] & 0x1fff);
				WRITE_VPP_REG(VPP_MATRIX_COEF00_01,
					      val);
				val = ((m[5]  & 0x1fff) << 16)
					| (m[6] & 0x1fff);
				WRITE_VPP_REG(VPP_MATRIX_COEF02_10,
					      val);
				val = ((m[7] & 0x1fff) << 16)
					| (m[8] & 0x1fff);
				WRITE_VPP_REG(VPP_MATRIX_COEF11_12,
					      val);
				val = ((m[9] & 0x1fff) << 16)
					| (m[10] & 0x1fff);
				WRITE_VPP_REG(VPP_MATRIX_COEF20_21,
					      val);
				val = m[11] & 0x1fff;
				WRITE_VPP_REG(VPP_MATRIX_COEF22,
					      val);
				if (m[21]) {
					val = ((m[12] & 0x1fff) << 16)
						| (m[13] & 0x1fff);
					WRITE_VPP_REG(VPP_MATRIX_COEF13_14,
						      val);
					val = ((m[14] & 0x1fff) << 16)
						| (m[17] & 0x1fff);
					WRITE_VPP_REG(VPP_MATRIX_COEF15_25,
						      val);
					val = ((m[15] & 0x1fff) << 16)
						| (m[16] & 0x1fff);
					WRITE_VPP_REG(VPP_MATRIX_COEF23_24,
						      val);
				}
				if (is_meson_txhd_cpu()	&&
				    m_select == VPP_MATRIX_XVYCC) {
					val = (((m[18] >> 2) & 0xfff) << 16)
						| ((m[19] >> 2) & 0xfff);
					WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1,
						      val);
					val = (m[20] >> 2) & 0xfff;
					WRITE_VPP_REG(VPP_MATRIX_OFFSET2,
						      val);
				} else {
					val = ((m[18] & 0xfff) << 16)
						| (m[19] & 0xfff);
					WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1,
						      val);
					val = m[20] & 0xfff;
					WRITE_VPP_REG(VPP_MATRIX_OFFSET2,
						      val);
				}
				WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP,
						   m[21], 3, 2);
				WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP,
						   m[22], 5, 3);
			}
		}
	}
}
#endif

void enable_osd_path(int on, int shadow_mode)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	static int *osd1_mtx_backup;
	static u32 osd1_eotf_ctl_backup;
	static u32 osd1_oetf_ctl_backup;

	if (!on) {
		osd1_mtx_backup = cur_osd_mtx;
		osd1_eotf_ctl_backup = hdr_osd_reg.viu_osd1_eotf_ctl;
		osd1_oetf_ctl_backup = hdr_osd_reg.viu_osd1_oetf_ctl;

		set_vpp_matrix(VPP_MATRIX_OSD, bypass_coeff, CSC_ON);
		hdr_osd_reg.viu_osd1_eotf_ctl &= 0x07ffffff;
		hdr_osd_reg.viu_osd1_oetf_ctl &= 0x1fffffff;
		hdr_osd_reg.shadow_mode = shadow_mode;
	} else {
		set_vpp_matrix(VPP_MATRIX_OSD, osd1_mtx_backup, CSC_ON);
		hdr_osd_reg.viu_osd1_eotf_ctl = osd1_eotf_ctl_backup;
		hdr_osd_reg.viu_osd1_oetf_ctl = osd1_oetf_ctl_backup;
		hdr_osd_reg.shadow_mode = shadow_mode;
	}
#endif
}
EXPORT_SYMBOL(enable_osd_path);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/* coeff: pointer to target coeff array */
/* bits: how many bits for target coeff, could be 10 ~ 12, default 10 */
static s32 *post_mtx_backup;
static s32 post_on_backup;
static bool restore_post_table;
static s32 *vd1_mtx_backup;
static s32 vd1_on_backup;
#endif

int enable_rgb_to_yuv_matrix_for_dvll(s32 on, u32 *coeff_orig, u32 bits)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	s32 i;
	u32 coeff01, coeff23, coeff45, coeff67, coeff89;
	u32 scale, shift, offset[3];
	s32 *coeff = dvll_RGB_to_YUV709l_coeff;

	if (bits < 10 || bits > 12)
		return -1;
	if (on && !coeff_orig)
		return -2;
	if (on) {
		/* only store the start one */
		if (cur_post_mtx !=
		    dvll_RGB_to_YUV709l_coeff) {
			post_mtx_backup = cur_post_mtx;
			post_on_backup = cur_post_on;
			vd1_mtx_backup = cur_vd1_mtx;
			vd1_on_backup = cur_vd1_on;
		}
		coeff01 = coeff_orig[0];
		coeff23 = coeff_orig[1];
		coeff45 = coeff_orig[2];
		coeff67 = coeff_orig[3];
		coeff89 = coeff_orig[4] & 0xffff;
		scale = (coeff_orig[4] >> 16) & 0x0f;
		offset[0] = coeff_orig[5];
		offset[1] = 0; /* coeff_orig[6]; */
		offset[2] = 0; /* coeff_orig[7]; */

		coeff[0] = 0;
		coeff[1] = 0;
		coeff[2] = 0; /* pre offset */

		coeff[5] = (int32_t)((coeff01 & 0xffff) << 16) >> 16;
		coeff[3] = (int32_t)coeff01 >> 16;
		coeff[4] = (int32_t)((coeff23 & 0xffff) << 16) >> 16;
		coeff[8] = (int32_t)coeff23 >> 16;
		coeff[6] = (int32_t)((coeff45 & 0xffff) << 16) >> 16;
		coeff[7] = (int32_t)coeff45 >> 16;
		coeff[11] = (int32_t)((coeff67 & 0xffff) << 16) >> 16;
		coeff[9] = (int32_t)coeff67 >> 16;
		coeff[10] = (int32_t)((coeff89 & 0xffff) << 16) >> 16;

		if (scale > 12) {
			shift = scale - 12;
			for (i = 3; i < 12; i++)
				coeff[i] =
					(coeff[i] + (1 << (shift - 1)))
					>> shift;
		} else if (scale < 12) {
			shift = 12 - scale;
			for (i = 3; i < 12; i++)
				coeff[i] <<= shift;
		}

		/* post offset */
		coeff[18] = offset[0];
		coeff[19] = offset[1];
		coeff[20] = offset[2];

		coeff[5] =
			((coeff[3] + coeff[4] + coeff[5]) & 0xfffe)
			- coeff[3] - coeff[4];
		coeff[8] = 0 - coeff[6] - coeff[7];
		coeff[11] = 0 - coeff[9] - coeff[10];
		coeff[18] -= (0x1000 - coeff[3] - coeff[4] - coeff[5]) >> 1;

		coeff[22] = 2;
		vpp_set_mtx_en_read();
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL, 0);
		set_vpp_matrix(VPP_MATRIX_OSD,
			       cur_osd_mtx, CSC_OFF);
		set_vpp_matrix(VPP_MATRIX_VD1,
			       cur_vd1_mtx, CSC_OFF);
		set_vpp_matrix(VPP_MATRIX_POST,
			       coeff, CSC_ON);
		vpp_set_mtx_en_write();
		restore_post_table = true;
	} else if (restore_post_table) {
		vpp_set_mtx_en_read();
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL, 0);
		set_vpp_matrix(VPP_MATRIX_OSD,
			       cur_osd_mtx, CSC_OFF);
		set_vpp_matrix(VPP_MATRIX_VD1,
			       vd1_mtx_backup, cur_vd1_on);
		set_vpp_matrix(VPP_MATRIX_POST,
			       post_mtx_backup, post_on_backup);
		vpp_set_mtx_en_write();
		restore_post_table = false;
	}
#endif
	return 0;
}
EXPORT_SYMBOL(enable_rgb_to_yuv_matrix_for_dvll);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
const char lut_name[NUM_LUT][16] = {
	"OSD_EOTF",
	"OSD_OETF",
	"EOTF",
	"OETF",
	"INV_EOTF"
};

/* VIDEO_OETF_LUT_SIZE 289 >*/
/*	OSD_OETF_LUT_SIZE 41 >*/
/*	OSD_OETF_LUT_SIZE 33 */
static void print_vpp_lut(enum vpp_lut_sel_e lut_sel, int on)
{
	unsigned short *r_map;
	unsigned short *g_map;
	unsigned short *b_map;
	unsigned int addr_port;
	unsigned int data_port;
	unsigned int ctrl_port;
	unsigned int data;
	int i;

	r_map = kmalloc(sizeof(unsigned short) * VIDEO_OETF_LUT_SIZE * 3,
			GFP_ATOMIC);
	if (!r_map)
		return;
	g_map = &r_map[VIDEO_OETF_LUT_SIZE];
	b_map = &r_map[VIDEO_OETF_LUT_SIZE * 2];

	if (lut_sel == VPP_LUT_OSD_EOTF) {
		addr_port = VIU_OSD1_EOTF_LUT_ADDR_PORT;
		data_port = VIU_OSD1_EOTF_LUT_DATA_PORT;
		ctrl_port = VIU_OSD1_EOTF_CTL;
	} else if (lut_sel == VPP_LUT_EOTF) {
		addr_port = VIU_EOTF_LUT_ADDR_PORT;
		data_port = VIU_EOTF_LUT_DATA_PORT;
		ctrl_port = VIU_EOTF_CTL;
	} else if (lut_sel == VPP_LUT_OSD_OETF) {
		addr_port = VIU_OSD1_OETF_LUT_ADDR_PORT;
		data_port = VIU_OSD1_OETF_LUT_DATA_PORT;
		ctrl_port = VIU_OSD1_OETF_CTL;
	} else if (lut_sel == VPP_LUT_OETF) {
		addr_port = XVYCC_LUT_R_ADDR_PORT;
		data_port = XVYCC_LUT_R_DATA_PORT;
		ctrl_port = XVYCC_LUT_CTL;
	} else if (lut_sel == VPP_LUT_INV_EOTF) {
		addr_port = XVYCC_INV_LUT_Y_ADDR_PORT;
		data_port = XVYCC_INV_LUT_Y_DATA_PORT;
		ctrl_port = XVYCC_INV_LUT_CTL;
	} else {
		kfree(r_map);
		return;
	}
	if (lut_sel == VPP_LUT_OSD_OETF) {
		for (i = 0; i < 20; i++) {
			WRITE_VPP_REG(addr_port, i);
			data = READ_VPP_REG(data_port);
			r_map[i * 2] = data & 0xffff;
			r_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		WRITE_VPP_REG(addr_port, 20);
		data = READ_VPP_REG(data_port);
		r_map[OSD_OETF_LUT_SIZE - 1] = data & 0xffff;
		g_map[0] = (data >> 16) & 0xffff;
		for (i = 0; i < 20; i++) {
			WRITE_VPP_REG(addr_port, 21 + i);
			data = READ_VPP_REG(data_port);
			g_map[i * 2 + 1] = data & 0xffff;
			g_map[i * 2 + 2] = (data >> 16) & 0xffff;
		}
		for (i = 0; i < 20; i++) {
			WRITE_VPP_REG(addr_port, 41 + i);
			data = READ_VPP_REG(data_port);
			b_map[i * 2] = data & 0xffff;
			b_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		WRITE_VPP_REG(addr_port, 61);
		data = READ_VPP_REG(data_port);
		b_map[OSD_OETF_LUT_SIZE - 1] = data & 0xffff;
		pr_csc(1, "%s lut %s:\n", lut_name[lut_sel], on ? "on" : "off");
		for (i = 0; i < OSD_OETF_LUT_SIZE; i++) {
			pr_csc(1, "\t[%d] = 0x%04x 0x%04x 0x%04x\n",
			       i, r_map[i], g_map[i], b_map[i]);
		}
		pr_csc(1, "\n");
	} else if (lut_sel == VPP_LUT_OSD_EOTF) {
		WRITE_VPP_REG(addr_port, 0);
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			r_map[i * 2] = data & 0xffff;
			r_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		data = READ_VPP_REG(data_port);
		r_map[EOTF_LUT_SIZE - 1] = data & 0xffff;
		g_map[0] = (data >> 16) & 0xffff;
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			g_map[i * 2 + 1] = data & 0xffff;
			g_map[i * 2 + 2] = (data >> 16) & 0xffff;
		}
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			b_map[i * 2] = data & 0xffff;
			b_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		data = READ_VPP_REG(data_port);
		b_map[EOTF_LUT_SIZE - 1] = data & 0xffff;
		pr_csc(1, "%s lut %s:\n", lut_name[lut_sel], on ? "on" : "off");
		for (i = 0; i < EOTF_LUT_SIZE; i++) {
			pr_csc(1, "\t[%d] = 0x%04x 0x%04x 0x%04x\n",
			       i, r_map[i], g_map[i], b_map[i]);
		}
		pr_csc(1, "\n");
	} else if (lut_sel == VPP_LUT_EOTF) {
		WRITE_VPP_REG(addr_port, 0);
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			r_map[i * 2] = data & 0xffff;
			r_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		data = READ_VPP_REG(data_port);
		r_map[EOTF_LUT_SIZE - 1] = data & 0xffff;
		g_map[0] = (data >> 16) & 0xffff;
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			g_map[i * 2 + 1] = data & 0xffff;
			g_map[i * 2 + 2] = (data >> 16) & 0xffff;
		}
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			b_map[i * 2] = data & 0xffff;
			b_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		data = READ_VPP_REG(data_port);
		b_map[EOTF_LUT_SIZE - 1] = data & 0xffff;
		pr_csc(1, "%s lut %s:\n", lut_name[lut_sel], on ? "on" : "off");
		for (i = 0; i < EOTF_LUT_SIZE; i++) {
			pr_csc(1, "\t[%d] = 0x%04x 0x%04x 0x%04x\n",
			       i, r_map[i], g_map[i], b_map[i]);
		}
		pr_csc(1, "\n");
	} else if (lut_sel == VPP_LUT_OETF) {
		WRITE_VPP_REG(ctrl_port, 0x0);
		WRITE_VPP_REG(addr_port, 0);
		for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++)
			r_map[i] = READ_VPP_REG(data_port) & 0x3ff;
		WRITE_VPP_REG(addr_port + 2, 0);
		for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++)
			g_map[i] = READ_VPP_REG(data_port + 2) & 0x3ff;
		WRITE_VPP_REG(addr_port + 4, 0);
		for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++)
			b_map[i] = READ_VPP_REG(data_port + 4) & 0x3ff;
		pr_csc(1, "%s lut %s:\n", lut_name[lut_sel], on ? "on" : "off");
		for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++) {
			pr_csc(1, "\t[%d] = 0x%04x 0x%04x 0x%04x\n",
			       i, r_map[i], g_map[i], b_map[i]);
		}
		pr_csc(1, "\n");
		if (on)
			WRITE_VPP_REG(ctrl_port, 0x7f);
	} else if (lut_sel == VPP_LUT_INV_EOTF) {
		WRITE_VPP_REG_BITS(ctrl_port, 0, 12, 3);
		pr_csc(1, "%s lut %s:\n", lut_name[lut_sel], on ? "on" : "off");
		for (i = 0;
			i < EOTF_INV_LUT_NEG2048_SIZE +
			EOTF_INV_LUT_SIZE + EOTF_INV_LUT_1024_SIZE;
			i++) {
			WRITE_VPP_REG(addr_port, i);
			data = READ_VPP_REG(data_port) & 0xfff;
			if (data & 0x800)
				pr_csc(1, "\t[%d] = %d\n",
				       i, -(~(data | 0xfffff000) + 1));
			else
				pr_csc(1, "\t[%d] = %d\n", i, data);
		}
		pr_csc(1, "\n");
		if (on)
			WRITE_VPP_REG_BITS(ctrl_port, 1 << 2, 12, 3);
	}
	kfree(r_map);
}

void set_vpp_lut(enum vpp_lut_sel_e lut_sel,
		 unsigned int *r,
		 unsigned int *g,
		 unsigned int *b,
		 int on)
{
	unsigned int *r_map = NULL;
	unsigned int *g_map = NULL;
	unsigned int *b_map = NULL;
	unsigned int addr_port;
	unsigned int data_port;
	unsigned int ctrl_port;
	int i, val;

	if (reload_lut & (1 << lut_sel))
		reload_lut &= ~(1 << lut_sel);
	if (lut_sel == VPP_LUT_OSD_EOTF) {
		r_map = osd_eotf_r_mapping;
		g_map = osd_eotf_g_mapping;
		b_map = osd_eotf_b_mapping;
		addr_port = VIU_OSD1_EOTF_LUT_ADDR_PORT;
		data_port = VIU_OSD1_EOTF_LUT_DATA_PORT;
		ctrl_port = VIU_OSD1_EOTF_CTL;
	} else if (lut_sel == VPP_LUT_EOTF) {
		r_map = video_eotf_r_mapping;
		g_map = video_eotf_g_mapping;
		b_map = video_eotf_b_mapping;
		addr_port = VIU_EOTF_LUT_ADDR_PORT;
		data_port = VIU_EOTF_LUT_DATA_PORT;
		ctrl_port = VIU_EOTF_CTL;
	} else if (lut_sel == VPP_LUT_OSD_OETF) {
		r_map = osd_oetf_r_mapping;
		g_map = osd_oetf_g_mapping;
		b_map = osd_oetf_b_mapping;
		addr_port = VIU_OSD1_OETF_LUT_ADDR_PORT;
		data_port = VIU_OSD1_OETF_LUT_DATA_PORT;
		ctrl_port = VIU_OSD1_OETF_CTL;
	} else if (lut_sel == VPP_LUT_OETF) {
		r_map = video_oetf_r_mapping;
		g_map = video_oetf_g_mapping;
		b_map = video_oetf_b_mapping;
		addr_port = XVYCC_LUT_R_ADDR_PORT;
		data_port = XVYCC_LUT_R_DATA_PORT;
		ctrl_port = XVYCC_LUT_CTL;
	} else if (lut_sel == VPP_LUT_INV_EOTF) {
		addr_port = XVYCC_INV_LUT_Y_ADDR_PORT;
		data_port = XVYCC_INV_LUT_Y_DATA_PORT;
		ctrl_port = XVYCC_INV_LUT_CTL;
	} else {
		return;
	}

	if (lut_sel == VPP_LUT_OSD_OETF) {
		/* enable latched */
		if (r && r_map)
			for (i = 0; i < OSD_OETF_LUT_SIZE; i++)
				r_map[i] = r[i];
		if (g && g_map)
			for (i = 0; i < OSD_OETF_LUT_SIZE; i++)
				g_map[i] = g[i];
		if (b && b_map)
			for (i = 0; i < OSD_OETF_LUT_SIZE; i++)
				b_map[i] = b[i];

		if (!is_meson_txlx_cpu()) {
			for (i = 0; i < OSD_OETF_LUT_SIZE; i++) {
				if (r_map && g_map && b_map) {
					hdr_osd_reg.lut_val.or_map[i] = r_map[i];
					hdr_osd_reg.lut_val.og_map[i] = g_map[i];
					hdr_osd_reg.lut_val.ob_map[i] = b_map[i];
				}
			}
			hdr_osd_reg.viu_osd1_oetf_ctl &= 0x1fffffff;
			hdr_osd_reg.viu_osd1_oetf_ctl |= 7 << 22;
			if (on)
				hdr_osd_reg.viu_osd1_oetf_ctl |= 7 << 29;
		} else {
			/* latch enable */
			WRITE_VPP_REG_BITS(VIU_OSD1_OETF_CTL, 1, 28, 1);
			if (on && r_map && g_map && b_map) {
				/* change to 12bit from txlx */
				if (is_meson_txlx_cpu())
					for (i = 0;
					     i < OSD_OETF_LUT_SIZE;
					     i++) {
						r_map[i] = 4 * r_map[i];
						g_map[i] = 4 * g_map[i];
						b_map[i] = 4 * b_map[i];
					}
				for (i = 0; i < 20; i++) {
					VSYNC_WRITE_VPP_REG(addr_port, i);
					val = r_map[i * 2] |
					      (r_map[i * 2 + 1] << 16);
					VSYNC_WRITE_VPP_REG(data_port,
							    val);
				}
				VSYNC_WRITE_VPP_REG(addr_port, 20);
				val = r_map[41 - 1]
					| (g_map[0] << 16);
				VSYNC_WRITE_VPP_REG(data_port,
						    val);
				for (i = 0; i < 20; i++) {
					VSYNC_WRITE_VPP_REG(addr_port, 21 + i);
					val = g_map[i * 2 + 1]
						| (g_map[i * 2 + 2] << 16);
					VSYNC_WRITE_VPP_REG(data_port,
							    val);
				}
				for (i = 0; i < 20; i++) {
					VSYNC_WRITE_VPP_REG(addr_port, 41 + i);
					val = b_map[i * 2]
						| (b_map[i * 2 + 1] << 16);
					VSYNC_WRITE_VPP_REG(data_port,
							    val);
				}
				VSYNC_WRITE_VPP_REG(addr_port, 61);
				val = b_map[41 - 1];
				VSYNC_WRITE_VPP_REG(data_port,
						    val);
			}

			WRITE_VPP_REG_BITS(VIU_OSD1_OETF_CTL, 7, 22, 3);
			WRITE_VPP_REG_BITS(VIU_OSD1_OETF_CTL,
					   (on | (on << 1) | (on << 2)),
					   29, 3);
		}
	} else if (lut_sel == VPP_LUT_OSD_EOTF) {
		/* enable latched */
		if (r && r_map)
			for (i = 0; i < EOTF_LUT_SIZE; i++)
				r_map[i] = r[i];
		if (g && g_map)
			for (i = 0; i < EOTF_LUT_SIZE; i++)
				g_map[i] = g[i];
		if (b && b_map)
			for (i = 0; i < EOTF_LUT_SIZE; i++)
				b_map[i] = b[i];

		if (!is_meson_txlx_cpu() &&
		    !is_meson_gxlx_cpu() &&
		    !is_meson_txhd_cpu()) {
			for (i = 0; i < EOTF_LUT_SIZE; i++) {
				hdr_osd_reg.lut_val.r_map[i] = r_map[i];
				hdr_osd_reg.lut_val.g_map[i] = g_map[i];
				hdr_osd_reg.lut_val.b_map[i] = b_map[i];
			}
			hdr_osd_reg.viu_osd1_eotf_ctl &= 0xc7ffffff;
			if (on)
				hdr_osd_reg.viu_osd1_eotf_ctl |= 7 << 27;
			hdr_osd_reg.viu_osd1_eotf_ctl |= 1 << 31;
		} else {
			/* latch enable */
			WRITE_VPP_REG_BITS(VIU_OSD1_EOTF_CTL, 1, 26, 1);
			if (on) {
				VSYNC_WRITE_VPP_REG(addr_port, 0);
				for (i = 0; i < 16; i++) {
					val = r_map[i * 2] |
						(r_map[i * 2 + 1] << 16);
					VSYNC_WRITE_VPP_REG(data_port,
							    val);
				}
				val = r_map[EOTF_LUT_SIZE - 1]
					| (g_map[0] << 16);
				VSYNC_WRITE_VPP_REG(data_port,
						    val);
				for (i = 0; i < 16; i++) {
					val = g_map[i * 2 + 1]
					| (b_map[i * 2 + 2] << 16);
					VSYNC_WRITE_VPP_REG(data_port,
							    val);
				}
				for (i = 0; i < 16; i++) {
					val = b_map[i * 2]
					| (b_map[i * 2 + 1] << 16);
					VSYNC_WRITE_VPP_REG(data_port,
							    val);
				}
				val = b_map[EOTF_LUT_SIZE - 1];
				VSYNC_WRITE_VPP_REG(data_port, val);
			}

			WRITE_VPP_REG_BITS(VIU_OSD1_EOTF_CTL,
					   1, 31, 1);
			WRITE_VPP_REG_BITS(VIU_OSD1_EOTF_CTL,
					   (on | (on << 1) | (on << 2)),
					   27, 3);
		}
	} else if (lut_sel == VPP_LUT_EOTF) {
		/* enable latched */
		if (r && r_map)
			for (i = 0; i < EOTF_LUT_SIZE; i++)
				r_map[i] = r[i];
		if (g && g_map)
			for (i = 0; i < EOTF_LUT_SIZE; i++)
				g_map[i] = g[i];
		if (b && b_map)
			for (i = 0; i < EOTF_LUT_SIZE; i++)
				b_map[i] = b[i];
		/*txlx add eotf latch ctl bit 26*/
		if (is_meson_txlx_cpu() ||
		    is_meson_gxlx_cpu() ||
		    is_meson_txhd_cpu())
			WRITE_VPP_REG_BITS(ctrl_port, 1, 26, 1);

		if (on) {
			for (i = 0; i < 16; i++) {
				VSYNC_WRITE_VPP_REG(addr_port, i);
				val = r_map[i * 2]
					| (r_map[i * 2 + 1] << 16);
				VSYNC_WRITE_VPP_REG(data_port,
						    val);
			}
			VSYNC_WRITE_VPP_REG(addr_port, 16);
			val = r_map[EOTF_LUT_SIZE - 1]
				| (g_map[0] << 16);
			VSYNC_WRITE_VPP_REG(data_port,
					    val);
			for (i = 0; i < 16; i++) {
				VSYNC_WRITE_VPP_REG(addr_port, i + 17);
				val = g_map[i * 2 + 1]
					| (g_map[i * 2 + 2] << 16);
				VSYNC_WRITE_VPP_REG(data_port,
						    val);
			}
			for (i = 0; i < 16; i++) {
				VSYNC_WRITE_VPP_REG(addr_port, i + 33);
				val = b_map[i * 2]
					| (b_map[i * 2 + 1] << 16);
				VSYNC_WRITE_VPP_REG(data_port,
						    val);
			}
			VSYNC_WRITE_VPP_REG(addr_port, 49);
			VSYNC_WRITE_VPP_REG(data_port, b_map[EOTF_LUT_SIZE - 1]);
			WRITE_VPP_REG_BITS(ctrl_port, 7, 27, 3);
		} else {
			WRITE_VPP_REG_BITS(ctrl_port, 0, 27, 3);
		}
		WRITE_VPP_REG_BITS(ctrl_port, 1, 31, 1);
	} else if (lut_sel == VPP_LUT_OETF) {
		/* set bit to disable latched */
		WRITE_VPP_REG_BITS(VPP_XVYCC_MISC, 0, 18, 3);
		if (r && r_map)
			memcpy(r_map, r, VIDEO_OETF_LUT_SIZE * sizeof(unsigned int));
		if (g && g_map)
			memcpy(g_map, g, VIDEO_OETF_LUT_SIZE * sizeof(unsigned int));
		if (b && b_map)
			memcpy(b_map, b, VIDEO_OETF_LUT_SIZE * sizeof(unsigned int));

		if (on) {
			VSYNC_WRITE_VPP_REG(ctrl_port, 0x0f);
			for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++) {
				VSYNC_WRITE_VPP_REG(addr_port, i);
				VSYNC_WRITE_VPP_REG(data_port, r_map[i]);
			}
			for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++) {
				VSYNC_WRITE_VPP_REG(addr_port + 2, i);
				VSYNC_WRITE_VPP_REG(data_port + 2, g_map[i]);
			}
			for (i = 0; i < VIDEO_OETF_LUT_SIZE; i++) {
				VSYNC_WRITE_VPP_REG(addr_port + 4, i);
				VSYNC_WRITE_VPP_REG(data_port + 4, b_map[i]);
			}
			VSYNC_WRITE_VPP_REG(ctrl_port, 0x7f);
			knee_lut_on = 1;
		} else {
			VSYNC_WRITE_VPP_REG(ctrl_port, 0x0f);
			knee_lut_on = 0;
		}
		cur_knee_factor = knee_factor;
	} else if (lut_sel == VPP_LUT_INV_EOTF) {
		/* set bit to enable latched */
		WRITE_VPP_REG_BITS(VPP_XVYCC_MISC, 0x7, 4, 3);
		if (on) {
			if (r[0] & INVLUT_HLG) {
				for (i = 0; i < EOTF_INV_LUT_SIZE; i++)
					invlut_y[i] = invlut_hlg_y[i];
				r[0] = 0;
			}
			VSYNC_WRITE_VPP_REG(addr_port, 0);
			for (i = 0; i < EOTF_INV_LUT_NEG2048_SIZE; i++) {
				VSYNC_WRITE_VPP_REG(addr_port, i);
				VSYNC_WRITE_VPP_REG(data_port, invlut_y_neg[i]);
			}
			for (i = 0; i < EOTF_INV_LUT_SIZE; i++) {
				VSYNC_WRITE_VPP_REG(addr_port,
						    EOTF_INV_LUT_NEG2048_SIZE + i);
				VSYNC_WRITE_VPP_REG(data_port, invlut_y[i]);
			}
			for (i = 0; i < EOTF_INV_LUT_1024_SIZE; i++) {
				VSYNC_WRITE_VPP_REG(addr_port,
						    EOTF_INV_LUT_NEG2048_SIZE +
						    EOTF_INV_LUT_SIZE + i);
				VSYNC_WRITE_VPP_REG(data_port, invlut_y_1024[i]);
			}
			WRITE_VPP_REG_BITS(ctrl_port, 1 << 2, 12, 3);
		} else {
			WRITE_VPP_REG_BITS(ctrl_port, 0, 12, 3);
		}
	}
	if (debug_csc && print_lut_mtx)
		print_vpp_lut(lut_sel, on);
}

/***************************** end of gxl hdr **************************/

/* extern unsigned int cm_size; */
/* extern unsigned int ve_size; */
/* extern unsigned int cm2_patch_flag; */
/* extern struct ve_dnlp_s am_ve_dnlp; */
/* extern struct ve_dnlp_table_s am_ve_new_dnlp; */
/* extern int cm_en; //0:disable;1:enable */
/* extern struct tcon_gamma_table_s video_gamma_table_r; */
/* extern struct tcon_gamma_table_s video_gamma_table_g; */
/* extern struct tcon_gamma_table_s video_gamma_table_b; */
/* extern struct tcon_gamma_table_s video_gamma_table_r_adj; */
/* extern struct tcon_gamma_table_s video_gamma_table_g_adj; */
/* extern struct tcon_gamma_table_s video_gamma_table_b_adj; */
/* extern struct tcon_rgb_ogo_s     video_rgb_ogo; */

/* csc mode:*/
/*	0: 601 limit to RGB*/
/*		vd1 for ycbcr to rgb*/
/*	1: 601 full to RGB*/
/*		vd1 for ycbcr to rgb*/
/*	2: 709 limit to RGB*/
/*		vd1 for ycbcr to rgb*/
/*	3: 709 full to RGB*/
/*		vd1 for ycbcr to rgb*/
/*	4: 2020 limit to RGB*/
/*		vd1 for ycbcr to rgb*/
/*		post for rgb to r'g'b'*/
/*	5: 2020(G:33c2,86c4 B:1d4c,0bb8 R:84d0,3e80) limit to RGB*/
/*		vd1 for ycbcr to rgb*/
/*		post for rgb to r'g'b'*/
/*	6: customer matrix calculation according to src and dest primary*/
/*		vd1 for ycbcr to rgb*/
/*		post for rgb to r'g'b' */
static void vpp_set_mtx_en_write(void)
{
	int reg_val;

	reg_val = READ_VPP_REG(VPP_MATRIX_CTRL);
	VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL, (reg_val &
			  (~(POST_MTX_EN_MASK |
			  VD2_MTX_EN_MASK |
			  VD1_MTX_EN_MASK |
			  XVY_MTX_EN_MASK |
			  OSD1_MTX_EN_MASK))) |
			  mtx_en_mux);
}

static void vpp_set_mtx_en_read(void)
{
	int reg_value;

	reg_value = READ_VPP_REG(VPP_MATRIX_CTRL);
	mtx_en_mux = reg_value &
			(POST_MTX_EN_MASK |
			VD2_MTX_EN_MASK |
			VD1_MTX_EN_MASK |
			XVY_MTX_EN_MASK |
			OSD1_MTX_EN_MASK);
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void vpp_set_matrix(enum vpp_matrix_sel_e vd1_or_vd2_or_post,
			   unsigned int on,
			   enum vpp_matrix_csc_e csc_mode,
			   struct matrix_s *m)
{
	int reg_value, val;

	if (force_csc_type != 0xff)
		csc_mode = force_csc_type;

	reg_value = READ_VPP_REG(VPP_MATRIX_CTRL);

	if (vd1_or_vd2_or_post == VPP_MATRIX_VD1) {
		/* vd1 matrix */
		reg_value = (reg_value & (~(7 << 8))) |
			(1 << 8);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL, reg_value);

		if (on)
			mtx_en_mux |= VD1_MTX_EN_MASK;
		else
			mtx_en_mux &= ~VD1_MTX_EN_MASK;
	} else if (vd1_or_vd2_or_post == VPP_MATRIX_VD2) {
		/* vd2 matrix */
		reg_value = (reg_value & (~(7 << 8))) |
			(2 << 8);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL, reg_value);

		if (on)
			mtx_en_mux |= VD2_MTX_EN_MASK;
		else
			mtx_en_mux &= ~VD2_MTX_EN_MASK;
	} else {
		/* post matrix */
		reg_value = (reg_value & (~(7 << 8))) |
			(0 << 8);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL, reg_value);

		if (on)
			mtx_en_mux |= POST_MTX_EN_MASK;
		else
			mtx_en_mux &= ~POST_MTX_EN_MASK;
	}
	if (!on)
		return;

	if (csc_mode == VPP_MATRIX_YUV601_RGB) {
		/* ycbcr limit, 601 to RGB */
		/*  -16  1.164   0       1.596   0*/
		/*    -128 1.164   -0.392  -0.813  0*/
		/*    -128 1.164   2.017   0       0 */
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0x04A80000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0x066204A8);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x1e701cbf);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x04A80812);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x00000000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x00000000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x00000000);
		VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP, 0, 5, 3);
	} else if (csc_mode == VPP_MATRIX_YUV601F_RGB) {
		/* ycbcr full range, 601F to RGB */
		/*  0    1    0           1.402    0*/
		/*   -128  1   -0.34414    -0.71414  0*/
		/*   -128  1    1.772       0        0 */
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, (0x400 << 16) | 0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, (0x59c << 16) | 0x400);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12,
				    (0x1ea0 << 16) | 0x1d24);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, (0x400 << 16) | 0x718);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x0);
		VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP, 0, 5, 3);
	} else if (csc_mode == VPP_MATRIX_YUV709_RGB) {
		/* ycbcr limit range, 709 to RGB */
		/* -16      1.164  0      1.793  0 */
		/* -128     1.164 -0.213 -0.534  0 */
		/* -128     1.164  2.115  0      0 */
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0x04A80000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0x072C04A8);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x1F261DDD);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x04A80876);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x0);

		VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP, 0, 5, 3);
	} else if (csc_mode == VPP_MATRIX_YUV709F_RGB) {
		/* ycbcr full range, 709F to RGB */
		/*  0    1      0       1.575   0*/
		/*  -128  1     -0.187  -0.468   0*/
		/*  -128  1      1.856   0       0 */
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0x04000000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0x064D0400);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x1F411E21);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x0400076D);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x0);
		VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP, 0, 5, 3);
	} else if (csc_mode == VPP_MATRIX_NULL) {
		/* bypass matrix */
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0x04000000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x04000000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x00000000);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x00000400);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x0);
		VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP, 0, 5, 3);
	} else if (csc_mode >= VPP_MATRIX_BT2020YUV_BT2020RGB) {
		if (vd1_or_vd2_or_post == VPP_MATRIX_VD1) {
			/* bt2020 limit to bt2020 RGB  */
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0x4ad0000);
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0x6e50492);
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x1f3f1d63);
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x492089a);
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x0);
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x0);
			VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x0);
			VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP, 0, 5, 3);
		}
		if (vd1_or_vd2_or_post == VPP_MATRIX_POST) {
			if (csc_mode == VPP_MATRIX_BT2020YUV_BT2020RGB) {
				/* 2020 RGB to R'G'B */
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET0_1,
						    0x0);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET2, 0x0);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01,
						    0xd491b4d);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10,
						    0x1f6b1f01);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12,
						    0x9101fef);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21,
						    0x1fdb1f32);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x108f3);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x0);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x0);
				VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP,
							 1, 5, 3);
			} else if (csc_mode == VPP_MATRIX_BT2020RGB_CUSRGB) {
				/* customer matrix 2020 RGB to R'G'B' */
				val =  (m->pre_offset[0] << 16)
					| (m->pre_offset[1] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET0_1,
						    val);
				val = m->pre_offset[2] & 0xffff;
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET2,
						    val);
				val = (m->matrix[0][0] << 16)
					| (m->matrix[0][1] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01,
						    val);
				val = (m->matrix[0][2] << 16)
					| (m->matrix[1][0] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10,
						    val);
				val = (m->matrix[1][1] << 16)
					| (m->matrix[1][2] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12,
						    val);
				val = (m->matrix[2][0] << 16)
					| (m->matrix[2][1] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21,
						    val);
				val = (m->right_shift << 16)
					| (m->matrix[2][2] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22,
						    val);
				val = (m->offset[0] << 16)
					| (m->offset[1] & 0xffff);
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1,
						    val);
				val = m->offset[2] & 0xffff;
				VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2,
						    val);
				VSYNC_WRITE_VPP_REG_BITS(VPP_MATRIX_CLIP,
							 m->right_shift,
							 5, 3);
			}
		}
	}
}
#endif

/* matrix between xvycclut and linebuffer*/
static uint cur_csc_mode = 0xff;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static void vpp_set_matrix3(unsigned int on,
			    enum vpp_matrix_csc_e csc_mode)
{
	int reg_value;

	reg_value = READ_VPP_REG(VPP_MATRIX_CTRL);

	if (on)
		mtx_en_mux |= XVY_MTX_EN_MASK;
	else
		mtx_en_mux &= ~XVY_MTX_EN_MASK;

	if (!on)
		return;

	if (cur_csc_mode == csc_mode)
		return;

	reg_value = READ_VPP_REG(VPP_MATRIX_CTRL);

	VSYNC_WRITE_VPP_REG(VPP_MATRIX_CTRL,
			    (reg_value & (~(7 << 8))) | (3 << 8));

	if (csc_mode == VPP_MATRIX_RGB_YUV709F) {
		/* RGB -> 709F*/
		/*WRITE_VPP_REG(VPP_MATRIX_CTRL, 0x7360);*/

		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0xda02dc);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0x4a1f8a);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x1e760200);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x2001e2f);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x1fd1);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x200);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x200);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET0_1, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET2, 0x0);
	} else if (csc_mode == VPP_MATRIX_RGB_YUV709) {
		/* RGB -> 709 limit */
		/*WRITE_VPP_REG(VPP_MATRIX_CTRL, 0x7360);*/

		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF00_01, 0x00bb0275);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF02_10, 0x003f1f99);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF11_12, 0x1ea601c2);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF20_21, 0x01c21e67);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_COEF22, 0x00001fd7);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET0_1, 0x00400200);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_OFFSET2, 0x00000200);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET0_1, 0x0);
		VSYNC_WRITE_VPP_REG(VPP_MATRIX_PRE_OFFSET2, 0x0);
	}
	cur_csc_mode = csc_mode;
}
#endif

static uint cur_signal_type[VD_PATH_MAX] = {
	0xffffffff,
	0xffffffff,
	0xffffffff,
	0xffffffff,
	0xffffffff,
};

static uint cur_ext_signal_type[VD_PATH_MAX] = {
	0x0,
	0x0
};

static uint cur_signal_type_limited = 1;

static struct vframe_master_display_colour_s
cur_master_display_colour[VD_PATH_MAX] = {
	{
		0,
		{
			{0, 0},
			{0, 0},
			{0, 0},
		},
		{0, 0},
		{0, 0}
	},
	{
		0,
		{
			{0, 0},
			{0, 0},
			{0, 0},
		},
		{0, 0},
		{0, 0}
	}
};

unsigned int pre_vd1_mtx_sel[VD_PATH_MAX] = {
	VPP_MATRIX_NULL,
	VPP_MATRIX_NULL,
};

unsigned int vd1_mtx_sel = VPP_MATRIX_NULL;
static int src_timing_outputmode_changed(struct vframe_s *vf,
					 struct vinfo_s *vinfo,
					 enum vd_path_e vd_path)
{
	unsigned int width, height;
	unsigned int h_rate = 0;
	unsigned int w_rate = 0;
	unsigned int src_h = 0;
	unsigned int src_w = 0;
	unsigned int src_compwidth = 0;
	unsigned int src_compheight = 0;

	if (vinfo_lcd_support() ||
		!vf)
		return 0;

	w_rate = vf->dpss_pps_dsx;
	h_rate = vf->dpss_pps_dsy;

	if (h_rate) {
		src_h = vf->height / (h_rate + 1);
		src_compheight = vf->compHeight / (h_rate + 1);
	} else {
		src_h = vf->height;
		src_compheight = vf->compHeight;
	}

	if (w_rate) {
		src_w = vf->width / (w_rate + 1);
		src_compwidth = vf->compWidth / (w_rate + 1);
	} else {
		src_w = vf->width;
		src_compwidth = vf->compWidth;
	}

	width = (vf->type & VIDTYPE_COMPRESS) ?
		src_compwidth : src_w;
	height = (vf->type & VIDTYPE_COMPRESS) ?
		src_compheight : src_h;

	if (height < 720 && vinfo->height < 720)
		vd1_mtx_sel = VPP_MATRIX_NULL;
	else if ((height < 720) && (vinfo->height >= 720))
		vd1_mtx_sel = VPP_MATRIX_YUV601L_YUV709L;
	else if ((height >= 720) && (vinfo->height < 720))
		vd1_mtx_sel = VPP_MATRIX_YUV709L_YUV601L;
	else if ((height >= 720) && (vinfo->height >= 720))
		vd1_mtx_sel = VPP_MATRIX_NULL;
	else
		vd1_mtx_sel = VPP_MATRIX_NULL;

	if (pre_vd1_mtx_sel[vd_path] != vd1_mtx_sel) {
		pre_vd1_mtx_sel[vd_path] = vd1_mtx_sel;
		return 1;
	}

	return 0;
}

static void print_primaries_info(struct vframe_master_display_colour_s *p)
{
	int i, j;

	if (!(p->present_flag & 1)) {
		pr_csc(1, "\tmaster display color not available");
		return;
	}
	if (p->present_flag & 0x20)
		pr_csc(1, "\tcolor primaries in GBR\n");
	else if (p->present_flag & 0x10)
		pr_csc(1, "\tcolor primaries in RGB\n");
	else
		pr_csc(1, "\tcolor primaries not available use 2020\n");
	for (i = 0; i < 3; i++)
		for (j = 0; j < 2; j++)
			pr_csc(1, "\t\tprimaries[%1d][%1d] = %04x\n",
			       i, j,
			       p->primaries[i][j]);
	pr_csc(1, "\t\twhite_point = (%04x, %04x)\n",
	       p->white_point[0], p->white_point[1]);
	pr_csc(1, "\t\tmax, min luminance = %08x, %08x\n",
	       p->luminance[0], p->luminance[1]);
}

static uint cur_vd_signal_type = 0xffffffff;
static uint cur_vd_ext_signal_type = 0xffffffff;

void get_cur_vd_signal_type(enum vd_path_e vd_path)
{
	cur_vd_signal_type = cur_signal_type[vd_path];
	cur_vd_ext_signal_type = cur_ext_signal_type[vd_path];
}
#endif

static int cur_vd_w;
static int cur_vd_h;
void get_cur_vd_size(struct vframe_s *vf)
{
	unsigned int h_rate = 0;
	unsigned int w_rate = 0;
	unsigned int src_h = 0;
	unsigned int src_w = 0;
	unsigned int src_compheight = 0;
	unsigned int src_compwidth = 0;

	if (vf) {
		w_rate = vf->dpss_pps_dsx;
		h_rate = vf->dpss_pps_dsy;

		if (h_rate) {
			src_h = vf->height / (h_rate + 1);
			src_compheight = vf->compHeight / (h_rate + 1);
		} else {
			src_h = vf->height;
			src_compheight = vf->compHeight;
		}

		if (w_rate) {
			src_w = vf->width / (w_rate + 1);
			src_compwidth = vf->compWidth / (w_rate + 1);
		} else {
			src_w = vf->width;
			src_compwidth = vf->compWidth;
		}

		cur_vd_h = (vf->type & VIDTYPE_COMPRESS) ?
			src_compheight : src_h;
		cur_vd_w = (vf->type & VIDTYPE_COMPRESS) ?
			src_compwidth : src_w;
	};
}

int get_primaries_type(struct vframe_master_display_colour_s *p_mdc)
{
	int ret = 0;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	static int pre_primaries_type = 0xf;

	if (!p_mdc->present_flag) {
		ret = 0;
	} else {
		if (p_mdc->primaries[0][1] > p_mdc->primaries[1][1] &&
			p_mdc->primaries[0][1] > p_mdc->primaries[2][1] &&
			p_mdc->primaries[2][0] > p_mdc->primaries[0][0] &&
			p_mdc->primaries[2][0] > p_mdc->primaries[1][0])
			/* reasonable g,b,r */
			ret = 2;
		else if (p_mdc->primaries[0][0] > p_mdc->primaries[1][0] &&
			p_mdc->primaries[0][0] > p_mdc->primaries[2][0] &&
			p_mdc->primaries[1][1] > p_mdc->primaries[0][1] &&
			p_mdc->primaries[1][1] > p_mdc->primaries[2][1])
			/* reasonable r,g,b */
			ret = 1;
	}
	/* source not usable, use standard bt2020 */

	if (pre_primaries_type != ret) {
		pre_primaries_type = ret;
		pr_csc(1, "hdr source info %d,%x,%x,%x,%x,%x,%x,%d,%x,%x\n",
			p_mdc->present_flag,
			p_mdc->primaries[0][0], p_mdc->primaries[0][1],
			p_mdc->primaries[1][0], p_mdc->primaries[1][1],
			p_mdc->primaries[2][0], p_mdc->primaries[2][1],
			p_mdc->content_light_level.present_flag,
			p_mdc->content_light_level.max_content,
			p_mdc->content_light_level.max_pic_average);
	}
#endif
	return ret;
}
EXPORT_SYMBOL(get_primaries_type);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
int hdr10_primaries_changed(struct vframe_master_display_colour_s *p_mdc,
			    struct vframe_master_display_colour_s *p_hdr10_param)
{
	struct vframe_content_light_level_s *p_cll =
		&p_mdc->content_light_level;
	struct vframe_master_display_colour_s *p = p_hdr10_param;
	u32 (*prim_mdc)[2] = p_mdc->primaries;
	u32 (*prim_p)[2] = p->primaries;
	u8 flag = 0;
	u32 max_lum = 1000 * 10000;
	u32 min_lum = 50;
	int primaries_type = 0;
	int i, j;

	primaries_type = get_primaries_type(p_mdc);
	if (primaries_type == 0) {
		if ((p->luminance[0] != max_lum && (p->luminance[0] != max_lum / 10000)) ||
		    p->luminance[1] != min_lum) {
			flag |= 1;
			p->luminance[0] = max_lum;
			p->luminance[1] = min_lum;
		}
		for (i = 0; i < 2; i++) {
			if (p->white_point[i] != bt2020_white_point[i]) {
				p->white_point[i] = bt2020_white_point[i];
				flag |= 4;
			}
		}
		for (i = 0; i < 3; i++) {
			/* GBR -> GBR */
			for (j = 0; j < 2; j++) {
				if (prim_p[i][j] != bt2020_primaries[i][j]) {
					prim_p[i][j] = bt2020_primaries[i][j];
					flag |= 2;
				}
			}
		}
		p_hdr10_param->present_flag = 1;
	} else {
		for (i = 0; i < 2; i++) {
			if (p->luminance[i] != p_mdc->luminance[i]) {
				if (i != 0 ||
				    (p->luminance[0] != p_mdc->luminance[0] / 10000))
					flag |= 1;
				p->luminance[i] = p_mdc->luminance[i];
			}
			if (p->white_point[i]
			    != p_mdc->white_point[i]) {
				flag |= 4;
				p->white_point[i] = p_mdc->white_point[i];
			}
		}
		if (primaries_type == 1) {
			/* RGB -> GBR */
			for (i = 0; i < 3; i++) {
				for (j = 0; j < 2; j++) {
					if (prim_p[i][j] != prim_mdc[(i + 2) % 3][j]) {
						prim_p[i][j] = prim_mdc[(i + 2) % 3][j];
						flag |= 2;
					}
				}
			}
			p->present_flag = 0x21;
		} else if (primaries_type == 2) {
			/* GBR -> GBR */
			for (i = 0; i < 3; i++) {
				for (j = 0; j < 2; j++) {
					if (prim_p[i][j] != prim_mdc[i][j]) {
						prim_p[i][j] = prim_mdc[i][j];
						flag |= 2;
					}
				}
			}
			p->present_flag = 0x11;
		}
	}

	if (p_cll->present_flag) {
		if (p->content_light_level.max_content != p_cll->max_content ||
		    p->content_light_level.max_pic_average != p_cll->max_pic_average)
			flag |= 8;
		if (flag & 8) {
			p->content_light_level.max_content =
				p_cll->max_content;
			p->content_light_level.max_pic_average =
				p_cll->max_pic_average;
		}
		p->content_light_level.present_flag = 1;
	} else {
		if (p->content_light_level.max_content != 0 ||
		    p->content_light_level.max_pic_average != 0) {
			p->content_light_level.max_content = 0;
			p->content_light_level.max_pic_average = 0;
		}
		if (p->content_light_level.present_flag)
			flag |= 8;
		p->content_light_level.present_flag = 0;
	}
	return flag;
}

uint32_t sink_dv_support(const struct vinfo_s *vinfo)
{
	/* dv only support whitelisted resolutions */
	static const char * const dv_support_resolution[] = {
		"2160p60hz", "2160p50hz", "2160p30hz",
		"2160p25hz", "2160p24hz",
		"1080p120hz", "1080p100hz", "1080p60hz",
		"1080p50hz", "1080p30hz", "1080p25hz", "1080p24hz",
		"720p120hz", "720p100hz", "720p60hz", "720p50hz"
	};
	u32 i = 0;

	if (!vinfo || !vinfo->name || !vinfo->vout_device)
		return 0;
	if (vinfo->dv_info.ieeeoui != 0x00d046)
		return 0;
	if (vinfo->dv_info.block_flag != CORRECT)
		return 0;
	/* if current resolution not in whitelist, dv not supported */
	for (i = 0; i < ARRAY_SIZE(dv_support_resolution); i++) {
		if (strstr(vinfo->name, dv_support_resolution[i]))
			break;
	}
	if (i >= ARRAY_SIZE(dv_support_resolution))
		return 0;
	/* for sink not support 60 dovi */
	if (strstr(vinfo->name, "2160p60hz") ||
	    strstr(vinfo->name, "2160p50hz")) {
		if (!vinfo->dv_info.sup_2160p60hz)
			return 0;
	}
	/* for sink not support 120hz*/
	if (strstr(vinfo->name, "120hz") ||
	    strstr(vinfo->name, "100hz")) {
		if (!vinfo->dv_info.sup_1080p120hz)
			return 0;
	}
	/* currently all sink not support 4k100/120 and 8k dv */
	if (strstr(vinfo->name, "2160p100hz") ||
		strstr(vinfo->name, "2160p120hz") ||
		strstr(vinfo->name, "3840x2160p100hz") ||
		strstr(vinfo->name, "3840x2160p120hz") ||
		strstr(vinfo->name, "7680x4320p")) {
		/*in the future, some new flag in vsvdb will be used to judge dv cap*/
		return 0;
	}
	/* the display effect of 480/576p is not good on some TVs. */
	/* currently some TVs not support smpte. */
	if (strstr(vinfo->name, "480p") ||
		strstr(vinfo->name, "576p") ||
		strstr(vinfo->name, "720x480p") ||
		strstr(vinfo->name, "720x576p") ||
		strstr(vinfo->name, "smpte")) {
		return 0;
	}
	/* for interlace output */
	if (vinfo->height != vinfo->field_height)
		return 0;
	if (vinfo->dv_info.ver == 2) {
		if (vinfo->dv_info.Interface <= 1)
			return 2; /* LL only */
		else
			return 3; /* STD & LL */
	} else if (vinfo->dv_info.low_latency) {
		return 3; /* STD & LL */
	}
	return 1; /* STD only */
}
EXPORT_SYMBOL(sink_dv_support);
#endif

/*always hdr, add 8bit hdr10 limitation*/
uint32_t sink_hdr_support(const struct vinfo_s *vinfo)
{
	u32 new_hdr_cap = 0;
#if (defined(CONFIG_AMLOGIC_HDMITX) || defined(CONFIG_AMLOGIC_HDMITX21) || \
		defined(CONFIG_AMLOGIC_HDMITX_MODERN) || defined(CONFIG_AMLOGIC_HDMITX21_MODERN))
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	u32 hdr_cap = 0;
	u32 dv_cap = 0;

	if (!limit_8bit_hdr10)
		return sink_hdr_support_ori_cap(vinfo);

	/* when policy == follow sink(0) or force output (2) */
	/* use force_output */
	if (get_force_output() != 0 &&
	    get_hdr_policy() != 1) {
		switch (get_force_output()) {
		case BT709:
		case BT_BYPASS:
			break;
		case BT2020:
			hdr_cap |= BT2020_SUPPORT;
			break;
		case BT2020_PQ:
			hdr_cap |= HDR_SUPPORT;
			break;
		case BT2020_PQ_DYNAMIC:
			hdr_cap |= HDRP_SUPPORT;
			break;
		case BT2020_HLG:
			hdr_cap |= HLG_SUPPORT;
			break;
		case BT2100_IPT:
			hdr_cap |= DV_SUPPORT;
			break;
		default:
			break;
		}
	} else if (vinfo) {
		if (vinfo->hdr_info.hdr_support & HDR_SUPPORT)
			hdr_cap |= HDR_SUPPORT;
		if (vinfo->hdr_info.hdr_support & HLG_SUPPORT)
			hdr_cap |= HLG_SUPPORT;
		if (vinfo->hdr_info.hdr10plus_info.ieeeoui == HDR_PLUS_IEEE_OUI &&
		    vinfo->hdr_info.hdr10plus_info.application_version == 1)
			hdr_cap |= HDRP_SUPPORT;
		if (vinfo->hdr_info.cuva_info.ieeeoui ==
			CUVA_IEEEOUI)
			hdr_cap |= CUVA_SUPPORT;
		if (vinfo->hdr_info.colorimetry_support & 0xe0)
			hdr_cap |= BT2020_SUPPORT;

		dv_cap = sink_dv_support(vinfo);
		if (dv_cap)
			hdr_cap |= (dv_cap << DV_SUPPORT_SHF) & DV_SUPPORT;
	}

	/*add 8bit hdr10 limitation except(sink-led and matchcontent*/
	if (vinfo && vinfo->cd == COLORDEPTH_24B) {
		if (is_amdv_enable() && get_hdr_policy() == 1 &&
			sink_dv_support(vinfo) && get_amdv_ll_policy() == 0)
			new_hdr_cap = hdr_cap;/*no 8bit limition,hdmi will trans 444-8=>422-12*/
		else
			new_hdr_cap = hdr_cap & (~HDR_SUPPORT) & (~HLG_SUPPORT)
				& (~HDRP_SUPPORT) & (~CUVA_SUPPORT);
	} else {
		new_hdr_cap = hdr_cap;
	}

	if (!is_hdr10plus_enable())
		new_hdr_cap &= (~HDRP_SUPPORT);

	if (vinfo)
		pr_csc(256, "%s:support %d %d %d,mode=%d,hdr_cap 0x%x,0x%x\n",
			__func__,
			vinfo->hdr_info.hdr_support,
			vinfo->hdr_info.hdr10plus_info.ieeeoui,
			vinfo->hdr_info.hdr10plus_info.application_version,
			vinfo->mode,
			hdr_cap, new_hdr_cap);
#endif
#endif
	return new_hdr_cap;
}
EXPORT_SYMBOL(sink_hdr_support);

/*original hdr_cap from HDMI, it depends on hdmi limit 8bit hdr10 or not*/
/*on trunk, hdmi limit 8bit hdr10; on some projects, hdmi not limit 8bit hdr10*/
uint32_t sink_hdr_support_ori_cap(const struct vinfo_s *vinfo)
{
	u32 hdr_cap = 0;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	u32 dv_cap = 0;
	bool u_force = false;

	/* hdr_cap from vinfo for Android U force mode*/
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (get_amdv_policy() == AMDV_FORCE_OUTPUT_MODE)
		u_force = true;
#endif
	if (hdr_policy == 4)
		u_force = true;

	/* when policy == follow sink(0) or force output (2) */
	/* use force_output */
	if (get_force_output() != 0 &&
	    get_hdr_policy() != 1 && !u_force) {
		switch (get_force_output()) {
		case BT709:
		case BT_BYPASS:
			break;
		case BT709_HDR:
			hdr_cap |= HDR_SUPPORT;
			break;
		case BT2020:
			hdr_cap |= BT2020_SUPPORT;
			break;
		case BT2020_PQ:
			hdr_cap |= HDR_SUPPORT;
			break;
		case BT2020_PQ_DYNAMIC:
			hdr_cap |= HDRP_SUPPORT;
			break;
		case BT2020_HLG:
			hdr_cap |= HLG_SUPPORT;
			break;
		case BT2100_IPT:
			hdr_cap |= DV_SUPPORT;
			break;
		default:
			break;
		}
	} else if (vinfo) {
		if (vinfo->hdr_info.hdr_support & HDR_SUPPORT)
			hdr_cap |= HDR_SUPPORT;
		if (vinfo->hdr_info.hdr_support & HLG_SUPPORT)
			hdr_cap |= HLG_SUPPORT;
		if (vinfo->hdr_info.hdr10plus_info.ieeeoui == HDR_PLUS_IEEE_OUI &&
		    vinfo->hdr_info.hdr10plus_info.application_version == 1)
			hdr_cap |= HDRP_SUPPORT;
		if (vinfo->hdr_info.cuva_info.ieeeoui ==
			CUVA_IEEEOUI)
			hdr_cap |= CUVA_SUPPORT;
		if (vinfo->hdr_info.colorimetry_support & 0xe0)
			hdr_cap |= BT2020_SUPPORT;
		dv_cap = sink_dv_support(vinfo);
		if (dv_cap)
			hdr_cap |= (dv_cap << DV_SUPPORT_SHF) & DV_SUPPORT;
	}

	if (!is_hdr10plus_enable())
		hdr_cap &= (~HDRP_SUPPORT);

	if (vinfo)
		pr_csc(256, "%s: support %d %d %d,mode=%d, hdr_cap 0x%x\n",
			__func__,
			vinfo->hdr_info.hdr_support,
			vinfo->hdr_info.hdr10plus_info.ieeeoui,
			vinfo->hdr_info.hdr10plus_info.application_version,
			vinfo->mode,
			hdr_cap);
#endif
	return hdr_cap;
}
EXPORT_SYMBOL(sink_hdr_support_ori_cap);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
u32 get_cur_signal_type_limited(void)
{
	return cur_signal_type_limited;
}

void set_cur_signal_type_limited(u32 limited)
{
	cur_signal_type_limited = limited;
}

int signal_type_changed(struct vframe_s *vf,
			struct vinfo_s *vinfo, enum vd_path_e vd_path,
			enum vpp_index_e vpp_index)
{
	u32 signal_type = 0;
	u32 ext_signal_type = 0;
	u32 default_signal_type;
	int change_flag = 0;
	int i, j;
	struct vframe_master_display_colour_s *p_cur = NULL;
	struct vframe_master_display_colour_s *p_new = NULL;
	struct vframe_master_display_colour_s cus;
	int ret;
	u32 limit_full = 0;
	u32 src_height = 0;
	u32 limited = 1;
	enum vpp_matrix_csc_e csc_type = VPP_MATRIX_NULL;
	unsigned int h_rate = 0;
	unsigned int src_h = 0;
	unsigned int src_compheight = 0;
	int vout_type = 0;

	if (!vinfo)
		return 0;

	if (!vf)
		return 0;

	if (vinfo->mode == VMODE_DPTX)
		vout_type = HDR_VOUT_DP;

	h_rate = vf->dpss_pps_dsy;

	if (h_rate) {
		src_h = vf->height / (h_rate + 1);
		src_compheight = vf->compHeight / (h_rate + 1);
	} else {
		src_h = vf->height;
		src_compheight = vf->compHeight;
	}

	csc_type = get_csc_type();
	limit_full = (vf->signal_type >> 25) & 0x01;
	if (limit_full)
		limited = 0; // limit_full is 1 means full
	set_cur_signal_type_limited(limited);

	/*hdr_policy 1:match content; 0:force conversion*/
	if (hdr_policy == 1 && !is_amdv_enable()) {
		if (csc_type == VPP_MATRIX_YUV709_RGB) {
			vinfo->vpp_post_out_range = 0;
			vinfo->vpp_post_out_colorimetry = 0;
		} else if (csc_type == VPP_MATRIX_YUV709F_RGB) {
			vinfo->vpp_post_out_range = 1;
			vinfo->vpp_post_out_colorimetry = 0;
		} else if (csc_type == VPP_MATRIX_YUV601_RGB) {
			vinfo->vpp_post_out_range = 0;
			vinfo->vpp_post_out_colorimetry = 1;
		} else if (csc_type == VPP_MATRIX_YUV601F_RGB) {
			vinfo->vpp_post_out_range = 1;
			vinfo->vpp_post_out_colorimetry = 1;
		} else if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_SDR ||
			csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB ||
			csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC ||
			csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA) {
			vinfo->vpp_post_out_colorimetry = 2;
			vinfo->vpp_post_out_range = limit_full;
		}
	} else if (hdr_policy == 0 && !is_amdv_enable()) {
		if ((receiver_hdr_info[vout_type].hdr_support & 0xc) == 0) {
			vinfo->vpp_post_out_range = 0;
			vinfo->vpp_post_out_colorimetry = 0;
		} else {
			vinfo->vpp_post_out_range = 0;
			vinfo->vpp_post_out_colorimetry = 2;
		}
	}

	ext_signal_type = vf->ext_signal_type;
	cur_vf_src_type[vd_path] = vf->source_type;

	if (vf->type & VIDTYPE_MVC) {
		if (cur_mvc_type[vd_path] != (vf->type & VIDTYPE_MVC)) {
			change_flag |= SIG_SRC_CHG;
			cur_mvc_type[vd_path] = vf->type & VIDTYPE_MVC;
			pr_csc(1, "VIDTYPE MVC changed.\n");
			/*return change_flag;*/
		}
	} else {
		cur_mvc_type[vd_path] = 0;
	}

	if (vf->source_type == VFRAME_SOURCE_TYPE_TUNER ||
	    vf->source_type == VFRAME_SOURCE_TYPE_CVBS ||
	    vf->source_type == VFRAME_SOURCE_TYPE_COMP ||
	    vf->source_type == VFRAME_SOURCE_TYPE_HDMI) {
		default_signal_type =
			/* default 709 limit */
			  (1 << 29)	/* video available */
			| (5 << 26)	/* unspecified */
			| (limit_full << 25)	/* limit */
			| (1 << 24)	/* color available */
			| (1 << 16)	/* bt709 */
			| (1 << 8)	/* bt709 */
			| (1 << 0);	/* bt709 */

#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB) {
			default_signal_type =
				/* default 709 full */
				  (1 << 29)	/* video available */
				| (5 << 26)	/* unspecified */
				| (1 << 25)	/* limit */
				| (1 << 24)	/* color available */
				| (1 << 16)	/* bt709 */
				| (1 << 8)	/* bt709 */
				| (1 << 0);	/* bt709 */
		}
#endif
	} else { /* for local play */
		if (vf->type & VIDTYPE_COMPRESS)
			src_height = src_compheight;
		else
			src_height = src_h;

		if (src_height >= 720)
			default_signal_type =
				/* HD default 709 limit */
				  (1 << 29)	/* video available */
				| (5 << 26)	/* unspecified */
				| (0 << 25)	/* limit */
				| (1 << 24)	/* color available */
				| (1 << 16)	/* bt709 */
				| (1 << 8)	/* bt709 */
				| (1 << 0);	/* bt709 */
		else
			default_signal_type =
				/* SD default 601 limited */
				  (1 << 29)	/* video available */
				| (5 << 26)	/* unspecified */
				| (0 << 25)	/* limited */
				| (1 << 24)	/* color available */
				| (3 << 16)	/* bt601 */
				| (3 << 8)	/* bt601 */
				| (3 << 0);	/* bt601 */
	}
	if (vf->signal_type & (1 << 29))
		signal_type = vf->signal_type;
	else
		signal_type = default_signal_type;

	/* RGB / YUV vdin input handling  prepare extra op code or info */
	hdr_ex = 0;
	if (vf->type & VIDTYPE_RGB_444)
		hdr_ex |= RGB_VDIN;

	if (limit_full)
		hdr_ex |= FULL_VDIN;
	/* RGB / YUV input handling */

	p_new = &vf->prop.master_display_colour;
	p_cur = &cur_master_display_colour[vd_path];
	/* customer overwrite */
	if (customer_master_display_en &&
	    (p_new->present_flag & 0x80000000) == 0) {
		signal_type = (1 << 29)	/* video available */
				| (5 << 26)	/* unspecified */
				| (0 << 25)	/* limit */
				| (1 << 24)	/* color available */
				| (9 << 16)	/* 2020 */
				| (16 << 8)	/* 2084 */
				| (9 << 0);	/* 2020 */
		for (i = 0; i < 3; i++)
			for (j = 0; j < 2; j++)
				cus.primaries[i][j] =
				customer_master_display_param[i * 2 + j];
		for (i = 0; i < 2; i++)
			cus.white_point[i] =
				customer_master_display_param[6 + i];
		for (i = 0; i < 2; i++)
			cus.luminance[i] =
				customer_master_display_param[8 + i];
		cus.present_flag = 1;
		p_new = &cus;
	}

	/* For txhd, must skip HDR process */
	if (is_meson_txhd_cpu()) {
		if (((signal_type & 0xff) != 1)	&&
		    ((signal_type & 0xff) != 3)) {
			signal_type &= 0xffffff00;
			signal_type |= 0x00000001;
		}
		if (((signal_type & 0xff00) >> 8 != 1) &&
		    ((signal_type & 0xff00) >> 8 != 3)) {
			signal_type &= 0xffff00ff;
			signal_type |= 0x00000100;
		}
		if (((signal_type & 0xff0000) >> 16 != 1) &&
		    ((signal_type & 0xff0000) >> 16 != 3)) {
			signal_type &= 0xff00ffff;
			signal_type |= 0x00010000;
		}
		/*pr_err("Signal type changed from 0x%x to 0x%x.\n",*/
		/*vf->signal_type, signal_type);*/
	}

	/* only check primary for new = bt2020 or  cur = bt2020 */
	if (p_new && p_cur &&
	    (((signal_type >> 16) & 0xff) == 9 || p_cur->present_flag)) {
		ret = hdr10_primaries_changed(p_new, p_cur);
		if (ret)
			change_flag |= SIG_PRI_INFO;
	}
	if (change_flag & SIG_PRI_INFO) {
		pr_csc(128, "vd%d Master_display_colour changed %x flag %x.\n",
		       vd_path + 1, ret,
		       p_cur->present_flag);
		print_primaries_info(p_cur);
	}
	if (signal_type != cur_signal_type[vd_path]) {
		pr_csc(128, "vd%d Signal type changed from 0x%x to 0x%x.\n",
		       vd_path + 1,
		       cur_signal_type[vd_path],
		       signal_type);
		change_flag |= SIG_CS_CHG;
		cur_signal_type[vd_path] = signal_type;
	}

	if (ext_signal_type != cur_ext_signal_type[vd_path]) {
		pr_csc(128, "vd%d ext_Signal type changed from 0x%x to 0x%x.\n",
				vd_path + 1,
				cur_ext_signal_type[vd_path],
				ext_signal_type);
		change_flag |= SIG_CS_CHG;
		cur_ext_signal_type[vd_path] = ext_signal_type;
	}

	if (pre_src_type[vd_path] != vf->source_type) {
		pr_csc(128, "vd%d Signal source changed from 0x%x to 0x%x.\n",
		       vd_path + 1, pre_src_type[vd_path], vf->source_type);
		change_flag |= SIG_SRC_CHG;
		pre_src_type[vd_path] = vf->source_type;
	}
	if (cur_knee_factor != knee_factor) {
		pr_csc(1, "vd%d Knee factor changed.\n", vd_path + 1);
		change_flag |= SIG_KNEE_FACTOR;
		cur_knee_factor = knee_factor;
	}
	if (!is_amdv_on() || vd_path != VD1_PATH) {
		if (cur_hdr_process_mode[vd_path]
		    != hdr_process_mode[vd_path]) {
			pr_csc(1, "vd%d HDR mode changed %d %d.\n", vd_path + 1,
			       cur_hdr_process_mode[vd_path],
			       hdr_process_mode[vd_path]);
			change_flag |= SIG_HDR_MODE;
		}
		if (cur_hlg_process_mode[vd_path]
		    != hlg_process_mode[vd_path]) {
			pr_csc(1, "vd%d HLG mode changed %d %d.\n", vd_path + 1,
			       cur_hlg_process_mode[vd_path],
			       hlg_process_mode[vd_path]);
			change_flag |= SIG_HLG_MODE;
		}
		if (cur_sdr_process_mode[vd_path]
		    != sdr_process_mode[vd_path]) {
			pr_csc(1, "vd%d SDR mode changed %d %d.\n", vd_path + 1,
			       cur_sdr_process_mode[vd_path],
			       sdr_process_mode[vd_path]);
			change_flag |= SIG_HDR_MODE;
		}
		if (cur_hdr10_plus_process_mode[vd_path]
		    != hdr10_plus_process_mode[vd_path]) {
			pr_csc(1, "vd%d HDR10+ mode changed %d %d.\n",
			       vd_path + 1,
			       cur_hdr10_plus_process_mode[vd_path],
			       hdr10_plus_process_mode[vd_path]);
			change_flag |= SIG_HDR10_PLUS_MODE;
		}
		if (cur_hlg_plus_process_mode[vd_path]
		    != hlg_plus_process_mode[vd_path]) {
			pr_csc(1, "vd%d HLG+ mode changed %d %d.\n",
			       vd_path + 1,
			       cur_hlg_plus_process_mode[vd_path],
			       hlg_plus_process_mode[vd_path]);
			change_flag |= SIG_HDR10_PLUS_MODE;
		}
		if (cur_cuva_hdr_process_mode[vd_path]
		    != cuva_hdr_process_mode[vd_path]) {
			pr_csc(1, "vd%d cuva hdr mode changed %d %d.\n",
				vd_path + 1,
				cur_cuva_hdr_process_mode[vd_path],
				cuva_hdr_process_mode[vd_path]);
			change_flag |= SIG_CUVA_HDR_MODE;
		}
		if (cur_cuva_hlg_process_mode[vd_path]
		    != cuva_hlg_process_mode[vd_path]) {
			pr_csc(1, "vd%d cuva hlg mode changed %d %d.\n",
				vd_path + 1,
				cur_cuva_hlg_process_mode[vd_path],
				cuva_hlg_process_mode[vd_path]);
			change_flag |= SIG_CUVA_HLG_MODE;
		}
	}

	if (cur_hdr_support[vd_path]
		!= (vinfo->hdr_info.hdr_support & 0x4)) {
		pr_csc(1, "Tx HDR support changed.\n");
		change_flag |= SIG_HDR_SUPPORT;
		cur_hdr_support[vd_path] =
			vinfo->hdr_info.hdr_support & 0x4;
	}
	if (cur_colorimetry_support[vd_path] != vinfo->hdr_info.colorimetry_support) {
		pr_csc(1, "Tx colorimetry support changed.\n");
		change_flag |= SIG_COLORIMETRY_SUPPORT;
		cur_colorimetry_support[vd_path] = vinfo->hdr_info.colorimetry_support;
	}
	if (cur_color_fmt[vd_path] != vinfo->viu_color_fmt) {
		pr_csc(1, "color format changed.\n");
		change_flag |= SIG_OP_CHG;
		cur_color_fmt[vd_path] = vinfo->viu_color_fmt;
	}
	if (cur_hlg_support[vd_path] != (vinfo->hdr_info.hdr_support & 0x8)) {
		pr_csc(1, "Tx HLG support changed.\n");
		change_flag |= SIG_HLG_SUPPORT;
		cur_hlg_support[vd_path] = vinfo->hdr_info.hdr_support & 0x8;
	}

	if (cur_eye_protect_mode != wb_val[0] ||
	    cur_eye_protect_mode == 1) {
		pr_csc(1, "eye protect mode changed.\n");
		change_flag |= SIG_WB_CHG;
	}

	if (src_timing_outputmode_changed(vf, vinfo, vd_path)) {
		pr_csc(1, "vd%d source timing output mode changed.\n",
		       vd_path + 1);
		change_flag |= SIG_SRC_OUTPUT_CHG;
	}

	if (vecm_latch_flag & FLAG_HDR_OOTF_LATCH) {
		change_flag |= SIG_HDR_OOTF_CHG;
		vecm_latch_flag &= ~FLAG_HDR_OOTF_LATCH;
		pr_csc(1, "ootf curve changed.\n");
	}

	if (vecm_latch_flag & FLAG_COLORPRI_LATCH) {
		change_flag |= SIG_PRI_INFO;
		vecm_latch_flag &= ~FLAG_COLORPRI_LATCH;
	}

	if (pq_user_latch_flag & PQ_USER_GMT_WRAPPRE_UPDATE) {
		change_flag |= SIG_PRI_INFO;
		pq_user_latch_flag &= ~PQ_USER_GMT_WRAPPRE_UPDATE;
		pr_csc(128, "gamut wrapper changed.\n");
	}

	if (vf->type & VIDTYPE_RGB_444) {
		if (cur_rgb_type[vd_path] !=
		   (vf->type & VIDTYPE_RGB_444)) {
			change_flag |= SIG_SRC_CHG;
			rgb_type_proc[vd_path] = FORCE_RGB_PROCESS;
			cur_rgb_type[vd_path] = vf->type & VIDTYPE_RGB_444;
			pr_csc(1, "VIDTYPE RGB changed. vf->type = 0x%x\n",
			       vf->type);
		}
	} else {
		if (cur_rgb_type[vd_path] != 0) {
			change_flag |= SIG_SRC_CHG;
			rgb_type_proc[vd_path] = FORCE_RGB_PROCESS;
			cur_rgb_type[vd_path] = 0;
			pr_csc(1, "VIDTYPE YUV changed. vf->type = 0x%x\n",
			       vf->type);
		}
	}

	if (rgb_type_proc[vd_path] == FORCE_RGB_PROCESS)
		change_flag |= SIG_SRC_CHG;
	if (gamut_conv_enable != pre_gamut_conv_en) {
		change_flag |= SIG_CS_CHG;
		pre_gamut_conv_en = gamut_conv_enable;
		pr_csc(
			1, "gamut convert changed = 0x%x\n",
			gamut_conv_enable);
	}

	if (pre_gamut_mapping1_en != gamut_mapping1_en) {
		change_flag |= SIG_CS_CHG;
		pre_gamut_mapping1_en = gamut_mapping1_en;
		pr_csc(1, "gamut_mapping1_en  changed = 0x%x\n",
			gamut_mapping1_en);
	}

//	pr_csc(258, "out_range = %d, out_colorimetry = %d\n",
//		vinfo->vpp_post_out_range, vinfo->vpp_post_out_colorimetry);

	if (vinfo && vinfo->vout_device &&
		vinfo->vout_device->fresh_tx_input_vpp_info) {
		vinfo->vout_device->fresh_tx_input_vpp_info(vinfo->vout_device->tx_instance);
		pr_csc(258, "vinfo out device changed\n");
	}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (cur_hdmi_out_fmt != vinfo->vpp_post_out_color_fmt) {
		cur_hdmi_out_fmt = vinfo->vpp_post_out_color_fmt;
		change_flag |= SIG_OP_CHG;
		pr_csc(1, "hdmi out format changed = 0x%x\n",
			cur_hdmi_out_fmt);
	}

	if (flag_lc_evc != pre_flag_lc_evc &&
		vd_path == VD1_PATH) {
		change_flag |= SIG_SRC_CHG;
		pr_csc(128, "flag_lc_evc changed from 0x%x to 0x%x\n",
			pre_flag_lc_evc, flag_lc_evc);
		pre_flag_lc_evc = flag_lc_evc;
	}
#endif

	return change_flag;
}

#define signal_cuva ((cur_vd_signal_type >> 31) & 1)
#define signal_format ((cur_vd_signal_type >> 26) & 7)
#define signal_range ((cur_vd_signal_type >> 25) & 1)
#define signal_color_primaries ((cur_vd_signal_type >> 16) & 0xff)
#define signal_transfer_characteristic ((cur_vd_signal_type >> 8) & 0xff)
#define signal_hlg_plus ((cur_vd_ext_signal_type >> 3) & 1)
enum vpp_matrix_csc_e get_csc_type(void)
{
	enum vpp_matrix_csc_e csc_type = VPP_MATRIX_NULL;

	if (signal_color_primaries == 1 &&
	    signal_transfer_characteristic < 14) {
		if (signal_range == 0)
			csc_type = VPP_MATRIX_YUV709_RGB;
		else
			csc_type = VPP_MATRIX_YUV709F_RGB;
	} else if ((signal_color_primaries == 3) &&
		   (signal_transfer_characteristic < 14)) {
		if (signal_range == 0)
			csc_type = VPP_MATRIX_YUV601_RGB;
		else
			csc_type = VPP_MATRIX_YUV601F_RGB;
	} else if ((signal_color_primaries == 9) ||
		   (signal_transfer_characteristic >= 14)) {
		if (signal_transfer_characteristic == 16) {
			if (signal_cuva) {
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA;
			/* smpte st-2084 */
			} else {
				if (signal_color_primaries != 9)
					pr_csc(1, "\tWARNING: non-standard HDR!!!\n");
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			}
		} else if (signal_transfer_characteristic == 18) {
			/* bt2020-10 */
			if (signal_cuva)
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA;
			else
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
		} else if (signal_transfer_characteristic == 15) {
			/* bt2020-12 */
			pr_csc(1, "\tWARNING: bt2020-12 HDR!!!\n");
			if (signal_range == 0)
				csc_type = VPP_MATRIX_YUV709_RGB;
			else
				csc_type = VPP_MATRIX_YUV709F_RGB;
		} else if (signal_transfer_characteristic == 0x30) {
			if (signal_color_primaries == 9) {
				/* pr_csc(1, "\tHDR10+!!!\n"); */
				csc_type =
					VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC;
				if (!is_hdr10plus_enable()) {
					csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
					pr_csc(1,
						"[%s] system not support hdr10+, treat as hdr10\n",
						__func__);
				}
			} else {
				pr_csc(1,
				       "\tWARNING: non-standard HDR10+!!!\n");
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			}
		} else if (signal_transfer_characteristic == 14) {
			if (signal_color_primaries == 9) {
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			} else {
				if (signal_range == 0)
					csc_type = VPP_MATRIX_YUV709_RGB;
				else
					csc_type = VPP_MATRIX_YUV709F_RGB;
			}
		} else if (signal_color_primaries == 9 &&
			signal_transfer_characteristic == 1) {
			csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_SDR;
			pr_csc(1, "\tWARNING: SDR2020!!!\n");
		} else {
			/* unknown transfer characteristic */
			pr_csc(1, "\tWARNING: unknown HDR!!!\n");
			if (signal_range == 0)
				csc_type = VPP_MATRIX_YUV709_RGB;
			else
				csc_type = VPP_MATRIX_YUV709F_RGB;
		}
	} else {
		if (signal_format == 0)
			pr_csc(1, "\tWARNING: unknown colour space!!!\n");
		if (signal_range == 0)
			csc_type = VPP_MATRIX_YUV601_RGB;
		else
			csc_type = VPP_MATRIX_YUV601F_RGB;
	}
	return csc_type;
}

static uint cur_vd_ext_signal_type;
unsigned int get_cur_vd_ext_signal_type(enum vd_path_e vd_path)
{
	cur_vd_ext_signal_type = cur_ext_signal_type[vd_path];
	return cur_vd_ext_signal_type;
}

#define signal_colorimetry ((cur_vd_ext_signal_type >> 8) & 0xf)
#define signal_ext_colorimetry ((cur_vd_ext_signal_type >> 12) & 0xf)

enum vpp_matrix_ext_csc_e get_ext_csc_type(void)
{
	enum vpp_matrix_ext_csc_e csc_type = VPP_MATRIX_EXT_NULL;

	if (signal_colorimetry > 0 && signal_colorimetry <= 2) {
		if (signal_colorimetry == 1)
			csc_type = VPP_MATRIX_SMPTE_ST_170;
		else
			csc_type = VPP_MATRIX_BT_709;
	} else {
		if (signal_ext_colorimetry == 0)
			csc_type = VPP_MATRIX_XVYCC_601;
		else if (signal_ext_colorimetry == 1)
			csc_type = VPP_MATRIX_XVYCC_709;
		else if (signal_ext_colorimetry == 2)
			csc_type = VPP_MATRIX_SYCC_601;
		else if (signal_ext_colorimetry == 3)
			csc_type = VPP_MATRIX_OPYCC_601;
		else if (signal_ext_colorimetry == 4)
			csc_type  = VPP_MATRIX_OP_RGB;
		else if (signal_ext_colorimetry == 5)
			csc_type = VPP_MATRIX_BT_2020_YCC;
		else if (signal_ext_colorimetry == 6)
			csc_type = VPP_MATRIX_BT_2020_RGBORYCC;
		else if (signal_ext_colorimetry == 10)
			csc_type = VPP_MATRIX_SMPTE_ST_2113_P3D65RGB;
		else if (signal_ext_colorimetry == 11)
			csc_type = VPP_MATRIX_SMPTE_ST_2113_P3DCIRGB;
		else if (signal_ext_colorimetry == 12)
			csc_type = VPP_MATRIX_BT_2100;
	}

	return csc_type;
}

/*hdr10: return 0;  hlg: return 1*/
#define HLG_FLAG 0x1
static int get_hdr_type(void)
{
	int change_flag = 0;

	if (signal_transfer_characteristic == 18 ||
		signal_transfer_characteristic == 14)
		change_flag |= HLG_FLAG;

	return change_flag;
}

enum hdr_type_e get_hdr_source_type(void)
{
	enum hdr_type_e hdr_type;

	if ((signal_transfer_characteristic == 18 ||
		signal_transfer_characteristic == 14) &&
	    signal_color_primaries == 9) {
		hdr_source_type =
			signal_cuva ? CUVA_HLG_SOURCE : HLG_SOURCE;
	} else if (signal_transfer_characteristic == 0x30 &&
		 signal_color_primaries == 9) {
		hdr_source_type =
			signal_hlg_plus ? HLGPLUS_SOURCE : HDR10PLUS_SOURCE;
	} else if (signal_transfer_characteristic == 16) {
		if (signal_color_primaries == 9)
			hdr_source_type =
				signal_cuva ? CUVA_HDR_SOURCE : HDR10_SOURCE;
		else
			hdr_source_type =
				signal_cuva ? CUVA_HDR_SOURCE : HDR10_709_SOURCE;
	} else {
		hdr_source_type = SDR_SOURCE;
	}

	hdr_type = hdr_source_type;

	return hdr_type;
}

enum color_primary_e get_color_primary(void)
{
	enum color_primary_e color_pri = VPP_COLOR_PRI_NULL;
	enum src_primary_type_e src_primary;
	int signal_cp = 0;

	src_primary = get_src_primary_type();

	if (src_primary == SRC_PRIMARY_BT2020) {
		color_pri = VPP_COLOR_PRI_BT2020;
	} else if (src_primary == SRC_PRIMARY_P3) {
		color_pri = VPP_COLOR_PRI_P3;
	} else if (src_primary == SRC_PRIMARY_ADOBE_RGB) {
		color_pri = VPP_COLOR_PRI_ADOBE_RGB;
	} else {
		if (!dpss_mode)
			signal_cp = (cur_signal_type[VD1_PATH] >> 16) & 0xff;
		else
			signal_cp = (cur_signal_type_dpss >> 16) & 0xff;

		if (signal_cp == 3)
			color_pri = VPP_COLOR_PRI_BT601;
		else
			color_pri = VPP_COLOR_PRI_BT709;
	}

	return color_pri;
}

static void cal_out_curve(uint panel_luma)
{
	int index;

	if (panel_luma == 0)
		return;

	if (panel_luma <= 500) {
		if (panel_luma < 250)
			panel_luma = 250;
		index = (panel_luma - 250) / 20;
	} else {
		if (panel_luma > 1000)
			panel_luma = 1000;
		index = ((500 - 260) / 20) + (panel_luma - 500) / 100;
	}
	memcpy(eotf_33_2084_mapping,
	       eotf_33_2084_table[index], sizeof(int) * EOTF_LUT_SIZE);
	memcpy(oetf_289_gamma22_mapping,
	       oetf_289_gamma22_table[index],
	       sizeof(int) * VIDEO_OETF_LUT_SIZE);
}

static void mtx_dot_mul(s64 (*a)[3], s64 (*b)[3],
			s64 (*out)[3], s32 norm)
{
	int i, j;
	s64 tmp;

	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++) {
			tmp = a[i][j] * b[i][j] + (norm >> 1);
			out[i][j] = div64_s64(tmp, norm);
		}
}

static void mtx_mul(s64 (*a)[3], s64 *b, s64 *out, s32 norm)
{
	int j, k;
	s64 tmp;

	for (j = 0; j < 3; j++) {
		out[j] = 0;
		for (k = 0; k < 3; k++)
			out[j] += a[k][j] * b[k];
		tmp = out[j] + (norm >> 1);
		out[j] = div64_s64(tmp, norm);
	}
}

static void mtx_mul_mtx(s64 (*a)[3], s64 (*b)[3],
			s64 (*out)[3], s32 norm)
{
	int i, j, k;
	s64 tmp;

	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++) {
			out[i][j] = 0;
			for (k = 0; k < 3; k++)
				out[i][j] += a[k][j] * b[i][k];
			tmp = out[i][j] + (norm >> 1);
			out[i][j] = div64_s64(tmp, norm);
		}
}

static void inverse_3x3(s64 (*in)[3], s64 (*out)[3],
			s32 norm, s32 obl)
{
	int i, j;
	s64 determinant = 0;
	s64 tmp;

	for (i = 0; i < 3; i++)
		determinant +=
			in[0][i] * (in[1][(i + 1) % 3] * in[2][(i + 2) % 3]
			- in[1][(i + 2) % 3] * in[2][(i + 1) % 3]);
	determinant = (determinant + 1) >> 1;

	for (i = 0; i < 3; i++) {
		for (j = 0; j < 3; j++) {
			out[j][i] = (in[(i + 1) % 3][(j + 1) % 3]
				* in[(i + 2) % 3][(j + 2) % 3]);
			out[j][i] -= (in[(i + 1) % 3][(j + 2) % 3]
				* in[(i + 2) % 3][(j + 1) % 3]);
			out[j][i] = (out[j][i] * norm) << (obl - 1);
			tmp = out[j][i] + (determinant >> 1);
			out[j][i] = div64_s64(tmp, determinant);
		}
	}
}

static void calc_T(s64 (*prmy)[2], s64 (*tout)[3],
		   s32 norm, s32 obl)
{
	int i, j;
	s64 z[4];
	s64 A[3][3];
	s64 B[3];
	s64 C[3];
	s64 D[3][3];
	s64 E[3][3];
	s64 tmp;

	for (i = 0; i < 4; i++)
		z[i] = norm - prmy[i][0] - prmy[i][1];

	for (i = 0; i < 3; i++) {
		for (j = 0; j < 2; j++)
			A[i][j] = prmy[i][j];
		A[i][2] = z[i];
	}
	tmp = norm * prmy[3][0] * 2;
	tmp = div64_s64(tmp, prmy[3][1]);
	B[0] = (tmp + 1) >> 1;
	B[1] = norm;
	tmp = norm * z[3] * 2;
	tmp = div64_s64(tmp, prmy[3][1]);
	B[2] = (tmp + 1) >> 1;
	inverse_3x3(A, D, norm, obl);
	mtx_mul(D, B, C, norm);
	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++)
			E[i][j] = C[i];
	mtx_dot_mul(A, E, tout, norm);
}

static void gamut_mtx(s64 (*src_prmy)[2], s64 (*dst_prmy)[2],
		      s64 (*tout)[3], s32 norm, s32 obl)
{
	s64 tsrc[3][3];
	s64 tdst[3][3];
	s64 out[3][3];

	calc_T(src_prmy, tsrc, norm, obl);
	calc_T(dst_prmy, tdst, norm, obl);
	inverse_3x3(tdst, out, 1 << obl, obl);
	mtx_mul_mtx(out, tsrc, tout, 1 << obl);
}

static void apply_scale_factor(s64 (*in)[3], s32 *rs)
{
	int i, j;
	s32 right_shift;

	if (display_scale_factor > 2 * 2048)
		right_shift = -2;
	else if (display_scale_factor > 2048)
		right_shift = -1;
	else
		right_shift = 0;
	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++) {
			in[i][j] *= display_scale_factor;
			in[i][j] >>= 11 - right_shift;
		}
	right_shift += 1;
	if (right_shift < 0)
		*rs = 8 + right_shift;
	else
		*rs = right_shift;
}

static void N2C(s64 (*in)[3], s32 ibl, s32 obl)
{
	int i, j;

	for (i = 0; i < 3; i++)
		for (j = 0; j < 3; j++) {
			in[i][j] =
				(in[i][j] + ((s64)1 << (ibl - 12))) >> (ibl - 11);
			if (in[i][j] < 0)
				in[i][j] += (s64)1 << obl;
		}
}

static void cal_mtx_seting(s64 (*in)[3],
			   s32 ibl, s32 obl,
			   struct matrix_s *m)
{
	int i, j;
	s32 right_shift;

	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB) {
		apply_scale_factor(in, &right_shift);
		m->right_shift = right_shift;
	}
	N2C(in, ibl, obl);
	pr_csc(1, "\tHDR color convert matrix:\n");
	for (i = 0; i < 3; i++) {
		m->pre_offset[i] = 0;
		for (j = 0; j < 3; j++)
			m->matrix[i][j] = in[j][i];
		m->offset[i] = 0;
		pr_csc(1, "\t\t%04x %04x %04x\n",
		       (int)(m->matrix[i][0] & 0xffff),
		       (int)(m->matrix[i][1] & 0xffff),
		       (int)(m->matrix[i][2] & 0xffff));
	}
}

static int check_primaries(uint (*p)[3][2],/* src primaries and white point */
			   uint (*w)[2],
			   /* dst display info from vinfo */
			   const struct vinfo_s *v,
			   /* prepare src and dst color info array */
			   s64 (*si)[4][2], s64 (*di)[4][2])
{
	int i, j;
	/* always calculate to apply scale factor */
	int need_calculate_mtx = 1;
	const struct master_display_info_s *d;

	/* check and copy primaries */
	if (hdr_flag & 1) {
		if (((*p)[0][1] > (*p)[1][1]) &&
		    ((*p)[0][1] > (*p)[2][1]) &&
		    ((*p)[2][0] > (*p)[0][0]) &&
		    ((*p)[2][0] > (*p)[1][0])) {
			/* reasonable g,b,r */
			for (i = 0; i < 3; i++)
				for (j = 0; j < 2; j++) {
					(*si)[i][j] = (*p)[(i + 2) % 3][j];
				if ((*si)[i][j] !=
				    bt2020_primaries[(i + 2) % 3][j])
					need_calculate_mtx = 1;
				}
		} else if (((*p)[0][0] > (*p)[1][0]) &&
			   ((*p)[0][0] > (*p)[2][0]) &&
			   ((*p)[1][1] > (*p)[0][1]) &&
			   ((*p)[1][1] > (*p)[2][1])) {
			/* reasonable r,g,b */
			for (i = 0; i < 3; i++)
				for (j = 0; j < 2; j++) {
					(*si)[i][j] = (*p)[i][j];
					if ((*si)[i][j] !=
					    bt2020_primaries[(i + 2) % 3][j])
						need_calculate_mtx = 1;
				}
		} else {
			/* source not usable, use standard bt2020 */
			for (i = 0; i < 3; i++)
				for (j = 0; j < 2; j++)
					(*si)[i][j] =
						bt2020_primaries
						[(i + 2) % 3][j];
		}
		/* check white point */
		if (need_calculate_mtx == 1) {
			if (((*w)[0] > (*si)[2][0]) &&
			    ((*w)[0] < (*si)[0][0]) &&
			    ((*w)[1] > (*si)[2][1]) &&
			    ((*w)[1] < (*si)[1][1])) {
				for (i = 0; i < 2; i++)
					(*si)[3][i] = (*w)[i];
			} else {
				for (i = 0; i < 3; i++)
					for (j = 0; j < 2; j++)
						(*si)[i][j] =
					bt2020_primaries[(i + 2) % 3][j];

				for (i = 0; i < 2; i++)
					(*si)[3][i] = bt2020_white_point[i];
				/* need_calculate_mtx = 0; */
			}
		} else {
			if (((*w)[0] > (*si)[2][0]) &&
			    ((*w)[0] < (*si)[0][0]) &&
			    ((*w)[1] > (*si)[2][1]) &&
			    ((*w)[1] < (*si)[1][1])) {
				for (i = 0; i < 2; i++) {
					(*si)[3][i] = (*w)[i];
					if ((*si)[3][i] !=
					bt2020_white_point[i])
						need_calculate_mtx = 1;
				}
			} else {
				for (i = 0; i < 2; i++)
					(*si)[3][i] = bt2020_white_point[i];
			}
		}
	} else {
		/* use standard bt2020 */
		for (i = 0; i < 3; i++)
			for (j = 0; j < 2; j++)
				(*si)[i][j] = bt2020_primaries[(i + 2) % 3][j];
		for (i = 0; i < 2; i++)
			(*si)[3][i] = bt2020_white_point[i];
	}

	/* check display */
	if (v->master_display_info.present_flag && (hdr_flag & 2)) {
		d = &v->master_display_info;
		for (i = 0; i < 3; i++) {
			for (j = 0; j < 2; j++) {
				(*di)[i][j] = d->primaries[(i + 2) % 3][j];
				if ((*di)[i][j] !=
				    bt709_primaries[(i + 2) % 3][j])
					need_calculate_mtx = 1;
			}
		}
		for (i = 0; i < 2; i++) {
			(*di)[3][i] = d->white_point[i];
			if ((*di)[3][i] != bt709_white_point[i])
				need_calculate_mtx = 1;
		}
		if (vinfo_lcd_support())
			cal_out_curve(v->hdr_info.lumi_max);
	} else {
		for (i = 0; i < 3; i++) {
			for (j = 0; j < 2; j++)
				(*di)[i][j] = bt709_primaries[(i + 2) % 3][j];
		}
		for (i = 0; i < 2; i++)
			(*di)[3][i] = bt709_white_point[i];
	}
	return need_calculate_mtx;
}

enum vpp_matrix_csc_e prepare_customer_matrix(u32 (*s)[3][2],/* src prim */
					      /* source white point */
					      u32 (*w)[2],
					      /* vinfo carry display prim */
					      const struct vinfo_s *v,
					      struct matrix_s *m,
					      bool inverse_flag)
{
	s64 prmy_src[4][2];
	s64 prmy_dst[4][2];
	s64 out[3][3];
	int ret = VPP_MATRIX_BT2020YUV_BT2020RGB;
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	int i, j;

	if (customer_matrix_en &&
		get_cpu_type() <= MESON_CPU_MAJOR_ID_GXTVBB) {
		for (i = 0; i < 3; i++) {
			m->pre_offset[i] = customer_matrix_param[i];
			for (j = 0; j < 3; j++)
				m->matrix[i][j] = customer_matrix_param[3 + i * 3 + j];
			m->offset[i] =
				customer_matrix_param[12 + i];
		}

		m->right_shift = customer_matrix_param[15];
		ret = VPP_MATRIX_BT2020RGB_CUSRGB;

		return ret;
	}
#endif

	if (inverse_flag) {
		if (check_primaries(s, w, v, &prmy_src, &prmy_dst)) {
			gamut_mtx(prmy_dst, prmy_src, out, INORM, BL);
			cal_mtx_seting(out, BL, 13, m);
		}
	} else {
		if (check_primaries(s, w, v, &prmy_src, &prmy_dst)) {
			gamut_mtx(prmy_src, prmy_dst, out, INORM, BL);
			cal_mtx_seting(out, BL, 13, m);
		}
	}

	ret = VPP_MATRIX_BT2020RGB_CUSRGB;

	return ret;
}

/* Max luminance lookup table for contrast */
static const int maxluma_thrd[5] = {512, 1024, 2048, 4096, 8192};
static int calculate_contrast_adj(int max_lumin)
{
	int k;
	int left, right, norm, alph;
	int ratio, target_contrast;

	if (max_lumin < maxluma_thrd[0])
		k = 0;
	else if (max_lumin < maxluma_thrd[1])
		k = 1;
	else if (max_lumin < maxluma_thrd[2])
		k = 2;
	else if (max_lumin < maxluma_thrd[3])
		k = 3;
	else if (max_lumin < maxluma_thrd[4])
		k = 4;
	else
		k = 5;

	if (k == 0) {
		ratio = extra_con_lut[0];
	} else if (k == 5) {
		ratio = extra_con_lut[4];
	} else {
		left = extra_con_lut[k - 1];
		right = extra_con_lut[k];
		norm = maxluma_thrd[k] - maxluma_thrd[k - 1];
		alph = max_lumin - maxluma_thrd[k - 1];
		ratio = left + (alph * (right - left) + (norm >> 1)) / norm;
	}
	target_contrast = ((vd1_contrast + 1024) * ratio + 64) >> 7;
	target_contrast = clip(target_contrast, 0, 2047);
	target_contrast -= 1024;
	return target_contrast - vd1_contrast;
}

static void amvecm_cp_hdr_info(struct master_display_info_s *hdr_data,
			       struct vframe_master_display_colour_s *p)
{
	int i, j;

	if (customer_hdmi_display_en) {
		hdr_data->features =
			  (1 << 29)	/* video available */
			| (5 << 26)	/* unspecified */
			| (0 << 25)	/* limit */
			| (1 << 24)	/* color available */
			| (customer_hdmi_display_param[0] << 16) /* bt2020 */
			| (customer_hdmi_display_param[1] << 8)	/* 2084 */
			| (10 << 0);	/* bt2020c */
		memcpy(hdr_data->primaries,
		       &customer_hdmi_display_param[2],
		       sizeof(u32) * 6);
		memcpy(hdr_data->white_point,
		       &customer_hdmi_display_param[8],
		       sizeof(u32) * 2);
		hdr_data->luminance[0] =
				customer_hdmi_display_param[10];
		hdr_data->luminance[1] =
				customer_hdmi_display_param[11];
		hdr_data->max_content =
				customer_hdmi_display_param[12];
		hdr_data->max_frame_average =
				customer_hdmi_display_param[13];
	} else if ((((hdr_data->features >> 16) & 0xff) == 9) ||
		   ((((hdr_data->features >> 8) & 0xff) >= 14) &&
		   (((hdr_data->features >> 8) & 0xff) <= 18))) {
		if (p->present_flag & 1) {
			memcpy(hdr_data->primaries,
			       p->primaries,
			       sizeof(u32) * 6);
			memcpy(hdr_data->white_point,
			       p->white_point,
			       sizeof(u32) * 2);
			hdr_data->luminance[0] = p->luminance[0];
			hdr_data->luminance[1] = p->luminance[1];
			if (p->content_light_level.present_flag == 1) {
				hdr_data->max_content =
					p->content_light_level.max_content;
				hdr_data->max_frame_average =
					p->content_light_level.max_pic_average;
			} else {
				hdr_data->max_content = 0;
				hdr_data->max_frame_average = 0;
			}
		} else {
			for (i = 0; i < 3; i++)
				for (j = 0; j < 2; j++)
					hdr_data->primaries[i][j] =
							bt2020_primaries[i][j];
			hdr_data->white_point[0] = bt709_white_point[0];
			hdr_data->white_point[1] = bt709_white_point[1];
			/* default luminance */
			hdr_data->luminance[0] = 1000 * 10000;
			hdr_data->luminance[1] = 50;

			/* content_light_level */
			hdr_data->max_content = 0;
			hdr_data->max_frame_average = 0;
		}
		hdr_data->luminance[0] = hdr_data->luminance[0] / 10000;
		hdr_data->present_flag = 1;
	} else {
		memset(hdr_data->primaries, 0, sizeof(hdr_data->primaries));
	}
	/* hdr send information debug */
	memcpy(&dbg_hdr_send, hdr_data,
	       sizeof(struct master_display_info_s));
}

static void hdr_process_pq_enable(int enable)
{
	dnlp_en = enable;
	/*cm_en = enable;*/
}
static void vpp_lut_curve_set(enum vpp_lut_sel_e lut_sel,
			      struct vinfo_s *vinfo)
{
	unsigned int *ptable = NULL;

	if (lut_sel == VPP_LUT_EOTF) {
		/* eotf lut 2048 */
		if (!vinfo_lcd_support()) {
			if (video_lut_switch == 1)
				/*350nit alpha_low = 0.12; */
				ptable = eotf_33_2084_mapping_level1_box;
			else if (video_lut_switch == 2)
				/*800nit alpha_low = 0.12; */
				ptable = eotf_33_2084_mapping_level2_box;
			else if (video_lut_switch == 3)
				/*400nit alpha_low = 0.20; */
				ptable = eotf_33_2084_mapping_level3_box;
			else if (video_lut_switch == 4)
				/*450nit alpha_low = 0.12; */
				ptable = eotf_33_2084_mapping_level4_box;
			else
				/* eotf lut 2048 */
				/*600nit  alpha_low = 0.12;*/
				ptable = eotf_33_2084_mapping_box;
		} else {
			ptable = eotf_33_2084_mapping_box;
		}
	} else if (lut_sel == VPP_LUT_OETF) {
		/* oetf lut bypass */
		if (!vinfo_lcd_support()) {
			if (video_lut_switch == 1)
				ptable = oetf_289_gamma22_mapping_level1_box;
			else if (video_lut_switch == 2)
				ptable = oetf_289_gamma22_mapping_level2_box;
			else if (video_lut_switch == 3)
				ptable = oetf_289_gamma22_mapping_level3_box;
			else if (video_lut_switch == 4)
				ptable = oetf_289_gamma22_mapping_level4_box;
			else
				ptable = oetf_289_gamma22_mapping_box;
				/* oetf lut bypass */
		} else {
			ptable = oetf_289_gamma22_mapping;
		}
	}

	if (lut_sel == VPP_LUT_EOTF ||
	    lut_sel == VPP_LUT_OETF)
		set_vpp_lut(lut_sel,
			    ptable,
			    ptable,
			    ptable,
			    CSC_ON);
}

static int hdr_process(enum vpp_matrix_csc_e csc_type,
		       struct vinfo_s *vinfo,
		       struct vframe_master_display_colour_s *master_info,
		       enum vd_path_e vd_path,
		       enum hdr_type_e *source_type,
		       enum vpp_index_e vpp_index)
{
	int need_adjust_contrast_saturation = 0;
	int max_lumin = 10000;
	int s5_silce_mode = get_s5_slice_mode();
	struct matrix_s m = {
		{0, 0, 0},
		{
			{0x0d49, 0x1b4d, 0x1f6b},
			{0x1f01, 0x0910, 0x1fef},
			{0x1fdb, 0x1f32, 0x08f3},
		},
		{0, 0, 0},
		1
	};
	struct matrix_s osd_m = {
		{0, 0, 0},
		{
			{0x505, 0x2A2, 0x059},
			{0x08E, 0x75B, 0x017},
			{0x022, 0x0B4, 0x72A},
		},
		{0, 0, 0},
		1
	};
	int mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(1.6607056 / 2),
		EOTF_COEFF_NORM(-0.5877533 / 2),
		EOTF_COEFF_NORM(-0.0729065 / 2),
		EOTF_COEFF_NORM(-0.1245575 / 2),
		EOTF_COEFF_NORM(1.1329346 / 2),
		EOTF_COEFF_NORM(-0.0083771 / 2),
		EOTF_COEFF_NORM(-0.0181122 / 2),
		EOTF_COEFF_NORM(-0.1005249 / 2),
		EOTF_COEFF_NORM(1.1186371 / 2),
		EOTF_COEFF_RIGHTSHIFT,
	};
	int osd_mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(0.627441),
		EOTF_COEFF_NORM(0.329285),
		EOTF_COEFF_NORM(0.043274),
		EOTF_COEFF_NORM(0.069092),
		EOTF_COEFF_NORM(0.919556),
		EOTF_COEFF_NORM(0.011322),
		EOTF_COEFF_NORM(0.016418),
		EOTF_COEFF_NORM(0.088058),
		EOTF_COEFF_NORM(0.895554),
		EOTF_COEFF_RIGHTSHIFT
	};
	int i, j;

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
		gamut_convert_process(vinfo, source_type, vd_path, &m, 8, DEST_NONE);
		eo_clip_proc(master_info, 0);
		hdr_func(OSD1_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD2_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD3_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		if (vd_path == VD1_PATH) {
			if (s5_silce_mode == VD1_1SLICE) {
				hdr_func(VD1_HDR, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
			} else if (s5_silce_mode == VD1_2SLICE) {
				hdr_func(VD1_HDR, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE1, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
			} else if (s5_silce_mode == VD1_4SLICE) {
				hdr_func(VD1_HDR, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE1, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE2, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE3, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
			}
		} else if (vd_path == VD2_PATH) {
			hdr_func(VD2_HDR, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
		} else if (vd_path == VD3_PATH) {
			hdr_func(VD3_HDR, HDR_SDR | hdr_ex, vinfo, &m, vpp_index);
		}
		return need_adjust_contrast_saturation;
	}

	if (master_info->present_flag & 1) {
		pr_csc(1, "\tMaster_display_colour available. csc_type=%d\n", csc_type);
		print_primaries_info(master_info);
		/* for VIDEO */
		csc_type =
			prepare_customer_matrix(&master_info->primaries,
						&master_info->white_point,
						vinfo, &m, 0);
		/* for OSD */
		if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB)
			prepare_customer_matrix(&bt2020_primaries,
						&bt2020_white_point,
						vinfo, &osd_m, 1);
		need_adjust_contrast_saturation |= 1;
	} else {
		/* use bt2020 primaries */
		pr_csc(1, "\tNo master_display_colour.\n");
		/* for VIDEO */
		csc_type =
			prepare_customer_matrix(&bt2020_primaries,
						&bt2020_white_point,
						vinfo, &m, 0);
		/* for OSD */
		if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB)
			prepare_customer_matrix(&bt2020_primaries,
						&bt2020_white_point,
						vinfo, &osd_m, 1);
	}

	/************** OSD ***************/
	/*vpp matrix mux read*/
	vpp_set_mtx_en_read();
	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB &&
	    (csc_en & 0x2)) {
		/* RGB to YUV */
		/* not using old RGB2YUV convert HW */
		/* use new 10bit OSD convert matrix */
		/* WRITE_VPP_REG_BITS */
		/*(VIU_OSD1_BLK0_CFG_W0,0, 7, 1); */

		/* eotf lut 709 */
		if (is_hdr_cfg_osd_100() == 1) {
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    osd_eotf_33_709_mapping_100, /* R */
				    osd_eotf_33_709_mapping_100, /* G */
				    osd_eotf_33_709_mapping_100, /* B */
				    CSC_ON);
		} else if (is_hdr_cfg_osd_100() == 2) {
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    osd_eotf_33_709_mapping_290, /* R */
				    osd_eotf_33_709_mapping_290, /* G */
				    osd_eotf_33_709_mapping_290, /* B */
				    CSC_ON);
		} else if (is_hdr_cfg_osd_100() == 3) {
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    osd_eotf_33_709_mapping_330, /* R */
				    osd_eotf_33_709_mapping_330, /* G */
				    osd_eotf_33_709_mapping_330, /* B */
				    CSC_ON);
		} else {
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    osd_eotf_33_709_mapping, /* R */
				    osd_eotf_33_709_mapping, /* G */
				    osd_eotf_33_709_mapping, /* B */
				    CSC_ON);
		}
		/* eotf matrix 709->2020 */
		osd_mtx[EOTF_COEFF_SIZE - 1] = osd_m.right_shift;
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++) {
				if (osd_m.matrix[i][j] & 0x1000)
					osd_mtx[i * 3 + j] =
					-(((~osd_m.matrix[i][j]) & 0xfff) + 1);
				else
					osd_mtx[i * 3 + j] = osd_m.matrix[i][j];
			}
		set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
			       osd_mtx,
			       CSC_ON);

		/* oetf lut 2084 */
		if (is_hdr_cfg_osd_100() == 1) {
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    osd_oetf_41_2084_mapping_100, /* R */
				    osd_oetf_41_2084_mapping_100, /* G */
				    osd_oetf_41_2084_mapping_100, /* B */
				    CSC_ON);
		} else if (is_hdr_cfg_osd_100() == 2) {
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    osd_oetf_41_2084_mapping_290, /* R */
				    osd_oetf_41_2084_mapping_290, /* G */
				    osd_oetf_41_2084_mapping_290, /* B */
				    CSC_ON);
		} else if (is_hdr_cfg_osd_100() == 3) {
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    osd_oetf_41_2084_mapping_330, /* R */
				    osd_oetf_41_2084_mapping_330, /* G */
				    osd_oetf_41_2084_mapping_330, /* B */
				    CSC_ON);
		} else {
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    osd_oetf_41_2084_mapping, /* R */
				    osd_oetf_41_2084_mapping, /* G */
				    osd_oetf_41_2084_mapping, /* B */
				    CSC_ON);
		}
		/* osd matrix RGB2020 to YUV2020 limit */
		set_vpp_matrix(VPP_MATRIX_OSD,
			       RGB2020_to_YUV2020l_coeff,
			       CSC_ON);
	}
	/************** VIDEO **************/
	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB &&
	    (csc_en & 0x4)) {
		/* vd1 matrix bypass */
		set_vpp_matrix(VPP_MATRIX_VD1,
			       bypass_coeff,
			       CSC_OFF);

		/*INV LUT*/
		set_vpp_lut(VPP_LUT_INV_EOTF,
			    NULL,
			    NULL,
			    NULL,
			    CSC_OFF);

		/* post matrix YUV2020 to RGB2020 */
		set_vpp_matrix(VPP_MATRIX_POST,
			       YUV2020l_to_RGB2020_coeff,
			       CSC_ON);

		/* eotf lut 2048 */
		vpp_lut_curve_set(VPP_LUT_EOTF, vinfo);

		need_adjust_contrast_saturation = 0;
		saturation_offset =	0;
		if (hdr_flag & 8) {
			need_adjust_contrast_saturation |= 2;
			saturation_offset =	extra_sat_lut[0];
		}
		if (master_info->present_flag & 1) {
			max_lumin = master_info->luminance[0]
				/ 10000;
			if (max_lumin <= 1200 && max_lumin > 0) {
				if (hdr_flag & 4)
					need_adjust_contrast_saturation |= 1;
				if (hdr_flag & 8)
					saturation_offset =
						extra_sat_lut[1];
			}
		}
		/* eotf matrix RGB2020 to RGB709 */
		mtx[EOTF_COEFF_SIZE - 1] = m.right_shift;
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++) {
				if (m.matrix[i][j] & 0x1000)
					mtx[i * 3 + j] =
					-(((~m.matrix[i][j]) & 0xfff) + 1);
				else
					mtx[i * 3 + j] = m.matrix[i][j];
			}

		set_vpp_matrix(VPP_MATRIX_EOTF,
			       mtx,
			       CSC_ON);

		vpp_lut_curve_set(VPP_LUT_OETF, vinfo);

		/* xvyccc matrix3: bypass */
		if (!(vinfo->mode == VMODE_LCD || vinfo->mode == VMODE_eDP ||
			vinfo->mode == VMODE_DUMMY_ENCP))
			set_vpp_matrix(VPP_MATRIX_XVYCC,
				       RGB709_to_YUV709l_coeff,
				       CSC_ON);
	}
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	if (get_cpu_type() <= MESON_CPU_MAJOR_ID_GXTVBB) {
		/* turn vd1 matrix on */
		vpp_set_matrix(VPP_MATRIX_VD1, CSC_ON,
			       csc_type, NULL);
		/* turn post matrix on */
		vpp_set_matrix(VPP_MATRIX_POST, CSC_ON,
			       csc_type, &m);
		/* xvycc lut on */
		load_knee_lut(CSC_ON);

		vecm_latch_flag |= FLAG_VADJ1_BRI;
		hdr_process_pq_enable(0);
		/* if GXTVBB HDMI output(YUV) case */
		/* xvyccc matrix3: RGB to YUV */
		/* other cases */
		/* xvyccc matrix3: bypass */
		if (!vinfo_lcd_support() &&
		    get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB)
			vpp_set_matrix3(CSC_ON, VPP_MATRIX_RGB_YUV709);
		else
			vpp_set_matrix3(CSC_OFF, VPP_MATRIX_NULL);
	}
#endif
	/*vpp matrix mux write*/
	vpp_set_mtx_en_write();
	return need_adjust_contrast_saturation;
}

static int hdr10p_process(enum vpp_matrix_csc_e csc_type,
			  struct vinfo_s *vinfo,
			  struct vframe_master_display_colour_s *master_info,
			  enum vd_path_e vd_path,
			  enum hdr_type_e *source_type,
			  enum vpp_index_e vpp_index)
{
	struct matrix_s m = {
		{0, 0, 0},
		{
			{0x0d49, 0x1b4d, 0x1f6b},
			{0x1f01, 0x0910, 0x1fef},
			{0x1fdb, 0x1f32, 0x08f3},
		},
		{0, 0, 0},
		1
	};
	int s5_silce_mode = get_s5_slice_mode();

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
		gamut_convert_process(vinfo, source_type, vd_path, &m, 8, DEST_NONE);
		hdr_func(OSD1_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD2_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD3_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		if (vd_path == VD1_PATH) {
			if (s5_silce_mode == VD1_1SLICE) {
				hdr10p_func(VD1_HDR, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
			} else if (s5_silce_mode == VD1_2SLICE) {
				hdr10p_func(VD1_HDR, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
				hdr10p_func(S5_VD1_SLICE1, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
			} else if (s5_silce_mode == VD1_4SLICE) {
				hdr10p_func(VD1_HDR, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
				hdr10p_func(S5_VD1_SLICE1, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
				hdr10p_func(S5_VD1_SLICE2, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
				hdr10p_func(S5_VD1_SLICE3, HDR10P_SDR | hdr_ex, vinfo,
					&m, vpp_index);
			}
		} else if (vd_path == VD2_PATH) {
			hdr10p_func(VD2_HDR, HDR10P_SDR | hdr_ex, vinfo, &m, vpp_index);
		} else if (vd_path == VD3_PATH) {
			hdr10p_func(VD3_HDR, HDR10P_SDR | hdr_ex, vinfo, &m, vpp_index);
		}
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	} else {
		hdr_process(csc_type, vinfo, master_info, vd_path,
			    source_type, vpp_index);
#endif
	}

	return 0;
}

static int hlg_process(enum vpp_matrix_csc_e csc_type,
		       struct vinfo_s *vinfo,
		       struct vframe_master_display_colour_s *master_info,
		       enum vd_path_e vd_path,
		       enum hdr_type_e *source_type,
		       enum vpp_index_e vpp_index)
{
	int need_adjust_contrast_saturation = 0;
	int max_lumin = 10000;
	struct matrix_s m = {
		{0, 0, 0},
		{
			{0x0d49, 0x1b4d, 0x1f6b},
			{0x1f01, 0x0910, 0x1fef},
			{0x1fdb, 0x1f32, 0x08f3},
		},
		{0, 0, 0},
		1
	};
	struct matrix_s osd_m = {
		{0, 0, 0},
		{
			{0x505, 0x2A2, 0x059},
			{0x08E, 0x75B, 0x017},
			{0x022, 0x0B4, 0x72A},
		},
		{0, 0, 0},
		1
	};
	int mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(1.6607056 / 2),
		EOTF_COEFF_NORM(-0.5877533 / 2),
		EOTF_COEFF_NORM(-0.0729065 / 2),
		EOTF_COEFF_NORM(-0.1245575 / 2),
		EOTF_COEFF_NORM(1.1329346 / 2),
		EOTF_COEFF_NORM(-0.0083771 / 2),
		EOTF_COEFF_NORM(-0.0181122 / 2),
		EOTF_COEFF_NORM(-0.1005249 / 2),
		EOTF_COEFF_NORM(1.1186371 / 2),
		EOTF_COEFF_RIGHTSHIFT,
	};
	int osd_mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(0.627441),
		EOTF_COEFF_NORM(0.329285),
		EOTF_COEFF_NORM(0.043274),
		EOTF_COEFF_NORM(0.069092),
		EOTF_COEFF_NORM(0.919556),
		EOTF_COEFF_NORM(0.011322),
		EOTF_COEFF_NORM(0.016418),
		EOTF_COEFF_NORM(0.088058),
		EOTF_COEFF_NORM(0.895554),
		EOTF_COEFF_RIGHTSHIFT
	};
	int i, j;
	int s5_silce_mode = get_s5_slice_mode();

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
		gamut_convert_process(vinfo, source_type, vd_path, &m, 8, DEST_NONE);
		if (vd_path == VD1_PATH) {
			if (s5_silce_mode == VD1_1SLICE) {
				hdr_func(VD1_HDR, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
			} else if (s5_silce_mode == VD1_2SLICE) {
				hdr_func(VD1_HDR, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE1, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
			} else if (s5_silce_mode == VD1_4SLICE) {
				hdr_func(VD1_HDR, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE1, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE2, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
				hdr_func(S5_VD1_SLICE3, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
			}
		} else if (vd_path == VD2_PATH) {
			hdr_func(VD2_HDR, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
		} else if (vd_path == VD3_PATH) {
			hdr_func(VD3_HDR, HLG_SDR | hdr_ex, vinfo, &m, vpp_index);
		}
		hdr_func(OSD1_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD2_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD3_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		return need_adjust_contrast_saturation;
	}

	if (master_info->present_flag & 1) {
		pr_csc(1, "\tMaster_display_colour available. csc_type=%d\n", csc_type);
		print_primaries_info(master_info);
		/* for VIDEO */
		csc_type =
			prepare_customer_matrix(&master_info->primaries,
						&master_info->white_point,
						vinfo, &m, 0);
		/* for OSD */
		if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB)
			prepare_customer_matrix(&master_info->primaries,
						&master_info->white_point,
						vinfo, &osd_m, 1);
		need_adjust_contrast_saturation |= 1;
	} else {
		/* use bt2020 primaries */
		pr_csc(1, "\tNo master_display_colour.\n");
		/* for VIDEO */
		csc_type =
			prepare_customer_matrix(&bt2020_primaries,
						&bt2020_white_point,
						vinfo, &m, 0);
		/* for OSD */
		if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB)
			prepare_customer_matrix(&bt2020_primaries,
						&bt2020_white_point,
						vinfo, &osd_m, 1);
	}
	/*vpp matrix mux read*/
	vpp_set_mtx_en_read();
	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB &&
	    (csc_en & 0x2)) {
		/************** OSD ***************/
		/* RGB to YUV */
		/* not using old RGB2YUV convert HW */
		/* use new 10bit OSD convert matrix */
		/* WRITE_VPP_REG_BITS(VIU_OSD1_BLK0_CFG_W0, */
		/* 0, 7, 1); */
		/* eotf lut 709 */
		if (get_hdr_type() & HLG_FLAG)
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    osd_eotf_33_sdr2hlg_mapping, /* R */
				    osd_eotf_33_sdr2hlg_mapping, /* G */
				    osd_eotf_33_sdr2hlg_mapping, /* B */
				    CSC_ON);
		else
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    osd_eotf_33_709_mapping, /* R */
				    osd_eotf_33_709_mapping, /* G */
				    osd_eotf_33_709_mapping, /* B */
				    CSC_ON);

		/* eotf matrix 709->2020 */
		osd_mtx[EOTF_COEFF_SIZE - 1] = osd_m.right_shift;
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++) {
				if (osd_m.matrix[i][j] & 0x1000)
					osd_mtx[i * 3 + j] =
					-(((~osd_m.matrix[i][j]) & 0xfff) + 1);
				else
					osd_mtx[i * 3 + j] = osd_m.matrix[i][j];
			}
		set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
			       osd_mtx,
			       CSC_ON);

		/* oetf lut 2084 */
		if (get_hdr_type() & HLG_FLAG)
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    osd_oetf_41_sdr2hlg_mapping, /* R */
				    osd_oetf_41_sdr2hlg_mapping, /* G */
				    osd_oetf_41_sdr2hlg_mapping, /* B */
				    CSC_ON);
		else
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    osd_oetf_41_2084_mapping, /* R */
				    osd_oetf_41_2084_mapping, /* G */
				    osd_oetf_41_2084_mapping, /* B */
				    CSC_ON);

		/* osd matrix RGB2020 to YUV2020 limit */
		set_vpp_matrix(VPP_MATRIX_OSD,
			       RGB2020_to_YUV2020l_coeff,
			       CSC_ON);
	}
	/************** VIDEO **************/
	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB &&
	    (csc_en & 0x4)) {
		/* vd1 matrix bypass */
		set_vpp_matrix(VPP_MATRIX_VD1,
			       bypass_coeff,
			       CSC_OFF);

		/*eo oo oe*/
		set_vpp_lut(VPP_LUT_INV_EOTF,
			    NULL,
			    NULL,
			    NULL,
			    CSC_OFF);

		/* post matrix YUV2020 to RGB2020 */
		set_vpp_matrix(VPP_MATRIX_POST,
			       YUV2020l_to_RGB2020_coeff,
			       CSC_ON);

		/* eotf lut 2048 */
		set_vpp_lut(VPP_LUT_EOTF,
			    eotf_33_hlg_mapping, /* R */
			    eotf_33_hlg_mapping, /* G */
			    eotf_33_hlg_mapping, /* B */
			    CSC_ON);

		need_adjust_contrast_saturation = 0;
		saturation_offset = 0;
		if (hdr_flag & 8) {
			need_adjust_contrast_saturation |= 2;
			saturation_offset = extra_sat_lut[0];
		}
		if (master_info->present_flag & 1) {
			max_lumin = master_info->luminance[0] / 10000;
			if (max_lumin <= 1200 && max_lumin > 0) {
				if (hdr_flag & 4)
					need_adjust_contrast_saturation |= 1;
				if (hdr_flag & 8)
					saturation_offset =
						extra_sat_lut[1];
			}
		}
		/* eotf matrix RGB2020 to RGB709 */
		mtx[EOTF_COEFF_SIZE - 1] = m.right_shift;
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++) {
				if (m.matrix[i][j] & 0x1000)
					mtx[i * 3 + j] =
					-(((~m.matrix[i][j]) & 0xfff) + 1);
				else
					mtx[i * 3 + j] = m.matrix[i][j];
			}

		set_vpp_matrix(VPP_MATRIX_EOTF,
			       mtx,
			       CSC_ON);

		set_vpp_lut(VPP_LUT_OETF,
			    oetf_289_gamma22_mapping,
			    oetf_289_gamma22_mapping,
			    oetf_289_gamma22_mapping,
			    CSC_ON);

		/* xvyccc matrix3: bypass */
		if (!vinfo_lcd_support())
			set_vpp_matrix(VPP_MATRIX_XVYCC,
				       RGB709_to_YUV709l_coeff,
				       CSC_ON);
	}
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	if (get_cpu_type() <= MESON_CPU_MAJOR_ID_GXTVBB) {
		/* turn vd1 matrix on */
		vpp_set_matrix(VPP_MATRIX_VD1, CSC_ON,
			       csc_type, NULL);
		/* turn post matrix on */
		vpp_set_matrix(VPP_MATRIX_POST, CSC_ON,
			       csc_type, &m);
		/* xvycc lut on */
		load_knee_lut(CSC_ON);

		vecm_latch_flag |= FLAG_VADJ1_BRI;
		hdr_process_pq_enable(0);
		/* if GXTVBB HDMI output(YUV) case */
		/* xvyccc matrix3: RGB to YUV */
		/* other cases */
		/* xvyccc matrix3: bypass */
		if (!vinfo_lcd_support() &&
		    get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB)
			vpp_set_matrix3(CSC_ON, VPP_MATRIX_RGB_YUV709);
		else
			vpp_set_matrix3(CSC_OFF, VPP_MATRIX_NULL);
	}
#endif
	/*vpp matrix mux write*/
	vpp_set_mtx_en_write();
	return need_adjust_contrast_saturation;
}

static void bypass_hdr_process(enum vpp_matrix_csc_e csc_type,
			       struct vinfo_s *vinfo,
			       struct vframe_master_display_colour_s
			       *master_info,
			       enum vd_path_e vd_path,
			       enum hdr_type_e *source_type,
			       enum vpp_index_e vpp_index)
{
	struct matrix_s m = {
		{0, 0, 0},
		{
			{0x0400, 0x0, 0x0},
			{0x0, 0x0400, 0x0},
			{0x0, 0x0, 0x0400},
		},
		{0, 0, 0},
		1
	};
	struct matrix_s osd_m = {
		{0, 0, 0},
		{
			{0x505, 0x2A2, 0x059},
			{0x08E, 0x75B, 0x017},
			{0x022, 0x0B4, 0x72A},
		},
		{0, 0, 0},
		1
	};
	int osd_mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(0.627441),	EOTF_COEFF_NORM(0.329285),
		EOTF_COEFF_NORM(0.043274),
		EOTF_COEFF_NORM(0.069092),	EOTF_COEFF_NORM(0.919556),
		EOTF_COEFF_NORM(0.011322),
		EOTF_COEFF_NORM(0.016418),	EOTF_COEFF_NORM(0.088058),
		EOTF_COEFF_NORM(0.895554),
		EOTF_COEFF_RIGHTSHIFT
	};
	int i, j, p_sel;
	unsigned int *ptable;
	int *pmatrix;
	int s5_silce_mode = get_s5_slice_mode();

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
		if (gamut_conv_enable)
			gamut_convert_process(vinfo, source_type,
					      vd_path, &m, 10, DEST_NONE);
		p_sel = gamut_conv_enable ? SDR_GMT_CONVERT : HDR_BYPASS;
		p_sel |= hdr_ex;

		if (vd_path == VD1_PATH) {
			if (s5_silce_mode == VD1_1SLICE) {
				hdr_func(VD1_HDR,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
			} else if (s5_silce_mode == VD1_2SLICE) {
				hdr_func(VD1_HDR,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
				hdr_func(S5_VD1_SLICE1,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
			} else if (s5_silce_mode == VD1_4SLICE) {
				hdr_func(VD1_HDR,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
				hdr_func(S5_VD1_SLICE1,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
				hdr_func(S5_VD1_SLICE2,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
				hdr_func(S5_VD1_SLICE3,
					 p_sel,
					 vinfo,
					 gamut_conv_enable ? &m : NULL,
					 vpp_index);
			}
		}
		else if (vd_path == VD2_PATH)
			hdr_func(VD2_HDR,
				 p_sel,
				 vinfo,
				 gamut_conv_enable ? &m : NULL,
				 vpp_index);
		else if (vd_path == VD3_PATH)
			hdr_func(VD3_HDR,
				 p_sel,
				 vinfo,
				 gamut_conv_enable ? &m : NULL,
				 vpp_index);
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    ((sink_hdr_support(vinfo) & (HDR_SUPPORT | HLG_SUPPORT)) &&
		     !vinfo_lcd_support())) {
			if (get_hdr_type() & HLG_FLAG) {
				hdr_func(OSD1_HDR,
					 SDR_HLG | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(OSD2_HDR,
					 SDR_HLG | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(OSD3_HDR,
					 SDR_HLG | hdr_ex, vinfo, NULL, vpp_index);
			} else {
				hdr_func(OSD1_HDR,
					 SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(OSD2_HDR,
					 SDR_HLG | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(OSD3_HDR,
					 SDR_HLG | hdr_ex, vinfo, NULL, vpp_index);
			}
			pr_csc(1, "\t osd sdr->hdr/hlg\n");
		} else {
			hdr_func(OSD1_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
			hdr_func(OSD2_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
			hdr_func(OSD3_HDR, HDR_BYPASS | hdr_ex, vinfo, NULL, vpp_index);
		}
		return;
	}
	/*vpp matrix mux read*/
	vpp_set_mtx_en_read();
	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB) {
		/************** OSD ***************/
		/* RGB to YUV */
		/* not using old RGB2YUV convert HW */
		/* use new 10bit OSD convert matrix */
		/* WRITE_VPP_REG_BITS*/
		/*(VIU_OSD1_BLK0_CFG_W0,0, 7, 1);*/
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		     !vinfo_lcd_support())) {
			/* OSD convert to HDR to match HDR video */
			/* osd eotf lut 709 */
			if (get_hdr_type() & HLG_FLAG) {
				set_vpp_lut(VPP_LUT_OSD_EOTF,
					    osd_eotf_33_sdr2hlg_mapping, /* R */
					    osd_eotf_33_sdr2hlg_mapping, /* G */
					    osd_eotf_33_sdr2hlg_mapping, /* B */
					    CSC_ON);
			} else {
				if (is_hdr_cfg_osd_100() == 1) {
					ptable =
					osd_eotf_33_709_mapping_100;
					set_vpp_lut(VPP_LUT_OSD_EOTF,
						    ptable,
						    ptable,
						    ptable,
						    CSC_ON);
				} else if (is_hdr_cfg_osd_100() == 2) {
					ptable =
					osd_eotf_33_709_mapping_290;
					set_vpp_lut(VPP_LUT_OSD_EOTF,
						    ptable,
						    ptable,
						    ptable,
						    CSC_ON);
				} else if (is_hdr_cfg_osd_100() == 3) {
					ptable =
					osd_eotf_33_709_mapping_330;
					set_vpp_lut(VPP_LUT_OSD_EOTF,
						    ptable,
						    ptable,
						    ptable,
						    CSC_ON);
				} else {
					set_vpp_lut(VPP_LUT_OSD_EOTF,
						    osd_eotf_33_709_mapping,
						    osd_eotf_33_709_mapping,
						    osd_eotf_33_709_mapping,
						    CSC_ON);
				}
			}
			/* osd eotf matrix 709->2020 */
			if (master_info && (master_info->present_flag & 1)) {
				pr_csc(1,
				       "\tMaster_display_colour available.\n");
				print_primaries_info(master_info);
				prepare_customer_matrix(&bt2020_primaries,
							&bt2020_white_point,
							vinfo, &osd_m, 1);
			} else {
				pr_csc(1, "\tNo master_display_colour.\n");
				prepare_customer_matrix(&bt2020_primaries,
							&bt2020_white_point,
							vinfo, &osd_m, 1);
			}
			osd_mtx[EOTF_COEFF_SIZE - 1] = osd_m.right_shift;
			for (i = 0; i < 3; i++)
				for (j = 0; j < 3; j++) {
					if (osd_m.matrix[i][j] & 0x1000) {
						osd_mtx[i * 3 + j] =
						(~osd_m.matrix[i][j]) & 0xfff;
						osd_mtx[i * 3 + j] =
						-(1 + osd_mtx[i * 3 + j]);
					} else {
						osd_mtx[i * 3 + j] =
							osd_m.matrix[i][j];
					}
				}
			set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
				       osd_mtx,
				       CSC_ON);

			/* osd oetf lut 2084 */
			if (get_hdr_type() & HLG_FLAG) {
				set_vpp_lut(VPP_LUT_OSD_OETF,
					    osd_oetf_41_sdr2hlg_mapping,
					    osd_oetf_41_sdr2hlg_mapping,
					    osd_oetf_41_sdr2hlg_mapping,
					    CSC_ON);
			} else {
				if (is_hdr_cfg_osd_100() == 1) {
					ptable =
					osd_oetf_41_2084_mapping_100;
					set_vpp_lut(VPP_LUT_OSD_OETF,
						    ptable,
						    ptable,
						    ptable,
						    CSC_ON);
				} else if (is_hdr_cfg_osd_100() == 2) {
					ptable =
					osd_oetf_41_2084_mapping_290;
					set_vpp_lut(VPP_LUT_OSD_OETF,
						    ptable,
						    ptable,
						    ptable,
						    CSC_ON);
				} else if (is_hdr_cfg_osd_100() == 3) {
					ptable =
					osd_oetf_41_2084_mapping_330;
					set_vpp_lut(VPP_LUT_OSD_OETF,
						    ptable,
						    ptable,
						    ptable,
						    CSC_ON);
				} else {
					set_vpp_lut(VPP_LUT_OSD_OETF,
						    osd_oetf_41_2084_mapping,
						    osd_oetf_41_2084_mapping,
						    osd_oetf_41_2084_mapping,
						    CSC_ON);
				}
			}
			/* osd matrix RGB2020 to YUV2020 limit */
			set_vpp_matrix(VPP_MATRIX_OSD,
				       RGB2020_to_YUV2020l_coeff,
				       CSC_ON);
		} else {
			/* OSD convert to 709 limited to match SDR video */
			/* eotf lut bypass */
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    eotf_33_linear_mapping, /* R */
				    eotf_33_linear_mapping, /* G */
				    eotf_33_linear_mapping, /* B */
				    CSC_OFF);

			/* eotf matrix bypass */
			set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
				       eotf_bypass_coeff,
				       CSC_OFF);

			/* oetf lut bypass */
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    oetf_41_linear_mapping, /* R */
				    oetf_41_linear_mapping, /* G */
				    oetf_41_linear_mapping, /* B */
				    CSC_OFF);

			/* osd matrix RGB709 to YUV709 limit/full */
			if (range_control)
				set_vpp_matrix(VPP_MATRIX_OSD,
					       RGB709_to_YUV709_coeff,
					       CSC_ON);	/* use full range */
			else
				set_vpp_matrix(VPP_MATRIX_OSD,
					       RGB709_to_YUV709l_coeff,
					       CSC_ON);	/* use limit range */
		}

		/************** VIDEO **************/
		/* vd1 matrix: bypass */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			set_vpp_matrix(VPP_MATRIX_VD1,
				       bypass_coeff,
				       CSC_OFF);/* limit->limit range */
		} else {
			if (vinfo_lcd_support()) {
				if (signal_range == 0) {/* limit range */
					if (csc_type == VPP_MATRIX_YUV601_RGB) {
						pmatrix =
						range_control ?
						YUV601l_to_YUV709f_coeff :
						YUV601l_to_YUV709l_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					} else {
						pmatrix =
						range_control ?
						YUV709l_to_YUV709f_coeff :
						bypass_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					}
				} else {
					if (csc_type == VPP_MATRIX_YUV601_RGB) {
						pmatrix =
						range_control ?
						YUV601f_to_YUV709f_coeff :
						YUV601f_to_YUV709l_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					} else {
						pmatrix =
						range_control ?
						bypass_coeff :
						YUV709f_to_YUV709l_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					}
				}
			} else {
				/*default limit range */
				if (vd1_mtx_sel == VPP_MATRIX_NULL)
					set_vpp_matrix(VPP_MATRIX_VD1,
						       bypass_coeff,
						       CSC_OFF);
				else if (vd1_mtx_sel ==
					VPP_MATRIX_YUV601L_YUV709L)
					set_vpp_matrix(VPP_MATRIX_VD1,
						       YUV601l_to_YUV709l_coeff,
						       CSC_ON);
				else if (vd1_mtx_sel ==
					VPP_MATRIX_YUV709L_YUV601L)
					set_vpp_matrix(VPP_MATRIX_VD1,
						       YUV709l_to_YUV601l_coeff,
						       CSC_ON);
			}
		}

		/* post matrix bypass */
		if (!vinfo_lcd_support()) {
			/* yuv2rgb for eye protect mode */
			set_vpp_matrix(VPP_MATRIX_POST,
				       bypass_coeff,
				       CSC_OFF);
		} else {/* matrix yuv2rgb for LCD */
			if (range_control) {
				pmatrix = YUV709f_to_RGB709_coeff;
				set_vpp_matrix(VPP_MATRIX_POST,
					       pmatrix,
					       CSC_ON);
			} else {
				pmatrix = YUV709l_to_RGB709_coeff;
				set_vpp_matrix(VPP_MATRIX_POST,
					       pmatrix,
					       CSC_ON);
			}
		}
		/* xvycc inv lut */
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		if (sdr_process_mode[vd_path] &&
		    csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    ((get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB) ||
		    (get_cpu_type() == MESON_CPU_MAJOR_ID_TXL))) {
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_ON);
		} else {
#else
		{
#endif
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_OFF);
		}
		/* eotf lut bypass */
		set_vpp_lut(VPP_LUT_EOTF,
			    NULL, /* R */
			    NULL, /* G */
			    NULL, /* B */
			    CSC_OFF);

		/* eotf matrix bypass */
		set_vpp_matrix(VPP_MATRIX_EOTF,
			       eotf_bypass_coeff,
			       CSC_OFF);

		/* oetf lut bypass */
		set_vpp_lut(VPP_LUT_OETF,
			    NULL,
			    NULL,
			    NULL,
			    CSC_OFF);

		/* xvycc matrix full2limit or bypass */
		if (!vinfo_lcd_support()) {
			if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
				set_vpp_matrix(VPP_MATRIX_XVYCC,
					       bypass_coeff,
					       CSC_OFF);
			} else {
				if (range_control) {
					pmatrix = YUV709f_to_YUV709l_coeff;
					set_vpp_matrix(VPP_MATRIX_XVYCC,
						       pmatrix,
						       CSC_ON);
				} else {
					pmatrix = bypass_coeff;
					set_vpp_matrix(VPP_MATRIX_XVYCC,
						       pmatrix,
						       CSC_OFF);
				}
			}
		}
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	} else {
		/* OSD */
		/* keep RGB */

		/* VIDEO */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* vd1 matrix: convert YUV to RGB */
			csc_type = VPP_MATRIX_YUV709_RGB;
		}
		/* vd1 matrix on to convert YUV to RGB */
		vpp_set_matrix(VPP_MATRIX_VD1, CSC_ON,
			       csc_type, NULL);
		/* post matrix off */
		vpp_set_matrix(VPP_MATRIX_POST, CSC_OFF,
			       csc_type, NULL);
		/* xvycc lut off */
		load_knee_lut(CSC_OFF);
		/* xvycc inv lut */

		/* set_vpp_lut(): null check exists at lower layer,
		 * just a Coverity false positive
		 */
		if (sdr_process_mode[vd_path])
			/* coverity[var_deref_model] */
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_ON);
		else
			/* coverity[var_deref_model] */
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_OFF);

		vecm_latch_flag |= FLAG_VADJ1_BRI;
		hdr_process_pq_enable(1);
		/* if GXTVBB HDMI output(YUV) case */
		/* xvyccc matrix3: RGB to YUV */
		/* other cases */
		/* xvyccc matrix3: bypass */
		if (!vinfo_lcd_support() &&
		    get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB) {
			vpp_set_matrix3(CSC_ON, VPP_MATRIX_RGB_YUV709);
		} else {
			vpp_set_matrix3(CSC_OFF, VPP_MATRIX_NULL);
		}
#endif
	}
	/*vpp matrix mux write*/
	vpp_set_mtx_en_write();
}

static void set_bt2020csc_process(enum vpp_matrix_csc_e csc_type,
				  struct vinfo_s *vinfo,
				  struct vframe_master_display_colour_s *master_info,
				  enum vd_path_e vd_path)
{
	struct matrix_s osd_m = {
		{0, 0, 0},
		{
			{0x505, 0x2A2, 0x059},
			{0x08E, 0x75B, 0x017},
			{0x022, 0x0B4, 0x72A},
		},
		{0, 0, 0},
		1
	};
	int osd_mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(0.627441),	EOTF_COEFF_NORM(0.329285),
		EOTF_COEFF_NORM(0.043274),
		EOTF_COEFF_NORM(0.069092),	EOTF_COEFF_NORM(0.919556),
		EOTF_COEFF_NORM(0.011322),
		EOTF_COEFF_NORM(0.016418),	EOTF_COEFF_NORM(0.088058),
		EOTF_COEFF_NORM(0.895554),
		EOTF_COEFF_RIGHTSHIFT
	};
	int i, j;
	int *pmatrix;
	u32 (*p_prim)[3][2];
	u32 (*p_wp)[2];

	if (!vinfo)
		return;

	/*vpp matrix mux read*/
	vpp_set_mtx_en_read();
	if (get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB) {
		/************** OSD ***************/
		/* RGB to YUV */
		/* not using old RGB2YUV convert HW */
		/* use new 10bit OSD convert matrix */
		/* WRITE_VPP_REG_BITS*/
		/*(VIU_OSD1_BLK0_CFG_W0,0, 7, 1);*/
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		     !vinfo_lcd_support())) {
			/* OSD convert to HDR to match HDR video */
			/* osd eotf lut 709 */
			if (get_hdr_type() & HLG_FLAG)
				set_vpp_lut(VPP_LUT_OSD_EOTF,
					    osd_eotf_33_sdr2hlg_mapping,
					    osd_eotf_33_sdr2hlg_mapping,
					    osd_eotf_33_sdr2hlg_mapping,
					    CSC_ON);
			else
				set_vpp_lut(VPP_LUT_OSD_EOTF,
					    osd_eotf_33_709_mapping,
					    osd_eotf_33_709_mapping,
					    osd_eotf_33_709_mapping,
					    CSC_ON);

			/* osd eotf matrix 709->2020 */
			if (master_info && (master_info->present_flag & 1)) {
				pr_csc(1,
				       "\tMaster_display_colour present.\n");
				print_primaries_info(master_info);
				p_prim = &master_info->primaries;
				p_wp = &master_info->white_point;
				prepare_customer_matrix(p_prim,
							p_wp,
							vinfo, &osd_m, 1);
			} else {
				pr_csc(1, "\tNo master_display_colour.\n");
				p_prim = &bt2020_primaries;
				p_wp = &bt2020_white_point;
				prepare_customer_matrix(p_prim,
							p_wp,
							vinfo, &osd_m, 1);
			}
			osd_mtx[EOTF_COEFF_SIZE - 1] = osd_m.right_shift;
			for (i = 0; i < 3; i++)
				for (j = 0; j < 3; j++) {
					if (osd_m.matrix[i][j] & 0x1000) {
						osd_mtx[i * 3 + j] =
						(~osd_m.matrix[i][j]) & 0xfff;
						osd_mtx[i * 3 + j] =
						-(1 + osd_mtx[i * 3 + j]);
					} else {
						osd_mtx[i * 3 + j] =
							osd_m.matrix[i][j];
					}
				}
			set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
				       osd_mtx,
				       CSC_ON);

			/* osd oetf lut 2084 */
			if (get_hdr_type() & HLG_FLAG)
				set_vpp_lut(VPP_LUT_OSD_OETF,
					    osd_oetf_41_sdr2hlg_mapping,
					    osd_oetf_41_sdr2hlg_mapping,
					    osd_oetf_41_sdr2hlg_mapping,
					    CSC_ON);
			else
				set_vpp_lut(VPP_LUT_OSD_OETF,
					    osd_oetf_41_2084_mapping,
					    osd_oetf_41_2084_mapping,
					    osd_oetf_41_2084_mapping,
					    CSC_ON);

			/* osd matrix RGB2020 to YUV2020 limit */
			set_vpp_matrix(VPP_MATRIX_OSD,
				       RGB2020_to_YUV2020l_coeff,
				       CSC_ON);
		} else {
			/* OSD convert to 709 limited to match SDR video */
			/* eotf lut bypass */
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    eotf_33_linear_mapping, /* R */
				    eotf_33_linear_mapping, /* G */
				    eotf_33_linear_mapping, /* B */
				    CSC_OFF);

			/* eotf matrix bypass */
			set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
				       eotf_bypass_coeff,
				       CSC_OFF);

			/* oetf lut bypass */
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    oetf_41_linear_mapping, /* R */
				    oetf_41_linear_mapping, /* G */
				    oetf_41_linear_mapping, /* B */
				    CSC_OFF);

			/* osd matrix RGB709 to YUV709 limit/full */
			if (range_control)
				set_vpp_matrix(VPP_MATRIX_OSD,
					       RGB709_to_YUV709_coeff,
					       CSC_ON);	/* use full range */
			else
				set_vpp_matrix(VPP_MATRIX_OSD,
					       RGB709_to_YUV709l_coeff,
					       CSC_ON);	/* use limit range */
		}

		/************** VIDEO **************/
		/* vd1 matrix: bypass */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			set_vpp_matrix(VPP_MATRIX_VD1,
				       bypass_coeff,
				       CSC_OFF);/* limit->limit range */
		} else {
			if (vinfo_lcd_support()) {
				if (signal_range == 0) {/* limit range */
					if (csc_type == VPP_MATRIX_YUV601_RGB) {
						pmatrix =
						range_control ?
						YUV601l_to_YUV709f_coeff :
						YUV601l_to_YUV709l_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					} else {
						pmatrix =
						range_control ?
						YUV709l_to_YUV709f_coeff :
						bypass_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					}
				} else {
					if (csc_type == VPP_MATRIX_YUV601_RGB) {
						pmatrix =
						range_control ?
						YUV601f_to_YUV709f_coeff :
						YUV601f_to_YUV709l_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					} else {
						pmatrix =
						range_control ?
						bypass_coeff :
						YUV709f_to_YUV709l_coeff;
						set_vpp_matrix(VPP_MATRIX_VD1,
							       pmatrix,
							       CSC_ON);
					}
				}
			} else {
				/*default limit range */
				if (vd1_mtx_sel == VPP_MATRIX_NULL)
					set_vpp_matrix(VPP_MATRIX_VD1,
						       bypass_coeff,
						       CSC_OFF);
				else if (vd1_mtx_sel ==
					VPP_MATRIX_YUV601L_YUV709L)
					set_vpp_matrix(VPP_MATRIX_VD1,
						       YUV601l_to_YUV709l_coeff,
						       CSC_ON);
				else if (vd1_mtx_sel ==
					VPP_MATRIX_YUV709L_YUV601L)
					set_vpp_matrix(VPP_MATRIX_VD1,
						       YUV709l_to_YUV601l_coeff,
						       CSC_ON);
			}
		}

		/* post matrix bypass */
		if (!vinfo_lcd_support()) {
			/* yuv2rgb for eye protect mode */
			set_vpp_matrix(VPP_MATRIX_POST,
				       YUV709l_to_YUV2020_coeff,
				       CSC_ON);
		} else {/* matrix yuv2rgb for LCD */
			if (range_control)
				set_vpp_matrix(VPP_MATRIX_POST,
					       YUV709f_to_RGB709_coeff,
					       CSC_ON);
			else
				set_vpp_matrix(VPP_MATRIX_POST,
					       YUV709l_to_RGB709_coeff,
					       CSC_ON);
		}
		/* xvycc inv lut */
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		if (sdr_process_mode[vd_path] &&
		    csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    (get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB ||
		     get_cpu_type() == MESON_CPU_MAJOR_ID_TXL)) {
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_ON);
		} else {
#else
		{
#endif
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_OFF);
		}
		/* eotf lut bypass */
		set_vpp_lut(VPP_LUT_EOTF,
			    NULL, /* R */
			    NULL, /* G */
			    NULL, /* B */
			    CSC_OFF);

		/* eotf matrix bypass */
		set_vpp_matrix(VPP_MATRIX_EOTF,
			       bypass_coeff,
			       CSC_OFF);

		/* oetf lut bypass */
		set_vpp_lut(VPP_LUT_OETF,
			    NULL,
			    NULL,
			    NULL,
			    CSC_OFF);

		/* xvycc matrix full2limit or bypass */
		if (!vinfo_lcd_support()) {
			if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB)
				set_vpp_matrix(VPP_MATRIX_XVYCC,
					       bypass_coeff,
					       CSC_ON);
			else
				set_vpp_matrix(VPP_MATRIX_XVYCC,
					       bypass_coeff,
					       CSC_OFF);
		}
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
	} else {
		/* OSD */
		/* keep RGB */

		/* VIDEO */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* vd1 matrix: convert YUV to RGB */
			csc_type = VPP_MATRIX_YUV709_RGB;
		}
		/* vd1 matrix on to convert YUV to RGB */
		vpp_set_matrix(VPP_MATRIX_VD1, CSC_ON,
			       csc_type, NULL);
		/* post matrix off */
		vpp_set_matrix(VPP_MATRIX_POST, CSC_OFF,
			       csc_type, NULL);
		/* xvycc lut off */
		load_knee_lut(CSC_OFF);
		/* xvycc inv lut */
		/* set_vpp_lut(): null check exists at lower layer,
		 * just a Coverity false positive
		 */
		if (sdr_process_mode[vd_path])
			/* coverity[var_deref_model] */
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_ON);
		else
			/* coverity[var_deref_model] */
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_OFF);

		vecm_latch_flag |= FLAG_VADJ1_BRI;
		hdr_process_pq_enable(1);
		/* if GXTVBB HDMI output(YUV) case */
		/* xvyccc matrix3: RGB to YUV */
		/* other cases */
		/* xvyccc matrix3: bypass */
		if (!vinfo_lcd_support() &&
		    get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB) {
			vpp_set_matrix3(CSC_ON, VPP_MATRIX_RGB_YUV709);
		} else {
			vpp_set_matrix3(CSC_OFF, VPP_MATRIX_NULL);
		}
#endif
	}
	/*vpp matrix mux write*/
	vpp_set_mtx_en_write();
}

static void hlg_hdr_process(enum vpp_matrix_csc_e csc_type,
			    struct vinfo_s *vinfo,
			    struct vframe_master_display_colour_s
			    *master_info,
			    enum vd_path_e vd_path,
			    enum vpp_index_e vpp_index)
{
	struct matrix_s osd_m = {
		{0, 0, 0},
		{
			{0x505, 0x2A2, 0x059},
			{0x08E, 0x75B, 0x017},
			{0x022, 0x0B4, 0x72A},
		},
		{0, 0, 0},
		1
	};
	int osd_mtx[EOTF_COEFF_SIZE] = {
		EOTF_COEFF_NORM(0.627441),	EOTF_COEFF_NORM(0.329285),
		EOTF_COEFF_NORM(0.043274),
		EOTF_COEFF_NORM(0.069092),	EOTF_COEFF_NORM(0.919556),
		EOTF_COEFF_NORM(0.011322),
		EOTF_COEFF_NORM(0.016418),	EOTF_COEFF_NORM(0.088058),
		EOTF_COEFF_NORM(0.895554),
		EOTF_COEFF_RIGHTSHIFT
	};
	int i, j;
	int *pmatrix;
	u32 (*p_prim)[3][2];
	u32 (*p_wp)[2];
	int s5_silce_mode = get_s5_slice_mode();

	if (!vinfo)
		return;

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
		if (vd_path == VD1_PATH) {
			if (s5_silce_mode == VD1_1SLICE) {
				hdr_func(VD1_HDR, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
			} else if (s5_silce_mode == VD1_2SLICE) {
				hdr_func(VD1_HDR, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(S5_VD1_SLICE1, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
			} else if (s5_silce_mode == VD1_4SLICE) {
				hdr_func(VD1_HDR, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(S5_VD1_SLICE1, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(S5_VD1_SLICE2, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
				hdr_func(S5_VD1_SLICE3, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
			}
		} else if (vd_path == VD2_PATH) {
			hdr_func(VD2_HDR, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
		} else if (vd_path == VD3_PATH) {
			hdr_func(VD3_HDR, HLG_HDR | hdr_ex, vinfo, NULL, vpp_index);
		}
		hdr_func(OSD1_HDR, SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD2_HDR, SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
		hdr_func(OSD3_HDR, SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
		return;
	}
	/*vpp matrix mux read*/
	vpp_set_mtx_en_read();
	if ((get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB) &&
	    (csc_en & 0x2)) {
		/************** OSD ***************/
		/* RGB to YUV */
		/* not using old RGB2YUV convert HW */
		/* use new 10bit OSD convert matrix */
		/* WRITE_VPP_REG_BITS(VIU_OSD1_BLK0_CFG_W0, */
		/* 0, 7, 1); */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		     !vinfo_lcd_support())) {
			/* OSD convert to HDR to match HDR video */
			/* osd eotf lut 709 */
			if (get_hdr_type() & HLG_FLAG)
				set_vpp_lut(VPP_LUT_OSD_EOTF,
					    osd_eotf_33_sdr2hlg_mapping,
					    osd_eotf_33_sdr2hlg_mapping,
					    osd_eotf_33_sdr2hlg_mapping,
					    CSC_ON);
			else
				set_vpp_lut(VPP_LUT_OSD_EOTF,
					    osd_eotf_33_709_mapping,
					    osd_eotf_33_709_mapping,
					    osd_eotf_33_709_mapping,
					    CSC_ON);

			/* osd eotf matrix 709->2020 */
			if (master_info && (master_info->present_flag & 1)) {
				pr_csc(1,
				       "\tMaster_display_colour available.\n");
				print_primaries_info(master_info);
				p_prim = &master_info->primaries;
				p_wp = &master_info->white_point;
				prepare_customer_matrix(p_prim,
							p_wp,
							vinfo, &osd_m, 1);
			} else {
				pr_csc(1, "\tNo master_display_colour.\n");
				p_prim = &bt2020_primaries;
				p_wp = &bt2020_white_point;
				prepare_customer_matrix(p_prim,
							p_wp,
							vinfo, &osd_m, 1);
			}
			osd_mtx[EOTF_COEFF_SIZE - 1] = osd_m.right_shift;
			for (i = 0; i < 3; i++)
				for (j = 0; j < 3; j++) {
					if (osd_m.matrix[i][j] & 0x1000) {
						osd_mtx[i * 3 + j] =
						(~osd_m.matrix[i][j]) & 0xfff;
						osd_mtx[i * 3 + j] =
						-(1 + osd_mtx[i * 3 + j]);
					} else {
						osd_mtx[i * 3 + j] =
							osd_m.matrix[i][j];
					}
				}
			set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
				       osd_mtx,
				       CSC_ON);

			/* osd oetf lut 2084 */
			if (get_hdr_type() & HLG_FLAG)
				set_vpp_lut(VPP_LUT_OSD_OETF,
					    osd_oetf_41_sdr2hlg_mapping,
					    osd_oetf_41_sdr2hlg_mapping,
					    osd_oetf_41_sdr2hlg_mapping,
					    CSC_ON);
			else
				set_vpp_lut(VPP_LUT_OSD_OETF,
					    osd_oetf_41_2084_mapping,
					    osd_oetf_41_2084_mapping,
					    osd_oetf_41_2084_mapping,
					    CSC_ON);

			/* osd matrix RGB2020 to YUV2020 limit */
			set_vpp_matrix(VPP_MATRIX_OSD,
				       RGB2020_to_YUV2020l_coeff,
				       CSC_ON);
		} else {
			/* OSD convert to 709 limited to match SDR video */
			/* eotf lut bypass */
			set_vpp_lut(VPP_LUT_OSD_EOTF,
				    eotf_33_linear_mapping, /* R */
				    eotf_33_linear_mapping, /* G */
				    eotf_33_linear_mapping, /* B */
				    CSC_OFF);

			/* eotf matrix bypass */
			set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
				       eotf_bypass_coeff,
				       CSC_OFF);

			/* oetf lut bypass */
			set_vpp_lut(VPP_LUT_OSD_OETF,
				    oetf_41_linear_mapping, /* R */
				    oetf_41_linear_mapping, /* G */
				    oetf_41_linear_mapping, /* B */
				    CSC_OFF);

			/* osd matrix RGB709 to YUV709 limit/full */
			if (range_control)
				set_vpp_matrix(VPP_MATRIX_OSD,
					       RGB709_to_YUV709_coeff,
					       CSC_ON);/* use full range */
			else
				set_vpp_matrix(VPP_MATRIX_OSD,
					       RGB709_to_YUV709l_coeff,
					       CSC_ON);/* use limit range */
		}
	}
	/************** VIDEO **************/
	if ((get_cpu_type() > MESON_CPU_MAJOR_ID_GXTVBB) &&
	    (csc_en & 0x4)) {
		/* vd1 matrix: bypass */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			set_vpp_matrix(VPP_MATRIX_VD1,
				       bypass_coeff,
				       CSC_OFF);/* limit->limit range */
		} else {
			if (signal_range == 0) {
				set_vpp_matrix(VPP_MATRIX_VD1,
					       bypass_coeff,
					       CSC_OFF);
				/* limit->limit range */
			} else {
				pmatrix = YUV709f_to_YUV709l_coeff;
				set_vpp_matrix(VPP_MATRIX_VD1,
					       pmatrix,
					       CSC_ON);
			}
		}
		/*eo oo oe*/
		int_lut_sel[0] |= INVLUT_HLG;
		set_vpp_lut(VPP_LUT_INV_EOTF,
			    int_lut_sel,
			    int_lut_sel,
			    int_lut_sel,
			    CSC_ON);

		/* post matrix bypass */
		if (!vinfo_lcd_support())
			/* yuv2rgb for eye protect mode */
			set_vpp_matrix(VPP_MATRIX_POST,
				       YUV2020l_to_RGB2020_coeff,
				       CSC_ON);
		else /* matrix yuv2rgb for LCD */
			set_vpp_matrix(VPP_MATRIX_POST,
				       YUV709l_to_RGB709_coeff,
				       CSC_ON);

		/* eotf lut bypass */
		set_vpp_lut(VPP_LUT_EOTF,
			    eotf_33_hlg_mapping, /* R */
			    eotf_33_hlg_mapping, /* G */
			    eotf_33_hlg_mapping, /* B */
			    CSC_ON);

		/* eotf matrix bypass */
		set_vpp_matrix(VPP_MATRIX_EOTF,
			       eotf_bypass_coeff,
			       CSC_ON);

		/* oetf lut bypass */
		set_vpp_lut(VPP_LUT_OETF,
			    oetf_289_2084_mapping,
			    oetf_289_2084_mapping,
			    oetf_289_2084_mapping,
			    CSC_ON);

		/* xvycc matrix full2limit or bypass */
		if (!vinfo_lcd_support()) {
			if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
				set_vpp_matrix(VPP_MATRIX_XVYCC,
					       RGB2020_to_YUV2020l_coeff,
					       CSC_ON);
			} else {
				if (range_control) {
					pmatrix = YUV709f_to_YUV709l_coeff;
					set_vpp_matrix(VPP_MATRIX_XVYCC,
						       pmatrix,
						       CSC_ON);
				} else {
					set_vpp_matrix(VPP_MATRIX_XVYCC,
						       bypass_coeff,
						       CSC_OFF);
				}
			}
		}
	} else {
		/* OSD */
		/* keep RGB */

		/* VIDEO */
		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* vd1 matrix: convert YUV to RGB */
			csc_type = VPP_MATRIX_YUV709_RGB;
		}
		/* vd1 matrix on to convert YUV to RGB */
		vpp_set_matrix(VPP_MATRIX_VD1, CSC_ON,
			       csc_type, NULL);
		/* post matrix off */
		vpp_set_matrix(VPP_MATRIX_POST, CSC_OFF,
			       csc_type, NULL);
		/* xvycc lut off */
		load_knee_lut(CSC_OFF);
		/* xvycc inv lut */
		/* set_vpp_lut(): null check exists at lower layer,
		 * just a Coverity false positive
		 */
		if (sdr_process_mode[vd_path])
			/* coverity[var_deref_model] */
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_ON);
		else
			/* coverity[var_deref_model] */
			set_vpp_lut(VPP_LUT_INV_EOTF,
				    NULL,
				    NULL,
				    NULL,
				    CSC_OFF);

		vecm_latch_flag |= FLAG_VADJ1_BRI;
		hdr_process_pq_enable(1);
		/* if GXTVBB HDMI output(YUV) case */
		/* xvyccc matrix3: RGB to YUV */
		/* other cases */
		/* xvyccc matrix3: bypass */
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		if (!vinfo_lcd_support() &&
		    get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB) {
			vpp_set_matrix3(CSC_ON, VPP_MATRIX_RGB_YUV709);
		} else {
#else
		{
#endif
			vpp_set_matrix3(CSC_OFF, VPP_MATRIX_NULL);
		}
	}
	/*vpp matrix mux write*/
	vpp_set_mtx_en_write();
}

static void sdr_hdr_process(enum vpp_matrix_csc_e csc_type,
			    struct vinfo_s *vinfo,
			    struct vframe_master_display_colour_s
			    *master_info,
			    enum vd_path_e vd_path,
			    enum hdr_type_e *source_type,
			    enum vpp_index_e vpp_index)
{
	int s5_silce_mode = get_s5_slice_mode();

	if (!vinfo_lcd_support()) {
		if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
			if (vd_path == VD1_PATH) {
				if (s5_silce_mode == VD1_1SLICE) {
					hdr_func(VD1_HDR,
						 SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
				} else if (s5_silce_mode == VD1_2SLICE) {
					hdr_func(VD1_HDR,
						SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
					hdr_func(S5_VD1_SLICE1,
						SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
				} else if (s5_silce_mode == VD1_4SLICE) {
					hdr_func(VD1_HDR,
						SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
					hdr_func(S5_VD1_SLICE1,
						SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
					hdr_func(S5_VD1_SLICE2,
						SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
					hdr_func(S5_VD1_SLICE3,
						SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
				}
			}
			else if (vd_path == VD2_PATH)
				hdr_func(VD2_HDR,
					 SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
			else if (vd_path == VD3_PATH)
				hdr_func(VD3_HDR,
					 SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
			hdr_func(OSD1_HDR, SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
			hdr_func(OSD2_HDR, SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
			hdr_func(OSD3_HDR, SDR_HDR | hdr_ex, vinfo, NULL, vpp_index);
			return;
		}
		/*vpp matrix mux read*/
		vpp_set_mtx_en_read();
		/* OSD convert to 709 limited to match SDR video */
		/* eotf lut bypass */
		set_vpp_lut(VPP_LUT_OSD_EOTF,
			    eotf_33_linear_mapping, /* R */
			    eotf_33_linear_mapping, /* G */
			    eotf_33_linear_mapping, /* B */
			    CSC_OFF);

		/* eotf matrix bypass */
		set_vpp_matrix(VPP_MATRIX_OSD_EOTF,
			       eotf_bypass_coeff,
			       CSC_OFF);

		/* oetf lut bypass */
		set_vpp_lut(VPP_LUT_OSD_OETF,
			    oetf_41_linear_mapping, /* R */
			    oetf_41_linear_mapping, /* G */
			    oetf_41_linear_mapping, /* B */
			    CSC_OFF);

		/* osd matrix RGB709 to YUV709 limit/full */
		if (range_control)
			set_vpp_matrix(VPP_MATRIX_OSD,
				       RGB709_to_YUV709_coeff,
				       CSC_ON);/* use full range */
		else
			set_vpp_matrix(VPP_MATRIX_OSD,
				       RGB709_to_YUV709l_coeff,
				       CSC_ON);/* use limit range */

		/************** VIDEO **************/
		/* convert SDR Video to HDR */
		if (range_control) {
			if (signal_range == 0) /* limit range */
				set_vpp_matrix(VPP_MATRIX_VD1,
					       YUV709l_to_YUV709f_coeff,
					       CSC_ON);/* limit->full range */
			else
				set_vpp_matrix(VPP_MATRIX_VD1,
					       bypass_coeff,
					       CSC_OFF);/* full->full range */
		} else {
			if (signal_range == 0) /* limit range */
				set_vpp_matrix(VPP_MATRIX_VD1,
					       bypass_coeff,
					       CSC_OFF);/* limit->limit range */
			else
				set_vpp_matrix(VPP_MATRIX_VD1,
					       YUV709f_to_YUV709l_coeff,
					       CSC_ON);	/* full->limit range */
		}

		set_vpp_matrix(VPP_MATRIX_POST,
			       YUV709l_to_RGB709_coeff,
			       CSC_ON);

		/* eotf lut bypass */
		set_vpp_lut(VPP_LUT_EOTF,
			    eotf_33_sdr_709_mapping, /* R */
			    eotf_33_sdr_709_mapping, /* G */
			    eotf_33_sdr_709_mapping, /* B */
			    CSC_ON);

		/* eotf matrix bypass */
		set_vpp_matrix(VPP_MATRIX_EOTF,
			       eotf_RGB709_to_RGB2020_coeff,
			       CSC_ON);

		/* oetf lut bypass */
		set_vpp_lut(VPP_LUT_OETF,
			    oetf_sdr_2084_mapping,
			    oetf_sdr_2084_mapping,
			    oetf_sdr_2084_mapping,
			    CSC_ON);

		/* xvycc matrix bypass */
		set_vpp_matrix(VPP_MATRIX_XVYCC,
			       RGB2020_to_YUV2020l_coeff,
			       CSC_ON);
		/*vpp matrix mux write*/
		vpp_set_mtx_en_write();
	} else {
		bypass_hdr_process(csc_type, vinfo,
				   master_info, vd_path, source_type, vpp_index);
	}
}

static int vpp_eye_protection_process(enum vpp_matrix_csc_e csc_type,
				      struct vinfo_s *vinfo,
				      enum vd_path_e vd_path)
{
	cur_eye_protect_mode = wb_val[0];
	memcpy(&video_rgb_ogo, wb_val,
	       sizeof(struct tcon_rgb_ogo_s));
	ve_ogo_param_update();
	vpp_set_mtx_en_read();
	/* only SDR need switch csc */
	if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
	    hdr_process_mode[vd_path])
		return 0;
	if (csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB &&
	    sdr_process_mode[vd_path])
		return 0;

	if (vinfo_lcd_support())
		return 0;
	/* post matrix bypass */

	if (cur_eye_protect_mode == 0) {
	/* yuv2rgb for eye protect mode */
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_G12A)
			mtx_setting(POST2_MTX, MATRIX_YUV709_RGB,
				MTX_OFF);
		else
			set_vpp_matrix(VPP_MATRIX_POST,
				bypass_coeff,
				CSC_ON);
	} else {/* matrix yuv2rgb for LCD */
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_G12A)
			mtx_setting(POST2_MTX, MATRIX_YUV709_RGB,
				MTX_ON);
		else
			set_vpp_matrix(VPP_MATRIX_POST,
				YUV709l_to_RGB709_coeff,
				CSC_ON);
	}

	/* xvycc matrix bypass */
	if (cur_eye_protect_mode == 1) {
		/*  for eye protect mode */
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_G12A) {
			if (video_rgb_ogo_xvy_mtx)
				video_rgb_ogo_xvy_mtx_latch |=
					MTX_RGB2YUVL_RGB_OGO;
		} else {
			if (video_rgb_ogo_xvy_mtx) {
				video_rgb_ogo_xvy_mtx_latch |=
					MTX_RGB2YUVL_RGB_OGO;
				mtx_en_mux |= XVY_MTX_EN_MASK;
			} else {
				set_vpp_matrix(VPP_MATRIX_XVYCC,
					       RGB709_to_YUV709l_coeff,
					       CSC_ON);
			}
		}
	} else {/* matrix yuv2rgb for LCD */
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_G12A)
			mtx_setting(POST_MTX, MATRIX_RGB_YUV709,
				MTX_OFF);
		else
			set_vpp_matrix(VPP_MATRIX_XVYCC,
				bypass_coeff,
				CSC_ON);
	}

	vpp_set_mtx_en_write();
	return 0;
}

static void hdr_support_process(struct vinfo_s *vinfo,
	enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	/*check if hdmitx support hdr10+*/
	tx_hdr10_plus_support[0] = sink_hdr_support(vinfo) & HDRP_SUPPORT;

	/* check hdr support info from Tx or Panel */
	if (hdr_mode == 2) { /* auto */
		/*hdr_support & bit2 is hdr10*/
		/*hdr_support & bit3 is hlg*/
		if ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		    (sink_hdr_support(vinfo) & HLG_SUPPORT)) {
			hdr_process_mode[vd_path] = PROC_BYPASS; /* hdr->hdr*/
			hlg_process_mode[vd_path] = PROC_BYPASS; /* hlg->hlg*/
		} else if ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
			!(sink_hdr_support(vinfo) & HLG_SUPPORT)) {
			hdr_process_mode[vd_path] = PROC_BYPASS; /* hdr->hdr*/
			if (force_pure_hlg[vd_path])
				hlg_process_mode[vd_path] = PROC_BYPASS;
			else  /* hlg->hdr10*/
				hlg_process_mode[vd_path] = PROC_MATCH;
		} else if (!(sink_hdr_support(vinfo) & HDR_SUPPORT) &&
			(sink_hdr_support(vinfo) & HLG_SUPPORT)) {
			hdr_process_mode[vd_path] = PROC_MATCH;
			hlg_process_mode[vd_path] = PROC_BYPASS;
		} else {
			hdr_process_mode[vd_path] = PROC_MATCH;
			hlg_process_mode[vd_path] = PROC_MATCH;
		}

		if (tx_hdr10_plus_support[0])
			hdr10_plus_process_mode[vd_path] = PROC_BYPASS;
		else
			hdr10_plus_process_mode[vd_path] = PROC_MATCH;
	} else if (hdr_mode == 1) {
		hdr_process_mode[vd_path] = PROC_MATCH;
		hlg_process_mode[vd_path] = PROC_MATCH;
		hdr10_plus_process_mode[vd_path] = PROC_MATCH;
	} else {
		hdr_process_mode[vd_path] = PROC_BYPASS;
		if (sink_hdr_support(vinfo) & HDR_SUPPORT) {
			if (force_pure_hlg[vd_path] ||
			    (sink_hdr_support(vinfo) & HLG_SUPPORT))
				hlg_process_mode[vd_path] = PROC_BYPASS;
			else  /* hlg->hdr10*/
				hlg_process_mode[vd_path] = PROC_MATCH;
		} else {
			hlg_process_mode[vd_path] = PROC_BYPASS;
		}
		hdr10_plus_process_mode[vd_path] = PROC_BYPASS;
	}

	if (sdr_mode == 2) { /* auto */
		if ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		    ((cpu_after_eq(MESON_CPU_MAJOR_ID_GXL)) &&
		     !vinfo_lcd_support())) {
			/*box sdr->hdr*/
			sdr_process_mode[vd_path] = PROC_SDR_TO_HDR;
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		} else if (vinfo_lcd_support() &&
			 ((get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB) ||
			 (get_cpu_type() == MESON_CPU_MAJOR_ID_TXL))) {
			/*tv sdr->hdr*/
			sdr_process_mode[vd_path] = PROC_SDR_TO_HDR;
#endif
		} else {
			/* sdr->sdr*/
			sdr_process_mode[vd_path] = PROC_BYPASS;
		}
	} else {
		/* force sdr->hdr */
		sdr_process_mode[vd_path] = sdr_mode;
	}
}

static int sink_support_dv(const struct vinfo_s *vinfo)
{
	if (sink_hdr_support(vinfo) & DV_SUPPORT)
		return 1;
	return 0;
}

static int sink_support_hdr(const struct vinfo_s *vinfo)
{
	if (sink_hdr_support(vinfo) & HDR_SUPPORT)
		return 1;
	return 0;
}

static int sink_support_hlg(const struct vinfo_s *vinfo)
{
	if (sink_hdr_support(vinfo) & HLG_SUPPORT)
		return 1;
	return 0;
}

static int sink_support_hdr10_plus(const struct vinfo_s *vinfo)
{
	/* panel output and TL1 and TM2 */
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vinfo_lcd_support() &&
	    ((get_cpu_type() == MESON_CPU_MAJOR_ID_TL1) ||
	    (get_cpu_type() == MESON_CPU_MAJOR_ID_TM2)))
		return 1;
#endif

	/* hdmi */
	if (sink_hdr_support(vinfo) & HDRP_SUPPORT)
		return 1;

	return 0;
}

static int sink_support_hlg_plus(const struct vinfo_s *vinfo)
{
	/* panel output and TL1 and TM2 */
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vinfo_lcd_support() &&
	    ((get_cpu_type() == MESON_CPU_MAJOR_ID_TL1) ||
	    (get_cpu_type() == MESON_CPU_MAJOR_ID_TM2)))
		return 1;
#endif

	/* hdmi */
	if (sink_hdr_support(vinfo) & HLGP_SUPPORT)
		return 1;

	return 0;
}
#endif

bool is_vinfo_available(const struct vinfo_s *vinfo)
{
	if (!vinfo || !vinfo->name)
		return false;
	else
		return strcmp(vinfo->name, "invalid") &&
			strcmp(vinfo->name, "null") &&
			strcmp(vinfo->name, "576cvbs") &&
			strcmp(vinfo->name, "470cvbs");
}
EXPORT_SYMBOL(is_vinfo_available);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
int is_hdmi_source(enum vd_path_e vd_path)
{
	int ret = 0;

	if ((!dpss_mode && cur_vf_src_type[vd_path] == VFRAME_SOURCE_TYPE_HDMI) ||
		(dpss_mode && cur_vf_src_type_dpss == VFRAME_SOURCE_TYPE_HDMI))
		ret = 1;

	return ret;
}

int get_vf_source_type(enum vd_path_e vd_path)
{
	int ret = cur_vf_src_type[vd_path];

	if (dpss_mode)
		ret = cur_vf_src_type_dpss;

	return ret;
}

static enum hdr_type_e get_source_type(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index, struct vframe_s *vf)
{
	struct vinfo_s *vinfo;
	enum hdr_type_e hdr_type = HDRTYPE_SDR;
	unsigned int ext_signal_type = 0;
	enum vpp_matrix_ext_csc_e ext_csc_type = VPP_MATRIX_EXT_NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
	#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
	#endif
	else
		vinfo = get_current_vinfo();

	get_cur_vd_signal_type(vd_path);
	if (cur_mvc_type[vd_path] == VIDTYPE_MVC)
		return HDRTYPE_MVC;
	if (cur_primesl_type[vd_path])
		return HDRTYPE_PRIMESL;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vd_path == VD1_PATH &&
	    is_amdv_enable() &&
	    get_amdv_src_format(vd_path, vf)
	    == HDRTYPE_DOVI)
		return HDRTYPE_DOVI;
#endif
	if ((signal_transfer_characteristic == 18 ||
		signal_transfer_characteristic == 14) &&
	     signal_color_primaries == 9) {
		if (signal_cuva)
			hdr_type = HDRTYPE_CUVA_HLG;
		else
			hdr_type = HDRTYPE_HLG;
	} else if (signal_transfer_characteristic == 0x30 &&
		signal_color_primaries == 9 &&
		signal_hlg_plus) {
		if (sink_support_hlg_plus(vinfo) &&
			vd_path == VD1_PATH)
			hdr_type = HDRTYPE_HLGPLUS;
		else if (vinfo_lcd_support() ||
		(!sink_support_hlg_plus(vinfo) &&
			!sink_support_hlg(vinfo) &&
			!is_amdv_enable()))
			hdr_type = HDRTYPE_HLGPLUS;
		else
			hdr_type = HDRTYPE_HLG;
	} else if (signal_transfer_characteristic == 0x30 &&
		signal_color_primaries == 9) {
		if (sink_support_hdr10_plus(vinfo) &&
			vd_path == VD1_PATH)
			hdr_type = HDRTYPE_HDR10PLUS;
		/* tv chip need not regard hdr10p as hdr10. */
		else if (vinfo_lcd_support() ||
		(!sink_support_hdr10_plus(vinfo) &&
			!sink_support_hdr(vinfo) &&
			!is_amdv_enable()))
			hdr_type = HDRTYPE_HDR10PLUS;
		else
			hdr_type = HDRTYPE_HDR10;
		if (!is_hdr10plus_enable() && hdr_type == HDRTYPE_HDR10PLUS) {
			hdr_type = HDRTYPE_HDR10;
			pr_csc(1, "[%s] system not support hdr10+, treat as hdr10\n", __func__);
		}
	} else if (signal_transfer_characteristic == 16) {
		if (signal_cuva) {
			hdr_type = HDRTYPE_CUVA_HDR;
		} else {
			if (signal_color_primaries == 9)
				hdr_type = HDRTYPE_HDR10;
			else
				hdr_type = HDRTYPE_HDR10_709;
		}
	} else if (signal_transfer_characteristic == 1) {
		if (signal_color_primaries == 9)
			hdr_type = HDRTYPE_SDR2020;
		else
			hdr_type = HDRTYPE_SDR;
	} else {
		hdr_type = HDRTYPE_SDR;
	}

	ext_signal_type = get_cur_vd_ext_signal_type(vd_path);
	if (ext_signal_type) {
		ext_csc_type = get_ext_csc_type();
		if (hdr_type == HDRTYPE_SDR &&
			(ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC))
			hdr_type = HDRTYPE_SDR2020;

		if (hdr_type == HDRTYPE_HDR10 ||
			hdr_type == HDRTYPE_HDR10_709) {
			if (ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC)
				hdr_type = HDRTYPE_HDR10;
			else
				hdr_type = HDRTYPE_HDR10_709;
		}
	}

	pr_csc(32, "vd[%d]: source_type=%d, ext_signal_type/csc=%d/%d\n",
		vd_path + 1, hdr_type, ext_signal_type, ext_csc_type);

	return hdr_type;
}

enum hdr_type_e get_input_hdr_type(enum vd_path_e vd_path,
	struct vframe_s *vf, enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	enum hdr_type_e hdr_type = HDRTYPE_SDR;
	unsigned int ext_signal_type = 0;
	enum vpp_matrix_ext_csc_e ext_csc_type = VPP_MATRIX_EXT_NULL;
	unsigned int signal_type = 0;
	unsigned int signal_tc = 0;
	unsigned int signal_cp = 0;
	unsigned int cuva_flag = 0;
	unsigned int hlg_plus_flag = 0;

	if (!vf)
		return hdr_type;

	if ((vf->type & VIDTYPE_MVC) == VIDTYPE_MVC)
		return HDRTYPE_MVC;

	if (vf->dpss_flg & DPSS_FLG_HDR_SL) {
//		pr_csc(32, "[input_hdr_type_idx %d] HDRTYPE_SL 0x%x, vf/disp/frm_idx=%d/%d/%d\n",
//			vd_path, vf->dpss_flg, vf->index, vf->index_disp, vf->frame_index);
		return HDRTYPE_PRIMESL;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vd_path == VD1_PATH &&
		is_amdv_enable() &&
		get_amdv_src_format(vd_path, vf) == HDRTYPE_DOVI)
		return HDRTYPE_DOVI;
#endif

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
#endif
	else
		vinfo = get_current_vinfo();

	if (vf->signal_type & (1 << 29))
		signal_type = vf->signal_type;
	else
		signal_type = 0x35010101; //bt709 limit

	ext_signal_type = vf->ext_signal_type;

	signal_cp = (signal_type >> 16) & 0xff;
	signal_tc = (signal_type >> 8) & 0xff;
	cuva_flag = (signal_type >> 31) & 1;
	hlg_plus_flag = (ext_signal_type >> 3) & 1;

	if (signal_tc == 18 &&
		signal_cp == 9) {
		if (cuva_flag)
			hdr_type = HDRTYPE_CUVA_HLG;
		else
			hdr_type = HDRTYPE_HLG;
	} else if (signal_tc == 0x30 &&
		signal_cp == 9 &&
		hlg_plus_flag) {
		if (sink_support_hlg_plus(vinfo) &&
			vd_path == VD1_PATH)
			hdr_type = HDRTYPE_HLGPLUS;
		else if (vinfo_lcd_support() ||
			(!sink_support_hlg_plus(vinfo) &&
			!sink_support_hlg(vinfo) &&
			!is_amdv_enable()))
			hdr_type = HDRTYPE_HLGPLUS;
		else
			hdr_type = HDRTYPE_HLG;
	} else if (signal_tc == 0x30 &&
		signal_cp == 9) {
		if (sink_support_hdr10_plus(vinfo) &&
			vd_path == VD1_PATH)
			hdr_type = HDRTYPE_HDR10PLUS;
		else if (vinfo_lcd_support() ||
			(!sink_support_hdr10_plus(vinfo) &&
			!sink_support_hdr(vinfo) &&
			!is_amdv_enable()))
			hdr_type = HDRTYPE_HDR10PLUS;
		else
			hdr_type = HDRTYPE_HDR10;
		if (!is_hdr10plus_enable() &&
			hdr_type == HDRTYPE_HDR10PLUS)
			hdr_type = HDRTYPE_HDR10;
	} else if (signal_tc == 16) {
		if (cuva_flag) {
			hdr_type = HDRTYPE_CUVA_HDR;
		} else {
			if (signal_cp == 9)
				hdr_type = HDRTYPE_HDR10;
			else
				hdr_type = HDRTYPE_HDR10_709;
		}
	} else if (signal_tc == 1 ||
		signal_tc == 14) {
		if (signal_cp == 9)
			hdr_type = HDRTYPE_SDR2020;
		else
			hdr_type = HDRTYPE_SDR;
	} else {
		hdr_type = HDRTYPE_SDR;
	}

	if (ext_signal_type) {
		ext_csc_type = get_ext_csc_type();
		if (hdr_type == HDRTYPE_SDR &&
			(ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC))
			hdr_type = HDRTYPE_SDR2020;

		if (hdr_type == HDRTYPE_HDR10 ||
			hdr_type == HDRTYPE_HDR10_709) {
			if (ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC)
				hdr_type = HDRTYPE_HDR10;
			else
				hdr_type = HDRTYPE_HDR10_709;
		}
	}

//	pr_csc(32, "[input_hdr_type_idx %d] 0x%x, vf_/disp_/frm_idx=%d/%d/%d\n",
//		vd_path, vf->dpss_flg, vf->index, vf->index_disp, vf->frame_index);

	pr_csc(32, "[input_hdr_type %d] type=0x%x, vf_/ext_signal_type/ext_csc=0x%x/%x/%x\n",
		vd_path, hdr_type, vf->signal_type, ext_signal_type, ext_csc_type);

	return hdr_type;
}
#endif

#ifdef CONFIG_AMLOGIC_MEDIA_DPSS
#define AMLOGIC_MEDIA_DPSS
#endif
enum hdr_type_e get_cur_source_type(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index, struct vframe_s *vf)
{
//	pr_csc(32, "[get_cur_source_type %d] vf_/disp_/frm_idx=%d/%d/%d\n",
//		vd_path, vf->index, vf->index_disp, vf->frame_index);

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vd_path == VD1_PATH &&
		is_amdv_enable() &&
		get_amdv_src_format(vd_path, vf)
		== HDRTYPE_DOVI)
		return HDRTYPE_DOVI;
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifdef AMLOGIC_MEDIA_DPSS
	if (dpss_mode)
		return get_input_hdr_type(vd_path, vf, vpp_index);
#endif
	if (vd_path >= VD_PATH_MAX)
		return UNKNOWN_SOURCE;

	return get_source_type(vd_path, vpp_index, vf);
#else
	return HDRTYPE_SDR;
#endif
}
EXPORT_SYMBOL(get_cur_source_type);

int get_hdr_module_status(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (vd_path == VD1_PATH &&
	    is_amdv_enable() &&
	    get_amdv_policy()
	    == AMDV_FOLLOW_SOURCE &&
	    get_source_type(VD1_PATH, vpp_index, NULL)
	    == HDRTYPE_SDR &&
	    sdr_process_mode[VD1_PATH]
	    == PROC_BYPASS) {
		pr_csc(16, "get video_process_status[VD%d] = MODULE BYPASS\n",
		       vd_path + 1);
		return HDR_MODULE_BYPASS;
	}
	if (support_multi_core1() &&
	    vd_path == VD2_PATH &&
	    is_amdv_enable() &&
	    get_amdv_policy()
	    == AMDV_FOLLOW_SOURCE &&
	    get_source_type(VD2_PATH, vpp_index, NULL)
	    == HDRTYPE_SDR &&
	    sdr_process_mode[VD2_PATH]
	    == PROC_BYPASS)
		return HDR_MODULE_BYPASS;
#endif
	pr_csc(16, "get video_process_status[VD%d] = %d\n",
	       vd_path + 1, video_process_status[vd_path]);

#endif
	return video_process_status[vd_path];
}
EXPORT_SYMBOL(get_hdr_module_status);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT

enum hdr_module_sel get_hdr_module(enum vd_path_e vd_path)
{
	enum hdr_module_sel hdr_module = VD1_HDR;

	switch (vd_path) {
	case VD1_PATH:
		hdr_module = VD1_HDR;
		break;
	case VD2_PATH:
		hdr_module = VD2_HDR;
		break;
	case VD3_PATH:
		hdr_module = VD3_HDR;
		break;
	case VD1_1_PATH:
		hdr_module = VD1_1_HDR;
		break;
	case VD2_1_PATH:
		hdr_module = VD2_1_HDR;
		break;
	default:
		hdr_module = VD1_HDR;
		break;
	}
	return hdr_module;
}

static bool video_layer_wait_on[VD_PATH_MAX];
bool is_video_layer_on(enum vd_path_e vd_path)
{
	bool video_on;
	if (mosaic_mode)
		vd_path = VD1_PATH;

	if (vd_path <= VD3_PATH)
		video_on = get_video_enabled(vd_path);
	else
		return false;

	if (video_on)
		video_layer_wait_on[vd_path] = false;

	return video_on ||
		video_layer_wait_on[vd_path];
}

static bool hdr10_plus_metadata_update(struct vframe_s *vf,
				       struct vinfo_s *vinfo,
				       enum vpp_matrix_csc_e csc_type,
				       struct hdr10plus_para *p)
{
	int vout_type = 0;

	if (!vf)
		return false;
	if (csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC)
		return false;
	if (vinfo->mode == VMODE_DPTX)
		vout_type = HDR_VOUT_DP;

	parser_dynamic_metadata(vf);

	if (tx_hdr10_plus_support[vout_type]) {
		hdr10_plus_hdmitx_vsif_parser(p, vf);
		pr_csc(0x10,
		       "hdr10+ vsif: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		       ((p->application_version & 0x3) << 6) |
		       ((p->targeted_max_lum & 0x1f) << 1),
		       p->average_maxrgb,
		       p->distribution_values[0],
		       p->distribution_values[1],
		       p->distribution_values[2],
		       p->distribution_values[3],
		       p->distribution_values[4],
		       p->distribution_values[5],
		       p->distribution_values[6],
		       p->distribution_values[7],
		       p->distribution_values[8],
		       ((p->num_bezier_curve_anchors & 0xf) << 4) |
		       ((p->knee_point_x >> 6) & 0xf),
		       ((p->knee_point_x & 0x3f) << 2) |
		       ((p->knee_point_y >> 8) & 0x3),
		       p->knee_point_y & 0xff,
		       p->bezier_curve_anchors[0],
		       p->bezier_curve_anchors[1],
		       p->bezier_curve_anchors[2],
		       p->bezier_curve_anchors[3],
		       p->bezier_curve_anchors[4],
		       p->bezier_curve_anchors[5],
		       p->bezier_curve_anchors[6],
		       p->bezier_curve_anchors[7],
		       p->bezier_curve_anchors[8],
		       ((p->graphics_overlay_flag & 0x1) << 7) |
		       ((p->no_delay_flag & 0x1) << 6));
	}
	//TODO: return false if meta not changed
	return true;
}

static bool cuva_metadata_update(struct vframe_s *vf,
	enum vpp_matrix_csc_e csc_type,
	struct cuva_hdr_vsif_para *vsif_paras,
	struct cuva_hdr_vs_emds_para *emds_paras,
	enum hdr_type_e source_format)
{
	//struct cuva_hdr_vsif_para vsif_para;
	//struct cuva_hdr_vs_emds_para emds_para;

	if (!vf)
		return false;
	if (csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA)
		return false;

	/* TODO: add meta update */
	parser_dynamic_metadata(vf);

	cuva_hdr_vsif_pkt_update(vsif_paras);
	cuva_hdr_emds_pkt_update(emds_paras, source_format);

	//TODO: return false if meta not changed
	return true;
}
static struct hdr10pgen_param_s hdr10pgen_param;
void hdr10_plus_process_update(int force_source_lumin,
	enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	int panel_lumin;
	struct vinfo_s *vinfo;
	int silce_mode = get_s5_slice_mode();

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
	#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
	#endif
	else
		vinfo = get_current_vinfo();

	if (vinfo) {
		if (vinfo->hdr_info.lumi_max > 0 &&
		    vinfo->hdr_info.lumi_max <= 1000)
			panel_lumin = vinfo->hdr_info.lumi_max;
		else
			panel_lumin = customer_panel_lumin;
	} else {
		panel_lumin = customer_panel_lumin;
	}

	if (force_customer_panel_lumin)
		panel_lumin = customer_panel_lumin;

	hdr10_plus_ootf_gen(panel_lumin,
			    force_source_lumin,
			    &hdr10pgen_param);
	if (vd_path == VD1_PATH) {
		if (silce_mode == VD1_1SLICE) {
			hdr10p_ebzcurve_update(VD1_HDR,
					       HDR10P_SDR,
					       &hdr10pgen_param,
					       vpp_index);
		} else if (silce_mode == VD1_2SLICE) {
			hdr10p_ebzcurve_update(VD1_HDR,
						   HDR10P_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hdr10p_ebzcurve_update(S5_VD1_SLICE1,
						   HDR10P_SDR,
						   &hdr10pgen_param,
						   vpp_index);
		} else if (silce_mode == VD1_4SLICE) {
			hdr10p_ebzcurve_update(VD1_HDR,
						   HDR10P_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hdr10p_ebzcurve_update(S5_VD1_SLICE1,
						   HDR10P_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hdr10p_ebzcurve_update(S5_VD1_SLICE2,
						   HDR10P_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hdr10p_ebzcurve_update(S5_VD1_SLICE3,
						   HDR10P_SDR,
						   &hdr10pgen_param,
						   vpp_index);
		}
	} else {
		hdr10p_ebzcurve_update(get_hdr_module(vd_path),
				       HDR10P_SDR,
				       &hdr10pgen_param,
				       vpp_index);
	}
}
EXPORT_SYMBOL(hdr10_plus_process_update);

void hlg_plus_process_update(int force_source_lumin,
	enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	int panel_lumin;
	struct vinfo_s *vinfo;
	int silce_mode = get_s5_slice_mode();

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
#endif
	else
		vinfo = get_current_vinfo();

	if (vinfo) {
		if (vinfo->hdr_info.lumi_max > 0 &&
		    vinfo->hdr_info.lumi_max <= 1000)
			panel_lumin = vinfo->hdr_info.lumi_max;
		else
			panel_lumin = customer_panel_lumin;
	} else {
		panel_lumin = customer_panel_lumin;
	}

	if (force_customer_panel_lumin)
		panel_lumin = customer_panel_lumin;

	hdr10_plus_ootf_gen(panel_lumin,
			    force_source_lumin,
			    &hdr10pgen_param);
	if (vd_path == VD1_PATH) {
		if (silce_mode == VD1_1SLICE) {
			hlgp_ebzcurve_update(VD1_HDR,
					       HLGP_SDR,
					       &hdr10pgen_param,
					       vpp_index);
		} else if (silce_mode == VD1_2SLICE) {
			hlgp_ebzcurve_update(VD1_HDR,
						   HLGP_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hlgp_ebzcurve_update(S5_VD1_SLICE1,
						   HLGP_SDR,
						   &hdr10pgen_param,
						   vpp_index);
		} else if (silce_mode == VD1_4SLICE) {
			hlgp_ebzcurve_update(VD1_HDR,
						   HLGP_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hlgp_ebzcurve_update(S5_VD1_SLICE1,
						   HLGP_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hlgp_ebzcurve_update(S5_VD1_SLICE2,
						   HLGP_SDR,
						   &hdr10pgen_param,
						   vpp_index);
			hlgp_ebzcurve_update(S5_VD1_SLICE3,
						   HLGP_SDR,
						   &hdr10pgen_param,
						   vpp_index);
		}
	} else if (vd_path == VD2_PATH) {
		hlgp_ebzcurve_update(VD2_HDR,
				       HLGP_SDR,
				       &hdr10pgen_param,
				       vpp_index);
	} else if (vd_path == VD3_PATH) {
		hlgp_ebzcurve_update(VD3_HDR,
				       HLGP_SDR,
				       &hdr10pgen_param,
				       vpp_index);
	}
}
EXPORT_SYMBOL(hlg_plus_process_update);

static void hdr10_tm_process_update(struct vframe_master_display_colour_s *p,
				    enum vd_path_e vd_path, enum vpp_index_e vpp_index)
{
	int silce_mode = get_s5_slice_mode();

	hdr10_tm_dynamic_proc(p);
	if (vd_path == VD1_PATH) {
		if (silce_mode == VD1_1SLICE) {
			hdr10_tm_update(VD1_HDR, HDR_SDR, vpp_index);
		} else if (silce_mode == VD1_2SLICE) {
			hdr10_tm_update(VD1_HDR, HDR_SDR, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE1, HDR_SDR, vpp_index);
		} else if (silce_mode == VD1_4SLICE) {
			hdr10_tm_update(VD1_HDR, HDR_SDR, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE1, HDR_SDR, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE2, HDR_SDR, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE3, HDR_SDR, vpp_index);
		}
	} else {
		hdr10_tm_update(get_hdr_module(vd_path), HDR_SDR, vpp_index);
	}
}

static void hdr10_tm_sbtm_process_update(struct vinfo_s *vinfo,
				    enum hdr_type_e source_format,
				    enum vd_path_e vd_path, enum vpp_index_e vpp_index)
{
	enum hdr_process_sel hdr_process_select;
	enum sbtm_hdr_proc_sel sbtm_proc_sel;
	struct aml_tmo_hdr_hdr_reg_sw *sbtm_hdr_tmo_reg = tmo_hdr_hdr_reg_get();

	int silce_mode = get_s5_slice_mode();

	if (!sbtm_mode_support_get() || !sbtm_mode_get() ||
		!is_sbtm_tmo_dynamic(source_format))
		return;

	if (source_format == SDR_SOURCE) {
		hdr_process_select = SDR_HDR;
		sbtm_proc_sel = SBTM_SDR_HDR_PROC;
	} else {
		hdr_process_select = HDR_HDR;
		sbtm_proc_sel = SBTM_HDR_HDR_PROC;
	}
	sbtm_hdr_tmo_reg->signal_limit = get_cur_signal_type_limited();

	sbtm_tmo_dynamic_process(vinfo, sbtm_proc_sel);
	sbtm_tmo_dynamic_process(vinfo, SBTM_OSD_PROC);
	if (vd_path == VD1_PATH) {
		if (silce_mode == VD1_1SLICE) {
			hdr10_tm_update(VD1_HDR, hdr_process_select, vpp_index);
		} else if (silce_mode == VD1_2SLICE) {
			hdr10_tm_update(VD1_HDR, hdr_process_select, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE1, hdr_process_select, vpp_index);
		} else if (silce_mode == VD1_4SLICE) {
			hdr10_tm_update(VD1_HDR, hdr_process_select, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE1, hdr_process_select, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE2, hdr_process_select, vpp_index);
			hdr10_tm_update(S5_VD1_SLICE3, hdr_process_select, vpp_index);
		}
	} else {
		hdr10_tm_update(get_hdr_module(vd_path), hdr_process_select, vpp_index);
	}

	if (chip_cls_id != TV_CHIP) {
		hdr10_tm_update(OSD1_HDR, SDR_HDR, vpp_index);
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_S7D)
			hdr10_tm_update(OSD2_HDR, SDR_HDR, vpp_index);
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_S5)
			hdr10_tm_update(OSD3_HDR, SDR_HDR, vpp_index);
	}
}

static void cuva_hdr_process_update(enum hdr_type_e src_type,
	int proc_mode, enum vd_path_e vd_path,
	struct vframe_master_display_colour_s *p,
	enum vpp_index_e vpp_index)
{
	int proc_flag = 0;
	struct aml_cuva_data_s *cuva_data = get_cuva_data();
	int silce_mode = get_s5_slice_mode();

	if (src_type == CUVA_HDR_SOURCE) {
		if (proc_mode == PROC_CUVA_TO_SDR) {
			cuva_tm_func(CUVA_HDR2SDR, p);
			proc_flag = 1;
		} else if (proc_mode == PROC_CUVA_TO_HDR) {
			cuva_tm_func(CUVA_HDR2HDR10, p);
			proc_flag = 1;
		}
	} else if (src_type == CUVA_HLG_SOURCE) {
		if (proc_mode == PROC_CUVAHLG_TO_SDR) {
			cuva_tm_func(CUVA_HLG2SDR, p);
			proc_flag = 1;
		} else if (proc_mode == PROC_CUVAHLG_TO_HLG) {
			cuva_tm_func(CUVA_HLG2HLG, p);
			proc_flag = 1;
		} else if (proc_mode == PROC_CUVAHLG_TO_HDR) {
			cuva_tm_func(CUVA_HLG2HDR10, p);
			proc_flag = 1;
		}
	}
	if (!proc_flag || !cuva_data->cuva_hdr_alg)
		return;

	if (is_meson_g12a_cpu() || is_meson_g12b_cpu())
		cuva_data->ic_type = IC_G12A;
	if (chip_type_id > chip_t6d)
		cuva_data->ic_type = IC_NEW;

	cuva_data->cuva_hdr_alg(cuva_data);

	if (src_type == CUVA_HDR_SOURCE) {
		if (proc_mode == PROC_CUVA_TO_SDR) {
			if (vd_path == VD1_PATH) {
				if (silce_mode == VD1_1SLICE) {
					cuva_hdr_update(VD1_HDR, CUVA_SDR, vpp_index);
				} else if (silce_mode == VD1_2SLICE) {
					cuva_hdr_update(VD1_HDR, CUVA_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVA_SDR, vpp_index);
				} else if (silce_mode == VD1_4SLICE) {
					cuva_hdr_update(VD1_HDR, CUVA_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVA_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE2, CUVA_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE3, CUVA_SDR, vpp_index);
				}
			} else {
				cuva_hdr_update(get_hdr_module(vd_path), CUVA_SDR, vpp_index);
			}
		} else if (proc_mode == PROC_CUVA_TO_HDR) {
			if (vd_path == VD1_PATH) {
				if (silce_mode == VD1_1SLICE) {
					cuva_hdr_update(VD1_HDR, CUVA_HDR, vpp_index);
				} else if (silce_mode == VD1_2SLICE) {
					cuva_hdr_update(VD1_HDR, CUVA_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVA_HDR, vpp_index);
				} else if (silce_mode == VD1_4SLICE) {
					cuva_hdr_update(VD1_HDR, CUVA_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVA_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE2, CUVA_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE3, CUVA_HDR, vpp_index);
				}
			} else {
				cuva_hdr_update(get_hdr_module(vd_path), CUVA_HDR, vpp_index);
			}
		}
	} else if (src_type == CUVA_HLG_SOURCE) {
		if (proc_mode == PROC_CUVAHLG_TO_SDR) {
			if (vd_path == VD1_PATH) {
				if (silce_mode == VD1_1SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_SDR, vpp_index);
				} else if (silce_mode == VD1_2SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVAHLG_SDR, vpp_index);
				} else if (silce_mode == VD1_4SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVAHLG_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE2, CUVAHLG_SDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE3, CUVAHLG_SDR, vpp_index);
				}
			} else {
				cuva_hdr_update(get_hdr_module(vd_path), CUVAHLG_SDR, vpp_index);
			}
		} else if (proc_mode == PROC_CUVAHLG_TO_HLG) {
			if (vd_path == VD1_PATH) {
				if (silce_mode == VD1_1SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_HLG, vpp_index);
				} else if (silce_mode == VD1_2SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_HLG, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVAHLG_HLG, vpp_index);
				}  else if (silce_mode == VD1_4SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_HLG, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVAHLG_HLG, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE2, CUVAHLG_HLG, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE3, CUVAHLG_HLG, vpp_index);
				}
			} else {
				cuva_hdr_update(get_hdr_module(vd_path), CUVAHLG_HLG, vpp_index);
			}
		} else if (proc_mode == PROC_CUVAHLG_TO_HDR) {
			if (vd_path == VD1_PATH) {
				if (silce_mode == VD1_1SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_HDR, vpp_index);
				} else if (silce_mode == VD1_2SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVAHLG_HDR, vpp_index);
				} else if (silce_mode == VD1_4SLICE) {
					cuva_hdr_update(VD1_HDR, CUVAHLG_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE1, CUVAHLG_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE2, CUVAHLG_HDR, vpp_index);
					cuva_hdr_update(S5_VD1_SLICE3, CUVAHLG_HDR, vpp_index);
				}
			} else {
				cuva_hdr_update(get_hdr_module(vd_path), CUVAHLG_HDR, vpp_index);
			}
		}
	}
}

static struct hdr10plus_para hdmitx_hdr10plus_params[VD_PATH_MAX];
static int hdr10_plus_pkt_update;
static bool hdr10_plus_pkt_on;
/* 0: no delay, 1:delay one frame, >1:delay one frame and repeat */
static uint hdr10_plus_pkt_delay = 1;
static struct hdr10plus_para cur_hdr10plus_params;
static struct master_display_info_s cur_send_info;
static int tx_pkt_update;
static bool tx_pkt_on;
static union tx_packet cur_tx_pkt;

uint get_hdr10_plus_pkt_delay(void)
{
	return hdr10_plus_pkt_delay;
}
EXPORT_SYMBOL(get_hdr10_plus_pkt_delay);

static int cuva_pkt_update;
static bool cuva_pkt_on;
static struct cuva_hdr_vsif_para hdmitx_vsif_params[VD_PATH_MAX];
static struct cuva_hdr_vs_emds_para hdmitx_edms_params[VD_PATH_MAX];
static struct cuva_hdr_vsif_para cur_cuva_params;
static struct cuva_hdr_vs_emds_para cur_edms_params;
static uint cuva_pkt_delay = 1; // should set 1, 0 is ok

uint get_cuva_pkt_delay(void)
{
	return cuva_pkt_delay;
}
EXPORT_SYMBOL(get_cuva_pkt_delay);

void pkt_delay_flag_init(void)
{
	if (pkt_adv_chip()) {
		hdr10_plus_pkt_delay = 0;
		cuva_pkt_delay = 0;
	}
}

enum cuva_mode_type_e get_tx_cuva_mode(struct vinfo_s *vinfo)
{
	enum cuva_mode_type_e mode = CUVA_SPECIAL_NO;

	if (vinfo->hdr_info.cuva_info.monitor_mode_sup == 1) {
		if (vinfo->hdr_info.cuva_info.rx_mode_sup == 0)
			mode = CUVA_MONITOR; //monitor
		else if (vinfo->hdr_info.cuva_info.rx_mode_sup == 1)
			mode = CUVA_AUTO; //monitor and receiver
	} else {
		if (vinfo->hdr_info.cuva_info.rx_mode_sup == 1)
			mode = CUVA_RECEIVER; //receiver
	}

	if (cuva_dbg_mode)
		mode = tx_cuva_mode;

	return mode;
}
EXPORT_SYMBOL(get_tx_cuva_mode);

void tx_update_pkt(bool enable, void *tx_ptk, enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	struct vout_device_s *vdev = NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
	#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
	#endif
	else
		vinfo = get_current_vinfo();

	if (!vinfo)
		return;
	if (vinfo->mode != VMODE_DPTX)
		return;
	vdev = vinfo->vout_device;
	if (!vdev ||
		!vdev->disable_tx_packet)
		return;

	tx_pkt_on = enable;
	memcpy((void *)&cur_tx_pkt, tx_ptk, sizeof(union tx_packet));
	if (tx_pkt_on) {
		tx_pkt_update = 1;
		pr_csc(2, "update tx_pkt on\n");
	} else {
		if (!vdev->disable_tx_packet)
			return;
		vdev->disable_tx_packet(vdev->tx_instance, &cur_tx_pkt);
		tx_pkt_update = 0;
		pr_csc(2, "update tx_pkt: disable type(%d)\n", cur_tx_pkt.any.type);
	}
}

void send_tx_pkt(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	struct vout_device_s *vdev = NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
	#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
	#endif
	else
		vinfo = get_current_vinfo();

	if (!vinfo)
		return;
	if (vinfo->mode != VMODE_DPTX)
		return;
	vdev = vinfo->vout_device;
	if (!vdev ||
		!vdev->enable_tx_packet)
		return;

	if (tx_pkt_update) {
		vdev->enable_tx_packet(vdev->tx_instance, &cur_tx_pkt);
		tx_pkt_update = 0;
		pr_csc(2, "vd%d:send tx pkt type(%d)\n", vd_path, cur_tx_pkt.any.type);
	}
}

void update_hdr10_plus_pkt(bool enable,
			   void *hdr10plus_params,
			   void *send_info,
			   enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	struct vout_device_s *vdev = NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
	#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
	#endif
	else
		vinfo = get_current_vinfo();

	if (vinfo && vinfo->mode != VMODE_HDMI)
		return;

	if (vinfo && vinfo->vout_device) {
		vdev = vinfo->vout_device;
		if (!vdev)
			return;
		if (!vdev->fresh_tx_hdr_pkt)
			return;
		if (!vdev->fresh_tx_hdr10plus_pkt)
			return;
	}

	hdr10_plus_pkt_on = enable;
	if (hdr10_plus_pkt_on && hdr10plus_params && send_info) {
		memcpy((void *)&cur_hdr10plus_params, hdr10plus_params,
		       sizeof(struct hdr10plus_para));
		memcpy((void *)&cur_send_info, send_info,
		       sizeof(struct master_display_info_s));
		hdr10_plus_pkt_update = HDRPLUS_PKT_UPDATE;
		pr_csc(2, "update hdr10_plus_pkt on\n");
	} else {
		if (!vdev)
			return;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		if ((get_amdv_policy() == AMDV_FOLLOW_SINK) &&
		    sink_support_hdr(vinfo) &&
		    (!sink_support_dv(vinfo))) {
			pr_csc(2, "update hdr10_plus_pkt: DISABLE_VSIF\n");
			vdev->fresh_tx_hdr10plus_pkt(vdev->tx_instance, HDR10_PLUS_DISABLE_VSIF,
						     &cur_hdr10plus_params);
		} else {
#endif
			pr_csc(2, "update hdr10_plus_pkt: ZERO_VSIF\n");
			vdev->fresh_tx_hdr_pkt(vdev->tx_instance, send_info);
			vdev->fresh_tx_hdr10plus_pkt(vdev->tx_instance, HDR10_PLUS_ZERO_VSIF,
						     &cur_hdr10plus_params);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		}
#endif
		hdr10_plus_pkt_update = HDRPLUS_PKT_IDLE;
		pr_csc(2, "update hdr10_plus_pkt off\n");
	}
}
EXPORT_SYMBOL(update_hdr10_plus_pkt);

void update_cuva_pkt(bool enable,
	void *cuva_params,
	void *edms_params,
	void *send_info,
	enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	struct vout_device_s *vdev = NULL;
	bool follow_sink;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
#endif
	else
		vinfo = get_current_vinfo();

	if (!vinfo)
		return;

	if (vinfo->mode != VMODE_HDMI)
		return;

	if (vinfo && vinfo->vout_device) {
		vdev = vinfo->vout_device;
		if (!vdev)
			return;
		if (!vdev->fresh_tx_cuva_hdr_vsif)
			return;
		if (!vdev->fresh_tx_cuva_hdr_vs_emds)
			return;
	}

	cuva_pkt_on = enable;
	if (cuva_pkt_on && cuva_params && edms_params && send_info) {
		memcpy((void *)&cur_cuva_params, cuva_params,
			sizeof(struct cuva_hdr_vsif_para));
		memcpy((void *)&cur_edms_params, edms_params,
			sizeof(struct cuva_hdr_vs_emds_para));
		memcpy((void *)&cur_send_info, send_info,
					sizeof(struct master_display_info_s));
		cuva_pkt_update = CUVA_PKT_UPDATE;
		pr_csc(2, "%s on\n", __func__);
	} else {
		if (!vdev)
			return;
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		follow_sink = (get_amdv_policy() ==
			AMDV_FOLLOW_SINK);
#else
		follow_sink = (get_hdr_policy() == 0);
#endif
		if (follow_sink &&
		    (sink_hdr_support(vinfo) & CUVA_SUPPORT) &&
		    (!sink_support_dv(vinfo))) {
			pr_csc(2, "%s: DISABLE_VSIF\n", __func__);
			if (get_tx_cuva_mode(vinfo) == CUVA_MONITOR)
				vdev->fresh_tx_cuva_hdr_vsif(vdev->tx_instance, NULL);
			else if (get_tx_cuva_mode(vinfo) == CUVA_RECEIVER ||
				get_tx_cuva_mode(vinfo) == CUVA_AUTO)
				vdev->fresh_tx_cuva_hdr_vs_emds(vdev->tx_instance, NULL);
		} else {
			pr_csc(2, "%s: ZERO_VSIF\n", __func__);
			if (vdev->fresh_tx_hdr_pkt)
				vdev->fresh_tx_hdr_pkt(vdev->tx_instance, send_info);
			if (vdev->fresh_tx_cuva_hdr_vsif)
				vdev->fresh_tx_cuva_hdr_vsif(vdev->tx_instance, NULL);
			if (vdev->fresh_tx_cuva_hdr_vs_emds)
				vdev->fresh_tx_cuva_hdr_vs_emds(vdev->tx_instance, NULL);
		}
		cuva_pkt_update = CUVA_PKT_IDLE;
		pr_csc(2, "%s off\n", __func__);
	}
}
EXPORT_SYMBOL(update_cuva_pkt);

void send_hdr10_plus_pkt(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	struct vout_device_s *vdev = NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
	#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
	#endif
	else
		vinfo = get_current_vinfo();

	if (vinfo && vinfo->mode != VMODE_HDMI)
		return;

	if (vinfo && vinfo->vout_device) {
		vdev = vinfo->vout_device;
		if (!vdev)
			return;
		if (!vdev->fresh_tx_hdr_pkt)
			return;
		if (!vdev->fresh_tx_hdr10plus_pkt)
			return;
	}
	if (hdr10_plus_pkt_update == HDRPLUS_PKT_UPDATE) {
		if (!vdev)
			return;
		vdev->fresh_tx_hdr_pkt(vdev->tx_instance, &cur_send_info);
		vdev->fresh_tx_hdr10plus_pkt(vdev->tx_instance, hdr10_plus_pkt_on,
					     &cur_hdr10plus_params);
		if (get_hdr10_plus_pkt_delay() > 1)
			hdr10_plus_pkt_update = HDRPLUS_PKT_REPEAT;
		else
			hdr10_plus_pkt_update = HDRPLUS_PKT_IDLE;
		pr_csc(2, "send hdr10_plus_pkt update\n");
	} else if ((hdr10_plus_pkt_update == HDRPLUS_PKT_REPEAT) &&
		(get_hdr10_plus_pkt_delay() > 1)) {
		if (!vdev)
			return;
		vdev->fresh_tx_hdr_pkt(vdev->tx_instance, &cur_send_info);
		vdev->fresh_tx_hdr10plus_pkt(vdev->tx_instance, hdr10_plus_pkt_on,
					     &cur_hdr10plus_params);
		pr_csc(2, "send hdr10_plus_pkt repeat\n");
	}
}
EXPORT_SYMBOL(send_hdr10_plus_pkt);

void send_cuva_pkt(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	struct vinfo_s *vinfo;
	struct vout_device_s *vdev = NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
#endif
	else
		vinfo = get_current_vinfo();

	if (vinfo && vinfo->mode != VMODE_HDMI)
		return;

	if (vinfo && vinfo->vout_device) {
		vdev = vinfo->vout_device;
		if (!vdev)
			return;
		if (!vdev->fresh_tx_hdr_pkt)
			return;
		if (!vdev->fresh_tx_cuva_hdr_vsif)
			return;
		if (!vdev->fresh_tx_cuva_hdr_vs_emds)
			return;
	}
	if (cuva_pkt_update == CUVA_PKT_UPDATE) {
		if (!vdev)
			return;

		if ((get_cuva_mode() == CUVA_MONITOR) ||
			(get_cuva_mode() == CUVA_AUTO &&
			get_tx_cuva_mode(vinfo) == CUVA_MONITOR)) {
			vdev->fresh_tx_hdr_pkt(vdev->tx_instance, NULL);
			vdev->fresh_tx_cuva_hdr_vsif(vdev->tx_instance, &cur_cuva_params);
		} else if (output_format == BT2020YUV_BT2020RGB_CUVA) {
			vdev->fresh_tx_hdr_pkt(vdev->tx_instance, NULL);
			vdev->fresh_tx_cuva_hdr_vs_emds(vdev->tx_instance, &cur_edms_params);
		} else {
			vdev->fresh_tx_hdr_pkt(vdev->tx_instance, &cur_send_info);
		}

		if (get_cuva_pkt_delay() > 1)
			cuva_pkt_update = CUVA_PKT_REPEAT;
		else
			cuva_pkt_update = CUVA_PKT_IDLE;
		pr_csc(2, "%s update cuva_pkt_update = %d\n",
			__func__,
			cuva_pkt_update);
	} else if ((cuva_pkt_update == CUVA_PKT_REPEAT) &&
		(get_cuva_pkt_delay() > 1)) {
		if (!vdev)
			return;

		if ((get_cuva_mode() == CUVA_MONITOR) ||
			(get_cuva_mode() == CUVA_AUTO &&
			get_tx_cuva_mode(vinfo) == CUVA_MONITOR))
			vdev->fresh_tx_cuva_hdr_vsif(vdev->tx_instance, &cur_cuva_params);
		else if (output_format == BT2020YUV_BT2020RGB_CUVA)
			vdev->fresh_tx_cuva_hdr_vs_emds(vdev->tx_instance, &cur_edms_params);
		else
			vdev->fresh_tx_hdr_pkt(vdev->tx_instance, &cur_send_info);

		pr_csc(2, "%s repeat cuva_pkt_update = %d\n",
			__func__,
			cuva_pkt_update);
	}
}
EXPORT_SYMBOL(send_cuva_pkt);

static int notify_vd_signal_to_amvideo(struct vd_signal_info_s *vd_signal,
	enum vpp_index_e vpp_index)
{
	static int pre_signal = -1;

	if (vpp_index != VPP_TOP0 &&
		vpp_index != VPP_PRE_VS)
		return -1;

#ifdef CONFIG_AMLOGIC_MEDIA_VIDEO
	if (pre_signal != vd_signal->signal_type) {
		vd_signal->vd1_signal_type =
			vd_signal->signal_type;
		vd_signal->vd2_signal_type =
			vd_signal->signal_type;
		pr_csc(8,
			"%s:line=%d, signal_type=%x, vd1_signal_type=%x, vd2_signal_type=%x\n",
			__func__, __LINE__,
			vd_signal->signal_type,
			vd_signal->vd1_signal_type,
			vd_signal->vd2_signal_type);
		amvideo_notifier_call_chain
			(AMVIDEO_UPDATE_SIGNAL_MODE,
			(void *)vd_signal);
	}
#endif
	pre_signal = vd_signal->signal_type;
	return 0;
}

static void hdr_tx_pkt_cb(struct vinfo_s *vinfo,
	int signal_change_flag,
	enum vpp_matrix_csc_e csc_type,
	struct vframe_master_display_colour_s *p,
	int *hdmi_scs_type_changed,
	struct hdr10plus_para *hdmitx_hdr10plus_param,
	struct cuva_hdr_vsif_para *hdmitx_vsif_param,
	struct cuva_hdr_vs_emds_para *hdmitx_edms_param,
	enum vd_path_e vd_path, enum vpp_index_e vpp_index)
{
	struct vout_device_s *vdev = NULL;
	void (*f_h10)(void *tx_instance, unsigned int flag,
		      struct hdr10plus_para *data);
	void (*f_h)(void *tx_instance, struct master_display_info_s *data);
	struct hdr10plus_para *h10_para;
	struct master_display_info_s send_info;
	struct vd_signal_info_s vd_signal;

	memset(&send_info, 0, sizeof(send_info));
	memset(&vd_signal, 0, sizeof(vd_signal));

	f_h = NULL;
	f_h10 = NULL;
	h10_para = NULL;

	if (vinfo->vout_device)
		vdev = vinfo->vout_device;

	if (vdev) {
		f_h = vdev->fresh_tx_hdr_pkt;
		f_h10 = vdev->fresh_tx_hdr10plus_pkt;
		h10_para = hdmitx_hdr10plus_param;
	}

	if (!vinfo_lcd_support() &&
	    ((sink_hdr_support(vinfo) &
	    (HDR_SUPPORT | HLG_SUPPORT)) ||
	     (signal_change_flag & SIG_HDR_SUPPORT) ||
	     (signal_change_flag & SIG_HLG_SUPPORT) ||
	     /*hdr10 plus*/
	     tx_hdr10_plus_support[0] ||
	     (signal_change_flag & SIG_HDR10_PLUS_MODE))) {
		if (sdr_process_mode[vd_path] &&
		    csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* sdr source convert to hdr */
			/* send hdr info */
			/* use the features to describe source info */
			send_info.features =
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/* color available */
					| (9 << 16)	/* bt2020 */
					| (16 << 8)	/* bt2020-10 */
					| (10 << 0);	/* bt2020c */
			amvecm_cp_hdr_info(&send_info, p);
			if (vdev) {
				if (f_h)
					f_h(vdev->tx_instance, &send_info);
			}

			if (cur_csc_type[vd_path] ==
				VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC) {
				if (vdev) {
					if (f_h10)
						f_h10(vdev->tx_instance, 0,
						      h10_para);
				}
			}

			vd_signal.signal_type = SIGNAL_HDR10PLUS;
			notify_vd_signal_to_amvideo(&vd_signal, vpp_index);

			if (hdmi_csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB) {
				hdmi_csc_type =
				VPP_MATRIX_BT2020YUV_BT2020RGB;
				*hdmi_scs_type_changed = 1;
			}
		} else if (hdr_process_mode[vd_path] == PROC_BYPASS &&
			   hlg_process_mode[vd_path] == PROC_BYPASS &&
			   csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* source is hdr, send hdr info */
			/* use the features to describe source info */
			send_info.features =
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					/* bt2020 */
					| (signal_color_primaries << 16)
					/* bt2020-10 */
					| (signal_transfer_characteristic << 8)
					| (10 << 0);	/* bt2020c */
			amvecm_cp_hdr_info(&send_info, p);
			if (vdev) {
				if (f_h)
					f_h(vdev->tx_instance, &send_info);
			}
			vd_signal.signal_type = SIGNAL_HDR10;
			notify_vd_signal_to_amvideo(&vd_signal, vpp_index);

			if (hdmi_csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB) {
				hdmi_csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
				*hdmi_scs_type_changed = 1;
			}
		} else if (hdr_process_mode[vd_path] == PROC_BYPASS &&
			   hlg_process_mode[vd_path] == PROC_MATCH &&
			   csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* source is hdr, send hdr info */
			/* use the features to describe source info */
			if (get_hdr_type() & HLG_FLAG) {
				send_info.features =
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					/* bt2020 */
					| (9 << 16)
					/* bt2020-10 */
					| (16 << 8)
					| (10 << 0);	/* bt2020c */
				vd_signal.signal_type = SIGNAL_HLG;
			} else {
				send_info.features =
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					/* bt2020 */
					| (signal_color_primaries << 16)
					/* bt2020-10 */
					| (signal_transfer_characteristic << 8)
					| (10 << 0);	/* bt2020c */
				vd_signal.signal_type = SIGNAL_HDR10;
			}
			amvecm_cp_hdr_info(&send_info, p);
			if (vdev) {
				if (f_h)
					f_h(vdev->tx_instance, &send_info);
			}
			notify_vd_signal_to_amvideo(&vd_signal, vpp_index);

			if (hdmi_csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB) {
				hdmi_csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
				*hdmi_scs_type_changed = 1;
			}
		} else if (hdr_process_mode[vd_path] == PROC_MATCH &&
			   hlg_process_mode[vd_path] == PROC_BYPASS &&
			   csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) {
			/* source is hdr, send hdr info */
			/* use the features to describe source info */
			if (get_hdr_type() & HLG_FLAG) {
				send_info.features =
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					/* bt2020 */
					| (signal_color_primaries << 16)
					/* bt2020-10 */
					| (signal_transfer_characteristic << 8)
					| (10 << 0);	/* bt2020c */
				vd_signal.signal_type = SIGNAL_HLG;
			} else {
				send_info.features =
					/* default 709 full */
					(0 << 30) /*sdr output 709*/
					| (1 << 29) /*video available*/
					| (5 << 26) /* unspecified */
					| (0 << 25) /* limit */
					| (1 << 24) /*color available*/
					| (1 << 16) /* bt709 */
					| (1 << 8)	/* bt709 */
					| (1 << 0); /* bt709 */
				vd_signal.signal_type = SIGNAL_HDR10;
			}
			amvecm_cp_hdr_info(&send_info, p);
			if (vdev) {
				if (f_h)
					f_h(vdev->tx_instance, &send_info);
			}
			notify_vd_signal_to_amvideo(&vd_signal, vpp_index);
			if (hdmi_csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB) {
				hdmi_csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
				*hdmi_scs_type_changed = 1;
			}
		} else if (hdr10_plus_process_mode[vd_path] == 0 &&
			   csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC) {
			/* source is hdr10+, send hdr10 drm packet as well*/
			/* use the features to describe source info */
			send_info.features =
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					/* bt2020 */
					| (signal_color_primaries << 16)
					| (16 << 8)     /* Always HDR10 */
					| (10 << 0);	/* bt2020c */
			amvecm_cp_hdr_info(&send_info, p);
			if (vdev) {
				/* source is hdr10 plus, send hdr10 plus info */
				if (get_hdr10_plus_pkt_delay()) {
					update_hdr10_plus_pkt(true,
							      h10_para,
							      &send_info,
							      vpp_index);
				} else {
					/* send HDR10 DRM packet */
					if (f_h)
						f_h(vdev->tx_instance, &send_info);
					/* send hdr10 plus info */
					if (f_h10)
						f_h10(vdev->tx_instance, 1, h10_para);
				}
				vd_signal.signal_type = SIGNAL_HDR10PLUS;
				notify_vd_signal_to_amvideo(&vd_signal, vpp_index);
			}
			if (hdmi_csc_type != VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC) {
				hdmi_csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC;
				*hdmi_scs_type_changed = 1;
			}
		} else if ((cuva_hdr_process_mode[vd_path] == 0) &&
			(csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA)) {
			/* source is cuva, send cuva packet as well*/
			/* source is cuva, send cuva info */
			send_info.features =
				(1 << 31)	/*cuva*/
				| (0 << 30) /*sdr output 709*/
				| (1 << 29)	/*video available*/
				| (5 << 26)	/* unspecified */
				| (0 << 25)	/* limit */
				| (1 << 24)	/* color available */
				| (9 << 16)	/* bt2020 */
				| (16 << 8)	/* bt2020-10 */
				| (10 << 0);	/* bt2020c */
			amvecm_cp_hdr_info(&send_info, p);
			if (get_cuva_pkt_delay() && vdev) {
				update_cuva_pkt(true,
					hdmitx_vsif_param,
					hdmitx_edms_param,
					&send_info,
					vpp_index);
			} else {
					/* send cuva packet */
				if (vinfo->hdr_info.cuva_info.monitor_mode_sup == 1) {
					if (vdev && vdev->fresh_tx_cuva_hdr_vsif)
						vdev->fresh_tx_cuva_hdr_vsif
						(vdev->tx_instance, hdmitx_vsif_param);
				} else {
					if (vdev && vdev->fresh_tx_cuva_hdr_vs_emds)
						vdev->fresh_tx_cuva_hdr_vs_emds
						(vdev->tx_instance, hdmitx_edms_param);
				}
			}
			vd_signal.signal_type = SIGNAL_CUVA;
			notify_vd_signal_to_amvideo(&vd_signal, vpp_index);
			if (hdmi_csc_type !=
				VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA) {
				hdmi_csc_type =
					VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA;
				*hdmi_scs_type_changed = 1;
			}
		} else {
			/* sdr source send normal info*/
			/* use the features to describe source info */
			if (((sink_hdr_support(vinfo) & HDR_SUPPORT) ||
			     (sink_hdr_support(vinfo) & HLG_SUPPORT)) &&
			     csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB &&
			     tx_op_color_primary)
				send_info.features =
					/* default 709 limit */
					(1 << 30) /*sdr output 2020*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					| (1 << 16)	/* bt709 */
					| (1 << 8)	/* bt709 */
					| (1 << 0);	/* bt709 */
			else
				send_info.features =
					/* default 709 limit */
					(0 << 30) /*sdr output 709*/
					| (1 << 29)	/*video available*/
					| (5 << 26)	/* unspecified */
					| (0 << 25)	/* limit */
					| (1 << 24)	/*color available*/
					| (1 << 16)	/* bt709 */
					| (1 << 8)	/* bt709 */
					| (1 << 0);	/* bt709 */
			amvecm_cp_hdr_info(&send_info, p);
			if (cur_csc_type[vd_path] <= VPP_MATRIX_BT2020YUV_BT2020RGB) {
				if (vdev) {
					if (f_h)
						f_h(vdev->tx_instance, &send_info);
				}
			} else if (cur_csc_type[vd_path] ==
				   VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC) {
				if (vdev) {
					if (f_h)
						f_h(vdev->tx_instance, &send_info);
					if (f_h10)
						f_h10(vdev->tx_instance, 0, h10_para);
				}
			} else if (cur_csc_type[vd_path] == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA) {
				if (vinfo->hdr_info.cuva_info.monitor_mode_sup == 1) {
					if (vdev && vdev->fresh_tx_cuva_hdr_vsif)
						vdev->fresh_tx_cuva_hdr_vsif(vdev->tx_instance,
							NULL);
				} else {
					if (vdev && vdev->fresh_tx_cuva_hdr_vs_emds)
						vdev->fresh_tx_cuva_hdr_vs_emds(vdev->tx_instance,
							NULL);
				}
			}
			vd_signal.signal_type = SIGNAL_SDR;
			notify_vd_signal_to_amvideo(&vd_signal, vpp_index);
			if (hdmi_csc_type != VPP_MATRIX_YUV709_RGB) {
				hdmi_csc_type = VPP_MATRIX_YUV709_RGB;
				*hdmi_scs_type_changed = 1;
			}
		}
	}
}

static void video_process(struct vframe_s *vf,
			  enum vpp_matrix_csc_e csc_type,
			  int signal_change_flag,
			  struct vinfo_s *vinfo,
			  struct vframe_master_display_colour_s *p,
			  enum vd_path_e vd_path,
			  enum hdr_type_e *source_type,
			  enum vpp_index_e vpp_index)
{
	int need_adjust_contrast_saturation = 0;

	/* decided by edid or panel info or user setting */
	if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
	    hdr_process_mode[vd_path] == PROC_MATCH &&
	    hlg_process_mode[vd_path] == PROC_MATCH) {
		/* hdr->sdr hlg->sdr */
		if ((signal_change_flag &
		     (SIG_CS_CHG |
		      SIG_PRI_INFO |
		      SIG_KNEE_FACTOR |
		      SIG_HDR_MODE |
		      SIG_HDR_SUPPORT |
		      SIG_HLG_MODE |
		      SIG_HDR_OOTF_CHG |
		      SIG_CUVA_HDR_MODE)) ||
		    cur_csc_type[vd_path] < VPP_MATRIX_BT2020YUV_BT2020RGB) {
			if (get_hdr_type() & HLG_FLAG)
				need_adjust_contrast_saturation =
					hlg_process(csc_type, vinfo, p,
						    vd_path, source_type, vpp_index);
			else
				need_adjust_contrast_saturation =
				hdr_process(csc_type, vinfo, p, vd_path,
					    source_type,
					    vpp_index);
			pr_csc(1, "vd_path = %d\n"
				"hdr_process_mode = 0x%x\n"
				"hlg_process_mode = 0x%x.\n",
				vd_path + 1,
				hdr_process_mode[vd_path],
				hlg_process_mode[vd_path]);
		}
	} else if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
		   hdr_process_mode[vd_path] == PROC_BYPASS &&
		   hlg_process_mode[vd_path] == PROC_MATCH) {
		/* hdr->hdr hlg->hdr*/
		if ((signal_change_flag &
		     (SIG_CS_CHG |
		      SIG_PRI_INFO |
		      SIG_KNEE_FACTOR |
		      SIG_HDR_MODE |
		      SIG_HDR_SUPPORT |
		      SIG_HLG_MODE |
		      SIG_HDR_OOTF_CHG)) ||
		    cur_csc_type[vd_path] < VPP_MATRIX_BT2020YUV_BT2020RGB) {
			if (get_hdr_type() & HLG_FLAG)
				hlg_hdr_process(csc_type, vinfo, p, vd_path, vpp_index);
			else
				bypass_hdr_process(csc_type, vinfo, p,
						   vd_path, source_type, vpp_index);
			pr_csc(1, "vd_path = %d\n"
			       "\thdr_process_mode = 0x%x\n"
			       "\thlg_process_mode = 0x%x.\n",
			       vd_path + 1,
			       hdr_process_mode[vd_path],
			       hlg_process_mode[vd_path]);
		}
	} else if ((csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) &&
		(hdr_process_mode[vd_path] == PROC_MATCH) &&
		(hlg_process_mode[vd_path] == PROC_BYPASS)) {
		/* hdr->sdr hlg->hlg*/
		if ((signal_change_flag &
		     (SIG_CS_CHG |
		      SIG_PRI_INFO |
		      SIG_KNEE_FACTOR |
		      SIG_HDR_MODE |
		      SIG_HDR_SUPPORT |
		      SIG_HLG_MODE |
		      SIG_HDR_OOTF_CHG)) ||
		    cur_csc_type[vd_path] < VPP_MATRIX_BT2020YUV_BT2020RGB) {
			if (get_hdr_type() & HLG_FLAG)
				bypass_hdr_process(csc_type, vinfo, p,
						   vd_path, source_type, vpp_index);
			else
				need_adjust_contrast_saturation =
					hdr_process(csc_type, vinfo, p,
						    vd_path, source_type, vpp_index);
			pr_csc(1, "vd_path = %d\n"
				"\thdr_process_mode = 0x%x\n"
				"\thlg_process_mode = 0x%x.\n",
				vd_path + 1,
				hdr_process_mode[vd_path],
				hlg_process_mode[vd_path]);
		}
	} else if ((csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB) &&
		(hdr_process_mode[vd_path] == PROC_BYPASS) &&
		(hlg_process_mode[vd_path] == PROC_BYPASS)) {
		/* hdr->hdr hlg->hlg*/
		if ((signal_change_flag &
		     (SIG_CS_CHG |
		      SIG_PRI_INFO |
		      SIG_KNEE_FACTOR |
		      SIG_HDR_MODE |
		      SIG_HDR_SUPPORT |
		      SIG_HLG_MODE |
		      SIG_HDR_OOTF_CHG)) ||
		    cur_csc_type[vd_path] < VPP_MATRIX_BT2020YUV_BT2020RGB) {
			bypass_hdr_process(csc_type, vinfo, p,
					   vd_path, source_type, vpp_index);
			pr_csc(1, "vd_path = %d\n"
				"bypass_hdr_process: 0x%x, 0x%x.\n",
				vd_path + 1,
				hdr_process_mode[vd_path],
				hlg_process_mode[vd_path]);
		}
	} else if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC) {
		if ((signal_change_flag & SIG_HDR10_PLUS_MODE) ||
		    cur_csc_type[vd_path] !=
		    VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC) {
			// TODO: hdr10_plus_process(vf, mode, vd_path);
			if (hdr10_plus_process_mode[vd_path] == PROC_MATCH) {
				hdr10p_process(csc_type, vinfo, p, vd_path, source_type, vpp_index);
				/* hdr10_plus_process(vf); */
			} else {
				bypass_hdr_process(csc_type, vinfo, p,
						   vd_path, source_type, vpp_index);
			}
		}
		pr_csc(1, "vd_path = %d\nhdr10_plus_process.\n",
		       vd_path + 1);
	} else {
		if (csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB &&
		    sdr_process_mode[vd_path]) {
			/* for gxl and gxm SDR to HDR process */
			sdr_hdr_process(csc_type,
					vinfo, p, vd_path, source_type, vpp_index);
		} else {
			/* for gxtvbb and gxl HDR bypass process */
			if (((vinfo->hdr_info.hdr_support & HDR_SUPPORT) ||
			     (vinfo->hdr_info.hdr_support & HLG_SUPPORT)) &&
			    csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB &&
			    tx_op_color_primary) {
				set_bt2020csc_process(csc_type,
						      vinfo, p, vd_path);
			} else {
				bypass_hdr_process(csc_type,
						   vinfo, p,
						   vd_path, source_type,
						   vpp_index);
			}
			pr_csc(1, "vd_path = %d\n"
			       "\tcsc_type = 0x%x\n"
			       "\thdr_process_mode = %d.\n"
			       "\thlg_process_mode = %d.\n"
			       "\thdr10_plus_process_mode = %d.\n",
			       vd_path + 1,
			       csc_type,
			       hdr_process_mode[vd_path],
			       hlg_process_mode[vd_path],
			       hdr10_plus_process_mode[vd_path]);
		}
	}

	if (get_cpu_type() >= MESON_CPU_MAJOR_ID_G12A) {
		if (!(vinfo->mode == VMODE_LCD || vinfo->mode == VMODE_eDP ||
			vinfo->mode == VMODE_DUMMY_ENCP)) {
			if (vpp_index == VPP_TOP1)
				mtx_setting(VPP1_POST2_MTX, MATRIX_NULL, MTX_OFF);
			else if (vpp_index == VPP_TOP2)
				mtx_setting(VPP2_POST2_MTX, MATRIX_NULL, MTX_OFF);
			else
				mtx_setting(POST2_MTX, MATRIX_NULL, MTX_OFF);
		} else {
			if (vf && vf->type & VIDTYPE_RGB_444 &&
			    source_type[vd_path] == HDRTYPE_SDR) {
				WRITE_VPP_REG_BITS(VPP_VADJ1_MISC, 0, 1, 1);
				WRITE_VPP_REG_BITS(VPP_VADJ2_MISC, 0, 1, 1);
				if (vpp_index == VPP_TOP1)
					mtx_setting(VPP1_POST2_MTX,
						MATRIX_YUV709F_RGB, MTX_ON);
				else if (vpp_index == VPP_TOP2)
					mtx_setting(VPP2_POST2_MTX,
						MATRIX_YUV709F_RGB, MTX_ON);
				else
					mtx_setting(POST2_MTX,
						MATRIX_YUV709F_RGB, MTX_ON);
			} else {
				/*WRITE_VPP_REG_BITS(VPP_VADJ1_MISC, 1, 1, 1);*/
				/*WRITE_VPP_REG_BITS(VPP_VADJ2_MISC, 1, 1, 1);*/
				if (vpp_index == VPP_TOP1)
					mtx_setting(VPP1_POST2_MTX,
					    (enum mtx_csc_e)csc_type, MTX_ON);
				else if (vpp_index == VPP_TOP2)
					mtx_setting(VPP2_POST2_MTX,
					    (enum mtx_csc_e)csc_type, MTX_ON);
				else
					mtx_setting(POST2_MTX,
						(enum mtx_csc_e)csc_type, MTX_ON);
			}
		}
	}

	if (cur_hdr_process_mode[vd_path] != hdr_process_mode[vd_path]) {
		cur_hdr_process_mode[vd_path] =
			hdr_process_mode[vd_path];
		pr_csc(1, "vd_path = %d\n"
		       "hdr_process_mode changed to %d\n",
		       vd_path + 1, hdr_process_mode[vd_path]);
	}
	if (cur_sdr_process_mode[vd_path] != sdr_process_mode[vd_path]) {
		cur_sdr_process_mode[vd_path] =
			sdr_process_mode[vd_path];
		pr_csc(1, "vd_path = %d\nsdr_process_mode changed to %d\n",
		       vd_path + 1, sdr_process_mode[vd_path]);
	}
	if (cur_hlg_process_mode[vd_path] != hlg_process_mode[vd_path]) {
		cur_hlg_process_mode[vd_path] =
			hlg_process_mode[vd_path];
		pr_csc(1, "vd_path = %d\nhlg_process_mode changed to %d\n",
		       vd_path + 1, hlg_process_mode[vd_path]);
	}
	if (cur_hdr10_plus_process_mode[vd_path] !=
	    hdr10_plus_process_mode[vd_path]) {
		cur_hdr10_plus_process_mode[vd_path] =
			hdr10_plus_process_mode[vd_path];
		pr_csc(1, "vd_path = %d\n"
		       "hdr10_plus_process_mode changed to %d\n",
		       vd_path + 1, hdr10_plus_process_mode[vd_path]);
	}
	if (cuva_hdr_process_mode[vd_path] !=
		cur_cuva_hdr_process_mode[vd_path]) {
		cuva_hdr_process_mode[vd_path] =
			cur_cuva_hdr_process_mode[vd_path];
		pr_csc(1, "vd_path = %d\n"
			"cuva_hdr_process_mode changed to %d\n",
			vd_path + 1, cuva_hdr_process_mode[vd_path]);
	}
	if (cuva_hlg_process_mode[vd_path] !=
		cur_cuva_hlg_process_mode[vd_path]) {
		cuva_hlg_process_mode[vd_path] =
			cur_cuva_hlg_process_mode[vd_path];
		pr_csc(1, "vd_path = %d\n"
			"cur_cuva_hlg_process_mode changed to %d\n",
			vd_path + 1, cuva_hlg_process_mode[vd_path]);
	}
	if (need_adjust_contrast_saturation & 1) {
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		if (lut_289_en &&
		    get_cpu_type() <= MESON_CPU_MAJOR_ID_GXTVBB) {
			vd1_contrast_offset = 0;
		} else {
#else
		{
#endif
			vd1_contrast_offset =
			calculate_contrast_adj(p->luminance[0] / 10000);
		}
		vecm_latch_flag |= FLAG_VADJ1_CON;
	} else {
		vd1_contrast_offset = 0;
		vecm_latch_flag |= FLAG_VADJ1_CON;
	}
	if (need_adjust_contrast_saturation & 2) {
		vecm_latch_flag |= FLAG_VADJ1_COLOR;
	} else {
#ifndef CONFIG_AMLOGIC_REMOVE_OLD
		if ((get_cpu_type() == MESON_CPU_MAJOR_ID_GXTVBB ||
		     get_cpu_type() == MESON_CPU_MAJOR_ID_TXL) &&
		    sdr_process_mode[vd_path] == PROC_SDR_TO_HDR) {
			saturation_offset = sdr_saturation_offset;
		} else {
#else
		{
#endif
			saturation_offset = 0;
		}
		vecm_latch_flag |= FLAG_VADJ1_COLOR;
	}
	if (cur_csc_type[vd_path] != csc_type) {
		pr_csc(1, "vd_path = %d\n"
		       "\tcsc from 0x%x to 0x%x.\n"
		       "contrast offset = %d.\n"
		       "saturation offset = %d.\n",
		       vd_path + 1, cur_csc_type[vd_path], csc_type,
		       vd1_contrast_offset, saturation_offset);
		cur_csc_type[vd_path] = csc_type;
	}
}

static int current_hdr_cap[VD_PATH_MAX] = {-1, -1, -1, -1, -1}; /* should set when probe */
static int current_sink_available[VD_PATH_MAX] = {-1, -1, -1, -1, -1};
#endif

int is_sink_cap_changed(const struct vinfo_s *vinfo,
			int *p_current_hdr_cap,
			int *p_current_sink_available,
			enum vpp_index_e vpp_index)
{
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	int hdr_cap;
	int sink_available;
#endif
	int ret = 0;
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vinfo && is_vinfo_available(vinfo)) {
		hdr_cap = (1 << 0) |
			(sink_support_dv(vinfo) << 1) |
			(sink_support_hdr10_plus(vinfo) << 2) |
			(sink_support_hdr(vinfo) << 3) |
			(sink_support_hlg(vinfo) << 4);
		sink_available = 1;
	} else {
		hdr_cap = 0;
		*p_current_hdr_cap = 0;
		sink_available = 0;
	}

	if (*p_current_hdr_cap == -1) {
		*p_current_hdr_cap = hdr_cap;
		ret |= 4;
	} else if (*p_current_hdr_cap != hdr_cap) {
		*p_current_hdr_cap = hdr_cap;
		ret |= 2;
	}
	if (*p_current_sink_available != sink_available) {
		*p_current_sink_available = sink_available;
		ret |= 1;
	}
#endif
	return ret;
}
EXPORT_SYMBOL(is_sink_cap_changed);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static bool video_on[VD_PATH_MAX];
#endif

int is_video_turn_on(bool *vd_on, enum vd_path_e vd_path)
{
	int ret = 0;

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	if (vd_on[vd_path] != is_video_layer_on(vd_path)) {
		vd_on[vd_path] = is_video_layer_on(vd_path);
		ret = vd_on[vd_path] ? 1 : -1;
	}
#endif
	return ret;
}
EXPORT_SYMBOL(is_video_turn_on);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT

int hdr_hist_test_module;
int hdr_hist_test_cnt;

void hdr_hist_test(enum vd_path_e vd_path)
{
	unsigned int i = 0;
	static unsigned int hdr_hist[128] = {0};
	static unsigned int hdr_hist_dma[128] = {0};
	unsigned int hist_ctrl = DOLBY_HDR2_HIST_CTRL;
	unsigned int hist_rd = DOLBY_HDR2_HIST_RD;
	unsigned int dma_idx = 0;

	if (chip_type_id != chip_t6x)
		return;

	if (vd_path != hdr_hist_test_module)
		return;

	if (hdr_hist_test_module == VD1_PATH) {
		dma_idx = EN_HDR_DMA_ID_VD1;
	} else if (hdr_hist_test_module == VD2_PATH) {
		hist_ctrl += 0x1700;
		hist_rd += 0x1700;
		dma_idx = EN_HDR_DMA_ID_VD2;
	} else if (hdr_hist_test_module == VD1_1_PATH) {
		hist_ctrl += 0x80;
		hist_rd += 0x80;
		dma_idx = EN_HDR_DMA_ID_VD1_1;
	} else if (hdr_hist_test_module == VD2_1_PATH) {
		hist_ctrl += 0x1780;
		hist_rd += 0x1780;
		dma_idx = EN_HDR_DMA_ID_VD2_1;
	} else {
		return;
	}

	if (hdr_hist_test_cnt)
		hdr_hist_test_cnt--;
	else
		return;

	pr_info("=====hdr hist(%d) reg = 0x%x=====\n", hdr_hist_test_module,
		hist_ctrl);
	WRITE_VPP_REG_BITS(hist_ctrl, 0, 17, 8);
	for (i = 0; i < 128; i++)
		hdr_hist[i] = READ_VPP_REG(hist_rd);

	if (hdr_hist_dma_case) {
		am_dma_get_mif_data_hdr2_hist(dma_idx, hdr_hist_dma, 128);
			for (i = 0; i < 128; i++)
				pr_info("[%d] vcbus= %x, dma = %x\n", i, hdr_hist[i],
					hdr_hist_dma[i]);

		for (i = 0; i < 128; i++) {
			if (hdr_hist_dma[i] != hdr_hist[i]) {
				pr_info("check hdr_hist[%d] fail\n", i);
				return;
			}
		}
	}
}

static int vpp_matrix_update(struct vframe_s *vf,
			     struct vinfo_s *vinfo, int flags,
			     enum vd_path_e vd_path, enum vpp_index_e vpp_index)
{
	enum vpp_matrix_csc_e csc_type = VPP_MATRIX_NULL;
	int signal_change_flag = 0;
	struct vframe_master_display_colour_s *p =
		&cur_master_display_colour[vd_path];
	int hdmi_scs_type_changed = 0;
	bool hdr10p_meta_updated = false;
	bool cuva_meta_updated = false;
	enum hdr_type_e source_format[VD_PATH_MAX];
	static struct hdr10plus_para *para;
	static int signal_change_latch[VD_PATH_MAX];
	int i, k;
	struct aml_tmo_reg_sw *pre_tmo_reg = NULL;
	struct aml_tmo_hdr_hdr_reg_sw *sbtm_hdr_tmo_reg = NULL;
	enum hdr_hist_sel hist_select = HIST_E_RGBMAX;
	unsigned int h_rate = 0;
	unsigned int w_rate = 0;
	unsigned int src_h = 0;
	unsigned int src_w = 0;
	unsigned int src_compheight = 0;
	unsigned int src_compwidth = 0;
	unsigned int sbtm_mode = sbtm_mode_get();
	int vout_type = 0;

	if (!vinfo || vinfo->mode == VMODE_NULL ||
	    vinfo->mode == VMODE_INVALID)
		return 0;

	if (vinfo->mode == VMODE_DPTX)
		vout_type = HDR_VOUT_DP;
	/* Tx hdr information */
	memcpy(&receiver_hdr_info[vout_type], &vinfo->hdr_info,
	       sizeof(struct hdr_info));
	pr_csc(1, "vd%d hdr_support receiver/vinfo 0x%x/0x%x\n",
		vd_path + 1,
		receiver_hdr_info[vout_type].hdr_support,
		vinfo->hdr_info.hdr_support);

	if (hdr_hist_select && (get_cpu_type() == MESON_CPU_MAJOR_ID_T6W ||
			get_cpu_type() == MESON_CPU_MAJOR_ID_T6X)) {
		hist_select = HIST_E_RGBMAX;
		pre_tmo_reg = tmo_fw_param_get();
		pre_tmo_reg->hdr_hist_sel = hist_select;
	}

	if (!cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) ||
	    get_cpu_type() == MESON_CPU_MAJOR_ID_TL1)
		hdr_support_process(vinfo, vd_path, vpp_index);

	if (vf)
		get_cur_vd_size(vf);

	if (vf && vinfo)
		signal_change_flag =
			signal_type_changed(vf, vinfo, vd_path, vpp_index);

	if (vf) {
		w_rate = vf->dpss_pps_dsx;
		h_rate = vf->dpss_pps_dsy;

		if (h_rate) {
			src_h = vf->height / (h_rate + 1);
			src_compheight = vf->compHeight / (h_rate + 1);
		} else {
			src_h = vf->height;
			src_compheight = vf->compHeight;
		}

		if (w_rate) {
			src_w = vf->width / (w_rate + 1);
			src_compwidth = vf->compWidth / (w_rate + 1);
		} else {
			src_w = vf->width;
			src_compwidth = vf->compWidth;
		}
	}

	if ((flags & CSC_FLAG_CHECK_OUTPUT) &&
	    (signal_change_flag & (SIG_PRI_INFO | SIG_CS_CHG))) {
		if (signal_change_flag & SIG_PRI_INFO)
			signal_change_latch[vd_path] |= SIG_PRI_INFO;
		if (signal_change_flag & SIG_CS_CHG)
			signal_change_latch[vd_path] |= SIG_CS_CHG;
	} else if (flags & CSC_FLAG_TOGGLE_FRAME) {
		signal_change_flag |= signal_change_latch[vd_path];
		signal_change_latch[vd_path] = 0;
	}

	if (flags & CSC_FLAG_FORCE_SIGNAL)
		signal_change_flag |= SIG_FORCE_CHG;

	get_cur_vd_signal_type(vd_path);
	if (force_csc_type != 0xff) {
		csc_type = force_csc_type;
		cur_primesl_type[vd_path] = 0;
	} else {
		csc_type = get_csc_type();
		/* force prime sl output as HDR */
		/* TODO: check if need VD1_PATH */
		if (get_vframe_src_fmt(vf) == VFRAME_SIGNAL_FMT_HDR10PRIME) {
			csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			cur_primesl_type[vd_path] = 1;
		} else {
			cur_primesl_type[vd_path] = 0;
		}
	}

	if (video_process_status[vd_path] == HDR_MODULE_BYPASS &&
	    !(video_process_flags[vd_path] & PROC_FLAG_FORCE_PROCESS) &&
	    !(flags & CSC_FLAG_FORCE_PACKET)) {
		if ((is_video_layer_on(vd_path) ||
		     video_layer_wait_on[vd_path]) && // TODO  should we add vd3 here
		    (!is_amdv_on() || vd_path == VD2_PATH || vd_path == VD3_PATH)) {
			video_process_status[vd_path] = HDR_MODULE_ON;
			pr_csc(4,
			       "set video_process_status[%d] = HDR_MODULE_ON\n",
			       vd_path);
		} else if (sbtmdb_change_get(vd_path) || cur_sbtm_mode[vd_path] != sbtm_mode) {
			pr_csc(4, "vd%d sbtmdb or sbtm_mode change\n",
				vd_path + 1);
		} else {
			return 2;
		}
	}

	/*used for force process when repeat frame, run the full flow*/
	if (video_process_status[vd_path] == HDR_MODULE_ON &&
	    (video_process_flags[vd_path] & PROC_FLAG_FORCE_PROCESS) &&
	    !(flags & CSC_FLAG_CHECK_OUTPUT))
		signal_change_flag |= SIG_FORCE_CHG;

	source_format[VD1_PATH] = get_source_type(VD1_PATH, vpp_index, vf);
	source_format[VD2_PATH] = get_source_type(VD2_PATH, vpp_index, vf);
	source_format[VD3_PATH] = get_source_type(VD3_PATH, vpp_index, vf);
	if (mosaic_mode) {
		source_format[VD1_1_PATH] = get_source_type(VD1_1_PATH, vpp_index, vf);
		source_format[VD2_1_PATH] = get_source_type(VD2_1_PATH, vpp_index, vf);
	}

	if (is_amdv_on() &&
	    (vd_path == VD1_PATH ||
	    !cpu_after_eq(MESON_CPU_MAJOR_ID_G12A)) &&
	    cur_sbtm_mode[VD1_PATH] == sbtm_mode)
		return 0;

	/*sbtm*/
	if (sbtm_mode_support_get() && sbtm_mode &&
		(csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB ||
		source_format[vd_path] == SDR_SOURCE)) {
		sbtm_hdr_tmo_reg = tmo_hdr_hdr_reg_get();
		if (sbtm_use_max_rgb())
			hist_select = HIST_E_RGBMAX;
		else
			hist_select = HIST_E_LUMA;
		sbtm_hdr_tmo_reg->hdr_hist_sel = hist_select;
	}

	if (sbtmdb_change_get(vd_path)) {
		pr_csc(4, "sbtm:vd%d sbtmdb_change.\n", vd_path + 1);
		sbtm_tgt_param_update();
		sbtmdb_change_set(vd_path, 0);
		if (sbtm_mode)
			signal_change_flag |= SIG_SRC_OUTPUT_CHG;
	}

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
	    get_cpu_type() != MESON_CPU_MAJOR_ID_TL1) {
		enum vd_path_e oth_path[VD_PATH_MAX - 1];

		k = 0;
		for (i = 0; i < VD_PATH_MAX; i++) {
			if (i != vd_path) {
				oth_path[k] = i;
				k++;
			}
		}

		if (get_hdr_policy() != cur_hdr_policy) {
			pr_csc(4, "policy changed from %d to %d.\n",
			       cur_hdr_policy,
			       get_hdr_policy());
			signal_change_flag |= SIG_HDR_MODE;
		}

		if (get_primary_policy() != cur_primary_policy) {
			pr_csc(4, "primary policy changed from %d to %d.\n",
			       cur_primary_policy,
			       get_primary_policy());
			signal_change_flag |= SIG_HDR_MODE;
		}

		get_cur_vd_signal_type(vd_path);
#ifdef T7_BRINGUP_MULTI_VPP
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_T7)
			signal_change_flag |=
			hdr_policy_process_t7(vinfo, source_format, vd_path);
		else
			signal_change_flag |=
			hdr_policy_process(vinfo, source_format, vd_path, vpp_index, vf);
#else
		signal_change_flag |=
			hdr_policy_process(vinfo, source_format, vd_path, vpp_index, vf);
#endif

		if (signal_change_flag & SIG_OUTPUT_MODE_CHG) {
			if (!is_video_layer_on(vd_path))
				video_layer_wait_on[vd_path] = true;
			for (i = 0; i < VD_PATH_MAX - 1; i++)
				video_process_flags[oth_path[i]] |=
				PROC_FLAG_FORCE_PROCESS;
			return 1;
		}
	} else {
		source_format[vd_path] = get_hdr_source_type();
	}

	if (vf && ((flags & (CSC_FLAG_TOGGLE_FRAME | CSC_FLAG_FORCE_SIGNAL |
		CSC_FLAG_FORCE_PACKET)) ||
		(signal_change_flag & SIG_FORCE_CHG))) {
		hdr10p_meta_updated =
		hdr10_plus_metadata_update(vf, vinfo, csc_type,
					   &hdmitx_hdr10plus_params[vd_path]);
		cuva_meta_updated =
			cuva_metadata_update(vf, csc_type,
			&hdmitx_vsif_params[vd_path],
			&hdmitx_edms_params[vd_path],
			source_format[vd_path]);

		if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC ||
			csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB ||
			csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA ||
			source_format[vd_path] == SDR_SOURCE) {
			if (chip_type_id == chip_s5 || chip_type_id == chip_t3x)
				s5_get_hist(vd_path, HIST_E_RGBMAX, vpp_index);
			else if (cpu_after_eq(MESON_CPU_MAJOR_ID_TM2))
				get_hist(vd_path, hist_select, vpp_index);
			else if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A))
				get_hist(vd_path, HIST_E_RGBMAX, vpp_index);
		}
	}

	if (!(flags & CSC_FLAG_CHECK_OUTPUT))
		hdr_hist_test(vd_path);
#ifdef T7_BRINGUP_MULTI_VPP
	if (get_cpu_type() == MESON_CPU_MAJOR_ID_T7) {
		// TODO
		// support vd3
		//
	} else if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A)) {
		if (vd_path == VD1_PATH ||
		    (vd_path == VD2_PATH &&
		     !is_video_layer_on(VD1_PATH) &&
		     is_video_layer_on(VD2_PATH) &&
		     !is_amdv_on())) {
			para =
			hdr10p_meta_updated ?
			&hdmitx_hdr10plus_params[vd_path] : NULL;
			hdmi_packet_process(signal_change_flag, vinfo, p,
					    para,
					    vd_path, source_format, vpp_index);
		}
	} else {
		if (vd_path == VD1_PATH ||
		    (vd_path == VD2_PATH &&
		     !is_video_layer_on(VD1_PATH)))
			hdr_tx_pkt_cb(vinfo,
				      signal_change_flag,
				      csc_type,
				      p,
				      &hdmi_scs_type_changed,
				      &hdmitx_hdr10plus_params[vd_path],
				      vd_path, vpp_index);
	}
#else
	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A)) {
		if (vd_path == VD1_PATH ||
		    (vd_path == VD2_PATH &&
		     !is_video_layer_on(VD1_PATH) &&
		     is_video_layer_on(VD2_PATH)) ||
		     (!is_video_layer_on(VD1_PATH) &&
		     !is_video_layer_on(VD2_PATH) &&
		     !is_amdv_on()) ||
		     vpp_index == VPP_TOP1) {
			if ((get_cpu_type() == MESON_CPU_MAJOR_ID_T7 ||
				chip_type_id == chip_a9) &&
				vd_path == VD2_PATH &&
				get_vout2_change()) {
				set_vout2_change(0);
				signal_change_flag |= SIG_FORCE_CHG;
				pr_csc(4, "%s vout2 mode changed\n", __func__);
			}
			pr_csc(16, " vf(%p) vd%d hdr10p_meta_updated(%d)\n",
				vf, vd_path + 1, hdr10p_meta_updated);
			para =
			hdr10p_meta_updated ?
			&hdmitx_hdr10plus_params[vd_path] : NULL;
			hdmi_packet_process(signal_change_flag, vinfo, p,
					    para, cuva_meta_updated ?
					    &hdmitx_vsif_params[vd_path] : NULL,
					    cuva_meta_updated ?
					    &hdmitx_edms_params[vd_path] : NULL,
					    vd_path, source_format, vpp_index);
		}
	} else {
		if (vd_path == VD1_PATH ||
		    (vd_path == VD2_PATH &&
		     !is_video_layer_on(VD1_PATH)))
			hdr_tx_pkt_cb(vinfo,
				      signal_change_flag,
				      csc_type,
				      p,
				      &hdmi_scs_type_changed,
				      &hdmitx_hdr10plus_params[vd_path],
				      &hdmitx_vsif_params[vd_path],
				      &hdmitx_edms_params[vd_path],
				      vd_path, vpp_index);
	}
#endif

	if (hdmi_scs_type_changed &&
	    (flags & CSC_FLAG_CHECK_OUTPUT) &&
	    (csc_en & 0x10))
		return 1;

	if (cur_sbtm_mode[vd_path] != sbtm_mode &&
		sbtm_mode_support_get() &&
		((get_source_type(vd_path, vpp_index, vf) == HDRTYPE_HDR10) ||
		(get_hdr_policy() != 1 &&
		get_source_type(vd_path, vpp_index, vf) == HDRTYPE_SDR))) {
		if (sbtm_mode) {
			/*sbtm off -> on, or sbtm mode change, current frame on*/
			if (output_format == BT2020_PQ) {
				pr_csc(12, "cur_sbtm_mode[vd%d] %d => %d.\n",
					vd_path + 1, cur_sbtm_mode[vd_path], sbtm_mode);
				sbtm_tgt_param_update();
				cur_sbtm_mode[vd_path] = sbtm_mode;
				signal_change_flag |= SIG_HDR_MODE;
			}
		} else {
			/*sbtm on -> off*/
			if (is_amdv_enable() && vd_path == VD2_PATH && !support_multi_core1()) {
				/* vd1 support dv,vd2 no dv, dv on vd2 need ->IPT*/
				pr_csc(12, "vd2 sbtm on=>off,wait dv on\n");
				if (is_amdv_on()) {
					pr_csc(12, "dv on,cur_sbtm_mode[vd%d] %d => %d.\n",
						vd_path + 1, cur_sbtm_mode[vd_path], sbtm_mode);
					sbtm_tgt_param_update();
					cur_sbtm_mode[vd_path] = sbtm_mode;
					signal_change_flag |= SIG_HDR_MODE;
				} else {
					return 0;
				}
			} else {
				if (is_amdv_enable()) {
					/* support dv */
					sbtm_tgt_param_update();
					pr_csc(12, "cur_sbtm_mode[vd%d] %d=>%d,dv on,hdr nothing\n",
						vd_path + 1, cur_sbtm_mode[vd_path], sbtm_mode);
					cur_sbtm_mode[vd_path] = sbtm_mode;
					return 0;
				}
				/* not support dv */
				sbtm_tgt_param_update();
				pr_csc(12, "cur_sbtm_mode[vd%d] %d => %d.\n",
					vd_path + 1, cur_sbtm_mode[vd_path], sbtm_mode);
				cur_sbtm_mode[vd_path] = sbtm_mode;
				signal_change_flag |= SIG_HDR_MODE;
			}
		}
	}

	if ((!signal_change_flag && force_csc_type == 0xff) &&
		((flags & CSC_FLAG_TOGGLE_FRAME) == 0)) {
		if (flags & CSC_FLAG_FORCE_PACKET)
			pr_csc(2, "vd%d: rpt frame only send pkt\n", vd_path + 1);
		return 0;
	}
	if (cur_csc_type[vd_path] != csc_type ||
	    (signal_change_flag &
	     (SIG_CS_CHG | SIG_PRI_INFO | SIG_KNEE_FACTOR | SIG_HDR_MODE |
	      SIG_HDR_SUPPORT | SIG_HLG_MODE | SIG_OP_CHG |
	      SIG_SRC_OUTPUT_CHG | SIG_HDR10_PLUS_MODE |
	      SIG_SRC_CHG | SIG_HDR_OOTF_CHG | SIG_FORCE_CHG |
	      SIG_CUVA_HDR_MODE | SIG_CUVA_HLG_MODE))) {
#ifdef T7_BRINGUP_MULTI_VPP
		if (get_cpu_type() == MESON_CPU_MAJOR_ID_T7)
			video_post_process_t7(vf, csc_type, vinfo,
					      vd_path, p, source_format);
		else if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
			 (get_cpu_type() != MESON_CPU_MAJOR_ID_TL1))
			video_post_process(vf, csc_type, vinfo,
					   vd_path, p, source_format, vpp_index);
		else
			video_process(vf, csc_type, signal_change_flag,
				      vinfo, p, vd_path, source_format, vpp_index);
#else
		if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
			 (get_cpu_type() != MESON_CPU_MAJOR_ID_TL1))
			video_post_process(vf, csc_type, vinfo,
					   vd_path, p, source_format, vpp_index);
		else
			video_process(vf, csc_type, signal_change_flag,
				      vinfo, p, vd_path, source_format, vpp_index);
#endif
		cur_hdr_policy = get_hdr_policy();
		cur_primary_policy = get_primary_policy();
		if (mosaic_mode)
			signal_change_latch[vd_path] = 0;
	}

	if (force_customer_panel_lumin &&
		customer_panel_lumin != pre_customer_panel_lumin) {
		pr_csc(4, "[%s] customer_panel_lumin changed from %d to %d.\n",
			__func__, pre_customer_panel_lumin, customer_panel_lumin);
		pre_customer_panel_lumin = customer_panel_lumin;
		hdr10p_meta_updated = true;
	}

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
	    (get_cpu_type() != MESON_CPU_MAJOR_ID_TL1)) {
		if (hdr_process_mode[vd_path] == PROC_HDR_TO_SDR &&
		    csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
			!(get_hdr_type() & HLG_FLAG)) {
			if (vf && vf->src_fmt.fmt != VFRAME_SIGNAL_FMT_HDR10PRIME) {
				pre_tmo_reg = tmo_fw_param_get();
				pre_tmo_reg->w = (vf->type & VIDTYPE_COMPRESS) ?
					src_compwidth : src_w;
				pre_tmo_reg->h = (vf->type & VIDTYPE_COMPRESS) ?
					src_compheight : src_h;

				hdr10_tm_process_update(p, vd_path, vpp_index);
				pr_csc(1, "ahdr not hdr10_tm_process\n");
			}
		}
		if (hdr10p_meta_updated &&
			source_format[vd_path] == HDRTYPE_HDR10PLUS &&
		    hdr10_plus_process_mode[vd_path] == PROC_HDRP_TO_SDR)
			hdr10_plus_process_update(0, vd_path, vpp_index);
		if (hdr10p_meta_updated &&
			source_format[vd_path] == HDRTYPE_HLGPLUS &&
		    hlg_plus_process_mode[vd_path] == PROC_HLGP_TO_SDR)
			hlg_plus_process_update(0, vd_path, vpp_index);
		if (((source_format[vd_path] == HDRTYPE_HDR10 ||
			source_format[vd_path] == HDRTYPE_HDR10_709) &&
		    hdr_process_mode[vd_path] == PROC_BYPASS) ||
		    (source_format[vd_path] == SDR_SOURCE &&
		    sdr_process_mode[vd_path] == PROC_SDR_TO_HDR)) {
			hdr10_tm_sbtm_process_update(vinfo,
				source_format[vd_path], vd_path, vpp_index);
			pr_csc(1, "%s: hdr10_tm_sbtm_process_update\n", __func__);
		}
	}
	else if (get_cpu_type() == MESON_CPU_MAJOR_ID_TL1) {
		if (hdr_process_mode[vd_path] == PROC_MATCH &&
		    csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB &&
			!(get_hdr_type() & HLG_FLAG))
			hdr10_tm_process_update(p, vd_path, vpp_index);
		if (hdr10p_meta_updated &&
		    hdr10_plus_process_mode[vd_path] == PROC_MATCH)
			hdr10_plus_process_update(0, vd_path, vpp_index);
	}

	if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
	    csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA) {
		if (get_hdr_type() & HLG_FLAG)
			cuva_hdr_process_update(source_format[vd_path],
				cuva_hlg_process_mode[vd_path],
				vd_path, p, vpp_index);
		else
			cuva_hdr_process_update(source_format[vd_path],
				cuva_hdr_process_mode[vd_path],
				vd_path, p, vpp_index);
	}

	if (ai_color_enable &&
		vd_path == VD1_PATH &&
		sdr_process_mode[vd_path] == PROC_SDR_AC_SDR &&
		csc_type < VPP_MATRIX_BT2020YUV_BT2020RGB)
		ai_color_proc(vf, vpp_index);

	/* eye protection mode */
	if (signal_change_flag & SIG_WB_CHG)
		vpp_eye_protection_process(csc_type, vinfo, vd_path);

	if (rgb_type_proc[vd_path] == FORCE_RGB_PROCESS)
		rgb_type_proc[vd_path] &= ~FORCE_RGB_PROCESS;

	return 0;
}

static struct vframe_s last_vf_backup[VD_PATH_MAX];
static struct vframe_s *last_vf[VD_PATH_MAX];
static int last_vf_signal_type[VD_PATH_MAX];
static int null_vf_cnt[VD_PATH_MAX] = {2, 2, 2, 2, 2};
static int prev_color_fmt[VD_PATH_MAX];
static int prev_vmode[VD_PATH_MAX] = {0xff, 0xff, 0xff, 0xff, 0xff};
static bool dovi_on;

static unsigned int fg_vf_sw_dbg;
unsigned int null_vf_max = 2;

unsigned int fake_frame_flag[VD_PATH_MAX];

int amvecm_matrix_process(struct vframe_s *vf,
			  struct vframe_s *vf_rpt, int flags,
			  enum vd_path_e vd_path, enum vpp_index_e vpp_index)
{
	static struct vframe_s fake_vframe;
	struct vinfo_s *vinfo;
	int toggle_frame = 0;
	int i, size;
	int ret;
	int sink_changed = 0;
	bool cap_changed = false;
	bool send_fake_frame = false;
	struct vframe_master_display_colour_s *pa;
	static bool amdv_enable;
	int s5_silce_mode = get_s5_slice_mode();
	unsigned int max_output_lum_sdr = 0;
	u32 dummy_data = 0;
	u32 dummy_alpha = 0;
	u32 signal_type = 0;
	int dummy_update = 0;
	int full_range = 0;
	struct vout_device_s *vdev = NULL;

	if (vpp_index == VPP_TOP1)
		vinfo = get_current_vinfo2();
#ifdef CONFIG_AMLOGIC_VOUT3_SERVE
	else if (vpp_index == VPP_TOP2)
		vinfo = get_current_vinfo3();
#endif
	else
		vinfo = get_current_vinfo();

	if (set_dummy_flag) {
		if (chip_cls_id == STB_CHIP) {
			if (vinfo && vinfo->vpp_post_out_range != last_out_range) {
				last_out_range = vinfo->vpp_post_out_range;
				dummy_update = 1;

				if (vinfo->vpp_post_out_range)
					full_range = 1;
				else
					full_range = 0;
			}
		} else {
			if (dpss_mode) {
				if (vd_path == VD1_PATH && vf &&
					vf->dpss_flg & DPSS_FLG_OUT_DONE &&
					vf->dpss_flg & DPSS_FLG_FORCE_DPSS_DONE)
					signal_type = vf->signal_type;
				else
					signal_type = cur_signal_type_dpss;
			} else {
				signal_type = cur_signal_type[VD1_PATH];
			}

			if (signal_type != 0xffffffff) {
				full_range = (signal_type >> 25) & 0x1;
				if (full_range != last_signal_range) {
					last_signal_range = full_range;
					dummy_update = 1;
				}
			}
		}

		if (dummy_update) {
			get_post_blend_dummy_data(&dummy_data, &dummy_alpha);
			pr_csc(258, "get dummy_data(0x%x), dummy_alpha(0x%x)\n",
				dummy_data, dummy_alpha);

			if (full_range)
				dummy_data = 0x1008080;
			else
				dummy_data = 0x1108080;

			set_post_blend_dummy_data(vpp_index, dummy_data, dummy_alpha);
			pr_csc(258, "set dummy_data(0x%x), dummy_alpha(0x%x)\n",
				dummy_data, dummy_alpha);
		}
	}

	if (!vf && !vf_rpt && osd_csc_update_dpss &&
		vd_path == VD1_PATH &&
		chip_cls_id == TV_CHIP) {
		mtx_setting(OSD1_HDR_MTX, MATRIX_RGB_YUV709, MTX_ON);
		osd_csc_update_dpss = 0;
	}

	fake_frame_flag[vd_path] = 0;
	if (dpss_mode &&
		vd_path == VD1_PATH) {
		if (cur_signal_type[VD1_PATH] != 0xffffffff) {
			cur_signal_type[VD1_PATH] = 0xffffffff;
			dbg_vf[vd_path] = NULL;
			last_vf[vd_path] = NULL;
		}

		if (vf)
			pr_csc(1, "vf(%p) index=%d, frame_index=%d, dpss_flg=0x%x\n",
				vf, vf->index, vf->frame_index, vf->dpss_flg);

		video_post_process_for_dpss(vf, vd_path, vpp_index);

		return 0;
	}

	if (muxio_link_delay_cnt && vd_path == VD1_PATH) {
		pr_csc(128, "muxio_link_delay_cnt = %d\n",
			muxio_link_delay_cnt);
		muxio_link_delay_cnt--;
		return 0;
	}

	if (vd_path == VD1_PATH && vf)
		pr_csc(1, "%s dpss_flg=0x%x\n", __func__, vf->dpss_flg);

	if (vd_path == VD1_PATH &&
		vf && ((vf->dpss_flg & DPSS_FLG_HDR) ||
		(vf->dpss_flg & DPSS_FLG_DDD))) {
		pr_csc(1, "skip dpss vf(%p) index=%d, frame_index=%d, dpss_flg=0x%x\n",
			vf, vf->index, vf->frame_index, vf->dpss_flg);
		return 0;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_PRIME_SL
	if (!dpss_mode && vd_path == VD1_PATH)
		prime_sl_pre_check(vf);
#endif

	if (!vf && !vf_rpt &&
		vd_path == VD1_PATH &&
		!is_amdv_enable() && vinfo) {
		pr_csc(1, "amvecm_process hdr_support=%d, hdr_policy=%d\n",
			receiver_hdr_info[0].hdr_support, hdr_policy);

		if (cur_vinfo_out_range != vinfo->vpp_post_out_range ||
			cur_vinfo_out_cs != vinfo->vpp_post_out_colorimetry) {
		/* default 709*/
			if ((receiver_hdr_info[0].hdr_support & 0x4) == 0x4 &&
				hdr_policy == 0) {
				vinfo->vpp_post_out_range = 0;
				vinfo->vpp_post_out_colorimetry = 2;
				cur_vinfo_out_range = vinfo->vpp_post_out_range;
				cur_vinfo_out_cs = vinfo->vpp_post_out_colorimetry;
			} else {
				vinfo->vpp_post_out_range = 0;
				vinfo->vpp_post_out_colorimetry = 0;
				cur_vinfo_out_range = vinfo->vpp_post_out_range;
				cur_vinfo_out_cs = vinfo->vpp_post_out_colorimetry;
			}

			if (vinfo->vout_device) {
				vdev = vinfo->vout_device;
				if (vdev->fresh_tx_input_vpp_info) {
					vdev->fresh_tx_input_vpp_info(vdev->tx_instance);
					pr_csc(1, "2 vinfo out device changed\n");
				}
			}
		} else {
			pr_csc(1, "pri_hdr = %d hdr_policy = %d\n",
				pri_hdr, hdr_policy);
			if (pri_hdr != hdr_policy) {
				if (hdr_policy == 1) {
					vinfo->vpp_post_out_range = 0;
					vinfo->vpp_post_out_colorimetry = 0;
					cur_vinfo_out_range = vinfo->vpp_post_out_range;
					cur_vinfo_out_cs = vinfo->vpp_post_out_colorimetry;
					pri_hdr = 3;
				} else if (hdr_policy == 0) {
					if ((receiver_hdr_info[0].hdr_support & 0xc) == 0) {
						vinfo->vpp_post_out_range = 0;
						vinfo->vpp_post_out_colorimetry = 0;
						cur_vinfo_out_range = vinfo->vpp_post_out_range;
						cur_vinfo_out_cs = vinfo->vpp_post_out_colorimetry;
						pri_hdr = 1;
					} else {
						vinfo->vpp_post_out_range = 0;
						vinfo->vpp_post_out_colorimetry = 2;
						cur_vinfo_out_range = vinfo->vpp_post_out_range;
						cur_vinfo_out_cs = vinfo->vpp_post_out_colorimetry;
						pri_hdr = 1;
					}
				}

				if (vinfo->vout_device) {
					vdev = vinfo->vout_device;
					if (vdev->fresh_tx_input_vpp_info) {
						vdev->fresh_tx_input_vpp_info(vdev->tx_instance);
						pr_csc(1, "3 vinfo out device changed\n");
					}
				}

			}
		}
	}

	if (is_vpp1(VD2_PATH) &&
		((vd_path == VD2_PATH &&
		vpp_index != VPP_TOP1)))
		return 0;

	//pr_csc(1, "vd_path = %d vpp_index = %d\n",
		//vd_path, vpp_index);
	if (get_cpu_type() < MESON_CPU_MAJOR_ID_GXTVBB ||
	    is_meson_gxl_package_905M2() || csc_en == 0 || !vinfo)
		return 0;

	if (vinfo->mode == VMODE_NULL ||
	    vinfo->mode == VMODE_INVALID) {
		current_hdr_cap[vd_path] = 0;
		current_sink_available[vd_path] = 0;
		return 0;
	}

	hdr_cap_info.hdr_support = sink_hdr_support(vinfo);
	hdr_cap_info.dv_info = vinfo->dv_info;
	hdr_cap_info.cd = vinfo->cd;
	hdr_cap_info.cs = vinfo->cs;

	if (reload_mtx) {
		for (i = 0; i < NUM_MATRIX; i++)
			if (reload_mtx & (1 << i))
				set_vpp_matrix(i, NULL, CSC_ON);
	}

	/* Both vinfo and vf are protected.
	 * set_vpp_lut():checks for NULL pointers inside the function.
	 */
	if (reload_lut) {
		for (i = 0; i < NUM_LUT; i++)
			if (reload_lut & (1 << i))
				/* coverity[var_deref_model] */
				set_vpp_lut(i,
					    NULL, /* R */
					    NULL, /* G */
					    NULL, /* B */
					    CSC_ON);
	}

	if (mosaic_mode)
		pr_csc(16, "CSC_FLAG_MOSAIC_22 mode\n");
//	pr_csc(16, "%s: flags=%d vd%d %s  %p  %p  %d, %d, sbtm(%d,%d %d)\n",
//		__func__, flags, vd_path + 1,
//		is_video_layer_on(vd_path) ? "on" : "off",
//		vf, vf_rpt, is_amdv_on(), dovi_on,
//		sbtm_en, cur_sbtm_mode[vd_path], sbtm_mode);
	/*sbtmdb*/
	sbtm_sbtmdb_set(vinfo);

	if (vd_path == VD1_PATH) {
		if (is_amdv_on()) {
			if (!dovi_on) {
				if (s5_silce_mode == VD1_2SLICE) {
					hdr_func(VD1_HDR, HDR_BYPASS,
						 get_current_vinfo(),
						 NULL, vpp_index);
					hdr_func(S5_VD1_SLICE1, HDR_BYPASS,
						 get_current_vinfo(),
						 NULL, vpp_index);
				} else if (s5_silce_mode == VD1_4SLICE) {
					hdr_func(VD1_HDR, HDR_BYPASS,
						 get_current_vinfo(),
						 NULL, vpp_index);
					hdr_func(S5_VD1_SLICE1, HDR_BYPASS,
						 get_current_vinfo(),
						 NULL, vpp_index);
					hdr_func(S5_VD1_SLICE2, HDR_BYPASS,
						 get_current_vinfo(),
						 NULL, vpp_index);
					hdr_func(S5_VD1_SLICE3, HDR_BYPASS,
						 get_current_vinfo(),
						 NULL, vpp_index);
				} else {
					hdr_func(VD1_HDR, HDR_BYPASS,
						get_current_vinfo(),
						NULL, vpp_index);
					if (chip_type_id == chip_t3x)
						hdr_func(S5_VD1_SLICE1, HDR_BYPASS,
							get_current_vinfo(),
							NULL, vpp_index);
				}

				if (chip_cls_id == TV_CHIP) {
					if (!watermark_support)
						mtx_setting(POST2_MTX,
							MATRIX_YUV709_RGB, MTX_ON);
					else
						mtx_setting(POST_MTX,
							MATRIX_YUV709_RGB, MTX_ON);
				}
			}
			dovi_on = true;
			if (video_process_status[vd_path]
				== HDR_MODULE_BYPASS &&
				(vf || vf_rpt)) {
				return vpp_matrix_update(vf ? vf : vf_rpt,
					vinfo,
					flags,
					vd_path,
					vpp_index);
			} else if (cur_sbtm_mode[vd_path] == sbtm_mode) {
				pr_csc(1, "vd%d: no change hold frame when video off\n",
					vd_path + 1);
				return 0;
			}
		} else {
			/* dv from on to off */
			if (dovi_on) {
				cap_changed = true;
				if (flags &
				    (CSC_FLAG_TOGGLE_FRAME |
				    CSC_FLAG_CHECK_OUTPUT))
					flags |= CSC_FLAG_FORCE_SIGNAL;
				dovi_on = false;
			}
		}
	}
	sink_changed = is_sink_cap_changed(vinfo,
					   &current_hdr_cap[vd_path],
					   &current_sink_available[vd_path],
					   vpp_index);
	if (sink_changed) {
		cap_changed = sink_changed & 0x02;
		pr_csc(4, "sink %s, cap%s 0x%x, vd%d %s %p %p vpp%d hdr_cap = 0x%x\n",
		       current_sink_available[vd_path] ? "on" : "off",
		       cap_changed ? " changed" : "",
		       current_hdr_cap[vd_path],
		       vd_path + 1,
		       is_video_layer_on(vd_path) ? "on" : "off",
		       vf, vf_rpt, vpp_index,
		       sink_hdr_support(vinfo));
	}

	if (is_video_turn_on(video_on, vd_path) == 1)
		cap_changed = true;

	if (sbtmdb_change_get(vd_path) ||
		(cur_sbtm_mode[vd_path] != sbtm_mode &&
		sbtm_mode_support_get() &&
		((get_source_type(vd_path, vpp_index, vf) == HDRTYPE_HDR10) ||
		(get_hdr_policy() != 1 &&
		get_source_type(vd_path, vpp_index, vf) == HDRTYPE_SDR))))
		cap_changed = true;

	if (vf && (flags & CSC_FLAG_CHECK_OUTPUT)) {
		ret = vpp_matrix_update(vf, vinfo, flags, vd_path, vpp_index);
		if (ret == 1) {
			pr_csc(2, "vd%d: hold frame when output changing\n",
			       vd_path + 1);
			return 1;
		} else if (ret == 2) {
			pr_csc(2, "vd%d: hold frame when video off\n",
			       vd_path + 1);
			return 2;
		}
		pr_csc(2, "vd%d: process check_output.\n",
			       vd_path + 1);
	} else if (vf && (flags & CSC_FLAG_TOGGLE_FRAME)) {
		if (is_video_layer_on(vd_path) ||
		    video_layer_wait_on[vd_path] ||
		    video_process_flags[vd_path] & PROC_FLAG_FORCE_PROCESS) {
			if (video_process_status[vd_path] != HDR_MODULE_ON) {
				video_process_status[vd_path] = HDR_MODULE_ON;
				pr_csc(4,
				       "%d:set video_process_status[VD%d] = MODULE_ON new vf\n",
				       __LINE__, vd_path + 1);
			}
			vpp_matrix_update(vf, vinfo, flags, vd_path, vpp_index);
			video_process_flags[vd_path] &= ~PROC_FLAG_FORCE_PROCESS;
			memcpy(&last_vf_backup[vd_path], vf,
			       sizeof(struct vframe_s));
			last_vf[vd_path] = &last_vf_backup[vd_path];
			last_vf_signal_type[vd_path] = vf->signal_type;
			null_vf_cnt[vd_path] = 0;
			pr_csc(2, "vd%d: process toggle frame(%p) %x\n",
			       vd_path + 1,
			       vf, vf->signal_type);
		} else {
			pr_csc(2, "vd%d: skip process frame(%p) %x\n",
			       vd_path + 1,
			       vf, vf->signal_type);
		}
		fg_vf_sw_dbg = 1;
		/* debug vframe info backup */
		dbg_vf[vd_path] = vf;
	} else if (vf_rpt &&
		(is_video_layer_on(vd_path) ||
		video_layer_wait_on[vd_path])) {
		max_output_lum_sdr = get_max_output_lum(0);
		if (max_output_lum_sdr != pre_max_output_lum_sdr) {
			video_process_flags[vd_path] |= PROC_FLAG_FORCE_PROCESS;
			pre_max_output_lum_sdr = max_output_lum_sdr;
			pr_csc(4, "max_output_lum_sdr changed = %d\n",
				max_output_lum_sdr);
		}

		if (flag_lc_evc != pre_flag_lc_evc &&
			vd_path == VD1_PATH) {
			video_process_flags[vd_path] |= PROC_FLAG_FORCE_PROCESS;
			pr_csc(128, "flag_lc_evc changed when vf_rpt from 0x%x to 0x%x\n",
				pre_flag_lc_evc, flag_lc_evc);
			pre_flag_lc_evc = flag_lc_evc;
		}

		if (chip_type_id == chip_s5 ||
			chip_type_id == chip_s6 ||
			chip_type_id == chip_s7 ||
			chip_type_id == chip_s7d ||
			chip_type_id == chip_a9)
			flags |= CSC_FLAG_FORCE_PACKET;

		if ((video_process_flags[vd_path] & PROC_FLAG_FORCE_PROCESS) ||
			(flags & CSC_FLAG_FORCE_PACKET) ||
			cap_changed) {
			if (video_process_status[vd_path] != HDR_MODULE_ON) {
				video_process_status[vd_path] = HDR_MODULE_ON;
				pr_csc(4,
				       "%d:set video_process_status[VD%d] = MODULE_ON rpt vf\n",
				       __LINE__, vd_path + 1);
			}
			vpp_matrix_update(vf_rpt, vinfo, flags, vd_path, vpp_index);
			video_process_flags[vd_path] &= ~PROC_FLAG_FORCE_PROCESS;
			pr_csc(2, "vd%d: rpt and process frame(%p)\n",
			       vd_path + 1, vf_rpt);
		} else {
			pr_csc(2, "vd%d: rpt frame(%p)\n", vd_path + 1, vf_rpt);
		}
		null_vf_cnt[vd_path] = 0;
		fg_vf_sw_dbg = 2;
	} else if (last_vf[vd_path] &&
		(is_video_layer_on(vd_path) ||
		video_layer_wait_on[vd_path])) {
		if (video_process_flags[vd_path] & PROC_FLAG_FORCE_PROCESS ||
		    cap_changed) {
			vpp_matrix_update(last_vf[vd_path],
					  vinfo, flags, vd_path, vpp_index);
			video_process_flags[vd_path] &= ~PROC_FLAG_FORCE_PROCESS;
			pr_csc(4, "vd%d: rpt and process frame local(%p)\n",
			       vd_path + 1, last_vf[vd_path]);
		} else {
			pr_csc(2, "vd%d: rpt frame local\n",
			       vd_path + 1);
		}
		null_vf_cnt[vd_path] = 0;
		fg_vf_sw_dbg = 3;
	} else {
		bool force_fake = false;

		last_vf[vd_path] = NULL;

		if (null_vf_cnt[vd_path] <= null_vf_max)
			null_vf_cnt[vd_path]++;

		/* handle change between TV support/not support HDR */
		if (cap_changed) {
			if (is_video_layer_on(vd_path))
				null_vf_cnt[vd_path] = 0;
			else
				force_fake = true;
			pr_csc(4, "vd%d: sink cap changed when idle\n",
			       vd_path + 1);
		}

		/* handle change between output mode*/
		if (prev_vmode[vd_path] != vinfo->mode) {
			if (is_video_layer_on(vd_path))
				null_vf_cnt[vd_path] = 0;
			else
				force_fake = true;
			prev_vmode[vd_path] = vinfo->mode;
			pr_csc(4, "vd%d: output display mode changed\n",
			       vd_path + 1);
		}

		/* handle change between output mode*/
		if (prev_color_fmt[vd_path] != vinfo->viu_color_fmt) {
			if (is_video_layer_on(vd_path))
				null_vf_cnt[vd_path] = 0;
			else
				force_fake = true;
			prev_color_fmt[vd_path] = vinfo->viu_color_fmt;
			pr_csc(4, "vd%d: output color format changed\n",
			       vd_path + 1);
			pr_csc(4, "p_c_fmt[top%d] = %d v_c_fmt = %d",
				   vd_path,
				   prev_color_fmt[vd_path],
				   vinfo->viu_color_fmt);
		}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
		if (cur_hdmi_out_fmt != vinfo->vpp_post_out_color_fmt) {
			if (is_video_layer_on(vd_path))
				null_vf_cnt[vd_path] = 0;
			else
				force_fake = true;
			//cur_hdmi_out_fmt = vinfo->vpp_post_out_color_fmt;
			pr_csc(4, "vd%d: hdmi out format changed\n",
				vd_path + 1);
		}
#endif
		/* handle eye protect mode */
		if (cur_eye_protect_mode != wb_val[0] &&
		    vd_path == VD1_PATH) {
			if (is_video_layer_on(vd_path))
				null_vf_cnt[vd_path] = 0;
			else
				force_fake = true;
			pr_csc(4, "vd%d: eye_protect_mode changed\n",
			       vd_path + 1);
		}

		/* gxl handle sdr_mode change bug fix. */
		if ((sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		    !cpu_after_eq(MESON_CPU_MAJOR_ID_G12A) &&
		    (!(vinfo->mode == VMODE_LCD || vinfo->mode == VMODE_eDP ||
		    vinfo->mode == VMODE_DUMMY_ENCP))) {
			if (sdr_mode != cur_sdr_mode) {
				force_fake = true;
				cur_sdr_mode = sdr_mode;
				pr_csc(4, "vd%d: sdr_mode changed\n",
				       vd_path + 1);
			}
		}

		/* handle sdr_mode change */
		if (is_video_layer_on(vd_path) &&
		    (sink_hdr_support(vinfo) & HDR_SUPPORT) &&
		    ((cpu_after_eq(MESON_CPU_MAJOR_ID_GXL)) &&
		     (!(vinfo->mode == VMODE_LCD || vinfo->mode == VMODE_eDP ||
		     vinfo->mode == VMODE_DUMMY_ENCP)))) {
			if (cpu_after_eq(MESON_CPU_MAJOR_ID_G12A)) {
				if (sdr_mode != cur_sdr_mode) {
					null_vf_cnt[vd_path] = 0;
					cur_sdr_mode = sdr_mode;
					pr_csc(4, "vd%d: sdr_mode changed\n",
					       vd_path + 1);
				}
			} else {
				if ((sdr_process_mode[vd_path] != PROC_SDR_TO_HDR &&
				     sdr_mode > 0) ||
				    (sdr_process_mode[vd_path] > PROC_BYPASS &&
				     sdr_process_mode[vd_path] != PROC_OFF &&
				     sdr_mode == 0)) {
					null_vf_cnt[vd_path] = 0;
					pr_csc(4, "vd%d: sdr_mode changed\n",
					       vd_path + 1);
				}
			}
		}
		if (!is_amdv_enable() &&
			get_hdr_policy() != cur_hdr_policy &&
			chip_cls_id != TV_CHIP) {
			null_vf_cnt[vd_path] = 1;
			toggle_frame = 1;
		} else if (!is_video_layer_on(vd_path) &&
			   (video_process_status[vd_path]
			    == HDR_MODULE_ON)) {
			null_vf_cnt[vd_path] = 1;
			toggle_frame = 1;
		} else if (force_fake) {
			null_vf_cnt[vd_path] = 1;
			toggle_frame = 1;
		} else if (csc_en & 0x10) {
			toggle_frame = null_vf_max;
		} else if (vd_path == VD1_PATH &&
			   amdv_enable && !is_amdv_enable()) {
			/*dv enable->disable*/
			null_vf_cnt[vd_path] = 1;
			toggle_frame = 1;
			pr_csc(8, "vd%d: dv enable->disable\n", vd_path + 1);
		} else if ((get_cpu_type() == MESON_CPU_MAJOR_ID_T7 ||
			chip_type_id == chip_a9) &&
			vd_path == VD2_PATH &&
			get_vout2_change()) {
			null_vf_cnt[vd_path] = 1;
			toggle_frame = 1;
			pr_csc(8, "vout2 hdmitx mode changed\n");
		} else {
			toggle_frame = 0;
		}
		if (vd_path == VD1_PATH)
			amdv_enable = is_amdv_enable();

		if (null_vf_cnt[vd_path] == toggle_frame) {
			if (null_vf_cnt[vd_path] == 0) {
				/* video on */
				video_process_flags[vd_path] |=
					PROC_FLAG_FORCE_PROCESS;
				return 0;
			}
			/* video off */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			int dv_hdr_policy = 0;
			enum hdr_type_e source_type = UNKNOWN_SOURCE;

			if (is_amdv_enable()) {
				/* dolby enable */
				dv_hdr_policy = get_amdv_hdr_policy(vf);
				source_type = get_source_type(VD1_PATH, vpp_index, vf);
				pr_csc(8,
				       "vd%d: %d %d Fake SDR frame%s, dv on=%d, policy=%d, hdr policy=0x%x, height %d, width %d\n",
				       vd_path + 1,
				       null_vf_cnt[vd_path],
				       toggle_frame,
				       is_video_layer_on(vd_path) ?
				       " " : ", video off",
				       is_amdv_on(),
				       get_amdv_policy(),
				       dv_hdr_policy,
				       cur_vd_h,
				       cur_vd_w);
				if (cur_sbtm_mode[vd_path] != sbtm_mode &&
					sbtm_mode_support_get() &&
					(get_source_type(vd_path, vpp_index, vf) == HDRTYPE_HDR10 ||
					(get_hdr_policy() != 1 &&
					get_source_type(vd_path, vpp_index, vf) == HDRTYPE_SDR))) {
					send_fake_frame = true;
					video_process_status[vd_path] = HDR_MODULE_ON;
					pr_csc(12, "dv on and sbtm[vd%d] on, set HDR_MODULE_ON.\n",
						vd_path + 1);
				} else if (vd_path == VD2_PATH || // TODO, add vd3??
					(vd_path == VD1_PATH &&
					(source_type == HDRTYPE_HDR10PLUS ||
					source_type == HDRTYPE_MVC ||
					source_type == HDRTYPE_CUVA_HDR ||
					source_type == HDRTYPE_CUVA_HLG ||
					source_type == HDRTYPE_PRIMESL ||
					((source_type == HDRTYPE_HDR10 ||
					source_type == HDRTYPE_HDR10_709) &&
					!(dv_hdr_policy & 1)) ||
					(source_type == HDRTYPE_HLG &&
					!(dv_hdr_policy & 2)) ||
					((source_type == HDRTYPE_SDR ||
					source_type == HDRTYPE_SDR2020) &&
					!(dv_hdr_policy & 0x20)) ||
					((get_dv_support_info() & 7) != 7) ||
					((cur_vd_w  > 4096 || cur_vd_h > 2160) &&
					!support_8k_amdv())))) {
					/* and VD1 adaptive or VD2*/
					/* or always hdr hdr+/hlg bypass */
					/* faked vframe to switch matrix */
					/* 2020 to 601 when video disabled */
					/* and bypass hdr module for dv core*/
					send_fake_frame = true;
					video_process_status[vd_path] = HDR_MODULE_OFF;
					pr_csc(4,
					       "%d:set video_process_status[VD%d] = MODULE_OFF\n",
					       __LINE__, vd_path + 1);
				}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
				//dv enable, hdmi 8k out dsc enable, use post matrix for yuv2rgb
				if (cur_hdmi_out_fmt != vinfo->vpp_post_out_color_fmt) {
					if (chip_type_id == chip_s5)
						output_color_fmt_convert(vpp_index);
					cur_hdmi_out_fmt = vinfo->vpp_post_out_color_fmt;
					pr_csc(8, "dv on:Fake frame: hdmi out fmt changed = 0x%x\n",
						cur_hdmi_out_fmt);
				}
#endif
			} else {
#endif
				/* dolby disable */
				pr_csc(8,
				       "vd%d: %d %d Fake SDR frame%s, policy =%d, cur_policy =%d\n",
				       vd_path + 1,
				       null_vf_cnt[vd_path],
				       toggle_frame,
				       is_video_layer_on(vd_path) ?
				       " " : ", video off",
				       get_hdr_policy(),
				       cur_hdr_policy);
				send_fake_frame = true;
				if (get_hdr_policy() == 1) {
				/* adaptive hdr */
				/* faked vframe to switch matrix */
				/* turn off hdr module */
					video_process_status[vd_path] =
						HDR_MODULE_OFF;
					pr_csc(4,
					       "%d:set video_process_status[VD%d] = MODULE_OFF\n",
					       __LINE__, vd_path + 1);
				} else {
				/* always hdr */
				/* faked vframe to switch matrix */
				/* hdr module to handle osd */
					video_process_status[vd_path] =
						HDR_MODULE_ON;
					pr_csc(4,
					       "%d:set video_process_status[VD%d] = MODULE_ON\n",
					       __LINE__, vd_path + 1);
				}
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			}
#endif
			if (send_fake_frame) {
				memset(&fake_vframe, 0x0,
				       sizeof(struct vframe_s));
				fake_vframe.source_type =
					VFRAME_SOURCE_TYPE_OTHERS;
				fake_vframe.signal_type = 0;
				fake_vframe.width = 1920;
				fake_vframe.height = 1080;
				pa = &fake_vframe.prop.master_display_colour;
				pa->present_flag = 0x80000000;
				fake_vframe.type = 0;
				size =
				sizeof(struct vframe_master_display_colour_s);
				memset(&fake_vframe.prop.master_display_colour,
				       0,
				       size);
				fake_frame_flag[vd_path] = 1;
				if (vd_path == VD1_PATH)
					fake_frame_set_vd1_delink_flag(LINK_ON);
				vpp_matrix_update(&fake_vframe, vinfo,
					CSC_FLAG_TOGGLE_FRAME | CSC_FLAG_FORCE_SIGNAL,
					vd_path, vpp_index);
				fake_frame_flag[vd_path] = 0;
				last_vf[vd_path] = NULL;
				null_vf_cnt[vd_path] = null_vf_max + 1;
				fg_vf_sw_dbg = 4;
				dbg_vf[vd_path] = NULL;
				video_process_status[vd_path] =
					HDR_MODULE_BYPASS;
				cur_signal_type[vd_path] = 0xffffffff;
				pr_csc(4,
				       "%d: set video_process_status[VD%d] = HDR_MODULE_BYPASS\n",
				       __LINE__, vd_path + 1);
				if (vd_path == VD2_PATH && // should we add vd3 here?? TODO
				    (is_video_layer_on(VD1_PATH) ||
				     video_layer_wait_on[VD1_PATH]))
					video_process_flags[VD1_PATH] |=
						PROC_FLAG_FORCE_PROCESS;
			}
		}
	}

	return 0;
}

void force_toggle(void)
{
	enum vd_path_e vd_path;

	for (vd_path = VD1_PATH; vd_path < VD_PATH_MAX; vd_path++) {
		if (null_vf_cnt[vd_path] == 0) {
			video_process_flags[vd_path] |=
				PROC_FLAG_FORCE_PROCESS;
			pr_csc(2, "vd%d: force toggle for API set\n",
				vd_path + 1);
		}
	}
}

void get_source_csc_info(int vpp_index, int *source_type, int *csc_type)
{
	if (!source_type || !csc_type)
		return;

	*source_type = get_source_type(VD1_PATH, vpp_index, NULL);
	*csc_type = get_csc_type();
}

static unsigned int pre_osd_gamut_conv_type;
void amvecm_osd_matrix_process(enum vd_path_e vd_path,
	enum vpp_index_e vpp_index)
{
	enum hdr_process_sel cur_hdr_process;
	unsigned int tmp_fp, tmp_pp;
	struct vinfo_s *vinfo;
	enum hdr_type_e type[VD_PATH_MAX];
	struct matrix_s m = {
		{0, 0, 0},
		{
			{0x0800, 0x0, 0x0},
			{0x0, 0x0800, 0x0},
			{0x0, 0x0, 0x0800},
		},
		{0, 0, 0},
		1,
	};

	if (vd_path == VD1_PATH &&
		pre_osd_gamut_conv_type != osd_gamut_conv_type) {
		pre_osd_gamut_conv_type = osd_gamut_conv_type;
		tmp_fp = force_primary;
		tmp_pp = primary_policy;
		vinfo = get_current_vinfo();

		switch (osd_gamut_conv_type) {
		case 1:
			force_primary = 0;
			type[0] = HDRTYPE_SDR;
			break;
		case 2:
			force_primary = 0;
			primary_policy = 1;
			type[0] = HDRTYPE_HDR10;
			break;
		case 3:
			force_primary = 0;
			type[0] = HDRTYPE_SDR2020;
			break;
		case 0:
		default:
			force_primary = tmp_fp;
			primary_policy = tmp_pp;
			cur_hdr_process = hdr_func(OSD1_HDR, HDR_BYPASS | RGB_OSD,
				vinfo, NULL, vpp_index);
			cur_hdr_process = hdr_func(OSD3_HDR, HDR_BYPASS | RGB_OSD,
				vinfo, NULL, vpp_index);
			return;
		}

		gamut_convert_process(vinfo, type, vd_path,
			&m, 11, DEST_NONE);
		force_primary = tmp_fp;
		primary_policy = tmp_pp;
		cur_hdr_process = hdr_func(OSD1_HDR, HDR_BYPASS | RGB_OSD,
			vinfo, &m, vpp_index);
		cur_hdr_process = hdr_func(OSD3_HDR, HDR_BYPASS | RGB_OSD,
			vinfo, &m, vpp_index);
	}
}

//unsigned int cur_signal_type_dpss = 0xffffffff;
unsigned int cur_ext_signal_type_dpss;
unsigned int pre_src_type_dpss = VFRAME_SOURCE_TYPE_COMP;
unsigned int cur_csc_type_dpss = 0xffff;
enum hdr_type_e cur_source_format_dpss;
/* 0: sdr->sdr, 1:sdr->hdr, 2:sdr->hlg, 3:sdr->cuva, 4:sdr->cuva_hlg*/
unsigned int sdr_process_mode_dpss;
unsigned int cur_sdr_process_mode_dpss = PROC_OFF;
/* 0:hdr->hdr, 1:hdr->sdr, 2:hdr->hlg, 3:hdr->cuva */
/* 4:hdr->cuva_hlg*/
unsigned int hdr_process_mode_dpss;
unsigned int cur_hdr_process_mode_dpss = PROC_OFF;
/* 0:bypass, 1:hdr10p->hdr, 2:hdr10p->sdr, 3:hdr10p->hlg */
/* 4:hdr10p->cuva, 5:hdr10p->cuva_hlg*/
unsigned int hdr10_plus_process_mode_dpss;
unsigned int cur_hdr10_plus_process_mode_dpss = PROC_OFF;
/* 0:hlg->hlg, 1:hlg->sdr 2:hlg->hdr, 3:hlg->cuva*/
/* 4:hdr->cuva_hlg*/
unsigned int hlg_process_mode_dpss;
unsigned int cur_hlg_process_mode_dpss = PROC_OFF;
/* 0:bypass, 1:cuva->sdr, 2:cuva->hdr, 3:cuva->hlg */
/* 4:cuva->hdr10p, 5:cuva->cuva_hlg*/
unsigned int cuva_hdr_process_mode_dpss;
unsigned int cur_cuva_hdr_process_mode_dpss = PROC_OFF;
/* 0:bypass, 1:cuva_hlg->sdr, 2:cuva_hlg->hdr, 3:cuva_hlg->hlg */
/* 4:cuva_hlg->hdr, 5:cuva_hlg->cuva*/
unsigned int cuva_hlg_process_mode_dpss;
unsigned int cur_cuva_hlg_process_mode_dpss = PROC_OFF;

unsigned int sdr_ext_mode_dpss;
unsigned int hdr_core_fix_mode;
unsigned int dct_status_dpss;
unsigned int pre_dct_status_dpss;

static int force_vpp_index = VPP_VCBUS;//VPP_DPSS;
static uint force_source_format;
static uint dpss_tmo = 1;

int hdr_policy_for_dpss(enum hdr_type_e source_format, struct vframe_s *vf)
{
	int change_flag = 0;

	switch (source_format) {
	case HDRTYPE_SDR:
	case HDRTYPE_SDR2020:
	default:
		if (!sdr_ext_mode_dpss)
			sdr_process_mode_dpss = PROC_BYPASS;
		else
			sdr_process_mode_dpss = PROC_SDR_TO_HDR;
		hdr_process_mode_dpss = PROC_BYPASS;
		hdr10_plus_process_mode_dpss = PROC_BYPASS;
		hlg_process_mode_dpss = PROC_BYPASS;
		cuva_hdr_process_mode_dpss = PROC_BYPASS;
		cuva_hlg_process_mode_dpss = PROC_BYPASS;
		break;
	case HDRTYPE_PRIMESL:
		/* primesl process */
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_PRIME_SL
		if (get_prime_sl_hdr_process_policy(vf) == PRIME_SL_HDR_MODE_2020_TO_709) {
			/* same as hdr ->sdr */
			sdr_process_mode_dpss = PROC_BYPASS;
			hdr_process_mode_dpss = PROC_HDR_TO_SDR;
		} else {
			/* bypass */
			sdr_process_mode_dpss = PROC_BYPASS;
			hdr_process_mode_dpss = PROC_BYPASS;
		}
#endif
		hdr10_plus_process_mode_dpss = PROC_BYPASS;
		hlg_process_mode_dpss = PROC_BYPASS;
		cuva_hdr_process_mode_dpss = PROC_BYPASS;
		cuva_hlg_process_mode_dpss = PROC_BYPASS;
		break;
	case HDRTYPE_HDR10:
	case HDRTYPE_HDR10_709:
		sdr_process_mode_dpss = PROC_BYPASS;
		hdr_process_mode_dpss = PROC_HDR_TO_SDR;
		hdr10_plus_process_mode_dpss = PROC_BYPASS;
		hlg_process_mode_dpss = PROC_BYPASS;
		cuva_hdr_process_mode_dpss = PROC_BYPASS;
		cuva_hlg_process_mode_dpss = PROC_BYPASS;

		if (hdr_set_on != 1)
			hdr_process_mode_dpss = PROC_BYPASS;
		break;
	case HDRTYPE_HDR10PLUS:
		sdr_process_mode_dpss = PROC_BYPASS;
		hdr_process_mode_dpss = PROC_BYPASS;
		hdr10_plus_process_mode_dpss = PROC_HDRP_TO_SDR;
		hlg_process_mode_dpss = PROC_BYPASS;
		cuva_hdr_process_mode_dpss = PROC_BYPASS;
		cuva_hlg_process_mode_dpss = PROC_BYPASS;

		if (hdr10p_set_on != 1)
			hdr10_plus_process_mode_dpss = PROC_BYPASS;
		break;
	case HDRTYPE_HLG:
		sdr_process_mode_dpss = PROC_BYPASS;
		hdr_process_mode_dpss = PROC_BYPASS;
		hdr10_plus_process_mode_dpss = PROC_BYPASS;
		hlg_process_mode_dpss = PROC_HLG_TO_SDR;
		cuva_hdr_process_mode_dpss = PROC_BYPASS;
		cuva_hlg_process_mode_dpss = PROC_BYPASS;

		if (hdr_set_on != 1)
			hlg_process_mode_dpss = PROC_BYPASS;
		break;
	case HDRTYPE_CUVA_HDR:
		sdr_process_mode_dpss = PROC_BYPASS;
		hdr_process_mode_dpss = PROC_BYPASS;
		hdr10_plus_process_mode_dpss = PROC_BYPASS;
		hlg_process_mode_dpss = PROC_BYPASS;
		cuva_hdr_process_mode_dpss = PROC_CUVA_TO_SDR;
		cuva_hlg_process_mode_dpss = PROC_BYPASS;
		break;
	case HDRTYPE_CUVA_HLG:
		sdr_process_mode_dpss = PROC_BYPASS;
		hdr_process_mode_dpss = PROC_BYPASS;
		hdr10_plus_process_mode_dpss = PROC_BYPASS;
		hlg_process_mode_dpss = PROC_BYPASS;
		cuva_hdr_process_mode_dpss = PROC_BYPASS;
		cuva_hlg_process_mode_dpss = PROC_CUVAHLG_TO_SDR;
		break;
	}

	if (cur_sdr_process_mode_dpss
		!= sdr_process_mode_dpss)
		change_flag |= SIG_HDR_MODE;

	if (cur_hdr_process_mode_dpss
		!= hdr_process_mode_dpss)
		change_flag |= SIG_HDR_MODE;

	if (cur_hlg_process_mode_dpss
		!= hlg_process_mode_dpss)
		change_flag |= SIG_HLG_MODE;

	if (cur_hdr10_plus_process_mode_dpss
		!= hdr10_plus_process_mode_dpss)
		change_flag |= SIG_HDR10_PLUS_MODE;

	if (cur_cuva_hdr_process_mode_dpss
		!= cuva_hdr_process_mode_dpss)
		change_flag |= SIG_CUVA_HDR_MODE;

	if (cur_cuva_hlg_process_mode_dpss
		!= cuva_hlg_process_mode_dpss)
		change_flag |= SIG_CUVA_HLG_MODE;

	if (cur_source_format_dpss
		!= source_format)
		change_flag |= SIG_SRC_CHG;

	cur_source_format_dpss = source_format;

	return change_flag;
}

int signal_type_detect_for_dpss(struct vframe_s *vf)
{
	int ret;
	int i, j;
	int change_flag = 0;
	u32 limit_full = 0;
	u32 src_height = 0;
	u32 signal_type = 0;
	u32 ext_signal_type = 0;
	u32 default_signal_type;
	struct vframe_master_display_colour_s *p_cur = NULL;
	struct vframe_master_display_colour_s *p_new = NULL;
	struct vframe_master_display_colour_s cus;
	enum vd_path_e vd_path = VD1_PATH;
	unsigned int h_rate = 0;
	unsigned int src_h = 0;
	unsigned int src_compheight = 0;

	if (!vf)
		return 0;

	h_rate = vf->dpss_pps_dsy;

	if (h_rate) {
		src_h = vf->height / (h_rate + 1);
		src_compheight = vf->compHeight / (h_rate + 1);
	} else {
		src_h = vf->height;
		src_compheight = vf->compHeight;
	}

	ext_signal_type = vf->ext_signal_type;
	limit_full = (vf->signal_type >> 25) & 0x01;
	cur_vf_src_type_dpss = vf->source_type;

	if (vf->source_type == VFRAME_SOURCE_TYPE_TUNER ||
		vf->source_type == VFRAME_SOURCE_TYPE_CVBS ||
		vf->source_type == VFRAME_SOURCE_TYPE_COMP ||
		vf->source_type == VFRAME_SOURCE_TYPE_HDMI) {
		default_signal_type =
			/* default 709 limit */
			(1 << 29) /* video available */
			| (5 << 26) /* unspecified */
			| (limit_full << 25) /* limit */
			| (1 << 24) /* color available */
			| (1 << 16) /* bt709 */
			| (1 << 8) /* bt709 */
			| (1 << 0); /* bt709 */
	} else { /* for local play */
		if (vf->type & VIDTYPE_COMPRESS)
			src_height = src_compheight;
		else
			src_height = src_h;

		if (src_height >= 720)
			default_signal_type =
				/* HD default 709 limit */
				(1 << 29)
				| (5 << 26)
				| (0 << 25)
				| (1 << 24)
				| (1 << 16)
				| (1 << 8)
				| (1 << 0);
		else
			default_signal_type =
				/* SD default 601 limited */
				(1 << 29)
				| (5 << 26)
				| (0 << 25)
				| (1 << 24)
				| (3 << 16) /* bt601 */
				| (3 << 8) /* bt601 */
				| (3 << 0); /* bt601 */
	}

	if (vf->signal_type & (1 << 29))
		signal_type = vf->signal_type;
	else
		signal_type = default_signal_type;

	p_new = &vf->prop.master_display_colour;
	p_cur = &cur_master_display_colour[vd_path];

	/* customer overwrite */
	if (customer_master_display_en &&
		(p_new->present_flag & 0x80000000) == 0) {
		signal_type =
			(1 << 29)
			| (5 << 26)
			| (0 << 25)
			| (1 << 24)
			| (9 << 16) /* 2020 */
			| (16 << 8) /* 2084 */
			| (9 << 0); /* 2020 */

		for (i = 0; i < 3; i++)
			for (j = 0; j < 2; j++)
				cus.primaries[i][j] =
				customer_master_display_param[i * 2 + j];

		for (i = 0; i < 2; i++) {
			cus.white_point[i] =
				customer_master_display_param[6 + i];
			cus.luminance[i] =
				customer_master_display_param[8 + i];
		}

		cus.present_flag = 1;
		p_new = &cus;
	}

	/* only check primary for new = bt2020 or cur = bt2020 */
	if (p_new && p_cur &&
		(((signal_type >> 16) & 0xff) == 9 || p_cur->present_flag)) {
		ret = hdr10_primaries_changed(p_new, p_cur);
		if (ret)
			change_flag |= SIG_PRI_INFO;
	}

	if (change_flag & SIG_PRI_INFO) {
		pr_csc(128, "dpss vd%d Master_display_colour changed %x flag %x.\n",
			vd_path + 1, ret, p_cur->present_flag);
		print_primaries_info(p_cur);
	}

	if (signal_type != cur_signal_type_dpss) {
		pr_csc(128, "dpss vd%d Signal type changed from 0x%x to 0x%x.\n",
			vd_path + 1, cur_signal_type_dpss, signal_type);
		change_flag |= SIG_CS_CHG;
		cur_signal_type_dpss = signal_type;
	}

	if (ext_signal_type != cur_ext_signal_type_dpss) {
		pr_csc(128, "dpss vd%d ext_Signal type changed from 0x%x to 0x%x.\n",
			vd_path + 1, cur_ext_signal_type_dpss, ext_signal_type);
		change_flag |= SIG_CS_CHG;
		cur_ext_signal_type_dpss = ext_signal_type;
	}

	if (pre_src_type_dpss != vf->source_type) {
		pr_csc(128, "dpss vd%d Signal source changed from 0x%x to 0x%x.\n",
			vd_path + 1, pre_src_type_dpss, vf->source_type);
		change_flag |= SIG_SRC_CHG;
		pre_src_type_dpss = vf->source_type;
	}

	if (vecm_latch_flag & FLAG_HDR_OOTF_LATCH) {
		change_flag |= SIG_HDR_OOTF_CHG;
		vecm_latch_flag &= ~FLAG_HDR_OOTF_LATCH;
		pr_csc(128, "dpss ootf curve changed.\n");
	}

	if (vecm_latch_flag & FLAG_COLORPRI_LATCH) {
		change_flag |= SIG_PRI_INFO;
		vecm_latch_flag &= ~FLAG_COLORPRI_LATCH;
		pr_csc(128, "dpss color primary changed.\n");
	}

	if (pq_user_latch_flag & PQ_USER_GMT_WRAPPRE_UPDATE) {
		change_flag |= SIG_PRI_INFO;
		pq_user_latch_flag &= ~PQ_USER_GMT_WRAPPRE_UPDATE;
		pr_csc(128, "dpss gamut wrapper changed.\n");
	}

	if (gamut_conv_enable != pre_gamut_conv_en) {
		change_flag |= SIG_CS_CHG;
		pre_gamut_conv_en = gamut_conv_enable;
		pr_csc(128, "dpss gamut convert changed = 0x%x\n",
			gamut_conv_enable);
	}

	if (pre_gamut_mapping1_en != gamut_mapping1_en) {
		change_flag |= SIG_CS_CHG;
		pre_gamut_mapping1_en = gamut_mapping1_en;
		pr_csc(128, "gamut_mapping1_en changed = 0x%x\n",
			gamut_mapping1_en);
	}

	if (vf->type & VIDTYPE_RGB_444) {
		if (cur_rgb_type[vd_path] !=
			(vf->type & VIDTYPE_RGB_444)) {
			change_flag |= SIG_SRC_CHG;
			cur_rgb_type[vd_path] = vf->type & VIDTYPE_RGB_444;
			pr_csc(128, "dpss VIDTYPE RGB changed. vf->type = 0x%x\n",
				vf->type);
		}
	} else {
		if (cur_rgb_type[vd_path] != 0) {
			change_flag |= SIG_SRC_CHG;
			cur_rgb_type[vd_path] = 0;
			pr_csc(128, "dpss VIDTYPE YUV changed. vf->type = 0x%x\n",
				vf->type);
		}
	}

	if (flag_lc_evc != pre_flag_lc_evc &&
		vd_path == VD1_PATH) {
		change_flag |= SIG_SRC_CHG;
		pr_csc(128, "dpss flag_lc_evc changed from 0x%x to 0x%x\n",
			pre_flag_lc_evc, flag_lc_evc);
		pre_flag_lc_evc = flag_lc_evc;
	}

	return change_flag;
}

void calculate_dynamic_curve_for_dpss(struct vframe_s *vf)
{
	enum vd_path_e vd_path = VD1_PATH;
	int vpp_index = force_vpp_index;
	struct vframe_master_display_colour_s *master_info =
		&cur_master_display_colour[VD1_PATH];
	enum hdr_hist_sel hist_select = HIST_E_RGBMAX;
	struct aml_tmo_reg_sw *pre_tmo_reg = NULL;

	hdr_hist_test(vd_path);
	if (hdr_process_mode_dpss == PROC_HDR_TO_SDR &&
		cur_csc_type_dpss == VPP_MATRIX_BT2020YUV_BT2020RGB &&
		(cur_dpss_src_format == HDRTYPE_HDR10 ||
		cur_dpss_src_format == HDRTYPE_HDR10_709)) {
		if (dpss_tmo) {
			if (hdr_hist_select) {
				hist_select = HIST_E_LUMA;
				pre_tmo_reg = tmo_fw_param_get();
				pre_tmo_reg->hdr_hist_sel = HIST_E_LUMA;
			}
			get_hist(vd_path, hist_select, vpp_index);
			hdr10_tm_process_update(master_info, vd_path, vpp_index);
		}
	}

	if (hdr10_plus_process_mode_dpss == PROC_HDRP_TO_SDR &&
		cur_csc_type_dpss == VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC &&
		cur_dpss_src_format == HDRTYPE_HDR10PLUS)
		hdr10_plus_process_update(0, vd_path, vpp_index);

	if (cur_csc_type_dpss == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA) {
		if (cur_dpss_src_format == HDRTYPE_CUVA_HLG)
			cuva_hdr_process_update(cur_source_format_dpss,
				cuva_hlg_process_mode_dpss,
				vd_path, master_info, vpp_index);
		else
			cuva_hdr_process_update(cur_source_format_dpss,
				cuva_hdr_process_mode_dpss,
				vd_path, master_info, vpp_index);
	}
}

enum vpp_matrix_csc_e get_csc_type_for_dpss(unsigned int signal_type)
{
	enum vpp_matrix_csc_e csc_type = VPP_MATRIX_NULL;
	unsigned int cuva_flag = (signal_type >> 31) & 1;
	unsigned int format = (signal_type >> 26) & 7;
	unsigned int range = (signal_type >> 25) & 1;
	unsigned int color_primaries = (signal_type >> 16) & 0xff;
	unsigned int transfer_characteristic = (signal_type >> 8) & 0xff;

	if (color_primaries == 0x1 &&
		transfer_characteristic < 0xe) {
		if (range == 0)
			csc_type = VPP_MATRIX_YUV709_RGB;
		else
			csc_type = VPP_MATRIX_YUV709F_RGB;
	} else if (color_primaries == 0x3 &&
		transfer_characteristic < 0xe) {
		if (range == 0)
			csc_type = VPP_MATRIX_YUV601_RGB;
		else
			csc_type = VPP_MATRIX_YUV601F_RGB;
	} else if (color_primaries == 0x9 ||
		transfer_characteristic >= 0xe) {
		if (transfer_characteristic == 0x10) {
			if (cuva_flag) {
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA;
			/* smpte st-2084 */
			} else {
				if (color_primaries != 0x9)
					pr_csc(1, "\tWARNING: non-standard HDR!!!\n");
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			}
		} else if (transfer_characteristic == 0x12) {
			/* bt2020-10 */
			if (cuva_flag)
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA;
			else
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
		} else if (transfer_characteristic == 0xf) {
			/* bt2020-12 */
			pr_csc(1, "\tWARNING: bt2020-12 HDR!!!\n");
			if (range == 0)
				csc_type = VPP_MATRIX_YUV709_RGB;
			else
				csc_type = VPP_MATRIX_YUV709F_RGB;
		} else if (transfer_characteristic == 0x30) {
			if (color_primaries == 0x9) {
				csc_type =
					VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC;
				if (!is_hdr10plus_enable()) {
					csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
					pr_csc(1,
						"[%s] system not support hdr10+, treat as hdr10\n",
						__func__);
				}
			} else {
				pr_csc(1,
					"\tWARNING: non-standard HDR10+!!!\n");
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			}
		} else if (transfer_characteristic == 0xe) {
			if (color_primaries == 0x9) {
				csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
			} else {
				if (range == 0)
					csc_type = VPP_MATRIX_YUV709_RGB;
				else
					csc_type = VPP_MATRIX_YUV709F_RGB;
			}
		} else if (color_primaries == 0x9 &&
			transfer_characteristic == 0x1) {
			csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB_SDR;
			pr_csc(1, "\tWARNING: SDR2020!!!\n");
		} else {
			pr_csc(1, "\tWARNING: unknown HDR!!!\n");
			if (range == 0)
				csc_type = VPP_MATRIX_YUV709_RGB;
			else
				csc_type = VPP_MATRIX_YUV709F_RGB;
		}
	} else {
		if (format == 0)
			pr_csc(1, "\tWARNING: unknown colour space!!!\n");

		if (range == 0)
			csc_type = VPP_MATRIX_YUV601_RGB;
		else
			csc_type = VPP_MATRIX_YUV601F_RGB;
	}

	return csc_type;
}

enum hdr_type_e get_source_type_for_dpss(unsigned int signal_type)
{
	enum hdr_type_e hdr_type = HDRTYPE_SDR;
	unsigned int cuva_flag = (signal_type >> 31) & 1;
	unsigned int color_primaries = (signal_type >> 16) & 0xff;
	unsigned int transfer_characteristic = (signal_type >> 8) & 0xff;
	enum vpp_matrix_ext_csc_e ext_csc_type = VPP_MATRIX_EXT_NULL;
	unsigned int sc = 0;
	unsigned int sc_ext = 0;

	if ((transfer_characteristic == 0x12 ||
		transfer_characteristic == 0xe) &&
		color_primaries == 0x9) {
		if (cuva_flag)
			hdr_type = HDRTYPE_CUVA_HLG;
		else
			hdr_type = HDRTYPE_HLG;
	} else if (transfer_characteristic == 0x30 &&
		color_primaries == 0x9) {
		if (is_hdr10plus_enable())
			hdr_type = HDRTYPE_HDR10PLUS;
		else
			hdr_type = HDRTYPE_HDR10;
	} else if (transfer_characteristic == 0x10) {
		if (cuva_flag) {
			hdr_type = HDRTYPE_CUVA_HDR;
		} else {
			if (color_primaries == 0x9)
				hdr_type = HDRTYPE_HDR10;
			else
				hdr_type = HDRTYPE_HDR10_709;
		}
	} else {
		if (color_primaries == 0x9)
			hdr_type = HDRTYPE_SDR2020;
		else
			hdr_type = HDRTYPE_SDR;
	}

	if (cur_ext_signal_type_dpss) {
		sc = (cur_ext_signal_type_dpss >> 8) & 0xf;
		sc_ext = (cur_ext_signal_type_dpss >> 12) & 0xf;

		if (sc > 0 && sc <= 2) {
			if (sc == 1)
				ext_csc_type = VPP_MATRIX_SMPTE_ST_170;
			else
				ext_csc_type = VPP_MATRIX_BT_709;
		} else {
			if (sc_ext == 0)
				ext_csc_type = VPP_MATRIX_XVYCC_601;
			else if (sc_ext == 1)
				ext_csc_type = VPP_MATRIX_XVYCC_709;
			else if (sc_ext == 2)
				ext_csc_type = VPP_MATRIX_SYCC_601;
			else if (sc_ext == 3)
				ext_csc_type = VPP_MATRIX_OPYCC_601;
			else if (sc_ext == 4)
				ext_csc_type  = VPP_MATRIX_OP_RGB;
			else if (sc_ext == 5)
				ext_csc_type = VPP_MATRIX_BT_2020_YCC;
			else if (sc_ext == 6)
				ext_csc_type = VPP_MATRIX_BT_2020_RGBORYCC;
			else if (sc_ext == 10)
				ext_csc_type = VPP_MATRIX_SMPTE_ST_2113_P3D65RGB;
			else if (sc_ext == 11)
				ext_csc_type = VPP_MATRIX_SMPTE_ST_2113_P3DCIRGB;
			else if (sc_ext == 12)
				ext_csc_type = VPP_MATRIX_BT_2100;
		}

		if (hdr_type == HDRTYPE_SDR &&
			(ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC)) {
			hdr_type = HDRTYPE_SDR2020;
		}

		if (hdr_type == HDRTYPE_HDR10 ||
			hdr_type == HDRTYPE_HDR10_709) {
			if (ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC) {
				hdr_type = HDRTYPE_HDR10;
			} else {
				hdr_type = HDRTYPE_HDR10_709;
			}
		}
	}

	pr_csc(32, "%s: signal_/source_type=0x%x/0x%x\n",
		__func__, signal_type, hdr_type);

	return hdr_type;
}

void hdr_process_for_dpss(struct vframe_s *vf)
{
	enum vd_path_e vd_path = VD1_PATH;
	enum hdr_type_e source_format;
	int signal_change_flag = 0;
	unsigned int eo_sel = 1;
	struct vframe_master_display_colour_s *master_info =
		&cur_master_display_colour[VD1_PATH];
	enum vpp_matrix_csc_e csc_type = VPP_MATRIX_NULL;
	int vpp_index = force_vpp_index;
	struct vinfo_s *vinfo;
	struct matrix_s m = {
		{0, 0, 0},
		{
			{0x0d49, 0x1b4d, 0x1f6b},
			{0x1f01, 0x0910, 0x1fef},
			{0x1fdb, 0x1f32, 0x08f3},
		},
		{0, 0, 0},
		1
	};
	int sdr_gmt_conv_en = 0;

	/* get_s5_slice_mode() always returns a positive integer ranging from 1 to 4,
	 * never returns a negative error code.
	 */
	/* coverity[check_return] */
	int s5_silce_mode = get_s5_slice_mode();

	if (!vf || !pre_dpss_mode ||
		force_source_format == 0xff || hdr_core_fix_mode ||
		(chip_type_id != chip_t6w && chip_type_id != chip_t6x)) {
//		pr_csc(32, "hdr_dpss: false return.\n");
		return;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_PRIME_SL
	prime_sl_pre_check(vf);
#endif

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if ((is_amdv_enable() && vf && is_amdv_frame(vf)) ||
		(vf->dpss_flg & DPSS_FLG_DDD)) {
//		pr_csc(32, "hdr_dpss: dv case %d return.\n", is_amdv_frame(vf));
		return;
	}
#endif

	vf->dpss_flg |= DPSS_FLG_HDR;

	vinfo = get_current_vinfo();

	signal_change_flag = signal_type_detect_for_dpss(vf);
	source_format = get_source_type_for_dpss(cur_signal_type_dpss);

	if (force_csc_type != 0xff) {
		csc_type = force_csc_type;
//		cur_primesl_type[vd_path] = 0;
	} else {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_PRIME_SL
		prime_sl_process_for_dpss(vf);
#endif

		csc_type = get_csc_type_for_dpss(cur_signal_type_dpss);

		if (get_vframe_src_fmt(vf) == VFRAME_SIGNAL_FMT_HDR10PRIME) {
			source_format = HDRTYPE_PRIMESL;
			csc_type = VPP_MATRIX_BT2020YUV_BT2020RGB;
//			cur_primesl_type[vd_path] = 1;
			vf->dpss_flg |= DPSS_FLG_HDR_SL;
//			pr_csc(32, "SL: vf->dpss_flg DPSS_FLG_HDR_SL\n");
//			pr_csc(32, "[hdr_dpss] HDRTYPE_SL 0x%x, vf/disp/frm_idx=%d/%d/%d\n",
//				vf->dpss_flg, vf->index, vf->index_disp, vf->frame_index);
		} else {
//			cur_primesl_type[vd_path] = 0;
			vf->dpss_flg &= ~DPSS_FLG_HDR_SL;
//			pr_csc(32, "[hdr_dpss] %d, vf/disp/frm_idx=%d/%d/%d, sei_mc:0x%x\n",
//				get_vframe_src_fmt(vf), vf->index, vf->index_disp, vf->frame_index,
//				vf->src_fmt.sei_magic_code);
		}
	}

	cur_dpss_src_format = source_format;

	/*update dynamic metadata*/
	if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC ||
		csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB_CUVA)
		parser_dynamic_metadata(vf);

	if (force_source_format &&
		force_source_format != source_format) {
		source_format = force_source_format;
		signal_change_flag |= SIG_FORCE_CHG;
	}

	signal_change_flag |=
		hdr_policy_for_dpss(source_format, vf);

	pr_csc(256, "[hdr_dpss] signal_change_flag/source_format = 0x%x/0x%x\n",
		signal_change_flag, source_format);

	if (cur_csc_type_dpss != csc_type ||
		(signal_change_flag &
		(SIG_HDR_OOTF_CHG | SIG_PRI_INFO |
		SIG_SRC_CHG | SIG_CS_CHG | SIG_FORCE_CHG |
		SIG_HDR_MODE | SIG_HLG_MODE | SIG_HDR10_PLUS_MODE |
		SIG_CUVA_HDR_MODE | SIG_CUVA_HLG_MODE))) {
		switch (source_format) {
		case HDRTYPE_SDR:
		case HDRTYPE_SDR2020:
			if (sdr_process_mode_dpss == PROC_BYPASS) {
				if (gamut_conv_enable &&
					((source_format == HDRTYPE_SDR2020) ||
					(!gamut_mapping0_param.gmt0_position &&
					!gamut_mapping1_en) ||
					(vpp_color_pri_sel && gamut_mapping1_en))) {
					/*1. gamut0 on osd && gamut1 disable*/
					/*2. hdr gamut convert to 2020*/
					gamut_convert_process(vinfo, &source_format,
						vd_path, &m, 11, DEST_NONE);
					sdr_gmt_conv_en = 1;
				}
				hdr_proc_multi_slices(vf, VD1_HDR,
					sdr_gmt_conv_en ? SDR_GMT_CONVERT : HDR_BYPASS,
					vinfo,
					sdr_gmt_conv_en ? &m : NULL,
					s5_silce_mode, vpp_index);
			} else if (sdr_process_mode_dpss == PROC_SDR_TO_HDR) {
				if (gamut_conv_enable)
					gamut_convert_process(vinfo, &source_format,
						vd_path, &m, 11, DEST_NONE);

				hdr_proc_multi_slices(vf, VD1_HDR, SDR_HDR,
					vinfo, gamut_conv_enable ? &m : NULL,
					s5_silce_mode, vpp_index);
			}
			break;
		case HDRTYPE_PRIMESL:
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_PRIME_SL
		if (get_prime_sl_hdr_process_policy(vf) == PRIME_SL_HDR_MODE_2020_TO_709) {
			gamut_convert_process(vinfo, &source_format,
				vd_path, &m, 8, DEST_NONE);
			eo_clip_proc(master_info, eo_sel);
			hdr_proc_multi_slices(vf, VD1_HDR, SDR_GMT_CONVERT,
				vinfo, &m, s5_silce_mode, vpp_index);
		} else {
			if (gamut_conv_enable) {
				gamut_convert_process(vinfo, &source_format,
					vd_path, &m, 11, DEST_NONE);
			}
			hdr_proc_multi_slices(vf, VD1_HDR, HDR_BYPASS,
					vinfo, NULL, s5_silce_mode, vpp_index);
		}
#endif
			break;
		case HDRTYPE_HDR10:
		case HDRTYPE_HDR10_709:
			if (hdr_process_mode_dpss == PROC_BYPASS) {
				hdr_proc_multi_slices(vf, VD1_HDR, HDR_BYPASS,
					vinfo, NULL, s5_silce_mode, vpp_index);
			} else if (hdr_process_mode_dpss == PROC_HDR_TO_SDR) {
				gamut_convert_process(vinfo, &source_format,
					vd_path, &m, 8, DEST_NONE);
				eo_clip_proc(master_info, eo_sel);
				hdr_proc_multi_slices(vf, VD1_HDR, HDR_SDR,
					vinfo, &m, s5_silce_mode, vpp_index);
			}
			break;
		case HDRTYPE_HLG:
			if (hlg_process_mode_dpss == PROC_BYPASS) {
				hdr_proc_multi_slices(vf, VD1_HDR, HDR_BYPASS,
					vinfo, NULL, s5_silce_mode, vpp_index);
			} else if (hlg_process_mode_dpss == PROC_HLG_TO_SDR) {
				if (gamut_conv_enable)
					gamut_convert_process(vinfo, &source_format,
						vd_path, &m, 14, DEST_NONE);
				hdr_proc_multi_slices(vf, VD1_HDR, HLG_SDR,
					vinfo,
					gamut_conv_enable ? &m : NULL,
					s5_silce_mode, vpp_index);
			}
			break;
		case HDRTYPE_HDR10PLUS:
			if (hdr10_plus_process_mode_dpss == PROC_BYPASS) {
				hdr_proc_multi_slices(vf, VD1_HDR, HDR_BYPASS,
					vinfo, NULL, s5_silce_mode, vpp_index);
			} else if (hdr10_plus_process_mode_dpss == PROC_HDRP_TO_SDR) {
				gamut_convert_process(vinfo, &source_format,
					vd_path, &m, 13, DEST_NONE);
				hdr_proc_multi_slices(vf, VD1_HDR, HDR10P_SDR,
					vinfo, &m, s5_silce_mode, vpp_index);
			}
			break;
		case HDRTYPE_CUVA_HDR:
			if (cuva_hdr_process_mode_dpss == PROC_BYPASS) {
				hdr_proc_multi_slices(vf, VD1_HDR, CUVA_BYPASS,
					vinfo, NULL, s5_silce_mode, vpp_index);
			} else if (cuva_hdr_process_mode_dpss == PROC_CUVA_TO_SDR) {
				if (gamut_conv_enable)
					gamut_convert_process(vinfo, &source_format,
						vd_path, &m, 14, DEST_NONE);
				hdr_proc_multi_slices(vf, VD1_HDR, CUVA_SDR,
					vinfo,
					gamut_conv_enable ? &m : NULL,
					s5_silce_mode, vpp_index);
			}
			break;
		case HDRTYPE_CUVA_HLG:
			if (cuva_hlg_process_mode_dpss == PROC_BYPASS) {
				hdr_proc_multi_slices(vf, VD1_HDR, CUVA_BYPASS,
					vinfo, NULL, s5_silce_mode, vpp_index);
			} else if (cuva_hlg_process_mode_dpss == PROC_CUVAHLG_TO_SDR) {
				if (gamut_conv_enable)
					gamut_convert_process(vinfo, &source_format,
						vd_path, &m, 14, DEST_NONE);
				hdr_proc_multi_slices(vf, VD1_HDR, CUVAHLG_SDR,
					vinfo,
					gamut_conv_enable ? &m : NULL,
					s5_silce_mode, vpp_index);
			}
			break;
		default:
			break;
		}

		vf->dpss_flg |= DPSS_FLG_HDR_CHG;

		pr_csc(128, "csc_type = 0x%x, vf(%p) index=%d, frame_index=%d, dpss_flg=0x%x\n",
			csc_type, vf, vf->index, vf->frame_index, vf->dpss_flg);

		if (cur_sdr_process_mode_dpss !=
			sdr_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_SDR)
				pr_csc(1,
					"am_vecm: vd%d: sdr_process_mode %d to %d\n",
					vd_path + 1,
					cur_sdr_process_mode_dpss,
					sdr_process_mode_dpss);
			cur_sdr_process_mode_dpss =
				sdr_process_mode_dpss;
		}

		if (cur_hdr_process_mode_dpss !=
			hdr_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_HDR10)
				pr_csc(1,
					"am_vecm: vd%d: hdr2020_process_mode %d to %d\n",
					vd_path + 1,
					cur_hdr_process_mode_dpss,
					hdr_process_mode_dpss);
			cur_hdr_process_mode_dpss =
				hdr_process_mode_dpss;
		}

		if (cur_hdr_process_mode_dpss !=
			hdr_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_HDR10_709)
				pr_csc(1,
					"am_vecm: vd%d: hdr709_process_mode %d to %d\n",
					vd_path + 1,
					cur_hdr_process_mode_dpss,
					hdr_process_mode_dpss);
			cur_hdr_process_mode_dpss =
				hdr_process_mode_dpss;
		}

		if (cur_hlg_process_mode_dpss !=
			hlg_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_HLG)
				pr_csc(1,
					"am_vecm: vd%d: hlg_process_mode %d to %d\n",
					vd_path + 1,
					cur_hlg_process_mode_dpss,
					hlg_process_mode_dpss);
			cur_hlg_process_mode_dpss =
				hlg_process_mode_dpss;
		}

		if (cur_hdr10_plus_process_mode_dpss !=
			hdr10_plus_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_HDR10PLUS)
				pr_csc(1,
					"am_vecm: vd%d: hdr10_plus_process_mode %d to %d\n",
					vd_path + 1,
					cur_hdr10_plus_process_mode_dpss,
					hdr10_plus_process_mode_dpss);
			cur_hdr10_plus_process_mode_dpss =
				hdr10_plus_process_mode_dpss;
		}

		if (cur_cuva_hdr_process_mode_dpss !=
			cuva_hdr_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_CUVA_HDR)
				pr_csc(1,
					"am_vecm: vd%d: cuva_hdr_process_mode %d to %d\n",
					vd_path + 1,
					cur_cuva_hdr_process_mode_dpss,
					cuva_hdr_process_mode_dpss);
			cur_cuva_hdr_process_mode_dpss =
				cuva_hdr_process_mode_dpss;
		}

		if (cur_cuva_hlg_process_mode_dpss !=
			cuva_hlg_process_mode_dpss) {
			if (cur_source_format_dpss == HDRTYPE_CUVA_HLG)
				pr_csc(1,
					"am_vecm: vd%d: cuva_hlg_process_mode %d to %d\n",
					vd_path + 1,
					cur_cuva_hlg_process_mode_dpss,
					cuva_hlg_process_mode_dpss);
			cur_cuva_hlg_process_mode_dpss =
				cuva_hlg_process_mode_dpss;
		}

		if (cur_csc_type_dpss != csc_type) {
			pr_csc(1,
				"am_vecm: vd%d: csc from 0x%x to 0x%x.\n",
				vd_path + 1, cur_csc_type_dpss, csc_type);
			if (csc_type == VPP_MATRIX_BT2020YUV_BT2020RGB)
				hdr_first_frame_flag_update();
			cur_csc_type_dpss = csc_type;
		}
	}

	(void)calculate_dynamic_curve_for_dpss(NULL);
}

void update_hdr_path_for_dpss(struct vframe_s *vf)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (is_amdv_enable() && vf && is_amdv_frame(vf))
		return;
#endif

	if (!vf || hdr_core_fix_mode)
		return;

	set_muxio_link_mode(1, vf, VPP_VCBUS);
}

int get_vf_src_fmt(struct vframe_s *vf)
{
	int fmt = VFRAME_SIGNAL_FMT_SDR;
	int signal_cp = 0;
	int signal_tc = 0;

	if (!vf)
		return VFRAME_SIGNAL_FMT_INVALID;

	signal_cp = (vf->signal_type >> 16) & 0xff;
	signal_tc = (vf->signal_type >> 8) & 0xff;

	if ((signal_tc == 18 || signal_tc == 14) &&
		signal_cp == 9) {
		if (signal_cuva)
			fmt = VFRAME_SIGNAL_FMT_CUVA_HLG;
		else
			fmt = VFRAME_SIGNAL_FMT_HLG;
	} else if (signal_tc == 0x30 &&
		(signal_cp == 9 || signal_cp == 2)) {
		fmt = VFRAME_SIGNAL_FMT_HDR10PLUS;
	} else if (signal_tc == 16 &&
		(signal_cp == 9 || signal_cp == 2)) {
		if (signal_cuva)
			fmt = VFRAME_SIGNAL_FMT_CUVA_HDR;
		else
			fmt = VFRAME_SIGNAL_FMT_HDR10;
	} else if (signal_tc == 1) {
		if (signal_cp == 9)
			fmt = VFRAME_SIGNAL_FMT_SDR_2020;
		else
			fmt = VFRAME_SIGNAL_FMT_SDR;
	} else {
		fmt = VFRAME_SIGNAL_FMT_SDR;
	}

	return fmt;
}

void video_post_process_for_dpss(struct vframe_s *vf,
	enum vd_path_e vd_path, enum vpp_index_e vpp_index)
{
	enum hdr_type_e gamut_src_format;
	enum mtx_csc_e matrix_csc = MATRIX_NULL;
	int bypass_gamut_wrapper = 0;
	struct vinfo_s *vinfo;
	int fmt;
	int full_range = 0;
	int minus_black_en = 0;
	enum hdr_type_e src_format;

	vinfo = get_current_vinfo();

	if (dpss_mode && vd_path == VD1_PATH && vf) {
		full_range = (vf->signal_type >> 25) & 0x1;
		if (full_range) {
			matrix_csc = MATRIX_YUV709F_RGB;
			minus_black_en = 0;
		} else {
			matrix_csc = MATRIX_YUV709_RGB;
			minus_black_en = 1;
		}

		if (vf->dpss_flg & DPSS_FLG_HDR_CHG) {
			src_format = get_input_hdr_type(vd_path, vf, vpp_index);
			if (src_format != HDRTYPE_SDR && !vpp_color_pri_sel)
				bypass_gamut_wrapper = 1;

			if (vpp_color_pri_sel)
				gamut_src_format = HDRTYPE_HDR10;
			else
				gamut_src_format = HDRTYPE_SDR;

			cal_gamut_mapping_wrapper_matrix(gamut_src_format, vinfo,
					bypass_gamut_wrapper, matrix_csc, vpp_index);

			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_VADJ1_MISC,
				minus_black_en, 1, 1, vpp_index);
			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_VADJ2_MISC,
				minus_black_en, 1, 1, vpp_index);

			if (!watermark_support) {
				mtx_setting(POST2_MTX,
					matrix_csc, MTX_ON);
			} else {
				if (!gamut_mapping0_param.gmt0_position)
					mtx_setting(POST2_MTX,
						matrix_csc, MTX_OFF);
				mtx_setting(POST_MTX,
					matrix_csc, MTX_ON);
			}

			vf->dpss_flg &= ~DPSS_FLG_HDR_CHG;
			pr_csc(128, "gamut_src_fmt/bypass/matrix_csc = 0x%x/%x/%x\n",
				gamut_src_format, bypass_gamut_wrapper, matrix_csc);

			/*set OSD hdr settings*/
			hdr_proc(vf, OSD1_HDR, HDR_BYPASS, vinfo, NULL, vpp_index);
			//hdr_proc(vf, OSD2_HDR, HDR_BYPASS, vinfo, NULL, vpp_index);
			//hdr_proc(vf, OSD3_HDR, HDR_BYPASS, vinfo, NULL, vpp_index);
		} else if (vf->dpss_flg & DPSS_FLG_OUT_DONE &&
			vf->dpss_flg & DPSS_FLG_FORCE_DPSS_DONE) {
			fmt = get_vf_src_fmt(vf);
			if (fmt == VFRAME_SIGNAL_FMT_SDR) {
				VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_VADJ1_MISC,
					minus_black_en, 1, 1, vpp_index);
				VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_VADJ2_MISC,
					minus_black_en, 1, 1, vpp_index);

				if (!watermark_support) {
					mtx_setting(POST2_MTX,
						matrix_csc, MTX_ON);
				} else {
					if (!gamut_mapping0_param.gmt0_position)
						mtx_setting(POST2_MTX,
							matrix_csc, MTX_OFF);
					mtx_setting(POST_MTX,
						matrix_csc, MTX_ON);
				}
			}

			vf->dpss_flg &= ~DPSS_FLG_FORCE_DPSS_DONE;
			pr_csc(128, "fmt = %d, full_range = %d, matrix_csc =0x%x\n",
				fmt, full_range, matrix_csc);

			/*set OSD hdr settings*/
			hdr_proc(vf, OSD1_HDR, HDR_BYPASS, vinfo, NULL, vpp_index);
			//hdr_proc(vf, OSD2_HDR, HDR_BYPASS, vinfo, NULL, vpp_index);
			//hdr_proc(vf, OSD3_HDR, HDR_BYPASS, vinfo, NULL, vpp_index);
		}
	}
}

void hdr_init_for_dpss(struct vframe_s *vf)
{
}

void set_dpss_mode(unsigned int val)
{
	if (force_source_format == 0xff || hdr_core_fix_mode ||
		(chip_type_id != chip_t6w && chip_type_id != chip_t6x))
		return;

	if (dpss_mode != val) {
		pr_csc(128, "%s: dpss_mode %d -> %d\n",
			__func__, dpss_mode, val);

		dpss_mode = val;

		if (dpss_mode && muxio_de_link_status) {
			if (pre_dpss_mode != dpss_mode) {
				pr_csc(128, "%s: pre_dpss_mode %d -> %d\n",
					__func__, pre_dpss_mode, dpss_mode);
				pre_dpss_mode = dpss_mode;
			}

			muxio_ready_flag = 1;
			pr_csc(128, "%s: muxio_ready_flag 0 -> 1\n",
				__func__);
		} else {
			if ((dpss_mode && !muxio_ready_flag) ||
				!dpss_mode)
				muxio_de_link_mode = 1;
			pr_log(0x1000, "%s: muxio_ready_flag:%d\n",
				__func__, muxio_ready_flag);
		}

		if (!val) {
			pr_csc(128, "%s: pre_dpss_mode %d -> %d\n",
				__func__, pre_dpss_mode, 0);
			pre_dpss_mode = 0;
			cur_signal_type_dpss = 0xffffffff;
			cur_ext_signal_type_dpss = 0;
			cur_csc_type_dpss = 0xffff;
			muxio_ready_flag = 0;

//			hdr_proc_multi_slices(NULL,
//				VD1_HDR, HDR_BYPASS,
//				NULL, NULL, 1, VPP_VCBUS);
		}
	}
}

void set_sdr_ext_mode_for_dpss(unsigned int val)
{
	if (sdr_ext_mode_dpss != val) {
		pr_csc(128, "%s: sdr_ext_mode_dpss %d -> %d\n",
			__func__, sdr_ext_mode_dpss, val);

		sdr_ext_mode_dpss = val;
	}
}

void set_muxio_link_mode(unsigned int link_flag,
	struct vframe_s *vf, enum vpp_index_e vpp_index)
{
	int rdma_mode = 0;
	enum vpp_muxio_sel_e cfg_sel = VPP_MUXIO_SEL_DE_LINK;
	unsigned int is_dd_frame = 0;
	unsigned int mute_flag = 0;
	unsigned int h_rate = 0;
	unsigned int w_rate = 0;
	unsigned int src_h = 0;
	unsigned int src_w = 0;

	if (force_source_format == 0xff || hdr_core_fix_mode ||
		(chip_type_id != chip_t6w && chip_type_id != chip_t6x))
		return;

	if (vf) {
		w_rate = vf->dpss_pps_dsx;
		h_rate = vf->dpss_pps_dsy;

		if (h_rate)
			src_h = vf->height / (h_rate + 1);
		else
			src_h = vf->height;

		if (w_rate)
			src_w = vf->width / (w_rate + 1);
		else
			src_w = vf->width;
	}

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (is_amdv_enable() && vf && is_amdv_frame(vf))
		is_dd_frame = 1;
#endif

	if (vf && (vf->source_type == VFRAME_SOURCE_TYPE_HWC ||
		(src_w == 384 && src_h == 180))) {
		mute_flag = 1;
		pr_csc(128, "%s: mute frame.\n", __func__);
	}

	if (mute_flag)
		return;

	if (link_flag) {
		if ((get_muxio_link_status() &&
			pre_dct_status_dpss == dct_status_dpss) &&
			!hdr_core_fix_mode) {
//			pr_csc(128, "[muxio_link]: muxio_link_status true now, skip set.\n");
			return;
		}

		if (dpss_mode) {
			if (!is_dd_frame) {
				if (dct_status_dpss == 1)
					cfg_sel = VPP_MUXIO_SEL_DPSS_DCT_HDR;
				else if (dct_status_dpss == 2)
					cfg_sel = VPP_MUXIO_SEL_DPSS_HDR_DPE;
				else
					cfg_sel = VPP_MUXIO_SEL_DPSS_HDR;
			} else {
				cfg_sel = VPP_MUXIO_SEL_DPSS_DD;
			}
		} else {
			if (!is_dd_frame) {
				if (!flag_lc_evc_src)
					cfg_sel = VPP_MUXIO_SEL_VD1_HDR;
				else
					cfg_sel = VPP_MUXIO_SEL_LC_EVC_HDR;
			} else {
				cfg_sel = VPP_MUXIO_SEL_VD1_DD;
			}
		}

		muxio_de_link_status = 0;
		pre_dct_status_dpss = dct_status_dpss;
	} else {
		if (!muxio_de_link_status)
			osd_csc_update_dpss = 1;

		muxio_de_link_status = 1;
		pre_dct_status_dpss = 0;
	}

	pr_csc(128, "[muxio_link]: link_flag/is_dd_frame/de_link_status/dct=%d/%d/%d/%d\n",
		link_flag, is_dd_frame, muxio_de_link_status, dct_status_dpss);

	if (vf)
		pr_csc(128, "[muxio_link]: vf/index=%px/%d, dpss_mode=%d\n",
			vf, vf->frame_index, dpss_mode);

	if (vpp_index != VPP_VCBUS)
		rdma_mode = 1;

	muxio_config(cfg_sel, rdma_mode, vpp_index);
}

void update_muxio_mode(struct vframe_s *vf,
	enum vpp_index_e vpp_index)
{
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	unsigned int delink_rdy = 0;
	enum frm_src_e nfs = NULL_FRM;
#endif

	if (force_source_format == 0xff || hdr_core_fix_mode ||
		(chip_type_id != chip_t6w && chip_type_id != chip_t6x))
		return;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (is_amdv_enable() && vf && is_amdv_frame(vf)) {
		if (vf->dpss_flg & DPSS_FLG_OUT_DONE)
			nfs = DPSS_FRM;
		else if (vf->dpss_flg & DPSS_FLG_OUT_BYPASS)
			nfs = VD1_FRM;

		delink_rdy = get_dd_mode_update_status();
		if (nfs == VD1_FRM &&
			delink_rdy && dpss_mode &&
			!muxio_de_link_status && muxio_de_link_mode) {
			muxio_de_link_mode = 0;
			pr_log(0x1000, "DV frame:muxio_de_link_status: %d, muxio_de_link_mode:%d\n",
				muxio_de_link_status, muxio_de_link_mode);
		}
		return;
	}
#endif

	if (!vf && !dpss_mode) {
		if (!muxio_de_link_status)
			muxio_de_link_mode = 1;

		if (muxio_de_link_status)
			muxio_ready_flag = 1;
		pr_log(0x1000, "NULL frame:mux_dlk_sta: %d, mu_dlk_mode:%d, mu_rdy_flag:%d\n",
				muxio_de_link_status,
				muxio_de_link_mode, muxio_ready_flag);
	}

	if (muxio_de_link_mode) {
		set_muxio_link_mode(0, NULL, vpp_index);
		muxio_de_link_mode = 0;
		muxio_link_delay_cnt = muxio_link_delay_num;
		pr_log(0x1000, "delink:mux_dlk_sta: %d, mu_dlk_mode:%d, mu_rdy_flag:%d\n",
				muxio_de_link_status,
				muxio_de_link_mode, muxio_ready_flag);
		return;
	}

	if (dpss_mode) {
		if (pre_dpss_mode != dpss_mode) {
			pr_csc(128, "%s: pre_dpss_mode %d -> %d\n",
				__func__, pre_dpss_mode, dpss_mode);
			pre_dpss_mode = dpss_mode;
		} else {
			if (!muxio_ready_flag) {
				muxio_ready_flag = 1;
				pr_csc(128, "%s: muxio_ready_flag 0 -> 1\n",
					__func__);
			}
		}
	}
}

unsigned int get_muxio_ready_for_dpss(void)
{
	if (hdr_core_fix_mode ||
		force_source_format == 0xff)
		return 1;
	else
		return muxio_ready_flag;
}

struct hdr_path_mux_sel_s h_p_s = {
	.path_mux = PATH_DELINK,
	.pre_path_mux = PATH_DELINK,
	.delink_status = 0,
	.mute_cnt = 0,
	.min_mc = 0,

	.frm_src = NULL_FRM,
	.dh_p = NO_PROC,
	.fst_frame = 0,
	.pre_frm_type = SRC_NULL,
	.pre_src = SRC_NO,
};

const char *pm_str[3] = {
	"PATH_DELINK",
	"PATH_VD1",
	"PATH_DPSS"
};

const char *fs_str[3] = {
	"NULL_FRM",
	"VD1_FRM",
	"DPSS_FRM"
};

const char *dh_proc_str[3] = {
	"NO_PROC",
	"D_DD",
	"D_HDR"
};

void fake_frame_set_vd1_delink_flag(unsigned int en)
{
	struct hdr_path_mux_sel_s *p = &h_p_s;

	if (chip_type_id != chip_t6w && chip_type_id != chip_t6x)
		return;

	if (en)
		p->delink_status = DELINK;
	else
		p->delink_status = LINK_ON;

	pr_csc(0x400, "fake frame, set hdr %s for one frame\n",
		p->delink_status ? "delink" : "link vd1");
}

void vd1_dpss_switch_proc(struct vframe_s *vf,
	struct vframe_s *rpt_vf,
	enum vpp_index_e vpp_index)
{
	enum frm_src_e nfs = NULL_FRM;
	enum dh_proc_e ndp = NO_PROC;
	unsigned int is_dd_frame = 0;
	struct hdr_path_mux_sel_s *p = &h_p_s;
	struct vframe_s *pvf = NULL;
	//unsigned int delink_rdy;
	unsigned int dp_mod_byps = 0;
	unsigned int src_chg = 0;

	pvf  = vf ? vf : (rpt_vf ? rpt_vf : NULL);
	pr_log(0x1000, "%s: vf: %p, rpt_vf: %p\n", __func__, vf, rpt_vf);

	if (!pvf) {
		//p->path_mux = PATH_DELINK;
		p->pre_path_mux = PATH_DELINK;
		p->frm_src = NULL_FRM;
		p->dh_p = NO_PROC;
		p->pre_frm_type = SRC_NULL;
		p->pre_src = SRC_NO;

		if (p->mute_cnt) {
			set_video_mute(PATH_SW_MUTE_SET, false);
			p->mute_cnt = 0;
		}

		if (muxio_ready_flag)
			p->delink_status = DELINK;
		else
			p->delink_status = LINK_ON;

		pr_log(0x1000, "%s: no frame, clear status : frm_src:%s,\n"
				"pre_path_mux:%s, ndp:%s, delink=%d\n",
				__func__, fs_str[p->frm_src], pm_str[p->pre_path_mux],
				dh_proc_str[p->dh_p], p->delink_status);

		update_muxio_mode(pvf, vpp_index);
		return;
	}

	if (pvf->dpss_flg & DPSS_FLG_OUT_DONE)
		nfs = DPSS_FRM;
	else if (pvf->dpss_flg & DPSS_FLG_OUT_BYPASS)
		nfs = VD1_FRM;

	if (pvf->dpss_flg & DPSS_FLG_MODULE_BYPASS)
		dp_mod_byps = 1;

	if (pvf->dpss_flg & DPSS_FLG_DDD)
		ndp = D_DD;
	else if (pvf->dpss_flg & DPSS_FLG_HDR)
		ndp = D_HDR;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (is_amdv_enable() && pvf && is_amdv_frame(pvf))
		is_dd_frame = 1;
#endif

	if (is_dd_frame && p->pre_frm_type == SRC_HDR) {
		clr_pre_muxio_val();
		src_chg = 1;
	} else if (is_dd_frame == 0 && p->pre_frm_type == SRC_AMDV) {
		src_chg = 1;
	}

	if (is_dd_frame)
		p->pre_frm_type = SRC_AMDV;
	else
		p->pre_frm_type = SRC_HDR;

	if (!is_dd_frame && pvf->source_type != VFRAME_SOURCE_TYPE_HWC &&
		p->pre_src == SRC_HWC)
		src_chg = 1;

	if (pvf->source_type == VFRAME_SOURCE_TYPE_HWC)
		p->pre_src = SRC_HWC;
	else
		p->pre_src = SRC_STD;

	pr_log(0x800, "frm_src:%s,nfs;%s,pre_pm:%s,pm:%s,ndp:%s,dp_bps=%d,\n"
		"dp_flg:0x%x,dd_frm=%d,frm_idx=%d\n",
			fs_str[p->frm_src], fs_str[nfs],
			pm_str[p->pre_path_mux], pm_str[p->path_mux],
			dh_proc_str[p->dh_p], dp_mod_byps, pvf->dpss_flg,
			is_dd_frame, pvf->frame_index);

	if (pvf->source_type == VFRAME_SOURCE_TYPE_HWC &&
		nfs == VD1_FRM) {
		pr_csc(0x400, "vd1 sw dpss:hwc mute frame. don't need switch path\n");
		return;
	}

	if (p->frm_src != nfs) {
		if (nfs == VD1_FRM && ndp == NO_PROC && p->pre_path_mux != PATH_VD1) {
			//set vd1 hdr/vd setting
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			update_dd_mode(DOLBY5_VD1_MODE);
#endif
			set_dpss_mode(0);
			pr_csc(0x400, "sw01: path sw from dpss to vd1: frm_src:%s, nfs:%s,\n"
				"pre_path_mux:%s, ndp:%s, frame_index=%d\n",
				fs_str[p->frm_src], fs_str[nfs],
				pm_str[p->pre_path_mux], dh_proc_str[ndp], pvf->frame_index);
			p->frm_src = nfs;
			p->path_mux = PATH_VD1;
			p->pre_path_mux = PATH_VD1;
			p->delink_status = LINK_ON;
			if (is_dd_frame)
				muxio_ready_flag = 1;
			else
				muxio_ready_flag = 0;
			//avoid dpss flag error or special case mute video
			if (p->mute_cnt) {
				pr_log(0x400, "%s: vd1 unmute: mute_cnt:%d, frm_idx=%d\n",
					__func__, p->mute_cnt, pvf->frame_index);
				set_video_mute(PATH_SW_MUTE_SET, false);
				p->mute_cnt = 0;
			}
			if (p->fst_frame)
				p->fst_frame = 0;
		} else if (p->frm_src == VD1_FRM && nfs == DPSS_FRM &&
			p->path_mux == PATH_DPSS && p->path_mux != p->pre_path_mux &&
			p->delink_status == DELINK) {
			if (!p->min_mc ||
				p->fst_frame ||
				(p->min_mc && p->mute_cnt >= p->min_mc && !p->fst_frame)) {
				set_video_mute(PATH_SW_MUTE_SET, false);
				p->mute_cnt = 0;
				p->delink_status = LINK_DPSS;
				pr_csc(0x400, "sw01:path sw dpss done,vd mute off:is_dd_frame:%d\n"
				"frm_src:%s,nfs:%s,pre_pm:%s,ndp:%s,fst_frm=%d,mc=%d,frm_idx=%d\n",
					is_dd_frame, fs_str[p->frm_src], fs_str[nfs],
					pm_str[p->pre_path_mux], dh_proc_str[ndp],
					p->fst_frame, p->mute_cnt, pvf->frame_index);
				p->frm_src = nfs;
				p->pre_path_mux = p->path_mux;
				if (p->fst_frame)
					p->fst_frame = 0;
			} else {
				if (p->mute_cnt)
					p->mute_cnt++;
				pr_csc(0x400, "sw01:sw dpss,force mute:is_dd_frame:%d,min_mc:%d\n"
				"frm_src:%s,nfs:%s,pre_pm:%s,ndp:%s,fst_frm=%d,mc=%d,frm_idx=%d\n",
					is_dd_frame, p->min_mc,
					fs_str[p->frm_src], fs_str[nfs],
					pm_str[p->pre_path_mux], dh_proc_str[ndp],
					p->fst_frame, p->mute_cnt, pvf->frame_index);
			}
		} else if (nfs == DPSS_FRM && p->pre_path_mux != PATH_DPSS) {
			p->delink_status = LINK_DPSS;
			pr_csc(0x400, "sw01: path on dpss: frm_src:%s, nfs:%s,\n"
				"pre_path_mux:%s, ndp:%s, fst_frm=%d, frm_idx=%d\n",
				fs_str[p->frm_src], fs_str[nfs],
				pm_str[p->pre_path_mux], dh_proc_str[ndp],
				p->fst_frame, pvf->frame_index);
			p->frm_src = DPSS_FRM;
			p->path_mux = PATH_DPSS;
			p->pre_path_mux = PATH_DPSS;
			//avoid dpss flag error or special case mute video
			if (p->mute_cnt) {
				pr_log(0x400, "%s:dpss unmute:mute_cnt:%d,frm_idx=%d,fst_frm=%d\n",
					__func__, p->mute_cnt, pvf->frame_index, p->fst_frame);
				set_video_mute(PATH_SW_MUTE_SET, false);
				p->mute_cnt = 0;
			}
			if (p->fst_frame)
				p->fst_frame = 0;
		}
	} else {
		//for hdr game/dv game switch case
		if (nfs == VD1_FRM && ndp == NO_PROC &&
			p->pre_path_mux == PATH_VD1 && p->path_mux == PATH_VD1 && src_chg) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			update_dd_mode(DOLBY5_VD1_MODE);
#endif
			set_dpss_mode(0);
			pr_csc(0x400, "sw01:dv/hdr src chg on vd1:src_chg:%d,frm_src:%s,nfs:%s,\n"
				"pre_path_mux:%s, ndp:%s, frame_index=%d\n",
				src_chg, fs_str[p->frm_src], fs_str[nfs],
				pm_str[p->pre_path_mux], dh_proc_str[ndp], pvf->frame_index);
			p->frm_src = nfs;
			p->path_mux = PATH_VD1;
			p->pre_path_mux = PATH_VD1;
			p->delink_status = LINK_ON;
			if (is_dd_frame)
				muxio_ready_flag = 1;
			else
				muxio_ready_flag = 0;
			//avoid dpss flag error or special case mute video
			if (p->mute_cnt) {
				pr_log(0x400, "%s: vd1 unmute: mute_cnt:%d, frm_idx=%d\n",
					__func__, p->mute_cnt, pvf->frame_index);
				set_video_mute(PATH_SW_MUTE_SET, false);
				p->mute_cnt = 0;
			}
			if (p->fst_frame)
				p->fst_frame = 0;
		}
	}

	if (p->frm_src == VD1_FRM && nfs == VD1_FRM &&
		p->path_mux == PATH_DPSS && p->path_mux != p->pre_path_mux) {
		if (dp_mod_byps) {
			pr_csc(0x400, "sw01:new vd1 frame, mute off,dp_mod_byps=%d\n"
				"frm_src:%s,nfs:%s,pre_pm:%s,pm:%s,ndp:%s,mute_cnt=%d,frm_idx=%d\n",
				dp_mod_byps, fs_str[p->frm_src], fs_str[nfs],
				pm_str[p->pre_path_mux], pm_str[p->path_mux], dh_proc_str[ndp],
				p->mute_cnt, pvf->frame_index);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
			update_dd_mode(DOLBY5_VD1_MODE);
#endif
			set_dpss_mode(0);
			p->path_mux = PATH_VD1;
			p->delink_status = LINK_ON;
			if (is_dd_frame)
				muxio_ready_flag = 1;
			else
				muxio_ready_flag = 0;
			if (p->mute_cnt) {
				set_video_mute(PATH_SW_MUTE_SET, false);
				p->mute_cnt = 0;
			}
			if (p->fst_frame)
				p->fst_frame = 0;
			return;
		}

		if (p->mute_cnt == 0) {
			if (p->fst_frame == 0) {
				p->mute_cnt++;
				set_video_mute(PATH_SW_MUTE_SET, true);
			}
			if (is_dd_frame) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
				update_dd_mode(DOLBY5_DPSS_MODE);
#endif
			} else {
				set_dpss_mode(1);
			}
			pr_csc(0x400, "sw01: path sw to dpss, video %s: is_dd_frame:%d,\n"
				"frm_src:%s,nfs:%s,pre_pm:%s,pm:%s,ndp:%s,mute_cnt=%d,frm_idx=%d\n"
				"first_frame=%d\n",
				p->fst_frame ? "first frame not mute" : "mute on",
				is_dd_frame, fs_str[p->frm_src],
				fs_str[nfs], pm_str[p->pre_path_mux],
				pm_str[p->path_mux], dh_proc_str[ndp],
				p->mute_cnt, pvf->frame_index, p->fst_frame);
		}

		if (p->mute_cnt)
			pr_csc(0x400, "sw01:delink not rdy, keep video mute on: is_dd_frame:%d,\n"
				"frm_src:%s,nfs:%s,pre_pm:%s,pm:%s,ndp:%s,mute_cnt=%d,frm_idx=%d\n",
				is_dd_frame, fs_str[p->frm_src], fs_str[nfs],
				pm_str[p->pre_path_mux], pm_str[p->path_mux], dh_proc_str[ndp],
				p->mute_cnt, pvf->frame_index);
		//p->mute_cnt++;
//		}
	}

//	update_muxio_mode(pvf, vpp_index);
}

void update_link_state(struct vframe_s *vf,
	struct vframe_s *rpt_vf,
	enum vpp_index_e vpp_index)
{
	enum frm_src_e nfs = NULL_FRM;
	struct hdr_path_mux_sel_s *p = &h_p_s;
	struct vframe_s *pvf = NULL;
	unsigned int is_dd_frame = 0;
	unsigned int delink_rdy = 0;

	pvf  = vf ? vf : (rpt_vf ? rpt_vf : NULL);
	pr_log(0x1000, "%s: vf: %p, rpt_vf: %p\n", __func__, vf, rpt_vf);

	if (!pvf) {
		//p->path_mux = PATH_DELINK;
		p->pre_path_mux = PATH_DELINK;
		p->frm_src = NULL_FRM;
		p->dh_p = NO_PROC;
		p->fst_frame = 0;
		p->pre_frm_type = SRC_NULL;
		p->pre_src = SRC_NO;

		if (p->mute_cnt) {
			set_video_mute(PATH_SW_MUTE_SET, false);
			p->mute_cnt = 0;
		}

		if (muxio_ready_flag)
			p->delink_status = DELINK;
		else
			p->delink_status = LINK_ON;

		pr_log(0x1000, "%s: no frame, clear status : frm_src:%s,\n"
				"pre_path_mux:%s, ndp:%s, delink=%d\n",
				__func__, fs_str[p->frm_src], pm_str[p->pre_path_mux],
				dh_proc_str[p->dh_p], p->delink_status);

		update_muxio_mode(pvf, vpp_index);
		return;
	}

	if (pvf->dpss_flg & DPSS_FLG_OUT_DONE)
		nfs = DPSS_FRM;
	else if (pvf->dpss_flg & DPSS_FLG_OUT_BYPASS)
		nfs = VD1_FRM;

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
	if (is_amdv_enable() && pvf && is_amdv_frame(pvf))
		is_dd_frame = 1;
#endif

	if (pvf->source_type == VFRAME_SOURCE_TYPE_HWC &&
		nfs == VD1_FRM) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		if (is_dd_frame) {
			delink_rdy = get_dd_mode_update_status();
			if (delink_rdy)
				p->delink_status = DELINK;
		} else {
#endif
			delink_rdy = muxio_ready_flag;
			if (delink_rdy)
				p->delink_status = DELINK;
			else
				p->delink_status = LINK_ON;
			update_muxio_mode(pvf, vpp_index);
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		}
#endif
		pr_log(0x400, "%s: hwc mute frame. don't need switch path\n", __func__);
		return;
	}

	if (p->frm_src == VD1_FRM && nfs == VD1_FRM &&
		p->path_mux == PATH_DPSS && p->path_mux != p->pre_path_mux) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
		if (is_dd_frame)
			delink_rdy = get_dd_mode_update_status();
		else
#endif
			delink_rdy = muxio_ready_flag;
		if (delink_rdy) {
			p->delink_status = DELINK;
			//p->mute_cnt++;
			pr_csc(0x400, "sw02: delink rdy, waiting for unmute,\n"
				"delink_rdy=%d, mute_cnt=%d, dd_frm=%d, frame_index=%d\n",
				delink_rdy, p->mute_cnt, is_dd_frame, pvf->frame_index);
		}

		//for repeat frame mute
		if (p->mute_cnt == 0) {
			if (p->fst_frame == 0) {
				p->mute_cnt++;
				set_video_mute(PATH_SW_MUTE_SET, true);
			}
			if (is_dd_frame) {
#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_DOLBYVISION
				update_dd_mode(DOLBY5_DPSS_MODE);
#endif
			} else {
				set_dpss_mode(1);
			}
			pr_csc(0x400, "sw02: path sw to dpss, video %s: is_dd_frame:%d,\n"
				"frm_src:%s,nfs:%s,pre_pm:%s,pm:%s,mute_cnt=%d,frame_index=%d\n"
				"first_frame=%d\n",
				p->fst_frame ? "first frame not mute" : "mute on",
				is_dd_frame, fs_str[p->frm_src],
				fs_str[nfs], pm_str[p->pre_path_mux],
				pm_str[p->path_mux], p->mute_cnt,
				pvf->frame_index, p->fst_frame);
		}

		if (p->mute_cnt)
			p->mute_cnt++;
	}

	update_muxio_mode(pvf, vpp_index);
}

void reset_hdr_path_cfg(void)
{
	struct hdr_path_mux_sel_s *p = &h_p_s;

	p->path_mux = PATH_DELINK,
	p->pre_path_mux = PATH_DELINK,
	p->delink_status = 0,
	p->mute_cnt = 0,
	p->min_mc = 0,

	p->frm_src = NULL_FRM,
	p->dh_p = NO_PROC,
	p->fst_frame = 0,
	p->pre_frm_type = SRC_NULL,

	set_muxio_link_mode(0, NULL, VPP_VCBUS);

	muxio_ready_flag = 1;
	muxio_de_link_mode = 0;
	muxio_de_link_status = 1;
	dpss_mode = 0;
	pre_dpss_mode = 0;
	cur_signal_type_dpss = 0xffffffff;
	cur_ext_signal_type_dpss = 0;
	cur_csc_type_dpss = 0xffff;
}

void set_dct_status_for_dpss(unsigned int val)
{
	dct_status_dpss = val;
}

void set_lc_evc_ctrl_for_dpss(unsigned int enable, unsigned int lc_evc_src)
{
	if (force_source_format == 0xff ||
		(flag_lc_evc == enable && flag_lc_evc_src == lc_evc_src))
		return;

	flag_lc_evc = enable;
	flag_lc_evc_src = lc_evc_src;

	lc_evc_pq_settings(lc_evc_src, VPP_VCBUS);
}

enum src_primary_type_e get_src_primary_type(void)
{
	enum src_primary_type_e ret = SRC_PRIMARY_BT709;
	int hdmi_src = is_hdmi_source(VD1_PATH);
	unsigned int signal_type = 0;
	unsigned int ext_signal_type = 0;
	enum vpp_matrix_ext_csc_e ext_csc_type = VPP_MATRIX_EXT_NULL;
	unsigned int sc = 0;
	unsigned int sc_ext = 0;

	if (!dpss_mode) {
		signal_type = cur_signal_type[VD1_PATH];
		ext_signal_type = cur_ext_signal_type[VD1_PATH];
	} else {
		signal_type = cur_signal_type_dpss;
		ext_signal_type = cur_ext_signal_type_dpss;
	}

//	if (hdmi_src && ext_signal_type) {
	if (ext_signal_type) {
		sc = (ext_signal_type >> 8) & 0xf;
		sc_ext = (ext_signal_type >> 12) & 0xf;

		if (sc > 0 && sc <= 2) {
			if (sc == 1)
				ext_csc_type = VPP_MATRIX_SMPTE_ST_170;
			else
				ext_csc_type = VPP_MATRIX_BT_709;
		} else {
			if (sc_ext == 0)
				ext_csc_type = VPP_MATRIX_XVYCC_601;
			else if (sc_ext == 1)
				ext_csc_type = VPP_MATRIX_XVYCC_709;
			else if (sc_ext == 2)
				ext_csc_type = VPP_MATRIX_SYCC_601;
			else if (sc_ext == 3)
				ext_csc_type = VPP_MATRIX_OPYCC_601;
			else if (sc_ext == 4)
				ext_csc_type  = VPP_MATRIX_OP_RGB;
			else if (sc_ext == 5)
				ext_csc_type = VPP_MATRIX_BT_2020_YCC;
			else if (sc_ext == 6)
				ext_csc_type = VPP_MATRIX_BT_2020_RGBORYCC;
			else if (sc_ext == 10)
				ext_csc_type = VPP_MATRIX_SMPTE_ST_2113_P3D65RGB;
			else if (sc_ext == 11)
				ext_csc_type = VPP_MATRIX_SMPTE_ST_2113_P3DCIRGB;
			else if (sc_ext == 12)
				ext_csc_type = VPP_MATRIX_BT_2100;
		}

		if (ext_csc_type == VPP_MATRIX_BT_2020_YCC ||
			ext_csc_type == VPP_MATRIX_BT_2020_RGBORYCC)
			ret = SRC_PRIMARY_BT2020;
		else if (ext_csc_type == VPP_MATRIX_SMPTE_ST_2113_P3D65RGB ||
			ext_csc_type == VPP_MATRIX_SMPTE_ST_2113_P3DCIRGB)
			ret = SRC_PRIMARY_P3;
		else if (ext_csc_type == VPP_MATRIX_OP_RGB ||
			ext_csc_type == VPP_MATRIX_OPYCC_601)
			ret = SRC_PRIMARY_ADOBE_RGB;
		else
			ret = SRC_PRIMARY_BT709;
	} else {
		sc = (signal_type >> 16) & 0xff;

		if (sc == 9)
			ret = SRC_PRIMARY_BT2020;
		else
			ret = SRC_PRIMARY_BT709;
	}

	pr_csc(64, "[src_pt] hdmi_src %d, signal_type 0x%x, ext_signal_type 0x%x, ret %d\n",
		hdmi_src, signal_type, ext_signal_type, ret);

	return ret;
}

int amvecm_hdr_dbg(u32 sel)
{
	int i, j, k;
	struct vframe_content_light_level_s *content_light_level;

	for (k = 0; k < VD_PATH_MAX; k++) {
		if (!dbg_vf[k]) {
			pr_info("hdr_dbg: NULL dbg_vf, skip unsafe access\n");
			goto hdr_dump;
		}
	}

	/* select debug information */
	if (sel == 1) /* dump reg */
		goto reg_dump;

	for (k = 0; k < VD_PATH_MAX; k++) {
		if (!dbg_vf[k])
			continue;
		pr_info("----HDR VD%d frame info----\n", k + 1);
		pr_info("bitdepth:0x%x, signal_type:0x%x, present_flag:0x%x\n",
			dbg_vf[k]->bitdepth,
			dbg_vf[k]->signal_type,
			dbg_vf[k]->prop.master_display_colour.present_flag);
		pr_info("cur_ext_signal_type:0x%x\n", dbg_vf[k]->ext_signal_type);
		pr_info("cur_vf_source_type:%d\n", dbg_vf[k]->source_type);

		if (((dbg_vf[k]->signal_type >> 16) & 0xff) == 9) {
			pr_info("HDR color primaries:0x%x\n",
				((dbg_vf[k]->signal_type >> 16) & 0xff));
			pr_info("HDR transfer_characteristic:0x%x\n",
				((dbg_vf[k]->signal_type >> 8) & 0xff));
		} else {
			pr_info("SDR color primaries:0x%x\n",
				signal_color_primaries);
		}

		if (dbg_vf[k]->prop.master_display_colour.present_flag == 1) {
			pr_info("----SEI info----\n");
			for (i = 0; i < 3; i++)
				for (j = 0; j < 2; j++)
					pr_info("\tprimaries[%1d][%1d] = %04x\n",
						i, j,
			dbg_vf[k]->prop.master_display_colour.primaries[i][j]);
			pr_info("\twhite_point = (%04x, %04x)\n",
				dbg_vf[k]->prop.master_display_colour.white_point[0],
				dbg_vf[k]->prop.master_display_colour.white_point[1]);
			pr_info("\tmax,min luminance = %08x, %08x\n",
				dbg_vf[k]->prop.master_display_colour.luminance[0],
				dbg_vf[k]->prop.master_display_colour.luminance[1]);
			content_light_level =
			&dbg_vf[k]->prop.master_display_colour.content_light_level;
			pr_info("\tcontent_light_level.present_flag = %08x\n",
				content_light_level->present_flag);
			pr_info("\tmax_content,min max_pic_average = %08x, %08x\n",
				content_light_level->max_content,
				content_light_level->max_pic_average);
		}
	}

hdr_dump:
	for (i = 0; i < VD_PATH_MAX; i++) {
		pr_info("----VD%d : HDR process info----\n", i + 1);
		pr_info("hdr_mode:0x%x, hdr_process_mode:0x%x, cur_hdr_process_mode:0x%x\n",
			hdr_mode, hdr_process_mode[i], cur_hdr_process_mode[i]);
		pr_info("hlg_process_mode: 0x%x\n",
			hlg_process_mode[i]);
		pr_info("sdr_mode:0x%x, sdr_process_mode:0x%x, cur_sdr_process_mode:0x%x\n",
			sdr_mode, sdr_process_mode[i], cur_sdr_process_mode[i]);
		pr_info("cur_signal_type:0x%x, cur_csc_mode:0x%x, cur_csc_type:0x%x, cur_primesl_type:%d\n",
			cur_signal_type[i], cur_csc_mode, cur_csc_type[i], cur_primesl_type[i]);
		pr_info("cur_ext_signal_type:0x%x\n", cur_ext_signal_type[i]);
		pr_info("hdr10_plus_process_mode = 0x%x\n",
			hdr10_plus_process_mode[i]);
		pr_info("cuva_hdr_process_mode = 0x%x, cuva_hlg_process_mode = 0x%x\n",
			cuva_hdr_process_mode[i], cuva_hlg_process_mode[i]);
		pr_info("cur_vf_source_type:%d\n", cur_vf_src_type[i]);
		pr_info("hlg_plus_process_mode = 0x%x\n",
			hlg_plus_process_mode[i]);
	}

	pr_info("----HDR other info----\n");
	pr_info("customer_master_display_en:0x%x\n", customer_master_display_en);
	pr_info("hdr_flag:0x%x, fg_vf_sw_dbg:0x%x\n",
		hdr_flag, fg_vf_sw_dbg);

	pr_info("knee_lut_on:0x%x,knee_interpolation_mode:0x%x,cur_knee_factor:0x%x\n",
		knee_lut_on, knee_interpolation_mode, cur_knee_factor);

	pr_info("tx_hdr10_plus_support[HDMI] = 0x%x\n", tx_hdr10_plus_support[0]);
	pr_info("tx_hdr10_plus_support[DP] = 0x%x\n", tx_hdr10_plus_support[1]);

	//if (signal_transfer_characteristic == 0x30)
	if (cur_csc_type[0] >= VPP_MATRIX_BT2020YUV_BT2020RGB_DYNAMIC)
		hdr10_plus_debug(cur_csc_type[0]);

	pr_info("TV hdr_support HDMI/DP:0x%x/0x%x\n",
		receiver_hdr_info[0].hdr_support,
		receiver_hdr_info[1].hdr_support);

	if ((receiver_hdr_info[1].hdr_support & 0xc)) {
		pr_info("----TV EDID info [DP]----\n");
		pr_info("hdr_support:0x%x, lumi_max:%d, lumi_avg:%d, lumi_min:%d\n",
			receiver_hdr_info[1].hdr_support,
			receiver_hdr_info[1].lumi_max,
			receiver_hdr_info[1].lumi_avg,
			receiver_hdr_info[1].lumi_min);
		tx_pecket_debug();
	}

	if ((receiver_hdr_info[0].hdr_support & 0xc) == 0)
		goto dbg_end;
	pr_info("----TV EDID info [HDMI]----\n");
	pr_info("hdr_support:0x%x, lumi_max:%d, lumi_avg:%d, lumi_min:%d\n",
		receiver_hdr_info[0].hdr_support,
		receiver_hdr_info[0].lumi_max,
		receiver_hdr_info[0].lumi_avg,
		receiver_hdr_info[0].lumi_min);

	pr_info("----Tx HDMI HDR package info----\n");
	pr_info("\tfeatures = 0x%08x\n", dbg_hdr_send.features);
	for (i = 0; i < 3; i++)
		for (j = 0; j < 2; j++)
			pr_info("\tprimaries[%1d][%1d] = %04x\n",
				i, j,
				dbg_hdr_send.primaries[i][j]);
	pr_info("\twhite_point = (%04x, %04x)\n",
		dbg_hdr_send.white_point[0],
		dbg_hdr_send.white_point[1]);
	pr_info("\tmax,min luminance = %08x, %08x\n",
		dbg_hdr_send.luminance[0], dbg_hdr_send.luminance[1]);

	goto dbg_end;

	/************************dump reg start***************************/
reg_dump:

	/* osd matrix, VPP_MATRIX_0 */
	pr_info("----dump regs VPP_MATRIX_OSD----\n");
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_PRE_OFFSET0_1,
		READ_VPP_REG(VIU_OSD1_MATRIX_PRE_OFFSET0_1));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_PRE_OFFSET2,
		READ_VPP_REG(VIU_OSD1_MATRIX_PRE_OFFSET2));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF00_01,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF00_01));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF02_10,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF02_10));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF11_12,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF11_12));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF20_21,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF20_21));

	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF22_30,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF22_30));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF31_32,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF31_32));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF40_41,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF40_41));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COLMOD_COEF42,
		READ_VPP_REG(VIU_OSD1_MATRIX_COLMOD_COEF42));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COEF22_30,
		READ_VPP_REG(VIU_OSD1_MATRIX_COEF22_30));

	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_OFFSET0_1,
		READ_VPP_REG(VIU_OSD1_MATRIX_OFFSET0_1));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_OFFSET2,
		READ_VPP_REG(VIU_OSD1_MATRIX_OFFSET2));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COLMOD_COEF42,
		READ_VPP_REG(VIU_OSD1_MATRIX_COLMOD_COEF42));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_COLMOD_COEF42,
		READ_VPP_REG(VIU_OSD1_MATRIX_COLMOD_COEF42));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_PRE_OFFSET0_1,
		READ_VPP_REG(VIU_OSD1_MATRIX_PRE_OFFSET0_1));
	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_MATRIX_CTRL,
		READ_VPP_REG(VIU_OSD1_MATRIX_CTRL));

	/* osd eotf matrix, VPP_MATRIX_OSD_EOTF */
	pr_info("----dump regs VPP_MATRIX_OSD_EOTF----\n");

	for (i = 0; i < 5; i++)
		pr_info("\taddr = %08x, val = %08x\n",
			(VIU_OSD1_EOTF_CTL + i + 1),
			READ_VPP_REG(VIU_OSD1_EOTF_CTL + i + 1));

	pr_info("\taddr = %08x, val = %08x\n",
		VIU_OSD1_EOTF_CTL,
		READ_VPP_REG(VIU_OSD1_EOTF_CTL));

	{
		unsigned short *r_map;
		unsigned short *g_map;
		unsigned short *b_map;
		unsigned int addr_port;
		unsigned int data_port;
		unsigned int ctrl_port;
		unsigned int data;
		int i;

		r_map = kmalloc(sizeof(unsigned short) *
			VIDEO_OETF_LUT_SIZE * 3, GFP_ATOMIC);
		if (!r_map)
			return 0;
		g_map = &r_map[VIDEO_OETF_LUT_SIZE];
		b_map = &r_map[VIDEO_OETF_LUT_SIZE * 2];

		pr_info("----dump regs VPP_LUT_OSD_OETF----\n");

		addr_port = VIU_OSD1_OETF_LUT_ADDR_PORT;
		data_port = VIU_OSD1_OETF_LUT_DATA_PORT;
		ctrl_port = VIU_OSD1_OETF_CTL;

		pr_info("\taddr = %08x, val = %08x\n",
			ctrl_port, READ_VPP_REG(ctrl_port));

		for (i = 0; i < 20; i++) {
			WRITE_VPP_REG(addr_port, i);
			data = READ_VPP_REG(data_port);
			r_map[i * 2] = data & 0xffff;
			r_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		WRITE_VPP_REG(addr_port, 20);
		data = READ_VPP_REG(data_port);
		r_map[OSD_OETF_LUT_SIZE - 1] = data & 0xffff;
		g_map[0] = (data >> 16) & 0xffff;
		for (i = 0; i < 20; i++) {
			WRITE_VPP_REG(addr_port, 21 + i);
			data = READ_VPP_REG(data_port);
			g_map[i * 2 + 1] = data & 0xffff;
			g_map[i * 2 + 2] = (data >> 16) & 0xffff;
		}
		for (i = 0; i < 20; i++) {
			WRITE_VPP_REG(addr_port, 41 + i);
			data = READ_VPP_REG(data_port);
			b_map[i * 2] = data & 0xffff;
			b_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		WRITE_VPP_REG(addr_port, 61);
		data = READ_VPP_REG(data_port);
		b_map[OSD_OETF_LUT_SIZE - 1] = data & 0xffff;

		for (i = 0; i < OSD_OETF_LUT_SIZE; i++) {
			pr_info("\t[%d] = 0x%04x 0x%04x 0x%04x\n",
				i, r_map[i], g_map[i], b_map[i]);
		}

		addr_port = VIU_OSD1_EOTF_LUT_ADDR_PORT;
		data_port = VIU_OSD1_EOTF_LUT_DATA_PORT;
		ctrl_port = VIU_OSD1_EOTF_CTL;
		pr_info("\taddr = %08x, val = %08x\n",
			ctrl_port, READ_VPP_REG(ctrl_port));
		pr_info("----dump regs VPP_LUT_OSD_EOTF----\n");
		WRITE_VPP_REG(addr_port, 0);
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			r_map[i * 2] = data & 0xffff;
			r_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		data = READ_VPP_REG(data_port);
		r_map[EOTF_LUT_SIZE - 1] = data & 0xffff;
		g_map[0] = (data >> 16) & 0xffff;
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			g_map[i * 2 + 1] = data & 0xffff;
			g_map[i * 2 + 2] = (data >> 16) & 0xffff;
		}
		for (i = 0; i < 16; i++) {
			data = READ_VPP_REG(data_port);
			b_map[i * 2] = data & 0xffff;
			b_map[i * 2 + 1] = (data >> 16) & 0xffff;
		}
		data = READ_VPP_REG(data_port);
		b_map[EOTF_LUT_SIZE - 1] = data & 0xffff;

		for (i = 0; i < EOTF_LUT_SIZE; i++) {
			pr_info("\t[%d] = 0x%04x 0x%04x 0x%04x\n",
				i, r_map[i], g_map[i], b_map[i]);
		}

		pr_info("----dump hdr_osd_reg structure ----\n");

		pr_info("\tviu_osd1_matrix_ctrl = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_ctrl);
		pr_info("\tviu_osd1_matrix_coef00_01 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef00_01);
		pr_info("\tviu_osd1_matrix_coef02_10 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef02_10);
		pr_info("\tviu_osd1_matrix_coef11_12 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef11_12);
		pr_info("\tviu_osd1_matrix_coef20_21 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef20_21);
		pr_info("\tviu_osd1_matrix_colmod_coef42 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_colmod_coef42);
		pr_info("\tviu_osd1_matrix_offset0_1 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_offset0_1);
		pr_info("\tviu_osd1_matrix_offset2 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_offset2);
		pr_info("\tviu_osd1_matrix_pre_offset0_1 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_pre_offset0_1);
		pr_info("\tviu_osd1_matrix_pre_offset2 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_pre_offset2);
		pr_info("\tviu_osd1_matrix_coef22_30 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef22_30);
		pr_info("\tviu_osd1_matrix_coef31_32 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef31_32);
		pr_info("\tviu_osd1_matrix_coef40_41 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_matrix_coef40_41);
		pr_info("\tviu_osd1_eotf_ctl = 0x%04x\n",
			hdr_osd_reg.viu_osd1_eotf_ctl);
		pr_info("\tviu_osd1_eotf_coef00_01 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_eotf_coef00_01);
		pr_info("\tviu_osd1_eotf_coef02_10 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_eotf_coef02_10);
		pr_info("\tviu_osd1_eotf_coef11_12 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_eotf_coef11_12);
		pr_info("\tviu_osd1_eotf_coef20_21 = 0x%04x\n",
			hdr_osd_reg.viu_osd1_eotf_coef20_21);
		pr_info("\tviu_osd1_eotf_coef22_rs = 0x%04x\n",
			hdr_osd_reg.viu_osd1_eotf_coef22_rs);
		pr_info("\tviu_osd1_oetf_ctl = 0x%04x\n",
			hdr_osd_reg.viu_osd1_oetf_ctl);

		for (i = 0; i < EOTF_LUT_SIZE; i++) {
			pr_info("\t[%d] = 0x%04x 0x%04x 0x%04x\n",
				i,
				hdr_osd_reg.lut_val.r_map[i],
				hdr_osd_reg.lut_val.g_map[i],
				hdr_osd_reg.lut_val.b_map[i]);
		}
		for (i = 0; i < OSD_OETF_LUT_SIZE; i++) {
			pr_info("\t[%d] = 0x%04x 0x%04x 0x%04x\n",
				i,
				hdr_osd_reg.lut_val.or_map[i],
				hdr_osd_reg.lut_val.og_map[i],
				hdr_osd_reg.lut_val.ob_map[i]);
		}
		pr_info("\n");
		kfree(r_map);
	}
	pr_info("----dump regs VPP_LUT_EOTF----\n");
	print_vpp_lut(VPP_LUT_EOTF, READ_VPP_REG(VIU_EOTF_CTL) & (7 << 27));
	pr_info("----dump regs VPP_LUT_OETF----\n");
	print_vpp_lut(VPP_LUT_OETF, READ_VPP_REG(XVYCC_LUT_CTL) & 0x70);
	/*********************dump reg end*********************/

dbg_end:
	pr_info(HDR_VERSION);
	pr_info("flag_lc_evc/flag_lc_evc_src: %d/%d\n",
		flag_lc_evc, flag_lc_evc_src);

	if (chip_type_id == chip_t6w || chip_type_id == chip_t6x) {
		pr_info("----hdr with dpss info----\n");
		pr_info("dpss_mode/pre_: %d/%d\n",
			dpss_mode, pre_dpss_mode);
		pr_info("dct_status_dpss: %d\n",
			dct_status_dpss);
		pr_info("force_source_format: %d\n",
			force_source_format);
		pr_info("cur_signal_type_dpss: 0x%x\n",
			cur_signal_type_dpss);
		pr_info("cur_ext_signal_type_dpss: 0x%x\n",
			cur_ext_signal_type_dpss);
		pr_info("cur_vf_src_type_dpss: 0x%x\n",
			cur_vf_src_type_dpss);
		pr_info("cur_dpss_src_format: 0x%x\n",
			cur_dpss_src_format);
		pr_info("cur_csc_type_dpss: 0x%x\n",
			cur_csc_type_dpss);
		pr_info("sdr_ext_mode_dpss: %d\n",
			sdr_ext_mode_dpss);
		pr_info("sdr_process_mode_dpss: 0x%x\n",
			sdr_process_mode_dpss);
		pr_info("hdr_process_mode_dpss: 0x%x\n",
			hdr_process_mode_dpss);
		pr_info("hdr10_plus_process_mode_dpss: 0x%x\n",
			hdr10_plus_process_mode_dpss);
		pr_info("hlg_process_mode_dpss: 0x%x\n",
			hlg_process_mode_dpss);
		pr_info("cuva_hdr_process_mode_dpss: 0x%x\n",
			cuva_hdr_process_mode_dpss);
		pr_info("cuva_hlg_process_mode_dpss: 0x%x\n",
			cuva_hlg_process_mode_dpss);

		//path switch parameters print
		pr_info("------hdr switch info-------");
		pr_info("path_mux:%s, pre_path_mux:%s\n",
			pm_str[h_p_s.path_mux], pm_str[h_p_s.pre_path_mux]);
		pr_info("delink_status:%d, mute_cnt:%d\n",
			h_p_s.delink_status, h_p_s.mute_cnt);
		pr_info("frm_src:%s, dh_p:%s\n",
			fs_str[h_p_s.frm_src], dh_proc_str[h_p_s.dh_p]);
		pr_info("fist_frame:%d\n", h_p_s.fst_frame);
	}

	return 0;
}

void tx_pecket_debug(void)
{
	enum tx_packet_type pkt_type;
	struct master_display_info_s *drm;
	struct hdr10plus_para *hdr10_vsif;
	int i, j;

	pkt_type = dbg_pkt_data.any.type;
	pr_info("----Tx HDR package info----(DP)\n");
	pr_info(" package type: %d\n", pkt_type);

	switch (pkt_type) {
	case HDR10:
		/* drm */
		drm = &dbg_pkt_data.hdr.drm;
		pr_info("\ntx HDR packet data print begin\n");
		pr_info("\tfeatures = 0x%08x\n", drm->features);
		for (i = 0; i < 3; i++)
			for (j = 0; j < 2; j++)
				pr_info("\tprimaries[%d][%d] = %04x\n",
					i, j,
					drm->primaries[i][j]);
		pr_info("\twhite_point = (%04x, %04x)\n",
			drm->white_point[0], drm->white_point[1]);
		pr_info("\tmax,min luminance = %08x, %08x\n",
			drm->luminance[0], drm->luminance[1]);
		pr_info("\ntx HDR packet data print end\n");
		break;
	case HDR10_PLUS:
		/* hdr10+ */
		drm = &dbg_pkt_data.hdr10plus.drm;
		pr_info("\ntx hdr10+ packet data print begin\n");
		pr_info(" drm packet\n");
		pr_info("\tfeatures = 0x%08x\n", drm->features);
		for (i = 0; i < 3; i++)
			for (j = 0; j < 2; j++)
				pr_info("\tprimaries[%d][%d] = %04x\n",
					i, j,
					drm->primaries[i][j]);
		pr_info("\twhite_point = (%04x, %04x)\n",
			drm->white_point[0], drm->white_point[1]);
		pr_info("\tmax,min luminance = %08x, %08x\n",
			drm->luminance[0], drm->luminance[1]);

		hdr10_vsif = &dbg_pkt_data.hdr10plus.vsif;
		pr_info(" vsif packet\n");
		pr_info("application_version = 0x%x\n",
			hdr10_vsif->application_version);
		pr_info("targeted_max_lum = 0x%x\n",
			hdr10_vsif->targeted_max_lum);
		pr_info("average_maxrgb = 0x%x\n",
			hdr10_vsif->average_maxrgb);
		for (i = 0; i < 9; i++)
			pr_info("distribution_values[%d] = 0x%x\n",
			i, hdr10_vsif->distribution_values[i]);
		pr_info("num_bezier_curve_anchors = 0x%x\n",
			hdr10_vsif->num_bezier_curve_anchors);
		pr_info("knee_point_x = 0x%x\n",
			hdr10_vsif->knee_point_x);
		pr_info("knee_point_y = 0x%x\n",
			hdr10_vsif->knee_point_y);
		for (i = 0; i < 9; i++)
			pr_info("bezier_curve_anchors[%d] = 0x%x\n",
			i, hdr10_vsif->bezier_curve_anchors[i]);
		pr_info("graphics_overlay_flag = 0x%x\n",
			hdr10_vsif->graphics_overlay_flag);
		pr_info("no_delay_flag = 0x%x\n",
			hdr10_vsif->no_delay_flag);
		pr_info("\ntx hdr10+ packet data print end\n");
		break;
	case CUVA_VSIF:
		//memcpy(&pkt_data, hdmitx_vsif_param, sizeof(struct cuva_hdr_vsif_para));
		//if (get_cuva_pkt_delay())
		//	delay_flag = 1;
		//break;
	case CUVA_EMP:
		///memcpy(&pkt_data, hdmitx_edms_param, sizeof(struct cuva_hdr_vs_emds_para));
		// hdmitx_edms_param is NULL ?
		//if (get_cuva_pkt_delay())
		//	delay_flag = 1;
		//break;
	case SBTM:
		/* move sbtm send pkt code here*/
		//break;
	case DISPLAY_HDR:
	default:
		/* drm */
		drm = &dbg_pkt_data.hdr.drm;
		pr_info("\ntx Display HDR packet data print begin\n");
		pr_info("\tfeatures = 0x%08x\n", drm->features);
		for (i = 0; i < 3; i++)
			for (j = 0; j < 2; j++)
				pr_info("\tprimaries[%d][%d] = %04x\n",
					i, j,
					drm->primaries[i][j]);
		pr_info("\twhite_point = (%04x, %04x)\n",
			drm->white_point[0], drm->white_point[1]);
		pr_info("\tmax,min luminance = %08x, %08x\n",
			drm->luminance[0], drm->luminance[1]);
		pr_info("\ntx Display HDR packet data print end\n");
		break;
	}
}

int gamut0_eotf_143[143] = {
	0, 14, 28, 42, 56, 71, 85, 99, 113, 128, 142, 156, 170, 184, 199, 213, 227,
	341, 455, 568, 682, 796, 910, 1024, 1137, 1248, 1369, 1495, 1628, 1766, 1911,
	2063, 2221, 2385, 2555, 2732, 2916, 3106, 3303, 3507, 3717, 3934, 4158, 4388,
	4626, 4870, 5121, 5380, 5645, 5917, 6197, 6483, 6777, 7078, 7386, 7701, 8023,
	8353, 8690, 9035, 9387, 9746, 10113, 10487, 10868, 11257, 11654, 12058, 12470,
	12890, 13317, 13752, 14194, 14644, 15102, 15568, 16041, 16523, 17012, 17509,
	18014, 18527, 19047, 19576, 20113, 20657, 21210, 21771, 22339, 22916, 23501,
	24094, 24695, 25305, 25922, 26548, 27182, 27824, 28475, 29133, 29800, 30476,
	31159, 31851, 32552, 33260, 33977, 34703, 35437, 36180, 36930, 37690, 38458,
	39234, 40019, 40813, 41615, 42426, 43245, 44073, 44910, 45755, 46609, 47472,
	48343, 49224, 50112, 51010, 51916, 52832, 53756, 54688, 55630, 56580, 57540,
	58508, 59485, 60471, 61466, 62470, 63483, 64505, 65535}; //u13

int gamut0_oetf_144[144] = {
	0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 5, 6, 6, 6, 7, 8,
	9, 9, 10, 12, 12, 13, 15, 16, 18, 19, 21, 24, 25, 27,  29, 30, 32, 33, 35, 36,
	37, 39, 41, 43, 45, 48, 49, 51, 53, 55, 58, 61, 64, 67, 70, 73, 75, 78, 83, 87,
	91, 96, 99, 103, 107, 110, 117, 123, 129, 135, 141, 146, 151, 156, 166, 175,
	183, 192, 199, 207, 214, 221, 235, 247, 259, 271, 282, 293, 303, 313, 332,
	350, 367, 384, 399, 414, 429, 443, 470, 495, 519, 541, 560, 578, 594, 609,
	635, 658, 678, 697, 713, 729, 743, 756, 779, 800, 819, 836, 852, 866, 880,
	892, 904, 915, 925, 935, 944, 953, 961, 969, 977, 984, 992, 998, 1005, 1011,
	1018, 1023};//u10

int gamut0_ootf_144[144] = {
	65535, 58385, 52015, 46340, 44649, 43312, 42214, 41285, 39777, 38587, 37608,
	36780, 35438, 34377, 33505, 32767, 31571, 30626, 29849, 29192, 28127, 27285,
	26593, 26007, 25058, 24308, 23691, 23170, 22324, 21656, 21107, 20642, 19888,
	19293, 18804, 18390, 17719, 17188, 16752, 16383, 16065, 15785, 15537, 15313,
	15110, 14924, 14754, 14596, 14312, 14063, 13841, 13642, 13461, 13296, 13144,
	13003, 12751, 12529, 12331, 12154, 11993, 11845, 11710, 11585, 11360, 11162,
	10986, 10828, 10684, 10553, 10432, 10321, 10120, 9944, 9787, 9646, 9518, 9402,
	9294, 9195, 9016, 8859, 8719, 8594, 8480, 8376, 8280, 8191, 8032, 7892, 7768,
	7656, 7555, 7462, 7377, 7298, 7156, 7031, 6920, 6821, 6730, 6648, 6572, 6501,
	6375, 6264, 6165, 6077, 5996, 5922, 5855, 5792, 5680, 5581, 5493, 5414, 5342,
	5276, 5216, 5160, 5060, 4972, 4893, 4823, 4759, 4701, 4647, 4597, 4551, 4508,
	4467, 4429, 4393, 4359, 4327, 4297, 4268, 4240, 4213, 4188, 4163, 4140, 4117,
	4096
};

int gamut1_eotf_143[143] = {
	0, 14, 28, 42, 56, 71, 85, 99, 113, 128, 142, 156, 170, 184, 199, 213, 227,
	341, 455, 568, 682, 796, 910, 1024, 1137, 1248, 1369, 1495, 1628, 1766, 1911,
	2063, 2221, 2385, 2555, 2732, 2916, 3106, 3303, 3507, 3717, 3934, 4158, 4388,
	4626, 4870, 5121, 5380, 5645, 5917, 6197, 6483, 6777, 7078, 7386, 7701, 8023,
	8353, 8690, 9035, 9387, 9746, 10113, 10487, 10868, 11257, 11654, 12058, 12470,
	12890, 13317, 13752, 14194, 14644, 15102, 15568, 16041, 16523, 17012, 17509,
	18014, 18527, 19047, 19576, 20113, 20657, 21210, 21771, 22339, 22916, 23501,
	24094, 24695, 25305, 25922, 26548, 27182, 27824, 28475, 29133, 29800, 30476,
	31159, 31851, 32552, 33260, 33977, 34703, 35437, 36180, 36930, 37690, 38458,
	39234, 40019, 40813, 41615, 42426, 43245, 44073, 44910, 45755, 46609, 47472,
	48343, 49224, 50112, 51010, 51916, 52832, 53756, 54688, 55630, 56580, 57540,
	58508, 59485, 60471, 61466, 62470, 63483, 64505, 65535}; //u16

int gamut1_oetf_144[144] = {
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3,
	3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18, 20, 22,
	24, 27, 29, 31, 33, 36, 40, 45, 49, 54, 58, 63, 67, 72, 81, 90, 98, 106, 114,
	121, 128, 135, 148, 160, 171, 182, 192, 202, 212, 221, 239, 255, 271, 286, 300,
	314, 327, 340, 364, 386, 408, 428, 447, 466, 484, 501, 534, 565, 594, 622, 648,
	674, 698, 722, 745, 767, 788, 809, 829, 849, 868, 887, 905, 923, 941, 958, 975,
	991, 1008, 1023};//u10

int eotf_sdr[143] = {
	0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 3, 4, 4, 5, 6, 7, 17, 32, 52,
	78, 110, 147, 191, 240, 296, 359, 428, 504, 586, 676, 772, 875,
	986, 1104, 1229, 1361, 1501, 1648, 1803, 1966, 2136, 2314, 2500,
	2693, 2895, 3104, 3322, 3547, 3781, 4022, 4272, 4530, 4797, 5072,
	5355, 5646, 5946, 6255, 6572, 6897, 7231, 7574, 7926, 8286, 8655,
	9033, 9419, 9815, 10219, 10632, 11054, 11486, 11926, 12375, 12833,
	13301, 13777, 14263, 14758, 15262, 15775, 16298, 16830, 17371, 17922,
	18482, 19051, 19630, 20218, 20816, 21424, 22040, 22667, 23303, 23949,
	24604, 25269, 25943, 26628, 27322, 28026, 28739, 29462, 30196, 30939,
	31692, 32454, 33227, 34010, 34802, 35605, 36417, 37240, 38072, 38915,
	39768, 40631, 41503, 42387, 43280, 44183, 45097, 46020, 46954, 47899,
	48853, 49818, 50793, 51778, 52774, 53780, 54796, 55823, 56860, 57908,
	58966, 60035, 61114, 62203, 63303, 64414, 65535};

int oetf_sdr[144] = {
	0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3, 3, 3, 3,
	4, 4, 4, 5, 5, 6, 6, 7, 7, 8, 9, 10, 10, 11, 12, 13,
	14, 16, 17, 18, 20, 21, 23, 24, 25, 26, 28, 29, 30,
	31, 32, 33, 35, 36, 38, 39, 41, 42, 43, 46, 48, 50,
	52, 54, 56, 58, 60, 63, 66, 69, 72, 74, 77, 79, 82,
	86, 91, 95, 99, 102, 106, 109, 112, 119, 124, 130,
	135, 140, 145, 150, 154, 163, 171, 178, 185, 192,
	199, 205, 211, 223, 234, 244, 254, 264, 273, 281,
	290, 306, 321, 335, 349, 362, 374, 386, 397, 419,
	440, 459, 478, 496, 513, 529, 545, 575, 603, 630,
	655, 679, 703, 725, 747, 768, 788, 807, 827, 845,
	863, 881, 898, 915, 931, 947, 963, 979, 994, 1009, 1023};

struct gamut_mapping_s gamut_mapping0_param;
struct gamut_mapping_s gamut_mapping1_param;

int support_gmt_wrapper;

void gamut_mapping_wrapper_init(void)
{
	int i = 0;

	if (chip_type_id != chip_t6x)
		return;

	support_gmt_wrapper = 1;
	memset(&gamut_mapping0_param, 0, sizeof(gamut_mapping0_param));
	memset(&gamut_mapping1_param, 0, sizeof(gamut_mapping1_param));

	for (i = 0; i < 144; i++) {
		if (i < 143) {
			gamut_mapping0_param.eotf_lut[i] = eotf_sdr[i];
			gamut_mapping1_param.eotf_lut[i] = eotf_sdr[i];
		}
		gamut_mapping0_param.oetf_lut[i] = oetf_sdr[i];
		gamut_mapping0_param.ootf_lut[i] = gamut0_ootf_144[i];
		gamut_mapping1_param.oetf_lut[i] = oetf_sdr[i];
	}

	if (gamut_mapping0_en) {
		gamut_mapping0_param.eotf_en = 1;
		gamut_mapping0_param.oetf_en = 1;
		gamut_mapping0_param.mtx_en = 1;
		gamut_mapping0_param.mtx[0][0] = 0x100;//bypass
		gamut_mapping0_param.mtx[1][1] = 0x100;
		gamut_mapping0_param.mtx[2][2] = 0x100;
		gamut_mapping0_param.flag_update_mtx = 1;
	}

	if (gamut_mapping1_en) {
		gamut_mapping1_param.eotf_en = 1;
		gamut_mapping1_param.oetf_en = 1;
		gamut_mapping1_param.mtx_en = 1;
		gamut_mapping1_param.mtx[0][0] = 0x100;
		gamut_mapping1_param.mtx[1][1] = 0x100;
		gamut_mapping1_param.mtx[2][2] = 0x100;
		gamut_mapping1_param.flag_update_mtx = 1;
	}

	gamut_mapping0_param.flag_update_lut = 1;
	vecm_latch_flag2 |= FLAG_GAMUT_MAPPING0_UPDATE;

	gamut_mapping1_param.flag_update_lut = 1;
	vecm_latch_flag2 |= FLAG_GAMUT_MAPPING1_UPDATE;
}

void set_gamut_mapping_wrapper(int module, int vpp_index)
{
	int i = 0;
	unsigned int eotf_addr;
	unsigned int eotf_data;
	unsigned int ootf_addr;
	unsigned int ootf_data;
	unsigned int oetf_addr;
	unsigned int oetf_data;
	unsigned int rp_ctr;
	unsigned int mtx_coef0;
	unsigned int mtx_coef1;
	unsigned int mtx_coef2;
	unsigned int mtx_coef3;
	unsigned int mtx_coef4;
	unsigned int mtx_ofst1;
	unsigned int mtx_ofst2;
	unsigned int mtx_ofst3;

	if (chip_type_id != chip_t6x)
		return;

	if (module == 0) {
		eotf_addr = GAMUT_EOTF_LUT_ADDR_PORT;
		eotf_data = GAMUT_EOTF_LUT_DATA_PORT;
		oetf_addr = GAMUT_OETF_LUT_ADDR_PORT;
		oetf_data = GAMUT_OETF_LUT_DATA_PORT;
		ootf_addr = GAMUT_OOTF_LUT_ADDR_PORT;
		ootf_data = GAMUT_OOTF_LUT_DATA_PORT;
		rp_ctr = GAMUT_MAP0_RP_CTRL;
		mtx_coef0 = GAMUT_MAP0_MATRIX_COEF0;
		mtx_coef1 = GAMUT_MAP0_MATRIX_COEF1;
		mtx_coef2 = GAMUT_MAP0_MATRIX_COEF2;
		mtx_coef3 = GAMUT_MAP0_MATRIX_COEF3;
		mtx_coef4 = GAMUT_MAP0_MATRIX_COEF4;
		mtx_ofst1 = GAMUT_MAP0_MATRIX_OFST_0;
		mtx_ofst2 = GAMUT_MAP0_MATRIX_OFST_1;
		mtx_ofst3 = GAMUT_MAP0_MATRIX_OFST_2;
	} else if (module == 1) {
		eotf_addr = MAP1_GAMUT_EOTF_LUT_ADDR_PORT;
		eotf_data = MAP1_GAMUT_EOTF_LUT_DATA_PORT;
		oetf_addr = MAP1_GAMUT_OETF_LUT_ADDR_PORT;
		oetf_data = MAP1_GAMUT_OETF_LUT_DATA_PORT;
		rp_ctr = GAMUT_MAP1_RP_CTRL;
		mtx_coef0 = GAMUT_MAP1_MATRIX_COEF0;
		mtx_coef1 = GAMUT_MAP1_MATRIX_COEF1;
		mtx_coef2 = GAMUT_MAP1_MATRIX_COEF2;
		mtx_coef3 = GAMUT_MAP1_MATRIX_COEF3;
		mtx_coef4 = GAMUT_MAP1_MATRIX_COEF4;
		mtx_ofst1 = GAMUT_MAP1_MATRIX_OFST_0;
		mtx_ofst2 = GAMUT_MAP1_MATRIX_OFST_1;
		mtx_ofst3 = GAMUT_MAP1_MATRIX_OFST_2;
	} else {
		return;
	}

	if (module == 0 && !drv_gamut0_en) {
		VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(rp_ctr, 0x0, 0, 4, vpp_index);
		return;
	}

	if (module == 1 && !drv_gamut1_en) {
		VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(rp_ctr, 0x0, 1, 3, vpp_index);
		return;
	}

	/* gamut mapping top ctrl*/
	if (module == 0) {
		if (gamut_mapping0_en == 1) {
			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(rp_ctr,
				gamut_mapping0_param.mtx_en << 3 |
				gamut_mapping0_param.eotf_en << 2 |
				gamut_mapping0_param.oetf_en << 1 |
				gamut_mapping0_param.ootf_en, 0, 4, vpp_index);

			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_MISC2,
				gamut_mapping0_param.gmt0_position ? 0 : 3,
				29, 2, vpp_index);
		} else {
			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(rp_ctr, 0x0, 0, 4, vpp_index);
		}
		/*set lut and mtx */
		if (gamut_mapping0_param.flag_update_mtx) {
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef0,
				(gamut_mapping0_param.mtx[0][0] << 16) |
				(gamut_mapping0_param.mtx[0][1] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef1,
				(gamut_mapping0_param.mtx[0][2] << 16) |
				(gamut_mapping0_param.mtx[1][0] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef2,
				(gamut_mapping0_param.mtx[1][1] << 16) |
				(gamut_mapping0_param.mtx[1][2] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef3,
				(gamut_mapping0_param.mtx[2][0] << 16) |
				(gamut_mapping0_param.mtx[2][1] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef4,
				(gamut_mapping0_param.mtx_rs << 16) |
				(gamut_mapping0_param.mtx[2][2] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_ofst1,
				(gamut_mapping0_param.mtx_pos_offset[0] << 16) |
				(gamut_mapping0_param.mtx_pre_offset[0] & 0xffff),
				vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_ofst2,
				(gamut_mapping0_param.mtx_pos_offset[1] << 16) |
				(gamut_mapping0_param.mtx_pre_offset[1] & 0xffff),
				vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_ofst3,
				(gamut_mapping0_param.mtx_pos_offset[2] << 16) |
				(gamut_mapping0_param.mtx_pre_offset[2] & 0xffff),
				vpp_index);
			gamut_mapping0_param.flag_update_mtx = 0;
		}

		if (gamut_mapping0_param.flag_update_lut) {
			gamut_mapping0_param.flag_update_lut = 0;
			if (gamut_dma_case) {
				VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_MISC2, 1, 0, 1,
					vpp_index);
				am_dma_set_mif_data_gamut0(gamut_mapping0_param.eotf_lut,
				gamut_mapping0_param.oetf_lut,
				gamut_mapping0_param.ootf_lut);
				return;
			}

			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_MISC2, 0, 0, 1, vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(eotf_addr, 0x0, vpp_index);
			for (i = 0; i < 143 / 2; i++)
				VSYNC_WRITE_VPP_REG_VPP_SEL(eotf_data,
				(gamut_mapping0_param.eotf_lut[i * 2 + 1] << 16) |
				gamut_mapping0_param.eotf_lut[i * 2], vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(eotf_data,
				gamut_mapping0_param.eotf_lut[142], vpp_index);

			VSYNC_WRITE_VPP_REG_VPP_SEL(oetf_addr, 0x0, vpp_index);
			for (i = 0; i < 144 / 2; i++)
				VSYNC_WRITE_VPP_REG_VPP_SEL(oetf_data,
				(gamut_mapping0_param.oetf_lut[i * 2 + 1] << 16) |
				gamut_mapping0_param.oetf_lut[i * 2], vpp_index);

			VSYNC_WRITE_VPP_REG_VPP_SEL(ootf_addr, 0x0, vpp_index);
			for (i = 0; i < 144 / 2 ; i++)
				VSYNC_WRITE_VPP_REG_VPP_SEL(ootf_data,
				(gamut_mapping0_param.ootf_lut[i * 2 + 1] << 16) |
				gamut_mapping0_param.ootf_lut[i * 2], vpp_index);
		}
	} else {
		if (gamut_mapping1_en == 1) {
			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(rp_ctr,
				gamut_mapping1_param.mtx_en << 3 |
				gamut_mapping1_param.eotf_en << 2 |
				gamut_mapping1_param.oetf_en << 1,
				0, 4, vpp_index);
				VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_MISC2,
					gamut_mapping1_param.gmt1_3dlut_inside ? 0 : 1,
					31, 1, vpp_index);
		} else {
			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(rp_ctr, 0x0, 1, 3, vpp_index);
		}
		/*set lut and mtx */
		if (gamut_mapping1_param.flag_update_mtx) {
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef0,
				(gamut_mapping1_param.mtx[0][0] << 16) |
				(gamut_mapping1_param.mtx[0][1] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef1,
				(gamut_mapping1_param.mtx[0][2] << 16) |
				(gamut_mapping1_param.mtx[1][0] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef2,
				(gamut_mapping1_param.mtx[1][1] << 16) |
				(gamut_mapping1_param.mtx[1][2] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef3,
				(gamut_mapping1_param.mtx[2][0] << 16) |
				(gamut_mapping1_param.mtx[2][1] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_coef4,
				(gamut_mapping1_param.mtx_rs << 16) |
				(gamut_mapping1_param.mtx[2][2] & 0x1FFF), vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_ofst1,
				(gamut_mapping1_param.mtx_pos_offset[0] << 16) |
				(gamut_mapping1_param.mtx_pre_offset[0] & 0xffff),
				vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_ofst2,
				(gamut_mapping1_param.mtx_pos_offset[1] << 16) |
				(gamut_mapping1_param.mtx_pre_offset[1] & 0xffff),
				vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(mtx_ofst3,
				(gamut_mapping1_param.mtx_pos_offset[2] << 16) |
				(gamut_mapping1_param.mtx_pre_offset[2] & 0xffff),
				vpp_index);
			gamut_mapping1_param.flag_update_mtx = 0;
		}

		if (gamut_mapping1_param.flag_update_lut) {
			gamut_mapping1_param.flag_update_lut = 0;
			if (gamut_dma_case) {
				VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_MISC2, 1, 0, 1,
					vpp_index);
				am_dma_set_mif_data_gamut1(gamut_mapping1_param.eotf_lut,
					gamut_mapping1_param.oetf_lut);
				return;
			}

			VSYNC_WRITE_VPP_REG_BITS_VPP_SEL(VPP_MISC2, 0, 0, 1, vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(eotf_addr, 0x0, vpp_index);
			for (i = 0; i < 143 / 2; i++)
				VSYNC_WRITE_VPP_REG_VPP_SEL(eotf_data,
				(gamut_mapping1_param.eotf_lut[i * 2 + 1] << 16) +
				gamut_mapping1_param.eotf_lut[i * 2], vpp_index);
			VSYNC_WRITE_VPP_REG_VPP_SEL(eotf_data,
				gamut_mapping1_param.eotf_lut[142], vpp_index);

			VSYNC_WRITE_VPP_REG_VPP_SEL(oetf_addr, 0x0, vpp_index);
			for (i = 0; i < 144 / 2; i++)
				VSYNC_WRITE_VPP_REG_VPP_SEL(oetf_data,
				(gamut_mapping1_param.oetf_lut[i * 2 + 1] << 16) +
				gamut_mapping1_param.oetf_lut[i * 2], vpp_index);
		}
	}
}

void get_gamut_mapping_wrapper(void)
{
	int i = 0;
	int reg;
	int val;
	unsigned int eotf_addr;
	unsigned int eotf_data;
	unsigned int ootf_addr;
	unsigned int ootf_data;
	unsigned int oetf_addr;
	unsigned int oetf_data;
	unsigned int rp_ctr;

	if (chip_type_id != chip_t6x)
		return;

	eotf_addr = GAMUT_EOTF_LUT_ADDR_PORT;
	eotf_data = GAMUT_EOTF_LUT_DATA_PORT;
	oetf_addr = GAMUT_OETF_LUT_ADDR_PORT;
	oetf_data = GAMUT_OETF_LUT_DATA_PORT;
	ootf_addr = GAMUT_OOTF_LUT_ADDR_PORT;
	ootf_data = GAMUT_OOTF_LUT_DATA_PORT;
	rp_ctr	  = GAMUT_MAP0_RP_CTRL;
	pr_info("gamut_mapping_en=(%d,%d), gamut_mode = %d, vpp_color_pri_sel = %d, gamut0_position = %d, vd1_mtx = %d\n",
		gamut_mapping0_en, gamut_mapping1_en, gamut_mode,
		vpp_color_pri_sel, gamut_mapping0_param.gmt0_position,
		gamut_mapping0_param.vd1_mtx_csc_type);
	pr_info("VPP_MISC2[0x%4x] = 0x%08x\n", VPP_MISC2, READ_VPP_REG(VPP_MISC2));
	pr_info("------gamut mapping0 start------\n");
	for (i = 0; i <= 0x13; i++) {
		reg = rp_ctr + i;
		val = READ_VPP_REG(reg);
		pr_info("[0x%4x] = 0x%08x\n", reg, val);
	}
	pr_info("------eotf reg = %04x------\n", eotf_addr);
	for (i = 0; i <= 143 / 2; i++) {
		WRITE_VPP_REG(eotf_addr, i);
		val = READ_VPP_REG(eotf_data);
		pr_info("eotf [%04d] = 0x%08x\n", i, val);
	}

	pr_info("------ oetf reg = %04x------\n", oetf_addr);
	for (i = 0; i < 144 / 2; i++) {
		WRITE_VPP_REG(oetf_addr, i);
		val = READ_VPP_REG(oetf_data);
		pr_info("oetf [%04d] = 0x%08x\n", i, val);
	}

	pr_info("-------ootf reg = %04x------\n", ootf_addr);
	for (i = 0; i < 144 / 2; i++) {
		WRITE_VPP_REG(ootf_addr, i);
		val = READ_VPP_REG(ootf_data);
		pr_info("ootf[%04d] = 0x%08x\n", i, val);
	}
	pr_info("------gamut mapping0 end------\n");

	pr_info("\n ------gamut mapping1 start------\n");
	eotf_addr = MAP1_GAMUT_EOTF_LUT_ADDR_PORT;
	eotf_data = MAP1_GAMUT_EOTF_LUT_DATA_PORT;
	oetf_addr = MAP1_GAMUT_OETF_LUT_ADDR_PORT;
	oetf_data = MAP1_GAMUT_OETF_LUT_DATA_PORT;
	rp_ctr = GAMUT_MAP1_RP_CTRL;
	for (i = 0; i <= 0xc; i++) {
		reg = rp_ctr + i;
		val = READ_VPP_REG(reg);
		pr_info("[0x%4x] = 0x%08x\n", reg, val);
	}
	pr_info("-------gammut mapping eotf reg = %04x------\n", eotf_addr);
	for (i = 0; i <= 143 / 2; i++) {
		WRITE_VPP_REG(eotf_addr, i);
		val = READ_VPP_REG(eotf_data);
		pr_info("eotf [%04d] = 0x%08x\n", i, val);
	}

	pr_info("-------gammut mapping oetf reg = %04x------\n", oetf_addr);
	for (i = 0; i < 144 / 2; i++) {
		WRITE_VPP_REG(oetf_addr, i);
		val = READ_VPP_REG(oetf_data);
		pr_info("oetf [%04d] = 0x%08x\n", i, val);
	}
	pr_info("------gamut mapping1 end------\n");
}

unsigned int get_cur_signal_type(void)
{
	unsigned int ret = 0;

	if (!dpss_mode)
		ret = cur_signal_type[VD1_PATH];
	else
		ret = cur_signal_type_dpss;

	return ret;
}
#endif
