// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#include <linux/cdev.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/err.h>
#include <linux/module.h>
#include <linux/uaccess.h>
#include <linux/of.h>
#include <linux/ctype.h>
#include <linux/kallsyms.h>
#include "efuse.h"
#include "unifykey.h"
#include "efuse_burn.h"
#include "defendkey.h"

#define EFUSE_BIT       BIT(0)
#define UNIFYKEY_BIT    BIT(1)
#define BURN_BIT        BIT(2)
#define DEFENDKEY_BIT   BIT(3)

static unsigned int efuse_unifykey_init_mask;

static int __init efuse_unifykey_init(void)
{
	int ret;

	ret = aml_efuse_init();
	if (!ret)
		efuse_unifykey_init_mask |= EFUSE_BIT;

	ret = aml_unifykeys_init();
	if (!ret)
		efuse_unifykey_init_mask |= UNIFYKEY_BIT;

	ret = aml_efuse_burn_init();
	if (!ret)
		efuse_unifykey_init_mask |= BURN_BIT;

	ret = aml_defendkey_init();
	if (!ret)
		efuse_unifykey_init_mask |= DEFENDKEY_BIT;

	if (efuse_unifykey_init_mask != (EFUSE_BIT | UNIFYKEY_BIT | BURN_BIT |
					 DEFENDKEY_BIT))
		pr_err("efuse_unifykey: init incomplete, mask=0x%x, failed:%s%s%s%s\n",
		       efuse_unifykey_init_mask,
		       (efuse_unifykey_init_mask & EFUSE_BIT) ? "" : " efuse",
		       (efuse_unifykey_init_mask & UNIFYKEY_BIT) ? "" : " unifykey",
		       (efuse_unifykey_init_mask & BURN_BIT) ? "" : " burn",
		       (efuse_unifykey_init_mask & DEFENDKEY_BIT) ? "" : " defendkey");

	return 0;
}

static void __exit efuse_unifykey_exit(void)
{
	if (efuse_unifykey_init_mask & DEFENDKEY_BIT)
		aml_defendkey_exit();
	if (efuse_unifykey_init_mask & BURN_BIT)
		aml_efuse_burn_exit();
	if (efuse_unifykey_init_mask & UNIFYKEY_BIT)
		aml_unifykeys_exit();
	if (efuse_unifykey_init_mask & EFUSE_BIT)
		aml_efuse_exit();
}

module_init(efuse_unifykey_init);
module_exit(efuse_unifykey_exit);

MODULE_DESCRIPTION("Amlogic efuse/unifykey management driver");
MODULE_LICENSE("GPL v2");

