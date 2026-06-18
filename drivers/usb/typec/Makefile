# SPDX-License-Identifier: GPL-2.0

obj-$(CONFIG_TYPEC) += mux/

MODULE_NAME = meson-typec-ctrl
ccflags-y += -DDEBUG
obj-$(CONFIG_MESON_TYPEC_CTRL) +=  $(MODULE_NAME).o
$(MODULE_NAME)-y := meson-typec-ctrl-core.o
$(MODULE_NAME)-$(CONFIG_ANDROID_VENDOR_HOOKS) += tcpm_log.o
include $(srctree)/$(COMMON_DRIVERS_DIR)/drivers/usb/typec/aw35615/Makefile
include $(srctree)/$(COMMON_DRIVERS_DIR)/drivers/usb/typec/husb311/Makefile