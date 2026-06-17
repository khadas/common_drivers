/*******************************************************************************
 * Copyright (C) 2021 Amlogic, Inc. All rights reserved.
 ******************************************************************************/

/*****************************************************************************/
/**
 *
 * @file adlak_debugfs.c
 * @brief
 *
 * <pre>
 * MODIFICATION HISTORY:
 *
 * Ver   	Who				Date				Changes
 * ----------------------------------------------------------------------------
 * 1.00a shiwei.sun@amlogic.com	2021/06/05	Initial release
 * </pre>
 *
 ******************************************************************************/

/***************************** Include Files *********************************/
#include "adlak_debugfs.h"

#include "adlak_common.h"
#include "adlak_device.h"
#include "adlak_hal.h"
#include "adlak_io.h"
#include "adlak_platform_config.h"
#include "adlak_submit.h"

#include <linux/debugfs.h>
#include "adlak_addon.h"

/************************** Constant Definitions *****************************/

/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Variable Definitions *****************************/

/************************** Function Prototypes ******************************/

static ssize_t kmd_version_show(struct device *dev, struct device_attribute *attr, char *buf) {
    return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "ADLA Version: %s\n", ADLAK_VERSION);
}

static DEVICE_ATTR_RO(kmd_version);

static ssize_t tasks_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    ASSERT(padlak);

    return adlak_debug_invoke_list_dump(padlak, 0);
}

static DEVICE_ATTR_RO(tasks);

static ssize_t clock_gating_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    ASSERT(padlak);
    if (padlak->is_suspend) {
        return adlak_os_snprintf(buf, MAX_CHAR_SYSFS,
                                 "ADLA is in clock gating state and suspended.\n");
    } else if (padlak->is_reset) {
        return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "ADLA is in reset state and suspended.\n");
    } else {
        return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "ADLA is in normal working state.\n");
    }
    return 0;
}

static ssize_t clock_gating_store(struct device *dev, struct device_attribute *attr,
                                  const char *buf, size_t count) {
    int do_suspend = 0;
    int do_resume  = 0;
#if ADLAK_DEBUG
    struct adlak_device *padlak = dev_get_drvdata(dev);
    ASSERT(padlak);
#endif
    if ((strncmp(buf, "1", 1) == 0)) {
        do_suspend = 1;
    } else if ((strncmp(buf, "0", 1) == 0)) {
        do_resume = 1;
    }
    /*
        if ((!padlak->is_suspend) && adlak_dev_is_idle(padlak) && do_suspend) {
          AML_LOG_DEBUG( "enable clock gating\n");
          adlak_dev_enable_clk_gating(padlak);
          padlak->is_suspend = 1;
        } else if (padlak->is_suspend && do_resume)

    {
       AML_LOG_DEBUG( "disable clock gating\n");
          adlak_dev_disable_clk_gating(padlak);
          padlak->is_suspend = 0;
    }
    */

    return count;
}

static DEVICE_ATTR_RW(clock_gating);

static ssize_t reset_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    ASSERT(padlak);
    return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "This feature is not support temporary.\n");
#if 0
    if (padlak->is_reset) {
        return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "ADLA is in reset state and suspended.\n");
    } else if (padlak->is_suspend) {
        return adlak_os_snprintf(buf, MAX_CHAR_SYSFS,
                                 "ADLA is in clock gating state and suspended.\n");
    } else {
        return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "ADLA is in normal working state.\n");
    }
    return 0;
#endif
}
static ssize_t reset_store(struct device *dev, struct device_attribute *attr, const char *buf,
                           size_t count) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    ASSERT(padlak);
    if ((strncmp(buf, "1", 1) == 0)) {
        pr_info("release ADLA to normal state\n");
        //   adlak_dev_logic_release(padlak);
        //   adlak_dev_enable_interrupt(padlak);
        padlak->is_reset = 0;
    } else if ((strncmp(buf, "0", 1) == 0)) {
        if (!padlak->is_reset) {
            pr_info("reset ADLA\n");
            //  adlak_dev_logic_reset(padlak);
            padlak->is_reset = 1;
        }
    }
    // TODO(shiwei.sun) This api is not implemented
    return count;
}

static DEVICE_ATTR_RW(reset);

static void adlak_sysfs_dump_reg(struct adlak_device *padlak) {
    adlak_hal_dbg_dump_all_regs(padlak);
}

static int adlak_sysfs_read_reg(struct adlak_device *padlak, int argc, char **argv) {
    int reg = 0;
    int r   = 0;

    if (argc < 2 || (!argv) || (!argv[0]) || (!argv[1])) {
        pr_err("Invalid syntax\n");
        return -1;
    }

    r = kstrtoint(argv[1], 0, &reg);
    if (r) {
        pr_err("kstrtoint failed\n");
        return -1;
    }

    if (0 != adlak_hal_dbg_dump_reg(padlak, reg)) {
        pr_info("Invalid parameter\n");
        return -1;
    }
    return 0;
}

static int adlak_sysfs_write_reg(struct adlak_device *padlak, int argc, char **argv) {
    int reg;
    int val;
    int r;

    if ((argc < 3) || (!argv) || (!argv[0]) || (!argv[1]) || (!argv[2])) {
        pr_err("Invalid syntax\n");
        return -1;
    }

    r = kstrtoint(argv[1], 0, &reg);
    if (r) {
        pr_err("kstrtoint failed\n");
        return -1;
    }

    r = kstrtoint(argv[2], 0, &val);
    if (r) {
        pr_err("kstrtoint failed\n");
        return -1;
    }
    if (0 != adlak_hal_dbg_write_reg(padlak, reg, val)) {
        pr_info("Invalid parameter\n");
        return -1;
    }
    return 0;
}
static const char *adlak_reg_help = {
    "Usage:\n"
    "    echo d >  reg;           //dump adlak reg\n"
    "    echo r reg >  reg;       //read adlak reg\n"
    "    echo w reg val > reg;    //write adlak reg\n"};

static ssize_t reg_show(struct device *dev, struct device_attribute *attr, char *buf) {
    return sprintf(buf, "%s\n", adlak_reg_help);
}
static ssize_t reg_store(struct device *dev, struct device_attribute *attr, const char *buf,
                         size_t count) {
    int                  argc;
    char *               buff, *p, *para;
    char *               argv[4];
    char                 cmd;
    struct adlak_device *padlak = dev_get_drvdata(dev);

    ASSERT(padlak);
    buff = kstrdup(buf, ADLAK_GFP_KERNEL);
    p    = buff;
    for (argc = 0; argc < 4; argc++) {
        para = strsep(&p, " ");
        if (!para) break;
        argv[argc] = para;
    }
    if (argc < 1 || argc > 4) goto end;

    cmd = argv[0][0];

    adlak_platform_resume(padlak);
    switch (cmd) {
        case 'r':
        case 'R':
            adlak_sysfs_read_reg(padlak, argc, argv);
            break;
        case 'w':
        case 'W':
            adlak_sysfs_write_reg(padlak, argc, argv);
            break;
        case 'd':
        case 'D':
            adlak_sysfs_dump_reg(padlak);
            break;
        default:
            goto end;
    }
    return count;
end:
    kfree(buff);
    return 0;
}

static DEVICE_ATTR_RW(reg);

static ssize_t dpm_period_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    int count = 0;
    int buf_size = MAX_CHAR_SYSFS;
    ASSERT(padlak);
    if (true == padlak->is_suspend) {
        count = adlak_os_snprintf(buf, buf_size, "Adla power off.\n");
    } else {
        count = adlak_os_snprintf(buf, buf_size, "Adla power on.\n");
    }
    count += adlak_os_snprintf(buf + count, buf_size - count, "Adla dpm period  is %d ms.\n", padlak->queue.dev_inference.dpm_period_set);
    return count;
}
static ssize_t dpm_period_store(struct device *dev, struct device_attribute *attr, const char *buf,
                           size_t count) {
    int res = 0;
    int ret = 0;
    struct adlak_device *padlak = dev_get_drvdata(dev);
    ASSERT(padlak);

    ret = kstrtoint(buf, 0, &res);
    if (ret) {
        pr_err("kstrtoint failed\n");
        return -1;
    }
    pr_info("Adla dpm period : %d ms ->%d ms\n", padlak->queue.dev_inference.dpm_period_set, res);
    padlak->queue.dev_inference.dpm_period_set = res;
    return count;
}
static DEVICE_ATTR_RW(dpm_period);

static ssize_t clk_core_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    int count = 0;
    ASSERT(padlak);
    count += adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "Adla clk core real is %d Hz, set clk is %d Hz.\n",padlak->clk_core_freq_real, padlak->clk_core_freq_set);

    return count;
}
static ssize_t clk_core_store(struct device *dev, struct device_attribute *attr, const char *buf,
                           size_t count) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    uint32_t res                = 0;
    int ret                     = 0;
    ASSERT(padlak);

    ret = kstrtoint(buf, 0, &res);
    if (ret) {
        pr_err("kstrtoint failed\n");
        return -1;
    }

    pr_info("Adla clk core set : %d Hz ->%d Hz\n", padlak->clk_core_freq_set, res);
    ret = adlak_set_clk_core(padlak, res);

    return count;
}
static DEVICE_ATTR_RW(clk_core);

static ssize_t hw_info_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    size_t size                 = 0;
    size = MAX_CHAR_SYSFS;
    return adlak_get_hw_info(padlak,buf,size);
}
static ssize_t hw_info_store(struct device *dev, struct device_attribute *attr, const char *buf,
                           size_t count) {return count;}

static DEVICE_ATTR_RW(hw_info);

extern int adlak_enable_save_context_time;
static ssize_t utilization_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    size_t size                 = 0;
    size = MAX_CHAR_SYSFS;
    return adlak_get_utilization(padlak,buf,size);
}
static ssize_t utilization_store(struct device *dev, struct device_attribute *attr, const char *buf,
                           size_t count) {
   uint32_t res                = 0;
   int ret                     = 0;

   ret = kstrtoint(buf, 0, &res);
   if (ret) {
       pr_err("kstrtoint failed\n");
       return -1;
   }
   if (1 == res) {
    adlak_enable_save_context_time = 1;
   } else {
    adlak_enable_save_context_time = 0;
   }

    return count;
}

static DEVICE_ATTR_RW(utilization);

static ssize_t meminfo_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    size_t size                 = 0;
    size = MAX_CHAR_SYSFS;
    return adlak_get_meminfo(padlak,buf,size);
}
static ssize_t meminfo_store(struct device *dev, struct device_attribute *attr, const char *buf,
                           size_t count) {return count;}

static DEVICE_ATTR_RW(meminfo);

static ssize_t nn_loading_show(struct device *dev, struct device_attribute *attr, char *buf) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    struct adlak_workqueue *pwq = &padlak->queue;
    uint64_t busy_time_us = 0;
    uint64_t percentage = 0;
    adlak_os_ktime_t current_time;
    uint64_t elapsed_us;
    int is_recording = 0;

    adlak_os_spinlock_lock(&pwq->dev_inference.spinlock);
    is_recording = pwq->dev_inference.nn_loading_flag;

    if (is_recording) {
        current_time = adlak_os_ktime_get();
        elapsed_us = adlak_os_ktime_us_delta(current_time, pwq->dev_inference.nn_loading_start_time);
        busy_time_us = pwq->dev_inference.nn_loading_busy_time_us;

        if (elapsed_us > 0) {
            /* Calculate percentage: busy_time_us / elapsed_us * 100 */
            /* But clamp elapsed_us to 1000000 (1 second) for percentage calculation */
            if (elapsed_us > 1000000) {
                elapsed_us = 1000000;
            }
            percentage = (busy_time_us * 100) / elapsed_us;
            if (percentage > 100) {
                percentage = 100;
            }
        }
    } else {
        /* Not recording, return 0 */
        percentage = 0;
    }
    adlak_os_spinlock_unlock(&pwq->dev_inference.spinlock);

    return adlak_os_snprintf(buf, MAX_CHAR_SYSFS, "%llu %% \n", percentage);
}

static ssize_t nn_loading_store(struct device *dev, struct device_attribute *attr, const char *buf,
                                 size_t count) {
    struct adlak_device *padlak = dev_get_drvdata(dev);
    struct adlak_workqueue *pwq = &padlak->queue;
    uint32_t res = 0;
    int ret = 0;

    ret = kstrtoint(buf, 0, &res);
    if (ret) {
        pr_err("kstrtoint failed\n");
        return -1;
    }

    adlak_os_spinlock_lock(&pwq->dev_inference.spinlock);
    if (1 == res) {
        /* Start recording: Reset statistics, set flags, and start time */
        pwq->dev_inference.nn_loading_flag = 1;
        pwq->dev_inference.nn_loading_busy_time_us = 0;
        pwq->dev_inference.nn_loading_start_time = adlak_os_ktime_get();
        pwq->dev_inference.nn_loading_last_check_time = pwq->dev_inference.nn_loading_start_time;
    } else {
        /* Stop recording */
        pwq->dev_inference.nn_loading_flag = 0;
    }
    adlak_os_spinlock_unlock(&pwq->dev_inference.spinlock);

    return count;
}

static DEVICE_ATTR_RW(nn_loading);

static struct attribute *adlak_debug_attrs[] = {
    &dev_attr_tasks.attr,
    &dev_attr_clock_gating.attr,
    &dev_attr_reset.attr,
    &dev_attr_reg.attr,
    &dev_attr_dpm_period.attr,
    &dev_attr_clk_core.attr,
    &dev_attr_hw_info.attr,
    &dev_attr_utilization.attr,
    &dev_attr_meminfo.attr,
    &dev_attr_nn_loading.attr,
    NULL,
};

static const struct attribute_group adlak_debug_attr_group = {
    .name  = "debug",
    .attrs = adlak_debug_attrs,
};

static const struct attribute_group *adlak_attr_groups[] = {
#if 1
    &adlak_debug_attr_group,
#endif
    NULL,
};

int adlak_create_sysfs(void *adlak_device) {
    int                  ret    = 0;
    struct adlak_device *padlak = NULL;
    ASSERT(adlak_device);
    AML_LOG_DEBUG("%s", __func__);
    padlak = (struct adlak_device *)adlak_device;

    device_create_file(padlak->dev, &dev_attr_kmd_version);
    if (sysfs_create_groups(&padlak->dev->kobj, adlak_attr_groups)) {
        pr_err("create groups attribute failed\n");
    }
    return ret;
}

void adlak_destroy_sysfs(void *adlak_device) {
    struct adlak_device *padlak = NULL;
    ASSERT(adlak_device);
    AML_LOG_DEBUG("%s", __func__);
    padlak = (struct adlak_device *)adlak_device;

    device_remove_file(padlak->dev, &dev_attr_kmd_version);
    sysfs_remove_groups(&padlak->dev->kobj, adlak_attr_groups);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 16, 0)
static ssize_t loglevel_show(const struct class *class, const struct class_attribute *attr,
                             char *buf) {
#else
static ssize_t loglevel_show(struct class *class, struct class_attribute *attr, char *buf) {
#endif
    ssize_t len = 0;
    len += sprintf(buf,
                   "Usage:\n"
                   "    echo %d > loglevel;          //set loglevel as LOG_ERR \n"
                   "    echo %d > loglevel;          //set loglevel as LOG_WARN \n"
                   "    echo %d > loglevel;          //set loglevel as LOG_INFO \n"
                   "    echo %d > loglevel;          //set loglevel as LOG_DEBUG \n"
                   "    echo %d > loglevel;          //set loglevel as LOG_DEFAULT \n",
                   LOG_ERR, LOG_WARN, LOG_INFO, LOG_DEBUG, LOG_DEFAULT);
    len += sprintf(buf + len, "\ncurrent loglevel = %d\n", g_adlak_log_level);
    return len;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 16, 0)
static ssize_t loglevel_store(const struct class *class, const struct class_attribute *attr,
                              const char *buf, size_t count) {
#else
static ssize_t loglevel_store(struct class *class, struct class_attribute *attr, const char *buf,
                              size_t count) {
#endif
    int res = 0;
    int ret = 0;
    ret     = kstrtoint(buf, 0, &res);
    if (ret) {
        pr_err("kstrtoint failed\n");
        return -1;
    }
    pr_info("log_level: %d->%d\n", g_adlak_log_level, res);
    g_adlak_log_level = res;
#if ADLAK_DEBUG
    g_adlak_log_level_pre = g_adlak_log_level;
#endif
    return count;
}

static CLASS_ATTR_RW(loglevel);

int adlak_create_class_file(struct class *adlak_class) {
    int ret = 0;
    ASSERT(adlak_class);
    AML_LOG_DEBUG("%s", __func__);

    ret = class_create_file(adlak_class, &class_attr_loglevel);
    if (ret) {
        pr_err("create class attribute %s failed\n", class_attr_loglevel.attr.name);
    }

    return ret;
}

void adlak_destroy_class_file(struct class *adlak_class) {
    ASSERT(adlak_class);
    AML_LOG_DEBUG("%s", __func__);

    class_remove_file(adlak_class, &class_attr_loglevel);
}


/****************************************** debugfs api ******************************************/
static ssize_t adla_debugfs_tasks_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
    return 0;
}
static ssize_t adla_debugfs_tasks_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    int  len                    = 0;
    len = adlak_debug_invoke_list_dump(padlak, 0);

    return len;
}

static ssize_t adla_debugfs_hw_info_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
    return 0;
}
static ssize_t adla_debugfs_hw_info_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[512]               = {0};
    int  len                    = 0;
    len = adlak_get_hw_info(padlak,buf,sizeof(buf));

    return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

static ssize_t adla_debugfs_clk_core_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[128];
    uint32_t value              = 0;
    int ret;
    count = min_t(size_t, count, (sizeof(buf) - 1));
    if (count == 0) {
        return -EINVAL;
    }

    if (copy_from_user(buf, ubuf, count))
        return -EFAULT;

    buf[count -1] = 0;

    ret = sscanf(buf, "%d", &value);
    switch (ret) {
        case 1 :
            pr_info("Adla clk core set : %d Hz ->%d Hz\n", padlak->clk_core_freq_set, value);
            adlak_set_clk_core(padlak, value);
            break;
        default:
            pr_err("Usage:\n"
                   "    echo [val] > clk_core;\n");
            break;
    }

    return count;
}
static ssize_t adla_debugfs_clk_core_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[512]               = {0};
    int  len                    = 0;
    ASSERT(padlak);
    len += adlak_os_snprintf(buf, sizeof(buf), "Adla clk core real is %d Hz, set clk is %d Hz.\n",
        padlak->clk_core_freq_real, padlak->clk_core_freq_set);

    return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

static uint32_t aml_debugfs_reg_offset = 0;

static ssize_t adla_debugfs_reg_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[128]               = {0};
    uint32_t value, offset;
    int ret;
    count = min_t(size_t, count, (sizeof(buf) - 1));
    if (count == 0) {
        return -EINVAL;
    }

    if (copy_from_user(buf, ubuf, count))
        return -EFAULT;

    buf[count -1] = 0;

    if (padlak->is_suspend) {
        adlak_platform_resume(padlak);
    }

/*
    if (padlak->is_suspend) {
        adlak_dpm_stage_adjust(padlak, ADLAK_DPM_STRATEGY_MAX);
    }
*/
    ret = sscanf(buf, "%x %x",&offset, &value);
    switch (ret) {
        case 1:
            aml_debugfs_reg_offset = offset;
            break;
        case 2:
            aml_debugfs_reg_offset = offset;
            if (0 != adlak_hal_dbg_write_reg(padlak, offset, value)) {
                pr_info("Invalid parameter\n");
                goto error;
            }
            break;
        default:
            goto error;
    }
error:
    return count;
}
static ssize_t adla_debugfs_reg_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    struct io_region *region    = padlak->hw_res.preg;
    char buf[512]               = {0};
    int  len                    = 0;

    adlak_platform_resume(padlak);
/*
    if (padlak->is_suspend) {
        adlak_dpm_stage_adjust(padlak, ADLAK_DPM_STRATEGY_MAX);
    }
*/
    if (0 != adlak_hal_dbg_dump_reg(padlak, aml_debugfs_reg_offset)) {
        pr_info("Invalid parameter\n");
        goto error;
    }

    len = adlak_os_snprintf(buf, sizeof(buf), "0x%-6x0x%08x\n",
        aml_debugfs_reg_offset, adlak_read32(region, aml_debugfs_reg_offset));
error:
    return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

static ssize_t adla_debugfs_dpm_period_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[128];
    uint32_t value              = 0;
    int ret;

    count = min_t(size_t, count, (sizeof(buf) - 1));
    if (count == 0) {
        return -EINVAL;
    }

    if (copy_from_user(buf, ubuf, count))
        return -EFAULT;

    buf[count -1] = 0;

    ret = sscanf(buf, "%d", &value);
    switch (ret) {
        case 1 :
            pr_info("Adla dpm period : %d ms ->%d ms\n", padlak->queue.dev_inference.dpm_period_set, value);
            padlak->queue.dev_inference.dpm_period_set = value;
            break;
        default:
            pr_err("Usage:\n"
                   "    echo [val] > dpm_period;\n");
            break;
    }

    return count;
}
static ssize_t adla_debugfs_dpm_period_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[512]               = {0};
    int  len                    = 0;
    uint32_t buf_size           = sizeof(buf);

    if (true == padlak->is_suspend) {
        len = adlak_os_snprintf(buf, buf_size, "Adla power off.\n");
    } else {
        len = adlak_os_snprintf(buf, buf_size, "Adla power on.\n");
    }
    len += adlak_os_snprintf(buf + len, buf_size - len, "Adla dpm period  is %d ms.\n",padlak->queue.dev_inference.dpm_period_set);

    return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

static ssize_t adla_debugfs_utilization_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
   char buf[128];
   uint32_t value              = 0;
   int ret;

   count = min_t(size_t, count, (sizeof(buf) - 1));

   if (copy_from_user(buf, ubuf, count))
       return -EFAULT;

   buf[count -1] = 0;
   ret = sscanf(buf, "%d", &value);
   switch (ret) {
       case 1 :
            if (1 == value) {
                pr_info("Adla utilization enable\n");
                adlak_enable_save_context_time = 1;
            } else {
                pr_info("Adla utilization disable\n");
                adlak_enable_save_context_time = 0;
            }
           break;
       default:
           pr_err("Usage:\n"
                  "    echo [val] > utilization;\n");
           break;
   }

    return count;
}

static ssize_t adla_debugfs_utilization_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = (struct adlak_device *)file->private_data;
    char buf[512]               = {0};
    int  len                    = 0;
    len = adlak_get_utilization(padlak,buf,sizeof(buf));

    return simple_read_from_buffer(ubuf, count, ppos, buf, len);
}

static ssize_t adla_debugfs_meminfo_write(struct file *file, const char __user *ubuf, size_t count, loff_t *ppos)
{
    return 0;
}
static ssize_t adla_debugfs_meminfo_read(struct file *file, char __user *ubuf, size_t count, loff_t *ppos)
{
    struct adlak_device *padlak = file->private_data;
    char *buf;
    int len;

    buf = kmalloc(4096, GFP_KERNEL);
    if (!buf)
        return -ENOMEM;

    len = adlak_get_meminfo(padlak, buf, 4096);

    len = simple_read_from_buffer(ubuf, count, ppos, buf, len);

    kfree(buf);
    return len;
}

#define debugfs_ops_open(a)                                                         \
    static int adla_debugfs_##a##_open(struct inode *inode, struct file *file)      \
    {                                                                               \
        if (inode->i_private)                                                       \
        {                                                                           \
            file->private_data = inode->i_private;                                  \
        }                                                                           \
        return 0;                                                                   \
    }

#define debugfs_ops(a)                                              \
    static const struct file_operations debugfs_##a##_ops = {       \
        .owner      = THIS_MODULE,                                  \
        .open       = adla_debugfs_##a##_open,                      \
        .read       = adla_debugfs_##a##_read,                      \
        .write      = adla_debugfs_##a##_write,                     \
    };

#define debugfs_file(a)                                             \
    debugfs_ops_open(a)                                             \
    debugfs_ops(a)

debugfs_file(tasks);
debugfs_file(hw_info);
debugfs_file(clk_core);
debugfs_file(reg);
debugfs_file(dpm_period);
debugfs_file(utilization);
debugfs_file(meminfo);

struct dentry           *adlak_debugfs_parent;
int adlak_create_debugfs(void *adlak_device) {
    int                  ret    = 0;
    struct adlak_device *padlak = NULL;
    ASSERT(adlak_device);
    AML_LOG_DEBUG("%s", __func__);
    padlak = (struct adlak_device *)adlak_device;

    adlak_debugfs_parent = debugfs_create_dir("adla", NULL);
    if (!adlak_debugfs_parent) {
        pr_err("create adla debugfs dir failed.\n");

        return -1;
    }

    debugfs_create_file("tasks", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_tasks_ops);
    debugfs_create_file("hw_info", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_hw_info_ops);
    debugfs_create_file("clk_core", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_clk_core_ops);
    debugfs_create_file("reg", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_reg_ops);
    debugfs_create_file("dpm_period", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_dpm_period_ops);
    debugfs_create_file("utilization", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_utilization_ops);
    debugfs_create_file("meminfo", 0664, adlak_debugfs_parent, (void *)padlak, &debugfs_meminfo_ops);

    return ret;
}

void adlak_destroy_debugfs(void *adlak_device) {
    struct adlak_device *padlak = NULL;
    ASSERT(adlak_device);
    AML_LOG_DEBUG("%s", __func__);
    padlak = (struct adlak_device *)adlak_device;

    if (adlak_debugfs_parent) {
        debugfs_remove_recursive(adlak_debugfs_parent);
        adlak_debugfs_parent = NULL;
    }
}

