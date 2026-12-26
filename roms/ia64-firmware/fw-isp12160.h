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

typedef enum {
    IspResultCompleted,         /* *ScsiStatus is the target's */
    IspResultNoDevice,          /* no target at that ID */
    IspResultTimeout,
    IspResultError,
} ISP_RESULT;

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
 * Run one CDB against a target of channel 0 and return its SCSI status byte.
 * Data moves in the direction the caller asks for; DataLength may be zero.
 * TimeoutUs 0 sets no limit; *Transferred is the number of data bytes moved.
 * *SenseLength is the size of Sense and then the number of sense bytes that
 * the adapter took from the target.
 */
ISP_RESULT isp12160_execute(UINTN Ioc, UINT8 Target, const UINT8 *Cdb,
                            UINTN CdbLength, UINT8 *Data, UINT32 DataLength,
                            BOOLEAN ToDevice, UINT64 TimeoutUs,
                            UINT8 *ScsiStatus, UINT32 *Transferred,
                            UINT8 *Sense, UINT8 *SenseLength);
/* The same with the driver's own limit; false if no status came back. */
BOOLEAN isp12160_command(UINTN Ioc, UINT8 Target, const UINT8 *Cdb,
                         UINTN CdbLength, UINT8 *Data, UINT32 DataLength,
                         BOOLEAN ToDevice, UINT8 *ScsiStatus, UINT8 *Sense,
                         UINT8 *SenseLength);

#endif /* IA64_FIRMWARE_FW_ISP12160_H */
