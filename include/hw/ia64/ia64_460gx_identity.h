/*
 * Intel 460GX platform devices that the board places on its PCI buses.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_IA64_IA64_460GX_IDENTITY_H
#define HW_IA64_IA64_460GX_IDENTITY_H

/*
 * The Intel 683053 Programmable Interrupt Device.  Its function -- the
 * 64-input SAPIC message block at IA64_IOSAPIC_BASE -- is modelled by
 * TYPE_IA64_IOSAPIC; this is the same chip's face in configuration space,
 * which a 460GX platform carries on the compatibility bus (SSDM 1.7.2).
 */
#define TYPE_IA64_460GX_PID  "ia64-460gx-pid"

/* The Intel 82466GX's Integrated Hot-Plug Controller, one per WXB PCI bus. */
#define TYPE_IA64_460GX_IHPC "ia64-460gx-ihpc"

#endif /* HW_IA64_IA64_460GX_IDENTITY_H */
