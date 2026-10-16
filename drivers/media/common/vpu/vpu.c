// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

 #define pr_fmt(fmt) "vpu: " fmt

#include <linux/init.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/amlogic/power_domain.h>
#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
#include <linux/amlogic/pm.h>
#endif
#include <linux/string.h>
#include <linux/ctype.h>
#include <linux/syscore_ops.h>
#include <linux/amlogic/media/vpu/vpu.h>
#include <linux/amlogic/media/frame_provider/tvin/tvin.h>
#include <linux/amlogic/media/video_sink/video_signal_notify.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/di/di.h>
#include "vpu_reg.h"
#include "vpu.h"
#include "vpu_ctrl.h"
#include "vpu_module.h"
#include "vpu_arb.h"
#include "vpu_sideband.h"
#include "linux/amlogic/efuse.h"

/* v20200530: initial version */
/* v20220607: add c3 support */
/* v20230103: bypass debug print for vpu api */
/* v20230210: add g12b/sm1 support*/
/* v20230209: add s5 support */
/* v20231129: add s7d support */
/* v20231129: add s6 support */
/* v20250410: add t6x support */
/* v20250410: add c5 support */
#define VPU_VERSION        "v20260105"

int vpu_debug_print_flag;
unsigned int vpu_print_level;
static spinlock_t vpu_mem_lock;
static spinlock_t vpu_clk_gate_lock;

static DEFINE_MUTEX(vpu_clk_mutex);
static DEFINE_MUTEX(vpu_dev_mutex);

#define VPU_DEV_MAX     255
static struct vpu_dev_s *vpu_dev_local[VPU_DEV_MAX];
static unsigned int vpu_dev_num;
static u32 vpu_clk_level_saved;
static u32 vapb_clk_level_saved;
static struct device *vpu_device;
static bool suspend_status;

struct vpu_conf_s vpu_conf = {
	.data = NULL,
	.clk_level = 0,

	/* clocktree */
	.gp_pll = NULL,
	.vpu_clk0 = NULL,
	.vpu_clk1 = NULL,
	.vpu_clk = NULL,
	.vapb_clk = NULL,

	.clk_vmod = NULL,
	.switch_gpl = false,
};

int vpu_chip_valid_check(void)
{
	int ret = 0;

	if (!vpu_conf.data) {
		VPUERR("invalid VPU in current chip\n");
		ret = -1;
	}
	return ret;
}

static int vapb_clk_switch(unsigned int flag)
{
	unsigned int clk;
	int ret = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return -1;

	if (IS_ERR_OR_NULL(vpu_conf.vapb_clk)) {
		VPUERR("%s: vapb_clk\n", __func__);
		return -1;
	}

	if ((IS_ERR_OR_NULL(vpu_conf.vapb_clk0)) ||
		(IS_ERR_OR_NULL(vpu_conf.vapb_clk1))) {
		/* directly set vapb clk */
		if (flag) {
			clk = vapb_clk_level_saved;
			ret = clk_set_rate(vpu_conf.vapb_clk, clk);
			if (ret)
				return ret;
			clk = clk_get_rate(vpu_conf.vapb_clk);
		} else {
			clk = 50000000;
			ret = clk_set_rate(vpu_conf.vapb_clk, clk);
			if (ret)
				return ret;
			clk = clk_get_rate(vpu_conf.vapb_clk);
		}
	} else {
		if (flag) {
			/* step 1:  switch to 2nd vpu clk patch */
			clk = vapb_clk_level_saved;
			ret = clk_set_rate(vpu_conf.vapb_clk1, clk);
			if (ret)
				return ret;
			ret = clk_set_parent(vpu_conf.vapb_clk, vpu_conf.vapb_clk1);
			if (ret)
				return ret;
			usleep_range(10, 15);
			/* step 2:  adjust 1st vpu clk frequency */
			clk = vapb_clk_level_saved;
			ret = clk_set_rate(vpu_conf.vapb_clk0, clk);
			if (ret)
				return ret;
			usleep_range(20, 25);
			/* step 3:  switch back to 1st vpu clk patch */
			ret = clk_set_parent(vpu_conf.vapb_clk, vpu_conf.vapb_clk0);
			if (ret)
				return ret;
			clk = clk_get_rate(vpu_conf.vapb_clk);
		} else {
			/* step 1:  switch to 2nd vpu clk patch */
			clk = vapb_clk_level_saved;
			ret = clk_set_rate(vpu_conf.vapb_clk1, clk);
			if (ret)
				return ret;
			ret = clk_set_parent(vpu_conf.vapb_clk, vpu_conf.vapb_clk1);
			if (ret)
				return ret;
			usleep_range(10, 15);
			/* step 2:  adjust 1st vpu clk frequency */
			clk = 50000000;
			ret = clk_set_rate(vpu_conf.vapb_clk0, clk);
			if (ret)
				return ret;
			usleep_range(20, 25);
			/* step 3:  switch back to 1st vpu clk patch */
			ret = clk_set_parent(vpu_conf.vapb_clk, vpu_conf.vapb_clk0);
			if (ret)
				return ret;
			clk = clk_get_rate(vpu_conf.vapb_clk);
		}
	}
	VPUPR("switch vapb_clk: %uHz(0x%x)\n",
		clk, (vpu_clk_read(vpu_conf.data->vapb_clk_reg)));

	return ret;
}

static unsigned int vpu_vmod_clk_get(unsigned int vmod)
{
	unsigned int vpu_clk;
	int ret = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return 0;
	if (!vpu_conf.clk_vmod)
		return 0;

	mutex_lock(&vpu_clk_mutex);

	if (vmod < VPU_MOD_MAX) {
		vpu_clk = vpu_conf.clk_vmod[vmod];
		vpu_clk = vpu_conf.data->clk_table[vpu_clk].freq;
	} else {
		vpu_clk = 0;
		VPUERR("%s: invalid vmod\n", __func__);
	}

	mutex_unlock(&vpu_clk_mutex);
	return vpu_clk;
}

#if !defined(CONFIG_AMLOGIC_MEDIA_DEINTERLACE)
void dim_set_vpuclkb_ext(unsigned long clkrate)
{
}
#endif

#if !defined(CONFIG_AMLOGIC_MEDIA_VDIN)
unsigned int get_vdin_status(bool stop_en)
{
	return 0;
}
#endif

static int vpu_vmod_clk_request(unsigned int vclk, unsigned int vmod)
{
	int ret = 0;
#ifdef CONFIG_AMLOGIC_VPU_DYNAMIC_ADJ
	unsigned int clk_level;

	if (vpu_conf.data->chip_type == VPU_CHIP_T5M ||
		vpu_conf.data->chip_type == VPU_CHIP_T3X) {
		ret = vpu_chip_valid_check();
		if (ret)
			return -1;
		if (vmod >= VPU_MOD_MAX) {
			VPUERR("%s: invalid vmod: %d\n", __func__, vmod);
			return -1;
		}
		if (!vpu_conf.clk_vmod) {
			VPUERR("%s: clk_vmod is null\n", __func__);
			return -1;
		}

		mutex_lock(&vpu_clk_mutex);

		if (vclk >= 100) /* regard as vpu_clk */
			clk_level = get_vpu_clk_level_from_venc(vclk);
		else /* regard as clk_level */
			clk_level = vclk;

		if (clk_level >= vpu_conf.data->clk_level_max || !clk_level) {
			VPUERR("%s: set clk(%d) is out of supported\n",
			       __func__, clk_level);
			mutex_unlock(&vpu_clk_mutex);
			return -1;
		}

		vpu_conf.clk_vmod[vmod] = clk_level;
		if (vpu_debug_print_flag) {
			VPUPR("%s: %s %uHz\n",
			      __func__,
			      vpu_mod_table[vmod],
			      vpu_conf.data->clk_table[clk_level].freq);
			dump_stack();
		}

		clk_level = get_vpu_clk_level_max_vmod();
		VPUPR("%s clk_level:%d vpu_conf.clk_level:%d vclk:%d\n",
		      __func__, clk_level, vpu_conf.clk_level, vclk);
		if (clk_level != vpu_conf.clk_level) {
			struct vpu_clk_info_s vpu_clk_info;
			int vdin_status;
			unsigned long new_freq;

			new_freq = get_vpu_clk_freq(clk_level);
			vpu_clk_info.new_freq = new_freq;
			if (vpu_conf.data->chip_type == VPU_CHIP_T5M) {
				if (new_freq == 768000000 ||
					new_freq == 772200000) {
					vd_signal_notifier_call_chain(VIDEO_VPU_CLK_CHANGED,
								      &vpu_clk_info);
					dim_set_vpuclkb_ext(500000000);
					/* vdin_status 0:idle 1:vdin 0 worked 2:vdin1 worked */
					vdin_status = get_vdin_status(1);
					if (vdin_status || vpu_debug_print_flag)
						VPUPR("%s, vdin_status:%d\n",
						      __func__, vdin_status);
					set_vpu_clk(clk_level);
				} else if (new_freq == 666666667) {
					set_vpu_clk(clk_level);
					dim_set_vpuclkb_ext(666666667);
					vd_signal_notifier_call_chain(VIDEO_VPU_CLK_CHANGED,
								      &vpu_clk_info);
				}
			} else if (vpu_conf.data->chip_type == VPU_CHIP_T3X) {
				if (new_freq == 912000000) {
					vd_signal_notifier_call_chain(VIDEO_VPU_CLK_CHANGED,
									  &vpu_clk_info);
					/* vdin_status 0:idle 1:vdin 0 worked 2:vdin1 worked */
					vdin_status = get_vdin_status(1);
					if (vdin_status || vpu_debug_print_flag)
						VPUPR("%s, vdin_status:%d\n",
							  __func__, vdin_status);
					set_vpu_clk(clk_level);
				} else if (new_freq == 768000000) {
					set_vpu_clk(clk_level);
					vd_signal_notifier_call_chain(VIDEO_VPU_CLK_CHANGED,
									  &vpu_clk_info);
				}
			}
		}

		mutex_unlock(&vpu_clk_mutex);
	}
#endif
	return ret;
}

static int vpu_vmod_clk_release(unsigned int vmod)
{
	return 0;
}

unsigned int rx_switch_vpu_clk(int over_clock_flag)
{
	int ret = 0;
#ifdef CONFIG_AMLOGIC_VPU_DYNAMIC_ADJ
	unsigned int clk_level = 0;
	struct vpu_clk_info_s vpu_clk_info;
	int vdin_status;
	unsigned long new_freq;

	if (vpu_conf.data->chip_type == VPU_CHIP_T6X && vpu_conf.vpu_overclock == 2) {
		VPUPR("over_clock_flag:%d\n", over_clock_flag);
		if (vpu_conf.overclock_sel == 0) {
			clk_level = 10;
		} else if (vpu_conf.overclock_sel == 1) {
			clk_level = 13;
		} else if (vpu_conf.overclock_sel == 2) {
			if (!over_clock_flag) {
				clk_level = 10;
			} else {
				if (vpu_conf.vpu_overclock) {
					clk_level = 13;
				} else {
					clk_level = 10;
					VPUPR("do not support vpu overclock\n");
				}
			}
		} else {
			VPUERR("unknown overclock_sel:%d\n", vpu_conf.overclock_sel);
		}

		if (clk_level != vpu_conf.clk_level) {
			new_freq = get_vpu_clk_freq(clk_level);
			vpu_clk_info.new_freq = new_freq;
			if (new_freq == 888000000) {
				vd_signal_notifier_call_chain(VIDEO_VPU_CLK_CHANGED,
								  &vpu_clk_info);
				/* vdin_status 0:idle 1:vdin 0 worked 2:vdin1 worked */
				vdin_status = get_vdin_status(1);
				if (vdin_status || vpu_debug_print_flag)
					VPUPR("vdin_status:%d\n", vdin_status);
				set_vpu_clk(clk_level);
			} else if (new_freq == 840000000) {
				set_vpu_clk(clk_level);
				vd_signal_notifier_call_chain(VIDEO_VPU_CLK_CHANGED,
								  &vpu_clk_info);
			}
		}
	}
#endif
	return ret;
}
EXPORT_SYMBOL(rx_switch_vpu_clk);

#ifndef CONFIG_AMLOGIC_C3_REMOVE
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int vpu_vmod_mem_pd_switch(unsigned int vmod, int flag)
{
	unsigned int _val, _reg, _bit, _len;
	struct vpu_ctrl_s *table;
	int i = 0, ret = 0, done = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return -1;
	if (vmod >= VPU_MOD_MAX)
		return -1;

	table = vpu_conf.data->mem_pd_table;
	if (!table)
		return -1;
	while (i < VPU_MEM_PD_CNT_MAX) {
		if (table[i].vmod == VPU_MOD_MAX)
			break;
		if (table[i].vmod == vmod) {
			_reg = table[i].reg;
			_bit = table[i].bit;
			_len = table[i].len;
			if (flag == VPU_MEM_POWER_ON) {
				_val = 0x0;
			} else {
				if (_len == 32)
					_val = 0xffffffff;
				else
					_val = (1 << _len) - 1;
			}
			vpu_clk_setb(_reg, _val, _bit, _len);
			done++;
		}
		i++;
	}

	if (done == 0)
		return -1;
	return 0;
}
#endif

static int vpu_vmod_mem_pd_switch_new(unsigned int vmod, int flag)
{
#ifdef CONFIG_VDEC_POWER_DOWN
	bool state;
	unsigned int ret = -1;

	state = (flag == VPU_MEM_POWER_ON) ? PWR_ON : PWR_OFF;
	ret = vpu_mempd_psci_smc(vmod, state);
	if (ret) {
		if (vpu_debug_print_flag)
			VPUPR("switch_vpu_mem_pd: unsupport vpu mod: %d\n", vmod);
	}

	return ret;
#endif
	return 0;
}

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static int vpu_vmod_mem_pd_get(unsigned int vmod)
{
	unsigned int _reg, _bit, _len;
	struct vpu_ctrl_s *table;
	int i = 0, ret = 0, done = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return -1;
	if (vmod >= VPU_MOD_MAX) {
		VPUERR("%s: invalid vpu mod: %d\n", __func__, vmod);
		return -1;
	}

	table = vpu_conf.data->mem_pd_table;
	if (!table)
		return -1;

	ret = 0;
	while (i < VPU_MEM_PD_CNT_MAX) {
		if (table[i].vmod == VPU_MOD_MAX)
			break;
		if (table[i].vmod == vmod) {
			_reg = table[i].reg;
			_bit = table[i].bit;
			_len = table[i].len;
			ret += vpu_clk_getb(_reg, _bit, _len);
			done++;
		}
		i++;
	}
	if (done == 0) {
		VPUPR("%s: unsupport vpu mod: %d\n", __func__, vmod);
		return -1;
	}

	if (ret == 0)
		return VPU_MEM_POWER_ON;
	else
		return VPU_MEM_POWER_DOWN;
}
#endif

static int vpu_vmod_mem_pd_get_new(unsigned int vmod)
{
	unsigned int _reg, _bit, _len;
	struct vpu_ctrl_s *table;
	int i = 0, ret = 0, done = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return -1;
	if (vmod >= VPU_MOD_MAX) {
		if (vpu_debug_print_flag)
			VPUERR("get_vpu_mem_pd: invalid vpu mod: %d\n", vmod);
		return -1;
	}

	table = vpu_conf.data->mem_pd_table;
	if (!table)
		return -1;

	ret = 0;
	while (i < VPU_MEM_PD_CNT_MAX) {
		if (table[i].vmod == VPU_MOD_MAX)
			break;
		if (table[i].vmod == vmod) {
			_reg = table[i].reg;
			_bit = table[i].bit;
			_len = table[i].len;
			ret += vpu_pwrctrl_getb(_reg, _bit, _len);
			done++;
		}
		i++;
	}
	if (done == 0) {
		if (vpu_debug_print_flag)
			VPUPR("get_vpu_mem_pd: unsupport vpu mod: %d\n", vmod);
		return -1;
	}

	if (ret == 0)
		return VPU_MEM_POWER_ON;
	else
		return VPU_MEM_POWER_DOWN;
}
#endif

static int vpu_vmod_clk_gate_switch(unsigned int vmod, int flag)
{
	unsigned int _val, _reg, _bit, _len;
	struct vpu_ctrl_s *table;
	int i = 0, ret = 0, done = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return -1;
	if (vmod >= VPU_MAX)
		return -1;

	table = vpu_conf.data->clk_gate_table;
	if (!table)
		return -1;
	while (i < VPU_CLK_GATE_CNT_MAX) {
		if (table[i].vmod == VPU_MAX)
			break;
		if (table[i].vmod == vmod) {
			_reg = table[i].reg;
			_bit = table[i].bit;
			_len = table[i].len;
			if (flag == VPU_CLK_GATE_ON) {
				if (_len == 32)
					_val = 0xffffffff;
				else
					_val = (1 << _len) - 1;
			} else {
				_val = 0;
			}
			vpu_vcbus_setb(_reg, _val, _bit, _len);
			done++;
		}
		i++;
	}

	if (done == 0)
		return -1;
	return 0;
}

/* *********************************************** */
/* VPU API */
/* *********************************************** */
/*
 *  Function: vpu_dev_get
 *      Get vpu_dev struct by vmod and driver name
 *
 *      Parameters:
 *      vmod - unsigned int, must be the following constants:
 *                 VPU_MOD, supported by vpu_mod_e
 *      owner_name - which driver register the vmod
 *
 *  Returns:
 *      struct vpu_dev_s *
 *
 *      Example:
 *      lcd_vpu_dev = vpu_dev_get(VPU_VENCL, "lcd");
 *
 */
struct vpu_dev_s *vpu_dev_get(unsigned int vmod, char *owner_name)
{
	struct vpu_dev_s *temp_dev = NULL;
	int i;

	if (vpu_chip_valid_check())
		return NULL;

	if (!owner_name) {
		VPUERR("%s: owner_name is null\n", __func__);
		return NULL;
	}

	if (vmod >= VPU_MAX) {
		VPUERR("%s: invalid vmod %d\n", __func__, vmod);
		return NULL;
	}

	mutex_lock(&vpu_dev_mutex);
	for (i = 0; i < vpu_dev_num; i++) {
		if (vpu_dev_local[i]->dev_id == vmod &&
		    (strcmp(vpu_dev_local[i]->owner_name, owner_name) == 0)) {
			temp_dev = vpu_dev_local[i];
			break;
		}
	}
	mutex_unlock(&vpu_dev_mutex);

	return temp_dev;
}
EXPORT_SYMBOL(vpu_dev_get);

/*
 *  Function: vpu_dev_register
 *      Register vpu_dev struct by vmod and driver name
 *
 *      Parameters:
 *      vmod - unsigned int, must be the following constants:
 *                 VPU_MOD, supported by vpu_mod_e
 *      owner_name - which driver register the vmod
 *
 *  Returns:
 *      struct vpu_dev_s *
 *
 *      Example:
 *      lcd_vpu_dev = vpu_dev_register(VPU_VENCL, "lcd");
 *
 */
struct vpu_dev_s *vpu_dev_register(unsigned int vmod, char *owner_name)
{
	struct vpu_dev_s *temp_dev;
	int ret;

	if (vpu_chip_valid_check())
		return NULL;

	if (vpu_dev_num >= VPU_DEV_MAX) {
		VPUERR("%s: no space for vpu_dev\n", __func__);
		return NULL;
	}

	if (!owner_name) {
		VPUERR("%s: owner_name is null\n", __func__);
		return NULL;
	}

	if (vmod >= VPU_MAX) {
		VPUERR("%s: invalid vmod %d\n", __func__, vmod);
		return NULL;
	}

	temp_dev = vpu_dev_get(vmod, owner_name);
	if (temp_dev) {
		VPUPR("%s: vpu_dev %d in %s is already registered\n",
		      __func__, vmod, owner_name);
		return temp_dev;
	}

	mutex_lock(&vpu_dev_mutex);

	temp_dev = kzalloc(sizeof(*temp_dev), GFP_KERNEL);
	if (!temp_dev) {
		VPUERR("%s: failed\n", __func__);
		return NULL;
	}

	if (vpu_conf.data->mempd_get)
		ret = vpu_conf.data->mempd_get(vmod);
	else
		ret = 0;

	if (ret == 0)
		temp_dev->mem_pd_state = 0;
	else
		temp_dev->mem_pd_state = 1;
	temp_dev->dev_id = vmod;
	strncpy(temp_dev->owner_name, owner_name, 30 - 1);
	temp_dev->index = vpu_dev_num;
	vpu_dev_local[vpu_dev_num] = temp_dev;
	if (vpu_debug_print_flag) {
		VPUPR("%s: dev_id=%d, owner_name=%s OK\n",
		      __func__, vmod, owner_name);
	}
	vpu_dev_num++;

	mutex_unlock(&vpu_dev_mutex);

	return temp_dev;
}
EXPORT_SYMBOL(vpu_dev_register);

/*
 *  Function: vpu_dev_unregister
 *      Unregister vpu_dev struct
 *
 *      Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Returns:
 *      int, 0 for success, -1 for failed
 *
 *      Example:
 *      ret = vpu_dev_unregister(lcd_vpu_dev);
 *
 */
int vpu_dev_unregister(struct vpu_dev_s *vpu_dev)
{
	int i, n;

	if (vpu_chip_valid_check())
		return -1;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return -1;
	}

	mutex_lock(&vpu_dev_mutex);

	n = vpu_dev->index;
	if (n >= vpu_dev_num) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return -1;
	}
	if (vpu_dev_num == 0) {
		VPUERR("%s: vpu_dev_num is zero\n", __func__);
		return -1;
	}
	if (vpu_debug_print_flag) {
		VPUPR("%s: dev_id=%d, owner_name=%s\n",
		      __func__, vpu_dev->dev_id, vpu_dev->owner_name);
	}
	kfree(vpu_dev_local[n]);
	vpu_dev_local[n] = NULL;

	for (i = n; i < vpu_dev_num; i++) {
		if (i == (vpu_dev_num - 1))
			vpu_dev_local[i] = NULL;
		else
			vpu_dev_local[i] = vpu_dev_local[i + 1];
	}
	vpu_dev_num--;

	mutex_unlock(&vpu_dev_mutex);

	return 0;
}
EXPORT_SYMBOL(vpu_dev_unregister);

/*
 *  Function: vpu_dev_clk_get
 *      Get vpu clk holding frequency with vpu_dev
 *
 *      Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Returns:
 *      unsigned int, vpu clk frequency unit in Hz
 *
 *      Example:
 *      video_clk = vpu_dev_clk_get(lcd_vpu_dev);
 *
 */
unsigned int vpu_dev_clk_get(struct vpu_dev_s *vpu_dev)
{
	unsigned int vclk;

	if (vpu_chip_valid_check())
		return 0;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return 0;
	}

	mutex_lock(&vpu_dev_mutex);
	vclk = vpu_vmod_clk_get(vpu_dev->dev_id);
	mutex_unlock(&vpu_dev_mutex);

	return vclk;
}
EXPORT_SYMBOL(vpu_dev_clk_get);

/*
 *  Function: vpu_dev_clk_request
 *      Request a new vpu clk holding frequency with vpu_dev,
 *      Will change vpu clk if the max level in all vmod vpu clk holdings
 *      is unequal to current vpu clk level
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *      vclk - unsigned int, vpu clk frequency unit in Hz
 *
 *  Returns:
 *      int, 0 for success, -1 for failed
 *
 *  Example:
 *      ret = vpu_dev_clk_request(lcd_vpu_dev, 148500000);
 *
 */
int vpu_dev_clk_request(struct vpu_dev_s *vpu_dev, unsigned int vclk)
{
	int ret = 0;

	if (vpu_chip_valid_check())
		return -1;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return -1;
	}

	mutex_lock(&vpu_dev_mutex);
	ret = vpu_vmod_clk_request(vclk, vpu_dev->dev_id);
	mutex_unlock(&vpu_dev_mutex);

	return ret;
}
EXPORT_SYMBOL(vpu_dev_clk_request);

/*
 *  Function: vpu_dev_clk_release
 *      Release vpu clk holding frequency to 0 with vpu_dev
 *      Will change vpu clk if the max level in all vmod vpu clk holdings
 *      is unequal to current vpu clk level
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Returns:
 *      int, 0 for success, -1 for failed
 *
 *  Example:
 *      ret = vpu_dev_clk_release(VPU_VENCP);
 *
 */
int vpu_dev_clk_release(struct vpu_dev_s *vpu_dev)
{
	int ret = 0;

	if (vpu_chip_valid_check())
		return -1;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return -1;
	}

	mutex_lock(&vpu_dev_mutex);
	ret = vpu_vmod_clk_release(vpu_dev->dev_id);
	mutex_unlock(&vpu_dev_mutex);

	return ret;
}
EXPORT_SYMBOL(vpu_dev_clk_release);

/*
 *  Function: vpu_support_overclk
 *      get whether hardware support vpu overclock
 *
 *  Returns:
 *      int, 0 don't support overclk, 1 support overclk
 *
 *  Example:
 *      ret = vpu_support_overclk();
 *
 */
#define EFUSE_CALI_SUBITEM_VPU_MAXFREQ   0x12C

static void set_vpu_overclk(void)
{
	int vpu_max_freq;

	if (vpu_conf.data->chip_type == VPU_CHIP_T6X) {
		vpu_max_freq = efuse_amlogic_cali_item_read(EFUSE_CALI_SUBITEM_VPU_MAXFREQ);
		VPUPR("%s vpu support max freq: %d\n", __func__, vpu_max_freq);
		if (vpu_max_freq == 170)
			vpu_conf.vpu_overclock = 1;
		else if (vpu_max_freq == 180)
			vpu_conf.vpu_overclock = 2;
		else
			vpu_conf.vpu_overclock = 0;
	}
}

int vpu_support_overclk(void)
{
	return vpu_conf.vpu_overclock;
}
EXPORT_SYMBOL(vpu_support_overclk);

/*
 *  Function: vpu_dev_mem_power_on
 *      switch vpu memory power down by vpu_dev
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Example:
 *      vpu_dev_mem_power_on(lcd_vpu_dev);
 *
 */
void vpu_dev_mem_power_on(struct vpu_dev_s *vpu_dev)
{
	unsigned long flags = 0;
	int ret;

	if (vpu_chip_valid_check())
		return;

	if (!vpu_dev) {
		if (vpu_debug_print_flag)
			VPUERR("%s: vpu_dev is null\n", __func__);
		return;
	}
	if (!vpu_conf.data->mempd_switch) {
		if (vpu_debug_print_flag)
			VPUPR("switch_vpu_mem_pd: no mempd_switch\n");
		return;
	}

	if (vpu_dev->dev_id >= VPU_MOD_MAX) {
		if (vpu_debug_print_flag)
			VPUERR("%s: invalid vpu mod: %d\n", __func__, vpu_dev->dev_id);
		return;
	}

	spin_lock_irqsave(&vpu_mem_lock, flags);
	ret = vpu_conf.data->mempd_switch(vpu_dev->dev_id, VPU_MEM_POWER_ON);
	spin_unlock_irqrestore(&vpu_mem_lock, flags);
	if (ret) {
		if (vpu_debug_print_flag)
			VPUPR("%s: unsupport vpu mod: %d\n", __func__, vpu_dev->dev_id);
	}

	if (vpu_debug_print_flag) {
		VPUPR("%s: %s in %s\n",
		      __func__,
		      vpu_mod_table[vpu_dev->dev_id],
		      vpu_dev->owner_name);
		dump_stack();
	}
}
EXPORT_SYMBOL(vpu_dev_mem_power_on);

/*
 *  Function: vpu_dev_mem_power_down
 *      switch vpu memory power down by vpu_dev
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Example:
 *      vpu_dev_mem_power_down(lcd_vpu_dev);
 *
 */
void vpu_dev_mem_power_down(struct vpu_dev_s *vpu_dev)
{
	unsigned long flags = 0;
	int ret;

	if (vpu_chip_valid_check())
		return;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return;
	}
	if (!vpu_conf.data->mempd_switch) {
		if (vpu_debug_print_flag)
			VPUPR("switch_vpu_mem_pd: no mempd_switch\n");
		return;
	}

	if (vpu_dev->dev_id >= VPU_MOD_MAX) {
		if (vpu_debug_print_flag)
			VPUERR("%s: invalid vpu mod: %d\n", __func__, vpu_dev->dev_id);
		return;
	}

	spin_lock_irqsave(&vpu_mem_lock, flags);
	ret = vpu_conf.data->mempd_switch(vpu_dev->dev_id, VPU_MEM_POWER_DOWN);
	spin_unlock_irqrestore(&vpu_mem_lock, flags);
	if (ret) {
		if (vpu_debug_print_flag)
			VPUPR("%s: unsupport vpu mod: %d\n", __func__, vpu_dev->dev_id);
	}

	if (vpu_debug_print_flag) {
		VPUPR("%s: %s in %s\n",
		      __func__,
		      vpu_mod_table[vpu_dev->dev_id],
		      vpu_dev->owner_name);
		dump_stack();
	}
}
EXPORT_SYMBOL(vpu_dev_mem_power_down);

/*
 *  Function: vpu_dev_mem_pd_get
 *      switch vpu memory power down by vpu_dev
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Returns:
 *      int, 0 for power on, 1 for power down, -1 for error
 *
 *  Example:
 *      ret = vpu_dev_mem_pd_get(lcd_vpu_dev);
 *
 */
int vpu_dev_mem_pd_get(struct vpu_dev_s *vpu_dev)
{
	int ret;

	ret = vpu_chip_valid_check();
	if (ret)
		return -1;
	if (!vpu_conf.data->mempd_get) {
		if (vpu_debug_print_flag)
			VPUPR("%s: no mempd_get\n", __func__);
		return -1;
	}

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return 0;
	}

	mutex_lock(&vpu_dev_mutex);
	ret = vpu_conf.data->mempd_get(vpu_dev->dev_id);
	mutex_unlock(&vpu_dev_mutex);

	return ret;
}
EXPORT_SYMBOL(vpu_dev_mem_pd_get);

/*
 *  Function: vpu_dev_clk_gate_on
 *      switch vpu clk gate by vpu_dev
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Example:
 *      vpu_dev_clk_gate_on(lcd_vpu_dev);
 *
 */
void vpu_dev_clk_gate_on(struct vpu_dev_s *vpu_dev)
{
	unsigned long flags = 0;
	int ret;

	if (vpu_chip_valid_check())
		return;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return;
	}

	if (vpu_dev->dev_id >= VPU_MAX) {
		if (vpu_debug_print_flag)
			VPUERR("%s: invalid vpu mod: %d\n", __func__, vpu_dev->dev_id);
		return;
	}

	spin_lock_irqsave(&vpu_clk_gate_lock, flags);
	ret = vpu_vmod_clk_gate_switch(vpu_dev->dev_id, VPU_CLK_GATE_ON);
	spin_unlock_irqrestore(&vpu_clk_gate_lock, flags);
	if (ret) {
		if (vpu_debug_print_flag)
			VPUPR("%s: unsupport vpu mod: %d\n", __func__, vpu_dev->dev_id);
	}

	if (vpu_debug_print_flag) {
		VPUPR("%s: %s in %s\n",
		      __func__,
		      vpu_mod_table[vpu_dev->dev_id],
		      vpu_dev->owner_name);
		dump_stack();
	}
}
EXPORT_SYMBOL(vpu_dev_clk_gate_on);

/*
 *  Function: vpu_dev_clk_gate_off
 *      switch vpu clk gate by vpu_dev
 *
 *  Parameters:
 *      vpu_dev - struct vpu_dev_s *, must be registered
 *
 *  Example:
 *      vpu_dev_clk_gate_off(lcd_vpu_dev);
 *
 */
void vpu_dev_clk_gate_off(struct vpu_dev_s *vpu_dev)
{
	unsigned long flags = 0;
	int ret;

	if (vpu_chip_valid_check())
		return;

	if (!vpu_dev) {
		VPUERR("%s: vpu_dev is null\n", __func__);
		return;
	}

	if (vpu_dev->dev_id >= VPU_MAX) {
		if (vpu_debug_print_flag)
			VPUERR("%s: invalid vpu mod: %d\n", __func__, vpu_dev->dev_id);
		return;
	}

	spin_lock_irqsave(&vpu_clk_gate_lock, flags);
	ret = vpu_vmod_clk_gate_switch(vpu_dev->dev_id, VPU_CLK_GATE_OFF);
	spin_unlock_irqrestore(&vpu_clk_gate_lock, flags);
	if (ret) {
		if (vpu_debug_print_flag)
			VPUPR("%s: unsupport vpu mod: %d\n", __func__, vpu_dev->dev_id);
	}

	if (vpu_debug_print_flag) {
		VPUPR("%s: %s in %s\n",
		      __func__,
		      vpu_mod_table[vpu_dev->dev_id],
		      vpu_dev->owner_name);
		dump_stack();
	}
}
EXPORT_SYMBOL(vpu_dev_clk_gate_off);

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
/* *********************************************** */

/* *********************************************** */
/* VPU sysfs function */
/* *********************************************** */
static const char *vpu_usage_str = {
"Usage:\n"
"	echo w <reg> <data> > /sys/class/vpu/reg ; write data to vcbus reg\n"
"	echo r <reg> > /sys/class/vpu/reg ; read vcbus reg\n"
"	echo d <reg> <num> > /sys/class/vpu/reg ; dump vcbus regs\n"
"\n"
"	echo r > /sys/class/vpu/mem ; read vpu memory power down status\n"
"	echo w <vmod> <flag> > /sys/class/vpu/mem ; write vpu memory power down\n"
"	<flag>: 0=power up, 1=power down\n"
"\n"
"	echo r > /sys/class/vpu/gate ; read vpu clk gate status\n"
"	echo w <vmod> <flag> > /sys/class/vpu/gate ; write vpu clk gate\n"
"	<flag>: 0=gate off, 1=gate on\n"
"\n"
"	echo dump > /sys/class/vpu/dev ; dump vpu_dev information\n"
"\n"
"	echo 1 > /sys/class/vpu/test ; run vcbus access test\n"
"\n"
"	echo get > /sys/class/vpu/clk ; print current vpu clk\n"
"	echo set <vclk> > /sys/class/vpu/clk ; force to set vpu clk\n"
"	echo dump [vmod] > /sys/class/vpu/clk ; dump vpu clk by vmod, [vmod] is unnecessary\n"
"	echo request <vclk> <vmod> > /sys/class/vpu/clk ; request vpu clk holding by vmod\n"
"	echo release <vmod> > /sys/class/vpu/clk ; release vpu clk holding by vmod\n"
"\n"
"	request & release will change vpu clk if the max level in all vmod vpu clk holdings is unequal to current vpu clk level.\n"
"	vclk both support level(1~10) and frequency value (unit in Hz).\n"
"	vclk level & frequency:\n"
"		0: 25M     1: 100M    2: 167M    3: 200M\n"
"		4: 250M    5: 333M    6: 400M    7: 500M\n"
"		8: 667M    9: 800M    10: 744M   11:768M\n"
"		12:912M    13:960M    14: 850M   15:772M\n"
"\n"
"	echo <0|1> > /sys/class/vpu/print ; set debug print flag\n"
};

static ssize_t vpu_debug_help(const struct class *class,
			      const struct class_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%s\n", vpu_usage_str);
}

static ssize_t vpu_clk_debug(const struct class *class, const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	unsigned int ret = 0;
	unsigned int tmp[2], n;

	switch (buf[0]) {
	case 'g': /* get */
		VPUPR("get current clk: %uHz(0x%08x)\n",
		      vpu_clk_get(),
		      (vpu_clk_read(vpu_conf.data->vpu_clk_reg)));
		break;
	case 's': /* set */
		tmp[0] = 4;
		ret = sscanf(buf, "set %u", &tmp[0]);
		if (ret == 1) {
			if (tmp[0] > 100)
				VPUPR("set clk frequency: %uHz\n", tmp[0]);
			else
				VPUPR("set clk level: %u\n", tmp[0]);
			mutex_lock(&vpu_clk_mutex);
			set_vpu_clk(tmp[0]);
			mutex_unlock(&vpu_clk_mutex);
		} else {
			VPUERR("invalid parameters\n");
		}
		break;
	case 'r':
		if (buf[2] == 'q') { /* request */
			tmp[0] = 0;
			tmp[1] = VPU_MOD_MAX;
			ret = sscanf(buf, "request %u %u", &tmp[0], &tmp[1]);
			if (ret == 2)
				vpu_vmod_clk_request(tmp[0], tmp[1]);
			else
				VPUERR("invalid parameters\n");
		} else if (buf[2] == 'l') { /* release */
			tmp[0] = VPU_MOD_MAX;
			ret = sscanf(buf, "release %u", &tmp[0]);
			if (ret == 1)
				vpu_vmod_clk_release(tmp[0]);
			else
				VPUERR("invalid parameters\n");
		}
		break;
	case 'd':
		if (!vpu_conf.clk_vmod) {
			VPUERR("clk_vmod is null\n");
			return count;
		}
		tmp[0] = VPU_MOD_MAX;
		ret = sscanf(buf, "dump %u", &tmp[0]);
		if (ret == 1) {
			tmp[0] = (tmp[0] >= VPU_MOD_MAX) ? VPU_MOD_MAX : tmp[0];
			VPUPR("clk holdings:\n");
			pr_info("%s:  %uHz(%u)\n", vpu_mod_table[tmp[0]],
				vpu_conf.data->clk_table[vpu_conf.clk_vmod[tmp[0]]].freq,
				vpu_conf.clk_vmod[tmp[0]]);
		} else {
			n = get_vpu_clk_level_max_vmod();
			VPUPR("clk max holdings: %uHz(%u)\n",
			      vpu_conf.data->clk_table[n].freq, n);
		}
		break;
	default:
		VPUERR("invalid debug command\n");
		break;
	}

	return count;
}

static int parse_para(const char *para, int para_num, int *result)
{
	char *token = NULL;
	char *params, *params_base;
	int *out = result;
	int len = 0, count = 0;
	int res = 0;
	int ret = 0;

	if (!para)
		return 0;

	params = kstrdup(para, GFP_KERNEL);
	params_base = params;
	token = params;
	if (!token)
		return 0;
	len = strlen(token);
	do {
		token = strsep(&params, " ");
		while (token && (isspace(*token) ||
				 !isgraph(*token)) && len) {
			token++;
			len--;
		}
		if (len == 0 || !token)
			break;
		ret = kstrtoint(token, 0, &res);
		if (ret < 0)
			break;
		len = strlen(token);
		*out++ = res;
		count++;
	} while ((token) && (count < para_num) && (len > 0));

	kfree(params_base);
	return count;
}

static ssize_t vpu_mem_debug(const struct class *class, const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	unsigned long flags = 0;
	unsigned int tmp[2], val;
	unsigned int _reg[VPU_MEM_PD_REG_CNT];
	int ret = 0, i;

	for (i = 0; i < VPU_MEM_PD_REG_CNT; i++)
		_reg[i] = vpu_conf.data->mem_pd_reg[i];
	switch (buf[0]) {
	case 'r':
		if (vpu_conf.data->mem_pd_reg_flag) {
			for (i = 0; i < VPU_MEM_PD_REG_CNT; i++) {
				if (_reg[i] >= VPU_REG_END)
					break;
				VPUPR("mem_pd 0x%02x: 0x%08x\n",
				      _reg[i], vpu_pwrctrl_read(_reg[i]));
			}
		} else {
			for (i = 0; i < VPU_MEM_PD_REG_CNT; i++) {
				if (_reg[i] >= VPU_REG_END)
					break;
				VPUPR("mem_pd 0x%02x: 0x%08x\n",
				      _reg[i], vpu_clk_read(_reg[i]));
			}
		}
		break;
	case 'w':
		ret = sscanf(buf, "w %u %u", &tmp[0], &tmp[1]);
		if (ret == 2) {
			tmp[0] = (tmp[0] > VPU_MOD_MAX) ? VPU_MOD_MAX : tmp[0];
			tmp[1] = (tmp[1] == VPU_MEM_POWER_ON) ? 0 : 1;
			VPUPR("switch_vpu_mem_pd: %s %s\n",
			      vpu_mod_table[tmp[0]],
			      (tmp[1] ? "DOWN" : "ON"));
			if (!vpu_conf.data->mempd_switch) {
				VPUPR("switch_vpu_mem_pd: no mempd_switch\n");
				return count;
			}
			if (tmp[0] >= VPU_MOD_MAX) {
				VPUERR("invalid vpu mod: %d\n", tmp[0]);
				return count;
			}
			spin_lock_irqsave(&vpu_mem_lock, flags);
			ret = vpu_conf.data->mempd_switch(tmp[0], tmp[1]);
			spin_unlock_irqrestore(&vpu_mem_lock, flags);
			if (ret)
				VPUPR("unsupport vpu mod: %d\n", tmp[0]);
		} else {
			VPUERR("invalid parameters\n");
		}
		break;
	case 'i':
		VPUPR("vpu modules:\n");
		if (!vpu_conf.data->mempd_get) {
			VPUPR("%s: no mempd_get\n", __func__);
			return count;
		}
		for (i = 0; i < VPU_MOD_MAX; i++) {
			val = vpu_conf.data->mempd_get(i);
			pr_info("  [%02d] %s    %s(%d)\n",
				i, vpu_mod_table[i],
				(val == VPU_MEM_POWER_ON) ? "ON" : "OFF",
				val);
		}
		break;
	default:
		VPUERR("invalid mem_pd command\n");
		break;
	}

	return count;
}

static ssize_t vpu_clk_gate_debug(const struct class *class,
				  const struct class_attribute *attr,
				  const char *buf, size_t count)
{
	unsigned long flags = 0;
	unsigned int tmp[2];
	unsigned int _reg = 0;
	struct vpu_ctrl_s *table;
	int i = 0, ret = 0;

	switch (buf[0]) {
	case 'r':
		table = vpu_conf.data->clk_gate_table;
		if (!table)
			return count;
		while (1) {
			if (table[i].vmod >= VPU_MAX)
				break;
			if (table[i].reg == _reg) {
				i++;
				continue;
			}
			_reg = table[i].reg;
			pr_info("VPU_CLK_GATE: 0x%04x = 0x%08x\n",
				_reg, vpu_vcbus_read(_reg));
			i++;
		}
		break;
	case 'w':
		ret = sscanf(buf, "w %u %u", &tmp[0], &tmp[1]);
		if (ret == 2) {
			tmp[0] = (tmp[0] >= VPU_MAX) ? VPU_MAX : tmp[0];
			tmp[1] = (tmp[1] == VPU_CLK_GATE_ON) ? 1 : 0;
			VPUPR("switch_vpu_clk_gate: %s %s\n",
			      vpu_mod_table[tmp[0]], (tmp[1] ? "ON" : "OFF"));
			if (tmp[0] >= VPU_MAX) {
				VPUERR("invalid vpu mod: %d\n", tmp[0]);
				return count;
			}
			spin_lock_irqsave(&vpu_clk_gate_lock, flags);
			ret = vpu_vmod_clk_gate_switch(tmp[0], tmp[1]);
			spin_unlock_irqrestore(&vpu_clk_gate_lock, flags);
			if (ret)
				VPUPR("unsupport vpu mod: %d\n", tmp[0]);
		} else {
			VPUERR("invalid parameters\n");
		}
		break;
	default:
		VPUERR("invalid clk_gate command\n");
		break;
	}

	return count;
}

static ssize_t vpu_dev_debug(const struct class *class, const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	int i;

	switch (buf[0]) {
	case 'd':
		if (vpu_dev_num == 0) {
			VPUERR("no vpu_dev\n");
			return count;
		}
		VPUPR("vpu_dev information:\n");
		for (i = 0; i < vpu_dev_num; i++) {
			if (!vpu_dev_local[i])
				continue;
			pr_info("index %d:\n"
				"    owner_name        %s\n"
				"    dev_id            %d\n"
				"    mem_pd_state      %d\n"
				"    clk_gate_state    %d\n",
				vpu_dev_local[i]->index,
				vpu_dev_local[i]->owner_name,
				vpu_dev_local[i]->dev_id,
				vpu_dev_local[i]->mem_pd_state,
				vpu_dev_local[i]->clk_gate_state);
		}
		break;
	default:
		VPUERR("invalid command\n");
		break;
	}
	return count;
}

static ssize_t vpu_arb_info_show(const struct class *class,
				    const struct class_attribute *attr, char *buf)
{
	if (vpu_conf.data->vpu_arb_type == ARB_RD012_WR01)
		return sprintf(buf, "3 READ PORT(0/1/2) 2 WRITE PORT(0/1)\n");
	else if (vpu_conf.data->vpu_arb_type == ARB_RD01_WR01)
		return sprintf(buf, "2 READ PORT(0/1) 2 WRITE PORT(0/1)\n");
	else if (vpu_conf.data->vpu_arb_type == ARB_RD0123_WR012)
		return sprintf(buf, "4 READ PORT(0/1/2/3) 3 WRITE PORT(0/1/2)\n");
	else if (vpu_conf.data->vpu_arb_type == ARB_RD02_WR02)
		return sprintf(buf, "2 READ PORT(0/2) 2 WRITE PORT(0/2)\n");
	return sprintf(buf, "chip don't support arb driver\n");
}

static ssize_t vpu_arb_info_debug(const struct class *class, const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	int ret = 0;

	vpu_print_level = 1;
	if (strncmp(buf, "rdarb0_2", strlen("rdarb0")) == 0)
		ret = 0;
	else if (strncmp(buf, "rdarb1", strlen("rdarb1")) == 0)
		ret = 1;
	else if (strncmp(buf, "rdarb2", strlen("rdarb2")) == 0)
		ret = 2;
	else if (strncmp(buf, "rdarb3", strlen("rdarb3")) == 0)
		ret = 3;
	else if (strncmp(buf, "wrarb0", strlen("wrarb0")) == 0)
		ret = 4;
	else if (strncmp(buf, "wrarb1", strlen("wrarb1")) == 0)
		ret = 5;
	else if (strncmp(buf, "wrarb2", strlen("wrarb2")) == 0)
		ret = 6;
	else
		ret = -1;
	switch (ret) {
	case 0:
		get_module_info_by_port(VPU_READ0);
		break;
	case 1:
		get_module_info_by_port(VPU_READ1);
		break;
	case 2:
		get_module_info_by_port(VPU_READ2);
		break;
	case 3:
		get_module_info_by_port(VPU_READ3);
		break;
	case 4:
		get_module_info_by_port(VPU_WRITE0);
		break;
	case 5:
		get_module_info_by_port(VPU_WRITE1);
		break;
	case 6:
		get_module_info_by_port(VPU_WRITE2);
		break;
	default:
		break;
	}
	vpu_print_level = 0;
	return count;
}

static ssize_t vpu_arb_bind_debug(const struct class *class, const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	int ret = 0;

	vpu_print_level = 1;
	if (strncmp(buf, "rdarb0_2", strlen("rdarb0")) == 0)
		ret = 0;
	else if (strncmp(buf, "rdarb1", strlen("rdarb1")) == 0)
		ret = 1;
	else if (strncmp(buf, "rdarb2", strlen("rdarb2")) == 0)
		ret = 2;
	else if (strncmp(buf, "rdarb3", strlen("rdarb3")) == 0)
		ret = 3;
	else if (strncmp(buf, "wrarb0", strlen("wrarb0")) == 0)
		ret = 4;
	else if (strncmp(buf, "wrarb1", strlen("wrarb1")) == 0)
		ret = 5;
	else if (strncmp(buf, "wrarb2", strlen("wrarb2")) == 0)
		ret = 6;
	else
		ret = -1;
	switch (ret) {
	case 0:
		get_module_bind_info_by_port(VPU_READ0);
		break;
	case 1:
		get_module_bind_info_by_port(VPU_READ1);
		break;
	case 2:
		get_module_bind_info_by_port(VPU_READ2);
		break;
	case 3:
		get_module_bind_info_by_port(VPU_READ3);
		break;
	case 4:
		get_module_bind_info_by_port(VPU_WRITE0);
		break;
	case 5:
		get_module_bind_info_by_port(VPU_WRITE1);
		break;
	case 6:
		get_module_bind_info_by_port(VPU_WRITE2);
		break;
	default:
		break;
	}
	vpu_print_level = 0;
	return count;
}

static ssize_t vpu_urgent_debug(const struct class *class, const struct class_attribute *attr,
			     const char *buf, size_t count)
{
	int ret = 0;

	vpu_print_level = 2;
	if (strncmp(buf, "rdarb0_2", strlen("rdarb0_2")) == 0)
		ret = 1;
	else if (strncmp(buf, "rdarb1", strlen("rdarb1")) == 0)
		ret = 2;
	else if  (strncmp(buf, "wrarb0", strlen("wrarb0")) == 0)
		ret = 3;
	else if (strncmp(buf, "wrarb1", strlen("wrarb1")) == 0)
		ret = 4;
	switch (ret) {
	case 1:
		get_urgent_info_by_port(VPU_READ0);
		break;
	case 2:
		get_urgent_info_by_port(VPU_READ1);
		break;
	case 3:
		get_urgent_info_by_port(VPU_WRITE0);
		break;
	case 4:
		get_urgent_info_by_port(VPU_WRITE1);
		break;
	default:
		break;
	}
	vpu_print_level = 0;
	return count;
}

static void vcbus_test(void)
{
	unsigned int *test_table;
	unsigned int val, temp;
	int i, j;

	if (!vpu_conf.data->test_reg_table) {
		VPUERR("%s: no test_reg_table\n", __func__);
		return;
	}
	test_table = vpu_conf.data->test_reg_table;

	VPUPR("vcbus test:\n");
	for (i = 0; i < VCBUS_REG_CNT_MAX; i++) {
		for (j = 0; j < 24; j++) {
			val = vpu_vcbus_read(test_table[i]);
			pr_info("%02d read 0x%04x=0x%08x\n",
				j, test_table[i], val);
		}
		pr_info("\n");
	}
	temp = 0x5a5a5a5a;
	for (i = 0; i < VCBUS_REG_CNT_MAX; i++) {
		vpu_vcbus_write(test_table[i], temp);
		val = vpu_vcbus_read(test_table[i]);
		pr_info("write 0x%04x=0x%08x, readback: 0x%08x\n",
			test_table[i], temp, val);
	}
	for (i = 0; i < VCBUS_REG_CNT_MAX; i++) {
		for (j = 0; j < 24; j++) {
			val = vpu_vcbus_read(test_table[i]);
			pr_info("%02d read 0x%04x=0x%08x\n",
				j, test_table[i], val);
		}
		pr_info("\n");
	}
}

static ssize_t vpu_test_debug(const struct class *class, const struct class_attribute *attr,
			      const char *buf, size_t count)
{
	vcbus_test();

	return count;
}

static ssize_t vpu_debug_print_show(const struct class *class,
				    const struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "vpu debug print: %d\n",
		vpu_debug_print_flag);
}

static ssize_t vpu_debug_print_store(const struct class *class,
				     const struct class_attribute *attr,
				     const char *buf, size_t count)
{
	unsigned int ret;

	ret = kstrtoint(buf, 10, &vpu_debug_print_flag);
	pr_info("set vpu debug_print_flag: %d\n", vpu_debug_print_flag);

	return count;
}

static ssize_t vpu_overclock_show(const struct class *class,
				  const struct class_attribute *attr, char *buf)
{
	return sprintf(buf, "vpu overclock: %d\n",
		vpu_conf.vpu_overclock);
}

static ssize_t vpu_arb_bind_store(const struct class *class,
				     const struct class_attribute *attr,
				     const char *buf, size_t count)
{
	int parsed[3];

	vpu_print_level = 1;
	if (likely(parse_para(buf, 3, parsed) == 3)) {
		if (parsed[0] == 1)
			vpu_rdarb0_2_bind_l1(parsed[1], parsed[2]);
		else if (parsed[0] == 2)
			vpu_rdarb0_2_bind_l2(parsed[1], parsed[2]);
		else
			VPUERR("level set error 1:level1 bind; 2:level2 bind\n");
	} else {
		VPUPR("set arb_bind parameters error\n");
	}
	vpu_print_level = 0;
	return count;
}

static ssize_t vpu_super_urgent_show(const struct class *class,
				    const struct class_attribute *attr, char *buf)
{
	ssize_t len;

	len = show_super_urgent_status(buf);
	return len;
}

static ssize_t vpu_super_urgent_store(const struct class *class,
				     const struct class_attribute *attr,
				     const char *buf, size_t count)
{
	int parsed[3];

	vpu_print_level = 2;
	if (likely(parse_para(buf, 3, parsed) == 3))
		super_urgent_set(parsed[0], parsed[1], parsed[2]);
	vpu_print_level = 0;
	return count;
}

static ssize_t vpu_urgent_store(const struct class *class,
				     const struct class_attribute *attr,
				     const char *buf, size_t count)
{
	int parsed[2];

	vpu_print_level = 2;
	if (likely(parse_para(buf, 2, parsed) == 2))
		vpu_urgent_set(parsed[0], parsed[1]);
	else
		VPUPR("set arb_bind parameters error\n");
	vpu_print_level = 0;
	return count;
}

static ssize_t vpu_debug_info(const struct class *class,
			      const struct class_attribute *attr, char *buf)
{
	unsigned int _reg[VPU_MEM_PD_REG_CNT];
	unsigned int level_max, clk;
	ssize_t len = 0;
	int ret;
	int i;

	ret = vpu_chip_valid_check();
	if (ret) {
		len = snprintf(buf, PAGE_SIZE, "vpu invalid\n");
		return len;
	}

	clk = vpu_clk_get();
	level_max = vpu_conf.data->clk_level_max - 1;

	len = snprintf(buf, PAGE_SIZE, "driver version: %s(%d-%s)\n",
		      VPU_VERSION,
		      vpu_conf.data->chip_type,
		      vpu_conf.data->chip_name);
	len += snprintf(buf + len, PAGE_SIZE - len, "actual clk:     %dHz\n"
		       "clk_level:      %d(%dHz)\n"
		       "clk_level dft:  %d(%dHz)\n"
		       "clk_level max:  %d(%dHz)\n\n",
		       clk,
		       vpu_conf.clk_level,
		       vpu_conf.data->clk_table[vpu_conf.clk_level].freq,
		       vpu_conf.data->clk_level_dft,
		       vpu_conf.data->clk_table[vpu_conf.data->clk_level_dft].freq,
		       level_max, vpu_conf.data->clk_table[level_max].freq);

	for (i = 0; i < VPU_MEM_PD_REG_CNT; i++)
		_reg[i] = vpu_conf.data->mem_pd_reg[i];
	len += snprintf(buf + len, PAGE_SIZE - len, "mem_pd:\n");
	if (vpu_conf.data->mem_pd_reg_flag) {
		for (i = 0; i < VPU_MEM_PD_REG_CNT; i++) {
			if (_reg[i] >= VPU_REG_END)
				break;
			len += snprintf(buf + len, PAGE_SIZE - len, "  0x%02x:      0x%08x\n",
				       _reg[i], vpu_pwrctrl_read(_reg[i]));
		}
	} else {
		for (i = 0; i < VPU_MEM_PD_REG_CNT; i++) {
			if (_reg[i] >= VPU_REG_END)
				break;
			len += snprintf(buf + len, PAGE_SIZE - len, "  0x%02x:      0x%08x\n",
				       _reg[i], vpu_clk_read(_reg[i]));
		}
	}

	len += snprintf(buf + len, PAGE_SIZE - len, "  0x%02x:      0x%08x\n",
			PWRCTRL_PWR_ACK0, vpu_pwrctrl_read(PWRCTRL_PWR_ACK0));
	len += snprintf(buf + len, PAGE_SIZE - len, "  0x%02x:      0x%08x\n",
			PWRCTRL_PWR_OFF0, vpu_pwrctrl_read(PWRCTRL_PWR_OFF0));
	len += snprintf(buf + len, PAGE_SIZE - len, "  0x%02x:      0x%08x\n",
			PWRCTRL_ISO_EN0, vpu_pwrctrl_read(PWRCTRL_ISO_EN0));
	len += snprintf(buf + len, PAGE_SIZE - len, "  0x%02x:      0x%08x\n",
			PWRCTRL_FOCRST0, vpu_pwrctrl_read(PWRCTRL_FOCRST0));

#ifdef CONFIG_AMLOGIC_VPU_DYNAMIC_ADJ
	if (vpu_conf.clk_vmod) {
		len += snprintf(buf + len, PAGE_SIZE - len, "\nclk_vmod:\n");
		for (i = 0; i < VPU_MOD_MAX; i++) {
			len += snprintf(buf + len, PAGE_SIZE - len, "  %02d:    %dHz\n",
				       i, vpu_conf.clk_vmod[i]);
		}
	}
#endif
	len += snprintf(buf + len, PAGE_SIZE - len, "\n");

	return len;
}

static unsigned int vpu_reg_dbg_flag = 0xff;
static unsigned int vpu_reg_dbg_addr, vpu_reg_dbg_val, vpu_reg_dbg_mask, vpu_reg_dbg_cnt;
static ssize_t vpu_debug_reg_show(const struct class *class,
				    const struct class_attribute *attr, char *buf)
{
	unsigned int temp, i;
	ssize_t len = 0;

	if (vpu_reg_dbg_flag == 1) {//write mask
		len = sprintf(buf, "for_tool: write reg[0x%04x] mask:0x%08x, val:0x%08x, ",
			vpu_reg_dbg_addr, vpu_reg_dbg_mask, vpu_reg_dbg_val);
		temp = vpu_vcbus_read(vpu_reg_dbg_addr);
		len += sprintf(buf + len, "readback:0x%08x\n", temp);
		return len;
	}

	if (vpu_reg_dbg_flag == 2) {//write
		temp = vpu_vcbus_read(vpu_reg_dbg_addr);
		len = sprintf(buf, "for_tool: write reg[0x%04x] val:0x%08x, readback:0x%08x\n",
			vpu_reg_dbg_addr, vpu_reg_dbg_val, temp);
		return len;
	}

	if (vpu_reg_dbg_flag == 3) {//read
		temp = vpu_vcbus_read(vpu_reg_dbg_addr);
		len = sprintf(buf, "for_tool: read reg[0x%04x] = 0x%08x\n",
			vpu_reg_dbg_addr, temp);
		return len;
	}

	if (vpu_reg_dbg_flag == 4) {//dump
		len = sprintf(buf, "for_tool: dump reg:\n");
		for (i = 0; i < vpu_reg_dbg_cnt; i++) {
			temp = vpu_vcbus_read(vpu_reg_dbg_addr + i);
			len += sprintf(buf + len, "[0x%04x] = 0x%08x\n",
				vpu_reg_dbg_addr + i, temp);
		}
		return len;
	}

	if (vpu_reg_dbg_flag == 5) {//read cm
		len = sprintf(buf, "for_tool: read reg[0x%04x] = 0x%08x\n",
			vpu_reg_dbg_addr, vpu_reg_dbg_val);
		return len;
	}

	return sprintf(buf, "for_tool: none\n");
}

static ssize_t vpu_debug_reg_store(const struct class *class,
				   const struct class_attribute *attr,
				   const char *buf, size_t count)
{
	int ret = 0;
	unsigned int temp;
	int i;

	switch (buf[0]) {
	case 'w':
		if (buf[1] == 'm') { //wm: write mask
			ret = sscanf(buf, "wm %x %x %x",
				&vpu_reg_dbg_addr, &vpu_reg_dbg_mask, &vpu_reg_dbg_val);
			if (ret == 3) {
				vpu_reg_dbg_flag = 1;
				temp = vpu_vcbus_read(vpu_reg_dbg_addr);
				temp &= ~vpu_reg_dbg_mask;
				temp |= vpu_reg_dbg_val & vpu_reg_dbg_mask;
				vpu_vcbus_write(vpu_reg_dbg_addr, temp);
				pr_info("write vcbus[0x%04x]: (0x%08x & 0x%08x), readback:0x%08x\n",
					vpu_reg_dbg_addr, vpu_reg_dbg_mask, vpu_reg_dbg_val,
					vpu_vcbus_read(vpu_reg_dbg_addr));
			} else {
				vpu_reg_dbg_flag = 0xff;
				pr_info("invalid data\n");
				return -EINVAL;
			}
		} else {
			vpu_reg_dbg_flag = 2;
			ret = sscanf(buf, "w %x %x", &vpu_reg_dbg_addr, &vpu_reg_dbg_val);
			if (ret == 2) {
				vpu_vcbus_write(vpu_reg_dbg_addr, vpu_reg_dbg_val);
				pr_info("write vcbus[0x%04x]=0x%08x, readback 0x%08x\n",
					vpu_reg_dbg_addr, vpu_reg_dbg_val,
					vpu_vcbus_read(vpu_reg_dbg_addr));
			} else {
				vpu_reg_dbg_flag = 0xff;
				pr_info("invalid data\n");
				return -EINVAL;
			}
		}
		break;
	case 'r':
		if (buf[1] == 'c' && buf[2] == 'm') { //rcm: read cm reg
			ret = sscanf(buf, "rcm %x", &vpu_reg_dbg_addr);
			if (ret == 1) {
				vpu_reg_dbg_flag = 5;
				vpu_reg_dbg_val = vpu_vcbus_read(vpu_reg_dbg_addr);
				pr_info("read vcbus[0x%04x] = 0x%08x\n",
					vpu_reg_dbg_addr, vpu_reg_dbg_val);
			} else {
				vpu_reg_dbg_flag = 0xff;
				pr_info("invalid data\n");
				return -EINVAL;
			}
		} else {
			ret = sscanf(buf, "r %x", &vpu_reg_dbg_addr);
			if (ret == 1) {
				vpu_reg_dbg_flag = 3;
				pr_info("read vcbus[0x%04x] = 0x%08x\n",
					vpu_reg_dbg_addr, vpu_vcbus_read(vpu_reg_dbg_addr));
			} else {
				vpu_reg_dbg_flag = 0xff;
				pr_info("invalid data\n");
				return -EINVAL;
			}
		}
		break;
	case 'd':
		ret = sscanf(buf, "d %x %d", &vpu_reg_dbg_addr, &vpu_reg_dbg_cnt);
		if (ret == 2) {
			vpu_reg_dbg_flag = 4;
			pr_info("dump vcbus regs:\n");
			for (i = 0; i < vpu_reg_dbg_cnt; i++) {
				pr_info("[0x%04x] = 0x%08x\n",
					(vpu_reg_dbg_addr + i),
					vpu_vcbus_read(vpu_reg_dbg_addr + i));
			}
		} else {
			vpu_reg_dbg_flag = 0xff;
			pr_info("invalid data\n");
			return -EINVAL;
		}
		break;
	default:
		vpu_reg_dbg_flag = 0xff;
		pr_info("wrong command\n");
		break;
	}

	return count;
}

static struct class_attribute vpu_debug_class_attrs[] = {
	__ATTR(clk,         0644, NULL, vpu_clk_debug),
	__ATTR(mem,         0644, NULL, vpu_mem_debug),
	__ATTR(gate,        0644, NULL, vpu_clk_gate_debug),
	__ATTR(dev,         0644, NULL, vpu_dev_debug),
	__ATTR(test,        0644, NULL, vpu_test_debug),
	__ATTR(arb_info,    0644, vpu_arb_info_show, vpu_arb_info_debug),
	__ATTR(arb_bind,    0644, NULL, vpu_arb_bind_debug),
	__ATTR(urgent,      0644, NULL, vpu_urgent_debug),
	__ATTR(bind_set,    0644, NULL, vpu_arb_bind_store),
	__ATTR(urgent_set,  0644, NULL, vpu_urgent_store),
	__ATTR(print,       0644, vpu_debug_print_show, vpu_debug_print_store),
	__ATTR(reg,         0644, vpu_debug_reg_show, vpu_debug_reg_store),
	__ATTR(info,        0444, vpu_debug_info, NULL),
	__ATTR(super_urgent,   0644, vpu_super_urgent_show, vpu_super_urgent_store),
	__ATTR(sideband_en,    0644, vpu_sideband_show, vpu_sideband_store),
	__ATTR(sideband_level, 0644, vpu_sideband_level_show, vpu_sideband_level_store),
	__ATTR(sideband_block_device, 0644, vpu_sideband_block_device_show,
		vpu_sideband_block_device_store),
	__ATTR(overclock,   0444, vpu_overclock_show, NULL),
	__ATTR(help,        0444, vpu_debug_help, NULL),
};

static struct class *vpu_debug_class;
static int creat_vpu_debug_class(void)
{
	int i;

	vpu_debug_class = class_create("vpu");
	if (IS_ERR_OR_NULL(vpu_debug_class)) {
		VPUERR("create vpu_debug_class failed\n");
		return -1;
	}
	for (i = 0; i < ARRAY_SIZE(vpu_debug_class_attrs); i++) {
		if (class_create_file(vpu_debug_class,
				      &vpu_debug_class_attrs[i])) {
			VPUERR("create vpu debug attribute %s failed\n",
			       vpu_debug_class_attrs[i].attr.name);
		}
	}
	return 0;
}

static int remove_vpu_debug_class(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(vpu_debug_class_attrs); i++)
		class_remove_file(vpu_debug_class, &vpu_debug_class_attrs[i]);

	class_destroy(vpu_debug_class);
	vpu_debug_class = NULL;
	return 0;
}
#endif

/* ********************************************************* */

static int get_vpu_config(struct platform_device *pdev)
{
	int ret = 0;
	unsigned int val = vpu_conf.data->clk_level_dft;
	struct device_node *vpu_np;

	vpu_np = pdev->dev.of_node;
	if (!vpu_np) {
		VPUERR("don't find vpu node\n");
		return -1;
	}

	ret = of_property_read_u32(vpu_np, "clk_level", &val);
	if (ret) {
		VPUPR("don't find clk_level, use default setting\n");
	} else {
		if (val >= vpu_conf.data->clk_level_max) {
			VPUERR("clk_level is out of support, set to default\n");
			val = vpu_conf.data->clk_level_dft;
		}

		if (vpu_conf.data->chip_type == VPU_CHIP_T6X &&
			vpu_conf.vpu_overclock)
			val = 10;
		vpu_conf.clk_level = val;
	}
	VPUPR("load vpu_clk: %uHz(%u)\n",
	      vpu_conf.data->clk_table[val].freq, vpu_conf.clk_level);

	ret = of_property_read_u32(vpu_np, "overclock_sel", &val);
	if (!ret) {
		vpu_conf.overclock_sel = val;
		VPUPR("vpu overclock_sel:%d\n", vpu_conf.overclock_sel);
	}

	ret = of_property_read_u32(vpu_np, "debug_print", &val);
	if (ret) {
		vpu_debug_print_flag = 0;
	} else {
		vpu_debug_print_flag = val;
		if (vpu_debug_print_flag)
			VPUPR("find debug_print: %d\n", vpu_debug_print_flag);
	}

	return ret;
}

static void vpu_clktree_init(struct device *dev)
{
	if (!vpu_conf.data->clktree_init)
		return;

	vpu_conf.data->clktree_init(dev);
	if (vpu_debug_print_flag)
		VPUPR("clktree_init\n");
}

static int vpu_power_init_check(void)
{
	int ret = 0;

	if (vpu_conf.data->power_init_check)
		ret = vpu_conf.data->power_init_check();

	return ret;
}

static void vpu_power_init(void)
{
	int ret = 0;

	ret = vpu_chip_valid_check();
	if (ret)
		return;

	if (vpu_conf.data->power_on)
		vpu_conf.data->power_on();
	if (vpu_conf.data->mem_pd_init_off)
		vpu_conf.data->mem_pd_init_off();
	if (vpu_conf.data->module_init_config)
		vpu_conf.data->module_init_config();
}

#ifndef CONFIG_AMLOGIC_C3_REMOVE
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static struct vpu_data_s vpu_data_tm2 = {
	.chip_type = VPU_CHIP_TM2,
	.chip_name = "tm2",
	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = HHI_VPU_MEM_PD_REG0,
	.mem_pd_reg[1] = HHI_VPU_MEM_PD_REG1,
	.mem_pd_reg[2] = HHI_VPU_MEM_PD_REG2,
	.mem_pd_reg[3] = HHI_VPU_MEM_PD_REG3,
	.mem_pd_reg[4] = HHI_VPU_MEM_PD_REG4,
	.mem_pd_reg_flag = 0,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = NULL,

	.power_table = vpu_power_g12a,
	.iso_table = vpu_iso_sm1,
	.reset_table = vpu_reset_tl1,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_tm2,
	.clk_gate_table = vpu_clk_gate_g12a,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on,
	.power_off = vpu_power_off,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch,
	.mempd_get = vpu_vmod_mem_pd_get,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_tm2b = {
	.chip_type = VPU_CHIP_TM2B,
	.chip_name = "tm2b",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = HHI_VPU_MEM_PD_REG0,
	.mem_pd_reg[1] = HHI_VPU_MEM_PD_REG1,
	.mem_pd_reg[2] = HHI_VPU_MEM_PD_REG2,
	.mem_pd_reg[3] = HHI_VPU_MEM_PD_REG3,
	.mem_pd_reg[4] = HHI_VPU_MEM_PD_REG4,
	.mem_pd_reg_flag = 0,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = NULL,

	.power_table = vpu_power_g12a,
	.iso_table = vpu_iso_sm1,
	.reset_table = vpu_reset_tl1,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_tm2b,
	.clk_gate_table = vpu_clk_gate_g12a,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on,
	.power_off = vpu_power_off,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch,
	.mempd_get = vpu_vmod_mem_pd_get,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_sc2 = {
	.chip_type = VPU_CHIP_SC2,
	.chip_name = "sc2",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t5 = {
	.chip_type = VPU_CHIP_T5,
	.chip_name = "t5",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD3_T5,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD4_T5,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD5_T5,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD6_T5,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD7_T5,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t5d = {
	.chip_type = VPU_CHIP_T5D,
	.chip_name = "t5d",

	.clk_level_dft = CLK_LEVEL_DFT_T5D,
	.clk_level_max = CLK_LEVEL_MAX_T5D,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD3_T5,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD4_T5,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD5_T5,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD6_T5,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD7_T5,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t5w = {
	.chip_type = VPU_CHIP_T5W,
	.chip_name = "t5w",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CTRL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD3_T5,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD4_T5,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD5_T5,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD6_T5,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD7_T5,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_t5w,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_t5w,

	.power_on = NULL,
	.power_off = NULL,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t7 = {
	.chip_type = VPU_CHIP_T7,
	.chip_name = "t7",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table_t7,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_t7,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_t7,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_s4 = {
	.chip_type = VPU_CHIP_S4,
	.chip_name = "s4",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t3 = {
	.chip_type = VPU_CHIP_T3,
	.chip_name = "t3",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table_t3,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_t3,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_t3,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT_C1A
static struct vpu_data_s vpu_data_s4d = {
	.chip_type = VPU_CHIP_S4D,
	.chip_name = "s4d",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};
#endif

static struct vpu_data_s vpu_data_s1a = {
	.chip_type = VPU_CHIP_S1A,
	.chip_name = "s1a",

	.clk_level_dft = CLK_LEVEL_DFT_T5D,
	.clk_level_max = CLK_LEVEL_MAX_T5D,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
static struct vpu_data_s vpu_data_c3 = {
	.chip_type = VPU_CHIP_C3,
	.chip_name = "c3",

	.clk_level_dft = CLK_LEVEL_DFT_C3,
	.clk_level_max = CLK_LEVEL_MAX_C3,
	.fclk_div_table = fclk_div_table_c3,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_c3,
	.test_reg_table = vcbus_test_reg_c3,

	.vpu_clk_reg = CLKCTRL_VOUTENC_CLK_CTRL,
	.vapb_clk_reg = VPU_REG_END,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = VPU_REG_END,
	.mem_pd_reg[1] = VPU_REG_END,
	.mem_pd_reg[2] = VPU_REG_END,
	.mem_pd_reg[3] = VPU_REG_END,
	.mem_pd_reg[4] = VPU_REG_END,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = NULL,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = NULL,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = NULL,
	.power_off = NULL,
	.mem_pd_init_off = NULL,
	.module_init_config = NULL,
	.power_init_check = vpu_power_init_check_c3,
	.mempd_switch = NULL,
	.mempd_get = NULL,
	.clk_apply = vpu_clk_apply_c3,
	.clktree_init = vpu_clktree_init_c3,
};

#ifndef CONFIG_AMLOGIC_C3_REMOVE
static struct vpu_data_s vpu_data_s5 = {
	.chip_type = VPU_CHIP_S5,
	.chip_name = "s5",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg_s5,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table_t7,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t5m = {
	.chip_type = VPU_CHIP_T5M,
	.chip_name = "t5m",

	.clk_level_dft = CLK_LEVEL_DFT_T5M,
	.clk_level_max = CLK_LEVEL_MAX_T5M,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,

	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 1,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_g12a = {
	.chip_type = VPU_CHIP_G12A,
	.chip_name = "g12a",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = HHI_VPU_MEM_PD_REG0,
	.mem_pd_reg[1] = HHI_VPU_MEM_PD_REG1,
	.mem_pd_reg[2] = HHI_VPU_MEM_PD_REG2,
	.mem_pd_reg[3] = VPU_REG_END,
	.mem_pd_reg[4] = VPU_REG_END,
	.mem_pd_reg_flag = 0,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = NULL,

	.power_table = vpu_power_g12a,
	.iso_table = vpu_iso_g12a,
	.reset_table = vpu_reset_g12a,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_g12b,
	.clk_gate_table = vpu_clk_gate_g12a,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on,
	.power_off = vpu_power_off,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch,
	.mempd_get = vpu_vmod_mem_pd_get,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_g12b = {
	.chip_type = VPU_CHIP_G12B,
	.chip_name = "g12b",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = HHI_VPU_MEM_PD_REG0,
	.mem_pd_reg[1] = HHI_VPU_MEM_PD_REG1,
	.mem_pd_reg[2] = HHI_VPU_MEM_PD_REG2,
	.mem_pd_reg[3] = VPU_REG_END,
	.mem_pd_reg[4] = VPU_REG_END,
	.mem_pd_reg_flag = 0,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = NULL,

	.power_table = vpu_power_g12a,
	.iso_table = vpu_iso_g12a,
	.reset_table = vpu_reset_g12a,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_g12b,
	.clk_gate_table = vpu_clk_gate_g12a,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on,
	.power_off = vpu_power_off,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch,
	.mempd_get = vpu_vmod_mem_pd_get,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_a4 = {
	.chip_type = VPU_CHIP_A4,
	.chip_name = "A4",

	.clk_level_dft = CLK_LEVEL_DFT_C3,
	.clk_level_max = CLK_LEVEL_MAX_C3,
	.fclk_div_table = fclk_div_table_c3,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_a4,
	.test_reg_table = vcbus_test_reg_a4,

	.vpu_clk_reg = CLKCTRL_VOUTENC_CLK_CTRL_A4,
	.vapb_clk_reg = VPU_REG_END,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD6_A4,
	.mem_pd_reg[1] = VPU_REG_END,
	.mem_pd_reg[2] = VPU_REG_END,
	.mem_pd_reg[3] = VPU_REG_END,
	.mem_pd_reg[4] = VPU_REG_END,
	.mem_pd_reg_flag = 1,

	.pwrctrl_id_table = NULL,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = NULL,
	.clk_gate_table = NULL,

	.power_on = NULL,
	.power_off = NULL,
	.mem_pd_init_off = NULL,
	.module_init_config = NULL,
	.power_init_check = vpu_power_init_check_c3,
	.mempd_switch = NULL,
	.mempd_get = NULL,
	.clk_apply = vpu_clk_apply_c3,
	.clktree_init = vpu_clktree_init_c3,
};

static struct vpu_data_s vpu_data_t3x = {
	.chip_type = VPU_CHIP_T3X,
	.chip_name = "t3x",

	.clk_level_dft = CLK_LEVEL_DFT_T3X,
	.clk_level_max = CLK_LEVEL_MAX_T3X,
	.fclk_div_table = fclk_div_table_t3x,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 1,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table_t3x,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_t3x,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_t3x,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_sm1 = {
	.chip_type = VPU_CHIP_SM1,
	.chip_name = "sm1",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = HHI_VPU_MEM_PD_REG0,
	.mem_pd_reg[1] = HHI_VPU_MEM_PD_REG1,
	.mem_pd_reg[2] = HHI_VPU_MEM_PD_REG2,
	.mem_pd_reg[3] = HHI_VPU_MEM_PD_REG3_SM1,
	.mem_pd_reg[4] = HHI_VPU_MEM_PD_REG4_SM1,
	.mem_pd_reg_flag = 0,
	.vpu_arb_type = ARB_RD012_WR01,

	.pwrctrl_id_table = NULL,

	.power_table = vpu_power_g12a,
	.iso_table = vpu_iso_sm1,
	.reset_table = vpu_reset_g12a,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sm1,
	.clk_gate_table = vpu_clk_gate_g12a,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on,
	.power_off = vpu_power_off,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch,
	.mempd_get = vpu_vmod_mem_pd_get,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_txhd2 = {
	.chip_type = VPU_CHIP_TXHD2,
	.chip_name = "txhd2",

	.clk_level_dft = CLK_LEVEL_DFT_T5D,
	.clk_level_max = CLK_LEVEL_MAX_T5D,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = HHI_VPU_CLK_CNTL,
	.vapb_clk_reg = HHI_VAPBCLK_CNTL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD3_T5,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD4_T5,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD5_T5,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD6_T5,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD7_T5,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD01_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_txhd2,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_txhd2,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_s7 = {
	.chip_type = VPU_CHIP_S7,
	.chip_name = "s7",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD01_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_s7,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_s7,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_s7d = {
	.chip_type = VPU_CHIP_S7D,
	.chip_name = "s7d",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD01_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_s7,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_s7,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_s6 = {
	.chip_type = VPU_CHIP_S6,
	.chip_name = "s6",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_s7,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_s7,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t6d = {
	.chip_type = VPU_CHIP_T6D,
	.chip_name = "t6d",

	.clk_level_dft = CLK_LEVEL_DFT_T5D,
	.clk_level_max = CLK_LEVEL_MAX_T5D,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,

	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD01_WR01,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = NULL,
	.vpp_ofifo_urg_ctrl_table = NULL,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t6w = {
	.chip_type = VPU_CHIP_T6W,
	.chip_name = "t6w",

	.clk_level_dft = CLK_LEVEL_DFT_T6W,
	.clk_level_max = CLK_LEVEL_MAX_T6W,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_t6w_clk_table,

	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 1,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD0123_WR012,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_t6w,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_t6w,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_dft,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_t6x = {
	.chip_type = VPU_CHIP_T6X,
	.chip_name = "t6x",

	.clk_level_dft = CLK_LEVEL_DFT_T6X,
	.clk_level_max = CLK_LEVEL_MAX_T6X,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_t6w_clk_table,

	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL,

	.gp_pll_valid = 1,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,
	.vpu_arb_type = ARB_RD02_WR02,

	.pwrctrl_id_table = vpu_pwrctrl_id_table_t6x,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_t5,
	.clk_gate_table = NULL,

	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_t6x,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_t6x,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_t6x,
	.clktree_init = vpu_clktree_init_dft,
};

static struct vpu_data_s vpu_data_a9 = {
	.chip_type = VPU_CHIP_A9,
	.chip_name = "a9",

	.clk_level_dft = CLK_LEVEL_DFT_G12A,
	.clk_level_max = CLK_LEVEL_MAX_G12A,
	.fclk_div_table = fclk_div_table_g12a,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_new,
	.test_reg_table = vcbus_test_reg,

	.vpu_clk_reg = CLKCTRL_VPU_CLK_CTRL_A9,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL_A9,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = PWRCTRL_MEM_PD5_SC2,
	.mem_pd_reg[1] = PWRCTRL_MEM_PD6_SC2,
	.mem_pd_reg[2] = PWRCTRL_MEM_PD7_SC2,
	.mem_pd_reg[3] = PWRCTRL_MEM_PD8_SC2,
	.mem_pd_reg[4] = PWRCTRL_MEM_PD9_SC2,
	.mem_pd_reg_flag = 1,

	.pwrctrl_id_table = vpu_pwrctrl_id_table,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = vpu_mem_pd_sc2,
	.clk_gate_table = NULL,

	.vpu_dmc_axi_table = NULL,
	.vpu_arb_urg_ctrl_table = vpu_arb_urg_ctrl_a9,
	.vpp_ofifo_urg_ctrl_table = vpp_ofifo_urg_ctrl_a9,

	.power_on = vpu_power_on_new,
	.power_off = vpu_power_off_new,
	.mem_pd_init_off = vpu_mem_pd_init_off,
	.module_init_config = vpu_module_init_config,
	.power_init_check = vpu_power_init_check_dft,
	.mempd_switch = vpu_vmod_mem_pd_switch_new,
	.mempd_get = vpu_vmod_mem_pd_get_new,
	.clk_apply = vpu_clk_apply_a9,
	.clktree_init = vpu_clktree_init_a9,
};

static struct vpu_data_s vpu_data_c5 = {
	.chip_type = VPU_CHIP_C5,
	.chip_name = "C5",

	.clk_level_dft = CLK_LEVEL_DFT_C3,
	.clk_level_max = CLK_LEVEL_MAX_C3,
	.fclk_div_table = fclk_div_table_c3,
	.clk_table = vpu_clk_table,
	.reg_map_table = vpu_reg_table_a4,
	.test_reg_table = vcbus_test_reg_c5,

	.vpu_clk_reg = CLKCTRL_VOUTENC_CLK_CTRL_C5,
	.vapb_clk_reg = CLKCTRL_VAPBCLK_CTRL_C5,

	.gp_pll_valid = 0,
	.mem_pd_reg[0] = VPU_REG_END,
	.mem_pd_reg[1] = VPU_REG_END,
	.mem_pd_reg[2] = VPU_REG_END,
	.mem_pd_reg[3] = VPU_REG_END,
	.mem_pd_reg[4] = VPU_REG_END,
	.mem_pd_reg_flag = 0,

	.pwrctrl_id_table = NULL,

	.power_table = NULL,
	.iso_table = NULL,
	.reset_table = NULL,
	.module_init_table = NULL,

	.mem_pd_table = NULL,
	.clk_gate_table = NULL,

	.power_on = NULL,
	.power_off = NULL,
	.mem_pd_init_off = NULL,
	.module_init_config = NULL,
	.power_init_check = vpu_power_init_check_c3,
	.mempd_switch = NULL,
	.mempd_get = NULL,
	.clk_apply = vpu_clk_apply_c3,
	.clktree_init = vpu_clktree_init_c3,
};
#endif
#endif

static const struct of_device_id vpu_of_table[] = {
#ifndef CONFIG_AMLOGIC_C3_REMOVE
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	{
		.compatible = "amlogic, vpu-sc2",
		.data = &vpu_data_sc2,
	},
	{
		.compatible = "amlogic, vpu-t5",
		.data = &vpu_data_t5,
	},
	{
		.compatible = "amlogic, vpu-t5d",
		.data = &vpu_data_t5d,
	},
	{
		.compatible = "amlogic, vpu-t7",
		.data = &vpu_data_t7,
	},
	{
		.compatible = "amlogic, vpu-s4",
		.data = &vpu_data_s4,
	},
#endif
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT_C1A
	{
		.compatible = "amlogic, vpu-s4d",
		.data = &vpu_data_s4d,
	},
#endif
#endif
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
#ifndef CONFIG_AMLOGIC_C3_REMOVE
	{
		.compatible = "amlogic, vpu-t3",
		.data = &vpu_data_t3,
	},
	{
		.compatible = "amlogic, vpu-t5w",
		.data = &vpu_data_t5w,
	},
#endif
	{
		.compatible = "amlogic, vpu-c3",
		.data = &vpu_data_c3,
	},
#ifndef CONFIG_AMLOGIC_C3_REMOVE
	{
		.compatible = "amlogic, vpu-t7c",
		.data = &vpu_data_t7,
	},
	{
		.compatible = "amlogic, vpu-t5m",
		.data = &vpu_data_t5m,
	},
	{
		.compatible = "amlogic, vpu-g12a",
		.data = &vpu_data_g12a,
	},
	{
		.compatible = "amlogic, vpu-g12b",
		.data = &vpu_data_g12b,
	},
	{
		.compatible = "amlogic, vpu-sm1",
		.data = &vpu_data_sm1,
	},
	{
		.compatible = "amlogic, vpu-s5",
		.data = &vpu_data_s5,
	},
	{
		.compatible = "amlogic, vpu-a4",
		.data = &vpu_data_a4,
	},
	{
		.compatible = "amlogic, vpu-t3x",
		.data = &vpu_data_t3x,
	},
	{
		.compatible = "amlogic, vpu-txhd2",
		.data = &vpu_data_txhd2,
	},
	{
		.compatible = "amlogic, vpu-tm2",
		.data = &vpu_data_tm2,
	},
	{
		.compatible = "amlogic, vpu-tm2b",
		.data = &vpu_data_tm2b,
	},
	{
		.compatible = "amlogic, vpu-s7",
		.data = &vpu_data_s7,
	},
	{
		.compatible = "amlogic, vpu-s7d",
		.data = &vpu_data_s7d,
	},
	{
		.compatible = "amlogic, vpu-s6",
		.data = &vpu_data_s6,
	},
	{
		.compatible = "amlogic, vpu-t6d",
		.data = &vpu_data_t6d,
	},
	{
		.compatible = "amlogic, vpu-t6w",
		.data = &vpu_data_t6w,
	},
	{
		.compatible = "amlogic, vpu-t6x",
		.data = &vpu_data_t6x,
	},
	{
		.compatible = "amlogic, vpu-a9",
		.data = &vpu_data_a9,
	},
	{
		.compatible = "amlogic, vpu-c5",
		.data = &vpu_data_c5,
	},

#endif
#endif
#ifndef CONFIG_AMLOGIC_C3_REMOVE
	{
		.compatible = "amlogic, vpu-s1a",
		.data = &vpu_data_s1a,
	},
#endif
	{}
};

static void vpu_suspend_interface(void)
{
	if (!vpu_conf.data || suspend_status)
		return;

	unsigned int clk;

	/* down vpu clk when suspend */
	vpu_clk_level_saved = vpu_conf.clk_level;
	vapb_clk_level_saved = clk_get_rate(vpu_conf.vapb_clk);

	clk = vpu_clk_suspend.freq;
	vapb_clk_switch(0);
	set_vpu_clk(clk);
	suspend_status = true;
}

static void vpu_resume_interface(void)
{
	unsigned int clk;
	int ret;

	if (!vpu_conf.data || !suspend_status)
		return;
	ret = vpu_power_init_check();
	if (ret)
		vpu_power_init();
	if (!vpu_conf.data)
		return;
	clk = vpu_clk_level_saved;

	vapb_clk_switch(1);
	set_vpu_clk(clk);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	set_vpu_sideband_init();
#endif
	if (vpu_conf.data->chip_type == VPU_CHIP_T7 ||
		vpu_conf.data->chip_type == VPU_CHIP_S6 ||
		vpu_conf.data->chip_type == VPU_CHIP_S7 ||
		vpu_conf.data->chip_type == VPU_CHIP_S7D ||
		vpu_conf.data->chip_type == VPU_CHIP_TXHD2 ||
		vpu_conf.data->chip_type == VPU_CHIP_T6D ||
		vpu_conf.data->chip_type == VPU_CHIP_T5M ||
		vpu_conf.data->chip_type == VPU_CHIP_T6W ||
		vpu_conf.data->chip_type == VPU_CHIP_T6X ||
		vpu_conf.data->chip_type == VPU_CHIP_A9)
		ret = init_arb_urgent_table();
	if (ret)
		VPUERR("init_arb_urgent_table failed, ret: %d\n", ret);

	suspend_status = false;
}

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
static void vpu_early_suspend(struct early_suspend *h)
{
	vpu_suspend_interface();
	VPUPR("early suspend clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);
}

static void vpu_late_resume(struct early_suspend *h)
{
	vpu_resume_interface();
	VPUPR("late_resume clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);
}

static struct early_suspend vpu_early_suspend_handler = {
	.level = 255, //lowest level
	.suspend = vpu_early_suspend,
	.resume = vpu_late_resume,
};
#endif

#ifndef CONFIG_DEV_OPS
static void vpu_syscore_shutdown(void)
{
	if (!IS_ERR_OR_NULL(vpu_conf.vpu_clk) &&
		__clk_is_enabled(vpu_conf.vpu_clk))
		clk_disable_unprepare(vpu_conf.vpu_clk);

	if (!IS_ERR_OR_NULL(vpu_conf.vpu_intr))
		clk_disable_unprepare(vpu_conf.vpu_intr);
	pr_info("vpu shutdown\n");
}

static struct syscore_ops vpu_syscore_ops = {
	.shutdown = vpu_syscore_shutdown,
};
#else
static void vpu_shutdown(struct platform_device *pdev)
{
	if (!IS_ERR_OR_NULL(vpu_conf.vpu_clk) &&
		__clk_is_enabled(vpu_conf.vpu_clk))
		clk_disable_unprepare(vpu_conf.vpu_clk);

	if (!IS_ERR_OR_NULL(vpu_conf.vpu_intr))
		clk_disable_unprepare(vpu_conf.vpu_intr);
}
#endif

static int vpu_probe(struct platform_device *pdev)
{
	const struct of_device_id *match;
	int ret = 0;

	vpu_debug_print_flag = 0;

	vpu_device = &pdev->dev;
	match = of_match_device(vpu_of_table, &pdev->dev);
	if (!match) {
		VPUERR("%s: no match table\n", __func__);
		return -EINVAL;
	}
	vpu_conf.data = (struct vpu_data_s *)match->data;
	ret = vpu_chip_valid_check();
	if (ret)
		return -EINVAL;

	vpu_dev_num = 0;
	VPUPR("driver version: %s(%d-%s)\n",
	      VPU_VERSION,
	      vpu_conf.data->chip_type,
	      vpu_conf.data->chip_name);

	vpu_conf.clk_vmod = devm_kcalloc(&pdev->dev, VPU_MOD_MAX,
					 sizeof(unsigned int), GFP_KERNEL);
	if (!vpu_conf.clk_vmod)
		VPUERR("%s: Not enough memory\n", __func__);

	ret = vpu_ioremap(pdev, vpu_conf.data->reg_map_table);
	if (ret < 0)
		return -ENOMEM;

	/*
	 * Coverity reports "spinlock_check(&vpu_clk_gate_lock)" as a useless
	 * call because its return value is ignored. This is a false positive:
	 * the call comes from the standard kernel spin_lock_init() macro,
	 * where spinlock_check() is intentionally used only for type checking
	 * of the lock argument before initialization; its return value is
	 * designed to be discarded.
	 */
	/* coverity[useless_call:SUPPRESS] */
	spin_lock_init(&vpu_mem_lock);
	/* coverity[useless_call:SUPPRESS] */
	spin_lock_init(&vpu_clk_gate_lock);

	set_vpu_overclk();
	get_vpu_config(pdev);

	ret = vpu_power_init_check();
	vpu_clktree_init(&pdev->dev);
	mutex_lock(&vpu_clk_mutex);
	set_vpu_clk(vpu_conf.clk_level);
	mutex_unlock(&vpu_clk_mutex);
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	set_vpu_sideband_init();
#endif
	if (vpu_conf.data->chip_type == VPU_CHIP_T7 ||
		vpu_conf.data->chip_type == VPU_CHIP_S6 ||
		vpu_conf.data->chip_type == VPU_CHIP_S7 ||
		vpu_conf.data->chip_type == VPU_CHIP_S7D ||
		vpu_conf.data->chip_type == VPU_CHIP_TXHD2 ||
		vpu_conf.data->chip_type == VPU_CHIP_T6D ||
		vpu_conf.data->chip_type == VPU_CHIP_T5M ||
		vpu_conf.data->chip_type == VPU_CHIP_T6W ||
		vpu_conf.data->chip_type == VPU_CHIP_T6X ||
		vpu_conf.data->chip_type == VPU_CHIP_A9)
		ret = init_arb_urgent_table();
	if (ret)
		vpu_power_init();
#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	creat_vpu_debug_class();
#endif

#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
	register_early_suspend(&vpu_early_suspend_handler);
#endif
#ifndef CONFIG_DEV_OPS
	register_syscore_ops(&vpu_syscore_ops);
#endif
	VPUPR("%s OK\n", __func__);
	return 0;
}

static void vpu_remove(struct platform_device *pdev)
{
#ifdef CONFIG_AMLOGIC_LEGACY_EARLY_SUSPEND
	unregister_early_suspend(&vpu_early_suspend_handler);
#endif

#ifndef CONFIG_AMLOGIC_ZAPPER_CUT
	remove_vpu_debug_class();
#endif
	kfree(vpu_conf.clk_vmod);
	vpu_conf.clk_vmod = NULL;
}

#ifdef CONFIG_PM
static int vpu_suspend(struct device *dev)
{
	vpu_suspend_interface();
	VPUPR("suspend clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);
	return 0;
}

static int vpu_resume(struct device *dev)
{
	vpu_resume_interface();
	VPUPR("late_resume clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);
	return 0;
}

static int vpu_freeze(struct device *dev)
{
	/* vpu do not need to switch clk when freeze */
	VPUPR("freeze clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);
	return 0;
}

static int vpu_thaw(struct device *dev)
{
	/* vpu do not need to switch clk when thaw */
	VPUPR("thaw clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);

	return 0;
}

static int vpu_restore(struct device *dev)
{
	vpu_resume_interface();
	VPUPR("thaw clk: %uHz(0x%x) suspend_status = %d\n",
	      vpu_clk_get(), (vpu_clk_read(vpu_conf.data->vpu_clk_reg)), suspend_status);

	return 0;
}

static const struct dev_pm_ops vpu_pm_ops = {
	.freeze = vpu_freeze,
	.thaw = vpu_thaw,
	.restore = vpu_restore,
	.suspend = vpu_suspend,
	.resume = vpu_resume,
};
#endif

static struct platform_driver vpu_driver = {
	.driver = {
		.name = "vpu",
		.owner = THIS_MODULE,
		.pm = &vpu_pm_ops,
		.of_match_table = of_match_ptr(vpu_of_table),
	},
	.probe = vpu_probe,
#ifdef CONFIG_DEV_OPS
	.shutdown = vpu_shutdown,
#endif
	.remove = vpu_remove,
};

int __init vpu_init(void)
{
	return platform_driver_register(&vpu_driver);
}

void __exit vpu_exit(void)
{
	platform_driver_unregister(&vpu_driver);
}

//MODULE_DESCRIPTION("meson vpu driver");
//MODULE_LICENSE("GPL v2");
