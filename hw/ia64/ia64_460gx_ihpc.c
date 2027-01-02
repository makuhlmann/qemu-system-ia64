/*
 * Intel 82466GX (WXB) Integrated Hot-Plug Controller, one per WXB PCI bus
 * (460GX Chipset Software Developer's Manual, chapter 8).
 *
 * The board straps no hot-plug slot, so the slot enable, power and LED bits
 * are not writable and the slot inputs read 0; the i2000's _PRT routes the
 * controller at device 0Fh of both buses.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"

#include "hw/ia64/ia64_460gx_identity.h"
#include "hw/pci/pci.h"
#include "hw/pci/pci_device.h"
#include "migration/vmstate.h"
#include "qemu/module.h"

OBJECT_DECLARE_SIMPLE_TYPE(IA64IHPCState, IA64_460GX_IHPC)

#define IHPC_BAR_SIZE           0x100
#define IHPC_REGS               0x34

/* Configuration registers (8.1.16-8.1.23) */
#define IHPC_CFG_SLOT_ID        0x40
#define IHPC_CFG_MISC           0x42
#define   IHPC_CFG_MISC_RESET       0x0002
#define   IHPC_CFG_MISC_CHANGE_ID   0x8000
#define   IHPC_CFG_MISC_INHIBIT     0x4000
#define   IHPC_CFG_MISC_FAULT_EN    0x2000
#define   IHPC_CFG_MISC_LOCK_APDD   0x1000
#define   IHPC_CFG_MISC_INDEX_EN    0x0080
#define IHPC_CFG_INDEX          0x50
#define IHPC_CFG_DATA           0x54

/* Memory mapped registers (8.2.2-8.2.15) */
#define IHPC_MISC               0x02
#define   IHPC_MISC_SHIFT_GO        0x01
#define   IHPC_MISC_SHIFT_INT_EN    0x02
#define   IHPC_MISC_SHIFT_INT       0x04
#define IHPC_MISC_HI            0x03
#define   IHPC_MISC_HI_APD_DISABLE  0x02
#define   IHPC_MISC_HI_FAULT_EN     0x04
#define   IHPC_MISC_HI_FAULT_SERR   0x40
#define IHPC_INT_MASK           0x0c
#define IHPC_SERIAL_POINTER     0x11
#define IHPC_OUTPUTS            0x13
#define IHPC_SLOT_ID            0x28
#define IHPC_REDIRECT           0x2c

struct IA64IHPCState {
    PCIDevice parent_obj;

    MemoryRegion mmio;
    uint8_t regs[IHPC_REGS];
    /* The write-once subsystem IDs, one bit each, that are written. */
    uint8_t subsystem_written;
};

static uint8_t ihpc_reg_wmask(IA64IHPCState *s, unsigned int reg)
{
    uint16_t misc = pci_get_word(s->parent_obj.config + IHPC_CFG_MISC);

    switch (reg) {
    case IHPC_MISC:
        return IHPC_MISC_SHIFT_INT_EN;
    case IHPC_MISC_HI:
        return IHPC_MISC_HI_FAULT_SERR | IHPC_MISC_HI_FAULT_EN |
               (misc & IHPC_CFG_MISC_LOCK_APDD ? 0 :
                IHPC_MISC_HI_APD_DISABLE);
    case IHPC_INT_MASK ... IHPC_INT_MASK + 3:
    case IHPC_OUTPUTS:
    case IHPC_REDIRECT:
        return 0x3f;
    case IHPC_SERIAL_POINTER:
        return 0x0f;
    default:
        return 0;
    }
}

static void ihpc_update_irq(IA64IHPCState *s)
{
    pci_set_irq(&s->parent_obj, !!(s->regs[IHPC_MISC] & IHPC_MISC_SHIFT_INT));
}

static uint8_t ihpc_reg_read(IA64IHPCState *s, unsigned int reg)
{
    if (reg == IHPC_SLOT_ID) {
        return s->parent_obj.config[IHPC_CFG_SLOT_ID];
    }
    return reg < IHPC_REGS ? s->regs[reg] : 0;
}

static void ihpc_reg_write(IA64IHPCState *s, unsigned int reg, uint8_t val)
{
    uint8_t *config = s->parent_obj.config;
    uint8_t wmask = ihpc_reg_wmask(s, reg);

    if (reg == IHPC_SLOT_ID) {
        config[IHPC_CFG_SLOT_ID] = val;
        return;
    }
    if (reg >= IHPC_REGS) {
        return;
    }
    s->regs[reg] = (s->regs[reg] & ~wmask) | (val & wmask);
    if (reg == IHPC_MISC) {
        s->regs[reg] &= ~(val & IHPC_MISC_SHIFT_INT);
        /* With no slot there is nothing to shift out: it ends at once. */
        if ((val & IHPC_MISC_SHIFT_GO) && (val & IHPC_MISC_SHIFT_INT_EN)) {
            s->regs[reg] |= IHPC_MISC_SHIFT_INT;
        }
        ihpc_update_irq(s);
    } else if (reg == IHPC_MISC_HI) {
        config[IHPC_CFG_MISC + 1] &= ~(IHPC_CFG_MISC_FAULT_EN >> 8);
        if (val & IHPC_MISC_HI_FAULT_EN) {
            config[IHPC_CFG_MISC + 1] |= IHPC_CFG_MISC_FAULT_EN >> 8;
        }
    }
}

static uint64_t ihpc_mmio_read(void *opaque, hwaddr addr, unsigned int size)
{
    return ihpc_reg_read(opaque, addr);
}

static void ihpc_mmio_write(void *opaque, hwaddr addr, uint64_t val,
                            unsigned int size)
{
    ihpc_reg_write(opaque, addr, val);
}

static const MemoryRegionOps ihpc_mmio_ops = {
    .read = ihpc_mmio_read,
    .write = ihpc_mmio_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8 },
    .impl = { .min_access_size = 1, .max_access_size = 1 },
};

/* The register that byte @addr of configuration space reaches, or -1. */
static int ihpc_config_data_reg(PCIDevice *pci, uint32_t addr)
{
    uint16_t misc = pci_get_word(pci->config + IHPC_CFG_MISC);

    if (addr < IHPC_CFG_DATA || addr >= IHPC_CFG_DATA + 4 ||
        !(misc & IHPC_CFG_MISC_INDEX_EN) || (misc & IHPC_CFG_MISC_INHIBIT)) {
        return -1;
    }
    return pci->config[IHPC_CFG_INDEX] + addr - IHPC_CFG_DATA;
}

static uint32_t ihpc_config_read(PCIDevice *pci, uint32_t addr, int len)
{
    uint32_t val = pci_default_read_config(pci, addr, len);
    int i, reg;

    for (i = 0; i < len; i++) {
        reg = ihpc_config_data_reg(pci, addr + i);
        if (reg >= 0) {
            val = deposit32(val, i * 8, 8,
                            ihpc_reg_read(IA64_460GX_IHPC(pci), reg));
        }
    }
    return val;
}

/* What the write-once bits of the miscellaneous register bring about. */
static void ihpc_apply_config(IA64IHPCState *s)
{
    PCIDevice *pci = PCI_DEVICE(s);
    uint16_t misc = pci_get_word(pci->config + IHPC_CFG_MISC);

    pci_set_word(pci->config + PCI_DEVICE_ID,
                 misc & IHPC_CFG_MISC_CHANGE_ID ? 0x123e : 0x123f);
    memory_region_set_enabled(&s->mmio, !(misc & IHPC_CFG_MISC_INHIBIT));
}

static void ihpc_config_write(PCIDevice *pci, uint32_t addr, uint32_t val,
                              int len)
{
    IA64IHPCState *s = IA64_460GX_IHPC(pci);
    uint8_t written = s->subsystem_written;
    int i, reg;

    pci_default_write_config(pci, addr, val, len);
    for (i = 0; i < len; i++, val >>= 8) {
        uint32_t a = addr + i;
        uint8_t v = val;

        if (a >= PCI_SUBSYSTEM_VENDOR_ID && a < PCI_SUBSYSTEM_ID + 2) {
            uint8_t bit = a < PCI_SUBSYSTEM_ID ? 1 : 2;

            if (!(written & bit)) {
                pci->config[a] = v;
                s->subsystem_written |= bit;
            }
        } else if (a == IHPC_CFG_MISC + 1) {
            pci->config[a] |= v & ((IHPC_CFG_MISC_CHANGE_ID |
                                    IHPC_CFG_MISC_INHIBIT |
                                    IHPC_CFG_MISC_LOCK_APDD) >> 8);
            s->regs[IHPC_MISC_HI] &= ~IHPC_MISC_HI_FAULT_EN;
            if (v & (IHPC_CFG_MISC_FAULT_EN >> 8)) {
                s->regs[IHPC_MISC_HI] |= IHPC_MISC_HI_FAULT_EN;
            }
            ihpc_apply_config(s);
        } else {
            reg = ihpc_config_data_reg(pci, a);
            if (reg >= 0) {
                ihpc_reg_write(s, reg, v);
            }
        }
    }
}

static void ihpc_reset_hold(Object *obj, ResetType type)
{
    IA64IHPCState *s = IA64_460GX_IHPC(obj);
    uint8_t *config = s->parent_obj.config;

    memset(s->regs, 0, sizeof(s->regs));
    s->regs[IHPC_MISC] = 0x40;
    memset(s->regs + IHPC_INT_MASK, 0xff, 4);
    s->subsystem_written = 0;
    pci_set_long(config + PCI_SUBSYSTEM_VENDOR_ID, 0);
    memset(config + PCI_CONFIG_HEADER_SIZE, 0,
           PCI_CONFIG_SPACE_SIZE - PCI_CONFIG_HEADER_SIZE);
    pci_set_word(config + IHPC_CFG_MISC, IHPC_CFG_MISC_RESET);
    ihpc_apply_config(s);
}

/* After the PCI core, which clears the register (8.1.14). */
static void ihpc_reset_exit(Object *obj, ResetType type)
{
    PCI_DEVICE(obj)->config[PCI_INTERRUPT_LINE] = 0xff;
}

static int ihpc_post_load(void *opaque, int version_id)
{
    ihpc_apply_config(opaque);
    return 0;
}

static void ihpc_realize(PCIDevice *pci, Error **errp)
{
    IA64IHPCState *s = IA64_460GX_IHPC(pci);

    pci_init_pci22_config(pci, PCI_COMMAND_MEMORY | PCI_COMMAND_PARITY |
                          PCI_COMMAND_SERR, 0xff);
    /* It is never a master, and neither signals nor sees an abort (8.1.5). */
    pci_set_word(pci->w1cmask + PCI_STATUS,
                 PCI_STATUS_SIG_SYSTEM_ERROR | PCI_STATUS_DETECTED_PARITY);
    pci_set_word(pci->config + PCI_STATUS, PCI_STATUS_DEVSEL_MEDIUM);
    pci_config_set_interrupt_pin(pci->config, 1);
    pci->wmask[IHPC_CFG_SLOT_ID] = 0xff;
    pci->wmask[IHPC_CFG_MISC] = IHPC_CFG_MISC_INDEX_EN;
    pci->wmask[IHPC_CFG_MISC + 1] = IHPC_CFG_MISC_FAULT_EN >> 8;
    pci->wmask[IHPC_CFG_INDEX] = 0xfc;
    /* The device ID follows a register, so a snapshot may have the other. */
    memset(pci->cmask + PCI_DEVICE_ID, 0, 2);

    memory_region_init_io(&s->mmio, OBJECT(s), &ihpc_mmio_ops, s,
                          "ia64-460gx-ihpc", IHPC_BAR_SIZE);
    pci_register_bar(pci, 0, PCI_BASE_ADDRESS_SPACE_MEMORY, &s->mmio);
}

static const VMStateDescription vmstate_ihpc = {
    .name = "ia64-460gx-ihpc",
    .version_id = 1,
    .minimum_version_id = 1,
    .post_load = ihpc_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, IA64IHPCState),
        VMSTATE_UINT8_ARRAY(regs, IA64IHPCState, IHPC_REGS),
        VMSTATE_UINT8(subsystem_written, IA64IHPCState),
        VMSTATE_END_OF_LIST()
    },
};

static void ihpc_class_init(ObjectClass *oc, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(oc);
    ResettableClass *rc = RESETTABLE_CLASS(oc);
    PCIDeviceClass *pc = PCI_DEVICE_CLASS(oc);

    pc->realize = ihpc_realize;
    pc->config_read = ihpc_config_read;
    pc->config_write = ihpc_config_write;
    pc->vendor_id = PCI_VENDOR_ID_INTEL;
    pc->device_id = 0x123f;
    pc->revision = 0x01;
    pc->class_id = PCI_CLASS_SYSTEM_PCI_HOTPLUG;
    rc->phases.hold = ihpc_reset_hold;
    rc->phases.exit = ihpc_reset_exit;
    dc->desc = "Intel 82466GX Integrated Hot-Plug Controller";
    dc->vmsd = &vmstate_ihpc;
    /* A chipset device, placed by the machine. */
    dc->user_creatable = false;
    dc->hotpluggable = false;
    set_bit(DEVICE_CATEGORY_MISC, dc->categories);
}

static const TypeInfo ihpc_info = {
    .name = TYPE_IA64_460GX_IHPC,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(IA64IHPCState),
    .class_init = ihpc_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

static void ihpc_register_types(void)
{
    type_register_static(&ihpc_info);
}

type_init(ihpc_register_types)
