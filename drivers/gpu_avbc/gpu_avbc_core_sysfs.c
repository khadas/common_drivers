// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/platform_device.h>
#include <linux/device.h>
#include "gpu_avbc_internal.h"

static bool enable_sysfs = true;
module_param(enable_sysfs, bool, 0644);
MODULE_PARM_DESC(enable_sysfs, "Enable sysfs interface (default=0)");

static struct class *gpu_avbc_class;

static ssize_t version_show(struct device *dev,
			    struct device_attribute *attr, char *buf)
{
	return sprintf(buf, GPU_AVBC_VERSION_STRING "\n");
}

static ssize_t channels_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	int i;
	int pos = 0;
	int active_count = 0;

	/* Count active channels */
	for (i = 0; i < g_max_channels; i++) {
		if (g_channels && g_channels[i].active)
			active_count++;
	}

	pos += sprintf(buf + pos, "Active channels: %d\n", active_count);
	pos += sprintf(buf + pos, "Max channels: %d\n", g_max_channels);

	if (active_count > 0 && g_channels) {
		pos += sprintf(buf + pos, "\nChannel Details:\n");
		pos += sprintf(buf + pos,
			       "ID  Active  Bypass  Format  WidthxHeight  AVBCxAVBC  HW_Type\n");

		for (i = 0; i < g_max_channels; i++) {
			if (g_channels[i].active) {
				pos += sprintf(buf + pos,
					       "%-3d %-6s   %-6s   %-6d   %-12dx%-7d   %-9dx%-9d   %-7d\n",
					       i,
					       g_channels[i].active ? "Y" : "N",
					       g_channels[i].bypass ? "Y" : "N",
					       g_channels[i].format,
					       g_channels[i].width, g_channels[i].height,
					       g_channels[i].width_avbc,
					       g_channels[i].height_avbc,
					       g_channels[i].hw_type);
			}
		}
	}

	return pos;
}

static ssize_t debug_show(struct device *dev,
			  struct device_attribute *attr, char *buf)
{
	const struct gpu_avbc_ops *ops;
	int pos = 0;

	ops = gpu_avbc_get_ops();
	if (!ops)
		return sprintf(buf, "No hardware available\n");

	pos += sprintf(buf + pos, "Hardware: %s\n",
		       ops->hw_type == GPU_AVBC_HW_MFFC ? "MFFC" :
		       ops->hw_type == GPU_AVBC_HW_VICP ? "VICP" : "Unknown");
	pos += sprintf(buf + pos, "Max channels: %d\n", g_max_channels);
	pos += sprintf(buf + pos, "\n");
	pos += sprintf(buf + pos, "Available debug commands:\n");
	pos += sprintf(buf + pos, "  reset		    - Reset all hardware\n");
	pos += sprintf(buf + pos, "  hw_enable <0/1>	  - Enable/disable HW (0/1)\n");
	pos += sprintf(buf + pos, "  bypass_top <0/1>	 - Bypass all channels\n");
	pos += sprintf(buf + pos, "			    (0=disable, 1=enable)\n");
	pos += sprintf(buf + pos, "  bypass_channel <id> <0/1> - Bypass/unbypass channel\n");
	pos += sprintf(buf + pos, "  reset_channel <id>       - Reset specific channel\n");
	pos += sprintf(buf + pos, "  bypass_dummy <y> <uv>    - Set bypass dummy data (hex)\n");
	pos += sprintf(buf + pos, "  dump_regs		- Dump hardware registers\n");
	pos += sprintf(buf + pos, "  dump_fake_addr	- Dump fake addr\n");
	pos += sprintf(buf + pos, "  bind_channel <id> <w> <h> <w_avbc> <h_avbc> <addr> <fmt>\n");
	pos += sprintf(buf + pos, "			    - Bind channel (debug only)\n");
	pos += sprintf(buf + pos, "  unbind_channel <id>      - Unbind channel by index\n");
	pos += sprintf(buf + pos, "  update_channel <id> <cfg> <val> - Update channel config\n");
	pos += sprintf(buf + pos, "			    cfg: 0=width,1=height,2=w_avbc,\n");
	pos += sprintf(buf + pos, "				 3=h_avbc,4=addr,5=format\n");
	pos += sprintf(buf + pos, "\n");
	pos += sprintf(buf + pos, "Usage examples:\n");
	pos += sprintf(buf + pos,
		       "  echo reset > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo hw_enable 1 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo dynamic_enable_hw 1 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo bypass_channel 0 1 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo reset_channel 1 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo bypass_dummy 0x12345678 0x9abcdef0 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo dump_regs > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo dump_fake_addr > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo bind_channel 0 1920 1080 960 540 0x40000000 0 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo unbind_channel 0 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");
	pos += sprintf(buf + pos,
		       "  echo update_channel 0 0 1280 > /sys/class/gpu_avbc/gpu_avbc0/debug\n");

	return pos;
}

static ssize_t debug_store(struct device *dev,
			   struct device_attribute *attr,
			   const char *buf, size_t count)
{
	const struct gpu_avbc_ops *ops;
	struct gpu_avbc_hw_ops *hw_ops;
	char command[32];
	int channel_id;
	u32 dummy_y, dummy_uv;
	int ret, bypass, hw_enable, parameter1;
	int width, height, width_avbc, height_avbc, format;
	dma_addr_t addr_avbc;
	dma_addr_t fake_addr;
	enum gpu_avbc_config_type config_type;

	ops = gpu_avbc_get_ops();
	if (!ops)
		return -ENODEV;

	hw_ops = g_hw_ops[g_active_hw_type];
	if (!hw_ops)
		return -ENODEV;

	/* Parse command */
	if (sscanf(buf, "%31s", command) != 1)
		return -EINVAL;

	if (strcmp(command, "reset") == 0) {
		/* Full hardware reset */
		ops->reset();
		pr_info("hardware reset via sysfs\n");
	} else if (sscanf(buf, "bypass_top %d", &bypass) == 1) {
		/* Bypass all channels with parameter control */
		if (hw_ops->bypass_top) {
			mutex_lock(&gpu_avbc_mutex);
			hw_ops->bypass_top(bypass != 0);
			mutex_unlock(&gpu_avbc_mutex);
			pr_info("bypass all channels %s via sysfs\n",
				bypass ? "enabled" : "disabled");
		} else {
			pr_err("bypass top not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "bypass_channel %d %d", &channel_id, &bypass) == 2) {
		/* Bypass/unbypass specific channel with parameter control */
		if (channel_id < 0 || channel_id >= g_max_channels) {
			pr_err("invalid channel id %d for bypass\n", channel_id);
			return -EINVAL;
		}

		if (!g_channels[channel_id].active) {
			pr_err("channel %d not active\n", channel_id);
			return -EINVAL;
		}

		if (hw_ops->bypass_channel) {
			mutex_lock(&gpu_avbc_mutex);
			hw_ops->bypass_channel(channel_id, bypass != 0);
			g_channels[channel_id].bypass = (bypass != 0);
			mutex_unlock(&gpu_avbc_mutex);
			pr_info("channel %d bypass %s via sysfs\n",
				channel_id, bypass ? "enabled" : "disabled");
		} else {
			pr_err("bypass_channel not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "reset_channel %d", &channel_id) == 1) {
		/* Reset specific channel */
		if (channel_id < 0 || channel_id >= g_max_channels) {
			pr_err("invalid channel id %d for reset\n", channel_id);
			return -EINVAL;
		}

		if (!g_channels[channel_id].active) {
			pr_err("channel %d not active\n", channel_id);
			return -EINVAL;
		}

		if (hw_ops->reset_channel) {
			mutex_lock(&gpu_avbc_mutex);
			hw_ops->reset_channel(channel_id);
			mutex_unlock(&gpu_avbc_mutex);
			pr_info("channel %d reset via sysfs\n", channel_id);
		} else {
			pr_err("reset_channel not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "bypass_dummy %x %x", &dummy_y, &dummy_uv) == 2) {
		/* Set bypass dummy data */
		if (hw_ops->set_bypass_dummy) {
			mutex_lock(&gpu_avbc_mutex);
			hw_ops->set_bypass_dummy(dummy_y, dummy_uv);
			mutex_unlock(&gpu_avbc_mutex);
			pr_info("bypass dummy data set: Y=0x%08x, UV=0x%08x\n",
				dummy_y, dummy_uv);
		} else {
			pr_err("set_bypass_dummy not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (strcmp(command, "dump_regs") == 0) {
		/* Dump hardware registers */
		if (hw_ops->dump_regs) {
			hw_ops->dump_regs();
			pr_info("hardware registers dumped\n");
		} else {
			pr_err("dump_regs not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (strcmp(command, "dump_fake_addr") == 0) {
		/* Dump fake addr status */
		if (hw_ops->dump_fake_addr) {
			hw_ops->dump_fake_addr();
			pr_info("fake addr status dumped\n");
		} else {
			pr_err("dump_fake_addr not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "hw_enable %d", &hw_enable) == 1) {
		/* Enable/disable hardware */
		if (hw_ops->hw_enable) {
			mutex_lock(&gpu_avbc_mutex);
			hw_ops->hw_enable(hw_enable != 0);
			mutex_unlock(&gpu_avbc_mutex);
			pr_info("hardware %s via sysfs\n",
				hw_enable ? "enabled" : "disabled");
		} else {
			pr_err("hw_enable not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "dynamic_enable_hw %d", &hw_enable) == 1) {
		/* Enable/disable dynamic enable hardware */
		g_hw_caps[g_active_hw_type].dynamic_enable_hw = !!hw_enable;
		pr_info("dynamic_enable_hw %s via sysfs\n",
			hw_enable ? "enabled" : "disabled");
	} else if (sscanf(buf, "bind_channel %d %d %d %d %d %llx %d",
			  &channel_id, &width, &height, &width_avbc, &height_avbc,
			  &addr_avbc, &format) == 7) {
		/* Bind channel for debugging */
		/* Note: This is a simplified version for debugging only */
		/* In real usage, dmabuf and fake_addr would be properly handled */
		if (hw_ops->bind_channel) {
			if (channel_id < 0 || channel_id >= g_max_channels) {
				pr_err("invalid channel id %d\n", channel_id);
				return -EINVAL;
			}

			/* Allocate fake address */
			fake_addr = hw_ops->alloc_fake_addr(0);

			mutex_lock(&gpu_avbc_mutex);
			ret = hw_ops->bind_channel(channel_id, width, height,
						  width_avbc, height_avbc,
						  addr_avbc, fake_addr, format);
			if (ret == 0) {
				/* Update channel state */
				g_channels[channel_id].active = true;
				g_channels[channel_id].bypass = false;
				g_channels[channel_id].width = width;
				g_channels[channel_id].height = height;
				g_channels[channel_id].width_avbc = width_avbc;
				g_channels[channel_id].height_avbc = height_avbc;
				g_channels[channel_id].avbc_addr = addr_avbc;
				g_channels[channel_id].fake_addr = fake_addr;
				g_channels[channel_id].format = format;
				g_channels[channel_id].hw_type = g_active_hw_type;
				g_channels[channel_id].dmabuf = NULL; /* No dmabuf for debug */
			}
			mutex_unlock(&gpu_avbc_mutex);

			if (ret == 0) {
				pr_info("channel %d bound via sysfs: %dx%d avbc %dx%d addr 0x%llx format %d\n",
					channel_id, width, height, width_avbc, height_avbc,
					addr_avbc, format);
			} else {
				pr_err("bind_channel failed: %d\n", ret);
				return ret;
			}
		} else {
			pr_err("bind_channel not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "unbind_channel %d", &channel_id) == 1) {
		/* Unbind channel by index */
		if (channel_id < 0 || channel_id >= g_max_channels) {
			pr_err("invalid channel id %d\n", channel_id);
			return -EINVAL;
		}

		if (!g_channels[channel_id].active) {
			pr_err("channel %d not active\n", channel_id);
			return -EINVAL;
		}

		if (hw_ops->unbind_channel_by_index) {
			mutex_lock(&gpu_avbc_mutex);
			hw_ops->unbind_channel_by_index(channel_id);
			g_channels[channel_id].active = false;
			g_channels[channel_id].dmabuf = NULL;
			g_channels[channel_id].bypass = false;
			mutex_unlock(&gpu_avbc_mutex);
			pr_info("channel %d unbound via sysfs\n", channel_id);
		} else {
			pr_err("unbind_channel_by_index not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else if (sscanf(buf, "update_channel %d %d %llx",
			  &channel_id, &parameter1, &fake_addr) == 3) {
		/* Update channel configuration */
		if (channel_id < 0 || channel_id >= g_max_channels) {
			pr_err("invalid channel id %d\n", channel_id);
			return -EINVAL;
		}

		if (!g_channels[channel_id].active) {
			pr_err("channel %d not active\n", channel_id);
			return -EINVAL;
		}

		if (hw_ops->update_channel_by_index) {
			union gpu_avbc_config_data config_data;

			config_type = (enum gpu_avbc_config_type)parameter1;

			if (config_type < GPU_AVBC_CONFIG_WIDTH ||
				config_type > GPU_AVBC_CONFIG_FORMAT) {
				pr_err("invalid config type %d (0-5)\n", config_type);
				return -EINVAL;
			}
			if (config_type == GPU_AVBC_CONFIG_ADDR)
				config_data.dma_addr = fake_addr;
			else
				config_data.u32_val = (u32)fake_addr;

			mutex_lock(&gpu_avbc_mutex);
			ret = hw_ops->update_channel_by_index(channel_id,
							      config_type,
							      config_data);
			if (ret == 0) {
				/* Update local state */
				switch (config_type) {
				case GPU_AVBC_CONFIG_WIDTH: /* width */
					g_channels[channel_id].width = config_data.u32_val;
					break;
				case GPU_AVBC_CONFIG_HEIGHT: /* height */
					g_channels[channel_id].height = config_data.u32_val;
					break;
				case GPU_AVBC_CONFIG_WIDTH_AVBC: /* width_avbc */
					g_channels[channel_id].width_avbc = config_data.u32_val;
					break;
				case GPU_AVBC_CONFIG_HEIGHT_AVBC: /* height_avbc */
					g_channels[channel_id].height_avbc = config_data.u32_val;
					break;
				case GPU_AVBC_CONFIG_ADDR: /* addr */
					g_channels[channel_id].avbc_addr = config_data.dma_addr;
					break;
				case GPU_AVBC_CONFIG_FORMAT: /* format */
					g_channels[channel_id].format = config_data.u32_val;
					break;
				default:
					pr_err("invalid config type %d\n", config_type);
					/* Defensive: cannot happen after range check above */
					break;
				}
			}
			mutex_unlock(&gpu_avbc_mutex);

			if (ret == 0) {
				pr_info("channel %d config %d updated to 0x%llx via sysfs\n",
					channel_id, config_type, fake_addr);
			} else {
				pr_err("update_channel failed: %d\n", ret);
				return ret;
			}
		} else {
			pr_err("update_channel_by_index not supported by hardware\n");
			return -EOPNOTSUPP;
		}
	} else {
		pr_err("unknown debug command: %s\n", command);
		pr_info("Available commands:\n");
		pr_info("  reset		    - Reset all hardware\n");
		pr_info("  hw_enable <0/1>	  - Enable/disable HW (0/1)\n");
		pr_info("  dynamic_enable_hw <0/1>  - dynamic Enable/disable HW (0/1)\n");
		pr_info("  bypass_top <0/1>	 - Bypass all channels (0=disable, 1=enable)\n");
		pr_info("  bypass_channel <id> <0/1> - Bypass/unbypass channel\n");
		pr_info("  reset_channel <id>       - Reset specific channel\n");
		pr_info("  bypass_dummy <y> <uv>    - Set bypass dummy data (hex)\n");
		pr_info("  dump_regs		- Dump hardware registers\n");
		pr_info("  dump_fake_addr	- Dump fake addr\n");
		pr_info("  bind_channel <id> <w> <h> <w_avbc> <h_avbc> <addr> <fmt>\n");
		pr_info("			    - Bind channel (debug only)\n");
		pr_info("  unbind_channel <id>      - Unbind channel by index\n");
		pr_info("  update_channel <id> <cfg> <val> - Update channel config\n");
		pr_info("			    cfg: 0=width,1=height,2=w_avbc,\n");
		pr_info("				 3=h_avbc,4=addr,5=format\n");
		return -EINVAL;
	}

	return count;
}

static DEVICE_ATTR_RO(version);
static DEVICE_ATTR_RO(channels);
static DEVICE_ATTR_RW(debug);

static struct device_attribute *gpu_avbc_dev_attrs[] = {
	&dev_attr_version,
	&dev_attr_channels,
	&dev_attr_debug,
	NULL,
};

int gpu_avbc_sysfs_init(struct device *parent)
{
	struct device *dev;
	int i;

	if (!enable_sysfs)
		return 0;

	gpu_avbc_class = class_create("gpu_avbc");
	if (IS_ERR(gpu_avbc_class))
		return PTR_ERR(gpu_avbc_class);

	dev = device_create(gpu_avbc_class, parent, 0, NULL, "gpu_avbc0");
	if (IS_ERR(dev)) {
		class_destroy(gpu_avbc_class);
		gpu_avbc_class = NULL;
		return PTR_ERR(dev);
	}

	for (i = 0; gpu_avbc_dev_attrs[i]; i++) {
		if (device_create_file(dev, gpu_avbc_dev_attrs[i]))
			pr_err("failed to create sysfs attr %d\n", i);
	}

	pr_info("sysfs initialized\n");
	return 0;
}

void gpu_avbc_sysfs_exit(void)
{
	if (gpu_avbc_class) {
		device_destroy(gpu_avbc_class, MKDEV(0, 0));
		class_destroy(gpu_avbc_class);
		gpu_avbc_class = NULL;
		pr_info("sysfs exited\n");
	}
}
