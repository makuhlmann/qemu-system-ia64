/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * HP zx1 SBA (System Bus Adapter) IOC IOMMU for the ia64-vpc machine.
 *
 * A thin QOM shell over the portable zx1 IOC cores (hw/pci-host/hp-sba-iommu.c
 * + hp-zx1-iommu.c), modeled on hw/ia64/ia64_agp.c and on upstream's
 * hw/pci-host/hp-zx1-mio.c.  Unlike the 460GX GXB GART -- which translates only
 * the single AGP graphics master through on-chip SRAM -- the SBA is a real
 * IOMMU: every PCI master's DMA is translated through one shared in-DRAM IOPDIR
 * the OS programs, so a 32-bit master (the Rage 128) can reach RAM above 4 GiB
 * by address translation, with no bounce buffer.
 *
 * The IOC register block is exposed at a fixed chipset MMIO base
 * (IA64_SBA_CSR_BASE).  Linux sba_iommu takes the SBA base from the ACPI
 * HWP0001 _CRS and reads the IOC registers at base + ZX1_IOC_OFFSET(0x1000) +
 * IBASE(0x300); the IOMMU register window is therefore modeled at CSR offset
 * 0x1300, exactly as on real hardware and in the upstream mio model.  Reset
 * leaves the IOC in bypass (IBASE.enable == 0): a guest with no SBA driver
 * still does correct, untranslated DMA.
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qemu/bswap.h"
#include "qemu/bitmap.h"
#include "qemu/bitops.h"
#include "qemu/log.h"
#include "hw/ia64/ia64_sba.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "hw/pci-host/hp-sba-iommu.h"
#include "hw/pci-host/hp-zx1-iommu.h"
#include "hw/core/qdev-properties.h"
#include "migration/vmstate.h"
#include "system/address-spaces.h"
#include "qapi/error.h"

/*
 * IOC CSR layout (mirrors upstream hp-zx1-mio.c).  The IOMMU register file
 * lives in IOC "function 1" at CSR offset 0x1000; its five registers (IBASE,
 * IMASK, PCOM, TCNFG, PDIR_BASE) are at frontend offsets 0x300..0x320.
 */
#define IA64_SBA_IOC_FUNCTION_OFFSET   UINT64_C(0x1000)
/* IOC identity registers at the function block base: FUNC_ID + FCLASS. */
#define IA64_SBA_IOC_FUNC_ID_OFFSET    (IA64_SBA_IOC_FUNCTION_OFFSET + 0x000)
#define IA64_SBA_IOC_FCLASS_OFFSET     (IA64_SBA_IOC_FUNCTION_OFFSET + 0x008)
/*
 * The vendor firmware's "bus config register" (its own console name): it
 * writes the value it wants and resets the box for it to take effect, so the
 * value has to survive the reset.  Not in the mio ERS, whose register chapter
 * ends at FED0_1238.  Its low bits are the levels that the chipset drives on
 * the address signals of the same number at RESET#, the processors' power-on
 * configuration (251109-001 Table 5-1): the rx2600's 0240400h is A10# (BINIT#
 * sampling) and clock ratio 18 on A[21:17]#.  SAL_B writes one bit per bus
 * agent to 31:28 (FFE7A8A0, the EFI shell's "cpuconfig"), and A[31:28]#
 * tristate the outputs of an agent, which then does not start.
 */
#define IA64_SBA_BUS_CONFIG_OFFSET     UINT64_C(0x9410)
#define IA64_SBA_BUS_CONFIG_TRISTATE_SHIFT 28
/*
 * The register next to it, as undocumented: SAL_B keeps its own "the platform
 * has a VGA device" flag in bit 25.  FFEED170 sets or clears the bit after the
 * bus walk and FFEDC7B0 reads it back into mem->mlt.vgaSize, which is what
 * makes the memory layout table leave the compatibility hole out of the
 * conventional memory run.  Read back as zero, SAL_B still describes 0xA0000
 * and 0xC0000 on their own but keeps the memory that they overlap, and its own
 * check (FFE6A530, which counts both against the DIMM total) then ends POST on
 * "efi mdt table is bad".
 */
#define IA64_SBA_VGA_CONFIG_OFFSET     UINT64_C(0x9418)
/*
 * LBA_Port(N)_CNTRL (mio ERS register 24, FED0_1200 to FED0_1238).  RF resets
 * the rope and RC reads 1 only while that reset runs, so both are done here as
 * soon as they are asked for.  The error log clears like the IOC's own, and
 * FFEC6A50 shows where the bits are: CL and CE are 4 and 5, as they are in the
 * ioa's status register, not the 10 and 11 the ERS diagram reads like.
 */
/*
 * Function 0: its class register, the module info register, and the address
 * range registers (mio ERS 3.2).  The firmware reads ROPE_CONFIG_BASE back to
 * find where it put the rope guests, so a range register that reads zero sends
 * it to address zero for every host bridge.
 */
#define IA64_SBA_FUNC0_ID_OFFSET       UINT64_C(0x0000)
#define IA64_SBA_FUNC0_FCLASS_OFFSET   UINT64_C(0x0008)
#define IA64_SBA_MC_FUNC_ID_OFFSET     UINT64_C(0x8000)
#define IA64_SBA_MODULE_INFO_OFFSET    UINT64_C(0x0100)
/*
 * The IOC has an error log of its own and clears it the way a rope port does:
 * FFEC68A0 sets CE, then CL, and reads CL back -- POST 0x90 "I/O SBA clear
 * error failed" when it does not stay set.  Not in the ERS, whose function 0
 * chapter ends at 0x0100.
 */
#define IA64_SBA_ERROR_CONTROL_OFFSET  UINT64_C(0x0108)
#define IA64_SBA_ERROR_CL              (UINT64_C(1) << 4)
#define IA64_SBA_ERROR_CE              (UINT64_C(1) << 5)

#define IA64_SBA_RANGE_FIRST           UINT64_C(0x0300)
#define IA64_SBA_RANGE_REGS            28

/*
 * ROPE_CONFIG_BASE (mio ERS register 19) puts the 16 rope guests' 8 KiB
 * register blocks in one 128 KiB window: bit 31 of the base is implied, bits
 * 30:17 come from the register, and RE enables the decode.
 */
/*
 * The LMMIO ranges (mio ERS sec 3.2.3): one distributed range shared out
 * among the ropes and two directed ones.  Each base register enables its
 * range in bit 0 and carries bits 30:20 of the address, with bit 31 implied.
 */
#define IA64_SBA_LMMIO_DIR0_OFFSET     UINT64_C(0x0300)
#define IA64_SBA_LMMIO_DIR1_OFFSET     UINT64_C(0x0318)
#define IA64_SBA_LMMIO_DIST_OFFSET     UINT64_C(0x0360)
#define IA64_SBA_LMMIO_ENABLE          UINT64_C(1)
#define IA64_SBA_LMMIO_ADDR            UINT64_C(0x7ff00000)
#define IA64_SBA_LMMIO_FIXED           UINT64_C(0x80000000)

/*
 * The I/O port ranges and VGA routing (mio ERS 3.2.3.4 to 3.2.3.7):
 * IOS_DIST_BASE enables the distributed range, which covers all 64 KiB;
 * IOS_DIST_ROUTE bits 63:58 name the lowest bit of the rope number (13
 * gives 8 KiB a rope); the one directed range takes precedence over it, and
 * VGA_ROUTE over both, its VGA-lite bit leaving the ten-bit aliases out.
 */
#define IA64_SBA_IOS_DIST_BASE_OFFSET  UINT64_C(0x0390)
#define IA64_SBA_IOS_DIST_ROUTE_OFFSET UINT64_C(0x03a0)
#define IA64_SBA_VGA_ROUTE_OFFSET      UINT64_C(0x03b0)
#define IA64_SBA_IOS_DIR_BASE_OFFSET   UINT64_C(0x03c0)
#define IA64_SBA_IOS_DIR_MASK_OFFSET   UINT64_C(0x03c8)
#define IA64_SBA_IOS_DIR_ROUTE_OFFSET  UINT64_C(0x03d0)
#define IA64_SBA_RANGE_ENABLE          UINT64_C(1)
#define IA64_SBA_VGA_ROUTE_RE          (UINT64_C(1) << 63)
#define IA64_SBA_VGA_ROUTE_VL          (UINT64_C(1) << 62)
#define IA64_SBA_IO_PORTS              UINT64_C(0x10000)

#define IA64_SBA_ROPE_CONFIG_OFFSET    UINT64_C(0x03a8)
#define IA64_SBA_ROPE_CONFIG_RE        UINT64_C(1)
#define IA64_SBA_ROPE_CONFIG_ADDR      UINT64_C(0x7ffe0000)
#define IA64_SBA_ROPE_CONFIG_FIXED     UINT64_C(0x80000000)
#define IA64_SBA_ROPE_SIZE             UINT64_C(0x2000)
#define IA64_SBA_ROPES                 16

/*
 * The fields of the range registers and the bits that always read 1 (mio ERS
 * registers 4 to 20), and the power-on value where a field has one.  The
 * offsets between them, which the ERS does not name, are storage.
 */
static const struct {
    hwaddr addr;
    uint64_t writable;
    uint64_t ones;
    uint64_t power_on;
} ia64_sba_ranges[] = {
    { 0x300, 0x7ff00001, 0x80000000 },                  /* LMMIO_DIR_BASE0 */
    { 0x308, 0x7ff00000, 0x80000000 },                  /* LMMIO_DIR_MASK0 */
    { 0x310, 0x00000007 },                              /* LMMIO_DIR_ROUTE0 */
    { 0x318, 0x7ff00001, 0x80000000 },                  /* LMMIO_DIR_BASE1 */
    { 0x320, 0x7ff00000, 0x80000000 },                  /* LMMIO_DIR_MASK1 */
    { 0x328, 0x00000007 },                              /* LMMIO_DIR_ROUTE1 */
    { 0x360, 0x7ff00001, 0x80000000 },                  /* LMMIO_DIST_BASE */
    { 0x368, 0x7ff00000, 0x80000000 },                  /* LMMIO_DIST_MASK */
    { 0x370, UINT64_C(0x3f) << 58 },                    /* LMMIO_DIST_ROUTE */
    { 0x378, UINT64_C(0xfff00000007) },                 /* GMMIO_DIST_BASE */
    { 0x380, UINT64_C(0xfff00000000) },                 /* GMMIO_DIST_MASK */
    { 0x388, UINT64_C(0x3f) << 58 },                    /* GMMIO_DIST_ROUTE */
    { 0x390, 0x00000001 },                              /* IOS_DIST_BASE */
    { 0x398, 0x000f0000, 0xfff00000, 0x000f0000 },      /* IOS_DIST_MASK */
    { 0x3a0, UINT64_C(0x3f) << 58, 0, UINT64_C(12) << 58 },
                                                        /* IOS_DIST_ROUTE */
    { 0x3a8, 0x7ffe0001, 0x80000000 },                  /* ROPE_CONFIG_BASE */
    { 0x3b0, UINT64_C(0xc00000000000000f) },            /* VGA_ROUTE */
    { 0x3c0, 0x0000ff01 },                              /* IOS_DIR_BASE */
    { 0x3c8, 0x0000ff00, 0xffff0000 },                  /* IOS_DIR_MASK */
    { 0x3d0, 0x00000007 },                              /* IOS_DIR_ROUTE */
};

/*
 * Registers outside the ERS that SAL_B programs and reads back, kept as
 * storage.  The rx2600 reads what the firmware wrote (rx2600 capture
 * 2026-10-03, MIO-4, MIO-7 to MIO-9): FED0_1400 as written at FFEC80C6 with
 * bit 23 added at FFECB656, the request queue depth in bits 55:48 that
 * FFECA050 reads back and that has to be two or more
 * ("queueDepth >= MERCURY_ROPE_REQ_DEPTH_MIN"); the memory controls at 8600
 * and 8700 (G10); the error enables at 9500 and 9508; A208, A218 and A338,
 * which FFE67500 writes with constants (MIO-10); the logs at 9570 to 9580,
 * which no firmware writes and FFED8880 copies into an error record (MEM-2).
 */
static const hwaddr ia64_sba_stored_regs[] = {
    0x0400, 0x0408, 0x0418,
    0x1400, 0x1408, 0x1410, 0x1418,
    0x8600, 0x8608, 0x8610, 0x8620, 0x8700, 0x8708, 0x8710, 0x8720,
    0x9420, 0x9500, 0x9508,
    0xa208, 0xa218, 0xa338,
    0x9570, 0x9578, 0x9580,
};
#define IA64_SBA_STORED_REGS           ARRAY_SIZE(ia64_sba_stored_regs)
/*
 * FFEC6620 sets bit 10 of FED0_1400 and waits for it to clear again; the
 * rx2600 reads it clear.
 */
#define IA64_SBA_IOC_QUEUE_OFFSET      UINT64_C(0x1400)
#define IA64_SBA_IOC_QUEUE_GO          (UINT64_C(1) << 10)
/*
 * Power-on values: SAL_B changes these registers only by read-modify-write,
 * and the rx2600 reads back the bits it keeps.  FED0_0400: FFECAC50 sets and
 * clears bits 0-7 and 11, FFEEBF30 bit 10, and 300h stays.  0408: FFEEBF30
 * sets bit 16 and 1Fh stays in bits 36:32.  1410: FFEAD180 changes bits
 * 47:32 and 73Fh stays below them.  The logs at 9570 to 9580, which no
 * firmware writes, read FFFFFFFFh after a cold and after a warm start.
 */
static const struct {
    hwaddr addr;
    uint64_t value;
} ia64_sba_stored_power_on[] = {
    { 0x0400, UINT64_C(0x0000000000000300) },
    { 0x0408, UINT64_C(0x0000001f00000000) },
    { 0x1410, UINT64_C(0x000000000000073f) },
    { 0x9570, UINT64_C(0x00000000ffffffff) },
    { 0x9578, UINT64_C(0x00000000ffffffff) },
    { 0x9580, UINT64_C(0x00000000ffffffff) },
};

/*
 * ROPE_CONFIG (mio ERS register 23): which ropes run double- or quad-wide.
 * The firmware reads a rope guest's width from its 0x0610 and sets the bit
 * here before it resets the rope; the rx2600 reads 400h, rope 4 double.
 * Bits 7:0 are unused storage that powers up set.
 */
#define IA64_SBA_ROPE_WIDTH_OFFSET     UINT64_C(0x1040)
#define IA64_SBA_ROPE_WIDTH_POWER_ON   UINT64_C(0x00ff)

#define IA64_SBA_LBA_PORT_FIRST        UINT64_C(0x1200)
#define IA64_SBA_LBA_PORTS             8
#define IA64_SBA_LBA_PORT_CL           IA64_SBA_ERROR_CL
#define IA64_SBA_LBA_PORT_CE           IA64_SBA_ERROR_CE
#define IA64_SBA_LBA_PORT_HF           (UINT64_C(1) << 6)

#define IA64_SBA_IOMMU_FIRST           UINT64_C(0x1300)
#define IA64_SBA_IOMMU_LAST            UINT64_C(0x1320)
#define IA64_SBA_IOMMU_END             UINT64_C(0x1328)

/* IOVA span covered by the translating region (50-bit IOC physical reach). */
#define IA64_SBA_IOMMU_SIZE            (HP_ZX1_IOMMU_PHYS_MASK + UINT64_C(1))

/*
 * The "safe IOVA space" the IOC advertises through its IBASE/IMASK registers
 * (IA64_SBA_IOVA_BASE/SIZE, in ia64_vpc_abi.h): the OS's sba_iommu *reads* it to
 * size its in-DRAM IOPDIR (iov_size = ~imask + 1) before programming its own
 * mappings -- with a 0 mask it would try to allocate a 4 GiB-worth page table
 * and panic ("IOC: Couldn't allocate I/O Page Table").  It is the classic 1 GiB
 * window at 1 GiB, 32-bit-addressable so a 32-bit master (the Rage 128) can
 * issue IOVAs into it, and the mio maps no DRAM there (mio ERS 2.1).  The
 * IBASE enable bit is left clear at reset, so until an sba_iommu-class OS
 * turns translation on the IOC stays in bypass.
 */

/* A whole-aperture UNMAP, emitted on non-PCOM register writes and on reset. */
static const HPSBAIOMMUPurge ia64_sba_full_unmap = {
    .iova = 0,
    .size = IA64_SBA_IOMMU_SIZE,
};

static IA64SBAState *ia64_sba_from_iommu(IOMMUMemoryRegion *iommu)
{
    return container_of(iommu, IA64SBAState, iommu);
}

/* Read a host-order IOPDIR entry from guest memory (little-endian in DRAM). */
static bool ia64_sba_pdir_read(void *opaque, uint64_t address, uint64_t *entry)
{
    uint8_t buffer[sizeof(*entry)];

    (void)opaque;
    if (address_space_read(&address_space_memory, address,
                           MEMTXATTRS_UNSPECIFIED, buffer,
                           sizeof(buffer)) != MEMTX_OK) {
        return false;
    }
    *entry = ldq_le_p(buffer);
    return true;
}

static void ia64_sba_notify_unmap(IA64SBAState *s,
                                  const HPSBAIOMMUPurge *purge)
{
    IOMMUTLBEvent event;

    g_assert(purge && purge->size);
    event = (IOMMUTLBEvent) {
        .type = IOMMU_NOTIFIER_UNMAP,
        .entry = {
            .target_as = &address_space_memory,
            .iova = purge->iova,
            .translated_addr = 0,
            .addr_mask = purge->size - 1,
            .perm = IOMMU_NONE,
        },
    };

    if (s->iommu.iommu_notify_flags & IOMMU_NOTIFIER_UNMAP) {
        memory_region_notify_iommu(&s->iommu, 0, event);
    }
}

/*
 * Aperture DMA translation.  Delegates to the shared IOC frontend: outside the
 * IOVA window (or before IBASE is enabled) it identity-maps; inside, it walks
 * the guest IOPDIR and caches the result in the 16-entry IOTLB.
 */
static IOMMUTLBEntry ia64_sba_translate(IOMMUMemoryRegion *iommu, hwaddr addr,
                                        IOMMUAccessFlags flag, int iommu_idx)
{
    IA64SBAState *s = ia64_sba_from_iommu(iommu);
    HPZX1IOMMUEvictionResult eviction = { 0 };
    HPZX1IOMMUTranslateResult result;
    HPSBAIOMMUEntry entry;

    (void)flag;
    if (iommu_idx != 0) {
        return (IOMMUTLBEntry) { .perm = IOMMU_NONE };
    }

    qemu_rec_mutex_lock(&s->iommu_lock);
    /* The DMA frontend performs translations with DVI (direct) disabled. */
    result = hp_zx1_iommu_frontend_translate(&s->fe, addr, false,
                                             ia64_sba_pdir_read, s, &entry,
                                             &eviction);
    qemu_rec_mutex_unlock(&s->iommu_lock);

    if (result == HP_ZX1_IOMMU_TRANSLATE_BLOCKED) {
        return (IOMMUTLBEntry) { .perm = IOMMU_NONE };
    }
    if (eviction.evicted) {
        ia64_sba_notify_unmap(s, &eviction.range);
    }

    return (IOMMUTLBEntry) {
        .target_as = &address_space_memory,
        .iova = entry.iova,
        .translated_addr = entry.translated_addr,
        .addr_mask = entry.addr_mask,
        .perm = IOMMU_RW,
    };
}

/* Decompose an aligned/contiguous CSR access into a 64-bit reg + byte-enable. */
static bool ia64_sba_write_shape(hwaddr addr, uint64_t value, unsigned int size,
                                 uint64_t *base, uint64_t *reg_value,
                                 uint8_t *byte_enable)
{
    unsigned int lane = addr & 7;

    if ((size != 1 && size != 2 && size != 4 && size != 8) ||
        lane + size > 8) {
        return false;
    }
    *base = addr & ~UINT64_C(7);
    *reg_value = value << (lane * 8);
    *byte_enable = size == 8 ? UINT8_MAX : ((1U << size) - 1) << lane;
    return true;
}

static bool ia64_sba_is_iommu_addr(hwaddr addr)
{
    return addr >= IA64_SBA_IOMMU_FIRST && addr < IA64_SBA_IOMMU_END;
}

/*
 * The IOC identity registers Linux sba_iommu reads to name the IOC and take its
 * revision (FCLASS & 0xff).  Serving these lets func_id == ZX1_IOC_ID match, so
 * the driver runs the zx1-specific ioc_zx1_init() path rather than reporting an
 * "Unknown 0.0" IOC.
 */
static bool ia64_sba_identity_reg(hwaddr base, uint64_t *reg)
{
    switch (base) {
    case IA64_SBA_FUNC0_ID_OFFSET:
        *reg = IA64_SBA_FUNC0_ID;
        return true;
    case IA64_SBA_MC_FUNC_ID_OFFSET:
        *reg = IA64_SBA_MC_FUNC_ID;
        return true;
    case IA64_SBA_IOC_FUNC_ID_OFFSET:
        *reg = IA64_SBA_IOC_FUNC_ID;
        return true;
    case IA64_SBA_IOC_FCLASS_OFFSET:
    case IA64_SBA_FUNC0_FCLASS_OFFSET:
        *reg = IA64_SBA_IOC_FCLASS;
        return true;
    case IA64_SBA_MODULE_INFO_OFFSET:
        *reg = IA64_SBA_MODULE_INFO;
        return true;
    default:
        return false;
    }
}

void ia64_sba_set_window_notify(IA64SBAState *s,
                                void (*notify)(void *opaque, uint64_t base),
                                void *opaque)
{
    s->window_notify = notify;
    s->window_opaque = opaque;
}

static void ia64_sba_lmmio_update(IA64SBAState *s)
{
    static const uint64_t bases[] = {
        IA64_SBA_LMMIO_DIR0_OFFSET, IA64_SBA_LMMIO_DIR1_OFFSET,
        IA64_SBA_LMMIO_DIST_OFFSET
    };
    uint64_t base = UINT64_MAX;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(bases); i++) {
        uint64_t reg = s->range[(bases[i] - IA64_SBA_RANGE_FIRST) / 8];

        if (reg & IA64_SBA_LMMIO_ENABLE) {
            base = MIN(base, IA64_SBA_LMMIO_FIXED |
                             (reg & IA64_SBA_LMMIO_ADDR));
        }
    }
    if (base == s->window_base || !s->window_notify) {
        return;
    }
    s->window_base = base;
    s->window_notify(s->window_opaque, base);
}

static void ia64_sba_rope_config_update(IA64SBAState *s)
{
    uint64_t reg = s->range[(IA64_SBA_ROPE_CONFIG_OFFSET -
                             IA64_SBA_RANGE_FIRST) / 8];
    uint64_t base = IA64_SBA_ROPE_CONFIG_FIXED |
                    (reg & IA64_SBA_ROPE_CONFIG_ADDR);
    bool enable = reg & IA64_SBA_ROPE_CONFIG_RE;

    if (s->rope_mapped && (!enable || base != s->rope_base)) {
        memory_region_del_subregion(get_system_memory(), &s->rope_config);
        s->rope_mapped = false;
    }
    if (enable && !s->rope_mapped) {
        s->rope_base = base;
        memory_region_add_subregion(get_system_memory(), base,
                                    &s->rope_config);
        s->rope_mapped = true;
    }
}

void ia64_sba_add_rope(IA64SBAState *s, unsigned int rope, MemoryRegion *mr)
{
    MemoryRegion *alias = g_new0(MemoryRegion, 1);
    g_autofree char *name = g_strdup_printf("ia64-sba-rope%u", rope);

    assert(rope < IA64_SBA_ROPES);
    memory_region_init_alias(alias, OBJECT(s), name, mr, 0,
                             MIN(memory_region_size(mr), IA64_SBA_ROPE_SIZE));
    memory_region_add_subregion(&s->rope_config, rope * IA64_SBA_ROPE_SIZE,
                                alias);
}

void ia64_sba_set_rope_io(IA64SBAState *s, unsigned int rope, MemoryRegion *io)
{
    g_autofree char *name = g_strdup_printf("ia64-sba-rope%u-io", rope);

    assert(rope < IA64_SBA_IO_ROPES && !s->rope_io_present[rope]);
    address_space_init(&s->rope_io[rope], io, name);
    s->rope_io_present[rope] = true;
}

MemoryRegion *ia64_sba_io_ports(IA64SBAState *s)
{
    return &s->io_ports;
}

static uint64_t ia64_sba_range(IA64SBAState *s, hwaddr offset)
{
    return s->range[(offset - IA64_SBA_RANGE_FIRST) / 8];
}

/* The rope an I/O port transaction goes to, or -1 when the mio claims none. */
static int ia64_sba_io_rope(IA64SBAState *s, hwaddr port)
{
    uint64_t vga = ia64_sba_range(s, IA64_SBA_VGA_ROUTE_OFFSET);
    uint64_t dir = ia64_sba_range(s, IA64_SBA_IOS_DIR_BASE_OFFSET);
    uint64_t mask = ia64_sba_range(s, IA64_SBA_IOS_DIR_MASK_OFFSET);
    hwaddr vga_port = (vga & IA64_SBA_VGA_ROUTE_VL) ? port : (port & 0x3ff);
    unsigned int lsb;

    if (port >= IA64_SBA_IO_PORTS ||
        !(ia64_sba_range(s, IA64_SBA_IOS_DIST_BASE_OFFSET) &
          IA64_SBA_RANGE_ENABLE)) {
        return -1;
    }
    if ((vga & IA64_SBA_VGA_ROUTE_RE) && vga_port >= 0x3b0 &&
        vga_port <= 0x3df) {
        return vga & 7;
    }
    /*
     * The display models' Bochs VBE ports, which our firmware's GOP and the
     * INT 10h stand-in use to set modes, go with the VGA ports.  They are no
     * zx1 hardware; on the rx2600 nothing decodes them.
     */
    if ((vga & IA64_SBA_VGA_ROUTE_RE) && port >= 0x1ce && port <= 0x1d0) {
        return vga & 7;
    }
    if ((dir & IA64_SBA_RANGE_ENABLE) &&
        (port & mask) == (dir & mask & ~UINT64_C(0xff))) {
        return ia64_sba_range(s, IA64_SBA_IOS_DIR_ROUTE_OFFSET) & 7;
    }
    lsb = ia64_sba_range(s, IA64_SBA_IOS_DIST_ROUTE_OFFSET) >> 58;
    return lsb < 16 ? (port >> lsb) & 7 : 0;
}

/*
 * A port transaction nothing takes ends in a master abort, which returns
 * all ones (ioa ERS 6.4: the -1 error indication).
 */
static MemTxResult ia64_sba_io_read(void *opaque, hwaddr addr, uint64_t *data,
                                    unsigned size, MemTxAttrs attrs)
{
    IA64SBAState *s = opaque;
    int rope = ia64_sba_io_rope(s, addr);
    uint8_t buf[8];

    *data = MAKE_64BIT_MASK(0, size * 8);
    if (rope >= 0 && s->rope_io_present[rope] &&
        address_space_read(&s->rope_io[rope], addr, attrs, buf, size) ==
            MEMTX_OK) {
        *data = ldn_le_p(buf, size);
    }
    return MEMTX_OK;
}

static MemTxResult ia64_sba_io_write(void *opaque, hwaddr addr, uint64_t data,
                                     unsigned size, MemTxAttrs attrs)
{
    IA64SBAState *s = opaque;
    int rope = ia64_sba_io_rope(s, addr);
    uint8_t buf[8];

    if (rope >= 0 && s->rope_io_present[rope]) {
        stn_le_p(buf, size, data);
        address_space_write(&s->rope_io[rope], addr, attrs, buf, size);
    }
    return MEMTX_OK;
}

static const MemoryRegionOps ia64_sba_io_ops = {
    .read_with_attrs = ia64_sba_io_read,
    .write_with_attrs = ia64_sba_io_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
    .impl = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
};

static bool ia64_sba_range_reg(hwaddr addr, unsigned int size, unsigned int *n)
{
    if (size != 8 || addr < IA64_SBA_RANGE_FIRST ||
        addr >= IA64_SBA_RANGE_FIRST + 8 * IA64_SBA_RANGE_REGS ||
        (addr & 7)) {
        return false;
    }
    *n = (addr - IA64_SBA_RANGE_FIRST) / 8;
    return true;
}

static bool ia64_sba_stored_reg(hwaddr addr, unsigned int size, unsigned int *n)
{
    unsigned int i;

    if (size != 8) {
        return false;
    }
    for (i = 0; i < IA64_SBA_STORED_REGS; i++) {
        if (ia64_sba_stored_regs[i] == addr) {
            *n = i;
            return true;
        }
    }
    return false;
}

static void ia64_sba_range_write(IA64SBAState *s, unsigned int n,
                                 uint64_t value)
{
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(ia64_sba_ranges); i++) {
        if (ia64_sba_ranges[i].addr == IA64_SBA_RANGE_FIRST + n * 8) {
            value = (value & ia64_sba_ranges[i].writable) |
                    ia64_sba_ranges[i].ones;
            break;
        }
    }
    s->range[n] = value;
}

static void ia64_sba_ranges_reset(IA64SBAState *s)
{
    unsigned int i;

    memset(s->range, 0, sizeof(s->range));
    for (i = 0; i < ARRAY_SIZE(ia64_sba_ranges); i++) {
        s->range[(ia64_sba_ranges[i].addr - IA64_SBA_RANGE_FIRST) / 8] =
            ia64_sba_ranges[i].power_on | ia64_sba_ranges[i].ones;
    }
}

/*
 * The storage behind a function 1 register outside the IOMMU.  These take
 * "any byte enables permitted for an 8 byte write" (mio ERS 3.3).
 */
static uint64_t *ia64_sba_ioc_reg(IA64SBAState *s, hwaddr base)
{
    if (base == IA64_SBA_ROPE_WIDTH_OFFSET) {
        return &s->rope_width;
    }
    if (base >= IA64_SBA_LBA_PORT_FIRST &&
        base < IA64_SBA_LBA_PORT_FIRST + 8 * IA64_SBA_LBA_PORTS) {
        return &s->lba_port[(base - IA64_SBA_LBA_PORT_FIRST) / 8];
    }
    return NULL;
}

static bool ia64_sba_ioc_write(IA64SBAState *s, hwaddr addr, uint64_t value,
                               unsigned int size)
{
    uint64_t base, data, mask;
    uint64_t *reg;
    uint8_t byte_enable;

    if (!ia64_sba_write_shape(addr, value, size, &base, &data, &byte_enable)) {
        return false;
    }
    reg = ia64_sba_ioc_reg(s, base);
    if (reg == NULL) {
        return false;
    }
    mask = MAKE_64BIT_MASK((addr & 7) * 8, size * 8);
    if (base == IA64_SBA_ROPE_WIDTH_OFFSET) {
        *reg = (*reg & ~mask) | (data & mask);
    } else if (mask & IA64_SBA_LBA_PORT_CL) {
        bool cleared = (data & IA64_SBA_LBA_PORT_CL) &&
                       (*reg & IA64_SBA_LBA_PORT_CE);

        *reg = (data & (IA64_SBA_LBA_PORT_CE | IA64_SBA_LBA_PORT_HF)) |
               (cleared ? IA64_SBA_LBA_PORT_CL : 0);
    }
    return true;
}

static MemTxResult ia64_sba_csr_read(void *opaque, hwaddr addr, uint64_t *data,
                                     unsigned int size, MemTxAttrs attrs)
{
    IA64SBAState *s = opaque;
    uint64_t reg;
    bool ok = false;

    (void)attrs;
    qemu_rec_mutex_lock(&s->iommu_lock);
    if (ia64_sba_is_iommu_addr(addr) && size == 8 && !(addr & 7) &&
        addr <= IA64_SBA_IOMMU_LAST) {
        ok = hp_zx1_iommu_frontend_reg_latch(
                 &s->fe, addr - IA64_SBA_IOC_FUNCTION_OFFSET, data);
    }
    qemu_rec_mutex_unlock(&s->iommu_lock);

    if (!ok && addr == IA64_SBA_BUS_CONFIG_OFFSET && size == 8) {
        *data = s->bus_config;
        ok = true;
    }

    if (!ok && addr == IA64_SBA_VGA_CONFIG_OFFSET && size == 8) {
        *data = s->vga_config;
        ok = true;
    }

    if (!ok) {
        unsigned int reg_index;

        if (ia64_sba_range_reg(addr, size, &reg_index)) {
            *data = s->range[reg_index];
            ok = true;
        } else if (size == 8 && addr == IA64_SBA_ERROR_CONTROL_OFFSET) {
            *data = s->error_control;
            ok = true;
        } else if (ia64_sba_stored_reg(addr, size, &reg_index)) {
            *data = s->stored[reg_index];
            ok = true;
        }
    }

    if (!ok && size >= 1 && size <= 8 && (addr & 7) + size <= 8) {
        const uint64_t *ioc = ia64_sba_ioc_reg(s, addr & ~UINT64_C(7));

        if (ioc) {
            reg = *ioc;
        }
        if (ioc || ia64_sba_identity_reg(addr & ~UINT64_C(7), &reg)) {
            /* Right-justify the addressed bytes, like the IOMMU/LBA reads. */
            *data = extract64(reg, (addr & 7) * 8, size * 8);
            ok = true;
        }
    }

    if (!ok) {
        /*
         * Unmodeled mio registers read as zero (do not fault the guest).
         * Report each offset once: firmware polls some of them in loops.
         */
        *data = 0;
        if (!test_and_set_bit(addr, s->unimp_read)) {
            qemu_log_mask(LOG_UNIMP, "ia64-sba: unimplemented read at 0x%"
                          HWADDR_PRIx " (size %u)\n", s->csr_base + addr,
                          size);
        }
    }
    return MEMTX_OK;
}

static MemTxResult ia64_sba_csr_write(void *opaque, hwaddr addr, uint64_t value,
                                      unsigned int size, MemTxAttrs attrs)
{
    IA64SBAState *s = opaque;
    HPSBAIOMMUPurge unmap = { 0 };
    uint64_t ident;
    bool notify = false;
    bool handled = false;

    (void)attrs;
    qemu_rec_mutex_lock(&s->iommu_lock);
    if (ia64_sba_is_iommu_addr(addr)) {
        HPZX1IOMMUWriteResult result;
        uint64_t base, reg_value, reg_offset;
        uint8_t byte_enable;

        if (ia64_sba_write_shape(addr, value, size, &base, &reg_value,
                                 &byte_enable) &&
            base >= IA64_SBA_IOMMU_FIRST && base <= IA64_SBA_IOMMU_LAST) {
            reg_offset = base - IA64_SBA_IOC_FUNCTION_OFFSET;
            if (hp_zx1_iommu_frontend_reg_write(&s->fe, reg_offset, reg_value,
                                                byte_enable, &result)) {
                handled = true;
                if (reg_offset == HP_ZX1_IOC_IOMMU_PCOM) {
                    if (result.purged) {
                        unmap = result.purge;
                        notify = true;
                    }
                } else {
                    /* IBASE/IMASK/TCNFG/PDIR_BASE change the whole mapping. */
                    unmap = ia64_sba_full_unmap;
                    notify = true;
                }
            }
        }
    }
    qemu_rec_mutex_unlock(&s->iommu_lock);

    if (!handled && addr == IA64_SBA_BUS_CONFIG_OFFSET && size == 8) {
        s->bus_config = value;
        handled = true;
    }

    if (!handled && addr == IA64_SBA_VGA_CONFIG_OFFSET && size == 8) {
        s->vga_config = value;
        handled = true;
    }

    if (!handled) {
        handled = ia64_sba_ioc_write(s, addr, value, size);
    }

    if (!handled) {
        unsigned int reg_index;

        if (ia64_sba_stored_reg(addr, size, &reg_index)) {
            if (addr == IA64_SBA_IOC_QUEUE_OFFSET) {
                value &= ~IA64_SBA_IOC_QUEUE_GO;
            }
            s->stored[reg_index] = value;
            handled = true;
        }
    }

    if (!handled && size == 8 && addr == IA64_SBA_ERROR_CONTROL_OFFSET) {
        bool cleared = (value & IA64_SBA_ERROR_CL) &&
                       (s->error_control & IA64_SBA_ERROR_CE);

        s->error_control = (value & ~IA64_SBA_ERROR_CL) |
                           (cleared ? IA64_SBA_ERROR_CL : 0);
        handled = true;
    }

    if (!handled) {
        unsigned int reg_index;

        if (ia64_sba_range_reg(addr, size, &reg_index)) {
            ia64_sba_range_write(s, reg_index, value);
            handled = true;
            if (addr == IA64_SBA_ROPE_CONFIG_OFFSET) {
                ia64_sba_rope_config_update(s);
            } else if (addr == IA64_SBA_LMMIO_DIR0_OFFSET ||
                       addr == IA64_SBA_LMMIO_DIR1_OFFSET ||
                       addr == IA64_SBA_LMMIO_DIST_OFFSET) {
                ia64_sba_lmmio_update(s);
            }
        }
    }

    /* The identity registers are read-only; other writes are unmodeled. */
    if (!handled && !ia64_sba_identity_reg(addr & ~UINT64_C(7), &ident) &&
        !test_and_set_bit(addr, s->unimp_write)) {
        qemu_log_mask(LOG_UNIMP, "ia64-sba: unimplemented write at 0x%"
                      HWADDR_PRIx " (size %u) value 0x%" PRIx64 "\n",
                      s->csr_base + addr, size, value);
    }
    if (notify) {
        ia64_sba_notify_unmap(s, &unmap);
    }
    return MEMTX_OK;
}

static const MemoryRegionOps ia64_sba_csr_ops = {
    .read_with_attrs = ia64_sba_csr_read,
    .write_with_attrs = ia64_sba_csr_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
    .impl = { .min_access_size = 1, .max_access_size = 8, .unaligned = true },
};

static void ia64_sba_frontend_reset(IA64SBAState *s)
{
    /*
     * Present the firmware-programmed safe IOVA window in IBASE/IMASK, with the
     * IBASE enable bit clear so the IOC starts in bypass (identity DMA) until an
     * OS turns translation on.  imask encodes the window size the same way the
     * hardware does: iov_size = ~imask + 1 (the high 32 bits are don't-care --
     * both this model and Linux force them set).
     */
    HPZX1IOMMUResetConfig config = {
        .ibase = IA64_SBA_IOVA_BASE,          /* enable bit (bit0) clear */
        .imask = ~(IA64_SBA_IOVA_SIZE - 1),   /* 1 GiB => 0xffffffffc0000000 */
        .pcom = 0,
        .tcnfg = 0,
        .pdir_base = 0,
    };
    bool ok = hp_zx1_iommu_frontend_reset(&s->fe, &config);

    g_assert(ok);
}

static void ia64_sba_realize(DeviceState *dev, Error **errp)
{
    IA64SBAState *s = IA64_SBA(dev);
    unsigned int i;

    QEMU_BUILD_BUG_ON(IA64_SBA_STORED_REGS != ARRAY_SIZE(s->stored));
    qemu_rec_mutex_init(&s->iommu_lock);
    ia64_sba_frontend_reset(s);
    s->window_base = UINT64_MAX;
    s->unimp_read = bitmap_new(IA64_SBA_CSR_SIZE);
    s->unimp_write = bitmap_new(IA64_SBA_CSR_SIZE);
    ia64_sba_ranges_reset(s);
    s->rope_width = IA64_SBA_ROPE_WIDTH_POWER_ON;
    for (i = 0; i < ARRAY_SIZE(ia64_sba_stored_power_on); i++) {
        unsigned int n;

        if (ia64_sba_stored_reg(ia64_sba_stored_power_on[i].addr, 8, &n)) {
            s->stored[n] = ia64_sba_stored_power_on[i].value;
        }
    }

    /* IOC CSR block, exposed to the CPU at the fixed chipset base. */
    memory_region_init_io(&s->csr, OBJECT(s), &ia64_sba_csr_ops, s,
                          "ia64-sba-csr", IA64_SBA_CSR_SIZE);
    memory_region_add_subregion(get_system_memory(), s->csr_base, &s->csr);
    memory_region_init(&s->rope_config, OBJECT(s), "ia64-sba-rope-config",
                       IA64_SBA_ROPES * IA64_SBA_ROPE_SIZE);
    memory_region_init_io(&s->io_ports, OBJECT(s), &ia64_sba_io_ops, s,
                          "ia64-sba-io-ports", IA64_SBA_IO_PORTS);
    /*
     * The decode only forwards: a device behind it (the INT 10h stand-in)
     * may make port accesses of its own through it.
     */
    s->io_ports.disable_reentrancy_guard = true;

    /*
     * DMA translation for every ioa (ia64_lba_attach_dma): IOPDIR walk, else
     * bypass to system memory.
     */
    memory_region_init_iommu(&s->iommu, sizeof(s->iommu),
                             TYPE_IA64_SBA_IOMMU_MEMORY_REGION, OBJECT(s),
                             "ia64-sba-dma", IA64_SBA_IOMMU_SIZE);
}

static void ia64_sba_unrealize(DeviceState *dev)
{
    IA64SBAState *s = IA64_SBA(dev);

    g_free(s->unimp_read);
    g_free(s->unimp_write);
}

uint32_t ia64_sba_tristated_agents(IA64SBAState *s)
{
    return extract64(s->bus_config, IA64_SBA_BUS_CONFIG_TRISTATE_SHIFT, 4);
}

MemoryRegion *ia64_sba_dma_region(IA64SBAState *s)
{
    return MEMORY_REGION(&s->iommu);
}

/*
 * The registers of the ERS take their power-on values.  Those outside it stay:
 * of the bus configuration register the firmware needs that, and of the others
 * it is not known.
 */
static void ia64_sba_reset(DeviceState *dev)
{
    IA64SBAState *s = IA64_SBA(dev);

    qemu_rec_mutex_lock(&s->iommu_lock);
    ia64_sba_frontend_reset(s);
    qemu_rec_mutex_unlock(&s->iommu_lock);
    ia64_sba_notify_unmap(s, &ia64_sba_full_unmap);
    ia64_sba_ranges_reset(s);
    ia64_sba_rope_config_update(s);
    ia64_sba_lmmio_update(s);
    memset(s->lba_port, 0, sizeof(s->lba_port));
    s->rope_width = IA64_SBA_ROPE_WIDTH_POWER_ON;
}

/*
 * Migrate the IOC register latches and the round-robin cursor.  The IOTLB is a
 * pure translation cache reconstructible from the (migrated) guest IOPDIR, so
 * it is not migrated; it is cleared on load and re-walked on demand.  The rope
 * window and the LMMIO window follow from the loaded range registers, so the
 * destination opens them as the source had them.
 */
static int ia64_sba_post_load(void *opaque, int version_id)
{
    IA64SBAState *s = opaque;

    hp_zx1_iotlb_clear(&s->fe.iotlb);
    s->fe.rr_next = 0;
    ia64_sba_rope_config_update(s);
    ia64_sba_lmmio_update(s);
    return 0;
}

static const VMStateDescription vmstate_ia64_sba = {
    .name = "ia64-sba-ioc",
    .version_id = 6,
    .minimum_version_id = 6,
    .post_load = ia64_sba_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64(fe.ibase, IA64SBAState),
        VMSTATE_UINT64(fe.imask, IA64SBAState),
        VMSTATE_UINT64(fe.pcom, IA64SBAState),
        VMSTATE_UINT64(fe.tcnfg, IA64SBAState),
        VMSTATE_UINT64(fe.pdir_base, IA64SBAState),
        VMSTATE_UINT64(bus_config, IA64SBAState),
        VMSTATE_UINT64(vga_config, IA64SBAState),
        VMSTATE_UINT64_ARRAY(lba_port, IA64SBAState, IA64_SBA_LBA_PORTS),
        VMSTATE_UINT64_ARRAY(range, IA64SBAState, IA64_SBA_RANGE_REGS),
        VMSTATE_UINT64(error_control, IA64SBAState),
        VMSTATE_UINT64(rope_width, IA64SBAState),
        VMSTATE_UINT64_ARRAY(stored, IA64SBAState, IA64_SBA_STORED_REGS),
        VMSTATE_END_OF_LIST()
    },
};

static const Property ia64_sba_properties[] = {
    DEFINE_PROP_UINT64("csr-base", IA64SBAState, csr_base, IA64_SBA_CSR_BASE),
};

static void ia64_sba_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = ia64_sba_realize;
    dc->unrealize = ia64_sba_unrealize;
    dc->desc = "HP zx1 SBA IOC IOMMU";
    dc->vmsd = &vmstate_ia64_sba;
    device_class_set_legacy_reset(dc, ia64_sba_reset);
    device_class_set_props(dc, ia64_sba_properties);
    /* Chipset device, not user-pluggable. */
    dc->user_creatable = false;
}

static const TypeInfo ia64_sba_info = {
    .name          = TYPE_IA64_SBA,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(IA64SBAState),
    .class_init    = ia64_sba_class_init,
};

static uint64_t ia64_sba_iommu_min_page_size(IOMMUMemoryRegion *iommu)
{
    (void)iommu;
    return 4 * KiB;
}

static int ia64_sba_iommu_notify_flag_changed(IOMMUMemoryRegion *iommu,
                                              IOMMUNotifierFlag old_flags,
                                              IOMMUNotifierFlag new_flags,
                                              Error **errp)
{
    unsigned int unsupported = (unsigned int)new_flags &
                               ~(unsigned int)IOMMU_NOTIFIER_UNMAP;

    (void)iommu;
    (void)old_flags;
    if (unsupported) {
        error_setg(errp, "zx1 SBA IOMMU does not support notifier flags 0x%x",
                   unsupported);
        return -EINVAL;
    }
    return 0;
}

static void ia64_sba_iommu_class_init(ObjectClass *klass, const void *data)
{
    IOMMUMemoryRegionClass *imrc = IOMMU_MEMORY_REGION_CLASS(klass);

    imrc->translate = ia64_sba_translate;
    imrc->get_min_page_size = ia64_sba_iommu_min_page_size;
    imrc->notify_flag_changed = ia64_sba_iommu_notify_flag_changed;
}

static const TypeInfo ia64_sba_iommu_info = {
    .parent = TYPE_IOMMU_MEMORY_REGION,
    .name = TYPE_IA64_SBA_IOMMU_MEMORY_REGION,
    .class_init = ia64_sba_iommu_class_init,
};

static void ia64_sba_register_types(void)
{
    type_register_static(&ia64_sba_info);
    type_register_static(&ia64_sba_iommu_info);
}

type_init(ia64_sba_register_types)
