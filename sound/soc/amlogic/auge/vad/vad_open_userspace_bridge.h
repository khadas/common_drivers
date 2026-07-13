/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

/*#define DEBUG*/

#ifndef __VAD_OPEN_USERSPACE_BRIDGE_H__
#define __VAD_OPEN_USERSPACE_BRIDGE_H__

#define VAD_COLD_USER_SPACE_CHECKSUM

enum seconed_engine_state {
SECONED_ENGINE_NONE,
SECONED_ENGINE_PENDING,
SECONED_ENGINE_WAKE,
SECONED_ENGINE_ERROR,
SECONED_ENGINE_RELEASE_RES,
SECONED_ENGINE_POWER_KEY_ON,
};

struct vad_second_engine {
int status;
};

// message bridge
int vad_open_userspace_message_module_init(void);
void vad_open_userspace_message_module_exit(void);

// data bridge
int vad_open_userspace_data_module_init(void);
void vad_open_userspace_data_module_exit(void);
int aml_asr_write_data(char *buf, u32 frames);

#endif // __VAD_OPEN_USERSPACE_BRIDGE_H__
