/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2026 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_DUMP_H__
#define __DPTX_DUMP_H__

#include <linux/module.h>
#include <linux/seq_file.h>
#include <linux/fs.h>
#include <linux/proc_fs.h>
#include <linux/types.h>

struct dptx_common;

struct dptx_dbg_files_s {
	const char *name;
	const umode_t mode;
	const struct proc_ops *pops;
};

struct dptx_hw_status_st {
	struct {
		u32 hw_reg_addr;
		const char *hw_reg_name;
	};
	void (*decode_dptx_reg)(struct seq_file *s, u32 reg_val);
};

#define REG_ADDR_STR(addr) {(addr), #addr}
#define REG_ADDR2_STR(addr) {((addr) + DPTX20_MST_SRC1), #addr}

/* common api */
int dump_dptx_basic_config(struct seq_file *s, void *p);
int dprx_info_show(struct seq_file *s, void *v);
int dptx_common_procfs_init(struct dptx_common *tx_comm);
void dptx_common_procfs_destroy(struct dptx_common *tx_comm);

/* dptx20 api*/
struct dptx_dbg_files_s *dptx20_get_dbg_files_s(void);
int dptx20_get_dbg_files_count(void);

#endif
