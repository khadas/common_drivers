# SPDX-License-Identifier: (GPL-2.0+ OR MIT)

MODULE_NAME = rsm85063

obj-$(CONFIG_RTC_RSM85063) = $(MODULE_NAME).o

PR_FMT = $(subst rtc-,,$(MODULE_NAME))
PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(PR_FMT)]: \" fmt"
ccflags-y += $(PR_FMT_DEFINE)
