/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 *
 * Vendor owned TCPCI implementation.
 *
 * The GKI image ships drivers/usb/typec/tcpm/tcpci.c built into the kernel,
 * so a vendor module cannot change any of its behaviour.  tcpci_get_vbus()
 * in particular is static and there is no hook in struct tcpci_data to
 * replace it, which leaves no way to influence how tcpm samples VBUS during
 * tcpm_init().
 *
 * This file is a copy of the GKI TCPCI core (same file, same version) that is
 * linked into meson-typec-ctrl instead, so the VBUS sampling can be adjusted
 * without touching the GKI image.  The only functional deviation from the GKI
 * original is documented at tcpci_get_vbus().
 *
 * The public entry points are renamed to meson_tcpci_* so they do not collide
 * with the tcpci_* symbols that are already exported by the GKI image.
 */

#ifndef __TCPCI_VENDOR_H
#define __TCPCI_VENDOR_H

#include <linux/device.h>
#include <linux/interrupt.h>
#include <linux/usb/tcpci.h>
#include <linux/usb/tcpm.h>

struct tcpci;

struct tcpci *meson_tcpci_register_port(struct device *dev,
					struct tcpci_data *data);
void meson_tcpci_unregister_port(struct tcpci *tcpci);
irqreturn_t meson_tcpci_irq(struct tcpci *tcpci);
struct tcpm_port *meson_tcpci_get_tcpm_port(struct tcpci *tcpci);

/* Feed the real VBUS level back after a tcpm_tcpc_reset() done by the driver. */
void meson_tcpci_resync_vbus(struct tcpci *tcpci);

#endif /* __TCPCI_VENDOR_H */
