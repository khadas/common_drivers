# SPDX-License-Identifier: (GPL-2.0+ OR MIT)

MODULE_NAME = amlogic-gpio-sysfs

PR_FMT = $(subst amlogic-,,$(MODULE_NAME))
PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(PR_FMT)]: \" fmt"
ccflags-y += $(PR_FMT_DEFINE)

ccflags-y += -I$(srctree)/drivers/gpio

obj-$(CONFIG_AMLOGIC_GPIO_SYSFS) += $(MODULE_NAME).o
$(MODULE_NAME)-y = gpio_sysfs.o
