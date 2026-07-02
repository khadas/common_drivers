// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2026 Amlogic, Inc. All rights reserved.
 */
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/device.h>
#include <linux/debugfs.h>
#include <linux/seq_file.h>
#include <linux/fs.h>
#include <linux/proc_fs.h>
#include <linux/types.h>
#include <linux/vmalloc.h>
#include <linux/uaccess.h>
#include <linux/amlogic/media/vout/meson_tx_connector/dptx_common/dptx_common.h>

#include "dptx_dump.h"
#include "dptx_log.h"

int dptx_common_procfs_init(struct dptx_common *tx_comm)
{
	struct proc_dir_entry *entry;
	struct dptx_dbg_files_s *dbg_files;
	int count = 0;
	int i;

	if (!tx_comm)
		return -ENOENT;

	tx_comm->dptx_proc_dbgfs = proc_mkdir(tx_comm->is_edp_core ? "edptx" : "dptx", NULL);
	if (!tx_comm->dptx_proc_dbgfs)
		return -EINVAL;

	dbg_files = dptx20_get_dbg_files_s();
	count = dptx20_get_dbg_files_count();

	for (i = 0; i < count; i++) {
		entry = proc_create_data(dbg_files[i].name,
			dbg_files[i].mode,
			tx_comm->dptx_proc_dbgfs,
			dbg_files[i].pops, tx_comm);
		if (!entry)
			return -EINVAL;
	}

	return 0;
}

void dptx_common_procfs_destroy(struct dptx_common *tx_comm)
{
	struct dptx_dbg_files_s *dbg_files;
	int count = 0;
	int i;

	dbg_files = dptx20_get_dbg_files_s();
	count = dptx20_get_dbg_files_count();

	for (i = 0; i < count; i++)
		remove_proc_entry(dbg_files[i].name, tx_comm->dptx_proc_dbgfs);

	remove_proc_entry(tx_comm->is_edp_core ? "edptx" : "dptx", NULL);
}
