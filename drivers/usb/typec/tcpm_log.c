// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/kernel.h>
#include <trace/hooks/typec.h>
#include <linux/amlogic/module_merge.h>

static bool meson_tcpm_log;

static int meson_tcpm_log_parse(char *str)
{
	int ret;

	ret = kstrtobool(str, &meson_tcpm_log);
	if (ret)
		return ret;

	return 1;
}
__setup("tcpm_log=", meson_tcpm_log_parse);

// Callback function that triggers whenever the TCPM logs something
static void tcpm_log_bridge_handler(void *data, const char *log, bool *bypass)
{
	// TRACE_ITER_TRACE_PRINTK is default true (printk_trace = &global_trace).
	//trace_printk("[tcpm] %s\n", log);
	pr_info("[tcpm] %s\n", log);
}

int __init tcpm_trace_bridge_init(void)
{
	// Register to the vendor hook
	int ret;

	if (!meson_tcpm_log)
		return 0;

	ret = register_trace_android_vh_typec_tcpm_log(tcpm_log_bridge_handler, NULL);

	if (ret)
		pr_err("Failed to register TCPM trace bridge\n");
	else
		pr_info("TCPM trace bridge loaded successfully\n");
	return ret;
}

void __exit tcpm_trace_bridge_exit(void)
{
	if (!meson_tcpm_log)
		return;
	unregister_trace_android_vh_typec_tcpm_log(tcpm_log_bridge_handler, NULL);
}
