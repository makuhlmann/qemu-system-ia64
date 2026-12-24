/* SPDX-License-Identifier: GPL-2.0-or-later */

#include "services.h"

#define SIG32(A, B, C, D) \
    ((UINT32)(A) | ((UINT32)(B) << 8) | ((UINT32)(C) << 16) | \
     ((UINT32)(D) << 24))

static UINT8 loaded_image_guid[16] = IA64_GUID_LOADED_IMAGE;
static UINT8 loaded_image_device_path_guid[16] =
    IA64_GUID_LOADED_IMAGE_DEVICE_PATH;
static UINT8 hii_package_list_guid[16] = IA64_GUID_HII_PACKAGE_LIST;
static UINT8 device_path_guid[16] = IA64_GUID_DEVICE_PATH;
static UINT8 block_io_guid[16] = IA64_GUID_BLOCK_IO;
static UINT8 disk_io_guid[16] = IA64_GUID_DISK_IO;
static UINT8 gop_guid[16] = IA64_GUID_GOP;
static UINT8 pci_root_guid[16] = IA64_GUID_PCI_ROOT_IO;
static UINT8 pci_io_guid[16] = IA64_GUID_PCI_IO;
static UINT8 tcg_guid[16] = IA64_GUID_TCG;
static UINT8 driver_binding_guid[16] = IA64_GUID_DRIVER_BINDING;
static UINT8 platform_override_guid[16] =
    IA64_GUID_PLATFORM_DRIVER_OVERRIDE;
static UINT8 bus_override_guid[16] =
    IA64_GUID_BUS_SPECIFIC_DRIVER_OVERRIDE;
static UINT8 family_override_guid[16] =
    IA64_GUID_DRIVER_FAMILY_OVERRIDE;
static UINT8 load_file_guid[16] = IA64_GUID_LOAD_FILE;
static UINT8 load_file2_guid[16] = IA64_GUID_LOAD_FILE2;
static UINT8 acpi20_guid[16] = IA64_GUID_ACPI20;
static UINT8 sal_guid[16] = IA64_GUID_SAL;
static UINT8 hcdp_guid[16] = IA64_GUID_HCDP;
static UINT8 smbios_guid[16] = IA64_GUID_SMBIOS;
static UINT8 efi_global_variable_guid[16] = {
    0x61, 0xdf, 0xe4, 0x8b, 0xca, 0x93, 0xd2, 0x11,
    0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c,
};
static UINT8 debug_image_guid[16] = {
    0x77, 0x2e, 0x15, 0x49, 0xda, 0x1a, 0x64, 0x47,
    0xb7, 0xa2, 0x7a, 0xfe, 0xfe, 0xd9, 0x5e, 0x8b,
};
static UINT8 variable_guid[16] = {
    0x15, 0x64, 0x72, 0xe2, 0xe2, 0x5c, 0x49, 0x4c,
    0xb7, 0x2c, 0xf3, 0x47, 0x15, 0xe7, 0x75, 0x7a,
};
static UINT8 connection_test_guid[16] = {
    0x49, 0x41, 0x36, 0x34, 0x43, 0x4f, 0x4e, 0x4e,
    0x45, 0x43, 0x54, 0x54, 0x45, 0x53, 0x54, 0x01,
};
static UINT8 start_image_base_guid[16] = {
    0x49, 0x41, 0x36, 0x34, 0x53, 0x54, 0x41, 0x52,
    0x54, 0x42, 0x41, 0x53, 0x45, 0x00, 0x00, 0x01,
};
static UINT8 start_image_change_guid[16] = {
    0x49, 0x41, 0x36, 0x34, 0x53, 0x54, 0x41, 0x52,
    0x54, 0x43, 0x48, 0x41, 0x4e, 0x47, 0x45, 0x01,
};
static CHAR16 variable_name[] = {
    'I', 'A', '6', '4', 'F', 'u', 'n', 'c', 'T', 'e', 's', 't', 0,
};
static CHAR16 conout_dev_name[] = {
    'C', 'o', 'n', 'O', 'u', 't', 'D', 'e', 'v', 0,
};

typedef struct {
    UINT8 Signature[8];
    UINT8 Checksum;
    UINT8 OemId[6];
    UINT8 Revision;
    UINT32 RsdtAddress;
    UINT32 Length;
    UINT64 XsdtAddress;
    UINT8 ExtendedChecksum;
    UINT8 Reserved[3];
} __attribute__((packed)) TEST_RSDP;

typedef struct {
    UINT32 Signature;
    UINT32 Length;
    UINT8 Revision;
    UINT8 Checksum;
    UINT8 OemId[6];
    UINT8 OemTableId[8];
    UINT32 OemRevision;
    UINT32 CreatorId;
    UINT32 CreatorRevision;
} __attribute__((packed)) TEST_SDT_HEADER;

typedef struct {
    UINT8 SpaceId;
    UINT8 BitWidth;
    UINT8 BitOffset;
    UINT8 AccessSize;
    UINT64 Address;
} __attribute__((packed)) TEST_GAS;

typedef struct {
    UINT8 Descriptor;
    UINT16 Length;
    UINT8 ResourceType;
    UINT8 GeneralFlags;
    UINT8 TypeSpecificFlags;
    UINT64 Granularity;
    UINT64 Minimum;
    UINT64 Maximum;
    UINT64 Translation;
    UINT64 AddressLength;
} __attribute__((packed)) TEST_QWORD_RESOURCE;

typedef struct {
    UINT32 ImageInfoType;
    EFI_LOADED_IMAGE_PROTOCOL *LoadedImageProtocolInstance;
    EFI_HANDLE ImageHandle;
} TEST_DEBUG_IMAGE_INFO_NORMAL;

typedef union {
    UINT32 *ImageInfoType;
    TEST_DEBUG_IMAGE_INFO_NORMAL *NormalImage;
} TEST_DEBUG_IMAGE_INFO;

typedef struct {
    volatile UINT32 UpdateStatus;
    UINT32 TableSize;
    TEST_DEBUG_IMAGE_INFO *Table;
} TEST_DEBUG_IMAGE_INFO_HEADER;

typedef struct {
    UINT64 Status;
    UINT64 Value0;
    UINT64 Value1;
    UINT64 Value2;
} TEST_SAL_RETURN;

typedef TEST_SAL_RETURN (*TEST_SAL_PROC)(UINT64, UINT64, UINT64, UINT64,
                                        UINT64, UINT64, UINT64, UINT64);

typedef struct {
    EFI_MEMORY_DESCRIPTOR *Buffer;
    UINTN MapSize;
    UINTN DescriptorSize;
} TEST_MEMORY_MAP;

typedef struct {
    TEST_MEMORY_MAP MemoryMap;
    TEST_RSDP *Rsdp;
    TEST_SDT_HEADER *Rsdt;
    TEST_SDT_HEADER *Xsdt;
    TEST_SDT_HEADER *Fadt;
    TEST_SDT_HEADER *Madt;
    TEST_SDT_HEADER *Srat;
    TEST_SDT_HEADER *Slit;
    TEST_SDT_HEADER *Cpep;
    TEST_SDT_HEADER *Spmi;
    TEST_SDT_HEADER *Mcfg;
    TEST_SDT_HEADER *Hcdp;
    BOOLEAN HcdpInRoot;
    TEST_SDT_HEADER *Dbgp;
    TEST_SDT_HEADER *Ssdt;
    TEST_SDT_HEADER *Dsdt;
    UINT8 *Facs;
    UINTN RootEntryCount;
    BOOLEAN Valid;
} TEST_TABLE_CONTEXT;

typedef struct _TEST_PLATFORM_DRIVER_OVERRIDE_PROTOCOL
    TEST_PLATFORM_DRIVER_OVERRIDE_PROTOCOL;

struct _TEST_PLATFORM_DRIVER_OVERRIDE_PROTOCOL {
    EFI_STATUS (*GetDriver)(TEST_PLATFORM_DRIVER_OVERRIDE_PROTOCOL *,
                            EFI_HANDLE, EFI_HANDLE *);
    VOID *GetDriverPath;
    VOID *DriverLoaded;
};

typedef struct _TEST_BUS_DRIVER_OVERRIDE_PROTOCOL
    TEST_BUS_DRIVER_OVERRIDE_PROTOCOL;

struct _TEST_BUS_DRIVER_OVERRIDE_PROTOCOL {
    EFI_STATUS (*GetDriver)(TEST_BUS_DRIVER_OVERRIDE_PROTOCOL *,
                            EFI_HANDLE *);
};

typedef struct _TEST_DRIVER_FAMILY_OVERRIDE_PROTOCOL
    TEST_DRIVER_FAMILY_OVERRIDE_PROTOCOL;

struct _TEST_DRIVER_FAMILY_OVERRIDE_PROTOCOL {
    UINT32 (*GetVersion)(TEST_DRIVER_FAMILY_OVERRIDE_PROTOCOL *);
};

typedef struct _TEST_LOAD_FILE_PROTOCOL TEST_LOAD_FILE_PROTOCOL;

struct _TEST_LOAD_FILE_PROTOCOL {
    EFI_STATUS (*LoadFile)(TEST_LOAD_FILE_PROTOCOL *, VOID *, BOOLEAN,
                           UINTN *, VOID *);
};

typedef struct {
    UINT8 Type;
    UINT8 SubType;
    UINT16 Length;
} __attribute__((packed)) TEST_DEVICE_PATH_NODE;

/* The PDH UARTs: UART0 the console (GSI 34), UART1 the debug port (35). */
#define TEST_UART_BASE               0x00000000ff5e0000ULL
#define TEST_UART_SIZE               0x0000000000004000ULL
#define TEST_UART_STRIDE             0x2000U
#define TEST_UART_GSI                34U
/*
 * This suite runs on the zx1 board, which keeps the variable store in the
 * PDH part and not in the flash, and whose clock is the PDH clock: the time
 * services reach both at run time.
 */
#define TEST_NVRAM_BASE              0x00000000ff420000ULL
#define TEST_NVRAM_SIZE              0x0000000000010000ULL
#define TEST_PDH_CLOCK_BASE          0x00000000ff5b8000ULL
#define TEST_PDH_CLOCK_SIZE          0x0000000000002000ULL
/* The rope window, the ioas' registers, where SAL_PCI_CONFIG makes cycles. */
#define TEST_ROPE_WINDOW_BASE        0x00000000fed20000ULL
#define TEST_ROPE_WINDOW_SIZE        0x0000000000010000ULL
/*
 * Rope 4's ioa reads its straps in BUS_MODE (ioa ERS 3.2.2), bit 0 set for
 * AGP, in rope 4's slot of the rope window.  The display adapter is device 1
 * in the PCI-X riser's slot on bus 0x80 (ACPI _UID 1); on the PCI/AGP riser
 * device 0 in the AGP slot on bus 0x80 (_UID 1), or else device 1 in slot 2
 * on rope 3's bus 0x60 (_UID 0x60) -- fw_platform_zx1_display().
 */
#define TEST_ZX1_LBA_BUS_MODE        0x00000000fed28620ULL
#define TEST_ZX1_ROPE3_BUS           0x60U

/*
 * A configuration read on a root's own bus through its ioa's CONFIG_ADDRESS
 * and CONFIG_DATA, in the rope window our firmware opens at FED2_0000 (the
 * root's bus is bus 0 of the pair, ioa ERS 8.10).
 */
static UINT32 test_zx1_root_cfg(UINT8 Rope, UINT8 Device, UINT8 Reg)
{
    volatile UINT8 *csr = (volatile UINT8 *)(UINTN)(0xfed20000ULL +
                                                    Rope * 0x2000ULL);

    *(volatile UINT32 *)(csr + 0x40) = ((UINT32)Device << 11) | (Reg & 0xfcU);
    return *(volatile UINT32 *)(csr + 0x48);
}

static UINT16 test_zx1_root_vendor(UINT8 Rope, UINT8 Device)
{
    return (UINT16)test_zx1_root_cfg(Rope, Device, 0);
}

static void test_zx1_vga(UINT8 *Bus, UINT8 *Device, UINT32 *Uid)
{
    *Bus = 0x80U;
    *Uid = 1U;
    if ((*(volatile UINT64 *)(UINTN)TEST_ZX1_LBA_BUS_MODE & 1U) == 0) {
        *Device = 1U;
        return;
    }
    *Device = 0;
    if (test_zx1_root_vendor(4U, 0) == 0xffffU &&
        test_zx1_root_vendor(3U, 1U) != 0xffffU) {
        *Bus = TEST_ZX1_ROPE3_BUS;
        *Device = 1U;
        *Uid = TEST_ZX1_ROPE3_BUS;
    }
}

static UINT8 test_zx1_vga_bus(void)
{
    UINT8 bus, device;
    UINT32 uid;

    test_zx1_vga(&bus, &device, &uid);
    return bus;
}

static UINT8 test_zx1_vga_device(void)
{
    UINT8 bus, device;
    UINT32 uid;

    test_zx1_vga(&bus, &device, &uid);
    return device;
}

static UINT32 test_zx1_vga_uid(void)
{
    UINT8 bus, device;
    UINT32 uid;

    test_zx1_vga(&bus, &device, &uid);
    return uid;
}

/* zx1's SCSI seat on rope 1, IA64_ZX1_SCSI_BUS/_SLOT in ia64_vpc_abi.h. */
#define TEST_ZX1_SCSI_BUS            0x20U
#define TEST_ZX1_SCSI_SLOT           1U
/* Rope 0's LMMIO share, PCI0's window (IA64_ZX1_ROPE0_MMIO_*). */
#define TEST_ZX1_ROPE0_MMIO_BASE     0x0000000080000000ULL
#define TEST_ZX1_ROPE0_MMIO_SIZE     0x0000000010000000ULL
#define TEST_SPARSE_IO_BASE          0x00000ffffc000000ULL
#define TEST_SPARSE_IO_SIZE          0x0000000004000000ULL
#define TEST_PDH_PM_BASE             0x00000000ff5c1000ULL
#define TEST_HCDP_LENGTH             136U
#define TEST_CONOUT_DEV_SIZE         242U
#define TEST_DEVICE_PATH_PNP0501     0x050141d0U

#define TEST_SAL_GET_STATE_INFO      0x01000001ULL
#define TEST_SAL_GET_STATE_INFO_SIZE 0x01000002ULL
#define TEST_SAL_CLEAR_STATE_INFO    0x01000003ULL
#define TEST_SAL_SUCCESS             0ULL
#define TEST_SAL_NO_INFORMATION      ((UINT64)-5)

static VOID *find_config_table(EFI_SYSTEM_TABLE *SystemTable,
                               const UINT8 *Guid)
{
    UINTN i;

    for (i = 0; i < SystemTable->NumberOfTableEntries; i++) {
        if (ia64_bytes_equal(SystemTable->ConfigurationTable[i].VendorGuid,
                             Guid, 16)) {
            return (VOID *)(UINTN)
                SystemTable->ConfigurationTable[i].VendorTable;
        }
    }
    return NULL;
}

static UINT16 get_u16(const VOID *Address)
{
    const UINT8 *p = (const UINT8 *)Address;

    return (UINT16)p[0] | ((UINT16)p[1] << 8);
}

static UINT32 get_u32(const VOID *Address)
{
    const UINT8 *p = (const UINT8 *)Address;

    return (UINT32)p[0] | ((UINT32)p[1] << 8) |
           ((UINT32)p[2] << 16) | ((UINT32)p[3] << 24);
}

static UINT64 get_u64(const VOID *Address)
{
    const UINT8 *p = (const UINT8 *)Address;

    return (UINT64)get_u32(p) | ((UINT64)get_u32(p + 4) << 32);
}

static VOID zero_bytes(VOID *Address, UINTN Length)
{
    UINT8 *p = (UINT8 *)Address;
    UINTN i;

    for (i = 0; i < Length; i++) {
        p[i] = 0;
    }
}

static BOOLEAN get_memory_map(EFI_SYSTEM_TABLE *SystemTable,
                              TEST_MEMORY_MAP *Map)
{
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    UINTN key = 0;
    UINT32 version = 0;
    EFI_STATUS status;

    Map->Buffer = NULL;
    Map->MapSize = 0;
    Map->DescriptorSize = 0;
    status = bs->GetMemoryMap(&Map->MapSize, NULL, NULL,
                              &Map->DescriptorSize, &version);
    if (status != EFI_BUFFER_TOO_SMALL || Map->MapSize == 0 ||
        Map->DescriptorSize < sizeof(EFI_MEMORY_DESCRIPTOR)) {
        return 0;
    }
    Map->MapSize += 8U * Map->DescriptorSize;
    if (bs->AllocatePool(EfiLoaderData, Map->MapSize,
                         (VOID **)&Map->Buffer) != EFI_SUCCESS) {
        Map->Buffer = NULL;
        return 0;
    }
    status = bs->GetMemoryMap(&Map->MapSize, Map->Buffer, &key,
                              &Map->DescriptorSize, &version);
    if (status != EFI_SUCCESS || version != 1U) {
        (void)bs->FreePool(Map->Buffer);
        Map->Buffer = NULL;
        return 0;
    }
    return 1;
}

static VOID put_memory_map(EFI_SYSTEM_TABLE *SystemTable,
                           TEST_MEMORY_MAP *Map)
{
    if (Map->Buffer != NULL) {
        (void)SystemTable->BootServices->FreePool(Map->Buffer);
        Map->Buffer = NULL;
    }
}

static BOOLEAN memory_range_has_type(const TEST_MEMORY_MAP *Map,
                                     UINT64 Address, UINT64 Length,
                                     UINT32 Type, UINT64 RequiredAttributes)
{
    UINT64 range_end = Address + Length;
    UINTN offset;

    if (Map->Buffer == NULL || Length == 0 || range_end < Address) {
        return 0;
    }
    for (offset = 0; offset + sizeof(EFI_MEMORY_DESCRIPTOR) <= Map->MapSize;
         offset += Map->DescriptorSize) {
        const EFI_MEMORY_DESCRIPTOR *descriptor =
            (const EFI_MEMORY_DESCRIPTOR *)((const UINT8 *)Map->Buffer +
                                             offset);
        UINT64 descriptor_end = descriptor->PhysicalStart +
            descriptor->NumberOfPages * EFI_PAGE_SIZE;

        if (descriptor_end < descriptor->PhysicalStart) {
            continue;
        }
        if (descriptor->Type == Type &&
            (descriptor->Attribute & RequiredAttributes) ==
                RequiredAttributes &&
            Address >= descriptor->PhysicalStart &&
            range_end <= descriptor_end) {
            return 1;
        }
    }
    return 0;
}

static BOOLEAN memory_range_is_mapped(const TEST_MEMORY_MAP *Map,
                                      UINT64 Address, UINT64 Length)
{
    UINT64 range_end = Address + Length;
    UINTN offset;

    if (Map->Buffer == NULL || Length == 0 || range_end < Address) {
        return 0;
    }
    for (offset = 0; offset + sizeof(EFI_MEMORY_DESCRIPTOR) <= Map->MapSize;
         offset += Map->DescriptorSize) {
        const EFI_MEMORY_DESCRIPTOR *descriptor =
            (const EFI_MEMORY_DESCRIPTOR *)((const UINT8 *)Map->Buffer +
                                             offset);
        UINT64 descriptor_end = descriptor->PhysicalStart +
            descriptor->NumberOfPages * EFI_PAGE_SIZE;

        if (descriptor_end >= descriptor->PhysicalStart &&
            Address >= descriptor->PhysicalStart &&
            range_end <= descriptor_end) {
            return 1;
        }
    }
    return 0;
}

static BOOLEAN acpi_reclaim_range(const TEST_MEMORY_MAP *Map,
                                  const VOID *Address, UINTN Length)
{
    UINT64 start = (UINT64)(UINTN)Address;

    return memory_range_has_type(Map, start, Length,
                                 EfiACPIReclaimMemory, 0);
}

static BOOLEAN acpi_nvs_range(const TEST_MEMORY_MAP *Map,
                              const VOID *Address, UINTN Length)
{
    UINT64 start = (UINT64)(UINTN)Address;

    return memory_range_has_type(Map, start, Length, EfiACPIMemoryNVS, 0);
}

static BOOLEAN valid_sdt(const TEST_MEMORY_MAP *Map,
                         const TEST_SDT_HEADER *Header, UINT32 Signature,
                         UINT8 MinimumRevision, UINT32 MinimumLength)
{
    UINT32 length;

    if (!acpi_reclaim_range(Map, Header, sizeof(*Header))) {
        return 0;
    }
    length = get_u32((const UINT8 *)Header + 4);
    if (get_u32(Header) != Signature || length < MinimumLength ||
        length > 0x10000U || Header->Revision < MinimumRevision ||
        !acpi_reclaim_range(Map, Header, length)) {
        return 0;
    }
    return ia64_checksum8(Header, length) == 0;
}

static BOOLEAN assign_root_table(TEST_TABLE_CONTEXT *Context,
                                 TEST_SDT_HEADER *Header)
{
    TEST_SDT_HEADER **slot = NULL;

    switch (get_u32(Header)) {
    case SIG32('F', 'A', 'C', 'P'):
        slot = &Context->Fadt;
        break;
    case SIG32('A', 'P', 'I', 'C'):
        slot = &Context->Madt;
        break;
    case SIG32('S', 'R', 'A', 'T'):
        slot = &Context->Srat;
        break;
    case SIG32('S', 'L', 'I', 'T'):
        slot = &Context->Slit;
        break;
    case SIG32('C', 'P', 'E', 'P'):
        slot = &Context->Cpep;
        break;
    case SIG32('S', 'P', 'M', 'I'):
        slot = &Context->Spmi;
        break;
    case SIG32('M', 'C', 'F', 'G'):
        slot = &Context->Mcfg;
        break;
    case SIG32('H', 'C', 'D', 'P'):
        slot = &Context->Hcdp;
        Context->HcdpInRoot = 1;
        break;
    case SIG32('D', 'B', 'G', 'P'):
        slot = &Context->Dbgp;
        break;
    case SIG32('S', 'S', 'D', 'T'):
        slot = &Context->Ssdt;
        break;
    default:
        /* Unknown, checksum-valid SDTs are legal root-table entries. */
        return 1;
    }
    if (*slot != NULL) {
        return 0;
    }
    *slot = Header;
    return 1;
}

static BOOLEAN init_table_context(EFI_SYSTEM_TABLE *SystemTable,
                                  TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 rsdp_signature[8] = {
        'R', 'S', 'D', ' ', 'P', 'T', 'R', ' ',
    };
    UINT32 rsdt_length;
    UINT32 xsdt_length;
    UINTN rsdt_count;
    UINTN xsdt_count;
    UINTN i;

    zero_bytes(Context, sizeof(*Context));
    if (!get_memory_map(SystemTable, &Context->MemoryMap)) {
        return 0;
    }
    Context->Rsdp = (TEST_RSDP *)find_config_table(SystemTable, acpi20_guid);
    if (!acpi_reclaim_range(&Context->MemoryMap, Context->Rsdp,
                            sizeof(*Context->Rsdp)) ||
        !ia64_bytes_equal(Context->Rsdp->Signature, rsdp_signature,
                          sizeof(rsdp_signature)) ||
        Context->Rsdp->Revision < 2U ||
        get_u32((UINT8 *)Context->Rsdp + 20) < sizeof(*Context->Rsdp) ||
        get_u32((UINT8 *)Context->Rsdp + 20) > 4096U ||
        ia64_checksum8(Context->Rsdp, 20) != 0 ||
        ia64_checksum8(Context->Rsdp,
                       get_u32((UINT8 *)Context->Rsdp + 20)) != 0) {
        return 0;
    }

    Context->Rsdt = (TEST_SDT_HEADER *)(UINTN)
        get_u32((UINT8 *)Context->Rsdp + 16);
    Context->Xsdt = (TEST_SDT_HEADER *)(UINTN)
        get_u64((UINT8 *)Context->Rsdp + 24);
    if (!valid_sdt(&Context->MemoryMap, Context->Rsdt,
                   SIG32('R', 'S', 'D', 'T'), 1, sizeof(TEST_SDT_HEADER)) ||
        !valid_sdt(&Context->MemoryMap, Context->Xsdt,
                   SIG32('X', 'S', 'D', 'T'), 1, sizeof(TEST_SDT_HEADER))) {
        return 0;
    }
    rsdt_length = get_u32((UINT8 *)Context->Rsdt + 4);
    xsdt_length = get_u32((UINT8 *)Context->Xsdt + 4);
    if (((rsdt_length - sizeof(TEST_SDT_HEADER)) & 3U) != 0 ||
        ((xsdt_length - sizeof(TEST_SDT_HEADER)) & 7U) != 0) {
        return 0;
    }
    rsdt_count = (rsdt_length - sizeof(TEST_SDT_HEADER)) / 4U;
    xsdt_count = (xsdt_length - sizeof(TEST_SDT_HEADER)) / 8U;
    if (rsdt_count != xsdt_count || xsdt_count < 4U) {
        return 0;
    }
    Context->RootEntryCount = xsdt_count;
    for (i = 0; i < xsdt_count; i++) {
        UINT64 address = get_u64((UINT8 *)Context->Xsdt +
                                 sizeof(TEST_SDT_HEADER) + i * 8U);
        UINT32 rsdt_address = get_u32((UINT8 *)Context->Rsdt +
                                      sizeof(TEST_SDT_HEADER) + i * 4U);
        TEST_SDT_HEADER *header = (TEST_SDT_HEADER *)(UINTN)address;

        if (address == 0 || (UINT32)address != rsdt_address ||
            !acpi_reclaim_range(&Context->MemoryMap, header,
                                sizeof(*header)) ||
            !valid_sdt(&Context->MemoryMap, header, get_u32(header), 1,
                       sizeof(TEST_SDT_HEADER)) ||
            !assign_root_table(Context, header)) {
            return 0;
        }
    }
    /* As on the rx2600, the HCDP is reached through EFI only. */
    if (Context->Hcdp == NULL) {
        Context->Hcdp = find_config_table(SystemTable, hcdp_guid);
    }
    if (Context->Fadt == NULL || Context->Madt == NULL ||
        Context->Hcdp == NULL || Context->Ssdt == NULL) {
        return 0;
    }

    if (get_u32((UINT8 *)Context->Fadt + 4) < 148U) {
        return 0;
    }
    Context->Facs = (UINT8 *)(UINTN)get_u64((UINT8 *)Context->Fadt + 132);
    Context->Dsdt = (TEST_SDT_HEADER *)(UINTN)
        get_u64((UINT8 *)Context->Fadt + 140);
    if (Context->Facs == NULL || Context->Dsdt == NULL ||
        ((UINTN)Context->Facs & 63U) != 0 ||
        !acpi_nvs_range(&Context->MemoryMap, Context->Facs, 8) ||
        get_u32(Context->Facs) != SIG32('F', 'A', 'C', 'S') ||
        get_u32(Context->Facs + 4) < 64U ||
        !acpi_nvs_range(&Context->MemoryMap, Context->Facs,
                        get_u32(Context->Facs + 4)) ||
        !valid_sdt(&Context->MemoryMap, Context->Dsdt,
                   SIG32('D', 'S', 'D', 'T'), 2,
                   sizeof(TEST_SDT_HEADER))) {
        return 0;
    }
    Context->Valid = 1;
    return 1;
}

static VOID release_table_context(EFI_SYSTEM_TABLE *SystemTable,
                                  TEST_TABLE_CONTEXT *Context)
{
    put_memory_map(SystemTable, &Context->MemoryMap);
    Context->Valid = 0;
}

static BOOLEAN test_memory_services(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_MEMORY_DESCRIPTOR *map = NULL;
    EFI_PHYSICAL_ADDRESS pages = 0;
    VOID *pool = NULL;
    UINTN map_size = 0;
    UINTN map_key = 0;
    UINTN descriptor_size = 0;
    UINT32 descriptor_version = 0;
    EFI_STATUS status;
    BOOLEAN ok = 0;

    status = bs->GetMemoryMap(&map_size, NULL, NULL, &descriptor_size,
                              &descriptor_version);
    if (status != EFI_BUFFER_TOO_SMALL || map_size == 0 ||
        descriptor_size < sizeof(EFI_MEMORY_DESCRIPTOR)) {
        return 0;
    }
    map_size += 4U * descriptor_size;
    if (bs->AllocatePool(EfiLoaderData, map_size, (VOID **)&map) !=
        EFI_SUCCESS) {
        return 0;
    }
    status = bs->GetMemoryMap(&map_size, map, &map_key, &descriptor_size,
                              &descriptor_version);
    if (status != EFI_SUCCESS || descriptor_version != 1U) {
        goto out;
    }
    if (bs->AllocatePages(AllocateAnyPages, EfiLoaderData, 2, &pages) !=
            EFI_SUCCESS ||
        pages == 0 || bs->FreePages(pages, 2) != EFI_SUCCESS) {
        goto out;
    }
    pages = 0;
    if (bs->AllocatePool(EfiLoaderData, 37, &pool) != EFI_SUCCESS ||
        pool == NULL || bs->FreePool(pool) != EFI_SUCCESS) {
        goto out;
    }
    pool = NULL;
    ok = 1;
out:
    if (pool != NULL) {
        (void)bs->FreePool(pool);
    }
    (void)bs->FreePool(map);
    return ok;
}

static VOID test_event_count(EFI_EVENT Event, VOID *Context)
{
    (void)Event;
    (*(UINTN *)Context)++;
}

static BOOLEAN test_event_services(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    static UINTN count[2];
    EFI_EVENT exit_events[2] = { NULL, NULL };
    EFI_EVENT event = NULL;
    EFI_STATUS status;

    if (bs->CreateEvent(0, TPL_APPLICATION, NULL, NULL, &event) !=
            EFI_SUCCESS ||
        event == NULL) {
        return 0;
    }
    status = bs->CheckEvent(event);
    if (status != EFI_NOT_READY || bs->SignalEvent(event) != EFI_SUCCESS ||
        bs->CheckEvent(event) != EFI_SUCCESS ||
        bs->CheckEvent(event) != EFI_NOT_READY ||
        bs->CloseEvent(event) != EFI_SUCCESS) {
        return 0;
    }

    /* SignalEvent signals the supplied event, not each one of its type. */
    if (bs->CreateEvent(EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_CALLBACK,
                        test_event_count, &count[0], &exit_events[0]) !=
            EFI_SUCCESS ||
        bs->CreateEvent(EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_CALLBACK,
                        test_event_count, &count[1], &exit_events[1]) !=
            EFI_SUCCESS ||
        bs->SignalEvent(exit_events[0]) != EFI_SUCCESS ||
        count[0] != 1U || count[1] != 0 ||
        bs->CloseEvent(exit_events[0]) != EFI_SUCCESS ||
        bs->CloseEvent(exit_events[1]) != EFI_SUCCESS) {
        return 0;
    }

    /* WatchdogData may have binary data after its string (EFI 1.10 5.5). */
    return bs->SetWatchdogTimer(300U, 0x10000U, 5U,
                                (CHAR16 *)(VOID *)"A\0\0\0x") ==
               EFI_SUCCESS &&
           bs->SetWatchdogTimer(0, 0, 0, NULL) == EFI_SUCCESS;
}

/* A value that is not a handle gives EFI_INVALID_PARAMETER (EFI 1.10 5.3). */
static BOOLEAN test_invalid_handles(EFI_HANDLE ImageHandle,
                                    EFI_BOOT_SERVICES *bs)
{
    static UINT64 storage[8];
    static UINT8 marker_guid[16] = {
        0x4d, 0x55, 0x4c, 0x54, 0x49, 0x50, 0x52, 0x4f,
        0x54, 0x4f, 0x43, 0x4f, 0x4c, 0x00, 0x00, 0x03,
    };
    EFI_HANDLE bogus = storage;
    EFI_HANDLE handle = storage;
    VOID *interface = NULL;
    VOID **protocols = NULL;
    UINTN count = 0;

    return bs->HandleProtocol(bogus, loaded_image_guid, &interface) ==
               EFI_INVALID_PARAMETER &&
           bs->OpenProtocol(bogus, loaded_image_guid, &interface, ImageHandle,
                            NULL, EFI_OPEN_PROTOCOL_GET_PROTOCOL) ==
               EFI_INVALID_PARAMETER &&
           bs->OpenProtocol(ImageHandle, loaded_image_guid, &interface, bogus,
                            NULL, EFI_OPEN_PROTOCOL_EXCLUSIVE) ==
               EFI_INVALID_PARAMETER &&
           bs->CloseProtocol(bogus, loaded_image_guid, ImageHandle, NULL) ==
               EFI_INVALID_PARAMETER &&
           bs->InstallProtocolInterface(&handle, marker_guid,
                                        EFI_NATIVE_INTERFACE, NULL) ==
               EFI_INVALID_PARAMETER &&
           bs->InstallMultipleProtocolInterfaces(&handle, marker_guid, NULL,
                                                 NULL) ==
               EFI_INVALID_PARAMETER &&
           bs->UninstallProtocolInterface(bogus, marker_guid, NULL) ==
               EFI_INVALID_PARAMETER &&
           bs->ReinstallProtocolInterface(bogus, marker_guid, NULL, NULL) ==
               EFI_INVALID_PARAMETER &&
           bs->ProtocolsPerHandle(bogus, &protocols, &count) ==
               EFI_INVALID_PARAMETER &&
           bs->DisconnectController(bogus, NULL, NULL) ==
               EFI_INVALID_PARAMETER;
}

/* The map key does not change, because the memory map does not. */
static BOOLEAN test_map_key_after_install(EFI_BOOT_SERVICES *bs)
{
    static UINT8 marker_guid[16] = {
        0x4d, 0x55, 0x4c, 0x54, 0x49, 0x50, 0x52, 0x4f,
        0x54, 0x4f, 0x43, 0x4f, 0x4c, 0x00, 0x00, 0x04,
    };
    EFI_HANDLE handle = NULL;
    UINTN size = 0;
    UINTN before = 0;
    UINTN after = 0;
    UINTN descriptor_size = 0;
    UINT32 version = 0;

    if (bs->GetMemoryMap(&size, NULL, &before, &descriptor_size, &version) !=
            EFI_BUFFER_TOO_SMALL ||
        bs->InstallProtocolInterface(&handle, marker_guid,
                                     EFI_NATIVE_INTERFACE, NULL) !=
            EFI_SUCCESS) {
        return 0;
    }
    size = 0;
    (void)bs->GetMemoryMap(&size, NULL, &after, &descriptor_size, &version);
    return bs->UninstallProtocolInterface(handle, marker_guid, NULL) ==
               EFI_SUCCESS &&
           after == before;
}

static BOOLEAN test_conout_protocol_list(EFI_SYSTEM_TABLE *SystemTable)
{
    static const UINT8 text_output_guid[16] = {
        0xc2, 0x77, 0x74, 0x38, 0xc7, 0x69, 0xd2, 0x11,
        0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b,
    };
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    VOID **protocols = NULL;
    UINTN count = 0;
    UINTN i;
    BOOLEAN found = 0;

    if (bs->ProtocolsPerHandle(SystemTable->ConsoleOutHandle, &protocols,
                               &count) != EFI_SUCCESS) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (ia64_bytes_equal(protocols[i], text_output_guid,
                             sizeof(text_output_guid))) {
            found = 1;
        }
    }
    return bs->FreePool(protocols) == EFI_SUCCESS && found;
}

static BOOLEAN test_protocol_services(EFI_HANDLE ImageHandle,
                                      EFI_SYSTEM_TABLE *SystemTable,
                                      EFI_LOADED_IMAGE_PROTOCOL **Loaded)
{
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    VOID *opened = NULL;
    VOID *located = NULL;

    if (bs->HandleProtocol(ImageHandle, loaded_image_guid,
                           (VOID **)&loaded) != EFI_SUCCESS ||
        loaded == NULL || loaded->DeviceHandle == NULL ||
        bs->OpenProtocol(ImageHandle, loaded_image_guid, &opened,
                         ImageHandle, NULL,
                         EFI_OPEN_PROTOCOL_GET_PROTOCOL) != EFI_SUCCESS ||
        opened != loaded ||
        bs->CloseProtocol(ImageHandle, loaded_image_guid,
                          ImageHandle, NULL) != EFI_SUCCESS ||
        bs->LocateProtocol(device_path_guid, NULL, &located) != EFI_SUCCESS ||
        located == NULL ||
        !test_invalid_handles(ImageHandle, bs) ||
        !test_map_key_after_install(bs) ||
        !test_conout_protocol_list(SystemTable)) {
        return 0;
    }
    *Loaded = loaded;
    return 1;
}

static BOOLEAN test_multiple_protocol_services(EFI_SYSTEM_TABLE *SystemTable)
{
    static UINT8 marker1_guid[16] = {
        0x4d, 0x55, 0x4c, 0x54, 0x49, 0x50, 0x52, 0x4f,
        0x54, 0x4f, 0x43, 0x4f, 0x4c, 0x00, 0x00, 0x01,
    };
    static UINT8 marker2_guid[16] = {
        0x4d, 0x55, 0x4c, 0x54, 0x49, 0x50, 0x52, 0x4f,
        0x54, 0x4f, 0x43, 0x4f, 0x4c, 0x00, 0x00, 0x02,
    };
    struct {
        TEST_DEVICE_PATH_NODE Pci;
        UINT8 Function;
        UINT8 Device;
        TEST_DEVICE_PATH_NODE End;
    } __attribute__((packed, aligned(8))) path1 = {
        { 0x01, 0x01, 6 }, 0, 30, { 0x7f, 0xff, 4 },
    }, path2 = {
        { 0x01, 0x01, 6 }, 0, 30, { 0x7f, 0xff, 4 },
    };
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_HANDLE handle = NULL;
    EFI_HANDLE path_handle = NULL;
    EFI_HANDLE duplicate = NULL;
    UINT8 interface1 = 1;
    UINT8 interface2 = 2;
    UINT8 wrong_interface = 3;
    VOID *located1 = NULL;
    VOID *located2 = NULL;
    BOOLEAN handle_installed = 0;
    BOOLEAN path_installed = 0;
    BOOLEAN ok = 0;

    if (bs->InstallMultipleProtocolInterfaces(
            &duplicate, marker1_guid, &interface1,
            marker1_guid, &interface2, NULL) != EFI_INVALID_PARAMETER ||
        duplicate != NULL) {
        return 0;
    }
    if (bs->InstallMultipleProtocolInterfaces(
            &handle, marker1_guid, &interface1,
            marker2_guid, &interface2, NULL) != EFI_SUCCESS ||
        handle == NULL) {
        goto out;
    }
    handle_installed = 1;

    if (bs->UninstallMultipleProtocolInterfaces(
            handle, marker1_guid, &interface1,
            marker2_guid, &wrong_interface, NULL) !=
            EFI_INVALID_PARAMETER ||
        bs->HandleProtocol(handle, marker1_guid, &located1) != EFI_SUCCESS ||
        located1 != &interface1 ||
        bs->HandleProtocol(handle, marker2_guid, &located2) != EFI_SUCCESS ||
        located2 != &interface2) {
        goto out;
    }

    if (bs->InstallMultipleProtocolInterfaces(
            &path_handle, device_path_guid, &path1,
            marker1_guid, &interface1, NULL) != EFI_SUCCESS ||
        path_handle == NULL) {
        goto out;
    }
    path_installed = 1;
    if (bs->InstallMultipleProtocolInterfaces(
            &duplicate, device_path_guid, &path2, NULL) !=
            EFI_ALREADY_STARTED || duplicate != NULL) {
        goto out;
    }
    ok = 1;

out:
    if (path_installed &&
        bs->UninstallMultipleProtocolInterfaces(
            path_handle, marker1_guid, &interface1,
            device_path_guid, &path1, NULL) != EFI_SUCCESS) {
        ok = 0;
    }
    if (handle_installed &&
        bs->UninstallMultipleProtocolInterfaces(
            handle, marker1_guid, &interface1,
            marker2_guid, &interface2, NULL) != EFI_SUCCESS) {
        ok = 0;
    }
    return ok;
}

#define TEST_CONNECT_DRIVER_COUNT 8U

static EFI_HANDLE test_connect_driver_handles[TEST_CONNECT_DRIVER_COUNT];
static EFI_DRIVER_BINDING_PROTOCOL
    test_connect_bindings[TEST_CONNECT_DRIVER_COUNT];
static TEST_DRIVER_FAMILY_OVERRIDE_PROTOCOL test_family_overrides[2];
static EFI_HANDLE test_primary_controller;
static EFI_HANDLE test_secondary_controller;
static UINT8 test_start_order[TEST_CONNECT_DRIVER_COUNT + 1U];
static UINTN test_start_count;

static UINTN test_binding_index(EFI_DRIVER_BINDING_PROTOCOL *This)
{
    UINTN i;

    for (i = 0; i < TEST_CONNECT_DRIVER_COUNT; i++) {
        if (This == &test_connect_bindings[i]) {
            return i;
        }
    }
    return TEST_CONNECT_DRIVER_COUNT;
}

static EFI_STATUS test_driver_supported(EFI_DRIVER_BINDING_PROTOCOL *This,
                                        EFI_HANDLE ControllerHandle,
                                        VOID *RemainingDevicePath)
{
    UINTN index = test_binding_index(This);

    if (RemainingDevicePath != NULL || index >= TEST_CONNECT_DRIVER_COUNT) {
        return EFI_UNSUPPORTED;
    }
    if ((ControllerHandle == test_primary_controller && index < 7U) ||
        (ControllerHandle == test_secondary_controller && index == 7U)) {
        return EFI_SUCCESS;
    }
    return EFI_UNSUPPORTED;
}

static EFI_STATUS test_driver_start(EFI_DRIVER_BINDING_PROTOCOL *This,
                                    EFI_HANDLE ControllerHandle,
                                    VOID *RemainingDevicePath)
{
    UINTN index = test_binding_index(This);

    if (test_driver_supported(This, ControllerHandle,
                              RemainingDevicePath) != EFI_SUCCESS ||
        test_start_count >= sizeof(test_start_order)) {
        return EFI_DEVICE_ERROR;
    }
    test_start_order[test_start_count++] = (UINT8)index;
    return index == 7U ? EFI_ALREADY_STARTED : EFI_SUCCESS;
}

static EFI_STATUS test_driver_stop(EFI_DRIVER_BINDING_PROTOCOL *This,
                                   EFI_HANDLE ControllerHandle,
                                   UINTN NumberOfChildren,
                                   EFI_HANDLE *ChildHandleBuffer)
{
    (void)This;
    (void)ControllerHandle;
    (void)NumberOfChildren;
    (void)ChildHandleBuffer;
    return EFI_SUCCESS;
}

static EFI_STATUS test_platform_get_driver(
    TEST_PLATFORM_DRIVER_OVERRIDE_PROTOCOL *This,
    EFI_HANDLE ControllerHandle, EFI_HANDLE *DriverImageHandle)
{
    (void)This;
    if (DriverImageHandle == NULL ||
        ControllerHandle != test_primary_controller) {
        return EFI_NOT_FOUND;
    }
    if (*DriverImageHandle == NULL) {
        *DriverImageHandle = test_connect_driver_handles[1];
        return EFI_SUCCESS;
    }
    return *DriverImageHandle == test_connect_driver_handles[1] ?
        EFI_NOT_FOUND : EFI_INVALID_PARAMETER;
}

static EFI_STATUS test_bus_get_driver(
    TEST_BUS_DRIVER_OVERRIDE_PROTOCOL *This,
    EFI_HANDLE *DriverImageHandle)
{
    (void)This;
    if (DriverImageHandle == NULL) {
        return EFI_INVALID_PARAMETER;
    }
    if (*DriverImageHandle == NULL) {
        *DriverImageHandle = test_connect_driver_handles[4];
        return EFI_SUCCESS;
    }
    return *DriverImageHandle == test_connect_driver_handles[4] ?
        EFI_NOT_FOUND : EFI_INVALID_PARAMETER;
}

static UINT32 test_family_get_version(
    TEST_DRIVER_FAMILY_OVERRIDE_PROTOCOL *This)
{
    return This == &test_family_overrides[0] ? 10U : 20U;
}

static BOOLEAN test_controller_services(EFI_SYSTEM_TABLE *SystemTable)
{
    static const UINT8 expected_order[] = { 0, 1, 3, 2, 4, 6, 5 };
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    TEST_PLATFORM_DRIVER_OVERRIDE_PROTOCOL platform = {
        test_platform_get_driver, NULL, NULL,
    };
    TEST_BUS_DRIVER_OVERRIDE_PROTOCOL bus = { test_bus_get_driver };
    EFI_HANDLE platform_handle = NULL;
    EFI_HANDLE explicit_drivers[2];
    UINT8 primary_token = 1;
    UINT8 secondary_token = 2;
    BOOLEAN family_installed[2] = { 0, 0 };
    BOOLEAN platform_installed = 0;
    BOOLEAN bus_installed = 0;
    BOOLEAN primary_installed = 0;
    BOOLEAN secondary_installed = 0;
    BOOLEAN cleanup_ok = 1;
    BOOLEAN ok = 0;
    UINTN installed_drivers = 0;
    UINTN i;
    EFI_STATUS status;

    zero_bytes(test_connect_driver_handles,
               sizeof(test_connect_driver_handles));
    zero_bytes(test_connect_bindings, sizeof(test_connect_bindings));
    zero_bytes(test_start_order, sizeof(test_start_order));
    test_start_count = 0;
    test_primary_controller = NULL;
    test_secondary_controller = NULL;
    test_family_overrides[0].GetVersion = test_family_get_version;
    test_family_overrides[1].GetVersion = test_family_get_version;

    status = bs->InstallProtocolInterface(
        &test_primary_controller, connection_test_guid,
        EFI_NATIVE_INTERFACE, &primary_token);
    if (status != EFI_SUCCESS) {
        goto out;
    }
    primary_installed = 1;
    status = bs->InstallProtocolInterface(
        &test_secondary_controller, connection_test_guid,
        EFI_NATIVE_INTERFACE, &secondary_token);
    if (status != EFI_SUCCESS) {
        goto out;
    }
    secondary_installed = 1;

    for (i = 0; i < TEST_CONNECT_DRIVER_COUNT; i++) {
        EFI_HANDLE handle = NULL;

        test_connect_bindings[i].Supported = test_driver_supported;
        test_connect_bindings[i].Start = test_driver_start;
        test_connect_bindings[i].Stop = test_driver_stop;
        test_connect_bindings[i].Version = 0x100U + (UINT32)i;
        status = bs->InstallProtocolInterface(
            &handle, driver_binding_guid, EFI_NATIVE_INTERFACE,
            &test_connect_bindings[i]);
        if (status != EFI_SUCCESS) {
            goto out;
        }
        test_connect_driver_handles[i] = handle;
        test_connect_bindings[i].ImageHandle = handle;
        test_connect_bindings[i].DriverBindingHandle = handle;
        installed_drivers++;
    }

    for (i = 0; i < 2U; i++) {
        status = bs->InstallProtocolInterface(
            &test_connect_driver_handles[2U + i], family_override_guid,
            EFI_NATIVE_INTERFACE, &test_family_overrides[i]);
        if (status != EFI_SUCCESS) {
            goto out;
        }
        family_installed[i] = 1;
    }
    status = bs->InstallProtocolInterface(
        &test_primary_controller, bus_override_guid,
        EFI_NATIVE_INTERFACE, &bus);
    if (status != EFI_SUCCESS) {
        goto out;
    }
    bus_installed = 1;
    status = bs->InstallProtocolInterface(
        &platform_handle, platform_override_guid,
        EFI_NATIVE_INTERFACE, &platform);
    if (status != EFI_SUCCESS) {
        goto out;
    }
    platform_installed = 1;

    explicit_drivers[0] = test_connect_driver_handles[0];
    explicit_drivers[1] = NULL;
    status = bs->ConnectController(test_primary_controller,
                                   explicit_drivers, NULL, 0);
    if (status != EFI_SUCCESS ||
        test_start_count != sizeof(expected_order) ||
        !ia64_bytes_equal(test_start_order, expected_order,
                          sizeof(expected_order))) {
        goto out;
    }

    test_start_count = 0;
    explicit_drivers[0] = test_connect_driver_handles[7];
    status = bs->ConnectController(test_secondary_controller,
                                   explicit_drivers, NULL, 0);
    if (status != EFI_NOT_FOUND || test_start_count != 1U ||
        test_start_order[0] != 7U ||
        bs->DisconnectController(test_secondary_controller,
                                 NULL, NULL) != EFI_SUCCESS ||
        bs->DisconnectController(test_secondary_controller,
                                 test_connect_driver_handles[0], NULL) !=
            EFI_SUCCESS ||
        bs->DisconnectController(test_secondary_controller,
                                 (EFI_HANDLE)(UINTN)1, NULL) !=
            EFI_INVALID_PARAMETER ||
        bs->DisconnectController(test_secondary_controller,
                                 platform_handle, NULL) !=
            EFI_INVALID_PARAMETER ||
        bs->DisconnectController(test_secondary_controller, NULL,
                                 (EFI_HANDLE)(UINTN)1) !=
            EFI_INVALID_PARAMETER) {
        goto out;
    }
    ok = 1;

out:
    if (platform_installed &&
        bs->UninstallProtocolInterface(platform_handle,
                                       platform_override_guid,
                                       &platform) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (bus_installed &&
        bs->UninstallProtocolInterface(test_primary_controller,
                                       bus_override_guid,
                                       &bus) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    for (i = 2U; i > 0; i--) {
        UINTN index = i - 1U;

        if (family_installed[index] &&
            bs->UninstallProtocolInterface(
                test_connect_driver_handles[2U + index],
                family_override_guid, &test_family_overrides[index]) !=
                EFI_SUCCESS) {
            cleanup_ok = 0;
        }
    }
    while (installed_drivers != 0) {
        installed_drivers--;
        if (bs->UninstallProtocolInterface(
                test_connect_driver_handles[installed_drivers],
                driver_binding_guid,
                &test_connect_bindings[installed_drivers]) != EFI_SUCCESS) {
            cleanup_ok = 0;
        }
    }
    if (secondary_installed &&
        bs->UninstallProtocolInterface(test_secondary_controller,
                                       connection_test_guid,
                                       &secondary_token) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (primary_installed &&
        bs->UninstallProtocolInterface(test_primary_controller,
                                       connection_test_guid,
                                       &primary_token) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    test_primary_controller = NULL;
    test_secondary_controller = NULL;
    return ok && cleanup_ok;
}

static TEST_LOAD_FILE_PROTOCOL test_load_file_protocols[2];
static UINTN test_load_file_calls[2];
static BOOLEAN test_load_file_policy;
static BOOLEAN test_load_file_policy_ok;
static BOOLEAN test_load_file2_not_found;

static EFI_STATUS test_load_file_callback(TEST_LOAD_FILE_PROTOCOL *This,
                                          VOID *FilePath,
                                          BOOLEAN BootPolicy,
                                          UINTN *BufferSize, VOID *Buffer)
{
    TEST_DEVICE_PATH_NODE *node = (TEST_DEVICE_PATH_NODE *)FilePath;
    UINTN index;
    UINTN i;

    if (This == &test_load_file_protocols[0]) {
        index = 0;
    } else if (This == &test_load_file_protocols[1]) {
        index = 1;
    } else {
        return EFI_INVALID_PARAMETER;
    }
    test_load_file_calls[index]++;
    if (BootPolicy != test_load_file_policy) {
        test_load_file_policy_ok = 0;
    }
    if (node == NULL || node->Type != 0x04U || node->SubType != 0x04U ||
        node->Length < sizeof(*node)) {
        return EFI_INVALID_PARAMETER;
    }
    if (index == 1U && test_load_file2_not_found) {
        return EFI_NOT_FOUND;
    }
    if (BufferSize == NULL) {
        return EFI_INVALID_PARAMETER;
    }
    if (Buffer == NULL || *BufferSize < 64U) {
        *BufferSize = 64U;
        return EFI_BUFFER_TOO_SMALL;
    }
    for (i = 0; i < 64U; i++) {
        ((UINT8 *)Buffer)[i] = 0;
    }
    *BufferSize = 64U;
    return EFI_SUCCESS;
}

static BOOLEAN test_image_services(EFI_HANDLE ImageHandle,
                                   EFI_SYSTEM_TABLE *SystemTable)
{
    struct {
        TEST_DEVICE_PATH_NODE Pci;
        UINT8 Function;
        UINT8 Device;
        TEST_DEVICE_PATH_NODE End;
    } __attribute__((packed, aligned(8))) provider_path = {
        { 0x01, 0x01, 6 }, 0, 31, { 0x7f, 0xff, 4 },
    };
    struct {
        TEST_DEVICE_PATH_NODE Pci;
        UINT8 Function;
        UINT8 Device;
        TEST_DEVICE_PATH_NODE File;
        CHAR16 Name[2];
        TEST_DEVICE_PATH_NODE End;
    } __attribute__((packed, aligned(8))) file_path = {
        { 0x01, 0x01, 6 }, 0, 31,
        { 0x04, 0x04, 8 }, { 'x', 0 }, { 0x7f, 0xff, 4 },
    };
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_HANDLE provider = NULL;
    EFI_HANDLE image = (EFI_HANDLE)(UINTN)1;
    UINT8 invalid_image[1] = { 0 };
    UINT8 text_image[128] __attribute__((aligned(8)));
    UINT8 truncated_file_header[68] __attribute__((aligned(8)));
    UINT8 truncated_optional_header[88] __attribute__((aligned(8)));
    BOOLEAN path_installed = 0;
    BOOLEAN load_file_installed = 0;
    BOOLEAN load_file2_installed = 0;
    BOOLEAN cleanup_ok = 1;
    BOOLEAN ok = 0;

    zero_bytes(truncated_file_header, sizeof(truncated_file_header));
    truncated_file_header[0] = 'M';
    truncated_file_header[1] = 'Z';
    truncated_file_header[60] = 64U;
    truncated_file_header[64] = 'P';
    truncated_file_header[65] = 'E';
    zero_bytes(truncated_optional_header, sizeof(truncated_optional_header));
    truncated_optional_header[0] = 'M';
    truncated_optional_header[1] = 'Z';
    truncated_optional_header[60] = 64U;
    truncated_optional_header[64] = 'P';
    truncated_optional_header[65] = 'E';
    truncated_optional_header[68] = 0x00U;
    truncated_optional_header[69] = 0x02U;
    truncated_optional_header[84] = 0xf0U;
    zero_bytes(text_image, sizeof(text_image));
    text_image[0] = '#';

    if (bs->LoadImage(0, NULL, NULL, invalid_image,
                      sizeof(invalid_image), &image) !=
            EFI_INVALID_PARAMETER || image != NULL ||
        bs->LoadImage(0, ImageHandle, NULL, NULL, 0, &image) !=
            EFI_NOT_FOUND || image != NULL ||
        bs->LoadImage(0, ImageHandle, NULL, invalid_image, 0, &image) !=
            EFI_INVALID_PARAMETER || image != NULL ||
        bs->LoadImage(0, ImageHandle, NULL, invalid_image,
                      sizeof(invalid_image), NULL) != EFI_INVALID_PARAMETER ||
        bs->LoadImage(0, ImageHandle, NULL, truncated_file_header,
                      sizeof(truncated_file_header), &image) !=
            EFI_LOAD_ERROR || image != NULL ||
        bs->LoadImage(0, ImageHandle, NULL, truncated_optional_header,
                      sizeof(truncated_optional_header), &image) !=
            EFI_LOAD_ERROR || image != NULL ||
        bs->LoadImage(0, ImageHandle, NULL, text_image, sizeof(text_image),
                      &image) != EFI_UNSUPPORTED || image != NULL) {
        return 0;
    }
    /* An image for IA-32. */
    truncated_optional_header[68] = 0x4cU;
    truncated_optional_header[69] = 0x01U;
    if (bs->LoadImage(0, ImageHandle, NULL, truncated_optional_header,
                      sizeof(truncated_optional_header), &image) !=
            EFI_UNSUPPORTED || image != NULL) {
        return 0;
    }

    test_load_file_protocols[0].LoadFile = test_load_file_callback;
    test_load_file_protocols[1].LoadFile = test_load_file_callback;
    if (bs->InstallProtocolInterface(&provider, device_path_guid,
                                     EFI_NATIVE_INTERFACE,
                                     &provider_path) != EFI_SUCCESS) {
        goto out;
    }
    path_installed = 1;
    if (bs->InstallProtocolInterface(&provider, load_file2_guid,
                                     EFI_NATIVE_INTERFACE,
                                     &test_load_file_protocols[1]) !=
            EFI_SUCCESS) {
        goto out;
    }
    load_file2_installed = 1;
    if (bs->InstallProtocolInterface(&provider, load_file_guid,
                                     EFI_NATIVE_INTERFACE,
                                     &test_load_file_protocols[0]) !=
            EFI_SUCCESS) {
        goto out;
    }
    load_file_installed = 1;

    zero_bytes(test_load_file_calls, sizeof(test_load_file_calls));
    test_load_file_policy = 0;
    test_load_file_policy_ok = 1;
    test_load_file2_not_found = 0;
    image = (EFI_HANDLE)(UINTN)1;
    if (bs->LoadImage(0, ImageHandle, &file_path, NULL, 0, &image) !=
            EFI_UNSUPPORTED || image != NULL ||
        test_load_file_calls[0] != 0 || test_load_file_calls[1] != 2U ||
        !test_load_file_policy_ok) {
        goto out;
    }

    zero_bytes(test_load_file_calls, sizeof(test_load_file_calls));
    test_load_file2_not_found = 1;
    image = (EFI_HANDLE)(UINTN)1;
    if (bs->LoadImage(0, ImageHandle, &file_path, NULL, 0, &image) !=
            EFI_UNSUPPORTED || image != NULL ||
        test_load_file_calls[0] != 2U || test_load_file_calls[1] != 1U ||
        !test_load_file_policy_ok) {
        goto out;
    }

    zero_bytes(test_load_file_calls, sizeof(test_load_file_calls));
    test_load_file_policy = 1;
    test_load_file_policy_ok = 1;
    test_load_file2_not_found = 0;
    image = (EFI_HANDLE)(UINTN)1;
    if (bs->LoadImage(1, ImageHandle, &file_path, NULL, 0, &image) !=
            EFI_UNSUPPORTED || image != NULL ||
        test_load_file_calls[0] != 2U || test_load_file_calls[1] != 0 ||
        !test_load_file_policy_ok) {
        goto out;
    }
    ok = 1;

out:
    if (load_file_installed &&
        bs->UninstallProtocolInterface(provider, load_file_guid,
                                       &test_load_file_protocols[0]) !=
            EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (load_file2_installed &&
        bs->UninstallProtocolInterface(provider, load_file2_guid,
                                       &test_load_file_protocols[1]) !=
            EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (path_installed &&
        bs->UninstallProtocolInterface(provider, device_path_guid,
                                       &provider_path) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    return ok && cleanup_ok;
}

#define START_IMAGE_CHILD_SIGNATURE 0x4941363453544152ULL

typedef struct {
    UINT64 Signature;
    EFI_HANDLE Controller;
    VOID *Interface;
    BOOLEAN UseExit;
} TEST_START_IMAGE_CHILD_OPTIONS;

static EFI_HANDLE test_start_image_controller;
static UINTN test_start_image_start_count;
static EFI_BOOT_SERVICES *test_start_image_bs;
static const char *test_start_image_fail_detail;

static EFI_STATUS test_start_image_supported(
    EFI_DRIVER_BINDING_PROTOCOL *This, EFI_HANDLE Controller,
    VOID *RemainingDevicePath)
{
    VOID *interface = NULL;

    (void)This;
    (void)RemainingDevicePath;
    if (Controller != test_start_image_controller) {
        return EFI_UNSUPPORTED;
    }
    return test_start_image_bs != NULL &&
           test_start_image_bs->HandleProtocol(
               Controller, start_image_change_guid, &interface) ==
               EFI_SUCCESS &&
           interface != NULL ? EFI_SUCCESS : EFI_UNSUPPORTED;
}

static EFI_STATUS test_start_image_start(EFI_DRIVER_BINDING_PROTOCOL *This,
                                         EFI_HANDLE Controller,
                                         VOID *RemainingDevicePath)
{
    (void)This;
    (void)RemainingDevicePath;
    if (Controller != test_start_image_controller) {
        return EFI_UNSUPPORTED;
    }
    test_start_image_start_count++;
    return EFI_SUCCESS;
}

static EFI_STATUS test_start_image_stop(EFI_DRIVER_BINDING_PROTOCOL *This,
                                        EFI_HANDLE Controller,
                                        UINTN NumberOfChildren,
                                        EFI_HANDLE *ChildHandleBuffer)
{
    (void)This;
    (void)Controller;
    (void)NumberOfChildren;
    (void)ChildHandleBuffer;
    return EFI_SUCCESS;
}

static BOOLEAN test_start_image_connect(EFI_HANDLE ImageHandle,
                                        EFI_SYSTEM_TABLE *SystemTable)
{
    struct {
        TEST_DEVICE_PATH_NODE File;
        CHAR16 Name[20];
        TEST_DEVICE_PATH_NODE End;
    } __attribute__((packed, aligned(8))) path = {
        { 0x04, 0x04, sizeof(TEST_DEVICE_PATH_NODE) + 20U * sizeof(CHAR16) },
        {
            '\\', 'E', 'F', 'I', '\\', 'B', 'O', 'O', 'T', '\\',
            'S', 'T', 'A', 'R', 'T', '.', 'E', 'F', 'I', 0,
        },
        { 0x7f, 0xff, sizeof(TEST_DEVICE_PATH_NODE) },
    };
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_DRIVER_BINDING_PROTOCOL binding;
    TEST_START_IMAGE_CHILD_OPTIONS options;
    EFI_HANDLE driver = NULL;
    EFI_HANDLE child = NULL;
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    UINTN base_interface = 1;
    UINTN change_interface = 2;
    BOOLEAN base_installed = 0;
    BOOLEAN binding_installed = 0;
    BOOLEAN change_installed = 0;
    BOOLEAN cleanup_ok = 1;
    BOOLEAN ok = 0;
    UINTN pass;
    EFI_STATUS status;

    test_start_image_controller = NULL;
    test_start_image_start_count = 0;
    test_start_image_bs = bs;
    test_start_image_fail_detail = "controller-install";
    if (bs->InstallProtocolInterface(&test_start_image_controller,
                                     start_image_base_guid,
                                     EFI_NATIVE_INTERFACE,
                                     &base_interface) != EFI_SUCCESS) {
        goto out;
    }
    base_installed = 1;
    zero_bytes(&binding, sizeof(binding));
    binding.Supported = test_start_image_supported;
    binding.Start = test_start_image_start;
    binding.Stop = test_start_image_stop;
    binding.Version = 1;
    binding.ImageHandle = ImageHandle;
    test_start_image_fail_detail = "binding-install";
    if (bs->InstallProtocolInterface(&driver, driver_binding_guid,
                                     EFI_NATIVE_INTERFACE,
                                     &binding) != EFI_SUCCESS) {
        goto out;
    }
    binding_installed = 1;
    binding.DriverBindingHandle = driver;

    options.Signature = START_IMAGE_CHILD_SIGNATURE;
    options.Controller = test_start_image_controller;
    options.Interface = &change_interface;
    for (pass = 0; pass < 2U; pass++) {
        VOID *installed_change = NULL;
        VOID *loaded_device_path = NULL;
        VOID *hii_package_list = NULL;
        UINTN exit_data_size = 0x55U;
        EFI_TPL tpl;

        options.UseExit = pass != 0;
        child = NULL;
        loaded = NULL;
        status = bs->LoadImage(0, ImageHandle, &path, NULL, 0, &child);
        if (status != EFI_SUCCESS || child == NULL) {
            switch (status) {
            case EFI_NOT_FOUND:
                test_start_image_fail_detail = "load-image-not-found";
                break;
            case EFI_INVALID_PARAMETER:
                test_start_image_fail_detail = "load-image-invalid-parameter";
                break;
            case EFI_UNSUPPORTED:
                test_start_image_fail_detail = "load-image-unsupported";
                break;
            case EFI_LOAD_ERROR:
                test_start_image_fail_detail = "load-image-load-error";
                break;
            case EFI_OUT_OF_RESOURCES:
                test_start_image_fail_detail = "load-image-out-of-resources";
                break;
            case EFI_DEVICE_ERROR:
                test_start_image_fail_detail = "load-image-device-error";
                break;
            default:
                test_start_image_fail_detail = "load-image";
                break;
            }
            goto out;
        }
        if (bs->HandleProtocol(child, loaded_image_guid,
                               (VOID **)&loaded) != EFI_SUCCESS ||
            loaded == NULL) {
            test_start_image_fail_detail = "loaded-image-protocol";
            goto out;
        }
        if (bs->HandleProtocol(child, loaded_image_device_path_guid,
                               &loaded_device_path) != EFI_SUCCESS ||
            loaded_device_path == NULL || loaded_device_path == &path ||
            !ia64_bytes_equal(loaded_device_path, &path, sizeof(path)) ||
            loaded->FilePath != loaded_device_path) {
            test_start_image_fail_detail = "device-path-duplicate";
            goto out;
        }
        if (bs->HandleProtocol(child, hii_package_list_guid,
                               &hii_package_list) != EFI_SUCCESS ||
            hii_package_list == NULL ||
            get_u32((UINT8 *)hii_package_list + 16U) != 24U ||
            get_u32((UINT8 *)hii_package_list + 20U) != 0xdf000004U) {
            test_start_image_fail_detail = "hii-package-list";
            goto out;
        }
        loaded->LoadOptions = &options;
        loaded->LoadOptionsSize = sizeof(options);
        status = bs->StartImage(child, &exit_data_size, NULL);
        if (status != EFI_SUCCESS) {
            test_start_image_fail_detail = "start-image-status";
            goto out;
        }
        if (exit_data_size != 0x55U) {
            test_start_image_fail_detail = "exit-data-size-without-data";
            goto out;
        }
        tpl = bs->RaiseTPL(TPL_NOTIFY);
        bs->RestoreTPL(tpl);
        if (tpl != TPL_APPLICATION) {
            bs->RestoreTPL(TPL_APPLICATION);
            test_start_image_fail_detail = "tpl-after-image";
            goto out;
        }
        if (test_start_image_start_count != pass + 1U) {
            test_start_image_fail_detail = pass == 0 ?
                "auto-connect-after-return" : "auto-connect-after-exit";
            goto out;
        }
        if (bs->HandleProtocol(test_start_image_controller,
                               start_image_change_guid,
                               &installed_change) != EFI_SUCCESS ||
            installed_change != &change_interface) {
            test_start_image_fail_detail = "change-protocol-content";
            goto out;
        }
        change_installed = 1;
        if (bs->UninstallProtocolInterface(test_start_image_controller,
                                           start_image_change_guid,
                                           &change_interface) != EFI_SUCCESS) {
            test_start_image_fail_detail = "change-protocol-uninstall";
            goto out;
        }
        change_installed = 0;
    }
    ok = 1;

out:
    if (change_installed &&
        bs->UninstallProtocolInterface(test_start_image_controller,
                                       start_image_change_guid,
                                       &change_interface) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (binding_installed &&
        bs->UninstallProtocolInterface(driver, driver_binding_guid,
                                       &binding) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (base_installed &&
        bs->UninstallProtocolInterface(test_start_image_controller,
                                       start_image_base_guid,
                                       &base_interface) != EFI_SUCCESS) {
        cleanup_ok = 0;
    }
    if (ok && !cleanup_ok) {
        test_start_image_fail_detail = "cleanup-uninstall";
    }
    test_start_image_controller = NULL;
    test_start_image_bs = NULL;
    return ok && cleanup_ok;
}

static BOOLEAN test_memory_primitives(EFI_SYSTEM_TABLE *SystemTable)
{
    static UINT8 input[] = "123456789";
    UINT8 source[32];
    UINT8 destination[32];
    UINT32 crc = 0;
    UINTN i;

    if (SystemTable->BootServices->CalculateCrc32(
            input, sizeof(input) - 1U, &crc) != EFI_SUCCESS ||
        crc != 0xcbf43926U) {
        return 0;
    }
    for (i = 0; i < sizeof(source); i++) {
        source[i] = (UINT8)(i * 7U + 3U);
        destination[i] = 0;
    }
    SystemTable->BootServices->CopyMem(destination, source, sizeof(source));
    if (!ia64_bytes_equal(destination, source, sizeof(source))) {
        return 0;
    }
    SystemTable->BootServices->SetMem(destination, sizeof(destination), 0xa5);
    for (i = 0; i < sizeof(destination); i++) {
        if (destination[i] != 0xa5U) {
            return 0;
        }
    }
    return 1;
}

static BOOLEAN test_time_services(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_RUNTIME_SERVICES *rs = SystemTable->RuntimeServices;
    EFI_TIME_CAPABILITIES capabilities;
    EFI_TIME now;
    EFI_TIME wake;
    EFI_TIME set_time;
    EFI_TIME out_of_range;
    EFI_TIME before_1998;
    EFI_TIME readback;
    UINT64 set_seconds;
    UINT64 got_seconds;
    BOOLEAN enabled = 0;
    BOOLEAN pending = 0;

    zero_bytes(&capabilities, sizeof(capabilities));
    if (rs->GetTime(&now, &capabilities) != EFI_SUCCESS ||
        now.Year < 1998U || now.Year > 9999U ||
        now.Month < 1U || now.Month > 12U ||
        now.Day < 1U || now.Day > 31U || now.Hour > 23U ||
        now.Minute > 59U || now.Second > 59U ||
        now.Nanosecond > 999999999U ||
        (now.TimeZone != 2047 &&
         (now.TimeZone < -1440 || now.TimeZone > 1440)) ||
        (now.Daylight & ~3U) != 0 || capabilities.Resolution == 0 ||
        capabilities.SetsToZero > 1U ||
        rs->GetTime(NULL, NULL) != EFI_INVALID_PARAMETER ||
        rs->GetWakeupTime(NULL, &pending, &wake) != EFI_INVALID_PARAMETER ||
        rs->GetWakeupTime(&enabled, NULL, &wake) != EFI_INVALID_PARAMETER ||
        rs->GetWakeupTime(&enabled, &pending, NULL) != EFI_INVALID_PARAMETER ||
        rs->GetWakeupTime(&enabled, &pending, &wake) != EFI_SUCCESS ||
        rs->SetWakeupTime(1, NULL) != EFI_INVALID_PARAMETER ||
        rs->SetWakeupTime(1, &now) != EFI_SUCCESS ||
        rs->GetWakeupTime(&enabled, &pending, &wake) != EFI_SUCCESS ||
        !enabled || !pending ||
        !ia64_bytes_equal(&wake, &now, sizeof(now)) ||
        rs->SetWakeupTime(0, NULL) != EFI_SUCCESS ||
        rs->GetWakeupTime(&enabled, &pending, &wake) != EFI_SUCCESS ||
        enabled || pending) {
        return 0;
    }

    /*
     * SetTime writes the clock: write back the time just read, with a new
     * TimeZone and Daylight, which GetTime then returns.  They stay in the
     * NVRAM for test_services.py to find.  The clock holds a two-digit year,
     * so a year it cannot hold is refused.
     */
    set_time = now;
    set_time.Nanosecond = 0;
    set_time.TimeZone = 60;
    set_time.Daylight = 1;
    out_of_range = set_time;
    out_of_range.Year = 2080;
    before_1998 = set_time;
    before_1998.Year = 1997;
    if (rs->SetTime(NULL) != EFI_INVALID_PARAMETER ||
        rs->SetTime(&before_1998) != EFI_INVALID_PARAMETER ||
        rs->SetTime(&out_of_range) != EFI_DEVICE_ERROR ||
        rs->SetTime(&set_time) != EFI_SUCCESS ||
        rs->GetTime(&readback, NULL) != EFI_SUCCESS ||
        readback.TimeZone != 60 || readback.Daylight != 1 ||
        readback.Year != set_time.Year || readback.Month != set_time.Month) {
        return 0;
    }
    set_seconds = ((set_time.Day * 24U + set_time.Hour) * 60U +
                   set_time.Minute) * 60U + set_time.Second;
    got_seconds = ((readback.Day * 24U + readback.Hour) * 60U +
                   readback.Minute) * 60U + readback.Second;
    return got_seconds >= set_seconds && got_seconds <= set_seconds + 2U;
}

static BOOLEAN variable_name_matches(const CHAR16 *Name, const CHAR16 *Want)
{
    UINTN index = 0;

    while (Name[index] != 0 && Want[index] != 0) {
        if (Name[index] != Want[index]) {
            return 0;
        }
        index++;
    }
    return Name[index] == Want[index];
}

/*
 * ConOutDev as on the rx2600: the console UART once per terminal type
 * (PC-ANSI, VT-100, VT-100+, VT-UTF8), then the display adapter.
 */
static BOOLEAN test_console_output_device_paths(EFI_RUNTIME_SERVICES *Rs)
{
    static const UINT8 terminals[4][16] = {
        { 0x53, 0x47, 0xc1, 0xe0, 0xbe, 0xf9, 0xd2, 0x11,
          0x9a, 0x0c, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d },
        { 0x65, 0x60, 0xa6, 0xdf, 0x19, 0xb4, 0xd3, 0x11,
          0x9a, 0x2d, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d },
        { 0x0b, 0xc7, 0xae, 0x7b, 0xe0, 0x57, 0x76, 0x4c,
          0x8e, 0x87, 0x2f, 0x9e, 0x28, 0x08, 0x83, 0x43 },
        { 0xd6, 0xa0, 0x15, 0xad, 0xec, 0x8b, 0xcf, 0x4a,
          0xa0, 0x73, 0xd0, 0x1d, 0xe7, 0x7e, 0x2d, 0x88 },
    };
    UINT8 path[TEST_CONOUT_DEV_SIZE];
    UINT32 attributes = 0;
    UINTN size = sizeof(path);
    const UINT8 *vga = path + 4U * 55U;
    UINTN i;

    if (Rs->GetVariable(conout_dev_name, efi_global_variable_guid,
                        &attributes, &size, path) != EFI_SUCCESS ||
        attributes != (EFI_VARIABLE_BOOTSERVICE_ACCESS |
                       EFI_VARIABLE_RUNTIME_ACCESS) ||
        size != sizeof(path)) {
        return 0;
    }
    for (i = 0; i < 4U; i++) {
        const UINT8 *uart = path + i * 55U;

        if (uart[0] != 0x02U || uart[1] != 0x01U ||
            get_u16(uart + 2U) != 12U ||
            get_u32(uart + 4U) != TEST_DEVICE_PATH_PNP0501 ||
            get_u32(uart + 8U) != 0 ||
            uart[12U] != 0x03U || uart[13U] != 0x0eU ||
            get_u16(uart + 14U) != 19U || get_u32(uart + 16U) != 0 ||
            get_u64(uart + 20U) != 115200U ||
            uart[28U] != 8U || uart[29U] != 1U || uart[30U] != 1U ||
            uart[31U] != 0x03U || uart[32U] != 0x0aU ||
            get_u16(uart + 33U) != 20U ||
            !ia64_bytes_equal(uart + 35U, terminals[i], 16) ||
            uart[51U] != 0x7fU || uart[52U] != 0x01U ||
            get_u16(uart + 53U) != 4U) {
            return 0;
        }
    }
    /*
     * The VGA console adapter is behind its slot's root on this (zx1)
     * machine: ACPI PNP0A03 with that root's _UID (PCI0 is _UID 0) and the
     * PCI device of the riser's display slot, not PCI0 device 5.
     */
    return vga[0] == 0x02U && vga[1] == 0x01U && get_u16(vga + 2U) == 12U &&
           get_u32(vga + 4U) == 0x0a0341d0U &&
           get_u32(vga + 8U) == test_zx1_vga_uid() &&
           vga[12U] == 0x01U && vga[13U] == 0x01U &&
           get_u16(vga + 14U) == 6U &&
           vga[16U] == 0 && vga[17U] == test_zx1_vga_device() &&
           vga[18U] == 0x7fU && vga[19U] == 0xffU &&
           get_u16(vga + 20U) == 4U;
}

/* EFI 1.10 6.1: the name list, the size limit, and Lang (3.2). */
static BOOLEAN test_variable_parameters(EFI_RUNTIME_SERVICES *Rs)
{
    static CHAR16 lang_name[] = { 'L', 'a', 'n', 'g', 0 };
    static UINT8 large[1025];
    CHAR16 name[8] = { 0 };
    UINT8 guid[16] = { 0 };
    UINT8 lang[8];
    UINT32 attributes = 0;
    UINTN size = 0;

    if (Rs->GetNextVariableName(&size, name, guid) != EFI_BUFFER_TOO_SMALL ||
        size < 2U * sizeof(CHAR16)) {
        return 0;
    }
    name[0] = 'x';
    size = sizeof(name);
    if (Rs->GetNextVariableName(&size, name, variable_guid) !=
        EFI_NOT_FOUND) {
        return 0;
    }
    size = sizeof(lang);
    return Rs->SetVariable(variable_name, variable_guid,
                           EFI_VARIABLE_BOOTSERVICE_ACCESS, sizeof(large),
                           large) == EFI_INVALID_PARAMETER &&
           Rs->GetVariable(lang_name, efi_global_variable_guid, &attributes,
                           &size, lang) == EFI_SUCCESS &&
           attributes == (EFI_VARIABLE_NON_VOLATILE |
                          EFI_VARIABLE_BOOTSERVICE_ACCESS |
                          EFI_VARIABLE_RUNTIME_ACCESS);
}

static BOOLEAN test_variable_services(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_RUNTIME_SERVICES *rs = SystemTable->RuntimeServices;
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    const UINT32 requested_attributes =
        EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS |
        EFI_VARIABLE_RUNTIME_ACCESS;
    static UINT8 value[] = { 0x49, 0x41, 0x36, 0x34, 0x10, 0x20 };
    UINT8 readback[sizeof(value)];
    CHAR16 next_name[80];
    UINT8 next_guid[16];
    UINT32 attributes = 0;
    UINT32 high_count = 0;
    UINT32 next_high_count = 0;
    UINT64 monotonic_count = 0;
    UINT64 next_monotonic_count = 0;
    UINT64 maximum = 0;
    UINT64 remaining = 0;
    UINT64 maximum_variable = 0;
    UINTN size = sizeof(readback);
    UINTN name_size;
    UINTN i;
    EFI_STATUS status;
    BOOLEAN found = 0;
    BOOLEAN deleted = 0;
    BOOLEAN ok = 0;

    if (!test_console_output_device_paths(rs) ||
        !test_variable_parameters(rs) ||
        rs->SetVariable(
            variable_name, variable_guid, requested_attributes,
            sizeof(value), value) != EFI_SUCCESS ||
        rs->GetVariable(variable_name, variable_guid, &attributes, &size,
                        readback) != EFI_SUCCESS ||
        size != sizeof(value) ||
        !ia64_bytes_equal(value, readback, sizeof(value)) ||
        attributes != requested_attributes ||
        rs->QueryVariableInfo(
            requested_attributes,
            &maximum, &remaining, &maximum_variable) != EFI_SUCCESS ||
        maximum == 0 || remaining > maximum || maximum_variable == 0 ||
        bs->GetNextMonotonicCount(&monotonic_count) != EFI_SUCCESS ||
        bs->GetNextMonotonicCount(&next_monotonic_count) != EFI_SUCCESS ||
        next_monotonic_count != monotonic_count + 1U ||
        rs->GetNextHighMonotonicCount(&high_count) != EFI_SUCCESS ||
        rs->GetNextHighMonotonicCount(&next_high_count) != EFI_SUCCESS ||
        next_high_count != high_count + 1U) {
        goto out;
    }

    for (i = 0; i < sizeof(next_name) / sizeof(next_name[0]); i++) {
        next_name[i] = 0;
    }
    for (i = 0; i < sizeof(next_guid); i++) {
        next_guid[i] = 0;
    }
    for (i = 0; i < 256U; i++) {
        name_size = sizeof(next_name);
        status = rs->GetNextVariableName(&name_size, next_name, next_guid);
        if (status != EFI_SUCCESS || next_name[0] == 0) {
            goto out;
        }
        if (ia64_bytes_equal(next_guid, variable_guid,
                             sizeof(variable_guid)) &&
            variable_name_matches(next_name, variable_name)) {
            found = 1;
            break;
        }
    }
    if (!found ||
        rs->SetVariable(variable_name, variable_guid, 0, 0, NULL) !=
            EFI_SUCCESS) {
        goto out;
    }
    deleted = 1;
    size = sizeof(readback);
    attributes = 0;
    if (rs->GetVariable(variable_name, variable_guid, &attributes, &size,
                        readback) != EFI_NOT_FOUND) {
        goto out;
    }
    ok = 1;
out:
    if (!deleted) {
        (void)rs->SetVariable(variable_name, variable_guid, 0, 0, NULL);
    }
    return ok;
}

static BOOLEAN test_block_disk_protocols(EFI_SYSTEM_TABLE *SystemTable,
                                         EFI_LOADED_IMAGE_PROTOCOL *Loaded)
{
    EFI_BLOCK_IO_PROTOCOL *block = NULL;
    EFI_DISK_IO_PROTOCOL *disk = NULL;
    UINT8 block_data[512];
    UINT8 disk_data[64];

    if (Loaded == NULL || Loaded->DeviceHandle == NULL ||
        SystemTable->BootServices->HandleProtocol(
            Loaded->DeviceHandle, block_io_guid,
            (VOID **)&block) != EFI_SUCCESS ||
        SystemTable->BootServices->HandleProtocol(
            Loaded->DeviceHandle, disk_io_guid,
            (VOID **)&disk) != EFI_SUCCESS ||
        block == NULL || block->Media == NULL || disk == NULL ||
        !block->Media->MediaPresent || block->Media->BlockSize != 512U ||
        block->ReadBlocks(block, block->Media->MediaId, 0,
                          sizeof(block_data), block_data) != EFI_SUCCESS ||
        disk->ReadDisk(disk, block->Media->MediaId, 3,
                       sizeof(disk_data), disk_data) != EFI_SUCCESS) {
        return 0;
    }
    return 1;
}

static BOOLEAN test_pci_root_io(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *root = NULL;
    UINT32 device_id = 0;

    /*
     * Read the always-present boot HBA on the core I/O seat, device 1 of
     * rope 1's bus: the 53C1030 (0x1000:0x0030) this board carries, the
     * 53C895A (0x1000:0x0012) or the QLogic ISP12160 (0x1077:0x1216) when
     * scsi= puts one of those there instead.  The AHCI controller is opt-in
     * (ahci=off by default), so it must not be assumed present here.
     */
    return SystemTable->BootServices->LocateProtocol(
               pci_root_guid, NULL, (VOID **)&root) == EFI_SUCCESS &&
           root != NULL && root->Pci.Read != NULL &&
           root->SegmentNumber == 0 &&
           root->Pci.Read(root, EfiPciWidthUint32,
                          ((UINT64)TEST_ZX1_SCSI_BUS << 24) |
                              ((UINT64)TEST_ZX1_SCSI_SLOT << 16), 1,
                          &device_id) == EFI_SUCCESS &&
           (device_id == 0x00301000U || device_id == 0x00121000U ||
            device_id == 0x12161077U);
}

/*
 * The first root, PCI0, reports its own buses from 0 and then its windows:
 * ports below 10000h and rope 0's memory window (as its _CRS), in the EFI
 * 1.10 sample's descriptor forms.
 */
static BOOLEAN test_pci_root_resources(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *root = NULL;
    VOID *resources = NULL;
    const TEST_QWORD_RESOURCE *desc;
    UINTN io = 0;
    UINTN window = 0;
    UINTN n;

    if (SystemTable->BootServices->LocateProtocol(
            pci_root_guid, NULL, (VOID **)&root) != EFI_SUCCESS ||
        root == NULL || root->Configuration == NULL ||
        root->Configuration(root, &resources) != EFI_SUCCESS ||
        resources == NULL) {
        return 0;
    }
    desc = (const TEST_QWORD_RESOURCE *)resources;
    for (n = 0; desc->Descriptor == 0x8aU; n++, desc++) {
        UINT64 min = get_u64(&desc->Minimum);
        UINT64 max = get_u64(&desc->Maximum);

        if (get_u16(&desc->Length) != 0x2bU || max < min ||
            get_u64(&desc->Translation) != 0 ||
            get_u64(&desc->AddressLength) != max - min + 1U ||
            (n == 0) != (desc->ResourceType == 2U)) {
            return 0;
        }
        if (desc->ResourceType == 2U &&
            (min != 0 || max > 0xffU || get_u64(&desc->Granularity) != 0)) {
            return 0;
        }
        if (desc->ResourceType == 1U) {
            if (max > 0xffffU || desc->TypeSpecificFlags != 1U ||
                get_u64(&desc->Granularity) != 0) {
                return 0;
            }
            io++;
        }
        if (desc->ResourceType == 0U) {
            if (get_u64(&desc->Granularity) != 32U || max > 0xffffffffULL) {
                return 0;
            }
            window += min == TEST_ZX1_ROPE0_MMIO_BASE &&
                      max == TEST_ZX1_ROPE0_MMIO_BASE +
                                 TEST_ZX1_ROPE0_MMIO_SIZE - 1U;
        }
    }
    return io != 0 && window == 1U && ((const UINT8 *)desc)[0] == 0x79U &&
           ((const UINT8 *)desc)[1] == 0;
}

static BOOLEAN test_pci_io_protocol(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_PCI_IO_PROTOCOL *pci = NULL;
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *root = NULL;
    UINTN segment = ~(UINTN)0;
    UINTN bus = ~(UINTN)0;
    UINTN device = ~(UINTN)0;
    UINTN function = ~(UINTN)0;
    UINT32 identifier = 0;
    UINT32 at_location = 0;

    /*
     * The first PCI I/O controller must report where it is: its own
     * configuration space and the root bridge's configuration space at the
     * GetLocation() address must name the same controller.  Which controller
     * comes first, and on which bus, depends on the board and the machine
     * options (zx1 carries the graphics behind rope 4's root, bus 0x80).
     */
    if (SystemTable->BootServices->LocateProtocol(
            pci_io_guid, NULL, (VOID **)&pci) != EFI_SUCCESS ||
        pci == NULL || pci->GetLocation == NULL || pci->Pci.Read == NULL ||
        pci->GetLocation(pci, &segment, &bus, &device, &function) !=
            EFI_SUCCESS || segment != 0 || bus > 0xffU || device > 0x1fU ||
        function > 7U ||
        SystemTable->BootServices->LocateProtocol(
            pci_root_guid, NULL, (VOID **)&root) != EFI_SUCCESS ||
        root == NULL || root->Pci.Read == NULL) {
        return 0;
    }
    return pci->Pci.Read(pci, EfiPciWidthUint32, 0, 1, &identifier) ==
               EFI_SUCCESS &&
           root->Pci.Read(root, EfiPciWidthUint32,
                          ((UINT64)bus << 24) | ((UINT64)device << 16) |
                          ((UINT64)function << 8), 1, &at_location) ==
               EFI_SUCCESS &&
           identifier == at_location &&
           identifier != 0 && identifier != 0xffffffffU;
}

/*
 * The SCSI adapter on zx1's SCSI seat, the 53C1030 by default or the 53C895A,
 * has a PCI I/O controller at that location, and the controller's device
 * path names the same PCI node.
 */
static BOOLEAN test_pci_io_scsi_seat(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_HANDLE *handles = NULL;
    UINTN count = 0;
    UINTN i;
    BOOLEAN found = 0;

    if (bs->LocateHandleBuffer(EFI_LOCATE_BY_PROTOCOL, pci_io_guid, NULL,
                               &count, &handles) != EFI_SUCCESS ||
        handles == NULL) {
        return 0;
    }
    for (i = 0; i < count && !found; i++) {
        EFI_PCI_IO_PROTOCOL *pci = NULL;
        TEST_DEVICE_PATH_NODE *node = NULL;
        UINTN segment, bus, device, function;
        UINT32 identifier = 0;
        UINTN depth;

        if (bs->HandleProtocol(handles[i], pci_io_guid,
                               (VOID **)&pci) != EFI_SUCCESS || pci == NULL ||
            pci->GetLocation(pci, &segment, &bus, &device, &function) !=
                EFI_SUCCESS ||
            segment != 0 || bus != TEST_ZX1_SCSI_BUS ||
            device != TEST_ZX1_SCSI_SLOT ||
            function != 0) {
            continue;
        }
        if (pci->Pci.Read(pci, EfiPciWidthUint32, 0, 1, &identifier) !=
                EFI_SUCCESS ||
            (identifier != 0x00301000U && identifier != 0x00121000U) ||
            bs->HandleProtocol(handles[i], device_path_guid,
                               (VOID **)&node) != EFI_SUCCESS || node == NULL) {
            break;
        }
        for (depth = 0; depth < 8U && node->Length >= sizeof(*node) &&
                        !(node->Type == 0x7fU && node->SubType == 0xffU);
             depth++) {
            if (node->Type == 0x01U && node->SubType == 0x01U &&
                node->Length == 6U) {
                const UINT8 *pci_node = (const UINT8 *)node;

                found = pci_node[4] == 0 && pci_node[5] == TEST_ZX1_SCSI_SLOT;
                break;
            }
            node = (TEST_DEVICE_PATH_NODE *)((UINT8 *)node + node->Length);
        }
        break;
    }
    (void)bs->FreePool(handles);
    return found;
}

static BOOLEAN test_gop_protocol(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info = NULL;
    UINTN info_size = 0;
    BOOLEAN ok;

    if (SystemTable->BootServices->LocateProtocol(
            gop_guid, NULL, (VOID **)&gop) != EFI_SUCCESS ||
        gop == NULL || gop->QueryMode == NULL ||
        gop->QueryMode(gop, 0, &info_size, &info) != EFI_SUCCESS) {
        return 0;
    }
    ok = info != NULL && info_size >= sizeof(*info) &&
         info->HorizontalResolution != 0 && info->VerticalResolution != 0;
    if (info != NULL) {
        (void)SystemTable->BootServices->FreePool(info);
    }
    return ok;
}

static BOOLEAN test_tcg_protocol(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_TCG_PROTOCOL *tcg = NULL;

    return SystemTable->BootServices->LocateProtocol(
               tcg_guid, NULL, (VOID **)&tcg) == EFI_NOT_FOUND &&
           tcg == NULL;
}

static const UINT8 *find_bytes(const UINT8 *Buffer, UINTN Length,
                               const UINT8 *Needle, UINTN NeedleLength,
                               UINTN Start)
{
    UINTN i;
    UINTN j;

    if (NeedleLength == 0 || NeedleLength > Length || Start > Length) {
        return NULL;
    }
    for (i = Start; i + NeedleLength <= Length; i++) {
        for (j = 0; j < NeedleLength; j++) {
            if (Buffer[i + j] != Needle[j]) {
                break;
            }
        }
        if (j == NeedleLength) {
            return Buffer + i;
        }
    }
    return NULL;
}

static BOOLEAN aml_package(const UINT8 *LengthField, const UINT8 *Limit,
                           const UINT8 **Content, const UINT8 **End)
{
    UINT8 lead;
    UINTN follow;
    UINTN encoded;
    UINTN length;
    UINTN i;

    if (LengthField >= Limit) {
        return 0;
    }
    lead = LengthField[0];
    follow = lead >> 6;
    encoded = 1U + follow;
    if ((UINTN)(Limit - LengthField) < encoded) {
        return 0;
    }
    if (follow == 0) {
        length = lead & 0x3fU;
    } else {
        length = lead & 0x0fU;
        for (i = 0; i < follow; i++) {
            length |= (UINTN)LengthField[1U + i] << (4U + 8U * i);
        }
    }
    if (length < encoded || (UINTN)(Limit - LengthField) < length) {
        return 0;
    }
    *Content = LengthField + encoded;
    *End = LengthField + length;
    return 1;
}

static BOOLEAN aml_integer(const UINT8 **Position, const UINT8 *Limit,
                           UINT64 *Value)
{
    const UINT8 *p = *Position;

    if (p >= Limit) {
        return 0;
    }
    switch (*p++) {
    case 0x00:
        *Value = 0;
        break;
    case 0x01:
        *Value = 1;
        break;
    case 0x0a:
        if (p + 1U > Limit) {
            return 0;
        }
        *Value = *p++;
        break;
    case 0x0b:
        if (p + 2U > Limit) {
            return 0;
        }
        *Value = get_u16(p);
        p += 2;
        break;
    case 0x0c:
        if (p + 4U > Limit) {
            return 0;
        }
        *Value = get_u32(p);
        p += 4;
        break;
    case 0x0e:
        if (p + 8U > Limit) {
            return 0;
        }
        *Value = get_u64(p);
        p += 8;
        break;
    case 0xff:
        *Value = ~(UINT64)0;
        break;
    default:
        return 0;
    }
    *Position = p;
    return 1;
}

static BOOLEAN aml_named_buffer(const UINT8 *Aml, UINTN AmlLength,
                                const UINT8 Name[4], UINTN Start,
                                const UINT8 **Buffer, UINTN *BufferLength)
{
    UINTN i;

    for (i = Start; i + 7U <= AmlLength; i++) {
        const UINT8 *content;
        const UINT8 *end;
        const UINT8 *position;
        UINT64 declared_length;

        if (Aml[i] != 0x08U || Aml[i + 5U] != 0x11U ||
            !ia64_bytes_equal(Aml + i + 1U, Name, 4)) {
            continue;
        }
        if (!aml_package(Aml + i + 6U, Aml + AmlLength,
                         &content, &end)) {
            return 0;
        }
        position = content;
        if (!aml_integer(&position, end, &declared_length) ||
            declared_length > (UINT64)(end - position)) {
            return 0;
        }
        *Buffer = position;
        *BufferLength = (UINTN)declared_length;
        return 1;
    }
    return 0;
}

static BOOLEAN aml_named_byte(const UINT8 *Aml, UINTN AmlLength,
                              const UINT8 Name[4], UINT8 Value)
{
    UINTN i;

    for (i = 0; i + 7U <= AmlLength; i++) {
        if (Aml[i] == 0x08U &&
            ia64_bytes_equal(Aml + i + 1U, Name, 4) &&
            Aml[i + 5U] == 0x0aU && Aml[i + 6U] == Value) {
            return 1;
        }
    }
    return 0;
}

/*
 * The zx1 roots give their windows in the forms of the rx2600 firmware's
 * \LBA.CRS: ports as a WordIO producer, static and untranslated (type flags
 * 0x03, _TRA 0, \LBA.IOSP), LMMIO as a DWordMemory producer (\LBA.LMSP).
 * HP-UX 11i v1.6 skips a QWordIO window and takes a QWordMemory one as GMMIO.
 */
static BOOLEAN test_word_io(const UINT8 *Descriptor, UINTN Length,
                            UINT16 Minimum, UINT16 Maximum, UINT16 Size)
{
    return Descriptor[0] == 0x88U && Length == 13U && Descriptor[3] == 1U &&
           Descriptor[5] == 0x03U && get_u16(Descriptor + 6U) == 0 &&
           get_u16(Descriptor + 8U) == Minimum &&
           get_u16(Descriptor + 10U) == Maximum &&
           get_u16(Descriptor + 12U) == 0 &&
           get_u16(Descriptor + 14U) == Size;
}

static BOOLEAN test_dword_memory(const UINT8 *Descriptor, UINTN Length,
                                 UINT32 Minimum, UINT32 Maximum, UINT32 Size)
{
    return Descriptor[0] == 0x87U && Length == 23U && Descriptor[3] == 0U &&
           (Descriptor[4] & 0x01U) == 0 && get_u32(Descriptor + 6U) == 0 &&
           get_u32(Descriptor + 10U) == Minimum &&
           get_u32(Descriptor + 14U) == Maximum &&
           get_u32(Descriptor + 18U) == 0 &&
           get_u32(Descriptor + 22U) == Size;
}

/*
 * Rope 1's root PCI1 produces buses 0x20..0x3F, as on the rx2600, and the
 * I/O and memory windows its SCSI seat takes, IA64_ZX1_ROPE1_* in
 * ia64_vpc_abi.h.
 */
static BOOLEAN test_dsdt_pci1_crs(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 crs_name[4] = { '_', 'C', 'R', 'S' };
    static const UINT8 pci1_name[4] = { 'P', 'C', 'I', '1' };
    const UINT8 *aml = (const UINT8 *)Context->Dsdt + sizeof(TEST_SDT_HEADER);
    UINTN aml_length = get_u32((const UINT8 *)Context->Dsdt + 4) -
                       sizeof(TEST_SDT_HEADER);
    const UINT8 *pci1;
    const UINT8 *resources;
    UINTN resource_length;
    UINTN offset = 0;
    BOOLEAN bus = 0, io = 0, memory = 0;
    UINT32 uart_windows = 0;

    pci1 = find_bytes(aml, aml_length, pci1_name, sizeof(pci1_name), 0);
    if (pci1 == NULL ||
        !aml_named_buffer(aml, aml_length, crs_name, (UINTN)(pci1 - aml),
                          &resources, &resource_length)) {
        return 0;
    }
    while (offset + 3U <= resource_length && (resources[offset] & 0x80U)) {
        const UINT8 *descriptor = resources + offset;
        UINTN length = get_u16(descriptor + 1U);

        if (length > resource_length - offset - 3U) {
            return 0;
        }
        if (descriptor[0] == 0x88U && length == 13U && descriptor[3] == 2U &&
            get_u16(descriptor + 8U) == 0x0020U &&
            get_u16(descriptor + 10U) == 0x003fU &&
            get_u16(descriptor + 14U) == 0x0020U) {
            bus = 1;
        } else if (test_word_io(descriptor, length, 0x2000U, 0x2fffU,
                                0x1000U)) {
            io = 1;
        } else if (test_dword_memory(descriptor, length, 0x90000000U,
                                     0x97ffffffU, 0x08000000U)) {
            memory = 1;
        } else if (descriptor[0] == 0x87U && length == 23U &&
                   descriptor[3] == 0U && descriptor[4] == 0x0cU &&
                   get_u32(descriptor + 18U) == 0 &&
                   get_u32(descriptor + 22U) == 8U) {
            UINT64 base = get_u32(descriptor + 10U);

            /*
             * SER0 and SER1 are children of PCI1, so PCI1 produces the
             * window for their 8 bytes, as HP's zx1 DSDT does for its serial
             * ports (\CLIB.LGMR); without it Server 2003 leaves the ports at
             * code 12.
             */
            if ((base == TEST_UART_BASE ||
                 base == TEST_UART_BASE + TEST_UART_STRIDE) &&
                get_u32(descriptor + 14U) == base + 7U) {
                uart_windows |= base == TEST_UART_BASE ? 1U : 2U;
            }
        }
        offset += 3U + length;
    }
    return bus && io && memory && uart_windows == 3U;
}

/*
 * The AGP root LBA0 produces the legacy VGA ports and ropes 4 and 5's ports,
 * where the machine puts the graphics I/O BAR (IA64_ZX1_AGP_IO_* in
 * ia64_vpc_abi.h).
 */
static BOOLEAN test_dsdt_lba0_crs(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 crs_name[4] = { '_', 'C', 'R', 'S' };
    static const UINT8 lba0_name[4] = { 'L', 'B', 'A', '0' };
    const UINT8 *aml = (const UINT8 *)Context->Dsdt + sizeof(TEST_SDT_HEADER);
    UINTN aml_length = get_u32((const UINT8 *)Context->Dsdt + 4) -
                       sizeof(TEST_SDT_HEADER);
    const UINT8 *lba0;
    const UINT8 *resources;
    UINTN resource_length;
    UINTN offset = 0;
    BOOLEAN vga = 0, ports = 0, window = 0;

    lba0 = find_bytes(aml, aml_length, lba0_name, sizeof(lba0_name), 0);
    if (lba0 == NULL ||
        !aml_named_buffer(aml, aml_length, crs_name, (UINTN)(lba0 - aml),
                          &resources, &resource_length)) {
        return 0;
    }
    while (offset + 3U <= resource_length && (resources[offset] & 0x80U)) {
        const UINT8 *descriptor = resources + offset;
        UINTN length = get_u16(descriptor + 1U);

        if (length > resource_length - offset - 3U) {
            return 0;
        }
        /*
         * The Mercury root's ports are untranslated, as the rx2600 firmware's
         * \LBA.IOSP: a translation made Windows put a translator on the root,
         * which failed hpagp's AGP aperture.
         */
        if (descriptor[3] == 1U) {
            if (test_word_io(descriptor, length, 0x03b0U, 0x03dfU, 0x0030U)) {
                vga = 1;
            } else if (test_word_io(descriptor, length, 0x8000U, 0xbfffU,
                                    0x4000U)) {
                ports = 1;
            } else {
                return 0;
            }
        }
        /* Rope 4's LMMIO and ELMMIO as one window, as on the rx2600. */
        window += test_dword_memory(descriptor, length, 0xc8000000U,
                                    0xdfffffffU, 0x18000000U);
        offset += 3U + length;
    }
    return vga && ports && window == 1U;
}

#define TEST_ZX1_ROPE0_CSR           0x00000000fed20000ULL
#define TEST_ZX1_ROPE1_CSR           0x00000000fed22000ULL
#define TEST_ZX1_ROPE3_CSR           0x00000000fed26000ULL

/*
 * A HWP0002 root carries the HP CCSR vendor descriptor (guid_id 2, GUID
 * 69e9adf9-924f-ab5f-f64a-24d201370ead) with its ioa's CSR, as every root of
 * the vendor firmware: Linux 2.4.17's hpzx1 probe never returns from a
 * HWP0002 _CRS without it.
 */
static BOOLEAN test_dsdt_root_csr(const TEST_TABLE_CONTEXT *Context,
                                  const UINT8 Name[4], const UINT8 Crs[4],
                                  UINT64 Base, UINT64 Length)
{
    static const UINT8 ccsr[17] = {
        0x02, 0xf9, 0xad, 0xe9, 0x69, 0x4f, 0x92, 0x5f, 0xab,
        0xf6, 0x4a, 0x24, 0xd2, 0x01, 0x37, 0x0e, 0xad,
    };
    const UINT8 *aml = (const UINT8 *)Context->Dsdt + sizeof(TEST_SDT_HEADER);
    UINTN aml_length = get_u32((const UINT8 *)Context->Dsdt + 4) -
                       sizeof(TEST_SDT_HEADER);
    const UINT8 *root;
    const UINT8 *resources;
    UINTN resource_length;
    UINTN offset = 0;

    root = find_bytes(aml, aml_length, Name, 4, 0);
    if (root == NULL ||
        !aml_named_buffer(aml, aml_length, Crs, (UINTN)(root - aml),
                          &resources, &resource_length)) {
        return 0;
    }
    while (offset + 3U <= resource_length && (resources[offset] & 0x80U)) {
        const UINT8 *descriptor = resources + offset;
        UINTN length = get_u16(descriptor + 1U);

        if (length > resource_length - offset - 3U) {
            return 0;
        }
        if (descriptor[0] == 0x84U && length == 33U &&
            ia64_bytes_equal(descriptor + 3U, ccsr, sizeof(ccsr))) {
            return get_u64(descriptor + 20U) == Base &&
                   get_u64(descriptor + 28U) == Length;
        }
        offset += 3U + length;
    }
    return 0;
}

/*
 * The first _PRT after a root's name: its slot, device 1, with INTA-INTD on
 * Gsi to Gsi + 3, as the HP firmware's SCRAM records give the backplane
 * ropes.  Without a _PRT of its own the match is the next root's, which
 * names other inputs.
 */
static BOOLEAN test_dsdt_root_slot_prt(const TEST_TABLE_CONTEXT *Context,
                                       const UINT8 Name[4], UINT64 Gsi)
{
    static const UINT8 prt_name[4] = { '_', 'P', 'R', 'T' };
    const UINT8 *aml = (const UINT8 *)Context->Dsdt + sizeof(TEST_SDT_HEADER);
    UINTN aml_length = get_u32((const UINT8 *)Context->Dsdt + 4) -
                       sizeof(TEST_SDT_HEADER);
    const UINT8 *root = find_bytes(aml, aml_length, Name, 4, 0);
    const UINT8 *content = NULL;
    const UINT8 *end = NULL;
    const UINT8 *position;
    UINTN i;
    UINT64 pin;

    if (root == NULL) {
        return 0;
    }
    for (i = (UINTN)(root - aml); i + 7U <= aml_length; i++) {
        if (aml[i] == 0x08U && aml[i + 5U] == 0x12U &&
            ia64_bytes_equal(aml + i + 1U, prt_name, 4)) {
            if (!aml_package(aml + i + 6U, aml + aml_length, &content,
                             &end)) {
                return 0;
            }
            break;
        }
    }
    if (content == NULL || content >= end || *content != 4U) {
        return 0;
    }
    position = content + 1U;
    for (pin = 0; pin < 4U; pin++) {
        const UINT8 *inner;
        const UINT8 *inner_end;
        const UINT8 *field;
        UINT64 address, entry_pin, source, gsi;

        if (position >= end || *position++ != 0x12U ||
            !aml_package(position, end, &inner, &inner_end) ||
            inner >= inner_end || *inner++ != 4U) {
            return 0;
        }
        field = inner;
        if (!aml_integer(&field, inner_end, &address) ||
            !aml_integer(&field, inner_end, &entry_pin) ||
            !aml_integer(&field, inner_end, &source) ||
            !aml_integer(&field, inner_end, &gsi) || field != inner_end ||
            address != 0x0001ffffU || entry_pin != pin || source != 0 ||
            gsi != Gsi + pin) {
            return 0;
        }
        position = inner_end;
    }
    return position == end;
}

/* Each rope's buses in its ioa's BUS_NUMBER, as the HP POST numbers them. */
static BOOLEAN test_zx1_bus_numbers(void)
{
    static const UINT16 expected[8] = {
        0x1f00U, 0x3f20U, 0x5f40U, 0x7f60U, 0xbf80U, 0, 0xdfc0U, 0
    };
    UINTN rope;

    for (rope = 0; rope < 8; rope++) {
        volatile UINT64 *ioa =
            (volatile UINT64 *)(UINTN)(TEST_ZX1_ROPE0_CSR + rope * 0x2000U);

        if (expected[rope] != 0 && ioa[0x58 / 8] != expected[rope]) {
            return 0;
        }
    }
    return 1;
}

/* A display rope's LMMIO and ELMMIO decoders (ioa ERS 9.1). */
static BOOLEAN test_zx1_display_decoders(UINT64 Csr, UINT64 Lmmio,
                                         UINT64 LmmioMask, UINT64 Elmmio,
                                         UINT64 ElmmioMask)
{
    volatile UINT64 *ioa = (volatile UINT64 *)(UINTN)Csr;

    return ioa[0x200 / 8] == Lmmio && ioa[0x208 / 8] == LmmioMask &&
           ioa[0x250 / 8] == Elmmio && ioa[0x258 / 8] == ElmmioMask;
}

/*
 * The mio's ranges and the ioas' system-wide decoders as the HP firmware's
 * POST sets them (fw_platform_init_zx1_ranges): LMMIO distributed from
 * 2 GiB with directed ranges for ropes 2 and 3, GMMIO from 8 TiB, the ports
 * distributed with 3000h-3FFFh directed to rope 2, VGA to the display's
 * rope; ropes 0's and 1's own LMMIO, the windows of PCI0 and PCI1, the
 * second with the 53C1030's ROM BARs, and the display ropes' LMMIO and
 * ELMMIO; and in each root's ioa its buses (BUS_NUMBER: secondary in bits
 * 7:0, subordinate in 15:8).
 */
static BOOLEAN test_zx1_mio_ranges(void)
{
    volatile UINT64 *mio = (volatile UINT64 *)(UINTN)0xfed00000U;
    UINT64 vga = (3ULL << 62) |
                 (test_zx1_vga_bus() == TEST_ZX1_ROPE3_BUS ? 3U : 4U);
    UINTN rope;

    if (mio[0x300 / 8] != 0x98000001U || mio[0x310 / 8] != 2U ||
        mio[0x318 / 8] != 0xc0000001U || mio[0x328 / 8] != 3U ||
        mio[0x360 / 8] != 0x80000001U || mio[0x368 / 8] != 0x80000000U ||
        mio[0x370 / 8] != 0x7000000000000000ULL ||
        mio[0x378 / 8] != 0x0000080000000001ULL ||
        mio[0x390 / 8] != 1U || mio[0x3b0 / 8] != vga ||
        mio[0x3c0 / 8] != 0x3001U || mio[0x3c8 / 8] != 0xfffff000U ||
        mio[0x3d0 / 8] != 2U) {
        return 0;
    }
    for (rope = 0; rope < 8; rope++) {
        volatile UINT64 *ioa =
            (volatile UINT64 *)(UINTN)(TEST_ZX1_ROPE0_CSR + rope * 0x2000U);

        if ((UINT32)ioa[0] == 0x122e103cU &&
            (ioa[0x220 / 8] != 0x80000001U ||
             ioa[0x230 / 8] != 0x0000080000000001ULL)) {
            return 0;
        }
    }
    return *(volatile UINT64 *)(UINTN)(TEST_ZX1_ROPE0_CSR + 0x200U) ==
               0x80000001U &&
           *(volatile UINT64 *)(UINTN)(TEST_ZX1_ROPE0_CSR + 0x208U) ==
               0xf0000000U &&
           *(volatile UINT64 *)(UINTN)(TEST_ZX1_ROPE1_CSR + 0x200U) ==
               0x90000001U &&
           *(volatile UINT64 *)(UINTN)(TEST_ZX1_ROPE1_CSR + 0x208U) ==
               0xf8000000U &&
           test_zx1_bus_numbers() &&
           test_zx1_display_decoders(TEST_ZX1_ROPE3_CSR, 0xb0000001U,
                                     0xf0000000U, 0xc0000001U,
                                     0xf8000000U) &&
           test_zx1_display_decoders(TEST_ZX1_ROPE0_CSR + 4U * 0x2000U,
                                     0xc8000001U, 0xf8000000U,
                                     0xd0000001U, 0xf0000000U) &&
           test_zx1_root_cfg(1U, 1U, 0x30U) == 0x90400000U;
}

/*
 * Every ioa answers only in the rope window, which our firmware opens at
 * FED2_0000 as the HP POST does, and each root names the 8 KiB of its SCRAM
 * LBA record.
 */
static BOOLEAN test_dsdt_pcix_csrs(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 pci0_name[4] = { 'P', 'C', 'I', '0' };
    static const UINT8 pci1_name[4] = { 'P', 'C', 'I', '1' };
    static const UINT8 pci2_name[4] = { 'P', 'C', 'I', '2' };
    static const UINT8 pcx3_name[4] = { 'P', 'C', 'X', '3' };
    static const UINT8 pcx4_name[4] = { 'P', 'C', 'X', '4' };
    static const UINT8 pci6_name[4] = { 'P', 'C', 'I', '6' };
    static const UINT8 crs_name[4] = { '_', 'C', 'R', 'S' };
    /* PCX3's _CRS method returns CRSV or CRSN; both name the CSR. */
    static const UINT8 crsn_name[4] = { 'C', 'R', 'S', 'N' };

    return test_dsdt_root_csr(Context, pci0_name, crs_name,
                              TEST_ZX1_ROPE0_CSR, 0x2000U) &&
           test_dsdt_root_csr(Context, pci1_name, crs_name,
                              TEST_ZX1_ROPE1_CSR, 0x2000U) &&
           test_dsdt_root_csr(Context, pci2_name, crs_name,
                              TEST_ZX1_ROPE0_CSR + 2U * 0x2000U, 0x2000U) &&
           test_dsdt_root_csr(Context, pcx3_name, crsn_name,
                              TEST_ZX1_ROPE3_CSR, 0x2000U) &&
           test_dsdt_root_csr(Context, pcx4_name, crs_name,
                              TEST_ZX1_ROPE0_CSR + 4U * 0x2000U, 0x2000U) &&
           test_dsdt_root_csr(Context, pci6_name, crs_name,
                              TEST_ZX1_ROPE0_CSR + 6U * 0x2000U, 0x2000U) &&
           test_dsdt_root_slot_prt(Context, pci2_name, 38U) &&
           test_dsdt_root_slot_prt(Context, pcx3_name, 49U) &&
           test_dsdt_root_slot_prt(Context, pci6_name, 71U) &&
           (UINT32)*(volatile UINT64 *)(UINTN)TEST_ZX1_ROPE0_CSR ==
               0x122e103cU &&
           (UINT32)*(volatile UINT64 *)(UINTN)TEST_ZX1_ROPE1_CSR ==
               0x122e103cU &&
           (UINT32)*(volatile UINT64 *)(UINTN)TEST_ZX1_ROPE3_CSR ==
               0x122e103cU &&
           test_zx1_mio_ranges();
}

static BOOLEAN test_dsdt_crs(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 crs_name[4] = { '_', 'C', 'R', 'S' };
    static const UINT8 pci0_name[4] = { 'P', 'C', 'I', '0' };
    const UINT8 *aml;
    UINTN aml_length;
    const UINT8 *pci0;
    const UINT8 *resources;
    UINTN resource_length;
    UINTN offset = 0;
    BOOLEAN bus = 0;
    BOOLEAN io_a = 0;   /* 0x0000..0x03AF (below the VGA legacy hole)        */
    BOOLEAN io_b = 0;   /* 0x03E0..0x1FFF (the rest of rope 0's ports)       */
    BOOLEAN io_c = 0;   /* 0xC000..0xFFFF: ropes 6 and 7's, which no root has */
    BOOLEAN memory = 0;
    BOOLEAN end_tag = 0;

    if (!Context->Valid) {
        return 0;
    }
    aml = (const UINT8 *)Context->Dsdt + sizeof(TEST_SDT_HEADER);
    aml_length = get_u32((const UINT8 *)Context->Dsdt + 4) -
                 sizeof(TEST_SDT_HEADER);
    /*
     * Anchor on the PCI0 root's _CRS.  In the zx1 profile PCI0 is nested inside
     * the SBA0 (HWP0001) IOC device, whose own _CRS (the CSR block) precedes it,
     * so the first _CRS in the table is no longer PCI0's.  Finding PCI0 first
     * then its _CRS works for both the flat and nested layouts.
     */
    pci0 = find_bytes(aml, aml_length, pci0_name, sizeof(pci0_name), 0);
    if (pci0 == NULL ||
        !aml_named_buffer(aml, aml_length, crs_name, (UINTN)(pci0 - aml),
                          &resources, &resource_length)) {
        return 0;
    }
    while (offset < resource_length) {
        const UINT8 *descriptor = resources + offset;
        UINTN length;

        if ((descriptor[0] & 0x80U) != 0) {
            if (offset + 3U > resource_length) {
                return 0;
            }
            length = get_u16(descriptor + 1U);
            if (length > resource_length - offset - 3U) {
                return 0;
            }
            if (descriptor[0] == 0x88U && length == 13U &&
                descriptor[3] == 2U && get_u16(descriptor + 6U) == 0 &&
                get_u16(descriptor + 8U) == 0 &&
                get_u16(descriptor + 10U) == 0x001fU &&
                get_u16(descriptor + 12U) == 0 &&
                get_u16(descriptor + 14U) == 0x0020U) {
                /*
                 * PCI0 owns rope 0's buses 0x00..0x1F; every other rope's
                 * root has its own 32 (rope 4 64), as on the rx2600.
                 */
                bus = 1;
            } else if (test_word_io(descriptor, length, 0, 0x03afU,
                                    0x03b0U)) {
                /*
                 * Rope 0's 8 KB less the legacy VGA ports 0x3B0..0x3DF, which
                 * belong to the display's root.  The 64 KB cap of 48321d4,
                 * which keeps Windows' PnP I/O arbiter from moving a BAR past
                 * the decodable range, stays.
                 */
                io_a = 1;
            } else if (test_word_io(descriptor, length, 0x03e0U, 0x1fffU,
                                    0x1c20U)) {
                io_b = 1;
            } else if (test_word_io(descriptor, length, 0xc000U, 0xffffU,
                                    0x4000U)) {
                io_c = 1;   /* the directed range is rope 2's (IOS_DIR) */
            } else if (test_dword_memory(
                           descriptor, length,
                           (UINT32)TEST_ZX1_ROPE0_MMIO_BASE,
                           (UINT32)(TEST_ZX1_ROPE0_MMIO_BASE +
                                    TEST_ZX1_ROPE0_MMIO_SIZE - 1U),
                           (UINT32)TEST_ZX1_ROPE0_MMIO_SIZE)) {
                /* Rope 0's LMMIO share, where PCI0's BARs live. */
                memory = 1;
            }
            offset += 3U + length;
        } else {
            length = descriptor[0] & 7U;
            if (length > resource_length - offset - 1U) {
                return 0;
            }
            if ((descriptor[0] >> 3) == 0x0fU && length == 1U) {
                end_tag = descriptor[1] == 0;
            }
            offset += 1U + length;
        }
    }
    return bus && io_a && io_b && !io_c && memory &&
           end_tag && test_dsdt_pci1_crs(Context) &&
           test_dsdt_lba0_crs(Context) && test_dsdt_pcix_csrs(Context);
}

/*
 * One PDH UART in the SSDT: its EISA ID _HID, its 8 bytes and its
 * edge-triggered, active-high, shared GSI, in the descriptor forms of the
 * rx2600 firmware's \LBA.SCRS.
 */
static BOOLEAN test_ssdt_uart(const UINT8 *Aml, UINTN AmlLength,
                              const UINT8 *Device, UINT64 Base, UINT32 Gsi)
{
    static const UINT8 crs_name[4] = { '_', 'C', 'R', 'S' };
    /* Name (_HID, EisaId ("PNP0501")) */
    static const UINT8 hid_eisa[] = {
        0x08, '_', 'H', 'I', 'D', 0x0c, 0x41, 0xd0, 0x05, 0x01,
    };
    const UINT8 *resources;
    UINTN resource_length;
    UINTN offset = 0;
    BOOLEAN address = 0;
    BOOLEAN irq = 0;

    if (find_bytes(Device, (UINTN)(Aml + AmlLength - Device), hid_eisa,
                   sizeof(hid_eisa), 0) == NULL ||
        !aml_named_buffer(Aml, AmlLength, crs_name, (UINTN)(Device - Aml),
                          &resources, &resource_length)) {
        return 0;
    }
    while (offset < resource_length) {
        const UINT8 *descriptor = resources + offset;
        UINTN length;

        if ((descriptor[0] & 0x80U) != 0) {
            if (offset + 3U > resource_length) {
                return 0;
            }
            length = get_u16(descriptor + 1U);
            if (length > resource_length - offset - 3U) {
                return 0;
            }
            /* A DWordMemory consumer: OpenVMS V8.1 skips a QWordMemory. */
            if (descriptor[0] == 0x87U && length == 23U &&
                descriptor[3] == 0U && (descriptor[4] & 0x01U) != 0 &&
                get_u32(descriptor + 6U) == 0 &&
                get_u32(descriptor + 10U) == Base &&
                get_u32(descriptor + 14U) == Base + 7U &&
                get_u32(descriptor + 18U) == 0 &&
                get_u32(descriptor + 22U) == 8U) {
                address = 1;
            }
            /* Consumer, edge, active high, shared. */
            if (descriptor[0] == 0x89U && length == 6U &&
                descriptor[3] == 0x0bU && descriptor[4] == 1U &&
                get_u32(descriptor + 5U) == Gsi) {
                irq = 1;
            }
            offset += 3U + length;
        } else {
            length = descriptor[0] & 7U;
            if (length > resource_length - offset - 1U) {
                return 0;
            }
            offset += 1U + length;
        }
    }
    return address && irq;
}

/* SER0 and SER1 sit in Scope (\_SB.SBA0.PCI1), rope 1's root. */
static BOOLEAN test_ssdt_uart_crs(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 pci1_scope[] = {
        0x5c, 0x2f, 0x03, '_', 'S', 'B', '_', 'S', 'B', 'A', '0',
        'P', 'C', 'I', '1',
    };
    static const UINT8 ser0_name[4] = { 'S', 'E', 'R', '0' };
    static const UINT8 ser1_name[4] = { 'S', 'E', 'R', '1' };
    const UINT8 *aml;
    UINTN aml_length;
    const UINT8 *scope_content;
    const UINT8 *scope_end;
    UINTN scope_offset;

    if (!Context->Valid) {
        return 0;
    }
    aml = (const UINT8 *)Context->Ssdt + sizeof(TEST_SDT_HEADER);
    aml_length = get_u32((const UINT8 *)Context->Ssdt + 4) -
                 sizeof(TEST_SDT_HEADER);
    for (scope_offset = 0; scope_offset + 2U < aml_length;
         scope_offset++) {
        const UINT8 *ser0;
        const UINT8 *ser1;
        UINTN scope_length;

        if (aml[scope_offset] != 0x10U ||
            !aml_package(aml + scope_offset + 1U, aml + aml_length,
                         &scope_content, &scope_end) ||
            scope_content + sizeof(pci1_scope) > scope_end ||
            !ia64_bytes_equal(scope_content, pci1_scope,
                              sizeof(pci1_scope))) {
            continue;
        }
        scope_length = (UINTN)(scope_end - scope_content);
        ser0 = find_bytes(scope_content, scope_length, ser0_name,
                          sizeof(ser0_name), 0);
        ser1 = find_bytes(scope_content, scope_length, ser1_name,
                          sizeof(ser1_name), 0);
        return ser0 != NULL && ser1 != NULL &&
               test_ssdt_uart(aml, aml_length, ser0, TEST_UART_BASE,
                              TEST_UART_GSI) &&
               test_ssdt_uart(aml, aml_length, ser1,
                              TEST_UART_BASE + TEST_UART_STRIDE,
                              TEST_UART_GSI + 1U);
    }
    return 0;
}

static BOOLEAN test_dsdt_prt(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 prt_name[4] = { '_', 'P', 'R', 'T' };
    const UINT8 *aml;
    UINTN aml_length;
    UINTN i;
    const UINT8 *content = NULL;
    const UINT8 *end = NULL;
    const UINT8 *position;
    UINT32 seen = 0;
    UINTN entry_count = 0;

    if (!Context->Valid) {
        return 0;
    }
    aml = (const UINT8 *)Context->Dsdt + sizeof(TEST_SDT_HEADER);
    aml_length = get_u32((const UINT8 *)Context->Dsdt + 4) -
                 sizeof(TEST_SDT_HEADER);
    for (i = 0; i + 7U <= aml_length; i++) {
        if (aml[i] == 0x08U && aml[i + 5U] == 0x12U &&
            ia64_bytes_equal(aml + i + 1U, prt_name, 4)) {
            if (!aml_package(aml + i + 6U, aml + aml_length,
                             &content, &end)) {
                return 0;
            }
            break;
        }
    }
    if (content == NULL || content >= end || *content != 28U) {
        return 0;
    }
    position = content + 1U;
    while (position < end) {
        const UINT8 *inner;
        const UINT8 *inner_end;
        const UINT8 *field;
        UINT64 address;
        UINT64 pin;
        UINT64 source;
        UINT64 gsi;
        UINTN device;

        if (*position++ != 0x12U ||
            !aml_package(position, end, &inner, &inner_end) ||
            inner >= inner_end || *inner++ != 4U) {
            return 0;
        }
        field = inner;
        if (!aml_integer(&field, inner_end, &address) ||
            !aml_integer(&field, inner_end, &pin) ||
            !aml_integer(&field, inner_end, &source) ||
            !aml_integer(&field, inner_end, &gsi) || field != inner_end ||
            (address & 0xffffU) != 0xffffU || pin > 3U || source != 0) {
            return 0;
        }
        /*
         * The zx1 board wires its core I/O seats the way the vendor firmware
         * describes the Longs Peak board: device 1 (SCSI) to the rope's first
         * three interrupts, device 2 (LAN) to the sixth and device 3 (USB) to
         * the fifth.  Every other slot keeps the (slot + pin) % 4 swizzle.
         */
        static const UINT8 core_io_gsi[3][4] = {
            { 16U, 17U, 18U, 19U },
            { 21U, 21U, 21U, 21U },
            { 20U, 20U, 20U, 20U },
        };
        UINT8 expected;

        device = (UINTN)(address >> 16);
        if (device > 6U) {
            return 0;
        }
        expected = (device >= 1U && device <= 3U)
                       ? core_io_gsi[device - 1U][pin]
                       : (UINT8)(16U + ((device + pin) & 3U));
        if (gsi != expected) {
            return 0;
        }
        seen |= 1U << (device * 4U + (UINTN)pin);
        entry_count++;
        position = inner_end;
    }
    return entry_count == 28U && seen == 0x0fffffffU;
}

static BOOLEAN gas_matches(const UINT8 *Gas, UINT8 SpaceId, UINT8 Width,
                           UINT64 Address)
{
    return Gas[0] == SpaceId && Gas[1] == Width && Gas[2] == 0 &&
           Gas[3] == 0 && get_u64(Gas + 4) == Address;
}

static BOOLEAN test_configuration_tables(EFI_SYSTEM_TABLE *SystemTable,
                                         const TEST_TABLE_CONTEXT *Context)
{
    VOID *sal = find_config_table(SystemTable, sal_guid);
    VOID *smbios = find_config_table(SystemTable, smbios_guid);
    VOID *debug = find_config_table(SystemTable, debug_image_guid);
    UINTN i;
    UINTN j;

    if (SystemTable->ConfigurationTable == NULL) {
        return 0;
    }
    for (i = 0; i < SystemTable->NumberOfTableEntries; i++) {
        for (j = i + 1U; j < SystemTable->NumberOfTableEntries; j++) {
            if (ia64_bytes_equal(
                    SystemTable->ConfigurationTable[i].VendorGuid,
                    SystemTable->ConfigurationTable[j].VendorGuid, 16)) {
                return 0;
            }
        }
    }

    return Context->Valid && SystemTable->NumberOfTableEntries >= 6U &&
           find_config_table(SystemTable, acpi20_guid) == Context->Rsdp &&
           find_config_table(SystemTable, hcdp_guid) == Context->Hcdp &&
           sal != NULL && smbios != NULL && debug != NULL &&
           memory_range_is_mapped(&Context->MemoryMap, (UINTN)sal, 16) &&
           memory_range_is_mapped(&Context->MemoryMap, (UINTN)smbios, 31) &&
           memory_range_is_mapped(&Context->MemoryMap, (UINTN)debug, 16);
}

static BOOLEAN test_acpi_root_tables(const TEST_TABLE_CONTEXT *Context,
                                     BOOLEAN RequireDbgp)
{
    return Context->Valid &&
           Context->RootEntryCount >= (RequireDbgp ? 7U : 6U) &&
           !Context->HcdpInRoot &&
           Context->Rsdp != NULL && Context->Rsdt != NULL &&
           Context->Xsdt != NULL && Context->Fadt != NULL &&
           Context->Madt != NULL &&
           /* As on the rx2600: no SRAT or SLIT (capture ACPI-8). */
           Context->Srat == NULL && Context->Slit == NULL &&
           Context->Cpep != NULL && Context->Spmi != NULL &&
           Context->Hcdp != NULL && Context->Ssdt != NULL &&
           Context->Facs != NULL && Context->Dsdt != NULL &&
           (!RequireDbgp || Context->Dbgp != NULL);
}

static BOOLEAN test_acpi_table_bounds(const TEST_TABLE_CONTEXT *Context)
{
    if (!Context->Valid ||
        !valid_sdt(&Context->MemoryMap, Context->Fadt,
                   SIG32('F', 'A', 'C', 'P'), 3, 244U) ||
        !valid_sdt(&Context->MemoryMap, Context->Madt,
                   SIG32('A', 'P', 'I', 'C'), 2, 72U) ||
        !valid_sdt(&Context->MemoryMap, Context->Hcdp,
                   SIG32('H', 'C', 'D', 'P'), 0, 88U) ||
        !valid_sdt(&Context->MemoryMap, Context->Ssdt,
                   SIG32('S', 'S', 'D', 'T'), 2, 36U) ||
        !valid_sdt(&Context->MemoryMap, Context->Dsdt,
                   SIG32('D', 'S', 'D', 'T'), 2, 36U)) {
        return 0;
    }
    return Context->Dbgp == NULL ||
           valid_sdt(&Context->MemoryMap, Context->Dbgp,
                     SIG32('D', 'B', 'G', 'P'), 1, 52U);
}

static BOOLEAN test_acpi_fadt_links_gas(const TEST_TABLE_CONTEXT *Context)
{
    const UINT8 *fadt;
    UINT32 flags;

    if (!Context->Valid ||
        get_u32((const UINT8 *)Context->Fadt + 4) < 244U) {
        return 0;
    }
    fadt = (const UINT8 *)Context->Fadt;
    flags = get_u32(fadt + 112U);
    return get_u32(fadt + 36U) == (UINT32)(UINTN)Context->Facs &&
           get_u32(fadt + 40U) == (UINT32)(UINTN)Context->Dsdt &&
           get_u64(fadt + 132U) == (UINT64)(UINTN)Context->Facs &&
           get_u64(fadt + 140U) == (UINT64)(UINTN)Context->Dsdt &&
           /* Input 9 of rope 1's I/O SAPIC, as on the rx2600. */
           get_u16(fadt + 46U) == 36U &&
           /*
            * The PM block in the PDH, in the extended fields only, with GPE0
            * and GPE1 (GPE1_BASE 16), and no reset register, as the rx2600's
            * FADT.
            */
           get_u32(fadt + 56U) == 0 && get_u32(fadt + 64U) == 0 &&
           get_u32(fadt + 76U) == 0 && get_u32(fadt + 80U) == 0 &&
           get_u32(fadt + 84U) == 0 &&
           fadt[88U] == 4U && fadt[89U] == 2U && fadt[91U] == 4U &&
           fadt[92U] == 4U && fadt[93U] == 4U && fadt[94U] == 16U &&
           gas_matches(fadt + 116U, 0, 0, 0) && fadt[128U] == 0 &&
           gas_matches(fadt + 148U, 0, 32, TEST_PDH_PM_BASE + 0x08U) &&
           gas_matches(fadt + 172U, 0, 16, TEST_PDH_PM_BASE + 0x0cU) &&
           gas_matches(fadt + 208U, 0, 32, TEST_PDH_PM_BASE + 0x04U) &&
           gas_matches(fadt + 220U, 0, 16, TEST_PDH_PM_BASE + 0x10U) &&
           gas_matches(fadt + 232U, 0, 16, TEST_PDH_PM_BASE + 0x14U) &&
           (flags & (1U << 0)) != 0 && (flags & (1U << 10)) == 0 &&
           (flags & (1U << 13)) != 0 && (flags & (1U << 4)) == 0 &&
           (flags & (1U << 8)) != 0;
}

/*
 * The rx2600's SPMI (capture BMC-11): revision 4, KCS1 at FF5B_0CA2 in
 * memory space, no interrupt, the ID string "\_sb.sba0.mi0".
 */
static BOOLEAN test_acpi_spmi(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 id[16] = {
        '\\', '_', 's', 'b', '.', 's', 'b', 'a', '0', '.', 'm', 'i', '0',
    };
    const UINT8 *spmi = (const UINT8 *)Context->Spmi;
    UINTN i;

    if (!Context->Valid || spmi == NULL ||
        !valid_sdt(&Context->MemoryMap, Context->Spmi,
                   SIG32('S', 'P', 'M', 'I'), 4, 80U) ||
        get_u32(spmi + 4U) != 80U || spmi[36U] != 1U || spmi[37U] != 1U ||
        !gas_matches(spmi + 48U, 0, 0, 0xff5b0ca2U)) {
        return 0;
    }
    for (i = 38U; i < 48U; i++) {
        if (spmi[i] != 0) {
            return 0;
        }
    }
    for (i = 60U; i < 64U; i++) {
        if (spmi[i] != 0) {
            return 0;
        }
    }
    return ia64_bytes_equal(spmi + 64U, id, sizeof(id));
}

static BOOLEAN byte_pattern_present(const UINT8 *Data, UINTN Length,
                                    const UINT8 *Pattern, UINTN PatternLength)
{
    UINTN i;

    for (i = 0; i + PatternLength <= Length; i++) {
        if (ia64_bytes_equal(Data + i, Pattern, PatternLength)) {
            return 1;
        }
    }
    return 0;
}

/* The rx2600's \_SB.SBA0.MI0: _HID IPI0001 on KCS2 at FF5B_0000 (BMC-11). */
static BOOLEAN test_acpi_ipmi_device(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 mi0[] = { 'M', 'I', '0', '_' };
    static const UINT8 hid[] = { '_', 'H', 'I', 'D', 0x0cU, 0x26U, 0x09U,
                                 0x00U, 0x01U };
    static const UINT8 kcs2[] = { 0x00U, 0x00U, 0x5bU, 0xffU, 0x03U, 0x00U,
                                  0x5bU, 0xffU };
    const UINT8 *dsdt = (const UINT8 *)Context->Dsdt;

    if (!Context->Valid || dsdt == NULL) {
        return 0;
    }
    return byte_pattern_present(dsdt, get_u32(dsdt + 4U), mi0, sizeof(mi0)) &&
           byte_pattern_present(dsdt, get_u32(dsdt + 4U), hid, sizeof(hid)) &&
           byte_pattern_present(dsdt, get_u32(dsdt + 4U), kcs2,
                                sizeof(kcs2));
}

/* The rx2600's CPEP: processor 0 polls every 600 s (capture ACPI-2). */
static BOOLEAN test_acpi_cpep(const TEST_TABLE_CONTEXT *Context)
{
    const UINT8 *cpep = (const UINT8 *)Context->Cpep;
    UINTN i;

    if (!Context->Valid || cpep == NULL ||
        !valid_sdt(&Context->MemoryMap, Context->Cpep,
                   SIG32('C', 'P', 'E', 'P'), 1, 52U) ||
        get_u32(cpep + 4U) != 52U) {
        return 0;
    }
    for (i = 36U; i < 44U; i++) {
        if (cpep[i] != 0) {
            return 0;
        }
    }
    return cpep[44U] == 0 && cpep[45U] == 8U && cpep[46U] == 0 &&
           cpep[47U] == 0 && get_u32(cpep + 48U) == 600000U;
}

static BOOLEAN test_acpi_topology(const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 processor_enabled_names[4][4] = {
        { 'C', '0', 'E', 'N' },
        { 'C', '1', 'E', 'N' },
        { 'C', '2', 'E', 'N' },
        { 'C', '3', 'E', 'N' },
    };
    const UINT8 *madt;
    const UINT8 *ssdt;
    UINTN madt_length;
    UINTN ssdt_length;
    UINTN offset;
    /*
     * The I/O SAPIC of each ioa (ropes 0 to 4 and 6) with the base and
     * address the HP firmware gives it, and no ISA range: no I/O SAPIC at
     * FEC0_0000 and PCAT_COMPAT clear (rx2600 capture ACPI-5, ACPI-7).
     */
    static const struct {
        UINT8 Id;
        UINT32 GsiBase;
        UINT64 Address;
    } iosapics[] = {
        { 0U, 16U, 0xfed20800U },
        { 1U, 27U, 0xfed22800U },
        { 2U, 38U, 0xfed24800U },
        { 3U, 49U, 0xfed26800U },
        { 4U, 60U, 0xfed28800U },
        { 6U, 71U, 0xfed2c800U },
    };
    UINT32 madt_processors = 0;
    UINTN iosapic = 0;

    if (!Context->Valid) {
        return 0;
    }
    ssdt = (const UINT8 *)Context->Ssdt;
    ssdt_length = get_u32(ssdt + 4U);
    if (ssdt_length < sizeof(TEST_SDT_HEADER)) {
        return 0;
    }
    for (offset = 0; offset < 4U; offset++) {
        if (!aml_named_byte(ssdt + sizeof(TEST_SDT_HEADER),
                            ssdt_length - sizeof(TEST_SDT_HEADER),
                            processor_enabled_names[offset], 0x0fU)) {
            return 0;
        }
    }
    madt = (const UINT8 *)Context->Madt;
    madt_length = get_u32(madt + 4U);
    if (get_u32(madt + 36U) != 0xfee00000U || get_u32(madt + 40U) != 0 ||
        madt_length < 44U) {
        return 0;
    }
    for (offset = 44U; offset + 2U <= madt_length; ) {
        UINTN length = madt[offset + 1U];

        if (length < 2U || length > madt_length - offset) {
            return 0;
        }
        if (madt[offset] == 7U && length >= 12U &&
            (get_u32(madt + offset + 8U) & 1U) != 0) {
            UINTN id = madt[offset + 3U];

            if (id >= 4U || madt[offset + 2U] != id ||
                madt[offset + 4U] != 0) {
                return 0;
            }
            madt_processors |= 1U << id;
        } else if (madt[offset] == 6U && length >= 16U) {
            if (iosapic >= sizeof(iosapics) / sizeof(iosapics[0]) ||
                madt[offset + 2U] != iosapics[iosapic].Id ||
                get_u32(madt + offset + 4U) != iosapics[iosapic].GsiBase ||
                get_u64(madt + offset + 8U) != iosapics[iosapic].Address) {
                return 0;
            }
            iosapic++;
        }
        offset += length;
    }
    return offset == madt_length && madt_processors == 0x0fU &&
           iosapic == sizeof(iosapics) / sizeof(iosapics[0]);
}

/*
 * One UART entry of the rx2600's revision-0 HCDP: 8N1, the interrupt flag in
 * PciFunction bit 6, PCI vendor FFFFh (not a PCI device), the rest 0.
 */
static BOOLEAN test_hcdp_rev0_uart(const UINT8 *Entry, UINT8 Type,
                                   UINT64 Baud, UINT64 Base, UINT32 Gsi)
{
    return Entry[0] == Type && Entry[1] == 8U && Entry[2] == 1U &&
           Entry[3] == 1U && get_u32(Entry + 4U) == 0x40000000U &&
           get_u64(Entry + 8U) == Baud &&
           gas_matches(Entry + 16U, 0, 8, Base) &&
           get_u32(Entry + 28U) == 0xffff0000U &&
           get_u32(Entry + 32U) == Gsi && get_u32(Entry + 36U) == 0 &&
           Entry[40U] == 0 && Entry[41U] == 0 &&
           get_u16(Entry + 42U) == 0 && get_u32(Entry + 44U) == 0;
}

/* The console UART at 115200 and the debug UART at 9600 (capture EFI-8). */
static BOOLEAN test_acpi_console_tables(const TEST_TABLE_CONTEXT *Context)
{
    const UINT8 *hcdp;

    if (!Context->Valid ||
        get_u32((const UINT8 *)Context->Hcdp + 4U) != TEST_HCDP_LENGTH) {
        return 0;
    }
    hcdp = (const UINT8 *)Context->Hcdp;
    if (hcdp[8U] != 0 || get_u32(hcdp + 36U) != 2U ||
        !test_hcdp_rev0_uart(hcdp + 40U, 0, 115200U, TEST_UART_BASE,
                             TEST_UART_GSI) ||
        !test_hcdp_rev0_uart(hcdp + 88U, 1U, 9600U,
                             TEST_UART_BASE + TEST_UART_STRIDE,
                             TEST_UART_GSI + 1U)) {
        return 0;
    }
    if (Context->Dbgp != NULL) {
        const UINT8 *dbgp = (const UINT8 *)Context->Dbgp;

        if (dbgp[36U] != 0 || dbgp[37U] != 0 || dbgp[38U] != 0 ||
            dbgp[39U] != 0 ||
            !gas_matches(dbgp + 40U, 0, 8,
                         TEST_UART_BASE + TEST_UART_STRIDE)) {
            return 0;
        }
    }
    return 1;
}

/*
 * zx1 has no memory-mapped configuration space: each ioa makes its rope's
 * cycles through CONFIG_ADDRESS/DATA (ioa ERS 8.10), which guests reach
 * through SAL_PCI_CONFIG, and the rx2600's XSDT lists no MCFG (capture
 * ACPI-2).
 */
static BOOLEAN test_acpi_no_mcfg(const TEST_TABLE_CONTEXT *Context)
{
    return Context->Valid && Context->Mcfg == NULL;
}

static BOOLEAN test_platform_memory_descriptors(
    const TEST_TABLE_CONTEXT *Context)
{
    const TEST_MEMORY_MAP *map = &Context->MemoryMap;

    return Context->Valid &&
           memory_range_has_type(map, TEST_UART_BASE, TEST_UART_SIZE,
                                 EfiMemoryMappedIO, EFI_MEMORY_UC) &&
           memory_range_has_type(map, TEST_NVRAM_BASE, TEST_NVRAM_SIZE,
                                 EfiMemoryMappedIO,
                                 EFI_MEMORY_UC | EFI_MEMORY_RUNTIME) &&
           memory_range_has_type(map, TEST_PDH_CLOCK_BASE,
                                 TEST_PDH_CLOCK_SIZE, EfiMemoryMappedIO,
                                 EFI_MEMORY_UC | EFI_MEMORY_RUNTIME) &&
           memory_range_has_type(map, TEST_ROPE_WINDOW_BASE,
                                 TEST_ROPE_WINDOW_SIZE, EfiMemoryMappedIO,
                                 EFI_MEMORY_UC | EFI_MEMORY_RUNTIME) &&
           memory_range_has_type(map, TEST_SPARSE_IO_BASE,
                                 TEST_SPARSE_IO_SIZE,
                                 EfiMemoryMappedIOPortSpace,
                                 EFI_MEMORY_UC | EFI_MEMORY_RUNTIME) &&
           /* No I/O SAPIC at FEC0_0000, as in the rx2600's map. */
           !memory_range_is_mapped(map, 0xfec00000U, 0x2000U);
}

static BOOLEAN test_debug_image_info(EFI_HANDLE ImageHandle,
                                     EFI_LOADED_IMAGE_PROTOCOL *Loaded,
                                     EFI_SYSTEM_TABLE *SystemTable,
                                     const TEST_TABLE_CONTEXT *Context)
{
    TEST_DEBUG_IMAGE_INFO_HEADER *header =
        (TEST_DEBUG_IMAGE_INFO_HEADER *)find_config_table(
            SystemTable, debug_image_guid);
    UINT32 status;
    UINTN count;
    UINTN i;
    BOOLEAN found = 0;

    if (!Context->Valid || Loaded == NULL || header == NULL ||
        !memory_range_is_mapped(&Context->MemoryMap, (UINTN)header,
                                sizeof(*header))) {
        return 0;
    }
    status = header->UpdateStatus;
    count = header->TableSize;
    if ((status & 1U) != 0 || (status & 2U) == 0 || count < 2U ||
        count > 9U || header->Table == NULL ||
        !memory_range_is_mapped(&Context->MemoryMap, (UINTN)header->Table,
                                count * sizeof(*header->Table))) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        TEST_DEBUG_IMAGE_INFO_NORMAL *normal = header->Table[i].NormalImage;

        if (normal == NULL ||
            !memory_range_is_mapped(&Context->MemoryMap, (UINTN)normal,
                                    sizeof(*normal)) ||
            normal->ImageInfoType != 1U ||
            normal->LoadedImageProtocolInstance == NULL ||
            normal->ImageHandle == NULL) {
            return 0;
        }
        if (normal->ImageHandle == ImageHandle &&
            normal->LoadedImageProtocolInstance == Loaded) {
            found = 1;
        }
    }
    return found && (header->UpdateStatus & 1U) == 0 &&
           header->TableSize == count;
}

static BOOLEAN test_sal_state_info_no_log(EFI_SYSTEM_TABLE *SystemTable)
{
    UINT8 *sal = (UINT8 *)find_config_table(SystemTable, sal_guid);
    TEST_MEMORY_MAP map;
    volatile UINT64 descriptor[2] __attribute__((aligned(16)));
    TEST_SAL_PROC procedure;
    TEST_SAL_RETURN size;
    TEST_SAL_RETURN info;
    TEST_SAL_RETURN clear;
    UINT8 record[64] __attribute__((aligned(16)));
    BOOLEAN ok = 0;

    if (!get_memory_map(SystemTable, &map)) {
        return 0;
    }
    if (sal == NULL ||
        !memory_range_is_mapped(&map, (UINTN)sal, 144U) ||
        get_u32(sal) != SIG32('S', 'S', 'T', '_') ||
        get_u32(sal + 4U) < 144U || get_u16(sal + 10U) < 1U ||
        sal[96U] != 0U || get_u64(sal + 112U) == 0 ||
        get_u64(sal + 120U) == 0) {
        goto out;
    }
    descriptor[0] = get_u64(sal + 112U);
    descriptor[1] = get_u64(sal + 120U);
    procedure = (TEST_SAL_PROC)(UINTN)&descriptor[0];
    size = procedure(TEST_SAL_GET_STATE_INFO_SIZE, 0, 0, 0, 0, 0, 0, 0);
    info = procedure(TEST_SAL_GET_STATE_INFO, 3, 0, (UINTN)record,
                     0, 0, 0, 0);
    clear = procedure(TEST_SAL_CLEAR_STATE_INFO, 1, 0, 0, 0, 0, 0, 0);
    ok = size.Status == TEST_SAL_SUCCESS &&
         size.Value0 == sizeof(record) &&
         size.Value1 == 0 && size.Value2 == 0 &&
         info.Status == TEST_SAL_NO_INFORMATION && info.Value0 == 0 &&
         info.Value1 == 0 && info.Value2 == 0 &&
         clear.Status == TEST_SAL_SUCCESS && clear.Value0 == 0 &&
         clear.Value1 == 0 && clear.Value2 == 0;
out:
    put_memory_map(SystemTable, &map);
    return ok;
}

/*
 * OS_INIT (SAL spec 245359-007 5): an INIT this processor sends itself goes
 * through PALE_INIT and SAL_INIT to the handler registered with
 * SAL_SET_VECTORS, whose return (GR8 = 0, 5.4) resumes this code through
 * PAL_MC_RESUME.
 */
#define TEST_SAL_SET_VECTORS    0x01000000ULL
#define TEST_SAL_VECTOR_OS_INIT 1ULL

volatile UINT64 test_os_init_count;
extern UINT8 test_os_init_entry[];

__asm__(
    ".text\n"
    ".align 16\n"
    ".global test_os_init_entry\n"
    ".proc test_os_init_entry\n"
    "test_os_init_entry:\n"
    "    addl r2 = @gprel(test_os_init_count), gp\n"
    "    ;;\n"
    "    ld8 r3 = [r2]\n"
    "    ;;\n"
    "    adds r3 = 1, r3\n"
    "    ;;\n"
    "    st8 [r2] = r3\n"
    "    mov r9 = r10\n"
    "    mov r8 = r0\n"
    "    mov r10 = r0\n"
    "    mov r22 = r17\n"
    "    mov b6 = r12\n"
    "    ;;\n"
    "    br.sptk.many b6\n"
    "    ;;\n"
    ".endp test_os_init_entry\n");

static BOOLEAN test_sal_os_init(EFI_SYSTEM_TABLE *SystemTable)
{
    UINT8 *sal = (UINT8 *)find_config_table(SystemTable, sal_guid);
    volatile UINT64 descriptor[2] __attribute__((aligned(16)));
    volatile UINT64 *ipi;
    TEST_SAL_PROC procedure;
    TEST_SAL_RETURN set;
    UINT64 gp;
    UINT64 lid;
    UINTN spins;

    if (sal == NULL || get_u64(sal + 112U) == 0 || get_u64(sal + 120U) == 0) {
        return 0;
    }
    descriptor[0] = get_u64(sal + 112U);
    descriptor[1] = get_u64(sal + 120U);
    procedure = (TEST_SAL_PROC)(UINTN)&descriptor[0];
    __asm__ volatile ("mov %0 = gp" : "=r"(gp));
    __asm__ volatile ("mov %0 = cr.lid" : "=r"(lid));
    set = procedure(TEST_SAL_SET_VECTORS, TEST_SAL_VECTOR_OS_INIT,
                    (UINTN)test_os_init_entry, gp, 0,
                    (UINTN)test_os_init_entry, gp, 0);
    if (set.Status != TEST_SAL_SUCCESS) {
        return 0;
    }
    test_os_init_count = 0;
    /* Processor interrupt block, delivery mode 101 (SDM Vol. 2 5.8.4.1). */
    ipi = (volatile UINT64 *)(UINTN)(0xfee00000ULL |
                                     (((lid >> 24) & 0xffU) << 12) |
                                     (((lid >> 16) & 0xffU) << 4));
    *ipi = 5ULL << 8;
    for (spins = 0; spins < 100000000U && test_os_init_count == 0; spins++) {
    }
    (void)procedure(TEST_SAL_SET_VECTORS, TEST_SAL_VECTOR_OS_INIT,
                    0, 0, 0, 0, 0, 0);
    return test_os_init_count == 1;
}

/*
 * The rx2600's SST: SAL revision 0301h, OEM "HP" and no product (capture
 * SAL-1, SAL-3); an entry point, the platform features, one translation
 * register and the AP wake-up entry, 0xD0 bytes (capture SAL-4).  Its SAL
 * predates SAL_PHYSICAL_ID_INFO and returns -1 (capture SAL-10).
 */
#define TEST_SAL_PHYSICAL_ID_INFO 0x01000013ULL
#define TEST_SAL_NOT_IMPLEMENTED  ((UINT64)-1)

static BOOLEAN test_sal_system_table(EFI_SYSTEM_TABLE *SystemTable,
                                     const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 types[] = { 0U, 2U, 3U, 5U };
    static const UINT8 sizes[] = { 48U, 32U, 16U, 32U, 16U, 16U };
    UINT8 *sal = (UINT8 *)find_config_table(SystemTable, sal_guid);
    volatile UINT64 descriptor[2] __attribute__((aligned(16)));
    TEST_SAL_PROC procedure;
    TEST_SAL_RETURN id;
    UINTN offset = 96U;
    UINTN i;

    if (!Context->Valid || sal == NULL ||
        !memory_range_is_mapped(&Context->MemoryMap, (UINTN)sal, 208U) ||
        get_u32(sal) != SIG32('S', 'S', 'T', '_') ||
        get_u32(sal + 4U) != 208U || get_u16(sal + 8U) != 0x0301U ||
        get_u16(sal + 10U) != sizeof(types) ||
        ia64_checksum8(sal, 208U) != 0 ||
        sal[24U] != 'H' || sal[25U] != 'P') {
        return 0;
    }
    for (i = 26U; i < 88U; i++) {
        if (sal[i] != 0) {
            return 0;
        }
    }
    for (i = 0; i < sizeof(types); i++) {
        if (offset >= 208U || sal[offset] != types[i]) {
            return 0;
        }
        offset += sizes[types[i]];
    }
    if (offset != 208U || get_u64(sal + 112U) == 0 ||
        get_u64(sal + 120U) == 0) {
        return 0;
    }
    descriptor[0] = get_u64(sal + 112U);
    descriptor[1] = get_u64(sal + 120U);
    procedure = (TEST_SAL_PROC)(UINTN)&descriptor[0];
    id = procedure(TEST_SAL_PHYSICAL_ID_INFO, 0, 0, 0, 0, 0, 0, 0);
    return id.Status == TEST_SAL_NOT_IMPLEMENTED;
}

/*
 * The one translation register SAL uses, ITR(0), maps the SAL IVT and the PAL
 * code, and the SAL system table gives the values that purge it (SAL spec
 * 245359-007 3.2.4, 3.2.6.3).
 */
#define TEST_PAL_VM_TR_READ 0x105ULL

UINT64 test_pal_vm_tr_read(UINT64 Entry, UINT64 Register, UINT64 Type,
                           UINT64 *Buffer);

__asm__(
    ".text\n"
    ".align 16\n"
    ".global test_pal_vm_tr_read\n"
    ".proc test_pal_vm_tr_read\n"
    "test_pal_vm_tr_read:\n"
    "    alloc r36 = ar.pfs, 4, 2, 4, 0\n"
    "    ;;\n"
    "    mov r37 = b0\n"
    "    movl r28 = 0x105\n"
    "    mov b6 = r32\n"
    "    ;;\n"
    "    mov r38 = r28\n"
    "    mov r39 = r33\n"
    "    mov r40 = r34\n"
    "    mov r41 = r35\n"
    "    ;;\n"
    "    br.call.sptk.many b0 = b6\n"
    "    ;;\n"
    "    mov ar.pfs = r36\n"
    "    mov b0 = r37\n"
    "    ;;\n"
    "    br.ret.sptk.many b0\n"
    ".endp test_pal_vm_tr_read\n");

static BOOLEAN test_sal_translation_register(EFI_SYSTEM_TABLE *SystemTable,
                                             const TEST_TABLE_CONTEXT *Context)
{
    static const UINT8 sizes[] = { 48U, 32U, 16U, 32U, 16U, 16U };
    UINT8 *sal = (UINT8 *)find_config_table(SystemTable, sal_guid);
    const TEST_MEMORY_MAP *map = &Context->MemoryMap;
    UINT64 buffer[4] __attribute__((aligned(16)));
    UINT64 base;
    UINT64 iva;
    UINT64 page_shift;
    UINTN count = 0;
    UINTN offset;
    UINTN pal_code = 0;
    UINTN i;

    if (!Context->Valid || sal == NULL) {
        return 0;
    }
    for (offset = 96U; offset < get_u32(sal + 4U) && sal[offset] < 6U;
         offset += sizes[sal[offset]]) {
        if (sal[offset] == 3U) {
            if (sal[offset + 1U] != 0 || sal[offset + 2U] != 0) {
                return 0;
            }
            base = get_u64(sal + offset + 8U);
            page_shift = get_u64(sal + offset + 16U) >> 2;
            count++;
        }
    }
    if (count != 1U ||
        test_pal_vm_tr_read(get_u64(sal + 104U), 0, 0, buffer) != 0 ||
        (buffer[2] & ~0xfffULL) != base ||
        ((buffer[1] >> 2) & 0x3fU) != page_shift ||
        (buffer[0] & 0x0003fffffffff000ULL) != base) {
        return 0;
    }
    __asm__ volatile ("mov %0 = cr.iva" : "=r"(iva));
    if (((iva ^ base) >> page_shift) != 0) {
        return 0;
    }
    for (i = 0; i < map->MapSize / map->DescriptorSize; i++) {
        const EFI_MEMORY_DESCRIPTOR *entry = (const EFI_MEMORY_DESCRIPTOR *)
            ((const UINT8 *)map->Buffer + i * map->DescriptorSize);

        if (entry->Type == EfiPalCode) {
            pal_code++;
            if (((entry->PhysicalStart ^ base) >> page_shift) != 0 ||
                (((entry->PhysicalStart + (entry->NumberOfPages << 12) - 1U) ^
                  base) >> page_shift) != 0) {
                return 0;
            }
        }
    }
    return pal_code == 1U;
}

static BOOLEAN test_sal_smbios_tables(EFI_SYSTEM_TABLE *SystemTable,
                                      const TEST_TABLE_CONTEXT *Context)
{
    UINT8 *sal = (UINT8 *)find_config_table(SystemTable, sal_guid);
    UINT8 *smbios = (UINT8 *)find_config_table(SystemTable, smbios_guid);
    UINT8 *table;
    UINT32 sal_length;
    UINT64 stack_pointer;
    UINTN table_length;
    UINTN structure_count;
    UINTN expected_count;
    UINTN processor_count = 0;
    UINTN offset = 0;
    BOOLEAN end_table = 0;
    BOOLEAN processor_topology = 1;

    __asm__ volatile ("mov %0 = r12;;" : "=r"(stack_pointer));

    if (!Context->Valid || sal == NULL || smbios == NULL ||
        !memory_range_has_type(&Context->MemoryMap, stack_pointer, 16U,
                               EfiRuntimeServicesData,
                               EFI_MEMORY_RUNTIME) ||
        !memory_range_is_mapped(&Context->MemoryMap, (UINTN)sal, 8U) ||
        get_u32(sal) != SIG32('S', 'S', 'T', '_')) {
        return 0;
    }
    sal_length = get_u32(sal + 4U);
    if (sal_length < 144U || sal_length > 4096U ||
        !memory_range_is_mapped(&Context->MemoryMap, (UINTN)sal, sal_length) ||
        get_u16(sal + 8U) < 0x300U || get_u16(sal + 10U) < 1U ||
        ia64_checksum8(sal, sal_length) != 0 ||
        !ia64_bytes_equal(smbios, "_SM_", 4) || smbios[5] != 0x1fU ||
        ia64_checksum8(smbios, smbios[5]) != 0 ||
        !ia64_bytes_equal(smbios + 16U, "_DMI_", 5) ||
        ia64_checksum8(smbios + 16U, 15U) != 0) {
        return 0;
    }
    table_length = get_u16(smbios + 22U);
    table = (UINT8 *)(UINTN)get_u32(smbios + 24U);
    expected_count = get_u16(smbios + 28U);
    if (table_length == 0 || table == NULL || expected_count == 0 ||
        !memory_range_is_mapped(&Context->MemoryMap, (UINTN)table,
                                table_length)) {
        return 0;
    }
    for (structure_count = 0; offset < table_length; structure_count++) {
        UINTN formatted_length;

        if (table_length - offset < 4U) {
            return 0;
        }
        formatted_length = table[offset + 1U];
        if (formatted_length < 4U || formatted_length > table_length - offset) {
            return 0;
        }
        if (table[offset] == 127U) {
            end_table = 1;
        } else if (table[offset] == 4U) {
            if (formatted_length < 42U || processor_count >= 4U ||
                get_u16(table + offset + 2U) != 0x0400U + processor_count ||
                table[offset + 24U] != 0x41U ||
                table[offset + 35U] != 1U ||
                table[offset + 36U] != 1U ||
                table[offset + 37U] != 1U ||
                get_u16(table + offset + 38U) != 0x0004U) {
                processor_topology = 0;
            }
            processor_count++;
        }
        offset += formatted_length;
        while (offset + 1U < table_length &&
               (table[offset] != 0 || table[offset + 1U] != 0)) {
            offset++;
        }
        if (offset + 1U >= table_length) {
            return 0;
        }
        offset += 2U;
    }
    return offset == table_length && structure_count == expected_count &&
           end_table && processor_count == 4U && processor_topology;
}

EFI_STATUS ia64_services_main(EFI_HANDLE ImageHandle,
                              EFI_SYSTEM_TABLE *SystemTable,
                              BOOLEAN TablesOnly)
{
    IA64_TEST_CONTEXT context = {
        .SystemTable = SystemTable,
        .Suite = TablesOnly ? "tables" : "services",
        .Passed = 0,
        .Failed = 0,
        .DirectUart = 0,
    };
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    TEST_TABLE_CONTEXT tables;
    BOOLEAN tables_initialized;

    if (TablesOnly) {
        (void)SystemTable->BootServices->HandleProtocol(
            ImageHandle, loaded_image_guid, (VOID **)&loaded);
        tables_initialized = init_table_context(SystemTable, &tables);
        ia64_test_check(&context, "acpi-root-tables",
                        tables_initialized &&
                            test_acpi_root_tables(&tables, 1),
                        EFI_DEVICE_ERROR, "rsdp-rsdt-xsdt-dbgp-links");
        ia64_test_check(&context, "configuration-tables",
                        tables_initialized &&
                            test_configuration_tables(SystemTable, &tables),
                        EFI_DEVICE_ERROR, "configuration-guids");
        ia64_test_check(&context, "acpi-table-bounds",
                        tables_initialized && test_acpi_table_bounds(&tables),
                        EFI_DEVICE_ERROR, "revision-length-memory-type");
        ia64_test_check(&context, "acpi-fadt-links-gas",
                        tables_initialized &&
                            test_acpi_fadt_links_gas(&tables),
                        EFI_DEVICE_ERROR, "facs-dsdt-sci-gas");
        ia64_test_check(&context, "acpi-topology",
                        tables_initialized && test_acpi_topology(&tables),
                        EFI_DEVICE_ERROR, "madt-ssdt");
        ia64_test_check(&context, "acpi-spmi",
                        tables_initialized && test_acpi_spmi(&tables),
                        EFI_DEVICE_ERROR, "kcs1-ff5b0ca2");
        ia64_test_check(&context, "acpi-ipmi-device",
                        tables_initialized && test_acpi_ipmi_device(&tables),
                        EFI_DEVICE_ERROR, "mi0-ipi0001-kcs2");
        ia64_test_check(&context, "acpi-cpep",
                        tables_initialized && test_acpi_cpep(&tables),
                        EFI_DEVICE_ERROR, "processor-0-600s");
        ia64_test_check(&context, "acpi-no-mcfg",
                        tables_initialized && test_acpi_no_mcfg(&tables),
                        EFI_DEVICE_ERROR, "config-through-sal");
        ia64_test_check(&context, "acpi-console-tables",
                        tables_initialized &&
                            test_acpi_console_tables(&tables),
                        EFI_DEVICE_ERROR, "hcdp-dbgp-uart");
        ia64_test_check(&context, "acpi-aml-crs",
                        tables_initialized && test_dsdt_crs(&tables) &&
                            test_ssdt_uart_crs(&tables),
                        EFI_DEVICE_ERROR, "pci-uart-resource-windows");
        ia64_test_check(&context, "acpi-pci-routing",
                        tables_initialized && test_dsdt_prt(&tables),
                        EFI_DEVICE_ERROR, "prt-intx-gsi-swizzle");
        ia64_test_check(&context, "platform-memory-descriptors",
                        tables_initialized &&
                            test_platform_memory_descriptors(&tables),
                        EFI_DEVICE_ERROR, "uart-nvram-rope-window-io");
        ia64_test_check(&context, "pci-root-resources",
                        test_pci_root_resources(SystemTable), EFI_DEVICE_ERROR,
                        "bus-io-memory-windows");
        ia64_test_check(&context, "debug-image-info",
                        tables_initialized &&
                            test_debug_image_info(ImageHandle, loaded,
                                                  SystemTable, &tables),
                        EFI_DEVICE_ERROR, "normal-loaded-image-entry");
        ia64_test_check(&context, "sal-smbios-tables",
                        tables_initialized &&
                            test_sal_smbios_tables(SystemTable, &tables),
                        EFI_DEVICE_ERROR, "sal-smbios-checksum");
        ia64_test_check(&context, "sal-system-table",
                        tables_initialized &&
                            test_sal_system_table(SystemTable, &tables),
                        EFI_DEVICE_ERROR, "rev-oem-entries-physical-id");
        ia64_test_check(&context, "sal-translation-register",
                        tables_initialized &&
                            test_sal_translation_register(SystemTable,
                                                          &tables),
                        EFI_DEVICE_ERROR, "itr0-ivt-pal-sst");
        release_table_context(SystemTable, &tables);
    } else {
        ia64_test_check(&context, "memory-services",
                        test_memory_services(SystemTable), EFI_DEVICE_ERROR,
                        "allocate-map-free");
        ia64_test_check(&context, "event-services",
                        test_event_services(SystemTable), EFI_DEVICE_ERROR,
                        "event-contract");
        ia64_test_check(
            &context, "protocol-services",
            test_protocol_services(ImageHandle, SystemTable, &loaded),
            EFI_DEVICE_ERROR, "protocol-contract");
        ia64_test_check(&context, "multiple-protocol-services",
                        test_multiple_protocol_services(SystemTable),
                        EFI_DEVICE_ERROR,
                        "transaction-duplicate-device-path");
        ia64_test_check(&context, "controller-services",
                        test_controller_services(SystemTable),
                        EFI_DEVICE_ERROR,
                        "driver-precedence-disconnect-contract");
        ia64_test_check(&context, "image-services",
                        test_image_services(ImageHandle, SystemTable),
                        EFI_DEVICE_ERROR,
                        "load-file-fallback-parameter-contract");
        {
            BOOLEAN start_connect_ok =
                test_start_image_connect(ImageHandle, SystemTable);

            ia64_test_check(
                &context, "start-image-connect", start_connect_ok,
                EFI_DEVICE_ERROR,
                start_connect_ok ? "modified-handle-auto-connect"
                                 : test_start_image_fail_detail);
        }
        ia64_test_check(&context, "memory-primitives",
                        test_memory_primitives(SystemTable), EFI_DEVICE_ERROR,
                        "crc-copy-set");
        ia64_test_check(&context, "time-services",
                        test_time_services(SystemTable), EFI_DEVICE_ERROR,
                        "time-wakeup");
        ia64_test_check(&context, "variable-services",
                        test_variable_services(SystemTable), EFI_DEVICE_ERROR,
                        "variable-contract");
        ia64_test_check(&context, "block-disk-protocols",
                        test_block_disk_protocols(SystemTable, loaded),
                        EFI_DEVICE_ERROR, "block-disk-io");
        ia64_test_check(&context, "pci-root-io",
                        test_pci_root_io(SystemTable), EFI_DEVICE_ERROR,
                        "pci-config-read");
        ia64_test_check(&context, "pci-io",
                        test_pci_io_protocol(SystemTable), EFI_DEVICE_ERROR,
                        "pci-location-config-read");
        ia64_test_check(&context, "pci-io-scsi-seat",
                        test_pci_io_scsi_seat(SystemTable), EFI_DEVICE_ERROR,
                        "pci-io-scsi-location-path");
        ia64_test_check(&context, "graphics-output",
                        test_gop_protocol(SystemTable), EFI_DEVICE_ERROR,
                        "gop-query-mode");
        ia64_test_check(&context, "tcg-no-tpm",
                        test_tcg_protocol(SystemTable), EFI_DEVICE_ERROR,
                        "tcg-status-hash");
        ia64_test_check(&context, "sal-state-info-no-log",
                        test_sal_state_info_no_log(SystemTable),
                        EFI_DEVICE_ERROR, "size-empty-clear-contract");
        ia64_test_check(&context, "sal-os-init",
                        test_sal_os_init(SystemTable),
                        EFI_DEVICE_ERROR, "init-resume");
    }
    ia64_test_done(&context);
    return context.Failed == 0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}
