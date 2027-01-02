/*
 * The configuration face of the Intel 460GX platform's Programmable Interrupt
 * Device, on the compatibility bus.  It decodes no address range and raises no
 * interrupt.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"

#include "hw/ia64/ia64_460gx_identity.h"
#include "hw/pci/pci.h"
#include "hw/pci/pci_device.h"
#include "migration/vmstate.h"
#include "qemu/module.h"

#define IA64_460GX_PID_INPUTS       0x70
#define IA64_460GX_PID_INPUTS_LEN   8

static void ia64_460gx_pid_realize(PCIDevice *pci, Error **errp)
{
    /*
     * No document gives the part's registers.  The i2000's firmware writes
     * command 0107h, the latency timer and the cache line size, and programs
     * registers between 40h and A8h, which therefore hold what is written.
     */
    pci_init_pci22_config(pci, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                          PCI_COMMAND_MASTER | PCI_COMMAND_SERR, 0xff);
    memset(pci->wmask + PCI_CONFIG_HEADER_SIZE, 0xff,
           PCI_CONFIG_SPACE_SIZE - PCI_CONFIG_HEADER_SIZE);
    /*
     * 74h is the state of 32 interrupt inputs, and 6Ch its enable bits: the
     * firmware's PMI handler ANDs the two (SAL_B 4C2F20h) and takes bit 30,
     * the chipset's error interrupt, away at the source (4C4EC6h).  70h is
     * the other half.  No input is wired to them here.  They must not keep a
     * written value: the handler leaves CF8h at 74h (SAL_B 4C2990h), so a
     * PMI between the two halves of a configuration write sends the data
     * here, and the handler does not return before both are 0.
     */
    memset(pci->wmask + IA64_460GX_PID_INPUTS, 0, IA64_460GX_PID_INPUTS_LEN);
    /* The I/O APIC programming interface; PCI spec appendix D. */
    pci_config_set_prog_interface(pci->config, 0x20);
    pci_set_word(pci->config + PCI_SUBSYSTEM_VENDOR_ID, 0);
    pci_set_word(pci->config + PCI_SUBSYSTEM_ID, 0);
}

static void ia64_460gx_pid_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    PCIDeviceClass *pc = PCI_DEVICE_CLASS(oc);

    pc->realize = ia64_460gx_pid_realize;
    pc->vendor_id = PCI_VENDOR_ID_INTEL;
    pc->device_id = 0x123d;
    pc->revision = 0x01;
    pc->class_id = PCI_CLASS_SYSTEM_PIC;
    dc->desc = "Intel 683053 Programmable Interrupt Device";
    dc->vmsd = &vmstate_pci_device;
    /* A chipset device, placed by the machine. */
    dc->user_creatable = false;
    dc->hotpluggable = false;
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
}

static const TypeInfo ia64_460gx_pid_info = {
    .name = TYPE_IA64_460GX_PID,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(PCIDevice),
    .class_init = ia64_460gx_pid_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

static void ia64_460gx_identity_register_types(void)
{
    type_register_static(&ia64_460gx_pid_info);
}

type_init(ia64_460gx_identity_register_types)
