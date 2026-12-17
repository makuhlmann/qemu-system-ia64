/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_IA64_PCI_H
#define HW_IA64_PCI_H

#include "qemu/typedefs.h"
#include "hw/ia64/ia64_vpc_abi.h"

#define TYPE_IA64_PCI_HOST_BRIDGE "ia64-pcihost"

/* IA64_PCI_IO_* and IA64_PCI_CONFIG_* live in ia64_vpc_abi.h (shared with
 * the firmware). */
#if (IA64_PCI_IO_BASE & (IA64_PCI_IO_SPARSE_SIZE - 1)) != 0
#error "IA64_PCI_IO_BASE must be aligned for sparse I/O port addresses"
#endif

#define IA64_PCI_INTX_GSI_BASE 16
#define IA64_PCI_INTX_LINES    4

int ia64_pci_route_intx_gsi(uint8_t devfn, int irq_num);

/*
 * A board's INTx wiring for one PCI slot: the interrupt-controller input each
 * of INTA..INTD reaches.  A root given a table drives those inputs directly
 * (its GPIO outputs are numbered by input); a slot the table does not list
 * swizzles into the four inputs at @fallback_base.
 */
typedef struct IA64IntxRoute {
    uint8_t slot;
    uint8_t gsi[4];          /* INTA..INTD */
} IA64IntxRoute;
#define IA64_PCI_INTX_MAX_OUTPUTS 64
int ia64_intx_route_lookup(const IA64IntxRoute *routes, unsigned int nroutes,
                           unsigned int fallback_base, uint8_t devfn, int pin);
void ia64_pci_host_set_intx_routes(DeviceState *dev,
                                   const IA64IntxRoute *routes,
                                   unsigned int nroutes,
                                   unsigned int fallback_base);

/*
 * The shared identity-mapped MMIO/I/O windows of the primary host bridge.  The
 * zx1 Mercury host bridge (hw/ia64/ia64_mercury.c) registers its second root bus
 * against these same regions so device BARs on the Mercury bus land in the same
 * fixed aperture the machine already programs -- see ia64_mercury.c.
 */
MemoryRegion *ia64_pci_host_mmio(DeviceState *pci_host);
/*
 * Route [base, IA64_PCI_MMIO_BASE) to PCI as well -- the 460GX's variable
 * gap, whose bottom the compatibility port's PCIS register sets.  Without the
 * fixed window ("fixed-window" off, zx1) the range runs from base to the top
 * of the PCI window instead.  RAM below it keeps priority; a base at or above
 * the range's end removes it.
 */
void ia64_pci_host_set_low_mmio_window(DeviceState *pci_host, uint64_t base);
/*
 * The processor's I/O port window.  Without "routed-io" it is also the I/O
 * space of every root bus; with it the root bus has its own, and the board
 * puts the decode that routes the ports in the window.
 */
MemoryRegion *ia64_pci_host_io(DeviceState *pci_host);
void ia64_pci_host_set_io_ports(DeviceState *pci_host, MemoryRegion *ports);

#endif
