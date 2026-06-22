/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _INC_LCD_VOUT_H
#define _INC_LCD_VOUT_H
#include <linux/types.h>
#include <linux/platform_device.h>
#include <linux/cdev.h>
#include <linux/workqueue.h>
#include <linux/printk.h>
#ifdef CONFIG_OF
#include <linux/of.h>
#endif
#include <linux/amlogic/aml_gpio_consumer.h>
#include <linux/pinctrl/consumer.h>
#include <uapi/amlogic/lcd.h>
#include <linux/amlogic/iomap.h>
#include <linux/amlogic/media/vout/vout_notify.h>
#include <linux/amlogic/media/vrr/vrr.h>
#include <linux/amlogic/media/vout/lcd/aml_lcd.h>
#include <linux/amlogic/media/vout/lcd/lcd_cus_ctrl.h>
#include <linux/amlogic/media/vout/lcd/lcd_tcon_data.h>
#include <linux/amlogic/media/vout/lcd/lcd_math.h>

/* **********************************
 * debug print define
 * **********************************
 */


/* #define LCD_DEBUG_INFO */
extern unsigned int lcd_debug_print_flag;
extern unsigned char lcd_pxp_mode;
//bit[15:0]
#define LCD_DBG_PR_NORMAL       BIT(0) //basic info & flow
#define LCD_DBG_PR_ADV          BIT(1)
#define LCD_DBG_PR_ADV2         BIT(2)
#define LCD_DBG_PR_ISR          BIT(3)
#define LCD_DBG_PR_BL_NORMAL    BIT(4) //basic info & flow
#define LCD_DBG_PR_BL_ADV       BIT(5) //ext
#define LCD_DBG_PR_BL_PWM       BIT(6)
#define LCD_DBG_PR_BL_LDIM      BIT(7)
#define LCD_DBG_PR_CLK          BIT(8)
#define LCD_DBG_PR_TCON         BIT(9)
#define LCD_DBG_PR_MEM          BIT(13)
#define LCD_DBG_PR_TEST         BIT(14)
#define LCD_DBG_PR_REG          BIT(15)

#define LCDPR(fmt, args...)     pr_info("[lcd:-] " fmt "", ## args)
#define LCDERR(fmt, args...)     pr_err("[lcd:-](err) " fmt "", ## args)


struct aml_lcd_drv_s;

#define LCD_ERR(drv, fmt, args...) \
	do { \
		const struct aml_lcd_drv_s *_drv = (drv); \
		pr_err("[lcd:%c](err) " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
	} while (0)

#define LCD_PR(drv, fmt, args...)     \
	do { \
		const struct aml_lcd_drv_s *_drv = (drv); \
		pr_info("[lcd:%c] " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
	} while (0)

#define LCD_DBG(drv, fmt, args...)     \
	do { \
		if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL) { \
			const struct aml_lcd_drv_s *_drv = (drv); \
			pr_info("[lcd:%c] " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
		} \
	} while (0)

#define LCD_DBG_ADV(drv, fmt, args...)  \
	do { \
		if (lcd_debug_print_flag & LCD_DBG_PR_ADV) { \
			const struct aml_lcd_drv_s *_drv = (drv); \
			pr_info("[lcd:%c] " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
		} \
	} while (0)

#define LCD_DBG_ADV2(drv, fmt, args...)  \
	do { \
		if (lcd_debug_print_flag & LCD_DBG_PR_ADV2) { \
			const struct aml_lcd_drv_s *_drv = (drv); \
			pr_info("[lcd:%c] " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
		} \
	} while (0)

#define LCD_DBG_CLK(drv, fmt, args...)  \
	do { \
		if (lcd_debug_print_flag & LCD_DBG_PR_CLK) { \
			const struct aml_lcd_drv_s *_drv = (drv); \
			pr_info("[lcd:%c] " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
		} \
	} while (0)

#define LCD_DBG_ISR(drv, fmt, args...)  \
	do { \
		if (lcd_debug_print_flag & LCD_DBG_PR_ISR) { \
			const struct aml_lcd_drv_s *_drv = (drv); \
			pr_info("[lcd:%c] " fmt "\n", _drv ? _drv->index + '0' : '-', ## args); \
		} \
	} while (0)

#define LCD_DEV_ERR(drv, dev_idx, fmt, args...)     \
	do { \
		const struct aml_lcd_drv_s *_drv = (drv); \
		pr_err("[lcd:%c:%u](err) " fmt "\n", \
			_drv ? _drv->index + '0' : '-', dev_idx, ## args); \
	} while (0)

#define LCD_DEV_PR(drv, dev_idx, fmt, args...)     \
	do { \
		const struct aml_lcd_drv_s *_drv = (drv); \
		pr_info("[lcd:%c:%u] " fmt "\n", \
			_drv ? _drv->index + '0' : '-', dev_idx, ## args); \
	} while (0)

#define LCD_DEV_DBG(drv, dev_idx, fmt, args...)     \
	do { \
		if (lcd_debug_print_flag & LCD_DBG_PR_NORMAL) { \
			const struct aml_lcd_drv_s *_drv = (drv); \
			pr_info("[lcd:%c:%u] " fmt "\n", \
				_drv ? _drv->index + '0' : '-', dev_idx, ## args); \
		} \
	} while (0)

/*device attribute buf max size 4k*/
#define PR_BUF_MAX              (4 * 1024)

#define LCD_MAX_DRV             3

/* **********************************
 * clk parameter bit define
 * pll_ctrl, div_ctrl, clk_ctrl
 * **********************************
 */
/* ******** pll_ctrl ******** */
#define PLL_CTRL_OD3                20 /* [21:20] */
#define PLL_CTRL_OD2                18 /* [19:18] */
#define PLL_CTRL_OD1                16 /* [17:16] */
#define PLL_CTRL_N                  9  /* [13:9] */
#define PLL_CTRL_M                  0  /* [8:0] */

/* ******** div_ctrl ******** */
#define DIV_CTRL_EDP_DIV1           24 /* [26:24] */
#define DIV_CTRL_EDP_DIV0           20 /* [23:20] */
#define DIV_CTRL_DIV_SEL            8 /* [15:8] */
#define DIV_CTRL_XD                 0 /* [7:0] */

/* ******** clk_ctrl ******** */
#define CLK_CTRL_LEVEL              28 /* [30:28] */
#define CLK_CTRL_FRAC_SHIFT         24 /* [24] */
#define CLK_CTRL_FRAC               0  /* [23:0] */

/* **********************************
 * VENC to TCON sync delay
 * **********************************
 */
#define RGB_DELAY                   13
#define PRE_DE_DELAY                8

/* **********************************
 * global control define
 * **********************************
 */
enum lcd_mode_e {
	LCD_MODE_TV = 0,
	LCD_MODE_TABLET,
	LCD_MODE_MAX,
};

enum lcd_chip_e {
	LCD_CHIP_AXG = 0,
	LCD_CHIP_G12A,  /* 1 */
	LCD_CHIP_G12B,  /* 2 */
	LCD_CHIP_TL1,   /* 3 */
	LCD_CHIP_SM1,	/* 4 */
	LCD_CHIP_TM2,   /* 5 */
	LCD_CHIP_TM2B,  /* 6 */
	LCD_CHIP_T5,    /* 7 */
	LCD_CHIP_T5D,   /* 8 */
	LCD_CHIP_T7,    /* 9 */
	LCD_CHIP_T3,	/* 10 */
	LCD_CHIP_T5W,	/* 11 */
	LCD_CHIP_C3,	/* 12 */
	LCD_CHIP_T5M,	/* 13 */
	LCD_CHIP_T3X,	/* 14 */
	LCD_CHIP_TXHD2,	/* 15 */
	LCD_CHIP_S6,	/* 16 */
	LCD_CHIP_T6D,	/* 17 */
	LCD_CHIP_T6W,	/* 18 */
	LCD_CHIP_T6X,	/* 19 */
	LCD_CHIP_A9,	/* 20 */
	LCD_CHIP_C5,	/* 21 */
	LCD_CHIP_MAX,
};

#define MOD_LEN_MAX        48
struct lcd_basic_s {
	char model_name[MOD_LEN_MAX];
	enum lcd_type_e lcd_type;
	unsigned char config_check; /*bit[1]:force, bit[0]:en*/

	unsigned short screen_width;  /* screen physical width(unit: mm) */
	unsigned short screen_height; /* screen physical height(unit: mm) */
};

#define LCD_CLK_FRAC_UPDATE     BIT(0)
#define LCD_CLK_PLL_CHANGE      BIT(1)
#define LCD_CLK_PLL_RESET       BIT(2)
#define LCD_CLK_CHANGE          (LCD_CLK_FRAC_UPDATE | LCD_CLK_PLL_CHANGE)
#define LCD_MAX_NUM_TIMINGS     15

struct lcd_timing_s {
	struct lcd_detail_timing_s *dft_timing; //timings[0]panel parameter probe stage
	struct lcd_detail_timing_s *base_timing; //panel parameter init stage
	struct lcd_detail_timing_s act_timing; //panel parameter actual stage
	struct lcd_detail_timing_s *timings[LCD_MAX_NUM_TIMINGS];
	unsigned char num_timings;

	unsigned char switch_type;
	unsigned char switch_type_dbg;
	unsigned char pll_flag;
	unsigned char ppc;
	unsigned char clk_change; /* internal used */
	unsigned char ss_level;
	unsigned char ss_freq;
	unsigned char ss_mode;
	unsigned short vfreq_panel_min; //min of all timings
	unsigned short vfreq_panel_max; //max of all timings

	unsigned short frame_rate;  //driver change for internal usage
	unsigned short frac;  //driver change for internal usage
	unsigned int sync_duration_num;  //driver change for internal usage
	unsigned int sync_duration_den;  //driver change for internal usage

	unsigned int enc_clk;
	unsigned long long bit_rate; /* Hz */

	unsigned int pll_ctrl;  /* pll settings */
	unsigned int div_ctrl;  /* divider settings */
	unsigned int clk_ctrl;  /* clock settings */
	unsigned int pll_ctrl2;  /* pll settings */
	unsigned int div_ctrl2;  /* divider settings */
	unsigned int clk_ctrl2; /* clock2 settings */

	unsigned short hstart;
	unsigned short hend;
	unsigned short vstart;
	unsigned short vend;
	unsigned char pre_de_h;
	unsigned char pre_de_v;

	unsigned short de_hs_addr;
	unsigned short de_he_addr;
	unsigned short de_vs_addr;
	unsigned short de_ve_addr;

	unsigned short hs_hs_addr;
	unsigned short hs_he_addr;
	unsigned short hs_vs_addr;
	unsigned short hs_ve_addr;

	unsigned short vs_hs_addr;
	unsigned short vs_he_addr;
	unsigned short vs_vs_addr;
	unsigned short vs_ve_addr;

	unsigned short pre_h_de_start;
	unsigned short pre_h_de_end;
	unsigned short pre_v_de_start;
	unsigned short pre_v_de_end;
	unsigned short pre_hso_start;
	unsigned short pre_hso_end;
	unsigned short pre_vso_hstart;
	unsigned short pre_vso_hend;
	unsigned short pre_vso_start;
	unsigned short pre_vso_end;
};

struct lcd_disp_tmg_req_s {
	unsigned int alert_level;//0:disable, 1:warning, 2:fatal err
	unsigned int hswbp_vid;
	unsigned int hfp_vid;
	unsigned int vswbp_vid;
	unsigned int vfp_vid;
};

struct rgb_config_s {
	unsigned int type;
	unsigned int clk_pol;
	unsigned int de_valid;
	unsigned int sync_valid;
	unsigned int rb_swap;
	unsigned int bit_swap;
};

struct bt_config_s {
	unsigned int clk_phase;
	unsigned int field_type;
	unsigned int mode_422;
	unsigned int yc_swap;
	unsigned int cbcr_swap;
};

#define LVDS_PHY_VSWING_DFT        3
#define LVDS_PHY_PREEM_DFT         0
#define LVDS_PHY_CLK_VSWING_DFT    0
#define LVDS_PHY_CLK_PREEM_DFT     0
struct lvds_config_s {
	unsigned int lvds_vswing;
	unsigned int lvds_repack;
	unsigned int dual_port;
	unsigned int pn_swap;
	unsigned int port_swap;
	unsigned int lane_reverse;
	unsigned int port_sel;
	unsigned int phy_vswing;
	unsigned int phy_preem;
	unsigned int phy_clk_vswing;
	unsigned int phy_clk_preem;
};

#define VX1_PHY_VSWING_DFT        3
#define VX1_PHY_PREEM_DFT         0

#define VX1_PWR_ON_RESET_DLY_DFT  500 /* 500ms */
#define VX1_HPD_DATA_DELAY_DFT    10 /* 10ms */
#define VX1_CDR_TRAINING_HOLD_DFT 200 /* 200ms */

#define VX1_INTR_BIT_VX1          BIT(0)
#define VX1_INTR_BIT_VS           BIT(1)

struct vbyone_config_s {
	unsigned int lane_count;
	unsigned int region_num;
	unsigned int byte_mode;
	unsigned int color_fmt;
	unsigned int phy_div;
	unsigned int phy_vswing; /*[4]:ext_pullup, [3:0]vswing*/
	unsigned int phy_preem;
	unsigned int intr_en;
	unsigned int vsync_intr_en;

	unsigned int ctrl_flag;
		/*  bit[0]:power_on_reset_en
		 *  bit[1]:hpd_data_delay_en
		 *  bit[2]:cdr_training_hold_en
		 *  bit[3]:hw_filter_en
		 */

	/* ctrl timing */
	unsigned int power_on_reset_delay; /* ms */
	unsigned int hpd_data_delay; /* ms */
	unsigned int cdr_training_hold; /* ms */
	/* hw filter */
	unsigned int hw_filter_time; /* ms */
	unsigned int hw_filter_cnt;
	/*intr*/
	unsigned int intr_state; /*bit[0]=vx1_intr, bit[1]=vsync_intr*/
	unsigned char vx1_intr_en;
	unsigned char vs_intr_en;
	unsigned short clk_err_cnt;
	unsigned short vsync_cnt;
	unsigned char training_stable_cnt;
	unsigned char timeout_reset_flag;
	unsigned char vx1_fsm_acq_st;
	unsigned char unstable_trg;
	unsigned char retry_cnt;

	unsigned int slice;
};

struct vbyone_ctrl_regs_s {
	unsigned int reg_status;
	unsigned char hpd_bit;
	unsigned int reg_insig_ctrl;
	unsigned int reg_filter_l;
	unsigned int reg_filter_h;
	unsigned int reg_holder_l;
	unsigned int reg_holder_h;
	unsigned int reg_ctrl_l;
	unsigned int reg_intr_ctrl;
	unsigned int reg_intr_state;
	unsigned int reg_intr_unmask;
};

/* mipi-dsi config */
/* Operation mode parameters */
#define OPERATION_VIDEO_MODE     0
#define OPERATION_COMMAND_MODE   1

#define SYNC_PULSE               0x0
#define SYNC_EVENT               0x1
#define BURST_MODE               0x2

/* command config */
#define DSI_CMD_SIZE_INDEX       1  /* byte[1] */
#define DSI_GPIO_INDEX           2  /* byte[2] */

#define DSI_INIT_ON_MAX          3600
#define DSI_INIT_OFF_MAX         400
#define DSI_SUSPEND_MAX          400
#define DSI_RESUME_MAX           400
struct dsi_dphy_s {
	u32 t_ui;
	u16 lp_tesc[2];
	u16 lp_lpx[2];
	u16 lp_ta_sure[2];
	u16 lp_ta_go[2];
	u16 lp_ta_get[2];
	u16 hs_exit[2];
	u16 hs_trail[2];
	u16 hs_zero[2];
	u16 hs_prepare[2];
	u16 clk_trail[2];
	u16 clk_post[2];
	u16 clk_zero[2];
	u16 clk_prepare[2];
	u16 clk_pre[2];
	u16 phy_hs2lp_time[2];
	u16 phy_lp2hs_time[2];
	u16 max_rd_time[2];

	u32 init;
	u32 wakeup;
};

struct dsi_config_s {
	/* user config */
	unsigned char lane_num;
	unsigned char deskew_en;
	unsigned short deskew_initial_time;
	unsigned short deskew_periodic_time;
	unsigned int bit_rate_target; /* MHz */
	unsigned char multi_port_cfg; /* bit[0:3]*/
	unsigned char operation_mode_init; /* 0=video mode, 1=command mode */
	unsigned char operation_mode_display; /* 0=video mode, 1=command mode */
	unsigned char video_mode_type; /* 0=sync_pulse, 1=sync_event, 2=burst */
	unsigned char clk_always_hs; /* 0=disable, 1=enable */

	unsigned int factor_numerator;
	unsigned int factor_denominator;
	unsigned int lane_byte_clk;
	unsigned int tear_en_ctrl; // 0=dis, 1=dcs, 2=gpio

	/* non_burst vid packet */
	unsigned int user_pkt_size;
	unsigned int vid_num_chunks;
	unsigned int vid_null_size;
	unsigned int vid_pkt_size;

	/* vid timing */
	unsigned int hline;
	unsigned int hsa;
	unsigned int hbp;

	unsigned int venc_data_width;
	unsigned int dpi_data_format;
	unsigned int data_bits;

	unsigned char *dsi_init_on;
	unsigned char *dsi_init_off;
	unsigned char *dsi_suspend;
	unsigned char *dsi_resume;
	unsigned char extern_init;

	unsigned char check_en;
	unsigned char check_reg;
	unsigned char check_cnt;
	unsigned char check_state;

	unsigned char dsi_rd_n;
	struct dsi_dphy_s dphy;

	struct device *dsi0_control_pm;
	struct device *dsi1_control_pm;
};

struct mlvds_config_s {
	unsigned int channel_num;
	unsigned int channel_sel0;
	unsigned int channel_sel1;
	unsigned int clk_phase; /* [14:13]=clk01_pi_sel,
				 * [12]=data bypass buffer
				 * [11:8]=pi2, [7:4]=pi1, [3:0]=pi0
				 */
	unsigned int pn_swap;
	unsigned int bit_swap; /* MSB/LSB reverse */
	unsigned int phy_vswing;
	unsigned int phy_preem;
};

enum p2p_type_e {
	P2P_CEDS = 0,
	P2P_CMPI,
	P2P_ISP,
	P2P_EPI,
	P2P_CHPI = 0x10, /* low common mode */
	P2P_CSPI,
	P2P_USIT,
	P2P_CSPI_NEW,  /* CSPI New Coding */
	P2P_MAX,
};

struct p2p_config_s {
	unsigned int p2p_type; /* bit[4:0] for type, bit[5] for vcm flag */
	unsigned int lane_num;
	unsigned int channel_sel0;
	unsigned int channel_sel1;
	unsigned int pn_swap;
	unsigned int bit_swap; /* MSB/LSB reverse */
	unsigned int phy_vswing;
	unsigned int phy_preem;

	// cspi new coding: adjust phy bitrate using alpha value
	unsigned int cspi_alpha;
};

union lcd_ctrl_config_u {
	struct rgb_config_s rgb_cfg;
	struct bt_config_s bt_cfg;
	struct lvds_config_s lvds_cfg;
	struct vbyone_config_s vbyone_cfg;
	struct dsi_config_s mipi_cfg;
	struct mlvds_config_s mlvds_cfg;
	struct p2p_config_s p2p_cfg;
};

/* **********************************
 * power control define
 * **********************************
 */
enum lcd_power_type_e {
	LCD_POWER_TYPE_GPIO = 0,
	LCD_POWER_TYPE_PMU,
	LCD_POWER_TYPE_SIGNAL,
	LCD_POWER_TYPE_EXTERN,
	LCD_POWER_TYPE_WAIT_GPIO,
	LCD_POWER_TYPE_CLK_SS,
	LCD_POWER_TYPE_TCON_SPI_DATA_LOAD,
	LCD_POWER_TYPE_BACKLIGHT,           /* 7 */
	LCD_POWER_TYPE_MUTE,                /* 8 */
	LCD_POWER_TYPE_OFF_DELAY = 0xfd,
	LCD_POWER_TYPE_MAX,
};

#define LCD_POWER_TYPE_END    0xff

enum lcd_pmu_gpio_e {
	LCD_PMU_GPIO0 = 0,
	LCD_PMU_GPIO1,
	LCD_PMU_GPIO2,
	LCD_PMU_GPIO3,
	LCD_PMU_GPIO4,
	LCD_PMU_GPIO_MAX,
};

#define LCD_CLK_SS_BIT_FREQ             0
#define LCD_CLK_SS_BIT_MODE             4
#define LCD_CLK_SS_DEP_MAX              12
#define LCD_CLK_SS_STR_MAX              10
#define LCD_CLK_SS_FREQ_MAX             6

/* Power Control */
#define LCD_CPU_GPIO_NUM_MAX         10
struct lcd_cpu_gpio_s {
	char name[LCD_CPU_GPIO_NAME_MAX];
	struct gpio_desc *gpio;
	int probe_flag;
	int register_flag;
};

#define LCD_PMU_GPIO_NUM_MAX         3
struct lcd_pmu_gpio_s {
	char name[LCD_CPU_GPIO_NAME_MAX];
	int gpio;
};

#define LCD_PWR_STEP_MAX         15
struct lcd_power_step_s {
	unsigned char type;
	unsigned int index; /* point to lcd_cpu_gpio_s or lcd_pmu_gpio_s or lcd_extern */
	unsigned short value;
	unsigned short delay;
};

struct ss_config_s {
	unsigned char level;
	unsigned char freq;
	unsigned char mode;
};

#define PHY_BIT_VSWING      BIT(0)
#define PHY_BIT_VCM         BIT(1)
#define PHY_BIT_REF_BIAS    BIT(2)
#define PHY_BIT_ODT         BIT(3)
#define PHY_BIT_CV_MODE     BIT(4)
#define PHY_BIT_LANE_PREEM  BIT(12)
#define PHY_BIT_LANE_AMP    BIT(13)
#define PHY_BIT_LANE_RTERM  BIT(14)
#define PHY_BIT_LANE_SEL    BIT(15)

#define PHY_PHASE_0 0
#define PHY_PHASE_A 1
#define PHY_PHASE_B 2

struct phy_lane_s {
	unsigned int preem; //flag bit[12]
	unsigned int amp;   //flag bit[13]
	unsigned int rterm;
};

#define PHY_CMODE   0
#define PHY_VMODE   1
#define MAX_NUM_PHY_CFGS 6

struct phy_attr_s {
	unsigned int vswing;     //flag bit[0]
	unsigned int vcm;        //flag bit[1]
	unsigned int ref_bias;   //flag bit[2]
	unsigned int odt;        //flag bit[3]
	unsigned int cv_mode;    //flag bit[4] //val:0=cm,1=vm
	unsigned short phy_clk;
	unsigned short phy_clk_min;
	unsigned short phy_clk_max;
	unsigned short clk_phase;
	struct phy_lane_s lane[CH_LANE_MAX];
	struct ss_config_s ss;
};

struct phy_ch_ctrl_s {
	unsigned char phase_sel;
	unsigned char pn_swap;
	unsigned char sel;
	unsigned char sel_dft;
	unsigned char en;
};

struct phy_config_s {
	unsigned short group_num;
	unsigned short lane_num;
	unsigned int vswing_level;
	unsigned int ext_pullup;
	unsigned int preem_level;
	unsigned char weakly_pull_down;
	unsigned char low_common_mode;
	unsigned char ch_phase_en; //for minilvds
	unsigned char ch_clk_inv; //for lvds

	unsigned int bypass_resample;
	unsigned int state;
	unsigned int flag;
	unsigned int ckdi;
	unsigned int ch_swap0;; //for reg
	unsigned int ch_swap1;; //for reg
	unsigned int lane_valid; //(valid & mask)<<offset
	unsigned int lane_offset;
	unsigned int lane_mask; //local mask for lane range

	struct phy_ch_ctrl_s ch_ctrl[CH_LANE_MAX];
	struct phy_attr_s *act_phy;
	struct phy_attr_s *phys[MAX_NUM_PHY_CFGS];
};

enum lcd_phy_set_status {
	LCD_PHY_OFF = 0,
	LCD_PHY_ON,
	LCD_PHY_PWR_UP,
	LCD_PHY_PWR_DOWN,
	LCD_PHY_UPDATE,
	LCD_PHY_LOCK_LANE,
};

struct lcd_time_s {
	unsigned long long switch_start_time;
	unsigned int mute_time;
	unsigned int unmute_time;
	unsigned int switch_off_time;
	unsigned int switch_on_time;
	unsigned int bl_off_time;
	unsigned int bl_on_time;
	unsigned int timing_change_time;
	unsigned int signal_off_time;
	unsigned int signal_on_time;
	unsigned int tcon_off_time;
	unsigned int tcon_on_time;
	unsigned int tcon_reg_time;
	unsigned int tcon_data_time;
	unsigned int extern_init_time;
	unsigned int power_off_time;
	unsigned int power_on_time;
	unsigned int switch_full_time;

	unsigned int lcd_vs_isr_time;
	unsigned int tcon_vs_isr_time;

	unsigned int vs_isr_time[5];
};

struct lcd_power_ctrl_s {
	// struct lcd_cpu_gpio_s cpu_gpio[LCD_CPU_GPIO_NUM_MAX];
	// struct lcd_pmu_gpio_s pmu_gpio[LCD_PMU_GPIO_NUM_MAX];
	struct lcd_power_step_s power_on_step[LCD_PWR_STEP_MAX];
	struct lcd_power_step_s power_off_step[LCD_PWR_STEP_MAX];
	int power_on_step_max; /*  internal use for debug */
	int power_off_step_max; /* internal use for debug */
	int power_off_delay;
	unsigned long long off_time;
};

#define LCD_ENABLE_RETRY_MAX    3

#define LCD_VENC_1PPC                 0
#define LCD_VENC_2PPC                 1
#define LCD_VENC_4PPC                 2

/*
 * bit[31:24] : frame rate bit[7:0]
 * bit[23:22] : clk mode
 * bit[21:20] : ppc
 * bit[19:18] : lcd_init_level
 * bit[17] : dccd flag
 * bit[16] : frame_rate bit[8]
 * bit[15:8] : advanced flag(p2p_type when lcd_type=p2p)
 * bit[7:4] : lcd bits
 * bit[3:0] : lcd_type
 */
struct lcd_boot_ctrl_s {
	unsigned char lcd_type;
	unsigned char lcd_bits;
	unsigned char dccd_flag;
	unsigned char mute_flag;
	unsigned char ppc;
	unsigned char clk_mode;
	unsigned char reserved;
	unsigned char init_level;
	unsigned short advanced_flag;
	unsigned short frame_rate;
	unsigned char if_state;
	unsigned char bl_state;
};

/*
 *bit[31:30]: lcd mode(0=normal, 1=tv; 2=tablet, 3=TBD)
 *bit[29:28]: lcd debug para source(0=normal, 1=dts, 2=unifykey, 3=bsp for uboot)
 *bit[27:20]: reserved
 *bit[19:16]: lcd test pattern
 *bit[15:0]:  lcd debug print flag
 */
struct lcd_debug_ctrl_s {
	unsigned short debug_print_flag;
	unsigned char debug_test_pattern;
	unsigned char debug_para_source;
	unsigned char debug_lcd_mode;
};

#define LCD_DURATION_MAX    8
struct lcd_duration_s {
	unsigned int frame_rate;
	unsigned int duration_num;
	unsigned int duration_den;
};

struct lcd_vmode_info_s {
	unsigned int width;
	unsigned int height;
	unsigned int base_fr;
	unsigned int duration_index;
	unsigned int duration_cnt;
	struct lcd_duration_s duration[LCD_DURATION_MAX];
	struct lcd_detail_timing_s *dft_timing;
};

struct lcd_vmode_list_s {
	struct lcd_vmode_info_s *info;
	struct lcd_vmode_list_s *next;
};

struct lcd_vmode_mgr_s {
	unsigned int vmode_cnt;
	struct lcd_vmode_list_s *vmode_list_header;
	struct lcd_vmode_info_s *cur_vmode_info;
	struct lcd_vmode_info_s *next_vmode_info;
};

struct lcd_data_s {
	enum lcd_chip_e chip_type;
	const char *chip_name;
	unsigned char rev_type;
	int *reg_map_table;
	unsigned char drv_max;
	unsigned int offset_venc[LCD_MAX_DRV];
	unsigned int offset_venc_if[LCD_MAX_DRV];
	unsigned int offset_venc_data[LCD_MAX_DRV];
};

struct lcd_reg_map_s {
	unsigned int base_addr;
	unsigned int size;
	void __iomem *p;
	char flag;
};

#define LCD_RES_BACKLIGHT   1
#define LCD_RES_EXTERN      2
#define LCD_RES_TCON        3
#define LCD_RES_TCON_DCCD   4
struct lcd_resource_s {
	unsigned int type;
	unsigned int index;
	unsigned int ready;
	struct lcd_resource_s *next_res;
};

#define LCD_RESUME_WORKQUEUE     BIT(0)
#define LCD_RESUME_EARLY         BIT(1)
#define LCD_RESUME_BL_PRE_ON     BIT(2)

#define LCD_STATUS_IF_ON         BIT(0) //real status
#define LCD_STATUS_ENCL_ON       BIT(1) //real status
#define LCD_STATUS_ENCL_DUMMY    BIT(2) //real status
#define LCD_STATUS_MUTE          BIT(3) //real status
#define LCD_STATUS_ON            (LCD_STATUS_IF_ON | LCD_STATUS_ENCL_ON)
#define LCD_CTRL_POWER           BIT(4) //control state
#define LCD_CTRL_PREPARE         BIT(5) //control state
#define LCD_CTRL_VMODE_ACTIVE    BIT(6) //control state
#define LCD_CTRL_DUMMY           BIT(7) //control state

#define LCD_STATUS_TCON_RDY      BIT(8) //real status
#define LCD_STATUS_BL_PRE_ON     BIT(11) //real status
#define LCD_CTRL_BL_PRE_ON       BIT(12) //control state
#define LCD_CTRL_RESUME_DRCT     BIT(14) //control state
#define LCD_CTRL_RESUME_EARLY    BIT(15) //control state

#define LCD_VIU_SEL_NONE         0

struct aml_fr_lock_s {
	int en;
	int rst;
	int mode;
	int show;
	int dbg;
	int step;
	int frame_cnt;

	int base_fr;
	int base_dura_num;
	int base_dura_den;
	int base_vtotal;
	int adj_vtotal;

	unsigned long long pll_base_hz;
	unsigned long long pll_adj_hz;
	unsigned int pll_base_m;
	unsigned int pll_base_frac;
	unsigned int pll_adj_m;
	unsigned int pll_adj_frac;

	int stable_cnt;
	int calibration_cnt;

	long long exp_sum_cnt_m;
	int exp_vs_cnt_m;//multiplied
	int exp_vs_cnt;
	int exp_line_cnt;
	int exp_line_freq;
	unsigned int msr_clk;
	int msr_vs_cnt;
	int msr_vs_cnt_ft;
	long long msr_sum_cnt_m;//multiplied
	int err_sum_cnt;
	int err_sum_cnt_ft;
	int err_sum_cnt_max;

	long long start_time;
	long long exp_ns_temp;
	long long exp_sum_ns;
	int exp_line_us;
	int exp_vs_ns;
	int msr_vs_ns;
	long long msr_cur_ns;
	long long msr_last_ns;
	long long msr_sum_ns;
	int err_sum_ns;
	int err_sum_ns_ft;
	int err_sum_ns_max;
	int err_sum_us;
	int err_sum_us_ft;

	int kp;
	int ki;
	int kd;
	int err;
	int err_last;
	int err_sum;
	int out;

	int line_limit;
	int freq_limit;

	int hw_vlock_sta;
	int hw_vlock_sta_last;
	int ss_sta;
	int ss_sta_last;
	int ss_sta_back;
	int ss_switching;
	unsigned int ss_level;
	unsigned int ss_freq;
	unsigned int ss_mode;

	struct s32_slide_filter_s ft_cnt;
	struct s32_slide_filter_s ft_time;
};

struct aml_sw_vrr_s {
	unsigned char en;
	unsigned char sta;
	signed char dma_dly;
	signed char dma_dly_tg;
	unsigned int tg_fr;
	unsigned int cur_fr;
	spinlock_t set_lock;//
};

struct aml_vrr_test_s {
	unsigned char test_en;
	unsigned char step;
	unsigned char test_pattern;
	unsigned int step_dly;
	unsigned int vtotal_min;
	unsigned int vtotal_max;
};

struct lcd_window_pos_s {
	unsigned short start_x;
	unsigned short start_y;
	unsigned short end_x;
	unsigned short end_y;
};

struct lcd_window_color_s {
	unsigned short red;
	unsigned short green;
	unsigned short blue;
};

struct lcd_window_attr_s {
	unsigned short window_attr_changed;
	struct lcd_window_pos_s pos;
	struct lcd_window_color_s color_in;
	struct lcd_window_color_s color_out;
};

struct lcd_cursor_attr_s {
	unsigned char status;
	unsigned char mode;
	unsigned short x;
	unsigned short y;
	unsigned short red;
	unsigned short green;
	unsigned short blue;
};


#define CUS_PINMUX_NAME_MAX           44
#define CUS_PINMUX_MODE_MODEL_NAME    1
#define CUS_PINMUX_MODE_CUSTOM_NAME   2

struct lcd_config_s {
	unsigned int backlight_index;
	struct lcd_basic_s basic;
	struct lcd_timing_s timing;
	union lcd_ctrl_config_u control;
	struct lcd_power_ctrl_s power;
	struct phy_config_s phy_cfg;
	struct lcd_optical_info_s optical;
	unsigned int vlock_param[5];
	struct pinctrl *pin;
	unsigned char pinmux_flag;
	unsigned char change_flag;
	unsigned char retry_enable_flag;
	unsigned char retry_enable_cnt;
	char cus_pinmux_name[CUS_PINMUX_NAME_MAX];
	unsigned char fr_auto_cus;  //0=follow global setting, 0xff=disable
	unsigned char fr_auto_flag; //final fr_auto policy
	unsigned int customer_sw_pdf;
};

struct aml_lcd_device_s {
	unsigned char sta;
	unsigned char idx;
	char dev_propname[24];
	struct lcd_config_s dev_cfg;
};

#define LCD_MULTI_DEV_MAX_CNT 8
struct aml_lcd_device_mgr_s {
	unsigned char dev_cnt;
	struct aml_lcd_device_s *dev_list[LCD_MULTI_DEV_MAX_CNT];
	char uboot_pre_devs[LCD_MULTI_DEV_MAX_CNT][16];
	unsigned char uboot_dev_idx;
};

#define LCD_VSYNC_TEST_HTOTAL    1
#define LCD_VSYNC_TEST_VTOTAL    2
#define LCD_VSYNC_TEST_BIST      3

struct aml_lcd_drv_s {
	unsigned int index;
	unsigned int status;
	unsigned int retry_cnt;
	unsigned char mode;
	unsigned char lcd_pxp;
	unsigned char key_valid;
	unsigned char clk_path; /* 0=hpll, 1=gp0_pll */
	unsigned char config_load;
	unsigned char init_flag; /* 0=none, 1=power on request */
	unsigned char auto_test;
	unsigned char test_state;
	unsigned char test_flag;
	unsigned char test_locked;
	unsigned char mute_state;
	unsigned char mute_flag;
	unsigned char mute_switch;
	unsigned short mute_wait_cnt;
	unsigned short mute_cnt;
	unsigned short unmute_cnt;
	unsigned short mute_cnt_test;
	unsigned short unmute_cnt_test;
	unsigned short unmute_cnt_added;
	unsigned char tcon_isr_bypass;
	unsigned char probe_done;
	unsigned char viu_sel;
	unsigned char vsync_none_timer_flag;
	struct lcd_window_attr_s window_attr;

	char output_name[30];
	unsigned int vmode_switch;
	unsigned int switch_on_event;
	unsigned int switch_off_event;
	unsigned char config_check_glb;
	unsigned char config_check_en;
	unsigned char enter_shutdown;
	unsigned char fr_show;
	int fr_lock_en;

	struct lcd_driver_res_s {
		struct lcd_reg_map_s *reg_map;

		struct lcd_cpu_gpio_s cpu_gpio[LCD_CPU_GPIO_NUM_MAX];
		struct lcd_pmu_gpio_s pmu_gpio[LCD_PMU_GPIO_NUM_MAX];

		int res_vsync_irq[3];
		char vsync_isr_name[3][15];
		int res_vx1_irq;
		char vbyone_isr_name[10];
		int res_tcon_irq;
		char dsi_intr_isr_name[10];
		int res_dsi_intr_irq;
	} drv_res;

	struct lcd_data_s *data;
	struct lcd_resource_s *resource;
	struct cdev cdev;
	struct device *dev;
	struct platform_device *pdev;

	struct lcd_boot_ctrl_s *boot_ctrl;
	struct lcd_debug_ctrl_s *debug_ctrl;
	struct vout_server_s *vout_server;
	struct vinfo_s vinfo;

	struct aml_lcd_device_s *curr_dev;
	struct aml_lcd_device_mgr_s device_mgr;
	// struct lcd_config_s config;
	struct lcd_duration_s *std_duration;
	struct lcd_vmode_mgr_s vmode_mgr;
	void *clk_conf;
	struct vrr_device_s *vrr_dev;
	struct aml_fr_lock_s *fr_lock;
	struct aml_sw_vrr_s sw_vrr;
	struct aml_vrr_test_s vrr_test;
#ifdef CONFIG_OF
	struct device_node *of_node;
#endif
	void *debug_info;
	struct lcd_disp_tmg_req_s disp_req;
	struct lcd_time_s proc_time;

	unsigned int *vs_msr_rt;
	unsigned int *vs_msr;
	unsigned int vs_msr_max;
	unsigned int vs_msr_min;
	unsigned long long vs_msr_sum_temp;
	unsigned int vs_msr_i;
	unsigned int vs_msr_cnt;
	unsigned int vs_msr_cnt_max;
	unsigned int vs_msr_err_th;
	unsigned char vs_msr_en;

	unsigned int vout_state;
	unsigned int fr_auto_policy;
	unsigned int fr_mode;
	unsigned int fr_duration;
	unsigned int vsync_cnt;
	unsigned int vsync_cnt_previous;
	unsigned int vsync_test[8];
	unsigned int vsync_test_cnt;
	unsigned long long vs_time;

	// void (*driver_init_pre)(struct aml_lcd_drv_s *pdrv);
	// void (*driver_disable_post)(struct aml_lcd_drv_s *pdrv);
	// void (*driver_init)(struct aml_lcd_drv_s *pdrv);
	// void (*driver_disable)(struct aml_lcd_drv_s *pdrv);
	// void (*module_reset)(struct aml_lcd_drv_s *pdrv);
	void (*module_tiny_reset)(struct aml_lcd_drv_s *pdrv);
	void (*phy_set)(struct aml_lcd_drv_s *pdrv, int status);
	// int (*vbyone_vsync_handler)(struct aml_lcd_drv_s *pdrv);

	struct delayed_work late_resume_dly_work;
	struct work_struct vx1_reset_work;
	struct work_struct mode_switch_on_work;
	struct work_struct vrr_test_work;
	struct delayed_work init_on_delayed_work;
	struct delayed_work clk_mnt_delayed_work;
	struct delayed_work test_delayed_work;

	struct timer_list vs_none_timer;
	struct completion vsync_done;
	spinlock_t isr_lock; /* for mute and test isr */

#ifdef CONFIG_AMLOGIC_VPU
	struct vpu_dev_s *lcd_vpu_dev;
#endif
};

int lcd_get_dbg_source(void);
struct aml_lcd_drv_s *aml_lcd_get_driver(int index);
void lcd_resource_ready(int drv_index, unsigned int res_type, unsigned int res_index);

unsigned long long lcd_pll_freq_get(int index);
void lcd_vlock_m_update(int index, unsigned int vlock_m);
void lcd_vlock_frac_update(int index, unsigned int vlock_farc);
int lcd_ss_enable(int index, unsigned int flag);
// void bl_lcd_on_ctrl(struct aml_lcd_drv_s *pdrv);
// void bl_lcd_off_ctrl(struct aml_lcd_drv_s *pdrv);

struct lcd_scanning_time_s {
	unsigned int pixel_time_ps;
	unsigned int line_time_ns;
	unsigned int frame_time_us;
};

int lcd_scanning_time_get(int index, struct lcd_scanning_time_s *scan_time);

extern struct mutex lcd_power_mutex;

/*
 * @index: lcd driver index
 * @en: 0-disable, 1-enable,
 */
void lcd_sw_vrr_enable(int index, int en);

/*
 * @index: lcd driver index
 * @fr: target frame_rate (x100, eg: 5994)
 */
void lcd_set_sw_vrr_target_fr(int index, unsigned int fr);

unsigned int lcd_get_sw_vrr_target_fr(int index);

void set_output_mute(bool on);
int get_output_mute(void);
void fr_lock_recovery_freq(struct aml_lcd_drv_s *pdrv);
unsigned char get_vout_lcd_mode(unsigned char vout_index);

#ifdef CONFIG_AMLOGIC_MEDIA_ENHANCEMENT_VECM
bool vlock_is_working(int enc_mux);
int get_framelock_sta(void);
#else
static inline int get_framelock_sta(void)
{
	return 0;
}

static inline bool vlock_is_working(int enc_mux)
{
	return false;
}
#endif

u32 aml_lcd_get_encl_line_cnt(u8 idx);
u32 aml_lcd_get_encl_frm_cnt(u8 idx);
u32 aml_lcd_get_max_line_cnt(u8 idx);

#endif
