/*******************************************************************************
 * Copyright (C) 2021 Amlogic, Inc. All rights reserved.
 ******************************************************************************/

/*****************************************************************************/
/**
 *
 * @file adlak_fops.c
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
#include "adlak_api.h"
#include "adlak_common.h"
#include "adlak_context.h"
#include "adlak_device.h"
#include "adlak_mm.h"
#include "adlak_queue.h"
#include "adlak_submit.h"
#include "adlak_addon.h"
/************************** Constant Definitions *****************************/

/**************************** Type Definitions *******************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Variable Definitions *****************************/

/************************** Function Prototypes ******************************/

static int drv_open(struct inode *inode, struct file *filp) {
    int                   ret     = 0;
    struct adlak_device * padlak  = NULL;
    struct adlak_context *context = NULL;
#if ADLAK_DEBUG
    g_adlak_log_level = g_adlak_log_level_pre;
#endif
    AML_LOG_DEBUG("%s", __func__);
    padlak = container_of(filp->f_op, struct adlak_device, fops);
    adlak_os_mutex_lock(&padlak->dev_mutex);
    ret = adlak_create_context(padlak, &context);
    adlak_os_mutex_unlock(&padlak->dev_mutex);
    if (ret) {
        return ret;
    } else {
        filp->private_data = context;
    }

    /* success */
    return ret;
}

static long drv_ioctl(struct file *filp, unsigned int ioctl_code, unsigned long arg) {
    void __user *const                   udata  = (void __user *)arg;
    int                                  ret    = 0;
    int                                  cp_ret = 0;
    struct adlak_buf_req                 buf_req;
    struct adlak_network_desc            net_reg_desc;
    struct adlak_context *               context = filp->private_data;
    struct adlak_device *                padlak  = context->padlak;
    struct adlak_network_del_desc        net_unreg_dec;
    struct adlak_network_invoke_desc     invoke_desc;
    struct adlak_network_invoke_del_desc uninvoke_desc;
    struct adlak_get_stat_desc           stat_desc;
    struct adlak_buf_flush               flush_desc;
    struct adlak_extern_buf_info         ext_buf_attach;
    struct adlak_profile_cfg_desc        profile_cfg;
    struct adlak_context_attribute       context_attr;
    uint64_t                             mem_handle;
    u_long                               size;
    struct adlak_networks_desc           nets_reg_desc;
    struct adlak_mem_available           mem_avail;
    uint32_t                             val_u32;
    void *                               ptr;
    struct adlak_copy_arg                argp;

    /*sh nn team */
    struct adlak_dev_info_get_req        dev_info_get;
    struct adlak_dev_info_set_req        dev_info_set;

#ifdef CONFIG_ADLAK_TEE
    struct adlak_tee_network_desc        tee_net_reg_desc;
    struct adlak_tee_network_invoke_desc tee_invoke_desc;
    struct adlak_tee_query_addr          tee_query_addr;
    struct adlak_tee_protect_addr        tee_protect_addr;
#endif
    AML_LOG_DEBUG("%s", __func__);

    size = (ioctl_code & IOCSIZE_MASK) >> IOCSIZE_SHIFT;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
    if (!adlak_access_ok(udata, size)) return ERR(EFAULT);
#else
    if (ioctl_code & IOC_IN) {
        if (!adlak_access_ok(VERIFY_READ, udata, size)) return ERR(EFAULT);
    }
    if (ioctl_code & IOC_OUT) {
        if (!adlak_access_ok(VERIFY_WRITE, udata, size)) return ERR(EFAULT);
    }
#endif

    switch (ioctl_code) {
        case ADLAK_IOCTL_QUERYCAP:
            AML_LOG_DEBUG("ADLAK_IOCTL_QUERYCAP");
            /* If the user provided a NULL pointer then simply return the
             * size of the data.
             * If they provided a valid pointer then copy the data to them.
             */
            if (!udata) {
                ret = padlak->dev_caps.size;
            } else {
                adlak_mem_usage_update(padlak);
                /* copy cap info/errcode to user for reference */
                cp_ret = copy_to_user(udata, padlak->dev_caps.data, padlak->dev_caps.size);
                if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                    ret = cp_ret;
                }
            }
            break;

        case ADLAK_IOCTL_REQBUF:
            AML_LOG_DEBUG("ADLAK_IOCTL_REQBUF");
            ret = copy_from_user(&buf_req, udata, sizeof(buf_req));
            if (ret) {
                AML_LOG_ERR("buf_req desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_mem_alloc_request(context, &buf_req);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &buf_req, sizeof(buf_req));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }
            break;

        case ADLAK_IOCTL_FREEBUF:
            AML_LOG_DEBUG("ADLAK_IOCTL_FREEBUF");
            ret = copy_from_user(&mem_handle, udata, sizeof(mem_handle));
            if (ret) {
                AML_LOG_ERR("buf_desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_mem_free_request(context, mem_handle);

            adlak_os_mutex_unlock(&padlak->dev_mutex);

            break;

        case ADLAK_IOCTL_ATTACH_EXTERN_BUF:
            AML_LOG_DEBUG("ADLAK_IOCTL_ATTACH_EXTERN_BUF");
            ret = copy_from_user(&ext_buf_attach, udata, sizeof(struct adlak_extern_buf_info));
            if (ret) {
                AML_LOG_ERR("ext_buf_attach desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_ext_mem_attach_request(context, &ext_buf_attach);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &ext_buf_attach, sizeof(struct adlak_extern_buf_info));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }
            break;

        case ADLAK_IOCTL_DETTACH_EXTERN_BUF:
            AML_LOG_DEBUG("ADLAK_IOCTL_DETTACH_EXTERN_BUF");
            ret = copy_from_user(&mem_handle, udata, sizeof(mem_handle));
            if (ret) {
                AML_LOG_ERR("ext_buf_dettach desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_ext_mem_dettach_request(context, mem_handle);

            adlak_os_mutex_unlock(&padlak->dev_mutex);

            break;

        case ADLAK_IOCTL_FLUSH_CACHE:
            AML_LOG_DEBUG("ADLAK_IOCTL_FLUSH_CACHE");
            ret = copy_from_user(&flush_desc, udata, sizeof(struct adlak_buf_flush));
            if (ret) {
                AML_LOG_ERR("flush cache desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_mem_flush_request(context, &flush_desc);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &flush_desc, sizeof(struct adlak_buf_flush));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_REGISTER_NETWORK:

            AML_LOG_DEBUG("ADLAK_IOCTL_REGISTER_NETWORK");
            ret = copy_from_user(&net_reg_desc, udata, sizeof(struct adlak_network_desc));
            if (ret) {
                AML_LOG_ERR("net_reg_desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_net_register_request(context, &net_reg_desc, 0);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &net_reg_desc, sizeof(struct adlak_network_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_REGISTER_NETWORKS:

            AML_LOG_DEBUG("ADLAK_IOCTL_REGISTER_NETWORKS");
            ret = copy_from_user(&nets_reg_desc, udata, sizeof(struct adlak_networks_desc));
            if (ret) {
                AML_LOG_ERR("net_reg_desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_nets_register_request(context, &nets_reg_desc);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &nets_reg_desc, sizeof(struct adlak_networks_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_DESTROY_NETWORK:

            AML_LOG_DEBUG("ADLAK_IOCTL_DESTROY_NETWORK");
            ret = copy_from_user(&net_unreg_dec, udata, sizeof(struct adlak_network_del_desc));
            if (ret) {
                AML_LOG_ERR("net_unreg_dec copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_net_unregister_request(context, &net_unreg_dec);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &net_unreg_dec, sizeof(struct adlak_network_del_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_INVOKE:

            AML_LOG_DEBUG("ADLAK_IOCTL_INVOKE");
            ret = copy_from_user(&invoke_desc, udata, sizeof(struct adlak_network_invoke_desc));
            if (ret) {
                AML_LOG_ERR("invoke desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_invoke_request(context, &invoke_desc);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &invoke_desc, sizeof(struct adlak_network_invoke_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_INVOKE_CANCEL:

            AML_LOG_DEBUG("ADLAK_IOCTL_INVOKE_CANCEL");
            ret =
                copy_from_user(&uninvoke_desc, udata, sizeof(struct adlak_network_invoke_del_desc));
            if (ret) {
                AML_LOG_ERR("uninvoke desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_uninvoke_request(context, &uninvoke_desc);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret =
                copy_to_user(udata, &uninvoke_desc, sizeof(struct adlak_network_invoke_del_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;
        case ADLAK_IOCTL_GET_STAT:

            AML_LOG_DEBUG("ADLAK_IOCTL_GET_STAT");
            ret = copy_from_user(&stat_desc, udata, sizeof(struct adlak_get_stat_desc));
            if (ret) {
                AML_LOG_ERR("stat desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_get_status_request(context, &stat_desc);
            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &stat_desc, sizeof(struct adlak_get_stat_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_PROFILE_CFG:

            AML_LOG_DEBUG("ADLAK_IOCTL_PROFILE_CFG");
            ret = copy_from_user(&profile_cfg, udata, sizeof(struct adlak_profile_cfg_desc));
            if (ret) {
                AML_LOG_ERR("profile_cfg desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_profile_config(context, &profile_cfg);
            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &profile_cfg, sizeof(struct adlak_profile_cfg_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;
        case ADLAK_IOCTL_WAIT_UNTIL_FINISH:

            AML_LOG_DEBUG("ADLAK_IOCTL_WAIT_UNTIL_FINISH");
            ret = copy_from_user(&stat_desc, udata, sizeof(struct adlak_get_stat_desc));
            if (ret) {
                AML_LOG_ERR("stat desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_wait_until_finished(context, &stat_desc);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &stat_desc, sizeof(struct adlak_get_stat_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;
        case ADLAK_IOCTL_SET_CONTEXT_ATTRIBUTE:
            AML_LOG_DEBUG("ADLAK_IOCTL_SET_CONTEXT_ATTRIBUTE");
            ret = copy_from_user(&context_attr, udata, sizeof(struct adlak_context_attribute));
            if (ret) {
                AML_LOG_ERR("stat desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_set_context_attribute(context, &context_attr);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &context_attr, sizeof(struct adlak_context_attribute));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;
        case ADLAK_IOCTL_GET_MEM_AVAILABLE:
            AML_LOG_DEBUG("ADLAK_IOCTL_GET_MEM_AVAILABLE");
            mem_avail.bytes = adlak_os_get_mem_available();
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &mem_avail, sizeof(struct adlak_mem_available));
            if (ERR(NONE) != cp_ret) {
                ret = cp_ret;
            }

            break;
        case ADLAK_IOCTL_GET_INFO:
            AML_LOG_DEBUG("ADLAK_IOCTL_GET_INFO");
            ret = copy_from_user(&dev_info_get, udata, sizeof(struct adlak_dev_info_get_req));
            if (ret) {
                AML_LOG_ERR("dev info get copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_get_dev_info(context, &dev_info_get);
            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &dev_info_get, sizeof(struct adlak_dev_info_get_req));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_SET_INFO:
            AML_LOG_DEBUG("ADLAK_IOCTL_SET_INFO");
            ret = copy_from_user(&dev_info_set, udata, sizeof(struct adlak_dev_info_set_req));
            if (ret) {
                AML_LOG_ERR("dev info set copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_set_dev_info(context, &dev_info_set);
            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &dev_info_set, sizeof(struct adlak_dev_info_set_req));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_GET_REGS_BUFFER_SIZE:
            AML_LOG_DEBUG("ADLAK_IOCTL_GET_REGS_BUFFER_SIZE");
            ret = adlak_hal_get_regs_buf_size(padlak, &val_u32);
            if (copy_to_user((__u32 __user *)arg, &val_u32, sizeof(val_u32))) {
                ret = ERR(EFAULT);
            }
            break;

        case ADLAK_IOCTL_GET_REGS_BUFFER_DATA:
            AML_LOG_DEBUG("ADLAK_IOCTL_GET_REGS_BUFFER_DATA");
            if (copy_from_user(&argp, (void __user *)arg, sizeof(argp))) {
                ret = ERR(EFAULT);
                break;
            }
            if (!access_ok((void __user *)argp.udata, argp.size)) {
                AML_LOG_ERR("illegal user addr %p size %u", argp.udata, argp.size);
                ret = ERR(EINVAL);
                break;
            }
            ret = adlak_hal_get_regs_buf_size(padlak, &val_u32);
            if (argp.size == 0 || argp.size > val_u32 || !argp.udata) {
                ret = ERR(EINVAL);
                break;
            }
            if (!adlak_hal_get_regs_buf_data(padlak, &ptr)) {
                cp_ret = copy_to_user((void __user *)argp.udata, ptr, argp.size);
                if (ERR(NONE) != cp_ret) {
                    ret = cp_ret;
                }
            } else {
                ret = ERR(EINVAL);
            }
            break;

#ifdef CONFIG_ADLAK_TEE
        case ADLAK_IOCTL_REGISTER_TEE_NETWORK:

            AML_LOG_DEBUG("ADLAK_IOCTL_REGISTER_TEE_NETWORK");
            ret = copy_from_user(&tee_net_reg_desc, udata, sizeof(struct adlak_tee_network_desc));
            if (ret) {
                AML_LOG_ERR("tee_net_reg_desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_tee_net_register_request(context, &tee_net_reg_desc);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &tee_net_reg_desc, sizeof(struct adlak_tee_network_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;
        case ADLAK_IOCTL_DESTROY_TEE_NETWORK:

            AML_LOG_DEBUG("ADLAK_IOCTL_DESTROY_TEE_NETWORK");
            ret = copy_from_user(&net_unreg_dec, udata, sizeof(struct adlak_network_del_desc));
            if (ret) {
                AML_LOG_ERR("net_unreg_dec copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_tee_net_unregister_request(context, &net_unreg_dec);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &net_unreg_dec, sizeof(struct adlak_network_del_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_TEE_INVOKE:

            AML_LOG_DEBUG("ADLAK_IOCTL_TEE_INVOKE");
            ret = copy_from_user(&tee_invoke_desc, udata,
                                 sizeof(struct adlak_tee_network_invoke_desc));
            if (ret) {
                AML_LOG_ERR("invoke desc copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_tee_invoke_request(context, &tee_invoke_desc);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret =
                copy_to_user(udata, &tee_invoke_desc, sizeof(struct adlak_tee_network_invoke_desc));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_TEE_QUERY_ADDR:

            AML_LOG_DEBUG("ADLAK_IOCTL_TEE_QUERY_ADDR");
            ret = copy_from_user(&tee_query_addr, udata, sizeof(struct adlak_tee_query_addr));
            if (ret) {
                AML_LOG_ERR("tee_query_addr copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_tee_query_addr(context, &tee_query_addr);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &tee_query_addr, sizeof(struct adlak_tee_query_addr));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;

        case ADLAK_IOCTL_TEE_PROTECT_ADDR:

            AML_LOG_DEBUG("ADLAK_IOCTL_TEE_PROTECT_ADDR");
            ret = copy_from_user(&tee_protect_addr, udata, sizeof(struct adlak_tee_protect_addr));
            if (ret) {
                AML_LOG_ERR("tee_query_addr copy from user failed!");
                ret = ERR(EFAULT);
                break;
            }
            ret = adlak_os_mutex_lock(&padlak->dev_mutex);
            if (ret) {
                break;
            }
            ret = adlak_tee_protect_addr(context, &tee_protect_addr);

            adlak_os_mutex_unlock(&padlak->dev_mutex);
            /* copy buf info/errcode to user for reference */
            cp_ret = copy_to_user(udata, &tee_protect_addr, sizeof(struct adlak_tee_protect_addr));
            if ((ERR(NONE) == ret) && (ERR(NONE) != cp_ret)) {
                ret = cp_ret;
            }

            break;
#endif
        default:
            /*not support command*/
            ret = ERR(ENOTTY);
            break;
    }

    return ret;
}
#ifdef CONFIG_COMPAT
static long drv_ioctl_compat(struct file *filp, unsigned int ioctl_code, unsigned long arg) {
    AML_LOG_DEBUG("%s", __func__);
    return drv_ioctl(filp, ioctl_code, (unsigned long)compat_ptr(arg));
}

#endif
static int drv_mmap(struct file *filp, struct vm_area_struct *vma) {
    int                   ret;
    struct adlak_context *context        = filp->private_data;
    unsigned long         vm_pgoff_store = vma->vm_pgoff;
    uint64_t              uid            = vma->vm_pgoff * ADLAK_PAGE_SIZE;

    AML_LOG_DEBUG("%s uid=0x%lX", __func__, (uintptr_t)uid);

    vma->vm_pgoff = 0;
    ret           = adlak_mem_mmap(context, vma, uid);
    vma->vm_pgoff = vm_pgoff_store;
    return ret;
}
unsigned int drv_poll(struct file *filp, struct poll_table_struct *wait) {
    unsigned int            mask    = 0;
    struct adlak_context *  context = filp->private_data;
    struct adlak_device *   padlak;
    struct adlak_task *     ptask     = NULL;
    struct adlak_task *     ptask_tmp = NULL;
    struct adlak_workqueue *pwq;

    AML_LOG_DEBUG("%s", __func__);
    if (!context) {
        goto end;
    }
    padlak = context->padlak;
    pwq    = &padlak->queue;
    /*Add to wait queue*/
    poll_wait(filp, (wait_queue_head_t *)context->wait, wait);
    /*check whether the current net_id task is complete*/
    adlak_os_mutex_lock(&context->context_mutex);

    adlak_os_mutex_lock(&pwq->wq_mutex);
    list_for_each_entry_safe(ptask, ptask_tmp, &pwq->finished_list, head) {
        if (ptask) {
            {
                mask = POLLPRI;
#ifdef CONFIG_ADLAK_DEBUG_INNNER
                adlak_dbg_inner_update(context, "poll to umd");
#endif
                break;
            }
        }
    }
    adlak_os_mutex_unlock(&pwq->wq_mutex);
    adlak_os_mutex_unlock(&context->context_mutex);
end:
    return mask;
}

static int drv_release(struct inode *inode, struct file *filp) {
    int                   ret     = ERR(NONE);
    struct adlak_device * padlak  = NULL;
    struct adlak_context *context = filp->private_data;
    padlak                        = context->padlak;

    AML_LOG_DEBUG("%s", __func__);
    ret = adlak_destroy_context(padlak, context);
    if (ERR(NONE) != ret) {
        goto err_handle;
    }
    filp->private_data = NULL;

err_handle:
    /* no handler */
    return ret;
}

static int adlak_register_fops(struct adlak_device *padlak) {
    AML_LOG_DEBUG("%s", __func__);
    padlak->fops.owner          = THIS_MODULE;
    padlak->fops.open           = &drv_open;
    padlak->fops.release        = &drv_release;
    padlak->fops.poll           = &drv_poll;
    padlak->fops.unlocked_ioctl = &drv_ioctl;
#ifdef CONFIG_COMPAT
    padlak->fops.compat_ioctl = &drv_ioctl_compat;
#endif

    padlak->fops.mmap = &drv_mmap;

    return 0;
}