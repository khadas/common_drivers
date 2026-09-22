// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/uaccess.h>
#include <linux/property.h>
#include <linux/mm.h>
#include <linux/platform_device.h>
#ifdef CONFIG_AMLOGIC_EFUSE
#include <linux/amlogic/efuse.h>
#endif
#include <linux/amlogic/key_manage.h>
#include "unifykey.h"
#include "amlkey_if.h"
#include "security_key.h"
#include "normal_key.h"

#define SECURESTORAGE_HEAD_SIZE		(256)
#define SECURESTORAGE_WHOLE_SIZE		(0x40000)

#define SECUREKEY_SIZE		SECURESTORAGE_WHOLE_SIZE

static DEFINE_MUTEX(securekey_lock);
static u8 *securekey_prebuf;

struct storagekey_info_t {
	u8  *buffer;
	u32 size;
};

static struct storagekey_info_t storagekey_info = {
	.buffer = NULL,
	/* default size */
	.size = SECURESTORAGE_WHOLE_SIZE,
};

static struct unifykey_storage_ops ops;
static struct unifykey_type unifykey_types = {
	.ops = &ops,
};

static inline
int is_valid_unifykey_storage_type(u32 storage_type)
{
	if (storage_type == UNIFYKEY_STORAGE_TYPE_INVALID ||
	    storage_type >= UNIFYKEY_STORAGE_TYPE_MAX) {
		return 0;
	}

	return 1;
}

int register_unifykey_types(struct unifykey_type *uk_type)
{
	u32 type;
	int ret = 0;

	type = uk_type->storage_type;

	if (!is_valid_unifykey_storage_type(type)) {
		ret = -EINVAL;
		goto error;
	}

	if (is_valid_unifykey_storage_type(unifykey_types.storage_type)) {
		ret = -EBUSY;
		goto error;
	}

	if (!uk_type->ops || !unifykey_types.ops) {
		ret = -EINVAL;
		goto error;
	}

	unifykey_types.storage_type = uk_type->storage_type;
	unifykey_types.ops->read = uk_type->ops->read;
	unifykey_types.ops->write = uk_type->ops->write;

error:
	if (ret)
		pr_err("register unifykey types failed: %d\n", ret);
	return ret;
}
EXPORT_SYMBOL(register_unifykey_types);

/**
 *1.init
 * return ok 0, fail 1
 */
static s32 _amlkey_init(u8 *seed, u32 len, int encrypt_type)
{
	s32	ret = 0;
	u32	actual_size = 0;
	struct unifykey_type *uk_type;
	u8	*storagekey_buf = NULL;

	if (storagekey_info.buffer)
		goto error;

	/* get buffer from bl31 */
	storagekey_info.buffer = secure_storage_getbuf(&storagekey_info.size);
	if (!storagekey_info.buffer) {
		ret = -1;
		goto error;
	}

	/* fullfill key infos from storage. */
	if (!is_valid_unifykey_storage_type(unifykey_types.storage_type)) {
		ret = -2;
		goto error;
	}

	uk_type = &unifykey_types;
	if (!uk_type->ops || unlikely(!uk_type->ops->read)) {
		ret = -3;
		goto error;
	}

	/* Get linear address, and read key from storage. */
	storagekey_buf = kmalloc(storagekey_info.size, GFP_KERNEL);
	if (!storagekey_buf) {
		ret = -4;
		goto error;
	}
	memset(storagekey_buf, 0, storagekey_info.size);
	ret = uk_type->ops->read(storagekey_buf,
				 storagekey_info.size,
				 &actual_size);
	if (ret) {
		memset(storagekey_info.buffer, 0, SECURESTORAGE_HEAD_SIZE);
		storagekey_info.buffer = NULL;
		ret = -5;
		goto _out;
	}

	if (actual_size >= (1U << 20)) {
		memset(storagekey_info.buffer, 0, SECURESTORAGE_HEAD_SIZE);
		storagekey_info.buffer = NULL;
		ret = -6;
		goto _out;
	}

	memcpy(storagekey_info.buffer, storagekey_buf, storagekey_info.size);

	storagekey_info.size = min_t(int, actual_size, storagekey_info.size);
	pr_info("buffer = 0x%lx, size = 0x%0x!\n", (long)storagekey_info.buffer,
		storagekey_info.size);

_out:
	kfree(storagekey_buf);

error:
	if (ret)
		pr_err("amlkey init failed: %d\n", ret);
	return ret;
}

int securekey_prebuf_init(void)
{
	securekey_prebuf = kmalloc(SECUREKEY_SIZE, GFP_KERNEL);
	if (!securekey_prebuf)
		return -ENOMEM;

	return 0;
}

void securekey_prebuf_deinit(void)
{
	kfree(securekey_prebuf);
	securekey_prebuf = NULL;
}

static u32 _amlkey_exist(const u8 *name)
{
	unsigned long ret = 0;
	u32	retval;

	if (!name) {
		return 0;
	}

	ret = secure_storage_query((u8 *)name, &retval);
	if (ret) {
		pr_err("fail to query key %s\n", name);
		retval = 0;
	}

	return retval;
}

static u32 _amlkey_get_attr(const u8 *name)
{
	unsigned long ret = 0;
	u32	retval;

	if (!name) {
		return 0;
	}

	ret = secure_storage_status((u8 *)name, &retval);
	if (ret) {
		pr_err("fail to obtain status for key %s\n", name);
		retval = 0;
	}

	return retval;
}

static unsigned int _amlkey_size(const u8 *name)
{
	unsigned int	retval;

	if (!name) {
		retval = 0;
		goto _out;
	}

	if (secure_storage_tell((u8 *)name, &retval)) {
		pr_err("fail to obtain size of key %s\n", name);
		retval = 0;
	}
_out:
	return retval;
}

static unsigned int _amlkey_read(const u8 *name, u8 *buffer, u32 len)
{
	unsigned int retval = 0;

	if (!name) {
		retval = 0;
		goto _out;
	}
	if (secure_storage_read((u8 *)name, buffer, len, &retval)) {
		pr_err("fail to read key %s\n", name);
		retval = 0;
	}
_out:
	return retval;
}

static ssize_t _amlkey_write(const u8 *name, u8 *buffer,
			     u32 len, u32 attr)
{
	ssize_t retval = 0;
	u32	actual_length;
	u8	*buf = NULL;
	struct unifykey_type *uk_type;
	int err = 0;

	if (!name) {
		err = -1;
		goto _out;
	}

	if (secure_storage_write((u8 *)name, buffer, len, attr)) {
		pr_err("fail to write key %s\n", name);
		err = -2;
		goto _out;
	}

	retval = (ssize_t)len;

	if (!is_valid_unifykey_storage_type(unifykey_types.storage_type)) {
		err = -3;
		retval = 0;
		goto _out;
	}
	uk_type = &unifykey_types;

	if (!storagekey_info.buffer) {
		err = -4;
		retval = 0;
		goto _out;
	}

	if (!securekey_prebuf) {
		err = -5;
		retval = 0;
		goto _out;
	}

	if (storagekey_info.size > SECUREKEY_SIZE) {
		pr_dbg("%s() %d: pre alloc buffer[0x%x] is too small, need size[0x%x].\n",
			__func__, __LINE__, SECUREKEY_SIZE, storagekey_info.size);
		err = -6;
		retval = 0;
		goto _out;
	}

	mutex_lock(&securekey_lock);
	memset(securekey_prebuf, 0, SECUREKEY_SIZE);
	buf = securekey_prebuf;

	memcpy(buf, storagekey_info.buffer, storagekey_info.size);
	if (!uk_type->ops || !uk_type->ops->write) {
		err = -7;
		retval = 0;
		mutex_unlock(&securekey_lock);
		goto _out;
	}
	if (uk_type->ops->write(buf, storagekey_info.size, &actual_length)) {
		err = -8;
		retval = 0;
	}

	mutex_unlock(&securekey_lock);

_out:
	if (err)
		pr_err("amlkey write failed: %d\n", err);
	return retval;
}

static s32 _amlkey_hash(const u8 *name, u8 *hash)
{
	return secure_storage_verify((u8 *)name, hash);
}

#define DEF_NORMAL_BLOCK_SIZE	(256 * 1024)
static DEFINE_MUTEX(normalkey_lock);
static u32 normal_blksz = DEF_NORMAL_BLOCK_SIZE;
static u32 normal_flashsize = DEF_NORMAL_BLOCK_SIZE;
static u8 *normal_block;

static s32 _amlkey_init_normal(u8 *seed, u32 len, int encrypt_type)
{
	int ret = -1;
	int err = 0;

	if (!normal_block) {
		err = -1;
		goto error;
	}
	if (!unifykey_types.ops || !unifykey_types.ops->read) {
		err = -2;
		goto error;
	}

	if (normalkey_init()) {
		err = -3;
		goto error;
	}

	mutex_lock(&normalkey_lock);
	memset(normal_block, 0, normal_blksz);
	ret = unifykey_types.ops->read(normal_block,
				       normal_blksz,
				       &normal_flashsize);
	if (ret) {
		err = -4;
		goto finish;
	}

	ret = normalkey_readfromblock(normal_block, normal_flashsize);
	if (ret) {
		err = -5;
		goto finish;
	}

	ret = 0;
finish:
	if (ret)
		normalkey_deinit();
	mutex_unlock(&normalkey_lock);

error:
	if (err)
		pr_err("amlkey init normal failed: %d\n", err);
	return ret;
}

static u32 _amlkey_exist_normal(const u8 *name)
{
	struct storage_object *obj;

	mutex_lock(&normalkey_lock);
	obj = normalkey_get(name);
	mutex_unlock(&normalkey_lock);

	return !!obj;
}

static u32 _amlkey_get_attr_normal(const u8 *name)
{
	u32 attr = 0;
	struct storage_object *obj;

	mutex_lock(&normalkey_lock);
	obj = normalkey_get(name);
	if (obj)
		attr = obj->attribute;
	mutex_unlock(&normalkey_lock);

	return attr;
}

static unsigned int _amlkey_size_normal(const u8 *name)
{
	unsigned int size = 0;
	struct storage_object *obj;

	mutex_lock(&normalkey_lock);
	obj = normalkey_get(name);
	if (obj)
		size = obj->datasize;
	mutex_unlock(&normalkey_lock);

	return size;
}

static unsigned int _amlkey_read_normal(const u8 *name, u8 *buffer, u32 len)
{
	unsigned int size = 0;
	struct storage_object *obj;

	mutex_lock(&normalkey_lock);
	obj = normalkey_get(name);
	if (obj && obj->dataptr && len >= obj->datasize) {
		size = obj->datasize;
		memcpy(buffer, obj->dataptr, size);
	}
	mutex_unlock(&normalkey_lock);

	return size;
}

static ssize_t _amlkey_write_normal(const u8 *name, u8 *buffer,
				    u32 len, u32 attr)
{
	int ret = 0;
	int err = 0;
	u32 wrtsz = 0;

	if (attr & OBJ_ATTR_SECURE) {
		err = -1;
		goto error;
	}
	if (!unifykey_types.ops || !unifykey_types.ops->write) {
		err = -2;
		goto error;
	}

	mutex_lock(&normalkey_lock);
	ret = normalkey_add(name, buffer, len, attr);
	if (ret) {
		err = -3;
		ret = 0;
		goto unlock;
	}

	ret = normalkey_writetoblock(normal_block, normal_flashsize);
	if (ret) {
		err = -4;
		ret = 0;
		goto unlock;
	}

	ret = unifykey_types.ops->write(normal_block,
					normal_flashsize,
					&wrtsz);
	if (ret) {
		err = -5;
		ret = 0;
		goto unlock;
	}
	ret = len;
unlock:
	mutex_unlock(&normalkey_lock);

error:
	if (err)
		pr_err("amlkey write normal failed: %d\n", err);
	return ret;
}

static s32 _amlkey_hash_normal(const u8 *name, u8 *hash)
{
	int ret = -1;
	struct storage_object *obj;

	mutex_lock(&normalkey_lock);
	obj = normalkey_get(name);
	if (obj) {
		ret = 0;
		memcpy(hash, obj->hashptr, 32);
	}
	mutex_unlock(&normalkey_lock);

	return ret;
}

int normal_key_init(struct platform_device *pdev)
{
	u32 blksz = 0;
	int ret;

	ret = device_property_read_u32(&pdev->dev, "blocksize", &blksz);
	if (!ret && blksz && PAGE_ALIGNED(blksz)) {
		normal_blksz = blksz;
		pr_dbg("block size from config: %x\n", blksz);
	}

	normal_block = kmalloc(normal_blksz, GFP_KERNEL);
	if (!normal_block)
		return -1;

	return 0;
}

void normal_key_deinit(void)
{
	kfree(normal_block);
	normal_block = NULL;
}

enum amlkey_if_type {
	IFTYPE_SECURE_STORAGE,
	IFTYPE_NORMAL_STORAGE,
	IFTYPE_MAX
};

static struct amlkey_if amlkey_ifs[] = {
	[IFTYPE_SECURE_STORAGE] = {
		.init = _amlkey_init,
		.exist = _amlkey_exist,
		.get_attr = _amlkey_get_attr,
		.size = _amlkey_size,
		.read = _amlkey_read,
		.write = _amlkey_write,
		.hash = _amlkey_hash,
	},
	[IFTYPE_NORMAL_STORAGE] = {
		.init = _amlkey_init_normal,
		.exist = _amlkey_exist_normal,
		.get_attr = _amlkey_get_attr_normal,
		.size = _amlkey_size_normal,
		.read = _amlkey_read_normal,
		.write = _amlkey_write_normal,
		.hash = _amlkey_hash_normal,
	}
};

struct amlkey_if *amlkey_if;

int __init amlkey_if_init(struct platform_device *pdev)
{
	int ret;

	ret = security_key_init(pdev);
	if (ret == 0) {
		pr_info("secure key used!\n");
		amlkey_if = &amlkey_ifs[IFTYPE_SECURE_STORAGE];
		return securekey_prebuf_init();
	}
	if (ret == -EOPNOTSUPP) {
		pr_info("normal key used!\n");
		ret = normal_key_init(pdev);
		amlkey_if = &amlkey_ifs[IFTYPE_NORMAL_STORAGE];
	}

	return ret;
}

void amlkey_if_deinit(void)
{
	security_key_deinit();

	securekey_prebuf_deinit();

	normal_key_deinit();

	amlkey_if = NULL;
}
