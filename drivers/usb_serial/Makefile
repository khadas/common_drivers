# SPDX-License-Identifier: (GPL-2.0+ OR MIT)

# usb wwan ko
MODULE_NAME = amlogic-usb-wwan

PR_FMT = $(subst amlogic-,,$(MODULE_NAME))
PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(PR_FMT)]: \" fmt"
ccflags-y += $(PR_FMT_DEFINE)

obj-$(CONFIG_AMLOGIC_USB_SERIAL_WWAN) += $(MODULE_NAME).o
$(MODULE_NAME)-y = usb_wwan.o

# option ko
OPTION_MODULE_NAME = amlogic-option

OPTION_PR_FMT = $(subst amlogic-,,$(OPTION_MODULE_NAME))
OPTION_PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(OPTION_PR_FMT)]: \" fmt"
ccflags_option.o += $(OPTION_PR_FMT_DEFINE)

obj-$(CONFIG_AMLOGIC_USB_SERIAL_OPTION) += $(OPTION_MODULE_NAME).o
$(OPTION_MODULE_NAME)-y = option.o
