/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Minimal IA-64 I/O SAPIC device model.
 * Routes 24 external interrupt pins to the CPU Local SAPIC.
 */

#include "qemu/osdep.h"
#include "hw/intc/intc.h"
#include "hw/core/qdev-properties.h"
#include "qapi/error.h"
#include "hw/ia64/ia64_iosapic.h"
#include "cpu.h"
#include "migration/vmstate.h"
#include "qemu/timer.h"
#include "system/address-spaces.h"
#include "trace.h"

#define IOSAPIC_IOREGSEL   0x00
#define IOSAPIC_IOWIN      0x10
#define IOSAPIC_EOI        0x40
/*
 * The ioa's Software Interrupt (ERS 11.3.4): a write of any value raises
 * the last redirection entry, SW_int (Table 11.1); reads return 0.
 */
#define IOSAPIC_SWINT      0x50

#define IOSAPIC_REG_ID     0x00
#define IOSAPIC_REG_VER    0x01
#define IOSAPIC_REG_ARB    0x02
#define IOSAPIC_RTE_BASE   0x10

#define RTE_VECTOR_MASK      0x00000000000000FFULL
#define RTE_DELIVERY_MODE    0x0000000000000700ULL
#define RTE_DELIVERY_STATUS  0x0000000000001000ULL
#define RTE_REMOTE_IRR       0x0000000000004000ULL
#define RTE_MASKED           0x0000000000010000ULL
#define RTE_TRIGGER_LEVEL    0x0000000000008000ULL
#define RTE_POLARITY_LOW     0x0000000000002000ULL
#define RTE_RO_BITS          (RTE_DELIVERY_STATUS | RTE_REMOTE_IRR)
/*
 * The bits each part implements; the others "cannot be written and will
 * return 0s" (460GX SSDM 2.6.3.4, Table 2-10).  The PID adds FLUSHEN (17),
 * destination mode (11) and a visible Remote IRR (14) to what the zx1 ioa
 * has (ioa ERS 11.3.5.2, Figure 11.3); the ioa keeps its level state
 * internally.  The zx1 stand-in at FEC0_0000 has the PID's layout.
 */
#define RTE_PID_BITS         0xFFFF00000003FFFFULL
#define RTE_IOA_BITS         0xFFFF00000001B7FFULL

/*
 * The PID's ID register (SSDM 2.6.3.1, Table 2-7): ID in bits 27:24, and
 * DT (bit 15) reflects the PICMODE strap, SAPIC on this board.  The ioa
 * has no register at index 0.
 */
#define IOSAPIC_ID_MASK      0x0F000000U
#define IOSAPIC_ID_DT        0x00008000U

#define IOSAPIC_DELIVERY_FIXED  0
#define IOSAPIC_DELIVERY_LOWEST 1
#define IOSAPIC_DELIVERY_PMI    2
#define IOSAPIC_DELIVERY_NMI    4
#define IOSAPIC_DELIVERY_INIT   5
#define IOSAPIC_DELIVERY_EXTINT 7

/*
 * The message for a level input still asserted at an EOI goes out like any
 * other: a memory write on the I/O bus to the bridge, then an interrupt
 * transaction on the system bus (Interrupt Architecture Guide 251350-001
 * sec 2.2.1, 2.5.2.1), while the processor runs on past its posted EOI
 * write.  The guide gives no time; 1 us is about that round trip.  Sent
 * inside the write, the vector would reach the IRR before the handler's
 * next IVR read, and an input that no handler clears (Linux 2.4 unmasks
 * PCI entries before request_irq) would hold its processor there for good.
 */
#define IOSAPIC_RESAMPLE_NS     1000

struct IA64IOSapicState {
    SysBusDevice parent_obj;
    MemoryRegion mmio;
    uint64_t rte[IA64_IOSAPIC_MAX_PINS];
    uint8_t  irq_level[IA64_IOSAPIC_MAX_PINS];
    uint64_t irq_count[IA64_IOSAPIC_MAX_PINS];
    uint32_t reg_select;
    uint32_t num_pins;
    uint32_t version;
    uint8_t face;
    uint32_t id;
    IA64IOSapicRedirect redirect;
    void *redirect_opaque;
    QEMUTimer *resample_timer;
    uint64_t resample_pins;
};

void ia64_iosapic_set_redirect(DeviceState *dev, IA64IOSapicRedirect redirect,
                               void *opaque)
{
    IA64IOSapicState *s = IA64_IOSAPIC(dev);

    s->redirect = redirect;
    s->redirect_opaque = opaque;
}

static void iosapic_update(IA64IOSapicState *s, int pin)
{
    uint64_t rte = s->rte[pin];
    unsigned delivery = (rte & RTE_DELIVERY_MODE) >> 8;
    uint8_t id = rte >> 56;
    uint8_t eid = rte >> 48;
    uint8_t vector;
    bool masked = (rte & RTE_MASKED) != 0;
    bool level_triggered = (rte & RTE_TRIGGER_LEVEL) != 0;
    CPUState *cs;

    if (masked || (level_triggered && !s->irq_level[pin])) {
        return;
    }

    switch (delivery) {
    case IOSAPIC_DELIVERY_FIXED:
    case IOSAPIC_DELIVERY_LOWEST:
        vector = rte & RTE_VECTOR_MASK;
        if (!ia64_external_interrupt_vector_valid(vector)) {
            return;
        }
        /*
         * Lowest-priority delivery is a redirection hint.  The platform
         * picks the target; one that does not redirect delivers to the
         * ID/EID programmed in the RTE.
         */
        if (delivery == IOSAPIC_DELIVERY_LOWEST && s->redirect != NULL) {
            s->redirect(s->redirect_opaque, &id, &eid);
        }
        break;
    case IOSAPIC_DELIVERY_NMI:
        vector = 2;
        break;
    case IOSAPIC_DELIVERY_EXTINT:
        vector = 0;
        break;
    case IOSAPIC_DELIVERY_INIT:
        /* An event, not a vector: nothing for the Remote IRR to track. */
        cs = ia64_cpu_by_sapic_id(id, eid);
        if (cs) {
            s->irq_count[pin]++;
            trace_ia64_iosapic_deliver(s, pin, delivery, 0, id, eid);
            ia64_cpu_raise_init(cs);
        }
        return;
    case IOSAPIC_DELIVERY_PMI:
        /* Edge only; the vector names the PMI vector (SSDM 2.6.3.4). */
        cs = ia64_cpu_by_sapic_id(id, eid);
        if (cs) {
            s->irq_count[pin]++;
            trace_ia64_iosapic_deliver(s, pin, delivery, rte & RTE_VECTOR_MASK,
                                       id, eid);
            ia64_cpu_raise_pmi(cs, rte & RTE_VECTOR_MASK);
        }
        return;
    default:
        return;
    }

    cs = ia64_cpu_by_sapic_id(id, eid);
    if (!cs) {
        return;
    }

    if (level_triggered) {
        if (rte & RTE_REMOTE_IRR) {
            return;
        }
        s->rte[pin] |= RTE_REMOTE_IRR;
    }

    s->irq_count[pin]++;
    trace_ia64_iosapic_deliver(s, pin, delivery, vector, id, eid);
    ia64_sapic_set_irq(cs, vector);
}

static void iosapic_fix_edge_remote_irr(IA64IOSapicState *s, int pin)
{
    if (!(s->rte[pin] & RTE_TRIGGER_LEVEL)) {
        s->rte[pin] &= ~RTE_REMOTE_IRR;
    }
}

static void iosapic_rte_write(IA64IOSapicState *s, int pin, uint32_t val,
                              bool high)
{
    uint64_t ro_bits = s->rte[pin] & RTE_RO_BITS;
    uint64_t implemented = s->face == IA64_IOSAPIC_FACE_IOA ? RTE_IOA_BITS
                                                         : RTE_PID_BITS;

    if (high) {
        s->rte[pin] = (s->rte[pin] & 0xFFFFFFFFULL) | ((uint64_t)val << 32);
    } else {
        s->rte[pin] = (s->rte[pin] & 0xFFFFFFFF00000000ULL) | val;
    }

    s->rte[pin] = (s->rte[pin] & implemented & ~RTE_RO_BITS) | ro_bits;
    iosapic_fix_edge_remote_irr(s, pin);
    trace_ia64_iosapic_rte_write(s, pin, s->rte[pin]);
    /*
     * A redirection-table write is not an interrupt request.  A level
     * route must be re-evaluated -- unmasking or rerouting an entry whose
     * input is asserted delivers it -- but an edge route requests service
     * only on an inactive-to-active transition of the input (460GX SSDM
     * 248704-001 sec 2.6.2, redirection table).  Windows rewrites RTEs
     * continually during PnP; delivering a vector for each rewrite of an
     * unmasked edge entry injected interrupts no device had raised.
     */
    if (s->rte[pin] & RTE_TRIGGER_LEVEL) {
        iosapic_update(s, pin);
    }
}

static void iosapic_resample(void *opaque)
{
    IA64IOSapicState *s = opaque;
    uint64_t pins = s->resample_pins;
    unsigned pin;

    s->resample_pins = 0;
    for (pin = 0; pin < s->num_pins; pin++) {
        if (pins & (1ULL << pin)) {
            iosapic_update(s, pin);
        }
    }
}

static void iosapic_eoi(IA64IOSapicState *s, uint8_t vector)
{
    uint64_t cleared = 0;
    unsigned pin;

    /*
     * An EOI write clears Remote IRR on *every* redirection entry whose
     * vector matches, not just the first: "The PID will compare this vector
     * value with the vector field of each entry in the RT.  When a match is
     * found, the RIRR bit for that entry will be cleared... If multiple
     * redirection entries assign the same vector for more than one interrupt
     * pin, each of those pins will be resampled and new interrupt messages
     * issued for those that are still asserted" (Intel 460GX Chipset System
     * Software Developer's Manual, 248704-001, sec 2.6.2.2, (x)APIC EOI
     * Register).
     *
     * Stopping at the first match strands the other entries with Remote IRR
     * set, which silences those pins permanently.
     */
    for (pin = 0; pin < IA64_IOSAPIC_MAX_PINS; pin++) {
        if ((s->rte[pin] & RTE_VECTOR_MASK) != vector ||
            !(s->rte[pin] & RTE_TRIGGER_LEVEL)) {
            continue;
        }
        if (!(s->rte[pin] & RTE_REMOTE_IRR)) {
            continue;
        }
        s->rte[pin] &= ~RTE_REMOTE_IRR;
        cleared |= 1ULL << pin;
        if (s->irq_level[pin]) {
            s->resample_pins |= 1ULL << pin;
        }
    }
    trace_ia64_iosapic_eoi(s, vector, cleared);
    if (s->resample_pins && !timer_pending(s->resample_timer)) {
        timer_mod(s->resample_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                                     IOSAPIC_RESAMPLE_NS);
    }
}

static void iosapic_irq_handler(void *opaque, int pin, int level)
{
    IA64IOSapicState *s = opaque;

    if (pin < 0 || pin >= (int)s->num_pins) {
        return;
    }

    /*
     * Deliver level routes while the input is asserted, edge routes only
     * on the 0->1 transition: a redundant assert of an already-high line
     * is not a new edge.
     */
    bool old_level = s->irq_level[pin] != 0;

    level = level != 0;
    if (level != old_level) {
        trace_ia64_iosapic_input(s, pin, level);
    }
    s->irq_level[pin] = (uint8_t)level;
    if (level &&
        ((s->rte[pin] & RTE_TRIGGER_LEVEL) != 0 || !old_level)) {
        iosapic_update(s, pin);
    }
}

/*
 * PID Delivery Status (SSDM Table 2-10): for a level entry the input at its
 * active level; an edge is sent as it is detected, and a masked input
 * latches nothing.  The ioa's "send pending" is never visible either.
 */
static uint64_t iosapic_rte_read(IA64IOSapicState *s, int pin)
{
    uint64_t rte = s->rte[pin];

    switch (s->face) {
    case IA64_IOSAPIC_FACE_IOA:
        return rte & ~RTE_REMOTE_IRR;
    case IA64_IOSAPIC_FACE_PID:
        if ((rte & RTE_TRIGGER_LEVEL) && s->irq_level[pin]) {
            rte |= RTE_DELIVERY_STATUS;
        }
        return rte;
    default:
        return rte;
    }
}

static uint64_t iosapic_read(void *opaque, hwaddr addr, unsigned size)
{
    IA64IOSapicState *s = opaque;
    uint32_t result = 0;
    uint32_t index;

    switch (addr) {
    case IOSAPIC_IOREGSEL:
        result = s->reg_select;
        break;
    case IOSAPIC_IOWIN:
        index = s->reg_select;
        if (index == IOSAPIC_REG_ID) {
            result = s->face == IA64_IOSAPIC_FACE_PID ? s->id | IOSAPIC_ID_DT
                                                      : 0;
        } else if (index == IOSAPIC_REG_VER) {
            result = ((s->num_pins - 1) << 16) | s->version;
        } else if (index == IOSAPIC_REG_ARB) {
            /*
             * "Loaded whenever the PID's (x)APIC ID register is loaded" (SSDM
             * 2.6.3.3); it rotates only on an APIC bus.
             */
            result = s->face == IA64_IOSAPIC_FACE_PID ? s->id : 0;
        } else if (index >= IOSAPIC_RTE_BASE &&
                   index < IOSAPIC_RTE_BASE + s->num_pins * 2) {
            int pin = (index - IOSAPIC_RTE_BASE) / 2;
            uint64_t rte = iosapic_rte_read(s, pin);

            if ((index - IOSAPIC_RTE_BASE) & 1) {
                result = (uint32_t)(rte >> 32);
            } else {
                result = (uint32_t)rte;
            }
        }
        break;
    case IOSAPIC_EOI:
        break;
    default:
        break;
    }
    return result;
}

static void iosapic_write(void *opaque, hwaddr addr, uint64_t val, unsigned size)
{
    IA64IOSapicState *s = opaque;
    uint32_t index;

    switch (addr) {
    case IOSAPIC_IOREGSEL:
        /* The PID implements bits 7:0 (SSDM Table 2-3). */
        s->reg_select = s->face == IA64_IOSAPIC_FACE_PID ? (uint8_t)val
                                                         : (uint32_t)val;
        break;
    case IOSAPIC_IOWIN:
        index = s->reg_select;
        if (index == IOSAPIC_REG_ID) {
            if (s->face == IA64_IOSAPIC_FACE_PID) {
                s->id = (uint32_t)val & IOSAPIC_ID_MASK;
            }
            break;
        } else if (index >= IOSAPIC_RTE_BASE &&
                   index < IOSAPIC_RTE_BASE + s->num_pins * 2) {
            int pin = (index - IOSAPIC_RTE_BASE) / 2;
            iosapic_rte_write(s, pin, (uint32_t)val,
                              (index - IOSAPIC_RTE_BASE) & 1);
        }
        break;
    case IOSAPIC_EOI:
        iosapic_eoi(s, (uint8_t)val);
        break;
    case IOSAPIC_SWINT:
        if (s->face == IA64_IOSAPIC_FACE_IOA) {
            iosapic_irq_handler(s, s->num_pins - 1, 1);
            iosapic_irq_handler(s, s->num_pins - 1, 0);
        }
        break;
    default:
        break;
    }
}

static const MemoryRegionOps iosapic_ops = {
    .read = iosapic_read,
    .write = iosapic_write,
    .endianness = DEVICE_NATIVE_ENDIAN,
    .impl = {
        .min_access_size = 4,
        .max_access_size = 4,
    },
};

static const Property iosapic_properties[] = {
    DEFINE_PROP_UINT32("num-pins", IA64IOSapicState, num_pins,
                       IA64_IOSAPIC_NUM_PINS),
    DEFINE_PROP_UINT32("version", IA64IOSapicState, version,
                       IA64_IOSAPIC_VERSION),
    DEFINE_PROP_UINT8("face", IA64IOSapicState, face,
                      IA64_IOSAPIC_FACE_STANDIN),
};

static void iosapic_realize(DeviceState *dev, Error **errp)
{
    IA64IOSapicState *s = IA64_IOSAPIC(dev);

    if (s->num_pins == 0 || s->num_pins > IA64_IOSAPIC_MAX_PINS) {
        error_setg(errp, "num-pins must be between 1 and %d",
                   IA64_IOSAPIC_MAX_PINS);
        return;
    }
    qdev_init_gpio_in(dev, iosapic_irq_handler, s->num_pins);
    memory_region_init_io(&s->mmio, OBJECT(dev), &iosapic_ops, s,
                          "iosapic", 0x2000);
    sysbus_init_mmio(SYS_BUS_DEVICE(dev), &s->mmio);
    s->resample_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, iosapic_resample, s);
}

static void iosapic_reset(DeviceState *dev)
{
    IA64IOSapicState *s = IA64_IOSAPIC(dev);
    int i;

    memset(s->rte, 0, sizeof(s->rte));
    memset(s->irq_level, 0, sizeof(s->irq_level));
    memset(s->irq_count, 0, sizeof(s->irq_count));
    for (i = 0; i < IA64_IOSAPIC_MAX_PINS; i++) {
        s->rte[i] = RTE_MASKED;
    }
    s->reg_select = 0;
    s->id = 0;
    s->resample_pins = 0;
    timer_del(s->resample_timer);
}

static int iosapic_post_load(void *opaque, int version_id)
{
    IA64IOSapicState *s = opaque;
    unsigned int pin;

    /*
     * Edge inputs are historical events and must not be replayed merely
     * because their input wire was high at the snapshot boundary.  An
     * asserted level input, however, must be re-evaluated if it did not
     * already have Remote IRR set; that also sends a resample that an
     * EOI before the snapshot left pending.
     */
    for (pin = 0; pin < s->num_pins; pin++) {
        if (s->rte[pin] & RTE_TRIGGER_LEVEL) {
            iosapic_update(s, pin);
        }
    }
    return 0;
}

static const VMStateDescription vmstate_ia64_iosapic = {
    .name = "ia64-iosapic",
    .version_id = 3,
    .minimum_version_id = 2,
    .post_load = iosapic_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT64_ARRAY(rte, IA64IOSapicState,
                             IA64_IOSAPIC_MAX_PINS),
        VMSTATE_UINT8_ARRAY(irq_level, IA64IOSapicState,
                            IA64_IOSAPIC_MAX_PINS),
        VMSTATE_UINT32(reg_select, IA64IOSapicState),
        VMSTATE_UINT32_V(id, IA64IOSapicState, 3),
        VMSTATE_END_OF_LIST()
    }
};

/* "info irq" / "info pic": deliveries per input, and each input's state. */
static bool iosapic_get_statistics(InterruptStatsProvider *obj,
                                   uint64_t **irq_counts, unsigned int *nb_irqs)
{
    IA64IOSapicState *s = IA64_IOSAPIC(obj);

    *irq_counts = s->irq_count;
    *nb_irqs = s->num_pins;
    return true;
}

static void iosapic_print_info(InterruptStatsProvider *obj, GString *buf)
{
    IA64IOSapicState *s = IA64_IOSAPIC(obj);
    unsigned pin;

    g_string_append_printf(buf, "iosapic: %u inputs\n", s->num_pins);
    for (pin = 0; pin < s->num_pins; pin++) {
        uint64_t rte = s->rte[pin];

        if (!(rte & RTE_MASKED) || s->irq_level[pin] || s->irq_count[pin]) {
            g_string_append_printf(buf,
                                   "  in %2u: vec=0x%02x dm=%u dest=%02x.%02x "
                                   "%s%s%s%s level=%u count=%" PRIu64 "\n",
                                   pin, (unsigned)(rte & RTE_VECTOR_MASK),
                                   (unsigned)((rte & RTE_DELIVERY_MODE) >> 8),
                                   (unsigned)(rte >> 56),
                                   (unsigned)((rte >> 48) & 0xff),
                                   (rte & RTE_MASKED) ? "masked " : "",
                                   (rte & RTE_TRIGGER_LEVEL) ? "lvl " : "edge ",
                                   (rte & RTE_POLARITY_LOW) ? "lo " : "hi ",
                                   (rte & RTE_REMOTE_IRR) ? "rirr " : "",
                                   s->irq_level[pin], s->irq_count[pin]);
        }
    }
}

static void iosapic_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    InterruptStatsProviderClass *ic = INTERRUPT_STATS_PROVIDER_CLASS(klass);

    ic->get_statistics = iosapic_get_statistics;
    ic->print_info = iosapic_print_info;

    dc->realize = iosapic_realize;
    device_class_set_legacy_reset(dc, iosapic_reset);
    dc->vmsd = &vmstate_ia64_iosapic;
    device_class_set_props(dc, iosapic_properties);
}

static const TypeInfo iosapic_info = {
    .name          = TYPE_IA64_IOSAPIC,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(IA64IOSapicState),
    .class_init    = iosapic_class_init,
    .interfaces    = (const InterfaceInfo[]) {
        { TYPE_INTERRUPT_STATS_PROVIDER },
        { }
    },
};

static void iosapic_register_types(void)
{
    type_register_static(&iosapic_info);
}
type_init(iosapic_register_types);
