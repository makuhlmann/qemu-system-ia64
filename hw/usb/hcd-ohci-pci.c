/*
 * QEMU USB OHCI Emulation
 * Copyright (c) 2004 Gianni Tedesco
 * Copyright (c) 2006 CodeSourcery
 * Copyright (c) 2006 Openedhand Ltd.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/timer.h"
#include "hw/usb/usb.h"
#include "migration/vmstate.h"
#include "hw/pci/pci_device.h"
#include "hw/core/sysbus.h"
#include "hw/core/qdev-dma.h"
#include "hw/core/qdev-properties.h"
#include "trace.h"
#include "hcd-ohci.h"
#include "qom/object.h"

#define TYPE_PCI_OHCI "pci-ohci"
#define TYPE_NEC_OHCI "nec-usb-ohci"
OBJECT_DECLARE_SIMPLE_TYPE(OHCIPCIState, PCI_OHCI)

struct OHCIPCIState {
    /*< private >*/
    PCIDevice parent_obj;
    /*< public >*/

    OHCIState state;
    MemoryRegion bar;
    char *masterbus;
    uint32_t num_ports;
    uint32_t firstport;
    uint8_t interrupt_pin;
};

/**
 * A typical PCI OHCI will additionally set PERR in its configspace to
 * signal that it got an error.
 */
static void ohci_pci_die(struct OHCIState *ohci)
{
    OHCIPCIState *dev = container_of(ohci, OHCIPCIState, state);

    ohci_sysbus_die(ohci);

    pci_word_test_and_set_mask(dev->parent_obj.config + PCI_STATUS,
                               PCI_STATUS_DETECTED_PARITY);
}

/* Everything but BAR0, which the variants size differently. */
static bool usb_ohci_pci_init(PCIDevice *dev, Error **errp)
{
    Error *err = NULL;
    OHCIPCIState *ohci = PCI_OHCI(dev);

    /* PCI 2.2 parts with a memory range only */
    pci_init_pci22_config(dev, PCI_COMMAND_MEMORY | PCI_COMMAND_MASTER |
                          PCI_COMMAND_PARITY | PCI_COMMAND_SERR, 0xff);
    dev->config[PCI_CLASS_PROG] = 0x10; /* OHCI */
    if (ohci->interrupt_pin < 1 || ohci->interrupt_pin > PCI_NUM_PINS) {
        error_setg(errp, "interrupt-pin must be between 1 and %d",
                   PCI_NUM_PINS);
        return false;
    }
    dev->config[PCI_INTERRUPT_PIN] = ohci->interrupt_pin;

    usb_ohci_init(&ohci->state, DEVICE(dev), ohci->num_ports, 0,
                  ohci->masterbus, ohci->firstport,
                  pci_get_address_space(dev), ohci_pci_die, &err);
    if (err) {
        error_propagate(errp, err);
        return false;
    }

    ohci->state.irq = pci_allocate_irq(dev);
    return true;
}

static void usb_ohci_realize_pci(PCIDevice *dev, Error **errp)
{
    OHCIPCIState *ohci = PCI_OHCI(dev);

    if (usb_ohci_pci_init(dev, errp)) {
        pci_register_bar(dev, 0, 0, &ohci->state.mem);
    }
}

static void usb_ohci_exit(PCIDevice *dev)
{
    OHCIPCIState *ohci = PCI_OHCI(dev);
    OHCIState *s = &ohci->state;

    trace_usb_ohci_exit(s->name);
    ohci_bus_stop(s);

    if (s->async_td) {
        usb_cancel_packet(&s->usb_packet);
        s->async_td = 0;
    }
    ohci_stop_endpoints(s);

    if (!ohci->masterbus) {
        usb_bus_release(&s->bus);
    }

    ohci_timers_cleanup(s);
}

static void usb_ohci_reset_pci(DeviceState *d)
{
    PCIDevice *dev = PCI_DEVICE(d);
    OHCIPCIState *ohci = PCI_OHCI(dev);
    OHCIState *s = &ohci->state;

    ohci_hard_reset(s);
}

static const Property ohci_pci_properties[] = {
    DEFINE_PROP_STRING("masterbus", OHCIPCIState, masterbus),
    DEFINE_PROP_UINT32("num-ports", OHCIPCIState, num_ports, 3),
    DEFINE_PROP_UINT32("firstport", OHCIPCIState, firstport, 0),
    DEFINE_PROP_UINT8("interrupt-pin", OHCIPCIState, interrupt_pin, 1),
};

static const VMStateDescription vmstate_ohci = {
    .name = "ohci",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, OHCIPCIState),
        VMSTATE_STRUCT(state, OHCIPCIState, 1, vmstate_ohci_state, OHCIState),
        VMSTATE_END_OF_LIST()
    }
};

static void ohci_pci_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    k->realize = usb_ohci_realize_pci;
    k->exit = usb_ohci_exit;
    k->vendor_id = PCI_VENDOR_ID_APPLE;
    k->device_id = PCI_DEVICE_ID_APPLE_IPID_USB;
    k->class_id = PCI_CLASS_SERIAL_USB;
    set_bit(DEVICE_CATEGORY_USB, dc->categories);
    dc->desc = "Apple USB Controller";
    device_class_set_props(dc, ohci_pci_properties);
    dc->hotpluggable = false;
    dc->vmsd = &vmstate_ohci;
    device_class_set_legacy_reset(dc, usb_ohci_reset_pci);
}

static const TypeInfo ohci_pci_info = {
    .name          = TYPE_PCI_OHCI,
    .parent        = TYPE_PCI_DEVICE,
    .instance_size = sizeof(OHCIPCIState),
    .class_init    = ohci_pci_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

/*
 * An OHCI function of the NEC uPD720100A, as the HP rx2600 carries it at
 * 00:01.0 and 00:01.1 (configuration space read under its EFI and under
 * Linux 2.4.27, 2026-10-03 and 2026-10-10): medium DEVSEL, MIN_GNT 01h,
 * MAX_LAT 2Ah, a writable latency timer (its firmware leaves 80h), a 4 KiB
 * memory BAR, and PCI PM 1.1 at 40h as the only capability, with D1, D2 and
 * PME# from D0 to D3hot.  Function 0 also holds E0h-E3h, which reads
 * C4303305h on that machine and 0 on function 1; without the uPD720100A
 * user's manual its fields stay read-only.
 */
#define NEC_OHCI_BAR_SIZE   0x1000
#define NEC_OHCI_PM_CAP     0x40
#define NEC_OHCI_EXT        0xe0
#define NEC_OHCI_EXT_VALUE  0xc4303305U

/* The BAR beyond the operational registers; the capture does not show it. */
static uint64_t nec_ohci_reserved_read(void *opaque, hwaddr addr,
                                       unsigned size)
{
    return 0;
}

static void nec_ohci_reserved_write(void *opaque, hwaddr addr, uint64_t val,
                                    unsigned size)
{
}

static const MemoryRegionOps nec_ohci_reserved_ops = {
    .read = nec_ohci_reserved_read,
    .write = nec_ohci_reserved_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 1,
    .valid.max_access_size = 4,
};

static void nec_ohci_realize(PCIDevice *dev, Error **errp)
{
    OHCIPCIState *ohci = PCI_OHCI(dev);

    if (!usb_ohci_pci_init(dev, errp)) {
        return;
    }
    ohci->state.smi_pin = true;

    memory_region_init_io(&ohci->bar, OBJECT(dev), &nec_ohci_reserved_ops,
                          ohci, "nec-ohci-bar", NEC_OHCI_BAR_SIZE);
    memory_region_add_subregion_overlap(&ohci->bar, 0, &ohci->state.mem, 1);
    pci_register_bar(dev, 0, PCI_BASE_ADDRESS_SPACE_MEMORY, &ohci->bar);

    pci_set_word(dev->config + PCI_STATUS, PCI_STATUS_DEVSEL_MEDIUM);
    dev->config[PCI_MIN_GNT] = 0x01;
    dev->config[PCI_MAX_LAT] = 0x2a;

    if (pci_pm_init(dev, NEC_OHCI_PM_CAP, errp) < 0) {
        return;
    }
    pci_set_word(dev->config + NEC_OHCI_PM_CAP + PCI_PM_PMC,
                 PCI_PM_CAP_PME_D3hot | PCI_PM_CAP_PME_D2 |
                 PCI_PM_CAP_PME_D1 | PCI_PM_CAP_PME_D0 |
                 PCI_PM_CAP_D2 | PCI_PM_CAP_D1 | 2);
    /* PCI PM 1.1 §3.2.4: with PME# supported, PME_En is read-write. */
    pci_set_word(dev->wmask + NEC_OHCI_PM_CAP + PCI_PM_CTRL,
                 PCI_PM_CTRL_STATE_MASK | PCI_PM_CTRL_PME_ENABLE);
    pci_set_word(dev->w1cmask + NEC_OHCI_PM_CAP + PCI_PM_CTRL,
                 PCI_PM_CTRL_PME_STATUS);

    if (PCI_FUNC(dev->devfn) == 0) {
        pci_set_long(dev->config + NEC_OHCI_EXT, NEC_OHCI_EXT_VALUE);
    }
}

/*
 * The PCI core returns the power state to D0.  PME_En is sticky only with
 * PME# from D3cold, which this function does not have (PCI PM 1.1 §3.2.4).
 */
static void nec_ohci_reset(DeviceState *d)
{
    PCIDevice *dev = PCI_DEVICE(d);

    usb_ohci_reset_pci(d);
    pci_word_test_and_clear_mask(dev->config + NEC_OHCI_PM_CAP + PCI_PM_CTRL,
                                 PCI_PM_CTRL_PME_ENABLE);
}

static void nec_ohci_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    k->realize = nec_ohci_realize;
    device_class_set_legacy_reset(dc, nec_ohci_reset);
    k->vendor_id = PCI_VENDOR_ID_NEC;
    k->device_id = PCI_DEVICE_ID_NEC_UPD720100_OHCI;
    k->revision = 0x41;
    k->subsystem_vendor_id = PCI_VENDOR_ID_NEC;
    k->subsystem_id = PCI_DEVICE_ID_NEC_UPD720100_OHCI;
    dc->desc = "NEC uPD720100A USB OHCI function";
}

static const TypeInfo nec_ohci_info = {
    .name          = TYPE_NEC_OHCI,
    .parent        = TYPE_PCI_OHCI,
    .class_init    = nec_ohci_class_init,
};

static void ohci_pci_register_types(void)
{
    type_register_static(&ohci_pci_info);
    type_register_static(&nec_ohci_info);
}

type_init(ohci_pci_register_types)
