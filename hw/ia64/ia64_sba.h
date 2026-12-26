/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * HP zx1 SBA (System Bus Adapter) IOC IOMMU for the ia64-vpc machine.
 */

#ifndef HW_IA64_SBA_H
#define HW_IA64_SBA_H

#include "hw/core/sysbus.h"
#include "hw/pci-host/hp-zx1-iommu.h"
#include "system/memory.h"
#include "qemu/thread.h"
#include "qom/object.h"

#define TYPE_IA64_SBA "ia64-sba-ioc"
OBJECT_DECLARE_SIMPLE_TYPE(IA64SBAState, IA64_SBA)

#define TYPE_IA64_SBA_IOMMU_MEMORY_REGION "ia64-sba-iommu-memory-region"

/* The mio's ropes, which share out the I/O port space (mio ERS 2.4.1). */
#define IA64_SBA_IO_ROPES              8

struct IA64SBAState {
    SysBusDevice parent_obj;

    MemoryRegion csr;              /* IOC CSR window, mapped at csr_base       */
    IOMMUMemoryRegion iommu;       /* the single translating region            */
    QemuRecMutex iommu_lock;       /* serializes translate + register access   */
    HPZX1IOMMUFrontend fe;         /* adopted zx1 IOC frontend (ibase/.../TLB)  */

    uint64_t csr_base;             /* fixed chipset MMIO base (IA64_SBA_CSR_BASE) */
    /* CSR offsets already reported as unimplemented, one bit per offset. */
    uint64_t bus_config;           /* FED0_9410, kept across a platform reset */
    uint64_t vga_config;           /* FED0_9418, bit 25 = the box has a VGA   */
    uint64_t lba_port[8];          /* LBA_Port(N)_CNTRL, FED0_1200 + 8 * N    */
    uint64_t range[28];            /* address range registers, FED0_0300 on   */
    uint64_t error_control;        /* the IOC's own error log control, 0x0108 */
    uint64_t rope_width;           /* ROPE_CONFIG, FED0_1040                   */
    uint64_t stored[24];           /* ia64_sba_stored_regs, ia64_sba.c         */
    void (*window_notify)(void *opaque, uint64_t base);
    void *window_opaque;
    uint64_t window_base;          /* lowest enabled LMMIO base, or ~0       */
    MemoryRegion rope_config;      /* the 16 rope guests, per FED0_03A8       */
    uint64_t rope_base;            /* where it is mapped while enabled        */
    bool rope_mapped;
    MemoryRegion io_ports;         /* the processor's I/O port space, routed  */
    AddressSpace rope_io[IA64_SBA_IO_ROPES];
    bool rope_io_present[IA64_SBA_IO_ROPES];
    unsigned long *unimp_read;
    unsigned long *unimp_write;
};

/* Inbound DMA as the SBA translates it, for an ioa to decode in front of. */
MemoryRegion *ia64_sba_dma_region(IA64SBAState *s);

/*
 * The bus agents, one bit each, that the power-on configuration of the next
 * RESET# keeps off the bus.
 */
uint32_t ia64_sba_tristated_agents(IA64SBAState *s);

/*
 * Put @mr in rope @rope's 8 KiB slot of the rope guest configuration space.
 * The firmware reads the rope guest's identity there to recognise the I/O host
 * bridge below that rope; the window itself follows ROPE_CONFIG_BASE.
 */
void ia64_sba_add_rope(IA64SBAState *s, unsigned int rope, MemoryRegion *mr);

/*
 * Rope @rope's I/O port space, where the mio sends the I/O port transactions
 * it routes there.  The second rope of a double-wide rope names the space of
 * the first (mio ERS 2.4.1).
 */
void ia64_sba_set_rope_io(IA64SBAState *s, unsigned int rope, MemoryRegion *io);

/*
 * The processor's I/O port space, ports 0 to FFFFh, as the mio claims and
 * routes it to the ropes (mio ERS 2.4.1, 2.5.4).
 */
MemoryRegion *ia64_sba_io_ports(IA64SBAState *s);

/*
 * Hear where the firmware puts the LMMIO ranges.  The machine opens its PCI
 * MMIO window there: PCI addresses are CPU physical addresses on this
 * platform, so a device whose BAR the firmware sets from a range the machine
 * does not decode is unreachable.
 */
void ia64_sba_set_window_notify(IA64SBAState *s,
                                void (*notify)(void *opaque, uint64_t base),
                                void *opaque);

#endif /* HW_IA64_SBA_H */
