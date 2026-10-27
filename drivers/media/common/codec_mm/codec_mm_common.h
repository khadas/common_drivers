/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _CODEC_MM_COMMON_H
#define _CODEC_MM_COMMON_H

/*
 * vdec_es_cma backend: TEE secmem allocates secure ES buffers from the
 * dedicated "linux,vdec_es_cma" CMA region via the OP-TEE RPC vdec_mem
 * ops. Enabled when OP-TEE support and a usable CMA backend both exist.
 * Shared between codec_mm_vdec_es.c (pool owner), codec_mm.c (hooks)
 * and codec_mm_compact.c (the compaction thread must also scan this
 * region).
 */
#if IS_ENABLED(CONFIG_AMLOGIC_OPTEE) && \
	(IS_ENABLED(CONFIG_AMLOGIC_CMA) || \
	 (IS_MODULE(CONFIG_AMLOGIC_MEDIA_MODULE) && \
	  !IS_ENABLED(CONFIG_DEBUG_SPINLOCK)))
#define VDEC_ES_CMA_BACKEND_EN

struct cma;
struct cma *codec_mm_get_vdec_es_cma_pool(void);
#endif

/*
 * Declarations only. Without CONFIG_AMLOGIC_CPU_INFO the single global
 * get_meson_cpu_version() stub lives in codec_mm.c: other media files
 * (di, lcd) link against it, so it must not be duplicated here.
 */
#include <linux/amlogic/media/registers/cpu_version.h>

static inline bool is_2k_platform(void)
{
	int cpu_type = get_cpu_type();
	int pack_type = get_meson_cpu_version(MESON_CPU_VERSION_LVL_PACK);

	if (cpu_type == MESON_CPU_MAJOR_ID_T5D ||
		cpu_type == MESON_CPU_MAJOR_ID_T6D ||
		cpu_type == MESON_CPU_MAJOR_ID_TXHD2 ||
		cpu_type == MESON_CPU_MAJOR_ID_S1A ||
		(cpu_type == MESON_CPU_MAJOR_ID_S4 && pack_type == 2) ||
		(cpu_type == MESON_CPU_MAJOR_ID_S7 && pack_type == 3))
		return true;

	return false;
}

#endif //_CODEC_MM_COMMON_H
