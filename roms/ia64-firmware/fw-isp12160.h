/*
 * QLogic ISP12160 host adapter: firmware-side transport.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef IA64_FIRMWARE_FW_ISP12160_H
#define IA64_FIRMWARE_FW_ISP12160_H

#include "fw-base.h"
#include "fw-storage.h"

#define ISP12160_MAX_ADAPTERS 4U

/*
 * Bring every adapter up, the seat's first: find it on the bus, load and
 * start its firmware, and initialise its request and response rings.
 * Idempotent; returns how many adapters came up.  An adapter whose
 * sequence fails is left out.
 */
UINTN isp12160_initialise(void);
UINTN isp12160_count(void);
UINT64 isp12160_mmio_base(UINTN Ioc);
BOOLEAN isp12160_location(UINTN Ioc, PCI_DEVICE_LOCATION *Location);

/*
 * Run one CDB against a target and return its SCSI status byte.  Data
 * moves in the direction the caller asks for; DataLength may be zero.
 * Returns false when the adapter did not complete the request at all,
 * which is distinct from a request that completed with a check condition.
 * *SenseLength is the size of Sense and then the number of sense bytes that
 * the adapter took from the target.
 */
BOOLEAN isp12160_command(UINTN Ioc, UINT8 Target, const UINT8 *Cdb,
                         UINTN CdbLength, UINT8 *Data, UINT32 DataLength,
                         BOOLEAN ToDevice, UINT8 *ScsiStatus, UINT8 *Sense,
                         UINT8 *SenseLength);

#endif /* IA64_FIRMWARE_FW_ISP12160_H */
