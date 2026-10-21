// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <linux/seq_file.h>
#include <linux/device.h>
#include <linux/debugfs.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/string.h>

#include "gpu_avbc_core_debug.h"
#include "gpu_avbc_internal.h"

/* Debugfs directory */
static struct dentry *g_debugfs_dir;

/* ====================== Debugfs Interface ====================== */

static int gpu_avbc_debugfs_limit_mode_show(struct seq_file *s, void *v)
{
	struct gpu_avbc_hw_caps *caps;

	if (g_active_hw_type == GPU_AVBC_HW_MAX) {
		seq_puts(s, "No active hardware\n");
		return 0;
	}

	caps = &g_hw_caps[g_active_hw_type];
	seq_printf(s, "limit_mode: %d (0=bypass, 1=error)\n",
		   caps->limit_mode);

	return 0;
}

static int gpu_avbc_debugfs_limit_mode_open(struct inode *inode, struct file *file)
{
	return single_open(file, gpu_avbc_debugfs_limit_mode_show, NULL);
}

static ssize_t gpu_avbc_debugfs_limit_mode_write(struct file *file,
						const char __user *buf,
						size_t count, loff_t *ppos)
{
	struct gpu_avbc_hw_caps *caps;
	char buffer[32];
	unsigned long long val;
	char *p, *s;
	int ret;

	if (count >= sizeof(buffer))
		return -EINVAL;

	if (copy_from_user(buffer, buf, count))
		return -EFAULT;

	buffer[count] = '\0';
	/* Sanitize user input before parsing (CID 1411490) */
	p = strim(buffer);
	if (!*p)
		return -EINVAL;
	for (s = p; *s; s++) {
		if (!isdigit((unsigned char)*s))
			return -EINVAL;
	}

	ret = kstrtoull(p, 0, &val);
	if (ret)
		return ret;

	if (g_active_hw_type == GPU_AVBC_HW_MAX)
		return -ENODEV;

	caps = &g_hw_caps[g_active_hw_type];
	caps->limit_mode = (val == 1) ? GPU_AVBC_LIMIT_MODE_ERROR :
					 GPU_AVBC_LIMIT_MODE_BYPASS;

	return count;
}

/* Use manual file_operations for better compatibility with Linux 6.12 */
static const struct file_operations gpu_avbc_limit_mode_fops = {
	.owner = THIS_MODULE,
	.open = gpu_avbc_debugfs_limit_mode_open,
	.read = seq_read,
	.write = gpu_avbc_debugfs_limit_mode_write,
	.llseek = seq_lseek,
	.release = single_release,
};

static int gpu_avbc_debugfs_channels_show(struct seq_file *s, void *v)
{
	int i;

	seq_puts(s, "Channel Info:\n");
	seq_puts(s, "ID  Active  Bypass  Format  WidthxHeight  AVBCxAVBC  HW_Type  avbc_addr      fake_addr      dmabuf\n");

	for (i = 0; i < g_max_channels; i++) {
		if (g_channels[i].active) {
			seq_printf(s, "%-3d %-6s   %-6s   %-6d   %-12dx%-7d   %-9dx%-9d   %-7d   0x%-11llx   0x%-11llx   %px\n",
				   i,
				   g_channels[i].active ? "Y" : "N",
				   g_channels[i].bypass ? "Y" : "N",
				   g_channels[i].format,
				   g_channels[i].width, g_channels[i].height,
				   g_channels[i].width_avbc, g_channels[i].height_avbc,
				   g_channels[i].hw_type,
				   g_channels[i].avbc_addr,
				   g_channels[i].fake_addr,
				   g_channels[i].dmabuf);
		}
	}

	return 0;
}

static int gpu_avbc_debugfs_channels_open(struct inode *inode, struct file *file)
{
	return single_open(file, gpu_avbc_debugfs_channels_show, NULL);
}

static const struct file_operations gpu_avbc_channels_fops = {
	.owner = THIS_MODULE,
	.open = gpu_avbc_debugfs_channels_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static int gpu_avbc_debugfs_status_show(struct seq_file *s, void *v)
{
	struct gpu_avbc_hw_caps *caps;

	if (g_active_hw_type == GPU_AVBC_HW_MAX) {
		seq_puts(s, "No active hardware\n");
		return 0;
	}

	caps = &g_hw_caps[g_active_hw_type];
	seq_printf(s, "Active hardware: %s\n",
		   g_active_hw_type == GPU_AVBC_HW_MFFC ? "MFFC" :
		   g_active_hw_type == GPU_AVBC_HW_VICP ? "VICP" : "None");
	seq_printf(s, "dynamic_enable_hw: %s\n",
		   caps->dynamic_enable_hw ? "yes" : "no");
	seq_printf(s, "max_channels: %d\n", caps->max_channels);
	seq_printf(s, "has_8bit_10bit_limit: %s\n",
		   caps->has_8bit_10bit_limit ? "yes" : "no");

	return 0;
}

static int gpu_avbc_debugfs_status_open(struct inode *inode, struct file *file)
{
	return single_open(file, gpu_avbc_debugfs_status_show, NULL);
}

static const struct file_operations gpu_avbc_status_fops = {
	.owner = THIS_MODULE,
	.open = gpu_avbc_debugfs_status_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static int gpu_avbc_debugfs_version_show(struct seq_file *s, void *v)
{
	seq_puts(s, GPU_AVBC_VERSION_STRING "\n");
	return 0;
}

static int gpu_avbc_debugfs_version_open(struct inode *inode, struct file *file)
{
	return single_open(file, gpu_avbc_debugfs_version_show, NULL);
}

static const struct file_operations gpu_avbc_version_fops = {
	.owner = THIS_MODULE,
	.open = gpu_avbc_debugfs_version_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

static const struct {
	const char *name;
	const struct file_operations *fops;
} gpu_avbc_debug_files[] = {
	{"limit_mode", &gpu_avbc_limit_mode_fops},
	{"channels", &gpu_avbc_channels_fops},
	{"status", &gpu_avbc_status_fops},
	{"version", &gpu_avbc_version_fops},
};

void gpu_avbc_init_debugfs(void)
{
	int i;

	g_debugfs_dir = debugfs_create_dir("gpu_avbc", NULL);
	if (!g_debugfs_dir) {
		pr_warn("failed to create debugfs directory\n");
		return;
	}

	for (i = 0; i < ARRAY_SIZE(gpu_avbc_debug_files); i++) {
		debugfs_create_file(gpu_avbc_debug_files[i].name,
				    0644, g_debugfs_dir,
				    NULL, gpu_avbc_debug_files[i].fops);
	}
}

void gpu_avbc_exit_debugfs(void)
{
	debugfs_remove_recursive(g_debugfs_dir);
	g_debugfs_dir = NULL;
}
