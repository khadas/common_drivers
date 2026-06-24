/* SPDX-License-Identifier: (GPL-2.0+ OR MIT) */
/*
 * Copyright (c) 2019 Amlogic, Inc. All rights reserved.
 */

#ifndef _USB_GADGET_MAIN_H__
#define _USB_GADGET_MAIN_H__

#if IS_ENABLED(CONFIG_AMLOGIC_USB_GADGET_RNDIS)
int __init amlogic_usb_gadget_rndis_init(void);
void __exit amlogic_usb_gadget_rndis_exit(void);
#else
static inline int __init amlogic_usb_gadget_rndis_init(void)
{
	return -1;
}

static inline void __exit amlogic_usb_gadget_rndis_exit(void);
{
}
#endif

#endif