/*
 * QLogic ISP12160 mailbox, queue, and SCSI model
 *
 * Models selected mailbox and queue registers, IOCBs, and a SCSI bus.  The
 * RISC RAM holds what the driver loads, but no RISC processor runs it: once a
 * program is started, the model answers for QLogic's firmware.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"

#include "hw/pci/pci.h"
#include "hw/pci/pci_device.h"
#include "hw/core/qdev-properties.h"
#include "hw/scsi/isp12160.h"
#include "hw/scsi/isp12160_iocb.h"
#include "hw/scsi/scsi.h"
#include "migration/qemu-file.h"
#include "migration/vmstate.h"
#include "qemu/bswap.h"
#include "qemu/error-report.h"
#include "qemu/main-loop.h"
#include "qemu/module.h"
#include "qemu/timer.h"
#include "trace.h"

#define ISP12160_PM_CAP                 0x44
#define ISP12160_MAILBOX_BYTES          (ISP12160_MAILBOX_COUNT * 2)
#define ISP12160_RISC_WORDS             0x10000u
/* A QLogic RISC image records its own length, in words, at word 3. */
#define ISP12160_FIRMWARE_LENGTH_WORD   3u
#define ISP12160_SCSI_MAX_OUTSTANDING     256U
#define ISP12160_SCSI_MAX_CHAIN_ENTRIES   UINT8_MAX
#define ISP12160_SCSI_MAX_SEGMENTS        \
    (ISP12160_IOCB_COMMAND_SEGMENTS + \
     ISP12160_IOCB_CONTINUE_SEGMENTS * \
     (ISP12160_SCSI_MAX_CHAIN_ENTRIES - 1U))
#define ISP12160_SCSI_BH_BUDGET           64U
#define ISP12160_TASK_END_NS              (10 * SCALE_MS)
/* From the clear of an interrupt to a waiting mailbox answer; an estimate. */
#define ISP12160_MAILBOX_ANSWER_NS        (50 * SCALE_US)
#define ISP12160_SCSI_REQUEST_MAGIC        UINT32_C(0x49533252)
#define ISP12160_SCSI_REQUEST_VERSION      2U

/* Two channels of 16 target IDs. */
#define ISP12160_TARGET_SLOTS             32U

#define ISP12160_HC_RESET_RELEASE_DISABLE \
    (ISP12160_HC_RESET_RISC | ISP12160_HC_RELEASE_RISC | \
     ISP12160_HC_DISABLE_BIOS)

typedef struct ISP12160QueueState {
    uint64_t base;
    uint16_t count;
    uint16_t producer;
    uint16_t consumer;
    bool valid;
    bool a64;
} ISP12160QueueState;

typedef struct ISP12160SCSIRequest {
    ISP12160State *controller;
    SCSIRequest *sreq;
    QTAILQ_ENTRY(ISP12160SCSIRequest) next;
    ISP12160IOCBCommand command;
    ISP12160IOCBSegment *segments;
    uint64_t transferred;
    uint16_t segment_index;
    uint32_t segment_offset;
    bool dma_failed;
    bool overrun;           /* the target sent more than the segments hold */
    uint16_t cancel_completion;
    bool migration_invalid;
} ISP12160SCSIRequest;

typedef QTAILQ_HEAD(, ISP12160SCSIRequest) ISP12160SCSIRequestList;

struct ISP12160State {
    PCIDevice parent_obj;

    MemoryRegion registers;
    MemoryRegion io_bar;
    MemoryRegion mmio_bar;
    QEMUBH *mailbox_bh;
    QEMUBH *queue_bh;
    QEMUTimer *task_end_timer;
    QEMUTimer *mailbox_timer;
    SCSIBus scsi_bus;
    ISP12160SCSIRequestList active_requests;

    bool board_bus_name;
    uint16_t variant;
    uint16_t cfg1;
    uint16_t ictrl;
    uint16_t istatus;
    uint16_t semaphore;
    uint16_t mailbox[ISP12160_MAILBOX_COUNT];
    uint16_t pending_mailbox[ISP12160_MAILBOX_COUNT];

    uint16_t risc_ram[ISP12160_RISC_WORDS];
    bool native_firmware;   /* the running program is a QLogic image */
    bool risc_running;
    bool risc_paused;
    bool mailbox_pending;
    bool mailbox_staging;
    bool irq_ack_pending;
    bool response_irq_unobserved;

    /* SET TARGET PARAMETERS words 2, 3 and 6, per channel and target. */
    uint16_t target_flags[ISP12160_TARGET_SLOTS];
    uint16_t target_sync[ISP12160_TARGET_SLOTS];
    uint16_t target_ppr[ISP12160_TARGET_SLOTS];

    /* The queue model configures rings without consuming IOCBs. */
    ISP12160QueueState request_queue;
    ISP12160QueueState response_queue;

    uint8_t pending_status[ISP12160_SCSI_MAX_OUTSTANDING]
                          [ISP12160_IOCB_ENTRY_BYTES];
    uint16_t pending_status_head;
    uint16_t pending_status_count;
    uint16_t active_request_count;
    bool dma_stalled;
    bool resetting;
};

static bool isp12160_has_queues(const ISP12160State *s)
{
    return s->variant == ISP12160_VARIANT_QUEUE ||
           s->variant == ISP12160_VARIANT_SCSI;
}

static bool isp12160_has_scsi(const ISP12160State *s)
{
    return s->variant == ISP12160_VARIANT_SCSI;
}

/*
 * A driver without a firmware image (FreeBSD's isp) starts the program that
 * the platform firmware left in the RISC RAM; on the real card that is
 * QLogic's, so the SCSI token answers the same parameter commands.
 */
static bool isp12160_has_parameters(const ISP12160State *s)
{
    return s->risc_running && (s->native_firmware || isp12160_has_scsi(s));
}

static void isp12160_scsi_schedule_queue(ISP12160State *s);
static void isp12160_scsi_reset_transport(ISP12160State *s);
static uint16_t isp12160_scsi_task_management(ISP12160State *s,
                                              const uint16_t *mb);
static bool isp12160_scsi_bytes_zero(const uint8_t *bytes, size_t length);

/* The program that QEMU's own firmware loads instead of a QLogic image. */
static bool isp12160_token_at(const ISP12160State *s, uint16_t address)
{
    uint8_t activation[ISP12160_QEMU_ACTIVATION_BYTES];
    unsigned int i;

    if (address > ISP12160_RISC_WORDS - ISP12160_QEMU_TOKEN_WORDS ||
        !isp12160_qemu_activation_generate(s->variant, activation,
                                           sizeof(activation))) {
        return false;
    }
    for (i = 0; i < ISP12160_QEMU_TOKEN_WORDS; i++) {
        if (s->risc_ram[address + i] !=
            lduw_le_p(activation + ISP12160_QEMU_ACTIVATION_HEADER_BYTES +
                      i * 2)) {
            return false;
        }
    }
    return true;
}

static void isp12160_update_irq(ISP12160State *s)
{
    const uint16_t enabled = ISP12160_ICTRL_ENABLE_INT |
                             ISP12160_ICTRL_ENABLE_RISC;
    bool level = (s->ictrl & enabled) == enabled &&
                 (s->istatus & ISP12160_ISTATUS_RISC_INT);

    pci_set_irq(PCI_DEVICE(s), level);
}

static void isp12160_reset_queues(ISP12160State *s)
{
    memset(&s->request_queue, 0, sizeof(s->request_queue));
    memset(&s->response_queue, 0, sizeof(s->response_queue));
    s->response_irq_unobserved = false;
}

/* Leave the firmware for the chip's ROM code.  The RISC RAM keeps its words. */
static void isp12160_stop_firmware(ISP12160State *s)
{
    isp12160_scsi_reset_transport(s);
    s->native_firmware = false;
    s->risc_running = false;
    s->risc_paused = false;
    memset(s->target_flags, 0, sizeof(s->target_flags));
    memset(s->target_sync, 0, sizeof(s->target_sync));
    memset(s->target_ppr, 0, sizeof(s->target_ppr));
    isp12160_reset_queues(s);
}

static void isp12160_reset_mailboxes(ISP12160State *s)
{
    memset(s->mailbox, 0, sizeof(s->mailbox));
    memset(s->pending_mailbox, 0, sizeof(s->pending_mailbox));

    /* Mailbox zero reports reset readiness; the remaining words are IDs. */
    s->mailbox[0] = ISP12160_MBS_FIRMWARE_ALIVE;
    s->mailbox[1] = ISP12160_PRODUCT_ID_1;
    s->mailbox[2] = ISP12160_PRODUCT_ID_2A;
    s->mailbox[3] = ISP12160_PRODUCT_ID_3;
    s->mailbox[4] = ISP12160_PRODUCT_ID_4;
}

static void isp12160_reset_risc(ISP12160State *s)
{
    if (s->mailbox_bh) {
        qemu_bh_cancel(s->mailbox_bh);
        timer_del(s->mailbox_timer);
    }
    s->mailbox_pending = false;
    s->mailbox_staging = false;
    s->irq_ack_pending = false;
    isp12160_reset_mailboxes(s);
    s->semaphore = 0;
    s->istatus &= ~(ISP12160_ISTATUS_PCI_INT |
                    ISP12160_ISTATUS_RISC_INT);
    isp12160_stop_firmware(s);
    isp12160_update_irq(s);
}

static void isp12160_reset_state(ISP12160State *s)
{
    if (s->mailbox_bh) {
        qemu_bh_cancel(s->mailbox_bh);
        timer_del(s->mailbox_timer);
    }

    s->cfg1 = 0;
    s->ictrl = 0;
    s->istatus = 0;
    s->semaphore = 0;
    s->mailbox_pending = false;
    s->mailbox_staging = false;
    s->irq_ack_pending = false;
    isp12160_reset_mailboxes(s);
    isp12160_stop_firmware(s);

    isp12160_update_irq(s);
}

static uint64_t isp12160_mailbox_dma_address(const uint16_t *mb, bool a64)
{
    uint64_t address = ((uint64_t)mb[2] << 16) | mb[3];

    if (a64) {
        address |= (uint64_t)mb[7] << 32;
        address |= (uint64_t)mb[6] << 48;
    }
    return address;
}

/* LOAD RAM and DUMP RAM: mailbox 1 is the RISC address, 4 the word count. */
static uint16_t isp12160_transfer_ram(ISP12160State *s, const uint16_t *mb,
                                      bool a64, bool load)
{
    PCIDevice *pdev = PCI_DEVICE(s);
    uint16_t *ram = &s->risc_ram[mb[1]];
    uint64_t dma_address = isp12160_mailbox_dma_address(mb, a64);
    g_autofree uint16_t *buffer = NULL;
    unsigned int words = mb[4], i;
    size_t bytes = words * sizeof(uint16_t);

    if (!words || mb[1] + words > ISP12160_RISC_WORDS ||
        dma_address > UINT64_MAX - (bytes - 1U)) {
        return ISP12160_MBS_COMMAND_PARAM_ERR;
    }
    if (!(pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER)) {
        return ISP12160_MBS_HOST_INTERFACE_ERR;
    }

    buffer = g_new(uint16_t, words);
    if (load) {
        if (pci_dma_read(pdev, dma_address, buffer, bytes) != MEMTX_OK) {
            return ISP12160_MBS_HOST_INTERFACE_ERR;
        }
        for (i = 0; i < words; i++) {
            ram[i] = le16_to_cpu(buffer[i]);
        }
    } else {
        for (i = 0; i < words; i++) {
            buffer[i] = cpu_to_le16(ram[i]);
        }
        if (pci_dma_write(pdev, dma_address, buffer, bytes) != MEMTX_OK) {
            return ISP12160_MBS_HOST_INTERFACE_ERR;
        }
    }
    return ISP12160_MBS_COMMAND_COMPLETE;
}

/*
 * A QLogic RISC image carries its own length, in words, at image word 3, and
 * its words sum to zero.  Drivers round the download up to whole transfer
 * chunks, so the words past that length are whatever the driver's bounce
 * buffer happened to hold; they are not part of the sum.
 */
static uint16_t isp12160_verify_checksum(ISP12160State *s, uint16_t start)
{
    uint32_t length, i;
    uint16_t sum = 0;

    if (isp12160_token_at(s, start)) {
        return ISP12160_MBS_COMMAND_COMPLETE;
    }
    if (start >= ISP12160_RISC_WORDS - ISP12160_FIRMWARE_LENGTH_WORD) {
        return ISP12160_MBS_COMMAND_PARAM_ERR;
    }
    length = s->risc_ram[start + ISP12160_FIRMWARE_LENGTH_WORD];
    if (!length || start + length > ISP12160_RISC_WORDS) {
        return ISP12160_MBS_COMMAND_PARAM_ERR;
    }
    for (i = 0; i < length; i++) {
        sum += s->risc_ram[start + i];
    }
    s->mailbox[1] = sum;
    s->mailbox[2] = sum;
    return sum ? ISP12160_MBS_COMMAND_ERR : ISP12160_MBS_COMMAND_COMPLETE;
}

static bool isp12160_queue_span_valid(uint64_t base, uint16_t count, bool a64)
{
    uint64_t bytes = (uint64_t)count * ISP12160_QUEUE_ENTRY_BYTES;

    return !(base & (ISP12160_QUEUE_BASE_ALIGNMENT - 1)) &&
           base <= UINT64_MAX - (bytes - 1) &&
           (a64 || base <= UINT32_MAX - (bytes - 1));
}

static uint16_t isp12160_init_queue(ISP12160State *s, const uint16_t *mb,
                                    bool request, bool a64)
{
    ISP12160QueueState *queue = request ? &s->request_queue :
                                         &s->response_queue;
    PCIDevice *pdev = PCI_DEVICE(s);
    uint16_t index = mb[request ? 4 : 5];
    uint16_t count = mb[1];
    uint64_t base = isp12160_mailbox_dma_address(mb, a64);

    if (!s->risc_running || queue->valid) {
        return ISP12160_MBS_COMMAND_ERR;
    }
    if (count < ISP12160_QUEUE_MIN_ENTRIES || index >= count ||
        !isp12160_queue_span_valid(base, count, a64)) {
        return ISP12160_MBS_COMMAND_PARAM_ERR;
    }
    if (!(pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER)) {
        return ISP12160_MBS_HOST_INTERFACE_ERR;
    }

    queue->base = base;
    queue->count = count;
    queue->producer = index;
    queue->consumer = index;
    queue->valid = true;
    queue->a64 = a64;

    /* Reads expose the device-owned side of each shared index. */
    s->mailbox[request ? 4 : 5] = index;
    return ISP12160_MBS_COMMAND_COMPLETE;
}

static uint16_t isp12160_execute_firmware(ISP12160State *s, uint16_t start)
{
    bool token = isp12160_token_at(s, start);

    if (!token && !s->risc_ram[start]) {
        return ISP12160_MBS_COMMAND_PARAM_ERR;
    }

    /* The program starts anew, also when it was running. */
    isp12160_stop_firmware(s);
    s->native_firmware = !token;
    s->risc_running = true;
    return ISP12160_MBS_COMMAND_COMPLETE;
}

static unsigned int isp12160_target_slot(uint16_t mb1)
{
    return (mb1 >> 15) * 16U + ((mb1 >> 8) & 0xfU);
}

static uint16_t isp12160_run_mailbox(ISP12160State *s,
                                     const uint16_t *mb)
{
    switch (mb[0]) {
    case ISP12160_MBC_NOP:
    case ISP12160_MBC_MAILBOX_TEST:
        return ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_LOAD_RAM:
        return isp12160_transfer_ram(s, mb, false, true);
    case ISP12160_MBC_LOAD_RAM_A64_ROM:
        return isp12160_transfer_ram(s, mb, true, true);
    case ISP12160_MBC_DUMP_RAM:
        return isp12160_transfer_ram(s, mb, false, false);
    case ISP12160_MBC_DUMP_RAM_A64_ROM:
        return isp12160_transfer_ram(s, mb, true, false);

    /* NetBSD's isp and OpenBSD's qlw load the firmware a word at a time. */
    case ISP12160_MBC_WRITE_RAM_WORD:
        s->risc_ram[mb[1]] = mb[2];
        return ISP12160_MBS_COMMAND_COMPLETE;
    case ISP12160_MBC_READ_RAM_WORD:
        s->mailbox[2] = s->risc_ram[mb[1]];
        return ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_VERIFY_CHECKSUM:
        return isp12160_verify_checksum(s, mb[1]);

    case ISP12160_MBC_EXECUTE_FIRMWARE:
        return isp12160_execute_firmware(s, mb[1]);

    case ISP12160_MBC_ABOUT_FIRMWARE:
        if (!s->risc_running) {
            return ISP12160_MBS_COMMAND_ERR;
        }
        memset(&s->mailbox[1], 0,
               (ISP12160_MAILBOX_COUNT - 1) * sizeof(uint16_t));
        if (s->native_firmware) {
            s->mailbox[1] = ISP12160_NATIVE_FIRMWARE_MAJOR;
            s->mailbox[2] = ISP12160_NATIVE_FIRMWARE_MINOR;
            s->mailbox[3] = ISP12160_NATIVE_FIRMWARE_PATCH;
        } else if (s->variant == ISP12160_VARIANT_SCSI) {
            s->mailbox[2] = 2;
        } else if (s->variant == ISP12160_VARIANT_QUEUE) {
            s->mailbox[2] = 1;
        } else {
            s->mailbox[3] = 1;
        }
        return ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_INIT_REQUEST_QUEUE:
        return isp12160_has_queues(s) ?
               isp12160_init_queue(s, mb, true, false) :
               ISP12160_MBS_INVALID_COMMAND;

    case ISP12160_MBC_INIT_RESPONSE_QUEUE:
        return isp12160_has_queues(s) ?
               isp12160_init_queue(s, mb, false, false) :
               ISP12160_MBS_INVALID_COMMAND;

    case ISP12160_MBC_INIT_REQUEST_QUEUE_A64:
        return isp12160_has_queues(s) ?
               isp12160_init_queue(s, mb, true, true) :
               ISP12160_MBS_INVALID_COMMAND;

    case ISP12160_MBC_INIT_RESPONSE_QUEUE_A64:
        return isp12160_has_queues(s) ?
               isp12160_init_queue(s, mb, false, true) :
               ISP12160_MBS_INVALID_COMMAND;

    case ISP12160_MBC_GET_FIRMWARE_STATUS:
        /* Mailbox 2 limits the commands a BSD driver keeps open. */
        if (!s->risc_running) {
            return ISP12160_MBS_COMMAND_ERR;
        }
        s->mailbox[2] = ISP12160_SCSI_MAX_OUTSTANDING;
        return ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_ABORT_COMMAND:
    case ISP12160_MBC_ABORT_DEVICE:
    case ISP12160_MBC_ABORT_TARGET:
    case ISP12160_MBC_BUS_RESET:
        if (!s->risc_running) {
            return ISP12160_MBS_COMMAND_ERR;
        }
        return isp12160_has_scsi(s) ? isp12160_scsi_task_management(s, mb) :
                                      ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_GET_TARGET_PARAMETERS:
        /*
         * mb1 = channel << 15 | target << 8; the answer is the parameter
         * word (mb2), sync offset and period (mb3) and PPR options (mb6) of
         * that target.  The model negotiates nothing, so they are what SET
         * TARGET PARAMETERS gave.  HP-UX 11i v1.5's qlisp reads them before
         * it sets them and fails the attach without.
         */
        if (!isp12160_has_parameters(s)) {
            return ISP12160_MBS_COMMAND_ERR;
        }
        s->mailbox[2] = s->target_flags[isp12160_target_slot(mb[1])];
        s->mailbox[3] = s->target_sync[isp12160_target_slot(mb[1])];
        s->mailbox[6] = s->target_ppr[isp12160_target_slot(mb[1])];
        return ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_SET_TARGET_PARAMETERS:
        if (!isp12160_has_parameters(s)) {
            return ISP12160_MBS_COMMAND_ERR;
        }
        s->target_flags[isp12160_target_slot(mb[1])] = mb[2];
        s->target_sync[isp12160_target_slot(mb[1])] = mb[3];
        s->target_ppr[isp12160_target_slot(mb[1])] = mb[6];
        return ISP12160_MBS_COMMAND_COMPLETE;

    case ISP12160_MBC_SET_INITIATOR_ID:
    case ISP12160_MBC_SET_SELECTION_TIMEOUT:
    case ISP12160_MBC_SET_RETRY_COUNT:
    case ISP12160_MBC_SET_TAG_AGE_LIMIT:
    case ISP12160_MBC_SET_CLOCK_RATE:
    case ISP12160_MBC_SET_ACTIVE_NEGATION:
    case ISP12160_MBC_SET_ASYNC_DATA_SETUP:
    case ISP12160_MBC_SET_PCI_CONTROL:
    case ISP12160_MBC_SET_DEVICE_QUEUE:
    case ISP12160_MBC_SET_RESET_DELAY:
    case ISP12160_MBC_SET_SYSTEM_PARAMETER:
    case ISP12160_MBC_SET_FIRMWARE_FEATURES:
    case ISP12160_MBC_SET_DATA_OVERRUN_RECOVERY:
    /*
     * The model never stops a device queue, so START QUEUE (mb1 = channel
     * << 15 | target << 8 | LUN) has none to restart.  AIX 5L's ql1xxxdd
     * starts every device with it and sends no INQUIRY when it fails.
     */
    case ISP12160_MBC_START_QUEUE:
        return isp12160_has_parameters(s) ? ISP12160_MBS_COMMAND_COMPLETE :
                                            ISP12160_MBS_COMMAND_ERR;

    case ISP12160_MBC_EXECUTE_IOCB:
        /* EXECUTE_IOCB is not part of the mailbox command set. */
        return ISP12160_MBS_INVALID_COMMAND;

    default:
        /* The mailbox model rejects commands outside its command set. */
        return ISP12160_MBS_INVALID_COMMAND;
    }
}

static void isp12160_mailbox_bh(void *opaque)
{
    ISP12160State *s = opaque;
    uint16_t status;

    /*
     * A paused RISC takes the command when it is released.  It answers after
     * the host has cleared the interrupt before: an answer that came while
     * the handler of a response interrupt runs would be lost (FreeBSD 9.3
     * isp_intr() ends with CLEAR RISC INTERRUPT and semaphore 0, Linux's
     * qla1280_isr() clears after it read the semaphore as 0).
     */
    if (!s->mailbox_pending || s->risc_paused ||
        (s->istatus & ISP12160_ISTATUS_RISC_INT)) {
        return;
    }

    memcpy(s->mailbox, s->pending_mailbox, sizeof(s->mailbox));
    s->mailbox_pending = false;
    status = isp12160_run_mailbox(s, s->pending_mailbox);

    trace_isp12160_mailbox(s, s->pending_mailbox[0],
                           s->pending_mailbox[1],
                           s->pending_mailbox[2],
                           s->pending_mailbox[3],
                           s->pending_mailbox[4],
                           s->pending_mailbox[5],
                           s->pending_mailbox[6],
                           s->pending_mailbox[7], status);

    s->mailbox[0] = status;
    s->semaphore = ISP12160_SEMAPHORE_LOCK;
    s->istatus &= ~ISP12160_ISTATUS_PCI_INT;
    s->istatus |= ISP12160_ISTATUS_RISC_INT;
    isp12160_update_irq(s);
}

static void isp12160_mailbox_timer(void *opaque)
{
    ISP12160State *s = opaque;

    qemu_bh_schedule(s->mailbox_bh);
}

static uint16_t isp12160_ring_advance(uint16_t index, uint16_t count)
{
    return index + 1U == count ? 0 : index + 1U;
}

static uint16_t isp12160_ring_distance(uint16_t producer, uint16_t consumer,
                                       uint16_t count)
{
    return producer >= consumer ? producer - consumer :
                                  count - consumer + producer;
}

static uint16_t isp12160_response_free(const ISP12160State *s)
{
    const ISP12160QueueState *q = &s->response_queue;

    if (!q->valid) {
        return 0;
    }
    return q->consumer > q->producer ? q->consumer - q->producer - 1U :
           q->count - q->producer + q->consumer - 1U;
}

static bool isp12160_scsi_request_producer_valid(const ISP12160State *s,
                                               uint16_t producer)
{
    const ISP12160QueueState *q = &s->request_queue;
    uint16_t used = isp12160_ring_distance(q->producer, q->consumer,
                                           q->count);
    uint16_t added = isp12160_ring_distance(producer, q->producer,
                                            q->count);

    return added <= q->count - used - 1U;
}

static bool isp12160_scsi_response_consumer_valid(const ISP12160State *s,
                                                uint16_t consumer)
{
    const ISP12160QueueState *q = &s->response_queue;
    uint16_t posted = isp12160_ring_distance(q->producer, q->consumer,
                                             q->count);
    uint16_t consumed = isp12160_ring_distance(consumer, q->consumer,
                                               q->count);

    return consumed <= posted;
}

static uint64_t isp12160_queue_entry_address(const ISP12160QueueState *q,
                                             uint16_t index)
{
    return q->base + (uint64_t)index * ISP12160_QUEUE_ENTRY_BYTES;
}

static bool isp12160_scsi_transport_ready(const ISP12160State *s)
{
    return isp12160_has_scsi(s) && !s->resetting && s->risc_running &&
           !s->risc_paused && s->request_queue.valid &&
           s->response_queue.valid;
}

static bool isp12160_scsi_mailboxes_available(const ISP12160State *s)
{
    return !s->mailbox_pending && !s->mailbox_staging &&
           !(s->semaphore & ISP12160_SEMAPHORE_LOCK);
}

static void isp12160_scsi_schedule_queue(ISP12160State *s)
{
    if (isp12160_has_scsi(s) && s->queue_bh && !s->resetting) {
        qemu_bh_schedule(s->queue_bh);
    }
}

static bool isp12160_scsi_queue_status(ISP12160State *s,
                                     const ISP12160IOCBStatus *status)
{
    Error *local_err = NULL;
    uint16_t tail;

    if (s->pending_status_count >= ISP12160_SCSI_MAX_OUTSTANDING) {
        s->dma_stalled = true;
        return false;
    }
    trace_isp12160_iocb_status(s, status->handle,
                               status->completion_status,
                               status->state_flags,
                               status->residual_length);
    tail = (s->pending_status_head + s->pending_status_count) %
           ISP12160_SCSI_MAX_OUTSTANDING;
    if (!isp12160_iocb_build_status(s->pending_status[tail],
                                    ISP12160_IOCB_ENTRY_BYTES,
                                    status, &local_err)) {
        error_report_err(local_err);
        s->dma_stalled = true;
        return false;
    }
    s->pending_status_count++;
    isp12160_scsi_schedule_queue(s);
    return true;
}

static void isp12160_scsi_queue_simple_status(ISP12160State *s,
                                            uint32_t handle,
                                            uint16_t completion_status,
                                            uint16_t state_flags,
                                            uint32_t residual)
{
    ISP12160IOCBStatus status = {
        .handle = handle,
        .residual_length = residual,
        .completion_status = completion_status,
        .state_flags = state_flags,
    };

    isp12160_scsi_queue_status(s, &status);
}

static void isp12160_scsi_release_request(ISP12160SCSIRequest *request,
                                        const ISP12160IOCBStatus *status)
{
    ISP12160State *s = request->controller;
    SCSIRequest *sreq = request->sreq;

    QTAILQ_REMOVE(&s->active_requests, request, next);
    assert(s->active_request_count);
    s->active_request_count--;

    if (!s->resetting && status) {
        isp12160_scsi_queue_status(s, status);
    }

    sreq->hba_private = NULL;
    request->sreq = NULL;
    scsi_req_unref(sreq);
    g_free(request->segments);
    g_free(request);
    isp12160_scsi_schedule_queue(s);
}

static uint16_t isp12160_scsi_request_state(const ISP12160SCSIRequest *request,
                                          bool got_status)
{
    uint16_t flags = ISP12160_IOCB_SF_GOT_BUS |
                     ISP12160_IOCB_SF_GOT_TARGET |
                     ISP12160_IOCB_SF_SENT_CDB;

    if (got_status) {
        flags |= ISP12160_IOCB_SF_GOT_STATUS;
    }
    if (request->transferred) {
        flags |= ISP12160_IOCB_SF_TRANSFERRED_DATA;
    }
    if (request->transferred == request->command.transfer_length) {
        flags |= ISP12160_IOCB_SF_TRANSFER_COMPLETE;
    }
    return flags;
}

static void isp12160_scsi_command_complete(SCSIRequest *sreq, size_t residual)
{
    ISP12160SCSIRequest *request = sreq->hba_private;

    if (!request) {
        return;
    }
    if (request->migration_invalid) {
        isp12160_scsi_release_request(request, NULL);
        return;
    }

    uint64_t remaining = request->command.transfer_length -
                         request->transferred;
    ISP12160IOCBStatus status = {
        .handle = request->command.handle,
        .residual_length = remaining,
        .scsi_status = sreq->status,
        .completion_status = request->overrun ? ISP12160_IOCB_CS_DATA_OVERRUN :
            remaining ? ISP12160_IOCB_CS_DATA_UNDERRUN :
                        ISP12160_IOCB_CS_COMPLETE,
        .state_flags = isp12160_scsi_request_state(request, true),
    };
    int sense_length;

    (void)residual;
    sense_length = scsi_req_get_sense(sreq, status.sense,
                                      sizeof(status.sense));
    if (sense_length > 0) {
        status.sense_length = sense_length;
        status.state_flags |= ISP12160_IOCB_SF_GOT_SENSE;
    }
    isp12160_scsi_release_request(request, &status);
}

static uint16_t isp12160_scsi_host_completion(int host_status)
{
    switch (host_status) {
    case SCSI_HOST_NO_LUN:
    case SCSI_HOST_BUSY:
        return ISP12160_IOCB_CS_INCOMPLETE;
    case SCSI_HOST_TIME_OUT:
        return ISP12160_IOCB_CS_TIMEOUT;
    case SCSI_HOST_ABORTED:
        return ISP12160_IOCB_CS_ABORTED;
    case SCSI_HOST_RESET:
        return ISP12160_IOCB_CS_RESET;
    case SCSI_HOST_BAD_RESPONSE:
    case SCSI_HOST_ERROR:
    case SCSI_HOST_TRANSPORT_DISRUPTED:
    case SCSI_HOST_TARGET_FAILURE:
    case SCSI_HOST_RESERVATION_ERROR:
    case SCSI_HOST_ALLOCATION_FAILURE:
    case SCSI_HOST_MEDIUM_ERROR:
    default:
        return ISP12160_IOCB_CS_TRANSPORT_ERROR;
    }
}

static void isp12160_scsi_command_failed(SCSIRequest *sreq)
{
    ISP12160SCSIRequest *request = sreq->hba_private;

    if (!request) {
        return;
    }
    if (request->migration_invalid) {
        isp12160_scsi_release_request(request, NULL);
        return;
    }

    uint64_t remaining = request->command.transfer_length -
                         request->transferred;
    ISP12160IOCBStatus status = {
        .handle = request->command.handle,
        .residual_length = remaining,
        .completion_status = isp12160_scsi_host_completion(
            sreq->host_status),
        .state_flags = isp12160_scsi_request_state(request, false),
    };

    isp12160_scsi_release_request(request, &status);
}

static void isp12160_scsi_request_cancelled(SCSIRequest *sreq)
{
    ISP12160SCSIRequest *request = sreq->hba_private;

    if (!request) {
        return;
    }
    if (request->migration_invalid) {
        isp12160_scsi_release_request(request, NULL);
        return;
    }

    uint64_t remaining = request->command.transfer_length -
                         request->transferred;
    ISP12160IOCBStatus status = {
        .handle = request->command.handle,
        .residual_length = remaining,
        .completion_status = request->dma_failed ?
            ISP12160_IOCB_CS_DMA_ERROR :
            request->cancel_completion ? request->cancel_completion :
                                         ISP12160_IOCB_CS_ABORTED,
        .state_flags = isp12160_scsi_request_state(request, false),
    };

    isp12160_scsi_release_request(request,
                                request->controller->resetting ? NULL :
                                &status);
}

static MemTxResult isp12160_scsi_transfer_segments(ISP12160SCSIRequest *request,
                                                 uint8_t *buffer,
                                                 uint32_t length)
{
    ISP12160State *s = request->controller;
    PCIDevice *pdev = PCI_DEVICE(s);

    if (!(pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER) ||
        length > request->command.transfer_length - request->transferred) {
        return MEMTX_ERROR;
    }

    while (length) {
        ISP12160IOCBSegment *segment;
        uint32_t available;
        uint32_t chunk;
        uint64_t address;
        MemTxResult result;

        if (request->segment_index >= request->command.segment_count) {
            return MEMTX_ERROR;
        }
        segment = &request->segments[request->segment_index];
        available = segment->length - request->segment_offset;
        chunk = MIN(length, available);
        address = segment->address + request->segment_offset;
        if (request->command.direction ==
            ISP12160_IOCB_DIRECTION_FROM_DEVICE) {
            result = pci_dma_write(pdev, address, buffer, chunk);
        } else {
            result = pci_dma_read(pdev, address, buffer, chunk);
        }
        if (result != MEMTX_OK) {
            return result;
        }
        buffer += chunk;
        length -= chunk;
        request->transferred += chunk;
        request->segment_offset += chunk;
        if (request->segment_offset == segment->length) {
            request->segment_index++;
            request->segment_offset = 0;
        }
    }
    return MEMTX_OK;
}

static void isp12160_scsi_transfer_data(SCSIRequest *sreq, uint32_t length)
{
    ISP12160SCSIRequest *request = sreq->hba_private;
    DeviceState *dev;
    MemTxResult result;
    bool guard_was_engaged;
    uint8_t *buffer;
    uint32_t room;

    if (!request) {
        scsi_req_cancel(sreq);
        return;
    }
    if (request->migration_invalid) {
        scsi_req_cancel(sreq);
        return;
    }
    buffer = scsi_req_get_buf(sreq);
    room = MIN(length,
               request->command.transfer_length - request->transferred);
    request->overrun |= length > room;

    /*
     * An asynchronous SCSI completion runs outside the guarded queue BH.
     * Keep DMA from re-entering this controller through its own BAR: a
     * register write could otherwise reset and free @request before the DMA
     * helper returns.  RAM DMA is unaffected by the device IO guard.
     */
    dev = DEVICE(request->controller);
    guard_was_engaged = dev->mem_reentrancy_guard.engaged_in_io;
    dev->mem_reentrancy_guard.engaged_in_io = true;
    result = isp12160_scsi_transfer_segments(request, buffer, room);
    dev->mem_reentrancy_guard.engaged_in_io = guard_was_engaged;

    if (result != MEMTX_OK) {
        request->dma_failed = true;
        scsi_req_cancel(sreq);
        return;
    }
    scsi_req_continue(sreq);
}

static bool isp12160_scsi_flush_status(ISP12160State *s)
{
    ISP12160QueueState *q = &s->response_queue;
    PCIDevice *pdev = PCI_DEVICE(s);
    bool posted = false;

    if (!isp12160_scsi_transport_ready(s) ||
        !isp12160_scsi_mailboxes_available(s) ||
        s->irq_ack_pending || timer_pending(s->task_end_timer) ||
        !(pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER)) {
        return false;
    }

    s->dma_stalled = false;
    while (s->pending_status_count && isp12160_response_free(s)) {
        uint8_t *entry = s->pending_status[s->pending_status_head];

        if (pci_dma_write(pdev,
                          isp12160_queue_entry_address(q, q->producer),
                          entry, ISP12160_IOCB_ENTRY_BYTES) != MEMTX_OK) {
            s->dma_stalled = true;
            break;
        }
        memset(entry, 0, ISP12160_IOCB_ENTRY_BYTES);
        s->pending_status_head = (s->pending_status_head + 1U) %
                                 ISP12160_SCSI_MAX_OUTSTANDING;
        s->pending_status_count--;
        q->producer = isp12160_ring_advance(q->producer, q->count);
        posted = true;
    }
    if (posted) {
        s->response_irq_unobserved = true;
        s->istatus |= ISP12160_ISTATUS_RISC_INT;
        isp12160_update_irq(s);
    }
    return posted;
}

static void isp12160_scsi_advance_request(ISP12160State *s, uint8_t count)
{
    while (count--) {
        s->request_queue.consumer = isp12160_ring_advance(
            s->request_queue.consumer, s->request_queue.count);
    }
}

static bool isp12160_scsi_marker_blocked(ISP12160State *s,
                                         const uint8_t *entry)
{
    ISP12160SCSIRequest *request;
    uint8_t raw_target = entry[ISP12160_IOCB_MARKER_TARGET_OFFSET];
    uint8_t channel = raw_target >> 7;
    uint8_t target = raw_target & 0x7f;
    uint8_t lun = entry[ISP12160_IOCB_MARKER_LUN_OFFSET];
    uint8_t modifier = entry[ISP12160_IOCB_MARKER_MODIFIER_OFFSET];

    QTAILQ_FOREACH(request, &s->active_requests, next) {
        const ISP12160IOCBCommand *command = &request->command;

        if (command->channel != channel) {
            continue;
        }
        if (modifier == ISP12160_IOCB_MARKER_SYNC_ALL ||
            (modifier == ISP12160_IOCB_MARKER_SYNC_ID &&
             command->target == target) ||
            (modifier == ISP12160_IOCB_MARKER_SYNC_ID_LUN &&
             command->target == target && command->lun == lun)) {
            return true;
        }
    }
    return false;
}

/*
 * The target decides the data phase and its length.  A read can be shorter or
 * longer than the segments, and ends with a data underrun or overrun; a write
 * that asks for more than the segments hold does not start.
 */
static bool isp12160_scsi_direction_matches(const ISP12160IOCBCommand *command,
                                          const SCSIRequest *sreq)
{
    switch (sreq->cmd.mode) {
    case SCSI_XFER_FROM_DEV:
        return command->direction != ISP12160_IOCB_DIRECTION_TO_DEVICE;
    case SCSI_XFER_TO_DEV:
        return command->direction == ISP12160_IOCB_DIRECTION_TO_DEVICE &&
               command->transfer_length >= sreq->cmd.xfer;
    default:
        return true;
    }
}

static bool isp12160_scsi_resolve_direction(ISP12160IOCBCommand *command,
                                            const SCSIRequest *sreq)
{
    if (command->direction == ISP12160_IOCB_DIRECTION_UNKNOWN) {
        command->control_flags &= ~ISP12160_IOCB_CONTROL_DATA_UNKNOWN;
        if (!command->transfer_length) {
            command->direction = ISP12160_IOCB_DIRECTION_NONE;
        } else if (sreq->cmd.mode == SCSI_XFER_TO_DEV) {
            command->direction = ISP12160_IOCB_DIRECTION_TO_DEVICE;
            command->control_flags |= ISP12160_IOCB_CONTROL_DATA_TO_DEVICE;
        } else {
            command->direction = ISP12160_IOCB_DIRECTION_FROM_DEVICE;
            command->control_flags |= ISP12160_IOCB_CONTROL_DATA_FROM_DEVICE;
        }
    }
    return isp12160_scsi_direction_matches(command, sreq);
}

static bool isp12160_scsi_handle_active(const ISP12160State *s,
                                      uint32_t handle)
{
    ISP12160SCSIRequest *request;

    QTAILQ_FOREACH(request, &s->active_requests, next) {
        if (request->command.handle == handle) {
            return true;
        }
    }
    return false;
}

static void isp12160_scsi_submit(ISP12160State *s,
                               const ISP12160IOCBCommand *command,
                               ISP12160IOCBSegment *segments)
{
    SCSIDevice *device;
    ISP12160SCSIRequest *request;
    SCSIRequest *sreq;
    int32_t transfer;

    if (isp12160_scsi_handle_active(s, command->handle)) {
        isp12160_scsi_queue_simple_status(
            s, command->handle, ISP12160_IOCB_CS_TRANSPORT_ERROR, 0,
            command->transfer_length);
        g_free(segments);
        return;
    }

    device = scsi_device_find(&s->scsi_bus, command->channel,
                              command->target, command->lun);
    if (!device) {
        isp12160_scsi_queue_simple_status(
            s, command->handle, ISP12160_IOCB_CS_INCOMPLETE,
            ISP12160_IOCB_SF_GOT_BUS, command->transfer_length);
        g_free(segments);
        return;
    }

    request = g_new0(ISP12160SCSIRequest, 1);
    request->controller = s;
    request->command = *command;
    request->segments = segments;
    sreq = scsi_req_new(device, command->handle, command->lun,
                        request->command.cdb,
                        request->command.cdb_length, request);
    request->sreq = sreq;

    if (!isp12160_scsi_resolve_direction(&request->command, sreq)) {
        sreq->hba_private = NULL;
        request->sreq = NULL;
        scsi_req_unref(sreq);
        isp12160_scsi_queue_simple_status(
            s, command->handle, ISP12160_IOCB_CS_DATA_OVERRUN,
            ISP12160_IOCB_SF_GOT_BUS |
            ISP12160_IOCB_SF_GOT_TARGET |
            ISP12160_IOCB_SF_SENT_CDB,
            command->transfer_length);
        g_free(request->segments);
        g_free(request);
        return;
    }

    if (request->command.control_flags & ISP12160_IOCB_CONTROL_HEAD_TAG) {
        sreq->attribute = SCSI_TASK_HEAD_OF_QUEUE;
    } else if (request->command.control_flags &
               ISP12160_IOCB_CONTROL_ORDERED_TAG) {
        sreq->attribute = SCSI_TASK_ORDERED;
    }

    QTAILQ_INSERT_TAIL(&s->active_requests, request, next);
    s->active_request_count++;
    transfer = scsi_req_enqueue(sreq);
    if (transfer) {
        scsi_req_continue(sreq);
    }
}

static bool isp12160_scsi_process_one(ISP12160State *s)
{
    ISP12160QueueState *q = &s->request_queue;
    PCIDevice *pdev = PCI_DEVICE(s);
    g_autofree uint8_t *entries = NULL;
    ISP12160IOCBCommand command;
    ISP12160IOCBSegment *segments = NULL;
    Error *local_err = NULL;
    uint8_t first[ISP12160_IOCB_ENTRY_BYTES];
    uint16_t available;
    uint16_t segment_count;
    uint8_t entry_count;
    uint32_t handle;
    bool parsed;
    unsigned int i;

    available = isp12160_ring_distance(q->producer, q->consumer, q->count);
    if (!available) {
        return false;
    }
    if (!(pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER) ||
        pci_dma_read(pdev, isp12160_queue_entry_address(q, q->consumer),
                     first, sizeof(first)) != MEMTX_OK) {
        s->dma_stalled = true;
        return false;
    }

    trace_isp12160_iocb_request(s, q->consumer, q->producer, first[0],
                                first[1], ldl_le_p(first + 4));

    if (first[0] == ISP12160_IOCB_MARKER_TYPE && first[1] == 1) {
        if (isp12160_scsi_marker_blocked(s, first)) {
            return false;
        }
        isp12160_scsi_advance_request(s, 1);
        return true;
    }

    if (s->active_request_count + s->pending_status_count >=
        ISP12160_SCSI_MAX_OUTSTANDING ||
        s->active_request_count + s->pending_status_count >=
        isp12160_response_free(s)) {
        return false;
    }

    handle = ldl_le_p(first + 4);
    if ((first[0] != ISP12160_IOCB_COMMAND_TYPE &&
         first[0] != ISP12160_IOCB_COMMAND_A64_TYPE) || !first[1]) {
        isp12160_scsi_advance_request(s, 1);
        isp12160_scsi_queue_simple_status(
            s, handle, ISP12160_IOCB_CS_INVALID_ENTRY_TYPE, 0, 0);
        return true;
    }

    entry_count = first[1];
    if (entry_count >= q->count) {
        isp12160_scsi_advance_request(s, 1);
        isp12160_scsi_queue_simple_status(
            s, handle, ISP12160_IOCB_CS_INVALID_ENTRY_TYPE, 0, 0);
        return true;
    }
    if (entry_count > available) {
        return false;
    }
    segment_count = lduw_le_p(first + 18);
    if (segment_count > ISP12160_SCSI_MAX_SEGMENTS) {
        isp12160_scsi_advance_request(s, entry_count);
        isp12160_scsi_queue_simple_status(
            s, handle, ISP12160_IOCB_CS_INVALID_ENTRY_TYPE, 0, 0);
        return true;
    }

    entries = g_new(uint8_t,
                    (size_t)entry_count * ISP12160_IOCB_ENTRY_BYTES);
    memcpy(entries, first, sizeof(first));
    for (i = 1; i < entry_count; i++) {
        uint16_t index = (q->consumer + i) % q->count;

        if (pci_dma_read(pdev, isp12160_queue_entry_address(q, index),
                         entries + i * ISP12160_IOCB_ENTRY_BYTES,
                         ISP12160_IOCB_ENTRY_BYTES) != MEMTX_OK) {
            isp12160_scsi_advance_request(s, entry_count);
            isp12160_scsi_queue_simple_status(
                s, handle, ISP12160_IOCB_CS_DMA_ERROR, 0, 0);
            return true;
        }
    }

    if (segment_count) {
        segments = g_new0(ISP12160IOCBSegment, segment_count);
    }
    parsed = first[0] == ISP12160_IOCB_COMMAND_A64_TYPE ?
        isp12160_iocb_parse_a64(entries, entry_count, &command, segments,
                                segment_count, &local_err) :
        isp12160_iocb_parse_32(entries, entry_count, &command, segments,
                               segment_count, &local_err);
    if (!parsed || command.transfer_length > UINT32_MAX) {
        trace_isp12160_iocb_rejected(
            s, handle, parsed ? "transfer length exceeds 32 bits" :
            local_err ? error_get_pretty(local_err) : "invalid IOCB");
        error_free(local_err);
        g_free(segments);
        isp12160_scsi_advance_request(s, entry_count);
        isp12160_scsi_queue_simple_status(
            s, handle, ISP12160_IOCB_CS_INVALID_ENTRY_TYPE, 0, 0);
        return true;
    }

    trace_isp12160_iocb_command(s, command.handle, command.channel,
                                command.target, command.lun, command.cdb[0],
                                command.control_flags, command.segment_count,
                                command.transfer_length);
    isp12160_scsi_advance_request(s, entry_count);
    isp12160_scsi_submit(s, &command, segments);
    return true;
}

static void isp12160_scsi_queue_bh(void *opaque)
{
    ISP12160State *s = opaque;
    unsigned int budget = ISP12160_SCSI_BH_BUDGET;

    if (!isp12160_scsi_transport_ready(s) ||
        !isp12160_scsi_mailboxes_available(s)) {
        return;
    }
    isp12160_scsi_flush_status(s);
    while (budget && isp12160_scsi_process_one(s)) {
        budget--;
        isp12160_scsi_flush_status(s);
    }
    if (!s->dma_stalled && budget == 0 &&
        isp12160_ring_distance(s->request_queue.producer,
                               s->request_queue.consumer,
                               s->request_queue.count)) {
        isp12160_scsi_schedule_queue(s);
    }
}

static void isp12160_scsi_task_end(void *opaque)
{
    isp12160_scsi_schedule_queue(opaque);
}

static void isp12160_scsi_reset_transport(ISP12160State *s)
{
    BusChild *kid;

    if (!isp12160_has_scsi(s)) {
        return;
    }
    s->resetting = true;
    if (s->queue_bh) {
        qemu_bh_cancel(s->queue_bh);
    }
    timer_del(s->task_end_timer);
    QTAILQ_FOREACH(kid, &BUS(&s->scsi_bus)->children, sibling) {
        scsi_device_purge_requests(SCSI_DEVICE(kid->child),
                                   SENSE_CODE(NO_SENSE));
    }
    assert(QTAILQ_EMPTY(&s->active_requests));
    assert(!s->active_request_count);
    memset(s->pending_status, 0, sizeof(s->pending_status));
    s->pending_status_head = 0;
    s->pending_status_count = 0;
    s->dma_stalled = false;
    s->resetting = false;
}

/*
 * ABORT COMMAND, ABORT DEVICE and ABORT TARGET name their nexus in mailbox 1
 * (channel << 15 | target << 8 | LUN), and ABORT COMMAND the handle in
 * mailboxes 2 and 3, high word first (Linux qla1280.c qla1280_abort_command).
 * BUS RESET has the channel in mailbox 2.  The commands that end come back
 * with a status entry: Linux waits for them after a reset
 * (qla1280_wait_for_pending_commands) and knows CS_RESET and CS_ABORTED.
 * The delays (mailbox 1 of BUS RESET, 2 of ABORT TARGET) are not modelled.
 *
 * The status entries follow the mailbox completion after a time.  QLogic's
 * Linux driver needs this: qla1280_isr skips the response queue until the
 * thread that sent the mailbox command runs again, and the thread then waits
 * four seconds for the commands to end.  The real time is not documented.
 */
static uint16_t isp12160_scsi_task_management(ISP12160State *s,
                                              const uint16_t *mb)
{
    uint16_t nexus = mb[1], mask = 0xffff;
    uint16_t completion = ISP12160_IOCB_CS_ABORTED;
    uint32_t handle = (uint32_t)mb[2] << 16 | mb[3];
    bool one = false, reset = false, found = false;
    ISP12160SCSIRequest *request;
    BusChild *kid;

    switch (mb[0]) {
    case ISP12160_MBC_ABORT_COMMAND:
        one = true;
        break;
    case ISP12160_MBC_ABORT_DEVICE:
        break;
    case ISP12160_MBC_ABORT_TARGET:
        mask = 0xff00;
        reset = true;
        break;
    default:
        nexus = mb[2] << 15;
        mask = 0x8000;
        completion = ISP12160_IOCB_CS_RESET;
        reset = true;
        break;
    }

    QTAILQ_FOREACH(request, &s->active_requests, next) {
        const ISP12160IOCBCommand *command = &request->command;
        uint16_t key = command->channel << 15 | command->target << 8 |
                       command->lun;

        if (!((key ^ nexus) & mask) && (!one || command->handle == handle)) {
            request->cancel_completion = completion;
            found = true;
        }
    }
    if (found) {
        timer_mod(s->task_end_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                                     ISP12160_TASK_END_NS);
    } else if (one) {
        return ISP12160_MBS_COMMAND_ERR;
    }

    /*
     * The end of one command can start and end others, so begin again at the
     * head of the list after each.
     */
    do {
        QTAILQ_FOREACH(request, &s->active_requests, next) {
            if (request->cancel_completion && !request->sreq->io_canceled) {
                scsi_req_cancel_async(request->sreq, NULL);
                break;
            }
        }
    } while (request);

    if (reset) {
        QTAILQ_FOREACH(kid, &BUS(&s->scsi_bus)->children, sibling) {
            SCSIDevice *device = SCSI_DEVICE(kid->child);

            if (!(((device->channel << 15 | device->id << 8) ^ nexus) &
                  mask)) {
                device_cold_reset(kid->child);
            }
        }
    }
    return ISP12160_MBS_COMMAND_COMPLETE;
}

static void isp12160_scsi_save_request(QEMUFile *f, SCSIRequest *sreq)
{
    ISP12160SCSIRequest *request = sreq->hba_private;
    unsigned int i;

    if (!request || request->migration_invalid) {
        qemu_file_set_error(f, -EINVAL);
        return;
    }

    qemu_put_be32(f, ISP12160_SCSI_REQUEST_MAGIC);
    qemu_put_be16(f, ISP12160_SCSI_REQUEST_VERSION);
    qemu_put_be32(f, request->command.handle);
    qemu_put_be16(f, request->command.timeout);
    qemu_put_be16(f, request->command.control_flags);
    qemu_put_be16(f, request->command.segment_count);
    qemu_put_byte(f, request->command.entry_count);
    qemu_put_byte(f, request->command.channel);
    qemu_put_byte(f, request->command.target);
    qemu_put_byte(f, request->command.lun);
    qemu_put_byte(f, request->command.cdb_length);
    qemu_put_byte(f, request->command.direction);
    qemu_put_buffer(f, request->command.cdb,
                    sizeof(request->command.cdb));
    qemu_put_be64(f, request->command.transfer_length);
    qemu_put_be64(f, request->transferred);
    qemu_put_be16(f, request->segment_index);
    qemu_put_be32(f, request->segment_offset);
    qemu_put_byte(f, request->dma_failed);
    qemu_put_byte(f, request->overrun);
    for (i = 0; i < request->command.segment_count; i++) {
        qemu_put_be64(f, request->segments[i].address);
        qemu_put_be32(f, request->segments[i].length);
    }
}

static bool isp12160_scsi_loaded_request_valid(
    const ISP12160SCSIRequest *request, const SCSIRequest *sreq)
{
    const ISP12160IOCBCommand *command = &request->command;
    uint64_t total = 0;
    uint64_t cursor = 0;
    uint16_t direction_bits;
    size_t expected_entries_32 = 1;
    size_t expected_entries_a64 = 1;
    unsigned int i;

    direction_bits = command->control_flags &
        (ISP12160_IOCB_CONTROL_DATA_FROM_DEVICE |
         ISP12160_IOCB_CONTROL_DATA_TO_DEVICE);
    if (command->segment_count > ISP12160_IOCB_COMMAND_SEGMENTS) {
        expected_entries_32 += DIV_ROUND_UP(
            command->segment_count - ISP12160_IOCB_COMMAND_SEGMENTS,
            ISP12160_IOCB_CONTINUE_SEGMENTS);
    }
    if (command->segment_count > ISP12160_IOCB_COMMAND_A64_SEGMENTS) {
        expected_entries_a64 += DIV_ROUND_UP(
            command->segment_count - ISP12160_IOCB_COMMAND_A64_SEGMENTS,
            ISP12160_IOCB_CONTINUE_A64_SEGMENTS);
    }
    if (!command->cdb_length ||
        command->cdb_length > ISP12160_IOCB_CDB_BYTES ||
        (command->entry_count != expected_entries_32 &&
         command->entry_count != expected_entries_a64) ||
        command->segment_count > ISP12160_SCSI_MAX_SEGMENTS ||
        command->channel > 1 || command->target >= 16 || command->lun >= 8 ||
        command->direction > ISP12160_IOCB_DIRECTION_TO_DEVICE ||
        command->control_flags & ~ISP12160_IOCB_CONTROL_SUPPORTED ||
        (command->direction == ISP12160_IOCB_DIRECTION_NONE &&
         direction_bits) ||
        (command->direction == ISP12160_IOCB_DIRECTION_FROM_DEVICE &&
         direction_bits != ISP12160_IOCB_CONTROL_DATA_FROM_DEVICE) ||
        (command->direction == ISP12160_IOCB_DIRECTION_TO_DEVICE &&
         direction_bits != ISP12160_IOCB_CONTROL_DATA_TO_DEVICE) ||
        command->transfer_length > UINT32_MAX ||
        (command->segment_count == 0) !=
        (command->direction == ISP12160_IOCB_DIRECTION_NONE) ||
        request->segment_index > command->segment_count ||
        request->transferred > command->transfer_length ||
        request->dma_failed || sreq->tag != command->handle ||
        sreq->lun != command->lun ||
        sreq->dev->channel != command->channel ||
        sreq->dev->id != command->target ||
        sreq->cmd.len != command->cdb_length ||
        memcmp(sreq->cmd.buf, command->cdb, command->cdb_length) ||
        !isp12160_scsi_bytes_zero(
            command->cdb + command->cdb_length,
            ISP12160_IOCB_CDB_BYTES - command->cdb_length) ||
        !isp12160_scsi_direction_matches(command, sreq)) {
        return false;
    }

    for (i = 0; i < command->segment_count; i++) {
        const ISP12160IOCBSegment *segment = &request->segments[i];

        if (!segment->length ||
            segment->address > UINT64_MAX - (segment->length - 1U) ||
            total > UINT64_MAX - segment->length) {
            return false;
        }
        if (i < request->segment_index) {
            cursor += segment->length;
        }
        total += segment->length;
    }
    if (request->segment_index < command->segment_count) {
        if (request->segment_offset >=
            request->segments[request->segment_index].length) {
            return false;
        }
        cursor += request->segment_offset;
    } else if (request->segment_offset) {
        return false;
    }
    return total == command->transfer_length &&
           cursor == request->transferred;
}

static void *isp12160_scsi_load_request(QEMUFile *f, SCSIRequest *sreq)
{
    SCSIBus *bus = sreq->bus;
    ISP12160State *s = container_of(bus, ISP12160State, scsi_bus);
    ISP12160SCSIRequest *request = g_new0(ISP12160SCSIRequest, 1);
    uint16_t version;
    unsigned int i;

    request->controller = s;
    if (qemu_get_be32(f) != ISP12160_SCSI_REQUEST_MAGIC) {
        goto invalid;
    }
    version = qemu_get_be16(f);
    if (!version || version > ISP12160_SCSI_REQUEST_VERSION) {
        goto invalid;
    }
    request->command.handle = qemu_get_be32(f);
    request->command.timeout = qemu_get_be16(f);
    request->command.control_flags = qemu_get_be16(f);
    request->command.segment_count = qemu_get_be16(f);
    request->command.entry_count = qemu_get_ubyte(f);
    request->command.channel = qemu_get_ubyte(f);
    request->command.target = qemu_get_ubyte(f);
    request->command.lun = qemu_get_ubyte(f);
    request->command.cdb_length = qemu_get_ubyte(f);
    request->command.direction = qemu_get_ubyte(f);
    qemu_get_buffer(f, request->command.cdb,
                    sizeof(request->command.cdb));
    request->command.transfer_length = qemu_get_be64(f);
    request->transferred = qemu_get_be64(f);
    request->segment_index = qemu_get_be16(f);
    request->segment_offset = qemu_get_be32(f);
    request->dma_failed = qemu_get_ubyte(f);
    request->overrun = version >= 2 && qemu_get_ubyte(f);
    if (request->command.segment_count > ISP12160_SCSI_MAX_SEGMENTS) {
        goto invalid;
    }
    if (request->command.segment_count) {
        request->segments = g_new0(ISP12160IOCBSegment,
                                   request->command.segment_count);
    }
    for (i = 0; i < request->command.segment_count; i++) {
        request->segments[i].address = qemu_get_be64(f);
        request->segments[i].length = qemu_get_be32(f);
    }
    if (qemu_file_get_error(f) ||
        !isp12160_scsi_loaded_request_valid(request, sreq) ||
        s->active_request_count >= ISP12160_SCSI_MAX_OUTSTANDING ||
        !s->response_queue.valid ||
        s->pending_status_count + s->active_request_count + 1U >
        isp12160_response_free(s) ||
        isp12160_scsi_handle_active(s, request->command.handle)) {
        goto invalid;
    }

    request->sreq = scsi_req_ref(sreq);
    sreq->residual = sreq->cmd.xfer -
                     MIN(sreq->cmd.xfer, request->transferred);
    QTAILQ_INSERT_TAIL(&s->active_requests, request, next);
    s->active_request_count++;
    return request;

invalid:
    qemu_file_set_error(f, -EINVAL);
    g_free(request->segments);
    request->segments = NULL;

    /*
     * load_request cannot reject a request.  Retain an inert HBA object for
     * cancellation during migration teardown.
     */
    request->migration_invalid = true;
    request->sreq = scsi_req_ref(sreq);
    QTAILQ_INSERT_TAIL(&s->active_requests, request, next);
    s->active_request_count++;
    return request;
}

static const SCSIBusInfo isp12160_scsi_bus_info = {
    .tcq = true,
    .wide_parallel = true,
    .max_channel = 1,
    .max_target = 15,
    .max_lun = 7,
    .transfer_data = isp12160_scsi_transfer_data,
    .fail = isp12160_scsi_command_failed,
    .complete = isp12160_scsi_command_complete,
    .cancel = isp12160_scsi_request_cancelled,
    .save_request = isp12160_scsi_save_request,
    .load_request = isp12160_scsi_load_request,
};

static void isp12160_host_command_write(ISP12160State *s, uint16_t value)
{
    switch (value) {
    case ISP12160_HC_RESET_RISC:
    case ISP12160_HC_RESET_RELEASE_DISABLE:
        isp12160_reset_risc(s);
        break;

    case ISP12160_HC_PAUSE_RISC:
        s->risc_paused = true;
        break;

    case ISP12160_HC_RELEASE_RISC:
        s->risc_paused = false;
        if (s->mailbox_pending) {
            qemu_bh_schedule(s->mailbox_bh);
        }
        isp12160_scsi_schedule_queue(s);
        break;

    case ISP12160_HC_SET_HOST_INT:
        /*
         * A SCSI mailbox completion owns all eight mailbox words until the
         * guest releases the semaphore.  Mailbox-word writes are already
         * ignored during that interval; accepting SET_HOST_INT here would
         * relatch the stale completion as a new command and destroy it.
         */
        if (s->mailbox_pending ||
            (isp12160_has_scsi(s) &&
             (s->semaphore & ISP12160_SEMAPHORE_LOCK))) {
            break;
        }
        memcpy(s->pending_mailbox, s->mailbox,
               sizeof(s->pending_mailbox));
        s->mailbox[0] = ISP12160_MBS_BUSY;
        s->mailbox_pending = true;
        s->mailbox_staging = false;
        s->istatus |= ISP12160_ISTATUS_PCI_INT;
        qemu_bh_schedule(s->mailbox_bh);
        isp12160_update_irq(s);
        break;

    case ISP12160_HC_CLEAR_HOST_INT:
        s->istatus &= ~ISP12160_ISTATUS_PCI_INT;
        isp12160_update_irq(s);
        break;

    case ISP12160_HC_CLEAR_RISC_INT:
        s->istatus &= ~ISP12160_ISTATUS_RISC_INT;
        s->irq_ack_pending = false;
        if (s->response_irq_unobserved) {
            s->istatus |= ISP12160_ISTATUS_RISC_INT;
        }
        isp12160_update_irq(s);
        if (s->mailbox_pending) {
            /* The handler still writes the semaphore after the clear. */
            timer_mod(s->mailbox_timer,
                      qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
                      ISP12160_MAILBOX_ANSWER_NS);
        }
        isp12160_scsi_schedule_queue(s);
        break;

    case ISP12160_HC_DISABLE_BIOS:
        /* There is no option ROM in mailbox; retain only the command latch. */
        break;

    default:
        /* Unsupported host commands are ignored. */
        break;
    }
}

static uint64_t isp12160_register_read(void *opaque, hwaddr address,
                                       unsigned int size)
{
    ISP12160State *s = opaque;

    (void)size;

    if (address >= ISP12160_REG_MAILBOX0 &&
        address < ISP12160_REG_MAILBOX0 + ISP12160_MAILBOX_BYTES) {
        unsigned int index = (address - ISP12160_REG_MAILBOX0) / 2;

        /*
         * A staged command or a latched completion owns the mailbox words,
         * except that 4 and 5 stay the request-queue out-pointer and the
         * response-queue in-pointer: a completion returns only its own
         * output mailboxes (mb0-2 for START QUEUE; FreeBSD stable/12 isp.c
         * mbpscsi[], isp_intr_mbox()), and interrupt handlers read the
         * in-pointer before the semaphore (isp_intr_respq(); AIX 5L
         * ql1xxxdd q1xxxisr, which resets the adapter when it goes back).
         */
        if (s->mailbox_staging ||
            ((s->semaphore & ISP12160_SEMAPHORE_LOCK) &&
             !(index == 4 && s->request_queue.valid) &&
             !(index == 5 && s->response_queue.valid))) {
            return s->mailbox[index];
        }
        if (!s->mailbox_staging && index == 4 &&
            s->request_queue.valid) {
            return s->request_queue.consumer;
        }
        if (!s->mailbox_staging && index == 5 &&
            s->response_queue.valid) {
            s->response_irq_unobserved = false;
            return s->response_queue.producer;
        }
        return s->mailbox[index];
    }

    switch (address) {
    case ISP12160_REG_CFG1:
        return s->cfg1;
    case ISP12160_REG_ICTRL:
        return s->ictrl;
    case ISP12160_REG_ISTATUS:
        return s->istatus;
    case ISP12160_REG_SEMAPHORE:
        return s->semaphore;
    case ISP12160_REG_HOST_COMMAND:
        /*
         * A read returns status, not the command (OpenBSD qlwreg.h):
         * HP-UX 11i v1.5's qlisp (qlisp_init_reset_card) writes reset and
         * release RISC, then waits up to 5 s for bit 12 to clear and else
         * fails "initialization failed reset".
         */
        if (s->cfg1 & ISP12160_CFG1_BANK_MASK) {
            return 0;
        }
        return (s->mailbox_pending ? ISP12160_HC_STATUS_HOST_INT : 0) |
               (s->risc_paused ? ISP12160_HC_STATUS_PAUSED : 0);

    case ISP12160_REG_ID_LOW:
    case ISP12160_REG_ID_HIGH:
    case ISP12160_REG_CFG0:
    case ISP12160_REG_NVRAM:
    default:
        /*
         * ID, CFG0, NVRAM, and all remaining register blocks are not
         * implemented; reads return zero.
         */
        return 0;
    }
}

static void isp12160_register_write(void *opaque, hwaddr address,
                                    uint64_t data, unsigned int size)
{
    ISP12160State *s = opaque;
    uint16_t value = data;

    (void)size;

    if (address >= ISP12160_REG_MAILBOX0 &&
        address < ISP12160_REG_MAILBOX0 + ISP12160_MAILBOX_BYTES) {
        unsigned int index = (address - ISP12160_REG_MAILBOX0) / 2;

        if (isp12160_has_scsi(s) &&
            (s->mailbox_pending ||
             (s->semaphore & ISP12160_SEMAPHORE_LOCK))) {
            return;
        }
        if (index == 0 && isp12160_has_queues(s)) {
            s->mailbox_staging = true;
        }
        if (!s->mailbox_staging && index == 4 &&
            s->request_queue.valid) {
            bool accepted = value < s->request_queue.count &&
                (!isp12160_has_scsi(s) ||
                 isp12160_scsi_request_producer_valid(s, value));

            trace_isp12160_queue_index(s, 0, value, accepted,
                                       s->request_queue.producer,
                                       s->request_queue.consumer);
            if (accepted) {
                s->request_queue.producer = value;
                isp12160_scsi_schedule_queue(s);
            }
            return;
        }
        if (!s->mailbox_staging && index == 5 &&
            s->response_queue.valid) {
            bool accepted = value < s->response_queue.count &&
                (!isp12160_has_scsi(s) ||
                 isp12160_scsi_response_consumer_valid(s, value));

            trace_isp12160_queue_index(s, 1, value, accepted,
                                       s->response_queue.producer,
                                       s->response_queue.consumer);
            if (accepted) {
                s->response_queue.consumer = value;
                isp12160_scsi_schedule_queue(s);
            }
            return;
        }
        s->mailbox[index] = value;
        return;
    }

    switch (address) {
    case ISP12160_REG_CFG1:
        s->cfg1 = value;
        break;

    case ISP12160_REG_ICTRL:
        if (value & ISP12160_ICTRL_RESET) {
            /* Complete the mailbox soft-reset handshake immediately. */
            isp12160_reset_state(s);
            break;
        }
        s->ictrl = value & (ISP12160_ICTRL_ENABLE_INT |
                            ISP12160_ICTRL_ENABLE_RISC);
        isp12160_update_irq(s);
        break;

    case ISP12160_REG_SEMAPHORE:
        s->semaphore = value & ISP12160_SEMAPHORE_LOCK;
        if (!(s->semaphore & ISP12160_SEMAPHORE_LOCK)) {
            if (s->istatus & ISP12160_ISTATUS_RISC_INT) {
                s->irq_ack_pending = true;
            }
            isp12160_scsi_schedule_queue(s);
        }
        break;

    case ISP12160_REG_HOST_COMMAND:
        /* The other banks show SCSI and DMA registers at 80h to FFh. */
        if (!(s->cfg1 & ISP12160_CFG1_BANK_MASK)) {
            isp12160_host_command_write(s, value);
        }
        break;

    default:
        /*
         * NVRAM, flash, GPIO, queue, and SCSI register blocks are not
         * implemented; writes are ignored.
         */
        break;
    }
}

static const MemoryRegionOps isp12160_register_ops = {
    .read = isp12160_register_read,
    .write = isp12160_register_write,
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

static void isp12160_write_config(PCIDevice *pdev, uint32_t address,
                                  uint32_t value, int length)
{
    ISP12160State *s = ISP12160_MAILBOX(pdev);
    bool bus_master = pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER;

    pci_default_write_config(pdev, address, value, length);
    if (isp12160_has_scsi(s) && !bus_master &&
        (pdev->config[PCI_COMMAND] & PCI_COMMAND_MASTER)) {
        s->dma_stalled = false;
        isp12160_scsi_schedule_queue(s);
    }
}

static void isp12160_reset(DeviceState *dev)
{
    ISP12160State *s = ISP12160_MAILBOX(dev);

    isp12160_reset_state(s);
    memset(s->risc_ram, 0, sizeof(s->risc_ram));
}

static bool isp12160_queue_state_valid(const ISP12160QueueState *queue)
{
    if (!queue->valid) {
        return !queue->base && !queue->count && !queue->producer &&
               !queue->consumer && !queue->a64;
    }

    return queue->count >= ISP12160_QUEUE_MIN_ENTRIES &&
           queue->producer < queue->count &&
           queue->consumer < queue->count &&
           isp12160_queue_span_valid(queue->base, queue->count, queue->a64);
}

static bool isp12160_scsi_completion_valid(uint16_t completion)
{
    switch (completion) {
    case ISP12160_IOCB_CS_COMPLETE:
    case ISP12160_IOCB_CS_INCOMPLETE:
    case ISP12160_IOCB_CS_DMA_ERROR:
    case ISP12160_IOCB_CS_TRANSPORT_ERROR:
    case ISP12160_IOCB_CS_RESET:
    case ISP12160_IOCB_CS_ABORTED:
    case ISP12160_IOCB_CS_TIMEOUT:
    case ISP12160_IOCB_CS_DATA_OVERRUN:
    case ISP12160_IOCB_CS_DATA_UNDERRUN:
    case ISP12160_IOCB_CS_INVALID_ENTRY_TYPE:
        return true;
    default:
        return false;
    }
}

static bool isp12160_scsi_bytes_zero(const uint8_t *bytes, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++) {
        if (bytes[i]) {
            return false;
        }
    }
    return true;
}

static bool isp12160_scsi_status_entry_valid(const uint8_t *entry)
{
    uint16_t state_flags = lduw_le_p(entry + 12);
    uint16_t sense_length = lduw_le_p(entry + 18);
    uint16_t completion = lduw_le_p(entry + 10);
    uint32_t residual = ldl_le_p(entry + 20);

    return entry[0] == ISP12160_IOCB_STATUS_TYPE && entry[1] == 1 &&
           !entry[2] && !entry[3] && lduw_le_p(entry + 8) <= UINT8_MAX &&
           isp12160_scsi_completion_valid(completion) &&
           !(state_flags & ~ISP12160_IOCB_STATE_FLAGS_MASK) &&
           !lduw_le_p(entry + 14) && !lduw_le_p(entry + 16) &&
           sense_length <= ISP12160_IOCB_SENSE_BYTES &&
           isp12160_scsi_bytes_zero(entry + 24, 8) &&
           isp12160_scsi_bytes_zero(
               entry + 32 + sense_length,
               ISP12160_IOCB_SENSE_BYTES - sense_length) &&
           (!!sense_length ==
            !!(state_flags & ISP12160_IOCB_SF_GOT_SENSE)) &&
           (!sense_length ||
            (state_flags & ISP12160_IOCB_SF_GOT_STATUS)) &&
           (!lduw_le_p(entry + 8) ||
            (state_flags & ISP12160_IOCB_SF_GOT_STATUS)) &&
           (completion != ISP12160_IOCB_CS_COMPLETE || !residual) &&
           (!(state_flags & ISP12160_IOCB_SF_TRANSFER_COMPLETE) ||
            !residual);
}

static bool isp12160_scsi_pending_state_valid(const ISP12160State *s)
{
    bool occupied[ISP12160_SCSI_MAX_OUTSTANDING] = { false };
    unsigned int i;

    if (s->pending_status_head >= ISP12160_SCSI_MAX_OUTSTANDING ||
        s->pending_status_count > ISP12160_SCSI_MAX_OUTSTANDING ||
        s->active_request_count > ISP12160_SCSI_MAX_OUTSTANDING) {
        return false;
    }
    for (i = 0; i < s->pending_status_count; i++) {
        unsigned int index = (s->pending_status_head + i) %
                             ISP12160_SCSI_MAX_OUTSTANDING;

        occupied[index] = true;
        if (!isp12160_scsi_status_entry_valid(s->pending_status[index])) {
            return false;
        }
    }
    for (i = 0; i < ISP12160_SCSI_MAX_OUTSTANDING; i++) {
        if (!occupied[i] &&
            !isp12160_scsi_bytes_zero(s->pending_status[i],
                                    ISP12160_IOCB_ENTRY_BYTES)) {
            return false;
        }
    }
    if (s->pending_status_count && !s->response_queue.valid) {
        return false;
    }
    return !s->response_queue.valid ||
           s->pending_status_count <= isp12160_response_free(s);
}

static int isp12160_scsi_pre_save(void *opaque)
{
    ISP12160State *s = opaque;
    ISP12160SCSIRequest *request;

    QTAILQ_FOREACH(request, &s->active_requests, next) {
        if (request->migration_invalid || !request->sreq ||
            request->sreq->hba_private != request) {
            return -EINVAL;
        }
    }

    if (s->resetting || !isp12160_scsi_pending_state_valid(s) ||
        s->active_request_count + s->pending_status_count >
        ISP12160_SCSI_MAX_OUTSTANDING ||
        (s->response_queue.valid &&
         s->active_request_count + s->pending_status_count >
         isp12160_response_free(s))) {
        return -EINVAL;
    }
    return 0;
}

static int isp12160_post_load(void *opaque, int version_id)
{
    ISP12160State *s = opaque;

    (void)version_id;

    /* Older versions set it when the image was loaded, not started. */
    s->native_firmware &= s->risc_running;

    if ((s->variant != ISP12160_VARIANT_MAILBOX &&
         s->variant != ISP12160_VARIANT_QUEUE &&
         s->variant != ISP12160_VARIANT_SCSI) ||
        s->ictrl & ~(ISP12160_ICTRL_ENABLE_INT |
                     ISP12160_ICTRL_ENABLE_RISC) ||
        s->istatus & ~(ISP12160_ISTATUS_PCI_INT |
                       ISP12160_ISTATUS_RISC_INT) ||
        s->semaphore & ~ISP12160_SEMAPHORE_LOCK ||
        (s->mailbox_pending && s->mailbox_staging) ||
        ((s->istatus & ISP12160_ISTATUS_PCI_INT) &&
         !s->mailbox_pending) ||
        (s->irq_ack_pending &&
         !(s->istatus & ISP12160_ISTATUS_RISC_INT)) ||
        (s->response_irq_unobserved &&
         (!isp12160_has_scsi(s) || !s->response_queue.valid ||
          !(s->istatus & ISP12160_ISTATUS_RISC_INT)))) {
        return -EINVAL;
    }

    if (isp12160_has_scsi(s) && !isp12160_scsi_pending_state_valid(s)) {
        return -EINVAL;
    }

    if (s->variant == ISP12160_VARIANT_MAILBOX) {
        if (!isp12160_queue_state_valid(&s->request_queue) ||
            !isp12160_queue_state_valid(&s->response_queue) ||
            s->request_queue.valid || s->response_queue.valid) {
            return -EINVAL;
        }
    } else {
        if (!isp12160_queue_state_valid(&s->request_queue) ||
            !isp12160_queue_state_valid(&s->response_queue) ||
            ((s->request_queue.valid || s->response_queue.valid) &&
             !s->risc_running)) {
            return -EINVAL;
        }
        if (!s->mailbox_staging &&
            !(s->semaphore & ISP12160_SEMAPHORE_LOCK)) {
            if (s->request_queue.valid) {
                s->mailbox[4] = s->request_queue.consumer;
            }
            if (s->response_queue.valid) {
                s->mailbox[5] = s->response_queue.producer;
            }
        }
    }

    if (s->mailbox_pending) {
        qemu_bh_schedule(s->mailbox_bh);
    }
    isp12160_scsi_schedule_queue(s);
    isp12160_update_irq(s);
    return 0;
}

static const VMStateDescription vmstate_isp12160_mailbox = {
    .name = TYPE_ISP12160_MAILBOX,
    .version_id = 5,
    .minimum_version_id = 1,
    .post_load = isp12160_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, ISP12160State),
        VMSTATE_UINT16_EQUAL(variant, ISP12160State),
        VMSTATE_UINT16(cfg1, ISP12160State),
        VMSTATE_UINT16(ictrl, ISP12160State),
        VMSTATE_UINT16(istatus, ISP12160State),
        VMSTATE_UINT16(semaphore, ISP12160State),
        VMSTATE_UNUSED(2),
        VMSTATE_UINT16_ARRAY(mailbox, ISP12160State,
                             ISP12160_MAILBOX_COUNT),
        VMSTATE_UINT16_ARRAY(pending_mailbox, ISP12160State,
                             ISP12160_MAILBOX_COUNT),
        VMSTATE_UNUSED(12),
        VMSTATE_BOOL(risc_running, ISP12160State),
        VMSTATE_BOOL(risc_paused, ISP12160State),
        VMSTATE_BOOL(mailbox_pending, ISP12160State),
        VMSTATE_UNUSED_V(2, 8),
        VMSTATE_UNUSED_V(3, 4),
        VMSTATE_BOOL_V(native_firmware, ISP12160State, 2),
        VMSTATE_BOOL_V(irq_ack_pending, ISP12160State, 2),
        VMSTATE_UINT16_ARRAY_V(target_flags, ISP12160State,
                               ISP12160_TARGET_SLOTS, 4),
        VMSTATE_UINT16_ARRAY_V(target_sync, ISP12160State,
                               ISP12160_TARGET_SLOTS, 4),
        VMSTATE_UINT16_ARRAY_V(target_ppr, ISP12160State,
                               ISP12160_TARGET_SLOTS, 4),
        VMSTATE_UINT16_ARRAY_V(risc_ram, ISP12160State,
                               ISP12160_RISC_WORDS, 5),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_isp12160_queue = {
    .name = TYPE_ISP12160_QUEUE,
    .version_id = 5,
    .minimum_version_id = 1,
    .post_load = isp12160_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, ISP12160State),
        VMSTATE_UINT16_EQUAL(variant, ISP12160State),
        VMSTATE_UINT16(cfg1, ISP12160State),
        VMSTATE_UINT16(ictrl, ISP12160State),
        VMSTATE_UINT16(istatus, ISP12160State),
        VMSTATE_UINT16(semaphore, ISP12160State),
        VMSTATE_UNUSED(2),
        VMSTATE_UINT16_ARRAY(mailbox, ISP12160State,
                             ISP12160_MAILBOX_COUNT),
        VMSTATE_UINT16_ARRAY(pending_mailbox, ISP12160State,
                             ISP12160_MAILBOX_COUNT),
        VMSTATE_UNUSED(12),
        VMSTATE_BOOL(risc_running, ISP12160State),
        VMSTATE_BOOL(risc_paused, ISP12160State),
        VMSTATE_BOOL(mailbox_pending, ISP12160State),
        VMSTATE_UINT64(request_queue.base, ISP12160State),
        VMSTATE_UINT16(request_queue.count, ISP12160State),
        VMSTATE_UINT16(request_queue.producer, ISP12160State),
        VMSTATE_UINT16(request_queue.consumer, ISP12160State),
        VMSTATE_BOOL(request_queue.valid, ISP12160State),
        VMSTATE_BOOL(request_queue.a64, ISP12160State),
        VMSTATE_UINT64(response_queue.base, ISP12160State),
        VMSTATE_UINT16(response_queue.count, ISP12160State),
        VMSTATE_UINT16(response_queue.producer, ISP12160State),
        VMSTATE_UINT16(response_queue.consumer, ISP12160State),
        VMSTATE_BOOL(response_queue.valid, ISP12160State),
        VMSTATE_BOOL(response_queue.a64, ISP12160State),
        VMSTATE_BOOL(mailbox_staging, ISP12160State),
        VMSTATE_UNUSED_V(2, 8),
        VMSTATE_UNUSED_V(3, 4),
        VMSTATE_BOOL_V(native_firmware, ISP12160State, 2),
        VMSTATE_BOOL_V(irq_ack_pending, ISP12160State, 2),
        VMSTATE_UINT16_ARRAY_V(target_flags, ISP12160State,
                               ISP12160_TARGET_SLOTS, 4),
        VMSTATE_UINT16_ARRAY_V(target_sync, ISP12160State,
                               ISP12160_TARGET_SLOTS, 4),
        VMSTATE_UINT16_ARRAY_V(target_ppr, ISP12160State,
                               ISP12160_TARGET_SLOTS, 4),
        VMSTATE_UINT16_ARRAY_V(risc_ram, ISP12160State,
                               ISP12160_RISC_WORDS, 5),
        VMSTATE_END_OF_LIST()
    },
};

static const VMStateDescription vmstate_isp12160_scsi = {
    .name = TYPE_ISP12160_SCSI,
    .version_id = 6,
    .minimum_version_id = 1,
    .pre_save = isp12160_scsi_pre_save,
    .post_load = isp12160_post_load,
    .fields = (const VMStateField[]) {
        VMSTATE_PCI_DEVICE(parent_obj, ISP12160State),
        VMSTATE_UINT16_EQUAL(variant, ISP12160State),
        VMSTATE_UINT16(cfg1, ISP12160State),
        VMSTATE_UINT16(ictrl, ISP12160State),
        VMSTATE_UINT16(istatus, ISP12160State),
        VMSTATE_UINT16(semaphore, ISP12160State),
        VMSTATE_UNUSED(2),
        VMSTATE_UINT16_ARRAY(mailbox, ISP12160State,
                             ISP12160_MAILBOX_COUNT),
        VMSTATE_UINT16_ARRAY(pending_mailbox, ISP12160State,
                             ISP12160_MAILBOX_COUNT),
        VMSTATE_UNUSED(12),
        VMSTATE_BOOL(risc_running, ISP12160State),
        VMSTATE_BOOL(risc_paused, ISP12160State),
        VMSTATE_BOOL(mailbox_pending, ISP12160State),
        VMSTATE_UINT64(request_queue.base, ISP12160State),
        VMSTATE_UINT16(request_queue.count, ISP12160State),
        VMSTATE_UINT16(request_queue.producer, ISP12160State),
        VMSTATE_UINT16(request_queue.consumer, ISP12160State),
        VMSTATE_BOOL(request_queue.valid, ISP12160State),
        VMSTATE_BOOL(request_queue.a64, ISP12160State),
        VMSTATE_UINT64(response_queue.base, ISP12160State),
        VMSTATE_UINT16(response_queue.count, ISP12160State),
        VMSTATE_UINT16(response_queue.producer, ISP12160State),
        VMSTATE_UINT16(response_queue.consumer, ISP12160State),
        VMSTATE_BOOL(response_queue.valid, ISP12160State),
        VMSTATE_BOOL(response_queue.a64, ISP12160State),
        VMSTATE_BOOL(mailbox_staging, ISP12160State),
        VMSTATE_UINT8_2DARRAY(pending_status, ISP12160State,
                              ISP12160_SCSI_MAX_OUTSTANDING,
                              ISP12160_IOCB_ENTRY_BYTES),
        VMSTATE_UINT16(pending_status_head, ISP12160State),
        VMSTATE_UINT16(pending_status_count, ISP12160State),
        VMSTATE_BOOL(dma_stalled, ISP12160State),
        VMSTATE_UNUSED_V(2, 8),
        VMSTATE_UNUSED_V(4, 4),
        VMSTATE_BOOL_V(native_firmware, ISP12160State, 2),
        VMSTATE_BOOL_V(irq_ack_pending, ISP12160State, 2),
        VMSTATE_BOOL_V(response_irq_unobserved, ISP12160State, 3),
        VMSTATE_UINT16_ARRAY_V(target_flags, ISP12160State,
                               ISP12160_TARGET_SLOTS, 5),
        VMSTATE_UINT16_ARRAY_V(target_sync, ISP12160State,
                               ISP12160_TARGET_SLOTS, 5),
        VMSTATE_UINT16_ARRAY_V(target_ppr, ISP12160State,
                               ISP12160_TARGET_SLOTS, 5),
        VMSTATE_UINT16_ARRAY_V(risc_ram, ISP12160State,
                               ISP12160_RISC_WORDS, 6),
        VMSTATE_TIMER_PTR_V(task_end_timer, ISP12160State, 6),
        VMSTATE_END_OF_LIST()
    },
};

static void isp12160_realize(PCIDevice *pdev, Error **errp)
{
    ISP12160State *s = ISP12160_MAILBOX(pdev);

    /*
     * PCI 2.1 with the cache commands, at 66 MHz; PCI PM 1.0 with D0 and D3
     * only (ISP12160A data sheet, pp. 1-2).  No QLogic document gives the
     * configuration registers: status 02B0h and the capability's place at 44h
     * are what captures of revision 06h functions show.
     */
    pci_init_pci22_config(pdev, PCI_COMMAND_IO | PCI_COMMAND_MEMORY |
                          PCI_COMMAND_MASTER | PCI_COMMAND_INVALIDATE |
                          PCI_COMMAND_PARITY | PCI_COMMAND_SERR, 0xff);
    pci_set_word(pdev->config + PCI_STATUS, PCI_STATUS_66MHZ |
                 PCI_STATUS_FAST_BACK | PCI_STATUS_DEVSEL_MEDIUM);
    if (pci_pm_init(pdev, ISP12160_PM_CAP, errp) < 0) {
        return;
    }
    pci_set_word(pdev->config + ISP12160_PM_CAP + PCI_PM_PMC, 1);
    pci_set_word(pdev->wmask + ISP12160_PM_CAP + PCI_PM_CTRL,
                 PCI_PM_CTRL_STATE_MASK);
    pci_config_set_interrupt_pin(pdev->config, 1);

    pci_set_word(pdev->config + PCI_SUBSYSTEM_VENDOR_ID,
                 ISP12160_PCI_VENDOR_ID);
    pci_set_word(pdev->config + PCI_SUBSYSTEM_ID, 0x0007);

    memory_region_init_io(&s->registers, OBJECT(s), &isp12160_register_ops,
                          s, "isp12160-registers", ISP12160_MMIO_BAR_SIZE);
    memory_region_init_alias(&s->io_bar, OBJECT(s), "isp12160-io",
                             &s->registers, 0, ISP12160_REG_SIZE);
    memory_region_init_alias(&s->mmio_bar, OBJECT(s), "isp12160-mmio",
                             &s->registers, 0, ISP12160_MMIO_BAR_SIZE);
    pci_register_bar(pdev, 0, PCI_BASE_ADDRESS_SPACE_IO, &s->io_bar);
    pci_register_bar(pdev, 1,
                     PCI_BASE_ADDRESS_SPACE_MEMORY |
                     PCI_BASE_ADDRESS_MEM_TYPE_32,
                     &s->mmio_bar);

    s->mailbox_bh = aio_bh_new_guarded(qemu_get_aio_context(),
                                       isp12160_mailbox_bh, s,
                                       &DEVICE(pdev)->mem_reentrancy_guard);
    s->mailbox_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL,
                                    isp12160_mailbox_timer, s);
    if (isp12160_has_scsi(s)) {
        s->queue_bh = aio_bh_new_guarded(
            qemu_get_aio_context(), isp12160_scsi_queue_bh, s,
            &DEVICE(pdev)->mem_reentrancy_guard);
        s->task_end_timer = timer_new_ns(QEMU_CLOCK_VIRTUAL,
                                         isp12160_scsi_task_end, s);
        /*
         * The board's own adapter keeps the bus name that existing command
         * lines use; an adapter added with -device takes the usual one.
         */
        scsi_bus_init_named(&s->scsi_bus, sizeof(s->scsi_bus), DEVICE(pdev),
                            &isp12160_scsi_bus_info,
                            s->board_bus_name ? "isp12160-scsi.0" : NULL);
    }
    isp12160_reset_state(s);
}

static void isp12160_exit(PCIDevice *pdev)
{
    ISP12160State *s = ISP12160_MAILBOX(pdev);

    isp12160_scsi_reset_transport(s);
    pci_set_irq(pdev, false);
    if (s->queue_bh) {
        qemu_bh_delete(s->queue_bh);
        s->queue_bh = NULL;
        timer_free(s->task_end_timer);
        s->task_end_timer = NULL;
    }
    timer_free(s->mailbox_timer);
    s->mailbox_timer = NULL;
    qemu_bh_delete(s->mailbox_bh);
    s->mailbox_bh = NULL;
}

static void isp12160_mailbox_instance_init(Object *obj)
{
    ISP12160State *s = ISP12160_MAILBOX(obj);

    s->variant = ISP12160_VARIANT_MAILBOX;
    QTAILQ_INIT(&s->active_requests);
}

static void isp12160_queue_instance_init(Object *obj)
{
    ISP12160State *s = ISP12160_MAILBOX(obj);

    s->variant = ISP12160_VARIANT_QUEUE;
}

static void isp12160_scsi_instance_init(Object *obj)
{
    ISP12160State *s = ISP12160_MAILBOX(obj);

    s->variant = ISP12160_VARIANT_SCSI;
}

static void isp12160_mailbox_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    PCIDeviceClass *pc = PCI_DEVICE_CLASS(klass);

    (void)data;

    pc->realize = isp12160_realize;
    pc->exit = isp12160_exit;
    pc->config_write = isp12160_write_config;
    pc->vendor_id = ISP12160_PCI_VENDOR_ID;
    pc->device_id = ISP12160_PCI_DEVICE_ID;
    pc->revision = 0x06;
    pc->class_id = PCI_CLASS_STORAGE_SCSI;
    pc->subsystem_vendor_id = ISP12160_PCI_VENDOR_ID;
    pc->subsystem_id = 0x0007;
    pc->romfile = NULL;

    dc->desc = "QEMU ISP12160 mailbox core";
    dc->user_creatable = false;
    dc->hotpluggable = false;
    dc->vmsd = &vmstate_isp12160_mailbox;
    device_class_set_legacy_reset(dc, isp12160_reset);
    set_bit(DEVICE_CATEGORY_STORAGE, dc->categories);
}

static const TypeInfo isp12160_mailbox_info = {
    .name = TYPE_ISP12160_MAILBOX,
    .parent = TYPE_PCI_DEVICE,
    .instance_size = sizeof(ISP12160State),
    .instance_init = isp12160_mailbox_instance_init,
    .class_init = isp12160_mailbox_class_init,
    .interfaces = (const InterfaceInfo[]) {
        { INTERFACE_CONVENTIONAL_PCI_DEVICE },
        { },
    },
};

static void isp12160_queue_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    (void)data;
    dc->desc = "QEMU ISP12160 queue-configuration core";
    dc->user_creatable = false;
    dc->hotpluggable = false;
    dc->vmsd = &vmstate_isp12160_queue;
}

static const TypeInfo isp12160_queue_info = {
    .name = TYPE_ISP12160_QUEUE,
    .parent = TYPE_ISP12160_MAILBOX,
    .instance_init = isp12160_queue_instance_init,
    .class_init = isp12160_queue_class_init,
};

static const Property isp12160_scsi_properties[] = {
    DEFINE_PROP_BOOL("x-board-bus-name", ISP12160State, board_bus_name, false),
};

static void isp12160_scsi_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    (void)data;
    device_class_set_props(dc, isp12160_scsi_properties);
    dc->desc = "QEMU ISP12160 SCSI controller";
    dc->user_creatable = true;
    dc->hotpluggable = false;
    dc->vmsd = &vmstate_isp12160_scsi;
}

static const TypeInfo isp12160_scsi_info = {
    .name = TYPE_ISP12160_SCSI,
    .parent = TYPE_ISP12160_QUEUE,
    .instance_init = isp12160_scsi_instance_init,
    .class_init = isp12160_scsi_class_init,
};

static void isp12160_register_types(void)
{
    type_register_static(&isp12160_mailbox_info);
    type_register_static(&isp12160_queue_info);
    type_register_static(&isp12160_scsi_info);
}

type_init(isp12160_register_types)
