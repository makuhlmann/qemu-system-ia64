/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Legacy EFI I/O protocol module and platform adapter interface.
 */

#ifndef IA64_FIRMWARE_FW_LEGACY_IO_H
#define IA64_FIRMWARE_FW_LEGACY_IO_H

#include "fw-device-path.h"
#include "fw-storage.h"
#include "fw-services.h"

typedef enum {
    FwPciRootMemory,
    FwPciRootIo,
    FwPciRootConfiguration,
} FW_PCI_ROOT_SPACE;

typedef enum {
    FwLsiScriptSuccess,
    FwLsiScriptTargetStatus,
    FwLsiScriptSelectionTimeout,
    FwLsiScriptCommandTimeout,
    FwLsiScriptDeviceError,
} FW_LSI_SCRIPT_RESULT;

#define FW_SCSI_DEVICE_MAX  16U
#define FW_SCSI_HOST_ID     7U
#define FW_SCSI_CDB_MAX     16U
#define FW_SCSI_BOUNCE_SIZE (64U * 1024U)
#define FW_SCSI_CHANNEL_MAX 12U

/* Channel 0 of a SCSI adapter that the firmware drives. */
typedef struct {
    UINT32 Transport;
    UINTN Ioc;
    PCI_DEVICE_LOCATION Location;
    /* The adapter has more than one channel (EFI 1.10 13.1). */
    BOOLEAN MultiChannel;
} FW_SCSI_CHANNEL;

EFI_STATUS fw_pci_root_read(FW_PCI_ROOT_SPACE space, UINTN width,
                            UINT64 address, UINTN count, VOID *buffer);
EFI_STATUS fw_pci_root_write(FW_PCI_ROOT_SPACE space, UINTN width,
                             UINT64 address, UINTN count, VOID *buffer);
EFI_STATUS fw_pci_root_map(UINTN operation, VOID *host_address,
                           UINTN *number_of_bytes,
                           EFI_PHYSICAL_ADDRESS *device_address,
                           VOID **mapping);
EFI_STATUS fw_pci_root_unmap(VOID *mapping);
EFI_STATUS fw_pci_root_free_buffer(UINTN pages, VOID *host_address);
EFI_STATUS fw_pci_root_flush(VOID);
EFI_STATUS fw_pci_copy_device_path(UINT8 bus, UINT8 device, UINT8 function,
                                   FW_DEVICE_PATH_NODE **path);
BOOLEAN fw_pci_io_first_present_address(UINT64 *PciAddress);
EFI_HANDLE fw_pci_root_handle(VOID);
void fw_pci_install_other_roots(VOID *DeviceIoGuid, VOID *DeviceIo);

/* The PCI I/O handle of this function, NULL if it has none. */
EFI_HANDLE fw_pci_io_handle_at(const PCI_DEVICE_LOCATION *Location);

/* The channels in the order of the probe; returns how many there are. */
UINTN fw_scsi_channels(FW_SCSI_CHANNEL *Channels, UINTN Max);
BOOLEAN fw_scsi_device_present(const FW_SCSI_CHANNEL *Channel, UINTN target);
/* On return *length is the number of data bytes the target transferred. */
FW_LSI_SCRIPT_RESULT fw_scsi_execute_buffered(
    const FW_SCSI_CHANNEL *Channel, UINT8 target, const UINT8 *cdb,
    UINTN cdb_length, VOID *data, UINT32 *length, BOOLEAN write_to_device,
    UINT64 timeout_100ns, UINT8 *target_status, UINT8 *sense,
    UINT8 *sense_length);
/* The driver of this channel has the two resets. */
BOOLEAN fw_scsi_can_reset(const FW_SCSI_CHANNEL *Channel);
void fw_scsi_reset_channel(const FW_SCSI_CHANNEL *Channel);
FW_LSI_SCRIPT_RESULT fw_scsi_reset_target(const FW_SCSI_CHANNEL *Channel,
                                           UINT8 target,
                                           UINT64 timeout_100ns);

BOOLEAN fw_legacy_io_protocols_install(VOID);
BOOLEAN fw_legacy_io_protocols_selftest(VOID);

#endif /* IA64_FIRMWARE_FW_LEGACY_IO_H */
