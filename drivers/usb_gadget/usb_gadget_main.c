// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/cdev.h>
#include <linux/types.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/ctype.h>
#include <linux/kallsyms.h>
#include "usb_gadget_main.h"
#include <linux/amlogic/module_merge.h>

#define call_sub_exit(func) { \
	pr_debug("call %s()\n", #func); \
	func(); \
}

static int __init usb_gadget_main_init(void)
{
	pr_debug("### %s() start\n", __func__);

	call_sub_init(amlogic_usb_gadget_rndis_init);

	pr_debug("### %s() end\n", __func__);
	return 0;
}

static void __exit usb_gadget_main_exit(void)
{
	pr_debug("### %s() start\n", __func__);

	call_sub_exit(amlogic_usb_gadget_rndis_exit);

	pr_debug("### %s() end\n", __func__);
}

module_init(usb_gadget_main_init);
module_exit(usb_gadget_main_exit);
MODULE_LICENSE("GPL v2");