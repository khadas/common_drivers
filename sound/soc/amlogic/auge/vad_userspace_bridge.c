// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/kernel.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/sched.h>
#include <linux/wait.h>

#include "vad.h"
#include "vad_userspace_bridge.h"

#define SECOND_ENGINE_STR_DEVICE_NAME "vad_str_second_engine"

static DECLARE_WAIT_QUEUE_HEAD(vad_second_engine_wait);
static struct vad_second_engine g_vad_second_engine;

int vad_get_second_engine_status(void)
{
	return g_vad_second_engine.status;
}

void vad_set_second_engine_status(int state)
{
	g_vad_second_engine.status = state;
	wake_up_interruptible(&vad_second_engine_wait);
	pr_info("%s line is %d state = %d\n", __func__, __LINE__, g_vad_second_engine.status);
}

static ssize_t vad_second_engine_read(struct file *file,
	char __user *buf, size_t size, loff_t *offset)
{
	int ret = 0;
	struct wait_queue_entry wait;

	/*
	 * Open-coded wait_event_interruptible(). The success path must
	 * still test prepare_to_wait_event()'s return: a pending signal
	 * is ignored once the condition is already true.
	 * init_wait_entry() installs autoremove_wake_function in vmlinux.
	 * DEFINE_WAIT() would reference it from this module, and that symbol
	 * is not on the Amlogic KMI list.
	 */
	might_sleep();
	init_wait_entry(&wait, 0);
	for (;;) {
		if (vad_get_second_engine_status() == SECONED_ENGINE_PENDING)
			break;
		ret = prepare_to_wait_event(&vad_second_engine_wait, &wait,
					    TASK_INTERRUPTIBLE);
		if (ret &&
		    vad_get_second_engine_status() != SECONED_ENGINE_PENDING) {
			finish_wait(&vad_second_engine_wait, &wait);
			pr_info("%s %d interrupted, ret = %d\n", __func__, __LINE__, ret);
			return ret;
		}
		if (vad_get_second_engine_status() == SECONED_ENGINE_PENDING)
			break;
		schedule();
	}
	finish_wait(&vad_second_engine_wait, &wait);

	ret = copy_to_user(buf, &g_vad_second_engine.status, 4);
	pr_info("%s %d status = %d\n", __func__, __LINE__, g_vad_second_engine.status);
	if (ret)
		return -EFAULT;

	return 4;
}

static ssize_t vad_second_engine_write(struct file *file,
	const char __user *buf, size_t size, loff_t *p)
{
	int status;

	if (size > 4)
		size = 4;
	if (size <= 0)
		return -EINVAL;

	if (copy_from_user(&status, buf, size))
		return -EINVAL;

	vad_set_second_engine_status(status);
	pr_info("%s %d status = %d\n", __func__, __LINE__, g_vad_second_engine.status);
	if (g_vad_second_engine.status == SECONED_ENGINE_WAKE)
		vad_key_report();

	g_vad_second_engine.status = SECONED_ENGINE_NONE;
	return size;
}

static unsigned int vad_second_engine_poll(struct file *fp, poll_table *wait)
{
	poll_wait(fp, &vad_second_engine_wait, wait);
	return vad_get_second_engine_status() == SECONED_ENGINE_PENDING ?  POLLIN | POLLRDNORM : 0;
}

static const struct file_operations vad_second_engine_fops = {
	.owner = THIS_MODULE,
	.read = vad_second_engine_read,
	.write = vad_second_engine_write,
	.poll  = vad_second_engine_poll,
};

static struct miscdevice vad_second_engine_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = SECOND_ENGINE_STR_DEVICE_NAME,
	.fops = &vad_second_engine_fops,
	.mode = 0666,
};

int vad_second_engine_module_init(void)
{
	int ret;

	g_vad_second_engine.status = SECONED_ENGINE_NONE;
	ret = misc_register(&vad_second_engine_misc);
	if (ret) {
		pr_err("%s %d register failed\n", __func__, __LINE__);
		return ret;
	}

	return ret;
}

void vad_second_engine_module_exit(void)
{
	pr_err("%s %d register failed\n", __func__, __LINE__);
	misc_deregister(&vad_second_engine_misc);
}
