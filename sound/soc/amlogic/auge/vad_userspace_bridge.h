/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __VAD_USERSPACE_BRIDGE_H__
#define __VAD_USERSPACE_BRIDGE_H__

enum seconed_engine_state {
SECONED_ENGINE_NONE = 0,
SECONED_ENGINE_PENDING,
SECONED_ENGINE_WAKE,
SECONED_ENGINE_ERROR,
SECONED_ENGINE_RELEASE_RES,
SECONED_ENGINE_POWER_KEY_ON,
};

struct vad_second_engine {
int status;
};

int vad_get_second_engine_status(void);
void vad_set_second_engine_status(int state);

int vad_second_engine_module_init(void);
void vad_second_engine_module_exit(void);
#endif // __VAD_USERSPACE_BRIDGE_H__
