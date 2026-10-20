// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

/*#define DEBUG*/

#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/poll.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/init.h>
#include <linux/sched.h>
#include <linux/wait.h>
#include <linux/dcache.h>
#include <linux/err.h>
#include <linux/string.h>
#include <asm/fcntl.h>
#include <asm/processor.h>
#include <asm/uaccess.h>
#include <linux/thread_info.h>
#include <linux/vmalloc.h>
#include <linux/amlogic/major.h>
#include <linux/amlogic/vad_api.h>
#include <linux/seq_file.h>
#include <linux/list.h>
#include <linux/highmem.h>
#include <linux/file.h>

#include "vad_open.h"
#include "vad_open_userspace_bridge.h"

static DEFINE_MUTEX(asr_buf_mutex);

#define ASR_DUMP_DATA_SIZE			(4 * 1024 * 1024)
#define DEVICE_NAME					"asr_dump_data"
#define CLASS_NAME					"asr"

#define PERIOD_FRAMES				(IVW_FIXED_WRITE_BUF_LEN / 2)
#define ASR_FRAME_SIZE				(2)
#define ASR_VAD_DEBUG_TIMEOUT_CNT	(200)

#define ASR_IOC_TYPE							'C'
#define ASR_IOC_TYPE_GET_ASR_DATA_SIZE					0
#define ASR_IOC_TYPE_RESET_ASR_DATA					1

#define ASR_IOC_TYPE_CMD_GET_ASR_DATA_SIZE				\
		_IOR(ASR_IOC_TYPE, ASR_IOC_TYPE_GET_ASR_DATA_SIZE, unsigned int)
#define ASR_IOC_TYPE_CMD_RESET_ASR_DATA			\
		_IO(ASR_IOC_TYPE, ASR_IOC_TYPE_RESET_ASR_DATA)

enum E_AUDIO_VAD_DEBUG_MODE {
	E_AUDIO_VAD_DEBUG_MODE_NONE				= 0,
	E_AUDIO_VAD_DEBUG_MODE_CLEAR_DATA		= 1,
	E_AUDIO_VAD_DEBUG_MODE_TIMEOUT			= 2,
	E_AUDIO_VAD_DEBUG_MODE_ENALBE_LOG		= 3,
};

static int g_audio_vad_debug_mode = E_AUDIO_VAD_DEBUG_MODE_ENALBE_LOG;

static struct class				*g_asr_class;
static struct device			*g_asr_device;
static int						g_asr_major;
static char						*g_asr_dump_data;
static char						*g_asr_dump_read_pos;
static char						*g_asr_dump_write_pos;
static bool						g_asr_dump_last_is_write;

// START: message bridge
#define SECOND_ENGINE_COLDBOOT_DEVICE_NAME "vad_second_engine"

static DECLARE_WAIT_QUEUE_HEAD(vad_second_engine_wait);
static struct vad_second_engine g_vad_second_engine;

static int get_second_engine_status(void)
{
	return g_vad_second_engine.status;
}

static void set_second_engine_status(int state)
{
	g_vad_second_engine.status = state;
	wake_up_interruptible(&vad_second_engine_wait);
	pr_info("[%s %d] state = %d\n", __func__, __LINE__, g_vad_second_engine.status);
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
		if (get_second_engine_status() == SECONED_ENGINE_PENDING)
			break;
		ret = prepare_to_wait_event(&vad_second_engine_wait, &wait,
					    TASK_INTERRUPTIBLE);
		if (ret && get_second_engine_status() != SECONED_ENGINE_PENDING) {
			finish_wait(&vad_second_engine_wait, &wait);
			return ret;
		}
		if (get_second_engine_status() == SECONED_ENGINE_PENDING)
			break;
		schedule();
	}
	finish_wait(&vad_second_engine_wait, &wait);

	ret = copy_to_user(buf, &g_vad_second_engine.status, 4);
	pr_info("[%s %d] status = %d\n", __func__, __LINE__, g_vad_second_engine.status);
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

	set_second_engine_status(status);
	pr_info("[%s %d] status = %d\n", __func__, __LINE__, g_vad_second_engine.status);
	if (g_vad_second_engine.status == SECONED_ENGINE_WAKE) {
		pr_info("[%s %d] call vad_key_report\n", __func__, __LINE__);
		vad_open_key_report();
	} else if (g_vad_second_engine.status == SECONED_ENGINE_POWER_KEY_ON) {
		vad_open_handle_powerkey_wakeup();
	} else if (g_vad_second_engine.status == SECONED_ENGINE_RELEASE_RES) {
		pr_info("[%s %d] vad release resource when coldboot wakeup\n", __func__, __LINE__);
		vad_open_release_resource();
	}
	g_vad_second_engine.status = SECONED_ENGINE_NONE;

	return size;
}

static unsigned int vad_second_engine_poll(struct file *fp, poll_table *wait)
{
	poll_wait(fp, &vad_second_engine_wait, wait);
	return get_second_engine_status() == SECONED_ENGINE_PENDING ?  POLLIN | POLLRDNORM : 0;
}

static const struct file_operations vad_second_engine_fops = {
	.owner = THIS_MODULE,
	.read = vad_second_engine_read,
	.write = vad_second_engine_write,
	.poll  = vad_second_engine_poll,
};

static struct miscdevice vad_second_engine_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = SECOND_ENGINE_COLDBOOT_DEVICE_NAME,
	.fops = &vad_second_engine_fops,
	.mode = 0666,
};

int vad_open_userspace_message_module_init(void)
{
	int ret;

	g_vad_second_engine.status = SECONED_ENGINE_NONE;
	ret = misc_register(&vad_second_engine_misc);
	if (ret) {
		pr_err("[%s %d] register failed\n", __func__, __LINE__);
		return ret;
	}

	return ret;
}

void vad_open_userspace_message_module_exit(void)
{
	pr_err("[%s %d] register failed\n", __func__, __LINE__);
	misc_deregister(&vad_second_engine_misc);
}

// END: message bridge

// START: data bridge
/* get avail size of read space */
static size_t get_read_space(char *write_point, char *read_point,
		int buffer_size, int last_is_write)
{
	size_t bytes = 0;

	if (write_point > read_point)
		bytes = write_point - read_point;
	else if (write_point < read_point)
		bytes = buffer_size + write_point - read_point;
	else if (last_is_write)
		bytes = buffer_size;

	return bytes;
}

/* get avail size of write space */
static size_t get_write_space(char *write_point, char *read_point,
		int buffer_size, int last_is_write)
{
	size_t bytes = 0;

	if (write_point > read_point)
		bytes = buffer_size - (write_point - read_point);
	else if (write_point < read_point)
		bytes = read_point - write_point;
	else if (!last_is_write)
		bytes = buffer_size;

	return bytes;
}

/* write to ring buffer */
static int write_to_buffer(char *current_pointer, char *data, int bytes,
		char *start_addr, int total_size)
{
	int left_bytes = start_addr + total_size - current_pointer;

	if (left_bytes >= bytes) {
		memcpy(current_pointer, data, bytes);
	} else {
		memcpy(current_pointer, data, left_bytes);
		memcpy(start_addr, data + left_bytes, bytes - left_bytes);
	}
	return 0;
}

/* update pointer of read or write */
static char *update_pointer(char *current_pointer, int bytes,
		char *start_addr, int total_size)
{
	current_pointer += bytes;

	if (current_pointer >= start_addr + total_size)
		current_pointer -= total_size;
	return current_pointer;
}

/* get asr buffer read space */
static unsigned int get_buffer_read_space(void)
{
	unsigned int read_space = 0;

	mutex_lock(&asr_buf_mutex);
	if (!g_asr_dump_data || !g_asr_dump_read_pos || !g_asr_dump_write_pos) {
		mutex_unlock(&asr_buf_mutex);
		return 0;
	}
	read_space = get_read_space(g_asr_dump_write_pos, g_asr_dump_read_pos,
				ASR_DUMP_DATA_SIZE, g_asr_dump_last_is_write);
	mutex_unlock(&asr_buf_mutex);

	return read_space;
}

static ssize_t asr_copy_data_to_user(char *user, char *buffer, size_t bytes)
{
	ssize_t ret = 0;

	if (copy_to_user(user, buffer, bytes) == 0) {
		ret = bytes;
	} else {
		pr_err("[%s %d] copy_to_user fail.\n", __func__, __LINE__);
		ret = -EFAULT;
	}
	return ret;
}

/* read from ringbuffer to userspace buffer */
static int read_from_buffer_to_user(char *current_pointer, char *buffer, int bytes,
		char *start_addr, int total_size)
{
	int left_bytes = start_addr + total_size - current_pointer;

	if (left_bytes >= bytes) {
		asr_copy_data_to_user(buffer, current_pointer, bytes);
	} else {
		asr_copy_data_to_user(buffer, current_pointer, left_bytes);
		asr_copy_data_to_user(buffer + left_bytes, start_addr, bytes - left_bytes);
	}
	return 0;
}

/* init asr buffer */
static int aml_asr_buffer_init(void)
{
	mutex_lock(&asr_buf_mutex);
	g_asr_dump_read_pos = g_asr_dump_data;
	g_asr_dump_write_pos = g_asr_dump_data;
	g_asr_dump_last_is_write = false;
	if (g_asr_dump_data)
		memset(g_asr_dump_data, 0, ASR_DUMP_DATA_SIZE);
	mutex_unlock(&asr_buf_mutex);
	return 0;
}

/* deinit asr buffer */
static int aml_asr_buffer_deinit(void)
{
	mutex_lock(&asr_buf_mutex);
	g_asr_dump_read_pos = NULL;
	g_asr_dump_write_pos = NULL;
	g_asr_dump_last_is_write = false;
	mutex_unlock(&asr_buf_mutex);
	return 0;
}

/* reset asr ring buffer */
static int aml_asr_buffer_reset(void)
{
	if (!g_asr_dump_data)
		return -1;
	mutex_lock(&asr_buf_mutex);
	memset(g_asr_dump_data, 0, ASR_DUMP_DATA_SIZE);
	g_asr_dump_read_pos = g_asr_dump_data;
	g_asr_dump_write_pos = g_asr_dump_data;
	g_asr_dump_last_is_write = false;
	mutex_unlock(&asr_buf_mutex);
	return 0;
}

/* write data to asr ringbuffer */
static int aml_asr_ringbuffer_write(char *buf, u32 bytes)
{
	int ret = 0;
	//char *write_ptr = NULL;
	const int sample_size = 2; //16 bit
	const int frame_size = 4; //source 2ch,16bit
	const int frame_count = bytes / frame_size;
	int dst_bytes = frame_count * 2 * sample_size; //dst 2ch
	size_t avail_wr_size = 0;
	bool COVER_WRITE = true;
	int real_wr_bytes = 0;
	u8 *dst = NULL;

	if (dst_bytes > 0) {
		dst = vmalloc(dst_bytes * sizeof(u8));
	} else {
		pr_err("[%s %d] vmalloc size invalid!\n", __func__, __LINE__);
		goto out;
	}

	if (!dst) {
		ret = -ENOMEM;
		pr_err("[%s %d] vmalloc fail!\n", __func__, __LINE__);
		goto out;
	}

	if (!g_asr_dump_data) {
		ret = -ENOMEM;
		pr_err("[%s %d] g_asr_dump_data == NULL!\n", __func__, __LINE__);
		goto err;
	}

	mutex_lock(&asr_buf_mutex);

	if (!g_asr_dump_read_pos || !g_asr_dump_write_pos) {
		ret = -ENOMEM;
		pr_err("[%s %d] pos invalid!\n", __func__, __LINE__);
		mutex_unlock(&asr_buf_mutex);
		goto err;
	}

	/* get available write space */
	avail_wr_size = get_write_space(g_asr_dump_write_pos, g_asr_dump_read_pos,
				ASR_DUMP_DATA_SIZE, g_asr_dump_last_is_write);
	if (avail_wr_size < dst_bytes) {
		if (!COVER_WRITE) {
			real_wr_bytes = avail_wr_size;
		} else {
			/* no more than buf total size when cover write */
			real_wr_bytes = dst_bytes <= ASR_DUMP_DATA_SIZE ?
							dst_bytes : ASR_DUMP_DATA_SIZE;
		}
	} else {
		real_wr_bytes = dst_bytes;
	}

	/* write to ring buffer */
	write_to_buffer(g_asr_dump_write_pos, dst, real_wr_bytes,
				g_asr_dump_data, ASR_DUMP_DATA_SIZE);

	/* update write pointer */
	g_asr_dump_write_pos = update_pointer(g_asr_dump_write_pos, real_wr_bytes,
				g_asr_dump_data, ASR_DUMP_DATA_SIZE);

	if (real_wr_bytes)
		g_asr_dump_last_is_write = true;

	/* update rd pointer when cover write happen */
	if (avail_wr_size < dst_bytes && COVER_WRITE)
		g_asr_dump_read_pos = g_asr_dump_write_pos;

	mutex_unlock(&asr_buf_mutex);

err:
	vfree(dst);
out:
	return ret;
}

int aml_asr_write_data(char *buf, u32 frames)
{
	const int sample_size = 2; // 16bit
	const int channel = 2;
	int ret = 0;

	aml_asr_ringbuffer_write(buf, frames * channel * sample_size);
	return ret;
}

static int asr_release(struct inode *inodep, struct file *filep)
{
	return 0;
}

static int asr_open(struct inode *inodep, struct file *filep)
{
	return 0;
}

static ssize_t asr_read(struct file *filep, char *buffer, size_t len, loff_t *offset)
{
	ssize_t ret = 0;
	size_t avail_read_size = 0;
	size_t real_read_size = 0;

	if (!g_asr_dump_data) {
		pr_err("[%s %d] g_asr_dump_data is null\n", __func__, __LINE__);
		ret = -ENOMEM;
		goto out;
	}

	mutex_lock(&asr_buf_mutex);
	if (!g_asr_dump_read_pos || !g_asr_dump_write_pos) {
		pr_err("[%s %d] read or write pos invalid!\n", __func__, __LINE__);
		ret = -EFAULT;
		mutex_unlock(&asr_buf_mutex);
		goto out;
	}

	/* get available read space */
	avail_read_size = get_read_space(g_asr_dump_write_pos, g_asr_dump_read_pos,
				ASR_DUMP_DATA_SIZE, g_asr_dump_last_is_write);
	if (avail_read_size < len)
		real_read_size = avail_read_size;
	else
		real_read_size = len;

	/* read from ringbuffer to user buffer */
	read_from_buffer_to_user(g_asr_dump_read_pos, buffer, real_read_size,
				g_asr_dump_data, ASR_DUMP_DATA_SIZE);

	/* update read pointer */
	g_asr_dump_read_pos = update_pointer(g_asr_dump_read_pos, real_read_size,
				g_asr_dump_data, ASR_DUMP_DATA_SIZE);

	if (real_read_size)
		g_asr_dump_last_is_write = false;

	ret = (ssize_t)real_read_size;
	mutex_unlock(&asr_buf_mutex);
out:
	return ret;
}

static long asr_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	void __user *argp;
	int mcd_nr = -1;
	unsigned int avail_size = 0;

	mcd_nr = _IOC_NR(cmd);
	//pr_info("[%s %d] _IOC_DIR cmd_nr: %d\n", __func__, __LINE__, mcd_nr);

	argp = (void __user *)arg;
	switch (mcd_nr) {
	case ASR_IOC_TYPE_GET_ASR_DATA_SIZE:
		avail_size = get_buffer_read_space();
		if (copy_to_user(argp, &avail_size, sizeof(unsigned int))) {
			pr_err("[%s %d] GET_ASR_DATA_SIZE error!\n", __func__, __LINE__);
			ret = -EFAULT;
		} else {
			//pr_info("[%s %d] get avail size %d\n", __func__, __LINE__, avail_size);
		}
		break;
	case ASR_IOC_TYPE_RESET_ASR_DATA:
		aml_asr_buffer_reset();
		pr_info("[%s %d] RESET_ASR_DATA\n", __func__, __LINE__);
		break;
	default:
		pr_err("[%s %d] not support IOC_DIR cmd_nr: %#x\n", __func__, __LINE__, mcd_nr);
		ret = -EINVAL;
		break;
	}

	return ret;
}

#ifdef CONFIG_COMPAT
static long asr_ioctl_compact_ioctl(struct file *f,
				   unsigned int cmd, unsigned long arg)
{
	arg = (unsigned long)compat_ptr(arg);
	return asr_ioctl(f, cmd, arg);
}
#endif

static const struct file_operations mchar_fops = {
	.open = asr_open,
	.read = asr_read,
	.release = asr_release,
	.unlocked_ioctl = asr_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl	= asr_ioctl_compact_ioctl,
#endif
	.owner = THIS_MODULE,
};

int vad_open_userspace_data_module_init(void)
{
	int ret = 0;

	pr_info("[%s %d] enter\n", __func__, __LINE__);
	g_asr_major = register_chrdev(0, DEVICE_NAME, &mchar_fops);
	if (g_asr_major < 0) {
		pr_err("[%s %d] fail to register g_asr_major number!\n", __func__, __LINE__);
		ret = g_asr_major;
		goto out;
	}

	g_asr_class = class_create(CLASS_NAME);
	if (IS_ERR(g_asr_class)) {
		unregister_chrdev(g_asr_major, DEVICE_NAME);
		ret = PTR_ERR(g_asr_class);
		pr_err("[%s %d] class_create error :%d\n", __func__, __LINE__, ret);
		goto out;
	}

	g_asr_device = device_create(g_asr_class, NULL, MKDEV(g_asr_major, 0), NULL, DEVICE_NAME);
	if (IS_ERR(g_asr_device)) {
		class_destroy(g_asr_class);
		unregister_chrdev(g_asr_major, DEVICE_NAME);
		ret = PTR_ERR(g_asr_device);
		pr_err("[%s %d] device_create error!\n", __func__, __LINE__);
		goto out;
	}

	if (g_audio_vad_debug_mode == E_AUDIO_VAD_DEBUG_MODE_NONE)
		goto out;

	g_asr_dump_data = vmalloc(ASR_DUMP_DATA_SIZE);
	if (!g_asr_dump_data) {
		ret = -ENOMEM;
		pr_err("[%s %d] vmalloc fail!\n", __func__, __LINE__);
		goto out;
	}

	aml_asr_buffer_init();

out:
	return ret;
}

void vad_open_userspace_data_module_exit(void)
{
	pr_info("enter");
	if (g_audio_vad_debug_mode == E_AUDIO_VAD_DEBUG_MODE_NONE)
		return;
	device_destroy(g_asr_class, MKDEV(g_asr_major, 0));
	class_unregister(g_asr_class);
	class_destroy(g_asr_class);
	unregister_chrdev(g_asr_major, DEVICE_NAME);
	if (g_asr_dump_data) {
		vfree(g_asr_dump_data);
		g_asr_dump_data = NULL;
	}

	aml_asr_buffer_deinit();
}

// END: data bridge

