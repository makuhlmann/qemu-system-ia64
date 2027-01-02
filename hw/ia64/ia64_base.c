/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 machine, the abstract base ("ia64-base") of the two boards.
 *
 * Provides RAM, the CPUs, the memory-mapped serial console, firmware
 * loading via -bios, the primary PCI host bridge, SCSI and AHCI storage
 * controllers, an Ethernet controller, OHCI/UHCI USB, local SAPIC/I/O SAPIC
 * wiring, and ACPI fixed power-management registers.  What differs between
 * the boards -- the core chipset and its further PCI roots, the south
 * bridge, INTx wiring, device seats -- comes from the concrete class
 * (sdv.c for "460gx", longspeak.c for "zx1"; see ia64_vpc_internal.h).
 */

#include "qemu/osdep.h"

#include CONFIG_DEVICES

#include "qemu/units.h"
#include "qemu/cutils.h"
#include "qemu/datadir.h"
#include "qemu/error-report.h"
#include "qemu/log.h"
#include "qemu/timer.h"
#include "qapi/visitor.h"
#include "hw/core/boards.h"
#include "hw/core/cpu.h"
#include "hw/core/qdev-properties.h"
#include "hw/char/serial-mm.h"
#include "hw/display/bochs-vbe.h"
#include "hw/display/edid.h"
#include "hw/display/vga.h"
#include "hw/display/vga_regs.h"
#include "hw/core/loader.h"
#include "hw/core/nmi.h"
#include "trace.h"
#include "hw/core/sysbus.h"
#include "hw/block/flash.h"
#include "system/block-backend.h"
#include "block/block.h"
#include "qobject/qdict.h"
#include "qobject/qlist.h"
#include "hw/ide/ahci-pci.h"
#include "hw/ide/ide-dev.h"
#include "hw/ide/pci.h"
#include "hw/input/i8042.h"
#include "hw/isa/smsc_lpc47b27x.h"
#include "hw/southbridge/intel_82468gx.h"
#include "hw/ia64/ia64_460gx_identity.h"
#include "ia64_vpc_internal.h"
#include "longspeak_pdh.h"
#include "hw/acpi/acpi.h"
#ifdef CONFIG_IA64_VPC_STORAGE
#include "hw/scsi/isp12160.h"
#include "hw/scsi/scsi.h"
#endif
#ifdef CONFIG_IA64_VPC_AUDIO
#include "hw/audio/cs4281.h"
#endif
#include "hw/pci/pci.h"
#include "hw/pci/pci_bus.h"
#include "hw/pci/pci_device.h"
#include "hw/pci/pci_host.h"
#include "net/net.h"
#include "hw/isa/isa.h"
#include "hw/rtc/mc146818rtc.h"
#include "hw/intc/i8259.h"
#include "hw/timer/i8254.h"
#include "hw/usb/usb.h"
#include "hw/ia64/ia64_pci.h"
#include "hw/ia64/ia64_iosapic.h"
#include "hw/ia64/ia64_agp.h"
#include "hw/ia64/ia64_sba.h"
#include "hw/ia64/ia64_lba.h"
#include "hw/ia64/ia64_mercury.h"
#include "hw/ia64/ia64_expander.h"
#include "hw/i2c/i2c.h"
#include "hw/ia64/ia64_i2000_hwmon.h"
#include "hw/core/or-irq.h"
#include "migration/vmstate.h"
#include "system/address-spaces.h"
#include "system/physmem.h"
#include "system/rtc.h"
#include "system/runstate.h"
#include "system/system.h"
#include "system/reset.h"
#include "target/ia64/cpu-qom.h"
#include "target/ia64/cpu.h"

/*
 * Firmware image loaded when no -bios is given.  It is installed beside the
 * binary (share/), so an unpacked package runs without naming it every time.
 */
#define IA64_VPC_DEFAULT_FIRMWARE "ia64-firmware.bin"
/*
 * The firmware address space, RTC/watchdog/NVRAM devices, IVT, IOSAPIC,
 * local SAPIC and ACPI PM block addresses are shared with the firmware via
 * hw/ia64/ia64_vpc_abi.h.
 */
#define IA64_FIRMWARE_ADDRESS_SPACE_BASE IA64_FW_ADDRESS_SPACE_BASE
#define IA64_FIRMWARE_ADDRESS_SPACE_SIZE IA64_FW_ADDRESS_SPACE_SIZE

/*
 * Real-firmware (realfw) mode: a vendor flash image mapped so that it ends
 * exactly at 4 GiB, with the architected reset pointer block in its last
 * 48 bytes (SAL sec 2.5): 4 GiB-48 = PAL_A FIT entry, -32 = FIT pointer,
 * -24 = SALE_ENTRY pointer.
 */
#define IA64_REALFW_WINDOW_END    IA64_U64(0x0000000100000000)
#define IA64_REALFW_MAX_SIZE      IA64_U64(0x0000000000800000)
/*
 * The PAL emulation ROM: the PAL procedure entry handed to SAL in GR34/GR36
 * (and recognized via env->pal.pal_proc_reset_addr) is its first 32 bytes.
 */
#define IA64_PAL_ROM_BASE         IA64_U64(0x00000000ff100000)
#define IA64_PAL_ROM_SIZE         0x1000
/* PAL_RESET's return address for SAL's RECOVERY_CHECK call, in that ROM. */
#define IA64_PAL_RESET_RETURN     (IA64_PAL_ROM_BASE + 0x20)
/* PALE_PMI's return address SAL gets in BR0, in that ROM. */
#define IA64_PAL_PMI_RETURN       (IA64_PAL_ROM_BASE + 0x40)
/*
 * The reset IVT: a 32 KiB-aligned interruption vector table whose every
 * bundle is a branch-to-self, pointed to by cr.iva in the SALE_ENTRY entry
 * state.  Real PAL provides an IVT before entering SAL (SDM 11.2.2); the
 * machine plays PAL, so without this any firmware fault would vector to
 * physical 0 (no handler) and, under the bare-loader ic=0/iva=0 rule,
 * storm.  With it, a fatal fault instead freezes at the IVT base + vector
 * with all GRs, the RSE frame, ISR and IIPA preserved - the fault class is
 * the offset from the IVT base, and the interrupted state is inspectable
 * via the monitor.
 */
#define IA64_PAL_RESET_IVT_BASE   IA64_U64(0x00000000ff300000)
#define IA64_PAL_RESET_IVT_SIZE   0x8000
#define IA64_REALFW_PTR_FIT       (IA64_REALFW_WINDOW_END - 32)
#define IA64_REALFW_PTR_SALE      (IA64_REALFW_WINDOW_END - 24)
/* Bit 63 in firmware pointers is the uncacheable-attribute flag, not
 * part of the physical address (SAL sec 2.5). */
#define IA64_REALFW_PTR_ADDR_MASK (~(IA64_U64(1) << 63))
/* FIT entry types: the OEM NVRAM block (SDV FIT, 1Eh) and an unused slot. */
#define IA64_FIT_TYPE_NVRAM       0x1e
#define IA64_FIT_TYPE_UNUSED      0x7f
#define IA64_HIGH_RAM_AFTER_FIRMWARE_BASE IA64_FW_ADDRESS_SPACE_END
/*
 * Where an INT 10h service looks for a memory BAR of the display that is not
 * decoded: 460gx's display window, which nothing else answers in.
 */
#define IA64_VGA_UNDECODED_BASE (IA64_PCI_MMIO_BASE + 0x02000000ULL)
#define IA64_NV_VENDOR_ID       0x10deU
#define IA64_NV_PCRTC_START     0x00600800U
#define IA64_NV_VPLL            0x00680508U
#define IA64_NV_PLL_SELECT      0x0068050cU
#define IA64_NV_PLL_SELECT_VPLL   0x00000200U
#define IA64_NV_PLL_SELECT_RATIO2 0x10000000U
#define IA64_NV_GENERAL_CONTROL 0x00680600U
#define IA64_VGA_LEGACY_BASE   0x000a0000U
#define IA64_VGA_LEGACY_SIZE   0x00020000U
#ifdef CONFIG_IA64_VPC_GRAPHICS
#define IA64_INT10_ROM_BASE     0x000c0000U
/*
 * At least 2 KB: the XP inbox Rage 128 miniport validates the option ROM's
 * size byte and rejects images smaller than 4 x 512 bytes
 * (.GetVgaEnabledRomImage compares size_byte << 9 against 2048 and logs
 * event 0xC1010002 UniqueId 26 on failure).
 */
#define IA64_INT10_ROM_SIZE     0x00000800U
/*
 * PCIR sits above the ATI data blocks.  A real Rage 128 Pro BIOS keeps it
 * at 16Ch, well clear of both the ATI ROM signature at 30h and the legacy
 * ATI BIOS pointer at 48h (verified against three retail Rage 128 Pro
 * dumps).  At 20h its 18h-byte data structure would straddle 30h.
 */
#define IA64_INT10_ROM_PCIR_OFFSET    0x0060U
#define IA64_INT10_ROM_ATI_SIG_OFFSET 0x0030U
#define IA64_INT10_ROM_ATI_HEADER_OFFSET 0x0080U
#define IA64_INT10_ROM_ATI_PLL_OFFSET 0x00c0U
#define IA64_INT10_ROM_HANDLER_OFFSET 0x0100U
#define IA64_INT10_ROM_OEM_OFFSET     0x0180U
#define IA64_INT10_ROM_VENDOR_OFFSET  0x0190U
#define IA64_INT10_ROM_PRODUCT_OFFSET 0x01a0U
#define IA64_INT10_ROM_REVISION_OFFSET 0x01c0U
#define IA64_INT10_ROM_MODES_OFFSET   0x01d0U
/*
 * The RV100's BIOS header and tables, after the mode list.  ati2mtag maps
 * C0000h with a length of 800h (GetVgaEnabledResources) and follows 48h
 * through that mapping, so they stay below 800h.
 */
#define IA64_INT10_ROM_RADEON_OFFSET  0x0400U
#define IA64_INT10_VECTOR_ADDR  (0x10U * 4U)
#define IA64_INT10_IO_BASE      0x000001e0U
#define IA64_INT10_IO_SIZE      0x00000010U
#define IA64_INT10_TRIGGER      0x4941U
#define IA64_VBE2_SIGNATURE     0x32454256U
#define IA64_VBE_IO_INDEX       0x01ceU
#define IA64_VBE_IO_DATA        0x01d0U
#define IA64_VGA_PLANAR_MEMORY_SIZE (256 * KiB)
#define IA64_BDA_VIDEO_MODE      0x00000449U
#define IA64_BDA_VIDEO_COLUMNS   0x0000044aU
#define IA64_BDA_VIDEO_PAGE_SIZE 0x0000044cU
#define IA64_BDA_VIDEO_PAGE_START 0x0000044eU
#define IA64_BDA_CURSOR_POSITIONS 0x00000450U
#define IA64_BDA_CURSOR_TYPE     0x00000460U
#define IA64_BDA_VIDEO_PAGE      0x00000462U
#define IA64_BDA_CRTC_ADDRESS    0x00000463U
#define IA64_BDA_VIDEO_ROWS      0x00000484U
#define IA64_BDA_CHARACTER_HEIGHT 0x00000485U
#define IA64_BDA_VIDEO_CONTROL   0x00000487U
#define IA64_BDA_VIDEO_SWITCHES  0x00000488U
#define IA64_ATI_VENDOR_ID        0x1002U
#define IA64_ATI_RAGE128_PF_ID    0x5046U
#define IA64_ATI_RAGE128_RF_ID    0x5246U
#define IA64_ATI_RAGE128_RE_ID    0x5245U
#define IA64_ATI_RV100_ID         0x5159U
#define IA64_ATI_RAGE_XL_ID       0x4752U
#define IA64_ATI_PLL_XCLK         12000U
#define IA64_ATI_PLL_REFERENCE_FREQ 2950U
#define IA64_ATI_PLL_REFERENCE_DIV  65U
#define IA64_ATI_PLL_MIN_FREQ     12500U
#define IA64_ATI_PLL_MAX_FREQ     40000U
/* The GL's PLLs reach 250 MHz (GCS-C04100 §4.7). */
#define IA64_ATI_GL_PLL_MAX_FREQ  25000U
/*
 * The MP card's RV100 (rx2600 run 4): its BIOS PLL block, as XFree86 4.3
 * printed it (RADEONGetPLLParameters, radeon_driver.c:1831-1840): reference
 * 27.00 MHz, divider 60, PLL range 120-350 MHz.  The engine and memory
 * clocks were not logged; 166 MHz is radeonfb's no-BIOS default for this
 * family (radeon_base.c, radeon_get_pllinfo, the case that holds the QY),
 * provisional.
 */
#define IA64_RV100_PLL_REFERENCE_FREQ 2700U
#define IA64_RV100_PLL_REFERENCE_DIV  60U
#define IA64_RV100_PLL_MIN_FREQ       12000U
#define IA64_RV100_PLL_MAX_FREQ       35000U
#define IA64_RV100_XCLK               16600U
/*
 * The engine and memory PLLs' reference divider: the one in the RV100's
 * POST state (M_SPLL_REF_FB_DIV, ati.c ati_vga_reset_hold), which gives
 * 166 MHz with feedback 166 and post /2.  Provisional, as the clock.
 */
#define IA64_RV100_SPLL_REFERENCE_DIV 27U
#endif
#define IA64_PIB_IPI_LIMIT          0x00100000ULL
#define IA64_PIB_INTA_OFFSET        0x001e0000ULL
#define IA64_PIB_XTP_OFFSET         0x001e0008ULL
/* Graphics (Rage 128) lands here: slots 0-4 are reserved/built-in, VGA next. */
/*
 * The i2000 carries its 82559 Ethernet at 00:05.0, the slot the graphics
 * adapter used to occupy before it moved to the GXB root.  zx1 keeps the
 * adapter where it was.
 */

#ifdef CONFIG_IA64_VPC_GRAPHICS

typedef struct IA64VbeMode {
    uint16_t number;
    uint16_t width;
    uint16_t height;
    uint8_t bpp;
} IA64VbeMode;

typedef struct IA64VgaLegacyMode {
    uint8_t number;
    uint8_t columns;
    uint8_t rows;
    uint8_t character_height;
    uint16_t page_size;
    uint8_t misc;
    const uint8_t *sequencer;
    const uint8_t *crtc;
    const uint8_t *attribute;
    const uint8_t *graphics;
} IA64VgaLegacyMode;

#define IA64_VGA_MODE_800X600X4     0x6a
#define IA64_VBE_MODE_800X600X4     0x102

static const IA64VbeMode ia64_vbe_modes[] = {
    { 0x100,  640,  400,  8 },
    { 0x101,  640,  480,  8 },
    { IA64_VBE_MODE_800X600X4, 800, 600, 4 },
    { 0x103,  800,  600,  8 },
    { 0x105, 1024,  768,  8 },
    { 0x107, 1280, 1024,  8 },
    { 0x110,  640,  480, 15 },
    { 0x111,  640,  480, 16 },
    { 0x112,  640,  480, 24 },
    { 0x113,  800,  600, 15 },
    { 0x114,  800,  600, 16 },
    { 0x115,  800,  600, 24 },
    { 0x116, 1024,  768, 15 },
    { 0x117, 1024,  768, 16 },
    { 0x118, 1024,  768, 24 },
    { 0x119, 1280, 1024, 15 },
    { 0x11a, 1280, 1024, 16 },
    { 0x11b, 1280, 1024, 24 },
    { 0x141,  640,  400, 32 },
    { 0x142,  640,  480, 32 },
    { 0x143,  800,  600, 32 },
    { 0x144, 1024,  768, 32 },
    { 0x145, 1280, 1024, 32 },
};

/* Standard VGA BIOS mode 12h: 640x480, 16-color planar graphics. */
static const uint8_t ia64_vga_mode_12_sequencer[] = {
    0x01, 0x0f, 0x00, 0x06,
};

static const uint8_t ia64_vga_mode_12_crtc[] = {
    0x5f, 0x4f, 0x50, 0x82, 0x54, 0x80, 0x0b, 0x3e,
    0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xea, 0x8c, 0xdf, 0x28, 0x00, 0xe7, 0x04, 0xe3,
    0xff,
};

/*
 * Mode 6Ah, VBE mode 102h: 800x600 in 16 colours.  The timing is the one of
 * VESA's 800x600 at 60 Hz: 1056 x 628 dots in all, sync at 840 and 601.
 */
static const uint8_t ia64_vga_mode_6a_crtc[] = {
    0x7f, 0x63, 0x64, 0x83, 0x69, 0x19, 0x72, 0xf0,
    0x00, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x59, 0x8d, 0x57, 0x32, 0x00, 0x58, 0x73, 0xe3,
    0xff,
};

static const uint8_t ia64_vga_mode_12_attribute[] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07,
    0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
    0x01, 0x00, 0x0f, 0x00, 0x00,
};

static const uint8_t ia64_vga_mode_12_graphics[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0f,
    0xff,
};

static const IA64VgaLegacyMode ia64_vga_legacy_modes[] = {
    {
        .number = 0x12,
        .columns = 80,
        .rows = 30,
        .character_height = 16,
        .page_size = 0xa000,
        .misc = 0xe3,
        .sequencer = ia64_vga_mode_12_sequencer,
        .crtc = ia64_vga_mode_12_crtc,
        .attribute = ia64_vga_mode_12_attribute,
        .graphics = ia64_vga_mode_12_graphics,
    },
    {
        .number = IA64_VGA_MODE_800X600X4,
        .columns = 100,
        .rows = 37,
        .character_height = 16,
        .page_size = 100 * 600,
        .misc = 0x2f,
        .sequencer = ia64_vga_mode_12_sequencer,
        .crtc = ia64_vga_mode_6a_crtc,
        .attribute = ia64_vga_mode_12_attribute,
        .graphics = ia64_vga_mode_12_graphics,
    },
};

static const char ia64_vbe_oem[] = "QEMU IA64 VBE";
static const char ia64_vbe_vendor[] = "QEMU";
static const char ia64_vbe_product[] = "IA64 VGA VBE bridge";
static const char ia64_vbe_revision[] = "1.0";

/*
 * The real-mode INT 10h entry marshals the registers through the private
 * I/O window above.  Keeping the executable stub small is intentional: the
 * VBE implementation remains normal, testable C code, and the stub also
 * works when the guest uses a software x86 BIOS emulator instead of native
 * IA-32 execution.  The bytes below are 16-bit code equivalent to:
 *
 *     push bp                 ; save registers not returned by VBE
 *     mov  bp, sp
 *     push ax
 *     push dx
 *     mov  dx, 1e0h
 *     out  dx, ax
 *     add  dx, 2
 *     mov  ax, bx
 *     out  dx, ax
 *     add  dx, 2
 *     mov  ax, cx
 *     out  dx, ax
 *     add  dx, 2
 *     mov  ax, [bp-4]
 *     out  dx, ax
 *     add  dx, 2
 *     mov  ax, di
 *     out  dx, ax
 *     add  dx, 2
 *     mov  ax, es
 *     out  dx, ax
 *     add  dx, 2
 *     in   ax, dx             ; the words that the request takes: the VBE2
 *     mov  cx, ax             ; input signature, a palette or a saved state
 *     jcxz execute
 *     push si
 *     mov  dl, 0e8h           ; their offset in es:di, or bx for 4F04h, 1Ch
 *     in   ax, dx
 *     xchg si, ax
 *     mov  dl, 0eeh
 *     cld
 * request_loop:
 *     es lodsw
 *     out  dx, ax
 *     loop request_loop
 *     pop  si
 *     mov  dl, 0ech
 * execute:
 *     mov  ax, 4941h
 *     out  dx, ax             ; execute the request at 1ech
 *     in   ax, dx
 *     mov  cx, ax
 *     jcxz response_done
 *     push di                 ; deliver the response to the RESULT es:di.  For
 *     mov  dx, 1e8h           ; VBE that is the request es:di (unchanged), but
 *     in   ax, dx             ; es:bx for 4F04h, 1Ch; the ATI BIOS query sets it to
 *     mov  di, ax             ; the caller's dx:bx buffer instead.
 *     mov  dx, 1eah
 *     in   ax, dx
 *     mov  es, ax
 *     mov  dx, 1eeh
 *     cld
 * response_loop:
 *     in   ax, dx
 *     stosw
 *     loop response_loop
 *     pop  di
 * response_done:
 *     mov  dx, 1e0h
 *     in   ax, dx
 *     mov  [bp-2], ax
 *     add  dx, 2
 *     in   ax, dx
 *     mov  bx, ax
 *     add  dx, 2
 *     in   ax, dx
 *     mov  cx, ax
 *     add  dx, 2
 *     in   ax, dx
 *     mov  dx, ax
 *     mov  ax, [bp-2]
 *     mov  sp, bp
 *     pop  bp
 *     iret
 */
static const uint8_t ia64_int10_handler[] = {
    0x55, 0x89, 0xe5, 0x50, 0x52, 0xba, 0xe0, 0x01,
    0xef, 0x83, 0xc2, 0x02, 0x89, 0xd8, 0xef, 0x83,
    0xc2, 0x02, 0x89, 0xc8, 0xef, 0x83, 0xc2, 0x02,
    0x8b, 0x46, 0xfc, 0xef, 0x83, 0xc2, 0x02, 0x89,
    0xf8, 0xef, 0x83, 0xc2, 0x02, 0x8c, 0xc0, 0xef,
    0x83, 0xc2, 0x02, 0xed, 0x89, 0xc1, 0xe3, 0x10,
    0x56, 0xb2, 0xe8, 0xed, 0x96, 0xb2, 0xee, 0xfc,
    0x26, 0xad, 0xef, 0xe2, 0xfb, 0x5e, 0xb2, 0xec,
    0xb8, 0x41, 0x49, 0xef, 0xed, 0x89, 0xc1, 0xe3,
    0x16, 0x57, 0xba, 0xe8, 0x01, 0xed, 0x89, 0xc7,
    0xba, 0xea, 0x01, 0xed, 0x8e, 0xc0, 0xba, 0xee,
    0x01, 0xfc, 0xed, 0xab, 0xe2, 0xfc, 0x5f, 0xba,
    0xe0, 0x01, 0xed, 0x89, 0x46, 0xfe, 0x83, 0xc2,
    0x02, 0xed, 0x89, 0xc3, 0x83, 0xc2, 0x02, 0xed,
    0x89, 0xc1, 0x83, 0xc2, 0x02, 0xed, 0x89, 0xc2,
    0x8b, 0x46, 0xfe, 0x89, 0xec, 0x5d, 0xcf,
};

/* Option-ROM initialization entry: install C000:0100 as vector 10h. */
static const uint8_t ia64_int10_rom_init[] = {
    0x50, 0x1e, 0x31, 0xc0, 0x8e, 0xd8, 0xc7, 0x06,
    0x40, 0x00, 0x00, 0x01, 0xc7, 0x06, 0x42, 0x00,
    0x00, 0xc0, 0x1f, 0x58, 0xcb,
};
#endif


#ifdef CONFIG_IA64_VPC_GRAPHICS
static const IA64VbeMode *ia64_vbe_find_mode(uint16_t number)
{
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(ia64_vbe_modes); i++) {
        if (ia64_vbe_modes[i].number == number) {
            return &ia64_vbe_modes[i];
        }
    }
    return NULL;
}

static const IA64VgaLegacyMode *ia64_vga_find_legacy_mode(uint8_t number)
{
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(ia64_vga_legacy_modes); i++) {
        if (ia64_vga_legacy_modes[i].number == number) {
            return &ia64_vga_legacy_modes[i];
        }
    }
    return NULL;
}

static void ia64_vbe_write(uint16_t index, uint16_t value)
{
    address_space_stw_le(&address_space_memory,
                         IA64_PCI_IO_BASE + IA64_VBE_IO_INDEX,
                         index, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stw_le(&address_space_memory,
                         IA64_PCI_IO_BASE + IA64_VBE_IO_DATA,
                         value, MEMTXATTRS_UNSPECIFIED, NULL);
}

static uint16_t ia64_vbe_read(uint16_t index)
{
    address_space_stw_le(&address_space_memory,
                         IA64_PCI_IO_BASE + IA64_VBE_IO_INDEX,
                         index, MEMTXATTRS_UNSPECIFIED, NULL);
    return address_space_lduw_le(&address_space_memory,
                                 IA64_PCI_IO_BASE + IA64_VBE_IO_DATA,
                                 MEMTXATTRS_UNSPECIFIED, NULL);
}

static uint32_t ia64_vbe_memory_size(void)
{
    return (uint32_t)ia64_vbe_read(VBE_DISPI_INDEX_VIDEO_MEMORY_64K) *
           (64 * KiB);
}

static void ia64_vga_writeb(uint16_t port, uint8_t value)
{
    address_space_stb(&address_space_memory, IA64_PCI_IO_BASE + port,
                      value, MEMTXATTRS_UNSPECIFIED, NULL);
}

static uint8_t ia64_vga_readb(uint16_t port)
{
    return address_space_ldub(&address_space_memory,
                              IA64_PCI_IO_BASE + port,
                              MEMTXATTRS_UNSPECIFIED, NULL);
}

static void ia64_vga_indexed_write(uint16_t index_port,
                                   uint16_t data_port,
                                   uint8_t index, uint8_t value)
{
    ia64_vga_writeb(index_port, index);
    ia64_vga_writeb(data_port, value);
}

static void ia64_int10_update_legacy_bda(const IA64VgaLegacyMode *mode,
                                         bool no_clear)
{
    address_space_stb(&address_space_memory, IA64_BDA_VIDEO_MODE,
                      mode->number, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stw_le(&address_space_memory, IA64_BDA_VIDEO_COLUMNS,
                         mode->columns, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stw_le(&address_space_memory, IA64_BDA_VIDEO_PAGE_SIZE,
                         mode->page_size, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stw_le(&address_space_memory, IA64_BDA_VIDEO_PAGE_START,
                         0, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_set(&address_space_memory, IA64_BDA_CURSOR_POSITIONS,
                      0, 16, MEMTXATTRS_UNSPECIFIED);
    address_space_stw_le(&address_space_memory, IA64_BDA_CURSOR_TYPE,
                         0, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stb(&address_space_memory, IA64_BDA_VIDEO_PAGE,
                      0, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stw_le(&address_space_memory, IA64_BDA_CRTC_ADDRESS,
                         VGA_CRT_IC, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stb(&address_space_memory, IA64_BDA_VIDEO_ROWS,
                      mode->rows - 1, MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stw_le(&address_space_memory, IA64_BDA_CHARACTER_HEIGHT,
                         mode->character_height,
                         MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stb(&address_space_memory, IA64_BDA_VIDEO_CONTROL,
                      0x60 | (no_clear ? 0x80 : 0),
                      MEMTXATTRS_UNSPECIFIED, NULL);
    address_space_stb(&address_space_memory, IA64_BDA_VIDEO_SWITCHES,
                      0xf9, MEMTXATTRS_UNSPECIFIED, NULL);
}

static void ia64_vga_load_ega_palette(void)
{
    unsigned int color;

    ia64_vga_writeb(VGA_PEL_MSK, 0xff);
    ia64_vga_writeb(VGA_PEL_IW, 0);
    for (color = 0; color < 64; color++) {
        uint8_t red = (color & 0x04 ? 0x2a : 0) |
                      (color & 0x20 ? 0x15 : 0);
        uint8_t green = (color & 0x02 ? 0x2a : 0) |
                        (color & 0x10 ? 0x15 : 0);
        uint8_t blue = (color & 0x01 ? 0x2a : 0) |
                       (color & 0x08 ? 0x15 : 0);

        ia64_vga_writeb(VGA_PEL_D, red);
        ia64_vga_writeb(VGA_PEL_D, green);
        ia64_vga_writeb(VGA_PEL_D, blue);
    }
}

/*
 * The identity, for the cards whose DAC sends the direct colours of their own
 * modes through the palette; the DAC has 8 bits.
 */
static void ia64_vga_load_linear_palette(void)
{
    ia64_vga_writeb(VGA_PEL_IW, 0);
    for (unsigned i = 0; i < 256 * 3; i++) {
        ia64_vga_writeb(VGA_PEL_D, i / 3);
    }
}

static void ia64_rv100_set_mode(IA64VpcMachineState *s,
                                const IA64VbeMode *mode);
static void ia64_ati_leave_ext(IA64VpcMachineState *s);
static void ia64_int10_set_vga_clocks(IA64VpcMachineState *s, bool svga);

/*
 * Where one of the display's memory BARs decodes now, as a video BIOS reads
 * it from configuration space.
 */
static hwaddr ia64_vga_bar(PCIDevice *dev, int bar)
{
    uint32_t value;

    if (dev == NULL ||
        !(pci_get_word(dev->config + PCI_COMMAND) & PCI_COMMAND_MEMORY)) {
        return IA64_VGA_UNDECODED_BASE;
    }
    value = pci_get_long(dev->config + PCI_BASE_ADDRESS_0 + bar * 4);
    if ((value & PCI_BASE_ADDRESS_SPACE_IO) ||
        (value & PCI_BASE_ADDRESS_MEM_MASK) == 0) {
        return IA64_VGA_UNDECODED_BASE;
    }
    return value & PCI_BASE_ADDRESS_MEM_MASK;
}

static bool ia64_int10_is_nv(IA64VpcMachineState *s)
{
    return s->vga_dev != NULL &&
           pci_get_word(s->vga_dev->config + PCI_VENDOR_ID) ==
           IA64_NV_VENDOR_ID;
}

/* The frame buffer: BAR1 on the Quadro2, BAR0 on the others. */
static hwaddr ia64_int10_fb_base(IA64VpcMachineState *s)
{
    return ia64_vga_bar(s->vga_dev, ia64_int10_is_nv(s) ? 1 : 0);
}

static uint32_t ia64_nv15_read(IA64VpcMachineState *s, unsigned reg)
{
    return address_space_ldl_le(&address_space_memory,
                                ia64_vga_bar(s->vga_dev, 0) + reg,
                                MEMTXATTRS_UNSPECIFIED, NULL);
}

static void ia64_nv15_write(IA64VpcMachineState *s, unsigned reg,
                            uint32_t value)
{
    address_space_stl_le(&address_space_memory,
                         ia64_vga_bar(s->vga_dev, 0) + reg, value,
                         MEMTXATTRS_UNSPECIFIED, NULL);
}

static const uint8_t ia64_nv15_ext[] = { 0x28, 0x19, 0x25, 0x2d, 0x41, 0x42 };

/*
 * The Quadro2 shows its extended display while CR28 is not zero.  CR1F = 57h
 * unlocks the extended CRTC registers, which each mode set clears, as
 * nv_reset_ext() in roms/seabios/vgasrc/nvext.c does.
 */
static void ia64_nv15_leave_ext(IA64VpcMachineState *s)
{
    size_t i;

    if (!ia64_int10_is_nv(s)) {
        return;
    }
    ia64_vga_indexed_write(VGA_CRT_IC, VGA_CRT_DC, 0x1f, 0x57);
    for (i = 0; i < G_N_ELEMENTS(ia64_nv15_ext); i++) {
        ia64_vga_indexed_write(VGA_CRT_IC, VGA_CRT_DC, ia64_nv15_ext[i], 0);
    }
    ia64_nv15_write(s, IA64_NV_PCRTC_START, 0);
}

static void ia64_int10_program_legacy_mode(IA64VpcMachineState *s,
                                            const IA64VgaLegacyMode *mode,
                                            bool no_clear)
{
    size_t i;

    /*
     * A legacy VGA caller uses the planar A0000h aperture.  Disable the
     * synthetic VBE layout before programming standard VGA registers so a
     * previous packed-pixel framebuffer cannot reinterpret those writes.
     */
    ia64_vbe_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED);
    ia64_ati_leave_ext(s);
    ia64_nv15_leave_ext(s);
    ia64_int10_set_vga_clocks(s, mode->number == IA64_VGA_MODE_800X600X4);
    ia64_vga_indexed_write(VGA_SEQ_I, VGA_SEQ_D, VGA_SEQ_RESET, 0x01);
    for (i = 0; i < VGA_SEQ_C - 1; i++) {
        ia64_vga_indexed_write(VGA_SEQ_I, VGA_SEQ_D, i + 1,
                               mode->sequencer[i]);
    }
    ia64_vga_writeb(VGA_MIS_W, mode->misc);
    ia64_vga_indexed_write(VGA_GFX_I, VGA_GFX_D, VGA_GFX_MISC,
                           mode->graphics[VGA_GFX_MISC]);
    ia64_vga_indexed_write(VGA_SEQ_I, VGA_SEQ_D, VGA_SEQ_RESET, 0x03);
    for (i = 0; i < VGA_GFX_C; i++) {
        ia64_vga_indexed_write(VGA_GFX_I, VGA_GFX_D, i,
                               mode->graphics[i]);
    }

    ia64_vga_indexed_write(VGA_CRT_IC, VGA_CRT_DC,
                           VGA_CRTC_V_SYNC_END, 0);
    for (i = 0; i < VGA_CRT_C; i++) {
        ia64_vga_indexed_write(VGA_CRT_IC, VGA_CRT_DC, i,
                               mode->crtc[i]);
    }
    for (i = 0; i < VGA_ATT_C; i++) {
        (void)ia64_vga_readb(VGA_IS1_RC);
        ia64_vga_writeb(VGA_ATT_W, i);
        ia64_vga_writeb(VGA_ATT_W, mode->attribute[i]);
    }
    ia64_vga_load_ega_palette();

    if (!no_clear) {
        address_space_set(&address_space_memory, ia64_int10_fb_base(s),
                          0, IA64_VGA_PLANAR_MEMORY_SIZE,
                          MEMTXATTRS_UNSPECIFIED);
    }
    (void)ia64_vga_readb(VGA_IS1_RC);
    ia64_vga_writeb(VGA_ATT_W, VGA_AR_ENABLE_DISPLAY);

    s->int10_legacy_mode = mode->number;
    s->int10_legacy_columns = mode->columns;
    ia64_int10_update_legacy_bda(mode, no_clear);
}

static bool ia64_int10_set_legacy_mode(IA64VpcMachineState *s,
                                       uint8_t request)
{
    uint8_t number = request & 0x7f;
    bool no_clear = request & 0x80;
    const IA64VgaLegacyMode *mode;

    if (number == 3) {
        ia64_vbe_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED);
        ia64_ati_leave_ext(s);
        ia64_nv15_leave_ext(s);
        ia64_int10_set_vga_clocks(s, false);
        ia64_vga_load_ega_palette();
        s->int10_legacy_mode = number;
        s->int10_legacy_columns = 80;
        return true;
    }

    mode = ia64_vga_find_legacy_mode(number);
    if (mode == NULL) {
        return false;
    }
    ia64_int10_program_legacy_mode(s, mode, no_clear);
    return true;
}

static uint32_t ia64_int10_rom_pointer(uint16_t offset)
{
    return ((IA64_INT10_ROM_BASE >> 4) << 16) | offset;
}

static void ia64_int10_response_clear(IA64VpcMachineState *s)
{
    memset(s->int10_response, 0, sizeof(s->int10_response));
    s->int10_response_length = 0;
    s->int10_response_offset = 0;
}

static void ia64_int10_response_size(IA64VpcMachineState *s, size_t size)
{
    g_assert(size <= sizeof(s->int10_response));
    g_assert((size & 1) == 0);
    memset(s->int10_response, 0, size);
    s->int10_response_length = size;
    s->int10_response_offset = 0;
}

static void ia64_int10_vbe_success(IA64VpcMachineState *s)
{
    s->int10_result.ax = 0x004f;
}

static void ia64_int10_vbe_failure(IA64VpcMachineState *s)
{
    s->int10_result.ax = 0x014f;
}

static void ia64_int10_vbe_unsupported(IA64VpcMachineState *s)
{
    s->int10_result.ax = 0x024f;
}

static void ia64_int10_controller_info(IA64VpcMachineState *s)
{
    size_t response_size;
    uint8_t *info;

    response_size = s->int10_input_signature == IA64_VBE2_SIGNATURE ?
                    512 : 256;
    ia64_int10_response_size(s, response_size);
    info = s->int10_response;
    memcpy(info, "VESA", 4);
    stw_le_p(info + 4, 0x0300);
    stl_le_p(info + 6,
             ia64_int10_rom_pointer(IA64_INT10_ROM_OEM_OFFSET));
    stl_le_p(info + 10, 0);
    stl_le_p(info + 14,
             ia64_int10_rom_pointer(IA64_INT10_ROM_MODES_OFFSET));
    stw_le_p(info + 18,
             ia64_vbe_read(VBE_DISPI_INDEX_VIDEO_MEMORY_64K));
    stw_le_p(info + 20, 0x0100);
    stl_le_p(info + 22,
             ia64_int10_rom_pointer(IA64_INT10_ROM_VENDOR_OFFSET));
    stl_le_p(info + 26,
             ia64_int10_rom_pointer(IA64_INT10_ROM_PRODUCT_OFFSET));
    stl_le_p(info + 30,
             ia64_int10_rom_pointer(IA64_INT10_ROM_REVISION_OFFSET));
    ia64_int10_vbe_success(s);
}

static void ia64_int10_mode_info(IA64VpcMachineState *s)
{
    const IA64VbeMode *mode =
        ia64_vbe_find_mode(s->int10_request.cx & 0x01ff);
    uint32_t pitch;
    uint32_t image_size;
    uint32_t memory_size;
    uint32_t pages;
    uint8_t *info;

    if (mode == NULL) {
        ia64_int10_vbe_failure(s);
        return;
    }

    ia64_int10_response_size(s, 256);
    info = s->int10_response;
    /* The bytes of a line in each of the four planes, or of packed pixels. */
    pitch = mode->bpp == 4 ? mode->width / 8 :
                             mode->width * DIV_ROUND_UP(mode->bpp, 8);
    image_size = pitch * mode->height;
    memory_size = mode->bpp == 4 ? IA64_VGA_PLANAR_MEMORY_SIZE / 4 :
                                   ia64_vbe_memory_size();
    if (image_size > memory_size) {
        ia64_int10_response_clear(s);
        ia64_int10_vbe_failure(s);
        return;
    }
    pages = memory_size /
            ((image_size + 64 * KiB - 1) & ~((64 * KiB) - 1));
    pages = CLAMP(pages, 1, 256) - 1;

    stw_le_p(info + 0, 0x00bb);
    info[2] = 0x07;
    info[3] = 0;
    stw_le_p(info + 4, 64);
    stw_le_p(info + 6, 64);
    stw_le_p(info + 8, 0xa000);
    stw_le_p(info + 10, 0);
    stl_le_p(info + 12, 0);
    stw_le_p(info + 16, pitch);
    stw_le_p(info + 18, mode->width);
    stw_le_p(info + 20, mode->height);
    info[22] = 8;
    info[23] = 16;
    info[24] = 1;
    info[25] = mode->bpp;
    info[26] = 1;
    info[27] = mode->bpp == 8 ? 4 : 6; /* packed pixel, direct colour */
    info[28] = 64;
    info[29] = pages;
    info[30] = 1;

    /* Size and position of red, green, blue and the reserved bits. */
    switch (mode->bpp) {
    case 15:
        memcpy(info + 31, (const uint8_t[]) { 5, 10, 5, 5, 5, 0, 1, 15 }, 8);
        info[39] = 2;
        break;
    case 16:
        memcpy(info + 31, (const uint8_t[]) { 5, 11, 6, 5, 5, 0, 0, 0 }, 8);
        break;
    case 24:
        memcpy(info + 31, (const uint8_t[]) { 8, 16, 8, 8, 8, 0, 0, 0 }, 8);
        break;
    case 32:
        memcpy(info + 31, (const uint8_t[]) { 8, 16, 8, 8, 8, 0, 8, 24 }, 8);
        info[39] = 2;
        break;
    default:
        break;
    }
    if (mode->bpp == 4) {
        stw_le_p(info + 0, 0x001b);             /* no linear frame buffer */
        info[24] = 4;
        info[27] = 3;                           /* planar */
        info[52] = pages;
        info[53] = pages;
        stw_le_p(info + 50, pitch);
        ia64_int10_vbe_success(s);
        return;
    }
    stl_le_p(info + 40, ia64_int10_fb_base(s));
    stw_le_p(info + 50, pitch);
    info[52] = pages;
    info[53] = pages;
    memcpy(info + 54, info + 31, 8);
    ia64_int10_vbe_success(s);
}

static const IA64VbeMode *ia64_int10_current_mode(IA64VpcMachineState *s,
                                                   uint16_t *number)
{
    const IA64VbeMode *mode = NULL;
    uint16_t enable = ia64_vbe_read(VBE_DISPI_INDEX_ENABLE);
    uint16_t width;
    uint16_t height;
    uint16_t bpp;
    size_t i;

    if (!(enable & VBE_DISPI_ENABLED)) {
        *number = s->int10_legacy_mode == IA64_VGA_MODE_800X600X4 ?
                  IA64_VBE_MODE_800X600X4 : s->int10_legacy_mode;
        return NULL;
    }
    width = ia64_vbe_read(VBE_DISPI_INDEX_XRES);
    height = ia64_vbe_read(VBE_DISPI_INDEX_YRES);
    bpp = ia64_vbe_read(VBE_DISPI_INDEX_BPP);
    for (i = 0; i < G_N_ELEMENTS(ia64_vbe_modes); i++) {
        if (ia64_vbe_modes[i].width == width &&
            ia64_vbe_modes[i].height == height &&
            ia64_vbe_modes[i].bpp == bpp) {
            mode = &ia64_vbe_modes[i];
            break;
        }
    }
    *number = mode ? mode->number : 3;
    if (mode && (enable & VBE_DISPI_LFB_ENABLED)) {
        *number |= 0x4000;
    }
    return mode;
}

static void ia64_int10_set_mode(IA64VpcMachineState *s)
{
    uint16_t number = s->int10_request.bx & 0x01ff;
    const IA64VbeMode *mode = ia64_vbe_find_mode(number);
    uint32_t image_size;
    uint16_t enable;

    /* The VGA modes too: a caller gives back the number that 4F03h told. */
    if (number < 0x80 && !(s->int10_request.bx & 0x4000) &&
        ia64_int10_set_legacy_mode(s, number |
                                      (s->int10_request.bx >> 8 & 0x80))) {
        ia64_int10_vbe_success(s);
        return;
    }
    if (mode == NULL) {
        ia64_int10_vbe_failure(s);
        return;
    }
    if (mode->bpp == 4) {
        if (s->int10_request.bx & 0x4000) {
            ia64_int10_vbe_failure(s);
            return;
        }
        ia64_int10_set_legacy_mode(s, IA64_VGA_MODE_800X600X4 |
                                      (s->int10_request.bx >> 8 & 0x80));
        ia64_int10_vbe_success(s);
        return;
    }
    image_size = mode->width * mode->height *
                 DIV_ROUND_UP(mode->bpp, 8);
    if (image_size > ia64_vbe_memory_size()) {
        ia64_int10_vbe_failure(s);
        return;
    }

    ia64_ati_leave_ext(s);
    ia64_nv15_leave_ext(s);
    ia64_vbe_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED);
    ia64_vbe_write(VBE_DISPI_INDEX_ID, VBE_DISPI_ID5);
    ia64_vbe_write(VBE_DISPI_INDEX_BPP, mode->bpp);
    ia64_vbe_write(VBE_DISPI_INDEX_XRES, mode->width);
    ia64_vbe_write(VBE_DISPI_INDEX_YRES, mode->height);
    ia64_vbe_write(VBE_DISPI_INDEX_BANK, 0);
    ia64_vbe_write(VBE_DISPI_INDEX_VIRT_WIDTH, mode->width);
    ia64_vbe_write(VBE_DISPI_INDEX_X_OFFSET, 0);
    ia64_vbe_write(VBE_DISPI_INDEX_Y_OFFSET, 0);
    enable = VBE_DISPI_ENABLED;
    if (s->int10_request.bx & 0x4000) {
        enable |= VBE_DISPI_LFB_ENABLED;
    }
    if (s->int10_request.bx & 0x8000) {
        enable |= VBE_DISPI_NOCLEARMEM;
    }
    ia64_vbe_write(VBE_DISPI_INDEX_ENABLE, enable);

    /*
     * Enabling the Bochs VBE registers programs the packed-pixel layout but
     * leaves the VGA attribute controller's Palette-Address-Source bit clear,
     * exactly as it is after reset.  QEMU's VGA core treats a clear PAS bit as
     * "screen disabled" and forces GMODE_BLANK in vga_update_display(), so the
     * guest would render its desktop into VRAM yet the console would stay
     * black.  A real VGABIOS finishes every mode-set by writing 0x20 to the
     * attribute-controller write port to re-enable video output; the legacy
     * text/planar path above already does this.  Do the same for VBE modes so
     * the linear framebuffer is actually scanned out.
     *
     * The attribute controller shares an address/data flip-flop that a read of
     * Input Status 1 resets to the index state.  That register is only decoded
     * at its colour alias (0x3DA) when the Misc Output register selects colour
     * I/O addressing, so force that bit first; otherwise the reset (and hence
     * the enable) would silently depend on whatever mode ran before.
     */
    ia64_vga_writeb(VGA_MIS_W, ia64_vga_readb(VGA_MIS_R) | 0x01);
    (void)ia64_vga_readb(VGA_IS1_RC);
    ia64_vga_writeb(VGA_ATT_W, VGA_AR_ENABLE_DISPLAY);
    if (mode->bpp == 8) {
        ia64_vga_load_ega_palette();
    }
    ia64_rv100_set_mode(s, mode);

    if (getenv("IA64_INT10_TRACE")) {
        fprintf(stderr, "int10: set_mode bx=%04x -> %dx%dx%d img=%u vbemem=%u "
                "enable=%04x readback=%04x\n", s->int10_request.bx,
                mode->width, mode->height, mode->bpp, image_size,
                (unsigned)ia64_vbe_memory_size(), enable,
                ia64_vbe_read(VBE_DISPI_INDEX_ENABLE));
    }
    ia64_int10_vbe_success(s);
}

static void ia64_int10_window_control(IA64VpcMachineState *s)
{
    uint8_t subfunction = s->int10_request.bx >> 8;
    uint8_t window = s->int10_request.bx;

    if (window != 0 || subfunction > 1) {
        ia64_int10_vbe_failure(s);
        return;
    }
    if (subfunction == 0) {
        ia64_vbe_write(VBE_DISPI_INDEX_BANK, s->int10_request.dx);
    } else {
        s->int10_result.dx = ia64_vbe_read(VBE_DISPI_INDEX_BANK);
    }
    ia64_int10_vbe_success(s);
}

static void ia64_int10_scanline(IA64VpcMachineState *s)
{
    uint16_t number;
    const IA64VbeMode *mode = ia64_int10_current_mode(s, &number);
    uint8_t subfunction = s->int10_request.bx;
    uint32_t bytes_per_pixel;
    uint32_t width;
    uint32_t pitch;

    if (mode == NULL || subfunction > 2) {
        ia64_int10_vbe_failure(s);
        return;
    }

    bytes_per_pixel = DIV_ROUND_UP(mode->bpp, 8);
    if (subfunction == 0) {
        ia64_vbe_write(VBE_DISPI_INDEX_VIRT_WIDTH,
                       s->int10_request.cx);
    } else if (subfunction == 2) {
        width = DIV_ROUND_UP(s->int10_request.cx, bytes_per_pixel);
        if (width == 0 || width > UINT16_MAX) {
            ia64_int10_vbe_failure(s);
            return;
        }
        ia64_vbe_write(VBE_DISPI_INDEX_VIRT_WIDTH, width);
    }

    width = ia64_vbe_read(VBE_DISPI_INDEX_VIRT_WIDTH);
    pitch = width * bytes_per_pixel;
    if (pitch == 0) {
        ia64_int10_vbe_failure(s);
        return;
    }
    s->int10_result.bx = pitch;
    s->int10_result.cx = width;
    s->int10_result.dx = MIN(ia64_vbe_memory_size() / pitch, UINT16_MAX);
    ia64_int10_vbe_success(s);
}

static void ia64_int10_display_start(IA64VpcMachineState *s)
{
    uint16_t number;
    const IA64VbeMode *mode = ia64_int10_current_mode(s, &number);
    uint8_t subfunction = s->int10_request.bx;

    if (mode == NULL) {
        ia64_int10_vbe_failure(s);
        return;
    }
    switch (subfunction) {
    case 0x00:
    case 0x80:
        ia64_vbe_write(VBE_DISPI_INDEX_X_OFFSET, s->int10_request.cx);
        ia64_vbe_write(VBE_DISPI_INDEX_Y_OFFSET, s->int10_request.dx);
        break;
    case 0x01:
        s->int10_result.cx = ia64_vbe_read(VBE_DISPI_INDEX_X_OFFSET);
        s->int10_result.dx = ia64_vbe_read(VBE_DISPI_INDEX_Y_OFFSET);
        break;
    default:
        ia64_int10_vbe_failure(s);
        return;
    }
    ia64_int10_vbe_success(s);
}

static bool ia64_int10_direct_colour(const IA64VbeMode *mode)
{
    return mode != NULL && mode->bpp > 8;
}

/* The DAC takes 6 bits per colour, as the capabilities of 4F00h say. */
static void ia64_int10_dac_format(IA64VpcMachineState *s)
{
    uint16_t number;
    uint8_t subfunction = s->int10_request.bx;

    if (ia64_int10_direct_colour(ia64_int10_current_mode(s, &number))) {
        s->int10_result.ax = 0x034f;
    } else if (subfunction > 1) {
        ia64_int10_vbe_failure(s);
    } else {
        s->int10_result.bx = 6 << 8 | subfunction;
        ia64_int10_vbe_success(s);
    }
}

/*
 * 4F09h: the bytes of the caller's palette, four to an entry (blue, green,
 * red and one that is not used).  They pass through the data port and the
 * DAC directly.
 */
static uint32_t ia64_int10_palette_bytes(const IA64Int10Registers *regs)
{
    return regs->ax == 0x4f09 && regs->dx + regs->cx <= 256 ?
           regs->cx * 4 : 0;
}

static bool ia64_int10_palette_is_set(const IA64Int10Registers *regs)
{
    return (regs->bx & 0xff) == 0x00 || (regs->bx & 0xff) == 0x80;
}

static void ia64_int10_palette_write(IA64VpcMachineState *s, uint16_t value)
{
    unsigned entry = s->int10_response_offset / 4;

    if (s->int10_response_offset & 2) {
        ia64_vga_writeb(VGA_PEL_IW, s->int10_request.dx + entry);
        ia64_vga_writeb(VGA_PEL_D, value);
        ia64_vga_writeb(VGA_PEL_D, s->int10_input_signature >> 8);
        ia64_vga_writeb(VGA_PEL_D, s->int10_input_signature);
    } else {
        s->int10_input_signature = value;
    }
    s->int10_response_offset += 2;
}

static uint16_t ia64_int10_palette_read(IA64VpcMachineState *s)
{
    unsigned entry = s->int10_response_offset / 4;
    uint8_t red, green, blue;

    ia64_vga_writeb(VGA_PEL_IR, s->int10_request.dx + entry);
    red = ia64_vga_readb(VGA_PEL_D);
    green = ia64_vga_readb(VGA_PEL_D);
    blue = ia64_vga_readb(VGA_PEL_D);
    return s->int10_response_offset & 2 ? red : green << 8 | blue;
}

static void ia64_int10_palette(IA64VpcMachineState *s, uint32_t received)
{
    uint32_t bytes = ia64_int10_palette_bytes(&s->int10_request);
    uint8_t subfunction = s->int10_request.bx;
    uint16_t number;

    if (ia64_int10_direct_colour(ia64_int10_current_mode(s, &number))) {
        s->int10_result.ax = 0x034f;
    } else if (subfunction == 2 || subfunction == 3) {
        ia64_int10_vbe_unsupported(s);      /* no secondary palette */
    } else if (bytes == 0) {
        ia64_int10_vbe_failure(s);
    } else if (subfunction == 1) {
        s->int10_response_length = bytes;
        ia64_int10_vbe_success(s);
    } else if (ia64_int10_palette_is_set(&s->int10_request) &&
               received == bytes) {
        ia64_int10_vbe_success(s);
    } else {
        ia64_int10_vbe_failure(s);
    }
}

/* The result keeps the request's AX until the request runs. */
static bool ia64_int10_pending(IA64VpcMachineState *s)
{
    return s->int10_result.ax == s->int10_request.ax;
}

/*
 * 4F04h: the state is the parts that CX selects, in this order.  The caller
 * keeps it without a look at it, so the layout is ours.
 */
#define IA64_INT10_STATE_HARDWARE 0x01
#define IA64_INT10_STATE_BIOS     0x02
#define IA64_INT10_STATE_DAC      0x04
#define IA64_INT10_STATE_REGS     0x08
#define IA64_INT10_STATE_ALL      0x0f

/*
 * AH=1Ch does the same with the function in AL and without the registers of
 * the card (ATI SDK-G04000, A.24).
 */
static bool ia64_int10_is_save_restore(IA64VpcMachineState *s)
{
    return s->int10_request.ax == 0x4f04 || s->int10_request.ax >> 8 == 0x1c;
}

/* 0 to 2: the size, save, restore; another one when the call is not valid. */
static uint8_t ia64_int10_state_function(IA64VpcMachineState *s)
{
    if (s->int10_request.ax == 0x4f04) {
        return s->int10_request.dx;
    }
    return s->int10_request.cx & IA64_INT10_STATE_REGS ? 0xff :
           s->int10_request.ax;
}

typedef struct QEMU_PACKED IA64Int10StateHardware {
    uint8_t misc;
    uint8_t attribute_index;
    uint8_t index[3];
    uint8_t sequencer[VGA_SEQ_C];
    uint8_t crtc[VGA_CRT_C];
    uint8_t graphics[VGA_GFX_C];
    uint8_t attribute[VGA_ATT_C];
} IA64Int10StateHardware;

typedef struct QEMU_PACKED IA64Int10StateBios {
    uint8_t mode;
    uint8_t columns;
    uint8_t dpms;
    uint8_t bda[IA64_BDA_CRTC_ADDRESS + 2 - IA64_BDA_VIDEO_MODE];
    uint8_t bda_ega[IA64_BDA_VIDEO_SWITCHES + 1 - IA64_BDA_VIDEO_ROWS];
} IA64Int10StateBios;

typedef struct QEMU_PACKED IA64Int10StateDac {
    uint8_t mask;
    uint8_t index;
    uint8_t colors[256 * 3];
} IA64Int10StateDac;

typedef struct QEMU_PACKED IA64Int10StateRegs {
    uint8_t dispi[8][2];
    uint8_t card[12][4];
} IA64Int10StateRegs;

/* 0 for a CX that the function does not take. */
static uint32_t ia64_int10_state_bytes(uint16_t states)
{
    uint32_t size = 0;

    if (states & ~IA64_INT10_STATE_ALL) {
        return 0;
    }
    if (states & IA64_INT10_STATE_HARDWARE) {
        size += sizeof(IA64Int10StateHardware);
    }
    if (states & IA64_INT10_STATE_BIOS) {
        size += sizeof(IA64Int10StateBios);
    }
    if (states & IA64_INT10_STATE_DAC) {
        size += sizeof(IA64Int10StateDac);
    }
    if (states & IA64_INT10_STATE_REGS) {
        size += sizeof(IA64Int10StateRegs);
    }
    return ROUND_UP(size, 2);
}

/* The bytes of the caller's buffer that the stub passes before it runs. */
static uint32_t ia64_int10_request_bytes(IA64VpcMachineState *s)
{
    if (s->int10_request.ax == 0x4f00) {
        return 4;
    }
    if (ia64_int10_is_save_restore(s)) {
        return ia64_int10_state_function(s) == 2 ?
               ia64_int10_state_bytes(s->int10_request.cx) : 0;
    }
    return ia64_int10_palette_is_set(&s->int10_request) ?
           ia64_int10_palette_bytes(&s->int10_request) : 0;
}

static void ia64_int10_dpms(IA64VpcMachineState *s)
{
    uint8_t subfunction = s->int10_request.bx;

    switch (subfunction) {
    case 0:
        s->int10_result.bx = 0x0f30;
        break;
    case 1:
        s->int10_dpms_state = (s->int10_request.bx >> 8) & 0x0f;
        break;
    case 2:
        s->int10_result.bx = (uint16_t)s->int10_dpms_state << 8 | 2;
        break;
    default:
        ia64_int10_vbe_failure(s);
        return;
    }
    ia64_int10_vbe_success(s);
}

static void ia64_int10_ddc(IA64VpcMachineState *s)
{
    qemu_edid_info edid_info = {
        .vendor = "RHT",
        .name = "QEMU IA64",
        .prefx = 1280,
        .prefy = 1024,
        .maxx = 1280,
        .maxy = 1024,
        .refresh_rate = 60000,
    };
    uint8_t subfunction = s->int10_request.bx;

    switch (subfunction) {
    case 0:
        s->int10_result.bx = 0x0103;
        break;
    case 1:
        if (s->int10_request.dx != 0) {
            ia64_int10_vbe_failure(s);
            return;
        }
        ia64_int10_response_size(s, 128);
        qemu_edid_generate(s->int10_response, 128, &edid_info);
        break;
    default:
        ia64_int10_vbe_failure(s);
        return;
    }
    ia64_int10_vbe_success(s);
}

/*
 * mach64 (RAGE XL) block-0 registers, reached through BAR2: block 0 sits at
 * BAR2 + 400h (RAGE XL RRG, MM offsets 0_xx).
 */
#define IA64_M64_BLOCK0_OFFSET          0x400
#define IA64_M64_CRTC_H_TOTAL_DISP      0x00
#define IA64_M64_CRTC_H_SYNC_STRT_WID   0x01
#define IA64_M64_CRTC_V_TOTAL_DISP      0x02
#define IA64_M64_CRTC_V_SYNC_STRT_WID   0x03
#define IA64_M64_CRTC_OFF_PITCH         0x05
#define IA64_M64_CRTC_GEN_CNTL          0x07
#define IA64_M64_CLOCK_CNTL             0x24
#define IA64_M64_DAC_CNTL               0x31
#define IA64_M64_CONFIG_CNTL            0x37
#define IA64_M64_CONFIG_STAT0           0x39

#define IA64_M64_GEN_DBL_SCAN_EN        0x00000001U
#define IA64_M64_GEN_INTERLACE_EN       0x00000002U
#define IA64_M64_GEN_HSYNC_DIS          0x00000004U
#define IA64_M64_GEN_VSYNC_DIS          0x00000008U
#define IA64_M64_GEN_DISPLAY_DIS        0x00000040U
#define IA64_M64_GEN_PIX_WIDTH          0x00000700U
#define IA64_M64_GEN_EXT_DISP_EN        0x01000000U
#define IA64_M64_GEN_EN                 0x02000000U
#define IA64_M64_DAC_8BIT_EN            0x00000100U
#define IA64_M64_CFG_MEM_VGA_AP_EN      0x00000004U
#define IA64_M64_PLL_WR_EN              0x00000200U
#define IA64_M64_PIX_8BPP               2
#define IA64_M64_PIX_32BPP              6

/* Internal PLL registers (RAGE XL RRG Table 3-3). */
#define IA64_M64_PLL_REF_DIV            0x02
#define IA64_M64_PLL_VCLK_CNTL          0x05
#define IA64_M64_PLL_VCLK_PRESET        0x04
#define IA64_M64_PLL_VCLK_SRC_PLLVCLK   0x03
#define IA64_M64_PLL_VCLK_POST_DIV      0x06
#define IA64_M64_PLL_VCLK0_FB_DIV       0x07
#define IA64_M64_PLL_VCLK3_FB_DIV       0x0a
#define IA64_M64_PLL_EXT_CNTL           0x0b
#define IA64_M64_PLL_ALT_VCLK0_POST     0x10
/*
 * XTALIN in 10 kHz: the RAGE XL takes a 14.3 or a 29.5 MHz crystal (RRG
 * PLL_REF_DIV); 29.50 MHz is the reference of SeaVGABIOS's mach64 clock
 * table and the 2003 miniport's default (DDLGetReferenceFreq).
 */
#define IA64_M64_REF_FREQ               2950U
#define IA64_M64_GT_REF_FREQ            1432U
#define IA64_M64_PCLK_MAX               23000U

/* CRT parameter table flags, word 2 (PRG-215R3 Table A-9). */
#define IA64_M64_CRT_DBL_SCAN           0x0100U
#define IA64_M64_CRT_INTERLACE          0x0200U
/*
 * Bit 5 of each sync-width byte is the register's sync polarity bit
 * (CRTC_H/V_SYNC_POL, bit 21): the miniports build caller tables that way
 * (WSRV03/drivers/video/ms/ati/mini/cvtddc.c:369-376).
 */
#define IA64_M64_SYNC_NEG               0x20U
#define IA64_M64_CRT_TABLE_SIZE         30U

typedef struct IA64Mach64Crtc {
    uint16_t flags;
    uint8_t h_total;
    uint8_t h_disp;
    uint8_t h_sync_strt;
    uint8_t h_sync_wid;
    uint16_t v_total;
    uint16_t v_disp;
    uint16_t v_sync_strt;
    uint8_t v_sync_wid;
    uint8_t clock_cntl;
    uint16_t dot_clock;
    uint16_t h_overscan;
} IA64Mach64Crtc;

static bool ia64_int10_is_mach64(IA64VpcMachineState *s)
{
    return object_dynamic_cast(OBJECT(s->vga_dev), "mach64-vga") != NULL;
}

static hwaddr ia64_m64_block0(void)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(qdev_get_machine());

    return ia64_vga_bar(s->vga_dev, 2) + IA64_M64_BLOCK0_OFFSET;
}

static uint32_t ia64_m64_read(unsigned reg)
{
    return address_space_ldl_le(&address_space_memory,
                                ia64_m64_block0() + reg * 4,
                                MEMTXATTRS_UNSPECIFIED, NULL);
}

static void ia64_m64_write(unsigned reg, uint32_t value)
{
    address_space_stl_le(&address_space_memory, ia64_m64_block0() + reg * 4,
                         value, MEMTXATTRS_UNSPECIFIED, NULL);
}

static void ia64_m64_mask(unsigned reg, uint32_t off, uint32_t on)
{
    ia64_m64_write(reg, (ia64_m64_read(reg) & ~off) | on);
}

static uint8_t ia64_m64_pll_read(uint8_t index)
{
    uint32_t sel = ia64_m64_read(IA64_M64_CLOCK_CNTL) & 0x03;

    ia64_m64_write(IA64_M64_CLOCK_CNTL, sel | (uint32_t)index << 10);
    return ia64_m64_read(IA64_M64_CLOCK_CNTL) >> 16;
}

static void ia64_m64_pll_write(uint8_t index, uint8_t value)
{
    uint32_t sel = ia64_m64_read(IA64_M64_CLOCK_CNTL) & 0x03;

    ia64_m64_write(IA64_M64_CLOCK_CNTL, sel | (uint32_t)index << 10 |
                   IA64_M64_PLL_WR_EN | (uint32_t)value << 16);
    ia64_m64_write(IA64_M64_CLOCK_CNTL, sel);
}

/* VESA DMT timings for the built-in resolution codes. */
typedef struct IA64Mach64Dmt {
    uint16_t width, height, clock;
    uint16_t hfp, hs, hbp;
    uint8_t vfp, vs, vbp;
    bool negative;
} IA64Mach64Dmt;

static const IA64Mach64Dmt ia64_m64_dmt[] = {
    {  640,  480,  2518, 16,  96,  48, 10, 2, 33, true },
    {  800,  600,  4000, 40, 128,  88,  1, 4, 23, false },
    { 1024,  768,  6500, 24, 136, 160,  3, 6, 29, true },
    { 1280, 1024, 10800, 48, 112, 248,  1, 3, 38, false },
    { 1600, 1200, 16200, 64, 192, 304,  1, 3, 46, false },
};

/* CH codes of functions 00h/02h (PRG-215R3 A.4). */
static const struct {
    uint8_t code;
    uint16_t width, height;
} ia64_m64_res_codes[] = {
    { 0x12,  640,  480 }, { 0x6a,  800,  600 }, { 0x55, 1024,  768 },
    { 0x83, 1280, 1024 }, { 0x84, 1600, 1200 }, { 0xe1,  640,  400 },
    { 0xe3,  320,  240 }, { 0xe4,  512,  384 }, { 0xe5,  400,  300 },
};

/*
 * The DMT timing where one exists, otherwise blanking of a quarter of the
 * width and a twentieth of the height at 60 Hz: the same choice as the
 * SeaVGABIOS mach64 backend (qemu-seabios vgasrc/machext.c mach_timing).
 */
static void ia64_m64_timing(IA64Mach64Crtc *t, uint16_t w, uint16_t h)
{
    uint32_t hfp = 16, hs = w / 8, hbp = w / 8, vfp = 3, vs = 4, vbp = h / 20;
    uint32_t clock = 0;
    uint32_t htotal, vtotal;
    uint8_t pol = 0;
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(ia64_m64_dmt); i++) {
        const IA64Mach64Dmt *d = &ia64_m64_dmt[i];

        if (d->width == w && d->height == h) {
            hfp = d->hfp;
            hs = d->hs;
            hbp = d->hbp;
            vfp = d->vfp;
            vs = d->vs;
            vbp = d->vbp;
            clock = d->clock;
            pol = d->negative ? IA64_M64_SYNC_NEG : 0;
            break;
        }
    }
    hs = ROUND_UP(hs, 8);
    htotal = w + hfp + hs + ROUND_UP(hbp, 8);
    vtotal = h + vfp + vs + vbp;
    if (!clock) {
        clock = htotal * vtotal * 60 / 10000;
    }

    memset(t, 0, sizeof(*t));
    t->h_total = htotal / 8 - 1;
    t->h_disp = w / 8 - 1;
    t->h_sync_strt = (w + hfp) / 8 - 1;
    t->h_sync_wid = hs / 8 | pol;
    t->v_total = vtotal - 1;
    t->v_disp = h - 1;
    t->v_sync_strt = h + vfp - 1;
    t->v_sync_wid = vs | pol;
    t->clock_cntl = 0xff;
    t->dot_clock = clock;
}

static uint32_t ia64_m64_ref_freq(void)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(qdev_get_machine());

    return pci_get_word(s->vga_dev->config + PCI_DEVICE_ID) ==
           IA64_ATI_RAGE_XL_ID ? IA64_M64_REF_FREQ : IA64_M64_GT_REF_FREQ;
}

/*
 * VCLK = 2 * XTALIN * FB / (PLL_REF_DIV * post) (RRG VCLK3_FB_DIV); take the
 * largest post divider that keeps FB in 8 bits.
 */
static void ia64_m64_set_vclk(unsigned n, uint16_t clock)
{
    static const uint8_t post_sel[] = { 3, 2, 1, 0 };
    uint32_t refdiv = ia64_m64_pll_read(IA64_M64_PLL_REF_DIV);
    uint32_t ref = ia64_m64_ref_freq();
    size_t i;

    if (!clock || clock > IA64_M64_PCLK_MAX || !refdiv) {
        return;
    }
    for (i = 0; i < G_N_ELEMENTS(post_sel); i++) {
        uint32_t num = (uint32_t)clock * (1U << post_sel[i]) * refdiv;
        uint32_t fb = (num + ref) / (2 * ref);

        if (fb > 0xff) {
            continue;
        }
        ia64_m64_pll_write(IA64_M64_PLL_VCLK_POST_DIV,
                           (ia64_m64_pll_read(IA64_M64_PLL_VCLK_POST_DIV) &
                            ~(3 << n * 2)) | post_sel[i] << n * 2);
        ia64_m64_pll_write(IA64_M64_PLL_EXT_CNTL,
                           ia64_m64_pll_read(IA64_M64_PLL_EXT_CNTL) &
                           ~(IA64_M64_PLL_ALT_VCLK0_POST << n));
        ia64_m64_pll_write(IA64_M64_PLL_VCLK0_FB_DIV + n, fb);
        return;
    }
}

static void ia64_m64_set_clock(uint16_t clock)
{
    ia64_m64_set_vclk(3, clock);
    ia64_m64_mask(IA64_M64_CLOCK_CNTL, 0x03, 0x03);
}

static void ia64_m64_load_crtc(const IA64Mach64Crtc *t, uint8_t pixw,
                               uint16_t pitch)
{
    uint32_t gen = ia64_m64_read(IA64_M64_CRTC_GEN_CNTL) &
                   ~(IA64_M64_GEN_PIX_WIDTH | IA64_M64_GEN_DBL_SCAN_EN |
                     IA64_M64_GEN_INTERLACE_EN);

    ia64_m64_write(IA64_M64_CRTC_GEN_CNTL, gen | IA64_M64_GEN_DISPLAY_DIS);
    ia64_m64_write(IA64_M64_CRTC_H_TOTAL_DISP,
                   t->h_total | (uint32_t)t->h_disp << 16);
    ia64_m64_write(IA64_M64_CRTC_H_SYNC_STRT_WID,
                   t->h_sync_strt | (t->h_overscan & 0x0700) |
                   (uint32_t)(t->h_sync_wid & 0x3f) << 16);
    ia64_m64_write(IA64_M64_CRTC_V_TOTAL_DISP,
                   (t->v_total & 0x7ff) | (uint32_t)(t->v_disp & 0x7ff) << 16);
    ia64_m64_write(IA64_M64_CRTC_V_SYNC_STRT_WID,
                   (t->v_sync_strt & 0x7ff) |
                   (uint32_t)(t->v_sync_wid & 0x3f) << 16);
    ia64_m64_write(IA64_M64_CRTC_OFF_PITCH, (uint32_t)(pitch / 8) << 22);
    if (t->clock_cntl == 0xff) {
        ia64_m64_set_clock(t->dot_clock);
    }
    if (t->flags & IA64_M64_CRT_DBL_SCAN) {
        gen |= IA64_M64_GEN_DBL_SCAN_EN;
    }
    if (t->flags & IA64_M64_CRT_INTERLACE) {
        gen |= IA64_M64_GEN_INTERLACE_EN;
    }
    ia64_m64_write(IA64_M64_CRTC_GEN_CNTL, gen | (uint32_t)pixw << 8);
}

/*
 * A mode above 8 bpp needs the palette loaded, which the BIOS does (RAGE PRO
 * PRG sec. 5.4.1.4).
 */
static void ia64_m64_set_dac(uint8_t pixw, bool eight)
{
    if (pixw > IA64_M64_PIX_8BPP) {
        ia64_m64_mask(IA64_M64_DAC_CNTL, 0, IA64_M64_DAC_8BIT_EN);
        ia64_vga_load_linear_palette();
    }
    ia64_m64_mask(IA64_M64_DAC_CNTL, IA64_M64_DAC_8BIT_EN,
                  eight ? IA64_M64_DAC_8BIT_EN : 0);
}

static void ia64_m64_enable(bool ext)
{
    uint32_t gen = ia64_m64_read(IA64_M64_CRTC_GEN_CNTL) &
                   ~(IA64_M64_GEN_DISPLAY_DIS | IA64_M64_GEN_HSYNC_DIS |
                     IA64_M64_GEN_VSYNC_DIS);

    if (ext) {
        gen |= IA64_M64_GEN_EXT_DISP_EN | IA64_M64_GEN_EN;
    } else {
        gen &= ~IA64_M64_GEN_EXT_DISP_EN;
    }
    ia64_m64_write(IA64_M64_CRTC_GEN_CNTL, gen);
}

static void ia64_m64_leave_ext(void)
{
    ia64_m64_enable(false);
    ia64_m64_mask(IA64_M64_DAC_CNTL, IA64_M64_DAC_8BIT_EN, 0);
    ia64_m64_mask(IA64_M64_CONFIG_CNTL, IA64_M64_CFG_MEM_VGA_AP_EN, 0);
}

/*
 * Functions 00h and 02h (PRG-215R3 A.4, A.6).  With CH = 81h the CRT
 * parameter table (PRG Table A-9) is at DX:BX; both miniports pass
 * BF00:0000, inside the VGA window, so it is read through the guest's own
 * memory path and copied before the first register write.
 */
static bool ia64_m64_load(IA64VpcMachineState *s, bool enable)
{
    uint8_t cl = s->int10_request.cx;
    uint8_t ch = s->int10_request.cx >> 8;
    /*
     * CL[2:0] are CRTC_PIX_WIDTH codes; bits 3 and 5 pick the 32 bpp byte
     * order (WSRV03/drivers/video/ms/ati/mini/amachcx.h:819).
     */
    uint8_t pixw = cl & 0x07;
    IA64Mach64Crtc t;
    uint16_t width, pitch;
    size_t i;

    if (pixw == 0 || pixw > IA64_M64_PIX_32BPP) {
        return false;
    }
    if (ch == 0x81) {
        uint8_t raw[IA64_M64_CRT_TABLE_SIZE];

        address_space_read(&address_space_memory,
                           ((hwaddr)s->int10_request.dx << 4) +
                           s->int10_request.bx,
                           MEMTXATTRS_UNSPECIFIED, raw, sizeof(raw));
        if (getenv("IA64_INT10_TRACE")) {
            uint8_t gr_index = ia64_vga_readb(VGA_GFX_I);

            ia64_vga_writeb(VGA_GFX_I, VGA_GFX_MISC);
            fprintf(stderr, "int10: mach64 a0%02x cx=%04x table %04x:%04x "
                    "gr06=%02x:", s->int10_request.ax & 0xff,
                    s->int10_request.cx, s->int10_request.dx,
                    s->int10_request.bx, ia64_vga_readb(VGA_GFX_D));
            ia64_vga_writeb(VGA_GFX_I, gr_index);
            for (i = 0; i < sizeof(raw); i++) {
                fprintf(stderr, " %02x", raw[i]);
            }
            fprintf(stderr, "\n");
        }
        t.flags = lduw_le_p(raw + 0x04);
        t.h_total = raw[0x06];
        t.h_disp = raw[0x07];
        t.h_sync_strt = raw[0x08];
        t.h_sync_wid = raw[0x09];
        t.v_total = lduw_le_p(raw + 0x0a);
        t.v_disp = lduw_le_p(raw + 0x0c);
        t.v_sync_strt = lduw_le_p(raw + 0x0e);
        t.v_sync_wid = raw[0x10];
        t.clock_cntl = raw[0x11];
        t.dot_clock = lduw_le_p(raw + 0x12);
        t.h_overscan = lduw_le_p(raw + 0x14);
    } else {
        for (i = 0; i < G_N_ELEMENTS(ia64_m64_res_codes); i++) {
            if (ia64_m64_res_codes[i].code == ch) {
                break;
            }
        }
        if (i == G_N_ELEMENTS(ia64_m64_res_codes)) {
            return false;
        }
        ia64_m64_timing(&t, ia64_m64_res_codes[i].width,
                        ia64_m64_res_codes[i].height);
    }

    width = (t.h_disp + 1) * 8;
    switch (cl & 0xc0) {
    case 0x00:
        pitch = MAX(1024, width);
        break;
    case 0x40:
        pitch = (ia64_m64_read(IA64_M64_CRTC_OFF_PITCH) >> 22) * 8;
        break;
    default:
        pitch = width;
        break;
    }
    ia64_m64_load_crtc(&t, pixw, pitch);
    if (enable) {
        ia64_m64_set_dac(pixw, pixw > IA64_M64_PIX_8BPP || (cl & 0x10));
        ia64_m64_enable(true);
    }
    return true;
}

/*
 * The mach64 functions of the ATI extended BIOS (PRG-215R3 Appendix A) that
 * the miniports call beyond the query.  AH: 0 = done, 1 = error.  Returns
 * false for functions left to the common handler.
 */
static bool ia64_int10_mach64_bios(IA64VpcMachineState *s, unsigned fn)
{
    uint8_t cl = s->int10_request.cx;
    uint8_t ah = 0;
    uint32_t gen;

    switch (fn) {
    case 0x00:
    case 0x02:
        ah = ia64_m64_load(s, fn == 0x02) ? 0 : 1;
        break;
    case 0x01:
        if (cl & 0x01) {
            gen = ia64_m64_read(IA64_M64_CRTC_GEN_CNTL);
            ia64_m64_set_dac((gen & IA64_M64_GEN_PIX_WIDTH) >> 8, cl & 0x80);
            ia64_m64_enable(true);
        } else {
            ia64_m64_leave_ext();
        }
        /* CL[5] = 0: the CRTC parameters are not doubled by hardware. */
        s->int10_result.cx &= ~0x0020;
        break;
    case 0x05:
        /* The linear aperture cannot be switched off (PRG A.9). */
        ia64_m64_mask(IA64_M64_CONFIG_CNTL, IA64_M64_CFG_MEM_VGA_AP_EN,
                      (cl & 0x04) ? IA64_M64_CFG_MEM_VGA_AP_EN : 0);
        break;
    case 0x0c:
        switch (cl) {
        case 1:
            gen = IA64_M64_GEN_HSYNC_DIS;
            break;
        case 2:
            gen = IA64_M64_GEN_VSYNC_DIS;
            break;
        case 3:
            gen = IA64_M64_GEN_HSYNC_DIS | IA64_M64_GEN_VSYNC_DIS;
            break;
        case 4:
            gen = IA64_M64_GEN_DISPLAY_DIS;
            break;
        default:
            gen = 0;
            break;
        }
        ia64_m64_mask(IA64_M64_CRTC_GEN_CNTL, IA64_M64_GEN_DISPLAY_DIS |
                      IA64_M64_GEN_HSYNC_DIS | IA64_M64_GEN_VSYNC_DIS, gen);
        break;
    case 0x0d:
        gen = ia64_m64_read(IA64_M64_CRTC_GEN_CNTL);
        s->int10_result.cx = (s->int10_result.cx & 0xff00) |
                             ((gen & IA64_M64_GEN_HSYNC_DIS) ? 1 : 0) |
                             ((gen & IA64_M64_GEN_VSYNC_DIS) ? 2 : 0);
        break;
    default:
        return false;
    }
    s->int10_result.ax = (s->int10_result.ax & 0x00ff) | (uint16_t)ah << 8;
    if (getenv("IA64_INT10_TRACE")) {
        fprintf(stderr, "int10: mach64 a0%02x -> ax=%04x cx=%04x "
                "gen=%08x htd=%08x vtd=%08x pitch=%08x\n", fn,
                s->int10_result.ax, s->int10_result.cx,
                ia64_m64_read(IA64_M64_CRTC_GEN_CNTL),
                ia64_m64_read(IA64_M64_CRTC_H_TOTAL_DISP),
                ia64_m64_read(IA64_M64_CRTC_V_TOTAL_DISP),
                ia64_m64_read(IA64_M64_CRTC_OFF_PITCH));
    }
    return true;
}

/*
 * The RV100's own CRTC and pixel PLL, programmed on a VBE mode set as the
 * card's BIOS does.  A driver takes a card whose CRTC is untouched for one
 * its BIOS never POSTed: ati2mtag when the low byte of CRTC_H_TOTAL_DISP is
 * 0 or FFh (CAILNoBiosInitializeAdapter, which then runs its own NoBios
 * initialisation from BIOS tables), Linux when CRTC_EN is clear and
 * CONFIG_MEMSIZE is 0 (radeon_device.c radeon_card_posted).  Register
 * fields as XFree86 4.3 fills them (radeon_driver.c
 * RADEONInitCrtcRegisters, for a CRT, without its sync fudge); the timing is
 * the DMT one above; the pixel clock follows radeonfb (radeon_base.c
 * radeon_calc_pll_regs) with the card's reference, 27.00 MHz / 60.
 */
#define IA64_RV100_CLOCK_CNTL_INDEX     0x0008
#define IA64_RV100_CLOCK_CNTL_DATA      0x000c
#define IA64_RV100_CRTC_GEN_CNTL        0x0050
#define IA64_RV100_CRTC_EXT_CNTL        0x0054
#define IA64_RV100_DAC_CNTL             0x0058
#define IA64_RV100_CRTC_H_TOTAL_DISP    0x0200
#define IA64_RV100_CRTC_H_SYNC_STRT_WID 0x0204
#define IA64_RV100_CRTC_V_TOTAL_DISP    0x0208
#define IA64_RV100_CRTC_V_SYNC_STRT_WID 0x020c
#define IA64_RV100_CRTC_OFFSET          0x0224
#define IA64_RV100_CRTC_OFFSET_CNTL     0x0228
#define IA64_RV100_CRTC_PITCH           0x022c
#define IA64_RV100_GEN_EXT_DISP_EN      (1U << 24)
#define IA64_RV100_GEN_EN               (1U << 25)
#define IA64_RV100_DAC_8BIT_EN          (1U << 8)
#define IA64_RV100_EXT_VGA_ATI_LINEAR   (1U << 3)
#define IA64_RV100_EXT_XCRT_CNT_EN      (1U << 6)
#define IA64_RV100_EXT_DISPLAY_DIS      (1U << 10)
#define IA64_RV100_EXT_CRT_ON           (1U << 15)
#define IA64_RV100_SYNC_POL             (1U << 23)
#define IA64_RV100_PLL_WR_EN            (1U << 7)
#define IA64_RV100_PPLL_REF_DIV         0x03
#define IA64_RV100_PPLL_DIV_0           0x04
#define IA64_RV100_PPLL_DIV_3           0x07
#define IA64_RV100_VCLK_ECP_CNTL        0x08

/* The Rage 128 and the RV100 have the registers of the leave path alike. */
static hwaddr ia64_ati_regs(IA64VpcMachineState *s)
{
    PCIDevice *dev = s->vga_dev;

    if (dev == NULL || ia64_int10_is_mach64(s) ||
        pci_get_word(dev->config + PCI_VENDOR_ID) != IA64_ATI_VENDOR_ID ||
        !(pci_get_word(dev->config + PCI_COMMAND) & PCI_COMMAND_MEMORY)) {
        return 0;
    }
    return pci_get_long(dev->config + PCI_BASE_ADDRESS_2) &
           PCI_BASE_ADDRESS_MEM_MASK;
}

static void ia64_rv100_write(hwaddr regs, unsigned reg, uint32_t value)
{
    address_space_stl_le(&address_space_memory, regs + reg, value,
                         MEMTXATTRS_UNSPECIFIED, NULL);
}

static uint32_t ia64_rv100_read(hwaddr regs, unsigned reg)
{
    return address_space_ldl_le(&address_space_memory, regs + reg,
                                MEMTXATTRS_UNSPECIFIED, NULL);
}

static void ia64_rv100_pll_write(hwaddr regs, uint8_t index, uint32_t value)
{
    uint32_t sel = ia64_rv100_read(regs, IA64_RV100_CLOCK_CNTL_INDEX) & 0x300;

    ia64_rv100_write(regs, IA64_RV100_CLOCK_CNTL_INDEX,
                     sel | IA64_RV100_PLL_WR_EN | index);
    ia64_rv100_write(regs, IA64_RV100_CLOCK_CNTL_DATA, value);
    ia64_rv100_write(regs, IA64_RV100_CLOCK_CNTL_INDEX, sel);
}

static void ia64_ati_set_ppll_div(IA64VpcMachineState *s, unsigned n,
                                  uint32_t clock)
{
    hwaddr regs = ia64_ati_regs(s);
    bool rv100 = pci_get_word(s->vga_dev->config + PCI_DEVICE_ID) ==
                 IA64_ATI_RV100_ID;
    uint32_t ref = rv100 ? IA64_RV100_PLL_REFERENCE_FREQ :
                   IA64_ATI_PLL_REFERENCE_FREQ;
    uint32_t div = rv100 ? IA64_RV100_PLL_REFERENCE_DIV :
                   IA64_ATI_PLL_REFERENCE_DIV;
    /* The Rage 128 GL's PLLs have the lower limit of the two cards. */
    uint32_t min = rv100 ? IA64_RV100_PLL_MIN_FREQ : IA64_ATI_PLL_MIN_FREQ;
    uint32_t max = rv100 ? IA64_RV100_PLL_MAX_FREQ : IA64_ATI_GL_PLL_MAX_FREQ;
    /*
     * Post divider and its PPLL_POST3_DIV code (radeon_base.c post_divs).
     * Code 5 is reserved on the Rage 128.
     */
    static const uint8_t post[][2] = {
        { 1, 0 }, { 2, 1 }, { 4, 2 }, { 8, 3 }, { 3, 4 }, { 6, 6 },
        { 12, 7 }, { 16, 5 },
    };
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(post); i++) {
        uint32_t vco = clock * post[i][0];
        uint32_t fb;

        if (vco < min || vco > max) {
            continue;
        }
        fb = (div * vco + ref / 2) / ref;
        ia64_rv100_pll_write(regs, IA64_RV100_PPLL_REF_DIV, div);
        ia64_rv100_pll_write(regs, IA64_RV100_PPLL_DIV_0 + n,
                             (fb & 0x7ff) | (uint32_t)post[i][1] << 16);
        ia64_rv100_pll_write(regs, IA64_RV100_VCLK_ECP_CNTL, 0x03);
        return;
    }
}

static void ia64_ati_set_dac(hwaddr regs, bool eight)
{
    uint32_t cntl = ia64_rv100_read(regs, IA64_RV100_DAC_CNTL) &
                    ~IA64_RV100_DAC_8BIT_EN;

    ia64_rv100_write(regs, IA64_RV100_DAC_CNTL,
                     cntl | (eight ? IA64_RV100_DAC_8BIT_EN : 0));
}

static void ia64_rv100_set_mode(IA64VpcMachineState *s,
                                const IA64VbeMode *mode)
{
    hwaddr regs = ia64_ati_regs(s);
    uint32_t hfp = 16, hs = mode->width / 8, hbp = mode->width / 8;
    uint32_t vfp = 3, vs = 4, vbp = mode->height / 20;
    uint32_t clock = 0, htotal, vtotal, pitch, format;
    bool negative = false;
    size_t i;

    switch (mode->bpp) {
    case 8:
        format = 2;
        break;
    case 15:
        format = 3;
        break;
    case 16:
        format = 4;
        break;
    case 24:
        format = 5;
        break;
    case 32:
        format = 6;
        break;
    default:
        return;
    }
    if (!regs || pci_get_word(s->vga_dev->config + PCI_DEVICE_ID) !=
                 IA64_ATI_RV100_ID) {
        return;
    }
    for (i = 0; i < G_N_ELEMENTS(ia64_m64_dmt); i++) {
        const IA64Mach64Dmt *d = &ia64_m64_dmt[i];

        if (d->width == mode->width && d->height == mode->height) {
            hfp = d->hfp;
            hs = d->hs;
            hbp = d->hbp;
            vfp = d->vfp;
            vs = d->vs;
            vbp = d->vbp;
            clock = d->clock;
            negative = d->negative;
            break;
        }
    }
    htotal = mode->width + hfp + ROUND_UP(hs, 8) + ROUND_UP(hbp, 8);
    vtotal = mode->height + vfp + vs + vbp;
    if (!clock) {
        clock = htotal * vtotal * 60 / 10000;
    }
    pitch = DIV_ROUND_UP(mode->width * mode->bpp, mode->bpp * 8);

    ia64_rv100_write(regs, IA64_RV100_CRTC_EXT_CNTL,
                     IA64_RV100_EXT_VGA_ATI_LINEAR |
                     IA64_RV100_EXT_XCRT_CNT_EN |
                     IA64_RV100_EXT_DISPLAY_DIS);
    ia64_rv100_write(regs, IA64_RV100_CRTC_H_TOTAL_DISP,
                     ((htotal / 8 - 1) & 0x3ff) |
                     ((mode->width / 8 - 1) & 0x1ff) << 16);
    ia64_rv100_write(regs, IA64_RV100_CRTC_H_SYNC_STRT_WID,
                     ((mode->width + hfp - 8) & 0x1fff) |
                     (MAX(ROUND_UP(hs, 8) / 8, 1) & 0x3f) << 16 |
                     (negative ? IA64_RV100_SYNC_POL : 0));
    ia64_rv100_write(regs, IA64_RV100_CRTC_V_TOTAL_DISP,
                     ((vtotal - 1) & 0xffff) | (mode->height - 1) << 16);
    ia64_rv100_write(regs, IA64_RV100_CRTC_V_SYNC_STRT_WID,
                     ((mode->height + vfp - 1) & 0xfff) |
                     (MAX(vs, 1) & 0x1f) << 16 |
                     (negative ? IA64_RV100_SYNC_POL : 0));
    ia64_rv100_write(regs, IA64_RV100_CRTC_OFFSET, 0);
    ia64_rv100_write(regs, IA64_RV100_CRTC_OFFSET_CNTL, 0);
    ia64_rv100_write(regs, IA64_RV100_CRTC_PITCH, pitch | pitch << 16);
    ia64_ati_set_ppll_div(s, 3, clock);
    ia64_rv100_write(regs, IA64_RV100_CLOCK_CNTL_INDEX, 0x300);
    ia64_ati_set_dac(regs, mode->bpp > 8);
    if (mode->bpp > 8) {
        ia64_vga_load_linear_palette();
    }
    ia64_rv100_write(regs, IA64_RV100_CRTC_GEN_CNTL,
                     IA64_RV100_GEN_EXT_DISP_EN | IA64_RV100_GEN_EN |
                     format << 8);
    ia64_rv100_write(regs, IA64_RV100_CRTC_EXT_CNTL,
                     IA64_RV100_EXT_VGA_ATI_LINEAR |
                     IA64_RV100_EXT_XCRT_CNT_EN | IA64_RV100_EXT_CRT_ON);
}

/*
 * A VGA mode: the CRTC stays enabled and leaves the extended display, and the
 * DAC has 6 bits.  The inbox mach64 miniport's HwResetHw relies on a standard
 * mode set for it, for the bugcheck screen
 * (WXPSP1/NT/drivers/video/ms/ati/mini/atimp.c:2648-2651).
 */
static void ia64_ati_leave_ext(IA64VpcMachineState *s)
{
    hwaddr regs = ia64_ati_regs(s);
    uint32_t gen;

    if (ia64_int10_is_mach64(s)) {
        ia64_m64_leave_ext();
    }
    if (!regs) {
        return;
    }
    gen = ia64_rv100_read(regs, IA64_RV100_CRTC_GEN_CNTL);
    if (gen & IA64_RV100_GEN_EXT_DISP_EN) {
        ia64_rv100_write(regs, IA64_RV100_CRTC_GEN_CNTL,
                         gen & ~IA64_RV100_GEN_EXT_DISP_EN);
    }
    ia64_ati_set_dac(regs, false);
}

/*
 * The clocks of the VGA modes, as the BIOS of a card sets them: clock selects
 * 0 and 1 of GENMO, and 40 MHz for 800x600 on select 3.  The Quadro2 takes
 * select 3 from its PLL and the others without it.
 */
static void ia64_int10_set_vga_clocks(IA64VpcMachineState *s, bool svga)
{
    static const struct {
        uint8_t select;
        uint16_t clock;
    } clocks[] = { { 0, 2518 }, { 1, 2832 }, { 3, 4000 } };
    hwaddr regs = ia64_ati_regs(s);
    bool mach64 = ia64_int10_is_mach64(s);
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(clocks); i++) {
        if (mach64) {
            ia64_m64_set_vclk(clocks[i].select, clocks[i].clock);
        } else if (regs) {
            ia64_ati_set_ppll_div(s, clocks[i].select, clocks[i].clock);
        }
    }
    if (mach64) {
        ia64_m64_pll_write(IA64_M64_PLL_VCLK_CNTL,
                           (ia64_m64_pll_read(IA64_M64_PLL_VCLK_CNTL) &
                            ~IA64_M64_PLL_VCLK_PRESET) |
                           IA64_M64_PLL_VCLK_SRC_PLLVCLK);
    }
    if (ia64_int10_is_nv(s)) {
        uint32_t select = ia64_nv15_read(s, IA64_NV_PLL_SELECT);

        if (svga) {
            /* 14.318 MHz * 201 / 9 / 8 */
            ia64_nv15_write(s, IA64_NV_VPLL, 3 << 16 | 201 << 8 | 9);
            select |= IA64_NV_PLL_SELECT_RATIO2 | IA64_NV_PLL_SELECT_VPLL;
        } else {
            select &= ~IA64_NV_PLL_SELECT_VPLL;
        }
        ia64_nv15_write(s, IA64_NV_PLL_SELECT, select);
    }
}

static void ia64_int10_state_hardware(IA64Int10StateHardware *hw, bool save)
{
    static const struct {
        uint16_t index, data;
        uint8_t offset, count;
    } files[] = {
        { VGA_SEQ_I, VGA_SEQ_D,
          offsetof(IA64Int10StateHardware, sequencer), VGA_SEQ_C },
        { VGA_CRT_IC, VGA_CRT_DC,
          offsetof(IA64Int10StateHardware, crtc), VGA_CRT_C },
        { VGA_GFX_I, VGA_GFX_D,
          offsetof(IA64Int10StateHardware, graphics), VGA_GFX_C },
    };
    size_t i, j;

    if (save) {
        hw->misc = ia64_vga_readb(VGA_MIS_R);
    }
    /* The CRTC and Input Status 1 decode where this register says. */
    ia64_vga_writeb(VGA_MIS_W, hw->misc | 0x01);
    (void)ia64_vga_readb(VGA_IS1_RC);
    if (save) {
        hw->attribute_index = ia64_vga_readb(VGA_ATT_W);
    } else {
        ia64_vga_indexed_write(VGA_CRT_IC, VGA_CRT_DC, VGA_CRTC_V_SYNC_END, 0);
    }
    for (i = 0; i < G_N_ELEMENTS(files); i++) {
        uint8_t *data = (uint8_t *)hw + files[i].offset;

        if (save) {
            hw->index[i] = ia64_vga_readb(files[i].index);
        }
        for (j = 0; j < files[i].count; j++) {
            ia64_vga_writeb(files[i].index, j);
            if (save) {
                data[j] = ia64_vga_readb(files[i].data);
            } else {
                ia64_vga_writeb(files[i].data, data[j]);
            }
        }
        ia64_vga_writeb(files[i].index, hw->index[i]);
    }
    for (i = 0; i < VGA_ATT_C; i++) {
        (void)ia64_vga_readb(VGA_IS1_RC);
        ia64_vga_writeb(VGA_ATT_W, i);
        if (save) {
            hw->attribute[i] = ia64_vga_readb(VGA_ATT_R);
        } else {
            ia64_vga_writeb(VGA_ATT_W, hw->attribute[i]);
        }
    }
    (void)ia64_vga_readb(VGA_IS1_RC);
    ia64_vga_writeb(VGA_ATT_W, hw->attribute_index);
    (void)ia64_vga_readb(VGA_IS1_RC);
    ia64_vga_writeb(VGA_MIS_W, hw->misc);
}

static void ia64_int10_state_bios(IA64VpcMachineState *s,
                                  IA64Int10StateBios *bios, bool save)
{
    if (save) {
        bios->mode = s->int10_legacy_mode;
        bios->columns = s->int10_legacy_columns;
        bios->dpms = s->int10_dpms_state;
    } else {
        s->int10_legacy_mode = bios->mode;
        s->int10_legacy_columns = bios->columns;
        s->int10_dpms_state = bios->dpms & 0x0f;
    }
    address_space_rw(&address_space_memory, IA64_BDA_VIDEO_MODE,
                     MEMTXATTRS_UNSPECIFIED, bios->bda, sizeof(bios->bda),
                     !save);
    address_space_rw(&address_space_memory, IA64_BDA_VIDEO_ROWS,
                     MEMTXATTRS_UNSPECIFIED, bios->bda_ega,
                     sizeof(bios->bda_ega), !save);
}

static void ia64_int10_state_dac(IA64Int10StateDac *dac, bool save)
{
    size_t i;

    if (save) {
        dac->mask = ia64_vga_readb(VGA_PEL_MSK);
        dac->index = ia64_vga_readb(VGA_PEL_IW);
        ia64_vga_writeb(VGA_PEL_IR, 0);
        for (i = 0; i < sizeof(dac->colors); i++) {
            dac->colors[i] = ia64_vga_readb(VGA_PEL_D);
        }
    } else {
        ia64_vga_writeb(VGA_PEL_MSK, dac->mask);
        ia64_vga_writeb(VGA_PEL_IW, 0);
        for (i = 0; i < sizeof(dac->colors); i++) {
            ia64_vga_writeb(VGA_PEL_D, dac->colors[i]);
        }
    }
    ia64_vga_writeb(VGA_PEL_IW, dac->index);
}

/*
 * The VBE interface while it shows a mode: all zero without one.  Enabling it
 * resets the registers after XRES..BPP.
 */
static void ia64_int10_state_dispi(uint8_t (*dispi)[2], bool save)
{
    static const uint8_t index[] = {
        VBE_DISPI_INDEX_XRES, VBE_DISPI_INDEX_YRES, VBE_DISPI_INDEX_BPP,
        VBE_DISPI_INDEX_ENABLE, VBE_DISPI_INDEX_BANK,
        VBE_DISPI_INDEX_VIRT_WIDTH, VBE_DISPI_INDEX_X_OFFSET,
        VBE_DISPI_INDEX_Y_OFFSET,
    };
    size_t i;

    QEMU_BUILD_BUG_ON(ARRAY_SIZE(index) !=
                      ARRAY_SIZE(((IA64Int10StateRegs *)0)->dispi));
    if (!((save ? ia64_vbe_read(VBE_DISPI_INDEX_ENABLE) :
           lduw_le_p(dispi[3])) & VBE_DISPI_ENABLED)) {
        return;
    }
    for (i = 0; i < G_N_ELEMENTS(index); i++) {
        if (save) {
            stw_le_p(dispi[i], ia64_vbe_read(index[i]) |
                     (index[i] == VBE_DISPI_INDEX_ENABLE ?
                      VBE_DISPI_NOCLEARMEM : 0));
        } else {
            ia64_vbe_write(index[i], lduw_le_p(dispi[i]));
        }
    }
}

/* The registers of a card that its mode sets write, the mode select last. */
static void ia64_int10_state_card(IA64VpcMachineState *s, uint8_t (*card)[4],
                                  bool save)
{
    static const uint32_t ati[] = {
        IA64_RV100_DAC_CNTL,
        IA64_RV100_CRTC_H_TOTAL_DISP, IA64_RV100_CRTC_H_SYNC_STRT_WID,
        IA64_RV100_CRTC_V_TOTAL_DISP, IA64_RV100_CRTC_V_SYNC_STRT_WID,
        IA64_RV100_CRTC_OFFSET, IA64_RV100_CRTC_OFFSET_CNTL,
        IA64_RV100_CRTC_PITCH, IA64_RV100_CRTC_EXT_CNTL,
        IA64_RV100_CRTC_GEN_CNTL,
    };
    static const uint32_t m64[] = {
        IA64_M64_DAC_CNTL,
        IA64_M64_CRTC_H_TOTAL_DISP, IA64_M64_CRTC_H_SYNC_STRT_WID,
        IA64_M64_CRTC_V_TOTAL_DISP, IA64_M64_CRTC_V_SYNC_STRT_WID,
        IA64_M64_CRTC_OFF_PITCH, IA64_M64_CONFIG_CNTL,
        IA64_M64_CRTC_GEN_CNTL,
    };
    static const uint8_t m64_pll[] = {
        IA64_M64_PLL_VCLK_POST_DIV, IA64_M64_PLL_EXT_CNTL,
        IA64_M64_PLL_VCLK3_FB_DIV,
    };
    static const uint32_t nv[] = {
        IA64_NV_PCRTC_START, IA64_NV_VPLL, IA64_NV_PLL_SELECT,
        IA64_NV_GENERAL_CONTROL,
    };
    uint8_t *bytes = card[ARRAY_SIZE(ati)];
    hwaddr regs = ia64_ati_regs(s);
    size_t i;

    QEMU_BUILD_BUG_ON(ARRAY_SIZE(ati) + 2 !=
                      ARRAY_SIZE(((IA64Int10StateRegs *)0)->card));
    if (ia64_int10_is_mach64(s)) {
        for (i = 0; i < G_N_ELEMENTS(m64_pll); i++) {
            if (save) {
                bytes[i] = ia64_m64_pll_read(m64_pll[i]);
            } else {
                ia64_m64_pll_write(m64_pll[i], bytes[i]);
            }
        }
        for (i = 0; i < G_N_ELEMENTS(m64); i++) {
            if (save) {
                stl_le_p(card[i], ia64_m64_read(m64[i]));
            } else {
                ia64_m64_write(m64[i], ldl_le_p(card[i]));
            }
        }
    } else if (ia64_int10_is_nv(s)) {
        uint8_t index = ia64_vga_readb(VGA_CRT_IC);

        for (i = 0; i < G_N_ELEMENTS(nv); i++) {
            if (save) {
                stl_le_p(card[i], ia64_nv15_read(s, nv[i]));
            } else {
                ia64_nv15_write(s, nv[i], ldl_le_p(card[i]));
            }
        }
        for (i = 0; i < G_N_ELEMENTS(ia64_nv15_ext); i++) {
            ia64_vga_writeb(VGA_CRT_IC, ia64_nv15_ext[i]);
            if (save) {
                bytes[i] = ia64_vga_readb(VGA_CRT_DC);
            } else {
                ia64_vga_writeb(VGA_CRT_DC, bytes[i]);
            }
        }
        ia64_vga_writeb(VGA_CRT_IC, index);
    } else if (regs) {
        uint32_t sel = ia64_rv100_read(regs, IA64_RV100_CLOCK_CNTL_INDEX);

        ia64_rv100_write(regs, IA64_RV100_CLOCK_CNTL_INDEX,
                         (sel & 0x300) | IA64_RV100_PPLL_DIV_3);
        if (save) {
            stl_le_p(bytes, ia64_rv100_read(regs, IA64_RV100_CLOCK_CNTL_DATA));
        } else {
            ia64_rv100_pll_write(regs, IA64_RV100_PPLL_DIV_3, ldl_le_p(bytes));
        }
        for (i = 0; i < G_N_ELEMENTS(ati); i++) {
            if (save) {
                stl_le_p(card[i], ia64_rv100_read(regs, ati[i]));
            } else {
                ia64_rv100_write(regs, ati[i], ldl_le_p(card[i]));
            }
        }
    }
}

/* False: the function or the states do not exist. */
static bool ia64_int10_save_restore(IA64VpcMachineState *s, uint8_t *state,
                                    uint32_t received)
{
    uint16_t states = s->int10_request.cx;
    uint8_t subfunction = ia64_int10_state_function(s);
    uint32_t bytes = ia64_int10_state_bytes(states);
    bool save = subfunction == 1;
    IA64Int10StateHardware *hw;
    IA64Int10StateBios *bios;
    IA64Int10StateDac *dac;
    IA64Int10StateRegs *regs;

    if ((states & ~IA64_INT10_STATE_ALL) || subfunction > 2 ||
        (subfunction == 2 && received != bytes)) {
        return false;
    }
    if (subfunction == 0) {
        s->int10_result.bx = DIV_ROUND_UP(bytes, 64);
        return true;
    }
    if (save) {
        ia64_int10_response_size(s, bytes);
        s->int10_result.di = s->int10_request.bx;
        state = s->int10_response;
    }

    hw = (IA64Int10StateHardware *)state;
    bios = (IA64Int10StateBios *)
        (state + ((states & IA64_INT10_STATE_HARDWARE) ? sizeof(*hw) : 0));
    dac = (IA64Int10StateDac *)
        ((uint8_t *)bios + ((states & IA64_INT10_STATE_BIOS) ?
                            sizeof(*bios) : 0));
    regs = (IA64Int10StateRegs *)
        ((uint8_t *)dac + ((states & IA64_INT10_STATE_DAC) ?
                           sizeof(*dac) : 0));

    /*
     * To restore, the display leaves its extended mode first, so that the VGA
     * registers take their values, and the palette comes after the width of
     * the DAC.
     */
    if (!save && (states & IA64_INT10_STATE_REGS)) {
        ia64_vbe_write(VBE_DISPI_INDEX_ENABLE, VBE_DISPI_DISABLED);
        ia64_ati_leave_ext(s);
        ia64_nv15_leave_ext(s);
    }
    if (states & IA64_INT10_STATE_HARDWARE) {
        ia64_int10_state_hardware(hw, save);
    }
    if (states & IA64_INT10_STATE_BIOS) {
        ia64_int10_state_bios(s, bios, save);
    }
    if (states & IA64_INT10_STATE_REGS) {
        /* A card's VGA mode select switches the VBE interface off. */
        ia64_int10_state_card(s, regs->card, save);
        ia64_int10_state_dispi(regs->dispi, save);
    }
    if (states & IA64_INT10_STATE_DAC) {
        ia64_int10_state_dac(dac, save);
    }
    return true;
}

/*
 * ATI Accelerator-BIOS INT 10h functions (BIOS prefix 0xA000, "VGA enabled").
 * The native Mach64 miniport calls these to obtain the card's configuration;
 * the function number is the low byte of AX.  The synthesised VBE handler does
 * not otherwise answer them, so without this the driver reports "Unable to
 * obtain configuration information for graphics card" and never brings up a
 * mode.  Contract from the ATI Mach64 SDK (M64BIOS.C long_query) and the
 * query_structure layout (Mach64 driver source amach1.h / SDK MAIN.H):
 *   0x08 BIOS_GET_QUERY_SIZE -> CX = header size in bytes, AH = 0.
 *   0x09 BIOS_QUERY          -> write the query_structure header to the buffer
 *                               at DX:BX (segment:offset), AH = 0.
 */
static void ia64_int10_ati_bios(IA64VpcMachineState *s)
{
    unsigned fn = s->int10_request.ax & 0xff;
    uint8_t *q;

    if (ia64_int10_is_mach64(s) && ia64_int10_mach64_bios(s, fn)) {
        return;
    }
    switch (fn) {
    case 0x08:  /* BIOS_GET_QUERY_SIZE */
        s->int10_result.cx = 0x20;              /* 32-byte header */
        s->int10_result.ax &= 0x00ff;           /* AH = 0: success */
        break;
    case 0x09:  /* BIOS_QUERY: deliver the header to DX:BX via the stub copy */
        ia64_int10_response_size(s, 0x20);
        q = s->int10_response;
        stw_le_p(q + 0x00, 0x20);               /* q_sizeof_struct */
        q[0x02] = 0x02;                         /* q_structure_rev */
        q[0x03] = 0x00;                         /* q_number_modes (header only) */
        stw_le_p(q + 0x04, 0x0000);             /* q_mode_offset */
        q[0x06] = 0x00;                         /* q_sizeof_mode */
        q[0x07] = 0x01;                         /* q_VGA_type: enabled */
        stw_le_p(q + 0x08, 0x4752);             /* q_asic_id (Rage XL) */
        q[0x0a] = 0x00;                         /* q_VGA_boundary */
        /*
         * q_memory_size is an INDEX into the miniport's video-RAM-size table,
         * NOT a byte/quarter-meg count.  The XP Rage XL miniport (atimpae.sys
         * .BiosQueryAdapter) rejects the whole query with
         * "Unable to obtain configuration information" (0xC1010003, event
         * DumpData UniqueId 0x106) when this index is >= 16, then falls back to
         * VgaSave.  Its table (ex_ulaVideoRamSize) maps 0->512K, 1->1M, 2->2M,
         * 3->4M, 4->6M, 5->8M, ... so 8 MiB of VRAM is index 5.
         */
        q[0x0b] = 0x05;                         /* q_memory_size: index 5 = 8MiB */
        q[0x0c] = 0x00;                         /* q_DAC_type: 0 = internal (CT) DAC */
        /*
         * q_memory_type, for the Rage XL (PRG-215R3 Table A-6, offset 0Dh):
         * bits 3:0 the CONFIG_STAT0 memory type (4 = SDRAM, 5 = SGRAM, 1:1),
         * bits 7:4 zero as the memory supports block write.  machext.c
         * answers the same.  The in-box ATI miniport indexes a 7-entry table
         * with the low bits (WSRV03 drivers/video/ms/ati/mini/query_cx.c:1077).
         */
        q[0x0d] = ia64_int10_is_mach64(s) ?
                  ia64_m64_read(IA64_M64_CONFIG_STAT0) & 0x07 : 0x05;
        q[0x0e] = 0x07;                         /* q_bus_type: BUS_PCI */
        q[0x0f] = 0x00;                         /* q_monitor_cntl */
        stw_le_p(q + 0x10, ia64_int10_fb_base(s) >> 20); /* q_aperture_addr (MiB) */
        q[0x12] = 0x02;                         /* q_aperture_cfg: 8MiB linear */
        q[0x13] = 0x2f;                         /* colour depths 565/555/RGB/BGR/RGBA */
        s->int10_result.es = s->int10_request.dx;
        s->int10_result.di = s->int10_request.bx;
        s->int10_result.ax &= 0x00ff;           /* AH = 0: success */
        break;
    default:
        /* Acknowledge other ATI functions (e.g. 0x14) as success no-ops. */
        s->int10_result.ax &= 0x00ff;
        break;
    }
}

static void ia64_int10_execute(IA64VpcMachineState *s)
{
    uint16_t current_mode;
    uint32_t received = s->int10_response_offset;
    uint8_t state[sizeof(s->int10_response)];

    memcpy(state, s->int10_response, sizeof(state));
    s->int10_result = s->int10_request;
    ia64_int10_response_clear(s);

    if (getenv("IA64_INT10_TRACE")) {
        bool handled = (s->int10_request.ax & 0xff00) == 0x4f00 ||
                       (s->int10_request.ax >> 8) == 0x00 ||
                       (s->int10_request.ax >> 8) == 0x0f ||
                       (s->int10_request.ax >> 8) == 0x1a ||
                       (s->int10_request.ax >> 8) == 0x1c ||
                       (s->int10_request.ax >> 8) == 0xa0;
        fprintf(stderr, "int10: ax=%04x bx=%04x cx=%04x dx=%04x di=%04x "
                "es=%04x%s\n", s->int10_request.ax, s->int10_request.bx,
                s->int10_request.cx, s->int10_request.dx, s->int10_request.di,
                s->int10_request.es, handled ? "" : "  [UNHANDLED]");
    }

    if ((s->int10_request.ax & 0xff00) == 0xa000) {
        ia64_int10_ati_bios(s);
        return;
    }

    if ((s->int10_request.ax & 0xff00) == 0x4f00) {
        switch (s->int10_request.ax & 0xff) {
        case 0x00:
            ia64_int10_controller_info(s);
            return;
        case 0x01:
            ia64_int10_mode_info(s);
            return;
        case 0x02:
            ia64_int10_set_mode(s);
            return;
        case 0x03:
            ia64_int10_current_mode(s, &current_mode);
            s->int10_result.bx = current_mode;
            ia64_int10_vbe_success(s);
            return;
        case 0x04:
            if (ia64_int10_save_restore(s, state, received)) {
                ia64_int10_vbe_success(s);
            } else {
                ia64_int10_vbe_failure(s);
            }
            return;
        case 0x05:
            ia64_int10_window_control(s);
            return;
        case 0x06:
            ia64_int10_scanline(s);
            return;
        case 0x07:
            ia64_int10_display_start(s);
            return;
        case 0x08:
            ia64_int10_dac_format(s);
            return;
        case 0x09:
            ia64_int10_palette(s, received);
            return;
        case 0x10:
            ia64_int10_dpms(s);
            return;
        case 0x15:
            ia64_int10_ddc(s);
            return;
        default:
            ia64_int10_vbe_unsupported(s);
            return;
        }
    }

    switch (s->int10_request.ax >> 8) {
    case 0x00:
        ia64_int10_set_legacy_mode(s, s->int10_request.ax);
        break;
    case 0x0f:
        if (ia64_vbe_read(VBE_DISPI_INDEX_ENABLE) & VBE_DISPI_ENABLED) {
            s->int10_result.ax = 80 << 8 | 3;
        } else {
            s->int10_result.ax = (uint16_t)s->int10_legacy_columns << 8 |
                                 s->int10_legacy_mode;
        }
        s->int10_result.bx &= 0x00ff;
        break;
    case 0x1a:
        if ((s->int10_request.ax & 0xff) == 0) {
            s->int10_result.ax = 0x001a;
            s->int10_result.bx = 0x0008;
        }
        break;
    case 0x1c:
        if (ia64_int10_save_restore(s, state, received)) {
            s->int10_result.ax = 0x1c1c;
        }
        break;
    default:
        break;
    }
}

static uint64_t ia64_int10_io_read(void *opaque, hwaddr addr, unsigned size)
{
    IA64VpcMachineState *s = opaque;
    unsigned reg = addr >> 1;

    if (size != 2 || (addr & 1)) {
        return 0xffff;
    }
    switch (reg) {
    case IA64_INT10_REG_AX:
        return s->int10_result.ax;
    case IA64_INT10_REG_BX:
        return s->int10_result.bx;
    case IA64_INT10_REG_CX:
        return s->int10_result.cx;
    case IA64_INT10_REG_DX:
        return s->int10_result.dx;
    case IA64_INT10_REG_DI:
        return ia64_int10_pending(s) && ia64_int10_is_save_restore(s) ?
               s->int10_request.bx : s->int10_result.di;
    case IA64_INT10_REG_ES:
        return s->int10_result.es;
    case IA64_INT10_REG_EXEC:
        return (ia64_int10_pending(s) ? ia64_int10_request_bytes(s) :
                s->int10_response_length) / 2;
    case IA64_INT10_REG_DATA:
        if (s->int10_response_offset < s->int10_response_length) {
            uint16_t value = s->int10_request.ax == 0x4f09 ?
                             ia64_int10_palette_read(s) :
                             lduw_le_p(s->int10_response +
                                       s->int10_response_offset);

            s->int10_response_offset += 2;
            return value;
        }
        return 0;
    default:
        return 0xffff;
    }
}

static void ia64_int10_io_write(void *opaque, hwaddr addr, uint64_t value,
                                unsigned size)
{
    IA64VpcMachineState *s = opaque;
    unsigned reg = addr >> 1;

    if (size != 2 || (addr & 1)) {
        return;
    }
    switch (reg) {
    case IA64_INT10_REG_AX:
        s->int10_request.ax = value;
        s->int10_result.ax = value;
        ia64_int10_response_clear(s);
        s->int10_input_signature = 0;
        s->int10_input_signature_words = 0;
        break;
    case IA64_INT10_REG_BX:
        s->int10_request.bx = value;
        break;
    case IA64_INT10_REG_CX:
        s->int10_request.cx = value;
        break;
    case IA64_INT10_REG_DX:
        s->int10_request.dx = value;
        break;
    case IA64_INT10_REG_DI:
        s->int10_request.di = value;
        break;
    case IA64_INT10_REG_ES:
        s->int10_request.es = value;
        break;
    case IA64_INT10_REG_EXEC:
        if ((uint16_t)value == IA64_INT10_TRIGGER) {
            ia64_int10_execute(s);
        }
        break;
    case IA64_INT10_REG_DATA:
        if (s->int10_request.ax == 0x4f09) {
            if (ia64_int10_pending(s) &&
                s->int10_response_offset < ia64_int10_request_bytes(s)) {
                ia64_int10_palette_write(s, value);
            }
        } else if (ia64_int10_is_save_restore(s)) {
            if (ia64_int10_pending(s) &&
                s->int10_response_offset < ia64_int10_request_bytes(s)) {
                stw_le_p(s->int10_response + s->int10_response_offset, value);
                s->int10_response_offset += 2;
            }
        } else if (s->int10_input_signature_words < 2) {
            s->int10_input_signature |=
                (uint32_t)(uint16_t)value <<
                (s->int10_input_signature_words * 16);
            s->int10_input_signature_words++;
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps ia64_int10_io_ops = {
    .read = ia64_int10_io_read,
    .write = ia64_int10_io_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 2,
        .max_access_size = 2,
        .unaligned = false,
    },
    .impl = {
        .min_access_size = 2,
        .max_access_size = 2,
        .unaligned = false,
    },
};

/*
 * The ATI BIOS header and PLL info block as the Rage 128 miniport
 * (ati2mpaa) consumes them.  Traced from the driver on both firmwares: it
 * copies 82 bytes of header, follows header+14h to a 12-byte table and
 * header+30h to the PLL block, and reads 50 (32h) bytes of the latter:
 * +08h XCLK, +0Ah a second clock, +0Eh reference frequency, +10h reference
 * divider, +12h/+16h the PLL range, +22h a 32-bit clock limit and +2Eh/+30h
 * a 16-bit pair it recombines into another.  A block that stops at +20h
 * leaves the last three as whatever follows it in the image - which is why
 * the 2 KB synthetic image "worked" (its PCIR structure supplied non-zero
 * bytes) while the CSM-shadowed PCI ROM did not (zero padding): the memory
 * clock came out as 0 and every mode-set was refused.  Both builders now
 * publish the full block; the table pointer at +14h aims at the zeroed
 * header itself (12 bytes of zeros are all the driver needs from it).
 * Values are in the 10 kHz units of the Rage 128 BIOS interface.
 */
#define IA64_ATI_HDR_SIZE  0x40U
#define IA64_ATI_PLL_SIZE  0x32U

static bool ia64_ati_is_rage128(uint16_t device)
{
    return device == IA64_ATI_RAGE128_PF_ID ||
           device == IA64_ATI_RAGE128_RF_ID ||
           device == IA64_ATI_RAGE128_RE_ID;
}

static void ia64_ati_write_bios_tables(uint8_t *rom, uint32_t hdr, uint32_t pll,
                                       uint16_t device)
{
    uint32_t max = device == IA64_ATI_RAGE128_RF_ID ||
                   device == IA64_ATI_RAGE128_RE_ID ?
                   IA64_ATI_GL_PLL_MAX_FREQ : IA64_ATI_PLL_MAX_FREQ;

    memset(rom + hdr, 0, IA64_ATI_HDR_SIZE);
    memset(rom + pll, 0, IA64_ATI_PLL_SIZE);
    stw_le_p(rom + hdr + 0x14, hdr);
    stw_le_p(rom + hdr + 0x30, pll);
    stw_le_p(rom + pll + 0x08, IA64_ATI_PLL_XCLK);
    stw_le_p(rom + pll + 0x0a, IA64_ATI_PLL_XCLK);
    stw_le_p(rom + pll + 0x0e, IA64_ATI_PLL_REFERENCE_FREQ);
    stw_le_p(rom + pll + 0x10, IA64_ATI_PLL_REFERENCE_DIV);
    stl_le_p(rom + pll + 0x12, IA64_ATI_PLL_MIN_FREQ);
    stl_le_p(rom + pll + 0x16, max);
    stl_le_p(rom + pll + 0x22, max);
    stw_le_p(rom + pll + 0x2e, max & 0xffffU);
    stw_le_p(rom + pll + 0x30, max >> 16);
}

/*
 * The Radeon legacy BIOS tables, laid out as Linux radeon_combios.c and
 * XFree86 4.3 radeon_driver.c read them: the header's byte at +06h bounds
 * the table pointers it holds (combios_get_table_offset), +30h points to the
 * PLL block and +50h to the connector table; a pointer not named here
 * stays 0, "no table".  PLL block (radeon_combios_get_clock_info; XFree86 and
 * radeonfb take +08h as the engine and +0Ah as the memory clock): +0Eh
 * reference, +10h reference divider, +12h/+16h pixel PLL range, then the
 * system PLL (+1Ah..+22h) and memory PLL (+26h..+2Eh) in the same order.
 * The connector table (radeon_get_legacy_connector_info, radeonfb
 * radeon_parse_connector_info) lists one chip with one connector: the MP
 * card's VGA connector, CRT on the primary DAC, DDC on GPIO_VGA_DDC
 * (DDC_VGA; the line is not measured, provisional).
 *
 * The init tables a driver runs on a card it initialises itself
 * (radeon_combios_asic_init; ati2mtag's CAIL NoBios path does so on IA-64
 * whatever the POST state): ASIC_INIT_1 (+0Ch), PLL_INIT (+46h) and
 * ASIC_INIT_2 (+4Eh) share one empty table, a 0000h terminator, since the
 * model needs no register set up.  ati2mtag reads the byte before an init
 * table first and skips the table when it is 0
 * (R100cailNoBiosExtendedRegisterInitialization).  MEM_CONFIG (+48h,
 * radeon_combios.c combios_write_ram_size): revision 0 at table-1, then
 * (size, MEM_CNTL[15:8]) pairs and a 0; size counts 2 MB steps (Linux
 * doubles it for a mapping other than 25h, ati2mtag takes the step from
 * table-2), so 8 is the 16 MB of §1 and 03h is the model's MEM_CNTL; the
 * RAM reset table two bytes after the terminator is empty (FFh).  Linux
 * skips those two bytes; ati2mtag reads them as a header and starts at the
 * table only when the first is not 0 (RV100cail_vResetSGRAM, RVA EB960),
 * else it takes the header and the 100 bytes after it as [byte][word]
 * entries, and a 0Fh among them restarts the walk after each failed
 * MC_STATUS wait.  Its second byte must not exceed 1, or the driver skips
 * the memory sizing (Radeoncail_boolReadSgramResetTable, RVA E8000).
 *
 * The header size, the table revisions, the system and memory PLL values
 * and the memory table bytes are provisional.
 */
#define IA64_RADEON_HDR_SIZE     0x80U
#define IA64_RADEON_PLL          0x80U
#define IA64_RADEON_PLL_SIZE     0x40U
#define IA64_RADEON_CONN         0xc0U
#define IA64_RADEON_INIT         0xcaU
#define IA64_RADEON_MEM          0xd0U
#define IA64_RADEON_TABLES_SIZE  0xd8U
#define IA64_RADEON_CONN_CRT_VGA_DDC ((2U << 12) | (3U << 8))

static void ia64_ati_write_radeon_tables(uint8_t *rom, uint32_t hdr)
{
    uint8_t *pll = rom + hdr + IA64_RADEON_PLL;
    uint8_t *conn = rom + hdr + IA64_RADEON_CONN;

    memset(rom + hdr, 0, IA64_RADEON_TABLES_SIZE);
    /*
     * The header's first byte: its meaning is not known, but ati2mtag's
     * bGcoGetBiosInfo stops before the PLL block unless it is above 1, and
     * a real BIOS passes there.  2, provisional.
     */
    rom[hdr + 0x00] = 2;
    rom[hdr + 0x06] = IA64_RADEON_HDR_SIZE;
    stw_le_p(rom + hdr + 0x30, hdr + IA64_RADEON_PLL);
    stw_le_p(rom + hdr + 0x50, hdr + IA64_RADEON_CONN);

    stw_le_p(pll + 0x08, IA64_RV100_XCLK);
    stw_le_p(pll + 0x0a, IA64_RV100_XCLK);
    stw_le_p(pll + 0x0e, IA64_RV100_PLL_REFERENCE_FREQ);
    stw_le_p(pll + 0x10, IA64_RV100_PLL_REFERENCE_DIV);
    stl_le_p(pll + 0x12, IA64_RV100_PLL_MIN_FREQ);
    stl_le_p(pll + 0x16, IA64_RV100_PLL_MAX_FREQ);
    stw_le_p(pll + 0x1a, IA64_RV100_PLL_REFERENCE_FREQ);
    stw_le_p(pll + 0x1c, IA64_RV100_SPLL_REFERENCE_DIV);
    stl_le_p(pll + 0x1e, IA64_RV100_PLL_MIN_FREQ);
    stl_le_p(pll + 0x22, IA64_RV100_PLL_MAX_FREQ);
    stw_le_p(pll + 0x26, IA64_RV100_PLL_REFERENCE_FREQ);
    stw_le_p(pll + 0x28, IA64_RV100_SPLL_REFERENCE_DIV);
    stl_le_p(pll + 0x2a, IA64_RV100_PLL_MIN_FREQ);
    stl_le_p(pll + 0x2e, IA64_RV100_PLL_MAX_FREQ);

    conn[0] = 1U << 4;
    conn[1] = 1U;
    stw_le_p(conn + 2, IA64_RADEON_CONN_CRT_VGA_DDC);

    stw_le_p(rom + hdr + 0x0c, hdr + IA64_RADEON_INIT);
    stw_le_p(rom + hdr + 0x46, hdr + IA64_RADEON_INIT);
    stw_le_p(rom + hdr + 0x4e, hdr + IA64_RADEON_INIT);

    stw_le_p(rom + hdr + 0x48, hdr + IA64_RADEON_MEM);
    rom[hdr + IA64_RADEON_MEM - 2] = 2;
    rom[hdr + IA64_RADEON_MEM] = 8;
    rom[hdr + IA64_RADEON_MEM + 1] = 0x03;
    rom[hdr + IA64_RADEON_MEM + 3] = 1;
    rom[hdr + IA64_RADEON_MEM + 5] = 0xff;
}

static void ia64_int10_install_ati_bios_info(uint8_t *rom,
                                             uint16_t vendor,
                                             uint16_t device)
{
    if (vendor != IA64_ATI_VENDOR_ID) {
        return;
    }

    /*
     * ATI's drivers locate and validate the video BIOS by the ROM signature
     * " 761295520" at 30h before following the pointer chain at 48h.  All
     * three retail Rage 128 Pro dumps carry it there.  Windows Whistler
     * build 2462's miniport (ati2mpaa.sys, "RAGE128/128PRO Miniport Driver
     * VersionR128.121") embeds the string and bugchecks 0x1E dereferencing
     * the NULL table pointer it is left with when the signature is absent.
     *
     * The Server 2003 (build 3790) inbox *mach64* miniport (ati2mpad.sys)
     * needs it too: its GetVgaEnabledRomImage (RVA 0xDDC60) scans the first
     * 256 bytes of the C0000h shadow for "761295520" (VideoPortScanRom,
     * WSRV03 drivers/video/ms/port/videoprt.c:5985) and, when absent,
     * returns a NULL RomImage that RageProEnable->InitializeBiosInfoStructure
     * dereferences unchecked at base+78h -> STOP 0x8E in
     * videoprt!VideoPortReadRegisterBufferUchar.  So the signature is
     * published for every ATI adapter, not just Rage128.
     */
    memcpy(rom + IA64_INT10_ROM_ATI_SIG_OFFSET, " 761295520", 10);

    if (device == IA64_ATI_RV100_ID) {
        /*
         * Without a header ati2mtag takes the one at 0: its PLL pointer
         * (+30h) is then the signature's " 7", 3720h, outside the 800h it
         * maps, and the read faults (STOP 0x50, rv100-plan M1).
         */
        stw_le_p(rom + 0x48, IA64_INT10_ROM_RADEON_OFFSET);
        ia64_ati_write_radeon_tables(rom, IA64_INT10_ROM_RADEON_OFFSET);
        return;
    }

    if (!ia64_ati_is_rage128(device)) {
        /*
         * mach64 (DEV_4752 Rage XL): do not publish the Rage128-format
         * header/PLL block below.  The mach64 miniports (XP atimpae.sys,
         * 2003 ati2mpad.sys) do follow word 48h, but into the mach64 ROM
         * table, whose clock table pointer is at +10h and whose +30h is the
         * TV-out word, not a PLL pointer.  This stub leaves 48h zero and
         * answers the A009 INT 10h query (ia64_int10_ati_bios) instead.
         */
        return;
    }

    /*
     * Native Rage128 drivers follow the legacy ATI BIOS pointer chain at
     * 48h to obtain PLL limits.  A generic VBE ROM which only has a valid
     * 55AAh header is otherwise mistaken for an ATI BIOS, and the driver
     * interprets executable bytes as clock values.  Publish the small,
     * device-specific data block expected by those drivers while keeping
     * all video services in the generic INT 10h implementation.
     *
     * Values use the units defined by the Rage128 BIOS interface: clocks
     * are in 10 kHz units.  They match the range supported by QEMU's
     * Rage128-compatible display model and its existing VGA BIOS.
     */
    stw_le_p(rom + 0x48, IA64_INT10_ROM_ATI_HEADER_OFFSET);
    ia64_ati_write_bios_tables(rom, IA64_INT10_ROM_ATI_HEADER_OFFSET,
                               IA64_INT10_ROM_ATI_PLL_OFFSET, device);
}

static void ia64_vpc_install_int10(IA64VpcMachineState *s)
{
    uint8_t rom[IA64_INT10_ROM_SIZE] = { 0 };
    uint8_t vector[4];
    uint8_t checksum = 0;
    uint16_t vendor = pci_get_word(s->vga_dev->config + PCI_VENDOR_ID);
    uint16_t device = pci_get_word(s->vga_dev->config + PCI_DEVICE_ID);
    size_t i;

    g_assert(IA64_INT10_ROM_ATI_SIG_OFFSET + 10 <= 0x48);
    g_assert(IA64_INT10_ROM_PCIR_OFFSET + 0x18 <=
             IA64_INT10_ROM_ATI_HEADER_OFFSET);
    g_assert(IA64_INT10_ROM_ATI_HEADER_OFFSET + IA64_ATI_HDR_SIZE <=
             IA64_INT10_ROM_ATI_PLL_OFFSET);
    g_assert(IA64_INT10_ROM_ATI_PLL_OFFSET + IA64_ATI_PLL_SIZE <=
             IA64_INT10_ROM_HANDLER_OFFSET);
    g_assert(IA64_INT10_ROM_HANDLER_OFFSET +
             sizeof(ia64_int10_handler) <= IA64_INT10_ROM_OEM_OFFSET);
    g_assert(IA64_INT10_ROM_OEM_OFFSET + sizeof(ia64_vbe_oem) <=
             IA64_INT10_ROM_VENDOR_OFFSET);
    g_assert(IA64_INT10_ROM_VENDOR_OFFSET + sizeof(ia64_vbe_vendor) <=
             IA64_INT10_ROM_PRODUCT_OFFSET);
    g_assert(IA64_INT10_ROM_PRODUCT_OFFSET + sizeof(ia64_vbe_product) <=
             IA64_INT10_ROM_REVISION_OFFSET);
    g_assert(IA64_INT10_ROM_REVISION_OFFSET + sizeof(ia64_vbe_revision) <=
             IA64_INT10_ROM_MODES_OFFSET);
    g_assert(IA64_INT10_ROM_MODES_OFFSET +
             (G_N_ELEMENTS(ia64_vbe_modes) + 1) * 2 + 20 <=
             IA64_INT10_ROM_RADEON_OFFSET);
    g_assert(IA64_INT10_ROM_RADEON_OFFSET + IA64_RADEON_TABLES_SIZE <
             sizeof(rom));
    rom[0] = 0x55;
    rom[1] = 0xaa;
    rom[2] = IA64_INT10_ROM_SIZE / 512;
    memcpy(rom + 3, ia64_int10_rom_init, sizeof(ia64_int10_rom_init));

    /*
     * Keep PCIR away from the legacy ATI BIOS pointer at 48h.  Both fields
     * are consumed by real drivers and ROM validators.
     */
    stw_le_p(rom + 0x18, IA64_INT10_ROM_PCIR_OFFSET);
    memcpy(rom + IA64_INT10_ROM_PCIR_OFFSET, "PCIR", 4);
    stw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 0x04, vendor);
    stw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 0x06, device);
    stw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 0x08, 0);
    stw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 0x0a, 0x18);
    rom[IA64_INT10_ROM_PCIR_OFFSET + 0x0c] = 0;
    rom[IA64_INT10_ROM_PCIR_OFFSET + 0x0d] = 0;
    rom[IA64_INT10_ROM_PCIR_OFFSET + 0x0e] = 0;
    rom[IA64_INT10_ROM_PCIR_OFFSET + 0x0f] =
        PCI_CLASS_DISPLAY_VGA >> 8;
    stw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 0x10,
             IA64_INT10_ROM_SIZE / 512);
    stw_le_p(rom + IA64_INT10_ROM_PCIR_OFFSET + 0x12, 0x0100);
    rom[IA64_INT10_ROM_PCIR_OFFSET + 0x14] = 0;
    rom[IA64_INT10_ROM_PCIR_OFFSET + 0x15] = 0x80;
    ia64_int10_install_ati_bios_info(rom, vendor, device);
    memcpy(rom + IA64_INT10_ROM_HANDLER_OFFSET, ia64_int10_handler,
           sizeof(ia64_int10_handler));
    memcpy(rom + IA64_INT10_ROM_OEM_OFFSET,
           ia64_vbe_oem, sizeof(ia64_vbe_oem));
    memcpy(rom + IA64_INT10_ROM_VENDOR_OFFSET,
           ia64_vbe_vendor, sizeof(ia64_vbe_vendor));
    memcpy(rom + IA64_INT10_ROM_PRODUCT_OFFSET,
           ia64_vbe_product, sizeof(ia64_vbe_product));
    memcpy(rom + IA64_INT10_ROM_REVISION_OFFSET,
           ia64_vbe_revision, sizeof(ia64_vbe_revision));
    for (i = 0; i < G_N_ELEMENTS(ia64_vbe_modes); i++) {
        stw_le_p(rom + IA64_INT10_ROM_MODES_OFFSET + i * 2,
                 ia64_vbe_modes[i].number);
    }
    stw_le_p(rom + IA64_INT10_ROM_MODES_OFFSET +
             G_N_ELEMENTS(ia64_vbe_modes) * 2, 0xffff);
    g_assert(IA64_INT10_ROM_MODES_OFFSET + (G_N_ELEMENTS(ia64_vbe_modes) + 1) * 2 +
             20 < sizeof(rom) - 1);
    memcpy(rom + IA64_INT10_ROM_MODES_OFFSET + (G_N_ELEMENTS(ia64_vbe_modes) + 1) * 2,
           "QEMU IA64 VBE INT10", 20);

    for (i = 0; i < sizeof(rom) - 1; i++) {
        checksum += rom[i];
    }
    rom[sizeof(rom) - 1] = -checksum;
    physical_memory_write(IA64_INT10_ROM_BASE, rom, sizeof(rom));

    /*
     * Keep the interrupt entry inside its option ROM.  In addition to being
     * the conventional PC BIOS layout, Windows videoprt validates that the
     * INT 10h vector resolves into the C0000h-CFFFFh video-ROM window before
     * it enables its x86 BIOS emulator.
     */
    stw_le_p(vector, IA64_INT10_ROM_HANDLER_OFFSET);
    stw_le_p(vector + 2, IA64_INT10_ROM_BASE >> 4);
    physical_memory_write(IA64_INT10_VECTOR_ADDR, vector, sizeof(vector));
}

static void ia64_vpc_reset_int10(IA64VpcMachineState *s)
{
    memset(&s->int10_request, 0, sizeof(s->int10_request));
    memset(&s->int10_result, 0, sizeof(s->int10_result));
    s->int10_input_signature = 0;
    s->int10_input_signature_words = 0;
    ia64_int10_response_clear(s);
    s->int10_dpms_state = 0;
    s->int10_legacy_mode = 3;
    s->int10_legacy_columns = 80;
    ia64_vpc_install_int10(s);
}

static void ia64_vpc_init_int10(IA64VpcMachineState *s,
                                MemoryRegion *pci_io)
{
    memory_region_init_io(&s->int10_pci_io, OBJECT(s),
                          &ia64_int10_io_ops, s,
                          "ia64-vpc.int10-pci-io", IA64_INT10_IO_SIZE);
    memory_region_add_subregion(pci_io, IA64_INT10_IO_BASE,
                                &s->int10_pci_io);
    ia64_vpc_reset_int10(s);
}
#endif

static char *ia64_vpc_get_nvram(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return g_strdup(s->nvram_path ?: "none");
}

/* nvram=<file> persists the flash; none (or auto, accepted) keeps it volatile. */
static void ia64_vpc_set_nvram(Object *obj, const char *value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    g_free(s->nvram_path);
    s->nvram_path = g_strcmp0(value, "auto") == 0 ||
                    g_strcmp0(value, "none") == 0 || value[0] == '\0' ?
                    NULL : g_strdup(value);
}

typedef struct IA64VpcCompatDefault {
    const char *driver;
    const char *property;
    const char *value;
} IA64VpcCompatDefault;

static const IA64VpcCompatDefault ia64_vpc_compat_defaults[] = {
    /*
     * Some IA-64 USB hub drivers use an alignment-requiring 32-bit load for
     * packed extended-property descriptors.  Do not expose the optional
     * selective-suspend property on HID input devices.
     */
    { "usb-kbd", "msos-desc", "off" },
    { "usb-mouse", "msos-desc", "off" },
    { "usb-tablet", "msos-desc", "off" },
    /*
     * Render the RAGE 128 hardware cursor into the framebuffer rather than as
     * a host overlay.  The chip has no hotspot register -- the driver bakes the
     * hotspot into CUR_HORZ_VERT_POSN/_OFF -- so a host overlay (which needs an
     * explicit hotspot) cannot place arbitrary cursors correctly: Windows XP
     * drives the hardware cursor at 8bpp and the overlay landed ~10px off, and
     * a per-cursor hotspot guess only works for the arrow, not centre-hotspot
     * cursors (I-beam, hourglass).  Compositing reproduces the exact hardware
     * pixels at the exact hardware position, so every cursor type is correct.
     */
    { "ati-vga", "guest_hwcursor", "on" },
    /* Same reasoning for the Mach64 hardware cursor. */
    { "mach64-vga", "guest_hwcursor", "on" },
};

void ia64_vpc_add_compat_defaults(MachineClass *mc)
{
    size_t i;

    for (i = 0; i < G_N_ELEMENTS(ia64_vpc_compat_defaults); i++) {
        const IA64VpcCompatDefault *value = &ia64_vpc_compat_defaults[i];
        GlobalProperty *property = g_new0(GlobalProperty, 1);

        property->driver = value->driver;
        property->property = value->property;
        property->value = value->value;
        g_ptr_array_add(mc->compat_props, property);
    }
}



static uint64_t ia64_vpc_fw_base(IA64VpcMachineState *s, uint64_t ram_size)
{
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);

    return s->fw_relocate ? IA64_FW_IMAGE_BASE_FOR(ram_size, imc->low_ram_top)
                          : IA64_FW_LINK_BASE;
}

static bool ia64_vpc_get_fw_relocate(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->fw_relocate;
}

static void ia64_vpc_set_fw_relocate(Object *obj, bool value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    s->fw_relocate = value;
}

static bool ia64_vpc_get_i8042(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->i8042_enabled;
}

static void ia64_vpc_set_i8042(Object *obj, bool value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

#ifndef CONFIG_IA64_VPC_PS2
    if (value) {
        error_setg(errp, "i8042 support is not present in this build");
        return;
    }
#else
    (void)errp;
#endif

    s->i8042_enabled = value;
}

static bool ia64_vpc_get_ahci(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->ahci_enabled;
}

static void ia64_vpc_set_ahci(Object *obj, bool value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

#ifndef CONFIG_IA64_VPC_STORAGE
    if (value) {
        error_setg(errp, "AHCI support is not present in this build");
        return;
    }
#else
    (void)errp;
#endif

    s->ahci_enabled = value;
}

static bool ia64_vpc_get_audio(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->audio_enabled;
}

static void ia64_vpc_set_audio(Object *obj, bool value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

#ifndef CONFIG_IA64_VPC_AUDIO
    if (value) {
        error_setg(errp, "audio support is not present in this build");
        return;
    }
#else
    (void)errp;
#endif

    s->audio_enabled = value;
}

static const char *const ia64_vpc_scsi_names[IA64_VPC_SCSI__MAX] = {
    [IA64_VPC_SCSI_NONE] = "none",
    [IA64_VPC_SCSI_LSI53C895A] = "lsi53c895a",
    [IA64_VPC_SCSI_ISP12160] = "isp12160",
    [IA64_VPC_SCSI_LSI53C1030] = "lsi53c1030",
};

static char *ia64_vpc_get_scsi(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return g_strdup(ia64_vpc_scsi_names[s->scsi_model]);
}

static void ia64_vpc_set_scsi(Object *obj, const char *value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);
    uint32_t models = IA64_VPC_MACHINE_GET_CLASS(s)->scsi_models;
    g_autoptr(GString) choices = g_string_new(NULL);
    unsigned int i;

    for (i = 0; i < IA64_VPC_SCSI__MAX; i++) {
        if (models & (1U << i)) {
            if (g_strcmp0(value, ia64_vpc_scsi_names[i]) == 0) {
                break;
            }
            g_string_append_printf(choices, "%s%s", choices->len ? ", " : "",
                                   ia64_vpc_scsi_names[i]);
        }
    }
    if (i == IA64_VPC_SCSI__MAX) {
        error_setg(errp, "scsi=%s: this board seats one of %s", value,
                   choices->str);
        return;
    }
#ifndef CONFIG_IA64_VPC_STORAGE
    if (i != IA64_VPC_SCSI_NONE) {
        error_setg(errp, "SCSI support is not present in this build");
        return;
    }
#endif
    s->scsi_model = i;
}

static bool ia64_vpc_get_ide(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->ide_enabled;
}

static void ia64_vpc_set_ide(Object *obj, bool value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

#ifndef CONFIG_IA64_VPC_STORAGE
    if (value) {
        error_setg(errp, "IDE support is not present in this build");
        return;
    }
#else
    (void)errp;
#endif

    s->ide_enabled = value;
}

static bool ia64_vpc_get_agp(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->agp_enabled;
}

static void ia64_vpc_set_agp(Object *obj, bool value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    s->agp_enabled = value;
    s->agp_set = true;
}

static bool ia64_vpc_get_firmware_ide_dma(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return s->firmware_ide_dma;
}

static void ia64_vpc_set_firmware_ide_dma(Object *obj, bool value,
                                          Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

#ifndef CONFIG_IA64_VPC_STORAGE
    if (value) {
        error_setg(errp,
                   "firmware IDE DMA support is not present in this build");
        return;
    }
#else
    (void)errp;
#endif

    s->firmware_ide_dma = value;
}

static const struct {
    const char *name;
    uint64_t bit;
} ia64_vpc_fw_quirks[] = {
    { "split-page",          IA64_FW_QUIRK_LOADER_SPLIT_PAGE },
    { "low-boundaries",      IA64_FW_QUIRK_LOW_BOUNDARIES },
    { "low-anchor",          IA64_FW_QUIRK_LOW_ANCHOR },
    { "anchor-version-sniff", IA64_FW_QUIRK_ANCHOR_VERSION_SNIFF },
    { "2g-scratch",          IA64_FW_QUIRK_SCRATCH_2G },
    { "acpi-low-island",     IA64_FW_QUIRK_ACPI_LOW_ISLAND },
};

/*
 * Quirks disabled by default (re-enable any of them with fw-quirks=+name):
 *  - acpi-low-island (0c5b748): ACPI staging sits in the RAM-top firmware
 *    block, validated on 2462/XP2600/XP2002-installer/checked-3790.
 *  - 2g-scratch (fd54528): the XP 2600 SMP deadlock it once papered over
 *    no longer reproduces with the page removed.
 *  - low-boundaries (5f8c24a): with the firmware image out of low RAM
 *    (55e553d) the 32/48/64/80 MB no-coalesce boundaries' motivating lanes
 *    (XP 2600 ntoskrnl-missing class; 2003 SP1 installer error 16) pass
 *    without them.
 *  - low-anchor + anchor-version-sniff (980ef84): the XP-era
 *    MiInitMachineDependent reset class no longer fires without them.
 *    With the sniff gone the map is no longer guest-build-specific.
 *
 *  NOT retired: split-page - without it the XP 2002 installer's loader heap
 *  grows past the kernel's [16, 64) MB loader-TR coverage (WXPSP1
 *  base/boot/lib/blmemory.c:927) and MiConvertToLoaderVirtual bugchecks
 *  0x1A (WXPSP1 base/ntos/mm/ia64/initia64.c:2425).
 */
#define IA64_VPC_FW_QUIRK_DEFAULT_DISABLE \
    (IA64_FW_QUIRK_ACPI_LOW_ISLAND | IA64_FW_QUIRK_SCRATCH_2G | \
     IA64_FW_QUIRK_LOW_BOUNDARIES | IA64_FW_QUIRK_LOW_ANCHOR | \
     IA64_FW_QUIRK_ANCHOR_VERSION_SNIFF)

static char *ia64_vpc_get_fw_quirks(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);
    GString *out = g_string_new(NULL);
    size_t i;

    (void)errp;
    for (i = 0; i < ARRAY_SIZE(ia64_vpc_fw_quirks); i++) {
        if (s->fw_map_quirk_disable & ia64_vpc_fw_quirks[i].bit) {
            if (out->len != 0) {
                g_string_append_c(out, ',');
            }
            g_string_append_c(out, '-');
            g_string_append(out, ia64_vpc_fw_quirks[i].name);
        }
    }
    if (out->len == 0) {
        g_string_append(out, "default");
    }
    return g_string_free(out, false);
}

static void ia64_vpc_set_fw_quirks(Object *obj, const char *value,
                                   Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);
    uint64_t disable = s->fw_map_quirk_disable;
    /*
     * -machine option parsing consumes commas, so a single fw-quirks value
     * uses ':' between names; alternatively repeat fw-quirks= per name
     * (the setter accumulates).
     */
    g_auto(GStrv) tokens = g_strsplit_set(value, ",:", 0);
    size_t i;
    char **tok;

    for (tok = tokens; *tok != NULL; tok++) {
        const char *name = *tok;
        bool off;

        if (name[0] == '\0') {
            continue;
        }
        if (g_strcmp0(name, "default") == 0) {
            disable = IA64_VPC_FW_QUIRK_DEFAULT_DISABLE;
            continue;
        }
        off = name[0] == '-';
        if (name[0] == '-' || name[0] == '+') {
            name++;
        }
        for (i = 0; i < ARRAY_SIZE(ia64_vpc_fw_quirks); i++) {
            if (g_strcmp0(name, ia64_vpc_fw_quirks[i].name) == 0) {
                if (off) {
                    disable |= ia64_vpc_fw_quirks[i].bit;
                } else {
                    disable &= ~ia64_vpc_fw_quirks[i].bit;
                }
                break;
            }
        }
        if (i == ARRAY_SIZE(ia64_vpc_fw_quirks)) {
            error_setg(errp, "unknown firmware map quirk '%s'", name);
            return;
        }
    }
    s->fw_map_quirk_disable = disable;
}

static char *ia64_vpc_get_firmware_console(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return g_strdup(s->firmware_console == IA64_FW_CONSOLE_VGA ?
                    "vga" : "serial");
}

static void ia64_vpc_set_firmware_console(Object *obj, const char *value,
                                          Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    if (g_strcmp0(value, "serial") == 0) {
        s->firmware_console = IA64_FW_CONSOLE_SERIAL;
        return;
    }
    if (g_strcmp0(value, "vga") == 0) {
#ifndef CONFIG_IA64_VPC_GRAPHICS
        error_setg(errp, "VGA support is not present in this build");
#else
        s->firmware_console = IA64_FW_CONSOLE_VGA;
#endif
        return;
    }

    error_setg(errp, "firmware-console must be 'serial' or 'vga'");
}

static void ia64_vpc_get_boot_timeout(Object *obj, Visitor *v, const char *name,
                                      void *opaque, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);
    uint16_t value = s->firmware_boot_timeout;

    visit_type_uint16(v, name, &value, errp);
}

static void ia64_vpc_set_boot_timeout(Object *obj, Visitor *v, const char *name,
                                      void *opaque, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);
    uint16_t value;

    if (!visit_type_uint16(v, name, &value, errp)) {
        return;
    }
    s->firmware_boot_timeout = value;
}

static char *ia64_vpc_get_vga(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return g_strdup(s->vga_model ? s->vga_model : "rage128");
}

static void ia64_vpc_set_vga(Object *obj, const char *value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    if (g_strcmp0(value, "rv100") == 0) {
        /* No 460GX-era Windows has a Radeon driver; XP 2600 has none. */
        if (!IA64_VPC_MACHINE_GET_CLASS(s)->vga_rv100) {
            error_setg(errp, "vga=rv100 is the rx2600's adapter (zx1 only)");
            return;
        }
    } else if (g_strcmp0(value, "rage128") != 0 &&
               g_strcmp0(value, "rage128gl") != 0 &&
               g_strcmp0(value, "rage128glpci") != 0 &&
               g_strcmp0(value, "mach64") != 0 &&
               g_strcmp0(value, "nv15gl") != 0 &&
               g_strcmp0(value, "none") != 0 &&
               g_strcmp0(value, "std") != 0) {
        error_setg(errp,
                   "vga must be 'rage128', 'rage128gl', 'rage128glpci', "
                   "'mach64', 'nv15gl', 'rv100' (zx1), 'std' or 'none'");
        return;
    }
    g_free(s->vga_model);
    s->vga_model = g_strdup(value);
    s->vga_model_set = true;
}

/*
 * Which adapter the board gets.  A board whose own graphics is one of the
 * fork's adapters names it as the class default, which leaves -vga with
 * nothing to say; -vga still selects when the user has not asked for an
 * adapter by name, and -vga none always wins so that a run can be made with
 * no display at all.  VGA_ATI is what mc->default_display asks for, so
 * anything else means the user chose the display: with -vga, or with
 * -device, which asks for VGA_DEVICE and leaves pci_vga_init() to create
 * nothing.  NULL is that case: whatever -vga asks for.
 */
const char *ia64_vpc_vga_model(IA64VpcMachineState *s)
{
    if (vga_interface_type == VGA_NONE) {
        return "none";
    }
    if (!s->vga_model_set && vga_interface_type != VGA_ATI) {
        return NULL;
    }
    return s->vga_model;
}

#ifdef CONFIG_IA64_VPC_GRAPHICS
/*
 * With agp=on the board's Rage 128 presents its AGP capability.
 * pci_vga_init() realizes the adapter internally, so a global property
 * reaches it; register it only when a Rage 128 is this run's adapter,
 * because an unused global is reported as a warning.
 */
void ia64_vpc_rage128_agp(IA64VpcMachineState *s)
{
    static GlobalProperty ati_agp = {
        .driver = "ati-vga", .property = "agp", .value = "on",
    };
    const char *model = ia64_vpc_vga_model(s);

    if (s->agp_enabled && (g_strcmp0(model, "rage128") == 0 ||
                           g_strcmp0(model, "rage128gl") == 0)) {
        qdev_prop_register_global(&ati_agp);
    }
}
#endif

static char *ia64_vpc_get_alat(Object *obj, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    (void)errp;

    return g_strdup(s->alat_full ? "full" : "zero");
}

static void ia64_vpc_set_alat(Object *obj, const char *value, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    if (g_strcmp0(value, "zero") == 0) {
        s->alat_full = false;
        return;
    }
    if (g_strcmp0(value, "full") == 0) {
        s->alat_full = true;
        return;
    }

    error_setg(errp, "alat must be 'zero' or 'full'");
}

static void ia64_vpc_acpi_update_sci(ACPIREGS *ar)
{
    IA64VpcMachineState *s = container_of(ar, IA64VpcMachineState,
                                          acpi_regs);

    acpi_update_sci(ar, s->acpi_sci_irq);
}

/*
 * The PDH's GPE0 and GPE1 blocks, each two status bytes and two enable bytes
 * (IA64_PDH_ACPI_GPE0).  The shared core keeps all four status bytes first,
 * then the four enable bytes, so GPE0's enables sit after GPE1's status.
 */
static hwaddr ia64_vpc_pdh_gpe_index(hwaddr addr)
{
    unsigned int block = addr / IA64_PDH_ACPI_GPE_BLOCK_LEN;
    unsigned int byte = addr % IA64_PDH_ACPI_GPE_BLOCK_LEN;
    unsigned int half = IA64_PDH_ACPI_GPE_BLOCK_LEN / 2;

    return (byte < half ? 0 : 2 * half) + block * half + byte % half;
}

static uint64_t ia64_vpc_pdh_gpe_read(void *opaque, hwaddr addr,
                                      unsigned size)
{
    IA64VpcMachineState *s = opaque;
    uint64_t value = 0;
    unsigned int i;

    for (i = 0; i < size; i++) {
        uint32_t byte = acpi_gpe_ioport_readb(&s->acpi_regs,
                                              ia64_vpc_pdh_gpe_index(addr + i));

        value |= (uint64_t)byte << (i * 8);
    }
    return value;
}

static void ia64_vpc_pdh_gpe_write(void *opaque, hwaddr addr, uint64_t value,
                                   unsigned size)
{
    IA64VpcMachineState *s = opaque;
    unsigned int i;

    for (i = 0; i < size; i++) {
        acpi_gpe_ioport_writeb(&s->acpi_regs, ia64_vpc_pdh_gpe_index(addr + i),
                               value >> (i * 8));
    }
    ia64_vpc_acpi_update_sci(&s->acpi_regs);
}

static const MemoryRegionOps ia64_vpc_pdh_gpe_ops = {
    .read = ia64_vpc_pdh_gpe_read,
    .write = ia64_vpc_pdh_gpe_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 4,
    },
};

/*
 * The zx1 board's ACPI PM block sits in the PDH, as the vendor FADT names it
 * in its extended (SystemMemory) fields: the timer first, then the PM1a
 * event pair, PM1a control, GPE0 and GPE1.  The rx2600 has no reset
 * register; the platform resets through the Dillon's control register.
 */
static void ia64_vpc_init_acpi_pm(IA64VpcMachineState *s)
{
    static const struct { unsigned int from, to, size; } mmio[] = {
        { IA64_ACPI_PM_TMR_OFFSET,  IA64_PDH_ACPI_PM_TMR,  4 },
        { IA64_ACPI_PM1_EVT_OFFSET, IA64_PDH_ACPI_PM1_EVT, 4 },
        { IA64_ACPI_PM1_CNT_OFFSET, IA64_PDH_ACPI_PM1_CNT, 2 },
    };
    uint64_t base = IA64_VPC_MACHINE_GET_CLASS(s)->acpi_pm_mmio_base;
    unsigned int i;

    assert(base != 0);
    memory_region_init(&s->acpi_pm, OBJECT(s), "ia64-acpi-pm",
                       IA64_ACPI_PM_BLOCK_SIZE);
    acpi_pm1_evt_init(&s->acpi_regs, ia64_vpc_acpi_update_sci,
                      &s->acpi_pm);
    acpi_pm1_cnt_init(&s->acpi_regs, &s->acpi_pm, false, false,
                      IA64_VPC_MACHINE_GET_CLASS(s)->acpi_s5_slp_typ, true);
    acpi_pm_tmr_init(&s->acpi_regs, ia64_vpc_acpi_update_sci,
                     &s->acpi_pm);
    s->acpi_regs.tmr.ext = IA64_VPC_MACHINE_GET_CLASS(s)->acpi_pm_tmr_ext;
    s->acpi_regs.tmr.no_sts =
        IA64_VPC_MACHINE_GET_CLASS(s)->acpi_pm_tmr_no_sts;
    if (IA64_VPC_MACHINE_GET_CLASS(s)->acpi_pm1_en_mask != 0) {
        s->acpi_regs.pm1.evt.en_mask =
            IA64_VPC_MACHINE_GET_CLASS(s)->acpi_pm1_en_mask;
    }
    acpi_gpe_init(&s->acpi_regs, 2 * IA64_PDH_ACPI_GPE_BLOCK_LEN);

    /* Each alias must outrank the PDH block that decodes the same range. */
    QEMU_BUILD_BUG_ON(ARRAY_SIZE(mmio) != ARRAY_SIZE(s->acpi_pm_mmio));
    for (i = 0; i < ARRAY_SIZE(mmio); i++) {
        memory_region_init_alias(&s->acpi_pm_mmio[i], OBJECT(s),
                                 "ia64-acpi-pm-mmio", &s->acpi_pm,
                                 mmio[i].from, mmio[i].size);
        memory_region_add_subregion_overlap(get_system_memory(),
                                            base + mmio[i].to,
                                            &s->acpi_pm_mmio[i], 1);
    }
    memory_region_init_io(&s->acpi_gpe, OBJECT(s), &ia64_vpc_pdh_gpe_ops, s,
                          "ia64-acpi-gpe", 2 * IA64_PDH_ACPI_GPE_BLOCK_LEN);
    memory_region_add_subregion_overlap(get_system_memory(),
                                        base + IA64_PDH_ACPI_GPE0,
                                        &s->acpi_gpe, 1);
}

static void ia64_vpc_powerdown_req(Notifier *n, void *opaque)
{
    IA64VpcMachineState *s = container_of(n, IA64VpcMachineState,
                                          powerdown_notifier);

    (void)opaque;

    if (s->acpi_regs.pm1.evt.en & ACPI_BITMASK_POWER_BUTTON_ENABLE) {
        acpi_pm1_evt_power_down(&s->acpi_regs);
    } else {
        /* Avoid making QEMU's powerdown action a no-op before ACPI is armed. */
        qemu_system_shutdown_request(SHUTDOWN_CAUSE_GUEST_SHUTDOWN);
    }
}

#ifdef CONFIG_IA64_VPC_GRAPHICS
static const VMStateDescription vmstate_ia64_int10_registers = {
    .name = "ia64-vpc/int10-registers",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ax, IA64Int10Registers),
        VMSTATE_UINT16(bx, IA64Int10Registers),
        VMSTATE_UINT16(cx, IA64Int10Registers),
        VMSTATE_UINT16(dx, IA64Int10Registers),
        VMSTATE_UINT16(di, IA64Int10Registers),
        VMSTATE_UINT16(es, IA64Int10Registers),
        VMSTATE_END_OF_LIST()
    }
};
#endif

/*
 * This ACPI block exists only on a board without a south bridge, zx1's in
 * its PDH (ia64_vpc_init_acpi_pm()); the 460GX keeps its own in the IFB.
 */
static bool ia64_vpc_acpi_pm_present(void *opaque, int version_id)
{
    IA64VpcMachineState *s = opaque;

    return !IA64_VPC_MACHINE_GET_CLASS(s)->has_south_bridge;
}

static int ia64_vpc_post_load(void *opaque, int version_id)
{
    IA64VpcMachineState *s = opaque;
    uint16_t pm_enable = s->acpi_regs.pm1.evt.en;

#ifdef CONFIG_IA64_VPC_GRAPHICS
    if (s->int10_response_length > sizeof(s->int10_response) ||
        s->int10_response_offset > sizeof(s->int10_response) ||
        s->int10_input_signature_words > 2) {
        return -EINVAL;
    }
#endif

    if (!ia64_vpc_acpi_pm_present(s, version_id)) {
        return 0;
    }
    qemu_system_wakeup_enable(
        QEMU_WAKEUP_REASON_RTC,
        (pm_enable & ACPI_BITMASK_RT_CLOCK_ENABLE) != 0);
    qemu_system_wakeup_enable(
        QEMU_WAKEUP_REASON_PMTIMER,
        (pm_enable & ACPI_BITMASK_TIMER_ENABLE) != 0);
    ia64_vpc_acpi_update_sci(&s->acpi_regs);
    return 0;
}

#ifdef CONFIG_IA64_VPC_GRAPHICS
/* The part of a 4F04h, 1Ch or 4F09h transfer beyond 512 bytes. */
static bool ia64_int10_response_tail_needed(void *opaque)
{
    IA64VpcMachineState *s = opaque;

    return MAX(s->int10_response_length, s->int10_response_offset) > 512;
}

static const VMStateDescription vmstate_ia64_int10_response_tail = {
    .name = "ia64-vpc/int10-response-tail",
    .version_id = 1,
    .minimum_version_id = 1,
    .needed = ia64_int10_response_tail_needed,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT8_SUB_ARRAY(int10_response, IA64VpcMachineState, 512, 512),
        VMSTATE_END_OF_LIST()
    }
};
#endif

static const VMStateDescription vmstate_ia64_vpc = {
    .name = "ia64-vpc",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = ia64_vpc_post_load,
    .fields = (const VMStateField[]) {

        VMSTATE_UINT16_TEST(acpi_regs.pm1.evt.sts, IA64VpcMachineState,
                            ia64_vpc_acpi_pm_present),
        VMSTATE_UINT16_TEST(acpi_regs.pm1.evt.en, IA64VpcMachineState,
                            ia64_vpc_acpi_pm_present),
        VMSTATE_UINT16_TEST(acpi_regs.pm1.cnt.cnt, IA64VpcMachineState,
                            ia64_vpc_acpi_pm_present),
        VMSTATE_TIMER_PTR_TEST(acpi_regs.tmr.timer, IA64VpcMachineState,
                               ia64_vpc_acpi_pm_present),
        VMSTATE_INT64_TEST(acpi_regs.tmr.overflow_time, IA64VpcMachineState,
                           ia64_vpc_acpi_pm_present),
        {
            .name = "acpi_regs.gpe.sts",
            .version_id = 1,
            .field_exists = ia64_vpc_acpi_pm_present,
            .size = IA64_PDH_ACPI_GPE_BLOCK_LEN,
            .info = &vmstate_info_buffer,
            .flags = VMS_BUFFER | VMS_POINTER,
            .offset = offsetof(IA64VpcMachineState, acpi_regs.gpe.sts),
        },
        {
            .name = "acpi_regs.gpe.en",
            .version_id = 1,
            .field_exists = ia64_vpc_acpi_pm_present,
            .size = IA64_PDH_ACPI_GPE_BLOCK_LEN,
            .info = &vmstate_info_buffer,
            .flags = VMS_BUFFER | VMS_POINTER,
            .offset = offsetof(IA64VpcMachineState, acpi_regs.gpe.en),
        },

#ifdef CONFIG_IA64_VPC_GRAPHICS
        VMSTATE_STRUCT(int10_request, IA64VpcMachineState, 1,
                       vmstate_ia64_int10_registers, IA64Int10Registers),
        VMSTATE_STRUCT(int10_result, IA64VpcMachineState, 1,
                       vmstate_ia64_int10_registers, IA64Int10Registers),
        VMSTATE_UINT32(int10_input_signature, IA64VpcMachineState),
        VMSTATE_UINT8_SUB_ARRAY(int10_response, IA64VpcMachineState, 0, 512),
        VMSTATE_UINT16(int10_response_length, IA64VpcMachineState),
        VMSTATE_UINT16(int10_response_offset, IA64VpcMachineState),
        VMSTATE_UINT8(int10_input_signature_words, IA64VpcMachineState),
        VMSTATE_UINT8(int10_dpms_state, IA64VpcMachineState),
        VMSTATE_UINT8(int10_legacy_mode, IA64VpcMachineState),
        VMSTATE_UINT8(int10_legacy_columns, IA64VpcMachineState),
#endif
        VMSTATE_END_OF_LIST()
    },
#ifdef CONFIG_IA64_VPC_GRAPHICS
    .subsections = (const VMStateDescription * const []) {
        &vmstate_ia64_int10_response_tail,
        NULL
    },
#endif
};

static uint64_t ia64_vpc_lsapic_read(void *opaque, hwaddr addr,
                                       unsigned size)
{
    IA64VpcMachineState *s = opaque;

    if (addr == IA64_PIB_INTA_OFFSET && size == 1) {
        /*
         * Interrupt-acknowledge byte.  When an ExtINT is delivered (IVR reads
         * 0) firmware reads this location to run the INTA cycle against the
         * external 8259 PIC and obtain the real 8-bit vector.  The PIC is the
         * pair inside the south bridge where the platform has one; failing
         * that, the machine-wide legacy PIC.  With neither, the cycle reads
         * back 0.
         */
        if (s != NULL && s->ifb != NULL) {
            int vector = intel_82468gx_ifb_pic_read_irq(s->ifb);

            return vector < 0 ? 0 : (uint64_t)vector;
        }
        if (isa_pic != NULL) {
            return pic_read_irq(isa_pic);
        }
        return 0;
    }
    /*
     * No other read has a target.  The chipsets end it with all ones: the
     * SAC sends it "to PCI-0a for master abort" (SSDM Table 4-1), the mio
     * "returns ... all 1s on reads with errors" (mio ERS, register 24).
     */
    return MAKE_64BIT_MASK(0, size * 8);
}

static void ia64_vpc_lsapic_write(void *opaque, hwaddr addr,
                                    uint64_t value, unsigned size)
{
    IA64VpcMachineState *s = opaque;
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);

    /*
     * The upper half of the Processor Interrupt Block contains the XTP byte.
     * XTP is a platform hint; systems without XTP support must still accept
     * and discard the one-byte store.
     */
    if (addr == IA64_PIB_XTP_OFFSET && size == 1) {
        trace_ia64_vpc_xtp(current_cpu ? current_cpu->cpu_index : -1, value);
        if (imc->xtp_cycle != NULL && current_cpu != NULL) {
            imc->xtp_cycle(s, current_cpu, value);
        }
        return;
    }

    if (addr >= IA64_PIB_IPI_LIMIT || size != 8 || (addr & 7)) {
        return;
    }

    /*
     * The lower half of the Processor Interrupt Block is the IPI region.
     * Address bit 3 is the redirection hint (SDM Vol. 2 Table 5-16).
     */
    if ((addr & 8) && imc->redirect != NULL) {
        uint8_t id, eid;

        if (imc->redirect(s, &id, &eid)) {
            addr = (hwaddr)id << 12 | (hwaddr)eid << 4;
        }
    }
    ia64_interrupt_transaction(addr, value);
}

static const MemoryRegionOps ia64_vpc_lsapic_ops = {
    .read = ia64_vpc_lsapic_read,
    .write = ia64_vpc_lsapic_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {
        .min_access_size = 1,
        .max_access_size = 8,
    },
    .impl = {
        .min_access_size = 1,
        .max_access_size = 8,
    },
};

static void ia64_vpc_map_lsapic(IA64VpcMachineState *s)
{
    if (s->lsapic_mmio != NULL) {
        return;
    }

    s->lsapic_mmio = g_new(MemoryRegion, 1);
    memory_region_init_io(s->lsapic_mmio, OBJECT(s),
                          &ia64_vpc_lsapic_ops, s,
                          "ia64-vpc.local-sapic",
                          IA64_LOCAL_SAPIC_SIZE);
    memory_region_add_subregion(get_system_memory(), IA64_LOCAL_SAPIC_PA,
                                s->lsapic_mmio);
}

/*
 * The addresses below 4 GiB that neither memory nor a device claims are PCI
 * memory on both boards.  A read there ends in a master abort and returns
 * all ones, a write is dropped (SSDM 4.1.3, Table 4-1 and ERRCMD bit 0; ioa
 * ERS 6.4).  The hard-fail mode of the bridges is not modelled.
 */
static MemTxResult ia64_vpc_unclaimed_read(void *opaque, hwaddr addr,
                                           uint64_t *data, unsigned size,
                                           MemTxAttrs attrs)
{
    qemu_log_mask(LOG_UNIMP, "ia64: read of unclaimed address 0x%"
                  HWADDR_PRIx "/%u\n", addr, size);
    *data = MAKE_64BIT_MASK(0, size * 8);
    return MEMTX_DECODE_ERROR;
}

static MemTxResult ia64_vpc_unclaimed_write(void *opaque, hwaddr addr,
                                            uint64_t data, unsigned size,
                                            MemTxAttrs attrs)
{
    qemu_log_mask(LOG_UNIMP, "ia64: write of unclaimed address 0x%"
                  HWADDR_PRIx "/%u = 0x%" PRIx64 "\n", addr, size, data);
    return MEMTX_DECODE_ERROR;
}

static const MemoryRegionOps ia64_vpc_unclaimed_ops = {
    .read_with_attrs = ia64_vpc_unclaimed_read,
    .write_with_attrs = ia64_vpc_unclaimed_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
    .impl = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
};

static void ia64_vpc_map_unclaimed(IA64VpcMachineState *s)
{
    memory_region_init_io(&s->unclaimed, OBJECT(s), &ia64_vpc_unclaimed_ops,
                          s, "ia64-vpc.unclaimed", 4 * GiB);
    memory_region_add_subregion_overlap(get_system_memory(), 0,
                                        &s->unclaimed, INT_MIN);
}

/*
 * The top 16 MiB below 4 GiB are the firmware region (SSDM Table 4-1:
 * FF00_0000-FFFF_FFFF).  The flash decodes at its top; below it, nothing on
 * the real boards answers.  The machine plants two things there, because it
 * plays PAL (PAL is emulated, so its entry and its reset IVT have to exist
 * somewhere): the PAL emulation ROM at FF10_0000, whose first 32-byte stub
 * is the PAL procedure entry handed to SAL in GR34 (and in GR36 on the RESET
 * call) and whose second is PAL_RESET's return address, GR36 on the
 * RECOVERY_CHECK call; and the reset IVT at FF30_0000, cr.iva at the RESET
 * call.  Both are read-only and present for every firmware.
 */
static bool ia64_vpc_map_firmware_address_space(IA64VpcMachineState *s,
                                                Error **errp)
{
    if (!memory_region_init_rom(&s->pal_rom, NULL,
                                "ia64-pal-emulation-rom",
                                IA64_PAL_ROM_SIZE, errp) ||
        !memory_region_init_rom(&s->pal_reset_ivt, NULL,
                                "ia64-pal-reset-ivt",
                                IA64_PAL_RESET_IVT_SIZE, errp)) {
        return false;
    }
    memory_region_add_subregion(get_system_memory(), IA64_PAL_ROM_BASE,
                                &s->pal_rom);
    memory_region_add_subregion(get_system_memory(), IA64_PAL_RESET_IVT_BASE,
                                &s->pal_reset_ivt);
    return true;
}

uint64_t ia64_vpc_map_ram_alias(IA64VpcMachineState *s,
                                       hwaddr guest_base,
                                       uint64_t backing_offset,
                                       uint64_t remaining,
                                       uint64_t capacity,
                                       const char *name)
{
    MachineState *machine = MACHINE(s);
    MemoryRegion *alias;
    uint64_t size = MIN(remaining, capacity);

    if (size == 0) {
        return 0;
    }

    g_assert(s->ram_alias_count < ARRAY_SIZE(s->ram_aliases));
    alias = &s->ram_aliases[s->ram_alias_count++];
    memory_region_init_alias(alias, OBJECT(s), name, machine->ram,
                             backing_offset, size);
    memory_region_add_subregion(get_system_memory(), guest_base, alias);
    return size;
}

static void ia64_vpc_map_ram(IA64VpcMachineState *s)
{
    MachineState *machine = MACHINE(s);
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);
    uint64_t remaining = machine->ram_size;
    uint64_t offset = 0;
    uint64_t size;

    if (machine->ram == NULL) {
        return;
    }

    /*
     * Real 460GX layout: DRAM is contiguous from 0 up to the top-of-memory
     * MMIO gap (the PCI aperture just below the fixed chipset/SAPIC/firmware
     * region at [0xFE000000, 4 GiB)), and only RAM displaced by that gap is
     * remapped above 4 GiB.  There is no DRAM island between the aperture and
     * the chipset region.  With the IOSAPIC no longer parked at 2 GiB the low
     * band is a single unbroken run, which also avoids the fragmented
     * single-DMA-zone layout that Linux 2.6.8 IA-64 mishandled.
     *
     * A board whose chipset places DRAM otherwise maps its part before the
     * run at 4 GiB through imc->map_low_ram (zx1: longspeak_map_low_ram()).
     */
    if (s->low_ram_limit == 0) {
        s->low_ram_limit = IA64_LOW_RAM_LIMIT;
    }
    if (imc->map_low_ram != NULL) {
        size = imc->map_low_ram(s, offset, remaining);
        offset += size;
        remaining -= size;
    } else {        size = ia64_vpc_map_ram_alias(s, 0, offset, remaining,
                                      s->low_ram_limit,
                                      "ia64-vpc.low-ram");
        offset += size;
        remaining -= size;
    }

    ia64_vpc_map_ram_alias(s, IA64_HIGH_RAM_AFTER_FIRMWARE_BASE,
                           offset, remaining, remaining,
                           "ia64-vpc.high-ram-above-4g");
}

/*
 * Move the top of the low DRAM band.  The 460GX decodes "10_0000h - PCIS[7]"
 * to DRAM and "PCIS[7] - FDFF_FFFFh" to PCI, with DRAM again from
 * "1_0000_0000h to TOM" (SSDM Table 4-1): memory behind the variable gap
 * "is moved so that it is addressed above 4 GB" (4.1.5).  The vendor
 * firmware sizes memory, then programs the ports' PCIS from what it found
 * -- 2 GB for 4 GB of DIMMs, which its TOM of 6 GB confirms -- so the band
 * follows the lowest PCIS rather than the static aperture our own firmware
 * assumes.  Everything DRAM-backed is re-aliased in one transaction; the
 * backing store is untouched, so the bytes stay where the guest wrote them
 * in the DRAM's own address order.
 */
void ia64_vpc_set_low_ram_limit(IA64VpcMachineState *s, uint64_t limit)
{
    unsigned i;

    if (limit == s->low_ram_limit || MACHINE(s)->ram == NULL) {
        return;
    }
    memory_region_transaction_begin();
    for (i = 0; i < s->ram_alias_count; i++) {
        memory_region_del_subregion(get_system_memory(), &s->ram_aliases[i]);
        object_unparent(OBJECT(&s->ram_aliases[i]));
    }
    s->ram_alias_count = 0;
    s->low_ram_limit = limit;
    ia64_vpc_map_ram(s);
    memory_region_transaction_commit();
}

/*
 * The firmware defaults record: a factory-programmed setup block in the
 * flash's NVRAM sector that carries the machine's console, IDE DMA, boot
 * timeout and memory-map policies to the project firmware.  Only an image
 * that ships the record (its magic in the -bios file) gets it refreshed
 * from the options, whatever the persisted sector holds; the vendor
 * image's own NVRAM sector is left alone.
 */
static bool ia64_vpc_nvram_defaults_record(IA64VpcMachineState *s,
                                           IA64NvramDefaults *defaults)
{
    uint64_t base = IA64_REALFW_WINDOW_END - s->fw_image_size;
    uint64_t record = IA64_NVRAM_BASE + IA64_NVRAM_DEFAULTS_OFFSET;

    *defaults = (IA64NvramDefaults) {
        .Magic = cpu_to_le64(IA64_NVRAM_DEFAULTS_MAGIC),
        .Version = cpu_to_le64(IA64_NVRAM_DEFAULTS_VERSION),
        .ConsolePolicy = cpu_to_le64(s->firmware_console),
        .IdeDmaEnabled = cpu_to_le64(s->firmware_ide_dma),
        .BootTimeout = cpu_to_le64(s->firmware_boot_timeout),
        .MapQuirkDisable = cpu_to_le64(s->fw_map_quirk_disable),
    };
    return record >= base &&
           record + sizeof(*defaults) <= IA64_REALFW_WINDOW_END &&
           ldq_le_p(s->fw_image + (record - base)) ==
               IA64_NVRAM_DEFAULTS_MAGIC;
}

static void ia64_vpc_seed_nvram_defaults(IA64VpcMachineState *s,
                                         uint8_t *flash, uint64_t flash_base)
{
    IA64NvramDefaults defaults;
    uint64_t record = IA64_NVRAM_BASE + IA64_NVRAM_DEFAULTS_OFFSET;

    if (!ia64_vpc_nvram_defaults_record(s, &defaults) || record < flash_base) {
        return;
    }
    memcpy(flash + (record - flash_base), &defaults, sizeof(defaults));
}

/* The same record, where a board keeps the store outside the flash. */
void ia64_vpc_seed_store_defaults(IA64VpcMachineState *s, uint8_t *store)
{
    IA64NvramDefaults defaults;

    if (!ia64_vpc_nvram_defaults_record(s, &defaults)) {
        return;
    }
    memcpy(store + IA64_NVRAM_DEFAULTS_OFFSET, &defaults, sizeof(defaults));
}

/*
 * Whether the machine carries the modelled 82468GX south bridge, and with it
 * an IDE controller that is part of the board rather than an option.
 */
static bool ia64_vpc_has_south_bridge(const IA64VpcMachineState *s)
{
    return IA64_VPC_MACHINE_GET_CLASS(s)->has_south_bridge;
}

/*
 * A Super I/O UART: MCR resets to 0, and OUT2 enables the interrupt output
 * (LPC47B27x data sheet 7.1.7, Table 7-4).
 */
static SerialMM *ia64_460gx_uart_create(MemoryRegion *io, hwaddr base,
                                        qemu_irq irq, Chardev *chr)
{
    DeviceState *uart = qdev_new(TYPE_SERIAL_MM);

    qdev_prop_set_uint32(uart, "baudbase", 115200);
    qdev_prop_set_chr(uart, "chardev", chr);
    qdev_prop_set_uint8(uart, "endianness", DEVICE_LITTLE_ENDIAN);
    qdev_prop_set_uint8(uart, "reset-mcr", 0);
    qdev_prop_set_bit(uart, "out2-gates-irq", true);
    qdev_set_legacy_instance_id(uart, base, 2);
    sysbus_realize_and_unref(SYS_BUS_DEVICE(uart), &error_fatal);
    sysbus_connect_irq(SYS_BUS_DEVICE(uart), 0, irq);
    memory_region_add_subregion(io, base,
                                sysbus_mmio_get_region(SYS_BUS_DEVICE(uart),
                                                       0));
    return SERIAL_MM(uart);
}

/*
 * Give the stock VGA BIOS the ATI data blocks a native Rage 128 or RV100
 * driver looks for.  Windows' videoprt reads the image through the PCI ROM BAR, and the
 * shipped vgabios-ati.bin is a SeaVGABIOS build with none of ATI's tables:
 * the signature " 761295520" that ATI drivers validate the ROM by occurs
 * nowhere in it, so Whistler build 2462's miniport leaves its BIOS table
 * pointer NULL and bugchecks 0x1E dereferencing it.
 *
 * The blocks written here are ours, not ATI's - the layout is the documented
 * one (signature at 30h, header pointer at 48h, PLL pointer at header+30h)
 * and the clock parameters are the chip's published values, which is also
 * what the synthesised INT 10h ROM publishes.  Nothing is copied out of
 * a retail BIOS image.
 *
 * A user-supplied romfile that already carries the signature is left strictly
 * alone.
 */
static void ia64_vpc_install_ati_rom_tables(PCIDevice *pci_dev)
{
    static const char ati_signature[] = " 761295520";
    uint16_t device = pci_get_word(pci_dev->config + PCI_DEVICE_ID);
    uint8_t *rom;
    uint64_t rom_size;
    uint32_t declared;
    bool radeon = device == IA64_ATI_RV100_ID;
    uint32_t need = radeon ? IA64_RADEON_TABLES_SIZE :
                    IA64_ATI_HDR_SIZE + IA64_ATI_PLL_SIZE;
    uint32_t hdr;
    uint32_t pcir;
    uint32_t i;
    uint8_t checksum = 0;

    if (pci_get_word(pci_dev->config + PCI_VENDOR_ID) !=
            IA64_ATI_VENDOR_ID ||
        !(radeon || ia64_ati_is_rage128(device))) {
        return;
    }
    if (pci_dev->io_regions[PCI_ROM_SLOT].size == 0 || !pci_dev->has_rom) {
        return;
    }

    rom = memory_region_get_ram_ptr(&pci_dev->rom);
    rom_size = memory_region_size(&pci_dev->rom);
    if (rom == NULL || rom_size < 0x400 || rom[0] != 0x55 || rom[1] != 0xaa) {
        return;
    }

    declared = (uint32_t)rom[2] * 512U;
    if (declared == 0 || declared > rom_size) {
        return;
    }

    /* A real ATI image already has everything; do not touch it. */
    for (i = 0; i + sizeof(ati_signature) - 1 <= declared; i++) {
        if (memcmp(rom + i, ati_signature,
                   sizeof(ati_signature) - 1) == 0) {
            return;
        }
    }

    /* 30h..47h is padding in the shipped image; refuse if that changes. */
    for (i = 0x30; i < 0x48; i++) {
        if (rom[i] != 0) {
            return;
        }
    }

    /*
     * Keep the header and PLL block inside the first 8 KB of the image.  The
     * Rage 128 miniport (ati2mpaa) maps the C0000h shadow with a single
     * VideoPortGetDeviceBase(0xC0000, 256) call - one 8 KB IA-64 page - and
     * then follows the 48h -> header -> header+30h -> PLL pointer chain
     * through that mapping; tables appended past the page (the previous
     * placement at the declared end, 9A00h for the shipped image) read as
     * whatever the neighbouring system PTEs map: XCLK 0, every mode-set
     * refused, VgaSave at 640x480x4.  The shipped SeaVGABIOS keeps a zero
     * run at 50h-150h (VGA_ATI_TABLES off, roms/config.vga-ati) and leaves
     * 48h to us; take the first zero run below 2000h that holds the
     * blocks (72h for the Rage 128, D0h for the RV100), and only if none
     * exists fall back to appending.
     */
    hdr = 0;
    for (i = 0x50; i + need <= 0x2000U && i + need <= declared; i += 16) {
        uint32_t z;

        for (z = 0; z < need && rom[i + z] == 0; z++) {
            continue;
        }
        if (z == need) {
            hdr = i;
            break;
        }
    }
    if (hdr == 0) {
        hdr = declared;
    }
    if (hdr + need > rom_size) {
        return;
    }

    memcpy(rom + 0x30, ati_signature, sizeof(ati_signature) - 1);
    stw_le_p(rom + 0x48, hdr);
    if (radeon) {
        ia64_ati_write_radeon_tables(rom, hdr);
    } else {
        ia64_ati_write_bios_tables(rom, hdr, hdr + IA64_ATI_HDR_SIZE, device);
    }

    /* Grow the declared image so a bounds-checking parser sees the tables. */
    if (hdr + need > declared) {
        declared = ROUND_UP(hdr + need, 512U);
        if (declared > rom_size || declared / 512U > 0xffU) {
            return;
        }
        rom[2] = (uint8_t)(declared / 512U);
    }
    pcir = lduw_le_p(rom + 0x18);
    if (pcir != 0 && pcir + 0x18U <= declared &&
        memcmp(rom + pcir, "PCIR", 4) == 0) {
        stw_le_p(rom + pcir + 0x10, declared / 512U);
        /*
         * The shipped image is a SeaVGABIOS build whose PCIR data structure
         * still advertises 1002:5159 (Radeon RV100).  EFI 1.10 §12.4 requires
         * the PCIR vendor/device ID to match the adapter's configuration
         * header, and a driver that validates the ROM against the device it
         * bound to will reject an image belonging to another chip.  We only
         * get here for a Rage 128 or the RV100, so restate its id.
         */
        stw_le_p(rom + pcir + 0x04, IA64_ATI_VENDOR_ID);
        stw_le_p(rom + pcir + 0x06, device);
    }
    rom[declared - 1] = 0;
    for (i = 0; i < declared - 1U; i++) {
        checksum += rom[i];
    }
    rom[declared - 1] = (uint8_t)(-checksum);
}

/*
 * Restate a video BIOS's PCI Data Structure vendor/device id to match the
 * adapter's configuration header, and fix the ROM image checksum.  A real ATI
 * ROM carries the id of the exact board it shipped on (e.g. a Mach64 GT VBIOS
 * declares 1002:4754 in its PCIR), but we may present that same silicon under
 * a different, driver-friendlier id (the Rage XL 1002:4752, the one both XP
 * IA-64 builds auto-match).  EFI 1.10 12.4 requires the PCIR id to match the
 * device, and a driver that validates its ROM against the bound device rejects
 * a mismatch, so bring the two into agreement.  A no-op when they already
 * agree (e.g. the Rage 128 SeaBIOS path, whose PCIR is fixed up above).
 */
static void ia64_vpc_match_rom_pcir(PCIDevice *pci_dev)
{
    uint8_t *rom;
    uint64_t rom_size;
    uint32_t declared, pcir, i;
    uint16_t ven, dev;
    uint8_t checksum = 0;

    if (pci_dev->io_regions[PCI_ROM_SLOT].size == 0 || !pci_dev->has_rom) {
        return;
    }
    rom = memory_region_get_ram_ptr(&pci_dev->rom);
    rom_size = memory_region_size(&pci_dev->rom);
    if (rom == NULL || rom_size < 0x400 || rom[0] != 0x55 || rom[1] != 0xaa) {
        return;
    }
    declared = (uint32_t)rom[2] * 512U;
    if (declared == 0 || declared > rom_size) {
        return;
    }
    pcir = lduw_le_p(rom + 0x18);
    if (pcir == 0 || pcir + 0x18U > declared ||
        memcmp(rom + pcir, "PCIR", 4) != 0) {
        return;
    }
    ven = pci_get_word(pci_dev->config + PCI_VENDOR_ID);
    dev = pci_get_word(pci_dev->config + PCI_DEVICE_ID);
    if (lduw_le_p(rom + pcir + 0x04) == ven &&
        lduw_le_p(rom + pcir + 0x06) == dev) {
        return; /* already matches */
    }
    stw_le_p(rom + pcir + 0x04, ven);
    stw_le_p(rom + pcir + 0x06, dev);
    rom[declared - 1] = 0;
    for (i = 0; i < declared - 1U; i++) {
        checksum += rom[i];
    }
    rom[declared - 1] = (uint8_t)(-checksum);
}

/*
 * What the board gives the display adapter: the subsystem id and, for an ATI
 * card, the BIOS tables in its ROM image.
 */
static void ia64_vpc_identify_vga(PCIDevice *pci_dev)
{
    if (pci_dev == NULL ||
        pci_get_word(pci_dev->config + PCI_VENDOR_ID) == IA64_NV_VENDOR_ID) {
        return;
    }

    /*
     * QEMU's generic 1af4:1100 subsystem ID is not a value this chip can
     * report.  A Rage 128 loads the subsystem ID from the video BIOS on an
     * add-in card; with none loaded the documented hardware fallback is
     * SVID = vendor, SID = device (RAGE 128 PRO Register Reference Guide,
     * configuration space chapter).  Drivers index board tables by it.  The
     * RAGE XL has a documented default of its own, which mach64.c sets.
     */
    if (pci_get_word(pci_dev->config + PCI_DEVICE_ID) == IA64_ATI_RV100_ID) {
        /*
         * The RV100 seat is the rx2600's iLO MP card, subsystem 103C:1292
         * (run 4), which the chip repeats at 4Ch, its ADAPTER_ID_W register
         * (include/video/radeon.h, the MMIO copy at 0F4Ch).
         */
        pci_set_word(pci_dev->config + PCI_SUBSYSTEM_VENDOR_ID, 0x103c);
        pci_set_word(pci_dev->config + PCI_SUBSYSTEM_ID, 0x1292);
        pci_set_word(pci_dev->config + 0x4c, 0x103c);
        pci_set_word(pci_dev->config + 0x4e, 0x1292);
    } else if (pci_get_word(pci_dev->config + PCI_DEVICE_ID) !=
               IA64_ATI_RAGE_XL_ID) {
        pci_set_word(pci_dev->config + PCI_SUBSYSTEM_VENDOR_ID,
                     pci_get_word(pci_dev->config + PCI_VENDOR_ID));
        pci_set_word(pci_dev->config + PCI_SUBSYSTEM_ID,
                     pci_get_word(pci_dev->config + PCI_DEVICE_ID));
    }
    if (pci_dev->io_regions[PCI_ROM_SLOT].size != 0) {
        ia64_vpc_install_ati_rom_tables(pci_dev);
        ia64_vpc_match_rom_pcir(pci_dev);
    }
}

static bool ia64_vpc_enable_vga_legacy_switch(PCIDevice *pci_dev,
                                               Error **errp)
{
    if (pci_dev == NULL ||
        !object_property_find(OBJECT(pci_dev),
                              "x-vbe-legacy-mode-switch")) {
        return true;
    }

    return object_property_set_bool(OBJECT(pci_dev),
                                    "x-vbe-legacy-mode-switch", true,
                                    errp);
}

/*
 * Build the seat adapter at the bus and device number the caller picked.  It
 * takes the drives given without an explicit interface; an adapter added
 * with -device does not.
 */
#ifdef CONFIG_IA64_VPC_STORAGE
static bool ia64_vpc_init_lsi(PCIBus *bus, int devfn, Error **errp)
{
    PCIDevice *dev = pci_new(devfn, "lsi53c895a");

    if (!pci_realize_and_unref(dev, bus, errp)) {
        return false;
    }
    lsi53c8xx_handle_legacy_cmdline(DEVICE(dev));
    return true;
}

static void ia64_vpc_init_isp(PCIBus *bus, int devfn)
{
    PCIDevice *dev = pci_new(devfn, TYPE_ISP12160_SCSI);

    qdev_prop_set_bit(DEVICE(dev), "x-board-bus-name", true);
    pci_realize_and_unref(dev, bus, &error_fatal);
    scsi_bus_legacy_handle_cmdline(
        SCSI_BUS(qdev_get_child_bus(DEVICE(dev), "isp12160-scsi.0")));
}

/*
 * The rx2600's core I/O SCSI: both functions of an LSI 53C1030, each with
 * its own bus.  Drives given without an interface go to function 0's, the
 * channel of the real board's internal disks.
 */
static bool ia64_vpc_init_mpt(PCIBus *bus, int devfn, Error **errp)
{
    PCIDevice *dev[2];

    for (unsigned int fn = 0; fn < ARRAY_SIZE(dev); fn++) {
        dev[fn] = pci_new_multifunction(PCI_DEVFN(PCI_SLOT(devfn), fn),
                                        "lsi53c1030");
        if (!pci_realize_and_unref(dev[fn], bus, errp)) {
            return false;
        }
    }
    scsi_bus_legacy_handle_cmdline(
        SCSI_BUS(QLIST_FIRST(&DEVICE(dev[0])->child_bus)));
    return true;
}
#endif

/* Where the board seats a built-in device: *bus and *devfn preset to defaults. */
static void ia64_vpc_seat(IA64VpcMachineState *s, IA64VpcSeat seat,
                          PCIBus **bus, int *devfn)
{
    IA64_VPC_MACHINE_GET_CLASS(s)->seat(s, seat, bus, devfn);
    if (*devfn >= 0) {
        /*
         * A slot the board names outranks a reservation, which only keeps
         * automatic placement stable across ahci=on/off.
         */
        pci_bus_clear_slot_reserved_mask(*bus, 1U << PCI_SLOT(*devfn));
    }
}

#ifdef CONFIG_IA64_VPC_NETWORK
/* pci_init_nic_in_slot(), with the board's identity for its LAN. */
static void ia64_vpc_init_board_nic(IA64VpcMachineState *s, PCIBus *bus,
                                    unsigned int slot)
{
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);
    MachineClass *mc = MACHINE_GET_CLASS(s);
    NICInfo *nd = qemu_find_nic_info(mc->default_nic, true, NULL);
    PCIDevice *pci_dev;

    if (!nd) {
        return;
    }
    pci_dev = pci_new(PCI_DEVFN(slot, 0), mc->default_nic);
    qdev_set_nic_properties(DEVICE(pci_dev), nd);
    if (imc->nic_subsystem_vendor_id) {
        qdev_prop_set_uint16(DEVICE(pci_dev), "x-pci-subsystem-vendor-id",
                             imc->nic_subsystem_vendor_id);
        qdev_prop_set_uint16(DEVICE(pci_dev), "x-pci-subsystem-id",
                             imc->nic_subsystem_id);
    }
    if (imc->nic_romfile) {
        qdev_prop_set_string(DEVICE(pci_dev), "romfile", imc->nic_romfile);
    }
    if (imc->nic_eeprom_words) {
        QList *image = qlist_new();
        unsigned int i;

        qdev_prop_set_uint16(DEVICE(pci_dev), "x-eeprom-words",
                             imc->nic_eeprom_words);
        for (i = 0; i < imc->nic_eeprom_image_len; i++) {
            qlist_append_int(image, imc->nic_eeprom_image[i]);
        }
        qdev_prop_set_array(DEVICE(pci_dev), "x-eeprom-image", image);
    }
    pci_realize_and_unref(pci_dev, bus, &error_fatal);
}

static void ia64_vpc_init_network(IA64VpcMachineState *s, PCIBus *pci_bus)
{
    MachineState *machine = MACHINE(s);
    MachineClass *mc = MACHINE_GET_CLASS(machine);
    PCIBus *bus = pci_bus;
    int devfn = -1;

    /* Keep the default adapter at a stable BDF after the built-in devices. */
    ia64_vpc_seat(s, IA64_VPC_SEAT_NIC, &bus, &devfn);
    ia64_vpc_init_board_nic(s, pci_bus, PCI_SLOT(devfn));
    pci_init_nic_devices(pci_bus, mc->default_nic);
}
#endif

#define TYPE_IA64_PCI_FIXUP_RESET "ia64-pci-fixup-reset"
OBJECT_DECLARE_SIMPLE_TYPE(IA64PciFixupReset, IA64_PCI_FIXUP_RESET)

struct IA64PciFixupReset {
    Object parent;
    ResettableState reset_state;
    IA64VpcMachineState *machine;
};

OBJECT_DEFINE_SIMPLE_TYPE_WITH_INTERFACES(
    IA64PciFixupReset, ia64_pci_fixup_reset, IA64_PCI_FIXUP_RESET, OBJECT,
    { TYPE_RESETTABLE_INTERFACE }, { })

static ResettableState *ia64_pci_fixup_reset_get_state(Object *obj)
{
    IA64PciFixupReset *s = IA64_PCI_FIXUP_RESET(obj);

    return &s->reset_state;
}

static void ia64_pci_fixup_reset_exit(Object *obj, ResetType type)
{
    IA64PciFixupReset *r = IA64_PCI_FIXUP_RESET(obj);

    (void)type;

    ia64_vpc_identify_vga(r->machine->vga_dev);
}

static void ia64_pci_fixup_reset_class_init(ObjectClass *klass,
                                            const void *data)
{
    ResettableClass *rc = RESETTABLE_CLASS(klass);

    (void)data;
    rc->get_state = ia64_pci_fixup_reset_get_state;
    rc->phases.exit = ia64_pci_fixup_reset_exit;
}

static void ia64_pci_fixup_reset_init(Object *obj)
{
    (void)obj;
}

static void ia64_pci_fixup_reset_finalize(Object *obj)
{
    (void)obj;
}

/* The processors' view of the VGA window on the display's PCI root. */
static void ia64_vpc_map_vga_legacy_window(IA64VpcMachineState *s,
                                           PCIDevice *pci_dev)
{
    if (pci_dev == NULL || s->vga_legacy_alias != NULL) {
        return;
    }
    s->vga_legacy_alias = g_new(MemoryRegion, 1);
    memory_region_init_alias(s->vga_legacy_alias, OBJECT(s),
                             "ia64-vga-legacy-fixed",
                             pci_address_space(pci_dev),
                             IA64_VGA_LEGACY_BASE, IA64_VGA_LEGACY_SIZE);
    memory_region_add_subregion_overlap(get_system_memory(),
                                        IA64_VGA_LEGACY_BASE,
                                        s->vga_legacy_alias, 1);
}

#ifdef CONFIG_IA64_VPC_USB
static bool ia64_vpc_init_usb(IA64VpcMachineState *s, PCIBus *pci_bus,
                              Error **errp)
{
    MachineState *machine = MACHINE(s);
    USBBus *usb_bus;
    bool add_default_input;

    machine->usb |= defaults_enabled() && !machine->usb_disabled;
    if (!machine->usb) {
        return true;
    }

    {
        PCIBus *usb_pci_bus = pci_bus;
        int usb_devfn = -1;

        const char *ohci_type =
            IA64_VPC_MACHINE_GET_CLASS(s)->usb_ohci_type ?: "pci-ohci";

        ia64_vpc_seat(s, IA64_VPC_SEAT_USB, &usb_pci_bus, &usb_devfn);
        s->ohci_dev = pci_create_simple(usb_pci_bus, usb_devfn, ohci_type);
    }

    /*
     * The UHCI controller is function 2 of the south bridge on 460gx, so it
     * already exists by the time this runs.  zx1 has none: the rx2600's USB
     * is OHCI and EHCI (rx2600 capture 2026-10-03, DEV-3).
     */
    if (s->ifb != NULL) {
        s->uhci_dev = intel_82468gx_ifb_function(s->ifb,
                                                 IA64_460GX_IFB_USB_FUNCTION);
        if (s->uhci_dev == NULL) {
            error_setg(errp, "%s did not create its USB function",
                       TYPE_INTEL_82468GX_IFB);
            return false;
        }
    }

    add_default_input = defaults_enabled() && !s->i8042_enabled;
    if (add_default_input) {
        /*
         * Attach default USB input only when PS/2 is disabled. HID keyboards
         * become QEMU's active input handler, which would otherwise hide
         * firmware-visible PS/2 input before a guest USB stack exists.  Use
         * an absolute pointer so graphical front ends do not require a
         * relative-pointer grab.  Name the OHCI's bus rather than resolving
         * the only USB bus in the machine: with the south bridge's UHCI
         * present there is more than one.
         */
        usb_bus = USB_BUS(QLIST_FIRST(&DEVICE(s->ohci_dev)->child_bus));
        if (usb_bus == NULL) {
            error_setg(errp, "the OHCI controller has no USB bus");
            return false;
        }
        usb_create_simple(usb_bus, "usb-kbd");
        usb_create_simple(usb_bus, "usb-tablet");
    }
    return true;
}
#endif


/*
 * CPU state initialization — called on every reset.
 *
 * Sets up the CPU in physical mode with firmware entry point.
 * Note: ROM content is loaded by rom_reset() which may run before or
 * after this handler, so we must NOT read ROM content here.  PE32+
 * plabel parsing is deferred to the machine_done notifier.
 */
static void ia64_vpc_reset(void *opaque)
{
    IA64VpcMachineState *s = opaque;
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);
    uint32_t tristated = imc->tristated_agents ? imc->tristated_agents(s) : 0;
    CPUState *cs;

    CPU_FOREACH(cs) {
        IA64CPU *cpu = IA64_CPU(cs);

        cpu->outputs_tristated =
            extract32(tristated, extract64(ia64_cpu_geographic_id(cpu), 1, 2),
                      1);
        /* The CPUs are not children of the platform system bus. */
        ia64_cpu_reset_to_boot_info(cpu);
    }

    /* The 460GX chipset re-seeds its configuration store in its own reset. */

    if (!IA64_VPC_MACHINE_GET_CLASS(s)->has_south_bridge) {
        acpi_pm1_evt_reset(&s->acpi_regs);
        acpi_pm1_cnt_reset(&s->acpi_regs);
        acpi_pm_tmr_reset(&s->acpi_regs);
        /* A TMR_STS, where the board has one, waits for the top bit. */
        acpi_pm_tmr_calc_overflow_time(&s->acpi_regs);
        acpi_gpe_reset(&s->acpi_regs);
    }
#ifdef CONFIG_IA64_VPC_GRAPHICS
    /*
     * The synthetic INT10 ROM: a passive 2 KiB image at the legacy video-ROM
     * window for guests that read the video BIOS through the PCI ROM BAR.
     * What sits at 0xC0000 is firmware's business rather than the machine's --
     * a firmware that POSTs the card's own option ROM the legacy PC-AT way
     * shadows it over this -- so put the same image there whichever firmware
     * is about to run.
     */
    if (s->vga_dev != NULL) {
        ia64_vpc_reset_int10(s);
    }
#endif
}

/*
 * Machine-done notifier — runs after the first reset cycle completes,
 * so ROM content is guaranteed to be in guest memory.  Parse a firmware
 * plabel only when the firmware image is a valid IA-64 PE32+ binary.
 */
static IA64BootInfo ia64_vpc_boot_info(MachineState *machine,
                                       uint64_t firmware_base,
                                       unsigned int cpu_index,
                                       uint64_t entry,
                                       uint64_t global_pointer)
{
    /*
     * The firmware's CPU-assist region (SAL re-entry slots, debug
     * contexts/stacks, early RSE backing stores, boot memory stacks) sits at
     * the top of installed low RAM, as real IA-64 firmware places its SAL
     * scratch; the firmware derives the same base from the memory it probes.
     */
    uint64_t assist_base = IA64_FW_CPU_ASSIST_BASE_FOR(
        machine->ram_size, IA64_VPC_MACHINE_GET_CLASS(machine)->low_ram_top);
    IA64BootInfo info = {
        .firmware_base = firmware_base,
        .firmware_entry = entry,
        .global_pointer = global_pointer,
        .iva = firmware_base + IA64_FW_IVT_OFFSET,
        .bsp = assist_base + IA64_FW_EARLY_RSE_OFFSET +
            cpu_index * IA64_FW_EARLY_RSE_SIZE,
        .stack_pointer = assist_base + IA64_FW_CPU_ASSIST_SIZE - 16 -
            cpu_index * IA64_FW_CPU_STACK_SIZE,
        .rsc = IA64_RSC_MODE,
        /*
         * The PAL_PROC entry of this entry state: the microprogram battery
         * places its PAL stub at firmware_base + 0x60 (PAL_PROC_ENTRY).
         */
        .raw_pal_proc = firmware_base + 0x60,
        /* And its PALE_PMI return point next to it (PAL_PMI_RETURN). */
        .raw_pal_pmi_return = firmware_base + 0x80,
        /*
         * What the project firmware registers with the PAL emulation once it
         * runs (IA64_PAL_FIRMWARE_REGISTER), for an image at firmware_base:
         * the tests entered here run without one.
         */
        .firmware = {
            .image_base = firmware_base,
            .image_size = IA64_FW_CODE_SIZE,
            .ivt = firmware_base + IA64_FW_IVT_OFFSET,
            .sal_entry = firmware_base + IA64_FW_SAL_RUNTIME_ENTRY_OFF,
            .sal_return = firmware_base + IA64_FW_SAL_RUNTIME_RETURN_OFF,
            .sal_block = firmware_base + IA64_FW_SAL_DISPATCH_BLOCK_OFF,
            .assist_base = assist_base,
        },
        .powered_off = cpu_index != 0,
    };

    return info;
}

static void ia64_vpc_machine_done(Notifier *notifier, void *data)
{
    IA64VpcMachineState *s = container_of(notifier, IA64VpcMachineState,
                                          done_notifier);
    CPUState *cs;

    (void)data;

    /*
     * With no firmware at all, every processor comes up as the flat image
     * used to be entered: at the image base with a stack, a backing store
     * and cr.iva inside the image window, the boot processor running and
     * the others powered off.  That is what the microprogram battery and
     * the qtests build on; a guest never sees it.
     */
    if (s->realfw_entry == 0) {
        uint64_t fw_base = ia64_vpc_fw_base(s, current_machine->ram_size);

        CPU_FOREACH(cs) {
            IA64BootInfo info = ia64_vpc_boot_info(MACHINE(s), fw_base,
                                                   cs->cpu_index, fw_base,
                                                   fw_base);

            ia64_cpu_set_boot_info(IA64_CPU(cs), &info);
            ia64_cpu_reset_to_boot_info(IA64_CPU(cs));
        }
        return;
    }

    /*
     * Every processor leaves reset at SALE_ENTRY with the PALE_RESET exit
     * state (SDM vol. 2 11.2.2), the machine playing PAL.
     */
    {
        uint64_t entry = s->realfw_entry;

        CPU_FOREACH(cs) {
            IA64BootInfo info = {
                .firmware_base = s->realfw_base,
                .firmware_entry = entry,
                .iva = IA64_PAL_RESET_IVT_BASE,
                .raw_entry = true,
                /*
                 * SAL calls PAL procedures through the machine-planted stub
                 * (GR34; GR36's authentication procedure lands on the same
                 * dispatcher and returns not-implemented for unknown
                 * indices).  SAL_B stashes this in bank-0 GR18 and uses it
                 * for every static PAL call.  The RECOVERY_CHECK call
                 * offers the same full set, not the reduced one SDM vol. 2
                 * 11.2.2 names (the SDV's SAL_A calls PAL_PLATFORM_ADDR
                 * there, which is in it).
                 */
                .raw_pal_proc = IA64_PAL_ROM_BASE,
                .raw_pal_auth = IA64_PAL_ROM_BASE,
                /* PAL_RESET's return address for the RECOVERY_CHECK call. */
                .raw_pal_reset_return = IA64_PAL_RESET_RETURN,
                .raw_pal_pmi_return = IA64_PAL_PMI_RETURN,
                /*
                 * Every processor leaves reset together and runs SAL_A,
                 * which arbitrates the BSP through the SAC's write-once
                 * word at FEB0_0CC0h; the losers wait at FEB0_0CB0h for
                 * the BSP's release, then park in SAL_B polling cr.irr for
                 * the OS's wake-up IPI (SAL 3.2.3 step 4, "wake APs ...
                 * return them to rendezvous").  Powering them off here
                 * would leave the vendor MADT with one processor.
                 */
                .powered_off = false,
            };

            ia64_cpu_set_boot_info(IA64_CPU(cs), &info);
            ia64_cpu_reset_to_boot_info(IA64_CPU(cs));
        }
    }
}

static bool ia64_vpc_validate_configuration(MachineState *machine,
                                            IA64VpcMachineState *s,
                                            Error **errp)
{
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);

    if (machine->ram_size < IA64_FW_LOW_RAM_MIN) {
        g_autofree char *size = size_to_str(IA64_FW_LOW_RAM_MIN);

        error_setg(errp, "Invalid RAM size, should be at least %s", size);
        return false;
    }
    if (s->alat_full && machine->smp.cpus > 1) {
        error_setg(errp, "full ALAT emulation is not SMP-safe");
        return false;
    }
    if (imc->validate != NULL && !imc->validate(s, errp)) {
        return false;
    }
    return true;
}


/*
 * The PAL emulation ROM's content.  At +0x00 the PAL procedure entry stub,
 * PAL_COPY_PAL's copy of it included (target/ia64/arch/pal.c pal_copy_pal):
 *   break.m 0x100000 ;;  br.many b0 ;;
 * The translator services the break through ia64_pal_dispatch() when the
 * bundle sits at a recognized PAL entry address (env->pal.pal_proc_reset_addr,
 * seeded from IA64BootInfo.raw_pal_proc on every reset, or the copy).
 * At +0x20 PAL_RESET's return address (IA64_PAL_RESET_RETURN):
 *   break.m 0x100007 ;;  br.few . ;;
 * The translator turns the break at that address into the second SALE_ENTRY
 * call (ia64_cpu_pal_reset_return); the branch to itself is never reached.
 * At +0x40 PALE_PMI's return address (IA64_PAL_PMI_RETURN):
 *   break.m 0x100008 ;;  br.few . ;;
 * which resumes the context a PMI interrupted (ia64_pal_pmi_return).
 */

static const uint8_t ia64_pal_stub[96] = {
    0x0a, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
    0x11, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x00, 0x08, 0x00, 0x80, 0x00,
    0x0a, 0x38, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
    0x11, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
    0x0a, 0x40, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00,
    0x11, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
};

/* The NVRAM (type 1Eh) blocks a flash image's FIT declares. */
#define IA64_FLASH_NVRAM_BLOCKS_MAX 16

typedef struct IA64FlashNvramLayout {
    unsigned count;
    uint64_t addr[IA64_FLASH_NVRAM_BLOCKS_MAX];
    uint64_t size[IA64_FLASH_NVRAM_BLOCKS_MAX];
} IA64FlashNvramLayout;

/*
 * Read the NVRAM blocks from an image ending at 4 GiB.  False when it has no
 * reset pointer block naming a _FIT_ table inside it (the check
 * ia64_vpc_read_firmware makes of -bios), or more NVRAM blocks than fit.
 */
static bool ia64_vpc_flash_nvram_layout(const uint8_t *image,
                                        uint64_t image_size,
                                        IA64FlashNvramLayout *layout)
{
    uint64_t base = IA64_REALFW_WINDOW_END - image_size;
    uint64_t fit_ptr;
    const uint8_t *fit;
    uint32_t entries;
    uint32_t i;

    layout->count = 0;
    fit_ptr = ldq_le_p(image + (IA64_REALFW_PTR_FIT - base)) &
              IA64_REALFW_PTR_ADDR_MASK;
    if (fit_ptr < base || fit_ptr + 16 > IA64_REALFW_WINDOW_END) {
        return false;
    }
    fit = image + (fit_ptr - base);
    if (memcmp(fit, "_FIT_   ", 8) != 0) {
        return false;
    }
    entries = ldl_le_p(fit + 8) & 0xffffff;
    entries = MIN(entries, (IA64_REALFW_WINDOW_END - fit_ptr) / 16);
    for (i = 1; i < entries; i++) {
        const uint8_t *e = fit + i * 16;

        if ((e[14] & 0x7f) != IA64_FIT_TYPE_NVRAM) {
            continue;
        }
        if (layout->count == IA64_FLASH_NVRAM_BLOCKS_MAX) {
            return false;
        }
        layout->addr[layout->count] = ldq_le_p(e) & IA64_REALFW_PTR_ADDR_MASK;
        layout->size[layout->count] = (uint64_t)(ldl_le_p(e + 8) & 0xffffff) *
                                      16;
        layout->count++;
    }
    return true;
}

static bool ia64_vpc_flash_nvram_layout_has(const IA64FlashNvramLayout *l,
                                            uint64_t addr, uint64_t size)
{
    unsigned i;

    for (i = 0; i < l->count; i++) {
        if (l->addr[i] == addr && l->size[i] == size) {
            return true;
        }
    }
    return false;
}

static bool ia64_vpc_flash_nvram_layout_equal(const IA64FlashNvramLayout *a,
                                              const IA64FlashNvramLayout *b)
{
    unsigned i;

    if (a->count != b->count) {
        return false;
    }
    for (i = 0; i < a->count; i++) {
        if (!ia64_vpc_flash_nvram_layout_has(b, a->addr[i], a->size[i])) {
            return false;
        }
    }
    return true;
}

/* "0xfff90000+0x20000, ..." for an error message, "none" when empty. */
static char *ia64_vpc_flash_nvram_layout_str(const IA64FlashNvramLayout *l)
{
    GString *str = g_string_new(NULL);
    unsigned i;

    for (i = 0; i < l->count; i++) {
        g_string_append_printf(str, "%s0x%" PRIx64 "+0x%" PRIx64,
                               i ? ", " : "", l->addr[i], l->size[i]);
    }
    if (l->count == 0) {
        g_string_append(str, "none");
    }
    return g_string_free(str, false);
}

static bool ia64_vpc_buffer_is_filled(const uint8_t *buf, size_t len,
                                      uint8_t value)
{
    return len == 0 ||
           (buf[0] == value && memcmp(buf, buf + 1, len - 1) == 0);
}

static void ia64_vpc_flash_restore_nvram(uint8_t *contents,
                                         const uint8_t *kept,
                                         uint64_t image_size,
                                         const IA64FlashNvramLayout *layout)
{
    uint64_t base = IA64_REALFW_WINDOW_END - image_size;

    for (unsigned i = 0; i < layout->count; i++) {
        uint64_t addr = layout->addr[i];

        if (addr >= base && addr <= IA64_REALFW_WINDOW_END &&
            layout->size[i] <= IA64_REALFW_WINDOW_END - addr) {
            memcpy(contents + (addr - base), kept + (addr - base),
                   layout->size[i]);
        }
    }
}

/*
 * The flash's persistence file (machine option nvram=): a raw, writable
 * block backend the flash device loads from and writes back to, so what the
 * firmware keeps in its flash -- its NVRAM sector, and any other block it
 * programs -- survives across runs.  The pflash device requires the file to
 * be exactly the flash size.
 *
 * -bios names the firmware.  At power-on the machine programs the image's
 * FIT-declared components (every FIT entry other than NVRAM blocks and
 * unused slots), the FIT itself and the reset pointer block into the flash,
 * and leaves every other block as the file holds it.  The blocks a firmware
 * writes at run time therefore persist: the vendor SDV firmware programs
 * its FIT-1Eh NVRAM block and five undeclared blocks, never a component.
 *
 * When that changes a component, the image is another version, and the
 * machine programs all of it except the NVRAM blocks, as the SDV's update
 * tool does (WFlash64: "By default, previous NVRAM data will be
 * maintained").  The SDV images keep about 1.5 MiB of their code outside
 * the components, so the components alone would give a mix of two versions.
 *
 * A missing or empty file is created from the image, and a file holding
 * just the 64 KiB variable store of the earlier NVRAM window is imported
 * into the NVRAM sector.  A board whose RTC RAM is battery-backed keeps it
 * after the image (nvram_battery_size); a file without that area gets a new
 * battery's.  Every other file is refused and left unchanged,
 * as a flash update tool refuses to keep NVRAM it cannot keep (WFlash64:
 * "NVRAM not found or size mismatch.  Unable to preserve NVRAM"): one of
 * another size, a 64 KiB store the image has no NVRAM block for, and a
 * flash image whose FIT declares other NVRAM blocks than the image does --
 * programming this image's components into it would overwrite the data
 * another firmware keeps outside its NVRAM blocks (the vendor SDV
 * firmware's record store below 0xFFD00000).
 */
static void ia64_vpc_flash_refresh(uint8_t *contents, const uint8_t *image,
                                   uint64_t image_size, uint64_t fit_ptr,
                                   const IA64FlashNvramLayout *layout)
{
    uint64_t base = IA64_REALFW_WINDOW_END - image_size;
    const uint8_t *fit = image + (fit_ptr - base);
    uint32_t entries = ldl_le_p(fit + 8) & 0xffffff;
    g_autofree uint8_t *kept = g_memdup2(contents, image_size);

    entries = MIN(entries, (IA64_REALFW_WINDOW_END - fit_ptr) / 16);
    for (uint32_t i = 1; i < entries; i++) {
        const uint8_t *e = fit + i * 16;
        uint64_t addr = ldq_le_p(e) & IA64_REALFW_PTR_ADDR_MASK;
        uint64_t size = (uint64_t)(ldl_le_p(e + 8) & 0xffffff) * 16;
        uint8_t type = e[14] & 0x7f;

        if (type == IA64_FIT_TYPE_UNUSED || type == IA64_FIT_TYPE_NVRAM ||
            addr < base || addr > IA64_REALFW_WINDOW_END ||
            size > IA64_REALFW_WINDOW_END - addr) {
            continue;
        }
        memcpy(contents + (addr - base), image + (addr - base), size);
    }
    memcpy(contents + (fit_ptr - base), fit, (uint64_t)entries * 16);
    memcpy(contents + image_size - 48, image + image_size - 48, 48);
    /*
     * The NVRAM blocks last: a component's declared size may run into one
     * (the SDV's SAL_B entry ends 0x2E0 bytes inside its 1Eh block), and
     * what the firmware keeps there wins.
     */
    ia64_vpc_flash_restore_nvram(contents, kept, image_size, layout);
    if (memcmp(contents, kept, image_size) != 0) {
        memcpy(contents, image, image_size);
        ia64_vpc_flash_restore_nvram(contents, kept, image_size, layout);
    }
}

static BlockBackend *ia64_vpc_open_flash_backing(IA64VpcMachineState *s,
                                                 const char *path,
                                                 Error **errp)
{
    const uint8_t *image = s->fw_image;
    uint64_t image_size = s->fw_image_size;
    uint64_t battery = IA64_VPC_MACHINE_GET_CLASS(s)->nvram_battery_size;
    uint64_t sector = IA64_NVRAM_BASE - (IA64_REALFW_WINDOW_END - image_size);
    IA64FlashNvramLayout image_layout;
    g_autofree uint8_t *contents = NULL;
    g_autofree uint8_t *tail = NULL;
    g_autofree char *existing = NULL;
    gsize existing_size = 0;
    GError *gerr = NULL;
    QDict *options;
    BlockBackend *blk;

    /*
     * -bios passed ia64_vpc_read_firmware, so its FIT is valid; only a
     * table with too many NVRAM blocks is left to refuse.
     */
    if (!ia64_vpc_flash_nvram_layout(image, image_size, &image_layout)) {
        error_setg(errp, "firmware '%s' declares more than %d NVRAM blocks; "
                   "nvram '%s' was not opened", s->fw_image_name,
                   IA64_FLASH_NVRAM_BLOCKS_MAX, path);
        return NULL;
    }

    if (g_file_test(path, G_FILE_TEST_EXISTS) &&
        !g_file_get_contents(path, &existing, &existing_size, &gerr)) {
        error_setg(errp, "nvram '%s': cannot read: %s", path, gerr->message);
        g_error_free(gerr);
        return NULL;
    }
    /* Any file without the battery area gets a new battery's. */
    tail = g_malloc0(battery);
    if (battery != 0 && existing_size == image_size + battery) {
        memcpy(tail, existing + image_size, battery);
        existing_size = image_size;
    }
    if (existing_size == image_size) {
        IA64FlashNvramLayout file_layout;
        const uint8_t *file = (const uint8_t *)existing;

        if (ia64_vpc_flash_nvram_layout(file, image_size, &file_layout)) {
            if (!ia64_vpc_flash_nvram_layout_equal(&file_layout,
                                                   &image_layout)) {
                g_autofree char *file_str =
                    ia64_vpc_flash_nvram_layout_str(&file_layout);
                g_autofree char *image_str =
                    ia64_vpc_flash_nvram_layout_str(&image_layout);

                error_setg(errp, "nvram '%s' was written by a firmware with "
                           "other NVRAM blocks (file: %s; firmware '%s': %s); "
                           "the file was not changed, use a separate nvram "
                           "file for each firmware", path, file_str,
                           s->fw_image_name, image_str);
                return NULL;
            }
            contents = (uint8_t *)g_steal_pointer(&existing);
            ia64_vpc_flash_refresh(contents, image, image_size,
                                   s->fw_fit_ptr, &image_layout);
        } else if (ia64_vpc_buffer_is_filled(file, existing_size, 0x00) ||
                   ia64_vpc_buffer_is_filled(file, existing_size, 0xff)) {
            contents = g_memdup2(image, image_size);
        } else {
            error_setg(errp, "nvram '%s' is not a flash image: it has no "
                       "firmware interface table and is not blank; the file "
                       "was not changed", path);
            return NULL;
        }
    } else if (existing_size == IA64_NVRAM_SIZE) {
        if (sector + IA64_NVRAM_SIZE > image_size ||
            !ia64_vpc_flash_nvram_layout_has(&image_layout, IA64_NVRAM_BASE,
                                             IA64_NVRAM_SIZE)) {
            error_setg(errp, "nvram '%s' is a 64 KiB variable store, but "
                       "firmware '%s' has no 64 KiB NVRAM block at 0x%" PRIx64
                       " to import it into; the file was not changed", path,
                       s->fw_image_name, (uint64_t)IA64_NVRAM_BASE);
            return NULL;
        }
        contents = g_memdup2(image, image_size);
        memcpy(contents + sector, existing, IA64_NVRAM_SIZE);
    } else if (existing_size == 0) {
        contents = g_memdup2(image, image_size);
    } else {
        error_setg(errp, "nvram '%s' is %" G_GSIZE_FORMAT " bytes, but "
                   "firmware '%s' is a flash image of %" PRIu64 " bytes; the "
                   "file was not changed, use a separate nvram file for each "
                   "firmware", path, existing_size, s->fw_image_name,
                   image_size);
        return NULL;
    }
    contents = g_realloc(contents, image_size + battery);
    memcpy(contents + image_size, tail, battery);
    if (!g_file_set_contents(path, (const gchar *)contents,
                             image_size + battery, &gerr)) {
        error_setg(errp, "nvram '%s': cannot write: %s", path,
                   gerr->message);
        g_error_free(gerr);
        return NULL;
    }

    options = qdict_new();
    qdict_put_str(options, "driver", "raw");
    qdict_put_int(options, "size", image_size);
    blk = blk_new_open(path, NULL, options, BDRV_O_RDWR, errp);
    if (blk == NULL) {
        error_prepend(errp, "nvram '%s': ", path);
        return NULL;
    }
    if (battery != 0) {
        /*
         * A second view of the same file.  It writes only past the flash, so
         * it takes no image lock of its own.
         */
        options = qdict_new();
        qdict_put_str(options, "driver", "raw");
        qdict_put_int(options, "offset", image_size);
        qdict_put_int(options, "size", battery);
        qdict_put_str(options, "file.locking", "off");
        s->nvram_battery = blk_new_open(path, NULL, options, BDRV_O_RDWR,
                                        errp);
        if (s->nvram_battery == NULL) {
            error_prepend(errp, "nvram '%s': ", path);
            blk_unref(blk);
            return NULL;
        }
    }
    return blk;
}

/*
 * Read the firmware file: -bios, else the shipped default beside the
 * binary.  Not finding the default is not an error:
 * qtest brings this machine up with no firmware at all.  The file is
 * classified here, before the platform is built, because what it is
 * decides what the platform provides (a flash image carrying its own
 * NVRAM block needs no synthetic variable store).
 */
static bool ia64_vpc_read_firmware(IA64VpcMachineState *s,
                                   MachineState *machine, Error **errp)
{
    g_autofree char *path = NULL;
    const char *name;
    GError *gerr = NULL;
    gsize size = 0;

    if (machine->firmware != NULL) {
        name = machine->firmware;
        path = qemu_find_file(QEMU_FILE_TYPE_BIOS, name);
        if (path == NULL) {
            path = g_strdup(name);
        }
    } else {
        name = IA64_VPC_DEFAULT_FIRMWARE;
        path = qemu_find_file(QEMU_FILE_TYPE_BIOS, name);
        if (path == NULL) {
            return true;
        }
    }
    if (!g_file_get_contents(path, (gchar **)&s->fw_image, &size, &gerr)) {
        error_setg(errp, "failed to read firmware '%s': %s", name,
                   gerr->message);
        g_error_free(gerr);
        return false;
    }
    s->fw_image_size = size;
    s->fw_image_name = g_strdup(name);

    /*
     * A flash image is a whole number of 64 KiB blocks that ends at 4 GiB
     * with the architected reset pointer block in its last 48 bytes (SAL
     * sec 2.5): the FIT pointer at 4 GiB-32 and the SALE_ENTRY pointer at
     * 4 GiB-24 both point into it, and the FIT carries its signature.
     * Nothing else is a firmware image for this machine.
     */
    if (size != 0 && size <= IA64_REALFW_MAX_SIZE && (size & 0xffff) == 0) {
        uint64_t base = IA64_REALFW_WINDOW_END - size;
        uint64_t fit_ptr = ldq_le_p(s->fw_image + (IA64_REALFW_PTR_FIT - base))
                           & IA64_REALFW_PTR_ADDR_MASK;
        uint64_t sale_ptr = ldq_le_p(s->fw_image +
                                     (IA64_REALFW_PTR_SALE - base))
                            & IA64_REALFW_PTR_ADDR_MASK;

        if (fit_ptr >= base && fit_ptr + 16 <= IA64_REALFW_WINDOW_END &&
            sale_ptr >= base && sale_ptr < IA64_REALFW_WINDOW_END &&
            memcmp(s->fw_image + (fit_ptr - base), "_FIT_   ", 8) == 0) {
            s->fw_is_flash = true;
            s->fw_fit_ptr = fit_ptr;
            s->fw_sale_ptr = sale_ptr;
        }
    }
    if (!s->fw_is_flash) {
        error_setg(errp, "firmware '%s' is not a flash image: a whole "
                   "number of 64 KiB blocks, at most 8 MiB, with a reset "
                   "pointer block and a _FIT_ table", name);
        return false;
    }
    return true;
}

/*
 * The property cannot take an anonymous BlockBackend such as blk_new_open()
 * returns: it puts the device on one of its own over the same node.  The
 * opener's would stay behind with write permission and no device, and
 * bdrv_inactivate_all() refuses that at the end of every migration, so drop
 * it once the device holds the node.
 */
void ia64_vpc_nvram_attach(DeviceState *dev, const char *prop,
                           BlockBackend *blk)
{
    qdev_prop_set_drive(dev, prop, blk);
    blk_unref(blk);
}

/*
 * The zx1 board keeps its settings in the PDH battery-backed SRAM and in its
 * BMC, so its `nvram=` file is a raw image of that part followed by the BMC's
 * tokens and its logs.  A file of just the part was kept before the BMC was,
 * and one without the logs before those were; each gains the area of a new
 * BMC.  A file of another size belongs to another part -- a
 * flash image, or the 64 KiB store this firmware used to keep in one -- and
 * scripts/ia64-nvram.py converts it.  Only the size is checked: a store of the
 * right size that this firmware cannot read is the firmware's own business,
 * which asks before it resets one.
 */
BlockBackend *ia64_vpc_open_pdh_store(const char *path, Error **errp)
{
    const uint64_t size = LONGSPEAK_PDH_STORE_SIZE;
    g_autofree char *existing = NULL;
    gsize existing_size = 0;
    GError *gerr = NULL;
    QDict *options;
    BlockBackend *blk;

    if (g_file_test(path, G_FILE_TEST_EXISTS) &&
        !g_file_get_contents(path, &existing, &existing_size, &gerr)) {
        error_setg(errp, "nvram '%s': cannot read: %s", path, gerr->message);
        g_error_free(gerr);
        return NULL;
    }
    if (existing_size == 0) {
        g_autofree char *blank = g_malloc0(size);

        /* A new file is a new battery: the firmware formats it itself. */
        if (!g_file_set_contents(path, blank, size, &gerr)) {
            error_setg(errp, "nvram '%s': cannot write: %s", path,
                       gerr->message);
            g_error_free(gerr);
            return NULL;
        }
    } else if (existing_size == IA64_PDH_BBSRAM_SIZE ||
               existing_size == size - LONGSPEAK_PDH_STORE_LOGS) {
        const size_t rest = size - existing_size;
        g_autofree char *blank = g_malloc0(rest);
        int fd = qemu_open(path, O_WRONLY | O_APPEND, errp);

        if (fd < 0) {
            return NULL;
        }
        if (qemu_write_full(fd, blank, rest) != rest) {
            error_setg_errno(errp, errno, "nvram '%s': cannot write", path);
            qemu_close(fd);
            return NULL;
        }
        qemu_close(fd);
    } else if (existing_size != size) {
        error_setg(errp, "nvram '%s' is %" G_GSIZE_FORMAT " bytes, but this "
                   "board keeps its settings in a %" PRIu64 "-byte file, the "
                   "PDH store and the BMC's tokens and logs; the file was not "
                   "changed, convert it with scripts/ia64-nvram.py", path,
                   existing_size, size);
        return NULL;
    }

    options = qdict_new();
    qdict_put_str(options, "driver", "raw");
    blk = blk_new_open(path, NULL, options, BDRV_O_RDWR, errp);
    if (blk == NULL) {
        error_prepend(errp, "nvram '%s': ", path);
    }
    return blk;
}

/*
 * Map a flash image so that its end lands exactly at 4 GiB, and take the
 * boot entry from the architected SALE_ENTRY pointer at 4 GiB-24.  The
 * flash window lies inside the ia64-firmware-address-space RAM region.
 * The vendor SDV image and the project firmware's flash image both come
 * through here.
 */
static bool ia64_vpc_load_flash(IA64VpcMachineState *s, Error **errp)
{
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);
    uint64_t part = imc->flash_part_size != 0 ? imc->flash_part_size
                                              : s->fw_image_size;
    uint64_t base = IA64_REALFW_WINDOW_END - part;

    /*
     * The flash is a real Intel-CFI (command-set 0x0001) part: SDV firmware
     * probes it during QuickBoot (write 0x50 Clear-Status, 0x70 Read-Status,
     * read the WSM-ready bit 0x80, 0xff Read-Array) and uses it as writable
     * non-volatile storage for EFI settings / boot config in the FIT-0x1E
     * NVRAM sector.  Model it with pflash_cfi01 (the Intel CFI flash device)
     * initialized from the vendor image, overlaying the firmware address
     * space (priority above the identity RAM region) so its command interface
     * shadows plain RAM at the flash window.  The board says which part it
     * carries; see IA64VpcMachineClass::flash_part_size.
     */
    {
        DeviceState *dev = qdev_new(TYPE_PFLASH_CFI01);
        MemoryRegion *flash_mr;
        bool persistent = false;

        if (s->nvram_path != NULL &&
            !IA64_VPC_MACHINE_GET_CLASS(s)->nvram_is_pdh_store) {
            BlockBackend *blk = ia64_vpc_open_flash_backing(s, s->nvram_path,
                                                            errp);

            if (blk == NULL) {
                return false;
            }
            ia64_vpc_nvram_attach(dev, "drive", blk);
            persistent = true;
        }

        qdev_prop_set_uint32(dev, "num-blocks", part / imc->flash_sector_len);
        qdev_prop_set_uint64(dev, "sector-length", imc->flash_sector_len);
        qdev_prop_set_uint8(dev, "width", imc->flash_strata ? 2 : 1);
        qdev_prop_set_uint8(dev, "device-width", imc->flash_strata ? 2 : 0);
        qdev_prop_set_bit(dev, "strataflash", imc->flash_strata);
        qdev_prop_set_bit(dev, "big-endian", 0);
        /*
         * JEDEC identity the firmware checks.  It byte-reads read-ID offset
         * 0 for the manufacturer and offset 1 for the device, then combines
         * them.  pflash returns id0<<8|id1 at word offset 0 and id2<<8|id3
         * at word offset 1, so a byte read of offset 0 yields id1 (hold the
         * manufacturer there) and a byte read of offset 1 yields id3 (hold
         * the device there).  id0 also carries the device so that a 16-bit
         * read of offset 0 reads device<<8|manufacturer too.  With a device
         * width, id0 and id1 are the words 0 and 1 themselves.
         */
        qdev_prop_set_uint16(dev, "id0", imc->flash_strata ?
                                         imc->flash_manufacturer_id :
                                         imc->flash_device_id);
        qdev_prop_set_uint16(dev, "id1", imc->flash_strata ?
                                         imc->flash_device_id :
                                         imc->flash_manufacturer_id);
        qdev_prop_set_uint16(dev, "id2", 0x0000);
        qdev_prop_set_uint16(dev, "id3", imc->flash_device_id);
        qdev_prop_set_bit(dev, "block-locking", imc->flash_block_locking);
        /*
         * Firmware programs the NVRAM sector a byte at a time; batch the
         * backing file's writes rather than paying one host write per byte.
         */
        qdev_prop_set_uint32(dev, "x-flush-delay-ms", 50);
        qdev_prop_set_string(dev, "name", "ia64-realfw-flash");
        sysbus_realize_and_unref(SYS_BUS_DEVICE(dev), &error_fatal);

        s->realfw_flash = PFLASH_CFI01(dev);
        flash_mr = pflash_cfi01_get_memory(s->realfw_flash);
        memory_region_add_subregion_overlap(get_system_memory(), base,
                                            flash_mr, 2);
        if (imc->flash_block_locking) {
            /* The Firmware Hub's registers answer with A22 low (SSDM 11.1.27.1). */
            memory_region_add_subregion_overlap(
                get_system_memory(), base - 4 * MiB,
                sysbus_mmio_get_region(SYS_BUS_DEVICE(dev), 1), 2);
        }
        /*
         * Without a persistence file the flash starts from the vendor image
         * every boot; with one the pflash device has already loaded the
         * (possibly firmware-updated) contents from the backing file, so the
         * image copy would clobber them.
         */
        if (!persistent) {
            uint8_t *ram = memory_region_get_ram_ptr(flash_mr);

            /* An erased block reads 0xFF; the image takes the top of it. */
            memset(ram, 0xff, part - s->fw_image_size);
            memcpy(ram + (part - s->fw_image_size), s->fw_image,
                   s->fw_image_size);
        }
        ia64_vpc_seed_nvram_defaults(s, memory_region_get_ram_ptr(flash_mr),
                                     base);
    }

    rom_add_blob_fixed("ia64-pal-stub", ia64_pal_stub,
                       sizeof(ia64_pal_stub),
                       IA64_PAL_ROM_BASE);

    {
        /* Branch-to-self bundle (MIB: nop.m; nop.i; br.few 0). */
        static const uint8_t self_branch[16] = {
            0x11, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
        };
        g_autofree uint8_t *ivt = g_malloc(IA64_PAL_RESET_IVT_SIZE);
        size_t off;

        for (off = 0; off < IA64_PAL_RESET_IVT_SIZE; off += sizeof(self_branch)) {
            memcpy(ivt + off, self_branch, sizeof(self_branch));
        }
        rom_add_blob_fixed("ia64-pal-reset-ivt", ivt, IA64_PAL_RESET_IVT_SIZE,
                           IA64_PAL_RESET_IVT_BASE);
    }

    s->realfw_base = base;
    s->realfw_entry = s->fw_sale_ptr;
    return true;
}


static bool ia64_vpc_load_firmware(IA64VpcMachineState *s, Error **errp)
{
    if (s->fw_image == NULL) {
        return true;
    }
    return ia64_vpc_load_flash(s, errp);
}

static bool ia64_vpc_build(MachineState *machine, Error **errp)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(machine);
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_GET_CLASS(s);
    IA64CPU *cpu;
    DeviceState *pci_host;
    DeviceState *iosapic;
    PCIBus *pci_bus;
    ISABus *isa_bus;
    ISADevice *i8042 = NULL;
    MemoryRegion *pci_io;
    uint32_t seat_slots = 0;
#ifdef CONFIG_IA64_VPC_STORAGE
    DriveInfo *sata_drives[6] = { NULL };
    AHCIPCIState *ahci;
#endif
    int i;

    if (!ia64_vpc_validate_configuration(machine, s, errp)) {
        return false;
    }

    ia64_vpc_map_ram(s);
    ia64_vpc_map_unclaimed(s);
    if (!ia64_vpc_map_firmware_address_space(s, errp)) {
        return false;
    }
    if (!ia64_vpc_read_firmware(s, machine, errp)) {
        return false;
    }

    for (i = 0; i < machine->smp.cpus; i++) {
        uint32_t threads = MAX(machine->smp.threads, 1U);
        uint32_t cores = MAX(machine->smp.cores, 1U);
        uint32_t per_socket = threads * cores;
        uint32_t package_base = (i / per_socket) * per_socket;
        cpu = IA64_CPU(object_new(machine->cpu_type));
        cpu->alat_full = s->alat_full;
        cpu->input_clock_hz = imc->bus_clock_hz;
        cpu->socket_id = i / per_socket;
        cpu->core_id = (i / threads) % cores;
        cpu->thread_id = i % threads;
        cpu->cores_per_socket = cores;
        cpu->threads_per_core = threads;
        cpu->package_base = package_base;
        cpu->package_cpus = MIN(per_socket,
                                machine->smp.cpus - package_base);
        /*
         * GR33 at SALE_ENTRY and PAL_FIXED_ADDR; the firmware derives the
         * processor's LID from it.  Boards without a table use the CPU index.
         * A geographic id the user set by hand (-global ia64-cpu.geographic-id,
         * applied when the object is created) stays: it is a debugging knob,
         * and every board has a table now.
         */
        if (imc->processor_ids != NULL &&
            object_property_get_uint(OBJECT(cpu), "geographic-id",
                                     &error_abort) == UINT32_MAX) {
            qdev_prop_set_uint32(DEVICE(cpu), "geographic-id",
                                 imc->processor_ids[MIN(i,
                                                        imc->nprocessor_ids - 1)]);
        }
        if (!qdev_realize_and_unref(DEVICE(cpu), NULL, errp)) {
            return false;
        }
    }
    ia64_vpc_map_lsapic(s);

    iosapic = NULL;
    if (!imc->iosapic_only_for_i8042 || s->i8042_enabled) {
        iosapic = qdev_new(TYPE_IA64_IOSAPIC);
        if (imc->iosapic_pins != 0) {
            qdev_prop_set_uint32(iosapic, "num-pins", imc->iosapic_pins);
            qdev_prop_set_uint32(iosapic, "version", imc->iosapic_version);
            qdev_prop_set_uint8(iosapic, "face", imc->iosapic_face);
        }
        if (!sysbus_realize_and_unref(SYS_BUS_DEVICE(iosapic), errp)) {
            return false;
        }
        sysbus_mmio_map(SYS_BUS_DEVICE(iosapic), 0, IA64_IOSAPIC_BASE);
    }

    if (!ia64_vpc_load_firmware(s, errp)) {
        return false;
    }

    /*
     * The firmware IVT now lives inside the image (.fw_ivt), so the
     * historical machine-side fill is gone.
     */

    /* Defer PE32+ plabel parsing until after ROM content is loaded */
    s->done_notifier.notify = ia64_vpc_machine_done;
    qemu_add_machine_init_done_notifier(&s->done_notifier);

    pci_host = qdev_new(TYPE_IA64_PCI_HOST_BRIDGE);
    s->pci_host_dev = pci_host;
    qdev_prop_set_bit(pci_host, "fixed-window", !imc->pci_decode_by_ranges);
    qdev_prop_set_bit(pci_host, "routed-io", imc->pci_decode_by_ranges);
    if (imc->pci0_intx != NULL) {
        ia64_pci_host_set_intx_routes(pci_host, imc->pci0_intx,
                                      imc->pci0_nintx,
                                      imc->pci0_intx_fallback);
    }
    if (!sysbus_realize_and_unref(SYS_BUS_DEVICE(pci_host), errp)) {
        return false;
    }
    pci_bus = PCI_BUS(qdev_get_child_bus(pci_host, "pci"));

    /*
     * The board's core chipset: its DMA-translation device is created before
     * any other PCI device so its pci_setup_iommu() installs the bus-master
     * DMA routing before any master's address space is resolved, and its
     * further PCI roots come with it.
     */
    if (!imc->build_chipset(s, pci_host, pci_bus, pci_bus->address_space_io,
                            iosapic, errp)) {
        return false;
    }
    /*
     * Slot 0 is intentionally empty in the default machine.  Reserve it while
     * creating the built-in devices so their historical slot numbers remain
     * stable, then release it for an explicitly requested PCI controller.
     */
    pci_bus_set_slot_reserved_mask(pci_bus, 1U << 0);
    /*
     * A seat the board names on this bus must still be free when its device
     * arrives, so keep it out of automatic placement until then.
     */
    {
        static const IA64VpcSeat seats[] = {
            IA64_VPC_SEAT_SCSI, IA64_VPC_SEAT_USB, IA64_VPC_SEAT_IDE,
        };
        unsigned int n;

        for (n = 0; n < ARRAY_SIZE(seats); n++) {
            PCIBus *seat_bus = pci_bus;
            int seat_devfn = -1;

            imc->seat(s, seats[n], &seat_bus, &seat_devfn);
            if (seat_devfn >= 0 && seat_bus == pci_bus) {
                seat_slots |= 1U << PCI_SLOT(seat_devfn);
            }
        }
        pci_bus_set_slot_reserved_mask(pci_bus, seat_slots);
    }
    pci_io = pci_bus->address_space_io;
    /*
     * A board with a south bridge carries its ACPI block there (the 460GX's
     * 82468GX IFB at A00h), the zx1 board in its PDH.
     */
    if (!imc->has_south_bridge) {
        ia64_vpc_init_acpi_pm(s);
    }
    s->host_pci_bus = pci_bus;

    /*
     * The i2000's COM ports: the Super I/O's UART1 at 3F8h on IRQ 4 is the
     * console, which is what the vendor DSDT reports for it (UAR1, LDN 4)
     * and what its firmware talks to; the Super I/O moves it where its
     * configuration says once the board's ISA bus is up.  The i2000 wires
     * no second port: a debug port, when configured, is a machine addition
     * at 2F8h on IRQ 3.  Early IA-64 kernel debuggers predate the
     * ACPI DBGP table and drive these fixed ports directly (Windows
     * Whistler build 2462's kdcom.dll hardcodes 0x3f8/0x2f8/0x3e8/0x2e8
     * through HAL's READ_PORT_UCHAR/WRITE_PORT_UCHAR), so /debugport=com2
     * reaches the debug chardev and com1 the console.  ISA IRQs 0..15 are
     * the platform interrupt controller's first inputs.
     */
    if (imc->legacy_com1_console) {
        s->console_uart = ia64_460gx_uart_create(
            pci_io, IA64_460GX_COM1_IO_BASE,
            qdev_get_gpio_in(iosapic, IA64_460GX_COM1_IRQ), serial_hd(0));
        if (debug_port_get_chardev()) {
            s->debug_uart = ia64_460gx_uart_create(
                pci_io, IA64_460GX_COM2_IO_BASE,
                qdev_get_gpio_in(iosapic, IA64_460GX_COM2_IRQ),
                debug_port_get_chardev());
        }
    }
    /* Each board routes its roots' INTx above the ISA range. */
    imc->wire_intx(s, pci_host, iosapic);

    /*
     * AHCI remains available for guests that support SATA.  Firmware boot
     * storage is provided by the LSI SCSI HBA below.  ahci=off removes the
     * controller entirely: guests without a SATA driver (e.g. Windows XP
     * IA-64) then see neither an unknown PCI device nor its INTx line,
     * which the INTx swizzle would otherwise share with the VGA slot.
     * Slot 1 stays reserved so the remaining devices keep their BDFs.
     */
#ifdef CONFIG_IA64_VPC_STORAGE
    if (s->ahci_enabled) {
        ahci = ICH9_AHCI(pci_create_simple(pci_bus,
                                           PCI_DEVFN(imc->ahci_slot, 0),
                                           TYPE_ICH9_AHCI));
        g_assert(ahci->ahci.ports <= ARRAY_SIZE(sata_drives));
        /*
         * The AHCI ports and the IDE controller both present an ATA "if=ide"
         * bus.  IDE owns those drives whenever it is there to own them --
         * always on a board with the south bridge, and with ide=on
         * elsewhere -- so only bind if=ide media to SATA otherwise; a user
         * can still attach disks to this controller explicitly.
         */
        if (!s->ide_enabled && !ia64_vpc_has_south_bridge(s)) {
            ide_drive_get(sata_drives, ahci->ahci.ports);
            ahci_ide_create_devs(&ahci->ahci, sata_drives);
        }
    } else {
        pci_bus_set_slot_reserved_mask(pci_bus, 1U << imc->ahci_slot);
    }
#endif

    /*
     * The board's south bridge and ISA bus, with the 460GX board's RTC and
     * the legacy interrupt inputs (which drive the matching IOSAPIC inputs).
     */
    isa_bus = imc->build_isa(s, pci_bus, pci_io, iosapic, errp);
    if (isa_bus == NULL) {
        return false;
    }

#ifdef CONFIG_IA64_VPC_PS2
    if (s->i8042_enabled) {
        i8042 = isa_new(TYPE_I8042);

        /*
         * Model the PS/2 serial transfer latency of the Super I/O KBC (see
         * the LPC47B27 that real Merced platforms carry).  Presenting mouse
         * and keyboard bytes synchronously with the guest port access lets a
         * solicited AUX reply race the psmouse driver's unlocked command
         * bookkeeping across CPUs and fatally dereference a not-yet-installed
         * protocol_handler; the throttle spaces bytes at ~1 ms as on hardware.
         */
        object_property_set_bool(OBJECT(i8042), "kbd-throttle", true,
                                 &error_abort);
        if (!isa_realize_and_unref(i8042, isa_bus, errp)) {
            return false;
        }
    }
#endif
    if (s->super_io) {
        SMSCLPC47B27xState *sio = SMSC_LPC47B27X(s->super_io);

        if (s->console_uart) {
            smsc_lpc47b27x_attach_uart1(sio, SYS_BUS_DEVICE(s->console_uart));
        }
        if (i8042) {
            smsc_lpc47b27x_attach_kbc(sio, i8042);
        }
    }

#ifdef CONFIG_IA64_VPC_USB
    if (!ia64_vpc_init_usb(s, pci_bus, errp)) {
        return false;
    }
#endif

    /*
     * The SCSI HBA the board carries (scsi=): the QLogic ISP12160 at 01:00.0
     * on the i2000's first WXB bus, the LSI on rx2600/zx2000.  Another model
     * can take the seat for an image installed against it; further adapters
     * come from -device.  The seat adapter is created here, before anything
     * else that places itself automatically, so it claims the drives given
     * without an interface and keeps the rest of the map fixed.  Device 4
     * of the 460gx compatibility bus, where the LSI used to live, belongs to
     * the CS4281 audio.
     */
#ifdef CONFIG_IA64_VPC_STORAGE
    if (s->scsi_model != IA64_VPC_SCSI_NONE) {
        PCIBus *scsi_bus = pci_bus;
        int scsi_devfn = -1;

        ia64_vpc_seat(s, IA64_VPC_SEAT_SCSI, &scsi_bus, &scsi_devfn);
        switch (s->scsi_model) {
        case IA64_VPC_SCSI_LSI53C895A:
            if (!ia64_vpc_init_lsi(scsi_bus, scsi_devfn, errp)) {
                return false;
            }
            break;
        case IA64_VPC_SCSI_ISP12160:
            ia64_vpc_init_isp(scsi_bus, scsi_devfn);
            break;
        case IA64_VPC_SCSI_LSI53C1030:
            if (!ia64_vpc_init_mpt(scsi_bus, scsi_devfn, errp)) {
                return false;
            }
            break;
        default:
            g_assert_not_reached();
        }
    }
#endif

#ifdef CONFIG_IA64_VPC_GRAPHICS
    /*
     * The graphics adapter sits where the board puts its AGP master: behind
     * the Mercury bridge on zx1, behind the GXB expander on 460gx.
     */
    {
    PCIBus *vga_bus = pci_bus;
    int vga_devfn = -1;
    unsigned int vga_slot;
    const char *vga_model = ia64_vpc_vga_model(s);

    ia64_vpc_seat(s, IA64_VPC_SEAT_VGA, &vga_bus, &vga_devfn);
    vga_slot = PCI_SLOT(vga_devfn);

    /*
     * vga= names the device, so the board creates it at its own seat and
     * reports the display itself, or -vga says none was made
     * (system/vl.c:2895).  Only the -vga case goes through pci_vga_init(),
     * which knows the types this option does not name.
     *
     * The Mach64 3D Rage (DEV_4752/4754) is a PCI 2D adapter with no AGP.
     * The NVIDIA Quadro2 Pro (NV15GL, 10de:0153) is an AGP graphics master
     * with a 16 MB MMIO BAR0 and a 128 MB prefetchable framebuffer BAR1,
     * which ia64_vpc_configure_vga() maps in the NVIDIA layout.
     */
    if (vga_model == NULL) {
        s->vga_dev = pci_vga_init(vga_bus);
    } else if (g_strcmp0(vga_model, "none") == 0) {
        s->vga_dev = NULL;
    } else {
        const char *type = "ati-vga";

        if (g_strcmp0(vga_model, "mach64") == 0) {
            type = "mach64-vga";
        } else if (g_strcmp0(vga_model, "nv15gl") == 0) {
            type = "nv15gl-vga";
        } else if (g_strcmp0(vga_model, "std") == 0) {
            type = "VGA";
        }
        s->vga_dev = pci_new(PCI_DEVFN(vga_slot, 0), type);
        if (g_strcmp0(vga_model, "rage128gl") == 0 ||
            g_strcmp0(vga_model, "rage128glpci") == 0) {
            qdev_prop_set_string(DEVICE(s->vga_dev), "model", vga_model);
        } else if (g_strcmp0(vga_model, "rv100") == 0) {
            /*
             * The rx2600's iLO MP card (run 4): a 64 MiB framebuffer BAR and
             * a 128 KiB ROM BAR.  Its one connector is a VGA connector; the
             * monitor's DDC on GPIO_VGA_DDC is the Radeon drivers' line for
             * it (radeon_combios.c DDC_VGA), not measured on the card.
             */
            qdev_prop_set_string(DEVICE(s->vga_dev), "model", "rv100");
            qdev_prop_set_uint64(DEVICE(s->vga_dev), "x-linear-aper-size",
                                 64 * MiB);
            qdev_prop_set_uint32(DEVICE(s->vga_dev), "romsize", 128 * KiB);
            qdev_prop_set_bit(DEVICE(s->vga_dev), "ddc-vga", true);
        }
        if (!pci_realize_and_unref(s->vga_dev, vga_bus, errp)) {
            return false;
        }
        vga_interface_created = true;
    }
    /*
     * The GART scoping above assumes the graphics device is the AGP master at
     * the expected slot.  pci_vga_init() auto-assigns the lowest free slot,
     * which is IA64_MERCURY_VGA_SLOT on the (empty) Mercury bus and
     * the board's VGA seat; fail loudly if that ever drifts.
     */
    if (s->vga_dev != NULL &&
        s->vga_dev->devfn != PCI_DEVFN(vga_slot, 0)) {
        error_setg(errp, "graphics device landed at devfn %#x, expected %#x",
                   s->vga_dev->devfn, PCI_DEVFN(vga_slot, 0));
        return false;
    }
    }
#endif
    if (!ia64_vpc_enable_vga_legacy_switch(s->vga_dev, errp)) {
        return false;
    }
    ia64_vpc_identify_vga(s->vga_dev);
    ia64_vpc_map_vga_legacy_window(s, s->vga_dev);
#ifdef CONFIG_IA64_VPC_GRAPHICS
    if (s->vga_dev != NULL) {
        ia64_vpc_init_int10(s, pci_io);
    }
#endif
    /*
     * Reserve the board's audio seat before any auto-placed adapter is
     * created, so that the slot map does not depend on whether the CS4281
     * is switched on: an add-in card must not land there.  The reservation
     * is dropped again below when the CS4281 is created.
     */
    {
        PCIBus *audio_bus = pci_bus;
        int audio_devfn = -1;

        ia64_vpc_seat(s, IA64_VPC_SEAT_AUDIO, &audio_bus, &audio_devfn);
        if (audio_devfn >= 0) {
            pci_bus_set_slot_reserved_mask(audio_bus,
                                           1U << PCI_SLOT(audio_devfn));
        }
    }

#ifdef CONFIG_IA64_VPC_NETWORK
    ia64_vpc_init_network(s, pci_bus);
#endif

    /*
     * The real i2000 carries a CS4281 codec on its I/O board, so audio=on
     * models a device the platform actually had.  It is off by default:
     * adding a PCI function changes what an installed guest enumerates, and
     * nothing in the firmware needs it.  Created after every other device so
     * enabling it cannot move another function's BDF.
     */
#ifdef CONFIG_IA64_VPC_AUDIO
    if (s->audio_enabled) {
        PCIBus *audio_bus = pci_bus;
        int audio_devfn = -1;

        ia64_vpc_seat(s, IA64_VPC_SEAT_AUDIO, &audio_bus, &audio_devfn);
        if (audio_devfn >= 0) {
            pci_bus_clear_slot_reserved_mask(audio_bus,
                                             1U << PCI_SLOT(audio_devfn));
        }
        pci_create_simple(audio_bus, audio_devfn, TYPE_CS4281);
    }
#endif
    /* A seat whose device is off is an ordinary free slot. */
    pci_bus_clear_slot_reserved_mask(pci_bus,
                                     (1U << 0) | (1U << imc->ahci_slot) |
                                     seat_slots);

    /*
     * The Programmable Interrupt Device's face in configuration space.  Its
     * function -- the SAPIC message block every interrupt in the machine is
     * delivered through -- is the IOSAPIC created above; this is the same
     * chip seen by a guest enumerating the compatibility bus, which is where
     * a 460GX platform carries it (SSDM 1.7.2).  It takes slot 0, which the
     * CMD646 vacated when storage moved onto the south bridge.
     */
    if (ia64_vpc_has_south_bridge(s)) {
        if (!pci_realize_and_unref(pci_new(PCI_DEVFN(IA64_460GX_PID_SLOT, 0),
                                           TYPE_IA64_460GX_PID),
                                   pci_bus, errp)) {
            return false;
        }
    }

#ifdef CONFIG_IA64_VPC_STORAGE
    /*
     * The i2000's IDE controller is function 1 of the south bridge, so it is
     * part of the board and not switchable: the ide= option has no effect
     * there, and any if=ide media binds across its two channels.  Both
     * channels are in compatibility mode and decode the fixed legacy ports,
     * so only the bus-master BAR is placed.
     *
     * On zx1, which has no such bridge, the board's own controller sits at
     * device 2 of PCI0, the rx2600's CMD649 (ide=off removes it): the
     * firmware's fixed PCI-I/O table and the DSDT _PRT describe an IDE
     * function there.  The firmware assigns its I/O BARs on demand, exactly
     * as for a hand-attached -device cmd646-ide.  The rx2600's optical drive
     * is its primary master (rx2600 capture 2026-10-04, dmesg: "hda: DV-28E-B,
     * ATAPI CD/DVD-ROM drive"); with no drive in the bay and no disk, HP's
     * EFI boot manager has no block device at all and frees a null buffer
     * (FF80_0000 image, rva 0x27290: the EFI 1.10 boot manager's disk search).
     */
    if (s->ifb != NULL) {
        s->ide_dev = intel_82468gx_ifb_function(s->ifb,
                                                IA64_460GX_IFB_IDE_FUNCTION);
        pci_ide_create_devs(s->ide_dev);
    } else if (s->ide_enabled) {
        PCIBus *ide_bus = pci_bus;
        int ide_devfn = -1;

        ia64_vpc_seat(s, IA64_VPC_SEAT_IDE, &ide_bus, &ide_devfn);
        s->ide_dev = pci_new(ide_devfn,
                             imc->ide_type ? imc->ide_type : "cmd646-ide");
        qdev_prop_set_uint32(DEVICE(s->ide_dev), "secondary", 1);
        if (!pci_realize_and_unref(s->ide_dev, ide_bus, errp)) {
            return false;
        }
        pci_ide_create_devs(s->ide_dev);
        if (imc->ide_optical && defaults_enabled() &&
            drive_get(IF_IDE, 0, 0) == NULL) {
            DeviceState *cd = qdev_new("ide-cd");

            qdev_prop_set_uint32(cd, "unit", 0);
            if (!qdev_realize_and_unref(cd,
                                        BUS(&PCI_IDE(s->ide_dev)->bus[0]),
                                        errp)) {
                return false;
            }
        }
    }
#endif

    /* The south bridge's ACPI block, where there is one, takes the button. */
    if (!imc->has_south_bridge) {
        s->powerdown_notifier.notify = ia64_vpc_powerdown_req;
        qemu_register_powerdown_notifier(&s->powerdown_notifier);
    }

    qemu_register_reset(ia64_vpc_reset, s);
    s->pci_fixup_reset = object_new(TYPE_IA64_PCI_FIXUP_RESET);
    IA64_PCI_FIXUP_RESET(s->pci_fixup_reset)->machine = s;
    qemu_register_resettable(s->pci_fixup_reset);
    if (vmstate_register_with_alias_id(NULL, 0, &vmstate_ia64_vpc, s,
                                       -1, 0, errp) < 0) {
        return false;
    }
    s->vmstate_registered = true;
    return true;
}

static void ia64_vpc_init(MachineState *machine)
{
    Error *err = NULL;

    if (!ia64_vpc_build(machine, &err)) {
        error_propagate(&error_fatal, err);
    }
}

static void ia64_vpc_machine_instance_init(Object *obj)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    s->fw_map_quirk_disable = IA64_VPC_FW_QUIRK_DEFAULT_DISABLE;
    s->fw_relocate = true;
    /*
     * XFree86's vga driver times the frames at port 3DAh to find the pixel
     * clocks.  -vga <type>,retrace=dumb still selects QEMU's own default.
     */
    vga_retrace_method = VGA_RETRACE_PRECISE;

    s->i8042_enabled = IA64_VPC_MACHINE_GET_CLASS(s)->i8042_default;
#ifdef CONFIG_IA64_VPC_STORAGE
    /*
     * Default the SATA controller off: Windows XP/2003 IA-64 ship no inbox
     * AHCI driver and otherwise see an unidentified PCI device, so the guest
     * that most wants storage is better served booting off the SCSI HBA.
     * Re-enable with ahci=on for SATA-aware guests.  A board without a south
     * bridge has its IDE controller only where the board carries one.
     */
    s->ahci_enabled = false;
    s->audio_enabled = false;
    s->scsi_model = IA64_VPC_MACHINE_GET_CLASS(s)->scsi_default;
    s->ide_enabled = IA64_VPC_MACHINE_GET_CLASS(s)->ide_default;
    s->firmware_ide_dma = true;
#endif
#ifdef CONFIG_IA64_VPC_GRAPHICS
    s->firmware_console = IA64_FW_CONSOLE_VGA;
#else
    s->firmware_console = IA64_FW_CONSOLE_SERIAL;
#endif
    /* Boot manager waits for the user by default (like the EFI sample). */
    s->firmware_boot_timeout = IA64_FW_BOOT_TIMEOUT_WAIT_FOREVER;
    /*
     * AGP is on by default on both chipsets, as on real hardware.  On 460gx it
     * enables the GXB AGP GART; on zx1 it gives the Rage 128 a PCI AGP
     * capability so sba_iommu reserves the GART half and Linux hp-agp can
     * negotiate AGP mode (reusing the SBA IOPDIR as the GART).  Either way a
     * guest with no AGP driver still does correct DMA -- on zx1 through the SBA
     * in PCI-GART mode, which renders the Rage 128 greeter pixel-perfect.
     */
    s->agp_enabled = true;
    /* The board's own display adapter; ia64_vpc_vga_model() lets -vga in. */
    s->vga_model = g_strdup(IA64_VPC_MACHINE_GET_CLASS(s)->vga_default ?
                            IA64_VPC_MACHINE_GET_CLASS(s)->vga_default :
                            "rage128");
}

static void ia64_vpc_machine_instance_finalize(Object *obj)
{
    IA64VpcMachineState *s = IA64_VPC_MACHINE(obj);

    if (s->vmstate_registered) {
        vmstate_unregister(NULL, &vmstate_ia64_vpc, s);
    }
    g_free(s->nvram_path);
    g_free(s->vga_model);
    g_free(s->fw_image);
    g_free(s->fw_image_name);
}

/*
 * The monitor's nmi is the INIT switch every platform must have, the
 * "CrashDump switch" (SAL spec 245359-007 2.11): the zx1 boards' TOC button
 * and MP command TC, "system reset through INIT signal" (zx6000/rx2600
 * Operations and Maintenance Guide, 2002).  It reaches every processor.
 */
static void ia64_vpc_nmi(NMIState *n, int cpu_index, Error **errp)
{
    CPUState *cs;

    (void)n;
    (void)cpu_index;
    (void)errp;
    CPU_FOREACH(cs) {
        ia64_cpu_raise_init(cs);
    }
}

/*
 * Shared class-init for the abstract "ia64-base": everything common to both
 * concrete machines.  The concrete 460gx/zx1 class-inits (below) run after this
 * and set the fields that differ -- desc, default CPU, and the board hooks.
 */
static void ia64_vpc_machine_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);
    IA64VpcMachineClass *imc = IA64_VPC_MACHINE_CLASS(oc);
    NMIClass *nc = NMI_CLASS(oc);

    (void)data;
    nc->nmi_monitor_handler = ia64_vpc_nmi;

    imc->ahci_slot = IA64_460GX_AHCI_SLOT;
    imc->low_ram_top = IA64_LOW_RAM_LIMIT;
    /*
     * Intel 82802AC Firmware Hub, 8 Mbit, 64 KiB blocks, which locks every
     * block out of reset through its register interface (datasheet 290658).
     * The SDV board carries four of them; a board with another part says so.
     */
    imc->flash_part_size = 0;
    imc->flash_sector_len = 64 * KiB;
    imc->flash_manufacturer_id = 0x0089;
    imc->flash_device_id = 0x00ac;
    imc->flash_block_locking = true;
    mc->desc = "IA-64 virtual PC platform (abstract base)";
    mc->init = ia64_vpc_init;
    mc->max_cpus = IA64_VPC_MAX_CPUS;
    mc->default_cpus = 1;
    mc->smp_props.prefer_sockets = true;
    mc->default_ram_size = 1 * GiB;
    mc->default_ram_id = "ia64-vpc.ram";
#ifdef CONFIG_IA64_VPC_GRAPHICS
    mc->default_display = "ati";
#endif
#ifdef CONFIG_IA64_VPC_NETWORK
    /*
     * The PRO/100 family (DEV_1229, NET557.IN_); each board sets the part it
     * carries.  The 82543GC gigabit adapter (PCI\VEN_8086&DEV_1004&REV_02,
     * e1000w64.sys) remains available via -nic model=e1000-82543gc; the
     * plain e1000 (82540EM, DEV_100E) has no inbox IA-64 driver.
     */
    mc->default_nic = "i82557b";
#endif
#ifdef CONFIG_IA64_VPC_STORAGE
    mc->block_default_type = IF_SCSI;
#else
    mc->block_default_type = IF_NONE;
#endif
    /*
     * The firmware UART is created explicitly below (serial_mm_init with
     * serial_hd(0)); do not also let QEMU synthesise a default serial VC.
     * With -display sdl that default would pop a separate console window
     * streaming the firmware's UART diagnostics -- which reads as a garbled,
     * never-cleared display.  A user who wants the serial still gets it by
     * passing -serial explicitly; no_serial only suppresses the auto VC.
     */
    mc->no_serial = 1;
    mc->no_parallel = 1;
    mc->no_floppy = 1;
    mc->no_cdrom = 1;

    /*
     * mc->compat_props is allocated by machine_class_base_init only for
     * concrete (non-abstract) machine classes, so the compat defaults are
     * added by each concrete class-init below, not here on the abstract base.
     */

    object_class_property_add_bool(oc, "fw-relocate",
                                   ia64_vpc_get_fw_relocate,
                                   ia64_vpc_set_fw_relocate);
    object_class_property_set_description(oc, "fw-relocate",
        "Without a firmware image only (the microprogram battery and the "
        "qtests): where the processors start, at the top of low RAM (on, the "
        "default) or at the historical 1 MB home (off).  With a firmware "
        "image the processors leave reset at its SAL entry, and the image "
        "decides where it runs (ours shadows itself at the top of low RAM)");
    object_class_property_add_bool(oc, "i8042",
                                   ia64_vpc_get_i8042,
                                   ia64_vpc_set_i8042);
    object_class_property_set_description(oc, "i8042",
        "Set on/off to enable/disable the i8042 PS/2 controller");
    object_class_property_add_str(oc, "scsi",
                                  ia64_vpc_get_scsi,
                                  ia64_vpc_set_scsi);
    object_class_property_set_description(oc, "scsi",
        "The SCSI adapter in the board's SCSI seat: none, lsi53c895a, "
        "isp12160, or on zx1 lsi53c1030 (default: isp12160 on 460gx, the "
        "rx2600's lsi53c1030 on zx1); add further adapters with -device");
    object_class_property_add_bool(oc, "audio",
                                   ia64_vpc_get_audio,
                                   ia64_vpc_set_audio);
    object_class_property_set_description(oc, "audio",
        "Add the CS4281 PCI audio controller (default off)");
    object_class_property_add_bool(oc, "ahci",
                                   ia64_vpc_get_ahci,
                                   ia64_vpc_set_ahci);
    object_class_property_set_description(oc, "ahci",
        "Set on/off to enable/disable the AHCI SATA controller (default off; "
        "on adds a PCI device that guests without a SATA driver cannot use)");
    object_class_property_add_bool(oc, "ide",
                                   ia64_vpc_get_ide,
                                   ia64_vpc_set_ide);
    object_class_property_set_description(oc, "ide",
        "Set on/off to enable/disable the board's PCI IDE controller where "
        "the board has no south bridge (zx1: the core I/O CMD649 at 00:02, "
        "default on, with an empty optical drive at the primary master "
        "unless -drive if=ide,index=0 or -nodefaults); if=ide drives "
        "attach to it");
    object_class_property_add_bool(oc, "agp",
                                   ia64_vpc_get_agp,
                                   ia64_vpc_set_agp);
    object_class_property_set_description(oc, "agp",
        "AGP support (default on for both chipsets, as on real hardware). On "
        "460gx it fits the GXB's 1 MB GART SRAM; off leaves the SRAM out, so "
        "firmware finds none and sets no aperture. On zx1 it gives the Rage "
        "128 a PCI AGP capability so Linux hp-agp negotiates AGP mode reusing "
        "the SBA IOPDIR as the GART; off keeps the Rage 128 on the SBA's "
        "PCI-GART path (which already reaches >4 GiB)");
    object_class_property_add_str(oc, "vga",
                                  ia64_vpc_get_vga,
                                  ia64_vpc_set_vga);
    object_class_property_set_description(oc, "vga",
        "Display adapter: 'rage128' (ATI Rage 128 Pro, honours -vga), "
        "'rage128gl' (ATI Rage 128 GL AGP), 'rage128glpci' (the same GL on a "
        "PCI card), 'mach64' "
        "(ATI Mach64 3D Rage, a PCI 2D adapter with no AGP), 'nv15gl' "
        "(NVIDIA Quadro2 Pro), 'rv100' (ATI Radeon 7000/VE of the rx2600's "
        "iLO MP card, zx1 only), 'std' or 'none'. Each board defaults to its "
        "own adapter (460gx: rage128gl, zx1: rv100)");
    object_class_property_add_bool(oc, "firmware-ide-dma",
                                   ia64_vpc_get_firmware_ide_dma,
                                   ia64_vpc_set_firmware_ide_dma);
    object_class_property_set_description(oc, "firmware-ide-dma",
        "Set on/off to enable/disable firmware IDE bus-master DMA");
    object_class_property_add_str(oc, "fw-quirks",
                                  ia64_vpc_get_fw_quirks,
                                  ia64_vpc_set_fw_quirks);
    object_class_property_set_description(oc, "fw-quirks",
        "Comma list of firmware memory-map quirks to toggle: '-name' "
        "disables, '+name'/'name' re-enables, 'default' resets.  Names: "
        "split-page, low-boundaries, low-anchor, anchor-version-sniff, "
        "2g-scratch, acpi-low-island.  Retired quirks "
        "(acpi-low-island, 2g-scratch, low-boundaries, low-anchor, "
        "anchor-version-sniff) default off, the rest default on; "
        "toggling changes the guest-visible EFI memory map "
        "(an A/B rig for guest loader bugs)");
    object_class_property_add_str(oc, "firmware-console",
                                  ia64_vpc_get_firmware_console,
                                  ia64_vpc_set_firmware_console);
    object_class_property_set_description(oc, "firmware-console",
        "Set the firmware's primary console to 'serial' or 'vga': 'vga' "
        "returns the display to text mode when the loader hands over");
    object_class_property_add(oc, "firmware-boot-timeout", "uint16",
                              ia64_vpc_get_boot_timeout,
                              ia64_vpc_set_boot_timeout, NULL, NULL);
    object_class_property_set_description(oc, "firmware-boot-timeout",
        "Default boot-manager Timeout in seconds when no NVRAM 'Timeout' "
        "variable exists: 0 boots the BootOrder immediately, 0xFFFF (the "
        "default) waits for the user like the EFI sample.");
    object_class_property_add_str(oc, "nvram",
                                  ia64_vpc_get_nvram,
                                  ia64_vpc_set_nvram);
    object_class_property_set_description(oc, "nvram",
        "Path to a writable file that persists the firmware flash across "
        "runs (its NVRAM sector is the EFI variable store), or 'none' (the "
        "default; 'auto' is accepted too) for a flash that starts from the "
        "-bios image every run.  The image's FIT-declared components are "
        "programmed from -bios at every start; the other blocks persist, "
        "but another version of the firmware keeps only the NVRAM blocks.  "
        "A 64 KiB variable store from the earlier NVRAM window is imported.  "
        "A file of another size, or one written by a firmware with other "
        "NVRAM blocks, is refused and left unchanged.");
    object_class_property_add_str(oc, "alat",
                                  ia64_vpc_get_alat,
                                  ia64_vpc_set_alat);
    object_class_property_set_description(oc, "alat",
        "Set the IA-64 ALAT model to 'zero' (default) or 'full'");
}

static const TypeInfo ia64_vpc_machine_typeinfo = {
    .name = TYPE_IA64_VPC_MACHINE,
    .parent = TYPE_MACHINE,
    .abstract = true,
    .instance_size = sizeof(IA64VpcMachineState),
    .instance_init = ia64_vpc_machine_instance_init,
    .instance_finalize = ia64_vpc_machine_instance_finalize,
    .class_size = sizeof(IA64VpcMachineClass),
    .class_init = ia64_vpc_machine_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { TYPE_NMI },
        { }
    },
};

static void ia64_vpc_register_types(void)
{
    type_register_static(&ia64_vpc_machine_typeinfo);
}

type_init(ia64_vpc_register_types)
