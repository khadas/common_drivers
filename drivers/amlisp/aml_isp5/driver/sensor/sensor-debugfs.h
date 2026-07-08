/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Shared procfs I2C register access for aml_isp5 sensor drivers.
 */

#ifndef _SENSOR_DEBUGFS_H_
#define _SENSOR_DEBUGFS_H_

#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/regmap.h>

struct aml_sensor_debugfs;

struct aml_sensor_debugfs_cfg {
	struct device *dev;
	struct regmap *regmap;
	struct mutex *lock;
	const char *name_prefix;
};

#if IS_ENABLED(CONFIG_PROC_FS)
struct aml_sensor_debugfs *aml_sensor_debugfs_create(
	const struct aml_sensor_debugfs_cfg *cfg);
void aml_sensor_debugfs_remove(struct aml_sensor_debugfs *dbg);
#else
static inline struct aml_sensor_debugfs *aml_sensor_debugfs_create(
	const struct aml_sensor_debugfs_cfg *cfg)
{
	return NULL;
}

static inline void aml_sensor_debugfs_remove(struct aml_sensor_debugfs *dbg)
{
}
#endif

#endif /* _SENSOR_DEBUGFS_H_ */
