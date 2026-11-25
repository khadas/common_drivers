/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPTX_VERSION_H__
#define __DPTX_VERSION_H__

/* DP Version */
#define DPTX_MAJOR_VERSION		14
#define DPTX_MINOR_VERSION		1
#define DPTX_PATCH_VERSION		0

/*change history*/
#define DPTX_CHANGE_DATE		20261106

#undef _TO_STRING
#define _TO_STRING(x) #x
#define DPTX_VER_STR(x) _TO_STRING(x)

#define DPTX_VERSION_STRING \
	DPTX_VER_STR(DPTX_MAJOR_VERSION) "." \
	DPTX_VER_STR(DPTX_MINOR_VERSION) "." \
	DPTX_VER_STR(DPTX_PATCH_VERSION) "-" \
	DPTX_VER_STR(DPTX_CHANGE_DATE)

#define GET_DPTX_VER() ((const char *)(DPTX_VERSION_STRING))

#endif
