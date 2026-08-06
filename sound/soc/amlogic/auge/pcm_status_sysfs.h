/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2026 Amlogic, Inc. All rights reserved.
 */

#ifndef __AML_PCM_STATUS_SYSFS_H__
#define __AML_PCM_STATUS_SYSFS_H__

struct snd_card;

int aml_pcm_status_sysfs_init(void);
void aml_pcm_status_sysfs_exit(void);
int aml_pcm_status_sysfs_register_card(struct snd_card *card);
void aml_pcm_status_sysfs_unregister_card(struct snd_card *card);

#endif
