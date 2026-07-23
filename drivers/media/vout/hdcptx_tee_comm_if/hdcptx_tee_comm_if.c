// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/miscdevice.h>
#include <linux/amlogic/media/vout/hdcptx_tee_comm_if.h>

/* ioctl numbers */
enum {
	TEE_HDCP_START,
	TEE_HDCP_KEY_VALIDATE,
	HDCP_DAEMON_LOAD_END,
	HDCP_DAEMON_REPORT,
};

#define TEE_HDCP_IOC_START    _IOW('P', TEE_HDCP_START, int)
#define TEE_HDCP_IOC_VALIDATE_KEY    _IOW('P', TEE_HDCP_KEY_VALIDATE, int)
#define HDCP_DAEMON_IOC_LOAD_END    _IOW('P', HDCP_DAEMON_LOAD_END, int)
#define HDCP_DAEMON_IOC_REPORT    _IOR('P', HDCP_DAEMON_REPORT, int)

static LIST_HEAD(tx_conn_list);
static DEFINE_MUTEX(hdcptx_tee_comm_mutex);

/* for dptx/hdmitx hdcp instance register tee communication interface */
int hdcptx_tee_comm_inst_reg(struct hdcptx_tee_comm_dev *hdcptx_dev)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev_iter = NULL;

	if (!hdcptx_dev)
		return -EINVAL;

	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev_iter, &tx_conn_list, conn_list) {
		if (hdcptx_dev_iter->id == hdcptx_dev->id) {
			/* already register */
			pr_err("hdcptx inst of connector id(%d) already register\n",
				hdcptx_dev->id);
			mutex_unlock(&hdcptx_tee_comm_mutex);
			return -EEXIST;
		}
	}
	pr_debug("hdcptx inst of connector id(%d) register OK\n", hdcptx_dev->id);
	list_add_tail(&hdcptx_dev->conn_list, &tx_conn_list);
	mutex_unlock(&hdcptx_tee_comm_mutex);
	return 0;
}
EXPORT_SYMBOL(hdcptx_tee_comm_inst_reg);

void hdcptx_tee_comm_inst_unreg(struct hdcptx_tee_comm_dev *hdcptx_dev)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev_iter = NULL;

	if (!hdcptx_dev)
		return;
	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev_iter, &tx_conn_list, conn_list) {
		if (hdcptx_dev_iter->id == hdcptx_dev->id) {
			list_del(&hdcptx_dev_iter->conn_list);
			break;
		}
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
}
EXPORT_SYMBOL(hdcptx_tee_comm_inst_unreg);

/* notify hdcptx key load ready information to all connectors */
static void hdcptx_key_load_notify(void)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev_iter = NULL;
	void *inst_data = NULL;

	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev_iter, &tx_conn_list, conn_list) {
		inst_data = hdcptx_dev_iter->inst_data;
		if (hdcptx_dev_iter->ops &&
			hdcptx_dev_iter->ops->hdcptx_key_load_response)
			hdcptx_dev_iter->ops->hdcptx_key_load_response(inst_data);
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
}

/* Note: assume all connectors share the same hdcptx key,
 * so either one connector to validate hdcptx key.
 * This interface is used only on hdmitx21 chips for
 * special project, not used on trunk yet.
 */
static int hdcptx_key_validate(u32 key_type)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev_iter = NULL;
	int key_valid = 0;
	void *inst_data = NULL;

	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev_iter, &tx_conn_list, conn_list) {
		inst_data = hdcptx_dev_iter->inst_data;
		if (hdcptx_dev_iter->ops && hdcptx_dev_iter->ops->hdcptx_key_validate) {
			key_valid = hdcptx_dev_iter->ops->hdcptx_key_validate(inst_data,
				key_type);
			break;
		}
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
	return key_valid;
}

/* Note: only for hdmitx20/hdcptx, respond to hdcp_tx22 daemon load ready.
 * assume there's only one instance of hdmitx20/hdcptx
 */
static void hdcptx_daemon_load_response(void)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev_iter = NULL;
	void *inst_data = NULL;

	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev_iter, &tx_conn_list, conn_list) {
		inst_data = hdcptx_dev_iter->inst_data;
		if (hdcptx_dev_iter->id >= DRM_MODE_CONNECTOR_MESON_HDMIA_A &&
			hdcptx_dev_iter->id <= DRM_MODE_CONNECTOR_MESON_HDMIA_C) {
			if (hdcptx_dev_iter->ops &&
				hdcptx_dev_iter->ops->hdcptx_daemon_load_response) {
				hdcptx_dev_iter->ops->hdcptx_daemon_load_response(inst_data);
				break;
			}
		}
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
}

/* Note: only for hdmitx20/hdcptx hdcp_tx22 daemon get hdcp state.
 * assume there's only one instance of hdmitx20/hdcptx
 */
static int hdcptx_daemon_get_hdcp_state(void)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev = NULL;
	int hdcp_state = 0;
	void *inst_data = NULL;

	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev, &tx_conn_list, conn_list) {
		inst_data = hdcptx_dev->inst_data;
		if (hdcptx_dev->id >= DRM_MODE_CONNECTOR_MESON_HDMIA_A &&
			hdcptx_dev->id <= DRM_MODE_CONNECTOR_MESON_HDMIA_C) {
			if (hdcptx_dev->ops &&
				hdcptx_dev->ops->hdcptx_daemon_get_hdcp_state) {
				hdcp_state =
					hdcptx_dev->ops->hdcptx_daemon_get_hdcp_state(inst_data);
				break;
			}
		}
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
	return hdcp_state;
}

static long hdcptx_tee_communicate_ioctl(struct file *file,
	unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	int key_valid;
	int hdcp_key = 0;
	int hdcp_state = 0;
	void __user *argp = (void __user *)arg;

	switch (cmd) {
	case TEE_HDCP_IOC_START:
		hdcptx_key_load_notify();
		break;
	case TEE_HDCP_IOC_VALIDATE_KEY:
		if (copy_from_user(&hdcp_key, argp, _IOC_SIZE(cmd)))
			return -EINVAL;

		/* 14/1: hdcp1.4 key, 22/2: hdcp2.2 key */
		if (hdcp_key == 14 || hdcp_key == 1)
			key_valid = hdcptx_key_validate(0x1);
		else if (hdcp_key == 22 || hdcp_key == 2)
			key_valid = hdcptx_key_validate(0x2);
		else
			key_valid = 0;
		pr_debug("%lu key valid:%d\n", arg, key_valid);
		ret = copy_to_user((void __user *)arg, (void *)&key_valid, sizeof(key_valid));
		if (ret != 0)
			ret = -EFAULT;
		break;
	case HDCP_DAEMON_IOC_LOAD_END:
		hdcptx_daemon_load_response();
		break;
	case HDCP_DAEMON_IOC_REPORT:
		hdcp_state = hdcptx_daemon_get_hdcp_state();
		ret = copy_to_user((void __user *)arg, (void *)&hdcp_state, sizeof(hdcp_state));
		if (ret != 0)
			ret = -EFAULT;
		break;
	default:
		ret = -EPERM;
		break;
	}
	return ret;
}

/* Note: only for hdmitx20/hdcptx hdcp_tx22 daemon poll if there's hdcp state change.
 * assume there's only one instance of hdmitx20/hdcptx
 */
static unsigned int hdcptx_tee_communicate_poll(struct file *file, poll_table *wait)
{
	struct hdcptx_tee_comm_dev *hdcptx_dev_iter = NULL;
	unsigned int mask = 0;
	void *inst_data = NULL;

	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry(hdcptx_dev_iter, &tx_conn_list, conn_list) {
		inst_data = hdcptx_dev_iter->inst_data;
		if (hdcptx_dev_iter->id >= DRM_MODE_CONNECTOR_MESON_HDMIA_A &&
			hdcptx_dev_iter->id <= DRM_MODE_CONNECTOR_MESON_HDMIA_C) {
			if (hdcptx_dev_iter->ops && hdcptx_dev_iter->ops->hdcptx_daemon_poll_hdcp) {
				mask = hdcptx_dev_iter->ops->hdcptx_daemon_poll_hdcp(inst_data,
					file, wait);
				break;
			}
		}
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
	return mask;
}

static const struct file_operations hdcptx_comm_file_operations = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = hdcptx_tee_communicate_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = hdcptx_tee_communicate_ioctl,
#endif
	.poll = hdcptx_tee_communicate_poll,
};

static struct miscdevice tee_hdcp_misc_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "tee_comm_hdcp",
	.fops = &hdcptx_comm_file_operations,
};

int __init hdcptx_tee_comm_if_init(void)
{
	int ret;

	ret = misc_register(&tee_hdcp_misc_dev);
	if (ret < 0)
		pr_err("hdcptx misc device register fail\n");

	return ret;
}

void __exit hdcptx_tee_comm_if_exit(void)
{
	struct hdcptx_tee_comm_dev *dev_iter, *tmp;

	/* stop new ioctl/poll cmd */
	misc_deregister(&tee_hdcp_misc_dev);
	/* clean list node */
	mutex_lock(&hdcptx_tee_comm_mutex);
	list_for_each_entry_safe(dev_iter, tmp, &tx_conn_list, conn_list) {
		pr_warn("hdcptx_tee_comm_if: force remove leftover instance id=%d\n",
			dev_iter->id);
		list_del(&dev_iter->conn_list);
	}
	mutex_unlock(&hdcptx_tee_comm_mutex);
}
