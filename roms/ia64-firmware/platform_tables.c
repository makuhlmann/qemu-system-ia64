/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Guest platform tables: the SAL System Table (SST_) and every ACPI table
 * (FACS/FADT/DSDT/SSDT/XSDT/RSDT/RSDP/MADT/SRAT/SLIT/HCDP/DBGP/SPCR), their
 * placement in the ACPI reclaim window, the SSDT byte-patching helpers, and
 * the table integrity selftest.
 */

#include "fw-base.h"
#include "fw-services.h"
#include "fw-acpi.h"
#include "fw-memmap.h"
#include "fw-storage.h"
#include "fw-platform-handoff.h"
#include "fw-platform-layout.h"
#include "linker-symbols.h"
#include "fw-sal-init.h"
#include "ia64-fw-acpi-aml.h"

static IA64_SAL_SYSTEM_TABLE   mSalSystemTable;
/*
 * The published SST: mSalSystemTable with the platform memory descriptors
 * inserted before its four, which stay the last of their usages (the XP 2600
 * HAL keeps the last REGULAR descriptor of each usage and the last firmware
 * code one, WXPSP1 base/hals/halia64/ia64/i64efi.c:609-665).  On zx1 the
 * four are left out (sal_template_descriptor_count()).
 */
static UINT8 mSalSystemTableImage[sizeof(IA64_SAL_SYSTEM_TABLE) +
                                  SAL_PLATFORM_DESCRIPTORS_MAX *
                                  sizeof(IA64_SAL_MEMORY_DESCRIPTOR)]
    __attribute__((aligned(16)));
static IA64_SAL_MEMORY_DESCRIPTOR
    mSalPlatformDescriptors[SAL_PLATFORM_DESCRIPTORS_MAX];
static UINTN                   mSalPlatformDescriptorCount;
static BOOLEAN                 mSalPlatformDescriptorsValid;
static ACPI_FADT               mFadt;
static ACPI_XSDT               mXsdt;
static ACPI_RSDT               mRsdt;
static ACPI_RSDP               mRsdp;
static ACPI_FACS               mFacs __attribute__((aligned(64)));
/*
 * Source: dsdt-pci-root.asl (compiled with iasl -on).
 *
 * AML body for \_SB.PCI0 with _HID/_CID, _CRS windows (including the
 * parent window for the UART child), and _PRT entries routing the fixed
 * root-bus PCI INTx pins to IOSAPIC GSIs 16..19.
 *
 * The root bridge _HID must be PNP0A03 (conventional PCI), not PNP0A08:
 * some guest OS installers validate every ancestor device of the install
 * disk against a fixed hardware-compatibility list that predates PCI
 * Express and only recognizes *PNP0A03 root bridges, and a string _CID
 * is not matched in its wildcard form there.  The emulated root bus is
 * conventional PCI, so PNP0A03 is also the accurate identifier.
 */
static ACPI_DSDT               mDsdt = {
    .Aml = {
        /* Generated from dsdt-pci-root.asl by build_firmware.sh. */
#include "ia64-fw-dsdt-pci-root.inc"
    },
};
static ACPI_SSDT               mSsdt = {
    .Aml = {
        /*
         * Generated from ssdt-platform-devices.asl by build_firmware.sh
         * (iasl -on -oi keeps every patchable value an AML BytePrefix
         * object).
         *
         * Scope (\_SB) contains CPU0..CPU7 with patchable CxEN _STA values.
         * Scope (\_SB.PCI0.ISA) -- the south bridge's LPC/ISA function --
         * carries P2EN and U2EN, UAR0 (PNP0501, COM1 3F8h IRQ 4), UAR1
         * (COM2 2F8h IRQ 3) gated on U2EN, PS2K and PS2M gated on P2EN,
         * which is where firmware for a board with an LPC bridge declares
         * them.
         */
#include "ia64-fw-ssdt-platform-devices.inc"
    },
};
/*
 * The zx1-profile AML: PCI0 nested inside the HP zx1 SBA IOC (HWP0001) so
 * Linux sba_iommu binds, and the SSDT re-scoped to \_SB.SBA0.PCI0.  Copied
 * over mDsdt.Aml / mSsdt.Aml at table build when fw_platform_is_zx1(); the flat
 * 460gx AML above stays the static default.
 */
static const UINT8 mDsdtZx1Aml[] = {
#include "ia64-fw-dsdt-pci-root-zx1.inc"
};
static const UINT8 mSsdtZx1Aml[] = {
#include "ia64-fw-ssdt-platform-devices-zx1.inc"
};
FW_STATIC_ASSERT(sizeof(mDsdtZx1Aml) <= sizeof(((ACPI_DSDT *)0)->Aml),
                 dsdt_zx1_fits);
FW_STATIC_ASSERT(sizeof(mSsdtZx1Aml) <= sizeof(((ACPI_SSDT *)0)->Aml),
                 ssdt_zx1_fits);
/*
 * The guest-visible AML length of the published DSDT/SSDT (header + active AML
 * body), set from the chipset profile at table build.  The header Length,
 * checksum and integrity selftest all use these rather than sizeof(ACPI_DSDT),
 * since the struct is sized to the larger variant.
 */
static UINT32 mAcpiDsdtLength;
static UINT32 mAcpiSsdtLength;
/*
 * The patchable SSDT bytes are byte-encoded Name objects (NameOp, 4-char
 * name, BytePrefix, value).  Locate them by name instead of by raw offset
 * so an AML edit cannot silently shift the patch targets.
 */
static const UINT8 mSsdtCpuEnabledNames[IA64_VPC_MAX_CPUS][4] = {
    { 'C', '0', 'E', 'N' },
    { 'C', '1', 'E', 'N' },
    { 'C', '2', 'E', 'N' },
    { 'C', '3', 'E', 'N' },
    { 'C', '4', 'E', 'N' },
    { 'C', '5', 'E', 'N' },
    { 'C', '6', 'E', 'N' },
    { 'C', '7', 'E', 'N' },
};
static const UINT8 mSsdtPs2EnabledName[4] = { 'P', '2', 'E', 'N' };
static const UINT8 mSsdtCom2EnabledName[4] = { 'U', '2', 'E', 'N' };
/*
 * The zx1 DSDT's display roots: LBA0 on the PCI/AGP riser, PCX4 on PCI-X,
 * PCX3 for slot 2; L0VG gives LBA0 the legacy VGA ranges.
 */
static const UINT8 mDsdtLba0EnabledName[4] = { 'L', '0', 'E', 'N' };
static const UINT8 mDsdtPcx4EnabledName[4] = { 'X', '4', 'E', 'N' };
static const UINT8 mDsdtPcx3EnabledName[4] = { 'X', '3', 'E', 'N' };
static const UINT8 mDsdtLba0VgaName[4] = { 'L', '0', 'V', 'G' };

static UINT8 *acpi_aml_named_byte(UINT8 *Aml, UINTN Size, const UINT8 Name[4])
{
    UINTN i;

    for (i = 0; i + 6U < Size; i++) {
        if (Aml[i] == 0x08U &&
            Aml[i + 1U] == Name[0] &&
            Aml[i + 2U] == Name[1] &&
            Aml[i + 3U] == Name[2] &&
            Aml[i + 4U] == Name[3] &&
            Aml[i + 5U] == 0x0aU) {
            return &Aml[i + 6U];
        }
    }
    return NULL;
}

static UINT8 *acpi_ssdt_named_byte(ACPI_SSDT *Ssdt, const UINT8 Name[4])
{
    return acpi_aml_named_byte(Ssdt->Aml, sizeof(Ssdt->Aml), Name);
}

/* Only the active AML: the buffer's tail can hold the other profile's. */
static UINT8 *acpi_dsdt_named_byte(ACPI_DSDT *Dsdt, const UINT8 Name[4])
{
    return acpi_aml_named_byte(Dsdt->Aml,
                               mAcpiDsdtLength - sizeof(ACPI_SDT_HEADER), Name);
}

static BOOLEAN acpi_ssdt_set_named_byte(ACPI_SSDT *Ssdt,
                                        const UINT8 Name[4], UINT8 Value)
{
    UINT8 *value = acpi_ssdt_named_byte(Ssdt, Name);

    if (value == NULL) {
        return 0;
    }
    *value = Value;
    return 1;
}

static BOOLEAN acpi_ssdt_named_byte_is(ACPI_SSDT *Ssdt,
                                       const UINT8 Name[4], UINT8 Value)
{
    const UINT8 *value = acpi_ssdt_named_byte(Ssdt, Name);

    return value != NULL && *value == Value;
}

static BOOLEAN acpi_dsdt_set_named_byte(ACPI_DSDT *Dsdt,
                                        const UINT8 Name[4], UINT8 Value)
{
    UINT8 *value = acpi_dsdt_named_byte(Dsdt, Name);

    if (value == NULL) {
        return 0;
    }
    *value = Value;
    return 1;
}

static BOOLEAN acpi_dsdt_named_byte_is(ACPI_DSDT *Dsdt,
                                       const UINT8 Name[4], UINT8 Value)
{
    const UINT8 *value = acpi_dsdt_named_byte(Dsdt, Name);

    return value != NULL && *value == Value;
}
static ACPI_MADT               mMadt;
static ACPI_SRAT               mSrat;
static ACPI_SLIT               mSlit;
static ACPI_HCDP               mHcdp;
static ACPI_DBGP               mDbgp;
static ACPI_SPCR               mSpcr;
static ACPI_CPEP               mCpep;
static ACPI_SPMI               mSpmi;
static ACPI_RSDP              *mAcpiRsdp;
static ACPI_XSDT              *mAcpiXsdt;
static ACPI_RSDT              *mAcpiRsdt;
static ACPI_FADT              *mAcpiFadt;
static ACPI_FACS              *mAcpiFacs;
static ACPI_DSDT              *mAcpiDsdt;
static ACPI_SSDT              *mAcpiSsdt;
static ACPI_MADT              *mAcpiMadt;
static ACPI_SRAT              *mAcpiSrat;
static ACPI_SLIT              *mAcpiSlit;
static ACPI_HCDP              *mAcpiHcdp;
static ACPI_DBGP              *mAcpiDbgp;
static ACPI_SPCR              *mAcpiSpcr;
static ACPI_CPEP              *mAcpiCpep;
static ACPI_SPMI              *mAcpiSpmi;
static UINTN                   mAcpiTableEnd;

static const UINT8 gEfiAcpi20TableGuid[16] = {
    0x71, 0xE8, 0x68, 0x88, 0xF1, 0xE4, 0xD3, 0x11,
    0xBC, 0x22, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81
};
static const UINT8 gEfiAcpi10TableGuid[16] = {
    0x30, 0x2d, 0x9d, 0xeb, 0x88, 0x2d, 0xd3, 0x11,
    0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d
};

static void init_sdt_header(ACPI_SDT_HEADER *hdr, UINT32 sig, UINT32 len)
{
    UINTN i;
    hdr->Signature = sig;
    hdr->Length = len;
    hdr->Revision = 1;
    hdr->Checksum = 0;
    /*
     * IA-64 Linux acpi_get_sysname() selects the platform machvec from the
     * XSDT OEM ID: it wants the hpzx1 machvec (which registers sba_iommu and
     * routes DMA through the IOC) versus the generic "dig" machvec (swiotlb
     * only, no IOMMU).  It compares the 6-byte OEM ID for an *exact* "HP"
     * (strcmp), so the field must be NUL-padded "HP\0\0\0\0" -- a space-padded
     * "HP    " does NOT match and the guest falls back to "dig".  The 460gx
     * profile keeps QEMU.
     */
    {
        static const UINT8 oem_hp[6] = { 'H', 'P', 0, 0, 0, 0 };
        static const UINT8 oem_qemu[6] = { 'Q', 'E', 'M', 'U', ' ', ' ' };
        const UINT8 *oem = fw_platform_is_zx1() ? oem_hp : oem_qemu;

        for (i = 0; i < 6; i++) {
            hdr->OemId[i] = oem[i];
        }
    }
    for (i = 0; i < 8; i++) {
        hdr->OemTableId[i] = "IA64VMSR"[i];
    }
    hdr->OemRevision = 1;
    hdr->CreatorId = EFI_SIGNATURE_32('Q', 'E', 'M', 'U');
    hdr->CreatorRevision = 1;
}

static ACPI_GENERIC_ADDRESS acpi_gas(UINT8 space_id, UINT8 width,
                                     UINT64 address)
{
    ACPI_GENERIC_ADDRESS gas;

    gas.SpaceId = space_id;
    gas.BitWidth = width;
    gas.BitOffset = 0;
    gas.Reserved = 0;
    gas.AddressLow = (UINT32)address;
    gas.AddressHigh = (UINT32)(address >> 32);
    return gas;
}

static ACPI_GENERIC_ADDRESS acpi_system_memory_gas(UINT8 width, UINT64 address)
{
    return acpi_gas(ACPI_GAS_SYSTEM_MEMORY, width, address);
}

static ACPI_GENERIC_ADDRESS acpi_system_io_gas(UINT8 width, UINT64 address)
{
    return acpi_gas(ACPI_GAS_SYSTEM_IO, width, address);
}

static UINT64 acpi_gas_address(const ACPI_GENERIC_ADDRESS *gas)
{
    return ((UINT64)gas->AddressHigh << 32) | gas->AddressLow;
}

static BOOLEAN acpi_gas_matches(const ACPI_GENERIC_ADDRESS *gas,
                                UINT8 space_id, UINT8 width, UINT64 address)
{
    return gas->SpaceId == space_id &&
           gas->BitWidth == width &&
           gas->BitOffset == 0 &&
           gas->Reserved == 0 &&
           acpi_gas_address(gas) == address;
}

/*
 * The PM block as the FADT names it.  On zx1 it is the PDH's, named in the
 * extended fields only, as SystemMemory, with GPE0 and GPE1 after it, as the
 * vendor FADT does; on the 460GX the IFB's I/O block, in both forms.
 */
typedef struct {
    UINT8 Space;
    UINT64 Pm1aEvt;
    UINT64 Pm1aCnt;
    UINT64 PmTmr;
    UINT64 Gpe0;
    UINT64 Gpe1;
    UINT8 Gpe0Length;
    UINT8 Gpe1Length;
    UINT8 Gpe1Base;
    UINT8 GpeWidth;
} FW_ACPI_PM_LAYOUT;

static FW_ACPI_PM_LAYOUT acpi_pm_layout(void)
{
    FW_ACPI_PM_LAYOUT l;

    if (fw_platform_is_zx1()) {
        l.Space = ACPI_GAS_SYSTEM_MEMORY;
        l.Pm1aEvt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_EVT;
        l.Pm1aCnt = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_CNT;
        l.PmTmr = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM_TMR;
        l.Gpe0 = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_GPE0;
        l.Gpe1 = IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_GPE1;
        l.Gpe0Length = IA64_PDH_ACPI_GPE_BLOCK_LEN;
        l.Gpe1Length = IA64_PDH_ACPI_GPE_BLOCK_LEN;
        l.Gpe1Base = IA64_PDH_ACPI_GPE1_BASE;
        l.GpeWidth = 16;
    } else {
        UINT64 pm = fw_acpi_pm_io_base();

        l.Space = ACPI_GAS_SYSTEM_IO;
        l.Pm1aEvt = pm + ACPI_PM1_EVT_OFFSET;
        l.Pm1aCnt = pm + ACPI_PM1_CNT_OFFSET;
        l.PmTmr = pm + ACPI_PM_TMR_OFFSET;
        l.Gpe0 = pm + IA64_460GX_ACPI_GPE0_OFFSET;
        l.Gpe1 = 0;
        l.Gpe0Length = IA64_460GX_ACPI_GPE0_LENGTH;
        l.Gpe1Length = 0;
        l.Gpe1Base = 0;
        l.GpeWidth = 32;
    }
    return l;
}

/* The FADT's 32-bit block fields hold I/O ports only. */
static UINT32 acpi_pm_legacy_block(const FW_ACPI_PM_LAYOUT *L, UINT64 Address)
{
    return L->Space == ACPI_GAS_SYSTEM_IO ? (UINT32)Address : 0U;
}

static ACPI_GENERIC_ADDRESS acpi_pm_gas(const FW_ACPI_PM_LAYOUT *L,
                                        UINT8 Width, UINT8 Length,
                                        UINT64 Address)
{
    return Length != 0 ? acpi_gas(L->Space, Width, Address) :
                         acpi_system_memory_gas(0, 0);
}

static void acpi_srat_init_memory_affinity(
    ACPI_SRAT_MEMORY_AFFINITY *Memory, UINT64 Base, UINT64 End,
    BOOLEAN Enabled)
{
    UINT64 length = End > Base ? End - Base : 0;

    fw_set_mem(Memory, sizeof(*Memory), 0);
    Memory->Type = 1;
    Memory->Length = sizeof(*Memory);
    Memory->ProximityDomain = 0;
    Memory->BaseAddrLow = (UINT32)Base;
    Memory->BaseAddrHigh = (UINT32)(Base >> 32);
    Memory->LengthLow = (UINT32)length;
    Memory->LengthHigh = (UINT32)(length >> 32);
    Memory->Flags = Enabled && length != 0 ? 1 : 0;
}

static UINT64 acpi_srat_memory_base(
    const ACPI_SRAT_MEMORY_AFFINITY *Memory)
{
    return (UINT64)Memory->BaseAddrLow |
           ((UINT64)Memory->BaseAddrHigh << 32);
}

static UINT64 acpi_srat_memory_length(
    const ACPI_SRAT_MEMORY_AFFINITY *Memory)
{
    return (UINT64)Memory->LengthLow |
           ((UINT64)Memory->LengthHigh << 32);
}

static UINTN acpi_align_up(UINTN value, UINTN align)
{
    return (value + align - 1U) & ~(align - 1U);
}

static void acpi_use_static_tables(void)
{
    UINTN end;

    mAcpiRsdp = &mRsdp;
    mAcpiXsdt = &mXsdt;
    mAcpiRsdt = &mRsdt;
    mAcpiFadt = &mFadt;
    mAcpiFacs = &mFacs;
    mAcpiDsdt = &mDsdt;
    mAcpiSsdt = &mSsdt;
    mAcpiMadt = &mMadt;
    mAcpiSrat = &mSrat;
    mAcpiSlit = &mSlit;
    mAcpiHcdp = &mHcdp;
    mAcpiDbgp = &mDbgp;
    mAcpiSpcr = &mSpcr;
    mAcpiCpep = &mCpep;
    mAcpiSpmi = &mSpmi;

    end = (UINTN)&mRsdp + sizeof(mRsdp);
    if ((UINTN)&mFacs + sizeof(mFacs) > end) {
        end = (UINTN)&mFacs + sizeof(mFacs);
    }
    if ((UINTN)&mDsdt + sizeof(mDsdt) > end) {
        end = (UINTN)&mDsdt + sizeof(mDsdt);
    }
    if ((UINTN)&mSsdt + sizeof(mSsdt) > end) {
        end = (UINTN)&mSsdt + sizeof(mSsdt);
    }
    if ((UINTN)&mFadt + sizeof(mFadt) > end) {
        end = (UINTN)&mFadt + sizeof(mFadt);
    }
    if ((UINTN)&mXsdt + sizeof(mXsdt) > end) {
        end = (UINTN)&mXsdt + sizeof(mXsdt);
    }
    if ((UINTN)&mRsdt + sizeof(mRsdt) > end) {
        end = (UINTN)&mRsdt + sizeof(mRsdt);
    }
    if ((UINTN)&mMadt + sizeof(mMadt) > end) {
        end = (UINTN)&mMadt + sizeof(mMadt);
    }
    if ((UINTN)&mSrat + sizeof(mSrat) > end) {
        end = (UINTN)&mSrat + sizeof(mSrat);
    }
    if ((UINTN)&mSlit + sizeof(mSlit) > end) {
        end = (UINTN)&mSlit + sizeof(mSlit);
    }
    if ((UINTN)&mHcdp + sizeof(mHcdp) > end) {
        end = (UINTN)&mHcdp + sizeof(mHcdp);
    }
    if ((UINTN)&mSpcr + sizeof(mSpcr) > end) {
        end = (UINTN)&mSpcr + sizeof(mSpcr);
    }
    if ((UINTN)&mDbgp + sizeof(mDbgp) > end) {
        end = (UINTN)&mDbgp + sizeof(mDbgp);
    }
    if ((UINTN)&mCpep + sizeof(mCpep) > end) {
        end = (UINTN)&mCpep + sizeof(mCpep);
    }
    if ((UINTN)&mSpmi + sizeof(mSpmi) > end) {
        end = (UINTN)&mSpmi + sizeof(mSpmi);
    }
    mAcpiTableEnd = end;
}

/*
 * The MADT's room in the reclaim area: the I/O SAPICs the board can have
 * and an SCI override.  The 460GX board has one I/O SAPIC, so its tables
 * stay where they were before zx1 published its ioas.
 */
static UINTN acpi_madt_capacity(void)
{
    return __builtin_offsetof(ACPI_MADT, Entries) +
           (fw_platform_is_zx1() ? FW_MADT_MAX_IOSAPICS : 1U) *
               sizeof(ACPI_MADT_IOSAPIC) +
           sizeof(ACPI_MADT_ISO);
}

static UINT32 acpi_madt_append(UINT32 Length, const VOID *Entry, UINTN Size)
{
    fw_copy_mem((UINT8 *)&mMadt + Length, Entry, Size);
    return Length + (UINT32)Size;
}

static UINT32 acpi_madt_add_iosapic(UINT32 Length, UINT8 Id, UINT32 GsiBase,
                                   UINT64 Address)
{
    ACPI_MADT_IOSAPIC entry;

    entry.Type = 6;
    entry.Length = sizeof(entry);
    entry.Id = Id;
    entry.Reserved = 0;
    entry.GsiBase = GsiBase;
    entry.Address = Address;
    return acpi_madt_append(Length, &entry, sizeof(entry));
}

/*
 * The I/O SAPIC at FEC0_0000, where there is one, takes the ISA range.  On
 * zx1 every ioa's I/O SAPIC follows with the global-interrupt base after the
 * inputs of the ioas on lower ropes, as the HP firmware sizes them (rx2600
 * capture 2026-10-03, ACPI-7), and the SCI is input 9 of rope 1's.  The
 * zx1 stand-in takes an id that no rope uses.  Returns the length with the
 * entries.
 */
static UINT32 acpi_madt_add_iosapics(UINT32 Length, UINT32 *Sci)
{
    UINT32 base = IA64_ZX1_IOA_GSI_FIRST;
    UINTN rope;

    *Sci = ACPI_SCI_IRQ;
    if (fw_platform_isa_iosapic_present()) {
        Length = acpi_madt_add_iosapic(
            Length, fw_platform_is_zx1() ? (UINT8)IA64_ZX1_ROPES : 0, 0,
            IOSAPIC_BASE);
    }
    for (rope = 0; rope < IA64_ZX1_ROPES; rope++) {
        UINT32 inputs = 0;
        UINT64 address = fw_platform_zx1_ioa_iosapic(rope, &inputs);

        if (address == 0) {
            continue;
        }
        Length = acpi_madt_add_iosapic(Length, (UINT8)rope, base, address);
        if (rope == 1U) {
            *Sci = base + IA64_ZX1_ROPE1_SCI_INPUT;
        }
        base += inputs;
    }
    return Length;
}

static BOOLEAN acpi_assign_reclaim_tables(void)
{
    UINTN cursor = ACPI_RECLAIM_BASE;

    mAcpiFacs = (ACPI_FACS *)acpi_align_up(cursor, 64);
    cursor = (UINTN)mAcpiFacs + sizeof(*mAcpiFacs);
    if (cursor > ACPI_RECLAIM_TABLE_BASE) {
        acpi_use_static_tables();
        return 0;
    }

    /*
     * FACS is writable firmware/OS handshake state and must survive ACPI
     * S1-S3.  Give it a dedicated IA-64-sized EfiACPIMemoryNVS descriptor;
     * all reclaimable boot-time ACPI tables start at the next 8 KiB boundary.
     */
    cursor = ACPI_RECLAIM_TABLE_BASE;
    mAcpiRsdp = (ACPI_RSDP *)acpi_align_up(cursor, 16);
    cursor = (UINTN)mAcpiRsdp + sizeof(*mAcpiRsdp);
    mAcpiDsdt = (ACPI_DSDT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiDsdt + sizeof(*mAcpiDsdt);
    mAcpiSsdt = (ACPI_SSDT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiSsdt + sizeof(*mAcpiSsdt);
    mAcpiFadt = (ACPI_FADT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiFadt + sizeof(*mAcpiFadt);
    mAcpiXsdt = (ACPI_XSDT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiXsdt + sizeof(*mAcpiXsdt);
    mAcpiRsdt = (ACPI_RSDT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiRsdt + sizeof(*mAcpiRsdt);
    mAcpiMadt = (ACPI_MADT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiMadt + acpi_madt_capacity();
    mAcpiSrat = (ACPI_SRAT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiSrat + sizeof(*mAcpiSrat);
    mAcpiSlit = (ACPI_SLIT *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiSlit + sizeof(*mAcpiSlit);
    mAcpiHcdp = (ACPI_HCDP *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiHcdp + sizeof(*mAcpiHcdp);
    mAcpiDbgp = (ACPI_DBGP *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiDbgp + sizeof(*mAcpiDbgp);
    mAcpiSpcr = (ACPI_SPCR *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiSpcr + sizeof(*mAcpiSpcr);
    mAcpiCpep = (ACPI_CPEP *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiCpep + sizeof(*mAcpiCpep);
    mAcpiSpmi = (ACPI_SPMI *)acpi_align_up(cursor, 8);
    cursor = (UINTN)mAcpiSpmi + sizeof(*mAcpiSpmi);
    mAcpiTableEnd = cursor;

    if (mAcpiTableEnd < ACPI_RECLAIM_BASE ||
        mAcpiTableEnd > ACPI_RECLAIM_END) {
        acpi_use_static_tables();
        return 0;
    }
    return 1;
}

/* The rx2600's XSDT has no SRAT or SLIT (capture ACPI-2, ACPI-8). */
static BOOLEAN acpi_numa_tables_published(void)
{
    return fw_platform_is_460gx();
}

/*
 * The rx2600's XSDT names a CPEP and an SPMI (capture ACPI-2); the i2000's
 * names neither.  Only zx1 has the PDH BMC.
 */
static BOOLEAN acpi_rx2600_tables_published(void)
{
    return fw_platform_is_zx1();
}

static void acpi_publish_reclaim_tables(void)
{
    fw_copy_mem(mAcpiRsdp, &mRsdp, sizeof(mRsdp));
    fw_copy_mem(mAcpiFacs, &mFacs, sizeof(mFacs));
    fw_copy_mem(mAcpiDsdt, &mDsdt, sizeof(mDsdt));
    fw_copy_mem(mAcpiSsdt, &mSsdt, sizeof(mSsdt));
    fw_copy_mem(mAcpiFadt, &mFadt, sizeof(mFadt));
    fw_copy_mem(mAcpiXsdt, &mXsdt, sizeof(mXsdt));
    fw_copy_mem(mAcpiRsdt, &mRsdt, sizeof(mRsdt));
    fw_copy_mem(mAcpiMadt, &mMadt, acpi_madt_capacity());
    if (acpi_numa_tables_published()) {
        fw_copy_mem(mAcpiSrat, &mSrat, sizeof(mSrat));
        fw_copy_mem(mAcpiSlit, &mSlit, sizeof(mSlit));
    }
    fw_copy_mem(mAcpiHcdp, &mHcdp, sizeof(mHcdp));
    fw_copy_mem(mAcpiDbgp, &mDbgp, sizeof(mDbgp));
    fw_copy_mem(mAcpiSpcr, &mSpcr, sizeof(mSpcr));
    if (acpi_rx2600_tables_published()) {
        fw_copy_mem(mAcpiCpep, &mCpep, sizeof(mCpep));
        fw_copy_mem(mAcpiSpmi, &mSpmi, sizeof(mSpmi));
    }
}

static BOOLEAN acpi_published_range_valid(const VOID *Table, UINTN Size,
                                          UINTN Align)
{
    UINTN addr = (UINTN)Table;
    UINTN end = addr + Size;

    return Table != NULL &&
           Align != 0 &&
           (addr & (Align - 1U)) == 0 &&
           end >= addr &&
           addr >= ACPI_RECLAIM_BASE &&
           end <= ACPI_RECLAIM_END &&
           end <= mAcpiTableEnd;
}

/*
 * SAL 245359-001 3.2.7.2: the memory descriptors "cover the entire system
 * address space" (optional for IA-64 OSes since 245359-007 Table 3-4 note b).
 * The i2000's SAL 3.0 publishes such a map: RAM split by usage, the MMIO
 * gaps, the IPI block, the firmware address space and the I/O port space up
 * to the 44-bit limit (its SST at POST end, 2026-12-04).  AIX 5L for IA-64
 * sizes memory from the REGULAR descriptors and takes the processor
 * interrupt block and port window from the IPI and I/O port descriptors.
 * Ours reads the initial EFI map back through Table 3-6.  The zx1 firmware's
 * map is not known, so that profile keeps only the four the HAL needs.
 */
static UINT64 mSalExcluded[2][2];
static const UINT64 mSalBoundaries[] = {
    VGA_LEGACY_FB_BASE, VGA_LEGACY_FB_BASE + VGA_LEGACY_FB_SIZE,
    0xE0000ULL, 0x100000ULL,
    FW_LOCAL_SAPIC_BASE, FW_LOCAL_SAPIC_BASE + FW_LOCAL_SAPIC_SIZE,
    FW_FIRMWARE_ADDRESS_SPACE_BASE, FW_FIRMWARE_ADDRESS_SPACE_END,
};

static BOOLEAN sal_append_platform_descriptor(UINT8 Type, UINT8 Usage,
                                              UINT64 Start, UINT64 End,
                                              UINT64 EfiAttribute,
                                              BOOLEAN Uncached)
{
    IA64_SAL_MEMORY_DESCRIPTOR *md;
    UINT8 supported = 0;
    UINT8 current = Uncached ? SAL_MEM_ATTR_UC : SAL_MEM_ATTR_WB;
    UINT8 need_va = (EfiAttribute & EFI_MEMORY_RUNTIME) != 0;
    UINTN i;

    if (End <= Start) {
        return 1;
    }
    supported |= (EfiAttribute & EFI_MEMORY_WB) ? SAL_MEM_SUPPORTS_WB : 0;
    supported |= (EfiAttribute & EFI_MEMORY_UC) ? SAL_MEM_SUPPORTS_UC : 0;
    supported |= (EfiAttribute & EFI_MEMORY_UCE) ? SAL_MEM_SUPPORTS_UCE : 0;
    supported |= (EfiAttribute & EFI_MEMORY_WC) ? SAL_MEM_SUPPORTS_WC : 0;
    if (mSalPlatformDescriptorCount != 0) {
        md = &mSalPlatformDescriptors[mSalPlatformDescriptorCount - 1];
        if (md->MemoryType == Type && md->MemoryUsage == Usage &&
            md->CurrentAttribute == current &&
            md->SupportedAttributes == supported &&
            md->NeedVaReg == need_va &&
            md->PhysicalAddress + ((UINT64)md->Length << 12) == Start &&
            ((End - md->PhysicalAddress) >> 12) <= 0xFFFFFFFFULL) {
            md->Length = (UINT32)((End - md->PhysicalAddress) >> 12);
            return 1;
        }
    }
    if (mSalPlatformDescriptorCount == SAL_PLATFORM_DESCRIPTORS_MAX ||
        ((End - Start) >> 12) > 0xFFFFFFFFULL) {
        return 0;
    }
    md = &mSalPlatformDescriptors[mSalPlatformDescriptorCount++];
    md->Type = 1;
    md->NeedVaReg = need_va;
    md->CurrentAttribute = current;
    md->PageAccessRights = 3;
    md->SupportedAttributes = supported;
    md->Reserved0 = 0;
    md->MemoryType = Type;
    md->MemoryUsage = Usage;
    md->PhysicalAddress = Start;
    md->Length = (UINT32)((End - Start) >> 12);
    for (i = 0; i < sizeof(md->Reserved1); i++) {
        md->Reserved1[i] = 0;
    }
    for (i = 0; i < sizeof(md->OemReserved); i++) {
        md->OemReserved[i] = 0;
    }
    return 1;
}

static BOOLEAN sal_append_efi_range(const EFI_MEMORY_DESCRIPTOR *Desc,
                                    UINT64 Start, UINT64 End)
{
    UINT8 type = SAL_MEM_TYPE_REGULAR;
    UINT8 usage = SAL_MEM_USAGE_UNSPECIFIED;
    BOOLEAN uncached = 0;
    UINTN i;

    if (End <= Start) {
        return 1;
    }
    /*
     * The EFI map merges neighbours of one type, so split where the SAL
     * type or usage changes: the SAL Table 2-3 areas (E0000h-FFFFFh is the
     * system BIOS) and the IPI block next to the firmware address space.
     */
    for (i = 0; i < FW_ARRAY_SIZE(mSalBoundaries); i++) {
        UINT64 b = mSalBoundaries[i];

        if (Start < b && End > b) {
            return sal_append_efi_range(Desc, Start, b) &&
                   sal_append_efi_range(Desc, b, End);
        }
    }
    for (i = 0; i < 2; i++) {
        UINT64 xs = mSalExcluded[i][0];
        UINT64 xe = mSalExcluded[i][1];

        if (Start < xe && End > xs) {
            return sal_append_efi_range(Desc, Start, xs < End ? xs : End) &&
                   sal_append_efi_range(Desc, xe > Start ? xe : Start, End);
        }
    }

    switch (Desc->Type) {
    case EfiConventionalMemory:
    case EfiLoaderCode:
    case EfiLoaderData:
        break;
    case EfiBootServicesCode:
        usage = SAL_MEM_USAGE_BS_CODE;
        break;
    case EfiBootServicesData:
        usage = SAL_MEM_USAGE_BS_DATA;
        break;
    case EfiRuntimeServicesCode:
        usage = SAL_MEM_USAGE_SAL_CODE;
        break;
    case EfiRuntimeServicesData:
        usage = SAL_MEM_USAGE_SAL_DATA;
        break;
    case EfiPalCode:
        usage = SAL_MEM_USAGE_PAL_CODE;
        break;
    case EfiACPIReclaimMemory:
        usage = SAL_MEM_USAGE_ACPI_RECLAIM;
        break;
    case EfiACPIMemoryNVS:
        usage = SAL_MEM_USAGE_ACPI_NVS;
        break;
    case EfiUnusableMemory:
        type = SAL_MEM_TYPE_BAD;
        break;
    case EfiMemoryMappedIOPortSpace:
        type = SAL_MEM_TYPE_IO_PORT_SPACE;
        uncached = 1;
        break;
    case EfiMemoryMappedIO:
        uncached = 1;
        if (Start >= VGA_LEGACY_FB_BASE &&
            Start < VGA_LEGACY_FB_BASE + VGA_LEGACY_FB_SIZE) {
            type = SAL_MEM_TYPE_MMIO;
            usage = SAL_MEM_USAGE_VIDEO;
        } else if (Start >= FW_LOCAL_SAPIC_BASE &&
                   Start < FW_LOCAL_SAPIC_BASE + FW_LOCAL_SAPIC_SIZE) {
            type = SAL_MEM_TYPE_IPI_BLOCK;
        } else if (Start >= FW_FIRMWARE_ADDRESS_SPACE_BASE &&
                   Start < FW_FIRMWARE_ADDRESS_SPACE_END) {
            type = SAL_MEM_TYPE_FIRMWARE_CODE;
        } else if (Start < mGuestLowRamEnd) {
            /* The uncached min-state areas in the CPU-assist RAM. */
            usage = SAL_MEM_USAGE_SAL_DATA;
        } else {
            type = SAL_MEM_TYPE_MMIO;
        }
        break;
    case EfiReservedMemoryType:
    default:
        if (Start < VGA_LEGACY_FB_BASE) {
            /* The IA-32 IVT and BDA are Boot Services Data (3.2.7.2). */
            usage = SAL_MEM_USAGE_BS_DATA;
        } else if (Start < 0xE0000ULL) {
            usage = SAL_MEM_USAGE_IA32_OPTION_ROM;
        } else if (Start < 0x100000ULL) {
            usage = SAL_MEM_USAGE_IA32_SYSTEM_ROM;
        } else {
            usage = SAL_MEM_USAGE_FW_RESERVED;
        }
        break;
    }
    return sal_append_platform_descriptor(type, usage, Start, End,
                                          Desc->Attribute, uncached);
}

/* Excluded: the ranges the HAL's four descriptors describe. */
static void sal_build_platform_descriptors(UINT64 Exclude0Start,
                                           UINT64 Exclude0End,
                                           UINT64 Exclude1Start,
                                           UINT64 Exclude1End)
{
    UINT64 cursor = 0;
    UINTN i;

    mSalPlatformDescriptorCount = 0;
    mSalPlatformDescriptorsValid = !fw_platform_is_460gx();
    if (mSalPlatformDescriptorsValid) {
        return;
    }
    mSalExcluded[0][0] = Exclude0Start;
    mSalExcluded[0][1] = Exclude0End;
    mSalExcluded[1][0] = Exclude1Start;
    mSalExcluded[1][1] = Exclude1End;
    for (i = 0; i < mMemoryMapEntries; i++) {
        const EFI_MEMORY_DESCRIPTOR *desc = &mMemoryMap[i];
        UINT64 start = desc->PhysicalStart;
        UINT64 end = start + (desc->NumberOfPages << 12);

        if (start < cursor ||
            !sal_append_platform_descriptor(SAL_MEM_TYPE_MMIO,
                                            SAL_MEM_USAGE_UNSPECIFIED, cursor,
                                            start, EFI_MEMORY_UC, 1) ||
            !sal_append_efi_range(desc, start, end)) {
            mSalPlatformDescriptorCount = 0;
            return;
        }
        cursor = end;
    }
    if (cursor > LEGACY_IO_SPARSE_LIMIT ||
        !sal_append_platform_descriptor(SAL_MEM_TYPE_MMIO,
                                        SAL_MEM_USAGE_UNSPECIFIED, cursor,
                                        LEGACY_IO_SPARSE_LIMIT, EFI_MEMORY_UC,
                                        1)) {
        mSalPlatformDescriptorCount = 0;
        return;
    }
    mSalPlatformDescriptorsValid = 1;
}

/*
 * The template's four type-1 entries are for the XP 2600 HAL (69d5e7f8), a
 * 460gx guest.  The 2003 loader takes PAL from the EfiPalCode descriptor
 * (WSRV03 base/boot/efi/ia64/memdesc.c:491-504) and the HAL from the loader
 * block (base/hals/halia64/ia64/i64efi.c:479-482), and the rx2600's SST has
 * entries of types 0, 2, 3 and 5 only (capture SAL-4).
 */
static UINTN sal_template_descriptor_count(void)
{
    return fw_platform_is_460gx() ? 4U : 0U;
}

/* Bytes of the template's type-1 entries that the published SST leaves out. */
static UINTN sal_dropped_descriptor_bytes(void)
{
    return (4U - sal_template_descriptor_count()) *
           sizeof(IA64_SAL_MEMORY_DESCRIPTOR);
}

static void sal_publish_system_table(void)
{
    const UINT8 *template = (const UINT8 *)&mSalSystemTable;
    IA64_SAL_SYSTEM_TABLE *sst = (IA64_SAL_SYSTEM_TABLE *)mSalSystemTableImage;
    UINTN head = __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, MemoryDescriptors);
    UINTN extra = mSalPlatformDescriptorCount *
                  sizeof(IA64_SAL_MEMORY_DESCRIPTOR);
    UINTN dropped = sal_dropped_descriptor_bytes();

    fw_copy_mem(mSalSystemTableImage, template, head);
    fw_copy_mem(mSalSystemTableImage + head, mSalPlatformDescriptors, extra);
    fw_copy_mem(mSalSystemTableImage + head + extra, template + head + dropped,
                sizeof(mSalSystemTable) - head - dropped);
    sst->Length = (UINT32)(sizeof(mSalSystemTable) + extra - dropped);
    sst->EntryCount = (UINT16)(mSalSystemTable.EntryCount +
                               mSalPlatformDescriptorCount -
                               (4U - sal_template_descriptor_count()));
    sst->Checksum = 0;
    sst->Checksum = table_checksum8(mSalSystemTableImage, sst->Length);
}

static BOOLEAN sal_system_table_image_valid(void)
{
    const IA64_SAL_SYSTEM_TABLE *sst =
        (const IA64_SAL_SYSTEM_TABLE *)mSalSystemTableImage;
    const UINT8 *template = (const UINT8 *)&mSalSystemTable;
    UINTN head = __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, MemoryDescriptors);
    UINTN extra = mSalPlatformDescriptorCount *
                  sizeof(IA64_SAL_MEMORY_DESCRIPTOR);
    UINTN dropped = sal_dropped_descriptor_bytes();
    UINT64 end = 0;
    UINTN i;

    if (!mSalPlatformDescriptorsValid ||
        sst->Length != sizeof(mSalSystemTable) + extra - dropped ||
        sst->EntryCount !=
            mSalSystemTable.EntryCount + mSalPlatformDescriptorCount -
                (4U - sal_template_descriptor_count()) ||
        table_checksum8(mSalSystemTableImage, sst->Length) != 0) {
        return 0;
    }
    for (i = 0; i < head; i++) {
        if (i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, Length) &&
            i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, Length) + 1 &&
            i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, Length) + 2 &&
            i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, Length) + 3 &&
            i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, EntryCount) &&
            i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, EntryCount) + 1 &&
            i != __builtin_offsetof(IA64_SAL_SYSTEM_TABLE, Checksum) &&
            mSalSystemTableImage[i] != template[i]) {
            return 0;
        }
    }
    for (i = head + dropped; i < sizeof(mSalSystemTable); i++) {
        if (mSalSystemTableImage[i + extra - dropped] != template[i]) {
            return 0;
        }
    }
    for (i = 0; i < mSalPlatformDescriptorCount; i++) {
        const IA64_SAL_MEMORY_DESCRIPTOR *md = &mSalPlatformDescriptors[i];

        if (md->Type != 1 || md->Length == 0 ||
            md->PhysicalAddress < end ||
            (i == 0 && md->PhysicalAddress != 0)) {
            return 0;
        }
        end = md->PhysicalAddress + ((UINT64)md->Length << 12);
    }
    return mSalPlatformDescriptorCount == 0 || end == LEGACY_IO_SPARSE_LIMIT;
}

static void efi_init_sal_system_table(void)
{
    UINTN i;

    mSalSystemTable.Signature = EFI_SIGNATURE_32('S', 'S', 'T', '_');
    mSalSystemTable.Length = sizeof(mSalSystemTable);
    mSalSystemTable.Revision = fw_sal_revision();
    mSalSystemTable.EntryCount = 8;
    mSalSystemTable.Checksum = 0;
    for (i = 0; i < sizeof(mSalSystemTable.Reserved0); i++) {
        mSalSystemTable.Reserved0[i] = 0;
    }
    mSalSystemTable.SalAVersion = 0x0100;
    mSalSystemTable.SalBVersion = 0x0100;
    /*
     * Reference-platform identity per personality (a5f80b2): the SDV /
     * i2000 for the 460GX profile, the SR870BH2 for the E8870 profile, and
     * on zx1 the rx2600's "HP" with no product (capture SAL-3).
     */
    {
        BOOLEAN is_zx1 = fw_platform_is_zx1();
        const char *oem = is_zx1 ? "HP" : "Intel Corp.";
        const char *product = is_zx1                ? "" :
                              fw_platform_is_460gx() ? "SDV460GX"
                                                     : "SR870BH2";

        for (i = 0; i < sizeof(mSalSystemTable.OemId); i++) {
            mSalSystemTable.OemId[i] = oem[i] != 0 ? (UINT8)oem[i] : 0;
            if (oem[i] == 0) {
                break;
            }
        }
        for (; i < sizeof(mSalSystemTable.OemId); i++) {
            mSalSystemTable.OemId[i] = 0;
        }
        for (i = 0; i < sizeof(mSalSystemTable.ProductId); i++) {
            mSalSystemTable.ProductId[i] =
                product[i] != 0 ? (UINT8)product[i] : 0;
            if (product[i] == 0) {
                break;
            }
        }
        for (; i < sizeof(mSalSystemTable.ProductId); i++) {
            mSalSystemTable.ProductId[i] = 0;
        }
    }
    for (i = 0; i < sizeof(mSalSystemTable.Reserved1); i++) {
        mSalSystemTable.Reserved1[i] = 0;
    }
    mSalSystemTable.Entrypoint.Type = 0;
    for (i = 0; i < sizeof(mSalSystemTable.Entrypoint.Reserved0); i++) {
        mSalSystemTable.Entrypoint.Reserved0[i] = 0;
    }
    /* PAL_PROC is PAL's copy of itself in the image's first page. */
    mSalSystemTable.Entrypoint.PalProc = mFwPalProc;
    /*
     * SAL_PROC points at the mode-agnostic runtime stub (entry.S): the
     * machine re-enters the C dispatcher physically so the OS may call
     * SAL_PROC in virtual mode (SAL spec 3.1) even though the firmware
     * itself is linked at fixed physical addresses.  The handshake block
     * next to the stub carries the C entry, GP and a firmware-owned
     * physical stack/backing store for that re-entry.
     */
    mSalSystemTable.Entrypoint.SalProc = (UINTN)sal_runtime_entry;
    mSalSystemTable.Entrypoint.SalGp = fw_current_gp();
    mFwSalInit.PalProc = mSalSystemTable.Entrypoint.PalProc;
    mFwSalInit.SalProc = mSalSystemTable.Entrypoint.SalProc;
    mFwSalInit.SalGp = mSalSystemTable.Entrypoint.SalGp;
    for (i = 0; i < sizeof(mSalSystemTable.Entrypoint.Reserved1); i++) {
        mSalSystemTable.Entrypoint.Reserved1[i] = 0;
    }
    {
        volatile UINT64 *block = (volatile UINT64 *)(UINTN)sal_dispatch_block;

        block[0] = fw_sal_proc_function_entry();
        block[1] = fw_current_gp();
        block[2] = FW_SAL_PHYS_STACK_TOP;
        block[3] = FW_SAL_PHYS_BSTORE_BASE;
    }
    {
        IA64_SAL_MEMORY_DESCRIPTOR *md = mSalSystemTable.MemoryDescriptors;
        UINTN image_base = (UINTN)__fw_image_start;
        UINTN data_start = (UINTN)&__runtime_data_start;
        UINTN image_end = ((UINTN)&_end + 0xFFFULL) & ~0xFFFULL;
        UINTN n;

        for (n = 0; n < 4; n++) {
            md[n].Type = 1;
            md[n].NeedVaReg = 0;
            md[n].CurrentAttribute = 0;
            md[n].PageAccessRights = 0;
            md[n].SupportedAttributes = 0;
            md[n].Reserved0 = 0;
            for (i = 0; i < sizeof(md[n].Reserved1); i++) {
                md[n].Reserved1[i] = 0;
            }
            for (i = 0; i < sizeof(md[n].OemReserved); i++) {
                md[n].OemReserved[i] = 0;
            }
        }
        /* PAL code: the buffer PAL_COPY_PAL filled. */
        md[0].MemoryType = SAL_MEM_TYPE_REGULAR;
        md[0].MemoryUsage = SAL_MEM_USAGE_PAL_CODE;
        md[0].PhysicalAddress = (UINTN)fw_pal_buffer;
        md[0].Length = IA64_FW_PAL_BUFFER_SIZE >> 12;
        /* SAL code: the page holding the SAL_PROC runtime stubs. */
        md[1].MemoryType = SAL_MEM_TYPE_REGULAR;
        md[1].MemoryUsage = SAL_MEM_USAGE_SAL_CODE;
        md[1].PhysicalAddress = (UINTN)sal_runtime_entry & ~0xFFFULL;
        md[1].Length = 1;
        /* SAL data: the firmware's runtime data (SST, SAL state). */
        md[2].MemoryType = SAL_MEM_TYPE_REGULAR;
        md[2].MemoryUsage = SAL_MEM_USAGE_SAL_DATA;
        md[2].PhysicalAddress = data_start;
        md[2].Length = (UINT32)((image_end - data_start) >> 12);
        /* Firmware ROM space (SAL_UPDATE_PAL mapping target). */
        md[3].MemoryType = SAL_MEM_TYPE_FIRMWARE_CODE;
        md[3].MemoryUsage = SAL_MEM_USAGE_FW_SAL_PAL;
        md[3].PhysicalAddress = image_base;
        md[3].Length = (UINT32)((image_end - image_base) >> 12);
        sal_build_platform_descriptors(
            image_base, image_end, md[0].PhysicalAddress,
            md[0].PhysicalAddress + IA64_FW_PAL_BUFFER_SIZE);
    }
    mSalSystemTable.PlatformFeatures.Type = 2;
    /*
     * SAL spec 245359-007 Table 3-6: bit 0 bus lock, bit 1 IRQ
     * redirection hint.  The 460GX sends redirectable interrupts to the
     * lowest XTPR (SSDM 3.7), and the vendor i2000 firmware reports both
     * (03h in its SAL system table).  zx1 has no XTP.
     */
    mSalSystemTable.PlatformFeatures.Features =
        fw_platform_is_460gx() ? 0x03U : 0x00U;
    for (i = 0; i < sizeof(mSalSystemTable.PlatformFeatures.Reserved); i++) {
        mSalSystemTable.PlatformFeatures.Reserved[i] = 0;
    }
    mSalSystemTable.TranslationRegister.Type = 3;
    mSalSystemTable.TranslationRegister.RegisterType = 0;
    mSalSystemTable.TranslationRegister.RegisterNumber = 0;
    for (i = 0;
         i < sizeof(mSalSystemTable.TranslationRegister.Reserved0); i++) {
        mSalSystemTable.TranslationRegister.Reserved0[i] = 0;
    }
    /*
     * Truthful ITR(0) (a5f80b2): name the firmware's actual identity
     * mapping - the 1 MB window at the image shadow base - instead of a
     * fictitious VA 0.
     */
    mSalSystemTable.TranslationRegister.VirtualAddress =
        (UINT64)(UINTN)__fw_image_start;
    mSalSystemTable.TranslationRegister.EncodedPageSize =
        SAL_TR_ENCODED_PAGE_SIZE;
    mSalSystemTable.TranslationRegister.Reserved1 = 0;
    mSalSystemTable.ApWake.Type = 5;
    mSalSystemTable.ApWake.Mechanism = 0;
    for (i = 0; i < sizeof(mSalSystemTable.ApWake.Reserved); i++) {
        mSalSystemTable.ApWake.Reserved[i] = 0;
    }
    mSalSystemTable.ApWake.Vector = 0xff;
    mSalSystemTable.Checksum =
        table_checksum8(&mSalSystemTable, sizeof(mSalSystemTable));
    sal_publish_system_table();

}

/*
 * Where the primary VGA adapter lives.  Neither machine puts it on the first
 * root: on zx1 the AGP graphics sits behind the Mercury (LBA) bridge on
 * IA64_MERCURY_BUS at slot IA64_MERCURY_VGA_SLOT, or on the PCI-X riser in
 * rope 4's slot, IA64_ZX1_PCIX_VGA_SLOT of the same bus, and on the i2000 it sits
 * behind the GXB expander on IA64_460GX_GXB_BUS at device
 * IA64_460GX_GXB_VGA_SLOT.  The PCDP/HCDP VGA console descriptor and the id
 * probe use these.
 */
static UINT8 fw_vga_pci_bus(void)
{
    UINT8 bus, device;

    if (!fw_platform_is_zx1()) {
        return (UINT8)IA64_460GX_GXB_BUS;
    }
    fw_platform_zx1_display(&bus, &device);
    return bus;
}

static UINT8 fw_vga_pci_device(void)
{
    UINT8 bus, device;

    if (!fw_platform_is_zx1()) {
        return (UINT8)IA64_460GX_GXB_VGA_SLOT;
    }
    fw_platform_zx1_display(&bus, &device);
    return device;
}

/*
 * zx1: the rx2600's HCDP, revision 0 (capture EFI-8): the console UART at
 * 115200 and the debug UART at 9600, each with its interrupt flag in
 * PciFunction, PCI vendor FFFFh (no PCI device) and no VGA entry.  OpenVMS
 * V8.1 reads this layout; it took the revision-3 table's UART for one
 * without an interrupt.  460gx: a revision-3 table with the VGA console
 * device (nothing shows an i2000 HCDP).
 */
static void acpi_build_hcdp(ACPI_HCDP *Hcdp,
                            const ACPI_GENERIC_ADDRESS *ConsoleUart,
                            UINT32 ConsoleGsi, BOOLEAN VgaPrimary,
                            UINT32 VgaId)
{
    BOOLEAN is_460gx = fw_platform_is_460gx();

    fw_set_mem(Hcdp, sizeof(*Hcdp), 0);
    init_sdt_header(&Hcdp->Hdr, EFI_SIGNATURE_32('H', 'C', 'D', 'P'),
                    is_460gx ?
                    (UINT32)(sizeof(*Hcdp) - sizeof(Hcdp->Next) +
                             sizeof(Hcdp->Next.Device)) :
                    (UINT32)sizeof(*Hcdp));
    Hcdp->Uart[0].Type = 0;
    Hcdp->Uart[0].Bits = 8;
    Hcdp->Uart[0].Parity = 1;
    Hcdp->Uart[0].StopBits = 1;
    Hcdp->Uart[0].Baud = 115200;
    Hcdp->Uart[0].BaseAddress = *ConsoleUart;
    Hcdp->Uart[0].GlobalInterrupt = ConsoleGsi;
    if (!is_460gx) {
        HCDP_UART_DESCRIPTOR *debug = &Hcdp->Next.Uart;

        Hcdp->Hdr.Revision = 0;
        Hcdp->EntryCount = 2;
        Hcdp->Uart[0].PciFunction = HCDP_REV0_UART_FUNCTION_INTERRUPT;
        Hcdp->Uart[0].PciVendorId = 0xffffU;
        *debug = Hcdp->Uart[0];
        debug->Type = 1;
        debug->Baud = 9600;
        debug->BaseAddress =
            acpi_system_memory_gas(8, IA64_PDH_UART_BASE +
                                      IA64_PDH_UART_STRIDE);
        debug->GlobalInterrupt = IA64_ZX1_UART_GSI(1);
    } else {
        HCDP_DEVICE_DESCRIPTOR *vga = &Hcdp->Next.Device;

        Hcdp->Hdr.Revision = 3;
        /* Only the fixed-length type 0/1 UART descriptors are counted. */
        Hcdp->EntryCount = 1;
        /* With the PCI flag clear, these fields carry ACPI _HID and _UID. */
        Hcdp->Uart[0].PciDeviceId = (UINT16)HCDP_UART_ACPI_HID_PNP0501;
        Hcdp->Uart[0].PciVendorId =
            (UINT16)(HCDP_UART_ACPI_HID_PNP0501 >> 16);
        Hcdp->Uart[0].ClockRate = HCDP_UART_PSEUDO_CLOCK_RATE;
        Hcdp->Uart[0].PciProgrammingInterface = 0x02;
        Hcdp->Uart[0].Flags =
            HCDP_UART_FLAG_ACTIVE_LOW | HCDP_UART_FLAG_INTERRUPT |
            (VgaPrimary ? 0 : HCDP_UART_FLAG_PRIMARY_CONSOLE);
        Hcdp->Uart[0].ConOutIndex = HCDP_CONOUT_UART_INDEX(is_460gx);
        vga->Type = HCDP_DEVICE_TYPE_VGA_CONSOLE;
        vga->Flags = VgaPrimary ? HCDP_DEVICE_FLAG_PRIMARY_CONSOLE : 0;
        vga->Length = sizeof(*vga);
        vga->EfiIndex = HCDP_CONOUT_VGA_INDEX(is_460gx);
        vga->Pci.Interconnect = HCDP_PCI_INTERFACE_TYPE;
        vga->Pci.Length = sizeof(vga->Pci);
        vga->Pci.Bus = fw_vga_pci_bus();
        vga->Pci.Device = fw_vga_pci_device();
        vga->Pci.DeviceId = (UINT16)(VgaId >> 16);
        vga->Pci.VendorId = (UINT16)VgaId;
        vga->Pci.IoPortTranslation = LEGACY_IO_BASE;
        vga->Pci.Translation = HCDP_PCI_TRANSLATE_IOPORT;
    }
    Hcdp->Hdr.Checksum = table_checksum8(Hcdp, Hcdp->Hdr.Length);
}

static void efi_init_acpi_tables(void)
{
    UINTN i;
    BOOLEAN vga_primary = fw_handoff_vga_console_primary();
    UINT32 vga_id = (UINT32)pci_config_read_value(0, fw_vga_pci_bus(), fw_vga_pci_device(), 0, 0, 4);
    UINT64 debug_port_base = fw_handoff_debug_port_base();
    BOOLEAN debug_port_present = debug_port_base != 0;
    BOOLEAN is_460gx = fw_platform_is_460gx();
    BOOLEAN numa_tables = acpi_numa_tables_published();
    BOOLEAN rx2600_tables = acpi_rx2600_tables_published();
    /* zx1 has an SPCR; its HCDP is reached through EFI only. */
    UINTN acpi_entries = 4U + (numa_tables ? 2U : 0U) +
                         (rx2600_tables ? 2U : 0U) +
                         (debug_port_present ? 1U : 0U);
    UINT32 xsdt_length = 36 + (UINT32)acpi_entries * 8U;
    UINT32 rsdt_length = 36 + (UINT32)acpi_entries * 4U;
    FW_ACPI_PM_LAYOUT pm = acpi_pm_layout();
    UINT32 sci_gsi = 0;
    UINT16 sci_flags = 0;
    BOOLEAN sci_override = fw_acpi_sci_override(&sci_gsi, &sci_flags);
    UINT32 sci = 0;
    UINT32 madt_length = acpi_madt_add_iosapics(
        __builtin_offsetof(ACPI_MADT, Entries), &sci);
    UINT64 console_port = 0;
    UINT64 debug_port = 0;
    ACPI_GENERIC_ADDRESS console_uart_gas =
        fw_console_uart_io_port(&console_port) ?
        acpi_system_io_gas(8, console_port) :
        acpi_system_memory_gas(8, IA64_PDH_UART_BASE);
    ACPI_GENERIC_ADDRESS debug_port_gas =
        fw_debug_port_io_port(&debug_port) ?
        acpi_system_io_gas(8, debug_port) :
        acpi_system_memory_gas(8, debug_port_base);
    /* The PDH UART0 is input 7 of rope 1's I/O SAPIC (rx2600: GSI 34). */
    UINT32 console_gsi = is_460gx ? IA64_460GX_COM1_IRQ : IA64_ZX1_UART_GSI(0);

    mFacs.Signature = EFI_SIGNATURE_32('F', 'A', 'C', 'S');
    mFacs.Length = sizeof(mFacs);
    mFacs.HardwareSignature = 0;
    mFacs.FirmwareWakingVector = 0;
    mFacs.GlobalLock = 0;
    mFacs.Flags = 0;
    mFacs.XFirmwareWakingVector = 0;
    mFacs.Version = 1;
    for (i = 0; i < sizeof(mFacs.Reserved0); i++) {
        mFacs.Reserved0[i] = 0;
    }
    mFacs.OspmFlags = 0;
    for (i = 0; i < sizeof(mFacs.Reserved1); i++) {
        mFacs.Reserved1[i] = 0;
    }

    /*
     * Select the DSDT AML for the chipset profile.  The flat 460gx AML is the
     * static initializer; the zx1 profile copies in its nested HWP0001 DSDT.
     * The header Length and checksum cover only the active AML body, so the
     * unused tail of the (max-sized) buffer is never guest-visible.
     */
    if (fw_platform_is_zx1()) {
        BOOLEAN pcix = fw_platform_zx1_pcix_riser();
        BOOLEAN slot2 = fw_vga_pci_bus() == IA64_ZX1_ROPE3_BUS;

        fw_copy_mem(mDsdt.Aml, mDsdtZx1Aml, sizeof(mDsdtZx1Aml));
        mAcpiDsdtLength = sizeof(ACPI_SDT_HEADER) + FW_DSDT_PCI_ROOT_ZX1_AML_SIZE;
        acpi_dsdt_set_named_byte(&mDsdt, mDsdtLba0EnabledName,
                                 pcix ? 0 : 0x0fU);
        acpi_dsdt_set_named_byte(&mDsdt, mDsdtPcx4EnabledName,
                                 pcix ? 0x0fU : 0);
        acpi_dsdt_set_named_byte(&mDsdt, mDsdtPcx3EnabledName,
                                 slot2 ? 0x0fU : 0);
        acpi_dsdt_set_named_byte(&mDsdt, mDsdtLba0VgaName,
                                 slot2 ? 0 : 0x0fU);
    } else {
        mAcpiDsdtLength = sizeof(ACPI_SDT_HEADER) + FW_DSDT_PCI_ROOT_AML_SIZE;
    }
    init_sdt_header(&mDsdt.Hdr, EFI_SIGNATURE_32('D', 'S', 'D', 'T'),
                    mAcpiDsdtLength);
    mDsdt.Hdr.Revision = 2;
    mDsdt.Hdr.Checksum = table_checksum8(&mDsdt, mAcpiDsdtLength);

    init_sdt_header(&mFadt.Hdr, EFI_SIGNATURE_32('F', 'A', 'C', 'P'),
                    sizeof(mFadt));
    mFadt.Hdr.Revision = 3;
    mFadt.FirmwareCtrl = (UINT32)(UINTN)mAcpiFacs;
    mFadt.Dsdt = (UINT32)(UINTN)mAcpiDsdt;
    mFadt.Model = 0;
    mFadt.PreferredProfile = 4;
    mFadt.SciInterrupt = (UINT16)sci;
    /*
     * The 460GX board's FADT follows the vendor's: the OS enters ACPI mode
     * through the IFB's SMI command port (the platform's PMI handler sets
     * SCI_EN), and the IFB's GPE0 block is published.  The zx1 stand-in
     * block has neither, so ACPI mode is already on there.
     */
    mFadt.SmiCommand = is_460gx ? IA64_460GX_SMI_CMD_PORT : 0;
    mFadt.AcpiEnable = is_460gx ? IA64_460GX_ACPI_ENABLE_CMD : 0;
    mFadt.AcpiDisable = is_460gx ? IA64_460GX_ACPI_DISABLE_CMD : 0;
    mFadt.S4BiosRequest = 0;
    mFadt.PStateControl = 0;
    mFadt.Pm1aEventBlock = acpi_pm_legacy_block(&pm, pm.Pm1aEvt);
    mFadt.Pm1bEventBlock = 0;
    mFadt.Pm1aControlBlock = acpi_pm_legacy_block(&pm, pm.Pm1aCnt);
    mFadt.Pm1bControlBlock = 0;
    mFadt.Pm2ControlBlock = 0;
    mFadt.PmTimerBlock = acpi_pm_legacy_block(&pm, pm.PmTmr);
    mFadt.Gpe0Block = pm.Gpe0Length != 0 ?
        acpi_pm_legacy_block(&pm, pm.Gpe0) : 0U;
    mFadt.Gpe1Block = pm.Gpe1Length != 0 ?
        acpi_pm_legacy_block(&pm, pm.Gpe1) : 0U;
    mFadt.Pm1EventLength = 4;
    mFadt.Pm1ControlLength = 2;
    mFadt.Pm2ControlLength = 0;
    mFadt.PmTimerLength = 4;
    mFadt.Gpe0BlockLength = pm.Gpe0Length;
    mFadt.Gpe1BlockLength = pm.Gpe1Length;
    mFadt.Gpe1Base = pm.Gpe1Base;
    mFadt.CstControl = 0;
    mFadt.C2Latency = 0;
    mFadt.C3Latency = 0;
    mFadt.FlushSize = 0;
    mFadt.FlushStride = 0;
    mFadt.DutyOffset = 0;
    mFadt.DutyWidth = 0;
    mFadt.DayAlarm = 0;
    mFadt.MonthAlarm = 0;
    mFadt.Century = 0;
    mFadt.BootFlags = 0;
    mFadt.Reserved0 = 0;
    /* The rx2600 has no reset register (its FADT, flags 140h). */
    mFadt.Flags = ACPI_FADT_FLAG_WBINVD |
                  ACPI_FADT_FLAG_SLP_BUTTON |
                  (is_460gx ? ACPI_FADT_FLAG_RESET_REG_SUP : 0U) |
                  ACPI_FADT_FLAG_SW_CPU_SLP |
                  (is_460gx ? 0U : ACPI_FADT_FLAG_TMR_VAL_EXT);
    mFadt.ResetRegister.SpaceId = is_460gx ? ACPI_GAS_SYSTEM_IO : 0U;
    mFadt.ResetRegister.BitWidth = is_460gx ? 8U : 0U;
    mFadt.ResetRegister.BitOffset = 0;
    mFadt.ResetRegister.Reserved = 0;
    mFadt.ResetRegister.AddressLow =
        is_460gx ? (UINT32)fw_acpi_reset_port() : 0U;
    mFadt.ResetRegister.AddressHigh = 0;
    mFadt.ResetValue = is_460gx ? fw_acpi_reset_value() : 0U;
    for (i = 0; i < sizeof(mFadt.Reserved1); i++) {
        mFadt.Reserved1[i] = 0;
    }
    mFadt.XFirmwareCtrl = (UINT64)(UINTN)mAcpiFacs;
    mFadt.XDsdt = (UINT64)(UINTN)mAcpiDsdt;
    mFadt.XPm1aEventBlock = acpi_gas(pm.Space, 32, pm.Pm1aEvt);
    mFadt.XPm1bEventBlock = acpi_system_memory_gas(0, 0);
    mFadt.XPm1aControlBlock = acpi_gas(pm.Space, 16, pm.Pm1aCnt);
    mFadt.XPm1bControlBlock = acpi_system_memory_gas(0, 0);
    mFadt.XPm2ControlBlock = acpi_system_memory_gas(0, 0);
    mFadt.XPmTimerBlock = acpi_gas(pm.Space, 32, pm.PmTmr);
    mFadt.XGpe0Block = acpi_pm_gas(&pm, pm.GpeWidth, pm.Gpe0Length, pm.Gpe0);
    mFadt.XGpe1Block = acpi_pm_gas(&pm, pm.GpeWidth, pm.Gpe1Length, pm.Gpe1);
    mFadt.Hdr.Checksum = table_checksum8(&mFadt, sizeof(mFadt));

    /*
     * Select the SSDT AML for the chipset profile before patching enable bytes
     * (the zx1 SSDT re-scopes its devices under \_SB.SBA0.PCI0).  The CxEN/P2EN
     * NameOp bytes exist in both variants, so the by-name patch below is
     * profile-agnostic.
     */
    if (fw_platform_is_zx1()) {
        fw_copy_mem(mSsdt.Aml, mSsdtZx1Aml, sizeof(mSsdtZx1Aml));
        mAcpiSsdtLength = sizeof(ACPI_SDT_HEADER) +
                          FW_SSDT_PLATFORM_DEVICES_ZX1_AML_SIZE;
    } else {
        mAcpiSsdtLength = sizeof(ACPI_SDT_HEADER) +
                          FW_SSDT_PLATFORM_DEVICES_AML_SIZE;
    }
    {
        UINTN cpu;

        for (cpu = 0; cpu < FW_ARRAY_SIZE(mSsdtCpuEnabledNames); cpu++) {
            acpi_ssdt_set_named_byte(&mSsdt, mSsdtCpuEnabledNames[cpu],
                                     fw_guest_processor_count() > cpu ? 0x0fU : 0);
        }
    }
    acpi_ssdt_set_named_byte(&mSsdt, mSsdtPs2EnabledName,
                             fw_handoff_i8042_enabled() ? 0x0fU : 0);
    /* COM2 exists on the 460gx board when a debug port is configured. */
    acpi_ssdt_set_named_byte(&mSsdt, mSsdtCom2EnabledName,
                             debug_port_present ? 0x0fU : 0);
    init_sdt_header(&mSsdt.Hdr, EFI_SIGNATURE_32('S', 'S', 'D', 'T'),
                    mAcpiSsdtLength);
    mSsdt.Hdr.Revision = 2;
    mSsdt.Hdr.Checksum = table_checksum8(&mSsdt, mAcpiSsdtLength);

    init_sdt_header(&mXsdt.Hdr, EFI_SIGNATURE_32('X', 'S', 'D', 'T'),
                    xsdt_length);
    {
        UINTN xe = 0;

        mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiFadt;
        mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiMadt;
        if (numa_tables) {
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiSrat;
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiSlit;
        }
        /*
         * The rx2600's XSDT has no HCDP (capture ACPI-2): its revision-0
         * table is found through the EFI configuration table only.
         */
        if (is_460gx) {
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiHcdp;
        }
        mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiSsdt;
        if (!is_460gx) {
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiSpcr;
        }
        if (rx2600_tables) {
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiSpmi;
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiCpep;
        }
        if (debug_port_present) {
            mXsdt.Entry[xe++] = (UINT64)(UINTN)mAcpiDbgp;
        }
        while (xe < sizeof(mXsdt.Entry) / sizeof(mXsdt.Entry[0])) {
            mXsdt.Entry[xe++] = 0;
        }
    }
    mXsdt.Hdr.Checksum = table_checksum8(&mXsdt, mXsdt.Hdr.Length);

    init_sdt_header(&mRsdt.Hdr, EFI_SIGNATURE_32('R', 'S', 'D', 'T'),
                    rsdt_length);
    {
        UINTN re = 0;

        mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiFadt;
        mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiMadt;
        if (numa_tables) {
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiSrat;
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiSlit;
        }
        if (is_460gx) {
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiHcdp;
        }
        mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiSsdt;
        if (!is_460gx) {
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiSpcr;
        }
        if (rx2600_tables) {
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiSpmi;
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiCpep;
        }
        if (debug_port_present) {
            mRsdt.Entry[re++] = (UINT32)(UINTN)mAcpiDbgp;
        }
        while (re < sizeof(mRsdt.Entry) / sizeof(mRsdt.Entry[0])) {
            mRsdt.Entry[re++] = 0;
        }
    }
    mRsdt.Hdr.Checksum = table_checksum8(&mRsdt, mRsdt.Hdr.Length);

    if (sci_override) {
        ACPI_MADT_ISO iso;

        iso.Type = 2;
        iso.Length = sizeof(iso);
        iso.Bus = 0;
        iso.Source = (UINT8)ACPI_SCI_IRQ;
        iso.GlobalInterrupt = sci_gsi;
        iso.Flags = sci_flags;
        madt_length = acpi_madt_append(madt_length, &iso, sizeof(iso));
    }
    init_sdt_header(&mMadt.Hdr, EFI_SIGNATURE_32('A', 'P', 'I', 'C'),
                    madt_length);
    mMadt.Hdr.Revision = 2;
    mMadt.LocalApicAddr = (UINT32)FW_LOCAL_SAPIC_BASE;
    /*
     * PCAT_COMPAT tells an OS that global interrupts 0..15 are the ISA IRQs,
     * on the I/O SAPIC at FEC0_0000: the 460GX board's PID behind the PIIX4E
     * (the i2000's MADT sets it), and on zx1 the stand-in of i8042=on.
     * Linux IA-64 programs pins 0..15 only `if ((base_irq == 0) &&
     * pcat_compat)` (iosapic_init(), arch/ia64/kernel/iosapic.c), and its
     * PS/2 driver asks for isa_irq_to_vector(1) unconditionally
     * (include/asm-ia64/keyboard.h); without the flag the i8042 gets no
     * interrupt and the guest reports "keyboard: Timeout - AT keyboard not
     * present?(ed)".  CONFIG_ITANIUM kernels hard-code 1; Debian's
     * CONFIG_MCKINLEY kernel believes the table.  The rx2600 clears it
     * (capture ACPI-5).  Windows routes the i8042 from PS2K/PS2M's _CRS.
     */
    mMadt.Flags = fw_platform_isa_iosapic_present() ?
                  ACPI_MADT_FLAG_PCAT_COMPAT : 0;
    for (i = 0; i < FW_MAX_CPUS; i++) {
        mMadt.Lsapic[i].Type = 7;
        mMadt.Lsapic[i].Length = sizeof(mMadt.Lsapic[i]);
        mMadt.Lsapic[i].ProcessorId = i;
        mMadt.Lsapic[i].Id = fw_processor_lsapic_id(i);
        mMadt.Lsapic[i].Eid = 0;
        mMadt.Lsapic[i].Reserved[0] = 0;
        mMadt.Lsapic[i].Reserved[1] = 0;
        mMadt.Lsapic[i].Reserved[2] = 0;
        mMadt.Lsapic[i].Flags = i < fw_guest_processor_count() ? 1 : 0;
    }
    mMadt.Hdr.Checksum = table_checksum8(&mMadt, madt_length);

    init_sdt_header(&mSrat.Hdr, EFI_SIGNATURE_32('S', 'R', 'A', 'T'),
                    sizeof(mSrat));
    mSrat.Hdr.Revision = 1;
    mSrat.TableRevision = 1;
    mSrat.Reserved = 0;
    acpi_srat_init_memory_affinity(&mSrat.Memory[0], 0, mGuestLowRamEnd, 1);
    for (i = 0; i < FW_HIGH_RAM_RANGE_MAX; i++) {
        if (i < fw_guest_high_ram_count()) {
            acpi_srat_init_memory_affinity(&mSrat.Memory[i + 1U],
                                           fw_guest_high_ram_base(i),
                                           fw_guest_high_ram_end(i), 1);
        } else {
            acpi_srat_init_memory_affinity(&mSrat.Memory[i + 1U], 0, 0, 0);
        }
    }
    for (i = 0; i < FW_MAX_CPUS; i++) {
        UINTN j;

        mSrat.Processor[i].Type = 0;
        mSrat.Processor[i].Length = sizeof(mSrat.Processor[i]);
        mSrat.Processor[i].ProximityDomain = 0;
        mSrat.Processor[i].ApicId = mMadt.Lsapic[i].Id;
        mSrat.Processor[i].Flags = i < fw_guest_processor_count() ? 1 : 0;
        mSrat.Processor[i].LsapicEid = mMadt.Lsapic[i].Eid;
        for (j = 0; j < sizeof(mSrat.Processor[i].Reserved); j++) {
            mSrat.Processor[i].Reserved[j] = 0;
        }
    }
    mSrat.Hdr.Checksum = table_checksum8(&mSrat, sizeof(mSrat));

    init_sdt_header(&mSlit.Hdr, EFI_SIGNATURE_32('S', 'L', 'I', 'T'),
                    sizeof(mSlit));
    mSlit.Hdr.Revision = 1;
    mSlit.Localities = 1;
    mSlit.Entry[0] = 10;
    mSlit.Hdr.Checksum = table_checksum8(&mSlit, sizeof(mSlit));

    acpi_build_hcdp(&mHcdp, &console_uart_gas, console_gsi, vga_primary,
                    vga_id);

    init_sdt_header(&mDbgp.Hdr, EFI_SIGNATURE_32('D', 'B', 'G', 'P'),
                    sizeof(mDbgp));
    mDbgp.InterfaceType = ACPI_DBGP_INTERFACE_16550_FULL;
    mDbgp.Reserved[0] = 0;
    mDbgp.Reserved[1] = 0;
    mDbgp.Reserved[2] = 0;
    mDbgp.BaseAddress = debug_port_gas;
    mDbgp.Hdr.Checksum = table_checksum8(&mDbgp, sizeof(mDbgp));

    /*
     * The rx2600 publishes an SPCR for its console UART (zx1 firmware
     * reference, ACPI-10: 16550, I/O SAPIC interrupt, 115200, VT100); HP-UX
     * 11i v2 takes its early console from it (ex_cons_init) and writes to
     * address 0 without one.  The i2000 firmware has none (its XSDT lists
     * only the FADT and the MADT), so only zx1 gets it.
     */
    init_sdt_header(&mSpcr.Hdr, EFI_SIGNATURE_32('S', 'P', 'C', 'R'),
                    sizeof(mSpcr));
    mSpcr.Hdr.Revision = 1;
    mSpcr.InterfaceType = ACPI_DBGP_INTERFACE_16550_FULL;
    mSpcr.BaseAddress = console_uart_gas;
    mSpcr.InterruptType = ACPI_SPCR_INTERRUPT_IOSAPIC;
    mSpcr.Irq = 0;
    mSpcr.GlobalSystemInterrupt = console_gsi;
    mSpcr.BaudRate = ACPI_SPCR_BAUD_115200;
    mSpcr.Parity = 0;
    mSpcr.StopBits = 1;
    mSpcr.FlowControl = 0;
    mSpcr.TerminalType = 0;
    mSpcr.Reserved2 = 0;
    mSpcr.PciDeviceId = 0xffffU;
    mSpcr.PciVendorId = 0xffffU;
    mSpcr.PciBus = 0;
    mSpcr.PciDevice = 0;
    mSpcr.PciFunction = 0;
    mSpcr.PciFlags = 0;
    mSpcr.PciSegment = 0;
    mSpcr.Reserved3 = 0;
    mSpcr.Hdr.Checksum = table_checksum8(&mSpcr, sizeof(mSpcr));

    /*
     * The rx2600's SPMI names KCS1, the BMC's SMS port, with no interrupt,
     * an IPMI revision of 0 and the path of the IPI0001 device as its ID,
     * although that device's _CRS names KCS2 (capture BMC-11).
     */
    {
        static const char spmi_id[] = "\\_sb.sba0.mi0";

        init_sdt_header(&mSpmi.Hdr, EFI_SIGNATURE_32('S', 'P', 'M', 'I'),
                        sizeof(mSpmi));
        mSpmi.Hdr.Revision = 4;
        mSpmi.InterfaceType = ACPI_SPMI_INTERFACE_KCS;
        mSpmi.Reserved0 = 1;
        mSpmi.SpecificationRevision = 0;
        mSpmi.InterruptType = 0;
        mSpmi.Gpe = 0;
        mSpmi.Reserved1 = 0;
        mSpmi.PciDeviceFlag = 0;
        mSpmi.GlobalSystemInterrupt = 0;
        mSpmi.BaseAddress = acpi_system_memory_gas(
            0, IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS);
        for (i = 0; i < sizeof(mSpmi.Uid); i++) {
            mSpmi.Uid[i] = 0;
        }
        for (i = 0; i < sizeof(mSpmi.Id); i++) {
            mSpmi.Id[i] = i < sizeof(spmi_id) ? (UINT8)spmi_id[i] : 0;
        }
        mSpmi.Hdr.Checksum = table_checksum8(&mSpmi, sizeof(mSpmi));
    }

    /* The rx2600's one entry: processor 0, every 600 s (capture ACPI-2). */
    init_sdt_header(&mCpep.Hdr, EFI_SIGNATURE_32('C', 'P', 'E', 'P'),
                    sizeof(mCpep));
    for (i = 0; i < sizeof(mCpep.Reserved); i++) {
        mCpep.Reserved[i] = 0;
    }
    mCpep.Processor[0].Type = 0;
    mCpep.Processor[0].Length = sizeof(mCpep.Processor[0]);
    mCpep.Processor[0].ProcessorId = (UINT8)fw_processor_lsapic_id(0);
    mCpep.Processor[0].ProcessorEid = 0;
    mCpep.Processor[0].PollingInterval = ACPI_CPEP_POLLING_INTERVAL_MS;
    mCpep.Hdr.Checksum = table_checksum8(&mCpep, sizeof(mCpep));

    for (i = 0; i < 8; i++) {
        mRsdp.Signature[i] = "RSD PTR "[i];
    }
    {
        /* NUL-padded "HP" selects the hpzx1 machvec (see init_sdt_header). */
        static const UINT8 oem_hp[6] = { 'H', 'P', 0, 0, 0, 0 };
        static const UINT8 oem_qemu[6] = { 'Q', 'E', 'M', 'U', ' ', ' ' };
        const UINT8 *oem = fw_platform_is_zx1() ? oem_hp : oem_qemu;

        for (i = 0; i < 6; i++) {
            mRsdp.OemId[i] = oem[i];
        }
    }
    mRsdp.Checksum = 0;
    mRsdp.Revision = 2;
    mRsdp.RsdtAddress = (UINT32)(UINTN)mAcpiRsdt;
    mRsdp.Length = sizeof(mRsdp);
    mRsdp.XsdtAddress = (UINT64)(UINTN)mAcpiXsdt;
    mRsdp.ExtendedChecksum = 0;
    for (i = 0; i < 3; i++) {
        mRsdp.Reserved[i] = 0;
    }
    mRsdp.Checksum = table_checksum8(&mRsdp, 20);
    mRsdp.ExtendedChecksum = table_checksum8(&mRsdp, sizeof(mRsdp));

    acpi_publish_reclaim_tables();
    smbios_init_table();
}

static void efi_publish_config_tables(void)
{
    UINTN i;


    for (i = 0; i < 16; i++) {
        mConfigTables[PLATFORM_TABLE_ACPI20].VendorGuid[i] =
            gEfiAcpi20TableGuid[i];
    }
    mConfigTables[PLATFORM_TABLE_ACPI20].VendorTable = (UINTN)mAcpiRsdp;
    for (i = 0; i < 16; i++) {
        mConfigTables[PLATFORM_TABLE_ACPI10].VendorGuid[i] =
            gEfiAcpi10TableGuid[i];
    }
    mConfigTables[PLATFORM_TABLE_ACPI10].VendorTable = (UINTN)mAcpiRsdp;
    for (i = 0; i < 16; i++) {
        mConfigTables[PLATFORM_TABLE_SAL].VendorGuid[i] =
            gEfiSalSystemTableGuid[i];
    }
    mConfigTables[PLATFORM_TABLE_SAL].VendorTable =
        (UINTN)mSalSystemTableImage;
    for (i = 0; i < 16; i++) {
        mConfigTables[PLATFORM_TABLE_HCDP].VendorGuid[i] =
            gEfiHcdpTableGuid[i];
    }
    mConfigTables[PLATFORM_TABLE_HCDP].VendorTable = (UINTN)mAcpiHcdp;
    for (i = 0; i < 16; i++) {
        mConfigTables[PLATFORM_TABLE_SMBIOS].VendorGuid[i] =
            gEfiSmbiosTableGuid[i];
    }
    mConfigTables[PLATFORM_TABLE_SMBIOS].VendorTable =
        fw_smbios_entry_point_address();
    for (i = 0; i < 16; i++) {
        mConfigTables[PLATFORM_TABLE_DEBUG_IMAGE].VendorGuid[i] =
            mDebugImageInfoTableGuid[i];
    }
    mConfigTables[PLATFORM_TABLE_DEBUG_IMAGE].VendorTable =
        (UINTN)&mDebugImageInfoHeader;

    mSystemTable.NumberOfTableEntries = PLATFORM_TABLE_INITIAL;
    mSystemTable.ConfigurationTable = mConfigTables;
}

void efi_init_platform_tables(void)
{
    (void)acpi_assign_reclaim_tables();
    efi_init_sal_system_table();
    efi_init_acpi_tables();
    efi_publish_config_tables();
    fw_platform_publish_tables(mSalSystemTableImage, mAcpiRsdp);
}

static BOOLEAN acpi_sdt_integrity_valid(const ACPI_SDT_HEADER *Hdr,
                                        UINT32 Signature, UINT32 Length)
{
    return Hdr->Signature == Signature &&
           Hdr->Length == Length &&
           table_checksum8(Hdr, Length) == 0;
}

static BOOLEAN acpi_has_bytes(const UINT8 *Haystack, UINTN HaystackLen,
                              const UINT8 *Needle, UINTN NeedleLen)
{
    UINTN i;
    UINTN j;

    if (NeedleLen == 0 || NeedleLen > HaystackLen) {
        return 0;
    }

    for (i = 0; i <= HaystackLen - NeedleLen; i++) {
        for (j = 0; j < NeedleLen; j++) {
            if (Haystack[i + j] != Needle[j]) {
                break;
            }
        }
        if (j == NeedleLen) {
            return 1;
        }
    }
    return 0;
}

static BOOLEAN acpi_dsdt_has_bytes(const UINT8 *Needle, UINTN NeedleLen)
{
    return mAcpiDsdt != NULL &&
           acpi_has_bytes(mAcpiDsdt->Aml, sizeof(mAcpiDsdt->Aml),
                          Needle, NeedleLen);
}

static BOOLEAN acpi_ssdt_has_bytes(const UINT8 *Needle, UINTN NeedleLen)
{
    return mAcpiSsdt != NULL &&
           acpi_has_bytes(mAcpiSsdt->Aml, sizeof(mAcpiSsdt->Aml),
                          Needle, NeedleLen);
}

/*
 * The published MADT's flags and I/O SAPICs: the one at FEC0_0000 first
 * where the platform has it, then each ioa that the probe finds, at the base
 * the static zx1 _PRT names for its rope.  Returns the offset after them, or 0.
 */
static UINT32 acpi_madt_iosapics_valid(const ACPI_MADT *Madt)
{
    const UINT8 *table = (const UINT8 *)Madt;
    UINT32 offset = __builtin_offsetof(ACPI_MADT, Entries);
    UINTN count = 0;
    BOOLEAN isa_iosapic = fw_platform_isa_iosapic_present();

    if (Madt->Flags != (isa_iosapic ? ACPI_MADT_FLAG_PCAT_COMPAT : 0U)) {
        return 0;
    }
    while (offset + sizeof(ACPI_MADT_IOSAPIC) <= Madt->Hdr.Length &&
           table[offset] == 6) {
        const ACPI_MADT_IOSAPIC *entry =
            (const ACPI_MADT_IOSAPIC *)(table + offset);
        UINT32 inputs = 0;

        if (entry->Length != sizeof(*entry)) {
            return 0;
        }
        if (count == 0 && isa_iosapic) {
            if (entry->GsiBase != 0 || entry->Address != IOSAPIC_BASE) {
                return 0;
            }
        } else if (entry->GsiBase != IA64_ZX1_ROPE_GSI_BASE(entry->Id) ||
                   entry->Address !=
                       fw_platform_zx1_ioa_iosapic(entry->Id, &inputs)) {
            return 0;
        }
        count++;
        offset += sizeof(*entry);
    }
    return count != 0 ? offset : 0;
}

/* The published HCDP equals a fresh build from the platform's values. */
static BOOLEAN acpi_hcdp_matches(const ACPI_GENERIC_ADDRESS *ConsoleUart,
                                 UINT32 ConsoleGsi, UINT32 VgaId)
{
    static ACPI_HCDP expected;
    const UINT8 *a = (const UINT8 *)mAcpiHcdp;
    const UINT8 *b = (const UINT8 *)&expected;
    UINTN i;

    acpi_build_hcdp(&expected, ConsoleUart, ConsoleGsi,
                    fw_handoff_vga_console_primary(), VgaId);
    for (i = 0; i < expected.Hdr.Length; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

BOOLEAN __attribute__((noinline)) acpi_table_integrity_selftest(void)
{
    static const UINT8 pci0_name[] = { 'P', 'C', 'I', '0' };
    static const UINT8 s5_name[] = { '_', 'S', '5', '_' };
    static const UINT8 uar0_name[] = { 'U', 'A', 'R', '0' };
    /* zx1: the PDH UARTs under rope 1's root, as the rx2600's SSDT has them. */
    static const UINT8 ser0_name[] = { 'S', 'E', 'R', '0' };
    static const UINT8 ser1_name[] = { 'S', 'E', 'R', '1' };
    static const UINT8 hid_pci_root[] = "PNP0A03";
    /* Name (_HID, EisaId ("PNP0A03")): the 460gx roots' form. */
    static const UINT8 hid_pci_root_eisa[] = {
        0x08, '_', 'H', 'I', 'D', 0x0c, 0x41, 0xd0, 0x0a, 0x03,
    };
    static const UINT8 cid_pci[] = "PNP0A03";
    /* Name (_HID, EisaId ("PNP0501")): the 460gx serial ports' form. */
    static const UINT8 hid_uart_eisa[] = {
        0x08, '_', 'H', 'I', 'D', 0x0c, 0x41, 0xd0, 0x05, 0x01,
    };
    static const UINT8 ps2_enabled[] = { 'P', '2', 'E', 'N' };
    static const UINT8 sta_name[] = { '_', 'S', 'T', 'A' };
    static const UINT8 crs_name[] = { '_', 'C', 'R', 'S' };
    static const UINT8 prt_name[] = { '_', 'P', 'R', 'T' };
    /* The zx1 profile nests PCI0 inside the SBA0 (HWP0001) IOC device. */
    static const UINT8 sba0_name[] = { 'S', 'B', 'A', '0' };
    static const UINT8 legacy_vga_memory[] = {
        0x87, 0x17, 0x00, 0x00, 0x0c, 0x03,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x0a, 0x00,
        0xff, 0xff, 0x0b, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x02, 0x00,
    };
    UINT32 vga_id = (UINT32)pci_config_read_value(0, fw_vga_pci_bus(), fw_vga_pci_device(), 0, 0, 4);
    UINTN i;
    UINT64 debug_port_base = fw_handoff_debug_port_base();
    BOOLEAN debug_port_present = debug_port_base != 0;
    BOOLEAN is_460gx = fw_platform_is_460gx();
    BOOLEAN numa_tables = acpi_numa_tables_published();
    BOOLEAN rx2600_tables = acpi_rx2600_tables_published();
    /* zx1 has an SPCR; its HCDP is reached through EFI only. */
    UINTN acpi_entries = 4U + (numa_tables ? 2U : 0U) +
                         (rx2600_tables ? 2U : 0U) +
                         (debug_port_present ? 1U : 0U);
    UINT32 xsdt_length = 36 + (UINT32)acpi_entries * 8U;
    UINT32 rsdt_length = 36 + (UINT32)acpi_entries * 4U;
    FW_ACPI_PM_LAYOUT pm = acpi_pm_layout();
    ACPI_GENERIC_ADDRESS gpe0 =
        acpi_pm_gas(&pm, pm.GpeWidth, pm.Gpe0Length, pm.Gpe0);
    ACPI_GENERIC_ADDRESS gpe1 =
        acpi_pm_gas(&pm, pm.GpeWidth, pm.Gpe1Length, pm.Gpe1);
    UINT32 sci_gsi = 0;
    UINT16 sci_flags = 0;
    BOOLEAN sci_override = fw_acpi_sci_override(&sci_gsi, &sci_flags);
    UINT32 madt_iosapics_end = acpi_madt_iosapics_valid(mAcpiMadt);
    const ACPI_MADT_ISO *madt_iso =
        (const ACPI_MADT_ISO *)((const UINT8 *)mAcpiMadt + madt_iosapics_end);
    UINT32 madt_length = madt_iosapics_end +
                         (sci_override ? (UINT32)sizeof(*madt_iso) : 0U);
    UINT64 console_port = 0;
    UINT64 debug_port = 0;
    ACPI_GENERIC_ADDRESS console_uart_gas =
        fw_console_uart_io_port(&console_port) ?
        acpi_system_io_gas(8, console_port) :
        acpi_system_memory_gas(8, IA64_PDH_UART_BASE);
    ACPI_GENERIC_ADDRESS debug_port_gas =
        fw_debug_port_io_port(&debug_port) ?
        acpi_system_io_gas(8, debug_port) :
        acpi_system_memory_gas(8, debug_port_base);
    /* The PDH UART0 is input 7 of rope 1's I/O SAPIC (rx2600: GSI 34). */
    UINT32 console_gsi = is_460gx ? IA64_460GX_COM1_IRQ : IA64_ZX1_UART_GSI(0);

    if (mSalSystemTable.Signature != EFI_SIGNATURE_32('S', 'S', 'T', '_') ||
        mSalSystemTable.Length != sizeof(mSalSystemTable) ||
        mSalSystemTable.Revision != fw_sal_revision() ||
        mSalSystemTable.EntryCount != 8 ||
        mSalSystemTable.MemoryDescriptors[0].Type != 1 ||
        mSalSystemTable.MemoryDescriptors[0].MemoryUsage !=
            SAL_MEM_USAGE_PAL_CODE ||
        mSalSystemTable.MemoryDescriptors[1].MemoryUsage !=
            SAL_MEM_USAGE_SAL_CODE ||
        mSalSystemTable.MemoryDescriptors[2].MemoryUsage !=
            SAL_MEM_USAGE_SAL_DATA ||
        mSalSystemTable.MemoryDescriptors[3].MemoryType !=
            SAL_MEM_TYPE_FIRMWARE_CODE ||
        mSalSystemTable.MemoryDescriptors[0].Length == 0 ||
        mSalSystemTable.MemoryDescriptors[1].Length == 0 ||
        mSalSystemTable.MemoryDescriptors[2].Length == 0 ||
        mSalSystemTable.MemoryDescriptors[3].Length == 0 ||
        mSalSystemTable.Entrypoint.SalProc !=
            (UINT64)(UINTN)sal_runtime_entry ||
        (UINT64)(UINTN)sal_runtime_entry !=
            (UINT64)(UINTN)&__runtime_code_start ||
        mSalSystemTable.Entrypoint.Type != 0 ||
        mSalSystemTable.PlatformFeatures.Type != 2 ||
        mSalSystemTable.TranslationRegister.Type != 3 ||
        mSalSystemTable.TranslationRegister.RegisterType != 0 ||
        mSalSystemTable.TranslationRegister.RegisterNumber != 0 ||
        mSalSystemTable.TranslationRegister.VirtualAddress !=
            (UINT64)(UINTN)__fw_image_start ||
        mSalSystemTable.TranslationRegister.EncodedPageSize !=
            SAL_TR_ENCODED_PAGE_SIZE ||
        mSalSystemTable.TranslationRegister.Reserved1 != 0 ||
        mSalSystemTable.ApWake.Type != 5 ||
        mSalSystemTable.ApWake.Mechanism != 0 ||
        mSalSystemTable.ApWake.Vector != 0xff ||
        table_checksum8(&mSalSystemTable, sizeof(mSalSystemTable)) != 0 ||
        !sal_system_table_image_valid()) {
        return 0;
    }

    if (!acpi_published_range_valid(mAcpiRsdp, sizeof(*mAcpiRsdp), 16) ||
        !acpi_published_range_valid(mAcpiFacs, sizeof(*mAcpiFacs), 64) ||
        !acpi_published_range_valid(mAcpiDsdt, sizeof(*mAcpiDsdt), 8) ||
        !acpi_published_range_valid(mAcpiSsdt, sizeof(*mAcpiSsdt), 8) ||
        !acpi_published_range_valid(mAcpiFadt, sizeof(*mAcpiFadt), 8) ||
        !acpi_published_range_valid(mAcpiXsdt, sizeof(*mAcpiXsdt), 8) ||
        !acpi_published_range_valid(mAcpiRsdt, sizeof(*mAcpiRsdt), 8) ||
        !acpi_published_range_valid(mAcpiMadt, sizeof(*mAcpiMadt), 8) ||
        (numa_tables &&
         (!acpi_published_range_valid(mAcpiSrat, sizeof(*mAcpiSrat), 8) ||
          !acpi_published_range_valid(mAcpiSlit, sizeof(*mAcpiSlit), 8))) ||
        !acpi_published_range_valid(mAcpiHcdp, sizeof(*mAcpiHcdp), 8) ||
        !acpi_published_range_valid(mAcpiDbgp, sizeof(*mAcpiDbgp), 8) ||
        !acpi_published_range_valid(mAcpiSpcr, sizeof(*mAcpiSpcr), 8) ||
        (rx2600_tables &&
         (!acpi_published_range_valid(mAcpiCpep, sizeof(*mAcpiCpep), 8) ||
          !acpi_published_range_valid(mAcpiSpmi, sizeof(*mAcpiSpmi), 8)))) {
        return 0;
    }

    if (table_checksum8(mAcpiRsdp, 20) != 0 ||
        table_checksum8(mAcpiRsdp, sizeof(*mAcpiRsdp)) != 0 ||
        mAcpiRsdp->Revision != 2 ||
        mAcpiRsdp->Length != sizeof(*mAcpiRsdp) ||
        mAcpiRsdp->RsdtAddress != (UINT32)(UINTN)mAcpiRsdt ||
        mAcpiRsdp->XsdtAddress != (UINT64)(UINTN)mAcpiXsdt) {
        return 0;
    }

    if (!acpi_sdt_integrity_valid(&mAcpiDsdt->Hdr,
                                  EFI_SIGNATURE_32('D', 'S', 'D', 'T'),
                                  mAcpiDsdtLength) ||
        !acpi_sdt_integrity_valid(&mAcpiFadt->Hdr,
                                  EFI_SIGNATURE_32('F', 'A', 'C', 'P'),
                                  sizeof(*mAcpiFadt)) ||
        !acpi_sdt_integrity_valid(&mAcpiXsdt->Hdr,
                                  EFI_SIGNATURE_32('X', 'S', 'D', 'T'),
                                  xsdt_length) ||
        !acpi_sdt_integrity_valid(&mAcpiRsdt->Hdr,
                                  EFI_SIGNATURE_32('R', 'S', 'D', 'T'),
                                  rsdt_length) ||
        !acpi_sdt_integrity_valid(&mAcpiSsdt->Hdr,
                                  EFI_SIGNATURE_32('S', 'S', 'D', 'T'),
                                  mAcpiSsdtLength) ||
        !acpi_sdt_integrity_valid(&mAcpiMadt->Hdr,
                                  EFI_SIGNATURE_32('A', 'P', 'I', 'C'),
                                  madt_length) ||
        (numa_tables &&
         (!acpi_sdt_integrity_valid(&mAcpiSrat->Hdr,
                                    EFI_SIGNATURE_32('S', 'R', 'A', 'T'),
                                    sizeof(*mAcpiSrat)) ||
          !acpi_sdt_integrity_valid(&mAcpiSlit->Hdr,
                                    EFI_SIGNATURE_32('S', 'L', 'I', 'T'),
                                    sizeof(*mAcpiSlit)))) ||
        !acpi_sdt_integrity_valid(&mAcpiHcdp->Hdr,
                                  EFI_SIGNATURE_32('H', 'C', 'D', 'P'),
                                  mHcdp.Hdr.Length) ||
        !acpi_sdt_integrity_valid(&mAcpiDbgp->Hdr,
                                  EFI_SIGNATURE_32('D', 'B', 'G', 'P'),
                                  sizeof(*mAcpiDbgp)) ||
        !acpi_sdt_integrity_valid(&mAcpiSpcr->Hdr,
                                  EFI_SIGNATURE_32('S', 'P', 'C', 'R'),
                                  sizeof(*mAcpiSpcr)) ||
        (rx2600_tables &&
         (!acpi_sdt_integrity_valid(&mAcpiCpep->Hdr,
                                    EFI_SIGNATURE_32('C', 'P', 'E', 'P'),
                                    sizeof(*mAcpiCpep)) ||
          mAcpiCpep->Processor[0].Type != 0 ||
          mAcpiCpep->Processor[0].Length != sizeof(mAcpiCpep->Processor[0]) ||
          mAcpiCpep->Processor[0].ProcessorId != fw_processor_lsapic_id(0) ||
          mAcpiCpep->Processor[0].ProcessorEid != 0 ||
          mAcpiCpep->Processor[0].PollingInterval !=
              ACPI_CPEP_POLLING_INTERVAL_MS ||
          !acpi_sdt_integrity_valid(&mAcpiSpmi->Hdr,
                                    EFI_SIGNATURE_32('S', 'P', 'M', 'I'),
                                    sizeof(*mAcpiSpmi)) ||
          mAcpiSpmi->InterfaceType != ACPI_SPMI_INTERFACE_KCS ||
          mAcpiSpmi->Reserved0 != 1 ||
          !acpi_gas_matches(&mAcpiSpmi->BaseAddress, ACPI_GAS_SYSTEM_MEMORY,
                            0, IA64_PDH_DEV5B_BASE + IA64_PDH_BMC_KCS)))) {
        return 0;
    }

    if (!acpi_dsdt_has_bytes(pci0_name, sizeof(pci0_name)) ||
        !acpi_dsdt_has_bytes(s5_name, sizeof(s5_name)) ||
        !(is_460gx ?
          acpi_dsdt_has_bytes(hid_pci_root_eisa, sizeof(hid_pci_root_eisa)) :
          acpi_dsdt_has_bytes(hid_pci_root, sizeof(hid_pci_root) - 1)) ||
        !acpi_dsdt_has_bytes(cid_pci, sizeof(cid_pci) - 1) ||
        !acpi_dsdt_has_bytes(crs_name, sizeof(crs_name)) ||
        !acpi_dsdt_has_bytes(legacy_vga_memory,
                             sizeof(legacy_vga_memory)) ||
        !acpi_dsdt_has_bytes(prt_name, sizeof(prt_name))) {
        return 0;
    }
    /*
     * The zx1 DSDT must carry the SBA0 IOC that encloses PCI0 (HWP0001), and
     * publish the rope-4 root of the riser the board carries.
     */
    if (fw_platform_is_zx1() &&
        (!acpi_dsdt_has_bytes(sba0_name, sizeof(sba0_name)) ||
         !acpi_dsdt_named_byte_is(mAcpiDsdt, mDsdtLba0EnabledName,
                                  fw_platform_zx1_pcix_riser() ? 0 : 0x0fU) ||
         !acpi_dsdt_named_byte_is(mAcpiDsdt, mDsdtPcx4EnabledName,
                                  fw_platform_zx1_pcix_riser() ? 0x0fU : 0) ||
         !acpi_dsdt_named_byte_is(mAcpiDsdt, mDsdtPcx3EnabledName,
                                  fw_vga_pci_bus() == IA64_ZX1_ROPE3_BUS ?
                                  0x0fU : 0) ||
         !acpi_dsdt_named_byte_is(mAcpiDsdt, mDsdtLba0VgaName,
                                  fw_vga_pci_bus() == IA64_ZX1_ROPE3_BUS ?
                                  0 : 0x0fU))) {
        return 0;
    }

    if (!(is_460gx ?
          acpi_ssdt_has_bytes(uar0_name, sizeof(uar0_name)) :
          acpi_ssdt_has_bytes(ser0_name, sizeof(ser0_name)) &&
          acpi_ssdt_has_bytes(ser1_name, sizeof(ser1_name))) ||
        !acpi_ssdt_has_bytes(hid_uart_eisa, sizeof(hid_uart_eisa)) ||
        !acpi_ssdt_has_bytes(ps2_enabled, sizeof(ps2_enabled)) ||
        !acpi_ssdt_has_bytes(sta_name, sizeof(sta_name)) ||
        !acpi_ssdt_named_byte_is(mAcpiSsdt, mSsdtPs2EnabledName,
                                 fw_handoff_i8042_enabled() ? 0x0fU : 0) ||
        (is_460gx &&
         !acpi_ssdt_named_byte_is(mAcpiSsdt, mSsdtCom2EnabledName,
                                  debug_port_present ? 0x0fU : 0)) ||
        !acpi_ssdt_has_bytes(crs_name, sizeof(crs_name))) {
        return 0;
    }
    for (i = 0; i < FW_MAX_CPUS; i++) {
        UINT8 cpu_name[4] = { 'C', 'P', 'U', (UINT8)('0' + i) };

        if (!acpi_ssdt_has_bytes(cpu_name, sizeof(cpu_name)) ||
            !acpi_ssdt_named_byte_is(mAcpiSsdt, mSsdtCpuEnabledNames[i],
                                     i < fw_guest_processor_count() ? 0x0fU : 0)) {
            return 0;
        }
    }

    if (mAcpiFacs->Signature != EFI_SIGNATURE_32('F', 'A', 'C', 'S') ||
        mAcpiFacs->Length != sizeof(*mAcpiFacs) ||
        mAcpiFadt->XFirmwareCtrl != (UINT64)(UINTN)mAcpiFacs ||
        mAcpiFadt->XDsdt != (UINT64)(UINTN)mAcpiDsdt ||
        mAcpiFadt->SciInterrupt !=
            (fw_platform_is_zx1() ? IA64_ZX1_SCI_GSI : ACPI_SCI_IRQ) ||
        mAcpiFadt->SmiCommand !=
            (is_460gx ? IA64_460GX_SMI_CMD_PORT : 0U) ||
        mAcpiFadt->AcpiEnable !=
            (is_460gx ? IA64_460GX_ACPI_ENABLE_CMD : 0U) ||
        mAcpiFadt->AcpiDisable !=
            (is_460gx ? IA64_460GX_ACPI_DISABLE_CMD : 0U) ||
        mAcpiFadt->Pm1aEventBlock != acpi_pm_legacy_block(&pm, pm.Pm1aEvt) ||
        mAcpiFadt->Pm1aControlBlock !=
            acpi_pm_legacy_block(&pm, pm.Pm1aCnt) ||
        mAcpiFadt->PmTimerBlock != acpi_pm_legacy_block(&pm, pm.PmTmr) ||
        mAcpiFadt->Gpe0BlockLength != pm.Gpe0Length ||
        mAcpiFadt->Gpe1BlockLength != pm.Gpe1Length ||
        mAcpiFadt->Gpe1Base != pm.Gpe1Base ||
        !acpi_gas_matches(&mAcpiFadt->XPm1aEventBlock, pm.Space, 32,
                          pm.Pm1aEvt) ||
        !acpi_gas_matches(&mAcpiFadt->XPm1aControlBlock, pm.Space, 16,
                          pm.Pm1aCnt) ||
        !acpi_gas_matches(&mAcpiFadt->XPmTimerBlock, pm.Space, 32,
                          pm.PmTmr) ||
        !acpi_gas_matches(&mAcpiFadt->XGpe0Block, gpe0.SpaceId,
                          gpe0.BitWidth, pm.Gpe0Length ? pm.Gpe0 : 0) ||
        !acpi_gas_matches(&mAcpiFadt->XGpe1Block, gpe1.SpaceId,
                          gpe1.BitWidth, pm.Gpe1Length ? pm.Gpe1 : 0) ||
        (is_460gx &&
         (!acpi_gas_matches(&mAcpiFadt->ResetRegister, ACPI_GAS_SYSTEM_IO, 8,
                            fw_acpi_reset_port()) ||
          mAcpiFadt->ResetValue != fw_acpi_reset_value())) ||
        (mAcpiFadt->Flags & ACPI_FADT_FLAG_PWR_BUTTON) != 0 ||
        ((mAcpiFadt->Flags & ACPI_FADT_FLAG_RESET_REG_SUP) != 0) !=
            is_460gx ||
        (mAcpiFadt->Flags & ACPI_FADT_FLAG_SW_CPU_SLP) == 0 ||
        ((mAcpiFadt->Flags & ACPI_FADT_FLAG_TMR_VAL_EXT) != 0) == is_460gx) {
        return 0;
    }

    {
        BOOLEAN is_460gx = fw_platform_is_460gx();
        UINTN e = 2;

        if (mAcpiXsdt->Entry[0] != (UINT64)(UINTN)mAcpiFadt ||
            mAcpiXsdt->Entry[1] != (UINT64)(UINTN)mAcpiMadt ||
            (numa_tables &&
             (mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiSrat ||
              mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiSlit)) ||
            (is_460gx &&
             mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiHcdp)) {
            return 0;
        }
        if (mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiSsdt ||
            (!is_460gx &&
             mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiSpcr) ||
            (rx2600_tables &&
             (mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiSpmi ||
              mAcpiXsdt->Entry[e++] != (UINT64)(UINTN)mAcpiCpep)) ||
            mAcpiXsdt->Entry[e] !=
                (debug_port_present ? (UINT64)(UINTN)mAcpiDbgp : 0)) {
            return 0;
        }

        e = 2;
        if (mAcpiRsdt->Entry[0] != (UINT32)(UINTN)mAcpiFadt ||
            mAcpiRsdt->Entry[1] != (UINT32)(UINTN)mAcpiMadt ||
            (numa_tables &&
             (mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiSrat ||
              mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiSlit)) ||
            (is_460gx &&
             mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiHcdp)) {
            return 0;
        }
        if (mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiSsdt ||
            (!is_460gx &&
             mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiSpcr) ||
            (rx2600_tables &&
             (mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiSpmi ||
              mAcpiRsdt->Entry[e++] != (UINT32)(UINTN)mAcpiCpep)) ||
            mAcpiRsdt->Entry[e] !=
                (debug_port_present ? (UINT32)(UINTN)mAcpiDbgp : 0)) {
            return 0;
        }
    }

    if (!acpi_gas_matches(&mAcpiSpcr->BaseAddress, console_uart_gas.SpaceId,
                          8, acpi_gas_address(&console_uart_gas)) ||
        mAcpiSpcr->InterruptType != ACPI_SPCR_INTERRUPT_IOSAPIC ||
        mAcpiSpcr->GlobalSystemInterrupt != console_gsi ||
        mAcpiSpcr->BaudRate != ACPI_SPCR_BAUD_115200) {
        return 0;
    }

    if (mAcpiDbgp->InterfaceType != ACPI_DBGP_INTERFACE_16550_FULL ||
        mAcpiDbgp->Reserved[0] != 0 ||
        mAcpiDbgp->Reserved[1] != 0 ||
        mAcpiDbgp->Reserved[2] != 0 ||
        (debug_port_present &&
         !acpi_gas_matches(&mAcpiDbgp->BaseAddress, debug_port_gas.SpaceId,
                           8, acpi_gas_address(&debug_port_gas)))) {
        return 0;
    }

    if (madt_iosapics_end == 0 ||
        (sci_override &&
         (madt_iso->Type != 2 ||
          madt_iso->Length != sizeof(*madt_iso) ||
          madt_iso->Bus != 0 ||
          madt_iso->Source != ACPI_SCI_IRQ ||
          madt_iso->GlobalInterrupt != sci_gsi ||
          madt_iso->Flags != sci_flags)) ||
        (numa_tables &&
         (mAcpiSlit->Localities != 1 || mAcpiSlit->Entry[0] != 10)) ||
        !acpi_hcdp_matches(&console_uart_gas, console_gsi, vga_id)) {
        return 0;
    }
    for (i = 0; i < FW_MAX_CPUS; i++) {
        UINT32 expected_flags = i < fw_guest_processor_count() ? 1 : 0;

        if (mAcpiMadt->Lsapic[i].Type != 7 ||
            mAcpiMadt->Lsapic[i].Length != 12 ||
            mAcpiMadt->Lsapic[i].ProcessorId != i ||
            mAcpiMadt->Lsapic[i].Id != fw_processor_lsapic_id(i) ||
            mAcpiMadt->Lsapic[i].Eid != 0 ||
            mAcpiMadt->Lsapic[i].Flags != expected_flags ||
            (numa_tables &&
             (mAcpiSrat->Processor[i].Length !=
                  sizeof(mAcpiSrat->Processor[i]) ||
              mAcpiSrat->Processor[i].ApicId != fw_processor_lsapic_id(i) ||
              mAcpiSrat->Processor[i].LsapicEid != 0 ||
              mAcpiSrat->Processor[i].Flags != expected_flags))) {
            return 0;
        }
    }
    for (i = 0; numa_tables && i < FW_MEMORY_AFFINITY_MAX; i++) {
        const ACPI_SRAT_MEMORY_AFFINITY *memory = &mAcpiSrat->Memory[i];

        if (memory->Type != 1 ||
            memory->Length != sizeof(*memory) ||
            memory->Reserved0 != 0 ||
            memory->Reserved1 != 0 ||
            memory->Reserved2 != 0) {
            return 0;
        }
        if (i == 0) {
            if (memory->Flags != 1 ||
                acpi_srat_memory_base(memory) != 0 ||
                acpi_srat_memory_length(memory) != mGuestLowRamEnd) {
                return 0;
            }
        } else if (i <= fw_guest_high_ram_count()) {
            UINT64 range_base = fw_guest_high_ram_base(i - 1U);
            UINT64 range_end = fw_guest_high_ram_end(i - 1U);

            if (memory->Flags != 1 ||
                acpi_srat_memory_base(memory) != range_base ||
                acpi_srat_memory_length(memory) != range_end - range_base) {
                return 0;
            }
        } else if (memory->Flags != 0 ||
                   acpi_srat_memory_base(memory) != 0 ||
                   acpi_srat_memory_length(memory) != 0) {
            return 0;
        }
    }

    return 1;
}

