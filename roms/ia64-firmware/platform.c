/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The platform half of the firmware: guest state decoded from the
 * NVRAM defaults record, the SAL procedure set and dispatcher, PCI
 * config-space access, the CPU register / SAL-handoff assembly bridge,
 * and AP bring-up.  Together with efi_memmap.c and platform_tables.c
 * this is the producer side of the SALEFIHANDOFF-shaped platform
 * boundary (fw-platform-handoff.h); firmware.c retains the EFI
 * core (allocator, events, protocol database, services).
 */

#include "fw-base.h"
#include "fw-services.h"
#include "fw-efi-types.h"
#include "fw-acpi.h"
#include "fw-memmap.h"
#include "fw-storage.h"
#include "fw-platform-layout.h"
#include "linker-symbols.h"
#include "fw-platform-handoff.h"
#include "fw-sal-init.h"
#include "fw-timer.h"

typedef struct {
    UINT64 Status;
    UINT64 Value0;
    UINT64 Value1;
    UINT64 Value2;
} SAL_RETURN_VALUE;

#define SAL_STATUS_SUCCESS          0
#define SAL_STATUS_INVALID_ARGUMENT ((UINT64)-2)
#define SAL_STATUS_ERROR            ((UINT64)-3)
#define SAL_STATUS_NO_INFORMATION   ((UINT64)-5)
#define SAL_STATUS_NOT_IMPLEMENTED  ((UINT64)-1)
#define SAL_STATUS_INSUFFICIENT_SCRATCH ((UINT64)-9)
#define SAL_SET_VECTORS             0x01000000ULL
#define SAL_GET_STATE_INFO          0x01000001ULL
#define SAL_GET_STATE_INFO_SIZE     0x01000002ULL
#define SAL_CLEAR_STATE_INFO        0x01000003ULL
#define SAL_MC_RENDEZ               0x01000004ULL
#define SAL_MC_SET_PARAMS           0x01000005ULL
#define SAL_REGISTER_PHYSICAL_ADDR  0x01000006ULL
#define SAL_CACHE_FLUSH             0x01000008ULL
#define SAL_CACHE_INIT              0x01000009ULL
#define SAL_PCI_CONFIG_READ         0x01000010ULL
#define SAL_PCI_CONFIG_WRITE        0x01000011ULL
#define SAL_FREQ_BASE               0x01000012ULL
#define SAL_PHYSICAL_ID_INFO        0x01000013ULL
#define SAL_UPDATE_PAL              0x01000020ULL
#define SAL_FREQ_BASE_PLATFORM      0
#define SAL_FREQ_BASE_ITC           1
#define SAL_FREQ_BASE_RTC           2
#define SAL_UPDATE_PAL_WRITE_FAILURE ((UINT64)-10)

#define SAL_VECTOR_OS_MCA           0
#define SAL_VECTOR_OS_INIT          1
#define SAL_VECTOR_OS_BOOT_RENDEZ   2
#define SAL_VECTOR_COUNT            3
#define SAL_VECTOR_LENGTH_MASK      0xffffffffULL
#define SAL_VECTOR_CHECKSUM_VALID   (1ULL << 32)
#define SAL_VECTOR_CHECKSUM_SHIFT   40
#define SAL_VECTOR_LENGTH_RESERVED_MASK \
    ((((1ULL << 7) - 1) << 33) | (0xffffULL << 48))

#define SAL_PHYSICAL_ENTITY_PAL_PROC 0

#define SAL_MC_PARAM_RENDEZ_INT     1
#define SAL_MC_PARAM_RENDEZ_WAKEUP  2
#define SAL_MC_PARAM_CPE_INT        3
#define SAL_MC_PARAM_COUNT          4

#define SAL_MC_PARAM_MECHANISM_INT  1
#define SAL_MC_PARAM_MECHANISM_MEM  2
#define SAL_MC_OPTION_MASK          0x3ULL

#define SAL_STATE_TYPE_MCA          0
#define SAL_STATE_TYPE_INIT         1
#define SAL_STATE_TYPE_CMC          2
#define SAL_STATE_TYPE_CPE          3
#define SAL_ERROR_RECORD_HEADER_SIZE 40
#define SAL_ERROR_SECTION_HEADER_SIZE 24
#define SAL_ERROR_RECORD_MIN_SIZE \
    (SAL_ERROR_RECORD_HEADER_SIZE + SAL_ERROR_SECTION_HEADER_SIZE)

typedef struct {
    UINT64 Psr;
    UINT64 Rsc;
    UINT64 Dcr;
    UINT64 Iva;
    UINT64 Pta;
    UINT64 Sp;
    UINT64 Bsp;
    UINT64 BspStore;
    UINT64 Rr[8];
    UINT64 Pkr[16];
} IA64_SAL_HANDOFF_PROBE;

#define SAL_RR_PREFERRED_PAGE_SHIFT  12U
#define SAL_RR_FIRST_RID             0x1000U
#define SAL_PTA_DISABLED_VALUE       (15ULL << 2)
#define SAL_RR_VALUE(Rid) \
    (((UINT64)(Rid) << 8) | ((UINT64)SAL_RR_PREFERRED_PAGE_SHIFT << 2))
#define SAL_BACKING_STORE_BASE       (mCpuAssistBase + IA64_FW_EARLY_RSE_OFFSET)
#define SAL_BACKING_STORE_END        (mCpuAssistBase + IA64_FW_EARLY_RSE_END_OFFSET)
#define IA64_REGION6_BASE             0xC000000000000000ULL

static IA64_SAL_HANDOFF_PROBE mSalHandoffProbe;
extern UINT64 mResetFloatingPointDisableBits;
extern UINTN mRuntimePciConfigWindow;
extern BOOLEAN mVirtualAddressMapApplied;
extern UINTN fw_sal_handoff_probe(EFI_HANDLE ImageHandle,
                                  EFI_SYSTEM_TABLE *SystemTable);
void fw_set_mem(VOID *Buffer, UINTN Size, UINT8 Value);

UINT64                        mGuestRamSize = FW_LOW_RAM_LIMIT;
/* ACPI staging base; placement decided in efi_init_memory_map (quirk). */
UINT64                        mAcpiRegionBase = FW_LOW_ACPI_ISLAND_BASE;
UINT64                        mGuestLowRamEnd = FW_LOW_RAM_LIMIT;
static UINTN                  mProcessorCount = 1;
static UINTN                  mSocketCount = 1;
static UINTN                  mCoresPerSocket = 1;
static UINTN                  mThreadsPerCore = 1;
/* What the flash stage probed: installed DRAM and the core chipset. */
static UINT64                 mChipsetProbed = IA64_FW_CHIPSET_DERIVE;
/* Bit n: the processor with LID id n has checked in (boot processor too). */
static volatile UINT64        mProcessorIdsSeen;
/* mProcessorIdsSeen when the rendezvous ended: what the tables publish. */
static UINT64                 mProcessorIds = 1;
/* Processors that waited for the release but did not check in in time. */
static UINT64                 mProcessorIdsLate;

extern char __fw_image_start[];
extern char _start[];

/*
 * The PS/2 controller: an i8042 answers the controller self-test (command
 * AAh) with 55h on its data port; open bus does not.  Probed once, on the
 * first question, since the console and pointer code ask repeatedly.
 */
static UINT8 mI8042Present = 2;

/*
 * The ACPI fixed-hardware block.  On the 460GX board it is the 82468GX
 * IFB's, which this firmware programs to A00h below, and the FADT names the
 * IFB's SMI command port and the RST_CNT reset register at CF9h as the
 * vendor FADT does.  On zx1 it sits in the PDH (IA64_PDH_ACPI_PM_BASE), and
 * the platform resets through the Dillon's control register.
 */
UINT64 fw_acpi_pm_io_base(void)
{
    return IA64_460GX_ACPI_PM_IO_BASE;
}

UINT64 fw_acpi_pm1_cnt_address(void)
{
    return fw_platform_is_zx1() ?
           IA64_PDH_ACPI_PM_BASE + IA64_PDH_ACPI_PM1_CNT :
           LEGACY_IO_BASE + IA64_460GX_ACPI_PM_IO_BASE + ACPI_PM1_CNT_OFFSET;
}

/* SLP_TYP of _S5 in dsdt-pci-root-zx1.asl and dsdt-pci-root.asl. */
UINT8 fw_acpi_s5_slp_typ(void)
{
    return fw_platform_is_zx1() ? 5U : 4U;
}

UINT64 fw_acpi_reset_port(void)
{
    return IA64_460GX_RESET_CONTROL_PORT;
}

UINT8 fw_acpi_reset_value(void)
{
    return IA64_460GX_RESET_CONTROL_VALUE;
}

/*
 * The store that resets the platform: (old & Keep) | Value, Wide as eight
 * bytes.  zx1 does what rx2600_231.bin's ResetSystem does (a one-byte read,
 * an eight-byte store, IA64_PDH_DILLON_RESET_KEEP).
 */
void fw_platform_reset_register(UINT64 *Address, UINT8 *Value, UINT8 *Keep,
                                BOOLEAN *Wide)
{
    if (fw_platform_is_zx1()) {
        *Address = IA64_PDH_DILLON_BASE + IA64_PDH_DILLON_CONTROL;
        *Value = IA64_PDH_DILLON_RESET;
        *Keep = IA64_PDH_DILLON_RESET_KEEP;
        *Wide = 1;
    } else {
        *Address = LEGACY_IO_BASE + IA64_460GX_RESET_CONTROL_PORT;
        *Value = IA64_460GX_RESET_CONTROL_VALUE;
        *Keep = 0;
        *Wide = 0;
    }
}

/*
 * The IFB's SCIRC (45h) leaves the SCI on IRQ9 (SSDM 11.1.10), whose input
 * is identity-mapped, but the SCI there is "active high level" (SSDM 16.2.3)
 * and an OS takes the FADT's SCI_INT as active low.  An override is "also
 * necessary when an identity mapped interrupt input has a non-standard
 * polarity" (ACPI 2.0 5.2.10.8); the vendor MADT gives the same flags.
 */
BOOLEAN fw_acpi_sci_override(UINT32 *Gsi, UINT16 *Flags)
{
    if (!fw_platform_is_460gx()) {
        return 0;
    }
    *Gsi = ACPI_SCI_IRQ;
    *Flags = ACPI_MADT_INTI_ACTIVE_HIGH | ACPI_MADT_INTI_LEVEL;
    return 1;
}

/*
 * The GART SRAM is optional and no pin reports it (Datasheet p.2-12), so it
 * is found by writing an entry and reading it back, as the vendor firmware
 * does (`sal_b` 4B6750).  A board without it gets AGPSIZ bit 4 (SRAM I/O
 * off) and no aperture: "The GXB will fully work when there is no SRAM"
 * (SSDM 7.1.1).
 */
static BOOLEAN fw_platform_gart_sram_present(void)
{
    UINT64 base = IA64_460GX_GART_SRAM_BASE;
    volatile UINT32 *entry;     /* an SRAM cell on the GXB, not DRAM */
    BOOLEAN present;

    if (fw_data_translation_enabled()) {
        base |= IA64_REGION6_BASE;
    }
    entry = (volatile UINT32 *)(UINTN)base;     /* each access reaches it */
    *entry = 0x5a5a5aU;
    present = (*entry & 0xffffffU) == 0x5a5a5aU;
    *entry = 0;
    return present;
}

/*
 * Give the 460GX's expander ports their bus numbers, as POST does before it
 * scans them: each port claims configuration cycles for the bus range
 * [BUSNO, SUBNO] (SSDM 2.3.1).  The ports sit on bus CBN (programmed to EEh
 * before this runs) at the device numbers of Table 2-1: 12h and 13h are
 * the two WXBs, 14h the GXB.  Port 10h is the compatibility bus, bus 0
 * whatever its pair says.  The numbers are the ones this firmware's DSDT
 * reports for the roots; the chipset's PCIS windows stay unprogrammed so
 * the DRAM band keeps the layout the memory map describes.  Then the GXB's
 * function 1 gets its AGP aperture, 256 MB from BAPBASE, in the variable
 * gap below the PCI windows (SSDM 7.2.1).
 */
void fw_platform_init_expander_ports(void)
{
    static const struct {
        UINT8 Device;
        UINT8 Bus;
    } ports[] = {
        { 0x12, IA64_460GX_WXB0_BUS },
        { 0x13, IA64_460GX_WXB1_BUS },
        { 0x14, IA64_460GX_GXB_BUS },
    };
    UINTN i;

    if (!fw_platform_is_460gx()) {
        return;
    }
    for (i = 0; i < FW_ARRAY_SIZE(ports); i++) {
        pci_config_write_value(0, IA64_460GX_CBN_BUS, ports[i].Device, 0,
                               0x48, 1, ports[i].Bus);
        pci_config_write_value(0, IA64_460GX_CBN_BUS, ports[i].Device, 0,
                               0x49, 1, ports[i].Bus);
    }
    if (!fw_platform_gart_sram_present()) {
        pci_config_write_value(0, IA64_460GX_CBN_BUS, 0x14, 1, 0xa2, 1, 0x10);
        return;
    }
    pci_config_write_value(0, IA64_460GX_CBN_BUS, 0x14, 1, 0xa2, 1, 0x09);
    pci_config_write_value(0, IA64_460GX_CBN_BUS, 0x14, 1, 0x98, 4,
                           (UINT32)IA64_460GX_AGP_APERTURE_BASE);
    pci_config_write_value(0, IA64_460GX_CBN_BUS, 0x14, 1, 0x9c, 4,
                           IA64_460GX_AGP_APERTURE_BASE >> 32);
}

/*
 * What the i2000's POST sets beside the plan (fw_platform_pci_plan): the
 * first hot-plug controller's write-once subsystem ID (POST 494Fh; the second
 * one keeps 0), the PID's SERR, and HST_EN, which lets the SMBus controller
 * run commands (SSDM 14.2.12).
 */
#define SDV_IHPC_ID            0x123f8086U
#define SDV_SMBUS_ID           0x76038086U
#define SDV_SMBUS_HOSTCFG      0x40U
#define SDV_SMBUS_HST_EN       0x01U

void fw_platform_init_460gx_pci(void)
{
    if (!fw_platform_is_460gx()) {
        return;
    }
    if (pci_config_read_value(0, IA64_460GX_WXB0_BUS, IA64_460GX_IHPC_SLOT, 0,
                              0, 4) == SDV_IHPC_ID) {
        pci_config_write_value(0, IA64_460GX_WXB0_BUS, IA64_460GX_IHPC_SLOT,
                               0, 0x2c, 4, SDV_IHPC_ID);
    }
    if (pci_config_read_value(0, 0, IA64_460GX_IFB_SLOT,
                              IA64_460GX_IFB_SMBUS_FUNCTION, 0, 4) ==
        SDV_SMBUS_ID) {
        pci_config_write_value(0, 0, IA64_460GX_IFB_SLOT,
                               IA64_460GX_IFB_SMBUS_FUNCTION,
                               SDV_SMBUS_HOSTCFG, 1, SDV_SMBUS_HST_EN);
    }
    pci_config_write_value(0, 0, IA64_460GX_PID_SLOT, 0, 0x04, 2, 0x0107);
}

/*
 * The legacy I/O block, uncacheable, for SALE_PMI's physical accesses to the
 * IFB; 0 on a board whose PMI pin has no source.
 */
UINT64 mFwSalPmiIoBase;

/*
 * The board's LPC47B27x comes out of reset with every logical device
 * inactive (datasheet Table 20-1).  Program it as the vendor's chipset-init
 * script does (bios130.BIN 0x2c85a0, 0x2c8bd0): 16-bit address
 * qualification (CR24 = 44h), the runtime block at 800h, UART1 at 3F8h on
 * IRQ 4 and the keyboard on IRQ 1.  The mouse IRQ (72h) is 12, which our
 * ACPI tables report; the vendor script leaves it clear.
 */
#define FW_SIO_CONFIG_PORT 0x2e
#define FW_SIO_ENTER_KEY   0x55
#define FW_SIO_EXIT_KEY    0xaa

static void fw_platform_init_super_io(void)
{
    static const UINT8 writes[][2] = {
        { 0x24, 0x44 },
        { 0x07, 0x0a }, { 0x60, 0x08 }, { 0x61, 0x00 }, { 0x30, 0x01 },
        { 0x07, 0x04 }, { 0x60, IA64_460GX_COM1_IO_BASE >> 8 },
        { 0x61, IA64_460GX_COM1_IO_BASE & 0xff },
        { 0x70, IA64_460GX_COM1_IRQ }, { 0x30, 0x01 },
        { 0x07, 0x07 }, { 0x70, 0x01 }, { 0x72, 0x0c }, { 0x30, 0x01 },
    };
    volatile UINT8 *index =
        (volatile UINT8 *)(UINTN)(LEGACY_IO_BASE + FW_SIO_CONFIG_PORT);
    volatile UINT8 *data = index + 1;
    UINTN i;

    *index = FW_SIO_ENTER_KEY;
    for (i = 0; i < FW_ARRAY_SIZE(writes); i++) {
        *index = writes[i][0];
        *data = writes[i][1];
    }
    *index = FW_SIO_EXIT_KEY;
}

/*
 * The vendor firmware's chipset-init pokes for the IFB's ACPI block, in its
 * order (bios130.BIN 0x2c7a80): ACPI Enable off, ACPI Base A00h, ACPI Enable
 * on.  Then the APMC SMI its SAL_B enables (run-time 0x3FF17CE0: APMC_EN,
 * then SMI_EN): the block's SCI_EN stays clear until the OS writes
 * ACPI_ENABLE to the SMI command port and SALE_PMI sets it.  The vendor
 * script (0x2c7b80) also opens the flash for writes.
 */
void fw_platform_init_south_bridge(void)
{
    volatile UINT16 *glbctl;

    if (!fw_platform_is_460gx()) {
        return;
    }
    pci_config_write_value(0, 0, IA64_460GX_IFB_SLOT,
                           IA64_460GX_IFB_LPC_FUNCTION, 0x44, 1, 0);
    pci_config_write_value(0, 0, IA64_460GX_IFB_SLOT,
                           IA64_460GX_IFB_LPC_FUNCTION, 0x40, 4,
                           IA64_460GX_ACPI_PM_IO_BASE);
    pci_config_write_value(0, 0, IA64_460GX_IFB_SLOT,
                           IA64_460GX_IFB_LPC_FUNCTION, 0x44, 1, 1);
    /* BIOS_WEN, so that the variable store can write the flash (4Eh). */
    pci_config_write_value(0, 0, IA64_460GX_IFB_SLOT,
                           IA64_460GX_IFB_LPC_FUNCTION, 0x4e, 2, 0x000c);
    mFwSalPmiIoBase = (1ULL << 63) | LEGACY_IO_BASE;
    glbctl = (volatile UINT16 *)(UINTN)(LEGACY_IO_BASE +
                                        IA64_460GX_ACPI_PM_IO_BASE +
                                        IA64_460GX_ACPI_GLBCTL_OFFSET);
    *glbctl |= IA64_460GX_GLBCTL_APMC_EN;
    *glbctl |= IA64_460GX_GLBCTL_SMI_EN;
    fw_platform_init_super_io();
}

/*
 * How long the presence probe waits for each step.  A machine without an
 * i8042 (zx1 by default) spends it twice at POST, so it stays short; a real
 * controller answers its self-test within milliseconds.
 */
#define I8042_PROBE_TIMEOUT_US 100000ULL

BOOLEAN fw_handoff_i8042_enabled(void)
{
    if (mI8042Present == 2) {
        volatile UINT8 *status = (volatile UINT8 *)(UINTN)PS2_STATUS_PORT;
        volatile UINT8 *data = (volatile UINT8 *)(UINTN)PS2_DATA_PORT;
        UINT64 start;
        UINTN limit;

        mI8042Present = 0;
        start = fw_read_itc();
        while ((*status & PS2_STATUS_IBF) != 0 &&
               !fw_wait_expired(start, I8042_PROBE_TIMEOUT_US)) {
        }
        if ((*status & PS2_STATUS_IBF) == 0) {
            /*
             * Stop both ports and drain stale output before asking, so that
             * no scan code comes in place of the answer.
             */
            (void)ps2_write_command(PS2_CMD_KBD_DISABLE);
            (void)ps2_write_command(PS2_CMD_AUX_DISABLE);
            (void)ps2_wait_input_clear();
            for (limit = 0; limit < 16 && (*status & PS2_STATUS_OBF); limit++) {
                (void)*data;
            }
            *status = 0xaa;
            start = fw_read_itc();
            for (;;) {
                BOOLEAN expired = fw_wait_expired(start,
                                                  I8042_PROBE_TIMEOUT_US);

                if (*status & PS2_STATUS_OBF) {
                    mI8042Present = *data == 0x55;
                    break;
                }
                if (expired) {
                    break;
                }
            }
        }
    }
    return mI8042Present != 0;
}

/*
 * The I/O SAPIC at FEC0_0000 with the ISA inputs: the 460GX board's PID.
 * The rx2600 has no such controller and no ISA (capture ACPI-7); on zx1 it
 * is the board's stand-in for the PS/2 controller of i8042=on.
 */
BOOLEAN fw_platform_isa_iosapic_present(void)
{
    return !fw_platform_is_zx1() || fw_handoff_i8042_enabled();
}

/*
 * The debug UART: a 16550 at the board's debug port (COM2 on the 460GX
 * board, UART1 of the PDH on zx1, which the rx2600's DBGP names) keeps what
 * is written to its scratch register (offset 7); open bus keeps nothing.
 * Zero means no debug port.
 */
UINT64 fw_handoff_debug_port_base(void)
{
    static UINT64 base = ~0ULL;

    if (base == ~0ULL) {
        UINT64 window = fw_platform_is_460gx()
            ? LEGACY_IO_BASE + IA64_460GX_COM2_IO_BASE
            : IA64_PDH_UART_BASE + IA64_PDH_UART_STRIDE;
        volatile UINT8 *scratch = (volatile UINT8 *)(UINTN)(window + 7);

        *scratch = 0xa5;
        base = *scratch == 0xa5 ? window : 0;
        if (base != 0) {
            *scratch = 0x5a;
            base = *scratch == 0x5a ? window : 0;
        }
    }
    return base;
}

/*
 * The console UART and the debug port as ACPI describes them: the 460GX
 * board's are legacy I/O ports (System I/O GAS, the port number); the zx1
 * machine's are memory-mapped (System Memory GAS, the address).
 */
BOOLEAN fw_console_uart_io_port(UINT64 *Port)
{
    if (!fw_platform_is_460gx()) {
        return 0;
    }
    *Port = IA64_460GX_COM1_IO_BASE;
    return 1;
}

BOOLEAN fw_debug_port_io_port(UINT64 *Port)
{
    if (!fw_platform_is_460gx() || fw_handoff_debug_port_base() == 0) {
        return 0;
    }
    *Port = IA64_460GX_COM2_IO_BASE;
    return 1;
}

void fw_platform_set_probed(UINT64 RamSize, UINT64 Chipset)
{
    mGuestRamSize = RamSize & ~0xfffULL;
    mChipsetProbed = Chipset;
    mGuestLowRamEnd = fw_guest_low_ram_end();
}


/* FW_RAM_RANGE lives in fw-acpi.h. */

static FW_RAM_RANGE           mGuestHighRam[FW_HIGH_RAM_RANGE_MAX];
static UINTN                  mGuestHighRamCount;

/* The firmware defaults record the machine seeds into the NVRAM store. */
static const IA64NvramDefaults *fw_nvram_defaults(void)
{
    const IA64NvramDefaults *defaults =
        (const IA64NvramDefaults *)(fw_nvram_image() +
                                    IA64_NVRAM_DEFAULTS_OFFSET);

    if (defaults->Magic != IA64_NVRAM_DEFAULTS_MAGIC ||
        defaults->Version == 0 ||
        defaults->Version > IA64_NVRAM_DEFAULTS_VERSION) {
        return 0;
    }
    return defaults;
}

BOOLEAN fw_handoff_vga_console_primary(void)
{
    const IA64NvramDefaults *defaults = fw_nvram_defaults();

    return defaults != 0 && defaults->ConsolePolicy == IA64_FW_CONSOLE_VGA;
}

UINT64 fw_handoff_map_quirk_disable(void)
{
    const IA64NvramDefaults *defaults = fw_nvram_defaults();

    return defaults != 0 ? (defaults->MapQuirkDisable & IA64_FW_QUIRK_ALL) : 0;
}

BOOLEAN fw_handoff_ide_dma_enabled(void)
{
    const IA64NvramDefaults *defaults = fw_nvram_defaults();

    return defaults == 0 || defaults->IdeDmaEnabled != 0;
}

UINT16 fw_handoff_boot_timeout(void)
{
    const IA64NvramDefaults *defaults = fw_nvram_defaults();

    return defaults != 0 ? (UINT16)defaults->BootTimeout
                         : IA64_FW_BOOT_TIMEOUT_WAIT_FOREVER;
}


UINT64 fw_guest_low_ram_end(void)
{
    UINT64 top = fw_platform_is_zx1() ? IA64_ZX1_MEMORY0_END : FW_LOW_RAM_LIMIT;

    return mGuestRamSize > top ? top : mGuestRamSize;
}

UINT64 fw_guest_ram_size(void)
{
    return mGuestRamSize;
}

static void fw_add_guest_high_ram_range(UINT64 Base, UINT64 Limit,
                                        UINT64 *Remaining)
{
    FW_RAM_RANGE *range;
    UINT64 size;
    UINT64 end;

    if (mGuestHighRamCount >= FW_HIGH_RAM_RANGE_MAX ||
        Remaining == NULL || *Remaining == 0 || Limit <= Base) {
        return;
    }

    size = *Remaining < Limit - Base ? *Remaining : Limit - Base;
    end = Base + size;

    range = &mGuestHighRam[mGuestHighRamCount++];
    range->Base = Base;
    range->End = end;
    *Remaining -= size;
}

void fw_init_guest_high_ram_ranges(UINT64 RamSize)
{
    UINT64 remaining;
    UINTN i;

    mGuestHighRamCount = 0;
    for (i = 0; i < FW_HIGH_RAM_RANGE_MAX; i++) {
        mGuestHighRam[i].Base = 0;
        mGuestHighRam[i].End = 0;
    }

    remaining = RamSize > mGuestLowRamEnd ? RamSize - mGuestLowRamEnd : 0;
    if (fw_platform_is_zx1()) {
        /*
         * The mio fills Memory1 at 0x40_4000_0000 before Memory2 at 4 GiB
         * (mio ERS 2.1); the ranges are listed in address order.  Keep in
         * lockstep with longspeak_map_low_ram() in hw/ia64/longspeak.c.
         */
        UINT64 memory1 = remaining < IA64_ZX1_MEMORY1_SIZE
                         ? remaining : IA64_ZX1_MEMORY1_SIZE;
        UINT64 memory2 = remaining - memory1;

        fw_add_guest_high_ram_range(IA64_ZX1_MEMORY2_BASE,
                                    IA64_ZX1_MEMORY2_END, &memory2);
        fw_add_guest_high_ram_range(IA64_ZX1_MEMORY1_BASE,
                                    IA64_ZX1_MEMORY1_BASE +
                                    IA64_ZX1_MEMORY1_SIZE, &memory1);
        return;
    }
    /*
     * Match real 460GX: low DRAM is contiguous from 0 to the PCI/MMIO aperture
     * (mGuestLowRamEnd), and anything displaced by the top-of-memory gap is
     * remapped ABOVE 4 GiB.  There is no sub-4 GiB DRAM island above the
     * aperture.
     */
    fw_add_guest_high_ram_range(FW_FIRMWARE_ADDRESS_SPACE_END,
                                ~0ULL, &remaining);
}

UINTN fw_guest_processor_count(void)
{
    return mProcessorCount;
}

UINTN fw_guest_socket_count(void)
{
    return mSocketCount;
}

UINTN fw_guest_cores_per_socket(void)
{
    return mCoresPerSocket;
}

UINTN fw_guest_threads_per_core(void)
{
    return mThreadsPerCore;
}

UINTN fw_guest_high_ram_count(void)
{
    return mGuestHighRamCount;
}

UINT64 fw_guest_high_ram_base(UINTN Index)
{
    return Index < mGuestHighRamCount ? mGuestHighRam[Index].Base : 0;
}

UINT64 fw_guest_high_ram_end(UINTN Index)
{
    return Index < mGuestHighRamCount ? mGuestHighRam[Index].End : 0;
}

UINT64 fw_guest_high_ram_total(void)
{
    UINT64 total = 0;
    UINTN i;

    for (i = 0; i < mGuestHighRamCount; i++) {
        total += mGuestHighRam[i].End - mGuestHighRam[i].Base;
    }
    return total;
}

UINT64 fw_boot_stack_top(void)
{
    UINT64 low_ram_end;

    /*
     * The entry trampoline initially uses the minimum-machine stack.  Only
     * move it after validating the machine handoff, since this function is
     * itself called on that bootstrap stack.
     */
    low_ram_end = fw_guest_low_ram_end();
    if (low_ram_end < IA64_FW_LOW_RAM_MIN) {
        return IA64_FW_LOW_RAM_MIN;
    }
    return low_ram_end & ~(IA64_EFI_MEMORY_ALIGN - 1U);
}







/* IDE bus-master DMA policy; moves to the NVRAM defaults block next. */


/*
 * The PAL_PROC address PAL handed the boot processor at SALE_ENTRY (GR34),
 * stored by start_after_pal.
 */
UINT64 mFwResetPalProc;

/*
 * What the PAL emulation's firmware assists need to know about this image
 * (IA64_PAL_FIRMWARE_REGISTER, hw/ia64/ia64_vpc_abi.h): its code, the IVT,
 * the SAL runtime stubs and dispatch block, and the CPU-assist region.  The
 * boot processor fills it before it releases the others; each processor
 * registers it itself.
 */
static UINT64 mFwRegistration[IA64_FW_REGISTRATION_SIZE / 8]
    __attribute__((aligned(16)));

UINT64 fw_pal_call_at(UINT64 Entry, UINT64 Index, UINT64 Arg1, UINT64 Arg2,
                      UINT64 Arg3, UINT64 *Results);
UINT64 fw_pal_stacked_call_at(UINT64 Entry, UINT64 Index, UINT64 Arg1,
                              UINT64 Arg2, UINT64 Arg3, UINT64 *Results);

#define FW_PAL_COPY_INFO 0x01e
#define FW_PAL_COPY_PAL  0x100

/*
 * The platform clock of SAL_FREQ_BASE is the processor's input clock, to
 * which PAL_FREQ_RATIOS relates the processor and the ITC (SDM Vol. 2
 * PAL_FREQ_RATIOS).  The board generates it, so PAL_FREQ_BASE answers -1.
 */
UINT64 mFwPlatformBaseFrequency;
UINT64 mFwItcFrequency;

/*
 * PAL_PROC in RAM: PAL's copy of itself in the image's first page, what
 * every PAL call of this firmware and the SAL system table use.
 */
UINT64 mFwPalProc;

/*
 * SAL 3.2.3 step 9: copy PAL into RAM.  The boot processor asks PAL for the
 * buffer it needs (PAL_COPY_INFO) and has it copied (PAL_COPY_PAL, processor
 * 0); every other processor makes the same call with processor 1, which
 * installs the copy's entry in that processor without copying again.  If
 * PAL refuses, the firmware keeps calling the PAL_PROC it got at reset.
 */
BOOLEAN fw_platform_install_pal(UINT64 Processor, UINT64 ResetPalProc)
{
    UINT64 results[3];
    UINT64 buffer = (UINTN)fw_pal_buffer;

    if (ResetPalProc == 0) {
        return 0;
    }
    if (Processor == 0) {
        mFwPalProc = ResetPalProc;
        if (fw_pal_call_at(ResetPalProc, FW_PAL_COPY_INFO, 0, 0, 0,
                           results) != 0 ||
            results[0] > IA64_FW_PAL_BUFFER_SIZE || results[1] == 0 ||
            (buffer & (results[1] - 1)) != 0) {
            return 0;
        }
    }
    if (fw_pal_stacked_call_at(ResetPalProc, FW_PAL_COPY_PAL, buffer,
                               IA64_FW_PAL_BUFFER_SIZE, Processor,
                               results) != 0 ||
        results[0] >= IA64_FW_PAL_BUFFER_SIZE) {
        return 0;
    }
    if (Processor == 0) {
        mFwPalProc = buffer + results[0];
    }
    return 1;
}

/*
 * What the TLB miss handlers of the IVT know about physical addresses
 * (FW_INSERT_IDENTITY_TC in entry.S).  A size of 0 ends the list of RAM.
 */
struct {
    UINT64 UnimplementedBits;
    struct {
        UINT64 Base;
        UINT64 Size;
    } Ram[2 + FW_HIGH_RAM_RANGE_MAX + 1];
} fw_identity_map;

#define FW_PAL_VM_SUMMARY   0x008

void fw_init_identity_map(void)
{
    UINT64 results[3];
    UINT64 vga_end = VGA_LEGACY_FB_BASE + VGA_LEGACY_FB_SIZE;
    UINTN count = 0;
    UINTN i;

    fw_identity_map.UnimplementedBits = 0;
    if (fw_pal_call_at(mFwPalProc, FW_PAL_VM_SUMMARY, 0, 0, 0,
                       results) == 0) {
        /* vm_info_1.phys_add_size (SDM Vol. 2 PAL_VM_SUMMARY). */
        fw_identity_map.UnimplementedBits =
            ~0ULL << ((results[0] >> 1) & 0x7f);
    }

    fw_identity_map.Ram[count].Base = 0;
    fw_identity_map.Ram[count++].Size = VGA_LEGACY_FB_BASE;
    fw_identity_map.Ram[count].Base = vga_end;
    fw_identity_map.Ram[count++].Size = mGuestLowRamEnd - vga_end;
    for (i = 0; i < mGuestHighRamCount; i++) {
        fw_identity_map.Ram[count].Base = mGuestHighRam[i].Base;
        fw_identity_map.Ram[count++].Size =
            mGuestHighRam[i].End - mGuestHighRam[i].Base;
    }
    fw_identity_map.Ram[count].Size = 0;
}

void fw_init_platform_base_frequency(void)
{
    mFwPlatformBaseFrequency = fw_platform_is_zx1() ?
        IA64_ZX1_BUS_CLOCK_HZ : IA64_460GX_BUS_CLOCK_HZ;
}

FW_SAL_INIT_BLOCK mFwSalInit;
extern UINT8 fw_sal_init[];
extern UINT8 fw_sal_pmi[];

#define FW_PAL_MC_REGISTER_MEM 0x01b
#define FW_PAL_PMI_ENTRYPOINT  0x020

_Static_assert(IA64_FW_AP_RELEASE_OFFSET + IA64_FW_AP_RELEASE_SIZE +
               IA64_FW_MINSTATE_GUARD <= IA64_FW_MINSTATE_OFFSET &&
               IA64_FW_MINSTATE_END_OFFSET + IA64_FW_MINSTATE_GUARD <=
               IA64_FW_DEBUG_STACK_OFFSET,
               "min-state areas too close to other data");

static UINT64 fw_own_processor_id(void)
{
    UINT64 lid;

    __asm__ volatile ("mov %0 = cr.lid;;" : "=r"(lid) : : "memory");
    return (lid >> 24) & 0xff;
}

/* Physical and uncached, as SAL must access the area (SAL spec 3.3.2). */
static volatile UINT64 *fw_minstate_area(UINT64 ProcessorId)
{
    return (volatile UINT64 *)(UINTN)((mCpuAssistBase +
                                       IA64_FW_MINSTATE_OFFSET +
                                       ProcessorId * IA64_FW_MINSTATE_SIZE) |
                                      (1ULL << 63));
}

/*
 * SAL spec 245359-007 5.1: every processor registers a min-state save area
 * with PAL for PALE_INIT, uncacheable (SDM Vol. 2 11.3.2.4).  OsOwned is
 * clear while the processor waits in SAL boot rendezvous, where an INIT
 * returns at once.
 */
void fw_platform_register_minstate(BOOLEAN OsOwned)
{
    UINT64 id = fw_own_processor_id();
    volatile UINT64 *area;
    UINTN i;

    if (id >= IA64_VPC_MAX_CPUS) {
        return;
    }
    area = fw_minstate_area(id);
    for (i = 0; i < 1024 / 8; i++) {
        area[i] = 0;
    }
    area[IA64_FW_MINSTATE_SAL_INIT_OFF / 8] = (UINTN)fw_sal_init;
    area[IA64_FW_MINSTATE_OS_OWNED_OFF / 8] = OsOwned;
    /* SAL_INIT resumes a rendezvous processor before the SAL tables exist. */
    mFwSalInit.PalProc = mFwPalProc;
    (void)fw_pal_call_at(mFwPalProc, FW_PAL_MC_REGISTER_MEM,
                         (UINTN)area, 0, 0, NULL);
}

/* SALE_PMI, on every processor (SAL spec 245359-007 3.2.3 step 12, 6.2). */
void fw_platform_register_pmi(void)
{
    (void)fw_pal_call_at(mFwPalProc, FW_PAL_PMI_ENTRYPOINT,
                         (UINTN)fw_sal_pmi, 0, 0, NULL);
}

static void fw_platform_set_os_owned(BOOLEAN OsOwned)
{
    UINT64 id = fw_own_processor_id();

    if (id < IA64_VPC_MAX_CPUS) {
        fw_minstate_area(id)[IA64_FW_MINSTATE_OS_OWNED_OFF / 8] = OsOwned;
    }
}

BOOLEAN fw_platform_register_processor(UINT64 ResetPalProc)
{
    return ResetPalProc != 0 &&
           fw_pal_call_at(ResetPalProc, IA64_PAL_FIRMWARE_REGISTER,
                          (UINTN)mFwRegistration, sizeof(mFwRegistration),
                          0, NULL) == 0;
}

BOOLEAN fw_platform_register_firmware(UINT64 CpuAssistBase)
{
    mFwRegistration[IA64_FW_REGISTRATION_MAGIC_OFF / 8] =
        IA64_FW_REGISTRATION_MAGIC;
    mFwRegistration[IA64_FW_REGISTRATION_IMAGE_BASE_OFF / 8] =
        (UINTN)__fw_image_start;
    mFwRegistration[IA64_FW_REGISTRATION_IMAGE_SIZE_OFF / 8] =
        IA64_FW_CODE_SIZE;
    mFwRegistration[IA64_FW_REGISTRATION_IVT_OFF / 8] = (UINTN)__fw_ivt;
    mFwRegistration[IA64_FW_REGISTRATION_SAL_ENTRY_OFF / 8] =
        (UINTN)sal_runtime_entry;
    mFwRegistration[IA64_FW_REGISTRATION_SAL_RETURN_OFF / 8] =
        (UINTN)sal_runtime_return;
    mFwRegistration[IA64_FW_REGISTRATION_SAL_BLOCK_OFF / 8] =
        (UINTN)sal_dispatch_block;
    mFwRegistration[IA64_FW_REGISTRATION_ASSIST_OFF / 8] = CpuAssistBase;
    return fw_platform_register_processor(mFwResetPalProc);
}

/*
 * Release the application processors, which the flash stage parks until
 * the shadow's data is ready, and wait for them to check in.  Real SAL
 * rendezvouses its processors the same way (SAL 3.2.3), and bounds the wait
 * (the E8870 generic SAL_A reports "AP Timeout Expired").
 *
 * The release is an IPI to every processor id this firmware supports.
 * The processor interrupt block ignores an IPI to an id that no processor
 * has, so the boot processor does not need to know which ids exist.  It
 * does know which processors wait for the release: they mark themselves in
 * the release block's present word, which the boot processor's reset entry
 * cleared.  So the wait ends when every marked processor has checked in,
 * bounded by FW_AP_CHECKIN_LIMIT_100NS.  It also lasts at least
 * FW_AP_CHECKIN_WINDOW_100NS after the release and after each check-in, for
 * a processor that started to wait only after the release; a machine with
 * one processor therefore moves on after 20 ms.
 */
#define FW_AP_CHECKIN_WINDOW_100NS 200000ULL      /* 20 ms */
#define FW_AP_CHECKIN_LIMIT_100NS  50000000ULL    /* 5 s */

static void fw_platform_rendezvous_processors(void)
{
    volatile UINT64 *release =
        (volatile UINT64 *)(UINTN)IA64_FW_AP_RELEASE_BLOCK;
    UINT64 all_ids = (1ULL << FW_MAX_CPUS) - 1U;
    UINT64 own_id;
    UINT64 start;
    UINT64 now;
    UINT64 window_end;
    UINT64 present;
    UINT64 seen;
    UINT64 last_seen;
    UINTN id;

    __asm__ volatile ("mov %0 = cr.lid;;" : "=r"(own_id) : : "memory");
    own_id = (own_id >> 24) & 0xff;
    if (own_id < FW_MAX_CPUS) {
        __sync_fetch_and_or(&mProcessorIdsSeen, 1ULL << own_id);
    }

    /* The shadow's reset entry; its first page is PAL's buffer. */
    release[0] = (UINT64)(UINTN)_start;
    release[1] = mGuestLowRamEnd;
    for (id = 0; id < FW_MAX_CPUS; id++) {
        if (id != own_id) {
            volatile UINT64 *ipi = (volatile UINT64 *)(UINTN)
                (FW_LOCAL_SAPIC_BASE + ((UINT64)id << 12));

            *ipi = IA64_FW_AP_RELEASE_VECTOR;
        }
    }

    start = fw_read_itc();
    window_end = start + FW_AP_CHECKIN_WINDOW_100NS * fw_itc_ticks_per_100ns;
    last_seen = mProcessorIdsSeen;
    for (;;) {
        __asm__ volatile ("mf;;" : : : "memory");
        seen = mProcessorIdsSeen;
        present = release[IA64_FW_AP_PRESENT_OFF / 8];
        now = fw_read_itc();
        if (seen != last_seen) {
            last_seen = seen;
            window_end = now +
                FW_AP_CHECKIN_WINDOW_100NS * fw_itc_ticks_per_100ns;
        }
        if (now >= window_end && (present & all_ids & ~seen) == 0) {
            break;
        }
        if (now - start >= FW_AP_CHECKIN_LIMIT_100NS *
                           fw_itc_ticks_per_100ns) {
            break;
        }
        __asm__ volatile ("hint @pause" : : : "memory");
    }

    /*
     * The tables publish this snapshot.  A processor that checks in later
     * still runs and waits in fw_ap_rendezvous, but no OS learns of it.
     */
    mProcessorIds = mProcessorIdsSeen;
    mProcessorIdsLate = release[IA64_FW_AP_PRESENT_OFF / 8] & all_ids &
                        ~mProcessorIds;
    mProcessorCount = 0;
    for (id = 0; id < FW_MAX_CPUS; id++) {
        mProcessorCount += (mProcessorIds >> id) & 1U;
    }
}

UINT64 fw_processor_ids_late(void)
{
    return mProcessorIdsLate;
}

/*
 * The LSAPIC id of ACPI processor Index: first the ids of the processors
 * that checked in, in ascending order (the enabled entries), then the ids
 * that no processor holds (the disabled entries), so that every entry has
 * its own id.
 */
UINT8 fw_processor_lsapic_id(UINTN Index)
{
    UINT64 ids = mProcessorIds;
    UINTN id;

    if (Index >= mProcessorCount) {
        Index -= mProcessorCount;
        ids = ~ids;
    }
    for (id = 0; id < FW_MAX_CPUS; id++) {
        if ((ids >> id) & 1U) {
            if (Index == 0) {
                return (UINT8)id;
            }
            Index--;
        }
    }
    return 0;
}

/*
 * The package geometry from PAL_LOGICAL_TO_PHYSICAL (SDM vol. 2 11.10.3):
 * threads per core in bits 16-31 and cores per package in bits 32-47 of
 * its first return.  Processors that do not implement it (Itanium and
 * Itanium 2) have one core and one thread per package.
 */
static void fw_platform_decode_package_topology(void)
{
    UINT64 status, info;

    mSocketCount = mProcessorCount;
    mCoresPerSocket = 1;
    mThreadsPerCore = 1;

    status = fw_pal_logical_to_physical(&info);
    if (status == 0) {
        UINTN threads = (info >> 16) & 0xffff;
        UINTN cores = (info >> 32) & 0xffff;

        if (threads != 0 && cores != 0 && threads * cores <= FW_MAX_CPUS) {
            mThreadsPerCore = threads;
            mCoresPerSocket = cores;
            mSocketCount = (mProcessorCount + threads * cores - 1) /
                           (threads * cores);
        }
    }
    if (mSocketCount == 0) {
        mSocketCount = 1;
    }
}


UINT64 fw_ap_stack_top(UINT64 ProcessorId)
{
    if (ProcessorId == 0 || ProcessorId >= FW_MAX_CPUS) {
        return fw_boot_stack_top();
    }
    return fw_boot_stack_top() - ProcessorId * FW_AP_STACK_SIZE;
}

UINT64 fw_system_table_pointer_base(UINT64 LowRamEnd,
                                           UINT64 BootStackBase,
                                           UINT64 BootStackTop)
{
    UINT64 image_start = (UINT64)(UINTN)__fw_image_start;
    UINT64 base;

    if (LowRamEnd <= FW_LOW_IMAGE_END + FW_SYSTEM_TABLE_POINTER_SIZE) {
        return 0;
    }

    base = (LowRamEnd - 1U) & ~(FW_SYSTEM_TABLE_POINTER_ALIGN - 1U);
    if (base < BootStackTop &&
        base + FW_SYSTEM_TABLE_POINTER_SIZE > BootStackBase) {
        base = (BootStackBase - FW_SYSTEM_TABLE_POINTER_SIZE) &
               ~(FW_SYSTEM_TABLE_POINTER_ALIGN - 1U);
    }
    if (base < mCpuAssistBase + IA64_FW_CPU_ASSIST_SIZE &&
        base + FW_SYSTEM_TABLE_POINTER_SIZE > mCpuAssistBase) {
        base = (mCpuAssistBase - FW_SYSTEM_TABLE_POINTER_SIZE) &
               ~(FW_SYSTEM_TABLE_POINTER_ALIGN - 1U);
    }
    /* When ACPI staging sits below the CPU-assist region, step below it. */
    if (!fw_map_quirk_enabled(IA64_FW_QUIRK_ACPI_LOW_ISLAND) &&
        base < ACPI_RECLAIM_END &&
        base + FW_SYSTEM_TABLE_POINTER_SIZE > ACPI_RECLAIM_BASE) {
        base = (ACPI_RECLAIM_BASE - FW_SYSTEM_TABLE_POINTER_SIZE) &
               ~(FW_SYSTEM_TABLE_POINTER_ALIGN - 1U);
    }
    /* And below the RAM-top image shadow: all above it is the firmware's. */
    if (image_start != IA64_FW_LINK_BASE &&
        base + FW_SYSTEM_TABLE_POINTER_SIZE > image_start) {
        base = (image_start - FW_SYSTEM_TABLE_POINTER_SIZE) &
               ~(FW_SYSTEM_TABLE_POINTER_ALIGN - 1U);
    }
    if (base <= FW_LOW_IMAGE_END ||
        base + FW_SYSTEM_TABLE_POINTER_SIZE > LowRamEnd) {
        return 0;
    }
    return base;
}

/*
 * SAL revision advertised in the SST, chosen from the processor this machine
 * is impersonating.  See the SAL_REVISION_* definitions for the rationale and
 * the hardware cross-check.  It also selects the procedure set: a call that
 * post-dates the advertised revision must not be offered.
 */
/*
 * The core-chipset personality that the machine type (-M 460gx or -M zx1)
 * passes in the handoff, or IA64_FW_CHIPSET_DERIVE for an old handoff that
 * leaves the choice to the CPU family.
 */
static UINT64 fw_platform_chipset_profile(void)
{
    return mChipsetProbed;
}

/*
 * Platform personality: Merced machines model the 460GX
 * (i2000/SDV) and everything else the E8870 (SR870BH2).  The machine type
 * overrides this CPU-family default through the handoff (version 14+);
 * -M zx1 selects the HP zx1 (rx2600/zx2000/zx6000) profile.
 */
BOOLEAN fw_platform_is_zx1(void)
{
    return fw_platform_chipset_profile() == IA64_FW_CHIPSET_ZX1;
}

BOOLEAN fw_platform_is_460gx(void)
{
    UINT64 profile = fw_platform_chipset_profile();
    UINT64 family;

    if (profile == IA64_FW_CHIPSET_460GX) {
        return 1;
    }
    if (profile == IA64_FW_CHIPSET_ZX1) {
        return 0;
    }

    family = (fw_read_cpuid3() >> IA64_CPUID3_FAMILY_SHIFT) &
             IA64_CPUID3_FAMILY_MASK;
    return family == IA64_CPUID3_FAMILY_MERCED;
}

/*
 * Open the rope window where the HP firmware's POST puts it, so that every
 * ioa's CSR answers at its own place: PCX3's _CRS names rope 3's.  RE is
 * bit 0 of ROPE_CONFIG_BASE.
 */
static BOOLEAN mZx1RopeWindowOpen;

void fw_platform_init_rope_window(void)
{
    if (!fw_platform_is_zx1()) {
        return;
    }
    *(volatile UINT64 *)(UINTN)(IA64_SBA_CSR_BASE +
                                IA64_SBA_ROPE_CONFIG_BASE_REG) =
        IA64_ZX1_ROPE_WINDOW_BASE | 1;
    mZx1RopeWindowOpen = 1;
}

/*
 * The board's PCI memory window, on zx1 the mio's LMMIO, where the HP
 * firmware puts the ropes' windows; fw_pci_mmio_range() says whether a
 * device's memory at [Base, Base + Size) lies in it.
 */
UINT64 fw_pci_mmio_window_base(void)
{
    return fw_platform_is_zx1() ? IA64_ZX1_LMMIO_BASE : IA64_PCI_MMIO_BASE;
}

UINT64 fw_pci_mmio_window_end(void)
{
    return fw_platform_is_zx1() ? IA64_ZX1_LMMIO_END :
                                  IA64_PCI_MMIO_BASE + IA64_PCI_MMIO_SIZE;
}

BOOLEAN fw_pci_mmio_range(UINT64 Base, UINT64 Size)
{
    UINT64 low = fw_pci_mmio_window_base();
    UINT64 high = fw_pci_mmio_window_end();

    return Base >= low && Size <= high - low && Base - low <= high - low - Size;
}

#define ZX1_IOA_FUNCTION_ID ((UINT32)(IA64_LBA_DEVICE_ID << 16) | \
                             (UINT32)IA64_LBA_VENDOR_ID)

static volatile UINT64 *zx1_mio_reg(UINT64 Offset)
{
    return (volatile UINT64 *)(UINTN)(IA64_SBA_CSR_BASE + Offset);
}

static volatile UINT64 *zx1_ioa_reg(UINTN Rope, UINT64 Offset)
{
    return (volatile UINT64 *)(UINTN)(IA64_ZX1_ROPE_WINDOW_BASE +
                                      Rope * IA64_ZX1_ROPE_CSR_STRIDE +
                                      Offset);
}

#define ZX1_IOA_CONFIG_ADDRESS 0x40U
#define ZX1_IOA_CONFIG_DATA    0x48U
#define ZX1_IOA_BUS_NUMBER     0x58U

/*
 * The bus range of each rope's root, which our firmware gives its ioa in
 * BUS_NUMBER as the HP POST does (zx1 reference §8.5: 1F00, 3F20, 5F40,
 * 7F60, BF80, DFC0).
 */
static const struct {
    UINT8 Rope;
    UINT8 Secondary;
    UINT8 Subordinate;
} mZx1RopeBuses[] = {
    { 0, 0x00, IA64_ZX1_ROPE_BUSES - 1 },
    { 1, IA64_ZX1_ROPE1_BUS, IA64_ZX1_ROPE1_BUS + IA64_ZX1_ROPE_BUSES - 1 },
    { 2, IA64_ZX1_ROPE2_BUS, IA64_ZX1_ROPE2_BUS + IA64_ZX1_ROPE_BUSES - 1 },
    { 3, IA64_ZX1_ROPE3_BUS, IA64_ZX1_ROPE3_BUS + IA64_ZX1_ROPE_BUSES - 1 },
    { IA64_ZX1_AGP_ROPE, IA64_MERCURY_BUS,
      IA64_MERCURY_BUS + 2 * IA64_ZX1_ROPE_BUSES - 1 },
    { 6, IA64_ZX1_ROPE6_BUS, IA64_ZX1_ROPE6_BUS + IA64_ZX1_ROPE_BUSES - 1 },
};

/*
 * The mio's address ranges as the HP firmware's POST sets them, on the
 * rx2600 (capture 2026-10-03, MIO-3) and on this board (rx2600_231.bin on
 * -M zx1, journal 2026-12-08): LMMIO from 2 GiB shared out 256 MiB a rope
 * (rid_lsb 28, mio ERS 2.5.2), with the two directed ranges that give rope 2
 * 9800_0000 and rope 3 C000_0000 out of ropes 1's and 4's shares; GMMIO
 * from 8 TiB, 1 TiB a rope (rid_lsb 40); the ports 8 KiB a rope (rid_lsb
 * 13), with 3000h-3FFFh directed to rope 2 (IOS_DIR, mio ERS 3.2.3.5); VGA
 * to the display's rope.  Every ioa learns the system-wide LMMIO
 * and GMMIO (WLMMIO, WGMMIO; ioa ERS 9.1, 9.5) and its GMMIO share, rope 4
 * the double share of a double-wide rope.
 */
void fw_platform_init_zx1_ranges(void)
{
    static const UINT64 mio[][2] = {
        { 0x300, 0x0000000098000001ULL }, /* LMMIO_DIR_BASE0 */
        { 0x308, 0x00000000f8000000ULL }, /* LMMIO_DIR_MASK0 */
        { 0x310, 2 },                     /* LMMIO_DIR_ROUTE0 */
        { 0x318, 0x00000000c0000001ULL }, /* LMMIO_DIR_BASE1 */
        { 0x320, 0x00000000f8000000ULL }, /* LMMIO_DIR_MASK1 */
        { 0x328, 3 },                     /* LMMIO_DIR_ROUTE1 */
        { 0x360, 0x0000000080000001ULL }, /* LMMIO_DIST_BASE */
        { 0x368, 0x0000000080000000ULL }, /* LMMIO_DIST_MASK */
        { 0x370, 0x7000000000000000ULL }, /* LMMIO_DIST_ROUTE */
        { 0x378, 0x0000080000000001ULL }, /* GMMIO_DIST_BASE */
        { 0x380, 0x0000080000000000ULL }, /* GMMIO_DIST_MASK */
        { 0x388, 0xa000000000000000ULL }, /* GMMIO_DIST_ROUTE */
        { 0x390, 1 },                     /* IOS_DIST_BASE */
        { 0x398, 0x00000000ffff0000ULL }, /* IOS_DIST_MASK */
        { 0x3a0, 0x3400000000000000ULL }, /* IOS_DIST_ROUTE */
        { 0x3c0, IA64_ZX1_IOS_DIR_BASE | 1 }, /* IOS_DIR_BASE */
        { 0x3c8, 0x00000000fffff000ULL }, /* IOS_DIR_MASK */
        { 0x3d0, IA64_ZX1_IOS_DIR_ROPE }, /* IOS_DIR_ROUTE */
    };
    UINT8 bus, device;
    UINTN i, rope;

    if (!fw_platform_is_zx1()) {
        return;
    }
    for (i = 0; i < FW_ARRAY_SIZE(mio); i++) {
        *zx1_mio_reg(mio[i][0]) = mio[i][1];
    }
    fw_platform_zx1_display(&bus, &device);
    if ((UINT16)pci_config_read_value(0, bus, device, 0, 0, 2) != 0xffffU) {
        *zx1_mio_reg(0x3b0) = (1ULL << 63) | (1ULL << 62) |
                              (bus == IA64_ZX1_ROPE3_BUS ? 3U :
                                                           IA64_ZX1_AGP_ROPE);
    }
    for (rope = 0; rope < IA64_ZX1_ROPES; rope++) {
        if ((UINT32)*zx1_ioa_reg(rope, 0) != ZX1_IOA_FUNCTION_ID) {
            continue;
        }
        *zx1_ioa_reg(rope, 0x210) =
            (0x0000080000000000ULL + rope * 0x0000010000000000ULL) | 1;
        *zx1_ioa_reg(rope, 0x218) = rope == IA64_ZX1_AGP_ROPE ?
            0x00000e0000000000ULL : 0x00000f0000000000ULL;
        *zx1_ioa_reg(rope, 0x220) = 0x0000000080000001ULL;
        *zx1_ioa_reg(rope, 0x228) = 0x0000000080000000ULL;
        *zx1_ioa_reg(rope, 0x230) = 0x0000080000000001ULL;
        *zx1_ioa_reg(rope, 0x238) = 0x0000080000000000ULL;
    }
    for (i = 0; i < FW_ARRAY_SIZE(mZx1RopeBuses); i++) {
        rope = mZx1RopeBuses[i].Rope;
        if ((UINT32)*zx1_ioa_reg(rope, 0) == ZX1_IOA_FUNCTION_ID) {
            *zx1_ioa_reg(rope, ZX1_IOA_BUS_NUMBER) =
                ((UINT64)mZx1RopeBuses[i].Subordinate << 8) |
                mZx1RopeBuses[i].Secondary;
        }
    }
    /*
     * Each root's own LMMIO, and the ELMMIO of ropes 2 to 4, which with it
     * makes the root's one window (IA64_ZX1_ROPE*_MMIO_*).
     */
    *zx1_ioa_reg(0, 0x200) = IA64_ZX1_ROPE0_MMIO_BASE | 1;
    *zx1_ioa_reg(0, 0x208) = ~(IA64_ZX1_ROPE0_MMIO_SIZE - 1) & 0xffffffffULL;
    *zx1_ioa_reg(1, 0x200) = IA64_ZX1_ROPE1_MMIO_BASE | 1;
    *zx1_ioa_reg(1, 0x208) = ~(IA64_ZX1_ROPE1_MMIO_SIZE - 1) & 0xffffffffULL;
    for (i = 0; i < 4; i++) {
        static const UINT64 windows[4][5] = {
            { 2, IA64_ZX1_ROPE2_MMIO_BASE, IA64_ZX1_ROPE2_LMMIO_SIZE,
              IA64_ZX1_ROPE2_ELMMIO_BASE, IA64_ZX1_ROPE2_ELMMIO_SIZE },
            { 3, IA64_ZX1_ROPE3_MMIO_BASE, IA64_ZX1_ROPE3_LMMIO_SIZE,
              IA64_ZX1_ROPE3_ELMMIO_BASE, IA64_ZX1_ROPE3_ELMMIO_SIZE },
            { IA64_ZX1_AGP_ROPE, IA64_ZX1_ROPE4_MMIO_BASE,
              IA64_ZX1_ROPE4_LMMIO_SIZE, IA64_ZX1_ROPE4_ELMMIO_BASE,
              IA64_ZX1_ROPE4_ELMMIO_SIZE },
            { 6, IA64_ZX1_ROPE6_MMIO_BASE, IA64_ZX1_ROPE6_MMIO_SIZE, 0, 0 },
        };

        rope = windows[i][0];
        if ((UINT32)*zx1_ioa_reg(rope, 0) != ZX1_IOA_FUNCTION_ID) {
            continue;
        }
        *zx1_ioa_reg(rope, 0x200) = windows[i][1] | 1;
        *zx1_ioa_reg(rope, 0x208) = ~(windows[i][2] - 1) & 0xffffffffULL;
        if (windows[i][3] != 0) {
            *zx1_ioa_reg(rope, 0x250) = windows[i][3] | 1;
            *zx1_ioa_reg(rope, 0x258) = ~(windows[i][4] - 1) & 0xffffffffULL;
        }
    }
}

/*
 * The POST's PCI resource allocation: every memory BAR, ROM and I/O BAR of
 * each root bus, in the order of the board's vendor POST.  Both sort a root's
 * list largest first, equal sizes to the higher device, then function, then
 * BAR, and place the ports from the start of the root's range.
 *
 * The HP POST on zx1 (zx1 reference §8.5, oracle runs of rx2600_231.bin with
 * added cards) places the memory of a rope upwards from its LMMIO base, a BAR
 * under 4 KiB in a 4 KiB slot.  Rope 0's ports start at D00h, for a reason
 * not known.  A function gets the decodes of its placed BARs, bus master and
 * SERR, a cache line of 20h and a latency timer of 80h; the interrupt line is
 * not written.  A VGA-compatible display (class 0300h) gets its I/O decode
 * with no I/O BAR too, for the legacy VGA ports: the HP POST gives the
 * Quadro2 0107h.
 *
 * The i2000's POST (traces of bios130.BIN with added cards) places the memory
 * downwards from the top of the root's window: the prefetchable BARs, then
 * from the 64 MiB boundary below them the others and the ROMs, each aligned
 * to its size only.  Its windows follow the cards and ours are the DSDT's, so
 * here a BAR with no room below that boundary takes the highest free place in
 * the window.  A function gets I/O, memory and bus master, a cache line of
 * 10h and a latency timer of 20h.  The interrupt line is for the POST to
 * write and its values are the platform's (PCI 2.2 6.2.4): here the PID
 * input that the _PRT gives.
 *
 * In both the ROMs keep their decode off.  XP's Rage 128 miniport depends on
 * that (ati2mpaa.sys .GetResources): with the ROM decoded, Windows' PCI driver
 * reports a fourth memory range, which overflows the miniport's array of
 * three, and the display stops with Code 10.  It also needs both decodes of
 * the display on, as videoprt refuses a claimed range whose decode is off
 * (WSRV03 drivers/video/ms/port/registry.c:2114).
 *
 * This runs before anything reads a BAR; once the IDE is up, the report
 * reads every BAR back against the plan.
 */
#define POST_PCI_PLAN_MAX      48U
#define POST_PCI_PLAN_TOTAL    128U
#define POST_PCI_PLAN_DIFFS    8U
#define POST_PCI_ROM           6U
#define ZX1_PCI_MEM_MIN        0x1000ULL
#define ZX1_PCI_COMMAND_SERR   0x0100U
#define ZX1_PCI_CACHE_LINE     0x20U
#define ZX1_PCI_LATENCY        0x80U
#define SDV_PCI_CACHE_LINE     0x10U
#define SDV_PCI_LATENCY        0x20U
#define SDV_PCI_MEM_BOUNDARY   0x04000000ULL

typedef struct {
    UINT64 Size;
    UINT64 Plan;
    UINT8 Device;
    UINT8 Function;
    UINT8 Bar;          /* 0-5, POST_PCI_ROM */
    UINT8 Io;
    UINT8 Wide;         /* a 64-bit memory BAR */
    UINT8 Prefetch;
} POST_PCI_BAR;

typedef struct {
    UINT8 Bus;
    UINT8 Device;
    UINT8 Function;
    UINT8 Bar;
    UINT64 Plan;
    UINT64 Read;
} POST_PCI_DIFF;

typedef struct {
    UINT8 Bus;
    UINT64 MmioBase;
    UINT64 MmioSize;
    UINT32 IoStart;
    UINT32 IoEnd;
} POST_PCI_ROOT;

static const struct {
    UINT8 Rope;
    POST_PCI_ROOT Root;
} mZx1RopeAllocation[] = {
    { 0, { 0, IA64_ZX1_ROPE0_MMIO_BASE, IA64_ZX1_ROPE0_MMIO_SIZE,
           IA64_ZX1_LAN_IO_BASE, IA64_ZX1_ROPE_IO_SIZE - 1U } },
    { 1, { IA64_ZX1_ROPE1_BUS, IA64_ZX1_ROPE1_MMIO_BASE,
           IA64_ZX1_ROPE1_MMIO_SIZE, IA64_ZX1_ROPE1_IO_BASE,
           IA64_ZX1_IOS_DIR_BASE - 1U } },
    { 2, { IA64_ZX1_ROPE2_BUS, IA64_ZX1_ROPE2_MMIO_BASE,
           IA64_ZX1_ROPE2_WINDOW_SIZE, IA64_ZX1_IOS_DIR_BASE,
           3U * IA64_ZX1_ROPE_IO_SIZE - 1U } },
    { 3, { IA64_ZX1_ROPE3_BUS, IA64_ZX1_ROPE3_MMIO_BASE,
           IA64_ZX1_DISPLAY_MMIO_SIZE, IA64_ZX1_ROPE3_IO_BASE,
           4U * IA64_ZX1_ROPE_IO_SIZE - 1U } },
    { IA64_ZX1_AGP_ROPE,
      { IA64_MERCURY_BUS, IA64_ZX1_ROPE4_MMIO_BASE,
        IA64_ZX1_DISPLAY_MMIO_SIZE, 4U * IA64_ZX1_ROPE_IO_SIZE,
        6U * IA64_ZX1_ROPE_IO_SIZE - 1U } },
    { 6, { IA64_ZX1_ROPE6_BUS, IA64_ZX1_ROPE6_MMIO_BASE,
           IA64_ZX1_ROPE6_MMIO_SIZE, 6U * IA64_ZX1_ROPE_IO_SIZE,
           7U * IA64_ZX1_ROPE_IO_SIZE - 1U } },
};

/* Bus 0's ports start above the board's own, below 1000h. */
static const POST_PCI_ROOT mSdvRootAllocation[] = {
    { 0, FW_460GX_PCI0_MMIO_BASE, FW_460GX_PCI0_MMIO_SIZE,
      0x1000U, FW_460GX_WXB0_IO_BASE - 1U },
    { IA64_460GX_WXB0_BUS, FW_460GX_WXB0_MMIO_BASE, FW_460GX_WXB0_MMIO_SIZE,
      FW_460GX_WXB0_IO_BASE, FW_460GX_WXB0_IO_BASE + 0xfffU },
    { IA64_460GX_WXB1_BUS, FW_460GX_WXB1_MMIO_BASE, FW_460GX_WXB1_MMIO_SIZE,
      FW_460GX_WXB1_IO_BASE, FW_460GX_WXB1_IO_BASE + 0xfffU },
    { IA64_460GX_GXB_BUS, FW_460GX_GXB_MMIO_BASE, FW_460GX_GXB_MMIO_SIZE,
      FW_460GX_GXB_IO_BASE, FW_460GX_GXB_IO_BASE + 0xfffU },
};

static struct {
    UINT8 Bus;
    POST_PCI_BAR Bar;
} mPciPlan[POST_PCI_PLAN_TOTAL];
static UINTN mPciPlanned;
static UINTN mPciUnplaced;

static UINT32 post_cfg_read(UINT8 Bus, UINT8 Device, UINT8 Function,
                            UINT32 Offset, UINTN Size)
{
    return (UINT32)pci_config_read_value(0, Bus, Device, Function, Offset,
                                         Size);
}

static void post_cfg_write(UINT8 Bus, UINT8 Device, UINT8 Function,
                           UINT32 Offset, UINTN Size, UINT32 Value)
{
    pci_config_write_value(0, Bus, Device, Function, Offset, Size, Value);
}

/* Write all-ones to a BAR register, read what sticks, put the value back. */
static UINT32 post_cfg_probe(UINT8 Bus, UINT8 Device, UINT8 Function,
                             UINT32 Offset, UINT32 Ones)
{
    UINT32 saved = post_cfg_read(Bus, Device, Function, Offset, 4);
    UINT32 probe;

    post_cfg_write(Bus, Device, Function, Offset, 4, Ones);
    probe = post_cfg_read(Bus, Device, Function, Offset, 4);
    post_cfg_write(Bus, Device, Function, Offset, 4, saved);
    return probe;
}

static BOOLEAN post_pci_bar_add(POST_PCI_BAR *Bars, UINTN *Count,
                                const POST_PCI_BAR *Bar)
{
    UINTN i = *Count;

    if (i == POST_PCI_PLAN_MAX) {
        return 0;
    }
    /* Largest first; equal sizes to the higher device, function, BAR. */
    while (i > 0 &&
           (Bars[i - 1].Size < Bar->Size ||
            (Bars[i - 1].Size == Bar->Size &&
             ((UINT32)Bars[i - 1].Device << 16 |
              (UINT32)Bars[i - 1].Function << 8 | Bars[i - 1].Bar) <
             ((UINT32)Bar->Device << 16 | (UINT32)Bar->Function << 8 |
              Bar->Bar)))) {
        Bars[i] = Bars[i - 1];
        i--;
    }
    Bars[i] = *Bar;
    (*Count)++;
    return 1;
}

/* Size the BARs and ROM of one function, its decode off meanwhile. */
static BOOLEAN post_pci_size_function(UINT8 Bus, UINT8 Device,
                                      UINT8 Function, POST_PCI_BAR *Mem,
                                      UINTN *MemCount, POST_PCI_BAR *Io,
                                      UINTN *IoCount)
{
    UINT64 min = fw_platform_is_zx1() ? ZX1_PCI_MEM_MIN : 1U;
    UINT32 command = post_cfg_read(Bus, Device, Function, 0x04, 2);
    BOOLEAN fits = 1;
    UINT32 bar;

    post_cfg_write(Bus, Device, Function, 0x04, 2, command & ~3U);
    for (bar = 0; bar < 6; bar++) {
        UINT32 offset = 0x10U + bar * 4U;
        UINT32 probe = post_cfg_probe(Bus, Device, Function, offset,
                                      0xffffffffU);
        POST_PCI_BAR entry = { 0 };

        if (probe == 0) {
            continue;
        }
        entry.Device = Device;
        entry.Function = Function;
        entry.Bar = (UINT8)bar;
        if (probe & 1U) {
            UINT32 mask = probe & ~3U;

            if ((mask >> 16) == 0) {
                mask |= 0xffff0000U;
            }
            entry.Io = 1;
            entry.Size = (UINT32)(~mask + 1U);
            fits &= post_pci_bar_add(Io, IoCount, &entry);
            continue;
        }
        if (((probe >> 1) & 3U) == 2U && bar < 5) {
            UINT64 mask = (UINT64)post_cfg_probe(Bus, Device, Function,
                                                 offset + 4U, 0xffffffffU)
                          << 32;

            mask |= probe & ~0xfU;
            entry.Wide = 1;
            entry.Size = ~mask + 1U;
            bar++;
        } else {
            entry.Size = (UINT32)(~(probe & ~0xfU) + 1U);
        }
        entry.Prefetch = (probe & 8U) != 0;
        if (entry.Size < min) {
            entry.Size = min;
        }
        fits &= post_pci_bar_add(Mem, MemCount, &entry);
    }
    {
        UINT32 probe = post_cfg_probe(Bus, Device, Function, 0x30,
                                      0xfffff800U) & 0xfffff800U;

        if (probe != 0) {
            POST_PCI_BAR entry = { 0 };

            entry.Device = Device;
            entry.Function = Function;
            entry.Bar = POST_PCI_ROM;
            entry.Size = (UINT32)(~probe + 1U);
            if (entry.Size < min) {
                entry.Size = min;
            }
            fits &= post_pci_bar_add(Mem, MemCount, &entry);
        }
    }
    post_cfg_write(Bus, Device, Function, 0x04, 2, command);
    return fits;
}

static UINTN post_pci_place(POST_PCI_BAR *Bars, UINTN Count, UINT64 Start,
                            UINT64 End)
{
    UINT64 next = Start;
    UINTN unplaced = 0;
    UINTN i;

    for (i = 0; i < Count; i++) {
        UINT64 at = (next + Bars[i].Size - 1U) & ~(Bars[i].Size - 1U);

        if (at < next || at > End || Bars[i].Size - 1U > End - at) {
            Bars[i].Plan = 0;
            unplaced++;
            continue;
        }
        Bars[i].Plan = at;
        next = at + Bars[i].Size;
    }
    return unplaced;
}

/* The highest free place for Bars[Index] in [Base, End]. */
static BOOLEAN post_pci_place_high(POST_PCI_BAR *Bars, UINTN Count,
                                   UINTN Index, UINT64 Base, UINT64 End)
{
    UINT64 size = Bars[Index].Size;
    UINT64 limit = End + 1U;        /* where the free range ends */

    while (limit > Base && limit - Base >= size) {
        UINT64 at = (limit - size) & ~(size - 1U);
        UINTN i;

        if (at < Base) {
            break;
        }
        for (i = 0; i < Count; i++) {
            if (Bars[i].Plan != 0 && Bars[i].Plan < at + size &&
                at < Bars[i].Plan + Bars[i].Size) {
                break;
            }
        }
        if (i == Count) {
            Bars[Index].Plan = at;
            return 1;
        }
        limit = Bars[i].Plan;
    }
    return 0;
}

/* The i2000's order for a root's memory. */
static UINTN post_pci_place_down(POST_PCI_BAR *Bars, UINTN Count, UINT64 Base,
                                 UINT64 End)
{
    UINT64 below = End + 1U;
    UINTN unplaced = 0;
    UINTN i;

    for (i = 0; i < Count; i++) {
        if (Bars[i].Prefetch) {
            if (!post_pci_place_high(Bars, Count, i, Base, End)) {
                unplaced++;
            } else if (Bars[i].Plan < below) {
                below = Bars[i].Plan;
            }
        }
    }
    if (below != End + 1U) {
        below &= ~(SDV_PCI_MEM_BOUNDARY - 1U);
    }
    for (i = 0; i < Count; i++) {
        if (!Bars[i].Prefetch &&
            !post_pci_place_high(Bars, Count, i, Base, below - 1U) &&
            !post_pci_place_high(Bars, Count, i, Base, End)) {
            unplaced++;
        }
    }
    return unplaced;
}

static UINT64 post_pci_read_bar(UINT8 Bus, const POST_PCI_BAR *Bar)
{
    UINT32 offset = Bar->Bar == POST_PCI_ROM ? 0x30U : 0x10U + Bar->Bar * 4U;
    UINT64 value = post_cfg_read(Bus, Bar->Device, Bar->Function, offset, 4);

    if (Bar->Bar == POST_PCI_ROM) {
        return value & 0xfffff800U;
    }
    if (Bar->Io) {
        return value & ~3ULL;
    }
    if (Bar->Wide) {
        value |= (UINT64)post_cfg_read(Bus, Bar->Device, Bar->Function,
                                       offset + 4U, 4) << 32;
    }
    return value & ~0xfULL;
}

typedef struct {
    UINT8 Slot;
    UINT8 Gsi[4];
} SDV_INTX_ROUTE;

/* The PID input of INTx @Pin (0-3), as the board wires it and _PRT says. */
static UINT8 sdv_intx_gsi(UINT8 Bus, UINT8 Device, UINT8 Pin)
{
    static const SDV_INTX_ROUTE pci0[] = { IA64_460GX_PCI0_INTX };
    static const SDV_INTX_ROUTE wxb0[] = { IA64_460GX_WXB0_INTX };
    static const SDV_INTX_ROUTE wxb1[] = { IA64_460GX_WXB1_INTX };
    static const SDV_INTX_ROUTE gxb[] = { IA64_460GX_GXB_INTX };
    const SDV_INTX_ROUTE *routes = pci0;
    UINTN count = FW_ARRAY_SIZE(pci0);
    UINTN i;

    if (Bus == IA64_460GX_WXB0_BUS) {
        routes = wxb0;
        count = FW_ARRAY_SIZE(wxb0);
    } else if (Bus == IA64_460GX_WXB1_BUS) {
        routes = wxb1;
        count = FW_ARRAY_SIZE(wxb1);
    } else if (Bus == IA64_460GX_GXB_BUS) {
        routes = gxb;
        count = FW_ARRAY_SIZE(gxb);
    }
    for (i = 0; i < count; i++) {
        if (routes[i].Slot == Device) {
            return routes[i].Gsi[Pin];
        }
    }
    return IA64_460GX_INTX_FALLBACK_GSI + (Device + Pin) % 4U;
}

/*
 * Write the plan into one function: its BARs and ROM, then its command, a
 * decode only when every BAR of its kind is placed.  @Whole is clear when
 * some of the function's BARs did not fit the plan's lists.
 */
static void post_pci_assign(UINT8 Bus, UINT8 Device, UINT8 Function,
                            BOOLEAN Whole, const POST_PCI_BAR *Mem,
                            UINTN MemCount, const POST_PCI_BAR *Io,
                            UINTN IoCount)
{
    BOOLEAN mem = 0, mem_placed = Whole, io = 0, io_placed = Whole;
    UINTN i;

    post_cfg_write(Bus, Device, Function, 0x04, 2, 0);
    for (i = 0; i < MemCount; i++) {
        const POST_PCI_BAR *bar = &Mem[i];
        UINT32 offset;

        if (bar->Device != Device || bar->Function != Function) {
            continue;
        }
        if (bar->Bar == POST_PCI_ROM) {
            post_cfg_write(Bus, Device, Function, 0x30, 4, (UINT32)bar->Plan);
            continue;
        }
        mem = 1;
        mem_placed &= bar->Plan != 0;
        offset = 0x10U + bar->Bar * 4U;
        post_cfg_write(Bus, Device, Function, offset, 4, (UINT32)bar->Plan);
        if (bar->Wide) {
            post_cfg_write(Bus, Device, Function, offset + 4U, 4,
                           (UINT32)(bar->Plan >> 32));
        }
    }
    for (i = 0; i < IoCount; i++) {
        const POST_PCI_BAR *bar = &Io[i];

        if (bar->Device != Device || bar->Function != Function) {
            continue;
        }
        io = 1;
        io_placed &= bar->Plan != 0;
        post_cfg_write(Bus, Device, Function, 0x10U + bar->Bar * 4U, 4,
                       (UINT32)bar->Plan);
    }
    if (fw_platform_is_460gx()) {
        UINT32 pin = post_cfg_read(Bus, Device, Function, 0x3d, 1);

        if (pin >= 1 && pin <= 4) {
            post_cfg_write(Bus, Device, Function, 0x3c, 1,
                           sdv_intx_gsi(Bus, Device, (UINT8)(pin - 1U)));
        }
        post_cfg_write(Bus, Device, Function, 0x0c, 1, SDV_PCI_CACHE_LINE);
        post_cfg_write(Bus, Device, Function, 0x0d, 1, SDV_PCI_LATENCY);
        post_cfg_write(Bus, Device, Function, 0x04, 2,
                       (io_placed ? PCI_CFG_COMMAND_IO_SPACE : 0U) |
                       (mem_placed ? PCI_CFG_COMMAND_MEMORY_SPACE : 0U) |
                       PCI_CFG_COMMAND_BUS_MASTER);
        return;
    }
    if (post_cfg_read(Bus, Device, Function, 0x0a, 2) == 0x0300U) {
        io = 1;
    }
    post_cfg_write(Bus, Device, Function, 0x0c, 1, ZX1_PCI_CACHE_LINE);
    post_cfg_write(Bus, Device, Function, 0x0d, 1, ZX1_PCI_LATENCY);
    post_cfg_write(Bus, Device, Function, 0x04, 2,
                   (io && io_placed ? PCI_CFG_COMMAND_IO_SPACE : 0U) |
                   (mem && mem_placed ? PCI_CFG_COMMAND_MEMORY_SPACE : 0U) |
                   PCI_CFG_COMMAND_BUS_MASTER | ZX1_PCI_COMMAND_SERR);
}

static void post_pci_keep(UINT8 Bus, const POST_PCI_BAR *Bars, UINTN Count)
{
    UINTN i;

    for (i = 0; i < Count; i++) {
        if (mPciPlanned == POST_PCI_PLAN_TOTAL) {
            mPciUnplaced++;
            continue;
        }
        mPciPlan[mPciPlanned].Bus = Bus;
        mPciPlan[mPciPlanned].Bar = Bars[i];
        mPciPlanned++;
    }
}

static void post_pci_plan_root(const POST_PCI_ROOT *Root)
{
    static POST_PCI_BAR mem[POST_PCI_PLAN_MAX];
    static POST_PCI_BAR io[POST_PCI_PLAN_MAX];
    static UINT8 functions[POST_PCI_PLAN_MAX][3];
    UINT64 mem_end = Root->MmioBase + Root->MmioSize - 1U;
    UINTN mem_count = 0;
    UINTN io_count = 0;
    UINTN function_count = 0;
    UINT8 bus = Root->Bus;
    UINTN i;
    UINT8 device;

    for (device = 0; device < 32; device++) {
        UINT8 function;

        for (function = 0; function < 8; function++) {
            UINT32 id = post_cfg_read(bus, device, function, 0, 4);
            UINT32 header;

            if ((UINT16)id == 0xffffU) {
                if (function == 0) {
                    break;
                }
                continue;
            }
            header = post_cfg_read(bus, device, function, 0x0e, 1);
            if ((header & 0x7fU) == 0) {
                if (function_count == POST_PCI_PLAN_MAX) {
                    mPciUnplaced++;
                } else {
                    functions[function_count][0] = device;
                    functions[function_count][1] = function;
                    functions[function_count][2] =
                        post_pci_size_function(bus, device, function, mem,
                                               &mem_count, io, &io_count);
                    mPciUnplaced += !functions[function_count][2];
                    function_count++;
                }
            }
            if (function == 0 && !(header & 0x80U)) {
                break;
            }
        }
    }
    mPciUnplaced +=
        (fw_platform_is_zx1() ?
             post_pci_place(mem, mem_count, Root->MmioBase, mem_end) :
             post_pci_place_down(mem, mem_count, Root->MmioBase, mem_end)) +
        post_pci_place(io, io_count, Root->IoStart, Root->IoEnd);
    for (i = 0; i < function_count; i++) {
        post_pci_assign(bus, functions[i][0], functions[i][1],
                        functions[i][2], mem, mem_count, io, io_count);
    }
    post_pci_keep(bus, mem, mem_count);
    post_pci_keep(bus, io, io_count);
}

void fw_platform_pci_plan(void)
{
    UINTN i;

    if (fw_platform_is_460gx()) {
        for (i = 0; i < FW_ARRAY_SIZE(mSdvRootAllocation); i++) {
            post_pci_plan_root(&mSdvRootAllocation[i]);
        }
        return;
    }
    for (i = 0; i < FW_ARRAY_SIZE(mZx1RopeAllocation); i++) {
        if ((UINT32)*zx1_ioa_reg(mZx1RopeAllocation[i].Rope, 0) ==
            ZX1_IOA_FUNCTION_ID) {
            post_pci_plan_root(&mZx1RopeAllocation[i].Root);
        }
    }
}

/* The address our POST planned for BAR @Bar (0-5) of a function. */
BOOLEAN fw_platform_planned_bar(UINT8 Bus, UINT8 Device, UINT8 Function,
                                UINT8 Bar, UINT64 *Address)
{
    UINTN i;

    for (i = 0; i < mPciPlanned; i++) {
        const POST_PCI_BAR *bar = &mPciPlan[i].Bar;

        if (mPciPlan[i].Bus == Bus && bar->Device == Device &&
            bar->Function == Function && bar->Bar == Bar && bar->Plan != 0) {
            *Address = bar->Plan;
            return 1;
        }
    }
    return 0;
}

static void post_put_hex8(UINT8 Value)
{
    static const char digits[] = "0123456789abcdef";
    char text[3];

    text[0] = digits[Value >> 4];
    text[1] = digits[Value & 0xfU];
    text[2] = 0;
    uart_puts(text);
}

static void post_put_count(UINTN Value)
{
    char text[21];
    UINTN at = sizeof(text) - 1U;

    text[at] = 0;
    do {
        text[--at] = (char)('0' + Value % 10U);
        Value /= 10U;
    } while (Value != 0 && at > 0);
    uart_puts(&text[at]);
}

void fw_platform_pci_plan_report(void)
{
    POST_PCI_DIFF diffs[POST_PCI_PLAN_DIFFS];
    UINTN differing = 0;
    UINTN i;

    for (i = 0; i < mPciPlanned; i++) {
        const POST_PCI_BAR *bar = &mPciPlan[i].Bar;
        UINT64 read = post_pci_read_bar(mPciPlan[i].Bus, bar);

        if (read == bar->Plan) {
            continue;
        }
        if (differing < POST_PCI_PLAN_DIFFS) {
            diffs[differing].Bus = mPciPlan[i].Bus;
            diffs[differing].Device = bar->Device;
            diffs[differing].Function = bar->Function;
            diffs[differing].Bar = bar->Bar;
            diffs[differing].Plan = bar->Plan;
            diffs[differing].Read = read;
        }
        differing++;
    }
    uart_puts("PCI Allocation:       ");
    if (differing == 0 && mPciUnplaced == 0) {
        uart_puts(fw_platform_is_zx1() ? "HP order, " : "i2000 order, ");
        post_put_count(mPciPlanned);
        uart_puts(" BARs read back as planned\r\n");
        return;
    }
    post_put_count(differing);
    uart_puts(" of ");
    post_put_count(mPciPlanned);
    uart_puts(" BARs differ from the plan, ");
    post_put_count(mPciUnplaced);
    uart_puts(" not placed\r\n");
    for (i = 0; i < differing && i < POST_PCI_PLAN_DIFFS; i++) {
        uart_puts("  ");
        post_put_hex8(diffs[i].Bus);
        uart_puts(":");
        post_put_hex8(diffs[i].Device);
        uart_puts(".");
        post_put_count(diffs[i].Function);
        if (diffs[i].Bar == POST_PCI_ROM) {
            uart_puts(" ROM plan 0x");
        } else {
            uart_puts(" BAR");
            post_put_count(diffs[i].Bar);
            uart_puts(" plan 0x");
        }
        uart_put_hex64(diffs[i].Plan);
        uart_puts(" read 0x");
        uart_put_hex64(diffs[i].Read);
        uart_puts("\r\n");
    }
}

/*
 * The I/O SAPIC of the ioa on @Rope and its number of inputs, or 0 when the
 * rope has no ioa (FUNCTION_ID, ioa ERS 3.2.1).  The version register gives
 * the highest redirection entry (ioa ERS 11.3.5.1).
 */
UINT64 fw_platform_zx1_ioa_iosapic(UINTN Rope, UINT32 *Inputs)
{
    UINT64 csr = IA64_ZX1_ROPE_WINDOW_BASE + Rope * IA64_ZX1_ROPE_CSR_STRIDE;
    volatile UINT32 *sapic;

    if (!fw_platform_is_zx1() || Rope >= IA64_ZX1_ROPES ||
        *(volatile UINT32 *)(UINTN)csr != ZX1_IOA_FUNCTION_ID) {
        return 0;
    }
    sapic = (volatile UINT32 *)(UINTN)(csr + IA64_ZX1_IOA_IOSAPIC_OFFSET);
    sapic[0] = 1;
    *Inputs = ((sapic[4] >> 16) & 0xffU) + 1U;
    return csr + IA64_ZX1_IOA_IOSAPIC_OFFSET;
}

/*
 * Which I/O riser the zx1 board carries: rope 4's ioa reads its straps in
 * BUS_MODE, whose bit 0 is set for AGP (ioa ERS 3.2.2), at the base our
 * tables publish for it.  The HP firmware names the rope's root HWP0003 or
 * HWP0002 from the same bit (SAL_B FFEB6B10).
 */
#define ZX1_LBA_BUS_MODE    ((volatile UINT64 *)(UINTN)(IA64_LBA_CSR_BASE + 0x620))
#define ZX1_LBA_BUS_MODE_AGP 0x1ULL

BOOLEAN fw_platform_zx1_pcix_riser(void)
{
    static INT8 pcix = -1;

    if (!fw_platform_is_zx1()) {
        return 0;
    }
    if (pcix < 0) {
        if (!mZx1RopeWindowOpen) {
            fw_platform_init_rope_window();
        }
        pcix = (*ZX1_LBA_BUS_MODE & ZX1_LBA_BUS_MODE_AGP) == 0;
    }
    return pcix != 0;
}

/*
 * Where the zx1 board's display adapter sits: rope 4's slot on the PCI-X
 * riser; on the PCI/AGP riser the AGP slot, or slot 2 on rope 3, where a PCI
 * card fits.  An AGP card wins when both hold one, as the AGP slot is where
 * the riser's graphics belongs.
 */
void fw_platform_zx1_display(UINT8 *Bus, UINT8 *Device)
{
    *Bus = (UINT8)IA64_MERCURY_BUS;
    if (fw_platform_zx1_pcix_riser()) {
        *Device = (UINT8)IA64_ZX1_PCIX_VGA_SLOT;
        return;
    }
    *Device = (UINT8)IA64_MERCURY_VGA_SLOT;
    if ((UINT16)pci_config_read_value(0, IA64_MERCURY_BUS,
                                      IA64_MERCURY_VGA_SLOT, 0, 0, 2) ==
            0xffffU &&
        (UINT16)pci_config_read_value(0, IA64_ZX1_ROPE3_BUS,
                                      IA64_ZX1_PCIX_VGA_SLOT, 0, 0, 2) !=
            0xffffU) {
        *Bus = (UINT8)IA64_ZX1_ROPE3_BUS;
        *Device = (UINT8)IA64_ZX1_PCIX_VGA_SLOT;
    }
}

UINT16 fw_sal_revision(void)
{
    UINT64 family = (fw_read_cpuid3() >> IA64_CPUID3_FAMILY_SHIFT) &
                    IA64_CPUID3_FAMILY_MASK;

    if (fw_platform_is_zx1()) {
        return SAL_REVISION_HP_ZX1;
    }
    return family == IA64_CPUID3_FAMILY_MERCED ? SAL_REVISION_3_0 :
                                                 SAL_REVISION_3_2;
}

static SAL_RETURN_VALUE sal_proc_entry(UINT64 Index, UINT64 Arg1, UINT64 Arg2,
                                        UINT64 Arg3, UINT64 Arg4, UINT64 Arg5,
                                        UINT64 Arg6, UINT64 Arg7);

UINT64 fw_sal_proc_function_entry(void)
{
    return fw_function_entry((UINTN)sal_proc_entry);
}

typedef struct {
    UINT64 HandlerAddr1;
    UINT64 Gp1;
    UINT64 HandlerLen1;
    UINT64 HandlerAddr2;
    UINT64 Gp2;
    UINT64 HandlerLen2;
    BOOLEAN Valid;
} SAL_VECTOR_REGISTRATION;

typedef struct {
    UINT64 Mechanism;
    UINT64 Value;
    UINT64 Timeout;
    UINT64 Options;
    BOOLEAN Valid;
} SAL_MC_PARAM_REGISTRATION;

static SAL_VECTOR_REGISTRATION mSalVectors[SAL_VECTOR_COUNT];
static SAL_MC_PARAM_REGISTRATION mSalMcParams[SAL_MC_PARAM_COUNT];
static UINT64 mSalPalProcPhysicalAddress __attribute__((used));

static SAL_RETURN_VALUE sal_return(UINT64 Status, UINT64 Value0,
                                   UINT64 Value1, UINT64 Value2)
{
    SAL_RETURN_VALUE Ret;

    Ret.Status = Status;
    Ret.Value0 = Value0;
    Ret.Value1 = Value1;
    Ret.Value2 = Value2;
    return Ret;
}

static BOOLEAN sal_vector_length_cs_valid(UINT64 LengthCs)
{
    if ((LengthCs & SAL_VECTOR_CHECKSUM_VALID) == 0) {
        return 1;
    }

    if ((LengthCs & SAL_VECTOR_LENGTH_RESERVED_MASK) != 0) {
        return 0;
    }

    return (LengthCs & SAL_VECTOR_LENGTH_MASK) != 0 &&
           (LengthCs & 0xfU) == 0;
}

static BOOLEAN sal_vector_entry_valid(UINT64 Address, UINT64 LengthCs)
{
    if ((Address & 0xfU) != 0) {
        return 0;
    }

    return sal_vector_length_cs_valid(LengthCs);
}

/* SAL spec 245359-007 SAL_SET_VECTORS: the code and its checksum byte sum
 * to zero.  fw_sal_init (entry.S) makes the same check for OS_INIT. */
static BOOLEAN sal_vector_code_authentic(UINT64 Address, UINT64 LengthCs)
{
    const volatile UINT8 *code = (const volatile UINT8 *)(UINTN)Address;
    UINT64 length = LengthCs & SAL_VECTOR_LENGTH_MASK;
    UINT8 sum = (UINT8)(LengthCs >> SAL_VECTOR_CHECKSUM_SHIFT);

    if ((LengthCs & SAL_VECTOR_CHECKSUM_VALID) == 0) {
        return 1;
    }
    while (length-- != 0) {
        sum = (UINT8)(sum + *code++);
    }
    return sum == 0;
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_set_vectors(UINT64 VectorType, UINT64 PhysAddr1, UINT64 Gp1,
                UINT64 LengthCs1, UINT64 PhysAddr2, UINT64 Gp2,
                UINT64 LengthCs2)
{
    SAL_VECTOR_REGISTRATION *entry;

    if (VectorType >= SAL_VECTOR_COUNT ||
        !sal_vector_entry_valid(PhysAddr1, LengthCs1) ||
        (VectorType == SAL_VECTOR_OS_INIT &&
         ((PhysAddr1 == 0) != (PhysAddr2 == 0) ||
          !sal_vector_entry_valid(PhysAddr2, LengthCs2))) ||
        (VectorType != SAL_VECTOR_OS_INIT &&
         (PhysAddr2 != 0 || Gp2 != 0 || LengthCs2 != 0))) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    entry = &mSalVectors[VectorType];
    entry->HandlerAddr1 = PhysAddr1;
    entry->Gp1 = Gp1;
    entry->HandlerLen1 = LengthCs1;
    entry->HandlerAddr2 = PhysAddr2;
    entry->Gp2 = Gp2;
    entry->HandlerLen2 = LengthCs2;
    entry->Valid = 1;
    if (VectorType == SAL_VECTOR_OS_INIT) {
        mFwSalInit.Valid = 0;
        __asm__ volatile ("mf;;" : : : "memory");
        mFwSalInit.MonarchEntry = PhysAddr1;
        mFwSalInit.MonarchGp = Gp1;
        mFwSalInit.MonarchLengthCs = LengthCs1;
        mFwSalInit.SlaveEntry = PhysAddr2;
        mFwSalInit.SlaveGp = Gp2;
        mFwSalInit.SlaveLengthCs = LengthCs2;
        __asm__ volatile ("mf;;" : : : "memory");
        mFwSalInit.Valid = PhysAddr1 != 0;
    }
    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_set_vectors_selftest(void)
{
    SAL_VECTOR_REGISTRATION saved[SAL_VECTOR_COUNT];
    FW_SAL_INIT_BLOCK saved_init = mFwSalInit;
    SAL_RETURN_VALUE mca_valid;
    SAL_RETURN_VALUE bad_secondary;
    SAL_RETURN_VALUE bad_type;
    SAL_RETURN_VALUE init_mismatch;
    SAL_RETURN_VALUE init_checksum_valid;
    SAL_RETURN_VALUE bad_checksum_reserved;
    SAL_RETURN_VALUE bad_checksum_length;
    UINT64 length_cs = 0x20U | SAL_VECTOR_CHECKSUM_VALID | (0x80ULL << 40);
    UINTN i;
    BOOLEAN ok;

    for (i = 0; i < SAL_VECTOR_COUNT; i++) {
        saved[i] = mSalVectors[i];
    }

    mca_valid = sal_set_vectors(SAL_VECTOR_OS_MCA, 0x2000, 0x1000, 0,
                                0, 0, 0);
    bad_secondary = sal_set_vectors(SAL_VECTOR_OS_MCA, 0x2000, 0x1000, 0,
                                    0x3000, 0, 0);
    bad_type = sal_set_vectors(3, 0, 0, 0, 0, 0, 0);
    init_mismatch = sal_set_vectors(SAL_VECTOR_OS_INIT, 0, 0, 0,
                                    0x3000, 0, 0);
    init_checksum_valid = sal_set_vectors(SAL_VECTOR_OS_INIT, 0x2000, 0x1000,
                                          length_cs, 0x3000, 0x1000,
                                          length_cs);
    bad_checksum_reserved =
        sal_set_vectors(SAL_VECTOR_OS_BOOT_RENDEZ, 0x2000, 0x1000,
                        length_cs | (1ULL << 33), 0, 0, 0);
    bad_checksum_length =
        sal_set_vectors(SAL_VECTOR_OS_BOOT_RENDEZ, 0x2000, 0x1000,
                        SAL_VECTOR_CHECKSUM_VALID | 0x18U, 0, 0, 0);

    ok = mca_valid.Status == SAL_STATUS_SUCCESS &&
         bad_secondary.Status == SAL_STATUS_INVALID_ARGUMENT &&
         bad_type.Status == SAL_STATUS_INVALID_ARGUMENT &&
         init_mismatch.Status == SAL_STATUS_INVALID_ARGUMENT &&
         init_checksum_valid.Status == SAL_STATUS_SUCCESS &&
         bad_checksum_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
         bad_checksum_length.Status == SAL_STATUS_INVALID_ARGUMENT;

    for (i = 0; i < SAL_VECTOR_COUNT; i++) {
        mSalVectors[i] = saved[i];
    }
    mFwSalInit = saved_init;

    return ok;
}

static BOOLEAN sal_state_type_valid(UINT64 Type)
{
    return Type <= SAL_STATE_TYPE_CPE;
}

static BOOLEAN sal_reserved_args_are_zero(UINT64 Arg1, UINT64 Arg2,
                                          UINT64 Arg3, UINT64 Arg4,
                                          UINT64 Arg5, UINT64 Arg6)
{
    return Arg1 == 0 && Arg2 == 0 && Arg3 == 0 &&
           Arg4 == 0 && Arg5 == 0 && Arg6 == 0;
}

static BOOLEAN sal_interrupt_vector_valid(UINT64 Vector, BOOLEAN AllowZero)
{
    return (AllowZero && Vector == 0) || (Vector >= 0x10 && Vector <= 0xff);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_get_state_info_size(UINT64 Type, UINT64 Reserved1, UINT64 Reserved2,
                        UINT64 Reserved3, UINT64 Reserved4, UINT64 Reserved5,
                        UINT64 Reserved6)
{
    if (!sal_state_type_valid(Type) ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, Reserved6)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    /*
     * Advertise room for the generic record header and one section header.
     * This also accommodates consumers that initialize first-section
     * metadata before requesting a record when none is pending.
     */
    return sal_return(SAL_STATUS_SUCCESS, SAL_ERROR_RECORD_MIN_SIZE,
                      0, 0);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_get_state_info(UINT64 Type, UINT64 Reserved1, UINT64 MemAddr,
                   UINT64 Reserved2, UINT64 Reserved3, UINT64 Reserved4,
                   UINT64 Reserved5)
{
    (void)MemAddr;

    if (!sal_state_type_valid(Type) ||
        Reserved1 != 0 ||
        !sal_reserved_args_are_zero(Reserved2, Reserved3, Reserved4,
                                    Reserved5, 0, 0)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    return sal_return(SAL_STATUS_NO_INFORMATION, 0, 0, 0);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_clear_state_info(UINT64 Type, UINT64 Reserved1, UINT64 Reserved2,
                     UINT64 Reserved3, UINT64 Reserved4, UINT64 Reserved5,
                     UINT64 Reserved6)
{
    if (!sal_state_type_valid(Type) ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, Reserved6)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_state_info_selftest(void)
{
    SAL_RETURN_VALUE size_valid;
    SAL_RETURN_VALUE size_bad_reserved;
    SAL_RETURN_VALUE info_empty;
    SAL_RETURN_VALUE info_bad_type;
    SAL_RETURN_VALUE clear_valid;
    SAL_RETURN_VALUE clear_bad_reserved;

    size_valid = sal_get_state_info_size(SAL_STATE_TYPE_MCA,
                                         0, 0, 0, 0, 0, 0);
    size_bad_reserved = sal_get_state_info_size(SAL_STATE_TYPE_MCA,
                                                0, 0, 0, 0, 1, 0);
    info_empty = sal_get_state_info(SAL_STATE_TYPE_CPE,
                                    0, 0x2000, 0, 0, 0, 0);
    info_bad_type = sal_get_state_info(4, 0, 0x2000, 0, 0, 0, 0);
    clear_valid = sal_clear_state_info(SAL_STATE_TYPE_INIT,
                                       0, 0, 0, 0, 0, 0);
    clear_bad_reserved = sal_clear_state_info(SAL_STATE_TYPE_INIT,
                                              0, 0, 0, 0, 0, 1);

    return size_valid.Status == SAL_STATUS_SUCCESS &&
           size_valid.Value0 == SAL_ERROR_RECORD_MIN_SIZE &&
           size_bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
           info_empty.Status == SAL_STATUS_NO_INFORMATION &&
           info_empty.Value0 == 0 &&
           info_bad_type.Status == SAL_STATUS_INVALID_ARGUMENT &&
           clear_valid.Status == SAL_STATUS_SUCCESS &&
           clear_bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT;
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_cache_flush(UINT64 IorD, UINT64 Reserved1, UINT64 Reserved2,
                UINT64 Reserved3, UINT64 Reserved4, UINT64 Reserved5,
                UINT64 Reserved6)
{
    if (IorD < 1 || IorD > 4 ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, Reserved6)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_cache_init(UINT64 Reserved1, UINT64 Reserved2, UINT64 Reserved3,
               UINT64 Reserved4, UINT64 Reserved5, UINT64 Reserved6,
               UINT64 Reserved7)
{
    if (Reserved7 != 0 ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, Reserved6)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_cache_services_selftest(void)
{
    SAL_RETURN_VALUE flush_valid;
    SAL_RETURN_VALUE flush_bad_type;
    SAL_RETURN_VALUE flush_bad_reserved;
    SAL_RETURN_VALUE init_valid;
    SAL_RETURN_VALUE init_bad_reserved;

    flush_valid = sal_cache_flush(4, 0, 0, 0, 0, 0, 0);
    flush_bad_type = sal_cache_flush(5, 0, 0, 0, 0, 0, 0);
    flush_bad_reserved = sal_cache_flush(1, 0, 1, 0, 0, 0, 0);
    init_valid = sal_cache_init(0, 0, 0, 0, 0, 0, 0);
    init_bad_reserved = sal_cache_init(0, 0, 0, 0, 0, 0, 1);

    return flush_valid.Status == SAL_STATUS_SUCCESS &&
           flush_bad_type.Status == SAL_STATUS_INVALID_ARGUMENT &&
           flush_bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
           init_valid.Status == SAL_STATUS_SUCCESS &&
           init_bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT;
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_mc_rendez(UINT64 Reserved1, UINT64 Reserved2, UINT64 Reserved3,
              UINT64 Reserved4, UINT64 Reserved5, UINT64 Reserved6,
              UINT64 Reserved7)
{
    if (Reserved1 != 0 || Reserved2 != 0 || Reserved3 != 0 ||
        Reserved4 != 0 || Reserved5 != 0 || Reserved6 != 0 ||
        Reserved7 != 0) {
        return sal_return(SAL_STATUS_ERROR, 0, 0, 0);
    }

    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_mc_rendez_selftest(void)
{
    SAL_RETURN_VALUE valid;
    SAL_RETURN_VALUE invalid;

    valid = sal_mc_rendez(0, 0, 0, 0, 0, 0, 0);
    if (valid.Status != SAL_STATUS_SUCCESS ||
        valid.Value0 != 0 || valid.Value1 != 0 || valid.Value2 != 0) {
        return 0;
    }

    invalid = sal_mc_rendez(1, 0, 0, 0, 0, 0, 0);
    return invalid.Status == SAL_STATUS_ERROR &&
           invalid.Value0 == 0 && invalid.Value1 == 0 && invalid.Value2 == 0;
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_mc_set_params(UINT64 ParamType, UINT64 IorM, UINT64 IorMVal,
                  UINT64 Timeout, UINT64 McaOpt, UINT64 Reserved1,
                  UINT64 Reserved2)
{
    SAL_MC_PARAM_REGISTRATION *entry;

    if (Reserved1 != 0 || Reserved2 != 0 ||
        ParamType < SAL_MC_PARAM_RENDEZ_INT ||
        ParamType > SAL_MC_PARAM_CPE_INT) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    if (ParamType == SAL_MC_PARAM_RENDEZ_INT) {
        /* Vector 0 names the PMI, for the rendezvous only. */
        if (IorM != SAL_MC_PARAM_MECHANISM_INT ||
            !sal_interrupt_vector_valid(IorMVal, 1) ||
            (McaOpt & ~SAL_MC_OPTION_MASK) != 0) {
            return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
        }
    } else if (ParamType == SAL_MC_PARAM_RENDEZ_WAKEUP) {
        if (McaOpt != 0 ||
            (IorM == SAL_MC_PARAM_MECHANISM_INT &&
             !sal_interrupt_vector_valid(IorMVal, 0)) ||
            (IorM == SAL_MC_PARAM_MECHANISM_MEM && (IorMVal & 0x7U) != 0) ||
            (IorM != SAL_MC_PARAM_MECHANISM_INT &&
             IorM != SAL_MC_PARAM_MECHANISM_MEM)) {
            return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
        }
    } else {
        if (IorM != SAL_MC_PARAM_MECHANISM_INT ||
            !sal_interrupt_vector_valid(IorMVal, 0) ||
            McaOpt != 0) {
            return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
        }
    }

    entry = &mSalMcParams[ParamType];
    entry->Mechanism = IorM;
    entry->Value = IorMVal;
    entry->Timeout = Timeout;
    entry->Options = McaOpt;
    entry->Valid = 1;
    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_mc_set_params_selftest(void)
{
    SAL_MC_PARAM_REGISTRATION saved[SAL_MC_PARAM_COUNT];
    SAL_RETURN_VALUE rendez;
    SAL_RETURN_VALUE wake_mem;
    SAL_RETURN_VALUE rendez_pmi;
    SAL_RETURN_VALUE cpe;
    SAL_RETURN_VALUE cpe_zero;
    SAL_RETURN_VALUE bad_reserved;
    SAL_RETURN_VALUE bad_vector;
    SAL_RETURN_VALUE bad_mem_align;
    SAL_RETURN_VALUE bad_options;
    BOOLEAN ok;
    UINTN i;

    for (i = 0; i < SAL_MC_PARAM_COUNT; i++) {
        saved[i] = mSalMcParams[i];
    }

    rendez = sal_mc_set_params(SAL_MC_PARAM_RENDEZ_INT,
                               SAL_MC_PARAM_MECHANISM_INT, 0xf0, 250,
                               SAL_MC_OPTION_MASK, 0, 0);
    wake_mem = sal_mc_set_params(SAL_MC_PARAM_RENDEZ_WAKEUP,
                                 SAL_MC_PARAM_MECHANISM_MEM, 0x2000, 0,
                                 0, 0, 0);
    rendez_pmi = sal_mc_set_params(SAL_MC_PARAM_RENDEZ_INT,
                                   SAL_MC_PARAM_MECHANISM_INT, 0, 250,
                                   0, 0, 0);
    cpe = sal_mc_set_params(SAL_MC_PARAM_CPE_INT,
                            SAL_MC_PARAM_MECHANISM_INT, 0x10, 0, 0, 0, 0);
    cpe_zero = sal_mc_set_params(SAL_MC_PARAM_CPE_INT,
                                 SAL_MC_PARAM_MECHANISM_INT, 0, 0, 0, 0, 0);
    bad_reserved = sal_mc_set_params(SAL_MC_PARAM_RENDEZ_INT,
                                     SAL_MC_PARAM_MECHANISM_INT, 0x20, 0,
                                     0, 1, 0);
    bad_vector = sal_mc_set_params(SAL_MC_PARAM_CPE_INT,
                                   SAL_MC_PARAM_MECHANISM_INT, 0xf, 0,
                                   0, 0, 0);
    bad_mem_align = sal_mc_set_params(SAL_MC_PARAM_RENDEZ_WAKEUP,
                                      SAL_MC_PARAM_MECHANISM_MEM, 0x2004, 0,
                                      0, 0, 0);
    bad_options = sal_mc_set_params(SAL_MC_PARAM_RENDEZ_INT,
                                    SAL_MC_PARAM_MECHANISM_INT, 0x20, 0,
                                    1ULL << 2, 0, 0);

    ok = rendez.Status == SAL_STATUS_SUCCESS &&
         wake_mem.Status == SAL_STATUS_SUCCESS &&
         rendez_pmi.Status == SAL_STATUS_SUCCESS &&
         cpe.Status == SAL_STATUS_SUCCESS &&
         cpe_zero.Status == SAL_STATUS_INVALID_ARGUMENT &&
         bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
         bad_vector.Status == SAL_STATUS_INVALID_ARGUMENT &&
         bad_mem_align.Status == SAL_STATUS_INVALID_ARGUMENT &&
         bad_options.Status == SAL_STATUS_INVALID_ARGUMENT;

    for (i = 0; i < SAL_MC_PARAM_COUNT; i++) {
        mSalMcParams[i] = saved[i];
    }

    return ok;
}

/*
 * The interval timer and RTC clocks and the drifts are optional (SAL spec,
 * SAL_FREQ_BASE).  The rx2600 answers 200 MHz +/-100 ppm, 1.3 GHz (the ITC)
 * +/-100 ppm and 32768 Hz +/-23 ppm (capture 2026-10-03, SAL-7); no document
 * gives the i2000's answers, so 460gx gives the platform clock alone.
 */
#define ZX1_CLOCK_DRIFT_PPM 100
#define ZX1_RTC_FREQUENCY   32768
#define ZX1_RTC_DRIFT_PPM   23

static SAL_RETURN_VALUE __attribute__((noinline))
sal_freq_base(UINT64 ClockType, UINT64 Reserved1, UINT64 Reserved2,
              UINT64 Reserved3, UINT64 Reserved4, UINT64 Reserved5,
              UINT64 Reserved6)
{
    BOOLEAN zx1 = fw_platform_is_zx1();

    if (ClockType > SAL_FREQ_BASE_RTC ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, Reserved6)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, (UINT64)-1,
                          (UINT64)-1, 0);
    }

    if (ClockType == SAL_FREQ_BASE_PLATFORM) {
        return sal_return(SAL_STATUS_SUCCESS, mFwPlatformBaseFrequency,
                          zx1 ? ZX1_CLOCK_DRIFT_PPM : (UINT64)-1, 0);
    }
    if (!zx1 || (ClockType == SAL_FREQ_BASE_ITC && mFwItcFrequency == 0)) {
        return sal_return(SAL_STATUS_SUCCESS, (UINT64)-1, (UINT64)-1, 0);
    }
    if (ClockType == SAL_FREQ_BASE_ITC) {
        return sal_return(SAL_STATUS_SUCCESS, mFwItcFrequency,
                          ZX1_CLOCK_DRIFT_PPM, 0);
    }
    return sal_return(SAL_STATUS_SUCCESS, ZX1_RTC_FREQUENCY,
                      ZX1_RTC_DRIFT_PPM, 0);
}

BOOLEAN __attribute__((noinline)) sal_freq_base_selftest(void)
{
    SAL_RETURN_VALUE platform;
    SAL_RETURN_VALUE optional;
    SAL_RETURN_VALUE invalid_type;
    SAL_RETURN_VALUE invalid_reserved;

    BOOLEAN zx1 = fw_platform_is_zx1();

    platform = sal_freq_base(0, 0, 0, 0, 0, 0, 0);
    optional = sal_freq_base(2, 0, 0, 0, 0, 0, 0);
    invalid_type = sal_freq_base(3, 0, 0, 0, 0, 0, 0);
    invalid_reserved = sal_freq_base(0, 0, 0, 1, 0, 0, 0);

    return platform.Status == SAL_STATUS_SUCCESS &&
           platform.Value0 == mFwPlatformBaseFrequency &&
           platform.Value1 == (zx1 ? ZX1_CLOCK_DRIFT_PPM : (UINT64)-1) &&
           optional.Status == SAL_STATUS_SUCCESS &&
           optional.Value0 == (zx1 ? ZX1_RTC_FREQUENCY : (UINT64)-1) &&
           optional.Value1 == (zx1 ? ZX1_RTC_DRIFT_PPM : (UINT64)-1) &&
           invalid_type.Status == SAL_STATUS_INVALID_ARGUMENT &&
           invalid_reserved.Status == SAL_STATUS_INVALID_ARGUMENT;
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_physical_id_info(UINT64 Reserved1, UINT64 Reserved2, UINT64 Reserved3,
                     UINT64 Reserved4, UINT64 Reserved5, UINT64 Reserved6,
                     UINT64 Reserved7)
{
    if (Reserved7 != 0 ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, Reserved6)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_register_physical_addr(UINT64 Entity, UINT64 Address, UINT64 Reserved1,
                           UINT64 Reserved2, UINT64 Reserved3,
                           UINT64 Reserved4, UINT64 Reserved5)
{
    if (Entity != SAL_PHYSICAL_ENTITY_PAL_PROC ||
        !sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, Reserved5, 0)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }
    mSalPalProcPhysicalAddress = Address;
    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_physical_services_selftest(void)
{
    UINT64 saved = mSalPalProcPhysicalAddress;
    SAL_RETURN_VALUE id;
    SAL_RETURN_VALUE id_bad_reserved;
    SAL_RETURN_VALUE reg;
    SAL_RETURN_VALUE reg_bad_entity;
    SAL_RETURN_VALUE reg_bad_reserved;
    BOOLEAN ok;

    id = sal_physical_id_info(0, 0, 0, 0, 0, 0, 0);
    id_bad_reserved = sal_physical_id_info(0, 0, 0, 0, 0, 0, 1);
    reg = sal_register_physical_addr(SAL_PHYSICAL_ENTITY_PAL_PROC,
                                     0x2000, 0, 0, 0, 0, 0);
    reg_bad_entity = sal_register_physical_addr(1, 0x2000, 0, 0, 0, 0, 0);
    reg_bad_reserved =
        sal_register_physical_addr(SAL_PHYSICAL_ENTITY_PAL_PROC,
                                   0x2000, 0, 0, 1, 0, 0);

    ok = id.Status == SAL_STATUS_SUCCESS && id.Value0 == 0 &&
         id_bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
         reg.Status == SAL_STATUS_SUCCESS &&
         reg_bad_entity.Status == SAL_STATUS_INVALID_ARGUMENT &&
         reg_bad_reserved.Status == SAL_STATUS_INVALID_ARGUMENT;

    mSalPalProcPhysicalAddress = saved;
    return ok;
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_update_pal(UINT64 ParamBuf, UINT64 ScratchBuf, UINT64 ScratchBufSize,
               UINT64 Reserved1, UINT64 Reserved2, UINT64 Reserved3,
               UINT64 Reserved4)
{
    if (ParamBuf == 0 || (ParamBuf & 0xfU) != 0 ||
        (ScratchBuf == 0 && ScratchBufSize != 0) ||
        Reserved1 != 0 || Reserved2 != 0 ||
        Reserved3 != 0 || Reserved4 != 0) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    /*
     * The VM firmware image is immutable: report the architectural storage
     * write failure instead of advertising the procedure as absent.
     */
    return sal_return(SAL_STATUS_ERROR, SAL_UPDATE_PAL_WRITE_FAILURE, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_update_pal_selftest(void)
{
    SAL_RETURN_VALUE invalid;
    SAL_RETURN_VALUE readonly;

    invalid = sal_update_pal(0x2001, 0, 0, 0, 0, 0, 0);
    if (invalid.Status != SAL_STATUS_INVALID_ARGUMENT) {
        return 0;
    }

    readonly = sal_update_pal(0x2000, 0, 0, 0, 0, 0, 0);
    return readonly.Status == SAL_STATUS_ERROR &&
           readonly.Value0 == SAL_UPDATE_PAL_WRITE_FAILURE &&
           readonly.Value1 == 0 && readonly.Value2 == 0;
}

/*
 * The display's frame buffer is where its memory BAR puts it, BAR1 on the
 * Quadro2 (registers in BAR0) and BAR0 on the others, as a video BIOS reads
 * it; read once, as our POST assigned it (fw_platform_pci_plan).  An empty
 * or unassigned seat leaves the start of the 460GX's display window.
 */
static UINT64 mVgaFbBase;

UINT64 fw_vga_fb_base(void)
{
    UINT8 bus = IA64_460GX_GXB_BUS;
    UINT8 device = IA64_460GX_GXB_VGA_SLOT;
    UINT32 id;
    UINT32 bar;
    UINT8 offset;

    if (mVgaFbBase != 0) {
        return mVgaFbBase;
    }
    if (fw_platform_is_zx1()) {
        fw_platform_zx1_display(&bus, &device);
    }
    id = (UINT32)pci_config_read_value(0, bus, device, 0, 0, 4);
    offset = (UINT16)id == 0x10deU ? 0x14U : 0x10U;
    bar = (UINT32)pci_config_read_value(0, bus, device, 0, offset, 4);
    if ((UINT16)id == 0xffffU || (bar & 1U) != 0 || (bar & ~0xfU) == 0) {
        return FW_460GX_GXB_MMIO_BASE;
    }
    mVgaFbBase = bar & ~0xfULL;
    if ((bar & 0x6U) == 0x4U) {
        mVgaFbBase |= pci_config_read_value(0, bus, device, 0, offset + 4U,
                                            4) << 32;
    }
    return mVgaFbBase;
}

/*
 * The configuration mechanism follows the chipset.  The 460GX has only the
 * CF8/CFC pair in legacy I/O space (SSDM 2.3.1), so its window is the I/O
 * port space; on zx1 each ioa makes the cycles on its rope through its
 * CONFIG_ADDRESS/DATA pair (ioa ERS 8.10), so the window is the rope window
 * where the ioas' registers answer.  Either window is described RUNTIME and
 * reached through the SetVirtualAddressMap-converted pointer
 * (mRuntimePciConfigWindow) once the OS has switched to virtual mode.
 */
BOOLEAN fw_pci_config_by_ports(void)
{
    return fw_platform_is_460gx();
}

UINT64 fw_pci_config_window_base(void)
{
    return fw_pci_config_by_ports() ? LEGACY_IO_BASE :
                                      IA64_ZX1_ROPE_WINDOW_BASE;
}

static UINT64 pci_config_cpu_base_for_mode(BOOLEAN Translated)
{
    if (!Translated) {
        return fw_pci_config_window_base();
    }
    if (mVirtualAddressMapApplied) {
        return mRuntimePciConfigWindow;
    }
    return IA64_REGION6_BASE | fw_pci_config_window_base();
}

static UINT64 pci_config_cpu_base(void)
{
    return pci_config_cpu_base_for_mode(fw_data_translation_enabled());
}

static UINT64 pci_config_all_ones(UINTN Size)
{
    if (Size >= 8) {
        return ~(UINT64)0;
    }
    return (1ULL << (Size * 8U)) - 1U;
}

/*
 * CF8/CFC: the address register takes the type 1 form (enable, bus,
 * device, function, dword register); the data port answers the dword's
 * bytes at CFCh..CFFh.  Only the 256-byte header is reachable this way.
 */
static BOOLEAN pci_config_ports_select(UINT64 Segment, UINT64 Bus,
                                       UINT64 Device, UINT64 Function,
                                       UINT64 Offset,
                                       volatile UINT32 **Address,
                                       UINT32 *Select, volatile UINT8 **Data)
{
    UINT64 base;

    if (Segment != 0 || Bus > 0xff || Device > 0x1f || Function > 7 ||
        Offset >= 0x100) {
        return 0;
    }
    base = pci_config_cpu_base();
    *Address = (volatile UINT32 *)(UINTN)(base + 0xcf8U);
    *Select = 0x80000000U | ((UINT32)Bus << 16) | ((UINT32)Device << 11) |
              ((UINT32)Function << 8) | ((UINT32)Offset & 0xfcU);
    *Data = (volatile UINT8 *)(UINTN)(base + 0xcfcU + (Offset & 3U));
    return 1;
}

/*
 * The ioa of the rope whose bus range holds @Bus, the CONFIG_ADDRESS value
 * for the cycle and the CONFIG_DATA byte lane: the rope's own bus is bus 0
 * of the pair and a bus behind a bridge keeps its number, as the HP
 * firmware's SAL addresses them (ia64_lba.c).  Only the 256-byte header is
 * reachable this way.
 */
static BOOLEAN pci_config_ioa_select(UINT64 Segment, UINT64 Bus,
                                     UINT64 Device, UINT64 Function,
                                     UINT64 Offset, volatile UINT32 **Address,
                                     UINT32 *Select, volatile UINT8 **Data)
{
    UINT64 csr;
    UINTN i;

    if (Segment != 0 || Bus > 0xff || Device > 0x1f || Function > 7 ||
        Offset >= 0x100) {
        return 0;
    }
    for (i = 0; i < FW_ARRAY_SIZE(mZx1RopeBuses); i++) {
        if (Bus >= mZx1RopeBuses[i].Secondary &&
            Bus <= mZx1RopeBuses[i].Subordinate) {
            break;
        }
    }
    if (i == FW_ARRAY_SIZE(mZx1RopeBuses)) {
        return 0;
    }
    if (!mZx1RopeWindowOpen) {
        fw_platform_init_rope_window();
    }
    csr = pci_config_cpu_base() +
          mZx1RopeBuses[i].Rope * IA64_ZX1_ROPE_CSR_STRIDE;
    *Address = (volatile UINT32 *)(UINTN)(csr + ZX1_IOA_CONFIG_ADDRESS);
    *Select = ((Bus == mZx1RopeBuses[i].Secondary ? 0U : (UINT32)Bus) << 16) |
              ((UINT32)Device << 11) | ((UINT32)Function << 8) |
              ((UINT32)Offset & 0xfcU);
    *Data = (volatile UINT8 *)(UINTN)(csr + ZX1_IOA_CONFIG_DATA +
                                      (Offset & 3U));
    return 1;
}

/*
 * SAL_PCI_CONFIG_READ and _WRITE are MP-safe and re-entrant (SAL 3.2,
 * Table 9-2), and an address/data pair (the 460GX's CF8h/CFCh, an ioa's
 * CONFIG_ADDRESS/DATA) is one shared register: one processor at a time
 * owns it, and a call that interrupts the owner on its own processor puts
 * the address back when it is done.
 */
static volatile UINT64 mPciConfigOwner;

static BOOLEAN pci_config_lock(void)
{
    UINT64 lid;

    __asm__ volatile ("mov %0 = cr.lid;;" : "=r"(lid) : : "memory");
    lid |= 1U;
    if (mPciConfigOwner == lid) {
        return 1;
    }
    while (__sync_val_compare_and_swap(&mPciConfigOwner, 0, lid) != 0) {
        __asm__ volatile ("hint @pause" : : : "memory");
    }
    return 0;
}

static void pci_config_unlock(BOOLEAN Nested)
{
    if (!Nested) {
        __sync_lock_release(&mPciConfigOwner);
    }
}

static UINT64 pci_config_mmio_read(UINT64 Address, UINTN Size)
{
    switch (Size) {
    case 1:
        return *(volatile UINT8 *)(UINTN)Address;
    case 2:
        return *(volatile UINT16 *)(UINTN)Address;
    default:
        return *(volatile UINT32 *)(UINTN)Address;
    }
}

static void pci_config_mmio_write(UINT64 Address, UINTN Size, UINT64 Value)
{
    switch (Size) {
    case 1:
        *(volatile UINT8 *)(UINTN)Address = (UINT8)Value;
        break;
    case 2:
        *(volatile UINT16 *)(UINTN)Address = (UINT16)Value;
        break;
    default:
        *(volatile UINT32 *)(UINTN)Address = (UINT32)Value;
        break;
    }
}

/* One configuration cycle: a read, or a write of @Value. */
static UINT64 pci_config_cycle(UINT64 Segment, UINT64 Bus, UINT64 Device,
                               UINT64 Function, UINT64 Offset, UINTN Size,
                               BOOLEAN Write, UINT64 Value)
{
    volatile UINT32 *address;
    volatile UINT8 *data;
    UINT32 select;
    UINT32 saved = 0;
    UINT64 result = 0;
    BOOLEAN nested;

    if (!(fw_pci_config_by_ports() ?
          pci_config_ports_select(Segment, Bus, Device, Function, Offset,
                                  &address, &select, &data) :
          pci_config_ioa_select(Segment, Bus, Device, Function, Offset,
                                &address, &select, &data))) {
        return pci_config_all_ones(Size);
    }
    nested = pci_config_lock();
    if (nested) {
        saved = *address;
    }
    *address = select;
    if (Write) {
        pci_config_mmio_write((UINT64)(UINTN)data, Size, Value);
    } else {
        result = pci_config_mmio_read((UINT64)(UINTN)data, Size);
    }
    if (nested) {
        *address = saved;
    }
    pci_config_unlock(nested);
    return result;
}

UINT64 pci_config_read_value(UINT64 Segment, UINT64 Bus, UINT64 Device,
                                    UINT64 Function, UINT64 Offset,
                                    UINTN Size)
{
    return pci_config_cycle(Segment, Bus, Device, Function, Offset, Size, 0,
                            0);
}

void pci_config_write_value(UINT64 Segment, UINT64 Bus, UINT64 Device,
                                   UINT64 Function, UINT64 Offset,
                                   UINTN Size, UINT64 Value)
{
    (void)pci_config_cycle(Segment, Bus, Device, Function, Offset, Size, 1,
                           Value);
}

static BOOLEAN __attribute__((noinline))
sal_pci_config_decode(UINT64 Address, UINT64 Size, UINT64 AddressType,
                      UINT64 *Segment, UINT64 *Bus, UINT64 *Device,
                      UINT64 *Function, UINT64 *Offset)
{
    if ((Size != 1 && Size != 2 && Size != 4) ||
        AddressType > 1) {
        return 0;
    }

    if (AddressType == 0) {
        if ((Address >> 32) != 0) {
            return 0;
        }
        *Offset = Address & 0xffU;
        *Function = (Address >> 8) & 0x7U;
        *Device = (Address >> 11) & 0x1fU;
        *Bus = (Address >> 16) & 0xffU;
        *Segment = (Address >> 24) & 0xffU;
    } else {
        if ((Address >> 44) != 0) {
            return 0;
        }
        *Offset = (Address & 0xffU) | (((Address >> 8) & 0xfU) << 8);
        *Function = (Address >> 12) & 0x7U;
        *Device = (Address >> 15) & 0x1fU;
        *Bus = (Address >> 20) & 0xffU;
        *Segment = (Address >> 28) & 0xffffU;
    }

    return ((*Offset & (Size - 1U)) == 0 && *Offset + Size <= 0x1000);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_pci_config_read(UINT64 Address, UINT64 Size, UINT64 AddressType,
                    UINT64 Reserved1, UINT64 Reserved2, UINT64 Reserved3,
                    UINT64 Reserved4)
{
    UINT64 segment;
    UINT64 bus;
    UINT64 device;
    UINT64 function;
    UINT64 offset;
    UINT64 value;

    if (!sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    Reserved4, 0, 0) ||
        !sal_pci_config_decode(Address, Size, AddressType, &segment, &bus,
                               &device, &function, &offset)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    value = pci_config_read_value(segment, bus, device, function, offset,
                                  (UINTN)Size);
    return sal_return(SAL_STATUS_SUCCESS, value, 0, 0);
}

static SAL_RETURN_VALUE __attribute__((noinline))
sal_pci_config_write(UINT64 Address, UINT64 Size, UINT64 Value,
                     UINT64 AddressType, UINT64 Reserved1,
                     UINT64 Reserved2, UINT64 Reserved3)
{
    UINT64 segment;
    UINT64 bus;
    UINT64 device;
    UINT64 function;
    UINT64 offset;

    if (!sal_reserved_args_are_zero(Reserved1, Reserved2, Reserved3,
                                    0, 0, 0) ||
        !sal_pci_config_decode(Address, Size, AddressType, &segment, &bus,
                               &device, &function, &offset)) {
        return sal_return(SAL_STATUS_INVALID_ARGUMENT, 0, 0, 0);
    }

    pci_config_write_value(segment, bus, device, function, offset,
                           (UINTN)Size, Value);
    return sal_return(SAL_STATUS_SUCCESS, 0, 0, 0);
}

BOOLEAN __attribute__((noinline)) sal_pci_config_selftest(void)
{
    SAL_RETURN_VALUE id;
    SAL_RETURN_VALUE id_ext;
    SAL_RETURN_VALUE command;
    SAL_RETURN_VALUE write_status;
    SAL_RETURN_VALUE bad_read_reserved;
    SAL_RETURN_VALUE bad_write_reserved;
    SAL_RETURN_VALUE bad_alignment;
    UINTN saved_runtime_window = mRuntimePciConfigWindow;
    BOOLEAN saved_virtual_map_applied = mVirtualAddressMapApplied;
    UINTN virtual_window = 0xe0000000d0018000ULL;

    mVirtualAddressMapApplied = 0;
    if (pci_config_cpu_base_for_mode(0) != fw_pci_config_window_base() ||
        pci_config_cpu_base_for_mode(1) !=
            (IA64_REGION6_BASE | fw_pci_config_window_base())) {
        mRuntimePciConfigWindow = saved_runtime_window;
        mVirtualAddressMapApplied = saved_virtual_map_applied;
        return 0;
    }
    mRuntimePciConfigWindow = virtual_window;
    mVirtualAddressMapApplied = 1;
    if (pci_config_cpu_base_for_mode(1) != virtual_window) {
        mRuntimePciConfigWindow = saved_runtime_window;
        mVirtualAddressMapApplied = saved_virtual_map_applied;
        return 0;
    }
    mRuntimePciConfigWindow = saved_runtime_window;
    mVirtualAddressMapApplied = saved_virtual_map_applied;

    id = sal_pci_config_read(0, 4, 0, 0, 0, 0, 0);
    if (id.Status != SAL_STATUS_SUCCESS) {
        return 0;
    }

    id_ext = sal_pci_config_read(0, 4, 1, 0, 0, 0, 0);
    if (id_ext.Status != SAL_STATUS_SUCCESS ||
        (UINT32)id_ext.Value0 != (UINT32)id.Value0) {
        return 0;
    }

    command = sal_pci_config_read(4, 2, 0, 0, 0, 0, 0);
    if (command.Status != SAL_STATUS_SUCCESS) {
        return 0;
    }

    write_status = sal_pci_config_write(4, 2, command.Value0, 0, 0, 0, 0);
    bad_read_reserved = sal_pci_config_read(0, 4, 0, 1, 0, 0, 0);
    bad_write_reserved = sal_pci_config_write(4, 2, command.Value0,
                                              0, 0, 1, 0);
    bad_alignment = sal_pci_config_read(1, 2, 0, 0, 0, 0, 0);
    return write_status.Status == SAL_STATUS_SUCCESS &&
           bad_read_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
           bad_write_reserved.Status == SAL_STATUS_INVALID_ARGUMENT &&
           bad_alignment.Status == SAL_STATUS_INVALID_ARGUMENT;
}

static BOOLEAN sal_runtime_state_valid(void)
{
    UINT64 psr = fw_read_psr();
    UINT64 translation = psr & (IA64_PSR_DT | IA64_PSR_RT | IA64_PSR_IT);

    return translation == 0 ||
           translation == (IA64_PSR_DT | IA64_PSR_RT | IA64_PSR_IT);
}

static SAL_RETURN_VALUE sal_proc_entry(UINT64 Index, UINT64 Arg1, UINT64 Arg2,
                                       UINT64 Arg3, UINT64 Arg4, UINT64 Arg5,
                                       UINT64 Arg6, UINT64 Arg7)
{
    UINT64 FunctionId = (UINT32)Index;
    SAL_RETURN_VALUE ret;

    if (!sal_runtime_state_valid()) {
        ret = sal_return(SAL_STATUS_ERROR, 0, 0, 0);
        goto out;
    }

    if (FunctionId == SAL_SET_VECTORS) {
        ret = sal_set_vectors(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_GET_STATE_INFO_SIZE) {
        ret = sal_get_state_info_size(Arg1, Arg2, Arg3, Arg4,
                                      Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_GET_STATE_INFO) {
        ret = sal_get_state_info(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_CLEAR_STATE_INFO) {
        ret = sal_clear_state_info(Arg1, Arg2, Arg3, Arg4,
                                   Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_MC_RENDEZ) {
        ret = sal_mc_rendez(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_MC_SET_PARAMS) {
        ret = sal_mc_set_params(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_REGISTER_PHYSICAL_ADDR) {
        ret = sal_register_physical_addr(Arg1, Arg2, Arg3, Arg4,
                                         Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_CACHE_FLUSH) {
        ret = sal_cache_flush(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_CACHE_INIT) {
        ret = sal_cache_init(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_PCI_CONFIG_READ) {
        ret = sal_pci_config_read(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_PCI_CONFIG_WRITE) {
        ret = sal_pci_config_write(Arg1, Arg2, Arg3, Arg4,
                                   Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_FREQ_BASE) {
        ret = sal_freq_base(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    /*
     * SAL_PHYSICAL_ID_INFO arrived with the December 2003 specification
     * (245359-007 revision history, "Added SAL_PHYSICAL_ID_INFO call"), so it
     * exists only on a platform advertising SAL 3.2.  A SAL 3.0 platform --
     * the Merced persona -- must report it as unimplemented rather than
     * offering a call its own SST revision predates.
     */
    if (FunctionId == SAL_PHYSICAL_ID_INFO) {
        if (fw_sal_revision() < SAL_REVISION_3_2) {
            ret = sal_return(SAL_STATUS_NOT_IMPLEMENTED, 0, 0, 0);
            goto out;
        }
        ret = sal_physical_id_info(Arg1, Arg2, Arg3, Arg4,
                                   Arg5, Arg6, Arg7);
        goto out;
    }

    if (FunctionId == SAL_UPDATE_PAL) {
        ret = sal_update_pal(Arg1, Arg2, Arg3, Arg4, Arg5, Arg6, Arg7);
        goto out;
    }

    ret = sal_return(SAL_STATUS_NOT_IMPLEMENTED, 0, 0, 0);

out:
    return ret;
}

BOOLEAN __attribute__((noinline)) sal_proc_dispatch_selftest(void)
{
    SAL_RETURN_VALUE masked;
    SAL_RETURN_VALUE unimplemented;

    masked = sal_proc_entry(0xfeedface00000000ULL | SAL_FREQ_BASE,
                            SAL_FREQ_BASE_PLATFORM, 0, 0, 0, 0, 0, 0);
    unimplemented = sal_proc_entry(0xfeedface04000000ULL,
                                   0, 0, 0, 0, 0, 0, 0);

    return sal_runtime_state_valid() &&
           masked.Status == SAL_STATUS_SUCCESS &&
           masked.Value0 == mFwPlatformBaseFrequency &&
           masked.Value1 == (fw_platform_is_zx1() ? ZX1_CLOCK_DRIFT_PPM :
                                                    (UINT64)-1) &&
           masked.Value2 == 0 &&
           unimplemented.Status == SAL_STATUS_NOT_IMPLEMENTED &&
           unimplemented.Value0 == 0 &&
           unimplemented.Value1 == 0 &&
           unimplemented.Value2 == 0;
}


/* --- UART/VGA-text/ConOut/ConIn console stack lives in console.c --------- */

UINT64 __attribute__((noinline)) fw_read_rsc(void)
{
    UINT64 rsc;

    __asm__ volatile ("mov %0 = ar.rsc" : "=r"(rsc));
    return rsc;
}

void __attribute__((noinline)) fw_restore_rsc(UINT64 rsc)
{
    __asm__ volatile ("mov ar.rsc = %0;;" : : "r"(rsc) : "memory");
}

void fw_restore_psr(UINT64 psr)
{
    __asm__ volatile (
        "rsm psr.i | psr.ic;;\n\t"
        "srlz.d;;\n\t"
        "movl r14 = 1f;;\n\t"
        "mov cr.ipsr = %0;;\n\t"
        "mov cr.iip = r14\n\t"
        "mov cr.ifs = r0;;\n\t"
        "rfi;;\n\t"
        "1:\n\t"
        "srlz.i;;"
        :
        : "r"(psr)
        : "r14", "memory");
}

extern UINTN fw_call_efi_entry(UINTN (*Entry)(EFI_HANDLE, EFI_SYSTEM_TABLE *),
                               EFI_HANDLE ImageHandle,
                               EFI_SYSTEM_TABLE *SystemTable,
                               UINT64 SavedPsr,
                               UINT64 EntryPsrLow);
extern VOID fw_call_ap_rendezvous(const UINT64 *Descriptor,
                                  UINT64 EntryPsrLow,
                                  UINT64 SavedPsrLow,
                                  UINT64 SavedRsc);
extern VOID fw_prepare_sal_handoff_registers(VOID);
extern UINTN fw_efi_entry_abi_probe(EFI_HANDLE ImageHandle,
                                    EFI_SYSTEM_TABLE *SystemTable);
extern UINTN fw_sal_handoff_probe(EFI_HANDLE ImageHandle,
                                  EFI_SYSTEM_TABLE *SystemTable);

#define FW_STRINGIFY_(x) #x
#define FW_STRINGIFY(x) FW_STRINGIFY_(x)

__asm__(
".text\n"
".macro FW_SET_RR address, value\n"
"    movl r14 = \\address\n"
"    movl r15 = \\value\n"
"    ;;\n"
"    mov rr[r14] = r15\n"
"    ;;\n"
".endm\n"
".macro FW_CLEAR_PKR index\n"
"    adds r14 = \\index, r0\n"
"    ;;\n"
"    mov pkr[r14] = r0\n"
"    ;;\n"
".endm\n"
".macro FW_PROBE_RR address\n"
"    movl r16 = \\address\n"
"    ;;\n"
"    mov r15 = rr[r16]\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
".endm\n"
".macro FW_PROBE_PKR index\n"
"    adds r16 = \\index, r0\n"
"    ;;\n"
"    mov r15 = pkr[r16]\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
".endm\n"
".align 16\n"
".global fw_prepare_sal_handoff_registers\n"
".type fw_prepare_sal_handoff_registers, @function\n"
".proc fw_prepare_sal_handoff_registers\n"
"fw_prepare_sal_handoff_registers:\n"
"    rsm psr.i | psr.ic\n"
"    ;;\n"
"    srlz.d\n"
"    ;;\n"
"    movl r14 = 0x4\n"
"    ;;\n"
"    mov cr.dcr = r14\n"
"    movl r14 = __fw_ivt\n"
"    ;;\n"
"    mov cr.iva = r14\n"
"    movl r14 = 0x3c\n"
"    ;;\n"
"    mov cr.pta = r14\n"
"    ;;\n"
"    FW_SET_RR 0x0000000000000000, 0x100030\n"
"    FW_SET_RR 0x2000000000000000, 0x100130\n"
"    FW_SET_RR 0x4000000000000000, 0x100230\n"
"    FW_SET_RR 0x6000000000000000, 0x100330\n"
"    FW_SET_RR 0x8000000000000000, 0x100430\n"
"    FW_SET_RR 0xa000000000000000, 0x100530\n"
"    FW_SET_RR 0xc000000000000000, 0x100630\n"
"    FW_SET_RR 0xe000000000000000, 0x100730\n"
".irp index, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15\n"
"    FW_CLEAR_PKR \\index\n"
".endr\n"
"    srlz.d\n"
"    ;;\n"
"    srlz.i\n"
"    ;;\n"
/* ITR(0) as the SAL system table names it (fw-acpi.h). */
"    movl r14 = __fw_image_start\n"
"    movl r15 = " FW_STRINGIFY(SAL_TR_ENCODED_PAGE_SIZE) "\n"
"    movl r16 = 0x661\n"
"    ;;\n"
"    dep r14 = 0, r14, 0, " FW_STRINGIFY(SAL_TR_PAGE_SHIFT) "\n"
"    ;;\n"
"    mov cr.ifa = r14\n"
"    or r16 = r16, r14\n"
"    mov cr.itir = r15\n"
"    mov r14 = r0\n"
"    ;;\n"
"    itr.i itr[r14] = r16\n"
"    ;;\n"
"    srlz.i\n"
"    ;;\n"
"    mov ar.rsc = r0\n"
"    br.ret.sptk.many b0\n"
".endp fw_prepare_sal_handoff_registers\n"
"\n"
".align 16\n"
".global fw_call_efi_entry\n"
".type fw_call_efi_entry, @function\n"
".proc fw_call_efi_entry\n"
"fw_call_efi_entry:\n"
"    .prologue\n"
"    .save ar.pfs, r37\n"
"    alloc r37 = ar.pfs, 5, 7, 2, 0\n"
"    .save rp, r38\n"
"    mov r38 = b0\n"
"    mov r39 = gp\n"
"    mov r40 = r35\n"
"    mov r41 = sp\n"
"    mov r43 = ar.rsc\n"
"    adds sp = -16, sp\n"
"    ;;\n"
"    adds r14 = 8, sp\n"
"    ;;\n"
"    st8 [sp] = r33\n"
"    st8 [r14] = r34\n"
"    mov r14 = r32\n"
"    ;;\n"
"    ld8 r15 = [r14], 8\n"
"    ;;\n"
"    ld8 gp = [r14]\n"
"    cmp.eq p6, p7 = r36, r0\n"
"    ;;\n"
"(p6) br.cond.sptk.few 3f\n"
"    ;;\n"
"    mov psr.l = r36\n"
"    ;;\n"
"    srlz.i\n"
"    ;;\n"
"3:\n"
"    mov ar.rsc = r0\n"
"    ;;\n"
"    bsw.1\n"
"    ;;\n"
"    mov r44 = r33\n"
"    mov r45 = r34\n"
"    mov b6 = r15\n"
"    br.call.sptk.many b0 = b6\n"
"    ;;\n"
"    mov r42 = r8\n"
"    mov ar.rsc = r43\n"
"    mov sp = r41\n"
"    mov gp = r39\n"
"    rsm psr.i | psr.ic\n"
"    ;;\n"
"    srlz.d\n"
"    ;;\n"
"    movl r14 = 4f\n"
"    ;;\n"
"    mov cr.ipsr = r40\n"
"    ;;\n"
"    mov cr.iip = r14\n"
"    mov cr.ifs = r0\n"
"    ;;\n"
"    rfi\n"
"    ;;\n"
"4:\n"
"    srlz.i\n"
"    ;;\n"
"    mov r8 = r42\n"
"    mov b0 = r38\n"
"    mov ar.pfs = r37\n"
"    br.ret.sptk.many b0\n"
".endp fw_call_efi_entry\n"
"\n"
".align 16\n"
".global fw_call_ap_rendezvous\n"
".type fw_call_ap_rendezvous, @function\n"
".proc fw_call_ap_rendezvous\n"
"fw_call_ap_rendezvous:\n"
"    .prologue\n"
"    .save ar.pfs, r36\n"
"    alloc r36 = ar.pfs, 4, 5, 0, 0\n"
"    .save rp, r37\n"
"    mov r37 = b0\n"
"    mov r38 = gp\n"
"    mov r39 = r34\n"
"    mov r40 = r35\n"
"    mov r14 = r32\n"
"    ;;\n"
"    ld8 r15 = [r14], 8\n"
"    ;;\n"
"    ld8 gp = [r14]\n"
"    ;;\n"
"    mov psr.l = r33\n"
"    ;;\n"
"    srlz.i\n"
"    ;;\n"
"    mov ar.rsc = r0\n"
"    ;;\n"
"    bsw.1\n"
"    ;;\n"
"    mov b6 = r15\n"
"    ;;\n"
"    br.call.sptk.many b0 = b6\n"
"    ;;\n"
"    rsm psr.i | psr.ic\n"
"    ;;\n"
"    srlz.d\n"
"    ;;\n"
"    bsw.0\n"
"    ;;\n"
"    mov psr.l = r39\n"
"    ;;\n"
"    srlz.i\n"
"    ;;\n"
"    mov ar.rsc = r40\n"
"    mov gp = r38\n"
"    mov b0 = r37\n"
"    mov ar.pfs = r36\n"
"    ;;\n"
"    br.ret.sptk.many b0\n"
".endp fw_call_ap_rendezvous\n"
"\n"
".align 16\n"
".global fw_efi_entry_abi_probe\n"
".type fw_efi_entry_abi_probe, @function\n"
".proc fw_efi_entry_abi_probe\n"
"fw_efi_entry_abi_probe:\n"
"    alloc r34 = ar.pfs, 2, 1, 0, 0\n"
"    adds r14 = 8, sp\n"
"    ;;\n"
"    ld8 r15 = [sp]\n"
"    ld8 r16 = [r14]\n"
"    ;;\n"
"    xor r15 = r15, r32\n"
"    xor r16 = r16, r33\n"
"    ;;\n"
"    or r15 = r15, r16\n"
"    mov r17 = ar.rsc\n"
"    ;;\n"
"    or r15 = r15, r17\n"
"    ;;\n"
"    cmp.eq p6, p7 = r15, r0\n"
"    ;;\n"
"(p6) adds r8 = 1, r0\n"
"(p7) mov r8 = r0\n"
"    mov ar.pfs = r34\n"
"    br.ret.sptk.many b0\n"
".endp fw_efi_entry_abi_probe\n"
"\n"
".align 16\n"
".global fw_sal_handoff_probe\n"
".type fw_sal_handoff_probe, @function\n"
".proc fw_sal_handoff_probe\n"
"fw_sal_handoff_probe:\n"
"    movl r14 = mSalHandoffProbe\n"
"    ;;\n"
"    mov r15 = psr\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = ar.rsc\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = cr.dcr\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = cr.iva\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = cr.pta\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = sp\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = ar.bsp\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    mov r15 = ar.bspstore\n"
"    ;;\n"
"    st8 [r14] = r15, 8\n"
"    FW_PROBE_RR 0x0000000000000000\n"
"    FW_PROBE_RR 0x2000000000000000\n"
"    FW_PROBE_RR 0x4000000000000000\n"
"    FW_PROBE_RR 0x6000000000000000\n"
"    FW_PROBE_RR 0x8000000000000000\n"
"    FW_PROBE_RR 0xa000000000000000\n"
"    FW_PROBE_RR 0xc000000000000000\n"
"    FW_PROBE_RR 0xe000000000000000\n"
".irp index, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15\n"
"    FW_PROBE_PKR \\index\n"
".endr\n"
"    ;;\n"
"    adds r8 = 1, r0\n"
"    br.ret.sptk.many b0\n"
".endp fw_sal_handoff_probe\n"
".purgem FW_SET_RR\n"
".purgem FW_CLEAR_PKR\n"
".purgem FW_PROBE_RR\n"
".purgem FW_PROBE_PKR\n");

BOOLEAN __attribute__((noinline)) efi_entry_handoff_selftest(void)
{
    return fw_call_efi_entry(fw_efi_entry_abi_probe, mImageHandle,
                             &mSystemTable, fw_read_psr(), 0) == 1;
}

/*
 * SAL 3.2.4 gives PSR.i = 0 for the hand-off to a loader, but the timer
 * events of EFI 1.10 5.1 need interrupts during boot services: the rx2600
 * starts its loaders with PSR.i = 1 (capture 2026-10-03, PSR = 0x6018).
 */
UINT64 sal_loader_psr_low(void)
{
    return IA64_PSR_AC | IA64_PSR_IC |
           (fw_timer_running() ? IA64_PSR_I : 0) |
           mResetFloatingPointDisableBits;
}

void prepare_sal_loader_handoff(void)
{
    fw_prepare_sal_handoff_registers();
}

BOOLEAN __attribute__((noinline)) sal_loader_handoff_selftest(void)
{
    /* mov r=psr cannot show the bank-1 entry: PSR.bn reads as 0. */
    UINT64 expected_psr = sal_loader_psr_low();
    UINTN i;

    fw_set_mem(&mSalHandoffProbe, sizeof(mSalHandoffProbe), 0xff);
    if (fw_call_efi_entry(fw_sal_handoff_probe, mImageHandle, &mSystemTable,
                          fw_read_psr(), sal_loader_psr_low()) != 1) {
        return 0;
    }

    if (mSalHandoffProbe.Psr != expected_psr ||
        mSalHandoffProbe.Rsc != 0 ||
        mSalHandoffProbe.Dcr != IA64_DCR_LC ||
        mSalHandoffProbe.Iva != SAL_IVT_BASE ||
        mSalHandoffProbe.Pta != SAL_PTA_DISABLED_VALUE ||
        mSalHandoffProbe.Sp < mBootStackBase +
                              IA64_EFI_MIN_STACK_BYTES ||
        mSalHandoffProbe.Sp >= mBootStackTop ||
        mSalHandoffProbe.Bsp < SAL_BACKING_STORE_BASE ||
        mSalHandoffProbe.Bsp + IA64_EFI_MIN_BACKING_BYTES >
            SAL_BACKING_STORE_END ||
        mSalHandoffProbe.BspStore < SAL_BACKING_STORE_BASE ||
        mSalHandoffProbe.BspStore > mSalHandoffProbe.Bsp) {
        return 0;
    }

    for (i = 0; i < 8; i++) {
        if (mSalHandoffProbe.Rr[i] !=
            SAL_RR_VALUE(SAL_RR_FIRST_RID + i)) {
            return 0;
        }
    }
    for (i = 0; i < 16; i++) {
        if (mSalHandoffProbe.Pkr[i] != 0) {
            return 0;
        }
    }
    return 1;
}

extern VOID fw_pal_halt_light(VOID);

UINT64 fw_read_ivr(void)
{
    UINT64 vector;

    __asm__ volatile ("mov %0 = cr.ivr;;\n\tsrlz.d;;"
                      : "=r"(vector) : : "memory");
    return vector & 0xffU;
}

void fw_write_eoi(void)
{
    __asm__ volatile ("mov cr.eoi = r0;;\n\tsrlz.d;;" : : : "memory");
}

static void fw_clear_tpr(void)
{
    __asm__ volatile ("mov cr.tpr = r0;;\n\tsrlz.d;;" : : : "memory");
}

static void fw_ap_rendezvous(void)
{
    /* The BSP publishes this registration before issuing the wake IPI. */
    volatile SAL_VECTOR_REGISTRATION *registration =
        &mSalVectors[SAL_VECTOR_OS_BOOT_RENDEZ];
    UINT64 descriptor[2] __attribute__((aligned(16)));
    UINT64 saved_psr;
    UINT64 saved_rsc;

    if (fw_read_ivr() != 0xff) {
        fw_write_eoi();
        return;
    }
    fw_write_eoi();

    __asm__ volatile ("mf;;" : : : "memory");
    if (!registration->Valid || registration->HandlerAddr1 == 0 ||
        !sal_vector_code_authentic(registration->HandlerAddr1,
                                   registration->HandlerLen1)) {
        return;
    }
    descriptor[0] = registration->HandlerAddr1;
    descriptor[1] = registration->Gp1;
    saved_psr = fw_read_psr();
    saved_rsc = fw_read_rsc();
    prepare_sal_loader_handoff();
    fw_platform_set_os_owned(1);
    fw_call_ap_rendezvous(descriptor, sal_loader_psr_low() & ~IA64_PSR_I,
                          saved_psr, saved_rsc);
    fw_platform_set_os_owned(0);
}

void firmware_ap_main(UINT64 ProcessorId, UINT64 ResetPalProc)
{
    /*
     * Check in first: the PAL calls below can end the processor's time
     * slice (the registration flushes translations), and the boot
     * processor is waiting.  Nothing else reads the check-in state.
     */
    if (ProcessorId < FW_MAX_CPUS) {
        __sync_fetch_and_or(&mProcessorIdsSeen, 1ULL << ProcessorId);
    }
    fw_platform_install_pal(1, ResetPalProc);
    fw_platform_register_processor(ResetPalProc);
    fw_platform_register_minstate(0);
    fw_platform_register_pmi();
    fw_ap_rendezvous();
    for (;;) {
        /* TPR is scratch on return from OS_BOOT_RENDEZ. */
        fw_clear_tpr();
        fw_pal_halt_light();
        fw_ap_rendezvous();
    }
}

BOOLEAN fw_data_translation_enabled(void)
{
    UINT64 psr = fw_read_psr();

    return (psr & IA64_PSR_DT) != 0;
}


void fw_platform_decode_topology(void)
{
    fw_platform_rendezvous_processors();
    fw_platform_decode_package_topology();
}

static FW_PLATFORM_HANDOFF mPlatformHandoff = {
    .MemDesc = mMemoryMap,
    .MemDescCount = &mMemoryMapEntries,
    .MapKey = &mMapKey,
    .DecodeTopology = fw_platform_decode_topology,
    .InitMemoryMap = efi_init_memory_map,
    .InitPlatformTables = efi_init_platform_tables,
    .SalProcFunctionEntry = fw_sal_proc_function_entry,
};

const FW_PLATFORM_HANDOFF *fw_platform(void)
{
    return &mPlatformHandoff;
}

void fw_platform_publish_tables(VOID *SalSystemTable, VOID *AcpiRsdp)
{
    mPlatformHandoff.SalSystemTable = SalSystemTable;
    mPlatformHandoff.AcpiRsdp = AcpiRsdp;
}
