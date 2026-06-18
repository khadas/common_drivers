// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/module.h>
#include <linux/amlogic/module_merge.h>
#include "meson-typec-ctrl.h"

#define call_sub_exit(func) { \
	pr_debug("call %s()\n", #func); \
	func(); \
}

#define MESON_TCC_AW35615 BIT(0)
#define MESON_TCC_HUSB311 BIT(1)

static u64 meson_tcc_tbl;

static int meson_tcc_tbl_parse(char *str)
{
	int ret;

	ret = kstrtou64(str, 0, &meson_tcc_tbl);
	if (ret)
		return ret;

	return 1;
}
__setup("tcc_tbl=", meson_tcc_tbl_parse);

static int __init meson_typec_ctrl_init(void)
{
	pr_debug("### %s() start\n", __func__);
	pr_debug("%s() meson_tcc_tbl = 0x%llx\n", __func__, meson_tcc_tbl);

	call_sub_init(tcpm_trace_bridge_init);
	if (!meson_tcc_tbl || meson_tcc_tbl & MESON_TCC_AW35615) {
		call_sub_init(meson_typec_aw35615_init);
		call_sub_init(meson_typec_tcpci_aw35615_init);
	}
	if (!meson_tcc_tbl || meson_tcc_tbl & MESON_TCC_HUSB311)
		call_sub_init(meson_typec_husb311_init);

	pr_debug("### %s() end\n", __func__);
	return 0;
}

static void __exit meson_typec_ctrl_exit(void)
{
	pr_debug("### %s() start\n", __func__);
	if (!meson_tcc_tbl || meson_tcc_tbl & MESON_TCC_HUSB311)
		call_sub_exit(meson_typec_husb311_exit);
	if (!meson_tcc_tbl || meson_tcc_tbl & MESON_TCC_AW35615) {
		call_sub_exit(meson_typec_tcpci_aw35615_exit);
		call_sub_exit(meson_typec_aw35615_exit);
	}
	call_sub_exit(tcpm_trace_bridge_exit);
	pr_debug("### %s() end\n", __func__);
}

module_init(meson_typec_ctrl_init);
module_exit(meson_typec_ctrl_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Meson USB Type-C PD Controller Driver Package");
