/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * QTest cases for the LSI 53C1030 Fusion-MPT controller, ported from
 * syunnPC's tests/qtest/lsi53c1030-test.c (upstream 226527d).  Upstream runs
 * them under the libqos graph; here every case starts a zx1 machine with the
 * adapter as a -device card at 00:0a.0, maps its BARs into PCI memory the
 * board leaves free, and keeps its frames and page buffers in guest RAM,
 * which the card reaches 1:1 while no OS has enabled the SBA's IOMMU.  The
 * MSI case is left out: ia64 offers no MSI yet.
 */

#include "qemu/osdep.h"
#include <glib/gstdio.h>
#include "hw/pci/pci_ids.h"
#include "hw/pci/pci_regs.h"
#include "hw/scsi/mpi.h"
#include "hw/ia64/ia64_vpc_abi.h"
#include "libqtest.h"
#include "qemu/bswap.h"
#include "qemu/cutils.h"
#include "libqos/pci.h"
#include "libqos/generic-pcihost.h"
#include "libqos/libqos-malloc.h"
#include "ia64-zx1-cfg.h"

#define MPT_DEVFN          QPCI_DEVFN(0x0a, 0)
#define MPT_SEAT_BUS       0x20
#define MPT_SEAT_DEVFN     QPCI_DEVFN(1, 0)
#define MPT_MMIO_BASE      (IA64_PCI_MMIO_BASE + 0x00200000ULL)
#define MPT_MMIO_LIMIT     (IA64_PCI_MMIO_BASE + 0x01000000ULL)
#define MPT_PIO_BASE       0x6000U
#define MPT_PIO_LIMIT      0x7000U
#define MPT_DMA_BASE       0x00400000ULL
#define MPT_DMA_END        0x00800000ULL
#define MPTSPI_STATE_MASK  0xf0000000U

typedef struct QMptSpi {
    QTestState *qts;
    QGenericPCIBus gbus;
    QPCIDevice dev;
    QPCIBar bar;
    uint32_t reply_frame;   /* the posted one, which a context reply leaves */
    bool read_error;
} QMptSpi;

typedef struct MptSpiSnapshotData {
    char *tmpdir;
    char *disk_path;
} MptSpiSnapshotData;

typedef void MptSpiTest(void *obj, void *data, QGuestAllocator *alloc);

typedef struct MptSpiCase {
    const char *name;
    MptSpiTest *fn;
    bool snapshot;
    bool seat;          /* the board's controller at 20:01.0 (scsi=) */
    bool disk;          /* a zero-filled 1 MiB disk at target 2 */
    bool read_error;    /* its block 256 stops the machine once */
} MptSpiCase;

/* INTA# of the card at 00:0a.0 */
static bool mptspi_inta(QTestState *qts)
{
    return ia64_sapic_input(qts, IA64_ZX1_ROPE_SAPIC(0), 2);
}

static uint32_t mptspi_probe_rom_size(QPCIDevice *dev)
{
    uint32_t saved_rom = qpci_config_readl(dev, PCI_ROM_ADDRESS);
    uint32_t rom_mask;

    qpci_config_writel(dev, PCI_ROM_ADDRESS, UINT32_MAX);
    rom_mask = qpci_config_readl(dev, PCI_ROM_ADDRESS);
    qpci_config_writel(dev, PCI_ROM_ADDRESS, saved_rom);

    rom_mask &= PCI_ROM_ADDRESS_MASK;
    return rom_mask ? ~rom_mask + 1 : 0;
}

static void mptspi_handshake(QMptSpi *mpt, const void *request,
                             size_t request_size, void *reply,
                             size_t reply_size)
{
    const uint8_t *request_bytes = request;
    uint8_t *reply_bytes = reply;
    size_t i;

    g_assert_cmpuint(request_size % sizeof(uint32_t), ==, 0);
    g_assert_cmpuint(reply_size % sizeof(uint16_t), ==, 0);

    qpci_io_writel(&mpt->dev, mpt->bar, MPI_DOORBELL_OFFSET,
                   (MPI_FUNCTION_HANDSHAKE << MPI_DOORBELL_FUNCTION_SHIFT) |
                   ((request_size / sizeof(uint32_t)) <<
                    MPI_DOORBELL_ADD_DWORDS_SHIFT));
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_HOST_INTERRUPT_STATUS_OFFSET) &
                    MPI_HIS_DOORBELL_INTERRUPT, ==,
                    MPI_HIS_DOORBELL_INTERRUPT);
    qpci_io_writel(&mpt->dev, mpt->bar,
                   MPI_HOST_INTERRUPT_STATUS_OFFSET, 0);

    for (i = 0; i < request_size; i += sizeof(uint32_t)) {
        qpci_io_writel(&mpt->dev, mpt->bar, MPI_DOORBELL_OFFSET,
                       ldl_le_p(request_bytes + i));
    }

    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_HOST_INTERRUPT_STATUS_OFFSET) &
                    MPI_HIS_DOORBELL_INTERRUPT, ==,
                    MPI_HIS_DOORBELL_INTERRUPT);
    for (i = 0; i < reply_size; i += sizeof(uint16_t)) {
        stw_le_p(reply_bytes + i,
                 qpci_io_readl(&mpt->dev, mpt->bar,
                               MPI_DOORBELL_OFFSET));
        qpci_io_writel(&mpt->dev, mpt->bar,
                       MPI_HOST_INTERRUPT_STATUS_OFFSET, 0);
    }
}

static void mptspi_ioc_init(QMptSpi *mpt)
{
    MPIMsgIOCInit request = { 0 };
    MPIMsgIOCInitReply reply;

    request.WhoInit = MPI_WHOINIT_HOST_DRIVER;
    request.Function = MPI_FUNCTION_IOC_INIT;
    request.MaxDevices = 16;
    request.MaxBuses = 1;
    request.ReplyFrameSize = cpu_to_le16(80);
    request.MsgVersion = cpu_to_le16(0x0102);
    mptspi_handshake(mpt, &request, sizeof(request), &reply, sizeof(reply));
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_DOORBELL_OFFSET) &
                    MPI_IOC_STATE_OPERATIONAL, ==,
                    MPI_IOC_STATE_OPERATIONAL);
    mpt->reply_frame = 0;
}

static MPIMsgConfigReply mptspi_config(QMptSpi *mpt, uint8_t action,
                                       uint8_t page_type, uint8_t page_number,
                                       uint32_t page_address,
                                       uint64_t buffer_address,
                                       uint32_t buffer_length, bool write)
{
    MPIMsgConfig request = { 0 };
    MPIMsgConfigReply reply;
    uint32_t flags = MPI_SGE_FLAGS_SIMPLE_ELEMENT |
                     MPI_SGE_FLAGS_LAST_ELEMENT |
                     MPI_SGE_FLAGS_END_OF_BUFFER |
                     MPI_SGE_FLAGS_END_OF_LIST;

    g_assert_cmpuint(buffer_address, <=, UINT32_MAX);
    request.Action = action;
    request.Function = MPI_FUNCTION_CONFIG;
    request.PageNumber = page_number;
    request.PageType = page_type;
    request.PageAddress = cpu_to_le32(page_address);
    if (write) {
        flags |= MPI_SGE_FLAGS_HOST_TO_IOC;
    }
    request.PageBufferSGE.FlagsLength =
        cpu_to_le32(flags | buffer_length);
    request.PageBufferSGE.u.Address32 = cpu_to_le32(buffer_address);

    mptspi_handshake(mpt, &request, sizeof(request), &reply, sizeof(reply));
    return reply;
}

static void mptspi_test_io_unit_policy(void *obj, void *data,
                                      QGuestAllocator *alloc)
{
    QMptSpi *mpt = obj;
    uint8_t page[8];
    uint64_t pa = guest_alloc(alloc, sizeof(page));
    MPIMsgConfigReply reply;
    uint32_t flags;
    const uint8_t actions[][2] = {
        { MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
          MPI_CONFIG_ACTION_PAGE_READ_CURRENT },
        { MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
          MPI_CONFIG_ACTION_PAGE_READ_NVRAM },
    };
    unsigned i;

    mptspi_ioc_init(mpt);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IO_UNIT, 1, 0,
                          pa, sizeof(page), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, pa, page, sizeof(page));

    /* Static volume ID policy is valid without RAID volumes. */
    flags = ldl_le_p(page + 4) | MPI_IOUNITPAGE1_IR_USE_STATIC_VOLUME_ID;
    for (i = 0; i < G_N_ELEMENTS(actions); i++) {
        stl_le_p(page + 4, flags);
        qtest_memwrite(mpt->dev.bus->qts, pa, page, sizeof(page));
        reply = mptspi_config(mpt, actions[i][0],
                              MPI_CONFIG_PAGETYPE_IO_UNIT, 1, 0,
                              pa, sizeof(page), true);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        MPI_IOCSTATUS_SUCCESS);
        qtest_memset(mpt->dev.bus->qts, pa, 0, sizeof(page));
        reply = mptspi_config(mpt, actions[i][1],
                              MPI_CONFIG_PAGETYPE_IO_UNIT, 1, 0,
                              pa, sizeof(page), false);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        MPI_IOCSTATUS_SUCCESS);
        qtest_memread(mpt->dev.bus->qts, pa, page, sizeof(page));
        g_assert_cmphex(ldl_le_p(page + 4), ==, flags);
    }

    /* The policy must not make the controller's function layout writable. */
    stl_le_p(page + 4, flags ^ MPI_IOUNITPAGE1_SINGLE_FUNCTION);
    qtest_memwrite(mpt->dev.bus->qts, pa, page, sizeof(page));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_IO_UNIT, 1, 0,
                          pa, sizeof(page), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);
    guest_free(alloc, pa);
}

/*
 * Version, length in dwords, attribute and first data of the pages, as the
 * rx2600's IOCs report them (firmware 1.03.35).  Only a persistent page has an
 * NVRAM copy.
 */
static void mptspi_test_pages(void *obj, void *data, QGuestAllocator *alloc)
{
    static const struct {
        uint8_t type, number, version, length;
        bool is_const;
        uint32_t first;
    } pages[] = {
        { MPI_CONFIG_PAGETYPE_MANUFACTURING | MPI_CONFIG_PAGEATTR_RO_PERSISTENT,
          0, 0x00, 19 },
        { MPI_CONFIG_PAGETYPE_MANUFACTURING | MPI_CONFIG_PAGEATTR_PERSISTENT,
          1, 0x00, 65 },
        { MPI_CONFIG_PAGETYPE_MANUFACTURING | MPI_CONFIG_PAGEATTR_RO_PERSISTENT,
          2, 0x00, 12 },
        { MPI_CONFIG_PAGETYPE_MANUFACTURING | MPI_CONFIG_PAGEATTR_RO_PERSISTENT,
          3, 0x00, 7 },
        { MPI_CONFIG_PAGETYPE_MANUFACTURING | MPI_CONFIG_PAGEATTR_RO_PERSISTENT,
          4, 0x00, 21 },
        { MPI_CONFIG_PAGETYPE_IO_UNIT | MPI_CONFIG_PAGEATTR_PERSISTENT,
          1, 0x00, 2, true, 0 },
        { MPI_CONFIG_PAGETYPE_IO_UNIT | MPI_CONFIG_PAGEATTR_PERSISTENT,
          2, 0x00, 7, true, 4 },
        { MPI_CONFIG_PAGETYPE_IO_UNIT | MPI_CONFIG_PAGEATTR_PERSISTENT,
          3, 0x00, 6, true, 8 },
        { MPI_CONFIG_PAGETYPE_IOC, 0, 0x01, 7 },
        { MPI_CONFIG_PAGETYPE_IOC | MPI_CONFIG_PAGEATTR_PERSISTENT,
          1, 0x01, 4, true, MPI_IOCPAGE1_REPLY_COALESCING },
        { MPI_CONFIG_PAGETYPE_IOC, 2, 0x02, 5, true, 0 },
        { MPI_CONFIG_PAGETYPE_IOC, 3, 0x00, 8, true, 0 },
        { MPI_CONFIG_PAGETYPE_IOC | MPI_CONFIG_PAGEATTR_CHANGEABLE,
          4, 0x00, 3, true, 0 },
        { MPI_CONFIG_PAGETYPE_IOC | MPI_CONFIG_PAGEATTR_CHANGEABLE,
          5, 0x00, 8, true, 0 },
        { MPI_CONFIG_PAGETYPE_SCSI_PORT, 0, 0x01, 3, true, 0xa07f0807 },
        { MPI_CONFIG_PAGETYPE_SCSI_PORT | MPI_CONFIG_PAGEATTR_PERSISTENT,
          1, 0x03, 4 },
        { MPI_CONFIG_PAGETYPE_SCSI_PORT | MPI_CONFIG_PAGEATTR_PERSISTENT,
          2, 0x02, 19, true, 2 },
        /* No target 5 is on the bus. */
        { MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 0, 0x03, 3, true, 0 },
        { MPI_CONFIG_PAGETYPE_SCSI_DEVICE | MPI_CONFIG_PAGEATTR_CHANGEABLE,
          1, 0x04, 4, true, 0 },
        { MPI_CONFIG_PAGETYPE_SCSI_DEVICE | MPI_CONFIG_PAGEATTR_PERSISTENT,
          2, 0x01, 4 },
        { MPI_CONFIG_PAGETYPE_SCSI_DEVICE | MPI_CONFIG_PAGEATTR_CHANGEABLE,
          3, 0x00, 3, true, 0 },
        { MPI_CONFIG_PAGETYPE_RAID_VOLUME, 0, 0x01, 16, true, 0xff },
        { MPI_CONFIG_PAGETYPE_RAID_PHYSDISK, 0, 0x00, 30, true, 0xff },
    };
    static const uint8_t absent[][2] = {
        { MPI_CONFIG_PAGETYPE_MANUFACTURING, 5 },
        { MPI_CONFIG_PAGETYPE_IO_UNIT, 4 },
        { MPI_CONFIG_PAGETYPE_IOC, 6 },
        { MPI_CONFIG_PAGETYPE_SCSI_PORT, 3 },
        { MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 4 },
    };
    QMptSpi *mpt = obj;
    uint64_t pa = guest_alloc(alloc, 512);
    MPIMsgConfigReply reply;
    uint8_t page[512];

    mptspi_ioc_init(mpt);
    for (unsigned int i = 0; i < G_N_ELEMENTS(pages); i++) {
        uint8_t type = pages[i].type & MPI_CONFIG_PAGETYPE_MASK;
        uint32_t address = type == MPI_CONFIG_PAGETYPE_SCSI_DEVICE ? 5 : 0;
        uint32_t bytes = pages[i].length * 4;

        reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER, type,
                              pages[i].number, address, 0, 0, false);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        MPI_IOCSTATUS_SUCCESS);
        g_assert_cmphex(reply.PageVersion, ==, pages[i].version);
        g_assert_cmpuint(reply.PageLength, ==, pages[i].length);
        g_assert_cmphex(reply.PageType, ==, pages[i].type);

        reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT, type,
                              pages[i].number, address, pa, bytes, false);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        MPI_IOCSTATUS_SUCCESS);
        qtest_memread(mpt->dev.bus->qts, pa, page, bytes);
        g_assert_cmpuint(page[1], ==, pages[i].length);
        if (pages[i].is_const) {
            g_assert_cmphex((uint32_t)ldl_le_p(page + 4), ==, pages[i].first);
        }

        reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_NVRAM, type,
                              pages[i].number, address, pa, bytes, false);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        pages[i].type & MPI_CONFIG_PAGEATTR_PERSISTENT ?
                        MPI_IOCSTATUS_SUCCESS :
                        MPI_IOCSTATUS_CONFIG_INVALID_ACTION);
    }
    for (unsigned int i = 0; i < G_N_ELEMENTS(absent); i++) {
        reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER, absent[i][0],
                              absent[i][1], 0, 0, 0, false);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        MPI_IOCSTATUS_CONFIG_INVALID_PAGE);
    }
    /* This firmware has no BIOS pages at all. */
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_BIOS, 0, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_TYPE);
    guest_free(alloc, pa);
}

static void mptspi_test_facts(void *obj, void *data,
                              QGuestAllocator *alloc)
{
    QMptSpi *mpt = obj;
    QPCIBar diag_bar;
    MPIMsgIOCFacts facts_request = { 0 };
    MPIMsgIOCFactsReply facts_reply;
    MPIMsgPortFacts port_request = { 0 };
    MPIMsgPortFactsReply port_reply;
    uint64_t diag_size;

    g_assert_cmphex(qpci_config_readw(&mpt->dev, PCI_VENDOR_ID), ==,
                    PCI_VENDOR_ID_LSI_LOGIC);
    g_assert_cmphex(qpci_config_readw(&mpt->dev, PCI_DEVICE_ID), ==,
                    PCI_DEVICE_ID_LSI_53C1030);
    g_assert_cmphex(qpci_config_readb(&mpt->dev, PCI_REVISION_ID), ==, 0x07);
    g_assert_cmphex(qpci_config_readw(&mpt->dev,
                                      PCI_SUBSYSTEM_VENDOR_ID), ==,
                    PCI_VENDOR_ID_LSI_LOGIC);
    g_assert_cmphex(qpci_config_readw(&mpt->dev, PCI_SUBSYSTEM_ID), ==,
                    0x1000);
    g_assert_cmphex(qpci_config_readl(&mpt->dev, PCI_BASE_ADDRESS_1) &
                    PCI_BASE_ADDRESS_MEM_TYPE_MASK, ==,
                    PCI_BASE_ADDRESS_MEM_TYPE_64);
    g_assert_cmphex(qpci_config_readl(&mpt->dev, PCI_BASE_ADDRESS_3) &
                    PCI_BASE_ADDRESS_MEM_TYPE_MASK, ==,
                    PCI_BASE_ADDRESS_MEM_TYPE_64);
    diag_bar = qpci_iomap(&mpt->dev, 3, &diag_size);
    g_assert_cmpuint(diag_size, ==, 0x10000);
    qpci_iounmap(&mpt->dev, diag_bar);
    /* The rx2600's chip decodes a 4 MiB expansion ROM on each function. */
    g_assert_cmpuint(mptspi_probe_rom_size(&mpt->dev), ==, 0x400000);
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_DOORBELL_OFFSET) &
                    MPI_IOC_STATE_READY, ==, MPI_IOC_STATE_READY);

    facts_request.Function = MPI_FUNCTION_IOC_FACTS;
    mptspi_handshake(mpt, &facts_request, sizeof(facts_request),
                     &facts_reply, sizeof(facts_reply));
    g_assert_cmphex(le16_to_cpu(facts_reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    /* The rx2600's reply: 15 dwords of MPI 1.2, 53C1030 B0, 96-byte frames */
    g_assert_cmphex(le16_to_cpu(facts_reply.MsgVersion), ==, 0x0102);
    g_assert_cmphex(le16_to_cpu(facts_reply.HeaderVersion), ==, 0x0c00);
    g_assert_cmpuint(facts_reply.MsgLength, ==, 15);
    g_assert_cmpuint(facts_reply.IOCNumber, ==, 0);
    g_assert_cmpuint(facts_reply.MaxChainDepth, ==, 0x30);
    g_assert_cmpuint(facts_reply.BlockSize, ==, 8);
    g_assert_cmpuint(le16_to_cpu(facts_reply.RequestFrameSize), ==, 24);
    g_assert_cmphex(le16_to_cpu(facts_reply.ProductID), ==, 0x0202);
    g_assert_cmpuint(facts_reply.NumberOfPorts, ==, 1);
    g_assert_cmpuint(facts_reply.MaxDevices, ==, 16);
    g_assert_cmpuint(facts_reply.MaxBuses, ==, 1);
    /* The rx2600's firmware: FwRev=01032300h, MaxQ=255 under mptbase. */
    g_assert_cmpuint(facts_reply.FWVersionMajor, ==, 0x01);
    g_assert_cmpuint(facts_reply.FWVersionMinor, ==, 0x03);
    g_assert_cmpuint(facts_reply.FWVersionUnit, ==, 0x23);
    g_assert_cmpuint(facts_reply.FWVersionDev, ==, 0x00);
    g_assert_cmpuint(le16_to_cpu(facts_reply.GlobalCredits), ==, 255);

    port_request.Function = MPI_FUNCTION_PORT_FACTS;
    port_request.PortNumber = 0;
    mptspi_handshake(mpt, &port_request, sizeof(port_request),
                     &port_reply, sizeof(port_reply));
    g_assert_cmphex(le16_to_cpu(port_reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    g_assert_cmphex(port_reply.PortType, ==, MPI_PORTFACTS_PORTTYPE_SCSI);
    g_assert_cmpuint(le16_to_cpu(port_reply.MaxDevices), ==, 16);
    g_assert_cmpuint(le16_to_cpu(port_reply.PortSCSIID), ==, 7);
    g_assert_cmphex(le16_to_cpu(port_reply.ProtocolFlags), ==,
                    MPI_PORTFACTS_PROTOCOL_INITIATOR |
                    MPI_PORTFACTS_PROTOCOL_TARGET);
    g_assert_cmpuint(le16_to_cpu(port_reply.MaxPostedCmdBuffers), ==, 0x20);

    /* IOC page 0 repeats the function's header: a 24-bit ClassCode. */
    {
        uint64_t pa = guest_alloc(alloc, 28);
        MPIMsgConfigReply reply;
        uint8_t page[28];

        mptspi_ioc_init(mpt);
        reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                              MPI_CONFIG_PAGETYPE_IOC, 0, 0, pa,
                              sizeof(page), false);
        g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                        MPI_IOCSTATUS_SUCCESS);
        qtest_memread(mpt->dev.bus->qts, pa, page, sizeof(page));
        g_assert_cmphex(lduw_le_p(page + 12), ==, PCI_VENDOR_ID_LSI_LOGIC);
        g_assert_cmphex(lduw_le_p(page + 14), ==, PCI_DEVICE_ID_LSI_53C1030);
        g_assert_cmphex(page[16], ==, 0x07);
        g_assert_cmphex(ldl_le_p(page + 20), ==, 0x010000);
        g_assert_cmphex(ldl_le_p(page + 24), ==, 0x10001000);
        guest_free(alloc, pa);
    }
}

static void mptspi_assert_ioc_1_defaults(const uint8_t *page)
{
    g_assert_cmphex(ldl_le_p(page + 4), ==, MPI_IOCPAGE1_REPLY_COALESCING);
    g_assert_cmpuint(ldl_le_p(page + 8), ==, 0x10);
    g_assert_cmpuint(page[12], ==, 4);
}

static void mptspi_test_config_and_reset(void *obj, void *data,
                                         QGuestAllocator *alloc)
{
    QMptSpi *mpt = obj;
    MPIMsgConfigReply reply;
    uint8_t port_page[12];
    uint8_t port_page_1[16] = { 0 };
    uint8_t port_page_2[76];
    uint8_t io_unit_page_1[8];
    uint8_t ioc_page_1[16] = { 0 };
    uint8_t device_page_0[12];
    uint8_t device_page_1[16] = { 0 };
    uint64_t page_address;
    uint32_t capabilities;
    const uint32_t requested_params = 0x207f0807;
    const uint8_t diag_keys[] = { 0x04, 0x0b, 0x02, 0x07, 0x0d };
    int i;

    mptspi_ioc_init(mpt);
    page_address = guest_alloc(alloc, 76);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 0, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    g_assert_cmpuint(reply.PageVersion, ==, 0x01);
    g_assert_cmpuint(reply.PageLength, ==, sizeof(port_page) / 4);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 0, 0,
                          page_address, sizeof(port_page), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page,
                  sizeof(port_page));
    capabilities = ldl_le_p(port_page + 4);
    g_assert_cmphex(capabilities & MPI_SCSIPORTPAGE0_CAP_WIDE, ==,
                    MPI_SCSIPORTPAGE0_CAP_WIDE);
    g_assert_cmphex(ldl_le_p(port_page + 8), ==,
                    MPI_SCSIPORTPAGE0_PHY_SIGNAL_LVD);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    g_assert_cmpuint(reply.PageVersion, ==, 0x03);
    g_assert_cmpuint(reply.PageLength, ==, sizeof(port_page_1) / 4);
    g_assert_cmphex(reply.PageType, ==,
                    MPI_CONFIG_PAGEATTR_PERSISTENT |
                    MPI_CONFIG_PAGETYPE_SCSI_PORT);

    port_page_1[0] = 0x03;
    port_page_1[1] = sizeof(port_page_1) / 4;
    port_page_1[2] = 1;
    port_page_1[3] = MPI_CONFIG_PAGEATTR_CHANGEABLE |
                     MPI_CONFIG_PAGETYPE_SCSI_PORT;
    stl_le_p(port_page_1 + 4,
             6 |
             (1U << (6 +
                     MPI_SCSIPORTPAGE1_CFG_SHIFT_PORT_RESPONSE_ID)));
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                   sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    memset(port_page_1, 0, sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00400006);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00800007);

    port_page_1[12] = 1;
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                   sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00400006);

    port_page_1[13] = 1;
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                   sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00800007);
    g_assert_cmpuint(ldl_le_p(port_page_1 + 8), ==, 0);

    stl_le_p(port_page_1 + 4, 0x00400006);
    stl_le_p(port_page_1 + 8, 0x12345678);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                   sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    /*
     * HP's rx2600 firmware writes the pre-01.02.12 layout: three dwords
     * under a header that names four.
     */
    stl_le_p(port_page_1 + 4, 0x00200005);
    stl_le_p(port_page_1 + 8, 0);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1, 12);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, 12, true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, 8, true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00200005);
    stl_le_p(port_page_1 + 4, 0x00800007);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1, 12);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, 12, true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    g_assert_cmpuint(reply.PageVersion, ==, 0x02);
    g_assert_cmpuint(reply.PageLength, ==, sizeof(port_page_2) / 4);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    g_assert_cmphex(ldl_le_p(port_page_2 + 8), ==,
                    0x200 | MPI_SCSIPORTPAGE2_PORT_BIOS_OS_INIT_HBA | 7);
    g_assert_cmpuint(port_page_2[12], ==, 0x0a);
    g_assert_cmpuint(port_page_2[13], ==, 0x08);
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x000f);
    g_assert_cmpuint(port_page_2[73], ==, 0x08);
    g_assert_cmphex(lduw_le_p(port_page_2 + 74), ==, 0x000f);

    stw_le_p(port_page_2 + 14, 0x0007);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_2,
                   sizeof(port_page_2));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x0007);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2) - 1, true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x0007);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x000f);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IO_UNIT, 1, 0,
                          page_address, sizeof(io_unit_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, io_unit_page_1,
                  sizeof(io_unit_page_1));
    g_assert_cmphex(ldl_le_p(io_unit_page_1 + 4), ==,
                    MPI_IOUNITPAGE1_MULTI_FUNCTION);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    g_assert_cmpuint(reply.PageVersion, ==, 0x01);
    g_assert_cmpuint(reply.PageLength, ==, sizeof(ioc_page_1) / 4);
    g_assert_cmphex(reply.PageType, ==,
                    MPI_CONFIG_PAGEATTR_PERSISTENT |
                    MPI_CONFIG_PAGETYPE_IOC);

    ioc_page_1[0] = 0x01;
    ioc_page_1[1] = sizeof(ioc_page_1) / 4;
    ioc_page_1[2] = 1;
    ioc_page_1[3] = MPI_CONFIG_PAGEATTR_CHANGEABLE |
                    MPI_CONFIG_PAGETYPE_IOC;
    stl_le_p(ioc_page_1 + 4, MPI_IOCPAGE1_REPLY_COALESCING);
    stl_le_p(ioc_page_1 + 8, 10);
    ioc_page_1[12] = 4;
    qtest_memwrite(mpt->dev.bus->qts, page_address, ioc_page_1,
                   sizeof(ioc_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    memset(ioc_page_1, 0, sizeof(ioc_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, ioc_page_1,
                  sizeof(ioc_page_1));
    g_assert_cmphex(ldl_le_p(ioc_page_1 + 4), ==,
                    MPI_IOCPAGE1_REPLY_COALESCING);
    g_assert_cmpuint(ldl_le_p(ioc_page_1 + 8), ==, 10);
    g_assert_cmpuint(ioc_page_1[12], ==, 4);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_DEFAULT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, ioc_page_1,
                  sizeof(ioc_page_1));
    mptspi_assert_ioc_1_defaults(ioc_page_1);

    stl_le_p(ioc_page_1 + 4,
             MPI_IOCPAGE1_INITIATOR_CONTEXT_REPLY_DISABLE);
    qtest_memwrite(mpt->dev.bus->qts, page_address, ioc_page_1,
                   sizeof(ioc_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, ioc_page_1,
                  sizeof(ioc_page_1));
    g_assert_cmphex(ldl_le_p(ioc_page_1 + 4), ==,
                    MPI_IOCPAGE1_REPLY_COALESCING);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, ioc_page_1,
                  sizeof(ioc_page_1));
    mptspi_assert_ioc_1_defaults(ioc_page_1);

    stl_le_p(ioc_page_1 + 4, MPI_IOCPAGE1_REPLY_COALESCING);
    stl_le_p(ioc_page_1 + 8, 10);
    ioc_page_1[12] = 4;
    qtest_memwrite(mpt->dev.bus->qts, page_address, ioc_page_1,
                   sizeof(ioc_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_IOC, 4, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    g_assert_cmpuint(reply.PageLength, ==, 3);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_IOC, 4, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_CANT_COMMIT);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_HEADER,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 0,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    g_assert_cmpuint(reply.PageVersion, ==, 0x04);
    g_assert_cmpuint(reply.PageLength, ==, sizeof(device_page_1) / 4);

    device_page_1[0] = 0x04;
    device_page_1[1] = sizeof(device_page_1) / 4;
    device_page_1[2] = 1;
    device_page_1[3] = MPI_CONFIG_PAGEATTR_CHANGEABLE |
                       MPI_CONFIG_PAGETYPE_SCSI_DEVICE;
    stl_le_p(device_page_1 + 4, requested_params);
    stl_le_p(device_page_1 + 12, 0x08);
    qtest_memwrite(mpt->dev.bus->qts, page_address, device_page_1,
                   sizeof(device_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          page_address, sizeof(device_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 0, 2,
                          page_address, sizeof(device_page_0), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, device_page_0,
                  sizeof(device_page_0));
    g_assert_cmphex(ldl_le_p(device_page_0 + 4), ==, requested_params);

    stl_le_p(device_page_1 + 8, 1);
    qtest_memwrite(mpt->dev.bus->qts, page_address, device_page_1,
                   sizeof(device_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          page_address, sizeof(device_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_DATA);
    stl_le_p(device_page_1 + 8, 0);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 0x00010002,
                          page_address, sizeof(device_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_CONFIG_INVALID_PAGE);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          page_address, sizeof(device_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, device_page_1,
                  sizeof(device_page_1));
    g_assert_cmpuint(ldl_le_p(device_page_1 + 4), ==, 0);
    g_assert_cmphex(ldl_le_p(device_page_1 + 12), ==, 6);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 0, 2,
                          page_address, sizeof(device_page_0), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, device_page_0,
                  sizeof(device_page_0));
    g_assert_cmpuint(ldl_le_p(device_page_0 + 4), ==, 0);

    memset(device_page_1, 0, sizeof(device_page_1));
    device_page_1[0] = 0x04;
    device_page_1[1] = sizeof(device_page_1) / 4;
    device_page_1[2] = 1;
    device_page_1[3] = MPI_CONFIG_PAGEATTR_CHANGEABLE |
                       MPI_CONFIG_PAGETYPE_SCSI_DEVICE;
    stl_le_p(device_page_1 + 4, requested_params);
    stl_le_p(device_page_1 + 12, 0x08);
    qtest_memwrite(mpt->dev.bus->qts, page_address, device_page_1,
                   sizeof(device_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          page_address, sizeof(device_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    for (i = 0; i < ARRAY_SIZE(diag_keys); i++) {
        qpci_io_writel(&mpt->dev, mpt->bar, MPI_WRITE_SEQUENCE_OFFSET,
                       diag_keys[i]);
    }
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_DIAGNOSTIC_OFFSET) & MPI_DIAG_DRWE,
                    ==, MPI_DIAG_DRWE);
    qpci_io_writel(&mpt->dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                   MPI_DIAG_RESET_ADAPTER);
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_DOORBELL_OFFSET) &
                    MPI_IOC_STATE_READY, ==, MPI_IOC_STATE_READY);
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_HOST_INTERRUPT_MASK_OFFSET), ==,
                    MPI_HIM_DIM | MPI_HIM_RIM);
    g_assert_cmphex(qpci_io_readl(&mpt->dev, mpt->bar,
                                  MPI_DIAGNOSTIC_OFFSET), ==, 0);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 0, 2,
                          page_address, sizeof(device_page_0), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, device_page_0,
                  sizeof(device_page_0));
    g_assert_cmphex(ldl_le_p(device_page_0 + 4), ==, 0);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, ioc_page_1,
                  sizeof(ioc_page_1));
    mptspi_assert_ioc_1_defaults(ioc_page_1);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00800007);

    guest_free(alloc, page_address);
}

static void mptspi_snapshot_data_free(void *opaque)
{
    MptSpiSnapshotData *snapshot = opaque;

    g_assert_cmpint(g_unlink(snapshot->disk_path), ==, 0);
    g_assert_cmpint(g_rmdir(snapshot->tmpdir), ==, 0);
    g_free(snapshot->disk_path);
    g_free(snapshot->tmpdir);
    g_free(snapshot);
}

static void *mptspi_snapshot_setup(GString *cmd_line, void *arg)
{
    g_autofree char *quoted_disk_path = NULL;
    g_autoptr(GError) error = NULL;
    MptSpiSnapshotData *snapshot;

    if (!have_qemu_img()) {
        return NULL;
    }

    snapshot = g_new0(MptSpiSnapshotData, 1);
    snapshot->tmpdir = g_dir_make_tmp("lsi53c1030-savevm-XXXXXX", &error);
    g_assert_no_error(error);
    g_assert_nonnull(snapshot->tmpdir);
    snapshot->disk_path = g_build_filename(snapshot->tmpdir,
                                            "snapshot.qcow2", NULL);
    g_assert_true(mkimg(snapshot->disk_path, "qcow2", 16));
    quoted_disk_path = g_shell_quote(snapshot->disk_path);
    g_string_append_printf(cmd_line,
                           " -drive file=%s,format=qcow2,if=none,id=snapshot",
                           quoted_disk_path);
    g_test_queue_destroy(mptspi_snapshot_data_free, snapshot);
    return snapshot;
}

static void mptspi_test_config_savevm(void *obj, void *data,
                                      QGuestAllocator *alloc)
{
    const uint8_t diag_keys[] = { 0x04, 0x0b, 0x02, 0x07, 0x0d };
    QMptSpi *mpt = obj;
    MPIMsgConfigReply reply;
    uint8_t device_page_1[16] = { 0 };
    uint8_t ioc_page_1[16] = { 0 };
    uint8_t port_page_1[16] = { 0 };
    uint8_t port_page_2[76];
    uint64_t page_address;
    g_autofree char *response = NULL;

    if (!data) {
        g_test_skip("qemu-img is required for config-page savevm testing");
        return;
    }

    mptspi_ioc_init(mpt);
    page_address = guest_alloc(alloc, sizeof(port_page_2));

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    stw_le_p(port_page_2 + 14, 0x0007);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_2,
                   sizeof(port_page_2));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);

    stw_le_p(port_page_2 + 14, 0x0005);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);

    ioc_page_1[0] = 0x01;
    ioc_page_1[1] = sizeof(ioc_page_1) / 4;
    ioc_page_1[2] = 1;
    ioc_page_1[3] = MPI_CONFIG_PAGEATTR_CHANGEABLE |
                    MPI_CONFIG_PAGETYPE_IOC;
    stl_le_p(ioc_page_1 + 4, MPI_IOCPAGE1_REPLY_COALESCING);
    stl_le_p(ioc_page_1 + 8, 0x10203040);
    ioc_page_1[12] = 0x20;
    qtest_memwrite(mpt->dev.bus->qts, page_address, ioc_page_1,
                   sizeof(ioc_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    port_page_1[0] = 0x03;
    port_page_1[1] = sizeof(port_page_1) / 4;
    port_page_1[2] = 1;
    port_page_1[3] = MPI_CONFIG_PAGEATTR_PERSISTENT |
                     MPI_CONFIG_PAGETYPE_SCSI_PORT;
    stl_le_p(port_page_1 + 4, 0x00400006);
    stl_le_p(port_page_1 + 8, 0x50607080);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                   sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    stl_le_p(port_page_1 + 4, 0x00200005);
    stl_le_p(port_page_1 + 8, 0x70abcdef);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);

    device_page_1[0] = 0x04;
    device_page_1[1] = sizeof(device_page_1) / 4;
    device_page_1[2] = 1;
    device_page_1[3] = MPI_CONFIG_PAGEATTR_CHANGEABLE |
                       MPI_CONFIG_PAGETYPE_SCSI_DEVICE;
    stl_le_p(device_page_1 + 4, 0x20ff0807);
    stl_le_p(device_page_1 + 12, 0x08);
    qtest_memwrite(mpt->dev.bus->qts, page_address, device_page_1,
                   sizeof(device_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          page_address, sizeof(device_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    response = qtest_hmp(mpt->dev.bus->qts, "savevm config-pages");
    g_assert_cmpstr(response, ==, "");
    g_clear_pointer(&response, g_free);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, 0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_DEFAULT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          0, 0, false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);

    stw_le_p(port_page_2 + 14, 0x0003);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    stl_le_p(port_page_1 + 4, 0x00100004);
    qtest_memwrite(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), true);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);

    response = qtest_hmp(mpt->dev.bus->qts, "loadvm config-pages");
    g_assert_cmpstr(response, ==, "");

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                  sizeof(port_page_2));
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x0007);
    memset(ioc_page_1, 0, sizeof(ioc_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_IOC, 1, 0, page_address,
                          sizeof(ioc_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, ioc_page_1,
                  sizeof(ioc_page_1));
    g_assert_cmphex(ldl_le_p(ioc_page_1 + 4), ==,
                    MPI_IOCPAGE1_REPLY_COALESCING);
    g_assert_cmphex(ldl_le_p(ioc_page_1 + 8), ==, 0x10203040);
    g_assert_cmphex(ioc_page_1[12], ==, 0x20);

    memset(port_page_1, 0, sizeof(port_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                  sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00400006);
    g_assert_cmphex(ldl_le_p(port_page_1 + 8), ==, 0x50607080);

    memset(device_page_1, 0, sizeof(device_page_1));
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_DEVICE, 1, 2,
                          page_address, sizeof(device_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==,
                    MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, device_page_1,
                  sizeof(device_page_1));
    g_assert_cmphex(ldl_le_p(device_page_1 + 4), ==, 0x20ff0807);
    g_assert_cmphex(ldl_le_p(device_page_1 + 12), ==, 0x08);

    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                 sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00200005);
    g_assert_cmphex(ldl_le_p(port_page_1 + 8), ==, 0x70abcdef);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_NVRAM,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                 sizeof(port_page_2));
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x0005);

    for (unsigned int i = 0; i < ARRAY_SIZE(diag_keys); i++) {
        qpci_io_writel(&mpt->dev, mpt->bar, MPI_WRITE_SEQUENCE_OFFSET,
                      diag_keys[i]);
    }
    qpci_io_writel(&mpt->dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                  MPI_DIAG_RESET_ADAPTER);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 1, 0,
                          page_address, sizeof(port_page_1), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_1,
                 sizeof(port_page_1));
    g_assert_cmphex(ldl_le_p(port_page_1 + 4), ==, 0x00200005);
    g_assert_cmphex(ldl_le_p(port_page_1 + 8), ==, 0x70abcdef);
    reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                          MPI_CONFIG_PAGETYPE_SCSI_PORT, 2, 0,
                          page_address, sizeof(port_page_2), false);
    g_assert_cmphex(le16_to_cpu(reply.IOCStatus), ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(mpt->dev.bus->qts, page_address, port_page_2,
                 sizeof(port_page_2));
    g_assert_cmphex(lduw_le_p(port_page_2 + 14), ==, 0x0005);

    guest_free(alloc, page_address);
}

static void mptspi_reply_coalescing(void *obj, void *data,
                                    QGuestAllocator *alloc)
{
    QMptSpi *mpt = obj;
    QPCIDevice *dev = &mpt->dev;
    QTestState *qts = dev->bus->qts;
    uint64_t msi_address = guest_alloc(alloc, 16);
    uint8_t msi_cap = qpci_find_capability(dev, PCI_CAP_ID_MSI, 0);
    uint16_t msi_control = qpci_config_readw(dev, msi_cap + PCI_MSI_FLAGS);
    uint64_t page = guest_alloc(alloc, 16);
    uint64_t request = guest_alloc(alloc, 128);
    uint64_t reply_address = guest_alloc(alloc, 256);
    uint8_t ioc_page[16] = { 0 };
    MPIMsgIOCFacts facts = { .Function = MPI_FUNCTION_IOC_FACTS };
    MPIMsgConfigReply config_reply;

    mptspi_ioc_init(mpt);
    config_reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_READ_CURRENT,
                                 MPI_CONFIG_PAGETYPE_IOC, 1, 0,
                                 page, 16, false);
    g_assert_cmphex(le16_to_cpu(config_reply.IOCStatus),
                    ==, MPI_IOCSTATUS_SUCCESS);
    qtest_memread(qts, page, ioc_page, 16);
    stl_le_p(ioc_page + 4, MPI_IOCPAGE1_REPLY_COALESCING);
    stl_le_p(ioc_page + 8, 100);
    ioc_page[12] = 2;
    qtest_memwrite(qts, page, ioc_page, 16);
    config_reply = mptspi_config(mpt, MPI_CONFIG_ACTION_PAGE_WRITE_CURRENT,
                                 MPI_CONFIG_PAGETYPE_IOC, 1, 0, page, 16, true);
    g_assert_cmphex(le16_to_cpu(config_reply.IOCStatus),
                    ==, MPI_IOCSTATUS_SUCCESS);
    qpci_io_writel(dev, mpt->bar, MPI_HOST_INTERRUPT_MASK_OFFSET, MPI_HIM_DIM);
    qtest_memwrite(qts, request, &facts, sizeof(facts));

    if (data) {
        /* The first reply after restoring an empty FIFO must still wait. */
        g_autofree char *saved = qtest_hmp(qts, "savevm idle-reply");
        g_autofree char *loaded = NULL;

        g_assert_cmpstr(saved, ==, "");
        loaded = qtest_hmp(qts, "loadvm idle-reply");
        g_assert_cmpstr(loaded, ==, "");
    }

    for (unsigned int cycle = 0; cycle < 3; cycle++) {
        bool use_msi = cycle == 1 && msi_cap && !qpci_has_buggy_msi(dev);

        qtest_writel(qts, msi_address, 0);
        if (use_msi) {
            g_assert_cmpuint(msi_cap, >, 0);
            qpci_config_writel(dev, msi_cap + PCI_MSI_ADDRESS_LO, msi_address);
            if (msi_control & PCI_MSI_FLAGS_64BIT) {
                qpci_config_writel(dev, msi_cap + PCI_MSI_ADDRESS_HI, 0);
            }
            qpci_config_writew(dev, msi_cap +
                               (msi_control & PCI_MSI_FLAGS_64BIT ?
                                PCI_MSI_DATA_64 : PCI_MSI_DATA_32), 0x51);
            qpci_config_writew(dev, msi_cap + PCI_MSI_FLAGS,
                               msi_control | PCI_MSI_FLAGS_ENABLE);
        }
        qtest_memset(qts, reply_address, 0, 256);
        qpci_io_writel(dev, mpt->bar, MPI_REPLY_QUEUE_OFFSET, reply_address);
        qpci_io_writel(dev, mpt->bar, MPI_REQUEST_QUEUE_OFFSET, request);
        for (unsigned int tries = 0;
             !qtest_readb(qts, reply_address + 2) && tries < 1000; tries++) {
            qtest_qmp_assert_success(qts, "{'execute':'query-status'}");
        }
        g_assert_cmpuint(qtest_readb(qts, reply_address + 2), >, 0);
        g_assert_false(mptspi_inta(qts));
        if (cycle == 0) {
            qtest_clock_step(qts, 99000);
            g_assert_false(mptspi_inta(qts));
            if (data) {
                g_autofree char *saved = qtest_hmp(qts, "savevm pending-reply");
                g_autofree char *loaded = NULL;

                g_assert_cmpstr(saved, ==, "");
                qpci_io_writel(dev, mpt->bar, MPI_DOORBELL_OFFSET,
                               MPI_FUNCTION_IOC_MESSAGE_UNIT_RESET <<
                               MPI_DOORBELL_FUNCTION_SHIFT);
                loaded = qtest_hmp(qts, "loadvm pending-reply");
                g_assert_cmpstr(loaded, ==, "");
                g_assert_false(mptspi_inta(qts));
            }
            qtest_clock_step(qts, 1000);
        } else if (cycle == 1) {
            qpci_io_writel(dev, mpt->bar, MPI_REPLY_QUEUE_OFFSET,
                           reply_address + 128);
            qpci_io_writel(dev, mpt->bar, MPI_REQUEST_QUEUE_OFFSET, request);
            for (unsigned int tries = 0;
                 !qtest_readb(qts, reply_address + 130) && tries < 1000;
                 tries++) {
                qtest_qmp_assert_success(qts, "{'execute':'query-status'}");
            }
            g_assert_cmpuint(qtest_readb(qts, reply_address + 130), >, 0);
        } else {
            qpci_io_writel(dev, mpt->bar, MPI_DOORBELL_OFFSET,
                           MPI_FUNCTION_IOC_MESSAGE_UNIT_RESET <<
                           MPI_DOORBELL_FUNCTION_SHIFT);
            qtest_clock_step(qts, 1000000);
            g_assert_false(mptspi_inta(qts));
            break;
        }
        g_assert_cmpint(mptspi_inta(qts), ==, !use_msi);
        g_assert_cmphex(qtest_readl(qts, msi_address), ==, use_msi ? 0x51 : 0);
        for (unsigned int i = 0; i <= cycle; i++) {
            g_assert_cmphex(qpci_io_readl(dev, mpt->bar,
                                          MPI_REPLY_QUEUE_OFFSET),
                            !=, UINT32_MAX);
        }
        g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_REPLY_QUEUE_OFFSET),
                        ==, UINT32_MAX);
        g_assert_false(mptspi_inta(qts));
        if (use_msi) {
            qpci_config_writew(dev, msi_cap + PCI_MSI_FLAGS, msi_control);
        }
    }
    guest_free(alloc, msi_address);
    guest_free(alloc, page);
    guest_free(alloc, request);
    guest_free(alloc, reply_address);
}

static void mptspi_coalescing_savevm(void *obj, void *data,
                                    QGuestAllocator *alloc)
{
    if (!data) {
        g_test_skip("qemu-img is required for coalescing savevm testing");
        return;
    }
    mptspi_reply_coalescing(obj, data, alloc);
}


static void mptspi_write_sequence(QMptSpi *mpt)
{
    static const uint8_t keys[] = { 0x04, 0x0b, 0x02, 0x07, 0x0d };

    for (unsigned int i = 0; i < ARRAY_SIZE(keys); i++) {
        qpci_io_writel(&mpt->dev, mpt->bar, MPI_WRITE_SEQUENCE_OFFSET,
                       keys[i]);
    }
}

/* The host interface registers (53C1030 TRM Ver 2.2, pages 4-29 to 4-37). */
static void mptspi_test_host_registers(void *obj, void *data,
                                       QGuestAllocator *alloc)
{
    QMptSpi *mpt = obj;
    QPCIDevice *dev = &mpt->dev;
    MPIMsgIOCFacts facts = { .Function = MPI_FUNCTION_IOC_FACTS };
    const uint8_t *bytes = (const uint8_t *)&facts;
    uint32_t word;
    unsigned int i;

    /* Cache Line Size keeps bits 7:3, Latency Timer bits 7:4. */
    qpci_config_writeb(dev, PCI_CACHE_LINE_SIZE, 0xff);
    g_assert_cmphex(qpci_config_readb(dev, PCI_CACHE_LINE_SIZE), ==, 0xf8);
    qpci_config_writeb(dev, PCI_LATENCY_TIMER, 0xff);
    g_assert_cmphex(qpci_config_readb(dev, PCI_LATENCY_TIMER), ==, 0xf0);

    /* Host Diagnostic: Reset History after power-on, closed without a key. */
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_WRITE_SEQUENCE_OFFSET),
                    ==, 0x0b);
    qpci_io_writel(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                   MPI_DIAG_RW_ENABLE | MPI_DIAG_MEM_ENABLE);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET), ==,
                    MPI_DIAG_RESET_HISTORY);

    /* A locked register does not reset the adapter either. */
    mptspi_ioc_init(mpt);
    qpci_io_writel(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                   MPI_DIAG_RESET_ADAPTER);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DOORBELL_OFFSET) &
                    MPTSPI_STATE_MASK, ==, MPI_IOC_STATE_OPERATIONAL);

    mptspi_write_sequence(mpt);
    qpci_io_writel(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                   MPI_DIAG_RW_ENABLE | MPI_DIAG_DISABLE_ARM |
                   MPI_DIAG_MEM_ENABLE);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET), ==,
                    MPI_DIAG_DRWE | MPI_DIAG_RW_ENABLE |
                    MPI_DIAG_DISABLE_ARM | MPI_DIAG_MEM_ENABLE);
    /* Software can clear Reset History, not set it. */
    qpci_io_writel(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                   MPI_DIAG_RESET_HISTORY);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET), ==,
                    MPI_DIAG_DRWE);
    qpci_io_writel(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET,
                   MPI_DIAG_RESET_ADAPTER);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DIAGNOSTIC_OFFSET), ==,
                    0);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DOORBELL_OFFSET) &
                    MPTSPI_STATE_MASK, ==, MPI_IOC_STATE_READY);

    /* The request FIFO holds no free frame; the interrupt routing is kept. */
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_REQUEST_POST_FIFO_OFFSET),
                    ==, UINT32_MAX);
    qpci_io_writel(dev, mpt->bar, MPI_HOST_INTERRUPT_MASK_OFFSET,
                   MPI_HIM_ROUTING_ALT_INTX | MPI_HIM_RIM);
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar,
                                  MPI_HOST_INTERRUPT_MASK_OFFSET), ==,
                    MPI_HIM_ROUTING_ALT_INTX | MPI_HIM_RIM);

    /* A reply word stays in the doorbell until its interrupt is cleared. */
    qpci_io_writel(dev, mpt->bar, MPI_DOORBELL_OFFSET,
                   (MPI_FUNCTION_HANDSHAKE << MPI_DOORBELL_FUNCTION_SHIFT) |
                   ((sizeof(facts) / 4) << MPI_DOORBELL_ADD_DWORDS_SHIFT));
    /* ALT_INTx/ only: INTx stays quiet with the doorbell interrupt set. */
    g_assert_cmphex(qpci_io_readl(dev, mpt->bar,
                                  MPI_HOST_INTERRUPT_STATUS_OFFSET) &
                    MPI_HIS_DOORBELL_INTERRUPT, !=, 0);
    g_assert_false(mptspi_inta(dev->bus->qts));
    qpci_io_writel(dev, mpt->bar, MPI_HOST_INTERRUPT_MASK_OFFSET,
                   MPI_HIM_RIM);
    g_assert_true(mptspi_inta(dev->bus->qts));
    qpci_io_writel(dev, mpt->bar, MPI_HOST_INTERRUPT_STATUS_OFFSET, 0);
    for (i = 0; i < sizeof(facts); i += 4) {
        qpci_io_writel(dev, mpt->bar, MPI_DOORBELL_OFFSET,
                       ldl_le_p(bytes + i));
    }
    for (i = 0; i < 2; i++) {
        word = qpci_io_readl(dev, mpt->bar, MPI_DOORBELL_OFFSET);
        g_assert_cmphex(word & 0xffff, ==, 0x0102);     /* MsgVersion */
        g_assert_cmphex(word & MPI_DOORBELL_ACTIVE, !=, 0);
    }
    qpci_io_writel(dev, mpt->bar, MPI_HOST_INTERRUPT_STATUS_OFFSET, 0);
    word = qpci_io_readl(dev, mpt->bar, MPI_DOORBELL_OFFSET);
    g_assert_cmphex((word >> 8) & 0xff, ==, MPI_FUNCTION_IOC_FACTS);
}

typedef struct MptSpiResult {
    uint8_t scsi_status;
    uint16_t ioc_status;
    uint32_t count;     /* bytes moved */
    uint8_t sense[32];
} MptSpiResult;

/*
 * Run one command with @length bytes of data in two segments.  A context
 * reply means success with the whole of DataLength moved.
 */
static MptSpiResult mptspi_scsi_command(QMptSpi *mpt, QGuestAllocator *alloc,
                                        const uint8_t *cdb, uint8_t cdb_len,
                                        void *buf, uint32_t length)
{
    QPCIDevice *dev = &mpt->dev;
    QTestState *qts = dev->bus->qts;
    uint64_t frame = guest_alloc(alloc, 256);
    uint64_t sense = guest_alloc(alloc, 32);
    uint64_t data = guest_alloc(alloc, length + 512);
    g_autofree uint8_t *seen = g_malloc(length + 512);
    uint32_t split = length / 3;
    MPIMsgSCSIIORequest request = {
        .TargetID = 2,
        .Function = MPI_FUNCTION_SCSI_IO_REQUEST,
        .CDBLength = cdb_len,
        .SenseBufferLength = 32,
        .MsgContext = cpu_to_le32(0x1234),
        .Control = cpu_to_le32(!length ? 0 :
                               cdb[0] == 0x2a ? MPI_SCSIIO_CONTROL_WRITE :
                                                MPI_SCSIIO_CONTROL_READ),
        .DataLength = cpu_to_le32(length),
        .SenseBufferLowAddr = cpu_to_le32(sense),
    };
    MptSpiResult result = { .count = length };
    MPIMsgSCSIIOReply reply;
    uint32_t message = UINT32_MAX;
    uint8_t sge[16];

    g_assert_true(!length || split);
    memcpy(request.CDB, cdb, cdb_len);
    qtest_memset(qts, sense, 0, 32);
    qtest_memset(qts, data, 0xee, length + 512);
    qtest_memwrite(qts, frame, &request, sizeof(request));
    stl_le_p(sge, MPI_SGE_FLAGS_SIMPLE_ELEMENT | split);
    stl_le_p(sge + 4, data);
    stl_le_p(sge + 8, MPI_SGE_FLAGS_LAST_ELEMENT |
             MPI_SGE_FLAGS_END_OF_BUFFER | MPI_SGE_FLAGS_END_OF_LIST |
             MPI_SGE_FLAGS_SIMPLE_ELEMENT | (length - split));
    stl_le_p(sge + 12, data + split);
    qtest_memwrite(qts, frame + sizeof(request), sge, sizeof(sge));

    if (!mpt->reply_frame) {
        mpt->reply_frame = guest_alloc(alloc, 128);
        qpci_io_writel(dev, mpt->bar, MPI_REPLY_QUEUE_OFFSET,
                       mpt->reply_frame);
    }
    qpci_io_writel(dev, mpt->bar, MPI_REQUEST_QUEUE_OFFSET, frame);
    if (mpt->read_error) {
        g_autofree char *saved = NULL;
        g_autofree char *loaded = NULL;

        qtest_qmp_eventwait(qts, "STOP");
        saved = qtest_hmp(qts, "savevm read-error");
        g_assert_cmpstr(saved, ==, "");
        loaded = qtest_hmp(qts, "loadvm read-error");
        g_assert_cmpstr(loaded, ==, "");
        qtest_qmp_assert_success(qts, "{'execute':'cont'}");
        mpt->read_error = false;
    }
    for (unsigned int tries = 0; tries < 10000 && message == UINT32_MAX;
         tries++) {
        message = qpci_io_readl(dev, mpt->bar, MPI_REPLY_QUEUE_OFFSET);
    }
    g_assert_cmphex(message, !=, UINT32_MAX);
    if (message & MPI_ADDRESS_REPLY_A_BIT) {
        g_assert_cmphex(message << 1, ==, mpt->reply_frame);
        qtest_memread(qts, mpt->reply_frame, &reply, sizeof(reply));
        guest_free(alloc, mpt->reply_frame);
        mpt->reply_frame = 0;
        result.scsi_status = reply.SCSIStatus;
        result.ioc_status = le16_to_cpu(reply.IOCStatus);
        result.count = le32_to_cpu(reply.TransferCount);
    } else {
        g_assert_cmphex(message, ==, 0x1234);
    }
    qtest_memread(qts, sense, result.sense, sizeof(result.sense));
    qtest_memread(qts, data, seen, length + 512);
    /* Nothing beyond the count has been touched. */
    for (uint32_t i = result.count; i < length + 512; i++) {
        g_assert_cmphex(seen[i], ==, 0xee);
    }
    if (length) {
        memcpy(buf, seen, length);
    }

    guest_free(alloc, frame);
    guest_free(alloc, sense);
    guest_free(alloc, data);
    return result;
}

static void mptspi_assert_good(MptSpiResult r, uint32_t count,
                               uint16_t ioc_status)
{
    g_assert_cmphex(r.scsi_status, ==, 0);
    g_assert_cmpuint(r.count, ==, count);
    g_assert_cmphex(r.ioc_status, ==, ioc_status);
}

static void mptspi_test_scsi_io(void *obj, void *data, QGuestAllocator *alloc)
{
    static const uint32_t inquiry_lengths[] = { 36, 96, 255 };
    static const uint8_t test_unit_ready[6] = { 0x00 };
    static const uint8_t request_sense[6] = { 0x03, 0, 0, 0, 18 };
    static const uint8_t self_test[6] = { 0x1d, 0x04 };
    static const uint8_t ext_self_test[6] = { 0x1d, 0x40 };
    static const uint8_t mode_all[6] = { 0x1a, 0, 0x3f, 0, 255 };
    static const uint8_t mode_subpages[6] = { 0x1a, 0, 0x3f, 0xff, 255 };
    static const uint8_t mode_subpage[6] = { 0x1a, 0, 0x08, 0x01, 255 };
    static const uint8_t mode_caching[6] = { 0x1a, 0, 0x08, 0, 255 };
    static const uint8_t mode_bad_page[6] = { 0x1a, 0, 0x3e, 0, 255 };
    static const uint32_t data_lengths[] = { 12, 32, 36, 254 };
    static const uint8_t read_capacity[10] = { 0x25 };
    /* 1 MiB is 2048 blocks. */
    static const uint8_t verify_last[10] = { 0x2f, 0, 0, 0, 0x07, 0xff,
                                             0, 0, 1 };
    static const uint8_t verify_beyond[10] = { 0x2f, 0, 0, 0, 0x07, 0xff,
                                               0, 0, 2 };
    static const uint8_t read_one[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1 };
    static const uint8_t write_one[10] = { 0x2a, 0, 0, 0, 0, 0, 0, 0, 1 };
    /* 256 KiB, which the disk model reads in steps of 128 KiB. */
    static const uint8_t read_512[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0x02 };
    static const uint32_t read_lengths[] = { 100, 512, 131072, 200000 };
    QMptSpi *mpt = obj;
    QPCIDevice *dev = &mpt->dev;
    MptSpiResult r;
    uint8_t buf[1024], all[256];
    uint32_t all_len;

    mptspi_ioc_init(mpt);

    /*
     * After the reset REQUEST SENSE takes the unit attention as its data,
     * with GOOD status, and the next command finds none (SPC-2 7.20.1).
     */
    r = mptspi_scsi_command(mpt, alloc, request_sense, 6, buf, 18);
    mptspi_assert_good(r, 18, 0);
    g_assert_cmphex(buf[0], ==, 0x70);
    g_assert_cmphex(buf[2], ==, 0x06);
    g_assert_cmphex(buf[12], ==, 0x29);
    r = mptspi_scsi_command(mpt, alloc, test_unit_ready, 6, NULL, 0);
    mptspi_assert_good(r, 0, 0);
    r = mptspi_scsi_command(mpt, alloc, request_sense, 6, buf, 18);
    mptspi_assert_good(r, 18, 0);
    g_assert_cmphex(buf[2], ==, 0);

    /*
     * The additional length does not follow the allocation length, and the
     * transfer ends with the data the device has (SPC-2 4.3.4.6, 7.3.2).
     */
    for (unsigned int i = 0; i < ARRAY_SIZE(inquiry_lengths); i++) {
        uint32_t len = inquiry_lengths[i];
        uint8_t inquiry[6] = { 0x12, 0, 0, 0, len };

        r = mptspi_scsi_command(mpt, alloc, inquiry, 6, buf, len);
        mptspi_assert_good(r, MIN(len, 96),
                           len > 96 ? MPI_IOCSTATUS_SCSI_DATA_UNDERRUN : 0);
        g_assert_cmphex(buf[0], ==, 0);
        g_assert_cmpuint(buf[4], ==, 91);
        if (len >= 8) {
            g_assert_cmphex(buf[7], ==, 0x32);  /* WBUS16, SYNC, CMDQUE */
        }
        if (len > 56) {
            g_assert_cmphex(buf[56], ==, 0x0f); /* ST and DT, QAS, IUS */
        }
    }

    /* A CDB that asks for less than DataLength leaves a residual as well. */
    r = mptspi_scsi_command(mpt, alloc, read_capacity, 10, buf, 64);
    mptspi_assert_good(r, 8, MPI_IOCSTATUS_SCSI_DATA_UNDERRUN);
    g_assert_cmphex(ldl_be_p(buf), ==, 2047);
    g_assert_cmphex(ldl_be_p(buf + 4), ==, 512);
    r = mptspi_scsi_command(mpt, alloc, read_one, 10, buf, 1024);
    mptspi_assert_good(r, 512, MPI_IOCSTATUS_SCSI_DATA_UNDERRUN);
    g_assert_cmphex(buf[0], ==, 0);
    g_assert_cmphex(buf[511], ==, 0);

    /* The transfer ends with the last page; there are no subpages. */
    r = mptspi_scsi_command(mpt, alloc, mode_all, 6, all, 255);
    g_assert_cmphex(r.scsi_status, ==, 0);
    all_len = all[0] + 1;
    g_assert_cmpuint(r.count, ==, all_len);
    g_assert_cmpuint(all_len, >, 12);
    r = mptspi_scsi_command(mpt, alloc, mode_subpages, 6, buf, 255);
    mptspi_assert_good(r, all_len, MPI_IOCSTATUS_SCSI_DATA_UNDERRUN);
    g_assert_cmpmem(buf, all_len, all, all_len);
    r = mptspi_scsi_command(mpt, alloc, mode_subpage, 6, buf, 255);
    g_assert_cmphex(r.scsi_status, ==, 0x02);
    g_assert_cmphex(r.sense[2], ==, 0x05);
    g_assert_cmphex(r.sense[12], ==, 0x24);

    /*
     * An allocation length above DataLength is no overrun while the device
     * has no more data than that; the transfer length of a READ is exact.
     */
    r = mptspi_scsi_command(mpt, alloc, mode_caching, 6, all, 255);
    mptspi_assert_good(r, 32, MPI_IOCSTATUS_SCSI_DATA_UNDERRUN);
    g_assert_cmphex(all[12], ==, 0x08);
    for (unsigned int i = 0; i < ARRAY_SIZE(data_lengths); i++) {
        uint32_t len = data_lengths[i];

        memset(buf, 0, sizeof(buf));
        r = mptspi_scsi_command(mpt, alloc, mode_caching, 6, buf, len);
        mptspi_assert_good(r, MIN(len, 32),
                           len > 32 ? MPI_IOCSTATUS_SCSI_DATA_UNDERRUN :
                           len < 32 ? MPI_IOCSTATUS_SCSI_DATA_OVERRUN : 0);
        g_assert_cmpmem(buf, MIN(len, 32), all, MIN(len, 32));
    }
    r = mptspi_scsi_command(mpt, alloc, mode_bad_page, 6, buf, 32);
    g_assert_cmphex(r.scsi_status, ==, 0x02);
    g_assert_cmphex(r.ioc_status, ==, 0);
    g_assert_cmphex(r.sense[12], ==, 0x24);
    for (unsigned int i = 0; i < ARRAY_SIZE(read_lengths); i++) {
        uint32_t len = read_lengths[i];
        g_autofree uint8_t *blocks = g_malloc(len);

        r = mptspi_scsi_command(mpt, alloc, read_512, 10, blocks, len);
        mptspi_assert_good(r, len, MPI_IOCSTATUS_SCSI_DATA_OVERRUN);
        g_assert_true(buffer_is_zero(blocks, len));
    }
    /* No block is written with data that the host did not give. */
    r = mptspi_scsi_command(mpt, alloc, write_one, 10, buf, 256);
    mptspi_assert_good(r, 0, MPI_IOCSTATUS_SCSI_DATA_OVERRUN);

    /* VERIFY checks its range; the default self-test passes. */
    r = mptspi_scsi_command(mpt, alloc, verify_last, 10, NULL, 0);
    mptspi_assert_good(r, 0, 0);
    r = mptspi_scsi_command(mpt, alloc, verify_beyond, 10, NULL, 0);
    g_assert_cmphex(r.scsi_status, ==, 0x02);
    g_assert_cmphex(r.sense[2], ==, 0x05);
    g_assert_cmphex(r.sense[12], ==, 0x21);
    r = mptspi_scsi_command(mpt, alloc, self_test, 6, NULL, 0);
    mptspi_assert_good(r, 0, 0);
    r = mptspi_scsi_command(mpt, alloc, ext_self_test, 6, NULL, 0);
    g_assert_cmphex(r.scsi_status, ==, 0x02);
    g_assert_cmphex(r.sense[12], ==, 0x24);

    /* A Message Unit Reset leaves the bus alone, an IO Unit Reset does not. */
    for (unsigned int io_unit = 0; io_unit < 2; io_unit++) {
        qpci_io_writel(dev, mpt->bar, MPI_DOORBELL_OFFSET,
                       (io_unit ? MPI_FUNCTION_IO_UNIT_RESET :
                        MPI_FUNCTION_IOC_MESSAGE_UNIT_RESET) <<
                       MPI_DOORBELL_FUNCTION_SHIFT);
        g_assert_cmphex(qpci_io_readl(dev, mpt->bar, MPI_DOORBELL_OFFSET) &
                        MPTSPI_STATE_MASK, ==, MPI_IOC_STATE_READY);
        mptspi_ioc_init(mpt);
        r = mptspi_scsi_command(mpt, alloc, test_unit_ready, 6, NULL, 0);
        g_assert_cmphex(r.scsi_status, ==, io_unit ? 0x02 : 0);
        g_assert_cmphex(r.sense[12], ==, io_unit ? 0x29 : 0);
    }
}

/*
 * A READ longer than DataLength fails in its second step, which the end of
 * the buffer divides, and goes on in the restored machine.
 */
static void mptspi_test_overrun_savevm(void *obj, void *data,
                                       QGuestAllocator *alloc)
{
    static const uint8_t read_512[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0x02 };
    static const uint8_t test_unit_ready[6] = { 0x00 };
    QMptSpi *mpt = obj;
    g_autofree uint8_t *blocks = g_malloc(200000);
    MptSpiResult r;

    if (!data) {
        g_test_skip("qemu-img is required for overrun savevm testing");
        return;
    }
    mptspi_ioc_init(mpt);
    r = mptspi_scsi_command(mpt, alloc, test_unit_ready, 6, NULL, 0);
    g_assert_cmphex(r.sense[12], ==, 0x29);
    mpt->read_error = true;
    r = mptspi_scsi_command(mpt, alloc, read_512, 10, blocks, 200000);
    mptspi_assert_good(r, 200000, MPI_IOCSTATUS_SCSI_DATA_OVERRUN);
    g_assert_true(buffer_is_zero(blocks, 200000));
}

/*
 * The header and capabilities of both functions as the rx2600's 53C1030
 * reads them (zx1probe run 2, 20:01.0 and 20:01.1), without the fields
 * firmware writes (command, cache line size, latency, BAR bases, interrupt
 * line): PM at 50h, then MSI at 58h, 64-bit with one message.
 */
static uint32_t mptspi_cfg_readl(QTestState *qts, uint8_t fn, uint8_t reg)
{
    return ia64_zx1_cfg_read(qts, 0, (MPT_DEVFN >> 3), fn, reg, 4);
}

static void mptspi_cfg_writel(QTestState *qts, uint8_t fn, uint8_t reg,
                              uint32_t value)
{
    ia64_zx1_cfg_write(qts, 0, (MPT_DEVFN >> 3), fn, reg, 4, value);
}

static void mptspi_test_config_image(void)
{
    static const struct {
        uint8_t reg;
        uint32_t sized;
    } bars[] = {
        { PCI_BASE_ADDRESS_0, 0xffffff01 },     /* I/O, 256 bytes */
        { PCI_BASE_ADDRESS_1, 0xffff0004 },     /* Memory [0], 64-bit 64 KiB */
        { PCI_BASE_ADDRESS_2, 0xffffffff },
        { PCI_BASE_ADDRESS_3, 0xffff0004 },     /* Memory [1], 64-bit 64 KiB */
        { PCI_BASE_ADDRESS_4, 0xffffffff },
        { PCI_BASE_ADDRESS_5, 0x00000000 },
    };
    QTestState *qts = qtest_init(
        "-machine zx1 -m 256M -S "
        "-device lsi53c1030,addr=0a.0,multifunction=on "
        "-device lsi53c1030,addr=0a.1,multifunction=on");
    uint8_t fn;
    size_t i;

    for (fn = 0; fn < 2; fn++) {
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_VENDOR_ID), ==,
                        0x00301000);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_COMMAND) >> 16, ==,
                        0x0230);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_REVISION_ID), ==,
                        0x01000007);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_CACHE_LINE_SIZE) &
                        0xffff0000, ==, 0x00800000);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_SUBSYSTEM_VENDOR_ID),
                        ==, 0x10001000);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_CAPABILITY_LIST) &
                        0xff, ==, 0x50);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, PCI_INTERRUPT_LINE) >> 8,
                        ==, 0x121100 | (fn + 1));
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, 0x50), ==, 0x06025801);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, 0x54), ==, 0);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, 0x58), ==, 0x00800005);
        g_assert_cmphex(mptspi_cfg_readl(qts, fn, 0x5c), ==, 0);

        for (i = 0; i < G_N_ELEMENTS(bars); i++) {
            mptspi_cfg_writel(qts, fn, bars[i].reg, 0xffffffff);
            g_assert_cmphex(mptspi_cfg_readl(qts, fn, bars[i].reg), ==,
                            bars[i].sized);
        }
    }

    /* Only the power state field of PMCSR is writable. */
    mptspi_cfg_writel(qts, 0, 0x54, 0xffffffff);
    g_assert_cmphex(mptspi_cfg_readl(qts, 0, 0x54) & 0xffff, ==,
                    PCI_PM_CTRL_STATE_MASK);
    qtest_quit(qts);
}

/*
 * zx1 has no ECAM window: libqos's configuration cycles go through the ioas'
 * pairs, and ecam_alloc_ptr only carries the bus number.
 */
static uint8_t mptspi_qpci_bus(QPCIBus *bus)
{
    return container_of(bus, QGenericPCIBus, bus)->ecam_alloc_ptr;
}

static uint8_t mptspi_qpci_readb(QPCIBus *bus, int devfn, uint8_t offset)
{
    return ia64_zx1_cfg_read(bus->qts, mptspi_qpci_bus(bus), devfn >> 3,
                             devfn & 7, offset, 1);
}

static uint16_t mptspi_qpci_readw(QPCIBus *bus, int devfn, uint8_t offset)
{
    return ia64_zx1_cfg_read(bus->qts, mptspi_qpci_bus(bus), devfn >> 3,
                             devfn & 7, offset, 2);
}

static uint32_t mptspi_qpci_readl(QPCIBus *bus, int devfn, uint8_t offset)
{
    return ia64_zx1_cfg_read(bus->qts, mptspi_qpci_bus(bus), devfn >> 3,
                             devfn & 7, offset, 4);
}

static void mptspi_qpci_writeb(QPCIBus *bus, int devfn, uint8_t offset,
                               uint8_t value)
{
    ia64_zx1_cfg_write(bus->qts, mptspi_qpci_bus(bus), devfn >> 3,
                       devfn & 7, offset, 1, value);
}

static void mptspi_qpci_writew(QPCIBus *bus, int devfn, uint8_t offset,
                               uint16_t value)
{
    ia64_zx1_cfg_write(bus->qts, mptspi_qpci_bus(bus), devfn >> 3,
                       devfn & 7, offset, 2, value);
}

static void mptspi_qpci_writel(QPCIBus *bus, int devfn, uint8_t offset,
                               uint32_t value)
{
    ia64_zx1_cfg_write(bus->qts, mptspi_qpci_bus(bus), devfn >> 3,
                       devfn & 7, offset, 4, value);
}

static void mptspi_qpci_init(QGenericPCIBus *gbus, QTestState *qts,
                             uint8_t bus)
{
    qpci_init_generic(gbus, qts, NULL, false);
    gbus->ecam_alloc_ptr = bus;
    gbus->bus.config_readb = mptspi_qpci_readb;
    gbus->bus.config_readw = mptspi_qpci_readw;
    gbus->bus.config_readl = mptspi_qpci_readl;
    gbus->bus.config_writeb = mptspi_qpci_writeb;
    gbus->bus.config_writew = mptspi_qpci_writew;
    gbus->bus.config_writel = mptspi_qpci_writel;
}

static void mptspi_run(const void *opaque)
{
    const MptSpiCase *c = opaque;
    /*
     * No -S: the reply-coalescing timer runs on QEMU_CLOCK_VIRTUAL, which
     * only advances while the machine runs.
     */
    g_autoptr(GString) args = g_string_new(
        c->seat ? "-machine zx1,scsi=lsi53c1030 -m 256M" :
        "-machine zx1 -m 256M -device lsi53c1030,addr=0a.0,id=mptspi");
    QPCIAddress addr = { .devfn = c->seat ? MPT_SEAT_DEVFN : MPT_DEVFN,
                         .vendor_id = PCI_VENDOR_ID_LSI_LOGIC,
                         .device_id = PCI_DEVICE_ID_LSI_53C1030 };
    MptSpiSnapshotData *snapshot = NULL;
    QGuestAllocator alloc;
    QPCIBar io_bar;
    QMptSpi mpt = { 0 };

    if (c->snapshot) {
        snapshot = mptspi_snapshot_setup(args, NULL);
    }
    if (c->disk) {
        g_string_append(args, c->read_error ?
                        " -drive if=none,id=d0,driver=blkdebug,readonly=on,"
                        "image.driver=null-co,image.read-zeroes=on,"
                        "image.size=1M,inject-error.0.event=none,"
                        "inject-error.0.iotype=read,inject-error.0.errno=5,"
                        "inject-error.0.sector=256,inject-error.0.once=on "
                        "-device scsi-hd,drive=d0,bus=mptspi.0,scsi-id=2,"
                        "rerror=stop" :
                        " -drive if=none,id=d0,driver=null-co,"
                        "read-zeroes=on,size=1M "
                        "-device scsi-hd,drive=d0,bus=mptspi.0,scsi-id=2");
    }
    mpt.qts = qtest_init(args->str);
    mptspi_qpci_init(&mpt.gbus, mpt.qts, c->seat ? MPT_SEAT_BUS : 0);
    ia64_zx1_open_lmmio(mpt.qts);
    mpt.gbus.bus.mmio_alloc_ptr = MPT_MMIO_BASE;
    mpt.gbus.bus.mmio_limit = MPT_MMIO_LIMIT;
    mpt.gbus.bus.pio_alloc_ptr = MPT_PIO_BASE;
    mpt.gbus.bus.pio_limit = MPT_PIO_LIMIT;
    qpci_device_init(&mpt.dev, &mpt.gbus.bus, &addr);
    /* Place the I/O BAR too, so that enabling decode does not claim port 0. */
    io_bar = qpci_iomap(&mpt.dev, 0, NULL);
    mpt.bar = qpci_iomap(&mpt.dev, 1, NULL);
    qpci_device_enable(&mpt.dev);
    alloc_init(&alloc, 0, MPT_DMA_BASE, MPT_DMA_END, 0x1000);

    c->fn(&mpt, snapshot, &alloc);

    alloc_destroy(&alloc);
    qpci_iounmap(&mpt.dev, mpt.bar);
    qpci_iounmap(&mpt.dev, io_bar);
    qtest_quit(mpt.qts);
}

static const MptSpiCase mptspi_cases[] = {
    { "facts", mptspi_test_facts, false },
    { "io-unit-policy", mptspi_test_io_unit_policy, false },
    { "config-reset", mptspi_test_config_and_reset, .disk = true },
    { "config-savevm", mptspi_test_config_savevm, true },
    { "reply-coalescing", mptspi_reply_coalescing, false },
    { "coalescing-savevm", mptspi_coalescing_savevm, true },
    { "seat-pages", mptspi_test_pages, .seat = true },
    { "host-registers", mptspi_test_host_registers },
    { "scsi-io", mptspi_test_scsi_io, .disk = true },
    { "overrun-savevm", mptspi_test_overrun_savevm, true, .disk = true,
      .read_error = true },
};

int main(int argc, char **argv)
{
    size_t i;

    g_test_init(&argc, &argv, NULL);
    for (i = 0; i < G_N_ELEMENTS(mptspi_cases); i++) {
        g_autofree char *path = g_strdup_printf("/lsi53c1030/%s",
                                                mptspi_cases[i].name);

        qtest_add_data_func(path, &mptspi_cases[i], mptspi_run);
    }
    qtest_add_func("/lsi53c1030/config-image", mptspi_test_config_image);
    return g_test_run();
}
