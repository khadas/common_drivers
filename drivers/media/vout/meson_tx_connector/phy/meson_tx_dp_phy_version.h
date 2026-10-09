/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#ifndef __DPPHY_VERSION_H__
#define __DPPHY_VERSION_H__

/* DP Version */
#define DPPHY_MAJOR_VERSION		14
#define DPPHY_MINOR_VERSION		1
#define DPPHY_PATCH_VERSION		0

/*change history*/
#define DPPHY_CHANGE_DATE		20261009

#undef _TO_STRING
#define _TO_STRING(x) #x
#define DPPHY_VER_STR(x) _TO_STRING(x)

#define DPPHY_VERSION_STRING \
	DPPHY_VER_STR(DPPHY_MAJOR_VERSION) "." \
	DPPHY_VER_STR(DPPHY_MINOR_VERSION) "." \
	DPPHY_VER_STR(DPPHY_PATCH_VERSION) "-" \
	DPPHY_VER_STR(DPPHY_CHANGE_DATE)

#define GET_DPPHY_VER() ((const char *)(DPPHY_VERSION_STRING))

#endif
