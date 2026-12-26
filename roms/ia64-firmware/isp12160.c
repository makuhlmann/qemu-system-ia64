/*
 * QLogic ISP12160 host adapter: firmware-side transport.
 *
 * The i2000 carries this adapter where our machine has carried an LSI
 * 53c895a, so the firmware needs to read a boot disk through it.  The
 * adapter is driven the way its RISC engine expects: a mailbox handshake
 * brings the processor up, two rings in host memory carry work to it and
 * status back, and each request is one command IOCB naming a target, a CDB
 * and a data segment.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "fw-base.h"
#include "fw-isp12160.h"
#include "fw-services.h"
#include "fw-storage.h"
#include "hw/scsi/isp12160_abi.h"

/*
 * Ring geometry.  Two entries is the architectural minimum and the
 * firmware issues one request at a time, but a slightly longer ring costs
 * nothing and leaves room for the response to trail the request.
 */
#define ISP_QUEUE_ENTRIES     8U
#define ISP_QUEUE_BYTES       (ISP_QUEUE_ENTRIES * ISP12160_QUEUE_ENTRY_BYTES)

/*
 * Waits are bounded in time, read from the ITC, not in poll iterations.
 * The adapter finishes a mailbox command and a command IOCB on its own
 * schedule -- on QEMU, in the main loop once the block layer has the data --
 * so an iteration count ends after however long the host takes to spin it,
 * which on a loaded host is shorter than a disk read.  The bounds are the
 * LSI transport's: 30 s for a command that moves data (lsi_run_scsi_script)
 * and 10 s for control traffic (the target reset in legacy_io.c).  The ITC
 * rate is calibrated first thing in firmware_main, before storage bring-up
 * can reach this driver, so no spin-count fallback is needed.
 */
#define ISP_MAILBOX_TIMEOUT_US   10000000ULL
#define ISP_COMMAND_TIMEOUT_US   30000000ULL

typedef struct {
    UINT8 RequestRing[ISP_QUEUE_BYTES];
    UINT8 ResponseRing[ISP_QUEUE_BYTES];
    UINT64 MmioBase;
    PCI_DEVICE_LOCATION Location;
    UINT16 RequestProducer;
    UINT16 ResponseConsumer;
} __attribute__((aligned(64))) ISP_ADAPTER;

static ISP_ADAPTER mIsps[ISP12160_MAX_ADAPTERS];
static UINT8 mIspToken[ISP12160_QEMU_TOKEN_WORDS * 2]
    __attribute__((aligned(8)));

/* The adapter the register accessors and ring helpers work on. */
static ISP_ADAPTER *mIsp;
static UINTN mIspCount;
static UINT32 mIspHandle;
static BOOLEAN mIspTried;

/* The adapter's identity on the bus. */
#define FW_PCI_ISP12160_ID    0x12161077U

/* Little-endian stores, byte at a time so ring entries need no alignment. */
static void isp_store16(UINT8 *Pointer, UINT16 Value)
{
    Pointer[0] = (UINT8)Value;
    Pointer[1] = (UINT8)(Value >> 8);
}

static void isp_store32(UINT8 *Pointer, UINT32 Value)
{
    isp_store16(Pointer, (UINT16)Value);
    isp_store16(Pointer + 2, (UINT16)(Value >> 16));
}

static UINT16 isp_load16(const UINT8 *Pointer)
{
    return (UINT16)((UINT16)Pointer[0] | ((UINT16)Pointer[1] << 8));
}

static volatile UINT16 *isp_reg(UINT32 Offset)
{
    return (volatile UINT16 *)(UINTN)(mIsp->MmioBase + Offset); /* MMIO */
}

static UINT16 isp_read16(UINT32 Offset)
{
    return *isp_reg(Offset);
}

static void isp_write16(UINT32 Offset, UINT16 Value)
{
    *isp_reg(Offset) = Value;
}

static UINT16 isp_mailbox_read(unsigned int Index)
{
    return isp_read16(ISP12160_REG_MAILBOX0 + Index * 2U);
}

static void isp_mailbox_write(unsigned int Index, UINT16 Value)
{
    isp_write16(ISP12160_REG_MAILBOX0 + Index * 2U, Value);
}

static BOOLEAN isp_semaphore_locked(void)
{
    return (isp_read16(ISP12160_REG_SEMAPHORE) &
            ISP12160_SEMAPHORE_LOCK) != 0;
}

/* Has a wait that began at ITC value Start run for Microseconds? */
static BOOLEAN isp_wait_expired(UINT64 Start, UINT64 Microseconds)
{
    return fw_read_itc() - Start >=
           Microseconds * FW_ITC_TICKS_PER_MICROSECOND;
}

/*
 * Run one mailbox command.  The RISC answers by taking the semaphore and
 * leaving its status in mailbox 0; the host releases the semaphore and
 * acknowledges the interrupt before the next command.
 */
static BOOLEAN isp_mailbox_command(const UINT16 *In, unsigned int InCount,
                                   UINT16 *Out, unsigned int OutCount)
{
    UINT16 status;
    UINT64 start;
    unsigned int i;

    if (In == NULL || InCount == 0 || InCount > ISP12160_MAILBOX_COUNT) {
        return 0;
    }

    /*
     * Mailbox 0 goes first: writing the command word is what tells the
     * adapter a command is being staged, and until it does, writes to
     * mailboxes 4 and 5 are queue doorbells rather than command words.
     */
    for (i = 0; i < InCount; i++) {
        isp_mailbox_write(i, In[i]);
    }
    __asm__ __volatile__ ("mf" : : : "memory");
    start = fw_read_itc();
    isp_write16(ISP12160_REG_HOST_COMMAND, ISP12160_HC_SET_HOST_INT);

    while (!isp_semaphore_locked() &&
           !isp_wait_expired(start, ISP_MAILBOX_TIMEOUT_US)) {
    }
    /* Look once more: the answer may have landed as the time ran out. */
    if (!isp_semaphore_locked()) {
        return 0;
    }

    status = isp_mailbox_read(0);
    for (i = 0; i < OutCount && Out != NULL; i++) {
        Out[i] = isp_mailbox_read(i);
    }

    isp_write16(ISP12160_REG_SEMAPHORE, 0);
    isp_write16(ISP12160_REG_HOST_COMMAND, ISP12160_HC_CLEAR_RISC_INT);
    return status == ISP12160_MBS_COMMAND_COMPLETE;
}

/* Split a firmware pointer into the mailbox words an A64 command wants. */
static BOOLEAN isp_dma_mailbox(const VOID *Pointer, UINT16 *Mailbox)
{
    UINTN address = (UINTN)Pointer;

    if (Pointer == NULL || Mailbox == NULL) {
        return 0;
    }
    Mailbox[2] = (UINT16)((address >> 16) & 0xffffU);
    Mailbox[3] = (UINT16)(address & 0xffffU);
    Mailbox[7] = (UINT16)((address >> 32) & 0xffffU);
    Mailbox[6] = (UINT16)((address >> 48) & 0xffffU);
    return 1;
}

/*
 * The device model gates its RISC on an activation token rather than a
 * real QLogic firmware image, which the firmware has no licence to carry.
 * Load the token for the SCSI variant, verify it and start the processor.
 */
static BOOLEAN isp_start_risc(void)
{
    UINT16 mailbox[ISP12160_MAILBOX_COUNT];
    UINT16 out[ISP12160_MAILBOX_COUNT];
    UINT64 start;

    isp_store16(mIspToken + 0, ISP12160_QEMU_SCSI_TOKEN_WORD0);
    isp_store16(mIspToken + 2, ISP12160_QEMU_SCSI_TOKEN_WORD1);
    isp_store16(mIspToken + 4, ISP12160_QEMU_SCSI_TOKEN_WORD2);
    isp_store16(mIspToken + 6, ISP12160_QEMU_SCSI_TOKEN_WORD3);

    isp_write16(ISP12160_REG_HOST_COMMAND, ISP12160_HC_RESET_RISC);
    /* Hold the RISC in reset for 1 ms before releasing it. */
    start = fw_read_itc();
    while (!fw_wait_expired(start, 1000ULL)) {
        (void)isp_read16(ISP12160_REG_ISTATUS);
    }
    isp_write16(ISP12160_REG_HOST_COMMAND, ISP12160_HC_RELEASE_RISC);
    isp_write16(ISP12160_REG_HOST_COMMAND, ISP12160_HC_CLEAR_RISC_INT);
    isp_write16(ISP12160_REG_SEMAPHORE, 0);

    fw_set_mem(mailbox, sizeof(mailbox), 0);
    mailbox[0] = ISP12160_MBC_LOAD_RAM_A64_ROM;
    mailbox[ISP12160_MBOX_RISC_ADDRESS] = ISP12160_QEMU_ACTIVATION_RISC_ADDR;
    mailbox[ISP12160_MBOX_LOAD_WORDS] = ISP12160_QEMU_TOKEN_WORDS;
    if (!isp_dma_mailbox(mIspToken, mailbox) ||
        !isp_mailbox_command(mailbox, ISP12160_MAILBOX_COUNT, NULL, 0)) {
        return 0;
    }

    fw_set_mem(mailbox, sizeof(mailbox), 0);
    mailbox[0] = ISP12160_MBC_VERIFY_CHECKSUM;
    mailbox[ISP12160_MBOX_RISC_ADDRESS] = ISP12160_QEMU_ACTIVATION_RISC_ADDR;
    if (!isp_mailbox_command(mailbox, 2, NULL, 0)) {
        return 0;
    }

    fw_set_mem(mailbox, sizeof(mailbox), 0);
    mailbox[0] = ISP12160_MBC_EXECUTE_FIRMWARE;
    mailbox[ISP12160_MBOX_RISC_ADDRESS] = ISP12160_QEMU_ACTIVATION_RISC_ADDR;
    if (!isp_mailbox_command(mailbox, 2, NULL, 0)) {
        return 0;
    }

    fw_set_mem(mailbox, sizeof(mailbox), 0);
    mailbox[0] = ISP12160_MBC_ABOUT_FIRMWARE;
    return isp_mailbox_command(mailbox, 1, out, ISP12160_MAILBOX_COUNT);
}

static BOOLEAN isp_init_queues(void)
{
    UINT16 mailbox[ISP12160_MAILBOX_COUNT];

    fw_set_mem(mIsp->RequestRing, sizeof(mIsp->RequestRing), 0);
    fw_set_mem(mIsp->ResponseRing, sizeof(mIsp->ResponseRing), 0);
    mIsp->RequestProducer = 0;
    mIsp->ResponseConsumer = 0;

    fw_set_mem(mailbox, sizeof(mailbox), 0);
    mailbox[0] = ISP12160_MBC_INIT_REQUEST_QUEUE_A64;
    mailbox[ISP12160_MBOX_QUEUE_LENGTH] = ISP_QUEUE_ENTRIES;
    mailbox[ISP12160_MBOX_REQUEST_INDEX] = 0;
    if (!isp_dma_mailbox(mIsp->RequestRing, mailbox) ||
        !isp_mailbox_command(mailbox, ISP12160_MAILBOX_COUNT, NULL, 0)) {
        return 0;
    }

    fw_set_mem(mailbox, sizeof(mailbox), 0);
    mailbox[0] = ISP12160_MBC_INIT_RESPONSE_QUEUE_A64;
    mailbox[ISP12160_MBOX_QUEUE_LENGTH] = ISP_QUEUE_ENTRIES;
    mailbox[ISP12160_MBOX_RESPONSE_INDEX] = 0;
    if (!isp_dma_mailbox(mIsp->ResponseRing, mailbox) ||
        !isp_mailbox_command(mailbox, ISP12160_MAILBOX_COUNT, NULL, 0)) {
        return 0;
    }

    /*
     * The parameter-setting commands (initiator id, timeouts, negotiation)
     * are only answered when a real QLogic firmware image has been loaded.
     * The activation token brings up the queue and IOCB protocol, which is
     * all a boot-time reader needs, so leave those parameters at their
     * reset values rather than issuing commands that would be refused.
     */
    return 1;
}

UINTN isp12160_count(void)
{
    return mIspCount;
}

UINT64 isp12160_mmio_base(UINTN Ioc)
{
    return Ioc < mIspCount ? mIsps[Ioc].MmioBase : 0;
}

BOOLEAN isp12160_location(UINTN Ioc, PCI_DEVICE_LOCATION *Location)
{
    if (Ioc >= mIspCount || Location == NULL) {
        return 0;
    }
    *Location = mIsps[Ioc].Location;
    return 1;
}

static BOOLEAN isp_bring_up(ISP_ADAPTER *Adapter,
                            const PCI_DEVICE_LOCATION *Location)
{
    UINT32 bar;
    UINT16 command;

    bar = (UINT32)pci_config_read_value(0, Location->Bus, Location->Device,
                                        Location->Function,
                                        PCI_IDE_BAR1_OFFSET, 4);
    if (bar == 0 || bar == 0xffffffffU || (bar & 1U) != 0) {
        return 0;
    }
    mIsp = Adapter;
    fw_set_mem(mIsp, sizeof(*mIsp), 0);
    mIsp->MmioBase = bar & ~(UINT64)0x0fU;
    if (!fw_pci_mmio_range(mIsp->MmioBase, 0x100U)) {
        mIsp->MmioBase = 0;
        return 0;
    }

    command = (UINT16)pci_config_read_value(0, Location->Bus,
                                            Location->Device,
                                            Location->Function,
                                            PCI_CFG_COMMAND_OFFSET, 2);
    command |= PCI_CFG_COMMAND_MEMORY_SPACE | PCI_CFG_COMMAND_BUS_MASTER;
    pci_config_write_value(0, Location->Bus, Location->Device,
                           Location->Function, PCI_CFG_COMMAND_OFFSET, 2,
                           command);

    if (!isp_start_risc() || !isp_init_queues()) {
        fw_set_mem(mIsp, sizeof(*mIsp), 0);
        return 0;
    }
    mIsp->Location = *Location;
    return 1;
}

UINTN isp12160_initialise(void)
{
    PCI_DEVICE_LOCATION found[ISP12160_MAX_ADAPTERS];
    UINTN count;
    UINTN i;

    if (mIspTried) {
        return mIspCount;
    }
    mIspTried = 1;

    count = scsi_find_adapters(FW_PCI_ISP12160_ID, found,
                               ISP12160_MAX_ADAPTERS);
    for (i = 0; i < count; i++) {
        if (isp_bring_up(&mIsps[mIspCount], &found[i])) {
            mIspCount++;
        }
    }
    return mIspCount;
}

ISP_RESULT isp12160_execute(UINTN Ioc, UINT8 Target, const UINT8 *Cdb,
                            UINTN CdbLength, UINT8 *Data, UINT32 DataLength,
                            BOOLEAN ToDevice, UINT64 TimeoutUs,
                            UINT8 *ScsiStatus, UINT32 *Transferred,
                            UINT8 *Sense, UINT8 *SenseLength)
{
    PCI_DEVICE_LOCATION location;
    UINT8 *entry;
    UINT8 *response;
    UINT16 control;
    UINT16 next;
    UINTN address;
    UINT64 start;
    UINT32 i;
    UINT8 sense_room = *SenseLength;

    *SenseLength = 0;
    if (Ioc >= mIspCount || mIsps[Ioc].MmioBase == 0 || Cdb == NULL ||
        CdbLength == 0 || CdbLength > ISP12160_IOCB_CDB_BYTES ||
        (DataLength != 0 && Data == NULL)) {
        return IspResultError;
    }
    mIsp = &mIsps[Ioc];

    entry = mIsp->RequestRing +
            (UINTN)mIsp->RequestProducer * ISP12160_QUEUE_ENTRY_BYTES;
    fw_set_mem(entry, ISP12160_QUEUE_ENTRY_BYTES, 0);

    control = DataLength == 0 ? 0 :
              (ToDevice ? ISP12160_IOCB_CONTROL_DATA_TO_DEVICE :
                          ISP12160_IOCB_CONTROL_DATA_FROM_DEVICE);
    mIspHandle++;

    entry[ISP12160_IOCB_HEADER_TYPE_OFFSET] = ISP12160_IOCB_COMMAND_A64_TYPE;
    entry[ISP12160_IOCB_HEADER_COUNT_OFFSET] = 1;
    isp_store32(entry + ISP12160_IOCB_A64_HANDLE_OFFSET, mIspHandle);
    entry[ISP12160_IOCB_A64_LUN_OFFSET] = 0;
    entry[ISP12160_IOCB_A64_TARGET_OFFSET] = Target;
    isp_store16(entry + ISP12160_IOCB_A64_CDB_LENGTH_OFFSET,
                (UINT16)CdbLength);
    isp_store16(entry + ISP12160_IOCB_A64_CONTROL_FLAGS_OFFSET, control);
    isp_store16(entry + ISP12160_IOCB_A64_SEGMENT_COUNT_OFFSET,
                DataLength == 0 ? 0 : 1);
    for (i = 0; i < CdbLength; i++) {
        entry[ISP12160_IOCB_A64_CDB_OFFSET + i] = Cdb[i];
    }
    if (DataLength != 0) {
        address = (UINTN)Data;
        isp_store32(entry + ISP12160_IOCB_A64_SEGMENT0_OFFSET,
                    (UINT32)address);
        isp_store32(entry + ISP12160_IOCB_A64_SEGMENT0_OFFSET + 4,
                    (UINT32)(address >> 32));
        isp_store32(entry + ISP12160_IOCB_A64_SEGMENT0_OFFSET + 8,
                    DataLength);
    }

    response = mIsp->ResponseRing +
               (UINTN)mIsp->ResponseConsumer * ISP12160_QUEUE_ENTRY_BYTES;
    fw_set_mem(response, ISP12160_QUEUE_ENTRY_BYTES, 0);

    next = (UINT16)((mIsp->RequestProducer + 1U) % ISP_QUEUE_ENTRIES);
    __asm__ __volatile__ ("mf" : : : "memory");
    start = fw_read_itc();
    isp_mailbox_write(ISP12160_MBOX_REQUEST_INDEX, next);
    mIsp->RequestProducer = next;

    /*
     * The status entry arrives in host memory, so this loop reads no
     * adapter register and each pass costs next to nothing: only the ITC
     * can bound it.
     */
    for (;;) {
        __asm__ __volatile__ ("mf" : : : "memory");
        if (response[ISP12160_IOCB_HEADER_TYPE_OFFSET] ==
                ISP12160_IOCB_STATUS_TYPE ||
            (TimeoutUs != 0 && isp_wait_expired(start, TimeoutUs))) {
            break;
        }
    }
    __asm__ __volatile__ ("mf" : : : "memory");
    if (response[ISP12160_IOCB_HEADER_TYPE_OFFSET] !=
        ISP12160_IOCB_STATUS_TYPE) {
        /* The adapter still owns the request; its RISC reset ends it. */
        location = mIsp->Location;
        (void)isp_bring_up(mIsp, &location);
        mIsp->Location = location;
        return IspResultTimeout;
    }

    if (ScsiStatus != NULL) {
        *ScsiStatus = (UINT8)isp_load16(
            response + ISP12160_IOCB_STATUS_SCSI_STATUS_OFFSET);
    }
    if ((isp_load16(response + ISP12160_IOCB_STATUS_STATE_FLAGS_OFFSET) &
         ISP12160_IOCB_SF_GOT_SENSE) != 0) {
        UINT16 count = isp_load16(
            response + ISP12160_IOCB_STATUS_SENSE_LENGTH_OFFSET);

        if (count > ISP12160_IOCB_SENSE_BYTES) {
            count = ISP12160_IOCB_SENSE_BYTES;
        }
        if (count > sense_room) {
            count = sense_room;
        }
        fw_copy_mem(Sense, response + ISP12160_IOCB_STATUS_SENSE_OFFSET,
                    count);
        *SenseLength = (UINT8)count;
    }
    i = isp_load16(response + ISP12160_IOCB_STATUS_COMPLETION_OFFSET);
    if (Transferred != NULL) {
        UINT32 residual =
            isp_load16(response + ISP12160_IOCB_STATUS_RESIDUAL_OFFSET) |
            ((UINT32)isp_load16(
                response + ISP12160_IOCB_STATUS_RESIDUAL_OFFSET + 2) << 16);

        *Transferred = residual < DataLength ? DataLength - residual : 0;
    }

    mIsp->ResponseConsumer =
        (UINT16)((mIsp->ResponseConsumer + 1U) % ISP_QUEUE_ENTRIES);
    isp_mailbox_write(ISP12160_MBOX_RESPONSE_INDEX, mIsp->ResponseConsumer);
    isp_write16(ISP12160_REG_HOST_COMMAND, ISP12160_HC_CLEAR_RISC_INT);

    switch (i) {
    case ISP12160_IOCB_CS_COMPLETE:
    case ISP12160_IOCB_CS_DATA_UNDERRUN:
        return IspResultCompleted;
    case ISP12160_IOCB_CS_INCOMPLETE:
        return IspResultNoDevice;
    case ISP12160_IOCB_CS_TIMEOUT:
        return IspResultTimeout;
    default:
        return IspResultError;
    }
}

BOOLEAN isp12160_command(UINTN Ioc, UINT8 Target, const UINT8 *Cdb,
                         UINTN CdbLength, UINT8 *Data, UINT32 DataLength,
                         BOOLEAN ToDevice, UINT8 *ScsiStatus, UINT8 *Sense,
                         UINT8 *SenseLength)
{
    return isp12160_execute(Ioc, Target, Cdb, CdbLength, Data, DataLength,
                            ToDevice, ISP_COMMAND_TIMEOUT_US, ScsiStatus,
                            NULL, Sense, SenseLength) == IspResultCompleted;
}
