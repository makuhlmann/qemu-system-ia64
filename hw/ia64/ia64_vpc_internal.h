/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * IA-64 machine internals shared between the abstract base machine
 * (ia64_base.c) and the concrete boards (sdv.c, longspeak.c).  Nothing
 * outside hw/ia64/ includes this.
 */

#ifndef HW_IA64_VPC_INTERNAL_H
#define HW_IA64_VPC_INTERNAL_H

#include CONFIG_DEVICES

#include "hw/core/boards.h"
#include "hw/block/flash.h"
#include "hw/char/serial-mm.h"
#include "hw/acpi/acpi.h"
#include "hw/isa/isa.h"
#include "hw/pci/pci.h"
#include "hw/pci/pci_bus.h"
#include "hw/southbridge/intel_82468gx.h"
#include "hw/ia64/ia64_pci.h"
#include "hw/ia64/ia64_460gx.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "net/net.h"
#include "qemu/notify.h"
#include "qemu/timer.h"

/*
 * Low DRAM runs contiguously from 0 up to the 460GX's variable gap, which
 * holds the AGP aperture and the PCI windows; RAM displaced by the gap is
 * remapped above 4 GiB (SSDM 4.1.5).
 */
#define IA64_LOW_RAM_LIMIT IA64_460GX_LOW_RAM_END

/*
 * The spare Programmable Interrupt Device inputs a 460gx root swizzles an
 * unlisted slot into; also the marker ia64_vpc_configure_pci_irq_on_root
 * takes for "a 460gx root: ask the bus".
 */
#define IA64_460GX_INTX_FALLBACK_GSI 60

/*
 * Devices behind an expander root must have their BARs inside that root's
 * own producer window, or the guest's PnP resource arbiter cannot assign
 * them: a boot controller that fails this bugchecks the guest with STOP
 * 0x7B before it ever reaches the disk.
 *
 * The 460GX decodes one n x 32 MB aperture per logical PCI bus out of the
 * gap below 4 GiB - 32 MiB (SSDM 4.1.3.1), so each root owns a whole number
 * of those units and nothing is carved out of another root's range: the
 * compatibility bus takes the unit at the bottom of the gap, graphics takes
 * the five units its framebuffer and register apertures need, and the two
 * WXB roots take one unit each at the top.  The DSDT windows in
 * roms/ia64-firmware/dsdt-pci-root.asl mirror the split exactly.
 */
#define IA64_PCI_MMIO_UNIT      0x02000000ULL
#define IA64_WXB0_MMIO_PCI_BASE (IA64_PCI_MMIO_BASE + 6 * IA64_PCI_MMIO_UNIT)
#define IA64_WXB1_MMIO_PCI_BASE (IA64_PCI_MMIO_BASE + 7 * IA64_PCI_MMIO_UNIT)

/*
 * SCSI cards added with -device get their BARs from slices of their root's
 * DSDT windows, as POST would place them (scsi_addon_window).
 */
#define IA64_SCSI_ADDON_MAX         4
#define IA64_SCSI_ADDON_MMIO_SLICE  0x00040000ULL
#define IA64_SCSI_ADDON_IO_SLICE    0x00000100U

#ifdef CONFIG_IA64_VPC_GRAPHICS
enum {
    IA64_INT10_REG_AX,
    IA64_INT10_REG_BX,
    IA64_INT10_REG_CX,
    IA64_INT10_REG_DX,
    IA64_INT10_REG_DI,
    IA64_INT10_REG_ES,
    IA64_INT10_REG_EXEC,
    IA64_INT10_REG_DATA,
};

typedef struct IA64Int10Registers {
    uint16_t ax;
    uint16_t bx;
    uint16_t cx;
    uint16_t dx;
    uint16_t di;
    uint16_t es;
} IA64Int10Registers;
#endif

/*
 * The IA-64 machine is modeled as an abstract base ("ia64-base") carrying all
 * the shared platform (PCI host, IOSAPIC, firmware, devices), with two concrete
 * boards built on it: "460gx" (the Intel SDV, sold by HP as the i2000: Merced
 * + 460GX, sdv.c) and "zx1" (HP Longs Peak, the zx2000 / zx6000 / rx2600
 * system board: Itanium 2 + zx1, longspeak.c).  Each board fixes its default
 * CPU and its chipset personality, and fills in the hooks below; "ia64-vpc"
 * survives as a deprecated alias of zx1.
 */
#define TYPE_IA64_VPC_MACHINE MACHINE_TYPE_NAME("ia64-base")
OBJECT_DECLARE_TYPE(IA64VpcMachineState, IA64VpcMachineClass, IA64_VPC_MACHINE)

#define TYPE_IA64_460GX_MACHINE MACHINE_TYPE_NAME("460gx")
#define TYPE_IA64_ZX1_MACHINE   MACHINE_TYPE_NAME("zx1")

/* The controller in the board's SCSI seat (machine option scsi=). */
typedef enum IA64VpcScsiModel {
    IA64_VPC_SCSI_NONE,
    IA64_VPC_SCSI_LSI53C895A,
    IA64_VPC_SCSI_ISP12160,
    IA64_VPC_SCSI_LSI53C1030,
    IA64_VPC_SCSI__MAX,
} IA64VpcScsiModel;

/* Built-in devices the board seats: see IA64VpcMachineClass.seat. */
typedef enum IA64VpcSeat {
    IA64_VPC_SEAT_SCSI,        /* the SCSI host bus adapter */
    IA64_VPC_SEAT_VGA,         /* the graphics adapter (the AGP master) */
    IA64_VPC_SEAT_AUDIO,       /* the CS4281; devfn -1 = anywhere */
    IA64_VPC_SEAT_NIC,         /* the first network adapter's slot */
    IA64_VPC_SEAT_USB,         /* the OHCI; devfn -1 = anywhere */
    IA64_VPC_SEAT_IDE,         /* the opt-in IDE controller */
} IA64VpcSeat;

/*
 * Where the board's POST puts the BARs of PCI0's built-in devices: the
 * USB, the opt-in AHCI (memory, and the index/data port pair), the first
 * LAN's memory and I/O cursors (each further LAN one stride up, its BARs
 * largest first or in BAR order) and the CS4281's two memory BARs.
 */
typedef struct IA64VpcPci0Bars {
    uint64_t ohci;
    uint64_t ahci;
    uint32_t ahci_idp_io;
    uint64_t nic_mmio;
    uint32_t nic_io;
    bool nic_largest_first;
    uint64_t audio_ba0;
    uint64_t audio_ba1;
} IA64VpcPci0Bars;

struct IA64VpcMachineClass {
    MachineClass parent_class;
    /* IOSAPIC inputs and version register; 0 keeps the device's defaults. */
    uint32_t iosapic_pins;
    uint32_t iosapic_version;
    uint8_t iosapic_face;
    /* Per-slot INTx routing of PCI bus 0; NULL = the (slot+pin)%4 swizzle. */
    const IA64IntxRoute *pci0_intx;
    unsigned int pci0_nintx;
    /* Where a PCI0 slot the table omits swizzles into. */
    unsigned int pci0_intx_fallback;
    /* Where the board also answers the PM block in memory space, or zero. */
    uint64_t acpi_pm_mmio_base;
    /* The PM timer counts 32 bits (TMR_VAL_EXT), not 24. */
    bool acpi_pm_tmr_ext;
    /* The PM1_EN bits the board implements; 0 keeps all 16. */
    uint16_t acpi_pm1_en_mask;
    /* The board LAN's subsystem ids (vendor 0: the chip's own) and ROM. */
    uint16_t nic_subsystem_vendor_id;
    uint16_t nic_subsystem_id;
    const char *nic_romfile;
    /*
     * The board LAN's EEPROM: its size in words (0: the NIC's default) and
     * the words the board programs, as index << 16 | value.
     */
    uint16_t nic_eeprom_words;
    const uint32_t *nic_eeprom_image;
    unsigned int nic_eeprom_image_len;
    /*
     * The SLP_TYP value this board's firmware puts in _S5, where that is
     * not the architected 0 the ACPI core always takes.  It goes in the
     * core's s4_val slot, the one other value that ends the machine.
     */
    uint8_t acpi_s5_slp_typ;
    /* The slot the opt-in AHCI controller takes, and which stays free. */
    unsigned int ahci_slot;
    /* The board carries the 82468GX south bridge (and its IDE function). */
    bool has_south_bridge;
    /* The QOM type of the OHCI in the USB seat; NULL = "pci-ohci". */
    const char *usb_ohci_type;
    /*
     * What `nvram=` persists.  The 460GX board keeps its settings in the
     * firmware flash; the zx1 board keeps them in the PDH battery-backed
     * SRAM, and its flash holds no NVRAM block at all.
     */
    bool nvram_is_pdh_store;
    /*
     * Bytes after the flash image in the `nvram=` file that keep the RTC's
     * battery-backed RAM (the 460GX board's south bridge); 0 = none.
     */
    uint32_t nvram_battery_size;
    /*
     * The board's boot flash part.  A size of zero makes the part exactly
     * the -bios image, which is what the SDV's Firmware Hubs look like: the
     * board carries as many 1 MiB parts as the image needs.  A board with
     * one soldered part states its size, and the image sits at the top of
     * it, as a shorter image does on the real board.
     */
    uint64_t flash_part_size;
    uint64_t flash_sector_len;
    /* Read-identifier answers: manufacturer, then device (see id0..id3). */
    uint16_t flash_manufacturer_id;
    uint16_t flash_device_id;
    /* The part locks its blocks through the register interface of the FWH. */
    bool flash_block_locking;
    /*
     * Configuration space is reached through a segment-0 ECAM window.  The
     * 460GX has only CF8/CFC (SSDM 2.3.1); zx1 keeps the window until its
     * firmware work settles the mechanism.
     */
    bool pci_config_ecam;
    /* Default of the i8042 option. */
    bool i8042_default;
    /* The controller in the SCSI seat by default, and the ones scsi= takes. */
    IA64VpcScsiModel scsi_default;
    uint32_t scsi_models;           /* bit n = IA64VpcScsiModel n */
    /* The SCSI seat's I/O and memory BAR bases; 0 = the first WXB root's. */
    uint32_t scsi_seat_io_base;
    uint64_t scsi_seat_mmio_base;
    /* The I/O BAR of a two-function seat adapter's function 1. */
    uint32_t scsi_seat_fn1_io_base;
    /* The graphics I/O BAR base; 0 = IA64_VGA_IO_BASE. */
    uint32_t vga_io_base;
    /*
     * The base of the display root's memory window, from which the board's
     * POST places the display's memory BARs largest first; 0 = the 460GX's
     * fixed BAR addresses.
     */
    uint64_t vga_mmio_base;
    /* PCI0's BAR layout; NULL = the 460GX layout (ia64_base.c). */
    const IA64VpcPci0Bars *pci0_bars;
    /*
     * The board's own PCI IDE controller where it has no south bridge: on by
     * default, of this type, with an optical drive at the primary master.
     */
    bool ide_default;
    const char *ide_type;
    bool ide_optical;
    /* The board's own graphics adapter ("rage128", "rage128gl", ...). */
    const char *vga_default;
    /* vga=rv100 is offered: the RV100 of the rx2600's iLO MP card. */
    bool vga_rv100;
    /* The console is COM1 (3F8h, IRQ 4); a debug port is COM2 (2F8h, IRQ 3). */
    bool legacy_com1_console;
    /*
     * The geographic processor id of each socket, by CPU index: PAL hands
     * it to SAL in GR33 at SALE_ENTRY, and SAL makes it the processor's
     * LID.  NULL = the CPU index.
     */
    const uint8_t *processor_ids;
    unsigned int nprocessor_ids;

    /* Board-specific configuration checks; NULL = none. */
    bool (*validate)(IA64VpcMachineState *s, Error **errp);
    /*
     * Map the DRAM the board fills before its run at 4 GiB, from backing
     * offset @offset, @remaining bytes left; returns the bytes mapped.
     * NULL = one contiguous run at 0 up to low_ram_limit
     * (ia64_vpc_map_ram_alias).
     */
    uint64_t (*map_low_ram)(IA64VpcMachineState *s, uint64_t offset,
                            uint64_t remaining);
    /* Where the DRAM run at 0 ends once RAM fills it (IA64_FW_LOW_RAM_END). */
    uint64_t low_ram_top;
    /*
     * Create the core chipset: its DMA-translation device (before any other
     * PCI device) and its further PCI roots.
     */
    bool (*build_chipset)(IA64VpcMachineState *s, DeviceState *pci_host,
                          PCIBus *pci_bus, MemoryRegion *pci_io,
                          DeviceState *iosapic, Error **errp);
    /* Connect the PCI host bridges' INTx outputs to the IOSAPIC inputs. */
    void (*wire_intx)(IA64VpcMachineState *s, DeviceState *pci_host,
                      DeviceState *iosapic);
    /*
     * Create the south bridge (if any), the ISA bus with its interrupt
     * inputs wired to the IOSAPIC, and the RTC.  Returns the ISA bus.
     */
    ISABus *(*build_isa)(IA64VpcMachineState *s, PCIBus *pci_bus,
                         MemoryRegion *pci_io, DeviceState *iosapic,
                         Error **errp);
    /*
     * A processor's store to its XTP byte (SDM Vol. 2 §5.8.4.4): the bus
     * transaction's effect on the platform, or NULL where it is discarded.
     */
    void (*xtp_cycle)(IA64VpcMachineState *s, CPUState *cs, uint8_t data);
    /* Where a built-in device sits; *bus preset to PCI0, *devfn to -1. */
    void (*seat)(IA64VpcMachineState *s, IA64VpcSeat seat, PCIBus **bus,
                 int *devfn);
    /* The interrupt block owned by the root that carries bus @bus. */
    unsigned int (*root_gsi_base)(const IA64VpcMachineState *s, uint8_t bus);
    /*
     * The interrupt line of @dev's INTx @pin where its root wires its own
     * lines, or -1 to take the root_gsi_base rule; NULL = that rule always.
     */
    int (*intx_line)(const IA64VpcMachineState *s, PCIDevice *dev, int pin);
    /*
     * The I/O and memory bases of IA64_SCSI_ADDON_MAX slices inside root
     * bus @bus's DSDT windows, for SCSI cards added there; false where the
     * root has none to spare.  NULL = none anywhere.
     */
    bool (*scsi_addon_window)(const IA64VpcMachineState *s, PCIBus *bus,
                              uint32_t *io_base, uint64_t *mmio_base);
};

struct IA64VpcMachineState {
    MachineState parent_obj;

    bool i8042_enabled;
    bool ahci_enabled;
    bool audio_enabled;
    IA64VpcScsiModel scsi_model;
    /*
     * Where the CPU's firmware identity window sits: the RAM-top shadow
     * (on) or the historical 1 MB home (off).  Off is the microprogram
     * battery's lever: it loads code at 1 MB with no firmware present.
     */
    bool fw_relocate;
    uint64_t fw_map_quirk_disable;
    bool ide_enabled;
    bool firmware_ide_dma;
    bool agp_enabled;
    bool agp_set;                   /* agp= was given */
    /* zx1: the PCI-X riser of the stock rx2600, not the zx6000 PCI/AGP one. */
    bool backplane_pcix;
    uint64_t firmware_console;
    uint16_t firmware_boot_timeout;
    char *nvram_path;
    /* The RTC battery area of the `nvram=` file, or NULL. */
    BlockBackend *nvram_battery;
    uint64_t realfw_entry;
    uint64_t realfw_base;
    PFlashCFI01 *realfw_flash;
    /* The firmware file, read before the platform is built. */
    uint8_t *fw_image;
    size_t fw_image_size;
    char *fw_image_name;
    /* A flash image: reset pointer block, FIT, mapped to end at 4 GiB. */
    bool fw_is_flash;
    uint64_t fw_fit_ptr;
    uint64_t fw_sale_ptr;
    qemu_irq extint;
    /* 460gx: the chipset (SAC, CF8/CFC, config store, SPD rows). */
    IA64460GXState *chipset;
    PCIBus *host_pci_bus;
    char *vga_model;
    /* The user named an adapter, so -vga does not choose one. */
    bool vga_model_set;
    bool alat_full;

    DeviceState *agp_dev;
    PCIDevice *sba_dev;
    DeviceState *lba_dev;
    DeviceState *rope0_lba_dev;     /* zx1: the primary root's ioa   */
    DeviceState *rope1_lba_dev;     /* zx1: rope 1's ioa */
    DeviceState *rope1_host;        /* zx1: rope 1's PCI root */
    PCIBus *rope1_bus;              /* zx1: rope 1's bus, IA64_ZX1_ROPE1_BUS */
    DeviceState *mercury_host;      /* zx1: the Mercury (LBA) PCI host bridge */
    DeviceState *rope4_host;        /* zx1 backplane=pcix: rope 4's PCI root */
    PCIBus *rope4_bus;              /* zx1 backplane=pcix: rope 4's bus */
    /* zx1 backplane=agp: a PCI display adapter in slot 2, on rope 3's root */
    bool vga_slot2;
    DeviceState *rope3_lba_dev;
    DeviceState *rope3_host;
    PCIBus *rope3_bus;
    uint32_t vga_io_base;           /* the board's seat-dependent override */
    uint64_t vga_mmio_base;         /* the same for the memory window */
    /* 460gx: the WXB0, WXB1 and GXB expander roots (buses 1, 2 and 3). */
    DeviceState *expander_host[IA64_460GX_EXPANDER_ROOTS];
    PCIBus *expander_bus[IA64_460GX_EXPANDER_ROOTS];
    PCIBus *mercury_bus;            /* zx1: the Mercury second root bus         */
    PCIDevice *ahci_dev;
    PCIDevice *audio_dev;
    PCIDevice *isp_dev;
    PCIDevice *ide_dev;
    PCIDevice *ohci_dev;
    PCIDevice *uhci_dev;
    Intel82468GXIFBState *ifb;
    PCIDevice *lsi_dev;
    PCIDevice *mpt_dev[2];          /* the 53C1030's two functions */
    PCIDevice *vga_dev;
    PCIDevice *nic_devs[MAX_NICS];
    unsigned int nic_count;

    MemoryRegion ram_aliases[4];
    unsigned int ram_alias_count;
    /* Where the low DRAM band ends: the chipset's PCI gap base. */
    uint64_t low_ram_limit;
    MemoryRegion *vga_fb_alias;
    MemoryRegion *vga_mmio_alias;
    MemoryRegion *vga_legacy_alias;
    MemoryRegion *lsapic_mmio;
    MemoryRegion pal_rom;
    MemoryRegion pal_reset_ivt;
    MemoryRegion acpi_pm;
    MemoryRegion acpi_pm_mmio[3];
    MemoryRegion acpi_gpe;
    SerialMM *debug_uart;
    SerialMM *console_uart;
    /* The board's Super I/O (smsc-lpc47b27x), or NULL. */
    ISADevice *super_io;
    DeviceState *pci_host_dev;
#ifdef CONFIG_IA64_VPC_GRAPHICS
    MemoryRegion int10_pci_io;
    IA64Int10Registers int10_request;
    IA64Int10Registers int10_result;
    uint32_t int10_input_signature;
    uint8_t int10_response[512];
    uint16_t int10_response_length;
    uint16_t int10_response_offset;
    uint8_t int10_input_signature_words;
    uint8_t int10_dpms_state;
    uint8_t int10_legacy_mode;
    uint8_t int10_legacy_columns;
#endif

    Object *pci_fixup_reset;
    ACPIREGS acpi_regs;
    qemu_irq acpi_sci_irq;
    qemu_irq isa_irqs[ISA_NUM_IRQS];
    Notifier powerdown_notifier;
    Notifier done_notifier;
    bool vmstate_registered;
};

/* Base-machine helpers the boards use. */
void ia64_vpc_add_compat_defaults(MachineClass *mc);
const char *ia64_vpc_vga_model(IA64VpcMachineState *s);
void ia64_vpc_rage128_agp(IA64VpcMachineState *s);

/*
 * Open the `nvram=` file of a board that keeps its settings in the PDH
 * battery-backed SRAM.  Returns NULL and sets @errp when the file is not one.
 */
BlockBackend *ia64_vpc_open_pdh_store(const char *path, Error **errp);

/* Give an opened `nvram=` view to @dev's drive property @prop. */
void ia64_vpc_nvram_attach(DeviceState *dev, const char *prop,
                           BlockBackend *blk);

/*
 * Put the machine's own options (console, boot timeout, ...) where the
 * project firmware reads them, for a board that keeps its store outside the
 * flash.  @store points at the start of the store.
 */
void ia64_vpc_seed_store_defaults(IA64VpcMachineState *s, uint8_t *store);
uint64_t ia64_vpc_map_ram_alias(IA64VpcMachineState *s, hwaddr guest_base,
                                uint64_t backing_offset, uint64_t remaining,
                                uint64_t capacity, const char *name);
void ia64_vpc_set_low_ram_limit(IA64VpcMachineState *s, uint64_t limit);

#endif /* HW_IA64_VPC_INTERNAL_H */
