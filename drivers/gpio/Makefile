# SPDX-License-Identifier: (GPL-2.0+ OR MIT)

MODULE_NAME = amlogic-gpio

PR_FMT = $(subst amlogic-,,$(MODULE_NAME))
PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(PR_FMT)]: \" fmt"
ccflags-y += $(PR_FMT_DEFINE)

ccflags-y += -I$(srctree)/drivers/gpio -I$(srctree)/drivers/base

obj-$(CONFIG_AMLOGIC_GPIO) = $(MODULE_NAME).o
$(MODULE_NAME)-y = main.o
$(MODULE_NAME)-$(CONFIG_AMLOGIC_GPIOLIB) += gpiolib.o
$(MODULE_NAME)-$(CONFIG_AMLOGIC_GPIOLIB_SYSFS) += gpiolib-sysfs.o

include $(srctree)/$(COMMON_DRIVERS_DIR)/drivers/gpio/irqchip/Makefile
include $(srctree)/$(COMMON_DRIVERS_DIR)/drivers/gpio/pinctrl/Makefile
include $(srctree)/$(COMMON_DRIVERS_DIR)/drivers/gpio/meson_pmic6b/Makefile

obj-$(CONFIG_AMLOGIC_GPIO_SYSFS) += gpio_sysfs/
