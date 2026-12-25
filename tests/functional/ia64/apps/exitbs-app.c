/* SPDX-License-Identifier: GPL-2.0-or-later */

#include "ia64-test.h"

#define EFI_MEMORY_RUNTIME 0x8000000000000000ULL
#define IA64_RUNTIME_ALIGNMENT 0x2000ULL
#define IA64_LEGACY_IO_BASE 0x00000ffffc000000ULL
#define VGA_TEXT_FB_BASE 0x00000000000b8000ULL
#define VGA_TEXT_COLUMNS 80U
#define VGA_TEXT_ROWS 25U
#define VBE_DISPI_INDEX_ENABLE 4U
/* zx1's core I/O USB, 00:01.0 (IA64_ZX1_USB_SLOT). */
#define OHCI_ZX1_SLOT 1U
#define OHCI_HC_CONTROL 0x04U
#define OHCI_HC_HCCA 0x18U
#define OHCI_HCFS_MASK 0xc0U
#define OHCI_HCFS_OPERATIONAL 0x80U

static UINT16 vbe_read(UINT16 Index)
{
    volatile UINT16 *index =
        (volatile UINT16 *)(UINTN)(IA64_LEGACY_IO_BASE + 0x1ceU);
    volatile UINT16 *data =
        (volatile UINT16 *)(UINTN)(IA64_LEGACY_IO_BASE + 0x1d0U);

    *index = Index;
    return *data;
}

static UINT8 pci_root_guid[16] = IA64_GUID_PCI_ROOT_IO;
static UINT64 ohci_mmio_base;

/* The registers are where the board put the controller's BAR0. */
static BOOLEAN ohci_find(EFI_BOOT_SERVICES *BootServices)
{
    EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *root = NULL;
    UINT32 bar = 0;

    if (BootServices->LocateProtocol(pci_root_guid, NULL,
                                     (VOID **)&root) != EFI_SUCCESS ||
        root == NULL ||
        root->Pci.Read(root, EfiPciWidthUint32,
                       ((UINT64)OHCI_ZX1_SLOT << 16) | 0x10U, 1,
                       &bar) != EFI_SUCCESS ||
        bar == 0 || bar == 0xffffffffU || (bar & 1U) != 0) {
        return 0;
    }
    ohci_mmio_base = bar & ~0xfULL;
    return 1;
}

static UINT32 ohci_read(UINTN Offset)
{
    if (ohci_mmio_base == 0) {
        return 0xffffffffU;
    }
    return *(volatile UINT32 *)(UINTN)(ohci_mmio_base + Offset);
}

static BOOLEAN legacy_text_handoff_is_ready(void)
{
    volatile UINT16 *text =
        (volatile UINT16 *)(UINTN)VGA_TEXT_FB_BASE;

    return vbe_read(VBE_DISPI_INDEX_ENABLE) == 0 &&
           text[0] == 0x0720U &&
           text[VGA_TEXT_COLUMNS * VGA_TEXT_ROWS - 1U] == 0x0720U;
}

static UINT8 sal_guid[16] = IA64_GUID_SAL;
static UINT8 smbios_guid[16] = IA64_GUID_SMBIOS;
static UINT8 debug_image_guid[16] = {
    0x77, 0x2e, 0x15, 0x49, 0xda, 0x1a, 0x64, 0x47,
    0xb7, 0xa2, 0x7a, 0xfe, 0xfe, 0xd9, 0x5e, 0x8b,
};

static UINT32 crc32_bytes(const UINT8 *Data, UINTN Size)
{
    UINT32 crc = 0xffffffffU;
    UINTN index;

    for (index = 0; index < Size; index++) {
        UINTN bit;

        crc ^= Data[index];
        for (bit = 0; bit < 8U; bit++) {
            crc = (crc >> 1) ^
                  ((crc & 1U) != 0 ? 0xedb88320U : 0U);
        }
    }
    return ~crc;
}

static BOOLEAN system_table_crc_is_valid(EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_SYSTEM_TABLE copy;
    UINT32 expected;

    if (SystemTable == NULL ||
        SystemTable->Hdr.HeaderSize < sizeof(EFI_TABLE_HEADER) ||
        SystemTable->Hdr.HeaderSize > sizeof(copy)) {
        return 0;
    }
    ia64_copy(&copy, SystemTable, sizeof(copy));
    expected = copy.Hdr.CRC32;
    copy.Hdr.CRC32 = 0;
    return crc32_bytes((const UINT8 *)&copy, copy.Hdr.HeaderSize) == expected;
}

static EFI_STATUS get_final_memory_map(EFI_BOOT_SERVICES *BootServices,
                                       EFI_MEMORY_DESCRIPTOR **Map,
                                       UINTN *MapSize, UINTN *MapKey,
                                       UINTN *DescriptorSize,
                                       UINT32 *DescriptorVersion)
{
    EFI_STATUS status;
    UINTN attempt;

    *Map = NULL;
    *MapSize = 0;
    for (attempt = 0; attempt < 4U; attempt++) {
        UINTN required = *MapSize;
        EFI_MEMORY_DESCRIPTOR *new_map = NULL;

        status = BootServices->GetMemoryMap(
            &required, *Map, MapKey, DescriptorSize, DescriptorVersion);
        if (status == EFI_SUCCESS) {
            *MapSize = required;
            return EFI_SUCCESS;
        }
        if (status != EFI_BUFFER_TOO_SMALL) {
            return status;
        }
        if (*Map != NULL) {
            (void)BootServices->FreePool(*Map);
            *Map = NULL;
        }
        required += 8U * (*DescriptorSize != 0 ? *DescriptorSize :
                         sizeof(EFI_MEMORY_DESCRIPTOR));
        if (BootServices->AllocatePool(EfiLoaderData, required,
                                       (VOID **)&new_map) != EFI_SUCCESS) {
            return EFI_OUT_OF_RESOURCES;
        }
        *Map = new_map;
        *MapSize = required;
    }
    return EFI_OUT_OF_RESOURCES;
}

static BOOLEAN runtime_map_is_aligned(EFI_MEMORY_DESCRIPTOR *Map,
                                      UINTN MapSize, UINTN DescriptorSize)
{
    UINTN offset;
    UINTN runtime_count = 0;

    if (DescriptorSize < sizeof(EFI_MEMORY_DESCRIPTOR) ||
        MapSize % DescriptorSize != 0) {
        return 0;
    }
    for (offset = 0; offset < MapSize; offset += DescriptorSize) {
        EFI_MEMORY_DESCRIPTOR *descriptor =
            (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + offset);
        UINT64 size = descriptor->NumberOfPages * EFI_PAGE_SIZE;

        if ((descriptor->Attribute & EFI_MEMORY_RUNTIME) == 0) {
            continue;
        }
        runtime_count++;
        if ((descriptor->PhysicalStart & (IA64_RUNTIME_ALIGNMENT - 1U)) != 0 ||
            (size & (IA64_RUNTIME_ALIGNMENT - 1U)) != 0) {
            return 0;
        }
    }
    return runtime_count != 0;
}

static BOOLEAN memory_map_contains(EFI_MEMORY_DESCRIPTOR *Map,
                                   UINTN MapSize, UINTN DescriptorSize,
                                   const VOID *Address, UINTN Size,
                                   UINT64 RequiredAttributes)
{
    UINT64 start = (UINT64)(UINTN)Address;
    UINT64 end = start + Size;
    UINTN offset;

    if (Map == NULL || Address == NULL || Size == 0 || end < start ||
        DescriptorSize < sizeof(EFI_MEMORY_DESCRIPTOR) ||
        MapSize % DescriptorSize != 0) {
        return 0;
    }
    for (offset = 0; offset < MapSize; offset += DescriptorSize) {
        EFI_MEMORY_DESCRIPTOR *descriptor =
            (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + offset);
        UINT64 pages = descriptor->NumberOfPages;
        UINT64 descriptor_size;
        UINT64 descriptor_end;

        if (pages > (~(UINT64)0) / EFI_PAGE_SIZE) {
            continue;
        }
        descriptor_size = pages * EFI_PAGE_SIZE;
        descriptor_end = descriptor->PhysicalStart + descriptor_size;
        if ((descriptor->Attribute & RequiredAttributes) ==
                RequiredAttributes &&
            descriptor_end >= descriptor->PhysicalStart &&
            start >= descriptor->PhysicalStart && end <= descriptor_end) {
            return 1;
        }
    }
    return 0;
}

static BOOLEAN runtime_procedure_is_mapped(EFI_MEMORY_DESCRIPTOR *Map,
                                           UINTN MapSize,
                                           UINTN DescriptorSize,
                                           const VOID *Procedure)
{
    const UINT64 *descriptor;

    /* IA-64 EFI function pointers address a two-word procedure descriptor. */
    if (!memory_map_contains(Map, MapSize, DescriptorSize, Procedure,
                             2U * sizeof(UINT64), EFI_MEMORY_RUNTIME)) {
        return 0;
    }
    descriptor = (const UINT64 *)Procedure;
    return descriptor[0] != 0 && descriptor[1] != 0 &&
           memory_map_contains(
               Map, MapSize, DescriptorSize,
               (const VOID *)(UINTN)descriptor[0], 1,
               EFI_MEMORY_RUNTIME) &&
           memory_map_contains(
               Map, MapSize, DescriptorSize,
               (const VOID *)(UINTN)descriptor[1], 1,
               EFI_MEMORY_RUNTIME);
}

static BOOLEAN runtime_service_procedures_are_mapped(
    EFI_MEMORY_DESCRIPTOR *Map, UINTN MapSize, UINTN DescriptorSize,
    EFI_RUNTIME_SERVICES *RuntimeServices)
{
#define RUNTIME_PROCEDURE(Field) \
    runtime_procedure_is_mapped( \
        Map, MapSize, DescriptorSize, \
        (const VOID *)(UINTN)RuntimeServices->Field)

    return RuntimeServices != NULL &&
           RUNTIME_PROCEDURE(GetTime) &&
           RUNTIME_PROCEDURE(SetTime) &&
           RUNTIME_PROCEDURE(GetWakeupTime) &&
           RUNTIME_PROCEDURE(SetWakeupTime) &&
           RUNTIME_PROCEDURE(SetVirtualAddressMap) &&
           RUNTIME_PROCEDURE(ConvertPointer) &&
           RUNTIME_PROCEDURE(GetVariable) &&
           RUNTIME_PROCEDURE(GetNextVariableName) &&
           RUNTIME_PROCEDURE(SetVariable) &&
           RUNTIME_PROCEDURE(GetNextHighMonotonicCount) &&
           RUNTIME_PROCEDURE(ResetSystem) &&
           RUNTIME_PROCEDURE(QueryVariableInfo);

#undef RUNTIME_PROCEDURE
}

static BOOLEAN configuration_table_ranges_are_mapped(
    EFI_MEMORY_DESCRIPTOR *Map, UINTN MapSize, UINTN DescriptorSize,
    EFI_CONFIGURATION_TABLE *Tables, UINTN Count)
{
    UINTN index;
    BOOLEAN sal_seen = 0;
    BOOLEAN smbios_seen = 0;
    BOOLEAN debug_seen = 0;

    if (Tables == NULL || Count == 0 ||
        Count > (~(UINTN)0) / sizeof(*Tables) ||
        !memory_map_contains(Map, MapSize, DescriptorSize, Tables,
                             Count * sizeof(*Tables),
                             EFI_MEMORY_RUNTIME)) {
        return 0;
    }
    for (index = 0; index < Count; index++) {
        const VOID *vendor_table =
            (const VOID *)(UINTN)Tables[index].VendorTable;
        UINTN minimum_size = 1;
        BOOLEAN must_be_runtime = 0;

        if (ia64_bytes_equal(Tables[index].VendorGuid, sal_guid, 16)) {
            sal_seen = 1;
            must_be_runtime = 1;
            minimum_size = 8;
        } else if (ia64_bytes_equal(Tables[index].VendorGuid,
                                    smbios_guid, 16)) {
            smbios_seen = 1;
            must_be_runtime = 1;
            minimum_size = 31;
        } else if (ia64_bytes_equal(Tables[index].VendorGuid,
                                    debug_image_guid, 16)) {
            debug_seen = 1;
            must_be_runtime = 1;
            minimum_size = 16;
        }
        if (!memory_map_contains(
                Map, MapSize, DescriptorSize, vendor_table, minimum_size,
                must_be_runtime ? EFI_MEMORY_RUNTIME : 0)) {
            return 0;
        }
    }
    return sal_seen && smbios_seen && debug_seen;
}

static volatile UINTN timer_count;

static VOID count_timer(EFI_EVENT Event, VOID *Context)
{
    (void)Event;
    (void)Context;
    timer_count++;
}

/*
 * The firmware's timer interrupt must not reach the operating system: it has
 * the vector and the interval timer from here on.  The firmware also leaves
 * no interrupt pending, as cr.ivr would show.
 */
static BOOLEAN timer_tick_is_stopped(VOID)
{
    UINTN count = timer_count;
    UINT64 psr;
    UINT64 itv;
    UINT64 irr[4];
    UINT64 start;
    UINT64 now;

    __asm__ volatile ("mov %0 = psr;;" : "=r"(psr));
    __asm__ volatile ("rsm psr.i;; srlz.d;;" ::: "memory");
    __asm__ volatile ("mov %0 = cr.itv;;" : "=r"(itv));
    __asm__ volatile ("mov %0 = ar.itc;;" : "=r"(start));
    __asm__ volatile ("mov cr.itm = %0;; srlz.d;;"
                      : : "r"(start + 1000000U) : "memory");
    do {
        __asm__ volatile ("mov %0 = ar.itc;;" : "=r"(now));
    } while (now - start < 20000000U);
    __asm__ volatile ("mov %0 = cr.irr0;;" : "=r"(irr[0]));
    __asm__ volatile ("mov %0 = cr.irr1;;" : "=r"(irr[1]));
    __asm__ volatile ("mov %0 = cr.irr2;;" : "=r"(irr[2]));
    __asm__ volatile ("mov %0 = cr.irr3;;" : "=r"(irr[3]));
    if ((psr & (1ULL << 14)) != 0) {
        __asm__ volatile ("ssm psr.i;; srlz.d;;" ::: "memory");
    }
    return count != 0 && timer_count == count &&
           (itv & (1ULL << 16)) != 0 &&
           (irr[0] | irr[1] | irr[2] | irr[3]) == 0;
}

/*
 * Keep only runtime entries, let each take in the adjacent ones that follow
 * it, and cut the last one into two.
 */
static VOID merge_runtime_ranges(EFI_MEMORY_DESCRIPTOR *Map, UINTN *MapSize,
                                 UINTN DescriptorSize)
{
    EFI_MEMORY_DESCRIPTOR *last = NULL;
    EFI_MEMORY_DESCRIPTOR *spare;
    UINT8 *end = (UINT8 *)Map;
    UINTN offset;

    for (offset = 0; offset < *MapSize; offset += DescriptorSize) {
        EFI_MEMORY_DESCRIPTOR *entry =
            (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + offset);

        if ((entry->Attribute & EFI_MEMORY_RUNTIME) == 0) {
            continue;
        }
        if (last != NULL &&
            last->PhysicalStart + last->NumberOfPages * EFI_PAGE_SIZE ==
                entry->PhysicalStart) {
            last->NumberOfPages += entry->NumberOfPages;
            continue;
        }
        last = (EFI_MEMORY_DESCRIPTOR *)end;
        if (last != entry) {
            ia64_copy(last, entry, sizeof(*last));
        }
        end += DescriptorSize;
    }
    spare = (EFI_MEMORY_DESCRIPTOR *)end;
    if (last != NULL && last->NumberOfPages > 1U && end != (UINT8 *)Map +
        *MapSize) {
        ia64_copy(spare, last, sizeof(*spare));
        last->NumberOfPages = 1;
        spare->NumberOfPages--;
        spare->PhysicalStart += EFI_PAGE_SIZE;
        spare->VirtualStart += EFI_PAGE_SIZE;
        end += DescriptorSize;
    }
    *MapSize = (UINTN)(end - (UINT8 *)Map);
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT context = {
        .SystemTable = SystemTable,
        .Suite = "exitbs",
        .Passed = 0,
        .Failed = 0,
        .DirectUart = 0,
    };
    EFI_BOOT_SERVICES *boot_services = SystemTable->BootServices;
    EFI_RUNTIME_SERVICES *runtime_services = SystemTable->RuntimeServices;
    EFI_CONFIGURATION_TABLE *configuration_table =
        SystemTable->ConfigurationTable;
    UINTN configuration_count = SystemTable->NumberOfTableEntries;
    EFI_MEMORY_DESCRIPTOR *map = NULL;
    UINTN map_size = 0;
    UINTN map_key = 0;
    UINTN descriptor_size = 0;
    UINT32 descriptor_version = 0;
    EFI_TIME time;
    EFI_STATUS status;
    VOID *convert_address;
    VOID *original_address;
    BOOLEAN aligned;
    BOOLEAN runtime_pointers_mapped;
    BOOLEAN runtime_functions_mapped;
    BOOLEAN configuration_tables_mapped;
    BOOLEAN usb_was_running;
    BOOLEAN timer_stopped;
    EFI_EVENT timer;
    EFI_INPUT_KEY key;

    /* A timer event that still runs at ExitBootServices(). */
    if (boot_services->CreateEvent(EVT_TIMER | EVT_NOTIFY_SIGNAL,
                                   TPL_CALLBACK, count_timer, NULL,
                                   &timer) == EFI_SUCCESS) {
        (void)boot_services->SetTimer(timer, 1U, 10000U);
        (void)boot_services->Stall(20000U);
    }

    /*
     * A ConIn read starts the firmware's USB keyboard, so the controller
     * runs its schedule in firmware memory until ExitBootServices().
     */
    (void)SystemTable->ConIn->ReadKeyStroke(SystemTable->ConIn, &key);
    usb_was_running = ohci_find(boot_services) &&
                      (ohci_read(OHCI_HC_CONTROL) & OHCI_HCFS_MASK) ==
                          OHCI_HCFS_OPERATIONAL;

    status = get_final_memory_map(boot_services, &map, &map_size, &map_key,
                                  &descriptor_size, &descriptor_version);
    aligned = status == EFI_SUCCESS && descriptor_version == 1U &&
              runtime_map_is_aligned(map, map_size, descriptor_size);
    if (!aligned) {
        ia64_test_fail(&context, "memory-map", status,
                       "runtime-map-alignment");
        ia64_test_done(&context);
        return EFI_DEVICE_ERROR;
    }

    /*
     * Nothing which can call a Boot Service may occur between the final
     * GetMemoryMap and ExitBootServices.  In particular, defer all
     * structured console output until the application has switched to its
     * direct UART path; OutputString is allowed to invalidate map_key.
     */
    runtime_pointers_mapped =
        runtime_services != NULL &&
        memory_map_contains(
            map, map_size, descriptor_size, runtime_services,
            sizeof(EFI_TABLE_HEADER), EFI_MEMORY_RUNTIME) &&
        runtime_services->Hdr.HeaderSize >= sizeof(EFI_TABLE_HEADER) &&
        runtime_services->Hdr.HeaderSize <= EFI_PAGE_SIZE &&
        memory_map_contains(
            map, map_size, descriptor_size, runtime_services,
            runtime_services->Hdr.HeaderSize, EFI_MEMORY_RUNTIME) &&
        memory_map_contains(
            map, map_size, descriptor_size, SystemTable,
            sizeof(*SystemTable), EFI_MEMORY_RUNTIME);
    runtime_functions_mapped = runtime_pointers_mapped &&
        runtime_service_procedures_are_mapped(
            map, map_size, descriptor_size, runtime_services);
    configuration_tables_mapped = configuration_table_ranges_are_mapped(
        map, map_size, descriptor_size, configuration_table,
        configuration_count);

    status = boot_services->ExitBootServices(ImageHandle, map_key);
    if (status != EFI_SUCCESS) {
        ia64_test_fail(&context, "exit-boot-services", status,
                       "exit-boot-services");
        ia64_test_done(&context);
        return status;
    }

    timer_stopped = timer_tick_is_stopped();
    context.DirectUart = 1;
    ia64_test_pass(&context, "memory-map");
    ia64_test_check(&context, "timer-tick-stopped", timer_stopped,
                    EFI_DEVICE_ERROR, "interrupt-or-event");
    ia64_test_check(
        &context, "runtime-pointer-ranges", runtime_pointers_mapped,
        EFI_DEVICE_ERROR, "runtime-range-attributes");
    ia64_test_check(
        &context, "runtime-function-ranges", runtime_functions_mapped,
        EFI_DEVICE_ERROR, "runtime-procedure-descriptors");
    ia64_test_check(
        &context, "configuration-table-ranges",
        configuration_tables_mapped,
        EFI_DEVICE_ERROR, "configuration-table-ranges");
    ia64_test_pass(&context, "exit-boot-services");
    ia64_test_check(
        &context, "system-table-handoff",
        SystemTable->BootServices == NULL && SystemTable->ConsoleInHandle ==
            NULL && SystemTable->ConIn == NULL &&
            SystemTable->ConsoleOutHandle == NULL && SystemTable->ConOut ==
            NULL && SystemTable->StandardErrorHandle == NULL &&
            SystemTable->StdErr == NULL &&
            SystemTable->RuntimeServices == runtime_services,
        EFI_DEVICE_ERROR, "boot-fields-not-cleared");
    ia64_test_check(
        &context, "system-table-crc",
        system_table_crc_is_valid(SystemTable),
        EFI_DEVICE_ERROR, "system-table-crc-after-exit");
    ia64_test_check(
        &context, "configuration-tables-preserved",
        configuration_count != 0 &&
            SystemTable->NumberOfTableEntries == configuration_count &&
            SystemTable->ConfigurationTable == configuration_table,
        EFI_DEVICE_ERROR, "configuration-table-changed");
    ia64_test_check(
        &context, "legacy-text-handoff", legacy_text_handoff_is_ready(),
        EFI_DEVICE_ERROR, "vga-not-in-legacy-text-mode");
    ia64_test_check(
        &context, "usb-controller-halted",
        usb_was_running &&
            (ohci_read(OHCI_HC_CONTROL) & OHCI_HCFS_MASK) == 0 &&
            ohci_read(OHCI_HC_HCCA) == 0,
        EFI_DEVICE_ERROR,
        usb_was_running ? "ohci-still-running" : "usb-keyboard-not-started");
    convert_address = runtime_services;
    original_address = convert_address;
    status = runtime_services->ConvertPointer(2U, &convert_address);
    ia64_test_check(
        &context, "convert-pointer-reserved-bits",
        status == EFI_INVALID_PARAMETER &&
            convert_address == original_address,
        status, "reserved-debug-disposition-accepted");
    status = runtime_services->GetTime(&time, NULL);
    ia64_test_check(&context, "runtime-get-time",
                    status == EFI_SUCCESS && time.Year >= 1998U,
                    status, "get-time-after-exit");

    {
        UINT32 high = 0;
        UINT32 next_high = 0;

        status = runtime_services->GetNextHighMonotonicCount(&high);
        if (status == EFI_SUCCESS) {
            status = runtime_services->GetNextHighMonotonicCount(&next_high);
        }
        ia64_test_check(&context, "runtime-monotonic-count",
                        status == EFI_SUCCESS && high > 1U &&
                            next_high == high + 1U, status, "high-half");
    }

    /*
     * SetVirtualAddressMap converts every entry of the runtime services
     * table, SetVirtualAddressMap and ConvertPointer included, as
     * rx2600_231.bin does: OpenVMS 8.3 copies each descriptor afterwards.
     * With the runtime ranges moved by one offset, each entry moves by it.
     */
    {
        const UINT64 shift = 0x100000000000ULL;
        UINT64 *entries = (UINT64 *)(VOID *)&runtime_services->GetTime;
        UINT64 before[11];
        EFI_MEMORY_DESCRIPTOR *last_runtime = map;
        BOOLEAN moved;
        UINTN offset;
        UINTN i;

        for (i = 0; i < 11U; i++) {
            before[i] = entries[i];
        }
        for (offset = 0; offset < map_size; offset += descriptor_size) {
            EFI_MEMORY_DESCRIPTOR *descriptor =
                (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)map + offset);

            if ((descriptor->Attribute & EFI_MEMORY_RUNTIME) != 0) {
                descriptor->VirtualStart = descriptor->PhysicalStart + shift;
                last_runtime = descriptor;
            }
        }

        last_runtime->VirtualStart = 0;
        status = runtime_services->SetVirtualAddressMap(
            map_size, descriptor_size, descriptor_version, map);
        ia64_test_check(&context, "virtual-address-map-hole",
                        status == EFI_NO_MAPPING, status, "range-left-out");
        last_runtime->VirtualStart = last_runtime->PhysicalStart + shift;

        /*
         * Entries need not be those of GetMemoryMap: one can hold several
         * ranges, or a part of one, as long as each runtime page is in one.
         */
        merge_runtime_ranges(map, &map_size, descriptor_size);
        status = runtime_services->SetVirtualAddressMap(
            map_size, descriptor_size, descriptor_version, map);
        moved = status == EFI_SUCCESS;
        for (i = 0; i < 11U && moved; i++) {
            moved = entries[i] == before[i] + shift;
        }
        ia64_test_check(&context, "virtual-address-map", moved, status,
                        "runtime-entry-not-converted");
    }
    ia64_test_done(&context);

    for (;;) {
        __asm__ volatile ("hint @pause" ::: "memory");
    }
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
