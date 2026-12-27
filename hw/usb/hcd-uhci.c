/*
 * USB UHCI controller emulation
 *
 * Copyright (c) 2005 Fabrice Bellard
 *
 * Copyright (c) 2008 Max Krasnyansky
 *     Magor rewrite of the UHCI data structures parser and frame processor
 *     Support for fully async operation and multiple outstanding transactions
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "qemu/osdep.h"
#include "hw/usb/usb.h"
#include "hw/usb/uhci-regs.h"
#include "migration/vmstate.h"
#include "hw/pci/pci.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-properties.h"
#include "qapi/error.h"
#include "qemu/timer.h"
#include "qemu/iov.h"
#include "qemu/log.h"
#include "system/dma.h"
#include "trace.h"
#include "qemu/main-loop.h"
#include "qemu/module.h"
#include "qom/object.h"
#include "hw/southbridge/intel_82468gx.h"
#include "hcd-uhci.h"

/* SOF cycle time: 11936 clocks of 12 MHz plus SOFMOD (UHCI 1.1, 2.1.6). */
#define SOF_CYCLE_BASE   11936
#define SOF_CLOCK_MHZ    12

#define FRAME_MAX_LOOPS  256

/* Must be large enough to handle 10 frame delay for initial isoc requests */
#define QH_VALID         32

#define MAX_FRAMES_PER_TICK    (QH_VALID / 2)

enum {
    TD_RESULT_STOP_FRAME = 10,
    TD_RESULT_COMPLETE,
    TD_RESULT_NEXT_QH,
    TD_RESULT_ASYNC_START,
    TD_RESULT_ASYNC_CONT,
};

/* Causes in pending_int_mask; the first two are also status2's. */
#define UHCI_PENDING_IOC       BIT(0)
#define UHCI_PENDING_SPD       BIT(1)
#define UHCI_PENDING_ERR       BIT(2)

/* Legacy Support of the 82468GX IFB (460GX SSDM 13.2.16). */
#define IFB_UHCI_LEGSUP        0xc0
#define IFB_UHCI_USBSMIEN      BIT(4)
#define IFB_UHCI_USBIRQS       BIT(12)
#define IFB_UHCI_USBPIRQDEN    BIT(13)

typedef struct UHCIAsync UHCIAsync;

struct UHCIPCIDeviceClass {
    PCIDeviceClass parent_class;
    UHCIInfo       info;
};

/*
 * Pending async transaction.
 * 'packet' must be the first field because completion
 * handler does "(UHCIAsync *) pkt" cast.
 */

struct UHCIAsync {
    USBPacket packet;
    uint8_t   static_buf[64]; /* 64 bytes is enough, except for isoc packets */
    uint8_t   *buf;
    UHCIQueue *queue;
    QTAILQ_ENTRY(UHCIAsync) next;
    uint32_t  td_addr;
    uint8_t   done;
};

struct UHCIQueue {
    uint32_t  qh_addr;
    uint32_t  token;
    UHCIState *uhci;
    USBEndpoint *ep;
    QTAILQ_ENTRY(UHCIQueue) next;
    QTAILQ_HEAD(, UHCIAsync) asyncs;
    int8_t    valid;
};

typedef struct UHCI_TD {
    uint32_t link;
    uint32_t ctrl; /* see TD_CTRL_xxx */
    uint32_t token;
    uint32_t buffer;
} UHCI_TD;

typedef struct UHCI_QH {
    uint32_t link;
    uint32_t el_link;
} UHCI_QH;

static void uhci_async_cancel(UHCIAsync *async);
static void uhci_queue_fill(UHCIQueue *q, UHCI_TD *td);
static void uhci_resume(UHCIState *s);
static void uhci_process_frame(UHCIState *s);

static inline int32_t uhci_queue_token(UHCI_TD *td)
{
    if ((td->token & (0xf << 15)) == 0) {
        /* ctrl ep, cover ep and dev, not pid! */
        return td->token & 0x7ff00;
    } else {
        /* covers ep, dev, pid -> identifies the endpoint */
        return td->token & 0x7ffff;
    }
}

static UHCIQueue *uhci_queue_new(UHCIState *s, uint32_t qh_addr, UHCI_TD *td,
                                 USBEndpoint *ep)
{
    UHCIQueue *queue;

    queue = g_new0(UHCIQueue, 1);
    queue->uhci = s;
    queue->qh_addr = qh_addr;
    queue->token = uhci_queue_token(td);
    queue->ep = ep;
    QTAILQ_INIT(&queue->asyncs);
    QTAILQ_INSERT_HEAD(&s->queues, queue, next);
    queue->valid = QH_VALID;
    trace_usb_uhci_queue_add(queue->token);
    return queue;
}

static void uhci_queue_free(UHCIQueue *queue, const char *reason)
{
    UHCIState *s = queue->uhci;
    UHCIAsync *async;

    while (!QTAILQ_EMPTY(&queue->asyncs)) {
        async = QTAILQ_FIRST(&queue->asyncs);
        uhci_async_cancel(async);
    }
    usb_device_ep_stopped(queue->ep->dev, queue->ep);

    trace_usb_uhci_queue_del(queue->token, reason);
    QTAILQ_REMOVE(&s->queues, queue, next);
    g_free(queue);
}

static UHCIQueue *uhci_queue_find(UHCIState *s, UHCI_TD *td)
{
    uint32_t token = uhci_queue_token(td);
    UHCIQueue *queue;

    QTAILQ_FOREACH(queue, &s->queues, next) {
        if (queue->token == token) {
            return queue;
        }
    }
    return NULL;
}

static bool uhci_queue_verify(UHCIQueue *queue, uint32_t qh_addr, UHCI_TD *td,
                              uint32_t td_addr, bool queuing)
{
    UHCIAsync *first = QTAILQ_FIRST(&queue->asyncs);
    uint32_t queue_token_addr = (queue->token >> 8) & 0x7f;

    return queue->qh_addr == qh_addr &&
           queue->token == uhci_queue_token(td) &&
           queue_token_addr == queue->ep->dev->addr &&
           (queuing || !(td->ctrl & TD_CTRL_ACTIVE) || first == NULL ||
            first->td_addr == td_addr);
}

static UHCIAsync *uhci_async_alloc(UHCIQueue *queue, uint32_t td_addr)
{
    UHCIAsync *async = g_new0(UHCIAsync, 1);

    async->queue = queue;
    async->td_addr = td_addr;
    usb_packet_init(&async->packet);
    trace_usb_uhci_packet_add(async->queue->token, async->td_addr);

    return async;
}

static void uhci_async_free(UHCIAsync *async)
{
    trace_usb_uhci_packet_del(async->queue->token, async->td_addr);
    usb_packet_cleanup(&async->packet);
    if (async->buf != async->static_buf) {
        g_free(async->buf);
    }
    g_free(async);
}

static void uhci_async_link(UHCIAsync *async)
{
    UHCIQueue *queue = async->queue;
    QTAILQ_INSERT_TAIL(&queue->asyncs, async, next);
    trace_usb_uhci_packet_link_async(async->queue->token, async->td_addr);
}

static void uhci_async_unlink(UHCIAsync *async)
{
    UHCIQueue *queue = async->queue;
    QTAILQ_REMOVE(&queue->asyncs, async, next);
    trace_usb_uhci_packet_unlink_async(async->queue->token, async->td_addr);
}

static void uhci_async_cancel(UHCIAsync *async)
{
    uhci_async_unlink(async);
    trace_usb_uhci_packet_cancel(async->queue->token, async->td_addr,
                                 async->done);
    if (!async->done) {
        usb_cancel_packet(&async->packet);
    }
    uhci_async_free(async);
}

/*
 * Mark all outstanding async packets as invalid.
 * This is used for canceling them when TDs are removed by the HCD.
 */
static void uhci_async_validate_begin(UHCIState *s)
{
    UHCIQueue *queue;

    QTAILQ_FOREACH(queue, &s->queues, next) {
        queue->valid--;
    }
}

/*
 * Cancel async packets that are no longer valid
 */
static void uhci_async_validate_end(UHCIState *s)
{
    UHCIQueue *queue, *n;

    QTAILQ_FOREACH_SAFE(queue, &s->queues, next, n) {
        if (!queue->valid) {
            uhci_queue_free(queue, "validate-end");
        }
    }
}

static void uhci_async_cancel_device(UHCIState *s, USBDevice *dev)
{
    UHCIQueue *queue, *n;

    QTAILQ_FOREACH_SAFE(queue, &s->queues, next, n) {
        if (queue->ep->dev == dev) {
            uhci_queue_free(queue, "cancel-device");
        }
    }
}

/* Everything that is below a root port, a hub's devices too. */
static void uhci_async_cancel_port(UHCIState *s, UHCIPort *port)
{
    UHCIQueue *queue, *n;

    QTAILQ_FOREACH_SAFE(queue, &s->queues, next, n) {
        USBDevice *dev = queue->ep->dev;

        if (usb_find_device(&port->port, dev->addr) == dev) {
            uhci_queue_free(queue, "cancel-port");
        }
    }
}

static void uhci_async_cancel_all(UHCIState *s)
{
    UHCIQueue *queue, *nq;

    QTAILQ_FOREACH_SAFE(queue, &s->queues, next, nq) {
        uhci_queue_free(queue, "cancel-all");
    }
}

static UHCIAsync *uhci_async_find_td(UHCIState *s, uint32_t td_addr)
{
    UHCIQueue *queue;
    UHCIAsync *async;

    QTAILQ_FOREACH(queue, &s->queues, next) {
        QTAILQ_FOREACH(async, &queue->asyncs, next) {
            if (async->td_addr == td_addr) {
                return async;
            }
        }
    }
    return NULL;
}

static bool uhci_is_ifb(UHCIState *s)
{
    return pci_get_word(s->dev.config + PCI_DEVICE_ID) ==
           INTEL_82468GX_IFB_USB_DEVICE_ID;
}

static bool uhci_halted(UHCIState *s)
{
    return s->status & UHCI_STS_HCHALTED;
}

/* Enabled and not suspended: the only state that passes transactions. */
static bool uhci_port_active(UHCIPort *port)
{
    return (port->ctrl & (UHCI_PORT_EN | UHCI_PORT_SUSPEND)) == UHCI_PORT_EN;
}

static void uhci_update_irq(UHCIState *s)
{
    int level = 0;
    if (((s->status2 & UHCI_PENDING_IOC) && (s->intr & UHCI_INTR_IOC)) ||
        ((s->status2 & UHCI_PENDING_SPD) && (s->intr & UHCI_INTR_SPD)) ||
        ((s->status & UHCI_STS_USBERR) && (s->intr & UHCI_INTR_ERR)) ||
        ((s->status & UHCI_STS_RD) && (s->intr & UHCI_INTR_RESUME)) ||
        (s->status & UHCI_STS_HSERR) ||
        (s->status & UHCI_STS_HCPERR)) {
        level = 1;
    }
    if (uhci_is_ifb(s)) {
        uint8_t *legsup = s->dev.config + IFB_UHCI_LEGSUP;

        pci_set_word(legsup, (pci_get_word(legsup) & ~IFB_UHCI_USBIRQS) |
                             (level ? IFB_UHCI_USBIRQS : 0));
        qemu_set_irq(s->smi, level &&
                             (pci_get_word(legsup) & IFB_UHCI_USBSMIEN));
        level = level && (pci_get_word(legsup) & IFB_UHCI_USBPIRQDEN);
    }
    qemu_set_irq(s->irq, level);
}

static int64_t uhci_frame_ns(UHCIState *s)
{
    return (SOF_CYCLE_BASE + s->sof_timing) * 1000LL / SOF_CLOCK_MHZ;
}

/* The transactions of a frame interrupt at its end (UHCI 1.1, 4). */
static void uhci_frame_interrupts(UHCIState *s)
{
    if (!s->pending_int_mask) {
        return;
    }
    if (s->pending_int_mask & (UHCI_PENDING_IOC | UHCI_PENDING_SPD)) {
        s->status2 |= s->pending_int_mask &
                      (UHCI_PENDING_IOC | UHCI_PENDING_SPD);
        s->status |= UHCI_STS_USBINT;
    }
    if (s->pending_int_mask & UHCI_PENDING_ERR) {
        s->status |= UHCI_STS_USBERR;
    }
    s->pending_int_mask = 0;
    uhci_update_irq(s);
}

static void uhci_start(UHCIState *s)
{
    trace_usb_uhci_schedule_start();
    s->expire_time = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) + uhci_frame_ns(s);
    timer_mod(s->frame_timer, s->expire_time);
    s->status &= ~UHCI_STS_HCHALTED;
}

/*
 * RS = 0 ends the schedule after the current transaction (UHCI 1.1, 2.1.1).
 * What a device has already completed goes to memory; no transfer may reach
 * memory once HCHalted is set.
 */
static void uhci_stop(UHCIState *s)
{
    trace_usb_uhci_schedule_stop();
    s->cmd &= ~UHCI_CMD_RS;
    timer_del(s->frame_timer);
    qemu_bh_cancel(s->bh);
    if (!QTAILQ_EMPTY(&s->queues)) {
        s->completions_only = true;
        uhci_process_frame(s);
    }
    uhci_async_cancel_all(s);
    s->status |= UHCI_STS_HCHALTED;
    uhci_frame_interrupts(s);
}

/*
 * Process error (an invalid TD) and system error (a failed bus cycle): the
 * controller halts and interrupts at once (UHCI 1.1, 4.2.2 and 4.2.3).  The
 * caller is inside the schedule, so uhci_process_frame drops the packets.
 */
static void uhci_fatal_error(UHCIState *s, uint16_t status)
{
    trace_usb_uhci_fatal_error(status);
    s->cmd &= ~UHCI_CMD_RS;
    s->status |= status | UHCI_STS_HCHALTED;
    timer_del(s->frame_timer);
    uhci_update_irq(s);
}

/* A cycle that no target claims ends with a master abort. */
static bool uhci_dma_ok(UHCIState *s, MemTxResult result)
{
    if (result == MEMTX_OK) {
        return true;
    }
    pci_word_test_and_set_mask(s->dev.config + PCI_STATUS,
                               PCI_STATUS_REC_MASTER_ABORT);
    uhci_fatal_error(s, UHCI_STS_HSERR);
    return false;
}

static void uhci_port_connect(UHCIPort *port)
{
    port->ctrl |= UHCI_PORT_CCS | UHCI_PORT_CSC;
    if (port->port.dev->speed == USB_SPEED_LOW) {
        port->ctrl |= UHCI_PORT_LSDA;
    } else {
        port->ctrl &= ~UHCI_PORT_LSDA;
    }
}

static void uhci_port_disconnect(UHCIPort *port)
{
    if (port->ctrl & UHCI_PORT_CCS) {
        port->ctrl &= ~(UHCI_PORT_CCS | UHCI_PORT_LSDA);
        port->ctrl |= UHCI_PORT_CSC;
    }
    if (port->ctrl & UHCI_PORT_EN) {
        port->ctrl &= ~UHCI_PORT_EN;
        port->ctrl |= UHCI_PORT_ENC;
    }
}

/* The ports see their devices when the reset of the controller ends. */
static void uhci_ports_connect(UHCIState *s)
{
    int i;

    for (i = 0; i < UHCI_PORTS; i++) {
        UHCIPort *port = &s->ports[i];

        if (port->port.dev && port->port.dev->attached) {
            uhci_port_connect(port);
        }
    }
}

/* What the chip reset, GRESET and HCRESET have in common. */
static void uhci_reset_logic(UHCIState *s)
{
    trace_usb_uhci_reset();

    s->cmd = 0;
    s->status = UHCI_STS_HCHALTED;
    s->status2 = 0;
    s->intr = 0;
    s->frnum = 0;
    s->fl_base_addr = 0;
    s->sof_timing = UHCI_SOF_DEFAULT;
    s->pending_int_mask = 0;

    uhci_async_cancel_all(s);
    qemu_bh_cancel(s->bh);
    timer_del(s->frame_timer);
    uhci_update_irq(s);
}

/*
 * GRESET and HCRESET reset the controller's logic, not its PCI function:
 * software polls HCRESET and clears GRESET, both through the I/O space that
 * PCICMD keeps decoded (460GX SSDM 13.3.1).
 *
 * GRESET drives the reset on USB until software clears it, with the ports in
 * their power-on state.
 */
static void uhci_global_reset(UHCIState *s)
{
    int i;

    uhci_reset_logic(s);
    for (i = 0; i < UHCI_PORTS; i++) {
        s->ports[i].ctrl = UHCI_PORT_RSVD1;
        usb_device_reset(s->ports[i].port.dev);
    }
    s->cmd = UHCI_CMD_GRESET;
}

/*
 * HCRESET changes only PORTSC bits 8 and 3:0, through a virtual disconnect
 * and a new connect.  The device on the port gets no reset signal.
 */
static void uhci_hc_reset(UHCIState *s)
{
    int i;

    uhci_reset_logic(s);
    for (i = 0; i < UHCI_PORTS; i++) {
        uhci_port_disconnect(&s->ports[i]);
    }
    uhci_ports_connect(s);
}

static void uhci_reset(DeviceState *dev)
{
    UHCIState *s = UHCI(PCI_DEVICE(dev));
    uint8_t *pci_conf = s->dev.config;
    int i;

    pci_conf[0x6a] = uhci_is_ifb(s) ? 0x00 : 0x01;
    pci_conf[0x6b] = 0x00;
    if (uhci_is_ifb(s)) {
        pci_set_word(pci_conf + PCI_COMMAND, 0);
        pci_set_word(pci_conf + PCI_STATUS, 0x0280);
        pci_conf[PCI_LATENCY_TIMER] = 0;
        pci_conf[USB_SBRN] = USB_RELEASE_1;
        pci_set_word(pci_conf + IFB_UHCI_LEGSUP, IFB_UHCI_USBPIRQDEN);
        pci_conf[0xc4] = 0;
    }
    uhci_reset_logic(s);
    for (i = 0; i < UHCI_PORTS; i++) {
        UHCIPort *port = &s->ports[i];

        port->ctrl = UHCI_PORT_RSVD1;
        if (port->port.dev && port->port.dev->attached) {
            usb_port_reset(&port->port);
        }
    }
}

static const VMStateDescription vmstate_uhci_port = {
    .name = "uhci port",
    .version_id = 1,
    .minimum_version_id = 1,
    .fields = (const VMStateField[]) {
        VMSTATE_UINT16(ctrl, UHCIPort),
        VMSTATE_END_OF_LIST()
    }
};

static int uhci_post_load(void *opaque, int version_id)
{
    UHCIState *s = opaque;

    /* Reserved bits that an older version kept. */
    s->intr &= UHCI_INTR_MASK;
    s->sof_timing &= UHCI_SOF_MASK;
    if (version_id < 2) {
        s->expire_time = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                         uhci_frame_ns(s);
    }
    return 0;
}

static const VMStateDescription vmstate_uhci = {
    .name = "uhci",
    .version_id = 3,
    .minimum_version_id = 1,
    .post_load = uhci_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(dev, UHCIState),
        VMSTATE_UINT8_EQUAL(num_ports_vmstate, UHCIState),
        VMSTATE_STRUCT_ARRAY(ports, UHCIState, UHCI_PORTS, 1,
                             vmstate_uhci_port, UHCIPort),
        VMSTATE_UINT16(cmd, UHCIState),
        VMSTATE_UINT16(status, UHCIState),
        VMSTATE_UINT16(intr, UHCIState),
        VMSTATE_UINT16(frnum, UHCIState),
        VMSTATE_UINT32(fl_base_addr, UHCIState),
        VMSTATE_UINT8(sof_timing, UHCIState),
        VMSTATE_UINT8(status2, UHCIState),
        VMSTATE_TIMER_PTR(frame_timer, UHCIState),
        VMSTATE_INT64_V(expire_time, UHCIState, 2),
        VMSTATE_UINT32_V(pending_int_mask, UHCIState, 3),
        VMSTATE_END_OF_LIST()
    }
};

static void uhci_cmd_write(UHCIState *s, uint16_t val)
{
    uint16_t old = s->cmd;

    val &= uhci_is_ifb(s) ? UHCI_CMD_MASK | UHCI_CMD_LOOPBACK : UHCI_CMD_MASK;

    if (val & UHCI_CMD_GRESET) {
        if (!(old & UHCI_CMD_GRESET)) {
            uhci_global_reset(s);
        }
        return;
    }
    if (old & UHCI_CMD_GRESET) {
        uhci_ports_connect(s);
    }
    if (val & UHCI_CMD_HCRESET) {
        uhci_hc_reset(s);
        return;
    }

    if ((old & UHCI_CMD_RS) && !(val & UHCI_CMD_RS)) {
        uhci_stop(s);
    }
    s->cmd = val;
    if ((val & UHCI_CMD_RS) && !(old & UHCI_CMD_RS)) {
        uhci_start(s);
    } else if (!(val & UHCI_CMD_RS)) {
        s->status |= UHCI_STS_HCHALTED;
    }
    if ((val & UHCI_CMD_EGSM) &&
        ((s->ports[0].ctrl | s->ports[1].ctrl) & UHCI_PORT_RD)) {
        uhci_resume(s);
    }
}

static void uhci_portsc_write(UHCIState *s, UHCIPort *port, uint16_t val)
{
    uint16_t old = port->ctrl;
    uint16_t new = (old & UHCI_PORT_READ_ONLY) | (val & ~UHCI_PORT_READ_ONLY);

    new &= ~(val & UHCI_PORT_WRITE_CLEAR);

    /* A port in reset is disabled, and so is a port without a device. */
    if (!(new & UHCI_PORT_CCS) || (new & UHCI_PORT_RESET)) {
        new &= ~UHCI_PORT_EN;
    }
    /* A disabled port drives no resume (UHCI 1.1, 2.1.7.1). */
    if (!(new & UHCI_PORT_EN) && !(old & UHCI_PORT_RD)) {
        new &= ~UHCI_PORT_RD;
    }

    /* The port passes nothing downstream from here on. */
    if (uhci_port_active(port) &&
        (new & (UHCI_PORT_EN | UHCI_PORT_SUSPEND)) != UHCI_PORT_EN) {
        uhci_async_cancel_port(s, port);
    }
    port->ctrl = new;
    if (new & ~old & UHCI_PORT_RESET) {
        usb_device_reset(port->port.dev);
    }
    if (new & ~old & UHCI_PORT_RD) {
        uhci_resume(s);
    }
}

static void uhci_port_write(void *opaque, hwaddr addr,
                            uint64_t val, unsigned size)
{
    UHCIState *s = opaque;
    unsigned shift = (addr & 1) * 8;
    uint32_t lanes = MAKE_64BIT_MASK(shift, size * 8);

    trace_usb_uhci_mmio_writew(addr, val);

    val <<= shift;
    addr &= ~1;
    switch (addr) {
    case UHCI_USBCMD:
    case UHCI_USBFRNUM:
    case UHCI_USBPORTSC1 ... UHCI_USBPORTSC4:
        if (size == 1) {
            qemu_log_mask(LOG_GUEST_ERROR,
                          "uhci: byte write to word register 0x%02x\n",
                          (unsigned)addr);
            return;
        }
        break;
    }

    switch (addr) {
    case UHCI_USBCMD:
        uhci_cmd_write(s, val);
        break;
    case UHCI_USBSTS:
        s->status &= ~val;
        /*
         * XXX: the chip spec is not coherent, so we add a hidden
         * register to distinguish between IOC and SPD
         */
        if (val & UHCI_STS_USBINT) {
            s->status2 = 0;
        }
        uhci_update_irq(s);
        break;
    case UHCI_USBINTR:
        s->intr = ((s->intr & ~lanes) | val) & UHCI_INTR_MASK;
        uhci_update_irq(s);
        break;
    case UHCI_USBFRNUM:
        if (!(s->cmd & UHCI_CMD_RS)) {
            s->frnum = val & 0x7ff;
        }
        break;
    case UHCI_USBFLBASEADD:
        s->fl_base_addr = ((s->fl_base_addr & ~lanes) | val) & ~0xfff;
        break;
    case UHCI_USBFLBASEADD + 2:
        s->fl_base_addr = (s->fl_base_addr & ~(lanes << 16)) |
                          ((uint32_t)val << 16);
        break;
    case UHCI_USBSOF:
        if (lanes & 0xff) {
            s->sof_timing = val & UHCI_SOF_MASK;
        }
        break;
    case UHCI_USBPORTSC1 ... UHCI_USBPORTSC4:
        {
            int n = (addr >> 1) & 7;

            if (n < UHCI_PORTS) {
                uhci_portsc_write(s, &s->ports[n], val);
            }
        }
        break;
    }
}

/* D+ is bit 4 and D- bit 5; the idle state J is the device's pull-up. */
static uint16_t uhci_line_status(UHCIState *s, UHCIPort *port)
{
    bool low = port->ctrl & UHCI_PORT_LSDA;
    bool k_state = (port->ctrl & UHCI_PORT_RD) ||
                   ((s->cmd & UHCI_CMD_FGR) && (port->ctrl & UHCI_PORT_EN));

    if (!(port->ctrl & UHCI_PORT_CCS) || (port->ctrl & UHCI_PORT_RESET)) {
        return 0;
    }
    return low == k_state ? UHCI_PORT_DPLUS : UHCI_PORT_DMINUS;
}

static uint64_t uhci_port_read(void *opaque, hwaddr addr, unsigned size)
{
    UHCIState *s = opaque;
    uint32_t val;

    switch (addr & ~1) {
    case UHCI_USBCMD:
        val = s->cmd;
        break;
    case UHCI_USBSTS:
        val = s->status;
        break;
    case UHCI_USBINTR:
        val = s->intr;
        break;
    case UHCI_USBFRNUM:
        val = s->frnum;
        break;
    case UHCI_USBFLBASEADD:
        val = s->fl_base_addr & 0xffff;
        break;
    case UHCI_USBFLBASEADD + 2:
        val = (s->fl_base_addr >> 16) & 0xffff;
        break;
    case UHCI_USBSOF:
        val = s->sof_timing;
        break;
    case UHCI_USBPORTSC1 ... UHCI_USBPORTSC4:
        {
            int n = (addr >> 1) & 7;

            if (n >= UHCI_PORTS) {
                goto read_default;
            }
            val = s->ports[n].ctrl | uhci_line_status(s, &s->ports[n]);
        }
        break;
    default:
    read_default:
        val = 0xff7f; /* disabled port */
        break;
    }
    if (addr & 1) {
        val >>= 8;
    }
    if (size == 1) {
        val &= 0xff;
    }

    trace_usb_uhci_mmio_readw(addr, val);

    return val;
}

/* signal resume if controller suspended */
static void uhci_resume(UHCIState *s)
{
    if (s->cmd & UHCI_CMD_EGSM) {
        s->cmd |= UHCI_CMD_FGR;
        s->status |= UHCI_STS_RD;
        uhci_update_irq(s);
    }
}

static void uhci_attach(USBPort *port1)
{
    UHCIState *s = port1->opaque;

    if (s->cmd & UHCI_CMD_GRESET) {
        return;
    }
    uhci_port_connect(&s->ports[port1->index]);
    uhci_resume(s);
}

static void uhci_detach(USBPort *port1)
{
    UHCIState *s = port1->opaque;

    uhci_async_cancel_device(s, port1->dev);
    uhci_port_disconnect(&s->ports[port1->index]);
    uhci_resume(s);
}

static void uhci_child_detach(USBPort *port1, USBDevice *child)
{
    UHCIState *s = port1->opaque;

    uhci_async_cancel_device(s, child);
}

/*
 * A K-state from the device (UHCI 1.1, tables 5 and 6): a suspended port
 * shows it in PORTSC, and in global suspend an enabled port, suspended or
 * not, resumes the bus.  A disabled port has no effect.
 */
static void uhci_wakeup(USBPort *port1)
{
    UHCIState *s = port1->opaque;
    UHCIPort *port = &s->ports[port1->index];

    if (!(port->ctrl & UHCI_PORT_EN)) {
        return;
    }
    if (port->ctrl & UHCI_PORT_SUSPEND) {
        port->ctrl |= UHCI_PORT_RD;
    }
    uhci_resume(s);
}

static USBDevice *uhci_find_device(UHCIState *s, uint8_t addr)
{
    USBDevice *dev;
    int i;

    for (i = 0; i < UHCI_PORTS; i++) {
        UHCIPort *port = &s->ports[i];
        if (!uhci_port_active(port)) {
            continue;
        }
        dev = usb_find_device(&port->port, addr);
        if (dev != NULL) {
            return dev;
        }
    }
    return NULL;
}

static bool uhci_read_td(UHCIState *s, UHCI_TD *td, uint32_t link)
{
    if (!uhci_dma_ok(s, pci_dma_read(&s->dev, link & ~0xf, td, sizeof(*td)))) {
        return false;
    }
    le32_to_cpus(&td->link);
    le32_to_cpus(&td->ctrl);
    le32_to_cpus(&td->token);
    le32_to_cpus(&td->buffer);
    return true;
}

/* The consistency checks (UHCI 1.1, 3.2.3): the PID and MaxLen. */
static bool uhci_td_valid(const UHCI_TD *td)
{
    uint32_t max_len = td->token >> 21;

    switch (td->token & 0xff) {
    case USB_TOKEN_IN:
    case USB_TOKEN_OUT:
    case USB_TOKEN_SETUP:
        return max_len < 0x500 || max_len == 0x7ff;
    default:
        return false;
    }
}

/* Status 22:17 and ActLen are those of the last transaction. */
static void uhci_td_set_status(UHCI_TD *td, uint32_t status, int len)
{
    td->ctrl &= ~(TD_CTRL_STATUS | TD_CTRL_ACTLEN);
    td->ctrl |= status | ((len - 1) & TD_CTRL_ACTLEN);
}

static int uhci_td_done(UHCI_TD *td, uint32_t *int_mask, int ret)
{
    /* An isochronous TD has no retry, whatever the result. */
    if (td->ctrl & TD_CTRL_IOS) {
        td->ctrl &= ~TD_CTRL_ACTIVE;
    }
    if (!(td->ctrl & TD_CTRL_ACTIVE) && (td->ctrl & TD_CTRL_IOC)) {
        *int_mask |= UHCI_PENDING_IOC;
    }
    return ret;
}

static int uhci_handle_td_error(UHCI_TD *td, uint32_t td_addr,
                                int status, uint32_t *int_mask)
{
    uint32_t queue_token = uhci_queue_token(td);
    uint32_t errors = extract32(td->ctrl, TD_CTRL_ERROR_SHIFT, 2);
    int ret = TD_RESULT_NEXT_QH;

    switch (status) {
    case USB_RET_NAK:
        uhci_td_set_status(td, TD_CTRL_NAK, 0);
        break;

    case USB_RET_STALL:
        uhci_td_set_status(td, TD_CTRL_STALL, 0);
        td->ctrl &= ~TD_CTRL_ACTIVE;
        *int_mask |= UHCI_PENDING_ERR;
        trace_usb_uhci_packet_complete_stall(queue_token, td_addr);
        break;

    case USB_RET_BABBLE:
        uhci_td_set_status(td, TD_CTRL_BABBLE | TD_CTRL_STALL, 0);
        td->ctrl &= ~TD_CTRL_ACTIVE;
        *int_mask |= UHCI_PENDING_ERR;
        /* frame interrupted */
        trace_usb_uhci_packet_complete_babble(queue_token, td_addr);
        ret = TD_RESULT_STOP_FRAME;
        break;

    case USB_RET_IOERROR:
    case USB_RET_NODEV:
    default:
        /*
         * No response.  The TD stays active for a try in a later frame until
         * C_ERR counts from 1 to 0; a C_ERR of 0 sets no limit (UHCI 1.1,
         * 3.2.2 and 4.1.1).
         */
        uhci_td_set_status(td, TD_CTRL_TIMEOUT, 0);
        if (errors) {
            errors--;
            td->ctrl = deposit32(td->ctrl, TD_CTRL_ERROR_SHIFT, 2, errors);
            if (errors == 0) {
                td->ctrl |= TD_CTRL_STALL;
                td->ctrl &= ~TD_CTRL_ACTIVE;
                *int_mask |= UHCI_PENDING_ERR;
            }
        }
        trace_usb_uhci_packet_complete_error(queue_token, td_addr);
        break;
    }

    return uhci_td_done(td, int_mask, ret);
}

static int uhci_complete_td(UHCIState *s, UHCI_TD *td, UHCIAsync *async,
                            uint32_t *int_mask)
{
    int len = 0, max_len;
    uint8_t pid;

    max_len = ((td->token >> 21) + 1) & 0x7ff;
    pid = td->token & 0xff;

    if (async->packet.status != USB_RET_SUCCESS) {
        return uhci_handle_td_error(td, async->td_addr,
                                    async->packet.status, int_mask);
    }

    len = async->packet.actual_length;
    if (pid == USB_TOKEN_IN &&
        !uhci_dma_ok(s, pci_dma_write(&s->dev, td->buffer, async->buf, len))) {
        return TD_RESULT_STOP_FRAME;
    }

    uhci_td_set_status(td, 0, len);
    td->ctrl &= ~TD_CTRL_ACTIVE;

    if (pid == USB_TOKEN_IN && (td->ctrl & TD_CTRL_SPD) && len < max_len) {
        *int_mask |= UHCI_PENDING_SPD;
        /* short packet: do not update QH */
        trace_usb_uhci_packet_complete_shortxfer(async->queue->token,
                                                 async->td_addr);
        return uhci_td_done(td, int_mask, TD_RESULT_NEXT_QH);
    }

    /* success */
    trace_usb_uhci_packet_complete_success(async->queue->token,
                                           async->td_addr);
    return uhci_td_done(td, int_mask, TD_RESULT_COMPLETE);
}

static int uhci_handle_td(UHCIState *s, UHCIQueue *q, uint32_t qh_addr,
                          UHCI_TD *td, uint32_t td_addr, uint32_t *int_mask)
{
    int ret, max_len;
    bool spd;
    bool queuing = (q != NULL);
    uint8_t pid = td->token & 0xff;
    uint8_t ep_id = (td->token >> 15) & 0xf;
    UHCIAsync *async;

    async = uhci_async_find_td(s, td_addr);
    if (async) {
        if (uhci_queue_verify(async->queue, qh_addr, td, td_addr, queuing)) {
            assert(q == NULL || q == async->queue);
            q = async->queue;
        } else {
            uhci_queue_free(async->queue, "guest re-used pending td");
            async = NULL;
        }
    }

    if (q == NULL) {
        q = uhci_queue_find(s, td);
        if (q && !uhci_queue_verify(q, qh_addr, td, td_addr, queuing)) {
            uhci_queue_free(q, "guest re-used qh");
            q = NULL;
        }
    }

    if (q) {
        q->valid = QH_VALID;
    }

    /* Is active ? */
    if (!(td->ctrl & TD_CTRL_ACTIVE)) {
        if (async) {
            /* Guest marked a pending td non-active, cancel the queue */
            uhci_queue_free(async->queue, "pending td non-active");
        }
        /* "An IOC interrupt is generated at the end of the frame" (3.2.2). */
        if ((td->ctrl & TD_CTRL_IOC) && !s->completions_only) {
            *int_mask |= UHCI_PENDING_IOC;
        }
        return TD_RESULT_NEXT_QH;
    }

    if (!async && s->completions_only) {
        return TD_RESULT_ASYNC_CONT;
    }

    if (!uhci_td_valid(td)) {
        uhci_fatal_error(s, UHCI_STS_HCPERR);
        return TD_RESULT_STOP_FRAME;
    }

    if (async) {
        if (queuing) {
            /*
             * we are busy filling the queue, we are not prepared
             * to consume completed packages then, just leave them
             * in async state
             */
            return TD_RESULT_ASYNC_CONT;
        }
        if (!async->done) {
            UHCI_TD last_td;
            UHCIAsync *last = QTAILQ_LAST(&async->queue->asyncs);
            /*
             * While we are waiting for the current td to complete, the guest
             * may have added more tds to the queue. Note we re-read the td
             * rather then caching it, as we want to see guest made changes!
             */
            if (uhci_read_td(s, &last_td, last->td_addr)) {
                uhci_queue_fill(async->queue, &last_td);
            }
            if (!s->completions_only) {
                uhci_td_set_status(td, TD_CTRL_NAK, 0);
            }
            return TD_RESULT_ASYNC_CONT;
        }
        uhci_async_unlink(async);
        goto done;
    }

    /* Allocate new packet */
    if (q == NULL) {
        USBDevice *dev;
        USBEndpoint *ep;

        dev = uhci_find_device(s, (td->token >> 8) & 0x7f);
        /*
         * No answer to a token at the wrong speed (LS), nor to a SETUP for
         * an endpoint that is not a control endpoint.
         */
        if (dev == NULL ||
            (dev->speed == USB_SPEED_LOW) != !!(td->ctrl & TD_CTRL_LS) ||
            (pid == USB_TOKEN_SETUP && ep_id != 0)) {
            return uhci_handle_td_error(td, td_addr, USB_RET_NODEV, int_mask);
        }
        ep = usb_ep_get(dev, pid, ep_id);
        q = uhci_queue_new(s, qh_addr, td, ep);
    }
    async = uhci_async_alloc(q, td_addr);

    max_len = ((td->token >> 21) + 1) & 0x7ff;
    spd = (pid == USB_TOKEN_IN && (td->ctrl & TD_CTRL_SPD) != 0);
    usb_packet_setup(&async->packet, pid, q->ep, 0, td_addr, spd,
                     (td->ctrl & TD_CTRL_IOC) != 0);
    if (max_len <= sizeof(async->static_buf)) {
        async->buf = async->static_buf;
    } else {
        async->buf = g_malloc(max_len);
    }
    usb_packet_addbuf(&async->packet, async->buf, max_len);

    switch (pid) {
    case USB_TOKEN_OUT:
    case USB_TOKEN_SETUP:
        if (!uhci_dma_ok(s, pci_dma_read(&s->dev, td->buffer, async->buf,
                                         max_len))) {
            uhci_async_free(async);
            return TD_RESULT_STOP_FRAME;
        }
        usb_handle_packet(q->ep->dev, &async->packet);
        if (async->packet.status == USB_RET_SUCCESS) {
            async->packet.actual_length = max_len;
        }
        break;

    case USB_TOKEN_IN:
        usb_handle_packet(q->ep->dev, &async->packet);
        break;

    default:
        abort(); /* Never to execute */
    }

    if (async->packet.status == USB_RET_ASYNC) {
        uhci_async_link(async);
        if (!queuing) {
            uhci_queue_fill(q, td);
        }
        /* The device answers with NAK until it has the data. */
        uhci_td_set_status(td, TD_CTRL_NAK, 0);
        return TD_RESULT_ASYNC_START;
    }

done:
    ret = uhci_complete_td(s, td, async, int_mask);
    uhci_async_free(async);
    return ret;
}

static void uhci_async_complete(USBPort *port, USBPacket *packet)
{
    UHCIAsync *async = container_of(packet, UHCIAsync, packet);
    UHCIState *s = async->queue->uhci;

    if (packet->status == USB_RET_REMOVE_FROM_QUEUE) {
        uhci_async_cancel(async);
        return;
    }

    async->done = 1;
    /* Force processing of this packet *now*, needed for migration */
    s->completions_only = true;
    qemu_bh_schedule(s->bh);
}

static int is_valid(uint32_t link)
{
    return (link & 1) == 0;
}

static int is_qh(uint32_t link)
{
    return (link & 2) != 0;
}

static int depth_first(uint32_t link)
{
    return (link & 4) != 0;
}

/* QH DB used for detecting QH loops */
#define UHCI_MAX_QUEUES 128
typedef struct {
    uint32_t addr[UHCI_MAX_QUEUES];
    int      count;
} QhDb;

static void qhdb_reset(QhDb *db)
{
    db->count = 0;
}

/* Add QH to DB. Returns 1 if already present or DB is full. */
static int qhdb_insert(QhDb *db, uint32_t addr)
{
    int i;
    for (i = 0; i < db->count; i++) {
        if (db->addr[i] == addr) {
            return 1;
        }
    }

    if (db->count >= UHCI_MAX_QUEUES) {
        return 1;
    }

    db->addr[db->count++] = addr;
    return 0;
}

static void uhci_queue_fill(UHCIQueue *q, UHCI_TD *td)
{
    uint32_t int_mask = 0;
    uint32_t plink = td->link;
    UHCI_TD ptd;
    int ret;

    /* No new transaction after RS = 0. */
    if (!(q->uhci->cmd & UHCI_CMD_RS)) {
        return;
    }

    while (is_valid(plink)) {
        if (!uhci_read_td(q->uhci, &ptd, plink)) {
            return;
        }
        /* An invalid TD stops the controller when its turn comes. */
        if (!(ptd.ctrl & TD_CTRL_ACTIVE) || !uhci_td_valid(&ptd)) {
            break;
        }
        if (uhci_queue_token(&ptd) != q->token) {
            break;
        }
        trace_usb_uhci_td_queue(plink & ~0xf, ptd.ctrl, ptd.token);
        ret = uhci_handle_td(q->uhci, q, q->qh_addr, &ptd, plink, &int_mask);
        if (ret == TD_RESULT_ASYNC_CONT) {
            break;
        }
        if (ret == TD_RESULT_STOP_FRAME) {
            return;
        }
        assert(ret == TD_RESULT_ASYNC_START);
        assert(int_mask == 0);
        plink = ptd.link;
    }
    usb_device_flush_ep_queue(q->ep->dev, q->ep);
}

/* A device without bus mastering makes no memory access. */
static bool uhci_bus_master(UHCIState *s)
{
    return pci_get_word(s->dev.config + PCI_COMMAND) & PCI_COMMAND_MASTER;
}

static void uhci_process_frame(UHCIState *s)
{
    uint32_t frame_addr, link, old_td_ctrl, val, int_mask;
    uint32_t curr_qh, td_count = 0;
    int cnt, ret;
    UHCI_TD td;
    UHCI_QH qh;
    QhDb qhdb;

    /* No transactions in global suspend (UHCI 1.1, 2.1.1). */
    if (!uhci_bus_master(s) || (s->cmd & UHCI_CMD_EGSM)) {
        return;
    }

    if (!s->completions_only) {
        uhci_async_validate_begin(s);
    }
    int_mask = 0;
    frame_addr = s->fl_base_addr + ((s->frnum & 0x3ff) << 2);

    if (!uhci_dma_ok(s, pci_dma_read(&s->dev, frame_addr, &link, 4))) {
        goto out;
    }
    le32_to_cpus(&link);

    curr_qh  = 0;

    qhdb_reset(&qhdb);

    for (cnt = FRAME_MAX_LOOPS; is_valid(link) && cnt; cnt--) {
        if (!s->completions_only && s->frame_bytes >= s->frame_bandwidth) {
            /*
             * We've reached the usb 1.1 bandwidth, which is
             * 1280 bytes/frame, stop processing
             */
            trace_usb_uhci_frame_stop_bandwidth();
            break;
        }
        if (is_qh(link)) {
            /* QH */
            trace_usb_uhci_qh_load(link & ~0xf);

            if (qhdb_insert(&qhdb, link)) {
                /*
                 * We're going in circles. Which is not a bug because
                 * HCD is allowed to do that as part of the BW management.
                 *
                 * Stop processing here if no transaction has been done
                 * since we've been here last time.
                 */
                if (td_count == 0) {
                    trace_usb_uhci_frame_loop_stop_idle();
                    break;
                } else {
                    trace_usb_uhci_frame_loop_continue();
                    td_count = 0;
                    qhdb_reset(&qhdb);
                    qhdb_insert(&qhdb, link);
                }
            }

            if (!uhci_dma_ok(s, pci_dma_read(&s->dev, link & ~0xf, &qh,
                                             sizeof(qh)))) {
                goto out;
            }
            le32_to_cpus(&qh.link);
            le32_to_cpus(&qh.el_link);

            if (!is_valid(qh.el_link)) {
                /* QH w/o elements */
                curr_qh = 0;
                link = qh.link;
            } else {
                /* QH with elements */
                curr_qh = link;
                link = qh.el_link;
            }
            continue;
        }

        /* TD */
        if (!uhci_read_td(s, &td, link)) {
            goto out;
        }
        trace_usb_uhci_td_load(curr_qh & ~0xf, link & ~0xf, td.ctrl, td.token);

        old_td_ctrl = td.ctrl;
        ret = uhci_handle_td(s, NULL, curr_qh, &td, link, &int_mask);
        if (uhci_halted(s)) {
            goto out;
        }
        if (old_td_ctrl != td.ctrl) {
            /* update the status bits of the TD */
            val = cpu_to_le32(td.ctrl);
            if (!uhci_dma_ok(s, pci_dma_write(&s->dev, (link & ~0xf) + 4,
                                              &val, sizeof(val)))) {
                goto out;
            }
        }

        switch (ret) {
        case TD_RESULT_STOP_FRAME: /* interrupted frame */
            goto out;

        case TD_RESULT_NEXT_QH:
        case TD_RESULT_ASYNC_CONT:
            trace_usb_uhci_td_nextqh(curr_qh & ~0xf, link & ~0xf);
            link = curr_qh ? qh.link : td.link;
            continue;

        case TD_RESULT_ASYNC_START:
            trace_usb_uhci_td_async(curr_qh & ~0xf, link & ~0xf);
            link = curr_qh ? qh.link : td.link;
            continue;

        case TD_RESULT_COMPLETE:
            trace_usb_uhci_td_complete(curr_qh & ~0xf, link & ~0xf);
            link = td.link;
            td_count++;
            s->frame_bytes += (td.ctrl + 1) & TD_CTRL_ACTLEN;

            if (curr_qh) {
                /* update QH element link */
                qh.el_link = link;
                val = cpu_to_le32(qh.el_link);
                if (!uhci_dma_ok(s, pci_dma_write(&s->dev,
                                                  (curr_qh & ~0xf) + 4,
                                                  &val, sizeof(val)))) {
                    goto out;
                }

                /* The end of the queue does not end the frame (figure 12). */
                if (!depth_first(link) || !is_valid(link)) {
                    /* done with this QH */
                    curr_qh = 0;
                    link    = qh.link;
                }
            }
            break;

        default:
            assert(!"unknown return code");
        }

        /* go to the next entry */
    }

out:
    s->pending_int_mask |= int_mask;
    if (uhci_halted(s)) {
        uhci_async_cancel_all(s);
        qemu_bh_cancel(s->bh);
    } else if (!s->completions_only) {
        uhci_async_validate_end(s);
    }
}

static void uhci_bh(void *opaque)
{
    UHCIState *s = opaque;

    uhci_process_frame(s);
    if (uhci_halted(s)) {
        uhci_frame_interrupts(s);
    }
}

static void uhci_frame_timer(void *opaque)
{
    UHCIState *s = opaque;
    uint64_t t_now, t_last_run;
    int i, frames;
    const uint64_t frame_t = uhci_frame_ns(s);

    qemu_bh_cancel(s->bh);

    /* An older version's state between RS = 0 and the end of the frame. */
    if (!(s->cmd & UHCI_CMD_RS)) {
        uhci_stop(s);
        return;
    }
    s->completions_only = false;

    /* We still store expire_time in our state, for migration */
    t_last_run = s->expire_time - frame_t;
    t_now = qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL);

    /* Process up to MAX_FRAMES_PER_TICK frames */
    frames = (t_now - t_last_run) / frame_t;
    if (frames > s->maxframes) {
        int skipped = frames - s->maxframes;
        s->expire_time += skipped * frame_t;
        s->frnum = (s->frnum + skipped) & 0x7ff;
        frames -= skipped;
    }
    if (frames > MAX_FRAMES_PER_TICK) {
        frames = MAX_FRAMES_PER_TICK;
    }

    for (i = 0; i < frames; i++) {
        s->frame_bytes = 0;
        trace_usb_uhci_frame_start(s->frnum);
        uhci_process_frame(s);
        if (uhci_halted(s)) {
            break;
        }
        /*
         * The spec says frnum is the frame currently being processed, and
         * the guest must look at frnum - 1 on interrupt, so inc frnum now
         */
        s->frnum = (s->frnum + 1) & 0x7ff;
        s->expire_time += frame_t;
    }

    /* Complete the previous frame(s) */
    uhci_frame_interrupts(s);
    if (!uhci_halted(s)) {
        timer_mod(s->frame_timer, t_now + frame_t);
    }
}

static const MemoryRegionOps uhci_ioport_ops = {
    .read  = uhci_port_read,
    .write = uhci_port_write,
    .valid.min_access_size = 1,
    .valid.max_access_size = 4,
    .impl.min_access_size = 1,
    .impl.max_access_size = 2,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static USBPortOps uhci_port_ops = {
    .attach = uhci_attach,
    .detach = uhci_detach,
    .child_detach = uhci_child_detach,
    .wakeup = uhci_wakeup,
    .complete = uhci_async_complete,
};

static USBBusOps uhci_bus_ops = {
};

void usb_uhci_common_realize(PCIDevice *dev, Error **errp)
{
    Error *err = NULL;
    UHCIPCIDeviceClass *u = UHCI_GET_CLASS(dev);
    UHCIState *s = UHCI(dev);
    uint8_t *pci_conf = s->dev.config;
    int i;

    pci_conf[PCI_CLASS_PROG] = 0x00;
    /* TODO: reset value should be 0. */
    pci_conf[USB_SBRN] = USB_RELEASE_1; /* release number */
    pci_config_set_interrupt_pin(pci_conf, u->info.irq_pin + 1);
    s->irq = pci_allocate_irq(dev);

    if (s->masterbus) {
        USBPort *ports[UHCI_PORTS];
        for (i = 0; i < UHCI_PORTS; i++) {
            ports[i] = &s->ports[i].port;
        }
        usb_register_companion(s->masterbus, ports, UHCI_PORTS,
                               s->firstport, s, &uhci_port_ops,
                               USB_SPEED_MASK_LOW | USB_SPEED_MASK_FULL,
                               &err);
        if (err) {
            error_propagate(errp, err);
            return;
        }
    } else {
        usb_bus_new(&s->bus, sizeof(s->bus), &uhci_bus_ops, DEVICE(dev));
        for (i = 0; i < UHCI_PORTS; i++) {
            usb_register_port(&s->bus, &s->ports[i].port, s, i, &uhci_port_ops,
                              USB_SPEED_MASK_LOW | USB_SPEED_MASK_FULL);
        }
    }
    s->bh = qemu_bh_new_guarded(uhci_bh, s, &DEVICE(dev)->mem_reentrancy_guard);
    s->frame_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL, uhci_frame_timer, s);
    s->num_ports_vmstate = UHCI_PORTS;
    QTAILQ_INIT(&s->queues);

    memory_region_init_io(&s->io_bar, OBJECT(s), &uhci_ioport_ops, s,
                          "uhci", 0x20);

    /*
     * Use region 4 for consistency with real hardware.  BSD guests seem
     * to rely on this.
     */
    pci_register_bar(&s->dev, 4, PCI_BASE_ADDRESS_SPACE_IO, &s->io_bar);
}

static void ifb_uhci_config_write(PCIDevice *dev, uint32_t addr, uint32_t val,
                                  int len)
{
    pci_default_write_config(dev, addr, val, len);
    if (ranges_overlap(addr, len, IFB_UHCI_LEGSUP, 2)) {
        uhci_update_irq(UHCI(dev));
    }
}

static void ifb_uhci_realize(PCIDevice *dev, Error **errp)
{
    UHCIState *s = UHCI(dev);

    usb_uhci_common_realize(dev, errp);
    if (errp && *errp) {
        return;
    }

    qdev_init_gpio_out_named(DEVICE(dev), &s->smi, INTEL_82468GX_IFB_GPIO_SMI,
                             1);

    memset(dev->wmask, 0, pci_config_size(dev));
    memset(dev->w1cmask, 0, pci_config_size(dev));
    pci_set_word(dev->wmask + PCI_COMMAND, BIT(2) | BIT(0));
    pci_set_word(dev->w1cmask + PCI_STATUS,
                 BIT(13) | BIT(12) | BIT(11));
    dev->wmask[PCI_LATENCY_TIMER] = 0xf0;
    /* A 32-byte block; bits 31:16 are hardwired to 0 (SSDM 13.2.9). */
    pci_set_long(dev->wmask + PCI_BASE_ADDRESS_4, 0xffe0);
    dev->wmask[PCI_INTERRUPT_LINE] = 0xff;
    dev->wmask[0x6a] = BIT(1);
    dev->wmask[0x6b] = 0;
    pci_set_word(dev->wmask + IFB_UHCI_LEGSUP, 0x20bf);
    pci_set_word(dev->w1cmask + IFB_UHCI_LEGSUP, 0x8f00);
    dev->wmask[0xc4] = 0x03;
    uhci_reset(DEVICE(dev));
}

static void usb_uhci_exit(PCIDevice *dev)
{
    UHCIState *s = UHCI(dev);

    trace_usb_uhci_exit();

    if (s->frame_timer) {
        timer_free(s->frame_timer);
        s->frame_timer = NULL;
    }

    if (s->bh) {
        qemu_bh_delete(s->bh);
    }

    uhci_async_cancel_all(s);

    if (!s->masterbus) {
        usb_bus_release(&s->bus);
    }
}

static const Property uhci_properties_companion[] = {
    DEFINE_PROP_STRING("masterbus", UHCIState, masterbus),
    DEFINE_PROP_UINT32("firstport", UHCIState, firstport, 0),
    DEFINE_PROP_UINT32("bandwidth", UHCIState, frame_bandwidth, 1280),
    DEFINE_PROP_UINT32("maxframes", UHCIState, maxframes, 128),
};
static const Property uhci_properties_standalone[] = {
    DEFINE_PROP_UINT32("bandwidth", UHCIState, frame_bandwidth, 1280),
    DEFINE_PROP_UINT32("maxframes", UHCIState, maxframes, 128),
};

static void uhci_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);

    k->class_id  = PCI_CLASS_SERIAL_USB;
    dc->vmsd = &vmstate_uhci;
    device_class_set_legacy_reset(dc, uhci_reset);
    set_bit(DEVICE_CATEGORY_USB, dc->categories);
}

static const TypeInfo uhci_pci_type_info = {
    .name = TYPE_UHCI,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(UHCIState),
    .class_size    = sizeof(UHCIPCIDeviceClass),
    .abstract = true,
    .class_init = uhci_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

void uhci_data_class_init(ObjectClass *klass, const void *data)
{
    PCIDeviceClass *k = PCI_DEVICE_CLASS(klass);
    DeviceClass *dc = DEVICE_CLASS(klass);
    UHCIPCIDeviceClass *u = UHCI_CLASS(klass);
    const UHCIInfo *info = data;

    k->realize = info->realize ? info->realize : usb_uhci_common_realize;
    k->config_write = info->config_write;
    k->exit = info->unplug ? usb_uhci_exit : NULL;
    k->vendor_id = info->vendor_id;
    k->device_id = info->device_id;
    k->revision  = info->revision;
    if (!info->unplug) {
        /* uhci controllers in companion setups can't be hotplugged */
        dc->hotpluggable = false;
        device_class_set_props(dc, uhci_properties_companion);
    } else {
        device_class_set_props(dc, uhci_properties_standalone);
    }
    if (info->notuser) {
        dc->user_creatable = false;
    }
    u->info = *info;
}

static UHCIInfo uhci_info[] = {
    {
        .name      = TYPE_PIIX3_USB_UHCI,
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82371SB_2,
        .revision  = 0x01,
        .irq_pin   = 3,
        .unplug    = true,
    },{
        .name      = TYPE_PIIX4_USB_UHCI,
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82371AB_2,
        .revision  = 0x01,
        .irq_pin   = 3,
        .unplug    = true,
    },{
        .name      = TYPE_ICH9_USB_UHCI(1), /* 00:1d.0 */
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82801I_UHCI1,
        .revision  = 0x03,
        .irq_pin   = 0,
        .unplug    = false,
    },{
        .name      = TYPE_ICH9_USB_UHCI(2), /* 00:1d.1 */
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82801I_UHCI2,
        .revision  = 0x03,
        .irq_pin   = 1,
        .unplug    = false,
    },{
        .name      = TYPE_ICH9_USB_UHCI(3), /* 00:1d.2 */
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82801I_UHCI3,
        .revision  = 0x03,
        .irq_pin   = 2,
        .unplug    = false,
    },{
        .name      = TYPE_ICH9_USB_UHCI(4), /* 00:1a.0 */
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82801I_UHCI4,
        .revision  = 0x03,
        .irq_pin   = 0,
        .unplug    = false,
    },{
        .name      = TYPE_ICH9_USB_UHCI(5), /* 00:1a.1 */
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82801I_UHCI5,
        .revision  = 0x03,
        .irq_pin   = 1,
        .unplug    = false,
    },{
        .name      = TYPE_ICH9_USB_UHCI(6), /* 00:1a.2 */
        .vendor_id = PCI_VENDOR_ID_INTEL,
        .device_id = PCI_DEVICE_ID_INTEL_82801I_UHCI6,
        .revision  = 0x03,
        .irq_pin   = 2,
        .unplug    = false,
    },{
        .name      = TYPE_INTEL_82468GX_IFB_USB,
        .vendor_id = INTEL_82468GX_IFB_VENDOR_ID,
        .device_id = INTEL_82468GX_IFB_USB_DEVICE_ID,
        .revision  = INTEL_82468GX_IFB_REVISION,
        .irq_pin   = 3,
        .realize   = ifb_uhci_realize,
        .config_write = ifb_uhci_config_write,
        .unplug    = true,
        .notuser   = true,
    }
};

static void uhci_register_types(void)
{
    TypeInfo uhci_type_info = {
        .parent        = TYPE_UHCI,
        .class_init    = uhci_data_class_init,
    };
    int i;

    type_register_static(&uhci_pci_type_info);

    for (i = 0; i < ARRAY_SIZE(uhci_info); i++) {
        uhci_type_info.name = uhci_info[i].name;
        uhci_type_info.class_data = uhci_info + i;
        type_register_static(&uhci_type_info);
    }
}

type_init(uhci_register_types)
