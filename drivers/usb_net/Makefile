# SPDX-License-Identifier: GPL-2.0

# qmi_wwan_q ko
MODULE_NAME = amlogic-qmi-wwan-q

PR_FMT = $(subst amlogic-,,$(MODULE_NAME))
PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(PR_FMT)]: \" fmt"
ccflags-y += $(PR_FMT_DEFINE)

obj-$(CONFIG_AMLOGIC_USB_NET_QMI_WWAN_Q) += $(MODULE_NAME).o
$(MODULE_NAME)-y = qmi_wwan_q.o

# cdc-wdm ko
WDM_MODULE_NAME = amlogic-cdc-wdm

WDM_PR_FMT = $(subst amlogic-,,$(WDM_MODULE_NAME))
WDM_PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(WDM_PR_FMT)]: \" fmt"
ccflags-y += $(WDM_PR_FMT_DEFINE)

obj-$(CONFIG_AMLOGIC_USB_WDM) += $(WDM_MODULE_NAME).o
$(WDM_MODULE_NAME)-y = cdc_wdm.o

# rndis_host ko
RNDIS_MODULE_NAME = amlogic-rndis-host

RNDIS_PR_FMT = $(subst amlogic-,,$(RNDIS_MODULE_NAME))
RNDIS_PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(RNDIS_PR_FMT)]: \" fmt"
ccflags-y += $(RNDIS_PR_FMT_DEFINE)

obj-$(CONFIG_AMLOGIC_USB_NET_RNDIS_HOST) += $(RNDIS_MODULE_NAME).o
$(RNDIS_MODULE_NAME)-y = rndis_host.o

# cdc_mbim ko
MBIM_MODULE_NAME = amlogic-cdc-mbim

MBIM_PR_FMT = $(subst amlogic-,,$(MBIM_MODULE_NAME))
MBIM_PR_FMT_DEFINE="-Dpr_fmt(fmt)= \"[$(MBIM_PR_FMT)]: \" fmt"
ccflags-y += $(MBIM_PR_FMT_DEFINE)

obj-$(CONFIG_AMLOGIC_USB_NET_CDC_MBIM) += $(MBIM_MODULE_NAME).o
$(MBIM_MODULE_NAME)-y = cdc_mbim.o
