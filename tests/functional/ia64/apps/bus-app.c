/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The bus support protocols of EFI 1.10: PCI (chapter 12), SCSI (13),
 * USB (14) and Decompress (17).
 */

#include "ia64-test.h"

#define EFI_BUFFER_CAPACITY         4096U
#define TEST_SCSI_BUS               0x20U
#define TEST_SCSI_SLOT              1U
#define TEST_PCI(Offset)            (((UINT64)TEST_SCSI_BUS << 24) | \
                                     ((UINT64)TEST_SCSI_SLOT << 16) | (Offset))
#define TEST_ATTRIBUTE_VGA_MEMORY   0x0008ULL
#define TEST_ATTRIBUTE_VGA_IO       0x0010ULL
#define TEST_ATTRIBUTE_IO           0x0100ULL
#define TEST_ATTRIBUTE_MEMORY       0x0200ULL
#define TEST_ATTRIBUTE_DUAL_ADDRESS 0x8000ULL
#define TEST_NO_ALLOCATE_TYPE       77U
#define TEST_100NS_PER_MS           10000ULL

typedef EFI_STATUS (*TEST_PCI_MAP)(VOID *, UINT32, VOID *, UINTN *, UINT64 *,
                                   VOID **);
typedef EFI_STATUS (*TEST_PCI_ALLOCATE)(VOID *, UINT32, UINT32, UINTN,
                                        VOID **, UINT64);
typedef EFI_STATUS (*TEST_PCI_FREE)(VOID *, UINTN, VOID *);
typedef EFI_STATUS (*TEST_PCI_ATTRIBUTES)(EFI_PCI_IO_PROTOCOL *, UINT32,
                                          UINT64, UINT64 *);
typedef EFI_STATUS (*TEST_PCI_BAR)(EFI_PCI_IO_PROTOCOL *, UINT8, UINT64 *,
                                   VOID **);

enum {
    TEST_ATTRIBUTES_GET, TEST_ATTRIBUTES_SET, TEST_ATTRIBUTES_ENABLE,
    TEST_ATTRIBUTES_DISABLE, TEST_ATTRIBUTES_SUPPORTED,
};

typedef struct {
    UINT64 Timeout;
    VOID *DataBuffer;
    VOID *SenseData;
    VOID *Cdb;
    UINT32 TransferLength;
    UINT8 CdbLength;
    UINT8 DataDirection;
    UINT8 HostAdapterStatus;
    UINT8 TargetStatus;
    UINT8 SenseDataLength;
} TEST_SCSI_REQUEST_PACKET;

typedef struct TEST_SCSI_PASS_THRU TEST_SCSI_PASS_THRU;
struct TEST_SCSI_PASS_THRU {
    VOID *Mode;
    EFI_STATUS (*PassThru)(TEST_SCSI_PASS_THRU *, UINT32, UINT64,
                           TEST_SCSI_REQUEST_PACKET *, VOID *);
};

typedef struct {
    EFI_STATUS (*GetInfo)(VOID *, VOID *, UINT32, UINT32 *, UINT32 *);
} TEST_DECOMPRESS;

typedef struct {
    UINT8 RequestType;
    UINT8 Request;
    UINT16 Value;
    UINT16 Index;
    UINT16 Length;
} __attribute__((packed)) TEST_USB_REQUEST;

enum { TEST_USB_IN, TEST_USB_OUT, TEST_USB_NO_DATA };
enum { TEST_USB_HALT, TEST_USB_OPERATIONAL, TEST_USB_SUSPEND };
enum { TEST_USB_PORT_ENABLE = 1, TEST_USB_PORT_RESET = 4 };

typedef struct TEST_USB_HC TEST_USB_HC;
struct TEST_USB_HC {
    EFI_STATUS (*Reset)(TEST_USB_HC *, UINT16);
    EFI_STATUS (*GetState)(TEST_USB_HC *, UINT32 *);
    EFI_STATUS (*SetState)(TEST_USB_HC *, UINT32);
    EFI_STATUS (*ControlTransfer)(TEST_USB_HC *, UINT8, BOOLEAN, UINT8,
                                  TEST_USB_REQUEST *, UINT32, VOID *, UINTN *,
                                  UINTN, UINT32 *);
    EFI_STATUS (*BulkTransfer)(TEST_USB_HC *, UINT8, UINT8, UINT8, VOID *,
                               UINTN *, UINT8 *, UINTN, UINT32 *);
    EFI_STATUS (*AsyncInterruptTransfer)(
        TEST_USB_HC *, UINT8, UINT8, BOOLEAN, UINT8, BOOLEAN, UINT8 *, UINTN,
        UINTN, EFI_STATUS (*)(VOID *, UINTN, VOID *, UINT32), VOID *);
    VOID *SyncInterruptTransfer;
    VOID *IsochronousTransfer;
    VOID *AsyncIsochronousTransfer;
    EFI_STATUS (*GetRootHubPortNumber)(TEST_USB_HC *, UINT8 *);
    EFI_STATUS (*GetRootHubPortStatus)(TEST_USB_HC *, UINT8, UINT16 *);
    EFI_STATUS (*SetRootHubPortFeature)(TEST_USB_HC *, UINT8, UINT32);
    EFI_STATUS (*ClearRootHubPortFeature)(TEST_USB_HC *, UINT8, UINT32);
};

typedef struct {
    VOID *Transfers[6];
    EFI_STATUS (*UsbGetDeviceDescriptor)(VOID *, UINT8 *);
    VOID *Descriptors[3];
    EFI_STATUS (*UsbGetStringDescriptor)(VOID *, UINT16, UINT8, CHAR16 **);
} TEST_USB_IO;

static UINT8 pci_root_guid[16] = IA64_GUID_PCI_ROOT_IO;
static UINT8 pci_io_guid[16] = IA64_GUID_PCI_IO;
static UINT8 scsi_pass_thru_guid[16] = {
    0xcf, 0x8f, 0x9e, 0xa5, 0xa0, 0xbd, 0xbb, 0x43,
    0x90, 0xb1, 0xd3, 0x73, 0x2e, 0xca, 0xa8, 0x77,
};
static UINT8 decompress_guid[16] = {
    0xfe, 0x7c, 0x11, 0xd8, 0xa6, 0x94, 0xd4, 0x11,
    0x9a, 0x3a, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d,
};
static UINT8 usb_hc_guid[16] = {
    0x66, 0x92, 0x08, 0xf5, 0xa0, 0x1a, 0x53, 0x49,
    0x97, 0xd8, 0x56, 0x2f, 0x8a, 0x73, 0xb5, 0x19,
};
static UINT8 usb_io_guid[16] = {
    0xd6, 0x68, 0x2f, 0x2b, 0xd2, 0x0c, 0xcf, 0x44,
    0x8e, 0x8b, 0xbb, 0xa2, 0x0b, 0x1b, 0x5b, 0x75,
};

static EFI_BOOT_SERVICES *bs;
static UINT8 data[EFI_BUFFER_CAPACITY * 4U] __attribute__((aligned(4096)));

static VOID clear(VOID *Buffer, UINTN Size)
{
    UINT8 *bytes = Buffer;

    while (Size != 0) {
        bytes[--Size] = 0;
    }
}

static BOOLEAN pci_root_config(EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *Root)
{
    UINT32 class_and_header[2] = { 0, 0 };
    UINT32 extended[2] = { 0, 0 };
    UINT32 zero = 0;

    /* Table 12-1: a nonzero ExtendedRegister replaces Register. */
    return Root->Pci.Read(Root, EfiPciWidthUint32, TEST_PCI(0x08), 2,
                          class_and_header) == EFI_SUCCESS &&
           Root->Pci.Read(Root, EfiPciWidthUint32,
                          TEST_PCI(0x40) | (0x08ULL << 32), 2, extended) ==
               EFI_SUCCESS &&
           Root->Pci.Read(Root, EfiPciWidthUint32, TEST_PCI(0), 1, &zero) ==
               EFI_SUCCESS &&
           extended[0] == class_and_header[0] &&
           extended[1] == class_and_header[1] && extended[0] != zero &&
           extended[0] >> 24 == 1U;
}

static BOOLEAN pci_root_buffers(EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *Root)
{
    TEST_PCI_ALLOCATE allocate = (TEST_PCI_ALLOCATE)Root->AllocateBuffer;
    TEST_PCI_FREE release = (TEST_PCI_FREE)Root->FreeBuffer;
    VOID *any = (VOID *)(UINTN)0x123ULL;
    VOID *fixed = (VOID *)(UINTN)0x123ULL;
    BOOLEAN valid;

    if (allocate(Root, TEST_NO_ALLOCATE_TYPE, EfiBootServicesData, 1, &any,
                 0) != EFI_SUCCESS) {
        return 0;
    }
    valid = allocate(Root, AllocateAddress, EfiBootServicesData, 1, &fixed,
                     0) == EFI_SUCCESS;
    if (valid) {
        valid = fixed != any && ((UINTN)fixed & 0xfffU) == 0 &&
                (UINTN)fixed <= 0xffffffffULL &&
                release(Root, 1, fixed) == EFI_SUCCESS;
    }
    return valid && ((UINTN)any & 0xfffU) == 0 &&
           (UINTN)any <= 0xffffffffULL &&
           release(Root, 1, any) == EFI_SUCCESS &&
           release(Root, 1, any) == EFI_INVALID_PARAMETER;
}

static BOOLEAN pci_io_config_range(EFI_PCI_IO_PROTOCOL *Pci)
{
    UINT32 value[2];

    return Pci->Pci.Read(Pci, EfiPciWidthUint32, 0xfc, 1, value) ==
               EFI_SUCCESS &&
           Pci->Pci.Read(Pci, EfiPciWidthUint32, 0xfc, 2, value) ==
               EFI_UNSUPPORTED &&
           Pci->Pci.Read(Pci, EfiPciWidthUint32, 0x100, 1, value) ==
               EFI_UNSUPPORTED &&
           Pci->Pci.Read(Pci, EfiPciWidthFifoUint32, 0xfc, 2, value) ==
               EFI_SUCCESS;
}

static BOOLEAN pci_io_dma(EFI_PCI_IO_PROTOCOL *Pci)
{
    TEST_PCI_MAP map = (TEST_PCI_MAP)Pci->Map;
    TEST_PCI_ALLOCATE allocate = (TEST_PCI_ALLOCATE)Pci->AllocateBuffer;
    UINT64 device_address;
    VOID *mapping = NULL;
    VOID *buffer = NULL;
    UINTN bytes = 512;

    /* Operation 3 is only in the root bridge's enumeration. */
    return map(Pci, 3, data, &bytes, &device_address, &mapping) ==
               EFI_INVALID_PARAMETER &&
           allocate(Pci, AllocateAnyPages, EfiBootServicesData, 1, &buffer,
                    TEST_ATTRIBUTE_DUAL_ADDRESS) == EFI_UNSUPPORTED;
}

static BOOLEAN pci_io_attributes(VOID)
{
    const UINT64 vga = TEST_ATTRIBUTE_VGA_MEMORY | TEST_ATTRIBUTE_VGA_IO;
    EFI_HANDLE *handles = NULL;
    UINTN count = 0;
    UINTN i;
    BOOLEAN valid = 0;

    if (bs->LocateHandleBuffer(EFI_LOCATE_BY_PROTOCOL, pci_io_guid, NULL,
                               &count, &handles) != EFI_SUCCESS) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        EFI_PCI_IO_PROTOCOL *pci = NULL;
        TEST_PCI_ATTRIBUTES attributes;
        UINT64 supported = 0;
        UINT64 before = 0;
        UINT64 off = ~0ULL;
        UINT64 set = 0;

        if (bs->HandleProtocol(handles[i], pci_io_guid, (VOID **)&pci) !=
            EFI_SUCCESS) {
            break;
        }
        attributes = (TEST_PCI_ATTRIBUTES)pci->Attributes;
        if (attributes(pci, TEST_ATTRIBUTES_SUPPORTED, 0, &supported) !=
            EFI_SUCCESS) {
            break;
        }
        if ((supported & vga) != vga) {
            continue;
        }
        valid = attributes(pci, TEST_ATTRIBUTES_GET, 0, &before) ==
                    EFI_SUCCESS && (before & vga) == vga &&
                attributes(pci, TEST_ATTRIBUTES_DISABLE,
                           TEST_ATTRIBUTE_VGA_IO, NULL) == EFI_SUCCESS &&
                attributes(pci, TEST_ATTRIBUTES_GET, 0, &off) ==
                    EFI_SUCCESS && off == (before & ~TEST_ATTRIBUTE_VGA_IO) &&
                attributes(pci, TEST_ATTRIBUTES_SET,
                           TEST_ATTRIBUTE_IO | TEST_ATTRIBUTE_MEMORY, NULL) ==
                    EFI_SUCCESS &&
                attributes(pci, TEST_ATTRIBUTES_GET, 0, &set) ==
                    EFI_SUCCESS &&
                set == (TEST_ATTRIBUTE_IO | TEST_ATTRIBUTE_MEMORY);
        valid = attributes(pci, TEST_ATTRIBUTES_SET, before, NULL) ==
                    EFI_SUCCESS && valid;
        break;
    }
    (void)bs->FreePool(handles);
    return valid;
}

static EFI_STATUS scsi_command(TEST_SCSI_PASS_THRU *PassThru, UINT32 Target,
                               TEST_SCSI_REQUEST_PACKET *Packet, UINT8 *Cdb,
                               UINT8 CdbLength, UINT32 Length,
                               UINT64 Timeout, UINT8 *Sense,
                               UINT8 SenseLength)
{
    clear(Packet, sizeof(*Packet));
    clear(data, Length);
    Packet->Timeout = Timeout;
    Packet->DataBuffer = data;
    Packet->TransferLength = Length;
    Packet->Cdb = Cdb;
    Packet->CdbLength = CdbLength;
    Packet->SenseData = Sense;
    Packet->SenseDataLength = SenseLength;
    return PassThru->PassThru(PassThru, Target, 0, Packet, NULL);
}

/* The disk at ID 1 is limited to ten requests each second. */
static VOID scsi_cases(IA64_TEST_CONTEXT *Test)
{
    const UINT64 minute = 60000U * TEST_100NS_PER_MS;
    UINT8 inquiry[6] = { 0x12U, 0, 0, 0, 36U, 0 };
    UINT8 read[10] = { 0x28U, 0, 0, 0, 0, 0, 0, 0, 1U, 0 };
    UINT8 beyond[10] = { 0x28U, 0, 0x7fU, 0, 0, 0, 0, 0, 1U, 0 };
    TEST_SCSI_REQUEST_PACKET packet;
    TEST_SCSI_PASS_THRU *pass_thru = NULL;
    UINT8 sense[252];
    EFI_STATUS st;
    UINTN i;

    st = bs->LocateProtocol(scsi_pass_thru_guid, NULL, (VOID **)&pass_thru);
    ia64_test_check(Test, "scsi-pass-thru", st == EFI_SUCCESS, st, "locate");
    if (st != EFI_SUCCESS) {
        return;
    }

    st = scsi_command(pass_thru, 0, &packet, inquiry, sizeof(inquiry), 36U, 0,
                      NULL, 0);
    ia64_test_check(Test, "scsi-no-time-limit",
                    st == EFI_SUCCESS && packet.TargetStatus == 0 &&
                        packet.TransferLength == 36U, st, "timeout-zero");

    clear(sense, sizeof(sense));
    st = scsi_command(pass_thru, 0, &packet, beyond, sizeof(beyond), 512U,
                      minute, sense, sizeof(sense));
    ia64_test_check(Test, "scsi-sense",
                    st == EFI_SUCCESS && packet.TargetStatus == 2U &&
                        packet.SenseDataLength == 18U &&
                        (sense[0] & 0x7fU) == 0x70U &&
                        (sense[2] & 0x0fU) == 5U && sense[12] == 0x21U,
                    packet.SenseDataLength, "lba-out-of-range");

    st = scsi_command(pass_thru, 9U, &packet, inquiry, sizeof(inquiry), 36U,
                      minute, NULL, 0);
    ia64_test_check(Test, "scsi-wide-target",
                    st == EFI_TIMEOUT && packet.HostAdapterStatus == 0x11U,
                    st, "selection-timeout");

    for (i = 0, st = EFI_SUCCESS; i < 8U && st == EFI_SUCCESS; i++) {
        st = scsi_command(pass_thru, 1U, &packet, read, sizeof(read), 512U,
                          30U * TEST_100NS_PER_MS, NULL, 0);
    }
    ia64_test_check(Test, "scsi-timeout",
                    st == EFI_TIMEOUT && packet.HostAdapterStatus == 0x09U,
                    st, "host-adapter-status");
    st = scsi_command(pass_thru, 0, &packet, inquiry, sizeof(inquiry), 36U,
                      minute, sense, sizeof(sense));
    if (st == EFI_SUCCESS && packet.TargetStatus == 2U) {
        st = scsi_command(pass_thru, 0, &packet, inquiry, sizeof(inquiry),
                          36U, minute, sense, sizeof(sense));
    }
    ia64_test_check(Test, "scsi-after-timeout",
                    st == EFI_SUCCESS && packet.TargetStatus == 0 &&
                        packet.TransferLength == 36U, st, "inquiry");
}

static EFI_STATUS usb_control(TEST_USB_HC *Hc, UINT8 Address, UINT8 Type,
                              UINT8 Code, UINT16 Value, UINT16 Length,
                              UINTN *DataLength)
{
    TEST_USB_REQUEST request = { Type, Code, Value, 0, Length };
    UINT32 direction = *DataLength == 0 ? TEST_USB_NO_DATA : TEST_USB_IN;
    UINT32 result = 0;

    return Hc->ControlTransfer(Hc, Address, 0, 64U, &request, direction,
                               *DataLength == 0 ? NULL : data, DataLength,
                               1000U, &result);
}

static EFI_STATUS usb_ignore(VOID *Data, UINTN DataLength, VOID *Context,
                             UINT32 Status)
{
    (void)Data;
    (void)DataLength;
    (void)Context;
    (void)Status;
    return EFI_SUCCESS;
}

/* Gives the unconfigured device on Port an address of its own. */
static EFI_STATUS usb_address_port(TEST_USB_HC *Hc, UINT8 Port, UINT8 Address)
{
    UINT16 port_status[2] = { 0, 0 };
    UINTN length = 0;
    EFI_STATUS st;

    /* Connected and not enabled: the firmware does not drive its class. */
    if (Hc->GetRootHubPortStatus(Hc, Port, port_status) != EFI_SUCCESS ||
        (port_status[0] & 3U) != 1U ||
        Hc->SetRootHubPortFeature(Hc, Port, TEST_USB_PORT_RESET) !=
            EFI_SUCCESS) {
        return EFI_NOT_FOUND;
    }
    (void)bs->Stall(20000U);
    (void)Hc->ClearRootHubPortFeature(Hc, Port, TEST_USB_PORT_RESET);
    (void)Hc->SetRootHubPortFeature(Hc, Port, TEST_USB_PORT_ENABLE);
    (void)bs->Stall(20000U);
    st = usb_control(Hc, 0, 0, 5U, Address, 0, &length);
    (void)bs->Stall(5000U);
    return st;
}

/*
 * An INQUIRY through the bulk pipes of a storage device (USB Mass Storage
 * Class Bulk-Only Transport 1.0), with a buffer for much more than it returns.
 */
static VOID usb_bulk_cases(IA64_TEST_CONTEXT *Test, TEST_USB_HC *Hc)
{
    UINT8 command[31] = {
        'U', 'S', 'B', 'C', 1, 0, 0, 0, 36, 0, 0, 0, 0x80, 0, 6,
        0x12, 0, 0, 0, 36,
    };
    UINT8 status[13];
    UINT8 out_toggle = 0;
    UINT8 in_toggle = 0;
    UINT8 in = 0;
    UINT8 out = 0;
    UINT8 address = 90U;
    UINT8 configuration;
    UINT8 ports = 0;
    UINT8 port;
    UINT32 result = 0;
    UINTN length = 0;
    UINTN total = 0;
    UINTN i;
    EFI_STATUS st = EFI_NOT_FOUND;

    (void)Hc->GetRootHubPortNumber(Hc, &ports);
    for (port = 0; port < ports; port++) {
        if (usb_address_port(Hc, port, ++address) == EFI_SUCCESS) {
            length = 512U;
            clear(data, length);
            st = usb_control(Hc, address, 0x80U, 6U, 0x0200U, 512U, &length);
            total = data[2] | ((UINTN)data[3] << 8);
            /* Mass storage, in the first interface descriptor */
            if (st == EFI_SUCCESS && data[14] == 8U) {
                break;
            }
        }
    }
    ia64_test_check(Test, "usb-control-short",
                    port < ports && data[1] == 2U && length == total, st,
                    "configuration-descriptor");
    if (port == ports) {
        return;
    }
    configuration = data[5];
    for (i = 0; i + 3U < length && data[i] != 0; i += data[i]) {
        if (data[i + 1U] == 5U && (data[i + 3U] & 3U) == 2U) {
            *((data[i + 2U] & 0x80U) != 0 ? &in : &out) = data[i + 2U];
        }
    }

    /* The request asks for 18 bytes, the buffer holds more. */
    length = 64U;
    clear(data, length);
    st = usb_control(Hc, address, 0x80U, 6U, 0x0100U, 18U, &length);
    ia64_test_check(Test, "usb-control-request-length",
                    st == EFI_SUCCESS && length == 18U && data[0] == 18U &&
                        data[1] == 1U, st, "device-descriptor");

    length = 0;
    st = usb_control(Hc, address, 0, 9U, configuration, 0, &length);
    if (st == EFI_SUCCESS) {
        length = sizeof(command);
        st = Hc->BulkTransfer(Hc, address, out, 64U, command, &length,
                              &out_toggle, 1000U, &result);
    }
    ia64_test_check(Test, "usb-bulk-out",
                    st == EFI_SUCCESS && length == sizeof(command) &&
                        out_toggle == 1U, st, "command-block");
    length = sizeof(data);
    clear(data, length);
    st = Hc->BulkTransfer(Hc, address, in, 64U, data, &length, &in_toggle,
                          1000U, &result);
    ia64_test_check(Test, "usb-bulk-short",
                    st == EFI_SUCCESS && length == 36U && result == 0 &&
                        in_toggle == 1U && data[4] >= 31U &&
                        ia64_bytes_equal(data + 8, "QEMU    ", 8), st,
                    "inquiry-data");
    length = sizeof(status);
    clear(status, length);
    st = Hc->BulkTransfer(Hc, address, in, 64U, status, &length, &in_toggle,
                          1000U, &result);
    ia64_test_check(Test, "usb-bulk-next",
                    st == EFI_SUCCESS && length == 13U && in_toggle == 0 &&
                        ia64_bytes_equal(status, "USBS", 4) &&
                        status[4] == 1U && status[12] == 0, st,
                    "command-status");
}

static VOID usb_cases(IA64_TEST_CONTEXT *Test)
{
    TEST_USB_HC *hc = NULL;
    TEST_USB_IO *io = NULL;
    CHAR16 *string = NULL;
    UINT8 descriptor[18];
    UINT8 toggle = 0;
    UINT8 address;
    UINT32 state = 0;
    UINTN length;
    EFI_STATUS st;

    st = bs->LocateProtocol(usb_io_guid, NULL, (VOID **)&io);
    if (st == EFI_SUCCESS) {
        st = io->UsbGetDeviceDescriptor(io, descriptor);
    }
    ia64_test_check(Test, "usb-strings",
                    st == EFI_SUCCESS && descriptor[15] != 0 &&
                        io->UsbGetStringDescriptor(io, 0x409U,
                                                   descriptor[15],
                                                   &string) == EFI_SUCCESS &&
                        bs->FreePool(string) == EFI_SUCCESS &&
                        io->UsbGetStringDescriptor(io, 0x407U,
                                                   descriptor[15],
                                                   &string) ==
                            EFI_NOT_FOUND &&
                        io->UsbGetStringDescriptor(io, 0x409U, 0, &string) ==
                            EFI_NOT_FOUND, st, "language-and-index");

    st = bs->LocateProtocol(usb_hc_guid, NULL, (VOID **)&hc);
    ia64_test_check(Test, "usb-controller", st == EFI_SUCCESS, st, "locate");
    if (st != EFI_SUCCESS) {
        return;
    }
    usb_bulk_cases(Test, hc);

    for (address = 1, st = EFI_NOT_FOUND; address < 8U; address++) {
        length = 18U;
        st = usb_control(hc, address, 0x80U, 6U, 0x0100U, 18U, &length);
        if (st == EFI_SUCCESS) {
            break;
        }
    }
    if (st == EFI_SUCCESS) {
        st = hc->AsyncInterruptTransfer(hc, address, 0x82U, 0, 5U, 1, &toggle,
                                        10U, 5U, usb_ignore, NULL);
    }
    if (st == EFI_SUCCESS) {
        st = hc->AsyncInterruptTransfer(hc, address, 0x82U, 0, 5U, 0, &toggle,
                                        0, 0, NULL, NULL);
    }
    ia64_test_check(Test, "usb-interrupt-packet-size", st == EFI_SUCCESS, st,
                    "five-bytes");

    st = hc->Reset(hc, 2U);
    ia64_test_check(Test, "usb-reset-halts",
                    st == EFI_SUCCESS &&
                        hc->GetState(hc, &state) == EFI_SUCCESS &&
                        state == TEST_USB_HALT &&
                        hc->SetState(hc, TEST_USB_OPERATIONAL) ==
                            EFI_SUCCESS &&
                        hc->GetState(hc, &state) == EFI_SUCCESS &&
                        state == TEST_USB_OPERATIONAL, st, "state");
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    /* CompSize 100h, OrigSize 200h, and nothing of the compressed data. */
    static const UINT8 header[8] = { 0, 1, 0, 0, 0, 2, 0, 0 };
    IA64_TEST_CONTEXT test = { SystemTable, "bus", 0, 0, 0 };
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *root = NULL;
    EFI_PCI_IO_PROTOCOL *pci = NULL;
    TEST_DECOMPRESS *decompress = NULL;
    UINT64 supports = 0;
    UINT32 destination = 0;
    UINT32 scratch = 0;
    EFI_STATUS st;

    (void)ImageHandle;
    bs = SystemTable->BootServices;

    st = bs->LocateProtocol(pci_root_guid, NULL, (VOID **)&root);
    if (st == EFI_SUCCESS) {
        st = bs->LocateProtocol(pci_io_guid, NULL, (VOID **)&pci);
    }
    ia64_test_check(&test, "pci", st == EFI_SUCCESS, st, "locate");
    if (st == EFI_SUCCESS) {
        ia64_test_check(&test, "pci-root-extended-register",
                        pci_root_config(root), EFI_DEVICE_ERROR, "config");
        ia64_test_check(&test, "pci-root-allocate-buffer",
                        pci_root_buffers(root), EFI_DEVICE_ERROR,
                        "type-and-free");
        ia64_test_check(&test, "pci-io-config-range",
                        pci_io_config_range(pci), EFI_DEVICE_ERROR, "offset");
        ia64_test_check(&test, "pci-io-dma", pci_io_dma(pci),
                        EFI_DEVICE_ERROR, "map-and-allocate");
        st = ((TEST_PCI_BAR)pci->GetBarAttributes)(pci, 6, &supports, NULL);
        ia64_test_check(&test, "pci-io-bar-index", st == EFI_UNSUPPORTED, st,
                        "bar-6");
        ia64_test_check(&test, "pci-io-attributes", pci_io_attributes(),
                        EFI_DEVICE_ERROR, "vga-decode");
    }

    st = bs->LocateProtocol(decompress_guid, NULL, (VOID **)&decompress);
    if (st == EFI_SUCCESS) {
        st = decompress->GetInfo(decompress, (VOID *)header, sizeof(header),
                                 &destination, &scratch);
    }
    ia64_test_check(&test, "decompress-info",
                    st == EFI_SUCCESS && destination == 0x200U &&
                        scratch != 0, st, "header-only");

    scsi_cases(&test);
    usb_cases(&test);
    ia64_test_done(&test);
    return EFI_SUCCESS;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
