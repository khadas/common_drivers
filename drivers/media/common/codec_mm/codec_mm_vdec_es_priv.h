/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _CODEC_MM_VDEC_ES_PRIV_H
#define _CODEC_MM_VDEC_ES_PRIV_H

#include "codec_mm_common.h"

/* hooks of the vdec es cma backend (codec_mm_vdec_es.c) for codec_mm.c */
#ifdef VDEC_ES_CMA_BACKEND_EN
void codec_mm_vdec_es_init(void);
int codec_mm_vdec_es_restore(void);
void codec_mm_vdec_es_exit(void);
int codec_mm_vdec_es_dump_size(void);
char *codec_mm_vdec_es_dump(char *pbuf, int buf_size, int *tsize,
			    int *buf_len);
#else
static inline void codec_mm_vdec_es_init(void)
{
}

static inline int codec_mm_vdec_es_restore(void)
{
	return 0;
}

static inline void codec_mm_vdec_es_exit(void)
{
}

static inline int codec_mm_vdec_es_dump_size(void)
{
	return 0;
}

static inline char *codec_mm_vdec_es_dump(char *pbuf, int buf_size,
					  int *tsize, int *buf_len)
{
	return pbuf;
}
#endif

#endif /* _CODEC_MM_VDEC_ES_PRIV_H */
