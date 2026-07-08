// SPDX-License-Identifier: GPL-2.0-only
/*
 * Shared procfs I2C register access for aml_isp5 sensor drivers.
 */

#include <linux/fs.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include "sensor-debugfs.h"

#if IS_ENABLED(CONFIG_PROC_FS)

struct aml_sensor_debugfs {
	struct device *dev;
	struct regmap *regmap;
	struct mutex *lock;
	struct proc_dir_entry *sensor_dir;
	u16 peek_addr;
	bool peek_valid;
	char dirname[48];
};

static void aml_sensor_debugfs_lock(struct aml_sensor_debugfs *dbg)
{
	if (dbg->lock)
		mutex_lock(dbg->lock);
}

static void aml_sensor_debugfs_unlock(struct aml_sensor_debugfs *dbg)
{
	if (dbg->lock)
		mutex_unlock(dbg->lock);
}

static ssize_t aml_sensor_reg_read(struct file *file, char __user *ubuf,
				   size_t count, loff_t *ppos)
{
	struct aml_sensor_debugfs *dbg = pde_data(file_inode(file));
	char buf[32];
	unsigned int val;
	int len, ret;

	if (!dbg)
		return -ENODEV;
	if (*ppos > 0)
		return 0;

	if (!dbg->peek_valid) {
		len = scnprintf(buf, sizeof(buf),
				"usage: echo <addr> [value] > reg; cat reg\n");
		return simple_read_from_buffer(ubuf, count, ppos, buf, len);
	}

	aml_sensor_debugfs_lock(dbg);
	ret = regmap_read(dbg->regmap, dbg->peek_addr, &val);
	aml_sensor_debugfs_unlock(dbg);
	if (ret)
		return ret;

	len = scnprintf(buf, sizeof(buf), "0x%04x: 0x%02x\n",
			dbg->peek_addr, val & 0xff);
	return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

static ssize_t aml_sensor_reg_write(struct file *file,
				    const char __user *ubuf,
				    size_t count, loff_t *ppos)
{
	struct aml_sensor_debugfs *dbg = pde_data(file_inode(file));
	char buf[64];
	unsigned long addr, value;
	int ret, nargs;

	if (!dbg)
		return -ENODEV;
	if (count >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, count))
		return -EFAULT;
	buf[count] = '\0';

	nargs = sscanf(buf, "%li %li", &addr, &value);
	if (nargs < 1)
		return -EINVAL;
	if (addr > 0xffff)
		return -EINVAL;

	dbg->peek_addr = (u16)addr;
	dbg->peek_valid = true;

	if (nargs == 1)
		return count;

	if (value > 0xff)
		return -EINVAL;

	aml_sensor_debugfs_lock(dbg);
	ret = regmap_write(dbg->regmap, dbg->peek_addr, (u8)value);
	aml_sensor_debugfs_unlock(dbg);

	return ret ? ret : count;
}

static const struct proc_ops aml_sensor_reg_proc_ops = {
	.proc_read = aml_sensor_reg_read,
	.proc_write = aml_sensor_reg_write,
	.proc_lseek = default_llseek,
};

struct aml_sensor_debugfs *aml_sensor_debugfs_create(
	const struct aml_sensor_debugfs_cfg *cfg)
{
	struct aml_sensor_debugfs *dbg;

	if (!cfg || !cfg->dev || !cfg->regmap || !cfg->name_prefix)
		return NULL;

	dbg = devm_kzalloc(cfg->dev, sizeof(*dbg), GFP_KERNEL);
	if (!dbg)
		return NULL;

	dbg->dev = cfg->dev;
	dbg->regmap = cfg->regmap;
	dbg->lock = cfg->lock;
	snprintf(dbg->dirname, sizeof(dbg->dirname), "%s-%s", cfg->name_prefix,
		 dev_name(cfg->dev));

	dbg->sensor_dir = proc_mkdir(dbg->dirname, NULL);
	if (!dbg->sensor_dir) {
		dev_dbg(cfg->dev, "proc mkdir /proc/%s failed\n", dbg->dirname);
		return NULL;
	}

	if (!proc_create_data("reg", 0644, dbg->sensor_dir,
			      &aml_sensor_reg_proc_ops, dbg)) {
		remove_proc_subtree(dbg->dirname, NULL);
		dbg->sensor_dir = NULL;
		dev_dbg(cfg->dev, "proc create reg failed\n");
		return NULL;
	}

	dev_dbg(cfg->dev, "procfs: /proc/%s/reg\n", dbg->dirname);
	return dbg;
}

void aml_sensor_debugfs_remove(struct aml_sensor_debugfs *dbg)
{
	if (!dbg || !dbg->sensor_dir)
		return;

	remove_proc_subtree(dbg->dirname, NULL);
	dbg->sensor_dir = NULL;
}

#endif /* CONFIG_PROC_FS */
