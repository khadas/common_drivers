# SPDX-License-Identifier: (GPL-2.0+ OR MIT)

#ccflags-y += -DDEBUG

$(MODULE_NAME)-$(CONFIG_TYPEC_HUSB311) += husb311/tcpci_husb311.o
# Vendored TCPCI core, needed because the GKI one is built into the kernel
# image and its VBUS sampling cannot be adjusted from a module.
$(MODULE_NAME)-$(CONFIG_TYPEC_HUSB311) += tcpci_vendor/tcpci_vendor.o
