/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _AML_DSM_H_
#define _AML_DSM_H_

#include <linux/ioctl.h>
#include <linux/types.h>

union dsm_para;

#define DSM_IOC_MAGIC  'C'

#define DSM_IOC_OPEN_SESSION		_IOWR(DSM_IOC_MAGIC, 1, union dsm_para)
#define DSM_IOC_ADD_KEYSLOT		_IOWR(DSM_IOC_MAGIC, 2, union dsm_para)
#define DSM_IOC_DEL_KEYSLOT		_IOWR(DSM_IOC_MAGIC, 3, union dsm_para)
#define DSM_IOC_SET_TOKEN		_IOWR(DSM_IOC_MAGIC, 4, union dsm_para)
#define DSM_IOC_GET_KEYSLOT_LIST	_IOWR(DSM_IOC_MAGIC, 5, union dsm_para)
#define DSM_IOC_SET_PROPERTY		_IOWR(DSM_IOC_MAGIC, 6, union dsm_para)
#define DSM_IOC_GET_PROPERTY		_IOWR(DSM_IOC_MAGIC, 7, union dsm_para)
#define DSM_IOC_ADD_KEYSLOT_V2		_IOWR(DSM_IOC_MAGIC, 8, union dsm_para)
#define DSM_IOC_GET_KEYSLOT_LIST_V2	_IOWR(DSM_IOC_MAGIC, 9, union dsm_para)

#define MAX_KEYSLOTS			32  /*Max Keyslot Per Session*/
#define MAX_DSM_PROP			128 /*Max DSM property*/
#define MAX_DSM_UPDATES			64  /*Max pending update entries per session*/
#define INVALID_SECURE_LEVEL	0xFFFF /*Invalid secure level value*/

enum dsm_operation_e {
	DSM_OP_ADD_KEYSLOT = 0,
	DSM_OP_REMOVE_KEYSLOT,
	DSM_OP_PROPERTY,
	DSM_OP_MAX
};

struct keyslot_s {
	__u32 id;
	__u32 parity;
	__u32 algo;
	__u32 is_iv;
	__u32 is_enc;
};

struct keyslot_v2_s {
	__u32 id;
	__u32 parity;
	__u32 algo;
	__u32 is_iv;
	__u32 is_enc;
	__u32 secure_level;
	__u32 reserved[2];
};

struct keyslot_list_s {
	__u32 count;
	struct keyslot_s keyslots[MAX_KEYSLOTS];
};

struct keyslot_list_v2_s {
	__u32 count;
	struct keyslot_v2_s keyslots[MAX_KEYSLOTS];
	__u32 reserved[2];
};

struct property_s {
	__u32 key;
	__u32 value;
};

/* Compiler inserts 4 bytes of implicit padding before timestamp to achieve
 * 8-byte alignment; layout is identical in kernel and userspace (total 48 bytes).
 */
struct dsm_update_s {
	__u32 operation;
	union {
		struct keyslot_v2_s keyslot;
		struct property_s   property;
	};
	__u64 timestamp;
};

union dsm_para {
	struct keyslot_s         keyslot;
	struct {
		__u32 token;
		__u32 prefix;
		__u32 mask;
	} session;
	struct keyslot_list_s    keyslot_list;
	struct property_s        property;
	struct keyslot_v2_s      keyslot_v2;
	struct keyslot_list_v2_s keyslot_list_v2;
};

#endif/*_AML_DSM_H_*/
