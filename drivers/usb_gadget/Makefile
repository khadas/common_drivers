# SPDX-License-Identifier: (GPL-2.0+ OR MIT)


MODULE_NAME = amlogic-usbgadget
obj-$(CONFIG_AMLOGIC_USB_GADGET)     += $(MODULE_NAME).o
$(MODULE_NAME)-y = usb_gadget_main.o

PR_FMT = $(subst amlogic-,,$(MODULE_NAME))
PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(PR_FMT)]: \" fmt"
ccflags-y += $(PR_FMT_DEFINE) #-DDEBUG

include $(srctree)/$(COMMON_DRIVERS_DIR)/drivers/usb_gadget/rndis/Makefile